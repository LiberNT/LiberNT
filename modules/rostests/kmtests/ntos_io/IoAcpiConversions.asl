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
        Method (LCII, 0, Serialized)
        {
            Local0 = 0x1122
            Return (Concatenate (Local0, 0x3344))
        }
        Method (LCIS, 0, Serialized)
        {
            Local0 = One
            Return (Concatenate (Local0, "10"))
        }
        Method (LCIB, 0, Serialized)
        {
            Local0 = One
            Return (Concatenate (Local0, Buffer () {0xAB, 0xCD}))
        }
        Method (LCFX, 0, Serialized)
        {
            Local0 = One
            Return (Concatenate (Local0, "0xFE"))
        }
        Method (LCCX, 0, Serialized)
        {
            Local0 = 1
            Return (Concatenate (Local0, "12z"))
        }
        Method (LCSI, 0, Serialized)
        {
            Local0 = "ab"
            Return (Concatenate (Local0, 0xAC))
        }
        Method (LCSZ, 0, Serialized)
        {
            Local0 = "ab"
            Return (Concatenate (Local0, Zero))
        }
        Method (LCNF, 0, Serialized)
        {
            Local0 = "ab"
            Return (Concatenate (Local0, Ones))
        }
        Method (LCSS, 0, Serialized)
        {
            Local0 = "a"
            Concatenate (Local0, "b", Local0)
            Return (Local0)
        }
        Method (LCSB, 0, Serialized)
        {
            Local0 = "ab"
            Return (Concatenate (Local0, Buffer () {0xAB, 0xCD}))
        }
        Method (LCBT, 0, Serialized)
        {
            Local0 = Buffer () {0x61, 0x62, 0}
            Return (Concatenate ("X", Local0))
        }
        Method (LCTE, 0, Serialized)
        {
            Local0 = "ab"
            Return (Concatenate (Local0, Buffer () {65, 66, 0, 67}))
        }
        Method (LCBS, 0, Serialized)
        {
            Local0 = Buffer () {1}
            Return (Concatenate (Local0, "ab"))
        }
        Method (LCBI, 0, Serialized)
        {
            Local0 = Buffer () {1}
            Return (Concatenate (Local0, 2))
        }
        Method (LCBB, 0, Serialized)
        {
            Local0 = Buffer () {0, 0x79}
            Return (Concatenate (Local0, Buffer () {0xFF, 0}))
        }
        Method (LCSP, 0, Serialized)
        {
            Local0 = "P"
            Local1 = Package () {One}
            Return (Concatenate (Local0, Local1))
        }
        Method (LCRT, 0, Serialized)
        {
            Local0 = Buffer () {0x22, 8, 0, 0x79, 0}
            Local1 = Buffer () {0x22, 4, 0, 0x79, 0}
            Return (ConcatenateResTemplate (Local0, Local1))
        }
        Method (LCBE, 0, Serialized)
        {
            Local0 = Buffer () {0x79, 0}
            Return (ConcatenateResTemplate (Local0, Local0))
        }
        Method (LCRE, 0, Serialized)
        {
            Local0 = Buffer (Zero) {}
            Return (ConcatenateResTemplate (Local0, Local0))
        }
        Method (LCRB, 0, Serialized)
        {
            Local0 = Buffer () {0x79}
            Return (ConcatenateResTemplate (Local0, Local0))
        }
        Method (LMAT, 0, Serialized)
        {
            Local0 = Package () {0, 1, 2, 3}
            Return (Match (Local0, MGT, 1, MLE, 3, 0))
        }
        Method (LMEQ, 0, Serialized)
        {
            Local0 = Package () {0, 1, 2}
            Return (Match (Local0, MEQ, 2, MTR, 0, 1))
        }
        Method (LMLE, 0, Serialized)
        {
            Local0 = Package () {0, 1, 2, 4}
            Return (Match (Local0, MGE, 1, MLT, 3, 0))
        }
        Method (LMLT, 0, Serialized)
        {
            Local0 = Package () {0, 1, 9}
            Return (Match (Local0, MLT, 5, MGE, 1, 0))
        }
        Method (LMGT, 0, Serialized)
        {
            Local0 = Package () {0, 1, 9}
            Return (Match (Local0, MGT, 5, MGE, 9, 0))
        }
        Method (LMSK, 0, Serialized)
        {
            Local0 = Package () {0, 1, 2, 3}
            Return (Match (Local0, MGT, 1, MLT, 3, 3))
        }
        Method (LMBN, 0, Serialized)
        {
            Local0 = Package () {0, 1}
            Return (Match (Local0, MTR, 0, MTR, 0, 2))
        }
        Method (LMNH, 0, Serialized)
        {
            Local0 = Package () {1, 2}
            Return (Match (Local0, MTR, 0, MTR, 0, 0x100000000))
        }
        Method (LMCX, 0, Serialized)
        {
            Local0 = Package () {0x100000005, 1}
            Return (Match (Local0, MEQ, 5, MTR, 0, 0))
        }
        Method (LMHX, 0, Serialized)
        {
            Local0 = Package () {"10", 2}
            Return (Match (Local0, MEQ, 16, MTR, 0, 0))
        }
        Method (LMTB, 0, Serialized)
        {
            Local0 = Package () {0, "0", 1}
            Return (Match (Local0, MGE, 0, MTR, 0, 1))
        }
        Method (LMBU, 0, Serialized)
        {
            Local0 = Package () {Buffer () {0x13}}
            Return (Match (Local0, MEQ, 0x13, MTR, 0, 0))
        }
        Method (LMSP, 0, Serialized)
        {
            Local0 = Package (3) {Package () {1}}
            Return (Match (Local0, MTR, 0, MTR, 0, 0))
        }
        Method (LMNW, 0, Serialized)
        {
            Local0 = Package (3) {1}
            Return (Match (Local0, MEQ, 0, MTR, 0, 1))
        }
        Method (LMBF, 0, Serialized)
        {
            Local0 = Package () {Buffer () {0x10, 0xFF}, Buffer () {0x11}}
            Return (Match (Local0, MGE, Buffer () {0x11}, MTR, 0, 0))
        }
        Method (LMSR, 0, Serialized)
        {
            Local0 = Package () {"B", "AA", "BB"}
            Return (Match (Local0, MGT, "B", MTR, 0, 0))
        }
        Method (LRVP, 0, Serialized) { Return (\_REV) }
        Method (LRVS, 0, Serialized) { Return (Revision) }
        Method (LOSS, 0, Serialized) { Return (\_OS) }
        Method (LOSI, 0, Serialized) { Return (\_OSI ("Windows 2022")) }
        Method (LO21, 0, Serialized) { Return (\_OSI ("Windows 2021")) }
        Method (LO22, 0, Serialized) { Return (\_OSI ("windows 2022")) }
        Method (LO23, 0, Serialized) { Return (\_OSI ("Windows 2023")) }
        Method (LO24, 0, Serialized) { Return (\_OSI ("Windows 2024")) }
        Method (LO25, 0, Serialized) { Return (\_OSI ("Windows 2025")) }
        Method (LO26, 0, Serialized) { Return (\_OSI ("Windows 2026")) }
        Method (LOSU, 0, Serialized) { Return (\_OSI ("LBRNT test unknown")) }
        Method (LOME, 0, Serialized) { Return (\_OSI ("Module Device")) }
        Method (LOSC, 0, Serialized) { Return (CondRefOf (\_OSI)) }
        Method (LREF, 0, Serialized)
        {
            Local0 = 7
            Local1 = RefOf (Local0)
            Local0 = 10
            Return (DerefOf (Local1))
        }
        Method (LCRF, 0, Serialized)
        {
            Local0 = 77
            If (CondRefOf (LBTS, Local0))
            {
                Return (DerefOf (Local0))
            }
            Return (0)
        }
        Method (LCRN, 0, Serialized) { Return (CondRefOf (ZZZQ)) }
        Method (LCRY, 0, Serialized) { Return (CondRefOf (LBTS)) }
        Method (LRIX, 0, Serialized)
        {
            Local0 = Buffer () {1, 2}
            Index (Local0, One, Local1)
            Local0 [One] = 45
            Return (DerefOf (Local1))
        }
        Method (LRIK, 0, Serialized)
        {
            Local0 = Package () {3, 5}
            Index (Local0, One, Local1)
            Local0 [One] = 17
            Return (DerefOf (Local1))
        }
        Method (LIDX, 0, Serialized)
        {
            Local0 = Buffer () {1, 2}
            Return (ObjectType (Local0 [1]))
        }
        Method (LIDP, 0, Serialized)
        {
            Local0 = Package () {1, 2}
            Return (ObjectType (Local0 [1]))
        }
        Method (LRTB, 0, Serialized)
        {
            Local0 = Buffer () {1, 2}
            Index (Local0, One, Local1)
            Return (ObjectType (Local1))
        }
        Method (LCOP, 0, Serialized)
        {
            Local0 = Buffer () {1, 2}
            CopyObject (Local0, Local1)
            Local1 [One] = 4
            Return (Local0)
        }
        Method (LCPG, 0, Serialized)
        {
            Local0 = Package () {1, 2}
            CopyObject (Local0, Local1)
            Local1 [One] = 4
            Return (DerefOf (Local0 [One]))
        }
        Method (LALS, 0, Serialized)
        {
            Name (ZZAL, 4)
            Alias (ZZAL, ZZAA)
            Increment (ZZAA)
            Return (ZZAL)
        }
        Method (LMDY, 0, Serialized)
        {
            Method (ZZDD, 1) { Return (Arg0 + 1) }
            Return (ZZDD (17))
        }
        Method (LIMP, 0, Serialized)
        {
            Local0 = "10"
            Return (Add (Local0, One))
        }
        Mutex (LMX0, 0)
        Event (LEV0)
        Method (LACQ, 0, Serialized)
        {
            Local0 = Acquire (LMX0, 0xFFFF)
            Release (LMX0)
            Return (Local0)
        }
        Method (LREC, 0, Serialized)
        {
            Local0 = Acquire (LMX0, 0xFFFF)
            Local1 = Acquire (LMX0, Zero)
            Release (LMX0)
            Release (LMX0)
            Return (Local0 + Local1)
        }
        Method (LSIG, 0, Serialized)
        {
            Signal (LEV0)
            Return (Wait (LEV0, 1))
        }
        Method (LCNT, 0, Serialized)
        {
            Signal (LEV0)
            Signal (LEV0)
            Local0 = Wait (LEV0, Zero)
            Local1 = Wait (LEV0, Zero)
            Return (Local0 + Local1)
        }
        Method (LRES, 0, Serialized)
        {
            Signal (LEV0)
            Reset (LEV0)
            Return (Wait (LEV0, Zero))
        }
        Method (LMUT, 0) { Return (ObjectType (LMX0)) }
        Method (LEVT, 0) { Return (ObjectType (LEV0)) }
        Method (LFLW, 0, Serialized)
        {
            Local0 = 0x8000
            While (Local0) { Decrement (Local0) }
            Return (Local0)
        }
        Method (LCKS, 0, Serialized)
        {
            Local0 = Buffer () {0x79, 0}
            Local1 = Buffer () {0x86, 9, 0, 1, 0x79, 2, 0, 0, 0, 4, 0, 0, 0x79, 0}
            Return (ConcatenateResTemplate (Local0, Local1))
        }
        Method (LOTP, 0) { Return (ObjectType (\_OSI)) }
        Method (LRCN, 0, Serialized)
        {
            If (CondRefOf (\_OSI, Local0)) { Return (ObjectType (Local0)) }
            Return (0)
        }
        Method (LDFR, 0, Serialized)
        {
            Local0 = "ab"
            Return (DerefOf (Local0))
        }
        Method (LSZS, 0) { Local0 = "vcd" Return (SizeOf (Local0)) }
        Method (LSZB, 0) { Local0 = Buffer (5) {} Return (SizeOf (Local0)) }
        Method (LSZP, 0) { Local0 = Package (7) {1, 2, 3} Return (SizeOf (Local0)) }
        Method (XGET, 1)
        {
            Return (DerefOf (Index (Arg0, Zero)))
        }
        Method (XLOP, 0)
        {
            Local0 = 0x20001
            Local1 = Buffer () {2}
            Local2 = Zero
            While (Local0)
            {
                Add (Local2, XGET (Local1), Local2)
                Decrement (Local0)
            }
            Return (Local2)
        }
        Method (XAR0, 1) { Return (ObjectType (Arg0)) }
        Method (XY00, 0) { Local0 = Buffer () {97, 0} ToString (Local0, Ones, Local1) Return (XAR0 (Local1)) }
        Method (XY02, 0) { Local0 = Buffer () {97, 0} ToString (Local0, Ones, Local1) Return (SizeOf (Local1)) }
        Method (XY03, 0) { Local0 = Buffer () {97, 0} ToString (Local0, Ones, Local1) Local2 = Local1 Return (ObjectType (Local2)) }
        Method (XY04, 0) { Local0 = Buffer () {97, 0} ToString (Local0, Ones, Local1) Return (ToBuffer (Local1)) }
        Method (XY05, 0) { Local0 = Buffer () {97, 0} ToString (Local0, Ones, Local1) Return (ToInteger (Local1)) }
        Method (XY06, 0) { Local0 = Buffer () {97, 0} ToString (Local0, Ones, Local1) Return (Local1 + One) }
        Method (XY07, 0) { Local0 = Buffer () {97, 0} ToString (Local0, Ones, Local1) Return (LEqual (Local1, Zero)) }
        Method (XY08, 0) { Local0 = Buffer () {97, 0} ToString (Local0, Ones, Local1) Return (LNot (Local1)) }
        Method (XY09, 0) { Local0 = Buffer () {97, 0} ToString (Local0, Ones, Local1) Return (DerefOf (Local1)) }
        Method (XY10, 0) { Local0 = Buffer () {97, 0} ToString (Local0, Ones, Local1) Return (Concatenate ("a", Local1)) }
        Event (XEVT)
        Method (XW03, 0) { Reset (XEVT) Signal (XEVT) Return (Wait (XEVT, 0xFFFF)) }
        Method (XW04, 0) { Reset (XEVT) Signal (XEVT) Return (Wait (XEVT, 0x10000)) }
        Method (XW08, 0) { Reset (XEVT) Signal (XEVT) Return (Wait (XEVT, Ones)) }
        Event (XREQ)
        Event (XRSP)
        Event (XFIN)
        Name (XORD, Zero)
        Method (XINI, 0)
        {
            Reset (XREQ)
            Reset (XRSP)
            Reset (XFIN)
            XORD = Zero
            Return (XORD)
        }
        Method (XCLT, 0)
        {
            XORD = One
            Signal (XREQ)
            Wait (XRSP, 0xFFFF)
            Signal (XFIN)
            Return (XORD)
        }
        Method (XSRV, 0)
        {
            Wait (XREQ, 0xFFFF)
            If (XORD == One) { XORD = 2 }
            Signal (XRSP)
            Wait (XFIN, 0xFFFF)
            Return (XORD)
        }
        Method (XABT, 0)
        {
            XORD = 0xFF
            Signal (XREQ)
            Signal (XRSP)
            Signal (XFIN)
            Return (Zero)
        }
        Name (UBUF, Buffer (4) { 0x11, 0x22, 0x33, 0x44 })
        Name (UNUM, Zero)
        Name (USTR, "abc")
        Method (USET, 1) { Store (0x1234, Arg0) }
        Method (UCPY, 1) { CopyObject (0x1234, Arg0) }
        Method (UINC, 1) { Increment (Arg0) }
        Method (UMUT, 1) { Local0 = RefOf (Arg0) Local0 = 0x4142 }
        Method (UARG, 1) { Arg0 = 0x1234 Return (Arg0) }
        Method (UA00, 0) { UBUF = 0xABCD Return (UBUF) }
        Method (UA01, 0) { UBUF = "ab" Return (UBUF) }
        Method (UA02, 0) { UBUF = Buffer () {0x42} Return (UBUF) }
        Method (UA03, 0) { UNUM = "10" Return (UNUM) }
        Method (UA04, 0) { USTR = 0xABCD Return (USTR) }
        Method (UA05, 0) { USTR = "aBcd123" Return (USTR) }
        Method (UA06, 0) { UNUM = Buffer () {0xCD, 0xAB} Return (UNUM) }
        Method (UA07, 0) { Local0 = 2 Local1 = RefOf (Local0) Local1 = 3 Return (Local0) }
        Method (UA08, 0) { Local0 = 2 Local1 = RefOf (Local0) Increment (Local1) Return (Local0) }
        Method (UA09, 0) { Local0 = 2 Local1 = RefOf (Local0) CopyObject (3, Local1) Return (Local0) }
        Method (UA10, 0) { Local0 = 2 USET (RefOf (Local0)) Return (Local0) }
        Method (UA11, 0) { Local0 = 2 UCPY (RefOf (Local0)) Return (Local0) }
        Method (UA12, 0) { Local0 = 2 UINC (RefOf (Local0)) Return (Local0) }
        Method (UA13, 0) { Local0 = "abcd" UMUT (Local0) Return (Local0) }
        Method (UA14, 0) { Local0 = "abcd" USET (RefOf (Local0)) Return (Local0) }
        Method (UA17, 0) { Local0 = Buffer () { 0x11 } Local0[0] = "X" Return (Local0) }
        Method (UA18, 0) { Local0 = Buffer () { 0x11 } Local1 = Local0[0] Increment (Local1) Return (Local0) }
        Method (UA19, 0) { Local0 = 0x11 Local1 = RefOf (Local0) Local1 = "22" Return (Local0) }
        Method (UA20, 0) { Local0 = Buffer (2) {} CreateField (Local0, 0, Zero, UFL0) Return (ObjectType (UFL0)) }
        Method (UA21, 0) { Event (UEVT) Signal (UEVT) Return (Wait (UEVT, Zero)) }
        Method (UA22, 0) { Event (UEV2) Reset (UEV2) Return (Wait (UEV2, Zero)) }
        Method (UA23, 0) { Mutex (UMTX, 0) Local0 = Acquire (UMTX, Zero) Release (UMTX) Return (Local0) }
        Method (UA24, 0) { Return (ObjectType (_GL)) }
        Method (UA25, 0) { Local0 = "   23" Return (ToInteger (Local0)) }
        Method (UA26, 0) { Local0 = "0X24" Return (ToInteger (Local0)) }
        Method (UA27, 0) { Local0 = "3AB" Return (ToInteger (Local0)) }
        Method (UA28, 0) { Local0 = 2 Return (UARG (RefOf (Local0))) }
        Method (UA29, 0) { Local0 = Buffer () { 0x11 } Local1 = Local0 [0] Local1 = 0x42 Return (Local0) }
        Method (UA31, 0) { Local0 = Zero Local1 = RefOf (Local0) Local1 = 9 Return (DerefOf (Local1)) }
        Method (UA32, 0) { Local0 = Buffer () {1} Local1 = Local0[0] Increment (Local1) Return (Local1) }
        Method (UA33, 0) { Local0 = Buffer () {1} Local1 = Local0[0] Increment (Local1) Return (DerefOf (Local1)) }
        Method (UA34, 0) { Local0 = Buffer () {1} Local1 = Local0[0] Local1 = 0x42 Return (DerefOf (Local1)) }
        Method (UA35, 0) { Local0 = "abcd" Local1 = RefOf (Local0) Local1 = 0x4142 Return (Local0) }
        Method (UA36, 0) { Local0 = 0x10 Local1 = RefOf (Local0) Return (Local1) }
        Method (UA37, 0) { Local0 = 0x10 Local1 = RefOf (Local0) Return (Local1 + One) }
        Method (UA38, 0) { Local0 = Zero Local1 = RefOf (Local0) Return (ObjectType (Local1)) }
        Method (UA39, 0) { Local0 = "abcd" Local1 = RefOf (Local0) CopyObject (0x1234, Local1) Return (Local1) }
        Method (UB00, 0) { Local0 = "" Return (ToInteger (Local0)) }
        Method (UB01, 0) { Local0 = "0x" Return (ToInteger (Local0)) }
        Method (UB02, 0) { Local0 = "bad" Return (ToInteger (Local0)) }
        Method (UB03, 0) { Local0 = "   \t \v123" Return (ToInteger (Local0)) }
        Method (UB04, 0) { Local0 = "0123" Return (ToInteger (Local0)) }
        Method (UB05, 0) { Local0 = "+123" Return (ToInteger (Local0)) }
        Method (UB06, 0) { Local0 = "-123" Return (ToInteger (Local0)) }
        Method (UB07, 0) { Local0 = "-0xDEADBEF HELLOWORLD" Return (ToInteger (Local0)) }
        Method (UB08, 0) { Local0 = "+0XC0D      123" Return (ToInteger (Local0)) }
        Method (UB09, 0) { Local0 = "99999999999999999999999999999999999999999999999" Return (ToInteger (Local0)) }
        Method (UB10, 0) { Local0 = "0xDEADBEEFCAFEBABE1" Return (ToInteger (Local0)) }
        Method (UB11, 0) { Local0 = "18446744073709551616" Return (ToInteger (Local0)) }
        Method (UB12, 0) { Local0 = "0x123hello" Return (ToInteger (Local0)) }
        Method (UB13, 0) { Local0 = "0x1DeAd" Return (ToInteger (Local0)) }
        Method (UB14, 0) { Local0 = " 12abcd" Return (ToInteger (Local0)) }
        Method (UB15, 0) { Local0 = Buffer (3) {1, 2, 3} CreateField (Local0, 5, Zero, UF15) UF15 = 0x1234 Return (Local0) }
        Method (UB16, 0) { Local0 = Buffer (3) {1, 2, 3} CreateField (Local0, 5, Zero, UF16) Local1 = UF16 Return (ObjectType (Local1)) }
        Method (UB17, 0) { Local0 = Buffer (3) {1, 2, 3} CreateField (Local0, 5, Zero, UF17) Local1 = UF17 Return (SizeOf (Local1)) }
        Method (UB18, 0) { Local0 = Buffer (3) {1, 2, 3} CreateField (Local0, 5, 10, UF18) UF18 = "ab" Return (Local0) }
        Method (UB19, 0) { Local0 = 0xAB Local1 = RefOf (Local0) Local1 = Buffer () {1, 2, 3} Return (Local0) }
        Method (UB20, 0) { Local0 = 5 Local1 = RefOf (Local0) Return (Increment (Local1)) }
        Method (UB21, 0) { Local0 = 3 Local1 = RefOf (Local0) Local2 = RefOf (Local1) Increment (Local2) Return (Local0) }
        Method (UB22, 0) { Local0 = 3 Local1 = RefOf (Local0) Local2 = RefOf (Local1) Local2 = 4 Return (Local0) }
        Method (UB23, 0) { Local0 = Zero Local1 = Buffer (Local0) {} Return (ToInteger (Local1)) }
        Method (UB24, 0) { Local0 = Zero Local1 = Buffer (Local0) {} Return (Concatenate ("xyz", Local1)) }
        Method (UB25, 0) { Local0 = Zero Local1 = Buffer (Local0) {} Return (ToHexString (Local1)) }
        Method (UB26, 0) { Local0 = Zero Local1 = Buffer (Local0) {} Return (ToDecimalString (Local1)) }
        Mutex (UCMX)
        Method (UCAC, 1, Serialized)
        {
            If (Acquire (UCMX, 0xFFFF)) { Return (Ones) }
            Local0 = Arg0
            If (Arg0) { Local0 += UCAC (Arg0 - One) }
            Release (UCMX)
            Return (Local0)
        }
        Name (UCOB, 0x44)
        Method (UC00, 0) { Return (UCAC (22)) }
        Method (UC01, 0) { Return (UCAC (32)) }
        Method (UC02, 0) { Return (Timer & Zero) }
        Method (UC03, 0) { Local0 = Zero Stall (Local0) Return (0x1234) }
        Method (UC04, 0) { Local0 = Zero Sleep (Local0) Return (0x5678) }
        Method (UC05, 0) { Return (CondRefOf (^UCOB)) }
        Method (UC06, 0) { Return (CondRefOf (^^UCOB)) }
        Method (UC07, 0) { Return (CondRefOf (^^^UCOB)) }
        Method (UC21, 0) { Local0 = Timer Return (ObjectType (Local0)) }
        Method (UC22, 0) { Local0 = Timer Return (Local0 >= Zero) }
        Method (UC23, 0) { Return (UCAC (64)) }
        Name (UCPK, Package () { 0x77, One, 0x33 })
        Method (UCWA, 1) { Local0 = 0x42 Arg0 [1] = RefOf (Local0) }
        Method (UCWB, 1) { Arg0 [1] = 0x42 }
        Method (UCWC, 2) { Arg1 = Arg0 }
        Name (UCN1, 0x1234)
        Name (UCN2, 0x5678)
        Method (UC08, 0) { Local0 = Package () { Zero, One } UCWA (Local0) Return (DerefOf (Local0 [1])) }
        Method (UC09, 0) { Local0 = Package () { Zero, One } UCWB (Local0) Return (DerefOf (Local0 [1])) }
        Method (UC10, 0) { Local0 = Package () { Zero, One } UCWA (Local0) Local0 [1] = "WHY?" Return (DerefOf (Local0 [1])) }
        Method (UC11, 0) { Local0 = Package () { Zero, One } Local1 = 0x42 Local0 [1] = RefOf (Local1) Local1 = 0x55 Return (DerefOf (Local0 [1])) }
        Method (UC12, 0) { Local0 = Package () { Zero, One } Local1 = 0x42 Local0 [1] = RefOf (Local1) Local0 [1] = "WHY?" Return (Local1) }
        Method (UC13, 0) { CopyObject ("AB", UCN1) Return (UCN1) }
        Method (UC14, 0) { Return (UCN1) }
        Method (UC15, 0) { CopyObject (0x4321, UCN1) Return (UCN1) }
        Method (UC16, 0) { UCWC (RefOf (UCN1), RefOf (UCN2)) UCN1 = 0x77 Return (UCN2) }
        Method (UC17, 0) { Return (UCN2) }
        Method (UC18, 0) { UCPK [0] = 0x123 Return (DerefOf (UCPK [0])) }
        Method (UC19, 0) { UCPK [0] = "xy" Return (DerefOf (UCPK [0])) }
        Method (UC20, 0) { Local0 = Package () { One } Local0[0] = "xy" Return (DerefOf (Local0[0])) }
        Name (UDV0, 0x11)
        Name (UDV1, 0x22)
        Name (UDV2, 0x33)
        Name (UDV3, 0x44)
        Name (UDV4, 0x55)
        Name (UDV5, 0x66)
        Name (UDV6, 0x77)
        Name (UDP0, Package () {0xCA, 0xFE})
        Name (UDB0, Buffer () {0xCA, 0xFE})
        Method (UDWR, 2) { Arg1 = Arg0 }
        Method (UDCP, 2) { CopyObject (Arg0, Arg1) }
        Method (UD00, 0) { UDWR (RefOf (UDV0), RefOf (UDV1)) UDV0 = 0x22 Return (UDV1) }
        Method (UD01, 0) { UDV0 = 0x12 Return (UDV1) }
        Method (UD02, 0) { UDV1 = 0x42 Return (UDV0) }
        Method (UD03, 0) { CopyObject ("this", UDV0) Return (ObjectType (UDV1)) }
        Method (UD04, 0) { Return (UDV1) }
        Method (UD05, 0) { CopyObject (0x1234, UDV1) Return (UDV0) }
        Method (UD06, 0) { CopyObject (RefOf (UDV0), UDV2) UDV0 = 0x42 Return (UDV2) }
        Method (UD07, 0) { UDWR (Index (UDP0, 1), RefOf (UDV3)) Return (UDV3) }
        Method (UD08, 0) { UDP0[1] = 0x77 Return (UDV3) }
        Method (UD09, 0) { CopyObject ("xy", UDV3) Return (UDV3) }
        Method (UD10, 0) { Return (DerefOf (UDP0[1])) }
        Method (UD11, 0) { UDWR (Index (UDB0, 1), RefOf (UDV4)) Return (UDV4) }
        Method (UD12, 0) { UDV4 = 0x41 Return (UDB0) }
        Method (UD13, 0) { CopyObject (0x42, UDV4) Return (UDB0) }
        Method (UD14, 0) { Return (ObjectType (UDV4)) }
        Method (UD15, 0) { UDCP ("abcd", RefOf (UDV5)) Return (UDV5) }
        Method (UD16, 0) { UDWR ("abcd", RefOf (UDV6)) Return (UDV6) }
        Method (UD17, 0) { Local0 = Package () {1, 2, 3} Local0[0] = RefOf (UDV6) UDV6 = 6 Return (DerefOf (Local0[0])) }
        Method (UD18, 0) { Local0 = Package () {1, 2, 3} Local0[0] = RefOf (UDV6) Local0[0] = "xy" Return (UDV6) }
        Method (UD19, 0) { Local0 = Package () {1, 2, 3} Local0[0] = RefOf (UDV6) Local0[0] = "xy" Return (DerefOf (Local0[0])) }
        Method (UD20, 0) { CopyObject ("abcd", UDP0) Return (UDP0) }
        Method (UD21, 0) { CopyObject (Package () {1,2,3}, UDP0) Return (DerefOf (UDP0[2])) }
        Method (UD22, 0) { Return (DerefOf (UDP0[0])) }
        Method (UD23, 0) { UDP0[1] = RefOf (UDV6) UDV6 = 0x99 Return (DerefOf (UDP0[1])) }
        Method (UD24, 0) { UDP0[1] = 0x55 Return (UDV6) }
        Method (UD25, 0) { Local0 = Package () {1, 2, 3} Local0[0] = "xy" Local0[1] = Local0[0] Return (DerefOf (Local0[1])) }
        Name (UEV0, 0x11)
        Name (UEV1, 0x22)
        Name (UEV2, 0x33)
        Name (UEV3, 0x44)
        Name (UEV4, 0x55)
        Name (UEV5, 0x66)
        Name (UEV6, 0x77)
        Name (UEPK, Package () {0xCA, 0xFE})
        Name (UEBF, Buffer () {0xCA, 0xFE})
        Mutex (UEMX)
        Event (UEVN)
        Method (UEWR, 2) { Arg1 = Arg0 }
        Method (UECP, 2) { CopyObject (Arg0, Arg1) }
        Method (UEFA, 0) { Return (0x1234) }
        Method (UE00, 0) { UEWR (0x1234, RefOf (UEV0)) Return (UEV0) }
        Method (UE01, 0) { UEWR (Buffer () {0x12,0x34}, RefOf (UEV0)) Return (UEV0) }
        Method (UE02, 0) { UEV1 = "abcd" Return (UEV1) }
        Method (UE03, 0) { Local0 = RefOf (UEV2) Local0 = "ab" Return (UEV2) }
        Method (UE04, 0) { Local0 = RefOf (UEV2) CopyObject ("abc", Local0) Return (UEV2) }
        Method (UE05, 0) { Local0 = RefOf (UEV2) CopyObject ("abcd", Local0) Return (Local0) }
        Method (UE06, 0) { Local0 = RefOf (UEV2) UEWR ("XY", Local0) Return (UEV2) }
        Method (UE07, 0) { Local0 = Package () {1, 2} Local1 = 0x44 Local0[1] = RefOf (Local1) Local0[1] = "xy" Return (DerefOf (Local0[1])) }
        Method (UE08, 0) { UEV3 = RefOf (UEV1) Return (UEV3) }
        Method (UE09, 0) { UEV1 = 0x99 Return (UEV3) }
        Method (UE10, 0) { CopyObject (Index (UEBF, One), UEV4) Return (UEV4) }
        Method (UE11, 0) { CopyObject (Index (UEPK, One), UEV5) Return (UEV5) }
        Method (UE12, 0) { UEPK[1] = 0x88 Return (UEV5) }
        Method (UE13, 0) { UEV5 = 0x44 Return (DerefOf (UEPK[1])) }
        Method (UE14, 0) { CopyObject (0x5678, UEMX) Return (ObjectType (UEMX)) }
        Method (UE15, 0) { UECP (0x5678, RefOf (UEVN)) Return (ObjectType (UEVN)) }
        Method (UE19, 0) { CopyObject (0x1234, UEFA) Return (ObjectType (UEFA)) }
        Method (UE20, 0) { Local0 = Zero Local1 = RefOf (Local0) CopyObject (Local1, UEV6) Local0 = 0x123 Return (UEV6) }
        Method (UE21, 0) { Return (UEV6) }
        Name (UFV0, Zero)
        Name (UFV1, Zero)
        Name (UFV2, Zero)
        Method (UFIN, 1)
        {
            UFV0 += Arg0
            Return (UFV0)
        }
        Method (UF00, 0) { Return (UFV0) }
        Method (UF01, 0) { Return (UFV1) }
        Method (UF02, 0) { Return (UFV2) }
        Method (UFID, 1)
        {
            Local0 = Package () {1, 2, 3, "String"}
            Local1 = Zero
            Arg0 [1] = RefOf (Local0)
            Arg0 [2] = RefOf (Local1)
        }
        Method (UF08, 0)
        {
            Local0 = Package () {"Hello", 0x123, 0xDEADBEEF}
            UFID (Local0)
            Return (DerefOf (DerefOf (Local0 [1]) [3]))
        }
        Method (UF09, 0)
        {
            Local0 = Package () {"Hello", 0x123, 0xDEADBEEF}
            UFID (Local0)
            Local0 [2] = "WHY?"
            Return (DerefOf (Local0 [2]))
        }
        UFV0 = 0x21
        UFIN (2)
        If (UFV0 == 0x23)
        {
            UFV1 = 0x1337
        }
        Local0 = 7
        Local0 += 3
        UFV2 = Local0
        Name (UHV0, "test")
        Name (UHV1, 0x11)
        Method (UHC0, 0) { Return (0x1234) }
        Method (UHCP, 2) { CopyObject (Arg0, Arg1) }
        Method (UHWR, 2) { Arg1 = Arg0 }
        OperationRegion (UHR0, SystemMemory, Zero, 4)
        OperationRegion (UHR1, SystemMemory, Zero, 4)
        OperationRegion (UHR2, SystemMemory, Zero, 4)
        Field (UHR2, ByteAcc, NoLock, Preserve) { UHF0, 8 }
        Method (UH00, 0) { Return (ObjectType (UHR0)) }
        Method (UH01, 0) { CopyObject (One, UHR0) Return (ObjectType (UHR0)) }
        Method (UH02, 0) { Return (ObjectType (UHR0)) }
        Method (UH03, 0) { UHWR (One, RefOf (UHR1)) Return (ObjectType (UHR1)) }
        Method (UH04, 0) { Return (ObjectType (UHR1)) }
        Method (UH05, 0) { UHCP (One, RefOf (UHR2)) Return (ObjectType (UHR2)) }
        Method (UH06, 0) { Return (ObjectType (UHR2)) }
        Method (UH07, 0) { Return (ObjectType (UHF0)) }
        Method (UH08, 0) { Return (_OSI ("TestRunner")) }
        Method (UH09, 0) { Return (_OSI ("Windows 2006 SP2")) }
        Method (UH10, 0) { Return (_OSI ("Windows 2006")) }
        Method (UH11, 0) { Return (_OSI ("Extended Address Space Descriptor")) }
        Method (UH12, 0) { Return (_OSI ("Module Device")) }
        Method (UH13, 0) { Return (_OSI ("3.0 Thermal Model")) }
        Method (UH14, 0) { Return (ObjectType (\_SB)) }
        Method (UH16, 0) { Return (ObjectType (\_TZ)) }
        Method (UH19, 0) { Return (ObjectType (\)) }
        Method (UH20, 0) { Local0 = RefOf (UHC0) Local1 = DerefOf (Local0) Return (ObjectType (Local1)) }
        Method (UH21, 0) { Local0 = RefOf (UHC0) CopyObject (DerefOf (Local0), UHV0) Return (ObjectType (UHV0)) }
        Method (UH22, 0) { Return (UHV0) }
        Method (UHM1, 0)
        {
            Method (UCM1, 1, Serialized) { Return (0x100 + Arg0) }
            Return (RefOf (UCM1))
        }
        Method (UH23, 0) { Local0 = UHM1 () Return (ObjectType (Local0)) }
        Method (UH24, 0) { Local0 = UHM1 () CopyObject (DerefOf (Local0), UHV1) Return (ObjectType (UHV1)) }
        Method (UH25, 0) { Return (ObjectType (UHV1)) }
        Name (ULCV, Zero)
        Name (ULAV, Zero)
        Name (ULSV, Zero)
        Name (ULCS, Zero)
        Method (UL00, 0, Serialized)
        {
            Method (_REG, 2, Serialized)
            {
                ULCV++
                ULAV = Arg1
                ULSV = Arg0
            }
            OperationRegion (ULPC, PCI_Config, Zero, 4)
            Return (ULCV)
        }
        Method (UL01, 0) { Return (ULCV) }
        Method (UL02, 0) { Return (ULAV) }
        Method (UL03, 0) { Return (ULSV) }
        Method (UL04, 0, Serialized)
        {
            Method (_REG, 2, Serialized)
            {
                ULCS++
            }
            OperationRegion (ULME, SystemMemory, Zero, 4)
            Return (ULCS)
        }
        Method (UL05, 0) { Return (ULCS) }
        Processor (UMCP, 0x7E, 0, 0) {}
        Method (UM00, 0) { Return (ObjectType (UMCP)) }
        Method (UM01, 0) { Return (ObjectType (RefOf (UMCP))) }
        Method (UM02, 0) { Return (ObjectType (RefOf (UM00))) }
        Method (UM03, 0, Serialized)
        {
            DataTableRegion (UMRG, "DSDT", "", "")
            Field (UMRG, DWordAcc, NoLock, Preserve) { UMSG, 32 }
            Return (UMSG)
        }
        Method (UM04, 0, Serialized)
        {
            DataTableRegion (UMRF, "FACP", "", "")
            Return (ObjectType (UMRF))
        }
        Method (UM05, 0, Serialized)
        {
            DataTableRegion (UMRH, "ZZZX", "", "")
            Return (ObjectType (UMRH))
        }
        Method (UM06, 0, Serialized)
        {
            DataTableRegion (UMRS, "SSDT", "", "")
            Field (UMRS, ByteAcc, NoLock, Preserve) { UMSS, 32 }
            Return (UMSS)
        }
        Method (UM07, 0, Serialized)
        {
            DataTableRegion (UMRT, "FACS", "", "")
            Field (UMRT, DWordAcc, NoLock, Preserve) { UMST, 32 }
            Return (UMST)
        }
        Name (UNV0, Zero)
        Name (UNPK, Package () { One })
        Name (UNBF, Buffer () { 0x11 })
        OperationRegion (UNMR, SystemMemory, Zero, One)
        Field (UNMR, ByteAcc, NoLock, Preserve) { UNFD, 8 }
        Method (UN00, 0) { Return (ObjectType (RefOf (UNV0))) }
        Method (UN01, 0) { Return (ObjectType (RefOf (UNMR))) }
        Method (UN02, 0) { Return (ObjectType (RefOf (UNFD))) }
        Method (UN03, 0) { Local0 = RefOf (UNFD) Return (ObjectType (Local0)) }
        Method (UN04, 0) { Local0 = Zero Return (ObjectType (RefOf (Local0))) }
        Method (UN05, 0) { Return (ObjectType (Index (UNPK, 0))) }
        Method (UN06, 0) { Return (ObjectType (Index (UNBF, 0))) }
        Method (UN07, 0) { Return (ObjectType (DerefOf (Index (UNPK, 0)))) }
        Method (UN08, 0) { Return (ObjectType (DerefOf (Index (UNBF, 0)))) }
        Method (UN09, 0) { Local0 = RefOf (UNV0) Return (ObjectType (DerefOf (Local0))) }
        Method (UN10, 0) { Local0 = RefOf (UNMR) Return (ObjectType (Local0)) }
        Method (UN11, 0) { Return (ObjectType (Debug)) }
        Method (UN12, 0) { Return (ObjectType (RefOf (UNBF))) }
        Method (UN13, 0) { Return (ObjectType (RefOf (UNPK))) }
        Method (UN14, 0) { Local0 = RefOf (UN00) Return (ObjectType (Local0)) }
        Method (UN15, 0) { Return (ObjectType (RefOf (\_SB))) }
        Method (UN16, 0) { Return (ObjectType (RefOf (\_GL))) }
        Name (UOIT, One)
        Alias (UOIT, UOAL)
        Method (UOCP, 2, Serialized) { Arg1 = Arg0 }
        Method (UO00, 0) { Return (ObjectType (RefOf (UOAL))) }
        Method (UO01, 0) { Local0 = RefOf (UOAL) Return (ObjectType (Local0)) }
        Method (UO02, 0) { Local3 = Package () { 1, 2, 3 } UOCP ("str", Index (Local3, 1)) Return (ObjectType (DerefOf (Local3[1]))) }
        Method (UO03, 0) { Local3 = Package () { 1, 2, 3 } UOCP ("str", Index (Local3, 1)) Return (ObjectType (Local3[1])) }
        Method (UO04, 0) { Local0 = Buffer () {97, 98} Return (ObjectType (DerefOf (Index (Local0, 0)))) }
        Method (UO05, 0) { Local0 = RefOf (UO00) Return (ObjectType (DerefOf (Local0))) }
        Method (UO06, 0) { Return (ObjectType (UOAL)) }
        Method (UQ00, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateField (Local0, 3, 5, QF00) QF00 = Buffer () {0x61, 0x42, 0xA6} Return (Local0) }
        Method (UQ04, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateField (Local0, 3, 12, QF04) QF04 = Buffer () {0x61, 0x42, 0xA6} Return (Local0) }
        Method (UQ05, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateField (Local0, 3, 12, QF05) QF05 = Buffer () {0x61} Return (Local0) }
        Method (UQ06, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateField (Local0, 3, 12, QF06) QF06 = "aBz" Return (Local0) }
        Method (UQ08, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateBitField (Local0, 3, QF08) QF08 = Buffer () {0x61, 0x42, 0xA6} Return (Local0) }
        Method (UQ12, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateByteField (Local0, 1, QF12) QF12 = Buffer () {0x61, 0x42, 0xA6} Return (Local0) }
        Method (UQ16, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateWordField (Local0, 1, QF16) QF16 = Buffer () {0x61, 0x42, 0xA6} Return (Local0) }
        Method (UQ17, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateWordField (Local0, 1, QF17) QF17 = Buffer () {0x61} Return (Local0) }
        Method (UQ20, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateField (Local0, 3, 1, QF20) QF20 = Buffer () {0x61, 0x42, 0xA6} Return (QF20) }
        Method (UQ21, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateField (Local0, 3, 8, QF21) QF21 = Buffer () {0x61, 0x42, 0xA6} Return (QF21) }
        Method (UQ22, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateField (Local0, 3, 12, QF22) QF22 = Buffer () {0x61, 0x42, 0xA6} Return (QF22) }
        Method (UQ24, 0, Serialized) { Local0 = Buffer () {0x09, 0x20, 0x40, 0x80} CreateField (Local0, 3, 24, QF24) QF24 = Buffer () {0x61, 0x42, 0xA6} Return (QF24) }
        Method (UR00, 0) { Local0 = Buffer () {0x61, 0x62} Local1 = Local0 [0] Store (Local0 [1], Local1) Return (ObjectType (Local1)) }
        Method (UR03, 0) { Local0 = Buffer () {0x61, 0x62} Local1 = Local0 [0] CopyObject (Local0 [1], Local1) Return (ObjectType (Local1)) }
        Method (UR09, 0) { Local0 = Package () {0x61, 0x62} Local1 = Local0 [0] Store (Local0 [1], Local1) Return (ObjectType (Local1)) }
        Method (UR12, 0) { Local0 = Package () {0x61, 0x62} Local1 = Local0 [0] CopyObject (Local0 [1], Local1) Return (ObjectType (Local1)) }
        Method (UR13, 0) { Local0 = Package () {0x61, 0x62} Local1 = Local0 [0] CopyObject (Local0 [1], Local1) Return (DerefOf (Local1)) }
        Method (UR14, 0) { Local0 = Package () {0x61, 0x62} Local1 = Local0 [0] CopyObject (Local0 [1], Local1) Return (DerefOf (Local0 [0])) }
        Method (UR18, 0) { Local0 = "ab" Local1 = Local0 [0] Store (Local0 [1], Local1) Return (ObjectType (Local1)) }
        Method (UR21, 0) { Local0 = "ab" Local1 = Local0 [0] CopyObject (Local0 [1], Local1) Return (ObjectType (Local1)) }
        Method (UR27, 0) { Local0 = "q" Local1 = Local0 [0] Local0 = "qw" Local1 = Local0 [0] Return (ObjectType (Local1)) }
        Method (UT00, 0) { Local0 = Buffer () {0x61, 0x62} Local2 = Package () {0x41, 0x42} Local1 = Local0 [0] CopyObject (Local2 [1], Local1) Return (ObjectType (Local1)) }
        Method (UT01, 0) { Local0 = Buffer () {0x61, 0x62} Local2 = Package () {0x41, 0x42} Local1 = Local2 [0] CopyObject (Local0 [1], Local1) Return (ObjectType (Local1)) }
        Method (UT02, 0) { Local0 = Buffer () {0x61, 0x62} Local2 = Package () {0x41, 0x42} Local1 = Local0 [0] CopyObject (Local0 [0], Local1) Return (ObjectType (Local1)) }
        Method (UT03, 0) { Local0 = Buffer () {0x61, 0x62} Local2 = Package () {0x41, 0x42} Local1 = Local2 [0] CopyObject (Local2 [0], Local1) Return (ObjectType (Local1)) }
        Method (UT04, 0) { Local0 = Buffer () {0x61, 0x62} Local2 = Package () {0x41, 0x42} Local1 = One CopyObject (Local0 [1], Local1) Return (ObjectType (Local1)) }
        Method (UT05, 0) { Local0 = Buffer () {0x61, 0x62} Local2 = Package () {0x41, 0x42} Local1 = One CopyObject (Local2 [1], Local1) Return (ObjectType (Local1)) }
        Method (UV00, 0, Serialized) { Device (D000) { Name (_ADR, Zero) Name (VAL0, 0x75) } Return (ObjectType (D000)) }
        Method (UV01, 0, Serialized) { Device (D000) { Name (_ADR, Zero) Name (VAL0, 0x75) } Return (D000.VAL0) }
        Method (UV02, 0, Serialized) { Device (D000) { Name (_ADR, Zero) Name (VAL0, 0x75) } Return (ObjectType (D000.VAL0)) }
        Method (UV03, 0, Serialized) { Device (D000) { Name (_ADR, Zero) Name (VAL0, 0x75) } Return (CondRefOf (D000.VAL0)) }
        Method (UV04, 0, Serialized) { Processor (D000, 0xFE, 0, 0) { Name (VAL0, 0x75) } Return (ObjectType (D000)) }
        Method (UV05, 0, Serialized) { Processor (D000, 0xFE, 0, 0) { Name (VAL0, 0x75) } Return (D000.VAL0) }
        Method (UV06, 0, Serialized) { Processor (D000, 0xFE, 0, 0) { Name (VAL0, 0x75) } Return (ObjectType (D000.VAL0)) }
        Method (UV07, 0, Serialized) { Processor (D000, 0xFE, 0, 0) { Name (VAL0, 0x75) } Return (CondRefOf (D000.VAL0)) }
        Method (UV08, 0, Serialized) { ThermalZone (D000) { Name (VAL0, 0x75) } Return (ObjectType (D000)) }
        Method (UV09, 0, Serialized) { ThermalZone (D000) { Name (VAL0, 0x75) } Return (D000.VAL0) }
        Method (UV10, 0, Serialized) { ThermalZone (D000) { Name (VAL0, 0x75) } Return (ObjectType (D000.VAL0)) }
        Method (UV11, 0, Serialized) { ThermalZone (D000) { Name (VAL0, 0x75) } Return (CondRefOf (D000.VAL0)) }
        Method (UV12, 0, Serialized) { PowerResource (D000, 0, 0) { Name (VAL0, 0x75) } Return (ObjectType (D000)) }
        Method (UV13, 0, Serialized) { PowerResource (D000, 0, 0) { Name (VAL0, 0x75) } Return (D000.VAL0) }
        Method (UV14, 0, Serialized) { PowerResource (D000, 0, 0) { Name (VAL0, 0x75) } Return (ObjectType (D000.VAL0)) }
        Method (UV15, 0, Serialized) { PowerResource (D000, 0, 0) { Name (VAL0, 0x75) } Return (CondRefOf (D000.VAL0)) }

        Method (UV16, 0, Serialized)
        {
            Device (DV16)
            {
                Name (_ADR, Zero)
                Name (V016, 0x66)
                Method (GET0, 0) { Return (0x66) }
            }
            Return (DV16.GET0 ())
        }
        Method (UV17, 0, Serialized)
        {
            Name (V017, 1)
            Device (DV17)
            {
                Name (_ADR, Zero)
                Name (V017, 0x19)
            }
            Return (V017 + DV17.V017)
        }
        Method (UV18, 0, Serialized)
        {
            Device (DV18)
            {
                Name (_ADR, Zero)
                Device (DV19)
                {
                    Name (_ADR, 1)
                    Name (V018, 0x34)
                }
            }
            DV18.DV19.V018++
            Return (DV18.DV19.V018)
        }
        Method (UV19, 0, Serialized)
        {
            Device (DV20)
            {
                Name (_ADR, Zero)
                Name (V019, 0x57)
            }
            Return (CondRefOf (DV20))
        }
        Method (UV20, 0) { Return (CondRefOf (DV20)) }

        Name (UVRF, 0)
        Method (UV21, 0, Serialized)
        {
            Device (DV21)
            {
                Name (_ADR, Zero)
                Name (V021, 0x73)
            }
            CopyObject (RefOf (DV21.V021), UVRF)
            Return (UVRF)
        }
        Method (UV22, 0) { Return (ObjectType (UVRF)) }
        Method (UV23, 0, Serialized)
        {
            Device (DV23)
            {
                Name (_ADR, Zero)
                Name (B023, Buffer () { 0x56, 0x88 })
                CreateByteField (B023, One, FB23)
            }
            DV23.FB23 = 0x9F
            Return (DV23.B023)
        }
        Method (UV24, 0, Serialized)
        {
            Name (VN24, 0xA7)
            Device (DV24)
            {
                Name (_ADR, Zero)
                Name (VN24, 0x63)
                Name (PK24, Package () { VN24 })
            }
            Return (DerefOf (DV24.PK24 [Zero]))
        }
        Method (UV25, 0, Serialized)
        {
            Name (VN25, 0xAA)
            Device (DV25)
            {
                Name (_ADR, Zero)
                Name (VN25, 0x63)
                Name (PK25, Package () { ^VN25 })
            }
            Return (DerefOf (DV25.PK25 [Zero]))
        }

        Name (UWX0, 0x41)
        Name (UWX1, "foo")
        Device (UWX2) { Name (_ADR, 0xF0000000) Name (_STA, Zero) Name (V002, 0x65) }
        Name (UWX3, Buffer () {0x61, 0x62})
        Name (UWPK, Package () { UWX0, UWX1, UWX2, UWX3, UWX2.V002, \_SB.PCI0.UWX0 })
        Method (UW00, 0, Serialized) {  Local0 = DerefOf (UWPK [0]) Return (Local0) }
        Method (UW01, 0, Serialized) {  Local0 = DerefOf (UWPK [0]) Return (ObjectType (Local0)) }
        Method (UW02, 0, Serialized) {  Return (ObjectType (UWPK [0])) }
        Method (UW03, 0, Serialized) {  Local0 = DerefOf (UWPK [1]) Return (Local0) }
        Method (UW06, 0, Serialized) {  Local0 = DerefOf (UWPK [2]) Return (Local0) }
        Method (UW07, 0, Serialized) {  Local0 = DerefOf (UWPK [2]) Return (ObjectType (Local0)) }
        Method (UW09, 0, Serialized) {  Local0 = DerefOf (UWPK [3]) Return (Local0) }
        Method (UW12, 0, Serialized) {  Local0 = DerefOf (UWPK [4]) Return (Local0) }
        Method (UW15, 0, Serialized) {  Local0 = DerefOf (UWPK [5]) Return (Local0) }
        Method (UW21, 0, Serialized) { Name (V011, 0x72) Name (UWPL, Package () { UWX0, V011, ^UWX0 }) Local0 = DerefOf (UWPL [1]) Return (Local0) }
        Method (UW24, 0, Serialized) { Name (V011, 0x72) Name (UWPL, Package () { UWX0, V011, ^UWX0 }) Local0 = DerefOf (UWPL [2]) Return (Local0) }
        Method (UW33, 0, Serialized) { Local1 = Package () { UWX0, UWX2, ^UWX2.V002 } Local0 = DerefOf (Local1 [2]) Return (Local0) }
        Method (UX04, 0) { Return (DerefOf (DerefOf (UWPK [0]))) }
        Method (UX05, 0) { Return (DerefOf (DerefOf (UWPK [5]))) }
        Method (UX06, 0) { Return (Package () { UWX0 }) }
        Method (UX07, 0) { Return (Package () { UWX1 }) }
        Method (UX08, 0) { Return (Package () { UWX2 }) }
        Method (UX09, 0) { Return (Package () { UWX3 }) }
        Method (UX10, 0) { Return (Package () { ^UWX2.V002 }) }
        Method (UX11, 0) { Return (Package () { \_SB.PCI0.UWX0 }) }
        Method (UX12, 0) { Return (Match (UWPK, MEQ, "UWX0", MTR, Zero, Zero)) }
        Method (UX13, 0) { Return (Match (UWPK, MEQ, 0x41, MTR, Zero, Zero)) }
        Method (UX14, 0) { Return (DerefOf (UWPK [0])) }
        Method (UX15, 0) { Return (DerefOf (UWPK [2])) }

        Name (UYRF, Package () {0})
        Name (UYP1, 0x63)
        Method (UY00, 0, Serialized)
        {
            Name (VY00, 0x54)
            Local0 = Package () { VY00, ^UYP1 }
            CopyObject (Local0, UYRF)
            Return (DerefOf (UYRF [0]))
        }
        Method (UY01, 0) { Return (DerefOf (UYRF [0])) }
        Method (UY02, 0) { Return (DerefOf (UYRF [1])) }
        Method (UY03, 0) { Return (ObjectType (UYRF [0])) }
        Method (UY04, 0) { Local0 = Package () { UYP1, 0x63 } Return (Match (Local0, MEQ, 0x63, MTR, Zero, Zero)) }
        Method (UY05, 0) { Local0 = Package () { UYP1 } Return (Match (Local0, MTR, Zero, MTR, Zero, Zero)) }
        Method (UY06, 0) { Local0 = Package () { UYP1 } Local0[0] = 9 Return (UYP1) }
        Method (UY07, 0) { Local0 = Package () { UYP1 } CopyObject (9, Local1) Local0[0] = Local1 Return (DerefOf (Local0[0])) }

#define OPEN8 Package () { Package () { Package () { Package () { Package () { Package () { Package () { Package () {
#define CLOSE8 } } } } } } } }
        Method (DY00, 0, Serialized)
        {
            Name (DP00, OPEN8 OPEN8 OPEN8 OPEN8 0x42 CLOSE8 CLOSE8 CLOSE8 CLOSE8)
            Return (SizeOf (DP00))
        }

        Method (DY02, 0, Serialized)
        {
            Local0 = OPEN8 OPEN8 OPEN8 OPEN8 0x54 CLOSE8 CLOSE8 CLOSE8 CLOSE8
            Local1 = Local0
            Return (SizeOf (DerefOf (Local1 [0])))
        }

        Method (DY03, 0, Serialized)
        {
            Local0 = OPEN8 OPEN8 OPEN8 OPEN8 OPEN8 OPEN8 OPEN8 OPEN8
                         0x45
                     CLOSE8 CLOSE8 CLOSE8 CLOSE8 CLOSE8 CLOSE8 CLOSE8 CLOSE8
            Local1 = Local0
            Local2 = DerefOf (Local1 [0])
            Return (SizeOf (Local2))
        }
#undef OPEN8
#undef CLOSE8
        Method (DY04, 0) { Local0 = Package () { "abc" } Return (SizeOf (DerefOf (Local0[0]))) }
        Method (DY05, 0) { Local0 = Package () { "abc" } Return (SizeOf (Local0[0])) }
        Method (DY06, 0) { Local0 = "abc" Return (SizeOf (RefOf (Local0))) }
        Method (DY07, 0) { Local0 = "abc" Local1 = RefOf (Local0) Return (SizeOf (Local1)) }
        Method (DY08, 0) { Local0 = Package () { "abc" } Local1 = Local0[0] Return (SizeOf (Local1)) }
        Method (DY09, 0) { Local0 = Buffer () {1, 2} Local1 = Local0[0] Return (SizeOf (Local1)) }
        Method (VZ00, 0) { Local0 = 0x10 Local1 = "10" Return (LEqual (Local0, Local1)) }
        Method (VZ02, 0) { Local0 = 10 Local1 = Buffer () {10} Return (LEqual (Local0, Local1)) }
        Method (VZ06, 0) { Local0 = "10" Local1 = 0x10 Return (LEqual (Local0, Local1)) }
        Method (VZ08, 0) { Local0 = "10" Local1 = Buffer () {49,48,0} Return (LEqual (Local0, Local1)) }
        Method (VZ09, 0) { Local0 = Buffer () {10} Local1 = 10 Return (LEqual (Local0, Local1)) }
        Method (VZ11, 0) { Local0 = Buffer () {49,48,0} Local1 = "10" Return (LEqual (Local0, Local1)) }
        Method (VZ12, 0) { Local0 = One Local1 = Package (One) {One} Return (LEqual (Local0, Local1)) }
        Method (VZ14, 0) { Local0 = Package (One) {One} Local1 = Package (One) {One} Return (LEqual (Local0, Local1)) }
        Method (VZ15, 0) { Local0 = 0x10 Local1 = "10" Return (LGreater (Local0, Local1)) }
        Method (VZ24, 0) { Local0 = Buffer () {10} Local1 = 10 Return (LGreater (Local0, Local1)) }
        Method (VZ28, 0) { Local0 = Package (One) {One} Local1 = One Return (LGreater (Local0, Local1)) }
        Method (VZ30, 0) { Local0 = 0x10 Local1 = "10" Return (LLess (Local0, Local1)) }
        Method (VZ34, 0) { Local0 = Package (One) {One} Local1 = One Return (LLess (Local0, Local1)) }
        Method (VZ35, 0) { Local0 = 0x10 Local1 = "10" Return (LAnd (Local0, Local1)) }
        Method (VZ38, 0) { Local0 = Buffer () {10} Local1 = 10 Return (LAnd (Local0, Local1)) }
        Method (VZ39, 0) { Local0 = Package (One) {One} Local1 = One Return (LAnd (Local0, Local1)) }
        Method (VZ45, 0) { Local0 = "10" Return (LNot (Local0)) }
        Method (DW00, 0) { Local0 = One Local1 = One Return (LAnd (Local0, Local1)) }
        Method (DW01, 0) { Local0 = 0x100000000 Local1 = One Return (LAnd (Local0, Local1)) }
        Method (DW03, 0) { Local0 = One Local1 = "" Return (LAnd (Local0, Local1)) }
        Method (DW07, 0) { Local0 = One Local1 = Buffer () {0} Return (LAnd (Local0, Local1)) }
        Method (DW08, 0) { Local0 = One Local1 = Buffer () {0,0,1} Return (LAnd (Local0, Local1)) }
        Method (DW09, 0) { Local0 = Zero Local1 = "Z" Return (LAnd (Local0, Local1)) }
        Method (DW11, 0) { Local0 = "0" Local1 = "0" Return (LAnd (Local0, Local1)) }
        Method (DW12, 0) { Local0 = "" Local1 = "" Return (LAnd (Local0, Local1)) }
        Method (DW14, 0) { Local0 = Buffer () {1} Local1 = Buffer () {1} Return (LAnd (Local0, Local1)) }
        Method (DW17, 0) { Local0 = 0x100000000 Local1 = One Return (LOr (Local0, Local1)) }
        Method (DW19, 0) { Local0 = One Local1 = "" Return (LOr (Local0, Local1)) }
        Method (DW23, 0) { Local0 = One Local1 = Buffer () {0} Return (LOr (Local0, Local1)) }
        Method (DW26, 0) { Local0 = Zero Local1 = Buffer () {0} Return (LOr (Local0, Local1)) }
        Method (DW31, 0) { Local0 = Zero Local1 = Package () {One} Return (LOr (Local0, Local1)) }
        Method (DW34, 0) { Local0 = One Local1 = One Return (LEqual (Local0, Local1)) }
        Method (DW37, 0) { Local0 = "0" Local1 = "0" Return (LEqual (Local0, Local1)) }
        Method (DW39, 0) { Local0 = Buffer () {0} Local1 = Buffer () {0} Return (LEqual (Local0, Local1)) }
        Method (DW42, 0) { Local0 = 0x100000000 Local1 = One Return (LGreater (Local0, Local1)) }
        Method (DW55, 0) { Local0 = 0xD1 If (LEqual (Local0, Buffer () {10})) { Return (2) } Return (One) }
        Method (DW59, 0) { Local0 = "123" If (Local0) { Return (2) } Return (One) }
        Method (DW61, 0) { Local0 = Buffer () {0} If (Local0) { Return (2) } Return (One) }
        Method (DW62, 0) { Return (LGreater ("b", "a")) }
        Method (DX00, 0) { Local0 = "FF" Local1 = "1" Return (LAnd (Local0, Local1)) }
        Method (DX01, 0) { Local0 = "0x10" Local1 = "1" Return (LAnd (Local0, Local1)) }
        Method (DX06, 0) { Local0 = "-1" Local1 = "1" Return (LAnd (Local0, Local1)) }
        Method (DX09, 0) { Local0 = Buffer (8) {0,0,0,0,1} Local1 = "1" Return (LAnd (Local0, Local1)) }
        Method (DX10, 0) { Local0 = 0x100000000 Local1 = "1" Return (LAnd (Local0, Local1)) }
        Method (DX14, 0) { Local0 = "0x100000000" Local1 = "1" Return (LAnd (Local0, Local1)) }
        Method (DX15, 0) { Local0 = "08" Local1 = "1" Return (LAnd (Local0, Local1)) }
        Method (DX35, 0) { Local0 = "a" Local1 = "aa" Return (LEqual (Local0, Local1)) }
        Method (DX40, 0) { Local0 = "a" Local1 = "A" Return (LGreater (Local0, Local1)) }
        Method (DX44, 0) { Local0 = Buffer () {255,0} Local1 = Buffer () {0,1} Return (LGreater (Local0, Local1)) }
        Method (DX47, 0) { Local0 = "a" Local1 = "aa" Return (LLess (Local0, Local1)) }
        Method (DX49, 0) { Local0 = Buffer () {1} Local1 = Buffer () {1,0} Return (LLess (Local0, Local1)) }
        Method (DX52, 0) { Local0 = Buffer () {1} Return (LNot (Local0)) }
        Method (DX54, 0) { Local0 = Buffer () {1} Return (LNot (LEqual (Local0, Local0))) }
        Method (DX56, 0) { Local0 = "a" Return (And (LEqual (Local0, Local0), 0xFFFFFFFF00000000)) }

        Method (DVBA, 0) {}
        Method (DZ00, 0, Serialized)
        {
            Name (V000, 0x40)
            Return (\_SB.PCI0.DZ00.V000)
        }
        Method (DZ01, 0, Serialized)
        {
            Name (V001, 0x41)
            Return (^DZ01.V001)
        }
        Method (DZ02, 0, Serialized)
        {
            Name (\_SB.PCI0.DZ02.V002, 0x42)
            Return (V002)
        }
        Method (DZ03, 0, Serialized)
        {
            Name (\_SB.PCI0.V003, 0x43)
            Return (V003)
        }
        Method (DZ04, 0) { Return (CondRefOf (\_SB.PCI0.V003)) }
        Method (DZ05, 0, Serialized)
        {
            Name (^V005, 0x45)
            Return (^V005)
        }
        Method (DZ08, 0, Serialized)
        {
            Method (\_SB.PCI0.DVBA.V008, 0) { Return (0x48) }
            Return (\_SB.PCI0.DVBA.V008 ())
        }
        Method (DZ13, 0, Serialized)
        {
            Method (DD13, 0) { Return (0x53) }
            Return (ObjectType (^DZ13.DD13))
        }
        Method (DZ14, 0, Serialized)
        {
            Name (^DV14, 0x54)
            Return (DD14 ())
        }
        Method (DD14, 0) { Return (DV14) }
        Method (DZ15, 0) { Return (CondRefOf (DV14)) }
        Name (V016, 0x56)
        Method (DZ16, 0, Serialized)
        {
            Name (V016, 0x76)
            Return (V016 + ^V016)
        }
        Method (DZ19, 0, Serialized)
        {
            Method (DD19, 0) { Return (0x59) }
            Return (\_SB.PCI0.DZ19.DD19 ())
        }
        Method (DZ20, 0, Serialized)
        {
            Name (^VV20, 0x60)
            DD20 ()
            Return (VV20)
        }
        Method (DD20, 0) { Store (0x61, VV20) }
        Method (DZ21, 0, Serialized)
        {
            Name (^VV21, 0x62)
            DD21 ()
            Local0 = Buffer () {0xFF, 0x44, 0x33}
            Return (VV21)
        }
        Method (DD21, 0) { CopyObject (Buffer () {0x23, 0x45}, VV21) }
        Method (DZ22, 0, Serialized)
        {
            Name (^VV22, 0x63)
            Local0 = DD22 ()
            Return (DerefOf (Local0))
        }
        Method (DD22, 0) { Return (RefOf (VV22)) }
        Method (DZ23, 0, Serialized)
        {
            Name (^VV23, 0x64)
            DD23 ()
            Return (DerefOf (DREF))
        }
        Name (DREF, Zero)
        Method (DD23, 0) { CopyObject (RefOf (VV23), DREF) }
        Method (DZ24, 0) { Return (ObjectType (DREF)) }
        Device (DN25) { Name (_ADR, 0xF0000001) Name (_STA, Zero) Name (VV25, 0x65) }
        Method (DZ25, 0) { Return (^DN25.VV25) }
        Method (DZ27, 0, Serialized)
        {
            Name (\_SB.PCI0.DN25.VV27, 0x67)
            Return (^DN25.VV27)
        }
        Method (DZ28, 0) { Return (CondRefOf (\_SB.PCI0.DN25.VV27)) }

        Method (EA00, 0)
        {
            Local0 = 0x40001
            Local1 = Buffer () {2}
            Local2 = Zero
            While (Local0)
            {
                Local2 += DerefOf (Index (Local1, Zero))
                Local0--
            }
            Return (Local2)
        }
        Method (EA01, 0)
        {
            Local0 = 0x10001
            Local1 = Buffer () {1}
            Local2 = Zero
            While (Local0)
            {
                If (LEqual (Local1, Buffer (256) {1})) { Break }
                Local2++
                Local0--
            }
            Return (Local2)
        }
        Method (EA02, 0)
        {
            Local0 = 0x400001
            While (Local0) { Local0-- }
            Return (Local0)
        }
        Method (EA03, 0)
        {
            Local0 = 0x2001
            Local1 = Zero
            While (Local0)
            {
                Local0--
                If (Local0 & One) { Continue }
                Local2 = Buffer (2048) {1}
                Local1 += SizeOf (Local2)
            }
            Return (Local1 + DerefOf (Local2 [Zero]))
        }

        Method (EA10, 0)
        {
            Local0 = Buffer () {0x31, 0x41}
            Local1 = Index (Local0, One)
            Local0 = Buffer () {0x32, 0x42}
            Return (DerefOf (Local1))
        }

        Method (EA11, 0, Serialized)
        {
            Local0 = Buffer () {0x31, 0x41}
            CreateByteField (Local0, One, AF11)
            Local0 = Buffer () {0x32, 0x42}
            Return (AF11)
        }

        Method (EA12, 0)
        {
            Local0 = Buffer () {0x31, 0x41}
            Local1 = RefOf (Local0)
            Local0 = Buffer () {0x32, 0x42}
            Return (DerefOf (Local1))
        }

        Method (EA13, 0)
        {
            Local0 = Buffer () {0x31, 0x41}
            Local1 = Index (Local0, One)
            CopyObject (Buffer () {0x32, 0x42}, Local0)
            Return (DerefOf (Local1))
        }

        Method (EA15, 0)
        {
            Local0 = Buffer () {0x31, 0x41}
            Local1 = Index (Local0, One)
            Local0 = Buffer () {0x32, 0x42}
            Local1 = 0x67
            Return (Local0)
        }

        Method (EA17, 0, Serialized)
        {
            Local0 = Buffer () {0x31, 0x41}
            CreateByteField (Local0, One, AF17)
            CopyObject (Buffer () {0x32, 0x42}, Local0)
            Return (AF17)
        }

        Method (EA18, 0)
        {
            Local0 = Buffer () {0x31, 0x41}
            CopyObject (Local0, Local1)
            Local0 = Buffer () {0x32, 0x42}
            Return (Local1)
        }

        Method (EA20, 0)
        {
            Local0 = Buffer () {0x31, 0x41}
            Local1 = Local0
            Local0 [Zero] = 0x65
            Return (Local1)
        }

        Method (EA22, 0)
        {
            Local0 = Package () {0x12, 0x22}
            Local1 = Index (Local0, One)
            Local0 = Package () {0x13, 0x23}
            Return (DerefOf (Local1))
        }

        Method (EA32, 0, Serialized)
        {
            Local0 = Buffer (64) {0x12, 0x21}
            Local1 = Index (Local0, One)
            Local0 = Buffer (64) {0x34, 0x43}
            Return (DerefOf (Local1))
        }

        Method (EA39, 0, Serialized)
        {
            Local0 = Buffer (128) {0x12, 0x21}
            CreateByteField (Local0, One, AF39)
            Local0 = Buffer (128) {0x34, 0x43}
            Return (AF39)
        }

        Method (EA40, 0)
        {
            Local0 = Buffer () {0x31, 0x41}
            Local1 = Index (Local0, One)
            Local0 = Buffer () {0x32, 0x42}
            Local0 [One] = 0x63
            Return (DerefOf (Local1))
        }

        Method (EA42, 0)
        {
            Local0 = Package () {0x77, 0x11}
            Local1 = Index (Local0, One)
            Local0 = Package () {0x88, 0x22}
            Local0 [One] = 0x63
            Return (DerefOf (Local1))
        }

        Method (EA43, 0, Serialized)
        {
            Name (NF43, Buffer () {0x31, 0x41})
            Local1 = Index (NF43, One)
            CopyObject (Buffer () {0x32, 0x42}, NF43)
            Return (DerefOf (Local1))
        }

        Mutex (VM00, 0)
        Mutex (VM01, 1)
        Mutex (VM03, 3)
        Event (VMEV)
        Method (VML0, 0, Serialized) { Return (0x44) }
        Method (VML1, 0, Serialized, 1) { Return (0x55) }
        Method (VMAR, 1) { Return (Wait (Arg0, Zero)) }
        Method (VM10, 0)
        {
            Local0 = Acquire (VM01, 0xFFFF)
            Local1 = Acquire (VM00, 0xFFFF)
            Release (VM01)
            Return ((Local0 << 8) | (Local1 & 0xFF))
        }
        Method (VM11, 0)
        {
            Local0 = Acquire (VM00, Zero)
            Local1 = Acquire (VM03, Zero)
            Local2 = Acquire (VM00, Zero)
            Release (VM03)
            Release (VM00)
            Return ((Local0 << 16) | (Local1 << 8) | (Local2 & 0xFF))
        }
        Method (VM12, 0) { Release (VM00) Return (One) }
        Method (VM13, 0) { Acquire (VM03, Zero) Local0 = VML0 () Release (VM03) Return (Local0) }
        Method (VM14, 0) { Acquire (VM03, Zero) Local0 = VML1 () Release (VM03) Return (Local0) }
        Method (VM15, 0) { Acquire (VM00, Zero) Local0 = VML0 () Release (VM00) Return (Local0) }
        Method (VM16, 0) { Local0 = Acquire (VM03, Zero) Release (VM03) Return (Local0) }
        Method (VMSG, 1) { Signal (Arg0) }
        Method (VMRS, 1) { Reset (Arg0) }
        Method (VMAC, 1) { Return (Acquire (Arg0, Zero)) }
        Method (VMRL, 1) { Release (Arg0) }
        Method (VM17, 0) { VMSG (RefOf (VMEV)) Return (One) }
        Method (VM18, 0) { VMRS (RefOf (VMEV)) Return (One) }
        Method (VM19, 0) { Return (VMAC (RefOf (VM00))) }
        Method (VM20, 0) { VMRL (RefOf (VM00)) Return (One) }
        Method (VM22, 0) { Local0 = RefOf (VML0) Local0 = 0x12 Return (Local0) }
        Method (VM23, 0) { Local0 = RefOf (VML0) CopyObject (0x12, Local0) Return (Local0) }
        Method (VM21, 0) { Return (VMAR (RefOf (VMEV))) }
        Name (VINA, Zero)
        Name (VINB, Zero)
        Name (VINC, Zero)
        Name (VIND, Zero)
        Name (VINE, Zero)
        Name (VINF, Zero)
        Name (VING, Zero)
        Name (VPST, "12340002")
        Name (VPKA, Package () { 0, One, VPST })
        Name (VPKB, Package () { 0, One, VPST })
        Method (VPGT, 1) { Local0 = Arg0 [2] Return (DerefOf (Local0)) }
        Method (VPEQ, 2) { If (Arg0 == Arg1) { Return (One) } Return (Zero) }
        Method (VP01, 0) { Return (VPEQ (VPGT (VPKA), "12340002")) }
        Method (VP02, 0) { CopyObject (VPKB, VPKA) Return (VPEQ (VPGT (VPKA), "12340002")) }
        Method (VP03, 0, Serialized)
        {
            Name (VPKC, Package () { 0, One, VPST })
            Return (VPEQ (VPGT (VPKC), "12340002"))
        }
        Method (VP04, 0, Serialized)
        {
            Name (VPST, "abc")
            Name (VPKC, Package () { 0, One, VPST })
            Return (VPEQ (VPGT (VPKC), "abc"))
        }
        Method (VP05, 0) { Local0 = VPKA Return (VPEQ (VPGT (Local0), "12340002")) }
        Method (VI00, 0) { Return (VINA) }
        Method (VI01, 0) { Return (VINB) }
        Method (VI02, 0) { Return (VINC) }
        Method (VI03, 0) { Return (VIND) }
        Method (VI04, 0) { Return (VINE) }
        Method (VI05, 0) { Return (VINF) }
        Method (VI06, 0) { Return (VING) }
    }
    Scope (\_SB)
    {
        Device (LBIA)
        {
            Name (_HID, "LBRT0001")
            Method (_STA) { Return (0x0F) }
            Method (_INI) { \_SB.PCI0.VINA++ }
        }
        Device (LBIB)
        {
            Name (_HID, "LBRT0002")
            Method (_STA) { Return (Zero) }
            Method (_INI) { \_SB.PCI0.VINB++ }
            Device (CHLD)
            {
                Name (_ADR, Zero)
                Method (_INI) { \_SB.PCI0.VINE++ }
            }
        }
        Device (LBIC)
        {
            Name (_HID, "LBRT0003")
            Method (_STA) { Return (0x08) }
            Method (_INI) { \_SB.PCI0.VINC++ }
            Device (CHLD)
            {
                Name (_ADR, Zero)
                Method (_INI) { \_SB.PCI0.VIND++ }
            }
            Device (NODE)
            {
                Name (_HID, "LBRT0005")
                Method (_STA) { Return (0x0F) }
                Method (_INI) { \_SB.PCI0.VING++ }
            }
        }
        Device (LBIF)
        {
            Name (_HID, "LBRT0004")
            Method (_INI) { \_SB.PCI0.VINF++ }
        }
    }
}
