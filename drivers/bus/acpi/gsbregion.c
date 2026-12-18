/*
 * PROJECT:     LiberNT ACPI Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GenericSerialBus operation regions served over the serial bus controller's SPB connections
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include <amlcode.h>
#include <spb.h>
#include <libernt/drivers/reshubio.h>
#include <ntstrsafe.h>

#define NDEBUG
#include <debug.h>

#define ACPI_GSB_REGION_TAG 'sGcA'

#define ACPI_GSB_SERIAL_BUS_DESCRIPTOR 0x8E
#define ACPI_GSB_SERIAL_BUS_TYPE_OFFSET 5
#define ACPI_GSB_SERIAL_BUS_MINIMUM_LENGTH 12

/* SMBus status codes (ACPI 6.5, table 12.10), which GenericSerialBus regions share (13.1.3) */
#define ACPI_GSB_STATUS_OK 0x00
#define ACPI_GSB_STATUS_UNKNOWN_FAILURE 0x07
#define ACPI_GSB_STATUS_ADDRESS_NOT_ACKNOWLEDGED 0x10
#define ACPI_GSB_STATUS_DEVICE_ERROR 0x11
#define ACPI_GSB_STATUS_TIMEOUT 0x18
#define ACPI_GSB_STATUS_UNSUPPORTED_PROTOCOL 0x19
#define ACPI_GSB_STATUS_BUSY 0x1A

/* ACPICA writes the Connection of the accessed field into the handler context, so it comes first */
typedef struct _ACPI_GSB_REGION
{
    ACPI_CONNECTION_INFO Connection;
    ULONG Signature;
    PDEVICE_OBJECT ControllerPdo;
    EX_RUNDOWN_REF Rundown;
} ACPI_GSB_REGION, *PACPI_GSB_REGION;

typedef struct _ACPI_GSB_REQUEST
{
    UCHAR WriteBuffer[1 + ACPI_MAX_GSBUS_DATA_SIZE];
    ULONG WriteLength;
    PUCHAR ReadBuffer;
    ULONG ReadLength;
} ACPI_GSB_REQUEST, *PACPI_GSB_REQUEST;

/* Maps a field access to the I2C transfers of its protocol (ACPI 6.5, 5.5.2.4.7.3) */
UCHAR
AcpiGsbPrepareRequest(
    _In_ UINT32 Function,
    _In_ ULONG Command,
    _In_ ULONG AccessLength,
    _Inout_updates_bytes_(ACPI_SERIAL_HEADER_SIZE + ACPI_MAX_GSBUS_DATA_SIZE) PUCHAR Buffer,
    _Out_ PACPI_GSB_REQUEST Request)
{
    BOOLEAN Write = (Function & ACPI_IO_MASK) == ACPI_WRITE;
    PUCHAR Data = Buffer + ACPI_SERIAL_HEADER_SIZE;
    ULONG Length;
    BOOLEAN SendCommand;

    ASSERT(Buffer != NULL);
    ASSERT(Request != NULL);
    ASSERT(Command <= MAXUCHAR);
    ASSERT(AccessLength <= ACPI_MAX_GSBUS_DATA_SIZE);

    Request->WriteLength = 0;
    Request->ReadBuffer = NULL;
    Request->ReadLength = 0;

    switch (Function >> 16)
    {
        case AML_FIELD_ATTRIB_SEND_RECEIVE:
            SendCommand = FALSE;
            Length = 1;
            break;

        case AML_FIELD_ATTRIB_BYTE:
            SendCommand = TRUE;
            Length = 1;
            break;

        case AML_FIELD_ATTRIB_WORD:
            SendCommand = TRUE;
            Length = 2;
            break;

        case AML_FIELD_ATTRIB_BYTES:
            SendCommand = TRUE;
            Length = AccessLength;
            break;

        case AML_FIELD_ATTRIB_RAW_BYTES:
            SendCommand = FALSE;
            Length = AccessLength;
            break;

        case AML_FIELD_ATTRIB_PROCESS_CALL:
            Request->WriteBuffer[0] = (UCHAR)Command;
            RtlCopyMemory(&Request->WriteBuffer[1], Data, 2);
            Request->WriteLength = 3;
            Request->ReadBuffer = Data;
            Request->ReadLength = 2;
            return ACPI_GSB_STATUS_OK;

        default:
            /* TODO: Quick, Block, BlockProcessCall and RawProcessBytes */
            return ACPI_GSB_STATUS_UNSUPPORTED_PROTOCOL;
    }

    if (Length == 0)
        return ACPI_GSB_STATUS_UNSUPPORTED_PROTOCOL;

    ASSERT(Length <= ACPI_MAX_GSBUS_DATA_SIZE);
    if (SendCommand)
        Request->WriteBuffer[Request->WriteLength++] = (UCHAR)Command;

    if (Write)
    {
        RtlCopyMemory(&Request->WriteBuffer[Request->WriteLength], Data, Length);
        Request->WriteLength += Length;
    }
    else
    {
        Request->ReadBuffer = Data;
        Request->ReadLength = Length;
    }

    ASSERT(Request->WriteLength <= sizeof(Request->WriteBuffer));
    ASSERT(Request->WriteLength != 0 || Request->ReadLength != 0);
    return ACPI_GSB_STATUS_OK;
}

UCHAR
AcpiGsbTransferStatus(
    _In_ NTSTATUS Status)
{
    if (NT_SUCCESS(Status))
        return ACPI_GSB_STATUS_OK;

    switch (Status)
    {
        case STATUS_NO_SUCH_DEVICE:
            return ACPI_GSB_STATUS_ADDRESS_NOT_ACKNOWLEDGED;

        case STATUS_DEVICE_PROTOCOL_ERROR:
            return ACPI_GSB_STATUS_DEVICE_ERROR;

        case STATUS_IO_TIMEOUT:
            return ACPI_GSB_STATUS_TIMEOUT;

        case STATUS_NOT_SUPPORTED:
            return ACPI_GSB_STATUS_UNSUPPORTED_PROTOCOL;

        case STATUS_DEVICE_BUSY:
            return ACPI_GSB_STATUS_BUSY;

        default:
            return ACPI_GSB_STATUS_UNKNOWN_FAILURE;
    }
}

/* Length of the I2cSerialBus descriptor that starts Connection, or 0 if it does not start with one */
ULONG
AcpiGsbI2cConnectionLength(
    _In_reads_bytes_(Length) const UCHAR *Connection,
    _In_ ULONG Length)
{
    ULONG DescriptorLength;

    if (Connection == NULL || Length < ACPI_GSB_SERIAL_BUS_MINIMUM_LENGTH ||
        Connection[0] != ACPI_GSB_SERIAL_BUS_DESCRIPTOR ||
        Connection[ACPI_GSB_SERIAL_BUS_TYPE_OFFSET] != ACPI_RESOURCE_SERIAL_TYPE_I2C)
    {
        return 0;
    }

    DescriptorLength = 3 + (Connection[1] | ((ULONG)Connection[2] << 8));
    if (DescriptorLength < ACPI_GSB_SERIAL_BUS_MINIMUM_LENGTH || DescriptorLength > Length)
        return 0;

    return DescriptorLength;
}

#ifndef UNIT_TEST
static
ULONGLONG
AcpiGsbConnectionId(
    _In_reads_bytes_(Length) const UCHAR *Connection,
    _In_ ULONG Length)
{
    ULONGLONG Hash = 1469598103934665603ULL;
    ULONG Index;

    Hash ^= ACPI_ADR_SPACE_GSBUS;
    Hash *= 1099511628211ULL;
    for (Index = 0; Index < Length; Index++)
    {
        Hash ^= Connection[Index];
        Hash *= 1099511628211ULL;
    }
    return Hash ? Hash : 1;
}

static
NTSTATUS
AcpiGsbCallDevice(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PFILE_OBJECT FileObject,
    _In_ ULONG IoControlCode,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength)
{
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IoControlCode, DeviceObject, Input, InputLength, NULL, 0, FALSE, &Event, &IoStatus);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;
    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    return Status;
}

static
NTSTATUS
AcpiGsbRegisterConnection(
    _In_ PACPI_GSB_REGION Region,
    _In_reads_bytes_(Length) const UCHAR *Connection,
    _In_ ULONG Length,
    _In_ ULONGLONG ConnectionId)
{
    static const UNICODE_STRING ResourceHubName = RTL_CONSTANT_STRING(RESOURCE_HUB_DEVICE_NAME);
    PRH_REGISTER_CONNECTION_INPUT Input;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    ULONG InputLength;
    NTSTATUS Status;

    ASSERT(Length != 0);
    ASSERT(Length <= MAXUSHORT);

    InputLength = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) + Length;
    Input = ExAllocatePoolZero(PagedPool, InputLength, ACPI_GSB_REGION_TAG);
    if (Input == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Input->Version = RH_REGISTER_CONNECTION_VERSION;
    Input->ConnectionId.QuadPart = ConnectionId;
    Input->Class = CM_RESOURCE_CONNECTION_CLASS_SERIAL;
    Input->Type = CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C;
    Input->ControllerDevice = Region->ControllerPdo;
    Input->PropertiesLength = Length;
    RtlCopyMemory(Input->Properties, Connection, Length);

    Status = IoGetDeviceObjectPointer((PUNICODE_STRING)&ResourceHubName, FILE_READ_DATA | FILE_WRITE_DATA, &FileObject, &DeviceObject);
    if (NT_SUCCESS(Status))
    {
        Status = AcpiGsbCallDevice(DeviceObject, NULL, IOCTL_RH_REGISTER_CONNECTION, Input, InputLength);
        ObDereferenceObject(FileObject);
    }

    ExFreePoolWithTag(Input, ACPI_GSB_REGION_TAG);
    return Status;
}

static
NTSTATUS
AcpiGsbTransfer(
    _In_ PACPI_GSB_REGION Region,
    _In_reads_bytes_(Length) const UCHAR *Connection,
    _In_ ULONG Length,
    _In_ PACPI_GSB_REQUEST Request)
{
    SPB_TRANSFER_LIST_AND_ENTRIES(2) Sequence;
    WCHAR PathBuffer[RESOURCE_HUB_PATH_CHARS];
    UNICODE_STRING Path;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    ULONGLONG ConnectionId;
    ULONG Count = 0;
    NTSTATUS Status;

    ConnectionId = AcpiGsbConnectionId(Connection, Length);
    Status = AcpiGsbRegisterConnection(Region, Connection, Length, ConnectionId);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = RtlStringCbPrintfW(PathBuffer, sizeof(PathBuffer), L"%ls%08lx%08lx", RESOURCE_HUB_DEVICE_NAME_PREFIX,
                                (ULONG)(ConnectionId >> 32), (ULONG)ConnectionId);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlInitUnicodeString(&Path, PathBuffer);

    Status = IoGetDeviceObjectPointer(&Path, FILE_READ_DATA | FILE_WRITE_DATA, &FileObject, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;

    SPB_TRANSFER_LIST_INIT(&Sequence.List, (Request->WriteLength != 0) + (Request->ReadLength != 0));
    if (Request->WriteLength != 0)
    {
        Sequence.List.Transfers[Count++] = SPB_TRANSFER_LIST_ENTRY_INIT_NON_PAGED(SpbTransferDirectionToDevice, 0,
                                                                                  Request->WriteBuffer, Request->WriteLength);
    }
    if (Request->ReadLength != 0)
    {
        Sequence.List.Transfers[Count++] = SPB_TRANSFER_LIST_ENTRY_INIT_NON_PAGED(SpbTransferDirectionFromDevice, 0,
                                                                                  Request->ReadBuffer, Request->ReadLength);
    }
    ASSERT(Count != 0);
    ASSERT(Sequence.List.TransferCount == Count);

    Status = AcpiGsbCallDevice(DeviceObject, FileObject, IOCTL_SPB_EXECUTE_SEQUENCE, &Sequence, sizeof(Sequence));
    ObDereferenceObject(FileObject);
    return Status;
}
#endif

static
ACPI_STATUS
ACPI_SYSTEM_XFACE
AcpiGsbRegionSetup(
    _In_ ACPI_HANDLE RegionHandle,
    _In_ UINT32 Function,
    _In_ PVOID HandlerContext,
    _Outptr_result_maybenull_ PVOID *RegionContext)
{
    PACPI_GSB_REGION Region = HandlerContext;

    ASSERT(Region != NULL);
    ASSERT(Region->Signature == ACPI_GSB_REGION_TAG);
    ASSERT(RegionContext != NULL);

    *RegionContext = (Function == ACPI_REGION_ACTIVATE) ? RegionHandle : NULL;
    return AE_OK;
}

static
ACPI_STATUS
ACPI_SYSTEM_XFACE
AcpiGsbRegionHandler(
    _In_ UINT32 Function,
    _In_ ACPI_PHYSICAL_ADDRESS Address,
    _In_ UINT32 BitWidth,
    _Inout_ UINT64 *Value,
    _In_ PVOID HandlerContext,
    _In_opt_ PVOID RegionContext)
{
    PACPI_GSB_REGION Region = HandlerContext;
    PACPI_GSB_REQUEST Request;
    PUCHAR Buffer = (PUCHAR)Value;
    ULONG ConnectionLength;
    UCHAR TransferStatus;

    UNREFERENCED_PARAMETER(BitWidth);
    UNREFERENCED_PARAMETER(RegionContext);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Region != NULL);
    ASSERT(Region->Signature == ACPI_GSB_REGION_TAG);

    /* Address is the command value of the field, Value the region's Status/Length/Data buffer */
    if (Buffer == NULL || Address > MAXUCHAR)
        return AE_BAD_PARAMETER;

    ConnectionLength = AcpiGsbI2cConnectionLength(Region->Connection.Connection, Region->Connection.Length);
    if (ConnectionLength == 0)
    {
        /* TODO: SPI and UART connections */
        Buffer[0] = ACPI_GSB_STATUS_UNSUPPORTED_PROTOCOL;
        return AE_OK;
    }

    Request = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Request), ACPI_GSB_REGION_TAG);
    if (Request == NULL)
        return AE_NO_MEMORY;

    TransferStatus = AcpiGsbPrepareRequest(Function, (ULONG)Address, Region->Connection.AccessLength, Buffer, Request);
    if (TransferStatus == ACPI_GSB_STATUS_OK)
    {
        if (!ExAcquireRundownProtection(&Region->Rundown))
        {
            ExFreePoolWithTag(Request, ACPI_GSB_REGION_TAG);
            return AE_NOT_EXIST;
        }
        TransferStatus = AcpiGsbTransferStatus(AcpiGsbTransfer(Region, Region->Connection.Connection, ConnectionLength, Request));
        ExReleaseRundownProtection(&Region->Rundown);
    }

    ExFreePoolWithTag(Request, ACPI_GSB_REGION_TAG);

    /* A failed transaction is reported to AML through Status, which firmware checks after the access */
    Buffer[0] = TransferStatus;
    return AE_OK;
}

static
NTSTATUS
AcpiGsbRegionConnect(
    _In_ PPDO_DEVICE_DATA DeviceData)
{
    PACPI_GSB_REGION Region;
    PVOID Previous;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(DeviceData->AcpiHandle != NULL);

    Region = ExAllocatePoolZero(NonPagedPool, sizeof(*Region), ACPI_GSB_REGION_TAG);
    if (Region == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    Region->Signature = ACPI_GSB_REGION_TAG;
    Region->ControllerPdo = DeviceData->Common.Self;
    ExInitializeRundownProtection(&Region->Rundown);

    Previous = InterlockedCompareExchangePointer(&DeviceData->GsbRegion, Region, NULL);
    ASSERT(Previous == NULL);
    if (Previous != NULL)
    {
        ExFreePoolWithTag(Region, ACPI_GSB_REGION_TAG);
        return STATUS_INVALID_DEVICE_STATE;
    }

    /* Installing the handler runs _REG(GenericSerialBus, 1) for the controller's regions */
    Status = AcpiOpRegionAcpiStatusToNtStatus(AcpiInstallAddressSpaceHandler(DeviceData->AcpiHandle,
                                                                             ACPI_ADR_SPACE_GSBUS,
                                                                             AcpiGsbRegionHandler,
                                                                             AcpiGsbRegionSetup,
                                                                             Region));
    if (!NT_SUCCESS(Status))
    {
        Previous = InterlockedExchangePointer(&DeviceData->GsbRegion, NULL);
        ASSERT(Previous == Region);
        ExFreePoolWithTag(Region, ACPI_GSB_REGION_TAG);
        return Status;
    }

    return STATUS_SUCCESS;
}

static
VOID
AcpiGsbRegionDisconnect(
    _In_ PPDO_DEVICE_DATA DeviceData)
{
    PACPI_GSB_REGION Region;
    ACPI_STATUS AcpiStatus;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    Region = InterlockedExchangePointer(&DeviceData->GsbRegion, NULL);
    if (Region == NULL)
        return;

    ASSERT(Region->Signature == ACPI_GSB_REGION_TAG);
    ASSERT(Region->ControllerPdo == DeviceData->Common.Self);

    /* Removing the handler runs _REG(GenericSerialBus, 0); an access already in the handler finishes first */
    AcpiStatus = AcpiRemoveAddressSpaceHandler(DeviceData->AcpiHandle, ACPI_ADR_SPACE_GSBUS, AcpiGsbRegionHandler);
    ASSERT(ACPI_SUCCESS(AcpiStatus));
    ExWaitForRundownProtectionRelease(&Region->Rundown);

    Region->Signature = 0;
    ExFreePoolWithTag(Region, ACPI_GSB_REGION_TAG);
}

/* A serial bus controller serves its GenericSerialBus regions while its SPB connections can be opened */
VOID
AcpiGsbRegionUpdate(
    _In_ PPDO_DEVICE_DATA DeviceData,
    _In_ BOOLEAN ControllerReady)
{
    PFDO_DEVICE_DATA FdoData;
    BOOLEAN Connected;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(DeviceData->ParentFdo != NULL);

    if (DeviceData->AcpiHandle == NULL || !BuspDeclaresRegionSpace(DeviceData->AcpiHandle, ACPI_ADR_SPACE_GSBUS))
        return;

    FdoData = DeviceData->ParentFdo->DeviceExtension;
    KeWaitForSingleObject(&FdoData->GsbRegionLock, Executive, KernelMode, FALSE, NULL);

    Connected = ReadPointerAcquire(&DeviceData->GsbRegion) != NULL;
    if (ControllerReady && !Connected && !DeviceData->GsbRegionClosed)
    {
        NTSTATUS Status;

        Status = AcpiGsbRegionConnect(DeviceData);

        if (!NT_SUCCESS(Status))
            DPRINT1("ACPI: GenericSerialBus handler for %p not installed (0x%08lx)\n", DeviceData->AcpiHandle, Status);
    }
    else if (!ControllerReady && Connected)
    {
        AcpiGsbRegionDisconnect(DeviceData);
    }

    KeReleaseMutex(&FdoData->GsbRegionLock, FALSE);
}

/* The PDO is going away: its regions stay unserved until a new PDO is created for the node */
VOID
AcpiGsbRegionClose(
    _In_ PPDO_DEVICE_DATA DeviceData)
{
    PFDO_DEVICE_DATA FdoData;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (DeviceData->ParentFdo == NULL)
    {
        ASSERT(ReadPointerAcquire(&DeviceData->GsbRegion) == NULL);
        return;
    }

    FdoData = DeviceData->ParentFdo->DeviceExtension;
    KeWaitForSingleObject(&FdoData->GsbRegionLock, Executive, KernelMode, FALSE, NULL);
    DeviceData->GsbRegionClosed = TRUE;
    AcpiGsbRegionDisconnect(DeviceData);
    ASSERT(ReadPointerAcquire(&DeviceData->GsbRegion) == NULL);
    KeReleaseMutex(&FdoData->GsbRegionLock, FALSE);
}
