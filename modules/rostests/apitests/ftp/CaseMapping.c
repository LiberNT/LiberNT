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

static INT WaitReadable(SOCKET Socket, DWORD Milliseconds)
{
    fd_set ReadSet;
    struct timeval Timeout;
    INT Result;

    FD_ZERO(&ReadSet);
    FD_SET(Socket, &ReadSet);
    Timeout.tv_sec = (LONG)(Milliseconds / 1000);
    Timeout.tv_usec = (LONG)((Milliseconds % 1000) * 1000);
    Result = select(0, &ReadSet, NULL, NULL, &Timeout);
    if (Result == SOCKET_ERROR)
        return -1;
    return Result > 0 ? 1 : 0;
}

static BOOL SendAll(SOCKET Socket, PCSTR Data, SIZE_T Length)
{
    SIZE_T Sent = 0;

    while (Sent < Length)
    {
        INT Done = send(Socket, Data + Sent, (INT)(Length - Sent), 0);
        if (Done <= 0)
            return FALSE;
        Sent += Done;
    }
    return TRUE;
}

static BOOL SendControl(SOCKET Socket, PCSTR Text)
{
    return SendAll(Socket, Text, strlen(Text));
}

static INT ReceiveLine(SOCKET Socket, PSTR Buffer, SIZE_T Size)
{
    SIZE_T Length = 0;

    if (!Size)
        return -1;

    for (;;)
    {
        CHAR Ch;
        INT Ready = WaitReadable(Socket, 250);
        INT Done;

        if (Ready == 0)
            return 0;
        if (Ready < 0)
            return -1;

        Done = recv(Socket, &Ch, 1, 0);
        if (Done == 0)
            return -1;
        if (Done == SOCKET_ERROR)
            return -1;

        if (Ch == '\n')
        {
            if (Length && Buffer[Length - 1] == '\r')
                Length--;
            Buffer[Length] = '\0';
            return 1;
        }
        if (Length + 1 < Size)
            Buffer[Length++] = Ch;
    }
}

static SOCKET CreateLoopbackListener(PUSHORT Port)
{
    SOCKET Listener;
    UINT Attempt;
    DWORD Base = 20000 + (GetCurrentProcessId() % 1000);

    for (Attempt = 0; Attempt < 1000; Attempt++)
    {
        struct sockaddr_in Address;
        INT Length;
        USHORT Candidate = (USHORT)(Base + Attempt);

        Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (Listener == INVALID_SOCKET)
            return INVALID_SOCKET;

        ZeroMemory(&Address, sizeof(Address));
        Address.sin_family = AF_INET;
        Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        Address.sin_port = htons(Candidate);
        if (bind(Listener, (struct sockaddr *)&Address, sizeof(Address)) != SOCKET_ERROR &&
            listen(Listener, 4) != SOCKET_ERROR)
        {
            Length = sizeof(Address);
            if (getsockname(Listener, (struct sockaddr *)&Address, &Length) != SOCKET_ERROR)
            {
                *Port = ntohs(Address.sin_port);
                return Listener;
            }
        }
        closesocket(Listener);
    }
    return INVALID_SOCKET;
}

static BOOL SendTransferPayload(FAKE_FTP_SERVER *Server, SOCKET Control,
                                BOOL PassiveMode, struct sockaddr_in *ActiveAddress)
{
    SOCKET Data = INVALID_SOCKET;
    BOOL Success = FALSE;

    if (!SendControl(Control, "150 Opening data connection\r\n"))
        return FALSE;

    if (PassiveMode)
    {
        if (WaitReadable(Server->DataListen, 5000) != 1)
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
        Success = SendAll(Data, FTP_PAYLOAD, sizeof(FTP_PAYLOAD) - 1);
        shutdown(Data, SD_SEND);
        closesocket(Data);
    }

    if (Success && SendControl(Control, "226 Transfer complete\r\n"))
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
        INT Ready = WaitReadable(Server->ControlListen, 200);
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

    if (!SendControl(Control, "220 Fake FTP service ready\r\n"))
        goto out;

    while ((LONG)(Deadline - GetTickCount()) > 0)
    {
        INT LineStatus = ReceiveLine(Control, Line, sizeof(Line));
        if (LineStatus == 0)
            continue;
        if (LineStatus < 0)
            break;

        if (!_strnicmp(Line, "USER ", 5))
        {
            if (!SendControl(Control, "331 Password required\r\n"))
                break;
        }
        else if (!_strnicmp(Line, "PASS ", 5))
        {
            if (!SendControl(Control, "230 User logged in\r\n"))
                break;
        }
        else if (!_strnicmp(Line, "SYST", 4))
        {
            if (!SendControl(Control, "215 UNIX Type: L8\r\n"))
                break;
        }
        else if (!_strnicmp(Line, "PASV", 4))
        {
            CHAR Response[128];
            Server->PasvCount++;
            PassiveMode = TRUE;
            sprintf(Response, "227 Entering Passive Mode (127,0,0,1,%u,%u)\r\n",
                    (UINT)Server->DataPort / 256, (UINT)Server->DataPort % 256);
            if (!SendControl(Control, Response))
                break;
        }
        else if (!_strnicmp(Line, "PORT ", 5))
        {
            Server->PortCount++;
            PassiveMode = FALSE;
            if (!ParsePortCommand(Line, &ActiveAddress) ||
                !SendControl(Control, "200 PORT command successful\r\n"))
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
            if (SendControl(Control, "221 Goodbye\r\n"))
            {
                Server->SawQuit = TRUE;
                Success = TRUE;
            }
            break;
        }
        else
        {
            if (!SendControl(Control, "200 Command okay\r\n"))
                break;
        }
    }

out:
    closesocket(Control);
    return Success || Server->TransferCount != 0;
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
        sprintf(Path, "%slntftp%lu%u", TempPath, GetCurrentProcessId(), Attempt);
        if (lstrlenA(Path) + 1 < (INT)PathSize && CreateDirectoryA(Path, NULL))
            return TRUE;
    }
    return FALSE;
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
    BOOL Started = FALSE;
    BOOL ServerOk = FALSE;
    BOOL FileOk = FALSE;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData) != 0)
    {
        ok(FALSE, "WSAStartup failed\n");
        return;
    }

    ZeroMemory(&Server, sizeof(Server));
    Server.ControlListen = CreateLoopbackListener(&Server.ControlPort);
    Server.DataListen = CreateLoopbackListener(&Server.DataPort);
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
    sprintf(LocalPath, "%s\\%s", WorkDirectory, FTP_LOCAL_NAME);
    DeleteFileA(LocalPath);

    Started = StartFtpChild(Input, strlen(Input), WorkDirectory, &Child);
    ok(Started, "failed to start ftp.exe for case mapping\n");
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

        DeleteFileA(LocalPath);
        RemoveDirectoryA(WorkDirectory);
    }

out:
    if (Server.ControlListen != INVALID_SOCKET)
        closesocket(Server.ControlListen);
    if (Server.DataListen != INVALID_SOCKET)
        closesocket(Server.DataListen);
    WSACleanup();
}
