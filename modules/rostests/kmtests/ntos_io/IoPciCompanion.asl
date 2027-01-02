/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI children of Q35 PCI functions at 00:0f.0 and 00:1d.0
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "PCICHILD", 1)
{
    External (\_SB.PCI0.S78, DeviceObj)
    External (\_SB.PCI0.SE8, DeviceObj)
    Scope (\_SB.PCI0.S78)
    {
        Device (CHZ0) { Name (_HID, "LBR5301") Name (_UID, 7) }
        Device (CHA0) { Name (_HID, "LBR5302") }
        Device (CHM0) { Name (_HID, "LBR5301") Name (_UID, 3) }
    }
    Scope (\_SB.PCI0.SE8)
    {
        Device (CHZ1) { Name (_HID, "LBR5303") Name (_UID, "B") }
        Device (CHA1) { Name (_HID, "LBR5304") }
        Device (CHM1) { Name (_HID, "LBR5303") Name (_UID, "A") }
    }
}
