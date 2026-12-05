/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the ANSI and Unicode forms of WTSConnectSession against sessions that cannot be connected
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <wtsapi32.h>

#define NO_PASSWORD    0
#define PASSWORD       1
#define EMPTY_PASSWORD 2

static void
Check(ULONG Session, ULONG Target, ULONG Password, DWORD Expected, PCSTR What)
{
    char PasswordA[] = "x", EmptyA[] = "";
    WCHAR PasswordW[] = L"x", EmptyW[] = L"";
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = WTSConnectSessionA(Session, Target,
                                Password == PASSWORD ? PasswordA : Password == EMPTY_PASSWORD ? EmptyA : NULL, TRUE);
    ok(!Result && GetLastError() == Expected, "%s, password %lu: WTSConnectSessionA returned %d with error %lu, expected %lu\n",
       What, Password, Result, GetLastError(), Expected);
    SetLastError(0xdeadbeef);
    Result = WTSConnectSessionW(Session, Target,
                                Password == PASSWORD ? PasswordW : Password == EMPTY_PASSWORD ? EmptyW : NULL, TRUE);
    ok(!Result && GetLastError() == Expected, "%s, password %lu: WTSConnectSessionW returned %d with error %lu, expected %lu\n",
       What, Password, Result, GetLastError(), Expected);
}

START_TEST(ConnectSession)
{
    DWORD Own;
    ULONG Password;

    ok(ProcessIdToSessionId(GetCurrentProcessId(), &Own), "ProcessIdToSessionId failed with error %lu\n", GetLastError());
    if (!Own)
    {
        skip("The test runs in session 0\n");
        return;
    }

    for (Password = NO_PASSWORD; Password <= EMPTY_PASSWORD; Password++)
    {
        Check(0x7fff, WTS_CURRENT_SESSION, Password, ERROR_FILE_NOT_FOUND, "a missing session");
        Check(Own, WTS_CURRENT_SESSION, Password,
              Password == NO_PASSWORD ? RPC_X_NULL_REF_POINTER : ERROR_CTX_WINSTATION_ACCESS_DENIED,
              "the own session to the current one");
        Check(Own, Own, Password,
              Password == NO_PASSWORD ? RPC_X_NULL_REF_POINTER : ERROR_CTX_WINSTATION_ACCESS_DENIED,
              "the own session to itself");
        Check(Own, 0x7fff, Password, Password == NO_PASSWORD ? RPC_X_NULL_REF_POINTER : ERROR_FILE_NOT_FOUND,
              "the own session to a missing one");
        Check(0, WTS_CURRENT_SESSION, Password, Password == NO_PASSWORD ? RPC_X_NULL_REF_POINTER : ERROR_ACCESS_DENIED,
              "session 0 to the current one");
    }
}
