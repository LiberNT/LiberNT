/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for CRT process replacement functions
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <process.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <windows.h>

static const char *ExecEnvironment[] =
{
    "EXEC_PROBE=53",
    NULL
};

static const wchar_t *WideExecEnvironment[] =
{
    L"EXEC_PROBE=53",
    NULL
};

static void ExecuteReplacement(unsigned Variant)
{
    char Command[MAX_PATH];
    wchar_t WideCommand[MAX_PATH];
    char Redirect[64];
    wchar_t WideRedirect[64];
    const char *Arguments[4];
    const wchar_t *WideArguments[4];

    GetSystemDirectoryA(Command, ARRAYSIZE(Command));
    strcat(Command, "\\cmd.exe");
    GetSystemDirectoryW(WideCommand, ARRAYSIZE(WideCommand));
    wcscat(WideCommand, L"\\cmd.exe");
    snprintf(Redirect, sizeof(Redirect), "echo %%EXEC_PROBE%%>execprobe%u.tmp", Variant);
    swprintf(WideRedirect, ARRAYSIZE(WideRedirect), L"echo %%EXEC_PROBE%%>execprobe%u.tmp", Variant);
    Arguments[0] = "cmd.exe";
    Arguments[1] = "/c";
    Arguments[2] = Redirect;
    Arguments[3] = NULL;
    WideArguments[0] = L"cmd.exe";
    WideArguments[1] = L"/c";
    WideArguments[2] = WideRedirect;
    WideArguments[3] = NULL;

    switch (Variant)
    {
    case 0:
        _execl(Command, "cmd.exe", "/c", Redirect, NULL);
        break;
    case 1:
        _execle(Command, "cmd.exe", "/c", Redirect, NULL, ExecEnvironment);
        break;
    case 2:
        _execlp("cmd.exe", "cmd.exe", "/c", Redirect, NULL);
        break;
    case 3:
        _execlpe("cmd.exe", "cmd.exe", "/c", Redirect, NULL, ExecEnvironment);
        break;
    case 4:
        _execv(Command, Arguments);
        break;
    case 5:
        _execve(Command, Arguments, ExecEnvironment);
        break;
    case 6:
        _execvp("cmd.exe", Arguments);
        break;
    case 7:
        _execvpe("cmd.exe", Arguments, ExecEnvironment);
        break;
    case 8:
        _wexecl(WideCommand, L"cmd.exe", L"/c", WideRedirect, NULL);
        break;
    case 9:
        _wexecle(WideCommand, L"cmd.exe", L"/c", WideRedirect, NULL, WideExecEnvironment);
        break;
    case 10:
        _wexeclp(L"cmd.exe", L"cmd.exe", L"/c", WideRedirect, NULL);
        break;
    case 11:
        _wexeclpe(L"cmd.exe", L"cmd.exe", L"/c", WideRedirect, NULL, WideExecEnvironment);
        break;
    case 12:
        _wexecv(WideCommand, WideArguments);
        break;
    case 13:
        _wexecve(WideCommand, WideArguments, WideExecEnvironment);
        break;
    case 14:
        _wexecvp(L"cmd.exe", WideArguments);
        break;
    case 15:
        _wexecvpe(L"cmd.exe", WideArguments, WideExecEnvironment);
        break;
    }

    _exit(91);
}

static unsigned long DosError(void)
{
    unsigned long Value = 0;
    _get_doserrno(&Value);
    return Value;
}

static void CheckReplacement(unsigned Variant, const char *Name)
{
    static char VariantEnvironment[64];
    char Self[MAX_PATH];
    const char *SpawnArguments[3];
    char Redirect[64];
    char Contents[128];
    FILE *Probe;
    int Attempt;
    intptr_t Result;

    ok(GetModuleFileNameA(NULL, Self, ARRAYSIZE(Self)) != 0,
       "%s: GetModuleFileNameA failed\n", Name);
    snprintf(VariantEnvironment, sizeof(VariantEnvironment),
             "EXEC_VARIANT=%u", Variant);
    _putenv("EXEC_CHILD=1");
    _putenv("EXEC_PROBE=53");
    _putenv(VariantEnvironment);

    SpawnArguments[0] = Self;
    SpawnArguments[1] = "runtime_exec";
    SpawnArguments[2] = NULL;
    snprintf(Redirect, sizeof(Redirect), "execprobe%u.tmp", Variant);
    remove(Redirect);
    errno = 7;
    _set_doserrno(7);
    Result = _spawnv(_P_WAIT, Self, SpawnArguments);
    ok(Result == 0,
       "%s: expected overlay parent status 0, got %Id\n", Name, Result);
    ok(errno == 7 && DosError() == 0,
       "%s: expected parent errno 7/doserrno 0, got %d/%lu\n",
       Name, errno, DosError());

    Probe = NULL;
    for (Attempt = 0; Attempt < 250 && Probe == NULL; ++Attempt)
    {
        Probe = fopen(Redirect, "rb");
        if (Probe == NULL)
            Sleep(20);
    }
    ok(Probe != NULL, "%s: replacement did not create its output file\n", Name);
    if (Probe != NULL)
    {
        size_t Length = fread(Contents, 1, sizeof(Contents) - 1, Probe);
        Contents[Length] = '\0';
        fclose(Probe);
        ok(Contents[0] == '5' && Contents[1] == '3',
           "%s: replacement output does not start with the environment value\n", Name);
    }
    else
    {
        ok(0, "%s: replacement output was not read\n", Name);
    }
    remove(Redirect);

    _putenv("EXEC_CHILD=");
    _putenv("EXEC_VARIANT=");
}

START_TEST(runtime_exec)
{
    const char *Variant = getenv("EXEC_VARIANT");

    if (getenv("EXEC_CHILD") != NULL)
        ExecuteReplacement(Variant != NULL ? (unsigned)atoi(Variant) : 99);

    CheckReplacement(0, "_execl");
    CheckReplacement(1, "_execle");
    CheckReplacement(2, "_execlp");
    CheckReplacement(3, "_execlpe");
    CheckReplacement(4, "_execv");
    CheckReplacement(5, "_execve");
    CheckReplacement(6, "_execvp");
    CheckReplacement(7, "_execvpe");
    CheckReplacement(8, "_wexecl");
    CheckReplacement(9, "_wexecle");
    CheckReplacement(10, "_wexeclp");
    CheckReplacement(11, "_wexeclpe");
    CheckReplacement(12, "_wexecv");
    CheckReplacement(13, "_wexecve");
    CheckReplacement(14, "_wexecvp");
    CheckReplacement(15, "_wexecvpe");
    _putenv("EXEC_PROBE=");
}
