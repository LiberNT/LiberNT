/*
 * PROJECT:     LiberNT NDIS library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Native NDIS 6 protocol datapath: sends, returns and OID requests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "ndis6_internal.h"

#ifndef EXPORT
#define EXPORT NTAPI
#endif

/* ------------------------------------------------------------------ */
/*  Native NDIS 6 protocol datapath                                   */
/* ------------------------------------------------------------------ */

static ULONG
Ndis6SendFlagsToCompletionFlags(
    _In_ ULONG SendFlags)
{
    ULONG SendCompleteFlags = 0;

    if (SendFlags & NDIS_SEND_FLAGS_DISPATCH_LEVEL)
        SendCompleteFlags |= NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL;
    if (SendFlags & NDIS_SEND_FLAGS_SINGLE_QUEUE)
        SendCompleteFlags |= NDIS_SEND_COMPLETE_FLAGS_SINGLE_QUEUE;
    if (SendFlags & NDIS_SEND_FLAGS_SWITCH_SINGLE_SOURCE)
        SendCompleteFlags |= NDIS_SEND_COMPLETE_FLAGS_SWITCH_SINGLE_SOURCE;
    return SendCompleteFlags;
}

VOID
EXPORT
NdisSendNetBufferLists(
    _In_ NDIS_HANDLE NdisBindingHandle,
    _In_ PNET_BUFFER_LIST NetBufferList,
    _In_ NDIS_PORT_NUMBER PortNumber,
    _In_ ULONG SendFlags)
{
    PNDIS6_PROTOCOL_BINDING Binding = (PNDIS6_PROTOCOL_BINDING)NdisBindingHandle;
    PLOGICAL_ADAPTER        Adapter;
    PNDIS6_ADAPTER_EXT      Ext;
    PNET_BUFFER_LIST        CurrentNbl;
    PNET_BUFFER_LIST        NextNbl;
    ULONG                   SendCompleteFlags;

    if (Binding == NULL || NetBufferList == NULL)
        return;

    SendCompleteFlags = Ndis6SendFlagsToCompletionFlags(SendFlags);

    if (!Ndis6ReferenceProtocolBinding(Binding))
    {
        /* The binding is closing (or already ran down); without a reference
         * it may be freed at any moment, so the completion handler cannot be
         * called. The NBLs are caller-owned — flag them and bail. A protocol
         * racing sends against its own NdisCloseAdapterEx violates the NDIS
         * contract and forfeits the completion callback. */
        for (CurrentNbl = NetBufferList; CurrentNbl != NULL;
             CurrentNbl = NET_BUFFER_LIST_NEXT_NBL(CurrentNbl))
        {
            NET_BUFFER_LIST_STATUS(CurrentNbl) = NDIS_STATUS_CLOSING;
        }
        return;
    }

    if (InterlockedCompareExchange(&Binding->State, NDIS6_PROTOCOL_STATE_RUNNING, NDIS6_PROTOCOL_STATE_RUNNING) !=
        NDIS6_PROTOCOL_STATE_RUNNING)
    {
        for (CurrentNbl = NetBufferList; CurrentNbl != NULL;
             CurrentNbl = NET_BUFFER_LIST_NEXT_NBL(CurrentNbl))
        {
            NET_BUFFER_LIST_STATUS(CurrentNbl) = NDIS_STATUS_PAUSED;
        }
        if (Binding->DriverBlock != NULL &&
            Binding->DriverBlock->Characteristics.SendNetBufferListsCompleteHandler != NULL)
        {
            Binding->DriverBlock->Characteristics.SendNetBufferListsCompleteHandler(Binding->ProtocolBindingContext, NetBufferList, SendCompleteFlags);
        }
        Ndis6DereferenceProtocolBinding(Binding);
        return;
    }

    Adapter = Binding->Adapter;
    if (Binding->IsLegacyMiniport)
    {
        Ndis6LegacySendNetBufferLists(Binding, NetBufferList, PortNumber,
                                      SendFlags, SendCompleteFlags);
        Ndis6DereferenceProtocolBinding(Binding);
        return;
    }
    Ext = (Adapter != NULL && Adapter->IsNdis6) ? NDIS6_EXT(Adapter) : NULL;
    if (Ext == NULL || Ext->DriverBlock == NULL || Ext->DriverBlock->Characteristics.SendNetBufferListsHandler == NULL)
    {
        /* No usable adapter underneath, but the binding reference is held, so
         * the chain can be handed back through the completion handler. */
        for (CurrentNbl = NetBufferList; CurrentNbl != NULL;
             CurrentNbl = NET_BUFFER_LIST_NEXT_NBL(CurrentNbl))
        {
            NET_BUFFER_LIST_STATUS(CurrentNbl) = NDIS_STATUS_FAILURE;
        }
        if (Binding->DriverBlock != NULL &&
            Binding->DriverBlock->Characteristics.SendNetBufferListsCompleteHandler != NULL)
        {
            Binding->DriverBlock->Characteristics.SendNetBufferListsCompleteHandler(Binding->ProtocolBindingContext, NetBufferList, SendCompleteFlags);
        }
        Ndis6DereferenceProtocolBinding(Binding);
        return;
    }

    /* SourceHandle = Binding marks a native send so completion routes to the
     * protocol's SendNetBufferListsCompleteHandler, not the legacy bridge
     * path. NdisReserved[1] carries the binding reference ownership marker
     * until the completion path releases it. */
    for (CurrentNbl = NetBufferList; CurrentNbl != NULL; CurrentNbl = NextNbl)
    {
        NextNbl = NET_BUFFER_LIST_NEXT_NBL(CurrentNbl);
        NET_BUFFER_LIST_NEXT_NBL(CurrentNbl) = NULL;

        if (!Ndis6ReferenceProtocolBinding(Binding))
        {
            NET_BUFFER_LIST_STATUS(CurrentNbl) = NDIS_STATUS_CLOSING;
            if (Binding->DriverBlock->Characteristics.SendNetBufferListsCompleteHandler != NULL)
                Binding->DriverBlock->Characteristics.SendNetBufferListsCompleteHandler(Binding->ProtocolBindingContext, CurrentNbl, SendCompleteFlags);
            continue;
        }

        if (!Ndis6ReferenceNativeTransmit(Ext))
        {
            NET_BUFFER_LIST_STATUS(CurrentNbl) = NDIS_STATUS_PAUSED;
            if (Binding->DriverBlock->Characteristics.SendNetBufferListsCompleteHandler != NULL)
                Binding->DriverBlock->Characteristics.SendNetBufferListsCompleteHandler(Binding->ProtocolBindingContext, CurrentNbl, SendCompleteFlags);
            Ndis6DereferenceProtocolBinding(Binding);
            continue;
        }

        CurrentNbl->SourceHandle      = (NDIS_HANDLE)Binding;
        CurrentNbl->NdisReserved[1]   = Binding;

        Ndis6FilterDispatchSend(Adapter, CurrentNbl, PortNumber, SendFlags);
    }

    Ndis6DereferenceProtocolBinding(Binding);
}

VOID
EXPORT
NdisReturnNetBufferLists(
    _In_ NDIS_HANDLE NdisBindingHandle,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG ReturnFlags)
{
    PNDIS6_PROTOCOL_BINDING Binding = (PNDIS6_PROTOCOL_BINDING)NdisBindingHandle;
    PNET_BUFFER_LIST        CurrentNbl;
    PNET_BUFFER_LIST        NextNbl;

    if (Binding == NULL || NetBufferLists == NULL)
        return;

    /* Hand the receive NBLs back to the miniport's ReturnNetBufferListsHandler
     * via the filter chain. Each NBL carries the native receive context that
     * keeps this binding alive until the protocol releases its final NBL. */
    for (CurrentNbl = NetBufferLists; CurrentNbl != NULL; CurrentNbl = NextNbl)
    {
        NextNbl = NET_BUFFER_LIST_NEXT_NBL(CurrentNbl);
        NET_BUFFER_LIST_NEXT_NBL(CurrentNbl) = NULL;

        Ndis6RxReturnNativeNetBufferList(Binding, CurrentNbl, ReturnFlags);
    }
}

/* Every open of an adapter keeps its own packet filter, and the miniport is
 * programmed with their union: one protocol asking for directed frames only
 * must not take broadcasts away from another. */
static BOOLEAN
Ndis6UpdateOpenPacketFilter(
    _In_ PNDIS6_PROTOCOL_BINDING Binding,
    _In_ BOOLEAN Store,
    _In_ ULONG Filter,
    _Out_opt_ PULONG Previous,
    _Out_ PULONG Combined)
{
    PLOGICAL_ADAPTER Adapter = Binding->Adapter;
    PNDIS6_ADAPTER_EXT Ext;
    PLIST_ENTRY Head, Entry;
    KSPIN_LOCK *Lock;
    KIRQL OldIrql;

    *Combined = 0;
    if (Adapter == NULL)
        return FALSE;
    if (Binding->IsLegacyMiniport)
    {
        Head = &Adapter->Ndis6LegacyBindingList;
        Lock = &Adapter->Ndis6LegacyBindingLock;
    }
    else
    {
        Ext = NDIS6_EXT(Adapter);
        if (Ext == NULL)
            return FALSE;
        Head = &Ext->ProtocolBindingList;
        Lock = &Ext->ProtocolBindingListLock;
    }

    KeAcquireSpinLock(Lock, &OldIrql);
    if (Previous != NULL)
        *Previous = Binding->PacketFilter;
    if (Store)
        Binding->PacketFilter = Filter;
    for (Entry = Head->Flink; Entry != Head; Entry = Entry->Flink)
        *Combined |= CONTAINING_RECORD(Entry, NDIS6_PROTOCOL_BINDING, AdapterLink)->PacketFilter;
    KeReleaseSpinLock(Lock, OldIrql);
    return TRUE;
}

static NDIS_STATUS
Ndis6LegacySetOpenPacketFilter(
    _In_ PNDIS6_PROTOCOL_BINDING Binding,
    _Inout_ PNDIS_OID_REQUEST Request,
    _In_ ULONG Filter)
{
    ULONG Previous, Combined, Programmed, Transferred, Ignored;
    NDIS_STATUS Status;

    if (!Ndis6UpdateOpenPacketFilter(Binding, TRUE, Filter, &Previous, &Combined))
        return NDIS_STATUS_CLOSING;

    do
    {
        Programmed = Combined;
        Transferred = 0;
        Status = MiniSetInformation(Binding->Adapter, OID_GEN_CURRENT_PACKET_FILTER,
                                    sizeof(Programmed), &Programmed, &Transferred);
        if (Status != NDIS_STATUS_SUCCESS)
        {
            Ndis6UpdateOpenPacketFilter(Binding, TRUE, Previous, NULL, &Ignored);
            return Status;
        }
        /* Another open may have changed its filter while this union was programmed */
        Ndis6UpdateOpenPacketFilter(Binding, FALSE, 0, NULL, &Combined);
    } while (Combined != Programmed);

    Request->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
    return NDIS_STATUS_SUCCESS;
}

VOID
Ndis6CompleteOpenPacketFilter(
    _In_ PNDIS6_PROTOCOL_PENDING_OID Pending,
    _Inout_ PNDIS_OID_REQUEST OidRequest,
    _In_ NDIS_STATUS Status)
{
    ULONG Ignored;

    if (Pending == NULL || Pending->CallerPacketFilterBuffer == NULL)
        return;

    OidRequest->DATA.SET_INFORMATION.InformationBuffer = Pending->CallerPacketFilterBuffer;
    Pending->CallerPacketFilterBuffer = NULL;
    if (Status == NDIS_STATUS_SUCCESS)
        OidRequest->DATA.SET_INFORMATION.BytesRead = sizeof(ULONG);
    else
        Ndis6UpdateOpenPacketFilter(Pending->Binding, TRUE, Pending->PreviousPacketFilter, NULL, &Ignored);
    /* FIXME: an open that changes its filter while this union is in flight is not reprogrammed */
}

static NDIS_STATUS
Ndis6LegacyProtocolOidRequest(
    _In_ PNDIS6_PROTOCOL_BINDING Binding,
    _Inout_ PNDIS_OID_REQUEST Request)
{
    PLOGICAL_ADAPTER Adapter = Binding->Adapter;
    NDIS_STATUS Status;
    ULONG Transferred = 0;
    PVOID Buffer;
    ULONG Length;
    NDIS_OID Oid;

    if (Request->Header.Type != NDIS_OBJECT_TYPE_OID_REQUEST ||
        Request->Header.Revision < NDIS_OID_REQUEST_REVISION_1 ||
        Request->Header.Size < NDIS_SIZEOF_OID_REQUEST_REVISION_1 ||
        Request->PortNumber != NDIS_DEFAULT_PORT_NUMBER)
        return NDIS_STATUS_INVALID_PARAMETER;

    if (KeGetCurrentIrql() != PASSIVE_LEVEL)
        return NDIS_STATUS_NOT_SUPPORTED;

    if (Adapter == NULL || Adapter->IsNdis6 ||
        InterlockedCompareExchange(&Adapter->Ndis6LegacyBindingsClosing, 0, 0) != 0 ||
        Adapter->NdisMiniportBlock.PnPDeviceState != NdisPnPDeviceStarted)
        return NDIS_STATUS_CLOSING;

    switch (Request->RequestType)
    {
        case NdisRequestQueryInformation:
            Oid = Request->DATA.QUERY_INFORMATION.Oid;
            Buffer = Request->DATA.QUERY_INFORMATION.InformationBuffer;
            Length = Request->DATA.QUERY_INFORMATION.InformationBufferLength;
            Request->DATA.QUERY_INFORMATION.BytesWritten = 0;
            Request->DATA.QUERY_INFORMATION.BytesNeeded = 0;
            if (Length != 0 && Buffer == NULL)
                return NDIS_STATUS_INVALID_PARAMETER;
            if (Oid == OID_GEN_CURRENT_PACKET_FILTER)
            {
                /* An open reads back its own filter, not the miniport's union */
                if (Length < sizeof(ULONG))
                {
                    Request->DATA.QUERY_INFORMATION.BytesNeeded = sizeof(ULONG);
                    return NDIS_STATUS_INVALID_LENGTH;
                }
                *(PULONG)Buffer = ReadULongNoFence(&Binding->PacketFilter);
                Request->DATA.QUERY_INFORMATION.BytesWritten = sizeof(ULONG);
                return NDIS_STATUS_SUCCESS;
            }
            Status = MiniQueryInformation(Adapter, Oid, Length, Buffer, &Transferred);
            Request->DATA.QUERY_INFORMATION.BytesWritten = Transferred;
            return Status;

        case NdisRequestSetInformation:
            Oid = Request->DATA.SET_INFORMATION.Oid;
            Buffer = Request->DATA.SET_INFORMATION.InformationBuffer;
            Length = Request->DATA.SET_INFORMATION.InformationBufferLength;
            Request->DATA.SET_INFORMATION.BytesRead = 0;
            Request->DATA.SET_INFORMATION.BytesNeeded = 0;
            if (Length != 0 && Buffer == NULL)
                return NDIS_STATUS_INVALID_PARAMETER;
            if (Oid == OID_GEN_CURRENT_PACKET_FILTER)
            {
                if (Length < sizeof(ULONG))
                {
                    Request->DATA.SET_INFORMATION.BytesNeeded = sizeof(ULONG);
                    return NDIS_STATUS_INVALID_LENGTH;
                }
                return Ndis6LegacySetOpenPacketFilter(Binding, Request, *(PULONG)Buffer);
            }
            Status = MiniSetInformation(Adapter, Oid, Length, Buffer, &Transferred);
            Request->DATA.SET_INFORMATION.BytesRead = Transferred;
            if (Status == NDIS_STATUS_SUCCESS &&
                Oid == OID_GEN_CURRENT_LOOKAHEAD &&
                Length >= sizeof(ULONG) && Transferred >= sizeof(ULONG))
                Adapter->NdisMiniportBlock.CurrentLookahead = *(PULONG)Buffer;
            return Status;

        default:
            return NDIS_STATUS_NOT_SUPPORTED;
    }
}

NDIS_STATUS
EXPORT
NdisOidRequest(
    _In_ NDIS_HANDLE NdisBindingHandle,
    _In_ PNDIS_OID_REQUEST OidRequest)
{
    PNDIS6_PROTOCOL_BINDING    Binding;
    PLOGICAL_ADAPTER           Adapter;
    PNDIS6_ADAPTER_EXT         Ext;
    PNDIS6_PROTOCOL_PENDING_OID Pending = NULL;
    NDIS_STATUS                Status;
    KIRQL                      OldIrql;

    if (NdisBindingHandle == NULL || OidRequest == NULL)
        return NDIS_STATUS_INVALID_PARAMETER;

    Binding = (PNDIS6_PROTOCOL_BINDING)NdisBindingHandle;
    if (!Ndis6ReferenceProtocolBinding(Binding))
        return NDIS_STATUS_CLOSING;

    Adapter = Binding->Adapter;
    if (Binding->IsLegacyMiniport)
    {
        Status = Ndis6LegacyProtocolOidRequest(Binding, OidRequest);
        Ndis6DereferenceProtocolBinding(Binding);
        return Status;
    }
    if (Adapter == NULL || !Adapter->IsNdis6 || Binding->DriverBlock == NULL)
    {
        Ndis6DereferenceProtocolBinding(Binding);
        return NDIS_STATUS_INVALID_PARAMETER;
    }

    Ext = NDIS6_EXT(Adapter);
    if (Ext == NULL || Ext->DriverBlock == NULL)
    {
        Ndis6DereferenceProtocolBinding(Binding);
        return NDIS_STATUS_NOT_SUPPORTED;
    }

    if (OidRequest->RequestType == NdisRequestQueryInformation &&
        OidRequest->DATA.QUERY_INFORMATION.Oid == OID_GEN_CURRENT_PACKET_FILTER &&
        OidRequest->DATA.QUERY_INFORMATION.InformationBuffer != NULL &&
        OidRequest->DATA.QUERY_INFORMATION.InformationBufferLength >= sizeof(ULONG))
    {
        /* An open reads back its own filter, not the miniport's union */
        *(PULONG)OidRequest->DATA.QUERY_INFORMATION.InformationBuffer = ReadULongNoFence(&Binding->PacketFilter);
        OidRequest->DATA.QUERY_INFORMATION.BytesWritten = sizeof(ULONG);
        OidRequest->DATA.QUERY_INFORMATION.BytesNeeded = 0;
        Ndis6DereferenceProtocolBinding(Binding);
        return NDIS_STATUS_SUCCESS;
    }

    /* For a real protocol binding we can wire async completion. Allocate
     * a pending context and keep the protocol's RequestId unchanged. */
    if (Binding != NULL)
    {
        Pending = (PNDIS6_PROTOCOL_PENDING_OID)ExAllocatePoolWithTag(
            NonPagedPool, sizeof(NDIS6_PROTOCOL_PENDING_OID),
            NDIS6_PROTOCOL_PENDING_OID_TAG);
        if (Pending == NULL)
        {
            Ndis6DereferenceProtocolBinding(Binding);
            return NDIS_STATUS_RESOURCES;
        }

        RtlZeroMemory(Pending, sizeof(*Pending));
        Pending->Signature         = NDIS6_PROTOCOL_PENDING_OID_SIGNATURE;
        Pending->Binding           = Binding;
        Pending->References        = 2; /* call stack + pending-list ownership */
        Pending->Listed            = TRUE;
        Pending->DirectRequest     = FALSE;

        KeAcquireSpinLock(&Binding->PendingOidRequestsLock, &OldIrql);
        InsertTailList(&Binding->PendingOidRequests, &Pending->ListEntry);
        KeReleaseSpinLock(&Binding->PendingOidRequestsLock, OldIrql);

        /* NdisReserved belongs to NDIS; RequestId remains caller-opaque all
         * the way through filters and the miniport. */
        Ndis6SetPendingOidContext(OidRequest, Pending);

        if (OidRequest->RequestType == NdisRequestSetInformation &&
            OidRequest->DATA.SET_INFORMATION.Oid == OID_GEN_CURRENT_PACKET_FILTER &&
            OidRequest->DATA.SET_INFORMATION.InformationBuffer != NULL &&
            OidRequest->DATA.SET_INFORMATION.InformationBufferLength == sizeof(ULONG) &&
            Ndis6UpdateOpenPacketFilter(Binding, TRUE,
                                        *(PULONG)OidRequest->DATA.SET_INFORMATION.InformationBuffer,
                                        &Pending->PreviousPacketFilter, &Pending->CombinedPacketFilter))
        {
            Pending->CallerPacketFilterBuffer = OidRequest->DATA.SET_INFORMATION.InformationBuffer;
            OidRequest->DATA.SET_INFORMATION.InformationBuffer = &Pending->CombinedPacketFilter;
        }
    }

    Status = Ndis6FilterDispatchOidRequest(Adapter, OidRequest);

    if (Status == NDIS_STATUS_PENDING)
    {
        /* Async completion will come via NdisMOidRequestComplete →
         * the per-binding pending list → protocol's completion handler. */
        Ndis6DereferencePendingOid(Pending);
        return NDIS_STATUS_PENDING;
    }

    /* Synchronous completion — clear NDIS bookkeeping and pop the entry. */
    if (Pending != NULL)
    {
        BOOLEAN Removed = FALSE;

        Ndis6CompleteOpenPacketFilter(Pending, OidRequest, Status);
        Ndis6ClearPendingOidContext(OidRequest);
        KeAcquireSpinLock(&Binding->PendingOidRequestsLock, &OldIrql);
        if (Pending->Listed)
        {
            RemoveEntryList(&Pending->ListEntry);
            Pending->Listed = FALSE;
            Removed = TRUE;
        }
        KeReleaseSpinLock(&Binding->PendingOidRequestsLock, OldIrql);
        if (Removed)
            Ndis6DereferencePendingOid(Pending);
        Ndis6DereferencePendingOid(Pending);
    }
    return Status;
}

#if NDIS_SUPPORT_NDIS680
NDIS_STATUS
EXPORT
NdisSynchronousOidRequest(
    _In_ NDIS_HANDLE NdisBindingHandle,
    _In_ PNDIS_OID_REQUEST OidRequest)
{
    PNDIS6_PROTOCOL_BINDING Binding = NdisBindingHandle;
    PLOGICAL_ADAPTER Adapter;
    NDIS_STATUS Status;

    if (OidRequest == NULL)
        return NDIS_STATUS_INVALID_PARAMETER;
    if (!Ndis6ReferenceProtocolBinding(Binding))
        return NDIS_STATUS_CLOSING;

    Adapter = Binding->Adapter;
    if (Binding->IsLegacyMiniport)
    {
        Status = Ndis6LegacyProtocolOidRequest(Binding, OidRequest);
        Ndis6DereferenceProtocolBinding(Binding);
        return Status;
    }
    if (Adapter == NULL || !Adapter->IsNdis6 || NDIS6_EXT(Adapter) == NULL)
    {
        Ndis6DereferenceProtocolBinding(Binding);
        return NDIS_STATUS_CLOSING;
    }

    /* TODO: keep a synchronous OID_GEN_CURRENT_PACKET_FILTER per open and send the union, as NdisOidRequest does */
    Status = Ndis6FilterDispatchSynchronousOidRequest(Adapter, OidRequest);
    Ndis6DereferenceProtocolBinding(Binding);
    return Status;
}
#endif

/* ============================================================================
 *  NDIS 6.1 direct OID request path — unserialized OIDs the miniport
 *  declared via the REV_2 characteristics' DirectOidRequestHandler.
 *  Mirrors NdisOidRequest, but dispatches to the direct handler and
 *  completes through NdisMDirectOidRequestComplete → the protocol's
 *  DirectOidRequestCompleteHandler.
 * ============================================================================ */

NDIS_STATUS
EXPORT
NdisDirectOidRequest(
    _In_ NDIS_HANDLE NdisBindingHandle,
    _In_ PNDIS_OID_REQUEST OidRequest)
{
    PNDIS6_PROTOCOL_BINDING     Binding;
    PLOGICAL_ADAPTER            Adapter;
    PNDIS6_ADAPTER_EXT          Ext;
    PNDIS6_PROTOCOL_PENDING_OID Pending = NULL;
    NDIS_STATUS                 Status;
    KIRQL                       OldIrql;

    if (NdisBindingHandle == NULL || OidRequest == NULL)
        return NDIS_STATUS_INVALID_PARAMETER;

    Binding = (PNDIS6_PROTOCOL_BINDING)NdisBindingHandle;
    if (!Ndis6ReferenceProtocolBinding(Binding))
        return NDIS_STATUS_CLOSING;

    Adapter = Binding->Adapter;
    if (Adapter == NULL || !Adapter->IsNdis6 || Binding->DriverBlock == NULL)
    {
        Ndis6DereferenceProtocolBinding(Binding);
        return NDIS_STATUS_INVALID_PARAMETER;
    }

    Ext = NDIS6_EXT(Adapter);
    if (Ext == NULL || Ext->DriverBlock == NULL)
    {
        Ndis6DereferenceProtocolBinding(Binding);
        return NDIS_STATUS_NOT_SUPPORTED;
    }

    if (Binding != NULL)
    {
        Pending = (PNDIS6_PROTOCOL_PENDING_OID)ExAllocatePoolWithTag(NonPagedPool, sizeof(NDIS6_PROTOCOL_PENDING_OID), NDIS6_PROTOCOL_PENDING_OID_TAG);
        if (Pending == NULL)
        {
            Ndis6DereferenceProtocolBinding(Binding);
            return NDIS_STATUS_RESOURCES;
        }

        RtlZeroMemory(Pending, sizeof(*Pending));
        Pending->Signature         = NDIS6_PROTOCOL_PENDING_OID_SIGNATURE;
        Pending->Binding           = Binding;
        Pending->References        = 2;
        Pending->Listed            = TRUE;
        Pending->DirectRequest     = TRUE;

        KeAcquireSpinLock(&Binding->PendingOidRequestsLock, &OldIrql);
        InsertTailList(&Binding->PendingOidRequests, &Pending->ListEntry);
        KeReleaseSpinLock(&Binding->PendingOidRequestsLock, OldIrql);

        Ndis6SetPendingOidContext(OidRequest, Pending);
    }

    Status = Ndis6FilterDispatchDirectOidRequest(Adapter, OidRequest);

    if (Status == NDIS_STATUS_PENDING)
    {
        Ndis6DereferencePendingOid(Pending);
        return NDIS_STATUS_PENDING;
    }

    if (Pending != NULL)
    {
        BOOLEAN Removed = FALSE;

        Ndis6ClearPendingOidContext(OidRequest);
        KeAcquireSpinLock(&Binding->PendingOidRequestsLock, &OldIrql);
        if (Pending->Listed)
        {
            RemoveEntryList(&Pending->ListEntry);
            Pending->Listed = FALSE;
            Removed = TRUE;
        }
        KeReleaseSpinLock(&Binding->PendingOidRequestsLock, OldIrql);
        if (Removed)
            Ndis6DereferencePendingOid(Pending);
        Ndis6DereferencePendingOid(Pending);
    }
    return Status;
}

VOID
EXPORT
NdisCancelDirectOidRequest(
    _In_ NDIS_HANDLE NdisBindingHandle,
    _In_ PVOID RequestId)
{
    PNDIS6_PROTOCOL_BINDING Binding = (PNDIS6_PROTOCOL_BINDING)NdisBindingHandle;

    if (Binding == NULL || !Ndis6ReferenceProtocolBinding(Binding))
        return;

    if (Binding->Adapter != NULL)
    {
        Ndis6FilterCancelOidRequestFromProtocol(Binding->Adapter, Binding, RequestId, TRUE);
    }

    Ndis6DereferenceProtocolBinding(Binding);
}

VOID
Ndis6CompleteDirectOidRequestToOrigin(
    _In_ PLOGICAL_ADAPTER  Adapter,
    _In_ PNDIS_OID_REQUEST OidRequest,
    _In_ NDIS_STATUS       Status)
{
    PNDIS6_PROTOCOL_PENDING_OID Pending;
    PNDIS6_PROTOCOL_BINDING     Binding;
    KIRQL                       OldIrql;

    if (Adapter == NULL || !Adapter->IsNdis6 || OidRequest == NULL)
        return;

    /* Direct OIDs issued by protocols carry their binding bookkeeping in
     * NdisReserved. RequestId is never repurposed by NDIS. */
    Pending = Ndis6GetPendingOidContext(OidRequest);
    if (Pending == NULL ||
        Pending->Signature != NDIS6_PROTOCOL_PENDING_OID_SIGNATURE)
        return;
    if (!Pending->DirectRequest)
    {
        DbgPrint("NDIS6: regular OID completed through NdisMDirectOidRequestComplete\n");
        return;
    }

    Binding = Pending->Binding;
    if (Binding == NULL || Binding->DriverBlock == NULL)
        return;

    KeAcquireSpinLock(&Binding->PendingOidRequestsLock, &OldIrql);
    if (!Pending->Listed)
    {
        KeReleaseSpinLock(&Binding->PendingOidRequestsLock, OldIrql);
        return;
    }
    RemoveEntryList(&Pending->ListEntry);
    Pending->Listed = FALSE;
    KeReleaseSpinLock(&Binding->PendingOidRequestsLock, OldIrql);

    Ndis6ClearPendingOidContext(OidRequest);
    if (Binding->DriverBlock->Characteristics.DirectOidRequestCompleteHandler != NULL)
        Binding->DriverBlock->Characteristics.DirectOidRequestCompleteHandler(Binding->ProtocolBindingContext, OidRequest, Status);
    Ndis6DereferencePendingOid(Pending);
}

VOID
EXPORT
NdisMDirectOidRequestComplete(
    _In_ NDIS_HANDLE       NdisMiniportHandle,
    _In_ PNDIS_OID_REQUEST OidRequest,
    _In_ NDIS_STATUS       Status)
{
    PLOGICAL_ADAPTER Adapter = (PLOGICAL_ADAPTER)NdisMiniportHandle;

    if (Adapter == NULL || !Adapter->IsNdis6 || OidRequest == NULL)
        return;

    if (Ndis6FilterCompleteDirectOidFromMiniport(Adapter, OidRequest, Status))
    {
        return;
    }

    Ndis6CompleteDirectOidRequestToOrigin(Adapter, OidRequest, Status);
}

/* EOF */
