/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Sleep types of every shape, and sleep methods that write down their order
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "SLEEP001", 1)
{
    Name (ORD, Zero)
    Name (\_S5, Package () { 0x05, 0x06, Zero, Zero })
    Name (SONE, Package () { 0x0203 })
    Name (SBIG, Package () { 0x08, Zero })
    Name (SBIB, Package () { Zero, 0x08 })
    Name (STXT, Package () { "off", Zero })
    Name (SNIL, Package () { })
    Name (SINT, 0x05)
    Method (NOTE, 1) { ORD = (ORD << 8) | Arg0 }
    Method (\_TTS, 1) { NOTE (0xFF) }
    Method (\_PTS, 1) { NOTE (0x50 + Arg0) }
    Method (\_WAK, 1) { NOTE (0xFF) Return (Package () { Zero, Zero }) }
    Scope (\_SI)
    {
        Method (_SST, 1) { NOTE (0x60 + Arg0) }
    }
}
