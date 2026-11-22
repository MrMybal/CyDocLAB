#include "eidas_archive_revocation.hpp"
#include "eidas_cache_file.hpp"

#ifdef CYDOCLAB_EIDAS_REVOCATION_FETCH_ENABLED
#include "eidas_download.hpp"
#endif

#include <algorithm>
#include <array>
#include <exception>
#include <utility>

#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/x509v3.h>

namespace cydoclab::detail::eidas {
namespace {

using Bytes = std::span<const std::uint8_t>;
using Kind = EidasRevocationKind;
using Source = EidasRevocationSource;
using Status = PdfCertificateRevocation;

template <auto Free, class T>
auto own(T* ptr) { return std::unique_ptr<T, decltype(Free)>(ptr, Free); }

template <auto Encode, class T>
std::vector<std::uint8_t> encode(T* value) {
    const auto size = Encode(value, nullptr);
    if (size <= 0) throw Error(ErrorCode::malformed, "Unable to encode revocation query material");
    std::vector<std::uint8_t> der(static_cast<std::size_t>(size));
    auto* cursor = der.data();
    if (Encode(value, &cursor) != size) throw Error(ErrorCode::malformed, "Unable to encode revocation query material");
    return der;
}

void add_url(std::vector<std::string>& urls, const ASN1_IA5STRING* name) {
    const auto size = ASN1_STRING_length(name);
    if (size <= 0 || size > 4096 || urls.size() >= 64) return;
    std::string url(reinterpret_cast<const char*>(ASN1_STRING_get0_data(name)), static_cast<std::size_t>(size));
    const auto start = url.starts_with("https://") ? 8u : 7u;
    if ((!url.starts_with("https://") && !url.starts_with("http://")) ||
        !std::ranges::all_of(url, [](unsigned char c) { return c >= 0x21 && c <= 0x7e; })) return;
    const auto path = url.find_first_of("/?", start);
    if (path == std::string::npos) url.push_back('/');
    else if (url[path] == '?') url.insert(path, 1, '/');
    if (std::ranges::find(urls, url) == urls.end()) urls.push_back(std::move(url));
}

void add_distribution_points(std::vector<std::string>& urls, X509* certificate, int nid) {
    const auto points = own<CRL_DIST_POINTS_free>(
        static_cast<CRL_DIST_POINTS*>(X509_get_ext_d2i(certificate, nid, nullptr, nullptr)));
    for (int i = 0; i < sk_DIST_POINT_num(points.get()); ++i) {
        const auto* point = sk_DIST_POINT_value(points.get(), i)->distpoint;
        if (!point || point->type != 0) continue;
        const auto* names = point->name.fullname;
        for (int j = 0; j < sk_GENERAL_NAME_num(names); ++j) {
            const auto* name = sk_GENERAL_NAME_value(names, j);
            if (name->type == GEN_URI) add_url(urls, name->d.uniformResourceIdentifier);
        }
    }
}

EidasHistoricalRevocationQuery make_query(X509* certificate, X509* issuer, PadesTimeWindow window) {
    EidasHistoricalRevocationQuery query;
    query.generation_time = window.reference;
    query.certificate_der = encode<i2d_X509>(certificate);
    query.issuer_der = encode<i2d_X509>(issuer);
    query.certificate_sha256 = sha256(query.certificate_der);
    query.issuer_sha256 = sha256(query.issuer_der);
    add_distribution_points(query.crl_urls, certificate, NID_crl_distribution_points);
    add_distribution_points(query.crl_urls, certificate, NID_freshest_crl);
    const auto access = own<AUTHORITY_INFO_ACCESS_free>(
        static_cast<AUTHORITY_INFO_ACCESS*>(X509_get_ext_d2i(certificate, NID_info_access, nullptr, nullptr)));
    for (int i = 0; i < sk_ACCESS_DESCRIPTION_num(access.get()); ++i) {
        const auto* description = sk_ACCESS_DESCRIPTION_value(access.get(), i);
        const auto* name = description->location;
        if (OBJ_obj2nid(description->method) == NID_ad_OCSP && name && name->type == GEN_URI) {
            add_url(query.ocsp_urls, name->d.uniformResourceIdentifier);
        }
    }
    return query;
}

struct Material {
    EidasRevocationArtifact artifact;
    Source source;
    std::string sha256;
    std::unique_ptr<X509_CRL, decltype(&X509_CRL_free)> crl{nullptr, X509_CRL_free};
    std::unique_ptr<OCSP_BASICRESP, decltype(&OCSP_BASICRESP_free)> ocsp{nullptr, OCSP_BASICRESP_free};
};

void add_material(std::vector<Material>& material, EidasRevocationArtifact artifact, Source source,
                  const EidasArchiveRevocationOptions& options) {
    if (artifact.der.empty() || artifact.der.size() > options.max_artifact_bytes) return;
    const auto length = static_cast<long>(artifact.der.size());
    const auto* cursor = artifact.der.data();
    const auto* end = cursor + length;
    auto crl = own<X509_CRL_free>(static_cast<X509_CRL*>(nullptr));
    auto ocsp = own<OCSP_BASICRESP_free>(static_cast<OCSP_BASICRESP*>(nullptr));
    if (artifact.kind == Kind::crl) {
        crl.reset(d2i_X509_CRL(nullptr, &cursor, length));
        if (source == Source::certificate_endpoint && !crl) {
            const auto bio = own<BIO_free>(BIO_new_mem_buf(artifact.der.data(), static_cast<int>(length)));
            if (bio) crl.reset(PEM_read_bio_X509_CRL(bio.get(), nullptr, nullptr, nullptr));
            if (crl) artifact.der = encode<i2d_X509_CRL>(crl.get());
        } else if (cursor != end) {
            crl.reset();
        }
    } else if (artifact.kind == Kind::ocsp) {
        const auto response = own<OCSP_RESPONSE_free>(d2i_OCSP_RESPONSE(nullptr, &cursor, length));
        if (response && cursor == end && OCSP_response_status(response.get()) == OCSP_RESPONSE_STATUS_SUCCESSFUL) {
            ocsp.reset(OCSP_response_get1_basic(response.get()));
        }
    }
    ERR_clear_error();
    if (!crl && !ocsp) return;
    auto digest = sha256(artifact.der);
    if (std::ranges::find(material, digest, &Material::sha256) == material.end()) {
        material.push_back({std::move(artifact), source, std::move(digest), std::move(crl), std::move(ocsp)});
    }
}

struct PairValidation {
    X509* certificate;
    X509* issuer;
    PadesRevocationTrust trust;
    PadesTimeWindow window;
    std::span<const PadesCrlArtifact> local_crls;
    std::span<OCSP_BASICRESP* const> local_ocsp;

    PadesRevocationResult check(std::span<const Material> material) const {
        std::vector<PadesCrlArtifact> crls(local_crls.begin(), local_crls.end());
        for (std::size_t i = 0; i < material.size(); ++i) {
            if (material[i].crl) crls.push_back({local_crls.size() + i, material[i].crl.get()});
        }
        auto best = check_dss_crls(crls, certificate, issuer, trust, window);
        const auto examine = [&](OCSP_BASICRESP* response, std::optional<std::size_t> index = {}) {
            auto candidate = check_dss_ocsp(response, certificate, issuer, trust, crls, window, std::chrono::hours(24));
            if (candidate.status == Status::revoked || (candidate.status == Status::good && best.status != Status::good)) {
                if (index) candidate.evidence.push_back(*index);
                best = std::move(candidate);
            }
        };
        for (auto* response : local_ocsp) {
            if (best.status == Status::revoked) break;
            examine(response);
        }
        for (std::size_t i = 0; i < material.size() && best.status != Status::revoked; ++i) {
            if (material[i].ocsp) examine(material[i].ocsp.get(), local_crls.size() + i);
        }
        return best;
    }
};

constexpr std::array<std::uint8_t, 6> cache_magic{'C', 'Y', 'R', 'E', 'V', 1};
constexpr std::string_view lock_name = "revocation.lock";
constexpr std::string_view pending_name = "revocation.pending";
constexpr std::string_view cache_extension = ".revocation";

std::string cache_name(const EidasHistoricalRevocationQuery& query) {
    const auto key = query.certificate_sha256 + query.issuer_sha256 + std::to_string(query.generation_time.time_since_epoch().count());
    return sha256(Bytes(reinterpret_cast<const std::uint8_t*>(key.data()), key.size())) + std::string(cache_extension);
}

[[noreturn]] void invalid_cache() { throw Error(ErrorCode::malformed, "Invalid historical revocation cache entry"); }

std::vector<EidasRevocationArtifact> read_cache(const std::filesystem::path& path, const EidasArchiveRevocationOptions& options) {
    const auto status = std::filesystem::symlink_status(path);
    if (!std::filesystem::exists(status)) return {};
    if (!std::filesystem::is_regular_file(status)) invalid_cache();
    const auto limit = cache_magic.size() + options.max_artifacts_per_query * (5 + options.max_artifact_bytes);
    const auto document = Document::open(path, {std::min(limit, options.max_cache_bytes)});
    auto bytes = document.bytes();
    if (bytes.size() < cache_magic.size() || !std::ranges::equal(bytes.first(cache_magic.size()), cache_magic)) invalid_cache();
    bytes = bytes.subspan(cache_magic.size());
    std::vector<EidasRevocationArtifact> artifacts;
    while (!bytes.empty()) {
        if (bytes.size() < 5 || bytes[0] > 1 || artifacts.size() >= options.max_artifacts_per_query) invalid_cache();
        const auto kind = bytes[0] == 0 ? Kind::crl : Kind::ocsp;
        std::size_t length = 0;
        for (auto byte : bytes.subspan(1, 4)) length = (length << 8) | byte;
        bytes = bytes.subspan(5);
        if (!length || length > options.max_artifact_bytes || length > bytes.size()) invalid_cache();
        const auto der = bytes.first(length);
        artifacts.push_back({kind, {der.begin(), der.end()}});
        bytes = bytes.subspan(length);
    }
    return artifacts;
}

void write_cache(std::string_view name, std::span<const EidasRevocationArtifact* const> proofs,
                 const EidasArchiveRevocationOptions& options) {
    if (proofs.size() > options.max_artifacts_per_query) {
        throw Error(ErrorCode::limit, "Historical revocation proof exceeds its cache entry limit");
    }
    const LockedCacheDirectory cache(options.cache_directory, lock_name);
    std::vector<EidasRevocationArtifact> previous;
    try {
        previous = read_cache(cache.path() / name, options);
    } catch (const Error&) {
        // A missing or damaged entry can be replaced by a proof verified during this validation.
    }
    std::vector<const EidasRevocationArtifact*> merged(proofs.begin(), proofs.end());
    for (const auto& artifact : previous) {
        if (merged.size() == options.max_artifacts_per_query) break;
        if (std::ranges::none_of(merged, [&](const auto* other) { return other->der == artifact.der; })) {
            merged.push_back(&artifact);
        }
    }
    std::size_t remaining = options.max_cache_bytes;
    for (const auto& entry : std::filesystem::directory_iterator(cache.path())) {
        if (entry.path().extension() != cache_extension || entry.path().filename() == name || !entry.is_regular_file()) continue;
        const auto size = entry.file_size();
        if (size > remaining) throw Error(ErrorCode::limit, "Historical revocation cache exceeds its byte limit");
        remaining -= static_cast<std::size_t>(size);
    }
    std::vector<std::uint8_t> bytes(cache_magic.begin(), cache_magic.end());
    for (const auto* artifact : merged) {
        const auto length = artifact->der.size();
        if (bytes.size() + 5 + length > remaining) throw Error(ErrorCode::limit, "Historical revocation cache exceeds its byte limit");
        bytes.push_back(artifact->kind == Kind::crl ? 0 : 1);
        for (unsigned shift : {24u, 16u, 8u, 0u}) bytes.push_back(static_cast<std::uint8_t>(length >> shift));
        bytes.insert(bytes.end(), artifact->der.begin(), artifact->der.end());
    }
    cache.replace(name, pending_name, bytes);
}

#ifdef CYDOCLAB_EIDAS_REVOCATION_FETCH_ENABLED
std::string origin(std::string_view url) {
    if (!transport_url(url, false)) return {};
    const bool https = url.starts_with("https://");
    const auto authority = https ? 8u : 7u;
    auto result = std::string(url.substr(0, url.find('/', authority)));
    for (auto& c : result) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    }
    if (result.ends_with(https ? ":443" : ":80")) result.erase(result.rfind(':'));
    const auto host = std::string_view(result).substr(authority);
    const auto port = host.find(':');
    if (host.starts_with('-') || host.ends_with('.') ||
        (port != host.npos && (port + 1 == host.size() || host.substr(port + 1).find_first_not_of("0123456789") != host.npos))) return {};
    return result;
}

std::vector<std::uint8_t> ocsp_request(X509* certificate, X509* issuer) {
    const auto request = own<OCSP_REQUEST_free>(OCSP_REQUEST_new());
    // SHA-1 identifies the certificate and issuer in CertID. Response signatures use the normal strong-signature policy.
    auto id = own<OCSP_CERTID_free>(OCSP_cert_to_id(EVP_sha1(), certificate, issuer));
    if (!request || !id || !OCSP_request_add0_id(request.get(), id.get())) {
        throw Error(ErrorCode::io, "Unable to construct the TSA OCSP request");
    }
    (void)id.release();
    return encode<i2d_OCSP_REQUEST>(request.get());
}
#endif

} // namespace

ArchiveRevocationRecovery::ArchiveRevocationRecovery(const EidasArchiveRevocationOptions& options)
    : options_(options), requests_left_(options.max_requests) {
    if (options.max_requests > 128 || options.max_artifacts_per_query == 0 || options.max_artifacts_per_query > 128 ||
        options.max_artifact_bytes == 0 || options.max_artifact_bytes > 16 * 1024 * 1024 ||
        (!options.cache_directory.empty() && options.max_cache_bytes < cache_magic.size()) ||
        options.request_timeout <= std::chrono::seconds::zero() || options.request_timeout > std::chrono::minutes(5)) {
        throw Error(ErrorCode::limit, "Invalid ASiC-E revocation recovery limits");
    }
#ifdef CYDOCLAB_EIDAS_REVOCATION_FETCH_ENABLED
    for (const auto& allowed : options.allowed_network_origins) {
        if (allowed.find('/', allowed.starts_with("https://") ? 8 : 7) != std::string::npos || origin(allowed + "/").empty()) {
            throw Error(ErrorCode::malformed, "Invalid ASiC-E revocation HTTP origin");
        }
    }
#else
    if (!options.allowed_network_origins.empty()) {
        throw Error(ErrorCode::unsupported, "This build omits ASiC-E revocation HTTP retrieval");
    }
#endif
}

Status ArchiveRevocationRecovery::check(X509* certificate, X509* issuer, PadesRevocationTrust trust, PadesTimeWindow window,
    std::span<const PadesCrlArtifact> crls, std::span<OCSP_BASICRESP* const> responses, EidasArchiveTimestamp& stamp) {
    const PairValidation pair{certificate, issuer, trust, window, crls, responses};
    auto result = pair.check({});
    const bool has_resolver = options_.historical_provider || !options_.allowed_network_origins.empty();
    if (result.status == Status::revoked || window.reference > window.available_by ||
        (options_.cache_directory.empty() && (!has_resolver || !requests_left_ || result.status == Status::good))) return result.status;

    const auto query = make_query(certificate, issuer, window);
    std::vector<Material> material;
    const auto name = cache_name(query);
    const auto diagnose = [&](std::string_view source, const std::exception& error) {
        stamp.diagnostics.push_back(std::string(source) + ": " + error.what());
    };
    if (!options_.cache_directory.empty()) {
        try {
            std::vector<EidasRevocationArtifact> cached;
            const auto path = options_.cache_directory / name;
            if (std::filesystem::exists(std::filesystem::symlink_status(path))) {
                const LockedCacheDirectory cache(options_.cache_directory, lock_name);
                cached = read_cache(path, options_);
            }
            for (auto& artifact : cached) add_material(material, std::move(artifact), Source::cache, options_);
            if (!material.empty()) result = pair.check(material);
        } catch (const std::exception& error) {
            diagnose("Historical revocation cache read", error);
        }
    }
    if (result.status == Status::indeterminate && requests_left_ && options_.historical_provider) {
        --requests_left_;
        try {
            auto supplied = options_.historical_provider(query);
            if (supplied.size() > options_.max_artifacts_per_query) {
                stamp.diagnostics.emplace_back("Historical revocation provider exceeded its artifact count limit");
            }
            const auto count = std::min(supplied.size(), options_.max_artifacts_per_query);
            for (auto& artifact : std::span(supplied).first(count)) {
                add_material(material, std::move(artifact), Source::historical_provider, options_);
            }
            result = pair.check(material);
        } catch (const std::exception& error) {
            diagnose("Historical revocation provider", error);
        }
    }
#ifdef CYDOCLAB_EIDAS_REVOCATION_FETCH_ENABLED
    if (result.status == Status::indeterminate && !options_.allowed_network_origins.empty()) {
        const auto network_artifact_limit = material.size() + options_.max_artifacts_per_query;
        bool received_response = false;
        const auto fetch = [&](Kind kind, const std::vector<std::string>& urls) {
            std::vector<std::uint8_t> request;
            for (const auto& url : urls) {
                if (!requests_left_ || material.size() >= network_artifact_limit) break;
                const auto endpoint_origin = origin(url);
                if (endpoint_origin.empty() || std::ranges::none_of(options_.allowed_network_origins,
                    [&](const auto& allowed) { return origin(allowed + "/") == endpoint_origin; })) continue;
                --requests_left_;
                try {
                    if (kind == Kind::ocsp && request.empty()) request = ocsp_request(certificate, issuer);
                    auto der = kind == Kind::crl ? download_list(url, options_.max_artifact_bytes, options_.request_timeout, false) :
                        download_ocsp(url, request, options_.max_artifact_bytes, options_.request_timeout);
                    received_response = true;
                    add_material(material, {kind, std::move(der)}, Source::certificate_endpoint, options_);
                } catch (const std::exception& error) {
                    diagnose("TSA revocation endpoint " + endpoint_origin, error);
                }
            }
        };
        fetch(Kind::crl, query.crl_urls);
        fetch(Kind::ocsp, query.ocsp_urls);
        if (!material.empty()) result = pair.check(material);
        if (received_response && result.status == Status::indeterminate) {
            stamp.diagnostics.emplace_back("TSA revocation endpoints returned no authenticated proof for this certificate at genTime");
        }
    }
#endif
    if (result.status != Status::good && result.status != Status::revoked) return result.status;

    std::vector<const EidasRevocationArtifact*> proofs;
    bool new_proof = false;
    for (const auto index : result.evidence) {
        if (index < crls.size()) continue;
        const auto& used = material.at(index - crls.size());
        if (std::ranges::find(proofs, &used.artifact) != proofs.end()) continue;
        proofs.push_back(&used.artifact);
        new_proof |= used.source != Source::cache;
        stamp.recovered_revocation_evidence.push_back({used.artifact.kind, used.source, used.sha256,
            query.certificate_sha256, query.issuer_sha256});
    }
    if (new_proof && !options_.cache_directory.empty()) {
        try {
            write_cache(name, proofs, options_);
        } catch (const std::exception& error) {
            diagnose("Historical revocation cache write", error);
        }
    }
    return result.status;
}

} // namespace cydoclab::detail::eidas
