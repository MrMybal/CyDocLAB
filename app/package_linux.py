"""Build a Linux x64 CyInstaller setup from a standalone build and a relocatable Python."""
import argparse
import json
from pathlib import Path
import platform
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

from package_common import clean_python_metadata


ROOT = Path(__file__).resolve().parents[1]


def stage_runtime(args, payload):
    runtime = payload / "runtime/python"
    shutil.copytree(args.python_root, runtime, ignore=shutil.ignore_patterns("__pycache__", "test", "tests", "idlelib", "turtledemo", "terminfo"))
    python = runtime / "bin/python"
    paths = subprocess.check_output(
        [python, "-B", "-c", "import sys, sysconfig; print(sysconfig.get_path('purelib')); "
         "print(f'{sys.version_info.major}.{sys.version_info.minor}')"], encoding="utf-8",
    ).splitlines()
    site, version = Path(paths[0]), paths[1]
    if not site.resolve().is_relative_to(runtime.resolve()):
        raise ValueError("Use a relocatable Python distribution with its own site-packages")
    links = [argument for path in args.wheelhouse for argument in ("--find-links", str(path.resolve()))]
    subprocess.run(
        [sys.executable, "-m", "pip", "install", "--disable-pip-version-check", "--no-index", *links,
         "--only-binary=:all:", "--no-compile", "--python-version", version, "--target", str(site),
         str(args.core_wheel.resolve())], check=True,
    )
    # Standalone Python archives include DWARF data; it is unnecessary in the
    # distributed application and can contain supplier build paths.
    for binary in runtime.rglob("*"):
        if binary.is_file():
            with binary.open("rb") as stream:
                elf = stream.read(4) == b"\x7fELF"
            if elf:
                subprocess.run(["strip", "--strip-debug", binary], check=True)
    clean_python_metadata(site, rehash=True)
    return python


def package(args, work):
    payload = work / "payload"
    payload.mkdir()
    for name in ("CyDocLab.sh", "LICENSE", "LISEZ-MOI.md"):
        shutil.copy2(args.bundle / name, payload / name)
    (payload / "CyDocLab.sh").chmod(0o755)
    for name in ("app", "Documentation", "LICENCES"):
        source = args.bundle / name
        if source.is_dir():
            shutil.copytree(source, payload / name, ignore=shutil.ignore_patterns("__pycache__", "test", "tests", "idlelib", "turtledemo", "terminfo"))
    notices = payload / "LICENCES/CyInstaller"
    shutil.copytree(args.engine_source / "licenses", notices)
    shutil.copy2(args.engine_source / "LICENSE", notices / "LICENSE.txt")

    if args.libraries:
        lib_dir = payload / "app/lib"
        lib_dir.mkdir(exist_ok=True)
        for library in args.libraries.iterdir():
            if library.is_file() and ".so" in library.name:
                target = lib_dir / library.name
                shutil.copy2(library, target)
                subprocess.run(["patchelf", "--set-rpath", "$ORIGIN", target], check=True)
    for name in ("libcydoclab_desktop.so", "cydoclab_mcp_server", "libCyInsightLib.so"):
        binary = payload / "app" / name
        if binary.is_file():
            subprocess.run(["patchelf", "--set-rpath", "$ORIGIN:$ORIGIN/lib", binary], check=True)

    descriptor = payload / "app/CyTool.json"
    tool = json.loads(descriptor.read_text(encoding="utf-8"))
    tool["executable"] = "runtime/python/bin/python -B app/tool.py"
    tool["standaloneExecutable"] = "CyDocLab.sh"
    descriptor.write_text(json.dumps(tool, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    python = stage_runtime(args, payload)
    subprocess.run(
        [python, "-B", payload / "app/tool.py", "--data-dir", work / "verify", "describe"],
        cwd=payload, stdout=subprocess.DEVNULL, check=True,
    )

    manifest = args.manifest.resolve()
    subprocess.run([args.engine, "manifest", "validate", manifest], check=True)
    release_out = work / "release"
    command = [
        args.engine, "release", "--manifest", manifest, "--changelog", args.changelog,
        "--app-dir", payload, "--version", args.version, "--platform", "linux-x64",
        "--out", release_out, "--no-websetup",
    ]
    if args.previous:
        command.extend(("--previous", args.previous))
    subprocess.run(command, check=True)
    args.output.mkdir(parents=True, exist_ok=True)
    for asset in release_out.iterdir():
        if not asset.is_file():
            raise ValueError("Unexpected directory in the generated release")
        shutil.copyfile(asset, args.output / asset.name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("bundle", "engine", "engine-source", "python-root", "core-wheel", "output"):
        parser.add_argument("--" + option, required=True, type=lambda value: Path(value).resolve())
    parser.add_argument("--wheelhouse", type=Path, action="append", default=[])
    parser.add_argument("--libraries", type=Path, help="Redistributable Linux ELF dependencies to place in app/lib")
    parser.add_argument("--manifest", type=Path, default=ROOT / ".cyinstaller/cyinstaller.json")
    parser.add_argument("--changelog", type=Path, default=ROOT / "CHANGELOG.md")
    parser.add_argument("--previous", type=Path)
    parser.add_argument("--version", required=True)
    args = parser.parse_args()
    if sys.platform != "linux" or platform.machine() != "x86_64":
        parser.error("Run on Linux x64")
    if not args.engine.with_name("cyinstall-ui").is_file():
        parser.error("Use cyinstall and cyinstall-ui from the same build")
    if args.output.exists() and any(args.output.iterdir()):
        parser.error("Use an empty output directory")
    # Keep dpkg-deb staging on a native Linux filesystem; Windows mounts do not
    # reliably preserve DEBIAN control-directory permissions.
    with TemporaryDirectory(prefix="cydoclab-linux-") as directory:
        package(args, Path(directory))


if __name__ == "__main__":
    main()
