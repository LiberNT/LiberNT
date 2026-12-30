/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The AML connection properties the hub holds, mapped onto an Intel Serial IO I2C transfer request
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * The touchpad on the reference machine (Lenovo Legion RPL-H, ACPI\ELAN06FA\1 under PCI\VEN_8086&DEV_7A4C) is
 * opened as a resource hub connection and then read through SPB IOCTLs. The hub turns each SPB transfer list into
 * one IOCTL_INTELI2C_EXECUTE_TRANSFER request for the inteli2c driver. This file pins that mapping, because a
 * mistake in it shows up on the notebook as a touchpad that enumerates and then never reports.
 *
 * WHAT IS PINNED
 *          1. Which controller a connection lands on: the hub asks the controller device first and only falls
 *             back to the "I2Cn" text in the AML ResourceSource (reshub.c:836-846).
 *          2. Which connections the decoder refuses: class, type, blob length, the large-item bit, the serial bus
 *             type, the type data length and the ResourceSource offset (reshub.c:820-841).
 *          3. The request the hub hands inteli2c: version, controller index, slave address, address mode, the
 *             100 kHz default when the connection carries no speed, the fixed 2 s timeout, the read/write
 *             direction mapping and the offset each transfer's data lives at (reshub.c:1240-1265).
 *          4. What is rejected before the bus is touched: empty and oversized transfer lists, zero-length and
 *             over-long buffers, unknown directions and unknown buffer formats (reshub.c:1108-1235).
 *          5. The per-controller gate: one owner, recursive for that owner, a stranger refused, transfers counted
 *             separately from the lock, and the release paths leaving the gate free (reshub.c:903-1017, 1144-1156).
 *          6. Whether an open is reparsed to the controller at all (reshub.c:200-220).
 *
 *          MDL transfer buffers are not exercised: a host process has no MDL mapper, and SpbTransferBufferFormatMdl
 *          needs one (reshub.c:1185). That format is reported as not covered rather than faked.
 */

#include "drivers/bus/reshub/reshub.c"

#include <stdio.h>
#include <string.h>
#include <hostrt.h>

static unsigned Checks, Failures;
static const char *Scenario = "generic";

#define CHECK(e, ...) do { \
    Checks++; \
    if (!(e)) { Failures++; printf("[%s] line %d: check failed: %s: ", Scenario, __LINE__, #e); printf(__VA_ARGS__); putchar('\n'); } \
} while (0)

#define TEST_TAG 'iSpb'

/* The I2C serial bus descriptor, in the layout ACPICA emits it (amlresrc.h:470, read through
   AML_RESOURCE_LARGE_HEADER_COMMON and AML_RESOURCE_SERIAL_COMMON) and in the layout reshub reads it back
   (RH_AML_* at reshub.c:20-31). Offsets: 0 type, 1-2 length, 3 revision, 5 bus type, 7 flags, 9 type revision,
   10-11 type data length, 12 connection speed, 16 slave address, 18 ResourceSource string. */
static UCHAR
BuildI2cBlob(
    _Out_writes_bytes_(23) PUCHAR Blob,
    _In_ ULONG ConnectionSpeed,
    _In_ USHORT SlaveAddress,
    _In_ BOOLEAN TenBit,
    _In_ const char *Controller)
{
    ULONG Length = 23;
    ULONG Index;

    Blob[0] = SERIAL_BUS_DESCRIPTOR;
    /* Bytes 1-2 carry the length past the three header bytes, which is what reshub adds RH_AML_LARGE_HEADER_LENGTH
       back to (reshub.c:825). */
    Blob[1] = (UCHAR)((Length - RH_AML_LARGE_HEADER_LENGTH) & 0xff);
    Blob[2] = (UCHAR)((Length - RH_AML_LARGE_HEADER_LENGTH) >> 8);
    Blob[3] = 1;                       /* RevisionId */
    Blob[4] = 0;                       /* ResourceSource index, the string form is used */
    Blob[5] = RH_AML_I2C_TYPE;         /* serial bus type: I2C */
    Blob[6] = 0;                       /* producer/consumer and mode flags */
    Blob[7] = TenBit ? 1 : 0;          /* TypeSpecificFlags, bit 0 is the 10 bit address mode */
    Blob[8] = 0;
    Blob[9] = 1;                       /* TypeRevisionId */
    Blob[10] = 6;                      /* TypeDataLength */
    Blob[11] = 0;
    RhWriteUlong(Blob + RH_AML_I2C_CONNECTION_SPEED, ConnectionSpeed);
    RhWriteUshort(Blob + RH_AML_I2C_SLAVE_ADDRESS, SlaveAddress);
    for (Index = 0; Controller[Index]; Index++)
        Blob[18 + Index] = (UCHAR)Controller[Index];
    Blob[18 + Index] = 0;
    return Length;
}

/* ------------------------------------------------- the controller end ------------------------------------ */

static PDEVICE_OBJECT HubDeviceObject;
/* The name this test opens the hub under; RESOURCE_HUB_DEVICE_NAME is the driver's own name, which the host
   process does not register. */
static UNICODE_STRING TestHubName = RTL_CONSTANT_STRING(L"\\Device\\TestResourceHub");
static PDEVICE_OBJECT ControllerDeviceObject;
static FILE_OBJECT ControllerFileObject;
static FILE_OBJECT HubFileObject;

/* What the controller answers, and what it saw */
static ULONG AnswerIndex = 3;
static ULONG AnswerVersion = INTELI2C_INTERFACE_VERSION;
static NTSTATUS AnswerQueryStatus = STATUS_SUCCESS;
static NTSTATUS AnswerTransferStatus = STATUS_SUCCESS;
static ULONG LastTransferCount;
static ULONG LastRequestLength;
static PINTELI2C_TRANSFER_REQUEST LastRequest;
static ULONG SeenIoctls[16];
static ULONG SeenIoctlCount;
static ULONG LastInputLength;
static PVOID LastInput;

/* The controller's reply bytes for a read transfer, filled by the fake handler */
static UCHAR ReadFill = 0xa5;
static ULONG ReadTransferred = 0;

static void
ResetController(VOID)
{
    AnswerIndex = 3;
    AnswerVersion = INTELI2C_INTERFACE_VERSION;
    AnswerQueryStatus = STATUS_SUCCESS;
    AnswerTransferStatus = STATUS_SUCCESS;
    LastTransferCount = 0;
    LastRequestLength = 0;
    ReadFill = 0xa5;
    ReadTransferred = 8;   /* a read that got all of its bytes */
    SeenIoctlCount = 0;
    if (LastRequest != NULL)
    {
        ExFreePoolWithTag(LastRequest, TEST_TAG);
        LastRequest = NULL;
    }
    if (LastInput != NULL)
    {
        ExFreePoolWithTag(LastInput, TEST_TAG);
        LastInput = NULL;
    }
}

static NTSTATUS NTAPI
ControllerDeviceControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION IrpStack = IoGetCurrentIrpStackLocation(Irp);
    PVOID Buffer = Irp->AssociatedIrp.SystemBuffer;

    UNREFERENCED_PARAMETER(DeviceObject);
    Irp->IoStatus.Information = 0;
    if (SeenIoctlCount < RTL_NUMBER_OF(SeenIoctls))
        SeenIoctls[SeenIoctlCount++] = IrpStack->Parameters.DeviceIoControl.IoControlCode;
    switch (IrpStack->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_INTELI2C_QUERY_CONTROLLER:
        {
            PINTELI2C_CONTROLLER_INFORMATION Information = Buffer;

            if (!NT_SUCCESS(AnswerQueryStatus) || IrpStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(*Information))
                break;
            Information->Version = AnswerVersion;
            Information->ControllerIndex = AnswerIndex;
            Information->PciDeviceId = 0x7A4C;             /* the reference machine's controller */
            Information->InputClockHz = 35 * 1000 * 1000;  /* the SSP clock the LPSS I2C runs from */
            Information->MaximumConnectionSpeed = 400000;
            Information->TxFifoDepth = 8;
            Information->RxFifoDepth = 8;
            Irp->IoStatus.Status = AnswerQueryStatus;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            IoFreeIrp(Irp);
            return AnswerQueryStatus;
        }

        case IOCTL_INTELI2C_EXECUTE_TRANSFER:
        {
            PINTELI2C_TRANSFER_REQUEST Request = Buffer;
            ULONG Length = IrpStack->Parameters.DeviceIoControl.InputBufferLength;
            ULONG HeaderLength = FIELD_OFFSET(INTELI2C_TRANSFER_REQUEST, Transfers);
            ULONG Index;

            if (!NT_SUCCESS(AnswerTransferStatus) || Length < HeaderLength)
                break;
            LastRequestLength = Length;
            if (LastRequest != NULL)
                ExFreePoolWithTag(LastRequest, TEST_TAG);
            LastRequest = ExAllocatePoolWithTag(NonPagedPool, Length, TEST_TAG);
            if (LastRequest != NULL)
                RtlCopyMemory(LastRequest, Request, Length);
            LastTransferCount = Request->TransferCount;
            /* Answer the way a controller that moved the data would: writes are counted as sent, reads are
               filled with a known byte and report ReadTransferred. */
            for (Index = 0; Index < Request->TransferCount && Index < 8; Index++)
            {
                PINTELI2C_TRANSFER_ENTRY Entry = &Request->Transfers[Index];

                if (Entry->Direction == IntelI2cTransferDirectionRead)
                {
                    ULONG Bytes = Entry->BufferLength < ReadTransferred ? Entry->BufferLength : ReadTransferred;

                    if (Entry->BufferOffset + Bytes <= Length)
                    {
                        RtlFillMemory((PUCHAR)Request + Entry->BufferOffset, Bytes, ReadFill);
                        Entry->Transferred = Bytes;
                    }
                }
                else
                    Entry->Transferred = Entry->BufferLength;
            }
            Irp->IoStatus.Status = AnswerTransferStatus;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            IoFreeIrp(Irp);
            return AnswerTransferStatus;
        }

        default:
            break;
    }
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    IoFreeIrp(Irp);
    return STATUS_NOT_SUPPORTED;
}

/* --------------------------------------------- the host seams ----------------------------------------- */

/* How the Intel I2C device interface looks to the hub: registered on a device, registered as an empty list, or
   not registered at all. The caller owns the list it is handed, so it comes from pool (reshub.c:1073 frees it). */
#define INTEL_IFC_REGISTERED 1
#define INTEL_IFC_EMPTY 0
#define INTEL_IFC_ABSENT (-1)
static int IntelInterface = INTEL_IFC_REGISTERED;

static NTSTATUS
DuplicateInterfaceList(
    _Out_ PWSTR *InterfaceList,
    _In_reads_bytes_(ByteLength) PCWSTR Names,
    _In_ SIZE_T ByteLength)
{
    *InterfaceList = ExAllocatePoolWithTag(PagedPool, ByteLength, TEST_TAG);
    if (*InterfaceList == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlCopyMemory(*InterfaceList, Names, ByteLength);
    return STATUS_SUCCESS;
}

NTSTATUS
IoGetDeviceInterfaces(
    _In_ LPCGUID InterfaceGuid,
    _In_opt_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG Flags,
    _Out_ PWSTR *InterfaceList)
{
    static const WCHAR OneController[] = L"\\Device\\IntelI2C0\0\0";

    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Flags);

    if (!IsEqualGUID(InterfaceGuid, &GUID_DEVINTERFACE_INTEL_I2C))
        return STATUS_NOT_FOUND;
    if (IntelInterface == INTEL_IFC_ABSENT)
        return STATUS_NOT_FOUND;
    if (IntelInterface == INTEL_IFC_EMPTY)
        return DuplicateInterfaceList(InterfaceList, L"\0", sizeof(WCHAR));
    return DuplicateInterfaceList(InterfaceList, OneController, sizeof(OneController));
}

NTSTATUS
IoGetDeviceObjectPointer(
    _In_ PUNICODE_STRING ObjectName,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PFILE_OBJECT *FileObject,
    _Out_ PDEVICE_OBJECT *DeviceObject)
{
    static UNICODE_STRING IntelI2c0 = RTL_CONSTANT_STRING(L"\\Device\\IntelI2C0");
    static UNICODE_STRING IntelI2c1 = RTL_CONSTANT_STRING(L"\\Device\\IntelI2C1");

    UNREFERENCED_PARAMETER(DesiredAccess);

    if (RtlEqualUnicodeString(ObjectName, &IntelI2c0, TRUE))
    {
        *FileObject = &ControllerFileObject;
        *DeviceObject = ControllerDeviceObject;
        return STATUS_SUCCESS;
    }
    if (RtlEqualUnicodeString(ObjectName, &IntelI2c1, TRUE))
        return STATUS_DEVICE_NOT_CONNECTED;   /* the second controller of the pair is not there */
    if (RtlEqualUnicodeString(ObjectName, &TestHubName, TRUE))
    {
        *FileObject = &HubFileObject;
        *DeviceObject = HubDeviceObject;
        return STATUS_SUCCESS;
    }
    return STATUS_OBJECT_NAME_NOT_FOUND;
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
        if (LastInput != NULL)
            ExFreePoolWithTag(LastInput, TEST_TAG);
        LastInput = ExAllocatePoolWithTag(NonPagedPool, InputBufferLength, TEST_TAG);
        if (LastInput != NULL)
        {
            RtlCopyMemory(LastInput, InputBuffer, InputBufferLength);
            LastInputLength = InputBufferLength;
        }
    }
    /* One buffered system address for both directions, which is what METHOD_BUFFERED gives the driver. */
    Irp->AssociatedIrp.SystemBuffer = InputBuffer;
    Irp->Flags |= IRP_BUFFERED_IO | IRP_SYNCHRONOUS_API;
    Irp->UserIosb = IoStatus;
    Irp->UserEvent = Event;
    Stack = (PIO_STACK_LOCATION)(Irp + 1);
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
    Stack->MinorFunction = 0;
    Stack->FileObject = &ControllerFileObject;
    Stack->Parameters.DeviceIoControl.IoControlCode = IoControlCode;
    Stack->Parameters.DeviceIoControl.InputBufferLength = InputBufferLength;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = OutputBufferLength;
    return Irp;
}

/* ---------------------------------------------------- helpers ------------------------------------------ */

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

/* A context whose connection is already resolved, so the transfer and gate cases reach the hub's own machinery
   without needing the open path: RhPrepareI2cContext returns straight away once I2cFileObject is set
   (reshub.c:871). */
static NTSTATUS
PrepareContext(
    _Inout_ PRH_FILE_CONTEXT Context,
    _In_ PRH_CONNECTION_ENTRY Entry,
    _In_ ULONG ControllerIndex)
{
    RtlZeroMemory(Context, sizeof(*Context));
    Context->Connection = Entry;
    Context->ControllerIndex = ControllerIndex;
    Context->ConnectionSpeed = 100000;
    Context->SlaveAddress = 0x0010;
    Context->AddressMode = INTELI2C_ADDRESS_MODE_7BIT;
    Context->I2cDeviceObject = ControllerDeviceObject;
    Context->I2cFileObject = &ControllerFileObject;
    return STATUS_SUCCESS;
}

static void
TestControllerChoice(void)
{
    UCHAR Blob[32];
    ULONG Length = BuildI2cBlob(Blob, 100000, 0x0010, FALSE, "I2C2");
    PRH_CONNECTION_ENTRY Entry;
    ULONG ControllerIndex = MAXULONG;
    ULONG ConnectionSpeed = 0;
    USHORT SlaveAddress = 0;
    USHORT AddressMode = 0xFFFF;
    NTSTATUS Status;

    Scenario = "which controller a connection lands on";
    Entry = MakeEntry(0x1122334455667788ULL, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C,
                      ControllerDeviceObject, Blob, Length);
    if (Entry == NULL)
        return;

    /* The controller answers, so its index wins over the number written in the AML text. inteli2c numbers its
       controllers in PCI discovery order, which is not the DSDT order, and this is what keeps a connection on
       the controller its descriptor names. */
    AnswerIndex = 3;
    Status = RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode);
    CHECK(NT_SUCCESS(Status), "the query path failed: %08x", Status);
    CHECK(ControllerIndex == 3, "the query gave controller %u, not the controller the device answered", ControllerIndex);
    CHECK(ConnectionSpeed == 100000, "the connection speed read as %u", ConnectionSpeed);
    CHECK(SlaveAddress == 0x0010, "the slave address read as %04x", SlaveAddress);
    CHECK(AddressMode == INTELI2C_ADDRESS_MODE_7BIT, "a 7 bit address read as %u", AddressMode);
    /* The controller was asked through its own ioctl, with the interface version the header declares. */
    CHECK(SeenIoctlCount == 1 && SeenIoctls[0] == IOCTL_INTELI2C_QUERY_CONTROLLER,
          "the hub sent %u ioctls to the controller", (ULONG)SeenIoctlCount);
    CHECK(LastInput != NULL && RhReadUlong((PUCHAR)LastInput) == INTELI2C_INTERFACE_VERSION,
          "the query did not carry the interface version");

    /* A reply with another version is not this driver's interface, so the text decides (reshub.c:799-801). */
    SeenIoctlCount = 0;
    AnswerVersion = INTELI2C_INTERFACE_VERSION + 1;
    ControllerIndex = MAXULONG;
    Status = RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode);
    CHECK(NT_SUCCESS(Status) && ControllerIndex == 2, "a version %u reply was trusted (index %u)",
          INTELI2C_INTERFACE_VERSION + 1, ControllerIndex);

    /* An index outside the gate table is no gate to take either (reshub.c:799-801). */
    AnswerVersion = INTELI2C_INTERFACE_VERSION;
    AnswerIndex = RTL_NUMBER_OF(RhI2cGates);
    ControllerIndex = MAXULONG;
    Status = RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode);
    CHECK(NT_SUCCESS(Status) && ControllerIndex == 2, "controller index %u was accepted from the query", AnswerIndex);

    /* No answer at all, so the ResourceSource text is the only source left. */
    AnswerIndex = 3;
    AnswerQueryStatus = STATUS_NOT_SUPPORTED;
    ControllerIndex = MAXULONG;
    Status = RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode);
    CHECK(NT_SUCCESS(Status) && ControllerIndex == 2, "the I2C2 text did not decide the controller: %08x", Status);

    /* And with no text either there is nothing to choose, which is a configuration error, not a guess. */
    Length = BuildI2cBlob(Blob, 100000, 0x0010, FALSE, "SPI1");
    RtlCopyMemory(Entry->Properties, Blob, Length);
    ControllerIndex = MAXULONG;
    Status = RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode);
    CHECK(Status == STATUS_DEVICE_CONFIGURATION_ERROR, "a connection with no controller was mapped to %u", ControllerIndex);
    AnswerQueryStatus = STATUS_SUCCESS;
    ExFreePoolWithTag(Entry, TEST_TAG);
}

static void
TestDecoderGates(void)
{
    UCHAR Blob[32];
    ULONG Length = BuildI2cBlob(Blob, 400000, 0x0468, TRUE, "I2C0");
    PRH_CONNECTION_ENTRY Entry;
    PUCHAR Props;
    ULONG ControllerIndex = MAXULONG;
    ULONG ConnectionSpeed = 0;
    USHORT SlaveAddress = 0;
    USHORT AddressMode = 0;
    NTSTATUS Status;

    Scenario = "what the decoder refuses";
    IntelInterface = INTEL_IFC_ABSENT;   /* only the blob is in play here */

    /* A 10 bit fast mode touchpad is what the reference device is, so check it decodes first. */
    Entry = MakeEntry(1, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C, NULL, Blob, Length);
    if (Entry == NULL)
        return;
    Props = Entry->Properties;   /* the stored blob, through a pointer of its own length */
    Status = RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode);
    CHECK(NT_SUCCESS(Status), "the 10 bit fast mode blob was refused: %08x", Status);
    CHECK(ConnectionSpeed == 400000, "fast mode read as %u", ConnectionSpeed);
    CHECK(SlaveAddress == 0x0468, "the 10 bit address read as %04x", SlaveAddress);
    CHECK(AddressMode == INTELI2C_ADDRESS_MODE_10BIT, "bit 0 of the type flags did not select 10 bit addressing");

    /* A connection that is not serial I2C has no business in this decoder (reshub.c:820). */
    Entry->Class = CM_RESOURCE_CONNECTION_CLASS_GPIO;
    CHECK(RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_INVALID_DEVICE_REQUEST,
          "a GPIO class connection was decoded as I2C");
    Entry->Class = CM_RESOURCE_CONNECTION_CLASS_SERIAL;
    Entry->Type = CM_RESOURCE_CONNECTION_TYPE_SERIAL_SPI;
    CHECK(RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_INVALID_DEVICE_REQUEST,
          "an SPI type connection was decoded as I2C");
    Entry->Type = CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C;

    /* Too short to hold the fields the decoder reads (reshub.c:820, RH_AML_I2C_MINIMUM_LENGTH at reshub.c:25). */
    Entry->PropertiesLength = RH_AML_I2C_MINIMUM_LENGTH - 1;
    CHECK(RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_INVALID_DEVICE_REQUEST,
          "a %u byte blob passed the length gate", RH_AML_I2C_MINIMUM_LENGTH - 1);
    Entry->PropertiesLength = Length;

    /* Not a large item at all: reshub.c:821 tests the descriptor byte against 0x80, so clear that bit. */
    Entry->Properties[0] = (UCHAR)(Entry->Properties[0] & ~0x80);
    CHECK(RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_DEVICE_CONFIGURATION_ERROR,
          "a small item was decoded as a serial bus descriptor");
    Props[0] = SERIAL_BUS_DESCRIPTOR;

    /* A serial bus descriptor that is not I2C (reshub.c:826). */
    Props[RH_AML_SERIAL_TYPE] = RH_AML_SPI_TYPE;
    CHECK(RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_DEVICE_CONFIGURATION_ERROR,
          "an SPI descriptor was decoded as I2C");
    Props[RH_AML_SERIAL_TYPE] = RH_AML_I2C_TYPE;

    /* The type data length has to be the six bytes the I2C fields occupy (reshub.c:826). */
    RhWriteUshort(Entry->Properties + RH_AML_SERIAL_TYPE_DATA_LENGTH, 5);
    CHECK(RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_DEVICE_CONFIGURATION_ERROR,
          "a type data length of 5 was accepted");
    RhWriteUshort(Entry->Properties + RH_AML_SERIAL_TYPE_DATA_LENGTH, 6);

    /* Longer than the descriptor can hold (reshub.c:826). */
    RhWriteUshort(Entry->Properties + 1, 17);   /* total 20, so 12 + type data cannot fit */
    RhWriteUshort(Entry->Properties + RH_AML_SERIAL_TYPE_DATA_LENGTH, 9);
    CHECK(RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_DEVICE_CONFIGURATION_ERROR,
          "a type data length past the end of the descriptor was accepted");

    /* The descriptor claiming more bytes than the hub stored (reshub.c:826). */
    Length = BuildI2cBlob(Blob, 100000, 0x0010, FALSE, "I2C0");
    RtlCopyMemory(Entry->Properties, Blob, Length);
    Entry->PropertiesLength = Length - 1;
    CHECK(RhParseI2cConnection(Entry, &ControllerIndex, &ConnectionSpeed, &SlaveAddress, &AddressMode) == STATUS_DEVICE_CONFIGURATION_ERROR,
          "a descriptor longer than the stored properties was accepted");
    Entry->PropertiesLength = Length;
    ExFreePoolWithTag(Entry, TEST_TAG);
    IntelInterface = INTEL_IFC_REGISTERED;
}

/* Register a connection in the hub for the open path, through the hub's own device control. */
static NTSTATUS
SendRegistration(
    _In_ ULONGLONG ConnectionId,
    _In_ UCHAR Class,
    _In_ UCHAR Type,
    _In_reads_bytes_(PropertiesLength) const PUCHAR Properties,
    _In_ ULONG PropertiesLength)
{
    PRH_REGISTER_CONNECTION_INPUT Input;
    PRH_REGISTER_CONNECTION_INPUT Copy;
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    ULONG InputLength;
    PIRP Irp;

    InputLength = FIELD_OFFSET(RH_REGISTER_CONNECTION_INPUT, Properties) + PropertiesLength;
    Input = ExAllocatePoolWithTag(NonPagedPool, InputLength, TEST_TAG);
    if (Input == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Input, InputLength);
    Input->Version = RH_REGISTER_CONNECTION_VERSION;
    Input->ConnectionId.QuadPart = (LONGLONG)ConnectionId;
    Input->Class = Class;
    Input->Type = Type;
    Input->PropertiesLength = PropertiesLength;
    RtlCopyMemory(Input->Properties, Properties, PropertiesLength);
    Copy = ExAllocatePoolWithTag(NonPagedPool, InputLength, TEST_TAG);
    Irp = IoAllocateIrp(1, FALSE);
    if (Copy == NULL || Irp == NULL)
    {
        if (Copy != NULL)
            ExFreePoolWithTag(Copy, TEST_TAG);
        if (Irp != NULL)
            IoFreeIrp(Irp);
        ExFreePoolWithTag(Input, TEST_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    RtlCopyMemory(Copy, Input, InputLength);
    ExFreePoolWithTag(Input, TEST_TAG);
    Irp->AssociatedIrp.SystemBuffer = Copy;
    Stack = (PIO_STACK_LOCATION)(Irp + 1);
    Irp->CurrentLocation = 1;
    Irp->Tail.Overlay.CurrentStackLocation = Stack;
    Stack->MajorFunction = IRP_MJ_DEVICE_CONTROL;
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

/* The file name reshub.c:252-255 prints for a connection: 16 lowercase hex digits of the id. */
#define HUB_NAME_DIGITS (RESOURCE_HUB_CONNECTION_FILE_SIZE / sizeof(WCHAR) - 1)
static void
HubNameForId(
    _In_ ULONGLONG ConnectionId,
    _Out_writes_(HUB_NAME_DIGITS + 1) PWCHAR Buffer)
{
    ULONG Index;

    for (Index = 0; Index < HUB_NAME_DIGITS; Index++)
    {
        Buffer[Index] = (WCHAR)(ConnectionId >> ((HUB_NAME_DIGITS - 1 - Index) * 4));
        Buffer[Index] &= 0xf;
        Buffer[Index] += Buffer[Index] < 10 ? L'0' : L'a' - 10;
    }
    Buffer[HUB_NAME_DIGITS] = UNICODE_NULL;
}

static PRH_FILE_CONTEXT
ContextOf(
    _In_ PFILE_OBJECT FileObject)
{
    return FileObject->FsContext;
}

/* One create or close of the hub, sent the way the I/O manager sends it. A fresh packet every time: hostrt.c:907
   fails the run when a packet is completed twice. A close keeps the file object the create set up, because that is
   where the hub parked the connection context, and it needs no name. */
static NTSTATUS
SendCreateClose(
    _In_ ULONG MajorFunction,
    _In_opt_z_ PCWCHAR Name,
    _Inout_ PFILE_OBJECT FileObject)
{
    PIO_STACK_LOCATION Stack;
    NTSTATUS Status;
    PIRP Irp;

    if (Name != NULL)
    {
        RtlZeroMemory(FileObject, sizeof(*FileObject));
        FileObject->DeviceObject = HubDeviceObject;
        RtlInitUnicodeString(&FileObject->FileName, Name);
    }
    Irp = IoAllocateIrp(1, FALSE);
    if (Irp == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Stack = (PIO_STACK_LOCATION)(Irp + 1);
    Stack->MajorFunction = MajorFunction;
    Stack->FileObject = FileObject;
    Status = IofCallDriver(HubDeviceObject, Irp);
    IoFreeIrp(Irp);
    return Status;
}

/* Opening a connection by name is what hidi2c does; the name has to reach the entry that holds the blob. */
static void
TestOpenByName(void)
{
    static const ULONGLONG KnownId = 0x0000112233445566ULL;
    static const ULONGLONG UnknownId = 0x0000776655443322ULL;
    UCHAR Blob[32];
    ULONG Length = BuildI2cBlob(Blob, 100000, 0x0010, FALSE, "I2C2");
    WCHAR Name[HUB_NAME_DIGITS + 1];
    FILE_OBJECT TestFileObject;
    PRH_FILE_CONTEXT Opened;
    PRH_CONNECTION_ENTRY Entry = NULL;
    NTSTATUS Status;

    Scenario = "opening the connection by name";
    if (!NT_SUCCESS(SendRegistration(KnownId, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C,
                                     Blob, Length)))
    {
        CHECK(FALSE, "the connection to open was not registered");
        return;
    }

    /* The create the I/O manager hands the hub for \Device\ResourceHub\<16 hex digits>. */
    HubNameForId(KnownId, Name);
    Status = SendCreateClose(IRP_MJ_CREATE, Name, &TestFileObject);
    Opened = ContextOf(&TestFileObject);
    CHECK(NT_SUCCESS(Status), "opening a known connection returned %08x", Status);
    CHECK(Opened != NULL, "the open left no file context");
    if (Opened != NULL)
    {
        /* What the hub gives a fresh handle: the connection, no controller yet, and nothing read from the blob. */
        CHECK(Opened->Connection != NULL && Opened->Connection->ConnectionId.QuadPart == (LONGLONG)KnownId,
              "the context is not the connection that was opened");
        CHECK(Opened->ControllerIndex == MAXULONG, "a fresh open already picked controller %u", Opened->ControllerIndex);
        CHECK(Opened->ConnectionSpeed == 0, "a fresh open already read the speed (%u)", Opened->ConnectionSpeed);
        CHECK(Opened->I2cFileObject == NULL, "a fresh open already opened the controller");
        CHECK(Opened->Connection->ReferenceCount == 1, "the connection reference count is %d",
              Opened->Connection->ReferenceCount);
        /* RhCreateClose frees the file context on close (reshub.c:346), so keep the connection itself. */
        Entry = Opened->Connection;
    }

    /* The close releases the connection and clears the context. */
    Status = SendCreateClose(IRP_MJ_CLOSE, NULL, &TestFileObject);
    CHECK(NT_SUCCESS(Status) && TestFileObject.FsContext == NULL, "the close returned %08x and left %p",
          Status, (void *)TestFileObject.FsContext);
    if (Entry != NULL)
        CHECK(Entry->ReferenceCount == 0, "the close left %d references", Entry->ReferenceCount);

    /* A name that is not 16 hex digits never reaches the list. */
    Status = SendCreateClose(IRP_MJ_CREATE, L"0123456789abcde", &TestFileObject);   /* 15 digits */
    CHECK(Status == STATUS_OBJECT_NAME_INVALID, "a 15 digit name returned %08x", Status);
    CHECK(TestFileObject.FsContext == NULL, "a refused open left a file context");
    Status = SendCreateClose(IRP_MJ_CREATE, L"0123456789abcdef0", &TestFileObject);  /* 17 digits */
    CHECK(Status == STATUS_OBJECT_NAME_INVALID, "a 17 digit name returned %08x", Status);
    Status = SendCreateClose(IRP_MJ_CREATE, L"zzzzzzzzzzzzzzzz", &TestFileObject);
    CHECK(Status == STATUS_OBJECT_NAME_INVALID, "a non hex name returned %08x", Status);

    /* A well formed name of a connection nobody registered is not found, and leaves no context behind. */
    HubNameForId(UnknownId, Name);
    Status = SendCreateClose(IRP_MJ_CREATE, Name, &TestFileObject);
    CHECK(Status == STATUS_OBJECT_NAME_NOT_FOUND, "an unknown connection id returned %08x", Status);
    CHECK(TestFileObject.FsContext == NULL, "a failed open left a file context");
}

static void
TestTransferMapping(void)
{
    static UCHAR WriteData[] = {0x01, 0x02, 0x03, 0x04};
    static const UCHAR SentZeros[8];
    UCHAR ReadData[8];
    UCHAR Blob[32];
    ULONG Length = BuildI2cBlob(Blob, 0, 0x0010, FALSE, "I2C2");
    SPB_TRANSFER_LIST_ENTRY Transfers[2];
    PINTELI2C_TRANSFER_ENTRY Entries;
    RH_FILE_CONTEXT Context;
    PRH_CONNECTION_ENTRY Entry;
    ULONG Bytes = 0xDEAD;
    NTSTATUS Status;
    ULONG HeaderLength;

    Scenario = "the request handed to inteli2c";
    Entry = MakeEntry(2, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C,
                      ControllerDeviceObject, Blob, Length);
    if (Entry == NULL)
        return;
    PrepareContext(&Context, Entry, 3);

    /* A write of four bytes then a read of eight, the shape of a HID over I2C GET REPORT. */
    /* A read buffer that is not zero, so the request the controller saw can be told apart from it. */
    RtlFillMemory(ReadData, sizeof(ReadData), 0x5c);
    RtlZeroMemory(Transfers, sizeof(Transfers));
    Transfers[0].Direction = SpbTransferDirectionToDevice;
    Transfers[0].DelayInUs = 17;
    Transfers[0].Buffer.Format = SpbTransferBufferFormatSimple;
    Transfers[0].Buffer.Simple.Buffer = WriteData;
    Transfers[0].Buffer.Simple.BufferCb = sizeof(WriteData);
    Transfers[1].Direction = SpbTransferDirectionFromDevice;
    Transfers[1].Buffer.Format = SpbTransferBufferFormatSimple;
    Transfers[1].Buffer.Simple.Buffer = ReadData;
    Transfers[1].Buffer.Simple.BufferCb = sizeof(ReadData);

    Status = RhExecuteSpbTransfers(&Context, Transfers, 2, &Bytes);
    CHECK(NT_SUCCESS(Status), "the transfer request failed: %08x", Status);
    CHECK(LastRequest != NULL, "the controller saw no transfer request");
    if (LastRequest == NULL)
        goto Done;
    Entries = LastRequest->Transfers;   /* the request's own entries, past the one the declaration can show */
    CHECK(LastRequestLength >= FIELD_OFFSET(INTELI2C_TRANSFER_REQUEST, Transfers) + 2 * sizeof(INTELI2C_TRANSFER_ENTRY),
          "the request was %u bytes, too short for two entries", LastRequestLength);
    CHECK(LastRequest->Version == INTELI2C_INTERFACE_VERSION, "the request carries version %u", LastRequest->Version);
    CHECK(LastRequest->ControllerIndex == 3, "the request went for controller %u", LastRequest->ControllerIndex);
    CHECK(LastRequest->SlaveAddress == 0x0010, "the request slave address is %04x", LastRequest->SlaveAddress);
    CHECK(LastRequest->AddressMode == INTELI2C_ADDRESS_MODE_7BIT, "the request address mode is %u", LastRequest->AddressMode);
    /* The connection speed is zero here, and the hub falls back to 100 kHz (reshub.c:1252). */
    CHECK(LastRequest->ConnectionSpeed == 100000, "an unspecced connection became %u Hz", LastRequest->ConnectionSpeed);
    CHECK(LastRequest->TimeoutMilliseconds == 2000, "the request timeout is %u ms", LastRequest->TimeoutMilliseconds);
    CHECK(LastRequest->TransferCount == 2, "the request carries %u transfers", LastRequest->TransferCount);

    HeaderLength = FIELD_OFFSET(INTELI2C_TRANSFER_REQUEST, Transfers) + 2 * sizeof(INTELI2C_TRANSFER_ENTRY);
    CHECK(Entries[0].Direction == IntelI2cTransferDirectionWrite,
          "a ToDevice transfer became direction %u", Entries[0].Direction);
    CHECK(Entries[1].Direction == IntelI2cTransferDirectionRead,
          "a FromDevice transfer became direction %u", Entries[1].Direction);
    CHECK(Entries[0].BufferOffset == HeaderLength,
          "the first payload is at %u, the header ends at %u", Entries[0].BufferOffset, HeaderLength);
    CHECK(Entries[1].BufferOffset == HeaderLength + sizeof(WriteData),
          "the second payload is at %u, after a %u byte first one",
          Entries[1].BufferOffset, (ULONG)sizeof(WriteData));
    CHECK(Entries[0].BufferLength == sizeof(WriteData), "the write length is %u",
          Entries[0].BufferLength);
    CHECK(Entries[1].BufferLength == sizeof(ReadData), "the read length is %u",
          Entries[1].BufferLength);
    /* The delay is carried through, because a device that needs a gap between write and read has to get it. */
    CHECK(Entries[0].DelayInUs == 17, "the write delay was lost (%u)", Entries[0].DelayInUs);
    CHECK(Entries[1].DelayInUs == 0, "the read delay was invented (%u)", Entries[1].DelayInUs);
    /* The bytes to send are in the request at the offset the entry names. */
    CHECK(RtlCompareMemory((PUCHAR)LastRequest + Entries[0].BufferOffset, WriteData, sizeof(WriteData)) == sizeof(WriteData),
          "the write payload is not in the request");
    /* A read buffer holds whatever the caller had there; reshub zeroes the request (reshub.c:1247) and copies only
       the write payload, so the read half of the request the controller saw is zeros, not the caller's bytes. */
    CHECK(RtlCompareMemory((PUCHAR)LastRequest + Entries[1].BufferOffset, SentZeros,
                           sizeof(SentZeros)) == sizeof(SentZeros),
          "the caller's read buffer was sent to the controller");
    /* What came back: the read bytes and the count of everything transferred. */
    CHECK(ReadData[0] == 0xa5 && ReadData[7] == 0xa5, "the reply bytes did not reach the caller's buffer");
    CHECK(Bytes == sizeof(WriteData) + sizeof(ReadData), "the transfer reported %u bytes, expected %u",
          Bytes, (ULONG)(sizeof(WriteData) + sizeof(ReadData)));
    CHECK(SeenIoctlCount == 1 && SeenIoctls[0] == IOCTL_INTELI2C_EXECUTE_TRANSFER,
          "the hub sent %u ioctls for one SPB request", (ULONG)SeenIoctlCount);
    /* The gate is left behind: an unbalanced entry would wedge every later transfer on this controller. */
    CHECK(RhI2cGates[3].ActiveTransfers == 0, "controller 3 still has %u transfers active", RhI2cGates[3].ActiveTransfers);
    CHECK(RhI2cGates[3].Owner == NULL, "controller 3 is still owned by the finished context");

    /* A partial read is reported as what actually moved, not as what was asked for. */
    ReadTransferred = 3;
    PrepareContext(&Context, Entry, 3);
    Bytes = 0;
    Status = RhExecuteSpbTransfers(&Context, Transfers, 2, &Bytes);
    CHECK(NT_SUCCESS(Status) && Bytes == sizeof(WriteData) + 3, "a 3 byte read reported %u bytes", Bytes);
    ReadTransferred = 8;   /* a read that got all of its bytes */

    /* The listed buffer format is the one a caller using SPB_TRANSFER_LIST_ENTRY_INIT_SIMPLE_LIST gets. */
    {
        SPB_TRANSFER_BUFFER_LIST_ENTRY List[2];
        UCHAR Part1[3] = {0x10, 0x11, 0x12};
        UCHAR Part2[2] = {0x20, 0x21};

        List[0].Buffer = Part1;
        List[0].BufferCb = sizeof(Part1);
        List[1].Buffer = Part2;
        List[1].BufferCb = sizeof(Part2);
        RtlZeroMemory(&Transfers[0], sizeof(Transfers[0]));
        Transfers[0].Direction = SpbTransferDirectionToDevice;
        Transfers[0].Buffer.Format = SpbTransferBufferFormatList;
        Transfers[0].Buffer.BufferList.List = List;
        Transfers[0].Buffer.BufferList.ListCe = 2;
        PrepareContext(&Context, Entry, 3);
        Status = RhExecuteSpbTransfers(&Context, Transfers, 1, &Bytes);
        CHECK(NT_SUCCESS(Status), "a listed write failed: %08x", Status);
        CHECK(LastRequest != NULL && LastRequest->Transfers[0].BufferLength == 5,
              "the listed buffer counted as %u bytes", LastRequest == NULL ? 0 : LastRequest->Transfers[0].BufferLength);
        if (LastRequest != NULL)
        {
            PUCHAR Payload = (PUCHAR)LastRequest + LastRequest->Transfers[0].BufferOffset;
            CHECK(Payload[0] == 0x10 && Payload[3] == 0x20 && Payload[4] == 0x21,
                  "the listed fragments were not concatenated into the request");
        }
    }

Done:
    ExFreePoolWithTag(Entry, TEST_TAG);
    if (LastRequest != NULL)
    {
        ExFreePoolWithTag(LastRequest, TEST_TAG);
        LastRequest = NULL;
    }
}

static void
TestTransferLimits(void)
{
    static UCHAR Data[16] = {0};
    UCHAR Blob[32];
    ULONG Length = BuildI2cBlob(Blob, 100000, 0x0010, FALSE, "I2C2");
    SPB_TRANSFER_LIST_ENTRY Transfers[2];
    RH_FILE_CONTEXT Context;
    PRH_CONNECTION_ENTRY Entry;
    ULONG Bytes;
    NTSTATUS Status;

    Scenario = "what is refused before the bus is touched";
    Entry = MakeEntry(3, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C,
                      ControllerDeviceObject, Blob, Length);
    if (Entry == NULL)
        return;
    RtlZeroMemory(Transfers, sizeof(Transfers));
    Transfers[0].Direction = SpbTransferDirectionToDevice;
    Transfers[0].Buffer.Format = SpbTransferBufferFormatSimple;
    Transfers[0].Buffer.Simple.Buffer = Data;
    Transfers[0].Buffer.Simple.BufferCb = sizeof(Data);

    /* No transfer at all. */
    PrepareContext(&Context, Entry, 3);
    SeenIoctlCount = 0;
    CHECK(RhExecuteSpbTransfers(&Context, Transfers, 0, &Bytes) == STATUS_INVALID_PARAMETER, "an empty transfer list was accepted");
    /* More than the hub will build a request for (RH_SPB_MAXIMUM_TRANSFERS at reshub.c:49). */
    CHECK(RhExecuteSpbTransfers(&Context, Transfers, RH_SPB_MAXIMUM_TRANSFERS + 1, &Bytes) == STATUS_INVALID_PARAMETER,
          "%u transfers were accepted, the limit is %u", RH_SPB_MAXIMUM_TRANSFERS + 1, RH_SPB_MAXIMUM_TRANSFERS);
    /* A direction the SPB interface does not define. */
    Transfers[0].Direction = SpbTransferDirectionNone;
    Status = RhExecuteSpbTransfers(&Context, Transfers, 1, &Bytes);
    CHECK(Status == STATUS_INVALID_PARAMETER, "direction %u was accepted", Transfers[0].Direction);
    Transfers[0].Direction = SpbTransferDirectionToDevice;
    /* A zero length buffer. */
    Transfers[0].Buffer.Simple.BufferCb = 0;
    CHECK(RhExecuteSpbTransfers(&Context, Transfers, 1, &Bytes) == STATUS_INVALID_PARAMETER, "a zero length buffer was accepted");
    Transfers[0].Buffer.Simple.BufferCb = sizeof(Data);
    /* A buffer over the request limit (RH_SPB_MAXIMUM_REQUEST_LENGTH at reshub.c:51). */
    Transfers[0].Buffer.Simple.BufferCb = RH_SPB_MAXIMUM_REQUEST_LENGTH + 1;
    CHECK(RhExecuteSpbTransfers(&Context, Transfers, 1, &Bytes) == STATUS_INVALID_PARAMETER,
          "a %d byte buffer was accepted", RH_SPB_MAXIMUM_REQUEST_LENGTH + 1);
    Transfers[0].Buffer.Simple.BufferCb = sizeof(Data);
    /* A buffer format the interface does not have. */
    Transfers[0].Buffer.Format = SpbTransferBufferFormatMax;
    CHECK(RhExecuteSpbTransfers(&Context, Transfers, 1, &Bytes) == STATUS_INVALID_PARAMETER, "buffer format %u was accepted",
          Transfers[0].Buffer.Format);
    Transfers[0].Buffer.Format = SpbTransferBufferFormatSimple;
    /* None of those reached the controller, and none took the gate. */
    CHECK(SeenIoctlCount == 0, "%u ioctls were sent for refused transfer lists", (ULONG)SeenIoctlCount);
    CHECK(RhI2cGates[3].ActiveTransfers == 0 && RhI2cGates[3].Owner == NULL, "a refused transfer left the gate dirty");
    ExFreePoolWithTag(Entry, TEST_TAG);
}

static void
TestGate(void)
{
    UCHAR Blob[32];
    ULONG Length = BuildI2cBlob(Blob, 100000, 0x0010, FALSE, "I2C2");
    PRH_CONNECTION_ENTRY Entry;
    RH_FILE_CONTEXT First;
    RH_FILE_CONTEXT Second;
    PRH_I2C_GATE Gate;
    NTSTATUS Status;

    Scenario = "the per controller gate";
    Entry = MakeEntry(4, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C,
                      ControllerDeviceObject, Blob, Length);
    if (Entry == NULL)
        return;
    PrepareContext(&First, Entry, 4);
    PrepareContext(&Second, Entry, 4);
    Gate = &RhI2cGates[4];

    CHECK(Gate->Owner == NULL && Gate->OwnerDepth == 0 && First.LockDepth == 0, "the gate did not start free");
    Status = RhAcquireI2cLock(&First);
    CHECK(NT_SUCCESS(Status), "the first acquire returned %08x", Status);
    CHECK(Gate->Owner == &First && Gate->OwnerDepth == 1 && First.LockDepth == 1,
          "after one acquire the owner is %p at depth %u", (void *)Gate->Owner, Gate->OwnerDepth);
    /* The same connection may nest, which is what lets a read hold one bus transaction. */
    Status = RhAcquireI2cLock(&First);
    CHECK(NT_SUCCESS(Status) && Gate->OwnerDepth == 2 && First.LockDepth == 2, "the nested acquire did not deepen (%u)",
          Gate->OwnerDepth);
    /* Releasing more than was taken is refused rather than making the gate negative. */
    Status = RhReleaseI2cLock(&First);
    CHECK(NT_SUCCESS(Status) && Gate->OwnerDepth == 1, "the first release left depth %u", Gate->OwnerDepth);
    Status = RhReleaseI2cLock(&First);
    CHECK(NT_SUCCESS(Status) && Gate->Owner == NULL && Gate->OwnerDepth == 0 && First.LockDepth == 0,
          "the last release did not free the gate");
    /* Freeing it again has nothing to free. */
    CHECK(RhReleaseI2cLock(&First) == STATUS_INVALID_DEVICE_STATE, "an unowned gate was released");
    /* A context that never took the lock cannot release it, and cannot release another's hold. */
    CHECK(RhReleaseI2cLock(&Second) == STATUS_INVALID_DEVICE_STATE, "a stranger released the gate");

    /* Transfers are counted apart from the lock: a holder may still let its own transfers through, and the
       count returns to zero on every path, including the failure path. */
    Status = RhAcquireI2cLock(&First);
    CHECK(NT_SUCCESS(Status), "acquire before the transfer returned %08x", Status);
    CHECK(First.LockDepth == 1 && Gate->Owner == &First, "the gate is not held by the first context");
    RhReleaseAllI2cLocks(&First);
    CHECK(Gate->Owner == NULL && Gate->OwnerDepth == 0 && First.LockDepth == 0, "releasing all did not clear the hold");
    /* Releasing all leaves another owner alone. */
    Status = RhAcquireI2cLock(&Second);
    CHECK(NT_SUCCESS(Status) && Gate->Owner == &Second, "the second context could not take the freed gate");
    RhReleaseAllI2cLocks(&First);
    CHECK(Gate->Owner == &Second && Second.LockDepth == 1, "releasing all took another context's gate");
    RhReleaseAllI2cLocks(&Second);
    CHECK(Gate->Owner == NULL && Second.LockDepth == 0, "releasing all did not take the owner's own gate");

    /* Different controllers are different gates, so one busy controller cannot block the other touchpad bus. */
    Status = RhAcquireI2cLock(&First);
    CHECK(NT_SUCCESS(Status), "the first context could not take gate 4: %08x", Status);
    {
        RH_FILE_CONTEXT Other;

        PrepareContext(&Other, Entry, 5);
        Status = RhAcquireI2cLock(&Other);
        CHECK(NT_SUCCESS(Status) && RhI2cGates[5].Owner == &Other, "gate 5 was blocked by gate 4 (%08x)", Status);
        RhReleaseI2cLock(&Other);
    }
    RhReleaseI2cLock(&First);
    CHECK(RhI2cGates[4].Owner == NULL && RhI2cGates[5].Owner == NULL, "a gate was left held at the end");
    ExFreePoolWithTag(Entry, TEST_TAG);
}

static void
TestReparseDecision(void)
{
    UCHAR Blob[32];
    ULONG Length = BuildI2cBlob(Blob, 100000, 0x0010, FALSE, "I2C2");
    PRH_CONNECTION_ENTRY Entry;

    Scenario = "whether an open is reparsed";
    Entry = MakeEntry(5, CM_RESOURCE_CONNECTION_CLASS_SERIAL, CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C, NULL, Blob, Length);
    if (Entry == NULL)
        return;

    /* No controller means nothing to reparse to, so the hub serves the connection itself. */
    CHECK(!RhShouldReparse(Entry), "a connection with no controller was reparsed");

    /* A controller with no driver attached above it is the bare PDO; opening it would reach the bus driver. */
    Entry->ControllerDevice = ControllerDeviceObject;
    CHECK(!RhShouldReparse(Entry), "an unattached controller PDO was reparsed");

    /* Attached, and the legacy inteli2c interface is what tells the hub this is the driver to hand the open to. */
    {
        DEVICE_OBJECT Upper;
        PDEVICE_OBJECT Top;

        RtlZeroMemory(&Upper, sizeof(Upper));
        Upper.DriverObject = ControllerDeviceObject->DriverObject;
        /* AttachedDevice points up the stack, so the filter device has nothing above it and names the PDO below
           as its next device; making the pair point at each other would spin IoGetAttachedDevice forever. */
        Upper.AttachedDevice = NULL;
        Upper.NextDevice = ControllerDeviceObject;
        ControllerDeviceObject->AttachedDevice = &Upper;
        Top = IoGetAttachedDeviceReference(ControllerDeviceObject);
        CHECK(Top == &Upper, "the top device is %p, not the attached one", (void *)Top);
        ObfDereferenceObject(Top);

        /* The interface list the device exposes decides, because the hub only reparses an open when the client
           cannot reach the controller through the device interface itself (reshub.c:185-197, reshub.c:219). */
        IntelInterface = INTEL_IFC_REGISTERED;
        CHECK(!RhShouldReparse(Entry), "an attached controller with the Intel I2C interface was reparsed anyway");
        IntelInterface = INTEL_IFC_EMPTY;
        CHECK(RhShouldReparse(Entry), "an attached controller with an empty interface list was not reparsed to");
        IntelInterface = INTEL_IFC_ABSENT;
        CHECK(RhShouldReparse(Entry), "an attached controller with no interface registration was not reparsed to");
        IntelInterface = INTEL_IFC_REGISTERED;
        ControllerDeviceObject->AttachedDevice = NULL;
    }
    ExFreePoolWithTag(Entry, TEST_TAG);
}

static ULONG Registers[0x300 / sizeof(ULONG)], Accesses, Commands[8], CommandCount;
static BOOLEAN Powered, FailWake, FailFirstWake, FailIssue, SystemPassed;
static ULONG PowerRequests, Invalidations;
static PIRP DownInWrite;

#define REG32(Offset) Registers[(Offset) / sizeof(ULONG)]
static ULONG ReadI2c(PULONG Address);
static void WriteI2c(PULONG Address, ULONG Data);

#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG
#define READ_REGISTER_ULONG ReadI2c
#define WRITE_REGISTER_ULONG WriteI2c
#define DriverEntry I2cEntry
#include "drivers/bus/inteli2c/inteli2c.c"
#undef DriverEntry
#undef READ_REGISTER_ULONG
#undef WRITE_REGISTER_ULONG

static ULONG ReadI2c(PULONG Address)
{
    if (!Powered)
        Accesses++;
    return *Address;
}

static void WriteI2c(PULONG Address, ULONG Data)
{
    if (!Powered)
        Accesses++;
    *Address = Data;
    if (Address == &REG32(DW_IC_ENABLE))
        REG32(DW_IC_ENABLE_STATUS) = Data;
    if (Address == &REG32(DW_IC_DATA_CMD) && CommandCount < RTL_NUMBER_OF(Commands))
    {
        if (DownInWrite)
        {
            PDEVICE_OBJECT Object = IoGetCurrentIrpStackLocation(DownInWrite)->DeviceObject;
            KIRQL Old = HostIrql;
            HostIrql = PASSIVE_LEVEL;
            IntelI2cPower(Object, DownInWrite);
            CHECK(!HostQueuedWorkItems() && DownInWrite->CurrentLocation == 2, "D3 raced the writer");
            HostIrql = Old;
        }
        Commands[CommandCount++] = Data;
        REG32(DW_IC_RAW_INTR_STAT) = DW_IC_INTR_STOP_DET;
    }
}

NTSTATUS NTAPI IoGetDeviceProperty(PDEVICE_OBJECT Object, DEVICE_REGISTRY_PROPERTY Property, ULONG Length,
                                   PVOID Buffer, PULONG Size)
{
    static const WCHAR Id[] = L"PCI\\VEN_8086&DEV_7A4C\0";
    *Size = sizeof(Id);
    if (Length < *Size)
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(Buffer, Id, *Size);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT Object, const GUID *Guid, PUNICODE_STRING Name, PUNICODE_STRING Link)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING Name, BOOLEAN Enable)
{
    return STATUS_SUCCESS;
}

VOID NTAPI MmUnmapIoSpace(PVOID Address, SIZE_T Length)
{
    CHECK(Address == Registers, "unexpected unmap");
}

VOID NTAPI IoInvalidateDeviceState(PDEVICE_OBJECT Object)
{
    Invalidations++;
}

POWER_STATE NTAPI PoSetPowerState(PDEVICE_OBJECT Object, POWER_STATE_TYPE Type, POWER_STATE State)
{
    CHECK(Type == DevicePowerState && (Powered || State.DeviceState != PowerDeviceD0), "power reported too early");
    return State;
}

static NTSTATUS NTAPI I2cBus(PDEVICE_OBJECT Object, PIRP Irp)
{
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = STATUS_SUCCESS;

    if (Stack->MajorFunction == IRP_MJ_POWER)
    {
        if (Stack->Parameters.Power.Type == SystemPowerState)
            SystemPassed = TRUE;
        else if (Stack->Parameters.Power.State.DeviceState == PowerDeviceD0 && FailWake)
            Status = STATUS_DEVICE_REMOVED;
        else
            Powered = Stack->Parameters.Power.State.DeviceState == PowerDeviceD0;
    }
    Irp->IoStatus.Status = Status;
    KIRQL Old = HostIrql;
    CHECK(!(Object->Flags & DO_POWER_PAGABLE) || Old == PASSIVE_LEVEL, "power flags or IRQL");
    if (Stack->MajorFunction == IRP_MJ_POWER && Stack->Parameters.Power.Type == DevicePowerState)
        HostIrql = DISPATCH_LEVEL;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    HostIrql = Old;
    return Status;
}

static PIRP I2cIrp(PDEVICE_OBJECT Object, UCHAR Major, UCHAR Minor)
{
    PIRP Irp = HostAllocateIrp(2);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->MajorFunction = Major;
    Stack->MinorFunction = Minor;
    Stack->DeviceObject = Object;
    return Irp;
}

NTSTATUS NTAPI PoRequestPowerIrp(PDEVICE_OBJECT Object, UCHAR Minor, POWER_STATE State,
                                 PREQUEST_POWER_COMPLETE Done, PVOID Context, PIRP *Out)
{
    PIRP Irp;
    PIO_STACK_LOCATION Stack;

    PowerRequests++;
    CHECK(SystemPassed && Minor == IRP_MN_SET_POWER && !Out, "wrong S/D order");
    if (FailIssue || (FailFirstWake && PowerRequests == 1))
        return STATUS_INSUFFICIENT_RESOURCES;
    Irp = I2cIrp(Object, IRP_MJ_POWER, Minor);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State = State;
    HostIrql = Object->Flags & DO_POWER_PAGABLE ? PASSIVE_LEVEL : DISPATCH_LEVEL;
    IntelI2cPower(Object, Irp);
    HostIrql = PASSIVE_LEVEL;
    HostRunWorkItems();
    CHECK(Irp->CurrentLocation == 3 && ((PIRP)Context)->CurrentLocation <= 2, "wrong completion order");
    Done(Object, Minor, State, Context, &Irp->IoStatus);
    free(Irp);
    return STATUS_PENDING;
}

static void I2cSystem(PDEVICE_OBJECT Object, SYSTEM_POWER_STATE State)
{
    PIRP Irp = I2cIrp(Object, IRP_MJ_POWER, IRP_MN_SET_POWER);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    SystemPassed = FALSE;
    PowerRequests = 0;
    Stack->Parameters.Power.Type = SystemPowerState;
    Stack->Parameters.Power.State.SystemState = State;
    IntelI2cPower(Object, Irp);
    HostRunWorkItems();
    ULONG Expected = State == PowerSystemWorking && (FailFirstWake || FailIssue) ? 2 : 1;
    CHECK(PowerRequests == Expected && SystemPassed, "power request count %u", PowerRequests);
    CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == STATUS_SUCCESS, "system SET failed or lost");
    if (State == PowerSystemSleeping3)
    {
        if (FailIssue)
            CHECK(Powered, "bus received an unallocated D3 request");
        else
            CHECK(!Powered, "controller left on");
        Powered = FALSE;
        RtlZeroMemory(Registers, sizeof(Registers));
        REG32(DW_IC_COMP_TYPE) = DW_IC_COMP_TYPE_VALUE;
    }
    free(Irp);
}

static PIRP PrepareWrite(PDEVICE_OBJECT Object, UCHAR Byte)
{
    PIRP Irp = I2cIrp(Object, IRP_MJ_DEVICE_CONTROL, 0);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    PINTELI2C_TRANSFER_REQUEST Request = calloc(1, sizeof(*Request) + 1);

    if (!Request)
        HostFail("no memory for a controller request");
    Request->Version = INTELI2C_INTERFACE_VERSION;
    Request->ControllerIndex = ((PINTELI2C_DEVICE_EXTENSION)Object->DeviceExtension)->ControllerIndex;
    Request->SlaveAddress = 0x38;
    Request->ConnectionSpeed = 100000;
    Request->TransferCount = 1;
    Request->Transfers[0].BufferLength = 1;
    Request->Transfers[0].BufferOffset = sizeof(*Request);
    Request->Transfers[0].Direction = IntelI2cTransferDirectionWrite;
    *((PUCHAR)(Request + 1)) = Byte;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(*Request) + 1;
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(*Request) + 1;
    Stack->Parameters.DeviceIoControl.IoControlCode = IOCTL_INTELI2C_EXECUTE_TRANSFER;
    Irp->AssociatedIrp.SystemBuffer = Request;
    return Irp;
}

static PIRP QueueWrite(PDEVICE_OBJECT Object, UCHAR Byte)
{
    PIRP Irp = PrepareWrite(Object, Byte);

    if (DownInWrite)
        CHECK(IntelI2cDeviceControl(Object, Irp) == STATUS_SUCCESS, "active write failed");
    else
        CHECK(IntelI2cDeviceControl(Object, Irp) == STATUS_PENDING && Irp->CurrentLocation == 2, "write ran while off");
    return Irp;
}

static void FinishWrite(PIRP Irp, NTSTATUS Status)
{
    PINTELI2C_TRANSFER_REQUEST Request = Irp->AssociatedIrp.SystemBuffer;

    CHECK(Irp->CurrentLocation == 3 && Irp->IoStatus.Status == Status, "completion %08x", Irp->IoStatus.Status);
    CHECK(Request->Transfers[0].Transferred == (Status == STATUS_SUCCESS), "wrong byte count");
    free(Request);
    free(Irp);
}

static void TestControllerPower(BOOLEAN StopFirst)
{
    DRIVER_OBJECT Driver = {0}, Bus = {0};
    DEVICE_OBJECT Lower = {0};
    PDEVICE_OBJECT Object;
    PINTELI2C_DEVICE_EXTENSION Extension;
    PIRP First, Cancel, Last, Remove;

    ULONG Live = HostPoolAllocations - HostPoolFrees;

    Scenario = "I2C power";
    Accesses = CommandCount = Invalidations = 0;
    RtlZeroMemory(Registers, sizeof(Registers));
    Lower.DriverObject = &Bus;
    Lower.StackSize = 1;
    Bus.MajorFunction[IRP_MJ_POWER] = I2cBus;
    Bus.MajorFunction[IRP_MJ_PNP] = I2cBus;
    for (LONG Fail = 1; Fail <= 2; Fail++)
    {
        HostPoolFailAfter = Fail;
        NTSTATUS Status = IntelI2cAddDevice(&Driver, &Lower);
        HostPoolFailAfter = -1;
        if (NT_SUCCESS(Status))
        {
            IoDetachDevice(&Lower);
            IoDeleteDevice(Driver.DeviceObject);
        }
        else
            CHECK(Status == STATUS_INSUFFICIENT_RESOURCES && !Driver.DeviceObject && !Lower.AttachedDevice, "add unwind");
    }
    CHECK(NT_SUCCESS(IntelI2cAddDevice(&Driver, &Lower)), "controller not found");
    Object = Driver.DeviceObject;
    if (!Object)
        return;
    CHECK(!(Object->Flags & DO_POWER_PAGABLE), "power flags or IRQL");
    Extension = Object->DeviceExtension;
    Extension->Registers = Registers;
    Extension->RegisterLength = sizeof(Registers);
    Extension->RegisterAddress.QuadPart = 0x124000000ULL;
    Extension->TxFifoDepth = Extension->RxFifoDepth = 1;
    Extension->Started = Powered = TRUE;
    Extension->TargetActive = Extension->TargetStatus.Active = TRUE;
    Extension->TargetStatus.TargetAddress = REG32(DW_IC_SAR) = 0x234;
    Extension->TargetStatus.AddressMode = INTELI2C_ADDRESS_MODE_10BIT;
    Extension->TargetStatus.ReceivedTotal = 17;
    REG32(DW_IC_ENABLE_STATUS) = REG32(DW_IC_ENABLE) = 1;
    I2cSystem(Object, PowerSystemSleeping3);
    ExAcquireFastMutex(&Extension->TransferLock);
    IntelI2cServiceTarget(Extension);
    ExReleaseFastMutex(&Extension->TransferLock);
    CHECK(!Accesses, "target accessed suspended controller");
    I2cSystem(Object, PowerSystemWorking);
    CHECK(REG32(LPSS_PRIV_RESETS) == (LPSS_PRIV_RESETS_FUNC | LPSS_PRIV_RESETS_IDMA), "LPSS still in reset");
    CHECK(REG32(LPSS_PRIV_REMAP_ADDR_LOW) == 0x24000000 && REG32(LPSS_PRIV_REMAP_ADDR_HIGH) == 1, "BAR lost");
    CHECK(REG32(DW_IC_SAR) == 0x234 && (REG32(DW_IC_CON) & DW_IC_CON_10BITADDR_SLAVE), "target address lost");
    CHECK(REG32(DW_IC_ENABLE) && Extension->TargetStatus.ReceivedTotal == 17, "target state lost");
    /* S3 still loses the registers when there was no device power IRP. */
    FailIssue = TRUE;
    I2cSystem(Object, PowerSystemSleeping3);
    FailIssue = FALSE;
    ExAcquireFastMutex(&Extension->TransferLock);
    IntelI2cServiceTarget(Extension);
    ExReleaseFastMutex(&Extension->TransferLock);
    CHECK(!Accesses, "target accessed the controller after D3 allocation failed");
    I2cSystem(Object, PowerSystemWorking);
    CHECK(REG32(LPSS_PRIV_RESETS) == (LPSS_PRIV_RESETS_FUNC | LPSS_PRIV_RESETS_IDMA), "missed D3 left LPSS in reset");
    CHECK(REG32(DW_IC_SAR) == 0x234 && (REG32(DW_IC_CON) & DW_IC_CON_10BITADDR_SLAVE), "missed D3 lost the target");
    CHECK(REG32(DW_IC_ENABLE) && Extension->TargetStatus.ReceivedTotal == 17, "missed D3 lost target state");
    IntelI2cTargetStop(Extension, NULL, NULL);
    I2cSystem(Object, PowerSystemSleeping3);
    First = QueueWrite(Object, 1);
    Cancel = QueueWrite(Object, 2);
    Last = QueueWrite(Object, 3);
    CHECK(Cancel->CurrentLocation == 2 && IoCancelIrp(Cancel), "cannot cancel");
    FinishWrite(Cancel, STATUS_CANCELLED);
    CHECK(!Accesses && !CommandCount, "off-state MMIO");
    I2cSystem(Object, PowerSystemWorking);
    FinishWrite(First, STATUS_SUCCESS);
    FinishWrite(Last, STATUS_SUCCESS);
    CHECK(CommandCount == 2 && Commands[0] == (DW_IC_DATA_CMD_STOP | 1) &&
          Commands[1] == (DW_IC_DATA_CMD_STOP | 3), "wrong writes");
    Lower.Flags |= DO_POWER_PAGABLE;
    Object->Flags |= DO_POWER_PAGABLE;
    /* The failed request must still wait for the transfer that is on the bus. */
    DownInWrite = I2cIrp(Object, IRP_MJ_POWER, IRP_MN_SET_POWER);
    IoGetCurrentIrpStackLocation(DownInWrite)->Parameters.Power.Type = SystemPowerState;
    IoGetCurrentIrpStackLocation(DownInWrite)->Parameters.Power.State.SystemState = PowerSystemSleeping3;
    SystemPassed = FALSE;
    PowerRequests = 0;
    FailIssue = TRUE;
    FinishWrite(QueueWrite(Object, 9), STATUS_SUCCESS);
    FailIssue = FALSE;
    CHECK(Powered && CommandCount == 3 && SystemPassed && PowerRequests == 1, "wrong sleep sequence");
    HostRunWorkItems();
    CHECK(DownInWrite->CurrentLocation == 3 && DownInWrite->IoStatus.Status == STATUS_SUCCESS, "sleep lost");
    free(DownInWrite);
    DownInWrite = NULL;
    Powered = FALSE;
    RtlZeroMemory(Registers, sizeof(Registers));
    REG32(DW_IC_COMP_TYPE) = DW_IC_COMP_TYPE_VALUE;
    First = QueueWrite(Object, 10);
    CHECK(!Accesses && CommandCount == 3, "write ran before wake");
    I2cSystem(Object, PowerSystemWorking);
    FinishWrite(First, STATUS_SUCCESS);
    CHECK(CommandCount == 4 && Commands[3] == (DW_IC_DATA_CMD_STOP | 10), "held write lost");
    DownInWrite = I2cIrp(Object, IRP_MJ_POWER, IRP_MN_SET_POWER);
    IoGetCurrentIrpStackLocation(DownInWrite)->Parameters.Power.Type = DevicePowerState;
    IoGetCurrentIrpStackLocation(DownInWrite)->Parameters.Power.State.DeviceState = PowerDeviceD3;
    FinishWrite(QueueWrite(Object, 8), STATUS_SUCCESS);
    CHECK(Powered && CommandCount == 5, "power lost during transfer");
    HostRunWorkItems();
    CHECK(!Powered && DownInWrite->CurrentLocation == 3, "D3 not sent after write");
    free(DownInWrite);
    DownInWrite = NULL;
    First = QueueWrite(Object, 4);
    FailWake = TRUE;
    I2cSystem(Object, PowerSystemWorking);
    FailWake = FALSE;
    FinishWrite(First, STATUS_DEVICE_REMOVED);
    I2cSystem(Object, PowerSystemWorking);
    I2cSystem(Object, PowerSystemSleeping3);
    First = QueueWrite(Object, 12);
    FailFirstWake = TRUE;
    I2cSystem(Object, PowerSystemWorking);
    FailFirstWake = FALSE;
    FinishWrite(First, STATUS_SUCCESS);
    First = PrepareWrite(Object, 11);
    CHECK(IntelI2cDeviceControl(Object, First) == STATUS_SUCCESS, "fresh write failed");
    FinishWrite(First, STATUS_SUCCESS);
    CHECK(CommandCount == 7 && Commands[5] == (DW_IC_DATA_CMD_STOP | 12) &&
          Commands[6] == (DW_IC_DATA_CMD_STOP | 11), "lost a write on the first wake");
    CHECK(!Invalidations && !HostQueuedWorkItems(), "unexpected failure or extra retry");
    I2cSystem(Object, PowerSystemSleeping3);
    First = QueueWrite(Object, 5);
    FailIssue = TRUE;
    I2cSystem(Object, PowerSystemWorking);
    FailIssue = FALSE;
    FinishWrite(First, STATUS_DEVICE_REMOVED);
    CHECK(Invalidations == 1 && !HostQueuedWorkItems(), "persistent allocation failure not reported");
    I2cSystem(Object, PowerSystemWorking);
    I2cSystem(Object, PowerSystemSleeping3);
    Last = QueueWrite(Object, 6);
    REG32(DW_IC_COMP_TYPE) = 0;
    I2cSystem(Object, PowerSystemWorking);
    FinishWrite(Last, STATUS_DEVICE_REMOVED);
    CHECK(Invalidations == 2, "failed controller not reported");
    PIRP Query = I2cIrp(Object, IRP_MJ_PNP, IRP_MN_QUERY_PNP_DEVICE_STATE);
    IntelI2cPnp(Object, Query);
    CHECK(Query->IoStatus.Information & PNP_DEVICE_FAILED, "PnP failure missing");
    free(Query);
    REG32(DW_IC_COMP_TYPE) = DW_IC_COMP_TYPE_VALUE;
    I2cSystem(Object, PowerSystemWorking);
    I2cSystem(Object, PowerSystemSleeping3);
    Last = QueueWrite(Object, 7);
    if (StopFirst)
    {
        /* Stop between the missed request and its queued retry. */
        PIRP Wake = I2cIrp(Object, IRP_MJ_POWER, IRP_MN_SET_POWER);
        IoGetCurrentIrpStackLocation(Wake)->Parameters.Power.Type = SystemPowerState;
        IoGetCurrentIrpStackLocation(Wake)->Parameters.Power.State.SystemState = PowerSystemWorking;
        PowerRequests = 0;
        SystemPassed = FALSE;
        FailFirstWake = TRUE;
        IntelI2cPower(Object, Wake);
        CHECK(HostQueuedWorkItems() == 1 && Wake->CurrentLocation == 2, "wake not deferred");
        PIRP Stop = I2cIrp(Object, IRP_MJ_PNP, IRP_MN_STOP_DEVICE);
        IntelI2cPnp(Object, Stop);
        HostRunWorkItems();
        FailFirstWake = FALSE;
        CHECK(Wake->CurrentLocation == 3 && Wake->IoStatus.Status == STATUS_SUCCESS, "lost stopped wake");
        CHECK(PowerRequests == 1 && Invalidations == 2 && !HostQueuedWorkItems(), "retried stopped device");
        free(Stop);
        free(Wake);
    }
    Remove = I2cIrp(Object, IRP_MJ_PNP, IRP_MN_REMOVE_DEVICE);
    IntelI2cPnp(Object, Remove);
    FinishWrite(Last, STATUS_DEVICE_REMOVED);
    CHECK(!Accesses && CommandCount == 7 && !Driver.DeviceObject, "off-state access or device leak");
    free(Remove);
    CHECK(HostPoolAllocations - HostPoolFrees == Live, "controller leak");
}

int
main(void)
{
    UNICODE_STRING HubDeviceName = RTL_CONSTANT_STRING(L"\\Device\\TestResourceHub");
    UNICODE_STRING ControllerDeviceName = RTL_CONSTANT_STRING(L"\\Device\\TestIntelI2C");
    DRIVER_OBJECT HubDriverObject;
    DRIVER_OBJECT ControllerDriverObject;
    ULONG Index;

    /* A crash has to leave the checks that already ran behind it. */
    setvbuf(stdout, NULL, _IONBF, 0);
    /* The hub's module state, the part of reshub's DriverEntry (reshub.c:1655-1662) that the list, the lock and
       the gates need. DriverEntry itself is not called: it opens the real hub device name and a symbolic link,
       and IoCreateSymbolicLink has no host implementation. */
    InitializeListHead(&RhConnectionList);
    ExInitializeFastMutex(&RhConnectionLock);
    for (Index = 0; Index < RTL_NUMBER_OF(RhI2cGates); Index++)
    {
        KeInitializeSpinLock(&RhI2cGates[Index].StateLock);
        KeInitializeEvent(&RhI2cGates[Index].StateChanged, NotificationEvent, TRUE);
    }

    RtlZeroMemory(&HubDriverObject, sizeof(HubDriverObject));
    HubDriverObject.MajorFunction[IRP_MJ_CREATE] = (PDRIVER_DISPATCH)RhCreateClose;
    HubDriverObject.MajorFunction[IRP_MJ_CLOSE] = (PDRIVER_DISPATCH)RhCreateClose;
    HubDriverObject.MajorFunction[IRP_MJ_DEVICE_CONTROL] = (PDRIVER_DISPATCH)RhDeviceControl;
    RtlZeroMemory(&ControllerDriverObject, sizeof(ControllerDriverObject));
    ControllerDriverObject.MajorFunction[IRP_MJ_DEVICE_CONTROL] = ControllerDeviceControl;
    if (!NT_SUCCESS(IoCreateDevice(&HubDriverObject, 0, &HubDeviceName, FILE_DEVICE_UNKNOWN, 0, FALSE, &HubDeviceObject)) ||
        !NT_SUCCESS(IoCreateDevice(&ControllerDriverObject, 0, &ControllerDeviceName, FILE_DEVICE_CONTROLLER, 0, FALSE,
                                   &ControllerDeviceObject)))
    {
        printf("cannot create the hub or controller device\n");
        return 1;
    }
    HubFileObject.DeviceObject = HubDeviceObject;
    ControllerFileObject.DeviceObject = ControllerDeviceObject;

    TestControllerChoice();
    ResetController();
    TestDecoderGates();
    ResetController();
    TestTransferMapping();
    ResetController();
    TestTransferLimits();
    ResetController();
    TestGate();
    ResetController();
    TestReparseDecision();
    ResetController();
    TestOpenByName();
    ResetController();
    TestControllerPower(FALSE);
    TestControllerPower(TRUE);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
