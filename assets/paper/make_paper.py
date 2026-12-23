#!/usr/bin/env python3
"""Makes the grain of the journal's paper: grain.png, written beside this script.

    python3 assets/paper/make_paper.py

Plain Python, no packages; the seed is fixed, so the pixels are always the same.

It is a seamless tile: the tooth of the sheet, lit from the top left, and its fibres.
Nothing in it is broad or stands out, or the eye would find the repeats.

Every pixel is either a see-through dark brown (a shadow) or a see-through white (a
highlight), so it holds no paper colour of its own; src/app/paperimage.cpp lays it over
Theme.paper, whatever the theme. It is used at a low opacity, and has the full range here
to keep fine steps.
"""
import math
import random
import struct
import zlib
from pathlib import Path

SEED = 1923
SIZE = 512
STEPS = 20  # tones on either side of plain paper; fewer make a smaller file
SHADOW = (44, 24, 0)
LIGHT = (255, 253, 248)


def blur(field, w, h, sigma):
    """Gaussian blur that wraps around, which is what keeps the tile seamless."""
    reach = max(1, math.ceil(sigma * 3))
    kernel = [math.exp(-(i * i) / (2 * sigma * sigma)) for i in range(-reach, reach + 1)]
    total = sum(kernel)
    kernel = [k / total for k in kernel]
    rows = []
    for y in range(h):
        row = field[y * w:(y + 1) * w]
        wide = [row[(i - reach) % w] for i in range(w + 2 * reach)]
        rows.append([sum(map(float.__mul__, kernel, wide[x:x + 2 * reach + 1])) for x in range(w)])
    out = []
    for y in range(h):
        near = [rows[(y + i) % h] for i in range(-reach, reach + 1)]
        out.extend(sum(map(float.__mul__, kernel, column)) for column in zip(*near))
    return out


def noise(rng, w, h, sigma):
    """Soft lumps about `sigma` wide, evened out to a spread of 1."""
    field = blur([rng.random() - 0.5 for _ in range(w * h)], w, h, sigma)
    spread = math.sqrt(sum(v * v for v in field) / len(field))
    return [v / spread for v in field]


def fibres(rng, size, cells):
    """Thin curved strands, spread evenly: one starts somewhere in each cell of a grid."""
    field = [0.0] * (size * size)
    for cell in range(cells * cells):
        x = (cell % cells + rng.random()) * size / cells
        y = (cell // cells + rng.random()) * size / cells
        angle = rng.random() * math.tau
        bend = (rng.random() - 0.5) * 0.07
        length = 16 + 44 * rng.random()
        weight = 0.45 + 0.55 * rng.random()
        steps = int(length * 2)
        for i in range(steps):
            strength = weight * math.sin(math.pi * (i + 0.5) / steps) ** 0.6 * 0.5
            left, top = math.floor(x), math.floor(y)
            fx, fy = x - left, y - top
            for dx, dy, share in ((0, 0, (1 - fx) * (1 - fy)), (1, 0, fx * (1 - fy)),
                                  (0, 1, (1 - fx) * fy), (1, 1, fx * fy)):
                field[(top + dy) % size * size + (left + dx) % size] += strength * share
            x += math.cos(angle) / 2
            y += math.sin(angle) / 2
            angle += bend / 2 + (rng.random() - 0.5) * 0.08
    return field


def grain(rng):
    n = SIZE
    fine, tooth, soft = (noise(rng, n, n, sigma) for sigma in (0.6, 1.1, 2.6))
    dark, pale = (blur(fibres(rng, n, cells), n, n, 0.45) for cells in (19, 21))
    height = [0.5 * a + 0.9 * b + 1.2 * c for a, b, c in zip(tooth, soft, pale)]
    out = []
    for y in range(n):
        above, below = (y - 1) % n * n, (y + 1) % n * n
        for x in range(n):
            i = y * n + x
            slope = height[below + (x + 1) % n] - height[above + (x - 1) % n]
            out.append(0.17 * fine[i] + 0.07 * soft[i] + 0.07 * slope - 0.75 * min(dark[i], 0.5) + 0.6 * pale[i])
    return out


def write(path, w, h, field, steps):
    """A palette PNG: one byte per pixel, with each tone's colour and opacity in the palette."""
    colours, alphas = bytearray(), bytearray()
    for i in range(-steps, steps + 1):
        colours += bytes(SHADOW if i < 0 else LIGHT)
        alphas.append(round(255 * abs(i) / steps))
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        raw += bytes(steps + round(max(-1.0, min(1.0, v)) * steps) for v in field[y * w:(y + 1) * w])

    def chunk(name, data):
        return struct.pack(">I", len(data)) + name + data + struct.pack(">I", zlib.crc32(name + data))

    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 3, 0, 0, 0))
                     + chunk(b"PLTE", bytes(colours)) + chunk(b"tRNS", bytes(alphas))
                     + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))
    spread = math.sqrt(sum(v * v for v in field) / len(field))
    print(f"{path.name}: {path.stat().st_size} bytes, spread {spread:.3f}, "
          f"range {min(field):.2f} to {max(field):.2f}")


if __name__ == "__main__":
    here = Path(__file__).resolve().parent
    write(here / "grain.png", SIZE, SIZE, grain(random.Random(SEED)), STEPS)
