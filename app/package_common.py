"""Shared cleanup for private, relocatable Python payloads."""
import base64
import csv
import hashlib
from pathlib import Path
import shutil


def clean_python_metadata(site, *, rehash=False):
    site = Path(site).resolve()
    # Tools run through the bundled interpreter; pip's generated launchers point
    # to the build host and are not part of the application entry points.
    for name in ("bin", "Scripts"):
        directory = site / name
        if directory.is_dir():
            if not directory.resolve().is_relative_to(site):
                raise ValueError("Python launcher directory escapes site-packages")
            shutil.rmtree(directory)
    for direct_url in site.glob("*.dist-info/direct_url.json"):
        direct_url.unlink()
    for record in site.glob("*.dist-info/RECORD"):
        with record.open(newline="", encoding="utf-8") as stream:
            rows = list(csv.reader(stream))
        rows = [row for row in rows if row and (site / row[0]).exists()]
        if rehash:
            for row in rows:
                path = site / row[0]
                if path.resolve() == record.resolve():
                    row[1:] = ["", ""]
                else:
                    digest = hashlib.file_digest(path.open("rb"), "sha256").digest()
                    row[1:] = ["sha256=" + base64.urlsafe_b64encode(digest).decode().rstrip("="),
                               str(path.stat().st_size)]
        with record.open("w", newline="", encoding="utf-8") as stream:
            csv.writer(stream, lineterminator="\n").writerows(rows)
