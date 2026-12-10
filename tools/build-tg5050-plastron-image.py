#!/usr/bin/env python3
"""Build a 6 GiB Retronos TG5050 Plastron Stage-1 SD image following KNULLI
Scarab's proven partition-4 ext4 bootstrap -> pivot_root mechanism.

Root cause (proven from Scarab 5.15.147 IKCFG + hardware tests):
  - # CONFIG_BLK_DEV_INITRD is not set (kernel ignores ramdisk & rdinit=).
  - Direct root=PARTUUID=... hung in rootwait on vendor U-Boot / sunxi gpt=1.
  - Scarab boots via U-Boot env root=/dev/mmcblk0p4 init=/init with an 8 MiB
    ext4 bootstrap in partition 4 (ramdisk), where DTB boot_devices binds
    4020000.sdmmc (SD) to mmcblk0 when booting from SD.

This builder keeps the untouched vendor boot chain (boot0, sunxi-package,
partition 3 Android boot image) and Scarab's U-Boot env (adding 'ro' and
loglevel=7), builds a clean 8 MiB ext4 bootstrap in partition 4 that verifies
device/type == SD and pivots into Plastron's read-only SquashFS in partition 5.

Never opens a block device for writing."""
import json
import os
import shutil
import stat
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

SECTOR = 512
BOOT0, PACKAGE = 131072, 16793600
PARTS = [(73728, 10485760), (10559488, 32768), (10592256, 196608),
         (10788864, 16384), (10805248, 1048576)]
SIZE = 6069178368
ENV_SIZE = 131072
P4_SIZE = PARTS[3][1] * SECTOR  # 8 MiB
MARKER_NAME = 'RETROLOG.ID'
MARKER_BODY = 'RETRONOS-TG5050-PLASTRON-BASE-1\n'

BOOTSTRAP_INIT = """#!/bin/sh
BB=/bin/busybox
$BB mount -t proc proc /proc
$BB mount -t sysfs sysfs /sys
$BB mount -t devtmpfs devtmpfs /dev

# Light the bottom-center power LED (sunxi_led0) immediately at early boot
[ -w /sys/class/leds/sunxi_led0g/brightness ] && printf '160\n' > /sys/class/leds/sunxi_led0g/brightness 2>/dev/null || true

STATUS="not_found"
MOUNT_ERR=""
ROOT_DEV=""
UPDATE_STATUS="none"

# Locate removable SD partition 5 (512 MiB root slot) first without mounting yet.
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
    break
done

# Check verified SD FAT partition 1 for a staged Wi-Fi rootfs update
# (.dev/root-update.squashfs), apply to p5 before mounting, and write BOOTP4.LOG.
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
    marker=""
    read -r marker < /mnt/RETROLOG.ID 2>/dev/null || true
    $BB umount /mnt 2>/dev/null || continue
    if [ "$marker" = RETRONOS-TG5050-PLASTRON-BASE-1 ] &&
       $BB mount -t vfat -o rw,sync,nosuid,nodev,noexec "$fatdev" /mnt 2>/dev/null; then
        # Apply user's saved brightness immediately at early boot so splash dims early
        if [ -r /mnt/.userdata/tg5050/boot-brightness ] && [ -w /sys/class/backlight/backlight0/brightness ]; then
            read -r bl < /mnt/.userdata/tg5050/boot-brightness 2>/dev/null || bl=""
            [ -n "$bl" ] && [ "$bl" -ge 15 ] && [ "$bl" -le 255 ] 2>/dev/null && \
                printf '%s\\n' "$bl" > /sys/class/backlight/backlight0/brightness 2>/dev/null || true
        fi
        upd=/mnt/.dev/root-update.squashfs
        if [ -n "$ROOT_DEV" ] && [ -f "$upd" ]; then
            magic=$($BB dd if="$upd" bs=4 count=1 2>/dev/null || true)
            set -- $($BB ls -ln "$upd" 2>/dev/null || true)
            usize=${5:-0}
            if [ "$magic" = hsqs ] && [ "$usize" -gt 0 ] && [ "$usize" -le 536870912 ]; then
                # Amber glow while flashing rootfs update to p5
                [ -w /sys/class/leds/sunxi_led0r/brightness ] && printf '180\n' > /sys/class/leds/sunxi_led0r/brightness 2>/dev/null || true
                [ -w /sys/class/leds/sunxi_led0g/brightness ] && printf '80\n' > /sys/class/leds/sunxi_led0g/brightness 2>/dev/null || true
                if $BB dd if="$upd" of="$ROOT_DEV" bs=1M conv=fsync 2>/dev/null &&
                   [ "$($BB dd if="$ROOT_DEV" bs=4 count=1 2>/dev/null)" = hsqs ]; then
                    $BB rm -f "$upd"
                    UPDATE_STATUS="applied_${usize}"
                else
                    UPDATE_STATUS="write_failed"
                fi
                [ -w /sys/class/leds/sunxi_led0r/brightness ] && printf '0\n' > /sys/class/leds/sunxi_led0r/brightness 2>/dev/null || true
                [ -w /sys/class/leds/sunxi_led0g/brightness ] && printf '160\n' > /sys/class/leds/sunxi_led0g/brightness 2>/dev/null || true
            else
                UPDATE_STATUS="invalid_squashfs"
            fi
        fi
        if [ -n "$ROOT_DEV" ]; then
            if MOUNT_ERR=$($BB mount -t squashfs -o ro "$ROOT_DEV" /new_root 2>&1); then
                if [ -x /new_root/sbin/init ]; then
                    STATUS="mounted_ok"
                else
                    STATUS="no_sbin_init"
                    $BB umount /new_root 2>/dev/null || true
                fi
            else
                STATUS="mount_failed"
            fi
        fi
        {
            printf 'BOOTP4_STATUS=%s\\n' "$STATUS"
            printf 'UPDATE_STATUS=%s\\n' "$UPDATE_STATUS"
            printf 'ROOT_DEV=%s\\n' "$ROOT_DEV"
            printf 'FAT_DEV=%s\\n' "$fatdev"
            printf 'MOUNT_ERR=%s\\n' "$MOUNT_ERR"
            printf '\\n=== /proc/cmdline ===\\n'
            $BB cat /proc/cmdline
            printf '\\n=== /proc/partitions ===\\n'
            $BB cat /proc/partitions
            printf '\\n=== mmc_block ===\\n'
            for p in /sys/class/block/mmcblk*; do
                [ -d "$p" ] || continue
                n=${p##*/}
                t=$($BB cat "$p/device/type" 2>/dev/null || echo "-")
                st=$($BB cat "$p/start" 2>/dev/null || echo "-")
                sz=$($BB cat "$p/size" 2>/dev/null || echo "-")
                printf '%s: type=%s start=%s size=%s\\n' "$n" "$t" "$st" "$sz"
            done
            printf '\\n=== dmesg (tail) ===\\n'
            $BB dmesg 2>&1 | $BB tail -n 120
            printf '\\nBOOTP4_LOG_END\\n'
        } > /mnt/BOOTP4.LOG 2>&1
        $BB sync
        $BB umount /mnt
        break
    fi
done

if [ "$STATUS" = mounted_ok ]; then
    $BB mount -n -o move /dev /new_root/dev
    $BB mount -n -o move /proc /new_root/proc
    $BB mount -n -o move /sys /new_root/sys
    cd /new_root && $BB pivot_root . mnt && exec /sbin/init
fi

b=/sys/class/backlight/backlight0/brightness
if [ -r "$b" ] && [ -w "$b" ] && read -r level < "$b"; then
    case "$level" in
        ''|0|*[!0-9]*) ;;
        *) for pulse in 1 2; do
               printf '0\\n' > "$b" || break
               $BB sleep 1
               printf '%s\\n' "$level" > "$b" || break
               $BB sleep 1
           done
           ;;
    esac
fi
exec </dev/console >/dev/console 2>&1
echo "Retronos TG5050 p4 bootstrap failed: $STATUS ($MOUNT_ERR)"
while :; do /bin/sh -i; done
"""


def require(ok, message):
    if not ok:
        raise SystemExit(message)


def verify_static_aarch64(busybox):
    hdr = subprocess.check_output(['readelf', '-h', str(busybox)], text=True)
    require('Machine:' in hdr and 'AArch64' in hdr, 'BusyBox is not AArch64')
    segs = subprocess.check_output(['readelf', '-lW', str(busybox)], text=True)
    require('INTERP' not in segs and 'DYNAMIC' not in segs, 'BusyBox must be statically linked')


def build_p4_ext4(busybox, work):
    root = Path(work) / 'p4root'
    for sub in ('bin', 'dev', 'proc', 'sys', 'mnt', 'new_root'):
        (root / sub).mkdir(parents=True)
    shutil.copy2(busybox, root / 'bin' / 'busybox')
    os.chmod(root / 'bin' / 'busybox', 0o755)
    os.symlink('busybox', root / 'bin' / 'sh')
    init_path = root / 'init'
    init_path.write_text(BOOTSTRAP_INIT, encoding='ascii')
    os.chmod(init_path, 0o755)
    subprocess.run(['sh', '-n', str(init_path)], check=True)

    p4_img = Path(work) / 'p4.ext4'
    with p4_img.open('xb') as f:
        f.truncate(P4_SIZE)
    subprocess.run(
        ['mkfs.ext4', '-q', '-F', '-O', '^orphan_file,^metadata_csum_seed',
         '-L', 'retronos-boot', '-d', str(root), str(p4_img)],
        check=True,
    )
    data = p4_img.read_bytes()
    require(len(data) == P4_SIZE, 'Unexpected p4 ext4 size')
    return data


def main(reference, busybox, rootfs, output):
    require(not output.exists() and not output.is_symlink(), 'Output already exists')
    for path in (reference, busybox, rootfs):
        require(stat.S_ISREG(path.stat().st_mode), 'Inputs must be regular files')
    require(reference.stat().st_size == SIZE, 'Unexpected reference size')
    verify_static_aarch64(busybox)

    table = json.loads(subprocess.check_output(['sfdisk', '--json', str(reference)]))['partitiontable']
    require(table['label'] == 'gpt' and table['sectorsize'] == SECTOR
            and [(p['start'], p['size']) for p in table['partitions']] == PARTS,
            'Unexpected partition layout')

    rootfs_bytes = rootfs.read_bytes()
    require(rootfs_bytes[:4] == b'hsqs', 'Rootfs is not a SquashFS image')
    require(len(rootfs_bytes) <= PARTS[4][1] * SECTOR, 'Rootfs exceeds 512 MiB partition 5')

    fat, env_pos, boot_pos, p4_pos, root_pos = (p[0] * SECTOR for p in PARTS)
    boot_size = PARTS[2][1] * SECTOR

    with reference.open('rb') as src:
        def read(pos, size):
            src.seek(pos)
            return src.read(size)

        env = read(env_pos, ENV_SIZE)
        require(struct.unpack_from('<I', env)[0] == zlib.crc32(env[4:]), 'Invalid env CRC')
        entries = dict(row.split(b'=', 1) for row in env[4:].split(b'\0\0', 1)[0].split(b'\0'))
        require(entries[b'bootcmd'] == b'run setargs_mmc boot_normal' and
                entries[b'boot_normal'] == b'sunxi_flash read 44000000 boot;bootm 44000000' and
                entries[b'mmc_root'] == b'/dev/mmcblk0p4' and
                entries[b'init'] == b'/init',
                'Unexpected Scarab U-Boot environment')
        entries[b'loglevel'] = b'7'
        cmd = entries[b'setargs_mmc']
        require(b' root=${mmc_root} ' in cmd, 'Unexpected setargs_mmc')
        entries[b'setargs_mmc'] = cmd.replace(b' root=${mmc_root} ', b' root=${mmc_root} ro ')
        body = b'\0'.join(k + b'=' + v for k, v in entries.items()).ljust(ENV_SIZE - 4, b'\0')
        env = struct.pack('<I', zlib.crc32(body)) + body

        boot = read(boot_pos, boot_size)
        require(boot[:8] == b'ANDROID!', 'Expected Android boot image in partition 3')

        raw0 = read(BOOT0, 69632)
        package = read(PACKAGE, 1753088)
        require(raw0[4:12] == b'eGON.BT0' and package.startswith(b'sunxi-package'),
                'Unexpected vendor boot chain')

        with tempfile.TemporaryDirectory(dir=output.parent) as work:
            p4_bytes = build_p4_ext4(busybox, work)
            (output.parent.parent / 'tg5050-p4.ext4').write_bytes(p4_bytes)
            regions = [
                (0, read(0, 34 * SECTOR)),
                (BOOT0, raw0),
                (PACKAGE, package),
                (env_pos, env),
                (boot_pos, boot),
                (p4_pos, p4_bytes),
                (root_pos, rootfs_bytes),
                (SIZE - 34 * SECTOR, read(SIZE - 34 * SECTOR, 34 * SECTOR)),
            ]
            stage = Path(work) / 'plastron-p4.img'
            with stage.open('xb') as dst:
                dst.truncate(SIZE)
                for offset, data in regions:
                    dst.seek(offset)
                    dst.write(data)
            subprocess.run(['mkfs.vfat', '-F', '32', '-n', 'RETRONOS', '--offset', str(PARTS[0][0]),
                            str(stage), str(PARTS[0][1] // 2)], check=True)
            marker = Path(work) / MARKER_NAME
            marker.write_text(MARKER_BODY, encoding='ascii')
            source_fat, target_fat = (f'{p}@@{fat}' for p in (reference, stage))
            subprocess.run(['mcopy', '-s', '-i', source_fat, '::/bat', '::/bootlogo.bmp', work], check=True)
            custom_logo = output.parent.parent / 'tg5050-bootlogo.bmp'
            logo_src = custom_logo if custom_logo.is_file() else Path(work) / 'bootlogo.bmp'
            subprocess.run(['mcopy', '-s', '-i', target_fat, str(Path(work) / 'bat'),
                            str(marker), '::/'], check=True)
            subprocess.run(['mcopy', '-o', '-i', target_fat, str(logo_src), '::/bootlogo.bmp'], check=True)
            subprocess.run(['sgdisk', '-v', str(stage)], check=True)
            with stage.open('rb') as check:
                for offset, data in regions:
                    check.seek(offset)
                    require(check.read(len(data)) == data, f'Image readback mismatch at {offset}')
            output.hardlink_to(stage)
    print(f'Built p4-bootstrap Plastron image: {output}')


if __name__ == '__main__':
    require(len(sys.argv) == 5, f'Usage: {sys.argv[0]} SCARAB.img STATIC_BUSYBOX ROOTFS.squashfs OUTPUT.img')
    main(*(Path(p).absolute() for p in sys.argv[1:]))
