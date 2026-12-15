"""Writes data/DynamicBookFramework.esp: a light (ESL-flagged) plugin, master Skyrim.esm.

    DBF_BookState         0x800  GLOB  0 no book, 1 reading, 2 writing  (engine/BookAnimations.cpp)
    DBF_BlankJournal      0x801  BOOK  crafted blank journal (engine/BlankBooks.cpp swaps it for a book of its own)
    DBF_BlankNote         0x802  BOOK  crafted blank note
    DBF_RecipeBlankJournal 0x803 COBJ  tanning rack: 1 Leather + 4 Roll of Paper
    DBF_RecipeBlankNote   0x804  COBJ  tanning rack: 1 Roll of Paper

The blanks look like vanilla Skyrim.esm books (their bounds, model, texture list, sound, keyword
and inventory art copied below): a journal like dunTolvaldsCaveNote04 (JournalLowPoly01), a note
like dunLabyrinthianMazeClue (Note01). Their FormIDs are fixed: engine/BlankBooks.h.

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


SELF = 0x01000000  # one master: Skyrim.esm is 00, this plugin 01

# Skyrim.esm forms
LEATHER = 0x000DB5D2        # Leather01
PAPER_ROLL = 0x00033761     # PaperRoll "Roll of Paper"
TANNING_RACK = 0x0007866A   # CraftingTanningRack (keyword)
PLAYER = 0x00000014

# Copied from Skyrim.esm: OBND, MODL, MODT, YNAM (pickup sound), KWDA (VendorItemBook), INAM (inventory art)
LOOKS = {
    "journal": dict(
        obnd="fafff7ff0000060008000100",
        modl="Clutter\\Books\\JournalLowPoly01.nif",
        modt="02000000080000000000000083e805a264647300b5139f09030e562964647300b5139f09a83708c164647300262c333b9ac3d74964647300b5139f09cd6472c964647300b5139f09f4c8a2a364647300b5139f093338cb5c64647300b5139f09a18c404b64647300b5139f09",
        ynam=0x000C7A54, kwda=0x000937A2, inam=0x000B7E3D),
    "note": dict(
        obnd="f8fffbff0000080005000000",
        modl="Clutter\\Books\\Note01.nif",
        modt="0200000002000000000000007f86450d64647300b5139f09ad43553b64647300b5139f09",
        ynam=0x000C7A54, kwda=0x000937A2, inam=0x00097788),
}


def book(form_id: int, editor_id: str, name: str, look: dict, value: int, weight: float) -> bytes:
    body = (subrecord(b"EDID", zstring(editor_id))
            + subrecord(b"OBND", bytes.fromhex(look["obnd"]))
            + subrecord(b"FULL", zstring(name))
            + subrecord(b"MODL", zstring(look["modl"])))
    if look["modt"]:
        body += subrecord(b"MODT", bytes.fromhex(look["modt"]))
    body += (subrecord(b"DESC", zstring(""))
             + subrecord(b"YNAM", struct.pack("<I", look["ynam"]))
             + subrecord(b"KSIZ", struct.pack("<I", 1))
             + subrecord(b"KWDA", struct.pack("<I", look["kwda"]))
             # flags, type (0 book), unused, teaches (none), value, weight
             + subrecord(b"DATA", struct.pack("<BBHiIf", 0, 0, 0, -1, value, weight))
             + subrecord(b"INAM", struct.pack("<I", look["inam"]))
             + subrecord(b"CNAM", zstring("")))
    return record(b"BOOK", 0, SELF | form_id, body)


def has_item(form_id: int) -> bytes:
    # GetItemCount(form) >= 1 on the player: the tanning rack lists the recipe once the player has some
    return subrecord(b"CTDA", struct.pack("<B3xfHHIIIIi", 0x60, 1.0, 47, 0, form_id, 0, 2, PLAYER, -1))


def recipe(form_id: int, editor_id: str, made: int, items: list) -> bytes:
    body = subrecord(b"EDID", zstring(editor_id)) + subrecord(b"COCT", struct.pack("<I", len(items)))
    for item, count in items:
        body += subrecord(b"CNTO", struct.pack("<Ii", item, count))
    body += (has_item(PAPER_ROLL)
             + subrecord(b"CNAM", struct.pack("<I", SELF | made))
             + subrecord(b"BNAM", struct.pack("<I", TANNING_RACK))
             + subrecord(b"NAM1", struct.pack("<H", 1)))
    return record(b"COBJ", 0, SELF | form_id, body)


def build() -> bytes:
    glob = record(b"GLOB", 0, SELF | 0x800,
                  subrecord(b"EDID", zstring("DBF_BookState"))
                  + subrecord(b"FNAM", b"f")
                  + subrecord(b"FLTV", struct.pack("<f", 0.0)))
    books = [book(0x801, "DBF_BlankJournal", "Blank Journal", LOOKS["journal"], 10, 1.0),
             book(0x802, "DBF_BlankNote", "Blank Note", LOOKS["note"], 1, 0.0)]
    recipes = [recipe(0x803, "DBF_RecipeBlankJournal", 0x801, [(LEATHER, 1), (PAPER_ROLL, 4)]),
               recipe(0x804, "DBF_RecipeBlankNote", 0x802, [(PAPER_ROLL, 1)])]
    groups = [group(b"GLOB", glob), group(b"BOOK", b"".join(books)), group(b"COBJ", b"".join(recipes))]
    # HEDR record count: every record and group after the header
    count = len(groups) + 1 + len(books) + len(recipes)
    header = record(b"TES4", ESL_FLAG, 0,
                    subrecord(b"HEDR", struct.pack("<fII", 1.71, count, 0x805))
                    + subrecord(b"CNAM", zstring("DEFAU7LT"))
                    + subrecord(b"SNAM", zstring("Dynamic Book Framework: reading/writing state, blank journal and note (tanning rack)."))
                    + subrecord(b"MAST", zstring("Skyrim.esm"))
                    + subrecord(b"DATA", struct.pack("<Q", 0)))
    return header + b"".join(groups)


if __name__ == "__main__":
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "data" / "DynamicBookFramework.esp"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(build())
    print(f"wrote {out} ({out.stat().st_size} bytes)")
