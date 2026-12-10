/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for CRT terminate invocation in child processes
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <windows.h>

typedef void (__cdecl *terminate_handler)(void);
typedef terminate_handler (__cdecl *SET_TERMINATE)(terminate_handler);
typedef void (__cdecl *STD_TERMINATE)(void);

static int TraceFile = -1;

static void WriteTrace(const char *Text)
{
    if (TraceFile >= 0)
        _write(TraceFile, Text, (unsigned int)strlen(Text));
}

static void *ResolveExport(HMODULE Module, const char *Name)
{
    return (void *)GetProcAddress(Module, Name);
}

static void __cdecl RecordingTerminateHandler(void)
{
    WriteTrace("handler\n");
}

static void __cdecl FaultingTerminateHandler(void)
{
    volatile int *NullPointer = (volatile int *)0;

    WriteTrace("handler\n");
    *NullPointer = 1;
}

static void TerminateChild(const char *Mode, int TraceFd)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    SET_TERMINATE p_set_terminate = (SET_TERMINATE)ResolveExport(Ucrt, "set_terminate");
    STD_TERMINATE p_std_terminate = (STD_TERMINATE)ResolveExport(Ucrt, "__std_terminate");

    TraceFile = TraceFd;
    if (!p_set_terminate || !p_std_terminate)
    {
        WriteTrace("missing-export\n");
        _close(TraceFd);
        return;
    }

    if (strcmp(Mode, "handler") == 0)
        p_set_terminate(RecordingTerminateHandler);
    else if (strcmp(Mode, "faulthandler") == 0)
        p_set_terminate(FaultingTerminateHandler);

    WriteTrace("before\n");
    p_std_terminate();
    WriteTrace("after\n");
    _close(TraceFd);
}

START_TEST(runtime_terminate_invoke_child)
{
    const char *Mode = getenv("UCRTBASE_TERMINATE_MODE");
    const char *TracePath = getenv("UCRTBASE_TERMINATE_TRACE");
    int TraceFd;

    if (!Mode || !TracePath)
        return;

    TraceFd = _open(TracePath, _O_CREAT | _O_TRUNC | _O_WRONLY | _O_BINARY, _S_IREAD | _S_IWRITE);
    if (TraceFd < 0)
        return;

    TerminateChild(Mode, TraceFd);
}

static void RunTerminateCase(const char *Mode, DWORD ExpectedStatus, const char *ExpectedTrace)
{
    char ExePath[MAX_PATH];
    char CommandLine[MAX_PATH * 2];
    char TraceVar[MAX_PATH + 64];
    char ModeVar[128];
    char TracePath[MAX_PATH];
    char Trace[256] = { 0 };
    intptr_t Result;
    int TraceFd;
    int Length;

    GetModuleFileNameA(NULL, ExePath, ARRAY_SIZE(ExePath));
    GetTempPathA(ARRAY_SIZE(TracePath), TracePath);
    Length = (int)strlen(TracePath);
    snprintf(TracePath + Length, ARRAY_SIZE(TracePath) - Length,
             "ucrtbase-terminate-%lu-%s.trace", GetCurrentProcessId(), Mode);
    _unlink(TracePath);

    snprintf(TraceVar, sizeof(TraceVar), "UCRTBASE_TERMINATE_TRACE=%s", TracePath);
    snprintf(ModeVar, sizeof(ModeVar), "UCRTBASE_TERMINATE_MODE=%s", Mode);
    _putenv(TraceVar);
    _putenv(ModeVar);

    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" runtime_terminate_invoke_child", ExePath);
    Result = _spawnl(_P_WAIT, ExePath, CommandLine, NULL);
    ok_int(Result != -1, 1);
    if (Result == -1)
    {
        ok(0, "%s: spawn failed with errno %d\n", Mode, errno);
        return;
    }
    ok_int((int)Result, (int)ExpectedStatus);

    TraceFd = _open(TracePath, _O_RDONLY | _O_BINARY);
    ok(TraceFd >= 0, "%s: trace open failed\n", Mode);
    if (TraceFd >= 0)
    {
        Length = _read(TraceFd, Trace, sizeof(Trace) - 1);
        _close(TraceFd);
        if (Length < 0)
            Length = 0;
        Trace[Length] = '\0';
    }
    ok(strcmp(Trace, ExpectedTrace) == 0,
       "%s: expected trace %s, got %s\n", Mode, ExpectedTrace, Trace);
    _unlink(TracePath);
}

START_TEST(runtime_terminate_invoke)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);

    ok(ResolveExport(Ucrt, "set_terminate") != NULL,
       "set_terminate export is missing\n");
    ok(ResolveExport(Ucrt, "__std_terminate") != NULL,
       "__std_terminate export is missing\n");
    if (!ResolveExport(Ucrt, "set_terminate") || !ResolveExport(Ucrt, "__std_terminate"))
        return;

    RunTerminateCase("default", 0xc0000409, "before\n");
    RunTerminateCase("handler", 0xc0000409, "before\nhandler\n");
    RunTerminateCase("faulthandler", 0xc0000409, "before\nhandler\n");
}
