/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the TransmitFile extension function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ws2_32.h"
#include <mswsock.h>

#define FILE_LENGTH (200 * 1024 + 123)

typedef struct _RECEIVER
{
    SOCKET Socket;
    PUCHAR Buffer;
    ULONG Expected;
    ULONG Received;
    int LastResult;
} RECEIVER, *PRECEIVER;

static UCHAR FileData[FILE_LENGTH];
static int TransmitError;
static UCHAR Received[FILE_LENGTH + 64];
static CHAR Head[] = "head of the transfer";
static CHAR Tail[] = "and its tail";

static DWORD WINAPI
ReceiverThread(PVOID Parameter)
{
    PRECEIVER Receiver = Parameter;
    int Result;

    while (Receiver->Received < Receiver->Expected)
    {
        Result = recv(Receiver->Socket, (char *)Receiver->Buffer + Receiver->Received,
                      Receiver->Expected - Receiver->Received, 0);
        if (Result <= 0)
        {
            Receiver->LastResult = Result;
            return 0;
        }
        Receiver->Received += Result;
    }
    Receiver->LastResult = 1;
    return 0;
}

static HANDLE
StartReceiver(PRECEIVER Receiver, SOCKET Socket, ULONG Expected)
{
    HANDLE Thread;

    ZeroMemory(Receiver, sizeof(*Receiver));
    ZeroMemory(Received, sizeof(Received));
    Receiver->Socket = Socket;
    Receiver->Buffer = Received;
    Receiver->Expected = Expected;
    Thread = CreateThread(NULL, 0, ReceiverThread, Receiver, 0, NULL);
    ok(Thread != NULL, "CreateThread failed, error %lu\n", GetLastError());
    return Thread;
}

static BOOL
ConnectedPair(SOCKET *Client, SOCKET *Server)
{
    struct sockaddr_in Address;
    int Length = sizeof(Address);
    SOCKET Listener;

    *Client = *Server = INVALID_SOCKET;
    Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Listener != INVALID_SOCKET, "socket failed, error %d\n", WSAGetLastError());
    if (Listener == INVALID_SOCKET)
        return FALSE;

    ZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    ok(!bind(Listener, (struct sockaddr *)&Address, sizeof(Address)), "bind failed, error %d\n", WSAGetLastError());
    ok(!listen(Listener, 1), "listen failed, error %d\n", WSAGetLastError());
    ok(!getsockname(Listener, (struct sockaddr *)&Address, &Length), "getsockname failed, error %d\n", WSAGetLastError());

    *Client = WSASocketW(AF_INET, SOCK_STREAM, IPPROTO_TCP, NULL, 0, WSA_FLAG_OVERLAPPED);
    ok(*Client != INVALID_SOCKET, "WSASocket failed, error %d\n", WSAGetLastError());
    ok(!connect(*Client, (struct sockaddr *)&Address, sizeof(Address)), "connect failed, error %d\n", WSAGetLastError());
    *Server = accept(Listener, NULL, NULL);
    ok(*Server != INVALID_SOCKET, "accept failed, error %d\n", WSAGetLastError());
    closesocket(Listener);
    return *Client != INVALID_SOCKET && *Server != INVALID_SOCKET;
}

static LPFN_TRANSMITFILE
GetTransmitFile(SOCKET Socket)
{
    GUID TransmitFileGuid = WSAID_TRANSMITFILE;
    LPFN_TRANSMITFILE TransmitFile = NULL;
    DWORD Bytes = 0xdeadbeef;
    int Result;

    Result = WSAIoctl(Socket, SIO_GET_EXTENSION_FUNCTION_POINTER, &TransmitFileGuid, sizeof(TransmitFileGuid),
                      &TransmitFile, sizeof(TransmitFile), &Bytes, NULL, NULL);
    ok(Result == 0, "WSAIoctl returned %d, error %d\n", Result, WSAGetLastError());
    ok(TransmitFile != NULL, "TransmitFile pointer is NULL\n");
    ok(Bytes == sizeof(TransmitFile), "WSAIoctl returned %lu bytes\n", Bytes);
    return Result == 0 ? TransmitFile : NULL;
}

static HANDLE
CreateDataFile(VOID)
{
    CHAR Directory[MAX_PATH], Path[MAX_PATH];
    HANDLE File;
    DWORD Written = 0;
    ULONG i;

    for (i = 0; i < FILE_LENGTH; i++)
        FileData[i] = (UCHAR)(i * 7 + i / 251);

    GetTempPathA(sizeof(Directory), Directory);
    GetTempFileNameA(Directory, "tf", 0, Path);
    File = CreateFileA(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return NULL;
    ok(WriteFile(File, FileData, FILE_LENGTH, &Written, NULL), "WriteFile failed, error %lu\n", GetLastError());
    ok(Written == FILE_LENGTH, "Written %lu\n", Written);
    return File;
}

static VOID
TestErrors(LPFN_TRANSMITFILE TransmitFile, HANDLE File)
{
    SOCKET Socket;

    SetLastError(0xdeadbeef);
    ok(!TransmitFile(INVALID_SOCKET, File, 0, 0, NULL, NULL, 0), "TransmitFile succeeded\n");
    ok(WSAGetLastError() == WSAENOTSOCK, "Error %d\n", WSAGetLastError());

    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    SetLastError(0xdeadbeef);
    ok(!TransmitFile(Socket, NULL, 0, 0, NULL, NULL, TF_REUSE_SOCKET), "TransmitFile succeeded\n");
    ok(WSAGetLastError() == WSAENOTCONN, "Error %d\n", WSAGetLastError());
    closesocket(Socket);

    Socket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    SetLastError(0xdeadbeef);
    ok(!TransmitFile(Socket, NULL, 0, 0, NULL, NULL, 0), "TransmitFile succeeded\n");
    ok(WSAGetLastError() == WSAENOTCONN, "Error %d\n", WSAGetLastError());
    closesocket(Socket);
}

static VOID
TestBlocking(LPFN_TRANSMITFILE TransmitFile, HANDLE File)
{
    TRANSMIT_FILE_BUFFERS Buffers = { Head, sizeof(Head), Tail, sizeof(Tail) };
    const ULONG Expected = sizeof(Head) + FILE_LENGTH + sizeof(Tail);
    SOCKET Client, Server;
    RECEIVER Receiver;
    HANDLE Thread;
    DWORD Position;
    BOOL Result;

    if (!ConnectedPair(&Client, &Server))
        return;

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    Thread = StartReceiver(&Receiver, Server, Expected);
    Result = TransmitFile(Client, File, 0, 0, NULL, &Buffers, 0);
    ok(Result, "TransmitFile failed, error %d\n", WSAGetLastError());
    if (!Result)
        closesocket(Client);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);

    ok(Receiver.Received == Expected, "Received %lu of %lu bytes\n", Receiver.Received, Expected);
    ok(!memcmp(Received, Head, sizeof(Head)), "Head differs\n");
    ok(!memcmp(Received + sizeof(Head), FileData, FILE_LENGTH), "File data differs\n");
    ok(!memcmp(Received + sizeof(Head) + FILE_LENGTH, Tail, sizeof(Tail)), "Tail differs\n");
    Position = SetFilePointer(File, 0, NULL, FILE_CURRENT);
    ok(Position == 0, "File pointer moved to %lu\n", Position);

    if (Result)
        closesocket(Client);
    closesocket(Server);
}

static VOID
TestCurrentPosition(LPFN_TRANSMITFILE TransmitFile, HANDLE File)
{
    SOCKET Client, Server;
    RECEIVER Receiver;
    HANDLE Thread;
    DWORD Position;
    BOOL Result;

    if (!ConnectedPair(&Client, &Server))
        return;

    SetFilePointer(File, 1000, NULL, FILE_BEGIN);
    Thread = StartReceiver(&Receiver, Server, 3000);
    Result = TransmitFile(Client, File, 3000, 0, NULL, NULL, 0);
    ok(Result, "TransmitFile failed, error %d\n", WSAGetLastError());
    if (!Result)
        closesocket(Client);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);

    ok(Receiver.Received == 3000, "Received %lu bytes\n", Receiver.Received);
    ok(!memcmp(Received, FileData + 1000, 3000), "File data differs\n");
    Position = SetFilePointer(File, 0, NULL, FILE_CURRENT);
    ok(Position == 1000, "File pointer moved to %lu\n", Position);

    if (Result)
        closesocket(Client);
    closesocket(Server);
}

static VOID
TestCompletionPort(LPFN_TRANSMITFILE TransmitFile, HANDLE File)
{
    const ULONG Offset = 5000, Length = 70000;
    LPOVERLAPPED Completed = NULL;
    SOCKET Client, Server;
    OVERLAPPED Overlapped;
    RECEIVER Receiver;
    ULONG_PTR Key = 0;
    DWORD Bytes = 0;
    HANDLE Port, Thread;
    BOOL Result;

    if (!ConnectedPair(&Client, &Server))
        return;

    Port = CreateIoCompletionPort((HANDLE)Client, NULL, 0x1234, 0);
    ok(Port != NULL, "CreateIoCompletionPort failed, error %lu\n", GetLastError());

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.Offset = Offset;
    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    Thread = StartReceiver(&Receiver, Server, Length);
    Result = TransmitFile(Client, File, Length, 0, &Overlapped, NULL, 0);
    ok(Result || WSAGetLastError() == WSA_IO_PENDING, "TransmitFile failed, error %d\n", WSAGetLastError());
    if (Result || WSAGetLastError() == WSA_IO_PENDING)
    {
        Result = GetQueuedCompletionStatus(Port, &Bytes, &Key, &Completed, INFINITE);
        ok(Result, "GetQueuedCompletionStatus failed, error %lu\n", GetLastError());
        ok(Key == 0x1234, "Key %lu\n", (ULONG)Key);
        ok(Completed == &Overlapped, "Completed %p, expected %p\n", Completed, &Overlapped);
        ok(Bytes == Length, "Completion reported %lu bytes\n", Bytes);
    }
    else
    {
        closesocket(Client);
        Client = INVALID_SOCKET;
    }
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);

    ok(Receiver.Received == Length, "Received %lu bytes\n", Receiver.Received);
    ok(!memcmp(Received, FileData + Offset, Length), "File data differs\n");

    if (Client != INVALID_SOCKET)
        closesocket(Client);
    closesocket(Server);
    CloseHandle(Port);
}

static VOID
TestDisconnect(LPFN_TRANSMITFILE TransmitFile)
{
    TRANSMIT_FILE_BUFFERS Buffers = { Head, sizeof(Head), NULL, 0 };
    SOCKET Client, Server;
    CHAR Extra[4];
    int Result;

    if (!ConnectedPair(&Client, &Server))
        return;

    ok(TransmitFile(Client, NULL, 0, 0, NULL, &Buffers, TF_DISCONNECT), "TransmitFile failed, error %d\n", WSAGetLastError());
    ZeroMemory(Received, sizeof(Head));
    Result = recv(Server, (char *)Received, sizeof(Head), MSG_WAITALL);
    ok(Result == sizeof(Head), "recv returned %d, error %d\n", Result, WSAGetLastError());
    ok(!memcmp(Received, Head, sizeof(Head)), "Head differs\n");
    Result = recv(Server, Extra, sizeof(Extra), 0);
    ok(Result == 0, "recv after TF_DISCONNECT returned %d, error %d\n", Result, WSAGetLastError());

    closesocket(Client);
    closesocket(Server);
}

static BOOL
TransmitAndReceive(LPFN_TRANSMITFILE TransmitFile, HANDLE File, DWORD WriteLength, DWORD PerSend,
                   LPOVERLAPPED Overlapped, LPTRANSMIT_FILE_BUFFERS Buffers, DWORD Flags, ULONG Expected,
                   PULONG Bytes, PRECEIVER Receiver)
{
    SOCKET Client, Server;
    HANDLE Thread;
    BOOL Result;
    DWORD Done = 0;

    *Bytes = 0;
    ZeroMemory(Receiver, sizeof(*Receiver));
    if (!ConnectedPair(&Client, &Server))
        return FALSE;

    Thread = StartReceiver(Receiver, Server, Expected);
    Result = TransmitFile(Client, File, WriteLength, PerSend, Overlapped, Buffers, Flags);
    TransmitError = Result ? 0 : WSAGetLastError();
    if (!Result && Overlapped && WSAGetLastError() == WSA_IO_PENDING)
    {
        Result = GetOverlappedResult((HANDLE)Client, Overlapped, &Done, TRUE);
        TransmitError = Result ? 0 : (int)GetLastError();
        *Bytes = Done;
    }
    else if (Result && Overlapped)
    {
        ok(GetOverlappedResult((HANDLE)Client, Overlapped, &Done, TRUE), "GetOverlappedResult failed, error %lu\n", GetLastError());
        *Bytes = Done;
    }
    closesocket(Client);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    closesocket(Server);
    return Result;
}

static VOID
TestSmallPackets(LPFN_TRANSMITFILE TransmitFile, HANDLE File)
{
    RECEIVER Receiver;
    ULONG Bytes;
    BOOL Result;

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    Result = TransmitAndReceive(TransmitFile, File, 0, 1000, NULL, NULL, 0, FILE_LENGTH, &Bytes, &Receiver);
    ok(Result, "TransmitFile with 1000 bytes per send failed, error %d\n", TransmitError);
    ok(Receiver.Received == FILE_LENGTH, "Received %lu of %u bytes with 1000 bytes per send\n", Receiver.Received, FILE_LENGTH);
    ok(!memcmp(Received, FileData, FILE_LENGTH), "File data sent 1000 bytes at a time differs\n");

    SetFilePointer(File, 0, NULL, FILE_BEGIN);
    Result = TransmitAndReceive(TransmitFile, File, 4097, 1, NULL, NULL, 0, 4097, &Bytes, &Receiver);
    ok(Result, "TransmitFile with 1 byte per send failed, error %d\n", TransmitError);
    ok(Receiver.Received == 4097, "Received %lu of 4097 bytes with 1 byte per send\n", Receiver.Received);
    ok(!memcmp(Received, FileData, 4097), "File data sent 1 byte at a time differs\n");
}

static VOID
TestEndOfFile(LPFN_TRANSMITFILE TransmitFile, HANDLE File)
{
    OVERLAPPED Overlapped;
    RECEIVER Receiver;
    ULONG Bytes;
    BOOL Result;

    ZeroMemory(&Overlapped, sizeof(Overlapped));
    Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Overlapped.Offset = FILE_LENGTH - 100;
    Result = TransmitAndReceive(TransmitFile, File, 5000, 0, &Overlapped, NULL, 0, 101, &Bytes, &Receiver);
    ok(!Result, "TransmitFile of more bytes than the file has left succeeded\n");
    ok(TransmitError == ERROR_HANDLE_EOF, "TransmitFile of more bytes than the file has left, error %d\n", TransmitError);
    ok(Receiver.Received == 0, "Received %lu bytes of a transfer longer than the file\n", Receiver.Received);

    ResetEvent(Overlapped.hEvent);
    Result = TransmitAndReceive(TransmitFile, File, 100, 0, &Overlapped, NULL, 0, 101, &Bytes, &Receiver);
    ok(Result, "TransmitFile of the last bytes of the file failed, error %d\n", TransmitError);
    ok(Bytes == 100, "TransmitFile of the last bytes of the file reported %lu bytes\n", Bytes);
    ok(Receiver.Received == 100 && Receiver.LastResult == 0, "Received %lu bytes at the end of the file, last recv %d\n", Receiver.Received, Receiver.LastResult);
    ok(!memcmp(Received, FileData + FILE_LENGTH - 100, 100), "The last bytes of the file differ\n");

    ResetEvent(Overlapped.hEvent);
    Overlapped.Offset = FILE_LENGTH + 10;
    Result = TransmitAndReceive(TransmitFile, File, 0, 0, &Overlapped, NULL, 0, 1, &Bytes, &Receiver);
    ok(!Result, "TransmitFile from past the end of the file succeeded\n");
    ok(TransmitError == ERROR_INVALID_PARAMETER, "TransmitFile from past the end of the file, error %d\n", TransmitError);
    ok(Bytes == 0, "TransmitFile from past the end of the file reported %lu bytes\n", Bytes);
    ok(Receiver.Received == 0, "Received %lu bytes from past the end of the file\n", Receiver.Received);
    CloseHandle(Overlapped.hEvent);
}

static VOID
TestBuffersOnly(LPFN_TRANSMITFILE TransmitFile)
{
    TRANSMIT_FILE_BUFFERS Buffers = { NULL, 0, Tail, sizeof(Tail) };
    RECEIVER Receiver;
    ULONG Bytes;
    BOOL Result;

    Result = TransmitAndReceive(TransmitFile, NULL, 0, 0, NULL, &Buffers, 0, sizeof(Tail), &Bytes, &Receiver);
    ok(Result, "TransmitFile with only a tail failed, error %d\n", TransmitError);
    ok(Receiver.Received == sizeof(Tail) && !memcmp(Received, Tail, sizeof(Tail)), "Received %lu bytes of the tail\n", Receiver.Received);

    Result = TransmitAndReceive(TransmitFile, NULL, 0, 0, NULL, NULL, 0, 1, &Bytes, &Receiver);
    ok(Result, "TransmitFile with nothing to send failed, error %d\n", TransmitError);
    ok(Receiver.Received == 0, "Received %lu bytes when nothing was sent\n", Receiver.Received);
}

static VOID
TestOtherFiles(LPFN_TRANSMITFILE TransmitFile)
{
    TRANSMIT_FILE_BUFFERS Buffers = { Head, sizeof(Head), Tail, sizeof(Tail) };
    CHAR Directory[MAX_PATH], Path[MAX_PATH];
    OVERLAPPED Overlapped;
    RECEIVER Receiver;
    HANDLE File, Async;
    DWORD Written;
    ULONG Bytes;
    BOOL Result;

    GetTempPathA(sizeof(Directory), Directory);
    GetTempFileNameA(Directory, "tf", 0, Path);
    File = CreateFileA(Path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_TEMPORARY, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile failed, error %lu\n", GetLastError());
    if (File == INVALID_HANDLE_VALUE)
        return;

    Result = TransmitAndReceive(TransmitFile, File, 0, 0, NULL, &Buffers, 0, sizeof(Head) + sizeof(Tail), &Bytes, &Receiver);
    ok(Result, "TransmitFile of an empty file failed, error %d\n", TransmitError);
    ok(Receiver.Received == sizeof(Head) + sizeof(Tail), "Received %lu bytes around an empty file\n", Receiver.Received);
    ok(!memcmp(Received + sizeof(Head), Tail, sizeof(Tail)), "The tail after an empty file differs\n");

    ok(WriteFile(File, FileData, 9000, &Written, NULL) && Written == 9000, "WriteFile failed, error %lu\n", GetLastError());
    CloseHandle(File);

    Async = CreateFileA(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
    ok(Async != INVALID_HANDLE_VALUE, "CreateFile for an overlapped file failed, error %lu\n", GetLastError());
    if (Async != INVALID_HANDLE_VALUE)
    {
        ZeroMemory(&Overlapped, sizeof(Overlapped));
        Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
        Overlapped.Offset = 1234;
        Result = TransmitAndReceive(TransmitFile, Async, 0, 0, &Overlapped, NULL, 0, 9000 - 1234, &Bytes, &Receiver);
        ok(Result, "TransmitFile of an overlapped file failed, error %d\n", TransmitError);
        ok(Bytes == 9000 - 1234, "TransmitFile of an overlapped file reported %lu bytes\n", Bytes);
        ok(Receiver.Received == 9000 - 1234 && !memcmp(Received, FileData + 1234, 9000 - 1234),
           "Received %lu bytes of an overlapped file\n", Receiver.Received);
        CloseHandle(Overlapped.hEvent);
        CloseHandle(Async);
    }

    File = CreateFileA(Path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    ok(File != INVALID_HANDLE_VALUE, "CreateFile for writing failed, error %lu\n", GetLastError());
    if (File != INVALID_HANDLE_VALUE)
    {
        Result = TransmitAndReceive(TransmitFile, File, 0, 0, NULL, NULL, 0, 1, &Bytes, &Receiver);
        ok(!Result, "TransmitFile of a file opened without read access succeeded\n");
        ok(TransmitError == ERROR_ACCESS_DENIED, "TransmitFile of a file opened without read access, error %d\n", TransmitError);
        ok(Receiver.Received == 0, "Received %lu bytes of a file opened without read access\n", Receiver.Received);
        CloseHandle(File);
    }
    DeleteFileA(Path);
}

START_TEST(TransmitFile)
{
    LPFN_TRANSMITFILE TransmitFile;
    WSADATA WsaData;
    HANDLE File;
    SOCKET Socket;

    if (WSAStartup(MAKEWORD(2, 2), &WsaData))
    {
        skip("WSAStartup failed\n");
        return;
    }

    Socket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Socket != INVALID_SOCKET, "socket failed, error %d\n", WSAGetLastError());
    TransmitFile = GetTransmitFile(Socket);
    closesocket(Socket);

    File = CreateDataFile();
    if (TransmitFile && File)
    {
        TestErrors(TransmitFile, File);
        TestBlocking(TransmitFile, File);
        TestCurrentPosition(TransmitFile, File);
        TestCompletionPort(TransmitFile, File);
        TestDisconnect(TransmitFile);
        TestSmallPackets(TransmitFile, File);
        TestEndOfFile(TransmitFile, File);
        TestBuffersOnly(TransmitFile);
        TestOtherFiles(TransmitFile);
    }

    if (File)
        CloseHandle(File);
    WSACleanup();
}
