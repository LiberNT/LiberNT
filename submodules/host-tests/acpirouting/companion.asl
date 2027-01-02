/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI namespace scopes and removable ACPI children
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "PCISCOPE", 1)
{
    Scope (\_SB)
    {
        Device (PCI0)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Device (BASE) { Name (_HID, "LBR5400") }
            Device (PORT)
            {
                Method (_ADR) { Return (0x000F0000) }
                Device (CHZ0) { Name (_HID, "LBR5401") Name (_UID, 7) }
                Device (CHA0)
                {
                    Name (_HID, "LBR5402")
                    Name (STAT, 0x0F)
                    Method (_STA) { Return (STAT) }
                    Method (_EJ0, 1) { STAT = Zero }
                }
                Device (CHM0) { Name (_HID, "LBR5401") Name (_UID, 3) }
                Device (CARD)
                {
                    Name (_ADR, Zero)
                    Name (STAT, 0x0F)
                    Method (_STA) { Return (STAT) }
                    Method (_EJ0, 1) { STAT = Zero }
                    Device (CHD0) { Name (_HID, "LBR5402") }
                }
            }
            Device (DUP0)
            {
                Name (_ADR, 0x000F0000)
                Device (CHD1) { Name (_HID, "LBR5403") }
            }
            Device (NONE)
            {
                Name (_ADR, 0x000E0000)
                Device (CHD2) { Name (_HID, "LBR5404") }
            }
        }
    }
}
