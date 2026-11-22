#pragma once

#include <chrono>
#include <string_view>

#include <cydoclab/document.hpp>

namespace cydoclab::detail::eidas {

bool transport_url(std::string_view url, bool https_only);
std::vector<std::uint8_t> download_list(std::string_view url, std::size_t max_bytes, std::chrono::seconds timeout,
                                        bool national);
std::vector<std::uint8_t> download_ocsp(std::string_view url, std::span<const std::uint8_t> der,
                                        std::size_t max_bytes, std::chrono::seconds timeout);

} // namespace cydoclab::detail::eidas
