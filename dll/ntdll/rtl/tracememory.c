/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Memory and locks of a process's trace databases
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#define TRACE_DATABASE_USER 0x1
#define TRACE_SEGMENT_SIZE 0x10000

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
    return Flags | TRACE_DATABASE_USER;
}

PVOID
NTAPI
RtlpAllocateTraceMemory(
    _In_ ULONG Flags,
    _In_ ULONG Tag,
    _Inout_ PSIZE_T Size)
{
    PVOID Memory = NULL;

    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Tag);

    *Size = ALIGN_UP_BY(*Size, TRACE_SEGMENT_SIZE);
    if (!NT_SUCCESS(NtAllocateVirtualMemory(NtCurrentProcess(),
                                            &Memory,
                                            0,
                                            Size,
                                            MEM_RESERVE | MEM_COMMIT,
                                            PAGE_READWRITE)))
    {
        return NULL;
    }
    return Memory;
}

VOID
NTAPI
RtlpFreeTraceMemory(
    _In_ PVOID Memory,
    _In_ ULONG Tag)
{
    SIZE_T Size = 0;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(Tag);

    Status = NtFreeVirtualMemory(NtCurrentProcess(), &Memory, &Size, MEM_RELEASE);
    ASSERT(NT_SUCCESS(Status));
}

BOOLEAN
NTAPI
RtlpInitializeTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database)
{
    return NT_SUCCESS(RtlInitializeCriticalSection(&Database->Lock));
}

VOID
NTAPI
RtlpDeleteTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database)
{
    RtlDeleteCriticalSection(&Database->Lock);
}

VOID
NTAPI
RtlpAcquireTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database)
{
    RtlEnterCriticalSection(&Database->Lock);
}

VOID
NTAPI
RtlpReleaseTraceLock(
    _Inout_ PRTL_TRACE_DATABASE Database)
{
    RtlLeaveCriticalSection(&Database->Lock);
}
