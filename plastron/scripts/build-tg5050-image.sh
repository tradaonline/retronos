#!/bin/sh
# Build & verify standalone flashable Retronos TG5050 SD image (retronos-tg5050.img.xz)
# by packing the compiled TG5050 p3 boot image (if built), updated p4 init ext4,
# p2 (fast U-Boot env), and p5 (UI squashfs) into the verified GPT layout and
# generating SHA256SUMS + OTA manifests.
set -eu

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
BOARD_DIR="$(cd "$SCRIPT_DIR/../buildroot/board/tg5050" && pwd)"

OUT_DIR="${1:-out}"
RETROX_DIR="${2:-../../retrox}"
IMG_XZ="$OUT_DIR/retronos-tg5050.img.xz"
IMG="$OUT_DIR/retronos-tg5050.img"
P2="$RETROX_DIR/tg5050-p2-fast.bin"
P2_OUT="$OUT_DIR/tg5050-p2-fast.bin"
P3_STOCK="$RETROX_DIR/tg5050-p3-stock.img"
KERNEL_IMG="$OUT_DIR/tg5050-kernel/Image"
P3="$OUT_DIR/tg5050-p3-boot.img"
USE_OPEN_KERNEL="${TG5050_USE_OPEN_KERNEL:-0}"
P4_BASE="$RETROX_DIR/tg5050-p4.ext4"
P4_INIT="$BOARD_DIR/p4-init"
P4="$OUT_DIR/tg5050-p4.ext4"
P5="$OUT_DIR/tg5050-ui-rootfs.squashfs"

[ -f "$IMG_XZ" ] || { echo "error: base $IMG_XZ not found" >&2; exit 1; }
[ -f "$P5" ] || { echo "error: $P5 not found (run 'make -C plastron tg5050-ui' first)" >&2; exit 1; }

if [ -f "$P4_BASE" ] && [ -f "$P4_INIT" ]; then
	"$SCRIPT_DIR/build-tg5050-p4.sh" "$P4_BASE" "$P4_INIT" "$P4"
elif [ -f "$P4_BASE" ]; then
	cp -f "$P4_BASE" "$P4"
fi

echo "tg5050-image: unpacking base image..."
xz -d -k -f "$IMG_XZ"

COMPACT_PY="$SCRIPT_DIR/../../tools/compact-tg5050-image.py"
CHARGE_BMPS_PY="$SCRIPT_DIR/../../tools/make-tg5050-charge-bmps.py"
if [ -f "$COMPACT_PY" ]; then
	BOOTLOGO_ARG=""
	[ -f "$RETROX_DIR/tg5050-bootlogo.bmp" ] && BOOTLOGO_ARG="--bootlogo $RETROX_DIR/tg5050-bootlogo.bmp"
	CHARGE_ARG=""
	TMP_BAT=""
	if [ -f "$CHARGE_BMPS_PY" ]; then
		TMP_BAT=$(mktemp -d "${TMPDIR:-/tmp}/tg5050-charge-bmps.XXXXXX")
		trap 'rm -rf "$TMP_BAT"' EXIT
		python3 "$CHARGE_BMPS_PY" "$TMP_BAT"
		CHARGE_ARG="--charge-bmps $TMP_BAT"
	fi
	# shellcheck disable=SC2086
	python3 "$COMPACT_PY" "$IMG" $BOOTLOGO_ARG $CHARGE_ARG
	if [ -n "$TMP_BAT" ]; then
		rm -rf "$TMP_BAT"
		trap - EXIT
	fi
fi

eval "$(python3 - "$IMG" <<'PY'
import json, subprocess, sys
tbl = json.loads(subprocess.check_output(["sfdisk", "--json", sys.argv[1]], text=True))["partitiontable"]
parts = {p.get("name"): p for p in tbl["partitions"]}
for k, var in [("env", "P2_SEC"), ("boot", "P3_SEC"), ("ramdisk", "P4_SEC"), ("userdata", "P5_SEC")]:
    assert k in parts, f"missing GPT partition {k}"
    print(f"{var}={parts[k]['start']}")
PY
)"

if [ "$USE_OPEN_KERNEL" = "1" ] && [ -f "$KERNEL_IMG" ]; then
	python3 "$SCRIPT_DIR/pack-tg5050-boot.py" "$KERNEL_IMG" "$IMG" "$P3"
else
	rm -f "$P3"
fi

if [ -f "$P2" ]; then
	echo "tg5050-image: writing p2 ($P2) at sector $P2_SEC..."
	dd if="$P2" of="$IMG" bs=512 seek="$P2_SEC" conv=notrunc status=none
	cp -f "$P2" "$P2_OUT"
fi
if [ -f "$P3" ]; then
	echo "tg5050-image: writing p3 ($P3) at sector $P3_SEC..."
	dd if="$P3" of="$IMG" bs=512 seek="$P3_SEC" conv=notrunc status=none
elif [ -f "$P3_STOCK" ]; then
	echo "tg5050-image: writing stock p3 ($P3_STOCK) at sector $P3_SEC..."
	dd if="$P3_STOCK" of="$IMG" bs=512 seek="$P3_SEC" conv=notrunc status=none
fi
if [ -f "$P4" ]; then
	echo "tg5050-image: writing p4 ($P4) at sector $P4_SEC..."
	dd if="$P4" of="$IMG" bs=512 seek="$P4_SEC" conv=notrunc status=none
fi
echo "tg5050-image: writing p5 ($P5) at sector $P5_SEC..."
dd if="$P5" of="$IMG" bs=512 seek="$P5_SEC" conv=notrunc status=none

python3 - "$IMG" "$P3" "$P3_STOCK" "$P2_SEC" "$P3_SEC" "$P4_SEC" "$P5_SEC" <<'PY'
import os, struct, sys, zlib
img, p3, p3_stock = sys.argv[1], sys.argv[2], sys.argv[3]
p2_sec, p3_sec, p4_sec, p5_sec = (int(x) for x in sys.argv[4:8])
p3_ref = p3 if os.path.isfile(p3) else (p3_stock if os.path.isfile(p3_stock) else "")
with open(img, "rb") as f:
    f.seek(p2_sec * 512)
    p2 = f.read(0x20000)
    assert (zlib.crc32(p2[4:]) & 0xffffffff) == struct.unpack("<I", p2[:4])[0], "p2 CRC32 mismatch"
    f.seek(p3_sec * 512)
    assert f.read(8) == b"ANDROID!", "p3 ANDROID! magic mismatch"
    if p3_ref:
        f.seek(p3_sec * 512)
        with open(p3_ref, "rb") as pf:
            p3_bytes = pf.read()
        assert f.read(len(p3_bytes)) == p3_bytes, "p3 write verification mismatch"
    f.seek((p4_sec + 2) * 512 + 56)
    assert struct.unpack("<H", f.read(2))[0] == 0xef53, "p4 ext4 magic mismatch"
    f.seek(p5_sec * 512)
    assert f.read(4) == b"hsqs", "p5 squashfs magic mismatch"
print("tg5050-image: verified p2 CRC32, p3 ANDROID!, p4 ext4 (0xef53), and p5 squashfs (hsqs)")
PY

echo "tg5050-image: compressing $IMG_XZ..."
xz -T0 -6 -f "$IMG"

SUM_FILES="retronos-tg5050.img.xz tg5050-ui-rootfs.squashfs"
[ -f "$P2_OUT" ] && SUM_FILES="$SUM_FILES tg5050-p2-fast.bin"
[ -f "$P3" ] && SUM_FILES="$SUM_FILES tg5050-p3-boot.img"
[ -f "$P4" ] && SUM_FILES="$SUM_FILES tg5050-p4.ext4"
# shellcheck disable=SC2086
(cd "$OUT_DIR" && sha256sum $SUM_FILES > SHA256SUMS)

# Generate GitHub Release / LAN OTA manifest (retronos-tg5050-update.txt)
VER=$(tr -d '[:space:]' < ../config/tg5050-version 2>/dev/null || echo 1.0.1)
P5_SIZE=$(wc -c < "$P5" | tr -d '[:space:]')
P5_SHA=$(sha256sum "$P5" | awk '{print $1}')
{
	printf 'retronos-update 1\n'
	printf 'version %s\n' "$VER"
	printf 'size %s\n' "$P5_SIZE"
	printf 'sha256 %s\n' "$P5_SHA"
	printf 'url tg5050-ui-rootfs.squashfs\n'
	if [ -f "$P3" ]; then
		P3_SIZE=$(wc -c < "$P3" | tr -d '[:space:]')
		P3_SHA=$(sha256sum "$P3" | awk '{print $1}')
		printf 'kernel_size %s\n' "$P3_SIZE"
		printf 'kernel_sha256 %s\n' "$P3_SHA"
		printf 'kernel_url tg5050-p3-boot.img\n'
	fi
	if [ -f "$P4" ]; then
		P4_SIZE=$(wc -c < "$P4" | tr -d '[:space:]')
		P4_SHA=$(sha256sum "$P4" | awk '{print $1}')
		printf 'p4_size %s\n' "$P4_SIZE"
		printf 'p4_sha256 %s\n' "$P4_SHA"
		printf 'p4_url tg5050-p4.ext4\n'
	fi
	if [ -f "$P2_OUT" ]; then
		P2_SIZE=$(wc -c < "$P2_OUT" | tr -d '[:space:]')
		P2_SHA=$(sha256sum "$P2_OUT" | awk '{print $1}')
		printf 'p2_size %s\n' "$P2_SIZE"
		printf 'p2_sha256 %s\n' "$P2_SHA"
		printf 'p2_url tg5050-p2-fast.bin\n'
	fi
	printf 'note Retronos %s for TrimUI Smart Pro S (TG5050)\n' "$VER"
	printf 'note Fast cold boot, ~740 MB available RAM, Smart Balanced clocks, Mali-G57 HD\n'
	if [ -f "$P3" ]; then
		printf 'note Experimental open 5.15.147 kernel with zRAM LZ4\n'
	fi
} > "$OUT_DIR/retronos-tg5050-update.txt"
cp -f "$OUT_DIR/retronos-tg5050-update.txt" "$OUT_DIR/retronos-tg5050-test-update.txt"

ls -lh "$IMG_XZ" "$P5" "$OUT_DIR/SHA256SUMS" "$OUT_DIR/retronos-tg5050-update.txt" "$OUT_DIR/retronos-tg5050-test-update.txt" \
	$( [ -f "$P2_OUT" ] && echo "$P2_OUT" ) $( [ -f "$P3" ] && echo "$P3" ) $( [ -f "$P4" ] && echo "$P4" )
cat "$OUT_DIR/SHA256SUMS"

# Sync release & OTA assets to local LAN filesrv when available (for private-repo dev OTA)
LAN_DIR="${TG5050_LAN_DIR:-/home/jack/dev/bun/filesrv/files}"
if [ -d "$LAN_DIR" ]; then
	cp -f "$IMG_XZ" "$P5" "$OUT_DIR/SHA256SUMS" "$OUT_DIR/retronos-tg5050-update.txt" "$OUT_DIR/retronos-tg5050-test-update.txt" \
		$( [ -f "$P2_OUT" ] && echo "$P2_OUT" ) $( [ -f "$P3" ] && echo "$P3" ) $( [ -f "$P4" ] && echo "$P4" ) "$LAN_DIR/"
	echo "tg5050-image: synced OTA & release assets to $LAN_DIR (http://192.168.1.13:8118/files/retronos-tg5050-update.txt)"
fi
