#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A BIOS boots BOOTMGR from a FAT32 and from an NTFS disk, with and without the INT 13h extensions
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import subprocess
import sys
import tempfile

from bios_boot import BIOS_LOADER_MAGIC, BIOS_MEDIUM_DISK, SHIM, STUB, assemble, boot

SECTOR = 512
PARTITION_START = 2048
FAT32_SECTORS = 131072
NTFS_SECTORS = 65536
NTFS_BOOT_BYTES = 8192
NTFS_BPB_START = 3
NTFS_BPB_END = 0x54
BOOTMGR_SIZE = 200 * 1024


def run(command):
    return subprocess.run([str(part) for part in command], stdout=subprocess.DEVNULL).returncode == 0


def build_fat32(args, work, boot_record, bootmgr):
    partition = work / 'fat32.part'
    partition.unlink(missing_ok=True)
    return partition if run([args.fatten, partition, '-format', FAT32_SECTORS, 'fat32', 'BIOSBOOT',
                             '-boot', boot_record, '-add', bootmgr, 'bootmgr']) else None


def build_ntfs(args, work, boot_record, bootmgr):
    partition = work / 'ntfs.part'
    partition.unlink(missing_ok=True)
    if not run([args.ntfsimg, '--format', partition, NTFS_SECTORS, PARTITION_START, 8, 'BIOSBOOT']) or \
       not run([args.ntfsimg, '--create-file', partition, '/bootmgr']) or \
       not run([args.ntfsimg, '--write', partition, '/bootmgr', 0, bootmgr]):
        return None
    code = bytearray(boot_record.read_bytes())
    with open(partition, 'r+b') as volume:
        code[NTFS_BPB_START:NTFS_BPB_END] = volume.read(NTFS_BPB_END)[NTFS_BPB_START:]
        volume.seek(0)
        volume.write(code[:NTFS_BOOT_BYTES])
    return partition


def main():
    parser = argparse.ArgumentParser()
    for option in ('root', 'mkdiskimg', 'fatten', 'ntfsimg', 'clang', 'ld', 'qemu'):
        parser.add_argument('--' + option, required=True)
    args = parser.parse_args()
    root = pathlib.Path(args.root)
    failures = 0

    with tempfile.TemporaryDirectory() as directory:
        work = pathlib.Path(directory)
        includes = [root / 'bootloader/include', root / 'sdk/include/asm']
        for name in ('mbr', 'fat32', 'ntfs'):
            assemble(args.clang, args.ld, root / 'bootloader/bios' / (name + '.S'), includes, work, name)
        (work / 'stub.S').write_text(STUB)
        stub = assemble(args.clang, args.ld, work / 'stub.S', [], work, 'stub')
        (work / 'shim.S').write_text(SHIM)
        shim = assemble(args.clang, args.ld, work / 'shim.S', [], work, 'shim')
        (work / 'shim.img').write_bytes(shim + bytes(1474560 - len(shim)))

        bootmgr = bytearray((index * 11 + 5) & 0xFF for index in range(BOOTMGR_SIZE))
        bootmgr[:len(stub)] = stub
        (work / 'bootmgr').write_bytes(bootmgr)
        checksum = sum(bootmgr[:0x10000])

        for volume, build, record, kind in (('fat32', build_fat32, 'fat32.bin', '0C'), ('ntfs', build_ntfs, 'ntfs.bin', '07')):
            partition = build(args, work, work / record, work / 'bootmgr')
            image = work / (volume + '.img')
            if not partition or not run([args.mkdiskimg, '-o', image, '-mbr', work / 'mbr.bin', '-signature', '1234abcd',
                                         '-partition', partition, '-start', PARTITION_START, '-type', kind]):
                print('FAIL %s: the disk image was not built' % volume)
                failures += 1
                continue

            for mode in ('usb', 'usb-chs'):
                values = boot(args.qemu, image, mode, work)
                if not values:
                    print('FAIL %s %s: BOOTMGR was not started' % (volume, mode))
                    failures += 1
                    continue
                eax, edx, ebx, edi, ecx, sum64k = values
                print('%s %s: magic %08X drive %02X medium %u volume %08X%08X size %u checksum %08X' %
                      (volume, mode, eax, edx & 0xFF, (edx >> 8) & 0xFF, edi, ebx, ecx, sum64k))
                checks = [
                    (eax == BIOS_LOADER_MAGIC, 'loader magic %08X' % eax),
                    ((edx & 0xFF) == 0x80, 'boot drive %02X' % (edx & 0xFF)),
                    (((edx >> 8) & 0xFF) == BIOS_MEDIUM_DISK, 'medium %u' % ((edx >> 8) & 0xFF)),
                    (ebx == PARTITION_START and edi == 0, 'volume start %08X%08X' % (edi, ebx)),
                    (ecx == BOOTMGR_SIZE, 'file size %u' % ecx),
                    (sum64k == checksum, 'first 64 KB of BOOTMGR differ (checksum %08X, expected %08X)' % (sum64k, checksum)),
                ]
                for passed, what in checks:
                    if not passed:
                        print('FAIL %s %s: %s' % (volume, mode, what))
                        failures += 1

    if failures:
        print('%d check(s) failed' % failures)
        return 1
    print('disk BIOS boot: all checks passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())
