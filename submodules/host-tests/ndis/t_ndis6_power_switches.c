/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The power switches of an NDIS 6 adapter: which exist, what they answer, what they change
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60wake.c"
#include "drivers/network/ndis/ndis/60wmi.c"
#include "drivers/wmi/wmilib.c"
#include <hostrt.h>

#define NEVER NdisDeviceStateUnspecified
#define D3 NdisDeviceStateD3
#define NONE 2

static DEVICE_OBJECT Fdo, Pdo, LowerDevice;
static LOGICAL_ADAPTER Adapter;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Block;
static ULONG Stored, Writes, Requests, Added, Removed, Completed, Registered, Deregistered, MutexDepth;
static NTSTATUS WriteStatus, CompletedStatus;
static ULONG_PTR CompletedBytes;
static PREQUEST_POWER_COMPLETE RequestDone;

BOOLEAN Ndis6ReadAdapterKeyword(HANDLE DriverKey, PCWSTR Name, PULONG Value) { (void)DriverKey; (void)Name; *Value = Stored; return TRUE; }
NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG KeyType, ACCESS_MASK Access, PHANDLE Key)
{
    (void)Access;
    HOST_CHECK(DeviceObject == &Pdo && KeyType == PLUGPLAY_REGKEY_DRIVER);
    *Key = (HANDLE)(ULONG_PTR)4;
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwClose(HANDLE Handle) { HOST_CHECK(Handle == (HANDLE)(ULONG_PTR)4); return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwSetValueKey(HANDLE Key, PUNICODE_STRING Name, ULONG Index, ULONG Type, PVOID Data, ULONG Size)
{
    static const WCHAR Expected[] = L"PnPCapabilities";

    HOST_CHECK(Key == (HANDLE)(ULONG_PTR)4 && Index == 0 && Type == REG_DWORD && Size == sizeof(ULONG));
    HOST_CHECK(Name->Length == sizeof(Expected) - sizeof(WCHAR) && !memcmp(Name->Buffer, Expected, Name->Length));
    Writes++;
    if (NT_SUCCESS(WriteStatus))
        Stored = *(PULONG)Data;
    return WriteStatus;
}

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PKEVENT Event, PIO_STATUS_BLOCK Iosb)
{
    PIRP Irp = HostAllocateIrp(2);

    (void)DeviceObject; (void)Buffer; (void)Length; (void)Offset; (void)Event; (void)Iosb;
    IoGetNextIrpStackLocation(Irp)->MajorFunction = (UCHAR)Major;
    return Irp;
}

static SYSTEM_POWER_STATE BusWakes;
NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PDEVICE_CAPABILITIES Capabilities = IoGetNextIrpStackLocation(Irp)->Parameters.DeviceCapabilities.Capabilities;

    HOST_CHECK(DeviceObject == &LowerDevice);
    Capabilities->SystemWake = BusWakes;
    Capabilities->DeviceWake = BusWakes ? PowerDeviceD3 : PowerDeviceUnspecified;
    Capabilities->DeviceState[PowerSystemSleeping3] = PowerDeviceD3;
    free(Irp);
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return IofCallDriver(DeviceObject, Irp); }

NDIS_STATUS Ndis6SetMiniportInformation(PNDIS6_ADAPTER_EXT AdapterExt, NDIS_OID Oid, PVOID Information, ULONG Length)
{
    HOST_CHECK(AdapterExt == &Ext && MutexDepth == 1);
    if (Oid == OID_PM_ADD_WOL_PATTERN)
        Added++;
    else
    {
        HOST_CHECK(Oid == OID_PM_REMOVE_WOL_PATTERN && Length == sizeof(ULONG) && *(PULONG)Information == 1);
        HOST_CHECK_MSG(Ext.WakeRequest == Ndis6WakeIdle, "the pattern went before the wake request");
        Removed++;
    }
    return NDIS_STATUS_SUCCESS;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    (void)PowerState; (void)Context; (void)Irp;
    HOST_CHECK(DeviceObject == &Pdo && MinorFunction == IRP_MN_WAIT_WAKE);
    Requests++;
    RequestDone = CompletionFunction;
    return STATUS_PENDING;
}

/* The request was not delivered yet: the power manager delivers it while the switch waits, and NDIS ends it */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
    if (Object == &Ext.WakePolicyMutex)
    {
        HOST_CHECK_MSG(MutexDepth == 0, "the policy is taken twice");
        MutexDepth++;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Object == &Ext.WakeIdleEvent);
    if (!KeReadStateEvent(&Ext.WakeIdleEvent))
    {
        IO_STATUS_BLOCK Iosb = { .Status = STATUS_CANCELLED };
        POWER_STATE PowerState = { .SystemState = PowerSystemSleeping3 };

        HOST_CHECK(!Ext.WakeWanted);
        RequestDone(&Pdo, IRP_MN_WAIT_WAKE, PowerState, &Ext, &Iosb);
    }
    return STATUS_SUCCESS;
}
LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait) { (void)Wait; HOST_CHECK(Mutex == &Ext.WakePolicyMutex && MutexDepth == 1); MutexDepth--; return 0; }

NTSTATUS NTAPI IoWMIRegistrationControl(PDEVICE_OBJECT DeviceObject, ULONG Action)
{
    HOST_CHECK(DeviceObject == &Fdo && MutexDepth == 0);
    if (Action == WMIREG_ACTION_REGISTER)
        Registered++;
    else
    {
        HOST_CHECK(Action == WMIREG_ACTION_DEREGISTER);
        HOST_CHECK_MSG(Ext.WakeStarted, "the switches outlive the adapter");
        Deregistered++;
    }
    return STATUS_SUCCESS;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    (void)PriorityBoost;
    Completed++;
    CompletedStatus = Irp->IoStatus.Status;
    CompletedBytes = Irp->IoStatus.Information;
}

static NTSTATUS Wmi(UCHAR Minor, PVOID DataPath, PVOID Buffer, ULONG Size, BOOLEAN Expected)
{
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_PENDING;
    BOOLEAN Ours;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack->MajorFunction = IRP_MJ_SYSTEM_CONTROL;
    Stack->MinorFunction = Minor;
    Stack->Parameters.WMI.ProviderId = (ULONG_PTR)&Fdo;
    Stack->Parameters.WMI.DataPath = DataPath;
    Stack->Parameters.WMI.Buffer = Buffer;
    Stack->Parameters.WMI.BufferSize = Size;
    Completed = 0;
    Ours = Ndis6DispatchPowerSwitch(&Ext, &Fdo, Irp, &Status);
    HOST_CHECK_MSG(Ours == Expected, "minor %u taken: %u", Minor, Ours);
    HOST_CHECK_MSG(Completed == Ours, "completed %u times", Completed);
    HOST_CHECK(!Ours || Status == CompletedStatus);
    HOST_CHECK(MutexDepth == 0);
    free(Irp);
    return Status;
}

static BOOLEAN Offered(ULONG Switch)
{
    union { WMIREGINFOW Info; UCHAR Bytes[512]; } Buffer;
    ULONG i;

    if (!Ext.SwitchesRegistered)
        return FALSE;
    HOST_CHECK(Wmi(IRP_MN_REGINFO, (PVOID)(ULONG_PTR)WMIREGISTER, &Buffer, sizeof(Buffer), TRUE) == STATUS_SUCCESS);
    HOST_CHECK(CompletedBytes == Buffer.Info.BufferSize);
    for (i = 0; i < Buffer.Info.GuidCount; i++)
    {
        HOST_CHECK(Buffer.Info.WmiRegGuid[i].InstanceCount == 1 && Buffer.Info.WmiRegGuid[i].Flags == WMIREG_FLAG_INSTANCE_PDO);
        HOST_CHECK(Buffer.Info.WmiRegGuid[i].Pdo == (ULONG_PTR)&Pdo);
        if (IsEqualGUID(&Buffer.Info.WmiRegGuid[i].Guid, &Ndis6SwitchGuids[Switch]))
            return TRUE;
    }
    return FALSE;
}

static ULONG Read(ULONG Switch)
{
    union { WNODE_SINGLE_INSTANCE Node; UCHAR Bytes[128]; } Buffer;

    if (!Offered(Switch))
        return NONE;
    memset(&Buffer, 0xCC, sizeof(Buffer));
    Buffer.Node.WnodeHeader.Flags = WNODE_FLAG_SINGLE_INSTANCE | WNODE_FLAG_STATIC_INSTANCE_NAMES;
    Buffer.Node.InstanceIndex = 0;
    Buffer.Node.DataBlockOffset = 96;
    HOST_CHECK(Wmi(IRP_MN_QUERY_SINGLE_INSTANCE, (PVOID)&Ndis6SwitchGuids[Switch], &Buffer, 97, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Buffer.Node.SizeDataBlock == sizeof(BOOLEAN) && Buffer.Bytes[96] <= 1 && Buffer.Bytes[97] == 0xCC);
    return Buffer.Bytes[96];
}

static NTSTATUS Write(ULONG Switch, BOOLEAN Enable, BOOLEAN Item)
{
    union { WNODE_SINGLE_INSTANCE Node; WNODE_SINGLE_ITEM Item; UCHAR Bytes[128]; } Buffer;

    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Node.WnodeHeader.Flags = WNODE_FLAG_STATIC_INSTANCE_NAMES;
    Buffer.Bytes[96] = Enable;
    if (Item)
    {
        Buffer.Item.ItemId = 1;
        Buffer.Item.DataBlockOffset = 96;
        Buffer.Item.SizeDataItem = sizeof(BOOLEAN);
        return Wmi(IRP_MN_CHANGE_SINGLE_ITEM, (PVOID)&Ndis6SwitchGuids[Switch], &Buffer, 97, TRUE);
    }
    Buffer.Node.DataBlockOffset = 96;
    Buffer.Node.SizeDataBlock = sizeof(BOOLEAN);
    return Wmi(IRP_MN_CHANGE_SINGLE_INSTANCE, (PVOID)&Ndis6SwitchGuids[Switch], &Buffer, 97, TRUE);
}

static VOID Start(VOID)
{
    Ndis6ReadWakePolicy(&Ext);
    Ndis6StartWake(&Ext);
    Ndis6RegisterPowerSwitches(&Ext);
}

static VOID Stop(VOID)
{
    Ndis6DeregisterPowerSwitches(&Ext);
    Ndis6StopWake(&Ext);
    HOST_CHECK(Registered == Deregistered && !Ext.SwitchesRegistered && Ext.WakeRequest == Ndis6WakeIdle);
    HOST_CHECK(Ext.LifecycleRundown.Count == 0);
}

static BOOLEAN Declares = TRUE;

static VOID Load(NDIS_DEVICE_POWER_STATE Magic, NDIS_DEVICE_POWER_STATE Pattern, NDIS_DEVICE_POWER_STATE Link, BOOLEAN NoHalt, SYSTEM_POWER_STATE Bus)
{
    RtlZeroMemory(&Ext, sizeof(Ext));
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    Block.Characteristics.MajorNdisVersion = 6;
    Block.Characteristics.MinorNdisVersion = 30;
    Fdo.DeviceExtension = &Adapter;
    Fdo.StackSize = 2;
    Ext.DriverBlock = &Block;
    Ext.Adapter = &Adapter;
    Adapter.IsNdis6 = TRUE;
    Adapter.Ndis6Context = &Ext;
    Adapter.NdisMiniportBlock.DeviceObject = &Fdo;
    Adapter.NdisMiniportBlock.NextDeviceObject = &LowerDevice;
    Adapter.NdisMiniportBlock.PhysicalDeviceObject = &Pdo;
    Ext.RegistrationAttrs.AttributeFlags = NoHalt ? NDIS_MINIPORT_ATTRIBUTES_NO_HALT_ON_SUSPEND : 0;
    Ext.PmCapabilities.Header.Size = Declares ? sizeof(Ext.PmCapabilities) : 0;
    Ext.PmCapabilities.MinMagicPacketWakeUp = Magic;
    Ext.PmCapabilities.MinPatternWakeUp = Pattern;
    Ext.PmCapabilities.MinLinkChangeWakeUp = Link;
    BusWakes = Bus;
    Stored = Writes = Requests = Added = Removed = Registered = Deregistered = 0;
    WriteStatus = STATUS_SUCCESS;
    ExInitializeRundownProtection(&Ext.LifecycleRundown);
    Ndis6InitializeWake(&Ext);
    Start();
}

/* Measured on Windows 11 with a test miniport: which switches there are and how they stand after a fresh start */
static VOID Shows(const char *Name, ULONG TurnOff, ULONG Wake, ULONG MagicOnly)
{
    HOST_CHECK_MSG(Read(Ndis6SwitchTurnOff) == TurnOff, "%s: turn off %u", Name, Read(Ndis6SwitchTurnOff));
    HOST_CHECK_MSG(Read(Ndis6SwitchWake) == Wake, "%s: wake %u", Name, Read(Ndis6SwitchWake));
    HOST_CHECK_MSG(Read(Ndis6SwitchMagicPacketOnly) == MagicOnly, "%s: magic packet only %u", Name, Read(Ndis6SwitchMagicPacketOnly));
}

static VOID Switches(BOOLEAN Item)
{
    Load(D3, NEVER, NEVER, TRUE, PowerSystemSleeping3);
    HOST_CHECK(Requests == 1 && Added == 1);

    HOST_CHECK(Write(Ndis6SwitchWake, FALSE, Item) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Stored == 0x10, "stored 0x%x", Stored);
    HOST_CHECK(Removed == 1 && Ext.WakeRequest == Ndis6WakeIdle);
    Shows("wake off", NONE, FALSE, FALSE);
    HOST_CHECK(Write(Ndis6SwitchWake, FALSE, Item) == STATUS_SUCCESS && Removed == 1 && Writes == 1);

    HOST_CHECK(Write(Ndis6SwitchWake, TRUE, Item) == STATUS_SUCCESS);
    HOST_CHECK(Stored == 0 && Requests == 2 && Added == 2);
    Shows("wake on again", NONE, TRUE, FALSE);

    HOST_CHECK(Write(Ndis6SwitchMagicPacketOnly, TRUE, Item) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Stored == 0x100, "stored 0x%x", Stored);
    HOST_CHECK(Requests == 2 && Added == 2 && Removed == 1);
    Shows("magic packet only", NONE, TRUE, TRUE);
    Stop();
    Start();
    Shows("magic packet only, after a restart", NONE, TRUE, TRUE);

    WriteStatus = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK(Write(Ndis6SwitchWake, FALSE, Item) == STATUS_INSUFFICIENT_RESOURCES);
    HOST_CHECK(Stored == 0x100 && Removed == 1);
    Shows("nothing changes when it cannot be kept", NONE, TRUE, TRUE);
    Stop();
    HOST_CHECK(Ndis6SetPowerSwitch(&Ext, Ndis6SwitchWake, TRUE) == STATUS_DEVICE_NOT_READY && Requests == 3);
}

static VOID Refusals(VOID)
{
    union { WNODE_SINGLE_INSTANCE Node; WNODE_SINGLE_ITEM Item; WNODE_ALL_DATA All; UCHAR Bytes[128]; } Buffer;
    GUID Other = { 1, 2, 3, { 4 } };

    Load(D3, NEVER, NEVER, TRUE, PowerSystemSleeping3);
    memset(&Buffer, 0, sizeof(Buffer));
    HOST_CHECK(Wmi(IRP_MN_QUERY_ALL_DATA, &Other, &Buffer, sizeof(Buffer), TRUE) == STATUS_WMI_GUID_NOT_FOUND);
    HOST_CHECK(Wmi(IRP_MN_QUERY_ALL_DATA, (PVOID)&Ndis6SwitchGuids[Ndis6SwitchTurnOff], &Buffer, sizeof(Buffer), TRUE) == STATUS_WMI_GUID_NOT_FOUND);
    HOST_CHECK(Wmi(IRP_MN_QUERY_ALL_DATA, (PVOID)&Ndis6SwitchGuids[Ndis6SwitchWake], &Buffer, sizeof(Buffer), TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Buffer.All.InstanceCount == 1 && Buffer.All.OffsetInstanceDataAndLength[0].LengthInstanceData == 1);
    HOST_CHECK(Buffer.Bytes[Buffer.All.OffsetInstanceDataAndLength[0].OffsetInstanceData] == TRUE);

    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Node.WnodeHeader.Flags = WNODE_FLAG_STATIC_INSTANCE_NAMES;
    Buffer.Node.DataBlockOffset = 96;
    HOST_CHECK(Wmi(IRP_MN_QUERY_SINGLE_INSTANCE, (PVOID)&Ndis6SwitchGuids[Ndis6SwitchWake], &Buffer, 96, TRUE) == STATUS_SUCCESS);
    HOST_CHECK((Buffer.Node.WnodeHeader.Flags & WNODE_FLAG_TOO_SMALL) && ((PWNODE_TOO_SMALL)&Buffer)->SizeNeeded == 97);
    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Node.WnodeHeader.Flags = WNODE_FLAG_STATIC_INSTANCE_NAMES;
    Buffer.Node.DataBlockOffset = 96;
    HOST_CHECK(Wmi(IRP_MN_CHANGE_SINGLE_INSTANCE, (PVOID)&Ndis6SwitchGuids[Ndis6SwitchWake], &Buffer, 97, TRUE) == STATUS_INVALID_PARAMETER);

    memset(&Buffer, 0, sizeof(Buffer));
    Buffer.Item.WnodeHeader.Flags = WNODE_FLAG_STATIC_INSTANCE_NAMES;
    Buffer.Item.DataBlockOffset = 96;
    Buffer.Item.SizeDataItem = 1;
    Buffer.Item.ItemId = 2;
    HOST_CHECK(Wmi(IRP_MN_CHANGE_SINGLE_ITEM, (PVOID)&Ndis6SwitchGuids[Ndis6SwitchWake], &Buffer, 97, TRUE) == STATUS_WMI_ITEMID_NOT_FOUND);
    HOST_CHECK(Writes == 0);

    Wmi(IRP_MN_REGINFO_EX + 1, NULL, NULL, 0, FALSE);
    Stop();
}

/* Measured on Windows 11: an adapter that must not be turned off does not wake either from its next start on, but does until then */
static VOID TurnOffSwitch(BOOLEAN Item)
{
    Load(D3, NEVER, NEVER, FALSE, PowerSystemSleeping3);
    HOST_CHECK(Write(Ndis6SwitchTurnOff, FALSE, Item) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Stored == 0x18, "stored 0x%x", Stored);
    HOST_CHECK(Removed == 0 && Requests == 1);
    Shows("stays on", FALSE, TRUE, FALSE);
    HOST_CHECK(Write(Ndis6SwitchWake, FALSE, Item) == STATUS_SUCCESS && Stored == 0x18 && Removed == 1);
    Shows("stays on, wake off", FALSE, FALSE, FALSE);
    Stop();
    Start();
    Shows("stays on, wake off, after a restart", FALSE, FALSE, FALSE);
    HOST_CHECK(Write(Ndis6SwitchWake, TRUE, Item) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Stored == 0x8, "stored 0x%x", Stored);
    Shows("stays on, wake on", FALSE, TRUE, FALSE);
    HOST_CHECK(Write(Ndis6SwitchMagicPacketOnly, TRUE, Item) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Stored == 0x108, "stored 0x%x", Stored);
    Shows("stays on, magic packet only", FALSE, TRUE, TRUE);
    HOST_CHECK(Write(Ndis6SwitchTurnOff, TRUE, Item) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Stored == 0x100, "stored 0x%x", Stored);
    Shows("turned off again", TRUE, TRUE, TRUE);
    Stop();

    Load(D3, NEVER, NEVER, FALSE, PowerSystemSleeping3);
    HOST_CHECK(Write(Ndis6SwitchWake, FALSE, Item) == STATUS_SUCCESS && Stored == 0x10);
    HOST_CHECK(Write(Ndis6SwitchTurnOff, FALSE, Item) == STATUS_SUCCESS && Stored == 0x18);
    HOST_CHECK(Write(Ndis6SwitchTurnOff, TRUE, Item) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Stored == 0x10, "stored 0x%x", Stored);
    Shows("turned off again, wake was off", TRUE, FALSE, FALSE);
    Stop();
    Start();
    Shows("turned off again, wake was off, after a restart", TRUE, FALSE, FALSE);
    Stop();

    Load(NEVER, NEVER, NEVER, FALSE, PowerSystemUnspecified);
    HOST_CHECK(Write(Ndis6SwitchTurnOff, FALSE, Item) == STATUS_SUCCESS && Stored == 0x18);
    HOST_CHECK(Write(Ndis6SwitchTurnOff, TRUE, Item) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Stored == 0, "cannot wake: stored 0x%x", Stored);
    Stop();
}

int main(void)
{
    Load(D3, NEVER, NEVER, TRUE, PowerSystemSleeping3);
    Shows("magic packet", NONE, TRUE, FALSE);
    Stop();
    Load(NEVER, D3, NEVER, TRUE, PowerSystemSleeping3);
    Shows("pattern", NONE, TRUE, NONE);
    HOST_CHECK(Added == 0 && Requests == 1);
    Stop();
    Load(D3, NEVER, NEVER, FALSE, PowerSystemSleeping3);
    Shows("may be halted", TRUE, TRUE, FALSE);
    Stop();
    Load(D3, NEVER, NEVER, TRUE, PowerSystemUnspecified);
    Shows("the bus never wakes", NONE, NONE, NONE);
    HOST_CHECK(Registered == 0 && Requests == 0);
    Wmi(IRP_MN_REGINFO, NULL, NULL, 0, FALSE);
    Stop();

    Declares = FALSE;
    Load(NEVER, NEVER, NEVER, TRUE, PowerSystemSleeping3);
    Shows("no power management", NONE, NONE, NONE);
    Stop();
    Declares = TRUE;

    Load(NEVER, NEVER, D3, TRUE, PowerSystemSleeping3);
    Shows("link change", NONE, FALSE, NONE);
    HOST_CHECK(Requests == 0);
    HOST_CHECK(Write(Ndis6SwitchWake, TRUE, FALSE) == STATUS_SUCCESS);
    Shows("link change, switched on", NONE, TRUE, NONE);
    HOST_CHECK(Requests == 1 && Added == 0 && Stored == 0);
    HOST_CHECK(Write(Ndis6SwitchWake, FALSE, FALSE) == STATUS_SUCCESS);
    Shows("link change, switched off", NONE, FALSE, NONE);
    HOST_CHECK(Removed == 0 && Ext.WakeRequest == Ndis6WakeIdle);
    Stop();

    Switches(FALSE);
    Switches(TRUE);
    TurnOffSwitch(FALSE);
    TurnOffSwitch(TRUE);
    Refusals();
    return HOST_CHECK_DONE();
}
