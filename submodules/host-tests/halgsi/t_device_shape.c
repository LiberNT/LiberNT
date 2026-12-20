/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HAL keeps the line shape an ACPI device interrupt descriptor declares for its GSI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hal/halx86/generic/gsihints.c"
#include <hostrt.h>

static void
CheckConflict(ULONG Gsi, UCHAR FirstPolarity, UCHAR FirstTrigger, UCHAR SecondPolarity, UCHAR SecondTrigger)
{
    BOOLEAN ActiveLow = FALSE;
    BOOLEAN Level = TRUE;

    HalpSetAcpiInterruptShape(Gsi, FirstPolarity, FirstTrigger);
    HalpSetAcpiInterruptShape(Gsi, SecondPolarity, SecondTrigger);
    HOST_CHECK_MSG(!HalpQueryAcpiDeviceRteHints(Gsi, &ActiveLow, &Level), "GSI %#x kept a conflicting hint", (unsigned)Gsi);
    HOST_CHECK(!ActiveLow);
    HOST_CHECK(Level);

    HalpSetAcpiInterruptShape(Gsi, FirstPolarity, FirstTrigger);
    HOST_CHECK_MSG(!HalpQueryAcpiDeviceRteHints(Gsi, &ActiveLow, &Level), "GSI %#x revived a conflicting hint", (unsigned)Gsi);
}

int main(void)
{
    BOOLEAN ActiveLow;
    BOOLEAN Level;

    HOST_CHECK(!HalpQueryAcpiDeviceRteHints(0x5c, &ActiveLow, &Level));

    HalpSetAcpiInterruptShape(0x5c, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_LEVEL);
    ActiveLow = TRUE;
    Level = FALSE;
    HOST_CHECK(HalpQueryAcpiDeviceRteHints(0x5c, &ActiveLow, &Level));
    HOST_CHECK(!ActiveLow);
    HOST_CHECK(Level);
    HOST_CHECK(!HalpQueryMadtRteHints(0x5c, &ActiveLow, &Level));

    HalpSetAcpiInterruptShape(0x5d, HAL_ACPI_POLARITY_LOW, HAL_ACPI_TRIGGER_EDGE);
    ActiveLow = FALSE;
    Level = TRUE;
    HOST_CHECK(HalpQueryAcpiDeviceRteHints(0x5d, &ActiveLow, &Level));
    HOST_CHECK(ActiveLow);
    HOST_CHECK(!Level);

    HalpSetAcpiInterruptShape(0x5e, HAL_ACPI_POLARITY_BOTH, HAL_ACPI_TRIGGER_EDGE);
    HOST_CHECK(!HalpQueryAcpiDeviceRteHints(0x5e, &ActiveLow, &Level));

    HalpSetAcpiInterruptShape(HAL_ACPI_MAX_GSI_PINS, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_LEVEL);
    HOST_CHECK(!HalpQueryAcpiDeviceRteHints(HAL_ACPI_MAX_GSI_PINS, &ActiveLow, &Level));

    HalpRegisterInterruptOverride(9, 9, 0x0f);
    HOST_CHECK(!HalpQueryAcpiDeviceRteHints(9, &ActiveLow, &Level));

    CheckConflict(0x5d, HAL_ACPI_POLARITY_LOW, HAL_ACPI_TRIGGER_EDGE, HAL_ACPI_POLARITY_BOTH, HAL_ACPI_TRIGGER_EDGE);
    CheckConflict(0x5e, HAL_ACPI_POLARITY_BOTH, HAL_ACPI_TRIGGER_EDGE, HAL_ACPI_POLARITY_LOW, HAL_ACPI_TRIGGER_EDGE);
    CheckConflict(0x5f, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_LEVEL, HAL_ACPI_POLARITY_LOW, HAL_ACPI_TRIGGER_LEVEL);
    CheckConflict(0x60, HAL_ACPI_POLARITY_LOW, HAL_ACPI_TRIGGER_LEVEL, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_LEVEL);
    CheckConflict(0x61, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_EDGE, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_LEVEL);
    CheckConflict(0x62, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_LEVEL, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_EDGE);

    HalpSetAcpiInterruptShape(0x5c, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_LEVEL);
    HOST_CHECK(HalpQueryAcpiDeviceRteHints(0x5c, &ActiveLow, &Level));
    HOST_CHECK(!ActiveLow);
    HOST_CHECK(Level);

    HalpSetAcpiInterruptShape(9, HAL_ACPI_POLARITY_HIGH, HAL_ACPI_TRIGGER_EDGE);
    HalpSetAcpiInterruptShape(9, HAL_ACPI_POLARITY_LOW, HAL_ACPI_TRIGGER_EDGE);
    HOST_CHECK(!HalpQueryAcpiDeviceRteHints(9, &ActiveLow, &Level));
    HOST_CHECK(HalpQueryMadtRteHints(9, &ActiveLow, &Level));
    HOST_CHECK(ActiveLow);
    HOST_CHECK(Level);

    return HOST_CHECK_DONE();
}
