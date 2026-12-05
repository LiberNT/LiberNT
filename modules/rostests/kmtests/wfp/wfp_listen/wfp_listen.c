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
DEFINE_GUID(TEST_HISTORY_SUBLAYER, 0x3e8d2a61, 0x5c7b, 0x4f19, 0xa2, 0x46, 0x0b, 0x9c, 0x7d, 0x13, 0xe5, 0x23);

static KMT_MESSAGE_HANDLER TestMessageHandler;

static volatile LONG ListenClassifyCount;
static volatile LONG HistoryClassifyCount;
static volatile LONG AcceptEventCount;
static DECLSPEC_ALIGN(8) volatile LONG64 RetainedClassifyHandle;
static HANDLE RedirectV6Engine;
static UINT32 RedirectV6CalloutId;
static volatile LONG RedirectV6Count;

static
VOID
RedirectV6Classify(
    _In_opt_ const VOID *ClassifyContext,
    _In_ const FWPS_FILTER3 *Filter,
    _Inout_ FWPS_CLASSIFY_OUT0 *ClassifyOut)
{
    UINT64 Handle;
    PVOID Data = NULL;
    NTSTATUS Status;

    InterlockedIncrement(&RedirectV6Count);
    ClassifyOut->actionType = FWP_ACTION_CONTINUE;
    ok(ClassifyContext != NULL, "Missing IPv6 bind context\n");
    if (ClassifyContext == NULL)
        return;

    Status = FwpsAcquireClassifyHandle0((PVOID)ClassifyContext, 0, &Handle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Status = FwpsAcquireWritableLayerDataPointer0(Handle, Filter->filterId, 0, &Data, ClassifyOut);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && Data != NULL)
    {
        FWPS_BIND_REQUEST0 *Request = Data;
        SOCKADDR_IN6 *Local = (SOCKADDR_IN6 *)&Request->localAddressAndPort;
        const IN6_ADDR Any = {0};

        ok_eq_uint(Local->sin6_family, AF_INET6);
        ok_eq_uint(Local->sin6_port, RtlUshortByteSwap(WFPLISTEN_PORT));
        ok(RtlEqualMemory(&Local->sin6_addr, &Any, sizeof(Any)), "Expected an IPv6 wildcard\n");
        Local->sin6_addr.u.Byte[15] = 1;
        Local->sin6_port = RtlUshortByteSwap(WFPLISTEN_REDIRECT_PORT);
        FwpsApplyModifiedLayerData0(Handle, Request, 0);
        ClassifyOut->actionType = FWP_ACTION_PERMIT;
    }
    FwpsReleaseClassifyHandle0(Handle);
}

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
    UNREFERENCED_PARAMETER(FlowContext);

    if (Values->layerId == FWPS_LAYER_ALE_BIND_REDIRECT_V6)
    {
        RedirectV6Classify(ClassifyContext, Filter, ClassifyOut);
        return;
    }

    if (Filter->context == 1)
    {
        const FWPS_BIND_REQUEST0 *Request = LayerData;
        const SOCKADDR_IN *Current;
        const SOCKADDR_IN *Previous;

        ClassifyOut->actionType = FWP_ACTION_CONTINUE;
        if (Request == NULL)
            return;
        Current = (const SOCKADDR_IN *)&Request->localAddressAndPort;
        if (Current->sin_family != AF_INET || Current->sin_port != RtlUshortByteSwap(WFPLISTEN_REDIRECT_PORT))
            return;

        InterlockedIncrement(&HistoryClassifyCount);
        ok(Request->previousVersion != NULL, "Second filter did not receive previous bind data\n");
        if (Request->previousVersion != NULL)
        {
            Previous = (const SOCKADDR_IN *)&Request->previousVersion->localAddressAndPort;
            ok_eq_uint(Previous->sin_family, AF_INET);
            ok_eq_hex(Previous->sin_addr.s_addr, RtlUlongByteSwap(0x7f000001));
            ok_eq_uint(Previous->sin_port, RtlUshortByteSwap(WFPLISTEN_PORT));
        }
        return;
    }

    InterlockedIncrement(&ListenClassifyCount);
    if (Values->layerId == FWPS_LAYER_ALE_BIND_REDIRECT_V4)
    {
        UINT64 Handle, Second;
        PVOID WritableData = NULL;
        NTSTATUS Status;

        const FWP_VALUE0 *AppId = &Values->incomingValue[FWPS_FIELD_ALE_BIND_REDIRECT_V4_ALE_APP_ID].value;
        const FWP_VALUE0 *Package = &Values->incomingValue[FWPS_FIELD_ALE_BIND_REDIRECT_V4_ALE_PACKAGE_ID].value;

        ok_eq_hex(Metadata->currentMetadataValues, FWPS_METADATA_FIELD_TOKEN |
                  FWPS_METADATA_FIELD_PROCESS_ID | FWPS_METADATA_FIELD_TRANSPORT_ENDPOINT_HANDLE);
        ok(Metadata->token != 0, "missing token for System bind\n");
        ok(Metadata->processId == (ULONG_PTR)PsGetProcessId(PsInitialSystemProcess),
           "unexpected owner of kernel socket\n");
        ok(Metadata->processPath == NULL, "unexpected process path for System\n");
        ok(AppId->type == FWP_BYTE_BLOB_TYPE && AppId->byteBlob && AppId->byteBlob->data &&
           AppId->byteBlob->size == sizeof(L"System") &&
           RtlEqualMemory(AppId->byteBlob->data, L"System", sizeof(L"System")),
           "unexpected System app ID\n");
        ok(Package->type == FWP_SID && Package->sid && RtlEqualSid(Package->sid, SeExports->SeNullSid),
           "unexpected package SID for System\n");
        ok(LayerData != NULL, "missing bind request\n");
        if (LayerData != NULL)
        {
            const FWPS_BIND_REQUEST0 *Request = LayerData;
            const SOCKADDR_IN *Local = (const SOCKADDR_IN *)&Request->localAddressAndPort;
            ok_eq_uint(Local->sin_family, AF_INET);
            ok_eq_hex(Local->sin_addr.s_addr, RtlUlongByteSwap(0x7f000001));
            ok_eq_uint(Local->sin_port, RtlUshortByteSwap(WFPLISTEN_PORT));
        }
        ClassifyOut->actionType = FWP_ACTION_CONTINUE;
        ok(ClassifyContext != NULL, "missing bind classification context\n");
        if (ClassifyContext != NULL)
        {
            Status = FwpsAcquireClassifyHandle0((PVOID)ClassifyContext, 0, &Handle);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                Status = FwpsAcquireClassifyHandle0((PVOID)ClassifyContext, 0, &Second);
                ok_eq_hex(Status, STATUS_SUCCESS);
                if (NT_SUCCESS(Status))
                {
                    ok(Handle != Second, "Repeated acquire returned the same handle\n");
                    FwpsReleaseClassifyHandle0(Second);
                }
                Status = FwpsAcquireWritableLayerDataPointer0(Handle, Filter->filterId, 0,
                                                            &WritableData, ClassifyOut);
                ok_eq_hex(Status, STATUS_SUCCESS);
                if (NT_SUCCESS(Status) && WritableData != NULL)
                {
                    FWPS_BIND_REQUEST0 *Writable = WritableData;
                    SOCKADDR_IN *Local = (SOCKADDR_IN *)&Writable->localAddressAndPort;

                    ok_eq_hex(ClassifyOut->actionType, FWP_ACTION_BLOCK);
                    ok(!(ClassifyOut->rights & FWPS_RIGHT_ACTION_WRITE),
                       "writable acquire left action-write rights set\n");
                    Local->sin_port = RtlUshortByteSwap(WFPLISTEN_REDIRECT_PORT);
                    FwpsApplyModifiedLayerData0(Handle, Writable, 0);
                    ClassifyOut->actionType = FWP_ACTION_PERMIT;
                }
                ok(WritableData != NULL, "writable bind data was not supplied\n");
                if (InterlockedCompareExchange64(&RetainedClassifyHandle, Handle, 0) != 0)
                    FwpsReleaseClassifyHandle0(Handle);
            }
        }
        return;
    }
    ClassifyOut->actionType = FWP_ACTION_BLOCK;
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
    UNREFERENCED_PARAMETER(SocketContext);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(LocalAddress);
    UNREFERENCED_PARAMETER(RemoteAddress);
    UNREFERENCED_PARAMETER(AcceptSocket);

    InterlockedIncrement(&AcceptEventCount);
    *AcceptSocketContext = NULL;
    *AcceptSocketDispatch = NULL;
    return STATUS_REQUEST_NOT_ACCEPTED;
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
AddListenFilter(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ HANDLE Engine,
    _In_ const GUID *Layer,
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
    Management.applicableLayer = *Layer;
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
    Filter.layerKey = Management.applicableLayer;
    Filter.subLayerKey = TEST_SUBLAYER;
    Filter.displayData.name = L"LiberNT WFP listen test filter";
    Filter.action.type = FWP_ACTION_CALLOUT_TERMINATING;
    Filter.action.calloutKey = TEST_LISTEN_CALLOUT;
    Filter.weight.type = FWP_EMPTY;
    Filter.numFilterConditions = 1;
    Filter.filterCondition = &Condition;
    Status = FwpmFilterAdd0(Engine, &Filter, NULL, NULL);
    if (!NT_SUCCESS(Status) || !IsEqualGUID(Layer, &FWPM_LAYER_ALE_BIND_REDIRECT_V4))
        return Status;

    SubLayer.subLayerKey = TEST_HISTORY_SUBLAYER;
    SubLayer.weight--;
    Status = FwpmSubLayerAdd0(Engine, &SubLayer, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Condition.fieldKey = FWPM_CONDITION_IP_PROTOCOL;
    Condition.conditionValue.type = FWP_UINT8;
    Condition.conditionValue.uint8 = IPPROTO_TCP;
    Filter.subLayerKey = TEST_HISTORY_SUBLAYER;
    Filter.action.type = FWP_ACTION_CALLOUT_INSPECTION;
    Filter.rawContext = 1;
    return FwpmFilterAdd0(Engine, &Filter, NULL, NULL);
}

static
VOID
TestRun(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN Redirect)
{
    const WSK_PROVIDER_LISTEN_DISPATCH *Dispatch;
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
    UINT64 Handle;
    KEVENT Event;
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
    InterlockedExchange(&ListenClassifyCount, 0);
    InterlockedExchange(&HistoryClassifyCount, 0);
    InterlockedExchange(&AcceptEventCount, 0);
    Status = AddListenFilter(DeviceObject, Engine,
                             Redirect ? &FWPM_LAYER_ALE_BIND_REDIRECT_V4 : &FWPM_LAYER_ALE_AUTH_LISTEN_V4,
                             &CalloutId);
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
    Status = ProviderNpi.Dispatch->WskSocket(ProviderNpi.Client, AF_INET, SOCK_STREAM, IPPROTO_TCP,
                                             WSK_FLAG_LISTEN_SOCKET, NULL, &ListenDispatch,
                                             NULL, NULL, NULL, Irp);
    Status = WaitIrp(Irp, &Event, Status);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Socket = (PWSK_SOCKET)Irp->IoStatus.Information;
    }
    IoFreeIrp(Irp);
    if (Socket == NULL)
    {
        goto release;
    }
    Dispatch = Socket->Dispatch;

    RtlZeroMemory(&Address, sizeof(Address));
    Address.sin_family = AF_INET;
    Address.sin_port = RtlUshortByteSwap(WFPLISTEN_PORT);
    Address.sin_addr.s_addr = RtlUlongByteSwap(0x7f000001);
    Irp = NewIrp(&Event);
    if (Irp != NULL)
    {
        Status = Dispatch->WskBind(Socket, (PSOCKADDR)&Address, 0, Irp);
        Status = WaitIrp(Irp, &Event, Status);
        ok_eq_hex(Status, STATUS_SUCCESS);
        IoFreeIrp(Irp);
    }

    if (Redirect)
    {
        Irp = NewIrp(&Event);
        ok(Irp != NULL, "IoAllocateIrp failed for redirected address query\n");
        if (Irp != NULL)
        {
            RtlZeroMemory(&Address, sizeof(Address));
            Status = Dispatch->WskGetLocalAddress(Socket, (PSOCKADDR)&Address, Irp);
            Status = WaitIrp(Irp, &Event, Status);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                ok_eq_uint(Address.sin_family, AF_INET);
                ok_eq_hex(Address.sin_addr.s_addr, RtlUlongByteSwap(0x7f000001));
                ok_eq_uint(Address.sin_port, RtlUshortByteSwap(WFPLISTEN_REDIRECT_PORT));
            }
            IoFreeIrp(Irp);
        }
    }

    Control.NpiId = (PNPIID)&NPI_WSK_INTERFACE_ID;
    Control.EventMask = WSK_EVENT_ACCEPT;
    Irp = NewIrp(&Event);
    if (Irp != NULL)
    {
        Status = Dispatch->WskControlSocket(Socket, WskSetOption, SO_WSK_EVENT_CALLBACK, SOL_SOCKET,
                                            sizeof(Control), &Control, 0, NULL, NULL, Irp);
        Status = WaitIrp(Irp, &Event, Status);
        ok_eq_hex(Status, STATUS_SUCCESS);
        IoFreeIrp(Irp);
    }

    Delay.QuadPart = -10 * 1000 * 1000;
    KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    ok_eq_long(ListenClassifyCount, 1L);
    if (Redirect)
        ok_eq_long(HistoryClassifyCount, 1L);
    ok_eq_long(AcceptEventCount, 0L);

    Irp = NewIrp(&Event);
    if (Irp != NULL)
    {
        Status = Dispatch->WskCloseSocket(Socket, Irp);
        Status = WaitIrp(Irp, &Event, Status);
        ok_eq_hex(Status, STATUS_SUCCESS);
        IoFreeIrp(Irp);
    }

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
    if (Redirect)
    {
        Handle = InterlockedExchange64(&RetainedClassifyHandle, 0);
        ok(Handle != 0, "bind did not leave a classification handle to release\n");
        if (Handle != 0)
            FwpsReleaseClassifyHandle0(Handle);
    }
}

static
VOID
StopRedirectV6(VOID)
{
    if (RedirectV6Engine != NULL)
    {
        ok_eq_hex(FwpmEngineClose0(RedirectV6Engine), STATUS_SUCCESS);
        RedirectV6Engine = NULL;
    }
    if (RedirectV6CalloutId != 0)
    {
        ok_eq_hex(FwpsCalloutUnregisterById0(RedirectV6CalloutId), STATUS_SUCCESS);
        RedirectV6CalloutId = 0;
    }
}

static
NTSTATUS
StartRedirectV6(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    FWPM_SESSION0 Session = {0};
    NTSTATUS Status;

    if (RedirectV6Engine != NULL)
        return STATUS_INVALID_DEVICE_STATE;

    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    Status = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &RedirectV6Engine);
    if (!NT_SUCCESS(Status))
        return Status;

    InterlockedExchange(&RedirectV6Count, 0);
    Status = AddListenFilter(DeviceObject, RedirectV6Engine, &FWPM_LAYER_ALE_BIND_REDIRECT_V6,
                             &RedirectV6CalloutId);
    if (!NT_SUCCESS(Status))
        StopRedirectV6();
    return Status;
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
    StopRedirectV6();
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

    if (ControlCode == IOCTL_WFPLISTEN_START_REDIRECT_V6)
        return StartRedirectV6(DeviceObject);
    if (ControlCode == IOCTL_WFPLISTEN_STOP_REDIRECT_V6)
    {
        StopRedirectV6();
        ok_eq_long(RedirectV6Count, 1L);
        return STATUS_SUCCESS;
    }

    if (ControlCode != IOCTL_WFPLISTEN_RUN && ControlCode != IOCTL_WFPLISTEN_BIND_REDIRECT)
    {
        return STATUS_NOT_SUPPORTED;
    }

    TestRun(DeviceObject, ControlCode == IOCTL_WFPLISTEN_BIND_REDIRECT);
    return STATUS_SUCCESS;
}
