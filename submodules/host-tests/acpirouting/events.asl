/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     General-purpose event methods and device initialization of ACPI 6.6
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "EVENTS01", 1)
{
    Name (TRCE, Buffer (16) {})
    Name (TCNT, Zero)
    Method (TRAC, 1, Serialized)
    {
        TRCE [TCNT] = Arg0
        TCNT++
    }
    Method (_INI) { TRAC (1) }
    Name (LVLC, Zero)
    Name (EDGC, Zero)
    Scope (\_GPE)
    {
        Method (_L01) { LVLC++ }
        Method (_E02) { EDGC++ }
        Method (_L13) { LVLC += 0x100 }
        Method (_LZZ) { LVLC += 0x10000 }
    }
    Scope (\_SB)
    {
        Method (_INI) { TRAC (2) }
        Device (DEVA)
        {
            Name (_HID, "LBR0001")
            Method (_INI) { TRAC (3) }
            Device (CHLD)
            {
                Name (_ADR, Zero)
                Method (_STA) { TRAC (4) Return (0x0F) }
                Method (_INI) { TRAC (5) }
            }
        }
        Device (DEVB)
        {
            Name (_HID, "LBR0002")
            Method (_STA) { TRAC (6) Return (Zero) }
            Method (_INI) { TRAC (0xF0) }
            Device (CHLD)
            {
                Name (_ADR, Zero)
                Method (_INI) { TRAC (0xF1) }
            }
        }
        Device (DEVC)
        {
            Name (_HID, "LBR0003")
            Method (_STA) { TRAC (7) Return (0x08) }
            Method (_INI) { TRAC (0xF2) }
            Device (CHLD)
            {
                Name (_ADR, Zero)
                Method (_INI) { TRAC (0xF3) }
            }
        }
        Device (EC0)
        {
            Name (_HID, EisaId ("PNP0C09"))
            Name (QLOG, Zero)
            Method (_Q12) { QLOG = (QLOG << 8) | 0x12 }
            Method (_QAF) { QLOG = (QLOG << 8) | 0xAF }
        }
        Device (WAKE) { Name (_HID, "LBR0004") }
    }
}
