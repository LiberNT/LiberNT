/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Conditionally loaded ACPI definition block
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "OEM1", 2, "LBRNT0", "DYNAMIC1", 1)
{
    External (\_SB.PCI0, DeviceObj)
    Scope (\_SB.PCI0)
    {
        Name (ZNUM, 0x4321)
        Method (ZDYN, 0) { Return (ZNUM + One) }
    }
}
