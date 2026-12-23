#!/bin/sh
# tools/tg5050-datapart-check.sh: the TG5050 storage partition manager
# (plastron/buildroot/board/tg5050/rootfs-overlay-ui/usr/sbin/tg5050-datapart)
# over a made-up /sys and plain folders for p1 and p6, with mount/sfdisk/df
# stood in by shell functions:
#   - p6 placed after p5 on a 4 MiB boundary, nothing when too small
#   - an existing p6 found by its GPT name
#   - a legacy p1's data: p6 made only when it can hold it all
#   - the move: complete copy, marker, then removal from p1; a failed copy
#     keeps the data on p1; a removal cut short is finished next boot
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DP=$ROOT/plastron/buildroot/board/tg5050/rootfs-overlay-ui/usr/sbin/tg5050-datapart
T=$(mktemp -d "${TMPDIR:-/tmp}/tg5050-datapart-check.XXXXXX")
fails=0
ok() { echo "  ok   $1"; }
bad() { echo "  FAIL $1"; fails=$((fails + 1)); }

SYS=$T/sys
# disk NAME SECTORS
disk() { mkdir -p "$SYS/class/block/$1/device"; echo SD > "$SYS/class/block/$1/device/type"; echo "$2" > "$SYS/class/block/$1/size"; }
# part DISK N NAME START SIZE
part() {
	d=$SYS/class/block/$1p$2
	mkdir -p "$d"
	printf 'MAJOR=179\nPARTN=%s\nPARTNAME=%s\n' "$2" "$3" > "$d/uevent"
	echo "$4" > "$d/start"; echo "$5" > "$d/size"; echo "$2" > "$d/partition"
}
# Compact image layout on a 16 GB card (31116288 sectors)
disk mmcblk1 31116288
part mmcblk1 1 boot-resource 73728 262144
part mmcblk1 5 userdata 581632 1048576

run() {
	(
		DATAPART_TEST=1 TG5050_SYS=$SYS TG5050_DEV=$T/dev TG5050_BOOT=$T/p1 TG5050_SDCARD=$T/p6 TG5050_BOOT_BAT_SRC=${TG5050_BOOT_BAT_SRC:-$T/bat-src} KMSG=$T/kmsg
		. "$DP"
		set +e
		P1_USED_KB=${P1_USED_KB:-0}
		mount() { return 0; }
		df() { printf 'Filesystem 1024-blocks Used Available Capacity Mounted\nx 0 %s 0 0%% /\n' "$P1_USED_KB"; }
		sfdisk() { echo "sfdisk $*" >> "$T/calls"; case "$*" in *--append*) cat > /dev/null ;; esac; }
		partx() { echo "partx $*" >> "$T/calls"; mkdir -p "$T/dev"; : > "$T/dev/mmcblk1p6"; }
		PATH=$T/bin:$PATH
		eval "$1"
	)
}

mkdir -p "$T/bin" && printf '#!/bin/sh\nexit 0\n' > "$T/bin/mkfs.exfat" && chmod +x "$T/bin/mkfs.exfat"

# Placement: p5 ends at 1630208 (already 4 MiB aligned)
[ "$(run 'compute_p6_span mmcblk1 524288')" = "1630208 29486047" ] &&
	ok "p6 after p5 on a 4 MiB boundary, up to the backup GPT" ||
	bad "placement: $(run 'compute_p6_span mmcblk1 524288')"
echo 1048000 > "$SYS/class/block/mmcblk1p5/size"
[ "$(run 'compute_p6_span mmcblk1 524288' | cut -d' ' -f1)" = 1630208 ] &&
	ok "rounded up to the next 4 MiB" || bad "rounding"
echo 1048576 > "$SYS/class/block/mmcblk1p5/size"
[ -z "$(run 'compute_p6_span mmcblk1 40000000')" ] && ok "nothing when the tail is too small" ||
	bad "too small"
printf 'PARTNAME=other\n' > "$SYS/class/block/mmcblk1p5/uevent"
[ -z "$(run 'compute_p6_span mmcblk1 524288')" ] && ok "nothing when p5 is not userdata" ||
	bad "p5 name"
printf 'PARTNAME=userdata\n' > "$SYS/class/block/mmcblk1p5/uevent"

# Existing p6 found by GPT name
part mmcblk1 6 retronos 1630208 29486047
[ "$(run 'part_named mmcblk1 retronos')" = "$T/dev/mmcblk1p6" ] && ok "p6 found by its GPT name" ||
	bad "part_named: $(run 'part_named mmcblk1 retronos')"
rm -r "$SYS/class/block/mmcblk1p6"

# Legacy 5 GiB p1 on an 8 GB card: p5 at 10805248, tail ~1.8 GiB
disk mmcblk1 15523840
part mmcblk1 1 boot-resource 73728 10485760
part mmcblk1 5 userdata 10805248 1048576
mkdir -p "$T/p1/Roms/GBA" "$T/p1/.userdata/tg5050" "$T/p6"
rm -f "$T/calls"
P1_USED_KB=4000000 run 'create_p6 mmcblk1' && bad "legacy 4 GB on 1.8 GiB tail: p6 made" ||
	{ [ ! -f "$T/calls" ] && ok "legacy data larger than the tail: no p6, data stays on p1" || bad "sfdisk called"; }
P1_USED_KB=500000 run 'create_p6 mmcblk1' && grep -q "relocate gpt-bak-std" "$T/calls" &&
	ok "legacy data that fits: p6 made after relocating the backup GPT" || bad "legacy fits: $(cat "$T/calls" 2>/dev/null)"

# A failing step is reported as a failure (exit status kept)
rm -f "$T/calls" "$T/dev/mmcblk1p6"
P1_USED_KB=500000 run 'partx() { return 3; }; create_p6 mmcblk1' && bad "partx failure reported as success" ||
	{ grep -q "rc=3" "$T/kmsg" && ok "a failing step's status is logged" || bad "rc not logged: $(tail -1 "$T/kmsg")"; }

# Move: everything copied, marker, then removed from p1
echo rom > "$T/p1/Roms/GBA/a.gba"; echo save > "$T/p1/.userdata/tg5050/s"
mkdir -p "$T/p1/Menu Music"; echo m > "$T/p1/Menu Music/x.mp3"
run 'migrate_legacy_p1_to_p6'
[ -f "$T/p6/Roms/GBA/a.gba" ] && [ -f "$T/p6/.userdata/tg5050/s" ] && [ -f "$T/p6/Menu Music/x.mp3" ] &&
	[ -f "$T/p6/.retronos-migrated" ] && [ ! -e "$T/p1/Roms" ] && [ ! -e "$T/p1/Menu Music" ] &&
	ok "move copies all, marks p6, then empties p1" || bad "move: $(find "$T/p1" "$T/p6")"

# A failed copy keeps data on p1 and no marker
rm -rf "$T/p6"/* "$T/p6"/.[!.]* ; mkdir -p "$T/p1/Roms" && echo r > "$T/p1/Roms/b"
run 'cp() { return 1; }; migrate_legacy_p1_to_p6' && bad "failed copy reported as moved" ||
	{ [ -f "$T/p1/Roms/b" ] && [ ! -f "$T/p6/.retronos-migrated" ] &&
		ok "failed copy: data stays on p1, no marker" || bad "failed copy state"; }

# Removal cut short: marker present, p1 still has items present on p6 -> finished
mkdir -p "$T/p6/Roms" && echo r > "$T/p6/Roms/b" && : > "$T/p6/.retronos-migrated"
run 'migrate_legacy_p1_to_p6' && [ ! -e "$T/p1/Roms" ] && [ -f "$T/p6/Roms/b" ] &&
	ok "removal cut short is finished next boot" || bad "finish removal"

# U-Boot bat/*.bmp sync: installs missing/changed files with rw->ro remount, skips remount when matching
mkdir -p "$T/bat-src" "$T/p1"
printf 'bmp1' > "$T/bat-src/battery_charge.bmp"
printf 'bmp2' > "$T/bat-src/bat0.bmp"
rm -f "$T/mnts"
run 'mount() { echo "mount $*" >> "$T/mnts"; return 0; }; sync_boot_bat "$T/p1" 1' &&
	cmp -s "$T/bat-src/battery_charge.bmp" "$T/p1/bat/battery_charge.bmp" &&
	cmp -s "$T/bat-src/bat0.bmp" "$T/p1/bat/bat0.bmp" &&
	grep -q "remount,rw" "$T/mnts" && grep -q "remount,ro" "$T/mnts" &&
	ok "bat BMP sync installs missing files and remounts rw then ro" || bad "bat BMP sync install"

rm -f "$T/mnts"
run 'mount() { echo "mount $*" >> "$T/mnts"; return 0; }; sync_boot_bat "$T/p1" 1' &&
	[ ! -f "$T/mnts" ] &&
	ok "bat BMP sync skips remount when files already match" || bad "bat BMP sync idempotent"

printf 'bmp1-new' > "$T/bat-src/battery_charge.bmp"
rm -f "$T/mnts"
run 'mount() { echo "mount $*" >> "$T/mnts"; return 0; }; sync_boot_bat "$T/p1" 1' &&
	cmp -s "$T/bat-src/battery_charge.bmp" "$T/p1/bat/battery_charge.bmp" &&
	grep -q "remount,rw" "$T/mnts" && grep -q "remount,ro" "$T/mnts" &&
	ok "bat BMP sync updates changed files" || bad "bat BMP sync update"

printf 'bmp3' > "$T/bat-src/bat_blank.bmp"
rm -f "$T/mnts"
run 'mount() { echo "mount $*" >> "$T/mnts"; return 0; }; cp() { return 1; }; sync_boot_bat "$T/p1" 1' &&
	bad "bat BMP sync failed copy reported success" ||
	{ [ ! -e "$T/p1/bat/bat_blank.bmp.tmp" ] && grep -q "remount,ro" "$T/mnts" &&
		ok "bat BMP sync failure cleans .tmp and still remounts ro" || bad "bat BMP sync fail cleanup"; }

# main() defers sync_boot_bat out of the boot path; run_sync_bat handles p1 and fallback p6
disk mmcblk1 31116288
part mmcblk1 1 boot-resource 73728 262144
part mmcblk1 5 userdata 581632 1048576
part mmcblk1 6 retronos 1630208 29486047
mkdir -p "$T/p1" "$T/p6"
echo RETRONOS-TG5050-PLASTRON-BASE-1 > "$T/p1/RETROLOG.ID"
rm -f "$T/bat_called" "$T/bat_args" "$T/p6/RETROLOG.ID"
run 'sync_boot_bat() { echo called > "$T/bat_called"; }; repair_exfat_if_dirty() { return 0; }; main' &&
	[ ! -f "$T/bat_called" ] &&
	ok "main() skips sync_boot_bat during boot" || bad "main() called sync_boot_bat"
run 'sync_boot_bat() { echo "$1 $2" > "$T/bat_args"; }; run_sync_bat' &&
	[ "$(cat "$T/bat_args" 2>/dev/null)" = "$T/p1 1" ] &&
	ok "run_sync_bat syncs /boot with remount when p1 RETROLOG.ID exists" ||
	bad "run_sync_bat p1: $(cat "$T/bat_args" 2>/dev/null)"
rm -f "$T/p1/RETROLOG.ID" "$T/bat_args"
echo RETRONOS-TG5050-PLASTRON-BASE-1 > "$T/p6/RETROLOG.ID"
run 'sync_boot_bat() { echo "$1 $2" > "$T/bat_args"; }; run_sync_bat' &&
	[ "$(cat "$T/bat_args" 2>/dev/null)" = "$T/p6 0" ] &&
	ok "run_sync_bat syncs fallback p6 without remount" ||
	bad "run_sync_bat p6: $(cat "$T/bat_args" 2>/dev/null)"

rm -rf "$T"
if [ $fails -gt 0 ]; then
	echo "tg5050-datapart-check: $fails failed"
	exit 1
fi
echo "tg5050-datapart-check: all passed"
