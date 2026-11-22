#pragma once

#include "eidas_detail.hpp"

#include <cydoclab/eidas_archive.hpp>

namespace cydoclab::detail::eidas {

using ArchiveEntries = std::map<std::string, std::vector<std::uint8_t>, std::less<>>;

void check_archive_timestamps(EidasArchiveReport& report, const ArchiveEntries& entries,
                              const EidasArchiveOptions& options, Time as_of, const TrustData* timestamp_lists);

} // namespace cydoclab::detail::eidas
