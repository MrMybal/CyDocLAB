"""CyInstaller process adapter for the desktop application."""
from enum import IntEnum
import json
import logging
import os
from pathlib import Path
import subprocess
from threading import Thread


ROOT = Path(__file__).resolve().parents[1]
ENGINE = ROOT / "_cyinstall"
WINDOWS = os.name == "nt"
SUFFIX = ".exe" if WINDOWS else ""
CLI = ENGINE / ("cyinstall" + SUFFIX)
UI = ENGINE / ("cyinstall-ui" + SUFFIX)
RECEIPT = ENGINE / "app-install.json"
LOG = logging.getLogger(__name__)


def managed_installation():
    return ENGINE.is_dir()


def data_directory():
    if not managed_installation():
        return ROOT / "data"
    receipt = {}
    try:
        receipt = json.loads(RECEIPT.read_text(encoding="utf-8"))
        data = Path(receipt["paths"]["data"])
        if receipt.get("portable") or (ENGINE / "portable.json").exists():
            marker = json.loads((ENGINE / "portable.json").read_text(encoding="utf-8"))
            root = ROOT.resolve()
            local = (root / data).resolve()
            if (not receipt.get("portable") or marker.get("portable_format") != 1 or marker.get("app_id") != "mrmybal.cydoclab"
                    or receipt.get("app_id") != marker["app_id"] or receipt.get("install_dir") != "."
                    or data.is_absolute() or local == root or not local.is_relative_to(root)):
                raise RuntimeError("The portable installation has invalid local data paths.")
            return local
        if data.is_absolute():
            return data
    except (OSError, ValueError, KeyError, TypeError) as error:
        if receipt.get("portable") or (ENGINE / "portable.json").exists():
            raise RuntimeError("The portable installation has invalid local data paths.") from error
    base = (Path(os.environ.get("LOCALAPPDATA") or Path.home() / "AppData" / "Local") if WINDOWS
            else Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local" / "share"))
    return base / "CyberAlien" / "CyDocLab" / "data"


class State(IntEnum):
    PORTABLE = 0
    IDLE = 1
    CHECKING = 2
    AVAILABLE = 3
    FAILED = 4
    REPAIR = 5
    WINDOW_OPEN = 6


class Installer:
    def __init__(self, *, automatic=True):
        self.state = State.IDLE if managed_installation() else State.PORTABLE
        self.automatic = automatic
        self.pending = False
        self.window = None

    def _call(self, command, *arguments):
        process = subprocess.run(
            [str(CLI), "--json", "--no-elevate", command, *arguments],
            cwd=ROOT, capture_output=True, encoding="utf-8", errors="replace",
            creationflags=subprocess.CREATE_NO_WINDOW if WINDOWS else 0, timeout=30,
        )
        for line in reversed(process.stdout.splitlines()):
            try:
                event = json.loads(line)
            except ValueError:
                continue
            if isinstance(event, dict) and event.get("type") == "result":
                return process.returncode, event
        raise RuntimeError(process.stderr.strip() or f"{command} exited with code {process.returncode}")

    def _open(self, *command):
        self.window = subprocess.Popen(
            [str(UI), *command, "--wait-pid", str(os.getpid()), "--relaunch"],
            cwd=ROOT, start_new_session=not WINDOWS,
            creationflags=(subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP) if WINDOWS else 0,
        )

    def startup(self):
        """Return false after handing this startup over to the rollback window."""
        if self.state == State.PORTABLE:
            return True
        required = (CLI, UI, ENGINE / "cyinstaller.json", RECEIPT)
        if any(not file.is_file() for file in required):
            self.state = State.REPAIR
            LOG.error("CyInstaller installation files are missing")
            return True
        try:
            code, result = self._call("startup")
            if code == 103:
                self._open("startup")
                return False
            if code:
                raise RuntimeError(result.get("message", f"CyInstaller startup exited with code {code}"))
            self.pending = result.get("status") == "pending"
        except (OSError, RuntimeError, subprocess.SubprocessError):
            self.state = State.REPAIR
            LOG.exception("CyInstaller startup failed")
        return True

    def ready(self):
        if self.state != State.IDLE or not (self.pending or self.automatic):
            return
        self.state = State.CHECKING
        Thread(target=self._after_startup, name="CyInstaller check", daemon=True).start()

    def _after_startup(self):
        try:
            if self.pending:
                code, result = self._call("confirm")
                if code:
                    raise RuntimeError(result.get("message", f"CyInstaller confirm exited with code {code}"))
                LOG.info("CyInstaller confirmed startup")
            if self.automatic:
                code, result = self._call("check", "--auto")
                if code in (100, 102):
                    self.state = State.AVAILABLE
                    return
                if code:
                    raise RuntimeError(result.get("message", f"CyInstaller check exited with code {code}"))
            self.state = State.IDLE
        except (OSError, RuntimeError, subprocess.SubprocessError):
            LOG.exception("CyInstaller startup confirmation or update check failed")
            self.state = State.FAILED

    def status(self, requested, locale):
        if self.window is not None:
            if self.window.poll() is None:
                return State.WINDOW_OPEN
            self.window = None
        if requested and self.state in (State.IDLE, State.AVAILABLE, State.FAILED):
            try:
                self._open("--lang", locale.decode("ascii"), "update", "ui")
                self.state = State.IDLE
                return State.WINDOW_OPEN
            except OSError:
                LOG.exception("Could not open the CyInstaller update window")
                self.state = State.FAILED
        return self.state
