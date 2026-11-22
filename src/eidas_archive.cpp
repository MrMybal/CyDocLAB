#include "eidas_archive_detail.hpp"

#include <algorithm>

#include <miniz.h>

namespace cydoclab::detail::eidas {
namespace {

constexpr std::string_view asic_ns = "http://uri.etsi.org/02918/v1.2.1#";
constexpr std::string_view ds_ns = "http://www.w3.org/2000/09/xmldsig#";
constexpr std::string_view media_type = "application/vnd.etsi.asic-e+zip";
constexpr std::string_view timestamp_type = "application/vnd.etsi.timestamp-token";

bool valid_path(std::string_view name) {
    if (name.empty() || name.size() > 1024 ||
        name.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._/") != name.npos) return false;
    while (true) {
        const auto slash = name.find('/');
        const auto component = name.substr(0, slash);
        if (component.empty() || component == "." || component == "..") return false;
        if (slash == name.npos) return true;
        name.remove_prefix(slash + 1);
    }
}

class ArchiveZip {
public:
    explicit ArchiveZip(std::span<const std::uint8_t> bytes) {
        if (!mz_zip_reader_init_mem(&zip_, bytes.data(), bytes.size(), 0)) {
            throw Error(ErrorCode::malformed, "Invalid ASiC-E ZIP directory");
        }
    }
    ~ArchiveZip() { mz_zip_reader_end(&zip_); }
    ArchiveZip(const ArchiveZip&) = delete;
    ArchiveZip& operator=(const ArchiveZip&) = delete;

    ArchiveEntries decode(const EidasArchiveOptions& options) {
        ArchiveEntries entries;
        auto remaining = options.max_decoded_bytes;
        const auto count = mz_zip_reader_get_num_files(&zip_);
        if (count > options.max_entries) throw Error(ErrorCode::limit, "ASiC-E ZIP entry count exceeds the configured limit");
        bool has_mimetype = false;
        for (mz_uint i = 0; i < count; ++i) {
            mz_zip_archive_file_stat info{};
            if (!mz_zip_reader_file_stat(&zip_, i, &info)) throw Error(ErrorCode::malformed, "Invalid ASiC-E ZIP entry");
            const auto length = mz_zip_reader_get_filename(&zip_, i, nullptr, 0);
            if (length < 2 || length > 1025) throw Error(ErrorCode::malformed, "Invalid ASiC-E ZIP entry name length");
            std::string name(length, '\0');
            if (mz_zip_reader_get_filename(&zip_, i, name.data(), length) != length) {
                throw Error(ErrorCode::malformed, "Unable to read the ASiC-E ZIP entry name");
            }
            name.pop_back();
            if (info.m_is_directory && name.ends_with('/')) name.pop_back();
            if (!valid_path(name)) throw Error(ErrorCode::malformed, "Unsafe or unsupported entry path in ASiC-E ZIP");
            if (info.m_is_directory) continue;
            if (!info.m_is_supported || info.m_is_encrypted || (info.m_method != 0 && info.m_method != MZ_DEFLATED)) {
                throw Error(ErrorCode::unsupported, "Unsupported compression or encryption in ASiC-E ZIP");
            }
            if (info.m_uncomp_size > options.max_entry_bytes || info.m_uncomp_size > remaining) {
                throw Error(ErrorCode::limit, "ASiC-E ZIP decompression budget exceeded");
            }
            if (!mz_zip_validate_file(&zip_, i, MZ_ZIP_FLAG_VALIDATE_HEADERS_ONLY)) {
                throw Error(ErrorCode::malformed, "Inconsistent ASiC-E ZIP entry headers");
            }
            const auto [entry, inserted] = entries.try_emplace(std::move(name));
            if (!inserted) throw Error(ErrorCode::malformed, "Duplicate ASiC-E ZIP entry");
            auto& data = entry->second;
            data.resize(static_cast<std::size_t>(info.m_uncomp_size));
            remaining -= data.size();
            if (!mz_zip_reader_extract_to_mem(&zip_, i, data.data(), data.size(), 0)) {
                throw Error(ErrorCode::integrity, "Could not validate the ASiC-E ZIP entry bytes");
            }
            if (entry->first == "mimetype") {
                has_mimetype = info.m_method == 0 && info.m_local_header_ofs == 0 && std::ranges::equal(data, media_type);
            }
        }
        if (!has_mimetype) throw Error(ErrorCode::malformed, "ASiC-E mimetype must be the first stored ZIP entry");
        return entries;
    }

private:
    mz_zip_archive zip_{};
};

struct Manifest {
    EidasArchiveTimestamp result;
    bool renewal = false;
    std::optional<std::string> rootfile;
    std::size_t earlier_tokens = 0;
};

Manifest read_manifest(const ArchiveEntries& entries, const std::string& name, const EidasArchiveOptions& options) {
    const auto xml = parse_eidas_xml(entries.at(name));
    const auto* root = xmlDocGetRootElement(xml.get());
    if (!element(root, asic_ns, "ASiCManifest")) throw Error(ErrorCode::malformed, "Invalid ASiC manifest root");
    Manifest manifest;
    manifest.result.manifest = name;
    manifest.renewal = name.starts_with("META-INF/ASiCArchiveManifest");
    const auto* sig = child(root, asic_ns, "SigReference", true);
    auto token = attribute(sig, "URI");
    const auto mime = attribute(sig, "MimeType");
    if (!valid_path(token) || !token.starts_with("META-INF/") || !token.ends_with(".tst") ||
        !entries.contains(token) || (!mime.empty() && mime != timestamp_type)) {
        throw Error(ErrorCode::malformed, "ASiC manifest has an invalid timestamp reference");
    }
    manifest.result.token = std::move(token);
    std::size_t count = 0;
    std::set<std::string> covered;
    for (auto* node = root->children; node; node = node->next) {
        if (node->type != XML_ELEMENT_NODE || node == sig) continue;
        if (++count > options.max_entries) throw Error(ErrorCode::limit, "Too many ASiC manifest data references");
        if (!element(node, asic_ns, "DataObjectReference")) throw Error(ErrorCode::unsupported, "Unsupported ASiC manifest element");
        auto uri = attribute(node, "URI");
        if (!valid_path(uri) || uri == name || uri == manifest.result.token || !entries.contains(uri) || !covered.insert(uri).second) {
            throw Error(ErrorCode::integrity, "Invalid, missing or duplicate ASiC data reference");
        }
        for (auto* part = node->children; part; part = part->next) {
            if (part->type == XML_ELEMENT_NODE && !element(part, ds_ns, "DigestMethod") && !element(part, ds_ns, "DigestValue")) {
                throw Error(ErrorCode::unsupported, "Unsupported ASiC data reference transform");
            }
        }
        if (!xml_digest_matches(entries.at(uri), node)) throw Error(ErrorCode::integrity, "ASiC entry digest mismatch: " + uri);
        const auto rootfile = attribute(node, "Rootfile");
        if (rootfile == "true" || rootfile == "1") {
            if (manifest.rootfile) throw Error(ErrorCode::malformed, "Multiple ASiC renewal rootfiles");
            manifest.rootfile = uri;
        } else if (!rootfile.empty() && rootfile != "false" && rootfile != "0") {
            throw Error(ErrorCode::malformed, "Invalid ASiC rootfile flag");
        }
        if (uri.ends_with(".tst")) ++manifest.earlier_tokens;
        manifest.result.covered_entries.push_back(std::move(uri));
    }
    return manifest;
}

struct ArchiveLists {
    EidasListEvidence evidence;
    std::vector<EidasListPointer> pointers;
};

TrustData verify_xml(EidasArchiveReport& report, const ArchiveEntries& entries,
                     std::span<const std::string> root_objects, const EidasArchiveOptions& options, Time as_of) {
    std::vector<std::string> pins;
    for (const auto& pin : options.historical_lotl_signer_sha256) pins.push_back(checked_pin(pin));
    std::vector<ArchiveLists> lotls;
    std::string territory;
    for (const auto& name : root_objects) {
        const auto& bytes = entries.at(name);
        const SignedListXml xml(bytes, options.max_xml_nodes, canonical_limit(options.max_entry_bytes));
        const auto* scheme = child(xml.root(), tsl_ns, "SchemeInformation", true);
        const auto type = text(child(scheme, tsl_ns, "TSLType", true));
        if (type == lotl_type) {
            auto evidence = authenticate_list(sha256(bytes), xml, lotl_type, "EU", name, pins, as_of, {}, true);
            lotls.push_back({std::move(evidence), read_pointers(xml)});
        } else if (type == national_type && report.original_entry.empty()) {
            territory = text(child(scheme, tsl_ns, "SchemeTerritory", true));
            if (!country_code(territory) || territory == "EU" ||
                (options.expected_territory && territory != *options.expected_territory)) {
                throw Error(ErrorCode::integrity, "Unexpected original TSL territory in ASiC-E archive");
            }
            report.original_entry = name;
        } else {
            throw Error(ErrorCode::malformed, "Expected one national TSL and two historical LOTLs");
        }
    }
    if (lotls.size() != 2 || report.original_entry.empty()) throw Error(ErrorCode::malformed, "Incomplete historical TSL archive");
    std::ranges::sort(lotls, {}, [](const auto& list) { return list.evidence.sequence; });
    auto& before = lotls[0];
    auto& after = lotls[1];
    if (after.evidence.sequence <= before.evidence.sequence || after.evidence.sequence - before.evidence.sequence != 1 ||
        after.evidence.issued <= before.evidence.issued) {
        throw Error(ErrorCode::integrity, "Historical LOTL snapshots are not consecutive and chronologically ordered");
    }
    const auto pointer_for = [&](const auto& lotl) -> const EidasListPointer& {
        const auto pointer = std::ranges::find(lotl.pointers, territory, &EidasListPointer::territory);
        if (pointer == lotl.pointers.end() || std::ranges::count(lotl.pointers, territory, &EidasListPointer::territory) != 1) {
            throw Error(ErrorCode::integrity, "Historical LOTL does not uniquely authorize the original TSL territory");
        }
        return *pointer;
    };
    auto pointer = pointer_for(before);
    const auto& following_pointer = pointer_for(after);
    std::erase_if(pointer.signer_sha256, [&](const auto& pin) {
        return std::ranges::find(following_pointer.signer_sha256, pin) == following_pointer.signer_sha256.end();
    });
    if (pointer.signer_sha256.empty()) throw Error(ErrorCode::integrity, "Historical LOTLs do not establish TSL signer continuity");
    TrustData trusted;
    trusted.as_of = as_of;
    trusted.max_path_candidates = EidasTrustOptions{}.max_path_candidates;
    trusted.lotl = before.evidence;
    trusted.pointers = {pointer};
    const auto& original = entries.at(report.original_entry);
    add_national_list(trusted, pointer, original, options.max_xml_nodes, options.max_entry_bytes);
    const auto& tsl = trusted.lists.front();
    if (!tsl.historical_through || before.evidence.issued > tsl.issued || before.evidence.next_update <= tsl.issued ||
        tsl.issued >= after.evidence.issued) {
        throw Error(ErrorCode::integrity, "Historical LOTLs do not bracket the signed closure date");
    }
    report.preceding_lotl = std::move(before.evidence);
    report.following_lotl = std::move(after.evidence);
    report.original_tsl = tsl;
    report.original_xml = original;
    return trusted;
}

} // namespace
} // namespace cydoclab::detail::eidas

namespace cydoclab::detail {

struct EidasArchiveAccess {
    static const eidas::TrustData* data(const EidasTrustStore* trust) {
        return trust ? &trust->impl_->data : nullptr;
    }

    static EidasTrustStore store(eidas::TrustData data) {
        auto impl = std::make_shared<EidasTrustStore::Impl>();
        impl->data = std::move(data);
        return EidasTrustStore(std::move(impl));
    }
};

} // namespace cydoclab::detail

namespace cydoclab {

EidasArchiveReport validate_eidas_archive(const Document& archive, const EidasArchiveOptions& options) {
    using namespace detail::eidas;
    if (options.historical_lotl_signer_sha256.empty() || options.historical_lotl_signer_sha256.size() > 64 ||
        options.max_xml_nodes == 0 || options.max_timestamps == 0 || options.max_timestamps > 64 ||
        (options.expected_territory && (!country_code(*options.expected_territory) || *options.expected_territory == "EU"))) {
        throw Error(ErrorCode::invalid_argument, "Archive validation requires historical LOTL pins and bounded XML and timestamps");
    }
    if (archive.bytes().size() > options.max_archive_bytes) throw Error(ErrorCode::limit, "ASiC-E archive exceeds its byte limit");
    const auto entries = ArchiveZip(archive.bytes()).decode(options);
    std::vector<std::string> objects;
    std::set<std::string> tokens;
    std::vector<Manifest> manifests;
    for (const auto& [name, content] : entries) {
        if (name == "mimetype") continue;
        if (name.starts_with("META-INF/") && name.ends_with(".tst")) {
            tokens.insert(name);
        } else if (name.ends_with(".xml") &&
                   (name.starts_with("META-INF/ASiCManifest") || name.starts_with("META-INF/ASiCArchiveManifest"))) {
            if (manifests.size() >= options.max_timestamps) throw Error(ErrorCode::limit, "ASiC timestamp limit exceeded");
            manifests.push_back(read_manifest(entries, name, options));
        } else if (name.ends_with(".xml") && name.find('/') == std::string::npos) {
            objects.push_back(name);
        } else {
            throw Error(ErrorCode::unsupported, "Unexpected entry in the closed TSL archive");
        }
    }
    if (objects.size() != 3 || manifests.empty() || tokens.size() != manifests.size()) {
        throw Error(ErrorCode::malformed, "Incomplete closed TSL ASiC-E profile");
    }
    std::ranges::sort(manifests, {}, &Manifest::earlier_tokens);
    std::set<std::string> earlier(objects.begin(), objects.end());
    EidasArchiveReport result;
    result.archive_sha256 = archive.digest();
    for (std::size_t i = 0; i < manifests.size(); ++i) {
        auto& manifest = manifests[i];
        const std::set<std::string> covered(manifest.result.covered_entries.begin(), manifest.result.covered_entries.end());
        if (manifest.renewal != (i != 0) || manifest.earlier_tokens != i || tokens.erase(manifest.result.token) != 1 ||
            !std::ranges::includes(covered, earlier) ||
            std::ranges::any_of(covered, [&](const auto& entry) { return entry != "mimetype" && !earlier.contains(entry); }) ||
            (manifest.rootfile && i != 0 && *manifest.rootfile != result.timestamps.back().manifest)) {
            throw Error(ErrorCode::integrity, "Incomplete or ambiguous ASiC renewal chain");
        }
        earlier.insert(manifest.result.manifest);
        earlier.insert(manifest.result.token);
        result.timestamps.push_back(std::move(manifest.result));
    }
    const auto now = options.validation_time.value_or(std::chrono::floor<std::chrono::seconds>(std::chrono::system_clock::now()));
    auto trusted = verify_xml(result, entries, objects, options, now);
    check_archive_timestamps(result, entries, options, now,
        detail::EidasArchiveAccess::data(options.timestamp_trust.get()));
    if (result.status == EidasArchiveStatus::verified) {
        result.historical_trust = detail::EidasArchiveAccess::store(std::move(trusted));
    }
    return result;
}

} // namespace cydoclab
