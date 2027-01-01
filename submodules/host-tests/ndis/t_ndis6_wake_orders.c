/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wake request of an adapter ends once, in every order of its cancel, its completion and the stop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60wake.c"
#include <hostrt.h>

#define References (Ext.LifecycleRundown.Count / 2)
#define MAX_CHOICES 64

/* Where the request is, seen from outside of NDIS */
typedef enum { Nowhere, Asked, InTransit, AtBus, HeldByCancel, Ended } PLACE;

static DEVICE_OBJECT Pdo, LowerDevice;
static LOGICAL_ADAPTER Adapter;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Block;

static PLACE Place;
static PIRP WakeIrp;
static ULONG Asks, Answers, MoreAsks;
static PREQUEST_POWER_COMPLETE RequestDone;
static PVOID RequestContext;

/* What the other processors do at each point is a choice; every row of choices is run once */
static UCHAR Choice[MAX_CHOICES], Choices[MAX_CHOICES];
static ULONG Taken, Depth, Orders;

static UCHAR Choose(UCHAR Count)
{
    if (Taken == MAX_CHOICES)
        HostFail("too many choices");
    Choices[Taken] = Count;
    return Choice[Taken++];
}

static BOOLEAN NextOrder(VOID)
{
    while (Taken > 0 && Choice[Taken - 1] + 1 == Choices[Taken - 1])
        Taken--;
    if (Taken == 0)
        return FALSE;
    Choice[Taken - 1]++;
    RtlZeroMemory(&Choice[Taken], MAX_CHOICES - Taken);
    return TRUE;
}

BOOLEAN Ndis6ReadAdapterKeyword(HANDLE DriverKey, PCWSTR Name, PULONG Value) { (void)DriverKey; (void)Name; (void)Value; return FALSE; }
NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG KeyType, ACCESS_MASK Access, PHANDLE Key)
{
    (void)DeviceObject; (void)KeyType; (void)Access; (void)Key;
    return STATUS_UNSUCCESSFUL;
}
NTSTATUS NTAPI ZwClose(HANDLE Handle) { (void)Handle; return STATUS_SUCCESS; }
PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PKEVENT Event, PIO_STATUS_BLOCK Iosb)
{
    (void)Major; (void)DeviceObject; (void)Buffer; (void)Length; (void)Offset; (void)Event; (void)Iosb;
    return NULL;
}
NDIS_STATUS Ndis6SetMiniportInformation(PNDIS6_ADAPTER_EXT AdapterExt, NDIS_OID Oid, PVOID Information, ULONG Length)
{
    (void)AdapterExt; (void)Oid; (void)Information; (void)Length;
    return NDIS_STATUS_SUCCESS;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    (void)DeviceObject; (void)PowerState; (void)Irp;
    HOST_CHECK_MSG(MinorFunction == IRP_MN_WAIT_WAKE && Place == Nowhere, "a second request while the first is at %d", Place);
    RequestDone = CompletionFunction;
    RequestContext = Context;
    Place = Asked;
    Asks++;
    return STATUS_PENDING;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HOST_CHECK(DeviceObject == &LowerDevice && Irp == WakeIrp && Place == Asked);
    Place = InTransit;
    return STATUS_PENDING;
}
NTSTATUS NTAPI PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return IofCallDriver(DeviceObject, Irp); }

static VOID BusCompletes(NTSTATUS Status)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(WakeIrp);

    HOST_CHECK(Place == InTransit || Place == AtBus);
    WakeIrp->IoStatus.Status = Status;
    Place = (Next->CompletionRoutine(NULL, WakeIrp, Next->Context) == STATUS_MORE_PROCESSING_REQUIRED) ? HeldByCancel : Ended;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    (void)PriorityBoost;
    HOST_CHECK_MSG(Irp == WakeIrp && (Place == Asked || Place == HeldByCancel), "completed at %d", Place);
    Place = Ended;
}

/* One step of the request on another processor; FALSE if only NDIS can go on with it */
static BOOLEAN Advance(VOID)
{
    IO_STATUS_BLOCK Iosb;
    POWER_STATE PowerState = { 0 };
    PIO_STACK_LOCATION Stack;
    KIRQL Irql = HostIrql;

    switch (Place)
    {
        case Asked:
            WakeIrp = HostAllocateIrp(2);
            Stack = IoGetCurrentIrpStackLocation(WakeIrp);
            Stack->MajorFunction = IRP_MJ_POWER;
            Stack->MinorFunction = IRP_MN_WAIT_WAKE;
            (VOID)Ndis6DispatchWaitWake(&Ext, WakeIrp);
            return TRUE;
        case InTransit:
            if (WakeIrp->Cancel)
                BusCompletes(STATUS_CANCELLED);
            else
                Place = AtBus;
            return TRUE;
        case AtBus:
            BusCompletes(WakeIrp->Cancel ? STATUS_CANCELLED : STATUS_SUCCESS);
            return TRUE;
        case Ended:
            Iosb = WakeIrp->IoStatus;
            Place = Nowhere;
            Answers++;
            free(WakeIrp);
            WakeIrp = NULL;
            HostIrql = DISPATCH_LEVEL;
            RequestDone(&Pdo, IRP_MN_WAIT_WAKE, PowerState, RequestContext, &Iosb);
            HostIrql = Irql;
            return TRUE;
        default:
            return FALSE;
    }
}

/* A point where other processors can come in: the request goes on, or the power worker asks for a wake request */
static VOID Point(VOID)
{
    BOOLEAN MayAdvance, MayAsk;
    UCHAR What;

    if (Depth >= 2)
        return;
    for (;;)
    {
        MayAdvance = Place != Nowhere && Place != HeldByCancel;
        MayAsk = Depth == 0 && MoreAsks > 0;
        if (!MayAdvance && !MayAsk)
            return;
        What = Choose(1 + MayAdvance + MayAsk);
        if (What == 0)
            return;
        if (What == 1 && MayAdvance)
        {
            Depth += 2;
            (VOID)Advance();
            Depth -= 2;
        }
        else
        {
            MoreAsks--;
            Depth++;
            Ndis6RequestWake(&Ext);
            Depth--;
        }
    }
}

KIRQL KeAcquireSpinLockRaiseToDpc(PKSPIN_LOCK SpinLock)
{
    KIRQL Old = HostIrql;

    if (SpinLock == &Ext.WakeLock)
        Point();
    KfRaiseIrql(DISPATCH_LEVEL);
    KeAcquireSpinLockAtDpcLevel(SpinLock);
    return Old;
}

VOID KeReleaseSpinLock(PKSPIN_LOCK SpinLock, KIRQL NewIrql)
{
    KeReleaseSpinLockFromDpcLevel(SpinLock);
    KeLowerIrql(NewIrql);
    if (SpinLock == &Ext.WakeLock)
        Point();
}

/* The bus completes in its cancel routine, or later when it already took the request off its list */
BOOLEAN NTAPI IoCancelIrp(PIRP Irp)
{
    HOST_CHECK_MSG(Irp == WakeIrp && Place != Nowhere && Place != Ended, "cancelled at %d", Place);
    Irp->Cancel = TRUE;
    Point();
    if (Place == AtBus && Choose(2))
    {
        Depth += 2;
        BusCompletes(STATUS_CANCELLED);
        Depth -= 2;
        Point();
    }
    HOST_CHECK_MSG(WakeIrp == Irp, "the request was freed while it is being cancelled");
    return FALSE;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
    Point();
    if (Object == &Ext.WakePolicyMutex)
    {
        HOST_CHECK(KeReadStateMutex(&Ext.WakePolicyMutex) == 1);
        Ext.WakePolicyMutex.Header.SignalState = 0;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Object == &Ext.WakeIdleEvent);
    Depth += 2;
    while (!KeReadStateEvent(&Ext.WakeIdleEvent))
    {
        if (!Advance())
            HostFail("the wait would never end, the request is at %d", Place);
    }
    Depth -= 2;
    return STATUS_SUCCESS;
}

static VOID CheckStopped(VOID)
{
    HOST_CHECK_MSG(Asks == Answers, "%u requests, %u ends", Asks, Answers);
    HOST_CHECK(Place == Nowhere && WakeIrp == NULL && Ext.WakeIrp == NULL);
    HOST_CHECK(Ext.WakeRequest == Ndis6WakeIdle && KeReadStateEvent(&Ext.WakeIdleEvent));
    HOST_CHECK_MSG(References == 0, "%u references left", (ULONG)References);
}

/* Stopped for new resources or a removal; a surprise removal is followed by a second stop, a new start by a third */
static VOID Run(BOOLEAN StartAgain, ULONG PowerWorkerAsks)
{
    ULONG Before = Orders;

    RtlZeroMemory(Choice, sizeof(Choice));
    do
    {
        RtlZeroMemory(&Adapter, sizeof(Adapter));
        RtlZeroMemory(&Ext, sizeof(Ext));
        Ext.DriverBlock = &Block;
        Ext.Adapter = &Adapter;
        Adapter.IsNdis6 = TRUE;
        Adapter.Ndis6Context = &Ext;
        Adapter.NdisMiniportBlock.NextDeviceObject = &LowerDevice;
        Adapter.NdisMiniportBlock.PhysicalDeviceObject = &Pdo;
        ExInitializeRundownProtection(&Ext.LifecycleRundown);
        Ndis6InitializeWake(&Ext);
        Ext.WakeEnabled = TRUE;
        Ext.BusSystemWake = PowerSystemSleeping3;
        HostIrql = PASSIVE_LEVEL;
        Place = Nowhere;
        WakeIrp = NULL;
        Taken = Depth = Asks = Answers = 0;
        MoreAsks = PowerWorkerAsks;

        Ndis6StartWake(&Ext);
        Ndis6StopWake(&Ext);
        CheckStopped();
        if (StartAgain)
        {
            Ndis6StartWake(&Ext);
            HOST_CHECK(Asks >= 2);
        }
        Ndis6StopWake(&Ext);
        Ndis6RequestWake(&Ext);
        CheckStopped();
        Orders++;
    }
    while (NextOrder());
    printf("%u orders, start again %u, %u more asks\n", Orders - Before, StartAgain, PowerWorkerAsks);
}

int main(void)
{
    Run(FALSE, 0);
    Run(FALSE, 1);
    Run(TRUE, 0);
    HOST_CHECK(Orders > 100);
    return HOST_CHECK_DONE();
}
