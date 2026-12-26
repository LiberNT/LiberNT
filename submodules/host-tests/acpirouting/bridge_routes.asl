/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Interrupt routes that depend on _PIC, below a root whose _BBN is a method
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LIBRNT", "ROUTES", 1)
{
    Name (PICM, Zero)
    Name (DISA, Zero)
    Name (DISB, Zero)
    Name (DISC, Zero)
    Name (DISD, Zero)
    Name (DISE, Zero)
    Name (BADP, Zero)
    Method (_PIC, 1) { \_SB.PCI0.LPC.IDX = Arg0  PICM = Arg0 }
    Scope (\_SB)
    {
        Device (PCI0)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Method (_BBN) { Return (Zero) }
            Name (BASE, Zero)
            Device (HOST)
            {
                Name (_ADR, Zero)
                OperationRegion (CFG, PCI_Config, 0, 0x100)
                Field (CFG, DWordAcc, NoLock, Preserve) { Offset (0x48), MHEN, 1, , 14, MHBR, 17 }
            }
            Method (GMHB, 0, Serialized)
            {
                If (BASE == Zero) { BASE = (^HOST.MHBR << 15) }
                Return (BASE)
            }
            OperationRegion (BARR, SystemMemory, (GMHB () + 0x8100), 4)
            Name (LAST, Zero)
            Method (_PRT)
            {
                If (PICM) { Return (Package () { Package () { 0x0002FFFF, 0, 0, 40 }, Package () { 0x0001FFFF, 1, 0, 41 } }) }
                Return (Package () { Package () { 0x0002FFFF, 0, \_SB.LNKA, 0 } })
            }
            Device (LPC)
            {
                Name (_ADR, 0x00140003)
                OperationRegion (CFG, PCI_Config, 0x40, 4)
                Field (CFG, ByteAcc, NoLock, Preserve) { IDX, 8 }
            }
            Device (GP17)
            {
                Name (_ADR, 0x00080001)
                Method (_PRT)
                {
                    If (PICM) { Return (Package () { Package () { 0xFFFF, 0, 0, 52 }, Package () { 0xFFFF, 3, 0, 55 } }) }
                    Return (Package () { Package () { 0xFFFF, 0, \_SB.LNKA, 0 } })
                }
            }
            Device (GP18)
            {
                Name (_ADR, 0x00080002)
                Method (_PRT) { Return (Package () { Package () { 0xFFFF, 0, 0, 60 } }) }
            }
            Device (GP19)
            {
                Name (_ADR, 0x00080003)
                Method (_PRT)
                {
                    If (BADP) { Return (BADP) }
                    Return (Package () { Package () { 0xFFFF, 0, \_SB.LNKB, 0 } })
                }
            }
        }
        Device (NUM0)
        {
            Name (_HID, EisaId ("PNP0A03"))
            Name (SEEN, Zero)
            Method (_BBN)
            {
                SEEN = ^FUNC.IDEN
                Return (9)
            }
            Device (FUNC)
            {
                Name (_ADR, Zero)
                OperationRegion (CFG, PCI_Config, 0, 4)
                Field (CFG, DWordAcc, NoLock, Preserve) { IDEN, 32 }
            }
        }
        Device (NUM1)
        {
            Method (_HID) { Return (EisaId ("PNP0A03")) }
            Device (FUNC)
            {
                Method (_ADR) { Return (0x00080001) }
                OperationRegion (CFG, PCI_Config, 0, 4)
                Field (CFG, DWordAcc, NoLock, Preserve) { IDEN, 32 }
            }
        }
        Device (NUM2)
        {
            Name (_HID, EisaId ("PNP0A03"))
            Method (_BBN) { Local0 = 0 Return (1 / Local0) }
            Device (FUNC)
            {
                Method (_ADR) { Local0 = 0 Return (1 / Local0) }
                OperationRegion (CFG, PCI_Config, 0, 4)
                Field (CFG, DWordAcc, NoLock, Preserve) { IDEN, 32 }
            }
        }
        Device (LNKA)
        {
            Name (_HID, EisaId ("PNP0C0F"))
            Name (_CRS, ResourceTemplate () { IRQNoFlags () {} })
            Method (_DIS) { DISA++ }
        }
        Device (LNKB)
        {
            Name (_HID, EisaId ("PNP0C0F"))
            Method (_DIS) { DISB++ }
        }
        Device (LNKC)
        {
            Name (_HID, "PNP0C0F")
            Name (_STA, 0x09)
            Method (_DIS) { DISC++ }
        }
        Device (LNKD)
        {
            Name (_HID, EisaId ("PNP0C0F"))
        }
        Device (LNKE)
        {
            Name (_HID, EisaId ("PNP0C0F"))
            Name (_STA, Zero)
            Method (_DIS) { DISD++ }
        }
        Device (PRTP)
        {
            Name (_HID, EisaId ("PNP0501"))
            Method (_DIS) { DISE++ }
        }
    }
}
