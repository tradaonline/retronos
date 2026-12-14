#!/usr/bin/env python3
"""Render deterministic gzipped raw /dev/fb0 'Updating' screens for TG5050 p4 OTA."""
import gzip
import os
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parent.parent
FONT = ROOT / "res" / "fonts" / "menu.ttf"


def render_canvas(w: int = 1280, h: int = 720) -> Image.Image:
    img = Image.new("RGB", (w, h), (18, 18, 24))
    d = ImageDraw.Draw(img)
    big = ImageFont.truetype(str(FONT), 52)
    small = ImageFont.truetype(str(FONT), 34)
    lines = [
        ("Đang cập nhật hệ thống", big, (240, 240, 240)),
        ("Không tắt máy", small, (200, 200, 200)),
        ("", small, (0, 0, 0)),
        ("Updating the system", big, (240, 240, 240)),
        ("Do not turn off", small, (200, 200, 200)),
    ]
    heights = [f.getbbox("Ay")[3] + 22 for _, f, _ in lines]
    y = (h - sum(heights)) // 2
    for (text, font, col), lh in zip(lines, heights):
        if text:
            tw = d.textlength(text, font=font)
            d.text(((w - tw) / 2, y), text, font=font, fill=col)
        y += lh
    return img


def to_bgra_bytes(img: Image.Image) -> bytes:
    r, g, b = img.split()
    a = Image.new("L", img.size, 255)
    return Image.merge("RGBA", (b, g, r, a)).tobytes()


def write_gz(path: Path, data: bytes) -> None:
    with open(path, "wb") as f:
        with gzip.GzipFile(fileobj=f, mode="wb", compresslevel=9, mtime=0) as gz:
            gz.write(data)


def main() -> int:
    out_dir = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(".")
    os.makedirs(out_dir, exist_ok=True)
    landscape = render_canvas(1280, 720)
    portrait = landscape.rotate(90, expand=True)
    write_gz(out_dir / "updating-1280x720.fb.gz", to_bgra_bytes(landscape))
    write_gz(out_dir / "updating-720x1280.fb.gz", to_bgra_bytes(portrait))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
