#include <cydoclab/mcp.hpp>
#include <cymcp/mcp.hpp>
#include <cymcp/insight.hpp>
#include "native/manual_link.hpp"
#if CYMCP_INSIGHT_ENABLED
#include <CyInsightLib/CyInsight.hpp>
#endif
#include <fstream>
#include <iostream>
#include <cstdlib>
#include <iterator>
#include <optional>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace {
using cymcp::Json;
std::filesystem::path executable_directory(const char* argument) {
#ifdef _WIN32
    std::wstring path(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length == path.size()) throw cymcp::Error("IOError", "Cannot locate the MCP executable");
    path.resize(length);
    return std::filesystem::path(path).parent_path();
#elif defined(__linux__)
    return std::filesystem::canonical("/proc/self/exe").parent_path();
#else
    return std::filesystem::absolute(argument).parent_path();
#endif
}
std::filesystem::path utf8_path(const std::string& value) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(value.data()), value.size()));
}
std::filesystem::path relative_to(const std::filesystem::path& root, const std::string& file) {
    auto path = utf8_path(file);
    return path.is_absolute() ? path : root / path;
}
void documentation(const Json& entries, const std::filesystem::path& root,
                   cydoclab::McpOptions& options, cymcp::ResourceRegistry& resources) {
    for (const auto& entry : entries) {
        cymcp::DocumentationLink link;
        link.id = entry.at("id");
        link.title = entry.at("title");
        link.uri = entry.at("uri");
        link.kind = entry.value("kind", "app");
        link.format = entry.value("format", "link");
        link.mime_type = entry.value("mime_type", "text/plain");
        link.description = entry.value("description", "");
        link.language = entry.value("language", "");
        link.version = entry.value("version", "");
        options.gateway.documentation.push_back(link);
        if (entry.contains("resource_file"))
            resources.add(cydoclab::mcp_document_resource(link.uri, link.title,
                relative_to(root, entry.at("resource_file")), link.mime_type));
    }
}
int run(int argc, char** argv) {
    cydoclab::McpOptions options;
#ifdef CYDOCLAB_MCP_CODE_MODE
    options.code_mode = true;
#endif
    std::optional<bool> code_override;
    bool documentation_enabled = true;
    std::vector<std::filesystem::path> inputs;
    std::filesystem::path config_file, doc_root;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--code-mode") code_override = true;
        else if (arg == "--no-code-mode") code_override = false;
        else if (arg == "--no-documentation") documentation_enabled = false;
        else if (arg == "--version") {
            std::cout << "CyDocLab " << CYDOCLAB_MCP_APP_VERSION << " / CyMCPSDK " << cymcp::version << '\n';
            return 0;
        }
        else if ((arg == "--input" || arg == "--config" || arg == "--documentation-root") && i + 1 < argc) {
            auto path = utf8_path(argv[++i]);
            if (arg == "--input") inputs.push_back(std::move(path));
            else if (arg == "--config") config_file = std::move(path);
            else doc_root = std::move(path);
        } else if (arg == "--help") {
            std::cerr << "cydoclab_mcp_server [--input FILE]... [--config FILE] [--documentation-root DIR]\n"
                "[--code-mode|--no-code-mode] [--no-documentation] [--version]\n"
                "Code Mode (when compiled) and bundled documentation discovery are enabled by default.\n"
                "Native MCP over stdio. Only explicitly imported input snapshots are accessible.\n";
            return 0;
        } else throw cymcp::Error("InvalidArgument", "Unknown option or missing option value; use --help");
    }
    Json config = Json::object();
    if (!config_file.empty()) {
        if (std::filesystem::file_size(config_file) > 1024 * 1024)
            throw cymcp::Error("LimitExceeded", "MCP configuration exceeds 1 MiB");
        std::ifstream file(config_file, std::ios::binary);
        if (!file) throw cymcp::Error("IOError", "Cannot open the MCP configuration");
        config = cymcp::parse_json(std::string(std::istreambuf_iterator<char>(file), {}));
    }
    options.code_mode = code_override.value_or(config.value("code_mode", options.code_mode));
    if (doc_root.empty() && documentation_enabled && !config.contains("documentation")) {
        const auto directory = executable_directory(argv[0]);
        for (const auto& candidate : {directory / "Documentation", directory.parent_path() / "Documentation",
                directory.parent_path() / "share/CyDocLab/Documentation"}) {
            if (std::filesystem::is_regular_file(candidate / "DocAI.md") &&
                std::filesystem::is_regular_file(candidate / "DocData/manifest.json")) {
                doc_root = candidate;
                break;
            }
        }
    }
    options.gateway.page_size = config.value("page_size", options.gateway.page_size);
    options.gateway.inline_bytes = config.value("inline_bytes", options.gateway.inline_bytes);
    // One stdio child belongs to its launching local principal. No network
    // listener or arbitrary path operation is registered. Embedders supply
    // their own policies to McpIntegration instead of inheriting this policy.
    auto operations = std::make_shared<cymcp::Registry>(cymcp::Policy::allow_all());
    auto resources = std::make_shared<cymcp::ResourceRegistry>(cymcp::Policy::allow_all(), options.gateway.resources);
    cydoclab::McpDocuments documents;
    for (const auto& path : inputs) documents.add(cydoclab::Document::open(path), "local");
    documents.register_tools(*operations);
    if (documentation_enabled && config.contains("documentation"))
        documentation(config.at("documentation"), config_file.parent_path(), options, *resources);
    if (documentation_enabled && !doc_root.empty()) {
        documentation(Json::array({
            {{"id", "ai-guide"}, {"title", "CyDocLab AI guide"}, {"uri", "cydoclab://docs/ai"},
                {"kind", "ai"}, {"format", "markdown"}, {"mime_type", "text/markdown"}, {"resource_file", "DocAI.md"}},
            {{"id", "manual"}, {"title", "CyDocLab complete manual"},
                {"uri", app::manual_link(doc_root / "Documentation.html", "en")},
                {"kind", "app"}, {"format", "cydoc"}, {"mime_type", "text/html"}},
            {{"id", "manual-data"}, {"title", "CyDocLab complete manual content (English and French)"},
                {"uri", "cydoclab://docs/manual-data"}, {"kind", "app"}, {"format", "json"},
                {"mime_type", "application/json"}, {"resource_file", "DocData/manifest.json"}}
        }), doc_root, options, *resources);
    }
    cydoclab::McpIntegration integration(operations, resources, options);
    cymcp::McpServerOptions transport;
    transport.resources = integration.resources();
    cymcp::McpServer server(*integration.tools(), "CyDocLab", transport);
    CYMCP_INSIGHT_THREAD_NAME("CyDocLab/MCP/Main");
    CYMCP_INSIGHT_SCOPE("CyDocLab/MCP/Serve");
    server.serve_stdio(std::cin, std::cout);
    return 0; // server and all workers finish before the host trace session
}
} // namespace

int start(int argc, char** argv) {
    try {
#if CYMCP_INSIGHT_ENABLED
        cyi::Session session; // The application owns the only process-wide session.
        if (const auto* path = std::getenv("CYDOCLAB_TRACE_FILE"); path && *path) {
            cyi::Config config;
            config.file = path;
            std::string error;
            if (!session.Start(config, error)) std::cerr << "CyDocLab: trace capture unavailable\n";
        }
#endif
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "CyDocLab MCP: " << error.what() << '\n';
        return 1;
    }
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) {
    std::vector<std::string> arguments;
    std::vector<char*> pointers;
    arguments.reserve(argc);
    for (int i = 0; i < argc; ++i) arguments.push_back(cymcp::path_utf8(std::filesystem::path(argv[i])));
    for (auto& argument : arguments) pointers.push_back(argument.data());
    return start(argc, pointers.data());
}
#else
int main(int argc, char** argv) { return start(argc, argv); }
#endif
