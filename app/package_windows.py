"""Stage the relocatable Windows app and produce a CyInstaller GitHub-mode release."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile

from package_common import clean_python_metadata


REPO = Path(__file__).resolve().parents[1]
MANIFEST = REPO / ".cyinstaller" / "cyinstaller.json"


def package(args, payload):
    for name in ("CyDocLab.exe", "LICENSE", "LISEZ-MOI.md"):
        shutil.copy2(args.bundle / name, payload / name)
    for name in ("app", "Documentation", "LICENCES"):
        source = args.bundle / name
        if source.is_dir():
            shutil.copytree(source, payload / name, ignore=shutil.ignore_patterns("__pycache__", "*.pdb"))
    # Portable copies cannot rely on a machine-wide VC runtime installation.
    for name in ("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll"):
        for destination in (payload, payload / "app"):
            shutil.copy2(args.crt_dir / name, destination / name)
    tool_manifest = payload / "app" / "CyTool.json"
    descriptor = json.loads(tool_manifest.read_text(encoding="utf-8"))
    descriptor["executable"] = "runtime/python/python.exe -B app/tool.py"
    tool_manifest.write_text(json.dumps(descriptor, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    notices = payload / "LICENCES" / "CyInstaller"
    shutil.copytree(args.engine_source / "licenses", notices)
    shutil.copy2(args.engine_source / "LICENSE", notices / "LICENSE.txt")
    (notices / "SOURCES.txt").write_text("https://github.com/MrMybal/CyInstaller\n", encoding="utf-8")

    embedded = payload / "runtime" / "python"
    with ZipFile(args.python_embed) as archive:
        archive.extractall(embedded)
    paths = list(embedded.glob("python*._pth"))
    if len(paths) != 1 or not (embedded / "pythonw.exe").is_file():
        raise ValueError("Use the official Windows x64 embeddable Python archive")
    pth = paths[0]
    version = pth.stem.removeprefix("python")
    python_version = f"{version[0]}.{version[1:]}"
    runtime = embedded / "python.exe"
    subprocess.run(
        [str(runtime), "-B", "-c", "import struct, sys; assert struct.calcsize('P') == 8 and sys.version_info >= (3, 11)"],
        check=True,
    )
    pth.write_text(f"python{version}.zip\n.\nsite-packages\n../../app\n", encoding="ascii")
    links = [arg for location in args.wheelhouse for arg in ("--find-links", str(location.resolve()))]
    subprocess.run(
        [sys.executable, "-m", "pip", "--disable-pip-version-check", "install", "--no-index", *links,
         "--only-binary=:all:", "--platform", "win_amd64", "--implementation", "cp",
         "--python-version", python_version, "--no-compile", "--target", str(embedded / "site-packages"),
         str(args.core_wheel.resolve())],
        check=True,
    )
    clean_python_metadata(embedded / "site-packages")
    with TemporaryDirectory(prefix="cydoclab-package-check-") as data:
        subprocess.run(
            [str(runtime), "-B", str(payload / "app" / "tool.py"), "--data-dir", data, "describe"],
            cwd=payload, check=True, stdout=subprocess.DEVNULL,
        )

    command = [
        str(args.engine.resolve()), "release", "--manifest", str(MANIFEST), "--changelog", str(args.changelog.resolve()),
        "--app-dir", str(payload), "--version", args.version, "--platform", "win-x64", "--out", str(args.output.resolve()),
    ]
    if args.previous:
        command.extend(("--previous", str(args.previous.resolve())))
    if not args.websetup:
        command.append("--no-websetup")
    subprocess.run(command, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bundle", type=Path, required=True, help="CMake standalone output")
    parser.add_argument("--engine", type=Path, required=True, help="cyinstall.exe beside cyinstall-ui.exe")
    parser.add_argument("--engine-source", type=Path, required=True, help="Matching CyInstaller source for the notices")
    parser.add_argument("--crt-dir", type=Path, required=True, help="Redistributable Microsoft.VC143.CRT x64 folder")
    parser.add_argument("--python-embed", type=Path, required=True, help="Official embeddable Python x64 ZIP")
    parser.add_argument("--core-wheel", type=Path, required=True, help="CyToolsCore platform wheel")
    parser.add_argument("--wheelhouse", type=Path, action="append", default=[], help="Local dependency wheels; repeatable")
    parser.add_argument("--version", required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--changelog", type=Path, default=REPO / "CHANGELOG.md")
    parser.add_argument("--previous", type=Path, help="Previous compatible GitHub-mode update.json")
    parser.add_argument("--websetup", action="store_true", help="Also build a setup for a public release feed")
    args = parser.parse_args()
    if sys.platform != "win32":
        parser.error("Run this release command on Windows")
    if not (args.bundle / "app" / "installer.py").is_file():
        parser.error("--bundle must point to the newly built standalone output")
    if any(not (args.crt_dir / name).is_file() for name in ("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll")):
        parser.error("--crt-dir must contain the redistributable x64 VC runtime")
    if not args.engine.with_name("cyinstall-ui.exe").is_file():
        parser.error("Use cyinstall.exe and cyinstall-ui.exe from the same build")
    subprocess.run([str(args.engine.resolve()), "manifest", "validate", str(MANIFEST)], check=True)
    with TemporaryDirectory(prefix="cydoclab-payload-") as directory:
        package(args, Path(directory))


if __name__ == "__main__":
    main()
