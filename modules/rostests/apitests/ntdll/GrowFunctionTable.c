/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for growing a dynamic function table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#if defined(_M_ARM64) || defined(_M_AMD64)

#define ENTRIES 8
#define FUNCTION_SIZE 0x40

static DWORD (WINAPI *pRtlAddGrowableFunctionTable)(PVOID *, PRUNTIME_FUNCTION, DWORD, DWORD, ULONG_PTR, ULONG_PTR);
static VOID (WINAPI *pRtlDeleteGrowableFunctionTable)(PVOID);
static VOID (WINAPI *pRtlGrowFunctionTable)(PVOID, DWORD);
static PRUNTIME_FUNCTION Table;
static PVOID GrowableTable;
static HANDLE GrownEvent;
static LONG Faults;
static DWORD GrowWait;

static VOID InitializeEntry(PRUNTIME_FUNCTION Entry, ULONG Index)
{
    Entry->BeginAddress = Index * FUNCTION_SIZE;
#ifdef _M_ARM64
    /* Packed unwind data: Flag 1, FunctionLength in instructions */
    Entry->UnwindData = 1 | ((FUNCTION_SIZE / 4) << 2);
#else
    Entry->EndAddress = Entry->BeginAddress + FUNCTION_SIZE;
    Entry->UnwindData = 0x1000;
#endif
}

static PRUNTIME_FUNCTION Lookup(PUCHAR Code, ULONG Index)
{
    DWORD64 Base = 0;

    return RtlLookupFunctionEntry((DWORD64)(ULONG_PTR)Code + Index * FUNCTION_SIZE + 4, &Base, NULL);
}

static NTSTATUS GrowStatus(DWORD Count)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        pRtlGrowFunctionTable(GrowableTable, Count);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static DWORD WINAPI GrowThread(PVOID Context)
{
    pRtlGrowFunctionTable(GrowableTable, PtrToUlong(Context));
    SetEvent(GrownEvent);
    return 0;
}

static LONG WINAPI TableFault(PEXCEPTION_POINTERS Pointers)
{
    ULONG_PTR Address = Pointers->ExceptionRecord->ExceptionInformation[1];
    HANDLE Thread;
    DWORD OldProtect;

    if (Pointers->ExceptionRecord->ExceptionCode != STATUS_ACCESS_VIOLATION ||
        Address < (ULONG_PTR)Table || Address >= (ULONG_PTR)(Table + ENTRIES))
        return EXCEPTION_CONTINUE_SEARCH;

    VirtualProtect(Table, PAGE_SIZE, PAGE_READWRITE, &OldProtect);
    Faults++;
    Thread = CreateThread(NULL, 0, GrowThread, UlongToPtr(3), 0, NULL);
    /* The timeout only bounds a failing run: a working one is released by the event. */
    GrowWait = WaitForSingleObject(GrownEvent, 5000);
    CloseHandle(Thread);
    return EXCEPTION_CONTINUE_EXECUTION;
}

START_TEST(GrowFunctionTable)
{
    PUCHAR Code;
    PVOID Handler;
    DWORD OldProtect, Status;
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    ULONG i;

    pRtlAddGrowableFunctionTable = (PVOID)GetProcAddress(Ntdll, "RtlAddGrowableFunctionTable");
    pRtlDeleteGrowableFunctionTable = (PVOID)GetProcAddress(Ntdll, "RtlDeleteGrowableFunctionTable");
    pRtlGrowFunctionTable = (PVOID)GetProcAddress(Ntdll, "RtlGrowFunctionTable");
    ok(pRtlAddGrowableFunctionTable && pRtlDeleteGrowableFunctionTable && pRtlGrowFunctionTable, "Missing exports\n");

    Table = VirtualAlloc(NULL, PAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    Code = VirtualAlloc(NULL, PAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    GrownEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Table && Code && GrownEvent, "Setup failed\n");
    for (i = 0; i < ENTRIES; i++)
        InitializeEntry(&Table[i], i);

    Status = pRtlAddGrowableFunctionTable(&GrowableTable, Table, 1, 6, (ULONG_PTR)Code, (ULONG_PTR)Code + PAGE_SIZE);
    ok(Status == STATUS_SUCCESS, "Status 0x%lx\n", Status);
    ok(Lookup(Code, 0) == &Table[0], "Entry 0 not found\n");
    ok(Lookup(Code, 1) == NULL, "Entry 1 found\n");

    /* Growing does not wait for a lookup that is in progress */
    Handler = AddVectoredExceptionHandler(1, TableFault);
    ok(VirtualProtect(Table, PAGE_SIZE, PAGE_NOACCESS, &OldProtect), "VirtualProtect failed\n");
    ok(Lookup(Code, 0) == &Table[0], "Entry 0 not found\n");
    RemoveVectoredExceptionHandler(Handler);
    ok(Faults == 1, "%ld faults\n", Faults);
    ok(GrowWait == WAIT_OBJECT_0, "RtlGrowFunctionTable waited for the lookup: %lu\n", GrowWait);
    if (GrowWait != WAIT_OBJECT_0)
        WaitForSingleObject(GrownEvent, INFINITE);
    ok(Lookup(Code, 2) == &Table[2], "Entry 2 not found\n");
    ok(Lookup(Code, 3) == NULL, "Entry 3 found\n");

    /* Same count */
    pRtlGrowFunctionTable(GrowableTable, 3);
    ok(Lookup(Code, 2) == &Table[2], "Entry 2 not found\n");
    ok(Lookup(Code, 3) == NULL, "Entry 3 found\n");

    /* Up to the maximum */
    pRtlGrowFunctionTable(GrowableTable, 6);
    ok(Lookup(Code, 5) == &Table[5], "Entry 5 not found\n");
    ok(Lookup(Code, 6) == NULL, "Entry 6 found\n");

    /* A smaller count raises an exception, the maximum is not checked */
    ok_ntstatus(GrowStatus(2), STATUS_INVALID_PARAMETER);
    ok(Lookup(Code, 5) == &Table[5], "Entry 5 not found\n");
    ok(Lookup(Code, 6) == NULL, "Entry 6 found\n");
    ok_ntstatus(GrowStatus(7), STATUS_SUCCESS);
    ok(Lookup(Code, 6) == &Table[6], "Entry 6 not found\n");
    ok(Lookup(Code, 7) == NULL, "Entry 7 found\n");

    pRtlDeleteGrowableFunctionTable(GrowableTable);
    ok(Lookup(Code, 0) == NULL, "Entry 0 found\n");

    CloseHandle(GrownEvent);
    VirtualFree(Code, 0, MEM_RELEASE);
    VirtualFree(Table, 0, MEM_RELEASE);
}

#else

START_TEST(GrowFunctionTable)
{
    skip("No function tables on this architecture\n");
}

#endif
