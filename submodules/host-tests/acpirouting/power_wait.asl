/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Power methods that sleep, on a power resource two devices share
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "PWRWAIT1", 1)
{
    Name (RON, Zero)
    Name (ROFF, Zero)
    Name (DON, Zero)
    Name (DOFF, Zero)
    Scope (\_SB)
    {
        PowerResource (PWRA, 0, 0)
        {
            Name (STAT, Zero)
            Method (_STA) { Return (STAT) }
            Method (_ON) { Sleep (10) STAT = One RON++ }
            Method (_OFF) { Sleep (5) STAT = Zero ROFF++ }
        }
        PowerResource (PWRF, 0, 0)
        {
            Name (STAT, Zero)
            Method (_STA) { Return (STAT) }
            Method (_ON) { STAT = One }
            Method (_OFF) { Stall (200) STAT = Zero }
        }
        Device (DEVF)
        {
            Name (_HID, "LBR0003")
            Name (_PR0, Package () { PWRF })
        }
        Device (DEVA)
        {
            Name (_HID, "LBR0001")
            Name (_PR0, Package () { PWRA })
            Method (_PS0) { Sleep (20) DON++ }
            Method (_PS3) { Sleep (40) DOFF++ }
        }
        Device (DEVB)
        {
            Name (_HID, "LBR0002")
            Name (_PR0, Package () { PWRA })
        }
    }
}
