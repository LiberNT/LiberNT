/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for on-exit table management
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <corecrt_startup.h>
#include <errno.h>
#include <string.h>
#include <windows.h>

typedef int (__cdecl *INIT_FN)(_onexit_table_t *);
typedef int (__cdecl *REGISTER_FN)(_onexit_table_t *, _onexit_t);
typedef int (__cdecl *EXECUTE_FN)(_onexit_table_t *);

static INIT_FN InitializeOnexitTable;
static REGISTER_FN RegisterOnexitFunction;
static EXECUTE_FN ExecuteOnexitTable;
static int Calls;
static int Sequence[128];
static _onexit_table_t *LateTable;
static int LateRegistered;

static void Record(int Value)
{
    if (Calls < 128)
        Sequence[Calls] = Value;
    ++Calls;
}

static int __cdecl HandlerA(void) { Record(1); return 0; }
static int __cdecl HandlerB(void) { Record(2); return 0; }
static int __cdecl HandlerC(void) { Record(3); return 0; }
static int __cdecl HandlerSame(void) { Record(5); return 0; }
static int __cdecl HandlerZ(void) { Record(9); return 0; }

static int __cdecl HandlerLate(void)
{
    Record(7);
    if (!LateRegistered)
    {
        LateRegistered = 1;
        RegisterOnexitFunction(LateTable, HandlerZ);
    }
    return 0;
}

static void ResetCalls(void)
{
    Calls = 0;
    memset(Sequence, 0, sizeof(Sequence));
}

static int Order3(void)
{
    return Calls >= 3 ? Sequence[0] * 100 + Sequence[1] * 10 + Sequence[2] : 0;
}

static int CheckCall(int Result, int ExpectedResult, int ExpectedErrno, const char *Name)
{
    int Error = errno;
    ok(Result == ExpectedResult && Error == ExpectedErrno,
       "%s: expected result/error %d/%d, got %d/%d\n",
       Name, ExpectedResult, ExpectedErrno, Result, Error);
    return Result;
}

static void InitializeTable(_onexit_table_t *Table)
{
    memset(Table, 0, sizeof(*Table));
    errno = 7;
    CheckCall(InitializeOnexitTable(Table), 0, 7, "initialize");
}

static void TestBasic(void)
{
    _onexit_table_t Table;
    int Result;

    InitializeTable(&Table);
    errno = 7;
    CheckCall(InitializeOnexitTable(&Table), 0, 7, "initialize again");

    errno = 7;
    CheckCall(RegisterOnexitFunction(&Table, HandlerA), 0, 7, "register A");
    errno = 7;
    CheckCall(RegisterOnexitFunction(&Table, HandlerB), 0, 7, "register B");
    errno = 7;
    CheckCall(RegisterOnexitFunction(&Table, HandlerC), 0, 7, "register C");

    ResetCalls();
    errno = 7;
    Result = CheckCall(ExecuteOnexitTable(&Table), 0, 7, "execute");
    ok(Result == 0 && Calls == 3 && Order3() == 321,
       "execute: expected LIFO C/B/A count 3, got count %d order %03d\n", Calls, Order3());

    ResetCalls();
    errno = 7;
    Result = CheckCall(ExecuteOnexitTable(&Table), 0, 7, "execute empty");
    ok(Result == 0 && Calls == 0, "execute empty: expected no calls, got %d\n", Calls);
}

static void TestNullInputs(void)
{
    _onexit_table_t Table;
    int Result;

    errno = 7;
    CheckCall(InitializeOnexitTable(NULL), -1, 7, "initialize null table");
    errno = 7;
    CheckCall(RegisterOnexitFunction(NULL, HandlerA), -1, 7, "register null table");
    errno = 7;
    CheckCall(ExecuteOnexitTable(NULL), -1, 7, "execute null table");

    InitializeTable(&Table);
    errno = 7;
    CheckCall(RegisterOnexitFunction(&Table, NULL), 0, 7, "register null function");
    errno = 7;
    CheckCall(RegisterOnexitFunction(&Table, HandlerA), 0, 7, "register after null");

    ResetCalls();
    Result = ExecuteOnexitTable(&Table);
    ok(Result == 0 && Calls == 1 && Sequence[0] == 1,
       "null entry: expected only A to execute, got result %d count %d first %d\n",
       Result, Calls, Calls ? Sequence[0] : 0);
}

static void TestGrowth(void)
{
    _onexit_table_t Table;
    int Index;
    int Failures = 0;
    int Result;

    InitializeTable(&Table);
    for (Index = 0; Index < 40; ++Index)
        Failures += RegisterOnexitFunction(&Table, HandlerSame) != 0;
    ok(Failures == 0, "growth: expected 40 successful registrations, got %d failures\n", Failures);

    ResetCalls();
    Result = ExecuteOnexitTable(&Table);
    ok(Result == 0 && Calls == 40, "growth: expected 40 calls, got result %d count %d\n", Result, Calls);
    ok(Calls == 40 && Sequence[0] == 5 && Sequence[39] == 5,
       "growth: expected all entries to execute\n");
}

static void TestLateRegistration(void)
{
    _onexit_table_t Table;
    int Result;

    InitializeTable(&Table);
    LateTable = &Table;
    LateRegistered = 0;
    RegisterOnexitFunction(&Table, HandlerLate);
    RegisterOnexitFunction(&Table, HandlerA);

    ResetCalls();
    Result = ExecuteOnexitTable(&Table);
    ok(Result == 0, "late registration: expected successful execution, got %d\n", Result);
    ok(LateRegistered == 1, "late registration: handler did not register another handler\n");
    ok(Calls == 3 && Order3() == 179,
       "late registration: expected A/Late/Z order, got count %d order %03d\n", Calls, Order3());
}

START_TEST(runtime_onexit)
{
    HMODULE Ucrtbase = GetModuleHandleA("ucrtbase.dll");

    ok(Ucrtbase != NULL, "ucrtbase.dll is not loaded\n");
    if (Ucrtbase == NULL)
        return;

    InitializeOnexitTable = (INIT_FN)GetProcAddress(Ucrtbase, "_initialize_onexit_table");
    RegisterOnexitFunction = (REGISTER_FN)GetProcAddress(Ucrtbase, "_register_onexit_function");
    ExecuteOnexitTable = (EXECUTE_FN)GetProcAddress(Ucrtbase, "_execute_onexit_table");
    ok(InitializeOnexitTable != NULL, "_initialize_onexit_table is not exported\n");
    ok(RegisterOnexitFunction != NULL, "_register_onexit_function is not exported\n");
    ok(ExecuteOnexitTable != NULL, "_execute_onexit_table is not exported\n");
    if (!InitializeOnexitTable || !RegisterOnexitFunction || !ExecuteOnexitTable)
        return;

    TestBasic();
    TestNullInputs();
    TestGrowth();
    TestLateRegistration();
}
