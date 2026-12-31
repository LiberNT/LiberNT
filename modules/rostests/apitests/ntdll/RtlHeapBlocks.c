/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Creation, blocks, walks and damage checks of heaps with a fixed size
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define HEAP_BYTES 0x40000
#define DAMAGE_CASES 7
#define WALK_SETTABLE_FLAG1 0x0020

typedef struct _WALK_STEP
{
    ULONG Offset;
    ULONG Size;
    UCHAR Overhead;
    USHORT Flags;
} WALK_STEP;

static
PVOID
CreateFixedHeap(VOID)
{
    PVOID Heap = RtlCreateHeap(0, NULL, HEAP_BYTES, 0, NULL, NULL);

    ok(Heap != NULL, "RtlCreateHeap failed\n");
    return Heap;
}

static
ULONG
OffsetIn(
    _In_ PVOID Heap,
    _In_ PVOID Address)
{
    return (ULONG)((ULONG_PTR)Address - (ULONG_PTR)Heap);
}

static
VOID
CheckNewHeap(
    _In_ SIZE_T Reserve,
    _In_ SIZE_T Commit,
    _In_ ULONG ExpectedReserve,
    _In_ ULONG ExpectedCommit)
{
    RTL_HEAP_WALK_ENTRY Entry;
    NTSTATUS Status;
    PVOID Heap;

    Heap = RtlCreateHeap(0, NULL, Reserve, Commit, NULL, NULL);
    ok(Heap != NULL, "Reserve 0x%Ix commit 0x%Ix: no heap\n", (UINT_PTR)Reserve, (UINT_PTR)Commit);
    if (!Heap)
        return;

    RtlZeroMemory(&Entry, sizeof(Entry));
    Status = RtlWalkHeap(Heap, &Entry);
    ok_ntstatus(Status, STATUS_SUCCESS);
    ok(Entry.DataAddress == Heap, "Region at %p, heap %p\n", Entry.DataAddress, Heap);
    ok(Entry.Flags == RTL_HEAP_ENTRY_REGION, "Flags 0x%x\n", Entry.Flags);
    ok(Entry.Segment.CommittedSize == ExpectedCommit, "Reserve 0x%Ix commit 0x%Ix: committed 0x%lx, expected 0x%lx\n",
       (UINT_PTR)Reserve, (UINT_PTR)Commit, Entry.Segment.CommittedSize, ExpectedCommit);
    ok(Entry.Segment.CommittedSize + Entry.Segment.UnCommittedSize == ExpectedReserve,
       "Reserve 0x%Ix commit 0x%Ix: reserved 0x%lx, expected 0x%lx\n", (UINT_PTR)Reserve, (UINT_PTR)Commit,
       Entry.Segment.CommittedSize + Entry.Segment.UnCommittedSize, ExpectedReserve);
    ok(OffsetIn(Heap, Entry.Segment.LastEntry) == ExpectedReserve, "Region ends at 0x%lx\n",
       OffsetIn(Heap, Entry.Segment.LastEntry));
    ok_ptr(RtlDestroyHeap(Heap), NULL);
}

START_TEST(RtlCreateHeap)
{
    static const ULONG Compatible[] = { 0, 2 };
    ULONG Index, Value;
    PVOID Heap;
    NTSTATUS Status;

    CheckNewHeap(0, 0, 0x10000, 0x2000);
    CheckNewHeap(0, 0x20000, 0x20000, 0x20000);
    CheckNewHeap(1, 0, 0x2000, 0x2000);
    CheckNewHeap(0x1000, 0x1000, 0x2000, 0x2000);
    CheckNewHeap(0x10001, 0x1001, 0x12000, 0x2000);
    CheckNewHeap(0x20000, 0xFFFF, 0x20000, 0x10000);
    CheckNewHeap(0x100000, 0x3000, 0x100000, 0x4000);

    Heap = RtlCreateHeap(0, NULL, 0xFFFFF000, 0, NULL, NULL);
    ok_ptr(Heap, NULL);
    if (Heap)
        RtlDestroyHeap(Heap);
    Heap = RtlCreateHeap(0, NULL, MAXULONG_PTR, 0, NULL, NULL);
    ok_ptr(Heap, NULL);
    Heap = RtlCreateHeap(0, NULL, 0, MAXULONG_PTR, NULL, NULL);
    ok_ptr(Heap, NULL);

    for (Index = 0; Index < RTL_NUMBER_OF(Compatible); ++Index)
    {
        Heap = RtlCreateHeap(Index ? HEAP_GROWABLE : 0, NULL, 0, 0, NULL, NULL);
        Value = 0x55;
        Status = RtlQueryHeapInformation(Heap, HeapCompatibilityInformation, &Value, sizeof(Value), NULL);
        ok_ntstatus(Status, STATUS_SUCCESS);
        ok(Value == Compatible[Index], "Growable %lu: front end %lu\n", Index, Value);
        RtlDestroyHeap(Heap);
    }
    ok_ptr(RtlDestroyHeap(NULL), NULL);
    ok_ptr(RtlDestroyHeap(RtlGetProcessHeap()), RtlGetProcessHeap());
}

START_TEST(RtlWalkHeap)
{
    static const WALK_STEP Steps[] =
    {
        { 0, 0x740, 0, RTL_HEAP_ENTRY_REGION },
        { 0x750, 100, 12, RTL_HEAP_ENTRY_BUSY },
        { 0x7C0, 100, 0x2C, RTL_HEAP_ENTRY_BUSY | RTL_HEAP_ENTRY_BLOCK | WALK_SETTABLE_FLAG1 },
        { 0x860, 0x2FF0, 0x20, 0 },
        { 0x3860, 50, 0x1E, RTL_HEAP_ENTRY_BUSY | WALK_SETTABLE_FLAG1 },
        { 0x38C0, 0x2700, 0x20, 0 },
        { 0x6000, 0x3A000, 0, RTL_HEAP_ENTRY_UNCOMMITTED },
    };
    RTL_HEAP_WALK_ENTRY Entry;
    PVOID Heap = CreateFixedHeap(), Tagged, Middle;
    NTSTATUS Status;
    ULONG Index;

    if (!Heap)
        return;
    RtlAllocateHeap(Heap, 0, 100);
    Tagged = RtlAllocateHeap(Heap, HEAP_SETTABLE_USER_VALUE | HEAP_SETTABLE_USER_FLAG1, 100);
    Middle = RtlAllocateHeap(Heap, 0, 0x3000);
    RtlAllocateHeap(Heap, HEAP_SETTABLE_USER_FLAG1, 50);
    RtlFreeHeap(Heap, 0, Middle);
    RtlSetUserValueHeap(Heap, 0, Tagged, (PVOID)0x1234);

    RtlFillMemory(&Entry, sizeof(Entry), 0xCC);
    Entry.DataAddress = NULL;
    for (Index = 0; Index < RTL_NUMBER_OF(Steps); ++Index)
    {
        Status = RtlWalkHeap(Heap, &Entry);
        ok(Status == STATUS_SUCCESS, "Step %lu: status 0x%08lx\n", Index, Status);
        if (Status != STATUS_SUCCESS)
            break;
        ok(OffsetIn(Heap, Entry.DataAddress) == Steps[Index].Offset, "Step %lu: offset 0x%lx\n", Index,
           OffsetIn(Heap, Entry.DataAddress));
        ok(Entry.DataSize == Steps[Index].Size, "Step %lu: size 0x%Ix\n", Index, (UINT_PTR)Entry.DataSize);
        ok(Entry.OverheadBytes == Steps[Index].Overhead, "Step %lu: overhead 0x%x\n", Index, Entry.OverheadBytes);
        ok(Entry.Flags == Steps[Index].Flags, "Step %lu: flags 0x%x\n", Index, Entry.Flags);
        ok(Entry.SegmentIndex == 0, "Step %lu: segment %u\n", Index, Entry.SegmentIndex);
        if (Entry.Flags & RTL_HEAP_ENTRY_BLOCK)
            ok(Entry.Block.Settable == 0x1234, "Step %lu: value 0x%Ix\n", Index, (UINT_PTR)Entry.Block.Settable);
    }
    if (Index == RTL_NUMBER_OF(Steps))
        ok_ntstatus(RtlWalkHeap(Heap, &Entry), STATUS_NO_MORE_ENTRIES);
    RtlDestroyHeap(Heap);
}

static
PVOID
DamageHeap(
    _In_ PVOID Heap,
    _In_ ULONG Case)
{
    PUCHAR First = RtlAllocateHeap(Heap, 0, 100);
    PUCHAR Second = RtlAllocateHeap(Heap, 0, 100);

    RtlAllocateHeap(Heap, 0, 100);
    switch (Case)
    {
        case 0:
            return First + 8;
        case 1:
            return Second + 16;
        case 2:
            RtlFreeHeap(Heap, 0, Second);
            return Second;
        case 3:
            RtlFillMemory(First + 100, 28, 0xEE);
            return Second;
        case 4:
            return (PUCHAR)Heap + 0x800;
        case 5:
            First[-8] ^= 1;
            return First;
        default:
            First[-6] ^= 0xFF;
            return First;
    }
}

static
LONG
CALLBACK
ExitWithException(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    PEXCEPTION_RECORD Record = Pointers->ExceptionRecord;

    if (Record->ExceptionCode == STATUS_HEAP_CORRUPTION && Record->NumberParameters == 1 &&
        (Record->ExceptionFlags & EXCEPTION_NONCONTINUABLE))
        NtTerminateProcess(NtCurrentProcess(), 0x1234);
    NtTerminateProcess(NtCurrentProcess(), Record->ExceptionCode);
    return EXCEPTION_CONTINUE_SEARCH;
}

static
VOID
RunWithDamagedHeap(
    _In_ ULONG Case,
    _In_ BOOL Validate)
{
    PVOID Heap = RtlCreateHeap(0, NULL, HEAP_BYTES, 0, NULL, NULL);
    PVOID Block = DamageHeap(Heap, Case);

    RtlAddVectoredExceptionHandler(1, ExitWithException);
    if (Validate)
        NtTerminateProcess(NtCurrentProcess(), RtlValidateHeap(Heap, 0, NULL) ? 2 : 3);
    RtlFreeHeap(Heap, 0, Block);
    NtTerminateProcess(NtCurrentProcess(), 1);
}

static
VOID
CheckDamagedChild(
    _In_ PCWSTR Path,
    _In_ ULONG Case,
    _In_ BOOL Validate,
    _In_ DWORD Expected)
{
    WCHAR Command[MAX_PATH + 40];
    PROCESS_INFORMATION Process;
    STARTUPINFOW Startup;
    DWORD ExitCode;

    StringCbPrintfW(Command, sizeof(Command), L"\"%ls\" RtlValidateHeap %lu %d", Path, Case, Validate);
    RtlZeroMemory(&Startup, sizeof(Startup));
    Startup.cb = sizeof(Startup);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "Case %lu: CreateProcessW failed, error %lu\n", Case, GetLastError());
        return;
    }
    WaitForSingleObject(Process.hProcess, INFINITE);
    ok(GetExitCodeProcess(Process.hProcess, &ExitCode), "GetExitCodeProcess failed\n");
    ok(ExitCode == Expected, "Case %lu, validate %d: ended with 0x%08lx, expected 0x%08lx\n",
       Case, Validate, ExitCode, Expected);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(RtlValidateHeap)
{
    static const DWORD WholeHeap[DAMAGE_CASES] = { 2, 2, 2, 0x1234, 2, 0x1234, 0x1234 };
    WCHAR Path[MAX_PATH];
    PVOID Heap, Block;
    ULONG Case, Length;
    char **Arguments;

    if (winetest_get_mainargs(&Arguments) >= 4)
    {
        RunWithDamagedHeap(atoi(Arguments[2]), atoi(Arguments[3]));
        return;
    }

    Heap = CreateFixedHeap();
    if (!Heap)
        return;
    Block = RtlAllocateHeap(Heap, 0, 100);
    ok_int(RtlValidateHeap(Heap, 0, Block), TRUE);
    ok_int(RtlValidateHeap(Heap, 0, NULL), TRUE);
    RtlDestroyHeap(Heap);

    Length = GetModuleFileNameW(NULL, Path, RTL_NUMBER_OF(Path));
    ok(Length != 0 && Length < RTL_NUMBER_OF(Path), "GetModuleFileNameW returned %lu\n", Length);
    for (Case = 0; Case < DAMAGE_CASES; ++Case)
    {
        Heap = CreateFixedHeap();
        if (!Heap)
            return;
        Block = DamageHeap(Heap, Case);
        ok(RtlValidateHeap(Heap, 0, Block) == FALSE, "Case %lu: the block is valid\n", Case);
        CheckDamagedChild(Path, Case, FALSE, 0x1234);
        CheckDamagedChild(Path, Case, TRUE, WholeHeap[Case]);
    }
}
