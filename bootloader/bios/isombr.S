/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Master boot record of a CD image written to a disk: starts its El Torito BIOS boot image
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define MBR_BASE                0x0600
#define MBR_LOAD                0x7C00
#define A(x)                    ((x) - IsoMbr + MBR_BASE)
#define ISOMBR_IMAGE_LBA        432
#define ISOMBR_IMAGE_SECTORS    4
#define HYBRID_SIGNATURE_OFFSET 64
#define HYBRID_SIGNATURE        0x7078C0FB
#define HYBRID_ENTRY            68
#define VAR_SPT                 0x0500
#define VAR_HEADS               0x0504
#define VAR_DRIVE               0x0508

    .text
    .code16

IsoMbr:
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
    ljmp $0, $A(IsoMbrRelocated)

IsoMbrRelocated:
    movb %dl, VAR_DRIVE
    movb $0x41, %ah
    movw $0x55AA, %bx
    int $0x13
    jc IsoMbrReadChs
    cmpw $0xAA55, %bx
    jne IsoMbrReadChs
    testb $0x01, %cl
    jz IsoMbrReadChs

    pushl MBR_BASE + ISOMBR_IMAGE_LBA + 4
    pushl MBR_BASE + ISOMBR_IMAGE_LBA
    pushw $0
    pushw $MBR_LOAD
    pushw $ISOMBR_IMAGE_SECTORS
    pushw $0x10
    movw %sp, %si
    movb $0x42, %ah
    int $0x13
    jc IsoMbrLoadError
    addw $0x10, %sp
    jmp IsoMbrLoaded

IsoMbrReadChs:
    movb $0x08, %ah
    movb VAR_DRIVE, %dl
    int $0x13
    jc IsoMbrLoadError
    andl $0x3F, %ecx
    jz IsoMbrLoadError
    movl %ecx, VAR_SPT
    movzbl %dh, %ecx
    incw %cx
    movl %ecx, VAR_HEADS
    pushw %ds
    popw %es
    cmpl $0, MBR_BASE + ISOMBR_IMAGE_LBA + 4
    jne IsoMbrLoadError
    movl MBR_BASE + ISOMBR_IMAGE_LBA, %edi
    movw $MBR_LOAD, %bx
    movw $ISOMBR_IMAGE_SECTORS, %bp
1:
    movl %edi, %eax
    xorl %edx, %edx
    divl VAR_SPT
    movw %dx, %cx
    incw %cx
    xorl %edx, %edx
    divl VAR_HEADS
    cmpl $1023, %eax
    ja IsoMbrLoadError
    movb %dl, %dh
    movb %al, %ch
    shlb $6, %ah
    orb %ah, %cl
    movb VAR_DRIVE, %dl
    movw $0x0201, %ax
    int $0x13
    jc IsoMbrLoadError
    incl %edi
    addw $0x200, %bx
    decw %bp
    jnz 1b

IsoMbrLoaded:
    cmpl $HYBRID_SIGNATURE, MBR_LOAD + HYBRID_SIGNATURE_OFFSET
    jne IsoMbrMissing
    ljmp $0, $(MBR_LOAD + HYBRID_ENTRY)

IsoMbrLoadError:
    movw $A(IsoMbrMessageLoad), %si
    jmp IsoMbrFail
IsoMbrMissing:
    movw $A(IsoMbrMessageMissing), %si

IsoMbrFail:
    lodsb
    testb %al, %al
    jz IsoMbrHalt
    movb $0x0E, %ah
    movw $0x0007, %bx
    int $0x10
    jmp IsoMbrFail
IsoMbrHalt:
    hlt
    jmp IsoMbrHalt

IsoMbrMessageLoad:
    .asciz "Error loading operating system"
IsoMbrMessageMissing:
    .asciz "Missing operating system"

    .org ISOMBR_IMAGE_LBA
