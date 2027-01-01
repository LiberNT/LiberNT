/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Completion state of ordinary and callback-based file transfers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static ULONG Calls;
static LPOVERLAPPED Completed;
static DWORD CompletionError, CompletionBytes;

static VOID
WINAPI
Complete(DWORD Error, DWORD Bytes, LPOVERLAPPED Request)
{
    ++Calls;
    Completed = Request;
    CompletionError = Error;
    CompletionBytes = Bytes;
}

static VOID
CheckRejectedTransfer(BOOL Write, BOOL Callback)
{
    OVERLAPPED Request = {0};
    DWORD Error, Count = 77;
    BYTE Byte = 0;
    BOOL Result;

    Request.Internal = 0x1357;
    Request.InternalHigh = 0x2468;
    SetLastError(0x5678);
    if (Callback)
        Result = Write ? WriteFileEx(INVALID_HANDLE_VALUE, &Byte, 1, &Request, Complete) :
                         ReadFileEx(INVALID_HANDLE_VALUE, &Byte, 1, &Request, Complete);
    else
        Result = Write ? WriteFile(INVALID_HANDLE_VALUE, &Byte, 1, &Count, &Request) :
                         ReadFile(INVALID_HANDLE_VALUE, &Byte, 1, &Count, &Request);
    Error = GetLastError();
    ok_eq_bool(Result, FALSE);
    ok_eq_ulong(Error, ERROR_INVALID_HANDLE);
    ok_eq_ulong(Count, Callback ? 77 : 0);
    ok_eq_ulongptr(Request.Internal, Callback ? 0x1357 : STATUS_PENDING);
    ok_eq_ulongptr(Request.InternalHigh, 0x2468);
    ok_eq_ulong(Calls, 0);
}

static VOID
CheckCompletion(HANDLE File, BOOL Write)
{
    OVERLAPPED Request = {0};
    DWORD Wait;
    BOOL Result;
    BYTE Byte = Write ? 0x5a : 0;

    Calls = 0;
    Completed = NULL;
    Request.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(Request.hEvent != NULL, "Event creation failed\n");
    if (!Request.hEvent)
        return;

    Result = Write ? WriteFileEx(File, &Byte, 1, &Request, Complete) :
                     ReadFileEx(File, &Byte, 1, &Request, Complete);
    ok(Result, "File transfer failed with %lu\n", GetLastError());
    if (Result)
    {
        ok_eq_ulong(Calls, 0);
        do
        {
            Wait = WaitForSingleObjectEx(Request.hEvent, INFINITE, TRUE);
        } while (Wait == WAIT_IO_COMPLETION && !Calls);
        ok_eq_ulong(Wait, WAIT_IO_COMPLETION);
        ok_eq_ulong(Calls, 1);
        ok_eq_pointer(Completed, &Request);
        ok_eq_ulong(CompletionError, ERROR_SUCCESS);
        ok_eq_ulong(CompletionBytes, 1);
        ok_eq_ulongptr(Request.Internal, STATUS_SUCCESS);
        ok_eq_ulongptr(Request.InternalHigh, 1);
        ok_eq_ulong(WaitForSingleObject(Request.hEvent, 0), WAIT_TIMEOUT);
        ok_eq_hex(Byte, 0x5a);
    }
    CloseHandle(Request.hEvent);
}

static VOID
CheckSegmentTransfer(BOOL Write, BOOL Reserved)
{
    FILE_SEGMENT_ELEMENT Segments[2] = {0};
    OVERLAPPED Request = {0};
    SYSTEM_INFO Info;
    DWORD Error, Value = 9;
    LPDWORD Argument = Reserved ? &Value : NULL;
    BOOL Result;

    GetSystemInfo(&Info);
    Segments[0].Buffer = PtrToPtr64(VirtualAlloc(NULL, Info.dwPageSize, MEM_COMMIT, PAGE_READWRITE));
    ok(Segments[0].Buffer != NULL, "Cannot allocate page\n");
    if (!Segments[0].Buffer)
        return;

    Request.Internal = 0x1357;
    Request.InternalHigh = 0x2468;
    Result = Write ? WriteFileGather(INVALID_HANDLE_VALUE, Segments, Info.dwPageSize, Argument, &Request) :
                     ReadFileScatter(INVALID_HANDLE_VALUE, Segments, Info.dwPageSize, Argument, &Request);
    Error = GetLastError();
    ok_eq_bool(Result, FALSE);
    ok_eq_ulong(Error, Reserved ? ERROR_INVALID_PARAMETER : ERROR_INVALID_HANDLE);
    ok_eq_ulong(Value, 9);
    ok_eq_ulongptr(Request.Internal, Reserved ? 0x1357 : STATUS_PENDING);
    ok_eq_ulongptr(Request.InternalHigh, 0x2468);
    VirtualFree(Ptr64ToPtr(Segments[0].Buffer), 0, MEM_RELEASE);
}

static VOID
CheckPartialMessage(BOOL WithRequest)
{
    OVERLAPPED Request = {0};
    DWORD Count, Mode = PIPE_READMODE_MESSAGE, Total;
    HANDLE Server, Client;
    CHAR Name[64], Data[8];
    BOOL Result;

    StringCbPrintfA(Name, sizeof(Name), "\\\\.\\pipe\\FileTransfer%lu", GetCurrentProcessId());
    Server = CreateNamedPipeA(Name, PIPE_ACCESS_OUTBOUND, PIPE_TYPE_MESSAGE, 1, 64, 64, 0, NULL);
    ok(Server != INVALID_HANDLE_VALUE, "Cannot create the pipe, error %lu\n", GetLastError());
    if (Server == INVALID_HANDLE_VALUE)
        return;
    Client = CreateFileA(Name, GENERIC_READ | FILE_WRITE_ATTRIBUTES, 0, NULL, OPEN_EXISTING,
                         WithRequest ? FILE_FLAG_OVERLAPPED : 0, NULL);
    ok(Client != INVALID_HANDLE_VALUE, "Cannot open the pipe, error %lu\n", GetLastError());
    if (Client != INVALID_HANDLE_VALUE)
    {
        ok(SetNamedPipeHandleState(Client, &Mode, NULL, NULL), "Cannot select messages, error %lu\n", GetLastError());
        ok(WriteFile(Server, "message", 7, &Total, NULL), "Cannot write, error %lu\n", GetLastError());

        Count = 77;
        Request.InternalHigh = 0x2468;
        SetLastError(0x5678);
        Result = ReadFile(Client, Data, 3, &Count, WithRequest ? &Request : NULL);
        ok_eq_ulong(GetLastError(), ERROR_MORE_DATA);
        ok_eq_bool(Result, FALSE);
        ok_eq_ulong(Count, WithRequest ? 0 : 3);
        if (WithRequest)
        {
            ok_eq_ulong((ULONG)Request.Internal, STATUS_BUFFER_OVERFLOW);
            ok_eq_ulongptr(Request.InternalHigh, 3);
            Result = GetOverlappedResult(Client, &Request, &Total, FALSE);
            ok_eq_ulong(GetLastError(), ERROR_MORE_DATA);
            ok_eq_bool(Result, FALSE);
            ok_eq_ulong(Total, 3);
        }

        Count = 77;
        Result = ReadFile(Client, Data, sizeof(Data), &Count, WithRequest ? &Request : NULL);
        ok_eq_bool(Result, TRUE);
        ok_eq_ulong(Count, 4);
        CloseHandle(Client);
    }
    CloseHandle(Server);
}

START_TEST(FileTransfer)
{
    CHAR Path[MAX_PATH];
    HANDLE File;

    Calls = 0;
    CheckRejectedTransfer(FALSE, FALSE);
    CheckRejectedTransfer(TRUE, FALSE);
    CheckRejectedTransfer(FALSE, TRUE);
    CheckRejectedTransfer(TRUE, TRUE);
    CheckSegmentTransfer(FALSE, FALSE);
    CheckSegmentTransfer(TRUE, FALSE);
    CheckSegmentTransfer(FALSE, TRUE);
    CheckSegmentTransfer(TRUE, TRUE);
    CheckPartialMessage(FALSE);
    CheckPartialMessage(TRUE);

    if (!GetTempFileNameA(".", "xfr", 0, Path))
    {
        ok(FALSE, "Cannot create test path, error %lu\n", GetLastError());
        return;
    }
    File = CreateFileA(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    ok(File != INVALID_HANDLE_VALUE, "Cannot open file, error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        CheckCompletion(File, TRUE);
        CheckCompletion(File, FALSE);
        CloseHandle(File);
    }
    ok(DeleteFileA(Path), "Cannot delete test file, error %lu\n", GetLastError());
}
