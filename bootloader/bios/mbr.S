/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Master boot record: starts the volume boot record of the active partition
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define MBR_BASE        0x0600
#define MBR_LOAD        0x7C00
#define MBR_TABLE       0x01BE
#define VAR_SPT         0x0500
#define VAR_HEADS       0x0504
#define VAR_DRIVE       0x0508
#define A(x)            ((x) - Mbr + MBR_BASE)

    .text
    .code16

Mbr:
    cli
    xorw %ax, %ax
    movw %ax, %ss
    movw $MBR_LOAD, %sp
    movw %ax, %ds
    movw %ax, %es
    sti
    cld
    movw $MBR_LOAD, %si
    movw $MBR_BASE, %di
    movw $0x100, %cx
    rep movsw
    ljmp $0, $A(MbrRelocated)

MbrRelocated:
    movw $(MBR_BASE + MBR_TABLE), %bp
    movw $4, %cx
MbrScan:
    cmpb $0x80, (%bp)
    je MbrActive
    cmpb $0x00, (%bp)
    jne MbrInvalid
    addw $16, %bp
    loop MbrScan
    int $0x18

MbrActive:
    movw %bp, %si
1:
    addw $16, %si
    cmpw $(MBR_BASE + MBR_TABLE + 64), %si
    jae MbrRead
    cmpb $0x00, (%si)
    je 1b

MbrInvalid:
    movw $A(MbrMessageTable), %si
    jmp MbrFail

MbrRead:
    movb %dl, VAR_DRIVE
    movb $0x41, %ah
    movw $0x55AA, %bx
    int $0x13
    jc MbrReadChs
    cmpw $0xAA55, %bx
    jne MbrReadChs
    testb $0x01, %cl
    jz MbrReadChs

    pushl $0
    pushl 8(%bp)
    pushw $0
    pushw $MBR_LOAD
    pushw $1
    pushw $0x10
    movw %sp, %si
    movb $0x42, %ah
    int $0x13
    jc MbrLoadError
    addw $0x10, %sp
    jmp MbrLoaded

MbrReadChs:
    movb $0x08, %ah
    movb VAR_DRIVE, %dl
    int $0x13
    jc MbrLoadError
    andl $0x3F, %ecx
    jz MbrLoadError
    movl %ecx, VAR_SPT
    movzbl %dh, %ecx
    incw %cx
    movl %ecx, VAR_HEADS
    pushw %ds
    popw %es
    movw $MBR_LOAD, %bx
    movl 8(%bp), %eax
    xorl %edx, %edx
    divl VAR_SPT
    movw %dx, %cx
    incw %cx
    xorl %edx, %edx
    divl VAR_HEADS
    cmpl $1023, %eax
    ja MbrLoadError
    movb %dl, %dh
    movb %al, %ch
    shlb $6, %ah
    orb %ah, %cl
    movb VAR_DRIVE, %dl
    movw $0x0201, %ax
    int $0x13
    jc MbrLoadError

MbrLoaded:
    cmpw $0xAA55, MBR_LOAD + 0x1FE
    jne MbrMissing

    movw %bp, %si
    ljmp $0, $MBR_LOAD

MbrLoadError:
    movw $A(MbrMessageLoad), %si
    jmp MbrFail
MbrMissing:
    movw $A(MbrMessageMissing), %si

MbrFail:
    lodsb
    testb %al, %al
    jz MbrHalt
    movb $0x0E, %ah
    movw $0x0007, %bx
    int $0x10
    jmp MbrFail
MbrHalt:
    hlt
    jmp MbrHalt

MbrMessageTable:
    .asciz "Invalid partition table"
MbrMessageLoad:
    .asciz "Error loading operating system"
MbrMessageMissing:
    .asciz "Missing operating system"

    .org 440
