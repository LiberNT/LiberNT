#!/usr/bin/env python3
# PROJECT:     LiberNT verification kit
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Build the FAT32 tree payload image for the Windows 11 xshell lane
# COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>

"""Build the FAT32 tree payload image for the Windows 11 xshell lane.

The image carries the extracted LiberNT system32 tree under /sys32 plus the
LNTTREE.MRK marker the job prelude probes for. Modeled on valpipe's proven
payload construction: MBR partition at 1 MiB, FAT32, populated with PyFatFS.
"""
import subprocess, sys, os, json
from pathlib import Path
from pyfatfs.PyFatFS import PyFatFS

STAGE = Path(sys.argv[1] if len(sys.argv) > 1 else '/home/xor/reactos/work/lnt-sys32')
IMAGE = Path(sys.argv[2] if len(sys.argv) > 2 else '/home/xor/reactos/work/lnt-tree-payload.img')
START_LBA = 2048
PART_OFFSET = START_LBA * 512

def write_mbr(image, size):
    import struct
    mbr = bytearray(512)
    sectors = size // 512
    first = START_LBA
    count = sectors - START_LBA
    # partition entry at 0x1BE: boot0, chs start(3), type, chs end(3), lba, count
    mbr[0x1BE + 4] = 0x0C  # FAT32 LBA
    mbr[0x1BE + 8:0x1BE + 12] = struct.pack('<I', first)
    mbr[0x1BE + 12:0x1BE + 16] = struct.pack('<I', count)
    mbr[510:512] = b'\x55\xaa'
    with image.open('r+b') as f:
        f.write(bytes(mbr))

def main():
    files = [p for p in STAGE.rglob('*') if p.is_file()]
    total = sum(p.stat().st_size for p in files)
    print(f'staging: {len(files)} files, {total/1e6:.0f} MB')
    estimated = int((total + len(files) * 4096 + 16 * 1024 * 1024) * 1.15)
    size = (estimated + 1024*1024 - 1) // (1024*1024) * (1024*1024)
    print(f'image size: {size//1048576} MiB')
    IMAGE.unlink(missing_ok=True)
    with IMAGE.open('wb') as f:
        f.truncate(size)
    write_mbr(IMAGE, size)
    r = subprocess.run(['mkfs.vfat', '--offset', str(START_LBA), '-F', '32', '-n', 'LNTTREE', str(IMAGE)],
                       capture_output=True, text=True)
    if r.returncode:
        print('mkfs failed:', r.stderr[:200]); return 1
    with PyFatFS(str(IMAGE), offset=PART_OFFSET) as fs:
        fs.makedirs('/sys32', recreate=True)
        fs.writetext('/LNTTREE.MRK', 'libernt system32 tree payload\n')
        done = 0
        fails = []
        for p in files:
            rel = p.relative_to(STAGE).as_posix()
            dst = '/sys32/' + rel
            parent = dst.rsplit('/', 1)[0]
            try:
                fs.makedirs(parent, recreate=True)
                with p.open('rb') as src:
                    fs.writebytes(dst, src.read())
                done += 1
            except Exception as exc:
                fails.append(f'{rel}: {exc}')
            if done % 200 == 0 and done:
                print(f'progress {done}/{len(files)}', flush=True)
    print(f'payload built: {done}/{len(files)} files, {len(fails)} failures')
    if fails[:4]:
        print('sample fails:', fails[:4])
    fd = os.open(IMAGE, os.O_RDONLY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)
    return 0 if not fails else 1

if __name__ == '__main__':
    sys.exit(main())
