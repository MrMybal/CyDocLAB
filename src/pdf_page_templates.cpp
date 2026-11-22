#include "pdf_page_templates.hpp"

#include <algorithm>

#include <qpdf/QPDFFormFieldObjectHelper.hh>

namespace cydoclab::detail {
namespace {

using Object = QPDFObjectHandle;
using Refs = std::set<PdfObjectRef>;

void charge(std::size_t& remaining) {
    if (remaining == 0) throw Error(ErrorCode::limit, "Page template comparison reached its traversal limit");
    --remaining;
}

void find_template(Object tree, std::string_view name, std::optional<Object>& result,
                   Refs& seen, std::size_t& remaining, unsigned depth = 0) {
    charge(remaining);
    if (!tree.isDictionary() || depth >= 64 || (tree.isIndirect() && !seen.insert(mdp_ref(tree)).second)) {
        throw Error(ErrorCode::malformed, "The signed page template name tree is malformed");
    }
    auto names = tree.getKey("/Names");
    auto kids = tree.getKey("/Kids");
    if (names.isArray() && kids.isNull() && names.getArrayNItems() % 2 == 0) {
        for (int index = 0; index < names.getArrayNItems(); index += 2) {
            charge(remaining);
            auto key = names.getArrayItem(index);
            if (!key.isString()) throw Error(ErrorCode::malformed, "The signed page template key is malformed");
            if (key.getStringValue() != name && key.getUTF8Value() != name) continue;
            auto page = names.getArrayItem(index + 1);
            if (result) {
                if (!page.isIndirect() || !result->isIndirect() || mdp_ref(page) != mdp_ref(*result)) {
                    throw Error(ErrorCode::malformed, "The signed page template name is ambiguous");
                }
            } else {
                result = page;
            }
        }
    } else if (kids.isArray() && names.isNull()) {
        for (int index = 0; index < kids.getArrayNItems(); ++index) {
            find_template(kids.getArrayItem(index), name, result, seen, remaining, depth + 1);
        }
    } else {
        throw Error(ErrorCode::malformed, "The signed page template name tree is malformed");
    }
}

Object inherited_page_key(Object page, const char* key) {
    Refs visited;
    for (unsigned depth = 0; page.isDictionary() && depth < 64; ++depth) {
        if (page.isIndirect() && !visited.insert(mdp_ref(page)).second) break;
        auto value = page.getKey(key);
        if (!value.isNull()) return value;
        page = page.getKey("/Parent");
        if (page.isNull()) return Object::newNull();
    }
    throw Error(ErrorCode::malformed, "A template or its copy has an invalid page ancestry");
}

bool entries_equal(Object before, Object after, MdpObjectComparison& comparison,
                   std::initializer_list<std::string_view> ignored) {
    auto keys = before.getKeys();
    keys.merge(after.getKeys());
    for (const auto& key : keys) {
        if (std::ranges::find(ignored, key) == ignored.end() && !comparison.equal(before.getKey(key), after.getKey(key))) {
            return false;
        }
    }
    return true;
}

bool matching_name(std::string_view source, std::string_view target, std::string_view model, std::size_t page_index) {
    if (source.empty() || target.empty()) return false;
    const auto tail = "." + std::string(model) + "." + std::string(source);
    return source == target || target == "P" + std::to_string(page_index) + tail ||
        target == "P" + std::to_string(page_index + 1) + tail;
}

Object field_for_widget(Object widget) {
    if (widget.getKey("/T").isString()) return widget;
    auto parent = widget.getKey("/Parent");
    if (!parent.isIndirect() || !parent.isDictionary() || !parent.getKey("/T").isString()) {
        throw Error(ErrorCode::unsupported, "A template widget has an unsupported field structure");
    }
    return parent;
}

bool compare_field(Object source_widget, Object target_widget, std::string_view name, std::size_t page_index,
                   MdpObjectComparison& comparison, PageTemplateMatch& match, std::size_t& budget) {
    auto source = field_for_widget(source_widget);
    auto target = field_for_widget(target_widget);
    if (mdp_ref(target) != mdp_ref(target_widget)) {
        auto children = target.getKey("/Kids");
        bool linked = false;
        for (int index = 0; children.isArray() && index < children.getArrayNItems(); ++index) {
            auto child = children.getArrayItem(index);
            linked |= child.isIndirect() && mdp_ref(child) == mdp_ref(target_widget);
        }
        if (!linked) return false;
    }
    QPDFFormFieldObjectHelper old(source), now(target);
    if (!matching_name(old.getFullyQualifiedName(), now.getFullyQualifiedName(), name, page_index) ||
        old.getFieldType() != now.getFieldType() || (!old.getValue().isNull() && old.getFieldType() == "/Sig")) {
        return false;
    }
    if (!entries_equal(source, target, comparison, {"/T", "/Parent", "/Kids", "/P"})) return false;
    for (const auto* key : {"/FT", "/Ff", "/V", "/DV", "/DA", "/Q", "/Opt", "/MaxLen"}) {
        if (!comparison.equal(old.getInheritableFieldValue(key), now.getInheritableFieldValue(key))) return false;
    }
    match.terminal_fields.insert(mdp_ref(target));
    bool terminal = true;
    Refs lineage;
    while (!target.isNull()) {
        charge(budget);
        if (!target.isIndirect() || !target.isDictionary() || !lineage.insert(mdp_ref(target)).second) return false;
        if (!terminal) {
            const auto keys = target.getKeys();
            if (!std::ranges::all_of(keys, [](const auto& key) { return key == "/T" || key == "/Parent" || key == "/Kids"; })) {
                throw Error(ErrorCode::unsupported, "The copied field has an unsupported ancestor dictionary");
            }
        }
        match.fields.insert(mdp_ref(target));
        terminal = false;
        target = target.getKey("/Parent");
    }
    return true;
}

bool compare_annotations(Object model, Object page, std::string_view name, std::size_t page_index,
                         MdpObjectComparison& comparison, PageTemplateMatch& match, std::size_t& budget) {
    auto before = model.getKey("/Annots");
    auto after = page.getKey("/Annots");
    if ((!before.isNull() && !before.isArray()) || (!after.isNull() && !after.isArray())) return false;
    const auto count = before.isArray() ? before.getArrayNItems() : 0;
    if (count != (after.isArray() ? after.getArrayNItems() : 0)) return false;
    if (after.isIndirect()) match.objects.insert(mdp_ref(after));
    for (int index = 0; index < count; ++index) {
        charge(budget);
        auto original = before.getArrayItem(index);
        auto copy = after.getArrayItem(index);
        if (!original.isDictionary() || !copy.isDictionary() || !copy.isIndirect()) return false;
        auto parent = copy.getKey("/P");
        if (!parent.isNull() && (!parent.isIndirect() || mdp_ref(parent) != mdp_ref(page))) return false;
        auto subtype = original.getKey("/Subtype");
        const bool widget = subtype.isNameAndEquals("/Widget");
        if (!copy.getKey("/Subtype").isName() || subtype.unparseResolved() != copy.getKey("/Subtype").unparseResolved()) return false;
        if (widget) {
            if (!entries_equal(original, copy, comparison, {"/T", "/Parent", "/Kids", "/P"}) ||
                !compare_field(original, copy, name, page_index, comparison, match, budget)) return false;
        } else if (!entries_equal(original, copy, comparison, {"/P"})) {
            return false;
        }
        match.objects.insert(mdp_ref(copy));
    }
    return true;
}

} // namespace

std::optional<PageTemplateMatch> compare_page_template(
    QPDF& signed_pdf, Object page, std::size_t page_index, std::size_t& nodes, std::size_t& stream_bytes) {
    auto marker = page.getKey("/TemplateInstantiated");
    if (!marker.isName() || marker.isIndirect()) return {};
    const auto name = marker.getName().substr(1);
    auto dictionary = signed_pdf.getRoot().getKey("/Names");
    if (dictionary.isNull()) return {};
    if (!dictionary.isDictionary()) throw Error(ErrorCode::malformed, "The signed name dictionary is malformed");
    std::optional<Object> model;
    for (const auto* tree_name : {"/Templates", "/Pages"}) {
        auto tree = dictionary.getKey(tree_name);
        if (tree.isNull()) continue;
        Refs visited;
        find_template(tree, name, model, visited, nodes);
    }
    if (!model || !model->isIndirect() || !model->isDictionary()) return {};
    const auto type = model->getKey("/Type");
    if (!type.isNameAndEquals("/Page") && !type.isNameAndEquals("/Template")) return {};
    auto source = *model;
    MdpObjectComparison comparison(nodes, stream_bytes);
    if (!entries_equal(source, page, comparison,
        {"/Type", "/Parent", "/TemplateInstantiated", "/Annots", "/Resources", "/MediaBox", "/CropBox", "/Rotate"})) return {};
    for (const auto* key : {"/Resources", "/MediaBox", "/CropBox", "/Rotate"}) {
        auto left = inherited_page_key(source, key);
        auto right = inherited_page_key(page, key);
        if (std::string_view(key) == "/CropBox") {
            if (left.isNull()) left = inherited_page_key(source, "/MediaBox");
            if (right.isNull()) right = inherited_page_key(page, "/MediaBox");
        } else if (std::string_view(key) == "/Rotate") {
            if (left.isNull()) left = Object::newInteger(0);
            if (right.isNull()) right = Object::newInteger(0);
        }
        if (!comparison.equal(left, right)) return {};
    }
    PageTemplateMatch result;
    result.instance = {name, mdp_ref(source), mdp_ref(page)};
    result.objects.insert(mdp_ref(page));
    if (!compare_annotations(source, page, name, page_index, comparison, result, nodes)) return {};
    result.objects.insert(result.fields.begin(), result.fields.end());
    result.objects.insert(comparison.target_refs().begin(), comparison.target_refs().end());
    return result;
}

} // namespace cydoclab::detail
