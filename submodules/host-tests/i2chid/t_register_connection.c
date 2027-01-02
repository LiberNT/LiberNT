/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Follow firmware connection descriptors from _CRS through the kernel bus to the Resource Hub
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/bus/serial.c"
#include "ntos/bus/firmres.c"
#include "drivers/bus/reshub/reshub.c"
#include <hostrt.h>
#include "i2chid_template.h"
#include "i2chid_resources.h"

HAL_PRIVATE_DISPATCH HalPrivateDispatchTable;

static const UCHAR Standard[] = {
    0x8e, 25, 0, 1, 0, 1, 2, 0, 0, 1, 6, 0, 0xa0, 0x86, 1, 0, 0x10, 0,
    '\\', '_', 'S', 'B', '.', 'I', '2', 'C', '1', 0
};
static const UCHAR Fast[] = {
    0x8e, 27, 0, 2, 0, 1, 2, 1, 0, 1, 8, 0, 0x80, 0x1a, 6, 0, 0x68, 2, 0xaa, 0xbb,
    '\\', '_', 'S', 'B', '.', 'I', '2', 'C', '0', 0
};
static const UCHAR GpioInt[] = {
    0x8c, 32, 0, 1, 0, 1, 0, 2, 0, 1, 0, 0, 0, 0, 23, 0, 0, 25, 0, 35, 0, 0, 0, 7, 0,
    '\\', '_', 'S', 'B', '.', 'G', 'P', 'I', '0', 0
};

#define FIRST_ID 0x1234abcdfffffffeLL
static const struct
{
    const UCHAR *Bytes;
    ULONG Length;
    const char *Source;
    LONGLONG Id;
} Resources[] = {
    {Standard, sizeof(Standard), "\\_SB.I2C1", FIRST_ID},
    {Fast, sizeof(Fast), "\\_SB.I2C0", FIRST_ID + 2},
    {GpioInt, sizeof(GpioInt), "\\_SB.GPI0", FIRST_ID + 1}
};

static AML_NODE Scope, Sources[RTL_NUMBER_OF(Resources)];
static DEVICE_OBJECT Pdos[RTL_NUMBER_OF(Resources)];
static BUS_DEVICE Controllers[RTL_NUMBER_OF(Resources)];
static FILE_OBJECT Files[RTL_NUMBER_OF(Resources)];
static BOOLEAN Locked, Resolved, Bound;
static ULONG Submissions, Opens, Closes, Vectors;

VOID LbpAcquireAml(VOID) { HOST_CHECK(!Locked); Locked = TRUE; }
VOID LbpReleaseAml(VOID) { HOST_CHECK(Locked); Locked = FALSE; }
BOOLEAN LbpAmlOwned(VOID) { return Locked; }
int AmlNodeRetired(const AML_NODE *Node) { HOST_CHECK(Node == &Scope); return 0; }
PBUS_DEVICE LbpController(AML_NODE *Node) { HOST_CHECK(Locked); return Node->Binding; }

AML_NODE *
AmlResourceSource(AML_NODE *Node, const uint8_t *Path, unsigned Length)
{
    ULONG I;

    HOST_CHECK(Node == &Scope);
    for (I = 0; I < RTL_NUMBER_OF(Resources); ++I)
    {
        if (Length == strlen(Resources[I].Source) + 1 && !memcmp(Path, Resources[I].Source, Length))
            return !Resolved && Resources[I].Bytes == Fast ? NULL : &Sources[I];
    }
    HOST_CHECK(FALSE);
    return NULL;
}

NTSTATUS NTAPI
ObQueryNameString(PVOID Object, POBJECT_NAME_INFORMATION Info, ULONG Length, PULONG Needed)
{
    HOST_CHECK(Object == &Pdos[2] && Bound);
    *Needed = sizeof(*Info);
    if (Length < *Needed)
        return STATUS_INFO_LENGTH_MISMATCH;
    RtlInitUnicodeString(&Info->Name, L"\\Device\\Gpio0");
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
AllocateVector(PCCHAR Owner, USHORT Length, PULONG Vector)
{
    const char *Expected = Bound ? "\\Device\\Gpio0" : "\\_SB.GPI0";

    HOST_CHECK(!Locked && Length == strlen(Expected) && !memcmp(Owner, Expected, Length));
    *Vector = Bound ? 74 : 73;
    ++Vectors;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
IoCreateSymbolicLink(PUNICODE_STRING Link, PUNICODE_STRING Name)
{
    UNICODE_STRING Expected = RTL_CONSTANT_STRING(RESOURCE_HUB_DEVICE_NAME);

    HOST_CHECK(RtlEqualUnicodeString(Name, &Expected, TRUE));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI
IoDeleteSymbolicLink(PUNICODE_STRING Link)
{
    HOST_CHECK(Link == &RhSymbolicName);
    return STATUS_SUCCESS;
}

static NTSTATUS
Dispatch(PFILE_OBJECT File, UCHAR Major, ULONG Code, PVOID Buffer, ULONG In, ULONG Out, PIO_STATUS_BLOCK Io)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    ULONG Before = HostCompletedIrps;

    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp->RequestorMode = KernelMode;
    Irp->AssociatedIrp.SystemBuffer = Buffer;
    Irp->UserIosb = Io;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MajorFunction = Major;
    Stack->FileObject = File;
    if (Major == IRP_MJ_DEVICE_CONTROL)
    {
        Stack->Parameters.DeviceIoControl.IoControlCode = Code;
        Stack->Parameters.DeviceIoControl.InputBufferLength = In;
        Stack->Parameters.DeviceIoControl.OutputBufferLength = Out;
    }
    Status = IoCallDriver(RhDeviceObject, Irp);
    HOST_CHECK(HostCompletedIrps == Before + 1 && Irp->IoStatus.Status == Status);
    IoFreeIrp(Irp);
    return Status;
}

NTSTATUS NTAPI
ZwOpenFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Io, ULONG Share, ULONG Options)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(RESOURCE_HUB_DEVICE_NAME);
    ULONG I;

    HOST_CHECK(!Locked && RtlEqualUnicodeString(Attributes->ObjectName, &Name, TRUE));
    HOST_CHECK(Access == (FILE_READ_DATA | FILE_WRITE_DATA | SYNCHRONIZE));
    HOST_CHECK(Options == FILE_SYNCHRONOUS_IO_NONALERT && Share == (FILE_SHARE_READ | FILE_SHARE_WRITE));
    for (I = 0; I < RTL_NUMBER_OF(Files); ++I)
    {
        if (Files[I].DeviceObject)
            continue;
        Files[I].DeviceObject = RhDeviceObject;
        *Handle = &Files[I];
        ++Opens;
        return Dispatch(*Handle, IRP_MJ_CREATE, 0, NULL, 0, 0, Io);
    }
    HOST_CHECK(FALSE);
    return STATUS_INSUFFICIENT_RESOURCES;
}

NTSTATUS NTAPI
ZwClose(HANDLE Handle)
{
    PFILE_OBJECT File = Handle;
    NTSTATUS Status;

    HOST_CHECK(!Locked && File->DeviceObject == RhDeviceObject);
    Status = Dispatch(File, IRP_MJ_CLOSE, 0, NULL, 0, 0, NULL);
    HOST_CHECK(Status == STATUS_SUCCESS && !File->FsContext && !File->FsContext2);
    File->DeviceObject = NULL;
    ++Closes;
    return Status;
}

NTSTATUS NTAPI
ZwDeviceIoControlFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Routine, PVOID Context, PIO_STATUS_BLOCK Io,
                      ULONG Code, PVOID Buffer, ULONG Length, PVOID Output, ULONG Capacity)
{
    PRH_REGISTER_CONNECTION_INPUT Input = Buffer;
    ULONG I = Submissions++ % RTL_NUMBER_OF(Resources);
    BOOLEAN Interrupt = Resources[I].Bytes == GpioInt;
    ULONG Vector = Interrupt ? (Bound ? 74 : 73) : 0;
    ULONG Header = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Firmware.Properties);

    HOST_CHECK(!Locked && Handle == &Files[I]);
    HOST_CHECK(Code == IOCTL_RH_REGISTER_CONNECTION && !Output && !Capacity);
    HOST_CHECK(Length == Header + Resources[I].Length);
    if (!Input || Length != Header + Resources[I].Length)
        return STATUS_BUFFER_TOO_SMALL;
    HOST_CHECK(Input->Version == RH_REGISTER_FIRMWARE_VERSION && !Input->Reserved);
    HOST_CHECK(Input->ConnectionId.QuadPart == Resources[I].Id);
    HOST_CHECK(Input->Class == (Interrupt ? CM_RESOURCE_CONNECTION_CLASS_GPIO : CM_RESOURCE_CONNECTION_CLASS_SERIAL));
    HOST_CHECK(Input->Type == (Interrupt ? 0 : CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C));
    HOST_CHECK(Input->ControllerDevice == (Bound ? &Pdos[I] : NULL));
    HOST_CHECK(Input->Firmware.InterruptVector == Vector);
    HOST_CHECK(Input->PropertiesLength == Resources[I].Length);
    HOST_CHECK(!memcmp(Input->Firmware.Properties, Resources[I].Bytes, Resources[I].Length));
    return Dispatch(Handle, IRP_MJ_DEVICE_CONTROL, Code, Buffer, Length, Capacity, Io);
}

static ULONG
CountEntries(LONGLONG Id)
{
    PLIST_ENTRY Link;
    ULONG Count = 0;

    ExAcquireFastMutex(&RhConnectionLock);
    for (Link = RhConnectionList.Flink; Link != &RhConnectionList; Link = Link->Flink)
    {
        PRH_CONNECTION_ENTRY Entry = CONTAINING_RECORD(Link, RH_CONNECTION_ENTRY, ListEntry);

        if (Entry->ConnectionId.QuadPart == Id)
        {
            HOST_CHECK(!Entry->Deleted);
            ++Count;
        }
    }
    ExReleaseFastMutex(&RhConnectionLock);
    return Count;
}

static NTSTATUS
Query(LONGLONG Id, ULONG Vector, const UCHAR *Bytes, ULONG Length)
{
    union
    {
        RH_QUERY_CONNECTION_PROPERTIES_INPUT_BUFFER Input;
        RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Output;
        UCHAR Data[FIELD_OFFSET(RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER, ConnectionProperties) + sizeof(GpioInt)];
    } Buffer = {0};
    ULONG Header = FIELD_OFFSET(RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER, ConnectionProperties);
    IO_STATUS_BLOCK Io = {0};
    NTSTATUS Status;

    Buffer.Input.Version = RH_QUERY_CONNECTION_PROPERTIES_INPUT_VERSION;
    Buffer.Input.QueryType = Vector ? InterruptVectorType : ConnectionIdType;
    if (Vector)
        Buffer.Input.u.InterruptVector = Vector;
    else
        Buffer.Input.u.ConnectionId.QuadPart = Id;
    Status = Dispatch(NULL, IRP_MJ_DEVICE_CONTROL, IOCTL_RH_QUERY_CONNECTION_PROPERTIES, &Buffer,
                      sizeof(Buffer.Input), Header + Length, &Io);
    if (NT_SUCCESS(Status))
    {
        HOST_CHECK(Io.Information == Header + Length);
        HOST_CHECK(Buffer.Output.Version == RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_VERSION);
        HOST_CHECK(Buffer.Output.PropertiesLength == Length);
        HOST_CHECK(!memcmp(Buffer.Output.ConnectionProperties, Bytes, Length));
        if (Bytes == Standard)
        {
            Buffer.Input.Version = RH_QUERY_CONNECTION_PROPERTIES_INPUT_VERSION;
            Buffer.Input.QueryType = ConnectionIdType;
            Buffer.Input.u.ConnectionId.QuadPart = Id;
            HOST_CHECK(Dispatch(NULL, IRP_MJ_DEVICE_CONTROL, IOCTL_RH_QUERY_CONNECTION_PROPERTIES, &Buffer,
                                sizeof(Buffer.Input), Header - 1, &Io) == STATUS_BUFFER_TOO_SMALL);
            HOST_CHECK(!Io.Information);
        }
    }
    return Status;
}

static VOID
CheckName(PRH_CONNECTION_ENTRY Entry)
{
    WCHAR Buffer[RESOURCE_HUB_CONNECTION_FILE_CHARS] = {0};
    UNICODE_STRING Name;
    LARGE_INTEGER Id = {.QuadPart = 0};

    HOST_CHECK(RESOURCE_HUB_ID_TO_FILE_NAME(Entry->ConnectionId.LowPart, Entry->ConnectionId.HighPart, Buffer) == STATUS_SUCCESS);
    RtlInitUnicodeString(&Name, Buffer);
    HOST_CHECK(RhParseConnectionId(&Name, &Id));
    HOST_CHECK(Id.QuadPart == Entry->ConnectionId.QuadPart);
    ExAcquireFastMutex(&RhConnectionLock);
    HOST_CHECK(RhFindConnectionLocked(Id) == Entry);
    ExReleaseFastMutex(&RhConnectionLock);
}

static VOID
CheckI2c(PRH_CONNECTION_ENTRY Entry, ULONG Index, ULONG Speed, USHORT Address, USHORT Mode)
{
    PUCHAR Bytes = Entry->Properties;
    ULONG ActualIndex = MAXULONG, ActualSpeed = 0;
    USHORT ActualAddress = 0, ActualMode = MAXUSHORT;

    HOST_CHECK(RhConnectionMatchesType(Entry, I2cConnectionType));
    HOST_CHECK(Bytes[0] == SERIAL_BUS_DESCRIPTOR && (Bytes[0] & 0x80));
    HOST_CHECK(Bytes[RH_AML_SERIAL_TYPE] == RH_AML_I2C_TYPE);
    HOST_CHECK(RhReadUshort(Bytes + RH_AML_SERIAL_TYPE_DATA_LENGTH) >= 6);
    HOST_CHECK(RhReadUlong(Bytes + RH_AML_I2C_CONNECTION_SPEED) == Speed);
    HOST_CHECK(RhReadUshort(Bytes + RH_AML_I2C_SLAVE_ADDRESS) == Address);
    HOST_CHECK((RhReadUshort(Bytes + RH_AML_SERIAL_TYPE_FLAGS) & 1) == (Mode == INTELI2C_ADDRESS_MODE_10BIT));
    HOST_CHECK(RhParseI2cConnection(Entry, &ActualIndex, &ActualSpeed, &ActualAddress, &ActualMode) == STATUS_SUCCESS);
    HOST_CHECK(ActualIndex == Index && ActualSpeed == Speed);
    HOST_CHECK(ActualAddress == Address && ActualMode == Mode);
}

static VOID
CheckUpdate(PRH_CONNECTION_ENTRY Entry)
{
    RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER Update = {0};
    PRH_CONNECTION_ENTRY Copy;
    ULONG Index, Speed;
    USHORT Address, Mode;
    PUCHAR Bytes;

    Copy = malloc(FIELD_OFFSET(RH_CONNECTION_ENTRY, Properties) + Entry->PropertiesLength);
    HOST_CHECK(Copy != NULL);
    if (!Copy)
        return;
    memcpy(Copy, Entry, FIELD_OFFSET(RH_CONNECTION_ENTRY, Properties) + Entry->PropertiesLength);
    Bytes = Copy->Properties;
    Copy->PropertiesLength = RH_AML_I2C_MINIMUM_LENGTH - 1;
    HOST_CHECK(RhParseI2cConnection(Copy, &Index, &Speed, &Address, &Mode) == STATUS_INVALID_DEVICE_REQUEST);
    Update.ConnectionType = I2cConnectionType;
    Update.u.I2cConnection.ConnectionSpeed = 400000;
    Update.u.I2cConnection.SlaveAddress = 0x220;
    Update.u.I2cConnection.TypeSpecificFlags = 1;
    HOST_CHECK(RhApplyConnectionParameters(Bytes, Copy->PropertiesLength, &Update) == STATUS_INVALID_PARAMETER);
    Copy->PropertiesLength = Entry->PropertiesLength;
    HOST_CHECK(!memcmp(Bytes, Standard, sizeof(Standard)));
    HOST_CHECK(RhApplyConnectionParameters(Bytes, Copy->PropertiesLength, &Update) == STATUS_SUCCESS);
    CheckI2c(Copy, 1, 400000, 0x220, INTELI2C_ADDRESS_MODE_10BIT);
    HOST_CHECK(!memcmp(Entry->Properties, Standard, sizeof(Standard)));
    HOST_CHECK(!memcmp(Bytes + 18, Standard + 18, sizeof(Standard) - 18));
    Bytes[0] = GPIO_INTERRUPT_IO_DESCRIPTOR;
    HOST_CHECK(RhApplyConnectionParameters(Bytes, Copy->PropertiesLength, &Update) == STATUS_INVALID_PARAMETER);
    Bytes[0] = SERIAL_BUS_DESCRIPTOR;
    Bytes[RH_AML_SERIAL_TYPE] = RH_AML_SPI_TYPE;
    HOST_CHECK(RhApplyConnectionParameters(Bytes, Copy->PropertiesLength, &Update) == STATUS_INVALID_PARAMETER);
    free(Copy);
}

static VOID
CheckInterrupt(PRH_CONNECTION_ENTRY Entry, ULONG Vector)
{
    RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER Update = {0};
    UCHAR Copy[sizeof(GpioInt)];
    ULONG Index, Speed;
    USHORT Address, Mode;
    LONGLONG Alias = RH_SECONDARY_INTERRUPT_CONNECTION_ID(Vector);

    HOST_CHECK((ULONGLONG)Alias == (0x8000000100000000ULL | Vector));
    HOST_CHECK(Alias != RH_SECONDARY_INTERRUPT_CONNECTION_ID(Vector + 1));
    HOST_CHECK(Alias != RH_SECONDARY_INTERRUPT_CONNECTION_ID(0));
    HOST_CHECK(Entry->InterruptVector == Vector);
    HOST_CHECK(Entry->Class == CM_RESOURCE_CONNECTION_CLASS_GPIO && Entry->Type == 0);
    HOST_CHECK(!RhConnectionMatchesType(Entry, GpioIoType));
    HOST_CHECK(!RhConnectionMatchesType(Entry, I2cConnectionType));
    HOST_CHECK(RhParseI2cConnection(Entry, &Index, &Speed, &Address, &Mode) == STATUS_INVALID_DEVICE_REQUEST);
    HOST_CHECK(Query(Alias, 0, GpioInt, sizeof(GpioInt)) == STATUS_SUCCESS);
    HOST_CHECK(Query(0, Vector, GpioInt, sizeof(GpioInt)) == STATUS_SUCCESS);
    memcpy(Copy, Entry->Properties, sizeof(Copy));
    HOST_CHECK(Copy[0] == GPIO_INTERRUPT_IO_DESCRIPTOR && (Copy[0] & 0x80));
    HOST_CHECK(Entry->PropertiesLength >= RH_AML_GPIO_MINIMUM_LENGTH);
    HOST_CHECK(Copy[RH_AML_GPIO_CONNECTION_TYPE] == PNP_GPIO_IRQ_DESCRIPTOR_TYPE_INTERRUPT);
    Update.ConnectionType = I2cConnectionType;
    HOST_CHECK(RhApplyConnectionParameters(Copy, sizeof(Copy), &Update) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!memcmp(Copy, GpioInt, sizeof(Copy)));
}

static NTSTATUS
Register(PFILE_OBJECT File, PRH_REGISTER_CONNECTION_INPUT Input, ULONG Length)
{
    PVOID Buffer = malloc(Length);
    NTSTATUS Status;

    if (!Buffer)
        return STATUS_INSUFFICIENT_RESOURCES;
    memcpy(Buffer, Input, Length);
    Status = Dispatch(File, IRP_MJ_DEVICE_CONTROL, IOCTL_RH_REGISTER_CONNECTION, Buffer, Length, 0, NULL);
    free(Buffer);
    return Status;
}

typedef union
{
    RH_REGISTER_CONNECTION_INPUT Input;
    UCHAR Bytes[FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Firmware.Properties) + sizeof(GpioInt)];
} REGISTRATION;

static VOID
CheckCollision(VOID)
{
    REGISTRATION Buffer = {0};
    PRH_REGISTER_CONNECTION_INPUT Input = &Buffer.Input;
    ULONG Length = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Firmware.Properties) + sizeof(GpioInt);
    FILE_OBJECT Other = {0};

    Input->Version = RH_REGISTER_FIRMWARE_VERSION;
    Input->ConnectionId.QuadPart = Resources[2].Id;
    Input->Class = CM_RESOURCE_CONNECTION_CLASS_GPIO;
    Input->PropertiesLength = sizeof(GpioInt);
    memcpy(Input->Firmware.Properties, GpioInt, sizeof(GpioInt));
    HOST_CHECK(Register(&Other, Input, Length) == STATUS_OBJECT_NAME_COLLISION);
    Input->ConnectionId.QuadPart = FIRST_ID + 3;
    Input->Firmware.InterruptVector = Bound ? 74 : 73;
    HOST_CHECK(Register(&Other, Input, Length) == STATUS_OBJECT_NAME_COLLISION);
    HOST_CHECK(!Other.FsContext2 && !CountEntries(FIRST_ID + 3));
    HOST_CHECK(Dispatch(&Other, IRP_MJ_CLOSE, 0, NULL, 0, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK(CountEntries(Resources[2].Id) == 1);
}

static VOID
CheckTemporary(REGISTRATION Temporary, ULONG Full)
{
    FILE_OBJECT File = {0};
    IO_STATUS_BLOCK Io = {0};
    PRH_ALLOCATE_CONNECTION_OUTPUT_BUFFER Result = (PVOID)Temporary.Bytes;

    HOST_CHECK(Dispatch(&File, IRP_MJ_DEVICE_CONTROL, IOCTL_RH_REGISTER_CONNECTION, &Temporary,
                        Full, sizeof(*Result), &Io) == STATUS_SUCCESS);
    HOST_CHECK(Io.Information == sizeof(*Result) && Result->Version == RH_ALLOCATE_CONNECTION_OUTPUT_VERSION);
    HOST_CHECK(Result->ConnectionId.QuadPart && CountEntries(Result->ConnectionId.QuadPart) == 1);
    HOST_CHECK(Query(Result->ConnectionId.QuadPart, 0, Standard, sizeof(Standard)) == STATUS_SUCCESS);
    HOST_CHECK(Dispatch(&File, IRP_MJ_CLOSE, 0, NULL, 0, 0, NULL) == STATUS_SUCCESS);
    HOST_CHECK(!File.FsContext2 && !HostObjectReferences && IsListEmpty(&RhConnectionList));
}

static VOID
TestHub(VOID)
{
    REGISTRATION Buffer = {0};
    PRH_REGISTER_CONNECTION_INPUT Input = &Buffer.Input;
    ULONG Header = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties);
    ULONG Full = Header + sizeof(Standard);
    ULONG Firmware = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Firmware.Properties) + sizeof(Standard);
    FILE_OBJECT File = {0};
    LARGE_INTEGER Id = {.QuadPart = 12};
    PRH_CONNECTION_ENTRY Entry;
    PUCHAR Bytes = Input->Properties;

    Input->Version = RH_REGISTER_CONNECTION_VERSION;
    Input->Class = CM_RESOURCE_CONNECTION_CLASS_SERIAL;
    Input->Type = CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C;
    Input->PropertiesLength = sizeof(Standard);
    memcpy(Bytes, Standard, sizeof(Standard));
    HOST_CHECK(Register(&File, Input, Full) == STATUS_INVALID_PARAMETER);
    Input->ControllerDevice = &Pdos[0];
    HOST_CHECK(Register(&File, Input, Full) == STATUS_BUFFER_TOO_SMALL);
    CheckTemporary(Buffer, Full);

    Input->ConnectionId = Id;
    Input->PropertiesLength = 0;
    HOST_CHECK(Register(&File, Input, Header) == STATUS_INVALID_PARAMETER);
    Input->PropertiesLength = sizeof(Standard);
    HOST_CHECK(Register(&File, Input, Header - 1) == STATUS_BUFFER_TOO_SMALL);
    HOST_CHECK(Register(&File, Input, Full - 1) == STATUS_BUFFER_TOO_SMALL);
    Input->Version = RH_REGISTER_FIRMWARE_VERSION + 1;
    HOST_CHECK(Register(&File, Input, Firmware) == STATUS_INVALID_PARAMETER);
    Input->Version = RH_REGISTER_FIRMWARE_VERSION;
    memcpy(Input->Firmware.Properties, Standard, sizeof(Standard));
    Input->Firmware.InterruptVector = 0;
    HOST_CHECK(Register(&File, Input, Firmware - 1) == STATUS_BUFFER_TOO_SMALL);
    Input->ConnectionId.QuadPart = 0;
    HOST_CHECK(Register(&File, Input, Firmware) == STATUS_INVALID_PARAMETER);
    HOST_CHECK(!File.FsContext2 && IsListEmpty(&RhConnectionList));

    Input->ConnectionId = Id;
    Input->Version = 1;
    memcpy(Bytes, Standard, sizeof(Standard));
    HOST_CHECK(Register(&File, Input, Full) == STATUS_SUCCESS);
    ExAcquireFastMutex(&RhConnectionLock);
    Entry = RhFindConnectionLocked(Id);
    HOST_CHECK(Entry && !Entry->ControllerDevice);
    ExReleaseFastMutex(&RhConnectionLock);
    HOST_CHECK(Query(Id.QuadPart, 0, Standard, sizeof(Standard)) == STATUS_SUCCESS);

    Input->Version = RH_REGISTER_CONNECTION_VERSION;
    HOST_CHECK(Register(&File, Input, Full) == STATUS_SUCCESS);
    ExAcquireFastMutex(&RhConnectionLock);
    Entry = RhFindConnectionLocked(Id);
    HOST_CHECK(Entry && Entry->ControllerDevice == &Pdos[0]);
    ExReleaseFastMutex(&RhConnectionLock);
    HOST_CHECK(CountEntries(Id.QuadPart) == 1);
    HOST_CHECK(Query(Id.QuadPart, 0, Standard, sizeof(Standard)) == STATUS_SUCCESS);

    ++Id.QuadPart;
    Input->ConnectionId = Id;
    Input->Class = CM_RESOURCE_CONNECTION_CLASS_GPIO;
    Input->Type = CM_RESOURCE_CONNECTION_TYPE_GPIO_IO;
    Input->PropertiesLength = sizeof(GpioInt);
    memcpy(Bytes, GpioInt, sizeof(GpioInt));
    Bytes[RH_AML_GPIO_CONNECTION_TYPE] = PNP_GPIO_IRQ_DESCRIPTOR_TYPE_IO;
    HOST_CHECK(Register(&File, Input, Header + sizeof(GpioInt)) == STATUS_SUCCESS);
    ExAcquireFastMutex(&RhConnectionLock);
    Entry = RhFindConnectionLocked(Id);
    HOST_CHECK(Entry && RhConnectionMatchesType(Entry, GpioIoType));
    ExReleaseFastMutex(&RhConnectionLock);
    HOST_CHECK(CountEntries(Id.QuadPart) == 1 && CountEntries(Id.QuadPart - 1) == 1);
    HOST_CHECK(Dispatch(&File, IRP_MJ_CLOSE, 0, NULL, 0, 0, NULL) == STATUS_SUCCESS);
}

static VOID
CheckPublication(PBUS_DEVICE Device)
{
    BUS_CONNECTION *Connection = Device->Connections;
    ULONG I, Vector = Bound ? 74 : 73;
    ULONG Before = Submissions;

    HOST_CHECK(LbpPublishConnections(Device) == STATUS_SUCCESS);
    HOST_CHECK(Submissions == Before + RTL_NUMBER_OF(Resources));
    HOST_CHECK(LbpConnectionId == FIRST_ID + 2);
    HOST_CHECK(HostObjectReferences == (Bound ? RTL_NUMBER_OF(Resources) : 0));
    HOST_CHECK(Vectors == (Bound ? 2 : 1));
    for (I = 0; I < RTL_NUMBER_OF(Resources); ++I)
    {
        PRH_CONNECTION_ENTRY Entry = Files[I].FsContext2;
        PIO_RESOURCE_DESCRIPTOR Request = Device->FirmwareRequirements->List->Descriptors + I;
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Item = Device->Resources->List->PartialResourceList.PartialDescriptors + I;
        LONGLONG Id = Resources[I].Id;
        ULONG Length = Resources[I].Length;
        PUCHAR Bytes;

        HOST_CHECK(Connection && Entry);
        if (!Connection || !Entry)
            return;
        HOST_CHECK(Connection->Hub == &Files[I] && Connection->Unbound == !Bound);
        HOST_CHECK(Connection->Index == I && Connection->Id.QuadPart == Id);
        HOST_CHECK(Id > 0 && Id != RH_SECONDARY_INTERRUPT_CONNECTION_ID((ULONG)Id));
        HOST_CHECK(Entry->ConnectionId.QuadPart == Id && CountEntries(Id) == 1);
        HOST_CHECK(Entry->Owner == &Files[I] && Entry->ReferenceCount == 1 && !Entry->Temporary);
        HOST_CHECK(Entry->ControllerDevice == (Bound ? &Pdos[I] : NULL) && Entry->ReferencedController == Bound);
        HOST_CHECK(Entry->PropertiesLength == Length && Connection->Size == Length);
        if (Entry->PropertiesLength != Length || Connection->Size != Length)
            return;
        Bytes = Entry->Properties;
        HOST_CHECK(!memcmp(Bytes, Resources[I].Bytes, Length));
        HOST_CHECK(!memcmp(Bytes, Connection->Bytes, Length));
        HOST_CHECK(RH_AML_LARGE_HEADER_LENGTH + RhReadUshort(Bytes + 1) == Length);
        HOST_CHECK(Query(Id, 0, Resources[I].Bytes, Length) == STATUS_SUCCESS);
        CheckName(Entry);
        if (Resources[I].Bytes == GpioInt)
        {
            HOST_CHECK(Item->Type == CmResourceTypeInterrupt && Request->Type == CmResourceTypeInterrupt);
            HOST_CHECK(Item->Flags & CM_RESOURCE_INTERRUPT_SECONDARY_INTERRUPT);
            HOST_CHECK(Item->u.Interrupt.Vector == Vector && Item->u.Interrupt.Level == Vector);
            HOST_CHECK(Request->u.Interrupt.MinimumVector == Vector && Request->u.Interrupt.MaximumVector == Vector);
            CheckInterrupt(Entry, Vector);
        }
        else
        {
            ULONG Offset = RH_AML_SERIAL_TYPE_DATA + RhReadUshort(Bytes + RH_AML_SERIAL_TYPE_DATA_LENGTH);
            SIZE_T SourceLength = strlen(Resources[I].Source) + 1;

            HOST_CHECK(Item->Type == CmResourceTypeConnection && Request->Type == CmResourceTypeConnection);
            HOST_CHECK(Request->u.Connection.IdLowPart == (ULONG)Id && Request->u.Connection.IdHighPart == (ULONG)(Id >> 32));
            HOST_CHECK(!memcmp(&Item->u.Connection, &Request->u.Connection, sizeof(Item->u.Connection)));
            HOST_CHECK(Item->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL);
            HOST_CHECK(Item->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
            HOST_CHECK(Entry->Class == Item->u.Connection.Class && Entry->Type == Item->u.Connection.Type);
            HOST_CHECK(!Entry->InterruptVector && Entry->PropertiesLength >= RH_AML_I2C_MINIMUM_LENGTH);
            HOST_CHECK(Offset == Connection->Source && Connection->SourceLength == SourceLength);
            HOST_CHECK(Offset + SourceLength == Length && !memcmp(Bytes + Offset, Resources[I].Source, SourceLength));
            if (!Bound && Resources[I].Bytes == Standard)
            {
                HOST_CHECK(Bytes[3] == 1);
                CheckI2c(Entry, 1, 100000, 0x10, INTELI2C_ADDRESS_MODE_7BIT);
                CheckUpdate(Entry);
            }
            if (!Bound && Resources[I].Bytes == Fast)
                CheckI2c(Entry, 0, 400000, 0x268, INTELI2C_ADDRESS_MODE_10BIT);
        }
        Connection = Connection->Next;
    }
    HOST_CHECK(!Connection);
    CheckCollision();
    Before = Submissions;
    HOST_CHECK(LbpPublishConnections(Device) == STATUS_SUCCESS);
    HOST_CHECK(Submissions == Before && Opens == Before && Closes == (Bound ? RTL_NUMBER_OF(Resources) : 0));
}

static VOID
TestFirmware(VOID)
{
    UCHAR Data[sizeof(Standard) + sizeof(Fast) + sizeof(GpioInt) + 2];
    AML_VALUE Template = {.Kind = AmlBuffer, .Size = sizeof(Data), .Bytes = Data};
    BUS_DEVICE Device = {.Node = &Scope};
    ULONG I, Offset = 0;

    for (I = 0; I < RTL_NUMBER_OF(Resources); ++I)
    {
        memcpy(Data + Offset, Resources[I].Bytes, Resources[I].Length);
        Offset += Resources[I].Length;
        Controllers[I].Self = &Pdos[I];
    }
    Data[Offset] = 0x79;
    Data[Offset + 1] = 0;
    LbpConnectionId = FIRST_ID - 1;
    HalAllocateGsivForSecondaryInterrupt = AllocateVector;
    Device.Lock.OwnerThread = KeGetCurrentThread();
    HOST_CHECK(LbpDecodeResources(&Template, &Device, NULL) == STATUS_SUCCESS);
    memset(Data, 0xcc, sizeof(Data));
    HOST_CHECK(Device.Resources && Device.Resources->List->PartialResourceList.Count == RTL_NUMBER_OF(Resources));
    HOST_CHECK(Device.FirmwareRequirements && Device.FirmwareRequirements->List->Count == RTL_NUMBER_OF(Resources));
    if (Device.Resources && Device.FirmwareRequirements && Device.Connections &&
        Device.Connections->Next && Device.Connections->Next->Next)
    {
        HOST_CHECK(Device.Connections->Id.QuadPart == FIRST_ID);
        HOST_CHECK(!Device.Connections->Next->Id.QuadPart);
        HOST_CHECK(Device.Connections->Next->Next->Id.QuadPart == FIRST_ID + 1);
        Resolved = TRUE;
        CheckPublication(&Device);
        for (I = 0; I < RTL_NUMBER_OF(Resources); ++I)
            Sources[I].Binding = &Controllers[I];
        Bound = TRUE;
        CheckPublication(&Device);
        HOST_CHECK(Query(0, 73, GpioInt, sizeof(GpioInt)) == STATUS_OBJECT_NAME_NOT_FOUND);
    }
    else
        HOST_CHECK(FALSE);
    LbpFreeConnections(&Device);
    HOST_CHECK(!Device.Connections && !Locked && Closes == Opens && !HostObjectReferences);
    HOST_CHECK(IsListEmpty(&RhConnectionList));
    if (Device.Resources)
        ExFreePoolWithTag(Device.Resources, BUS_TAG);
    if (Device.FirmwareRequirements)
        ExFreePoolWithTag(Device.FirmwareRequirements, BUS_TAG);
}

int main(void)
{
    DRIVER_OBJECT Driver = {0};
    NTSTATUS Status = DriverEntry(&Driver, NULL);

    HOST_CHECK(Status == STATUS_SUCCESS);
    if (NT_SUCCESS(Status) && RhDeviceObject)
    {
        TestFirmware();
        TestHub();
        Driver.DriverUnload(&Driver);
    }
    HOST_CHECK(!HostObjectReferences && HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
