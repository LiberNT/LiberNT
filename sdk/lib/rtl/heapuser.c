/*
 * COPYRIGHT:       See COPYING in the top level directory
 * PROJECT:         ReactOS system libraries
 * FILE:            lib/rtl/heapuser.c
 * PURPOSE:         RTL Heap backend allocator (user mode only functions)
 * PROGRAMMERS:     Copyright 2010 Aleksey Bragin
 * COPYRIGHT:       Copyright 2026 LiberNT
 */

#include <rtl.h>
#include <heap.h>

#define NDEBUG
#include <debug.h>

#define PEB_HEAP_SLOTS 16

RTLP_PROCESS_HEAP_TABLE RtlpProcessHeapTable;

static PVOID RtlpPebHeaps[PEB_HEAP_SLOTS];
static RTL_CRITICAL_SECTION RtlpProcessHeapsLock;

VOID
NTAPI
RtlInitializeHeapManager(VOID)
{
    PPEB Peb = RtlGetCurrentPeb();
    NTSTATUS Status;

    Peb->NumberOfHeaps = 0;
    Peb->MaximumNumberOfHeaps = PEB_HEAP_SLOTS;
    Peb->ProcessHeaps = RtlpPebHeaps;
    Status = RtlInitializeCriticalSectionEx(&RtlpProcessHeapsLock, 0, RTL_CRITICAL_SECTION_FLAG_NO_DEBUG_INFO);
    ASSERT(NT_SUCCESS(Status));
    UNREFERENCED_PARAMETER(Status);
}

static
BOOLEAN
RtlpGrowProcessHeapTable(VOID)
{
    PVOID *Old = RtlpProcessHeapTable.Heaps, New = NULL, Address = Old;
    SIZE_T Size = max((SIZE_T)RtlpProcessHeapTable.Capacity * 2 * sizeof(PVOID), PAGE_SIZE);

    if (!NT_SUCCESS(ZwAllocateVirtualMemory(NtCurrentProcess(), &New, 0, &Size, MEM_RESERVE | MEM_COMMIT,
                                            PAGE_READWRITE)))
        return FALSE;
    if (Old)
        RtlCopyMemory(New, Old, RtlpProcessHeapTable.Count * sizeof(PVOID));
    RtlpProcessHeapTable.Heaps = New;
    RtlpProcessHeapTable.Capacity = (ULONG)(Size / sizeof(PVOID));
    if (Address)
    {
        Size = 0;
        ZwFreeVirtualMemory(NtCurrentProcess(), &Address, &Size, MEM_RELEASE);
    }
    return TRUE;
}

VOID
NTAPI
RtlpAddHeapToProcessList(
    _In_ PHEAP Heap)
{
    PPEB Peb = RtlGetCurrentPeb();

    RtlEnterCriticalSection(&RtlpProcessHeapsLock);
    if (RtlpProcessHeapTable.Count < RtlpProcessHeapTable.Capacity || RtlpGrowProcessHeapTable())
    {
        ASSERT(RtlpProcessHeapTable.Count < RtlpProcessHeapTable.Capacity);
        RtlpProcessHeapTable.Heaps[RtlpProcessHeapTable.Count] = Heap;
        ++RtlpProcessHeapTable.Count;
    }
    if (Peb->NumberOfHeaps == 0)
    {
        Peb->ProcessHeaps[0] = Heap;
        Peb->NumberOfHeaps = 1;
    }
    RtlLeaveCriticalSection(&RtlpProcessHeapsLock);
}

VOID
NTAPI
RtlpRemoveHeapFromProcessList(
    _In_ PHEAP Heap)
{
    ULONG Index;

    RtlEnterCriticalSection(&RtlpProcessHeapsLock);
    for (Index = 0; Index < RtlpProcessHeapTable.Count; ++Index)
    {
        if (RtlpProcessHeapTable.Heaps[Index] == Heap)
        {
            --RtlpProcessHeapTable.Count;
            RtlMoveMemory(&RtlpProcessHeapTable.Heaps[Index], &RtlpProcessHeapTable.Heaps[Index + 1],
                          (RtlpProcessHeapTable.Count - Index) * sizeof(PVOID));
            break;
        }
    }
    RtlLeaveCriticalSection(&RtlpProcessHeapsLock);
}

ULONG
NTAPI
RtlGetProcessHeaps(
    _In_ ULONG HeapCount,
    _Out_cap_(HeapCount) HANDLE *HeapArray)
{
    ULONG Count;

    RtlEnterCriticalSection(&RtlpProcessHeapsLock);
    Count = RtlpProcessHeapTable.Count;
    RtlCopyMemory(HeapArray, RtlpProcessHeapTable.Heaps, min(Count, HeapCount) * sizeof(HANDLE));
    RtlLeaveCriticalSection(&RtlpProcessHeapsLock);
    return Count;
}

NTSTATUS
NTAPI
RtlEnumProcessHeaps(
    _In_ PHEAP_ENUMERATION_ROUTINE HeapEnumerationRoutine,
    _In_ PVOID lParam)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Index;

    RtlEnterCriticalSection(&RtlpProcessHeapsLock);
    for (Index = 0; Index < RtlpProcessHeapTable.Count; ++Index)
    {
        Status = HeapEnumerationRoutine(RtlpProcessHeapTable.Heaps[Index], lParam);
        if (!NT_SUCCESS(Status))
            break;
        Status = STATUS_SUCCESS;
    }
    RtlLeaveCriticalSection(&RtlpProcessHeapsLock);
    return Status;
}

BOOLEAN
NTAPI
RtlValidateProcessHeaps(VOID)
{
    BOOLEAN Valid = TRUE;
    ULONG Index;

    RtlEnterCriticalSection(&RtlpProcessHeapsLock);
    for (Index = 0; Index < RtlpProcessHeapTable.Count; ++Index)
        Valid &= RtlValidateHeap(RtlpProcessHeapTable.Heaps[Index], 0, NULL);
    RtlLeaveCriticalSection(&RtlpProcessHeapsLock);
    return Valid;
}
