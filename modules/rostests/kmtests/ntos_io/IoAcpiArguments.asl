/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Methods that tell what reached them as an argument (IoAcpiArguments.c)
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * iasl -p arguments IoAcpiArguments.asl
 * qemu-system-x86_64 ... -acpitable file=arguments.aml
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT", "ARGUMENT", 1)
{
    Scope (\_SB)
    {
        Device (LBAR)
        {
            Name (_HID, "LBRT0010")
            Method (_STA) { Return (0x0F) }
            Method (KIND, 1) { Return (ObjectType (Arg0)) }
            Method (SIZE, 1) { Return (SizeOf (Arg0)) }
            Method (ECHO, 1) { Return (Arg0) }
            Method (_DSM, 4) { Return (ObjectType (Arg3) + Arg2 * 0x10 + SizeOf (Arg3) * 0x100 + SizeOf (Arg0) * 0x1000) }
        }
    }
}
