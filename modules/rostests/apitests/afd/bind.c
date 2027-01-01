/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IOCTL_AFD_BIND gives a socket one address, IOCTL_AFD_SET_CONTEXT keeps data with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef union _BIND_REQUEST
{
    AFD_BIND_DATA Bind;
    UCHAR Bytes[64];
} BIND_REQUEST, *PBIND_REQUEST;

#define BIND_LENGTH (FIELD_OFFSET(AFD_BIND_DATA, Address.Address[0].Address) + TDI_ADDRESS_LENGTH_IP)

static
NTSTATUS
Control(
    _In_ HANDLE Socket,
    _In_ ULONG Code,
    _In_opt_ PVOID Input,
    _In_ ULONG InputLength,
    _Out_opt_ PVOID Output,
    _In_ ULONG OutputLength,
    _Out_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK IoStatus = { { 0 } };
    HANDLE Event;
    NTSTATUS Status;

    Status = NtCreateEvent(&Event, EVENT_ALL_ACCESS, NULL, NotificationEvent, FALSE);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = NtDeviceIoControlFile(Socket, Event, NULL, NULL, &IoStatus, Code, Input, InputLength, Output, OutputLength);
    if (Status == STATUS_PENDING)
    {
        NtWaitForSingleObject(Event, FALSE, NULL);
        Status = IoStatus.Status;
    }
    NtClose(Event);
    *Information = IoStatus.Information;
    return Status;
}

static
ULONG
Fill(
    _Out_ PBIND_REQUEST Request,
    _In_ ULONG ShareType)
{
    ZeroMemory(Request, sizeof(*Request));
    Request->Bind.ShareType = ShareType;
    Request->Bind.Address.TAAddressCount = 1;
    Request->Bind.Address.Address[0].AddressType = TDI_ADDRESS_TYPE_IP;
    Request->Bind.Address.Address[0].AddressLength = TDI_ADDRESS_LENGTH_IP;
    ((PTA_IP_ADDRESS)&Request->Bind.Address)->Address[0].Address[0].in_addr = htonl(INADDR_LOOPBACK);
    return BIND_LENGTH;
}

static
NTSTATUS
Bind(
    _In_ HANDLE Socket,
    _In_ PVOID Request,
    _In_ ULONG Length)
{
    UCHAR Output[64];
    ULONG_PTR Information;

    return Control(Socket, IOCTL_AFD_BIND, Request, Length, Output, sizeof(Output), &Information);
}

START_TEST(bind)
{
    static const int Types[] = { SOCK_STREAM, SOCK_DGRAM };
    static const ULONG Counts[] = { 0, 3, 0x10000, MAXULONG };
    BIND_REQUEST Request;
    HANDLE Socket;
    NTSTATUS Status;
    ULONG Kind, Index, Length;

    for (Kind = 0; Kind < RTL_NUMBER_OF(Types); Kind++)
    {
        Status = AfdCreateSocket(&Socket, AF_INET, Types[Kind], Types[Kind] == SOCK_STREAM ? IPPROTO_TCP : IPPROTO_UDP);
        ok(Status == STATUS_SUCCESS, "type %d: AfdCreateSocket %lx\n", Types[Kind], Status);
        if (!NT_SUCCESS(Status))
            continue;

        Length = Fill(&Request, AFD_SHARE_UNIQUE);
        for (Index = 1; Index < Length; Index += 3)
        {
            Status = Bind(Socket, &Request, Index);
            ok(Status == STATUS_INVALID_PARAMETER, "type %d: %lu bytes: %lx\n", Types[Kind], Index, Status);
        }
        Fill(&Request, AFD_SHARE_EXCLUSIVE + 1);
        Status = Bind(Socket, &Request, Length);
        ok(Status == STATUS_INVALID_PARAMETER, "type %d: share type 4: %lx\n", Types[Kind], Status);
        for (Index = 0; Index < RTL_NUMBER_OF(Counts); Index++)
        {
            Fill(&Request, AFD_SHARE_UNIQUE);
            Request.Bind.Address.TAAddressCount = Counts[Index];
            Status = Bind(Socket, &Request, Length);
            ok(Status == STATUS_INVALID_PARAMETER, "type %d: %lu addresses: %lx\n", Types[Kind], Counts[Index], Status);
        }
        Status = Bind(Socket, (PVOID)(ULONG_PTR)0x1000, Length);
        ok(Status == STATUS_ACCESS_VIOLATION, "type %d: no memory: %lx\n", Types[Kind], Status);

        Fill(&Request, AFD_SHARE_UNIQUE);
        Status = Bind(Socket, &Request, Length);
        ok(Status == STATUS_SUCCESS, "type %d: first address: %lx\n", Types[Kind], Status);
        Fill(&Request, AFD_SHARE_UNIQUE);
        Status = Bind(Socket, &Request, Length);
        ok(Status == STATUS_ADDRESS_ALREADY_ASSOCIATED, "type %d: second address: %lx\n", Types[Kind], Status);
        NtClose(Socket);
    }
}

START_TEST(context)
{
    UCHAR Data[300], Read[400];
    ULONG_PTR Information;
    HANDLE Socket;
    NTSTATUS Status;
    ULONG Index;

    Status = AfdCreateSocket(&Socket, AF_INET, SOCK_STREAM, IPPROTO_TCP);
    ok(Status == STATUS_SUCCESS, "AfdCreateSocket %lx\n", Status);
    if (!NT_SUCCESS(Status))
        return;
    for (Index = 0; Index < sizeof(Data); Index++)
        Data[Index] = (UCHAR)(Index * 7 + 1);

    Status = Control(Socket, IOCTL_AFD_GET_CONTEXT, NULL, 0, Read, 40, &Information);
    ok(Status == STATUS_INVALID_PARAMETER, "no context: %lx\n", Status);

    Status = Control(Socket, IOCTL_AFD_SET_CONTEXT, Data, sizeof(Data), NULL, 0, &Information);
    ok(Status == STATUS_SUCCESS && Information == 0, "set: %lx, %Iu\n", Status, (size_t)Information);
    FillMemory(Read, sizeof(Read), 0x5a);
    Status = Control(Socket, IOCTL_AFD_GET_CONTEXT, NULL, 0, Read, sizeof(Read), &Information);
    ok(Status == STATUS_SUCCESS && Information == sizeof(Data), "more room: %lx, %Iu\n", Status, (size_t)Information);
    ok(!memcmp(Read, Data, sizeof(Data)) && Read[sizeof(Data)] == 0x5a, "more room: wrong bytes\n");
    FillMemory(Read, sizeof(Read), 0x5a);
    Status = Control(Socket, IOCTL_AFD_GET_CONTEXT, NULL, 0, Read, 40, &Information);
    ok(Status == STATUS_BUFFER_OVERFLOW && Information == sizeof(Data),
       "less room: %lx, %Iu\n", Status, (size_t)Information);
    ok(!memcmp(Read, Data, 40) && Read[40] == 0x5a, "less room: wrong bytes\n");
    Status = Control(Socket, IOCTL_AFD_GET_CONTEXT, NULL, 0, (PVOID)(ULONG_PTR)0x1000, 40, &Information);
    ok(Status == STATUS_ACCESS_VIOLATION, "no memory: %lx\n", Status);

    Status = Control(Socket, IOCTL_AFD_SET_CONTEXT, (PVOID)(ULONG_PTR)0x1000, 40, NULL, 0, &Information);
    ok(Status == STATUS_ACCESS_VIOLATION, "set from nowhere: %lx\n", Status);
    Status = Control(Socket, IOCTL_AFD_SET_CONTEXT, Data + 1, 20, NULL, 0, &Information);
    ok(Status == STATUS_SUCCESS, "set again: %lx\n", Status);
    Status = Control(Socket, IOCTL_AFD_GET_CONTEXT, NULL, 0, Read, sizeof(Read), &Information);
    ok(Status == STATUS_SUCCESS && Information == 20 && !memcmp(Read, Data + 1, 20),
       "shorter: %lx, %Iu\n", Status, (size_t)Information);
    NtClose(Socket);
}
