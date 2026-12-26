#!/usr/bin/env python3
"""Options sprites for the port's own settings (AIR DASH, BOSS GAUGE, VOLUME), in the style of the original's.

Reads the converted act/mnu_opti_eng.bac (bac2dc.py, from the owner's ROM) and writes a sprite set of the
same format, sprites/bac/act__mnu_opti_dc: the blank list plate, value box and choice button of the
original with new text. The letters are drawn here after the original's three text styles (list labels
9 px, values 8 px, questions / buttons 12 px); fill, outline and shadow colours are the originals'.

Animations (mn_options.c, DC_*): 0 / 1 AIR DASH row, 2 / 3 BOSS GAUGE row (plain / selected),
4 / 5 value VMU, 6 / 7 value VMU+TV, 8 AIR DASH ON JUMP, 9 BOSS GAUGE (page titles),
10 / 11 button VMU, 12 / 13 button VMU+TV (unlit / lit), 14 / 15 VOLUME row, 16 VOLUME (page title),
17 / 18 MUSIC bar, 19 / 20 SOUND bar (plain / chosen), 21 / 22 one step of a bar (off / on).
"""
import struct

# 9 rows, strokes 1 px (list labels). Lower-case x: a corner in the half tint.
LABEL = {
    "A": "x###x #...# #...# #...# ##### #...# #...# #...# #...#",
    "B": "####x #...# #...# #...# ####x #...# #...# #...# ####x",
    "C": "x###x #...# #.... #.... #.... #.... #.... #...# x###x",
    "D": "###x. #..## #...# #...# #...# #...# #...# #..## ###x.",
    "E": "##### #.... #.... #.... ####. #.... #.... #.... #####",
    "G": "x###x #...# #.... #.... #.### #...# #...# #...# x###x",
    "H": "#...# #...# #...# #...# ##### #...# #...# #...# #...#",
    "I": "# # # # # # # # #",
    "L": "#.... #.... #.... #.... #.... #.... #.... #.... #####",
    "M": "#...# ##.## #x#x# #.#.# #.x.# #...# #...# #...# #...#",
    "N": "#...# ##..# ##..# #x#.# #.#.# #.#x# #..## #..## #...#",
    "O": "x###x #...# #...# #...# #...# #...# #...# #...# x###x",
    "R": "####x #...# #...# #...# ####x #..x. #..#. #...# #...#",
    "S": "x###x #...# #.... #.... x###x ....# ....# #...# x###x",
    "U": "#...# #...# #...# #...# #...# #...# #...# #...# x###x",
    "V": "#...# #...# #...# #...# #...# #...# x#.#x .#.#. ..#..",
}
# 8 rows (values)
VALUE = {
    "V": "#...# #...# #...# #...# #...# x#.#x .#.#. ..#..",
    "M": "#...# #x.x# ##.## #x#x# #.#.# #...# #...# #...#",
    "U": "#..# #..# #..# #..# #..# #..# #..# x##x",
    "T": "##### ..#.. ..#.. ..#.. ..#.. ..#.. ..#.. ..#..",
    "+": "... ... ... .#. ### .#. ... ...",
}
# 12 rows, strokes 2 px (page titles and buttons)
BIG = {
    "A": ".####. ###### ##..## ##..## ##..## ###### ###### ##..## ##..## ##..## ##..## ##..##",
    "B": "#####. ###### ##..## ##..## ##..## #####. #####. ##..## ##..## ##..## ###### #####.",
    "D": "#####. ###### ##..## ##..## ##..## ##..## ##..## ##..## ##..## ##..## ###### #####.",
    "E": "##### ##### ##... ##... ##... ##### ##### ##... ##... ##... ##### #####",
    "G": ".####. ###### ##..## ##.... ##.... ##.### ##.### ##..## ##..## ##..## ###### .####.",
    "H": "##..## ##..## ##..## ##..## ##..## ###### ###### ##..## ##..## ##..## ##..## ##..##",
    "I": "## ## ## ## ## ## ## ## ## ## ## ##",
    "J": "....## ....## ....## ....## ....## ....## ....## ....## ##..## ##..## ###### .####.",
    "L": "##... ##... ##... ##... ##... ##... ##... ##... ##... ##... ##### #####",
    "M": "##...## ##x.x## ###.### ####### ####### ##x#x## ##.#.## ##.#.## ##.x.## ##...## ##...## ##...##",
    "N": "##..## ##..## ###.## ###.## ###### ###### ###### ##.### ##.### ##..## ##..## ##..##",
    "O": ".####. ###### ##..## ##..## ##..## ##..## ##..## ##..## ##..## ##..## ###### .####.",
    "P": "#####. ###### ##..## ##..## ##..## ###### #####. ##.... ##.... ##.... ##.... ##....",
    "R": "#####. ###### ##..## ##..## ##..## ###### #####. ##..## ##..## ##..## ##..## ##..##",
    "S": ".####. ###### ##..## ##.... ###... .####. ..#### ....## ##..## ##..## ###### .####.",
    "T": "###### ###### ..##.. ..##.. ..##.. ..##.. ..##.. ..##.. ..##.. ..##.. ..##.. ..##..",
    "U": "##..## ##..## ##..## ##..## ##..## ##..## ##..## ##..## ##..## ##..## ###### .####.",
    "V": "##..## ##..## ##..## ##..## ##..## ##..## ##..## ##..## x####x .####. .####. ..##..",
    "+": "...... ...... ...... ..##.. ..##.. ###### ###### ..##.. ..##.. ...... ...... ......",
}
ENG_ROW, ENG_VALUE, ENG_TITLE, ENG_BUTTON = (5, 6), (17, 18), 23, (50, 51)   # TIME LIMIT, ON, TIME LIMIT, NO
ENG_PLAIN_ROW, ENG_BAR = (7, 8), (28, 29)   # SOUND TEST (no value box), BATTLE PLAY RECORD


def text_mask(font, s, gap, space):
    """{(x, y): '#' or 'x'}, width"""
    out, x = {}, 0
    for c in s:
        if c == " ":
            x += space
            continue
        rows = font[c].split()
        for y, r in enumerate(rows):
            for i, p in enumerate(r):
                if p != ".":
                    out[x + i, y] = p
        x += len(rows[0]) + gap
    return out, x - gap


def load(d):
    b = (d / "frames.bin").read_bytes()
    _, _, np, ni, na, nf, _ = struct.unpack_from("<4sHHHHHH", b, 0)
    pages = [struct.unpack_from("<HH", b, 16 + 4 * i) for i in range(np)]
    px = []
    for i, (w, h) in enumerate(pages):
        px.append(struct.unpack("<%dH" % (w * h), (d / ("atlas%d.argb1555" % i)).read_bytes()[:w * h * 2]))
    p = 16 + 4 * np
    images = [struct.unpack_from("<BBHHHHhhH", b, p + 16 * i) for i in range(ni)]
    p += 16 * ni
    first = [struct.unpack_from("<H", b, p + 12 * i)[0] for i in range(na)]
    p += 12 * na

    def anim(k):
        pg, _, x, y, w, h, ox, oy, _ = images[struct.unpack_from("<H", b, p + 4 * first[k])[0]]
        W = pages[pg][0]
        return [list(px[pg][(y + r) * W + x:(y + r) * W + x + w]) for r in range(h)], ox, oy
    return anim


def mix(a, b):
    return 0x8000 | sum((((a >> s & 31) + (b >> s & 31)) // 2) << s for s in (0, 5, 10))


def draw(rows, mask, x0, y0, fill, half, outline, spread, shadow=None):
    """outline = the 8 neighbours up to `spread` px; shadow = the row under the outline"""
    H, W = len(rows), len(rows[0])
    ol = {(x + dx, y + dy) for (x, y) in mask for dx in range(-spread, spread + 1) for dy in range(-spread, spread + 1)}
    if shadow is not None:
        for x, y in ol:
            if (x, y + 1) not in ol and 0 <= y0 + y + 1 < H and 0 <= x0 + x < W:
                rows[y0 + y + 1][x0 + x] = shadow
    if outline is not None:
        for x, y in ol:
            if 0 <= y0 + y < H and 0 <= x0 + x < W:
                rows[y0 + y][x0 + x] = outline
    for (x, y), p in mask.items():
        rows[y0 + y][x0 + x] = fill if p == "#" else half


def make_images(anim):
    out = []
    # list rows: the TIME LIMIT plate (with its value box) without its text. The strip behind the text keeps
    # its columns' dither: two clean rows above the text, repeated
    def row(name, plates):
        for k, t in zip(plates, ENG_ROW):
            text = anim(t)[0]
            rows, ox, oy = anim(k)
            fill, outline, shadow = text[6][9], text[5][9], text[16][11]   # the T of TIME LIMIT
            for y in range(5, 17):
                for x in range(8, 104):
                    rows[y][x] = rows[4 if y % 2 == 0 else 17][x]
            m, _ = text_mask(LABEL, name, 1, 4)
            draw(rows, m, 9, 6, fill, mix(fill, outline), outline, 1, shadow)
            out.append((rows, ox, oy))
    row("AIR DASH", ENG_ROW)
    row("BOSS GAUGE", ENG_ROW)
    # values in the box: centred on x 24 of the value sprites
    for name in ("VMU", "VMU+TV"):
        for k in ENG_VALUE:
            src, ox, oy = anim(k)
            outline, inner = src[1][0], max({c for r in src for c in r if c & 0x8000} - {src[1][0]},
                                             key=lambda c: (c & 31) + (c >> 5 & 31) + (c >> 10 & 31))
            m, w = text_mask(VALUE, name, 1, 3)
            rows = [[0] * (w + 2) for _ in range(10)]
            draw(rows, m, 1, 1, inner, mix(inner, outline), outline, 1)
            out.append((rows, -(24 - (w + 2) // 2), oy))
    # page titles: plain white
    src, ox, oy = anim(ENG_TITLE)

    def title(name):
        m, w = text_mask(BIG, name, 2, 5)
        rows = [[0] * w for _ in range(12)]
        draw(rows, m, 0, 0, src[0][0], mix(src[0][0], 0x8000 | 12 << 10 | 22 << 5 | 12), None, 0)
        out.append((rows, -(104 - w // 2), oy))
    title("AIR DASH ON JUMP")
    title("BOSS GAUGE")
    # choice buttons: NO without its text (each row's own colours from beside the text)
    for name in ("VMU", "VMU+TV"):
        for k in ENG_BUTTON:
            rows, ox, oy = anim(k)
            H = len(rows)
            text = button_colors(rows)
            for y in range(6, 23):
                for x in range(28, 60):
                    rows[y][x] = rows[y][62 + (x & 1)]
            m, w = text_mask(BIG, name, 2, 5)
            draw(rows, m, (len(rows[0]) - w) // 2, 8, text[0], mix(*text), text[1], 2)
            out.append((rows, ox, oy))
    # VOLUME: the row, the title, two bars on the blue plates of PLAYER DATA and the bars' steps
    row("VOLUME", ENG_PLAIN_ROW)
    title("VOLUME")
    for name in ("MUSIC", "SOUND"):
        for k in ENG_BAR:
            rows, ox, oy = anim(k)
            fill, outline = rows[4][17], rows[4][16]   # the B of BATTLE
            for y in range(3, 14):
                for x in range(8, 130):
                    rows[y][x] = rows[y][6 + (x & 1)]
            m, _ = text_mask(LABEL, name, 1, 4)
            draw(rows, m, 10, 4, fill, mix(fill, outline), outline, 1)
            out.append((rows, ox, oy))
    for on in (0, 1):
        rows = [[outline] * 7 for _ in range(11)]
        for y in range(1, 10):
            for x in range(1, 6):
                rows[y][x] = fill if on else mix(anim(ENG_BAR[1])[0][8][6], outline)
        out.append((rows, 0, 0))
    return out


def button_colors(rows):
    """fill, outline of the NO text: the N's first stroke and the pixel left of it"""
    y = 14
    clean = {rows[y][62], rows[y][63]}
    x = next(i for i in range(26, 60) if rows[y][i] not in clean)
    outline = rows[y][x]
    fill = next(c for c in rows[y][x:60] if c != outline and c not in clean)
    return fill, outline


def write(d, images, W=256, H=512):
    d.mkdir(parents=True, exist_ok=True)
    px = [0] * (W * H)
    fb = struct.pack("<4sHHHHHH", b"DSPR", 1, 1, len(images), len(images), len(images), 0) + struct.pack("<HH", W, H)
    x = y = 1
    shelf = 0
    for rows, ox, oy in images:
        w, h = len(rows[0]), len(rows)
        if x + w + 1 > W:
            x, y, shelf = 1, y + shelf + 1, 0
        if y + h > H:
            raise SystemExit("optart: atlas full")
        for r in range(h):
            px[(y + r) * W + x:(y + r) * W + x + w] = rows[r]
        fb += struct.pack("<BBHHHHhhH", 0, 0, x, y, w, h, ox, oy, 0)
        x += w + 1
        shelf = max(shelf, h)
    for i in range(len(images)):
        fb += struct.pack("<HHhhBBH", i, 1, 0, -1, 0, 0, 0)
    for i in range(len(images)):
        fb += struct.pack("<HH", i, 1)
    (d / "frames.bin").write_bytes(fb)
    (d / "atlas0.argb1555").write_bytes(struct.pack("<%dH" % len(px), *px))


def convert(sprites):
    """sprites: the bac2dc.py output (build/dreamcast/sprites/bac)"""
    images = make_images(load(sprites / "act__mnu_opti_eng"))
    write(sprites / "act__mnu_opti_dc", images)
    return images
