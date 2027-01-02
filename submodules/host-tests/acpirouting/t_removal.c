/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify device power dispatch, child teardown and ACPI bindings across removal
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>
#include <stddef.h>
#include <string.h>
#include "requests.h"
#include "aml.h"

typedef void VOID, *PVOID;
typedef int DEVICE_POWER_STATE, SYSTEM_POWER_STATE;
typedef int NTSTATUS, BOOLEAN;
typedef unsigned ULONG;
#include <psdk/ntstatus.h>

enum { FALSE, TRUE };
enum { BusRelations };
enum { SystemPowerState, DevicePowerState };
enum { PowerSystemWorking = 1, PowerSystemSleeping1, PowerSystemSleeping3 = 4, PowerSystemHibernate, PowerSystemShutdown };
enum { PowerDeviceUnspecified, PowerDeviceD0, PowerDeviceD1, PowerDeviceD2, PowerDeviceD3 };
typedef union { int SystemState, DeviceState; } POWER_STATE;
typedef struct
{
    int MajorFunction, MinorFunction;
    union
    {
        struct { int Type; POWER_STATE State; int ShutdownType; } Power;
        struct { int Type; } QueryDeviceRelations;
    } Parameters;
} IO_STACK_LOCATION, *PIO_STACK_LOCATION;

typedef struct _LINK { struct _LINK *Flink, *Blink; } LINK, *PLIST_ENTRY;
typedef struct { int OwnerThread; } MUTEX;
typedef struct { void *Buffer; int Disabled; } INTERFACE;
typedef struct _BUS_DEVICE
{
    struct _BUS_DEVICE *Self, *Lower, *Physical, *Parent, *PciRoot, *NextFunction, *DeviceExtension;
    LINK Link, Children;
    MUTEX Lock;
    INTERFACE Interface, SystemInterface;
    void *Names, *Resources, *FirmwareRequirements;
    AML_NODE Firmware, *Node;
    int Fdo, Pci, RemoveLock, Deleted, References;
    struct { unsigned Caps; int Waiting, Stopped; } Button;
    struct { int Present; } Thermal;
    int Fan;
    struct _BUS_DEVICE *FixedButton, *PciOwner, *Bridge;
    int RestartEmpty;
    struct _BUS_POWER_REQUEST { struct _BUS_DEVICE *Device; struct _IRP *Irp; int Work; } PowerRequests[2];
    int PowerCalls, CurrentState, Removing, Started, Reported, Missing, AmlStopping, WakeStopped;
    int BusNumber, Debugger, Screen;
    struct { struct { struct { int DeviceNumber, FunctionNumber; } bits; } u; } SlotNumber;
    struct { int HeaderType; } PciConfig;
} BUS_DEVICE, *PBUS_DEVICE, *PDEVICE_OBJECT;
typedef struct _BUS_POWER_REQUEST BUS_POWER_REQUEST;
typedef struct _IRP
{
    struct { NTSTATUS Status; unsigned Information; } IoStatus;
    PBUS_DEVICE Child;
    IO_STACK_LOCATION Stack;
    int Completed, PowerStarted, Cancel, Pending, Skipped;
} IRP, *PIRP;

unsigned int HostChecks, HostCheckFailures;
static PBUS_DEVICE LbpFunctions;
static BUS_DEVICE Bus, Below;
static int AmlHeld, CoolingHeld;
static NTSTATUS FirmwareStatus;
static int FirmwareCalls, FunctionCalls, Irql, SystemState, ForwardedState, SystemCalls, FunctionState;
static INTERFACE *FailDisable;
static unsigned Warnings;
#define DPRINT1(...) (++Warnings)
typedef INTERFACE *PUNICODE_STRING;

#define ASSERT HOST_CHECK
#define PAGED_CODE() ((void)0)
#define KeGetCurrentThread() 1
#define KeWaitForSingleObject(lock,...) AcquireBus(lock)
#define KeReleaseMutex(lock,...) ReleaseBus(lock)
#define IoSkipCurrentIrpStackLocation(irp) (++(irp)->Skipped)
#define IoCallDriver(lower,irp) CallLowerPnp(lower, irp)
#define IoDetachDevice(lower) HOST_CHECK((lower) == &Below && !Below.Deleted)
#define IsListEmpty(head) ((head)->Flink == (head))
#define IoAcquireRemoveLock(lock,tag) _Generic((tag), PIRP: AcquireRemoveLock, PBUS_DEVICE: AcquireChildLock)(lock, tag)
#define IoReleaseRemoveLockAndWait(lock,tag) _Generic((tag), PIRP: ReleaseRemoveLockAndWait, PBUS_DEVICE: ReleaseChildLockAndWait)(lock, tag)
#define PCI_CONFIGURATION_TYPE(config) ((config)->HeaderType)
#define PCI_DEVICE_TYPE 0
#define PCI_BRIDGE_TYPE 1
#define PowerActionNone 0
#define LbpDebuggerPath(device) ((device)->Debugger)
#define LbpBootPath(device) (LbpDebuggerPath(device) || (device)->Screen)
#define ObReferenceObject(device) (++(device)->References)
#define ObDereferenceObject(device) Dereference(device)
#define ExFreePoolWithTag(pool,tag) FreePool(pool)
#define IoCompleteRequest(irp,boost) Complete(irp)
#define NTAPI
#define CONTAINING_RECORD(p,t,m) ((t *)((char *)(p) - offsetof(t,m)))
#define NT_SUCCESS(status) ((status) >= 0)
#define IoGetCurrentIrpStackLocation(irp) (&(irp)->Stack)
#define LbpStart(...) STATUS_NOT_SUPPORTED
#define LbpUpdateLinkPower(device) ((void)0)
#define LbpQueryStopBridge(device) STATUS_NOT_SUPPORTED
#define LbpRemoveCompanions(device) HOST_CHECK((device)->Pci)
#define LbpPdo(...) STATUS_NOT_SUPPORTED
#define LbpRelations(...) STATUS_NOT_SUPPORTED
#define LbpAcpiControl(...) STATUS_NOT_SUPPORTED
#define LbpStopEvents(device) HOST_CHECK(0)
#define LbpListBus(device,listed) HOST_CHECK((device)->Fdo && (device)->Pci && !(listed) && !(device)->Lock.OwnerThread)
#define LbpSetFunctionSystem(device,state) SetFunctionSystem(device, state)
#define PoCallDriver(lower,irp) CallLowerPower(lower, irp)
#define LbpFreeConnections(device) ((void)0)
#define LbpFreeMessages(device) ((void)0)
#define LbpAnnounceSlot(bus) HOST_CHECK((bus)->Lock.OwnerThread == KeGetCurrentThread())
#define LbpStopMessages(device) HOST_CHECK((device)->Lock.OwnerThread == KeGetCurrentThread())
#define KeGetCurrentIrql() Irql
#define PASSIVE_LEVEL 0
#define CriticalWorkQueue 0
#define ExQueueWorkItem(item,queue) (++*(item))
#define IoMarkIrpPending(irp) ((irp)->Pending = 1)
#define InterlockedCompareExchangePointer(target,value,old) __sync_val_compare_and_swap(target, (void *)(old), (void *)(value))
#define InterlockedExchangePointer(target,value) __atomic_exchange_n(target, (void *)(value), __ATOMIC_SEQ_CST)
#define LbpAcquireCooling() do { HOST_CHECK(!CoolingHeld && !AmlHeld); CoolingHeld = 1; } while (0)
#define LbpReleaseCooling() do { HOST_CHECK(CoolingHeld && !AmlHeld); CoolingHeld = 0; } while (0)
#define LbpForgetCooling(device) HOST_CHECK(CoolingHeld && !AmlHeld && !(device)->Deleted)
#define LbpCoolerPowered(device) HOST_CHECK(0)
#define LbpStopThermal(device,removed) HOST_CHECK(0)
#define LbpThermalControl(device,irp) STATUS_NOT_SUPPORTED

static SYSTEM_POWER_STATE LbpSleepState = PowerSystemWorking;

static AML_NODE *
LbpFirmwareRoot(void)
{
    HOST_CHECK(AmlHeld);
    return &Bus.Firmware;
}

static void
LbpWakeSystem(PBUS_DEVICE Device)
{
    HOST_CHECK(Device == &Bus && Device->RemoveLock == 1 && !AmlHeld);
    SystemState = LbpSleepState = PowerSystemWorking;
}

static BOOLEAN
PrepareSleep(PBUS_DEVICE Device, AML_VALUE *Input)
{
    HOST_CHECK(Device == &Bus && Device->RemoveLock == 1 && AmlHeld);
    HOST_CHECK(Input->Kind == AmlInteger && Input->Number > 0 && Input->Number <= 5);
    return FirmwareStatus == STATUS_SUCCESS;
}

#define LbpAmlOwned() AmlHeld
#define LbpAcquireAml() do { HOST_CHECK(!AmlHeld); AmlHeld = 1; } while (0)
#define LbpReleaseAml() do { HOST_CHECK(AmlHeld); AmlHeld = 0; } while (0)
#define LbpTellFirmware(bus,method,input) PrepareSleep(bus, input)
#define LbpIndicate(bus,indicator) HOST_CHECK(AmlHeld)
#define LbpArmSleep(state) HOST_CHECK(!AmlHeld)
#define LbpDisarmSleep() HOST_CHECK(0)
#define LbpPowerEvents(state) do { HOST_CHECK(!AmlHeld); SystemState = (state); } while (0)
#include "sleep_dispatch.h"
#undef LbpAcquireAml
#undef LbpReleaseAml

static NTSTATUS
SetFunctionSystem(PBUS_DEVICE Device, int State)
{
    HOST_CHECK(Device->Pci && !Device->Fdo && Device->RemoveLock && Irql == 0 && !AmlHeld);
    ++SystemCalls;
    FunctionState = State;
    return STATUS_SUCCESS;
}

static NTSTATUS
CallLowerPower(void *Lower, PIRP Irp)
{
    HOST_CHECK(Lower == Irp->Child->Lower && Irp->Skipped == 1 && Irp->PowerStarted && !Irp->Completed);
    ForwardedState = SystemState;
    return STATUS_PENDING;
}

static NTSTATUS
CallLowerPnp(PBUS_DEVICE Lower, PIRP Irp)
{
    HOST_CHECK(Lower == &Below && Irp->Child == &Bus && Irp->Skipped == 1 && Irp->IoStatus.Status == STATUS_SUCCESS);
    HOST_CHECK(IsListEmpty(&Bus.Children) && !Bus.Lock.OwnerThread && !Bus.Deleted);
    return STATUS_SUCCESS;
}

/* The lock of the bus is free while the last requests of a child run out */
static NTSTATUS
AcquireChildLock(int *Lock, PBUS_DEVICE Child)
{
    HOST_CHECK(Lock == &Child->RemoveLock && !*Lock && !Child->Removing && !Child->Deleted && !Bus.Lock.OwnerThread);
    ++*Lock;
    return STATUS_SUCCESS;
}

static void
ReleaseChildLockAndWait(int *Lock, PBUS_DEVICE Child)
{
    HOST_CHECK(Lock == &Child->RemoveLock && *Lock == 1 && !Bus.Lock.OwnerThread && !AmlHeld);
    *Lock = 0;
    Child->Removing = 1;
}

static NTSTATUS
AcquireRemoveLock(int *Lock, PIRP Irp)
{
    HOST_CHECK(Lock == &Irp->Child->RemoveLock && !*Lock);
    if (Irp->Child->Removing)
        return STATUS_DELETE_PENDING;
    ++*Lock;
    return STATUS_SUCCESS;
}

static void
IoReleaseRemoveLock(int *Lock, PIRP Irp)
{
    HOST_CHECK(Lock == &Irp->Child->RemoveLock && *Lock == 1 && !Irp->Completed);
    --*Lock;
}

static void
PoStartNextPowerIrp(PIRP Irp)
{
    HOST_CHECK(!Irp->PowerStarted && Irp->Child->RemoveLock == 1);
    Irp->PowerStarted = 1;
}

static POWER_STATE
PoSetPowerState(PDEVICE_OBJECT Device, int Type, POWER_STATE State)
{
    POWER_STATE Previous = {.DeviceState = Device->CurrentState};

    HOST_CHECK(Type == DevicePowerState && Device->RemoveLock == 1);
    Device->PowerCalls++;
    Device->CurrentState = State.DeviceState;
    return Previous;
}

static void
AcquireBus(MUTEX *Lock)
{
    HOST_CHECK(!Lock->OwnerThread && !AmlHeld);
    HOST_CHECK(Bus.References > 0);
    Lock->OwnerThread = KeGetCurrentThread();
}

static void
ReleaseBus(MUTEX *Lock)
{
    HOST_CHECK(Lock->OwnerThread == KeGetCurrentThread());
    HOST_CHECK(Bus.References > 0 && !AmlHeld);
    Lock->OwnerThread = 0;
}

static void
LbpAcquireAml(void)
{
    HOST_CHECK(Bus.Lock.OwnerThread && !AmlHeld);
    AmlHeld = 1;
}

static void
LbpReleaseAml(void)
{
    HOST_CHECK(Bus.Lock.OwnerThread && AmlHeld);
    AmlHeld = 0;
}

#define LbpResetWake(device) HOST_CHECK(AmlHeld && (device)->Node)
#include "bindings.h"

static unsigned AmlStops;

static void
LbpStopAml(PBUS_DEVICE Device, BOOLEAN Stopping)
{
    HOST_CHECK(Device->RemoveLock && !Device->Deleted);
    HOST_CHECK(!AmlHeld && !Bus.Lock.OwnerThread && !Device->Lock.OwnerThread);
    HOST_CHECK(Stopping || (Device->AmlStopping && !Device->Started && !Device->Missing));
    Device->AmlStopping = Stopping;
    AmlStops += Stopping;
}

static void
ReleaseRemoveLockAndWait(int *Lock, PIRP Irp)
{
    HOST_CHECK(Lock == &Irp->Child->RemoveLock && *Lock == 1);
    HOST_CHECK(!Bus.Lock.OwnerThread && !AmlHeld && !Irp->Child->Deleted);
    HOST_CHECK(Irp->Child->AmlStopping || !Irp->Child->Node);
    HOST_CHECK(Irp->Child->WakeStopped || Irp->Child->Fdo);
    HOST_CHECK(!Irp->Child->Button.Caps || (Irp->Child->Button.Stopped && !Irp->Child->Button.Waiting));
    *Lock = 0;
}

static void
LbpStopWake(PBUS_DEVICE Device)
{
    HOST_CHECK(!Device->Fdo && Device->RemoveLock && !Device->Deleted);
    HOST_CHECK(!AmlHeld && !Bus.Lock.OwnerThread);
    Device->WakeStopped = 1;
}

static void
LbpCheckSignal(PBUS_DEVICE Device, BOOLEAN Named)
{
    HOST_CHECK(Device->Pci && Device->RemoveLock && !Named && FunctionState == PowerSystemWorking && !Irql);
}

/* It keeps the remove lock of a request that waits */
static NTSTATUS
LbpWaitWake(PBUS_DEVICE Device, PIRP Irp)
{
    HOST_CHECK(!Device->Fdo && Device->RemoveLock == 1 && Irp->PowerStarted);
    return Irp->Cancel ? STATUS_CANCELLED : STATUS_PENDING;
}

static void
LbpStopButton(PBUS_DEVICE Device, BOOLEAN Removed)
{
    HOST_CHECK(Removed && Device->Button.Caps && Device->RemoveLock && !Device->Deleted);
    HOST_CHECK(!AmlHeld && !Bus.Lock.OwnerThread);
    Device->Button.Stopped = 1;
    Device->Button.Waiting = 0;
}

static NTSTATUS
LbpButtonControl(PBUS_DEVICE Device, PIRP Irp)
{
    HOST_CHECK(Device->RemoveLock == 1 && Irp->Child == Device);
    Device->Button.Waiting = 1;
    return STATUS_PENDING;
}

static NTSTATUS
LbpSetPower(PBUS_DEVICE Device, int State, BOOLEAN Cold)
{
    HOST_CHECK(Device->RemoveLock && State >= PowerDeviceD0 && State <= PowerDeviceD3 && !Device->Pci && !Cold && !Irql);
    FirmwareCalls++;
    return FirmwareStatus;
}

static NTSTATUS
LbpSetFunctionPower(PBUS_DEVICE Device, int State, int Action)
{
    HOST_CHECK(Device->RemoveLock && State >= PowerDeviceD0 && State <= PowerDeviceD3 && Device->Pci && !Irql);
    HOST_CHECK(Action == (Device->Started || !Device->Reported ? 7 : PowerActionNone));
    FunctionCalls++;
    return FirmwareStatus;
}

static void
LbpReleasePower(PBUS_DEVICE Device)
{
    HOST_CHECK(Device->Node && Bus.Lock.OwnerThread && CoolingHeld && !Device->Deleted);
}

static void
LbpDetachNode(PBUS_DEVICE Device)
{
    HOST_CHECK(Device->Node && !Device->Pci && Bus.Lock.OwnerThread && CoolingHeld);
}

static void
RemoveEntryList(LINK *Entry)
{
    HOST_CHECK(Bus.Lock.OwnerThread && !AmlHeld);
    HOST_CHECK(Entry->Flink->Blink == Entry && Entry->Blink->Flink == Entry);
    Entry->Flink->Blink = Entry->Blink;
    Entry->Blink->Flink = Entry->Flink;
}

static int __attribute__((warn_unused_result))
IoSetDeviceInterfaceState(INTERFACE *Name, int Enable)
{
    HOST_CHECK(!Enable && Name->Buffer && !Name->Disabled);
    Name->Disabled = 1;
    return Name == FailDisable ? STATUS_UNSUCCESSFUL : STATUS_SUCCESS;
}

static void
RtlFreeUnicodeString(INTERFACE *Name)
{
    HOST_CHECK(Name->Disabled && Name->Buffer);
    Name->Buffer = NULL;
}

/* The names of a device are its address plus one */
static void
FreePool(void *Pool)
{
    PBUS_DEVICE Device = (PBUS_DEVICE)((uintptr_t)Pool & ~(uintptr_t)3);

    HOST_CHECK(!Device->Deleted);
    if (Pool == (char *)Device + 2)
    {
        HOST_CHECK(Device->FirmwareRequirements == Pool);
        Device->FirmwareRequirements = NULL;
        return;
    }
    if (Pool != Device)
    {
        HOST_CHECK(Device->Names == Pool);
        Device->Names = NULL;
        return;
    }
    HOST_CHECK(Device->Resources == Device);
    Device->Resources = NULL;
}

static void
IoDeleteDevice(PBUS_DEVICE Device)
{
    HOST_CHECK(!Device->Deleted && !Device->RemoveLock);
    if (Device == &Bus)
    {
        HOST_CHECK(IsListEmpty(&Bus.Children) && Bus.References == 1 && !Bus.Lock.OwnerThread);
        Device->Deleted = 1;
        return;
    }
    HOST_CHECK(!Device->FirmwareRequirements);
    HOST_CHECK(!Device->Resources && !Device->Names && !Device->Interface.Buffer && !Device->SystemInterface.Buffer);
    HOST_CHECK(Device->Link.Blink->Flink == Device->Link.Flink && Device->Link.Flink->Blink == Device->Link.Blink);
    HOST_CHECK(!Device->NextFunction && LbpFunctions != Device);
    HOST_CHECK(!Device->Firmware.Pins);
    HOST_CHECK(Bus.Lock.OwnerThread && !AmlHeld && Bus.References >= 2);
    Device->Deleted = 1;
}

static void
Dereference(PBUS_DEVICE Device)
{
    if (Device == &Below)
    {
        --Device->References;
        return;
    }
    HOST_CHECK(Device == &Bus && Device->References > 0);
    Device->References--;
    HOST_CHECK(Device->References || !Device->Lock.OwnerThread);
}

static void
Complete(PIRP Irp)
{
    HOST_CHECK(!Irp->Completed && !Irp->Child->RemoveLock);
    if (Irp->Stack.MajorFunction == IRP_MJ_PNP)
        HOST_CHECK(Irp->IoStatus.Status == STATUS_SUCCESS && (Irp->Child->Deleted || Irp->Child->Reported));
    HOST_CHECK(!Bus.Lock.OwnerThread && !AmlHeld);
    Irp->Completed = 1;
}

#include "removal.h"

static void
Attach(PBUS_DEVICE Device)
{
    LINK *Head = &Bus.Children;

    Device->Parent = &Bus;
    Device->PowerRequests[SystemPowerState].Device = Device->PowerRequests[DevicePowerState].Device = Device;
    Device->Self = Device;
    Device->DeviceExtension = Device;
    Device->Pci = Bus.Pci;
    Device->Node = &Device->Firmware;
    if (Device->Pci)
    {
        Device->Firmware.Table = (AML_TABLE *)Device;
        Device->Firmware.Pins = 1;
    }
    Bus.References++;
    AcquireBus(&Bus.Lock);
    Device->Link.Flink = Head;
    Device->Link.Blink = Head->Blink;
    Head->Blink->Flink = &Device->Link;
    Head->Blink = &Device->Link;
    if (Device->Pci)
        LbpBindFunction(Device);
    ReleaseBus(&Bus.Lock);
}

static void
Remove(PBUS_DEVICE Device)
{
    IRP Irp = {.Child = Device, .Stack = {.MajorFunction = IRP_MJ_PNP, .MinorFunction = IRP_MN_REMOVE_DEVICE}};
    int References = Bus.References;
    NTSTATUS Status = LbpDispatch(Device, &Irp);

    HOST_CHECK(Status == STATUS_SUCCESS && Irp.Completed);
    HOST_CHECK(Device->Deleted && Bus.References == References - 1);
    HOST_CHECK(!Bus.Lock.OwnerThread && !AmlHeld);
}

/* A request that arrives at DISPATCH_LEVEL is carried out later, and the device stays until then */
static void
TestDispatchLevel(void)
{
    BUS_DEVICE Child = {0};
    BUS_POWER_REQUEST *Request = &Child.PowerRequests[DevicePowerState];
    IRP Set = {.Child = &Child, .Stack = {.MajorFunction = IRP_MJ_POWER, .MinorFunction = IRP_MN_SET_POWER}};

    Attach(&Child);
    Set.Stack.Parameters.Power.Type = DevicePowerState;
    Set.Stack.Parameters.Power.State.DeviceState = PowerDeviceD3;
    Set.Stack.Parameters.Power.ShutdownType = 7;
    Irql = 2;
    HOST_CHECK(LbpDispatch(&Child, &Set) == STATUS_PENDING);
    Irql = 0;
    HOST_CHECK(Set.Pending && !Set.Completed && Request->Work == 1 && Request->Irp == &Set && Child.RemoveLock == 1);
    HOST_CHECK(!FunctionCalls && !FirmwareCalls && !Child.PowerCalls);
    LbpPowerWorker(Request);
    HOST_CHECK(Set.Completed && Set.IoStatus.Status == STATUS_SUCCESS && !Request->Irp && !Child.RemoveLock);
    HOST_CHECK(FunctionCalls + FirmwareCalls == 1 && Child.PowerCalls == 1 && Child.CurrentState == PowerDeviceD3);
    Remove(&Child);
}

/* The firmware hears of the system state before the drivers below the bus do */
static void
TestSystemState(void)
{
    static const int States[] = {PowerSystemSleeping1, PowerSystemSleeping3, PowerSystemHibernate};
    IRP Request = {.Child = &Bus, .Stack = {.MajorFunction = IRP_MJ_POWER, .MinorFunction = IRP_MN_SET_POWER}};
    IRP Query, Set;

    Request.Stack.Parameters.Power.Type = SystemPowerState;
    Query = Request;
    Query.Stack.MinorFunction = IRP_MN_QUERY_POWER;
    Query.Stack.Parameters.Power.State.SystemState = PowerSystemShutdown;
    HOST_CHECK(LbpDispatch(&Bus, &Query) == STATUS_PENDING && !SystemState && Query.Skipped == 1);

    SystemState = PowerSystemWorking;
    FirmwareStatus = STATUS_ACPI_INVALID_DATA;
    for (unsigned I = 0; I < sizeof(States) / sizeof(States[0]); ++I)
    {
        Set = Request;
        Set.Stack.Parameters.Power.State.SystemState = States[I];
        HOST_CHECK(LbpDispatch(&Bus, &Set) == STATUS_PENDING);
        HOST_CHECK(!Set.Completed && Set.Skipped == 1 && !Bus.RemoveLock);
        HOST_CHECK(SystemState == States[I] && ForwardedState == States[I]);
        Set = Request;
        Set.Stack.Parameters.Power.State.SystemState = PowerSystemWorking;
        HOST_CHECK(LbpDispatch(&Bus, &Set) == STATUS_PENDING);
        HOST_CHECK(!Set.Completed && Set.Skipped == 1 && !Bus.RemoveLock);
        HOST_CHECK(SystemState == PowerSystemWorking && ForwardedState == PowerSystemWorking);
    }
    FirmwareStatus = STATUS_SUCCESS;
    Set = Request;
    HOST_CHECK(LbpDispatch(&Bus, &Set) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(Set.Completed && Set.IoStatus.Status == STATUS_INVALID_PARAMETER && !Set.Skipped && !Bus.RemoveLock);
    HOST_CHECK(SystemState == PowerSystemWorking && ForwardedState == PowerSystemWorking);

    Set = Request;
    Set.Stack.Parameters.Power.State.SystemState = PowerSystemShutdown;
    HOST_CHECK(LbpDispatch(&Bus, &Set) == STATUS_PENDING && !Set.Completed && !Bus.RemoveLock);
    HOST_CHECK(SystemState == PowerSystemShutdown && ForwardedState == PowerSystemShutdown);
}

/* A request for the system and one for the device may wait side by side; a second one of a kind may not */
static void
TestFunctionSystem(void)
{
    BUS_DEVICE Function = {0}, Plain = {0};
    IRP System = {.Child = &Function, .Stack = {.MajorFunction = IRP_MJ_POWER, .MinorFunction = IRP_MN_SET_POWER}};
    IRP Device, Second, Quiet;
    int Calls = FunctionCalls;

    Bus.Pci = 1;
    Attach(&Function);
    Bus.Pci = 0;
    System.Stack.Parameters.Power.Type = SystemPowerState;
    System.Stack.Parameters.Power.State.SystemState = PowerSystemSleeping3;
    Device = Second = Quiet = System;
    Device.Stack.Parameters.Power.Type = DevicePowerState;
    Device.Stack.Parameters.Power.State.DeviceState = PowerDeviceD3;
    Device.Stack.Parameters.Power.ShutdownType = 7;
    SystemCalls = 0;
    HOST_CHECK(LbpDispatch(&Function, &Second) == STATUS_SUCCESS && Second.Completed);
    HOST_CHECK(SystemCalls == 1 && FunctionState == PowerSystemSleeping3 && !Function.PowerCalls);

    Second.Completed = Second.PowerStarted = 0;
    Irql = 2;
    HOST_CHECK(LbpDispatch(&Function, &System) == STATUS_PENDING && Function.RemoveLock == 1);
    /* The lock of this test has room for one holder */
    Function.RemoveLock = 0;
    HOST_CHECK(LbpDispatch(&Function, &Device) == STATUS_PENDING && Function.RemoveLock == 1);
    Function.RemoveLock = 0;
    HOST_CHECK(LbpDispatch(&Function, &Second) == STATUS_DEVICE_BUSY && Second.Completed);
    Function.RemoveLock = 1;
    Irql = 0;
    HOST_CHECK(Function.PowerRequests[SystemPowerState].Work == 1 && Function.PowerRequests[DevicePowerState].Work == 1);
    HOST_CHECK(SystemCalls == 1 && FunctionCalls == Calls);
    LbpPowerWorker(&Function.PowerRequests[SystemPowerState]);
    HOST_CHECK(System.Completed && System.IoStatus.Status == STATUS_SUCCESS && SystemCalls == 2 && !Device.Completed);
    Function.RemoveLock = 1;
    LbpPowerWorker(&Function.PowerRequests[DevicePowerState]);
    HOST_CHECK(Device.Completed && Device.IoStatus.Status == STATUS_SUCCESS && FunctionCalls == Calls + 1 && Function.PowerCalls == 1);

    /* A device of the firmware's keeps its state through the firmware's own methods */
    Attach(&Plain);
    Quiet.Child = &Plain;
    HOST_CHECK(LbpDispatch(&Plain, &Quiet) == STATUS_SUCCESS && Quiet.Completed && SystemCalls == 2 && !Plain.PowerCalls);
}

static void
TestPower(void)
{
    BUS_DEVICE Child = {0};
    IRP Late = {.Child = &Child, .Stack = {.MajorFunction = IRP_MJ_POWER, .MinorFunction = IRP_MN_SET_POWER}};
    NTSTATUS Status;
    int State;

    Attach(&Child);
    for (State = PowerDeviceD3; State >= PowerDeviceD0; --State)
    {
        IRP Query = {.Child = &Child, .Stack = {.MajorFunction = IRP_MJ_POWER, .MinorFunction = IRP_MN_QUERY_POWER}};
        IRP Set;
        int Calls = Child.PowerCalls, Previous = Child.CurrentState;

        Query.IoStatus.Status = STATUS_NOT_SUPPORTED;
        Query.Stack.Parameters.Power.Type = DevicePowerState;
        Query.Stack.Parameters.Power.State.DeviceState = State;
        Set = Query;
        Set.Stack.MinorFunction = IRP_MN_SET_POWER;
        Status = LbpDispatch(&Child, &Query);
        HOST_CHECK(Status == STATUS_SUCCESS && Query.Completed && Query.PowerStarted);
        HOST_CHECK(Query.IoStatus.Status == Status && Child.PowerCalls == Calls && Child.CurrentState == Previous);
        Status = LbpDispatch(&Child, &Set);
        HOST_CHECK(Status == STATUS_SUCCESS && Set.Completed && Set.PowerStarted);
        HOST_CHECK(Set.IoStatus.Status == Status && Child.PowerCalls == Calls + 1 && Child.CurrentState == State);
    }
    for (int Cancel = 0; Cancel <= 1; ++Cancel)
    {
        IRP Wake = {.Child = &Child, .Stack = {.MajorFunction = IRP_MJ_POWER, .MinorFunction = IRP_MN_WAIT_WAKE}};
        Wake.Cancel = Cancel;
        Wake.IoStatus.Status = STATUS_SUCCESS;
        Status = LbpDispatch(&Child, &Wake);
        HOST_CHECK(Status == (Cancel ? STATUS_CANCELLED : STATUS_PENDING));
        HOST_CHECK(!!Wake.Completed == !!Cancel && Wake.PowerStarted);
        HOST_CHECK(Child.RemoveLock == !Cancel && Child.PowerCalls == 4 && Child.CurrentState == PowerDeviceD0);
        Child.RemoveLock = 0;
    }
    HOST_CHECK(FirmwareCalls == 4);
    FirmwareStatus = STATUS_ACPI_INVALID_DATA;
    Late.Stack.Parameters.Power.Type = DevicePowerState;
    Late.Stack.Parameters.Power.State.DeviceState = PowerDeviceD3;
    Status = LbpDispatch(&Child, &Late);
    HOST_CHECK(Status == FirmwareStatus && Late.IoStatus.Status == Status && Late.Completed);
    HOST_CHECK(FirmwareCalls == 5 && Child.CurrentState == PowerDeviceD0 && Child.PowerCalls == 4);
    Late.Completed = Late.PowerStarted = 0;
    Child.Removing = 1;
    Late.Stack.Parameters.Power.Type = DevicePowerState;
    Late.Stack.Parameters.Power.State.DeviceState = PowerDeviceD3;
    Status = LbpDispatch(&Child, &Late);
    HOST_CHECK(Status == STATUS_DELETE_PENDING && Late.IoStatus.Status == Status && Late.Completed);
    HOST_CHECK(!Late.PowerStarted && Child.PowerCalls == 4 && Child.CurrentState == PowerDeviceD0);
}

static void
TestRemoval(void)
{
    BUS_DEVICE First = {0}, Middle = {0}, Last = {0}, Acpi = {0}, Orphan = {0};
    IRP Present = {.Child = &Acpi, .Stack = {.MajorFunction = IRP_MJ_PNP, .MinorFunction = IRP_MN_REMOVE_DEVICE}};
    NTSTATUS Status;
    unsigned Stops;
    LINK *Head = &Bus.Children;

    Bus.Pci = 1;
    Attach(&First);
    Attach(&Middle);
    Attach(&Last);
    Middle.Interface.Buffer = Middle.SystemInterface.Buffer = Middle.Resources = &Middle;
    Middle.Names = (char *)&Middle + 1;
    HOST_CHECK(LbpFunctions == &Last && Last.NextFunction == &Middle && Middle.NextFunction == &First);
    FailDisable = &Middle.Interface;
    Remove(&Middle);
    HOST_CHECK(Warnings == 1);
    FailDisable = NULL;
    HOST_CHECK(Middle.Interface.Disabled && Middle.SystemInterface.Disabled);
    HOST_CHECK(LbpFunctions == &Last && Last.NextFunction == &First && !First.NextFunction);
    HOST_CHECK(First.Link.Flink == &Last.Link && Last.Link.Blink == &First.Link);
    HOST_CHECK(!First.Deleted && !Last.Deleted);
    Remove(&Last);
    HOST_CHECK(LbpFunctions == &First && !First.NextFunction);
    HOST_CHECK(Head->Flink == &First.Link && Head->Blink == &First.Link);
    Remove(&First);
    HOST_CHECK(!LbpFunctions && !Bus.References && Head->Flink == Head && Head->Blink == Head);

    Bus.Pci = 0;
    Attach(&Acpi);
    Acpi.Resources = &Acpi;
    Acpi.FirmwareRequirements = (char *)&Acpi + 2;
    Acpi.Reported = Acpi.Started = 1;
    Stops = AmlStops;
    Status = LbpDispatch(&Acpi, &Present);
    HOST_CHECK(Status == STATUS_SUCCESS && Present.Completed);
    HOST_CHECK(!Acpi.Deleted && !Acpi.Started && Bus.References == 1 && !Acpi.RemoveLock);
    /* Its methods stopped for the removal, and it answers again: IoAcpiFaults asks devices that did not start */
    HOST_CHECK(AmlStops == Stops + 1 && !Acpi.AmlStopping);
    HOST_CHECK(Head->Flink == &Acpi.Link && Head->Blink == &Acpi.Link);
    if (Acpi.Deleted)
        return;
    HOST_CHECK(!Acpi.Lock.OwnerThread && !Bus.Lock.OwnerThread);
    HOST_CHECK(Acpi.FirmwareRequirements == (char *)&Acpi + 2);
    Acpi.Missing = 1;
    Remove(&Acpi);
    Attach(&Orphan);
    Orphan.Reported = Bus.Missing = 1;
    Remove(&Orphan);
    HOST_CHECK(Warnings == 1);
    HOST_CHECK(!LbpFunctions && !Bus.References && Head->Flink == Head && Head->Blink == Head);
}

/* A PCI device that stays listed is switched off, unless it holds the boot screen, and goes together with its bus */
static void
TestBusRemoval(void)
{
    BUS_DEVICE Plain = {0}, Bridge = {0}, Debugger = {0}, Screen = {0}, Failing = {0}, Unseen = {0};
    PBUS_DEVICE Devices[] = {&Plain, &Bridge, &Debugger, &Screen, &Failing};
    IRP Irp = {.Child = &Bus, .Stack = {.MajorFunction = IRP_MJ_PNP, .MinorFunction = IRP_MN_REMOVE_DEVICE}};
    int Calls = FunctionCalls;

    /* The bus is a device of its own as well */
    Bus.References = 1;
    Bus.Pci = 1;
    Bridge.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    Debugger.Debugger = 1;
    Screen.Screen = 1;
    for (unsigned I = 0; I < sizeof(Devices) / sizeof(Devices[0]); ++I)
    {
        PBUS_DEVICE Device = Devices[I];
        IRP Remove = {.Child = Device, .Stack = Irp.Stack};

        Attach(Device);
        Device->Started = Device->Reported = 1;
        Device->CurrentState = PowerDeviceD0;
        FirmwareStatus = Device == &Failing ? STATUS_ACPI_INVALID_DATA : STATUS_SUCCESS;
        HOST_CHECK(LbpDispatch(Device, &Remove) == STATUS_SUCCESS && Remove.Completed);
        HOST_CHECK(!Device->Deleted && !Device->Started && !Device->RemoveLock);
        HOST_CHECK(Device->CurrentState == (Device == &Plain || Device == &Bridge ? PowerDeviceD3 : PowerDeviceD0));
    }
    FirmwareStatus = STATUS_SUCCESS;
    HOST_CHECK(FunctionCalls == Calls + 3 && Warnings == 1);
    Attach(&Unseen);
    HOST_CHECK(Bus.References == 7);

    Below.References = 1;
    Bus.Lower = Bus.Physical = Bus.Bridge = &Below;
    Bus.Started = Below.Started = Below.Pci = 1;
    Below.DeviceExtension = &Below;
    Below.PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    HOST_CHECK(LbpDispatch(&Bus, &Irp) == STATUS_SUCCESS);
    HOST_CHECK(!Below.RestartEmpty && !Below.Lock.OwnerThread);
    HOST_CHECK(Plain.Deleted && Bridge.Deleted && Debugger.Deleted && Screen.Deleted && Failing.Deleted && Unseen.Deleted);
    HOST_CHECK(Bus.Deleted && !Below.References && !LbpFunctions && Irp.Skipped == 1);
    for (int Boot = 0; Boot < 2; ++Boot)
    {
        Bus = (BUS_DEVICE){0};
        Bus.Self = Bus.DeviceExtension = &Bus;
        Bus.Fdo = Bus.Pci = Bus.Started = Bus.References = 1;
        Bus.Children.Flink = Bus.Children.Blink = &Bus.Children;
        Bus.Lower = Bus.Physical = Bus.Bridge = &Below;
        Below.Debugger = Boot;
        Below.References = 1;
        Below.RestartEmpty = 0;
        Irp = (IRP){.Child = &Bus, .Stack = {.MajorFunction = IRP_MJ_PNP, .MinorFunction = IRP_MN_REMOVE_DEVICE}};
        HOST_CHECK(LbpDispatch(&Bus, &Irp) == STATUS_SUCCESS);
        HOST_CHECK(Below.RestartEmpty == !Boot && !Below.Lock.OwnerThread);
        HOST_CHECK(Bus.Deleted && !Below.References && Irp.Skipped == 1);
    }
}

static void
TestButton(void)
{
    BUS_DEVICE Button = {0}, Plain = {0};
    IRP Wait = {.Child = &Button, .Stack = {.MajorFunction = IRP_MJ_DEVICE_CONTROL}};
    IRP Other = {.Child = &Plain, .Stack = {.MajorFunction = IRP_MJ_DEVICE_CONTROL}};
    NTSTATUS Status;

    Attach(&Button);
    Attach(&Plain);
    Button.Node = NULL;
    Button.Button.Caps = 1;
    Bus.FixedButton = &Button;
    Status = LbpDispatch(&Button, &Wait);
    HOST_CHECK(Status == STATUS_PENDING && !Wait.Completed && Button.Button.Waiting && !Button.RemoveLock);
    Status = LbpDispatch(&Plain, &Other);
    HOST_CHECK(Status == STATUS_NOT_SUPPORTED && Other.Completed && Other.IoStatus.Status == Status);
    Remove(&Plain);
    HOST_CHECK(Bus.FixedButton == &Button);
    Remove(&Button);
    HOST_CHECK(!Bus.FixedButton && !Bus.References);
}

int main(int argc, char **argv)
{
    Bus.Self = Bus.DeviceExtension = &Bus;
    Bus.Fdo = 1;
    Bus.Children.Flink = Bus.Children.Blink = &Bus.Children;
    if (argc == 2 && !strcmp(argv[1], "power"))
        TestPower();
    else if (argc == 2 && !strcmp(argv[1], "dispatch"))
    {
        TestDispatchLevel();
        TestSystemState();
        TestFunctionSystem();
    }
    else if (argc == 2 && !strcmp(argv[1], "remove"))
        TestRemoval();
    else if (argc == 2 && !strcmp(argv[1], "bus"))
        TestBusRemoval();
    else if (argc == 2 && !strcmp(argv[1], "button"))
        TestButton();
    else
        return 2;
    return HOST_CHECK_DONE();
}
