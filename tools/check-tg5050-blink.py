#!/usr/bin/env python3
"""Host check for the TG5050 RAM-only probe backlight blink milestone."""
import re
import subprocess
import sys
import tempfile
from pathlib import Path

init = Path(sys.argv[1]).read_text().split("<<'INIT'\n", 1)[1].split('\nINIT\n', 1)[0]


def run_case(initial):
    with tempfile.TemporaryDirectory() as tmp:
        brightness = Path(tmp) / 'brightness'
        brightness.write_text(initial)
        samples = Path(tmp) / 'samples'
        script = init.replace('/sys/class/backlight/backlight0/brightness', str(brightness))
        script = re.sub(
            r'^/bin/busybox mount .*|^exec </dev/console .*|^/bin/busybox cat /proc/.*|^while :; .*',
            '',
            script,
            flags=re.M,
        )
        script = script.replace('/bin/busybox sleep 1', f'cat "{brightness}" >> "{samples}"')
        subprocess.run(['sh', '-ec', script], check=True)
        recorded = samples.read_text().split() if samples.exists() else []
        return recorded, brightness.read_text()


# Normal lit panel: three off/on pulses, original level restored.
recorded, final = run_case('115\n')
assert recorded == ['0', '115'] * 3, f'unexpected pulses: {recorded}'
assert final.strip() == '115', f'original brightness not restored: {final!r}'

# Panel starting off or unreadable/non-numeric: must not guess a brightness.
for untouched in ('0\n', '', 'invalid\n'):
    recorded, final = run_case(untouched)
    assert recorded == [], f'expected no pulses for {untouched!r}, got {recorded}'
    assert final == untouched, f'brightness modified for {untouched!r}: {final!r}'

print('PASS: three pulses with restore; zero/empty/invalid brightness left untouched')
