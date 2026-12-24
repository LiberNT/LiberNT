/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The start request of an NDIS 6.30 adapter is pended while its miniport initializes
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * A dispatch routine that returns STATUS_PENDING has marked the request pending and completes it later; one that
 * returns another status has completed the request with that status.
 */

#include "drivers/network/ndis/ndis/60driver.c"
#include "drivers/network/ndis/ndis/60adapter.c"
#include "drivers/network/ndis/ndis/60wake.c"
#include <hostrt.h>

static DEVICE_OBJECT Fdo, LowerDevice;
static LOGICAL_ADAPTER Adapter;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Block;
static CM_RESOURCE_LIST Resources;

static BOOLEAN WithoutMemory;
static NDIS_STATUS InitStatus;
static NTSTATUS LowerStatus, CompletedStatus;
static ULONG Inits, Forwards, Completions, InitsAtCompletion;
static BOOLEAN InitializedAtCompletion, ResourcesAtInit;
static struct { PIO_WORKITEM_ROUTINE_EX Routine; PVOID Context; PVOID Object; BOOLEAN Queued; ULONG Allocated, Freed; } Work;

VOID Ndis6DeregisterPowerSwitches(PNDIS6_ADAPTER_EXT AdapterExt) { (void)AdapterExt; HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL); }
VOID Ndis6RegisterPowerSwitches(PNDIS6_ADAPTER_EXT AdapterExt) { (void)AdapterExt; HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL); }
VOID Ndis6FilterDispatchDevicePnPEvent(PLOGICAL_ADAPTER LogicalAdapter, PNET_DEVICE_PNP_EVENT Event)
{
    (void)LogicalAdapter;
    HOST_CHECK(Event->DevicePnPEvent == NdisDevicePnPEventPowerProfileChanged && *(PULONG)Event->InformationBuffer == NdisPowerProfileAcOnLine);
}
NTSTATUS NTAPI ZwPowerInformation(POWER_INFORMATION_LEVEL Level, PVOID Input, ULONG InputLength, PVOID Output, ULONG OutputLength)
{
    (void)Input; (void)InputLength;
    HOST_CHECK(Level == SystemBatteryState && OutputLength == sizeof(SYSTEM_BATTERY_STATE));
    RtlZeroMemory(Output, OutputLength);
    ((PSYSTEM_BATTERY_STATE)Output)->AcOnLine = TRUE;
    return STATUS_SUCCESS;
}

static NDIS_STATUS NTAPI FakeInitializeEx(NDIS_HANDLE MiniportAdapterHandle, NDIS_HANDLE MiniportDriverContext,
                                          PNDIS_MINIPORT_INIT_PARAMETERS MiniportInitParameters)
{
    (void)MiniportAdapterHandle; (void)MiniportDriverContext; (void)MiniportInitParameters;
    Inits++;
    ResourcesAtInit = (Ext.AllocatedResourcesTranslated == &Resources);
    HOST_CHECK_MSG(Completions == 0, "InitializeEx ran after the start request was complete");
    if (InitStatus == NDIS_STATUS_SUCCESS)
        Ext.GeneralAttrsValid = TRUE;
    return InitStatus;
}

static VOID NTAPI FakeHaltEx(NDIS_HANDLE MiniportAdapterContext, NDIS_HALT_ACTION HaltAction)
{
    (void)MiniportAdapterContext; (void)HaltAction;
}

PIO_WORKITEM NTAPI IoAllocateWorkItem(PDEVICE_OBJECT DeviceObject)
{
    if (WithoutMemory)
        return NULL;
    Work.Allocated++;
    Work.Object = DeviceObject;
    return (PIO_WORKITEM)&Work;
}

VOID NTAPI IoQueueWorkItemEx(PIO_WORKITEM WorkItem, PIO_WORKITEM_ROUTINE_EX Routine, WORK_QUEUE_TYPE Queue, PVOID Context)
{
    (void)Queue;
    HOST_CHECK(WorkItem == (PIO_WORKITEM)&Work && !Work.Queued);
    Work.Routine = Routine;
    Work.Context = Context;
    Work.Queued = TRUE;
}

VOID NTAPI IoFreeWorkItem(PIO_WORKITEM WorkItem)
{
    HOST_CHECK(WorkItem == (PIO_WORKITEM)&Work && !Work.Queued);
    Work.Freed++;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR Boost)
{
    (void)Boost;
    Completions++;
    CompletedStatus = Irp->IoStatus.Status;
    InitsAtCompletion = Inits;
    InitializedAtCompletion = Ext.Initialized;
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    (void)Irp;
    HOST_CHECK(DeviceObject == &LowerDevice);
    HOST_CHECK_MSG(Inits == 0, "InitializeEx ran before the bus driver started the device");
    Forwards++;
    return LowerStatus;
}

/* The bus is not asked for its capabilities, so nothing is armed */
PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG MajorFunction, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER StartingOffset, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    (void)MajorFunction; (void)Buffer; (void)Length; (void)StartingOffset; (void)Event; (void)IoStatusBlock;
    HOST_CHECK(DeviceObject == &LowerDevice);
    return NULL;
}

/* The driver key holds the mandatory keywords, each the DWORD 6 */
NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess,
                                       PHANDLE DevInstRegKey)
{
    (void)DeviceObject; (void)DevInstKeyType; (void)DesiredAccess;
    *DevInstRegKey = (HANDLE)(ULONG_PTR)0x10;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE KeyHandle, PUNICODE_STRING ValueName, KEY_VALUE_INFORMATION_CLASS InformationClass,
                               PVOID Buffer, ULONG Length, PULONG ResultLength)
{
    PKEY_VALUE_PARTIAL_INFORMATION Information = Buffer;
    ULONG Value = 6;

    (void)KeyHandle; (void)ValueName; (void)Length;
    HOST_CHECK(InformationClass == KeyValuePartialInformation);
    Information->Type = REG_DWORD;
    Information->DataLength = sizeof(Value);
    RtlCopyMemory(Information->Data, &Value, sizeof(Value));
    *ResultLength = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + sizeof(Value);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { (void)Handle; return STATUS_SUCCESS; }

/* The stack above the miniport is empty */
VOID MiniStopHangTimer(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
VOID Ndis6UnbindAllProtocolsFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
VOID ndisUnbindProtocolsFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
VOID Ndis6BindAllProtocolsToAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
NDIS_STATUS Ndis6AttachFiltersToAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; return NDIS_STATUS_SUCCESS; }
VOID Ndis6DetachFiltersFromAdapter(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
NDIS_STATUS Ndis6PauseProtocolBindings(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; return NDIS_STATUS_SUCCESS; }
VOID Ndis6RestartProtocolBindings(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; }
NDIS_STATUS Ndis6PauseFilterModules(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; return NDIS_STATUS_SUCCESS; }
NDIS_STATUS Ndis6RestartFilterModules(PLOGICAL_ADAPTER LogicalAdapter) { (void)LogicalAdapter; return NDIS_STATUS_SUCCESS; }
VOID Ndis6FreePorts(PNDIS6_ADAPTER_EXT AdapterExt) { (void)AdapterExt; }
VOID ndisQueueProtocolBinding(VOID) { }

static VOID Start(const char *Name, UCHAR Minor, NTSTATUS Expected, BOOLEAN Pends, ULONG ExpectedInits)
{
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(&Fdo, sizeof(Fdo));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Ext, sizeof(Ext));
    RtlZeroMemory(&Block, sizeof(Block));
    RtlZeroMemory(&Work, sizeof(Work));
    Block.Characteristics.MajorNdisVersion = 6;
    Block.Characteristics.MinorNdisVersion = Minor;
    Block.Characteristics.InitializeHandlerEx = FakeInitializeEx;
    Block.Characteristics.HaltHandlerEx = FakeHaltEx;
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
    Fdo.DeviceExtension = &Adapter;
    Inits = Forwards = Completions = InitsAtCompletion = 0;
    InitializedAtCompletion = ResourcesAtInit = FALSE;
    CompletedStatus = STATUS_PENDING;

    Irp = HostAllocateIrp(2);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = IRP_MJ_PNP;
    Stack->MinorFunction = IRP_MN_START_DEVICE;
    Stack->DeviceObject = &Fdo;
    Stack->Parameters.StartDevice.AllocatedResources = &Resources;
    Stack->Parameters.StartDevice.AllocatedResourcesTranslated = &Resources;

    Status = Ndis6DispatchPnp(&Fdo, Irp);
    HOST_CHECK_MSG(Forwards == 1, "%s: the bus driver got %lu starts", Name, Forwards);
    if (Pends)
    {
        HOST_CHECK_MSG(Status == STATUS_PENDING, "%s: the start returned 0x%08lx", Name, (ULONG)Status);
        HOST_CHECK_MSG((Stack->Control & SL_PENDING_RETURNED) != 0, "%s: the request is not marked pending", Name);
        HOST_CHECK_MSG(Inits == 0, "%s: InitializeEx ran in the thread of the PnP manager", Name);
        HOST_CHECK_MSG(Completions == 0, "%s: the pending request is complete", Name);
        HOST_CHECK_MSG(Work.Queued && Work.Object == &Fdo, "%s: no work item holds the device", Name);
        if (Work.Queued)
        {
            Work.Queued = FALSE;
            Work.Routine(&Fdo, Work.Context, (PIO_WORKITEM)&Work);
        }
    }
    else
    {
        HOST_CHECK_MSG(Status == Expected, "%s: the start returned 0x%08lx", Name, (ULONG)Status);
        HOST_CHECK_MSG((Stack->Control & SL_PENDING_RETURNED) == 0, "%s: the complete request is marked pending", Name);
        HOST_CHECK_MSG(!Work.Queued, "%s: a work item was queued", Name);
    }

    HOST_CHECK_MSG(Completions == 1, "%s: the request completed %lu times", Name, Completions);
    HOST_CHECK_MSG(CompletedStatus == Expected, "%s: the request completed with 0x%08lx", Name, (ULONG)CompletedStatus);
    HOST_CHECK_MSG(Inits == ExpectedInits && InitsAtCompletion == ExpectedInits, "%s: InitializeEx ran %lu times", Name, Inits);
    HOST_CHECK_MSG(ResourcesAtInit == (ExpectedInits != 0), "%s: InitializeEx ran without its resources", Name);
    HOST_CHECK_MSG(Ext.Initialized == NT_SUCCESS(Expected) && InitializedAtCompletion == NT_SUCCESS(Expected),
                   "%s: the adapter is initialized: %u", Name, Ext.Initialized);
    HOST_CHECK_MSG(Work.Freed == Work.Allocated, "%s: %lu work items allocated, %lu freed", Name, Work.Allocated, Work.Freed);
    free(Irp);
}

int main(void)
{
    HostIrql = PASSIVE_LEVEL;
    LowerStatus = STATUS_SUCCESS;
    InitStatus = NDIS_STATUS_SUCCESS;
    Start("NDIS 6.30", 30, STATUS_SUCCESS, TRUE, 1);
    Start("NDIS 6.89", 89, STATUS_SUCCESS, TRUE, 1);
    Start("NDIS 6.20", 20, STATUS_SUCCESS, FALSE, 1);

    InitStatus = NDIS_STATUS_FAILURE;
    Start("failed InitializeEx", 30, STATUS_UNSUCCESSFUL, TRUE, 1);
    Start("failed InitializeEx on NDIS 6.20", 20, STATUS_UNSUCCESSFUL, FALSE, 1);

    InitStatus = NDIS_STATUS_SUCCESS;
    WithoutMemory = TRUE;
    Start("no memory", 30, STATUS_INSUFFICIENT_RESOURCES, FALSE, 0);
    WithoutMemory = FALSE;

    LowerStatus = STATUS_DEVICE_CONFIGURATION_ERROR;
    Start("failed bus start", 30, STATUS_DEVICE_CONFIGURATION_ERROR, FALSE, 0);
    return HOST_CHECK_DONE();
}
