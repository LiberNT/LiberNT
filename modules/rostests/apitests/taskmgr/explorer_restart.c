/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the restart of Windows Explorer by Task Manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <wingdi.h>
#include <winreg.h>
#include <winuser.h>
#include <tlhelp32.h>
#include "shell_restart.h"

typedef struct _PROCESS_USER
{
    DWORD Session;
    DWORD Elevated;
    BYTE Buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
} PROCESS_USER;

#define WINLOGON_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon"
#define FOLDER_CLASS L"CabinetWClass"

static BOOL
QueryUser(HANDLE Process, PROCESS_USER *User)
{
    HANDLE Token;
    DWORD Size;
    BOOL Result;

    if (!OpenProcessToken(Process, TOKEN_QUERY, &Token))
        return FALSE;
    Result = GetTokenInformation(Token, TokenSessionId, &User->Session, sizeof(User->Session), &Size) &&
             GetTokenInformation(Token, TokenElevation, &User->Elevated, sizeof(User->Elevated), &Size) &&
             GetTokenInformation(Token, TokenUser, User->Buffer, sizeof(User->Buffer), &Size);
    CloseHandle(Token);
    return Result;
}

static BOOL
FindProcess(DWORD ProcessId, PROCESSENTRY32W *Entry)
{
    HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    BOOL Found;

    Entry->dwSize = sizeof(*Entry);
    Found = Process32FirstW(Snapshot, Entry);
    while (Found && Entry->th32ProcessID != ProcessId)
        Found = Process32NextW(Snapshot, Entry);
    CloseHandle(Snapshot);
    return Found;
}

/* Windows has userinit between winlogon and the new shell */
static BOOL
IsStartedByWinlogon(DWORD ProcessId)
{
    PROCESSENTRY32W Entry;

    if (!FindProcess(ProcessId, &Entry) || !FindProcess(Entry.th32ParentProcessID, &Entry))
        return FALSE;
    if (!lstrcmpiW(Entry.szExeFile, L"userinit.exe") && !FindProcess(Entry.th32ParentProcessID, &Entry))
        return FALSE;
    return !lstrcmpiW(Entry.szExeFile, L"winlogon.exe");
}

static VOID
CheckNewShell(DWORD OldId, PROCESS_USER *Old, BOOL ByWinlogon)
{
    PROCESS_USER New;
    DWORD NewId = 0;
    HANDLE Process;
    BOOL Known;

    GetWindowThreadProcessId(GetShellWindow(), &NewId);
    ok(NewId != 0 && NewId != OldId, "the shell window belongs to process %lu, the old shell was %lu\n", NewId, OldId);
    ok(TmIsExplorerProcess(NewId), "the new shell is not Explorer\n");
    if (ByWinlogon)
        ok(IsStartedByWinlogon(NewId), "winlogon did not start the new shell\n");

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, NewId);
    Known = Process && QueryUser(Process, &New);
    ok(Known, "the new shell has no readable token, error %lu\n", GetLastError());
    if (Known)
    {
        ok_long(New.Session, Old->Session);
        ok_long(New.Elevated, Old->Elevated);
        ok(EqualSid(((TOKEN_USER *)New.Buffer)->User.Sid, ((TOKEN_USER *)Old->Buffer)->User.Sid),
           "the new shell runs as another user\n");
    }
    if (Process)
        CloseHandle(Process);
}

static VOID
TestShell(BOOL ByWinlogon)
{
    PROCESS_USER User;
    DWORD ProcessId = 0, ExitCode = MAXDWORD;
    HANDLE Process;
    BOOL Known;
    int Tries;

    GetWindowThreadProcessId(GetShellWindow(), &ProcessId);
    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, ProcessId);
    Known = Process && QueryUser(Process, &User);
    ok(Known, "the shell cannot be watched, error %lu\n", GetLastError());
    if (Known && TmRestartExplorer(ProcessId))
    {
        WaitForSingleObject(Process, INFINITE);
        ok(GetExitCodeProcess(Process, &ExitCode), "GetExitCodeProcess failed, error %lu\n", GetLastError());
        ok_long(ExitCode, 0);
        for (Tries = 0; Tries < 600 && !(GetShellWindow() && FindWindowW(L"Shell_TrayWnd", NULL)); Tries++)
            Sleep(100);
        CheckNewShell(ProcessId, &User, ByWinlogon);
    }
    else
    {
        ok(FALSE, "the shell was not restarted, error %lu\n", GetLastError());
    }
    if (Process)
        CloseHandle(Process);
}

/* An Explorer process that is not the shell ends, and Explorer opens a folder window */
static VOID
TestSecondProcess(VOID)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Info;
    WCHAR Path[MAX_PATH];
    DWORD ShellId = 0, NewId = 0, ExitCode = MAXDWORD;
    HWND Folder = NULL;
    int Tries;

    if (FindWindowW(FOLDER_CLASS, NULL))
    {
        skip("a folder window is already open\n");
        return;
    }
    GetWindowThreadProcessId(GetShellWindow(), &ShellId);
    if (!TmGetExplorerPath(Path, ARRAYSIZE(Path)) ||
        !CreateProcessW(Path, NULL, NULL, NULL, FALSE, CREATE_SUSPENDED, NULL, NULL, &Startup, &Info))
    {
        ok(FALSE, "Explorer was not started, error %lu\n", GetLastError());
        return;
    }
    ok(TmRestartExplorer(Info.dwProcessId), "the process was not restarted, error %lu\n", GetLastError());
    ok_long(WaitForSingleObject(Info.hProcess, 5000), WAIT_OBJECT_0);
    ok(GetExitCodeProcess(Info.hProcess, &ExitCode), "GetExitCodeProcess failed, error %lu\n", GetLastError());
    ok_long(ExitCode, 0);
    for (Tries = 0; Tries < 200 && !Folder; Tries++)
    {
        Sleep(100);
        Folder = FindWindowW(FOLDER_CLASS, NULL);
    }
    ok(Folder != NULL, "no folder window was opened\n");
    GetWindowThreadProcessId(GetShellWindow(), &NewId);
    ok(NewId == ShellId, "the shell changed from process %lu to %lu\n", ShellId, NewId);
    if (Folder)
        PostMessageW(Folder, WM_CLOSE, 0, 0);
    CloseHandle(Info.hThread);
    CloseHandle(Info.hProcess);
}

START_TEST(explorer_restart)
{
    DWORD ProcessId = 0, Value, Size = sizeof(Value), Zero = 0;
    HWND Shell = GetShellWindow();
    BOOL HadValue;
    HKEY Key;

    GetWindowThreadProcessId(Shell, &ProcessId);
    if (!Shell || !TmIsExplorerProcess(ProcessId))
    {
        skip("Explorer is not the shell here\n");
        return;
    }

    TestShell(TmIsAutoRestartShellEnabled());

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, WINLOGON_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key) == ERROR_SUCCESS)
    {
        HadValue = RegQueryValueExW(Key, L"AutoRestartShell", NULL, NULL, (BYTE *)&Value, &Size) == ERROR_SUCCESS;
        ok_long(RegSetValueExW(Key, L"AutoRestartShell", 0, REG_DWORD, (const BYTE *)&Zero, sizeof(Zero)),
                ERROR_SUCCESS);
        TestShell(FALSE);
        if (HadValue)
            RegSetValueExW(Key, L"AutoRestartShell", 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
        else
            RegDeleteValueW(Key, L"AutoRestartShell");
        RegCloseKey(Key);
    }
    else
    {
        skip("AutoRestartShell cannot be changed\n");
    }

    TestSecondProcess();
}
