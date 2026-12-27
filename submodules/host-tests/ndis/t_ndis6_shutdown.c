/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NDIS shuts an NDIS 6 miniport down at system shutdown and at a bug check, and halts it no more
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60driver.c"
#include "drivers/network/ndis/ndis/60adapter.c"
#include "drivers/network/ndis/ndis/60wake.c"
#include <hostrt.h>

#define MINIPORT_CONTEXT ((NDIS_HANDLE)(ULONG_PTR)0x5A5A0000)

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Fdo, Pdo, LowerDevice;
static LOGICAL_ADAPTER Adapter;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Block;

static ULONG Shutdowns, Halts, Forwards, ForwardsBeforeShutdown;
static NDIS_SHUTDOWN_ACTION LastShutdownAction;
static KIRQL ShutdownIrql;
static NDIS_HANDLE ShutdownContext;

static PKBUGCHECK_CALLBACK_RECORD BugCheckRecord;
static PKBUGCHECK_CALLBACK_ROUTINE BugCheckRoutine;
static PVOID BugCheckBuffer;
static ULONG BugCheckLength;
static ULONG BugCheckRegistrations, BugCheckDeregistrations;

VOID Ndis6DeregisterPowerSwitches(PNDIS6_ADAPTER_EXT AdapterExt) { (void)AdapterExt; HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL); }

/* The miniport publishes its context and its general attributes from InitializeEx */
static NDIS_STATUS NTAPI FakeInitializeEx(NDIS_HANDLE MiniportAdapterHandle, NDIS_HANDLE MiniportDriverContext,
                                          PNDIS_MINIPORT_INIT_PARAMETERS MiniportInitParameters)
{
    PNDIS6_ADAPTER_EXT AdapterExt = NDIS6_EXT((PLOGICAL_ADAPTER)MiniportAdapterHandle);

    (void)MiniportDriverContext; (void)MiniportInitParameters;
    AdapterExt->MiniportAdapterContext = MINIPORT_CONTEXT;
    AdapterExt->GeneralAttrsValid = TRUE;
    return NDIS_STATUS_SUCCESS;
}

static VOID NTAPI FakeHaltEx(NDIS_HANDLE MiniportAdapterContext, NDIS_HALT_ACTION HaltAction)
{
    (void)MiniportAdapterContext; (void)HaltAction;
    Halts++;
}

static VOID NTAPI FakeShutdownEx(NDIS_HANDLE MiniportAdapterContext, NDIS_SHUTDOWN_ACTION ShutdownAction)
{
    Shutdowns++;
    ForwardsBeforeShutdown = Forwards;
    LastShutdownAction = ShutdownAction;
    ShutdownIrql = KeGetCurrentIrql();
    ShutdownContext = MiniportAdapterContext;
}

BOOLEAN NTAPI KeRegisterBugCheckCallback(PKBUGCHECK_CALLBACK_RECORD CallbackRecord, PKBUGCHECK_CALLBACK_ROUTINE CallbackRoutine,
                                         PVOID Buffer, ULONG Length, PUCHAR Component)
{
    (void)Component;
    HOST_CHECK_MSG(BugCheckRecord == NULL, "a second bug check callback was registered");
    BugCheckRegistrations++;
    BugCheckRecord = CallbackRecord;
    BugCheckRoutine = CallbackRoutine;
    BugCheckBuffer = Buffer;
    BugCheckLength = Length;
    return TRUE;
}

BOOLEAN NTAPI KeDeregisterBugCheckCallback(PKBUGCHECK_CALLBACK_RECORD CallbackRecord)
{
    HOST_CHECK(CallbackRecord == BugCheckRecord);
    BugCheckDeregistrations++;
    BugCheckRecord = NULL;
    BugCheckRoutine = NULL;
    return TRUE;
}

/* The device follows at once */
NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    IO_STATUS_BLOCK Iosb = { 0 };

    (void)Irp;
    CompletionFunction(DeviceObject, MinorFunction, PowerState, Context, &Iosb);
    return STATUS_PENDING;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)Irp;
    HOST_CHECK(DeviceObject == &LowerDevice);
    Forwards++;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    return IofCallDriver(DeviceObject, Irp);
}

/* The rest of the stack the halt walks is empty */
VOID MiniStopHangTimer(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
VOID Ndis6UnbindAllProtocolsFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
VOID ndisUnbindProtocolsFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
VOID Ndis6DetachFiltersFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
NDIS_STATUS Ndis6PauseProtocolBindings(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; return NDIS_STATUS_SUCCESS; }
VOID Ndis6RestartProtocolBindings(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
NDIS_STATUS Ndis6PauseFilterModules(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; return NDIS_STATUS_SUCCESS; }
NDIS_STATUS Ndis6RestartFilterModules(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; return NDIS_STATUS_SUCCESS; }
VOID Ndis6FreePorts(PNDIS6_ADAPTER_EXT AdapterExt) { (void)AdapterExt; }

static VOID Reset(VOID)
{
    RtlZeroMemory(&Driver, sizeof(Driver));
    RtlZeroMemory(&Fdo, sizeof(Fdo));
    RtlZeroMemory(&LowerDevice, sizeof(LowerDevice));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Ext, sizeof(Ext));
    RtlZeroMemory(&Block, sizeof(Block));

    Block.Characteristics.InitializeHandlerEx = FakeInitializeEx;
    Block.Characteristics.HaltHandlerEx = FakeHaltEx;
    Block.Characteristics.ShutdownHandlerEx = FakeShutdownEx;
    Ext.Adapter = &Adapter;
    Ext.DriverBlock = &Block;
    Ext.FunctionalDeviceObject = &Fdo;
    KeInitializeEvent(&Ext.TxDrainEvent, NotificationEvent, FALSE);
    Ndis6InitializeWake(&Ext);
    KeInitializeMutex(&Ext.PauseRestartMutex, 0);
    KeInitializeMutex(&Ext.StackTransitionMutex, 0);
    Adapter.IsNdis6 = TRUE;
    Adapter.Ndis6Context = &Ext;
    Adapter.NdisMiniportBlock.NextDeviceObject = &LowerDevice;
    Adapter.NdisMiniportBlock.PhysicalDeviceObject = &Pdo;
    Fdo.DriverObject = &Driver;
    Fdo.DeviceExtension = &Adapter;
    Fdo.Flags = DO_POWER_PAGABLE;

    Shutdowns = Halts = Forwards = ForwardsBeforeShutdown = 0;
    LastShutdownAction = (NDIS_SHUTDOWN_ACTION)-1;
    ShutdownIrql = HIGH_LEVEL;
    ShutdownContext = NULL;
    BugCheckRecord = NULL;
    BugCheckRoutine = NULL;
    BugCheckBuffer = NULL;
    BugCheckLength = 0;
    BugCheckRegistrations = BugCheckDeregistrations = 0;
    HostIrql = PASSIVE_LEVEL;
}

static VOID StartMiniport(VOID)
{
    HOST_CHECK(Ndis6CallMiniportInitializeEx(&Adapter) == NDIS_STATUS_SUCCESS);
    Ext.Initialized = TRUE;
}

static NTSTATUS SendSystemPower(SYSTEM_POWER_STATE State, POWER_ACTION Action)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_SET_POWER;
    Stack->DeviceObject = &Fdo;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    Stack->Parameters.Power.ShutdownType = Action;
    Status = Ndis6DispatchPower(&Fdo, Irp);
    free(Irp);
    return Status;
}

static VOID BugCheck(VOID)
{
    HostIrql = HIGH_LEVEL;
    if (BugCheckRoutine != NULL)
        BugCheckRoutine(BugCheckBuffer, BugCheckLength);
    HostIrql = PASSIVE_LEVEL;
}

/* The S5 set-power IRP reaches the miniport's ShutdownEx at PASSIVE_LEVEL before it goes down to the bus */
static VOID ShutdownOnSystemPowerOff(VOID)
{
    Reset();
    StartMiniport();

    HOST_CHECK(SendSystemPower(PowerSystemShutdown, PowerActionShutdownReset) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Shutdowns == 1, "the S5 IRP called ShutdownEx %lu times", Shutdowns);
    HOST_CHECK_MSG(LastShutdownAction == NdisShutdownPowerOff, "ShutdownEx got action %d", (int)LastShutdownAction);
    HOST_CHECK_MSG(ShutdownIrql == PASSIVE_LEVEL, "ShutdownEx ran at IRQL %u", (unsigned)ShutdownIrql);
    HOST_CHECK(ShutdownContext == MINIPORT_CONTEXT);
    HOST_CHECK_MSG(ForwardsBeforeShutdown == 0, "the S5 IRP reached the bus before ShutdownEx");
    HOST_CHECK(Forwards == 1);

    /* A shut-down miniport gets no other callback: no second shutdown, from a bug check or a repeated IRP, and no halt */
    BugCheck();
    HOST_CHECK(SendSystemPower(PowerSystemShutdown, PowerActionShutdownReset) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Shutdowns == 1, "the shut-down miniport was shut down %lu times", Shutdowns);
    Ndis6CallMiniportHaltEx(&Adapter, NdisHaltDeviceDisabled);
    HOST_CHECK_MSG(Halts == 0, "HaltEx ran after ShutdownEx");
    HOST_CHECK_MSG(BugCheckRecord == NULL, "the bug check callback outlived the halt");
}

/* Hibernation and sleep are not a shutdown */
static VOID NoShutdownOnSleep(VOID)
{
    Reset();
    StartMiniport();

    HOST_CHECK(SendSystemPower(PowerSystemHibernate, PowerActionHibernate) == STATUS_PENDING);
    HOST_CHECK(SendSystemPower(PowerSystemSleeping3, PowerActionSleep) == STATUS_PENDING);
    HOST_CHECK(SendSystemPower(PowerSystemWorking, PowerActionNone) == STATUS_PENDING);
    HOST_CHECK_MSG(Shutdowns == 0, "a sleep IRP called ShutdownEx");
    HOST_CHECK(Forwards == 3);

    Ndis6CallMiniportHaltEx(&Adapter, NdisHaltDeviceDisabled);
    HOST_CHECK(Halts == 1);
}

/* A bug check reaches the running miniport's ShutdownEx at HIGH_LEVEL, once */
static VOID ShutdownOnBugCheck(VOID)
{
    Reset();
    StartMiniport();

    HOST_CHECK_MSG(BugCheckRegistrations == 1, "InitializeEx registered %lu bug check callbacks", BugCheckRegistrations);
    BugCheck();
    HOST_CHECK_MSG(Shutdowns == 1, "the bug check called ShutdownEx %lu times", Shutdowns);
    HOST_CHECK_MSG(LastShutdownAction == NdisShutdownBugCheck, "ShutdownEx got action %d", (int)LastShutdownAction);
    HOST_CHECK_MSG(ShutdownIrql == HIGH_LEVEL, "ShutdownEx ran at IRQL %u", (unsigned)ShutdownIrql);
    HOST_CHECK(ShutdownContext == MINIPORT_CONTEXT);

    BugCheck();
    HOST_CHECK(Shutdowns == 1);
}

/* A halted miniport is no longer shut down by a bug check, and a restarted one is again, with a fresh registration */
static VOID HaltEndsShutdown(VOID)
{
    Reset();
    StartMiniport();

    Ndis6CallMiniportHaltEx(&Adapter, NdisHaltDeviceStopped);
    Ext.Initialized = FALSE;
    HOST_CHECK_MSG(Halts == 1, "the running miniport was halted %lu times", Halts);
    HOST_CHECK_MSG(BugCheckDeregistrations == BugCheckRegistrations, "%lu registrations, %lu deregistrations",
                   BugCheckRegistrations, BugCheckDeregistrations);
    BugCheck();
    HOST_CHECK(SendSystemPower(PowerSystemShutdown, PowerActionShutdown) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Shutdowns == 0, "the halted miniport was shut down");

    StartMiniport();
    HOST_CHECK_MSG(BugCheckRegistrations == 2, "the restart registered %lu bug check callbacks in all", BugCheckRegistrations);
    HOST_CHECK(SendSystemPower(PowerSystemShutdown, PowerActionShutdown) == STATUS_SUCCESS);
    HOST_CHECK(Shutdowns == 1);
    HOST_CHECK(LastShutdownAction == NdisShutdownPowerOff);
}

int main(void)
{
    ShutdownOnSystemPowerOff();
    NoShutdownOnSleep();
    ShutdownOnBugCheck();
    HaltEndsShutdown();
    return HOST_CHECK_DONE();
}
