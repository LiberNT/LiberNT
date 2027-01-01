/*
 * PROJECT:     LiberNT Driver Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Allocation of kernel-mode objects, for drivers that do not bring their own
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

/* The memory of a new object is zero */
PVOID
__cdecl
operator new(
    size_t Size,
    POOL_TYPE PoolType,
    ULONG Tag) noexcept
{
    PVOID Memory = ExAllocatePoolWithTag(PoolType, Size, Tag);

    if (Memory != NULL)
        RtlZeroMemory(Memory, Size);
    return Memory;
}
