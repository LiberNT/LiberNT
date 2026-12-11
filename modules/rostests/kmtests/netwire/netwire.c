/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     NDIS lightweight-filter driver for wire-level network tests
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <kmt_test.h>
#include <ndis.h>

#define NDEBUG
#include <debug.h>

#include "netwire.h"

#define NETWIRE_TAG 'rWeN'
#define NETWIRE_MAC_LENGTH 6

typedef struct _NETWIRE_ADAPTER
{
    LIST_ENTRY Link;
    ULONG AdapterIndex;
    NDIS_HANDLE FilterHandle;
    NDIS_HANDLE NblPool;
    ULONG IfIndex;
    ULONG MediaType;
    UCHAR MacAddress[NETWIRE_MAC_LENGTH];
    LONG Running;
    LONG Closing;
    LONG RefCount;
    KEVENT EmptyEvent;
    KSPIN_LOCK StateLock;
    KSPIN_LOCK EventLock;
    ULONG OldestEvent;
    ULONG EventCount;
    ULONG DroppedEvents;
    ULONGLONG NextSequence;
    NETWIRE_EVENT Events[NETWIRE_EVENT_RING_ENTRIES];
} NETWIRE_ADAPTER, *PNETWIRE_ADAPTER;

static KMT_MESSAGE_HANDLER NetwireMessageHandler;

static LIST_ENTRY NetwireAdapterList;
static KSPIN_LOCK NetwireAdapterListLock;
static volatile LONG NetwireNextAdapterIndex;
static NDIS_HANDLE NetwireFilterDriverHandle;
static NTSTATUS NetwireRegistrationStatus = STATUS_SUCCESS;

static
VOID
NetwireRecordEvent(
    _In_ PNETWIRE_ADAPTER Adapter,
    _In_ ULONG Direction,
    _In_ ULONG FrameLength,
    _In_ ULONG CapturedLength,
    _In_reads_bytes_(CapturedLength) const UCHAR *Data)
{
    LARGE_INTEGER Now;
    KIRQL OldIrql;
    ULONG Index;
    PNETWIRE_EVENT Event;

    ASSERT(CapturedLength <= NETWIRE_CAPTURE_BYTES);
    ASSERT(CapturedLength <= FrameLength);

    KeQuerySystemTime(&Now);
    KeAcquireSpinLock(&Adapter->EventLock, &OldIrql);

    if (Adapter->EventCount < NETWIRE_EVENT_RING_ENTRIES)
    {
        Index = (Adapter->OldestEvent + Adapter->EventCount) % NETWIRE_EVENT_RING_ENTRIES;
        Adapter->EventCount++;
    }
    else
    {
        Index = Adapter->OldestEvent;
        Adapter->OldestEvent = (Adapter->OldestEvent + 1) % NETWIRE_EVENT_RING_ENTRIES;
        Adapter->DroppedEvents++;
    }

    Event = &Adapter->Events[Index];
    Event->Sequence = ++Adapter->NextSequence;
    Event->Timestamp100ns = (ULONGLONG)Now.QuadPart;
    Event->AdapterIndex = Adapter->AdapterIndex;
    Event->Direction = Direction;
    Event->FrameLength = FrameLength;
    Event->CapturedLength = CapturedLength;
    if (CapturedLength != 0)
    {
        RtlCopyMemory(Event->Data, Data, CapturedLength);
    }

    KeReleaseSpinLock(&Adapter->EventLock, OldIrql);
}

static
ULONG
NetwireCopyNblHead(
    _In_ PNET_BUFFER_LIST NetBufferList,
    _Out_writes_bytes_(BufferLength) UCHAR *Buffer,
    _In_ ULONG BufferLength,
    _Out_ PULONG FrameLength)
{
    PNET_BUFFER NetBuffer;
    ULONG TotalLength = 0;
    ULONG Copied = 0;

    for (NetBuffer = NET_BUFFER_LIST_FIRST_NB(NetBufferList);
         NetBuffer != NULL;
         NetBuffer = NET_BUFFER_NEXT_NB(NetBuffer))
    {
        ULONG DataLength = NET_BUFFER_DATA_LENGTH(NetBuffer);
        ULONG Chunk;
        PVOID Data;

        if (TotalLength <= MAXULONG - DataLength)
        {
            TotalLength += DataLength;
        }
        else
        {
            TotalLength = MAXULONG;
        }

        if (Copied >= BufferLength || DataLength == 0)
        {
            continue;
        }

        Chunk = min(DataLength, BufferLength - Copied);
        Data = NdisGetDataBuffer(NetBuffer, Chunk, Buffer + Copied, 1, 0);
        if (Data == NULL)
        {
            break;
        }
        if (Data != Buffer + Copied)
        {
            RtlCopyMemory(Buffer + Copied, Data, Chunk);
        }
        Copied += Chunk;
    }

    *FrameLength = TotalLength;
    return Copied;
}

static
VOID
NetwireCaptureNbl(
    _In_ PNETWIRE_ADAPTER Adapter,
    _In_ ULONG Direction,
    _In_ PNET_BUFFER_LIST NetBufferList)
{
    UCHAR Buffer[NETWIRE_CAPTURE_BYTES];
    ULONG FrameLength;
    ULONG CapturedLength;

    CapturedLength = NetwireCopyNblHead(NetBufferList,
                                        Buffer,
                                        sizeof(Buffer),
                                        &FrameLength);
    if (CapturedLength != 0)
    {
        NetwireRecordEvent(Adapter, Direction, FrameLength, CapturedLength, Buffer);
    }
}

static
BOOLEAN
NetwireIsIsolatedPeerNbl(
    _In_ PNET_BUFFER_LIST NetBufferList)
{
    static const UCHAR PeerMac[NETWIRE_MAC_LENGTH] =
    {
        NETWIRE_PEER_MAC_0, NETWIRE_PEER_MAC_1, NETWIRE_PEER_MAC_2,
        NETWIRE_PEER_MAC_3, NETWIRE_PEER_MAC_4, NETWIRE_PEER_MAC_5
    };
    UCHAR Destination[NETWIRE_MAC_LENGTH];
    ULONG FrameLength;

    return NetwireCopyNblHead(NetBufferList, Destination, sizeof(Destination), &FrameLength) == sizeof(Destination) &&
           RtlCompareMemory(Destination, PeerMac, sizeof(Destination)) == sizeof(Destination);
}

static
BOOLEAN
NetwireReferenceAdapter(
    _In_ PNETWIRE_ADAPTER Adapter)
{
    KIRQL OldIrql;
    BOOLEAN Referenced = FALSE;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    if (!Adapter->Closing)
    {
        Adapter->RefCount++;
        Referenced = TRUE;
    }
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    return Referenced;
}

static
VOID
NetwireDereferenceAdapter(
    _In_ PNETWIRE_ADAPTER Adapter)
{
    KIRQL OldIrql;
    BOOLEAN Empty = FALSE;

    KeAcquireSpinLock(&Adapter->StateLock, &OldIrql);
    ASSERT(Adapter->RefCount > 0);
    Adapter->RefCount--;
    Empty = Adapter->RefCount == 0;
    KeReleaseSpinLock(&Adapter->StateLock, OldIrql);

    if (Empty)
    {
        KeSetEvent(&Adapter->EmptyEvent, IO_NO_INCREMENT, FALSE);
    }
}

static
PNETWIRE_ADAPTER
NetwireFindAdapter(
    _In_ ULONG AdapterIndex)
{
    PLIST_ENTRY Entry;
    PNETWIRE_ADAPTER Adapter = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&NetwireAdapterListLock, &OldIrql);
    for (Entry = NetwireAdapterList.Flink;
         Entry != &NetwireAdapterList;
         Entry = Entry->Flink)
    {
        PNETWIRE_ADAPTER Candidate = CONTAINING_RECORD(Entry, NETWIRE_ADAPTER, Link);

        if (Candidate->AdapterIndex == AdapterIndex &&
            NetwireReferenceAdapter(Candidate))
        {
            Adapter = Candidate;
            break;
        }
    }
    KeReleaseSpinLock(&NetwireAdapterListLock, OldIrql);

    return Adapter;
}

static
NDIS_STATUS
NTAPI
NetwireAttach(
    _In_ NDIS_HANDLE NdisFilterHandle,
    _In_ NDIS_HANDLE FilterDriverContext,
    _In_ PNDIS_FILTER_ATTACH_PARAMETERS AttachParameters)
{
    PNETWIRE_ADAPTER Adapter = NULL;
    NET_BUFFER_LIST_POOL_PARAMETERS PoolParameters;
    NDIS_FILTER_ATTRIBUTES FilterAttributes;
    NDIS_STATUS Status = NDIS_STATUS_SUCCESS;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(FilterDriverContext);
    PAGED_CODE();

    if (AttachParameters->MiniportMediaType != NdisMedium802_3)
    {
        return NDIS_STATUS_UNSUPPORTED_MEDIA;
    }

    Adapter = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Adapter), NETWIRE_TAG);
    if (Adapter == NULL)
    {
        return NDIS_STATUS_RESOURCES;
    }

    RtlZeroMemory(Adapter, sizeof(*Adapter));
    InitializeListHead(&Adapter->Link);
    Adapter->AdapterIndex = (ULONG)InterlockedIncrement(&NetwireNextAdapterIndex);
    Adapter->FilterHandle = NdisFilterHandle;
    Adapter->IfIndex = AttachParameters->BaseMiniportIfIndex;
    Adapter->MediaType = AttachParameters->MiniportMediaType;
    if (AttachParameters->MacAddressLength >= NETWIRE_MAC_LENGTH)
    {
        RtlCopyMemory(Adapter->MacAddress, AttachParameters->CurrentMacAddress, NETWIRE_MAC_LENGTH);
    }
    Adapter->RefCount = 1;
    KeInitializeEvent(&Adapter->EmptyEvent, NotificationEvent, FALSE);
    KeInitializeSpinLock(&Adapter->StateLock);
    KeInitializeSpinLock(&Adapter->EventLock);

    RtlZeroMemory(&PoolParameters, sizeof(PoolParameters));
    PoolParameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    PoolParameters.Header.Revision = NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.Header.Size = NDIS_SIZEOF_NET_BUFFER_LIST_POOL_PARAMETERS_REVISION_1;
    PoolParameters.ProtocolId = NDIS_PROTOCOL_ID_DEFAULT;
    PoolParameters.fAllocateNetBuffer = TRUE;
    PoolParameters.PoolTag = NETWIRE_TAG;
    Adapter->NblPool = NdisAllocateNetBufferListPool(NdisFilterHandle, &PoolParameters);
    if (Adapter->NblPool == NULL)
    {
        Status = NDIS_STATUS_RESOURCES;
        goto Exit;
    }

    RtlZeroMemory(&FilterAttributes, sizeof(FilterAttributes));
    FilterAttributes.Header.Type = NDIS_OBJECT_TYPE_FILTER_ATTRIBUTES;
    FilterAttributes.Header.Revision = NDIS_FILTER_ATTRIBUTES_REVISION_1;
    FilterAttributes.Header.Size = NDIS_SIZEOF_FILTER_ATTRIBUTES_REVISION_1;
    Status = NdisFSetAttributes(NdisFilterHandle, Adapter, &FilterAttributes);
    if (Status != NDIS_STATUS_SUCCESS)
    {
        goto Exit;
    }

    KeAcquireSpinLock(&NetwireAdapterListLock, &OldIrql);
    InsertTailList(&NetwireAdapterList, &Adapter->Link);
    KeReleaseSpinLock(&NetwireAdapterListLock, OldIrql);

    Adapter = NULL;

Exit:
    if (Adapter != NULL)
    {
        if (Adapter->NblPool != NULL)
        {
            NdisFreeNetBufferListPool(Adapter->NblPool);
        }
        ExFreePoolWithTag(Adapter, NETWIRE_TAG);
    }

    return Status;
}

static
VOID
NTAPI
NetwireDetach(
    _In_ NDIS_HANDLE FilterModuleContext)
{
    PNETWIRE_ADAPTER Adapter = FilterModuleContext;
    KIRQL OldIrql;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    ASSERT(InterlockedCompareExchange(&Adapter->Running, 0, 0) == 0);

    /* Lock order: adapter list, then adapter state. */
    KeAcquireSpinLock(&NetwireAdapterListLock, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&Adapter->StateLock);
    Adapter->Closing = TRUE;
    if (Adapter->Link.Flink != &Adapter->Link)
    {
        RemoveEntryList(&Adapter->Link);
        InitializeListHead(&Adapter->Link);
    }
    KeReleaseSpinLockFromDpcLevel(&Adapter->StateLock);
    KeReleaseSpinLock(&NetwireAdapterListLock, OldIrql);

    NetwireDereferenceAdapter(Adapter);
    KeWaitForSingleObject(&Adapter->EmptyEvent, Executive, KernelMode, FALSE, NULL);

    if (Adapter->NblPool != NULL)
    {
        NdisFreeNetBufferListPool(Adapter->NblPool);
    }
    ExFreePoolWithTag(Adapter, NETWIRE_TAG);
}

static
NDIS_STATUS
NTAPI
NetwirePause(
    _In_ NDIS_HANDLE FilterModuleContext,
    _In_ PNDIS_FILTER_PAUSE_PARAMETERS PauseParameters)
{
    PNETWIRE_ADAPTER Adapter = FilterModuleContext;

    UNREFERENCED_PARAMETER(PauseParameters);
    PAGED_CODE();

    InterlockedExchange(&Adapter->Running, FALSE);
    return NDIS_STATUS_SUCCESS;
}

static
NDIS_STATUS
NTAPI
NetwireRestart(
    _In_ NDIS_HANDLE FilterModuleContext,
    _In_ PNDIS_FILTER_RESTART_PARAMETERS RestartParameters)
{
    PNETWIRE_ADAPTER Adapter = FilterModuleContext;

    UNREFERENCED_PARAMETER(RestartParameters);
    PAGED_CODE();

    InterlockedExchange(&Adapter->Running, TRUE);
    return NDIS_STATUS_SUCCESS;
}

static
VOID
NTAPI
NetwireSendNetBufferLists(
    _In_ NDIS_HANDLE FilterModuleContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ NDIS_PORT_NUMBER PortNumber,
    _In_ ULONG SendFlags)
{
    PNETWIRE_ADAPTER Adapter = FilterModuleContext;
    PNET_BUFFER_LIST Current;
    PNET_BUFFER_LIST Next;
    PNET_BUFFER_LIST ForwardChain = NULL;
    PNET_BUFFER_LIST DropChain = NULL;
    PNET_BUFFER_LIST *ForwardTail = &ForwardChain;
    PNET_BUFFER_LIST *DropTail = &DropChain;

    for (Current = NetBufferLists;
         Current != NULL;
         Current = Next)
    {
        Next = NET_BUFFER_LIST_NEXT_NBL(Current);
        NET_BUFFER_LIST_NEXT_NBL(Current) = NULL;
        NetwireCaptureNbl(Adapter, NETWIRE_DIRECTION_TX, Current);

        if (NetwireIsIsolatedPeerNbl(Current))
        {
            *DropTail = Current;
            DropTail = &NET_BUFFER_LIST_NEXT_NBL(Current);
        }
        else
        {
            *ForwardTail = Current;
            ForwardTail = &NET_BUFFER_LIST_NEXT_NBL(Current);
        }
    }

    if (ForwardChain != NULL)
    {
        NdisFSendNetBufferLists(Adapter->FilterHandle, ForwardChain, PortNumber, SendFlags);
    }
    if (DropChain != NULL)
    {
        /* Complete synthetic-peer frames locally so the host network cannot answer them. */
        for (Current = DropChain;
             Current != NULL;
             Current = NET_BUFFER_LIST_NEXT_NBL(Current))
        {
            NET_BUFFER_LIST_STATUS(Current) = NDIS_STATUS_SUCCESS;
        }
        NdisFSendNetBufferListsComplete(Adapter->FilterHandle,
                                        DropChain,
                                        NDIS_TEST_SEND_AT_DISPATCH_LEVEL(SendFlags) ?
                                        NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL : 0);
    }
}

static
VOID
NTAPI
NetwireSendNetBufferListsComplete(
    _In_ NDIS_HANDLE FilterModuleContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG SendCompleteFlags)
{
    PNETWIRE_ADAPTER Adapter = FilterModuleContext;

    NdisFSendNetBufferListsComplete(Adapter->FilterHandle, NetBufferLists, SendCompleteFlags);
}

static
VOID
NTAPI
NetwireCancelSendNetBufferLists(
    _In_ NDIS_HANDLE FilterModuleContext,
    _In_ PVOID CancelId)
{
    PNETWIRE_ADAPTER Adapter = FilterModuleContext;

    NdisFCancelSendNetBufferLists(Adapter->FilterHandle, CancelId);
}

static
VOID
NTAPI
NetwireReceiveNetBufferLists(
    _In_ NDIS_HANDLE FilterModuleContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ NDIS_PORT_NUMBER PortNumber,
    _In_ ULONG NumberOfNetBufferLists,
    _In_ ULONG ReceiveFlags)
{
    PNETWIRE_ADAPTER Adapter = FilterModuleContext;
    PNET_BUFFER_LIST Current;

    for (Current = NetBufferLists;
         Current != NULL;
         Current = NET_BUFFER_LIST_NEXT_NBL(Current))
    {
        NetwireCaptureNbl(Adapter, NETWIRE_DIRECTION_RX, Current);
    }
    NdisFIndicateReceiveNetBufferLists(Adapter->FilterHandle,
                                       NetBufferLists,
                                       PortNumber,
                                       NumberOfNetBufferLists,
                                       ReceiveFlags);
}

static
VOID
NTAPI
NetwireReturnNetBufferLists(
    _In_ NDIS_HANDLE FilterModuleContext,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG ReturnFlags)
{
    PNETWIRE_ADAPTER Adapter = FilterModuleContext;

    NdisFReturnNetBufferLists(Adapter->FilterHandle, NetBufferLists, ReturnFlags);
}

static
VOID
NTAPI
NetwireStatus(
    _In_ NDIS_HANDLE FilterModuleContext,
    _In_ PNDIS_STATUS_INDICATION StatusIndication)
{
    PNETWIRE_ADAPTER Adapter = FilterModuleContext;

    NdisFIndicateStatus(Adapter->FilterHandle, StatusIndication);
}

static
NTSTATUS
NetwireQueryAdapters(
    _Out_ PVOID Buffer,
    _In_ SIZE_T OutputLength,
    _Out_ PSIZE_T BytesReturned)
{
    PNETWIRE_ADAPTER_QUERY Query = Buffer;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    ULONG Count = 0;

    if (OutputLength < sizeof(*Query))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(Query, sizeof(*Query));
    Query->RegistrationStatus = NetwireRegistrationStatus;

    KeAcquireSpinLock(&NetwireAdapterListLock, &OldIrql);
    for (Entry = NetwireAdapterList.Flink;
         Entry != &NetwireAdapterList && Count < NETWIRE_MAX_ADAPTERS;
         Entry = Entry->Flink)
    {
        PNETWIRE_ADAPTER Adapter = CONTAINING_RECORD(Entry, NETWIRE_ADAPTER, Link);
        PNETWIRE_ADAPTER_INFO Info = &Query->Adapters[Count];

        Info->AdapterIndex = Adapter->AdapterIndex;
        Info->IfIndex = Adapter->IfIndex;
        Info->MediaType = Adapter->MediaType;
        Info->Running = (ULONG)InterlockedCompareExchange(&Adapter->Running, 0, 0);
        RtlCopyMemory(Info->MacAddress, Adapter->MacAddress, NETWIRE_MAC_LENGTH);
        Count++;
    }
    KeReleaseSpinLock(&NetwireAdapterListLock, OldIrql);

    Query->Count = Count;
    *BytesReturned = sizeof(*Query);
    return STATUS_SUCCESS;
}

static
VOID
NetwireClearAdapterEvents(
    _In_ PNETWIRE_ADAPTER Adapter)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->EventLock, &OldIrql);
    Adapter->OldestEvent = 0;
    Adapter->EventCount = 0;
    Adapter->DroppedEvents = 0;
    Adapter->NextSequence = 0;
    KeReleaseSpinLock(&Adapter->EventLock, OldIrql);
}

static
NTSTATUS
NetwireClearEvents(
    _In_ PVOID Buffer,
    _In_ SIZE_T InputLength)
{
    PNETWIRE_CLEAR_EVENTS Clear = Buffer;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    if (InputLength < sizeof(*Clear))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    if (Clear->AdapterIndex != NETWIRE_ALL_ADAPTERS)
    {
        PNETWIRE_ADAPTER Adapter = NetwireFindAdapter(Clear->AdapterIndex);

        if (Adapter == NULL)
        {
            return STATUS_NOT_FOUND;
        }
        NetwireClearAdapterEvents(Adapter);
        NetwireDereferenceAdapter(Adapter);
        return STATUS_SUCCESS;
    }

    KeAcquireSpinLock(&NetwireAdapterListLock, &OldIrql);
    for (Entry = NetwireAdapterList.Flink;
         Entry != &NetwireAdapterList;
         Entry = Entry->Flink)
    {
        NetwireClearAdapterEvents(CONTAINING_RECORD(Entry, NETWIRE_ADAPTER, Link));
    }
    KeReleaseSpinLock(&NetwireAdapterListLock, OldIrql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NetwireReadEvents(
    _Inout_ PVOID Buffer,
    _In_ SIZE_T InputLength,
    _In_ SIZE_T OutputLength,
    _Out_ PSIZE_T BytesReturned)
{
    NETWIRE_EVENT_QUERY Input;
    PNETWIRE_EVENT_QUERY Query = Buffer;
    PNETWIRE_ADAPTER Adapter;
    KIRQL OldIrql;
    ULONG RingIndex;
    ULONG Copied = 0;
    ULONG More = 0;
    ULONG i;

    if (InputLength < FIELD_OFFSET(NETWIRE_EVENT_QUERY, EventsReturned) ||
        OutputLength < sizeof(*Query))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    Input.AdapterIndex = Query->AdapterIndex;
    Input.MaxEvents = Query->MaxEvents;
    Input.LastSequence = Query->LastSequence;
    if (Input.MaxEvents > NETWIRE_MAX_QUERY_EVENTS)
    {
        Input.MaxEvents = NETWIRE_MAX_QUERY_EVENTS;
    }

    Adapter = NetwireFindAdapter(Input.AdapterIndex);
    if (Adapter == NULL)
    {
        return STATUS_NOT_FOUND;
    }

    RtlZeroMemory(Query, sizeof(*Query));
    Query->AdapterIndex = Input.AdapterIndex;
    Query->MaxEvents = Input.MaxEvents;
    Query->LastSequence = Input.LastSequence;

    KeAcquireSpinLock(&Adapter->EventLock, &OldIrql);
    for (i = 0; i < Adapter->EventCount; i++)
    {
        RingIndex = (Adapter->OldestEvent + i) % NETWIRE_EVENT_RING_ENTRIES;
        if (Adapter->Events[RingIndex].Sequence <= Input.LastSequence)
        {
            continue;
        }
        if (Copied >= Input.MaxEvents)
        {
            More = 1;
            break;
        }
        RtlCopyMemory(&Query->Events[Copied], &Adapter->Events[RingIndex], sizeof(Query->Events[Copied]));
        Copied++;
    }
    Query->Dropped = Adapter->DroppedEvents;
    KeReleaseSpinLock(&Adapter->EventLock, OldIrql);

    Query->EventsReturned = Copied;
    Query->More = More;
    *BytesReturned = sizeof(*Query);

    NetwireDereferenceAdapter(Adapter);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NetwireInjectFrame(
    _In_ PVOID Buffer,
    _In_ SIZE_T InputLength)
{
    PNETWIRE_INJECT_FRAME Inject = Buffer;
    PNETWIRE_ADAPTER Adapter = NULL;
    PUCHAR Frame = NULL;
    PMDL Mdl = NULL;
    PNET_BUFFER_LIST Nbl = NULL;
    ULONG FrameLength;
    NTSTATUS Status = STATUS_SUCCESS;

    if (InputLength < FIELD_OFFSET(NETWIRE_INJECT_FRAME, Frame))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    FrameLength = Inject->FrameLength;
    if (FrameLength < 14 ||
        FrameLength > NETWIRE_MAX_FRAME_LENGTH ||
        InputLength < FIELD_OFFSET(NETWIRE_INJECT_FRAME, Frame) + FrameLength)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Adapter = NetwireFindAdapter(Inject->AdapterIndex);
    if (Adapter == NULL)
    {
        return STATUS_NOT_FOUND;
    }
    if (!InterlockedCompareExchange(&Adapter->Running, 0, 0))
    {
        Status = STATUS_DEVICE_NOT_READY;
        goto Exit;
    }

    Frame = ExAllocatePoolWithTag(NonPagedPoolNx, FrameLength, NETWIRE_TAG);
    if (Frame == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Exit;
    }
    RtlCopyMemory(Frame, Inject->Frame, FrameLength);

    Mdl = NdisAllocateMdl(Adapter->FilterHandle, Frame, FrameLength);
    if (Mdl == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Exit;
    }

    Nbl = NdisAllocateNetBufferAndNetBufferList(Adapter->NblPool, 0, 0, Mdl, 0, FrameLength);
    if (Nbl == NULL)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Exit;
    }
    Nbl->SourceHandle = Adapter->FilterHandle;

    NetwireRecordEvent(Adapter,
                       NETWIRE_DIRECTION_INJECT,
                       FrameLength,
                       min(FrameLength, NETWIRE_CAPTURE_BYTES),
                       Frame);

    NdisFIndicateReceiveNetBufferLists(Adapter->FilterHandle,
                                       Nbl,
                                       NDIS_DEFAULT_PORT_NUMBER,
                                       1,
                                       NDIS_RECEIVE_FLAGS_RESOURCES);

    /* RESOURCES keeps NBL ownership here, so receivers must copy before returning. */
    NdisFreeNetBufferList(Nbl);
    Nbl = NULL;

Exit:
    if (Nbl != NULL)
    {
        NdisFreeNetBufferList(Nbl);
    }
    if (Mdl != NULL)
    {
        NdisFreeMdl(Mdl);
    }
    if (Frame != NULL)
    {
        ExFreePoolWithTag(Frame, NETWIRE_TAG);
    }
    if (Adapter != NULL)
    {
        NetwireDereferenceAdapter(Adapter);
    }

    return Status;
}

static
NTSTATUS
NetwireMessageHandler(
    IN PDEVICE_OBJECT DeviceObject,
    IN ULONG ControlCode,
    IN PVOID Buffer OPTIONAL,
    IN SIZE_T InLength,
    IN OUT PSIZE_T OutLength)
{
    NTSTATUS Status;
    SIZE_T OutputLength = *OutLength;

    UNREFERENCED_PARAMETER(DeviceObject);
    PAGED_CODE();

    *OutLength = 0;

    switch (ControlCode)
    {
        case IOCTL_NETWIRE_QUERY_ADAPTERS:
            if (Buffer == NULL)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Status = NetwireQueryAdapters(Buffer, OutputLength, OutLength);
            break;

        case IOCTL_NETWIRE_CLEAR_EVENTS:
            if (Buffer == NULL)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Status = NetwireClearEvents(Buffer, InLength);
            break;

        case IOCTL_NETWIRE_READ_EVENTS:
            if (Buffer == NULL)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Status = NetwireReadEvents(Buffer, InLength, OutputLength, OutLength);
            break;

        case IOCTL_NETWIRE_INJECT_FRAME:
            if (Buffer == NULL)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }
            Status = NetwireInjectFrame(Buffer, InLength);
            break;

        default:
            Status = STATUS_NOT_SUPPORTED;
            break;
    }

    return Status;
}

NTSTATUS
TestEntry(
    IN PDRIVER_OBJECT DriverObject,
    IN PCUNICODE_STRING RegistryPath,
    OUT PCWSTR *DeviceName,
    IN OUT INT *Flags)
{
    NDIS_FILTER_DRIVER_CHARACTERISTICS Characteristics;
    UNICODE_STRING ServiceName;
    UNICODE_STRING UniqueName;
    UNICODE_STRING FriendlyName;
    NTSTATUS Status;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);
    UNREFERENCED_PARAMETER(Flags);

    *DeviceName = L"Netwire";
    Status = KmtRegisterMessageHandler(0, NULL, NetwireMessageHandler);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    InitializeListHead(&NetwireAdapterList);
    KeInitializeSpinLock(&NetwireAdapterListLock);
    NetwireNextAdapterIndex = 0;

    RtlInitUnicodeString(&ServiceName, L"Kmtest-Netwire");
    RtlInitUnicodeString(&UniqueName, L"{6E657477-6972-6500-0000-000000000001}");
    RtlInitUnicodeString(&FriendlyName, L"LiberNT Netwire Test Filter");

    RtlZeroMemory(&Characteristics, sizeof(Characteristics));
    Characteristics.Header.Type = NDIS_OBJECT_TYPE_FILTER_DRIVER_CHARACTERISTICS;
    Characteristics.Header.Revision = NDIS_FILTER_DRIVER_CHARACTERISTICS_REVISION_1;
    Characteristics.Header.Size = NDIS_SIZEOF_FILTER_DRIVER_CHARACTERISTICS_REVISION_1;
    Characteristics.MajorNdisVersion = 6;
    Characteristics.MinorNdisVersion = 0;
    Characteristics.MajorDriverVersion = 1;
    Characteristics.MinorDriverVersion = 0;
    Characteristics.Flags = 0;
    Characteristics.FriendlyName = FriendlyName;
    Characteristics.UniqueName = UniqueName;
    Characteristics.ServiceName = ServiceName;
    Characteristics.AttachHandler = NetwireAttach;
    Characteristics.DetachHandler = NetwireDetach;
    Characteristics.RestartHandler = NetwireRestart;
    Characteristics.PauseHandler = NetwirePause;
    Characteristics.SendNetBufferListsHandler = NetwireSendNetBufferLists;
    Characteristics.SendNetBufferListsCompleteHandler = NetwireSendNetBufferListsComplete;
    Characteristics.CancelSendNetBufferListsHandler = NetwireCancelSendNetBufferLists;
    Characteristics.ReceiveNetBufferListsHandler = NetwireReceiveNetBufferLists;
    Characteristics.ReturnNetBufferListsHandler = NetwireReturnNetBufferLists;
    /* NULL OID and PnP callbacks let NDIS bypass or forward them outside this test. */
    Characteristics.StatusHandler = NetwireStatus;

    NetwireRegistrationStatus = NdisFRegisterFilterDriver(DriverObject,
                                                          NULL,
                                                          &Characteristics,
                                                          &NetwireFilterDriverHandle);
    ok_eq_hex(NetwireRegistrationStatus, STATUS_SUCCESS);
    return STATUS_SUCCESS;
}

VOID
TestUnload(
    IN PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);

    (VOID)KmtUnregisterMessageHandler(0, NULL, NetwireMessageHandler);
    if (NetwireFilterDriverHandle != NULL)
    {
        NdisFDeregisterFilterDriver(NetwireFilterDriverHandle);
        NetwireFilterDriverHandle = NULL;
    }
}
