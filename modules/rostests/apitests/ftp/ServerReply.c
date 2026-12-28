/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Black-box tests of ftp.exe with unusual server replies
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FtpTest.h"

#define FTP_TIMEOUT_MS 20000

typedef enum _REPLY_KIND
{
    ReplyComplete,
    ReplyReset,
} REPLY_KIND;

static UINT ServeReplies(SOCKET Listen, PCSTR Reply, SIZE_T Length, REPLY_KIND Kind)
{
    CHAR Line[FTP_SERVER_LINE_CHARS];
    struct linger Linger = { 1, 0 };
    DWORD Deadline = GetTickCount() + FTP_TIMEOUT_MS;
    SOCKET Control;
    UINT Commands = 0;

    if (FtpTestWaitReadable(Listen, FTP_TIMEOUT_MS) != 1)
        return 0;
    Control = accept(Listen, NULL, NULL);
    if (Control == INVALID_SOCKET)
        return 0;

    FtpTestSendControl(Control, "220 ready\r\n");
    while ((LONG)(Deadline - GetTickCount()) > 0)
    {
        INT Status = FtpTestReceiveLine(Control, Line, sizeof(Line));

        if (Status < 0)
            break;
        if (Status == 0)
            continue;
        if (!_stricmp(Line, "first"))
        {
            if (!FtpTestSendAll(Control, Reply, Length))
                break;
            if (Kind == ReplyReset)
            {
                setsockopt(Control, SOL_SOCKET, SO_LINGER, (const char *)&Linger, sizeof(Linger));
                break;
            }
            Commands |= 1;
        }
        else if (!_stricmp(Line, "second"))
        {
            Commands |= 2;
            FtpTestSendControl(Control, "200 second done\r\n");
        }
        else if (!_strnicmp(Line, "QUIT", 4))
        {
            Commands |= 4;
            FtpTestSendControl(Control, "221 bye\r\n");
            break;
        }
        else
        {
            FtpTestSendControl(Control, "331 name\r\n");
        }
    }
    closesocket(Control);
    return Commands;
}

static void CheckReply(PCSTR Name, PCSTR Reply, SIZE_T Length, REPLY_KIND Kind, UINT Expected)
{
    static FTP_CHILD_RESULT Result;
    FTP_CHILD Child;
    CHAR Input[128];
    SOCKET Listen;
    USHORT Port = 0;
    UINT Commands;

    Listen = FtpTestCreateLoopbackListener(&Port);
    ok(Listen != INVALID_SOCKET, "%s: no listener\n", Name);
    if (Listen == INVALID_SOCKET)
        return;

    sprintf(Input, "open 127.0.0.1 %u\nquote first\nquote second\nquit\n", Port);
    if (!StartFtpChild(Input, strlen(Input), NULL, &Child))
    {
        ok(FALSE, "%s: failed to start ftp.exe\n", Name);
        closesocket(Listen);
        return;
    }
    Commands = ServeReplies(Listen, Reply, Length, Kind);
    FinishFtpChild(&Child, FTP_TIMEOUT_MS, &Result);
    closesocket(Listen);

    ok(!Result.TimedOut, "%s: ftp.exe did not end\n", Name);
    ok(Result.ExitCode == 0, "%s: exit code 0x%lx\n", Name, Result.ExitCode);
    ok(Commands == Expected, "%s: commands 0x%x, expected 0x%x\n", Name, Commands, Expected);
}

static void CheckPassiveReply(PCSTR Name, SIZE_T Digits)
{
    PSTR Reply = malloc(Digits + 32);
    SIZE_T Length;

    ok(Reply != NULL, "%s: no memory\n", Name);
    if (!Reply)
        return;
    Length = sprintf(Reply, "227 Entering Passive Mode (");
    memset(Reply + Length, '7', Digits);
    Length += Digits;
    memcpy(Reply + Length, ")\r\n", 3);
    Length += 3;
    CheckReply(Name, Reply, Length, ReplyComplete, 7);
    free(Reply);
}

START_TEST(ServerReply)
{
    static const char Partial[] = "200 part";
    WSADATA WsaData;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData))
    {
        skip("WSAStartup failed\n");
        return;
    }
    CheckPassiveReply("ordinary passive reply", 16);
    CheckPassiveReply("200 digit passive reply", 200);
    CheckPassiveReply("256 KB passive reply", 256 * 1024);
    CheckReply("connection reset inside a reply", Partial, sizeof(Partial) - 1, ReplyReset, 0);
    WSACleanup();
}
