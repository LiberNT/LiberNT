/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Optional QEMU PCI root SSDT for IoAcpiIoctl conversion checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT", "AMLTEST", 1)
{
    External (\_SB.PCI0, DeviceObj)
    Scope (\_SB.PCI0)
    {
        Name (LBTS, "LiberNT AML test")
        Method (TBUF, 0) { Local0 = 0x8877665544332211 Return (ToBuffer (Local0)) }
        Method (TSTR, 0) { Local0 = "ab" Return (ToBuffer (Local0)) }
        Method (TEND, 0) { Local0 = "" Return (ToBuffer (Local0)) }
        Method (TCOP, 0)
        {
            Local0 = Buffer () {0x61, 0x62}
            ToBuffer (Local0, Local1)
            Local1 [0] = 0x43
            Return (Local0)
        }
        Method (TNUM, 0) { Local0 = 27 Return (ToHexString (Local0)) }
        Method (THEX, 0) { Local0 = Buffer () {0, 0x0F, 0xF0} Return (ToHexString (Local0)) }
        Method (TNUL, 0) { Local0 = Buffer () {0x61, 0, 0x63} Return (ToString (Local0, Ones)) }
        Method (TZER, 0) { Local0 = Buffer () {0x61, 0, 0x63} Return (ToString (Local0, Zero)) }
        Method (TALL, 0) { Local0 = Buffer () {0x61, 0, 0x63} Return (ToString (Local0, 3)) }
        Method (TWID, 0) { Local0 = Buffer () {0x61, 0x62} Return (ToString (Local0, 0x100000001)) }
        Method (TEMT, 0) { Local0 = Zero Local1 = Buffer (Local0) {} Return (ToString (Local1, Ones)) }
        Method (TBAD, 0) { Local0 = Buffer () {0x61} Return (ToString (Local0, Ones)) }
        Method (TOOB, 0) { Local0 = Buffer () {0x61, 0} Return (ToString (Local0, 3)) }
        Method (TARG, 0) { Local0 = "ab" Return (ToString (Local0, One)) }
        Method (TSIZ, 0) { Local0 = One Return (SizeOf (Local0)) }
        Method (TTYP, 0) { Local0 = "ab" ToBuffer (Local0, Local1) Return (ObjectType (Local1)) }
        Method (TRES, 0)
        {
            Local0 = Buffer () {0x61, 0}
            Local1 = ToString (Local0, One)
            Return (ObjectType (Local1))
        }
        Method (TDST, 0)
        {
            Local0 = Buffer () {0x61, 0}
            Local1 = 7
            ToString (Local0, One, Local1)
            Return (ObjectType (Local1))
        }
        Method (TMTH, 0) { Return (ObjectType (TBAD)) }
    }
}
