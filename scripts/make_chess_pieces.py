#!/usr/bin/env python3
"""Writes apps/chess/pieces/<color><piece>.bmp: the 12 chess piece glyphs
(1-bit, 54x54, white background), for apps/chess to draw with x4_image2.

Renders the Unicode chess symbols U+2654..U+265F from DejaVu Sans, 4x
supersampled then thresholded, same technique as make_icons.py. A white
piece is drawn with the *outline* glyph (U+2654..U+2659, "White Chess King"
etc: a black stroke around a hollow/white interior) directly in black on
the already-white canvas -- which is exactly "fill the solid glyph white,
then stroke the outline glyph in black on top", since filling white onto a
white background is a no-op. A black piece is the *solid* glyph
(U+265A..U+265F) filled black.

DejaVu Sans (the Vera/DejaVu licence: public domain plus a Bitstream-style
permissive licence, free to embed and redistribute --
https://dejavu-fonts.github.io/License.html) is already on the x4dev build
container; elsewhere, `apt-get install fonts-dejavu-core` or
`pip install dejavu-fonts-ttf`. Needs Pillow. Run after changing the design;
the BMPs are committed.
"""
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SIZE, S = 54, 4  # final px, supersample factor
APP = Path(__file__).resolve().parents[1] / "apps/chess/pieces"
FONT_CANDIDATES = [
    "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/dejavu/DejaVuSans.ttf",
    "/usr/share/fonts/truetype/ttf-dejavu/DejaVuSans.ttf",
    "/System/Library/Fonts/Supplemental/DejaVuSans.ttf",
]
# Unicode chess symbols: outline (conventionally "white") and solid ("black").
OUTLINE = {"K": 0x2654, "Q": 0x2655, "R": 0x2656, "B": 0x2657, "N": 0x2658, "P": 0x2659}
SOLID = {"K": 0x265A, "Q": 0x265B, "R": 0x265C, "B": 0x265D, "N": 0x265E, "P": 0x265F}


def find_font() -> str:
    for p in FONT_CANDIDATES:
        if Path(p).exists():
            return p
    raise SystemExit("DejaVu Sans not found (apt-get install fonts-dejavu-core)")


def make_piece(font: str, letter: str, white: bool) -> Image.Image:
    ch = OUTLINE[letter] if white else SOLID[letter]
    im = Image.new("L", (SIZE * S, SIZE * S), 255)
    d = ImageDraw.Draw(im)
    f = ImageFont.truetype(font, int(SIZE * S * 0.9))
    d.text((SIZE * S // 2, SIZE * S // 2), chr(ch), font=f, fill=0, anchor="mm")
    im = im.resize((SIZE, SIZE), Image.LANCZOS).point(lambda v: 255 if v >= 140 else 0)
    return im.convert("1")


def main() -> None:
    font = find_font()
    APP.mkdir(parents=True, exist_ok=True)
    for color, white in (("w", True), ("b", False)):
        for letter in "KQRBNP":
            path = APP / f"{color}{letter}.bmp"
            make_piece(font, letter, white).save(path)
            print("wrote", path)


if __name__ == "__main__":
    main()
