/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the sizes of the stacks made for threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

NTSTATUS NTAPI RtlCreateUserStack(SIZE_T Commit, SIZE_T Reserve, ULONG_PTR ZeroBits, SIZE_T CommitAlignment, SIZE_T ReserveAlignment, PINITIAL_TEB InitialTeb);
VOID NTAPI RtlFreeUserStack(PVOID AllocationBase);

#define UNTOUCHED ((PVOID)(ULONG_PTR)0x1230)

typedef struct
{
    SIZE_T Commit;
    SIZE_T Reserve;
    SIZE_T CommitAlignment;
    SIZE_T ReserveAlignment;
    NTSTATUS Status;
    SIZE_T Committed;
    SIZE_T Guard;
    SIZE_T Reserved;
} STACK_CASE;

#ifdef _WIN64
static DWORD WINAPI EmptyThread(PVOID Parameter)
{
    return 0;
}
#endif

static SIZE_T GuardSize(PVOID StackLimit, PVOID AllocationBase)
{
    MEMORY_BASIC_INFORMATION Info;

    if (StackLimit == AllocationBase) return 0;
    if (VirtualQuery((PUCHAR)StackLimit - 1, &Info, sizeof(Info)) != sizeof(Info)) return MAXULONG_PTR;
    if (Info.State != MEM_COMMIT) return 0;
    ok_hex(Info.Protect, PAGE_READWRITE | PAGE_GUARD);
    return Info.RegionSize;
}

static void TestRtlStacks(SIZE_T ImageReserve, SIZE_T ImageCommit)
{
    static const STACK_CASE Cases[] =
    {
        { 0x1000, 0x10000, 0x1000, 0x10000, STATUS_SUCCESS, 0x1000, 0x3000, 0x10000 },
        { 0xD000, 0x10000, 0x1000, 0x10000, STATUS_SUCCESS, 0xD000, 0x3000, 0x10000 },
        { 0xD001, 0x10000, 0x1000, 0x10000, STATUS_SUCCESS, 0xE000, 0, 0x10000 },
        { 0xF000, 0x10000, 0x1000, 0x10000, STATUS_SUCCESS, 0xF000, 0, 0x10000 },
        { 0xFFFF, 0x10000, 0x1000, 0x10000, STATUS_SUCCESS, 0x10000, 0, 0x10000 },
        { 0x10000, 0x10000, 0x1000, 0x10000, STATUS_SUCCESS, 0x10000, 0x3000, 0x100000 },
        { 0x11000, 0x10000, 0x1000, 0x10000, STATUS_SUCCESS, 0x11000, 0x3000, 0x100000 },
        { 0x100000, 0x20000, 0x1000, 0x10000, STATUS_SUCCESS, 0x100000, 0, 0x100000 },
        { 0x100001, 0x20000, 0x1000, 0x10000, STATUS_SUCCESS, 0x101000, 0x3000, 0x200000 },
        { 0x1000, 0x5000, 0x1000, 0x1000, STATUS_SUCCESS, 0x1000, 0x3000, 0x5000 },
        { 0x1000, 0x180001, 0x1000, 0x10000, STATUS_SUCCESS, 0x1000, 0x3000, 0x190000 },
        { 0x3000, 0x110000, 1, 1, STATUS_SUCCESS, 0x3000, 0x1000, 0x110000 },
        { 0x3000, 0x110000, 0x800, 0x1000, STATUS_SUCCESS, 0x3000, 0x2000, 0x110000 },
        { 0x3000, 0x110000, 0x4000, 0x40000, STATUS_SUCCESS, 0x4000, 0xC000, 0x140000 },
        { 0x1000, 0x100000, 0x40000, 0x40000, STATUS_SUCCESS, 0x40000, 0xC0000, 0x100000 },
        { 0x1000, 0x80000, 0x40000, 0x40000, STATUS_SUCCESS, 0x40000, 0, 0x80000 },
        { 0x3000, 0x110000, 0, 1, STATUS_INVALID_PARAMETER },
        { 0x3000, 0x110000, 1, 0, STATUS_INVALID_PARAMETER },
        { 0x3000, 0x110000, 0x1000, 0x800, STATUS_INVALID_PARAMETER },
        { 0x3000, 0x110000, 0x10000, 0x1000, STATUS_INVALID_PARAMETER },
        { MAXULONG_PTR, 0x110000, 1, 1, STATUS_INVALID_PARAMETER },
        { 0x1000, MAXULONG_PTR, 1, 1, STATUS_INVALID_PARAMETER },
        { 0x1000, MAXULONG_PTR - 0x7FFF, 0x1000, 0x10000, STATUS_INVALID_PARAMETER },
    };
    MEMORY_BASIC_INFORMATION Info;
    INITIAL_TEB Stack;
    NTSTATUS Status;
    ULONG Index;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        const STACK_CASE *Case = &Cases[Index];

        Stack.AllocatedStackBase = Stack.StackBase = UNTOUCHED;
        Status = RtlCreateUserStack(Case->Commit, Case->Reserve, 0, Case->CommitAlignment, Case->ReserveAlignment, &Stack);
        ok(Status == Case->Status, "%lu: status is 0x%lx, expected 0x%lx\n", Index, Status, Case->Status);
        if (!NT_SUCCESS(Status))
        {
            ok_ptr(Stack.AllocatedStackBase, UNTOUCHED);
            ok_ptr(Stack.StackBase, UNTOUCHED);
            continue;
        }

        ok_ptr(Stack.PreviousStackBase, NULL);
        ok_ptr(Stack.PreviousStackLimit, NULL);
        ok((SIZE_T)((PUCHAR)Stack.StackBase - (PUCHAR)Stack.AllocatedStackBase) == Case->Reserved, "%lu: reserve is %p, expected %p\n",
           Index, (PVOID)((PUCHAR)Stack.StackBase - (PUCHAR)Stack.AllocatedStackBase), (PVOID)Case->Reserved);
        ok((SIZE_T)((PUCHAR)Stack.StackBase - (PUCHAR)Stack.StackLimit) == Case->Committed, "%lu: commit is %p, expected %p\n",
           Index, (PVOID)((PUCHAR)Stack.StackBase - (PUCHAR)Stack.StackLimit), (PVOID)Case->Committed);
        ok(GuardSize(Stack.StackLimit, Stack.AllocatedStackBase) == Case->Guard, "%lu: guard is %p, expected %p\n",
           Index, (PVOID)GuardSize(Stack.StackLimit, Stack.AllocatedStackBase), (PVOID)Case->Guard);

        RtlFreeUserStack(Stack.AllocatedStackBase);
        VirtualQuery(Stack.AllocatedStackBase, &Info, sizeof(Info));
        ok_hex(Info.State, MEM_FREE);
    }

    ok_ntstatus(RtlCreateUserStack(0, 0, 0, 1, 1, &Stack), STATUS_SUCCESS);
    ok_ptr((PVOID)((PUCHAR)Stack.StackBase - (PUCHAR)Stack.AllocatedStackBase), (PVOID)ImageReserve);
    ok_ptr((PVOID)((PUCHAR)Stack.StackBase - (PUCHAR)Stack.StackLimit), (PVOID)ImageCommit);
    RtlFreeUserStack(Stack.AllocatedStackBase);
}

#ifdef _WIN64
static void TestThreadStacks(SIZE_T ImageReserve, SIZE_T ImageCommit)
{
    static const struct
    {
        SIZE_T Commit;
        SIZE_T Reserve;
        SIZE_T Committed;
        SIZE_T Guard;
        SIZE_T Reserved;
    } Cases[] =
    {
        { 0, 0, 0, 0x3000, 0 },
        { 0x2000, 0, 0x2000, 0x3000, 0 },
        { 0x1000, 0x1000, 0x1000, 0x3000, 0x100000 },
        { 0x1000, 0x5000, 0x1000, 0x3000, 0x10000 },
        { 0xD000, 0x10000, 0xD000, 0x3000, 0x10000 },
        { 0xE000, 0x10000, 0xE000, 0, 0x10000 },
        { 0x10000, 0x10000, 0x10000, 0x3000, 0x100000 },
        { 0x1000, 0x110001, 0x1000, 0x3000, 0x120000 },
        { 0x100000, 0x10000, 0x100000, 0, 0x100000 },
        { 0x100001, 0x10000, 0x101000, 0x3000, 0x200000 },
    };
    THREAD_BASIC_INFORMATION Basic;
    HANDLE Thread;
    NTSTATUS Status;
    ULONG Index;
    PTEB Teb;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        SIZE_T Reserved = Cases[Index].Reserved ? Cases[Index].Reserved : ImageReserve;
        SIZE_T Committed = Cases[Index].Committed ? Cases[Index].Committed : ImageCommit;

        Status = RtlCreateUserThread(NtCurrentProcess(), NULL, TRUE, 0, Cases[Index].Reserve, Cases[Index].Commit,
                                     (PTHREAD_START_ROUTINE)EmptyThread, NULL, &Thread, NULL);
        ok_ntstatus(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status)) continue;

        ok_ntstatus(NtQueryInformationThread(Thread, ThreadBasicInformation, &Basic, sizeof(Basic), NULL), STATUS_SUCCESS);
        Teb = Basic.TebBaseAddress;
        ok((SIZE_T)((PUCHAR)Teb->NtTib.StackBase - (PUCHAR)Teb->DeallocationStack) == Reserved, "%lu: reserve is %p, expected %p\n",
           Index, (PVOID)((PUCHAR)Teb->NtTib.StackBase - (PUCHAR)Teb->DeallocationStack), (PVOID)Reserved);
        ok((SIZE_T)((PUCHAR)Teb->NtTib.StackBase - (PUCHAR)Teb->NtTib.StackLimit) == Committed, "%lu: commit is %p, expected %p\n",
           Index, (PVOID)((PUCHAR)Teb->NtTib.StackBase - (PUCHAR)Teb->NtTib.StackLimit), (PVOID)Committed);
        ok(GuardSize(Teb->NtTib.StackLimit, Teb->DeallocationStack) == Cases[Index].Guard, "%lu: guard is %p, expected %p\n",
           Index, (PVOID)GuardSize(Teb->NtTib.StackLimit, Teb->DeallocationStack), (PVOID)Cases[Index].Guard);

        ResumeThread(Thread);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
    }
}
#endif

START_TEST(UserStackLayout)
{
    PIMAGE_NT_HEADERS Headers = RtlImageNtHeader(GetModuleHandleW(NULL));

    TestRtlStacks(Headers->OptionalHeader.SizeOfStackReserve, Headers->OptionalHeader.SizeOfStackCommit);
#ifdef _WIN64
    TestThreadStacks(Headers->OptionalHeader.SizeOfStackReserve, Headers->OptionalHeader.SizeOfStackCommit);
#endif
}
