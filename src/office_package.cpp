#include "office_detail.hpp"

#include <algorithm>
#include <map>
#include <utility>

#include <miniz.h>
#include <pugixml.hpp>

namespace cydoclab::detail {
namespace {

constexpr std::string_view content_ns = "http://schemas.openxmlformats.org/package/2006/content-types";
constexpr std::string_view relationship_ns = "http://schemas.openxmlformats.org/package/2006/relationships";
constexpr std::string_view spreadsheet_ns = "http://schemas.openxmlformats.org/spreadsheetml/2006/main";
constexpr std::string_view spreadsheet_strict_ns = "http://purl.oclc.org/ooxml/spreadsheetml/main";

struct ZipEntry {
    mz_uint index;
    mz_uint64 size;
    std::string name;
    bool readable;
};

int hex_digit(char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

std::optional<std::string> resolved_part(std::string_view path, std::string_view owner, bool relative_target) {
    if (relative_target) {
        path = path.substr(0, path.find('#'));
    }
    if (path.empty() || path.starts_with("//") || (path.starts_with('/') && !relative_target)) {
        return std::nullopt;
    }
    std::string result;
    if (path.starts_with('/')) {
        path.remove_prefix(1);
    } else if (const auto slash = owner.rfind('/'); slash != std::string_view::npos) {
        result = owner.substr(0, slash);
    }
    if (path.empty() || path.ends_with('/')) {
        return std::nullopt;
    }
    for (;;) {
        const auto slash = path.find('/');
        const auto raw = path.substr(0, slash);
        if (raw.empty()) {
            return std::nullopt;
        }
        std::string component;
        for (std::size_t index = 0; index < raw.size(); ++index) {
            auto byte = static_cast<unsigned char>(raw[index]);
            if (byte == '%' && index + 2 < raw.size()) {
                const auto high = hex_digit(raw[index + 1]);
                const auto low = hex_digit(raw[index + 2]);
                if (high >= 0 && low >= 0) {
                    byte = static_cast<unsigned char>(high * 16 + low);
                    index += 2;
                }
            }
            if (byte < 32 || byte == '/' || byte == '\\' || byte == ':' || byte == '?' || byte == '#') {
                return std::nullopt;
            }
            component.push_back(static_cast<char>(byte));
        }
        if (component == "..") {
            if (!relative_target || result.empty()) {
                return std::nullopt;
            }
            const auto last = result.rfind('/');
            result.resize(last == std::string::npos ? 0 : last);
        } else if (component != ".") {
            if (!result.empty()) {
                result += '/';
            }
            result += component;
        } else if (!relative_target) {
            return std::nullopt;
        }
        if (slash == std::string_view::npos) {
            break;
        }
        path.remove_prefix(slash + 1);
    }
    if (result.empty() || result.size() > 4096) {
        return std::nullopt;
    }
    return lower_ascii(result);
}

class Package {
public:
    explicit Package(std::span<const std::uint8_t> bytes) {
        if (!mz_zip_reader_init_mem(&zip_, bytes.data(), bytes.size(), 0)) {
            throw Error(ErrorCode::malformed, "Invalid Open XML ZIP package");
        }
    }

    ~Package() { mz_zip_reader_end(&zip_); }
    Package(const Package&) = delete;
    Package& operator=(const Package&) = delete;

    [[nodiscard]] std::map<std::string, ZipEntry> index(OfficeInspection& inspection) {
        const auto count = mz_zip_reader_get_num_files(&zip_);
        if (count > inspection.options.max_entries) {
            throw Error(ErrorCode::limit, "Office ZIP entry limit exceeded");
        }
        std::map<std::string, ZipEntry> entries;
        for (mz_uint index = 0; index < count; ++index) {
            mz_zip_archive_file_stat info{};
            if (!mz_zip_reader_file_stat(&zip_, index, &info)) {
                throw Error(ErrorCode::malformed, "Invalid Office ZIP directory entry");
            }
            if (info.m_is_directory) {
                continue;
            }
            const auto name_size = mz_zip_reader_get_filename(&zip_, index, nullptr, 0);
            if (name_size < 2 || name_size > 4097) {
                throw Error(ErrorCode::malformed, "Invalid Office ZIP entry name length");
            }
            std::string name(name_size, '\0');
            if (mz_zip_reader_get_filename(&zip_, index, name.data(), name_size) != name_size) {
                throw Error(ErrorCode::malformed, "Unable to read an Office ZIP entry name");
            }
            name.pop_back();
            const auto key = resolved_part(name, {}, false);
            if (!key) {
                throw Error(ErrorCode::malformed, "Invalid part name in the Office ZIP package");
            }
            inspection.report.encrypted |= info.m_is_encrypted != 0;
            if (!entries.emplace(*key, ZipEntry{index, info.m_uncomp_size, std::move(name),
                                               info.m_is_supported != 0 && info.m_is_encrypted == 0}).second) {
                throw Error(ErrorCode::malformed, "Ambiguous duplicate part name in the Office ZIP package");
            }
        }
        return entries;
    }

    [[nodiscard]] std::vector<std::uint8_t> read(const ZipEntry& entry, OfficeInspection& inspection) {
        if (!entry.readable) {
            throw Error(ErrorCode::unsupported, "Office part is encrypted or uses an unsupported compression method");
        }
        if (!inspection.consume(entry.size)) {
            throw Error(ErrorCode::limit, "Office part exceeds the inspection byte budget");
        }
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(entry.size));
        if (!mz_zip_reader_extract_to_mem(&zip_, entry.index, bytes.data(), bytes.size(), 0)) {
            throw Error(ErrorCode::malformed, "Office part could not be decompressed or failed its CRC");
        }
        return bytes;
    }

private:
    mz_zip_archive zip_{};
};

std::string_view local_name(std::string_view qualified) {
    const auto separator = qualified.find(':');
    return separator == std::string_view::npos ? qualified : qualified.substr(separator + 1);
}

std::string_view namespace_of(pugi::xml_node owner, std::string_view qualified, bool attribute = false) {
    const auto separator = qualified.find(':');
    if (separator == std::string_view::npos && attribute) {
        return {};
    }
    const auto key = separator == std::string_view::npos ? std::string("xmlns") :
        "xmlns:" + std::string(qualified.substr(0, separator));
    for (auto node = owner; node; node = node.parent()) {
        if (const auto ns = node.attribute(key.c_str())) {
            return ns.value();
        }
    }
    return {};
}

bool tag(pugi::xml_node node, std::string_view name, std::string_view ns) {
    return local_name(node.name()) == name && namespace_of(node, node.name()) == ns;
}

pugi::xml_document read_xml(Package& package, const ZipEntry& entry, OfficeInspection& inspection) {
    const auto bytes = package.read(entry, inspection);
    pugi::xml_document document;
    if (!document.load_buffer(bytes.data(), bytes.size(), pugi::parse_default | pugi::parse_doctype) ||
        !document.document_element() || std::ranges::any_of(document.children(), [](auto node) {
            return node.type() == pugi::node_doctype;
        })) {
        throw Error(ErrorCode::malformed, "Invalid or unsupported XML in the Office package");
    }
    return document;
}

struct ContentTypes {
    std::map<std::string, std::string> overrides;
    std::map<std::string, std::string> defaults;

    [[nodiscard]] std::string_view lookup(const std::string& part) const {
        if (const auto type = overrides.find(part); type != overrides.end()) {
            return type->second;
        }
        const auto dot = part.rfind('.');
        if (dot != std::string::npos) {
            if (const auto type = defaults.find(part.substr(dot + 1)); type != defaults.end()) {
                return type->second;
            }
        }
        return {};
    }
};

ContentTypes load_content_types(Package& package, const ZipEntry& entry, OfficeInspection& inspection) {
    const auto xml = read_xml(package, entry, inspection);
    const auto root = xml.document_element();
    if (!tag(root, "Types", content_ns)) {
        throw Error(ErrorCode::malformed, "Invalid Open XML content types root");
    }
    ContentTypes result;
    for (const auto item : root.children()) {
        auto type = lower_ascii(item.attribute("ContentType").value());
        if (type.empty()) {
            continue;
        }
        if (tag(item, "Override", content_ns)) {
            if (const auto key = resolved_part(item.attribute("PartName").value(), {}, true)) {
                result.overrides.try_emplace(*key, std::move(type));
            }
        } else if (tag(item, "Default", content_ns)) {
            result.defaults.try_emplace(lower_ascii(item.attribute("Extension").value()), std::move(type));
        }
        if (result.overrides.size() + result.defaults.size() > inspection.options.max_entries) {
            throw Error(ErrorCode::limit, "Office content type declaration limit exceeded");
        }
    }
    return result;
}

OfficeFamily document_family(std::string_view type) {
    if (!(type.ends_with(".main+xml") || type.ends_with(".main"))) {
        return OfficeFamily::unknown;
    }
    if (type.starts_with("application/vnd.ms-word.") || type.starts_with("application/vnd.openxmlformats-officedocument.wordprocessingml.")) {
        return OfficeFamily::word;
    }
    if (type.starts_with("application/vnd.ms-excel.") || type.starts_with("application/vnd.openxmlformats-officedocument.spreadsheetml.")) {
        return OfficeFamily::excel;
    }
    if (type.starts_with("application/vnd.ms-powerpoint.") || type.starts_with("application/vnd.openxmlformats-officedocument.presentationml.")) {
        return OfficeFamily::powerpoint;
    }
    return OfficeFamily::unknown;
}

std::optional<std::string> relationship_owner(const std::string& key) {
    if (key == "_rels/.rels") {
        return std::string{};
    }
    if (!key.ends_with(".rels")) {
        return std::nullopt;
    }
    if (key.starts_with("_rels/") && key.find('/', 6) == std::string::npos && key.size() > 11) {
        return key.substr(6, key.size() - 11);
    }
    const auto separator = key.rfind("/_rels/");
    if (separator == std::string::npos || key.find('/', separator + 7) != std::string::npos || key.size() <= separator + 12) {
        return std::nullopt;
    }
    return key.substr(0, separator + 1) + key.substr(separator + 7, key.size() - separator - 12);
}

OfficeExternalKind external_kind(std::string_view role) {
    if (role == "hyperlink") return OfficeExternalKind::hyperlink;
    if (role == "attachedtemplate") return OfficeExternalKind::template_file;
    if (role == "externallinkpath" || role == "externallink") return OfficeExternalKind::workbook;
    if (role == "oleobject" || role == "package") return OfficeExternalKind::linked_object;
    if (role == "connection" || role == "connections" || role == "querytable" || role == "externaldata") {
        return OfficeExternalKind::data_connection;
    }
    return OfficeExternalKind::other;
}

std::optional<OfficeEmbeddedKind> embedded_kind(std::string_view role) {
    if (role == "package") return OfficeEmbeddedKind::package;
    if (role == "oleobject") return OfficeEmbeddedKind::ole_object;
    if (role == "control" || role == "activexcontrol" || role == "activexcontrolbinary") return OfficeEmbeddedKind::active_x;
    return std::nullopt;
}

bool excel4_role(std::string_view role) {
    return role == "xlmacrosheet" || role == "xlintlmacrosheet" || role == "macrosheet" || role == "intlmacrosheet";
}

struct MacroPart {
    OfficeMacro finding;
    std::string owner;
};

struct OfficeParts {
    OfficeFamily family = OfficeFamily::unknown;
    std::string main;
    std::map<std::string, MacroPart> macros;
    std::map<std::string, OfficeEmbeddedObject> embedded;
};

void inspect_relationships(Package& package, const ZipEntry& relations, const std::string& owner,
                           const std::map<std::string, ZipEntry>& entries, const ContentTypes& types,
                           OfficeParts& parts, OfficeInspection& inspection) {
    const auto doc = read_xml(package, relations, inspection);
    const auto root = doc.document_element();
    if (!tag(root, "Relationships", relationship_ns)) {
        throw Error(ErrorCode::malformed, "Invalid Open XML relationships root");
    }
    for (const auto item : root.children()) {
        if (!tag(item, "Relationship", relationship_ns)) {
            continue;
        }
        const std::string target = item.attribute("Target").value();
        OfficeLocation location{relations.name, {}, item.attribute("Id").value(), item.attribute("Type").value()};
        const auto full_type = lower_ascii(location.relationship_type);
        const auto slash = full_type.rfind('/');
        const auto role = slash == std::string::npos ? std::string_view(full_type) : std::string_view(full_type).substr(slash + 1);
        const std::string_view mode = item.attribute("TargetMode").value();
        const bool declared_external = lower_ascii(mode) == "external";
        if (declared_external || has_external_address(target)) {
            inspection.record(external_reference(external_kind(role), location, target, !declared_external));
            continue;
        }
        const auto part = resolved_part(target, owner, true);
        if (!part) {
            if (role == "vbaproject" || excel4_role(role)) {
                inspection.partial(inspection.report.macro_coverage, "An Office macro relationship has an invalid target part");
            } else if (embedded_kind(role)) {
                inspection.partial(inspection.report.embedded_coverage, "An Office embedding relationship has an invalid target part");
            }
            continue;
        }
        const auto entry = entries.find(*part);
        const bool present = entry != entries.end();
        const auto& name = present ? entry->second.name : *part;
        if (owner.empty() && role == "officedocument" && present && document_family(types.lookup(*part)) != OfficeFamily::unknown) {
            parts.family = document_family(types.lookup(*part));
            parts.main = *part;
        }
        if (role == "vbaproject" || excel4_role(role)) {
            const auto kind = role == "vbaproject" ? OfficeMacroKind::vba_project : OfficeMacroKind::excel4_macro_sheet;
            parts.macros.try_emplace(*part, MacroPart{{kind, location, name, {}, {}}, owner});
        }
        if (const auto kind = embedded_kind(role)) {
            parts.embedded.try_emplace(*part, OfficeEmbeddedObject{*kind, location, name, present});
            if (!present) {
                inspection.partial(inspection.report.embedded_coverage, "An Office embedding relationship references a missing part");
            }
        }
        if (parts.macros.size() + parts.embedded.size() > inspection.options.max_entries) {
            throw Error(ErrorCode::limit, "Office referenced part limit exceeded");
        }
    }
}

std::string sheet_relationship_id(pugi::xml_node sheet) {
    for (const auto attribute : sheet.attributes()) {
        if (local_name(attribute.name()) == "id") {
            const auto ns = namespace_of(sheet, attribute.name(), true);
            if (ns == "http://schemas.openxmlformats.org/officeDocument/2006/relationships" ||
                ns == "http://purl.oclc.org/ooxml/officeDocument/relationships") {
                return attribute.value();
            }
        }
    }
    return {};
}

void inspect_workbook(Package& package, const ZipEntry& entry, OfficeParts& parts, OfficeInspection& inspection) {
    const auto doc = read_xml(package, entry, inspection);
    const auto root = doc.document_element();
    const auto ns = namespace_of(root, root.name());
    if (!tag(root, "workbook", ns) || (ns != spreadsheet_ns && ns != spreadsheet_strict_ns)) {
        throw Error(ErrorCode::malformed, "Invalid Open XML workbook root");
    }
    std::map<std::string, OfficeMacro*> ids;
    for (auto& [key, item] : parts.macros) {
        if (item.owner == parts.main && item.finding.kind == OfficeMacroKind::excel4_macro_sheet &&
            !item.finding.location.relationship_id.empty()) {
            ids.try_emplace(item.finding.location.relationship_id, &item.finding);
        }
    }
    for (const auto group : root.children()) {
        if (tag(group, "sheets", ns)) {
            for (const auto item : group.children()) {
                if (tag(item, "sheet", ns)) {
                    const auto found = ids.find(sheet_relationship_id(item));
                    if (found != ids.end()) {
                        const std::string_view state = item.attribute("state").value();
                        found->second->hidden = state == "hidden" || state == "veryHidden";
                        if (const auto name = item.attribute("name")) {
                            found->second->name = name.value();
                        }
                    }
                }
            }
        } else if (tag(group, "definedNames", ns)) {
            for (const auto item : group.children()) {
                const std::string name = item.attribute("name").value();
                if (tag(item, "definedName", ns) && is_excel4_auto_name(name)) {
                    inspection.record(OfficeMacro{OfficeMacroKind::excel4_auto_name, {entry.name, {}, {}, {}}, name,
                                                  {}, {}, entry.name, true});
                }
            }
        }
    }
}

} // namespace

// docProps/core.xml, app.xml and custom.xml. Damaged parts are reported without stopping the inspection.
void read_properties(Package& package, const std::map<std::string, ZipEntry>& entries, OfficeInspection& inspection) {
    const auto read = [&](const char* key, MetadataSource source, auto&& visit) {
        const auto entry = entries.find(key);
        if (entry == entries.end()) return;
        try {
            const auto document = read_xml(package, entry->second, inspection);
            visit(document.document_element(), source);
        } catch (const Error& error) {
            inspection.warn(entry->second.name + ": " + error.what());
        }
    };
    const auto simple = [&](pugi::xml_node root, MetadataSource source) {
        for (const auto child : root.children()) {
            if (child.type() != pugi::node_element) continue;
            const std::string name = source == MetadataSource::office_core ? child.name() : std::string(local_name(child.name()));
            if (child.first_child().type() == pugi::node_pcdata || child.first_child().type() == pugi::node_cdata) {
                inspection.property(source, name, child.child_value());
            }
        }
    };
    read("docprops/core.xml", MetadataSource::office_core, simple);
    read("docprops/app.xml", MetadataSource::office_app, simple);
    read("docprops/custom.xml", MetadataSource::office_custom, [&](pugi::xml_node root, MetadataSource source) {
        for (const auto property : root.children()) {
            const auto* name = property.attribute("name").value();
            const auto value = property.first_child();
            if (*name && value) inspection.property(source, name, value.child_value());
        }
    });
}

void inspect_package(std::span<const std::uint8_t> bytes, OfficeInspection& inspection) {
    Package package(bytes);
    const auto entries = package.index(inspection);
    const auto manifest = entries.find("[content_types].xml");
    if (manifest == entries.end()) {
        throw Error(ErrorCode::unsupported, "The ZIP file has no Open XML content types manifest");
    }
    const auto types = load_content_types(package, manifest->second, inspection);
    OfficeParts parts;
    for (const auto& [key, entry] : entries) {
        const auto type = types.lookup(key);
        if (const auto family = document_family(type); family != OfficeFamily::unknown && parts.family == OfficeFamily::unknown) {
            parts.family = family;
            parts.main = key;
        }
        if (const auto owner = relationship_owner(key)) {
            try {
                inspect_relationships(package, entry, *owner, entries, types, parts, inspection);
            } catch (const Error& error) {
                const auto message = entry.name + ": " + error.what();
                inspection.partial(inspection.report.external_coverage, message);
                inspection.partial(inspection.report.macro_coverage, message);
                inspection.partial(inspection.report.embedded_coverage, message);
            }
        }
    }
    auto& report = inspection.report;
    report.family = parts.family;
    if (parts.family == OfficeFamily::unknown) {
        throw Error(ErrorCode::unsupported, "The Open XML package has no recognized Word, Excel, or PowerPoint main part");
    }
    read_properties(package, entries, inspection);
    for (const auto& [key, entry] : entries) {
        const auto type = types.lookup(key);
        const OfficeLocation location{entry.name, {}, {}, {}};
        if (type == "application/vnd.ms-office.vbaproject" || key.ends_with("/vbaproject.bin")) {
            parts.macros.try_emplace(key, MacroPart{{OfficeMacroKind::vba_project, location, entry.name, {}, {}}, {}});
        } else if (type.starts_with("application/vnd.ms-excel.") && type.find("macrosheet") != std::string_view::npos) {
            parts.macros.try_emplace(key, MacroPart{{OfficeMacroKind::excel4_macro_sheet, location, entry.name, {}, {}}, {}});
        }
        const bool embedding = key.starts_with("word/embeddings/") || key.starts_with("xl/embeddings/") || key.starts_with("ppt/embeddings/");
        const bool control = type.find("activex") != std::string_view::npos ||
            key.starts_with("word/activex/") || key.starts_with("xl/activex/") || key.starts_with("ppt/activex/");
        if (embedding || control) {
            const auto kind = control ? OfficeEmbeddedKind::active_x : key.ends_with(".bin") ? OfficeEmbeddedKind::ole_object : OfficeEmbeddedKind::other;
            parts.embedded.try_emplace(key, OfficeEmbeddedObject{kind, location, entry.name, true});
        }
    }
    if (parts.family == OfficeFamily::excel) {
        if (parts.main.ends_with(".bin")) {
            inspection.partial(report.macro_coverage, "Excel binary workbook names are outside the XML inspection scope");
        } else {
            try {
                inspect_workbook(package, entries.at(parts.main), parts, inspection);
            } catch (const Error& error) {
                inspection.partial(report.macro_coverage, error.what());
            }
        }
    }
    for (auto& [key, item] : parts.macros) {
        const auto member = entries.find(key);
        item.finding.present = member != entries.end();
        item.finding.target_part = item.finding.present ? member->second.name : key;
        if (member == entries.end()) {
            inspection.partial(report.macro_coverage, "An Office macro relationship references a missing part");
        } else if (item.finding.kind == OfficeMacroKind::vba_project) {
            try {
                const auto project = package.read(member->second, inspection);
                item.finding.has_vba_directory = contains_vba_directory(project, inspection.options);
                if (!*item.finding.has_vba_directory) {
                    inspection.partial(report.macro_coverage, "The VBA part contains no readable VBA/dir directory entry");
                }
            } catch (const Error& error) {
                inspection.partial(report.macro_coverage, error.what());
            }
        }
        inspection.record(std::move(item.finding));
    }
    for (auto& [key, item] : parts.embedded) {
        inspection.record(std::move(item));
    }
}

} // namespace cydoclab::detail
