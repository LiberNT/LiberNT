/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Blocking enumeration methods and ordered evaluations for IoAcpiFaults
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "BLOCKING", 1)
{
    Scope (\_SB)
    {
        Device (B230)
        {
            Name (_HID, "LBR0E30")
            Name (B23X, One)
            OperationRegion (TREG, EmbeddedControl, 0x10, 4)
            Field (TREG, ByteAcc, NoLock, Preserve) { ENTR, 8, DONE, 8, DATA, 8 }
            Event (GATE)
            Mutex (MUTX, 0)
            Name (STEP, Zero)
            Method (ASLP, 0, NotSerialized)
            {
                ENTR = One
                Sleep (20)
                DONE = One
                Return (1)
            }
            Method (ASTL, 0, NotSerialized)
            {
                ENTR = One
                Stall (50)
                DONE = One
                Return (1)
            }
            Method (AWAT, 0, NotSerialized)
            {
                Reset (GATE)
                ENTR = One
                Wait (GATE, 0xFFFF)
                DONE = One
                Return (1)
            }
            Method (AMTX, 0, NotSerialized)
            {
                Acquire (MUTX, 0xFFFF)
                ENTR = One
                Sleep (20)
                DONE = One
                Release (MUTX)
                Return (1)
            }
            Method (SERL, 0, Serialized)
            {
                If (STEP == Zero)
                {
                    STEP = One
                    ENTR = One
                    Sleep (20)
                    DONE = One
                    Return (1)
                }
                STEP = Zero
                DONE = 2
                Return (2)
            }
            Method (BIND, 0, NotSerialized) { DONE = 2 Return (2) }
            Method (BSIG, 0, NotSerialized) { DONE = 2 Signal (GATE) Return (2) }
            Method (BMTX, 0, NotSerialized)
            {
                Acquire (MUTX, 0xFFFF)
                DONE = 2
                Release (MUTX)
                Return (2)
            }
            Method (BECR, 0, NotSerialized) { Local0 = DATA DONE = 2 Return (Local0) }
        }
        Device (B231)
        {
            Name (_HID, "LBR0E31")
            Name (V231, One)
            Method (_STA) { Sleep (20) Return (0x0F) }
            Name (_CRS, ResourceTemplate () { IO (Decode16, 0x0511, 0x0511, 1, 1) })
            Method (BDIF, 0, NotSerialized) { Return (\_SB.B230.BIND ()) }
        }
        Device (B232)
        {
            Name (_HID, "LBR0E32")
            Name (V232, One)
            Method (_CRS)
            {
                Sleep (20)
                Return (ResourceTemplate () { IO (Decode16, 0x0512, 0x0512, 1, 1) })
            }
        }
        Device (B233)
        {
            Name (_HID, "LBR0E33")
            Name (V233, Zero)
            Method (_INI) { Sleep (20) V233 = One }
            Name (_CRS, ResourceTemplate () { IO (Decode16, 0x0513, 0x0513, 1, 1) })
        }
        Device (B234)
        {
            Method (_HID) { Sleep (20) Return ("LBR0E34") }
            Name (V234, One)
            Name (_CRS, ResourceTemplate () { IO (Decode16, 0x0514, 0x0514, 1, 1) })
        }
        Device (B235)
        {
            Name (_HID, "LBR0E35")
            Name (V235, Zero)
            Method (_PS3) { V235 = Zero }
            Method (_PS0) { Sleep (20) V235 = One }
            Method (TPS0) { V235 = Zero _PS0 () Return (V235) }
            Name (_CRS, ResourceTemplate () { IO (Decode16, 0x0515, 0x0515, 1, 1) })
        }
    }
}
