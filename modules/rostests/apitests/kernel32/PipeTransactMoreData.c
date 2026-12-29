/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the byte count of a pipe transaction whose reply does not fit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define REPLY_SIZE 1000

static UCHAR s_Reply[REPLY_SIZE];

static DWORD WINAPI
ServerThread(_In_ PVOID Parameter)
{
    HANDLE Server = Parameter;
    CHAR Request[16];
    DWORD Bytes;
    BOOL Success;

    Success = ConnectNamedPipe(Server, NULL);
    ok(Success || GetLastError() == ERROR_PIPE_CONNECTED, "ConnectNamedPipe failed with %lu\n", GetLastError());
    Success = ReadFile(Server, Request, sizeof(Request), &Bytes, NULL);
    ok(Success, "reading the request failed with %lu\n", GetLastError());
    ok_int(Bytes, 4);
    Success = WriteFile(Server, s_Reply, sizeof(s_Reply), &Bytes, NULL);
    ok(Success, "writing the reply failed with %lu\n", GetLastError());
    return 0;
}

static HANDLE
StartServer(_In_ PCWSTR PipeName, _Out_ PHANDLE Thread)
{
    HANDLE Server;

    *Thread = NULL;
    Server = CreateNamedPipeW(PipeName,
                              PIPE_ACCESS_DUPLEX,
                              PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
                              1,
                              4096,
                              4096,
                              0,
                              NULL);
    ok(Server != INVALID_HANDLE_VALUE, "CreateNamedPipeW failed with %lu\n", GetLastError());
    if (Server == INVALID_HANDLE_VALUE)
        return Server;

    *Thread = CreateThread(NULL, 0, ServerThread, Server, 0, NULL);
    ok(*Thread != NULL, "CreateThread failed with %lu\n", GetLastError());
    if (*Thread == NULL)
    {
        CloseHandle(Server);
        return INVALID_HANDLE_VALUE;
    }
    return Server;
}

static VOID
TestTransact(_In_ PCWSTR PipeName, _In_ DWORD BufferSize)
{
    UCHAR Buffer[REPLY_SIZE];
    HANDLE Server, Client, Thread;
    DWORD Bytes = 0xdeadbeef, Mode = PIPE_READMODE_MESSAGE, Error;
    BOOL Success;

    Server = StartServer(PipeName, &Thread);
    if (Server == INVALID_HANDLE_VALUE)
        return;

    Client = CreateFileW(PipeName, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Client != INVALID_HANDLE_VALUE, "CreateFileW failed with %lu\n", GetLastError());
    if (Client == INVALID_HANDLE_VALUE)
        return;

    ok(SetNamedPipeHandleState(Client, &Mode, NULL, NULL), "SetNamedPipeHandleState failed with %lu\n", GetLastError());
    ZeroMemory(Buffer, sizeof(Buffer));
    SetLastError(0xdeadbeef);
    Success = TransactNamedPipe(Client, "ping", 4, Buffer, BufferSize, &Bytes, NULL);
    Error = GetLastError();
    ok_int(Success, BufferSize == REPLY_SIZE);
    if (!Success)
        ok_int(Error, ERROR_MORE_DATA);
    ok_int(Bytes, BufferSize);
    ok(!memcmp(Buffer, s_Reply, BufferSize), "the first %lu bytes differ\n", BufferSize);

    if (!Success && Error == ERROR_MORE_DATA)
    {
        Success = ReadFile(Client, Buffer + BufferSize, REPLY_SIZE - BufferSize, &Bytes, NULL);
        ok(Success, "reading the rest failed with %lu\n", GetLastError());
        ok_int(Bytes, REPLY_SIZE - BufferSize);
        ok(!memcmp(Buffer, s_Reply, sizeof(Buffer)), "the reply differs\n");
    }
    CloseHandle(Client);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Server);
}

static VOID
TestCall(_In_ PCWSTR PipeName, _In_ DWORD BufferSize)
{
    UCHAR Buffer[REPLY_SIZE];
    HANDLE Server, Thread;
    DWORD Bytes = 0xdeadbeef, Error;
    BOOL Success;

    Server = StartServer(PipeName, &Thread);
    if (Server == INVALID_HANDLE_VALUE)
        return;

    ZeroMemory(Buffer, sizeof(Buffer));
    SetLastError(0xdeadbeef);
    Success = CallNamedPipeW(PipeName, "ping", 4, Buffer, BufferSize, &Bytes, NMPWAIT_WAIT_FOREVER);
    Error = GetLastError();
    ok_int(Success, BufferSize == REPLY_SIZE);
    if (!Success)
        ok_int(Error, ERROR_MORE_DATA);
    ok_int(Bytes, BufferSize);
    ok(!memcmp(Buffer, s_Reply, BufferSize), "the first %lu bytes differ\n", BufferSize);

    if (!Success && Error != ERROR_MORE_DATA)
        return;

    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    CloseHandle(Server);
}

START_TEST(PipeTransactMoreData)
{
    WCHAR PipeName[64];
    ULONG i;

    for (i = 0; i < sizeof(s_Reply); i++)
        s_Reply[i] = (UCHAR)(i % 251 + 1);

    StringCchPrintfW(PipeName, _countof(PipeName), L"\\\\.\\pipe\\PipeTransactMoreData_%lu", GetCurrentProcessId());
    TestTransact(PipeName, REPLY_SIZE);
    TestTransact(PipeName, 600);
    TestTransact(PipeName, 1);
    TestCall(PipeName, REPLY_SIZE);
    TestCall(PipeName, 600);
}
