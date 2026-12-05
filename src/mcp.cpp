#include <cydoclab/mcp.hpp>
#include <cydoclab/findings.hpp>
#include <cydoclab/metadata.hpp>
#include <cydoclab/pdf.hpp>
#include <cymcp/insight.hpp>

#include <fstream>
#include <optional>
#include <utility>

namespace cydoclab {
namespace {
using cymcp::Json;
using cymcp::CallContext;

Json object_schema(Json properties, Json required = Json::array()) {
    return {{"type", "object"}, {"properties", std::move(properties)},
            {"required", std::move(required)}, {"additionalProperties", false}};
}
Json id_schema() { return {{"type", "string"}, {"minLength", 1}, {"maxLength", 128}}; }
Json ref_json(PdfObjectRef ref) { return {{"number", ref.number}, {"generation", ref.generation}}; }
Json refs_json(const std::vector<PdfObjectRef>& refs) {
    auto result = Json::array();
    for (auto ref : refs) result.push_back(ref_json(ref));
    return result;
}
Json findings_json(const std::vector<Finding>& findings) {
    auto result = Json::array();
    for (const auto& f : findings)
        result.push_back({{"code", f.code}, {"severity", finding_severity_name(f.severity)},
            {"title", finding_text(f.title, f.title_values)},
            {"detail", finding_text(f.detail, f.detail_values)}, {"view", f.view}, {"item", f.item}});
    return result;
}
const char* format_name(DocumentFormat format) {
    constexpr const char* names[]{"unknown", "pdf", "zip", "ole_compound", "png", "jpeg", "tiff"};
    return names[static_cast<int>(format)];
}
Json identity(const std::string& id, const Document& doc) {
    return {{"id", id}, {"name", doc.name()}, {"sha256", doc.digest()},
            {"bytes", doc.bytes().size()}, {"format", format_name(doc.format())}};
}
PdfOptions pdf_options(const Json& args) {
    PdfOptions options;
    options.password = args.value("password", "");
    options.max_objects = args.value("max_objects", options.max_objects);
    options.max_revisions = args.value("max_revisions", options.max_revisions);
    options.max_indicator_nodes = args.value("max_indicator_nodes", options.max_indicator_nodes);
    options.max_object_bytes = args.value("max_object_bytes", options.max_object_bytes);
    return options;
}
Json bounded_integer(std::size_t maximum, std::size_t minimum = 1) {
    return {{"type", "integer"}, {"minimum", minimum}, {"maximum", maximum}};
}
Json pdf_properties() {
    return {{"document", id_schema()}, {"password", {{"type", "string"}, {"maxLength", 4096}}},
        {"max_objects", bounded_integer(50000)}, {"max_revisions", bounded_integer(16)},
        {"max_indicator_nodes", bounded_integer(250000)}, {"max_object_bytes", bounded_integer(65536)}};
}
Json pdf_json(const PdfReport& report) {
    Json result{{"sha256", report.sha256}, {"parser_version", report.parser_version},
        {"pdf_version", report.pdf_version}, {"encrypted", report.encrypted}, {"linearized", report.linearized},
        {"revision_history_complete", report.revision_history_complete},
        {"indicator_search_complete", report.indicator_search_complete}, {"warnings", report.warnings},
        {"findings", findings_json(pdf_findings(report))}};
    result["objects"] = Json::array();
    for (const auto& o : report.objects) {
        Json item{{"ref", ref_json(o.ref)}, {"kind", o.kind}, {"type", o.type}, {"subtype", o.subtype}};
        if (o.location.offset) item["offset"] = *o.location.offset;
        if (o.location.object_stream) item["object_stream"] = *o.location.object_stream;
        if (o.location.stream_index) item["stream_index"] = *o.location.stream_index;
        result["objects"].push_back(std::move(item));
    }
    result["pages"] = Json::array();
    for (const auto& page : report.pages) {
        Json fonts = Json::array();
        for (const auto& f : page.fonts) {
            Json item{{"resource_name", f.resource_name}, {"base_font", f.base_font},
                {"subtype", f.subtype}, {"embedded", f.embedded}};
            if (f.object) item["object"] = ref_json(*f.object);
            fonts.push_back(std::move(item));
        }
        result["pages"].push_back({{"number", page.number}, {"object", ref_json(page.object)},
            {"contents", refs_json(page.contents)}, {"fonts", std::move(fonts)}});
    }
    result["revisions"] = Json::array();
    for (const auto& r : report.revisions)
        result["revisions"].push_back({{"xref_offset", r.xref_offset}, {"end_offset", r.end_offset},
            {"added", refs_json(r.added)}, {"replaced", refs_json(r.replaced)}, {"removed", refs_json(r.removed)}});
    result["signatures"] = Json::array();
    for (const auto& s : report.signatures)
        result["signatures"].push_back({{"object", ref_json(s.object)}, {"byte_range", s.byte_range}});
    result["indicators"] = Json::array();
    constexpr const char* kinds[]{"javascript", "launch", "uri", "external_file", "open_action", "additional_actions", "embedded_file"};
    for (const auto& i : report.indicators) {
        Json item{{"kind", kinds[static_cast<int>(i.kind)]}, {"path", i.path}, {"target", i.target}};
        if (i.object) item["object"] = ref_json(*i.object);
        result["indicators"].push_back(std::move(item));
    }
    return result;
}
Json metadata_json(const MetadataReport& report) {
    Json result{{"sha256", report.sha256}, {"format", format_name(report.format)}, {"title", report.title},
        {"author", report.author}, {"last_author", report.last_author}, {"creator_tool", report.creator_tool},
        {"producer", report.producer}, {"created", report.created}, {"modified", report.modified},
        {"complete", report.complete}, {"warnings", report.warnings},
        {"findings", findings_json(metadata_findings(report))}};
    result["properties"] = Json::array();
    constexpr const char* sources[]{"pdf_info", "pdf_xmp", "pdf_trailer", "office_core", "office_app",
        "office_custom", "office_summary", "exif", "png_text"};
    for (const auto& p : report.properties)
        result["properties"].push_back({{"source", sources[static_cast<int>(p.source)]}, {"name", p.name}, {"value", p.value}});
    result["history"] = Json::array();
    for (const auto& e : report.history)
        result["history"].push_back({{"action", e.action}, {"when", e.when}, {"software", e.software}, {"changed", e.changed}});
    result["signals"] = Json::array();
    constexpr const char* kinds[]{"modified_before_created", "dates_disagree", "software_disagrees",
        "editing_software", "edit_history", "derived_document", "file_identifiers_differ",
        "different_last_author", "future_date", "no_metadata"};
    for (const auto& s : report.signals)
        result["signals"].push_back({{"kind", kinds[static_cast<int>(s.kind)]}, {"detail", s.detail}});
    return result;
}
} // namespace

McpIntegration::McpIntegration(std::shared_ptr<const cymcp::Registry> operations,
    std::shared_ptr<cymcp::ResourceRegistry> resources, McpOptions options) {
    if (!operations || !resources)
        throw cymcp::Error("InvalidConfiguration", "Provide host operations and an explicitly authorized resource registry");
    if (std::string_view(cymcp::version) != "0.8.0")
        throw cymcp::Error("InvalidConfiguration", "This integration requires CyMCPSDK 0.8.0");
    resources_ = std::move(resources);
    if (options.code_mode) {
#ifdef CYDOCLAB_MCP_CODE_MODE
        options.execution.gateway = std::move(options.gateway);
        cymcp::CodeModeGateway gateway(std::move(operations), std::move(options.execution), resources_);
        tools_ = gateway.tools();
#else
        throw cymcp::Error("Unsupported", "Rebuild with CYMCP_BUILD_CODE_MODE=ON to enable Code Mode");
#endif
    } else {
        cymcp::ToolGateway gateway(std::move(operations), std::move(options.gateway), resources_);
        tools_ = gateway.tools();
    }
}

struct McpDocuments::Impl {
    struct Entry { std::string owner; std::shared_ptr<const Document> document; };
    std::mutex mutex;
    std::map<std::string, Entry> documents;
    std::size_t bytes = 0, max_bytes, max_documents;
    std::shared_ptr<const Document> get(const std::string& id, const CallContext& context) {
        context.cancellation.check();
        std::lock_guard lock(mutex);
        auto it = documents.find(id);
        if (it == documents.end() || it->second.owner != context.principal)
            throw cymcp::Error("NotFound", "Document is unavailable for this principal");
        return it->second.document;
    }
};
McpDocuments::McpDocuments(std::size_t max_bytes, std::size_t max_documents) : impl_(std::make_shared<Impl>()) {
    if (!max_bytes || !max_documents) throw cymcp::Error("InvalidConfiguration", "Document quotas must be positive");
    impl_->max_bytes = max_bytes;
    impl_->max_documents = max_documents;
}
std::string McpDocuments::add(Document doc, const std::string& principal) {
    if (principal.empty()) throw cymcp::Error("InvalidArgument", "A document owner is required");
    std::lock_guard lock(impl_->mutex);
    if (impl_->documents.size() >= impl_->max_documents || doc.bytes().size() > impl_->max_bytes - impl_->bytes)
        throw cymcp::Error("LimitExceeded", "Imported document quota exceeded");
    const auto id = cymcp::random_token(16);
    auto snapshot = std::make_shared<const Document>(std::move(doc));
    impl_->documents.emplace(id, Impl::Entry{principal, snapshot});
    impl_->bytes += snapshot->bytes().size();
    return id;
}
void McpDocuments::remove(const std::string& id, const std::string& principal) {
    std::lock_guard lock(impl_->mutex);
    auto it = impl_->documents.find(id);
    if (it == impl_->documents.end() || it->second.owner != principal)
        throw cymcp::Error("NotFound", "Document is unavailable for this principal");
    impl_->bytes -= it->second.document->bytes().size();
    impl_->documents.erase(it);
}
void McpDocuments::register_tools(cymcp::Registry& registry) const {
    const auto state = impl_;
    const auto add = [&](std::string name, std::string description, Json schema, auto handler) {
        cymcp::Operation op;
        op.name = std::move(name);
        op.description = std::move(description);
        op.input_schema = std::move(schema);
        op.output_schema = {{"type", "object"}};
        op.read_only = true;
        op.handler = [handler](const Json& args, const CallContext& context) -> Json {
            CYMCP_INSIGHT_SCOPE("CyDocLab/MCP/Inspect");
            context.cancellation.check();
            try {
                auto result = handler(args, context);
                // Native parsers finish cooperatively, as in the existing desktop.
                context.cancellation.check();
                return result;
            } catch (const cydoclab::Error& error) {
                constexpr const char* codes[]{"InvalidArgument", "IOError", "Unsupported", "Malformed", "LimitExceeded", "Integrity", "PasswordRequired"};
                throw cymcp::Error(codes[static_cast<int>(error.code())], error.what());
            }
        };
        registry.add(std::move(op));
    };
    add("document.list", "List immutable documents explicitly imported by the host for the current principal; returns opaque IDs, format, size and SHA-256, never filesystem paths.",
        object_schema(Json::object()), [state](const Json&, const CallContext& ctx) {
            auto docs = Json::array();
            std::lock_guard lock(state->mutex);
            for (const auto& [id, entry] : state->documents)
                if (entry.owner == ctx.principal) docs.push_back(identity(id, *entry.document));
            return Json{{"documents", std::move(docs)}};
        });
    add("document.info", "Get the name, detected format, byte count and SHA-256 of one authorized imported document. Use document.list to find its ID.",
        object_schema({{"document", id_schema()}}, {"document"}), [state](const Json& args, const CallContext& ctx) {
            const auto id = args.at("document").get<std::string>();
            return identity(id, *state->get(id, ctx));
        });
    add("pdf.inspect", "Inspect a PDF snapshot: objects, pages, fonts, revisions, static actions/links, declared signatures, warnings and prioritized findings. No active content runs. Coverage flags identify incomplete inventories; grep can filter the retained report.",
        object_schema(pdf_properties(), {"document"}), [state](const Json& args, const CallContext& ctx) {
            auto doc = state->get(args.at("document"), ctx);
            return pdf_json(inspect_pdf(*doc, pdf_options(args)));
        });
    auto props = pdf_properties();
    props["number"] = bounded_integer(2147483647);
    props["generation"] = bounded_integer(65535, 0);
    props["revision"] = bounded_integer(15, 0);
    add("pdf.read_object", "Read bounded PDF object syntax (a stream returns its dictionary), optionally from a zero-based historical revision in pdf.inspect. Returns truncated when max_object_bytes limits the preview.",
        object_schema(std::move(props), {"document", "number"}), [state](const Json& args, const CallContext& ctx) {
            auto doc = state->get(args.at("document"), ctx);
            std::optional<std::size_t> revision;
            if (args.contains("revision")) revision = args.at("revision").get<std::size_t>();
            const auto details = read_pdf_object(*doc, {args.at("number").get<int>(), args.value("generation", 0)}, pdf_options(args), revision);
            return Json{{"syntax", details.syntax}, {"truncated", details.truncated}};
        });
    add("metadata.inspect", "Read PDF Info/XMP/identifiers or JPEG/TIFF/PNG metadata, edit history, date/software inconsistencies and findings. Office properties require the separate Office module. Returns coverage and warnings; never alters the document.",
        object_schema({{"document", id_schema()}}, {"document"}), [state](const Json& args, const CallContext& ctx) {
            auto doc = state->get(args.at("document"), ctx);
            return metadata_json(inspect_metadata(*doc));
        });
    add("metadata.parse_time", "Parse a PDF, ISO 8601, EXIF or Office date. Returns parsed=false for unrecognized text; a parsed date includes Unix seconds and whether an explicit time zone was present.",
        object_schema({{"value", {{"type", "string"}, {"maxLength", 4096}}}}, {"value"}), [](const Json& args, const CallContext&) {
            const auto time = parse_metadata_time(args.at("value").get<std::string>());
            if (!time) return Json{{"parsed", false}};
            return Json{{"parsed", true}, {"unix_seconds", time->time.time_since_epoch().count()}, {"zoned", time->zoned}};
        });
}

cymcp::Resource mcp_document_resource(std::string uri, std::string name,
    std::filesystem::path file, std::string mime_type, std::size_t max_bytes) {
    struct Snapshot { std::mutex mutex; std::optional<std::string> bytes; };
    const auto size = std::filesystem::file_size(file); // metadata only, not content
    if (size > max_bytes) throw cymcp::Error("LimitExceeded", "Documentation resource exceeds its byte limit");
    auto snapshot = std::make_shared<Snapshot>();
    cymcp::Resource resource;
    resource.uri = std::move(uri);
    resource.name = std::move(name);
    resource.description = "Host-selected documentation, loaded only on authorized resource read";
    resource.mime_type = std::move(mime_type);
    resource.size = static_cast<std::size_t>(size);
    resource.read = [snapshot, file = std::move(file), size](std::size_t offset, std::size_t length, const CallContext& ctx) {
        CYMCP_INSIGHT_SCOPE("CyDocLab/MCP/ReadDocumentation");
        ctx.cancellation.check();
        std::lock_guard lock(snapshot->mutex);
        if (!snapshot->bytes) {
            std::ifstream input(file, std::ios::binary);
            if (!input) throw cymcp::Error("IOError", "Cannot open the selected documentation resource");
            std::string bytes(static_cast<std::size_t>(size), '\0');
            if (!input.read(bytes.data(), static_cast<std::streamsize>(size)) || input.peek() != std::char_traits<char>::eof())
                throw cymcp::Error("ResourceChanged", "Documentation changed; the host must register a new resource");
            ctx.cancellation.check();
            snapshot->bytes = std::move(bytes);
        }
        if (offset >= size) return std::string{};
        return snapshot->bytes->substr(offset, length);
    };
    return resource;
}
} // namespace cydoclab
