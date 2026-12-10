"""Scrape CommonLibSSE-NG sources for Address Library IDs and the names they belong to.

Usage: python tools/scrape_ids.py extern/CommonLibSSE-NG tools/ghidra/commonlib_ids.csv
(re-run after bumping the CommonLib submodule)
Output CSV columns: kind,name,se_id,ae_id   (kind = func | rtti | nirtti | vtable)
"""
import csv
import pathlib
import re
import sys

root = pathlib.Path(sys.argv[1])
out = sys.argv[2]
rows = {}


def add(kind, name, se, ae):
    key = (kind, se, ae)
    # keep the shortest (least noisy) name for a given ID pair
    if key not in rows or len(name) < len(rows[key][1]):
        rows[key] = (kind, name, se, ae)


NUM = r"(0x[0-9a-fA-F]+|\d+)"

# --- RTTI / NiRTTI / VTABLE tables -------------------------------------------------
for fname, kind in [("Offsets_RTTI.h", "rtti"), ("Offsets_NiRTTI.h", "nirtti"), ("Offsets_VTABLE.h", "vtable")]:
    txt = (root / "include/RE" / fname).read_text(errors="ignore")
    for m in re.finditer(r"constexpr\s+[^;]*?\b(\w+)\s*[({](.*?)[)}]\s*;", txt):
        name, body = m.group(1), m.group(2)
        ids = re.findall(r"VariantID\(\s*" + NUM + r"\s*,\s*" + NUM, body)
        if not ids:
            mm = re.match(r"\s*" + NUM + r"\s*,\s*" + NUM, body)
            ids = [mm.groups()] if mm else []
        for i, (se, ae) in enumerate(ids):
            add(kind, name if len(ids) == 1 else f"{name}_{i}", int(se, 0), int(ae, 0))

# --- functions: IDs used inside function bodies -------------------------------------
IDPAT = re.compile(r"(?:RELOCATION_ID|REL::RelocationID|REL::VariantID)\s*[({]\s*" + NUM + r"\s*,\s*" + NUM)
FNPAT = re.compile(r"\b((?:\w+::)*~?\w+)\s*\([^;{}]*\)\s*(?:const\s*)?(?:noexcept\s*)?(?:->[^{;]*)?\{?\s*$")
CLASSPAT = re.compile(r"^\s*(?:class|struct)\s+(?:alignas\(\d+\)\s+)?(?:\w+\s+)?(\w+)\b(?:\s*final)?\s*(?::[^;]*)?\{?\s*$")
KEYWORDS = ("if", "for", "while", "switch", "return", "else", "catch", "do", "case", "using", "static_assert")

for p in list((root / "src").rglob("*.cpp")) + list((root / "include/RE").rglob("*.h")):
    if p.name.startswith("Offsets"):
        continue
    stack = []  # entries: (kind, label)
    pending = None
    for raw in p.read_text(errors="ignore").splitlines():
        s = raw.split("//")[0]
        st = s.strip()
        if st and not st.startswith("#"):
            cm = CLASSPAT.match(s)
            if cm:
                pending = ("class", cm.group(1))
            else:
                fm = FNPAT.search(st)
                if fm and not st.split("(")[0].strip().endswith(KEYWORDS) and fm.group(1) not in KEYWORDS:
                    pending = ("fn", fm.group(1))
        for m in IDPAT.finditer(s):
            fns = [l for k, l in stack if k == "fn"]
            if not fns:
                continue
            fn = fns[-1]
            if "::" not in fn:
                classes = [l for k, l in stack if k == "class"]
                if classes:
                    fn = classes[-1] + "::" + fn
            add("func", fn, int(m.group(1), 0), int(m.group(2), 0))
        for ch in s:
            if ch == "{":
                stack.append(pending if pending else ("blk", None))
                pending = None
            elif ch == "}":
                if stack:
                    stack.pop()
        if st.endswith(";"):
            pending = None

with open(out, "w", newline="") as fh:
    w = csv.writer(fh)
    w.writerow(["kind", "name", "se_id", "ae_id"])
    for r in sorted(rows.values(), key=lambda r: (r[0], r[1])):
        w.writerow(r)

from collections import Counter
print(Counter(r[0] for r in rows.values()))
