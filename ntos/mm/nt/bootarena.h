/*
 * PROJECT:     LiberNT NT Virtual Memory Subsystem
 * FILE:        ntos/mm/nt/bootarena.h
 * PURPOSE:     NVS allocation before kernel pool initialization
 *
 * SPDX-FileCopyrightText: 2026 Ahmed ARIF
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#define MI_BOOT_ARENA_BYTES (1024 * 1024)

static _Alignas(16) UCHAR MiBootArena[MI_BOOT_ARENA_BYTES];
static volatile LONG MiBootArenaUsed;

static inline PVOID
MiBootArenaAllocate(
    _In_ SIZE_T Bytes)
{
    LONG Size, Offset;

    if (!Bytes)
        Bytes = 1;
    if (Bytes > MI_BOOT_ARENA_BYTES)
        return NULL;

    Size = (LONG)((Bytes + 15) & ~(SIZE_T)15);
    ASSERT(Size > 0);
    ASSERT(Size <= MI_BOOT_ARENA_BYTES);
    for (;;)
    {
        Offset = InterlockedCompareExchange(&MiBootArenaUsed, 0, 0);
        ASSERT(Offset >= 0);
        ASSERT(Offset <= MI_BOOT_ARENA_BYTES);
        ASSERT((Offset & 15) == 0);
        if (Offset < 0 || Offset > MI_BOOT_ARENA_BYTES - Size)
            return NULL;

        if (InterlockedCompareExchange(&MiBootArenaUsed, Offset + Size, Offset) == Offset)
            return &MiBootArena[Offset];
    }
}

static inline BOOLEAN
MiBootArenaContains(_In_ PVOID Block)
{
    return (SIZE_T)Block - (SIZE_T)MiBootArena < MI_BOOT_ARENA_BYTES;
}
