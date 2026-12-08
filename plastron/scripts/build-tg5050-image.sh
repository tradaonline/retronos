#!/bin/sh
# Build & verify standalone flashable Retronos TG5050 SD image (retronos-tg5050.img.xz)
# by patching the latest p2 (fast U-Boot env), p4 (ext4 init), and p5 (UI squashfs)
# into the verified GPT layout and generating SHA256SUMS.
set -eu

OUT_DIR="${1:-out}"
RETROX_DIR="${2:-../../retrox}"
IMG_XZ="$OUT_DIR/retronos-tg5050.img.xz"
IMG="$OUT_DIR/retronos-tg5050.img"
P2="$RETROX_DIR/tg5050-p2-fast.bin"
P4="$RETROX_DIR/tg5050-p4.ext4"
P5="$OUT_DIR/tg5050-ui-rootfs.squashfs"

[ -f "$IMG_XZ" ] || { echo "error: base $IMG_XZ not found" >&2; exit 1; }
[ -f "$P5" ] || { echo "error: $P5 not found (run 'make -C plastron tg5050-ui' first)" >&2; exit 1; }

echo "tg5050-image: unpacking base image..."
xz -d -k -f "$IMG_XZ"

if [ -f "$P2" ]; then
	echo "tg5050-image: writing p2 ($P2) at sector 10559488..."
	dd if="$P2" of="$IMG" bs=512 seek=10559488 conv=notrunc status=none
fi
if [ -f "$P4" ]; then
	echo "tg5050-image: writing p4 ($P4) at sector 10788864..."
	dd if="$P4" of="$IMG" bs=512 seek=10788864 conv=notrunc status=none
fi
echo "tg5050-image: writing p5 ($P5) at sector 10805248..."
dd if="$P5" of="$IMG" bs=512 seek=10805248 conv=notrunc status=none

python3 - "$IMG" <<'PY'
import struct, sys, zlib
with open(sys.argv[1], "rb") as f:
    f.seek(10559488 * 512)
    p2 = f.read(0x20000)
    assert (zlib.crc32(p2[4:]) & 0xffffffff) == struct.unpack("<I", p2[:4])[0], "p2 CRC32 mismatch"
    f.seek((10788864 + 2) * 512 + 56)
    assert struct.unpack("<H", f.read(2))[0] == 0xef53, "p4 ext4 magic mismatch"
    f.seek(10805248 * 512)
    assert f.read(4) == b"hsqs", "p5 squashfs magic mismatch"
print("tg5050-image: verified p2 CRC32, p4 ext4 (0xef53), and p5 squashfs (hsqs)")
PY

echo "tg5050-image: compressing $IMG_XZ..."
xz -T0 -6 -f "$IMG"

(cd "$OUT_DIR" && sha256sum retronos-tg5050.img.xz tg5050-ui-rootfs.squashfs > SHA256SUMS)

# Generate GitHub Release / LAN OTA manifest (retronos-tg5050-update.txt)
VER=$(tr -d '[:space:]' < ../config/tg5050-version 2>/dev/null || echo 1.0.1)
P5_SIZE=$(wc -c < "$P5" | tr -d '[:space:]')
P5_SHA=$(sha256sum "$P5" | awk '{print $1}')
cat > "$OUT_DIR/retronos-tg5050-update.txt" <<EOF
retronos-update 1
version $VER
size $P5_SIZE
sha256 $P5_SHA
url tg5050-ui-rootfs.squashfs
note Retronos $VER cho TrimUI Smart Pro S (TG5050)
note Khởi động nhanh ~5.1s, RAM trống 807 MB, Tiếng Việt 100%, cấu hình HD cho Mali-G57
EOF
cp -f "$OUT_DIR/retronos-tg5050-update.txt" "$OUT_DIR/retronos-tg5050-test-update.txt"

ls -lh "$IMG_XZ" "$P5" "$OUT_DIR/SHA256SUMS" "$OUT_DIR/retronos-tg5050-update.txt" "$OUT_DIR/retronos-tg5050-test-update.txt"
cat "$OUT_DIR/SHA256SUMS"

# Sync release & OTA assets to local LAN filesrv when available (for private-repo dev OTA)
LAN_DIR="${TG5050_LAN_DIR:-/home/jack/dev/bun/filesrv/files}"
if [ -d "$LAN_DIR" ]; then
	cp -f "$IMG_XZ" "$P5" "$OUT_DIR/SHA256SUMS" "$OUT_DIR/retronos-tg5050-update.txt" "$OUT_DIR/retronos-tg5050-test-update.txt" "$LAN_DIR/"
	echo "tg5050-image: synced OTA & release assets to $LAN_DIR (http://192.168.1.13:8118/files/retronos-tg5050-update.txt)"
fi

