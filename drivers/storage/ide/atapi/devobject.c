/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The device object of a disk or a CD-ROM drive is created and freed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "device.h"

/* FUNCTIONS ******************************************************************/

/* The number at the end keeps the names apart: the device that was at this place before may still have its object */
static
CODE_SEG("PAGE")
PDEVICE_OBJECT
AtaDevCreateObject(
    _In_ PDEVICE_OBJECT Fdo,
    _In_ ULONG Channel,
    _In_ ATA_SCSI_ADDRESS Address)
{
    static LONG LastNumber = -1;
    WCHAR NameBuffer[sizeof("\\Device\\Ide\\IdeDeviceP4294967295T255L255-ffffffff")];
    UNICODE_STRING Name;
    PDEVICE_OBJECT Pdo;
    NTSTATUS Status;

    PAGED_CODE();

    NT_VERIFY(NT_SUCCESS(RtlStringCbPrintfW(NameBuffer,
                                            sizeof(NameBuffer),
                                            L"\\Device\\Ide\\IdeDeviceP%luT%luL%lu-%lx",
                                            Channel,
                                            (ULONG)Address.TargetId,
                                            (ULONG)Address.Lun,
                                            (ULONG)InterlockedIncrement(&LastNumber))));
    RtlInitUnicodeString(&Name, NameBuffer);

    Status = IoCreateDevice(Fdo->DriverObject, sizeof(ATAPORT_DEVICE_EXTENSION), &Name, FILE_DEVICE_MASS_STORAGE,
                            FILE_DEVICE_SECURE_OPEN, FALSE, &Pdo);
    if (!NT_SUCCESS(Status))
    {
        ERR("No device object '%wZ', status 0x%lx\n", &Name, Status);
        return NULL;
    }

    Pdo->Flags |= DO_DIRECT_IO;
    Pdo->AlignmentRequirement = max(Fdo->AlignmentRequirement, ATA_MIN_BUFFER_ALIGNMENT);

    return Pdo;
}

static
CODE_SEG("PAGE")
ULONG
AtaDevInitialFlags(
    _In_ PATAPORT_PORT_DATA PortData)
{
    /* The transfer modes are known after the first scan */
    ULONG Flags = DEVICE_UNINITIALIZED | DEVICE_PIO_ONLY;

    PAGED_CODE();

    if (PortData->PortFlags & PORT_FLAG_IS_EXTERNAL)
        Flags |= DEVICE_IS_PDO_REMOVABLE;
    if (PortData->PortFlags & PORT_FLAG_PIO_VIA_DMA)
        Flags |= DEVICE_PIO_VIA_DMA;
    if (PortData->PortFlags & PORT_FLAG_PIO_FOR_LBA48_XFER)
        Flags |= DEVICE_PIO_FOR_LBA48_XFER;

    return Flags;
}

static
CODE_SEG("PAGE")
VOID
AtaDevInitAddress(
    _Inout_ PATAPORT_IO_CONTEXT Device,
    _In_ ATA_SCSI_ADDRESS Address)
{
    PAGED_CODE();

    Device->AtaScsiAddress = Address;
    Device->TransportFlags = Address.TargetId;
    Device->DeviceSelect = IDE_DRIVE_SELECT | Address.Lun;

    /* Two devices share an IDE cable. An AHCI port selects its devices without this bit */
    if (!(Device->PortData->PortFlags & PORT_FLAG_IS_AHCI) && (Address.TargetId & 1))
        Device->DeviceSelect |= IDE_DRIVE_SELECT_SLAVE;
}

static
CODE_SEG("PAGE")
BOOLEAN
AtaDevInitQueue(
    _Inout_ PATAPORT_IO_CONTEXT Device)
{
    ULONG i, Depth = Device->PortData->QueueDepth;

    PAGED_CODE();

    KeInitializeSpinLock(&Device->QueueLock);
    InitializeListHead(&Device->DeviceQueueList);
    KeInitializeEvent(&Device->QueueStoppedEvent, NotificationEvent, FALSE);

    Device->Requests = ExAllocatePoolZero(NonPagedPool, Depth * sizeof(*Device->Requests), ATAPORT_TAG);
    if (!Device->Requests)
        return FALSE;

    for (i = 0; i < Depth; i++)
    {
        Device->Requests[i].Device = (PATA_IO_CONTEXT_COMMON)Device;
#if DBG
        Device->Requests[i].Signature = ATA_DEVICE_REQUEST_SIGNATURE;
#endif
    }

    Device->MaxRequestsBitmap = NUM_TO_BITMAP(Depth);
    Device->FreeRequestsBitmap = Device->MaxRequestsBitmap;

    return TRUE;
}

/* The I/O manager has zeroed the device extension */
static
CODE_SEG("PAGE")
BOOLEAN
AtaDevInitExtension(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _In_ PDEVICE_OBJECT Pdo,
    _In_ ATA_SCSI_ADDRESS Address)
{
    PATAPORT_DEVICE_EXTENSION DevExt = Pdo->DeviceExtension;
    PATAPORT_IO_CONTEXT Device = &DevExt->Device;

    PAGED_CODE();

    AtaPnpInitializeCommonExtension(&DevExt->Common, Pdo, ChanExt->Common.Flags & ~DO_IS_FDO);
    DevExt->Common.FdoExt = ChanExt;

    InitializeListHead(&DevExt->PowerIrpQueueList);
    KeInitializeEvent(&DevExt->Worker.EnumerationEvent, NotificationEvent, FALSE);
    KeInitializeEvent(&DevExt->Worker.ConfigureEvent, NotificationEvent, FALSE);

    /* Errors take modes away later on */
    DevExt->TransferModeAllowedMask = MAXULONG;

    Device->PortData = &ChanExt->PortData;
    Device->LocalBuffer = ChanExt->PortData.LocalBuffer;
    Device->SectorSize = ATA_MIN_SECTOR_SIZE;
    Device->DeviceFlags = AtaDevInitialFlags(&ChanExt->PortData);
    AtaDevInitAddress(Device, Address);

    return AtaDevInitQueue(Device);
}

CODE_SEG("PAGE")
PATAPORT_DEVICE_EXTENSION
AtaPdoCreateDevice(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _In_ ATA_SCSI_ADDRESS AtaScsiAddress)
{
    PDEVICE_OBJECT Pdo = AtaDevCreateObject(ChanExt->Common.Self, ChanExt->DeviceObjectNumber, AtaScsiAddress);

    PAGED_CODE();

    if (!Pdo)
        return NULL;

    if (AtaDevInitExtension(ChanExt, Pdo, AtaScsiAddress))
        return Pdo->DeviceExtension;

    AtaPdoFreeDevice(Pdo->DeviceExtension);
    return NULL;
}

/* Nobody uses the device any more, and it is not in the list of the channel */
CODE_SEG("PAGE")
VOID
AtaPdoFreeDevice(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PATAPORT_IO_CONTEXT Device = &DevExt->Device;
    PDEVICE_OBJECT Pdo = DevExt->Common.Self;

    PAGED_CODE();

    if (Device->PowerIdleCounter)
        PoRegisterDeviceForIdleDetection(Pdo, 0, 0, PowerDeviceD3);

    if (Device->Requests)
        ExFreePoolWithTag(Device->Requests, ATAPORT_TAG);
    if (DevExt->GtfDataBuffer)
        ExFreePoolWithTag(DevExt->GtfDataBuffer, ATAPORT_TAG);

    IoDeleteDevice(Pdo);
}
