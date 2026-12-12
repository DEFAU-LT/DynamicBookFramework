"""Splice compiled AS2 classes into a base SWF.

    python splice.py <base.swf> <compiled.swf> <out.swf> [__Packages.BookMenu ...]

Copies the DoInitAction bytecode of each named class from <compiled.swf> (the file JPEXS
wrote) into <base.swf> (vanilla book.swf) and writes <out.swf>. Everything else stays
byte-for-byte vanilla. Needed because JPEXS -replace also recompiles the classes it depends
on (gfx.io.GameDelegate) from its own stubs, which breaks the engine contract.
"""
import struct
import sys
import zlib


def read_swf(path):
    data = open(path, "rb").read()
    sig, version = data[:3], data[3]
    if sig == b"CWS":
        body = zlib.decompress(data[8:])
    elif sig == b"FWS":
        body = data[8:]
    else:
        raise SystemExit(f"{path}: not an uncompressed/zlib SWF ({sig!r})")
    nbits = body[0] >> 3
    header_len = (5 + 4 * nbits + 7) // 8 + 4  # RECT + frame rate + frame count
    return version, body[:header_len], parse_tags(body, header_len)


def parse_tags(buf, pos):
    tags = []
    while pos < len(buf):
        code_len = struct.unpack_from("<H", buf, pos)[0]
        pos += 2
        code, length = code_len >> 6, code_len & 0x3F
        long_form = length == 0x3F
        if long_form:
            length = struct.unpack_from("<I", buf, pos)[0]
            pos += 4
        tags.append([code, buf[pos:pos + length], long_form])
        pos += length
        if code == 0:
            break
    return tags


def write_tag(code, payload, long_form):
    # keep each tag's original header form so untouched tags stay byte-identical
    if not long_form and len(payload) < 0x3F:
        return struct.pack("<H", (code << 6) | len(payload)) + payload
    return struct.pack("<HI", (code << 6) | 0x3F, len(payload)) + payload


def export_ids(tags):
    """name -> character id from ExportAssets tags."""
    names = {}
    for code, body, _ in tags:
        if code != 56:
            continue
        count = struct.unpack_from("<H", body, 0)[0]
        p = 2
        for _ in range(count):
            cid = struct.unpack_from("<H", body, p)[0]
            end = body.index(b"\0", p + 2)
            names[body[p + 2:end].decode("latin-1")] = cid
            p = end + 1
    return names


def init_action(tags, sprite_id):
    for i, (code, body, _) in enumerate(tags):
        if code == 59 and struct.unpack_from("<H", body, 0)[0] == sprite_id:
            return i
    return None


def main(base_path, compiled_path, out_path, classes):
    version, header, base_tags = read_swf(base_path)
    _, _, compiled_tags = read_swf(compiled_path)
    base_ids, compiled_ids = export_ids(base_tags), export_ids(compiled_tags)

    for name in classes:
        if name not in base_ids or name not in compiled_ids:
            raise SystemExit(f"{name}: not exported in {'base' if name not in base_ids else 'compiled'} swf")
        bi = init_action(base_tags, base_ids[name])
        ci = init_action(compiled_tags, compiled_ids[name])
        if bi is None or ci is None:
            raise SystemExit(f"{name}: DoInitAction not found")
        actions = compiled_tags[ci][1][2:]
        base_tags[bi][1] = struct.pack("<H", base_ids[name]) + actions
        print(f"spliced {name}: {len(actions)} bytes of bytecode")

    body = header + b"".join(write_tag(c, p, lf) for c, p, lf in base_tags)
    out = b"CWS" + bytes([version]) + struct.pack("<I", len(body) + 8) + zlib.compress(body, 9)
    open(out_path, "wb").write(out)
    print(f"wrote {out_path} ({len(out)} bytes)")


if __name__ == "__main__":
    if len(sys.argv) < 4:
        raise SystemExit(__doc__)
    main(sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:] or ["__Packages.BookMenu"])
