"""Writes dist/InkMap.esp: a light (ESL-flagged) plugin, master Skyrim.esm.

    InkMap_Note  0x800  BOOK  the Ink Map: a note (Note01). Reading it opens the map on its page
                              (engine/Note.cpp); the plugin gives one to the player.

The note looks like a vanilla Skyrim.esm note (bounds, model, texture list, pickup sound, keyword and
inventory art copied from dunLabyrinthianMazeClue). Its text is empty: the page is the map.
Usage: python tools/makeesp/make_esp.py [output path]
"""

import struct
import sys
from pathlib import Path

FORM_VERSION = 44  # Skyrim Special Edition
ESL_FLAG = 0x200
SELF = 0x01000000  # one master: Skyrim.esm is 00, this plugin 01


def subrecord(tag: bytes, data: bytes) -> bytes:
    return tag + struct.pack("<H", len(data)) + data


def record(tag: bytes, flags: int, form_id: int, body: bytes) -> bytes:
    return tag + struct.pack("<IIIHHHH", len(body), flags, form_id, 0, 0, FORM_VERSION, 0) + body


def group(label: bytes, body: bytes) -> bytes:
    return b"GRUP" + struct.pack("<I4sIHHHH", 24 + len(body), label, 0, 0, 0, FORM_VERSION, 0) + body


def zstring(text: str) -> bytes:
    return text.encode("cp1252") + b"\0"


NOTE = dict(
    obnd="f8fffbff0000080005000000",
    modl="Clutter\\Books\\Note01.nif",
    modt="0200000002000000000000007f86450d64647300b5139f09ad43553b64647300b5139f09",
    ynam=0x000C7A54, kwda=0x000937A2, inam=0x00097788)


def build() -> bytes:
    body = (subrecord(b"EDID", zstring("InkMap_Note"))
            + subrecord(b"OBND", bytes.fromhex(NOTE["obnd"]))
            + subrecord(b"FULL", zstring("Ink Map"))
            + subrecord(b"MODL", zstring(NOTE["modl"]))
            + subrecord(b"MODT", bytes.fromhex(NOTE["modt"]))
            + subrecord(b"DESC", zstring(""))
            + subrecord(b"YNAM", struct.pack("<I", NOTE["ynam"]))
            + subrecord(b"KSIZ", struct.pack("<I", 1))
            + subrecord(b"KWDA", struct.pack("<I", NOTE["kwda"]))
            # flags, type (0 book), unused, teaches (none), value, weight
            + subrecord(b"DATA", struct.pack("<BBHiIf", 0, 0, 0, -1, 0, 0.0))
            + subrecord(b"INAM", struct.pack("<I", NOTE["inam"]))
            + subrecord(b"CNAM", zstring("")))
    note = record(b"BOOK", 0, SELF | 0x800, body)
    groups = [group(b"BOOK", note)]
    header = record(b"TES4", ESL_FLAG, 0,
                    subrecord(b"HEDR", struct.pack("<fII", 1.71, 2, 0x801))
                    + subrecord(b"CNAM", zstring("DEFAU7LT"))
                    + subrecord(b"SNAM", zstring("Ink Map: the note the map is drawn on."))
                    + subrecord(b"MAST", zstring("Skyrim.esm"))
                    + subrecord(b"DATA", struct.pack("<Q", 0)))
    return header + b"".join(groups)


if __name__ == "__main__":
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "dist" / "InkMap.esp"
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(build())
    print(f"wrote {out} ({out.stat().st_size} bytes)")
