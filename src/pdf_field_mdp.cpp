#include "pdf_field_mdp.hpp"

#include <algorithm>
#include <map>

#include <qpdf/QPDFAcroFormDocumentHelper.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>

#include "pdf_mdp_objects.hpp"

namespace cydoclab::detail {
namespace {

using Object = QPDFObjectHandle;
using Refs = std::set<PdfObjectRef>;

std::optional<PdfFieldMdpPolicy> parse_policy(Object dictionary, PdfFieldMdpSource source) {
    if (!dictionary.isDictionary() || (source == PdfFieldMdpSource::transform && dictionary.isIndirect())) return {};
    auto type = dictionary.getKey("/Type");
    if (!type.isNull() && !type.isNameAndEquals(source == PdfFieldMdpSource::transform ? "/TransformParams" : "/SigFieldLock")) return {};
    auto action = dictionary.getKey("/Action");
    if (action.isIndirect()) return {};
    PdfFieldMdpPolicy result;
    result.source = source;
    if (action.isNameAndEquals("/All")) return result;
    if (action.isNameAndEquals("/Include")) result.action = PdfFieldMdpAction::include;
    else if (action.isNameAndEquals("/Exclude")) result.action = PdfFieldMdpAction::exclude;
    else return {};
    auto names = dictionary.getKey("/Fields");
    if (!names.isArray() || (source == PdfFieldMdpSource::transform && names.isIndirect())) return {};
    for (int index = 0; index < names.getArrayNItems(); ++index) {
        auto item = names.getArrayItem(index);
        if (!item.isString() || (source == PdfFieldMdpSource::transform && item.isIndirect())) return {};
        auto name = item.getUTF8Value();
        if (name.empty() || name.starts_with('.') || name.ends_with('.') || name.find("..") != std::string::npos) return {};
        result.fields.push_back(std::move(name));
    }
    std::ranges::sort(result.fields);
    result.fields.erase(std::unique(result.fields.begin(), result.fields.end()), result.fields.end());
    return result;
}

bool matches_signature(Object value, const PdfSignatureValidation& signature) {
    return value.isDictionary() && signature.dictionary_offset && value.getParsedOffset() >= 0 &&
        static_cast<std::uint64_t>(value.getParsedOffset()) == *signature.dictionary_offset &&
        (!value.isIndirect() || mdp_ref(value) == signature.object);
}

bool locked(const PdfFieldMdpPolicy& policy, std::string_view name) {
    if (policy.action == PdfFieldMdpAction::all) return true;
    const bool in_scope = std::ranges::any_of(policy.fields, [&](const auto& prefix) {
        return name == prefix || (name.starts_with(prefix) && name.size() > prefix.size() && name[prefix.size()] == '.');
    });
    return in_scope == (policy.action == PdfFieldMdpAction::include);
}

struct Field {
    QPDFFormFieldObjectHelper field;
    std::map<PdfObjectRef, Object> widgets;
};

struct Form {
    Object dictionary;
    std::map<std::string, Field> fields;
    std::map<PdfObjectRef, Refs> widget_pages;
    bool ambiguous = false;

    Form(QPDF& pdf, std::size_t& budget) : dictionary(pdf.getRoot().getKey("/AcroForm")) {
        QPDFAcroFormDocumentHelper helper(pdf);
        const auto charge = [&] {
            if (budget == 0) throw Error(ErrorCode::limit, "FieldMDP inventory reached its traversal limit");
            --budget;
        };
        for (auto& field : helper.getFormFields()) {
            charge();
            const auto name = field.getFullyQualifiedName();
            if (name.empty() || !field.getObjectHandle().isIndirect() || fields.contains(name)) {
                ambiguous = true;
                continue;
            }
            Field entry{field, {}};
            if (field.getObjectHandle().getKey("/Subtype").isNameAndEquals("/Widget")) {
                entry.widgets.emplace(mdp_ref(field.getObjectHandle()), field.getObjectHandle());
            }
            for (auto& widget : helper.getAnnotationsForField(field)) {
                charge();
                const auto& object = widget.getObjectHandle();
                if (!object.isIndirect()) ambiguous = true;
                else entry.widgets.emplace(mdp_ref(object), object);
            }
            fields.emplace(name, std::move(entry));
        }
        for (auto& page : QPDFPageDocumentHelper(pdf).getAllPages()) {
            charge();
            auto annots = page.getObjectHandle().getKey("/Annots");
            for (int index = 0; annots.isArray() && index < annots.getArrayNItems(); ++index) {
                charge();
                auto widget = annots.getArrayItem(index);
                if (widget.isIndirect() && widget.isDictionary() && widget.getKey("/Subtype").isNameAndEquals("/Widget")) {
                    widget_pages[mdp_ref(widget)].insert(mdp_ref(page.getObjectHandle()));
                }
            }
        }
    }
};

bool dictionaries_equal(Object before, Object after, MdpObjectComparison& comparison, bool field_dictionary) {
    const auto keys = before.getKeys();
    if (keys != after.getKeys()) return false;
    for (const auto& key : keys) {
        auto lhs = before.getKey(key);
        auto rhs = after.getKey(key);
        if (field_dictionary && key == "/V") continue;
        if (key == "/Parent" || key == "/P" || key == "/Kids") {
            if (lhs.unparse() != rhs.unparse()) return false;
        } else if (!comparison.equal(lhs, rhs)) return false;
    }
    return true;
}

Refs pages_of(const Form& form, PdfObjectRef widget) {
    const auto it = form.widget_pages.find(widget);
    return it == form.widget_pages.end() ? Refs{} : it->second;
}

bool fields_equal(Form& old, Form& now, Field& first, Field& second, MdpObjectComparison& comparison) {
    auto before = first.field.getObjectHandle();
    auto after = second.field.getObjectHandle();
    if (!dictionaries_equal(before, after, comparison, true) || first.widgets.size() != second.widgets.size()) return false;
    for (const auto* key : {"/FT", "/Ff", "/V", "/DV", "/DA", "/Q", "/Opt", "/MaxLen", "/RV"}) {
        auto lhs = first.field.getInheritableFieldValue(key);
        auto rhs = second.field.getInheritableFieldValue(key);
        // A SigRef can link back to the document catalog through /Data.
        if (std::string_view(key) == "/V" && first.field.getFieldType() == "/Sig") {
            if (lhs.unparse() != rhs.unparse() || lhs.unparseResolved() != rhs.unparseResolved()) return false;
        } else if (!comparison.equal(lhs, rhs)) return false;
    }
    for (const auto& [ref, widget] : first.widgets) {
        const auto found = second.widgets.find(ref);
        if (found == second.widgets.end() || pages_of(old, ref) != pages_of(now, ref) ||
            (ref != mdp_ref(before) && !dictionaries_equal(widget, found->second, comparison, false))) return false;
    }
    return true;
}

bool invisible_document_timestamp(Field& field, const PdfSignatureReport& report, std::size_t revision) {
    if (field.field.getFieldType() != "/Sig") return false;
    const auto keys = field.field.getObjectHandle().getKeys();
    if (!std::ranges::all_of(keys, [](const auto& key) {
        return key == "/Type" || key == "/Subtype" || key == "/Rect" || key == "/FT" || key == "/P" ||
            key == "/T" || key == "/TU" || key == "/F" || key == "/Ff" || key == "/V";
    })) return false;
    auto value = field.field.getValue();
    if (!value.isIndirect() || !value.isDictionary() || !value.getKey("/Type").isNameAndEquals("/DocTimeStamp")) return false;
    for (const auto& [ref, widget] : field.widgets) {
        auto dictionary = widget;
        auto rect = dictionary.getKey("/Rect");
        if (!dictionary.getKey("/AP").isNull() || !rect.isArray() || rect.getArrayNItems() != 4) return false;
        for (int index = 0; index < 4; ++index) {
            auto position = rect.getArrayItem(index);
            if (!position.isNumber() || position.getNumericValue() != 0) return false;
        }
    }
    return std::ranges::any_of(report.signatures, [&](const auto& signature) {
        return signature.object == mdp_ref(value) && signature.signed_revision == revision &&
            signature.subfilter == "/ETSI.RFC3161" && signature.integrity == PdfSignatureIntegrity::verified;
    });
}

void compare_fields(Form& old, Form& now, const PdfFieldMdpPolicy& policy, const PdfSignatureReport& report,
                    MdpObjectComparison& comparison, PdfFieldMdpRevision& result) {
    result.status = PdfFieldMdpStatus::allowed;
    const auto unknown = [&](std::string description) {
        if (result.status == PdfFieldMdpStatus::allowed) result.status = PdfFieldMdpStatus::indeterminate;
        if (std::ranges::find(result.diagnostics, description) == result.diagnostics.end()) {
            result.diagnostics.push_back(std::move(description));
        }
    };
    if (old.ambiguous || now.ambiguous) unknown("FieldMDP inventory contains ambiguous field or widget identities");
    if (!old.dictionary.isNull() && !old.dictionary.isDictionary()) unknown("The original AcroForm dictionary is malformed");
    if (!now.dictionary.isNull() && !now.dictionary.isDictionary()) unknown("The current AcroForm dictionary is malformed");
    if (!old.dictionary.getKeyIfDict("/XFA").isNull() || !now.dictionary.getKeyIfDict("/XFA").isNull()) {
        unknown("FieldMDP does not cover the contents of XFA forms");
    }
    for (const auto* key : {"/DR", "/DA", "/Q", "/NeedAppearances"}) {
        try {
            if (!comparison.equal(old.dictionary.getKeyIfDict(key), now.dictionary.getKeyIfDict(key))) {
                unknown("AcroForm appearance defaults changed");
                break;
            }
        } catch (const Error& error) {
            unknown(error.what());
            break;
        }
    }
    const auto change = [&](const std::string& name, PdfFieldMdpChangeKind kind,
                            std::optional<PdfObjectRef> before, std::optional<PdfObjectRef> after) {
        result.status = PdfFieldMdpStatus::forbidden;
        result.changes.push_back({name, kind, before, after});
    };
    for (auto& [name, first] : old.fields) {
        if (!locked(policy, name)) continue;
        const auto original = mdp_ref(first.field.getObjectHandle());
        const auto target = now.fields.find(name);
        if (target == now.fields.end()) {
            if (!now.ambiguous) change(name, PdfFieldMdpChangeKind::removed, original, {});
            continue;
        }
        const auto updated = mdp_ref(target->second.field.getObjectHandle());
        if (original != updated) {
            change(name, PdfFieldMdpChangeKind::replaced, original, updated);
        } else {
            try {
                if (!fields_equal(old, now, first, target->second, comparison)) {
                    change(name, PdfFieldMdpChangeKind::modified, original, updated);
                }
            } catch (const Error& error) {
                unknown("Field " + name + ": " + error.what());
            }
        }
    }
    for (auto& [name, field] : now.fields) {
        if (!old.ambiguous && !old.fields.contains(name) && locked(policy, name) &&
            !invisible_document_timestamp(field, report, result.revision)) {
            change(name, PdfFieldMdpChangeKind::added, {}, mdp_ref(field.field.getObjectHandle()));
        }
    }
}

} // namespace

void read_field_mdp_policy(QPDF& pdf, PdfSignatureValidation& signature) {
    auto object = pdf.getObject(QPDFObjGen(signature.object.number, signature.object.generation));
    if (!matches_signature(object, signature)) object = object.getKeyIfDict("/V");
    if (!matches_signature(object, signature)) return;

    unsigned int transforms = 0;
    std::optional<PdfFieldMdpPolicy> transform;
    auto references = object.getKey("/Reference");
    for (int index = 0; references.isArray() && index < references.getArrayNItems(); ++index) {
        auto entry = references.getArrayItem(index);
        auto method = entry.getKeyIfDict("/TransformMethod");
        if (!method.isNameAndEquals("/FieldMDP")) continue;
        ++transforms;
        if (!references.isIndirect() && !entry.isIndirect() && !method.isIndirect()) {
            transform = parse_policy(entry.getKey("/TransformParams"), PdfFieldMdpSource::transform);
        }
    }
    unsigned int matching_fields = 0;
    bool has_lock = false;
    std::optional<PdfFieldMdpPolicy> lock;
    for (auto& field : QPDFAcroFormDocumentHelper(pdf).getFormFields()) {
        if (field.getFieldType() != "/Sig" || !matches_signature(field.getObjectHandle().getKey("/V"), signature)) continue;
        ++matching_fields;
        auto dictionary = field.getObjectHandle().getKey("/Lock");
        if (!dictionary.isNull()) {
            has_lock = true;
            lock = parse_policy(dictionary, PdfFieldMdpSource::signature_field_lock);
        }
    }
    if (transforms == 0 && !has_lock) {
        signature.field_mdp_status = PdfFieldMdpStatus::not_applicable;
        return;
    }
    signature.field_mdp_status = PdfFieldMdpStatus::indeterminate;
    if (signature.integrity != PdfSignatureIntegrity::verified || matching_fields != 1 || pdf.anyWarnings()) {
        signature.diagnostics.emplace_back("FieldMDP policy could not be linked to one authenticated signature field");
        return;
    }
    if (transforms > 1 || (transforms != 0 && !transform) || (has_lock && !lock) ||
        (transform && lock && (transform->action != lock->action || transform->fields != lock->fields))) {
        signature.diagnostics.emplace_back("The signed FieldMDP transform and field lock are malformed or disagree");
        return;
    }
    signature.field_mdp_policy = transform ? std::move(transform) : std::move(lock);
    signature.field_mdp_status = PdfFieldMdpStatus::allowed;
}

void assess_field_mdp(QPDF& before, QPDF& after, const PdfRevision& changes, std::size_t revision,
                      const PdfSignatureOptions& options, PdfSignatureReport& report, bool parser_warnings) {
    const auto active = [&](const auto& signature) {
        return signature.field_mdp_policy && signature.signed_revision && *signature.signed_revision < revision;
    };
    if (std::ranges::none_of(report.signatures, active)) return;
    auto budget = options.max_doc_mdp_nodes;
    Refs changed(changes.added.begin(), changes.added.end());
    changed.insert(changes.replaced.begin(), changes.replaced.end());
    changed.insert(changes.removed.begin(), changes.removed.end());
    Form old(before, budget);
    Form now(after, budget);
    auto stream_bytes = options.max_signed_bytes;
    for (auto& signature : report.signatures) {
        if (!active(signature)) continue;
        PdfFieldMdpRevision result;
        result.revision = revision;
        MdpObjectComparison comparison(budget, stream_bytes, &changed);
        compare_fields(old, now, *signature.field_mdp_policy, report, comparison, result);
        if (parser_warnings || before.anyWarnings() || after.anyWarnings()) {
            if (result.status == PdfFieldMdpStatus::allowed) result.status = PdfFieldMdpStatus::indeterminate;
            result.diagnostics.emplace_back("QPDF reported warnings during FieldMDP comparison");
        }
        signature.field_mdp_revisions.push_back(std::move(result));
    }
}

} // namespace cydoclab::detail
