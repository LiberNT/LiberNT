/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A request keeps the NDIS 6 miniport from halting until it is completed, and none reaches a halted miniport
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60adapter.c"
#include "drivers/network/ndis/ndis/60filter.c"
#include <hostrt.h>

#define MINIPORT_CONTEXT ((NDIS_HANDLE)(ULONG_PTR)0x5A5A0000)
#define PROTOCOL_BINDING ((NDIS_HANDLE)(ULONG_PTR)0x00B10000)
#define REQUEST_ID ((PVOID)(ULONG_PTR)0x1D)
#define Holds (Ext.MiniportRundown.Count / 2)

typedef enum _ANSWER
{
    AtOnce,
    Later,
    CompletedInside
} ANSWER;

static LOGICAL_ADAPTER Adapter;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Block;
static NDIS6_PROTOCOL_PENDING_OID Pending;
static NDIS_OID_REQUEST Request;
static ANSWER Answer;
static BOOLEAN Direct;
static ULONG Calls, Cancels, Origins;
static NDIS_STATUS OriginStatus;

VOID Ndis6CompleteOidRequestToOrigin(PLOGICAL_ADAPTER LogicalAdapter, PNDIS_OID_REQUEST OidRequest, NDIS_STATUS Status)
{
    HOST_CHECK(LogicalAdapter == &Adapter && OidRequest == &Request && !Direct);
    HOST_CHECK_MSG(Holds == 0, "the owner hears of the end while the miniport is still held");
    Origins++;
    OriginStatus = Status;
}

VOID Ndis6CompleteDirectOidRequestToOrigin(PLOGICAL_ADAPTER LogicalAdapter, PNDIS_OID_REQUEST OidRequest, NDIS_STATUS Status)
{
    HOST_CHECK(LogicalAdapter == &Adapter && OidRequest == &Request && Direct);
    HOST_CHECK_MSG(Holds == 0, "the owner hears of the end while the miniport is still held");
    Origins++;
    OriginStatus = Status;
}

static VOID Complete(NDIS_STATUS Status)
{
    if (Direct)
        HOST_CHECK(Ndis6FilterCompleteDirectOidFromMiniport(&Adapter, &Request, Status));
    else
        HOST_CHECK(Ndis6FilterCompleteOidFromMiniport(&Adapter, &Request, Status));
}

static NDIS_STATUS NTAPI FakeOidRequest(NDIS_HANDLE MiniportAdapterContext, PNDIS_OID_REQUEST OidRequest)
{
    HOST_CHECK(MiniportAdapterContext == MINIPORT_CONTEXT && OidRequest == &Request);
    HOST_CHECK_MSG(Holds == 1, "%lu holds during the request", (unsigned long)Holds);
    Calls++;
    if (Answer == CompletedInside)
        Complete(NDIS_STATUS_SUCCESS);
    return Answer == AtOnce ? NDIS_STATUS_NOT_ACCEPTED : NDIS_STATUS_PENDING;
}

static VOID NTAPI FakeCancel(NDIS_HANDLE MiniportAdapterContext, PVOID RequestId)
{
    HOST_CHECK(MiniportAdapterContext == MINIPORT_CONTEXT && RequestId == REQUEST_ID);
    Cancels++;
}

static VOID Reset(VOID)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Ext, sizeof(Ext));
    RtlZeroMemory(&Block, sizeof(Block));
    RtlZeroMemory(&Pending, sizeof(Pending));
    RtlZeroMemory(&Request, sizeof(Request));
    Adapter.IsNdis6 = TRUE;
    Adapter.Ndis6Context = &Ext;
    Ext.Adapter = &Adapter;
    Ext.DriverBlock = &Block;
    Ext.Initialized = TRUE;
    Ext.MiniportAdapterContext = MINIPORT_CONTEXT;
    ExInitializeRundownProtection(&Ext.MiniportRundown);
    KeInitializeSpinLock(&Ext.FilterModuleListLock);
    InitializeListHead(&Ext.FilterModuleList);
    KeInitializeSpinLock(&Ext.FilterOidContextListLock);
    InitializeListHead(&Ext.FilterOidContextList);
    KeInitializeSpinLock(&Ext.OidQueueLock);
    InitializeListHead(&Ext.OidQueue);
    Block.Characteristics.OidRequestHandler = FakeOidRequest;
    Block.Characteristics.DirectOidRequestHandler = FakeOidRequest;
    Block.Characteristics.SynchronousOidRequestHandler = FakeOidRequest;
    Block.Characteristics.CancelOidRequestHandler = FakeCancel;
    Block.Characteristics.CancelDirectOidRequestHandler = FakeCancel;
    Pending.Signature = NDIS6_PROTOCOL_PENDING_OID_SIGNATURE;
    Pending.Binding = PROTOCOL_BINDING;
    Request.RequestType = NdisRequestSetInformation;
    Request.RequestId = REQUEST_ID;
    Request.DATA.SET_INFORMATION.Oid = OID_GEN_CURRENT_PACKET_FILTER;
    Calls = Cancels = Origins = 0;
    HostIrql = PASSIVE_LEVEL;
}

static NDIS_STATUS Send(VOID)
{
    Ndis6SetPendingOidContext(&Request, &Pending);
    return Direct ? Ndis6FilterDispatchDirectOidRequest(&Adapter, &Request) : Ndis6FilterDispatchOidRequest(&Adapter, &Request);
}

static VOID Requests(KIRQL Irql)
{
    Reset();
    HostIrql = Irql;
    Answer = AtOnce;
    HOST_CHECK(Send() == NDIS_STATUS_NOT_ACCEPTED && Calls == 1 && Origins == 0);
    HOST_CHECK_MSG(Holds == 0, "%lu holds after an answer at once", (unsigned long)Holds);

    Answer = CompletedInside;
    HOST_CHECK(Send() == NDIS_STATUS_PENDING && Calls == 2 && Origins == 1 && OriginStatus == NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Holds == 0, "%lu holds after a completion inside the call", (unsigned long)Holds);

    Answer = Later;
    HOST_CHECK(Send() == NDIS_STATUS_PENDING && Calls == 3 && Origins == 1);
    HOST_CHECK_MSG(Holds == 1, "%lu holds while the request is pending", (unsigned long)Holds);
    Ndis6FilterCancelOidRequestFromProtocol(&Adapter, PROTOCOL_BINDING, REQUEST_ID, Direct);
    HOST_CHECK_MSG(Cancels == 1 && Holds == 1, "%lu cancels, %lu holds", (unsigned long)Cancels, (unsigned long)Holds);
    Complete(NDIS_STATUS_REQUEST_ABORTED);
    HOST_CHECK(Origins == 2 && OriginStatus == NDIS_STATUS_REQUEST_ABORTED && Holds == 0);
    HOST_CHECK(IsListEmpty(&Ext.FilterOidContextList));
}

/* The sleep closes the miniport while its adapter context is still there, and clears the context afterwards */
static VOID Halted(BOOLEAN ContextGone)
{
    Reset();
    Answer = AtOnce;
    ExWaitForRundownProtectionRelease(&Ext.MiniportRundown);
    if (ContextGone)
        Ext.MiniportAdapterContext = NULL;
    HOST_CHECK(Send() == NDIS_STATUS_ADAPTER_NOT_READY);
    HOST_CHECK(Ndis6FilterDispatchSynchronousOidRequest(&Adapter, &Request) == NDIS_STATUS_ADAPTER_NOT_READY);
    HOST_CHECK_MSG(Calls == 0 && Origins == 0, "%lu requests reached the halted miniport", (unsigned long)Calls);
    HOST_CHECK(IsListEmpty(&Ext.FilterOidContextList));

    ExReInitializeRundownProtection(&Ext.MiniportRundown);
    Ext.MiniportAdapterContext = MINIPORT_CONTEXT;
    HOST_CHECK(Send() == NDIS_STATUS_NOT_ACCEPTED && Calls == 1);
    HOST_CHECK(Ndis6FilterDispatchSynchronousOidRequest(&Adapter, &Request) == NDIS_STATUS_NOT_ACCEPTED && Calls == 2);
    HOST_CHECK(Holds == 0);
}

int main(void)
{
    for (Direct = FALSE; Direct <= TRUE; Direct++)
    {
        Requests(PASSIVE_LEVEL);
        Requests(DISPATCH_LEVEL);
        Halted(FALSE);
        Halted(TRUE);
    }
    return HOST_CHECK_DONE();
}
