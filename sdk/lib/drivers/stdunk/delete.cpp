/*
 * PROJECT:     LiberNT Driver Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Release of kernel-mode objects, for drivers that do not bring their own
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>

void
__cdecl
operator delete(
    PVOID Memory) noexcept
{
    if (Memory != NULL)
        ExFreePool(Memory);
}

void
__cdecl
operator delete(
    PVOID Memory,
    size_t Size) noexcept
{
    UNREFERENCED_PARAMETER(Size);
    operator delete(Memory);
}

void
__cdecl
operator delete(
    PVOID Memory,
    ULONG Tag) noexcept
{
    if (Memory != NULL)
        ExFreePoolWithTag(Memory, Tag);
}

void
__cdecl
operator delete[](
    PVOID Memory) noexcept
{
    operator delete(Memory);
}

void
__cdecl
operator delete[](
    PVOID Memory,
    size_t Size) noexcept
{
    UNREFERENCED_PARAMETER(Size);
    operator delete(Memory);
}
