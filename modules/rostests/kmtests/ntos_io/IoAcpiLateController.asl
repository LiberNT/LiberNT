/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Optional QEMU SSDT with the devices of the IoAcpiLateController test
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "LATECTRL", 1)
{
    Scope (\_SB)
    {
        Name (LBLP, Zero)
        Device (LBLC)
        {
            Name (_HID, "LBR0260")
            Method (_STA) { If (LBLP) { Return (0x0F) } Return (Zero) }
        }
        Device (LBLD)
        {
            Name (_HID, "LBR0261")
            Name (_CID, EisaId ("PNP0A06"))
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xCF610000, 0x1000)
                GpioInt (Level, ActiveLow, Exclusive, PullUp, 0, "\\_SB.LBLC", 0, ResourceConsumer, , ) { 0x25 }
            })
        }
        Device (LBLE)
        {
            Name (_HID, "LBR0262")
            Name (_CID, EisaId ("PNP0A06"))
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0xCF620000, 0x1000)
                I2cSerialBus (0x4D, ControllerInitiated, 100000, AddressingMode7Bit, "\\_SB.LBLC", 0, ResourceConsumer, , )
            })
        }
        Device (LBLS)
        {
            Name (_HID, "LBR0263")
            Name (_CID, EisaId ("PNP0A06"))
            Method (ARRV)
            {
                LBLP = One
                Notify (LBLC, One)
                Notify (LBLS, 0x80)
                Return (One)
            }
        }
    }
}
