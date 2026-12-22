/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Force directory collisions and child wait failures in cmd_apitest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)
#define TRUE 1
#define FALSE 0
#define MAX_PATH 260
#define MAXDWORD 0xffffffffu
#define ANSI_NULL '\0'
#define INVALID_HANDLE_VALUE (-1)
#define STARTF_USESTDHANDLES 1
#define WAIT_OBJECT_0 0
#define WAIT_FAILED MAXDWORD
#define WAIT_TIMEOUT 258
#define ERROR_ALREADY_EXISTS 183
#define ERROR_ACCESS_DENIED 5
#define FAILED(hr) ((hr) < 0)

typedef int BOOL, HANDLE;
typedef void VOID;
typedef unsigned long DWORD;
typedef char CHAR;
typedef const char *PCSTR;
typedef struct { DWORD Size; void *Descriptor; BOOL Inherit; } SECURITY_ATTRIBUTES;
typedef struct { DWORD Size, dwFlags; HANDLE hStdInput, hStdOutput, hStdError; } STARTUPINFOA;
typedef struct { HANDLE hProcess, hThread; } PROCESS_INFORMATION;

enum { Collision, SetupFailure, Exited, Stopped, StillRunning, WaitFailed };
static int Case, Opens, Closes, Reads, Waits, Stops, Failures, Creates, Removals;
static CHAR Root[MAX_PATH], Existing[MAX_PATH];
static DWORD LastError;

static BOOL
CreateDirectoryA(PCSTR Name, void *Security)
{
    ++Creates;
    if (Creates == 1 && Case == Collision)
    {
        memcpy(Existing, Name, strlen(Name) + 1);
        LastError = ERROR_ALREADY_EXISTS;
        return FALSE;
    }
    CHECK(strcmp(Existing, Name) != 0);
    if (!Root[0])
    {
        memcpy(Root, Name, strlen(Name) + 1);
        return TRUE;
    }
    if (Case == SetupFailure)
    {
        LastError = ERROR_ACCESS_DENIED;
        return FALSE;
    }
    CHECK(strncmp(Name, Root, strlen(Root)) == 0 && Name[strlen(Root)] == '\\');
    return TRUE;
}

static BOOL
RemoveDirectoryA(PCSTR Name)
{
    CHECK(Root[0] && !strcmp(Root, Name));
    ++Removals;
    return TRUE;
}

static DWORD
WaitForSingleObject(HANDLE Process, DWORD Bound)
{
    CHECK(Process == 4 && Bound < MAXDWORD && Waits < 2);
    ++Waits;
    if (Waits == 2)
        return Case == StillRunning ? WAIT_TIMEOUT : WAIT_OBJECT_0;
    if (Case == WaitFailed)
        return WAIT_FAILED;
    return (Case == Stopped || Case == StillRunning) ? WAIT_TIMEOUT : WAIT_OBJECT_0;
}

static BOOL
TerminateProcess(HANDLE Process, DWORD Exit)
{
    CHECK(Process == 4 && Waits == 1 && !Stops);
    ++Stops;
    return Case != StillRunning;
}

#define ok(x, ...) do { if (!(x)) ++Failures; } while (0)
#define GetLastError() LastError
#define GetTempPathA(size, temp) ((DWORD)snprintf(temp, size, "T:\\"))
#define GetCurrentProcessId() 42ul
#define StringCbPrintfA snprintf
#define lstrlenA strlen
#define RemoveTree(path) RemoveDirectoryA(path)
#define CreateFileA(...) (++Opens)
#define CloseHandle(handle) (++Closes)
#define GetSystemDirectoryA(path, size) snprintf(path, size, "C:\\Windows")
#define WriteFile(...) ((void)0)
#define SetFilePointer(...) ((void)0)
#define CreateProcessA(...) (Process.hProcess = 4, Process.hThread = 5, TRUE)
#define GetExitCodeProcess(handle, exitCode) (*(exitCode) = 7)
#define ReadText(...) (++Reads)

#include "fixture.h"

int
main(void)
{
    CMD_RESULT Result;
    int Failed = 0;

    for (Case = Exited; Case <= WaitFailed; ++Case)
    {
        Root[0] = Existing[0] = 0;
        Creates = Removals = Opens = Closes = Reads = Waits = Stops = Failures = 0;
        CHECK(SetupDirs("k"));
        CHECK(RunCmd("mklink", NULL, &Result) == (Case == Exited));
        CHECK(Opens == 3 && Closes == 5);
        CHECK(Reads == (Case == Exited ? 2 : 0));
        CHECK(Stops == (Case != Exited) && Waits == (Case == Exited ? 1 : 2));
        CHECK((Failures != 0) == (Case != Exited));
        CleanupDirs();
        CHECK(Removals == (Case != StillRunning));
    }

    for (Case = Collision; Case <= SetupFailure; ++Case)
    {
        Root[0] = Existing[0] = 0;
        Creates = Removals = Failures = 0;
        CHECK(SetupDirs("m") == (Case == Collision));
        CHECK(Creates == (Case == Collision ? 3 : 2));
        if (Case == Collision)
            CleanupDirs();
        CHECK(Removals == 1);
        Failed += Failures;
    }
    CHECK(Failed == 1);
    return 0;
}
