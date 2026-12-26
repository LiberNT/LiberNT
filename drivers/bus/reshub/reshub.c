/*
 * PROJECT:     LiberNT Resource Hub
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Broker firmware connection properties by connection ID
 */

#include <ntifs.h>
#include <initguid.h>
#include <spb.h>
#include <libernt/drivers/reshubio.h>
#include <libernt/drivers/inteli2c.h>
#include <ntstrsafe.h>
#include <pseh/pseh2.h>

#define NDEBUG
#include <debug.h>

#define RH_TAG 'bHuR'

#define RH_AML_LARGE_HEADER_LENGTH 3
#define RH_AML_SERIAL_TYPE 5
#define RH_AML_SERIAL_TYPE_FLAGS 7
#define RH_AML_SERIAL_TYPE_DATA_LENGTH 10
#define RH_AML_SERIAL_TYPE_DATA 12
#define RH_AML_I2C_MINIMUM_LENGTH 18
#define RH_AML_I2C_TYPE 1
#define RH_AML_I2C_CONNECTION_SPEED 12
#define RH_AML_I2C_SLAVE_ADDRESS 16

#define RH_AML_GPIO_CONNECTION_TYPE 4
#define RH_AML_GPIO_PIN_CONFIGURATION 9
#define RH_AML_GPIO_DRIVE_STRENGTH 10
#define RH_AML_GPIO_DEBOUNCE_TIMEOUT 12
#define RH_AML_GPIO_MINIMUM_LENGTH 14
#define RH_AML_SPI_TYPE 2
#define RH_AML_SPI_DATA_BIT_LENGTH 16
#define RH_AML_SPI_CLOCK_PHASE 17
#define RH_AML_SPI_CLOCK_POLARITY 18
#define RH_AML_SPI_DEVICE_SELECTION 19
#define RH_AML_SPI_MINIMUM_LENGTH 21
#define RH_AML_SPI_DEVICE_POLARITY_HIGH 0x0002
#define RH_AML_UART_TYPE 3
#define RH_AML_UART_RX_FIFO 16
#define RH_AML_UART_TX_FIFO 18
#define RH_AML_UART_PARITY 20
#define RH_AML_UART_MINIMUM_LENGTH 22
#define RH_ALLOCATED_CONNECTION_ID_BASE 0x8000000200000000ULL

#define RH_SPB_MAXIMUM_TRANSFERS 64
#define RH_SPB_MAXIMUM_BUFFER_LIST_ENTRIES 1024
#define RH_SPB_MAXIMUM_REQUEST_LENGTH (1024 * 1024)

typedef struct _RH_CONNECTION_ENTRY
{
    LIST_ENTRY ListEntry;
    LARGE_INTEGER ConnectionId;
    LONG ReferenceCount;
    BOOLEAN Deleted;
    UCHAR Class;
    UCHAR Type;
    BOOLEAN Allocated;
    BOOLEAN Temporary;
    BOOLEAN ReferencedController;
    PFILE_OBJECT Owner;
    ULONG InterruptVector;
    PDEVICE_OBJECT ControllerDevice;
    ULONG PropertiesLength;
    UCHAR Properties[ANYSIZE_ARRAY];
} RH_CONNECTION_ENTRY, *PRH_CONNECTION_ENTRY;

typedef struct _RH_FILE_CONTEXT
{
    PRH_CONNECTION_ENTRY Connection;
    ULONG ControllerIndex;
    ULONG LockDepth;
    PFILE_OBJECT I2cFileObject;
    PDEVICE_OBJECT I2cDeviceObject;
    ULONG ConnectionSpeed;
    USHORT SlaveAddress;
    USHORT AddressMode;
} RH_FILE_CONTEXT, *PRH_FILE_CONTEXT;

typedef struct _RH_I2C_GATE
{
    KSPIN_LOCK StateLock;
    KEVENT StateChanged;
    PRH_FILE_CONTEXT Owner;
    ULONG OwnerDepth;
    ULONG ActiveTransfers;
    ULONG LockWaiters;
} RH_I2C_GATE, *PRH_I2C_GATE;

static LIST_ENTRY RhConnectionList;
static FAST_MUTEX RhConnectionLock;
static ULONGLONG RhNextAllocatedConnectionId = RH_ALLOCATED_CONNECTION_ID_BASE;
static PDEVICE_OBJECT RhDeviceObject;
static UNICODE_STRING RhSymbolicName;
static RH_I2C_GATE RhI2cGates[8];

static
NTSTATUS
RhSendSynchronousIoctl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG IoControlCode,
    _Inout_updates_bytes_(BufferLength) PVOID Buffer,
    _In_ ULONG BufferLength);

static
VOID
RhReleaseAllI2cLocks(
    _Inout_ PRH_FILE_CONTEXT Context)
{
    PRH_I2C_GATE Gate;
    KIRQL OldIrql;

    if (!Context->LockDepth || Context->ControllerIndex >= RTL_NUMBER_OF(RhI2cGates))
        return;
    Gate = &RhI2cGates[Context->ControllerIndex];
    KeAcquireSpinLock(&Gate->StateLock, &OldIrql);
    if (Gate->Owner == Context)
    {
        Gate->Owner = NULL;
        Gate->OwnerDepth = 0;
        Context->LockDepth = 0;
        KeSetEvent(&Gate->StateChanged, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&Gate->StateLock, OldIrql);
}

static
PRH_CONNECTION_ENTRY
RhFindConnectionLocked(
    _In_ LARGE_INTEGER ConnectionId)
{
    PLIST_ENTRY Link;

    ASSERT(KeGetCurrentIrql() == APC_LEVEL);

    for (Link = RhConnectionList.Flink; Link != &RhConnectionList; Link = Link->Flink)
    {
        PRH_CONNECTION_ENTRY Entry = CONTAINING_RECORD(Link, RH_CONNECTION_ENTRY, ListEntry);

        if (!Entry->Deleted && (Entry->ConnectionId.QuadPart == ConnectionId.QuadPart ||
            (Entry->InterruptVector && RH_SECONDARY_INTERRUPT_CONNECTION_ID(Entry->InterruptVector) == (ULONGLONG)ConnectionId.QuadPart)))
            return Entry;
    }
    return NULL;
}

static
BOOLEAN
RhParseConnectionId(
    _In_ PUNICODE_STRING FileName,
    _Out_ PLARGE_INTEGER ConnectionId)
{
    ULONGLONG Value = 0;
    USHORT Index = 0;
    USHORT Digits = 0;

    if (!FileName || !FileName->Buffer)
        return FALSE;
    if (FileName->Length >= sizeof(WCHAR) && FileName->Buffer[0] == L'\\')
        Index++;
    while (Index < FileName->Length / sizeof(WCHAR))
    {
        WCHAR Character = FileName->Buffer[Index++];
        UCHAR Digit;

        if (Character >= L'0' && Character <= L'9')
            Digit = (UCHAR)(Character - L'0');
        else if (Character >= L'a' && Character <= L'f')
            Digit = (UCHAR)(Character - L'a' + 10);
        else if (Character >= L'A' && Character <= L'F')
            Digit = (UCHAR)(Character - L'A' + 10);
        else
            return FALSE;
        if (++Digits > 16)
            return FALSE;
        Value = (Value << 4) | Digit;
    }
    if (Digits != 16)
        return FALSE;
    ConnectionId->QuadPart = Value;
    return TRUE;
}


static
BOOLEAN
RhHasLegacyInterface(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ const GUID *InterfaceGuid)
{
    PWCHAR InterfaceList = NULL;
    BOOLEAN Present;

    if (!NT_SUCCESS(IoGetDeviceInterfaces(InterfaceGuid, Pdo, 0, &InterfaceList)))
        return FALSE;
    Present = InterfaceList[0] != UNICODE_NULL;
    ExFreePool(InterfaceList);
    return Present;
}

static
BOOLEAN
RhShouldReparse(
    _In_ PRH_CONNECTION_ENTRY Entry)
{
    PDEVICE_OBJECT Pdo = Entry->ControllerDevice;
    PDEVICE_OBJECT Top;
    BOOLEAN Attached;

    if (!Pdo)
        return FALSE;
    Top = IoGetAttachedDeviceReference(Pdo);
    Attached = Top != Pdo;
    ObDereferenceObject(Top);
    if (!Attached)
        return FALSE;
    return !RhHasLegacyInterface(Pdo, &GUID_DEVINTERFACE_INTEL_I2C);
}

static
NTSTATUS
RhReparseToController(
    _In_ PFILE_OBJECT FileObject,
    _In_ PRH_CONNECTION_ENTRY Entry)
{
    POBJECT_NAME_INFORMATION NameInfo;
    ULONG NameLength = 0;
    USHORT NewLength;
    PWCHAR NewBuffer;
    NTSTATUS Status;

    Status = ObQueryNameString(Entry->ControllerDevice, NULL, 0, &NameLength);
    if (Status != STATUS_INFO_LENGTH_MISMATCH || !NameLength)
        return STATUS_OBJECT_NAME_NOT_FOUND;
    NameInfo = ExAllocatePoolWithTag(PagedPool, NameLength, RH_TAG);
    if (!NameInfo)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = ObQueryNameString(Entry->ControllerDevice, NameInfo, NameLength, &NameLength);
    if (!NT_SUCCESS(Status) || !NameInfo->Name.Length)
    {
        ExFreePoolWithTag(NameInfo, RH_TAG);
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }

    NewLength = NameInfo->Name.Length + sizeof(WCHAR) + RESOURCE_HUB_CONNECTION_FILE_SIZE;
    NewBuffer = ExAllocatePoolWithTag(PagedPool, NewLength, RH_TAG);
    if (!NewBuffer)
    {
        ExFreePoolWithTag(NameInfo, RH_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(NewBuffer, NameInfo->Name.Buffer, NameInfo->Name.Length);
    NewBuffer[NameInfo->Name.Length / sizeof(WCHAR)] = L'\\';
    RtlStringCchPrintfW(NewBuffer + NameInfo->Name.Length / sizeof(WCHAR) + 1,
                        RESOURCE_HUB_CONNECTION_FILE_CHARS,
                        L"%08lx%08lx",
                        Entry->ConnectionId.HighPart,
                        Entry->ConnectionId.LowPart);
    ExFreePoolWithTag(NameInfo, RH_TAG);

    if (FileObject->FileName.Buffer)
        ExFreePoolWithTag(FileObject->FileName.Buffer, 0);
    FileObject->FileName.Buffer = NewBuffer;
    FileObject->FileName.MaximumLength = NewLength;
    FileObject->FileName.Length = NewLength - sizeof(UNICODE_NULL);
    return STATUS_REPARSE;
}

static VOID
RhDestroyConnection(PRH_CONNECTION_ENTRY Entry)
{
    ASSERT(!Entry->ReferenceCount);
    if (Entry->ReferencedController)
        ObDereferenceObject(Entry->ControllerDevice);
    ExFreePoolWithTag(Entry, RH_TAG);
}

static VOID
RhReleaseConnection(PRH_CONNECTION_ENTRY Entry, PFILE_OBJECT Owner)
{
    BOOLEAN Free;
    LONG References;

    ASSERT(!!Entry != !!Owner);
    ExAcquireFastMutex(&RhConnectionLock);
    if (Owner)
    {
        ASSERT(!Owner->FsContext);
        Entry = Owner->FsContext2;
        if (!Entry)
        {
            ExReleaseFastMutex(&RhConnectionLock);
            return;
        }
        ASSERT(Entry->Temporary || Entry->Owner == Owner);
        ASSERT(!Entry->Deleted);
        ASSERT(!Entry->Allocated);
        ASSERT(Entry->ReferencedController == (Entry->ControllerDevice != NULL));
        ASSERT(!Entry->Temporary || Entry->ReferencedController);
        Entry->Owner = NULL;
        Owner->FsContext2 = NULL;
        RemoveEntryList(&Entry->ListEntry);
        Entry->Deleted = TRUE;
    }
    References = InterlockedDecrement(&Entry->ReferenceCount);
    ASSERT(References >= 0);
    Free = !References && Entry->Deleted;
    ExReleaseFastMutex(&RhConnectionLock);
    if (Free)
        RhDestroyConnection(Entry);
}

static
NTSTATUS
NTAPI
RhCreateClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IrpStack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = IrpStack->FileObject;
    PRH_FILE_CONTEXT Context;
    PRH_CONNECTION_ENTRY Entry;
    LARGE_INTEGER ConnectionId;
    NTSTATUS Status = STATUS_SUCCESS;

    UNREFERENCED_PARAMETER(DeviceObject);
    if (IrpStack->MajorFunction == IRP_MJ_CREATE && FileObject->FileName.Length)
    {
        if (!RhParseConnectionId(&FileObject->FileName, &ConnectionId))
            Status = STATUS_OBJECT_NAME_INVALID;
        else
        {
            Context = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Context), RH_TAG);
            if (!Context)
            {
                Status = STATUS_INSUFFICIENT_RESOURCES;
                goto Complete;
            }
            RtlZeroMemory(Context, sizeof(*Context));
            Context->ControllerIndex = MAXULONG;
            ExAcquireFastMutex(&RhConnectionLock);
            Entry = RhFindConnectionLocked(ConnectionId);
            if (Entry && Entry->Owner && !Entry->ControllerDevice)
            {
                Status = STATUS_DEVICE_NOT_CONNECTED;
                Entry = NULL;
            }
            if (Entry && Entry->Temporary && Irp->RequestorMode != KernelMode)
                Entry = NULL;
            if (Entry)
            {
                LONG References = InterlockedIncrement(&Entry->ReferenceCount);
                ASSERT(References > 0);
            }
            ExReleaseFastMutex(&RhConnectionLock);
            if (Entry && RhShouldReparse(Entry))
            {
                Status = RhReparseToController(FileObject, Entry);
                RhReleaseConnection(Entry, NULL);
                ExFreePoolWithTag(Context, RH_TAG);
                if (Status == STATUS_REPARSE)
                {
                    Irp->IoStatus.Status = STATUS_REPARSE;
                    Irp->IoStatus.Information = IO_REPARSE;
                    IoCompleteRequest(Irp, IO_NO_INCREMENT);
                    return STATUS_REPARSE;
                }
                goto Complete;
            }
            if (Entry)
            {
                Context->Connection = Entry;
                FileObject->FsContext = Context;
            }
            else
            {
                if (NT_SUCCESS(Status))
                    Status = STATUS_OBJECT_NAME_NOT_FOUND;
                ExFreePoolWithTag(Context, RH_TAG);
            }
        }
    }
    else if (IrpStack->MajorFunction == IRP_MJ_CLOSE && FileObject->FsContext)
    {
        Context = FileObject->FsContext;
        FileObject->FsContext = NULL;
        Entry = Context->Connection;
        RhReleaseAllI2cLocks(Context);
        if (Context->I2cFileObject)
            ObDereferenceObject(Context->I2cFileObject);
        RhReleaseConnection(Entry, NULL);
        ExFreePoolWithTag(Context, RH_TAG);
    }
    else if (IrpStack->MajorFunction == IRP_MJ_CLOSE)
        RhReleaseConnection(NULL, FileObject);

Complete:
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
RhRegisterConnection(
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpStack)
{
    PRH_REGISTER_CONNECTION_INPUT Input = Irp->AssociatedIrp.SystemBuffer;
    PRH_CONNECTION_ENTRY NewEntry;
    PRH_CONNECTION_ENTRY OldEntry;
    ULONG InputLength = IrpStack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG RequiredLength;
    ULONG EntryLength, Header;
    PUCHAR Properties;
    BOOLEAN Firmware;
    BOOLEAN FreeOld = FALSE;
    PFILE_OBJECT File = IrpStack->FileObject;
    PRH_ALLOCATE_CONNECTION_OUTPUT_BUFFER Output = Irp->AssociatedIrp.SystemBuffer;

    if (Irp->RequestorMode != KernelMode)
        return STATUS_ACCESS_DENIED;
    if (InputLength < FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) || !Input)
        return STATUS_BUFFER_TOO_SMALL;
    Firmware = Input->Version == RH_REGISTER_FIRMWARE_VERSION;
    if ((!Firmware && Input->Version != 1 && Input->Version != RH_REGISTER_CONNECTION_VERSION) || !Input->PropertiesLength)
        return STATUS_INVALID_PARAMETER;
    if (Firmware && (!File || File->FileName.Length || Input->ConnectionId.QuadPart <= 0))
        return STATUS_INVALID_PARAMETER;
    if (!Input->ConnectionId.QuadPart)
    {
        if (Input->Version != RH_REGISTER_CONNECTION_VERSION || !File || File->FileName.Length ||
            !Input->ControllerDevice || Input->Class != CM_RESOURCE_CONNECTION_CLASS_SERIAL ||
            Input->Type != CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C)
            return STATUS_INVALID_PARAMETER;
        if (IrpStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Output))
            return STATUS_BUFFER_TOO_SMALL;
    }
    Header = Firmware ? FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Firmware.Properties) : FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties);
    if (Input->PropertiesLength > MAXULONG - Header)
        return STATUS_INTEGER_OVERFLOW;
    RequiredLength = Header + Input->PropertiesLength;
    if (InputLength < RequiredLength)
        return STATUS_BUFFER_TOO_SMALL;
    if (Input->PropertiesLength > MAXULONG - FIELD_OFFSET(RH_CONNECTION_ENTRY, Properties))
        return STATUS_INTEGER_OVERFLOW;
    EntryLength = FIELD_OFFSET(RH_CONNECTION_ENTRY, Properties) + Input->PropertiesLength;
    NewEntry = ExAllocatePoolWithTag(NonPagedPool, EntryLength, RH_TAG);
    if (!NewEntry)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(NewEntry, FIELD_OFFSET(RH_CONNECTION_ENTRY, Properties));
    NewEntry->ConnectionId = Input->ConnectionId;
    NewEntry->Class = Input->Class;
    NewEntry->Type = Input->Type;
    NewEntry->ControllerDevice = Input->Version >= 2 ? Input->ControllerDevice : NULL;
    NewEntry->PropertiesLength = Input->PropertiesLength;
    Properties = Firmware ? Input->Firmware.Properties : Input->Properties;
    RtlCopyMemory(NewEntry->Properties, Properties, Input->PropertiesLength);

    ExAcquireFastMutex(&RhConnectionLock);
    if (!Input->ConnectionId.QuadPart)
    {
        if (File->FsContext || File->FsContext2)
        {
            ExReleaseFastMutex(&RhConnectionLock);
            ExFreePoolWithTag(NewEntry, RH_TAG);
            return STATUS_INVALID_DEVICE_STATE;
        }
        do
        {
            NewEntry->ConnectionId.QuadPart = (LONGLONG)RhNextAllocatedConnectionId++;
        } while (!NewEntry->ConnectionId.QuadPart || RhFindConnectionLocked(NewEntry->ConnectionId));
        ObReferenceObject(NewEntry->ControllerDevice);
        NewEntry->ReferencedController = TRUE;
        NewEntry->Temporary = TRUE;
        NewEntry->ReferenceCount = 1;
        File->FsContext2 = NewEntry;
        InsertTailList(&RhConnectionList, &NewEntry->ListEntry);
        RtlZeroMemory(Output, sizeof(*Output));
        Output->Version = RH_ALLOCATE_CONNECTION_OUTPUT_VERSION;
        Output->ConnectionId = NewEntry->ConnectionId;
        Irp->IoStatus.Information = sizeof(*Output);
        ExReleaseFastMutex(&RhConnectionLock);
        return STATUS_SUCCESS;
    }
    OldEntry = RhFindConnectionLocked(Input->ConnectionId);
    if (Firmware)
    {
        LARGE_INTEGER Alias;

        Alias.QuadPart = (LONGLONG)RH_SECONDARY_INTERRUPT_CONNECTION_ID(Input->Firmware.InterruptVector);
        if (OldEntry || (Input->Firmware.InterruptVector && RhFindConnectionLocked(Alias)))
        {
            ExReleaseFastMutex(&RhConnectionLock);
            ExFreePoolWithTag(NewEntry, RH_TAG);
            return STATUS_OBJECT_NAME_COLLISION;
        }
        if (File->FsContext || File->FsContext2)
        {
            ExReleaseFastMutex(&RhConnectionLock);
            ExFreePoolWithTag(NewEntry, RH_TAG);
            return STATUS_INVALID_DEVICE_STATE;
        }
        NewEntry->InterruptVector = Input->Firmware.InterruptVector;
        NewEntry->Owner = File;
        NewEntry->ReferenceCount = 1;
        File->FsContext2 = NewEntry;
        if (NewEntry->ControllerDevice)
        {
            ObReferenceObject(NewEntry->ControllerDevice);
            NewEntry->ReferencedController = TRUE;
        }
    }
    if (OldEntry && (OldEntry->Temporary || OldEntry->Owner))
    {
        ExReleaseFastMutex(&RhConnectionLock);
        ExFreePoolWithTag(NewEntry, RH_TAG);
        return STATUS_OBJECT_NAME_COLLISION;
    }
    if (OldEntry && OldEntry->Class == Input->Class && OldEntry->Type == Input->Type && OldEntry->ControllerDevice == NewEntry->ControllerDevice && OldEntry->PropertiesLength == Input->PropertiesLength && RtlCompareMemory(OldEntry->Properties, Input->Properties, Input->PropertiesLength) == Input->PropertiesLength)
    {
        ExReleaseFastMutex(&RhConnectionLock);
        ExFreePoolWithTag(NewEntry, RH_TAG);
        return STATUS_SUCCESS;
    }
    if (OldEntry)
    {
        RemoveEntryList(&OldEntry->ListEntry);
        OldEntry->Deleted = TRUE;
        FreeOld = OldEntry->ReferenceCount == 0;
    }
    InsertTailList(&RhConnectionList, &NewEntry->ListEntry);
    ExReleaseFastMutex(&RhConnectionLock);
    if (FreeOld)
        RhDestroyConnection(OldEntry);
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhQueryConnection(
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpStack)
{
    PRH_QUERY_CONNECTION_PROPERTIES_INPUT_BUFFER Input = Irp->AssociatedIrp.SystemBuffer;
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Output = Irp->AssociatedIrp.SystemBuffer;
    RH_QUERY_CONNECTION_PROPERTIES_INPUT_BUFFER InputCopy;
    PRH_CONNECTION_ENTRY Entry;
    ULONG InputLength = IrpStack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutputLength = IrpStack->Parameters.DeviceIoControl.OutputBufferLength;
    ULONG HeaderLength = FIELD_OFFSET(RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER, ConnectionProperties);
    ULONG RequiredLength;

    if (!Input || InputLength < sizeof(*Input))
        return STATUS_BUFFER_TOO_SMALL;
    InputCopy = *Input;
    if (InputCopy.Version != RH_QUERY_CONNECTION_PROPERTIES_INPUT_VERSION)
        return STATUS_INVALID_PARAMETER;
    if (InputCopy.QueryType == InterruptVectorType)
        InputCopy.u.ConnectionId.QuadPart = (LONGLONG)RH_SECONDARY_INTERRUPT_CONNECTION_ID(InputCopy.u.InterruptVector);
    else if (InputCopy.QueryType != ConnectionIdType)
        return STATUS_INVALID_PARAMETER;

    ExAcquireFastMutex(&RhConnectionLock);
    Entry = RhFindConnectionLocked(InputCopy.u.ConnectionId);
    if (!Entry || (Entry->Temporary && Irp->RequestorMode != KernelMode))
    {
        ExReleaseFastMutex(&RhConnectionLock);
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    if (Entry->PropertiesLength > MAXULONG - HeaderLength)
    {
        ExReleaseFastMutex(&RhConnectionLock);
        return STATUS_INTEGER_OVERFLOW;
    }
    RequiredLength = HeaderLength + Entry->PropertiesLength;
    if (OutputLength >= HeaderLength)
    {
        Output->Version = RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_VERSION;
        Output->PropertiesLength = Entry->PropertiesLength;
        Irp->IoStatus.Information = HeaderLength;
    }
    if (OutputLength < RequiredLength)
    {
        ExReleaseFastMutex(&RhConnectionLock);
        return STATUS_BUFFER_TOO_SMALL;
    }
    RtlCopyMemory(Output->ConnectionProperties, Entry->Properties, Entry->PropertiesLength);
    Irp->IoStatus.Information = RequiredLength;
    ExReleaseFastMutex(&RhConnectionLock);
    return STATUS_SUCCESS;
}

static
VOID
RhWriteUshort(
    _Out_writes_bytes_(sizeof(USHORT)) PUCHAR Buffer,
    _In_ USHORT Value)
{
    RtlCopyMemory(Buffer, &Value, sizeof(Value));
}

static
VOID
RhWriteUlong(
    _Out_writes_bytes_(sizeof(ULONG)) PUCHAR Buffer,
    _In_ ULONG Value)
{
    RtlCopyMemory(Buffer, &Value, sizeof(Value));
}

static
BOOLEAN
RhConnectionMatchesType(
    _In_ PRH_CONNECTION_ENTRY Entry,
    _In_ RH_CONNECTION_PROPERTIES_INPUT_TYPE ConnectionType)
{
    switch (ConnectionType)
    {
        case GpioIoType:
            return Entry->Class == CM_RESOURCE_CONNECTION_CLASS_GPIO && Entry->Type == CM_RESOURCE_CONNECTION_TYPE_GPIO_IO;
        case SpiConnectionType:
            return Entry->Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL && Entry->Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_SPI;
        case I2cConnectionType:
            return Entry->Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL && Entry->Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C;
        case UartConnectionType:
            return Entry->Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL && Entry->Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_UART;
        default:
            return FALSE;
    }
}

static
BOOLEAN
RhSerialBusTypeMatches(
    _In_reads_bytes_(Length) const UCHAR *Properties,
    _In_ ULONG Length,
    _In_ UCHAR SerialBusType,
    _In_ ULONG MinimumLength)
{
    return Length >= MinimumLength &&
           Properties[0] == SERIAL_BUS_DESCRIPTOR &&
           Properties[RH_AML_SERIAL_TYPE] == SerialBusType;
}

static
NTSTATUS
RhApplyConnectionParameters(
    _Inout_updates_bytes_(Length) PUCHAR Properties,
    _In_ ULONG Length,
    _In_ const RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER *Input)
{
    USHORT Flags;

    switch (Input->ConnectionType)
    {
        case GpioIoType:
            if (Length < RH_AML_GPIO_MINIMUM_LENGTH ||
                Properties[0] != GPIO_INTERRUPT_IO_DESCRIPTOR ||
                Properties[RH_AML_GPIO_CONNECTION_TYPE] != PNP_GPIO_IRQ_DESCRIPTOR_TYPE_IO)
            {
                return STATUS_INVALID_PARAMETER;
            }
            Properties[RH_AML_GPIO_PIN_CONFIGURATION] = Input->u.IoConnection.PinConfiguration;
            RhWriteUshort(Properties + RH_AML_GPIO_DRIVE_STRENGTH, Input->u.IoConnection.DriveStrength);
            RhWriteUshort(Properties + RH_AML_GPIO_DEBOUNCE_TIMEOUT, Input->u.IoConnection.DebounceTimeout);
            return STATUS_SUCCESS;

        case I2cConnectionType:
            if (!RhSerialBusTypeMatches(Properties, Length, RH_AML_I2C_TYPE, RH_AML_I2C_MINIMUM_LENGTH))
                return STATUS_INVALID_PARAMETER;
            RhWriteUshort(Properties + RH_AML_SERIAL_TYPE_FLAGS, Input->u.I2cConnection.TypeSpecificFlags);
            RhWriteUlong(Properties + RH_AML_I2C_CONNECTION_SPEED, Input->u.I2cConnection.ConnectionSpeed);
            RhWriteUshort(Properties + RH_AML_I2C_SLAVE_ADDRESS, Input->u.I2cConnection.SlaveAddress);
            return STATUS_SUCCESS;

        case SpiConnectionType:
            if (!RhSerialBusTypeMatches(Properties, Length, RH_AML_SPI_TYPE, RH_AML_SPI_MINIMUM_LENGTH))
                return STATUS_INVALID_PARAMETER;
            RtlCopyMemory(&Flags, Properties + RH_AML_SERIAL_TYPE_FLAGS, sizeof(Flags));
            if (Input->u.SpiConnection.DevicePolarity)
                Flags |= RH_AML_SPI_DEVICE_POLARITY_HIGH;
            else
                Flags &= ~RH_AML_SPI_DEVICE_POLARITY_HIGH;
            RhWriteUshort(Properties + RH_AML_SERIAL_TYPE_FLAGS, Flags);
            RhWriteUlong(Properties + RH_AML_SERIAL_TYPE_DATA, Input->u.SpiConnection.ConnectionSpeed);
            Properties[RH_AML_SPI_DATA_BIT_LENGTH] = Input->u.SpiConnection.DataBitLength;
            Properties[RH_AML_SPI_CLOCK_PHASE] = Input->u.SpiConnection.ClockPhase;
            Properties[RH_AML_SPI_CLOCK_POLARITY] = Input->u.SpiConnection.ClockPolarity;
            RhWriteUshort(Properties + RH_AML_SPI_DEVICE_SELECTION, Input->u.SpiConnection.DeviceSelection);
            return STATUS_SUCCESS;

        case UartConnectionType:
            if (!RhSerialBusTypeMatches(Properties, Length, RH_AML_UART_TYPE, RH_AML_UART_MINIMUM_LENGTH))
                return STATUS_INVALID_PARAMETER;
            RhWriteUshort(Properties + RH_AML_SERIAL_TYPE_FLAGS, Input->u.UartConnection.TypeSpecificFlags);
            RhWriteUlong(Properties + RH_AML_SERIAL_TYPE_DATA, Input->u.UartConnection.BaudRate);
            RhWriteUshort(Properties + RH_AML_UART_RX_FIFO, Input->u.UartConnection.RxBufferSize);
            RhWriteUshort(Properties + RH_AML_UART_TX_FIFO, Input->u.UartConnection.TxBufferSize);
            Properties[RH_AML_UART_PARITY] = Input->u.UartConnection.Parity;
            return STATUS_SUCCESS;

        default:
            /* TODO: GpioInterruptType connections, which are keyed by interrupt vector */
            return STATUS_NOT_SUPPORTED;
    }
}

static
LARGE_INTEGER
RhInputConnectionId(
    _In_ const RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER *Input)
{
    switch (Input->ConnectionType)
    {
        case SpiConnectionType:
            return Input->u.SpiConnection.ConnectionId;
        case I2cConnectionType:
            return Input->u.I2cConnection.ConnectionId;
        case UartConnectionType:
            return Input->u.UartConnection.ConnectionId;
        default:
            return Input->u.IoConnection.ConnectionId;
    }
}

static
NTSTATUS
RhCopyPatchedEntry(
    _In_ PRH_CONNECTION_ENTRY Template,
    _In_ const RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER *Input,
    _Out_ PRH_CONNECTION_ENTRY *NewEntry)
{
    PRH_CONNECTION_ENTRY Entry;
    ULONG EntryLength = FIELD_OFFSET(RH_CONNECTION_ENTRY, Properties) + Template->PropertiesLength;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == APC_LEVEL);
    ASSERT(Template->PropertiesLength <= MAXULONG - FIELD_OFFSET(RH_CONNECTION_ENTRY, Properties));
    *NewEntry = NULL;
    Entry = ExAllocatePoolWithTag(NonPagedPool, EntryLength, RH_TAG);
    if (!Entry)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Entry, Template, EntryLength);
    Entry->ReferenceCount = 0;
    Entry->Deleted = FALSE;
    Status = RhApplyConnectionParameters(Entry->Properties, Entry->PropertiesLength, Input);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Entry, RH_TAG);
        return Status;
    }
    if (Entry->ReferencedController)
        ObReferenceObject(Entry->ControllerDevice);
    *NewEntry = Entry;
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhAllocateUpdateConnection(
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpStack,
    _In_ BOOLEAN Allocate)
{
    PRH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER Buffer = Irp->AssociatedIrp.SystemBuffer;
    RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER Input;
    PRH_ALLOCATE_CONNECTION_OUTPUT_BUFFER AllocateOutput = Irp->AssociatedIrp.SystemBuffer;
    PRH_UPDATE_CONNECTION_PROPERTIES_OUTPUT_BUFFER UpdateOutput = Irp->AssociatedIrp.SystemBuffer;
    ULONG InputLength = IrpStack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG OutputLength = IrpStack->Parameters.DeviceIoControl.OutputBufferLength;
    PRH_CONNECTION_ENTRY Template;
    PRH_CONNECTION_ENTRY NewEntry;
    LARGE_INTEGER ConnectionId;
    BOOLEAN FreeOld = FALSE;
    NTSTATUS Status;

    if (!Buffer || InputLength < sizeof(Input))
        return STATUS_BUFFER_TOO_SMALL;
    if (Allocate && OutputLength < sizeof(*AllocateOutput))
        return STATUS_BUFFER_TOO_SMALL;
    Input = *Buffer;
    if (Input.Version != (Allocate ? RH_ALLOCATE_CONNECTION_INPUT_VERSION : RH_UPDATE_CONNECTION_PROPERTIES_INPUT_VERSION))
        return STATUS_INVALID_PARAMETER;
    if (Input.ConnectionType == GpioInterruptType)
    {
        /* TODO: allocate and update GPIO interrupt connections, which are keyed by interrupt vector */
        return STATUS_NOT_SUPPORTED;
    }
    ConnectionId = RhInputConnectionId(&Input);

    ExAcquireFastMutex(&RhConnectionLock);
    Template = RhFindConnectionLocked(ConnectionId);
    if (!Template || Template->Temporary)
    {
        ExReleaseFastMutex(&RhConnectionLock);
        return STATUS_NOT_FOUND;
    }
    if (Template->Owner && !Template->ControllerDevice)
    {
        ExReleaseFastMutex(&RhConnectionLock);
        return STATUS_DEVICE_NOT_CONNECTED;
    }
    if (!RhConnectionMatchesType(Template, Input.ConnectionType))
    {
        ExReleaseFastMutex(&RhConnectionLock);
        return STATUS_INVALID_PARAMETER;
    }
    Status = RhCopyPatchedEntry(Template, &Input, &NewEntry);
    if (!NT_SUCCESS(Status))
    {
        ExReleaseFastMutex(&RhConnectionLock);
        return Status;
    }
    if (Allocate)
    {
        do
        {
            NewEntry->ConnectionId.QuadPart = (LONGLONG)RhNextAllocatedConnectionId++;
        } while (RhFindConnectionLocked(NewEntry->ConnectionId) || NewEntry->ConnectionId.QuadPart == 0);
        NewEntry->Owner = NULL;
        NewEntry->InterruptVector = 0;
        NewEntry->Allocated = TRUE;
        InsertTailList(&RhConnectionList, &NewEntry->ListEntry);
        ConnectionId = NewEntry->ConnectionId;
    }
    else
    {
        LONG References = Template->ReferenceCount;

        ASSERT(NewEntry->ConnectionId.QuadPart == Template->ConnectionId.QuadPart);
        if (Template->Owner)
        {
            ASSERT(Template->Owner->FsContext2 == Template);
            NewEntry->ReferenceCount = 1;
            Template->Owner->FsContext2 = NewEntry;
            Template->Owner = NULL;
            References = InterlockedDecrement(&Template->ReferenceCount);
            ASSERT(References >= 0);
        }
        RemoveEntryList(&Template->ListEntry);
        Template->Deleted = TRUE;
        FreeOld = References == 0;
        InsertTailList(&RhConnectionList, &NewEntry->ListEntry);
    }
    ExReleaseFastMutex(&RhConnectionLock);
    if (FreeOld)
        RhDestroyConnection(Template);

    if (Allocate)
    {
        AllocateOutput->Version = RH_ALLOCATE_CONNECTION_OUTPUT_VERSION;
        AllocateOutput->ConnectionId = ConnectionId;
        Irp->IoStatus.Information = sizeof(*AllocateOutput);
    }
    else if (OutputLength >= sizeof(*UpdateOutput))
    {
        UpdateOutput->Version = RH_UPDATE_CONNECTION_PROPERTIES_OUTPUT_VERSION;
        Irp->IoStatus.Information = sizeof(*UpdateOutput);
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhFreeConnection(
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpStack)
{
    PRH_FREE_CONNECTION_INPUT_BUFFER Buffer = Irp->AssociatedIrp.SystemBuffer;
    PRH_FREE_CONNECTION_OUTPUT_BUFFER Output = Irp->AssociatedIrp.SystemBuffer;
    RH_FREE_CONNECTION_INPUT_BUFFER Input;
    PRH_CONNECTION_ENTRY Entry;
    BOOLEAN FreeEntry;

    if (!Buffer || IrpStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(Input))
        return STATUS_BUFFER_TOO_SMALL;
    Input = *Buffer;
    if (Input.Version != RH_FREE_CONNECTION_INPUT_VERSION)
        return STATUS_INVALID_PARAMETER;

    ExAcquireFastMutex(&RhConnectionLock);
    Entry = RhFindConnectionLocked(Input.ConnectionId);
    if (!Entry)
    {
        ExReleaseFastMutex(&RhConnectionLock);
        return STATUS_NOT_FOUND;
    }
    if (!Entry->Allocated)
    {
        /* FIXME: freeing a firmware connection is refused; the Windows 11 status for it is not established */
        ExReleaseFastMutex(&RhConnectionLock);
        return STATUS_INVALID_PARAMETER;
    }
    RemoveEntryList(&Entry->ListEntry);
    Entry->Deleted = TRUE;
    FreeEntry = Entry->ReferenceCount == 0;
    ExReleaseFastMutex(&RhConnectionLock);
    if (FreeEntry)
        RhDestroyConnection(Entry);

    if (IrpStack->Parameters.DeviceIoControl.OutputBufferLength >= sizeof(*Output))
    {
        Output->Version = RH_FREE_CONNECTION_OUTPUT_VERSION;
        Irp->IoStatus.Information = sizeof(*Output);
    }
    return STATUS_SUCCESS;
}

static
USHORT
RhReadUshort(
    _In_reads_bytes_(sizeof(USHORT)) const UCHAR *Buffer)
{
    USHORT Value;

    RtlCopyMemory(&Value, Buffer, sizeof(Value));
    return Value;
}

static
ULONG
RhReadUlong(
    _In_reads_bytes_(sizeof(ULONG)) const UCHAR *Buffer)
{
    ULONG Value;

    RtlCopyMemory(&Value, Buffer, sizeof(Value));
    return Value;
}

static
NTSTATUS
RhQueryI2cControllerIndex(
    _In_opt_ PDEVICE_OBJECT ControllerPdo,
    _Out_ PULONG ControllerIndex)
{
    INTELI2C_CONTROLLER_INFORMATION Information;
    PDEVICE_OBJECT Controller;
    NTSTATUS Status;

    if (!ControllerPdo)
        return STATUS_NOT_FOUND;
    Controller = IoGetAttachedDeviceReference(ControllerPdo);
    RtlZeroMemory(&Information, sizeof(Information));
    Information.Version = INTELI2C_INTERFACE_VERSION;
    Status = RhSendSynchronousIoctl(Controller, IOCTL_INTELI2C_QUERY_CONTROLLER, &Information, sizeof(Information));
    ObDereferenceObject(Controller);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Information.Version != INTELI2C_INTERFACE_VERSION || Information.ControllerIndex >= RTL_NUMBER_OF(RhI2cGates))
        return STATUS_NOT_FOUND;
    *ControllerIndex = Information.ControllerIndex;
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhParseI2cConnection(
    _In_ PRH_CONNECTION_ENTRY Entry,
    _Out_ PULONG ControllerIndex,
    _Out_ PULONG ConnectionSpeed,
    _Out_ PUSHORT SlaveAddress,
    _Out_ PUSHORT AddressMode)
{
    PUCHAR Properties = (PUCHAR)Entry->Properties;
    ULONG DescriptorLength;
    USHORT TypeDataLength;
    ULONG ResourceSourceOffset;
    ULONG Index;

    if (Entry->Class != CM_RESOURCE_CONNECTION_CLASS_SERIAL || Entry->Type != CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C || Entry->PropertiesLength < RH_AML_I2C_MINIMUM_LENGTH)
        return STATUS_INVALID_DEVICE_REQUEST;
    if (!(Properties[0] & 0x80) || Properties[RH_AML_SERIAL_TYPE] != RH_AML_I2C_TYPE)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    DescriptorLength = RH_AML_LARGE_HEADER_LENGTH + RhReadUshort(Properties + 1);
    TypeDataLength = RhReadUshort(Properties + RH_AML_SERIAL_TYPE_DATA_LENGTH);
    if (DescriptorLength > Entry->PropertiesLength || DescriptorLength < RH_AML_I2C_MINIMUM_LENGTH || TypeDataLength < 6 || TypeDataLength > DescriptorLength - RH_AML_SERIAL_TYPE_DATA)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    ResourceSourceOffset = RH_AML_SERIAL_TYPE_DATA + TypeDataLength;
    if (ResourceSourceOffset >= DescriptorLength)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    *ConnectionSpeed = RhReadUlong(Properties + RH_AML_I2C_CONNECTION_SPEED);
    *SlaveAddress = RhReadUshort(Properties + RH_AML_I2C_SLAVE_ADDRESS);
    *AddressMode = (RhReadUshort(Properties + RH_AML_SERIAL_TYPE_FLAGS) & 1) ? INTELI2C_ADDRESS_MODE_10BIT : INTELI2C_ADDRESS_MODE_7BIT;
    if (NT_SUCCESS(RhQueryI2cControllerIndex(Entry->ControllerDevice, ControllerIndex)))
        return STATUS_SUCCESS;
    if (Entry->ReferencedController)
        return STATUS_DEVICE_NOT_CONNECTED;
    for (Index = ResourceSourceOffset; Index + 3 < DescriptorLength; Index++)
    {
        if (RtlUpcaseUnicodeChar((WCHAR)Properties[Index]) == L'I' && Properties[Index + 1] == '2' && RtlUpcaseUnicodeChar((WCHAR)Properties[Index + 2]) == L'C' && Properties[Index + 3] >= '0' && Properties[Index + 3] <= '5')
        {
            *ControllerIndex = Properties[Index + 3] - '0';
            return STATUS_SUCCESS;
        }
    }
    return STATUS_DEVICE_CONFIGURATION_ERROR;
}

static
NTSTATUS
RhOpenIntelI2c(
    _In_ ULONG ControllerIndex,
    _In_opt_ PDEVICE_OBJECT ControllerPdo,
    _Out_ PFILE_OBJECT *FileObject,
    _Out_ PDEVICE_OBJECT *DeviceObject);

static
NTSTATUS
RhPrepareI2cContext(
    _Inout_ PRH_FILE_CONTEXT Context)
{
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    ULONG ControllerIndex;
    ULONG ConnectionSpeed;
    USHORT SlaveAddress;
    USHORT AddressMode;
    NTSTATUS Status;
    ULONG Retry;
    LARGE_INTEGER Delay;

    if (Context->I2cFileObject)
        return STATUS_SUCCESS;
    Status = RhParseI2cConnection(Context->Connection, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode);
    if (!NT_SUCCESS(Status))
        return Status;
    for (Retry = 0;; Retry++)
    {
        Status = RhOpenIntelI2c(ControllerIndex, Context->Connection->ReferencedController ? Context->Connection->ControllerDevice : NULL, &FileObject, &DeviceObject);
        if (Context->Connection->ReferencedController || Status != STATUS_DEVICE_NOT_CONNECTED || KeGetCurrentIrql() != PASSIVE_LEVEL || Retry >= 100)
            break;
        if (!(Retry % 10))
            DPRINT1("RESHUB: waiting for I2C controller %lu, retry %lu\n", ControllerIndex, Retry);
        Delay.QuadPart = -20 * 10000;
        KeDelayExecutionThread(KernelMode, FALSE, &Delay);
    }
    if (Retry)
        DPRINT1("RESHUB: controller %lu open ended with %08lx after %lu retries\n", ControllerIndex, Status, Retry);
    if (!NT_SUCCESS(Status))
        return Status;
    Context->ControllerIndex = ControllerIndex;
    Context->ConnectionSpeed = ConnectionSpeed;
    Context->SlaveAddress = SlaveAddress;
    Context->AddressMode = AddressMode;
    Context->I2cDeviceObject = DeviceObject;
    if (InterlockedCompareExchangePointer((PVOID *)&Context->I2cFileObject, FileObject, NULL))
        ObDereferenceObject(FileObject);
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhAcquireI2cLock(
    _Inout_ PRH_FILE_CONTEXT Context)
{
    PRH_I2C_GATE Gate;
    BOOLEAN Waiting = FALSE;
    KIRQL OldIrql;
    NTSTATUS Status;

    Status = RhPrepareI2cContext(Context);
    if (!NT_SUCCESS(Status))
        return Status;
    Gate = &RhI2cGates[Context->ControllerIndex];
    for (;;)
    {
        KeAcquireSpinLock(&Gate->StateLock, &OldIrql);
        if (Gate->Owner == Context)
        {
            Gate->OwnerDepth++;
            Context->LockDepth++;
            KeReleaseSpinLock(&Gate->StateLock, OldIrql);
            return STATUS_SUCCESS;
        }
        if (!Waiting)
        {
            Gate->LockWaiters++;
            Waiting = TRUE;
        }
        if (!Gate->Owner && !Gate->ActiveTransfers)
        {
            Gate->LockWaiters--;
            Gate->Owner = Context;
            Gate->OwnerDepth = 1;
            Context->LockDepth++;
            KeResetEvent(&Gate->StateChanged);
            KeReleaseSpinLock(&Gate->StateLock, OldIrql);
            return STATUS_SUCCESS;
        }
        KeResetEvent(&Gate->StateChanged);
        KeReleaseSpinLock(&Gate->StateLock, OldIrql);
        Status = KeWaitForSingleObject(&Gate->StateChanged, Executive, KernelMode, FALSE, NULL);
        if (!NT_SUCCESS(Status))
            return Status;
    }
}

static
NTSTATUS
RhReleaseI2cLock(
    _Inout_ PRH_FILE_CONTEXT Context)
{
    PRH_I2C_GATE Gate;
    KIRQL OldIrql;
    NTSTATUS Status;

    Status = RhPrepareI2cContext(Context);
    if (!NT_SUCCESS(Status))
        return Status;
    Gate = &RhI2cGates[Context->ControllerIndex];
    KeAcquireSpinLock(&Gate->StateLock, &OldIrql);
    if (Gate->Owner != Context || !Gate->OwnerDepth || !Context->LockDepth)
    {
        KeReleaseSpinLock(&Gate->StateLock, OldIrql);
        return STATUS_INVALID_DEVICE_STATE;
    }
    Gate->OwnerDepth--;
    Context->LockDepth--;
    if (!Gate->OwnerDepth)
    {
        Gate->Owner = NULL;
        KeSetEvent(&Gate->StateChanged, IO_NO_INCREMENT, FALSE);
    }
    KeReleaseSpinLock(&Gate->StateLock, OldIrql);
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhEnterI2cTransfer(
    _Inout_ PRH_FILE_CONTEXT Context)
{
    PRH_I2C_GATE Gate;
    KIRQL OldIrql;
    NTSTATUS Status;

    Status = RhPrepareI2cContext(Context);
    if (!NT_SUCCESS(Status))
        return Status;
    Gate = &RhI2cGates[Context->ControllerIndex];
    for (;;)
    {
        KeAcquireSpinLock(&Gate->StateLock, &OldIrql);
        if (Gate->Owner == Context || (!Gate->Owner && !Gate->LockWaiters))
        {
            Gate->ActiveTransfers++;
            KeReleaseSpinLock(&Gate->StateLock, OldIrql);
            return STATUS_SUCCESS;
        }
        KeResetEvent(&Gate->StateChanged);
        KeReleaseSpinLock(&Gate->StateLock, OldIrql);
        Status = KeWaitForSingleObject(&Gate->StateChanged, Executive, KernelMode, FALSE, NULL);
        if (!NT_SUCCESS(Status))
            return Status;
    }
}

static
VOID
RhLeaveI2cTransfer(
    _In_ PRH_FILE_CONTEXT Context)
{
    PRH_I2C_GATE Gate = &RhI2cGates[Context->ControllerIndex];
    KIRQL OldIrql;

    KeAcquireSpinLock(&Gate->StateLock, &OldIrql);
    if (Gate->ActiveTransfers)
        Gate->ActiveTransfers--;
    if (!Gate->ActiveTransfers)
        KeSetEvent(&Gate->StateChanged, IO_NO_INCREMENT, FALSE);
    KeReleaseSpinLock(&Gate->StateLock, OldIrql);
}

static
ULONG
RhUnicodeStringLength(
    _In_ PCWSTR String)
{
    ULONG Length = 0;

    while (String[Length])
        Length++;
    return Length;
}

static
NTSTATUS
RhOpenIntelI2c(
    _In_ ULONG ControllerIndex,
    _In_opt_ PDEVICE_OBJECT ControllerPdo,
    _Out_ PFILE_OBJECT *FileObject,
    _Out_ PDEVICE_OBJECT *DeviceObject)
{
    PWCHAR InterfaceList = NULL;
    PWCHAR CurrentInterface;
    NTSTATUS Status;

    *FileObject = NULL;
    *DeviceObject = NULL;
    Status = IoGetDeviceInterfaces(&GUID_DEVINTERFACE_INTEL_I2C, ControllerPdo, 0, &InterfaceList);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = STATUS_DEVICE_NOT_CONNECTED;
    for (CurrentInterface = InterfaceList; *CurrentInterface; CurrentInterface += RhUnicodeStringLength(CurrentInterface) + 1)
    {
        INTELI2C_CONTROLLER_INFORMATION Information;
        UNICODE_STRING InterfaceName;
        PFILE_OBJECT CandidateFileObject = NULL;
        PDEVICE_OBJECT CandidateDeviceObject = NULL;

        RtlInitUnicodeString(&InterfaceName, CurrentInterface);
        Status = IoGetDeviceObjectPointer(&InterfaceName, FILE_READ_DATA | FILE_WRITE_DATA, &CandidateFileObject, &CandidateDeviceObject);
        if (!NT_SUCCESS(Status))
            continue;
        RtlZeroMemory(&Information, sizeof(Information));
        Information.Version = INTELI2C_INTERFACE_VERSION;
        Status = RhSendSynchronousIoctl(CandidateDeviceObject, IOCTL_INTELI2C_QUERY_CONTROLLER, &Information, sizeof(Information));
        if (NT_SUCCESS(Status) && Information.Version == INTELI2C_INTERFACE_VERSION && Information.ControllerIndex == ControllerIndex)
        {
            *FileObject = CandidateFileObject;
            *DeviceObject = CandidateDeviceObject;
            break;
        }
        ObDereferenceObject(CandidateFileObject);
        Status = STATUS_DEVICE_NOT_CONNECTED;
    }
    ExFreePool(InterfaceList);
    return Status;
}

static
NTSTATUS
RhSendSynchronousIoctl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG IoControlCode,
    _Inout_updates_bytes_(BufferLength) PVOID Buffer,
    _In_ ULONG BufferLength)
{
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IoControlCode, DeviceObject, Buffer, BufferLength, Buffer, BufferLength, FALSE, &Event, &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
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
RhGetSpbBufferLength(
    _In_ PSPB_TRANSFER_LIST_ENTRY Transfer,
    _Out_ PULONG BufferLength)
{
    ULONG Length = 0;
    ULONG Index;

    switch (Transfer->Buffer.Format)
    {
        case SpbTransferBufferFormatSimple:
        case SpbTransferBufferFormatSimpleNonPaged:
            if (!Transfer->Buffer.Simple.Buffer && Transfer->Buffer.Simple.BufferCb)
                return STATUS_INVALID_PARAMETER;
            Length = Transfer->Buffer.Simple.BufferCb;
            break;

        case SpbTransferBufferFormatList:
            if (!Transfer->Buffer.BufferList.List || !Transfer->Buffer.BufferList.ListCe || Transfer->Buffer.BufferList.ListCe > RH_SPB_MAXIMUM_BUFFER_LIST_ENTRIES)
                return STATUS_INVALID_PARAMETER;
            for (Index = 0; Index < Transfer->Buffer.BufferList.ListCe; Index++)
            {
                PSPB_TRANSFER_BUFFER_LIST_ENTRY Entry = &Transfer->Buffer.BufferList.List[Index];

                if ((!Entry->Buffer && Entry->BufferCb) || Entry->BufferCb > MAXULONG - Length)
                    return STATUS_INVALID_PARAMETER;
                Length += Entry->BufferCb;
            }
            break;

        case SpbTransferBufferFormatMdl:
            if (!Transfer->Buffer.Mdl)
                return STATUS_INVALID_PARAMETER;
            Length = MmGetMdlByteCount(Transfer->Buffer.Mdl);
            break;

        default:
            return STATUS_INVALID_PARAMETER;
    }
    if (!Length || Length > RH_SPB_MAXIMUM_REQUEST_LENGTH)
        return STATUS_INVALID_PARAMETER;
    *BufferLength = Length;
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhCopySpbBuffer(
    _In_ PSPB_TRANSFER_LIST_ENTRY Transfer,
    _Inout_updates_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ BOOLEAN ToTransferBuffer)
{
    ULONG Offset = 0;
    ULONG Index;

    switch (Transfer->Buffer.Format)
    {
        case SpbTransferBufferFormatSimple:
        case SpbTransferBufferFormatSimpleNonPaged:
            if (ToTransferBuffer)
                RtlCopyMemory(Transfer->Buffer.Simple.Buffer, Buffer, BufferLength);
            else
                RtlCopyMemory(Buffer, Transfer->Buffer.Simple.Buffer, BufferLength);
            return STATUS_SUCCESS;

        case SpbTransferBufferFormatList:
            for (Index = 0; Index < Transfer->Buffer.BufferList.ListCe; Index++)
            {
                PSPB_TRANSFER_BUFFER_LIST_ENTRY Entry = &Transfer->Buffer.BufferList.List[Index];
                ULONG CopyLength;

                if (Offset == BufferLength)
                    break;
                CopyLength = min(Entry->BufferCb, BufferLength - Offset);
                if (ToTransferBuffer)
                    RtlCopyMemory(Entry->Buffer, Buffer + Offset, CopyLength);
                else
                    RtlCopyMemory(Buffer + Offset, Entry->Buffer, CopyLength);
                Offset += CopyLength;
            }
            return Offset == BufferLength ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;

        case SpbTransferBufferFormatMdl:
        {
            PVOID MappedBuffer = MmGetSystemAddressForMdlSafe(Transfer->Buffer.Mdl, NormalPagePriority);

            if (!MappedBuffer || MmGetMdlByteCount(Transfer->Buffer.Mdl) < BufferLength)
                return STATUS_INSUFFICIENT_RESOURCES;
            if (ToTransferBuffer)
                RtlCopyMemory(MappedBuffer, Buffer, BufferLength);
            else
                RtlCopyMemory(Buffer, MappedBuffer, BufferLength);
            return STATUS_SUCCESS;
        }

        default:
            return STATUS_INVALID_PARAMETER;
    }
}

static
NTSTATUS
RhExecuteSpbTransfers(
    _Inout_ PRH_FILE_CONTEXT Context,
    _In_reads_(TransferCount) PSPB_TRANSFER_LIST_ENTRY Transfers,
    _In_ ULONG TransferCount,
    _Out_opt_ PULONG BytesTransferred)
{
    PINTELI2C_TRANSFER_REQUEST Request = NULL;
    ULONG HeaderLength;
    ULONG RequestLength;
    ULONG Offset;
    ULONG Index;
    ULONG CompletedBytes = 0;
    BOOLEAN GateEntered = FALSE;
    NTSTATUS Status;

    if (!TransferCount || TransferCount > RH_SPB_MAXIMUM_TRANSFERS)
        return STATUS_INVALID_PARAMETER;
    Status = RhPrepareI2cContext(Context);
    if (!NT_SUCCESS(Status))
        return Status;
    if (TransferCount > (MAXULONG - FIELD_OFFSET(INTELI2C_TRANSFER_REQUEST, Transfers)) / sizeof(INTELI2C_TRANSFER_ENTRY))
        return STATUS_INTEGER_OVERFLOW;
    HeaderLength = FIELD_OFFSET(INTELI2C_TRANSFER_REQUEST, Transfers) + TransferCount * sizeof(INTELI2C_TRANSFER_ENTRY);
    RequestLength = HeaderLength;
    for (Index = 0; Index < TransferCount; Index++)
    {
        ULONG BufferLength;

        if (Transfers[Index].Direction != SpbTransferDirectionFromDevice && Transfers[Index].Direction != SpbTransferDirectionToDevice)
            return STATUS_INVALID_PARAMETER;
        Status = RhGetSpbBufferLength(&Transfers[Index], &BufferLength);
        if (!NT_SUCCESS(Status))
            return Status;
        if (BufferLength > RH_SPB_MAXIMUM_REQUEST_LENGTH - RequestLength)
            return STATUS_INVALID_BUFFER_SIZE;
        RequestLength += BufferLength;
    }
    Request = ExAllocatePoolWithTag(NonPagedPool, RequestLength, RH_TAG);
    if (!Request)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Request, RequestLength);
    Request->Version = INTELI2C_INTERFACE_VERSION;
    Request->ControllerIndex = Context->ControllerIndex;
    Request->SlaveAddress = Context->SlaveAddress;
    Request->AddressMode = Context->AddressMode;
    Request->ConnectionSpeed = Context->ConnectionSpeed ? Context->ConnectionSpeed : 100000;
    Request->TimeoutMilliseconds = 2000;
    Request->TransferCount = TransferCount;
    Offset = HeaderLength;
    for (Index = 0; Index < TransferCount; Index++)
    {
        ULONG BufferLength;

        Status = RhGetSpbBufferLength(&Transfers[Index], &BufferLength);
        if (!NT_SUCCESS(Status))
            goto Cleanup;
        Request->Transfers[Index].Direction = Transfers[Index].Direction == SpbTransferDirectionFromDevice ? IntelI2cTransferDirectionRead : IntelI2cTransferDirectionWrite;
        Request->Transfers[Index].DelayInUs = Transfers[Index].DelayInUs;
        Request->Transfers[Index].BufferOffset = Offset;
        Request->Transfers[Index].BufferLength = BufferLength;
        if (Transfers[Index].Direction == SpbTransferDirectionToDevice)
        {
            Status = RhCopySpbBuffer(&Transfers[Index], (PUCHAR)Request + Offset, BufferLength, FALSE);
            if (!NT_SUCCESS(Status))
                goto Cleanup;
        }
        Offset += BufferLength;
    }
    Status = RhEnterI2cTransfer(Context);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    GateEntered = TRUE;
    Status = RhSendSynchronousIoctl(Context->I2cDeviceObject, IOCTL_INTELI2C_EXECUTE_TRANSFER, Request, RequestLength);
    for (Index = 0; Index < TransferCount; Index++)
    {
        ULONG Transferred = min(Request->Transfers[Index].Transferred, Request->Transfers[Index].BufferLength);

        if (Transferred > MAXULONG - CompletedBytes)
        {
            Status = STATUS_INTEGER_OVERFLOW;
            break;
        }
        if (Transfers[Index].Direction == SpbTransferDirectionFromDevice && Transferred)
        {
            NTSTATUS CopyStatus = RhCopySpbBuffer(&Transfers[Index], (PUCHAR)Request + Request->Transfers[Index].BufferOffset, Transferred, TRUE);

            if (!NT_SUCCESS(CopyStatus) && NT_SUCCESS(Status))
                Status = CopyStatus;
        }
        CompletedBytes += Transferred;
    }

Cleanup:
    if (GateEntered)
        RhLeaveI2cTransfer(Context);
    if (Request)
        ExFreePoolWithTag(Request, RH_TAG);
    if (BytesTransferred)
        *BytesTransferred = CompletedBytes;
    return Status;
}

static
NTSTATUS
RhExecuteUserSpbTransfers(
    _Inout_ PRH_FILE_CONTEXT Context,
    _In_reads_(TransferCount) PSPB_TRANSFER_LIST_ENTRY UserTransfers,
    _In_ ULONG TransferCount,
    _Out_ PULONG BytesTransferred)
{
    PSPB_TRANSFER_LIST_ENTRY Transfers;
    PSPB_TRANSFER_BUFFER_LIST_ENTRY *Lists;
    PUCHAR Data = NULL;
    ULONG TotalLength = 0;
    ULONG Offset;
    ULONG Index;
    ULONG Entry;
    NTSTATUS Status = STATUS_SUCCESS;

    *BytesTransferred = 0;
    Transfers = ExAllocatePoolWithTag(NonPagedPool, TransferCount * (sizeof(*Transfers) + sizeof(*Lists)), RH_TAG);
    if (!Transfers)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Transfers, UserTransfers, TransferCount * sizeof(*Transfers));
    Lists = (PSPB_TRANSFER_BUFFER_LIST_ENTRY *)&Transfers[TransferCount];
    RtlZeroMemory(Lists, TransferCount * sizeof(*Lists));

    _SEH2_TRY
    {
        for (Index = 0; Index < TransferCount && NT_SUCCESS(Status); Index++)
        {
            PSPB_TRANSFER_LIST_ENTRY Transfer = &Transfers[Index];
            BOOLEAN ToDevice = Transfer->Direction == SpbTransferDirectionToDevice;
            ULONG Length = 0;

            if (!ToDevice && Transfer->Direction != SpbTransferDirectionFromDevice)
            {
                Status = STATUS_INVALID_PARAMETER;
                break;
            }

            if (Transfer->Buffer.Format == SpbTransferBufferFormatSimple)
            {
                Length = Transfer->Buffer.Simple.BufferCb;
                if (ToDevice)
                    ProbeForRead(Transfer->Buffer.Simple.Buffer, Length, sizeof(UCHAR));
                else
                    ProbeForWrite(Transfer->Buffer.Simple.Buffer, Length, sizeof(UCHAR));
            }
            else if (Transfer->Buffer.Format == SpbTransferBufferFormatList &&
                     Transfer->Buffer.BufferList.ListCe != 0 &&
                     Transfer->Buffer.BufferList.ListCe <= RH_SPB_MAXIMUM_BUFFER_LIST_ENTRIES)
            {
                ULONG ListBytes = Transfer->Buffer.BufferList.ListCe * sizeof(SPB_TRANSFER_BUFFER_LIST_ENTRY);

                ProbeForRead(Transfer->Buffer.BufferList.List, ListBytes, TYPE_ALIGNMENT(SPB_TRANSFER_BUFFER_LIST_ENTRY));
                Lists[Index] = ExAllocatePoolWithTag(NonPagedPool, ListBytes, RH_TAG);
                if (!Lists[Index])
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                    break;
                }
                RtlCopyMemory(Lists[Index], Transfer->Buffer.BufferList.List, ListBytes);
                for (Entry = 0; Entry < Transfer->Buffer.BufferList.ListCe; Entry++)
                {
                    ULONG EntryLength = Lists[Index][Entry].BufferCb;

                    if (EntryLength > RH_SPB_MAXIMUM_REQUEST_LENGTH - Length)
                    {
                        Status = STATUS_INVALID_BUFFER_SIZE;
                        break;
                    }
                    if (ToDevice)
                        ProbeForRead(Lists[Index][Entry].Buffer, EntryLength, sizeof(UCHAR));
                    else
                        ProbeForWrite(Lists[Index][Entry].Buffer, EntryLength, sizeof(UCHAR));
                    Length += EntryLength;
                }
            }
            else
            {
                Status = STATUS_INVALID_PARAMETER;
            }

            if (NT_SUCCESS(Status) && (!Length || Length > RH_SPB_MAXIMUM_REQUEST_LENGTH - TotalLength))
                Status = STATUS_INVALID_BUFFER_SIZE;
            if (NT_SUCCESS(Status))
                TotalLength += Length;
            Transfer->Buffer.Simple.BufferCb = Length;
        }

        if (NT_SUCCESS(Status))
        {
            Data = ExAllocatePoolWithTag(NonPagedPool, TotalLength, RH_TAG);
            if (!Data)
                Status = STATUS_INSUFFICIENT_RESOURCES;
        }

        if (NT_SUCCESS(Status))
        {
            RtlZeroMemory(Data, TotalLength);
            for (Index = 0, Offset = 0; Index < TransferCount; Index++)
            {
                PSPB_TRANSFER_LIST_ENTRY Transfer = &Transfers[Index];
                ULONG Length = Transfer->Buffer.Simple.BufferCb;

                if (Transfer->Direction == SpbTransferDirectionToDevice)
                {
                    if (Lists[Index])
                    {
                        ULONG Copied = 0;

                        for (Entry = 0; Entry < UserTransfers[Index].Buffer.BufferList.ListCe; Entry++)
                        {
                            RtlCopyMemory(Data + Offset + Copied, Lists[Index][Entry].Buffer, Lists[Index][Entry].BufferCb);
                            Copied += Lists[Index][Entry].BufferCb;
                        }
                    }
                    else
                    {
                        RtlCopyMemory(Data + Offset, UserTransfers[Index].Buffer.Simple.Buffer, Length);
                    }
                }
                Transfer->Buffer.Format = SpbTransferBufferFormatSimpleNonPaged;
                Transfer->Buffer.Simple.Buffer = Data + Offset;
                Offset += Length;
            }
        }
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    if (NT_SUCCESS(Status))
        Status = RhExecuteSpbTransfers(Context, Transfers, TransferCount, BytesTransferred);

    if (NT_SUCCESS(Status))
    {
        _SEH2_TRY
        {
            for (Index = 0; Index < TransferCount; Index++)
            {
                PSPB_TRANSFER_LIST_ENTRY Transfer = &Transfers[Index];

                if (Transfer->Direction != SpbTransferDirectionFromDevice)
                    continue;
                if (Lists[Index])
                {
                    ULONG Copied = 0;

                    for (Entry = 0; Entry < UserTransfers[Index].Buffer.BufferList.ListCe; Entry++)
                    {
                        RtlCopyMemory(Lists[Index][Entry].Buffer, (PUCHAR)Transfer->Buffer.Simple.Buffer + Copied, Lists[Index][Entry].BufferCb);
                        Copied += Lists[Index][Entry].BufferCb;
                    }
                }
                else
                {
                    RtlCopyMemory(UserTransfers[Index].Buffer.Simple.Buffer, Transfer->Buffer.Simple.Buffer, Transfer->Buffer.Simple.BufferCb);
                }
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
    }

    for (Index = 0; Index < TransferCount; Index++)
    {
        if (Lists[Index])
            ExFreePoolWithTag(Lists[Index], RH_TAG);
    }
    if (Data)
        ExFreePoolWithTag(Data, RH_TAG);
    ExFreePoolWithTag(Transfers, RH_TAG);
    return Status;
}

static
NTSTATUS
RhAccessSpbConnection(
    _Inout_ PRH_FILE_CONTEXT Context,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpStack)
{
    PSPB_TRANSFER_LIST TransferList = Irp->AssociatedIrp.SystemBuffer;
    ULONG InputLength = IrpStack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG RequiredLength;
    ULONG BytesTransferred = 0;
    NTSTATUS Status;

    switch (IrpStack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_SPB_LOCK_CONTROLLER:
        case IOCTL_SPB_LOCK_CONNECTION:
            return RhAcquireI2cLock(Context);

        case IOCTL_SPB_UNLOCK_CONTROLLER:
        case IOCTL_SPB_UNLOCK_CONNECTION:
            return RhReleaseI2cLock(Context);

        case IOCTL_SPB_EXECUTE_SEQUENCE:
            if (!TransferList || InputLength < sizeof(SPB_TRANSFER_LIST) || TransferList->Size != sizeof(SPB_TRANSFER_LIST) || TransferList->Reserved || !TransferList->TransferCount || TransferList->TransferCount > RH_SPB_MAXIMUM_TRANSFERS)
                return STATUS_INVALID_PARAMETER;
            if (TransferList->TransferCount > (MAXULONG - FIELD_OFFSET(SPB_TRANSFER_LIST, Transfers)) / sizeof(SPB_TRANSFER_LIST_ENTRY))
                return STATUS_INTEGER_OVERFLOW;
            RequiredLength = FIELD_OFFSET(SPB_TRANSFER_LIST, Transfers) + TransferList->TransferCount * sizeof(SPB_TRANSFER_LIST_ENTRY);
            if (InputLength < RequiredLength)
                return STATUS_BUFFER_TOO_SMALL;
            if (Irp->RequestorMode != KernelMode)
                Status = RhExecuteUserSpbTransfers(Context, TransferList->Transfers, TransferList->TransferCount, &BytesTransferred);
            else
                Status = RhExecuteSpbTransfers(Context, TransferList->Transfers, TransferList->TransferCount, &BytesTransferred);
            if (NT_SUCCESS(Status))
                Irp->IoStatus.Information = BytesTransferred;
            return Status;

        default:
            return STATUS_INVALID_DEVICE_REQUEST;
    }
}

static
NTSTATUS
NTAPI
RhReadWrite(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IrpStack = IoGetCurrentIrpStackLocation(Irp);
    PRH_FILE_CONTEXT Context = IrpStack->FileObject ? IrpStack->FileObject->FsContext : NULL;
    PRH_CONNECTION_ENTRY Entry = Context ? Context->Connection : NULL;
    SPB_TRANSFER_LIST_ENTRY Transfer;
    ULONG BufferLength;
    ULONG BytesTransferred = 0;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Information = 0;
    if (!Entry || Entry->Class != CM_RESOURCE_CONNECTION_CLASS_SERIAL || Entry->Type != CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
        goto Complete;
    }
    BufferLength = IrpStack->MajorFunction == IRP_MJ_READ ? IrpStack->Parameters.Read.Length : IrpStack->Parameters.Write.Length;
    if (!Irp->AssociatedIrp.SystemBuffer || !BufferLength)
    {
        Status = STATUS_INVALID_PARAMETER;
        goto Complete;
    }
    RtlZeroMemory(&Transfer, sizeof(Transfer));
    Transfer.Direction = IrpStack->MajorFunction == IRP_MJ_READ ? SpbTransferDirectionFromDevice : SpbTransferDirectionToDevice;
    Transfer.Buffer.Format = SpbTransferBufferFormatSimpleNonPaged;
    Transfer.Buffer.Simple.Buffer = Irp->AssociatedIrp.SystemBuffer;
    Transfer.Buffer.Simple.BufferCb = BufferLength;
    Status = RhExecuteSpbTransfers(Context, &Transfer, 1, &BytesTransferred);
    Irp->IoStatus.Information = BytesTransferred;

Complete:
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
NTAPI
RhDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IrpStack = IoGetCurrentIrpStackLocation(Irp);
    PRH_FILE_CONTEXT Context = IrpStack->FileObject ? IrpStack->FileObject->FsContext : NULL;
    PRH_CONNECTION_ENTRY Entry = Context ? Context->Connection : NULL;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Information = 0;
    if (Entry && Entry->Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL && Entry->Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C)
    {
        Status = RhAccessSpbConnection(Context, Irp, IrpStack);
    }
    else switch (IrpStack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_RH_QUERY_CONNECTION_PROPERTIES:
            Status = RhQueryConnection(Irp, IrpStack);
            break;

        case IOCTL_RH_REGISTER_CONNECTION:
            Status = RhRegisterConnection(Irp, IrpStack);
            break;

        case IOCTL_RH_ALLOCATE_CONNECTION:
            Status = RhAllocateUpdateConnection(Irp, IrpStack, TRUE);
            break;

        case IOCTL_RH_UPDATE_CONNECTION_PROPERTIES:
            Status = RhAllocateUpdateConnection(Irp, IrpStack, FALSE);
            break;

        case IOCTL_RH_FREE_CONNECTION:
            Status = RhFreeConnection(Irp, IrpStack);
            break;

        default:
            Status = STATUS_INVALID_DEVICE_REQUEST;
            break;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
VOID
NTAPI
RhUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
    IoDeleteSymbolicLink(&RhSymbolicName);
    while (!IsListEmpty(&RhConnectionList))
    {
        PLIST_ENTRY Link = RemoveHeadList(&RhConnectionList);
        PRH_CONNECTION_ENTRY Entry = CONTAINING_RECORD(Link, RH_CONNECTION_ENTRY, ListEntry);

        ASSERT(!Entry->Temporary);
        ASSERT(!Entry->Owner);
        RhDestroyConnection(Entry);
    }
    if (RhDeviceObject)
        IoDeleteDevice(RhDeviceObject);
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNICODE_STRING DeviceName = RTL_CONSTANT_STRING(RESOURCE_HUB_DEVICE_NAME);
    ULONG Index;
    NTSTATUS Status;

    UNREFERENCED_PARAMETER(RegistryPath);
    InitializeListHead(&RhConnectionList);
    ExInitializeFastMutex(&RhConnectionLock);
    for (Index = 0; Index < RTL_NUMBER_OF(RhI2cGates); Index++)
    {
        KeInitializeSpinLock(&RhI2cGates[Index].StateLock);
        KeInitializeEvent(&RhI2cGates[Index].StateChanged, NotificationEvent, TRUE);
    }
    RtlInitUnicodeString(&RhSymbolicName, RESOURCE_HUB_SYMBOLIC_NAME);
    Status = IoCreateDevice(DriverObject, 0, &DeviceName, FILE_DEVICE_RESOURCE_HUB, FILE_DEVICE_SECURE_OPEN, FALSE, &RhDeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    RhDeviceObject->Flags |= DO_BUFFERED_IO;
    Status = IoCreateSymbolicLink(&RhSymbolicName, &DeviceName);
    if (!NT_SUCCESS(Status))
    {
        IoDeleteDevice(RhDeviceObject);
        RhDeviceObject = NULL;
        return Status;
    }
    DriverObject->MajorFunction[IRP_MJ_CREATE] = RhCreateClose;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = RhCreateClose;
    DriverObject->MajorFunction[IRP_MJ_READ] = RhReadWrite;
    DriverObject->MajorFunction[IRP_MJ_WRITE] = RhReadWrite;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = RhDeviceControl;
    DriverObject->DriverUnload = RhUnload;
    RhDeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    DPRINT("RESHUB: connection broker initialized\n");
    return STATUS_SUCCESS;
}
