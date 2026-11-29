"""Run with the application's CyToolsCore dependency installed."""
import json
from pathlib import Path
import sys
import tempfile
import threading
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "app"))
from cytools_core import load_manifest
from tool import AnalysisRuntime


class ExportFinalization(unittest.TestCase):
    def test_terminal_analysis_waits_for_worker_release(self):
        manifest = load_manifest(Path(__file__).resolve().parents[1] / "app/CyTool.json")
        operation = manifest["operations"][0]
        operation["inputSchema"] = {"type": "object", "properties": {}, "additionalProperties": False}
        operation["outputSchema"] = {"type": "object"}
        with tempfile.TemporaryDirectory(prefix="cydoclab-export-") as directory:
            root = Path(directory)
            runtime = AnalysisRuntime(manifest, root / "runtime")
            def analyze(context, parameters):
                report = context.path("outputs/report.json")
                report.write_text('{"complete": true}', encoding="utf-8")
                return {"file": str(report)}
            runtime.register("analyze", analyze)
            runtime.start()
            try:
                actor = runtime.authenticate(runtime.create_client("export regression")["token"])
                session = runtime.create_session(actor)["sessionId"]
                job = runtime.submit(actor, session, "analyze", {})["jobId"]
                self.assertEqual(runtime.wait(actor, job)["state"], "Completed")
                # Reproduce the interval between terminal publication and worker release.
                with runtime._cv:
                    runtime._running.add(job)
                entered, finished = threading.Event(), threading.Event()
                original_wait = runtime.wait
                def observe_wait(*args, **kwargs):
                    entered.set()
                    return original_wait(*args, **kwargs)
                runtime.wait = observe_wait
                result, errors = [], []
                def export():
                    try:
                        result.append(runtime.export_job(actor, job, root / "exports"))
                    except BaseException as error:
                        errors.append(error)
                    finally:
                        finished.set()
                worker = threading.Thread(target=export)
                worker.start()
                try:
                    self.assertTrue(entered.wait(5), "Export did not await worker finalization")
                    self.assertFalse(finished.wait(.05), "Export finished while the worker was active")
                finally:
                    with runtime._cv:
                        runtime._running.discard(job)
                        runtime._cv.notify_all()
                    worker.join(10)
                self.assertFalse(worker.is_alive())
                self.assertFalse(errors, errors)
                exported = Path(result[0]["directory"]) / "outputs/report.json"
                self.assertEqual(json.loads(exported.read_text(encoding="utf-8")), {"complete": True})
            finally:
                runtime.close()


if __name__ == "__main__":
    unittest.main()