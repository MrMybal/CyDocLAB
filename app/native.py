"""Binding used by the CyToolsCore handler and the standalone C++ window."""
import ctypes as c
from functools import lru_cache
import os
from pathlib import Path
import sys

MODES = ("pdf", "office", "ocr", "visual", "signatures", "archive", "metadata")


class Request(c.Structure):
    _fields_ = [(key, c.c_char_p) for key in (
        "path", "name", "tessdata", "languages", "certificate", "archive_pin", "model_hub_id"
    )] + [("mode", c.c_int), ("page", c.c_int), ("use_model_hub", c.c_int)]


class JobUpdate(c.Structure):
    _fields_ = [
        ("report", c.c_void_p), ("message", c.c_char_p), ("output", c.c_char_p),
        ("progress", c.c_float), ("state", c.c_int),
    ]


Submit = c.CFUNCTYPE(c.c_void_p, c.POINTER(Request))
Poll = c.CFUNCTYPE(None, c.POINTER(JobUpdate))
Cancel = c.CFUNCTYPE(None)
Ready = c.CFUNCTYPE(None)
Update = c.CFUNCTYPE(c.c_int, c.c_int, c.c_char_p)


def text(value):
    return value.decode("utf-8", "replace") if value else ""


@lru_cache(maxsize=1)
def library():
    directory = Path(__file__).resolve().parent
    if os.name == "nt":
        filename = "cydoclab_desktop.dll"
        # Keep the search directory alive for dependencies loaded later.
        library.dll_directory = os.add_dll_directory(directory)
    else:
        extension = ".dylib" if sys.platform == "darwin" else ".so"
        filename = "libcydoclab_desktop" + extension
    dll = c.CDLL(str(directory / filename))
    dll.cdl_features.argtypes, dll.cdl_features.restype = [], c.c_int
    dll.cdl_error.argtypes, dll.cdl_error.restype = [], c.c_char_p
    dll.cdl_analyze.argtypes, dll.cdl_analyze.restype = [c.POINTER(Request)], c.c_void_p
    dll.cdl_summary.argtypes, dll.cdl_summary.restype = [c.c_void_p], c.c_char_p
    dll.cdl_release.argtypes, dll.cdl_release.restype = [c.c_void_p], None
    dll.cdl_desktop.argtypes = [
        c.c_char_p, c.c_char_p, c.c_char_p, c.c_char_p, c.c_char_p,
        Submit, Poll, Cancel, Ready, Update,
    ]
    dll.cdl_desktop.restype = c.c_int
    return dll
