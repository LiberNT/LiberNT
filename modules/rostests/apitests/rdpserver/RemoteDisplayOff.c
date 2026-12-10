/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a remote session keeps updating its client after the console display idles out
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <winreg.h>
#include <powrprof.h>
#include <lm.h>
#include "rdpclient.h"

#define USER "rdpdisplay"
#define WIDTH 1024
#define HEIGHT 768
#define DISPLAY_TIMEOUT 60
#define FRAME_SIZE ((SIZE_T)WIDTH * HEIGHT * 4)

/* GUID_VIDEO_SUBGROUP and GUID_VIDEO_POWERDOWN_TIMEOUT of winnt.h */
static const GUID VideoSubgroup = {0x7516b95f, 0xf776, 0x4464, {0x8c, 0x53, 0x06, 0x16, 0x7f, 0x40, 0xcc, 0x99}};
static const GUID VideoTimeout = {0x3c0bc021, 0xc8a8, 0x4e07, {0xa9, 0x73, 0x6b, 0x14, 0xcb, 0xcb, 0x2b, 0x7e}};

typedef BOOL (WINAPI *QUERY_USER_TOKEN)(ULONG, PHANDLE);

/* Needs SYSTEM outside the console session and nobody signed in at the console; the remote taskbar clock changes each minute */
START_TEST(RemoteDisplayOff)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    GUID *Scheme = NULL;
    DWORD Original = 0, Own, Console, Start;
    QUERY_USER_TOKEN QueryUserToken;
    HANDLE Token;
    BYTE *Before;
    BOOL Updated = FALSE;

    Console = WTSGetActiveConsoleSessionId();
    if (!ProcessIdToSessionId(GetCurrentProcessId(), &Own) || Own == Console)
    {
        skip("The test runs in the console session %lu\n", Console);
        return;
    }
    QueryUserToken = (QUERY_USER_TOKEN)(void *)GetProcAddress(LoadLibraryW(L"wtsapi32.dll"), "WTSQueryUserToken");
    ok(QueryUserToken != NULL, "wtsapi32.dll has no WTSQueryUserToken\n");
    if (!QueryUserToken)
        return;
    for (Start = GetTickCount(); GetTickCount() - Start < 120000 && QueryUserToken(Console, &Token); Sleep(1000))
    {
        CloseHandle(Token);
        Console = WTSGetActiveConsoleSessionId();
    }
    if (QueryUserToken(Console, &Token))
    {
        CloseHandle(Token);
        skip("Somebody is signed in at the console session %lu\n", Console);
        return;
    }
    if (PowerGetActiveScheme(NULL, &Scheme) != ERROR_SUCCESS ||
        PowerReadACValueIndex(NULL, Scheme, &VideoSubgroup, &VideoTimeout, &Original) != ERROR_SUCCESS)
    {
        skip("The display timeout cannot be read\n");
        if (Scheme)
            LocalFree(Scheme);
        return;
    }
    if (!RdpTestStart(&Setup))
    {
        LocalFree(Scheme);
        return;
    }
    if (RdpTestAddUser(L"" USER))
    {
        RdpClientStartSized(&Client, USER, WIDTH, HEIGHT);
        ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", USER, Client.Error);
        if (Client.Alive)
        {
            Sleep(30000);
            ok(PowerWriteACValueIndex(NULL, Scheme, &VideoSubgroup, &VideoTimeout, DISPLAY_TIMEOUT) == ERROR_SUCCESS &&
               PowerSetActiveScheme(NULL, Scheme) == ERROR_SUCCESS, "the display timeout cannot be set\n");
            Sleep((DISPLAY_TIMEOUT + 30) * 1000);
            Before = HeapAlloc(GetProcessHeap(), 0, FRAME_SIZE);
            ok(Before != NULL, "Cannot keep a frame\n");
            if (Before && RdpClientCopyFrame(&Client))
            {
                CopyMemory(Before, Client.Frame, FRAME_SIZE);
                for (Start = GetTickCount(); GetTickCount() - Start < 75000 && !Updated && Client.Alive;)
                    Updated = RdpClientCopyFrame(&Client) && memcmp(Before, Client.Frame, FRAME_SIZE) != 0;
            }
            if (Before)
                HeapFree(GetProcessHeap(), 0, Before);
            ok(Updated, "the screen of %s did not change within 75 s after the console display idled out\n", USER);
            ok(Client.Alive, "%s was disconnected: 0x%08x\n", USER, Client.Error);
        }
        RdpClientStop(&Client);
    }
    PowerWriteACValueIndex(NULL, Scheme, &VideoSubgroup, &VideoTimeout, Original);
    PowerSetActiveScheme(NULL, Scheme);
    LocalFree(Scheme);
    NetUserDel(NULL, L"" USER);
    RdpTestEnd(&Setup);
}
