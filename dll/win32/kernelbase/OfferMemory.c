/*
 * PROJECT:     LiberNT KernelBase
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Offered memory and termination on memory exhaustion
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <winternl.h>
#include <intrin.h>

#define WORKING_SET_LOCK 1
#define PAGE_OFFSET_MASK 0xFFF

VOID WINAPI RaiseFailFastException(EXCEPTION_RECORD *Record, CONTEXT *Context, DWORD Flags);

typedef struct _VM_COUNTERS_EX2
{
    VM_COUNTERS_EX CountersEx;
    SIZE_T PrivateWorkingSetSize;
    ULONGLONG SharedCommitUsage;
} VM_COUNTERS_EX2;

static
BOOL
IsUniformRange(
    _In_ PVOID Address,
    _In_ SIZE_T Size,
    _In_ DWORD Protection)
{
    MEMORY_BASIC_INFORMATION Information;

    if (!Address || !Size || (((ULONG_PTR)Address | Size) & PAGE_OFFSET_MASK))
        return FALSE;
    return VirtualQuery(Address, &Information, sizeof(Information)) == sizeof(Information) &&
           Information.State == MEM_COMMIT && Information.Protect == Protection &&
           Information.Type != MEM_IMAGE && Information.RegionSize >= Size;
}

static
NTSTATUS
ResetRange(
    _In_ PVOID Address,
    _In_ SIZE_T Size,
    _In_ ULONG Type)
{
    return NtAllocateVirtualMemory(GetCurrentProcess(), &Address, 0, &Size, Type, PAGE_NOACCESS);
}

static
NTSTATUS
ProtectRange(
    _In_ PVOID Address,
    _In_ SIZE_T Size,
    _In_ ULONG Protection)
{
    ULONG OldProtection;

    return NtProtectVirtualMemory(GetCurrentProcess(), &Address, &Size, Protection, &OldProtection);
}

static
VOID
SetRangePriority(
    _In_ PVOID Address,
    _In_ SIZE_T Size,
    _In_ ULONG Priority)
{
    MEMORY_RANGE_ENTRY Range;

    Range.VirtualAddress = Address;
    Range.NumberOfBytes = Size;
    NtSetInformationVirtualMemory(GetCurrentProcess(), VmPagePriorityInformation, 1, &Range, &Priority,
                                  sizeof(Priority));
}

DWORD
WINAPI
OfferVirtualMemory(
    _Inout_updates_(Size) PVOID VirtualAddress,
    _In_ SIZE_T Size,
    _In_ OFFER_PRIORITY Priority)
{
    static const ULONG PagePriorities[] =
        { MEMORY_PRIORITY_VERY_LOW, MEMORY_PRIORITY_LOW, MEMORY_PRIORITY_BELOW_NORMAL, MEMORY_PRIORITY_NORMAL };
    NTSTATUS Status;
    PVOID Address = VirtualAddress;
    SIZE_T Length = Size;

    if (Priority < VmOfferPriorityVeryLow || Priority > VmOfferPriorityNormal ||
        !IsUniformRange(VirtualAddress, Size, PAGE_READWRITE))
    {
        return ERROR_INVALID_PARAMETER;
    }

    NtUnlockVirtualMemory(GetCurrentProcess(), &Address, &Length, WORKING_SET_LOCK);
    Status = ResetRange(VirtualAddress, Size, MEM_RESET);
    if (NT_SUCCESS(Status))
        Status = ProtectRange(VirtualAddress, Size, PAGE_NOACCESS);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);

    SetRangePriority(VirtualAddress, Size, PagePriorities[Priority - VmOfferPriorityVeryLow]);
    return ERROR_SUCCESS;
}

DWORD
WINAPI
ReclaimVirtualMemory(
    _In_reads_(Size) const void *VirtualAddress,
    _In_ SIZE_T Size)
{
    PVOID Address = (PVOID)VirtualAddress;
    NTSTATUS Status, UndoStatus;

    if (!IsUniformRange(Address, Size, PAGE_NOACCESS))
        return ERROR_INVALID_PARAMETER;

    SetRangePriority(Address, Size, MEMORY_PRIORITY_NORMAL);
    UndoStatus = ResetRange(Address, Size, MEM_RESET_UNDO);
    Status = ProtectRange(Address, Size, PAGE_READWRITE);
    if (!NT_SUCCESS(Status))
        return RtlNtStatusToDosError(Status);
    if (NT_SUCCESS(UndoStatus))
        return ERROR_SUCCESS;

    SetLastError(ERROR_BUSY);
    return ERROR_BUSY;
}

VOID
WINAPI
TerminateProcessOnMemoryExhaustion(
    _In_ SIZE_T FailedAllocationSize)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION Limits = { 0 };
    VM_COUNTERS_EX2 Counters = { 0 };
    EXCEPTION_RECORD Record = { 0 };

    if (!NT_SUCCESS(NtQueryInformationProcess(GetCurrentProcess(), ProcessVmCounters, &Counters, sizeof(Counters), NULL)))
        ZeroMemory(&Counters, sizeof(Counters));
    if (!NT_SUCCESS(NtQueryInformationJobObject(NULL, JobObjectExtendedLimitInformation, &Limits, sizeof(Limits), NULL)))
        ZeroMemory(&Limits, sizeof(Limits));

    Record.ExceptionCode = STATUS_FATAL_MEMORY_EXHAUSTION;
    Record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
    Record.ExceptionAddress = _ReturnAddress();
    Record.NumberParameters = 5;
    Record.ExceptionInformation[0] = FailedAllocationSize;
    Record.ExceptionInformation[1] = Counters.CountersEx.PrivateUsage;
    Record.ExceptionInformation[2] = (ULONG_PTR)Counters.SharedCommitUsage;
    if (Limits.BasicLimitInformation.LimitFlags & JOB_OBJECT_LIMIT_JOB_MEMORY)
        Record.ExceptionInformation[3] = Limits.JobMemoryLimit;
    RaiseFailFastException(&Record, NULL, 0);
    TerminateProcess(GetCurrentProcess(), STATUS_FATAL_MEMORY_EXHAUSTION);
}
