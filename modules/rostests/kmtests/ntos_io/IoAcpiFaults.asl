/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tables that name objects no table defines: each fault lies between two names, FBnn and FAnn
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * One table for each fault: iasl -oa -ve -D FAULT<number> -p fault<number> IoAcpiFaults.asl.
 * Firmware gives every table an OEM table ID of its own
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "FAULTS", 1)
{
    External (\_SB.PCI0, DeviceObj)
#ifdef FAULT0
    External (\_SB.PCI0.NONE, IntObj)
    Name (\_SB.PCI0.FB00, 1)
    OperationRegion (\_SB.PCI0.FR00, SystemMemory, \_SB.PCI0.NONE, 4)
    Name (\_SB.PCI0.FA00, 1)
#endif
#ifdef FAULT1
    External (\_SB.PCI0.NONE, DeviceObj)
    Name (\_SB.PCI0.FB01, 1)
    Scope (\_SB.PCI0.NONE)
    {
        Name (FX01, 1)
    }
    Name (\_SB.PCI0.FA01, 1)
#endif
#ifdef FAULT2
    External (\_SB.PCI0.NONE, DeviceObj)
    Name (\_SB.PCI0.FB02, 1)
    Device (\_SB.PCI0.NONE.FX02)
    {
        Name (_ADR, 1)
    }
    Name (\_SB.PCI0.FA02, 1)
#endif
#ifdef FAULT3
    External (\_SB.PCI0.NONE, IntObj)
    Name (\_SB.PCI0.FB03, 1)
    If (\_SB.PCI0.NONE == 1)
    {
        Name (\_SB.PCI0.FX03, 1)
    }
    Name (\_SB.PCI0.FA03, 1)
#endif
#ifdef FAULT4
    External (\_SB.PCI0.NONE, IntObj)
    Name (\_SB.PCI0.FB04, 1)
    \_SB.PCI0.NONE = 1
    Name (\_SB.PCI0.FA04, 1)
#endif
#ifdef FAULT5
    External (\_SB.PCI0.NONE, OpRegionObj)
    Name (\_SB.PCI0.FB05, 1)
    Field (\_SB.PCI0.NONE, ByteAcc, NoLock, Preserve)
    {
        FX05, 8
    }
    Name (\_SB.PCI0.FA05, 1)
#endif
#ifdef FAULT6
    External (\_SB.PCI0.NONE, DeviceObj)
    Name (\_SB.PCI0.FB06, 1)
    Method (\_SB.PCI0.NONE.FX06)
    {
        Return (1)
    }
    Name (\_SB.PCI0.FA06, 1)
#endif
#ifdef FAULT7
    /* The fault lies in the body of a device */
    External (\_SB.PCI0.NONE, IntObj)
    Name (\_SB.PCI0.FB07, 1)
    Method (\_SB.PCI0.FI07) { Return (CondRefOf (\_SB.PCI0.FD07.FX07)) }
    Method (\_SB.PCI0.FJ07) { Return (CondRefOf (\_SB.PCI0.FD07.FY07)) }
    Device (\_SB.PCI0.FD07)
    {
        Name (_ADR, 0x00FF0007)
        Name (FX07, 1)
        OperationRegion (FR07, SystemMemory, \_SB.PCI0.NONE, 4)
        Name (FY07, 1)
    }
    Name (\_SB.PCI0.FA07, 1)
#endif
#ifdef FAULT8
    External (\_SB.PCI0.NONE, BuffObj)
    Name (\_SB.PCI0.FB08, 1)
    CreateDWordField (\_SB.PCI0.NONE, 0, \_SB.PCI0.FX08)
    Name (\_SB.PCI0.FA08, 1)
#endif
#ifdef FAULT9
    External (\_SB.PCI0.NONE, MethodObj)
    Name (\_SB.PCI0.FB09, 1)
    \_SB.PCI0.NONE ()
    Name (\_SB.PCI0.FA09, 1)
#endif
#ifdef FAULT10
    /* An element of a package has no object behind its name */
    External (\_SB.PCI0.NONE, DeviceObj)
    Name (\_SB.PCI0.FB10, 1)
    Name (\_SB.PCI0.FN0, 0x1234)
    Name (\_SB.PCI0.FN1, "text")
    Name (\_SB.PCI0.FN2, Buffer () { 1, 2 })
    Name (\_SB.PCI0.FN3, Package () { 1 })
    Method (\_SB.PCI0.FN4) { Return (7) }
    Mutex (\_SB.PCI0.FN5, 0)
    Event (\_SB.PCI0.FN6)
    OperationRegion (\_SB.PCI0.FN7, SystemIO, 0x80, 1)
    PowerResource (\_SB.PCI0.FN8, 0, 0) { Method (_STA) { Return (1) } Method (_ON) { } Method (_OFF) { } }
    ThermalZone (\_SB.PCI0.FN9) { }
    Name (\_SB.PCI0.FP10, Package () {
        \_SB.PCI0.NONE, 0x55, \_SB.PCI0, \_SB.PCI0.FN0, \_SB.PCI0.FN1, \_SB.PCI0.FN2, \_SB.PCI0.FN3,
        \_SB.PCI0.FN4, \_SB.PCI0.FN5, \_SB.PCI0.FN6, \_SB.PCI0.FN7, \_SB.PCI0.FN8, \_SB.PCI0.FN9 })
    Method (\_SB.PCI0.FC10) { Return (SizeOf (\_SB.PCI0.FP10)) }
    Method (\_SB.PCI0.FD10) { Return (DerefOf (\_SB.PCI0.FP10 [1])) }
    /* A digit for the type of each element, the first one lowest */
    Method (\_SB.PCI0.FE10)
    {
        Local0 = 0
        Local1 = SizeOf (\_SB.PCI0.FP10)
        While (Local1)
        {
            Local1--
            Local0 = (Local0 << 4) | ObjectType (\_SB.PCI0.FP10 [Local1])
        }
        Return (Local0)
    }
    Method (\_SB.PCI0.FF10) { Return (ObjectType (DerefOf (\_SB.PCI0.FP10 [2]))) }
    Method (\_SB.PCI0.FG10) { Return (DerefOf (DerefOf (\_SB.PCI0.FP10 [3]))) }
    Method (\_SB.PCI0.FH10) { Return (DerefOf (\_SB.PCI0.FP10 [3])) }
    /* The same package made by a method */
    Method (\_SB.PCI0.FI10, 0, Serialized)
    {
        Local2 = Package () { \_SB.PCI0, \_SB.PCI0.FN0, \_SB.PCI0.FN1, \_SB.PCI0.FN3, \_SB.PCI0.FN4 }
        Local0 = 0
        Local1 = SizeOf (Local2)
        While (Local1)
        {
            Local1--
            Local0 = (Local0 << 4) | ObjectType (Local2 [Local1])
        }
        Return (Local0)
    }
    Name (\_SB.PCI0.FA10, 1)
#endif
#ifdef FAULT11
    External (\_SB.PCI0.NONE, IntObj)
    Name (\_SB.PCI0.FB11, 1)
    Alias (\_SB.PCI0.NONE, \_SB.PCI0.FX11)
    Name (\_SB.PCI0.FA11, 1)
#endif
#ifdef FAULT12
    Name (\_SB.PCI0.FB12, 1)
    DataTableRegion (\_SB.PCI0.FR12, "NONE", "", "")
    Name (\_SB.PCI0.FA12, 1)
#endif
#ifdef FAULT13
    /* Names the firmware's own table has: an object of another kind and a device */
    Name (\_SB.PCI0.FB13, 1)
    External (\_SB.PCI0._HID, IntObj)
    Name (\_SB.PCI0._HID, "LBR0013")
    Name (\_SB.PCI0.FA13, 1)
#endif
#ifdef FAULT14
    External (\_SB.PCI0.NONE, DeviceObj)
    Name (\_SB.PCI0.FB14, 1)
    PowerResource (\_SB.PCI0.NONE.FX14, 0, 0) { Method (_STA) { Return (1) } Method (_ON) { } Method (_OFF) { } }
    Name (\_SB.PCI0.FA14, 1)
#endif
#ifdef FAULT15
    External (\_SB.PCI0.NONE, DeviceObj)
    Name (\_SB.PCI0.FB15, 1)
    Name (\_SB.PCI0.NONE.FX15, 1)
    Name (\_SB.PCI0.FA15, 1)
#endif
#ifdef FAULT16
    /* The second table with the same names */
    Name (\_SB.PCI0.FB16, 1)
    OperationRegion (\_SB.PCI0.FR16, SystemIO, 0x80, 1)
    Field (\_SB.PCI0.FR16, ByteAcc, NoLock, Preserve)
    {
        FB16, 8
    }
    Name (\_SB.PCI0.FA16, 1)
#endif
#ifdef FAULT17
    Name (\_SB.PCI0.FB17, 1)
    Device (\_SB.PCI0)
    {
        Name (_ADR, 0)
    }
    Name (\_SB.PCI0.FA17, 1)
#endif
#ifdef FAULT18
    Name (\_SB.PCI0.FB18, 1)
    Method (\_SB.PCI0._HID) { Return (0) }
    Name (\_SB.PCI0.FA18, 1)
#endif
#ifdef FAULT19
    /* Loads the next table, whose second name is a duplicate */
    Name (\_SB.PCI0.FB19, 1)
    Name (\_SB.PCI0.FA19, 1)
    Method (\_SB.PCI0.FL19, 0, Serialized) { Return (LoadTable ("OEM1", "LBRNT0", "FAULT20", "", "", Zero)) }
#endif
#ifdef FAULT20
    Name (\_SB.PCI0.FM19, 1)
    Name (\_SB.PCI0.FB19, 1)
    Name (\_SB.PCI0.FN19, 1)
#endif
#ifdef FAULT21
    /* A device with a faulty object and one after it */
    Name (\_SB.PCI0.FB21, 1)
    Device (\_SB.FD21)
    {
        Name (_HID, "LBR0021")
        Name (FDV0, 1)
        Method (_CRS) { Local0 = 1 Return (Local0) }
    }
    Device (\_SB.FE21)
    {
        Name (_HID, "LBR0121")
        Name (FEV0, 1)
    }
    Name (\_SB.PCI0.FA21, 1)
#endif
#ifdef FAULT22
    Name (\_SB.PCI0.FB22, 1)
    Device (\_SB.FD22)
    {
        Name (_HID, "LBR0022")
        Name (FDV1, 1)
        Name (CRSB, Buffer () { 0x47, 0x01, 0x80, 0x00, 0x80 })
        Method (_CRS) { Local0 = CRSB Return (Local0) }
    }
    Device (\_SB.FE22)
    {
        Name (_HID, "LBR0122")
        Name (FEV1, 1)
    }
    Name (\_SB.PCI0.FA22, 1)
#endif
#ifdef FAULT23
    Name (\_SB.PCI0.FB23, 1)
    Device (\_SB.FD23)
    {
        Name (_HID, "LBR0023")
        Name (FDV2, 1)
        Name (CRSB, Buffer () { 0x47, 0x01, 0x80, 0x00, 0x80, 0x00, 0x01, 0x01 })
        Method (_CRS) { Local0 = CRSB Return (Local0) }
    }
    Device (\_SB.FE23)
    {
        Name (_HID, "LBR0123")
        Name (FEV2, 1)
    }
    Name (\_SB.PCI0.FA23, 1)
#endif
#ifdef FAULT24
    Name (\_SB.PCI0.FB24, 1)
    Device (\_SB.FD24)
    {
        Name (_HID, "LBR0024")
        Name (FDV3, 1)
        Method (_CRS) { Local0 = 0 Return (1 / Local0) }
    }
    Device (\_SB.FE24)
    {
        Name (_HID, "LBR0124")
        Name (FEV3, 1)
    }
    Name (\_SB.PCI0.FA24, 1)
#endif
#ifdef FAULT25
    Name (\_SB.PCI0.FB25, 1)
    Device (\_SB.FD25)
    {
        Name (_HID, "LBR0025")
        Name (FDV4, 1)
        Method (_STA) { Local0 = 0 Return (1 / Local0) }
    }
    Device (\_SB.FE25)
    {
        Name (_HID, "LBR0125")
        Name (FEV4, 1)
    }
    Name (\_SB.PCI0.FA25, 1)
#endif
#ifdef FAULT26
    Name (\_SB.PCI0.FB26, 1)
    Device (\_SB.FD26)
    {
        Name (_HID, "LBR0026")
        Name (FDV5, 1)
        Method (_STA) { Local0 = "text" Return (Local0) }
    }
    Device (\_SB.FE26)
    {
        Name (_HID, "LBR0126")
        Name (FEV5, 1)
    }
    Name (\_SB.PCI0.FA26, 1)
#endif
#ifdef FAULT27
    Name (\_SB.PCI0.FB27, 1)
    Device (\_SB.FD27)
    {
        Name (_HID, "LBR0027")
        Name (FDV6, 1)
        Method (_UID) { Local0 = 0 Return (1 / Local0) }
    }
    Device (\_SB.FE27)
    {
        Name (_HID, "LBR0127")
        Name (FEV6, 1)
    }
    Name (\_SB.PCI0.FA27, 1)
#endif
#ifdef FAULT28
    Name (\_SB.PCI0.FB28, 1)
    Device (\_SB.FD28)
    {
        Name (_HID, "LBR0028")
        Name (FDV7, 1)
        Method (_CID) { Local0 = 0 Return (1 / Local0) }
    }
    Device (\_SB.FE28)
    {
        Name (_HID, "LBR0128")
        Name (FEV7, 1)
    }
    Name (\_SB.PCI0.FA28, 1)
#endif
#ifdef FAULT29
    Name (\_SB.PCI0.FB29, 1)
    Device (\_SB.FD29)
    {
        Name (_HID, EisaId ("PNP0A03"))
        Name (FDV8, 1)
        Name (_BBN, 0x180)
        Name (_UID, 29)
        Name (_CRS, ResourceTemplate ()
        {
            WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0x80, 0x8F, 0, 0x10)
        })
    }
    Device (\_SB.FE29)
    {
        Name (_HID, "LBR0129")
        Name (FEV8, 1)
    }
    Name (\_SB.PCI0.FA29, 1)
#endif
#ifdef FAULT30
    Name (\_SB.PCI0.FB30, 1)
    Device (\_SB.FD30)
    {
        Name (_HID, EisaId ("PNP0A03"))
        Name (FDV9, 1)
        Name (_SEG, 0x10000)
        Name (_BBN, 0x80)
        Name (_UID, 30)
        Name (_CRS, ResourceTemplate ()
        {
            WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0x80, 0x8F, 0, 0x10)
        })
    }
    Device (\_SB.FE30)
    {
        Name (_HID, "LBR0130")
        Name (FEV9, 1)
    }
    Name (\_SB.PCI0.FA30, 1)
#endif
#ifdef FAULT31
    Name (\_SB.PCI0.FB31, 1)
    Device (\_SB.FD31)
    {
        Name (_HID, "LBR0031")
        Name (FDVA, 1)
        /* A port, a memory range descriptor that is too short and another port */
        Name (CRSB, Buffer () { 0x47, 0x01, 0x80, 0x00, 0x80, 0x00, 0x01, 0x01, 0x87, 0x03, 0x00, 0x00, 0x0C, 0x01, 0x47, 0x01, 0x84, 0x00, 0x84, 0x00, 0x01, 0x01, 0x79, 0x00 })
        Method (_CRS) { Local0 = CRSB Return (Local0) }
    }
    Device (\_SB.FE31)
    {
        Name (_HID, "LBR0131")
        Name (FEVA, 1)
    }
    Name (\_SB.PCI0.FA31, 1)
#endif
#ifdef FAULT32
    Name (\_SB.PCI0.FB32, 1)
    Device (\_SB.FD32)
    {
        Name (_HID, "LBR0032")
        Name (FDVB, 1)
        Name (_CRS, ResourceTemplate () { IO (Decode16, 0x80, 0x80, 1, 1) IO (Decode16, 0x84, 0x84, 1, 1) })
    }
    Device (\_SB.FE32)
    {
        Name (_HID, "LBR0132")
        Name (FEVB, 1)
    }
    Name (\_SB.PCI0.FA32, 1)
#endif
#ifdef FAULT33
    Name (\_SB.PCI0.FB33, 1)
    Device (\_SB.FD33)
    {
        Name (_HID, EisaId ("PNP0A03"))
        Name (FDVC, 1)
        Method (_BBN) { Local0 = 0 Return (1 / Local0) }
        Name (_UID, 33)
        Name (_CRS, ResourceTemplate ()
        {
            WordBusNumber (ResourceProducer, MinFixed, MaxFixed, PosDecode, 0, 0x80, 0x8F, 0, 0x10)
        })
    }
    Device (\_SB.FE33)
    {
        Name (_HID, "LBR0133")
        Name (FEVC, 1)
    }
    Name (\_SB.PCI0.FA33, 1)
#endif
#ifdef FAULT34
    Name (\_SB.PCI0.FB34, 1)
    Device (\_SB.FD34)
    {
        Name (_HID, "LBR0034")
        Name (FDVD, 1)
        Method (_ADR) { Local0 = 0 Return (1 / Local0) }
        Method (_RMV) { Local0 = 0 Return (1 / Local0) }
    }
    Device (\_SB.FE34)
    {
        Name (_HID, "LBR0134")
        Name (FEVD, 1)
    }
    Name (\_SB.PCI0.FA34, 1)
#endif
#ifdef FAULT35
    External (\_SB.NONE, PowerResObj)
    Name (\_SB.PCI0.FB35, 1)
    PowerResource (\_SB.FR35, 0, 0)
    {
        Name (STAT, 0)
        Method (_STA) { Return (STAT) }
        Method (_ON) { STAT = 1 }
        Method (_OFF) { STAT = 0 }
    }
    Device (\_SB.FD35)
    {
        Name (_HID, "LBR0035")
        Name (FDVE, 1)
        Name (_PR0, Package () { \_SB.NONE, \_SB.FR35 })
    }
    Device (\_SB.FE35)
    {
        Name (_HID, "LBR0135")
        Name (FEVE, 1)
    }
    Name (\_SB.PCI0.FA35, 1)
#endif
#ifdef FAULT36
    External (\_SB.NONE, PowerResObj)
    Name (\_SB.PCI0.FB36, 1)
    PowerResource (\_SB.FR36, 0, 0)
    {
        Name (STAT, 0)
        Method (_STA) { Return (STAT) }
        Method (_ON) { STAT = 1 }
        Method (_OFF) { STAT = 0 }
    }
    Device (\_SB.FD36)
    {
        Name (_HID, "LBR0036")
        Name (FDVF, 1)
        Name (_PRW, Package () { 0x0D, 3, \_SB.NONE, \_SB.FR36 })
    }
    Device (\_SB.FE36)
    {
        Name (_HID, "LBR0136")
        Name (FEVF, 1)
    }
    Name (\_SB.PCI0.FA36, 1)
#endif
}
