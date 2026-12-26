/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Set the Q35 test functions' boot addresses before PCI discovery
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "PCIRANGE", 1)
{
    Scope (\_SB)
    {
        Device (LB17)
        {
            Name (_HID, "LBR0017")
            OperationRegion (PREG, SystemIO, 0xCF8, 8)
            Field (PREG, DWordAcc, NoLock, Preserve) { ADDR, 32, DATA, 32 }
            Field (PREG, WordAcc, NoLock, Preserve) { Offset (4), WORD, 16 }
            OperationRegion (DREG, SystemIO, 0x505, 1)
            Field (DREG, ByteAcc, NoLock, Preserve) { DBUG, 8 }
            Method (_INI, 0, Serialized)
            {
                Local0 = ADDR
                ADDR = 0x80000000
                Local1 = (DATA == 0x29C08086)
                Local2 = 0x0C
                While (Local2 <= 0x10)
                {
                    Local3 = Zero
                    If (Local2 == 0x0F) { Local3 = 0xB0000 }
                    If (Local1) { PORT (Local2, Local3) }
                    Else { MMIO (Local2, Local3) }
                    Local2++
                }
                ADDR = Local0
            }
            Method (PORT, 2, Serialized)
            {
                Local0 = 0x80000000 | (Arg0 << 11)
                ADDR = Local0
                If (DATA != 0x000D1B36) { Return }
                ADDR = Local0 + 4
                WORD = Zero
                ADDR = Local0 + 0x10
                DATA = Arg1
                If ((DATA & 0xFFFFFFF0) != Arg1) { Return }
                ADDR = Local0 + 0x14
                DATA = Zero
                If (DATA) { Return }
                If (Arg0 == 0x10)
                {
                    ADDR = Local0 + 0x18
                    DATA = Zero
                    If (DATA != One) { Return }
                }
                If (Arg1)
                {
                    ADDR = Local0 + 4
                    WORD = 2
                }
                DBUG = 0x41 + (Arg0 - 0x0C)
            }
            Method (MMIO, 2, Serialized)
            {
                DataTableRegion (MC17, "MCFG", "", "")
                Field (MC17, DWordAcc, NoLock, Preserve)
                {
                    Offset (0x2C), ECAM, 64, SEGM, 16, FBUS, 8
                }
                If (!ECAM || SEGM || FBUS) { Return }
                OperationRegion (CREG, SystemMemory, ECAM + (Arg0 << 15), 0x1C)
                Field (CREG, DWordAcc, NoLock, Preserve)
                {
                    CARD, 32, Offset (0x10), BAR0, 32, BAR1, 32, BAR2, 32
                }
                Field (CREG, WordAcc, NoLock, Preserve) { Offset (4), CCMD, 16 }
                If (CARD != 0x000D1B36) { Return }
                CCMD = Zero
                BAR0 = Arg1
                BAR1 = Zero
                If (((BAR0 & 0xFFFFFFF0) != Arg1) || BAR1) { Return }
                If (Arg0 == 0x10)
                {
                    BAR2 = Zero
                    If (BAR2 != One) { Return }
                }
                If (Arg1) { CCMD = 2 }
                DBUG = 0x41 + (Arg0 - 0x0C)
            }
        }
    }
}
