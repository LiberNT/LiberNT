/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for CRT purecall invocation in child processes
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

typedef void (__cdecl *purecall_handler)(void);
typedef purecall_handler (__cdecl *SET_PURECALL)(purecall_handler);
typedef void (__cdecl *PURECALL)(void);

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

static void __cdecl RecordingPurecallHandler(void)
{
    WriteTrace("handler\n");
}

static void __cdecl FaultingPurecallHandler(void)
{
    volatile int *NullPointer = (volatile int *)0;

    WriteTrace("handler\n");
    *NullPointer = 1;
}

static void PurecallChild(const char *Mode, const char *TracePath)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);
    SET_PURECALL p_set_purecall = (SET_PURECALL)ResolveExport(Ucrt, "_set_purecall_handler");
    PURECALL p_purecall = (PURECALL)ResolveExport(Ucrt, "_purecall");
    int TraceFd = _open(TracePath, _O_CREAT | _O_TRUNC | _O_WRONLY | _O_BINARY, _S_IREAD | _S_IWRITE);

    if (TraceFd < 0)
        return;
    TraceFile = TraceFd;
    _dup2(TraceFd, 2);
    if (!p_set_purecall || !p_purecall)
    {
        WriteTrace("missing-export\n");
        _close(TraceFd);
        return;
    }

    if (strcmp(Mode, "handler") == 0)
        p_set_purecall(RecordingPurecallHandler);
    else if (strcmp(Mode, "faulthandler") == 0)
        p_set_purecall(FaultingPurecallHandler);

    WriteTrace("before\n");
    p_purecall();
    WriteTrace("after\n");
    _close(TraceFd);
}

START_TEST(runtime_purecall_child)
{
    const char *Mode = getenv("UCRTBASE_PURECALL_MODE");
    const char *TracePath = getenv("UCRTBASE_PURECALL_TRACE");

    if (!Mode)
        return;
    if (!TracePath)
        TracePath = "ucrtbase-purecall.trace";
    PurecallChild(Mode, TracePath);
}

static void RunPurecallCase(const char *Mode, DWORD ExpectedStatus, const char *ExpectedTrace)
{
    char ExePath[MAX_PATH];
    char CommandLine[MAX_PATH * 2];
    char TraceVar[MAX_PATH + 64];
    char ModeVar[128];
    char TracePath[MAX_PATH];
    char Trace[1024] = { 0 };
    intptr_t Result;
    int TraceFd;
    int Length;

    GetModuleFileNameA(NULL, ExePath, ARRAY_SIZE(ExePath));
    GetTempPathA(ARRAY_SIZE(TracePath), TracePath);
    Length = (int)strlen(TracePath);
    snprintf(TracePath + Length, ARRAY_SIZE(TracePath) - Length,
             "ucrtbase-purecall-%lu-%s.trace", GetCurrentProcessId(), Mode);
    _unlink(TracePath);

    snprintf(TraceVar, sizeof(TraceVar), "UCRTBASE_PURECALL_TRACE=%s", TracePath);
    snprintf(ModeVar, sizeof(ModeVar), "UCRTBASE_PURECALL_MODE=%s", Mode);
    _putenv(TraceVar);
    _putenv(ModeVar);

    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" runtime_purecall_child", ExePath);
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

START_TEST(runtime_purecall)
{
    HMODULE Ucrt = GetModuleHandleA(TEST_DLL_NAME);

    ok(ResolveExport(Ucrt, "_set_purecall_handler") != NULL,
       "_set_purecall_handler export is missing\n");
    ok(ResolveExport(Ucrt, "_purecall") != NULL,
       "_purecall export is missing\n");
    if (!ResolveExport(Ucrt, "_set_purecall_handler") || !ResolveExport(Ucrt, "_purecall"))
        return;

    RunPurecallCase("default", 0xc0000409, "before\n");
    RunPurecallCase("handler", 0xc0000409, "before\nhandler\n");
    RunPurecallCase("faulthandler", 0xc0000005, "before\nhandler\n");
}
