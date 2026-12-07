#!/bin/sh
# Build a minimal dynamic-SD rootswitch initramfs for Retronos TG5050.
# Mounts only a removable SD card's partition 5 (exact geometry, read-only
# squashfs) and switches root to Plastron /sbin/init. Never touches eMMC.
# Writes a diagnostic log (ROOTSW.LOG) to the verified SD FAT partition
# (device/type == SD, exact p1 geometry, matching RETROLOG.ID) so bring-up
# can be verified without UART.
set -eu
[ "$#" -eq 2 ] || { echo "usage: $0 STATIC_AARCH64_BUSYBOX OUTPUT.cpio.gz" >&2; exit 2; }
[ -f "$1" ] && [ ! -e "$2" ] && [ ! -L "$2" ] || exit 2
LC_ALL=C readelf -h "$1" | grep -q 'Machine:.*AArch64'
segments=$(LC_ALL=C readelf -lW "$1")
case "$segments" in *INTERP*|*DYNAMIC*) exit 2;; esac
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
mkdir "$root/bin" "$root/dev" "$root/proc" "$root/sys" "$root/newroot" "$root/mnt"
install -m 0755 "$1" "$root/bin/busybox"
ln -s busybox "$root/bin/sh"
tee "$root/init" >/dev/null <<'INIT'
#!/bin/sh
BB=/bin/busybox
$BB mount -t devtmpfs devtmpfs /dev || exec /bin/sh
$BB mount -t proc proc /proc || exec /bin/sh
$BB mount -t sysfs sysfs /sys || exec /bin/sh

STATUS="not_found"
MOUNT_ERR=""
ROOT_DEV=""

find_and_mount_sd_root() {
    for part in /sys/class/block/mmcblk*p5; do
        [ -r "$part/partition" ] || continue
        name=${part##*/}
        disk=${name%p5}
        read -r kind < "/sys/class/block/$disk/device/type" 2>/dev/null || continue
        [ "$kind" = SD ] || continue
        read -r start < "$part/start" 2>/dev/null || continue
        read -r size < "$part/size" 2>/dev/null || continue
        [ "$start:$size" = 10805248:1048576 ] || continue
        ROOT_DEV="/dev/$name"
        if MOUNT_ERR=$($BB mount -t squashfs -o ro "$ROOT_DEV" /newroot 2>&1); then
            if [ -x /newroot/sbin/init ]; then
                STATUS="mounted_ok"
                return 0
            fi
            STATUS="no_sbin_init"
            $BB umount /newroot 2>/dev/null || true
        else
            STATUS="mount_failed"
        fi
    done
    return 1
}

save_rootsw_log() {
    for part in /sys/class/block/mmcblk*p1; do
        [ -r "$part/partition" ] || continue
        name=${part##*/}
        disk=${name%p1}
        read -r kind < "/sys/class/block/$disk/device/type" 2>/dev/null || continue
        [ "$kind" = SD ] || continue
        read -r start < "$part/start" 2>/dev/null || continue
        read -r size < "$part/size" 2>/dev/null || continue
        [ "$start:$size" = 73728:10485760 ] || continue
        fatdev="/dev/$name"
        $BB mount -t vfat -o ro,nosuid,nodev,noexec "$fatdev" /mnt 2>/dev/null || continue
        if read -r marker < /mnt/RETROLOG.ID 2>/dev/null &&
           [ "$marker" = RETRONOS-TG5050-PLASTRON-BASE-1 ] &&
           $BB mount -t vfat -o remount,rw,sync,nosuid,nodev,noexec "$fatdev" /mnt 2>/dev/null; then
            {
                printf 'ROOTSW_STATUS=%s\n' "$STATUS"
                printf 'ROOT_DEV=%s\n' "$ROOT_DEV"
                printf 'FAT_DEV=%s\n' "$fatdev"
                printf 'MOUNT_ERR=%s\n' "$MOUNT_ERR"
                printf '\n=== /proc/cmdline ===\n'
                $BB cat /proc/cmdline
                printf '\n=== /proc/partitions ===\n'
                $BB cat /proc/partitions
                printf '\n=== /proc/filesystems ===\n'
                $BB cat /proc/filesystems
                printf '\n=== mmc_block ===\n'
                for p in /sys/class/block/mmcblk*; do
                    [ -d "$p" ] || continue
                    n=${p##*/}
                    t=$($BB cat "$p/device/type" 2>/dev/null || echo "-")
                    st=$($BB cat "$p/start" 2>/dev/null || echo "-")
                    sz=$($BB cat "$p/size" 2>/dev/null || echo "-")
                    printf '%s: type=%s start=%s size=%s\n' "$n" "$t" "$st" "$sz"
                done
                printf '\n=== /newroot/sbin ===\n'
                $BB ls -la /newroot/sbin 2>&1 || true
                printf '\n=== dmesg (tail) ===\n'
                $BB dmesg 2>&1 | $BB tail -n 120
                printf '\nROOTSW_LOG_END\n'
            } > /mnt/ROOTSW.LOG 2>&1
            $BB sync
            $BB umount /mnt
            return 0
        fi
        $BB umount /mnt 2>/dev/null || true
    done
    return 1
}

blink_n() {
    count=$1
    b=/sys/class/backlight/backlight0/brightness
    if [ -r "$b" ] && [ -w "$b" ] && read -r level < "$b"; then
        case "$level" in
            ''|0|*[!0-9]*) ;;
            *) i=0
               while [ "$i" -lt "$count" ]; do
                   printf '0\n' > "$b" || break
                   $BB sleep 1
                   printf '%s\n' "$level" > "$b" || break
                   $BB sleep 1
                   i=$((i + 1))
               done
               ;;
        esac
    fi
}

found=0
for attempt in 0 1 2 3 4 5 6 7 8 9; do
    if find_and_mount_sd_root; then
        found=1
        break
    fi
    $BB sleep 1
done

save_rootsw_log || true

if [ "$found" = 1 ]; then
    blink_n 1
    $BB mount -n -o move /dev /newroot/dev
    $BB umount /proc
    $BB umount /sys
    exec $BB switch_root /newroot /sbin/init
fi

blink_n 2
exec </dev/console >/dev/console 2>&1
echo "Retronos TG5050 rootswitch failed: $STATUS ($MOUNT_ERR)"
$BB cat /proc/cmdline /proc/partitions
while :; do /bin/sh -i; done
INIT
chmod 0755 "$root/init"
(cd "$root"; printf '%s\n' . init bin bin/busybox bin/sh dev proc sys newroot mnt | cpio --quiet -o -H newc --owner=0:0) > "$root/rootswitch.cpio"
(set -C; gzip -n < "$root/rootswitch.cpio" > "$2")
