#!/usr/bin/env python3
"""Independent PNG validator for texview_png (oracle cross-check).

Parses the PNG produced by the C tests, verifies chunk CRCs, IHDR fields,
the zlib stream (python's zlib checks adler32 on decompress), the absence of
filters, and that deflate blocks are stored (method 0). Then compares the
decoded pixels byte-for-byte with the raw dump written alongside by the C
test. Usage: validate_png.py <tmp_dir>
"""
import os
import struct
import sys
import zlib

SIG = b"\x89PNG\r\n\x1a\n"


def fail(msg):
    print(f"validate_png: FAIL: {msg}")
    sys.exit(1)


def parse_chunks(data):
    if not data.startswith(SIG):
        fail("bad signature")
    pos = len(SIG)
    chunks = []
    while pos < len(data):
        if pos + 8 > len(data):
            fail("truncated chunk header")
        (length,) = struct.unpack(">I", data[pos:pos + 4])
        ctype = data[pos + 4:pos + 8]
        cdata = data[pos + 8:pos + 8 + length]
        (crc,) = struct.unpack(">I", data[pos + 8 + length:pos + 12 + length])
        if zlib.crc32(ctype + cdata) & 0xFFFFFFFF != crc:
            fail(f"bad CRC in {ctype}")
        chunks.append((ctype, cdata))
        pos += 12 + length
        if ctype == b"IEND":
            break
    if chunks[-1][0] != b"IEND":
        fail("no IEND")
    return chunks


def check_stored_deflate(zdata):
    if zdata[0] != 0x78 or (zdata[0] * 256 + zdata[1]) % 31 != 0:
        fail("bad zlib header")
    pos = 2
    while True:
        bfinal = zdata[pos] & 1
        btype = (zdata[pos] >> 1) & 0b11
        if btype != 0:
            fail(f"deflate block is not stored (BTYPE={btype})")
        (ln, nlen) = struct.unpack("<HH", zdata[pos + 1:pos + 5])
        if nlen != (~ln) & 0xFFFF:
            fail("stored block NLEN mismatch")
        pos += 5 + ln
        if bfinal:
            break
    # trailing adler32 is validated by zlib.decompress below


def decode_png(path, expect_color, expect_w, expect_h):
    chunks = parse_chunks(open(path, "rb").read())
    types = [c[0] for c in chunks]
    if types[0] != b"IHDR" or types.count(b"IHDR") != 1:
        fail("IHDR must be first and single")
    if types.count(b"IDAT") != 1:
        fail("expected exactly one IDAT")
    w, h, depth, color, comp, filt, inter = struct.unpack(">IIBBBBB", chunks[0][1])
    if (w, h, depth) != (expect_w, expect_h, 8):
        fail(f"bad IHDR dims/depth: {w}x{h} depth={depth}")
    if color != expect_color:
        fail(f"bad color type {color}, expected {expect_color}")
    if (comp, filt, inter) != (0, 0, 0):
        fail("bad compression/filter/interlace")
    raw = zlib.decompress(chunks[1][1])
    check_stored_deflate(chunks[1][1])
    bpp = 4 if color == 6 else 1
    stride = w * bpp
    if len(raw) != h * (stride + 1):
        fail("decompressed size mismatch")
    rows = []
    for y in range(h):
        row = raw[y * (stride + 1):(y + 1) * (stride + 1)]
        if row[0] != 0:
            fail(f"filter type {row[0]} on row {y}, expected 0")
        rows.append(row[1:])
    return b"".join(rows)


def main():
    tmp = sys.argv[1] if len(sys.argv) > 1 else "."
    rgba = decode_png(os.path.join(tmp, "validate_rgba.png"), 6, 32, 24)
    ref = open(os.path.join(tmp, "validate_rgba.rgba"), "rb").read()
    if rgba != ref:
        fail("RGBA pixels mismatch with reference dump")
    gray = decode_png(os.path.join(tmp, "validate_gray.png"), 0, 16, 16)
    gref = open(os.path.join(tmp, "validate_gray.gray"), "rb").read()
    if gray != gref:
        fail("A8 (grayscale) pixels mismatch with reference dump")
    # determinism: byte-identical rewrite
    for name in ("validate_rgba.png", "validate_gray.png"):
        a = open(os.path.join(tmp, name), "rb").read()
        b = open(os.path.join(tmp, name + ".again"), "rb").read()
        if a != b:
            fail(f"{name} is not deterministic")
    print("validate_png: OK (CRC, zlib/adler, stored blocks, pixels, determinism)")


if __name__ == "__main__":
    main()
