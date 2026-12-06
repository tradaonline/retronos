#!/bin/sh
# Build a RAM-only diagnostic initramfs. Never writes to disk devices.
set -eu
[ "$#" -eq 2 ] || { echo "usage: $0 STATIC_AARCH64_BUSYBOX OUTPUT.cpio.gz" >&2; exit 2; }
[ -f "$1" ] && [ ! -e "$2" ] && [ ! -L "$2" ] || exit 2
LC_ALL=C readelf -h "$1" | grep -q 'Machine:.*AArch64'
segments=$(LC_ALL=C readelf -lW "$1")
case "$segments" in *INTERP*|*DYNAMIC*) exit 2;; esac
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
mkdir "$root/bin" "$root/dev" "$root/proc" "$root/sys"
install -m 0755 "$1" "$root/bin/busybox"
ln -s busybox "$root/bin/sh"
tee "$root/init" >/dev/null <<'INIT'
#!/bin/sh
/bin/busybox mount -t devtmpfs devtmpfs /dev || exec /bin/sh
exec </dev/console >/dev/console 2>&1
/bin/busybox mount -t proc proc /proc
/bin/busybox mount -t sysfs sysfs /sys
echo 'Retronos TG5050 probe: RAM only; no storage mounted'
/bin/busybox cat /proc/cmdline /proc/mounts
while :; do /bin/sh -i; done
INIT
chmod 0755 "$root/init"
(cd "$root"; printf '%s\n' . init bin bin/busybox bin/sh dev proc sys | cpio --quiet -o -H newc --owner=0:0) > "$root/probe.cpio"
(set -C; gzip -n < "$root/probe.cpio" > "$2")
