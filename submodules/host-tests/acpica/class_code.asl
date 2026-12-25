/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     _CLS objects shaped like the Surface RT's (Integer) and the ACPI specification's (Package)
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Built with: iasl -f -oa -tc class_code.asl (iasl rejects an Integer _CLS)
 */

DefinitionBlock ("", "DSDT", 2, "LIBNT", "CLSCODE", 1)
{
    Scope (\_SB)
    {
        Device (HDAU)
        {
            Name (_HID, "NVDA010F")
            Name (_CLS, 0x0004000300000000)
        }
        Device (GFXC)
        {
            Name (_HID, "NVDA0105")
            Name (_CLS, 0x0003000000000000)
        }
        Device (MCLS)
        {
            Name (_HID, "LNT0001")
            Method (_CLS, 0, NotSerialized)
            {
                Return (0x0004000300000000)
            }
        }
        Device (SATA)
        {
            Name (_HID, "LNT0002")
            Name (_CLS, Package (0x03)
            {
                0x01,
                0x06,
                0x01
            })
        }
    }
}
