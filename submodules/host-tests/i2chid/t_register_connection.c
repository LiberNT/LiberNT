/*
 * PROJECT: LiberNT host-native tests
 * LICENSE: GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * COPYRIGHT: Copyright 2026 LiberNT
 *
 * PURPOSE: Pins the AML property blob the ACPI bus driver registers with the Resource Hub to the bytes the hub
 *          hands on to the controller, and to the same bytes read out of _CRS by the GSB region handler. Three
 *          modules share one byte string with no descriptor structure in common:
 *            - drivers/bus/acpi/buspdo.c     builds it with the real AcpiRsCreateAmlResources and wraps it in a
 *                                            RH_REGISTER_CONNECTION_INPUT (buspdo.c:1033-1102);
 *            - drivers/bus/reshub/reshub.c   stores it (RhRegisterConnection, reshub.c:354), returns it
 *                                            (RhQueryConnection, reshub.c:413), patches it
 *                                            (RhApplyConnectionParameters, reshub.c:516) and decodes it
 *                                            (RhParseI2cConnection, reshub.c:807);
 *            - drivers/bus/acpi/gsbregion.c  decodes the same descriptor straight from a _CRS buffer
 *                                            (AcpiGsbI2cConnectionLength, gsbregion.c:165).
 *          Every offset used is one the code under test uses: reshub.c's own RH_AML_* defines, or ACPICA's
 *          descriptor layout (drivers/bus/acpi/acpica/include/amlresrc.h:470 for the I2C serial bus
 *          descriptor, :468 for the GPIO descriptor, and resources/rsserial.c:330-392 for which ACPI_RESOURCE
 *          field ACPICA moves into which AML byte). Nothing here is invented; where a value has no source the
 *          case is left out.
 *
 *          Reference machine (Lenovo Legion RPL-H): touchpad ACPI\ELAN06FA\1 behind controller
 *          PCI\VEN_8086&DEV_7A4C, with its interrupt registered as a second (GPIO) connection.
 *
 * WHAT IS REAL HERE: buspdo.c and reshub.c are compiled in full and called directly. Only the two entry
 *          points the ACPI driver uses to reach the hub are supplied by this file, because a host process has
 *          no object manager: IoGetDeviceObjectPointer and IoBuildDeviceIoControlRequest. IoCallDriver is the
 *          runtime's own (hostrt.c:885), so it advances the stack and dispatches through the driver object's
 *          MajorFunction table, which main() fills with reshub's real RhDeviceControl (reshub.c:1578).
 */

#include "drivers/bus/acpi/precomp.h"

/* buspdo.c keeps BuspRegisterConnectionResource out of the build when UNIT_TEST is defined (buspdo.c:1 and
   buspdo.c:1132), so UNIT_TEST must stay undefined here. gsbregion.c is not included, because its UNIT_TEST
   guard removes the opposite functions (gsbregion.c:212); only its standalone descriptor length helper is,
   extracted verbatim into i2chid_gsb_connection.h. */
#include "drivers/bus/acpi/buspdo.c"
#include "drivers/bus/reshub/reshub.c"

#include <stdio.h>
#include <string.h>
#include <hostrt.h>
#include "i2chid_gsb_connection.h"

static unsigned Checks, Failures;
static const char *Scenario = "generic";

#define CHECK(e, ...) do { \
    Checks++; \
    if (!(e)) { Failures++; printf("[%s] line %d: check failed: %s: ", Scenario, __LINE__, #e); printf(__VA_ARGS__); putchar('\n'); } \
} while (0)

#define TEST_TAG 'iRht'

/* reshub.c:826 requires at least this many bytes of type specific data before the ResourceSource string; the
   value is the literal that reader uses, not a new constant. */
#define I2C_MINIMUM_TYPE_DATA 6

/* An I2C serial bus descriptor as ACPICA emits one, for the hub-side cases that do not go through the ACPI
 * driver. Offsets from drivers/bus/acpi/acpica/include/amlresrc.h:470 (AML_RESOURCE_I2C_SERIALBUS) read through
 * AML_RESOURCE_LARGE_HEADER_COMMON and AML_RESOURCE_SERIAL_COMMON:
 *   0  descriptor type      3  RevisionId      5  serial bus type     7  TypeSpecificFlags
 *   1  descriptor length    4  ResSourceIndex  6  Flags              10  TypeDataLength
 *                                                                          12 ConnectionSpeed
 *                                                                          16 SlaveAddress
 * 18  ResourceSource string, 5 bytes for "I2C2" plus the NUL, so the descriptor is 23 bytes. */
static UCHAR I2cAmlBlob[] = {
    SERIAL_BUS_DESCRIPTOR, 23, 0x00,
    1, 0,
    RH_AML_I2C_TYPE, 0,
    0x00, 0x00,
    1, 6, 0x00,
    0x50, 0xc3, 0x00, 0x00,     /* 50000 */
    0x10, 0x00,                 /* slave address 0x0010 */
    'I', '2', 'C', '2', 0x00
};

/* ------------------------------------------------- the hub device the ACPI driver finds --------------------------------- */

static PDEVICE_OBJECT HubDeviceObject;
static FILE_OBJECT HubFileObject;
static PUCHAR LastInput;            /* the registration buffer the ACPI driver built, copied before it is freed */
static ULONG LastInputLength;
static ULONG SentIoctls[8];
static ULONG SentIoctlCount;

static const UNICODE_STRING ResourceHubName = RTL_CONSTANT_STRING(RESOURCE_HUB_DEVICE_NAME);

NTSTATUS
IoGetDeviceObjectPointer(
    _In_ PUNICODE_STRING ObjectName,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PFILE_OBJECT *FileObject,
    _Out_ PDEVICE_OBJECT *DeviceObject)
{
    UNREFERENCED_PARAMETER(DesiredAccess);

    if (HubDeviceObject == NULL || !RtlEqualUnicodeString(ObjectName, &ResourceHubName, TRUE))
        return STATUS_OBJECT_NAME_NOT_FOUND;
    *FileObject = &HubFileObject;
    *DeviceObject = HubDeviceObject;
    return STATUS_SUCCESS;
}

PIRP
IoBuildDeviceIoControlRequest(
    _In_ ULONG IoControlCode,
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PVOID InputBuffer,
    _In_ ULONG InputBufferLength,
    _Out_opt_ PVOID OutputBuffer,
    _In_ ULONG OutputBufferLength,
    _In_ BOOLEAN BufferedIo,
    _Inout_opt_ PKEVENT Event,
    _Inout_opt_ PIO_STATUS_BLOCK IoStatus)
{
    PIO_STACK_LOCATION Stack;
    PIRP Irp;

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(BufferedIo);
    UNREFERENCED_PARAMETER(OutputBuffer);
    Irp = IoAllocateIrp(1, FALSE);
    if (Irp == NULL)
        return NULL;
    if (InputBuffer != NULL && InputBufferLength != 0)
    {
        /* Keep a copy: the test inspects what was sent after the writer has freed its own buffer. */
        if (LastInput != NULL)
            ExFreePoolWithTag(LastInput, TEST_TAG);
        LastInput = ExAllocatePoolWithTag(NonPagedPool, InputBufferLength, TEST_TAG);
        if (LastInput != NULL)
        {
            RtlCopyMemory(LastInput, InputBuffer, InputBufferLength);
            LastInputLength = InputBufferLength;
        }
        if (SentIoctlCount < RTL_NUMBER_OF(SentIoctls))
            SentIoctls[SentIoctlCount++] = IoControlCode;
    }
    Irp->AssociatedIrp.SystemBuffer = InputBuffer;
    /* A host build has no I/O manager to copy the buffer, and the hub handlers only read it, so the pointer the
       caller passed is the buffered system address the handler sees. */
    Irp->Flags |= IRP_BUFFERED_IO | IRP_SYNCHRONOUS_API;
    Irp->UserIosb = IoStatus;
    Irp->UserEvent = Event;
    /* hostrt.c:860 leaves CurrentLocation at StackCount + 1 and hostrt.c:892 makes slot 0 current before it
       dispatches, so slot 0 is the location the real builder fills for the target driver. */
    Stack = (PIO_STACK_LOCATION)(Irp + 1);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->MinorFunction = 0;
    Stack->DeviceObject = HubDeviceObject;
    Stack->FileObject = &HubFileObject;
    Stack->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputBufferLength;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputBufferLength;
    return Irp;
}

/* No IofCallDriver here: hostrt.c:885 is the one that makes slot 0 current, records the target device on it and
   dispatches through DriverObject.MajorFunction, which main() points at RhDeviceControl (reshub.c:1578). A
   registration therefore goes through the hub's real dispatch and the hub's real completion (reshub.c:1621). */

/* ------------------------------------------------------------- the helpers ---------------------------------------------- */

static PRH_CONNECTION_ENTRY
FindEntryById(
    _In_ ULONGLONG ConnectionId)
{
    PLIST_ENTRY Link;
    PRH_CONNECTION_ENTRY Entry;
    PRH_CONNECTION_ENTRY Found = NULL;

    ExAcquireFastMutex(&RhConnectionLock);
    for (Link = RhConnectionList.Flink; Link != &RhConnectionList; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, RH_CONNECTION_ENTRY, ListEntry);
        if (!Entry->Deleted && Entry->ConnectionId.QuadPart == (LONGLONG)ConnectionId)
        {
            Found = Entry;
            break;
        }
    }
    ExReleaseFastMutex(&RhConnectionLock);
    return Found;
}

static ULONG
CountEntriesById(
    _In_ ULONGLONG ConnectionId)
{
    PLIST_ENTRY Link;
    PRH_CONNECTION_ENTRY Entry;
    ULONG Count = 0;

    ExAcquireFastMutex(&RhConnectionLock);
    for (Link = RhConnectionList.Flink; Link != &RhConnectionList; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, RH_CONNECTION_ENTRY, ListEntry);
        if (!Entry->Deleted && Entry->ConnectionId.QuadPart == (LONGLONG)ConnectionId)
            Count++;
    }
    ExReleaseFastMutex(&RhConnectionLock);
    return Count;
}

/* An I2C serial bus resource as _CRS reports it for the ELAN touchpad. */
static void
SetI2cResource(
    _Out_ ACPI_RESOURCE * Resource,
    _Inout_z_ const char *SourcePath,
    ULONG SlaveAddress,
    ULONG ConnectionSpeed,
    BOOLEAN TenBit)
{
    RtlZeroMemory(Resource, sizeof(*Resource));
    Resource->Type = ACPI_RESOURCE_TYPE_SERIAL_BUS;
    Resource->Length = ACPI_RS_SIZE(ACPI_RESOURCE_I2C_SERIALBUS);
    Resource->Data.I2cSerialBus.Type = ACPI_RESOURCE_SERIAL_TYPE_I2C;
    Resource->Data.I2cSerialBus.RevisionId = 1;
    Resource->Data.I2cSerialBus.TypeRevisionId = 1;
    Resource->Data.I2cSerialBus.SlaveAddress = (UINT16)SlaveAddress;
    Resource->Data.I2cSerialBus.ConnectionSpeed = (UINT32)ConnectionSpeed;
    /* rsserial.c:381 moves AccessMode bit 0 into bit 0 of TypeSpecificFlags, which is the 10 bit address mode
       reshub.c:840 reads back. */
    Resource->Data.I2cSerialBus.AccessMode = TenBit ? 1 : 0;
    Resource->Data.I2cSerialBus.TypeDataLength = I2C_MINIMUM_TYPE_DATA;
    Resource->Data.I2cSerialBus.ResourceSource.Index = 0;
    Resource->Data.I2cSerialBus.ResourceSource.StringLength = (UINT16)(strlen(SourcePath) + 1);
    Resource->Data.I2cSerialBus.ResourceSource.StringPtr = (char *)SourcePath;
}

/* A GpioInt resource, which is what the touchpad interrupt becomes: buspdo.c:1026 registers one connection per
   pin, keyed by the allocated GSIV. Only the fields the hub and ACPICA look at are filled in. */
static void
SetGpioInterruptResource(
    _Out_ ACPI_RESOURCE * Resource,
    _Inout_z_ const char *SourcePath,
    _In_ UINT16 *PinTable,
    ULONG PinCount)
{
    RtlZeroMemory(Resource, sizeof(*Resource));
    Resource->Type = ACPI_RESOURCE_TYPE_GPIO;
    Resource->Length = ACPI_RS_SIZE(ACPI_RESOURCE_GPIO);
    Resource->Data.Gpio.RevisionId = 1;
    Resource->Data.Gpio.ConnectionType = ACPI_RESOURCE_GPIO_TYPE_INT;   /* acrestyp.h:449 */
    Resource->Data.Gpio.PinTableLength = (UINT16)PinCount;
    Resource->Data.Gpio.PinTable = PinTable;
    Resource->Data.Gpio.ResourceSource.Index = 0;
    Resource->Data.Gpio.ResourceSource.StringLength = (UINT16)(strlen(SourcePath) + 1);
    Resource->Data.Gpio.ResourceSource.StringPtr = (char *)SourcePath;
}

/* Run the real ACPI registration and return the hub entry it produced. */
static PRH_CONNECTION_ENTRY
RegisterThroughAcpiDriver(
    _In_ PPDO_DEVICE_DATA DeviceData,
    _In_ ACPI_RESOURCE * Resource,
    _In_ ULONGLONG ConnectionId,
    _In_ UCHAR Class,
    _In_ UCHAR Type)
{
    SentIoctlCount = 0;
    if (!NT_SUCCESS(BuspRegisterConnectionResource(DeviceData, Resource, ConnectionId, Class, Type)))
        return NULL;
    return FindEntryById(ConnectionId);
}

static PRH_REGISTER_CONNECTION_INPUT
BuildInput(
    _In_ ULONGLONG ConnectionId,
    _In_ UCHAR Class,
    _In_ UCHAR Type,
    _In_opt_ PDEVICE_OBJECT ControllerDevice,
    _In_ ULONG Version,
    _In_reads_bytes_(PropertiesLength) const PUCHAR Properties,
    _In_ ULONG PropertiesLength)
{
    PRH_REGISTER_CONNECTION_INPUT Input;
    ULONG Length = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) + PropertiesLength;

    Input = ExAllocatePoolWithTag(NonPagedPool, Length, TEST_TAG);
    if (Input == NULL)
        return NULL;
    RtlZeroMemory(Input, FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties));
    Input->Version = Version;
    Input->ConnectionId.QuadPart = (LONGLONG)ConnectionId;
    Input->Class = Class;
    Input->Type = Type;
    Input->ControllerDevice = ControllerDevice;
    Input->PropertiesLength = PropertiesLength;
    RtlCopyMemory(Input->Properties, Properties, PropertiesLength);
    return Input;
}

/* Send a registration buffer to the hub through the hub's own dispatch. */
static NTSTATUS
SendRegistration(
    _In_reads_bytes_(InputLength) PRH_REGISTER_CONNECTION_INPUT Input,
    _In_ ULONG InputLength)
{
    PIO_STACK_LOCATION Stack;
    PRH_REGISTER_CONNECTION_INPUT Copy;
    NTSTATUS Status;
    PIRP Irp;

    Copy = ExAllocatePoolWithTag(NonPagedPool, InputLength, TEST_TAG);
    if (Copy == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(Copy, Input, InputLength);
    Irp = IoAllocateIrp(1, FALSE);
    if (Irp == NULL)
    {
        ExFreePoolWithTag(Copy, TEST_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Irp->AssociatedIrp.SystemBuffer = Copy;
    Stack = (PIO_STACK_LOCATION)(Irp + 1);
    /* IoAllocateIrp leaves the current location one past the only slot, the way the I/O manager does before a
       driver is called; make slot 0 current so IoGetCurrentIrpStackLocation inside RhDeviceControl sees it. */
    Irp->CurrentLocation = 1;
    Irp->Tail.Overlay.CurrentStackLocation = Stack;
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->MinorFunction = 0;
    Stack->DeviceObject = HubDeviceObject;
    Stack->FileObject = &HubFileObject;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_RH_REGISTER_CONNECTION;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputLength;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = 0;
    Status = RhDeviceControl(HubDeviceObject, Irp);
    IoFreeIrp(Irp);
    ExFreePoolWithTag(Copy, TEST_TAG);
    return Status;
}

/* A standalone entry holding a copy of Properties, for the readers that take an entry rather than an IRP. */
static PRH_CONNECTION_ENTRY
MakeEntry(
    _In_ ULONGLONG ConnectionId,
    _In_ UCHAR Class,
    _In_ UCHAR Type,
    _In_opt_ PDEVICE_OBJECT ControllerDevice,
    _In_reads_bytes_(PropertiesLength) const PUCHAR Properties,
    _In_ ULONG PropertiesLength)
{
    PRH_CONNECTION_ENTRY Entry;

    Entry = ExAllocatePoolWithTag(NonPagedPool, FIELD_OFFSET(RH_CONNECTION_ENTRY, Properties) + PropertiesLength, TEST_TAG);
    if (Entry == NULL)
        return NULL;
    RtlZeroMemory(Entry, FIELD_OFFSET(RH_CONNECTION_ENTRY, Properties));
    Entry->ConnectionId.QuadPart = (LONGLONG)ConnectionId;
    Entry->Class = Class;
    Entry->Type = Type;
    Entry->ControllerDevice = ControllerDevice;
    Entry->PropertiesLength = PropertiesLength;
    RtlCopyMemory(Entry->Properties, Properties, PropertiesLength);
    return Entry;
}

/* The connection file name reshub.c:252-255 builds when it reparses an open: L"%08lx%08lx" of the two halves of
   the id, so RESOURCE_HUB_CONNECTION_FILE_SIZE / sizeof(WCHAR) - 1 = 16 characters (reshub.h:13), which is exactly
   what RhParseConnectionId accepts (reshub.c:176). Lowercase hex, the same digits the parser takes. */
#define HUB_NAME_DIGITS (RESOURCE_HUB_CONNECTION_FILE_SIZE / sizeof(WCHAR) - 1)
static void
HubNameForId(
    _In_ ULONGLONG ConnectionId,
    _Out_writes_(HUB_NAME_DIGITS + 1) PWCHAR Buffer)
{
    ULONG Shift;
    ULONG Index;

    for (Index = 0; Index < HUB_NAME_DIGITS; Index++)
    {
        Shift = (HUB_NAME_DIGITS - 1 - Index) * 4;
        Buffer[Index] = (WCHAR)(ConnectionId >> Shift);
        Buffer[Index] &= 0xf;
        Buffer[Index] += Buffer[Index] < 10 ? L'0' : L'a' - 10;
    }
    Buffer[HUB_NAME_DIGITS] = UNICODE_NULL;
}

/* --------------------------------------------------------------- the cases ---------------------------------------------- */

/* The blob the ACPI driver produces for the touchpad connection, and everything the hub does with it. */
static void
TestI2cBlob(void)
{
    static const char Controller[] = "\\_SB.PCI0.GPP7.I2C1";
    ULONG ResourceSourceOffset;
    ULONG DescriptorLength;
    PUCHAR Properties;
    ACPI_RESOURCE * Resource;
    PFDO_DEVICE_DATA FdoData;
    PPDO_DEVICE_DATA DeviceData;
    PRH_REGISTER_CONNECTION_INPUT Input;
    PRH_CONNECTION_ENTRY Entry;
    PRH_CONNECTION_ENTRY Short;
    RH_QUERY_CONNECTION_PROPERTIES_INPUT_BUFFER Query;
    ULONG HeaderLength = FIELD_OFFSET(RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER, ConnectionProperties);
    PIO_STACK_LOCATION Stack;
    PUCHAR Output;
    WCHAR FileName[HUB_NAME_DIGITS + 1];
    UNICODE_STRING FileNameString;
    LARGE_INTEGER ParsedId;
    NTSTATUS Status;
    PIRP Irp;
    ULONG ControllerIndex = MAXULONG;
    ULONG ConnectionSpeed = 0;
    USHORT SlaveAddress = 0;
    USHORT AddressMode = 0;
    ULONGLONG ConnectionId = 0x454c414e30364641ULL;

    Scenario = "i2c blob from the ACPI driver";
    Resource = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Resource), TEST_TAG);
    DeviceData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*DeviceData), TEST_TAG);
    FdoData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*FdoData), TEST_TAG);
    CHECK(Resource != NULL && DeviceData != NULL && FdoData != NULL, "out of host memory for the fixtures");
    if (Resource == NULL || DeviceData == NULL || FdoData == NULL)
        goto Done;
    RtlZeroMemory(DeviceData, sizeof(*DeviceData));
    RtlZeroMemory(FdoData, sizeof(*FdoData));
    /* ParentFdo stays NULL, which is the branch buspdo.c:940 takes before it asks ACPICA for the
       controller node: the ResourceSource is still written into the blob, but the registration carries no
       controller device, so the hub has to decode the controller index from the path itself. */
    SetI2cResource(Resource, Controller, 0x0010, 100000, FALSE);

    Entry = RegisterThroughAcpiDriver(DeviceData, Resource, ConnectionId,
                                      CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Entry != NULL, "the hub refused a blob the ACPI driver produced");
    if (Entry == NULL)
        goto Done;

    CHECK(SentIoctlCount == 1, "the ACPI driver sent %u IOCTLs for one resource", SentIoctlCount);
    CHECK(SentIoctlCount == 1 && SentIoctls[0] == IOCTL_RH_REGISTER_CONNECTION, "IOCTL %08x",
          SentIoctlCount ? SentIoctls[0] : 0);
    CHECK(LastInput != NULL, "the registration buffer was not captured");
    if (LastInput == NULL)
        goto Done;
    Input = (PRH_REGISTER_CONNECTION_INPUT)LastInput;

    /* The envelope: what the writer promises the reader. */
    CHECK(Input->Version == RH_REGISTER_CONNECTION_VERSION, "the ACPI driver writes version %u", Input->Version);
    CHECK(Input->ConnectionId.QuadPart == (LONGLONG)ConnectionId, "id %016llx", (ULONGLONG)Input->ConnectionId.QuadPart);
    CHECK(Input->ConnectionId.QuadPart != 0, "the ACPI driver must never register id 0, reshub.c:367 refuses it");
    CHECK(Input->Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL, "class %02x", Input->Class);
    CHECK(Input->Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C, "type %02x", Input->Type);
    CHECK(Input->ControllerDevice == NULL, "an unresolvable ResourceSource must leave the controller NULL, got %p",
          Input->ControllerDevice);
    CHECK(LastInputLength == FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) + Input->PropertiesLength,
          "buffer %u should be header %u + properties %u", LastInputLength,
          (ULONG)FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties), Input->PropertiesLength);
    CHECK(Input->PropertiesLength >= RH_AML_I2C_MINIMUM_LENGTH, "PropertiesLength %u is below the I2C minimum %u",
          Input->PropertiesLength, RH_AML_I2C_MINIMUM_LENGTH);

    /* The blob, read with the offsets the hub uses. */
    Properties = Input->Properties;
    CHECK(Properties[0] == SERIAL_BUS_DESCRIPTOR, "descriptor byte %02x: reshub.c:510 requires a serial bus", Properties[0]);
    CHECK((Properties[0] & 0x80) != 0, "large-item bit missing from %02x, buspdo.c:1082 checks it", Properties[0]);
    DescriptorLength = RH_AML_LARGE_HEADER_LENGTH + RhReadUshort(Properties + 1);
    CHECK(DescriptorLength == Input->PropertiesLength, "descriptor length %u vs PropertiesLength %u",
          DescriptorLength, Input->PropertiesLength);
    CHECK(Properties[RH_AML_SERIAL_TYPE] == RH_AML_I2C_TYPE, "byte %u holds bus type %u, I2C is %u",
          RH_AML_SERIAL_TYPE, Properties[RH_AML_SERIAL_TYPE], RH_AML_I2C_TYPE);
    CHECK(Properties[3] == 1, "revision id at byte 3 is %u", Properties[3]);
    CHECK(RhReadUshort(Properties + RH_AML_SERIAL_TYPE_DATA_LENGTH) >= I2C_MINIMUM_TYPE_DATA,
          "specific data length %u is below the minimum reshub.c:826 requires, %u",
          RhReadUshort(Properties + RH_AML_SERIAL_TYPE_DATA_LENGTH), I2C_MINIMUM_TYPE_DATA);
    CHECK(RhReadUlong(Properties + RH_AML_I2C_CONNECTION_SPEED) == 100000, "speed at %u is %u",
          RH_AML_I2C_CONNECTION_SPEED, RhReadUlong(Properties + RH_AML_I2C_CONNECTION_SPEED));
    CHECK(RhReadUshort(Properties + RH_AML_I2C_SLAVE_ADDRESS) == 0x0010, "slave address at %u is %04x",
          RH_AML_I2C_SLAVE_ADDRESS, RhReadUshort(Properties + RH_AML_I2C_SLAVE_ADDRESS));
    CHECK((RhReadUshort(Properties + RH_AML_SERIAL_TYPE_FLAGS) & 1) == 0, "bit 0 of the type specific flags is set for a 7 bit target");

    /* ACPICA writes the ResourceSource string after the type specific data (rsserial.c:373 MOVE_SERIAL_RES),
       which is the offset reshub.c:828 computes, so both readings must land on the same bytes. */
    ResourceSourceOffset = RH_AML_SERIAL_TYPE_DATA + RhReadUshort(Properties + RH_AML_SERIAL_TYPE_DATA_LENGTH);
    CHECK(ResourceSourceOffset + strlen(Controller) < DescriptorLength,
          "ResourceSource at %u plus %u bytes does not fit the %u byte descriptor",
          ResourceSourceOffset, (ULONG)strlen(Controller), DescriptorLength);
    CHECK(RtlEqualMemory(Properties + ResourceSourceOffset, Controller, strlen(Controller)),
          "the controller path at %u is not what the ACPI driver wrote", ResourceSourceOffset);

    /* The hub keeps the bytes unchanged. */
    CHECK(Entry->PropertiesLength == Input->PropertiesLength, "stored %u vs sent %u",
          Entry->PropertiesLength, Input->PropertiesLength);
    CHECK(RtlCompareMemory(Entry->Properties, Properties, Input->PropertiesLength) == Input->PropertiesLength,
          "the stored blob differs from the blob the ACPI driver wrote");

    /* The GSB region handler reads the same descriptor straight out of a _CRS buffer (gsbregion.c:165): it must
       agree on where the connection ends, otherwise the region and the hub disagree about the same firmware. */
    CHECK(AcpiGsbI2cConnectionLength(Properties, Input->PropertiesLength) == Input->PropertiesLength,
          "the GSB helper reports %u for a %u byte blob",
          AcpiGsbI2cConnectionLength(Properties, Input->PropertiesLength), Input->PropertiesLength);
    CHECK(AcpiGsbI2cConnectionLength(Entry->Properties, Entry->PropertiesLength) == Entry->PropertiesLength,
          "the GSB helper rejects the blob the hub stored");

    /* The hub's own decoder is what picks the controller index and the transfer parameters (reshub.c:807). */
    Status = RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode);
    CHECK(NT_SUCCESS(Status), "RhParseI2cConnection returned %08x", Status);
    CHECK(ConnectionSpeed == 100000, "decoded speed %u", ConnectionSpeed);
    CHECK(SlaveAddress == 0x0010, "decoded slave address %04x", SlaveAddress);
    CHECK(AddressMode == INTELI2C_ADDRESS_MODE_7BIT, "decoded address mode %u", AddressMode);
    /* With no controller device RhQueryI2cControllerIndex fails (reshub.c:789), so the hub has to find the
       index in the ResourceSource string it copied out of the ACPI driver's blob (reshub.c:841). */
    CHECK(ControllerIndex == 1, "controller index decoded from the path is %u", ControllerIndex);

    /* A blob shorter than the hub's own minimum is not a connection. */
    Short = MakeEntry(0x000000000000c001ULL, CM_RESOURCE_CONNECTION_CLASS_SERIAL,
                      CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C, NULL, Properties, RH_AML_I2C_MINIMUM_LENGTH - 1);
    if (Short != NULL)
    {
        CHECK(RhParseI2cConnection(Short, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_INVALID_DEVICE_REQUEST,
              "a %u byte blob passed the I2C length gate", RH_AML_I2C_MINIMUM_LENGTH - 1);
        ExFreePoolWithTag(Short, TEST_TAG);
    }

    /* The hub hands the same bytes back to the driver that opens the connection (reshub.c:413). */
    Output = ExAllocatePoolWithTag(NonPagedPool, HeaderLength + Entry->PropertiesLength, TEST_TAG);
    Irp = IoAllocateIrp(1, FALSE);
    CHECK(Output != NULL && Irp != NULL, "no buffer or IRP for the property query");
    if (Output != NULL && Irp != NULL)
    {
        RtlZeroMemory(&Query, sizeof(Query));
        Query.Version = RH_QUERY_CONNECTION_PROPERTIES_INPUT_VERSION;
        Query.QueryType = ConnectionIdType;
        Query.u.ConnectionId.QuadPart = (LONGLONG)ConnectionId;
        RtlCopyMemory(Output, &Query, sizeof(Query));
        Irp->AssociatedIrp.SystemBuffer = Output;
        Irp->IoStatus.Information = 0;
        Stack = (PIO_STACK_LOCATION)(Irp + 1);
        Irp->CurrentLocation = 1;
        Irp->Tail.Overlay.CurrentStackLocation = Stack;
        Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
        Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_RH_QUERY_CONNECTION_PROPERTIES;
        Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Query);
        Stack->Parameters.DeviceIoControl.OutputBufferLength = HeaderLength + Entry->PropertiesLength;
        Status = RhQueryConnection(Irp, Stack);
        CHECK(NT_SUCCESS(Status), "RhQueryConnection returned %08x", Status);
        CHECK(Irp->IoStatus.Information == HeaderLength + Entry->PropertiesLength,
              "the query reported %u bytes for header %u + properties %u",
              (ULONG)Irp->IoStatus.Information, HeaderLength, Entry->PropertiesLength);
        CHECK(RhReadUlong(Output + HeaderLength + RH_AML_I2C_CONNECTION_SPEED) == 100000,
              "the queried blob lost the connection speed");
        CHECK(RhReadUshort(Output + HeaderLength + RH_AML_I2C_SLAVE_ADDRESS) == 0x0010,
              "the queried blob lost the slave address");
        /* Too little output space is refused. The query input and the property output are the same buffered
           system address (reshub.c:419-420), and a successful query has written its header over the input, so
           the second call has to be given a fresh input; reshub.c:429 copies the input before it writes. */
        RtlCopyMemory(Output, &Query, sizeof(Query));
        Stack->Parameters.DeviceIoControl.OutputBufferLength = HeaderLength - 1;
        CHECK(RhQueryConnection(Irp, Stack) == STATUS_BUFFER_TOO_SMALL, "a short output buffer was accepted");
    }
    if (Irp != NULL)
        IoFreeIrp(Irp);
    if (Output != NULL)
        ExFreePoolWithTag(Output, TEST_TAG);

    /* The file name the hub prints when it reparses an open (reshub.c:255) has to resolve back to the entry
       that holds this blob, which is how hidi2c reaches the connection. */
    HubNameForId(ConnectionId, FileName);
    RtlInitUnicodeString(&FileNameString, FileName);
    CHECK(RhParseConnectionId(&FileNameString, &ParsedId), "the hub cannot parse the name it prints for id %016llx", ConnectionId);
    CHECK(ParsedId.QuadPart == (LONGLONG)ConnectionId, "the name resolves to %016llx", (ULONGLONG)ParsedId.QuadPart);
    CHECK(FindEntryById((ULONGLONG)ParsedId.QuadPart) == Entry, "the name does not resolve to the registered entry");

Done:
    if (Resource != NULL)
        ExFreePoolWithTag(Resource, TEST_TAG);
    if (DeviceData != NULL)
        ExFreePoolWithTag(DeviceData, TEST_TAG);
    if (FdoData != NULL)
        ExFreePoolWithTag(FdoData, TEST_TAG);
}

/* A 10 bit target on a 400 kHz bus: the other shape the same code path has to carry. */
static void
TestTenBitFastMode(void)
{
    static const char Controller[] = "\\_SB.PCI0.I2C0";
    PFDO_DEVICE_DATA FdoData;
    PPDO_DEVICE_DATA DeviceData;
    PRH_CONNECTION_ENTRY Entry;
    ACPI_RESOURCE Resource;
    ULONG ControllerIndex = MAXULONG;
    ULONG ConnectionSpeed = 0;
    USHORT SlaveAddress = 0;
    USHORT AddressMode = 0;

    Scenario = "10 bit target at 400 kHz";
    FdoData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*FdoData), TEST_TAG);
    DeviceData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*DeviceData), TEST_TAG);
    if (FdoData == NULL || DeviceData == NULL)
        goto Done;
    RtlZeroMemory(FdoData, sizeof(*FdoData));
    RtlZeroMemory(DeviceData, sizeof(*DeviceData));
    /* ParentFdo stays NULL, which is the branch buspdo.c:940 takes before it asks ACPICA for the
       controller node: the ResourceSource is still written into the blob, but the registration carries no
       controller device, so the hub has to decode the controller index from the path itself. */
    SetI2cResource(&Resource, Controller, 0x0468, 400000, TRUE);

    Entry = RegisterThroughAcpiDriver(DeviceData, &Resource, 0x00000000000a0b0cULL,
                                      CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Entry != NULL, "the hub refused the 10 bit registration");
    if (Entry == NULL)
        goto Done;
    CHECK(RhReadUshort(Entry->Properties + RH_AML_I2C_SLAVE_ADDRESS) == 0x0468, "slave address %04x",
          RhReadUshort(Entry->Properties + RH_AML_I2C_SLAVE_ADDRESS));
    CHECK(RhReadUlong(Entry->Properties + RH_AML_I2C_CONNECTION_SPEED) == 400000, "speed %u",
          RhReadUlong(Entry->Properties + RH_AML_I2C_CONNECTION_SPEED));
    CHECK((RhReadUshort(Entry->Properties + RH_AML_SERIAL_TYPE_FLAGS) & 1) != 0,
          "the 10 bit flag did not reach bit 0 of the type specific flags (%04x)",
          RhReadUshort(Entry->Properties + RH_AML_SERIAL_TYPE_FLAGS));
    CHECK(RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_SUCCESS,
          "the hub cannot decode its own 10 bit blob");
    CHECK(AddressMode == INTELI2C_ADDRESS_MODE_10BIT, "decoded address mode %u", AddressMode);
    CHECK(SlaveAddress == 0x0468, "decoded slave address %04x", SlaveAddress);
    CHECK(ConnectionSpeed == 400000, "decoded speed %u", ConnectionSpeed);
    CHECK(ControllerIndex == 0, "controller index decoded from %s is %u", Controller, ControllerIndex);
Done:
    if (DeviceData != NULL)
        ExFreePoolWithTag(DeviceData, TEST_TAG);
    if (FdoData != NULL)
        ExFreePoolWithTag(FdoData, TEST_TAG);
}

/* Re-registering the same connection must not fork it, and a changed blob must replace it. */
static void
TestReRegister(void)
{
    PFDO_DEVICE_DATA FdoData;
    PPDO_DEVICE_DATA DeviceData;
    PRH_REGISTER_CONNECTION_INPUT Input;
    PRH_CONNECTION_ENTRY First;
    PRH_CONNECTION_ENTRY Again;
    ACPI_RESOURCE Resource;
    ULONGLONG ConnectionId = 0x7777666655554444ULL;
    ULONG Full = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) + sizeof(I2cAmlBlob);

    Scenario = "re-registration";
    FdoData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*FdoData), TEST_TAG);
    DeviceData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*DeviceData), TEST_TAG);
    if (FdoData == NULL || DeviceData == NULL)
        goto Done;
    RtlZeroMemory(FdoData, sizeof(*FdoData));
    RtlZeroMemory(DeviceData, sizeof(*DeviceData));
    /* ParentFdo stays NULL, which is the branch buspdo.c:940 takes before it asks ACPICA for the
       controller node: the ResourceSource is still written into the blob, but the registration carries no
       controller device, so the hub has to decode the controller index from the path itself. */
    SetI2cResource(&Resource, "\\_SB.PCI0.GPP7.I2C2", 0x0010, 100000, FALSE);

    First = RegisterThroughAcpiDriver(DeviceData, &Resource, ConnectionId,
                                      CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(First != NULL, "the first registration failed");
    Again = RegisterThroughAcpiDriver(DeviceData, &Resource, ConnectionId,
                                      CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Again == First, "an identical re-registration created a second entry (%p instead of %p)",
          (void *)Again, (void *)First);
    CHECK(CountEntriesById(ConnectionId) == 1, "%u entries carry one id", CountEntriesById(ConnectionId));

    /* Another speed is another blob: the hub must keep only the new entry. */
    Resource.Data.I2cSerialBus.ConnectionSpeed = 400000;
    Again = RegisterThroughAcpiDriver(DeviceData, &Resource, ConnectionId,
                                      CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Again != NULL && Again != First, "the changed blob did not replace the entry");
    CHECK(CountEntriesById(ConnectionId) == 1, "%u entries carry one id after the replacement",
          CountEntriesById(ConnectionId));
    if (Again != NULL)
        CHECK(RhReadUlong(Again->Properties + RH_AML_I2C_CONNECTION_SPEED) == 400000, "the stored speed is %u",
              RhReadUlong(Again->Properties + RH_AML_I2C_CONNECTION_SPEED));

    /* The version gate: a version 1 client loses the controller pointer (reshub.c:367), which is what the hub
       needs for the controller index query, so the ACPI driver has to write version 2. */
    Input = BuildInput(0x0a0b0c0d0e0f1011ULL, CM_RESOURCE_CONNECTION_CLASS_SERIAL,
                       CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C, (PDEVICE_OBJECT)FdoData, 1,
                       I2cAmlBlob, sizeof(I2cAmlBlob));
    if (Input != NULL)
    {
        CHECK(NT_SUCCESS(SendRegistration(Input, Full)), "the hub refused a version 1 registration");
        Again = FindEntryById(0x0a0b0c0d0e0f1011ULL);
        CHECK(Again != NULL && Again->ControllerDevice == NULL, "version 1 must drop the controller device");
        ExFreePoolWithTag(Input, TEST_TAG);
    }
    Input = BuildInput(0x0a0b0c0d0e0f1012ULL, CM_RESOURCE_CONNECTION_CLASS_SERIAL,
                       CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C, (PDEVICE_OBJECT)FdoData,
                       RH_REGISTER_CONNECTION_VERSION, I2cAmlBlob, sizeof(I2cAmlBlob));
    if (Input != NULL)
    {
        CHECK(NT_SUCCESS(SendRegistration(Input, Full)), "the hub refused a version 2 registration");
        Again = FindEntryById(0x0a0b0c0d0e0f1012ULL);
        CHECK(Again != NULL && Again->ControllerDevice == (PDEVICE_OBJECT)FdoData, "version 2 must keep the controller device");
        ExFreePoolWithTag(Input, TEST_TAG);
    }
Done:
    if (DeviceData != NULL)
        ExFreePoolWithTag(DeviceData, TEST_TAG);
    if (FdoData != NULL)
        ExFreePoolWithTag(FdoData, TEST_TAG);
}

/* What the hub refuses, so a mismatched writer cannot put a half-built connection into the list. */
static void
TestRegistrationValidation(void)
{
    PRH_REGISTER_CONNECTION_INPUT Input;
    ULONG Full = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) + sizeof(I2cAmlBlob);

    Scenario = "registration validation";

    Input = BuildInput(0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C,
                       NULL, RH_REGISTER_CONNECTION_VERSION, I2cAmlBlob, sizeof(I2cAmlBlob));
    if (Input != NULL)
    {
        CHECK(SendRegistration(Input, Full) == STATUS_INVALID_PARAMETER, "id 0 must be refused");
        ExFreePoolWithTag(Input, TEST_TAG);
    }

    Input = BuildInput(0x00000000000000f0ULL, CM_RESOURCE_CONNECTION_CLASS_SERIAL,
                       CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C, NULL, RH_REGISTER_CONNECTION_VERSION,
                       I2cAmlBlob, 0);
    if (Input != NULL)
    {
        CHECK(SendRegistration(Input, FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties)) == STATUS_INVALID_PARAMETER,
              "PropertiesLength 0 must be refused");
        ExFreePoolWithTag(Input, TEST_TAG);
    }

    Input = BuildInput(0x00000000000000f1ULL, CM_RESOURCE_CONNECTION_CLASS_SERIAL,
                       CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C, NULL, RH_REGISTER_CONNECTION_VERSION + 1,
                       I2cAmlBlob, sizeof(I2cAmlBlob));
    if (Input != NULL)
    {
        CHECK(SendRegistration(Input, Full) == STATUS_INVALID_PARAMETER, "a newer version must be refused");
        CHECK(FindEntryById(0x00000000000000f1ULL) == NULL, "the refused version still created an entry");
        ExFreePoolWithTag(Input, TEST_TAG);
    }

    Input = BuildInput(0x00000000000000f2ULL, CM_RESOURCE_CONNECTION_CLASS_SERIAL,
                       CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C, NULL, RH_REGISTER_CONNECTION_VERSION,
                       I2cAmlBlob, sizeof(I2cAmlBlob));
    if (Input != NULL)
    {
        /* The buffer has to hold the properties the header promises (reshub.c:366). */
        CHECK(SendRegistration(Input, Full - 4) == STATUS_BUFFER_TOO_SMALL, "a short buffer must be refused");
        CHECK(FindEntryById(0x00000000000000f2ULL) == NULL, "the refused registration still created an entry");
        CHECK(SendRegistration(Input, FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) - 1) == STATUS_BUFFER_TOO_SMALL,
              "a sub-header buffer must be refused");
        ExFreePoolWithTag(Input, TEST_TAG);
    }
}

/* The GPIO interrupt connection registered beside the I2C one, keyed by the allocated GSIV (buspdo.c:1026). */
static void
TestSecondaryInterruptConnection(void)
{
    static const char GpioController[] = "\\_SB.PCI0.GPP7";
    static UINT16 Pins[4] = {7, 8, 9, 10};
    RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER Update;
    PFDO_DEVICE_DATA FdoData;
    PPDO_DEVICE_DATA DeviceData;
    PRH_CONNECTION_ENTRY Entry;
    ACPI_RESOURCE Resource;
    PUCHAR Copy;
    ULONG ControllerIndex = MAXULONG;
    ULONG ConnectionSpeed = 0;
    USHORT SlaveAddress = 0;
    USHORT AddressMode = 0;
    ULONG Gsiv = 73;
    ULONGLONG ConnectionId;

    Scenario = "secondary gpio interrupt connection";
    FdoData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*FdoData), TEST_TAG);
    DeviceData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*DeviceData), TEST_TAG);
    if (FdoData == NULL || DeviceData == NULL)
        return;
    RtlZeroMemory(FdoData, sizeof(*FdoData));
    RtlZeroMemory(DeviceData, sizeof(*DeviceData));
    /* ParentFdo stays NULL, which is the branch buspdo.c:940 takes before it asks ACPICA for the
       controller node: the ResourceSource is still written into the blob, but the registration carries no
       controller device, so the hub has to decode the controller index from the path itself. */
    SetGpioInterruptResource(&Resource, GpioController, Pins, 1);

    ConnectionId = RH_SECONDARY_INTERRUPT_CONNECTION_ID(Gsiv);
    CHECK(ConnectionId != 0, "the secondary interrupt id for GSIV %u is zero", Gsiv);
    CHECK((ConnectionId >> 32) == 0x80000001UL, "id %016llx is not in the secondary interrupt range", ConnectionId);
    CHECK(CountEntriesById(ConnectionId) == 0, "GSIV %u was already registered", Gsiv);

    Entry = RegisterThroughAcpiDriver(DeviceData, &Resource, ConnectionId,
                                      CM_RESOURCE_CONNECTION_CLASS_GPIO, CM_RESOURCE_CONNECTION_TYPE_GPIO_IO);
    CHECK(Entry != NULL, "the hub refused the GPIO interrupt connection");
    if (Entry == NULL)
        goto Done;

    /* One GSIV is one connection, and two GSIVs are two connections. */
    CHECK(RH_SECONDARY_INTERRUPT_CONNECTION_ID(Gsiv) == ConnectionId, "the id is not stable for GSIV %u", Gsiv);
    CHECK(RH_SECONDARY_INTERRUPT_CONNECTION_ID(Gsiv + 1) != ConnectionId, "two GSIVs share one connection id");
    CHECK(RH_SECONDARY_INTERRUPT_CONNECTION_ID(Gsiv) !=
          RH_SECONDARY_INTERRUPT_CONNECTION_ID(0), "GSIV 0 and GSIV %u share one connection id", Gsiv);

    /* reshub.c:538 has to find the descriptor it expects for a GpioIo update. Read the stored blob through a
       pointer: Properties is the structure's array at the end, so indexing it directly out of the structure
       only describes one byte. */
    const PUCHAR Props = Entry->Properties;
    CHECK((Props[0] & 0x80) != 0, "the GPIO blob lost its large-item bit (%02x)", Props[0]);
    CHECK(Entry->PropertiesLength >= RH_AML_GPIO_MINIMUM_LENGTH, "the GPIO blob is %u bytes, minimum %u",
          Entry->PropertiesLength, RH_AML_GPIO_MINIMUM_LENGTH);
    CHECK(Props[RH_AML_GPIO_CONNECTION_TYPE] == ACPI_RESOURCE_GPIO_TYPE_INT,
          "byte %u holds connection type %u, GpioInt is %u", RH_AML_GPIO_CONNECTION_TYPE,
          Props[RH_AML_GPIO_CONNECTION_TYPE], ACPI_RESOURCE_GPIO_TYPE_INT);
    CHECK(RhConnectionMatchesType(Entry, GpioIoType), "the hub does not class this connection as GpioIo");
    CHECK(!RhConnectionMatchesType(Entry, I2cConnectionType), "the hub classes a GPIO connection as I2C");
    /* The I2C decoder must refuse it, so a GPIO connection can never be opened on the I2C gate (reshub.c:817). */
    CHECK(RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_INVALID_DEVICE_REQUEST,
          "the I2C decoder accepted a GPIO connection");
    /* The GSB region handler must not claim it either (gsbregion.c:172). */
    CHECK(AcpiGsbI2cConnectionLength(Entry->Properties, Entry->PropertiesLength) == 0,
          "the GSB helper treats a GPIO descriptor as an I2C connection");
    /* Patching it as I2C has to fail on the descriptor byte and leave the bytes alone. */
    Copy = ExAllocatePoolWithTag(NonPagedPool, Entry->PropertiesLength, TEST_TAG);
    if (Copy != NULL)
    {
        RtlZeroMemory(&Update, sizeof(Update));
        Update.ConnectionType = I2cConnectionType;
        RtlCopyMemory(Copy, Entry->Properties, Entry->PropertiesLength);
        CHECK(RhApplyConnectionParameters(Copy, Entry->PropertiesLength, &Update) == STATUS_INVALID_PARAMETER,
              "an I2C update was applied to a GPIO blob starting %02x", Entry->Properties[0]);
        CHECK(RtlCompareMemory(Copy, Entry->Properties, Entry->PropertiesLength) == Entry->PropertiesLength,
              "the rejected update still modified the blob");
        ExFreePoolWithTag(Copy, TEST_TAG);
    }
Done:
    if (DeviceData != NULL)
        ExFreePoolWithTag(DeviceData, TEST_TAG);
    if (FdoData != NULL)
        ExFreePoolWithTag(FdoData, TEST_TAG);
}

/* The connection update the controller asks the hub for, applied to the blob the ACPI driver wrote. */
static void
TestApplyConnectionParameters(void)
{
    static const char Controller[] = "\\_SB.PCI0.I2C3";
    RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER Update;
    PFDO_DEVICE_DATA FdoData;
    PPDO_DEVICE_DATA DeviceData;
    PRH_CONNECTION_ENTRY Patched;
    PRH_CONNECTION_ENTRY Entry;
    ACPI_RESOURCE Resource;
    PUCHAR Copy;
    UCHAR NotSerial[64];
    ULONG ControllerIndex = MAXULONG;
    ULONG ConnectionSpeed = 0;
    USHORT SlaveAddress = 0;
    USHORT AddressMode = 0;
    NTSTATUS Status;

    Scenario = "connection update on the ACPI blob";
    FdoData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*FdoData), TEST_TAG);
    DeviceData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*DeviceData), TEST_TAG);
    if (FdoData == NULL || DeviceData == NULL)
        return;
    RtlZeroMemory(FdoData, sizeof(*FdoData));
    RtlZeroMemory(DeviceData, sizeof(*DeviceData));
    /* ParentFdo stays NULL, which is the branch buspdo.c:940 takes before it asks ACPICA for the
       controller node: the ResourceSource is still written into the blob, but the registration carries no
       controller device, so the hub has to decode the controller index from the path itself. */
    SetI2cResource(&Resource, Controller, 0x0010, 100000, FALSE);
    Entry = RegisterThroughAcpiDriver(DeviceData, &Resource, 0x5a5a5a5a01010101ULL,
                                      CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    CHECK(Entry != NULL, "the I2C connection was not registered");
    if (Entry == NULL)
        goto Done;

    Copy = ExAllocatePoolWithTag(NonPagedPool, Entry->PropertiesLength, TEST_TAG);
    CHECK(Copy != NULL, "no scratch buffer for the patch");
    if (Copy == NULL)
        goto Done;
    RtlZeroMemory(&Update, sizeof(Update));
    Update.ConnectionType = I2cConnectionType;
    Update.u.I2cConnection.ConnectionSpeed = 400000;
    Update.u.I2cConnection.SlaveAddress = 0x0420;
    Update.u.I2cConnection.TypeSpecificFlags = 1;      /* 10 bit address mode, reshub.c:538 */
    RtlCopyMemory(Copy, Entry->Properties, Entry->PropertiesLength);
    Status = RhApplyConnectionParameters(Copy, Entry->PropertiesLength, &Update);
    CHECK(NT_SUCCESS(Status), "RhApplyConnectionParameters returned %08x on the blob ACPI wrote", Status);
    CHECK(RhReadUlong(Copy + RH_AML_I2C_CONNECTION_SPEED) == 400000, "the patched speed is %u",
          RhReadUlong(Copy + RH_AML_I2C_CONNECTION_SPEED));
    CHECK(RhReadUshort(Copy + RH_AML_I2C_SLAVE_ADDRESS) == 0x0420, "the patched address is %04x",
          RhReadUshort(Copy + RH_AML_I2C_SLAVE_ADDRESS));
    CHECK((RhReadUshort(Copy + RH_AML_SERIAL_TYPE_FLAGS) & 1) == 1, "the patched address mode bit is %u",
          RhReadUshort(Copy + RH_AML_SERIAL_TYPE_FLAGS) & 1);
    CHECK(Entry->PropertiesLength == 0 || Copy[0] == Entry->Properties[0], "the patch changed the descriptor byte");
    /* The stored entry is the template, not the patched copy (reshub.c:597 copies before applying). */
    CHECK(RhReadUlong(Entry->Properties + RH_AML_I2C_CONNECTION_SPEED) == 100000, "the patch wrote through to the stored entry");

    /* The hub's decoder reads the patched bytes back, which is the whole point of the update. */
    Patched = MakeEntry(0x5a5a5a5a01010102ULL, CM_RESOURCE_CONNECTION_CLASS_SERIAL,
                        CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C, NULL, Copy, Entry->PropertiesLength);
    if (Patched != NULL)
    {
        Status = RhParseI2cConnection(Patched, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode);
        CHECK(NT_SUCCESS(Status), "the patched blob cannot be decoded: %08x", Status);
        CHECK(ConnectionSpeed == 400000, "decoded speed %u", ConnectionSpeed);
        CHECK(SlaveAddress == 0x0420, "decoded slave address %04x", SlaveAddress);
        CHECK(AddressMode == INTELI2C_ADDRESS_MODE_10BIT, "decoded address mode %u", AddressMode);
        CHECK(ControllerIndex == 3, "decoded controller index %u", ControllerIndex);
        ExFreePoolWithTag(Patched, TEST_TAG);
    }

    /* A blob too short for the offsets the patch writes has to be refused, not scribbled on. */
    CHECK(RhApplyConnectionParameters(Copy, RH_AML_I2C_MINIMUM_LENGTH - 1, &Update) == STATUS_INVALID_PARAMETER,
          "a %u byte blob passed the I2C length gate", RH_AML_I2C_MINIMUM_LENGTH - 1);
    RtlCopyMemory(NotSerial, Copy, sizeof(NotSerial));
    NotSerial[0] = GPIO_INTERRUPT_IO_DESCRIPTOR;
    CHECK(RhApplyConnectionParameters(NotSerial, sizeof(NotSerial), &Update) == STATUS_INVALID_PARAMETER,
          "an I2C update passed on a descriptor that is not a serial bus");
    NotSerial[0] = SERIAL_BUS_DESCRIPTOR;
    NotSerial[RH_AML_SERIAL_TYPE] = RH_AML_SPI_TYPE;
    CHECK(RhApplyConnectionParameters(NotSerial, sizeof(NotSerial), &Update) == STATUS_INVALID_PARAMETER,
          "an I2C update passed on an SPI serial bus descriptor");
    ExFreePoolWithTag(Copy, TEST_TAG);
Done:
    if (DeviceData != NULL)
        ExFreePoolWithTag(DeviceData, TEST_TAG);
    if (FdoData != NULL)
        ExFreePoolWithTag(FdoData, TEST_TAG);
}

/* The id the ACPI driver derives is one the hub accepts and one the hub never reserves. The branch of
   BuspGetConnectionId that hashes a resolved AML pathname (buspdo.c:615) needs a loaded namespace, which a host
   process has no way to give it; t_connection_id.c covers that branch with the same real function. */
static void
TestDerivedIds(void)
{
    PPDO_DEVICE_DATA DeviceData;
    ULONGLONG First;
    ULONGLONG Second;
    ULONGLONG Other;
    ULONGLONG Gpio;

    Scenario = "derived ids";
    DeviceData = ExAllocatePoolWithTag(NonPagedPool, sizeof(*DeviceData), TEST_TAG);
    if (DeviceData == NULL)
        return;
    RtlZeroMemory(DeviceData, sizeof(*DeviceData));

    /* No AcpiHandle, so AcpiGetName fails and buspdo.c:624 hashes the handle value itself. */
    First = BuspGetConnectionId(DeviceData, 0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    Second = BuspGetConnectionId(DeviceData, 1, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C);
    Other = BuspGetConnectionId(DeviceData, 0, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_UART);
    Gpio = BuspGetConnectionId(DeviceData, 0, CM_RESOURCE_CONNECTION_CLASS_GPIO, CM_RESOURCE_CONNECTION_TYPE_GPIO_IO);

    CHECK(First != 0, "a derived id is zero, which reshub.c:367 refuses");
    CHECK(Second != 0 && Second != First, "resource index 0 and 1 share the id %016llx", First);
    CHECK(Other != First, "the connection type does not change the id");
    CHECK(Gpio != First, "a GPIO connection of the same resource shares the I2C id");
    CHECK((First >> 32) != 0x80000001UL, "the derived id %016llx is in the secondary interrupt range", First);
    CHECK(RH_SECONDARY_INTERRUPT_CONNECTION_ID((ULONG)First) != First, "a GSIV id collides with a resource id");
    ExFreePoolWithTag(DeviceData, TEST_TAG);
}

int
main(void)
{
    UNICODE_STRING HubDeviceName = RTL_CONSTANT_STRING(L"\\Device\\TestResourceHub");
    DRIVER_OBJECT DriverObject;
    ULONG Index;

    /* A crash has to leave the checks that already ran behind it. */
    setvbuf(stdout, NULL, _IONBF, 0);
    /* The hub's module state, the part of reshub's DriverEntry (reshub.c:1655-1662) that the connection list and
       the I2C gates need. DriverEntry itself is not called: it opens the real hub device name and a symbolic
       link, and IoCreateSymbolicLink has no host implementation. The device the test sends to is made below. */
    InitializeListHead(&RhConnectionList);
    ExInitializeFastMutex(&RhConnectionLock);
    for (Index = 0; Index < RTL_NUMBER_OF(RhI2cGates); Index++)
    {
        KeInitializeSpinLock(&RhI2cGates[Index].StateLock);
        KeInitializeEvent(&RhI2cGates[Index].StateChanged, NotificationEvent, TRUE);
    }
    /* ACPICA's own global mutexes have to exist before any entry point can return an error: AcpiGetName takes
       the namespace lock (nsnames.c) before it reports a bad handle, and a bare host process has no lock until
       AcpiInitializeSubsystem creates one. No table is loaded, so the pathname branch stays the one P1 covers. */
    if (AcpiInitializeSubsystem() != AE_OK)
    {
        printf("cannot initialize the ACPICA subsystem\n");
        return 1;
    }
    RtlZeroMemory(&DriverObject, sizeof(DriverObject));
    DriverObject.MajorFunction[IRP_MJ_CREATE] = (PDRIVER_DISPATCH)RhCreateClose;
    DriverObject.MajorFunction[IRP_MJ_CLOSE] = (PDRIVER_DISPATCH)RhCreateClose;
    DriverObject.MajorFunction[IRP_MJ_DEVICE_CONTROL] = (PDRIVER_DISPATCH)RhDeviceControl;
    if (!NT_SUCCESS(IoCreateDevice(&DriverObject, 0, &HubDeviceName, FILE_DEVICE_UNKNOWN, 0, FALSE, &HubDeviceObject)))
    {
        printf("cannot create the hub device\n");
        return 1;
    }
    HubFileObject.DeviceObject = HubDeviceObject;

    TestI2cBlob();
    TestTenBitFastMode();
    TestReRegister();
    TestRegistrationValidation();
    TestSecondaryInterruptConnection();
    TestApplyConnectionParameters();
    TestDerivedIds();

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
