"""Runs the native CyUI window against an authenticated local CyToolsCore session."""
import argparse
import ctypes as c
import logging
from logging.handlers import RotatingFileHandler
import os
from pathlib import Path
import sys

from cytools_core import CyToolError
from cytools_core.transports.api import LocalClient

from installer import ROOT, Installer
from native import MODES, Cancel, Poll, Ready, Submit, Update, library, text
from tool import DATA, create_runtime


def run(initial_path, capture, updated_from, installer):
    dll = library()
    retained = {}
    settings = DATA / "settings"
    settings.mkdir(parents=True, exist_ok=True)

    with create_runtime(DATA / "jobs", retain=retained) as runtime:
        actor = runtime.authenticate(runtime.create_client("CyDocLab desktop")["token"])
        client = LocalClient(runtime, actor)
        session = client.call("CreateSession", temporary=False)["sessionId"]
        job = None
        error_buffer = None
        current_message = b""
        output_path = b""

        @Submit
        def submit(pointer):
            nonlocal job, error_buffer
            try:
                if job is not None:
                    raise RuntimeError("The previous analysis is still owned by the runtime.")
                request = pointer.contents
                file = os.path.abspath(text(request.path))
                params = {"file": file, "mode": MODES[request.mode]}
                if request.mode in (2, 3):
                    params["page"] = request.page
                if request.mode == 2:
                    params["languages"] = text(request.languages)
                    if request.use_model_hub:
                        params["modelSource"] = "cyModelHub"
                        if request.model_hub_id:
                            params["modelHubId"] = text(request.model_hub_id)
                    else:
                        params["tessdata"] = text(request.tessdata)
                if request.certificate and request.mode in (4, 5):
                    params["certificate"] = os.path.abspath(text(request.certificate))
                if request.mode == 5:
                    params["archivePin"] = text(request.archive_pin)
                job = client.call("SubmitJob", sessionId=session, operationId="analyze", parameters=params)["jobId"]
                return None
            except Exception as error:
                logging.getLogger(__name__).warning("Could not submit analysis: %s", error)
                error_buffer = c.create_string_buffer(str(error).encode("utf-8"))
                return c.addressof(error_buffer)

        @Poll
        def poll(pointer):
            nonlocal job, current_message, output_path
            try:
                result = client.call("GetJob", jobId=job)
                target = pointer.contents
                target.progress = (result.get("progress") or {}).get("percent", 0)
                state = result["state"]
                if state == "Completed":
                    outputs = result["outputs"]
                    output_path = outputs["file"].encode("utf-8")
                    handle = retained.pop(job, None)
                    if not handle:
                        raise RuntimeError("Native report could not be recovered.")
                    target.report = handle
                    target.state = 1
                    target.output = output_path
                    job = None
                elif state in ("Failed", "Cancelled"):
                    handle = retained.pop(job, None)
                    if handle:
                        dll.cdl_release(handle)
                    current_message = str((result.get("error") or {}).get("message", "")).encode("utf-8")
                    target.message = current_message
                    target.state = 2 if state == "Failed" else 3
                    if current_message:
                        logging.getLogger(__name__).warning("Analysis ended: %s", text(current_message))
                    job = None
            except Exception as error:
                logging.getLogger(__name__).warning("Could not follow the analysis: %s", error)
                current_message = str(error).encode("utf-8")
                pointer.contents.message = current_message
                pointer.contents.state = 2
                # Release the job slot so later analyses can run. A report the runtime still
                # produces stays in `retained` and is freed when the window closes.
                if job is not None:
                    try:
                        client.call("CancelJob", jobId=job)
                    except Exception:
                        pass
                    job = None

        @Cancel
        def cancel():
            if job:
                try:
                    client.call("CancelJob", jobId=job)
                except Exception:
                    logging.getLogger(__name__).exception("Could not cancel the analysis")

        try:
            status = dll.cdl_desktop(
                str(settings).encode("utf-8"), str(ROOT).encode("utf-8"), initial_path.encode("utf-8"),
                capture.encode("utf-8"), updated_from.encode("utf-8"),
                submit, poll, cancel, Ready(installer.ready), Update(installer.status),
            )
            if status != 0:
                raise RuntimeError(text(dll.cdl_error()))
        finally:
            cancel()
            # The engine call is cooperative at the job boundary. Stop the SDK before freeing native results.
            while True:
                try:
                    runtime.close()
                    break
                except CyToolError as error:
                    if error.code != "Busy":
                        raise
            for handle in retained.values():
                dll.cdl_release(handle)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("file", nargs="?", default="")
    parser.add_argument("--capture", default="", help="Save a desktop smoke-test image and exit.")
    parser.add_argument("--cy-updated-from", default="", help=argparse.SUPPRESS)
    args = parser.parse_args()
    logs = DATA / "logs"
    logs.mkdir(parents=True, exist_ok=True)
    log = logs / "standalone.log"
    logging.basicConfig(handlers=[RotatingFileHandler(log, maxBytes=2 * 1024**2, backupCount=3, encoding="utf-8")],
                        level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    try:
        installer = Installer(automatic=not args.capture)
        if not installer.startup():
            return 0
        if args.cy_updated_from:
            logging.info("CyInstaller relaunched the application after updating from %s", args.cy_updated_from)
        run(args.file, args.capture, args.cy_updated_from, installer)
    except Exception as error:
        logging.exception("CyDocLab could not run")
        if os.name == "nt" and sys.stderr is None:
            c.windll.user32.MessageBoxW(None, f"{error}\n\n{log}", "CyDocLab", 0x10)
        else:
            print(f"{error} ({log})", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
