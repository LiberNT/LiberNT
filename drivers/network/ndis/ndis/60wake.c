/*
 * PROJECT:     LiberNT NDIS library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device power state of an NDIS 6 adapter while the system sleeps, and wake-up through the network
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ndis6_internal.h"

typedef enum _NDIS6_WAKE_REQUEST
{
    Ndis6WakeIdle,
    Ndis6WakeRequested,
    Ndis6WakeSent,
    Ndis6WakeCancelling,
    Ndis6WakeHeld,
    Ndis6WakeCompleted
} NDIS6_WAKE_REQUEST;

C_ASSERT((ULONG)NdisDeviceStateUnspecified == (ULONG)PowerDeviceUnspecified);
C_ASSERT((ULONG)NdisDeviceStateD0 == (ULONG)PowerDeviceD0);
C_ASSERT((ULONG)NdisDeviceStateD3 == (ULONG)PowerDeviceD3);
C_ASSERT(NDIS_SIZEOF_NDIS_PM_PARAMETERS_REVISION_2 == 20);
C_ASSERT(NDIS_SIZEOF_NDIS_PM_WOL_PATTERN_REVISION_1 == 196);

VOID
Ndis6InitializeWake(
    _Inout_ PNDIS6_ADAPTER_EXT Ext)
{
    KeInitializeSpinLock(&Ext->WakeLock);
    KeInitializeEvent(&Ext->WakeIdleEvent, NotificationEvent, TRUE);
    Ext->WakeRequest = Ndis6WakeIdle;
}

/* The descriptors belong to the miniport, so the adapter keeps copies. NDIS 6.20 replaced the first of them by the second. */
VOID
Ndis6KeepPowerCapabilities(
    _Inout_ PNDIS6_ADAPTER_EXT Ext,
    _Inout_ PNDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General)
{
    PNDIS_PM_CAPABILITIES Given = NULL;

    RtlZeroMemory(&Ext->PmCapabilities, sizeof(Ext->PmCapabilities));
    RtlZeroMemory(&Ext->PnpCapabilities, sizeof(Ext->PnpCapabilities));

    Ext->PnpCapabilitiesGiven = General->PowerManagementCapabilities != NULL &&
                                Ext->DriverBlock->Characteristics.MajorNdisVersion == 6 &&
                                Ext->DriverBlock->Characteristics.MinorNdisVersion < 20;
    if (General->PowerManagementCapabilities != NULL)
    {
        RtlCopyMemory(&Ext->PnpCapabilities, General->PowerManagementCapabilities, sizeof(Ext->PnpCapabilities));
        General->PowerManagementCapabilities = &Ext->PnpCapabilities;
    }

    if (General->Header.Revision >= NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2)
        Given = General->PowerManagementCapabilitiesEx;
    General->PowerManagementCapabilitiesEx = NULL;
    if (Given != NULL &&
        Given->Header.Revision >= NDIS_PM_CAPABILITIES_REVISION_1 &&
        Given->Header.Size >= NDIS_SIZEOF_NDIS_PM_CAPABILITIES_REVISION_1)
    {
        RtlCopyMemory(&Ext->PmCapabilities, Given, min(Given->Header.Size, sizeof(Ext->PmCapabilities)));
        General->PowerManagementCapabilitiesEx = &Ext->PmCapabilities;
    }
}

/* Windows 11 halts a miniport that declares no power management for the sleep and initializes it again afterwards */
BOOLEAN
Ndis6StopsForSleep(
    _In_ PNDIS6_ADAPTER_EXT Ext)
{
    /* TODO: keep what a WDI miniport says about its power management */
    return Ext->PmCapabilities.Header.Size == 0 && !Ext->PnpCapabilitiesGiven &&
           !Ext->IsWdfManaged && !Ext->DriverBlock->IsWdi && !Ext->DriverBlock->IsLwm;
}

static NTSTATUS
Ndis6QueryDeviceCapabilities(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Out_ PDEVICE_CAPABILITIES Capabilities)
{
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK Iosb;
    NTSTATUS Status;
    KEVENT Event;
    PIRP Irp;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    RtlZeroMemory(Capabilities, sizeof(*Capabilities));
    Capabilities->Size = sizeof(*Capabilities);
    Capabilities->Version = 1;
    Capabilities->Address = MAXULONG;
    Capabilities->UINumber = MAXULONG;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, DeviceObject, NULL, 0, NULL, &Event, &Iosb);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_CAPABILITIES;
    Stack->Parameters.DeviceCapabilities.Capabilities = Capabilities;

    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Iosb.Status;
    }
    return Status;
}

/* What the capabilities and PnPCapabilities in the driver key of the adapter come to */
static VOID
Ndis6ApplyWakePolicy(
    _Inout_ PNDIS6_ADAPTER_EXT Ext)
{
    BOOLEAN Packets = Ext->WakeFromMagicPacket > PowerDeviceD0 || Ext->WakeFromPattern > PowerDeviceD0;

    Ext->WakePossible = Ext->BusSystemWake > PowerSystemWorking && Ext->BusDeviceWake > PowerDeviceD0 &&
                        (Packets || Ext->WakeFromLinkChange > PowerDeviceD0);
    Ext->WakeMagicPacketOnly = Ext->WakeFromMagicPacket > PowerDeviceD0 &&
                               (Ext->AllowedPower & NDIS_DEVICE_DISABLE_WAKE_ON_PATTERN_MATCH) != 0;
    Ext->WakeEnabled = Ext->WakePossible && Packets && !(Ext->AllowedPower & NDIS_DEVICE_DISABLE_WAKE_UP);
}

/* Reads what the bus can do and what the user allows, once per start of the adapter */
VOID
Ndis6ReadWakePolicy(
    _Inout_ PNDIS6_ADAPTER_EXT Ext)
{
    PLOGICAL_ADAPTER Adapter = Ext->Adapter;
    DEVICE_CAPABILITIES Capabilities;
    HANDLE DriverKey;
    ULONG Allowed = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Ext->WakeRequest == Ndis6WakeIdle);

    if (Ext->PmCapabilities.Header.Size != 0)
    {
        Ext->WakeFromMagicPacket = (DEVICE_POWER_STATE)Ext->PmCapabilities.MinMagicPacketWakeUp;
        Ext->WakeFromPattern = (DEVICE_POWER_STATE)Ext->PmCapabilities.MinPatternWakeUp;
        Ext->WakeFromLinkChange = (DEVICE_POWER_STATE)Ext->PmCapabilities.MinLinkChangeWakeUp;
    }
    else if (Ext->PnpCapabilitiesGiven)
    {
        Ext->WakeFromMagicPacket = (DEVICE_POWER_STATE)Ext->PnpCapabilities.WakeUpCapabilities.MinMagicPacketWakeUp;
        Ext->WakeFromPattern = (DEVICE_POWER_STATE)Ext->PnpCapabilities.WakeUpCapabilities.MinPatternWakeUp;
        Ext->WakeFromLinkChange = (DEVICE_POWER_STATE)Ext->PnpCapabilities.WakeUpCapabilities.MinLinkChangeWakeUp;
    }
    else
    {
        Ext->WakeFromMagicPacket = Ext->WakeFromPattern = Ext->WakeFromLinkChange = PowerDeviceUnspecified;
    }

    Status = Ndis6QueryDeviceCapabilities(Adapter->NdisMiniportBlock.NextDeviceObject, &Capabilities);
    if (!NT_SUCCESS(Status))
        RtlZeroMemory(&Capabilities, sizeof(Capabilities));
    C_ASSERT(sizeof(Ext->SleepDeviceState) == sizeof(Capabilities.DeviceState));
    RtlCopyMemory(Ext->SleepDeviceState, Capabilities.DeviceState, sizeof(Ext->SleepDeviceState));
    Ext->BusSystemWake = Capabilities.SystemWake;
    Ext->BusDeviceWake = Capabilities.DeviceWake;

    if (NT_SUCCESS(IoOpenDeviceRegistryKey(Adapter->NdisMiniportBlock.PhysicalDeviceObject, PLUGPLAY_REGKEY_DRIVER,
                                           KEY_QUERY_VALUE, &DriverKey)))
    {
        if (!Ndis6ReadAdapterKeyword(DriverKey, L"PnPCapabilities", &Allowed))
            Allowed = NDIS_DEVICE_DISABLE_WAKE_ON_PATTERN_MATCH;
        ZwClose(DriverKey);
    }

    Ext->AllowedPower = Allowed;
    Ndis6ApplyWakePolicy(Ext);
}

/* The device state for a state of the system. FALSE when the adapter would have to sleep deeper than it can wake from. */
BOOLEAN
Ndis6ChooseDeviceState(
    _In_ PNDIS6_ADAPTER_EXT Ext,
    _In_ SYSTEM_POWER_STATE SystemState,
    _Out_ PDEVICE_POWER_STATE DeviceState)
{
    DEVICE_POWER_STATE Wake;

    ASSERT(SystemState >= PowerSystemWorking && SystemState <= PowerSystemHibernate);

    if (SystemState == PowerSystemWorking)
    {
        *DeviceState = PowerDeviceD0;
        return TRUE;
    }

    *DeviceState = PowerDeviceD3;
    if (!Ext->WakeEnabled)
        return TRUE;
    if (SystemState > Ext->BusSystemWake)
        return SystemState == PowerSystemHibernate;

    Wake = Ext->BusDeviceWake;
    if (Ext->WakeFromMagicPacket > PowerDeviceD0)
        Wake = min(Wake, Ext->WakeFromMagicPacket);
    if (Ext->WakeFromPattern > PowerDeviceD0 && !Ext->WakeMagicPacketOnly)
        Wake = min(Wake, Ext->WakeFromPattern);
    ASSERT(Wake > PowerDeviceD0 && Wake <= PowerDeviceD3);
    if (Wake < Ext->SleepDeviceState[SystemState])
        return FALSE;

    *DeviceState = Wake;
    return TRUE;
}

static VOID
Ndis6AddMagicPacketPattern(
    _In_ PNDIS6_ADAPTER_EXT Ext)
{
    static const WCHAR Name[] = L"Magic Packet";
    NDIS_PM_WOL_PATTERN Pattern;
    NDIS_STATUS Status;

    RtlZeroMemory(&Pattern, sizeof(Pattern));
    Pattern.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Pattern.Header.Revision = NDIS_PM_WOL_PATTERN_REVISION_1;
    Pattern.Header.Size = NDIS_SIZEOF_NDIS_PM_WOL_PATTERN_REVISION_1;
    Pattern.WoLPacketType = NdisPMWoLPacketMagicPacket;
    Pattern.FriendlyName.Length = sizeof(Name) - sizeof(UNICODE_NULL);
    RtlCopyMemory(Pattern.FriendlyName.String, Name, sizeof(Name));
    Pattern.PatternId = NDIS_PM_PRIVATE_PATTERN_ID;
    Status = Ndis6SetMiniportInformation(Ext, OID_PM_ADD_WOL_PATTERN, &Pattern, sizeof(Pattern));
    if (Status != NDIS_STATUS_SUCCESS)
        DbgPrint("NDIS6: OID_PM_ADD_WOL_PATTERN failed 0x%08lx\n", (ULONG)Status);
}

static VOID NTAPI
Ndis6WakeRequestDone(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ UCHAR MinorFunction,
    _In_ POWER_STATE PowerState,
    _In_opt_ PVOID Context,
    _In_ PIO_STATUS_BLOCK IoStatus)
{
    PNDIS6_ADAPTER_EXT Ext = Context;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(PowerState);
    UNREFERENCED_PARAMETER(IoStatus);

    ASSERT(Ext != NULL);
    ASSERT(MinorFunction == IRP_MN_WAIT_WAKE);

    KeAcquireSpinLock(&Ext->WakeLock, &OldIrql);
    ASSERT(Ext->WakeRequest == Ndis6WakeRequested || Ext->WakeRequest == Ndis6WakeCompleted);
    Ext->WakeRequest = Ndis6WakeIdle;
    Ext->WakeIrp = NULL;
    KeSetEvent(&Ext->WakeIdleEvent, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&Ext->WakeLock, OldIrql);
    Ndis6DereferenceAdapterLifecycle(Ext->Adapter);
}

/* A cancel that still uses the request keeps it, and completes it afterwards */
static NTSTATUS NTAPI
Ndis6WaitWakeCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    PNDIS6_ADAPTER_EXT Ext = Context;
    BOOLEAN Held;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(DeviceObject);

    KeAcquireSpinLock(&Ext->WakeLock, &OldIrql);
    ASSERT(Ext->WakeIrp == Irp);
    ASSERT(Ext->WakeRequest == Ndis6WakeSent || Ext->WakeRequest == Ndis6WakeCancelling);
    Held = (Ext->WakeRequest == Ndis6WakeCancelling);
    Ext->WakeRequest = Held ? Ndis6WakeHeld : Ndis6WakeCompleted;
    KeReleaseSpinLock(&Ext->WakeLock, OldIrql);
    return Held ? STATUS_MORE_PROCESSING_REQUIRED : STATUS_CONTINUE_COMPLETION;
}

NTSTATUS
Ndis6DispatchWaitWake(
    _In_ PNDIS6_ADAPTER_EXT Ext,
    _In_ PIRP Irp)
{
    PDEVICE_OBJECT LowerDevice = Ext->Adapter->NdisMiniportBlock.NextDeviceObject;
    BOOLEAN Send = FALSE;
    BOOLEAN Ours;
    KIRQL OldIrql;

    PoStartNextPowerIrp(Irp);

    KeAcquireSpinLock(&Ext->WakeLock, &OldIrql);
    Ours = (Ext->WakeRequest == Ndis6WakeRequested);
    if (Ours)
    {
        ASSERT(Ext->WakeIrp == NULL);
        Send = Ext->WakeWanted;
        if (Send)
        {
            Ext->WakeIrp = Irp;
            Ext->WakeRequest = Ndis6WakeSent;
        }
    }
    KeReleaseSpinLock(&Ext->WakeLock, OldIrql);

    if (!Ours)
    {
        IoSkipCurrentIrpStackLocation(Irp);
        return PoCallDriver(LowerDevice, Irp);
    }

    if (!Send)
    {
        Irp->IoStatus.Status = STATUS_CANCELLED;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_CANCELLED;
    }

    IoMarkIrpPending(Irp);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, Ndis6WaitWakeCompletion, Ext, TRUE, TRUE, TRUE);
    (VOID)PoCallDriver(LowerDevice, Irp);
    return STATUS_PENDING;
}

/* Asks the bus to wake the system for the adapter, unless it was asked already */
VOID
Ndis6RequestWake(
    _In_ PNDIS6_ADAPTER_EXT Ext)
{
    POWER_STATE PowerState;
    BOOLEAN Ask;
    KIRQL OldIrql;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (!Ext->WakeEnabled || !Ndis6ReferenceAdapterLifecycle(Ext->Adapter))
        return;

    KeAcquireSpinLock(&Ext->WakeLock, &OldIrql);
    Ask = Ext->WakeWanted && Ext->WakeRequest == Ndis6WakeIdle;
    if (Ask)
    {
        ASSERT(Ext->WakeIrp == NULL);
        Ext->WakeRequest = Ndis6WakeRequested;
        KeClearEvent(&Ext->WakeIdleEvent);
    }
    KeReleaseSpinLock(&Ext->WakeLock, OldIrql);

    if (!Ask)
    {
        Ndis6DereferenceAdapterLifecycle(Ext->Adapter);
        return;
    }

    PowerState.SystemState = Ext->BusSystemWake;
    Status = PoRequestPowerIrp(Ext->Adapter->NdisMiniportBlock.PhysicalDeviceObject, IRP_MN_WAIT_WAKE, PowerState,
                               Ndis6WakeRequestDone, Ext, NULL);
    if (!NT_SUCCESS(Status))
    {
        IO_STATUS_BLOCK Iosb = { 0 };

        DbgPrint("NDIS6: no wake request: 0x%08lx\n", (ULONG)Status);
        Iosb.Status = Status;
        Ndis6WakeRequestDone(Ext->Adapter->NdisMiniportBlock.PhysicalDeviceObject, IRP_MN_WAIT_WAKE, PowerState, Ext, &Iosb);
    }
}

static VOID
Ndis6ArmWake(
    _In_ PNDIS6_ADAPTER_EXT Ext)
{
    KIRQL OldIrql;

    ASSERT(Ext->WakeEnabled);

    if (Ext->PmCapabilities.Header.Size != 0 && Ext->WakeFromMagicPacket > PowerDeviceD0)
        Ndis6AddMagicPacketPattern(Ext);

    KeAcquireSpinLock(&Ext->WakeLock, &OldIrql);
    Ext->WakeWanted = TRUE;
    KeReleaseSpinLock(&Ext->WakeLock, OldIrql);
    Ndis6RequestWake(Ext);
}

VOID
Ndis6StartWake(
    _In_ PNDIS6_ADAPTER_EXT Ext)
{
    if (Ext->WakeEnabled)
        Ndis6ArmWake(Ext);
}

/* Takes the wake request back and returns when nothing of it is left */
VOID
Ndis6StopWake(
    _In_ PNDIS6_ADAPTER_EXT Ext)
{
    PIRP Irp = NULL;
    BOOLEAN Held;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeAcquireSpinLock(&Ext->WakeLock, &OldIrql);
    Ext->WakeWanted = FALSE;
    if (Ext->WakeRequest == Ndis6WakeSent)
    {
        Ext->WakeRequest = Ndis6WakeCancelling;
        Irp = Ext->WakeIrp;
        ASSERT(Irp != NULL);
    }
    KeReleaseSpinLock(&Ext->WakeLock, OldIrql);

    if (Irp != NULL)
    {
        IoCancelIrp(Irp);

        KeAcquireSpinLock(&Ext->WakeLock, &OldIrql);
        ASSERT(Ext->WakeRequest == Ndis6WakeCancelling || Ext->WakeRequest == Ndis6WakeHeld);
        Held = (Ext->WakeRequest == Ndis6WakeHeld);
        Ext->WakeRequest = Held ? Ndis6WakeCompleted : Ndis6WakeSent;
        KeReleaseSpinLock(&Ext->WakeLock, OldIrql);
        if (Held)
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
    }

    KeWaitForSingleObject(&Ext->WakeIdleEvent, Executive, KernelMode, FALSE, NULL);
}

VOID
Ndis6SetWakeParameters(
    _In_ PNDIS6_ADAPTER_EXT Ext)
{
    NDIS_PM_PARAMETERS Parameters;
    NDIS_STATUS Status;
    BOOLEAN Revision2;
    ULONG WakeUp;

    if (Ext->PnpCapabilitiesGiven && Ext->PmCapabilities.Header.Size == 0)
    {
        WakeUp = (Ext->WakeEnabled && Ext->WakeFromMagicPacket > PowerDeviceD0) ? NDIS_PNP_WAKE_UP_MAGIC_PACKET : 0;
        Status = Ndis6SetMiniportInformation(Ext, OID_PNP_ENABLE_WAKE_UP, &WakeUp, sizeof(WakeUp));
        if (Status != NDIS_STATUS_SUCCESS)
            DbgPrint("NDIS6: OID_PNP_ENABLE_WAKE_UP failed 0x%08lx\n", (ULONG)Status);
        return;
    }
    if (Ext->PmCapabilities.Header.Size == 0)
        return;

    Revision2 = Ext->PmCapabilities.Header.Revision >= NDIS_PM_CAPABILITIES_REVISION_2;
    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Parameters.Header.Revision = Revision2 ? NDIS_PM_PARAMETERS_REVISION_2 : NDIS_PM_PARAMETERS_REVISION_1;
    Parameters.Header.Size = Revision2 ? NDIS_SIZEOF_NDIS_PM_PARAMETERS_REVISION_2 : NDIS_SIZEOF_NDIS_PM_PARAMETERS_REVISION_1;
    if (Ext->WakeEnabled && Ext->WakeFromMagicPacket > PowerDeviceD0)
        Parameters.EnabledWoLPacketPatterns = NDIS_PM_WOL_MAGIC_PACKET_ENABLED;
    Status = Ndis6SetMiniportInformation(Ext, OID_PM_PARAMETERS, &Parameters, Parameters.Header.Size);
    if (Status != NDIS_STATUS_SUCCESS)
        DbgPrint("NDIS6: OID_PM_PARAMETERS failed 0x%08lx\n", (ULONG)Status);
}
