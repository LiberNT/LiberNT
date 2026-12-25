/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Class code that AcpiGetObjectInfo reports for an Integer and a Package _CLS
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <acpi.h>
#include <accommon.h>
#include <stdio.h>
#include <string.h>
#include "class_code_aml.h"
#include "hostosl.h"

static unsigned Checks, Failures;
#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: check failed: %s: ", __FILE__, __LINE__, #e); printf(__VA_ARGS__); putchar('\n'); } } while (0)

static void CheckClassCode(const char *Path, const char *Expected)
{
    ACPI_HANDLE Device;
    ACPI_DEVICE_INFO *Info = NULL;
    ACPI_STATUS Status;

    Status = AcpiGetHandle(NULL, (ACPI_STRING)Path, &Device);
    CHECK(Status == AE_OK, "%s: %s", Path, AcpiFormatException(Status));
    if (ACPI_FAILURE(Status))
        return;
    Status = AcpiGetObjectInfo(Device, &Info);
    CHECK(Status == AE_OK, "%s: %s", Path, AcpiFormatException(Status));
    if (ACPI_FAILURE(Status))
        return;
    CHECK(Info->Valid & ACPI_VALID_CLS, "%s: no class code", Path);
    CHECK(Info->ClassCode.String != NULL && strcmp(Info->ClassCode.String, Expected) == 0,
          "%s: class code %s, expected %s", Path, Info->ClassCode.String ? Info->ClassCode.String : "(null)", Expected);
    ACPI_FREE(Info);
}

static void CheckPackage(const char *Path, UINT64 Class, UINT64 SubClass, UINT64 Interface)
{
    ACPI_BUFFER Buffer = { ACPI_ALLOCATE_BUFFER, NULL };
    ACPI_OBJECT *Object;
    ACPI_STATUS Status;

    Status = AcpiEvaluateObject(NULL, (ACPI_STRING)Path, NULL, &Buffer);
    CHECK(Status == AE_OK, "%s: %s", Path, AcpiFormatException(Status));
    if (ACPI_FAILURE(Status))
        return;
    Object = Buffer.Pointer;
    CHECK(Object->Type == ACPI_TYPE_PACKAGE && Object->Package.Count == 3, "%s: type %u count %u", Path,
          Object->Type, Object->Type == ACPI_TYPE_PACKAGE ? Object->Package.Count : 0);
    if (Object->Type == ACPI_TYPE_PACKAGE && Object->Package.Count == 3)
    {
        CHECK(Object->Package.Elements[0].Type == ACPI_TYPE_INTEGER && Object->Package.Elements[0].Integer.Value == Class,
              "%s: class 0x%llx", Path, (unsigned long long)Object->Package.Elements[0].Integer.Value);
        CHECK(Object->Package.Elements[1].Type == ACPI_TYPE_INTEGER && Object->Package.Elements[1].Integer.Value == SubClass,
              "%s: subclass 0x%llx", Path, (unsigned long long)Object->Package.Elements[1].Integer.Value);
        CHECK(Object->Package.Elements[2].Type == ACPI_TYPE_INTEGER && Object->Package.Elements[2].Integer.Value == Interface,
              "%s: interface 0x%llx", Path, (unsigned long long)Object->Package.Elements[2].Integer.Value);
    }
    ACPI_FREE(Buffer.Pointer);
}

int main(void)
{
    ACPI_STATUS Status;

    HostOslBuildTables(ClassCodeAml, NULL);
    CHECK(AcpiInitializeSubsystem() == AE_OK, "subsystem");
    CHECK(AcpiInitializeTables(NULL, 4, FALSE) == AE_OK, "tables");
    Status = AcpiLoadTables();
    CHECK(Status == AE_OK, "loading the table: %s", AcpiFormatException(Status));
    Status = AcpiInitializeObjects(ACPI_FULL_INITIALIZATION);
    CHECK(Status == AE_OK, "objects: %s", AcpiFormatException(Status));

    /* Windows RT 8.1 on the Surface RT reports ACPI\CLS_0004&SUBCLS_0003&PI_00 for HDAU
     * and ACPI\CLS_0003&SUBCLS_0000&PI_00 for GFXC (PnP dump of that machine) */
    CheckClassCode("\\_SB.HDAU", "040300");
    CheckClassCode("\\_SB.GFXC", "030000");
    CheckClassCode("\\_SB.MCLS", "040300");
    CheckClassCode("\\_SB.SATA", "010601");

    CheckPackage("\\_SB.HDAU._CLS", 0x04, 0x03, 0x00);
    CheckPackage("\\_SB.MCLS._CLS", 0x04, 0x03, 0x00);
    CheckPackage("\\_SB.SATA._CLS", 0x01, 0x06, 0x01);

    CheckClassCode("\\_SB.HDAU", "040300");

    CHECK(AcpiTerminate() == AE_OK, "terminate");
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
