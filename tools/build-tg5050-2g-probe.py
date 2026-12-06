#!/usr/bin/env python3
"""Build a local SD probe from the pinned Scarab reference. Never opens a device for writing."""
import hashlib
import json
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
TARGET_SIZE = 2 << 30
ENV_SIZE = 131072
PAGE = 2048


def require(ok, message):
    if not ok:
        raise SystemExit(message)


def boot_id(kernel, ramdisk):
    return hashlib.sha1(kernel + struct.pack('<I', len(kernel)) + ramdisk
                        + struct.pack('<II', len(ramdisk), 0)).digest()


def aligned(size):
    return (size + PAGE - 1) // PAGE * PAGE


def main(reference, probe, output):
    require(not output.exists() and not output.is_symlink(), 'Output already exists')
    for path in (reference, probe):
        require(stat.S_ISREG(path.stat().st_mode), 'Inputs must be regular files')
    require(reference.stat().st_size == SIZE, 'Unexpected reference size')
    table = json.loads(subprocess.check_output(['sfdisk', '--json', str(reference)]))['partitiontable']
    require(table['label'] == 'gpt' and table['sectorsize'] == SECTOR
            and [(p['start'], p['size']) for p in table['partitions']] == PARTS,
            'Unexpected partition layout')
    require(0 < probe.stat().st_size < 8 * 1024 * 1024, 'Unexpected probe size')
    subprocess.run(['gzip', '-t', str(probe)], check=True)
    listing = subprocess.check_output(['bsdtar', '-tf', str(probe)], text=True).splitlines()
    require(sorted(listing) == sorted('. init bin bin/busybox bin/sh dev proc sys'.split()),
            'Not a Retronos RAM probe archive')
    ram = probe.read_bytes()
    sizes = [1 << 21, *(n for _, n in PARTS[1:4])]
    starts = [PARTS[0][0]]
    for n in sizes:
        starts.append(starts[-1] + n)
    sizes.append(TARGET_SIZE // SECTOR - 2048 - starts[-1])
    require(sizes[-1] > 0, 'Partitions do not fit 2 GiB')
    fat, env_pos, boot_pos = (p[0] * SECTOR for p in PARTS[:3])
    with reference.open('rb') as src:
        def read(pos, size):
            src.seek(pos)
            return src.read(size)

        env = read(env_pos, ENV_SIZE)
        require(struct.unpack_from('<I', env)[0] == zlib.crc32(env[4:]), 'Invalid env CRC')
        entries = dict(row.split(b'=', 1) for row in env[4:].split(b'\0\0', 1)[0].split(b'\0'))
        require(entries[b'bootcmd'] == b'run setargs_mmc boot_normal' and
                entries[b'boot_normal'] == b'sunxi_flash read 44000000 boot;bootm 44000000',
                'Unexpected U-Boot command')
        entries[b'loglevel'] = b'7'
        cmd = entries[b'setargs_mmc']
        require(b' root=${mmc_root}' in cmd and b' partitions=${partitions}' in cmd,
                'Unexpected boot arguments')
        entries[b'setargs_mmc'] = cmd.replace(b' root=${mmc_root}', b'').replace(
            b' partitions=${partitions}', b'').replace(b' init=${init}', b' rdinit=/init')
        del entries[b'mmc_root']
        del entries[b'partitions']
        body = b'\0'.join(k + b'=' + v for k, v in entries.items()).ljust(ENV_SIZE - 4, b'\0')
        env = struct.pack('<I', zlib.crc32(body)) + body

        header = bytearray(read(boot_pos, PAGE))
        k, _, r, _, second, _, _, page, version, _ = struct.unpack_from('<10I', header, 8)
        require(header[:8] == b'ANDROID!' and (second, page, version) == (0, PAGE, 0)
                and PAGE + aligned(k) + aligned(r) <= PARTS[2][1] * SECTOR,
                'Unexpected Android boot header')
        kernel = read(boot_pos + PAGE, k)
        require(header[576:596] == boot_id(kernel, read(boot_pos + PAGE + aligned(k), r)),
                'Reference Android boot ID mismatch')
        struct.pack_into('<I', header, 16, len(ram))
        header[576:596] = boot_id(kernel, ram)
        boot = header + kernel.ljust(aligned(k), b'\0') + ram.ljust(aligned(len(ram)), b'\0')
        require(len(boot) <= PARTS[2][1] * SECTOR, 'Probe exceeds boot partition')
        raw0 = read(BOOT0, 69632)
        package = read(PACKAGE, 1753088)
        require(raw0[4:12] == b'eGON.BT0' and package.startswith(b'sunxi-package'),
                'Unexpected vendor boot chain')
        regions = [(BOOT0, raw0), (PACKAGE, package), (starts[1] * SECTOR, env),
                   (starts[2] * SECTOR, boot)]

    # ponytail: diagnostic only; persistent filesystems and OTA sizing belong to the install image.
    with tempfile.TemporaryDirectory(dir=output.parent) as work:
        stage = Path(work) / 'probe.img'
        with stage.open('xb') as dst:
            dst.truncate(TARGET_SIZE)
        layout = 'label: gpt\n\n' + ''.join(
            f'start={start}, size={count}, type={p["type"]}, name="{p["name"]}"\n'
            for start, count, p in zip(starts, sizes, table['partitions'], strict=True))
        subprocess.run(['sfdisk', str(stage)], input=layout, text=True, check=True)
        with stage.open('r+b') as dst:
            for offset, data in regions:
                dst.seek(offset)
                dst.write(data)
        subprocess.run(['mkfs.vfat', '-F', '32', '-n', 'RETRONOS', '--offset', str(PARTS[0][0]),
                        str(stage), str(sizes[0] // 2)], check=True)
        source_fat, target_fat = (f'{p}@@{fat}' for p in (reference, stage))
        subprocess.run(['mcopy', '-s', '-i', source_fat, '::/bat', '::/bootlogo.bmp', work], check=True)
        subprocess.run(['mcopy', '-s', '-i', target_fat, str(Path(work) / 'bat'),
                        str(Path(work) / 'bootlogo.bmp'), '::/'], check=True)
        subprocess.run(['sgdisk', '-v', str(stage)], check=True)
        with stage.open('rb') as check:
            for offset, data in regions:
                check.seek(offset)
                require(check.read(len(data)) == data, f'Image readback mismatch at {offset}')
        output.hardlink_to(stage)


if __name__ == '__main__':
    require(len(sys.argv) == 4, f'Usage: {sys.argv[0]} SCARAB.img PROBE.cpio.gz OUTPUT.img')
    main(*(Path(p).absolute() for p in sys.argv[1:]))