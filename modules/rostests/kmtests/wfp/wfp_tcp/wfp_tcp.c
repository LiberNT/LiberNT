/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Windows Filtering Platform stream callout test
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <ndis.h>
#include <initguid.h>
#include <fwpsk.h>
#include <fwpmk.h>
#include <aux_klib.h>

#define NDEBUG
#include <debug.h>

#include "wfp_tcp.h"

#define MAX_EVENTS 48

DEFINE_GUID(TEST_SUBLAYER, 0x7c5a6f31, 0x2b4d, 0x4e8a, 0x91, 0x33, 0x5d, 0x0e, 0x61, 0xa2, 0xc4, 0x11);
DEFINE_GUID(TEST_FLOW_CALLOUT, 0x7c5a6f31, 0x2b4d, 0x4e8a, 0x91, 0x33, 0x5d, 0x0e, 0x61, 0xa2, 0xc4, 0x12);
DEFINE_GUID(TEST_STREAM_CALLOUT, 0x7c5a6f31, 0x2b4d, 0x4e8a, 0x91, 0x33, 0x5d, 0x0e, 0x61, 0xa2, 0xc4, 0x13);
DEFINE_GUID(TEST_PROXY_SUBLAYER, 0x7c5a6f31, 0x2b4d, 0x4e8a, 0x91, 0x33, 0x5d, 0x0e, 0x61, 0xa2, 0xc4, 0x14);
DEFINE_GUID(TEST_PROXY_CALLOUT, 0x7c5a6f31, 0x2b4d, 0x4e8a, 0x91, 0x33, 0x5d, 0x0e, 0x61, 0xa2, 0xc4, 0x15);

#define MAX_PROXIED 16
#define PROXY_TAG 'xPfW'

typedef struct _PROXY_PACKET
{
    PMDL Mdl;
    PNET_BUFFER_LIST NetBufferList;
    UCHAR Data[16];
} PROXY_PACKET, *PPROXY_PACKET;

typedef struct _PROXY_EVENT
{
    UINT32 StreamFlags;
    SIZE_T DataLength;
    NTSTATUS InjectStatus;
} PROXY_EVENT, *PPROXY_EVENT;

typedef struct _PROXY_HELD
{
    UINT64 FlowHandle;
    SIZE_T Length;
    UCHAR Data[16];
} PROXY_HELD, *PPROXY_HELD;

#define PROXY_MODE_INJECT 1
#define PROXY_MODE_DEFER_SEND 2
#define PROXY_MODE_CLONE 3
#define PROXY_MODE_HOLD_DATA 4
#define PROXY_MODE_HOLD_ALL 5
#define PROXY_MODE_HOLD_SEND 6
#define PROXY_MODE_HOLD_SEND_DATA 7

typedef struct _WFP_EVENT
{
    UINT16 LayerId;
    UINT32 Direction;
    UINT32 LocalAddress;
    UINT32 RemoteAddress;
    UINT16 LocalPort;
    UINT16 RemotePort;
    UINT8 Protocol;
    UINT32 Flags;
    UINT32 Metadata;
    UINT32 MetadataFlags;
    UINT64 FlowHandle;
    UINT64 EndpointHandle;
    ULONG Compartment;
    KIRQL Irql;
    UINT64 FlowContext;
    UINT64 FilterContext;
    UINT32 FilterAction;
    UINT32 Rights;
    UINT32 Action;
    NTSTATUS AssociateStatus;
    BOOLEAN HasLayerData;
    BOOLEAN HasPath;
    UINT32 StreamFlags;
    SIZE_T DataLength;
    SIZE_T Copied;
    UCHAR Data[8];
    NTSTATUS CloneStatus;
    SIZE_T CloneLength;
    BOOLEAN HasClone;
    BOOLEAN CloneHasParent;
    LONG CloneAdded;
    LONG CloneDiscarded;
    LONG CloneFreed;
    NTSTATUS SourceStatus;
    NTSTATUS AgainStatus;
    BOOLEAN HasBuffer;
    BOOLEAN HasMdl;
    UCHAR CloneData[sizeof("REPLY001-and-more") - 1];
    BOOLEAN HasChain;
    BOOLEAN HasOffset;
    SIZE_T StreamOffset;
    SIZE_T MissedBytes;
    UINT32 BytesRequired;
    SIZE_T BytesEnforced;
    UINT32 StreamAction;
    ULONG Values;
    BOOLEAN ValuesValid;
} WFP_EVENT, *PWFP_EVENT;

static KMT_MESSAGE_HANDLER TestMessageHandler;

static HANDLE EngineHandle;
static UINT32 FlowCalloutId, StreamCalloutId;
static WFP_EVENT Events[MAX_EVENTS];
static PNET_BUFFER_LIST HeldClone;
static PNET_BUFFER_LIST HeldList;
static NTSTATUS HeldListStatus;
static volatile LONG HeldListReused;
static UINT64 RetainFilterId;
static volatile LONG EventCount;
static volatile LONG SliceCount;
static volatile LONG FlowDeleteCount;
static volatile LONG FlowCount;
static UINT16 ClientPort;
static UINT64 FlowHandles[2];
static PDRIVER_OBJECT TestDriverObject;
static UINT32 ProxyCalloutId;
static HANDLE InjectionHandle;
static NDIS_HANDLE GenericObject;
static NDIS_HANDLE NblPool;
static volatile LONG ProxyMode;
static volatile LONG DropCount;
static UINT32 DropFlags;
static UINT64 DropFilterId;
static PROXY_EVENT ProxyEvents[MAX_PROXIED];
static volatile LONG ProxyCount;
static volatile LONG ProxyPending;
static volatile LONG CompleteCount;
static NTSTATUS CompleteStatus[MAX_PROXIED];
static KEVENT ProxyIdle;
static PROXY_HELD ProxyHeld[2];
static KEVENT ProxyEnded;
static KEVENT ProxyHasData;
static volatile LONG FloodCompleted;
static volatile LONG FloodFailed;

static
BOOLEAN
IsNumber(
    _In_ const FWPS_INCOMING_VALUES0 *Values,
    _In_ ULONG Field,
    _In_ FWP_DATA_TYPE Type,
    _In_ UINT64 Expected)
{
    const FWP_VALUE0 *Value = &Values->incomingValue[Field].value;

    if (Field >= Values->valueCount || Value->type != Type)
    {
        return FALSE;
    }
    return Type == FWP_UINT8 ? Value->uint8 == Expected : Value->uint32 == Expected;
}

static
BOOLEAN
IsType(
    _In_ const FWPS_INCOMING_VALUES0 *Values,
    _In_ ULONG Field,
    _In_ FWP_DATA_TYPE Type)
{
    return Field < Values->valueCount && Values->incomingValue[Field].value.type == Type;
}

static
PWFP_EVENT
NewEvent(
    _In_ const FWPS_INCOMING_VALUES0 *Values,
    _In_ const FWPS_INCOMING_METADATA_VALUES0 *Metadata,
    _In_ const FWPS_FILTER3 *Filter,
    _In_ UINT64 FlowContext,
    _In_ const FWPS_CLASSIFY_OUT0 *ClassifyOut,
    _In_opt_ PVOID LayerData)
{
    LONG Index = InterlockedIncrement(&EventCount) - 1;
    PWFP_EVENT Event;

    if (Index >= MAX_EVENTS)
    {
        return NULL;
    }

    Event = &Events[Index];
    RtlZeroMemory(Event, sizeof(*Event));
    Event->LayerId = Values->layerId;
    Event->Values = Values->valueCount;
    Event->Metadata = Metadata->currentMetadataValues;
    Event->MetadataFlags = Metadata->flags;
    Event->FlowHandle = Metadata->flowHandle;
    Event->EndpointHandle = Metadata->transportEndpointHandle;
    Event->Compartment = Metadata->compartmentId;
    Event->Irql = KeGetCurrentIrql();
    Event->FlowContext = FlowContext;
    Event->FilterContext = Filter->context;
    Event->FilterAction = Filter->action.type;
    Event->Rights = ClassifyOut->rights;
    Event->Action = ClassifyOut->actionType;
    Event->HasLayerData = (LayerData != NULL);
    Event->HasPath = FWPS_IS_METADATA_FIELD_PRESENT(Metadata, FWPS_METADATA_FIELD_PROCESS_PATH) &&
                     Metadata->processPath != NULL && Metadata->processPath->size != 0;
    return Event;
}

static
VOID
NTAPI
FlowClassify(
    _In_ const FWPS_INCOMING_VALUES0 *Values,
    _In_ const FWPS_INCOMING_METADATA_VALUES0 *Metadata,
    _Inout_opt_ PVOID LayerData,
    _In_opt_ const void *ClassifyContext,
    _In_ const FWPS_FILTER3 *Filter,
    _In_ UINT64 FlowContext,
    _Inout_ FWPS_CLASSIFY_OUT0 *ClassifyOut)
{
    PWFP_EVENT Event = NewEvent(Values, Metadata, Filter, FlowContext, ClassifyOut, LayerData);

    UNREFERENCED_PARAMETER(ClassifyContext);

    if (Event != NULL)
    {
        Event->Direction = Values->incomingValue[FWPS_FIELD_ALE_FLOW_ESTABLISHED_V4_DIRECTION].value.uint32;
        Event->LocalAddress = Values->incomingValue[FWPS_FIELD_ALE_FLOW_ESTABLISHED_V4_IP_LOCAL_ADDRESS].value.uint32;
        Event->RemoteAddress = Values->incomingValue[FWPS_FIELD_ALE_FLOW_ESTABLISHED_V4_IP_REMOTE_ADDRESS].value.uint32;
        Event->LocalPort = Values->incomingValue[FWPS_FIELD_ALE_FLOW_ESTABLISHED_V4_IP_LOCAL_PORT].value.uint16;
        Event->RemotePort = Values->incomingValue[FWPS_FIELD_ALE_FLOW_ESTABLISHED_V4_IP_REMOTE_PORT].value.uint16;
        Event->Protocol = Values->incomingValue[FWPS_FIELD_ALE_FLOW_ESTABLISHED_V4_IP_PROTOCOL].value.uint8;
        Event->Flags = Values->incomingValue[FWPS_FIELD_ALE_FLOW_ESTABLISHED_V4_FLAGS].value.uint32;
        if (FWPS_IS_METADATA_FIELD_PRESENT(Metadata, FWPS_METADATA_FIELD_FLOW_HANDLE))
        {
            Event->AssociateStatus = FwpsFlowAssociateContext0(Metadata->flowHandle,
                                                               FWPS_LAYER_STREAM_V4,
                                                               StreamCalloutId,
                                                               0x2000 + Event->RemotePort);
            if (NT_SUCCESS(Event->AssociateStatus))
            {
                InterlockedIncrement(&FlowCount);
            }
            if (ProxyMode &&
                NT_SUCCESS(FwpsFlowAssociateContext0(Metadata->flowHandle,
                                                     FWPS_LAYER_STREAM_V4,
                                                     ProxyCalloutId,
                                                     0x3000 + Event->RemotePort)))
            {
                InterlockedIncrement(&FlowCount);
            }
        }
    }

    ClassifyOut->actionType = FWP_ACTION_PERMIT;
    if (Filter->flags & FWPS_FILTER_FLAG_CLEAR_ACTION_RIGHT)
    {
        ClassifyOut->rights &= ~FWPS_RIGHT_ACTION_WRITE;
    }
}

static
NTSTATUS
ReadStreamClone(PNET_BUFFER_LIST Chain, PWFP_EVENT Event)
{
    NET_BUFFER_LIST *List;
    NET_BUFFER *Buffer;
    UCHAR Storage[sizeof(Event->CloneData)];
    UCHAR *Bytes;
    ULONG Length;

    Event->CloneLength = 0;
    for (List = Chain; List != NULL; List = NET_BUFFER_LIST_NEXT_NBL(List))
    {
        for (Buffer = NET_BUFFER_LIST_FIRST_NB(List); Buffer != NULL; Buffer = NET_BUFFER_NEXT_NB(Buffer))
        {
            Length = NET_BUFFER_DATA_LENGTH(Buffer);
            if (Length == 0)
                continue;
            if (Length > sizeof(Event->CloneData) - Event->CloneLength)
                return STATUS_BUFFER_OVERFLOW;
            Bytes = NdisGetDataBuffer(Buffer, Length, Storage, 1, 0);
            if (Bytes == NULL)
                return STATUS_INSUFFICIENT_RESOURCES;
            RtlCopyMemory(Event->CloneData + Event->CloneLength, Bytes, Length);
            Event->CloneLength += Length;
        }
    }
    return STATUS_SUCCESS;
}

static
VOID
CaptureStreamClone(FWPS_STREAM_DATA0 *Data, PWFP_EVENT Event)
{
    NET_BUFFER_LIST *Chain = NULL, *Again = NULL;
    LONG Children = Data->netBufferListChain != NULL ? Data->netBufferListChain->ChildRefCount : 0;

    Event->CloneStatus = FwpsCloneStreamData0(Data, NULL, NULL, 0, &Chain);
    if (!NT_SUCCESS(Event->CloneStatus))
        return;
    Event->HasClone = (Chain != NULL);
    Event->CloneStatus = ReadStreamClone(Chain, Event);
    if (Chain == NULL)
        return;
    Event->CloneHasParent = Chain->ParentNetBufferList == Data->netBufferListChain;
    Event->CloneAdded = Data->netBufferListChain->ChildRefCount - Children;
    FwpsDiscardClonedStreamData0(Chain, 0, KeGetCurrentIrql() == DISPATCH_LEVEL);
    Event->CloneDiscarded = Data->netBufferListChain->ChildRefCount - Children;

    Children = Data->netBufferListChain->ChildRefCount;
    if (NT_SUCCESS(FwpsCloneStreamData0(Data, NULL, NULL, 0, &Chain)) && Chain != NULL)
    {
        Event->AgainStatus = FwpsAllocateCloneNetBufferList0(Chain, NULL, NULL, 0, &Again);
        if (NT_SUCCESS(Event->AgainStatus))
            FwpsFreeCloneNetBufferList0(Again, 0);
        while (Chain != NULL)
        {
            Again = NET_BUFFER_LIST_NEXT_NBL(Chain);
            NET_BUFFER_LIST_NEXT_NBL(Chain) = NULL;
            FwpsFreeCloneNetBufferList0(Chain, 0);
            Chain = Again;
        }
    }
    Event->CloneFreed = Data->netBufferListChain->ChildRefCount - Children;

    Event->SourceStatus = FwpsAllocateCloneNetBufferList0(Data->netBufferListChain, NULL, NULL, 0, &Again);
    if (NT_SUCCESS(Event->SourceStatus))
        FwpsFreeCloneNetBufferList0(Again, 0);
}

static
VOID
CheckStreamSlice(
    _In_ const FWPS_STREAM_DATA0 *Data,
    _In_ const WFP_EVENT *Original)
{
    FWPS_STREAM_DATA0 Slice = *Data;
    WFP_EVENT Clone = {0};
    UCHAR CopiedData[3];
    SIZE_T Copied = 0;
    ULONG Available;

    if (Original->Copied < sizeof(CopiedData) + 1 || Slice.dataOffset.mdl == NULL)
        return;
    Available = MmGetMdlByteCount(Slice.dataOffset.mdl);
    if (Slice.dataOffset.mdlOffset >= Available ||
        Available - Slice.dataOffset.mdlOffset < sizeof(CopiedData) + 1)
        return;

    InterlockedIncrement(&SliceCount);
    Slice.dataOffset.mdlOffset++;
    Slice.dataLength = sizeof(CopiedData);
    FwpsCopyStreamDataToBuffer0(&Slice, CopiedData, sizeof(CopiedData), &Copied);
    ok(Copied == sizeof(CopiedData) && RtlEqualMemory(CopiedData, Original->Data + 1, Copied),
       "stream slice copy returned %Iu bytes\n", Copied);

    /* Moving the MDL cursor changes CopyStreamData. Windows still clones the
       original NET_BUFFER prefix, trimmed to the requested stream length. */
    CaptureStreamClone(&Slice, &Clone);
    ok(Clone.CloneStatus == STATUS_SUCCESS && Clone.CloneLength == sizeof(CopiedData) &&
       RtlEqualMemory(Clone.CloneData, Original->Data, sizeof(CopiedData)),
       "stream slice clone returned %08lx with %Iu bytes\n", Clone.CloneStatus, Clone.CloneLength);
}

static
VOID
NTAPI
StreamClassify(
    _In_ const FWPS_INCOMING_VALUES0 *Values,
    _In_ const FWPS_INCOMING_METADATA_VALUES0 *Metadata,
    _Inout_opt_ PVOID LayerData,
    _In_opt_ const void *ClassifyContext,
    _In_ const FWPS_FILTER3 *Filter,
    _In_ UINT64 FlowContext,
    _Inout_ FWPS_CLASSIFY_OUT0 *ClassifyOut)
{
    PWFP_EVENT Event;
    FWPS_STREAM_CALLOUT_IO_PACKET0 *Packet = LayerData;
    FWPS_STREAM_DATA0 *Data;

    UNREFERENCED_PARAMETER(ClassifyContext);

    if (Filter->context == 4)
    {
        UCHAR Marker[8];
        SIZE_T Copied = 0;
        PNET_BUFFER_LIST Clone = NULL;

        ClassifyOut->actionType = FWP_ACTION_CONTINUE;
        if (HeldList != NULL && Packet != NULL && Packet->streamData != NULL &&
            Packet->streamData->netBufferListChain == HeldList->ParentNetBufferList)
        {
            InterlockedIncrement(&HeldListReused);
        }
        if (Values->incomingValue[FWPS_FIELD_STREAM_V4_IP_LOCAL_PORT].value.uint16 != ClientPort ||
            Values->incomingValue[FWPS_FIELD_STREAM_V4_IP_REMOTE_ADDRESS].value.uint32 != 0x7f000001 ||
            !(ClassifyOut->rights & FWPS_RIGHT_ACTION_WRITE) || Packet == NULL ||
            Packet->streamData == NULL || !(Packet->streamData->flags & FWPS_STREAM_FLAG_SEND) ||
            Packet->streamData->dataLength != sizeof(Marker))
            return;
        FwpsCopyStreamDataToBuffer0(Packet->streamData, Marker, sizeof(Marker), &Copied);
        if (Copied == sizeof(Marker) && HeldList == NULL && RtlEqualMemory(Marker, "HOLD0002", sizeof(Marker)))
        {
            HeldListStatus = FwpsAllocateCloneNetBufferList0(Packet->streamData->netBufferListChain, NULL, NULL, 0, &HeldList);
            Packet->countBytesEnforced = Copied;
            Packet->streamAction = FWPS_STREAM_ACTION_NONE;
            ClassifyOut->actionType = FWP_ACTION_BLOCK;
            ClassifyOut->rights &= ~FWPS_RIGHT_ACTION_WRITE;
            return;
        }
        if (Copied != sizeof(Marker) || !RtlEqualMemory(Marker, "HOLD0001", sizeof(Marker)))
            return;
        if (!NT_SUCCESS(FwpsCloneStreamData0(Packet->streamData, NULL, NULL, 0, &Clone)) || !Clone)
            return;
        if (InterlockedCompareExchangePointer((PVOID volatile *)&HeldClone, Clone, NULL) != NULL)
        {
            FwpsDiscardClonedStreamData0(Clone, 0, KeGetCurrentIrql() == DISPATCH_LEVEL);
            return;
        }
        Packet->countBytesEnforced = Copied;
        Packet->streamAction = FWPS_STREAM_ACTION_NONE;
        ClassifyOut->actionType = FWP_ACTION_BLOCK;
        ClassifyOut->rights &= ~FWPS_RIGHT_ACTION_WRITE;
        return;
    }
    if (Filter->context == 5)
    {
        ClassifyOut->actionType = FWP_ACTION_CONTINUE;
        if (Packet == NULL || Packet->streamData == NULL || (Packet->streamData->flags & DropFlags) != DropFlags ||
            (Packet->streamData->dataLength == 0 &&
             !(DropFlags & (FWPS_STREAM_FLAG_SEND_DISCONNECT | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT))))
        {
            return;
        }
        InterlockedIncrement(&DropCount);
        Packet->streamAction = FWPS_STREAM_ACTION_DROP_CONNECTION;
        ClassifyOut->actionType = FWP_ACTION_NONE;
        return;
    }
    Event = NewEvent(Values, Metadata, Filter, FlowContext, ClassifyOut, LayerData);
    if (Event != NULL)
    {
        Event->Direction = Values->incomingValue[FWPS_FIELD_STREAM_V4_DIRECTION].value.uint32;
        Event->LocalAddress = Values->incomingValue[FWPS_FIELD_STREAM_V4_IP_LOCAL_ADDRESS].value.uint32;
        Event->RemoteAddress = Values->incomingValue[FWPS_FIELD_STREAM_V4_IP_REMOTE_ADDRESS].value.uint32;
        Event->LocalPort = Values->incomingValue[FWPS_FIELD_STREAM_V4_IP_LOCAL_PORT].value.uint16;
        Event->RemotePort = Values->incomingValue[FWPS_FIELD_STREAM_V4_IP_REMOTE_PORT].value.uint16;
        Event->Flags = Values->incomingValue[FWPS_FIELD_STREAM_V4_FLAGS].value.uint32;
        Event->ValuesValid = IsType(Values, FWPS_FIELD_STREAM_V4_IP_LOCAL_ADDRESS, FWP_UINT32) &&
                             IsNumber(Values, FWPS_FIELD_STREAM_V4_IP_LOCAL_ADDRESS_TYPE, FWP_UINT8, 1) &&
                             IsType(Values, FWPS_FIELD_STREAM_V4_IP_REMOTE_ADDRESS, FWP_UINT32) &&
                             IsType(Values, FWPS_FIELD_STREAM_V4_IP_LOCAL_PORT, FWP_UINT16) &&
                             IsType(Values, FWPS_FIELD_STREAM_V4_IP_REMOTE_PORT, FWP_UINT16) &&
                             IsType(Values, FWPS_FIELD_STREAM_V4_DIRECTION, FWP_UINT32) &&
                             IsNumber(Values, FWPS_FIELD_STREAM_V4_FLAGS, FWP_UINT32, FWP_CONDITION_FLAG_IS_LOOPBACK) &&
                             IsNumber(Values, FWPS_FIELD_STREAM_V4_COMPARTMENT_ID, FWP_UINT32, 1);
        if (Packet != NULL)
        {
            Event->MissedBytes = Packet->missedBytes;
            Event->BytesRequired = Packet->countBytesRequired;
            Event->BytesEnforced = Packet->countBytesEnforced;
            Event->StreamAction = Packet->streamAction;
            Data = Packet->streamData;
            if (Data != NULL)
            {
                Event->StreamFlags = Data->flags;
                Event->DataLength = Data->dataLength;
                Event->HasChain = (Data->netBufferListChain != NULL);
                Event->HasOffset = (Data->dataOffset.netBufferList != NULL);
                Event->HasBuffer = (Data->dataOffset.netBuffer != NULL);
                Event->HasMdl = (Data->dataOffset.mdl != NULL);
                Event->StreamOffset = Data->dataOffset.streamDataOffset;
                CaptureStreamClone(Data, Event);
                if (Data->dataLength != 0)
                {
                    FwpsCopyStreamDataToBuffer0(Data, Event->Data, min(Data->dataLength, sizeof(Event->Data)), &Event->Copied);
                    CheckStreamSlice(Data, Event);
                }
            }
        }
    }

    ClassifyOut->actionType = FWP_ACTION_CONTINUE;
}

static
VOID
NTAPI
ProxyComplete(
    _In_ PVOID Context,
    _Inout_ PNET_BUFFER_LIST NetBufferList,
    _In_ BOOLEAN DispatchLevel)
{
    PPROXY_PACKET Packet = Context;
    LONG Index = InterlockedIncrement(&CompleteCount) - 1;

    UNREFERENCED_PARAMETER(DispatchLevel);

    if (Index < MAX_PROXIED)
    {
        CompleteStatus[Index] = NetBufferList == Packet->NetBufferList ? NetBufferList->Status : STATUS_UNSUCCESSFUL;
    }
    FwpsFreeNetBufferList0(NetBufferList);
    IoFreeMdl(Packet->Mdl);
    ExFreePoolWithTag(Packet, PROXY_TAG);
    if (InterlockedDecrement(&ProxyPending) == 0)
    {
        KeSetEvent(&ProxyIdle, IO_NO_INCREMENT, FALSE);
    }
}

static
NTSTATUS
ProxyInjectBuffer(
    _In_ UINT64 FlowHandle,
    _In_ UINT32 Flags,
    _In_reads_bytes_(Length) const UCHAR *Data,
    _In_ SIZE_T Length)
{
    PPROXY_PACKET Packet = NULL;
    PNET_BUFFER_LIST NetBufferList = NULL;
    SIZE_T Index;
    NTSTATUS Status;

    if (Length != 0)
    {
        Packet = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Packet), PROXY_TAG);
        if (Packet == NULL || Length > sizeof(Packet->Data))
        {
            if (Packet != NULL)
                ExFreePoolWithTag(Packet, PROXY_TAG);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        RtlCopyMemory(Packet->Data, Data, Length);
        for (Index = 0; Index < Length && (Flags & FWPS_STREAM_FLAG_SEND); Index++)
        {
            if (Packet->Data[Index] >= 'a' && Packet->Data[Index] <= 'z')
                Packet->Data[Index] -= 'a' - 'A';
        }
        Packet->Mdl = IoAllocateMdl(Packet->Data, (ULONG)Length, FALSE, FALSE, NULL);
        if (Packet->Mdl == NULL)
        {
            ExFreePoolWithTag(Packet, PROXY_TAG);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        MmBuildMdlForNonPagedPool(Packet->Mdl);
        Status = FwpsAllocateNetBufferAndNetBufferList0(NblPool, 0, 0, Packet->Mdl, 0, Length, &NetBufferList);
        if (!NT_SUCCESS(Status))
        {
            IoFreeMdl(Packet->Mdl);
            ExFreePoolWithTag(Packet, PROXY_TAG);
            return Status;
        }
        Packet->NetBufferList = NetBufferList;
        if (InterlockedIncrement(&ProxyPending) == 1)
        {
            KeClearEvent(&ProxyIdle);
        }
    }

    Status = FwpsStreamInjectAsync0(InjectionHandle,
                                    NULL,
                                    0,
                                    FlowHandle,
                                    ProxyCalloutId,
                                    FWPS_LAYER_STREAM_V4,
                                    Flags,
                                    NetBufferList,
                                    Length,
                                    ProxyComplete,
                                    Packet);
    if (!NT_SUCCESS(Status) && Packet != NULL)
    {
        FwpsFreeNetBufferList0(NetBufferList);
        IoFreeMdl(Packet->Mdl);
        ExFreePoolWithTag(Packet, PROXY_TAG);
        if (InterlockedDecrement(&ProxyPending) == 0)
        {
            KeSetEvent(&ProxyIdle, IO_NO_INCREMENT, FALSE);
        }
    }
    return Status;
}

static
VOID
NTAPI
CloneComplete(
    _In_ PVOID Context,
    _Inout_ PNET_BUFFER_LIST NetBufferList,
    _In_ BOOLEAN DispatchLevel)
{
    LONG Index = InterlockedIncrement(&CompleteCount) - 1;

    if (Index < MAX_PROXIED)
    {
        CompleteStatus[Index] = NetBufferList == Context ? NetBufferList->Status : STATUS_UNSUCCESSFUL;
    }
    FwpsDiscardClonedStreamData0(NetBufferList, 0, DispatchLevel);
    if (InterlockedDecrement(&ProxyPending) == 0)
    {
        KeSetEvent(&ProxyIdle, IO_NO_INCREMENT, FALSE);
    }
}

static
UINT32
ProxyInjectFlags(
    _In_ UINT32 StreamFlags)
{
    if (StreamFlags & FWPS_STREAM_FLAG_SEND)
    {
        return FWPS_STREAM_FLAG_SEND | (StreamFlags & FWPS_STREAM_FLAG_SEND_DISCONNECT);
    }
    return FWPS_STREAM_FLAG_RECEIVE | (StreamFlags & FWPS_STREAM_FLAG_RECEIVE_DISCONNECT);
}

static
NTSTATUS
ProxyInject(
    _In_ UINT64 FlowHandle,
    _In_ const FWPS_STREAM_DATA0 *Data)
{
    UCHAR Buffer[16];
    SIZE_T Copied = 0;

    if (Data->dataLength > sizeof(Buffer))
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    if (Data->dataLength != 0)
    {
        FwpsCopyStreamDataToBuffer0(Data, Buffer, Data->dataLength, &Copied);
    }
    return ProxyInjectBuffer(FlowHandle, ProxyInjectFlags(Data->flags), Buffer, Copied);
}

static
NTSTATUS
ProxyInjectClone(
    _In_ UINT64 FlowHandle,
    _In_ FWPS_STREAM_DATA0 *Data)
{
    PNET_BUFFER_LIST Clone = NULL;
    NTSTATUS Status;

    Status = FwpsCloneStreamData0(Data, NULL, NULL, 0, &Clone);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    if (Clone == NULL)
    {
        return STATUS_UNSUCCESSFUL;
    }
    if (InterlockedIncrement(&ProxyPending) == 1)
    {
        KeClearEvent(&ProxyIdle);
    }
    Status = FwpsStreamInjectAsync0(InjectionHandle,
                                    NULL,
                                    0,
                                    FlowHandle,
                                    ProxyCalloutId,
                                    FWPS_LAYER_STREAM_V4,
                                    Data->flags,
                                    Clone,
                                    Data->dataLength,
                                    CloneComplete,
                                    Clone);
    if (!NT_SUCCESS(Status))
    {
        FwpsDiscardClonedStreamData0(Clone, 0, KeGetCurrentIrql() == DISPATCH_LEVEL);
        if (InterlockedDecrement(&ProxyPending) == 0)
        {
            KeSetEvent(&ProxyIdle, IO_NO_INCREMENT, FALSE);
        }
    }
    return Status;
}

static
NTSTATUS
ProxyDeferSend(
    _In_ UINT64 FlowHandle,
    _In_ const FWPS_STREAM_DATA0 *Data)
{
    PPROXY_HELD Held;
    NTSTATUS Status;
    SIZE_T Copied = 0;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(ProxyHeld); Index++)
    {
        Held = &ProxyHeld[Index];
        if (Held->Length != 0 && Held->FlowHandle == FlowHandle)
        {
            break;
        }
    }

    if (!(Data->flags & FWPS_STREAM_FLAG_SEND_DISCONNECT))
    {
        for (Index = 0; Index < RTL_NUMBER_OF(ProxyHeld) && ProxyHeld[Index].Length != 0; Index++)
        {
            NOTHING;
        }
        if (Index == RTL_NUMBER_OF(ProxyHeld) || Data->dataLength > sizeof(ProxyHeld[Index].Data))
        {
            return STATUS_INSUFFICIENT_RESOURCES;
        }
        FwpsCopyStreamDataToBuffer0(Data, ProxyHeld[Index].Data, Data->dataLength, &Copied);
        ProxyHeld[Index].FlowHandle = FlowHandle;
        ProxyHeld[Index].Length = Copied;
        return Copied == Data->dataLength ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
    }

    if (Index < RTL_NUMBER_OF(ProxyHeld))
    {
        Status = ProxyInjectBuffer(FlowHandle, FWPS_STREAM_FLAG_SEND, Held->Data, Held->Length);
        Held->Length = 0;
        if (!NT_SUCCESS(Status))
        {
            return Status;
        }
    }
    return ProxyInject(FlowHandle, Data);
}

/* Keeps what the client receives or sends. Returns FALSE for an indication that goes on. */
static
BOOLEAN
ProxyHold(
    _In_ UINT64 FlowHandle,
    _In_ UINT16 LocalPort,
    _In_ const FWPS_STREAM_DATA0 *Data)
{
    PPROXY_HELD Held = &ProxyHeld[0];
    SIZE_T Copied = 0;

    if (!(Data->flags & (ProxyMode >= PROXY_MODE_HOLD_SEND ? FWPS_STREAM_FLAG_SEND : FWPS_STREAM_FLAG_RECEIVE)) ||
        LocalPort == WFPTCP_SERVER_PORT)
    {
        return FALSE;
    }
    if (Data->flags & (FWPS_STREAM_FLAG_RECEIVE_DISCONNECT | FWPS_STREAM_FLAG_SEND_DISCONNECT))
    {
        Held->FlowHandle = FlowHandle;
        KeSetEvent(&ProxyEnded, IO_NO_INCREMENT, FALSE);
        return ProxyMode != PROXY_MODE_HOLD_DATA && ProxyMode != PROXY_MODE_HOLD_SEND_DATA;
    }
    if (Held->Length == 0 && Data->dataLength <= sizeof(Held->Data))
    {
        FwpsCopyStreamDataToBuffer0(Data, Held->Data, Data->dataLength, &Copied);
        Held->FlowHandle = FlowHandle;
        Held->Length = Copied;
        KeSetEvent(&ProxyHasData, IO_NO_INCREMENT, FALSE);
    }
    return TRUE;
}

static
VOID
NTAPI
ProxyClassify(
    _In_ const FWPS_INCOMING_VALUES0 *Values,
    _In_ const FWPS_INCOMING_METADATA_VALUES0 *Metadata,
    _Inout_opt_ PVOID LayerData,
    _In_opt_ const void *ClassifyContext,
    _In_ const FWPS_FILTER3 *Filter,
    _In_ UINT64 FlowContext,
    _Inout_ FWPS_CLASSIFY_OUT0 *ClassifyOut)
{
    FWPS_STREAM_CALLOUT_IO_PACKET0 *Packet = LayerData;
    LONG Index;

    UNREFERENCED_PARAMETER(ClassifyContext);
    UNREFERENCED_PARAMETER(Filter);
    UNREFERENCED_PARAMETER(FlowContext);

    if (!(ClassifyOut->rights & FWPS_RIGHT_ACTION_WRITE))
    {
        return;
    }
    if (Packet == NULL || Packet->streamData == NULL)
    {
        ClassifyOut->actionType = FWP_ACTION_PERMIT;
        return;
    }
    if (ProxyMode >= PROXY_MODE_HOLD_DATA)
    {
        if (ProxyHold(Metadata->flowHandle, Values->incomingValue[FWPS_FIELD_STREAM_V4_IP_LOCAL_PORT].value.uint16, Packet->streamData))
        {
            ClassifyOut->actionType = FWP_ACTION_BLOCK;
            ClassifyOut->rights &= ~FWPS_RIGHT_ACTION_WRITE;
        }
        else
        {
            ClassifyOut->actionType = FWP_ACTION_PERMIT;
        }
        return;
    }

    Index = InterlockedIncrement(&ProxyCount) - 1;
    if (Index < MAX_PROXIED)
    {
        ProxyEvents[Index].StreamFlags = Packet->streamData->flags;
        ProxyEvents[Index].DataLength = Packet->streamData->dataLength;
        if (ProxyMode == PROXY_MODE_DEFER_SEND && (Packet->streamData->flags & FWPS_STREAM_FLAG_SEND))
        {
            ProxyEvents[Index].InjectStatus = ProxyDeferSend(Metadata->flowHandle, Packet->streamData);
        }
        else if (ProxyMode == PROXY_MODE_CLONE)
        {
            ProxyEvents[Index].InjectStatus = ProxyInjectClone(Metadata->flowHandle, Packet->streamData);
        }
        else
        {
            ProxyEvents[Index].InjectStatus = ProxyInject(Metadata->flowHandle, Packet->streamData);
        }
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
VOID
NTAPI
FlowDelete(
    _In_ UINT16 LayerId,
    _In_ UINT32 CalloutId,
    _In_ UINT64 FlowContext)
{
    UNREFERENCED_PARAMETER(LayerId);
    UNREFERENCED_PARAMETER(CalloutId);
    UNREFERENCED_PARAMETER(FlowContext);

    InterlockedIncrement(&FlowDeleteCount);
}

static
NTSTATUS
AddFilterEx(
    _In_ const GUID *LayerKey,
    _In_ const GUID *CalloutKey,
    _In_opt_ const GUID *PortField,
    _In_ UINT64 Context,
    _In_ const GUID *SubLayerKey,
    _In_ FWP_ACTION_TYPE Action)
{
    FWPM_FILTER_CONDITION0 Conditions[2];
    FWPM_FILTER0 Filter;
    ULONG Count = 0;

    RtlZeroMemory(&Filter, sizeof(Filter));
    RtlZeroMemory(Conditions, sizeof(Conditions));
    Filter.layerKey = *LayerKey;
    Filter.displayData.name = L"LiberNT WFP stream test filter";
    Filter.displayData.description = L"LiberNT WFP stream test filter";
    Filter.action.type = Action;
    Filter.action.calloutKey = *CalloutKey;
    Filter.subLayerKey = *SubLayerKey;
    Filter.weight.type = FWP_EMPTY;
    Filter.rawContext = Context;

    if (PortField != NULL)
    {
        if (Context < 4)
        {
            Conditions[Count].fieldKey = FWPM_CONDITION_IP_PROTOCOL;
            Conditions[Count].matchType = FWP_MATCH_EQUAL;
            Conditions[Count].conditionValue.type = FWP_UINT8;
            Conditions[Count].conditionValue.uint8 = IPPROTO_TCP;
            Count++;
        }
        Conditions[Count].fieldKey = *PortField;
        Conditions[Count].matchType = FWP_MATCH_EQUAL;
        Conditions[Count].conditionValue.type = FWP_UINT16;
        Conditions[Count].conditionValue.uint16 = WFPTCP_SERVER_PORT;
        Count++;
    }
    Filter.numFilterConditions = Count;
    Filter.filterCondition = Conditions;

    return FwpmFilterAdd0(EngineHandle, &Filter, NULL, Context >= 4 ? &RetainFilterId : NULL);
}

static
NTSTATUS
AddFilter(
    _In_ const GUID *LayerKey,
    _In_ const GUID *CalloutKey,
    _In_opt_ const GUID *PortField,
    _In_ UINT64 Context)
{
    return AddFilterEx(LayerKey, CalloutKey, PortField, Context, &TEST_SUBLAYER, FWP_ACTION_CALLOUT_INSPECTION);
}

static
NTSTATUS
AddCallout(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ const GUID *CalloutKey,
    _In_ const GUID *LayerKey,
    _In_ FWPS_CALLOUT_CLASSIFY_FN3 Classify,
    _In_ BOOLEAN Stream,
    _Out_ PUINT32 CalloutId)
{
    FWPM_CALLOUT0 Management;
    FWPS_CALLOUT3 Callout;
    NTSTATUS Status;

    RtlZeroMemory(&Callout, sizeof(Callout));
    Callout.calloutKey = *CalloutKey;
    Callout.classifyFn = Classify;
    Callout.notifyFn = CalloutNotify;
    if (Stream)
    {
        Callout.flowDeleteFn = FlowDelete;
        Callout.flags = FWP_CALLOUT_FLAG_CONDITIONAL_ON_FLOW;
    }

    Status = FwpsCalloutRegister3(DeviceObject, &Callout, CalloutId);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlZeroMemory(&Management, sizeof(Management));
    Management.calloutKey = *CalloutKey;
    Management.displayData.name = L"LiberNT WFP stream test callout";
    Management.displayData.description = L"LiberNT WFP stream test callout";
    Management.applicableLayer = *LayerKey;
    return FwpmCalloutAdd0(EngineHandle, &Management, NULL, NULL);
}

static
VOID
TestRedirectHandle(VOID)
{
    HANDLE First = NULL, Second = NULL, Flagged = (HANDLE)1;
    NTSTATUS Status;

    Status = FwpsRedirectHandleCreate0(&TEST_SUBLAYER, 0, &First);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(First != NULL, "No redirect handle\n");
    Status = FwpsRedirectHandleCreate0(&TEST_SUBLAYER, 0, &Second);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Second != NULL && Second != First, "Second redirect handle %p, first %p\n", Second, First);

    Status = FwpsRedirectHandleCreate0(&TEST_SUBLAYER, 1, &Flagged);
    ok_eq_hex(Status, STATUS_FWP_INVALID_PARAMETER);
    ok_eq_pointer(Flagged, (HANDLE)1);

    if (First != NULL)
        FwpsRedirectHandleDestroy0(First);
    if (Second != NULL)
        FwpsRedirectHandleDestroy0(Second);
}

static
PUCHAR
FindModule(
    _In_ PCSTR Name)
{
    PAUX_MODULE_EXTENDED_INFO Modules;
    PUCHAR Base = NULL;
    ULONG Size = 0, Index;
    NTSTATUS Status;

    Status = AuxKlibInitialize();
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = AuxKlibQueryModuleInformation(&Size, sizeof(AUX_MODULE_EXTENDED_INFO), NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status) || Size == 0)
        return NULL;
    Modules = ExAllocatePoolWithTag(PagedPool, Size, 'cpfW');
    ok(Modules != NULL, "Out of memory\n");
    if (Modules == NULL)
        return NULL;
    Status = AuxKlibQueryModuleInformation(&Size, sizeof(AUX_MODULE_EXTENDED_INFO), Modules);
    ok_eq_hex(Status, STATUS_SUCCESS);
    for (Index = 0; NT_SUCCESS(Status) && Index < Size / sizeof(AUX_MODULE_EXTENDED_INFO); Index++)
    {
        if (_stricmp((PCSTR)Modules[Index].FullPathName + Modules[Index].FileNameOffset, Name) == 0)
            Base = Modules[Index].BasicInfo.ImageBase;
    }
    ExFreePoolWithTag(Modules, 'cpfW');
    return Base;
}

static
VOID
TestExportsAreCode(VOID)
{
    PIMAGE_EXPORT_DIRECTORY Exports;
    PIMAGE_NT_HEADERS NtHeaders;
    IMAGE_DATA_DIRECTORY Directory;
    PUCHAR Base;
    PULONG Functions;
    ULONG Index, Total = 0, Forwarded = 0;

    Base = FindModule("fwpkclnt.sys");
    ok(Base != NULL, "fwpkclnt.sys not found\n");
    if (Base == NULL)
        return;

    NtHeaders = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    Directory = NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    ok(Directory.VirtualAddress != 0 && Directory.Size != 0, "fwpkclnt.sys has no export directory\n");
    if (Directory.VirtualAddress == 0)
        return;
    Exports = (PIMAGE_EXPORT_DIRECTORY)(Base + Directory.VirtualAddress);
    Functions = (PULONG)(Base + Exports->AddressOfFunctions);
    for (Index = 0; Index < Exports->NumberOfFunctions; Index++)
    {
        if (Functions[Index] == 0)
            continue;
        Total++;
        if (Functions[Index] >= Directory.VirtualAddress && Functions[Index] < Directory.VirtualAddress + Directory.Size)
            Forwarded++;
    }
    ok(Total != 0, "fwpkclnt.sys exports nothing\n");
    ok(Forwarded == 0, "%lu of %lu fwpkclnt.sys exports are forwarders\n", Forwarded, Total);
}

static
ULONG
EnumFilters(
    _In_opt_ const FWPM_FILTER_ENUM_TEMPLATE0 *Template,
    _In_ UINT32 Requested,
    _Out_ PBOOLEAN FoundStream,
    _Out_ PBOOLEAN FoundProxy)
{
    HANDLE EnumHandle = NULL;
    FWPM_FILTER0 **Entries;
    FWPM_FILTER0 *Entry;
    UINT32 Returned, Index;
    ULONG Total = 0;
    NTSTATUS Status;

    *FoundStream = FALSE;
    *FoundProxy = FALSE;
    Status = FwpmFilterCreateEnumHandle0(EngineHandle, Template, &EnumHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        return 0;
    }
    ok(EnumHandle != NULL, "No enum handle\n");

    do
    {
        Entries = NULL;
        Returned = MAXULONG;
        Status = FwpmFilterEnum0(EngineHandle, EnumHandle, Requested, &Entries, &Returned);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
        {
            break;
        }
        ok(Returned <= Requested, "Returned %lu of %lu\n", Returned, Requested);
        ok(Returned == 0 || Entries != NULL, "No entries for %lu filters\n", Returned);
        for (Index = 0; Index < Returned && Entries != NULL; Index++)
        {
            Entry = Entries[Index];
            if (!IsEqualGUID(&Entry->layerKey, &FWPM_LAYER_STREAM_V4))
            {
                continue;
            }
            if (Entry->action.type == FWP_ACTION_CALLOUT_INSPECTION &&
                IsEqualGUID(&Entry->action.calloutKey, &TEST_STREAM_CALLOUT) &&
                IsEqualGUID(&Entry->subLayerKey, &TEST_SUBLAYER))
            {
                *FoundStream = TRUE;
            }
            if (Entry->action.type == FWP_ACTION_CALLOUT_TERMINATING &&
                IsEqualGUID(&Entry->action.calloutKey, &TEST_PROXY_CALLOUT) &&
                IsEqualGUID(&Entry->subLayerKey, &TEST_PROXY_SUBLAYER))
            {
                *FoundProxy = TRUE;
            }
        }
        Total += Returned;
        if (Entries != NULL)
        {
            FwpmFreeMemory0((PVOID *)&Entries);
            ok(Entries == NULL, "Entries not cleared\n");
        }
    } while (Returned == Requested && Total < 4096);

    Status = FwpmFilterDestroyEnumHandle0(EngineHandle, EnumHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return Total;
}

static
VOID
TestFilterEnum(VOID)
{
    FWPM_FILTER_ENUM_TEMPLATE0 Template;
    BOOLEAN FoundStream, FoundProxy;
    GUID CalloutKey = TEST_PROXY_CALLOUT;
    ULONG Total;

    RtlZeroMemory(&Template, sizeof(Template));
    Template.layerKey = FWPM_LAYER_STREAM_V4;
    Template.enumType = FWP_FILTER_ENUM_FULLY_CONTAINED;
    Template.actionMask = 0xFFFFFFFF;
    Template.calloutKey = &CalloutKey;
    Total = EnumFilters(&Template, 1, &FoundStream, &FoundProxy);
    ok(Total == 1 && FoundProxy && !FoundStream, "callout template: %lu filters, stream %d, proxy %d\n",
       Total, FoundStream, FoundProxy);

    Template.calloutKey = NULL;
    Total = EnumFilters(&Template, 1, &FoundStream, &FoundProxy);
    ok(Total >= 2 && FoundProxy && FoundStream, "layer template: %lu filters, stream %d, proxy %d\n",
       Total, FoundStream, FoundProxy);

    Template.actionMask = FWP_ACTION_FLAG_NON_TERMINATING;
    Total = EnumFilters(&Template, 8, &FoundStream, &FoundProxy);
    ok(Total >= 1 && !FoundProxy && FoundStream, "action mask template: %lu filters, stream %d, proxy %d\n",
       Total, FoundStream, FoundProxy);

    Total = EnumFilters(NULL, 64, &FoundStream, &FoundProxy);
    ok(Total >= 4 && FoundProxy && FoundStream, "no template: %lu filters, stream %d, proxy %d\n",
       Total, FoundStream, FoundProxy);
}

#define FOUND_FLOW   0x1
#define FOUND_STREAM 0x2
#define FOUND_PROXY  0x4

static
VOID
CheckCallout(
    _In_ const FWPM_CALLOUT0 *Entry,
    _In_ const GUID *LayerKey,
    _In_ UINT32 Id)
{
    ok(IsEqualGUID(&Entry->applicableLayer, LayerKey), "callout %lu: wrong layer\n", Entry->calloutId);
    ok(Entry->calloutId == Id, "callout id %lu, expected %lu\n", Entry->calloutId, Id);
    ok(Entry->flags & FWPM_CALLOUT_FLAG_REGISTERED, "callout %lu: flags %08lx\n", Entry->calloutId, Entry->flags);
    ok(Entry->providerKey == NULL, "callout %lu: provider %p\n", Entry->calloutId, Entry->providerKey);
    ok(Entry->displayData.name != NULL && wcscmp(Entry->displayData.name, L"LiberNT WFP stream test callout") == 0,
       "callout %lu: name %S\n", Entry->calloutId, Entry->displayData.name);
}

static
ULONG
EnumCallouts(
    _In_opt_ const FWPM_CALLOUT_ENUM_TEMPLATE0 *Template,
    _In_ UINT32 Requested,
    _Out_ PULONG Found)
{
    HANDLE EnumHandle = NULL;
    FWPM_CALLOUT0 **Entries;
    FWPM_CALLOUT0 *Entry;
    UINT32 Returned, Index;
    ULONG Total = 0;
    NTSTATUS Status;

    *Found = 0;
    Status = FwpmCalloutCreateEnumHandle0(EngineHandle, Template, &EnumHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        return 0;
    }
    ok(EnumHandle != NULL, "No enum handle\n");

    do
    {
        Entries = NULL;
        Returned = MAXULONG;
        Status = FwpmCalloutEnum0(EngineHandle, EnumHandle, Requested, &Entries, &Returned);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
        {
            break;
        }
        ok(Returned <= Requested, "Returned %lu of %lu\n", Returned, Requested);
        ok(Returned == 0 || Entries != NULL, "No entries for %lu callouts\n", Returned);
        for (Index = 0; Index < Returned && Entries != NULL; Index++)
        {
            Entry = Entries[Index];
            if (IsEqualGUID(&Entry->calloutKey, &TEST_FLOW_CALLOUT))
            {
                *Found |= FOUND_FLOW;
                CheckCallout(Entry, &FWPM_LAYER_ALE_FLOW_ESTABLISHED_V4, FlowCalloutId);
            }
            else if (IsEqualGUID(&Entry->calloutKey, &TEST_STREAM_CALLOUT))
            {
                *Found |= FOUND_STREAM;
                CheckCallout(Entry, &FWPM_LAYER_STREAM_V4, StreamCalloutId);
            }
            else if (IsEqualGUID(&Entry->calloutKey, &TEST_PROXY_CALLOUT))
            {
                *Found |= FOUND_PROXY;
                CheckCallout(Entry, &FWPM_LAYER_STREAM_V4, ProxyCalloutId);
            }
        }
        Total += Returned;
        if (Entries != NULL)
        {
            FwpmFreeMemory0((PVOID *)&Entries);
            ok(Entries == NULL, "Entries not cleared\n");
        }
    } while (Returned == Requested && Total < 4096);

    Status = FwpmCalloutDestroyEnumHandle0(EngineHandle, EnumHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return Total;
}

static
VOID
TestCalloutEnum(VOID)
{
    FWPM_CALLOUT_ENUM_TEMPLATE0 Template;
    ULONG Total, Found;

    RtlZeroMemory(&Template, sizeof(Template));
    Template.layerKey = FWPM_LAYER_STREAM_V4;
    Total = EnumCallouts(&Template, 1, &Found);
    ok(Total >= 2 && Found == (FOUND_STREAM | FOUND_PROXY), "layer template: %lu callouts, found %lx\n", Total, Found);

    Template.layerKey = FWPM_LAYER_ALE_FLOW_ESTABLISHED_V4;
    Total = EnumCallouts(&Template, 8, &Found);
    ok(Total >= 1 && Found == FOUND_FLOW, "flow layer template: %lu callouts, found %lx\n", Total, Found);

    RtlZeroMemory(&Template.layerKey, sizeof(Template.layerKey));
    Total = EnumCallouts(&Template, 8, &Found);
    ok(Total >= 3 && Found == (FOUND_FLOW | FOUND_STREAM | FOUND_PROXY), "null layer template: %lu callouts, found %lx\n",
       Total, Found);

    Template.providerKey = (GUID *)&TEST_SUBLAYER;
    Total = EnumCallouts(&Template, 8, &Found);
    ok(Found == 0, "provider template: %lu callouts, found %lx\n", Total, Found);

    Total = EnumCallouts(NULL, 64, &Found);
    ok(Total >= 3 && Found == (FOUND_FLOW | FOUND_STREAM | FOUND_PROXY), "no template: %lu callouts, found %lx\n",
       Total, Found);
}

static
ULONG
EnumSubLayers(
    _In_opt_ const FWPM_SUBLAYER_ENUM_TEMPLATE0 *Template,
    _In_ UINT32 Requested,
    _Out_ PULONG Found)
{
    HANDLE EnumHandle = NULL;
    FWPM_SUBLAYER0 **Entries;
    FWPM_SUBLAYER0 *Entry;
    UINT32 Returned, Index;
    ULONG Total = 0;
    NTSTATUS Status;

    *Found = 0;
    Status = FwpmSubLayerCreateEnumHandle0(EngineHandle, Template, &EnumHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        return 0;
    }
    ok(EnumHandle != NULL, "No enum handle\n");

    do
    {
        Entries = NULL;
        Returned = MAXULONG;
        Status = FwpmSubLayerEnum0(EngineHandle, EnumHandle, Requested, &Entries, &Returned);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
        {
            break;
        }
        ok(Returned <= Requested, "Returned %lu of %lu\n", Returned, Requested);
        ok(Returned == 0 || Entries != NULL, "No entries for %lu sublayers\n", Returned);
        for (Index = 0; Index < Returned && Entries != NULL; Index++)
        {
            Entry = Entries[Index];
            if (IsEqualGUID(&Entry->subLayerKey, &TEST_SUBLAYER))
            {
                *Found |= FOUND_STREAM;
                ok(Entry->weight == 0x100, "sublayer weight %x\n", Entry->weight);
                ok(Entry->displayData.name != NULL &&
                   wcscmp(Entry->displayData.name, L"LiberNT WFP stream test sublayer") == 0,
                   "sublayer name %S\n", Entry->displayData.name);
                ok(Entry->providerKey == NULL, "sublayer provider %p\n", Entry->providerKey);
            }
            else if (IsEqualGUID(&Entry->subLayerKey, &TEST_PROXY_SUBLAYER))
            {
                *Found |= FOUND_PROXY;
                ok(Entry->weight == 0x200, "proxy sublayer weight %x\n", Entry->weight);
                ok(Entry->displayData.name != NULL &&
                   wcscmp(Entry->displayData.name, L"LiberNT WFP stream proxy test sublayer") == 0,
                   "proxy sublayer name %S\n", Entry->displayData.name);
            }
        }
        Total += Returned;
        if (Entries != NULL)
        {
            FwpmFreeMemory0((PVOID *)&Entries);
            ok(Entries == NULL, "Entries not cleared\n");
        }
    } while (Returned == Requested && Total < 4096);

    Status = FwpmSubLayerDestroyEnumHandle0(EngineHandle, EnumHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    return Total;
}

static
VOID
TestSubLayerEnum(VOID)
{
    FWPM_SUBLAYER_ENUM_TEMPLATE0 Template;
    ULONG Total, Found;

    Total = EnumSubLayers(NULL, 1, &Found);
    ok(Total >= 2 && Found == (FOUND_STREAM | FOUND_PROXY), "no template: %lu sublayers, found %lx\n", Total, Found);

    RtlZeroMemory(&Template, sizeof(Template));
    Total = EnumSubLayers(&Template, 64, &Found);
    ok(Total >= 2 && Found == (FOUND_STREAM | FOUND_PROXY), "empty template: %lu sublayers, found %lx\n", Total, Found);

    Template.providerKey = (GUID *)&TEST_SUBLAYER;
    Total = EnumSubLayers(&Template, 64, &Found);
    ok(Found == 0, "provider template: %lu sublayers, found %lx\n", Total, Found);
}

static
VOID
TestSetup(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    FWPM_SUBLAYER0 SubLayer;
    FWPM_SESSION0 Session;
    NTSTATUS Status;

    RtlZeroMemory(&Session, sizeof(Session));
    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    Status = FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &EngineHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        EngineHandle = NULL;
        return;
    }

    Status = FwpmTransactionBegin0(EngineHandle, 0);
    ok_eq_hex(Status, STATUS_SUCCESS);

    RtlZeroMemory(&SubLayer, sizeof(SubLayer));
    SubLayer.subLayerKey = TEST_SUBLAYER;
    SubLayer.displayData.name = L"LiberNT WFP stream test sublayer";
    SubLayer.displayData.description = L"LiberNT WFP stream test sublayer";
    SubLayer.weight = 0x100;
    Status = FwpmSubLayerAdd0(EngineHandle, &SubLayer, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = AddCallout(DeviceObject, &TEST_FLOW_CALLOUT, &FWPM_LAYER_ALE_FLOW_ESTABLISHED_V4, FlowClassify, FALSE, &FlowCalloutId);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = AddCallout(DeviceObject, &TEST_STREAM_CALLOUT, &FWPM_LAYER_STREAM_V4, StreamClassify, TRUE, &StreamCalloutId);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = AddFilter(&FWPM_LAYER_ALE_FLOW_ESTABLISHED_V4, &TEST_FLOW_CALLOUT, &FWPM_CONDITION_IP_REMOTE_PORT, 1);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = AddFilter(&FWPM_LAYER_ALE_FLOW_ESTABLISHED_V4, &TEST_FLOW_CALLOUT, &FWPM_CONDITION_IP_LOCAL_PORT, 2);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = AddFilter(&FWPM_LAYER_STREAM_V4, &TEST_STREAM_CALLOUT, NULL, 3);
    ok_eq_hex(Status, STATUS_SUCCESS);

    RtlZeroMemory(&SubLayer, sizeof(SubLayer));
    SubLayer.subLayerKey = TEST_PROXY_SUBLAYER;
    SubLayer.displayData.name = L"LiberNT WFP stream proxy test sublayer";
    SubLayer.displayData.description = L"LiberNT WFP stream proxy test sublayer";
    SubLayer.weight = 0x200;
    Status = FwpmSubLayerAdd0(EngineHandle, &SubLayer, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = AddCallout(DeviceObject, &TEST_PROXY_CALLOUT, &FWPM_LAYER_STREAM_V4, ProxyClassify, TRUE, &ProxyCalloutId);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = AddFilterEx(&FWPM_LAYER_STREAM_V4, &TEST_PROXY_CALLOUT, NULL, 4, &TEST_PROXY_SUBLAYER, FWP_ACTION_CALLOUT_TERMINATING);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = FwpmTransactionCommit0(EngineHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);

    Status = FwpsInjectionHandleCreate0(AF_INET, FWPS_INJECTION_TYPE_STREAM, &InjectionHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    GenericObject = NdisAllocateGenericObject(TestDriverObject, PROXY_TAG, 0);
    ok(GenericObject != NULL, "NdisAllocateGenericObject failed\n");
    if (GenericObject != NULL)
    {
        NET_BUFFER_LIST_POOL_PARAMETERS Parameters;

        RtlZeroMemory(&Parameters, sizeof(Parameters));
        Parameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
        Parameters.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
        Parameters.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
        Parameters.fAllocateNetBuffer = TRUE;
        Parameters.PoolTag = PROXY_TAG;
        Parameters.DataSize = 0;
        NblPool = NdisAllocateNetBufferListPool(GenericObject, &Parameters);
        ok(NblPool != NULL, "NdisAllocateNetBufferListPool failed\n");
    }
    KeInitializeEvent(&ProxyIdle, NotificationEvent, TRUE);
    KeInitializeEvent(&ProxyEnded, NotificationEvent, FALSE);
    KeInitializeEvent(&ProxyHasData, NotificationEvent, FALSE);

    TestRedirectHandle();
    TestExportsAreCode();
    TestFilterEnum();
    TestCalloutEnum();
    TestSubLayerEnum();
}

static
BOOLEAN
CheckCommon(
    _In_ PCSTR Phase,
    _In_ LONG Index,
    _In_ UINT16 LayerId,
    _In_ UINT32 Direction,
    _In_ UINT16 LocalPort,
    _In_ UINT16 RemotePort,
    _In_ UINT64 FilterContext,
    _In_ UINT32 Required)
{
    PWFP_EVENT Event = &Events[Index];

    if (Index >= min(EventCount, MAX_EVENTS))
    {
        ok(FALSE, "%s[%ld]: missing event\n", Phase, Index);
        return FALSE;
    }

    ok(Event->LayerId == LayerId && Event->Direction == Direction,
       "%s[%ld]: layer %u direction %lu\n", Phase, Index, Event->LayerId, Event->Direction);
    ok(Event->LocalAddress == INADDR_LOOPBACK && Event->RemoteAddress == INADDR_LOOPBACK,
       "%s[%ld]: addresses %08lx %08lx\n", Phase, Index, Event->LocalAddress, Event->RemoteAddress);
    ok(Event->LocalPort == LocalPort && Event->RemotePort == RemotePort,
       "%s[%ld]: ports %u %u, expected %u %u\n", Phase, Index, Event->LocalPort, Event->RemotePort, LocalPort, RemotePort);
    ok(Event->Flags == FWP_CONDITION_FLAG_IS_LOOPBACK, "%s[%ld]: flags %08lx\n", Phase, Index, Event->Flags);
    ok((Event->Metadata & Required) == Required, "%s[%ld]: metadata %08lx\n", Phase, Index, Event->Metadata);
    ok(Event->FlowHandle != 0 && Event->Compartment == 1,
       "%s[%ld]: flow %I64x compartment %lu\n", Phase, Index, Event->FlowHandle, Event->Compartment);
    ok(Event->Irql <= DISPATCH_LEVEL, "%s[%ld]: IRQL %u\n", Phase, Index, Event->Irql);
    ok(Event->FilterContext == FilterContext && Event->FilterAction == FWP_ACTION_CALLOUT_INSPECTION,
       "%s[%ld]: filter %I64u action %lx\n", Phase, Index, Event->FilterContext, Event->FilterAction);
    ok(Event->Rights == FWPS_RIGHT_ACTION_WRITE && Event->Action == 0,
       "%s[%ld]: rights %lx action %lx\n", Phase, Index, Event->Rights, Event->Action);
    return TRUE;
}

static
VOID
CheckFlow(
    _In_ LONG Index,
    _In_ UINT32 Direction,
    _In_ UINT16 LocalPort,
    _In_ UINT16 RemotePort,
    _In_ UINT64 FilterContext)
{
    PWFP_EVENT Event = &Events[Index];

    if (!CheckCommon("connect",
                     Index,
                     FWPS_LAYER_ALE_FLOW_ESTABLISHED_V4,
                     Direction,
                     LocalPort,
                     RemotePort,
                     FilterContext,
                     FWPS_METADATA_FIELD_FLOW_HANDLE | FWPS_METADATA_FIELD_COMPARTMENT_ID |
                     FWPS_METADATA_FIELD_TRANSPORT_ENDPOINT_HANDLE | FWPS_METADATA_FIELD_PROCESS_ID |
                     FWPS_METADATA_FIELD_PROCESS_PATH))
    {
        return;
    }

    ok(Event->Values == FWPS_FIELD_ALE_FLOW_ESTABLISHED_V4_MAX && Event->Protocol == IPPROTO_TCP,
       "connect[%ld]: values %lu protocol %u\n", Index, Event->Values, Event->Protocol);
    ok(Event->EndpointHandle != 0 && Event->HasPath && Event->FlowContext == 0,
       "connect[%ld]: endpoint %I64x path %d context %I64x\n",
       Index, Event->EndpointHandle, Event->HasPath, Event->FlowContext);
    ok_eq_hex(Event->AssociateStatus, STATUS_SUCCESS);
}

static
VOID
CheckStream(
    _In_ PCSTR Phase,
    _In_ LONG Index,
    _In_ LONG FlowEvent,
    _In_ UINT32 StreamFlags,
    _In_ ULONG Length,
    _In_opt_ PCSTR Data)
{
    PWFP_EVENT Event = &Events[Index];
    UINT16 LocalPort = FlowEvent == 0 ? ClientPort : WFPTCP_SERVER_PORT;
    UINT16 RemotePort = FlowEvent == 0 ? WFPTCP_SERVER_PORT : ClientPort;

    if (!CheckCommon(Phase,
                     Index,
                     FWPS_LAYER_STREAM_V4,
                     FlowEvent == 0 ? FWP_DIRECTION_OUTBOUND : FWP_DIRECTION_INBOUND,
                     LocalPort,
                     RemotePort,
                     3,
                     FWPS_METADATA_FIELD_FLOW_HANDLE | FWPS_METADATA_FIELD_COMPARTMENT_ID))
    {
        return;
    }

    ok(Event->Values == FWPS_FIELD_STREAM_V4_MAX && Event->ValuesValid,
       "%s[%ld]: values %lu valid %d\n", Phase, Index, Event->Values, Event->ValuesValid);
    ok(Event->FlowHandle == FlowHandles[FlowEvent] && Event->FlowContext == 0x2000ULL + RemotePort,
       "%s[%ld]: flow %I64x context %I64x\n", Phase, Index, Event->FlowHandle, Event->FlowContext);
    ok(Event->HasLayerData && Event->StreamFlags == StreamFlags && Event->DataLength == Length,
       "%s[%ld]: packet %d stream flags %08lx length %lu\n",
       Phase, Index, Event->HasLayerData, Event->StreamFlags, (ULONG)Event->DataLength);
    ok(Event->MissedBytes == 0 && Event->BytesRequired == 0 && Event->BytesEnforced == 0 &&
       Event->StreamAction == FWPS_STREAM_ACTION_NONE && Event->StreamOffset == 0,
       "%s[%ld]: missed %lu required %lu enforced %lu action %lu offset %lu\n",
       Phase, Index, (ULONG)Event->MissedBytes, Event->BytesRequired, (ULONG)Event->BytesEnforced,
       Event->StreamAction, (ULONG)Event->StreamOffset);
    if (Data != NULL)
    {
        /* A discarded clone gives its reference back later, so the count can fall while the next clone is measured */
        ok(Event->CloneHasParent && Event->CloneAdded == 1 && Event->CloneDiscarded == 1 &&
           (Event->CloneFreed == 0 || Event->CloneFreed == -1),
           "%s[%lu]: stream clone parent %u, count %ld, discarded %ld, freed %ld\n",
           Phase, Index, Event->CloneHasParent, Event->CloneAdded, Event->CloneDiscarded, Event->CloneFreed);
        ok(Event->AgainStatus == STATUS_FWP_INVALID_PARAMETER, "%s[%lu]: clone of a stream clone %08lx\n",
           Phase, Index, Event->AgainStatus);
        ok(Event->SourceStatus == STATUS_SUCCESS, "%s[%lu]: clone of the stream data %08lx\n",
           Phase, Index, Event->SourceStatus);
        ok(Event->CloneStatus == STATUS_SUCCESS && Event->CloneLength == Length &&
           RtlEqualMemory(Event->CloneData, Data, Length),
           "%s[%ld]: clone status %08lx length %Iu expected %Iu\n",
           Phase, Index, Event->CloneStatus, Event->CloneLength, (SIZE_T)Length);
        ok(Event->HasChain && Event->HasOffset && Event->Copied == 8 && RtlEqualMemory(Event->Data, Data, 8),
           "%s[%ld]: chain %d offset %d copied %lu data %.8s\n",
           Phase, Index, Event->HasChain, Event->HasOffset, (ULONG)Event->Copied, (PCSTR)Event->Data);
    }
    else
    {
        ok(Event->HasChain && Event->HasOffset && Event->HasBuffer && !Event->HasMdl,
           "%s[%ld]: disconnect chain %d list %d buffer %d MDL %d\n",
           Phase, Index, Event->HasChain, Event->HasOffset, Event->HasBuffer, Event->HasMdl);
        ok(Event->CloneStatus == STATUS_SUCCESS && Event->HasClone && Event->CloneLength == 0,
           "%s[%ld]: disconnect clone status %08lx list %d length %Iu\n",
           Phase, Index, Event->CloneStatus, Event->HasClone, Event->CloneLength);
    }
}

static
VOID
TestConnected(VOID)
{
    ok_eq_long(EventCount, 2L);
    ClientPort = Events[0].LocalPort;
    FlowHandles[0] = Events[0].FlowHandle;
    FlowHandles[1] = Events[1].FlowHandle;
    CheckFlow(0, FWP_DIRECTION_OUTBOUND, ClientPort, WFPTCP_SERVER_PORT, 1);
    CheckFlow(1, FWP_DIRECTION_INBOUND, WFPTCP_SERVER_PORT, ClientPort, 2);
    ok(FlowHandles[0] != FlowHandles[1] && Events[0].EndpointHandle != Events[1].EndpointHandle,
       "Flows %I64x %I64x\n", FlowHandles[0], FlowHandles[1]);
    ok_eq_long(FlowCount, 2L);
    trace("metadata %08lx/%08lx, IRQL %u\n", Events[0].Metadata, Events[0].MetadataFlags, Events[0].Irql);
    EventCount = 0;
}

static
VOID
TestExchanged(VOID)
{
    ok_eq_long(EventCount, 6L);
    ok(InterlockedExchange(&SliceCount, 0) != 0, "no stream slice was checked\n");
    CheckStream("exchange", 0, 0, FWPS_STREAM_FLAG_SEND, 8, "HELLO001");
    CheckStream("exchange", 1, 1, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_PUSH, 8, "HELLO001");
    CheckStream("exchange", 2, 1, FWPS_STREAM_FLAG_SEND, 17, "REPLY001-and-more");
    CheckStream("exchange", 3, 0, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_PUSH, 17, "REPLY001-and-more");
    CheckStream("exchange", 4, 0, FWPS_STREAM_FLAG_SEND, 8, "HELLO002");
    CheckStream("exchange", 5, 1, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_PUSH, 8, "HELLO002");
    trace("metadata %08lx/%08lx, IRQL %u\n", Events[0].Metadata, Events[0].MetadataFlags, Events[0].Irql);
    EventCount = 0;
}

static
VOID
TestShutdown(VOID)
{
    ok_eq_long(EventCount, 4L);
    CheckStream("shutdown", 0, 0, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0, NULL);
    CheckStream("shutdown", 1, 1, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0, NULL);
    CheckStream("shutdown", 2, 1, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0, NULL);
    CheckStream("shutdown", 3, 0, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0, NULL);
    ok_eq_long(FlowDeleteCount, 0L);
    EventCount = 0;
}

#define PROXY_FLAG_MASK (FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT | \
                         FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT)

static
VOID
TestProxy(
    _In_ LONG Mode)
{
    EventCount = 0;
    FlowCount = 0;
    FlowDeleteCount = 0;
    ProxyCount = 0;
    CompleteCount = 0;
    RtlZeroMemory(ProxyEvents, sizeof(ProxyEvents));
    RtlZeroMemory(CompleteStatus, sizeof(CompleteStatus));
    RtlZeroMemory(ProxyHeld, sizeof(ProxyHeld));
    KeClearEvent(&ProxyEnded);
    KeClearEvent(&ProxyHasData);
    InterlockedExchange(&ProxyMode, Mode);
}

static
VOID
CheckProxyEvent(
    _In_ LONG Index,
    _In_ UINT32 StreamFlags,
    _In_ SIZE_T Length)
{
    PPROXY_EVENT Event = &ProxyEvents[Index];

    ok((Event->StreamFlags & PROXY_FLAG_MASK) == StreamFlags && Event->DataLength == Length,
       "proxy[%ld]: flags %08lx length %lu\n", Index, Event->StreamFlags, (ULONG)Event->DataLength);
    ok(Event->InjectStatus == STATUS_SUCCESS, "proxy[%ld]: inject status %08lx\n", Index, Event->InjectStatus);
}

static
VOID
CheckInjectedEvent(
    _In_ LONG Index,
    _In_ UINT32 StreamFlags,
    _In_ SIZE_T Length,
    _In_opt_ PCSTR Data)
{
    PWFP_EVENT Event = &Events[Index];

    ok(Event->LayerId == FWPS_LAYER_STREAM_V4, "injected[%ld]: layer %u\n", Index, Event->LayerId);
    ok((Event->StreamFlags & (PROXY_FLAG_MASK | FWPS_STREAM_FLAG_RECEIVE_PUSH)) == StreamFlags && Event->DataLength == Length,
       "injected[%ld]: flags %08lx length %lu\n", Index, Event->StreamFlags, (ULONG)Event->DataLength);
    if (Data != NULL)
    {
        ok(Event->Copied == Length && RtlEqualMemory(Event->Data, Data, Length),
           "injected[%ld]: copied %lu data %.8s\n", Index, (ULONG)Event->Copied, (PCSTR)Event->Data);
    }
}

static
VOID
TestProxied(VOID)
{
    LARGE_INTEGER Timeout;
    LONG Index;

    Timeout.QuadPart = -10 * 1000 * 1000 * 5;
    while (ProxyPending != 0 &&
           KeWaitForSingleObject(&ProxyIdle, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS)
    {
        NOTHING;
    }
    InterlockedExchange(&ProxyMode, 0);

    ok_eq_long(ProxyCount, 8L);
    ok(ProxyHeld[0].Length == 0 && ProxyHeld[1].Length == 0, "held %lu %lu\n",
       (ULONG)ProxyHeld[0].Length, (ULONG)ProxyHeld[1].Length);
    if (ProxyCount >= 8)
    {
        CheckProxyEvent(0, FWPS_STREAM_FLAG_SEND, 8);
        CheckProxyEvent(1, FWPS_STREAM_FLAG_RECEIVE, 8);
        CheckProxyEvent(2, FWPS_STREAM_FLAG_SEND, 8);
        CheckProxyEvent(3, FWPS_STREAM_FLAG_RECEIVE, 8);
        CheckProxyEvent(4, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0);
        CheckProxyEvent(5, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0);
        CheckProxyEvent(6, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0);
        CheckProxyEvent(7, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0);
    }

    ok_eq_long(FlowCount, 4L);
    ok_eq_long(ProxyPending, 0L);
    ok_eq_long(CompleteCount, 4L);
    for (Index = 0; Index < min(CompleteCount, 4L); Index++)
    {
        ok(CompleteStatus[Index] == STATUS_SUCCESS, "complete[%ld]: status %08lx\n", Index, CompleteStatus[Index]);
    }

    ok_eq_long(EventCount, 10L);
    if (EventCount >= 10)
    {
        ok(Events[0].LayerId == FWPS_LAYER_ALE_FLOW_ESTABLISHED_V4 && Events[1].LayerId == FWPS_LAYER_ALE_FLOW_ESTABLISHED_V4,
           "flow layers %u %u\n", Events[0].LayerId, Events[1].LayerId);
        CheckInjectedEvent(2, FWPS_STREAM_FLAG_SEND, 8, "PROXY001");
        CheckInjectedEvent(3, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_PUSH, 8, "PROXY001");
        CheckInjectedEvent(4, FWPS_STREAM_FLAG_SEND, 8, "ANSWER02");
        CheckInjectedEvent(5, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_PUSH, 8, "ANSWER02");
        CheckInjectedEvent(6, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0, NULL);
        CheckInjectedEvent(7, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0, NULL);
        CheckInjectedEvent(8, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0, NULL);
        CheckInjectedEvent(9, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0, NULL);
    }
    for (Index = 0; Index < min(EventCount, (LONG)MAX_EVENTS); Index++)
    {
        trace("event[%ld]: layer %u flags %08lx length %lu data %.8s\n",
              Index, Events[Index].LayerId, Events[Index].StreamFlags, (ULONG)Events[Index].DataLength, (PCSTR)Events[Index].Data);
    }
    EventCount = 0;
}

static
VOID
TestHeld(VOID)
{
    LARGE_INTEGER Timeout;
    NTSTATUS Status;

    Timeout.QuadPart = -10 * 1000 * 1000 * 5;
    Status = KeWaitForSingleObject(&ProxyEnded, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_ulong((ULONG)ProxyHeld[0].Length, 8UL);
}

static
VOID
TestRelease(
    _In_ BOOLEAN Late)
{
    LARGE_INTEGER Timeout;
    LONG Mode = ProxyMode;
    UINT32 Flags = Mode == PROXY_MODE_HOLD_SEND ? FWPS_STREAM_FLAG_SEND : FWPS_STREAM_FLAG_RECEIVE;
    UINT32 EndFlags = Mode == PROXY_MODE_HOLD_SEND ? FWPS_STREAM_FLAG_SEND_DISCONNECT : FWPS_STREAM_FLAG_RECEIVE_DISCONNECT;
    NTSTATUS Status;

    Status = ProxyInjectBuffer(~ProxyHeld[0].FlowHandle, Flags, ProxyHeld[0].Data, ProxyHeld[0].Length);
    ok_eq_hex(Status, STATUS_NOT_FOUND);
    Status = ProxyInjectBuffer(ProxyHeld[0].FlowHandle, Flags, ProxyHeld[0].Data, ProxyHeld[0].Length);
    /* Once both directions have ended nothing goes into the stream anymore */
    ok_eq_hex(Status, Late ? STATUS_NOT_FOUND : STATUS_SUCCESS);
    if (Mode != PROXY_MODE_HOLD_DATA)
    {
        Status = ProxyInjectBuffer(ProxyHeld[0].FlowHandle, Flags | EndFlags, NULL, 0);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
    Timeout.QuadPart = -10 * 1000 * 1000 * 5;
    while (ProxyPending != 0 &&
           KeWaitForSingleObject(&ProxyIdle, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS)
    {
        NOTHING;
    }
    ok_eq_long(ProxyPending, 0L);
    ok_eq_long(CompleteCount, Late ? 0L : 1L);
    ok_eq_hex(CompleteStatus[0], STATUS_SUCCESS);
    InterlockedExchange(&ProxyMode, 0);
}

static
VOID
NTAPI
FloodComplete(
    _In_ PVOID Context,
    _Inout_ PNET_BUFFER_LIST NetBufferList,
    _In_ BOOLEAN DispatchLevel)
{
    PMDL Mdl = Context;

    UNREFERENCED_PARAMETER(DispatchLevel);

    if (NetBufferList->Status != STATUS_SUCCESS)
    {
        InterlockedIncrement(&FloodFailed);
    }
    InterlockedIncrement(&FloodCompleted);
    FwpsFreeNetBufferList0(NetBufferList);
    ExFreePoolWithTag(MmGetMdlVirtualAddress(Mdl), PROXY_TAG);
    IoFreeMdl(Mdl);
    if (InterlockedDecrement(&ProxyPending) == 0)
    {
        KeSetEvent(&ProxyIdle, IO_NO_INCREMENT, FALSE);
    }
}

/* Puts far more data into the stream than the receive buffer of its reader takes */
static
VOID
TestFlood(VOID)
{
    PNET_BUFFER_LIST NetBufferList;
    LARGE_INTEGER Timeout;
    UINT32 Flags = ProxyMode >= PROXY_MODE_HOLD_SEND ? FWPS_STREAM_FLAG_SEND : FWPS_STREAM_FLAG_RECEIVE;
    NTSTATUS Status;
    ULONG Block, Index;
    PUCHAR Buffer;
    PMDL Mdl;

    Timeout.QuadPart = -10 * 1000 * 1000 * 5;
    Status = KeWaitForSingleObject(&ProxyHasData, Executive, KernelMode, FALSE, &Timeout);
    ok_eq_hex(Status, STATUS_SUCCESS);
    FloodCompleted = 0;
    FloodFailed = 0;
    for (Block = 0; Block < WFPTCP_FLOOD_BLOCKS; Block++)
    {
        Buffer = ExAllocatePoolZero(NonPagedPoolNx, WFPTCP_FLOOD_BLOCK_SIZE, PROXY_TAG);
        Mdl = Buffer != NULL ? IoAllocateMdl(Buffer, WFPTCP_FLOOD_BLOCK_SIZE, FALSE, FALSE, NULL) : NULL;
        ok(Mdl != NULL, "out of memory\n");
        if (Mdl == NULL)
        {
            if (Buffer != NULL)
                ExFreePoolWithTag(Buffer, PROXY_TAG);
            break;
        }
        for (Index = 0; Index < WFPTCP_FLOOD_BLOCK_SIZE; Index++)
        {
            Buffer[Index] = WFPTCP_FLOOD_BYTE(Block * WFPTCP_FLOOD_BLOCK_SIZE + Index);
        }
        MmBuildMdlForNonPagedPool(Mdl);
        Status = FwpsAllocateNetBufferAndNetBufferList0(NblPool, 0, 0, Mdl, 0, WFPTCP_FLOOD_BLOCK_SIZE, &NetBufferList);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (InterlockedIncrement(&ProxyPending) == 1)
        {
            KeClearEvent(&ProxyIdle);
        }
        Status = FwpsStreamInjectAsync0(InjectionHandle, NULL, 0, ProxyHeld[0].FlowHandle, ProxyCalloutId, FWPS_LAYER_STREAM_V4,
                                        Flags, NetBufferList, WFPTCP_FLOOD_BLOCK_SIZE, FloodComplete, Mdl);
        ok_eq_hex(Status, STATUS_SUCCESS);
        if (!NT_SUCCESS(Status))
        {
            FloodComplete(Mdl, NetBufferList, FALSE);
        }
    }
    if (ProxyMode == PROXY_MODE_HOLD_SEND)
    {
        Status = ProxyInjectBuffer(ProxyHeld[0].FlowHandle, Flags | FWPS_STREAM_FLAG_SEND_DISCONNECT, NULL, 0);
        ok_eq_hex(Status, STATUS_SUCCESS);
    }
}

static
VOID
TestFlooded(VOID)
{
    LARGE_INTEGER Timeout;

    Timeout.QuadPart = -10 * 1000 * 1000 * 5;
    while (ProxyPending != 0 &&
           KeWaitForSingleObject(&ProxyIdle, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS)
    {
        NOTHING;
    }
    ok_eq_long(ProxyPending, 0L);
    ok_eq_long(FloodCompleted, (LONG)WFPTCP_FLOOD_BLOCKS);
    ok_eq_long(FloodFailed, 0L);
    InterlockedExchange(&ProxyMode, 0);
}

static
LONG
FindEvent(
    _In_ UINT32 StreamFlags,
    _In_ SIZE_T Length)
{
    LONG Index;

    for (Index = 0; Index < min(EventCount, (LONG)MAX_EVENTS); Index++)
    {
        if (Events[Index].LayerId == FWPS_LAYER_STREAM_V4 &&
            (Events[Index].StreamFlags & PROXY_FLAG_MASK) == StreamFlags &&
            Events[Index].DataLength == Length)
        {
            return Index;
        }
    }
    return -1;
}

static
VOID
TestDeferred(VOID)
{
    LARGE_INTEGER Timeout;
    LONG Index, Data, Fin;

    Timeout.QuadPart = -10 * 1000 * 1000 * 5;
    while (ProxyPending != 0 &&
           KeWaitForSingleObject(&ProxyIdle, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS)
    {
        NOTHING;
    }
    InterlockedExchange(&ProxyMode, 0);

    ok_eq_long(ProxyCount, 6L);
    if (ProxyCount >= 6)
    {
        CheckProxyEvent(0, FWPS_STREAM_FLAG_SEND, 8);
        CheckProxyEvent(1, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0);
    }
    ok(ProxyHeld[0].Length == 0 && ProxyHeld[1].Length == 0, "held %lu %lu\n",
       (ULONG)ProxyHeld[0].Length, (ULONG)ProxyHeld[1].Length);
    ok_eq_long(FlowCount, 4L);
    ok_eq_long(ProxyPending, 0L);
    ok_eq_long(CompleteCount, 2L);
    for (Index = 0; Index < min(CompleteCount, 2L); Index++)
    {
        ok(CompleteStatus[Index] == STATUS_SUCCESS, "complete[%ld]: status %08lx\n", Index, CompleteStatus[Index]);
    }

    ok_eq_long(EventCount, 8L);
    Data = FindEvent(FWPS_STREAM_FLAG_SEND, 8);
    Fin = FindEvent(FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0);
    ok(Data >= 0 && Fin > Data, "injected send data at %ld, send disconnect at %ld\n", Data, Fin);
    if (Data >= 0)
    {
        CheckInjectedEvent(Data, FWPS_STREAM_FLAG_SEND, 8, "DEFER003");
    }
    Data = FindEvent(FWPS_STREAM_FLAG_RECEIVE, 8);
    Fin = FindEvent(FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0);
    ok(Data >= 0 && Fin > Data, "injected receive data at %ld, receive disconnect at %ld\n", Data, Fin);
    for (Index = 0; Index < min(EventCount, (LONG)MAX_EVENTS); Index++)
    {
        trace("deferred event[%ld]: layer %u flags %08lx length %lu data %.8s\n",
              Index, Events[Index].LayerId, Events[Index].StreamFlags, (ULONG)Events[Index].DataLength, (PCSTR)Events[Index].Data);
    }
    EventCount = 0;
}

static
VOID
TestCloned(VOID)
{
    LARGE_INTEGER Timeout;
    LONG Index;

    Timeout.QuadPart = -10 * 1000 * 1000 * 5;
    while (ProxyPending != 0 &&
           KeWaitForSingleObject(&ProxyIdle, Executive, KernelMode, FALSE, &Timeout) == STATUS_SUCCESS)
    {
        NOTHING;
    }
    InterlockedExchange(&ProxyMode, 0);

    ok_eq_long(ProxyCount, 8L);
    if (ProxyCount >= 8)
    {
        CheckProxyEvent(0, FWPS_STREAM_FLAG_SEND, 8);
        CheckProxyEvent(1, FWPS_STREAM_FLAG_RECEIVE, 8);
        CheckProxyEvent(2, FWPS_STREAM_FLAG_SEND, 8);
        CheckProxyEvent(3, FWPS_STREAM_FLAG_RECEIVE, 8);
        CheckProxyEvent(4, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0);
        CheckProxyEvent(5, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0);
        CheckProxyEvent(6, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0);
        CheckProxyEvent(7, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0);
    }
    ok_eq_long(ProxyPending, 0L);
    ok_eq_long(CompleteCount, 8L);
    for (Index = 0; Index < min(CompleteCount, 8L); Index++)
    {
        ok(CompleteStatus[Index] == STATUS_SUCCESS, "clone complete[%ld]: status %08lx\n", Index, CompleteStatus[Index]);
    }

    ok_eq_long(EventCount, 10L);
    if (EventCount >= 10)
    {
        CheckInjectedEvent(2, FWPS_STREAM_FLAG_SEND, 8, "clone004");
        CheckInjectedEvent(3, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_PUSH, 8, "clone004");
        CheckInjectedEvent(4, FWPS_STREAM_FLAG_SEND, 8, "answer04");
        CheckInjectedEvent(5, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_PUSH, 8, "answer04");
        CheckInjectedEvent(6, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0, NULL);
        CheckInjectedEvent(7, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0, NULL);
        CheckInjectedEvent(8, FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT, 0, NULL);
        CheckInjectedEvent(9, FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT, 0, NULL);
    }
    EventCount = 0;
}

static
VOID
WaitForFlows(VOID)
{
    LARGE_INTEGER Delay;
    ULONG Tries;

    Delay.QuadPart = -10 * 1000 * 10;
    for (Tries = 0; Tries < 300 && FlowDeleteCount != FlowCount; Tries++)
    {
        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }
    ok_eq_long(FlowDeleteCount, FlowCount);
}

static
VOID
TestClosed(VOID)
{
    WaitForFlows();
    ok_eq_long(EventCount, 0L);
}

static
VOID
TestArmDrop(
    _In_ ULONG What)
{
    static const UINT32 Flags[] =
    {
        FWPS_STREAM_FLAG_SEND,
        FWPS_STREAM_FLAG_SEND | FWPS_STREAM_FLAG_SEND_DISCONNECT,
        FWPS_STREAM_FLAG_RECEIVE,
        FWPS_STREAM_FLAG_RECEIVE | FWPS_STREAM_FLAG_RECEIVE_DISCONNECT,
    };
    NTSTATUS Status;

    DropFlags = Flags[What & 3];
    DropCount = 0;
    Status = AddFilterEx(&FWPM_LAYER_STREAM_V4, &TEST_STREAM_CALLOUT, &FWPM_CONDITION_IP_REMOTE_PORT, 5, &TEST_SUBLAYER,
                         (What & WFPTCP_DROP_TERMINATING) ? FWP_ACTION_CALLOUT_TERMINATING : FWP_ACTION_CALLOUT_UNKNOWN);
    ok_eq_hex(Status, STATUS_SUCCESS);
    DropFilterId = RetainFilterId;
}

static
VOID
TestDropped(VOID)
{
    NTSTATUS Status;

    ok_eq_long(DropCount, 1L);
    Status = FwpmFilterDeleteById0(EngineHandle, DropFilterId);
    ok_eq_hex(Status, STATUS_SUCCESS);
    WaitForFlows();
    EventCount = 0;
}

static
VOID
TestTeardown(VOID)
{
    PNET_BUFFER_LIST Clone;
    NTSTATUS Status;

    if (EngineHandle == NULL)
    {
        return;
    }

    Status = FwpmEngineClose0(EngineHandle);
    ok_eq_hex(Status, STATUS_SUCCESS);
    EngineHandle = NULL;

    if (InjectionHandle != NULL)
    {
        Status = FwpsInjectionHandleDestroy0(InjectionHandle);
        ok_eq_hex(Status, STATUS_SUCCESS);
        InjectionHandle = NULL;
    }
    if (NblPool != NULL)
    {
        NdisFreeNetBufferListPool(NblPool);
        NblPool = NULL;
    }
    if (GenericObject != NULL)
    {
        NdisFreeGenericObject(GenericObject);
        GenericObject = NULL;
    }

    Status = FwpsCalloutUnregisterById0(ProxyCalloutId);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = FwpsCalloutUnregisterById0(StreamCalloutId);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Status = FwpsCalloutUnregisterById0(FlowCalloutId);
    ok_eq_hex(Status, STATUS_SUCCESS);
    Clone = InterlockedExchangePointer((PVOID volatile *)&HeldList, NULL);
    if (Clone != NULL)
        FwpsFreeCloneNetBufferList0(Clone, 0);
    Clone = InterlockedExchangePointer((PVOID volatile *)&HeldClone, NULL);
    if (Clone != NULL)
        FwpsDiscardClonedStreamData0(Clone, 0, FALSE);
}

NTSTATUS
TestEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PCUNICODE_STRING RegistryPath,
    OUT PCWSTR *DeviceName,
    IN OUT INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    TestDriverObject = DriverObject;
    *DeviceName = L"WfpTcp";
    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);

    TestTeardown();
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
    UNREFERENCED_PARAMETER(OutLength);

    switch (ControlCode)
    {
        case IOCTL_WFPTCP_SETUP:
            TestSetup(DeviceObject);
            break;

        case IOCTL_WFPTCP_CONNECTED:
            TestConnected();
            break;

        case IOCTL_WFPTCP_EXCHANGED:
            TestExchanged();
            break;

        case IOCTL_WFPTCP_ARM_CLONE:
            return AddFilterEx(&FWPM_LAYER_STREAM_V4, &TEST_STREAM_CALLOUT, &FWPM_CONDITION_IP_REMOTE_PORT, 4, &TEST_SUBLAYER, FWP_ACTION_CALLOUT_TERMINATING);

        case IOCTL_WFPTCP_CHECK_CLONE:
        {
            WFP_EVENT Saved = {0};
            PNET_BUFFER_LIST Clone;
            NTSTATUS Status = FwpmFilterDeleteById0(EngineHandle, RetainFilterId);
            ok_eq_hex(Status, STATUS_SUCCESS);
            Clone = InterlockedExchangePointer((PVOID volatile *)&HeldList, NULL);
            ok(NT_SUCCESS(HeldListStatus) && Clone != NULL, "cloning the send indication returned %08lx\n", HeldListStatus);
            if (Clone != NULL)
            {
                /* The clone keeps the indicated list, although its classify returned */
                ok_eq_long(HeldListReused, 0L);
                ok(Clone->ParentNetBufferList != NULL, "the clone has no parent\n");
                if (Clone->ParentNetBufferList != NULL)
                    ok_eq_long(Clone->ParentNetBufferList->ChildRefCount, 1L);
                Status = ReadStreamClone(Clone, &Saved);
                ok(Status == STATUS_SUCCESS && Saved.CloneLength == 8 &&
                   RtlEqualMemory(Saved.CloneData, "HOLD0002", 8),
                   "clone of the send indication status %08lx length %Iu\n", Status, Saved.CloneLength);
                FwpsFreeCloneNetBufferList0(Clone, 0);
            }
            Clone = InterlockedExchangePointer((PVOID volatile *)&HeldClone, NULL);
            ok(Clone != NULL, "missing cloned send indication after blocking marker\n");
            if (Clone != NULL)
            {
                Status = ReadStreamClone(Clone, &Saved);
                ok(Status == STATUS_SUCCESS && Saved.CloneLength == 8 &&
                   RtlEqualMemory(Saved.CloneData, "HOLD0001", 8),
                   "blocked clone status %08lx length %Iu\n", Status, Saved.CloneLength);
                FwpsDiscardClonedStreamData0(Clone, 0, FALSE);
            }
            EventCount = 0;
            break;
        }

        case IOCTL_WFPTCP_SHUTDOWN:
            TestShutdown();
            break;

        case IOCTL_WFPTCP_CLOSED:
            TestClosed();
            break;

        case IOCTL_WFPTCP_TEARDOWN:
            TestTeardown();
            break;

        case IOCTL_WFPTCP_PROXY:
            TestProxy(PROXY_MODE_INJECT);
            break;

        case IOCTL_WFPTCP_PROXY_DEFER:
            TestProxy(PROXY_MODE_DEFER_SEND);
            break;

        case IOCTL_WFPTCP_PROXY_CLONE:
            TestProxy(PROXY_MODE_CLONE);
            break;

        case IOCTL_WFPTCP_HOLD_DATA:
            TestProxy(PROXY_MODE_HOLD_DATA);
            break;

        case IOCTL_WFPTCP_HOLD_ALL:
            TestProxy(PROXY_MODE_HOLD_ALL);
            break;

        case IOCTL_WFPTCP_HOLD_SEND:
            TestProxy(PROXY_MODE_HOLD_SEND);
            break;

        case IOCTL_WFPTCP_HOLD_SEND_DATA:
            TestProxy(PROXY_MODE_HOLD_SEND_DATA);
            break;

        case IOCTL_WFPTCP_ARM_DROP:
            ok_eq_size(InLength, sizeof(ULONG));
            if (InLength == sizeof(ULONG))
                TestArmDrop(*(PULONG)Buffer);
            break;

        case IOCTL_WFPTCP_DROPPED:
            TestDropped();
            break;

        case IOCTL_WFPTCP_GONE:
            WaitForFlows();
            EventCount = 0;
            break;

        case IOCTL_WFPTCP_HELD:
            TestHeld();
            break;

        case IOCTL_WFPTCP_RELEASE:
            TestRelease(FALSE);
            break;

        case IOCTL_WFPTCP_RELEASE_LATE:
            TestRelease(TRUE);
            break;

        case IOCTL_WFPTCP_FLOOD:
            TestFlood();
            break;

        case IOCTL_WFPTCP_FLOODED:
            TestFlooded();
            break;

        case IOCTL_WFPTCP_RELEASED:
            EventCount = 0;
            break;

        case IOCTL_WFPTCP_CLONED:
            TestCloned();
            break;

        case IOCTL_WFPTCP_DEFERRED:
            TestDeferred();
            break;

        case IOCTL_WFPTCP_PROXIED:
            TestProxied();
            break;

        default:
            return STATUS_NOT_SUPPORTED;
    }

    return STATUS_SUCCESS;
}
