/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Optional QEMU PCI root SSDT for dynamic definition blocks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "DDBTEST1", 1)
{
    External (\_SB.PCI0, DeviceObj)
    Scope (\_SB.PCI0)
    {
#ifdef TEST_UNLOAD
        Name (LBTS, "LiberNT DDU test")
#else
        Name (LBTS, "LiberNT DDB test")
#endif
        Name (ZBUF, Buffer (36) {})
        OperationRegion (ZRNG, SystemMemory, 0xFEEDC0DECAFECEFE, 45)
        Method (ZBAD, 0) { Load (ZBUF, Local0) Return (ObjectType (Local0)) }
        Method (ZUNK, 0) { Return (LoadTable ("DNE1", "", "", "", "", Zero)) }
        Method (ZINT, 0) { Local0 = Zero Unload (Local0) Return (One) }
        Method (ZBFR, 0) { Local0 = ZBUF Unload (Local0) Return (One) }
        Method (ZNVS, 0) { Return (CondRefOf (\ZTST)) }
        Method (ZREG, 0) { Load (ZRNG, Local0) Return (ObjectType (Local0)) }
        Method (ZCHK, 0) { Return (CondRefOf (ZNUM)) }
        Method (ZLDT, 0)
        {
            Local0 = LoadTable ("OEM1", "LBRNT0", "DYNAMIC1", "", "", Zero)
            Return (ObjectType (Local0))
        }
        Method (ZULR, 0)
        {
            Load (ZRNG, Local0)
            If (!CondRefOf (\ZTST)) { Return (Ones) }
            Unload (Local0)
            Return (CondRefOf (\ZTST))
        }
        Method (ZULT, 0)
        {
            Local0 = LoadTable ("OEM1", "LBRNT0", "DYNAMIC1", "", "", Zero)
            If (!CondRefOf (ZNUM)) { Return (Ones) }
            Unload (Local0)
            Return (CondRefOf (ZNUM))
        }
    }
}
