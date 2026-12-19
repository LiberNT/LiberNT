/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GeneralPurposeIo fields whose Connection() names a resource template defined later in the table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <acpi.h>
#include <accommon.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "forward_connection_aml.h"
#include "hostosl.h"

static unsigned Checks, Failures;
#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: check failed: %s: ", __FILE__, __LINE__, #e); printf(__VA_ARGS__); putchar('\n'); } } while (0)

/* The GPIO handler of \_SB.GPIO: ACPICA puts the field's Connection into the context before each access (evregion.c) */
static ACPI_CONNECTION_INFO Connection;
static UINT8 *SeenConnection;
static UINT16 SeenLength;
static UINT32 SeenPinIndex, SeenWidth;
static int Accesses;

static ACPI_STATUS GpioSetup(ACPI_HANDLE Region, UINT32 Function, void *HandlerContext, void **RegionContext)
{
    *RegionContext = HandlerContext;
    return AE_OK;
}

static ACPI_STATUS GpioHandler(UINT32 Function, ACPI_PHYSICAL_ADDRESS Address, UINT32 BitWidth, UINT64 *Value,
                               void *HandlerContext, void *RegionContext)
{
    ACPI_CONNECTION_INFO *Info = HandlerContext;
    UINT16 PinTable;

    Accesses++;
    SeenConnection = Info->Connection;
    SeenLength = Info->Length;
    SeenPinIndex = (UINT32)Address;
    SeenWidth = BitWidth;
    if (Info->Connection == NULL || Info->Length < 23 || Info->Connection[0] != ACPI_RESOURCE_NAME_GPIO)
        return AE_BAD_PARAMETER;
    if ((Function & ACPI_IO_MASK) == ACPI_READ)
    {
        memcpy(&PinTable, &Info->Connection[14], sizeof(PinTable));
        memcpy(Value, &Info->Connection[PinTable + 2 * Address], sizeof(UINT16));
        *Value &= 1;
    }
    return AE_OK;
}

static long ReadPin(const char *Method, ACPI_STATUS *Status)
{
    ACPI_OBJECT Result;
    ACPI_BUFFER Buffer = { sizeof(Result), &Result };
    UINT16 PinTable, Pin;

    Accesses = 0;
    SeenConnection = NULL;
    *Status = AcpiEvaluateObjectTyped(NULL, (ACPI_STRING)Method, NULL, &Buffer, ACPI_TYPE_INTEGER);
    if (ACPI_FAILURE(*Status) || Accesses != 1 || SeenConnection == NULL)
        return -1;
    memcpy(&PinTable, &SeenConnection[14], sizeof(PinTable));
    memcpy(&Pin, &SeenConnection[PinTable + 2 * SeenPinIndex], sizeof(Pin));
    if (SeenWidth != 1 || Result.Integer.Value != (Pin & 1))
        return -1;
    return Pin;
}

int main(void)
{
    ACPI_HANDLE Gpio;
    ACPI_STATUS Status;
    long Pin;

    HostOslBuildTables(ForwardConnectionAml, NULL);
    CHECK(AcpiInitializeSubsystem() == AE_OK, "subsystem");
    CHECK(AcpiInitializeTables(NULL, 4, FALSE) == AE_OK, "tables");
    Status = AcpiLoadTables();
    CHECK(Status == AE_OK, "loading the table: %s", AcpiFormatException(Status));
    CHECK(AcpiGetHandle(NULL, "\\_SB.GPIO", &Gpio) == AE_OK, "no \\_SB.GPIO");
    Status = AcpiInstallAddressSpaceHandler(Gpio, ACPI_ADR_SPACE_GPIO, GpioHandler, GpioSetup, &Connection);
    CHECK(Status == AE_OK, "GPIO handler: %s", AcpiFormatException(Status));
    Status = AcpiInitializeObjects(ACPI_FULL_INITIALIZATION);
    CHECK(Status == AE_OK, "objects: %s", AcpiFormatException(Status));

    Pin = ReadPin("\\_SB.GPIO.RBKW", &Status);
    CHECK(Pin == 0x10, "Connection to a template defined before the field: %s, pin %ld", AcpiFormatException(Status), Pin);

    Pin = ReadPin("\\_SB.GPIO.RLID", &Status);
    CHECK(Pin == 0x59, "Connection (\\_SB.LID.GMOD) defined after the field: %s, pin %ld", AcpiFormatException(Status), Pin);

    Pin = ReadPin("\\_SB.GPIO.RLI2", &Status);
    CHECK(Pin == 0x5A, "second field of the same Connection: %s, pin %ld", AcpiFormatException(Status), Pin);

    Pin = ReadPin("\\_SB.GPIO.RAIR", &Status);
    CHECK(Pin == 0x90, "Connection (\\_SB.I2C1.SNMU.GPIA) defined after the field: %s, pin %ld", AcpiFormatException(Status), Pin);

    Pin = ReadPin("\\_SB.GPIO.RLID", &Status);
    CHECK(Pin == 0x59, "second access: %s, pin %ld", AcpiFormatException(Status), Pin);

    Pin = ReadPin("\\_SB.GPIO.RMIS", &Status);
    CHECK(ACPI_FAILURE(Status) && Accesses == 0, "Connection to a name that is never defined reached the handler: %s",
          AcpiFormatException(Status));

    CHECK(AcpiTerminate() == AE_OK, "terminate");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
