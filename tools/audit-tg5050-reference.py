#!/usr/bin/env python3
"""Verify the pinned Scarab TG5050 reference layout. Reads image files only."""
import json
import stat
import subprocess
import sys
from pathlib import Path

image = Path(sys.argv[1]).resolve(strict=True)
if not stat.S_ISREG(image.stat().st_mode):
    raise SystemExit('Expected a regular image file, not a device')

table = json.loads(subprocess.check_output(['sfdisk', '--json', str(image)]))['partitiontable']
if table['label'] != 'gpt' or table['sectorsize'] != 512:
    raise SystemExit('Expected GPT with 512-byte sectors')
parts = table['partitions']
if len(parts) != 5 or parts[0]['start'] * 512 != 37748736:
    raise SystemExit('Unexpected TG5050 partition layout')
with image.open('rb') as data:
    for label, offset, magic in [('boot0', 131072, b'eGON.BT0'),
                                 ('boot_package', 16793600, b'sunxi-package')]:
        data.seek(offset)
        header = data.read(64)
        if magic not in header:
            raise SystemExit(f'Unexpected {label} header at {offset}: {header.hex()}')
        print(f'{label}: {magic.decode()} at byte {offset}')
    data.seek(parts[2]['start'] * 512)
    if data.read(8) != b'ANDROID!':
        raise SystemExit('Expected Android boot image in partition 3')
    print('partition 3: Android boot image')
for index, part in enumerate(parts, 1):
    print(f'partition {index}: start={part["start"]}, sectors={part["size"]}')
