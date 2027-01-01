/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the library keeps with a socket for whoever gets the handle later
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

#define FILLER 0x5a

static UCHAR Contents[2][600];

static NTSTATUS
Set(PTEST_SOCKET Socket, const VOID *Data, ULONG Length)
{
    NTSTATUS Status;
    CALL Call;

    SubmitBuffers(&Call, Socket, IOCTL_AFD_SET_CONTEXT, (PVOID)Data, Length, NULL, 0);
    Status = Done(&Call);
    HOST_CHECK(Call.Io.Information == 0);
    return Status;
}

static NTSTATUS
Read(PTEST_SOCKET Socket, ULONG Code, PVOID Buffer, ULONG Length, PULONG_PTR Information)
{
    CALL Call;

    SubmitBuffers(&Call, Socket, Code, NULL, 0, Buffer, Length);
    *Information = Call.Io.Information;
    return Done(&Call);
}

static ULONG
Size(PTEST_SOCKET Socket)
{
    ULONG_PTR Information;
    ULONG Length = MAXULONG;

    HOST_CHECK(Read(Socket, IOCTL_AFD_GET_CONTEXT_SIZE, &Length, sizeof(Length), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == sizeof(Length));
    return Length;
}

/* The status of a read of so many bytes; the bytes behind the context stay as they were */
static NTSTATUS
Kept(PTEST_SOCKET Socket, ULONG Length, const VOID *Expected, ULONG Count)
{
    UCHAR Buffer[sizeof(Contents[0])];
    ULONG_PTR Information;
    NTSTATUS Status;
    ULONG Index;

    RtlFillMemory(Buffer, sizeof(Buffer), FILLER);
    Status = Read(Socket, IOCTL_AFD_GET_CONTEXT, Buffer, Length, &Information);
    HOST_CHECK_MSG(Information == (NT_ERROR(Status) ? 0 : Count), "%u bytes: status %x, information %u", Length, Status, (ULONG)Information);
    if (NT_ERROR(Status))
        Count = 0;
    HOST_CHECK(!memcmp(Buffer, Expected, min(Length, Count)));
    for (Index = min(Length, Count); Index < sizeof(Buffer); Index++)
        HOST_CHECK(Buffer[Index] == FILLER);
    return Status;
}

static VOID
Keeping(VOID)
{
    static const ULONG Sizes[] = { 1, 300, 299, 301, sizeof(Contents[0]), 7 };
    PTEST_SOCKET Socket = NewSocket(0);
    ULONG Index;

    HOST_CHECK(Size(Socket) == 0 && Kept(Socket, 10, "", 0) == STATUS_INVALID_PARAMETER);
    for (Index = 0; Index < RTL_NUMBER_OF(Sizes); Index++)
    {
        HOST_CHECK(Set(Socket, Contents[Index % 2], Sizes[Index]) == STATUS_SUCCESS && Size(Socket) == Sizes[Index]);
        HOST_CHECK(Kept(Socket, Sizes[Index], Contents[Index % 2], Sizes[Index]) == STATUS_SUCCESS);
        if (Sizes[Index] < sizeof(Contents[0]))
            HOST_CHECK(Kept(Socket, sizeof(Contents[0]) - 1, Contents[Index % 2], Sizes[Index]) == STATUS_SUCCESS);
    }
    CloseSocket(Socket);
}

/* The library also asks with the length of its own part of the context what the driver knows of the socket */
static VOID
Shared(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0), Bound = BoundSocket(TDI_ADDRESS_TYPE_IP), Connected = ConnectedSocket(0);
    SOCK_SHARED_INFO Info;
    SOCK_SHARED_INFO32 Info32;
    ULONG_PTR Information;

    HOST_CHECK(Set(Bound, Contents[0], sizeof(Contents[0])) == STATUS_SUCCESS);
    HOST_CHECK(Read(Socket, IOCTL_AFD_GET_CONTEXT, &Info, sizeof(Info), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == sizeof(Info) && Info.State == AFD_STATE_CREATED);
    HOST_CHECK(Read(Bound, IOCTL_AFD_GET_CONTEXT, &Info, sizeof(Info), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == sizeof(Info) && Info.State == AFD_STATE_BOUND);
    HOST_CHECK(Read(Connected, IOCTL_AFD_GET_CONTEXT, &Info, sizeof(Info), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == sizeof(Info) && Info.State == AFD_STATE_CONNECTED);
    Caller32 = TRUE;
    HOST_CHECK(Read(Connected, IOCTL_AFD_GET_CONTEXT, &Info32, sizeof(Info32), &Information) == STATUS_SUCCESS);
    HOST_CHECK(Information == sizeof(Info32) && *(PULONG)&Info32 == AFD_STATE_CONNECTED);
    HOST_CHECK(Kept(Bound, sizeof(Info), Contents[0], sizeof(Contents[0])) == STATUS_BUFFER_OVERFLOW);
    Caller32 = FALSE;
    CloseSocket(Connected);
    CloseSocket(Bound);
    CloseSocket(Socket);
}

static VOID
Short(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0);
    ULONG_PTR Information;
    ULONG Length, Index;

    for (Index = 0; Index < sizeof(Length); Index++)
        HOST_CHECK(Read(Socket, IOCTL_AFD_GET_CONTEXT_SIZE, &Length, Index, &Information) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Set(Socket, Contents[0], 300) == STATUS_SUCCESS);
    HOST_CHECK(Kept(Socket, 299, Contents[0], 300) == STATUS_BUFFER_OVERFLOW);
    HOST_CHECK(Kept(Socket, 1, Contents[0], 300) == STATUS_BUFFER_OVERFLOW);
    HOST_CHECK(Kept(Socket, 0, Contents[0], 300) == STATUS_BUFFER_OVERFLOW);

    /* Nothing is a context too */
    HOST_CHECK(Set(Socket, NULL, 0) == STATUS_SUCCESS && Size(Socket) == 0);
    HOST_CHECK(Kept(Socket, 10, "", 0) == STATUS_SUCCESS && Kept(Socket, 0, "", 0) == STATUS_SUCCESS);
    CloseSocket(Socket);
}

/* A context that cannot be stored leaves the old one */
static VOID
NotStored(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0);
    LONG Fail;

    HOST_CHECK(Set(Socket, Contents[0], 300) == STATUS_SUCCESS);
    for (Fail = 1; Fail < 10; Fail++)
    {
        HostPoolFailAfter = Fail;
        if (Set(Socket, Contents[1], 400) == STATUS_SUCCESS)
            break;
        HostPoolFailAfter = -1;
        HOST_CHECK(Size(Socket) == 300 && Kept(Socket, 300, Contents[0], 300) == STATUS_SUCCESS);
    }
    HostPoolFailAfter = -1;
    HOST_CHECK(Fail > 1 && Fail < 10 && Kept(Socket, 400, Contents[1], 400) == STATUS_SUCCESS);
    HOST_CHECK(Set(Socket, NOWHERE, 300) == STATUS_ACCESS_VIOLATION && Kept(Socket, 400, Contents[1], 400) == STATUS_SUCCESS);
    CloseSocket(Socket);
}

static VOID
ForeignMemory(VOID)
{
    PTEST_SOCKET Socket = NewSocket(0);
    ULONG_PTR Information;
    ULONG Index;

    HOST_CHECK(Set(Socket, Contents[0], 40) == STATUS_SUCCESS);
    RtlFillMemory(KernelBytes, sizeof(KernelBytes), FILLER);
    OnProbe = ProbeSystem;
    HOST_CHECK(Read(Socket, IOCTL_AFD_GET_CONTEXT, KernelBytes, 40, &Information) == STATUS_ACCESS_VIOLATION && Information == 0);
    HOST_CHECK(Read(Socket, IOCTL_AFD_GET_CONTEXT_SIZE, KernelBytes, 4, &Information) == STATUS_ACCESS_VIOLATION && Information == 0);
    HOST_CHECK(Set(Socket, KernelBytes, 40) == STATUS_ACCESS_VIOLATION && Kept(Socket, 40, Contents[0], 40) == STATUS_SUCCESS);
    for (Index = 0; Index < sizeof(KernelBytes); Index++)
        HOST_CHECK(KernelBytes[Index] == FILLER);
    CallerMode = KernelMode;
    HOST_CHECK(Read(Socket, IOCTL_AFD_GET_CONTEXT, KernelBytes, 40, &Information) == STATUS_SUCCESS && Information == 40);
    HOST_CHECK(!memcmp(KernelBytes, Contents[0], 40) && Set(Socket, KernelBytes, 20) == STATUS_SUCCESS && Size(Socket) == 20);
    CallerMode = UserMode;
    OnProbe = NULL;
    HOST_CHECK(Read(Socket, IOCTL_AFD_GET_CONTEXT, NOWHERE, 40, &Information) == STATUS_ACCESS_VIOLATION && Information == 0);
    HOST_CHECK(Read(Socket, IOCTL_AFD_GET_CONTEXT_SIZE, NOWHERE, 4, &Information) == STATUS_ACCESS_VIOLATION && Information == 0);
    CloseSocket(Socket);
}

VOID
TestContext(VOID)
{
    ULONG Index;

    for (Index = 0; Index < sizeof(Contents[0]); Index++)
    {
        Contents[0][Index] = (UCHAR)(Index * 7 + 1);
        Contents[1][Index] = (UCHAR)(Index * 11 + 3);
    }
    Keeping();
    Shared();
    Short();
    ForeignMemory();
    NotStored();
}
