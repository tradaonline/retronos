# Retronos — TrimUI Smart Pro S (TG5050)

Local development branch of ZyperOS at `b6e62e1a89ca070b402ab92c099f758d83d2aeba`. Keep the shelf and launcher UX, Diatom integration, and Plastron build system. Reuse upstream Smart Pro's build conventions, not its A133 board files or hardware settings. No public release, upstream OTA, or on-device writes during this checkpoint.

## Boot reference (read-only)

- [KNULLI Scarab 20260511](https://github.com/knulli-cfw/knulli-linux/releases/tag/20260511): `knulli-t527-trimui-smart-pro-s-scarab-20260511.img.gz`, verified SHA-256 `965f0d053bf3abee10867ad5527454926ceeed165ff5ab09276ae54ab64f46d6`.
- Inspect the decompressed file: `python3 tools/audit-tg5050-reference.py ../retrox/reference/knulli-t527-trimui-smart-pro-s-scarab-20260511.img` (requires Linux `sfdisk`). No block devices, mounts or root needed.
- Boot0 offset `131072`; `sunxi-package` offset `16793600`; first FAT begins at `37748736`; partition 3 contains an Android boot image with a 5.15.147 kernel; partition 4 (`ramdisk`, 8 MiB) is an ext4 filesystem; partition 5 (`userdata`, 512 MiB) has GPT `PARTUUID=9d103d1f-c53e-412f-9f37-a4ce65a3bc00`. The environment uses `sunxi_flash read … boot` and `bootm`, not an extlinux or boot.scr flow.
- **Proven kernel constraint (IKCFG in Scarab 5.15.147):** `# CONFIG_BLK_DEV_INITRD is not set`, `CONFIG_EFI_PARTITION=y`, `CONFIG_SQUASHFS=y`, `CONFIG_SQUASHFS_LZ4=y`, `CONFIG_VFAT_FS=y`, `CONFIG_AW_MMC=y`. Because `CONFIG_BLK_DEV_INITRD` is disabled, the vendor 5.15.147 kernel ignores any initramfs in the Android boot image and ignores `rdinit=/init`. Booting Plastron on this kernel must use direct block root via `root=PARTUUID=<p5-uuid> rootfstype=squashfs ro rootwait init=/sbin/init` (never hard-coded `mmcblk0`, so eMMC is never mounted).
- **Do not copy the environment unexamined.** Its on-disk `mmc_root` is `/dev/mmcblk0p4`; stock evidence identifies `mmcblk0` as eMMC. Reference init can remount a normal root writable. Effective runtime mapping must be proved, not inferred from the baked env. Do not run the reference init for the Retronos probe.

## RAM-only probe

Build with `sh tools/build-tg5050-probe.sh STATIC_AARCH64_BUSYBOX OUTPUT.cpio.gz`. The output contains only BusyBox, `/init` and virtual filesystem mount points. `/init` mounts `/dev`, `/proc`, and `/sys`, pulses `/sys/class/backlight/backlight0/brightness` three times (only when already lit, restoring the original level) as a visible init milestone, then prints `/proc/cmdline` and `/proc/mounts` on `/dev/console`. Verified archive membership, shell syntax, rejection of a host ELF, refusal to overwrite an existing archive, and blink behavior (`python3 tools/check-tg5050-blink.py tools/build-tg5050-probe.sh`). The archive alone is not a boot image.

Package it with `python3 tools/build-tg5050-probe-image.py SCARAB.img PROBE.cpio.gz OUTPUT.img` (or `tools/build-tg5050-2g-probe.py` for the 2 GiB shrunk GPT variant). The builder keeps the reference GPT offsets and vendor boot binaries, repacks the Android boot header with the RAM-only init, and removes Linux root/partition arguments from the SD environment. Its FAT partition includes only boot and charging artwork, not the KNULLI system or update payload. The file remains sparse until written to media. This is a diagnostic image, not a Plastron installation; it has not booted on TG5050.

## Plastron bring-up staging

Stage 1 Plastron base rootfs scaffolding lives in `plastron/buildroot/board/tg5050/` (`FLAVOR=tg5050-base`, `make -C plastron tg5050-base`). It builds an `aarch64` Cortex-A55 glibc SquashFS rootfs against Linux 5.15 headers without guessing unverified TG5050 hardware facts or mounting eMMC. See [RETRONOS-PLASTRON.md](RETRONOS-PLASTRON.md) for the hardware audit gates and integration order.

## Next hardware gate

Preserve the matched boot package/kernel bundle while proving a minimal initramfs that reaches console without mounting any internal storage or starting stock services. Resolve the actual SD via its identity and removable MMC type before any SD rootfs mount; do not fall back to hard-coded device indexes. Use only a separate test card. Capture boot source and `/proc/mounts`; verify cold boot back to stock after removing the test card. No performance modes or stress testing until stock thermal behavior is pinned. Only then integrate Plastron rootfs, vendor graphics/input and the launcher.

Before distribution: replace upstream marks listed in `NOTICE`, preserve project and dependency licenses and source obligations, and use no upstream update/support endpoint. Vendor binaries remain local pending redistribution review.
