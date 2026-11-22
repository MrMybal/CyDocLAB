#include "eidas_download.hpp"

#include <algorithm>
#include <memory>

#include <curl/curl.h>

namespace cydoclab::detail::eidas {
namespace {

struct Transfer {
    std::vector<std::uint8_t> body;
    std::size_t limit;
    bool limit_reached = false;
};

std::size_t write_body(char* data, std::size_t size, std::size_t count, void* context) noexcept {
    auto& transfer = *static_cast<Transfer*>(context);
    if (size == 0 || count == 0) return 0;
    if (count > (transfer.limit - transfer.body.size()) / size) {
        transfer.limit_reached = true;
        return 0;
    }
    const auto length = size * count;
    const auto* start = reinterpret_cast<const std::uint8_t*>(data);
    try {
        transfer.body.insert(transfer.body.end(), start, start + length);
    } catch (...) {
        return 0;
    }
    return length;
}

void initialize_curl() {
    // Keep libcurl initialized for the process. Other components may also be using it.
    static const auto result = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (result != CURLE_OK) throw Error(ErrorCode::io, "Unable to initialize libcurl for eIDAS");
}

std::string publication_host(std::string_view url) {
    const bool https = url.starts_with("https://");
    url.remove_prefix(https ? 8 : 7);
    auto host = std::string(url.substr(0, url.find('/')));
    for (char& c : host) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    if (host.starts_with("www.")) host.erase(0, 4);
    if (host.ends_with(https ? ":443" : ":80")) host.erase(host.rfind(':'));
    return host;
}

template <typename T>
void option(CURL* curl, CURLoption setting, T value) {
    if (curl_easy_setopt(curl, setting, value) != CURLE_OK) {
        throw Error(ErrorCode::io, "Unable to configure the eIDAS HTTP transport");
    }
}

} // namespace

bool transport_url(std::string_view url, bool https_only) {
    if (url.size() > 4096 || url.find_first_of("\\#") != std::string_view::npos ||
        std::ranges::any_of(url, [](unsigned char c) { return c < 0x21 || c > 0x7e; })) return false;
    if (url.starts_with("https://")) url.remove_prefix(8);
    else if (!https_only && url.starts_with("http://")) url.remove_prefix(7);
    else return false;
    const auto path = url.find('/');
    if (path == std::string_view::npos || path == 0) return false;
    const auto authority = url.substr(0, path);
    constexpr std::string_view host_characters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-:";
    return authority.find_first_not_of(host_characters) == std::string_view::npos &&
        authority.front() != '.' && authority.front() != ':';
}

namespace {

std::vector<std::uint8_t> download(std::string_view url, std::size_t max_bytes, std::chrono::seconds timeout, bool national,
                                   std::span<const std::uint8_t> ocsp = {}) {
    initialize_curl();
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(nullptr, curl_slist_free_all);
    const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> request(curl_easy_init(), curl_easy_cleanup);
    if (!request) throw Error(ErrorCode::io, "Unable to open the eIDAS HTTP transport");
    std::string address(url);
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    Transfer transfer{{}, max_bytes};
    auto* curl = request.get();
    option(curl, CURLOPT_FOLLOWLOCATION, 0L);
    option(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    option(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    option(curl, CURLOPT_NOSIGNAL, 1L);
    option(curl, CURLOPT_USERAGENT, "CyDocLab eIDAS");
    option(curl, CURLOPT_WRITEFUNCTION, write_body);
    option(curl, CURLOPT_WRITEDATA, &transfer);
    option(curl, CURLOPT_MAXFILESIZE_LARGE, static_cast<curl_off_t>(max_bytes));
    if (!ocsp.empty()) {
        for (auto* header : {"Content-Type: application/ocsp-request", "Accept: application/ocsp-response"}) {
            auto* updated = curl_slist_append(headers.get(), header);
            if (!updated) throw Error(ErrorCode::io, "Unable to allocate OCSP request headers");
            headers.release();
            headers.reset(updated);
        }
        option(curl, CURLOPT_HTTPHEADER, headers.get());
        option(curl, CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(ocsp.size()));
        option(curl, CURLOPT_POSTFIELDS, reinterpret_cast<const char*>(ocsp.data()));
    }
    for (unsigned redirects = 0; ; ++redirects) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (remaining.count() <= 0) throw Error(ErrorCode::io, "eIDAS HTTP transport timed out");
        option(curl, CURLOPT_URL, address.c_str());
        option(curl, CURLOPT_PROTOCOLS_STR, address.starts_with("https://") ? "https" : "http");
        option(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(remaining.count()));
        const auto result = curl_easy_perform(curl);
        if (transfer.limit_reached || result == CURLE_FILESIZE_EXCEEDED) throw Error(ErrorCode::limit, "eIDAS response exceeds its byte limit");
        if (result != CURLE_OK) throw Error(ErrorCode::io, std::string("eIDAS HTTP transport: ") + curl_easy_strerror(result));
        long status = 0;
        if (curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status) != CURLE_OK) {
            throw Error(ErrorCode::io, "Unable to read the eIDAS HTTP response status");
        }
        if (status == 200) {
            if (transfer.body.empty()) throw Error(ErrorCode::malformed, "Empty eIDAS response body");
            return std::move(transfer.body);
        }
        char* redirected = nullptr;
        if (!national || redirects == 3 || status < 300 || status >= 400 ||
            curl_easy_getinfo(curl, CURLINFO_REDIRECT_URL, &redirected) != CURLE_OK || !redirected ||
            !transport_url(redirected, true) || publication_host(url) != publication_host(redirected)) {
            throw Error(ErrorCode::io, "Unexpected HTTP status or disallowed redirect: " + std::to_string(status));
        }
        address = redirected;
        transfer.body.clear();
    }
}

} // namespace

std::vector<std::uint8_t> download_list(std::string_view url, std::size_t max_bytes, std::chrono::seconds timeout, bool national) {
    return download(url, max_bytes, timeout, national);
}

std::vector<std::uint8_t> download_ocsp(std::string_view url, std::span<const std::uint8_t> der,
                                        std::size_t max_bytes, std::chrono::seconds timeout) {
    return download(url, max_bytes, timeout, false, der);
}

} // namespace cydoclab::detail::eidas
