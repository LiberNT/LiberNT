/*
 * PROJECT:     LiberNT Linux Subsystem
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Fault-recoverable Linux user memory transfers on LoongArch64
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "../lxcore.h"

NTSTATUS NTAPI KiLa64CopyFromUser(PVOID Destination, const VOID *Source, SIZE_T Length);
NTSTATUS NTAPI KiLa64CopyToUser(PVOID Destination, const VOID *Source, SIZE_T Length);

LONG64
LxCopyFromUser(PVOID Destination, ULONG64 Source, SIZE_T Length)
{
    while (!NT_SUCCESS(KiLa64CopyFromUser(Destination, (PVOID)Source, Length)))
    {
        if (!LxMmFaultIn(Source, Length, FALSE))
            return -LX_EFAULT;
    }
    return 0;
}

LONG64
LxCopyToUser(ULONG64 Destination, const VOID *Source, SIZE_T Length)
{
    while (!NT_SUCCESS(KiLa64CopyToUser((PVOID)Destination, Source, Length)))
    {
        if (!LxMmFaultIn(Destination, Length, TRUE))
            return -LX_EFAULT;
    }
    return 0;
}

LONG64
LxZeroUser(ULONG64 Destination, SIZE_T Length)
{
    static const UCHAR Zero[LX_PAGE_SIZE];
    SIZE_T Chunk;

    while (Length)
    {
        Chunk = min(Length, sizeof(Zero));
        if (LxCopyToUser(Destination, Zero, Chunk) != 0)
            return -LX_EFAULT;
        Destination += Chunk;
        Length -= Chunk;
    }
    return 0;
}

LONG64
LxCopyStringFromUser(ULONG64 Source, PSTR *String, SIZE_T MaxLength)
{
    CHAR Block[128];
    SIZE_T Index = 0, Chunk, Offset;
    PSTR Buffer;

    *String = NULL;
    while (Index < MaxLength)
    {
        Chunk = min(MaxLength - Index, sizeof(Block));
        Chunk = min(Chunk, LX_PAGE_SIZE - ((Source + Index) & (LX_PAGE_SIZE - 1)));
        if (LxCopyFromUser(Block, Source + Index, Chunk) != 0)
            return -LX_EFAULT;
        for (Offset = 0; Offset < Chunk; Offset++)
        {
            if (Block[Offset] != '\0')
                continue;
            Buffer = LxAllocString(Index + Offset + 1);
            if (Buffer == NULL)
                return -LX_ENOMEM;
            if (LxCopyFromUser(Buffer, Source, Index) != 0)
            {
                LxFree(Buffer);
                return -LX_EFAULT;
            }
            RtlCopyMemory(Buffer + Index, Block, Offset + 1);
            *String = Buffer;
            return 0;
        }
        Index += Chunk;
    }
    return -LX_ENAMETOOLONG;
}
