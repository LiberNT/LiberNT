/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Start and stop of a host controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "fdostart.h"

/* xHCI, 5.3.6: HCCPARAMS1, and the bit in it for 64 address bits */
#define USBPORT_XHCI_PARAMETERS        0x10
#define USBPORT_XHCI_PARAMETERS_64_BIT 0x00000001

/* A start that fails is undone by USBPORT_StopDevice, so all that it looks at is set up before anything can fail */
static
VOID
USBPORT_InitializeStart(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    KeInitializeSpinLock(&FdoExtension->EndpointListSpinLock);
    KeInitializeSpinLock(&FdoExtension->EpStateChangeSpinLock);
    KeInitializeSpinLock(&FdoExtension->EndpointClosedSpinLock);
    KeInitializeSpinLock(&FdoExtension->DeviceHandleSpinLock);
    KeInitializeSpinLock(&FdoExtension->IdleIoCsqSpinLock);
    KeInitializeSpinLock(&FdoExtension->MapTransferSpinLock);
    KeInitializeSpinLock(&FdoExtension->FlushTransferSpinLock);
    KeInitializeSpinLock(&FdoExtension->FlushPendingTransferSpinLock);
    KeInitializeSpinLock(&FdoExtension->DoneTransferSpinLock);
    KeInitializeSpinLock(&FdoExtension->MiniportSpinLock);
    KeInitializeSpinLock(&FdoExtension->MiniportInterruptsSpinLock);
    KeInitializeSpinLock(&FdoExtension->TimerFlagsSpinLock);
    KeInitializeSpinLock(&FdoExtension->PowerWakeSpinLock);
    KeInitializeSpinLock(&FdoExtension->RootHubCallbackSpinLock);
    KeInitializeSpinLock(&FdoExtension->RootHubSpinLock);
    KeInitializeSpinLock(&FdoExtension->TtSpinLock);
    KeInitializeSpinLock(&FdoExtension->Aux.TransportListSpinLock);
    KeInitializeSpinLock(&FdoExtension->Aux.TimeSyncSpinLock);

    KeInitializeEvent(&FdoExtension->IsrDpcRundownEvent, NotificationEvent, TRUE);
    KeInitializeEvent(&FdoExtension->HcWakeDone, NotificationEvent, FALSE);

    KeInitializeDpc(&FdoExtension->IsrDpc, USBPORT_IsrDpc, FdoDevice);
    KeInitializeDpc(&FdoExtension->TransferFlushDpc, USBPORT_TransferFlushDpc, FdoDevice);
    KeInitializeDpc(&FdoExtension->MapTransferDpc, USBPORT_MapTransferDpc, FdoDevice);
    KeInitializeDpc(&FdoExtension->WorkerRequestDpc, USBPORT_WorkerRequestDpc, FdoDevice);
    KeInitializeDpc(&FdoExtension->HcWakeDpc, USBPORT_HcWakeDpc, FdoDevice);

    IoCsqInitialize(&FdoExtension->IdleIoCsq,
                    USBPORT_InsertIdleIrp,
                    USBPORT_RemoveIdleIrp,
                    USBPORT_PeekNextIdleIrp,
                    USBPORT_AcquireIdleLock,
                    USBPORT_ReleaseIdleLock,
                    USBPORT_CompleteCanceledIdleIrp);

    FdoExtension->IsrDpcCounter = -1;
    FdoExtension->IsrDpcHandlerCounter = -1;
    FdoExtension->IsrDpcRundownState = USBPORT_ISR_DPC_RUNDOWN_STOPPING;
    FdoExtension->IdleLockCounter = -1;

    /* A device without an address answers at address 0 */
    RtlZeroMemory(FdoExtension->UsbAddressBitMap, sizeof(FdoExtension->UsbAddressBitMap));
    FdoExtension->UsbAddressBitMap[0] = 1;

    FdoExtension->HasFailed = FALSE;
}

static
BOOLEAN
USBPORT_Has64AddressBits(
    _In_ const USBPORT_REGISTRATION_PACKET *Packet,
    _In_ const USBPORT_RESOURCES *Resources)
{
    ULONG Parameters;

    if (Packet->MiniPortVersion == USB_MINIPORT_VERSION_XHCI &&
        (Resources->ResourcesTypes & USBPORT_RESOURCES_MEMORY) &&
        Resources->IoSpaceLength >= USBPORT_XHCI_PARAMETERS + sizeof(ULONG))
    {
        Parameters = READ_REGISTER_ULONG((PULONG)((PUCHAR)Resources->ResourceBase + USBPORT_XHCI_PARAMETERS));

        /* No controller has these values, but one that is not there reads like that */
        if (Parameters != 0 && Parameters != MAXULONG)
            return (Parameters & USBPORT_XHCI_PARAMETERS_64_BIT) != 0;
    }

    return (Packet->MiniPortFlags & USB_MINIPORT_FLAGS_USB3) != 0;
}

static
NTSTATUS
USBPORT_CreateDmaAdapter(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_RESOURCES Resources)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN Is64Bit = USBPORT_Has64AddressBits(&FdoExtension->MiniPortInterface->Packet, Resources);
    DEVICE_DESCRIPTION Description;
    DMA_ADAPTER_INFO Information;
    PDMA_OPERATIONS Operations;
    PDMA_ADAPTER Adapter;

    RtlZeroMemory(&Description, sizeof(Description));
    Description.Version = DEVICE_DESCRIPTION_VERSION;
    Description.Master = TRUE;
    Description.ScatterGather = TRUE;
    Description.Dma32BitAddresses = !Is64Bit;
    Description.Dma64BitAddresses = Is64Bit;
    Description.DmaWidth = Is64Bit ? Width64Bits : Width32Bits;
    Description.InterfaceType = FdoExtension->BusInterfaceType;
    Description.DmaSpeed = Compatible;
    Description.MaximumLength = MAXULONG;

    Adapter = IoGetDmaAdapter(FdoExtension->CommonExtension.LowerPdoDevice, &Description, &FdoExtension->NumberMapRegs);
    if (!Adapter)
        return STATUS_INSUFFICIENT_RESOURCES;

    FdoExtension->DmaAdapter = Adapter;
    USBPORT_InitializeKeptBuffers(FdoExtension);

    /* What the miniport has to know about the memory that it shares with the controller */
    Operations = Adapter->DmaOperations;
    Resources->Reserved = Is64Bit ? USBPORT_RES_DMA_ADDR_64BIT : USBPORT_RES_DMA_ADDR_32BIT;

    if (Operations->GetDmaAlignment && Operations->GetDmaAlignment(Adapter) > 1)
        Resources->Reserved |= USBPORT_RES_DMA_NONCOHERENT;

    if (Operations->Size > FIELD_OFFSET(DMA_OPERATIONS, GetDmaAdapterInfo) && Operations->GetDmaAdapterInfo)
    {
        RtlZeroMemory(&Information, sizeof(Information));
        Information.Version = DMA_ADAPTER_INFO_VERSION1;

        if (NT_SUCCESS(Operations->GetDmaAdapterInfo(Adapter, &Information)) && Information.V1.DmaAddressWidth < 64)
            Resources->Reserved |= Information.V1.DmaAddressWidth << USBPORT_RES_DMA_WIDTH_SHIFT;
    }

    return STATUS_SUCCESS;
}

/* An EHCI controller of a chipset can have a transaction translator in its root hub. Its driver package says so */
static
VOID
USBPORT_FindIntegratedTt(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_RESOURCES Resources)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    ULONG Value = 0;

    if (FdoExtension->MiniPortInterface->Packet.MiniPortVersion != USB_MINIPORT_VERSION_EHCI)
        return;

    if (NT_SUCCESS(USBPORT_GetRegistryKeyValueFullInfo(FdoDevice, FdoExtension->CommonExtension.LowerPdoDevice, FALSE,
                                                       L"IntegratedTT", sizeof(L"IntegratedTT"), &Value,
                                                       sizeof(Value))) &&
        Value != 0)
    {
        Resources->Reserved |= USBPORT_RES_INTEGRATED_TT;
    }
}

static
NTSTATUS
USBPORT_AllocateMemory(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_RESOURCES Resources)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    PUSBPORT_COMMON_BUFFER_HEADER Buffer;

    FdoExtension->ActiveIrpTable = ExAllocatePoolZero(NonPagedPool, sizeof(USBPORT_IRP_TABLE), USB_PORT_TAG);
    FdoExtension->PendingIrpTable = ExAllocatePoolZero(NonPagedPool, sizeof(USBPORT_IRP_TABLE), USB_PORT_TAG);
    if (!FdoExtension->ActiveIrpTable || !FdoExtension->PendingIrpTable)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(FdoExtension->MiniPortExt, Packet->MiniPortExtensionSize);

    if (!Packet->MiniPortResourcesSize)
        return STATUS_SUCCESS;

    Buffer = USBPORT_AllocateCommonBuffer(FdoDevice, Packet->MiniPortResourcesSize);
    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;

    FdoExtension->MiniPortCommonBuffer = Buffer;
    Resources->StartVA = Buffer->VirtualAddress;
    Resources->StartPA = Buffer->PhysicalAddress;

    return STATUS_SUCCESS;
}

static
NTSTATUS
USBPORT_GetStartStatus(
    _In_ MPSTATUS MpStatus)
{
    switch (MpStatus)
    {
        case MP_STATUS_SUCCESS:
            return STATUS_SUCCESS;

        case MP_STATUS_NO_RESOURCES:
        case MP_STATUS_NO_BANDWIDTH:
            return STATUS_INSUFFICIENT_RESOURCES;

        case MP_STATUS_HW_ERROR:
            return STATUS_DEVICE_HARDWARE_ERROR;

        case MP_STATUS_NOT_SUPPORTED:
            return STATUS_NOT_SUPPORTED;

        default:
            return STATUS_UNSUCCESSFUL;
    }
}

static
NTSTATUS
USBPORT_StartMiniport(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_RESOURCES Resources)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    ULONG IsLegacyBios;
    MPSTATUS MpStatus;

    /* A miniport asks the firmware about its controller, and finds it there by its place on the bus */
    Resources->LowerDeviceObject = FdoExtension->CommonExtension.LowerDevice;
    Resources->PciSegment = 0; /* TODO: PCI segments other than 0 */
    Resources->PciBusNumber = FdoExtension->BusNumber;
    Resources->PciDeviceNumber = FdoExtension->PciDeviceNumber;
    Resources->PciFunctionNumber = FdoExtension->PciFunctionNumber;

    MpStatus = FdoExtension->MiniPortInterface->Packet.StartController(FdoExtension->MiniPortExt, Resources);

    /* The firmware worked with the controller until now */
    IsLegacyBios = Resources->LegacySupport != 0;
    if (IsLegacyBios)
        InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_LEGACY_SUPPORT);

    USBPORT_SetRegistryKeyValue(FdoExtension->CommonExtension.LowerPdoDevice, FALSE, REG_DWORD, L"DetectedLegacyBIOS",
                                &IsLegacyBios, sizeof(IsLegacyBios));

    return USBPORT_GetStartStatus(MpStatus);
}

static
NTSTATUS
USBPORT_TryStart(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_RESOURCES Resources)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    NTSTATUS Status;

    USBPORT_IdentifyController(FdoDevice);

    Status = USBPORT_CreateDmaAdapter(FdoDevice, Resources);
    if (!NT_SUCCESS(Status))
        return Status;

    USBPORT_FindIntegratedTt(FdoDevice, Resources);

    Status = USBPORT_CreateWorkerThread(FdoDevice);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = USBPORT_LocateController(FdoDevice);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = USBPORT_StartTtClear(FdoDevice);
    if (!NT_SUCCESS(Status))
        return Status;

    USBPORT_AllowAsyncCallbacks(FdoExtension);
    USBPORT_ReadOptions(FdoDevice);

    Status = USBPORT_AllocateMemory(FdoDevice, Resources);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = USBPORT_ConnectInterrupt(FdoDevice, Resources);
    if (!NT_SUCCESS(Status))
        return Status;

    return USBPORT_StartMiniport(FdoDevice, Resources);
}

NTSTATUS
NTAPI
USBPORT_StartDevice(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_RESOURCES Resources)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    NTSTATUS Status;

    PAGED_CODE();

    USBPORT_InitializeStart(FdoDevice);

    Status = USBPORT_TryStart(FdoDevice, Resources);
    if (!NT_SUCCESS(Status))
    {
        USBPORT_StopWorkerThread(FdoDevice);
        USBPORT_StopDevice(FdoDevice);
        return Status;
    }

    USBPORT_StartIsrDpcRundown(FdoExtension);
    FdoExtension->MiniPortFlags |= USBPORT_MPFLAG_INTERRUPTS_ENABLED;
    USBPORT_MiniportInterrupts(FdoDevice, TRUE);
    USBPORT_EnableLineInterrupt(FdoExtension);

    USBPORT_StartTimer(FdoDevice, USBPORT_TIMER_PERIOD);

    USBPORT_EnableInterface(FdoExtension->CommonExtension.LowerPdoDevice, &FdoExtension->CommonExtension,
                            &GUID_DEVINTERFACE_USB_HOST_CONTROLLER);
    USBPORT_CreateLegacyLink(FdoDevice);

    InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_HC_STARTED);
    return STATUS_SUCCESS;
}

static
VOID
USBPORT_EndTransportNotifications(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_TRANSPORT_REGISTRATION Registration;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    PIRP Irp;

    KeAcquireSpinLock(&FdoExtension->Aux.TransportListSpinLock, &OldIrql);

    while (!IsListEmpty(&FdoExtension->Aux.TransportRegistrationList))
    {
        Entry = RemoveHeadList(&FdoExtension->Aux.TransportRegistrationList);
        Registration = CONTAINING_RECORD(Entry, USBPORT_TRANSPORT_REGISTRATION, ListEntry);
        Irp = Registration->PendingIrp;
        Registration->PendingIrp = NULL;
        KeReleaseSpinLock(&FdoExtension->Aux.TransportListSpinLock, OldIrql);

        if (Irp)
            USBPORT_CompleteTransportNotificationIrp(FdoExtension, Irp, STATUS_CANCELLED, FALSE);

        ExFreePoolWithTag(Registration, USB_PORT_TAG);
        KeAcquireSpinLock(&FdoExtension->Aux.TransportListSpinLock, &OldIrql);
    }

    KeReleaseSpinLock(&FdoExtension->Aux.TransportListSpinLock, OldIrql);
}

static
VOID
USBPORT_EndTimeTracking(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PLIST_ENTRY Entry;

    while ((Entry = ExInterlockedRemoveHeadList(&FdoExtension->Aux.TimeSyncTrackingList,
                                                &FdoExtension->Aux.TimeSyncSpinLock)) != NULL)
    {
        ExFreePoolWithTag(CONTAINING_RECORD(Entry, USBPORT_TIMESYNC_CONTEXT, ListEntry), USB_PORT_TAG);
    }

    FdoExtension->Aux.NextTimeSyncId = 1;
}

/* Nothing of this driver works on the controller after it. The worker thread has ended before */
static
VOID
USBPORT_StopController(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    USBPORT_StopTtClear(FdoExtension);

    if (FdoExtension->MiniPortFlags & USBPORT_MPFLAG_INTERRUPTS_ENABLED)
    {
        USBPORT_MiniportInterrupts(FdoDevice, FALSE);
        FdoExtension->MiniPortFlags &= ~(USBPORT_MPFLAG_INTERRUPTS_ENABLED | USBPORT_MPFLAG_SUSPENDED);
    }

    USBPORT_StopControllerTimer(FdoExtension);
    USBPORT_ClearTimerFlags(FdoExtension);
    USBPORT_StopIsrDpcRundown(FdoExtension);
    USBPORT_StopAsyncCallbacks(FdoExtension);

    if (FdoExtension->Flags & USBPORT_FLAG_HC_STARTED)
        FdoExtension->MiniPortInterface->Packet.StopController(FdoExtension->MiniPortExt, FALSE);

    InterlockedAnd((PLONG)&FdoExtension->Flags,
                   ~(USBPORT_FLAG_HC_STARTED | USBPORT_FLAG_INTERRUPT_ENABLED | USBPORT_FLAG_LEGACY_SUPPORT |
                     USBPORT_FLAG_HC_POLLING | USBPORT_FLAG_HC_SUSPEND | USBPORT_FLAG_RH_INIT_CALLBACK));
}

static
VOID
USBPORT_FreeMemory(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    if (FdoExtension->MiniPortCommonBuffer)
        USBPORT_FreeCommonBuffer(FdoDevice, FdoExtension->MiniPortCommonBuffer);

    if (FdoExtension->ActiveIrpTable)
        ExFreePoolWithTag(FdoExtension->ActiveIrpTable, USB_PORT_TAG);

    if (FdoExtension->PendingIrpTable)
        ExFreePoolWithTag(FdoExtension->PendingIrpTable, USB_PORT_TAG);

    FdoExtension->MiniPortCommonBuffer = NULL;
    FdoExtension->ActiveIrpTable = NULL;
    FdoExtension->PendingIrpTable = NULL;
}

static
VOID
USBPORT_ReleaseDmaAdapter(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    if (!FdoExtension->DmaAdapter)
        return;

    USBPORT_FreeKeptBuffers(FdoDevice, TRUE);
    FdoExtension->DmaAdapter->DmaOperations->PutDmaAdapter(FdoExtension->DmaAdapter);
    FdoExtension->DmaAdapter = NULL;
    FdoExtension->NumberMapRegs = 0;
}

/* Also for a start that has failed half way */
NTSTATUS
NTAPI
USBPORT_StopDevice(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PBUS_INTERFACE_STANDARD Bus = &FdoExtension->BusInterface;

    PAGED_CODE();

    USBPORT_StopController(FdoDevice);

    USBPORT_DisableInterface(&FdoExtension->CommonExtension);
    USBPORT_DeleteLegacyLink(FdoExtension);

    if (FdoExtension->DmaAdapter)
        USBPORT_FlushMapTransfers(FdoDevice);

    USBPORT_DisconnectInterrupt(FdoExtension);
    USBPORT_FreeMemory(FdoDevice);
    USBPORT_ReleaseDmaAdapter(FdoDevice);
    USBPORT_ReleaseResources(FdoExtension);

    if (Bus->InterfaceDereference)
        Bus->InterfaceDereference(Bus->Context);
    RtlZeroMemory(Bus, sizeof(*Bus));

    FdoExtension->CommonExtension.DevicePowerState = PowerDeviceD3;

    USBPORT_EndTransportNotifications(FdoExtension);
    USBPORT_EndTimeTracking(FdoExtension);

    return STATUS_SUCCESS;
}
