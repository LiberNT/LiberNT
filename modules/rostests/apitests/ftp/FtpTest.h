/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared helpers for black-box ftp.exe tests
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#ifndef FTP_APITEST_H
#define FTP_APITEST_H

#include <winsock2.h>

#define FTP_OUTPUT_LIMIT 65536
#define FTP_SERVER_RECORDED_LINES 32
#define FTP_SERVER_LINE_CHARS 512

typedef struct _FTP_CHILD
{
    PROCESS_INFORMATION Process;
    CHAR OutputPath[MAX_PATH];
    CHAR InputPath[MAX_PATH];
    BOOL Started;
} FTP_CHILD;

typedef struct _FTP_CHILD_RESULT
{
    DWORD WaitResult;
    DWORD ExitCode;
    BOOL TimedOut;
    DWORD OutputLength;
    CHAR Output[FTP_OUTPUT_LIMIT];
} FTP_CHILD_RESULT;

typedef struct _FTP_RECORDED_SERVER
{
    UINT LineCount;
    UINT StoredLineCount;
    CHAR Lines[FTP_SERVER_RECORDED_LINES][FTP_SERVER_LINE_CHARS];
    BOOL SawQuit;
    BOOL ControlClosed;
} FTP_RECORDED_SERVER;

INT FtpTestWaitReadable(SOCKET Socket, DWORD Milliseconds);
BOOL FtpTestSendAll(SOCKET Socket, PCSTR Data, SIZE_T Length);
BOOL FtpTestSendControl(SOCKET Socket, PCSTR Text);
INT FtpTestReceiveLine(SOCKET Socket, PSTR Buffer, SIZE_T Size);
SOCKET FtpTestCreateLoopbackListener(PUSHORT Port);
BOOL FtpTestRunRecordingServer(SOCKET ControlListen, DWORD TimeoutMs,
                               FTP_RECORDED_SERVER *Server);

BOOL FindFtpExe(PSTR Path, DWORD PathSize);
BOOL StartFtpChild(PCSTR Input, SIZE_T InputLength, PCSTR WorkDirectory,
                   FTP_CHILD *Child);
VOID FinishFtpChild(FTP_CHILD *Child, DWORD TimeoutMs,
                    FTP_CHILD_RESULT *Result);
BOOL RunFtpChild(PCSTR Input, SIZE_T InputLength, PCSTR WorkDirectory,
                 DWORD TimeoutMs, FTP_CHILD_RESULT *Result);

#endif
