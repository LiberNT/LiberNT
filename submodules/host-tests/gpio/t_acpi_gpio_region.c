/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ACPI driver hands GeneralPurposeIo field accesses, with their Connection, to the GPIO controller's driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/acpi/opregion.c"
#include <hostrt.h>

#define Check(Condition, What) HOST_CHECK_MSG(Condition, "%s: %s", Scenario, What)

static const char *Scenario;
static ACPI_ADR_SPACE_HANDLER InstalledHandler;
static void *InstalledContext;
static UINT32 InstalledSpace;
static ACPI_HANDLE InstalledOn;
static ACPI_STATUS InstallResult;
static int RegConnect, RegDisconnect, RundownWaits;
static int Invalidations;
static int EventsConnected, EventsDisconnected;

VOID Bus_InvalidateUnreportedRelations(PFDO_DEVICE_DATA FdoData) { Invalidations++; }

/* _E59 reads the lid pin through the region, so the events need the handler and run no longer than it */
VOID
AcpiGpioEventsConnect(PPDO_DEVICE_DATA DeviceData)
{
    HOST_CHECK(InstalledHandler != NULL && InstalledOn == DeviceData->AcpiHandle);
    EventsConnected++;
}

VOID
AcpiGpioEventsDisconnect(PPDO_DEVICE_DATA DeviceData)
{
    HOST_CHECK(InstalledHandler != NULL && InstalledOn == DeviceData->AcpiHandle);
    EventsDisconnected++;
}

VOID FASTCALL
ExWaitForRundownProtectionRelease(PEX_RUNDOWN_REF Rundown)
{
    HOST_CHECK(Rundown->Count == 0);
    Rundown->Count = 1;
    RundownWaits++;
}

ACPI_STATUS
AcpiInstallAddressSpaceHandler(ACPI_HANDLE Device, ACPI_ADR_SPACE_TYPE Space, ACPI_ADR_SPACE_HANDLER Handler,
                               ACPI_ADR_SPACE_SETUP Setup, void *Context)
{
    void *RegionContext = NULL;

    if (InstallResult != AE_OK)
        return InstallResult;
    if (InstalledHandler != NULL)
        return AE_ALREADY_EXISTS;
    InstalledHandler = Handler;
    InstalledContext = Context;
    InstalledSpace = Space;
    InstalledOn = Device;
    HOST_CHECK(Setup(Device, ACPI_REGION_ACTIVATE, Context, &RegionContext) == AE_OK);
    RegConnect++;
    return AE_OK;
}

ACPI_STATUS
AcpiRemoveAddressSpaceHandler(ACPI_HANDLE Device, ACPI_ADR_SPACE_TYPE Space, ACPI_ADR_SPACE_HANDLER Handler)
{
    if (Device != InstalledOn || Space != InstalledSpace || Handler != InstalledHandler)
        return AE_NOT_EXIST;
    InstalledHandler = NULL;
    InstalledContext = NULL;
    RegDisconnect++;
    return AE_OK;
}

static PVOID SeenContext;
static BOOLEAN SeenWrite;
static const UCHAR *SeenConnection;
static ULONG SeenLength, SeenPin, SeenCount, Calls;
static ULONG64 SeenValue, ReadValue;
static NTSTATUS AccessResult;

static NTSTATUS NTAPI Access(PVOID Context, BOOLEAN Write, const UCHAR *Connection, ULONG Length, ULONG PinIndex,
                             ULONG PinCount, PULONG64 Value)
{
    Calls++;
    SeenContext = Context;
    SeenWrite = Write;
    SeenConnection = Connection;
    SeenLength = Length;
    SeenPin = PinIndex;
    SeenCount = PinCount;
    SeenValue = *Value;
    if (!Write)
        *Value = ReadValue;
    return AccessResult;
}

/* ACPICA writes the field's Connection into the handler context, then calls the handler (evregion.c) */
static ACPI_STATUS Field(UINT32 Function, UINT8 *Connection, UINT16 Length, UINT32 Pin, UINT32 Width, UINT64 *Value)
{
    ACPI_CONNECTION_INFO *Info = InstalledContext;

    Info->Connection = Connection;
    Info->Length = Length;
    return InstalledHandler(Function, Pin, Width, Value, InstalledContext, NULL);
}

int
main(void)
{
    static UINT8 GpioIo[] = { 0x8C, 0x16, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x17,
                              0x00, 0x19, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F, 0x00, 0x20, 0x00 };
    int Context = 7;
    FDO_DEVICE_DATA Bus = { 0 };
    DEVICE_OBJECT BusDevice = { .DeviceExtension = &Bus };
    PDO_DEVICE_DATA Pdo = { .AcpiHandle = (ACPI_HANDLE)0x1234, .ParentFdo = &BusDevice };
    DEVICE_OBJECT Device = { .DeviceExtension = &Pdo };
    unsigned Before = HostPoolAllocations - HostPoolFrees;
    UINT64 Value;

    Scenario = "connect";
    Check(AcpiGpioRegionConnect(&Device, Access, &Context) == STATUS_SUCCESS, "connect failed");
    Check(InstalledHandler != NULL && InstalledSpace == ACPI_ADR_SPACE_GPIO && InstalledOn == Pdo.AcpiHandle,
          "no GeneralPurposeIo handler on the controller's node");
    Check(RegConnect == 1, "_REG(8, 1) did not run");
    Check(Pdo.GpioRegion != NULL, "registration not kept");
    Check(Invalidations == 1, "devices waiting on the controller not re-examined");
    Check(EventsConnected == 1, "_AEI events not connected");

    Scenario = "PRMU._ON: ESD1 = One";
    Value = 1;
    Check(Field(ACPI_WRITE, GpioIo, sizeof(GpioIo), 0, 1, &Value) == AE_OK, "write failed");
    Check(Calls == 1 && SeenContext == &Context && SeenWrite, "access not handed over as a write");
    Check(SeenConnection == GpioIo && SeenLength == sizeof(GpioIo), "Connection not handed over");
    Check(SeenPin == 0 && SeenCount == 1 && SeenValue == 1, "pin index, count or value wrong");

    Scenario = "read two pins at index 1";
    ReadValue = 2;
    Value = 0xFF;
    Check(Field(ACPI_READ, GpioIo, sizeof(GpioIo), 1, 2, &Value) == AE_OK, "read failed");
    Check(!SeenWrite && SeenPin == 1 && SeenCount == 2 && Value == 2, "read not handed over");

    Scenario = "failed access";
    AccessResult = STATUS_INVALID_DEVICE_REQUEST;
    Value = 0xAB;
    Check(Field(ACPI_READ, GpioIo, sizeof(GpioIo), 0, 1, &Value) != AE_OK, "failure not reported");
    Check(Value == 0xAB, "failed read changed the value");
    AccessResult = STATUS_SUCCESS;

    Scenario = "field without Connection";
    Calls = 0;
    Value = 1;
    Check(Field(ACPI_WRITE, NULL, 0, 0, 1, &Value) == AE_BAD_PARAMETER, "accepted");
    Check(Calls == 0, "access called");

    Scenario = "second connect";
    Check(AcpiGpioRegionConnect(&Device, Access, &Context) == STATUS_INVALID_DEVICE_STATE, "accepted");
    Check(RegConnect == 1, "handler installed twice");
    Check(EventsConnected == 1, "_AEI events connected twice");
    Check(HostPoolAllocations - HostPoolFrees == Before + 1, "loser's registration leaked");

    Scenario = "disconnect";
    AcpiGpioRegionDisconnect(&Device);
    Check(RegDisconnect == 1 && InstalledHandler == NULL, "handler not removed (_REG(8, 0))");
    Check(EventsDisconnected == 1, "_AEI events not disconnected");
    Check(RundownWaits == 1, "accesses in flight not waited for");
    Check(Pdo.GpioRegion == NULL && HostPoolAllocations - HostPoolFrees == Before, "registration not freed");
    AcpiGpioRegionDisconnect(&Device);
    Check(RegDisconnect == 1, "second disconnect removed again");
    Check(EventsDisconnected == 1, "second disconnect disconnected the events again");

    Scenario = "install refused";
    InstallResult = AE_NO_MEMORY;
    Check(AcpiGpioRegionConnect(&Device, Access, &Context) == STATUS_INSUFFICIENT_RESOURCES, "status");
    Check(Pdo.GpioRegion == NULL && HostPoolAllocations - HostPoolFrees == Before, "registration kept");
    Check(Invalidations == 1, "re-examined without a region");
    Check(EventsConnected == 1, "_AEI events connected without a region");
    InstallResult = AE_OK;

    Scenario = "reconnect after restart";
    Check(AcpiGpioRegionConnect(&Device, Access, &Context) == STATUS_SUCCESS, "connect failed");
    Check(RegConnect == 2, "_REG(8, 1) did not run again");
    Check(EventsConnected == 2, "_AEI events not connected again");
    AcpiGpioRegionDisconnect(&Device);
    Check(EventsDisconnected == 2, "_AEI events not disconnected again");

    Scenario = "FDO";
    Pdo.Common.IsFDO = 1;
    Check(AcpiGpioRegionConnect(&Device, Access, &Context) == STATUS_INVALID_DEVICE_REQUEST, "FDO accepted");

    return HOST_CHECK_DONE();
}
