#!/usr/bin/env python3
"""Compact a TG5050 GPT SD image from a legacy 5 GiB p1 layout to a ~796 MiB
layout with a 128 MiB FAT32 boot-resource partition (TG5050BOOT), preserving
Allwinner boot0, sunxi-package, p2..p5 payloads, and GPT partition GUIDs/names.

Layout (512-byte sectors):
  boot0         : byte 131072   (69,632 bytes, eGON.BT0)
  sunxi-package : byte 16793600 (1,753,088 bytes, sunxi-package)
  p1 boot-res   : 73728  .. +262144  (128 MiB FAT32, TG5050BOOT)
  p2 env        : 335872 .. +32768   (16 MiB)
  p3 boot       : 368640 .. +196608  (96 MiB)
  p4 ramdisk    : 565248 .. +16384   (8 MiB)
  p5 userdata   : 581632 .. +1048576 (512 MiB)
  backup GPT    : 34 sectors at tail -> total 1,630,242 sectors (~796 MiB)
"""
import argparse
import os
import struct
import subprocess
import tempfile
import zlib
from pathlib import Path

SECTOR = 512
BOOT0_OFF, BOOT0_LEN = 131072, 69632
PKG_OFF, PKG_LEN = 16793600, 1753088

COMPACT_LAYOUT = [
    ("boot-resource", 73728, 262144),
    ("env", 335872, 32768),
    ("boot", 368640, 196608),
    ("ramdisk", 565248, 16384),
    ("userdata", 581632, 1048576),
]
TOTAL_SECTORS = COMPACT_LAYOUT[-1][1] + COMPACT_LAYOUT[-1][2] + 34


def parse_gpt(f):
    f.seek(SECTOR)
    hdr = f.read(SECTOR)
    sig, _, hsize, _, _, _, _, first_lba, _, disk_guid, ent_lba, num_ent, ent_sz, _ = struct.unpack(
        "<8sIIIIQQQQ16sQIII", hdr[:92]
    )
    if sig != b"EFI PART" or ent_sz != 128 or num_ent < 5:
        raise SystemExit("Invalid GPT header")
    f.seek(ent_lba * SECTOR)
    raw_ents = f.read(num_ent * ent_sz)
    parts = {}
    for i in range(num_ent):
        e = raw_ents[i * 128 : (i + 1) * 128]
        ptype, pguid, pstart, plast, attrs = struct.unpack("<16s16sQQQ", e[:56])
        if pstart == 0 and plast == 0:
            continue
        pname = e[56:128].decode("utf-16le", errors="ignore").rstrip("\x00")
        parts[pname] = {
            "index": i,
            "ptype": ptype,
            "pguid": pguid,
            "start": pstart,
            "size": plast - pstart + 1,
            "attrs": attrs,
            "name_bytes": e[56:128],
        }
    return disk_guid, parts


def build_pmbr(total_sectors):
    mbr = bytearray(SECTOR)
    lba_size = min(0xFFFFFFFF, total_sectors - 1)
    # Protective GPT MBR entry (0xEE)
    struct.pack_into(
        "<B3sB3sII",
        mbr,
        446,
        0x00,
        b"\x00\x02\x00",
        0xEE,
        b"\xFF\xFF\xFF",
        1,
        lba_size,
    )
    mbr[510:512] = b"\x55\xAA"
    return bytes(mbr)


def build_gpt_header(cur_lba, bak_lba, first_usable, last_usable, disk_guid, ent_lba, ent_crc):
    hdr = bytearray(
        struct.pack(
            "<8sIIIIQQQQ16sQIII",
            b"EFI PART",
            0x00010000,
            92,
            0,
            0,
            cur_lba,
            bak_lba,
            first_usable,
            last_usable,
            disk_guid,
            ent_lba,
            128,
            128,
            ent_crc,
        )
    )
    crc = zlib.crc32(hdr[:92]) & 0xFFFFFFFF
    struct.pack_into("<I", hdr, 16, crc)
    return bytes(hdr).ljust(SECTOR, b"\x00")


def copy_region(src_f, src_off, dst_f, dst_off, size):
    buf_sz = 4 * 1024 * 1024
    src_f.seek(src_off)
    dst_f.seek(dst_off)
    rem = size
    while rem > 0:
        chunk = src_f.read(min(buf_sz, rem))
        if not chunk:
            raise SystemExit("Unexpected EOF copying partition payload")
        dst_f.write(chunk)
        rem -= len(chunk)


def install_charge_bmps(p1_fat: Path, charge_bmps: Path) -> None:
    bmps = sorted(p for p in charge_bmps.iterdir() if p.is_file() and p.suffix.lower() == ".bmp")
    if not bmps:
        raise SystemExit(f"No *.bmp files found in {charge_bmps}")
    existing = subprocess.run(
        ["mdir", "-b", "-i", str(p1_fat), "::/bat"],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    if existing.returncode != 0:
        subprocess.run(["mmd", "-i", str(p1_fat), "::/bat"], check=True)
    for bmp in bmps:
        subprocess.run(["mcopy", "-o", "-i", str(p1_fat), str(bmp), "::/bat/"], check=True)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("image", type=Path, help="TG5050 raw disk image to compact in-place")
    ap.add_argument("--bootlogo", type=Path, default=None, help="Optional bootlogo.bmp override")
    ap.add_argument("--charge-bmps", type=Path, default=None, help="Optional dir of U-Boot bat/*.bmp assets")
    args = ap.parse_args()

    img = args.image.resolve()
    with img.open("rb") as f:
        disk_guid, parts = parse_gpt(f)
        for name, _, _ in COMPACT_LAYOUT:
            if name not in parts:
                raise SystemExit(f"Missing GPT partition {name!r}")

        if (
            [(parts[n]["start"], parts[n]["size"]) for n, _, _ in COMPACT_LAYOUT]
            == [(s, sz) for _, s, sz in COMPACT_LAYOUT]
            and img.stat().st_size == TOTAL_SECTORS * SECTOR
        ):
            if args.charge_bmps and args.charge_bmps.is_dir():
                p1_start, p1_sectors = COMPACT_LAYOUT[0][1], COMPACT_LAYOUT[0][2]
                with tempfile.TemporaryDirectory(dir=img.parent) as work:
                    p1_fat = Path(work) / "p1.fat"
                    with p1_fat.open("wb") as pf:
                        copy_region(f, p1_start * SECTOR, pf, 0, p1_sectors * SECTOR)
                    install_charge_bmps(p1_fat, args.charge_bmps)
                    with p1_fat.open("rb") as pf, img.open("r+b") as out:
                        copy_region(pf, 0, out, p1_start * SECTOR, p1_sectors * SECTOR)
                print(f"compact-tg5050-image: updated bat/*.bmp on {img.name} (already compact)")
                return
            print(f"compact-tg5050-image: {img.name} is already compact ({TOTAL_SECTORS * SECTOR} bytes)")
            return

        f.seek(BOOT0_OFF)
        boot0 = f.read(BOOT0_LEN)
        f.seek(PKG_OFF)
        pkg = f.read(PKG_LEN)
        if boot0[4:12] != b"eGON.BT0" or not pkg.startswith(b"sunxi-package"):
            raise SystemExit("Invalid Allwinner boot0/sunxi-package headers")

        with tempfile.TemporaryDirectory(dir=img.parent) as work:
            work_path = Path(work)
            stage = work_path / "compact.img"
            with stage.open("wb") as out:
                out.truncate(TOTAL_SECTORS * SECTOR)
                out.seek(BOOT0_OFF)
                out.write(boot0)
                out.seek(PKG_OFF)
                out.write(pkg)
                for name, new_start, new_size in COMPACT_LAYOUT[1:]:
                    src_p = parts[name]
                    if src_p["size"] != new_size:
                        raise SystemExit(f"Unexpected {name} size {src_p['size']} != {new_size}")
                    copy_region(f, src_p["start"] * SECTOR, out, new_start * SECTOR, new_size * SECTOR)

                ents = bytearray(128 * 128)
                for idx, (name, new_start, new_size) in enumerate(COMPACT_LAYOUT):
                    src_p = parts[name]
                    struct.pack_into(
                        "<16s16sQQQ72s",
                        ents,
                        idx * 128,
                        src_p["ptype"],
                        src_p["pguid"],
                        new_start,
                        new_start + new_size - 1,
                        src_p["attrs"],
                        src_p["name_bytes"],
                    )
                ent_crc = zlib.crc32(ents) & 0xFFFFFFFF
                first_usable = COMPACT_LAYOUT[0][1]
                last_usable = TOTAL_SECTORS - 34

                out.seek(0)
                out.write(build_pmbr(TOTAL_SECTORS))
                out.seek(SECTOR)
                out.write(build_gpt_header(1, TOTAL_SECTORS - 1, first_usable, last_usable, disk_guid, 2, ent_crc))
                out.seek(2 * SECTOR)
                out.write(ents)

                out.seek((TOTAL_SECTORS - 33) * SECTOR)
                out.write(ents)
                out.seek((TOTAL_SECTORS - 1) * SECTOR)
                out.write(
                    build_gpt_header(
                        TOTAL_SECTORS - 1, 1, first_usable, last_usable, disk_guid, TOTAL_SECTORS - 33, ent_crc
                    )
                )

            p1_start, p1_sectors = COMPACT_LAYOUT[0][1], COMPACT_LAYOUT[0][2]
            p1_fat = work_path / "p1.fat"
            with p1_fat.open("wb") as pf:
                pf.truncate(p1_sectors * SECTOR)
            subprocess.run(
                ["mkfs.vfat", "-F", "32", "-s", "2", "-n", "TG5050BOOT", str(p1_fat)],
                check=True,
                stdout=subprocess.DEVNULL,
            )

            src_fat = f"{img}@@{parts['boot-resource']['start'] * SECTOR}"
            boot_files = work_path / "bootfiles"
            boot_files.mkdir()
            entries = subprocess.check_output(["mdir", "-b", "-i", src_fat, "::/"], text=True).splitlines()
            for entry in entries:
                entry = entry.strip()
                if entry:
                    subprocess.run(["mcopy", "-n", "-s", "-i", src_fat, entry, str(boot_files)], check=True)
            if args.bootlogo and args.bootlogo.is_file():
                (boot_files / "bootlogo.bmp").write_bytes(args.bootlogo.read_bytes())
            if not (boot_files / "RETROLOG.ID").is_file():
                raise SystemExit("Missing RETROLOG.ID in source boot-resource partition")
            for p in sorted(boot_files.iterdir()):
                subprocess.run(["mcopy", "-o", "-s", "-i", str(p1_fat), str(p), "::/"], check=True)
            if args.charge_bmps and args.charge_bmps.is_dir():
                install_charge_bmps(p1_fat, args.charge_bmps)

            with p1_fat.open("rb") as pf, stage.open("r+b") as out:
                copy_region(pf, 0, out, p1_start * SECTOR, p1_sectors * SECTOR)

            subprocess.run(["sgdisk", "-v", str(stage)], check=True, stdout=subprocess.DEVNULL)
            os.replace(stage, img)
            print(f"compact-tg5050-image: compacted {img.name} -> {TOTAL_SECTORS * SECTOR} bytes (128 MiB TG5050BOOT)")


if __name__ == "__main__":
    main()
