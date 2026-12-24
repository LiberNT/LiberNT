/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Waits that end also when what they wait for never comes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define WAIT_LIMIT 300000    /* only a test that fails waits this long */

#ifdef _WINUSER_
/* like MsgWaitForMultipleObjects; all calls of one loop end together, at End */
static inline DWORD WaitWithMessages(DWORD Count, const HANDLE *Handles, DWORD Wake, ULONGLONG End)
{
    ULONGLONG Now = GetTickCount64();

    return Now < End ? MsgWaitForMultipleObjects(Count, Handles, FALSE, (DWORD)(End - Now), Wake) : WAIT_TIMEOUT;
}
#endif

/* waits for a thread of the test. One that does not end goes on using the memory of the test, so the test ends here. */
static inline void AwaitThread(HANDLE Thread)
{
    DWORD Result = WaitForSingleObject(Thread, WAIT_LIMIT);

    ok(Result == WAIT_OBJECT_0, "A thread of the test does not end: %lu, error %lu\n", Result, GetLastError());
    if (Result == WAIT_OBJECT_0)
        return;
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), WAIT_TIMEOUT);
}

static inline void CALLBACK EndHungProgram(PVOID Process, BOOLEAN TimedOut)
{
    if (TimedOut)
        TerminateProcess((HANDLE)Process, WAIT_TIMEOUT);
}

/* ends the program after the limit, and with it the reading of what it prints */
static inline HANDLE LimitProgram(HANDLE Process)
{
    HANDLE Watch = NULL;
    BOOL Watched = RegisterWaitForSingleObject(&Watch, Process, EndHungProgram, Process, WAIT_LIMIT, WT_EXECUTEONLYONCE);

    ok(Watched, "The program is not watched, error %lu\n", GetLastError());
    if (Watched)
        return Watch;
    TerminateProcess(Process, WAIT_TIMEOUT);
    return NULL;
}

static inline DWORD AwaitProgram(HANDLE Process, HANDLE Watch)
{
    DWORD Code = MAXDWORD;

    ok(WaitForSingleObject(Process, WAIT_LIMIT) == WAIT_OBJECT_0, "The program does not end\n");
    if (Watch)
        UnregisterWaitEx(Watch, INVALID_HANDLE_VALUE);
    ok(GetExitCodeProcess(Process, &Code), "There is no exit code, error %lu\n", GetLastError());
    ok(Code != WAIT_TIMEOUT, "The program was ended after %d ms\n", WAIT_LIMIT);
    return Code;
}
