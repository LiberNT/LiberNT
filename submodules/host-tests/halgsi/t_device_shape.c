/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The HAL keeps the line shape an ACPI device interrupt descriptor declares for its GSI
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "hal/halx86/generic/gsihints.c"
#include <hostrt.h>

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

    return HOST_CHECK_DONE();
}
