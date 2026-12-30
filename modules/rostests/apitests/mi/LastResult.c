/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which result of an operation is reported as the last one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mitest.h"

static const struct
{
    const WCHAR *Query;
    BOOL Found;
} Queries[] =
{
    { L"SELECT * FROM Win32_OperatingSystem", TRUE },
    { L"SELECT * FROM Win32_Process", TRUE },
    { L"SELECT * FROM Win32_Process WHERE ProcessId = 4294967292", FALSE }
};

static
VOID
CheckResult(const WCHAR *Query, const char *How, BOOL Found, const MI_TEST_RESULT *Result)
{
    ok(Result->Finals == 1, "%ls, %s: %u final results\n", Query, How, Result->Finals);
    ok(Result->Result == MI_RESULT_OK, "%ls, %s: result %d\n", Query, How, Result->Result);
    ok((Result->Count != 0) == Found, "%ls, %s: %u instances\n", Query, How, Result->Count);
    ok(Result->LastHadInstance == Found, "%ls, %s: last result has an instance: %d\n", Query, How,
       Result->LastHadInstance);
    ok(Result->WithMore == (Found ? Result->Count - 1 : 0), "%ls, %s: %u results announce more, %u instances\n", Query,
       How, Result->WithMore, Result->Count);
}

START_TEST(LastResult)
{
    MI_OperationCallbacks Callbacks;
    MI_Application Application;
    MI_Operation Operation;
    MI_TEST_RESULT Result;
    MI_Session Session;
    ULONG i;

    if (!MiTestOpen(&Application, &Session))
        return;
    for (i = 0; i < _countof(Queries); i++)
    {
        Session.ft->QueryInstances(&Session, 0, NULL, L"root/cimv2", L"WQL", Queries[i].Query, NULL, &Operation);
        MiTestPull(&Operation, &Result);
        CheckResult(Queries[i].Query, "pulled", Queries[i].Found, &Result);
        MiTestFree(&Result);

        MiTestCallbacks(&Result, &Callbacks);
        Session.ft->QueryInstances(&Session, 0, NULL, L"root/cimv2", L"WQL", Queries[i].Query, &Callbacks, &Operation);
        MiTestWait(&Operation, &Result);
        CheckResult(Queries[i].Query, "called back", Queries[i].Found, &Result);
        MiTestFree(&Result);
    }
    MiTestClose(&Application, &Session);
}
