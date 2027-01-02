/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Slots whose devices come, go and refuse to go
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "SLOT0001", 1)
{
    /* What _EJ0 was called with, and by which slot */
    Name (EJCT, Zero)

    Scope (\_SB)
    {
        Device (PCI0)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Device (PORT)
            {
                Name (_ADR, 0x00080000)
                Device (CARD)
                {
                    Name (_ADR, Zero)
                    Name (_SUN, 7)
                    Method (_EJ0, 1) { EJCT = 0x100 + Arg0 }
                }
                Device (KEEP)
                {
                    Name (_ADR, One)
                    Name (STAT, 0x0F)
                    Method (_STA) { Return (STAT) }
                    Method (_EJ0, 1) { EJCT = 0x200 + Arg0 }
                }
            }
            Device (DOCK)
            {
                Name (_ADR, 0x00090000)
                Name (_RMV, One)
                Name (_SUN, 0x1234)
            }
            Device (FIXD) { Name (_ADR, 0x000A0000) }
        }
        Device (BAYS)
        {
            Name (_HID, "LNTK0001")
            Name (STAT, 0x0F)
            Method (_STA) { Return (STAT) }
            Method (_EJ0, 1) { EJCT = 0x300 + Arg0 STAT = Zero }
        }
    }
}
