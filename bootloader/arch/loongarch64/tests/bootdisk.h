/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Bound PCI resources and block requests in the single-disk boot test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline BOOLEAN
KiBootBarLength(ULONG64 Address, ULONG64 Mask, ULONG64 Limit, ULONG *Length)
{
    ULONG64 Size = ~Mask + 1;

    if (!Address || !Size || Size > 0xffffffffU || (Size & (Size - 1)) ||
        (Address & (Size - 1)) || Address >= Limit || Size > Limit - Address)
    {
        return FALSE;
    }
    *Length = (ULONG)Size;
    return TRUE;
}

static inline BOOLEAN
KiBootDiskRange(ULONG64 Capacity, ULONG64 Sector, ULONG64 Count)
{
    return Count && Sector < Capacity && Count <= Capacity - Sector;
}

typedef struct _KI_BOOT_FILE
{
    void *Handle;
    void *Header;
    ULONG Length;
    ULONG ReadLimit;
    ULONG ShortBytes;
    ULONG PageReads;
    ULONG BytesRead;
} KI_BOOT_FILE;

struct _LOADER_PARAMETER_BLOCK;
BOOLEAN KiRunDiskProbe(struct _LOADER_PARAMETER_BLOCK *Block, KI_BOOT_FILE *Native, KI_BOOT_FILE *Ntdll);
NTSTATUS KiReadBootData(KI_BOOT_FILE *Source, ULONG64 Offset, ULONG Length, void *Buffer);
NTSTATUS KiReadBootPage(void *Context, ULONG64 Offset, ULONG Length, void *Buffer);
BOOLEAN KiTestSessionImage(KI_BOOT_FILE *File);
BOOLEAN KiReadBootSectors(ULONG64 Sector, ULONG Count, void *Buffer);
BOOLEAN KiCheckBootVolume(struct _LOADER_PARAMETER_BLOCK *Block, ULONG64 Capacity, const void *Signature);
