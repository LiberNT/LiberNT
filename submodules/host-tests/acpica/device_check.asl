/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Device Check and Bus Check on devices that a LoadTable or a _STA change brings in at run time
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Built with: iasl -oa -tc device_check.asl
 */

DefinitionBlock ("", "DSDT", 2, "LIBNT", "DEVCHECK", 1)
{
    External (\_SB.I2C1.ACMU, DeviceObj)
    External (\_SB.I2C1.ACMU.PRES, IntObj)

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
            Method (ULTB, 0, NotSerialized)
            {
                Notify (\_SB.I2C1.ACMU, One)
                Unload (DDBH)
                DDBH = Zero
            }
            Method (DACM, 0, NotSerialized)
            {
                \_SB.I2C1.ACMU.PRES = Zero
                Notify (\_SB.I2C1.ACMU, One)
            }
            Method (NACM, 0, NotSerialized)
            {
                Notify (\_SB.I2C1.ACMU, One)
            }
            Method (NSLF, 0, NotSerialized)
            {
                Notify (\_SB.I2C1, One)
            }
            Method (NWAK, 0, NotSerialized)
            {
                Notify (\_SB.I2C1, 0x02)
            }
        }
        Device (I2C2)
        {
            Name (_HID, "NVDA0301")
            Name (_UID, 0x02)
            Device (TCHP)
            {
                Name (_HID, "MSHW0005")
                Name (PRES, Zero)
                Method (_STA, 0, NotSerialized)
                {
                    If (PRES)
                    {
                        Return (0x0F)
                    }
                    Return (Zero)
                }
                Device (TCHB)
                {
                    Name (_HID, "MSHW0006")
                }
            }
            Method (ATCH, 0, NotSerialized)
            {
                \_SB.I2C2.TCHP.PRES = One
                \_SB.I2C3.PRES = One
                Notify (\_SB.I2C2, Zero)
            }
            Method (DTCH, 0, NotSerialized)
            {
                \_SB.I2C2.TCHP.PRES = Zero
                Notify (\_SB.I2C2, Zero)
            }
        }
        Device (PCI0)
        {
            Name (_HID, EisaId ("PNP0A08"))
            Name (PRES, One)
            Method (_STA, 0, NotSerialized)
            {
                If (PRES)
                {
                    Return (0x0F)
                }
                Return (0x08)
            }
            Device (GPU0)
            {
                Name (_HID, "MSHW0008")
            }
            Method (DPCI, 0, NotSerialized)
            {
                PRES = Zero
                Notify (\_SB.PCI0, One)
            }
        }
        Device (I2C3)
        {
            Name (_HID, "NVDA0301")
            Name (_UID, 0x03)
            Name (PRES, Zero)
            Method (_STA, 0, NotSerialized)
            {
                If (PRES)
                {
                    Return (0x0F)
                }
                Return (Zero)
            }
        }
    }
}
