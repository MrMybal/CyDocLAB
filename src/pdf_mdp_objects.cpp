#include "pdf_mdp_objects.hpp"

#include <qpdf/Buffer.hh>

namespace cydoclab::detail {

MdpObjectComparison::MdpObjectComparison(std::size_t& nodes, std::size_t& stream_bytes,
                                         const std::set<PdfObjectRef>* changed)
    : nodes_(nodes), stream_bytes_(stream_bytes), changed_(changed) {}

bool MdpObjectComparison::equal(QPDFObjectHandle before, QPDFObjectHandle after) {
    visited_.clear();
    return compare(before, after, 0);
}

bool MdpObjectComparison::compare(QPDFObjectHandle before, QPDFObjectHandle after, unsigned depth) {
    if (nodes_ == 0 || depth >= 64) throw Error(ErrorCode::limit, "MDP object comparison reached its traversal limit");
    --nodes_;
    if (after.isIndirect()) targets_.insert(mdp_ref(after));
    if (before.isIndirect() && after.isIndirect() && !visited_.insert({mdp_ref(before), mdp_ref(after)}).second) return true;
    if (before.isNumber() && after.isNumber()) {
        if (before.isInteger() && after.isInteger()) return before.getIntValue() == after.getIntValue();
        return before.unparseResolved() == after.unparseResolved();
    }
    if (before.getTypeCode() != after.getTypeCode()) return false;
    if (before.isArray()) {
        if (before.getArrayNItems() != after.getArrayNItems()) return false;
        for (int index = 0; index < before.getArrayNItems(); ++index) {
            if (!compare(before.getArrayItem(index), after.getArrayItem(index), depth + 1)) return false;
        }
        return true;
    }
    const bool stream = before.isStream();
    if (before.isDictionary() || stream) {
        auto left = stream ? before.getDict() : before;
        auto right = stream ? after.getDict() : after;
        const auto keys = left.getKeys();
        if (keys != right.getKeys()) return false;
        for (const auto& key : keys) {
            if (!compare(left.getKey(key), right.getKey(key), depth + 1)) return false;
        }
        if (!stream || (changed_ && before.isIndirect() && after.isIndirect() &&
            mdp_ref(before) == mdp_ref(after) && !changed_->contains(mdp_ref(after)))) return true;
        if (!left.getKey("/F").isNull() || !right.getKey("/F").isNull()) {
            throw Error(ErrorCode::unsupported, "MDP comparison cannot verify an external stream");
        }
        auto length = left.getKey("/Length");
        if (!length.isInteger() || length.getIntValue() < 0 ||
            static_cast<std::uint64_t>(length.getIntValue()) > stream_bytes_ / 2) {
            throw Error(ErrorCode::limit, "MDP stream comparison reached its byte limit");
        }
        const auto old_data = before.getRawStreamData();
        const auto new_data = after.getRawStreamData();
        const auto size = static_cast<std::size_t>(length.getIntValue());
        if (old_data->getSize() != size || new_data->getSize() != size) {
            throw Error(ErrorCode::malformed, "MDP comparison found an inconsistent stream length");
        }
        stream_bytes_ -= size * 2;
        return std::string_view(old_data->data(), size) == std::string_view(new_data->data(), size);
    }
    return before.unparseResolved() == after.unparseResolved();
}

} // namespace cydoclab::detail
