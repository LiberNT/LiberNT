/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Locks, memory and settings of user-mode heaps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntdll.h>

#define NDEBUG
#include <debug.h>

#ifndef FAST_FAIL_HEAP_METADATA_CORRUPTION
#define FAST_FAIL_HEAP_METADATA_CORRUPTION 50
#endif

NTSTATUS
NTAPI
RtlpFreeExecutableMemory(
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG FreeType);

#define HEAP_LOCK_SPIN_COUNT 4000

NTSTATUS
NTAPI
RtlInitializeHeapLock(
    _Inout_ PHEAP_LOCK *Lock)
{
    return RtlInitializeCriticalSectionEx(&(*Lock)->CriticalSection, HEAP_LOCK_SPIN_COUNT,
                                          RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO);
}

NTSTATUS
NTAPI
RtlDeleteHeapLock(
    _Inout_ PHEAP_LOCK Lock)
{
    return RtlDeleteCriticalSection(&Lock->CriticalSection);
}

NTSTATUS
NTAPI
RtlEnterHeapLock(
    _Inout_ PHEAP_LOCK Lock,
    _In_ BOOLEAN Exclusive)
{
    UNREFERENCED_PARAMETER(Exclusive);
    return RtlEnterCriticalSection(&Lock->CriticalSection);
}

BOOLEAN
NTAPI
RtlTryEnterHeapLock(
    _Inout_ PHEAP_LOCK Lock,
    _In_ BOOLEAN Exclusive)
{
    UNREFERENCED_PARAMETER(Exclusive);
    return (BOOLEAN)RtlTryEnterCriticalSection(&Lock->CriticalSection);
}

NTSTATUS
NTAPI
RtlLeaveHeapLock(
    _Inout_ PHEAP_LOCK Lock)
{
    return RtlLeaveCriticalSection(&Lock->CriticalSection);
}

VOID
NTAPI
RtlpSetHeapParameters(
    _Inout_ PRTL_HEAP_PARAMETERS Parameters)
{
    PPEB Peb = NtCurrentPeb();

    if (!Parameters->SegmentReserve)
        Parameters->SegmentReserve = Peb->HeapSegmentReserve;
    if (!Parameters->SegmentCommit)
        Parameters->SegmentCommit = Peb->HeapSegmentCommit;
    if (!Parameters->DeCommitFreeBlockThreshold)
        Parameters->DeCommitFreeBlockThreshold = Peb->HeapDeCommitFreeBlockThreshold;
    if (!Parameters->DeCommitTotalFreeThreshold)
        Parameters->DeCommitTotalFreeThreshold = Peb->HeapDeCommitTotalFreeThreshold;
}

NTSTATUS
NTAPI
RtlpFreeHeapMemory(
    _In_ BOOLEAN Executable,
    _Inout_ PVOID *BaseAddress,
    _Inout_ PSIZE_T Size,
    _In_ ULONG FreeType)
{
    PVOID Base = *BaseAddress;
    SIZE_T Bytes = *Size;
    NTSTATUS Status;

    if (Executable)
        return RtlpFreeExecutableMemory(BaseAddress, Size, FreeType);

    Status = NtFreeVirtualMemory(NtCurrentProcess(), BaseAddress, Size, FreeType);
    if (Status == STATUS_INVALID_PAGE_PROTECTION && RtlFlushSecureMemoryCache(Base, Bytes))
    {
        *BaseAddress = Base;
        *Size = Bytes;
        Status = NtFreeVirtualMemory(NtCurrentProcess(), BaseAddress, Size, FreeType);
    }
    return Status;
}

static
LONG
RtlpFilterHeapCorruption(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    RtlUnhandledExceptionFilter(Pointers);
    return EXCEPTION_EXECUTE_HANDLER;
}

DECLSPEC_NORETURN
VOID
NTAPI
RtlpReportHeapCorruption(
    _In_ PVOID Heap,
    _In_opt_ PVOID Block)
{
    EXCEPTION_RECORD Record;

    DPRINT1("Heap %p is damaged at block %p\n", Heap, Block);
    RtlZeroMemory(&Record, sizeof(Record));
    Record.ExceptionCode = STATUS_HEAP_CORRUPTION;
    Record.ExceptionFlags = EXCEPTION_NONCONTINUABLE;
    Record.NumberParameters = 1;
    Record.ExceptionInformation[0] = (ULONG_PTR)Block;
    _SEH2_TRY
    {
        RtlRaiseException(&Record);
    }
    _SEH2_EXCEPT(RtlpFilterHeapCorruption(_SEH2_GetExceptionInformation()))
    {
        NtTerminateProcess(NtCurrentProcess(), STATUS_HEAP_CORRUPTION);
    }
    _SEH2_END;
    __fastfail(FAST_FAIL_HEAP_METADATA_CORRUPTION);
}
