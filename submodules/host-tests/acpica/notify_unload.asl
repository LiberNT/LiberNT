/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Unload of a table with a Notify on one of its devices still queued, as the Surface RT's UATB does it
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Built with: iasl -oa -tc notify_unload.asl
 */

DefinitionBlock ("", "DSDT", 2, "LIBNT", "NOTIFYUL", 1)
{
    External (\_SB.I2C1.ACMU, DeviceObj)

    Scope (\_SB)
    {
        Device (I2C1)
        {
            Name (_HID, "NVDA0301")
            Name (_UID, One)
            Name (DDBH, Zero)
            Method (LATB, 0, NotSerialized)
            {
                If ((DDBH == Zero))
                {
                    Local0 = LoadTable ("WDSA", "MSHWDS", "ACTABL", "\\", "", Zero)
                    DDBH = ToInteger (Local0)
                    If ((DDBH != Zero))
                    {
                        Notify (\_SB.I2C1.ACMU, One)
                    }
                }
            }
            Method (UATB, 0, NotSerialized)
            {
                If ((DDBH != Zero))
                {
                    Notify (\_SB.I2C1.ACMU, One)
                    Unload (DDBH)
                    DDBH = Zero
                }
            }
            Method (CYCL, 0, NotSerialized)
            {
                UATB ()
                LATB ()
            }
            Method (BOTH, 0, NotSerialized)
            {
                Notify (\_SB.I2C1, One)
                UATB ()
            }
            Method (LDTB, 0, NotSerialized)
            {
                If ((DDBH == Zero))
                {
                    Local0 = LoadTable ("WDSA", "MSHWDS", "ACTABL", "\\", "", Zero)
                    DDBH = ToInteger (Local0)
                }
            }
            Method (ULTB, 0, NotSerialized)
            {
                If ((DDBH != Zero))
                {
                    Unload (DDBH)
                    DDBH = Zero
                }
            }
            Method (UBAD, 0, NotSerialized)
            {
                Local0 = 0x5A5A
                Unload (Local0)
            }
            Method (UARG, 1, NotSerialized)
            {
                Unload (Arg0)
            }
            Method (NI2C, 0, NotSerialized)
            {
                Notify (\_SB.I2C1, One)
            }
            Method (NSBX, 0, NotSerialized)
            {
                Notify (\_SB, One)
            }
            Method (NACM, 0, NotSerialized)
            {
                Notify (\_SB.I2C1.ACMU, One)
            }
        }
    }
}
