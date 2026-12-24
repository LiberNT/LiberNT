/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Sleep types of every shape, and sleep methods that write down their order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "SLEEP001", 1)
{
    Name (ORD, Zero)
    Name (\_S1, Package () { 0x01, 0x01, Zero, Zero })
    Name (\_S3, Package () { 0x02, 0x03, Zero, Zero })
    Name (\_S4, Package () { 0x04, 0x04, Zero, Zero })
    Name (\_S5, Package () { 0x05, 0x06, Zero, Zero })
    Name (SONE, Package () { 0x0203 })
    Name (SBIG, Package () { 0x08, Zero })
    Name (SBIB, Package () { Zero, 0x08 })
    Name (STXT, Package () { "off", Zero })
    Name (SNIL, Package () { })
    Name (SINT, 0x05)
    Method (NOTE, 1) { ORD = (ORD << 8) | Arg0 }
    Method (\_TTS, 1) { NOTE (0xFF) }
    Name (FAIL, Zero)
    Method (\_PTS, 1)
    {
        NOTE (0x50 + Arg0)
        If (FAIL) { Store (DerefOf (Index (SNIL, 0x05)), ORD) }
    }
    Method (\_WAK, 1) { NOTE (0x70 + Arg0) Return (Package () { Zero, Zero }) }
    Scope (\_SI)
    {
        Method (_SST, 1) { NOTE (0x60 + Arg0) }
    }

    Name (STAA, One)
    Name (STAB, One)
    Name (STAC, One)
    Scope (\_SB)
    {
        /* Listed against their resource order */
        PowerResource (PWRB, 0, 2)
        {
            Method (_STA) { Return (STAB) }
            Method (_ON) { NOTE (0xB1) STAB = One }
            Method (_OFF) { NOTE (0xB0) STAB = Zero }
        }
        PowerResource (PWRA, 0, 1)
        {
            Method (_STA) { Return (STAA) }
            Method (_ON) { NOTE (0xA1) STAA = One }
            Method (_OFF) { NOTE (0xA0) STAA = Zero }
        }
        PowerResource (PWRC, 0, 3)
        {
            Method (_STA) { Return (STAC) }
            Method (_ON) { NOTE (0xC1) STAC = One }
            Method (_OFF) { NOTE (0xC0) STAC = Zero }
        }
        Device (LNKA)
        {
            Name (_HID, EisaId ("PNP0C0F"))
            Name (NOW, ResourceTemplate () { IRQ (Level, ActiveLow, Shared) { 10 } })
            Method (_CRS) { Return (NOW) }
            Method (_SRS, 1) { NOTE (0xD1) NOW = Arg0 }
        }
        Device (LNKB)
        {
            Name (_HID, EisaId ("PNP0C0F"))
            Name (_CRS, ResourceTemplate () { IRQ (Level, ActiveLow, Shared) { 11 } })
        }
    }
}
