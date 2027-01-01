/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GPIO-signaled ACPI events: the ACPI driver connects each _AEI pin and runs its _Exx, _Lxx or _EVT method
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/acpi/gpioevent.c"
#include <hostrt.h>
#include <stdio.h>
#include "gpio_events_aml.h"
#include "hostosl.h"

static const char *Scenario;
#define CHECK(e, Format, ...) HOST_CHECK_MSG(e, "[%s] " Format, Scenario, ##__VA_ARGS__)

/* Secondary GSIVs come from the HAL; the controller's driver resolves each one through the resource hub */
#define MAX_RECORDS 32
static ULONG NextGsiv;
static int GsivAllocations, FailGsivAllocation;
static struct { PPDO_DEVICE_DATA DeviceData; USHORT Pin; UINT8 Triggering, Polarity, Shareable; ULONGLONG ConnectionId;
                UCHAR Class, Type; } Registrations[MAX_RECORDS];
static int RegistrationCount;

NTSTATUS BuspAllocateSecondaryGsiv(PDEVICE_OBJECT Controller, PULONG Gsiv)
{
    *Gsiv = 0;
    if (FailGsivAllocation != 0 && ++GsivAllocations == FailGsivAllocation)
        return STATUS_INSUFFICIENT_RESOURCES;
    if (FailGsivAllocation == 0)
        GsivAllocations++;
    *Gsiv = NextGsiv++;
    return STATUS_SUCCESS;
}

NTSTATUS BuspRegisterConnectionResource(PPDO_DEVICE_DATA DeviceData, ACPI_RESOURCE *Resource, ULONGLONG ConnectionId,
                                        UCHAR ConnectionClass, UCHAR ConnectionType)
{
    HOST_CHECK(RegistrationCount < MAX_RECORDS);
    HOST_CHECK(Resource->Type == ACPI_RESOURCE_TYPE_GPIO);
    HOST_CHECK(Resource->Data.Gpio.PinTableLength == 1);
    Registrations[RegistrationCount].DeviceData = DeviceData;
    Registrations[RegistrationCount].Pin = Resource->Data.Gpio.PinTable[0];
    Registrations[RegistrationCount].Triggering = Resource->Data.Gpio.Triggering;
    Registrations[RegistrationCount].Polarity = Resource->Data.Gpio.Polarity;
    Registrations[RegistrationCount].Shareable = Resource->Data.Gpio.Shareable;
    Registrations[RegistrationCount].ConnectionId = ConnectionId;
    Registrations[RegistrationCount].Class = ConnectionClass;
    Registrations[RegistrationCount].Type = ConnectionType;
    RegistrationCount++;
    return STATUS_SUCCESS;
}

#define VECTOR_OF(Gsiv) ((Gsiv) + 0x500)
#define DIRQL 7
#define AFFINITY 0xF
ULONG NTAPI HalGetInterruptVector(INTERFACE_TYPE Type, ULONG Bus, ULONG Level, ULONG Vector, PKIRQL Irql, PKAFFINITY Affinity)
{
    HOST_CHECK(Type == Internal && Bus == 0 && Level == Vector);
    *Irql = DIRQL;
    *Affinity = AFFINITY;
    return VECTOR_OF(Level);
}

static UCHAR InterruptObjects[MAX_RECORDS];
static struct { IO_CONNECT_INTERRUPT_PARAMETERS Parameters; PKINTERRUPT Interrupt; BOOLEAN Connected; } Connections[MAX_RECORDS];
static int ConnectionCount, Disconnections, FailConnection;

NTSTATUS NTAPI IoConnectInterruptEx(PIO_CONNECT_INTERRUPT_PARAMETERS Parameters)
{
    int Index = ConnectionCount++;

    HOST_CHECK(Index < MAX_RECORDS);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Connections[Index].Parameters = *Parameters;
    if (FailConnection == ConnectionCount)
        return STATUS_INSUFFICIENT_RESOURCES;
    Connections[Index].Interrupt = (PKINTERRUPT)&InterruptObjects[Index];
    Connections[Index].Connected = TRUE;
    *Parameters->FullySpecified.InterruptObject = (PKINTERRUPT)&InterruptObjects[Index];
    return STATUS_SUCCESS;
}

VOID NTAPI IoDisconnectInterruptEx(PIO_DISCONNECT_INTERRUPT_PARAMETERS Parameters)
{
    int Index;

    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(Parameters->Version == CONNECT_FULLY_SPECIFIED);
    for (Index = 0; Index < ConnectionCount; Index++)
    {
        if (Connections[Index].Connected && Connections[Index].Interrupt == Parameters->ConnectionContext.InterruptObject)
        {
            Connections[Index].Connected = FALSE;
            Disconnections++;
            return;
        }
    }
    HOST_CHECK(!"disconnecting an interrupt that is not connected");
}

/* \_SB.LID gets the notifications _E59 sends */
static int LidNotifications;
static UINT32 LidValue;

static void LidNotify(ACPI_HANDLE Device, UINT32 Value, void *Context)
{
    LidNotifications++;
    LidValue = Value;
}

static UINT64 Counter(const char *Name)
{
    ACPI_OBJECT Result;
    ACPI_BUFFER Buffer = { sizeof(Result), &Result };
    char Path[32];

    snprintf(Path, sizeof(Path), "\\_SB.GPIO.%s", Name);
    if (ACPI_FAILURE(AcpiEvaluateObjectTyped(NULL, Path, NULL, &Buffer, ACPI_TYPE_INTEGER)))
        return (UINT64)-2;
    return Result.Integer.Value;
}

static void ResetRecords(void)
{
    memset(Connections, 0, sizeof(Connections));
    memset(Registrations, 0, sizeof(Registrations));
    ConnectionCount = Disconnections = RegistrationCount = GsivAllocations = FailGsivAllocation = FailConnection = 0;
    NextGsiv = 0x1000;
}

static int RegistrationOf(USHORT Pin)
{
    int Index;

    for (Index = 0; Index < RegistrationCount; Index++)
    {
        if (Registrations[Index].Pin == Pin)
            return Index;
    }
    return -1;
}

static int ConnectionOf(USHORT Pin, int From)
{
    int Registration = RegistrationOf(Pin);
    ULONG Gsiv;
    int Index;

    if (Registration < 0)
        return -1;
    Gsiv = (ULONG)Registrations[Registration].ConnectionId;
    for (Index = From; Index < ConnectionCount; Index++)
    {
        if (Connections[Index].Parameters.FullySpecified.Vector == VECTOR_OF(Gsiv))
            return Index;
    }
    return -1;
}

static BOOLEAN Fire(USHORT Pin)
{
    int Index = ConnectionOf(Pin, 0);
    BOOLEAN Handled;

    if (Index < 0)
        return FALSE;
    while (ConnectionOf(Pin, Index + 1) >= 0)
        Index = ConnectionOf(Pin, Index + 1);
    if (!Connections[Index].Connected)
        return FALSE;
    Handled = Connections[Index].Parameters.FullySpecified.ServiceRoutine(Connections[Index].Interrupt,
                                                                          Connections[Index].Parameters.FullySpecified.ServiceContext);
    HostOslRunQueued();
    return Handled;
}

static void CheckConnection(PPDO_DEVICE_DATA DeviceData, USHORT Pin, KINTERRUPT_MODE Mode, BOOLEAN Shared, UINT8 Triggering,
                            UINT8 Polarity)
{
    int Registration = RegistrationOf(Pin);
    int Index = ConnectionOf(Pin, 0);
    IO_CONNECT_INTERRUPT_PARAMETERS *P;

    CHECK(Registration >= 0, "pin 0x%x not registered with the resource hub", Pin);
    CHECK(Index >= 0, "pin 0x%x not connected", Pin);
    if (Registration < 0 || Index < 0)
        return;
    CHECK(Registrations[Registration].DeviceData == DeviceData, "pin 0x%x registered for another device", Pin);
    CHECK((Registrations[Registration].ConnectionId >> 32) == (RH_SECONDARY_INTERRUPT_CONNECTION_ID(0) >> 32),
          "pin 0x%x connection id %llx is not a secondary interrupt id", Pin, Registrations[Registration].ConnectionId);
    CHECK(Registrations[Registration].Class == CM_RESOURCE_CONNECTION_CLASS_GPIO &&
          Registrations[Registration].Type == CM_RESOURCE_CONNECTION_TYPE_GPIO_IO, "pin 0x%x class %u type %u", Pin,
          Registrations[Registration].Class, Registrations[Registration].Type);
    CHECK(Registrations[Registration].Triggering == Triggering && Registrations[Registration].Polarity == Polarity,
          "pin 0x%x registered descriptor triggering %u polarity %u", Pin, Registrations[Registration].Triggering,
          Registrations[Registration].Polarity);
    P = &Connections[Index].Parameters;
    CHECK(P->Version == CONNECT_FULLY_SPECIFIED, "pin 0x%x version %u", Pin, P->Version);
    CHECK(P->FullySpecified.PhysicalDeviceObject == DeviceData->Common.Self, "pin 0x%x PDO", Pin);
    CHECK(P->FullySpecified.Irql == PASSIVE_LEVEL && P->FullySpecified.SynchronizeIrql == PASSIVE_LEVEL,
          "pin 0x%x not a passive-level interrupt: irql %u sync %u", Pin, P->FullySpecified.Irql, P->FullySpecified.SynchronizeIrql);
    CHECK(P->FullySpecified.SpinLock == NULL, "pin 0x%x spin lock", Pin);
    CHECK(P->FullySpecified.InterruptMode == Mode, "pin 0x%x mode %d, expected %d", Pin, P->FullySpecified.InterruptMode, Mode);
    CHECK(P->FullySpecified.ShareVector == Shared, "pin 0x%x share %u, expected %u", Pin, P->FullySpecified.ShareVector, Shared);
    CHECK(P->FullySpecified.ProcessorEnableMask == AFFINITY, "pin 0x%x affinity %lx", Pin, (unsigned long)P->FullySpecified.ProcessorEnableMask);
    CHECK(P->FullySpecified.ServiceRoutine != NULL, "pin 0x%x no service routine", Pin);
}

static void CheckCounters(UINT64 E59, UINT64 L23, UINT64 E10, UINT64 Evt, UINT64 EvtPin, int Lid)
{
    CHECK(Counter("EV59") == E59, "_E59 ran %llu times, expected %llu", (unsigned long long)Counter("EV59"), (unsigned long long)E59);
    CHECK(Counter("LV23") == L23, "_L23 ran %llu times, expected %llu", (unsigned long long)Counter("LV23"), (unsigned long long)L23);
    CHECK(Counter("EV10") == E10, "_E10 ran %llu times, expected %llu", (unsigned long long)Counter("EV10"), (unsigned long long)E10);
    CHECK(Counter("EVTN") == Evt, "_EVT ran %llu times, expected %llu", (unsigned long long)Counter("EVTN"), (unsigned long long)Evt);
    CHECK(Counter("EVTP") == EvtPin, "_EVT got pin 0x%llx, expected 0x%llx", (unsigned long long)Counter("EVTP"), (unsigned long long)EvtPin);
    CHECK(Counter("LV77") == 0, "_L77 ran for an edge-triggered pin");
    CHECK(LidNotifications == Lid, "LID got %d notifications, expected %d", LidNotifications, Lid);
}

int main(void)
{
    static DEVICE_OBJECT GpioPdo, Gpi2Pdo, Gpi3Pdo;
    PDO_DEVICE_DATA Gpio = { .Common.Self = &GpioPdo }, Gpi2 = { .Common.Self = &Gpi2Pdo }, Gpi3 = { .Common.Self = &Gpi3Pdo };
    ULONG FirstGsiv[0x2000] = { 0 };
    static const USHORT Pins[] = { 0x59, 0x23, 0x10, 0x77, 0x1234 };
    ACPI_HANDLE Lid;
    ACPI_STATUS Status;
    int Index;

    Scenario = "setup";
    HostOslBuildTables(GpioEventsAml, NULL);
    CHECK(AcpiInitializeSubsystem() == AE_OK, "subsystem");
    CHECK(AcpiInitializeTables(NULL, 4, FALSE) == AE_OK, "tables");
    Status = AcpiLoadTables();
    CHECK(Status == AE_OK, "loading the table: %s", AcpiFormatException(Status));
    CHECK(AcpiInitializeObjects(ACPI_FULL_INITIALIZATION) == AE_OK, "objects");
    CHECK(AcpiGetHandle(NULL, "\\_SB.GPIO", &Gpio.AcpiHandle) == AE_OK, "no \\_SB.GPIO");
    CHECK(AcpiGetHandle(NULL, "\\_SB.GPI2", &Gpi2.AcpiHandle) == AE_OK, "no \\_SB.GPI2");
    CHECK(AcpiGetHandle(NULL, "\\_SB.GPI3", &Gpi3.AcpiHandle) == AE_OK, "no \\_SB.GPI3");
    CHECK(AcpiGetHandle(NULL, "\\_SB.LID", &Lid) == AE_OK, "no \\_SB.LID");
    CHECK(AcpiInstallNotifyHandler(Lid, ACPI_DEVICE_NOTIFY, LidNotify, NULL) == AE_OK, "LID notify handler");
    if (HostCheckFailures != 0)
        return HOST_CHECK_DONE();

    Scenario = "connect";
    ResetRecords();
    AcpiGpioEventsConnect(&Gpio);
    CHECK(ConnectionCount == 5, "%d interrupts connected, expected one per _AEI pin of this controller with a method",
          ConnectionCount);
    CHECK(RegistrationCount == 5 && GsivAllocations == 5, "%d registrations, %d GSIVs", RegistrationCount, GsivAllocations);
    CheckConnection(&Gpio, 0x59, Latched, TRUE, ACPI_EDGE_SENSITIVE, ACPI_ACTIVE_BOTH);
    CheckConnection(&Gpio, 0x23, LevelSensitive, FALSE, ACPI_LEVEL_SENSITIVE, ACPI_ACTIVE_LOW);
    CheckConnection(&Gpio, 0x10, Latched, FALSE, ACPI_EDGE_SENSITIVE, ACPI_ACTIVE_HIGH);
    CheckConnection(&Gpio, 0x77, Latched, FALSE, ACPI_EDGE_SENSITIVE, ACPI_ACTIVE_HIGH);
    CheckConnection(&Gpio, 0x1234, Latched, FALSE, ACPI_EDGE_SENSITIVE, ACPI_ACTIVE_LOW);
    CHECK(RegistrationOf(0x24) < 0, "pin of another controller claimed");
    CHECK(RegistrationOf(0x25) < 0, "GpioIo descriptor claimed");
    for (Index = 0; Index < RegistrationCount; Index++)
    {
        int Other;

        for (Other = Index + 1; Other < RegistrationCount; Other++)
            CHECK(Registrations[Index].ConnectionId != Registrations[Other].ConnectionId, "two pins share a GSIV");
        FirstGsiv[Registrations[Index].Pin] = (ULONG)Registrations[Index].ConnectionId;
    }
    CheckCounters(0, 0, 0, 0, (UINT64)-1, 0);

    Scenario = "events";
    CHECK(Fire(0x59), "pin 0x59 not handled");
    CheckCounters(1, 0, 0, 0, (UINT64)-1, 1);
    CHECK(LidValue == 0x80, "LID notified 0x%x", LidValue);
    CHECK(Fire(0x23), "pin 0x23 not handled");
    CheckCounters(1, 1, 0, 0, (UINT64)-1, 1);
    CHECK(Fire(0x10), "pin 0x10 not handled");
    CheckCounters(1, 1, 1, 0, (UINT64)-1, 1);
    CHECK(Fire(0x77), "pin 0x77 not handled");
    CheckCounters(1, 1, 1, 1, 0x77, 1);
    CHECK(Fire(0x1234), "pin 0x1234 not handled");
    CheckCounters(1, 1, 1, 2, 0x1234, 1);
    CHECK(Fire(0x59), "pin 0x59 not handled again");
    CheckCounters(2, 1, 1, 2, 0x1234, 2);

    Scenario = "disconnect";
    AcpiGpioEventsDisconnect(&Gpio);
    CHECK(Disconnections == 5, "%d interrupts disconnected, expected 5", Disconnections);
    for (Index = 0; Index < ConnectionCount; Index++)
        CHECK(!Connections[Index].Connected, "interrupt %d still connected", Index);
    AcpiGpioEventsDisconnect(&Gpio);
    CHECK(Disconnections == 5, "a second disconnect disconnected again");

    Scenario = "reconnect";
    AcpiGpioEventsConnect(&Gpio);
    CHECK(ConnectionCount == 10, "%d connections after the restart, expected 10", ConnectionCount);
    CHECK(GsivAllocations == 5 && RegistrationCount == 5, "the restart allocated %d GSIVs and %d registrations, expected none",
          GsivAllocations - 5, RegistrationCount - 5);
    for (Index = 0; Index < (int)(sizeof(Pins) / sizeof(Pins[0])); Index++)
    {
        int Connection = ConnectionOf(Pins[Index], 5);

        CHECK(Connection >= 5 && Connections[Connection].Parameters.FullySpecified.Vector == VECTOR_OF(FirstGsiv[Pins[Index]]),
              "pin 0x%x not reconnected on its GSIV", Pins[Index]);
    }
    CHECK(Fire(0x23), "pin 0x23 not handled after the restart");
    CheckCounters(2, 2, 1, 2, 0x1234, 2);
    AcpiGpioEventsDisconnect(&Gpio);
    CHECK(Disconnections == 10, "%d disconnections after the restart, expected 10", Disconnections);
    AcpiGpioEventsFree(&Gpio);
    CHECK(Gpio.GpioEvents == NULL, "events not freed");
    CHECK(HostPoolAllocations == HostPoolFrees, "%u allocations, %u frees", HostPoolAllocations, HostPoolFrees);

    Scenario = "no method";
    ResetRecords();
    AcpiGpioEventsConnect(&Gpi2);
    CHECK(ConnectionCount == 0 && RegistrationCount == 0 && GsivAllocations == 0,
          "a pin without _Exx, _Lxx or _EVT was claimed: %d connections, %d registrations, %d GSIVs", ConnectionCount,
          RegistrationCount, GsivAllocations);
    AcpiGpioEventsDisconnect(&Gpi2);
    AcpiGpioEventsFree(&Gpi2);
    CHECK(HostPoolAllocations == HostPoolFrees, "%u allocations, %u frees", HostPoolAllocations, HostPoolFrees);

    Scenario = "no _AEI";
    ResetRecords();
    AcpiGpioEventsConnect(&Gpi3);
    CHECK(ConnectionCount == 0 && RegistrationCount == 0 && GsivAllocations == 0 && Gpi3.GpioEvents == NULL,
          "controller without _AEI: %d connections", ConnectionCount);
    AcpiGpioEventsDisconnect(&Gpi3);
    AcpiGpioEventsFree(&Gpi3);
    CHECK(HostPoolAllocations == HostPoolFrees, "%u allocations, %u frees", HostPoolAllocations, HostPoolFrees);

    Scenario = "connect failure";
    ResetRecords();
    FailConnection = 2;
    AcpiGpioEventsConnect(&Gpio);
    CHECK(ConnectionCount == 5, "%d connection attempts, expected 5", ConnectionCount);
    AcpiGpioEventsDisconnect(&Gpio);
    CHECK(Disconnections == 4, "%d disconnections, expected only the 4 connected interrupts", Disconnections);
    FailConnection = 0;
    AcpiGpioEventsConnect(&Gpio);
    CHECK(ConnectionCount == 10, "the restart did not retry the interrupt that failed to connect: %d", ConnectionCount);
    AcpiGpioEventsDisconnect(&Gpio);
    CHECK(Disconnections == 9, "%d disconnections", Disconnections);
    AcpiGpioEventsFree(&Gpio);

    Scenario = "GSIV failure";
    ResetRecords();
    FailGsivAllocation = 3;
    AcpiGpioEventsConnect(&Gpio);
    CHECK(ConnectionCount == 4 && RegistrationCount == 4, "pin without a GSIV: %d connections, %d registrations",
          ConnectionCount, RegistrationCount);
    CHECK(RegistrationOf(0x10) < 0, "the pin whose GSIV failed was registered");
    CHECK(Fire(0x59) && Fire(0x1234), "the other pins are not handled");
    AcpiGpioEventsDisconnect(&Gpio);
    CHECK(Disconnections == 4, "%d disconnections", Disconnections);
    AcpiGpioEventsFree(&Gpio);
    CHECK(HostPoolAllocations == HostPoolFrees, "%u allocations, %u frees", HostPoolAllocations, HostPoolFrees);

    CHECK(AcpiTerminate() == AE_OK, "terminate");
    return HOST_CHECK_DONE();
}
