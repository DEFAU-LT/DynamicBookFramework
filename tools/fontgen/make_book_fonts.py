"""Generate bold / italic copies of Skyrim's book fonts for book.swf.

    python make_book_fonts.py <fonts_en.swf> <out BookFonts.swf> [preview.png]
    python make_book_fonts.py --books <swf>:<font> --handwritten <swf>:<font> <out> [preview.png]
    python make_book_fonts.py --books <swf>:<font> --books <swf>:<font> ... --handwritten ... <out>

Reads SkyrimBooks_Gaelic and SkyrimBooks_Handwritten_Bold (DefineFont3) from the vanilla
fonts_en.swf (Skyrim - Interface.bsa), or with --books / --handwritten the fonts a UI overhaul maps
$SkyrimBooks / $HandwrittenFont to in its fontconfig.txt (DefineFont2 or 3, from its own font swf):
the book.swf built with that file is the overhaul's patch. It writes a small SWF holding, for each:
    Normal, Bold, Italic, BoldItalic
named DBF_Books / DBF_Handwritten. SwfSplice adds these tags to book.swf.

Several --books (or --handwritten): one patch for a font mod whose installer offers several fonts
(Quill...). They are named DBF_Books, DBF_Books2, DBF_Books3... in the order given; book.swf uses
the one whose widths match what $SkyrimBooks maps to (BookMenu.MatchingCopy). Give the vanilla font
first (fonts_en.swf:SkyrimBooks_Gaelic), so the patch also serves players without the mod's fonts.

    italic: slant of 12 degrees (exact: Bezier curves stay Bezier curves under a shear)
    bold:   outlines grown by EM/30 the way FreeType's FT_Outline_EmboldenXY does it,
            advance widened by the same amount
Only the standard library is needed (Pillow for the optional preview).
"""
import math
import struct
import sys
import zlib

SOURCES = [("SkyrimBooks_Gaelic", "DBF_Books"), ("SkyrimBooks_Handwritten_Bold", "DBF_Handwritten")]
EM = 1024 * 20  # DefineFont3 units per em
SLANT = math.tan(math.radians(12))
BOLD = EM / 30.0


# ---------------------------------------------------------------- bit I/O
class BitReader:
    def __init__(self, data, pos=0):
        self.data, self.byte, self.bit = data, pos, 0

    def ub(self, n):
        v = 0
        for _ in range(n):
            v = (v << 1) | ((self.data[self.byte] >> (7 - self.bit)) & 1)
            self.bit += 1
            if self.bit == 8:
                self.bit, self.byte = 0, self.byte + 1
        return v

    def sb(self, n):
        if n == 0:
            return 0
        v = self.ub(n)
        return v - (1 << n) if v & (1 << (n - 1)) else v

    def align(self):
        if self.bit:
            self.bit, self.byte = 0, self.byte + 1


class BitWriter:
    def __init__(self):
        self.out, self.cur, self.nbits = bytearray(), 0, 0

    def ub(self, v, n):
        for i in range(n - 1, -1, -1):
            self.cur = (self.cur << 1) | ((v >> i) & 1)
            self.nbits += 1
            if self.nbits == 8:
                self.out.append(self.cur)
                self.cur, self.nbits = 0, 0

    def sb(self, v, n):
        self.ub(v & ((1 << n) - 1), n)

    def flush(self):
        if self.nbits:
            self.out.append(self.cur << (8 - self.nbits))
            self.cur, self.nbits = 0, 0
        return bytes(self.out)


def sbits(*values):
    n = 1
    for v in values:
        v = int(v)
        while not (-(1 << (n - 1)) <= v < (1 << (n - 1))):
            n += 1
    return n


# ---------------------------------------------------------------- glyph shapes
def parse_shape(data):
    """-> list of contours; contour = [(x0, y0), [segments]]; segment = ('L', x, y) | ('Q', cx, cy, x, y)."""
    r = BitReader(data)
    fill_bits, line_bits = r.ub(4), r.ub(4)
    contours, x, y = [], 0, 0
    while True:
        if r.ub(1) == 0:  # style change / end
            new_styles, line_style, fill1, fill0, move = r.ub(1), r.ub(1), r.ub(1), r.ub(1), r.ub(1)
            if not (new_styles or line_style or fill1 or fill0 or move):
                break
            if move:
                n = r.ub(5)
                x, y = r.sb(n), r.sb(n)
                contours.append([(x, y), []])
            if fill0:
                r.ub(fill_bits)
            if fill1:
                r.ub(fill_bits)
            if line_style:
                r.ub(line_bits)
            if new_styles:
                raise ValueError("new styles in a glyph")
        elif r.ub(1) == 1:  # straight
            n = r.ub(4) + 2
            if r.ub(1):
                dx, dy = r.sb(n), r.sb(n)
            elif r.ub(1):
                dx, dy = 0, r.sb(n)
            else:
                dx, dy = r.sb(n), 0
            if not contours:
                contours.append([(x, y), []])  # edges may start at the origin without a move
            x, y = x + dx, y + dy
            contours[-1][1].append(("L", x, y))
        else:  # curved
            n = r.ub(4) + 2
            if not contours:
                contours.append([(x, y), []])
            cx, cy = x + r.sb(n), y + r.sb(n)
            x, y = cx + r.sb(n), cy + r.sb(n)
            contours[-1][1].append(("Q", cx, cy, x, y))
    return contours


def write_shape(contours):
    w = BitWriter()
    w.ub(1, 4)  # one fill bit
    w.ub(0, 4)  # no line bits
    first = True
    for start, segs in contours:
        x, y = round(start[0]), round(start[1])
        n = sbits(x, y)
        w.ub(0, 1)
        w.ub(0, 1); w.ub(0, 1)
        w.ub(1 if first else 0, 1)  # fill style 1 (only once, like Flash writes glyphs)
        w.ub(0, 1); w.ub(1, 1)       # fill style 0 no, move to yes
        w.ub(n, 5); w.sb(x, n); w.sb(y, n)
        if first:
            w.ub(1, 1)
            first = False
        for seg in segs:
            if seg[0] == "L":
                nx, ny = round(seg[1]), round(seg[2])
                dx, dy = nx - x, ny - y
                if dx == 0 and dy == 0:
                    continue
                n = max(sbits(dx, dy), 2)
                w.ub(1, 1); w.ub(1, 1); w.ub(n - 2, 4); w.ub(1, 1)  # general line
                w.sb(dx, n); w.sb(dy, n)
                x, y = nx, ny
            else:
                cx, cy, nx, ny = (round(v) for v in seg[1:])
                d = (cx - x, cy - y, nx - cx, ny - cy)
                n = max(sbits(*d), 2)
                w.ub(1, 1); w.ub(0, 1); w.ub(n - 2, 4)
                for v in d:
                    w.sb(v, n)
                x, y = nx, ny
    w.ub(0, 6)  # end shape record
    return w.flush()


def contour_points(start, segs):
    pts = [start]
    for s in segs:
        pts.extend([(s[1], s[2])] if s[0] == "L" else [(s[1], s[2]), (s[3], s[4])])
    return pts


def rebuild(start, segs, pts):
    it = iter(pts)
    new_start = next(it)
    out = []
    for s in segs:
        if s[0] == "L":
            p = next(it)
            out.append(("L", p[0], p[1]))
        else:
            c, p = next(it), next(it)
            out.append(("Q", c[0], c[1], p[0], p[1]))
    return new_start, out


def shear(contours):
    f = lambda p: (p[0] - p[1] * SLANT, p[1])  # y grows downwards: the top moves right
    result = []
    for start, segs in contours:
        pts = [f(p) for p in contour_points(start, segs)]
        result.append(rebuild(start, segs, pts))
    return result


def signed_area(contours):
    a = 0.0
    for start, segs in contours:
        pts = contour_points(start, segs)
        for i in range(len(pts)):
            x0, y0 = pts[i]
            x1, y1 = pts[(i + 1) % len(pts)]
            a += x0 * y1 - x1 * y0
    return a / 2


def embolden(contours, strength):
    """FreeType FT_Outline_EmboldenXY, on the points of each contour (control points included)."""
    half = strength / 2.0
    sign = 1.0 if signed_area(contours) > 0 else -1.0
    result = []
    for start, segs in contours:
        pts = contour_points(start, segs)
        closed = len(pts) > 1 and abs(pts[0][0] - pts[-1][0]) < 1e-6 and abs(pts[0][1] - pts[-1][1]) < 1e-6
        ring = pts[:-1] if closed else pts[:]
        n = len(ring)
        if n < 3:
            result.append((start, segs))
            continue
        moved = []
        for i in range(n):
            p, prev, nxt = ring[i], ring[i - 1], ring[(i + 1) % n]
            # skip duplicate neighbours
            j = 1
            while prev == p and j < n:
                j += 1
                prev = ring[i - j]
            j = 1
            while nxt == p and j < n:
                j += 1
                nxt = ring[(i + j) % n]
            inx, iny = p[0] - prev[0], p[1] - prev[1]
            outx, outy = nxt[0] - p[0], nxt[1] - p[1]
            lin, lout = math.hypot(inx, iny), math.hypot(outx, outy)
            if lin == 0 or lout == 0:
                moved.append(p)
                continue
            inx, iny, outx, outy = inx / lin, iny / lin, outx / lout, outy / lout
            d = inx * outx + iny * outy
            if d <= -0.9375:
                moved.append(p)
                continue
            d += 1
            sx, sy = (iny + outy) * sign, -(inx + outx) * sign
            q = (outx * iny - outy * inx) * sign
            l = min(lin, lout)
            if half * q <= l * d:
                sx, sy = sx * half / d, sy * half / d
            else:
                sx, sy = sx * l / q, sy * l / q
            moved.append((p[0] + sx, p[1] + sy))
        if closed:
            moved.append(moved[0])
        result.append(rebuild(start, segs, moved))
    return result


def translate(contours, dx):
    return [rebuild(s, g, [(p[0] + dx, p[1]) for p in contour_points(s, g)]) for s, g in contours]


def bounds(contours):
    pts = [p for s, g in contours for p in contour_points(s, g)]
    if not pts:
        return (0, 0, 0, 0)
    return (min(p[0] for p in pts), max(p[0] for p in pts), min(p[1] for p in pts), max(p[1] for p in pts))


def write_rect(xmin, xmax, ymin, ymax):
    v = [round(xmin), round(xmax), round(ymin), round(ymax)]
    n = sbits(*v)
    w = BitWriter()
    w.ub(n, 5)
    for x in v:
        w.sb(x, n)
    return w.flush()


# ---------------------------------------------------------------- DefineFont3
def read_swf_tags(path):
    data = open(path, "rb").read()
    body = zlib.decompress(data[8:]) if data[:3] == b"CWS" else data[8:]
    nbits = body[0] >> 3
    pos = (5 + 4 * nbits + 7) // 8 + 4
    while pos < len(body):
        code_len = struct.unpack_from("<H", body, pos)[0]
        pos += 2
        code, length = code_len >> 6, code_len & 0x3F
        if length == 0x3F:
            length = struct.unpack_from("<I", body, pos)[0]
            pos += 4
        yield code, body[pos:pos + length]
        pos += length
        if code == 0:
            break


def scale_contours(contours, k):
    out = []
    for start, segs in contours:
        out.append([(start[0] * k, start[1] * k), [(seg[0],) + tuple(v * k for v in seg[1:]) for seg in segs]])
    return out


def parse_font(tag, units=20):
    """A DefineFont3 (units 20: 1024 * 20 per em) or DefineFont2 (units 1: 1024 per em) as DefineFont3."""
    k = 20 // units
    flags, lang, name_len = tag[2], tag[3], tag[4]
    name = tag[5:5 + name_len].rstrip(b"\0").decode("latin-1")
    p = 5 + name_len
    n = struct.unpack_from("<H", tag, p)[0]
    p += 2
    table = p
    wide = flags & 0x08
    fmt, size = ("<I", 4) if wide else ("<H", 2)
    offsets = [struct.unpack_from(fmt, tag, table + i * size)[0] for i in range(n)]
    code_off = struct.unpack_from(fmt, tag, table + n * size)[0]
    shapes = []
    for i in range(n):
        end = offsets[i + 1] if i + 1 < n else code_off
        shape = parse_shape(tag[table + offsets[i]:table + end])
        shapes.append(scale_contours(shape, k) if k != 1 else shape)
    p = table + code_off
    if not flags & 0x04:
        raise ValueError("%s: narrow character codes are not supported" % name)
    codes = list(struct.unpack_from("<%dH" % n, tag, p))
    p += 2 * n
    font = {"flags": flags, "lang": lang, "name": name, "shapes": shapes, "codes": codes}
    if flags & 0x80:
        ascent, descent, leading = struct.unpack_from("<HHh", tag, p)
        font["ascent"], font["descent"], font["leading"] = ascent * k, descent * k, leading * k
        p += 6
        font["advances"] = [a * k for a in struct.unpack_from("<%dh" % n, tag, p)]
        p += 2 * n
        r = BitReader(tag, p)
        for _ in range(n):  # skip bounds, we recompute them
            nb = r.ub(5)
            for _ in range(4):
                r.sb(nb)
            r.align()
        p = r.byte
        kcount = struct.unpack_from("<H", tag, p)[0]
        pairs = [struct.unpack_from("<HHh", tag, p + 2 + i * 6) for i in range(kcount)]  # wide codes
        font["kerning"] = struct.pack("<H", kcount) + b"".join(struct.pack("<HHh", a, b, adj * k) for a, b, adj in pairs)
    else:
        raise ValueError("%s has no layout (advances): not usable as a book font" % name)
    return font


def build_font(font_id, name, src, bold, italic):
    shapes, advances = [], []
    for shape, adv in zip(src["shapes"], src["advances"]):
        s = shape
        if bold:
            s = translate(embolden(s, BOLD), BOLD / 2)
            adv = adv + round(BOLD)
        if italic:
            s = shear(s)
        shapes.append(s)
        advances.append(adv)
    encoded = [write_shape(s) for s in shapes]
    n = len(encoded)
    flags = 0x80 | 0x08 | 0x04 | (src["flags"] & 0x10) | (0x02 if italic else 0) | (0x01 if bold else 0)
    out = bytearray(struct.pack("<HBB", font_id, flags, src["lang"]))
    name_b = name.encode("latin-1") + b"\0"
    out += bytes([len(name_b)]) + name_b + struct.pack("<H", n)
    offset = (n + 1) * 4
    offsets = []
    for e in encoded:
        offsets.append(offset)
        offset += len(e)
    out += b"".join(struct.pack("<I", o) for o in offsets) + struct.pack("<I", offset)
    out += b"".join(encoded)
    out += struct.pack("<%dH" % n, *src["codes"])
    out += struct.pack("<HHh", src["ascent"], src["descent"], src["leading"])
    out += struct.pack("<%dh" % n, *(max(-32768, min(32767, a)) for a in advances))  # a font's widest glyphs, widened
    for s in shapes:
        out += write_rect(*bounds(s))
    out += src["kerning"] if bold is False else widen_kerning(src["kerning"])
    return bytes(out), shapes


def widen_kerning(kerning):
    return kerning  # pair adjustments stay valid: every glyph widened by the same amount


def tag(code, payload):
    return struct.pack("<HI", (code << 6) | 0x3F, len(payload)) + payload


def write_swf(path, tags):
    w = BitWriter()
    w.ub(15, 5)
    for v in (0, 100 * 20, 0, 100 * 20):
        w.sb(v, 15)
    header = w.flush() + struct.pack("<HH", 30 << 8, 1)
    body = header + b"".join(tags) + tag(1, b"")[:2] + b"\0\0"
    body = header + b"".join(tags) + struct.pack("<H", 1 << 6) + struct.pack("<H", 0)
    open(path, "wb").write(b"FWS" + bytes([10]) + struct.pack("<I", len(body) + 8) + body)


def preview(path, fonts):
    from PIL import Image, ImageChops, ImageDraw

    text = "Hamlet: The quick brown fox jumps, 1234 ?!"
    px_per_em = 34.0
    scale = px_per_em / EM
    width, row_h = 1300, 60
    img = Image.new("1", (width, row_h * len(fonts) + 20), 0)
    for row, (label, font) in enumerate(fonts):
        x, base = 10.0, 45 + row * row_h
        lookup = {c: i for i, c in enumerate(font["codes"])}
        layer = Image.new("1", img.size, 0)
        for ch in text:
            i = lookup.get(ord(ch))
            if i is None:
                x += 10
                continue
            glyph = Image.new("1", img.size, 0)
            for start, segs in font["shapes"][i]:
                poly, cx0, cy0 = [start], start[0], start[1]
                for sg in segs:
                    if sg[0] == "L":
                        poly.append((sg[1], sg[2]))
                        cx0, cy0 = sg[1], sg[2]
                    else:
                        for k in range(1, 9):
                            t = k / 8
                            poly.append(((1 - t) ** 2 * cx0 + 2 * (1 - t) * t * sg[1] + t * t * sg[3],
                                         (1 - t) ** 2 * cy0 + 2 * (1 - t) * t * sg[2] + t * t * sg[4]))
                        cx0, cy0 = sg[3], sg[4]
                if len(poly) > 2:
                    mask = Image.new("1", img.size, 0)
                    ImageDraw.Draw(mask).polygon([(x + q[0] * scale, base + q[1] * scale) for q in poly], fill=1)
                    glyph = ImageChops.logical_xor(glyph, mask)  # even-odd: holes stay open
            layer = ImageChops.logical_or(layer, glyph)
            x += font["advances"][i] * scale
        img = ImageChops.logical_or(img, layer)
        ImageDraw.Draw(img).text((width - 190, base - 22), label, fill=1)
    ImageChops.invert(img.convert("L")).save(path)


def load_fonts(wanted):
    """wanted: {(swf path, font name)} -> {(swf path, font name): font} (Normal style only)."""
    found = {}
    for path in {p for p, _ in wanted}:
        for code, t in read_swf_tags(path):
            if code in (48, 75):
                name = t[5:5 + t[4]].rstrip(b"\0").decode("latin-1")
                if (path, name) in wanted and not (t[2] & 0x03):
                    found[(path, name)] = parse_font(t, units=20 if code == 75 else 1)
    missing = [w for w in wanted if w not in found]
    if missing:
        raise SystemExit("font not found (Normal style): %s" % ", ".join("%s in %s" % (n, p) for p, n in missing))
    return found


def main(argv):
    lists, rest, i = {"DBF_Books": [], "DBF_Handwritten": []}, [], 0
    while i < len(argv):
        if argv[i] in ("--books", "--handwritten"):
            path, _, name = argv[i + 1].rpartition(":")
            lists["DBF_Books" if argv[i] == "--books" else "DBF_Handwritten"].append((path, name))
            i += 2
        else:
            rest.append(argv[i])
            i += 1
    given = any(lists.values())
    if (given and not all(lists.values())) or not (1 <= len(rest) - (0 if given else 1) <= 2):
        raise SystemExit(__doc__)
    if not given:  # vanilla: both from fonts_en.swf
        fonts_en = rest.pop(0)
        lists = {new: [(fonts_en, src)] for src, new in SOURCES}
    # DBF_Books, DBF_Books2, ...: the names book.swf looks for
    sources = {}
    for base, entries in lists.items():
        for n, entry in enumerate(entries, 1):
            sources[base if n == 1 else "%s%d" % (base, n)] = entry
    out_path, preview_path = rest[0], rest[1] if len(rest) > 1 else None
    loaded = load_fonts(set(sources.values()))
    tags, previews, font_id = [], [], 1
    for new_name in sources:
        src = loaded[sources[new_name]]
        for bold, italic, label in ((False, False, "Normal"), (True, False, "Bold"), (False, True, "Italic"), (True, True, "BoldItalic")):
            payload, shapes = build_font(font_id, new_name, src, bold, italic)
            tags.append(tag(75, payload))
            previews.append(("%s %s" % (new_name, label), dict(src, shapes=shapes, advances=[a + (round(BOLD) if bold else 0) for a in src["advances"]])))
            print("%s %-10s from %-28s %d glyphs, %d bytes" % (new_name, label, src["name"], len(shapes), len(payload)))
            font_id += 1
    write_swf(out_path, tags)
    print("wrote", out_path)
    if preview_path:
        preview(preview_path, previews)
        print("wrote", preview_path)


if __name__ == "__main__":
    main(sys.argv[1:])
