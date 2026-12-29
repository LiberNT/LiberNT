/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preserve the completed prefix of an optional SSDT after a failed method call
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "MODTEST1", 1)
{
    External (\_SB.PCI0, DeviceObj)
    Scope (\_SB.PCI0)
    {
        Name (LBTS, "LiberNT MOD test")
        Name (UKV0, Zero)
        Method (UK00, 0) { Return (UKV0) }
        Method (UK01, 0) { Return (CondRefOf (UKAA)) }
        Method (UK02, 0) { Return (CondRefOf (\_SB.PCI0.UKAA.UKV1)) }
        Method (UK03, 0) { Return (CondRefOf (UKV2)) }
        Method (UK04, 0) { Return (CondRefOf (UKV3)) }
        Method (UK05, 0) { Return (CondRefOf (UKAB)) }
        Method (UK06, 0) { Return (CondRefOf (\_SB.PCI0.UKAB.UKV1)) }
        Device (UKAB)
        {
            Name (_HID, "LBR0003")
            Name (_STA, Zero)
            Name (UKV1, One)
        }
        UKV0 += One
        Device (UKAA)
        {
            Name (_HID, "LBR0004")
            Name (_STA, Zero)
            Name (UKV1, One)
            UKV0 += 2
            Method (UKME, 1)
            {
                Local0 = Buffer () {0xCA}
                Return (DerefOf (Local0 [Arg0]))
            }
            UKME (9)
            UKV0 += 4
        }
        UKV0 += 8
        Name (UKV2, One)
    }
    Scope (\_SB.PCI0)
    {
        UKV0 += 16
        Name (UKV3, One)
    }
}
