/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Black-box confirmation-input tests for ftp.exe
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "FtpTest.h"

#define FTP_TIMEOUT_MS 10000
#define INPUT_CAPACITY 4096
#define EXACT_RESPONSE_CHARS (BUFSIZ - 1)
#define OVERLONG_RESPONSE_CHARS (BUFSIZ + 128)

static SIZE_T AppendText(PSTR Input, SIZE_T Pos, PCSTR Text)
{
    SIZE_T Length = strlen(Text);
    memcpy(Input + Pos, Text, Length);
    return Pos + Length;
}

static SIZE_T AppendNegativeResponse(PSTR Input, SIZE_T Pos, SIZE_T ResponseChars)
{
    Input[Pos++] = 'n';
    Input[Pos++] = 'o';
    memset(Input + Pos, ' ', ResponseChars - 2);
    Pos += ResponseChars - 2;
    Input[Pos++] = '\n';
    return Pos;
}

static SIZE_T BeginInput(PSTR Input, USHORT Port)
{
    return (SIZE_T)sprintf(Input, "prompt\nglob\nopen 127.0.0.1 %u\n", Port);
}

static PSTR BuildPromptResponsesInput(USHORT Port, PSIZE_T InputLength)
{
    PSTR Input = malloc(INPUT_CAPACITY);
    SIZE_T Pos;

    if (!Input)
        return NULL;

    Pos = BeginInput(Input, Port);
    Pos = AppendText(Input, Pos, "mdelete blank\n");
    Input[Pos++] = '\n';
    Pos = AppendText(Input, Pos, "mdelete exactfit\n");
    Pos = AppendNegativeResponse(Input, Pos, EXACT_RESPONSE_CHARS);
    Pos = AppendText(Input, Pos, "mdelete overlong\n");
    Pos = AppendNegativeResponse(Input, Pos, OVERLONG_RESPONSE_CHARS);
    Pos = AppendText(Input, Pos, "quote nextcmd\nquit\n");
    *InputLength = Pos;
    return Input;
}

static PSTR BuildEofInput(USHORT Port, PSIZE_T InputLength)
{
    PSTR Input = malloc(INPUT_CAPACITY);
    SIZE_T Pos;

    if (!Input)
        return NULL;

    Pos = BeginInput(Input, Port);
    Pos = AppendText(Input, Pos, "mdelete eofvictim\n");
    *InputLength = Pos;
    return Input;
}

static PSTR BuildFinalYesInput(USHORT Port, PSIZE_T InputLength)
{
    PSTR Input = malloc(INPUT_CAPACITY);
    SIZE_T Pos;

    if (!Input)
        return NULL;

    Pos = BeginInput(Input, Port);
    Pos = AppendText(Input, Pos, "mdelete finalyes\ny");
    *InputLength = Pos;
    return Input;
}

static UINT CountCommand(FTP_RECORDED_SERVER *Server, PCSTR Command)
{
    UINT Count = 0;
    UINT Index;

    for (Index = 0; Index < Server->StoredLineCount; Index++)
    {
        if (!strcmp(Server->Lines[Index], Command))
            Count++;
    }
    return Count;
}

static BOOL RunDeleteScenario(SOCKET Listen, PCSTR Input, SIZE_T InputLength,
                              PCSTR TestName, FTP_RECORDED_SERVER *Server,
                              FTP_CHILD_RESULT *Result)
{
    FTP_CHILD Child;
    BOOL ServerOk = FALSE;
    BOOL Started;

    Started = StartFtpChild(Input, InputLength, NULL, &Child);
    ok(Started, "%s: failed to start ftp.exe\n", TestName);
    if (Started)
    {
        ServerOk = FtpTestRunRecordingServer(Listen, FTP_TIMEOUT_MS, Server);
        FinishFtpChild(&Child, FTP_TIMEOUT_MS, Result);

        ok(ServerOk, "%s: recording FTP server did not complete\n", TestName);
        ok(!Result->TimedOut, "%s: ftp.exe timed out\n", TestName);
        ok(Result->ExitCode == 0, "%s: exit code 0x%lx\n",
           TestName, Result->ExitCode);
    }
    closesocket(Listen);
    return Started && ServerOk && !Result->TimedOut && Result->ExitCode == 0;
}

static void CheckPromptResponses(void)
{
    FTP_RECORDED_SERVER Server;
    FTP_CHILD_RESULT Result;
    SOCKET Listen;
    USHORT Port = 0;
    PSTR Input;
    SIZE_T InputLength = 0;
    UINT BlankDeles;
    UINT ExactDeles;
    UINT OverlongDeles;
    UINT NextCommands;

    ZeroMemory(&Server, sizeof(Server));
    ZeroMemory(&Result, sizeof(Result));
    Listen = FtpTestCreateLoopbackListener(&Port);
    ok(Listen != INVALID_SOCKET, "prompts: failed to create control listener\n");
    if (Listen == INVALID_SOCKET)
        return;

    Input = BuildPromptResponsesInput(Port, &InputLength);
    ok(Input != NULL, "prompts: failed to allocate input\n");
    if (Input)
    {
        RunDeleteScenario(Listen, Input, InputLength, "prompts", &Server, &Result);
        free(Input);
    }
    else
    {
        closesocket(Listen);
    }

    BlankDeles = CountCommand(&Server, "DELE blank");
    ExactDeles = CountCommand(&Server, "DELE exactfit");
    OverlongDeles = CountCommand(&Server, "DELE overlong");
    NextCommands = CountCommand(&Server, "nextcmd");

    ok(BlankDeles == 1, "prompts: blank reply DELE count %u\n", BlankDeles);
    ok(ExactDeles == 0, "prompts: exact-fit negative DELE count %u\n", ExactDeles);
    ok(OverlongDeles == 0, "prompts: overlong negative DELE count %u\n", OverlongDeles);
    ok(NextCommands == 1, "prompts: next command count %u\n", NextCommands);
}

static void CheckEofCannotDelete(void)
{
    FTP_RECORDED_SERVER Server;
    FTP_CHILD_RESULT Result;
    SOCKET Listen;
    USHORT Port = 0;
    PSTR Input;
    SIZE_T InputLength = 0;
    UINT EofDeles;

    ZeroMemory(&Server, sizeof(Server));
    ZeroMemory(&Result, sizeof(Result));
    Listen = FtpTestCreateLoopbackListener(&Port);
    ok(Listen != INVALID_SOCKET, "eof: failed to create control listener\n");
    if (Listen == INVALID_SOCKET)
        return;

    Input = BuildEofInput(Port, &InputLength);
    ok(Input != NULL, "eof: failed to allocate input\n");
    if (Input)
    {
        RunDeleteScenario(Listen, Input, InputLength, "eof", &Server, &Result);
        free(Input);
    }
    else
    {
        closesocket(Listen);
    }

    EofDeles = CountCommand(&Server, "DELE eofvictim");
    ok(EofDeles == 0, "eof: DELE count %u\n", EofDeles);
}

static void CheckFinalYesStillDeletes(void)
{
    FTP_RECORDED_SERVER Server;
    FTP_CHILD_RESULT Result;
    SOCKET Listen;
    USHORT Port = 0;
    PSTR Input;
    SIZE_T InputLength = 0;
    UINT FinalDeles;

    ZeroMemory(&Server, sizeof(Server));
    ZeroMemory(&Result, sizeof(Result));
    Listen = FtpTestCreateLoopbackListener(&Port);
    ok(Listen != INVALID_SOCKET, "final-yes: failed to create control listener\n");
    if (Listen == INVALID_SOCKET)
        return;

    Input = BuildFinalYesInput(Port, &InputLength);
    ok(Input != NULL, "final-yes: failed to allocate input\n");
    if (Input)
    {
        RunDeleteScenario(Listen, Input, InputLength, "final-yes", &Server, &Result);
        free(Input);
    }
    else
    {
        closesocket(Listen);
    }

    FinalDeles = CountCommand(&Server, "DELE finalyes");
    ok(FinalDeles == 1, "final-yes: DELE count %u\n", FinalDeles);
}

START_TEST(Confirmation)
{
    WSADATA WsaData;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData) != 0)
    {
        ok(FALSE, "WSAStartup failed\n");
        return;
    }

    CheckPromptResponses();
    CheckEofCannotDelete();
    CheckFinalYesStillDeletes();
    WSACleanup();
}
