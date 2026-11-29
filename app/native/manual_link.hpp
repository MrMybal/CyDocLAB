#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace app {

// std::filesystem supplies the platform's absolute, generic UTF-8 path.
// Encode path bytes before appending the CyDoc fragment so spaces, #, % and
// non-ASCII installation directories cannot become URL syntax.
inline std::string manual_link(const std::filesystem::path& file, std::string_view locale) {
    const auto path = std::filesystem::absolute(file).lexically_normal().generic_u8string();
    std::string url = path.starts_with(u8"//") ? "file:" :
        path.starts_with(u8"/") ? "file://" : "file:///";
    constexpr char hex[] = "0123456789ABCDEF";
    for (const auto value : path) {
        const auto byte = static_cast<unsigned char>(value);
        const bool plain = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
            (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' || byte == '.' ||
            byte == '~' || byte == '/' || byte == ':';
        if (plain) url += static_cast<char>(byte);
        else {
            url += '%';
            url += hex[byte >> 4];
            url += hex[byte & 15];
        }
    }
    url += locale == "fr" ? "#/fr/overview" : "#/en/overview";
    return url;
}

} // namespace app
