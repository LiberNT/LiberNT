/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a debugger that declines a raised exception does not change what the handlers see
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define RAISED_CODE 0xE0001234
#define DEBUGGER_VALUE 0x11111111

static
LONG
CALLBACK
ChildHandler(
    _In_ PEXCEPTION_POINTERS Pointers)
{
    PCONTEXT Context = Pointers->ContextRecord;
    ULONG Result = 0x100;

    if (Pointers->ExceptionRecord->ExceptionCode != RAISED_CODE)
        return EXCEPTION_CONTINUE_SEARCH;

    if (Context->Eip != (ULONG)(ULONG_PTR)Pointers->ExceptionRecord->ExceptionAddress)
        Result |= 1;
    if (Context->Edi == DEBUGGER_VALUE)
        Result |= 2;
    if (Context->Eax == DEBUGGER_VALUE)
        Result |= 4;
    ExitProcess(Result);
}

START_TEST(DebuggerDeclinedContext)
{
    PROCESS_INFORMATION Process;
    STARTUPINFOA Startup = { sizeof(Startup) };
    CHAR Program[MAX_PATH], CommandLine[MAX_PATH + 40];
    DEBUG_EVENT Event;
    CONTEXT Context;
    HANDLE MainThread = NULL;
    DWORD ExitCode = 0, Continue;
    ULONG Raised = 0;
    CHAR **Arguments;
    int Count;
    BOOL Ret;

    Count = winetest_get_mainargs(&Arguments);
    if (Count >= 3)
    {
        AddVectoredExceptionHandler(TRUE, ChildHandler);
        RaiseException(RAISED_CODE, 0, 0, NULL);
        ExitProcess(0);
    }

    GetModuleFileNameA(NULL, Program, sizeof(Program));
    sprintf(CommandLine, "\"%s\" DebuggerDeclinedContext child", Program);
    Ret = CreateProcessA(NULL, CommandLine, NULL, NULL, FALSE, DEBUG_ONLY_THIS_PROCESS, NULL, NULL, &Startup, &Process);
    ok(Ret, "CreateProcessA failed with %lu\n", GetLastError());
    if (!Ret)
        return;

    do
    {
        Ret = WaitForDebugEvent(&Event, INFINITE);
        ok(Ret, "WaitForDebugEvent failed with %lu\n", GetLastError());
        if (!Ret)
            break;

        Continue = DBG_CONTINUE;
        if (Event.dwDebugEventCode == CREATE_PROCESS_DEBUG_EVENT)
        {
            MainThread = Event.u.CreateProcessInfo.hThread;
            CloseHandle(Event.u.CreateProcessInfo.hFile);
        }
        else if (Event.dwDebugEventCode == EXCEPTION_DEBUG_EVENT &&
                 Event.u.Exception.ExceptionRecord.ExceptionCode == RAISED_CODE)
        {
            Raised++;
            ok(Event.u.Exception.dwFirstChance == 1, "First chance is %lu\n", Event.u.Exception.dwFirstChance);
            Context.ContextFlags = CONTEXT_FULL;
            ok(GetThreadContext(MainThread, &Context), "GetThreadContext failed with %lu\n", GetLastError());
            Context.Eip += 2;
            Context.Edi = DEBUGGER_VALUE;
            Context.Eax = DEBUGGER_VALUE;
            ok(SetThreadContext(MainThread, &Context), "SetThreadContext failed with %lu\n", GetLastError());
            Continue = DBG_EXCEPTION_NOT_HANDLED;
        }
        else if (Event.dwDebugEventCode == EXIT_PROCESS_DEBUG_EVENT)
        {
            ExitCode = Event.u.ExitProcess.dwExitCode;
        }
        ContinueDebugEvent(Event.dwProcessId, Event.dwThreadId, Continue);
    } while (Event.dwDebugEventCode != EXIT_PROCESS_DEBUG_EVENT);

    ok(Raised == 1, "The debugger saw the exception %lu times\n", Raised);
    ok(ExitCode == 0x100, "The handler saw %lx\n", ExitCode);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}
