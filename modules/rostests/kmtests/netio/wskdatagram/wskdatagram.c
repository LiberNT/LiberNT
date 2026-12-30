/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Datagrams sent and received through NETIO on the loopback address
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>
#include <ndis.h>
#include <wsk.h>

#include "wskdatagram.h"

#define LOOPBACK        0x7F000001
#define PORT_FIRST      45811
#define PORT_SECOND     45812
#define PORT_CLOSED     45813
#define PORT_STREAM     45814
#define PORT_SILENT     45815
#define SILENT_LENGTH   (8 * 1024 * 1024)

typedef struct _REQUEST
{
    PIRP Irp;
    KEVENT Event;
    LONG Completions;
    NTSTATUS Returned;
} REQUEST, *PREQUEST;

static KMT_MESSAGE_HANDLER TestMessageHandler;

static PDEVICE_OBJECT TestDevice;
static WSK_REGISTRATION Registration;
static WSK_PROVIDER_NPI Provider;
static BOOLEAN Registered;
static BOOLEAN Captured;
static REQUEST Send, Receive, Disconnect;
static UCHAR SendData[64], ReceiveData[64];
static PMDL SendMdl, ReceiveMdl;

static
NTSTATUS
NTAPI
TestComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PREQUEST Request = Context;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    InterlockedIncrement(&Request->Completions);
    KeSetEvent(&Request->Event, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
PIRP
Prepare(
    _Inout_ PREQUEST Request)
{
    IoReuseIrp(Request->Irp, STATUS_UNSUCCESSFUL);
    KeClearEvent(&Request->Event);
    Request->Completions = 0;
    /* The driver stays loaded until the routine has returned */
    ok_eq_hex(IoSetCompletionRoutineEx(TestDevice, Request->Irp, TestComplete, Request, TRUE, TRUE, TRUE), STATUS_SUCCESS);
    return Request->Irp;
}

static
NTSTATUS
Finish(
    _Inout_ PREQUEST Request)
{
    KeWaitForSingleObject(&Request->Event, Executive, KernelMode, FALSE, NULL);
    ok_eq_long(Request->Completions, 1L);
    ok(Request->Returned == STATUS_PENDING || Request->Returned == Request->Irp->IoStatus.Status,
       "Returned 0x%lx, completed with 0x%lx\n", Request->Returned, Request->Irp->IoStatus.Status);
    return Request->Irp->IoStatus.Status;
}

static
VOID
Close(
    _In_ PWSK_SOCKET Socket,
    _In_ KIRQL Irql)
{
    const WSK_PROVIDER_BASIC_DISPATCH *Dispatch = Socket->Dispatch;
    KIRQL OldIrql;

    Prepare(&Send);
    KeRaiseIrql(Irql, &OldIrql);
    Send.Returned = Dispatch->WskCloseSocket(Socket, Send.Irp);
    ok_irql(Irql);
    KeLowerIrql(OldIrql);
    ok_eq_hex(Finish(&Send), STATUS_SUCCESS);
}

static
VOID
TestStream(
    _In_ ULONG Flags,
    _In_ KIRQL Irql)
{
    const WSK_PROVIDER_CONNECTION_DISPATCH *Dispatch;
    SOCKADDR_IN Address = { AF_INET };
    PWSK_SOCKET Socket;
    NTSTATUS Status;
    KIRQL OldIrql;

    Prepare(&Send);
    KeRaiseIrql(Irql, &OldIrql);
    Send.Returned = Provider.Dispatch->WskSocket(Provider.Client, AF_INET, SOCK_STREAM, IPPROTO_TCP,
                                                 Flags, NULL, NULL, NULL, NULL, NULL, Send.Irp);
    ok_irql(Irql);
    KeLowerIrql(OldIrql);
    Status = Finish(&Send);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Socket = (PWSK_SOCKET)Send.Irp->IoStatus.Information;
    if (Flags == WSK_FLAG_CONNECTION_SOCKET)
    {
        Dispatch = Socket->Dispatch;
        Address.sin_port = RtlUshortByteSwap(PORT_STREAM);
        Address.sin_addr.s_addr = RtlUlongByteSwap(LOOPBACK);
        Prepare(&Send);
        KeRaiseIrql(Irql, &OldIrql);
        Send.Returned = Dispatch->WskBind(Socket, (PSOCKADDR)&Address, 0, Send.Irp);
        ok_irql(Irql);
        KeLowerIrql(OldIrql);
        ok_eq_hex(Finish(&Send), STATUS_SUCCESS);

        /* Nobody listens there */
        Address.sin_port = RtlUshortByteSwap(PORT_CLOSED);
        Prepare(&Send);
        KeRaiseIrql(Irql, &OldIrql);
        Send.Returned = Dispatch->WskConnect(Socket, (PSOCKADDR)&Address, 0, Send.Irp);
        ok_irql(Irql);
        KeLowerIrql(OldIrql);
        ok_eq_hex(Finish(&Send), STATUS_CONNECTION_REFUSED);
    }
    Close(Socket, Irql);
}

static KEVENT AcceptedEvent;
static PWSK_SOCKET AcceptedSocket;

static
NTSTATUS
WSKAPI
AcceptEvent(
    _In_opt_ PVOID SocketContext,
    _In_ ULONG Flags,
    _In_ PSOCKADDR LocalAddress,
    _In_ PSOCKADDR RemoteAddress,
    _In_opt_ PWSK_SOCKET AcceptSocket,
    _Outptr_result_maybenull_ PVOID *AcceptSocketContext,
    _Outptr_result_maybenull_ const WSK_CLIENT_CONNECTION_DISPATCH **AcceptSocketDispatch)
{
    UNREFERENCED_PARAMETER(SocketContext);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(LocalAddress);
    UNREFERENCED_PARAMETER(RemoteAddress);

    if (AcceptSocket == NULL || AcceptedSocket != NULL)
        return STATUS_REQUEST_NOT_ACCEPTED;
    *AcceptSocketContext = NULL;
    *AcceptSocketDispatch = NULL;
    AcceptedSocket = AcceptSocket;
    KeSetEvent(&AcceptedEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static
PWSK_SOCKET
OpenBoundStream(
    _In_ ULONG Flags,
    _In_opt_ const VOID *Events,
    _In_ USHORT Port)
{
    const WSK_PROVIDER_LISTEN_DISPATCH *Dispatch;
    SOCKADDR_IN Address = { AF_INET };
    PWSK_SOCKET Socket;
    NTSTATUS Status;

    Prepare(&Send);
    Send.Returned = Provider.Dispatch->WskSocket(Provider.Client, AF_INET, SOCK_STREAM, IPPROTO_TCP,
                                                 Flags, NULL, Events, NULL, NULL, NULL, Send.Irp);
    Status = Finish(&Send);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return NULL;

    /* Both kinds of socket have their bind function at the same place */
    C_ASSERT(FIELD_OFFSET(WSK_PROVIDER_LISTEN_DISPATCH, WskBind) == FIELD_OFFSET(WSK_PROVIDER_CONNECTION_DISPATCH, WskBind));
    Socket = (PWSK_SOCKET)Send.Irp->IoStatus.Information;
    Dispatch = Socket->Dispatch;
    Address.sin_port = RtlUshortByteSwap(Port);
    Address.sin_addr.s_addr = RtlUlongByteSwap(LOOPBACK);
    Prepare(&Send);
    Send.Returned = Dispatch->WskBind(Socket, (PSOCKADDR)&Address, 0, Send.Irp);
    ok_eq_hex(Finish(&Send), STATUS_SUCCESS);
    return Socket;
}

/* The peer never reads, so neither the data nor the disconnect behind it can finish before the close */
static
VOID
TestCloseWithSilentPeer(
    _In_ KIRQL Irql)
{
    static const WSK_CLIENT_LISTEN_DISPATCH Events = { AcceptEvent, NULL, NULL };
    static WSK_EVENT_CALLBACK_CONTROL Control;
    const WSK_PROVIDER_CONNECTION_DISPATCH *Dispatch;
    SOCKADDR_IN Address = { AF_INET };
    PWSK_SOCKET Listener, Socket;
    WSK_BUF Buffer = { NULL, 0, SILENT_LENGTH };
    NTSTATUS Status = STATUS_UNSUCCESSFUL;
    PVOID Data;
    KIRQL OldIrql;

    Data = ExAllocatePoolZero(NonPagedPoolNx, SILENT_LENGTH, 'kWsT');
    if (Data != NULL)
        Buffer.Mdl = IoAllocateMdl(Data, SILENT_LENGTH, FALSE, FALSE, NULL);
    if (skip(Buffer.Mdl != NULL, "No memory\n"))
    {
        if (Data != NULL)
            ExFreePoolWithTag(Data, 'kWsT');
        return;
    }
    MmBuildMdlForNonPagedPool(Buffer.Mdl);

    AcceptedSocket = NULL;
    KeInitializeEvent(&AcceptedEvent, NotificationEvent, FALSE);
    Listener = OpenBoundStream(WSK_FLAG_LISTEN_SOCKET, &Events, PORT_SILENT);
    if (Listener != NULL)
    {
        Control.NpiId = (PNPIID)&NPI_WSK_INTERFACE_ID;
        Control.EventMask = WSK_EVENT_ACCEPT;
        Prepare(&Send);
        Send.Returned = ((const WSK_PROVIDER_LISTEN_DISPATCH *)Listener->Dispatch)->WskControlSocket(
            Listener, WskSetOption, SO_WSK_EVENT_CALLBACK, SOL_SOCKET, sizeof(Control), &Control, 0, NULL, NULL, Send.Irp);
        ok_eq_hex(Finish(&Send), STATUS_SUCCESS);

        /* The listening socket may still be on its way to its first listen */
        do
        {
            Socket = OpenBoundStream(WSK_FLAG_CONNECTION_SOCKET, NULL, 0);
            if (Socket == NULL)
                break;
            Dispatch = Socket->Dispatch;
            Address.sin_port = RtlUshortByteSwap(PORT_SILENT);
            Address.sin_addr.s_addr = RtlUlongByteSwap(LOOPBACK);
            Prepare(&Send);
            Send.Returned = Dispatch->WskConnect(Socket, (PSOCKADDR)&Address, 0, Send.Irp);
            Status = Finish(&Send);
            if (Status == STATUS_CONNECTION_REFUSED)
                Close(Socket, PASSIVE_LEVEL);
        } while (Status == STATUS_CONNECTION_REFUSED);
        ok_eq_hex(Status, STATUS_SUCCESS);

        if (Socket != NULL && NT_SUCCESS(Status))
        {
            KeWaitForSingleObject(&AcceptedEvent, Executive, KernelMode, FALSE, NULL);

            Prepare(&Receive);
            Receive.Returned = Dispatch->WskSend(Socket, &Buffer, 0, Receive.Irp);
            Prepare(&Disconnect);
            KeRaiseIrql(Irql, &OldIrql);
            Disconnect.Returned = Dispatch->WskDisconnect(Socket, NULL, 0, Disconnect.Irp);
            ok_irql(Irql);
            KeLowerIrql(OldIrql);
            ok_eq_long(Receive.Completions, 0L);
            ok_eq_long(Disconnect.Completions, 0L);

            Close(Socket, Irql);
            ok_eq_long(Receive.Completions, 1L);
            ok_eq_long(Disconnect.Completions, 1L);
            Status = Finish(&Receive);
            ok(!NT_SUCCESS(Status), "The send ended with 0x%lx\n", Status);
            Status = Finish(&Disconnect);
            trace("The disconnect ended with 0x%lx\n", Status);

            Close(AcceptedSocket, Irql);
        }
        else if (Socket != NULL)
        {
            Close(Socket, PASSIVE_LEVEL);
        }
        Close(Listener, Irql);
    }

    IoFreeMdl(Buffer.Mdl);
    ExFreePoolWithTag(Data, 'kWsT');
}

static
VOID
TestCloseDuringBind(
    _In_ KIRQL Irql)
{
    const WSK_PROVIDER_DATAGRAM_DISPATCH *Dispatch;
    SOCKADDR_IN Local = { AF_INET };
    PWSK_SOCKET Socket;
    NTSTATUS Status;
    KIRQL OldIrql;

    Prepare(&Send);
    Send.Returned = Provider.Dispatch->WskSocket(Provider.Client, AF_INET, SOCK_DGRAM, IPPROTO_UDP,
                                                 WSK_FLAG_DATAGRAM_SOCKET, NULL, NULL, NULL, NULL, NULL, Send.Irp);
    Status = Finish(&Send);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Socket = (PWSK_SOCKET)Send.Irp->IoStatus.Information;
    Dispatch = Socket->Dispatch;
    Local.sin_port = RtlUshortByteSwap(PORT_FIRST);
    Local.sin_addr.s_addr = RtlUlongByteSwap(LOOPBACK);
    Prepare(&Receive);
    Prepare(&Send);
    KeRaiseIrql(Irql, &OldIrql);
    Receive.Returned = Dispatch->WskBind(Socket, (PSOCKADDR)&Local, 0, Receive.Irp);
    Send.Returned = Dispatch->WskCloseSocket(Socket, Send.Irp);
    KeLowerIrql(OldIrql);
    ok_eq_hex(Finish(&Send), STATUS_SUCCESS);
    ok_eq_long(Receive.Completions, 1L);
    Finish(&Receive);
}

static
PWSK_SOCKET
Open(
    _In_ USHORT Port,
    _In_ KIRQL Irql)
{
    const WSK_PROVIDER_DATAGRAM_DISPATCH *Dispatch;
    SOCKADDR_IN Local = { AF_INET };
    PWSK_SOCKET Socket;
    NTSTATUS Status;
    KIRQL OldIrql;

    Prepare(&Send);
    KeRaiseIrql(Irql, &OldIrql);
    Send.Returned = Provider.Dispatch->WskSocket(Provider.Client, AF_INET, SOCK_DGRAM, IPPROTO_UDP,
                                                 WSK_FLAG_DATAGRAM_SOCKET, NULL, NULL, NULL, NULL, NULL, Send.Irp);
    ok_irql(Irql);
    KeLowerIrql(OldIrql);
    Status = Finish(&Send);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return NULL;

    Socket = (PWSK_SOCKET)Send.Irp->IoStatus.Information;
    Dispatch = Socket->Dispatch;
    Local.sin_port = RtlUshortByteSwap(Port);
    Local.sin_addr.s_addr = RtlUlongByteSwap(LOOPBACK);
    Prepare(&Send);
    KeRaiseIrql(Irql, &OldIrql);
    Send.Returned = Dispatch->WskBind(Socket, (PSOCKADDR)&Local, 0, Send.Irp);
    ok_irql(Irql);
    KeLowerIrql(OldIrql);
    ok_eq_hex(Finish(&Send), STATUS_SUCCESS);
    return Socket;
}

static
NTSTATUS
SendTo(
    _In_ PWSK_SOCKET Socket,
    _In_ USHORT Port,
    _In_ SIZE_T Length)
{
    const WSK_PROVIDER_DATAGRAM_DISPATCH *Dispatch = Socket->Dispatch;
    SOCKADDR_IN Remote = { AF_INET };
    WSK_BUF Buffer = { SendMdl, 4, Length };

    Remote.sin_port = RtlUshortByteSwap(Port);
    Remote.sin_addr.s_addr = RtlUlongByteSwap(LOOPBACK);
    Prepare(&Send);
    Send.Returned = Dispatch->WskSendTo(Socket, &Buffer, 0, (PSOCKADDR)&Remote, 0, NULL, Send.Irp);
    return Finish(&Send);
}

static
VOID
StartReceive(
    _In_ PWSK_SOCKET Socket,
    _In_ SIZE_T Length,
    _Out_opt_ PSOCKADDR_IN From,
    _Out_opt_ PULONG Flags)
{
    const WSK_PROVIDER_DATAGRAM_DISPATCH *Dispatch = Socket->Dispatch;
    WSK_BUF Buffer = { ReceiveMdl, 8, Length };
    static ULONG ControlLength;

    ControlLength = 0;
    RtlFillMemory(ReceiveData, sizeof(ReceiveData), 0xCC);
    Prepare(&Receive);
    Receive.Returned = Dispatch->WskReceiveFrom(Socket, &Buffer, 0, (PSOCKADDR)From, &ControlLength, NULL, Flags,
                                                Receive.Irp);
}

static
VOID
CheckData(
    _In_ SIZE_T Length)
{
    ok_eq_ulongptr(Receive.Irp->IoStatus.Information, (ULONG_PTR)Length);
    ok(RtlCompareMemory(ReceiveData + 8, SendData + 4, Length) == Length, "The data differs\n");
    ok_eq_uint(ReceiveData[7], 0xCC);
    ok_eq_uint(ReceiveData[8 + Length], 0xCC);
}

static
VOID
TestDatagrams(
    _In_ PWSK_SOCKET First,
    _In_ PWSK_SOCKET Second)
{
    static SOCKADDR_IN From;
    static ULONG Flags;

    /* A receive that waits */
    Flags = 0xCCCCCCCC;
    RtlFillMemory(&From, sizeof(From), 0xCC);
    StartReceive(Second, 32, &From, &Flags);
    ok_eq_hex(Receive.Returned, STATUS_PENDING);
    ok_eq_long(Receive.Completions, 0L);
    ok_eq_hex(SendTo(First, PORT_SECOND, 10), STATUS_SUCCESS);
    ok_eq_ulongptr(Send.Irp->IoStatus.Information, (ULONG_PTR)10);
    ok_eq_hex(Finish(&Receive), STATUS_SUCCESS);
    CheckData(10);
    ok_eq_hex(Flags, 0UL);
    ok_eq_uint(From.sin_family, AF_INET);
    ok_eq_uint(RtlUshortByteSwap(From.sin_port), PORT_FIRST);
    ok_eq_hex(RtlUlongByteSwap(From.sin_addr.s_addr), (ULONG)LOOPBACK);

    /* A caller that asks for neither the sender nor the flags */
    StartReceive(First, 32, NULL, NULL);
    ok_eq_hex(SendTo(Second, PORT_FIRST, 12), STATUS_SUCCESS);
    ok_eq_hex(Finish(&Receive), STATUS_SUCCESS);
    CheckData(12);

    /* A datagram larger than the buffer loses its end */
    Flags = 0xCCCCCCCC;
    StartReceive(Second, 8, &From, &Flags);
    ok_eq_hex(SendTo(First, PORT_SECOND, 20), STATUS_SUCCESS);
    ok_eq_hex(Finish(&Receive), STATUS_BUFFER_OVERFLOW);
    CheckData(8);
    ok_eq_hex(Flags, (ULONG)MSG_TRUNC);

    /* The next datagram starts afresh */
    StartReceive(Second, 32, &From, &Flags);
    ok_eq_hex(SendTo(First, PORT_SECOND, 3), STATUS_SUCCESS);
    ok_eq_hex(Finish(&Receive), STATUS_SUCCESS);
    CheckData(3);
    ok_eq_hex(Flags, 0UL);

    /* Nobody listens there, which a datagram does not notice */
    ok_eq_hex(SendTo(First, PORT_CLOSED, 4), STATUS_SUCCESS);
}

static
VOID
TestRun(VOID)
{
    static const WSK_CLIENT_DISPATCH Dispatch = { MAKE_WSK_VERSION(1, 0), 0, NULL };
    static const KIRQL Irqls[] = { PASSIVE_LEVEL, APC_LEVEL, DISPATCH_LEVEL };
    WSK_CLIENT_NPI Npi = { NULL, &Dispatch };
    PWSK_SOCKET First, Second;
    NTSTATUS Status;
    ULONG i;

    Status = WskRegister(&Npi, &Registration);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Registered = NT_SUCCESS(Status);
    if (!Registered)
        return;

    Status = WskCaptureProviderNPI(&Registration, WSK_INFINITE_WAIT, &Provider);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Captured = NT_SUCCESS(Status);
    if (!Captured)
        return;

    for (i = 0; i < sizeof(SendData); i++)
        SendData[i] = (UCHAR)(i + 1);

    for (i = 0; i < RTL_NUMBER_OF(Irqls); i++)
    {
        First = Open(PORT_FIRST, Irqls[i]);
        Second = Open(PORT_SECOND, Irqls[i]);
        if (!skip(First != NULL && Second != NULL, "No sockets\n"))
        {
            TestDatagrams(First, Second);

            /* The receive ends before the socket does */
            StartReceive(Second, 32, NULL, NULL);
            Close(Second, Irqls[i]);
            ok_eq_long(Receive.Completions, 1L);
            ok_eq_hex(Finish(&Receive), STATUS_CANCELLED);
            Second = NULL;
        }

        if (First)
            Close(First, Irqls[i]);
        if (Second)
            Close(Second, Irqls[i]);

        TestStream(WSK_FLAG_CONNECTION_SOCKET, Irqls[i]);
        TestStream(WSK_FLAG_LISTEN_SOCKET, Irqls[i]);
        TestCloseDuringBind(Irqls[i]);
        TestCloseWithSilentPeer(Irqls[i]);
    }
}

static
NTSTATUS
TestMessageHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG ControlCode,
    _In_opt_ PVOID Buffer,
    _In_ SIZE_T InLength,
    _Inout_ PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(ControlCode);
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    TestDevice = DeviceObject;
    KeInitializeEvent(&Send.Event, NotificationEvent, FALSE);
    KeInitializeEvent(&Receive.Event, NotificationEvent, FALSE);
    KeInitializeEvent(&Disconnect.Event, NotificationEvent, FALSE);
    Send.Irp = IoAllocateIrp(1, FALSE);
    Receive.Irp = IoAllocateIrp(1, FALSE);
    Disconnect.Irp = IoAllocateIrp(1, FALSE);
    SendMdl = IoAllocateMdl(SendData, sizeof(SendData), FALSE, FALSE, NULL);
    ReceiveMdl = IoAllocateMdl(ReceiveData, sizeof(ReceiveData), FALSE, FALSE, NULL);
    if (!skip(Send.Irp && Receive.Irp && Disconnect.Irp && SendMdl && ReceiveMdl, "No memory\n"))
    {
        MmBuildMdlForNonPagedPool(SendMdl);
        MmBuildMdlForNonPagedPool(ReceiveMdl);
        TestRun();
    }

    if (Send.Irp)
        IoFreeIrp(Send.Irp);
    if (Receive.Irp)
        IoFreeIrp(Receive.Irp);
    if (Disconnect.Irp)
        IoFreeIrp(Disconnect.Irp);
    if (SendMdl)
        IoFreeMdl(SendMdl);
    if (ReceiveMdl)
        IoFreeMdl(ReceiveMdl);
    return STATUS_SUCCESS;
}

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);

    *DeviceName = L"WskDatagram";
    *Flags = TESTENTRY_NO_EXCLUSIVE_DEVICE | TESTENTRY_BUFFERED_IO_DEVICE | TESTENTRY_NO_READONLY_DEVICE;

    KmtRegisterMessageHandler(IOCTL_WSKDATAGRAM_RUN, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);

    if (Captured)
        WskReleaseProviderNPI(&Registration);
    if (Registered)
        WskDeregister(&Registration);
}
