/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Connection to the interrupts of a host controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"

#define NDEBUG
#include <debug.h>

#if defined(_M_ARM64)
/*
 * USBPORT_GetLegacyInterruptVector - Get legacy INTx vector for ARM64 fallback
 *
 * When MSI-X programming fails on ARM64 (e.g., when ITS is unavailable), this
 * function queries the PCI bus interface to get the device's legacy interrupt
 * line and translates it to a system vector using HalGetInterruptVector.
 *
 * Parameters:
 *   FdoDevice       - The FDO device object for the USB controller
 *   PdoDevice       - The PDO device object (physical device)
 *   OutVector       - Receives the translated system vector
 *   OutLevel        - Receives the IRQL level
 *   OutAffinity     - Receives the processor affinity
 *
 * Returns:
 *   STATUS_SUCCESS if the legacy interrupt vector was obtained
 *   STATUS_NOT_SUPPORTED if legacy interrupts are not available
 *   STATUS_INSUFFICIENT_RESOURCES on allocation failure
 */
static
NTSTATUS
USBPORT_GetLegacyInterruptVector(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ PDEVICE_OBJECT PdoDevice,
    _Out_ PULONG OutVector,
    _Out_ PKIRQL OutLevel,
    _Out_ PKAFFINITY OutAffinity)
{
    BUS_INTERFACE_STANDARD BusInterface;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;
    IO_STATUS_BLOCK IoStatusBlock;
    PIO_STACK_LOCATION IrpSp;
    PDEVICE_OBJECT TargetDevice;
    UCHAR InterruptLine;
    ULONG BusNumber;
    ULONG ResultLength;
    ULONG Vector;
    KIRQL Irql;
    KAFFINITY Affinity;

    UNREFERENCED_PARAMETER(FdoDevice);

    *OutVector = 0;
    *OutLevel = 0;
    *OutAffinity = 0;

    if (!PdoDevice)
        return STATUS_INVALID_PARAMETER;

    /* Get the bus number */
    Status = IoGetDeviceProperty(PdoDevice,
                                 DevicePropertyBusNumber,
                                 sizeof(BusNumber),
                                 &BusNumber,
                                 &ResultLength);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("USBPORT_GetLegacyInterruptVector: Failed to get bus number (0x%lx)\n", Status);
        return Status;
    }

    /* Get the top of the device stack to send the query */
    TargetDevice = IoGetAttachedDeviceReference(PdoDevice);

    KeInitializeEvent(&Event, NotificationEvent, FALSE);

    /* Build IRP to query bus interface */
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP,
                                        TargetDevice,
                                        NULL,
                                        0,
                                        NULL,
                                        &Event,
                                        &IoStatusBlock);
    if (!Irp)
    {
        ObDereferenceObject(TargetDevice);
        DPRINT1("USBPORT_GetLegacyInterruptVector: Failed to allocate IRP\n");
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    RtlZeroMemory(&BusInterface, sizeof(BusInterface));

    IrpSp = IoGetNextIrpStackLocation(Irp);
    IrpSp->MajorFunction = IRP_MJ_PNP;
    IrpSp->MinorFunction = IRP_MN_QUERY_INTERFACE;
    IrpSp->Parameters.QueryInterface.InterfaceType = &GUID_BUS_INTERFACE_STANDARD;
    IrpSp->Parameters.QueryInterface.Size = sizeof(BUS_INTERFACE_STANDARD);
    IrpSp->Parameters.QueryInterface.Version = 1;
    IrpSp->Parameters.QueryInterface.Interface = (PINTERFACE)&BusInterface;
    IrpSp->Parameters.QueryInterface.InterfaceSpecificData = NULL;

    Status = IoCallDriver(TargetDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatusBlock.Status;
    }

    ObDereferenceObject(TargetDevice);

    if (!NT_SUCCESS(Status))
    {
        DPRINT1("USBPORT_GetLegacyInterruptVector: Bus interface query failed (0x%lx)\n", Status);
        return Status;
    }

    /*
     * Read the PCI common header from offset 0 with full length.
     *
     * On ARM64, the HAL's bus data hook translates the InterruptLine field
     * using ACPI _PRT routing tables ONLY when reading from offset 0 with
     * length >= PCI_COMMON_HDR_LENGTH (64 bytes). Reading just the
     * InterruptLine byte directly bypasses this translation and returns
     * the raw PCI config value (often 0xFF on UEFI systems).
     *
     * By reading the full header, we ensure the HAL applies the _PRT
     * translation and returns the correct GSI in the InterruptLine field.
     */
    if (!BusInterface.GetBusData)
    {
        if (BusInterface.InterfaceDereference)
            BusInterface.InterfaceDereference(BusInterface.Context);
        DPRINT1("USBPORT_GetLegacyInterruptVector: GetBusData not available\n");
        return STATUS_NOT_SUPPORTED;
    }

    {
        PCI_COMMON_CONFIG PciConfig;
        ULONG ReadLen;

        RtlZeroMemory(&PciConfig, sizeof(PciConfig));

        /* Read PCI common header from offset 0 to trigger HAL _PRT translation */
        ReadLen = BusInterface.GetBusData(BusInterface.Context,
                                          PCI_WHICHSPACE_CONFIG,
                                          &PciConfig,
                                          0,
                                          PCI_COMMON_HDR_LENGTH);

        /* Release the bus interface reference */
        if (BusInterface.InterfaceDereference)
            BusInterface.InterfaceDereference(BusInterface.Context);

        if (ReadLen < PCI_COMMON_HDR_LENGTH)
        {
            DPRINT1("USBPORT_GetLegacyInterruptVector: Failed to read PCI header (read %lu/%lu)\n",
                    ReadLen, (ULONG)PCI_COMMON_HDR_LENGTH);
            return STATUS_NOT_SUPPORTED;
        }

        InterruptLine = PciConfig.u.type0.InterruptLine;
        DPRINT1("USBPORT_GetLegacyInterruptVector: PCI Header read - InterruptLine=0x%02x Pin=%u\n",
                InterruptLine, PciConfig.u.type0.InterruptPin);
    }

    if (InterruptLine == 0xFF || InterruptLine == 0)
    {
        DPRINT1("USBPORT_GetLegacyInterruptVector: No legacy interrupt line (InterruptLine=0x%02x)\n",
                InterruptLine);
        return STATUS_NOT_SUPPORTED;
    }

    DPRINT1("USBPORT_GetLegacyInterruptVector: PCI InterruptLine=%u (0x%02x) Bus=%lu\n",
            InterruptLine, InterruptLine, BusNumber);

    /* Translate the interrupt line to system vector using HalGetInterruptVector.
     * On ARM64, the interrupt line from PCI config is typically a GSI (Global System Interrupt).
     * HalGetInterruptVector will translate it to the correct SPI vector for the GIC.
     */
    Vector = HalGetInterruptVector(PCIBus,
                                   BusNumber,
                                   InterruptLine,  /* BusInterruptLevel */
                                   InterruptLine,  /* BusInterruptVector */
                                   &Irql,
                                   &Affinity);

    if (Vector == 0)
    {
        DPRINT1("USBPORT_GetLegacyInterruptVector: HalGetInterruptVector returned 0\n");
        return STATUS_NOT_SUPPORTED;
    }

    DPRINT1("USBPORT_GetLegacyInterruptVector: Translated to Vector=%lu IRQL=%u Affinity=0x%lx\n",
            Vector, Irql, (ULONG)Affinity);

    *OutVector = Vector;
    *OutLevel = Irql;
    *OutAffinity = Affinity;

    return STATUS_SUCCESS;
}
#endif /* _M_ARM64 */

/* A controller that sends messages must not assert its line too, nobody would answer it */
static
VOID
USBPORT_SetLineInterruptDisable(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ BOOLEAN Disable)
{
    PBUS_INTERFACE_STANDARD BusInterface = &FdoExtension->BusInterface;
    USHORT Command;

    if (!BusInterface->GetBusData || !BusInterface->SetBusData)
        return;

    if (BusInterface->GetBusData(BusInterface->Context,
                                 PCI_WHICHSPACE_CONFIG,
                                 &Command,
                                 FIELD_OFFSET(PCI_COMMON_CONFIG, Command),
                                 sizeof(Command)) != sizeof(Command))
        return;

    if (Disable)
        Command |= PCI_DISABLE_LEVEL_INTERRUPT;
    else
        Command &= ~PCI_DISABLE_LEVEL_INTERRUPT;

    BusInterface->SetBusData(BusInterface->Context,
                             PCI_WHICHSPACE_CONFIG,
                             &Command,
                             FIELD_OFFSET(PCI_COMMON_CONFIG, Command),
                             sizeof(Command));
}

/* The bus driver has written the messages into the controller when it started it */
static
NTSTATUS
USBPORT_ConnectMessages(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ const USBPORT_RESOURCES *Resources)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    IO_CONNECT_INTERRUPT_PARAMETERS Parameters;
    PIO_INTERRUPT_MESSAGE_INFO Messages = NULL;
    NTSTATUS Status;

    RtlZeroMemory(&Parameters, sizeof(Parameters));
    Parameters.Version = CONNECT_MESSAGE_BASED;
    Parameters.MessageBased.PhysicalDeviceObject = FdoExtension->CommonExtension.LowerPdoDevice;
    Parameters.MessageBased.ConnectionContext.InterruptMessageTable = &Messages;
    Parameters.MessageBased.MessageServiceRoutine = USBPORT_MessageInterruptService;
    Parameters.MessageBased.FallBackServiceRoutine = USBPORT_InterruptService;
    Parameters.MessageBased.ServiceContext = FdoDevice;
    Parameters.MessageBased.SynchronizeIrql = Resources->InterruptLevel;

    Status = IoConnectInterruptEx(&Parameters);
    if (!NT_SUCCESS(Status))
        return Status;

    if (!Messages)
        return STATUS_UNSUCCESSFUL;

    /* The device had no messages but a line, and what came back is its interrupt object */
    if (Parameters.Version == CONNECT_LINE_BASED)
    {
        FdoExtension->InterruptObject = (PKINTERRUPT)Messages;
        return STATUS_SUCCESS;
    }

    FdoExtension->InterruptMessageInfo = Messages;
    FdoExtension->InterruptObject = Messages->MessageInfo[0].InterruptObject;
    FdoExtension->MessageInterruptsEnabled = TRUE;
    return STATUS_SUCCESS;
}

static
NTSTATUS
USBPORT_ConnectLine(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_RESOURCES Resources)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    KAFFINITY Affinity = Resources->InterruptAffinity;
    ULONG Vector = Resources->InterruptVector;
    KIRQL Level = Resources->InterruptLevel;

#if defined(_M_ARM64)
    /* The vector of a message needs the ITS and cannot be connected as a line */
    if (Resources->InterruptFlags & CM_RESOURCE_INTERRUPT_MESSAGE)
    {
        ULONG LineVector;
        KIRQL LineLevel;
        KAFFINITY LineAffinity;

        if (NT_SUCCESS(USBPORT_GetLegacyInterruptVector(FdoDevice, FdoExtension->CommonExtension.LowerPdoDevice,
                                                        &LineVector, &LineLevel, &LineAffinity)))
        {
            Vector = LineVector;
            Level = LineLevel;
            Affinity = LineAffinity;
            Resources->InterruptMode = LevelSensitive;
            Resources->ShareVector = TRUE;
        }
    }
#endif

    return IoConnectInterrupt(&FdoExtension->InterruptObject,
                              USBPORT_InterruptService,
                              FdoDevice,
                              NULL,
                              Vector,
                              Level,
                              Level,
                              Resources->InterruptMode,
                              Resources->ShareVector,
                              Affinity,
                              FALSE);
}

/* Nothing arrives before USBPORT_EnableLineInterrupt and the miniport's EnableInterrupts */
NTSTATUS
USBPORT_ConnectInterrupt(
    _In_ PDEVICE_OBJECT FdoDevice,
    _Inout_ PUSBPORT_RESOURCES Resources)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    NTSTATUS Status = STATUS_NOT_SUPPORTED;

    PAGED_CODE();

    USBPORT_SetLineInterruptDisable(FdoExtension, TRUE);

    /* Firmware describes the line of an xHCI controller as exclusive where other devices use it too */
    if ((FdoExtension->MiniPortInterface->Packet.MiniPortFlags & USB_MINIPORT_FLAGS_USB3) &&
        !(Resources->InterruptFlags & CM_RESOURCE_INTERRUPT_MESSAGE))
    {
        Resources->ShareVector = TRUE;
    }

    if ((Resources->InterruptFlags & CM_RESOURCE_INTERRUPT_MESSAGE) && Resources->InterruptMessageCount)
        Status = USBPORT_ConnectMessages(FdoDevice, Resources);

    if (!NT_SUCCESS(Status))
        Status = USBPORT_ConnectLine(FdoDevice, Resources);

    if (NT_SUCCESS(Status))
        InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_INT_CONNECTED);

    return Status;
}

VOID
USBPORT_EnableLineInterrupt(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    if (!FdoExtension->MessageInterruptsEnabled)
        USBPORT_SetLineInterruptDisable(FdoExtension, FALSE);
}

VOID
USBPORT_DisconnectInterrupt(
    _Inout_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    IO_DISCONNECT_INTERRUPT_PARAMETERS Parameters;

    PAGED_CODE();

    if (FdoExtension->InterruptMessageInfo)
    {
        RtlZeroMemory(&Parameters, sizeof(Parameters));
        Parameters.Version = CONNECT_MESSAGE_BASED;
        Parameters.ConnectionContext.InterruptMessageTable = FdoExtension->InterruptMessageInfo;
        IoDisconnectInterruptEx(&Parameters);
    }
    else if (FdoExtension->InterruptObject)
    {
        IoDisconnectInterrupt(FdoExtension->InterruptObject);
    }

    FdoExtension->InterruptMessageInfo = NULL;
    FdoExtension->InterruptObject = NULL;
    FdoExtension->MessageInterruptsEnabled = FALSE;
    InterlockedAnd((PLONG)&FdoExtension->Flags, ~USBPORT_FLAG_INT_CONNECTED);
}
