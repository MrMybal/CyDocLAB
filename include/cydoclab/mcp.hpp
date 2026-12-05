#pragma once

#include <cydoclab/document.hpp>
#include <cymcp/resources.hpp>
#ifdef CYDOCLAB_MCP_CODE_MODE
#include <cymcp/code_mode.hpp>
#endif

namespace cydoclab {

struct McpOptions {
    bool code_mode = false; // Runtime opt-in, even in a Code Mode build.
    cymcp::ToolGatewayOptions gateway;
#ifdef CYDOCLAB_MCP_CODE_MODE
    cymcp::CodeModeOptions execution;
#endif
};

// Wrap the ENTIRE host registry without changing any operation or policy. The
// same resources must be passed to the transport. Copies retain their handlers.
class McpIntegration {
public:
    McpIntegration(std::shared_ptr<const cymcp::Registry> operations,
                   std::shared_ptr<cymcp::ResourceRegistry> resources, McpOptions = {});
    [[nodiscard]] std::shared_ptr<const cymcp::Registry> tools() const { return tools_; }
    [[nodiscard]] std::shared_ptr<cymcp::ResourceRegistry> resources() const { return resources_; }
private:
    std::shared_ptr<const cymcp::Registry> tools_;
    std::shared_ptr<cymcp::ResourceRegistry> resources_;
};

// The host imports immutable snapshots after its normal authorization/import
// flow. No operation accepts a filesystem path. A running call holds its own
// shared snapshot until it finishes, including after host removal/cancellation.
class McpDocuments {
public:
    explicit McpDocuments(std::size_t max_bytes = 128 * 1024 * 1024,
                          std::size_t max_documents = 128);
    std::string add(Document, const std::string& principal);
    void remove(const std::string& id, const std::string& principal);
    void register_tools(cymcp::Registry&) const;
private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

// Explicit opt-in for one host-selected text file. Only metadata is read here;
// bytes are loaded on first authorized read, bounded and then frozen. The URI is
// independent of the path. Web links and CyDoc reader links remain index-only.
cymcp::Resource mcp_document_resource(std::string uri, std::string name,
    std::filesystem::path file, std::string mime_type = "text/markdown",
    std::size_t max_bytes = 4 * 1024 * 1024);

} // namespace cydoclab
