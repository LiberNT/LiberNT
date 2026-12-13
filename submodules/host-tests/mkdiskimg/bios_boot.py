#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Starts a BIOS boot medium in QEMU, with or without the INT 13h extensions, and reads what BOOTMGR received
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import re
import subprocess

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

SHIM = r'''
    .text
    .code16
Shim:
    cli
    xorw %ax, %ax
    movw %ax, %ss
    movw $0x7C00, %sp
    movw %ax, %ds
    movw %ax, %es
    sti
    cld
    movw $0x7C00, %si
    movw $0x0600, %di
    movw $0x100, %cx
    rep movsw
    ljmp $0, $(ShimRelocated - Shim + 0x0600)
ShimRelocated:
    decw 0x413
    movw 0x413, %ax
    shlw $6, %ax
    movw %ax, %es
    movw $(Handler - Shim + 0x0600), %si
    xorw %di, %di
    movw $(HandlerEnd - Handler), %cx
    rep movsb
    movl 0x4C, %eax
    movl %eax, %es:(OldVector - Handler)
    cli
    movw $0, 0x4C
    movw %es, 0x4E
    sti
    xorw %ax, %ax
    movw %ax, %es
    movw $0x0201, %ax
    movw $0x7C00, %bx
    movw $0x0001, %cx
    movw $0x0080, %dx
    int $0x13
    jc 1f
    movb $0x80, %dl
    ljmp $0, $0x7C00
1:
    hlt
    jmp 1b

/* INT 13h without the extensions on the hard disks: functions 41h to 49h fail there. */
Handler:
    cmpb $0x80, %dl
    jb 1f
    cmpb $0x41, %ah
    jb 1f
    cmpb $0x49, %ah
    ja 1f
    movb $0x01, %ah
    pushw %bp
    movw %sp, %bp
    orb $0x01, 6(%bp)
    popw %bp
    iret
1:
    ljmp *%cs:(OldVector - Handler)
OldVector:
    .long 0
HandlerEnd:
    .org 510
    .word 0xAA55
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


def boot(qemu, image, mode, work):
    serial = work / ('serial-' + mode + '.log')
    serial.unlink(missing_ok=True)
    command = [qemu, '-M', 'q35', '-m', '256M', '-display', 'none', '-no-reboot', '-nodefaults', '-vga', 'std',
               '-serial', 'file:' + str(serial), '-device', 'isa-debug-exit,iobase=0xf4,iosize=0x01']
    if mode == 'usb-chs':
        command += ['-device', 'isa-fdc,id=fdc,bootindexA=0',
                    '-drive', 'if=none,id=shim,format=raw,readonly=on,file=' + str(work / 'shim.img'),
                    '-device', 'floppy,bus=fdc.0,drive=shim',
                    '-device', 'usb-ehci,id=ehci',
                    '-drive', 'if=none,id=stick,format=raw,snapshot=on,file=' + str(image),
                    '-device', 'usb-storage,bus=ehci.0,drive=stick,bootindex=1']
    elif mode == 'usb':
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
