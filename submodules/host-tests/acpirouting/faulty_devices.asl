/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Devices with an object that fails or has no meaning, each followed by a good one
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "FAULTDEV", 1)
{
    Method (FAIL, 1) { Return (One / Arg0) }
    Method (GIVE, 1) { Return (Arg0) }
    Scope (\_SB)
    {
        Name (IO80, Buffer () { 0x47, 0x01, 0x80, 0x00, 0x80, 0x00, 0x01, 0x01 })
        Name (IOTR, Buffer () { 0x47, 0x01, 0x80, 0x00, 0x80, 0x00, 0x01, 0x01, 0x47, 0x01, 0x84 })
        Name (IOSH, Buffer () { 0x47, 0x01, 0x80, 0x00, 0x80, 0x00, 0x01, 0x01, 0x87, 0x03, 0x00, 0x00, 0x0C, 0x01,
                                0x47, 0x01, 0x84, 0x00, 0x84, 0x00, 0x01, 0x01, 0x79, 0x00 })

        /* _CRS: a number, an error, nothing, without an end, cut off and with a short range between two ports */
        Device (CRSN) { Name (_HID, "LBR0001") Method (_CRS) { Return (GIVE (One)) } }
        Device (CRSF) { Name (_HID, "LBR0002") Method (_CRS) { Return (FAIL (Zero)) } }
        Device (CRSE) { Name (_HID, "LBR0003") Method (_CRS) { Return (GIVE (Buffer (Zero) {})) } }
        Device (CRSX) { Name (_HID, "LBR0004") Method (_CRS) { Return (GIVE (IO80)) } }
        Device (CRST) { Name (_HID, "LBR0005") Method (_CRS) { Return (GIVE (IOTR)) } }
        Device (CRSH) { Name (_HID, "LBR0006") Method (_CRS) { Return (GIVE (IOSH)) } }

        /* _STA: an error, a text and what they give when they work */
        Device (STAF) { Name (_HID, "LBR0011") Method (_STA) { Return (FAIL (Zero)) } }
        Device (STAT) { Name (_HID, "LBR0012") Method (_STA) { Return (GIVE ("text")) } }
        Device (STA0) { Name (_HID, "LBR0013") Name (_STA, Zero) }
        Device (STA1) { Name (_HID, "LBR0014") Name (_STA, 0x0F) }

        /* What names a device */
        Device (UIDF) { Name (_HID, "LBR0021") Method (_UID) { Return (FAIL (Zero)) } }
        Device (CIDF) { Name (_HID, "LBR0022") Method (_CID) { Return (FAIL (Zero)) } }
        Device (ADRF) { Name (_HID, "LBR0023") Method (_ADR) { Return (FAIL (Zero)) } Method (_RMV) { Return (FAIL (Zero)) } }
        Device (HIDF) { Method (_HID) { Return (FAIL (Zero)) } }

        /* _DEP says in which order to start devices. PINS has a region that nobody serves yet */
        Device (PINS)
        {
            Name (_HID, "LBR0031")
            OperationRegion (GPOR, GeneralPurposeIo, Zero, One)
        }
        Device (DEPG) { Name (_HID, "LBR0032") Name (_DEP, Package () { \_SB.PINS }) }
        Device (DEPM) { Name (_HID, "LBR0033") Name (_DEP, Package () { \_SB.NONE, "text", One }) }
        Device (DEPX) { Name (_HID, "LBR0034") Name (_DEP, Package () { \_SB.NONE, \_SB.PINS }) }
        Device (DEPF) { Name (_HID, "LBR0035") Method (_DEP) { Return (FAIL (Zero)) } }
        Device (DEPN) { Name (_HID, "LBR0036") Name (_DEP, One) }
        Device (DEPU) { Name (_HID, "LBR0037") Name (_DEP, Package () { Package () { \_SB.PINS } }) }

        /* Only the lower 16 bits of _SEG and the lower 8 bits of _BBN have a meaning */
        Device (PCIA)
        {
            Name (_HID, EisaId ("PNP0A03"))
            Name (_SEG, 0x10002)
            Name (_BBN, 0x180)
            Name (_CRS, ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0x80, 0x8F, 0, 0x10) })
        }
        Device (PCIF)
        {
            Name (_HID, EisaId ("PNP0A03"))
            Method (_BBN) { Return (FAIL (Zero)) }
            Name (MODE, Zero)
            Name (CALL, Zero)
            Method (_OSC, 4, Serialized)
            {
                CALL++
                CreateDWordField (Arg3, 0, STAT)
                CreateDWordField (Arg3, 4, SUPP)
                CreateDWordField (Arg3, 8, CTRL)
                If (MODE == 20 && (SUPP & 0x16) != 0x16) { CTRL &= 0x1C STAT |= 0x10 }
                If (MODE == 21) { CTRL &= 0x1C STAT |= 0x10 }
                If (MODE == 1) { CTRL = Zero STAT |= 0x10 }
                If (MODE == 2) { STAT |= 2 }
                If (MODE == 3) { Return (Buffer (8) {}) }
                If (MODE == 12 && (STAT & One)) { CTRL &= 0x10 STAT |= 0x10 }
                If (MODE == 13 && (STAT & One)) { CTRL &= 0x14 STAT |= 0x10 }
                If (MODE == 14 && (STAT & One)) { CTRL &= 0x11 STAT |= 0x10 }
                If (MODE == 15 && (STAT & One)) { CTRL &= 0x05 STAT |= 0x10 }
                If (MODE == 17 && (STAT & One)) { CTRL &= 0x15 STAT |= 0x10 }
                If (MODE == 18 && !(STAT & One)) { CTRL &= 0x15 STAT |= 0x10 }
                If (MODE == 19 && (STAT & One)) { CTRL &= 0x0D STAT |= 0x10 }
                If (!(STAT & One))
                {
                    If (MODE == 4) { STAT |= 4 }
                    If (MODE == 5) { STAT |= 8 }
                    If (MODE == 6) { Return (Zero) }
                    If (MODE == 7) { Return (Buffer (11) {}) }
                    If (MODE == 8) { CTRL = Zero STAT |= 0x10 }
                    If (MODE == 9) { CTRL = Ones }
                    If (MODE == 10) { Return (Buffer (16) {}) }
                    If (MODE == 16) { CTRL &= 0x14 STAT |= 0x10 }
                    If (MODE == 11) { CTRL &= 0x10 STAT |= 0x10 }
                }
                Return (Arg3)
            }
            Method (_CRS) { Return (GIVE (One)) }
            Name (_PRT, Package ()
            {
                Package () { 0xFFFF, 0, \_SB.NONE, 0 },
                Package () { 0x1FFFF, 0, 0, 33 },
                Package () { 0x2FFFF, 0, \_SB.LNKA, 0 }
            })
        }
        Device (LNKA) { Name (_HID, EisaId ("PNP0C0F")) Name (_CRS, ResourceTemplate () { Interrupt (ResourceConsumer, Level, ActiveLow, Shared) { 34 } }) }
        Device (LAST) { Name (_HID, "LBR0099") }
    }
}
