#!/usr/bin/env python3
"""Pack srw64-recomp's English text and three pixel fonts for the 3DS port.

usage: build_english.py UPSTREAM_CHECKOUT FONT_DIR OUT.bin
FONT_DIR holds 12px/ 10px/ 8px/ with Fusion Pixel's proportional latin BDFs (OFL).

english.bin, big-endian:
  "SRWE" u32 version=2, u32 id_count, u32 index_at, u32 ui_at, u32 ui_size, u32 names_at, u32 names_size, u32 fonts_at, u32 fonts_size
  index:  id_count x u32: 0 none, else kind<<28 | file offset (kind 1 label, 2 dialogue, 3 choice)
  text:   bytes ending 0: 0x0A line, 0x0C page, 0x01-0x09 a name (guest codes 0x124..0x12C),
          0x0E a b the ROM glyph (a & 0x3F) << 6 | (b & 0x3F), 0x20-0x7E ASCII, 0x80.. EXTRA below
  names:  records { u8 field, u8 n, n x u16 stored ROM glyphs, text 0 }, field 0 nick 1 full 2 name 3 surname 4 unit, 0xFF ends
  fonts:  3 x (u8 height, u8 ascent, u8 count, u8 0, count x { u8 advance, 16 x u16 rows, bit 15 = left })
"""
import collections, csv, glob, json, re, struct, sys
from pathlib import Path

EXTRA = "’“”…é×～・→%±−"            # 0x80 up
ALIAS = {"'": "’", "‘": "’", "—": "-", "–": "-", "ー": "-", "~": "～", "\u00a0": " "}
NAMES = ("HeroNick", "HeroFull", "HeroName", "HeroSurname", "PartnerNick", "PartnerFull", "PartnerName", "PartnerSurname", "HeroMech")
CHARS = [chr(c) for c in range(0x20, 0x7F)] + list(EXTRA)
ICON = {"格": 244, "射": 243, "P": 241, "B": 242, "MAP": 575}
missing = collections.Counter()
# Choices wider than the game's choice window, said shorter.
SHORTER = {
    "It’s impossible. In the end, it’s just a pipe dream": "Impossible. It’s just a pipe dream",
    "It’d be nice if it really could come true": "It’d be nice if it came true",
    "It’d be nice if it really could happen, but...": "It’d be nice if it could, but...",
    "I’m sorry, but I don’t think it can happen...": "Sorry, I don’t think it can...",
    "I do think it’s a wonderful thing, but...": "It’s a wonderful idea, but...",
    "I hope they can pull through somehow, but...": "I hope they pull through, but...",
    "If only there were something we could do to help": "If only we could help",
    "If only there were something we could do for them": "If only we could help them",
    "If only there were something we could do...": "If only we could do something...",
    "As long as you’re the enemy, there’s nothing to do but fight": "You’re the enemy, so we must fight",
    "I don’t have time to play along with your nonsense": "I’ve no time for your nonsense",
}


def rom_glyph(g): return bytes((0x0E, 0x40 | g >> 6, 0x40 | g & 0x3F))


def encode(s, glyphs):
    out, i = b"", 0
    while i < len(s):
        m = re.match(r"\{(\w+)\}|<G:([0-9A-F]{4})>|\{G:([0-9A-F]{4})\}|<BR>", s[i:])
        if m:
            i += m.end()
            if m[0] == "<BR>": out += b"\n"
            elif m[1]: out += bytes((1 + NAMES.index(m[1]),))
            else: out += rom_glyph(int(m[2] or m[3], 16))
            continue
        c = ALIAS.get(s[i], s[i]); i += 1
        if " " <= c <= "~": out += c.encode()
        elif c in EXTRA: out += bytes((0x80 + EXTRA.index(c),))
        elif c in glyphs: out += rom_glyph(glyphs[c])
        else: missing[c] += 1; out += b"?"
    return out


def parse(files):
    out, cur = {}, None
    for f in files:
        for l in open(f, encoding="utf-8"):
            l = l.rstrip("\r\n")
            m = re.match(r"@(\d+)(?:\s|$)", l)
            if m: cur = out[int(m[1])] = {"pages": [[]], "options": []}; continue
            if l.startswith("@"): cur = None; continue
            if cur is None or not l.strip() or l[0] in "#>": continue
            if l == "---": cur["pages"].append([]); continue
            if l.startswith("* "): cur["options"].append(l[2:].strip()); continue
            cur["pages"][-1].append(l[1:] if l[0] == "\\" else l)
    return out


def bdf(path):
    asc, chars, cur, rows = 0, {}, None, None
    for l in open(path, encoding="utf-8"):
        p = l.split()
        if not p: continue
        if p[0] == "FONT_ASCENT": asc = int(p[1])
        elif p[0] == "ENCODING": cur = {"code": int(p[1])}
        elif p[0] == "DWIDTH": cur["adv"] = int(p[1])
        elif p[0] == "BBX": cur["bbx"] = tuple(map(int, p[1:5]))
        elif p[0] == "BITMAP": rows = []
        elif p[0] == "ENDCHAR": cur["rows"] = rows; chars[cur["code"]] = cur; rows = None
        elif rows is not None: rows.append((int(p[0], 16), len(p[0]) * 4))
    return asc, chars


def font(path, height):
    asc, chars = bdf(path); body = b""
    for c in CHARS:
        g = chars.get(ord(c)) or chars.get(ord({"−": "-", "～": "~", "・": "·"}.get(c, "?")))
        w, h, x, y = g["bbx"]; cells = [0] * 16
        for r, (bits, n) in enumerate(g["rows"]):
            row = asc - (y + h) + r
            if 0 <= row < 16: cells[row] |= ((bits << 16) >> n if n < 16 else bits >> (n - 16)) >> max(x, 0) & 0xFFFF
        body += struct.pack(">B16H", g["adv"], *cells)
    return struct.pack(">BBBB", height, asc, len(CHARS), 0) + body


def main():
    root, fonts, out = map(Path, sys.argv[1:4])
    half, wide = {}, {}
    for r in csv.DictReader(open(root / "reference/original-glyph-map.csv", encoding="utf-8-sig")):
        if r["char"]: (half if r["form"] == "half" else wide).setdefault(r["char"], int(r["glyph_id"], 0))
    glyphs = {**wide, **half}
    rec = {}
    for kind in ("story", "battle"):
        for i, e in parse(sorted(glob.glob(str(root / f"content/dialogue/en/{kind}/*.txt")))).items():
            if e["options"]: rec[i] = (3, b"\n".join(encode(SHORTER.get(o, o), glyphs) for o in e["options"]))
            else: rec[i] = (2, b"\f".join(b"\n".join(encode(l, glyphs) for l in p) for p in e["pages"]))
    terms = {int(e["key"][9:]): e["target"].replace("<END>", "") for e in
             json.load(open(root / "content/locales/en.json", encoding="utf-8"))["entries"] if e["key"].startswith("base:t00_")}
    for i, t in terms.items():
        if i in rec: continue
        pre = post = b""
        if 2699 <= i <= 4027 and terms.get(i - 1329) and terms[i - 1329] in t:
            a, z = t.split(terms[i - 1329], 1)
            m = re.fullmatch(r"([PB]*)(MAP)?", z)
            if a in ("", "格", "射") and m:
                pre = rom_glyph(ICON[a]) if a else b""
                post = b"".join(rom_glyph(ICON[c]) for c in m[1]) + (rom_glyph(ICON["MAP"]) if m[2] else b"")
                t = terms[i - 1329]
        rec[i] = (1, pre + encode(t, glyphs) + post)
    # The names a new game stores (Japanese ROM glyphs) and how they read in English.
    people = [("ブラッド", "ブラッド・スカイウィンド", "Brad", "Brad Skywind"), ("カーツ", "カーツ・フォルネウス", "Kurtz", "Kurtz Forneus"),
              ("マナミ", "マナミ・ハミル", "Manami", "Manami Hamill"), ("アイシャ", "アイシャ・リッジモンド", "Aisha", "Aisha Ridgemond"),
              ("アーク", "アークライト・ブルー", "Ark", "Arklight Blue"), ("エルリッヒ", "エルリッヒ・シュターゼン", "Ehrlich", "Ehrlich Stasen"),
              ("セレイン", "セレイン・メネス", "Selain", "Selain Meneth"), ("リッシュ", "リッシュ・グリスウェル", "Rish", "Rish Griswell")]
    names = b""
    def name(field, jp, en):
        nonlocal names
        names += struct.pack(f">BB{len(jp)}H", field, len(jp), *(half[c] for c in jp)) + encode(en, glyphs) + b"\0"
    for nick, full, en, enfull in people:
        name(0, nick, en); name(1, full, enfull)
        for f, a, b in zip((2, 3), full.split("・"), enfull.split(" ")): name(f, a, b)
    name(4, "マーチウィンド", "March Wind"); names += b"\xff"
    count = max(rec) + 1
    index_at = 40; ui_at = index_at + 4 * count
    ui, text, index = bytearray(), bytearray(), [0] * count
    ui_size = sum(len(t) + 1 for k, t in rec.values() if k == 1)
    for i, (k, t) in sorted(rec.items()):
        assert b"\0" not in t, i
        if k == 1: index[i] = k << 28 | (ui_at + len(ui)); ui += t + b"\0"
        else: index[i] = k << 28 | (ui_at + ui_size + len(text)); text += t + b"\0"
    fb = b"".join(font(next((fonts / d).glob("*-latin.bdf")), h) for d, h in (("12px", 12), ("10px", 10), ("8px", 8)))
    names_at = ui_at + ui_size + len(text); fonts_at = names_at + len(names)
    out.write_bytes(struct.pack(">4s9I", b"SRWE", 2, count, index_at, ui_at, ui_size, names_at, len(names), fonts_at, len(fb))
                    + struct.pack(f">{count}I", *index) + ui + text + names + fb)
    print(len(rec), "records;", out.stat().st_size, "bytes; menu text", ui_size, "; longest", max(len(t) for _, t in rec.values()), "; no glyph:", dict(missing))


main()
