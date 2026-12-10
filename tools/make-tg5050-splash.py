#!/usr/bin/env python3
"""Generate Retronos TG5050 1280x720 DRM boot splash (TSPY format for splash.c).

Reuses the Retronos emblem and typography from tools/make-tg5050-bootlogo.py
with a subtle 12-frame tri-color dot pulse so p1 bootlogo.bmp and p5 DRM
splash match seamlessly without upstream Zyper artwork."""
import importlib.util
import os
import struct
import sys
import zlib
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
_spec = importlib.util.spec_from_file_location(
    "make_tg5050_bootlogo", ROOT / "tools/make-tg5050-bootlogo.py"
)
bootlogo = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(bootlogo)


def render_base_panel():
    scale = 2
    w, h = 1280 * scale, 720 * scale
    img = bootlogo.make_background(w, h)
    draw = ImageDraw.Draw(img)

    cx, cy = w // 2, h // 2 - int(22 * scale)
    emblem_cx = cx - int(265 * scale)
    bootlogo.draw_retro_handheld(img, emblem_cx, cy, s=1.05 * scale)

    tx = cx - int(140 * scale)
    title_font = ImageFont.truetype(str(ROOT / "res/fonts/title.ttf"), int(88 * scale))
    sub_font = ImageFont.truetype(str(ROOT / "res/fonts/menu.ttf"), int(22 * scale))

    bootlogo.draw_tracked_text(draw, tx + 2 * scale, cy - int(66 * scale) + 3 * scale,
                               "RETRONOS", title_font, (0, 0, 0, 110), tracking=int(6 * scale))
    word_w = bootlogo.draw_tracked_text(draw, tx, cy - int(66 * scale),
                                        "RETRONOS", title_font, (245, 242, 235, 255),
                                        tracking=int(6 * scale))

    stripe_y = cy + int(34 * scale)
    stripe_h = int(6 * scale)
    seg_w = word_w // 3
    colors = [(232, 93, 74, 255), (244, 162, 89, 255), (79, 179, 165, 255)]
    for i, col in enumerate(colors):
        sx0 = tx + i * seg_w
        sx1 = tx + (word_w if i == 2 else (i + 1) * seg_w - int(4 * scale))
        draw.rounded_rectangle([sx0, stripe_y, sx1, stripe_y + stripe_h],
                               radius=int(3 * scale), fill=col)

    bootlogo.draw_tracked_text(draw, tx + int(2 * scale), cy + int(54 * scale),
                               "RETRO NOSTALGIA OS", sub_font, (158, 166, 186, 255),
                               tracking=int(7 * scale))
    return img.resize((1280, 720), Image.Resampling.LANCZOS)


def sub_filter(band, stride):
    out = bytearray(band)
    for start in range(0, len(band), stride):
        row = band[start:start + stride]
        for i in range(4, stride):
            out[start + i] = (row[i] - row[i - 4]) & 0xFF
    return bytes(out)


def encode_band(cur, prev, w, h):
    stride = w * 4
    if prev is None:
        first, rows = 0, h
    else:
        changed = [y for y in range(h)
                   if cur[y * stride:(y + 1) * stride] != prev[y * stride:(y + 1) * stride]]
        first, rows = (changed[0], changed[-1] - changed[0] + 1) if changed else (0, 0)
    rowsdata = bytes(cur[first * stride:(first + rows) * stride])
    data = zlib.compress(sub_filter(rowsdata, stride), 9) if rows else b""
    return struct.pack("<HHI", first, rows, len(data)) + data


def main(out_path):
    base = render_base_panel()
    dot_colors = [
        (232, 93, 74),
        (244, 162, 89),
        (79, 179, 165),
    ]
    dim_color = (58, 66, 84)
    w, h = 1280, 720
    frames = []
    # 12 frames @ 12 fps = smooth 1-second loop cycling active pulse across 3 dots
    for n in range(12):
        f = base.copy()
        d = ImageDraw.Draw(f)
        active = (n // 4) % 3
        cy = h - 78
        for i, col in enumerate(dot_colors):
            cx = w // 2 + (i - 1) * 26
            r = 6 if i == active else 4
            fill = (*col, 255) if i == active else (*dim_color, 255)
            d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=fill)
        raw = bytearray(f.convert("RGBA").tobytes("raw", "BGRA"))
        raw[3::4] = b"\xff" * (len(raw) // 4)
        frames.append(bytes(raw))

    encoded = [encode_band(fr, frames[i - 1] if i else None, w, h) for i, fr in enumerate(frames)]
    encoded.append(encode_band(frames[0], frames[-1], w, h))
    header = struct.pack("<4sHHHHHH", b"TSPY", w, h, len(frames), 12, 0, 0)
    offset = len(header) + 4 * len(encoded)
    table = bytearray()
    for e in encoded:
        table += struct.pack("<I", offset)
        offset += len(e)
    os.makedirs(os.path.dirname(out_path), exist_ok=True)
    Path(out_path).write_bytes(header + table + b"".join(encoded))
    print(f"Wrote Retronos splash {out_path}: {len(frames)} frames, {offset / 1024:.1f} KiB")


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else str(
        ROOT / "plastron/buildroot/package/splash/tg5050/frames.bin"
    )
    main(out)
