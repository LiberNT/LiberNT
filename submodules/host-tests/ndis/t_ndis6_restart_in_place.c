/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A start sent to a running NDIS 6 adapter halts its miniport before the bus driver takes the new resources
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60driver.c"
#include "drivers/network/ndis/ndis/60adapter.c"
#include "drivers/network/ndis/ndis/60wake.c"
#include <hostrt.h>

#define MINIPORT_CONTEXT ((NDIS_HANDLE)(ULONG_PTR)0x5A5A0000)

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Fdo, LowerDevice;
static LOGICAL_ADAPTER Adapter;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Block;

static ULONG Shutdowns, Halts, Forwards, ForwardsBeforeShutdown;
static ULONG Inits, LiveInits, HaltsAtLowerStart;
static NDIS_HALT_ACTION LastHaltAction;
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
    LiveInits += (Inits != Halts);
    Inits++;
    AdapterExt->MiniportAdapterContext = MINIPORT_CONTEXT;
    AdapterExt->GeneralAttrsValid = TRUE;
    return NDIS_STATUS_SUCCESS;
}

static VOID NTAPI FakeHaltEx(NDIS_HANDLE MiniportAdapterContext, NDIS_HALT_ACTION HaltAction)
{
    (void)MiniportAdapterContext;
    LastHaltAction = HaltAction;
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

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    HOST_CHECK(DeviceObject == &LowerDevice);
    Forwards++;
    if (IoGetNextIrpStackLocation(Irp)->MajorFunction == IRP_MJ_PNP &&
        IoGetNextIrpStackLocation(Irp)->MinorFunction == IRP_MN_START_DEVICE)
    {
        HaltsAtLowerStart = Halts;
    }
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    return IofCallDriver(DeviceObject, Irp);
}

/* The adapter registry holds no keywords, so the restart's InitializeEx is refused */
NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess,
                                       PHANDLE DevInstRegKey)
{
    (void)DeviceObject; (void)DevInstKeyType; (void)DesiredAccess;
    *DevInstRegKey = NULL;
    return STATUS_OBJECT_NAME_NOT_FOUND;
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
    Fdo.DriverObject = &Driver;
    Fdo.DeviceExtension = &Adapter;
    Fdo.Flags = DO_POWER_PAGABLE;

    Shutdowns = Halts = Forwards = ForwardsBeforeShutdown = 0;
    Inits = LiveInits = 0;
    HaltsAtLowerStart = (ULONG)-1;
    LastHaltAction = (NDIS_HALT_ACTION)-1;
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

int main(void)
{
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    Reset();
    StartMiniport();
    HOST_CHECK(Inits == 1 && Halts == 0);

    /* New requirements: the PnP manager starts the running adapter again with another resource set */
    Irp = HostAllocateIrp(2);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_START_DEVICE;
    Stack->DeviceObject = &Fdo;
    (void)Ndis6DispatchPnp(&Fdo, Irp);

    HOST_CHECK_MSG(HaltsAtLowerStart == 1, "the running miniport was halted %ld times before the bus driver took the new resources",
                   (long)HaltsAtLowerStart);
    HOST_CHECK_MSG(LastHaltAction == NdisHaltDeviceStopped, "the miniport was halted with action %d", (int)LastHaltAction);
    HOST_CHECK_MSG(LiveInits == 0, "InitializeEx ran %lu times over a live miniport", LiveInits);
    HOST_CHECK_MSG(Ext.Initialized == (Inits > Halts), "the adapter counts as initialized with %lu inits and %lu halts", Inits, Halts);
    return HOST_CHECK_DONE();
}
