/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test that the sign-in screen of a remote session covers the size the client asked for
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <lm.h>
#include "rdpclient.h"

#define LOGON_MSG_BUMP_OPTIONS 0xFFFFFFFB
#define CONTENDER "rdpsize"
#define WIDTH 1280
#define HEIGHT 800
#define DEFAULT_WIDTH 1024
#define DEFAULT_HEIGHT 768
#define BOTTOM_MARGIN 100

static ULONG CountColors(const BYTE *Frame, UINT32 Left, UINT32 Top, UINT32 Right, UINT32 Bottom)
{
    const UINT32 *Pixels = (const UINT32 *)Frame;
    UINT32 First = Pixels[(SIZE_T)Top * WIDTH + Left] & 0x00FFFFFF, X, Y;
    ULONG Different = 0;
    for (Y = Top; Y < Bottom; Y++)
        for (X = Left; X < Right; X++)
            if ((Pixels[(SIZE_T)Y * WIDTH + X] & 0x00FFFFFF) != First)
                Different++;
    return Different;
}

START_TEST(LogonScreenSize)
{
    RDP_TEST_SETUP Setup;
    RDP_CLIENT Client;
    ULONG Inside, Beyond;

    if (!RdpTestStart(&Setup))
        return;
    if (RdpTestAddUser(L"" CONTENDER))
    {
        RdpClientStartSized(&Client, CONTENDER, WIDTH, HEIGHT);
        ok(RdpClientWaitConnected(&Client), "%s could not connect: 0x%08x\n", CONTENDER, Client.Error);
        if (Client.Alive && !RdpClientWaitNotify(&Client, LOGON_MSG_BUMP_OPTIONS, 60000))
        {
            skip("nobody is signed in at the console, so the sign-in screen is not kept\n");
        }
        else if (Client.Alive)
        {
            Sleep(5000);
            ok(RdpClientCopyFrame(&Client), "no frame of the sign-in screen\n");
            Inside = CountColors(Client.Frame, 0, 0, DEFAULT_WIDTH, HEIGHT - BOTTOM_MARGIN);
            Beyond = CountColors(Client.Frame, DEFAULT_WIDTH, 0, WIDTH, HEIGHT - BOTTOM_MARGIN);
            ok(Inside != 0, "the sign-in screen is one color\n");
            ok(Beyond != 0, "the sign-in screen does not reach past %ux%u: the strip to its right is one color 0x%06lx\n",
               DEFAULT_WIDTH, DEFAULT_HEIGHT, (ULONG)(((const UINT32 *)Client.Frame)[DEFAULT_WIDTH] & 0x00FFFFFF));
        }
        RdpClientStop(&Client);
    }
    NetUserDel(NULL, L"" CONTENDER);
    RdpTestEnd(&Setup);
}
