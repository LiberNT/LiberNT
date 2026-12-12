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

#include "runtime_system_testlib.h"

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
    char Redirect[128];
    wchar_t WideRedirect[128];
    char Output[64];
    char Done[64];
    wchar_t WideOutput[64];
    wchar_t WideDone[64];
    const char *Arguments[4];
    const wchar_t *WideArguments[4];

    GetSystemDirectoryA(Command, ARRAYSIZE(Command));
    strcat(Command, "\\cmd.exe");
    GetSystemDirectoryW(WideCommand, ARRAYSIZE(WideCommand));
    wcscat(WideCommand, L"\\cmd.exe");
    snprintf(Output, sizeof(Output), "execprobe%u.tmp", Variant);
    snprintf(Done, sizeof(Done), "execprobe%u.done", Variant);
    swprintf(WideOutput, ARRAYSIZE(WideOutput), L"execprobe%u.tmp", Variant);
    swprintf(WideDone, ARRAYSIZE(WideDone), L"execprobe%u.done", Variant);
    snprintf(Redirect, sizeof(Redirect), "echo %%EXEC_PROBE%%>%s && echo done>%s", Output, Done);
    swprintf(WideRedirect, ARRAYSIZE(WideRedirect), L"echo %%EXEC_PROBE%%>%ls && echo done>%ls", WideOutput, WideDone);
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

static char *CopyEnvironmentValue(const char *Name)
{
    const char *Value = getenv(Name);
    char *Copy;

    if (!Value)
        return NULL;
    Copy = malloc(strlen(Value) + 1);
    if (Copy)
        strcpy(Copy, Value);
    return Copy;
}

static void CheckReplacement(unsigned Variant, const char *Name)
{
    char VariantValue[16];
    char *SavedChild;
    char *SavedProbe;
    char *SavedVariant;
    char Self[MAX_PATH];
    const char *SpawnArguments[3];
    char Output[64];
    char Done[64];
    char Contents[128];
    FILE *Probe;
    int Attempt;
    intptr_t Result;

    ok(GetModuleFileNameA(NULL, Self, ARRAYSIZE(Self)) != 0,
       "%s: GetModuleFileNameA failed\n", Name);
    SavedChild = CopyEnvironmentValue("EXEC_CHILD");
    SavedProbe = CopyEnvironmentValue("EXEC_PROBE");
    SavedVariant = CopyEnvironmentValue("EXEC_VARIANT");
    if ((getenv("EXEC_CHILD") && !SavedChild) || (getenv("EXEC_PROBE") && !SavedProbe) ||
        (getenv("EXEC_VARIANT") && !SavedVariant))
    {
        ok(0, "%s: failed to save the exec environment\n", Name);
        free(SavedChild);
        free(SavedProbe);
        free(SavedVariant);
        return;
    }
    snprintf(VariantValue, sizeof(VariantValue), "%u", Variant);
    _putenv_s("EXEC_CHILD", "1");
    _putenv_s("EXEC_PROBE", "53");
    _putenv_s("EXEC_VARIANT", VariantValue);

    SpawnArguments[0] = Self;
    SpawnArguments[1] = "runtime_exec";
    SpawnArguments[2] = NULL;
    snprintf(Output, sizeof(Output), "execprobe%u.tmp", Variant);
    snprintf(Done, sizeof(Done), "execprobe%u.done", Variant);
    remove(Output);
    remove(Done);
    errno = 7;
    _set_doserrno(7);
    Result = _spawnv(_P_WAIT, Self, SpawnArguments);
    ok(Result == 0,
       "%s: expected overlay parent status 0, got %Id\n", Name, Result);
    ok(errno == 7 && DosError() == 0,
       "%s: expected parent errno 7/doserrno 0, got %d/%lu\n",
       Name, errno, DosError());

    for (Attempt = 0; Attempt < 250 && GetFileAttributesA(Done) == INVALID_FILE_ATTRIBUTES; ++Attempt)
        Sleep(20);
    ok(GetFileAttributesA(Done) != INVALID_FILE_ATTRIBUTES,
       "%s: replacement did not complete its output\n", Name);

    Probe = fopen(Output, "rb");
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
    remove(Output);
    remove(Done);

    if (SavedChild)
        _putenv_s("EXEC_CHILD", SavedChild);
    else
        _putenv("EXEC_CHILD=");
    if (SavedProbe)
        _putenv_s("EXEC_PROBE", SavedProbe);
    else
        _putenv("EXEC_PROBE=");
    if (SavedVariant)
        _putenv_s("EXEC_VARIANT", SavedVariant);
    else
        _putenv("EXEC_VARIANT=");
    free(SavedChild);
    free(SavedProbe);
    free(SavedVariant);
}

START_TEST(runtime_exec)
{
    const char *Variant = getenv("EXEC_VARIANT");
    char OriginalDir[MAX_PATH];
    char WorkDir[MAX_PATH];
    char Path[MAX_PATH];
    unsigned int Index;
    DWORD Length;

    if (getenv("EXEC_CHILD") != NULL)
        ExecuteReplacement(Variant != NULL ? (unsigned)atoi(Variant) : 99);

    Length = GetCurrentDirectoryA(ARRAYSIZE(OriginalDir), OriginalDir);
    if (Length == 0 || Length >= ARRAYSIZE(OriginalDir))
    {
        ok(0, "failed to save the current directory, error %lu\n", GetLastError());
        return;
    }
    if (!CreateRuntimeSystemWorkDir("exec", WorkDir, sizeof(WorkDir)))
    {
        ok(0, "failed to create a private exec directory, error %lu\n", GetLastError());
        return;
    }
    if (!SetCurrentDirectoryA(WorkDir))
    {
        ok(0, "failed to enter the private exec directory, error %lu\n", GetLastError());
        RemoveDirectoryA(WorkDir);
        return;
    }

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

    if (!SetCurrentDirectoryA(OriginalDir))
        ok(0, "failed to restore the current directory, error %lu\n", GetLastError());
    for (Index = 0; Index < 16; ++Index)
    {
        char Name[64];
        int Written = snprintf(Name, sizeof(Name), "execprobe%u.tmp", Index);

        if (Written < 0 || (size_t)Written >= sizeof(Name) ||
            !JoinRuntimeSystemPath(Path, sizeof(Path), WorkDir, Name))
            ok(0, "exec output cleanup path is too long for the private directory\n");
        else
            DeleteFileA(Path);
        Written = snprintf(Name, sizeof(Name), "execprobe%u.done", Index);
        if (Written < 0 || (size_t)Written >= sizeof(Name) ||
            !JoinRuntimeSystemPath(Path, sizeof(Path), WorkDir, Name))
            ok(0, "exec completion cleanup path is too long for the private directory\n");
        else
            DeleteFileA(Path);
    }
    RemoveDirectoryA(WorkDir);
}
