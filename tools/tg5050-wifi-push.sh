#!/bin/sh
# Push a new TG5050 Plastron rootfs (and optional p4 bootstrap) over Wi-Fi SSH
# without removing the microSD card.
# Usage: sh tools/tg5050-wifi-push.sh [HOST] [ROOTFS.squashfs]
set -eu
HOST=${1:-zyperos.local}
ROOTFS=${2:-plastron/out/tg5050-ui-rootfs.squashfs}
P4=${TG5050_P4:-}

[ -f "$ROOTFS" ] || { echo "missing rootfs: $ROOTFS" >&2; exit 1; }
SUM=$(sha256sum "$ROOTFS" | awk '{print $1}')

python3 - "$HOST" "$ROOTFS" "$SUM" "$P4" <<'PY'
import os, pty, select, sys, time

host, rootfs, want_sum, p4 = sys.argv[1:5]

def run_pty(argv, timeout=180, ok_codes=(0,)):
    pid, fd = pty.fork()
    if pid == 0:
        os.execvp(argv[0], argv)
    out = b""
    t0 = time.time()
    sent_pw = False
    while time.time() - t0 < timeout:
        r, _, _ = select.select([fd], [], [], 0.5)
        if not r:
            continue
        try:
            chunk = os.read(fd, 4096)
        except OSError:
            break
        if not chunk:
            break
        out += chunk
        if not sent_pw and b"password:" in out.lower():
            os.write(fd, b"\n")
            sent_pw = True
    _, status = os.waitpid(pid, 0)
    code = os.waitstatus_to_exitcode(status)
    text = out.decode("utf-8", "replace")
    if code not in ok_codes:
        raise SystemExit(f"command failed ({code}): {argv}\n{text}")
    return text

ssh_opts = ["-o", "StrictHostKeyChecking=no", "-o", "UserKnownHostsFile=/dev/null", "-o", "ConnectTimeout=8", "-o", "PubkeyAuthentication=no"]

if p4:
    print(f"Updating p4 bootstrap on {host}...")
    run_pty(["scp", "-O", *ssh_opts, p4, f"root@{host}:/tmp/p4.ext4"])
    run_pty(["ssh", *ssh_opts, f"root@{host}", "dd if=/tmp/p4.ext4 of=/dev/mmcblk0p4 bs=1M conv=fsync && rm -f /tmp/p4.ext4 && sync"])
    print("p4 bootstrap updated.")

print(f"Uploading {rootfs} to {host}:/mnt/SDCARD/.dev/root-update.squashfs ...")
run_pty(["ssh", *ssh_opts, f"root@{host}", "mkdir -p /mnt/SDCARD/.dev"])
run_pty(["scp", "-O", *ssh_opts, rootfs, f"root@{host}:/mnt/SDCARD/.dev/root-update.squashfs.part"])
got = run_pty(["ssh", *ssh_opts, f"root@{host}",
               "sha256sum /mnt/SDCARD/.dev/root-update.squashfs.part | awk '{print $1}'"]).strip().splitlines()[-1].strip()
if got != want_sum:
    raise SystemExit(f"SHA-256 mismatch: want {want_sum}, got {got}")
run_pty(["ssh", *ssh_opts, f"root@{host}",
         "mv -f /mnt/SDCARD/.dev/root-update.squashfs.part /mnt/SDCARD/.dev/root-update.squashfs && sync"])
run_pty(["ssh", *ssh_opts, f"root@{host}", "reboot"], ok_codes=(0, 255))
print(f"Verified SHA-256 ({want_sum[:12]}...) and rebooting {host} to apply rootfs update!")
PY
