/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Force directory collisions and child wait failures in cmd_apitest
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcrt.h>
#include "modules/rostests/apitests/cmd/fileops.c"
#include <hostapitest.h>

#define PROCESS ((HANDLE)(ULONG_PTR)4)
#define THREAD ((HANDLE)(ULONG_PTR)5)
#define FILE_HANDLE ((HANDLE)(ULONG_PTR)6)

enum { Collision, SetupFailure, Exited, Stopped, StillRunning, WaitFailed };
static int Case, Opens, Closes, Reads, Waits, Stops, Creates, Removals;
static CHAR Root[MAX_PATH], Existing[MAX_PATH];
static DWORD LastError;

BOOL WINAPI
CreateDirectoryA(LPCSTR Name, LPSECURITY_ATTRIBUTES Security)
{
    ++Creates;
    if (Creates == 1 && Case == Collision)
    {
        strcpy(Existing, Name);
        LastError = ERROR_ALREADY_EXISTS;
        return FALSE;
    }
    HOST_CHECK(strcmp(Existing, Name) != 0);
    if (!Root[0])
    {
        strcpy(Root, Name);
        return TRUE;
    }
    if (Case == SetupFailure)
    {
        LastError = ERROR_ACCESS_DENIED;
        return FALSE;
    }
    HOST_CHECK(strncmp(Name, Root, strlen(Root)) == 0 && Name[strlen(Root)] == '\\');
    return TRUE;
}

BOOL WINAPI
RemoveDirectoryA(LPCSTR Name)
{
    HOST_CHECK(Root[0] && !strcmp(Root, Name));
    ++Removals;
    return TRUE;
}

DWORD WINAPI
WaitForSingleObject(HANDLE Process, DWORD Bound)
{
    HOST_CHECK(Process == PROCESS && Bound < MAXDWORD && Waits < 2);
    ++Waits;
    if (Waits == 2)
        return Case == StillRunning ? WAIT_TIMEOUT : WAIT_OBJECT_0;
    if (Case == WaitFailed)
        return WAIT_FAILED;
    return (Case == Stopped || Case == StillRunning) ? WAIT_TIMEOUT : WAIT_OBJECT_0;
}

BOOL WINAPI
TerminateProcess(HANDLE Process, UINT Exit)
{
    HOST_CHECK(Process == PROCESS && Waits == 1 && !Stops);
    ++Stops;
    return Case != StillRunning;
}

BOOL WINAPI
CreateProcessA(LPCSTR Name, LPSTR CommandLine, LPSECURITY_ATTRIBUTES ProcessSecurity, LPSECURITY_ATTRIBUTES ThreadSecurity,
               BOOL Inherit, DWORD Flags, LPVOID Environment, LPCSTR Directory, LPSTARTUPINFOA Startup, LPPROCESS_INFORMATION Process)
{
    HOST_CHECK(Inherit && !strcmp(CommandLine, "\"C:\\Windows\\cmd.exe\" /d /c mklink"));
    Process->hProcess = PROCESS;
    Process->hThread = THREAD;
    return TRUE;
}

HANDLE WINAPI
CreateFileA(LPCSTR Name, DWORD Access, DWORD Share, LPSECURITY_ATTRIBUTES Security, DWORD Disposition, DWORD Flags, HANDLE Template)
{
    ++Opens;
    return FILE_HANDLE;
}

BOOL WINAPI
ReadFile(HANDLE File, LPVOID Buffer, DWORD Size, LPDWORD Got, LPOVERLAPPED Overlapped)
{
    ++Reads;
    *Got = 0;
    return TRUE;
}

BOOL WINAPI CloseHandle(HANDLE Handle) { ++Closes; return TRUE; }
DWORD WINAPI GetLastError(void) { return LastError; }
DWORD WINAPI GetCurrentProcessId(void) { return 42; }
int WINAPI lstrlenA(LPCSTR Text) { return (int)strlen(Text); }
DWORD WINAPI SetFilePointer(HANDLE File, LONG Low, PLONG High, DWORD Method) { return 0; }
HANDLE WINAPI FindFirstFileA(LPCSTR Pattern, LPWIN32_FIND_DATAA Data) { return INVALID_HANDLE_VALUE; }
BOOL WINAPI GetExitCodeProcess(HANDLE Process, LPDWORD Exit) { *Exit = 7; return TRUE; }
DWORD WINAPI GetTempPathA(DWORD Size, LPSTR Path) { strcpy(Path, "T:\\"); return 3; }
UINT WINAPI GetSystemDirectoryA(LPSTR Path, UINT Size) { strcpy(Path, "C:\\Windows"); return 10; }

int
main(void)
{
    static CMD_RESULT Result;
    int Failed = 0;

    for (Case = Exited; Case <= WaitFailed; ++Case)
    {
        Root[0] = Existing[0] = 0;
        Creates = Removals = Opens = Closes = Reads = Waits = Stops = winetest_failures = 0;
        HOST_CHECK(SetupDirs("k"));
        HOST_CHECK(RunCmd("mklink", NULL, &Result) == (Case == Exited));
        HOST_CHECK(Opens == (Case == Exited ? 5 : 3) && Closes == Opens + 2);
        HOST_CHECK(Reads == (Case == Exited ? 2 : 0));
        HOST_CHECK(Stops == (Case != Exited) && Waits == (Case == Exited ? 1 : 2));
        HOST_CHECK(Result.Exit == (Case == Exited ? 7 : 0xdeadbeef));
        HOST_CHECK((winetest_failures != 0) == (Case != Exited));
        CleanupDirs();
        HOST_CHECK(Removals == (Case != StillRunning));
    }

    for (Case = Collision; Case <= SetupFailure; ++Case)
    {
        Root[0] = Existing[0] = 0;
        Creates = Removals = winetest_failures = 0;
        HOST_CHECK(SetupDirs("m") == (Case == Collision));
        HOST_CHECK(Creates == (Case == Collision ? 3 : 2));
        if (Case == Collision)
            CleanupDirs();
        HOST_CHECK(Removals == 1);
        Failed += winetest_failures;
    }
    HOST_CHECK(Failed == 1);
    return HOST_CHECK_DONE();
}
