/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Optional QEMU SSDT with the thermal zone and the fans of the PoThermalFanSpeed test
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "THRMTST2", 1)
{
    Scope (\_SB)
    {
        Name (LBLV, Buffer (4) { 0xEE, 0xEE, 0xEE, 0xEE })

        /* One state for each trip point, listed out of order */
        Device (LBF0)
        {
            Name (_HID, EisaId ("PNP0C0B"))
            Name (_UID, 0x4C50)
            Name (_FIF, Package () { Zero, Zero, Zero, Zero })
            Name (_FPS, Package ()
            {
                Zero,
                Package () { 20, 2, 1000, 200, 500 },
                Package () { 90, Zero, 4000, 400, 900 },
                Package () { 50, One, 2500, 300, 700 }
            })
            Name (STAT, Package () { Zero, Zero, 1000 })
            Method (_FST) { STAT [1] = DerefOf (LBLV [0]) Return (STAT) }
            Method (_FSL, 1) { LBLV [0] = Arg0 }
        }

        /* Fine-grained control, with states that name trip points all the same */
        Device (LBF1)
        {
            Name (_HID, EisaId ("PNP0C0B"))
            Name (_UID, 0x4C51)
            Name (_FIF, Package () { Zero, One, 5, Zero })
            Name (_FPS, Package ()
            {
                Zero,
                Package () { 85, Zero, 4000, 400, 900 },
                Package () { 45, One, 2500, 300, 700 },
                Package () { 25, 2, 1000, 200, 500 }
            })
            Name (STAT, Package () { Zero, Zero, 1000 })
            Method (_FST) { STAT [1] = DerefOf (LBLV [1]) Return (STAT) }
            Method (_FSL, 1) { LBLV [1] = Arg0 }
        }

        /* A fan with a power resource, and one that has speeds as well */
        PowerResource (LBPA, 0, 0)
        {
            Name (STAT, Zero)
            Method (_STA) { Return (STAT) }
            Method (_ON) { STAT = One }
            Method (_OFF) { STAT = Zero }
        }
        PowerResource (LBPB, 0, 0)
        {
            Name (STAT, Zero)
            Method (_STA) { Return (STAT) }
            Method (_ON) { STAT = One }
            Method (_OFF) { STAT = Zero }
        }
        Device (LBF2)
        {
            Name (_HID, EisaId ("PNP0C0B"))
            Name (_UID, 0x4C52)
            Name (_PR0, Package () { LBPA })
        }
        Device (LBF3)
        {
            Name (_HID, EisaId ("PNP0C0B"))
            Name (_UID, 0x4C53)
            Name (_PR0, Package () { LBPB })
            Name (_FIF, Package () { Zero, Zero, Zero, Zero })
            Name (_FPS, Package ()
            {
                Zero,
                Package () { 60, Zero, 4000, 400, 900 },
                Package () { 35, One, 2500, 300, 700 }
            })
            Name (STAT, Package () { Zero, Zero, 1000 })
            Method (_FST) { STAT [1] = DerefOf (LBLV [2]) Return (STAT) }
            Method (_FSL, 1) { LBLV [2] = Arg0 }
        }

        ThermalZone (LBTF)
        {
            Name (TMPV, 0x0BB8)
            Name (_AC0, 3600)
            Name (_AC1, 3500)
            Name (_AC2, 3400)
            Name (_AL0, Package () { LBF0, LBF1, LBF2, LBF3 })
            Name (_AL1, Package () { LBF0, LBF1, LBF2, LBF3 })
            Name (_AL2, Package () { LBF0, LBF1 })
            Name (_CRT, 3999)
            Name (_TZP, Zero)
            Method (_TMP) { Return (TMPV) }
            Method (STMP, 1) { TMPV = Arg0 Notify (LBTF, 0x80) }
            Method (GLVL)
            {
                CreateDWordField (LBLV, Zero, LEVS)
                Return (LEVS)
            }
            Method (GPWR) { Return ((\_SB.LBPB.STAT << 8) | \_SB.LBPA.STAT) }
        }
    }
}
