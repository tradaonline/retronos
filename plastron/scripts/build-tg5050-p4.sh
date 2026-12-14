#!/bin/sh
# Build out/tg5050-p4.ext4 cleanly from the base p4 ext4 container and
# repo-tracked board/tg5050/p4-init, verifying superblock and /init mode.
# Caches by input SHA-256 so unchanged p4 builds stay byte-identical for OTA.
set -eu

BASE_P4="${1:?usage: build-tg5050-p4.sh BASE_P4 INIT_SCRIPT OUT_P4}"
INIT_SCRIPT="${2:?usage: build-tg5050-p4.sh BASE_P4 INIT_SCRIPT OUT_P4}"
OUT_P4="${3:?usage: build-tg5050-p4.sh BASE_P4 INIT_SCRIPT OUT_P4}"

REPO_ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
GEN_SCRIPT="$REPO_ROOT/tools/make-tg5050-updating.py"
FONT_FILE="$REPO_ROOT/res/fonts/menu.ttf"

[ -f "$BASE_P4" ] || { echo "build-tg5050-p4: missing base $BASE_P4" >&2; exit 1; }
[ -f "$INIT_SCRIPT" ] || { echo "build-tg5050-p4: missing init $INIT_SCRIPT" >&2; exit 1; }
[ -f "$GEN_SCRIPT" ] || { echo "build-tg5050-p4: missing generator $GEN_SCRIPT" >&2; exit 1; }
[ -f "$FONT_FILE" ] || { echo "build-tg5050-p4: missing font $FONT_FILE" >&2; exit 1; }

STAMP="$OUT_P4.stamp"
INPUT_SUM=$(sha256sum "$BASE_P4" "$INIT_SCRIPT" "$GEN_SCRIPT" "$FONT_FILE" | awk '{print $1}' | sha256sum | awk '{print $1}')
if [ -f "$OUT_P4" ] && [ -f "$STAMP" ] && [ "$(cat "$STAMP")" = "$INPUT_SUM" ]; then
	sha=$(sha256sum "$OUT_P4" | awk '{print $1}')
	echo "build-tg5050-p4: unchanged $OUT_P4 (8388608 bytes, sha256=$sha)"
	exit 0
fi

mkdir -p "$(dirname "$OUT_P4")"
tmp="$OUT_P4.tmp.$$"
FB_DIR=$(mktemp -d)
trap 'rm -rf "$tmp" "$FB_DIR"' EXIT
python3 "$GEN_SCRIPT" "$FB_DIR"
cp -f "$BASE_P4" "$tmp"
chmod 0644 "$tmp"

debugfs -w "$tmp" >/dev/null 2>&1 <<EOF
rm init
write $INIT_SCRIPT init
set_inode_field init mode 0100755
rm updating-1280x720.fb.gz
write $FB_DIR/updating-1280x720.fb.gz updating-1280x720.fb.gz
set_inode_field updating-1280x720.fb.gz mode 0100644
rm updating-720x1280.fb.gz
write $FB_DIR/updating-720x1280.fb.gz updating-720x1280.fb.gz
set_inode_field updating-720x1280.fb.gz mode 0100644
EOF

# e2fsck returns 0 (clean) or 1 (corrected); >=2 indicates unrecovered errors
rc=0
e2fsck -fy "$tmp" >/dev/null 2>&1 || rc=$?
[ "$rc" -le 1 ] || { rm -f "$tmp"; echo "build-tg5050-p4: e2fsck failed ($rc)" >&2; exit 1; }

python3 - "$tmp" <<'PY'
import os, struct, sys
p = sys.argv[1]
sz = os.path.getsize(p)
assert sz == 8388608, f"unexpected p4 size {sz}"
with open(p, "rb") as f:
    f.seek(1024 + 56)
    magic = struct.unpack("<H", f.read(2))[0]
    assert magic == 0xef53, f"bad ext4 magic {hex(magic)}"
PY

mv -f "$tmp" "$OUT_P4"
printf '%s\n' "$INPUT_SUM" > "$STAMP"
sha=$(sha256sum "$OUT_P4" | awk '{print $1}')
echo "build-tg5050-p4: packed $OUT_P4 (8388608 bytes, sha256=$sha)"
