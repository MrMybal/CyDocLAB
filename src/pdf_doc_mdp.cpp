#include "pdf_doc_mdp.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <set>

#include <qpdf/Buffer.hh>
#include <qpdf/QPDFAcroFormDocumentHelper.hh>
#include <qpdf/QPDFExc.hh>
#include <qpdf/QPDFPageDocumentHelper.hh>

#include "pdf_detail.hpp"
#include "pdf_field_mdp.hpp"
#include "pdf_page_templates.hpp"

namespace cydoclab::detail {
namespace {

using Object = QPDFObjectHandle;
using Ref = PdfObjectRef;
using Refs = std::set<Ref>;
using Keys = std::set<std::string>;

Ref reference(Object object) {
    const auto id = object.getObjGen();
    return {id.getObj(), id.getGen()};
}

enum class Effect { maintenance, form, annotation, unknown, forbidden };

struct Change {
    Effect effect;
    std::string_view description;
};

struct Use {
    Ref owner;
    std::string key;
    auto operator<=>(const Use&) const = default;
};

bool keys_within(const Keys& keys, std::initializer_list<std::string_view> choices) {
    return std::ranges::all_of(keys, [&](const auto& key) { return std::ranges::find(choices, key) != choices.end(); });
}

std::optional<std::vector<Ref>> indirect_array(Object array) {
    std::vector<Ref> refs;
    if (array.isNull()) return refs;
    if (!array.isArray() || array.isIndirect()) return std::nullopt;
    for (int index = 0; index < array.getArrayNItems(); ++index) {
        auto child = array.getArrayItem(index);
        if (!child.isIndirect() || child.isNull()) return std::nullopt;
        refs.push_back(reference(child));
    }
    return refs;
}

Keys changed_keys(Object before, Object after) {
    auto keys = before.getKeys();
    keys.merge(after.getKeys());
    for (auto current = keys.begin(); current != keys.end();) {
        if (before.getKey(*current).unparse() == after.getKey(*current).unparse()) {
            current = keys.erase(current);
        } else {
            ++current;
        }
    }
    return keys;
}

struct Graph {
    // Keep indirect uses by owning key so permitted edits cannot hide changes in shared objects.
    std::map<Ref, std::set<Use>> incoming;
    std::map<Use, Refs> outgoing;

    void collect(Object object, const Use& use, std::size_t& remaining, unsigned depth = 0) {
        if (remaining == 0 || depth >= 64) {
            throw Error(ErrorCode::limit, "DocMDP comparison reached the configured traversal limit");
        }
        --remaining;
        if (object.isIndirect()) {
            const auto target = reference(object);
            incoming[target].insert(use);
            outgoing[use].insert(target);
        } else if (object.isDictionary()) {
            for (const auto& key : object.getKeys()) collect(object.getKey(key), use, remaining, depth + 1);
        } else if (object.isArray()) {
            for (int index = 0; index < object.getArrayNItems(); ++index) collect(object.getArrayItem(index), use, remaining, depth + 1);
        }
    }

    void add(Ref ref, Object object, std::size_t& remaining) {
        if (object.isStream()) object = object.getDict();
        if (object.isDictionary()) {
            for (const auto& key : object.getKeys()) collect(object.getKey(key), {ref, key}, remaining);
        } else if (object.isArray()) {
            for (int index = 0; index < object.getArrayNItems(); ++index) collect(object.getArrayItem(index), {ref, {}}, remaining);
        }
    }

    template <class Check>
    bool used_only_by(Ref ref, Check&& check) const {
        const auto uses = incoming.find(ref);
        return uses != incoming.end() && std::ranges::all_of(uses->second, check);
    }
};

struct Snapshot {
    QPDF pdf;
    Graph graph;
    Ref root;
    Ref acroform;
    Refs pages;
    std::vector<Ref> page_order;
    std::map<Ref, std::string> fields;
    std::map<Ref, Ref> annotations;
    Refs page_contents;
    Refs protected_objects;
    std::map<Ref, QPDFXRefEntry> xref;
    std::vector<std::string> warnings;
    std::uint64_t header = 0; // QPDF offsets are relative to the %PDF- header.

    Object object(Ref ref) {
        return pdf.getObject(QPDFObjGen(ref.number, ref.generation));
    }

    void collect_reachable(Refs& visited, std::vector<Ref> pending, bool from_trailer) {
        while (!pending.empty()) {
            const auto current = pending.back();
            pending.pop_back();
            if (!visited.insert(current).second) continue;
            for (auto it = graph.outgoing.lower_bound({current, {}}); it != graph.outgoing.end() && it->first.owner == current; ++it) {
                if (from_trailer && ((current == root && (it->first.key == "/AcroForm" || it->first.key == "/DSS")) ||
                    (pages.contains(current) && it->first.key == "/Annots"))) continue;
                pending.insert(pending.end(), it->second.begin(), it->second.end());
            }
        }
    }

    Snapshot(std::string_view bytes, const PdfOptions& options, std::size_t& remaining) {
        if (const auto at = bytes.substr(0, 1024).find("%PDF-"); at != std::string_view::npos) header = at;
        parse_pdf(pdf, bytes, options);
        const auto catalog = pdf.getRoot();
        root = reference(catalog);
        auto form = catalog.getKey("/AcroForm");
        acroform = reference(form);
        for (const auto& [id, entry] : pdf.getXRefTable()) {
            if (entry.getType() != 1 && entry.getType() != 2) continue;
            if (remaining == 0) throw Error(ErrorCode::limit, "DocMDP comparison reached the configured object limit");
            --remaining;
            const Ref ref{id.getObj(), id.getGen()};
            xref.emplace(ref, entry);
            graph.add(ref, pdf.getObject(id), remaining);
        }
        graph.add({}, pdf.getTrailer(), remaining);
        for (auto& field : QPDFAcroFormDocumentHelper(pdf).getFormFields()) {
            if (field.getObjectHandle().isIndirect()) fields.emplace(reference(field.getObjectHandle()), field.getFieldType());
        }
        std::vector<Ref> content_roots;
        for (auto& page : QPDFPageDocumentHelper(pdf).getAllPages()) {
            auto dictionary = page.getObjectHandle();
            const auto page_ref = reference(dictionary);
            pages.insert(page_ref);
            page_order.push_back(page_ref);
            auto annots = dictionary.getKey("/Annots");
            if (annots.isArray() && !annots.isIndirect()) {
                for (int index = 0; index < annots.getArrayNItems(); ++index) {
                    auto item = annots.getArrayItem(index);
                    if (item.isIndirect() && item.isDictionary()) annotations.emplace(reference(item), page_ref);
                }
            }
            for (const auto* key : {"/Contents", "/Resources"}) {
                if (const auto targets = graph.outgoing.find({page_ref, key}); targets != graph.outgoing.end()) {
                    content_roots.insert(content_roots.end(), targets->second.begin(), targets->second.end());
                }
            }
        }
        collect_reachable(page_contents, std::move(content_roots), false);
        collect_reachable(protected_objects, {Ref{}}, true);
        for (const auto& warning : pdf.getWarnings()) warnings.emplace_back(warning.what());
    }

    bool form_field(Ref ref) const {
        return fields.contains(ref) && !protected_objects.contains(ref) && graph.used_only_by(ref, [&](const Use& use) {
            return (use.owner == acroform && use.key == "/Fields") ||
                   (pages.contains(use.owner) && use.key == "/Annots");
        });
    }

    bool ordinary_annotation(Ref ref) {
        const auto found = annotations.find(ref);
        if (found == annotations.end() || protected_objects.contains(ref) ||
            !graph.used_only_by(ref, [&](const Use& use) { return use.owner == found->second && use.key == "/Annots"; })) {
            return false;
        }
        auto item = object(ref);
        const auto subtype = item.getKey("/Subtype");
        static const Keys types{"/Text", "/FreeText", "/Line", "/Square", "/Circle", "/Polygon", "/PolyLine",
                                "/Highlight", "/Underline", "/Squiggly", "/StrikeOut", "/Stamp", "/Caret", "/Ink"};
        auto page = item.getKey("/P");
        auto rect = item.getKey("/Rect");
        auto contents = item.getKey("/Contents");
        auto type = item.getKey("/Type");
        if (!rect.isArray() || rect.isIndirect() || rect.getArrayNItems() != 4) return false;
        for (int index = 0; index < 4; ++index) {
            auto coordinate = rect.getArrayItem(index);
            if (coordinate.isIndirect() || !coordinate.isNumber()) return false;
        }
        return (type.isNull() || type.isNameAndEquals("/Annot")) &&
            (contents.isNull() || (contents.isString() && !contents.isIndirect())) &&
            subtype.isName() && !subtype.isIndirect() && types.contains(subtype.getName()) &&
            (page.isNull() || (page.isIndirect() && reference(page) == found->second)) &&
            keys_within(item.getKeys(), {"/Type", "/Subtype", "/Rect", "/Contents", "/P", "/NM", "/M", "/F", "/AP", "/AS",
                "/Border", "/C", "/T", "/CA", "/Subj", "/CreationDate", "/Open", "/Name", "/DA", "/Q",
                "/QuadPoints", "/InkList", "/Vertices", "/L", "/LE", "/IC", "/RD", "/BS"});
    }
};

bool field_value(std::string_view type, Object value) {
    if (value.isIndirect()) return false;
    if (value.isNull()) return true;
    if (type == "/Tx") return value.isString();
    if (type == "/Btn") return value.isName();
    if (type != "/Ch") return false;
    if (value.isString()) return true;
    if (!value.isArray()) return false;
    for (int index = 0; index < value.getArrayNItems(); ++index) {
        auto choice = value.getArrayItem(index);
        if (choice.isIndirect() || !choice.isString()) return false;
    }
    return true;
}

class RevisionRules {
public:
    RevisionRules(Snapshot& before, Snapshot& after, const PdfRevision& revision,
                  const std::map<Ref, Effect>& signatures, QPDF& signed_pdf, const PdfSignatureOptions& options)
        : old(before), now(after), revision(revision), signatures(signatures), signed_pdf(signed_pdf), options(options),
          added(revision.added.begin(), revision.added.end()),
          removed(revision.removed.begin(), revision.removed.end()),
          replaced(revision.replaced.begin(), revision.replaced.end()) {}

    Change trailer() {
        auto before = old.pdf.getTrailer();
        auto after = now.pdf.getTrailer();
        auto keys = changed_keys(before, after);
        for (const auto* key : {"/Size", "/Prev", "/XRefStm"}) keys.erase(key);
        if (before.getKey("/Type").isNameAndEquals("/XRef") || after.getKey("/Type").isNameAndEquals("/XRef")) {
            for (const auto* key : {"/Type", "/W", "/Index", "/Length", "/Filter", "/DecodeParms"}) keys.erase(key);
        }
        if (keys.contains("/ID")) {
            auto old_id = before.getKey("/ID");
            auto new_id = after.getKey("/ID");
            if (old_id.isArray() && new_id.isArray() && old_id.getArrayNItems() == 2 && new_id.getArrayNItems() == 2 &&
                old_id.getArrayItem(0).unparse() == new_id.getArrayItem(0).unparse()) keys.erase("/ID");
        }
        return keys.empty() ? Change{Effect::maintenance, {}} : Change{Effect::forbidden, "Protected trailer entries changed"};
    }

    void evaluate(PdfDocMdpRevision& result, int permission) {
        result.status = PdfDocMdpStatus::allowed;
        note(result, trailer(), permission);
        template_pages(result, permission);
        // Validate owner edits first. These rules account for any isolated appearance or DSS objects.
        Refs recognized;
        for (const auto ref : revision.added) {
            if (claimed.contains(ref) || xref_stream(ref)) continue;
            if (const auto effect = new_signature_field(ref)) {
                note(result, {*effect, "Signature field added"}, permission, ref);
                recognized.insert(ref);
            } else if (now.ordinary_annotation(ref) && annotation_payload(now.object(ref), ref)) {
                note(result, {Effect::annotation, "Annotation added"}, permission, ref);
                recognized.insert(ref);
            }
        }
        for (const auto ref : revision.replaced) {
            if (ref == now.root || ref == now.acroform || now.pages.contains(ref) || now.fields.contains(ref) ||
                now.annotations.contains(ref)) {
                note(result, replacement(ref), permission, ref);
                recognized.insert(ref);
            }
        }
        for (const auto ref : revision.added) {
            if (claimed.contains(ref) || recognized.contains(ref) || xref_stream(ref)) continue;
            const auto effect = now.page_contents.contains(ref) ? Effect::forbidden : Effect::unknown;
            note(result, {effect, "Unclassified newly referenced object"}, permission, ref);
        }
        for (const auto ref : revision.replaced) {
            if (!claimed.contains(ref) && !recognized.contains(ref)) note(result, replacement(ref), permission, ref);
        }
        for (const auto ref : revision.removed) {
            if (old.ordinary_annotation(ref)) {
                note(result, {Effect::annotation, "Annotation object removed"}, permission, ref);
            } else {
                note(result, {old.protected_objects.contains(ref) ? Effect::forbidden : Effect::unknown, "Object removed"},
                     permission, ref);
            }
        }
    }

private:
    Snapshot& old;
    Snapshot& now;
    const PdfRevision& revision;
    const std::map<Ref, Effect>& signatures;
    QPDF& signed_pdf;
    const PdfSignatureOptions& options;
    Refs added;
    Refs removed;
    Refs replaced;
    Refs claimed;
    Refs template_branches;
    Refs template_field_roots;

    void note(PdfDocMdpRevision& result, Change change, int permission, std::optional<Ref> object = {}) {
        const auto [effect, text] = change;
        if (effect == Effect::forbidden || (effect == Effect::form && permission < 2) ||
            (effect == Effect::annotation && permission < 3)) {
            result.status = PdfDocMdpStatus::forbidden;
        } else if (effect == Effect::unknown && result.status != PdfDocMdpStatus::forbidden) {
            result.status = PdfDocMdpStatus::indeterminate;
        }
        if (!text.empty()) {
            if (object) result.objects.push_back(*object);
            if (std::ranges::find(result.diagnostics, text) == result.diagnostics.end()) result.diagnostics.emplace_back(text);
        }
    }

    struct BranchInsertions {
        std::size_t count = 0;
        Refs new_children;
    };

    bool track_inserted_page(Ref page, std::map<Ref, BranchInsertions>& branches) {
        auto child = now.object(page);
        Refs seen;
        for (bool leaf = true; ; leaf = false) {
            auto parent = child.getKey("/Parent");
            if (parent.isNull()) {
                auto root = now.pdf.getRoot().getKey("/Pages");
                return !leaf && root.isIndirect() && reference(child) == reference(root);
            }
            if (!parent.isIndirect() || !parent.isDictionary() || !parent.getKey("/Type").isNameAndEquals("/Pages")) return false;
            const auto id = reference(parent);
            if (seen.size() >= 64 || !seen.insert(id).second || !replaced.contains(id) || !old.xref.contains(id)) return false;
            auto& branch = branches[id];
            ++branch.count;
            if (leaf) branch.new_children.insert(page);
            child = parent;
        }
    }

    bool valid_branches(const std::map<Ref, BranchInsertions>& branches) {
        for (const auto& [id, changes] : branches) {
            auto before = old.object(id);
            auto after = now.object(id);
            if (!before.isDictionary() || !before.getKey("/Type").isNameAndEquals("/Pages") ||
                !keys_within(changed_keys(before, after), {"/Kids", "/Count"})) return false;
            const auto first = indirect_array(before.getKey("/Kids"));
            const auto second = indirect_array(after.getKey("/Kids"));
            auto old_count = before.getKey("/Count");
            auto new_count = after.getKey("/Count");
            if (!first || !second || !old_count.isInteger() || !new_count.isInteger() ||
                old_count.getIntValue() < 0 || new_count.getIntValue() < old_count.getIntValue() ||
                static_cast<std::uint64_t>(new_count.getIntValue() - old_count.getIntValue()) != changes.count) return false;
            const auto local = [&](Snapshot& snapshot, Object branch) {
                auto parent = branch.getKey("/Parent");
                return snapshot.graph.used_only_by(id, [&](const Use& use) {
                    if (use.key == "/Pages") return parent.isNull() && use.owner == snapshot.root;
                    if (use.key == "/Kids") return parent.isIndirect() && use.owner == reference(parent);
                    if (use.key != "/Parent" || !snapshot.xref.contains(use.owner)) return false;
                    auto type = snapshot.object(use.owner).getKeyIfDict("/Type");
                    return type.isNameAndEquals("/Page") || type.isNameAndEquals("/Pages");
                });
            };
            if (!local(old, before) || !local(now, after)) return false;
            std::vector<Ref> retained;
            auto inserted = changes.new_children;
            for (const auto child : *second) {
                if (inserted.erase(child) == 0) retained.push_back(child);
            }
            if (!inserted.empty() || retained != *first || Refs(second->begin(), second->end()).size() != second->size()) return false;
        }
        return true;
    }

    bool template_fields(const Refs& fields, const Refs& terminals, const Refs& objects, Refs& roots) {
        if (fields.empty()) return true;
        if (old.acroform == Ref{} || old.acroform != now.acroform || !replaced.contains(now.acroform)) return false;
        const auto active = indirect_array(now.object(now.acroform).getKey("/Fields"));
        if (!active) return false;
        for (const auto ref : fields) {
            if (!added.contains(ref) || (terminals.contains(ref) && !now.fields.contains(ref))) return false;
            auto field = now.object(ref);
            auto parent = field.getKey("/Parent");
            if (parent.isNull()) {
                if (std::ranges::find(*active, ref) == active->end()) return false;
                roots.insert(ref);
            } else {
                if (!parent.isIndirect() || !fields.contains(reference(parent))) return false;
                const auto kids = indirect_array(parent.getKey("/Kids"));
                if (!kids || std::ranges::find(*kids, ref) == kids->end()) return false;
            }
            const auto children = indirect_array(field.getKey("/Kids"));
            if (!children) return false;
            for (const auto child : *children) {
                if (!added.contains(child) || !objects.contains(child)) return false;
                auto item = now.object(child);
                if (!item.isDictionary()) return false;
                auto link = item.getKey("/Parent");
                if (!link.isIndirect() || reference(link) != ref) return false;
            }
        }
        return true;
    }

    void template_pages(PdfDocMdpRevision& result, int permission) {
        if (old.page_order == now.page_order) return;
        std::vector<Ref> kept;
        for (const auto ref : now.page_order) {
            if (old.pages.contains(ref)) kept.push_back(ref);
        }
        if (kept != old.page_order) {
            note(result, {Effect::forbidden, "An existing page was removed, replaced or reordered"}, permission);
            return;
        }
        if (permission == 1) {
            note(result, {Effect::forbidden, "Page insertion exceeds the DocMDP permission"}, permission);
            return;
        }

        std::map<Ref, BranchInsertions> branches;
        std::map<Ref, Ref> inserted_pages;
        Refs objects, fields, terminals, roots;
        std::vector<PdfDocMdpTemplateInstance> instances;
        auto budget = options.max_doc_mdp_nodes;
        auto stream_bytes = options.max_signed_bytes;
        for (std::size_t index = 0; index < now.page_order.size(); ++index) {
            const auto ref = now.page_order[index];
            if (old.pages.contains(ref)) continue;
            if (!added.contains(ref)) {
                note(result, {Effect::unknown, "A page was inserted using an existing object"}, permission, ref);
                return;
            }
            auto page = now.object(ref);
            const auto proof = compare_page_template(signed_pdf, page, index, budget, stream_bytes);
            if (!proof) {
                note(result, {Effect::forbidden, "The inserted page does not match a named template from the signed revision"}, permission, ref);
                return;
            }
            if (!track_inserted_page(ref, branches)) {
                note(result, {Effect::unknown, "Template page ancestry could not be verified"}, permission, ref);
                return;
            }
            inserted_pages.emplace(ref, reference(page.getKey("/Parent")));
            instances.push_back(proof->instance);
            objects.insert(proof->objects.begin(), proof->objects.end());
            fields.insert(proof->fields.begin(), proof->fields.end());
            terminals.insert(proof->terminal_fields.begin(), proof->terminal_fields.end());
        }
        if (signed_pdf.anyWarnings()) {
            note(result, {Effect::unknown, "QPDF reported warnings while reading signed page templates"}, permission);
            return;
        }
        if (!valid_branches(branches) || !template_fields(fields, terminals, objects, roots)) {
            note(result, {Effect::unknown, "Template page tree or form field insertion could not be verified"}, permission);
            return;
        }
        Refs new_objects;
        for (const auto ref : objects) {
            if (!now.xref.contains(ref)) {
                note(result, {Effect::unknown, "A template page contains an unresolved object reference"}, permission, ref);
                return;
            }
            if (added.contains(ref)) new_objects.insert(ref);
        }
        for (const auto ref : new_objects) {
            const auto page = inserted_pages.find(ref);
            const auto local = [&](const Use& use) {
                if (page != inserted_pages.end()) {
                    return (use.owner == page->second && use.key == "/Kids") ||
                        (new_objects.contains(use.owner) && use.key == "/P");
                }
                return new_objects.contains(use.owner) || (roots.contains(ref) && use.owner == now.acroform && use.key == "/Fields");
            };
            if (!now.graph.used_only_by(ref, local)) {
                note(result, {Effect::unknown, "A template object is shared with an unrelated document object"}, permission, ref);
                return;
            }
        }
        claimed.insert(new_objects.begin(), new_objects.end());
        template_field_roots = std::move(roots);
        for (const auto& [ref, changes] : branches) template_branches.insert(ref);
        for (const auto& instance : instances) {
            note(result, {Effect::form, "Page instantiated from a signed template"}, permission, instance.created_page);
        }
        result.template_instances = std::move(instances);
    }

    bool xref_stream(Ref ref) {
        const auto& entry = now.xref.at(ref);
        auto object = now.object(ref);
        return entry.getType() == 1 && static_cast<std::uint64_t>(entry.getOffset()) + now.header == revision.xref_offset &&
            object.isStream() && object.getDict().getKey("/Type").isNameAndEquals("/XRef") &&
            !now.graph.incoming.contains(ref);
    }

    bool isolated_updates(const Use& anchor, bool allow_replacements = false) {
        const auto direct = now.graph.outgoing.find(anchor);
        if (direct == now.graph.outgoing.end()) return true;
        Refs subtree;
        std::vector<Ref> pending(direct->second.begin(), direct->second.end());
        while (!pending.empty()) {
            const auto ref = pending.back();
            pending.pop_back();
            if (removed.contains(ref) || !now.xref.contains(ref)) return false;
            const bool modified = replaced.contains(ref);
            if (modified && (!allow_replacements || old.protected_objects.contains(ref) || now.protected_objects.contains(ref))) return false;
            if ((!added.contains(ref) && !modified) || !subtree.insert(ref).second) continue;
            for (auto it = now.graph.outgoing.lower_bound({ref, {}}); it != now.graph.outgoing.end() && it->first.owner == ref; ++it) {
                pending.insert(pending.end(), it->second.begin(), it->second.end());
            }
        }
        for (const auto ref : subtree) {
            const auto local = [&](const Use& use) { return use == anchor || subtree.contains(use.owner); };
            if (!now.graph.used_only_by(ref, local) || (replaced.contains(ref) && !old.graph.used_only_by(ref, local))) return false;
        }
        claimed.insert(subtree.begin(), subtree.end());
        return true;
    }

    bool appearance(Object object, Ref ref) {
        auto ap = object.getKey("/AP");
        if (ap.isNull()) return true;
        if (ap.isIndirect() || !ap.isDictionary() || !keys_within(ap.getKeys(), {"/N", "/R", "/D"})) return false;
        const auto stream = [](Object child) {
            return child.isIndirect() && child.isStream() && child.getDict().getKey("/Subtype").isNameAndEquals("/Form");
        };
        for (const auto& key : ap.getKeys()) {
            auto state = ap.getKey(key);
            if (stream(state)) continue;
            if (state.isIndirect() || !state.isDictionary()) return false;
            for (const auto& name : state.getKeys()) {
                if (!stream(state.getKey(name))) return false;
            }
        }
        return isolated_updates({ref, "/AP"}, true);
    }

    bool annotation_payload(Object object, Ref ref) {
        for (auto it = now.graph.outgoing.lower_bound({ref, {}}); it != now.graph.outgoing.end() && it->first.owner == ref; ++it) {
            if (it->first.key != "/P" && it->first.key != "/AP") return false;
        }
        return appearance(object, ref);
    }

    std::optional<Effect> signature_value(Object field, Ref field_ref) {
        auto value = field.getKey("/V");
        if (!value.isIndirect() || !value.isDictionary()) return {};
        const auto ref = reference(value);
        const auto found = signatures.find(ref);
        if (found == signatures.end() || !added.contains(ref) ||
            !now.graph.used_only_by(ref, [&](const Use& use) { return use == Use{field_ref, "/V"}; }) ||
            !isolated_updates({field_ref, "/V"})) return {};
        auto type = value.getKey("/Type");
        if (found->second == Effect::maintenance && !type.isNameAndEquals("/DocTimeStamp")) return {};
        if (found->second == Effect::form && !type.isNull() && !type.isNameAndEquals("/Sig")) return {};
        return found->second;
    }

    std::optional<Effect> new_signature_field(Ref ref) {
        if (!added.contains(ref) || !now.form_field(ref) || now.fields.at(ref) != "/Sig") return {};
        auto field = now.object(ref);
        if (!keys_within(field.getKeys(), {"/Type", "/Subtype", "/Rect", "/FT", "/P", "/T", "/TU", "/F", "/Ff", "/V", "/AP"}) ||
            !appearance(field, ref)) return {};
        for (const auto* key : {"/T", "/TU"}) {
            auto name = field.getKey(key);
            if (!name.isNull() && (name.isIndirect() || !name.isString())) return {};
        }
        const auto effect = signature_value(field, ref);
        if (effect == Effect::maintenance) {
            auto rect = field.getKey("/Rect");
            if (rect.isIndirect() || !rect.isArray() || rect.getArrayNItems() != 4 || !field.getKey("/AP").isNull()) return {};
            for (int index = 0; index < 4; ++index) {
                if (!rect.getArrayItem(index).isNumber() || rect.getArrayItem(index).getNumericValue() != 0) return {};
            }
        }
        return effect;
    }

    std::optional<Effect> field_replacement(Ref ref, Object before, Object after, const Keys& keys) {
        if (!old.form_field(ref) || !now.form_field(ref) || old.fields.at(ref) != now.fields.at(ref)) return {};
        const auto& type = now.fields.at(ref);
        if (type == "/Sig") {
            if (!before.getKey("/V").isNull() || !keys_within(keys, {"/V", "/AP"}) || !appearance(after, ref)) return {};
            const auto effect = signature_value(after, ref);
            if (effect == Effect::maintenance && keys.contains("/AP")) return {};
            return effect;
        }
        if (!keys_within(keys, {"/V", "/AP", "/I", "/AS"}) ||
            !field_value(type, before.getKey("/V")) || !field_value(type, after.getKey("/V")) ||
            (!keys.contains("/V") && !(type == "/Btn" && keys.contains("/AS"))) || !appearance(after, ref)) return {};
        if (keys.contains("/AS") && (type != "/Btn" || after.getKey("/AS").isIndirect() || !after.getKey("/AS").isName())) return {};
        if (keys.contains("/I")) {
            auto indices = after.getKey("/I");
            if (type != "/Ch" || !indices.isArray() || indices.isIndirect()) return {};
            for (int index = 0; index < indices.getArrayNItems(); ++index) {
                auto choice = indices.getArrayItem(index);
                if (choice.isIndirect() || !choice.isInteger() || choice.getIntValue() < 0) return {};
            }
        }
        return Effect::form;
    }

    std::optional<Effect> array_update(Object before, Object after, bool annotations, Ref owner) {
        const auto old_members = indirect_array(before);
        const auto new_members = indirect_array(after);
        if (!old_members || !new_members) return {};
        const Refs retained(new_members->begin(), new_members->end());
        if (retained.size() != new_members->size()) return {};
        std::vector<Ref> expected;
        Effect effect = Effect::maintenance;
        for (const auto ref : *old_members) {
            if (retained.contains(ref)) {
                expected.push_back(ref);
            } else if (annotations && old.ordinary_annotation(ref) && old.annotations.at(ref) == owner) {
                effect = Effect::annotation;
            } else {
                return {};
            }
        }
        const Refs previous(old_members->begin(), old_members->end());
        for (const auto ref : *new_members) {
            if (previous.contains(ref)) continue;
            if (!annotations && template_field_roots.contains(ref)) {
                effect = std::max(effect, Effect::form);
            } else if (const auto signature = new_signature_field(ref)) {
                effect = std::max(effect, *signature);
            } else if (annotations && added.contains(ref) && now.ordinary_annotation(ref) &&
                       now.annotations.at(ref) == owner && annotation_payload(now.object(ref), ref)) {
                effect = Effect::annotation;
            } else {
                return {};
            }
            expected.push_back(ref);
        }
        if (!annotations && !template_field_roots.empty()) {
            std::vector<Ref> original_order;
            for (const auto ref : *new_members) {
                if (previous.contains(ref)) original_order.push_back(ref);
            }
            return original_order == *old_members ? std::optional(effect) : std::nullopt;
        }
        return expected == *new_members ? std::optional(effect) : std::nullopt;
    }

    std::optional<Effect> form_update(Object before, Object after, const Keys& keys) {
        if (!keys_within(keys, {"/Fields", "/SigFlags"})) return {};
        const auto effect = array_update(before.getKey("/Fields"), after.getKey("/Fields"), false, now.acroform);
        if (!effect) return {};
        if (keys.contains("/SigFlags")) {
            auto old_flags = before.getKey("/SigFlags");
            auto new_flags = after.getKey("/SigFlags");
            const auto bits = old_flags.isInteger() ? old_flags.getIntValue() : 0;
            if (!keys.contains("/Fields") || !new_flags.isInteger() || new_flags.isIndirect() ||
                new_flags.getIntValue() < 0 || new_flags.getIntValue() > 3 || (new_flags.getIntValue() & bits) != bits) return {};
        }
        return effect;
    }

    bool dss(Object object, Ref anchor) {
        if (!object.isDictionary() || !keys_within(object.getKeys(), {"/Type", "/Certs", "/OCSPs", "/CRLs", "/VRI"})) return false;
        const auto embedded_stream = [](Object stream) {
            return stream.isIndirect() && stream.isStream() &&
                keys_within(stream.getDict().getKeys(), {"/Length", "/Filter", "/DecodeParms"});
        };
        const auto entries = [&](Object array) {
            if (array.isNull()) return true;
            if (!array.isArray()) return false;
            for (int index = 0; index < array.getArrayNItems(); ++index) {
                auto stream = array.getArrayItem(index);
                if (!embedded_stream(stream)) return false;
            }
            return true;
        };
        for (const auto* key : {"/Certs", "/OCSPs", "/CRLs"}) {
            if (!entries(object.getKey(key))) return false;
        }
        auto vri = object.getKey("/VRI");
        if (!vri.isNull() && !vri.isDictionary()) return false;
        if (vri.isDictionary()) {
            for (const auto& key : vri.getKeys()) {
                auto item = vri.getKey(key);
                if (!item.isDictionary() || !keys_within(item.getKeys(), {"/Type", "/Cert", "/OCSP", "/CRL", "/TU", "/TS"})) return false;
                auto timestamp = item.getKey("/TS");
                if (!timestamp.isNull() && (!item.getKey("/TU").isNull() || !embedded_stream(timestamp))) return false;
                for (const auto* entry : {"/Cert", "/OCSP", "/CRL"}) {
                    if (!entries(item.getKey(entry))) return false;
                }
            }
        }
        return isolated_updates({anchor, "/DSS"});
    }

    bool same_stream(Object before, Object after) const {
        if (!before.isStream() || !after.isStream() || !changed_keys(before.getDict(), after.getDict()).empty()) return false;
        auto length = before.getDict().getKey("/Length");
        if (!length.isInteger() || length.isIndirect() || length.getIntValue() < 0 ||
            static_cast<std::uint64_t>(length.getIntValue()) > options.pdf.max_object_bytes) return false;
        const auto first = before.getRawStreamData();
        const auto second = after.getRawStreamData();
        return std::string_view(first->data(), first->getSize()) == std::string_view(second->data(), second->getSize());
    }

    Change replacement(Ref ref) {
        auto before = old.object(ref);
        auto after = now.object(ref);
        if (before.isStream() || after.isStream()) {
            if (xref_stream(ref) || same_stream(before, after)) return {Effect::maintenance, {}};
            return {old.protected_objects.contains(ref) || now.protected_objects.contains(ref) ? Effect::forbidden : Effect::unknown,
                    "Stream object was replaced"};
        }
        if (before.unparseResolved() == after.unparseResolved()) return {Effect::maintenance, {}};
        if (!before.isDictionary() || !after.isDictionary()) {
            return {old.protected_objects.contains(ref) ? Effect::forbidden : Effect::unknown, "Non-dictionary object changed"};
        }
        const auto keys = changed_keys(before, after);
        if (ref == old.root && ref == now.root) {
            if (keys == Keys{"/DSS"} && before.getKey("/DSS").isNull() && dss(after.getKey("/DSS"), ref)) {
                return {Effect::maintenance, "DSS data added"};
            }
            if (keys.contains("/DSS") || keys.contains("/AcroForm")) {
                if (keys_within(keys, {"/DSS", "/AcroForm"})) return {Effect::unknown, "Unclassified catalog maintenance change"};
            }
            return {Effect::forbidden, "Protected catalog entries changed"};
        }
        if (old.pages.contains(ref) && now.pages.contains(ref)) {
            if (keys == Keys{"/Annots"}) {
                const auto effect = array_update(before.getKey("/Annots"), after.getKey("/Annots"), true, ref);
                return {effect.value_or(Effect::unknown), "Page annotation list changed"};
            }
            return {Effect::forbidden, "Protected page entries changed"};
        }
        if (ref == old.acroform && ref == now.acroform && !old.protected_objects.contains(ref) && !now.protected_objects.contains(ref)) {
            const auto effect = form_update(before, after, keys);
            return {effect.value_or(Effect::unknown), "AcroForm entries changed"};
        }
        if (const auto effect = field_replacement(ref, before, after, keys)) return {*effect, "Form field value or appearance changed"};
        if (old.fields.contains(ref) && old.fields.at(ref) == "/Sig" && before.getKey("/V").isDictionary() && keys.contains("/V")) {
            return {Effect::forbidden, "A completed signature field was replaced or cleared"};
        }
        if (old.ordinary_annotation(ref) && now.ordinary_annotation(ref) && old.annotations.at(ref) == now.annotations.at(ref) &&
            !keys.contains("/Subtype") && !keys.contains("/P") && !keys.contains("/Type") && annotation_payload(after, ref)) {
            return {Effect::annotation, "Annotation entries changed"};
        }
        if (old.protected_objects.contains(ref) || now.protected_objects.contains(ref)) {
            if (before.getKey("/Type").isNameAndEquals("/Pages") && keys_within(keys, {"/Kids", "/Count"})) {
                if (template_branches.contains(ref)) return {Effect::form, "Page tree updated for a signed template"};
                return {Effect::unknown, "Page tree membership changed"};
            }
            return {Effect::forbidden, "Protected document object changed"};
        }
        return {Effect::unknown, "Object change could not be classified"};
    }
};

bool certification(Object catalog, const PdfSignatureValidation& signature) {
    auto permissions = catalog.getKey("/Perms");
    auto candidate = permissions.isDictionary() ? permissions.getKey("/DocMDP") : Object::newNull();
    if (!candidate.isIndirect() || !candidate.isDictionary() || reference(candidate) != signature.object ||
        !signature.dictionary_offset || candidate.getParsedOffset() < 0 ||
        static_cast<std::uint64_t>(candidate.getParsedOffset()) != *signature.dictionary_offset) return false;
    auto refs = candidate.getKey("/Reference");
    if (!refs.isArray() || refs.isIndirect()) return false;
    int doc_mdp_count = 0;
    for (int index = 0; index < refs.getArrayNItems(); ++index) {
        auto item = refs.getArrayItem(index);
        if (!item.isDictionary() || !item.getKey("/TransformMethod").isNameAndEquals("/DocMDP")) continue;
        auto params = item.getKey("/TransformParams");
        auto p = params.isDictionary() ? params.getKey("/P") : Object::newNull();
        if (item.isIndirect() || !params.isDictionary() || params.isIndirect() || p.isIndirect() ||
            (!p.isNull() && (!p.isInteger() || p.getIntValue() != *signature.declared_doc_mdp_permission))) return false;
        ++doc_mdp_count;
    }
    return doc_mdp_count == 1;
}

} // namespace

void assess_pdf_doc_mdp(std::string_view input, const PdfSignatureOptions& options, PdfSignatureReport& report) {
    std::map<PdfSignatureValidation*, std::unique_ptr<QPDF>> certified;
    for (auto& signature : report.signatures) {
        if (!signature.signed_revision || signature.subfilter == "/ETSI.RFC3161") continue;
        try {
            auto pdf = std::make_unique<QPDF>();
            const auto end = report.revisions[*signature.signed_revision].end_offset;
            parse_pdf(*pdf, input.substr(0, static_cast<std::size_t>(end)), options.pdf);
            read_field_mdp_policy(*pdf, signature);
            if (!signature.declared_doc_mdp_permission || signature.integrity != PdfSignatureIntegrity::verified) continue;
            if (certification(pdf->getRoot(), signature) && !pdf->anyWarnings()) {
                signature.doc_mdp_status = PdfDocMdpStatus::allowed;
                certified.emplace(&signature, std::move(pdf));
            } else {
                signature.diagnostics.emplace_back("DocMDP could not be bound to the certification entry in the signed catalog");
            }
        } catch (const QPDFExc& error) {
            signature.diagnostics.emplace_back(error.what());
        }
    }

    for (std::size_t index = 1; index < report.revisions.size(); ++index) {
        const auto active_fields = [index](const auto& signature) {
            return signature.field_mdp_policy && signature.signed_revision && *signature.signed_revision < index;
        };
        const bool check_documents = std::ranges::any_of(certified, [index](const auto& item) {
            return *item.first->signed_revision < index;
        });
        const bool check_fields = std::ranges::any_of(report.signatures, active_fields);
        if (!check_documents && !check_fields) continue;
        std::map<Ref, Effect> signatures;
        for (const auto& signature : report.signatures) {
            if (signature.signed_revision == index && signature.integrity == PdfSignatureIntegrity::verified) {
                signatures.emplace(signature.object, signature.subfilter == "/ETSI.RFC3161" ? Effect::maintenance : Effect::form);
            }
        }
        const auto& previous = report.revisions[index - 1];
        const auto& current = report.revisions[index];
        try {
            auto budget = options.max_doc_mdp_nodes;
            Snapshot old(input.substr(0, static_cast<std::size_t>(previous.end_offset)), options.pdf, budget);
            Snapshot now(input.substr(0, static_cast<std::size_t>(current.end_offset)), options.pdf, budget);
            if (check_fields) {
                try {
                    assess_field_mdp(old.pdf, now.pdf, current, index, options, report,
                                     !old.warnings.empty() || !now.warnings.empty());
                } catch (const std::exception& error) {
                    for (auto& signature : report.signatures) {
                        if (active_fields(signature) && (signature.field_mdp_revisions.empty() ||
                            signature.field_mdp_revisions.back().revision != index)) {
                            signature.field_mdp_revisions.push_back({index, PdfFieldMdpStatus::indeterminate, {}, {error.what()}});
                        }
                    }
                }
            }
            for (const auto& [signature, signed_pdf] : certified) {
                if (*signature->signed_revision >= index) continue;
                PdfDocMdpRevision result;
                result.revision = index;
                try {
                    RevisionRules(old, now, current, signatures, *signed_pdf, options)
                        .evaluate(result, *signature->declared_doc_mdp_permission);
                    for (auto* snapshot : {&old, &now}) {
                        for (const auto& warning : snapshot->pdf.getWarnings()) snapshot->warnings.emplace_back(warning.what());
                        if (!snapshot->warnings.empty() && result.status == PdfDocMdpStatus::allowed) {
                            result.status = PdfDocMdpStatus::indeterminate;
                        }
                        for (const auto& warning : snapshot->warnings) {
                            if (std::ranges::find(result.diagnostics, warning) == result.diagnostics.end()) {
                                result.diagnostics.push_back(warning);
                            }
                        }
                    }
                } catch (const Error& error) {
                    if (result.status != PdfDocMdpStatus::forbidden) result.status = PdfDocMdpStatus::indeterminate;
                    result.diagnostics.emplace_back(error.what());
                }
                signature->doc_mdp_revisions.push_back(std::move(result));
            }
        } catch (const std::exception& error) {
            for (const auto& [signature, signed_pdf] : certified) {
                if (*signature->signed_revision >= index) continue;
                signature->doc_mdp_revisions.push_back({index, PdfDocMdpStatus::indeterminate, {}, {error.what()}});
            }
            for (auto& signature : report.signatures) {
                if (active_fields(signature) && (signature.field_mdp_revisions.empty() ||
                    signature.field_mdp_revisions.back().revision != index)) {
                    signature.field_mdp_revisions.push_back({index, PdfFieldMdpStatus::indeterminate, {}, {error.what()}});
                }
            }
        }
    }
    for (const auto& [signature, signed_pdf] : certified) {
        if (std::ranges::any_of(signature->doc_mdp_revisions, [](const auto& rev) { return rev.status == PdfDocMdpStatus::forbidden; })) {
            signature->doc_mdp_status = PdfDocMdpStatus::forbidden;
        } else if ((!report.revision_history_complete && signature->bytes_after_signature != 0) ||
                   std::ranges::any_of(signature->doc_mdp_revisions, [](const auto& rev) { return rev.status == PdfDocMdpStatus::indeterminate; })) {
            signature->doc_mdp_status = PdfDocMdpStatus::indeterminate;
        }
    }
    for (auto& signature : report.signatures) {
        if (!signature.field_mdp_policy) continue;
        if (std::ranges::any_of(signature.field_mdp_revisions, [](const auto& rev) { return rev.status == PdfFieldMdpStatus::forbidden; })) {
            signature.field_mdp_status = PdfFieldMdpStatus::forbidden;
        } else if ((!report.revision_history_complete && signature.bytes_after_signature != 0) ||
                   std::ranges::any_of(signature.field_mdp_revisions, [](const auto& rev) { return rev.status == PdfFieldMdpStatus::indeterminate; })) {
            signature.field_mdp_status = PdfFieldMdpStatus::indeterminate;
        }
    }
}

} // namespace cydoclab::detail
