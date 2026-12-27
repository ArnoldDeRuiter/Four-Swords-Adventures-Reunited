#!/usr/bin/env python3
"""Draws the 3DS app's own pictures: icon.png, the banner for the HOME Menu (in banner.bin) and the title (title.bin). Only needed after
changing them:   handheld/draw-art.py <Cinzel.ttf> [picture to look at]
The font is Cinzel by Natanael Gama, from fonts.google.com. banner.bin is an empty banner that bannertool made, not packed, so that a
picture can be put into it."""
import pathlib, struct, sys
from PIL import Image, ImageDraw, ImageFont

HERE = pathlib.Path(__file__).resolve().parent
LINKS = [(76, 190, 88), (226, 74, 62), (74, 134, 240), (168, 92, 214)]
GREEN, DEEP, GOLD, CREAM = (30, 74, 50), (12, 34, 26), (214, 176, 92), (248, 240, 214)
BIG = 8  # Drawn so many times as large, for smooth edges
up = lambda *v: tuple(round(k * BIG) for k in v)


def mixed(a, b, part):
    return tuple(round(x + (y - x) * part) for x, y in zip(a, b))


def ground(size):
    """Green, a little lighter in the middle."""
    small = Image.new('RGB', (64, 64))
    small.putdata([mixed(GREEN, DEEP, min(1, ((x - 31.5) ** 2 + (y - 26) ** 2) ** 0.5 / 44)) for y in range(64) for x in range(64)])
    return small.resize(size, Image.BICUBIC).convert('RGBA')


def gem(draw, x, y, r, color):
    """A tall stone with six sides, r from its middle to its point, with light from the upper left."""
    x, y, r = x * BIG, y * BIG, r * BIG
    corners = [(0, -1), (0.56, -0.52), (0.56, 0.52), (0, 1), (-0.56, 0.52), (-0.56, -0.52)]
    out, in_ = [(x + a * r, y + b * r) for a, b in corners], [(x + a * r * 0.52, y + b * r * 0.6) for a, b in corners]
    light, dark = (255, 255, 255), (0, 0, 0)
    shades = [mixed(color, light, 0.3), mixed(color, dark, 0.18), mixed(color, dark, 0.42), mixed(color, dark, 0.28), mixed(color, light, 0.18), mixed(color, light, 0.55)]
    for k in range(6):
        draw.polygon([out[k], out[(k + 1) % 6], in_[(k + 1) % 6], in_[k]], shades[k])
    draw.polygon(in_, color)


def words(draw, x, y, text, size, color, apart=0.0, weight=700):
    """Around x, with y as the middle of the capitals. Apart: more room between letters, as a part of their size."""
    font = ImageFont.truetype(sys.argv[1], round(size * BIG))
    try:
        font.set_variation_by_axes([weight])
    except OSError:
        pass
    widths = [font.getlength(c) + apart * size * BIG for c in text]
    at, top = x * BIG - (sum(widths) - apart * size * BIG) / 2, font.getbbox('H', anchor='ls')[1]
    for c, w in zip(text, widths):
        draw.text((at, y * BIG - top / 2), c, color, font, 'ls')
        at += w


def row(draw, x, y, wide, r, gap):
    """Everyone's gem, between two thin lines."""
    for k, color in enumerate(LINKS):
        gem(draw, x + (k - 1.5) * gap, y, r, color)
    end = 1.5 * gap + r * 0.56 + gap * 0.55
    for side in (-1, 1):
        a, b = sorted((x + side * end, x + side * wide / 2))
        draw.rectangle(up(a, y - 0.5, b, y + 0.5), GOLD)


# The icon
icon = ground(up(48, 48))
draw = ImageDraw.Draw(icon)
draw.rectangle(up(2, 2, 46, 46), None, GOLD, BIG)
for k, color in enumerate(LINKS):
    gem(draw, 24 + (k % 2 - 0.5) * 15, 24 + (k // 2 - 0.5) * 19.4, 9.4, color)
icon = icon.resize((48, 48), Image.LANCZOS).convert('RGB')
icon.save(HERE / 'icon.png')

# The title, for the upper screen
title = ground(up(400, 240))
draw = ImageDraw.Draw(title)
draw.rectangle(up(8, 8, 392, 232), None, GOLD, BIG)
words(draw, 200, 72, 'FOUR SWORDS', 43, CREAM, 0.03)
words(draw, 200, 113, 'ADVENTURES', 27, CREAM, 0.17, 600)
row(draw, 200, 150, 320, 12, 21)
words(draw, 200, 187, 'COMPANION', 18, GOLD, 0.3, 600)
title = title.resize((400, 240), Image.LANCZOS).convert('RGB')
def short(x, y):
    """In 16 bits. What gets lost by that is spread over the dots nearby, or the green would have bands."""
    part = ([0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5][y % 4 * 4 + x % 4] + 0.5) / 16
    r, g, b = (min(most, int(v * most / 255 + part)) for v, most in zip(title.getpixel((x, y)), (31, 63, 31)))
    return r << 11 | g << 5 | b


# The screen is turned on its side: it goes up each column, from the left one to the right one
(HERE / 'title.bin').write_bytes(b''.join(struct.pack('<H', short(x, 239 - y)) for x in range(400) for y in range(240)))

# The banner: a plate. In one green, as it only has 16 steps of each color
banner = Image.new('RGBA', up(256, 128))
draw = ImageDraw.Draw(banner)
draw.rounded_rectangle(up(2, 6, 254, 122), 7 * BIG, (17, 51, 34))
draw.rounded_rectangle(up(5, 9, 251, 119), 5 * BIG, None, GOLD, BIG)
words(draw, 128, 35, 'FOUR SWORDS', 28, CREAM, 0.02)
words(draw, 128, 59, 'ADVENTURES', 17, CREAM, 0.17)
row(draw, 128, 80, 208, 8.5, 15)
words(draw, 128, 102, 'COMPANION', 13, GOLD, 0.26)
banner = banner.resize((256, 128), Image.LANCZOS)
data = bytearray((HERE / 'banner.bin').read_bytes())
start = struct.unpack_from('<I', data, 8)[0] + 4
assert data[start - 4:start] == b'\x11\x80\x15\x01'
shown = Image.new('RGBA', (256, 128))
for i in range(256 * 128):
    # Squares of 8 by 8 dots, made of squares of 4, 2 and 1 themselves
    n = i & 63
    x = i // 64 % 32 * 8 + (n & 1 | n >> 1 & 2 | n >> 2 & 4)
    y = i // 64 // 32 * 8 + (n >> 1 & 1 | n >> 2 & 2 | n >> 3 & 4)
    r, g, b, a = (round(v / 17) for v in banner.getpixel((x, y)))
    shown.putpixel((x, y), (r * 17, g * 17, b * 17, a * 17))
    for k, byte in enumerate((b << 4 | a, r << 4 | g)):
        to = 0x1580 + i * 2 + k
        data[start + to + to // 8 + 1] = byte  # The model has another byte before each eight
(HERE / 'banner.bin').write_bytes(data)

if len(sys.argv) > 2:  # All of them, twice as large, as the 3DS has them
    both = Image.new('RGB', (1360, 500), (226, 230, 236))
    both.paste(title.resize((800, 480), Image.BICUBIC), (10, 10))
    both.paste(shown.resize((512, 256), Image.BICUBIC), (828, 10), shown.resize((512, 256), Image.BICUBIC))
    both.paste(icon.resize((192, 192), Image.BICUBIC), (840, 290))
    both.paste(icon, (1060, 300))
    both.paste(icon.resize((24, 24), Image.LANCZOS), (1130, 312))
    both.save(sys.argv[2])
