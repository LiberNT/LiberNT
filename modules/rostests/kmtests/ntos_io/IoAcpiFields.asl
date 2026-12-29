/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Optional QEMU PCI root SSDT for field access to a test-owned NVS page
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "FLDTEST1", 1)
{
    External (\_SB.PCI0, DeviceObj)
    Scope (\_SB.PCI0)
    {
        Name (UADR, 0xFEEDC0DECAFECEFE)
        Method (LBTS, 0)
        {
            If ((UADR & 0xFFF) == Zero) { Return ("LiberNT FLD test") }
            Return ("")
        }
        OperationRegion (UREG, SystemMemory, UADR, 0x100)
        Field (UREG, ByteAcc, NoLock, Preserve)
        {
            Offset (0x40), UIDX, 8, UDAT, 8, UBNK, 8, URAW, 8,
            UFA0, 8, UFA1, 16, UFA2, 32, UFA3, 64
        }
        Field (UREG, ByteAcc, NoLock, Preserve) { Offset (0x45), , 3, UB06, 6 }

        Field (UREG, QWordAcc, NoLock, Preserve) { Offset (0x80), UQ00, 64, UQ08, 16 }
        Field (UREG, ByteAcc, NoLock, Preserve) { Offset (0x80), UQB0, 64, UQB8, 64 }
        OperationRegion (UUNA, SystemMemory, UADR + 0xA1, 0x10)
        Field (UUNA, WordAcc, NoLock, Preserve) { UUW0, 16 }
        Field (UUNA, DWordAcc, NoLock, Preserve) { UUD0, 32 }
        Field (UUNA, ByteAcc, NoLock, Preserve) { UUB0, 32 }

        Method (UX22, 0) { UQ00 = 0x1122334455667788 Return (UQB0) }
        Method (UX23, 0) { UQB0 = 0x8877665544332211 Return (UQ00) }
        Method (UX24, 0) { UQB8 = Ones UQ08 = 0x1234 Return (UQB8) }
        Method (UX25, 0) { UUB0 = 0xA1B2C3D4 Return (UUD0) }
        Method (UX26, 0) { UUB0 = Zero UUD0 = 0x55667788 Return (UUB0) }
        Method (UX27, 0) { UUB0 = 0xA1B2C3D4 Return (UUW0) }
        Method (UX00, 0) { UFA0 = "Hello!" Return (UFA0) }
        Method (UX01, 0) { UFA1 = "ABC" Return (UFA1) }
        Method (UX02, 0) { UFA2 = Buffer () {0x11, 0x22, 0x33, 0x44, 0x55} Return (UFA2) }
        Method (UX03, 0) { UFA3 = "ABCDEFGHI" Return (UFA3) }
        Method (UX04, 0) { UFA0 = 0x5A UFA0 = "" Return (UFA0) }
        Method (UX05, 0) { UFA0 = 0x5A Local0 = Zero UFA0 = Buffer (Local0) {} Return (UFA0) }
        Method (UX06, 0)
        {
            IndexField (UIDX, UDAT, ByteAcc, NoLock, Preserve) { Offset (0x10), UIND, 16, , 3, UI06, 6, UI00, 0 }
            UIND = 0xAABB Return ((UIDX << 8) | UDAT)
        }
        Method (UX07, 0)
        {
            IndexField (UIDX, UDAT, ByteAcc, NoLock, Preserve) { Offset (0x10), UIND, 16, , 3, UI06, 6, UI00, 0 }
            UDAT = 0xAA Return (UIND)
        }
        Method (UX08, 0)
        {
            IndexField (UIDX, UDAT, ByteAcc, NoLock, Preserve) { Offset (0x10), UIND, 16, , 3, UI06, 6, UI00, 0 }
            UDAT = 0xAA UI06 = 0x2D Return ((UIDX << 8) | UDAT)
        }
        Method (UX09, 0)
        {
            IndexField (UIDX, UDAT, ByteAcc, NoLock, Preserve) { Offset (0x10), UIND, 16, , 3, UI06, 6, UI00, 0 }
            UDAT = 0x6B Return (UI06)
        }
        Method (UX10, 0)
        {
            BankField (UREG, UBNK, 0xA5, ByteAcc, NoLock, Preserve) { Offset (0x43), UBAN, 8 }
            UBNK = Zero UBAN = 0x7E Return ((UBNK << 8) | URAW)
        }
        Method (UX11, 0)
        {
            BankField (UREG, UBNK, 0xA5, ByteAcc, NoLock, Preserve) { Offset (0x43), UBAN, 8 }
            UBNK = Zero URAW = 0x34 Local0 = UBAN Return ((UBNK << 8) | Local0)
        }
        Method (UX12, 0)
        {
            IndexField (UIDX, UDAT, ByteAcc, NoLock, Preserve) { Offset (0x10), UIND, 16, , 3, UI06, 6, UI00, 0 }
            UIDX = 0x42 UDAT = 0x33 UI00 = 0x77 Return ((UIDX << 8) | UDAT)
        }
        Method (UX13, 0) { Local0 = Buffer (4) {} CreateByteField (Local0, 0, UXBF) UXBF = "ABC" Return (Local0) }
        Method (UX14, 0) { Local0 = Buffer (4) {} CreateField (Local0, 5, 11, UF14) UF14 = Buffer () {0x11, 0x22, 0x33} Return (Local0) }
        Method (UX15, 0) { Local0 = Buffer (4) {} CreateField (Local0, 0, 1, UF15) UF15 = Buffer () {0xAC, 0xDD} Return (Local0) }
        Method (UX16, 0) { Local0 = Buffer (4) {} CreateField (Local0, 0, 4, UF16) UF16 = Buffer () {1, 2, 3} Return (Local0) }
        Method (UX17, 0)
        {
            OperationRegion (UR17, SystemMemory, UADR, 0x100)
            Field (UR17, ByteAcc, NoLock, Preserve) { Offset (0x43), UF17, 8 }
            UF17 = 0x25
            Return (URAW)
        }
        Method (UX18, 0) { Local0 = RefOf (UFA0) UFA0 = 0x4A Return (DerefOf (Local0)) }
        Method (UX19, 0) { UFA1 = 0xFF00 CopyObject (0x1234, UFA1) Return (UFA1) }
        Method (UX20, 0) { UFA2 = 0x12345678 UFA2 = Buffer () {0x11, 0x22} Return (UFA2) }
        Method (UX21, 0) { Local0 = 0x55 Local1 = RefOf (Local0) Local2 = RefOf (Local1) Return (DerefOf (Local2)) }
        Method (XF01, 0) { UFA1 = 0x6B6B Return (UB06) }
        Method (XV01, 0)
        {
            IndexField (UIDX, UDAT, ByteAcc, NoLock, Preserve) { , 3, UXA1, 3 }
            UDAT = 0xFF
            Return (UXA1)
        }
        Method (XV06, 0)
        {
            IndexField (UIDX, UDAT, ByteAcc, NoLock, Preserve) { , 4, UXA6, 9 }
            UDAT = 0xFF
            Return (UXA6)
        }
        Method (XV08, 0)
        {
            IndexField (UIDX, UDAT, ByteAcc, NoLock, Preserve) { , 3, UXA8, 15 }
            UDAT = 0xFF
            Return (UXA8)
        }
        Method (XV11, 0) { Local0 = Buffer (2) {90, 90} Local0[0] = "ABC" Return (Local0) }
        Method (XV12, 0) { Local0 = Buffer (2) {90, 90} Local0[0] = "" Return (Local0) }
        Method (XV13, 0) { Local0 = Buffer (2) {90, 90} Local0[0] = Buffer () {97, 98, 99} Return (Local0) }
        Method (XV14, 0) { Local0 = Buffer (2) {90, 90} Local0[0] = 0xAABC Return (Local0) }
    }
}
