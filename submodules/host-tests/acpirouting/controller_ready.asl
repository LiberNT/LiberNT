/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Embedded controllers whose _REG sleeps, with and without a region of their own space
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "ECREADY1", 1)
{
    Scope (\_SB)
    {
        Device (ECSH)
        {
            Name (_HID, EisaId ("PNP0C09"))
            Name (CALL, Zero)
            Name (STAT, Zero)
            Name (DONE, Zero)
            Name (CPUT, 71)
            Method (_REG, 2)
            {
                If (Arg0 == 3) { CALL++ STAT = Arg1 Sleep (200) DONE++ }
            }
            Method (TEMP) { If (STAT == One) { Return (0x0AAC + (CPUT * 10)) } Return (0x0B74) }
        }
        Device (ECRG)
        {
            Name (_HID, EisaId ("PNP0C09"))
            Name (CALL, Zero)
            Name (STAT, Zero)
            Name (DONE, Zero)
            OperationRegion (ERAM, EmbeddedControl, 0, 0xFF)
            Field (ERAM, ByteAcc, NoLock, Preserve) { FLAG, 8 }
            Method (_REG, 2)
            {
                If (Arg0 == 3) { CALL++ STAT = Arg1 Sleep (50) FLAG = One DONE++ }
            }
        }
        Device (ECNR)
        {
            Name (_HID, EisaId ("PNP0C09"))
        }
        Device (ECBD)
        {
            Name (_HID, EisaId ("PNP0C09"))
            Name (CALL, Zero)
            Method (_REG, 2) { CALL++ Local0 = One / Zero }
        }
        Device (GPIO)
        {
            Name (_HID, "LNTB0008")
            Name (CALL, Zero)
            Name (STAT, 0xFF)
            Name (DONE, Zero)
            OperationRegion (PINS, GeneralPurposeIO, 0, 1)
            Method (_REG, 2)
            {
                If (Arg0 == 8) { CALL++ Sleep (30) STAT = Arg1 DONE++ }
            }
        }
    }
}
