/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory and locks of the kernel's trace databases
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntoskrnl.h>

#define NDEBUG
#include <debug.h>

#define TRACE_DATABASE_KERNEL 0x2
#define TRACE_DATABASE_NONPAGED 0x4

ULONG
NTAPI
RtlpTraceTableOffset(VOID)
{
    return FIELD_OFFSET(RTL_TRACE_DATABASE, NoOfBuckets);
}

ULONG
NTAPI
RtlpTraceDatabaseFlags(
    _In_ ULONG Flags)
{
    return Flags | TRACE_DATABASE_KERNEL;
}

PVOID
NTAPI
RtlpAllocateTraceMemory(
    _In_ ULONG Flags,
    _In_ ULONG Tag,
    _Inout_ PSIZE_T Size)
{
    *Size = ROUND_TO_PAGES(*Size);
    return ExAllocatePoolWithTag((Flags & TRACE_DATABASE_NONPAGED) ? NonPagedPoolNx : PagedPool, *Size, Tag);
}

VOID
NTAPI
RtlpFreeTraceMemory(
    _In_ PVOID Memory,
    _In_ ULONG Tag)
{
    ExFreePoolWithTag(Memory, Tag);
}

BOOLEAN
NTAPI
RtlpInitializeTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database)
{
    if (Database->Flags & TRACE_DATABASE_NONPAGED)
        KeInitializeSpinLock(&Database->u.SpinLock);
    else
        ExInitializeFastMutex(&Database->u.FastMutex);
    return TRUE;
}

VOID
NTAPI
RtlpDeleteTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database)
{
    ASSERT(Database->Owner == NULL);
}

VOID
NTAPI
RtlpAcquireTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database)
{
    KIRQL OldIrql;

    ASSERT(Database->Owner != KeGetCurrentThread());

    if (Database->Flags & TRACE_DATABASE_NONPAGED)
    {
        KeAcquireSpinLock(&Database->u.SpinLock, &OldIrql);
        Database->SavedIrql = OldIrql;
    }
    else
    {
        ExAcquireFastMutex(&Database->u.FastMutex);
    }

    ASSERT(Database->Owner == NULL);
    Database->Owner = KeGetCurrentThread();
}

VOID
NTAPI
RtlpReleaseTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database)
{
    ASSERT(Database->Owner == KeGetCurrentThread());
    Database->Owner = NULL;

    if (Database->Flags & TRACE_DATABASE_NONPAGED)
        KeReleaseSpinLock(&Database->u.SpinLock, Database->SavedIrql);
    else
        ExReleaseFastMutex(&Database->u.FastMutex);
}
