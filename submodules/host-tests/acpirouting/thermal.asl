/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Thermal zones that share fans, with every kind of fan and the mistakes firmware makes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "THERMAL1", 1)
{
    Name (AON, Zero)
    Name (AOFF, Zero)
    Name (BON, Zero)
    Name (BOFF, Zero)
    Name (BDIV, One)
    Name (SINK, Zero)
    Name (CLVL, 0xFF)
    Name (DLVL, 0xFF)
    Name (GON, Zero)
    Name (GOFF, Zero)
    Name (PICK, Zero)
    Name (MODE, 0xFF)
    Name (NOIS, 0xFF)
    Name (WATT, 0xFF)
    Name (OMOD, 0xFF)
    Name (TMP0, 3000)
    Name (TMP1, 3000)
    Name (LOST, Zero)
    Name (COLD, Package () { "cold" })
    Name (TRIP, 3400)
    Scope (\_SB)
    {
        PowerResource (PFNA, 0, 0)
        {
            Name (STAT, Zero)
            Method (_STA) { Return (STAT) }
            Method (_ON) { Sleep (10) STAT = One AON++ }
            Method (_OFF) { STAT = Zero AOFF++ }
        }
        Device (FANA)
        {
            Name (_HID, EisaId ("PNP0C0B"))
            Name (_UID, One)
            Name (_PR0, Package () { PFNA })
        }
        Device (FANB)
        {
            Name (_HID, EisaId ("PNP0C0B"))
            Name (_UID, 2)
            Method (_PS0) { SINK = One / BDIV BON++ }
            Method (_PS3) { BOFF++ }
        }
        Device (FANC)
        {
            Name (_HID, EisaId ("PNP0C0B"))
            Name (_UID, 3)
            Name (_FIF, Package () { Zero, Zero, Zero, Zero })
            Name (_FPS, Package ()
            {
                Zero,
                Package () { 20, 2, 1000, 200, 500 },
                Package () { 90, Zero, 4000, 400, 900 },
                Package () { 50, One, 2500, 300, 700 }
            })
            Method (_FSL, 1) { CLVL = Arg0 }
        }
        Device (FAND)
        {
            Name (_HID, "LBR3404")
            Name (_CID, EisaId ("PNP0C0B"))
            Name (_UID, 4)
            Name (_FIF, Package () { Zero, One, 5, Zero })
            Method (_FSL, 1) { DLVL = Arg0 }
        }
        Device (CPUX)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, Zero)
        }
        Device (GPUX)
        {
            Name (_HID, "LBR0001")
            Method (_PS0) { GON++ }
            Method (_PS3) { GOFF++ }
        }

        ThermalZone (TZ00)
        {
            Method (_TMP) { Return (TMP0) }
            Name (_AC0, 3600)
            Method (_AC1) { Return (TRIP) }
            Name (_AL0, Package () { FANB })
            Name (_AL1, Package () { FANA })
            Name (_PSV, 3500)
            Name (_PSL, Package () { CPUX })
            Name (_CR3, 3750)
            Name (_HOT, 3800)
            Name (_CRT, 3900)
            Name (_TC1, 2)
            Name (_TC2, 3)
            Name (_TSP, 20)
            Name (_TZP, 50)
            Name (_MTL, 30)
            Method (_SCP, 3) { MODE = Arg0 NOIS = Arg1 WATT = Arg2 TRIP = 3450 }
        }
        ThermalZone (TZ01)
        {
            Method (_TMP) { If (LOST) { Return (DerefOf (COLD [Zero])) } Return (TMP1) }
            Name (_AC0, Zero)
            Name (_AC1, 3300)
            Name (_AL0, Package () { FANB })
            Name (_AL1, Package () { FANA, FANC, FAND })
            Name (_PSV, Zero)
            Name (_CRT, 0xFFFFFFFF)
            Method (_SCP, 1) { OMOD = Arg0 }
        }
        ThermalZone (TZ02)
        {
            Name (HOTT, Package () { "hot" })
            Method (_TMP) { Return (DerefOf (HOTT [Zero])) }
            Name (_AC0, 3300)
            Name (LSTG, Package () { GPUX })
            Name (LSTB, Package () { FANB, GPUX })
            Name (LSTX, Package () { FANB, 7 })
            Method (_AL0)
            {
                If (PICK == One) { Return (LSTB) }
                If (PICK == 2) { Return (LSTX) }
                Return (LSTG)
            }
        }
        ThermalZone (TZ03)
        {
            Method (_TMP) { Sleep (3) Return (3123) }
        }
    }
}
