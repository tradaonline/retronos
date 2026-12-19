#!/usr/bin/env python3
"""Generate U-Boot offline charging BMP assets for TrimUI Smart Pro S (TG5050).

U-Boot's charge_mode (0x4a009084 / 0x4a009224 / 0x4a0093ce) loads these 5 paths
from p1 (TG5050BOOT FAT32):
  bat/battery_charge.bmp
  bat/bat0.bmp
  bat/bat_blank.bmp
  bat/bat_htmp.bmp
  bat/bat_ltmp.bmp

Hardware constraints proven from vendor U-Boot (sunxi_bmp_display @ 0x4a026dd4
and BMP decoder @ 0x4a02669c, bpp bitmask @ 0x4a0269cc = 0x80008081):
  - Supported bpp: 1, 8, 16, 32 (24-bit is REJECTED).
  - Framebuffer is cleared to 0 and BMP is centered automatically at
    ((720 - bmp_w) / 2, (1280 - bmp_h) / 2).
  - Panel native scanout is portrait 720x1280 with -90 deg physical mount
    (upright landscape (lx, ly) maps to panel (px = ly, py = W - 1 - lx)).
  - Format: 32-bit BGRA bottom-up BITMAPV5HEADER (matches bootlogo.bmp).
"""

import argparse
import math
import struct
from pathlib import Path

W, H = 400, 320  # logical landscape canvas -> 320x400 portrait BMP (~500 KB each)

BMP_FILES = (
    "battery_charge.bmp",
    "bat0.bmp",
    "bat_blank.bmp",
    "bat_htmp.bmp",
    "bat_ltmp.bmp",
)


class Canvas:
    def __init__(self, w: int, h: int) -> None:
        self.w = w
        self.h = h
        self.buf = bytearray(w * h * 3)  # RGB row-major logical (lx, ly)

    def blend_px(self, x: int, y: int, r: int, g: int, b: int, alpha: float) -> None:
        if x < 0 or y < 0 or x >= self.w or y >= self.h or alpha <= 0.0:
            return
        if alpha > 1.0:
            alpha = 1.0
        idx = (y * self.w + x) * 3
        inv = 1.0 - alpha
        self.buf[idx] = int(self.buf[idx] * inv + r * alpha + 0.5)
        self.buf[idx + 1] = int(self.buf[idx + 1] * inv + g * alpha + 0.5)
        self.buf[idx + 2] = int(self.buf[idx + 2] * inv + b * alpha + 0.5)

    def fill_rrect(self, x: float, y: float, w: float, h: float, rad: float,
                   rgb: tuple[int, int, int]) -> None:
        r, g, b = rgb
        x0 = max(0, int(math.floor(x - 1)))
        x1 = min(self.w - 1, int(math.ceil(x + w + 1)))
        y0 = max(0, int(math.floor(y - 1)))
        y1 = min(self.h - 1, int(math.ceil(y + h + 1)))
        cx = x + w * 0.5
        cy = y + h * 0.5
        hw = max(0.0, w * 0.5 - rad)
        hh = max(0.0, h * 0.5 - rad)
        for py in range(y0, y1 + 1):
            dy = max(0.0, abs((py + 0.5) - cy) - hh)
            for px in range(x0, x1 + 1):
                dx = max(0.0, abs((px + 0.5) - cx) - hw)
                dist = math.hypot(dx, dy) - rad
                if dist <= -0.5:
                    a = 1.0
                elif dist < 0.5:
                    a = 0.5 - dist
                else:
                    continue
                self.blend_px(px, py, r, g, b, a)

    def fill_circle(self, cx: float, cy: float, rad: float,
                    rgb: tuple[int, int, int]) -> None:
        r, g, b = rgb
        x0 = max(0, int(math.floor(cx - rad - 1)))
        x1 = min(self.w - 1, int(math.ceil(cx + rad + 1)))
        y0 = max(0, int(math.floor(cy - rad - 1)))
        y1 = min(self.h - 1, int(math.ceil(cy + rad + 1)))
        for py in range(y0, y1 + 1):
            for px in range(x0, x1 + 1):
                dist = math.hypot((px + 0.5) - cx, (py + 0.5) - cy) - rad
                if dist <= -0.5:
                    self.blend_px(px, py, r, g, b, 1.0)
                elif dist < 0.5:
                    self.blend_px(px, py, r, g, b, 0.5 - dist)

    def fill_capsule(self, ax: float, ay: float, bx: float, by: float,
                     rad: float, rgb: tuple[int, int, int]) -> None:
        r, g, b = rgb
        vx, vy = bx - ax, by - ay
        vlen2 = vx * vx + vy * vy
        x0 = max(0, int(math.floor(min(ax, bx) - rad - 1)))
        x1 = min(self.w - 1, int(math.ceil(max(ax, bx) + rad + 1)))
        y0 = max(0, int(math.floor(min(ay, by) - rad - 1)))
        y1 = min(self.h - 1, int(math.ceil(max(ay, by) + rad + 1)))
        for py in range(y0, y1 + 1):
            for px in range(x0, x1 + 1):
                wx = (px + 0.5) - ax
                wy = (py + 0.5) - ay
                t = max(0.0, min(1.0, (wx * vx + wy * vy) / vlen2)) if vlen2 > 0 else 0.0
                dist = math.hypot(wx - vx * t, wy - vy * t) - rad
                if dist <= -0.5:
                    self.blend_px(px, py, r, g, b, 1.0)
                elif dist < 0.5:
                    self.blend_px(px, py, r, g, b, 0.5 - dist)

    def fill_poly(self, pts: list[tuple[float, float]],
                  rgb: tuple[int, int, int]) -> None:
        r, g, b = rgb
        xs = [p[0] for p in pts]
        ys = [p[1] for p in pts]
        x0 = max(0, int(math.floor(min(xs) - 1)))
        x1 = min(self.w - 1, int(math.ceil(max(xs) + 1)))
        y0 = max(0, int(math.floor(min(ys) - 1)))
        y1 = min(self.h - 1, int(math.ceil(max(ys) + 1)))
        n = len(pts)
        # 4x4 supersampled AA for sharp vector glyphs
        offsets = (0.125, 0.375, 0.625, 0.875)
        for py in range(y0, y1 + 1):
            for px in range(x0, x1 + 1):
                hits = 0
                for oy in offsets:
                    sy = py + oy
                    for ox in offsets:
                        sx = px + ox
                        inside = False
                        j = n - 1
                        for i in range(n):
                            xi, yi = pts[i]
                            xj, yj = pts[j]
                            if ((yi > sy) != (yj > sy)) and (
                                sx < (xj - xi) * (sy - yi) / (yj - yi) + xi
                            ):
                                inside = not inside
                            j = i
                        if inside:
                            hits += 1
                if hits:
                    self.blend_px(px, py, r, g, b, hits / 16.0)

    def to_rotated_bmp(self) -> bytes:
        # Rotate -90 deg CCW from (W x H) landscape to (H x W) portrait BMP.
        # Upright landscape (lx, ly) -> panel (px = ly, py = W - 1 - lx).
        # Bottom-up BMP row index by = (W - 1) - py = lx.
        bmp_w = self.h
        bmp_h = self.w
        img_size = bmp_w * bmp_h * 4
        hdr_off = 14 + 124
        out = bytearray(hdr_off + img_size)
        struct.pack_into("<2sIHHI", out, 0, b"BM", hdr_off + img_size, 0, 0, hdr_off)
        struct.pack_into(
            "<IiiHHIIIIII", out, 14,
            124, bmp_w, bmp_h, 1, 32, 3, img_size, 2835, 2835, 0, 0,
        )
        struct.pack_into(
            "<IIII4s", out, 14 + 40,
            0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000, b"BGRs",
        )
        src = self.buf
        row_bytes = bmp_w * 4
        for lx in range(bmp_h):
            row_off = hdr_off + lx * row_bytes
            for ly in range(bmp_w):
                si = (ly * self.w + lx) * 3
                di = row_off + ly * 4
                out[di] = src[si + 2]      # B
                out[di + 1] = src[si + 1]  # G
                out[di + 2] = src[si]      # R
                out[di + 3] = 255          # A
        return bytes(out)


def draw_battery_frame(c: Canvas, frame_rgb: tuple[int, int, int]) -> tuple[int, int, int, int]:
    # Upright standing battery centered on 400x320 landscape canvas
    bx, by, bw, bh = 142, 64, 116, 194
    wall = 8
    # Positive terminal cap
    c.fill_rrect(bx + 34, by - 16, 48, 22, 6, frame_rgb)
    # Outer shell + black hollow interior
    c.fill_rrect(bx, by, bw, bh, 18, frame_rgb)
    c.fill_rrect(bx + wall, by + wall, bw - wall * 2, bh - wall * 2, 12, (0, 0, 0))
    return bx + wall + 8, by + wall + 8, bw - (wall + 8) * 2, bh - (wall + 8) * 2


def draw_bolt(c: Canvas, cx: float, cy: float, scale: float,
              rgb: tuple[int, int, int]) -> None:
    pts = [
        (cx + 6 * scale, cy - 32 * scale),
        (cx - 20 * scale, cy + 4 * scale),
        (cx - 2 * scale, cy + 4 * scale),
        (cx - 8 * scale, cy + 32 * scale),
        (cx + 20 * scale, cy - 4 * scale),
        (cx + 2 * scale, cy - 4 * scale),
    ]
    c.fill_poly(pts, rgb)


def make_charge_bmp() -> bytes:
    c = Canvas(W, H)
    ix, iy, iw, ih = draw_battery_frame(c, (229, 231, 235))
    # 3 vibrant emerald charge segments filling lower 75%
    segs = 4
    gap = 7
    sh = (ih - gap * (segs - 1)) / segs
    for i in range(1, segs):
        sy = iy + i * (sh + gap)
        c.fill_rrect(ix, sy, iw, sh, 6, (34, 197, 94))
    # Center bolt punchout + crisp amber-white bolt
    draw_bolt(c, 200, 165, 1.08, (0, 0, 0))
    draw_bolt(c, 200, 165, 0.92, (254, 240, 138))
    return c.to_rotated_bmp()


def make_low_batt_bmp() -> bytes:
    c = Canvas(W, H)
    ix, iy, iw, ih = draw_battery_frame(c, (239, 68, 68))
    # Single thin red reserve bar at the bottom
    c.fill_rrect(ix, iy + ih - 30, iw, 30, 6, (239, 68, 68))
    draw_bolt(c, 200, 148, 0.78, (252, 165, 165))
    return c.to_rotated_bmp()


def make_blank_batt_bmp() -> bytes:
    c = Canvas(W, H)
    draw_battery_frame(c, (220, 38, 38))
    # Warning exclamation + diagonal slash
    c.fill_capsule(200, 114, 200, 174, 8, (239, 68, 68))
    c.fill_circle(200, 198, 8.5, (239, 68, 68))
    c.fill_capsule(126, 244, 274, 86, 7.5, (0, 0, 0))
    c.fill_capsule(126, 244, 274, 86, 4.5, (239, 68, 68))
    return c.to_rotated_bmp()


def make_temp_bmp(high: bool) -> bytes:
    c = Canvas(W, H)
    accent = (249, 115, 22) if high else (56, 189, 248)
    core = (239, 68, 68) if high else (125, 211, 252)
    draw_battery_frame(c, accent)
    # Thermometer slightly left of center to leave clean room for arrow inside shell
    c.fill_capsule(186, 108, 186, 196, 13, (229, 231, 235))
    c.fill_circle(186, 204, 22, (229, 231, 235))
    c.fill_capsule(186, 108, 186, 196, 8, (0, 0, 0))
    c.fill_circle(186, 204, 17, (0, 0, 0))
    fill_top = 114 if high else 168
    c.fill_capsule(186, fill_top, 186, 202, 5.5, core)
    c.fill_circle(186, 204, 13, core)
    # Threshold arrow clear of the right battery wall (inner edge x=242)
    if high:
        c.fill_poly([(224, 112), (213, 130), (235, 130)], core)
        c.fill_capsule(224, 128, 224, 152, 3.8, core)
    else:
        c.fill_poly([(224, 160), (213, 142), (235, 142)], core)
        c.fill_capsule(224, 120, 224, 144, 3.8, core)
    return c.to_rotated_bmp()


def render_all() -> dict[str, bytes]:
    return {
        "battery_charge.bmp": make_charge_bmp(),
        "bat0.bmp": make_low_batt_bmp(),
        "bat_blank.bmp": make_blank_batt_bmp(),
        "bat_htmp.bmp": make_temp_bmp(high=True),
        "bat_ltmp.bmp": make_temp_bmp(high=False),
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate TG5050 U-Boot charging BMPs.")
    ap.add_argument("out_dir", type=Path, help="Output directory (receives the 5 *.bmp files)")
    args = ap.parse_args()
    args.out_dir.mkdir(parents=True, exist_ok=True)
    bmps = render_all()
    for name, data in bmps.items():
        (args.out_dir / name).write_bytes(data)
    print(f"Wrote {len(bmps)} TG5050 charging BMPs ({H}x{W} 32-bit BGRA) to {args.out_dir}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
