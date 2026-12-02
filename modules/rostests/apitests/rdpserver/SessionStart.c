/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that session management keeps answering while a client's session starts
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <lm.h>
#include <wtsapi32.h>
#include "rdpclient.h"

#define USER "rdpstart"
#define MISSING_SESSION 999

typedef BOOL (WINAPI *DISCONNECT_SESSION)(HANDLE, DWORD, BOOL);

/* winpr links WTS functions of its own, so the system's come from wtsapi32.dll */
START_TEST(SessionStart)
{
    DISCONNECT_SESSION DisconnectSession;
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    DWORD Start, Took, Longest = 0, Probes = 0, Error = 0;
    BOOL Result = TRUE;

    DisconnectSession = (DISCONNECT_SESSION)(void *)GetProcAddress(LoadLibraryW(L"wtsapi32.dll"),
                                                                   "WTSDisconnectSession");
    ok(DisconnectSession != NULL, "wtsapi32.dll has no WTSDisconnectSession\n");
    if (!DisconnectSession || !RdpTestStart(&Setup))
        return;
    if (RdpTestAddUser(L"" USER))
    {
        RdpClientStart(&Client, USER, NULL);
        for (Start = GetTickCount(); GetTickCount() - Start < 15000; Probes++)
        {
            Took = GetTickCount();
            SetLastError(0xdeadbeef);
            Result = DisconnectSession(WTS_CURRENT_SERVER_HANDLE, MISSING_SESSION, TRUE);
            Error = GetLastError();
            Took = GetTickCount() - Took;
            if (Took > Longest)
                Longest = Took;
            Sleep(100);
        }
        trace("%lu probes, the longest took %lu ms\n", Probes, Longest);
        ok(Longest < 2000, "disconnecting a session waited %lu ms while a session started\n", Longest);
        ok(!Result, "disconnecting session %u succeeded\n", MISSING_SESSION);
        ok(Error == ERROR_FILE_NOT_FOUND, "disconnecting session %u failed with %lu\n", MISSING_SESSION,
           Error);
        ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", USER, Client.Error);
        RdpClientStop(&Client);
    }
    NetUserDel(NULL, L"" USER);
    RdpTestEnd(&Setup);
}
