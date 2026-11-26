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
LOG = logging.getLogger(__name__)


def managed_installation():
    return os.name == "nt" and ENGINE.is_dir()


def data_directory():
    if managed_installation():
        local = Path(os.environ.get("LOCALAPPDATA") or Path.home() / "AppData" / "Local")
        return local / "CyberAlien" / "CyDocLab" / "data"
    return ROOT / "data"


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
            [str(ENGINE / "cyinstall.exe"), "--json", "--no-elevate", command, *arguments],
            cwd=ROOT, capture_output=True, encoding="utf-8", errors="replace",
            creationflags=subprocess.CREATE_NO_WINDOW, timeout=30,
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
            [str(ENGINE / "cyinstall-ui.exe"), *command, "--wait-pid", str(os.getpid()), "--relaunch"],
            cwd=ROOT, creationflags=subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP,
        )

    def startup(self):
        """Return false after handing this startup over to the rollback window."""
        if self.state == State.PORTABLE:
            return True
        required = ("cyinstall.exe", "cyinstall-ui.exe", "cyinstaller.json", "app-install.json")
        if any(not (ENGINE / name).is_file() for name in required):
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
