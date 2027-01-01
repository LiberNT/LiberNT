/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Where a high-entropy process gets its stacks and its other memory
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

#define CHILD_COUNT 8

#ifdef _WIN64
static const ULONG_PTR LayoutUnit = 0x10000000000;

typedef struct _LAYOUT_THREAD
{
    ULONG_PTR Stack;
    ULONG_PTR Teb;
} LAYOUT_THREAD;

static DWORD WINAPI ThreadRoutine(PVOID Parameter)
{
    LAYOUT_THREAD *Thread = Parameter;

    Thread->Stack = (ULONG_PTR)NtCurrentTeb()->NtTib.StackBase;
    Thread->Teb = (ULONG_PTR)NtCurrentTeb();
    return 0;
}

static VOID CheckThread(VOID)
{
    LAYOUT_THREAD Thread = { 0 };
    HANDLE Handle = CreateThread(NULL, 0, ThreadRoutine, &Thread, 0, NULL);

    ok(Handle != NULL, "CreateThread: %lu\n", GetLastError());
    if (Handle == NULL)
        return;
    WaitForSingleObject(Handle, INFINITE);
    CloseHandle(Handle);
    ok(Thread.Stack < LayoutUnit, "thread stack at %Ix\n", Thread.Stack);
    ok(Thread.Teb < LayoutUnit, "thread TEB at %Ix\n", Thread.Teb);
}

static VOID CheckProcess(HANDLE Process, HANDLE MainThread, PCSTR Name)
{
    PROCESS_BASIC_INFORMATION Basic;
    THREAD_BASIC_INFORMATION ThreadBasic;
    ULONG_PTR Stack = 0;
    PVOID Memory;
    NTSTATUS Status;

    Status = NtQueryInformationProcess(Process, ProcessBasicInformation, &Basic, sizeof(Basic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok((ULONG_PTR)Basic.PebBaseAddress < LayoutUnit, "%s: PEB at %p\n", Name, Basic.PebBaseAddress);

    Status = NtQueryInformationThread(MainThread, ThreadBasicInformation, &ThreadBasic, sizeof(ThreadBasic), NULL);
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok((ULONG_PTR)ThreadBasic.TebBaseAddress < LayoutUnit, "%s: TEB at %p\n", Name, ThreadBasic.TebBaseAddress);
        ok(ReadProcessMemory(Process, (PCHAR)ThreadBasic.TebBaseAddress + FIELD_OFFSET(NT_TIB, StackBase), &Stack,
                             sizeof(Stack), NULL), "%s: ReadProcessMemory: %lu\n", Name, GetLastError());
        ok(Stack != 0 && Stack < LayoutUnit, "%s: stack at %Ix\n", Name, Stack);
    }

    Memory = VirtualAllocEx(Process, NULL, 0x10000, MEM_RESERVE, PAGE_READWRITE);
    ok(Memory != NULL, "%s: VirtualAllocEx: %lu\n", Name, GetLastError());
    if (Memory == NULL)
        return;
    ok((ULONG_PTR)Memory >= Stack + LayoutUnit && (ULONG_PTR)Memory < 3 * LayoutUnit,
       "%s: memory at %p, stack at %Ix\n", Name, Memory, Stack);
    VirtualFreeEx(Process, Memory, 0, MEM_RELEASE);
}

static VOID CheckOwnMemory(VOID)
{
    PROCESS_STACK_ALLOCATION_INFORMATION Stack = { 0x100000 };
    PVOID View, Heap;
    HANDLE Section;
    NTSTATUS Status;

    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 0x10000, NULL);
    ok(Section != NULL, "CreateFileMappingW: %lu\n", GetLastError());
    View = Section ? MapViewOfFile(Section, FILE_MAP_WRITE, 0, 0, 0) : NULL;
    ok((ULONG_PTR)View >= LayoutUnit, "view at %p\n", View);
    if (View != NULL)
        UnmapViewOfFile(View);
    if (Section != NULL)
        CloseHandle(Section);

    Heap = HeapCreate(0, 0, 0);
    ok((ULONG_PTR)Heap >= LayoutUnit, "heap at %p\n", Heap);
    if (Heap != NULL)
        HeapDestroy(Heap);
    ok((ULONG_PTR)GetProcessHeap() >= LayoutUnit, "process heap at %p\n", GetProcessHeap());

    Status = NtSetInformationProcess(NtCurrentProcess(), ProcessThreadStackAllocation, &Stack, sizeof(Stack));
    ok_ntstatus(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok((ULONG_PTR)Stack.StackBase < LayoutUnit, "reserved stack at %p\n", Stack.StackBase);
        VirtualFree(Stack.StackBase, 0, MEM_RELEASE);
    }
}

static VOID CheckChildren(VOID)
{
    WCHAR Path[MAX_PATH];
    CHAR Name[16];
    ULONG i;

    GetModuleFileNameW(NULL, Path, _countof(Path));
    for (i = 0; i < CHILD_COUNT; i++)
    {
        STARTUPINFOW Startup = { sizeof(Startup) };
        PROCESS_INFORMATION Child;

        sprintf(Name, "child %lu", i);
        if (!CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Child))
        {
            ok(FALSE, "%s: CreateProcessW: %lu\n", Name, GetLastError());
            continue;
        }
        CheckProcess(Child.hProcess, Child.hThread, Name);
        TerminateProcess(Child.hProcess, 0);
        WaitForSingleObject(Child.hProcess, INFINITE);
        CloseHandle(Child.hThread);
        CloseHandle(Child.hProcess);
    }
}
#endif

START_TEST(UserAddressLayout)
{
#ifdef _WIN64
    CheckProcess(GetCurrentProcess(), GetCurrentThread(), "self");
    CheckOwnMemory();
    CheckThread();
    CheckChildren();
#else
    skip("A 32-bit process has no high-entropy layout\n");
#endif
}
