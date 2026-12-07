#!/usr/bin/env python3
"""Generate a nostalgic Retronos (Retro Nostalgia OS) bootlogo.bmp for TrimUI Smart Pro S (TG5050).
Draws a 2x-supersampled 1280x720 landscape splash featuring a classic retro handheld
emblem, 80s/90s tri-color nostalgia stripe, RETRONOS wordmark, and minimal LOADING...
text (no static fake progress bar), then rotates 90 deg CCW to 720x1280 32-bit BGRA
BITMAPV5HEADER matching Allwinner U-Boot's expected BMP format."""
import math
import struct
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = Path(__file__).resolve().parent.parent


def write_bmp_v5(img, out_path):
    w, h = img.size
    rgba = img.convert('RGBA')
    raw = rgba.tobytes('raw', 'BGRA', 0, -1)  # bottom-up BGRA
    off = 138
    hdr_sz = 124
    file_sz = off + len(raw)
    file_hdr = struct.pack('<2sIHHI', b'BM', file_sz, 0, 0, off)
    # BITMAPV5HEADER (124 bytes): BI_BITFIELDS (3), BGRA masks
    v5 = struct.pack(
        '<IiiHHIIiiII4I4s36sIIIIIII',
        hdr_sz, w, h, 1, 32, 3, len(raw), 2835, 2835, 0, 0,
        0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000,
        b'BGRs', bytes(36), 0, 0, 0, 4, 0, 0, 0,
    )
    assert len(file_hdr) + len(v5) == off
    Path(out_path).write_bytes(file_hdr + v5 + raw)


def make_background(w, h):
    # Subtle warm-midnight radial vignette
    bg = Image.new('RGBA', (w, h), (13, 15, 21, 255))
    glow = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    gd = ImageDraw.Draw(glow)
    cx, cy = w // 2, h // 2 - 20
    gd.ellipse([cx - 520, cy - 280, cx + 520, cy + 280], fill=(38, 46, 68, 95))
    gd.ellipse([cx - 340, cy - 180, cx + 340, cy + 180], fill=(79, 179, 165, 38))
    glow = glow.filter(ImageFilter.GaussianBlur(radius=110))
    bg = Image.alpha_composite(bg, glow)

    # Ultra-subtle CRT scanlines
    sl = Image.new('RGBA', (w, h), (0, 0, 0, 0))
    sd = ImageDraw.Draw(sl)
    for y in range(0, h, 4):
        sd.line([(0, y), (w, y)], fill=(0, 0, 0, 32), width=1)
    return Image.alpha_composite(bg, sl)


def draw_retro_handheld(base, cx, cy, s=1.0):
    """Draw a crisp classic Game Boy / Pocket-inspired retro handheld emblem."""
    # Soft drop shadow
    sh = Image.new('RGBA', base.size, (0, 0, 0, 0))
    sd = ImageDraw.Draw(sh)
    hw, hh = int(76 * s), int(116 * s)
    sd.rounded_rectangle([cx - hw + int(4 * s), cy - hh + int(10 * s),
                          cx + hw + int(4 * s), cy + hh + int(10 * s)],
                         radius=int(20 * s), fill=(0, 0, 0, 145))
    sh = sh.filter(ImageFilter.GaussianBlur(radius=int(14 * s)))
    base.alpha_composite(sh)

    d = ImageDraw.Draw(base)
    x0, y0, x1, y1 = cx - hw, cy - hh, cx + hw, cy + hh

    # Classic warm retro ivory shell with subtle bottom-right bevel
    d.rounded_rectangle([x0, y0, x1, y1], radius=int(18 * s),
                        fill=(236, 231, 220, 255), outline=(196, 189, 176, 255), width=max(2, int(2 * s)))
    # Top edge detail line
    d.line([(x0 + int(18 * s), y0 + int(12 * s)), (x1 - int(18 * s), y0 + int(12 * s))],
           fill=(210, 204, 192, 255), width=max(1, int(2 * s)))

    # Dark slate screen bezel
    bx0, by0 = x0 + int(14 * s), y0 + int(22 * s)
    bx1, by1 = x1 - int(14 * s), y0 + int(124 * s)
    d.rounded_rectangle([bx0, by0, bx1, by1], radius=int(10 * s), fill=(44, 50, 64, 255))

    # Tiny red power LED dot on left of bezel
    lx, ly = bx0 + int(8 * s), by0 + int(34 * s)
    lr = int(3 * s)
    d.ellipse([lx - lr, ly - lr, lx + lr, ly + lr], fill=(232, 93, 74, 255))

    # Nostalgic glowing LCD screen with minimalist pixel-sunset + horizon
    sx0, sy0 = bx0 + int(18 * s), by0 + int(12 * s)
    sx1, sy1 = bx1 - int(12 * s), by1 - int(14 * s)
    d.rounded_rectangle([sx0, sy0, sx1, sy1], radius=int(4 * s), fill=(24, 52, 62, 255))

    # Retro sunset bands inside the tiny screen
    sw, sh_px = sx1 - sx0, sy1 - sy0
    horizon = sy0 + int(sh_px * 0.62)
    # Warm sun disc
    sun_r = int(14 * s)
    sun_cx, sun_cy = (sx0 + sx1) // 2, horizon - int(2 * s)
    d.ellipse([sun_cx - sun_r, sun_cy - sun_r, sun_cx + sun_r, sun_cy + sun_r],
              fill=(244, 162, 89, 255))
    # Horizon ocean / grid
    d.rectangle([sx0, horizon, sx1, sy1], fill=(18, 38, 48, 255))
    # Glowing horizon line + perspective stripes
    d.line([(sx0, horizon), (sx1, horizon)], fill=(79, 179, 165, 255), width=max(1, int(2 * s)))
    for k in (0.28, 0.56, 0.82):
        yy = horizon + int((sy1 - horizon) * k)
        d.line([(sx0 + int(3 * s), yy), (sx1 - int(3 * s), yy)],
               fill=(52, 118, 114, 180), width=max(1, int(1 * s)))

    # Classic charcoal D-pad (left side)
    dx, dy = x0 + int(40 * s), y0 + int(162 * s)
    arm, thick = int(20 * s), int(7 * s)
    d.rounded_rectangle([dx - thick, dy - arm, dx + thick, dy + arm],
                        radius=int(2 * s), fill=(48, 52, 60, 255))
    d.rounded_rectangle([dx - arm, dy - thick, dx + arm, dy + thick],
                        radius=int(2 * s), fill=(48, 52, 60, 255))
    d.ellipse([dx - int(4 * s), dy - int(4 * s), dx + int(4 * s), dy + int(4 * s)],
              fill=(36, 40, 48, 255))

    # Twin classic burgundy/crimson A & B buttons (right side, tilted)
    br = int(10 * s)
    b1x, b1y = x1 - int(48 * s), y0 + int(168 * s)
    b2x, b2y = x1 - int(24 * s), y0 + int(154 * s)
    for (bx, by) in ((b1x, b1y), (b2x, b2y)):
        d.ellipse([bx - br, by - br, bx + br, by + br], fill=(204, 62, 78, 255),
                  outline=(152, 42, 56, 255), width=max(1, int(1.5 * s)))

    # Select / Start pills
    for ox in (-int(14 * s), int(14 * s)):
        px, py = cx + ox, y1 - int(26 * s)
        d.rounded_rectangle([px - int(9 * s), py - int(3 * s), px + int(9 * s), py + int(3 * s)],
                            radius=int(3 * s), fill=(116, 112, 108, 255))

    # Subtle speaker grill slots (bottom-right)
    for k in range(3):
        gx = x1 - int((28 - k * 7) * s)
        gy = y1 - int(16 * s)
        d.line([(gx, gy), (gx + int(6 * s), gy - int(10 * s))],
               fill=(170, 164, 154, 255), width=max(1, int(2 * s)))


def draw_tracked_text(draw, x, y, text, font, fill, tracking=0, anchor_center=False):
    widths = [draw.textbbox((0, 0), ch, font=font)[2] for ch in text]
    total_w = sum(widths) + tracking * max(0, len(text) - 1)
    cur_x = x - total_w // 2 if anchor_center else x
    for ch, cw in zip(text, widths):
        draw.text((cur_x, y), ch, font=font, fill=fill)
        cur_x += cw + tracking
    return total_w


def main(out_path, preview_path=None):
    # Render at 2x (2560x1440) and downsample with LANCZOS for crisp anti-aliasing
    scale = 2
    w, h = 1280 * scale, 720 * scale
    img = make_background(w, h)
    draw = ImageDraw.Draw(img)

    cx, cy = w // 2, h // 2 - int(22 * scale)

    # Left: classic retro handheld emblem
    emblem_cx = cx - int(265 * scale)
    draw_retro_handheld(img, emblem_cx, cy, s=1.05 * scale)

    # Right: RETRONOS wordmark + 80s/90s tri-color stripe + RETRO NOSTALGIA OS
    tx = cx - int(140 * scale)
    title_font = ImageFont.truetype(str(ROOT / 'res/fonts/title.ttf'), int(88 * scale))
    sub_font = ImageFont.truetype(str(ROOT / 'res/fonts/menu.ttf'), int(22 * scale))
    load_font = ImageFont.truetype(str(ROOT / 'res/fonts/menu.ttf'), int(20 * scale))

    # Subtle shadow + crisp warm-white wordmark
    draw_tracked_text(draw, tx + 2 * scale, cy - int(66 * scale) + 3 * scale,
                      'RETRONOS', title_font, (0, 0, 0, 110), tracking=int(6 * scale))
    word_w = draw_tracked_text(draw, tx, cy - int(66 * scale),
                               'RETRONOS', title_font, (245, 242, 235, 255), tracking=int(6 * scale))

    # Iconic 80s/90s tri-color retro stripe (coral, amber, teal)
    stripe_y = cy + int(34 * scale)
    stripe_h = int(6 * scale)
    seg_w = word_w // 3
    colors = [(232, 93, 74, 255), (244, 162, 89, 255), (79, 179, 165, 255)]
    for i, col in enumerate(colors):
        sx0 = tx + i * seg_w
        sx1 = tx + (word_w if i == 2 else (i + 1) * seg_w - int(4 * scale))
        draw.rounded_rectangle([sx0, stripe_y, sx1, stripe_y + stripe_h],
                               radius=int(3 * scale), fill=col)

    # Wide-tracked subtitle: RETRO NOSTALGIA OS
    draw_tracked_text(draw, tx + int(2 * scale), cy + int(54 * scale),
                      'RETRO NOSTALGIA OS', sub_font, (158, 166, 186, 255), tracking=int(7 * scale))

    # Clean, understated bottom LOADING... (no fake static progress bar)
    draw_tracked_text(draw, w // 2, h - int(84 * scale),
                      'LOADING...', load_font, (118, 126, 146, 255),
                      tracking=int(8 * scale), anchor_center=True)

    # Downsample to crisp 1280x720
    landscape = img.resize((1280, 720), Image.Resampling.LANCZOS)
    if preview_path:
        landscape.save(preview_path)

    # Rotate 90 deg CCW so 1280x720 landscape sits upright on the 720x1280 portrait panel
    portrait = landscape.transpose(Image.ROTATE_90)
    write_bmp_v5(portrait, out_path)
    print(f'Wrote {portrait.size[0]}x{portrait.size[1]} Retronos bootlogo: {out_path}')


if __name__ == '__main__':
    if len(sys.argv) not in (2, 3):
        raise SystemExit(f'Usage: {sys.argv[0]} OUTPUT.bmp [PREVIEW.png]')
    main(sys.argv[1], sys.argv[2] if len(sys.argv) == 3 else None)
