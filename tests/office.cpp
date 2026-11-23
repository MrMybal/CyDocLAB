#include <cydoclab/office.hpp>

#include <algorithm>
#include <array>
#include <iostream>
#include <memory>
#include <string_view>

#include <miniz.h>

using namespace cydoclab;

namespace {

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

template <typename Callable>
void require_error(ErrorCode expected, Callable call) {
    try {
        call();
    } catch (const Error& error) {
        require(error.code() == expected, error.what());
        return;
    }
    throw std::runtime_error("Expected an Office inspection error");
}

using Parts = std::vector<std::pair<std::string, std::string>>;

Document zip(const Parts& parts, std::string name = "renamed.bin") {
    mz_zip_archive archive{};
    require(mz_zip_writer_init_heap(&archive, 0, 0) != 0, "Unable to initialize the ZIP fixture");
    const std::unique_ptr<mz_zip_archive, decltype(&mz_zip_writer_end)> close(&archive, mz_zip_writer_end);
    for (const auto& [path, body] : parts) {
        require(mz_zip_writer_add_mem(&archive, path.c_str(), body.data(), body.size(), MZ_BEST_COMPRESSION) != 0,
                "Unable to add the ZIP fixture part");
    }
    void* buffer = nullptr;
    std::size_t size = 0;
    require(mz_zip_writer_finalize_heap_archive(&archive, &buffer, &size) != 0, "Unable to finalize the ZIP fixture");
    const std::unique_ptr<void, decltype(&mz_free)> memory(buffer, mz_free);
    const auto* bytes = static_cast<const std::uint8_t*>(buffer);
    return Document({bytes, bytes + size}, std::move(name));
}

std::string content_types(std::string_view overrides) {
    return "<Types xmlns='http://schemas.openxmlformats.org/package/2006/content-types'>" + std::string(overrides) + "</Types>";
}

std::string relationships(std::string_view items) {
    return "<Relationships xmlns='http://schemas.openxmlformats.org/package/2006/relationships'>" +
        std::string(items) + "</Relationships>";
}

void write16(std::span<std::uint8_t> bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xff);
    bytes[offset + 1] = static_cast<std::uint8_t>(value >> 8);
}

void write32(std::span<std::uint8_t> bytes, std::size_t offset, std::uint32_t value) {
    write16(bytes, offset, static_cast<std::uint16_t>(value & 0xffff));
    write16(bytes, offset + 2, static_cast<std::uint16_t>(value >> 16));
}

constexpr std::uint32_t unused = 0xffffffffu;
constexpr std::uint32_t end = 0xfffffffeu;

struct CfbEntry {
    std::string name;
    std::uint8_t type;
    std::uint32_t left = unused;
    std::uint32_t right = unused;
    std::uint32_t child = unused;
    std::vector<std::uint8_t> content;
};

std::vector<std::uint8_t> compound(const std::vector<CfbEntry>& entries) {
    constexpr std::size_t sector = 512;
    const auto directories = (entries.size() + 3) / 4;
    const auto minifat = static_cast<std::uint32_t>(1 + directories);
    const auto mini_stream = minifat + 1;
    std::vector<std::uint8_t> bytes((mini_stream + 2) * sector);
    const std::array<std::uint8_t, 8> signature{0xd0, 0xcf, 0x11, 0xe0, 0xa1, 0xb1, 0x1a, 0xe1};
    std::ranges::copy(signature, bytes.begin());
    write16(bytes, 24, 0x003e);
    write16(bytes, 26, 3);
    write16(bytes, 28, 0xfffe);
    write16(bytes, 30, 9);
    write16(bytes, 32, 6);
    write32(bytes, 44, 1);
    write32(bytes, 48, 1);
    write32(bytes, 56, 4096);
    write32(bytes, 60, minifat);
    write32(bytes, 64, 1);
    write32(bytes, 68, end);
    std::fill(bytes.begin() + 76, bytes.begin() + 2 * sector, 0xff);
    write32(bytes, 76, 0);
    write32(bytes, sector, 0xfffffffdu);
    for (std::uint32_t id = 1; id < minifat; ++id) {
        write32(bytes, sector + 4 * id, id + 1 == minifat ? end : id + 1);
    }
    write32(bytes, sector + 4 * minifat, end);
    write32(bytes, sector + 4 * mini_stream, end);
    const auto mini_fat_start = (static_cast<std::size_t>(minifat) + 1) * sector;
    const auto mini_stream_start = (static_cast<std::size_t>(mini_stream) + 1) * sector;
    std::fill(bytes.begin() + static_cast<std::ptrdiff_t>(mini_fat_start),
              bytes.begin() + static_cast<std::ptrdiff_t>(mini_stream_start), 0xff);

    std::uint32_t next_mini = 0;
    for (std::size_t index = 0; index < entries.size(); ++index) {
        const auto& entry = entries[index];
        const auto offset = 2 * sector + index * 128;
        for (std::size_t character = 0; character < entry.name.size(); ++character) {
            write16(bytes, offset + 2 * character, static_cast<unsigned char>(entry.name[character]));
        }
        write16(bytes, offset + 64, static_cast<std::uint16_t>((entry.name.size() + 1) * 2));
        bytes[offset + 66] = entry.type;
        bytes[offset + 67] = 1;
        write32(bytes, offset + 68, entry.left);
        write32(bytes, offset + 72, entry.right);
        write32(bytes, offset + 76, entry.child);
        write32(bytes, offset + 116, end);
        if (entry.type == 2 && !entry.content.empty()) {
            const auto used = static_cast<std::uint32_t>((entry.content.size() + 63) / 64);
            require(next_mini + used <= 8, "The fixture exceeds its single mini stream sector");
            write32(bytes, offset + 116, next_mini);
            write32(bytes, offset + 120, static_cast<std::uint32_t>(entry.content.size()));
            std::ranges::copy(entry.content, bytes.begin() + static_cast<std::ptrdiff_t>(mini_stream_start + next_mini * 64));
            for (auto id = next_mini; id < next_mini + used; ++id) {
                write32(bytes, mini_fat_start + id * 4, id + 1 == next_mini + used ? end : id + 1);
            }
            next_mini += used;
        }
    }
    write32(bytes, 2 * sector + 116, mini_stream);
    write32(bytes, 2 * sector + 120, next_mini * 64);
    return bytes;
}

std::string vba_project() {
    const auto bytes = compound({{"Root Entry", 5, unused, unused, 1},
        {"VBA", 1, unused, unused, 2}, {"dir", 2, unused, unused, unused, {1, 0, 0}}});
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

void record(std::vector<std::uint8_t>& workbook, std::uint16_t type, const std::vector<std::uint8_t>& data) {
    const auto offset = workbook.size();
    workbook.resize(offset + 4);
    write16(workbook, offset, type);
    write16(workbook, offset + 2, static_cast<std::uint16_t>(data.size()));
    workbook.insert(workbook.end(), data.begin(), data.end());
}

Document legacy_excel(bool linked, bool encrypted = false) {
    std::vector<std::uint8_t> workbook;
    record(workbook, 0x0809, {0, 6, 5, 0, 0, 0, 0, 0});
    if (encrypted) {
        record(workbook, 0x002f, {0, 0});
    }
    record(workbook, 0x0085, {0, 0, 0, 0, 2, 1, 5, 0, 'M', 'a', 'c', 'r', 'o'});
    record(workbook, 0x0018, {0x21, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1});
    const std::string target = "file://server.invalid/reference.xls";
    std::vector<std::uint8_t> supbook{1, 0, static_cast<std::uint8_t>(target.size()), 0, 0};
    supbook.insert(supbook.end(), target.begin(), target.end());
    record(workbook, 0x01ae, supbook);
    record(workbook, 0x000a, {});
    record(workbook, 0x0809, {0, 6, 0x10, 0, 0, 0, 0, 0});
    constexpr std::string_view address = "https://example.invalid/reference";
    std::vector<std::uint8_t> hyperlink(36 + (address.size() + 1) * 2);
    write32(hyperlink, 24, 2);
    write32(hyperlink, 28, 0x101);
    write32(hyperlink, 32, static_cast<std::uint32_t>(address.size() + 1));
    for (std::size_t index = 0; index < address.size(); ++index) {
        write16(hyperlink, 36 + index * 2, static_cast<unsigned char>(address[index]));
    }
    record(workbook, 0x01b8, hyperlink);
    record(workbook, 0x000a, {});
    return Document(compound({
        {"Root Entry", 5, unused, unused, 1},
        {"Workbook", 2, unused, 2, unused, std::move(workbook)},
        {"_VBA_PROJECT_CUR", 1, unused, 5, 3},
        {"VBA", 1, unused, unused, 4},
        {"dir", 2, unused, unused, unused, {1, 0}},
        {"ObjectPool", 1, unused, unused, 6},
        {"_Object1", 1, unused, unused, 7},
        {"\x01" "Ole", 2, unused, unused, unused, {1, 0, 0, 2, static_cast<std::uint8_t>(linked), 0, 0, 0}}
    }), "legacy.xls");
}

const OfficeExternalReference& link(const OfficeReport& report, std::string_view id) {
    const auto found = std::ranges::find_if(report.external_references, [&](const auto& item) { return item.location.relationship_id == id; });
    require(found != report.external_references.end(), "Expected an external relationship");
    return *found;
}

bool has_signal(const OfficeExternalReference& link, OfficeLinkSignal signal) {
    return std::ranges::find(link.signals, signal) != link.signals.end();
}

void test_word() {
    const auto document = zip({
        {"[Content_Types].xml", content_types("<Override PartName='/word/document.xml' ContentType='application/vnd.ms-word.document.macroEnabled.main+xml'/>")},
        {"word/document.xml", "<document/>"},
        {"word/_rels/document.xml.rels", relationships(
            "<Relationship Id='vba' Type='http://schemas.microsoft.com/office/2006/relationships/vbaProject' Target='vbaProject.bin'/>"
            "<Relationship Id='ole' Type='http://schemas.openxmlformats.org/officeDocument/2006/relationships/oleObject' Target='embeddings/quoted%20file.bin'/>"
            "<Relationship Id='control' Type='http://schemas.openxmlformats.org/officeDocument/2006/relationships/control' Target='activeX/control.xml'/>"
            "<Relationship Id='missing' Type='http://schemas.openxmlformats.org/officeDocument/2006/relationships/package' Target='embeddings/missing.docx'/>"
            "<Relationship Id='ok' Type='http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink' Target='https://example.invalid/reference' TargetMode='External'/>"
            "<Relationship Id='misdeclared' Type='http://schemas.openxmlformats.org/officeDocument/2006/relationships/hyperlink' Target='file://server.invalid/fixture.exe'/>"
            "<Relationship Id='remote' Type='http://schemas.openxmlformats.org/officeDocument/2006/relationships/attachedTemplate' Target='http://name@203.0.113.7/sample.dotm' TargetMode='External'/>")},
        {"word/vbaProject.bin", vba_project()},
        {"word/embeddings/quoted file.bin", "fixture"},
        {"word/activeX/control.xml", "<control/>"},
        {"docProps/core.xml", "<cp:coreProperties xmlns:cp='http://schemas.openxmlformats.org/package/2006/metadata/core-properties' "
            "xmlns:dc='http://purl.org/dc/elements/1.1/' xmlns:dcterms='http://purl.org/dc/terms/'>"
            "<dc:creator>Alice</dc:creator><cp:lastModifiedBy>Mallory</cp:lastModifiedBy>"
            "<dcterms:created>2024-05-02T10:00:00Z</dcterms:created><dcterms:modified>2024-05-01T10:00:00Z</dcterms:modified>"
            "</cp:coreProperties>"},
        {"docProps/app.xml", "<Properties><Application>Microsoft Office Word</Application><TotalTime>0</TotalTime></Properties>"},
    });
    const auto report = inspect_office(document);
    MetadataReport metadata;
    metadata.properties = report.properties;
    assess_metadata(metadata);
    require(metadata.author == "Alice" && metadata.last_author == "Mallory" && metadata.creator_tool == "Microsoft Office Word",
            "Expected Open XML document properties");
    require(std::ranges::any_of(metadata.signals, [](const auto& item) {
        return item.kind == MetadataSignalKind::modified_before_created;
    }) && std::ranges::any_of(metadata.signals, [](const auto& item) {
        return item.kind == MetadataSignalKind::different_last_author;
    }), "Expected signals from the Office properties");
    const auto findings = office_findings(report);
    require(std::ranges::any_of(findings, [](const auto& item) {
        return item.code == "office.macros" && item.severity == FindingSeverity::high;
    }) && std::ranges::any_of(findings, [](const auto& item) {
        return item.code == "office.flagged_references" && item.severity == FindingSeverity::high && item.view == 2;
    }), "Expected Office findings");
    require(report.container == OfficeContainer::open_xml && report.family == OfficeFamily::word && report.sha256 == document.digest(),
            "The package family should be determined by its contents");
    require(report.macros.size() == 1 && report.macros[0].kind == OfficeMacroKind::vba_project &&
            report.macros[0].has_vba_directory == true && report.macros[0].target_part == "word/vbaProject.bin",
            "Expected a readable VBA directory and the resolved VBA part");
    require(report.embedded_objects.size() == 3 && std::ranges::any_of(report.embedded_objects, [](const auto& item) {
        return item.present && item.target_part == "word/embeddings/quoted file.bin";
    }), "Expected the resolved embedded object");
    require(std::ranges::any_of(report.embedded_objects, [](const auto& item) {
        return item.kind == OfficeEmbeddedKind::active_x && item.present && item.location.relationship_id == "control";
    }), "Expected the ActiveX part to be inventoried");
    require(report.embedded_coverage == OfficeCoverage::partial && std::ranges::any_of(report.embedded_objects, [](const auto& item) {
        return item.kind == OfficeEmbeddedKind::package && !item.present && item.location.relationship_id == "missing";
    }), "Expected the missing embedded part to be reported separately");
    require(link(report, "ok").signals.empty(), "An ordinary HTTPS link should have no suspicious signal");
    const auto& remote = link(report, "remote");
    require(has_signal(remote, OfficeLinkSignal::remote_template) && has_signal(remote, OfficeLinkSignal::userinfo_before_host) &&
            has_signal(remote, OfficeLinkSignal::numeric_host) && has_signal(remote, OfficeLinkSignal::unencrypted_web_link),
            "Expected distinct signals for the external template");
    const auto& misdeclared = link(report, "misdeclared");
    require(has_signal(misdeclared, OfficeLinkSignal::relationship_mode_mismatch) &&
            has_signal(misdeclared, OfficeLinkSignal::launchable_extension) &&
            has_signal(misdeclared, OfficeLinkSignal::file_or_network_path), "Expected mode and path findings for the misdeclared link");
    const auto limited = inspect_office(document, {.max_part_bytes = 500});
    require(limited.external_coverage == OfficeCoverage::partial && !limited.warnings.empty(), "Expected a partial report when relationships exceed the budget");
    require_error(ErrorCode::limit, [&] { (void)inspect_office(document, {.max_entries = 1}); });
}

void test_excel() {
    const auto report = inspect_office(zip({
        {"[Content_Types].xml", content_types(
            "<Override PartName='/xl/workbook.xml' ContentType='application/vnd.ms-excel.sheet.macroEnabled.main+xml'/>"
            "<Override PartName='/xl/macrosheets/sheet1.xml' ContentType='application/vnd.ms-excel.macrosheet+xml'/>")},
        {"xl/workbook.xml", "<workbook xmlns='http://schemas.openxmlformats.org/spreadsheetml/2006/main' "
            "xmlns:r='http://schemas.openxmlformats.org/officeDocument/2006/relationships'>"
            "<sheets><sheet name='Macros' r:id='m1' state='veryHidden'/></sheets>"
            "<definedNames><definedName name='_xlnm.Auto_Open'>Macros!A1</definedName></definedNames></workbook>"},
        {"xl/_rels/workbook.xml.rels", relationships(
            "<Relationship Id='m1' Type='http://schemas.microsoft.com/office/2006/relationships/xlMacrosheet' Target='macrosheets/sheet1.xml'/>")},
        {"xl/macrosheets/sheet1.xml", "<macrosheet/>"}
    }, "fixture.xlsm"));
    require(report.family == OfficeFamily::excel, "Expected Excel package identification");
    require(std::ranges::any_of(report.macros, [](const auto& item) {
        return item.kind == OfficeMacroKind::excel4_macro_sheet && item.name == "Macros" && item.hidden == true &&
            item.target_part == "xl/macrosheets/sheet1.xml" && item.location.relationship_id == "m1";
    }), "Expected the hidden Excel 4.0 macro sheet");
    require(std::ranges::any_of(report.macros, [](const auto& item) {
        return item.kind == OfficeMacroKind::excel4_auto_name && item.name == "_xlnm.Auto_Open";
    }), "Expected the defined automatic name associated with an Excel 4.0 workbook");

    const auto binary = inspect_office(zip({
        {"[Content_Types].xml", content_types("<Override PartName='/xl/workbook.bin' ContentType='application/vnd.ms-excel.sheet.binary.macroEnabled.main'/>")},
        {"xl/workbook.bin", "fixture"},
        {"xl/_rels/workbook.bin.rels", relationships(
            "<Relationship Id='macro' Type='http://schemas.microsoft.com/office/2006/relationships/xlIntlMacrosheet' Target='macrosheets/sheet1.bin'/>")},
        {"xl/macrosheets/sheet1.bin", "fixture"}
    }, "fixture.xlsb"));
    require(binary.family == OfficeFamily::excel && binary.macros.size() == 1 && binary.macros[0].present &&
            binary.macro_coverage == OfficeCoverage::partial, "Expected XLSB macro sheet discovery with binary-name coverage marked partial");
    const auto xl_names = inspect_office(zip({
        {"[Content_Types].xml", content_types("<Override PartName='/xl/workbook.xml' ContentType='application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml'/>")},
        {"xl/workbook.xml", "<workbook xmlns='http://schemas.openxmlformats.org/spreadsheetml/2006/main'>"
            "<definedNames><definedName name='_xlnm.Auto_Close'>Sheet1!A1</definedName></definedNames></workbook>"}
    }));
    require(xl_names.macros.size() == 1 && xl_names.macros.front().kind == OfficeMacroKind::excel4_auto_name,
            "Expected an automatic name without a separately declared macro sheet");
}

void test_compound() {
    const auto report = inspect_office(legacy_excel(false));
    require(report.container == OfficeContainer::compound && report.family == OfficeFamily::excel &&
            report.external_coverage == OfficeCoverage::partial, "Expected compound Excel evidence with documented legacy link coverage");
    require(std::ranges::any_of(report.macros, [](const auto& item) {
        return item.kind == OfficeMacroKind::excel4_macro_sheet && item.location.offset.has_value() && item.name == "Macro" && item.hidden == true;
    }), "Expected the macro sheet declared in a BIFF BoundSheet record");
    require(std::ranges::any_of(report.macros, [](const auto& item) { return item.has_vba_directory == true; }),
            "Expected the legacy VBA directory");
    require(std::ranges::any_of(report.macros, [](const auto& item) {
        return item.kind == OfficeMacroKind::excel4_auto_name && item.name == "Auto_Open" && item.location.offset.has_value();
    }), "Expected the built-in automatic name in the BIFF workbook globals");
    require(report.embedded_objects.size() == 1 && report.embedded_objects[0].target_part == "ObjectPool/_Object1",
            "Expected the compound embedded object");
    require(report.external_references.size() == 2 && report.external_references[0].kind == OfficeExternalKind::workbook,
            "Expected external workbook evidence from SupBook");
    require(report.external_references[1].kind == OfficeExternalKind::hyperlink &&
            report.external_references[1].target == "https://example.invalid/reference" &&
            report.external_references[1].signals.empty(), "Expected the BIFF hyperlink target after the workbook globals");
    const auto linked = inspect_office(legacy_excel(true));
    require(linked.embedded_objects.empty() && std::ranges::any_of(linked.external_references, [](const auto& item) {
        return item.kind == OfficeExternalKind::linked_object && item.location.offset == 4;
    }), "Expected the linked OLE flag to be inventoried without treating it as an embedding");
    const auto encrypted = inspect_office(legacy_excel(false, true));
    require(encrypted.encrypted && encrypted.macro_coverage == OfficeCoverage::partial && encrypted.macros.size() == 1,
            "Expected BIFF inspection to stop at FilePass while retaining independent VBA evidence");
    const auto package = inspect_office(Document(compound({{"Root Entry", 5, unused, unused, 1},
        {"EncryptionInfo", 2, unused, 2, unused, {4, 0}}, {"EncryptedPackage", 2, unused, unused, unused, {1, 0}}})));
    require(package.encrypted && package.container == OfficeContainer::encrypted_package &&
            package.macro_coverage == OfficeCoverage::unavailable, "Expected encrypted package identification");
}

void test_invalid() {
    require_error(ErrorCode::unsupported, [] { (void)inspect_office(zip({{"not-office.txt", "fixture"}})); });
    require_error(ErrorCode::malformed, [] { (void)inspect_office(zip({{"same.bin", "a"}, {"SAME.bin", "b"}})); });
    require_error(ErrorCode::malformed, [] { (void)inspect_office(zip({{"../unsafe.bin", "fixture"}})); });
    auto bytes = compound({{"Root Entry", 5, unused, unused, 1}, {"WordDocument", 2, unused, 1, unused, {1}}});
    require_error(ErrorCode::malformed, [&] { (void)inspect_office(Document(std::move(bytes))); });
    const auto invalid_xml = inspect_office(zip({
        {"[Content_Types].xml", content_types("<Override PartName='/word/document.xml' ContentType='application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml'/>")},
        {"word/document.xml", "<document/>"},
        {"word/_rels/document.xml.rels", "<!DOCTYPE Relationships []>" + relationships("")}
    }));
    require(invalid_xml.external_coverage == OfficeCoverage::partial && !invalid_xml.warnings.empty(),
            "A relationship part with a DTD should be skipped and reported");
}

} // namespace

int main() {
    try {
        test_word();
        test_excel();
        test_compound();
        test_invalid();
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
