#pragma once

#include <set>

#include "pdf_detail.hpp"

namespace cydoclab::detail {

inline PdfObjectRef mdp_ref(const QPDFObjectHandle& object) {
    const auto id = object.getObjGen();
    return {id.getObj(), id.getGen()};
}

// Compares the resolved object graph without executing filters or following external resources.
class MdpObjectComparison {
public:
    MdpObjectComparison(std::size_t& nodes, std::size_t& stream_bytes, const std::set<PdfObjectRef>* changed = nullptr);
    bool equal(QPDFObjectHandle before, QPDFObjectHandle after);
    const std::set<PdfObjectRef>& target_refs() const { return targets_; }

private:
    bool compare(QPDFObjectHandle before, QPDFObjectHandle after, unsigned depth);
    std::size_t& nodes_;
    std::size_t& stream_bytes_;
    const std::set<PdfObjectRef>* changed_;
    std::set<std::pair<PdfObjectRef, PdfObjectRef>> visited_;
    std::set<PdfObjectRef> targets_;
};

} // namespace cydoclab::detail
