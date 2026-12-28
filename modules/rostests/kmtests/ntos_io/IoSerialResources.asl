/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A byte-spaced 16550 at 0xCF680000 on GSI 20 and an empty window on GSI 21
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "MMUART", 1)
{
    External (\_SB.PCI0, DeviceObj)
    Scope (\_SB.PCI0)
    {
        Device (UM01)
        {
            Name (_HID, EisaId ("PNP0501"))
            Name (_UID, "UM01")
            Name (_STA, 0x0F)
            Method (_CRS)
            {
                Return (ConcatenateResTemplate (ResourceTemplate () { Memory32Fixed (ReadWrite, 0xCF680000, 8) },
                            ResourceTemplate () { Interrupt (ResourceConsumer, Level, ActiveLow, Shared) { 20 } }))
            }
        }
        Device (UM02)
        {
            Name (_HID, EisaId ("PNP0501"))
            Name (_UID, "UM02")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate () { Memory32Fixed (ReadWrite, 0xCF690000, 8) Interrupt (ResourceConsumer, Level, ActiveLow, Shared) { 21 } })
        }
    }
}
