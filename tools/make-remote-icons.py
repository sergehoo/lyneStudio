#!/usr/bin/env python3
"""Génère les icônes PNG de Lyne Remote (apps/remote/public/icons).

Dessin original, identique à icon.svg : un « L » bleu et un point rouge sur
fond sombre. Aucune dépendance : le PNG est écrit avec la bibliothèque
standard (zlib). Lancer depuis la racine du dépôt :

    python3 tools/make-remote-icons.py
"""

import math
import struct
import zlib
from pathlib import Path

BACKGROUND = (0x14, 0x16, 0x1A)
BLUE = (0x3D, 0x8B, 0xFD)
RED = (0xE8, 0x25, 0x4F)

# Géométrie sur une grille de 512, comme icon.svg.
STROKE_HALF = 28.0
SEGMENTS = [((176.0, 136.0), (176.0, 376.0)), ((176.0, 376.0), (336.0, 376.0))]
DOT_CENTER = (336.0, 176.0)
DOT_RADIUS = 44.0


def distance_to_segment(px, py, a, b):
    ax, ay = a
    bx, by = b
    dx, dy = bx - ax, by - ay
    length_squared = dx * dx + dy * dy
    t = 0.0 if length_squared == 0 else max(0.0, min(1.0, ((px - ax) * dx + (py - ay) * dy) / length_squared))
    return math.hypot(px - (ax + t * dx), py - (ay + t * dy))


def coverage(distance, radius, pixel):
    """Part du pixel couverte par une forme de rayon donné (lissage des bords)."""
    return max(0.0, min(1.0, (radius - distance) / pixel + 0.5))


def blend(base, color, amount):
    return tuple(round(base[i] + (color[i] - base[i]) * amount) for i in range(3))


def render(size):
    scale = 512.0 / size
    rows = []
    for y in range(size):
        row = bytearray([0])  # filtre PNG « aucun »
        for x in range(size):
            px, py = (x + 0.5) * scale, (y + 0.5) * scale
            color = BACKGROUND
            stroke = min(distance_to_segment(px, py, a, b) for a, b in SEGMENTS)
            color = blend(color, BLUE, coverage(stroke, STROKE_HALF, scale))
            dot = math.hypot(px - DOT_CENTER[0], py - DOT_CENTER[1])
            color = blend(color, RED, coverage(dot, DOT_RADIUS, scale))
            row.extend(color)
        rows.append(bytes(row))
    return b"".join(rows)


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)


def write_png(path, size):
    header = struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)  # 8 bits, RVB
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(render(size), 9)) + chunk(b"IEND", b"")
    path.write_bytes(data)
    print(f"{path} ({size}×{size}, {len(data)} octets)")


def main():
    target = Path(__file__).resolve().parent.parent / "apps" / "remote" / "public" / "icons"
    target.mkdir(parents=True, exist_ok=True)
    write_png(target / "icon-192.png", 192)
    write_png(target / "icon-512.png", 512)
    write_png(target / "apple-touch-icon.png", 180)


if __name__ == "__main__":
    main()
