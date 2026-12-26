/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Leave a Q35 test port and its two functions unconfigured before PCI enumeration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "PCICLEAR", 1)
{
    Scope (\_SB)
    {
        Device (LB14)
        {
            Name (_HID, "LBR0014")
            OperationRegion (PREG, SystemIO, 0xCF8, 8)
            Field (PREG, DWordAcc, NoLock, Preserve) { ADDR, 32, DATA, 32 }
            Field (PREG, WordAcc, NoLock, Preserve) { Offset (4), WORD, 16 }
            OperationRegion (DREG, SystemIO, 0x505, 1)
            Field (DREG, ByteAcc, NoLock, Preserve) { DBUG, 8 }
            Method (_INI, 0, Serialized)
            {
                DBUG = 0x41
                Local0 = ADDR
                ADDR = 0x80000000
                If (DATA != 0x29C08086)
                {
                    ADDR = Local0
                    MMIO ()
                    Return
                }
                DBUG = 0x42
                ADDR = 0x80005000
                If (DATA == 0x000C1B36)
                {
                    DBUG = 0x43
                    ADDR = 0x80005018
                    Local1 = 0x80000000 | ((DATA & 0xFF00) << 8)
                    ADDR = Local1
                    Local2 = DATA
                    ADDR = Local1 + 0x800
                    If ((Local2 == 0x000D1B36) && (DATA == 0x00051B36))
                    {
                        DBUG = 0x44
                        ADDR = Local1 + 4
                        WORD = Zero
                        ADDR = Local1 + 0x10
                        DATA = Zero
                        ADDR = Local1 + 0x14
                        DATA = Zero
                        ADDR = Local1 + 0x804
                        WORD = Zero
                        ADDR = Local1 + 0x810
                        DATA = Zero
                        ADDR = Local1 + 0x814
                        DATA = Zero
                        ADDR = Local1 + 0x818
                        DATA = Zero
                        ADDR = Local1 + 0x81C
                        DATA = Zero
                        ADDR = Local1 + 0x10
                        If ((DATA & 0xFFFFFFF0) == Zero)
                        {
                            DBUG = 0x45
                            ADDR = 0x80005004
                            WORD = Zero
                            ADDR = 0x8000501C
                            WORD = 0xF0
                            ADDR = 0x80005020
                            DATA = 0xFFF0
                            ADDR = 0x80005024
                            DATA = 0xFFF0
                            ADDR = 0x80005028
                            DATA = Zero
                            ADDR = 0x8000502C
                            DATA = Zero
                            ADDR = 0x80005030
                            DATA = Zero
                            ADDR = 0x80005018
                            DATA = Zero
                            If ((DATA & 0xFFFFFF) == Zero) { DBUG = 0x46 }
                        }
                    }
                }
                ADDR = Local0
            }
            Method (MMIO, 0, Serialized)
            {
                DataTableRegion (MC14, "MCFG", "", "")
                Field (MC14, DWordAcc, NoLock, Preserve)
                {
                    Offset (0x2C), ECAM, 64, SEGM, 16, FBUS, 8, LBUS, 8
                }
                If (!ECAM || SEGM || FBUS) { Return }
                OperationRegion (HREG, SystemMemory, ECAM, 4)
                Field (HREG, DWordAcc, NoLock, Preserve) { HOST, 32 }
                If (HOST != 0x29C08086) { Return }
                DBUG = 0x42
                OperationRegion (PREG, SystemMemory, ECAM + 0x50000, 0x34)
                Field (PREG, DWordAcc, NoLock, Preserve)
                {
                    PORT, 32, Offset (0x18), BUSN, 32,
                    Offset (0x20), MEMW, 32, PRFW, 32, PRFB, 32, PRFL, 32, IOHI, 32
                }
                Field (PREG, WordAcc, NoLock, Preserve) { Offset (4), PCMD, 16, Offset (0x1C), IOWD, 16 }
                Local0 = (BUSN >> 8) & 0xFF
                If ((PORT != 0x000C1B36) || !Local0 || (Local0 > LBUS)) { Return }
                DBUG = 0x43
                OperationRegion (CREG, SystemMemory, ECAM + (Local0 << 20), 0x8020)
                Field (CREG, DWordAcc, NoLock, Preserve)
                {
                    XHCI, 32, Offset (0x10), XLO0, 32, XHI0, 32,
                    Offset (0x8000), CARD, 32, Offset (0x8010), BAR0, 32, BAR1, 32, BAR2, 32, BAR3, 32
                }
                Field (CREG, WordAcc, NoLock, Preserve) { Offset (4), XCMD, 16, Offset (0x8004), CCMD, 16 }
                If ((XHCI != 0x000D1B36) || (CARD != 0x00051B36)) { Return }
                DBUG = 0x44
                XCMD = Zero
                CCMD = Zero
                XLO0 = Zero
                XHI0 = Zero
                BAR0 = Zero
                BAR1 = Zero
                BAR2 = Zero
                BAR3 = Zero
                If ((XLO0 & 0xFFFFFFF0) || XHI0 || (BAR0 & 0xFFFFFFF0) ||
                    (BAR1 & 0xFFFFFFFC) || (BAR2 & 0xFFFFFFF0) || BAR3) { Return }
                DBUG = 0x45
                PCMD = Zero
                IOWD = 0xF0
                MEMW = 0xFFF0
                PRFW = 0xFFF0
                PRFB = Zero
                PRFL = Zero
                IOHI = Zero
                BUSN = Zero
                If ((BUSN & 0xFFFFFF) == Zero) { DBUG = 0x46 }
            }
        }
    }
}
