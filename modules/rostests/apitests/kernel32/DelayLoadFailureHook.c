/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for DelayLoadFailureHook
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef FARPROC (WINAPI *PFN_DELAY_LOAD_FAILURE_HOOK)(LPCSTR, LPCSTR);

static EXCEPTION_RECORD Record;

static LONG
SaveRecord(PEXCEPTION_POINTERS Pointers)
{
    Record = *Pointers->ExceptionRecord;
    return EXCEPTION_EXECUTE_HANDLER;
}

static void
TestHook(PCWSTR Name, PFN_DELAY_LOAD_FAILURE_HOOK Hook, LPCSTR Module, LPCSTR Procedure, DWORD LastError)
{
    volatile BOOL Raised = FALSE;

    ZeroMemory(&Record, sizeof(Record));
    SetLastError(LastError);
    _SEH2_TRY
    {
        Hook(Module, Procedure);
    }
    _SEH2_EXCEPT(SaveRecord(_SEH2_GetExceptionInformation()))
    {
        Raised = TRUE;
    }
    _SEH2_END;
    ok(Raised, "%S: the hook returned for %p, %p\n", Name, Module, Procedure);
    if (!Raised)
        return;
    ok(Record.ExceptionCode == ERROR_DELAY_LOAD_FAILED, "%S: exception %#lx\n", Name, Record.ExceptionCode);
    ok(Record.ExceptionFlags & EXCEPTION_NONCONTINUABLE, "%S: exception flags %#lx\n", Name, Record.ExceptionFlags);
    ok(Record.NumberParameters == 2, "%S: %lu exception parameters\n", Name, Record.NumberParameters);
    ok(Record.ExceptionInformation[0] == (ULONG_PTR)Module, "%S: module %p instead of %p\n", Name,
       (PVOID)Record.ExceptionInformation[0], Module);
    ok(Record.ExceptionInformation[1] == (ULONG_PTR)Procedure, "%S: procedure %p instead of %p\n", Name,
       (PVOID)Record.ExceptionInformation[1], Procedure);
}

START_TEST(DelayLoadFailureHook)
{
    PCWSTR Modules[] = { L"kernel32.dll", L"kernelbase.dll" };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Modules); i++)
    {
        PFN_DELAY_LOAD_FAILURE_HOOK Hook =
            (PFN_DELAY_LOAD_FAILURE_HOOK)GetProcAddress(GetModuleHandleW(Modules[i]), "DelayLoadFailureHook");

        ok(Hook != NULL, "%S does not export DelayLoadFailureHook\n", Modules[i]);
        if (!Hook)
            continue;
        TestHook(Modules[i], Hook, "missing.dll", "MissingProcedure", ERROR_MOD_NOT_FOUND);
        TestHook(Modules[i], Hook, "missing.dll", "MissingProcedure", ERROR_PROC_NOT_FOUND);
        TestHook(Modules[i], Hook, "missing.dll", (LPCSTR)(ULONG_PTR)17, ERROR_PROC_NOT_FOUND);
        TestHook(Modules[i], Hook, "missing.dll", NULL, ERROR_SUCCESS);
        TestHook(Modules[i], Hook, NULL, "MissingProcedure", ERROR_SUCCESS);
    }
}
