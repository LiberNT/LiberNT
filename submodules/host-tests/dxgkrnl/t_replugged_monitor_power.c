/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A monitor whose device is created again follows the display state it missed, and every power request ends
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/pnp.c"
#include "drivers/directx/dxgkrnl/child_core.c"
static VOID UnlockChildren(PKSPIN_LOCK Lock, KIRQL OldIrql) { KeReleaseSpinLock(Lock, OldIrql); }
static VOID UnlockAndArrive(PKSPIN_LOCK Lock, KIRQL OldIrql);
#undef KeReleaseSpinLock
#define KeReleaseSpinLock UnlockAndArrive
#include "drivers/directx/dxgkrnl/acpievent.c"
#undef KeReleaseSpinLock
#define KeReleaseSpinLock UnlockChildren
#include "drivers/directx/dxgkrnl/sharedpower.c"
#include <hostrt.h>
#include <ucontext.h>

#define MAX_OUTPUTS 3
#define STEPS 5
#define EPOCH 7
#define MAX_REQUESTS 64
#define NO_CHANGE MAXULONG

typedef enum { AtOnce, AfterEachStep, AtTheEnd, DeliveryMaximum } DELIVERY;

typedef struct _REQUEST
{
    PDEVICE_OBJECT Device;
    POWER_STATE State;
    PREQUEST_POWER_COMPLETE Done;
    PVOID Context;
} REQUEST;

PDEVICE_OBJECT GDxgControlDeviceObject;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT MiniportContext;
static DEVICE_OBJECT FunctionalDevice, PhysicalDevice;
static DRIVER_OBJECT Driver;
static DXGK_CHILD_PDO_EXTENSION Outputs[MAX_OUTPUTS];
static DEVICE_POWER_STATE Hardware[MAX_OUTPUTS];
static REQUEST Requests[MAX_REQUESTS];
static PDEVICE_OBJECT Removed[MAX_REQUESTS];
static ULONG RequestCount, RemovedCount, OutputCount, DisplayState, ChangeDuringRequest, WakeRequests;
static ULONG MutexesHeld;
static ULONG ChangeDuringDriverCall;
static ULONG AllRequests;
static BOOLEAN DriverLeaves, NoMemory, SplitWait, SplitRelease;
static ucontext_t MainContext, EarlyContext;
static char EarlyStack[256 * 1024];
static BOOLEAN ArriveAtUnlock;
static VOID Publish(ULONG State);
static VOID Create(VOID);
static DELIVERY Delivery;

VOID NTAPI PoSetSystemState(EXECUTION_STATE Flags) { WakeRequests++; }
NTSTATUS NTAPI IoSetDevicePropertyData(PDEVICE_OBJECT Pdo, CONST DEVPROPKEY *Key, LCID Lcid, ULONG Flags, DEVPROPTYPE Type, ULONG Size, PVOID Data) { return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG Type, ACCESS_MASK Access, PHANDLE Key) { return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Pdo, CONST GUID *Guid, PUNICODE_STRING Reference, PUNICODE_STRING Link) { return STATUS_NOT_SUPPORTED; }
NTSTATUS NTAPI PoUnregisterPowerSettingCallback(PVOID Handle) { HOST_CHECK(Handle == &Adapter); return STATUS_SUCCESS; }
VOID NTAPI IoDeleteDevice(PDEVICE_OBJECT DeviceObject) { }
VOID NTAPI IoInvalidateDeviceRelations(PDEVICE_OBJECT DeviceObject, DEVICE_RELATION_TYPE Type) { }
VOID NTAPI IoInvalidateDeviceState(PDEVICE_OBJECT DeviceObject) { }
NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable) { return STATUS_SUCCESS; }
POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT DeviceObject, POWER_STATE_TYPE Type, POWER_STATE State) { return State; }
VOID DxgkBlockInterruptCallbacks(_In_ PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkUnblockInterruptCallbacks(_In_ PDXGKRNL_ADAPTER Adapter) { }
BOOLEAN DxgkIsDisplayBridgeDevice(_In_opt_ PDEVICE_OBJECT DeviceObject) { return FALSE; }
VOID DxgkPresentBeginStop(_In_ PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPresentCancelAllStopped(_In_ PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPresentResume(_In_ PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkVidMmKickDeferredDestroyBatches(_In_ PDXGKRNL_ADAPTER Adapter) { }
NTSTATUS DxgkVidMmPrepareForIdle(_In_ PDXGKRNL_ADAPTER Adapter) { return STATUS_SUCCESS; }
VOID DxgkVidMmQuiesceAdapter(_In_ PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkVidMmResumeAdapter(_In_ PDXGKRNL_ADAPTER Adapter) { }
NTSTATUS VidSchResumeScheduler(_In_ struct _DXGKRNL_ADAPTER *Adapter) { return STATUS_SUCCESS; }
VOID VidSchKickEngines(_In_ struct _DXGKRNL_ADAPTER *Adapter) { }
NTSTATUS VidSchSuspendScheduler(_In_ struct _DXGKRNL_ADAPTER *Adapter) { return STATUS_SUCCESS; }

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK_MSG(Object == &Adapter.KmdExclusiveMutex || Object == &Adapter.MiniportCallbackMutex, "a wait on something else than the driver call mutexes");
    if (SplitWait && Object == &Adapter.KmdExclusiveMutex)
    {
        SplitWait = FALSE;
        swapcontext(&EarlyContext, &MainContext);
    }
    MutexesHeld++;
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK((Mutex == &Adapter.KmdExclusiveMutex || Mutex == &Adapter.MiniportCallbackMutex) && MutexesHeld > 0);
    MutexesHeld--;
    if (SplitRelease && MutexesHeld == 0)
    {
        SplitRelease = FALSE;
        swapcontext(&MainContext, &EarlyContext);
    }
    return 0;
}

static NTSTATUS APIENTRY SetPower(PVOID Context, ULONG Uid, DEVICE_POWER_STATE State, POWER_ACTION Action)
{
    ULONG Change = ChangeDuringDriverCall;

    HOST_CHECK(Uid - 0x100 < OutputCount);
    if (Change != NO_CHANGE)
    {
        ChangeDuringDriverCall = NO_CHANGE;
        Publish(Change);
    }
    Hardware[Uid - 0x100] = State;
    return STATUS_SUCCESS;
}

/* A monitor gets its device right after the display callback has looked at the list */
static VOID UnlockAndArrive(PKSPIN_LOCK Lock, KIRQL OldIrql)
{
    UnlockChildren(Lock, OldIrql);
    if (ArriveAtUnlock && Lock == &Adapter.ChildListLock)
    {
        ArriveAtUnlock = FALSE;
        Create();
    }
}

static BOOLEAN IsRemoved(PDEVICE_OBJECT Device)
{
    ULONG i;

    for (i = 0; i < RemovedCount; i++)
    {
        if (Removed[i] == Device)
            return TRUE;
    }
    return FALSE;
}

/* The monitor driver above the device answers for a device that is gone, and while it is removed itself */
static VOID DeliverNext(VOID)
{
    REQUEST Request = Requests[0];
    PIRP Irp = IoAllocateIrp(1, FALSE);

    RtlMoveMemory(Requests, Requests + 1, --RequestCount * sizeof(REQUEST));
    Irp->IoStatus.Status = STATUS_DELETE_PENDING;
    if (!IsRemoved(Request.Device) && !DriverLeaves)
    {
        IoSetNextIrpStackLocation(Irp);
        IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_POWER;
        IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_SET_POWER;
        IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.Type = DevicePowerState;
        IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State = Request.State;
        HOST_CHECK(DxgkpMiniportPowerDispatch(Request.Device, Irp) == STATUS_SUCCESS);
        HOST_CHECK_MSG(Irp->IoStatus.Status == STATUS_SUCCESS, "a power request did not end: 0x%x", (unsigned)Irp->IoStatus.Status);
    }
    if (Request.Done != NULL)
    {
        HOST_CHECK_MSG(Adapter.RemoveRundownRef.Count != 0, "a request does not hold the adapter");
        Request.Done(Request.Device, IRP_MN_SET_POWER, Request.State, Request.Context, &Irp->IoStatus);
    }
    IoFreeIrp(Irp);
}

static VOID Deliver(VOID)
{
    while (RequestCount != 0)
        DeliverNext();
}

static VOID Publish(ULONG State)
{
    DisplayState = State;
    DxgkpConsoleDisplayCallback(&DxgkpGuidConsoleDisplayState, &DisplayState, sizeof(DisplayState), &Adapter);
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    ULONG State = ChangeDuringRequest;

    HOST_CHECK(MinorFunction == IRP_MN_SET_POWER && Irp == NULL);
    HOST_CHECK(RequestCount < MAX_REQUESTS);
    AllRequests++;
    if (NoMemory)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (State != NO_CHANGE)
    {
        ChangeDuringRequest = NO_CHANGE;
        Publish(State);
    }
    Requests[RequestCount].Device = DeviceObject;
    Requests[RequestCount].Done = CompletionFunction;
    Requests[RequestCount].Context = Context;
    Requests[RequestCount++].State = PowerState;
    if (Delivery == AtOnce)
        Deliver();
    return STATUS_PENDING;
}

static VOID Create(VOID)
{
    HOST_CHECK(DxgkpEnsureChildDeviceObjects(&Adapter, EPOCH) == STATUS_SUCCESS);
}

static VOID Remove(ULONG Index)
{
    PDEVICE_OBJECT Device = Outputs[Index].DeviceObject;
    PIRP Irp = IoAllocateIrp(1, FALSE);

    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_PNP;
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_REMOVE_DEVICE;
    HOST_CHECK(DxgkpChildPdoPnpDispatch(Device, Irp) == STATUS_SUCCESS);
    HOST_CHECK(Outputs[Index].DeviceObject == NULL);
    Removed[RemovedCount++] = Device;
    IoFreeIrp(Irp);
}

static VOID Begin(ULONG Count, DELIVERY When)
{
    ULONG i;

    HostRunWorkItems();
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&MiniportContext, sizeof(MiniportContext));
    RtlZeroMemory(Outputs, sizeof(Outputs));
    KeInitializeSpinLock(&Adapter.ChildListLock);
    InitializeListHead(&Adapter.ChildListHead);
    KeInitializeMutex(&Adapter.KmdExclusiveMutex, 0);
    ExInitializeRundownProtection(&Adapter.RemoveRundownRef);
    ExInitializeRundownProtection(&Adapter.RundownRef);
    ExInitializeWorkItem(&Adapter.SchedulerClassKickWorkItem, DxgkpSchedulerClassKickWorker, &Adapter);
    MiniportContext.InitData.s.DxgkDdiSetPowerState = SetPower;
    FunctionalDevice.DriverObject = &Driver;
    Adapter.FunctionalDeviceObject = &FunctionalDevice;
    Adapter.PhysicalDeviceObject = &PhysicalDevice;
    Adapter.MiniportContext = &MiniportContext;
    Adapter.MiniportDeviceContext = &MiniportContext;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = TRUE;
    Adapter.DisplayPowerSettingHandle = &Adapter;
    Adapter.DevicePowerState = PowerDeviceD0;
    Delivery = When;
    OutputCount = Count;
    DisplayState = PowerMonitorOn;
    RequestCount = RemovedCount = WakeRequests = AllRequests = 0;
    DriverLeaves = NoMemory = SplitWait = SplitRelease = ArriveAtUnlock = FALSE;
    ChangeDuringRequest = ChangeDuringDriverCall = NO_CHANGE;
    for (i = 0; i < Count; i++)
    {
        Outputs[i].ParentAdapter = &Adapter;
        Outputs[i].Present = Outputs[i].Connected = TRUE;
        Outputs[i].EnumerationEpoch = EPOCH;
        Outputs[i].Descriptor.ChildDeviceType = TypeVideoOutput;
        Outputs[i].Descriptor.ChildUid = 0x100 + i;
        Outputs[i].Descriptor.ChildCapabilities.HpdAwareness = HpdAwarenessInterruptible;
        Outputs[i].DevicePowerState = Hardware[i] = PowerDeviceD0;
        InsertTailList(&Adapter.ChildListHead, &Outputs[i].ListEntry);
    }
    Create();
    Deliver();
}

static VOID Connect(ULONG Index, BOOLEAN Connected)
{
    BOOLEAN Changed = FALSE;

    HOST_CHECK(DxgkPnpIndicateChildConnection(&Adapter, 0x100 + Index, Connected, &Changed) == STATUS_SUCCESS);
    HOST_CHECK(Changed);
}

static VOID Check(PCSTR What, ULONG Off, ULONG On)
{
    DEVICE_POWER_STATE Expected = DisplayState == PowerMonitorOff ? PowerDeviceD3 : PowerDeviceD0;
    ULONG i;

    Deliver();
    HostRunWorkItems();
    HOST_CHECK(MutexesHeld == 0);
    HOST_CHECK_MSG(Adapter.RemoveRundownRef.Count == 0, "%s: a power request still holds the adapter", What);
    for (i = 0; i < OutputCount; i++)
        HOST_CHECK_MSG(Outputs[i].DevicePowerState == Expected && Hardware[i] == Expected,
                       "%s, off at step %u, on at step %u, delivery %u: output %u of %u is in D%u, its hardware in D%u, not in D%u",
                       What, (unsigned)Off, (unsigned)On, (unsigned)Delivery, (unsigned)i, (unsigned)OutputCount,
                       (unsigned)Outputs[i].DevicePowerState - 1, (unsigned)Hardware[i] - 1, (unsigned)Expected - 1);
}

/* The display goes off and on again before any of the steps of a replug */
static VOID Replug(ULONG Count, ULONG Index, ULONG Off, ULONG On, DELIVERY When)
{
    ULONG Step;

    Begin(Count, When);
    for (Step = 0; Step < STEPS; Step++)
    {
        if (Step == Off)
            Publish(PowerMonitorOff);
        if (Step == On)
            Publish(PowerMonitorOn);
        switch (Step)
        {
            case 0: Connect(Index, FALSE); break;
            case 1: Remove(Index); break;
            case 2: Connect(Index, TRUE); break;
            case 3: Create(); break;
        }
        if (When == AfterEachStep)
            Deliver();
    }
    HOST_CHECK(Outputs[Index].DeviceObject != NULL);
    HOST_CHECK_MSG(WakeRequests == 0, "a replug asked for the display");
    Check("replug", Off, On);
    Publish(PowerMonitorOff);
    Check("off after a replug", Off, On);
    Publish(PowerMonitorOn);
    Check("on after a replug", Off, On);
}

static VOID ChangeWhileArriving(ULONG From, ULONG To)
{
    Begin(1, AtOnce);
    Connect(0, FALSE);
    Remove(0);
    Publish(From);
    Connect(0, TRUE);
    ChangeDuringRequest = To;
    Create();
    HOST_CHECK(ChangeDuringRequest == NO_CHANGE);
    Check("a change while a monitor arrives", From, To);
}

static VOID ArriveDuringCallback(ULONG From, ULONG To)
{
    Begin(1, AtOnce);
    Publish(From);
    Connect(0, FALSE);
    Remove(0);
    Connect(0, TRUE);
    ArriveAtUnlock = TRUE;
    Publish(To);
    HOST_CHECK(!ArriveAtUnlock && Outputs[0].DeviceObject != NULL);
    Check("a monitor arrives while the drivers are told", From, To);
}

/* An adapter that has stopped is told the state again when it starts, so the last one counts for nothing */
static VOID ArriveAfterStop(VOID)
{
    Begin(1, AtTheEnd);
    Connect(0, FALSE);
    Remove(0);
    Publish(PowerMonitorOff);
    DxgkAcpiEventsStop(&Adapter);
    HOST_CHECK(Adapter.DisplayPowerSettingHandle == NULL);
    Connect(0, TRUE);
    Create();
    HOST_CHECK_MSG(AllRequests == 0, "a monitor follows a display state the adapter no longer hears of");
}

/* The driver is gone, the request ends and the state is known all the same */
static VOID PowerWithoutDriver(VOID)
{
    PIRP Irp;

    Begin(1, AtOnce);
    Adapter.RemoveRundownStarted = 1;
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_POWER;
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_SET_POWER;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.Type = DevicePowerState;
    IoGetCurrentIrpStackLocation(Irp)->Parameters.Power.State.DeviceState = PowerDeviceD3;
    HOST_CHECK(DxgkpMiniportPowerDispatch(Outputs[0].DeviceObject, Irp) == STATUS_SUCCESS);
    HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS);
    IoFreeIrp(Irp);
    HOST_CHECK_MSG(Hardware[0] == PowerDeviceD0, "the driver was called after it was gone");
    HOST_CHECK_MSG(Outputs[0].DevicePowerState == PowerDeviceD3, "the monitor is in D%u without a driver, not in D3", (unsigned)Outputs[0].DevicePowerState - 1);
}

/* The request to the device alone and the one to its attached driver run side by side */
static VOID ChangeWhileDriverWorks(ULONG From, ULONG To)
{
    Begin(1, AtOnce);
    if (From == PowerMonitorOn)
        Publish(PowerMonitorOff);
    Connect(0, FALSE);
    Remove(0);
    if (From == PowerMonitorOff)
        Publish(PowerMonitorOff);
    Connect(0, TRUE);
    ChangeDuringDriverCall = To;
    if (From == PowerMonitorOn)
        Publish(PowerMonitorOn);
    Create();
    HOST_CHECK(ChangeDuringDriverCall == NO_CHANGE);
    Check("a change while the driver works", From, To);
}

static VOID Restart(ULONG From, ULONG To)
{
    PIRP Irp;

    Begin(1, AtOnce);
    Publish(From);
    DriverLeaves = TRUE;
    Publish(To);
    DriverLeaves = FALSE;
    Irp = IoAllocateIrp(1, FALSE);
    IoSetNextIrpStackLocation(Irp);
    IoGetCurrentIrpStackLocation(Irp)->MajorFunction = IRP_MJ_PNP;
    IoGetCurrentIrpStackLocation(Irp)->MinorFunction = IRP_MN_START_DEVICE;
    HOST_CHECK(DxgkpChildPdoPnpDispatch(Outputs[0].DeviceObject, Irp) == STATUS_SUCCESS);
    IoFreeIrp(Irp);
    Check("a change while the monitor driver is replaced", From, To);
}

/* An early "off" waits for the driver until a later "off" and an "on" are done with it */
static VOID LateOff(VOID)
{
    Begin(1, AtTheEnd);
    Publish(PowerMonitorOff);
    Publish(PowerMonitorOff);
    HOST_CHECK(RequestCount == 2);
    getcontext(&EarlyContext);
    EarlyContext.uc_stack.ss_sp = EarlyStack;
    EarlyContext.uc_stack.ss_size = sizeof(EarlyStack);
    EarlyContext.uc_link = &MainContext;
    makecontext(&EarlyContext, DeliverNext, 0);
    SplitWait = TRUE;
    swapcontext(&MainContext, &EarlyContext);
    HOST_CHECK(!SplitWait);
    DeliverNext();
    HOST_CHECK(Hardware[0] == PowerDeviceD3);
    Publish(PowerMonitorOn);
    SplitRelease = TRUE;
    DeliverNext();
    HOST_CHECK(!SplitRelease);
    Check("an early off that ends last", 0, 0);
}

static VOID CheckRequests(VOID)
{
    Begin(1, AtTheEnd);
    HOST_CHECK_MSG(AllRequests == 0, "a monitor that arrives while the display is on asks for power");
    Connect(0, FALSE);
    Remove(0);
    Publish(PowerMonitorOff);
    HOST_CHECK(AllRequests == 0);
    Connect(0, TRUE);
    Outputs[0].Descriptor.ChildDeviceType = TypeOther;
    Create();
    HOST_CHECK(Outputs[0].DeviceObject != NULL);
    HOST_CHECK_MSG(AllRequests == 0, "a child without a display asks for power");

    Begin(1, AtTheEnd);
    NoMemory = TRUE;
    Publish(PowerMonitorOff);
    HOST_CHECK(AllRequests == 1 && RequestCount == 0);
    HOST_CHECK_MSG(Adapter.RemoveRundownRef.Count == 0, "a request that was not made holds the adapter");
    NoMemory = FALSE;
    ExWaitForRundownProtectionRelease(&Adapter.RemoveRundownRef);
    Publish(PowerMonitorOn);
    HOST_CHECK_MSG(AllRequests == 1, "an adapter that leaves asks for power");
}

int main(void)
{
    ULONG Count, Index, Off, On;
    DELIVERY When;

    for (Count = 1; Count <= MAX_OUTPUTS; Count++)
        for (Index = 0; Index < Count; Index++)
            for (When = AtOnce; When < DeliveryMaximum; When++)
                for (Off = 0; Off <= STEPS; Off++)
                    for (On = Off + 1; On <= STEPS + 1; On++)
                        Replug(Count, Index, Off, On, When);
    ChangeWhileArriving(PowerMonitorOff, PowerMonitorOn);
    ChangeWhileDriverWorks(PowerMonitorOff, PowerMonitorOn);
    ChangeWhileDriverWorks(PowerMonitorOn, PowerMonitorOff);
    Restart(PowerMonitorOff, PowerMonitorOn);
    Restart(PowerMonitorOn, PowerMonitorOff);
    LateOff();
    CheckRequests();
    ArriveDuringCallback(PowerMonitorOn, PowerMonitorOff);
    ArriveDuringCallback(PowerMonitorOff, PowerMonitorOn);
    ArriveAfterStop();
    PowerWithoutDriver();
    return HOST_CHECK_DONE();
}
