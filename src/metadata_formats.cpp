#include "metadata_detail.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

namespace cydoclab::detail {
namespace {

using Bytes = std::span<const std::uint8_t>;

// ---- A small, bounded XML reader for XMP packets -------------------------------------------
// XMP needs no DTD, entities or external resources. Documents with a DOCTYPE are refused.

struct XmlNode {
    std::string name;
    std::vector<std::pair<std::string, std::string>> attributes;
    std::string text;
    std::vector<std::size_t> children;
};

constexpr std::array<std::pair<std::string_view, std::string_view>, 11> known_namespaces{{
    {"http://ns.adobe.com/xap/1.0/", "xmp"},
    {"http://ns.adobe.com/pdf/1.3/", "pdf"},
    {"http://purl.org/dc/elements/1.1/", "dc"},
    {"http://ns.adobe.com/xap/1.0/mm/", "xmpMM"},
    {"http://ns.adobe.com/xap/1.0/sType/ResourceEvent#", "stEvt"},
    {"http://ns.adobe.com/xap/1.0/sType/ResourceRef#", "stRef"},
    {"http://ns.adobe.com/photoshop/1.0/", "photoshop"},
    {"http://www.w3.org/1999/02/22-rdf-syntax-ns#", "rdf"},
    {"http://ns.adobe.com/pdfx/1.3/", "pdfx"},
    {"http://ns.adobe.com/tiff/1.0/", "tiff"},
    {"http://ns.adobe.com/exif/1.0/", "exif"},
}};

void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff)) cp = 0xfffd;
    if (cp <= 0x7f) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7ff) {
        out.push_back(static_cast<char>(0xc0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else if (cp <= 0xffff) {
        out.push_back(static_cast<char>(0xe0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    } else {
        out.push_back(static_cast<char>(0xf0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
    }
}

std::string decode_entities(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '&') {
            out.push_back(text[i]);
            continue;
        }
        const auto end = text.find(';', i);
        if (end == std::string_view::npos || end - i > 12) {
            out.push_back('&');
            continue;
        }
        const auto entity = text.substr(i + 1, end - i - 1);
        if (entity == "lt") out.push_back('<');
        else if (entity == "gt") out.push_back('>');
        else if (entity == "amp") out.push_back('&');
        else if (entity == "quot") out.push_back('"');
        else if (entity == "apos") out.push_back('\'');
        else if (entity.size() > 1 && entity[0] == '#') {
            std::uint32_t value = 0;
            const bool hex = entity[1] == 'x' || entity[1] == 'X';
            bool valid = entity.size() > (hex ? 2u : 1u);
            for (std::size_t k = hex ? 2 : 1; valid && k < entity.size(); ++k) {
                const auto c = entity[k];
                std::uint32_t digit = 0;
                if (c >= '0' && c <= '9') digit = static_cast<std::uint32_t>(c - '0');
                else if (hex && c >= 'a' && c <= 'f') digit = static_cast<std::uint32_t>(c - 'a' + 10);
                else if (hex && c >= 'A' && c <= 'F') digit = static_cast<std::uint32_t>(c - 'A' + 10);
                else valid = false;
                value = value * (hex ? 16u : 10u) + digit;
                if (value > 0x10ffff) valid = false;
            }
            if (!valid) {
                out.append(text.substr(i, end - i + 1));
            } else {
                append_utf8(out, value);
            }
        } else {
            out.append(text.substr(i, end - i + 1));
        }
        i = end;
    }
    return out;
}

std::string trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    const auto last = text.find_last_not_of(" \t\r\n");
    return std::string(text.substr(first, last - first + 1));
}

bool name_char(char c) {
    return c != ' ' && c != '\t' && c != '\r' && c != '\n' && c != '/' && c != '>' && c != '=';
}

class XmlTree {
public:
    std::vector<XmlNode> nodes{XmlNode{}};

    // Returns false when the document cannot be read safely.
    bool parse(std::string_view xml) {
        constexpr std::size_t max_nodes = 50'000;
        constexpr std::size_t max_depth = 128;
        std::vector<std::size_t> stack{0};
        std::vector<std::vector<std::pair<std::string, std::string>>> scopes{{}};
        std::size_t at = 0;
        while (at < xml.size()) {
            if (xml[at] != '<') {
                const auto next = std::min(xml.find('<', at), xml.size());
                nodes[stack.back()].text += decode_entities(xml.substr(at, next - at));
                at = next;
                continue;
            }
            if (xml.substr(at).starts_with("<?")) {
                const auto end = xml.find("?>", at);
                if (end == std::string_view::npos) return false;
                at = end + 2;
            } else if (xml.substr(at).starts_with("<!--")) {
                const auto end = xml.find("-->", at);
                if (end == std::string_view::npos) return false;
                at = end + 3;
            } else if (xml.substr(at).starts_with("<![CDATA[")) {
                const auto end = xml.find("]]>", at);
                if (end == std::string_view::npos) return false;
                nodes[stack.back()].text += xml.substr(at + 9, end - at - 9);
                at = end + 3;
            } else if (xml.substr(at).starts_with("<!")) {
                return false; // DOCTYPE or other declarations.
            } else if (xml.substr(at).starts_with("</")) {
                const auto end = xml.find('>', at);
                if (end == std::string_view::npos) return false;
                if (stack.size() > 1) {
                    stack.pop_back();
                    scopes.pop_back();
                }
                at = end + 1;
            } else {
                ++at;
                const auto name_start = at;
                while (at < xml.size() && name_char(xml[at])) ++at;
                std::string raw_name(xml.substr(name_start, at - name_start));
                std::vector<std::pair<std::string, std::string>> raw_attributes;
                bool closed = false;
                while (at < xml.size()) {
                    while (at < xml.size() && std::string_view(" \t\r\n").find(xml[at]) != std::string_view::npos) ++at;
                    if (at >= xml.size()) return false;
                    if (xml[at] == '>') { ++at; break; }
                    if (xml[at] == '/') {
                        closed = true;
                        const auto end = xml.find('>', at);
                        if (end == std::string_view::npos) return false;
                        at = end + 1;
                        break;
                    }
                    const auto key_start = at;
                    while (at < xml.size() && name_char(xml[at])) ++at;
                    std::string key(xml.substr(key_start, at - key_start));
                    while (at < xml.size() && std::string_view(" \t\r\n").find(xml[at]) != std::string_view::npos) ++at;
                    if (key.empty() || at >= xml.size() || xml[at] != '=') return false;
                    ++at;
                    while (at < xml.size() && std::string_view(" \t\r\n").find(xml[at]) != std::string_view::npos) ++at;
                    if (at >= xml.size() || (xml[at] != '"' && xml[at] != '\'')) return false;
                    const auto quote = xml[at++];
                    const auto end = xml.find(quote, at);
                    if (end == std::string_view::npos) return false;
                    raw_attributes.emplace_back(std::move(key), decode_entities(xml.substr(at, end - at)));
                    at = end + 1;
                }
                if (raw_name.empty()) return false;
                auto scope = scopes.back();
                for (const auto& [key, value] : raw_attributes) {
                    if (key.starts_with("xmlns:")) scope.emplace_back(key.substr(6), value);
                }
                XmlNode node;
                node.name = canonical(raw_name, scope);
                for (auto& [key, value] : raw_attributes) {
                    if (key == "xmlns" || key.starts_with("xmlns:")) continue;
                    node.attributes.emplace_back(canonical(key, scope), std::move(value));
                }
                if (nodes.size() >= max_nodes) return false;
                nodes.push_back(std::move(node));
                const auto index = nodes.size() - 1;
                nodes[stack.back()].children.push_back(index);
                if (!closed) {
                    if (stack.size() >= max_depth) return false;
                    stack.push_back(index);
                    scopes.push_back(std::move(scope));
                }
            }
        }
        return true;
    }

    [[nodiscard]] const std::string* attribute(const XmlNode& node, std::string_view key) const {
        for (const auto& [name, value] : node.attributes) if (name == key) return &value;
        return nullptr;
    }

private:
    static std::string canonical(std::string_view name, const std::vector<std::pair<std::string, std::string>>& scope) {
        const auto colon = name.find(':');
        if (colon == std::string_view::npos) return std::string(name);
        const auto prefix = name.substr(0, colon);
        for (auto it = scope.rbegin(); it != scope.rend(); ++it) {
            if (it->first != prefix) continue;
            for (const auto& [uri, known] : known_namespaces) {
                if (uri == it->second) return std::string(known) + std::string(name.substr(colon));
            }
            break;
        }
        return std::string(name);
    }
};

bool is_container(const XmlNode& node) {
    return node.name == "rdf:Alt" || node.name == "rdf:Seq" || node.name == "rdf:Bag";
}

std::string list_text(const XmlTree& tree, const XmlNode& container) {
    std::string out;
    for (const auto index : container.children) {
        const auto& item = tree.nodes[index];
        if (item.name != "rdf:li") continue;
        const auto value = trim(item.text);
        if (value.empty()) continue;
        if (!out.empty()) out += "; ";
        out += value;
    }
    return out;
}

void read_event(const XmlTree& tree, const XmlNode& item, MetadataEvent& event) {
    const auto take = [&](std::string_view key, std::string value) {
        if (key == "stEvt:action") event.action = std::move(value);
        else if (key == "stEvt:when") event.when = std::move(value);
        else if (key == "stEvt:softwareAgent") event.software = std::move(value);
        else if (key == "stEvt:changed") event.changed = std::move(value);
    };
    for (const auto& [key, value] : item.attributes) take(key, value);
    for (const auto index : item.children) {
        const auto& child = tree.nodes[index];
        if (child.name == "rdf:Description") read_event(tree, child, event);
        else take(child.name, trim(child.text));
    }
}

void read_structure(const XmlTree& tree, const XmlNode& node, const std::string& prefix, MetadataSink& sink, int depth) {
    if (depth > 8) return;
    for (const auto& [key, value] : node.attributes) {
        if (key.starts_with("rdf:") || key.starts_with("xml:")) continue;
        sink.add(MetadataSource::pdf_xmp, prefix + "/" + key, value);
    }
    for (const auto index : node.children) {
        const auto& child = tree.nodes[index];
        if (child.name == "rdf:Description") {
            read_structure(tree, child, prefix, sink, depth + 1);
        } else if (child.children.empty()) {
            if (auto value = trim(child.text); !value.empty()) sink.add(MetadataSource::pdf_xmp, prefix + "/" + child.name, value);
        } else {
            read_structure(tree, child, prefix + "/" + child.name, sink, depth + 1);
        }
    }
}

void read_property(const XmlTree& tree, const XmlNode& property, MetadataSink& sink) {
    if (property.name == "xmpMM:History") {
        for (const auto index : property.children) {
            const auto& container = tree.nodes[index];
            if (!is_container(container)) continue;
            for (const auto item_index : container.children) {
                const auto& item = tree.nodes[item_index];
                if (item.name != "rdf:li") continue;
                if (sink.report.history.size() >= sink.options.max_history) {
                    sink.warn("The XMP history exceeds the configured limit");
                    return;
                }
                MetadataEvent event;
                read_event(tree, item, event);
                if (!event.action.empty() || !event.when.empty()) sink.report.history.push_back(std::move(event));
            }
        }
        return;
    }
    for (const auto index : property.children) {
        const auto& child = tree.nodes[index];
        if (is_container(child)) {
            if (auto value = list_text(tree, child); !value.empty()) sink.add(MetadataSource::pdf_xmp, property.name, value);
            return;
        }
    }
    if (const auto* resource = tree.attribute(property, "rdf:resource")) {
        sink.add(MetadataSource::pdf_xmp, property.name, *resource);
        return;
    }
    if (property.children.empty()) {
        if (auto value = trim(property.text); !value.empty()) {
            sink.add(MetadataSource::pdf_xmp, property.name, value);
            return;
        }
    }
    read_structure(tree, property, property.name, sink, 0);
}

// ---- TIFF and EXIF ---------------------------------------------------------------------------

class Tiff {
public:
    Tiff(Bytes bytes, MetadataSink& sink) : bytes_(bytes), sink_(sink) {}

    void read() {
        if (bytes_.size() < 8) return;
        if (bytes_[0] == 'I' && bytes_[1] == 'I') little_ = true;
        else if (bytes_[0] == 'M' && bytes_[1] == 'M') little_ = false;
        else return sink_.warn("The TIFF header has an unknown byte order");
        if (u16(2) != 42) return sink_.warn("The TIFF header is not a classic TIFF structure");
        ifd(u32(4), Directory::main);
    }

private:
    enum class Directory { main, exif, gps };

    Bytes bytes_;
    MetadataSink& sink_;
    bool little_ = true;
    std::set<std::uint32_t> visited_;

    [[nodiscard]] std::uint16_t u16(std::size_t at) const {
        return little_ ? static_cast<std::uint16_t>(bytes_[at] | (bytes_[at + 1] << 8))
                       : static_cast<std::uint16_t>((bytes_[at] << 8) | bytes_[at + 1]);
    }
    [[nodiscard]] std::uint32_t u32(std::size_t at) const {
        return little_ ? static_cast<std::uint32_t>(u16(at)) | (static_cast<std::uint32_t>(u16(at + 2)) << 16)
                       : (static_cast<std::uint32_t>(u16(at)) << 16) | u16(at + 2);
    }

    static const char* tag_name(Directory directory, std::uint16_t tag) {
        if (directory == Directory::gps) {
            switch (tag) {
            case 1: return "GPSLatitudeRef";
            case 2: return "GPSLatitude";
            case 3: return "GPSLongitudeRef";
            case 4: return "GPSLongitude";
            case 6: return "GPSAltitude";
            case 29: return "GPSDateStamp";
            default: return nullptr;
            }
        }
        switch (tag) {
        case 0x010e: return "ImageDescription";
        case 0x010f: return "Make";
        case 0x0110: return "Model";
        case 0x0131: return "Software";
        case 0x0132: return "DateTime";
        case 0x013b: return "Artist";
        case 0x013c: return "HostComputer";
        case 0x8298: return "Copyright";
        case 0x9003: return "DateTimeOriginal";
        case 0x9004: return "DateTimeDigitized";
        case 0x9010: return "OffsetTime";
        case 0x9011: return "OffsetTimeOriginal";
        case 0x9286: return "UserComment";
        case 0xa420: return "ImageUniqueID";
        case 0xa430: return "CameraOwnerName";
        case 0xa431: return "BodySerialNumber";
        case 0xa434: return "LensModel";
        default: return nullptr;
        }
    }

    void ifd(std::uint32_t offset, Directory directory) {
        if (offset == 0 || offset > bytes_.size() - 2 || !visited_.insert(offset).second || visited_.size() > 16) return;
        const auto count = u16(offset);
        if (count > 1000 || offset + 2 + static_cast<std::size_t>(count) * 12 > bytes_.size()) {
            return sink_.warn("A TIFF directory is truncated or too large");
        }
        for (std::size_t i = 0; i < count; ++i) {
            const auto at = offset + 2 + i * 12;
            const auto tag = u16(at);
            const auto type = u16(at + 2);
            const auto items = u32(at + 4);
            if (directory == Directory::main && (tag == 0x8769 || tag == 0x8825) && (type == 4 || type == 13)) {
                ifd(u32(at + 8), tag == 0x8769 ? Directory::exif : Directory::gps);
                continue;
            }
            const auto size = type == 1 || type == 2 || type == 7 ? 1u : type == 3 ? 2u : type == 4 || type == 9 ? 4u :
                type == 5 || type == 10 ? 8u : 0u;
            if (size == 0 || items == 0 || items > (1u << 24)) continue;
            const auto total = static_cast<std::size_t>(items) * size;
            const std::size_t data = total <= 4 ? at + 8 : u32(at + 8);
            if (data > bytes_.size() || total > bytes_.size() - data) continue;
            if (directory == Directory::main && tag == 0x02bc && (type == 1 || type == 7)) {
                if (total <= sink_.options.max_xmp_bytes) {
                    read_xmp({reinterpret_cast<const char*>(bytes_.data() + data), total}, sink_);
                }
                continue;
            }
            const auto* name = tag_name(directory, tag);
            if (!name) continue;
            std::string value;
            if (type == 2 || (type == 7 && tag == 0x9286)) {
                std::string_view text(reinterpret_cast<const char*>(bytes_.data() + data), total);
                if (tag == 0x9286 && text.size() >= 8) text.remove_prefix(8); // Character code prefix.
                while (!text.empty() && (text.back() == '\0' || text.back() == ' ')) text.remove_suffix(1);
                value = latin1_to_utf8(text);
            } else if (type == 5 || type == 10) {
                for (std::size_t k = 0; k < items && k < 3; ++k) {
                    const auto numerator = u32(data + k * 8);
                    const auto denominator = u32(data + k * 8 + 4);
                    char buffer[48];
                    if (denominator == 0) std::snprintf(buffer, sizeof(buffer), "%s?", value.empty() ? "" : " ");
                    else std::snprintf(buffer, sizeof(buffer), "%s%.6g", value.empty() ? "" : " ",
                        type == 10 ? static_cast<double>(static_cast<std::int32_t>(numerator)) / static_cast<std::int32_t>(denominator)
                                   : static_cast<double>(numerator) / denominator);
                    value += buffer;
                }
            } else if (type == 3) {
                value = std::to_string(u16(data));
            } else if (type == 4 || type == 9) {
                value = std::to_string(u32(data));
            }
            if (!value.empty()) sink_.add(MetadataSource::exif, name, std::move(value));
        }
    }
};

} // namespace

void MetadataSink::add(MetadataSource source, std::string name, std::string value) {
    if (report.properties.size() >= options.max_properties) {
        if (report.complete) warn("The metadata property limit was reached");
        report.complete = false;
        return;
    }
    if (value.size() > options.max_value_bytes) {
        value.resize(options.max_value_bytes);
        // Do not leave a partial UTF-8 sequence.
        while (!value.empty() && (static_cast<unsigned char>(value.back()) & 0xc0) == 0x80) value.pop_back();
        if (!value.empty() && (static_cast<unsigned char>(value.back()) & 0x80) != 0) value.pop_back();
        value += "…";
    }
    report.properties.push_back({source, std::move(name), std::move(value)});
}

void MetadataSink::warn(std::string message) {
    if (std::ranges::find(report.warnings, message) == report.warnings.end()) report.warnings.push_back(std::move(message));
}

std::string latin1_to_utf8(std::string_view text) {
    // Windows-1252 code points for 0x80-0x9F; other bytes map to ISO-8859-1.
    static constexpr std::array<std::uint16_t, 32> cp1252{
        0x20ac, 0xfffd, 0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021, 0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0xfffd,
        0x017d, 0xfffd, 0xfffd, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0x02dc, 0x2122, 0x0161, 0x203a,
        0x0153, 0xfffd, 0x017e, 0x0178};
    std::string out;
    out.reserve(text.size());
    for (const auto c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x80) out.push_back(c);
        else append_utf8(out, byte < 0xa0 ? cp1252[byte - 0x80] : byte);
    }
    return out;
}

void read_xmp(std::string_view xml, MetadataSink& sink) {
    if (xml.size() > sink.options.max_xmp_bytes) {
        sink.warn("The XMP packet exceeds the configured limit");
        sink.report.complete = false;
        return;
    }
    XmlTree tree;
    if (!tree.parse(xml)) {
        sink.warn("The XMP packet is not well-formed XML or uses unsupported declarations");
        sink.report.complete = false;
        return;
    }
    for (const auto& node : tree.nodes) {
        if (node.name != "rdf:Description") continue;
        for (const auto& [key, value] : node.attributes) {
            if (key.starts_with("rdf:") || key.starts_with("xml:")) continue;
            sink.add(MetadataSource::pdf_xmp, key, value);
        }
        for (const auto index : node.children) read_property(tree, tree.nodes[index], sink);
    }
}

void read_tiff(std::span<const std::uint8_t> bytes, MetadataSink& sink) {
    Tiff(bytes, sink).read();
}

void read_jpeg(std::span<const std::uint8_t> bytes, MetadataSink& sink) {
    constexpr std::string_view xmp_header("http://ns.adobe.com/xap/1.0/\0", 29);
    std::size_t at = 2;
    std::size_t segments = 0;
    while (at + 4 <= bytes.size() && ++segments < 4096) {
        if (bytes[at] != 0xff) return sink.warn("The JPEG marker sequence is damaged");
        const auto marker = bytes[at + 1];
        if (marker == 0xff) { ++at; continue; }
        if (marker == 0xd8 || (marker >= 0xd0 && marker <= 0xd7) || marker == 0x01) { at += 2; continue; }
        if (marker == 0xda || marker == 0xd9) return; // Image data or end of image.
        const std::size_t length = (bytes[at + 2] << 8) | bytes[at + 3];
        if (length < 2 || at + 2 + length > bytes.size()) return sink.warn("A JPEG segment is truncated");
        const auto payload = bytes.subspan(at + 4, length - 2);
        const std::string_view text(reinterpret_cast<const char*>(payload.data()), payload.size());
        if (marker == 0xe1 && text.starts_with(std::string_view("Exif\0\0", 6))) {
            read_tiff(payload.subspan(6), sink);
        } else if (marker == 0xe1 && text.starts_with(xmp_header)) {
            read_xmp(text.substr(xmp_header.size()), sink);
        } else if (marker == 0xfe) {
            auto comment = text;
            while (!comment.empty() && comment.back() == '\0') comment.remove_suffix(1);
            if (!comment.empty()) sink.add(MetadataSource::exif, "Comment", latin1_to_utf8(comment));
        }
        at += 2 + length;
    }
}

void read_png(std::span<const std::uint8_t> bytes, MetadataSink& sink) {
    std::size_t at = 8;
    std::size_t chunks = 0;
    while (at + 12 <= bytes.size() && ++chunks < 100'000) {
        const std::size_t length = (static_cast<std::size_t>(bytes[at]) << 24) | (bytes[at + 1] << 16) | (bytes[at + 2] << 8) | bytes[at + 3];
        if (length > bytes.size() - at - 12) return sink.warn("A PNG chunk is truncated");
        const std::string_view type(reinterpret_cast<const char*>(bytes.data() + at + 4), 4);
        const auto data = bytes.subspan(at + 8, length);
        const std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
        if (type == "tEXt") {
            const auto separator = text.find('\0');
            if (separator != std::string_view::npos && separator > 0) {
                sink.add(MetadataSource::png_text, latin1_to_utf8(text.substr(0, separator)), latin1_to_utf8(text.substr(separator + 1)));
            }
        } else if (type == "iTXt") {
            const auto separator = text.find('\0');
            if (separator != std::string_view::npos && separator + 3 <= text.size()) {
                const auto keyword = latin1_to_utf8(text.substr(0, separator));
                const bool compressed = text[separator + 1] != 0;
                const auto language_end = text.find('\0', separator + 3);
                const auto translated_end = language_end == std::string_view::npos ? language_end : text.find('\0', language_end + 1);
                if (translated_end != std::string_view::npos) {
                    const auto value = text.substr(translated_end + 1);
                    if (compressed) sink.warn("Compressed PNG text chunks were not decompressed");
                    else if (keyword == "XML:com.adobe.xmp") read_xmp(value, sink);
                    else sink.add(MetadataSource::png_text, keyword, std::string(value));
                }
            }
        } else if (type == "zTXt") {
            sink.warn("Compressed PNG text chunks were not decompressed");
        } else if (type == "eXIf") {
            read_tiff(data, sink);
        } else if (type == "IEND") {
            return;
        }
        at += 12 + length;
    }
}

} // namespace cydoclab::detail
