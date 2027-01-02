/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI operation regions on the QEMU root port and test endpoints
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "PCITEST1", 1)
{
    External (\_SB.PCI0, DeviceObj)
    External (\_SB.PCI0.SF0, DeviceObj)
    External (\_SB.PCI0.SF0.S00, DeviceObj)
    External (\_SB.PCI0.SE8, DeviceObj)
    Scope (\_SB.PCI0)
    {
        Name (LBTS, "LiberNT PCI test")
        OperationRegion (UPRR, PCI_Config, 0, 0x40)
        Field (UPRR, DWordAcc, NoLock, Preserve) { UPRI, 32 }
        Method (UP04, 0) { Return (UPRI) }
        Scope (\_SB.PCI0.SF0)
        {
            OperationRegion (UPBR, PCI_Config, 0, 0x40)
            Field (UPBR, DWordAcc, NoLock, Preserve) { UPBI, 32 }
            Field (UPBR, ByteAcc, NoLock, Preserve) { Offset (0x19), UPBB, 8 }
            Device (UPMS) {
                Name (_ADR, 0x00010000)
                OperationRegion (UPMR, PCI_Config, 0, 0x40)
                Field (UPMR, DWordAcc, NoLock, Preserve) { UPMI, 32, UPMD, 32 }
            }
            Device (UPNA) {
                Name (_HID, "LBR0005")
                Name (_STA, Zero)
                OperationRegion (UPNR, PCI_Config, 0, 0x40)
                Field (UPNR, DWordAcc, NoLock, Preserve) { UPNI, 32 }
                Device (UPNF) {
                    Name (_ADR, Zero)
                    OperationRegion (UPFR, PCI_Config, 0, 0x40)
                    Field (UPFR, DWordAcc, NoLock, Preserve) { UPFI, 32 }
                }
            }
        }
        Scope (\_SB.PCI0.SF0.S00)
        {
            OperationRegion (UPER, PCI_Config, 0, 0x40)
            Field (UPER, DWordAcc, NoLock, Preserve) { UPEI, 32 }
            Device (UPCH) {
                Name (_ADR, 0x00010000)
                OperationRegion (UPCR, PCI_Config, 0, 0x40)
                Field (UPCR, DWordAcc, NoLock, Preserve) { UPCI, 32 }
            }
        }
        Scope (\_SB.PCI0.SE8)
        {
            OperationRegion (UPDR, PCI_Config, 0, 0x40)
            Field (UPDR, DWordAcc, NoLock, Preserve) { UPDI, 32 }
            Field (UPDR, ByteAcc, NoLock, Preserve) { Offset (0x0C), UPCL, 8, Offset (0x3C), UPIL, 8 }
            Method (UPCT, 0, Serialized)
            {
                If (UPDI != 0x00051B36) { Return (Ones) }
                Local0 = UPCL
                UPCL = Local0 ^ 0x5A
                Local1 = UPCL ^ Local0
                UPCL = Local0
                Return (Local1)
            }
            Method (UPIT, 0, Serialized)
            {
                If (UPDI != 0x00051B36) { Return (Ones) }
                Local0 = UPIL
                UPIL = Local0 ^ 0x5A
                Local1 = UPIL ^ Local0
                UPIL = Local0
                Return (Local1)
            }
        }
        Method (UP10, 0) { Return (\_SB.PCI0.SF0.UPBI) }
        Method (UP11, 0) { Return (\_SB.PCI0.SF0.UPBB) }
        Method (UP12, 0) { Return (\_SB.PCI0.SF0.S00.UPEI) }
        Method (UP13, 0) { Return (\_SB.PCI0.SF0.UPMS.UPMI) }
        Method (UP14, 0) { Return (\_SB.PCI0.SF0.UPMS.UPMD) }
        Method (UP15, 0) { Return (\_SB.PCI0.SF0.UPNA.UPNI) }
        Method (UP16, 0) { Return (\_SB.PCI0.SF0.UPNA.UPNF.UPFI) }
        Method (UP17, 0) { Return (\_SB.PCI0.SF0.S00.UPCH.UPCI) }
        Method (UP18, 0) { Return (\_SB.PCI0.SE8.UPDI) }
        Method (UP19, 0) { Return (\_SB.PCI0.SE8.UPCT ()) }
        Method (UP20, 0) { Return (\_SB.PCI0.SE8.UPIT ()) }
    }
}
