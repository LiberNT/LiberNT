/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for CRT process spawning and waiting
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static unsigned HandlerCalls;

static void __cdecl InvalidHandler(const wchar_t *Expression,
                                   const wchar_t *Function,
                                   const wchar_t *File,
                                   unsigned int Line,
                                   uintptr_t Reserved)
{
    (void)Expression;
    (void)Function;
    (void)File;
    (void)Line;
    (void)Reserved;
    ++HandlerCalls;
}

static unsigned long DosError(void)
{
    unsigned long Value = 0;
    _get_doserrno(&Value);
    return Value;
}

static void ResetState(void)
{
    errno = 7;
    _set_doserrno(7);
    HandlerCalls = 0;
}

static void CheckInvalidSpawn(const char *Label,
                              int Mode,
                              const char *File,
                              const char *const *Arguments,
                              unsigned long ExpectedDosError)
{
    intptr_t Result;

    ResetState();
    Result = _spawnv(Mode, File, Arguments);
    ok(Result == -1,
       "%s: expected -1, got %Id\n", Label, Result);
    ok(errno == EINVAL,
       "%s: expected EINVAL, got %d\n", Label, errno);
    ok(DosError() == ExpectedDosError,
       "%s: expected doserrno %lu, got %lu\n", Label, ExpectedDosError, DosError());
    ok(HandlerCalls == 1,
       "%s: expected one invalid-parameter event, got %u\n", Label, HandlerCalls);
}

static void CheckSpawnWait(const char *Label,
                           const char *File,
                           const char *const *Arguments,
                           int ExpectedStatus)
{
    intptr_t Result;

    ResetState();
    Result = _spawnv(_P_WAIT, File, Arguments);
    ok(Result == ExpectedStatus,
       "%s: expected status %d, got %Id\n", Label, ExpectedStatus, Result);
    ok(errno == 7,
       "%s: expected errno 7, got %d\n", Label, errno);
    ok(DosError() == 0,
       "%s: expected doserrno 0, got %lu\n", Label, DosError());
    ok(HandlerCalls == 0,
       "%s: expected no invalid-parameter event, got %u\n", Label, HandlerCalls);
}

static void CheckSpawnvpWait(const char *Label,
                             const char *File,
                             const char *const *Arguments,
                             int ExpectedStatus)
{
    intptr_t Result;

    ResetState();
    Result = _spawnvp(_P_WAIT, File, Arguments);
    ok(Result == ExpectedStatus,
       "%s: expected status %d, got %Id\n", Label, ExpectedStatus, Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "%s: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       Label, errno, DosError(), HandlerCalls);
}

static void CheckSpawnveEnvironment(const char *Command,
                                    const char *const *Arguments,
                                    int ExpectedStatus)
{
    const char *Environment[] = { "SPAWN_PROBE=9", NULL };
    intptr_t Result;

    ResetState();
    Result = _spawnve(_P_WAIT, Command, Arguments, Environment);
    ok(Result == ExpectedStatus,
       "spawnve environment: expected status %d, got %Id\n", ExpectedStatus, Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "spawnve environment: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);
}

static void CheckWideSpawn(const wchar_t *Command, const wchar_t *const *Arguments)
{
    intptr_t Result;

    ResetState();
    Result = _wspawnv(_P_WAIT, Command, Arguments);
    ok(Result == 7,
       "wide spawn: expected status 7, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "wide spawn: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);
}

static void CheckNowait(const char *Command, const char *const *Arguments, int Action)
{
    intptr_t Handle;
    intptr_t WaitResult;
    int Status;

    ResetState();
    Handle = _spawnv(_P_NOWAIT, Command, Arguments);
    ok(Handle != -1,
       "nowait: expected a process handle\n");
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "nowait: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);
    if (Handle == -1)
        return;

    Status = 123;
    errno = 7;
    _set_doserrno(7);
    WaitResult = _cwait(&Status, Handle, Action);
    ok(WaitResult == Handle,
       "nowait: expected cwait to return the process handle\n");
    ok(Status == 7,
       "nowait: expected child status 7, got %d\n", Status);
    ok(errno == 7 && DosError() == 7,
       "nowait: expected cwait errno/doserrno 7, got %d/%lu\n", errno, DosError());
}

static void CheckCwaitErrors(void)
{
    intptr_t Result;
    int Status;

    ResetState();
    Status = 123;
    Result = _cwait(&Status, -1, _WAIT_CHILD);
    ok(Result == -1,
       "cwait -1: expected -1, got %Id\n", Result);
    ok(Status == -1,
       "cwait -1: expected status -1, got %d\n", Status);
    ok(errno == ECHILD,
       "cwait -1: expected ECHILD, got %d\n", errno);
    ok(DosError() == 7,
       "cwait -1: expected doserrno 7, got %lu\n", DosError());
    ok(HandlerCalls == 0,
       "cwait -1: expected no invalid-parameter event, got %u\n", HandlerCalls);

    ResetState();
    Status = 123;
    Result = _cwait(&Status, 0, _WAIT_CHILD);
    ok(Result == -1,
       "cwait zero: expected -1, got %Id\n", Result);
    ok(Status == -1,
       "cwait zero: expected status -1, got %d\n", Status);
    ok(errno == ECHILD,
       "cwait zero: expected ECHILD, got %d\n", errno);
    ok(DosError() == ERROR_INVALID_HANDLE,
       "cwait zero: expected doserrno ERROR_INVALID_HANDLE, got %lu\n", DosError());
    ok(HandlerCalls == 0,
       "cwait zero: expected no invalid-parameter event, got %u\n", HandlerCalls);
}


static void CheckSpawnlVariants(const char *Command, const wchar_t *WideCommand)
{
    const char *Environment[] = { "SPAWN_PROBE=9", NULL };
    const wchar_t *WideEnvironment[] = { L"SPAWN_PROBE=9", NULL };
    intptr_t Result;

    ResetState();
    Result = _spawnl(_P_WAIT, Command, Command, "/c", "exit", "5", NULL);
    ok(Result == 5,
       "spawnl: expected status 5, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "spawnl: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);

    ResetState();
    Result = _spawnlp(_P_WAIT, "cmd.exe", "cmd.exe", "/c", "exit", "5", NULL);
    ok(Result == 5,
       "spawnlp: expected status 5, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "spawnlp: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);

    ResetState();
    Result = _spawnle(_P_WAIT, Command, Command, "/c", "exit", "%SPAWN_PROBE%", NULL, Environment);
    ok(Result == 9,
       "spawnle: expected status 9, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "spawnle: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);

    ResetState();
    Result = _wspawnl(_P_WAIT, WideCommand, WideCommand, L"/c", L"exit", L"5", NULL);
    ok(Result == 5,
       "wide spawnl: expected status 5, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "wide spawnl: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);

    ResetState();
    Result = _wspawnlp(_P_WAIT, L"cmd.exe", L"cmd.exe", L"/c", L"exit", L"5", NULL);
    ok(Result == 5,
       "wide spawnlp: expected status 5, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "wide spawnlp: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);

    ResetState();
    Result = _wspawnle(_P_WAIT, WideCommand, WideCommand, L"/c", L"exit", L"%SPAWN_PROBE%", NULL, WideEnvironment);
    ok(Result == 9,
       "wide spawnle: expected status 9, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "wide spawnle: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);

    ResetState();
    Result = _wspawnlpe(_P_WAIT, L"cmd.exe", L"cmd.exe", L"/c", L"exit", L"%SPAWN_PROBE%", NULL, WideEnvironment);
    ok(Result == 9,
       "wide spawnlpe: expected status 9, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "wide spawnlpe: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);

    ResetState();
    Result = _spawnlpe(_P_WAIT, "cmd.exe", "cmd.exe", "/c", "exit", "%SPAWN_PROBE%", NULL, Environment);
    ok(Result == 9,
       "spawnlpe: expected status 9, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "spawnlpe: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);
}

static void CheckNowaitoAndDetach(const char *Command, const char *const *Arguments)
{
    intptr_t Handle;
    intptr_t Result;

    ResetState();
    Handle = _spawnv(_P_NOWAITO, Command, Arguments);
    ok(Handle != -1,
       "nowaito: expected a process handle\n");
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "nowaito: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);
    if (Handle != -1)
    {
        errno = 7;
        _set_doserrno(7);
        Result = _cwait(NULL, Handle, _WAIT_CHILD);
        ok(Result == Handle,
           "nowaito: expected cwait with NULL status to return the process handle\n");
        ok(errno == 7 && DosError() == 7,
           "nowaito: expected cwait errno/doserrno 7, got %d/%lu\n", errno, DosError());
    }

    ResetState();
    Result = _spawnv(_P_DETACH, Command, Arguments);
    ok(Result == 0,
       "detach: expected result 0, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "detach: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);
}

static void CheckMissing(const char *Label, const char *File, const char *const *Arguments, unsigned long ExpectedDosError)
{
    intptr_t Result;

    ResetState();
    Result = _spawnv(_P_WAIT, File, Arguments);
    ok(Result == -1,
       "%s: expected -1, got %Id\n", Label, Result);
    ok(errno == ENOENT,
       "%s: expected ENOENT, got %d\n", Label, errno);
    ok(DosError() == ExpectedDosError,
       "%s: expected doserrno %lu, got %lu\n", Label, ExpectedDosError, DosError());
    ok(HandlerCalls == 0,
       "%s: expected no invalid-parameter event, got %u\n", Label, HandlerCalls);
}

START_TEST(runtime_spawn)
{
    char Command[MAX_PATH];
    char NoExtension[MAX_PATH];
    wchar_t WideCommand[MAX_PATH];
    const char *Comspec;
    const char *Arguments[5];
    const char *WideArguments[5];
    const wchar_t *WideSpawnArguments[5];
    const char *NullArguments[] = { NULL };
    const char *EmptyArguments[] = { "", NULL };
    size_t Length;
    size_t Index;
    intptr_t Result;

    _set_invalid_parameter_handler(InvalidHandler);
    Comspec = getenv("COMSPEC");
    ok(Comspec != NULL && Comspec[0] != '\0',
       "COMSPEC is not available\n");
    if (!Comspec || !Comspec[0] || strlen(Comspec) >= MAX_PATH)
        return;

    strcpy(Command, Comspec);
    strcpy(NoExtension, Command);
    Length = strlen(NoExtension);
    ok(Length > 4 && strcmp(NoExtension + Length - 4, ".exe") == 0,
       "COMSPEC does not end in .exe: %s\n", Command);
    if (Length <= 4 || strcmp(NoExtension + Length - 4, ".exe") != 0)
        return;
    NoExtension[Length - 4] = '\0';

    for (Index = 0; Command[Index] != '\0' && Index + 1 < MAX_PATH; ++Index)
        WideCommand[Index] = (wchar_t)(unsigned char)Command[Index];
    WideCommand[Index] = L'\0';

    Arguments[0] = Command;
    Arguments[1] = "/c";
    Arguments[2] = "exit";
    Arguments[3] = "7";
    Arguments[4] = NULL;

    CheckInvalidSpawn("null file", _P_WAIT, NULL, Arguments, 7);
    CheckInvalidSpawn("empty file", _P_WAIT, "", Arguments, 7);
    CheckInvalidSpawn("null argv", _P_WAIT, Command, NULL, 7);
    CheckInvalidSpawn("null argv0", _P_WAIT, Command, NullArguments, 7);
    CheckInvalidSpawn("empty argv0", _P_WAIT, Command, EmptyArguments, 7);
    CheckInvalidSpawn("negative mode", -1, Command, Arguments, 0);
    CheckInvalidSpawn("mode five", 5, Command, Arguments, 0);

    CheckSpawnWait("wait", Command, Arguments, 7);
    CheckNowait(Command, Arguments, 999);
    CheckCwaitErrors();

    WideArguments[0] = NoExtension;
    WideArguments[1] = "/c";
    WideArguments[2] = "exit";
    WideArguments[3] = "7";
    WideArguments[4] = NULL;
    CheckSpawnWait("extension inference", NoExtension, WideArguments, 7);

    CheckMissing("missing path", "Z:\\definitely-missing-spawn.exe", Arguments, ERROR_PATH_NOT_FOUND);
    CheckMissing("missing bare name", "definitely-missing-spawn", Arguments, ERROR_FILE_NOT_FOUND);
    CheckSpawnvpWait("PATH search", "cmd.exe", Arguments, 7);

    WideArguments[3] = "%SPAWN_PROBE%";
    CheckSpawnveEnvironment(Command, WideArguments, 9);

    WideSpawnArguments[0] = WideCommand;
    WideSpawnArguments[1] = L"/c";
    WideSpawnArguments[2] = L"exit";
    WideSpawnArguments[3] = L"7";
    WideSpawnArguments[4] = NULL;
    CheckWideSpawn(WideCommand, WideSpawnArguments);

    ResetState();
    Result = _wspawnvp(_P_WAIT, L"cmd.exe", WideSpawnArguments);
    ok(Result == 7,
       "wide spawnvp: expected status 7, got %Id\n", Result);
    ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
       "wide spawnvp: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
       errno, DosError(), HandlerCalls);

    WideSpawnArguments[3] = L"%SPAWN_PROBE%";
    {
        const wchar_t *WideEnvironment[] = { L"SPAWN_PROBE=9", NULL };

        ResetState();
        Result = _wspawnve(_P_WAIT, WideCommand, WideSpawnArguments, WideEnvironment);
        ok(Result == 9,
           "wide spawnve: expected status 9, got %Id\n", Result);
        ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
           "wide spawnve: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
           errno, DosError(), HandlerCalls);

        ResetState();
        Result = _wspawnvpe(_P_WAIT, L"cmd.exe", WideSpawnArguments, WideEnvironment);
        ok(Result == 9,
           "wide spawnvpe: expected status 9, got %Id\n", Result);
        ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
           "wide spawnvpe: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
           errno, DosError(), HandlerCalls);
    }
    WideSpawnArguments[3] = L"7";

    WideArguments[3] = "%SPAWN_PROBE%";
    {
        const char *Environment[] = { "SPAWN_PROBE=9", NULL };

        ResetState();
        Result = _spawnvpe(_P_WAIT, "cmd.exe", WideArguments, Environment);
        ok(Result == 9,
           "spawnvpe: expected status 9, got %Id\n", Result);
        ok(errno == 7 && DosError() == 0 && HandlerCalls == 0,
           "spawnvpe: expected errno 7/doserrno 0/no handler, got %d/%lu/%u\n",
           errno, DosError(), HandlerCalls);
    }

    CheckSpawnlVariants(Command, WideCommand);
    CheckNowaitoAndDetach(Command, Arguments);
}
