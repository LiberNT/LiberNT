/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the error mode, pointer probes and unhandled exceptions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead

DWORD WINAPI GetThreadErrorMode(void);
BOOL WINAPI SetThreadErrorMode(DWORD dwNewMode, LPDWORD lpOldMode);

static LONG FilterResult;
static ULONG FilterCalls;

static void
TestErrorMode(void)
{
    static const struct { UINT Set, Get; } Process[] =
    {
        { 0, 0 }, { 1, 1 }, { 2, 2 }, { 0x8000, 0x8000 }, { 0x10, 0x10 }, { 0x80000000, 0x80000000 }, { 4, 4 },
        { 8, 0xc }, { 0x8000, 0x8004 }, { 0xffff, 0xffff }, { 0, 4 }, { 0xffffffff, 0xffffffff }, { 3, 7 },
    };
    static const struct { DWORD Set, Get; BOOL Result; } Thread[] =
    {
        { 0, 0, TRUE }, { 1, 1, TRUE }, { 2, 2, TRUE }, { 4, 2, FALSE }, { 8, 2, FALSE }, { 0x8000, 0x8000, TRUE },
        { 0xffff, 0x8000, FALSE }, { 0x80000000, 0x8000, FALSE }, { 0x8003, 0x8003, TRUE }, { 0x10, 0x8003, FALSE },
        { 3, 3, TRUE }, { 0, 0, TRUE },
    };
    UINT Old = GetErrorMode(), Last = Old, Result;
    DWORD Previous, Before;
    ULONG i;

    ok(!(Old & 4), "alignment faults are fixed from the start: %x\n", Old);
    SetLastError(KEPT);
    for (i = 0; i < ARRAYSIZE(Process); i++)
    {
        Result = SetErrorMode(Process[i].Set);
        ok(Result == Last, "%lu: previous mode %x, expected %x\n", i, Result, Last);
        Last = GetErrorMode();
        ok(Last == Process[i].Get, "%lu: mode %x, expected %x\n", i, Last, Process[i].Get);
    }
    ok(GetLastError() == KEPT, "error %lu\n", GetLastError());
    SetErrorMode(Old);

    for (i = 0; i < ARRAYSIZE(Thread); i++)
    {
        Before = GetThreadErrorMode();
        Previous = 0x4d;
        SetLastError(KEPT);
        Result = SetThreadErrorMode(Thread[i].Set, &Previous);
        ok(Result == (UINT)Thread[i].Result, "%lu: result %u\n", i, Result);
        ok(GetLastError() == (DWORD)(Thread[i].Result ? KEPT : ERROR_INVALID_PARAMETER), "%lu: error %lu\n", i, GetLastError());
        ok(Previous == (Thread[i].Result ? Before : 0x4d), "%lu: previous mode %lx\n", i, Previous);
        ok(GetThreadErrorMode() == Thread[i].Get, "%lu: mode %lx\n", i, GetThreadErrorMode());
    }
}

#define PROBE(Address, Size, Read, Write) do { \
    ok(IsBadReadPtr((PVOID)(Address), Size) == (Read), "read\n"); \
    ok(IsBadHugeReadPtr((PVOID)(Address), Size) == (Read), "huge read\n"); \
    ok(IsBadWritePtr((PVOID)(Address), Size) == (Write), "write\n"); \
    ok(IsBadHugeWritePtr((PVOID)(Address), Size) == (Write), "huge write\n"); \
} while (0)

static void
TestProbes(void)
{
    SYSTEM_INFO System;
    SIZE_T Page;
    PCHAR Memory;
    PWCHAR Wide;
    DWORD Old;

    GetSystemInfo(&System);
    Page = System.dwPageSize;
    Memory = VirtualAlloc(NULL, 3 * Page, MEM_RESERVE, PAGE_READWRITE);
    ok(Memory != NULL, "no memory\n");
    if (!Memory)
        return;
    VirtualAlloc(Memory, 2 * Page, MEM_COMMIT, PAGE_READWRITE);
    memset(Memory, 'x', 2 * Page);
    VirtualProtect(Memory + Page, Page, PAGE_READONLY, &Old);

    SetLastError(KEPT);
    PROBE(NULL, 0, FALSE, FALSE);
    PROBE(NULL, 1, TRUE, TRUE);
    PROBE(Memory, 0, FALSE, FALSE);
    PROBE(Memory, 1, FALSE, FALSE);
    PROBE(Memory, Page, FALSE, FALSE);
    PROBE(Memory + 1, Page - 1, FALSE, FALSE);
    PROBE(Memory + 1, Page, FALSE, TRUE);
    PROBE(Memory, 2 * Page, FALSE, TRUE);
    PROBE(Memory, 2 * Page + 1, TRUE, TRUE);
    PROBE(Memory + Page, 1, FALSE, TRUE);
    PROBE(Memory + 2 * Page, 0, FALSE, FALSE);
    PROBE(Memory + 2 * Page, 1, TRUE, TRUE);
    PROBE(Memory, ~(SIZE_T)0, TRUE, TRUE);

    ok(IsBadCodePtr(NULL), "NULL is code\n");
    ok(!IsBadCodePtr((FARPROC)Memory), "readable memory is not code\n");
    ok(!IsBadCodePtr((FARPROC)(ULONG_PTR)TestProbes), "a function is not code\n");
    ok(IsBadCodePtr((FARPROC)(Memory + 2 * Page)), "a reserved page is code\n");

    ok(IsBadStringPtrA(NULL, 1), "NULL is a string\n");
    ok(!IsBadStringPtrA(NULL, 0), "no characters at NULL\n");
    ok(!IsBadStringPtrA(Memory, 2 * Page), "a string that fills the memory\n");
    ok(IsBadStringPtrA(Memory, 2 * Page + 1), "a string past the end\n");
    ok(!IsBadStringPtrA(Memory + 2 * Page, 0), "no characters at the end\n");
    ok(IsBadStringPtrW(NULL, 1), "NULL is a string\n");
    ok(!IsBadStringPtrW(NULL, 0), "no characters at NULL\n");
    ok(!IsBadStringPtrW((PWCHAR)Memory, Page), "a string that fills the memory\n");
    ok(IsBadStringPtrW((PWCHAR)Memory, Page + 1), "a string past the end\n");
    VirtualProtect(Memory + Page, Page, PAGE_READWRITE, &Old);
    Memory[2 * Page - 1] = 0;
    ok(!IsBadStringPtrA(Memory, ~(SIZE_T)0), "a terminated string\n");
    Wide = (PWCHAR)(Memory + 2 * Page) - 1;
    *Wide = 0;
    ok(!IsBadStringPtrW((PWCHAR)Memory, ~(SIZE_T)0), "a terminated string\n");
    ok(GetLastError() == KEPT, "error %lu\n", GetLastError());
    ok(Memory[0] == 'x' && Memory[Page] == 'x', "the probes changed the memory\n");
    VirtualFree(Memory, 0, MEM_RELEASE);
}

static LONG WINAPI
Filter(PEXCEPTION_POINTERS Pointers)
{
    ok(Pointers->ExceptionRecord->ExceptionCode == 0xe0001234, "code %lx\n", Pointers->ExceptionRecord->ExceptionCode);
    FilterCalls++;
    return FilterResult;
}

static void
TestUnhandled(void)
{
    static const LONG Results[] = { EXCEPTION_EXECUTE_HANDLER, EXCEPTION_CONTINUE_EXECUTION, 5, EXCEPTION_CONTINUE_SEARCH };
    LPTOP_LEVEL_EXCEPTION_FILTER Old;
    EXCEPTION_RECORD Record = { 0xe0001234 };
    CONTEXT Context = { 0 };
    EXCEPTION_POINTERS Pointers = { &Record, &Context };
    UINT Mode = SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
    LONG Result;
    ULONG i;

    if (IsDebuggerPresent())
    {
        skip("a debugger is attached\n");
        return;
    }
    Old = SetUnhandledExceptionFilter(Filter);
    for (i = 0; i < ARRAYSIZE(Results); i++)
    {
        FilterResult = Results[i];
        FilterCalls = 0;
        Result = UnhandledExceptionFilter(&Pointers);
        ok(FilterCalls == 1, "%lu: %lu calls\n", i, FilterCalls);
        ok(Result == (Results[i] == EXCEPTION_CONTINUE_EXECUTION ? Results[i] : EXCEPTION_EXECUTE_HANDLER), "%lu: %ld\n", i, Result);
    }
    ok(SetUnhandledExceptionFilter(NULL) == Filter, "wrong filter\n");
    ok(!SetUnhandledExceptionFilter(NULL), "a filter without one\n");
    FilterCalls = 0;
    Result = UnhandledExceptionFilter(&Pointers);
    ok(!FilterCalls && Result == EXCEPTION_EXECUTE_HANDLER, "%lu calls, %ld\n", FilterCalls, Result);

    /* An exception inside the handling of another one is not for the filter */
    SetUnhandledExceptionFilter(Filter);
    FilterCalls = 0;
    Record.ExceptionFlags = EXCEPTION_NESTED_CALL;
    Result = UnhandledExceptionFilter(&Pointers);
    ok(!FilterCalls && Result == EXCEPTION_CONTINUE_SEARCH, "nested: %lu calls, %ld\n", FilterCalls, Result);
    Record.ExceptionFlags = 0;
    SetUnhandledExceptionFilter(NULL);

    SetErrorMode(Mode & ~SEM_NOGPFAULTERRORBOX);
    SetThreadErrorMode(SEM_NOGPFAULTERRORBOX, NULL);
    Result = UnhandledExceptionFilter(&Pointers);
    ok(Result == EXCEPTION_EXECUTE_HANDLER, "%ld\n", Result);
    SetThreadErrorMode(0, NULL);
    SetErrorMode(Mode);
    SetUnhandledExceptionFilter(Old);
}

START_TEST(ErrorModes)
{
    TestErrorMode();
    TestProbes();
    TestUnhandled();
}
