/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that a global atom added in one session is not visible from another session
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include <apitest.h>
#include <stdio.h>

static BOOL ReadAtomReport(PCWSTR Path, PDWORD Session, PDWORD Station, PINT Found, PDWORD FindError, PINT Added,
                           PDWORD AddError)
{
    WCHAR Text[192] = { 0 };
    DWORD Read = 0;
    HANDLE File;

    File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (File == INVALID_HANDLE_VALUE)
        return FALSE;
    ReadFile(File, Text, sizeof(Text) - sizeof(WCHAR), &Read, NULL);
    CloseHandle(File);
    return swscanf(Text, L"session %lu station %lu found %d error %lu added %d error %lu", Session, Station, Found, FindError,
                   Added, AddError) == 6;
}

static BOOL EnablePrivilege(HANDLE Token, PCWSTR Name)
{
    TOKEN_PRIVILEGES Privileges = { 1 };

    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    return LookupPrivilegeValueW(NULL, Name, &Privileges.Privileges[0].Luid) &&
           AdjustTokenPrivileges(Token, FALSE, &Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
}

START_TEST(CrossSessionAtoms)
{
    WCHAR ParentName[64], ChildName[64], DoneName[64], Report[MAX_PATH], Child[MAX_PATH], CommandLine[2 * MAX_PATH];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process = { 0 };
    HANDLE Token = NULL, Primary = NULL, Done = NULL;
    DWORD Own = MAXDWORD, Target, ChildSession = MAXDWORD, Station = MAXDWORD, FindError = MAXDWORD, AddError = MAXDWORD;
    INT Found = -1, Added = -1;
    ATOM Parent;
    DWORD Wait, Exit = MAXDWORD;
    BOOL Reported = FALSE;

    ProcessIdToSessionId(GetCurrentProcessId(), &Own);
    Target = WTSGetActiveConsoleSessionId();
    if (Target == MAXDWORD || Target == Own)
        Target = 0;
    if (Target == Own)
    {
        skip("No session other than session %lu exists\n", Own);
        return;
    }
    trace("parent in session %lu, child in session %lu through a session token\n", Own, Target);

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_DUPLICATE | TOKEN_QUERY, &Token) ||
        !EnablePrivilege(Token, L"SeTcbPrivilege") ||
        !DuplicateTokenEx(Token, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &Primary) ||
        !SetTokenInformation(Primary, TokenSessionId, &Target, sizeof(Target)))
    {
        skip("A token for session %lu needs SYSTEM: %lu\n", Target, GetLastError());
        goto Cleanup;
    }

    _snwprintf(ParentName, ARRAYSIZE(ParentName), L"LiberNTCrossAtomParent%lu", GetCurrentProcessId());
    _snwprintf(ChildName, ARRAYSIZE(ChildName), L"LiberNTCrossAtomChild%lu", GetCurrentProcessId());
    _snwprintf(DoneName, ARRAYSIZE(DoneName), L"Global\\LiberNTCrossAtomDone%lu", GetCurrentProcessId());
    GetWindowsDirectoryW(Report, MAX_PATH);
    _snwprintf(Report + wcslen(Report), MAX_PATH - wcslen(Report), L"\\Temp\\session_atomchild%lu.txt",
               GetCurrentProcessId());
    Report[MAX_PATH - 1] = 0;
    DeleteFileW(Report);

    Parent = GlobalAddAtomW(ParentName);
    ok(Parent != 0, "GlobalAddAtomW failed with %lu\n", GetLastError());
    ok(GlobalFindAtomW(ParentName) == Parent, "the parent's atom is not found in its own session\n");
    Done = CreateEventW(NULL, TRUE, FALSE, DoneName);
    ok(Done != NULL, "CreateEventW failed with %lu\n", GetLastError());

    GetModuleFileNameW(NULL, Child, MAX_PATH);
    lstrcpyW(wcsrchr(Child, L'\\') + 1, L"session_atomchild.exe");
    _snwprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" %ls %ls %ls %ls", Child, ParentName, ChildName,
               DoneName + 7, Report);
    CommandLine[ARRAYSIZE(CommandLine) - 1] = 0;
    Startup.lpDesktop = L"WinSta0\\Default";
    ok(CreateProcessAsUserW(Primary, Child, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process),
       "CreateProcessAsUserW in session %lu failed with %lu\n", Target, GetLastError());
    if (!Process.hProcess)
        goto Cleanup;

    for (Wait = 0; Wait < 100 && !(Reported = ReadAtomReport(Report, &ChildSession, &Station, &Found, &FindError, &Added, &AddError)); Wait++)
    {
        if (WaitForSingleObject(Process.hProcess, 100) == WAIT_OBJECT_0)
        {
            Reported = ReadAtomReport(Report, &ChildSession, &Station, &Found, &FindError, &Added, &AddError);
            break;
        }
    }
    ok(Reported, "the child in session %lu wrote no report\n", Target);
    if (Reported)
    {
        ok(ChildSession == Target, "the child ran in session %lu, not %lu\n", ChildSession, Target);
        ok(Station == 0, "the child in session %lu could not use WinSta0: %lu\n", ChildSession, Station);
        ok(Found == 0, "the child in session %lu found the global atom of session %lu\n", ChildSession, Own);
        ok(FindError == ERROR_FILE_NOT_FOUND, "the child's lookup failed with %lu, not as a missing atom\n", FindError);
        ok(Added == 1, "the child in session %lu could not add a global atom: %lu\n", ChildSession, AddError);
        SetLastError(0);
        ok(GlobalFindAtomW(ChildName) == 0, "session %lu found the global atom of session %lu\n", Own, ChildSession);
        ok(GetLastError() == ERROR_FILE_NOT_FOUND, "the parent's lookup failed with %lu, not as a missing atom\n",
           GetLastError());
    }

    SetEvent(Done);
    ok(WaitForSingleObject(Process.hProcess, 10000) == WAIT_OBJECT_0, "the child did not exit\n");
    GetExitCodeProcess(Process.hProcess, &Exit);
    ok(Exit == 0, "the child exited with %lu\n", Exit);
    if (Parent)
        GlobalDeleteAtom(Parent);

Cleanup:
    if (Process.hProcess)
    {
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    DeleteFileW(Report);
    if (Done)
        CloseHandle(Done);
    if (Primary)
        CloseHandle(Primary);
    if (Token)
        CloseHandle(Token);
}
