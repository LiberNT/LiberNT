/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A dock whose devices come and go with a table, its handle kept as a number (t_table_unload.c)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef LOADED
DefinitionBlock ("", "OEM1", 2, "LBRNT0", "DOCKED", 1)
{
    External (\_SB.DOCK, DeviceObj)
    Scope (\_SB.DOCK)
    {
        Device (KEYB)
        {
            Name (_HID, "LBR00C1")
            Name (NOTE, "none")
            Method (_STA) { Return (0x0F) }
        }
    }
}
#else
DefinitionBlock ("", "DSDT", 2, "LBRNT0", "DOCKING", 1)
{
    External (\_SB.DOCK.KEYB, DeviceObj)
    Device (\_SB.DOCK)
    {
        Name (_HID, "LBR00C0")
        Name (HNDL, Zero)
        Name (OLDH, Zero)
        Method (ADDT, 0, Serialized)
        {
            If (HNDL == Zero)
            {
                Local0 = LoadTable ("OEM1", "LBRNT0", "DOCKED", "\\", "", Zero)
                HNDL = ToInteger (Local0)
                If (HNDL != Zero) { Notify (\_SB.DOCK.KEYB, One) }
            }
        }
        Method (DELT, 0, Serialized)
        {
            If (HNDL != Zero)
            {
                Notify (\_SB.DOCK.KEYB, One)
                Unload (HNDL)
                OLDH = HNDL
                HNDL = Zero
            }
        }
        Method (CYCL, 0, Serialized) { DELT () ADDT () }
        /* A value of the static table that is replaced each time, and one of the table that comes and goes */
        Name (TEXT, "dock")
        External (\_SB.DOCK.KEYB.NOTE, StrObj)
        Method (WRIT, 0, Serialized) { CopyObject (Concatenate ("text", "more"), TEXT) }
        Method (MARK, 0, Serialized) { CopyObject (Concatenate ("key", "board"), \_SB.DOCK.KEYB.NOTE) }
        Method (HOLD, 0, NotSerialized) { Sleep (20) }
        Method (DROP, 0, NotSerialized) { Unload (HNDL) }
        Method (STAL, 0, Serialized) { Unload (OLDH) }
        Method (STRY, 0, Serialized) { Local0 = 0x5A5A Unload (Local0) }
        Method (NULH, 0, Serialized) { Local0 = Zero Unload (Local0) }
        Method (STOR, 0, Serialized)
        {
            Local0 = LoadTable ("OEM1", "LBRNT0", "DOCKED", "\\", "", Zero)
            OLDH = Zero
            Local1 = ToInteger (Local0)
            HNDL = Local1
            OLDH = Local0
        }
        Method (LOCL, 0, Serialized)
        {
            Local0 = LoadTable ("OEM1", "LBRNT0", "DOCKED", "\\", "", Zero)
            Local1 = CondRefOf (\_SB.DOCK.KEYB)
            Unload (Local0)
            Return (Local1)
        }
    }
}
#endif
