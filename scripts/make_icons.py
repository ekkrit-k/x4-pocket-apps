#!/usr/bin/env python3
"""Writes apps/<id>/icon.bmp: the hub icon of every app, 32x32 1-bit, in the solid style of the
X4 home icons (crosspoint-x4 scripts/personal/home_icons.py): drawn 8x supersampled on a 48-unit
grid, then thresholded. Needs Pillow. Run it after changing a design; the BMPs are committed."""
import math
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SIZE, S = 32, 8
APPS = Path(__file__).resolve().parents[1] / "apps"


def canvas():
    im = Image.new("L", (SIZE * S, SIZE * S), 0)
    return im, ImageDraw.Draw(im), SIZE * S / 48


def finish(im):
    return im.resize((SIZE, SIZE), Image.LANCZOS).point(lambda v: 255 if v >= 128 else 0)


def font(px):
    try:
        return ImageFont.load_default(size=px)
    except TypeError:  # Pillow < 10.1
        return ImageFont.load_default()


def g2048():  # four solid tiles with the corner one knocked out to a "2"
    im, d, u = canvas()
    for x, y in ((3, 3), (25, 3), (3, 25), (25, 25)):
        d.rounded_rectangle([x * u, y * u, (x + 20) * u, (y + 20) * u], 4 * u, fill=255)
    d.text((13 * u, 13 * u), "2", font=font(int(19 * u)), fill=0, anchor="mm")
    d.text((35 * u, 35 * u), "4", font=font(int(19 * u)), fill=0, anchor="mm")
    return finish(im)


def minesweeper():  # a mine: solid disc, four short spikes and a fuse-free knocked-out glint
    im, d, u = canvas()
    c = 24 * u
    for i in range(4):
        a = i * math.pi / 4
        dx, dy = 21 * u * math.cos(a), 21 * u * math.sin(a)
        d.line([(c - dx, c - dy), (c + dx, c + dy)], fill=255, width=int(4 * u))
    d.ellipse([c - 15 * u, c - 15 * u, c + 15 * u, c + 15 * u], fill=255)
    d.ellipse([c - 9 * u, c - 9 * u, c - 1 * u, c - 1 * u], fill=0)
    return finish(im)


def nonogram():  # a 4x4 picross grid: the picture's cells solid, the empty ones outlined
    im, d, u = canvas()
    picture = ("#..#", "####", ".##.", "#..#")
    cell, x0 = 11, 2
    for r, row in enumerate(picture):
        for c, ch in enumerate(row):
            x, y = (x0 + c * cell) * u, (x0 + r * cell) * u
            box = [x + u, y + u, x + (cell - 1) * u, y + (cell - 1) * u]
            if ch == "#":
                d.rectangle(box, fill=255)
            else:
                d.rectangle(box, outline=255, width=int(2 * u))
    return finish(im)


def star(d, cx, cy, r_out, r_in, fill):
    pts = []
    for i in range(10):
        a = -math.pi / 2 + i * math.pi / 5
        r = r_out if i % 2 == 0 else r_in
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    d.polygon(pts, fill=fill)


def tarot():  # an upright card with a star knocked out
    im, d, u = canvas()
    d.rounded_rectangle([10 * u, 2 * u, 38 * u, 46 * u], 4 * u, fill=255)
    star(d, 24 * u, 22 * u, 11 * u, 4.5 * u, 0)
    d.rectangle([15 * u, 37 * u, 33 * u, 40 * u], fill=0)
    return finish(im)


def flashcards():  # two solid stacked cards, a gap knocked out between them, text lines on the front
    im, d, u = canvas()
    d.rounded_rectangle([14 * u, 3 * u, 46 * u, 29 * u], 4 * u, fill=255)
    d.rounded_rectangle([0 * u, 14 * u, 38 * u, 45 * u], 6 * u, fill=0)  # the gap
    d.rounded_rectangle([3 * u, 17 * u, 35 * u, 42 * u], 4 * u, fill=255)
    d.rectangle([9 * u, 25 * u, 29 * u, 29 * u], fill=0)
    d.rectangle([9 * u, 33 * u, 22 * u, 36 * u], fill=0)
    return finish(im)


def stats():  # three solid rising bars on a base line (the home stats icon)
    im, d, u = canvas()
    d.rounded_rectangle([5 * u, 26 * u, 15 * u, 42 * u], 2 * u, fill=255)
    d.rounded_rectangle([19 * u, 16 * u, 29 * u, 42 * u], 2 * u, fill=255)
    d.rounded_rectangle([33 * u, 6 * u, 43 * u, 42 * u], 2 * u, fill=255)
    d.rectangle([3 * u, 43 * u, 45 * u, 46 * u], fill=255)
    return finish(im)


def dashboard():  # a gauge: solid half-disc, a knocked-out needle and hub
    im, d, u = canvas()
    d.pieslice([2 * u, 8 * u, 46 * u, 52 * u], 180, 360, fill=255)
    d.pieslice([10 * u, 16 * u, 38 * u, 44 * u], 180, 360, fill=0)
    d.line([(24 * u, 30 * u), (35 * u, 14 * u)], fill=255, width=int(4 * u))
    d.ellipse([19 * u, 25 * u, 29 * u, 35 * u], fill=255)
    d.rounded_rectangle([2 * u, 36 * u, 46 * u, 44 * u], 3 * u, fill=255)
    return finish(im)


def sudoku():  # a 9x9 grid, heavier lines every three cells, a few solved cells filled solid
    im, d, u = canvas()
    x0, n, cell = 3, 9, 42 / 9
    for i in range(n + 1):
        w = 3 if i % 3 == 0 else 1
        x = (x0 + i * cell) * u
        d.line([(x, x0 * u), (x, (x0 + 42) * u)], fill=255, width=int(w * u))
        d.line([(x0 * u, x), ((x0 + 42) * u, x)], fill=255, width=int(w * u))
    for r, c in ((0, 0), (1, 4), (2, 7), (4, 2), (4, 6), (6, 1), (7, 4), (8, 8)):
        bx, by = (x0 + c * cell) * u, (x0 + r * cell) * u
        d.rectangle([bx + 1.5 * u, by + 1.5 * u, bx + cell * u - 1.5 * u, by + cell * u - 1.5 * u], fill=255)
    return finish(im)


def solitaire():  # a solid card with a knocked-out spade pip, fanned behind a second card
    im, d, u = canvas()
    d.rounded_rectangle([2 * u, 10 * u, 26 * u, 44 * u], 3 * u, fill=255)
    d.rounded_rectangle([18 * u, 4 * u, 46 * u, 38 * u], 3 * u, fill=255)
    cx, cy = 32 * u, 18 * u
    d.polygon([(cx, cy - 7 * u), (cx - 6 * u, cy + 3 * u), (cx + 6 * u, cy + 3 * u)], fill=0)
    d.ellipse([cx - 6 * u, cy - 2 * u, cx, cy + 4 * u], fill=0)
    d.ellipse([cx, cy - 2 * u, cx + 6 * u, cy + 4 * u], fill=0)
    d.rectangle([cx - 1 * u, cy + 2 * u, cx + 1 * u, cy + 8 * u], fill=0)
    return finish(im)


def chess():  # a knight silhouette (head, mane notch, ear) on a solid base, eye knocked out
    im, d, u = canvas()
    pts = [
        (30 * u, 44 * u), (14 * u, 44 * u), (14 * u, 37 * u), (18 * u, 33 * u), (15 * u, 27 * u),
        (18 * u, 19 * u), (23 * u, 12 * u), (30 * u, 9 * u), (37 * u, 13 * u), (31 * u, 16 * u),
        (35 * u, 20 * u), (30 * u, 23 * u), (34 * u, 28 * u), (29 * u, 31 * u), (32 * u, 36 * u),
        (30 * u, 40 * u),
    ]
    d.polygon(pts, fill=255)
    d.ellipse([25 * u, 18 * u, 29 * u, 22 * u], fill=0)
    return finish(im)


def checkers():  # a 4x4 checkerboard with a crowned disc (the king, ฮอส) over it
    im, d, u = canvas()
    n, cell, x0 = 4, 11, 2
    for r in range(n):
        for c in range(n):
            if (r + c) % 2 == 0:
                x, y = (x0 + c * cell) * u, (x0 + r * cell) * u
                d.rectangle([x, y, x + cell * u, y + cell * u], fill=255)
    cx, cy, r = 24 * u, 26 * u, 12 * u
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=255)
    d.rectangle([cx - 7 * u, cy - 1 * u, cx + 7 * u, cy + 4 * u], fill=0)  # crown band, knocked out
    for dx in (-7, -1.5, 4):
        d.rectangle([cx + dx * u, cy - 6 * u, cx + (dx + 3) * u, cy - 1 * u], fill=0)  # crown teeth
    return finish(im)


def chanting():  # a lotus: three solid petals knocked out with vein lines, on a base line
    im, d, u = canvas()
    cx, baseY = 24 * u, 34 * u
    for dx, h, w in ((0, 30 * u, 11 * u), (-13 * u, 24 * u, 10 * u), (13 * u, 24 * u, 10 * u)):
        d.ellipse([cx + dx - w, baseY - h, cx + dx + w, baseY], fill=255)
        d.line([(cx + dx, baseY - h + 3 * u), (cx + dx, baseY - 3 * u)], fill=0, width=int(1.5 * u))
    d.rounded_rectangle([5 * u, baseY, 43 * u, baseY + 5 * u], 2 * u, fill=255)
    return finish(im)


def blackjack():  # a playing card with a diamond pip, like a real card's face
    im, d, u = canvas()
    d.rounded_rectangle([9 * u, 2 * u, 39 * u, 46 * u], 4 * u, fill=255)
    cx, cy = 24 * u, 24 * u
    d.polygon([(cx, cy - 13 * u), (cx + 9 * u, cy), (cx, cy + 13 * u), (cx - 9 * u, cy)], fill=0)
    d.polygon([(13 * u, 7 * u), (15.5 * u, 10 * u), (13 * u, 13 * u), (10.5 * u, 10 * u)], fill=0)
    d.polygon([(35 * u, 35 * u), (37.5 * u, 38 * u), (35 * u, 41 * u), (32.5 * u, 38 * u)], fill=0)
    return finish(im)


def wisdom():  # a speech bubble with two knocked-out quotation marks
    im, d, u = canvas()
    d.rounded_rectangle([4 * u, 4 * u, 44 * u, 34 * u], 8 * u, fill=255)
    d.polygon([(14 * u, 33 * u), (22 * u, 33 * u), (12 * u, 44 * u)], fill=255)
    for cx in (17 * u, 29 * u):
        d.rounded_rectangle([cx - 4 * u, 12 * u, cx + 2 * u, 20 * u], 2 * u, fill=0)
        d.polygon([(cx - 4 * u, 20 * u), (cx - 7 * u, 26 * u), (cx - 1 * u, 20 * u)], fill=0)
    return finish(im)


def dhamma():  # a dharma wheel: a solid ring with eight spokes to a knocked-out hub
    im, d, u = canvas()
    c = 24 * u
    d.ellipse([c - 20 * u, c - 20 * u, c + 20 * u, c + 20 * u], fill=255)
    d.ellipse([c - 14 * u, c - 14 * u, c + 14 * u, c + 14 * u], fill=0)
    for i in range(8):
        a = i * math.pi / 4
        dx, dy = 15 * u * math.cos(a), 15 * u * math.sin(a)
        d.line([(c - dx, c - dy), (c + dx, c + dy)], fill=255, width=int(3 * u))
    d.ellipse([c - 5 * u, c - 5 * u, c + 5 * u, c + 5 * u], fill=255)
    return finish(im)


def bible():  # an open book with a knocked-out spine and a cross on the right page
    im, d, u = canvas()
    d.polygon([(4 * u, 10 * u), (24 * u, 4 * u), (44 * u, 10 * u), (44 * u, 42 * u), (24 * u, 36 * u),
               (4 * u, 42 * u)], fill=255)
    d.line([(24 * u, 4 * u), (24 * u, 36 * u)], fill=0, width=int(2 * u))
    cx, cy = 33 * u, 22 * u
    d.rectangle([cx - 2 * u, cy - 9 * u, cx + 2 * u, cy + 9 * u], fill=0)
    d.rectangle([cx - 7 * u, cy - 3 * u, cx + 7 * u, cy + 3 * u], fill=0)
    return finish(im)


def othello():  # two overlapping discs, one solid and one a ring, echoing the app's own
                # solid-vs-outline convention for its two colours
    im, d, u = canvas()
    d.ellipse([6 * u, 6 * u, 30 * u, 30 * u], fill=255)
    d.ellipse([18 * u, 18 * u, 42 * u, 42 * u], fill=255)
    d.ellipse([23 * u, 23 * u, 37 * u, 37 * u], fill=0)
    return finish(im)


def connect4():  # a slot frame with four discs stacked inside, alternating solid/ring to
                  # show both players, echoing the drop-column mechanic
    im, d, u = canvas()
    d.rounded_rectangle([10 * u, 2 * u, 38 * u, 46 * u], 6 * u, fill=255)
    d.rounded_rectangle([14 * u, 6 * u, 34 * u, 42 * u], 4 * u, fill=0)
    cx = 24 * u
    for i, y in enumerate((11 * u, 20 * u, 29 * u, 38 * u)):
        r = 4 * u
        d.ellipse([cx - r, y - r, cx + r, y + r], fill=255)
        if i % 2:
            d.ellipse([cx - r + 1.5 * u, y - r + 1.5 * u, cx + r - 1.5 * u, y + r - 1.5 * u], fill=0)
    return finish(im)


def pokdeng():  # a playing card with a ten-point star burst knocked out ("เด้ง", the bounce/multiplier)
    im, d, u = canvas()
    d.rounded_rectangle([9 * u, 2 * u, 39 * u, 46 * u], 4 * u, fill=255)
    star(d, 24 * u, 24 * u, 11 * u, 5 * u, 0)
    return finish(im)


def freecell():  # four free cells (solid) above two overlapping cascade cards
    im, d, u = canvas()
    for i in range(4):
        x = (3 + i * 11) * u
        d.rounded_rectangle([x, 4 * u, x + 9 * u, 14 * u], 2 * u, fill=255)
    d.rounded_rectangle([8 * u, 20 * u, 30 * u, 44 * u], 3 * u, fill=255)
    d.rounded_rectangle([18 * u, 24 * u, 40 * u, 44 * u], 3 * u, fill=255)
    return finish(im)


def wordsearch():  # a magnifying glass; two knocked-out-then-refilled specks stand for found letters
    im, d, u = canvas()
    c = 20 * u
    d.ellipse([c - 16 * u, c - 16 * u, c + 16 * u, c + 16 * u], fill=255)
    d.ellipse([c - 10 * u, c - 10 * u, c + 10 * u, c + 10 * u], fill=0)
    for dx, dy in ((-5, -3), (4, 4)):
        d.rectangle([c + dx * u - 2 * u, c + dy * u - 2 * u, c + dx * u + 2 * u, c + dy * u + 2 * u], fill=255)
    ang = math.pi / 4
    d.line([(c + 11 * u * math.cos(ang), c + 11 * u * math.sin(ang)),
            (c + 27 * u * math.cos(ang), c + 27 * u * math.sin(ang))], fill=255, width=int(7 * u))
    return finish(im)


def hangman():  # a gallows (base, pole, beam, rope) and a hanging figure: a ring head, a bar body
    im, d, u = canvas()
    d.rectangle([6 * u, 42 * u, 34 * u, 46 * u], fill=255)
    d.rectangle([10 * u, 10 * u, 14 * u, 46 * u], fill=255)
    d.rectangle([10 * u, 10 * u, 30 * u, 14 * u], fill=255)
    d.rectangle([28 * u, 14 * u, 31 * u, 20 * u], fill=255)
    cx, cy = 29.5 * u, 26 * u
    d.ellipse([cx - 6 * u, cy - 6 * u, cx + 6 * u, cy + 6 * u], fill=255)
    d.ellipse([cx - 3 * u, cy - 3 * u, cx + 3 * u, cy + 3 * u], fill=0)
    d.rectangle([cx - 2 * u, cy + 6 * u, cx + 2 * u, cy + 22 * u], fill=255)
    return finish(im)


def slots():  # a one-armed bandit: a cabinet with a reel window and three reel symbols knocked
              # out, a payline slit, and a lever on the side
    im, d, u = canvas()
    d.rounded_rectangle([3 * u, 6 * u, 40 * u, 44 * u], 5 * u, fill=255)
    d.rectangle([8 * u, 14 * u, 35 * u, 26 * u], fill=0)
    for cx in (14.5 * u, 21.5 * u, 28.5 * u):
        d.ellipse([cx - 3 * u, 17 * u, cx + 3 * u, 23 * u], fill=255)
    d.rectangle([3 * u, 34 * u, 40 * u, 38 * u], fill=0)
    d.rounded_rectangle([40 * u, 10 * u, 43 * u, 30 * u], 1.5 * u, fill=255)
    d.ellipse([38 * u, 3 * u, 45 * u, 10 * u], fill=255)
    return finish(im)


def dice():  # a die showing five pips, for the random-draw app
    im, d, u = canvas()
    d.rounded_rectangle([4 * u, 4 * u, 44 * u, 44 * u], 7 * u, fill=255)
    r = 3.4 * u
    for cx, cy in ((13 * u, 13 * u), (35 * u, 13 * u), (24 * u, 24 * u), (13 * u, 35 * u), (35 * u, 35 * u)):
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=0)
    return finish(im)


def answers():  # a closed book with a knocked-out question mark on the cover, for the
                # Book-of-Answers app
    im, d, u = canvas()
    d.rounded_rectangle([7 * u, 4 * u, 41 * u, 44 * u], 4 * u, fill=255)
    d.line([(24 * u, 4 * u), (24 * u, 44 * u)], fill=0, width=int(1.5 * u))
    cx, topY = 31 * u, 13 * u
    d.arc([cx - 6 * u, topY, cx + 6 * u, topY + 12 * u], start=200, end=70, fill=0, width=int(3 * u))
    d.line([(cx, topY + 10 * u), (cx, topY + 16 * u)], fill=0, width=int(3 * u))
    d.ellipse([cx - 2 * u, topY + 21 * u, cx + 2 * u, topY + 25 * u], fill=0)
    return finish(im)


def sokoban():  # a crate (solid square, knocked-out corner braces) pushed toward a goal dot
    im, d, u = canvas()
    d.rounded_rectangle([5 * u, 5 * u, 35 * u, 35 * u], 3 * u, fill=255)
    d.line([(5 * u, 5 * u), (35 * u, 35 * u)], fill=0, width=int(3 * u))
    d.line([(35 * u, 5 * u), (5 * u, 35 * u)], fill=0, width=int(3 * u))
    d.ellipse([37 * u, 37 * u, 45 * u, 45 * u], fill=255)
    return finish(im)


ICONS = {"2048": g2048, "minesweeper": minesweeper, "nonogram": nonogram, "tarot": tarot, "flashcards": flashcards,
         "stats": stats, "dashboard": dashboard, "sudoku": sudoku, "solitaire": solitaire, "chess": chess,
         "chanting": chanting, "blackjack": blackjack, "wisdom": wisdom, "dhamma": dhamma, "bible": bible,
         "checkers": checkers, "othello": othello, "connect4": connect4, "pokdeng": pokdeng, "freecell": freecell,
         "wordsearch": wordsearch, "hangman": hangman, "slots": slots, "random": dice, "answers": answers,
         "sokoban": sokoban}

if __name__ == "__main__":
    for app, draw in ICONS.items():
        mask = draw()  # white = shape
        icon = Image.eval(mask, lambda v: 255 - v).convert("1")  # black ink on white
        icon.save(APPS / app / "icon.bmp")
        print("wrote", APPS / app / "icon.bmp")
