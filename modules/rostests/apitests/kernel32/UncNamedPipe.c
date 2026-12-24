/*
 * PROJECT:     LiberNT API Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Named pipes of another computer
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"
#include <uncshare.h>
#include <ndk/iofuncs.h>

/* The pipe of the server service, which every file server has: it answers the bind of an RPC client (C706 12.6.4.3) */
#define RPC_BIND             11
#define RPC_BIND_ACK         12
#define RPC_ALTER            14
#define RPC_ALTER_RESPONSE   15

typedef struct
{
    BYTE Major, Minor, Type, Flags;
    ULONG Representation;
    USHORT Length, AuthLength;
    ULONG CallId;
    USHORT MaxSend, MaxReceive;
    ULONG Group;
    BYTE Contexts, Reserved[3];
    USHORT ContextId;
    BYTE Transfers, Reserved2;
    GUID Interface;
    ULONG InterfaceVersion;
    GUID Transfer;
    ULONG TransferVersion;
} BIND;
C_ASSERT(sizeof(BIND) == 72);

static WCHAR PipeName[MAX_PATH], NoPipe[MAX_PATH];

static void
Fill(_Out_ BIND *Bind, _In_ BYTE Type, _In_ ULONG CallId)
{
    static const GUID Srvsvc = { 0x4b324fc8, 0x1670, 0x01d3, { 0x12, 0x78, 0x5a, 0x47, 0xbf, 0x6e, 0xe1, 0x88 } };
    static const GUID Ndr = { 0x8a885d04, 0x1ceb, 0x11c9, { 0x9f, 0xe8, 0x08, 0x00, 0x2b, 0x10, 0x48, 0x60 } };

    memset(Bind, 0, sizeof(*Bind));
    Bind->Major = 5;
    Bind->Type = Type;
    Bind->Flags = 3;
    Bind->Representation = 0x10;
    Bind->Length = sizeof(*Bind);
    Bind->CallId = CallId;
    Bind->MaxSend = Bind->MaxReceive = 4280;
    Bind->Contexts = 1;
    Bind->Transfers = 1;
    Bind->Interface = Srvsvc;
    Bind->InterfaceVersion = 3;
    Bind->Transfer = Ndr;
    Bind->TransferVersion = 2;
}

static HANDLE
OpenPipe(_In_ DWORD Flags)
{
    HANDLE Pipe = CreateFileW(PipeName, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, Flags, NULL);

    ok(Pipe != INVALID_HANDLE_VALUE, "%S: error %lu\n", PipeName, GetLastError());
    return Pipe;
}

/* Samba has pipes for remote procedure calls only: no information, no peeking, no waiting, no cancels */
static BOOL Basic;

static void
CheckDevice(_In_ HANDLE File, _In_ DEVICE_TYPE Type)
{
    FILE_FS_DEVICE_INFORMATION Device = { 0 };
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;

    Status = NtQueryVolumeInformationFile(File, &Iosb, &Device, sizeof(Device), FileFsDeviceInformation);
    ok(Status == STATUS_SUCCESS && Iosb.Information == sizeof(Device), "status 0x%lx, %Iu bytes\n", Status, (size_t)Iosb.Information);
    ok(Device.DeviceType == Type, "device type 0x%lx\n", Device.DeviceType);
    trace("device type 0x%lx, characteristics 0x%lx\n", Device.DeviceType, Device.Characteristics);
    ok(Device.Characteristics & FILE_REMOTE_DEVICE, "characteristics 0x%lx\n", Device.Characteristics);
}

static void
Test_Transact(void)
{
    DWORD Mode, Flags, Instances, Returned, Available, Left;
    BYTE Answer[512];
    HANDLE Pipe;
    BIND Bind;
    BOOL Ret;

    Pipe = OpenPipe(0);
    if (Pipe == INVALID_HANDLE_VALUE)
        return;
    ok(GetFileType(Pipe) == FILE_TYPE_PIPE, "type %lu\n", GetFileType(Pipe));
    CheckDevice(Pipe, FILE_DEVICE_NAMED_PIPE);
    Flags = 0;
    Ret = GetNamedPipeInfo(Pipe, &Flags, NULL, NULL, NULL);
    Basic = !Ret && GetLastError() == ERROR_NOT_SUPPORTED;
    if (Basic)
        skip("The server knows only the basics of pipes\n");
    else
    {
        ok(Ret && (Flags & (PIPE_TYPE_MESSAGE | PIPE_SERVER_END)) == PIPE_TYPE_MESSAGE, "ret %d, error %lu, flags 0x%lx\n",
           Ret, GetLastError(), Flags);
        Ret = GetNamedPipeHandleStateW(Pipe, &Mode, &Instances, NULL, NULL, NULL, 0);
        ok(Ret && Mode == PIPE_READMODE_MESSAGE, "ret %d, error %lu, mode 0x%lx\n", Ret, GetLastError(), Mode);
    }
    Mode = PIPE_READMODE_MESSAGE;
    ok(SetNamedPipeHandleState(Pipe, &Mode, NULL, NULL), "error %lu\n", GetLastError());
    Ret = GetNamedPipeHandleStateW(Pipe, &Mode, NULL, NULL, NULL, NULL, 0);
    ok(Ret && Mode == PIPE_READMODE_MESSAGE, "ret %d, error %lu, mode 0x%lx\n", Ret, GetLastError(), Mode);

    Fill(&Bind, RPC_BIND, 1);
    memset(Answer, 0, sizeof(Answer));
    Returned = 0;
    Ret = TransactNamedPipe(Pipe, &Bind, sizeof(Bind), Answer, sizeof(Answer), &Returned, NULL);
    ok(Ret && Returned > 24 && Answer[2] == RPC_BIND_ACK && *(PUSHORT)(Answer + 8) == Returned,
       "ret %d, error %lu, %lu bytes, type %u\n", Ret, GetLastError(), Returned, Answer[2]);

    /* the answer in two parts */
    Fill(&Bind, RPC_ALTER, 2);
    memset(Answer, 0, sizeof(Answer));
    SetLastError(0xdeadbeef);
    Ret = TransactNamedPipe(Pipe, &Bind, sizeof(Bind), Answer, 16, &Returned, NULL);
    ok(!Ret && GetLastError() == ERROR_MORE_DATA && Returned == 16, "ret %d, error %lu, %lu bytes\n", Ret, GetLastError(),
       Returned);
    ok(Answer[2] == RPC_ALTER_RESPONSE, "type %u\n", Answer[2]);
    Ret = PeekNamedPipe(Pipe, NULL, 0, NULL, &Available, &Left);
    if (!Basic)
        ok(Ret && Available == *(PUSHORT)(Answer + 8) - 16u, "ret %d, error %lu, %lu bytes\n", Ret, GetLastError(), Available);
    Ret = ReadFile(Pipe, Answer + 16, sizeof(Answer) - 16, &Returned, NULL);
    ok(Ret && Returned == *(PUSHORT)(Answer + 8) - 16u, "ret %d, error %lu, %lu bytes\n", Ret, GetLastError(), Returned);
    CloseHandle(Pipe);
}

static void
Test_WriteRead(void)
{
    DWORD Returned, Mode = PIPE_READMODE_MESSAGE;
    BYTE Answer[512];
    HANDLE Pipe;
    BIND Bind;
    ULONG i;
    BOOL Ret;

    Pipe = OpenPipe(0);
    if (Pipe == INVALID_HANDLE_VALUE)
        return;
    ok(SetNamedPipeHandleState(Pipe, &Mode, NULL, NULL), "error %lu\n", GetLastError());
    for (i = 0; i < 20; i++)
    {
        Fill(&Bind, i ? RPC_ALTER : RPC_BIND, i + 1);
        Returned = 0;
        Ret = WriteFile(Pipe, &Bind, sizeof(Bind), &Returned, NULL);
        ok(Ret && Returned == sizeof(Bind), "%lu: ret %d, error %lu, %lu bytes\n", i, Ret, GetLastError(), Returned);
        if (!Ret || Returned != sizeof(Bind))
            break;
        memset(Answer, 0, sizeof(Answer));
        Ret = ReadFile(Pipe, Answer, sizeof(Answer), &Returned, NULL);
        ok(Ret && *(PUSHORT)(Answer + 8) == Returned && *(PULONG)(Answer + 12) == i + 1,
           "%lu: ret %d, error %lu, %lu bytes, call %lu\n", i, Ret, GetLastError(), Returned, *(PULONG)(Answer + 12));
    }
    CloseHandle(Pipe);
}

static void
Test_Overlapped(void)
{
    OVERLAPPED Read = { 0 }, Write = { 0 };
    DWORD Returned, Mode = PIPE_READMODE_MESSAGE;
    BYTE Answer[512];
    HANDLE Pipe;
    BIND Bind;
    BOOL Ret;

    Pipe = OpenPipe(FILE_FLAG_OVERLAPPED);
    if (Pipe == INVALID_HANDLE_VALUE)
        return;
    Read.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    Write.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(SetNamedPipeHandleState(Pipe, &Mode, NULL, NULL), "error %lu\n", GetLastError());

    /* a read that nothing answers yet does not hold up the write that brings its answer */
    SetLastError(0xdeadbeef);
    Ret = ReadFile(Pipe, Answer, sizeof(Answer), NULL, &Read);
    ok(!Ret && GetLastError() == ERROR_IO_PENDING, "ret %d, error %lu\n", Ret, GetLastError());
    ok(!HasOverlappedIoCompleted(&Read), "the read of nothing ended\n");
    Fill(&Bind, RPC_BIND, 1);
    Ret = WriteFile(Pipe, &Bind, sizeof(Bind), NULL, &Write);
    ok(Ret || GetLastError() == ERROR_IO_PENDING, "error %lu\n", GetLastError());
    /* only a test that fails waits this long */
    if ((!Ret && GetLastError() != ERROR_IO_PENDING) || WaitForSingleObject(Write.hEvent, 300000) != WAIT_OBJECT_0 ||
        WaitForSingleObject(Read.hEvent, 300000) != WAIT_OBJECT_0)
    {
        ok(FALSE, "the pipe does not answer\n");
        CancelIo(Pipe);
    }
    Ret = GetOverlappedResult(Pipe, &Write, &Returned, TRUE);
    ok(Ret && Returned == sizeof(Bind), "ret %d, error %lu, %lu bytes\n", Ret, GetLastError(), Returned);
    Ret = GetOverlappedResult(Pipe, &Read, &Returned, TRUE);
    ok(Ret && Returned > 24 && Answer[2] == RPC_BIND_ACK, "ret %d, error %lu, %lu bytes, type %u\n", Ret, GetLastError(),
       Returned, Answer[2]);

    SetLastError(0xdeadbeef);
    Ret = ReadFile(Pipe, Answer, sizeof(Answer), NULL, &Read);
    ok(!Ret && GetLastError() == ERROR_IO_PENDING, "ret %d, error %lu\n", Ret, GetLastError());
    ok(CancelIo(Pipe), "error %lu\n", GetLastError());
    SetLastError(0xdeadbeef);
    Ret = GetOverlappedResult(Pipe, &Read, &Returned, TRUE);
    if (!Basic)
        ok(!Ret && GetLastError() == ERROR_OPERATION_ABORTED, "ret %d, error %lu\n", Ret, GetLastError());
    CloseHandle(Pipe);
    CloseHandle(Read.hEvent);
    CloseHandle(Write.hEvent);
}

static void
Test_Missing(void)
{
    HANDLE Pipe;
    BOOL Ret;

    SetLastError(0xdeadbeef);
    Pipe = CreateFileW(NoPipe, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
    ok(Pipe == INVALID_HANDLE_VALUE && GetLastError() == (Basic ? ERROR_ACCESS_DENIED : ERROR_FILE_NOT_FOUND), "error %lu\n",
       GetLastError());
    if (Basic)
        return;
    SetLastError(0xdeadbeef);
    Ret = WaitNamedPipeW(NoPipe, 1);
    ok(!Ret && GetLastError() == ERROR_FILE_NOT_FOUND, "ret %d, error %lu\n", Ret, GetLastError());
    ok(WaitNamedPipeW(PipeName, 1000), "error %lu\n", GetLastError());
}

START_TEST(UncNamedPipe)
{
    WCHAR Root[MAX_PATH];
    HANDLE Directory;
    LPWSTR Share;

    if (!UncHaveShare(Root, _countof(Root)))
        return;
    Directory = CreateFileW(Root, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                            OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    ok(Directory != INVALID_HANDLE_VALUE, "%S: error %lu\n", Root, GetLastError());
    if (Directory != INVALID_HANDLE_VALUE)
    {
        ok(GetFileType(Directory) == FILE_TYPE_DISK, "type %lu\n", GetFileType(Directory));
        CheckDevice(Directory, FILE_DEVICE_DISK);
        CloseHandle(Directory);
    }
    Share = wcschr(Root + 2, L'\\');
    if (!Share)
        return;
    *Share = 0;
    StringCchPrintfW(PipeName, _countof(PipeName), L"%s\\pipe\\srvsvc", Root);
    StringCchPrintfW(NoPipe, _countof(NoPipe), L"%s\\pipe\\apitest-no-such-pipe", Root);
    Test_Transact();
    Test_WriteRead();
    Test_Overlapped();
    Test_Missing();
}
