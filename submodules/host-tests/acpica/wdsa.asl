/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Table that device_check.asl loads at run time, shaped like the Surface RT's WDSA
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Built with: iasl -oa -tc wdsa.asl
 */

DefinitionBlock ("", "WDSA", 2, "MSHWDS", "ACTABL", 3)
{
    External (\_SB.I2C1, DeviceObj)

    Scope (\_SB.I2C1)
    {
        Device (ACMU)
        {
            Name (_HID, "MSHW0004")
            Name (_CID, "PNP0C50")
            Name (PRES, One)
            Method (_STA, 0, NotSerialized)
            {
                If (PRES)
                {
                    Return (0x0F)
                }
                Return (Zero)
            }
        }
        Device (ACM2)
        {
            Name (_HID, "MSHW0007")
            Method (_STA, 0, NotSerialized)
            {
                Return (Zero)
            }
        }
    }
}
