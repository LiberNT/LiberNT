/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware resources for IoAcpiResources.c
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "RESLIST", 1)
{
    Scope (\_SB)
    {
        Device (LR00)
        {
            Name (_HID, "LBR0200")
            Name (_CRS, ResourceTemplate ()
            {
                Memory24 (ReadOnly, 0xD000, 0xD01F, 0x10, 0x0020)
            })
        }
        Device (LR01)
        {
            Name (_HID, "LBR0201")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32 (ReadWrite, 0xCF010000, 0xCF011FFF, 1, 0x2000)
            })
        }
        Device (LR02)
        {
            Name (_HID, "LBR0202")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadOnly, 0xCF020000, 0x1000)
            })
        }
        Device (LR03)
        {
            Name (_HID, "LBR0203")
            Name (_CRS, ResourceTemplate ()
            {
                DMA (TypeB, BusMaster, Transfer16) { 5 }
            })
        }
        Device (LR04)
        {
            Name (_HID, "LBR0204")
            Name (_CRS, ResourceTemplate ()
            {
                FixedDMA (0x1234, 6, Width32Bit)
            })
        }
        Device (LR05)
        {
            Name (_HID, "LBR0205")
            Name (_CRS, ResourceTemplate ()
            {
                Interrupt (ResourceConsumer, Level, ActiveLow, Shared) { 18, 19 }
            })
        }
        Device (LR06)
        {
            Name (_HID, "LBR0206")
            Name (_CRS, ResourceTemplate ()
            {
                DWordMemory (ResourceConsumer, PosDecode, MinFixed, MaxFixed, Prefetchable, ReadOnly,
                             0, 0xCF060000, 0xCF060FFF, 0, 0x1000)
            })
        }
        Device (LR07)
        {
            Name (_HID, "LBR0207")
            Name (_CRS, ResourceTemplate ()
            {
                QWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed, Cacheable, ReadWrite,
                             0, 0x100000000, 0x100000FFF, 0x10000000, 0x1000)
            })
        }
        Device (LR08)
        {
            Name (_HID, "LBR0208")
            Name (_CRS, ResourceTemplate ()
            {
                IO (Decode16, 0x760, 0x760, 8, 8)
                FixedIO (0x290, 4)
                IO (Decode10, 0x2A0, 0x2A0, 4, 4)
            })
        }
        Device (LR09)
        {
            Name (_HID, "LBR0209")
            Name (_CRS, ResourceTemplate ()
            {
                IRQ (Edge, ActiveHigh, Exclusive) { 5 }
            })
        }
        Device (LR0A)
        {
            Name (_HID, "LBR020A")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32 (ReadOnly, 0xCF0A0000, 0xCF0A0FFF, 1, 0x1000)
                IO (Decode16, 0x780, 0x780, 8, 8)
                Interrupt (ResourceConsumer, Level, ActiveLow, Shared) { 20 }
                Memory24 (ReadWrite, 0xD100, 0xD103, 1, 0x0004)
                DMA (Compatibility, NotBusMaster, Transfer8) { 3 }
                Memory32Fixed (ReadWrite, 0xCF0A2000, 0x2000)
            })
        }
        Device (LR0C)
        {
            Name (_HID, "LBR020C")
            Name (_CID, EisaId ("PNP0C02"))
            Name (_CRS, ResourceTemplate ()
            {
                Memory32 (ReadWrite, 0xCF0C0000, 0xCF0C0FFF, 1, 0x1000)
                IO (Decode16, 0x7C0, 0x7C0, 8, 8)
            })
        }
        Device (LR11)
        {
            Name (_HID, "LBR0211")
            Name (_CRS, ResourceTemplate ()
            {
                Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 16, 17 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Shared) { 21 }
                IRQNoFlags () { 7 }
            })
        }
        Device (LR12)
        {
            Name (_HID, "LBR0212")
            Name (_CRS, ResourceTemplate ()
            {
                WordIO (ResourceConsumer, MinFixed, MaxFixed, PosDecode, EntireRange, 0, 0x810, 0x817, 0, 8)
                DWordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode, EntireRange, 0, 0x820, 0x827, 0x1000, 8)
                DWordMemory (ResourceConsumer, PosDecode, MinFixed, MaxFixed, WriteCombining, ReadWrite,
                             0, 0xCF120000, 0xCF120FFF, 0, 0x1000)
                QWordMemory (ResourceConsumer, PosDecode, MinFixed, MaxFixed, NonCacheable, ReadWrite,
                             0, 0x110000000, 0x110000FFF, 0, 0x1000)
            })
        }
        Device (LR14)
        {
            Name (_HID, "LBR0214")
            Name (_CRS, ResourceTemplate ()
            {
                DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed, NonCacheable, ReadWrite,
                             0, 0xCF140000, 0xCF140FFF, 0, 0x1000)
                DWordMemory (ResourceProducer, PosDecode, MinFixed, MaxFixed, Prefetchable, ReadWrite,
                             0, 0xCF142000, 0xCF142FFF, 0x1000, 0x1000)
                DWordMemory (ResourceConsumer, PosDecode, MinFixed, MaxFixed, Cacheable, ReadOnly,
                             0, 0xCF144000, 0xCF144FFF, 0, 0x1000)
                IO (Decode16, 0x844, 0x844, 0, 4)
            })
        }
        Device (LR15)
        {
            Name (_HID, "LBR0215")
            Name (_CRS, ResourceTemplate ()
            {
                Interrupt (ResourceConsumer, Level, ActiveLow, SharedAndWake) { 22 }
                IRQ (Level, ActiveLow, Shared) { 9 }
                DMA (TypeF, BusMaster, Transfer8_16) { 6 }
                FixedDMA (0x123, 7, Width64Bit)
            })
        }
    }
}
