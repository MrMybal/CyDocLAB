"""Exercise the actual native MCP transport; no provider credentials required."""
import argparse
import json
from pathlib import Path
import queue
import subprocess
import tempfile
import threading


def verify(server, code_mode, documentation_root=None, defaults=False):
    with tempfile.TemporaryDirectory(prefix="cydoclab-mcp-é-") as temporary:
        root = Path(temporary)
        pdf = root / "input.pdf"
        content = b"%PDF-1.4\n"
        xref = b"xref\n0 3\n0000000000 65535 f \n"
        objects = (b"<< /Type /Catalog /Pages 2 0 R >>", b"<< /Type /Pages /Count 0 /Kids [] >>")
        for number, body in enumerate(objects, 1):
            xref += f"{len(content):010d} 00000 n \n".encode("ascii")
            content += f"{number} 0 obj\n".encode("ascii") + body + b"\nendobj\n"
        start = len(content)
        content += xref + b"trailer\n<< /Root 1 0 R /Size 3 >>\nstartxref\n" + str(start).encode("ascii") + b"\n%%EOF\n"
        pdf.write_bytes(content)
        guide = root / "guide.md"
        guide.write_text("AI guide body\n", encoding="utf-8")
        config = root / "config.json"
        config.write_text(json.dumps({"documentation": [
            {"id": "guide", "title": "AI guide", "uri": "cydoclab://docs/guide",
             "kind": "ai", "format": "markdown", "resource_file": "guide.md"},
            {"id": "manual", "title": "CyDoc manual", "uri": "file:///manual/Documentation.html#/en/overview",
             "format": "cydoc"}]}), encoding="utf-8")
        command = [str(server), "--input", str(pdf)]
        if not defaults:
            command += (["--documentation-root", str(documentation_root)] if documentation_root
                        else ["--config", str(config)])
            command.append("--code-mode" if code_mode else "--no-code-mode")
        with subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                              stderr=subprocess.PIPE, text=True, encoding="utf-8", errors="replace") as process:
            responses = queue.Queue()
            diagnostics = []

            def receive():
                try:
                    for line in process.stdout:
                        responses.put(json.loads(line))
                finally:
                    responses.put(None)

            reader = threading.Thread(target=receive, daemon=True)
            errors = threading.Thread(target=lambda: diagnostics.extend(process.stderr), daemon=True)
            reader.start()
            errors.start()
            request_id = 0

            def request(method, params):
                nonlocal request_id
                request_id += 1
                process.stdin.write(json.dumps({"jsonrpc": "2.0", "id": request_id,
                                                 "method": method, "params": params}) + "\n")
                process.stdin.flush()
                while True:
                    response = responses.get(timeout=20)
                    assert response is not None, diagnostics
                    if response.get("id") == request_id:
                        assert "error" not in response, response
                        return response["result"]

            def call(name, arguments):
                result = request("tools/call", {"name": name, "arguments": arguments})
                assert not result.get("isError"), result
                return result["structuredContent"]

            try:
                request("initialize", {"protocolVersion": "2025-11-25", "capabilities": {},
                                       "clientInfo": {"name": "CyDocLab-tests", "version": "1"}})
                tools = request("tools/list", {})["tools"]
                assert len(tools) == (6 if code_mode else 5), tools
                categories = call("cy_tools_search", {"view": "categories"})
                assert categories["total_functions"] == 6, categories
                assert call("cy_tools_search", {"category": "pdf"})["tools"], "PDF category missing"
                docs = call("cy_tools_search", {"view": "documentation"})["documentation"]
                assert docs[0]["readable"] and not docs[1]["readable"], docs
                guide_text = json.dumps(call("cy_resources_read", {"uri": docs[0]["uri"]}))
                assert ("CyDocLab" if documentation_root or defaults else "AI guide body") in guide_text
                if documentation_root or defaults:
                    assert docs[2]["readable"], docs
                    manual = call("cy_resources_read", {"uri": docs[2]["uri"]})
                    manifest = json.loads(manual["contents"][0]["text"])
                    assert manifest["type"] == "cymcp.resource.v1", manifest
                    chunks = []
                    uri = manifest["firstUri"]
                    while uri:
                        chunk = call("cy_resources_read", {"uri": uri})
                        chunks.append(chunk["contents"][0]["text"])
                        uri = chunk.get("_meta", {}).get("com.cymcp/chunk", {}).get("nextUri")
                    content = json.loads("".join(chunks))
                    assert len(content["pages"]) == 14 and {p["locale"] for p in content["pages"]} == {"en", "fr"}
                imported = call("cy_tools_call", {"name": "document.list"})["documents"]
                document = imported[0]["id"]
                described = call("cy_tools_describe", {"name": "pdf.inspect"})
                assert "document" in described["inputSchema"]["required"]
                args = {"name": "pdf.inspect", "arguments": {"document": document},
                        "grep": {"text": "false", "limit": 1, "context_lines": 1}}
                page = call("cy_tools_call", args)
                assert page["matches"], page
                count = len(page["matches"])
                uri = page["resource"]["uri"]
                while "nextCursor" in page:
                    page = call("cy_resources_grep", {**args["grep"], "uri": uri, "cursor": page["nextCursor"]})
                    count += len(page["matches"])
                assert count >= 2, count
                if code_mode:
                    result = call("cy_tools_execute", {"code": """
                        const docs = await tools.call('document.list', {});
                        const info = await tools.call('document.info', {document:docs.documents[0].id});
                        const pdf = await tools.call('pdf.inspect', {document:info.id});
                        return {sha256:pdf.sha256, format:info.format,
                          node:typeof process, require:typeof require, fetch:typeof fetch};
                    """})
                    assert result["calls"] == 3 and result["result"]["format"] == "pdf", result
                    assert all(result["result"][key] == "undefined" for key in ("node", "require", "fetch")), result
            finally:
                process.stdin.close()
                try:
                    process.wait(timeout=20)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
                reader.join(5)
                errors.join(5)
            assert process.returncode == 0, diagnostics
        print("Native stdio MCP OK; Code Mode:", code_mode)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--server", required=True, type=Path)
    parser.add_argument("--code-mode", action="store_true")
    parser.add_argument("--documentation-root", type=Path)
    parser.add_argument("--defaults", action="store_true")
    args = parser.parse_args()
    verify(args.server.resolve(), args.code_mode, args.documentation_root, args.defaults)
