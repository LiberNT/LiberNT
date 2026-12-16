/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Process and output-capture helpers for black-box ftp.exe tests
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#include <stdio.h>
#include <string.h>

#include "FtpTest.h"

INT FtpTestWaitReadable(SOCKET Socket, DWORD Milliseconds)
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

BOOL FtpTestSendAll(SOCKET Socket, PCSTR Data, SIZE_T Length)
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

BOOL FtpTestSendControl(SOCKET Socket, PCSTR Text)
{
    return FtpTestSendAll(Socket, Text, strlen(Text));
}

INT FtpTestReceiveLine(SOCKET Socket, PSTR Buffer, SIZE_T Size)
{
    SIZE_T Length = 0;

    if (!Size)
        return -1;

    for (;;)
    {
        CHAR Ch;
        INT Ready = FtpTestWaitReadable(Socket, 250);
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

SOCKET FtpTestCreateLoopbackListener(PUSHORT Port)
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

BOOL FtpTestRunRecordingServer(SOCKET ControlListen, DWORD TimeoutMs,
                               FTP_RECORDED_SERVER *Server)
{
    SOCKET Control = INVALID_SOCKET;
    DWORD Deadline = GetTickCount() + TimeoutMs;
    BOOL Success = FALSE;
    CHAR Line[FTP_SERVER_LINE_CHARS];

    ZeroMemory(Server, sizeof(*Server));
    while ((LONG)(Deadline - GetTickCount()) > 0)
    {
        INT Ready = FtpTestWaitReadable(ControlListen, 200);
        if (Ready < 0)
            return FALSE;
        if (Ready == 1)
        {
            Control = accept(ControlListen, NULL, NULL);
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
        {
            Server->ControlClosed = TRUE;
            Success = TRUE;
            break;
        }

        Server->LineCount++;
        if (Server->StoredLineCount < FTP_SERVER_RECORDED_LINES)
        {
            lstrcpynA(Server->Lines[Server->StoredLineCount], Line,
                      FTP_SERVER_LINE_CHARS);
            Server->StoredLineCount++;
        }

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
        else if (!_strnicmp(Line, "DELE ", 5))
        {
            if (!FtpTestSendControl(Control, "250 Delete command successful\r\n"))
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
    return Success;
}

static BOOL FileExistsA(PCSTR Path)
{
    DWORD Attributes = GetFileAttributesA(Path);
    return Attributes != INVALID_FILE_ATTRIBUTES &&
           !(Attributes & FILE_ATTRIBUTE_DIRECTORY);
}

BOOL FindFtpExe(PSTR Path, DWORD PathSize)
{
    PSTR Slash;
    DWORD Length;

    Length = GetModuleFileNameA(NULL, Path, PathSize);
    if (Length && Length < PathSize)
    {
        Slash = strrchr(Path, '\\');
        if (Slash)
        {
            lstrcpyA(Slash + 1, "ftp.exe");
            if (FileExistsA(Path))
                return TRUE;
        }
    }

    Length = GetSystemDirectoryA(Path, PathSize);
    if (!Length || Length + 8 >= PathSize)
        return FALSE;
    lstrcatA(Path, "\\ftp.exe");
    return FileExistsA(Path);
}

static HANDLE OpenChildOutputFile(PSTR Path)
{
    CHAR TempPath[MAX_PATH];
    SECURITY_ATTRIBUTES Security;
    DWORD Length;

    Length = GetTempPathA(MAX_PATH, TempPath);
    if (!Length || Length >= MAX_PATH)
        return INVALID_HANDLE_VALUE;
    if (!GetTempFileNameA(TempPath, "fto", 0, Path))
        return INVALID_HANDLE_VALUE;

    Security.nLength = sizeof(Security);
    Security.lpSecurityDescriptor = NULL;
    Security.bInheritHandle = TRUE;
    return CreateFileA(Path, GENERIC_WRITE, 0, &Security, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL, NULL);
}

static HANDLE CreateChildInputFile(PCSTR Input, SIZE_T InputLength, PSTR Path)
{
    CHAR TempPath[MAX_PATH];
    SECURITY_ATTRIBUTES Security;
    HANDLE InputFile;
    SIZE_T Written = 0;
    DWORD Length;

    Length = GetTempPathA(MAX_PATH, TempPath);
    if (!Length || Length >= MAX_PATH)
        return INVALID_HANDLE_VALUE;
    if (!GetTempFileNameA(TempPath, "fti", 0, Path))
        return INVALID_HANDLE_VALUE;

    Security.nLength = sizeof(Security);
    Security.lpSecurityDescriptor = NULL;
    Security.bInheritHandle = TRUE;
    InputFile = CreateFileA(Path, GENERIC_READ | GENERIC_WRITE, 0, &Security,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (InputFile == INVALID_HANDLE_VALUE)
        return INVALID_HANDLE_VALUE;

    while (Written < InputLength)
    {
        DWORD Chunk = InputLength - Written > 65536 ? 65536 : (DWORD)(InputLength - Written);
        DWORD Done = 0;

        if (!WriteFile(InputFile, Input + Written, Chunk, &Done, NULL) || !Done)
        {
            CloseHandle(InputFile);
            return INVALID_HANDLE_VALUE;
        }
        Written += Done;
    }

    if (SetFilePointer(InputFile, 0, NULL, FILE_BEGIN) == INVALID_SET_FILE_POINTER)
    {
        CloseHandle(InputFile);
        return INVALID_HANDLE_VALUE;
    }
    return InputFile;
}

BOOL StartFtpChild(PCSTR Input, SIZE_T InputLength, PCSTR WorkDirectory,
                   FTP_CHILD *Child)
{
    STARTUPINFOA StartupInfo;
    HANDLE InputFile = INVALID_HANDLE_VALUE;
    HANDLE OutputFile = INVALID_HANDLE_VALUE;
    CHAR FtpPath[MAX_PATH];
    CHAR CommandLine[2 * MAX_PATH];
    BOOL Success = FALSE;

    ZeroMemory(Child, sizeof(*Child));
    if (!FindFtpExe(FtpPath, ARRAYSIZE(FtpPath)))
        return FALSE;

    InputFile = CreateChildInputFile(Input, InputLength, Child->InputPath);
    if (InputFile == INVALID_HANDLE_VALUE)
    {
        DeleteFileA(Child->InputPath);
        return FALSE;
    }

    OutputFile = OpenChildOutputFile(Child->OutputPath);
    if (OutputFile == INVALID_HANDLE_VALUE)
        goto cleanup;

    ZeroMemory(&StartupInfo, sizeof(StartupInfo));
    StartupInfo.cb = sizeof(StartupInfo);
    StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    StartupInfo.hStdInput = InputFile;
    StartupInfo.hStdOutput = OutputFile;
    StartupInfo.hStdError = OutputFile;

    sprintf(CommandLine, "\"%s\" -i -n", FtpPath);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, CREATE_NO_WINDOW,
                        NULL, WorkDirectory, &StartupInfo, &Child->Process))
    {
        goto cleanup;
    }
    Child->Started = TRUE;
    Success = TRUE;

cleanup:
    if (InputFile != INVALID_HANDLE_VALUE)
        CloseHandle(InputFile);
    if (OutputFile != INVALID_HANDLE_VALUE)
        CloseHandle(OutputFile);
    if (!Success)
    {
        DeleteFileA(Child->InputPath);
        if (Child->OutputPath[0])
            DeleteFileA(Child->OutputPath);
        if (Child->Started)
        {
            TerminateProcess(Child->Process.hProcess, 1);
            CloseHandle(Child->Process.hThread);
            CloseHandle(Child->Process.hProcess);
            Child->Started = FALSE;
        }
    }
    return Success;
}

VOID FinishFtpChild(FTP_CHILD *Child, DWORD TimeoutMs,
                    FTP_CHILD_RESULT *Result)
{
    HANDLE OutputFile;
    DWORD Available;

    ZeroMemory(Result, sizeof(*Result));
    if (!Child->Started)
    {
        Result->WaitResult = WAIT_FAILED;
        return;
    }

    Result->WaitResult = WaitForSingleObject(Child->Process.hProcess, TimeoutMs);
    if (Result->WaitResult == WAIT_TIMEOUT)
    {
        Result->TimedOut = TRUE;
        TerminateProcess(Child->Process.hProcess, 1);
        WaitForSingleObject(Child->Process.hProcess, 5000);
    }
    GetExitCodeProcess(Child->Process.hProcess, &Result->ExitCode);

    OutputFile = CreateFileA(Child->OutputPath, GENERIC_READ, FILE_SHARE_READ,
                             NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (OutputFile != INVALID_HANDLE_VALUE)
    {
        DWORD Done = 0;
        Available = FTP_OUTPUT_LIMIT - 1;
        if (ReadFile(OutputFile, Result->Output, Available, &Done, NULL))
            Result->OutputLength = Done;
        Result->Output[Result->OutputLength] = '\0';
        CloseHandle(OutputFile);
    }
    DeleteFileA(Child->OutputPath);
    DeleteFileA(Child->InputPath);

    CloseHandle(Child->Process.hThread);
    CloseHandle(Child->Process.hProcess);
    Child->Started = FALSE;
}

BOOL RunFtpChild(PCSTR Input, SIZE_T InputLength, PCSTR WorkDirectory,
                 DWORD TimeoutMs, FTP_CHILD_RESULT *Result)
{
    FTP_CHILD Child;

    if (!StartFtpChild(Input, InputLength, WorkDirectory, &Child))
    {
        ZeroMemory(Result, sizeof(*Result));
        Result->WaitResult = WAIT_FAILED;
        return FALSE;
    }
    FinishFtpChild(&Child, TimeoutMs, Result);
    return TRUE;
}
