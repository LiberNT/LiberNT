/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Black-box case-mapping transfer test for ftp.exe
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <winsock2.h>

#include <stdio.h>
#include <string.h>

#include "FtpTest.h"

#define FTP_TIMEOUT_MS 10000
#define FTP_PAYLOAD "case-test\n"
#define FTP_REMOTE_NAME "UPPERCASE.NAME"
#define FTP_LOCAL_NAME "uppercase.name"

typedef struct _FAKE_FTP_SERVER
{
    SOCKET ControlListen;
    SOCKET DataListen;
    USHORT ControlPort;
    USHORT DataPort;
    UINT PasvCount;
    UINT PortCount;
    UINT RetrCount;
    UINT TransferCount;
    BOOL SawQuit;
} FAKE_FTP_SERVER;

static BOOL SendTransferPayload(FAKE_FTP_SERVER *Server, SOCKET Control,
                                BOOL PassiveMode, struct sockaddr_in *ActiveAddress)
{
    SOCKET Data = INVALID_SOCKET;
    BOOL Success = FALSE;

    if (!FtpTestSendControl(Control, "150 Opening data connection\r\n"))
        return FALSE;

    if (PassiveMode)
    {
        if (FtpTestWaitReadable(Server->DataListen, 5000) != 1)
            return FALSE;
        Data = accept(Server->DataListen, NULL, NULL);
    }
    else
    {
        Data = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (Data != INVALID_SOCKET &&
            connect(Data, (struct sockaddr *)ActiveAddress, sizeof(*ActiveAddress)) == SOCKET_ERROR)
        {
            closesocket(Data);
            Data = INVALID_SOCKET;
        }
    }

    if (Data != INVALID_SOCKET)
    {
        Success = FtpTestSendAll(Data, FTP_PAYLOAD, sizeof(FTP_PAYLOAD) - 1);
        shutdown(Data, SD_SEND);
        closesocket(Data);
    }

    if (Success && FtpTestSendControl(Control, "226 Transfer complete\r\n"))
        Server->TransferCount++;
    else
        Success = FALSE;

    return Success;
}

static BOOL ParsePortCommand(PCSTR Line, struct sockaddr_in *Address)
{
    UINT a0, a1, a2, a3, p0, p1;
    UCHAR *AddressBytes;
    UCHAR *PortBytes;

    if (sscanf(Line + 4, "%u,%u,%u,%u,%u,%u", &a0, &a1, &a2, &a3, &p0, &p1) != 6)
        return FALSE;

    ZeroMemory(Address, sizeof(*Address));
    Address->sin_family = AF_INET;
    AddressBytes = (UCHAR *)&Address->sin_addr.s_addr;
    AddressBytes[0] = (UCHAR)a0;
    AddressBytes[1] = (UCHAR)a1;
    AddressBytes[2] = (UCHAR)a2;
    AddressBytes[3] = (UCHAR)a3;
    PortBytes = (UCHAR *)&Address->sin_port;
    PortBytes[0] = (UCHAR)p0;
    PortBytes[1] = (UCHAR)p1;
    return TRUE;
}

static BOOL RunFakeFtpServer(FAKE_FTP_SERVER *Server)
{
    SOCKET Control = INVALID_SOCKET;
    DWORD Deadline = GetTickCount() + FTP_TIMEOUT_MS;
    BOOL Success = FALSE;
    BOOL PassiveMode = FALSE;
    struct sockaddr_in ActiveAddress;
    CHAR Line[512];

    ZeroMemory(&ActiveAddress, sizeof(ActiveAddress));

    while ((LONG)(Deadline - GetTickCount()) > 0)
    {
        INT Ready = FtpTestWaitReadable(Server->ControlListen, 200);
        if (Ready < 0)
            return FALSE;
        if (Ready == 1)
        {
            Control = accept(Server->ControlListen, NULL, NULL);
            break;
        }
    }
    if (Control == INVALID_SOCKET)
        return FALSE;

    if (!FtpTestSendControl(Control, "220 Fake FTP service ready\r\n"))
        goto out;

    while ((LONG)(Deadline - GetTickCount()) > 0)
    {
        INT LineStatus = FtpTestReceiveLine(Control, Line, sizeof(Line));
        if (LineStatus == 0)
            continue;
        if (LineStatus < 0)
            break;

        if (!_strnicmp(Line, "USER ", 5))
        {
            if (!FtpTestSendControl(Control, "331 Password required\r\n"))
                break;
        }
        else if (!_strnicmp(Line, "PASS ", 5))
        {
            if (!FtpTestSendControl(Control, "230 User logged in\r\n"))
                break;
        }
        else if (!_strnicmp(Line, "SYST", 4))
        {
            if (!FtpTestSendControl(Control, "215 UNIX Type: L8\r\n"))
                break;
        }
        else if (!_strnicmp(Line, "PASV", 4))
        {
            CHAR Response[128];
            Server->PasvCount++;
            PassiveMode = TRUE;
            sprintf(Response, "227 Entering Passive Mode (127,0,0,1,%u,%u)\r\n",
                    (UINT)Server->DataPort / 256, (UINT)Server->DataPort % 256);
            if (!FtpTestSendControl(Control, Response))
                break;
        }
        else if (!_strnicmp(Line, "PORT ", 5))
        {
            Server->PortCount++;
            PassiveMode = FALSE;
            if (!ParsePortCommand(Line, &ActiveAddress) ||
                !FtpTestSendControl(Control, "200 PORT command successful\r\n"))
                break;
        }
        else if (!_strnicmp(Line, "RETR ", 5))
        {
            Server->RetrCount++;
            if (!SendTransferPayload(Server, Control, PassiveMode, &ActiveAddress))
                break;
        }
        else if (!_strnicmp(Line, "QUIT", 4))
        {
            if (FtpTestSendControl(Control, "221 Goodbye\r\n"))
            {
                Server->SawQuit = TRUE;
                Success = TRUE;
            }
            break;
        }
        else
        {
            if (!FtpTestSendControl(Control, "200 Command okay\r\n"))
                break;
        }
    }

out:
    closesocket(Control);
    return Success || Server->TransferCount != 0;
}

static BOOL FormatPath(PSTR Path, DWORD PathSize, PCSTR Format, ...)
{
    va_list Args;
    INT Length;

    va_start(Args, Format);
    Length = _vsnprintf(Path, PathSize, Format, Args);
    va_end(Args);
    if (Length >= 0 && (DWORD)Length < PathSize)
        return TRUE;
    if (PathSize)
        Path[0] = ANSI_NULL;
    return FALSE;
}

static BOOL CreateWorkDirectory(PSTR Path, DWORD PathSize)
{
    CHAR TempPath[MAX_PATH];
    DWORD Length;
    UINT Attempt;

    Length = GetTempPathA(MAX_PATH, TempPath);
    if (!Length || Length >= MAX_PATH)
        return FALSE;

    for (Attempt = 0; Attempt < 100; Attempt++)
    {
        if (!FormatPath(Path, PathSize, "%slntftp%lu%u", TempPath, GetCurrentProcessId(), Attempt))
            return FALSE;
        if (CreateDirectoryA(Path, NULL))
            return TRUE;
    }
    return FALSE;
}

static VOID TestPathLimit(VOID)
{
    CHAR Directory[MAX_PATH + 1], Path[MAX_PATH + 16], TempPath[MAX_PATH];
    DWORD Length, NameLength = lstrlenA("\\" FTP_LOCAL_NAME);
    BOOL Fits;

    for (Length = MAX_PATH - 2; Length <= MAX_PATH + 1; Length++)
    {
        FillMemory(Directory, Length - NameLength, 'd');
        Directory[Length - NameLength] = ANSI_NULL;
        FillMemory(Path, sizeof(Path), '#');
        Fits = FormatPath(Path, MAX_PATH, "%s\\%s", Directory, FTP_LOCAL_NAME);
        ok(Fits == (Length < MAX_PATH), "a path of %lu characters: %d\n", Length, Fits);
        ok(lstrlenA(Path) == (Fits ? (INT)Length : 0), "a path of %lu characters became '%s'\n", Length, Path);
        ok(Path[MAX_PATH] == '#', "a path of %lu characters was written behind its buffer\n", Length);
    }

    Length = GetTempPathA(ARRAYSIZE(TempPath), TempPath);
    ok(Length != 0 && Length < ARRAYSIZE(TempPath), "GetTempPathA returned %lu\n", Length);
    if (!Length || Length >= ARRAYSIZE(TempPath))
        return;
    FillMemory(Path, sizeof(Path), '#');
    Fits = CreateWorkDirectory(Path, Length + 4);
    ok(!Fits, "the directory '%s' was created\n", Path);
    ok(Path[0] == ANSI_NULL, "the path is '%s'\n", Path);
    ok(Path[Length + 4] == '#', "the path was written behind its buffer\n");
    if (Fits)
        RemoveDirectoryA(Path);
}

START_TEST(CaseMapping)
{
    WSADATA WsaData;
    FAKE_FTP_SERVER Server;
    FTP_CHILD Child;
    FTP_CHILD_RESULT Result;
    CHAR WorkDirectory[MAX_PATH];
    CHAR Input[256];
    CHAR LocalPath[MAX_PATH];
    CHAR FileData[64];
    HANDLE File;
    DWORD BytesRead = 0;
    BOOL PathFits;
    BOOL Started = FALSE;
    BOOL ServerOk = FALSE;
    BOOL FileOk = FALSE;

    TestPathLimit();

    if (WSAStartup(MAKEWORD(2, 2), &WsaData) != 0)
    {
        ok(FALSE, "WSAStartup failed\n");
        return;
    }

    ZeroMemory(&Server, sizeof(Server));
    Server.ControlListen = FtpTestCreateLoopbackListener(&Server.ControlPort);
    Server.DataListen = FtpTestCreateLoopbackListener(&Server.DataPort);
    ok(Server.ControlListen != INVALID_SOCKET, "failed to create control listener\n");
    ok(Server.DataListen != INVALID_SOCKET, "failed to create data listener\n");
    if (Server.ControlListen == INVALID_SOCKET || Server.DataListen == INVALID_SOCKET ||
        !CreateWorkDirectory(WorkDirectory, ARRAYSIZE(WorkDirectory)))
    {
        ok(FALSE, "failed to initialize case-mapping test fixture\n");
        goto out;
    }

    sprintf(Input, "open 127.0.0.1 %u\ncase\nget %s\nquit\n",
            Server.ControlPort, FTP_REMOTE_NAME);
    PathFits = FormatPath(LocalPath, sizeof(LocalPath), "%s\\%s", WorkDirectory, FTP_LOCAL_NAME);
    ok(PathFits, "the path of the downloaded file is too long\n");
    if (PathFits)
    {
        DeleteFileA(LocalPath);
        Started = StartFtpChild(Input, strlen(Input), WorkDirectory, &Child);
        ok(Started, "failed to start ftp.exe for case mapping\n");
    }
    if (Started)
    {
        ServerOk = RunFakeFtpServer(&Server);
        FinishFtpChild(&Child, FTP_TIMEOUT_MS, &Result);

        if (!ServerOk || Result.ExitCode != 0)
            trace("ftp.exe output follows (length %lu):\n%s\n", Result.OutputLength, Result.Output);
        ok(ServerOk, "fake FTP server did not complete the scripted session\n");
        ok(Server.PasvCount + Server.PortCount == 1,
           "data connection setup count %u passive/%u port\n",
           Server.PasvCount, Server.PortCount);
        ok(Server.RetrCount == 1, "RETR count %u\n", Server.RetrCount);
        ok(Server.TransferCount == 1, "transfer count %u\n", Server.TransferCount);
        ok(!Result.TimedOut, "ftp.exe timed out during case mapping\n");
        ok(Result.ExitCode == 0, "ftp.exe exit code 0x%lx\n", Result.ExitCode);

        File = CreateFileA(LocalPath, GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
        if (File != INVALID_HANDLE_VALUE)
        {
            ZeroMemory(FileData, sizeof(FileData));
            if (ReadFile(File, FileData, sizeof(FileData) - 1, &BytesRead, NULL))
                FileOk = strcmp(FileData, FTP_PAYLOAD) == 0;
            CloseHandle(File);
        }
        ok(FileOk, "downloaded lowercase file content mismatch, bytes %lu\n", BytesRead);
    }
    if (PathFits)
        DeleteFileA(LocalPath);
    ok(RemoveDirectoryA(WorkDirectory), "the work directory was not removed, error %lu\n", GetLastError());

out:
    if (Server.ControlListen != INVALID_SOCKET)
        closesocket(Server.ControlListen);
    if (Server.DataListen != INVALID_SOCKET)
        closesocket(Server.DataListen);
    WSACleanup();
}
