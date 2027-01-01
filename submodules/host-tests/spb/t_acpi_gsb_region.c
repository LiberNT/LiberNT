/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ACPI driver serves GenericSerialBus field accesses as I2C transfers on the controller's connection
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/acpi/precomp.h"

struct _ACPI_GSB_REGION;
struct _ACPI_GSB_REQUEST;
static NTSTATUS AcpiGsbTransfer(struct _ACPI_GSB_REGION *Region, const UCHAR *Connection, ULONG Length,
                                struct _ACPI_GSB_REQUEST *Request);

#define UNIT_TEST
#include "drivers/bus/acpi/gsbregion.c"
#include <hostrt.h>

static ACPI_ADR_SPACE_HANDLER InstalledHandler;
static PVOID InstalledContext;
static ACPI_ADR_SPACE_TYPE InstalledSpace;
static ACPI_HANDLE InstalledOn;
static ACPI_HANDLE DeclaresGsb;
static int RegConnect, RegDisconnect;

BOOLEAN
BuspDeclaresRegionSpace(ACPI_HANDLE Device, UINT8 SpaceId)
{
    return SpaceId == ACPI_ADR_SPACE_GSBUS && Device == DeclaresGsb;
}

NTSTATUS
NTAPI
AcpiOpRegionAcpiStatusToNtStatus(ACPI_STATUS Status)
{
    return Status == AE_OK ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

ACPI_STATUS
AcpiInstallAddressSpaceHandler(ACPI_HANDLE Device, ACPI_ADR_SPACE_TYPE SpaceId, ACPI_ADR_SPACE_HANDLER Handler,
                               ACPI_ADR_SPACE_SETUP Setup, void *Context)
{
    void *RegionContext = NULL;

    if (InstalledHandler != NULL)
        return AE_ALREADY_EXISTS;
    InstalledHandler = Handler;
    InstalledContext = Context;
    InstalledSpace = SpaceId;
    InstalledOn = Device;
    HOST_CHECK(Setup(Device, ACPI_REGION_ACTIVATE, Context, &RegionContext) == AE_OK);
    HOST_CHECK(RegionContext == Device);
    RegConnect++;
    return AE_OK;
}

ACPI_STATUS
AcpiRemoveAddressSpaceHandler(ACPI_HANDLE Device, ACPI_ADR_SPACE_TYPE SpaceId, ACPI_ADR_SPACE_HANDLER Handler)
{
    if (Device != InstalledOn || SpaceId != InstalledSpace || Handler != InstalledHandler)
        return AE_NOT_EXIST;
    InstalledHandler = NULL;
    InstalledContext = NULL;
    RegDisconnect++;
    return AE_OK;
}

static int Transfers;
static PDEVICE_OBJECT SeenController;
static ULONG SeenConnectionLength;
static UCHAR SeenWrite[512];
static ULONG SeenWriteLength, SeenReadLength;
static UCHAR ReadData[8];
static NTSTATUS TransferResult;

static NTSTATUS AcpiGsbTransfer(struct _ACPI_GSB_REGION *Region, const UCHAR *Connection, ULONG Length,
                                struct _ACPI_GSB_REQUEST *Request)
{
    UNREFERENCED_PARAMETER(Connection);
    HOST_CHECK((Region->Rundown.Count & 1) == 0 && Region->Rundown.Count >= 2);
    Transfers++;
    SeenController = Region->ControllerPdo;
    SeenConnectionLength = Length;
    SeenWriteLength = Request->WriteLength;
    memcpy(SeenWrite, Request->WriteBuffer, Request->WriteLength);
    SeenReadLength = Request->ReadLength;
    if (NT_SUCCESS(TransferResult) && Request->ReadLength)
        memcpy(Request->ReadBuffer, ReadData, Request->ReadLength);
    return TransferResult;
}

/* \_SB.I2C1.ACC1 from the Surface RT SSDT: I2cSerialBusV2 (0x0000, ControllerInitiated, 400000, 7-bit, "\\_SB.I2C1"),
   followed by the end tag of its ResourceTemplate */
static UINT8 Acc1[] = { 0x8E, 0x19, 0x00, 0x02, 0x00, 0x01, 0x02, 0x00, 0x00, 0x01, 0x06, 0x00,
                        0x80, 0x1A, 0x06, 0x00, 0x00, 0x00,
                        '\\', '_', 'S', 'B', '.', 'I', '2', 'C', '1', 0x00, 0x79, 0x00 };
static UINT8 Spi[] = { 0x8E, 0x19, 0x00, 0x02, 0x00, 0x02, 0x02, 0x00, 0x00, 0x01, 0x06, 0x00,
                       0x80, 0x1A, 0x06, 0x00, 0x00, 0x00,
                       '\\', '_', 'S', 'B', '.', 'S', 'P', 'I', '1', 0x00, 0x79, 0x00 };

static UCHAR Buffer[ACPI_SERIAL_HEADER_SIZE + ACPI_MAX_GSBUS_DATA_SIZE];

/* ACPICA writes the field's Connection and AccessAs length into the handler context, then calls the handler (evregion.c) */
static ACPI_STATUS Field(UINT32 Protocol, UINT32 Direction, UINT8 *Connection, UINT16 Length, UINT8 AccessLength,
                         ACPI_PHYSICAL_ADDRESS Command)
{
    ACPI_CONNECTION_INFO *Info = InstalledContext;

    if (InstalledHandler == NULL)
        return AE_NOT_EXIST;
    Info->Connection = Connection;
    Info->Length = Length;
    Info->AccessLength = AccessLength;
    Transfers = 0;
    SeenWriteLength = SeenReadLength = 0xFFFF;
    return InstalledHandler(Direction | (Protocol << 16), Command, 8, (UINT64 *)Buffer, InstalledContext, NULL);
}

#define EXPECT_WRITE(Bytes, Length) \
    HOST_CHECK_MSG(Transfers == 1 && SeenWriteLength == (Length) && ((Length) == 0 || memcmp(SeenWrite, (Bytes), (Length)) == 0), \
                   "%d transfers, %lu bytes written", Transfers, (unsigned long)SeenWriteLength)

int main(void)
{
    static FDO_DEVICE_DATA Bus;
    static PDO_DEVICE_DATA Controller;
    DEVICE_OBJECT BusDevice = { 0 };
    DEVICE_OBJECT ControllerDevice = { 0 };
    UINT32 Dword;
    ACPI_STATUS Status;

    KeInitializeMutex(&Bus.GsbRegionLock, 0);
    BusDevice.DeviceExtension = &Bus;
    ControllerDevice.DeviceExtension = &Controller;
    Controller.Common.Self = &ControllerDevice;
    Controller.AcpiHandle = (ACPI_HANDLE)0x1C1;
    Controller.ParentFdo = &BusDevice;

    /* controller without GenericSerialBus regions */
    AcpiGsbRegionUpdate(&Controller, TRUE);
    HOST_CHECK_MSG(InstalledHandler == NULL && Controller.GsbRegion == NULL, "handler installed on a node without regions");

    /* controller ready */
    DeclaresGsb = Controller.AcpiHandle;
    AcpiGsbRegionUpdate(&Controller, TRUE);
    HOST_CHECK_MSG(InstalledHandler != NULL && InstalledSpace == ACPI_ADR_SPACE_GSBUS && InstalledOn == Controller.AcpiHandle,
                   "no GenericSerialBus handler on the controller's node");
    HOST_CHECK_MSG(RegConnect == 1, "_REG(9, 1) did not run");
    HOST_CHECK_MSG(Controller.GsbRegion != NULL, "registration not kept");
    HOST_CHECK_MSG(KeReadStateMutex(&Bus.GsbRegionLock) == 1, "lock still held");

    /* second arrival */
    AcpiGsbRegionUpdate(&Controller, TRUE);
    HOST_CHECK_MSG(RegConnect == 1, "handler installed twice");

    /* AREV: AttribBytes (4) read at command 0x54 */
    memset(Buffer, 0xEE, sizeof(Buffer));
    memcpy(ReadData, "\x6A\x66\x07\x02", 4);
    TransferResult = STATUS_SUCCESS;
    Status = Field(AML_FIELD_ATTRIB_BYTES, ACPI_READ, Acc1, sizeof(Acc1), 4, 0x54);
    HOST_CHECK_MSG(Status == AE_OK, "AREV access failed");
    EXPECT_WRITE("\x54", 1);
    HOST_CHECK(SeenReadLength == 4);
    HOST_CHECK_MSG(SeenController == &ControllerDevice, "transfer not on the controller's connection");
    HOST_CHECK_MSG(SeenConnectionLength == sizeof(Acc1) - 2, "connection passed with more than its I2cSerialBus descriptor");
    HOST_CHECK(Buffer[0] == 0x00);
    memcpy(&Dword, &Buffer[2], 4);
    HOST_CHECK_MSG(Dword == 0x0207666A, "data not in the buffer's Data field");

    /* ASUB: AttribBytes (8) read at command 0x55 */
    memcpy(ReadData, "MSAY0001", 8);
    Status = Field(AML_FIELD_ATTRIB_BYTES, ACPI_READ, Acc1, sizeof(Acc1), 8, 0x55);
    HOST_CHECK(Status == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("\x55", 1);
    HOST_CHECK(SeenReadLength == 8 && memcmp(&Buffer[2], "MSAY0001", 8) == 0);

    /* A failed transaction is reported in Status with the SMBus code, not as an aborted method */
    memset(Buffer, 0, sizeof(Buffer));
    TransferResult = STATUS_NO_SUCH_DEVICE;
    Status = Field(AML_FIELD_ATTRIB_BYTES, ACPI_READ, Acc1, sizeof(Acc1), 4, 0x54);
    HOST_CHECK_MSG(Status == AE_OK && Buffer[0] == 0x10, "address not acknowledged: %u, status 0x%02x", Status, Buffer[0]);
    TransferResult = STATUS_DEVICE_PROTOCOL_ERROR;
    HOST_CHECK_MSG(Field(AML_FIELD_ATTRIB_BYTE, ACPI_READ, Acc1, sizeof(Acc1), 0, 3) == AE_OK && Buffer[0] == 0x11, "device error");
    TransferResult = STATUS_IO_TIMEOUT;
    HOST_CHECK_MSG(Field(AML_FIELD_ATTRIB_BYTE, ACPI_READ, Acc1, sizeof(Acc1), 0, 3) == AE_OK && Buffer[0] == 0x18, "timeout");
    TransferResult = STATUS_DEVICE_BUSY;
    HOST_CHECK_MSG(Field(AML_FIELD_ATTRIB_BYTE, ACPI_READ, Acc1, sizeof(Acc1), 0, 3) == AE_OK && Buffer[0] == 0x1A, "busy");
    TransferResult = STATUS_INSUFFICIENT_RESOURCES;
    HOST_CHECK_MSG(Field(AML_FIELD_ATTRIB_BYTE, ACPI_READ, Acc1, sizeof(Acc1), 0, 3) == AE_OK && Buffer[0] == 0x07, "other failure");
    TransferResult = STATUS_SUCCESS;

    /* AttribByte read */
    ReadData[0] = 0x5A;
    HOST_CHECK(Field(AML_FIELD_ATTRIB_BYTE, ACPI_READ, Acc1, sizeof(Acc1), 0, 3) == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("\x03", 1);
    HOST_CHECK(SeenReadLength == 1 && Buffer[2] == 0x5A);

    /* AttribByte write */
    Buffer[2] = 0x16;
    HOST_CHECK(Field(AML_FIELD_ATTRIB_BYTE, ACPI_WRITE, Acc1, sizeof(Acc1), 0, 2) == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("\x02\x16", 2);
    HOST_CHECK(SeenReadLength == 0);

    /* AttribWord read */
    memcpy(ReadData, "\x16\x54", 2);
    HOST_CHECK(Field(AML_FIELD_ATTRIB_WORD, ACPI_READ, Acc1, sizeof(Acc1), 0, 1) == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("\x01", 1);
    HOST_CHECK(SeenReadLength == 2 && Buffer[2] == 0x16 && Buffer[3] == 0x54);

    /* AttribWord write */
    Buffer[2] = 0x16;
    Buffer[3] = 0x54;
    HOST_CHECK(Field(AML_FIELD_ATTRIB_WORD, ACPI_WRITE, Acc1, sizeof(Acc1), 0, 2) == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("\x02\x16\x54", 3);
    HOST_CHECK(SeenReadLength == 0);

    /* AttribBytes (4) write */
    memcpy(&Buffer[2], "\x01\x02\x03\x04", 4);
    HOST_CHECK(Field(AML_FIELD_ATTRIB_BYTES, ACPI_WRITE, Acc1, sizeof(Acc1), 4, 0x10) == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("\x10\x01\x02\x03\x04", 5);
    HOST_CHECK(SeenReadLength == 0);

    /* AttribSendReceive receive */
    ReadData[0] = 0x42;
    HOST_CHECK(Field(AML_FIELD_ATTRIB_SEND_RECEIVE, ACPI_READ, Acc1, sizeof(Acc1), 0, 0) == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("", 0);
    HOST_CHECK(SeenReadLength == 1 && Buffer[2] == 0x42);

    /* AttribSendReceive send */
    Buffer[2] = 0x16;
    HOST_CHECK(Field(AML_FIELD_ATTRIB_SEND_RECEIVE, ACPI_WRITE, Acc1, sizeof(Acc1), 0, 0) == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("\x16", 1);
    HOST_CHECK(SeenReadLength == 0);

    /* AttribRawBytes (2) write */
    memcpy(&Buffer[2], "\x0B\x00", 2);
    HOST_CHECK(Field(AML_FIELD_ATTRIB_RAW_BYTES, ACPI_WRITE, Acc1, sizeof(Acc1), 2, 0x40) == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("\x0B\x00", 2);
    HOST_CHECK(SeenReadLength == 0);

    /* AttribRawBytes (2) read */
    memcpy(ReadData, "\x12\x34", 2);
    HOST_CHECK(Field(AML_FIELD_ATTRIB_RAW_BYTES, ACPI_READ, Acc1, sizeof(Acc1), 2, 0x40) == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("", 0);
    HOST_CHECK(SeenReadLength == 2 && Buffer[2] == 0x12 && Buffer[3] == 0x34);

    /* AttribProcessCall */
    Buffer[2] = 0x16;
    Buffer[3] = 0x54;
    memcpy(ReadData, "\xAA\xBB", 2);
    HOST_CHECK(Field(AML_FIELD_ATTRIB_PROCESS_CALL, ACPI_WRITE, Acc1, sizeof(Acc1), 0, 1) == AE_OK && Buffer[0] == 0);
    EXPECT_WRITE("\x01\x16\x54", 3);
    HOST_CHECK(SeenReadLength == 2 && Buffer[2] == 0xAA && Buffer[3] == 0xBB);

    /* Unsupported protocols, SPI and truncated connections get the SMBus Unsupported Protocol status, no transfer */
    HOST_CHECK(Field(AML_FIELD_ATTRIB_QUICK, ACPI_READ, Acc1, sizeof(Acc1), 0, 0) == AE_OK && Buffer[0] == 0x19 && Transfers == 0);
    HOST_CHECK(Field(AML_FIELD_ATTRIB_BLOCK, ACPI_READ, Acc1, sizeof(Acc1), 0, 0) == AE_OK && Buffer[0] == 0x19 && Transfers == 0);
    HOST_CHECK(Field(AML_FIELD_ATTRIB_BYTES, ACPI_READ, Acc1, sizeof(Acc1), 0, 0) == AE_OK && Buffer[0] == 0x19 && Transfers == 0);
    HOST_CHECK(Field(AML_FIELD_ATTRIB_BYTE, ACPI_READ, Spi, sizeof(Spi), 0, 0) == AE_OK && Buffer[0] == 0x19 && Transfers == 0);
    HOST_CHECK(Field(AML_FIELD_ATTRIB_BYTE, ACPI_READ, Acc1, 20, 0, 0) == AE_OK && Buffer[0] == 0x19 && Transfers == 0);

    /* command value out of range */
    HOST_CHECK(Field(AML_FIELD_ATTRIB_BYTE, ACPI_READ, Acc1, sizeof(Acc1), 0, 0x100) == AE_BAD_PARAMETER && Transfers == 0);

    /* controller stopped */
    AcpiGsbRegionUpdate(&Controller, FALSE);
    HOST_CHECK_MSG(InstalledHandler == NULL && Controller.GsbRegion == NULL, "handler left installed");
    HOST_CHECK_MSG(RegDisconnect == 1, "_REG(9, 0) did not run");

    /* controller stopped again */
    AcpiGsbRegionUpdate(&Controller, FALSE);
    HOST_CHECK_MSG(RegDisconnect == 1, "handler removed twice");

    /* controller restarted */
    AcpiGsbRegionUpdate(&Controller, TRUE);
    HOST_CHECK_MSG(InstalledHandler != NULL && RegConnect == 2, "handler not reinstalled");

    /* access racing the disconnect: the rundown is already active */
    ((PACPI_GSB_REGION)Controller.GsbRegion)->Rundown.Count = 1;
    HOST_CHECK_MSG(Field(AML_FIELD_ATTRIB_BYTE, ACPI_READ, Acc1, sizeof(Acc1), 0, 3) == AE_NOT_EXIST && Transfers == 0, "transfer ran");
    ((PACPI_GSB_REGION)Controller.GsbRegion)->Rundown.Count = 0;

    /* PDO destroyed: the handler goes and does not come back for that PDO */
    AcpiGsbRegionClose(&Controller);
    HOST_CHECK_MSG(InstalledHandler == NULL && Controller.GsbRegion == NULL && RegDisconnect == 2, "handler left installed");
    AcpiGsbRegionUpdate(&Controller, TRUE);
    HOST_CHECK_MSG(InstalledHandler == NULL && RegConnect == 2, "handler reinstalled on a destroyed PDO");
    HOST_CHECK_MSG(KeReadStateMutex(&Bus.GsbRegionLock) == 1, "lock still held");

    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%lu allocations, %lu frees",
                   (unsigned long)HostPoolAllocations, (unsigned long)HostPoolFrees);
    return HOST_CHECK_DONE();
}
