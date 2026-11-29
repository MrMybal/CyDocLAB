"""CyToolsCore operation for the C++ analysis engine."""
import json
from pathlib import Path
import sys

from cytools_core import CyToolError, Runtime, load_manifest
from cytools_core.communication import register_operations
from cytools_core.transports.cli import run_cli

from installer import data_directory, managed_installation
from native import MODES, Request, library, text

APP = Path(__file__).resolve().parent
DATA = data_directory()


class AnalysisRuntime(Runtime):
    def export_job(self, principal, job_id, destination):
        # A terminal event can arrive before Core releases its worker. Wait for
        # that finalization before the CLI exports a completed analysis.
        job = self.get_job(principal, job_id)
        if job["state"] in ("Completed", "Failed", "Cancelled"):
            self.wait(principal, job_id)
        return super().export_job(principal, job_id, destination)


def create_runtime(data_dir, *, retain=None, **options):
    dll = library()
    manifest = load_manifest(APP / "CyTool.json")
    available = [mode for i, mode in enumerate(MODES) if dll.cdl_features() & (1 << i)]
    manifest["operations"][0]["inputSchema"]["properties"]["mode"]["enum"] = available
    runtime = AnalysisRuntime(manifest, data_dir, **options)
    runtime.configure_inputs(
        DATA / "inputs", max_bytes=128 * 1024**2, fields={"analyze": ["file", "certificate"]}
    )

    def analyze(context, parameters):
        mode = parameters.get("mode", "pdf")
        tessdata = parameters.get("tessdata", "")
        languages = parameters.get("languages", "eng")
        use_model_hub = mode == "ocr" and parameters.get("modelSource") == "cyModelHub"
        if mode == "ocr" and not use_model_hub:
            directory = Path(tessdata)
            if not directory.is_absolute() or not all(
                (directory / (language + ".traineddata")).is_file() for language in languages.split("+")
            ):
                raise CyToolError("MissingDependency", "Select a Tesseract directory containing the requested language data.", recoverable=True)

        source = Path(parameters["file"])
        request = Request(
            str(source).encode("utf-8"), source.name.encode("utf-8"),
            tessdata.encode("utf-8"), languages.encode("utf-8"),
            parameters.get("certificate", "").encode("utf-8"), parameters.get("archivePin", "").encode("utf-8"),
            parameters.get("modelHubId", "").encode("utf-8"),
            MODES.index(mode), parameters.get("page", 1), int(use_model_hub),
        )
        context.progress(10, currentStep="Analyzing document")
        handle = dll.cdl_analyze(request)
        if not handle:
            context.cancellation.check()
            raise CyToolError("AnalysisFailed", text(dll.cdl_error()), recoverable=True)
        try:
            context.progress(90, currentStep="Writing analysis summary")
            summary = json.loads(text(dll.cdl_summary(handle)))
            output = context.path("outputs/report.json")
            output.write_text(json.dumps(summary, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
            context.progress(100, currentStep="Analysis ready")
            if retain is not None:
                retain[context.job_id] = handle
                handle = None
            return {"file": str(output), "mimeType": "application/json",
                    "sha256": summary["sha256"], "report": summary}
        finally:
            if handle:
                dll.cdl_release(handle)

    runtime.register("analyze", analyze)
    register_operations(runtime)
    return runtime


if __name__ == "__main__":
    arguments = sys.argv[1:]
    if managed_installation() and "--data-dir" not in arguments:
        arguments = ["--data-dir", str(DATA / "jobs"), *arguments]
    raise SystemExit(run_cli(create_runtime, arguments))
