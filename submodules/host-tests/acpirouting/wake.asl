/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Devices that write down what they are told about waking the system
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "WAKE0001", 1)
{
    Name (ORD, Zero)
    Name (FAIL, Zero)
    Name (SNIL, Package () { })
    Method (NOTE, 1) { ORD = (ORD << 8) | Arg0 }
    /* 1 e sss ddd */
    Method (TOLD, 3) { NOTE (0x80 + (Arg0 << 6) + (Arg1 << 3) + Arg2) }

    Scope (\_GPE)
    {
        Method (_L0D) { }
        Device (GPEB) { Name (_HID, "LNTK0001") }
    }
    Scope (\_SB)
    {
        PowerResource (PWRW, 0, 0)
        {
            Name (STAT, Zero)
            Method (_STA) { Return (STAT) }
            Method (_ON)
            {
                NOTE (0x11)
                If (FAIL) { Store (DerefOf (Index (SNIL, 0x05)), ORD) }
                STAT = One
            }
            Method (_OFF) { NOTE (0x10) STAT = Zero }
        }
        PowerResource (PWRD, 0, 1)
        {
            Name (STAT, One)
            Method (_STA) { Return (STAT) }
            Method (_ON) { NOTE (0x13) STAT = One }
            Method (_OFF) { NOTE (0x12) STAT = Zero }
        }
        Device (DEEP)
        {
            Name (_HID, "LNTK0002")
            Name (_PRW, Package () { 0x0D, 3, PWRW })
            Name (_S3W, 3)
            Method (_DSW, 3) { TOLD (Arg0, Arg1, Arg2) }
        }
        Device (LIGT)
        {
            Name (_HID, "LNTK0003")
            Name (_PRW, Package () { 0x0E, One })
            Name (_S1W, 3)
            Method (_DSW, 3) { TOLD (Arg0, Arg1, Arg2) }
        }
        Device (OLDW)
        {
            Name (_HID, "LNTK0004")
            Name (_PRW, Package () { 0x0D, 4 })
            Method (_PSW, 1) { NOTE (0x20 + Arg0) }
        }
        Device (POWR)
        {
            Name (_HID, "LNTK0005")
            Name (_PRW, Package () { 0x0D, 3, PWRW })
            Name (_PR0, Package () { PWRD })
            Name (_PR3, Package () { PWRD })
            Name (_S3W, 3)
            Method (_DSW, 3) { TOLD (Arg0, Arg1, Arg2) }
        }
        Device (HOST)
        {
            Name (_HID, "LNTK0006")
            Name (_PRW, Package () { 0x0D, 4 })
            Method (_DSW, 3) { TOLD (Arg0, Arg1, Arg2) }
        }
        Device (NONE) { Name (_HID, "LNTK0007") }
        Device (NOEV) { Name (_HID, "LNTK0008") Name (_PRW, Package () { 0x55, 3 }) }
        Device (BIGE) { Name (_HID, "LNTK0009") Name (_PRW, Package () { 0x1000D, 3 }) }
        Device (ONEE) { Name (_HID, "LNTK000A") Name (WHAT, Package () { 0x0D }) Method (_PRW) { Return (WHAT) } }
        Device (TEXT) { Name (_HID, "LNTK000B") Name (WHAT, Package () { "GPE", 3 }) Method (_PRW) { Return (WHAT) } }
        Device (STAT) { Name (_HID, "LNTK000C") Name (WHAT, Package () { 0x0D, "S3" }) Method (_PRW) { Return (WHAT) } }
        Device (NUMB) { Name (_HID, "LNTK000D") Name (WHAT, 0x0D) Method (_PRW) { Return (WHAT) } }
        Device (FARG) { Name (_HID, "LNTK000E") Name (_PRW, Package () { Package () { \_GPE.GPEB, 0x02 }, 3 }) }
        Device (HALF) { Name (_HID, "LNTK000F") Name (WHAT, Package () { Package () { \_GPE.GPEB }, 3 }) Method (_PRW) { Return (WHAT) } }
        Device (FAIP)
        {
            Name (_HID, "LNTK0010")
            Method (_PRW) { Return (DerefOf (Index (SNIL, 0x05))) }
        }
    }
}
