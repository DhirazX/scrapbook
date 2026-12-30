#!/usr/bin/env python3
"""Makes scrapbook.icns from ../scrapbook.svg. Needs Pillow and ImageMagick with SVG support.
A Mac icon is a rounded square of 824 in a picture of 1024, with a soft shadow. Small sizes get
thicker lines and less margin, or the drawing would blur away."""
import struct
import subprocess
from io import BytesIO
from pathlib import Path
from PIL import Image, ImageFilter

here = Path(__file__).resolve().parent
svg = (here.parent / "scrapbook.svg").read_text()


def draw(size):
    small = size <= 32
    side = 0.9 if small else 824 / 1024 # how much of the picture the square fills
    text = svg
    line, scale, x, y = (3.1, 3.9, 8, 11) if size <= 16 else (2.6, 3.75, 10, 12) if small else (2, 3.4, 15, 17)
    edge = 4 if small else 1
    for old, new in (('stroke-width="2" stroke-linecap', f'stroke-width="{line}" stroke-linecap'),
                     ("translate(15 17) scale(3.4)", f"translate({x} {y}) scale({scale})"),
                     ('x="5" y="5" width="118" height="118" rx="27"',
                      f'x="{edge / 2}" y="{edge / 2}" width="{128 - edge}" height="{128 - edge}" rx="28.7"'),
                     ('stroke="#e4dccb" stroke-width="2"', f'stroke="{"#d3c8b2" if small else "#e4dccb"}" stroke-width="{edge}"')):
        assert old in text, old
        text = text.replace(old, new)
    big = max(size * 2, 512)
    inner = round(big * side)
    png = subprocess.run(["magick", "-background", "none", "-density", str(96 * inner / 128), "svg:-", "-resize", f"{inner}x{inner}", "png:-"],
                         input=text.encode(), stdout=subprocess.PIPE, check=True).stdout
    square = Image.open(BytesIO(png)).convert("RGBA")
    picture = Image.new("RGBA", (big, big))
    at = (big - inner) // 2
    if not small:
        shade = Image.new("L", (big, big))
        shade.paste(square.getchannel("A").point(lambda a: a * 3 // 10), (at, at + big * 10 // 1024))
        picture.putalpha(shade.filter(ImageFilter.GaussianBlur(big * 10 / 1024)))
    picture.alpha_composite(square, (at, at))
    return picture.resize((size, size), Image.LANCZOS)


# The name each size has in the file; the second of a pair is the same number of points on a sharp screen.
kinds = [("icp4", 16), ("ic11", 32), ("icp5", 32), ("ic12", 64), ("ic07", 128), ("ic13", 256),
         ("ic08", 256), ("ic14", 512), ("ic09", 512), ("ic10", 1024)]
parts = b""
for kind, size in kinds:
    data = BytesIO()
    draw(size).save(data, "PNG", optimize=True)
    parts += kind.encode() + struct.pack(">I", len(data.getvalue()) + 8) + data.getvalue()
(here / "scrapbook.icns").write_bytes(b"icns" + struct.pack(">I", len(parts) + 8) + parts)
