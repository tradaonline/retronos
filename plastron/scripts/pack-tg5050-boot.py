#!/usr/bin/env python3
"""Pack a compiled ARM64 TG5050 Linux Image into an ANDROID! p3 boot image.

Reuses the verified 2048-byte ANDROID! header layout and vendor 2.6 MiB ramdisk
from an existing TG5050 p3 boot image or full SD image, updating kernel size and
SHA-1 boot_id cleanly without touching any block device.
"""
import hashlib
import os
import stat
import struct
import sys
import tempfile
from pathlib import Path

PAGE = 2048
BOOT_PART_OFFSET = 10592256 * 512
BOOT_PART_MAX_BYTES = 196608 * 512


def require(ok, msg):
    if not ok:
        raise SystemExit(f"pack-tg5050-boot: {msg}")


def aligned(size):
    return (size + PAGE - 1) // PAGE * PAGE


def boot_id(kernel, ramdisk):
    return hashlib.sha1(
        kernel
        + struct.pack("<I", len(kernel))
        + ramdisk
        + struct.pack("<II", len(ramdisk), 0)
    ).digest()


def find_boot_offset(base_path):
    with base_path.open("rb") as f:
        f.seek(512)
        hdr = f.read(512)
        if hdr[:8] == b"EFI PART":
            ent_lba, num_ent, ent_sz = struct.unpack_from("<QII", hdr, 72)
            f.seek(ent_lba * 512)
            ents = f.read(num_ent * ent_sz)
            for i in range(num_ent):
                e = ents[i * ent_sz : (i + 1) * ent_sz]
                pstart, plast = struct.unpack_from("<QQ", e, 32)
                if pstart == 0 and plast == 0:
                    continue
                name = e[56:128].decode("utf-16le", errors="ignore").rstrip("\x00")
                if name == "boot":
                    return pstart * 512
    return BOOT_PART_OFFSET


def extract_template(base_path):
    with base_path.open("rb") as src:
        head = src.read(8)
        base_off = 0 if head == b"ANDROID!" else find_boot_offset(base_path)
        src.seek(base_off)
        header = bytearray(src.read(PAGE))
        require(len(header) == PAGE and header[:8] == b"ANDROID!",
                f"{base_path}: missing ANDROID! header at offset {base_off}")
        k, _ka, r, _ra, sec, _sa, _tags, pg, ver, _ = struct.unpack_from("<10I", header, 8)
        require((sec, pg, ver) == (0, PAGE, 0) and r > 0,
                f"{base_path}: unexpected header params (sec={sec} pg={pg} ver={ver} r={r})")
        src.seek(base_off + PAGE)
        orig_kernel = src.read(k)
        src.seek(base_off + PAGE + aligned(k))
        ramdisk = src.read(r)
        require(len(orig_kernel) == k and len(ramdisk) == r,
                f"{base_path}: truncated boot partition")
        require(header[576:596] == boot_id(orig_kernel, ramdisk),
                f"{base_path}: ANDROID! boot_id verification failed")
        return header, ramdisk


def main(kernel_path, base_path, out_path):
    for p in (kernel_path, base_path):
        require(stat.S_ISREG(p.stat().st_mode), f"not a regular file: {p}")

    kernel = kernel_path.read_bytes()
    require(1024 * 1024 <= len(kernel) <= 64 * 1024 * 1024,
            f"unexpected kernel size: {len(kernel)}")
    require(kernel[0x38:0x3C] == b"ARMd",
            f"{kernel_path}: missing ARM64 Image magic")

    header, ramdisk = extract_template(base_path)
    struct.pack_into("<I", header, 8, len(kernel))
    header[576:596] = boot_id(kernel, ramdisk)
    boot = (
        bytes(header)
        + kernel.ljust(aligned(len(kernel)), b"\0")
        + ramdisk.ljust(aligned(len(ramdisk)), b"\0")
    )
    require(len(boot) <= BOOT_PART_MAX_BYTES,
            f"packed boot image ({len(boot)}) exceeds p3 limit ({BOOT_PART_MAX_BYTES})")

    out_path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=".boot-", dir=out_path.parent)
    try:
        with os.fdopen(fd, "wb") as dst:
            dst.write(boot)
            dst.flush()
            os.fsync(dst.fileno())
        os.chmod(tmp_name, 0o644)
        os.replace(tmp_name, out_path)
    except BaseException:
        if os.path.exists(tmp_name):
            os.unlink(tmp_name)
        raise

    sha = hashlib.sha256(boot).hexdigest()
    print(
        f"pack-tg5050-boot: kernel={len(kernel)} ramdisk={len(ramdisk)} "
        f"total={len(boot)} sha256={sha} -> {out_path}"
    )


if __name__ == "__main__":
    require(len(sys.argv) == 4, f"Usage: {sys.argv[0]} KERNEL_IMAGE BASE_BOOT_OR_IMG OUT_BOOT_IMG")
    main(*(Path(a).resolve() for a in sys.argv[1:]))
