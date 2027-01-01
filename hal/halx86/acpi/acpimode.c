/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Moving the firmware from legacy mode to ACPI mode
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#ifndef HALP_ACPI_HOST
#include <hal.h>
#include <debug.h>
#endif

#define HALP_ACPI_SCI_EN            0x0001
#define HALP_ACPI_MODE_WAIT_MS      3000
#define HALP_ACPI_SYSTEM_IO         1
#define HALP_ACPI_LAST_PORT         0xFFFF

static
BOOLEAN
HalpAcpiSciEnabled(
    _In_ ULONG Pm1aControlPort)
{
    return (READ_PORT_USHORT((PUSHORT)(ULONG_PTR)Pm1aControlPort) & HALP_ACPI_SCI_EN) != 0;
}

BOOLEAN
NTAPI
HalpAcpiSwitchToAcpiMode(
    _In_ ULONG SmiCommandPort,
    _In_ UCHAR AcpiEnableValue,
    _In_ UCHAR AcpiDisableValue,
    _In_ ULONG Pm1aControlPort,
    _In_ BOOLEAN HardwareReduced)
{
    ULONG Waited;

    if (HardwareReduced || SmiCommandPort == 0 || (AcpiEnableValue == 0 && AcpiDisableValue == 0))
        return TRUE;

    if (Pm1aControlPort == 0)
        return FALSE;

    if (HalpAcpiSciEnabled(Pm1aControlPort))
        return TRUE;

    WRITE_PORT_UCHAR((PUCHAR)(ULONG_PTR)SmiCommandPort, AcpiEnableValue);

    for (Waited = 0; Waited < HALP_ACPI_MODE_WAIT_MS; Waited++)
    {
        if (HalpAcpiSciEnabled(Pm1aControlPort))
            return TRUE;
        KeStallExecutionProcessor(1000);
    }

    return HalpAcpiSciEnabled(Pm1aControlPort);
}

BOOLEAN
NTAPI
HalpAcpiEnterAcpiModeFromFadt(
    _In_ PFADT Fadt)
{
    ULONG Pm1aControlPort;
    BOOLEAN HardwareReduced;

    ASSERT(Fadt != NULL);

    if (Fadt->Header.Length < RTL_SIZEOF_THROUGH_FIELD(FADT, pm1a_ctrl_blk_io_port))
        return TRUE;

    Pm1aControlPort = Fadt->pm1a_ctrl_blk_io_port;
    HardwareReduced = Fadt->Header.Length >= RTL_SIZEOF_THROUGH_FIELD(FADT, flags) &&
                      (Fadt->flags & ACPI_HW_REDUCED_ACPI) != 0;
    if (HardwareReduced)
        return TRUE;

    if (Fadt->Header.Length >= RTL_SIZEOF_THROUGH_FIELD(FADT, x_pm1a_ctrl_blk) &&
        Fadt->x_pm1a_ctrl_blk.Address.QuadPart != 0)
    {
        if (Fadt->x_pm1a_ctrl_blk.AddressSpaceID != HALP_ACPI_SYSTEM_IO)
        {
            /* TODO: switch to ACPI mode through a PM1a control block in memory space */
            DPRINT1("HAL: PM1a control block in address space %u, ACPI mode left to the ACPI driver\n",
                    Fadt->x_pm1a_ctrl_blk.AddressSpaceID);
            return TRUE;
        }
        if (Fadt->x_pm1a_ctrl_blk.BitOffset != 0 ||
            (ULONGLONG)Fadt->x_pm1a_ctrl_blk.Address.QuadPart > HALP_ACPI_LAST_PORT - 1)
        {
            DPRINT1("HAL: unusable X_PM1a_CNT_BLK port %I64x bit offset %u\n",
                    Fadt->x_pm1a_ctrl_blk.Address.QuadPart, Fadt->x_pm1a_ctrl_blk.BitOffset);
            return FALSE;
        }
        Pm1aControlPort = (ULONG)Fadt->x_pm1a_ctrl_blk.Address.QuadPart;
    }

    if (Fadt->Header.Length < RTL_SIZEOF_THROUGH_FIELD(FADT, pm1_ctrl_len) || Fadt->pm1_ctrl_len < sizeof(USHORT))
    {
        DPRINT1("HAL: PM1_CNT_LEN does not cover the PM1a control register\n");
        return FALSE;
    }

    if (Pm1aControlPort > HALP_ACPI_LAST_PORT - 1 || Fadt->smi_cmd_io_port > HALP_ACPI_LAST_PORT)
    {
        DPRINT1("HAL: unusable PM1a_CNT port %lx or SMI_CMD port %lx\n", Pm1aControlPort, Fadt->smi_cmd_io_port);
        return FALSE;
    }

    return HalpAcpiSwitchToAcpiMode(Fadt->smi_cmd_io_port,
                                    Fadt->acpi_on_value,
                                    Fadt->acpi_off_value,
                                    Pm1aControlPort,
                                    HardwareReduced);
}
