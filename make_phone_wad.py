"""Builds assets/doom/freedoom1-phone.wad for Phone mode (debug builds only; doom/README.md "Phone mode").

PrBoom needs its own engine data lumps by name at startup (colour tables, ANIMATED/SWITCHES, WATERMAP, HUD font,
menu parts). Freedoom has none of them; the badge's doom1-cut.wad has prboom.wad merged in. The output is every
Freedoom 0.13.0 lump, then exactly the PRBOOM lumps below copied by name and in order from doom1-cut.wad. Nothing
else is taken from doom1-cut.wad: the rest of it is id Software's shareware data and must never ship.

  python -I make_phone_wad.py <freedoom-0.13.0.zip | freedoom1.wad> <doom1-cut.wad> <out.wad>
"""
import hashlib
import struct
import sys
import zipfile

FREEDOOM_SHA256 = "7323bcc168c5a45ff10749b339960e98314740a734c30d4b9f3337001f9e703d"  # Freedoom 0.13.0 freedoom1.wad
PRBOOM = (["SWITCHES", "ANIMATED"]
          + ["CR" + c for c in "BRICK TAN GRAY GREEN BROWN GOLD RED BLUE BLUE2 ORANGE YELLOW".split()]
          + ["C_START", "WATERMAP", "C_END"]
          + ["DIG" + c for c in "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ"] + ["DIG45", "DIG47", "DIG58", "DIG91", "DIG93"]
          + ["STBR%d" % n for n in range(123, 128)]
          + ["BOX" + a + b for a in "UCL" for b in "LCR"]
          + ["M_BUTT1", "M_BUTT2", "M_COLORS", "M_PALNO", "M_PALSEL", "M_VBOX"])


def lumps(data):
    ident, n, off = struct.unpack_from("<4sii", data, 0)
    assert ident == b"IWAD", ident
    out = []
    for i in range(n):
        pos, size, name = struct.unpack_from("<ii8s", data, off + 16 * i)
        out.append((name.rstrip(b"\0").decode("ascii"), data[pos:pos + size]))
    return out


def main(freedoom_path, cut_path, out_path):
    if freedoom_path.lower().endswith(".zip"):
        freedoom = zipfile.ZipFile(freedoom_path).read("freedoom-0.13.0/freedoom1.wad")
    else:
        freedoom = open(freedoom_path, "rb").read()
    assert hashlib.sha256(freedoom).hexdigest() == FREEDOOM_SHA256, "not Freedoom 0.13.0 freedoom1.wad"
    base = lumps(freedoom)
    names = {n for n, _ in base}
    cut_list = lumps(open(cut_path, "rb").read())
    cut = dict(cut_list)
    assert len(PRBOOM) == 77 and not names & set(PRBOOM), "Freedoom already has one of these lumps"
    wrong = [n for n in PRBOOM if sum(m == n for m, _ in cut_list) != 1]
    assert not wrong, "missing or repeated in doom1-cut.wad: %s" % wrong
    merged = base + [(n, cut[n]) for n in PRBOOM]

    body, directory = bytearray(), bytearray()
    for name, data in merged:
        body += b"\0" * (-len(body) % 4)  # lumps 4-byte aligned in the mmap
        directory += struct.pack("<ii8s", 12 + len(body), len(data), name.encode("ascii"))
        body += data
    body += b"\0" * (-len(body) % 4)
    wad = struct.pack("<4sii", b"IWAD", len(merged), 12 + len(body)) + body + directory

    # Self-check: reads back as an IWAD with every lump intact and in order.
    assert lumps(wad) == merged
    open(out_path, "wb").write(wad)
    print("%s: %d lumps (%d Freedoom + %d PrBoom), %d bytes, sha256 %s"
          % (out_path, len(merged), len(base), len(PRBOOM), len(wad), hashlib.sha256(wad).hexdigest()))


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
