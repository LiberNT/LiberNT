/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a session keeps its user's token while none of the user's processes run
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <wtsapi32.h>
#include <tlhelp32.h>
#include <winreg.h>

#define WINLOGON_KEY L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Winlogon"

static BOOL
LogonOf(HANDLE Token, PLUID Luid)
{
    TOKEN_STATISTICS Statistics;
    DWORD Length;

    if (!GetTokenInformation(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Length))
        return FALSE;
    *Luid = Statistics.AuthenticationId;
    return TRUE;
}

static ULONG
EndUserProcesses(DWORD Session, PLUID Luid)
{
    PROCESSENTRY32W Entry = { sizeof(Entry) };
    HANDLE Snapshot, Process, Token;
    DWORD Owner;
    ULONG Ended = 0;
    LUID Logon;
    BOOL More;

    Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Snapshot == INVALID_HANDLE_VALUE)
        return 0;
    for (More = Process32FirstW(Snapshot, &Entry); More; More = Process32NextW(Snapshot, &Entry))
    {
        if (!ProcessIdToSessionId(Entry.th32ProcessID, &Owner) || Owner != Session)
            continue;
        Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE,
                              Entry.th32ProcessID);
        if (!Process)
            continue;
        if (OpenProcessToken(Process, TOKEN_QUERY, &Token))
        {
            if (LogonOf(Token, &Logon) && Logon.LowPart == Luid->LowPart && Logon.HighPart == Luid->HighPart &&
                TerminateProcess(Process, 1))
            {
                WaitForSingleObject(Process, 5000);
                trace("ended %ls (%lu)\n", Entry.szExeFile, Entry.th32ProcessID);
                Ended++;
            }
            CloseHandle(Token);
        }
        CloseHandle(Process);
    }
    CloseHandle(Snapshot);
    return Ended;
}

static BOOL
SessionHasUser(DWORD Session)
{
    WCHAR *Name;
    DWORD Size;
    BOOL Found;

    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, Session, WTSUserName, &Name, &Size))
        return FALSE;
    Found = Name[0] != 0;
    WTSFreeMemory(Name);
    return Found;
}

/* Runs as SYSTEM outside the console session, which must have a signed-in user; it ends that user's processes */
START_TEST(UserTokenHeld)
{
    DWORD Console, Own, Restart = 0, Size = sizeof(Restart), Type, Zero = 0, Round;
    BOOL HadRestart;
    HANDLE Token;
    LUID Before, After;
    HKEY Key;

    Console = WTSGetActiveConsoleSessionId();
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &Own) || Own == Console)
    {
        skip("The test runs in the console session %lu\n", Console);
        return;
    }
    if (!WTSQueryUserToken(Console, &Token))
    {
        skip("Nobody is signed in at the console session %lu (error %lu)\n", Console, GetLastError());
        return;
    }
    ok(LogonOf(Token, &Before), "GetTokenInformation failed with error %lu\n", GetLastError());
    CloseHandle(Token);

    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, WINLOGON_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key))
    {
        ok(FALSE, "cannot open the Winlogon key\n");
        return;
    }
    HadRestart = !RegQueryValueExW(Key, L"AutoRestartShell", NULL, &Type, (BYTE *)&Restart, &Size) && Type == REG_DWORD;
    RegSetValueExW(Key, L"AutoRestartShell", 0, REG_DWORD, (BYTE *)&Zero, sizeof(Zero));

    for (Round = 0; Round < 10 && EndUserProcesses(Console, &Before); Round++)
        Sleep(500);
    ok(Round < 10, "the user's processes kept coming back\n");

    Token = NULL;
    SetLastError(0xdeadbeef);
    ok(WTSQueryUserToken(Console, &Token), "WTSQueryUserToken(%lu) failed with error %lu\n", Console, GetLastError());
    if (Token)
    {
        ok(LogonOf(Token, &After) && After.LowPart == Before.LowPart && After.HighPart == Before.HighPart,
           "the token belongs to logon session %lx:%lx, not %lx:%lx\n", After.HighPart, After.LowPart,
           Before.HighPart, Before.LowPart);
        CloseHandle(Token);
    }
    ok(SessionHasUser(Console), "the console session %lu has no user\n", Console);

    if (HadRestart)
        RegSetValueExW(Key, L"AutoRestartShell", 0, REG_DWORD, (BYTE *)&Restart, sizeof(Restart));
    else
        RegDeleteValueW(Key, L"AutoRestartShell");
    RegCloseKey(Key);
}
