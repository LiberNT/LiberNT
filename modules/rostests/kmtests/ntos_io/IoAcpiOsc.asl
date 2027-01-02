/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Record _OSC calls and supply different replies to each PCI host bridge
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "OSCTEST", 1)
{
    Scope (\_SB)
    {
        Name (OLOG, Buffer (1020) {})
        Name (OPHS, Zero)
        Method (_INI) { OPHS = One }
        Device (OSCT)
        {
            Name (_HID, "LNTO0001")
            Method (OSLG)
            {
#ifdef PLUG_TEST
#ifdef REPLUG_TEST
                OLOG[1] = 3
#else
                OLOG[1] = 2
#endif
#endif
                Return (OLOG)
            }
            Method (_INI)
            {
                OPHS = 2
#ifdef NATIVE_SLOT
                OLOG[2] = One
#endif
#ifdef FIRMWARE_SLOT
                OLOG[2] = 2
#endif
            }
#ifdef PLUG_TEST
            OperationRegion (DREG, SystemIO, 0x505, 1)
            Field (DREG, ByteAcc, NoLock, Preserve) { DBUG, 8 }
            Name (NUMB, Zero)
            Method (STEP, 0, Serialized)
            {
                NUMB++
                DBUG = NUMB
                Return (OLOG)
            }
#endif
        }

        Method (OSAV, 5, Serialized)
        {
            Local0 = Arg4 * 68
            CreateByteField (OLOG, Local0, NCAL)
            CreateByteField (OLOG, Local0 + 3, PHAS)
            PHAS = OPHS
            If (NCAL < 4)
            {
                Local0 += 4 + NCAL * 16
                CreateByteField (OLOG, Local0, REVS)
                CreateByteField (OLOG, Local0 + 1, DCNT)
                CreateByteField (OLOG, Local0 + 2, BLEN)
                CreateByteField (OLOG, Local0 + 3, GUID)
                REVS = Arg1
                DCNT = Arg2
                BLEN = SizeOf (Arg3)
                If (Arg0 == ToUUID ("0811B06E-4A27-44F9-8D60-3CBBC22E7B48")) { GUID = One }
                If (Arg0 == ToUUID ("33DB4D5B-1FF7-401C-9657-7441C03DD766")) { GUID = 2 }
                CreateDWordField (OLOG, Local0 + 4, STAT)
                CreateDWordField (OLOG, Local0 + 8, SUPP)
                CreateDWordField (Arg3, 0, CDW1)
                CreateDWordField (Arg3, 4, CDW2)
                STAT = CDW1
                SUPP = CDW2
                If (SizeOf (Arg3) >= 12)
                {
                    CreateDWordField (OLOG, Local0 + 12, CTRL)
                    CreateDWordField (Arg3, 8, CDW3)
                    CTRL = CDW3
                    If (Arg4 == 1 && (CDW2 & 0x16) != 0x16) { CDW3 &= 0x1C CDW1 |= 0x10 }
                    If (Arg4 == 2 && CDW3) { CDW3 = Zero CDW1 |= 0x10 }
                    If (Arg4 == 3) { CDW1 |= 2 }
                    If (Arg4 == 7) { CDW3 &= 0x14 CDW1 |= 0x10 }
                    If (Arg4 == 8) { CDW3 &= 0x11 CDW1 |= 0x10 }
                    If (Arg4 == 9) { CDW3 &= 0x05 CDW1 |= 0x10 }
                    If (Arg4 == 10) { CDW3 &= 0x1D CDW1 |= 0x10 }
                    If (Arg4 == 11) { CDW3 &= 0x1C CDW1 |= 0x10 }
                    If (Arg4 == 12) { CDW3 &= 0x19 CDW1 |= 0x10 }
                    If (Arg4 == 13) { CDW3 &= 0x0D CDW1 |= 0x10 }
                    If (Arg4 == 14) { CDW3 &= 0x08 CDW1 |= 0x10 }
                    If (Arg4 == 5) { If (CDW3 != (CDW3 & 0x15)) { CDW3 &= 0x15 CDW1 |= 0x10 } }
                }
            }
            NCAL++
            If (Arg4 == 4) { Return (Buffer (4) {}) }
            Return (Arg3)
        }

        Method (_OSC, 4, Serialized)
        {
            If (Arg0 != ToUUID ("0811B06E-4A27-44F9-8D60-3CBBC22E7B48"))
            {
                CreateDWordField (Arg3, 0, ERRS)
                ERRS |= 4
                Return (Arg3)
            }
            Return (OSAV (Arg0, Arg1, Arg2, Arg3, Zero))
        }

        Method (OMRK, 2, Serialized)
        {
            Local0 = Arg0 * 68
            CreateByteField (OLOG, Local0, NCAL)
            CreateByteField (OLOG, Local0 + Arg1, MARK)
            If (!MARK) { MARK = NCAL + One }
        }

        Device (ORB1)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xC1)
            Name (_BBN, 0xC1)
            Method (_INI) { OMRK (1, One) }
            Method (_CRS)
            {
                OMRK (1, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xC1, 0xC1, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 1)) }
        }

        Device (ORB2)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xC2)
            Name (_BBN, 0xC2)
            Method (_INI) { OMRK (2, One) }
            Method (_CRS)
            {
                OMRK (2, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xC2, 0xC2, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 2)) }
        }

        Device (ORB3)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xC3)
            Name (_BBN, 0xC3)
            Method (_INI) { OMRK (3, One) }
            Method (_CRS)
            {
                OMRK (3, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xC3, 0xC3, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 3)) }
        }

        Device (ORB4)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xC4)
            Name (_BBN, 0xC4)
            Method (_INI) { OMRK (4, One) }
            Method (_CRS)
            {
                OMRK (4, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xC4, 0xC4, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 4)) }
        }

        Device (ORB5)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xC5)
            Name (_BBN, 0xC5)
            Method (_INI) { OMRK (5, One) }
            Method (_CRS)
            {
                OMRK (5, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xC5, 0xC5, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 5)) }
        }

        Device (ORB7)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xC7)
            Name (_BBN, 0xC7)
            Method (_INI) { OMRK (7, One) }
            Method (_CRS)
            {
                OMRK (7, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xC7, 0xC7, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 7)) }
        }

        Device (ORB8)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xC8)
            Name (_BBN, 0xC8)
            Method (_INI) { OMRK (8, One) }
            Method (_CRS)
            {
                OMRK (8, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xC8, 0xC8, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 8)) }
        }

        Device (ORB9)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xC9)
            Name (_BBN, 0xC9)
            Method (_INI) { OMRK (9, One) }
            Method (_CRS)
            {
                OMRK (9, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xC9, 0xC9, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 9)) }
        }

        Device (ORBA)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xCA)
            Name (_BBN, 0xCA)
            Method (_INI) { OMRK (10, One) }
            Method (_CRS)
            {
                OMRK (10, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xCA, 0xCA, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 10)) }
        }

        Device (ORBB)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xCB)
            Name (_BBN, 0xCB)
            Method (_INI) { OMRK (11, One) }
            Method (_CRS)
            {
                OMRK (11, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xCB, 0xCB, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 11)) }
        }

        Device (ORBC)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xCC)
            Name (_BBN, 0xCC)
            Method (_INI) { OMRK (12, One) }
            Method (_CRS)
            {
                OMRK (12, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xCC, 0xCC, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 12)) }
        }

        Device (ORBD)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xCD)
            Name (_BBN, 0xCD)
            Method (_INI) { OMRK (13, One) }
            Method (_CRS)
            {
                OMRK (13, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xCD, 0xCD, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 13)) }
        }

        Device (ORBE)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xCE)
            Name (_BBN, 0xCE)
            Method (_INI) { OMRK (14, One) }
            Method (_CRS)
            {
                OMRK (14, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xCE, 0xCE, 0, 1) })
            }
            Method (_OSC, 4, Serialized) { Return (OSAV (Arg0, Arg1, Arg2, Arg3, 14)) }
        }

        Device (ORB6)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (_CID, EisaId ("PNP0A03"))
            Name (_UID, 0xC6)
            Name (_BBN, 0xC6)
            Method (_INI) { OMRK (6, One) }
            Method (_CRS)
            {
                OMRK (6, 2)
                Return (ResourceTemplate () { WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0xC6, 0xC6, 0, 1) })
            }
        }
    }
}
