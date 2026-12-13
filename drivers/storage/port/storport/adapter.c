/*
 * PROJECT:     LiberNT Storport Driver
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Adapter IOCTLs of the port device: inquiry data and capabilities
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#define NDEBUG
#include <debug.h>

#define PORT_INQUIRY_ENTRY_SIZE ALIGN_UP_BY(FIELD_OFFSET(SCSI_INQUIRY_DATA, InquiryData) + INQUIRYDATABUFFERSIZE, sizeof(ULONG))

static
NTSTATUS
PortAdapterInquiryData(
    _In_ PFDO_DEVICE_EXTENSION Adapter,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    ULONG OutputLength = Stack->Parameters.DeviceIoControl.OutputBufferLength;
    PUCHAR Output = Irp->AssociatedIrp.SystemBuffer;
    PSCSI_ADAPTER_BUS_INFO BusInfo = (PSCSI_ADAPTER_BUS_INFO)Output;
    ULONG Buses = Adapter->Miniport.PortConfig.NumberOfBuses;
    ULONG Header, Size, Offset, Bus, Count;
    PSCSI_INQUIRY_DATA Previous;
    PPDO_DEVICE_EXTENSION Pdo;
    KLOCK_QUEUE_HANDLE LockHandle;
    PLIST_ENTRY Entry;

    if (Buses == 0 || Buses > RTL_NUMBER_OF(Adapter->Miniport.PortConfig.InitiatorBusId))
        Buses = 1;
    Header = FIELD_OFFSET(SCSI_ADAPTER_BUS_INFO, BusData) + Buses * sizeof(SCSI_BUS_DATA);

    KeAcquireInStackQueuedSpinLock(&Adapter->PdoListLock, &LockHandle);

    Count = 0;
    for (Entry = Adapter->PdoListHead.Flink; Entry != &Adapter->PdoListHead; Entry = Entry->Flink)
    {
        Pdo = CONTAINING_RECORD(Entry, PDO_DEVICE_EXTENSION, PdoListEntry);
        if (Pdo->InquiryBuffer != NULL && Pdo->Bus < Buses)
            Count++;
    }
    Size = Header + Count * PORT_INQUIRY_ENTRY_SIZE;
    if (Output == NULL || OutputLength < Size)
    {
        KeReleaseInStackQueuedSpinLock(&LockHandle);
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(Output, Size);
    BusInfo->NumberOfBuses = (UCHAR)Buses;
    Offset = Header;
    for (Bus = 0; Bus < Buses; Bus++)
    {
        BusInfo->BusData[Bus].InitiatorBusId = Adapter->Miniport.PortConfig.InitiatorBusId[Bus];
        Previous = NULL;
        for (Entry = Adapter->PdoListHead.Flink; Entry != &Adapter->PdoListHead; Entry = Entry->Flink)
        {
            PSCSI_INQUIRY_DATA Inquiry;

            Pdo = CONTAINING_RECORD(Entry, PDO_DEVICE_EXTENSION, PdoListEntry);
            if (Pdo->InquiryBuffer == NULL || Pdo->Bus != Bus)
                continue;

            ASSERT(Offset + PORT_INQUIRY_ENTRY_SIZE <= Size);
            Inquiry = (PSCSI_INQUIRY_DATA)(Output + Offset);
            if (Previous == NULL)
                BusInfo->BusData[Bus].InquiryDataOffset = Offset;
            else
                Previous->NextInquiryDataOffset = Offset;
            Inquiry->PathId = (UCHAR)Pdo->Bus;
            Inquiry->TargetId = (UCHAR)Pdo->Target;
            Inquiry->Lun = (UCHAR)Pdo->Lun;
            Inquiry->DeviceClaimed = Pdo->DeviceClaimed;
            Inquiry->InquiryDataLength = INQUIRYDATABUFFERSIZE;
            RtlCopyMemory(Inquiry->InquiryData, Pdo->InquiryBuffer, INQUIRYDATABUFFERSIZE);
            BusInfo->BusData[Bus].NumberOfLogicalUnits++;
            Previous = Inquiry;
            Offset += PORT_INQUIRY_ENTRY_SIZE;
        }
    }

    KeReleaseInStackQueuedSpinLock(&LockHandle);

    ASSERT(Offset == Size);
    Irp->IoStatus.Information = Size;
    return STATUS_SUCCESS;
}

static
NTSTATUS
PortAdapterCapabilities(
    _In_ PFDO_DEVICE_EXTENSION Adapter,
    _Inout_ PIRP Irp,
    _In_ ULONG MaximumPhysicalPages)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PIO_SCSI_CAPABILITIES Capabilities = Irp->AssociatedIrp.SystemBuffer;
    PPORT_CONFIGURATION_INFORMATION PortConfig = &Adapter->Miniport.PortConfig;

    if (Capabilities == NULL || Stack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Capabilities))
        return STATUS_BUFFER_TOO_SMALL;

    RtlZeroMemory(Capabilities, sizeof(*Capabilities));
    Capabilities->Length = sizeof(*Capabilities);
    Capabilities->MaximumTransferLength = PortConfig->MaximumTransferLength;
    Capabilities->MaximumPhysicalPages = MaximumPhysicalPages;
    Capabilities->AlignmentMask = PortConfig->AlignmentMask;
    Capabilities->TaggedQueuing = PortConfig->TaggedQueuing;
    Capabilities->AdapterScansDown = PortConfig->AdapterScansDown;
    Capabilities->AdapterUsesPio = PortConfig->VirtualDevice;
    Irp->IoStatus.Information = sizeof(*Capabilities);
    return STATUS_SUCCESS;
}

NTSTATUS
PortAdapterDeviceControl(
    _In_ PFDO_DEVICE_EXTENSION Adapter,
    _Inout_ PIRP Irp,
    _In_ ULONG MaximumPhysicalPages)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    ASSERT(Adapter->ExtensionType == FdoExtension);
    ASSERT(Irp->IoStatus.Information == 0);

    switch (Stack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_SCSI_GET_INQUIRY_DATA:
            return PortAdapterInquiryData(Adapter, Irp);

        case IOCTL_SCSI_GET_CAPABILITIES:
            return PortAdapterCapabilities(Adapter, Irp, MaximumPhysicalPages);

        default:
            return STATUS_NOT_SUPPORTED;
    }
}
