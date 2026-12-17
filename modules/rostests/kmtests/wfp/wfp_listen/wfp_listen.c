/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     WFP listen authorization of a WSK socket
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include <kmt_test.h>
#include <ndis.h>
#include <initguid.h>
#include <fwpsk.h>
#include <fwpmk.h>
#include <wsk.h>

#define NDEBUG
#include <debug.h>

#include "wfp_listen.h"

DEFINE_GUID(TEST_SUBLAYER, 0x3e8d2a61, 0x5c7b, 0x4f19, 0xa2, 0x46, 0x0b, 0x9c, 0x7d, 0x13, 0xe5, 0x21);
DEFINE_GUID(TEST_LISTEN_CALLOUT, 0x3e8d2a61, 0x5c7b, 0x4f19, 0xa2, 0x46, 0x0b, 0x9c, 0x7d, 0x13, 0xe5, 0x22);

static KMT_MESSAGE_HANDLER TestMessageHandler;

typedef struct _ACCEPT_CONTEXT
{
    KEVENT Event;
    BOOLEAN Retain;
    PWSK_SOCKET Socket;
} ACCEPT_CONTEXT;

static volatile LONG ListenClassifyCount;
static volatile LONG AcceptEventCount;
static volatile LONG PermitListen;

static
VOID
NTAPI
ListenClassify(
    _In_ const FWPS_INCOMING_VALUES0 *Values,
    _In_ const FWPS_INCOMING_METADATA_VALUES0 *Metadata,
    _Inout_opt_ PVOID LayerData,
    _In_opt_ const void *ClassifyContext,
    _In_ const FWPS_FILTER3 *Filter,
    _In_ UINT64 FlowContext,
    _Inout_ FWPS_CLASSIFY_OUT0 *ClassifyOut)
{
    UNREFERENCED_PARAMETER(Values);
    UNREFERENCED_PARAMETER(Metadata);
    UNREFERENCED_PARAMETER(LayerData);
    UNREFERENCED_PARAMETER(Filter);
    UNREFERENCED_PARAMETER(FlowContext);

    ok(ClassifyContext == NULL, "Unexpected listen classify context %p\n", ClassifyContext);
    InterlockedIncrement(&ListenClassifyCount);
    ClassifyOut->actionType = PermitListen ? FWP_ACTION_PERMIT : FWP_ACTION_BLOCK;
    ClassifyOut->rights &= ~FWPS_RIGHT_ACTION_WRITE;
}

static
NTSTATUS
NTAPI
CalloutNotify(
    _In_ FWPS_CALLOUT_NOTIFY_TYPE NotifyType,
    _In_ const GUID *FilterKey,
    _Inout_ FWPS_FILTER3 *Filter)
{
    UNREFERENCED_PARAMETER(NotifyType);
    UNREFERENCED_PARAMETER(FilterKey);
    UNREFERENCED_PARAMETER(Filter);

    return STATUS_SUCCESS;
}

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
    ACCEPT_CONTEXT *Accepted = SocketContext;
    NTSTATUS Status = STATUS_REQUEST_NOT_ACCEPTED;

    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(LocalAddress);
    UNREFERENCED_PARAMETER(RemoteAddress);

    if (AcceptSocket != NULL)
    {
        InterlockedIncrement(&AcceptEventCount);
        if (Accepted != NULL)
        {
            if (Accepted->Retain &&
                InterlockedCompareExchangePointer((PVOID volatile *)&Accepted->Socket, AcceptSocket, NULL) == NULL)
                Status = STATUS_SUCCESS;
            KeSetEvent(&Accepted->Event, IO_NO_INCREMENT, FALSE);
        }
    }
    *AcceptSocketContext = NULL;
    *AcceptSocketDispatch = NULL;
    return Status;
}

static const WSK_CLIENT_LISTEN_DISPATCH ListenDispatch = { AcceptEvent, NULL, NULL };
static const WSK_CLIENT_DISPATCH ClientDispatch = { MAKE_WSK_VERSION(1, 0), 0, NULL };

static
NTSTATUS
NTAPI
IrpComplete(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);

    KeSetEvent(Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
PIRP
NewIrp(
    _Out_ PKEVENT Event)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);

    KeInitializeEvent(Event, NotificationEvent, FALSE);
    if (Irp != NULL)
    {
        IoSetCompletionRoutine(Irp, IrpComplete, Event, TRUE, TRUE, TRUE);
    }
    return Irp;
}

static
NTSTATUS
WaitIrp(
    _In_ PIRP Irp,
    _In_ PKEVENT Event,
    _In_ NTSTATUS Status)
{
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(Event, Executive, KernelMode, FALSE, NULL);
    }
    Status = Irp->IoStatus.Status;
    return Status;
}

static
NTSTATUS
AddListenBlock(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ HANDLE Engine,
    _Out_ PUINT32 CalloutId)
{
    FWPM_FILTER_CONDITION0 Condition;
    FWPM_SUBLAYER0 SubLayer;
    FWPM_CALLOUT0 Management;
    FWPS_CALLOUT3 Callout;
    FWPM_FILTER0 Filter;
    NTSTATUS Status;

    RtlZeroMemory(&Callout, sizeof(Callout));
    Callout.calloutKey = TEST_LISTEN_CALLOUT;
    Callout.classifyFn = ListenClassify;
    Callout.notifyFn = CalloutNotify;
    Status = FwpsCalloutRegister3(DeviceObject, &Callout, CalloutId);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlZeroMemory(&SubLayer, sizeof(SubLayer));
    SubLayer.subLayerKey = TEST_SUBLAYER;
    SubLayer.displayData.name = L"LiberNT WFP listen test sublayer";
    SubLayer.weight = 0x100;
    Status = FwpmSubLayerAdd0(Engine, &SubLayer, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlZeroMemory(&Management, sizeof(Management));
    Management.calloutKey = TEST_LISTEN_CALLOUT;
    Management.displayData.name = L"LiberNT WFP listen test callout";
    Management.applicableLayer = FWPM_LAYER_ALE_AUTH_LISTEN_V4;
    Status = FwpmCalloutAdd0(Engine, &Management, NULL, NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlZeroMemory(&Condition, sizeof(Condition));
    Condition.fieldKey = FWPM_CONDITION_IP_LOCAL_PORT;
    Condition.matchType = FWP_MATCH_EQUAL;
    Condition.conditionValue.type = FWP_UINT16;
    Condition.conditionValue.uint16 = WFPLISTEN_PORT;

    RtlZeroMemory(&Filter, sizeof(Filter));
    Filter.layerKey = FWPM_LAYER_ALE_AUTH_LISTEN_V4;
    Filter.subLayerKey = TEST_SUBLAYER;
    Filter.displayData.name = L"LiberNT WFP listen test filter";
    Filter.action.type = FWP_ACTION_CALLOUT_TERMINATING;
    Filter.action.calloutKey = TEST_LISTEN_CALLOUT;
    Filter.weight.type = FWP_EMPTY;
    Filter.numFilterConditions = 1;
    Filter.filterCondition = &Condition;
    return FwpmFilterAdd0(Engine, &Filter, NULL, NULL);
}

static
VOID
ResetIrp(PIRP Irp, PKEVENT Event)
{
    IoReuseIrp(Irp, STATUS_SUCCESS);
    KeClearEvent(Event);
    IoSetCompletionRoutine(Irp, IrpComplete, Event, TRUE, TRUE, TRUE);
}

static
PWSK_SOCKET
CreateListener(PWSK_PROVIDER_NPI Provider, ACCEPT_CONTEXT *Accepted, PIRP Irp, PKEVENT Event)
{
    NTSTATUS Status;
    ResetIrp(Irp, Event);
    Status = Provider->Dispatch->WskSocket(Provider->Client, AF_INET, SOCK_STREAM, IPPROTO_TCP,
                                           WSK_FLAG_LISTEN_SOCKET, Accepted, &ListenDispatch,
                                           NULL, NULL, NULL, Irp);
    Status = WaitIrp(Irp, Event, Status);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return NT_SUCCESS(Status) ? (PWSK_SOCKET)Irp->IoStatus.Information : NULL;
}

static
NTSTATUS
BindListener(PWSK_SOCKET Socket, PSOCKADDR Address, PIRP Irp, PKEVENT Event)
{
    const WSK_PROVIDER_LISTEN_DISPATCH *Dispatch = Socket->Dispatch;
    ResetIrp(Irp, Event);
    return WaitIrp(Irp, Event, Dispatch->WskBind(Socket, Address, 0, Irp));
}

static
NTSTATUS
SetListenerOption(PWSK_SOCKET Socket, ULONG Option, PVOID Value, SIZE_T Size, PIRP Irp, PKEVENT Event)
{
    const WSK_PROVIDER_LISTEN_DISPATCH *Dispatch = Socket->Dispatch;
    ResetIrp(Irp, Event);
    return WaitIrp(Irp, Event, Dispatch->WskControlSocket(Socket, WskSetOption, Option, SOL_SOCKET,
                                                          Size, Value, 0, NULL, NULL, Irp));
}

static
VOID
CloseListener(PWSK_SOCKET Socket, PIRP Irp, PKEVENT Event)
{
    const WSK_PROVIDER_LISTEN_DISPATCH *Dispatch = Socket->Dispatch;
    NTSTATUS Status;
    ResetIrp(Irp, Event);
    Status = WaitIrp(Irp, Event, Dispatch->WskCloseSocket(Socket, Irp));
    ok_eq_hex(Status, STATUS_SUCCESS);
}

static
PWSK_SOCKET
CheckListenerAccepts(PWSK_PROVIDER_NPI Provider, PSOCKADDR Address, ACCEPT_CONTEXT *Accepted,
                     PIRP Irp, PKEVENT Event)
{
    const WSK_PROVIDER_CONNECTION_DISPATCH *Dispatch;
    SOCKADDR_IN Local = {0};
    LARGE_INTEGER Timeout;
    NTSTATUS Status;
    PWSK_SOCKET Client;

    Local.sin_family = AF_INET;
    Local.sin_addr.s_addr = RtlUlongByteSwap(0x7f000001);
    ResetIrp(Irp, Event);
    Status = Provider->Dispatch->WskSocket(Provider->Client, AF_INET, SOCK_STREAM, IPPROTO_TCP,
                                           WSK_FLAG_CONNECTION_SOCKET, NULL, NULL, NULL, NULL, NULL, Irp);
    Status = WaitIrp(Irp, Event, Status);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return NULL;
    Client = (PWSK_SOCKET)Irp->IoStatus.Information;
    Dispatch = Client->Dispatch;
    ResetIrp(Irp, Event);
    Status = WaitIrp(Irp, Event, Dispatch->WskBind(Client, (PSOCKADDR)&Local, 0, Irp));
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ResetIrp(Irp, Event);
        Status = WaitIrp(Irp, Event, Dispatch->WskConnect(Client, Address, 0, Irp));
        if (Accepted->Retain)
            ok_eq_hex(Status, STATUS_SUCCESS);
        Timeout.QuadPart = -5 * 1000 * 1000 * 10LL;
        Status = KeWaitForSingleObject(&Accepted->Event, Executive, KernelMode, FALSE, &Timeout);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok_eq_long(AcceptEventCount, 1L);
    }
    return Client;
}

static
VOID
CheckAcceptedTransfer(PWSK_SOCKET Client, PWSK_SOCKET Accepted, PIRP Irp, PKEVENT Event)
{
    static UCHAR SendByte = 0xa7, ReceiveByte;
    const WSK_PROVIDER_CONNECTION_DISPATCH *ClientDispatch = Client->Dispatch;
    const WSK_PROVIDER_CONNECTION_DISPATCH *AcceptedDispatch = Accepted->Dispatch;
    WSK_BUF Buffer = {0};
    NTSTATUS Status;

    Buffer.Length = 1;
    Buffer.Mdl = IoAllocateMdl(&SendByte, 1, FALSE, FALSE, NULL);
    ok(Buffer.Mdl != NULL, "Failed to allocate send MDL\n");
    if (Buffer.Mdl == NULL)
        return;
    MmBuildMdlForNonPagedPool(Buffer.Mdl);
    ResetIrp(Irp, Event);
    Status = WaitIrp(Irp, Event, ClientDispatch->WskSend(Client, &Buffer, 0, Irp));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Irp->IoStatus.Information, 1);
    IoFreeMdl(Buffer.Mdl);
    if (!NT_SUCCESS(Status) || Irp->IoStatus.Information != 1)
        return;

    ReceiveByte = 0;
    Buffer.Mdl = IoAllocateMdl(&ReceiveByte, 1, FALSE, FALSE, NULL);
    ok(Buffer.Mdl != NULL, "Failed to allocate receive MDL\n");
    if (Buffer.Mdl == NULL)
        return;
    MmBuildMdlForNonPagedPool(Buffer.Mdl);
    ResetIrp(Irp, Event);
    Status = WaitIrp(Irp, Event, AcceptedDispatch->WskReceive(Accepted, &Buffer, 0, Irp));
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulongptr(Irp->IoStatus.Information, 1);
    ok_eq_hex(ReceiveByte, SendByte);
    IoFreeMdl(Buffer.Mdl);
}

static
VOID
TestRun(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PWSK_SOCKET Second;
    ULONG Reuse, FirstReuse;
    WSK_EVENT_CALLBACK_CONTROL Control;
    WSK_CLIENT_NPI ClientNpi;
    WSK_PROVIDER_NPI ProviderNpi;
    WSK_REGISTRATION Registration;
    FWPM_SESSION0 Session;
    PWSK_SOCKET Socket = NULL;
    SOCKADDR_IN Address;
    LARGE_INTEGER Delay;
    HANDLE Engine;
    UINT32 CalloutId = 0;
    KEVENT Event;
    ACCEPT_CONTEXT Accepted = {0};
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(&Session, sizeof(Session));
    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    Status = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Engine);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        return;
    }
    Status = AddListenBlock(DeviceObject, Engine, &CalloutId);
    ok_eq_hex(Status, STATUS_SUCCESS);

    ClientNpi.ClientContext = NULL;
    ClientNpi.Dispatch = &ClientDispatch;
    Status = WskRegister(&ClientNpi, &Registration);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        goto engine;
    }
    Status = WskCaptureProviderNPI(&Registration, WSK_INFINITE_WAIT, &ProviderNpi);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        goto deregister;
    }

    Irp = NewIrp(&Event);
    ok(Irp != NULL, "IoAllocateIrp failed\n");
    if (Irp == NULL)
    {
        goto release;
    }
    RtlZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_port = RtlUshortByteSwap(WFPLISTEN_PORT);
    Address.sin_addr.s_addr = RtlUlongByteSwap(0x7f000001);
    Control.NpiId = (PNPIID)&NPI_WSK_INTERFACE_ID;
    Control.EventMask = WSK_EVENT_ACCEPT;
    ListenClassifyCount = AcceptEventCount = 0;
    PermitListen = FALSE;
    Socket = CreateListener(&ProviderNpi, NULL, Irp, &Event);
    if (Socket == NULL)
        goto free_irp;
    Status = BindListener(Socket, (PSOCKADDR)&Address, Irp, &Event);
    ok_eq_hex(Status, STATUS_ACCESS_DENIED);
    Status = SetListenerOption(Socket, SO_WSK_EVENT_CALLBACK, &Control, sizeof(Control), Irp, &Event);
    ok_eq_hex(Status, STATUS_INVALID_DEVICE_STATE);
    Delay.QuadPart = -10 * 1000 * 1000;
    KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    ok_eq_long(ListenClassifyCount, 1L);
    ok_eq_long(AcceptEventCount, 0L);
    CloseListener(Socket, Irp, &Event);

    PermitListen = TRUE;
    for (FirstReuse = 0; FirstReuse <= 1; ++FirstReuse)
    {
        PWSK_SOCKET Client = NULL;

        ListenClassifyCount = AcceptEventCount = 0;
        Accepted.Retain = (FirstReuse != 0);
        KeInitializeEvent(&Accepted.Event, NotificationEvent, FALSE);
        Socket = CreateListener(&ProviderNpi, &Accepted, Irp, &Event);
        if (Socket == NULL)
            goto free_irp;
        Status = SetListenerOption(Socket, SO_WSK_EVENT_CALLBACK, &Control, sizeof(Control), Irp, &Event);
        ok_eq_hex(Status, STATUS_INVALID_DEVICE_STATE);
        if (FirstReuse)
        {
            Status = SetListenerOption(Socket, SO_REUSEADDR, &FirstReuse, sizeof(FirstReuse), Irp, &Event);
            ok_eq_hex(Status, STATUS_SUCCESS);
        }
        Status = BindListener(Socket, (PSOCKADDR)&Address, Irp, &Event);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (NT_SUCCESS(Status))
        {
            Status = SetListenerOption(Socket, SO_WSK_EVENT_CALLBACK, &Control, sizeof(Control), Irp, &Event);
            ok_eq_hex(Status, STATUS_SUCCESS);
            for (Reuse = 0; Reuse <= 1; ++Reuse)
            {
                Second = CreateListener(&ProviderNpi, NULL, Irp, &Event);
                if (Second == NULL)
                    break;
                if (Reuse != 0)
                {
                    Status = SetListenerOption(Second, SO_REUSEADDR, &Reuse, sizeof(Reuse), Irp, &Event);
                    ok_eq_hex(Status, STATUS_SUCCESS);
                }
                Status = BindListener(Second, (PSOCKADDR)&Address, Irp, &Event);
                if (FirstReuse && Reuse)
                {
                    ok_eq_hex(Status, STATUS_SUCCESS);
                    ok_eq_long(ListenClassifyCount, 2L);
                }
                else
                {
                    ok_eq_hex(Status, STATUS_SHARING_VIOLATION);
                    ok_eq_long(ListenClassifyCount, 1L);
                }
                CloseListener(Second, Irp, &Event);
            }
            Client = CheckListenerAccepts(&ProviderNpi, (PSOCKADDR)&Address, &Accepted, Irp, &Event);
            if (Client != NULL && !Accepted.Retain)
            {
                CloseListener(Client, Irp, &Event);
                Client = NULL;
            }
        }
        CloseListener(Socket, Irp, &Event);
        if (Accepted.Retain && Client != NULL)
        {
            ok(Accepted.Socket != NULL, "Missing accepted socket after listener close\n");
            if (Accepted.Socket != NULL)
                CheckAcceptedTransfer(Client, Accepted.Socket, Irp, &Event);
        }
        if (Accepted.Socket != NULL)
            CloseListener(Accepted.Socket, Irp, &Event);
        if (Client != NULL)
            CloseListener(Client, Irp, &Event);
    }
free_irp:
    IoFreeIrp(Irp);

release:
    WskReleaseProviderNPI(&Registration);
deregister:
    WskDeregister(&Registration);
engine:
    Status = FwpmEngineClose0(Engine);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (CalloutId != 0)
    {
        Status = FwpsCalloutUnregisterById0(CalloutId);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
}

NTSTATUS
TestEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PCUNICODE_STRING RegistryPath,
    OUT PCWSTR *DeviceName,
    IN OUT INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    *DeviceName = L"WfpListen";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
}

static
NTSTATUS
TestMessageHandler(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG ControlCode,
    IN PVOID Buffer OPTIONAL,
    IN SIZE_T InLength,
    IN OUT PSIZE_T OutLength)
{
    UNREFERENCED_PARAMETER(Buffer);
    UNREFERENCED_PARAMETER(InLength);
    UNREFERENCED_PARAMETER(OutLength);

    if (ControlCode != IOCTL_WFPLISTEN_RUN)
    {
        return STATUS_NOT_SUPPORTED;
    }

    TestRun(DeviceObject);
    return STATUS_SUCCESS;
}
