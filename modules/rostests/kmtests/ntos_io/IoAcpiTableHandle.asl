/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Methods that load a table and look at its handle (IoAcpiTableHandle.c)
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * iasl -p handle0 IoAcpiTableHandle.asl
 * iasl -p handle1 -D LOADED IoAcpiTableHandle.asl
 * qemu-system-x86_64 ... -acpitable file=handle0.aml -acpitable sig=OEM1,file=handle1.aml
 *
 * No method unloads the table: Windows 11 stops with DRIVER_IRQL_NOT_LESS_OR_EQUAL in Unload, for a handle and for
 * any number but 0.
 */

#ifdef LOADED
DefinitionBlock ("", "SSDT", 2, "LBRNT0", "HANDLED", 1)
{
    Name (NEWN, 0x4E)
}
#else
DefinitionBlock ("", "SSDT", 2, "LBRNT0", "HANDLER", 1)
{
    External (\_SB.HNDL.LOD1.NEWN, IntObj)
    Device (\_SB.HNDL)
    {
        Name (_HID, "LBR00B0")
        Name (NUMB, Zero)
        Name (STEP, Zero)
        Device (LOD1) { Name (_ADR, One) }
        Device (LOD2) { Name (_ADR, 2) }
        Device (LOD3) { Name (_ADR, 3) }
        Method (KIND, 0, Serialized)
        {
            Local0 = LoadTable ("OEM1", "LBRNT0", "HANDLED", "\\_SB.HNDL.LOD1", "", Zero)
            Return (ObjectType (Local0))
        }
        Method (HERE) { Return (CondRefOf (\_SB.HNDL.LOD1.NEWN)) }
        Method (TOIN, 0, Serialized)
        {
            Local0 = LoadTable ("OEM1", "LBRNT0", "HANDLED", "\\_SB.HNDL.LOD2", "", Zero)
            NUMB = ToInteger (Local0)
            Return (NUMB)
        }
        Method (STOR, 0, Serialized)
        {
            Local0 = LoadTable ("OEM1", "LBRNT0", "HANDLED", "\\_SB.HNDL.LOD3", "", Zero)
            STEP = One
            NUMB = Local0
            STEP = 2
            Return (NUMB)
        }
        Method (GSTP) { Return (STEP) }
    }
}
#endif
