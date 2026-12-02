/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test zero-length reads on message-mode pipes
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#include "precomp.h"

static BOOL
ReadPipeOverlapped(_In_ HANDLE Pipe,
                   _Out_opt_ PVOID Buffer,
                   _In_ DWORD BufferSize,
                   _Out_ PDWORD BytesRead,
                   _Out_ PDWORD Error)
{
    OVERLAPPED Overlapped;
    BOOL Success;
    DWORD WaitResult;

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Overlapped.hEvent == NULL)
    {
        *Error = GetLastError();
        return FALSE;
    }

    *BytesRead = 0xdeadbeef;
    Success = ReadFile(Pipe, Buffer, BufferSize, BytesRead, &Overlapped);
    *Error = GetLastError();
    if (!Success && *Error == ERROR_IO_PENDING)
    {
        WaitResult = WaitForSingleObject(Overlapped.hEvent, 5000);
        ok_int(WaitResult, WAIT_OBJECT_0);
        if (WaitResult == WAIT_OBJECT_0)
        {
            Success = GetOverlappedResult(Pipe, &Overlapped, BytesRead, FALSE);
            *Error = GetLastError();
        }
    }

    CloseHandle(Overlapped.hEvent);
    return Success;
}

static BOOL
ConnectPipe(_In_ PCWSTR PipeName,
            _In_ DWORD PipeType,
            _In_ DWORD ReadMode,
            _Out_ PHANDLE ServerHandle,
            _Out_ PHANDLE ClientHandle)
{
    HANDLE Server;
    HANDLE Client;

    *ServerHandle = INVALID_HANDLE_VALUE;
    *ClientHandle = INVALID_HANDLE_VALUE;

    Server = CreateNamedPipeW(PipeName,
                              PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
                              PipeType | ReadMode | PIPE_WAIT,
                              1,
                              4096,
                              4096,
                              0,
                              NULL);
    ok(Server != INVALID_HANDLE_VALUE, "CreateNamedPipeW failed with %lu\n", GetLastError());
    if (Server == INVALID_HANDLE_VALUE)
        return FALSE;

    Client = CreateFileW(PipeName,
                         GENERIC_READ | GENERIC_WRITE,
                         0,
                         NULL,
                         OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL,
                         NULL);
    ok(Client != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (Client == INVALID_HANDLE_VALUE)
    {
        CloseHandle(Server);
        return FALSE;
    }

    *ServerHandle = Server;
    *ClientHandle = Client;
    return TRUE;
}

static VOID
TestMessagePipe(_In_ PCWSTR PipeName)
{
    static const CHAR Message[] = "abcdef";
    CHAR Buffer[32];
    HANDLE Server;
    HANDLE Client;
    DWORD Bytes;
    DWORD Error;
    BOOL Success;

    if (!ConnectPipe(PipeName, PIPE_TYPE_MESSAGE, PIPE_READMODE_MESSAGE, &Server, &Client))
        return;

    Success = WriteFile(Client, Message, sizeof(Message) - 1, &Bytes, NULL);
    ok(Success, "WriteFile nonempty failed with %lu\n", GetLastError());
    ok_int(Bytes, sizeof(Message) - 1);

    Success = ReadPipeOverlapped(Server, NULL, 0, &Bytes, &Error);
    ok(!Success, "zero-length read of a nonempty message succeeded\n");
    ok_int(Error, ERROR_MORE_DATA);
    ok_int(Bytes, 0);

    Success = ReadPipeOverlapped(Server, Buffer, sizeof(Buffer), &Bytes, &Error);
    ok(Success, "draining the nonempty message failed with %lu\n", Error);
    ok_int(Bytes, sizeof(Message) - 1);
    ok(memcmp(Buffer, Message, sizeof(Message) - 1) == 0, "message contents changed\n");

    Success = WriteFile(Client, "", 0, &Bytes, NULL);
    ok(Success, "WriteFile empty message failed with %lu\n", GetLastError());
    ok_int(Bytes, 0);

    Success = ReadPipeOverlapped(Server, NULL, 0, &Bytes, &Error);
    ok(Success, "zero-length read of an empty message failed with %lu\n", Error);
    ok_int(Bytes, 0);

    CloseHandle(Client);
    CloseHandle(Server);
}

static VOID
TestBytePipe(_In_ PCWSTR PipeName)
{
    static const CHAR Message[] = "xyz";
    CHAR Buffer[32];
    HANDLE Server;
    HANDLE Client;
    DWORD Bytes;
    DWORD Error;
    BOOL Success;

    if (!ConnectPipe(PipeName, PIPE_TYPE_BYTE, PIPE_READMODE_BYTE, &Server, &Client))
        return;

    Success = WriteFile(Client, Message, sizeof(Message) - 1, &Bytes, NULL);
    ok(Success, "byte WriteFile failed with %lu\n", GetLastError());

    Success = ReadPipeOverlapped(Server, NULL, 0, &Bytes, &Error);
    ok(Success, "zero-length byte-pipe read failed with %lu\n", Error);
    ok_int(Bytes, 0);

    Success = ReadPipeOverlapped(Server, Buffer, sizeof(Buffer), &Bytes, &Error);
    ok(Success, "byte-pipe drain failed with %lu\n", Error);
    ok_int(Bytes, sizeof(Message) - 1);
    ok(memcmp(Buffer, Message, sizeof(Message) - 1) == 0, "byte-pipe contents changed\n");

    CloseHandle(Client);
    CloseHandle(Server);
}

START_TEST(PipeZeroLengthRead)
{
    WCHAR PipeName[128];

    StringCchPrintfW(PipeName, ARRAYSIZE(PipeName), L"\\\\.\\pipe\\PipeZeroLengthRead_%lu", GetCurrentProcessId());
    TestMessagePipe(PipeName);
    TestBytePipe(PipeName);
}
