/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     NDIS chooses the sleep state of an adapter and arms it to wake the system like Windows 11
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/ndis/ndis/60wake.c"
#include <hostrt.h>

#define ABSENT 0xFFFFFFFF
#define NEVER NdisDeviceStateUnspecified
#define References (Ext.LifecycleRundown.Count / 2)

static DEVICE_OBJECT Fdo, Pdo, LowerDevice;
static LOGICAL_ADAPTER Adapter;
static NDIS6_ADAPTER_EXT Ext;
static NDIS6_DRIVER_BLOCK Block;
static ULONG WakeUps, SentWakeUp;

static DEVICE_CAPABILITIES BusCapabilities;
static ULONG PnPCapabilities;

static ULONG Requests, Patterns, Parameters, LowerCalls, Completions;
static NTSTATUS RequestStatus, CompletedWith;
static SYSTEM_POWER_STATE RequestedState;
static PREQUEST_POWER_COMPLETE RequestDone;
static PVOID RequestContext;
static NDIS_PM_PARAMETERS SentParameters;
static NDIS_PM_WOL_PATTERN SentPattern;
static PIRP WakeIrp;

/* What another processor does while StopWake waits, and what the bus does with a cancel */
static BOOLEAN DeliverInWait, CompleteInWait, BusCompletesInCancel;


BOOLEAN Ndis6ReadAdapterKeyword(HANDLE DriverKey, PCWSTR Name, PULONG Value)
{
    (void)DriverKey; (void)Name;
    if (PnPCapabilities == ABSENT)
        return FALSE;
    *Value = PnPCapabilities;
    return TRUE;
}

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG KeyType, ACCESS_MASK Access, PHANDLE Key)
{
    (void)Access;
    HOST_CHECK(DeviceObject == &Pdo && KeyType == PLUGPLAY_REGKEY_DRIVER);
    *Key = (HANDLE)(ULONG_PTR)4;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { HOST_CHECK(Handle == (HANDLE)(ULONG_PTR)4); return STATUS_SUCCESS; }

PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG Major, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PKEVENT Event, PIO_STATUS_BLOCK Iosb)
{
    (void)Buffer; (void)Length; (void)Offset; (void)Event; (void)Iosb;
    PIRP Irp = HostAllocateIrp(2);

    HOST_CHECK(Major == IRP_MJ_PNP && DeviceObject == &LowerDevice);
    IoGetNextIrpStackLocation(Irp)->MajorFunction = (UCHAR)Major;
    return Irp;
}

NDIS_STATUS Ndis6SetMiniportInformation(PNDIS6_ADAPTER_EXT AdapterExt, NDIS_OID Oid, PVOID Information, ULONG Length)
{
    HOST_CHECK(AdapterExt == &Ext && KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Oid == OID_PM_ADD_WOL_PATTERN)
    {
        HOST_CHECK(Length == sizeof(SentPattern));
        RtlCopyMemory(&SentPattern, Information, sizeof(SentPattern));
        HOST_CHECK(Requests == 0);
        Patterns++;
    }
    else if (Oid == OID_PNP_ENABLE_WAKE_UP)
    {
        HOST_CHECK(Length == sizeof(SentWakeUp));
        SentWakeUp = *(PULONG)Information;
        WakeUps++;
    }
    else
    {
        HOST_CHECK(Oid == OID_PM_PARAMETERS && Length <= sizeof(SentParameters));
        RtlZeroMemory(&SentParameters, sizeof(SentParameters));
        RtlCopyMemory(&SentParameters, Information, Length);
        HOST_CHECK(SentParameters.Header.Size == Length);
        Parameters++;
    }
    return NDIS_STATUS_SUCCESS;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT DeviceObject, UCHAR MinorFunction, POWER_STATE PowerState,
                                 PREQUEST_POWER_COMPLETE CompletionFunction, PVOID Context, PIRP *Irp)
{
    HOST_CHECK(DeviceObject == &Pdo && MinorFunction == IRP_MN_WAIT_WAKE && Irp == NULL);
    Requests++;
    RequestedState = PowerState.SystemState;
    RequestDone = CompletionFunction;
    RequestContext = Context;
    return RequestStatus;
}

/* The power manager hears of the end of the request and frees it */
static VOID Finish(NTSTATUS Status)
{
    IO_STATUS_BLOCK Iosb = { 0 };
    POWER_STATE PowerState;
    KIRQL Irql = HostIrql;

    Iosb.Status = CompletedWith = Status;
    Completions++;
    PowerState.SystemState = RequestedState;
    HostIrql = DISPATCH_LEVEL;
    RequestDone(&Pdo, IRP_MN_WAIT_WAKE, PowerState, RequestContext, &Iosb);
    HostIrql = Irql;
    free(WakeIrp);
    WakeIrp = NULL;
}

static VOID BusCompletes(NTSTATUS Status)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(WakeIrp);

    HOST_CHECK(Next->CompletionRoutine != NULL);
    WakeIrp->IoStatus.Status = Status;
    if (Next->CompletionRoutine(&Fdo, WakeIrp, Next->Context) != STATUS_MORE_PROCESSING_REQUIRED)
        Finish(Status);
}

NTSTATUS FASTCALL IofCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    PIO_STACK_LOCATION Next = IoGetNextIrpStackLocation(Irp);

    HOST_CHECK(DeviceObject == &LowerDevice);
    if (Next->MajorFunction == IRP_MJ_PNP)
    {
        HOST_CHECK(Next->MinorFunction == IRP_MN_QUERY_CAPABILITIES && Irp->IoStatus.Status == STATUS_NOT_SUPPORTED);
        HOST_CHECK(Next->Parameters.DeviceCapabilities.Capabilities->Version == 1);
        *Next->Parameters.DeviceCapabilities.Capabilities = BusCapabilities;
        free(Irp);
        return STATUS_SUCCESS;
    }
    LowerCalls++;
    return STATUS_PENDING;
}
NTSTATUS NTAPI PoCallDriver(PDEVICE_OBJECT DeviceObject, PIRP Irp) { return IofCallDriver(DeviceObject, Irp); }

BOOLEAN NTAPI IoCancelIrp(PIRP Irp)
{
    HOST_CHECK(Irp == WakeIrp && KeGetCurrentIrql() == PASSIVE_LEVEL);
    Irp->Cancel = TRUE;
    if (BusCompletesInCancel)
        BusCompletes(STATUS_CANCELLED);
    HOST_CHECK_MSG(WakeIrp == Irp, "the request was freed while it is being cancelled");
    return BusCompletesInCancel;
}

VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR PriorityBoost)
{
    (void)PriorityBoost;
    HOST_CHECK(Irp == WakeIrp);
    Finish(Irp->IoStatus.Status);
}

static NTSTATUS Deliver(VOID)
{
    PIO_STACK_LOCATION Stack;

    WakeIrp = HostAllocateIrp(2);
    Stack = IoGetCurrentIrpStackLocation(WakeIrp);
    Stack->MajorFunction = IRP_MJ_POWER;
    Stack->MinorFunction = IRP_MN_WAIT_WAKE;
    Stack->Parameters.WaitWake.PowerState = RequestedState;
    return Ndis6DispatchWaitWake(&Ext, WakeIrp);
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    (void)Reason; (void)Mode; (void)Alertable;
    HOST_CHECK(Timeout == NULL);
    if (Object == &Ext.WakePolicyMutex)
    {
        HOST_CHECK(KeReadStateMutex(&Ext.WakePolicyMutex) == 1);
        Ext.WakePolicyMutex.Header.SignalState = 0;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Object == &Ext.WakeIdleEvent);
    if (DeliverInWait)
        HOST_CHECK(Deliver() == STATUS_CANCELLED);
    if (CompleteInWait)
        BusCompletes(STATUS_CANCELLED);
    HOST_CHECK_MSG(KeReadStateEvent(&Ext.WakeIdleEvent) != 0, "the wait would never end");
    return STATUS_SUCCESS;
}

typedef struct _WAKE_CASE
{
    const char *Name;
    NDIS_DEVICE_POWER_STATE Magic, Pattern, Link;
    SYSTEM_POWER_STATE SystemWake;
    DEVICE_POWER_STATE DeviceWake, SleepState;
    ULONG PnPCapabilities;
    BOOLEAN Enabled;
    DEVICE_POWER_STATE Expected;
    BOOLEAN Accepted;
    ULONG Patterns;
} WAKE_CASE;

static VOID Load(const WAKE_CASE *Case)
{
    static NDIS_PM_CAPABILITIES Pm;
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Ext, sizeof(Ext));
    RtlZeroMemory(&Block, sizeof(Block));
    Block.Characteristics.MajorNdisVersion = 6;
    Block.Characteristics.MinorNdisVersion = 30;
    Ext.DriverBlock = &Block;
    Ext.Adapter = &Adapter;
    Adapter.IsNdis6 = TRUE;
    Adapter.Ndis6Context = &Ext;
    Adapter.NdisMiniportBlock.NextDeviceObject = &LowerDevice;
    Adapter.NdisMiniportBlock.PhysicalDeviceObject = &Pdo;
    Requests = Patterns = Parameters = WakeUps = LowerCalls = Completions = 0;
    RequestStatus = STATUS_PENDING;
    DeliverInWait = CompleteInWait = BusCompletesInCancel = FALSE;
    WakeIrp = NULL;
    HostIrql = PASSIVE_LEVEL;

    RtlZeroMemory(&BusCapabilities, sizeof(BusCapabilities));
    BusCapabilities.SystemWake = Case->SystemWake;
    BusCapabilities.DeviceWake = Case->DeviceWake;
    BusCapabilities.DeviceState[PowerSystemWorking] = PowerDeviceD0;
    BusCapabilities.DeviceState[PowerSystemSleeping3] = Case->SleepState;
    BusCapabilities.DeviceState[PowerSystemHibernate] = PowerDeviceD3;
    PnPCapabilities = Case->PnPCapabilities;

    RtlZeroMemory(&Pm, sizeof(Pm));
    Pm.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Pm.Header.Revision = NDIS_PM_CAPABILITIES_REVISION_2;
    Pm.Header.Size = NDIS_SIZEOF_NDIS_PM_CAPABILITIES_REVISION_2;
    Pm.MinMagicPacketWakeUp = Case->Magic;
    Pm.MinPatternWakeUp = Case->Pattern;
    Pm.MinLinkChangeWakeUp = Case->Link;
    RtlZeroMemory(&General, sizeof(General));
    General.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2;
    General.PowerManagementCapabilitiesEx = &Pm;

    ExInitializeRundownProtection(&Ext.LifecycleRundown);
    Ndis6InitializeWake(&Ext);
    Ndis6KeepPowerCapabilities(&Ext, &General);
    HOST_CHECK(General.PowerManagementCapabilitiesEx == &Ext.PmCapabilities && !memcmp(&Ext.PmCapabilities, &Pm, sizeof(Pm)));
    Ndis6ReadWakePolicy(&Ext);
}

#define S1 PowerSystemSleeping1
#define S3 PowerSystemSleeping3
#define S4 PowerSystemHibernate
#define NO PowerSystemUnspecified
#define D(n) ((DEVICE_POWER_STATE)(PowerDeviceD0 + (n)))
#define N(n) ((NDIS_DEVICE_POWER_STATE)(NdisDeviceStateD0 + (n)))
#define X PowerDeviceUnspecified

/* Measured on Windows 11 with a test miniport and a filter that answers for the bus */
static const WAKE_CASE Cases[] =
{
    { "no wake signal in the firmware", N(3), NEVER, NEVER, NO, X, D(3), ABSENT, FALSE, D(3), TRUE, 0 },
    { "magic packet, fresh install", N(3), NEVER, NEVER, S3, D(3), D(3), ABSENT, TRUE, D(3), TRUE, NDIS_PM_WOL_MAGIC_PACKET_ENABLED },
    { "magic packet, 0", N(3), NEVER, NEVER, S3, D(3), D(3), 0, TRUE, D(3), TRUE, NDIS_PM_WOL_MAGIC_PACKET_ENABLED },
    { "magic packet only", N(3), NEVER, NEVER, S3, D(3), D(3), 0x100, TRUE, D(3), TRUE, NDIS_PM_WOL_MAGIC_PACKET_ENABLED },
    { "wake switched off", N(3), NEVER, NEVER, S3, D(3), D(3), 0x10, FALSE, D(3), TRUE, 0 },
    { "every way to wake", N(3), N(3), N(3), S3, D(3), D(3), 0, TRUE, D(3), TRUE, NDIS_PM_WOL_MAGIC_PACKET_ENABLED },
    { "link change alone", NEVER, NEVER, N(3), S3, D(3), D(3), 0, FALSE, D(3), TRUE, 0 },
    { "driver never", NEVER, NEVER, NEVER, S3, D(3), D(3), ABSENT, FALSE, D(3), TRUE, 0 },
    { "D2 allowed, wakes from D3", N(3), NEVER, NEVER, S3, D(3), D(2), 0, TRUE, D(3), TRUE, NDIS_PM_WOL_MAGIC_PACKET_ENABLED },
    { "driver wakes from D2, bus from D3", N(2), NEVER, NEVER, S3, D(3), D(3), 0, TRUE, D(3), FALSE, 0 },
    { "driver wakes from D1, bus from D3", N(1), NEVER, NEVER, S3, D(3), D(3), 0, TRUE, D(3), FALSE, 0 },
    { "bus wakes from S1 at the deepest", N(3), NEVER, NEVER, S1, D(3), D(3), 0, TRUE, D(3), FALSE, 0 },
    { "bus wakes from S4 too", N(3), NEVER, NEVER, S4, D(3), D(3), 0, TRUE, D(3), TRUE, NDIS_PM_WOL_MAGIC_PACKET_ENABLED },
    { "bus wakes from D1", N(3), NEVER, NEVER, S3, D(1), D(1), 0, TRUE, D(1), TRUE, NDIS_PM_WOL_MAGIC_PACKET_ENABLED },
    { "bus wakes from D2, S3 needs D3", N(3), NEVER, NEVER, S3, D(2), D(3), 0, TRUE, D(3), FALSE, 0 },
};

static VOID Choose(const WAKE_CASE *Case)
{
    DEVICE_POWER_STATE State = PowerDeviceUnspecified;
    BOOLEAN Accepted;

    Load(Case);
    HOST_CHECK_MSG(Ext.WakeEnabled == Case->Enabled, "%s: wake %u", Case->Name, Ext.WakeEnabled);
    Accepted = Ndis6ChooseDeviceState(&Ext, PowerSystemSleeping3, &State);
    HOST_CHECK_MSG(Accepted == Case->Accepted && State == Case->Expected, "%s: %s D%d", Case->Name, Accepted ? "accepted" : "refused", State - PowerDeviceD0);
    HOST_CHECK(Ndis6ChooseDeviceState(&Ext, PowerSystemWorking, &State) && State == PowerDeviceD0);
    if (Accepted)
    {
        Ndis6SetWakeParameters(&Ext);
        HOST_CHECK(Parameters == 1);
        HOST_CHECK(SentParameters.Header.Type == NDIS_OBJECT_TYPE_DEFAULT && SentParameters.Header.Revision == 2 && SentParameters.Header.Size == 20);
        HOST_CHECK_MSG(SentParameters.EnabledWoLPacketPatterns == Case->Patterns, "%s: patterns 0x%x", Case->Name, SentParameters.EnabledWoLPacketPatterns);
        HOST_CHECK(SentParameters.EnabledProtocolOffloads == 0 && SentParameters.WakeUpFlags == 0 && SentParameters.MediaSpecificWakeUpEvents == 0);
    }
    Ndis6StartWake(&Ext);
    HOST_CHECK_MSG(Requests == Case->Enabled, "%s: %u wake requests", Case->Name, Requests);
    HOST_CHECK_MSG(Patterns == (Case->Enabled && Case->Magic != NEVER), "%s: %u patterns", Case->Name, Patterns);
    if (Requests)
    {
        HOST_CHECK(RequestedState == Case->SystemWake);
        HOST_CHECK(Deliver() == STATUS_PENDING);
        CompleteInWait = TRUE;
    }
    Ndis6StopWake(&Ext);
    HOST_CHECK(References == 0 && Ext.WakeRequest == Ndis6WakeIdle);
}

/* The capabilities of NDIS 5: Windows 11 follows those of an NDIS 6.0 miniport and ignores those of an NDIS 6.30 miniport.
 * A miniport without any it can use is halted for the sleep. */
static VOID OldCapabilities(UCHAR Minor, BOOLEAN Given, ULONG Allowed)
{
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General;
    NDIS_PNP_CAPABILITIES Old;
    DEVICE_POWER_STATE State = PowerDeviceUnspecified;
    BOOLEAN Used = Given && Minor < 20;
    BOOLEAN Wakes = Used && !(Allowed & 0x10);

    Load(&Cases[1]);
    Block.Characteristics.MinorNdisVersion = Minor;
    PnPCapabilities = Allowed;
    RtlZeroMemory(&Old, sizeof(Old));
    Old.WakeUpCapabilities.MinMagicPacketWakeUp = NdisDeviceStateD3;
    RtlZeroMemory(&General, sizeof(General));
    General.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_1;
    General.PowerManagementCapabilities = Given ? &Old : NULL;
    Ndis6KeepPowerCapabilities(&Ext, &General);
    Ndis6ReadWakePolicy(&Ext);

    HOST_CHECK_MSG(Ndis6StopsForSleep(&Ext) == !Used, "NDIS 6.%u, given %u: halted %u", Minor, Given, Ndis6StopsForSleep(&Ext));
    HOST_CHECK_MSG(Ext.WakeEnabled == Wakes, "NDIS 6.%u, given %u: wake %u", Minor, Given, Ext.WakeEnabled);
    HOST_CHECK(Ndis6ChooseDeviceState(&Ext, PowerSystemSleeping3, &State) && State == PowerDeviceD3);
    Ndis6StartWake(&Ext);
    HOST_CHECK(Requests == Wakes && Patterns == 0);
    Ndis6SetWakeParameters(&Ext);
    HOST_CHECK(Parameters == 0 && WakeUps == Used);
    if (Used)
        HOST_CHECK_MSG(SentWakeUp == (Wakes ? NDIS_PNP_WAKE_UP_MAGIC_PACKET : 0), "wake-up 0x%x", SentWakeUp);
    if (Requests)
        DeliverInWait = TRUE;
    Ndis6StopWake(&Ext);
    HOST_CHECK(References == 0 && Ext.WakeRequest == Ndis6WakeIdle);
}

static VOID Armed(BOOLEAN Delivered)
{
    Load(&Cases[1]);
    Ndis6StartWake(&Ext);
    HOST_CHECK(Requests == 1 && References == 1 && Patterns == 1);
    if (Delivered)
    {
        HOST_CHECK(Deliver() == STATUS_PENDING);
        HOST_CHECK(LowerCalls == 1 && (IoGetCurrentIrpStackLocation(WakeIrp)->Control & SL_PENDING_RETURNED));
    }
}

static VOID Stopped(ULONG ExpectedCompletions, ULONG ExpectedLowerCalls)
{
    HOST_CHECK(References == 0 && WakeIrp == NULL && Ext.WakeIrp == NULL);
    HOST_CHECK(Ext.WakeRequest == Ndis6WakeIdle && KeReadStateEvent(&Ext.WakeIdleEvent));
    HOST_CHECK_MSG(Completions == ExpectedCompletions, "completed %u times", Completions);
    HOST_CHECK_MSG(LowerCalls == ExpectedLowerCalls, "went to the bus %u times", LowerCalls);
    HOST_CHECK(CompletedWith == STATUS_CANCELLED);
    Ndis6RequestWake(&Ext);
    HOST_CHECK_MSG(References == 0 && Ext.WakeRequest == Ndis6WakeIdle, "a stopped adapter asked again");
}

int main(void)
{
    static const WCHAR Name[] = L"Magic Packet";
    NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General;
    NDIS_PM_CAPABILITIES Short;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
        Choose(&Cases[i]);

    OldCapabilities(0, TRUE, 0);
    OldCapabilities(0, TRUE, 0x10);
    OldCapabilities(0, FALSE, 0);
    OldCapabilities(30, TRUE, 0);
    OldCapabilities(30, FALSE, 0);

    /* The bus completes inside the cancel, or afterwards, or the request was not delivered yet */
    Armed(TRUE);
    HOST_CHECK(SentPattern.Header.Type == NDIS_OBJECT_TYPE_DEFAULT && SentPattern.Header.Revision == 1 && SentPattern.Header.Size == 196);
    HOST_CHECK(SentPattern.Flags == 0 && SentPattern.Priority == 0 && SentPattern.WoLPacketType == NdisPMWoLPacketMagicPacket);
    HOST_CHECK(SentPattern.PatternId == 1 && SentPattern.NextWoLPatternOffset == 0);
    HOST_CHECK(SentPattern.FriendlyName.Length == 24 && !memcmp(SentPattern.FriendlyName.String, Name, sizeof(Name)));
    BusCompletesInCancel = TRUE;
    Ndis6StopWake(&Ext);
    Stopped(1, 1);

    Armed(TRUE);
    CompleteInWait = TRUE;
    Ndis6StopWake(&Ext);
    Stopped(1, 1);

    Armed(FALSE);
    DeliverInWait = TRUE;
    Ndis6StopWake(&Ext);
    Stopped(1, 0);

    /* One request at a time; after a wake-up the next one is asked for */
    Armed(TRUE);
    Ndis6RequestWake(&Ext);
    HOST_CHECK(Requests == 1 && References == 1);
    BusCompletes(STATUS_SUCCESS);
    HOST_CHECK(References == 0 && Requests == 1);
    Ndis6RequestWake(&Ext);
    HOST_CHECK(Requests == 2 && References == 1);
    HOST_CHECK(Deliver() == STATUS_PENDING);
    BusCompletesInCancel = TRUE;
    Ndis6StopWake(&Ext);
    Stopped(2, 2);

    /* No memory for the request */
    Load(&Cases[1]);
    RequestStatus = STATUS_INSUFFICIENT_RESOURCES;
    Ndis6StartWake(&Ext);
    HOST_CHECK(References == 0 && Ext.WakeRequest == Ndis6WakeIdle);
    Ndis6StopWake(&Ext);

    /* A request of somebody else goes through */
    Load(&Cases[1]);
    RequestedState = PowerSystemSleeping3;
    HOST_CHECK(Deliver() == STATUS_PENDING);
    HOST_CHECK(LowerCalls == 1 && Ext.WakeIrp == NULL);
    free(WakeIrp);

    /* A descriptor that is too short is not one */
    Load(&Cases[1]);
    RtlZeroMemory(&Short, sizeof(Short));
    Short.Header.Revision = NDIS_PM_CAPABILITIES_REVISION_1;
    Short.Header.Size = NDIS_SIZEOF_NDIS_PM_CAPABILITIES_REVISION_1 - 1;
    RtlZeroMemory(&General, sizeof(General));
    General.Header.Revision = NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2;
    General.PowerManagementCapabilitiesEx = &Short;
    Ndis6KeepPowerCapabilities(&Ext, &General);
    HOST_CHECK(General.PowerManagementCapabilitiesEx == NULL && Ext.PmCapabilities.Header.Size == 0);
    Ndis6SetWakeParameters(&Ext);
    HOST_CHECK(Parameters == 0);

    return HOST_CHECK_DONE();
}
