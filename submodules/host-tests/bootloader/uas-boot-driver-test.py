#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     The UAS storage driver is in the loader's boot driver list so a UASP boot disk is available before ARC names are built
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
args = parser.parse_args()

root = pathlib.Path(args.root)
hive = (root / 'image/data/hivesys.inf').read_text(encoding='utf-8')
inf = (root / 'drivers/usb/lntuas/lntuas.inf').read_text(encoding='utf-8')


def hive_value(key, name):
    pattern = r'^HKLM,"SYSTEM\\CurrentControlSet\\Services\\' + re.escape(key) + r'","' + re.escape(name) + r'",[^,]+,(.+)$'
    match = re.search(pattern, hive, re.M)
    return match.group(1).strip() if match else None


expected = {
    'Start': '0x00000000',
    'Type': '0x00000001',
    'BootFlags': '0x00000014',
    'ErrorControl': '0x00000001',
    'Group': '"SCSI Miniport"',
    'ImagePath': '"system32\\drivers\\lntuas.sys"',
}
for name, want in expected.items():
    got = hive_value('lntuas', name)
    if got != want:
        raise RuntimeError('lntuas service {}: expected {}, got {}'.format(name, want, got))

if hive_value('lntuas\\Parameters', 'BusType') != '0x00000007':
    raise RuntimeError('lntuas BusType is not BusTypeUsb (7)')

start_type = re.search(r'^StartType\s*=\s*%(\w+)%\s*$', inf, re.M)
if not start_type or start_type.group(1) != 'SERVICE_BOOT_START':
    raise RuntimeError('lntuas.inf does not use SERVICE_BOOT_START')

macro = re.search(r'^SERVICE_BOOT_START\s*=\s*(\d+)\s*$', inf, re.M)
if not macro or int(macro.group(1)) != 0:
    raise RuntimeError('SERVICE_BOOT_START is not boot start (0)')

if re.search(r'^StartType\s*=\s*%SERVICE_DEMAND_START%', inf, re.M):
    raise RuntimeError('lntuas.inf still installs as demand start')

components = (root / 'image/data/componentfiles.txt').read_text(encoding='utf-8')
for path in ('windows/system32/drivers/lntuas.sys', 'windows/inf/lntuas.inf'):
    if path not in components.splitlines():
        raise RuntimeError('{} is not in the image file list'.format(path))
