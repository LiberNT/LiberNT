#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     A BIOS boots BOOTMGR from a boot CD image written to a USB disk, and still from the CD
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import re
import struct
import subprocess
import sys
import tempfile

CD = 2048
CATALOG_LBA = 20
ETFS_LBA = 21
EFI_LBA = 22
EFI_SECTORS = 128
BOOTMGR_LBA = EFI_LBA + EFI_SECTORS * 512 // CD
BOOTMGR_SIZE = 80 * 1024
VOLUME_BLOCKS = 2048
BIOS_LOADER_MAGIC = 0x52444C42
BIOS_MEDIUM_DISK = 0
BIOS_MEDIUM_CDROM = 1

STUB = r'''
    .text
    .code16
Stub:
    cli
    pushl %ecx
    pushl %edi
    pushl %ebx
    pushl %edx
    pushl %eax
    movw %cs, %ax
    movw %ax, %ds
    movw $0x3F8, %dx
    movw $5, %cx
1:
    popl %eax
    call Hex32
    movb $' ', %al
    outb %al, %dx
    loop 1b
    xorl %ebx, %ebx
    xorw %si, %si
2:
    movzbl (%si), %eax
    addl %eax, %ebx
    incw %si
    jnz 2b
    movl %ebx, %eax
    call Hex32
    movb $'\n', %al
    outb %al, %dx
    xorb %al, %al
    outb %al, $0xF4
3:
    hlt
    jmp 3b
Hex32:
    pushw %cx
    movl %eax, %edi
    movw $8, %cx
4:
    roll $4, %edi
    movl %edi, %eax
    andb $0x0F, %al
    addb $'0', %al
    cmpb $'9', %al
    jbe 5f
    addb $7, %al
5:
    outb %al, %dx
    loop 4b
    popw %cx
    ret
'''


def assemble(clang, ld, source, includes, work, name):
    preprocessed = work / (name + '.pp.s')
    obj = work / (name + '.o')
    binary = work / (name + '.bin')
    subprocess.run([clang, '-E', '-x', 'assembler-with-cpp', '-D__ASM__', '-o', str(preprocessed)] +
                   ['-I' + str(path) for path in includes] + [str(source)], check=True)
    subprocess.run([clang, '-target', 'i386-unknown-elf', '-x', 'assembler', '-c', str(preprocessed), '-o', str(obj)],
                   check=True)
    subprocess.run([ld, '-m', 'elf_i386', '--image-base=0', '-Ttext=0x0', '--oformat=binary', '-o', str(binary),
                    str(obj)], check=True)
    return binary.read_bytes()


def both_endian16(value):
    return struct.pack('<H', value) + struct.pack('>H', value)


def both_endian32(value):
    return struct.pack('<I', value) + struct.pack('>I', value)


def directory_record(lba, size, flags, name):
    length = 33 + len(name) + (len(name) + 1) % 2
    record = bytearray(length)
    record[0] = length
    record[2:10] = both_endian32(lba)
    record[10:18] = both_endian32(size)
    record[25] = flags
    record[28:32] = both_endian16(1)
    record[32] = len(name)
    record[33:33 + len(name)] = name
    return bytes(record)


def build_iso(etfs, bootmgr):
    image = bytearray(VOLUME_BLOCKS * CD)

    pvd = bytearray(CD)
    pvd[0] = 1
    pvd[1:6] = b'CD001'
    pvd[6] = 1
    pvd[40:72] = b'LNTHYBRIDTEST'.ljust(32)
    pvd[80:88] = both_endian32(VOLUME_BLOCKS)
    pvd[120:124] = both_endian16(1)
    pvd[124:128] = both_endian16(1)
    pvd[128:132] = both_endian16(CD)
    pvd[156:190] = directory_record(19, CD, 0x02, b'\x00')
    pvd[881] = 1
    image[16 * CD:17 * CD] = pvd

    brvd = bytearray(CD)
    brvd[1:6] = b'CD001'
    brvd[6] = 1
    brvd[7:30] = b'EL TORITO SPECIFICATION'
    brvd[71:75] = struct.pack('<I', CATALOG_LBA)
    image[17 * CD:18 * CD] = brvd

    terminator = bytearray(CD)
    terminator[0] = 0xFF
    terminator[1:6] = b'CD001'
    terminator[6] = 1
    image[18 * CD:19 * CD] = terminator

    root = directory_record(19, CD, 0x02, b'\x00') + directory_record(19, CD, 0x02, b'\x01') + \
        directory_record(BOOTMGR_LBA, BOOTMGR_SIZE, 0, b'BOOTMGR;1')
    image[19 * CD:19 * CD + len(root)] = root

    catalog = bytearray(CD)
    catalog[0] = 0x01
    catalog[4:16] = b'LiberNT test'
    catalog[30] = 0x55
    catalog[31] = 0xAA
    checksum = sum(struct.unpack_from('<16H', catalog, 0)) & 0xFFFF
    catalog[28:30] = struct.pack('<H', (0x10000 - checksum) & 0xFFFF)
    catalog[32] = 0x88
    catalog[38:40] = struct.pack('<H', 4)
    catalog[40:44] = struct.pack('<I', ETFS_LBA)
    catalog[64] = 0x91
    catalog[65] = 0xEF
    catalog[66:68] = struct.pack('<H', 1)
    catalog[96] = 0x88
    catalog[102:104] = struct.pack('<H', EFI_SECTORS)
    catalog[104:108] = struct.pack('<I', EFI_LBA)
    image[CATALOG_LBA * CD:(CATALOG_LBA + 1) * CD] = catalog

    image[ETFS_LBA * CD:(ETFS_LBA + 1) * CD] = etfs

    fat = bytearray(512)
    fat[0:3] = b'\xEB\x3C\x90'
    fat[11:13] = struct.pack('<H', 512)
    fat[13] = 4
    fat[14:16] = struct.pack('<H', 1)
    fat[16] = 2
    fat[17:19] = struct.pack('<H', 512)
    fat[19:21] = struct.pack('<H', EFI_SECTORS)
    fat[21] = 0xF8
    fat[510:512] = b'\x55\xAA'
    image[EFI_LBA * CD:EFI_LBA * CD + 512] = fat

    image[BOOTMGR_LBA * CD:BOOTMGR_LBA * CD + BOOTMGR_SIZE] = bootmgr
    return image


def boot(qemu, image, mode, work):
    serial = work / ('serial-' + mode + '.log')
    serial.unlink(missing_ok=True)
    command = [qemu, '-M', 'q35', '-m', '256M', '-display', 'none', '-no-reboot', '-nodefaults', '-vga', 'std',
               '-serial', 'file:' + str(serial), '-device', 'isa-debug-exit,iobase=0xf4,iosize=0x01']
    if mode == 'usb':
        command += ['-device', 'usb-ehci,id=ehci',
                    '-drive', 'if=none,id=stick,format=raw,snapshot=on,file=' + str(image),
                    '-device', 'usb-storage,bus=ehci.0,drive=stick,bootindex=0']
    else:
        command += ['-drive', 'if=none,id=cd,format=raw,readonly=on,media=cdrom,file=' + str(image),
                    '-device', 'ide-cd,drive=cd,bus=ide.0,bootindex=0']
    try:
        subprocess.run(command, timeout=20, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    except subprocess.TimeoutExpired:
        pass
    output = serial.read_text(errors='replace') if serial.exists() else ''
    match = re.search(r'([0-9A-F]{8}) ([0-9A-F]{8}) ([0-9A-F]{8}) ([0-9A-F]{8}) ([0-9A-F]{8}) ([0-9A-F]{8})', output)
    return [int(value, 16) for value in match.groups()] if match else None


def main():
    parser = argparse.ArgumentParser()
    for option in ('root', 'mkdiskimg', 'clang', 'ld', 'qemu'):
        parser.add_argument('--' + option, required=True)
    args = parser.parse_args()
    root = pathlib.Path(args.root)
    failures = 0

    with tempfile.TemporaryDirectory() as directory:
        work = pathlib.Path(directory)
        includes = [root / 'bootloader/include', root / 'sdk/include/asm']
        isombr = assemble(args.clang, args.ld, root / 'bootloader/bios/isombr.S', includes, work, 'isombr')
        etfs = assemble(args.clang, args.ld, root / 'bootloader/bios/etfs.S', includes, work, 'etfs')
        (work / 'stub.S').write_text(STUB)
        stub = assemble(args.clang, args.ld, work / 'stub.S', [], work, 'stub')

        if len(isombr) > 432:
            print('FAIL: isombr.bin is %d bytes, the MBR boot code holds 432' % len(isombr))
            failures += 1
        bytes_per_sector = struct.unpack_from('<H', isombr, 11)[0]
        if bytes_per_sector in (512, 1024, 2048, 4096):
            print('FAIL: isombr.bin looks like a FAT boot sector of %d-byte sectors' % bytes_per_sector)
            failures += 1
        if len(etfs) != CD or struct.unpack_from('<I', etfs, 64)[0] != 0x7078C0FB:
            print('FAIL: etfsboot.com has no disk entry signature at offset 64')
            failures += 1

        bootmgr = bytearray((index * 7 + 3) & 0xFF for index in range(BOOTMGR_SIZE))
        bootmgr[:len(stub)] = stub
        image = work / 'hybrid.iso'
        image.write_bytes(build_iso(etfs, bootmgr))
        result = subprocess.run([args.mkdiskimg, '-cd', str(image), '-mbr', str(work / 'isombr.bin'),
                                 '-signature', '1234abcd', '-diskid', '0f1e2d3c-4b5a-6978-8796-a5b4c3d2e1f0'])
        if result.returncode != 0:
            print('FAIL: mkdiskimg -cd -mbr rejected the image')
            return 1

        checksum = sum(bootmgr[:0x10000])
        for mode, drive, medium in (('usb', 0x80, BIOS_MEDIUM_DISK), ('cd', None, BIOS_MEDIUM_CDROM)):
            values = boot(args.qemu, image, mode, work)
            if not values:
                print('FAIL %s: BOOTMGR was not started' % mode)
                failures += 1
                continue
            eax, edx, ebx, edi, ecx, sum64k = values
            print('%s: magic %08X drive %02X medium %u volume %08X%08X size %u checksum %08X' %
                  (mode, eax, edx & 0xFF, (edx >> 8) & 0xFF, edi, ebx, ecx, sum64k))
            checks = [
                (eax == BIOS_LOADER_MAGIC, 'loader magic %08X' % eax),
                (drive is None or (edx & 0xFF) == drive, 'boot drive %02X' % (edx & 0xFF)),
                (((edx >> 8) & 0xFF) == medium, 'medium %u, expected %u' % ((edx >> 8) & 0xFF, medium)),
                (ebx == 0 and edi == 0, 'volume start %08X%08X' % (edi, ebx)),
                (ecx == BOOTMGR_SIZE, 'file size %u' % ecx),
                (sum64k == checksum, 'first 64 KB of BOOTMGR differ (checksum %08X, expected %08X)' % (sum64k, checksum)),
            ]
            for passed, what in checks:
                if not passed:
                    print('FAIL %s: %s' % (mode, what))
                    failures += 1

    if failures:
        print('%d check(s) failed' % failures)
        return 1
    print('hybrid CD BIOS boot: all checks passed')
    return 0


if __name__ == '__main__':
    sys.exit(main())
