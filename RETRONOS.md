# Retronos — TrimUI Smart Pro S (TG5050)

Local development branch of ZyperOS at `b6e62e1a89ca070b402ab92c099f758d83d2aeba`. Keep the shelf and launcher UX, Diatom integration, and Plastron build system. Reuse upstream Smart Pro's build conventions, not its A133 board files or hardware settings. No public release, upstream OTA, or on-device writes during this checkpoint.

## Boot reference (read-only)

- [KNULLI Scarab 20260511](https://github.com/knulli-cfw/knulli-linux/releases/tag/20260511): `knulli-t527-trimui-smart-pro-s-scarab-20260511.img.gz`, verified SHA-256 `965f0d053bf3abee10867ad5527454926ceeed165ff5ab09276ae54ab64f46d6`.
- Inspect the decompressed file: `python3 tools/audit-tg5050-reference.py ../retrox/reference/knulli-t527-trimui-smart-pro-s-scarab-20260511.img` (requires Linux `sfdisk`). No block devices, mounts or root needed.
- Boot0 offset `131072`; `sunxi-package` offset `16793600`; first FAT begins at `37748736`; partition 3 contains an Android boot image with a kernel and gzip initramfs. The environment uses `sunxi_flash read … boot` and `bootm`, not an extlinux or boot.scr flow.
- **Do not copy the environment unexamined.** Its on-disk `mmc_root` is `/dev/mmcblk0p4`; stock evidence identifies `mmcblk0` as eMMC. Reference init can remount a normal root writable. Effective runtime mapping must be proved, not inferred from the baked env. Do not run the reference init for the Retronos probe.

## RAM-only probe

Build with `sh tools/build-tg5050-probe.sh STATIC_AARCH64_BUSYBOX OUTPUT.cpio.gz`. The output contains only BusyBox, `/init` and virtual filesystem mount points. Verified archive membership, shell syntax, rejection of a host ELF, and refusal to overwrite an existing archive. The archive alone is not a boot image.

Package it with `python3 tools/build-tg5050-probe-image.py SCARAB.img PROBE.cpio.gz OUTPUT.img`. The builder keeps the reference GPT offsets and vendor boot binaries, repacks the Android boot header with the RAM-only init, and removes Linux root/partition arguments from the SD environment. Its FAT partition includes only boot and charging artwork, not the KNULLI system or update payload. The file remains sparse until written to media. This is a diagnostic image, not a Plastron installation; it has not booted on TG5050.

## Next hardware gate

Preserve the matched boot package/kernel bundle while proving a minimal initramfs that reaches console without mounting any internal storage or starting stock services. Resolve the actual SD via its identity and removable MMC type before any SD rootfs mount; do not fall back to hard-coded device indexes. Use only a separate test card. Capture boot source and `/proc/mounts`; verify cold boot back to stock after removing the test card. No performance modes or stress testing until stock thermal behavior is pinned. Only then integrate Plastron rootfs, vendor graphics/input and the launcher.

Before distribution: replace upstream marks listed in `NOTICE`, preserve project and dependency licenses and source obligations, and use no upstream update/support endpoint. Vendor binaries remain local pending redistribution review.
