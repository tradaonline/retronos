#!/bin/sh
# make check-tg5050-update: MENU > System Update's client for the TG5050
# (tools/tg5050-update.c, installed as zyperos-update) built for this
# computer and run against a local HTTP server standing in for the GitHub
# release (one that answers Range, as GitHub's does): the same version is up
# to date; a file whose SHA-256 is not the manifest's is never staged; a
# download cut short resumes from where it stopped. A release with a boot
# image (p3): the boot image is never staged as boot-update.img (the name
# p4's /init writes to p3 at any start) before its system is, across a cut
# and a restart in the middle, and is staged with its meta once the system
# is checked. A link that stalls ends the download as stopped (curl's
# low-speed limit), and the next try finishes it. Cancel stops the download
# at work and removes every file it left, a staged boot image too; a pid
# file a power cut left naming another process stops nothing. The battery
# and p4 read this computer's sysfs (no SD p4 here), so the p4 order is the
# device's to test.
set -u

HERE=$(cd "$(dirname "$0")/.." && pwd)
W=$(mktemp -d)
SRV_PID=
trap '[ -n "$SRV_PID" ] && kill "$SRV_PID" 2>/dev/null; rm -rf "$W"' EXIT
fail=0
check() { what=$1; shift; if "$@"; then echo "  ok   $what"; else echo "  FAIL $what"; fail=1; fi; }

cc -O2 -Wall -Wextra -Werror -std=gnu11 -D_GNU_SOURCE "$HERE/tools/tg5050-update.c" \
	-o "$W/zyperos-update" -lcurl -lcrypto || { echo "tg5050-update: does not build"; exit 1; }

mkdir -p "$W/www" "$W/card/ZyperOS"
{ printf 'hsqs'; head -c 3000000 /dev/urandom; } > "$W/www/tg5050-ui-rootfs.squashfs"
SUM=$(sha256sum "$W/www/tg5050-ui-rootfs.squashfs" | cut -d' ' -f1)
SIZE=$(wc -c < "$W/www/tg5050-ui-rootfs.squashfs" | tr -d ' ')
manifest() {
	printf 'retronos-update 1\nversion %s\nsize %s\nsha256 %s\nurl tg5050-ui-rootfs.squashfs\nnote test\n' \
		"$1" "$SIZE" "$2" > "$W/www/retronos-tg5050-update.txt"
}

# A server that answers Range; once cuts a body halfway (.cut), or sends
# half and goes quiet with the connection open (.stall), or sends slowly
# (.slow)
cat > "$W/srv.py" <<'PY'
import http.server, os, sys, time
root, port_file = sys.argv[1], sys.argv[2]
class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a): pass
    def do_GET(self):
        path = os.path.join(root, self.path.lstrip('/'))
        if not os.path.isfile(path):
            self.send_response(404); self.end_headers(); return
        data = open(path, 'rb').read()
        start = 0
        rng = self.headers.get('Range')
        if rng and rng.startswith('bytes='):
            start = int(rng[6:].split('-')[0])
            self.send_response(206)
            self.send_header('Content-Range', 'bytes %d-%d/%d' % (start, len(data) - 1, len(data)))
        else:
            self.send_response(200)
        body = data[start:]
        self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        cut = os.path.join(root, '.cut')
        if os.path.exists(cut) and path.endswith('.squashfs'):
            os.unlink(cut)
            self.wfile.write(body[:len(body) // 2]); self.wfile.flush()
            self.connection.close(); return
        stall = os.path.join(root, '.stall')
        if os.path.exists(stall) and path.endswith('.squashfs'):
            os.unlink(stall)
            self.wfile.write(body[:len(body) // 2]); self.wfile.flush()
            time.sleep(60); return
        open(os.path.join(root, '.ranges'), 'a').write('%d\n' % start)
        if os.path.exists(os.path.join(root, '.slow')) and path.endswith('.squashfs'):
            try:
                for i in range(0, len(body), 65536):
                    self.wfile.write(body[i:i + 65536]); self.wfile.flush(); time.sleep(0.2)
            except BrokenPipeError:
                pass   # the download cancelled at work
            return
        self.wfile.write(body)
s = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H)
open(port_file, 'w').write(str(s.server_address[1]))
s.serve_forever()
PY
python3 "$W/srv.py" "$W/www" "$W/port" & SRV_PID=$!
i=0; while [ ! -s "$W/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
URL="http://127.0.0.1:$(cat "$W/port")/retronos-tg5050-update.txt"
up() { "$W/zyperos-update" "$1" --card "$W/card" --source "$URL" >/dev/null 2>&1; }
ST=$W/card/.userdata/tg5050/update/status
status() { head -1 "$ST" 2>/dev/null; }
is() { head -1 "$ST" | grep -q "$1"; }
DEV=$W/card/.dev
export TG5050_BOOT_OTA_CLEAN="$W/ota-clean"

echo "tg5050-update:"
echo 1.0.0 > "$W/card/ZyperOS/VERSION"
manifest 1.0.0 "$SUM"; up check
check "the same version: up to date ($(status))" is uptodate

echo 0.9.0 > "$W/card/ZyperOS/VERSION"
manifest 1.0.0 0000000000000000000000000000000000000000000000000000000000000000; up check; up download
check "a SHA-256 that does not match: nothing staged ($(status))" [ ! -f "$DEV/root-update.squashfs" ]

manifest 1.0.0 "$SUM"; rm -f "$W/www/.ranges"
up check
check "a newer version: offered ($(status))" is available
check "  ...the status offers a cancel" grep -qx 'cancel yes' "$ST"
: > "$W/www/.cut"; up download
check "a download cut short: stopped, nothing staged ($(status))" sh -c "[ ! -f '$DEV/root-update.squashfs' ] && [ -s '$DEV/root-update.squashfs.part' ]"
part=$(wc -c < "$DEV/root-update.squashfs.part" | tr -d ' ')
: > "$W/ota-clean"
up download
check "  ...the next try resumes at byte $part" grep -qx "$part" "$W/www/.ranges"
check "  ...staged with its meta ($(status))" sh -c "[ \"\$(sha256sum '$DEV/root-update.squashfs' | cut -d' ' -f1)\" = $SUM ] && grep -qx '1.0.0 $SIZE $SUM' '$DEV/root-update.meta'"
check "  ...clears /boot/.ota-clean marker when staged" [ ! -e "$W/ota-clean" ]
check "  ...no boot image without one in the release" [ ! -f "$DEV/boot-update.img" ]
: > "$W/ota-clean"
up download
check "  ...already staged download also clears /boot/.ota-clean" [ ! -e "$W/ota-clean" ]
up check
check "  ...a check after: ready ($(status))" is ready
up rollback
check "rollback: the staged files gone" sh -c "[ ! -f '$DEV/root-update.squashfs' ] && [ ! -f '$DEV/root-update.meta' ]"

# A release with a boot image
{ printf 'ANDROID!'; head -c 1000000 /dev/urandom; } > "$W/www/tg5050-p3-boot.img"
KSUM=$(sha256sum "$W/www/tg5050-p3-boot.img" | cut -d' ' -f1)
KSIZE=$(wc -c < "$W/www/tg5050-p3-boot.img" | tr -d ' ')
manifest 1.0.0 "$SUM"
printf 'kernel_size %s\nkernel_sha256 %s\nkernel_url tg5050-p3-boot.img\n' "$KSIZE" "$KSUM" >> "$W/www/retronos-tg5050-update.txt"
up check
: > "$W/www/.cut"; up download
check "with a boot image, the system cut short: no boot image staged ($(status))" sh -c "[ ! -f '$DEV/boot-update.img' ] && [ ! -f '$DEV/boot-update.meta' ] && [ -f '$DEV/boot-update.img.next' ] && grep -qx '1.0.0 $KSIZE $KSUM' '$DEV/boot-update.next.meta'"
up download
check "  ...the system done: the boot image beside it with its meta ($(status))" sh -c "[ \"\$(sha256sum '$DEV/boot-update.img' | cut -d' ' -f1)\" = $KSUM ] && grep -qx '1.0.0 $KSIZE $KSUM' '$DEV/boot-update.meta' && [ -f '$DEV/root-update.squashfs' ] && [ ! -f '$DEV/boot-update.img.next' ] && [ ! -f '$DEV/boot-update.next.meta' ]"

up cancel
check "cancel, staged: system and boot image gone, offered again ($(status))" sh -c "[ ! -f '$DEV/root-update.squashfs' ] && [ ! -f '$DEV/boot-update.img' ] && [ ! -f '$DEV/boot-update.meta' ] && head -1 '$ST' | grep -q available"

# Cancel of the download at work
: > "$W/www/.slow"
"$W/zyperos-update" download --card "$W/card" --source "$URL" >/dev/null 2>&1 & DL=$!
i=0; while [ ! -s "$DEV/root-update.squashfs.part" ] && [ $i -lt 100 ]; do sleep 0.1; i=$((i + 1)); done
check "a download at work: shown with a cancel" grep -qx 'cancel yes' "$ST"
up cancel
check "cancel, at work: the download stopped" sh -c "! kill -0 $DL 2>/dev/null"
wait $DL 2>/dev/null
check "  ...its part files and the boot image gone ($(status))" sh -c "[ ! -f '$DEV/root-update.squashfs.part' ] && [ ! -f '$DEV/root-update.squashfs.part.meta' ] && [ ! -f '$DEV/boot-update.img.next' ] && [ ! -f '$DEV/boot-update.img' ] && head -1 '$ST' | grep -q available"
rm -f "$W/www/.slow"

# A restart in the middle: the status still says downloading, the pid file
# names a process that is not this program, no lock held
: > "$W/www/.cut"; up download
sleep 30 & OTHER=$!
echo $OTHER > "$W/card/.userdata/tg5050/update/pid"
printf 'state downloading\nversion 1.0.0\ncancel yes\n' > "$ST"
up download
check "after a restart in the middle: resumed and staged ($(status))" sh -c "[ -f '$DEV/root-update.squashfs' ] && [ -f '$DEV/boot-update.img' ] && head -1 '$ST' | grep -q ready"
echo $OTHER > "$W/card/.userdata/tg5050/update/pid"
up cancel
check "cancel with a stale pid file: no other process stopped" kill -0 $OTHER
check "  ...the staged update gone" sh -c "[ ! -f '$DEV/root-update.squashfs' ] && [ ! -f '$DEV/boot-update.img' ]"
kill $OTHER 2>/dev/null

# A link gone quiet in the middle: stopped by the transfer's timeout
: > "$W/www/.stall"
t0=$(date +%s); up download; t1=$(date +%s)
check "a link gone quiet: the download ends stopped after $((t1 - t0)) s ($(status))" sh -c "head -1 '$ST' | grep -q stopped && [ $((t1 - t0)) -lt 55 ] && [ ! -f '$DEV/root-update.squashfs' ] && [ ! -f '$DEV/boot-update.img' ]"
up download
check "  ...the next try finishes it ($(status))" sh -c "[ -f '$DEV/root-update.squashfs' ] && [ -f '$DEV/boot-update.img' ]"

# Verified p2 (U-Boot env) OTA update via TG5050_P2_DEV
head -c 131072 /dev/zero > "$W/p2.bin"
export TG5050_P2_DEV="$W/p2.bin"
echo 1.0.0 > "$W/card/ZyperOS/VERSION"
python3 - "$W/www/bad-p2.bin" "$W/www/good-p2.bin" <<'PY'
import struct, sys, zlib
body = b"bootcmd=run setargs_mmc boot_normal\x00setargs_mmc=setenv bootargs initcall_blacklist=fts_ts_i2c_init\x00\x00"
body = body.ljust(131072 - 4, b"\x00")
good_crc = zlib.crc32(body) & 0xffffffff
open(sys.argv[2], "wb").write(struct.pack("<I", good_crc) + body)
open(sys.argv[1], "wb").write(struct.pack("<I", good_crc ^ 0xffffffff) + body)
PY
BAD_P2_SHA=$(sha256sum "$W/www/bad-p2.bin" | cut -d' ' -f1)
GOOD_P2_SHA=$(sha256sum "$W/www/good-p2.bin" | cut -d' ' -f1)
manifest 1.0.0 "$SUM"
printf 'p2_size 131072\np2_sha256 %s\np2_url bad-p2.bin\n' "$BAD_P2_SHA" >> "$W/www/retronos-tg5050-update.txt"
up check
check "p2 with corrupt CRC32: offered when p2 differs ($(status))" is available
up download
check "  ...rejected despite matching sha256, p2 untouched ($(status))" sh -c "head -1 '$ST' | grep -q error && [ \"\$(sha256sum '$W/p2.bin' | cut -d' ' -f1)\" != '$BAD_P2_SHA' ]"

manifest 1.0.0 "$SUM"
printf 'p2_size 131072\np2_sha256 %s\np2_url good-p2.bin\n' "$GOOD_P2_SHA" >> "$W/www/retronos-tg5050-update.txt"
up check
check "valid p2 at same version: offered ($(status))" is available
up download
check "  ...downloaded, verified, and flashed to p2 ($(status))" sh -c "cmp -s '$W/www/good-p2.bin' '$W/p2.bin' && [ ! -f '$DEV/p2-update.bin' ] && head -1 '$ST' | grep -q ready"
up check
check "  ...check after p2 flash: up to date ($(status))" is uptodate
unset TG5050_P2_DEV

[ "$fail" = 0 ] && echo "tg5050-update: every case as designed" || { echo "tg5050-update: FAILED"; exit 1; }
