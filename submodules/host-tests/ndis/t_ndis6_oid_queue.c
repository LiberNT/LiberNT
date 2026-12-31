/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     An NDIS 6 miniport gets its regular OID requests one at a time
 * COPYRIGHT:   Copyright 2026 Rivaldo Freitas de Carvalho
 *
 * MINIPORT_OID_REQUEST: if the function returns NDIS_STATUS_PENDING, NDIS does not call it again for the adapter
 * until the pending request is complete.
 */

#include "drivers/network/ndis/ndis/60adapter.c"
#include "drivers/network/ndis/ndis/60filter.c"
#include "drivers/network/ndis/ndis/60oid.c"
#include <hostrt.h>

#define Holds (Ext->MiniportRundown.Count / 2)
#define FIRST_STATUS ((NDIS_STATUS)0x7E570000)

typedef enum { MiniportPends, MiniportCompletesThenPends, MiniportReturns } MINIPORT_MODE;

typedef struct
{
    NDIS_OID_REQUEST Request;
    NDIS6_OID_WAITER Waiter;
    NDIS6_PROTOCOL_PENDING_OID Pending;
    ULONG Calls;
} TEST_REQUEST;

ERESOURCE AdapterListResource;
KSPIN_LOCK AdapterListLock;

static DEVICE_OBJECT Pdo, Fdo, LowerDevice;
static LOGICAL_ADAPTER Adapter;
static PNDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Block;
static NDIS6_PROTOCOL_BINDING Binding;
static TEST_REQUEST Requests[4];
static TEST_REQUEST *InMiniport;
static MINIPORT_MODE Mode;
static NDIS_STATUS ReturnStatus;
static ULONG Overlaps, Calls, Cancels;
static BOOLEAN Completing, InWorker;
static BOOLEAN CancelAtEntry, CancelCompletes;
static PWORK_QUEUE_ITEM QueuedItem;
static ULONG RunningWorkers, MaximumWorkers;
static BOOLEAN SecondWorker;
static LONG_PTR RundownAtCall[4];
static ULONG Order[4], OrderCount;
static ULONG DirectCalls;
static NDIS_STATUS DirectStatus;

/* Queued and run as in ntos/ex/exworker.c: the item is free again before its routine is called */
VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    (void)QueueType;
    HOST_CHECK_MSG(QueuedItem == NULL && WorkItem->List.Flink == NULL, "the work item is queued twice");
    WorkItem->List.Flink = &WorkItem->List;
    QueuedItem = WorkItem;
}

static VOID RunWorker(VOID)
{
    PWORK_QUEUE_ITEM Item;
    PWORKER_THREAD_ROUTINE Routine;
    PVOID Parameter;

    HOST_CHECK(QueuedItem != NULL);
    if (QueuedItem == NULL)
        return;
    Item = QueuedItem;
    Routine = Item->WorkerRoutine;
    Parameter = Item->Parameter;
    QueuedItem = NULL;
    Item->List.Flink = NULL;
    RunningWorkers++;
    if (RunningWorkers > MaximumWorkers)
        MaximumWorkers = RunningWorkers;
    Routine(Parameter);
    RunningWorkers--;
}

static NDIS_STATUS NTAPI FakeOidRequest(NDIS_HANDLE MiniportAdapterContext, PNDIS_OID_REQUEST OidRequest)
{
    TEST_REQUEST *Test = CONTAINING_RECORD(OidRequest, TEST_REQUEST, Request);
    ULONG CancelsBefore;

    if (CancelAtEntry)
    {
        CancelsBefore = Cancels;
        Ndis6FilterCancelOidRequestFromProtocol(&Adapter, &Binding, &Test->Waiter, FALSE);
        HOST_CHECK_MSG(Cancels == CancelsBefore, "the miniport got the cancel of a request it has not seen\n");
    }
    (void)MiniportAdapterContext;
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK_MSG(!Completing, "a request entered the miniport from its own completion\n");
    HOST_CHECK_MSG(Holds == 1, "%lu holds of the miniport during a request\n", (ULONG)Holds);
    if (InWorker)
        HOST_CHECK_MSG(Ext->LegacyRequestRundown.Count != 0, "HaltEx does not wait for the call of a request that waited\n");
    if (InMiniport != NULL)
        Overlaps++;
    Calls++;
    Test->Calls++;
    if (OrderCount < RTL_NUMBER_OF(Order))
    {
        RundownAtCall[OrderCount] = Ext->LegacyRequestRundown.Count;
        Order[OrderCount++] = (ULONG)(Test - Requests);
    }
    if (Mode == MiniportReturns)
        return ReturnStatus;
    InMiniport = Test;
    if (Mode == MiniportCompletesThenPends)
    {
        InMiniport = NULL;
        NdisMOidRequestComplete(&Adapter, OidRequest, ReturnStatus);
        /* Another processor takes the next request before this handler returns */
        if (SecondWorker && QueuedItem != NULL)
            RunWorker();
    }
    return NDIS_STATUS_PENDING;
}

static VOID NTAPI FakeCancelOidRequest(NDIS_HANDLE MiniportAdapterContext, PVOID RequestId)
{
    TEST_REQUEST *Local;

    (void)MiniportAdapterContext;
    Cancels++;
    HOST_CHECK_MSG(Holds == 2, "%lu holds of the miniport during a cancel\n", (ULONG)Holds);
    HOST_CHECK_MSG(InMiniport != NULL && RequestId == &InMiniport->Waiter, "the miniport does not have the canceled request\n");
    if (CancelCompletes && InMiniport != NULL)
    {
        Local = InMiniport;
        InMiniport = NULL;
        NdisMOidRequestComplete(&Adapter, &Local->Request, NDIS_STATUS_REQUEST_ABORTED);
    }
}

static NDIS_STATUS NTAPI FakeDirectOidRequest(NDIS_HANDLE MiniportAdapterContext, PNDIS_OID_REQUEST OidRequest)
{
    (void)MiniportAdapterContext;
    (void)OidRequest;
    DirectCalls++;
    return NDIS_STATUS_PENDING;
}

/* What the adapter's initialization takes from the rest of NDIS */
VOID NTAPI MiniportHangDpc(PKDPC Dpc, PVOID Context, PVOID Argument1, PVOID Argument2) { (void)Dpc; (void)Context; (void)Argument1; (void)Argument2; }
BOOLEAN Ndis6WdiOidRequestComplete(PLOGICAL_ADAPTER LogicalAdapter, PNDIS_OID_REQUEST OidRequest, NDIS_STATUS Status) { (void)LogicalAdapter; (void)OidRequest; (void)Status; return FALSE; }
BOOLEAN Ndis6IsNetLuidIndexAllocated(NET_IFTYPE IfType, UINT32 Index) { (void)IfType; (void)Index; return FALSE; }
NDIS_HANDLE NTAPI NdisAllocateNetBufferListPool(NDIS_HANDLE Handle, PNET_BUFFER_LIST_POOL_PARAMETERS Parameters) { (void)Handle; (void)Parameters; return NULL; }
VOID NTAPI NdisAllocateBufferPool(PNDIS_STATUS Status, PNDIS_HANDLE Pool, UINT Count) { (void)Pool; (void)Count; *Status = NDIS_STATUS_RESOURCES; }
VOID NTAPI NdisAllocatePacketPool(PNDIS_STATUS Status, PNDIS_HANDLE Pool, UINT Count, UINT Length) { (void)Pool; (void)Count; (void)Length; *Status = NDIS_STATUS_RESOURCES; }
VOID NTAPI MiniRequestComplete(NDIS_HANDLE Handle, NDIS_STATUS Status) { (void)Handle; (void)Status; }
NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT DeviceObject, DEVICE_REGISTRY_PROPERTY Property, ULONG Length, PVOID Buffer, PULONG ResultLength) { (void)DeviceObject; (void)Property; (void)Length; (void)Buffer; (void)ResultLength; return STATUS_UNSUCCESSFUL; }
NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT DeviceObject, CONST GUID *Class, PUNICODE_STRING Reference, PUNICODE_STRING Link) { (void)DeviceObject; (void)Class; (void)Reference; (void)Link; return STATUS_UNSUCCESSFUL; }
NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess, PHANDLE DevInstRegKey) { (void)DeviceObject; (void)DevInstKeyType; (void)DesiredAccess; (void)DevInstRegKey; return STATUS_UNSUCCESSFUL; }
VOID Ndis6InitializeWake(PNDIS6_ADAPTER_EXT AdapterExt) { (void)AdapterExt; }
VOID MiniInsertAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
VOID Ndis6CompleteDirectOidRequestToOrigin(PLOGICAL_ADAPTER LogicalAdapter, PNDIS_OID_REQUEST OidRequest, NDIS_STATUS Status) { (void)LogicalAdapter; (void)OidRequest; DirectStatus = Status; }

static VOID Start(MINIPORT_MODE NewMode)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\{0}");
    ULONG i;

    RtlZeroMemory(&Block, sizeof(Block));
    RtlZeroMemory(Requests, sizeof(Requests));
    QueuedItem = NULL;
    RunningWorkers = MaximumWorkers = 0;
    SecondWorker = FALSE;
    CancelAtEntry = FALSE;
    CancelCompletes = FALSE;
    OrderCount = 0;
    DirectCalls = 0;
    RtlZeroMemory(RundownAtCall, sizeof(RundownAtCall));
    Block.Characteristics.OidRequestHandler = FakeOidRequest;
    Block.Characteristics.CancelOidRequestHandler = FakeCancelOidRequest;
    Block.Characteristics.DirectOidRequestHandler = FakeDirectOidRequest;
    HOST_CHECK(Ndis6InitializeLogicalAdapter(&Block, &Pdo, &Fdo, &LowerDevice, &Name, TRUE, &Block, &Adapter) == NDIS_STATUS_SUCCESS);
    Ext = NDIS6_EXT(&Adapter);
    Ext->Initialized = TRUE;
    for (i = 0; i < RTL_NUMBER_OF(Requests); i++)
    {
        Requests[i].Request.RequestType = NdisRequestSetInformation;
        Requests[i].Request.DATA.SET_INFORMATION.Oid = OID_GEN_CURRENT_LOOKAHEAD;
        Requests[i].Request.RequestId = &Requests[i].Waiter;
        Requests[i].Pending.Signature = NDIS6_PROTOCOL_PENDING_OID_SIGNATURE;
        Requests[i].Pending.Binding = &Binding;
        Ndis6SetPendingOidContext(&Requests[i].Request, &Requests[i].Pending);
        Requests[i].Waiter.CompletionStatus = NDIS_STATUS_PENDING;
        KeInitializeEvent(&Requests[i].Waiter.Event, NotificationEvent, FALSE);
        InsertTailList(&Ext->OidWaiters, &Requests[i].Waiter.ListEntry);
    }
    InMiniport = NULL;
    Mode = NewMode;
    Overlaps = Calls = Cancels = 0;
}

static NDIS_STATUS Send(ULONG Index)
{
    return Ndis6FilterDispatchOidRequest(&Adapter, &Requests[Index].Request);
}

static VOID Complete(ULONG Index, NDIS_STATUS Status)
{
    HOST_CHECK_MSG(InMiniport == &Requests[Index], "request %lu is not the one in the miniport\n", Index);
    InMiniport = NULL;
    Completing = TRUE;
    NdisMOidRequestComplete(&Adapter, &Requests[Index].Request, Status);
    Completing = FALSE;
}

static VOID RunQueue(VOID)
{
    InWorker = TRUE;
    while (QueuedItem != NULL)
        RunWorker();
    InWorker = FALSE;
}

/* Every request is done, and nothing of it is left */
static VOID Finish(VOID)
{
    HOST_CHECK_MSG(Overlaps == 0, "%lu requests entered the miniport while another was pending\n", Overlaps);
    HOST_CHECK(QueuedItem == NULL);
    HOST_CHECK(IsListEmpty(&Ext->FilterOidContextList));
    HOST_CHECK_MSG(Holds == 0, "%lu holds of the miniport are left\n", (ULONG)Holds);
    ExWaitForRundownProtectionRelease(&Ext->MiniportRundown);
    ExWaitForRundownProtectionRelease(&Ext->LegacyRequestRundown);
    ExWaitForRundownProtectionRelease(&Ext->LifecycleRundown);
    ExFreePoolWithTag(Ext, NDIS6_ADAPTER_TAG);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%lu allocations, %lu frees\n", HostPoolAllocations, HostPoolFrees);
}

static VOID TestOrder(VOID)
{
    ULONG i;

    Start(MiniportPends);
    for (i = 0; i < 4; i++)
        HOST_CHECK(Send(i) == NDIS_STATUS_PENDING);
    HOST_CHECK_MSG(Calls == 1, "the miniport has %lu requests\n", Calls);
    for (i = 0; i < 4; i++)
    {
        HOST_CHECK_MSG(Calls == i + 1, "the miniport saw %lu requests before the completion of %lu\n", Calls, i);
        InMiniport = &Requests[i];
        HOST_CHECK(Requests[i].Calls == 1);
        HOST_CHECK(Requests[i].Waiter.CompletionStatus == NDIS_STATUS_PENDING);
        Complete(i, FIRST_STATUS + i);
        HOST_CHECK(Requests[i].Waiter.CompletionStatus == FIRST_STATUS + (NDIS_STATUS)i);
        RunQueue();
    }
    Finish();
}

static VOID TestCompletionInsideHandler(VOID)
{
    Start(MiniportCompletesThenPends);
    ReturnStatus = FIRST_STATUS;
    HOST_CHECK(Send(0) == NDIS_STATUS_PENDING);
    HOST_CHECK(Requests[0].Waiter.CompletionStatus == FIRST_STATUS);
    HOST_CHECK(Send(1) == NDIS_STATUS_PENDING);
    HOST_CHECK_MSG(Requests[1].Calls == 1 && QueuedItem == NULL, "the miniport is idle and the request waits\n");

    Mode = MiniportPends;
    HOST_CHECK(Send(2) == NDIS_STATUS_PENDING);
    HOST_CHECK(Send(3) == NDIS_STATUS_PENDING);
    Mode = MiniportCompletesThenPends;
    InMiniport = &Requests[2];
    Complete(2, FIRST_STATUS);
    RunQueue();
    HOST_CHECK(Requests[3].Calls == 1 && Requests[3].Waiter.CompletionStatus == FIRST_STATUS);
    Finish();
}

static VOID TestSynchronousStatus(VOID)
{
    Start(MiniportReturns);
    ReturnStatus = FIRST_STATUS;
    HOST_CHECK(Send(0) == FIRST_STATUS);
    ReturnStatus = NDIS_STATUS_SUCCESS;
    HOST_CHECK(Send(1) == NDIS_STATUS_SUCCESS);

    Mode = MiniportPends;
    HOST_CHECK(Send(2) == NDIS_STATUS_PENDING);
    HOST_CHECK(Send(3) == NDIS_STATUS_PENDING);
    Mode = MiniportReturns;
    ReturnStatus = NDIS_STATUS_NOT_ACCEPTED;
    InMiniport = &Requests[2];
    Complete(2, NDIS_STATUS_SUCCESS);
    RunQueue();
    HOST_CHECK_MSG(Requests[3].Waiter.CompletionStatus == NDIS_STATUS_NOT_ACCEPTED,
                   "the origin of a request that waited got 0x%08lx\n", (ULONG)Requests[3].Waiter.CompletionStatus);
    Finish();
}

static VOID TestCancel(VOID)
{
    Start(MiniportPends);
    HOST_CHECK(Send(0) == NDIS_STATUS_PENDING);
    HOST_CHECK(Send(1) == NDIS_STATUS_PENDING);
    HOST_CHECK(Send(2) == NDIS_STATUS_PENDING);
    HOST_CHECK(Send(3) == NDIS_STATUS_PENDING);

    /* A request that waits is over at once, and the miniport hears nothing of it */
    Ndis6FilterCancelOidRequestFromProtocol(&Adapter, &Binding, &Requests[1].Waiter, FALSE);
    HOST_CHECK(Requests[1].Calls == 0 && Cancels == 0);
    HOST_CHECK_MSG(Holds == 1, "%lu holds of the miniport after the cancel of a request that waited\n", (ULONG)Holds);
    HOST_CHECK(Requests[1].Waiter.CompletionStatus == NDIS_STATUS_REQUEST_ABORTED);
    HOST_CHECK(Requests[0].Waiter.CompletionStatus == NDIS_STATUS_PENDING);

    /* The request in the miniport is the miniport's to cancel */
    Ndis6FilterCancelOidRequestFromProtocol(&Adapter, &Binding, &Requests[0].Waiter, FALSE);
    HOST_CHECK(Cancels == 1);

    /* Canceled between its turn and its call */
    InMiniport = &Requests[0];
    Complete(0, NDIS_STATUS_REQUEST_ABORTED);
    Ndis6FilterCancelOidRequestFromProtocol(&Adapter, &Binding, &Requests[2].Waiter, FALSE);
    RunQueue();
    HOST_CHECK(Cancels == 1);
    HOST_CHECK(Requests[2].Calls == 0);
    HOST_CHECK(Requests[2].Waiter.CompletionStatus == NDIS_STATUS_REQUEST_ABORTED);

    HOST_CHECK(Requests[3].Calls == 1);
    InMiniport = &Requests[3];
    Complete(3, NDIS_STATUS_SUCCESS);
    HOST_CHECK(Requests[3].Waiter.CompletionStatus == NDIS_STATUS_SUCCESS);
    Finish();
}

static VOID TestAdapterGone(VOID)
{
    Start(MiniportPends);
    HOST_CHECK(Send(0) == NDIS_STATUS_PENDING);
    HOST_CHECK(Send(1) == NDIS_STATUS_PENDING);
    HOST_CHECK(Send(2) == NDIS_STATUS_PENDING);
    Ext->Initialized = FALSE;
    InMiniport = &Requests[0];
    Complete(0, NDIS_STATUS_SUCCESS);
    RunQueue();
    HOST_CHECK(Requests[1].Calls == 0 && Requests[2].Calls == 0);
    HOST_CHECK(Requests[1].Waiter.CompletionStatus == NDIS_STATUS_ADAPTER_NOT_READY);
    HOST_CHECK(Requests[2].Waiter.CompletionStatus == NDIS_STATUS_ADAPTER_NOT_READY);
    HOST_CHECK(Send(3) == NDIS_STATUS_ADAPTER_NOT_READY);
    Finish();
}

/* Requests that waited complete inside the handler while others still wait. Each one that waits holds a reference of the
   rundown, which counts 2, until its worker returns. */
static VOID TestHandoff(BOOLEAN Nested)
{
    ULONG i;

    Start(MiniportPends);
    for (i = 0; i < 4; i++)
        HOST_CHECK(Send(i) == NDIS_STATUS_PENDING);
    HOST_CHECK(Calls == 1);
    HOST_CHECK(Ext->LegacyRequestRundown.Count == 3 * 2);
    Mode = MiniportCompletesThenPends;
    ReturnStatus = FIRST_STATUS + 7;
    SecondWorker = Nested;
    InMiniport = &Requests[0];
    Complete(0, FIRST_STATUS);
    HOST_CHECK(Calls == 1);
    if (!Nested)
    {
        for (i = 1; i < 4; i++)
        {
            InWorker = TRUE;
            RunWorker();
            InWorker = FALSE;
            HOST_CHECK(Calls == i + 1);
            HOST_CHECK(Requests[i].Waiter.CompletionStatus == FIRST_STATUS + 7);
            HOST_CHECK(Ext->LegacyRequestRundown.Count == (3 - i) * 2);
            HOST_CHECK((QueuedItem != NULL) == (i < 3));
        }
    }
    else
        RunQueue();

    HOST_CHECK(MaximumWorkers == (Nested ? 3 : 1));
    for (i = 0; i < 4; i++)
    {
        HOST_CHECK(Order[i] == i);
        HOST_CHECK(Requests[i].Calls == 1);
    }
    for (i = 1; i < 4; i++)
        HOST_CHECK(RundownAtCall[i] == (Nested ? 3 * 2 : (4 - i) * 2));
    HOST_CHECK(Ext->LegacyRequestRundown.Count == 0);
    Finish();
}

/* The adapter goes away after such a completion, with the next request already handed to the worker */
static VOID TestHandoffTeardown(VOID)
{
    ULONG i;

    Start(MiniportPends);
    for (i = 0; i < 4; i++)
        HOST_CHECK(Send(i) == NDIS_STATUS_PENDING);
    Mode = MiniportCompletesThenPends;
    InMiniport = &Requests[0];
    Complete(0, FIRST_STATUS);
    InWorker = TRUE;
    RunWorker();
    InWorker = FALSE;
    HOST_CHECK(Ext->LegacyRequestRundown.Count == 2 * 2);
    Ext->Initialized = FALSE;
    RunQueue();
    HOST_CHECK(Requests[1].Calls == 1 && Requests[2].Calls == 0 && Requests[3].Calls == 0);
    HOST_CHECK(Requests[2].Waiter.CompletionStatus == NDIS_STATUS_ADAPTER_NOT_READY);
    HOST_CHECK(Requests[3].Waiter.CompletionStatus == NDIS_STATUS_ADAPTER_NOT_READY);
    HOST_CHECK(Ext->LegacyRequestRundown.Count == 0);
    Finish();
}

/* The sleep closes the requests, lets the ones that wait through, and then closes the miniport */
static VOID TestSleep(VOID)
{
    Start(MiniportReturns);
    ReturnStatus = NDIS_STATUS_SUCCESS;
    ExWaitForRundownProtectionRelease(&Ext->LegacyRequestRundown);
    HOST_CHECK(Send(0) == NDIS_STATUS_ADAPTER_NOT_READY);
    ExReInitializeRundownProtection(&Ext->LegacyRequestRundown);
    ExWaitForRundownProtectionRelease(&Ext->MiniportRundown);
    HOST_CHECK(Send(1) == NDIS_STATUS_ADAPTER_NOT_READY);
    HOST_CHECK(Calls == 0 && QueuedItem == NULL);
    ExReInitializeRundownProtection(&Ext->MiniportRundown);
    HOST_CHECK(Send(2) == NDIS_STATUS_SUCCESS && Calls == 1);
    Finish();
}

/* A direct request does not wait for a regular one, and its completion does not let another one in */
static VOID TestDirectRequest(VOID)
{
    Start(MiniportPends);
    HOST_CHECK(Send(0) == NDIS_STATUS_PENDING);
    HOST_CHECK(Send(1) == NDIS_STATUS_PENDING);
    HOST_CHECK(Ndis6FilterDispatchDirectOidRequest(&Adapter, &Requests[2].Request) == NDIS_STATUS_PENDING);
    HOST_CHECK(DirectCalls == 1 && Calls == 1);
    HOST_CHECK(Ndis6FilterCompleteDirectOidFromMiniport(&Adapter, &Requests[2].Request, FIRST_STATUS + 2));
    HOST_CHECK(DirectStatus == FIRST_STATUS + 2);
    HOST_CHECK(QueuedItem == NULL && Calls == 1);
    InMiniport = &Requests[0];
    Complete(0, FIRST_STATUS);
    RunQueue();
    InMiniport = &Requests[1];
    Complete(1, FIRST_STATUS);
    Finish();
}

/* The cancel comes after the last look at MiniportCancelIssued and before the first instruction of the handler */
static VOID TestCancelAtCall(BOOLEAN Waited, MINIPORT_MODE CallMode, BOOLEAN CompletesOnCancel)
{
    ULONG Index = Waited ? 1 : 0;
    NDIS_STATUS Status;
    ULONG CancelsBefore;

    Start(MiniportPends);
    if (Waited)
    {
        HOST_CHECK(Send(0) == NDIS_STATUS_PENDING);
        HOST_CHECK(Send(1) == NDIS_STATUS_PENDING);
        HOST_CHECK(Send(2) == NDIS_STATUS_PENDING);
    }
    Mode = CallMode;
    ReturnStatus = FIRST_STATUS + 5;
    CancelAtEntry = TRUE;
    CancelCompletes = CompletesOnCancel;
    if (Waited)
    {
        InMiniport = &Requests[0];
        Complete(0, FIRST_STATUS);
        InWorker = TRUE;
        RunWorker();
        InWorker = FALSE;
    }
    else
    {
        Status = Send(0);
        if (CallMode == MiniportReturns)
            HOST_CHECK(Status == FIRST_STATUS + 5);
        else
            HOST_CHECK(Status == NDIS_STATUS_PENDING);
    }
    CancelAtEntry = FALSE;

    HOST_CHECK(Requests[Index].Calls == 1);
    HOST_CHECK(Cancels == (CallMode == MiniportPends ? 1 : 0));
    CancelsBefore = Cancels;
    Ndis6FilterCancelOidRequestFromProtocol(&Adapter, &Binding, &Requests[Index].Waiter, FALSE);
    HOST_CHECK(Cancels == CancelsBefore);

    if (CallMode == MiniportPends && !CompletesOnCancel)
    {
        HOST_CHECK(Requests[Index].Waiter.CompletionStatus == NDIS_STATUS_PENDING);
        Complete(Index, NDIS_STATUS_REQUEST_ABORTED);
    }
    if (Waited || CallMode != MiniportReturns)
    {
        HOST_CHECK(Requests[Index].Waiter.CompletionStatus ==
                   (CallMode == MiniportPends ? NDIS_STATUS_REQUEST_ABORTED : FIRST_STATUS + 5));
    }

    if (Waited)
    {
        CancelCompletes = FALSE;
        Mode = MiniportPends;
        RunQueue();
        HOST_CHECK(Requests[2].Calls == 1);
        InMiniport = &Requests[2];
        Complete(2, NDIS_STATUS_SUCCESS);
        HOST_CHECK(Requests[2].Waiter.CompletionStatus == NDIS_STATUS_SUCCESS);
    }
    HOST_CHECK(Ext->LegacyRequestRundown.Count == 0);
    Finish();
}

static VOID TestPowerFlags(ULONG Flags)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Device\\{0}");

    Pdo.AttachedDevice = &LowerDevice;
    Pdo.Flags = Flags ^ DO_POWER_PAGABLE;
    LowerDevice.Flags = Flags;
    Fdo.Flags = DO_DEVICE_INITIALIZING | DO_POWER_PAGABLE;
    HOST_CHECK(Ndis6InitializeLogicalAdapter(&Block, &Pdo, &Fdo, NULL, &Name, FALSE, NULL, &Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK(Adapter.NdisMiniportBlock.NextDeviceObject == &LowerDevice);
    HOST_CHECK((Fdo.Flags & DO_POWER_PAGABLE) == Flags);
    HOST_CHECK((Fdo.Flags & (DO_DIRECT_IO | DO_DEVICE_INITIALIZING)) == DO_DIRECT_IO);
    IoDetachDevice(&LowerDevice);
    Pdo.AttachedDevice = NULL;
    ExFreePoolWithTag(NDIS6_EXT(&Adapter), NDIS6_ADAPTER_TAG);
}

int main(void)
{
    TestPowerFlags(0);
    TestPowerFlags(DO_POWER_PAGABLE);
    HostIrql = PASSIVE_LEVEL;
    TestOrder();
    TestCompletionInsideHandler();
    TestSynchronousStatus();
    TestCancel();
    TestCancelAtCall(FALSE, MiniportPends, FALSE);
    TestCancelAtCall(TRUE, MiniportPends, FALSE);
    TestCancelAtCall(FALSE, MiniportPends, TRUE);
    TestCancelAtCall(TRUE, MiniportPends, TRUE);
    TestCancelAtCall(FALSE, MiniportCompletesThenPends, FALSE);
    TestCancelAtCall(TRUE, MiniportCompletesThenPends, FALSE);
    TestCancelAtCall(FALSE, MiniportReturns, FALSE);
    TestCancelAtCall(TRUE, MiniportReturns, FALSE);
    TestAdapterGone();
    TestHandoff(FALSE);
    TestHandoff(TRUE);
    TestHandoffTeardown();
    TestSleep();
    TestDirectRequest();
    return HOST_CHECK_DONE();
}
