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
        Device (LR16)
        {
            Name (_HID, "LBR0216")
            Name (STAT, 0x0D)
            Name (ORDR, Zero)
            Name (CURR, ResourceTemplate () { IO (Decode16, 0x900, 0x900, 8, 8) })
            Name (_PRS, ResourceTemplate ()
            {
                StartDependentFn (1, 1) { IO (Decode16, 0x900, 0x900, 8, 8) }
                StartDependentFn (0, 0) { IO (Decode16, 0x910, 0x910, 8, 8) }
                EndDependentFn ()
            })
            Method (_CRS) { ORDR = One Return (CURR) }
            Method (_STA) { ORDR = (ORDR << 4) | 2 Return (STAT) }
            Method (_SRS, 1) { ORDR = (ORDR << 4) | 3 CURR = Arg0 STAT = 0x0F }
            Method (_DIS) { STAT = 0x0D }
            Method (RLOG) { If (ORDR == 0x1232) { Return (CURR) } Return (Buffer () { 0 }) }
        }
        Device (LR17)
        {
            Name (_HID, "LBR0217")
            Name (ORDR, Zero)
            Name (CURR, ResourceTemplate () { IO (Decode16, 0x760, 0x760, 8, 8) })
            Name (_PRS, ResourceTemplate ()
            {
                StartDependentFn (0, 0) { IO (Decode16, 0x760, 0x760, 8, 8) }
                StartDependentFn (1, 1) { IO (Decode16, 0x920, 0x928, 8, 8) }
                EndDependentFn ()
            })
            Method (_CRS) { ORDR = One Return (CURR) }
            Method (_STA) { ORDR = (ORDR << 4) | 2 Return (0x0F) }
            Method (_SRS, 1) { ORDR = (ORDR << 4) | 3 CURR = Arg0 }
            Method (_DIS) { ORDR = Zero }
            Method (RLOG) { If (ORDR == 0x1232) { Return (CURR) } Return (Buffer () { 0 }) }
        }
        Device (LR18)
        {
            Name (_HID, "LBR0218")
            Name (STAT, 0x0D)
            Name (ORDR, Zero)
            Method (_STA) { ORDR = (ORDR << 4) | 2 Return (STAT) }
            Name (CURR, ResourceTemplate () { IO (Decode16, 0x930, 0x930, 1, 1) IRQNoFlags () {} DMA (TypeA, NotBusMaster, Transfer8_16) {} })
            Name (_PRS, ResourceTemplate ()
            {
                IO (Decode16, 0x930, 0x930, 1, 1)
                StartDependentFn (1, 1) { IRQNoFlags () { 10, 11 } }
                StartDependentFn (0, 0) { IRQNoFlags () { 4 } }
                EndDependentFn ()
                DMA (TypeA, NotBusMaster, Transfer8_16) { 1, 2 }
            })
            Method (_CRS) { ORDR = One Return (CURR) }
            Method (_SRS, 1) { ORDR = (ORDR << 4) | 3 CURR = Arg0 STAT = 0x0F }
            Method (RLOG) { If (ORDR == 0x1232) { Return (CURR) } Return (Buffer () { 0 }) }
            Method (_DIS) { STAT = 0x0D }
        }

        Device (LR20)
        {
            Name (_HID, "LBR0220")
            Name (_CID, EisaId ("PNP0A06"))
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xCF200000, 0x1000)
                GpioInt (Level, ActiveLow, Exclusive, PullUp, 0, "\\_SB.LBG0", 0, ResourceConsumer, , ) { 0x23 }
            })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR21)
        {
            Name (_HID, "LBR0221")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate () { Memory32Fixed (ReadOnly, 0xCF210000, 0x1000) Memory32Fixed (ReadOnly, 0, 0) })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR22)
        {
            Name (_HID, "LBR0222")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate () { WordIO (ResourceConsumer, MinFixed, MaxFixed, PosDecode, EntireRange, 0, 0x9A0, 0x9A7, 0, 8) })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR23)
        {
            Name (_HID, "LBR0223")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate () { DWordIO (ResourceConsumer, MinFixed, MaxFixed, PosDecode, EntireRange, 0, 0xA00, 0xA07, 0, 8) })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR24)
        {
            Name (_HID, "LBR0224")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                QWordMemory (ResourceConsumer, PosDecode, MinFixed, MaxFixed, Cacheable, ReadWrite,
                             0, 0x110000000, 0x110000FFF, 0, 0x1000)
            })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR25)
        {
            Name (_HID, "LBR0225")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate () { Interrupt (ResourceConsumer, Level, ActiveLow, Shared) { 18, 19, 20 } })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR26)
        {
            Name (_HID, "LBR0226")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                VendorShort () { 0xA1, 0xB2 }
                Memory32Fixed (ReadWrite, 0xCF260000, 0x1000)
                VendorLong () { 0xCD, 0xEF }
            })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR27)
        {
            Name (_HID, "LBR0227")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate () { IO (Decode16, 0x9D0, 0x9D0, 8, 8) })
            Name (_PRS, ResourceTemplate () { IO (Decode16, 0x9D0, 0x9D0, 8, 8) })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR28)
        {
            Name (_HID, "LBR0228")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate () { Memory32Fixed (ReadWrite, 0, 0) })
            Name (_PRS, ResourceTemplate () { Memory32Fixed (ReadWrite, 0, 0) })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR29)
        {
            Name (_HID, "LBR0229")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate () { DWordIO (ResourceProducer, MinFixed, MaxFixed, PosDecode, EntireRange, 0, 0x9B0, 0x9B7, 0x1000, 8) })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR34)
        {
            Name (_HID, "LBR0234")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate () { IO (Decode16, 0x948, 0x948, 8, 8) })
            Name (_PRS, ResourceTemplate ()
            {
                StartDependentFn (0, 0) { IO (Decode16, 0x940, 0x940, 8, 8) }
                StartDependentFn (1, 1) { IO (Decode16, 0x948, 0x948, 8, 8) }
                EndDependentFn ()
            })
            Name (SENT, Buffer () { 0 })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR35)
        {
            Name (_HID, "LBR0235")
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate () { IO (Decode16, 0x968, 0x968, 8, 8) })
            Name (_PRS, ResourceTemplate ()
            {
                StartDependentFn (0, 0) { IO (Decode16, 0x960, 0x960, 8, 8) }
                StartDependentFn (1, 1) { IO (Decode16, 0x968, 0x968, 8, 8) }
                EndDependentFn ()
            })
        }

        Device (LR37)
        {
            Name (_HID, "LBR0237")
            Name (STAT, 0x0F)
            Name (CURR, ResourceTemplate () { IO (Decode16, 0xB20, 0xB20, 1, 8) IRQNoFlags () { 11 } })
            Name (SENT, Buffer () { 0 })
            Method (_STA) { Return (STAT) }
            Method (_CRS) { Return (CURR) }
            Name (_PRS, ResourceTemplate ()
            {
                IO (Decode16, 0xB20, 0xB20, 1, 8) IRQNoFlags () { 3, 6, 11, 14, 15 }
            })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) CopyObject (Arg0, CURR) STAT = 0x0F }
            Method (_DIS) { STAT = 0x0D }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR38)
        {
            Name (_HID, "LBR0238")
            Name (STAT, 0x0F)
            Name (CURR, ResourceTemplate () { IO (Decode16, 0xB38, 0xB38, 1, 8) Memory32 (ReadWrite, 0xCF381000, 0xCF381FFF, 1, 0x1000) })
            Name (SENT, Buffer () { 0 })
            Method (_STA) { Return (STAT) }
            Method (_CRS) { Return (CURR) }
            Name (_PRS, ResourceTemplate ()
            {
                IO (Decode16, 0xB30, 0xB40, 8, 8) Memory32 (ReadWrite, 0xCF380000, 0xCF382000, 0x1000, 0x1000)
            })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) CopyObject (Arg0, CURR) STAT = 0x0F }
            Method (_DIS) { STAT = 0x0D }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR39)
        {
            Name (_HID, "LBR0239")
            Name (STAT, 0x0D)
            Name (CURR, ResourceTemplate () { IO (Decode16, 0xB48, 0xB48, 1, 8) IRQNoFlags () {} DMA (Compatibility, NotBusMaster, Transfer8) {} })
            Name (SENT, Buffer () { 0 })
            Method (_STA) { Return (STAT) }
            Method (_CRS) { Return (CURR) }
            Name (_PRS, ResourceTemplate ()
            {
                StartDependentFn (0, 0) { IO (Decode16, 0xB48, 0xB48, 1, 8) IRQNoFlags () { 5 } DMA (Compatibility, NotBusMaster, Transfer8) {} }
                StartDependentFnNoPri () { IO (Decode16, 0xB48, 0xB48, 1, 8) IRQNoFlags () { 3, 4, 5, 7, 9, 10, 11, 12 } DMA (Compatibility, NotBusMaster, Transfer8) {} }
                StartDependentFnNoPri () { IO (Decode16, 0xB50, 0xB50, 1, 8) IRQNoFlags () { 3, 4, 5, 7, 9, 10, 11, 12 } DMA (Compatibility, NotBusMaster, Transfer8) {} }
                StartDependentFnNoPri () { IO (Decode16, 0xB58, 0xB58, 1, 8) IRQNoFlags () { 3, 4, 5, 7, 9, 10, 11, 12 } DMA (Compatibility, NotBusMaster, Transfer8) {} }
                StartDependentFnNoPri () { IO (Decode16, 0xB60, 0xB60, 1, 8) IRQNoFlags () { 3, 4, 5, 7, 9, 10, 11, 12 } DMA (Compatibility, NotBusMaster, Transfer8) {} }
                EndDependentFn ()
            })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) CopyObject (Arg0, CURR) STAT = 0x0F }
            Method (_DIS) { STAT = 0x0D }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR41)
        {
            Name (_HID, "LBR0241")
            Name (STAT, 0x0F)
            Name (CURR, ResourceTemplate () { IO (Decode16, 0xB68, 0xB68, 1, 8) IRQNoFlags () {} })
            Name (SENT, Buffer () { 0 })
            Method (_STA) { Return (STAT) }
            Method (_CRS) { Return (CURR) }
            Name (_PRS, ResourceTemplate ()
            {
                IO (Decode16, 0xB68, 0xB68, 1, 8) IRQNoFlags () {}
            })
            Method (_SRS, 1) { CopyObject (Arg0, SENT) CopyObject (Arg0, CURR) STAT = 0x0F }
            Method (_DIS) { STAT = 0x0D }
            Method (RLOG) { Return (SENT) }
        }

        Device (LR42)
        {
            Name (_HID, "LBR0242")
            Name (STAT, 0x0F)
            Name (CURR, ResourceTemplate () { IO (Decode16, 0xB70, 0xB70, 1, 8) })
            Name (STEP, Buffer () { 0 })
            Mutex (MUTX, 0)
            Method (_STA) { Return (STAT) }
            Method (_CRS) { Return (CURR) }
            Name (_PRS, ResourceTemplate ()
            {
                IO (Decode16, 0xB70, 0xB70, 1, 8)
            })
            Method (_SRS, 1)
            {
                STEP [Zero] = One
                Release (MUTX)
                STEP [Zero] = 2
            }
            Method (_DIS) { STAT = 0x0D }
            Method (RLOG) { Return (STEP) }
        }

        Device (LR43)
        {
            Name (_HID, "LBR0243")
            Name (STAT, 0x0D)
            Name (CURR, ResourceTemplate () { IO (Decode16, 0xB78, 0xB78, 1, 8) })
            Name (STEP, Buffer () { 0 })
            Mutex (MUTX, 0)
            Method (_STA) { Return (STAT) }
            Method (_CRS) { Return (CURR) }
            Name (_PRS, ResourceTemplate ()
            {
                IO (Decode16, 0xB78, 0xB78, 1, 8)
            })
            Method (_SRS, 1)
            {
                STEP [Zero] = One
                Release (MUTX)
                STEP [Zero] = 2
            }
            Method (_DIS) { STAT = 0x0D }
            Method (RLOG) { Return (STEP) }
        }

        Device (LR44)
        {
            Name (_HID, "LBR0244")
            Name (SENT, Buffer () { 0 })
            Method (RLOG) { Return (SENT) }
        }

        Device (LR33)
        {
            Name (_HID, "LBR0233")
            Name (SENT, Buffer () { 0 })
            Method (RLOG) { Return (SENT) }
        }
        Device (LR45)
        {
            Name (_HID, "LBR0245")
            Name (_CRS, ResourceTemplate ()
            {
                I2cSerialBusV2 (0x4A, ControllerInitiated, 400000, AddressingMode7Bit,
                                "\\_SB.LBG0", 0, ResourceConsumer, , Exclusive, )
                GpioIo (Shared, PullUp, 0, 0, IoRestrictionInputOnly, "\\_SB.LBG0", 0, ResourceConsumer, , ) { 0x11, 0x12 }
                SpiSerialBusV2 (1, PolarityLow, FourWireMode, 8, ControllerInitiated, 1000000,
                                ClockPolarityLow, ClockPhaseFirst, "\\_SB.LBG0", 0, ResourceConsumer, , Exclusive, )
                UartSerialBusV2 (115200, DataBitsEight, StopBitsOne, 3, LittleEndian, ParityTypeNone,
                                 FlowControlNone, 16, 16, "\\_SB.LBG0", 0, ResourceConsumer, , Exclusive, )
                GpioInt (Edge, ActiveHigh, SharedAndWake, PullDown, 0, "\\_SB.LBG0", 0, ResourceConsumer, , ) { 0x14 }
            })
        }
        Device (LR46)
        {
            Name (_HID, "LBR0246")
            Name (_CRS, ResourceTemplate ()
            {
                GpioIo (Exclusive, PullDefault, 0, 0, IoRestrictionNone, "\\_SB.LBG0", 0, ResourceConsumer, , ) { 0x13 }
                I2cSerialBus (0x4B, ControllerInitiated, 100000, AddressingMode7Bit,
                              "\\_SB.LBG0", 0, ResourceConsumer, , )
            })
        }
        Device (LR47)
        {
            Name (_HID, "LBR0247")
            Name (_CRS, ResourceTemplate ()
            {
                I2cSerialBusV2 (0x4C, ControllerInitiated, 400000, AddressingMode7Bit,
                                "\\_SB.LBG0", 0, ResourceConsumer, , Shared, )
                GpioInt (Level, ActiveLow, Shared, PullUp, 0, "\\_SB.LBG0", 0, ResourceConsumer, , ) { 0x15 }
            })
        }
        Device (LR48)
        {
            Name (_HID, "LBR0248")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xCF480000, 0x1000)
                GpioInt (Level, ActiveLow, Exclusive, PullUp, 0, "\\_SB.LBXX", 0, ResourceConsumer, , ) { 0x24 }
            })
        }
        Device (LR49)
        {
            Name (_HID, "LBR0249")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xCF490000, 0x1000)
                GpioInt (Level, ActiveLow, Exclusive, PullUp, 0, "\\_SB.LBG1", 0, ResourceConsumer, , ) { 0x24 }
            })
        }
        Device (LR50)
        {
            Name (_HID, "LBR0250")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xCF500000, 0x1000)
                I2cSerialBus (0x4D, ControllerInitiated, 100000, AddressingMode7Bit, "\\_SB.LBXX", 0, ResourceConsumer, , )
            })
        }
        Device (LR51)
        {
            Name (_HID, "LBR0251")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xCF510000, 0x1000)
                I2cSerialBus (0x4D, ControllerInitiated, 100000, AddressingMode7Bit, "\\_SB.LBG1", 0, ResourceConsumer, , )
            })
        }
        Device (LBG1) { Name (_HID, "LBR0252") Name (_STA, Zero) }
        Device (LBG0) { Name (_HID, "LBR0240") }
    }
    External (\_SB.PCI0, DeviceObj)
    Method (\_SB.PCI0._SRS, 1) { CopyObject (Arg0, \_SB.LR33.SENT) }
    Scope (\_SB.PCI0)
    {
        Device (LR62)
        {
            Name (_HID, EisaId ("PNP0A06"))
            Name (_UID, "LR62")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xFF620000, 0x1000)
            })
        }
        Device (LR63)
        {
            Name (_HID, EisaId ("PNP0A06"))
            Name (_UID, "LR63")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xCF630000, 0x1000)
            })
        }
        Device (LR53)
        {
            Name (_HID, EisaId ("PNP0C01"))
            Name (_UID, "LR53")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xE0000000, 0x10000000)
            })
        }
        Device (LR56)
        {
            Name (_HID, EisaId ("PNP0C02"))
            Name (_UID, "LR56")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xCF560000, 0x1000)
            })
        }
        Device (LR57)
        {
            Name (_HID, EisaId ("PNP0C02"))
            Name (_UID, "LR57")
            Name (_CRS, ResourceTemplate ()
            {
                DWordIO (ResourceConsumer, MinFixed, MaxFixed, PosDecode, EntireRange, 0, 0x10000, 0x10007, 0, 8)
            })
        }
        Device (LR58)
        {
            Name (_HID, EisaId ("PNP0C02"))
            Name (_UID, "LR58")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xFF580000, 0x1000)
            })
        }
        Device (LR59)
        {
            Name (_HID, EisaId ("PNP0C02"))
            Name (_UID, "LR59")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xFF580000, 0x1000)
            })
        }
        Device (LR60)
        {
            Name (_HID, EisaId ("PNP0C02"))
            Name (_UID, "LR60")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xFEBFF000, 0x2000)
            })
        }
        Device (LR61)
        {
            Name (_HID, EisaId ("PNP0C02"))
            Name (_UID, "LR61")
            Name (_CRS, ResourceTemplate ()
            {
                IO (Decode16, 0xCF8, 0xCF8, 1, 8)
            })
        }
    }
    External (\_SB.PCI0.S90, DeviceObj)
    Scope (\_SB.PCI0.S90)
    {
        OperationRegion (RBRC, PCI_Config, 0x10, 4)
        Field (RBRC, DWordAcc, NoLock, Preserve) { BAR0, 32 }
        Device (LR68)
        {
            Name (_HID, EisaId ("PNP0C02"))
            Name (_UID, "LR68")
            Name (RSRC, ResourceTemplate () { Memory32Fixed (ReadWrite, 0, 0x1000, RBAR) })
            CreateDWordField (RSRC, RBAR._BAS, BASE)
            Method (_CRS, 0, Serialized)
            {
                BASE = (\_SB.PCI0.S90.BAR0 & 0xFFFFFFF0)
                Return (RSRC)
            }
        }
        Device (LR55)
        {
            Name (_HID, EisaId ("PNP0C02"))
            Name (_UID, "LR55")
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xFF550000, 0x1000)
                Memory32Fixed (ReadWrite, 0xFF552000, 0x1000)
            })
        }
    }
    External (\_SB.PCI0.SF8, DeviceObj)
    Scope (\_SB.PCI0.SF8)
    {
        Device (LR54)
        {
            Name (_HID, EisaId ("PNP0C02"))
            Name (_UID, "LR54")
            Name (_CRS, ResourceTemplate ()
            {
                IO (Decode16, 0x1600, 0x1600, 1, 4)
                IO (Decode16, 0x1608, 0x1608, 1, 4)
                IO (Decode16, 0x1610, 0x1610, 1, 4)
                IO (Decode16, 0x1618, 0x1618, 1, 4)
                IO (Decode16, 0x1620, 0x1620, 1, 4)
                IO (Decode16, 0x1628, 0x1628, 1, 4)
                IO (Decode16, 0x1630, 0x1630, 1, 4)
                IO (Decode16, 0x1638, 0x1638, 1, 4)
                IO (Decode16, 0x1640, 0x1640, 1, 4)
                IO (Decode16, 0x1648, 0x1648, 1, 4)
                IO (Decode16, 0x1650, 0x1650, 1, 4)
                IO (Decode16, 0x1658, 0x1658, 1, 4)
                Memory32Fixed (ReadWrite, 0xFF100000, 0x1000)
                Memory32Fixed (ReadWrite, 0xFF102000, 0x1000)
                Memory32Fixed (ReadWrite, 0xFF104000, 0x1000)
                Memory32Fixed (ReadWrite, 0xFF106000, 0x1000)
                Memory32Fixed (ReadWrite, 0xFF108000, 0x1000)
                Memory32Fixed (ReadWrite, 0xFF10A000, 0x1000)
                Memory32Fixed (ReadWrite, 0xFF10C000, 0x1000)
                Memory32Fixed (ReadWrite, 0xFF10E000, 0x1000)
            })
        }
        Device (LR36)
        {
            Name (_HID, EisaId ("PNP0501"))
            Name (_UID, 0x52)
            Name (STAT, 0x0F)
            Name (CURR, ResourceTemplate () { IO (Decode16, 0x2F8, 0x2F8, 1, 8) IRQNoFlags () { 3 } DMA (Compatibility, NotBusMaster, Transfer8) {} })
            Method (_STA) { Return (STAT) }
            Method (_CRS) { Return (CURR) }
            Name (_PRS, ResourceTemplate ()
            {
                StartDependentFn (0, 0) { IO (Decode16, 0x2E8, 0x2E8, 1, 8) IRQNoFlags () { 6 } DMA (Compatibility, NotBusMaster, Transfer8) {} }
                StartDependentFnNoPri () { IO (Decode16, 0x2E8, 0x2E8, 1, 8) IRQNoFlags () { 3, 4, 5, 7, 9, 10, 11, 12 } DMA (Compatibility, NotBusMaster, Transfer8) {} }
                StartDependentFnNoPri () { IO (Decode16, 0x2F8, 0x2F8, 1, 8) IRQNoFlags () { 3, 4, 5, 7, 9, 10, 11, 12 } DMA (Compatibility, NotBusMaster, Transfer8) {} }
                StartDependentFnNoPri () { IO (Decode16, 0x3E8, 0x3E8, 1, 8) IRQNoFlags () { 3, 4, 5, 7, 9, 10, 11, 12 } DMA (Compatibility, NotBusMaster, Transfer8) {} }
                StartDependentFnNoPri () { IO (Decode16, 0x3E0, 0x3E0, 1, 8) IRQNoFlags () { 3, 4, 5, 7, 9, 10, 11, 12 } DMA (Compatibility, NotBusMaster, Transfer8) {} }
                EndDependentFn ()
            })
            Method (_SRS, 1)
            {
                CopyObject (Arg0, \_SB.LR44.SENT)
                CopyObject (Arg0, CURR)
                STAT = 0x0F
            }
            Method (_DIS) { STAT = 0x0D }
        }
    }
}
