/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Firmware table access through the standalone HAL dispatch table
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "bus.h"
#include <libernt/drivers/acpi/acpi.h>

PVOID
LbpFirmwareTable(ULONG Index)
{
    /* The standalone dispatch slot can return one table per signature. */
    static const ULONG Signatures[] = {
        DSDT_SIGNATURE, SSDT_SIGNATURE, FADT_SIGNATURE, APIC_SIGNATURE, MCFG_SIGNATURE, HPET_SIGNATURE,
        DBGP_SIGNATURE, XSDT_SIGNATURE, RSDT_SIGNATURE, SRAT_SIGNATURE, BGRT_SIGNATURE, SBST_SIGNATURE,
        WDRT_SIGNATURE, WAET_SIGNATURE, BOOT_SIGNATURE, PSDT_SIGNATURE
    };
    PVOID Table;
    ULONG I;

    if (!HalGetCachedAcpiTable)
        return NULL;
    for (I = 0; I < RTL_NUMBER_OF(Signatures); I++)
    {
        Table = HalGetCachedAcpiTable(Signatures[I], NULL, NULL);
        if (Table && !Index--)
            return Table;
    }
    return NULL;
}
