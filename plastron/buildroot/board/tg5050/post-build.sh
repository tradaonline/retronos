#!/bin/sh
# Retronos TG5050 Stage-1 Plastron post-build hook.
set -eu

# Mount points needed on a read-only squashfs root.
mkdir -p "$TARGET_DIR/boot" "$TARGET_DIR/mnt/SDCARD"
for f in tg5050-bringup-audit tg5050-fand tg5050-ui-start; do
	[ -f "$TARGET_DIR/usr/sbin/$f" ] && chmod 0755 "$TARGET_DIR/usr/sbin/$f"
done
[ -f "$TARGET_DIR/etc/init.d/bluetooth" ] && chmod 0755 "$TARGET_DIR/etc/init.d/bluetooth"

# Writable Bluetooth/BlueALSA state on read-only SquashFS root (persisted to SD tar
# by /etc/init.d/bluetooth so FAT32 never sees colons in MAC directory names).
if [ -x "$TARGET_DIR/usr/libexec/bluetooth/bluetoothd" ]; then
	mkdir -p "$TARGET_DIR/var/lib"
	rm -rf "$TARGET_DIR/var/lib/bluetooth" "$TARGET_DIR/var/lib/bluealsa"
	ln -sf /tmp/bt-state/bluetooth "$TARGET_DIR/var/lib/bluetooth"
	ln -sf /tmp/bt-state/bluealsa "$TARGET_DIR/var/lib/bluealsa"
fi

# Wi-Fi scripts for ZyperOS's Settings > Wi-Fi (reusing Plastron's shared scripts
# with TG5050's userdata path).
if [ -x "$TARGET_DIR/usr/sbin/wpa_supplicant" ]; then
	install -D -m 0755 "$BR2_EXTERNAL_PX2_PATH/board/px2/rootfs-overlay/etc/init.d/wpa_supplicant" \
		"$TARGET_DIR/etc/init.d/wpa_supplicant"
	sed -i 's|/mnt/SDCARD/.userdata/pixel2|/mnt/SDCARD/.userdata/tg5050|g' \
		"$TARGET_DIR/etc/init.d/wpa_supplicant"
	# Lazy-load AIC8800 Wi-Fi kernel modules on demand when wpa_supplicant starts
	sed -i '/^start() {/a\	if [ ! -d /sys/class/net/wlan0 ]; then [ -f /lib/modules/5.15.147/aic8800_bsp.ko ] && insmod /lib/modules/5.15.147/aic8800_bsp.ko 2>/dev/null || true; [ -f /lib/modules/5.15.147/aic8800_fdrv.ko ] && insmod /lib/modules/5.15.147/aic8800_fdrv.ko 2>/dev/null || true; i=0; while [ "$i" -lt 25 ] && [ ! -d /sys/class/net/wlan0 ]; do sleep 0.2; i=$((i+1)); done; fi' \
		"$TARGET_DIR/etc/init.d/wpa_supplicant"
	install -D -m 0755 "$BR2_EXTERNAL_PX2_PATH/board/px2/rootfs-overlay/usr/lib/zyperos/wifi-dhcp" \
		"$TARGET_DIR/usr/lib/zyperos/wifi-dhcp"
fi

# Optional local developer SSH key (same convention as board/brick/post-build.sh).
KEYS=$BR2_EXTERNAL_PX2_PATH/../local/authorized_keys
[ -f "$KEYS" ] || KEYS=/plastron-keys/authorized_keys
if [ "${PLASTRON_RELEASE:-0}" = 1 ]; then
	rm -rf "$TARGET_DIR/root/.ssh"
	rm -f "$TARGET_DIR/etc/init.d/S50dropbear"
	# Release builds do not keep an interactive UART login shell resident in RAM
	[ -f "$TARGET_DIR/etc/inittab" ] && sed -i '/^::respawn:-\/bin\/sh/d' "$TARGET_DIR/etc/inittab"
elif [ -f "$KEYS" ]; then
	install -d -m 700 "$TARGET_DIR/root/.ssh"
	install -m 600 "$KEYS" "$TARGET_DIR/root/.ssh/authorized_keys"
fi

# Strip DWARF debug info from vendor kernel modules (mali_kbase.ko shrinks from
# ~30 MiB to ~1.5 MiB while preserving all kernel symbols/relocations).
STRIP="$HOST_DIR/bin/aarch64-buildroot-linux-gnu-strip"
if [ -x "$STRIP" ] && [ -d "$TARGET_DIR/lib/modules/5.15.147" ]; then
	for ko in "$TARGET_DIR"/lib/modules/5.15.147/*.ko; do
		[ -f "$ko" ] && "$STRIP" --strip-debug "$ko" 2>/dev/null || true
	done
fi

# Clean up Stage-1 bring-up leftovers & unused Buildroot init scripts on Stage-2 UI
if [ -x "$TARGET_DIR/usr/sbin/tg5050-ui-start" ]; then
	rm -f "$TARGET_DIR/usr/sbin/tg5050-bringup-audit" \
	      "$TARGET_DIR/etc/init.d/S01syslogd" \
	      "$TARGET_DIR/etc/init.d/S02klogd" \
	      "$TARGET_DIR/etc/init.d/S02sysctl" \
	      "$TARGET_DIR/etc/init.d/S11modules" \
	      "$TARGET_DIR/etc/init.d/S30dbus-daemon" \
	      "$TARGET_DIR/etc/init.d/S40bluetoothd" \
	      "$TARGET_DIR/etc/init.d/S40network" \
	      "$TARGET_DIR/etc/init.d/S50crond"
fi

# Pre-generate a dev dropbear host key so SSH connects immediately without
# blocking on kernel entropy (stripped on release builds).
if [ "${PLASTRON_RELEASE:-0}" != 1 ] && [ -x "$HOST_DIR/bin/dropbearkey" ]; then
	mkdir -p "$TARGET_DIR/etc/dropbear"
	[ -f "$TARGET_DIR/etc/dropbear/dropbear_ed25519_host_key" ] || \
		"$HOST_DIR/bin/dropbearkey" -t ed25519 -f "$TARGET_DIR/etc/dropbear/dropbear_ed25519_host_key" >/dev/null 2>&1 || true
fi

# Strip macOS metadata if present.
find "$TARGET_DIR" -name .DS_Store -delete

# Vendor BSP blobs (5.15.147 kernel modules, libmali.so, AIC8800 firmware) are
# intentionally NOT bundled here. Once extracted and audited for vermagic and
# glibc/EGL backend compatibility, stage them from an external read-only mount
# (mirroring BRICK_GPU / BRICK_XR829 in plastron/Makefile).
