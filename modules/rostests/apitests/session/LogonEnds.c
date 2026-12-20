/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a session stops naming its user once the user signs out
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <wtsapi32.h>
#include <ntsecapi.h>

static BOOL
LogonExists(PLUID Luid)
{
    PSECURITY_LOGON_SESSION_DATA Data = NULL;

    if (LsaGetLogonSessionData(Luid, &Data) != 0 || !Data)
        return FALSE;
    LsaFreeReturnBuffer(Data);
    return TRUE;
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

/* Runs outside the console session; the harness signs the console user out while the test waits */
START_TEST(LogonEnds)
{
    TOKEN_STATISTICS Statistics;
    HANDLE Token;
    DWORD Console, Own, Length, Wait;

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
    ok(GetTokenInformation(Token, TokenStatistics, &Statistics, sizeof(Statistics), &Length),
       "GetTokenInformation failed with error %lu\n", GetLastError());
    CloseHandle(Token);
    ok(LogonExists(&Statistics.AuthenticationId), "the logon session %lx:%lx of the console user is not known\n",
       Statistics.AuthenticationId.HighPart, Statistics.AuthenticationId.LowPart);
    ok(SessionHasUser(Console), "the console session %lu has no user\n", Console);

    trace("sign the user of session %lu out\n", Console);
    for (Wait = 0; Wait < 3000 && WTSQueryUserToken(Console, &Token); Wait++)
    {
        CloseHandle(Token);
        Sleep(100);
    }
    ok(Wait < 3000, "the user of session %lu did not sign out\n", Console);
    for (Wait = 0; Wait < 300 && SessionHasUser(Console); Wait++)
        Sleep(100);
    ok(!SessionHasUser(Console), "session %lu still names a user\n", Console);
}
