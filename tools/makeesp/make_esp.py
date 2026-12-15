"""Writes data/DynamicBookFramework.esp: a light (ESL-flagged) plugin with one global.

    DBF_BookState  0x800  float  0 no book, 1 reading, 2 writing  (engine/BookAnimations.cpp)

The Creation Kit is not needed; the file opens in it (and in xEdit) like any other plugin.
Usage: python tools/makeesp/make_esp.py [output path]
"""

import struct
import sys
from pathlib import Path

FORM_VERSION = 44  # Skyrim Special Edition
ESL_FLAG = 0x200


def subrecord(tag: bytes, data: bytes) -> bytes:
    return tag + struct.pack("<H", len(data)) + data


def record(tag: bytes, flags: int, form_id: int, body: bytes) -> bytes:
    return tag + struct.pack("<IIIHHHH", len(body), flags, form_id, 0, 0, FORM_VERSION, 0) + body


def group(label: bytes, body: bytes) -> bytes:
    return b"GRUP" + struct.pack("<I4sIHHHH", 24 + len(body), label, 0, 0, 0, FORM_VERSION, 0) + body


def zstring(text: str) -> bytes:
    return text.encode("cp1252") + b"\0"


def build() -> bytes:
    glob = record(b"GLOB", 0, 0x800,
                  subrecord(b"EDID", zstring("DBF_BookState"))
                  + subrecord(b"FNAM", b"f")
                  + subrecord(b"FLTV", struct.pack("<f", 0.0)))
    globals_group = group(b"GLOB", glob)
    # HEDR record count: records and groups after the header (the GLOB group and its record)
    header = record(b"TES4", ESL_FLAG, 0,
                    subrecord(b"HEDR", struct.pack("<fII", 1.71, 2, 0x801))
                    + subrecord(b"CNAM", zstring("Dynamic Book Framework"))
                    + subrecord(b"SNAM", zstring("Reading/writing state for the Open Animation Replacer configs.")))
    return header + globals_group


if __name__ == "__main__":
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "data" / "DynamicBookFramework.esp"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(build())
    print(f"wrote {out} ({out.stat().st_size} bytes)")
