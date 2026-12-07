/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     See COPYING in the top-level directory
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
    movb $0x41, %ah
    movw $0x55AA, %bx
    int $0x13
    jc IsoMbrLoadError
    cmpw $0xAA55, %bx
    jne IsoMbrLoadError
    testb $0x01, %cl
    jz IsoMbrLoadError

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

    cmpl $HYBRID_SIGNATURE, MBR_LOAD + HYBRID_SIGNATURE_OFFSET
    jne IsoMbrMissing
    ljmp $0, $(MBR_LOAD + HYBRID_ENTRY)

IsoMbrLoadError:
    /* TODO: read the boot image through CHS addressing when the INT 13h extensions are missing */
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
