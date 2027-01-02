/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Optional QEMU SSDT with the thermal zone and the fan of the PoThermalZone tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "THRMTST1", 1)
{
    External (\_SB.CPUS.C000, DeviceObj)
    External (\_SB.LBNO, IntObj)
    Scope (\_SB)
    {
        PowerResource (LBPF, 0, 0)
        {
            Name (STAT, Zero)
            Name (ONCT, Zero)
            Name (OFCT, Zero)
            Method (_STA) { Return (STAT) }
            Method (_ON) { Sleep (5) STAT = One ONCT++ }
            Method (_OFF) { STAT = Zero OFCT++ }
        }
        Device (LBFN)
        {
            Name (_HID, EisaId ("PNP0C0B"))
            Name (_UID, 0x4C42)
            Name (_PR0, Package () { LBPF })
        }
        ThermalZone (LBTZ)
        {
            Name (TMPV, 0x0BB8)
            Name (TPCT, Zero)
            Name (FAIL, Zero)
            Name (MODE, 0xFF)
            Name (SCCT, Zero)
            Name (_AC0, 0x0D04)
            Name (_AL0, Package () { LBFN })
            Name (_PSV, 0x0DAC)
            Name (_PSL, Package () { \_SB.CPUS.C000 })
            Name (_TC1, 1)
            Name (_TC2, 5)
            Name (_TSP, 2)
            Name (_HOT, 0x0F3C)
            Name (_CRT, 0x0F9F)
            Name (_TZP, Zero)
            Method (_TMP) { TPCT++ If (FAIL) { Return (\_SB.LBNO + One) } Return (TMPV) }
            Method (_SCP, 1) { MODE = Arg0 SCCT++ }
            Method (STMP, 1) { TMPV = Arg0 Notify (LBTZ, 0x80) }
            Method (SFAL, 1) { FAIL = Arg0 Notify (LBTZ, 0x80) }
            Method (GSCP) { Return ((SCCT << 8) | MODE) }
            Method (GFAN) { Return (\_SB.LBPF.STAT) }
            Method (GCNT) { Return ((\_SB.LBPF.ONCT << 16) | ((\_SB.LBPF.OFCT & 0xFF) << 8) | (TPCT & 0xFF)) }
        }
    }
}
