/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Interrupt routes that depend on _PIC, below a root whose _BBN is a method
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LIBRNT", "ROUTES", 1)
{
    Name (PICM, Zero)
    Method (_PIC, 1) { \_SB.PCI0.LPC.IDX = Arg0  PICM = Arg0 }
    Scope (\_SB)
    {
        Device (PCI0)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Method (_BBN) { Return (Zero) }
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
        }
        Device (LNKA)
        {
            Name (_HID, EisaId ("PNP0C0F"))
            Name (_CRS, ResourceTemplate () { IRQNoFlags () {} })
        }
    }
}
