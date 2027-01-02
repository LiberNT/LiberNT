/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ACPI controllers for GPIO events and GenericSerialBus I2C transfers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "BUSTEST1", 1)
{
    External (\_SB.PCI0, DeviceObj)
    Scope (\_SB)
    {
        Device (LBG0)
        {
            Name (_HID, "LBR0011")
            Name (GREG, Zero)
            Name (GCNT, Zero)
            Name (GEVT, Zero)
            Name (GLVL, Zero)
            Name (GPIN, Zero)
            Name (_AEI, ResourceTemplate ()
            {
                GpioInt (Edge, ActiveHigh, Exclusive, PullDown, 25, "\\_SB.LBG0", 0, ResourceConsumer, , ) { 0x19 }
                GpioInt (Level, ActiveLow, Exclusive, PullUp, 0, "\\_SB.LBG0", 0, ResourceConsumer, , ) { 0x23 }
                GpioInt (Edge, ActiveLow, Exclusive, PullDefault, 0, "\\_SB.LBG0", 0, ResourceConsumer, , ) { 0x1234 }
            })
            OperationRegion (GPIO, GeneralPurposeIo, 0, 1)
            Field (GPIO, ByteAcc, NoLock, Preserve)
            {
                Connection (GpioIo (Exclusive, PullDefault, 0, 0, IoRestrictionNone, "\\_SB.LBG0", 0, ResourceConsumer, , ) { 0x10 }),
                GDAT, 1
            }
            Method (_REG, 2)
            {
                If (Arg0 == 8) { GCNT++ GREG = Arg1 }
            }
            Method (_E19, 0) { GDAT = One GEVT++ }
            Method (_L23, 0) { GLVL = GDAT }
            Method (_EVT, 1) { GPIN = Arg0 }
        }
        Device (LBI0)
        {
            Name (_HID, "LBR0012")
            Name (ICNT, Zero)
            Name (IREG, Zero)
            Event (IRDY)
            Method (_REG, 2)
            {
                If (Arg0 == 9) { ICNT++ IREG = Arg1 Signal (IRDY) }
            }
            Method (ISYN, 0) { Wait (IRDY, 0xFFFF) Return (IREG) }
            OperationRegion (SBUS, GenericSerialBus, 0x10, 0x100)
            Field (SBUS, BufferAcc, NoLock, Preserve)
            {
                Connection (I2CSerialBusV2 (0x4A, ControllerInitiated, 400000, AddressingMode7Bit,
                            "\\_SB.LBI0", 0, ResourceConsumer, , Exclusive, )),
                AccessAs (BufferAcc, AttribByte), BYT0, 8,
                AccessAs (BufferAcc, AttribWord), WRD1, 8
            }
            Method (IRDW, 0) { Return (ToInteger (WRD1)) }
            Method (IWRT, 0) { Return (ToInteger (Store (Buffer () {0, 1, 0x5A}, BYT0))) }
        }
    }
    Scope (\_SB.PCI0)
    {
        Name (LBTS, "LiberNT BUS test")
        Method (UBG0, 0) { Return (ObjectType (\_SB.LBG0)) }
        Method (UBI0, 0) { Return (ObjectType (\_SB.LBI0)) }
    }
}
