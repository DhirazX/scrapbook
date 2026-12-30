#!/usr/bin/env python3
"""Makes scrapbook.ico from ../scrapbook.svg. Needs Pillow and ImageMagick with SVG support.
Small sizes get thicker lines and less margin, or the drawing would blur away."""
import subprocess
from io import BytesIO
from pathlib import Path
from PIL import Image

here = Path(__file__).resolve().parent
svg = (here.parent / "scrapbook.svg").read_text()


def draw(size):
    text = svg
    if size <= 48:
        line, scale, x, y = (3.1, 3.9, 8, 11) if size <= 24 else (2.6, 3.75, 10, 12)
        for old, new in (('stroke-width="2" stroke-linecap', f'stroke-width="{line}" stroke-linecap'),
                         ("translate(15 17) scale(3.4)", f"translate({x} {y}) scale({scale})"),
                         ('x="5" y="5" width="118" height="118" rx="27"', 'x="2" y="2" width="124" height="124" rx="26"'),
                         ('stroke="#e4dccb" stroke-width="2"', 'stroke="#d3c8b2" stroke-width="4"')):
            assert old in text, old
            text = text.replace(old, new)
    big = size * 8 if size < 256 else 1024
    png = subprocess.run(["magick", "-background", "none", "-density", str(96 * big / 128), "svg:-", "-resize", f"{big}x{big}", "png:-"],
                         input=text.encode(), stdout=subprocess.PIPE, check=True).stdout
    return Image.open(BytesIO(png)).convert("RGBA").resize((size, size), Image.LANCZOS)


sizes = [256, 128, 64, 48, 40, 32, 24, 20, 16]
images = [draw(s) for s in sizes]
images[0].save(here / "scrapbook.ico", sizes=[(s, s) for s in sizes], append_images=images[1:])
