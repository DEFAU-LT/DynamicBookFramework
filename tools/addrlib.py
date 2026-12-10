#!/usr/bin/env python3
"""Address Library helper for Skyrim SE/AE reverse engineering.

Reads meh321's Address Library database (the files SKSE plugins load from
Data/SKSE/Plugins/):
    version-1-5-97-0.bin        format 1 (SE IDs)
    versionlib-1-6-1170-0.bin   format 2 (AE IDs)
    versionlib-1-7-104-0.bin    format 5 (AE IDs, dense table)

Examples
    python addrlib.py <bin> id 37348            -> address of AE ID 37348
    python addrlib.py <bin> addr 0x1405ec370    -> ID(s) at / containing an address
    python addrlib.py <bin> name Actor::GetLevel -> look up a CommonLib name (uses commonlib_ids.csv)
    python addrlib.py <bin> info

The image base of SkyrimSE.exe is 0x140000000; addresses printed here use it.
"""
from __future__ import annotations

import argparse
import bisect
import csv
import pathlib
import struct
import sys

IMAGE_BASE = 0x140000000
HERE = pathlib.Path(__file__).resolve().parent
DEFAULT_IDS_CSV = HERE / "ghidra" / "commonlib_ids.csv"


class AddressLibrary:
    def __init__(self, path: str | pathlib.Path):
        data = pathlib.Path(path).read_bytes()
        self.format = struct.unpack_from("<i", data, 0)[0]
        self.id2off: dict[int, int] = {}
        if self.format in (1, 2):
            self._load_v2(data)
        elif self.format == 5:
            self._load_v5(data)
        else:
            raise ValueError(f"unsupported Address Library format {self.format}")
        self.is_ae = self.format != 1
        # sorted offsets for reverse lookups
        self._sorted = sorted((o, i) for i, o in self.id2off.items())
        self._offs = [o for o, _ in self._sorted]

    # format 1/2: delta-compressed stream (port of CommonLibSSE-NG REL::IDDB::unpack_file)
    def _load_v2(self, data: bytes) -> None:
        pos = 4
        ver = struct.unpack_from("<4i", data, pos); pos += 16
        name_len = struct.unpack_from("<i", data, pos)[0]; pos += 4
        self.name = data[pos:pos + name_len].decode("ascii", "replace"); pos += name_len
        ptr_size, count = struct.unpack_from("<ii", data, pos); pos += 8
        self.version = ".".join(map(str, ver))

        def rd(fmt):
            nonlocal pos
            v = struct.unpack_from(fmt, data, pos)[0]
            pos += struct.calcsize(fmt)
            return v

        prev_id = prev_off = 0
        for _ in range(count):
            t = rd("<B")
            lo, hi = t & 0xF, t >> 4
            if lo == 0: id_ = rd("<Q")
            elif lo == 1: id_ = prev_id + 1
            elif lo == 2: id_ = prev_id + rd("<B")
            elif lo == 3: id_ = prev_id - rd("<B")
            elif lo == 4: id_ = prev_id + rd("<H")
            elif lo == 5: id_ = prev_id - rd("<H")
            elif lo == 6: id_ = rd("<H")
            elif lo == 7: id_ = rd("<I")
            else: raise ValueError("corrupt id stream")

            tmp = prev_off // ptr_size if hi & 8 else prev_off
            h = hi & 7
            if h == 0: off = rd("<Q")
            elif h == 1: off = tmp + 1
            elif h == 2: off = tmp + rd("<B")
            elif h == 3: off = tmp - rd("<B")
            elif h == 4: off = tmp + rd("<H")
            elif h == 5: off = tmp - rd("<H")
            elif h == 6: off = rd("<H")
            elif h == 7: off = rd("<I")
            if hi & 8:
                off *= ptr_size

            self.id2off[id_] = off
            prev_id, prev_off = id_, off

    # format 5 (1.7.x): header + dense uint32 offsets indexed by ID, 0 = unused
    def _load_v5(self, data: bytes) -> None:
        ver = struct.unpack_from("<4I", data, 4)
        self.name = data[20:84].split(b"\0", 1)[0].decode("ascii", "replace")
        _ptr_size, _data_format, count = struct.unpack_from("<iii", data, 84)
        self.version = ".".join(map(str, ver))
        offs = struct.unpack_from(f"<{count}I", data, 96)
        self.id2off = {i: o for i, o in enumerate(offs) if o}

    def address(self, id_: int) -> int | None:
        off = self.id2off.get(id_)
        return None if off is None else IMAGE_BASE + off

    def ids_at_or_before(self, address: int, n: int = 1):
        """IDs whose address is <= address, nearest first (to find the enclosing function/object)."""
        off = address - IMAGE_BASE if address >= IMAGE_BASE else address
        k = bisect.bisect_right(self._offs, off)
        return [self._sorted[j] for j in range(k - 1, max(k - 1 - n, -1), -1)]


def load_names(path=DEFAULT_IDS_CSV):
    rows = []
    if pathlib.Path(path).exists():
        with open(path, newline="") as fh:
            rows = list(csv.DictReader(fh))
    return rows


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("bin", help="path to version-*.bin / versionlib-*.bin")
    ap.add_argument("cmd", choices=["id", "addr", "name", "info"])
    ap.add_argument("arg", nargs="?")
    ap.add_argument("--ids-csv", default=str(DEFAULT_IDS_CSV))
    a = ap.parse_args(argv)

    lib = AddressLibrary(a.bin)
    names = load_names(a.ids_csv)
    col = "ae_id" if lib.is_ae else "se_id"
    by_id = {}
    for r in names:
        by_id.setdefault(int(r[col]), []).append(r)

    if a.cmd == "info":
        print(f"format {lib.format}  game {lib.version}  ids {len(lib.id2off)}  ({'AE' if lib.is_ae else 'SE'} IDs)")
    elif a.cmd == "id":
        id_ = int(a.arg, 0)
        addr = lib.address(id_)
        print(f"ID {id_}: " + (f"0x{addr:X}  (rva 0x{addr - IMAGE_BASE:X})" if addr else "not in database"))
        for r in by_id.get(id_, []):
            print(f"  {r['kind']} {r['name']}  RELOCATION_ID({r['se_id']}, {r['ae_id']})")
    elif a.cmd == "addr":
        addr = int(a.arg, 16)
        for off, id_ in lib.ids_at_or_before(addr, 5):
            known = ", ".join(r["name"] for r in by_id.get(id_, []))
            delta = (addr - IMAGE_BASE if addr >= IMAGE_BASE else addr) - off
            print(f"ID {id_:>7}  0x{IMAGE_BASE + off:X}  +0x{delta:X}  {known}")
    elif a.cmd == "name":
        needle = a.arg.lower()
        for r in names:
            if needle in r["name"].lower():
                addr = lib.address(int(r[col]))
                where = f"0x{addr:X}" if addr else "n/a"
                print(f"{r['kind']:6} {r['name']:60} SE {r['se_id']:>7} AE {r['ae_id']:>7}  {where}")


if __name__ == "__main__":
    sys.exit(main())
