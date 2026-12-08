/*
 * PROJECT:         ReactOS api tests
 * LICENSE:         GPLv2+ - See COPYING in the top level directory
 * PURPOSE:         Test for OpenProcessToken access masks on a system process
 * PROGRAMMER:      LiberNT contributors
 *
 * Pins what a high-integrity administrator holding SeDebugPrivilege may do
 * with the token of a system process, as observed on Windows 11: query,
 * duplicate and impersonate access are granted, write access and
 * TOKEN_ALL_ACCESS are not.
 */

#include "precomp.h"
#include <tlhelp32.h>

static BOOL
EnableDebugPrivilege(void)
{
    HANDLE Token;
    LUID Luid;
    TOKEN_PRIVILEGES Privileges;
    BOOL Result;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &Token))
        return FALSE;

    if (!LookupPrivilegeValueA(NULL, "SeDebugPrivilege", &Luid))
    {
        CloseHandle(Token);
        return FALSE;
    }

    Privileges.PrivilegeCount = 1;
    Privileges.Privileges[0].Luid = Luid;
    Privileges.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    Result = AdjustTokenPrivileges(Token, FALSE, &Privileges, sizeof(Privileges), NULL, NULL);
    CloseHandle(Token);

    return Result && GetLastError() == ERROR_SUCCESS;
}

static DWORD
FindSystemProcess(const char *Name)
{
    HANDLE Snapshot;
    PROCESSENTRY32 Entry;
    DWORD Pid = 0;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;

    Entry.dwSize = sizeof(Entry);
    if (Process32First(Snapshot, &Entry))
    {
        do
        {
            if (!_stricmp(Entry.szExeFile, Name))
            {
                Pid = Entry.th32ProcessID;
                break;
            }
        } while (Process32Next(Snapshot, &Entry));
    }

    CloseHandle(Snapshot);
    return Pid;
}

static void
CheckMask(HANDLE Process, ACCESS_MASK Mask, BOOL ExpectSuccess)
{
    HANDLE Token = NULL;
    BOOL Result;
    DWORD Error;

    SetLastError(0xdeadbeef);
    Result = OpenProcessToken(Process, Mask, &Token);
    Error = GetLastError();

    if (ExpectSuccess)
    {
        ok(Result, "OpenProcessToken(0x%lx) on a system process failed with %lu\n", Mask, Error);
    }
    else
    {
        ok(!Result, "OpenProcessToken(0x%lx) on a system process unexpectedly succeeded\n", Mask);
        if (!Result)
            ok(Error == ERROR_ACCESS_DENIED, "OpenProcessToken(0x%lx) error is %lu, expected access denied\n",
               Mask, Error);
    }

    ok((Result && Token != NULL) || (!Result && Token == NULL),
       "OpenProcessToken(0x%lx) result and token handle are inconsistent\n", Mask);

    if (Result)
        CloseHandle(Token);
}

START_TEST(OpenSystemProcessToken)
{
    DWORD Pid;
    HANDLE Process;
    HANDLE Token, Duplicate;
    BYTE UserBuffer[256];
    DWORD ReturnLength;
    TOKEN_USER *UserInfo;

    if (!EnableDebugPrivilege())
    {
        skip("SeDebugPrivilege is not available, the test must run elevated as administrator\n");
        return;
    }

    Pid = FindSystemProcess("winlogon.exe");
    ok(Pid != 0, "winlogon.exe was not found in the process snapshot\n");
    if (Pid == 0)
        return;

    Process = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, Pid);
    ok(Process != NULL, "OpenProcess(PROCESS_QUERY_INFORMATION) on winlogon.exe failed with %lu\n",
       GetLastError());
    if (Process == NULL)
    {
        skip("Cannot open winlogon.exe, nothing more to test\n");
        return;
    }

    /* The access an administrator is granted on a system process token */
    CheckMask(Process, TOKEN_ASSIGN_PRIMARY, TRUE);
    CheckMask(Process, TOKEN_QUERY, TRUE);
    CheckMask(Process, TOKEN_DUPLICATE, TRUE);
    CheckMask(Process, TOKEN_IMPERSONATE, TRUE);
    CheckMask(Process, TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_DUPLICATE, TRUE);
    CheckMask(Process, TOKEN_QUERY_SOURCE, TRUE);
    CheckMask(Process, READ_CONTROL, TRUE);
    CheckMask(Process, TOKEN_READ, TRUE);

    /* The access an administrator is refused on a system process token */
    CheckMask(Process, TOKEN_WRITE, FALSE);
    CheckMask(Process, TOKEN_ALL_ACCESS, FALSE);

    /* The handle for the original failure: query, duplicate and impersonate together */
    SetLastError(0xdeadbeef);
    Token = NULL;
    ok(OpenProcessToken(Process, TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_DUPLICATE, &Token),
       "OpenProcessToken(query+impersonate+duplicate) failed with %lu\n", GetLastError());
    if (Token != NULL)
    {
        /* The token belongs to the system */
        ok(GetTokenInformation(Token, TokenUser, UserBuffer, sizeof(UserBuffer), &ReturnLength),
           "GetTokenInformation(TokenUser) failed with %lu\n", GetLastError());
        if (GetTokenInformation(Token, TokenUser, UserBuffer, sizeof(UserBuffer), &ReturnLength))
        {
            UserInfo = (TOKEN_USER *)UserBuffer;
            ok(IsWellKnownSid(UserInfo->User.Sid, WinLocalSystemSid),
               "winlogon.exe token user is not the local system\n");
        }

        /* Duplicating it as an impersonation token is the scenario the access exists for */
        Duplicate = NULL;
        ok(DuplicateTokenEx(Token, 0, NULL, SecurityImpersonation, TokenImpersonation, &Duplicate),
           "DuplicateTokenEx on a system process token failed with %lu\n", GetLastError());
        if (Duplicate != NULL)
            CloseHandle(Duplicate);

        CloseHandle(Token);
    }

    CloseHandle(Process);
}
