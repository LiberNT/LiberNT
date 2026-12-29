/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntos/mm/nt/image.h
 * PURPOSE:     Classify PE images, section protections and relocation types
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

static inline
ULONG
MiImageSectionProtection(
    _In_ ULONG Characteristics)
{
    BOOLEAN Execute = (BOOLEAN)((Characteristics & IMAGE_SCN_MEM_EXECUTE) != 0);

    if (Characteristics & IMAGE_SCN_MEM_WRITE)
        return Execute ? MI_PROT_EXECUTE_READWRITE : MI_PROT_READWRITE;

    if (Characteristics & IMAGE_SCN_MEM_READ)
        return Execute ? MI_PROT_EXECUTE_READ : MI_PROT_READONLY;

    return Execute ? MI_PROT_EXECUTE : MI_PROT_NOACCESS;
}

static inline
BOOLEAN
MiIsImageMachine64Bit(
    _In_ USHORT Machine)
{
    return (BOOLEAN)(Machine == IMAGE_FILE_MACHINE_AMD64 ||
                     Machine == IMAGE_FILE_MACHINE_ARM64 ||
                     Machine == IMAGE_FILE_MACHINE_ARM64EC ||
                     Machine == IMAGE_FILE_MACHINE_LOONGARCH64 ||
                     Machine == IMAGE_FILE_MACHINE_RISCV64 ||
                     Machine == IMAGE_FILE_MACHINE_IA64 ||
                     Machine == IMAGE_FILE_MACHINE_ALPHA64);
}

static inline
BOOLEAN
MiIsImageMachine32Bit(
    _In_ USHORT Machine)
{
    return (BOOLEAN)(Machine == IMAGE_FILE_MACHINE_I386 ||
                     Machine == IMAGE_FILE_MACHINE_ARMV7 ||
                     Machine == IMAGE_FILE_MACHINE_ARM ||
                     Machine == IMAGE_FILE_MACHINE_THUMB ||
                     Machine == IMAGE_FILE_MACHINE_POWERPC);
}

static inline
ULONG
MiImageFixupTypes(
    _In_ USHORT Machine)
{
    ULONG Types = (1 << MI_FIXUP_ABSOLUTE) | (1 << MI_FIXUP_HIGHLOW) | (1 << MI_FIXUP_DIR64);

    switch (Machine)
    {
        case IMAGE_FILE_MACHINE_ARM64:
        case IMAGE_FILE_MACHINE_AMD64:
        case IMAGE_FILE_MACHINE_I386:
        case IMAGE_FILE_MACHINE_ARMNT:
            return Types | (1 << MI_FIXUP_THUMB_MOV32);
        case IMAGE_FILE_MACHINE_POWERPC:
            return Types | (1 << MI_FIXUP_HIGH) | (1 << MI_FIXUP_LOW) | (1 << MI_FIXUP_HIGHADJ);
        default:
            return Types;
    }
}
