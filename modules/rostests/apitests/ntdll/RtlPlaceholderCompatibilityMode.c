/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the process and thread placeholder compatibility mode functions
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include "precomp.h"

typedef CHAR (NTAPI *PFN_QUERY_PHCM)(VOID);
typedef CHAR (NTAPI *PFN_SET_PHCM)(CHAR Mode);

static PFN_QUERY_PHCM pRtlQueryProcessPlaceholderCompatibilityMode;
static PFN_QUERY_PHCM pRtlQueryThreadPlaceholderCompatibilityMode;
static PFN_SET_PHCM pRtlSetProcessPlaceholderCompatibilityMode;
static PFN_SET_PHCM pRtlSetThreadPlaceholderCompatibilityMode;

typedef struct _PHCM_CASE
{
    CHAR Mode;
    BOOLEAN Valid;
} PHCM_CASE;

static const PHCM_CASE ThreadCases[] =
{
    { PHCM_APPLICATION_DEFAULT, TRUE },
    { PHCM_DISGUISE_PLACEHOLDERS, TRUE },
    { PHCM_EXPOSE_PLACEHOLDERS, TRUE },
    { PHCM_DISGUISE_FULL_PLACEHOLDERS, TRUE },
    { PHCM_MAX + 1, FALSE },
    { PHCM_ERROR_INVALID_PARAMETER, FALSE },
    { PHCM_ERROR_NO_TEB, FALSE },
    { 0x7f, FALSE },
};

static const PHCM_CASE ProcessCases[] =
{
    { PHCM_APPLICATION_DEFAULT, TRUE },
    { PHCM_DISGUISE_PLACEHOLDERS, TRUE },
    { PHCM_EXPOSE_PLACEHOLDERS, TRUE },
    { PHCM_DISGUISE_FULL_PLACEHOLDERS, TRUE },
    { PHCM_MAX + 1, FALSE },
    { PHCM_ERROR_INVALID_PARAMETER, FALSE },
    { PHCM_ERROR_NO_TEB, FALSE },
    { 0x7f, FALSE },
};

typedef struct _PHCM_THREAD_RESULT
{
    CHAR Query;
    CHAR Teb;
    CHAR Previous;
    CHAR After;
} PHCM_THREAD_RESULT;

static
DWORD
WINAPI
PlaceholderThread(
    _In_ PVOID Parameter)
{
    PHCM_THREAD_RESULT *Result = Parameter;

    Result->Query = pRtlQueryThreadPlaceholderCompatibilityMode();
    Result->Teb = NtCurrentTeb()->PlaceholderCompatibilityMode;
    Result->Previous = pRtlSetThreadPlaceholderCompatibilityMode(PHCM_EXPOSE_PLACEHOLDERS);
    Result->After = pRtlQueryThreadPlaceholderCompatibilityMode();
    return 0;
}

static
VOID
RunInThread(
    _Out_ PHCM_THREAD_RESULT *Result)
{
    HANDLE Thread;

    Result->Query = Result->Teb = Result->Previous = Result->After = 0x55;
    Thread = CreateThread(NULL, 0, PlaceholderThread, Result, 0, NULL);
    ok(Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (!Thread)
        return;
    ok(WaitForSingleObject(Thread, 10000) == WAIT_OBJECT_0, "Thread did not finish\n");
    CloseHandle(Thread);
}

static
VOID
TestThreadMode(VOID)
{
    CHAR Original, Current, Previous, Process;
    PHCM_THREAD_RESULT Result;
    ULONG i;

    Original = pRtlQueryThreadPlaceholderCompatibilityMode();
    trace("Thread mode at start: %d\n", Original);
    ok(Original == PHCM_APPLICATION_DEFAULT, "Thread mode at start is %d\n", Original);
    ok(Original == NtCurrentTeb()->PlaceholderCompatibilityMode,
       "Query returned %d, TEB holds %d\n", Original, NtCurrentTeb()->PlaceholderCompatibilityMode);

    Process = pRtlQueryProcessPlaceholderCompatibilityMode();
    Current = Original;
    for (i = 0; i < ARRAYSIZE(ThreadCases); i++)
    {
        Previous = pRtlSetThreadPlaceholderCompatibilityMode(ThreadCases[i].Mode);
        trace("Set thread mode %d returned %d, query %d\n",
              ThreadCases[i].Mode, Previous, pRtlQueryThreadPlaceholderCompatibilityMode());
        if (ThreadCases[i].Valid)
        {
            ok(Previous == Current, "Set thread mode %d returned %d, expected %d\n",
               ThreadCases[i].Mode, Previous, Current);
            Current = ThreadCases[i].Mode;
        }
        else
        {
            ok(Previous == PHCM_ERROR_INVALID_PARAMETER, "Set thread mode %d returned %d\n",
               ThreadCases[i].Mode, Previous);
        }
        ok(pRtlQueryThreadPlaceholderCompatibilityMode() == Current,
           "After setting %d, thread mode is %d, expected %d\n",
           ThreadCases[i].Mode, pRtlQueryThreadPlaceholderCompatibilityMode(), Current);
        ok(NtCurrentTeb()->PlaceholderCompatibilityMode == Current,
           "After setting %d, TEB holds %d, expected %d\n",
           ThreadCases[i].Mode, NtCurrentTeb()->PlaceholderCompatibilityMode, Current);
        ok(pRtlQueryProcessPlaceholderCompatibilityMode() == Process,
           "Setting thread mode %d changed the process mode from %d to %d\n",
           ThreadCases[i].Mode, Process, pRtlQueryProcessPlaceholderCompatibilityMode());
    }

    pRtlSetThreadPlaceholderCompatibilityMode(PHCM_DISGUISE_PLACEHOLDERS);
    RunInThread(&Result);
    trace("New thread: query %d, TEB %d, set returned %d, then %d\n",
          Result.Query, Result.Teb, Result.Previous, Result.After);
    ok(Result.Query == PHCM_APPLICATION_DEFAULT, "New thread mode is %d\n", Result.Query);
    ok(Result.Teb == Result.Query, "New thread TEB holds %d, query returned %d\n", Result.Teb, Result.Query);
    ok(Result.Previous == Result.Query, "New thread set returned %d, expected %d\n", Result.Previous, Result.Query);
    ok(Result.After == PHCM_EXPOSE_PLACEHOLDERS, "New thread mode after set is %d\n", Result.After);
    ok(pRtlQueryThreadPlaceholderCompatibilityMode() == PHCM_DISGUISE_PLACEHOLDERS,
       "Another thread changed this thread's mode to %d\n", pRtlQueryThreadPlaceholderCompatibilityMode());

    Previous = pRtlSetThreadPlaceholderCompatibilityMode(Original);
    ok(Previous == PHCM_DISGUISE_PLACEHOLDERS, "Restoring the thread mode returned %d\n", Previous);
}

static
VOID
TestProcessMode(VOID)
{
    CHAR Original, Current, Previous, Thread;
    PHCM_THREAD_RESULT Result;
    ULONG i;

    Original = pRtlQueryProcessPlaceholderCompatibilityMode();
    trace("Process mode at start: %d\n", Original);
    ok(Original == PHCM_APPLICATION_DEFAULT, "Process mode at start is %d\n", Original);
    ok(Original == NtCurrentPeb()->PlaceholderCompatibilityMode,
       "Query returned %d, PEB holds %d\n", Original, NtCurrentPeb()->PlaceholderCompatibilityMode);

    Thread = pRtlQueryThreadPlaceholderCompatibilityMode();
    Current = Original;
    for (i = 0; i < ARRAYSIZE(ProcessCases); i++)
    {
        Previous = pRtlSetProcessPlaceholderCompatibilityMode(ProcessCases[i].Mode);
        trace("Set process mode %d returned %d, query %d\n",
              ProcessCases[i].Mode, Previous, pRtlQueryProcessPlaceholderCompatibilityMode());
        if (ProcessCases[i].Valid)
        {
            ok(Previous == Current, "Set process mode %d returned %d, expected %d\n",
               ProcessCases[i].Mode, Previous, Current);
            Current = ProcessCases[i].Mode;
        }
        else
        {
            ok(Previous == PHCM_ERROR_INVALID_PARAMETER, "Set process mode %d returned %d\n",
               ProcessCases[i].Mode, Previous);
        }
        ok(pRtlQueryProcessPlaceholderCompatibilityMode() == Current,
           "After setting %d, process mode is %d, expected %d\n",
           ProcessCases[i].Mode, pRtlQueryProcessPlaceholderCompatibilityMode(), Current);
        ok(NtCurrentPeb()->PlaceholderCompatibilityMode == Current,
           "After setting %d, PEB holds %d, expected %d\n",
           ProcessCases[i].Mode, NtCurrentPeb()->PlaceholderCompatibilityMode, Current);
        ok(pRtlQueryThreadPlaceholderCompatibilityMode() == Thread,
           "Setting process mode %d changed the thread mode from %d to %d\n",
           ProcessCases[i].Mode, Thread, pRtlQueryThreadPlaceholderCompatibilityMode());
    }

    pRtlSetProcessPlaceholderCompatibilityMode(PHCM_DISGUISE_PLACEHOLDERS);
    RunInThread(&Result);
    trace("New thread under a disguising process: query %d, TEB %d\n", Result.Query, Result.Teb);
    ok(Result.Query == PHCM_APPLICATION_DEFAULT, "New thread mode is %d\n", Result.Query);
    ok(pRtlQueryProcessPlaceholderCompatibilityMode() == PHCM_DISGUISE_PLACEHOLDERS,
       "Setting a thread mode changed the process mode to %d\n", pRtlQueryProcessPlaceholderCompatibilityMode());

    Previous = pRtlSetProcessPlaceholderCompatibilityMode(Original);
    ok(Previous == PHCM_DISGUISE_PLACEHOLDERS, "Restoring the process mode returned %d\n", Previous);
    ok(pRtlQueryProcessPlaceholderCompatibilityMode() == Original,
       "Process mode after restoring is %d, expected %d\n", pRtlQueryProcessPlaceholderCompatibilityMode(), Original);
}

START_TEST(RtlPlaceholderCompatibilityMode)
{
    HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");

    pRtlQueryProcessPlaceholderCompatibilityMode =
        (PFN_QUERY_PHCM)GetProcAddress(Ntdll, "RtlQueryProcessPlaceholderCompatibilityMode");
    pRtlQueryThreadPlaceholderCompatibilityMode =
        (PFN_QUERY_PHCM)GetProcAddress(Ntdll, "RtlQueryThreadPlaceholderCompatibilityMode");
    pRtlSetProcessPlaceholderCompatibilityMode =
        (PFN_SET_PHCM)GetProcAddress(Ntdll, "RtlSetProcessPlaceholderCompatibilityMode");
    pRtlSetThreadPlaceholderCompatibilityMode =
        (PFN_SET_PHCM)GetProcAddress(Ntdll, "RtlSetThreadPlaceholderCompatibilityMode");

    ok(pRtlQueryProcessPlaceholderCompatibilityMode != NULL, "RtlQueryProcessPlaceholderCompatibilityMode is not exported\n");
    ok(pRtlQueryThreadPlaceholderCompatibilityMode != NULL, "RtlQueryThreadPlaceholderCompatibilityMode is not exported\n");
    ok(pRtlSetProcessPlaceholderCompatibilityMode != NULL, "RtlSetProcessPlaceholderCompatibilityMode is not exported\n");
    ok(pRtlSetThreadPlaceholderCompatibilityMode != NULL, "RtlSetThreadPlaceholderCompatibilityMode is not exported\n");
    if (!pRtlQueryProcessPlaceholderCompatibilityMode || !pRtlQueryThreadPlaceholderCompatibilityMode ||
        !pRtlSetProcessPlaceholderCompatibilityMode || !pRtlSetThreadPlaceholderCompatibilityMode)
    {
        return;
    }

    TestThreadMode();
    TestProcessMode();
}
