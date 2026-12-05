#include <cydoclab/mcp.hpp>
#include <cymcp/insight.hpp>
#include <atomic>
#include <fstream>
#include <future>
#include <iostream>
#include <set>
#include <iomanip>
#include <sstream>
#if CYMCP_INSIGHT_ENABLED
#include <CyInsightLib/Trace.hpp>
#endif

using namespace cymcp;
using namespace cydoclab;
namespace {
void check(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
template<class F> void error(const std::string& code, F call) {
    try { call(); } catch (const cymcp::Error& e) {
        if (e.code != code) throw std::runtime_error("Expected " + code + ", got " + e.code + ": " + e.what());
        return;
    }
    throw std::runtime_error("Expected a rejected call: " + code);
}
struct Fixture {
    std::shared_ptr<Registry> native = std::make_shared<Registry>(Policy([](const auto& ctx, const auto& name, const auto&) {
        return ctx.principal != "denied" && name != "secret.mutate" ? Decision::allow : Decision::deny;
    }));
    std::shared_ptr<ResourceRegistry> resources = std::make_shared<ResourceRegistry>(Policy([](const auto& ctx, const auto&, const auto&) {
        return ctx.principal == "denied" ? Decision::deny : Decision::allow;
    }));
    McpDocuments documents;
    std::atomic_int calls{0};
    std::string id;
    Fixture() {
        // A real minimal PDF with a complete xref table. Its URI stays inert.
        const std::vector<std::string> objects{
            "<< /Type /Catalog /Pages 2 0 R /OpenAction << /S /URI /URI (https://example.invalid/private) >> >>",
            "<< /Type /Pages /Count 0 /Kids [] >>", "<< /Title (Test report) >>"};
        std::string pdf = "%PDF-1.4\n";
        std::ostringstream xref;
        xref << "xref\n0 4\n0000000000 65535 f \n";
        for (std::size_t n = 0; n < objects.size(); ++n) {
            xref << std::setfill('0') << std::setw(10) << pdf.size() << " 00000 n \n";
            pdf += std::to_string(n + 1) + " 0 obj\n" + objects[n] + "\nendobj\n";
        }
        const auto start = pdf.size();
        pdf += xref.str() + "trailer\n<< /Root 1 0 R /Info 3 0 R /Size 4 >>\nstartxref\n" + std::to_string(start) + "\n%%EOF\n";
        id = documents.add(Document({pdf.begin(), pdf.end()}, "private.pdf"), "local");
        documents.register_tools(*native);
        native->add({"audit.lines", "Audit diagnostic text, error lines and surrounding context", {{"type", "object"}, {"additionalProperties", false}},
            Json::object(), true, [this](const auto&, const auto&) {
                ++calls; return Json("before\nERROR one\nafter\nerror two\nend\nerror three\nlast");
            }});
        native->add({"secret.mutate", "A denied operation must stay denied through every gateway", {{"type", "object"}}, Json::object(), false,
            [this](const auto&, const auto&) { ++calls; return Json::object(); }});
    }
    McpOptions options(bool code) {
        McpOptions opts;
        opts.code_mode = code;
        opts.gateway.page_size = 2;
        return opts;
    }
};
Json invoke(const McpIntegration& integration, const std::string& name, Json args = Json::object(), const CallContext& ctx = {}) {
    return integration.tools()->invoke(name, args, ctx);
}
Json call(const McpIntegration& integration, std::string name, Json args = Json::object(), const CallContext& ctx = {}) {
    return invoke(integration, "cy_tools_call", {{"name", name}, {"arguments", args}}, ctx);
}
void discovery(bool code) {
    Fixture f;
    McpIntegration g(f.native, f.resources, f.options(code));
    check(g.tools()->size() == (code ? 6 : 5), "Only gateway schemas are in bootstrap");
    const auto bootstrap = g.tools()->describe().dump();
    check(bootstrap.find("pdf.inspect") == std::string::npos, "No application schema in bootstrap");
    std::set<std::string> names;
    Json args = Json::object();
    do {
        const auto page = invoke(g, "cy_tools_search", args);
        for (const auto& op : page.at("tools")) names.insert(op.at("name"));
        if (!page.contains("nextCursor")) break;
        args["cursor"] = page["nextCursor"];
    } while (true);
    check(names.size() == f.native->size() && names.contains("secret.mutate"), "Every host operation stays discoverable");
    const auto schema = invoke(g, "cy_tools_describe", {{"name", "pdf.read_object"}});
    check(schema.at("inputSchema") == f.native->describe("pdf.read_object").at("inputSchema"), "Original schema survives");
    Json groups = Json::object();
    args = {{"view", "categories"}};
    do {
        const auto page = invoke(g, "cy_tools_search", args);
        check(page.at("total_functions") == f.native->size(), "Total function count");
        for (const auto& cat : page.at("categories")) groups[cat.at("name").get<std::string>()] = cat.at("functions");
        if (!page.contains("nextCursor")) break;
        args["cursor"] = page["nextCursor"];
    } while (true);
    check(groups == Json({{"document", 2}, {"metadata", 2}, {"pdf", 2}, {"audit", 1}, {"secret", 1}}), "Categories/counts match the project API");
    auto page = invoke(g, "cy_tools_search", {{"category", "pdf"}, {"query", "historical"}});
    check(page.at("tools").size() == 1 && page["tools"][0]["name"] == "pdf.read_object", "Category and full description search");
    check(invoke(g, "cy_tools_search", {{"category", "p"}}).at("tools").empty(), "Category filter is exact");
    check(f.calls == 0, "Discovery never invokes operations");
}
void grep(bool code) {
    Fixture f;
    McpIntegration g(f.native, f.resources, f.options(code));
    Json query{{"text", "error"}, {"ignore_case", true}, {"limit", 1}, {"context_lines", 1}};
    auto page = invoke(g, "cy_tools_call", {{"name", "audit.lines"}, {"arguments", Json::object()}, {"grep", query}});
    check(f.calls == 1 && page.at("matches").size() == 1, "One native call, one bounded match");
    check(!page.at("matches")[0].at("before").empty() && !page.at("matches")[0].at("after").empty(), "Context lines returned");
    const auto uri = page.at("resource").at("uri");
    query["uri"] = uri;
    auto wrong = query;
    wrong["cursor"] = page.at("nextCursor");
    wrong["context_lines"] = 0;
    error("SearchExpired", [&] { invoke(g, "cy_resources_grep", wrong); });
    std::size_t count = page.at("matches").size();
    while (page.contains("nextCursor")) {
        query["cursor"] = page.at("nextCursor");
        page = invoke(g, "cy_resources_grep", query);
        count += page.at("matches").size();
    }
    check(count == 3 && f.calls == 1, "Pagination reads the retained result, never replays the operation");
    CallContext other; other.principal = "other";
    error("ResourceNotFound", [&] { invoke(g, "cy_resources_read", {{"uri", uri}}, other); });
    error("InvalidParameters", [&] { invoke(g, "cy_tools_call", {{"name", "audit.lines"}, {"grep", {{"text", "error"}, {"limit", 0}}}}); });
    check(f.calls == 1, "Invalid grep rejects before executing");
}
void documentation(bool code) {
    Fixture f;
    McpIntegration disabled(f.native, f.resources, f.options(code));
    error("InvalidParameters", [&] { invoke(disabled, "cy_tools_search", {{"view", "documentation"}}); });
    auto opts = f.options(code);
    std::atomic_int reads{0};
    Resource guide;
    guide.uri = "cydoclab://docs/guide"; guide.name = "AI guide"; guide.size = 12;
    guide.read = [&](auto offset, auto length, const auto&) { ++reads; return std::string("private body").substr(offset, length); };
    f.resources->add(guide);
    for (const auto* format : {"markdown", "cydoc", "html", "pdf", "openapi", "custom"}) {
        DocumentationLink link;
        link.id = format; link.title = format; link.format = format;
        link.kind = std::string(format) == "markdown" ? "ai" : "app";
        link.uri = link.kind == "ai" ? guide.uri : "https://example.invalid/" + std::string(format);
        opts.gateway.documentation.push_back(link);
    }
    McpIntegration g(f.native, f.resources, opts);
    check(reads == 0 && g.tools()->describe().dump().find("example.invalid") == std::string::npos, "No links or bodies in bootstrap");
    auto page = invoke(g, "cy_tools_search", {{"view", "documentation"}, {"kind", "ai"}});
    check(page.at("total_documents") == 1 && page.at("documentation")[0].at("readable") == true, "Explicit readable AI resource");
    check(reads == 0, "Index never loads bodies");
    const auto read = invoke(g, "cy_resources_read", {{"uri", guide.uri}});
    check(read.dump().find("private body") != std::string::npos && reads > 0, "Authorized on-demand resource read");
    std::set<std::string> formats;
    Json args{{"view", "documentation"}};
    do {
        page = invoke(g, "cy_tools_search", args);
        check(page.at("total_documents") == 6, "Document total covers all pages");
        for (const auto& entry : page.at("documentation")) {
            formats.insert(entry.at("format"));
            if (entry.at("kind") == "app") check(entry.at("readable") == false, "Index-only links are explicit");
        }
        if (!page.contains("nextCursor")) break;
        args["cursor"] = page["nextCursor"];
    } while (true);
    check(formats.size() == 6, "CyDoc and other formats remain discoverable");
    const auto temporary = std::filesystem::temp_directory_path() / ("cydoclab-doc-" + random_token(16) + ".md");
    struct Remove { std::filesystem::path file; ~Remove() { std::error_code ec; std::filesystem::remove(file, ec); } } cleanup{temporary};
    { std::ofstream out(temporary); out << "original"; }
    auto lazy = mcp_document_resource("cydoclab://docs/lazy", "Lazy", temporary);
    { std::ofstream out(temporary); out << "modified"; }
    check(lazy.read(0, 8, {}) == "modified", "Body was not opened at registration");
    { std::ofstream out(temporary); out << "replaced"; }
    check(lazy.read(0, 8, {}) == "modified", "First read freezes an immutable bounded snapshot");
}
void access(bool code) {
    Fixture f;
    McpIntegration g(f.native, f.resources, f.options(code));
    error("AccessDenied", [&] { call(g, "secret.mutate"); });
    error("InvalidParameters", [&] { call(g, "document.info", {{"document", f.id}, {"path", "forbidden"}}); });
    CallContext other; other.principal = "other";
    check(call(g, "document.list", Json::object(), other).at("documents").empty(), "Document enumeration respects owner");
    error("NotFound", [&] { call(g, "document.info", {{"document", f.id}}, other); });
    CallContext cancelled; cancelled.cancellation.cancel();
    error("Cancelled", [&] { call(g, "pdf.inspect", {{"document", f.id}}, cancelled); });
    f.documents.remove(f.id, "local");
    error("NotFound", [&] { call(g, "document.info", {{"document", f.id}}); });
    check(f.calls == 0, "Denied calls never execute");
    if (code) {
        auto denied = invoke(g, "cy_tools_execute", {{"code", "try { await tools.call('secret.mutate', {}); } catch(e) { return e.code; }"}});
        check(denied.at("result") == "AccessDenied", "VM native exceptions preserve the policy code");
        auto invalid = invoke(g, "cy_tools_execute", {{"code", "try { await tools.call('document.info', {path:'forbidden'}); } catch(e) { return e.code; }"}});
        check(invalid.at("result") == "InvalidParameters", "VM calls enforce the original input schema");
        // A completed call must never be replayed after a later script error.
        try { invoke(g, "cy_tools_execute", {{"code", "await tools.call('audit.lines', {}); throw new Error('stop');"}}); }
        catch (const cymcp::Error&) {}
        check(f.calls == 1, "A script failure never replays a completed native action");
        error("Cancelled", [&] { invoke(g, "cy_tools_execute", {{"code", "return await tools.call('audit.lines', {});"}}, cancelled); });
        check(f.calls == 1, "Cancelled script never enters a native handler");
    }
}
void calls(bool code) {
    Fixture f;
    McpIntegration g(f.native, f.resources, f.options(code));
    const auto report = call(g, "pdf.inspect", {{"document", f.id}});
    check(report.at("sha256") == call(g, "document.info", {{"document", f.id}}).at("sha256"), "Real PDF analysis uses the imported bytes");
    check(!report.at("indicators").empty(), "Real PDF static evidence retained");
    check(call(g, "metadata.parse_time", {{"value", "2026-03-02T09:00:00Z"}}).at("parsed") == true, "Simple real API call");
    if (code) {
        auto result = invoke(g, "cy_tools_execute", {{"code", R"(
            const docs = await tools.call('document.list', {});
            const id = docs.documents[0].id;
            const report = await tools.call('pdf.inspect', {document:id});
            const info = await tools.call('document.info', {document:id});
            return {sha256:info.sha256, indicators:report.indicators.length};
        )"}});
        check(result.at("calls") == 3 && result.at("result").at("indicators").get<int>() > 0, "Three APIs chained in the embedded VM");
        check(!result.at("result").contains("objects"), "Only useful selected fields returned");
        result = invoke(g, "cy_tools_execute", {{"code", "const p = await tools.call('audit.lines', {}, {grep:{text:'error',ignore_case:true,limit:1,context_lines:1}}); return p.matches.length;"}});
        check(result.at("result") == 1 && f.calls == 1, "Native grep also filters before VM transfer");
    } else {
        error("UnknownOperation", [&] { invoke(g, "cy_tools_execute", {{"code", "return 1;"}}); });
    }
}
void parallel(bool code) {
    Fixture f;
    McpIntegration g(f.native, f.resources, f.options(code));
    std::vector<std::future<void>> workers;
    for (int i = 0; i < 8; ++i) workers.push_back(std::async(std::launch::async, [&] {
        for (int n = 0; n < 8; ++n) {
            if (code) {
                auto result = invoke(g, "cy_tools_execute", {{"code", "const d = await tools.call('document.list', {}); return (await tools.call('document.info', {document:d.documents[0].id})).format;"}});
                check(result.at("result") == "pdf", "Concurrent VM result");
            } else check(call(g, "document.info", {{"document", f.id}}).at("format") == "pdf", "Concurrent direct result");
        }
    }));
    for (auto& worker : workers) worker.get();
}
void insight(bool code) {
#if CYMCP_INSIGHT_ENABLED
    struct Visitor : cyi::TraceVisitor {
        std::set<std::string> sites;
        void Site(const cyi::SiteInfo& site) override {
            check(site.name.find("PRIVATE_MARKER") == std::string::npos, "No dynamic trace name");
            sites.insert(site.name);
        }
        void Event(const cyi::TraceEvent& event) override {
            check(event.payload.empty() && event.text.find("PRIVATE_MARKER") == std::string::npos,
                "Trace excludes arguments, scripts, links and results");
        }
    } visitor;
    const auto file = std::filesystem::temp_directory_path() / ("cydoclab-trace-" + random_token(16) + ".cytrace");
    struct Remove { std::filesystem::path file; ~Remove() { std::error_code ec; std::filesystem::remove(file, ec); } } cleanup{file};
    cyi::Session session;
    cyi::Config config;
    config.file = path_utf8(file);
    config.background_thread = false;
    std::string reason;
    check(session.Start(config, reason), reason.c_str());
    {
        CYMCP_INSIGHT_SCOPE("CyDocLab/Test/Host");
        Fixture f;
        auto opts = f.options(code);
        DocumentationLink link;
        link.id = "guide"; link.title = "PRIVATE_MARKER_TITLE"; link.uri = "app://PRIVATE_MARKER_LINK";
        opts.gateway.documentation.push_back(link);
        McpIntegration g(f.native, f.resources, opts);
        invoke(g, "cy_tools_search", {{"view", "categories"}});
        invoke(g, "cy_tools_search", {{"view", "documentation"}, {"query", "PRIVATE_MARKER_QUERY"}});
        call(g, "metadata.parse_time", {{"value", "PRIVATE_MARKER_ARGUMENT"}});
        if (code) invoke(g, "cy_tools_execute", {{"code", "return (await tools.call('metadata.parse_time', {value:'PRIVATE_MARKER_SCRIPT'})).parsed;"}});
    } // all producers and VM workers finish before Stop
    session.Pump();
    session.Stop();
    cyi::TraceSummary summary;
    check(cyi::ReadTrace(config.file, visitor, summary, reason, false), reason.c_str());
    check(summary.complete && !summary.dropped && !summary.scope_errors, "Healthy complete shared trace");
    check(visitor.sites.contains("CyDocLab/Test/Host") && visitor.sites.contains("CyDocLab/MCP/Inspect") &&
        visitor.sites.contains("CyMCP.Core/Registry::invoke"), "Host and SDK share the same session");
    if (code) check(visitor.sites.contains("CyMCP.CodeMode/execute"), "Embedded VM shares the application trace session");
#else
    (void)code;
    int evaluations = 0;
    CYMCP_INSIGHT_SCOPE((++evaluations, "CyDocLab/Test/Disabled"));
    check(evaluations == 0, "Disabled instrumentation does not evaluate macro arguments");
#endif
}
} // namespace
int main(int argc, char** argv) {
    try {
        check(argc == 2, "Specify a test suite");
        for (bool code : {false, true}) {
#ifndef CYDOCLAB_MCP_CODE_MODE
            if (code) {
                Fixture f;
                error("Unsupported", [&] { McpIntegration g(f.native, f.resources, f.options(true)); });
                continue;
            }
#endif
            const std::string suite = argv[1];
            if (suite == "discovery") discovery(code);
            else if (suite == "grep") grep(code);
            else if (suite == "documentation") documentation(code);
            else if (suite == "access") access(code);
            else if (suite == "calls") calls(code);
            else if (suite == "parallel") parallel(code);
            else if (suite == "insight") insight(code);
            else throw std::runtime_error("Unknown test suite");
        }
        std::cout << "OK " << argv[1] << '\n';
        return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
