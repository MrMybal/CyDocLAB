#include <cydoclab/eidas.hpp>

namespace cydoclab {
namespace {
[[noreturn]] void disabled() {
    throw Error(ErrorCode::unsupported, "eIDAS trusted-list support was disabled at build time");
}
} // namespace

EidasTrustStore EidasTrustStore::load(const EidasTrustOptions&) { disabled(); }
std::chrono::sys_seconds EidasTrustStore::lists_as_of() const { disabled(); }
const EidasListEvidence& EidasTrustStore::lotl() const { disabled(); }
std::span<const EidasListPointer> EidasTrustStore::pointers() const { disabled(); }
std::span<const EidasListEvidence> EidasTrustStore::lists() const { disabled(); }
EidasQualification EidasTrustStore::assess_certificate(std::span<const std::uint8_t>,
    std::span<const std::vector<std::uint8_t>>, std::chrono::sys_seconds, EidasCertificateKind) const { disabled(); }

} // namespace cydoclab
