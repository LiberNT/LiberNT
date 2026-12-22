/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GPIO-signaled ACPI events: a GPIO controller's _AEI and its _Exx, _Lxx and _EVT methods
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Built with: iasl -oa -tc gpio_events.asl
 */

DefinitionBlock ("", "DSDT", 2, "LIBNT", "GPIOEVT", 1)
{
    Scope (\_SB)
    {
        Device (GPIO)
        {
            Name (_HID, "NVDA0103")
            Name (_UID, Zero)
            Name (LIDB, Zero)
            Name (EV59, Zero)
            Name (LV23, Zero)
            Name (EV10, Zero)
            Name (EVTN, Zero)
            Name (EVTP, Ones)
            Name (LV77, Zero)
            Method (_AEI, 0, NotSerialized)
            {
                Return (ResourceTemplate ()
                {
                    GpioInt (Edge, ActiveBoth, Shared, PullDefault, 0x0000, "\\_SB.GPIO", 0x00, ResourceConsumer, , ) { 0x0059 }
                    GpioInt (Level, ActiveLow, Exclusive, PullUp, 0x0000, "\\_SB.GPIO", 0x00, ResourceConsumer, , ) { 0x0023 }
                    GpioInt (Edge, ActiveHigh, ExclusiveAndWake, PullDown, 0x0000, "\\_SB.GPIO", 0x00, ResourceConsumer, , ) { 0x0010 }
                    GpioInt (Edge, ActiveHigh, Exclusive, PullDefault, 0x0000, "\\_SB.GPIO", 0x00, ResourceConsumer, , ) { 0x0077 }
                    GpioInt (Edge, ActiveLow, Exclusive, PullDefault, 0x0000, "\\_SB.GPIO", 0x00, ResourceConsumer, , ) { 0x1234 }
                    GpioInt (Edge, ActiveHigh, Exclusive, PullDefault, 0x0000, "\\_SB.GPI2", 0x00, ResourceConsumer, , ) { 0x0024 }
                    GpioIo (Exclusive, PullDefault, 0x0000, 0x0000, IoRestrictionInputOnly, "\\_SB.GPIO", 0x00, ResourceConsumer, , ) { 0x0025 }
                })
            }
            Method (_E59, 0, Serialized)
            {
                EV59++
                LIDB = (LIDB ^ One)
                Notify (\_SB.LID, 0x80)
            }
            Method (_L23, 0, NotSerialized)
            {
                LV23++
            }
            Method (_E10, 0, NotSerialized)
            {
                EV10++
            }
            Method (_L77, 0, NotSerialized)
            {
                LV77++
            }
            Method (_EVT, 1, Serialized)
            {
                EVTN++
                EVTP = Arg0
            }
        }
        Device (GPI2)
        {
            Name (_HID, "NVDA0103")
            Name (_UID, One)
            Name (_AEI, ResourceTemplate ()
            {
                GpioInt (Edge, ActiveHigh, Exclusive, PullDefault, 0x0000, "\\_SB.GPI2", 0x00, ResourceConsumer, , ) { 0x0005 }
            })
        }
        Device (GPI3)
        {
            Name (_HID, "NVDA0103")
            Name (_UID, 0x02)
        }
        Device (LID)
        {
            Name (_HID, EisaId ("PNP0C0D"))
            Method (_LID, 0, NotSerialized)
            {
                Return (\_SB.GPIO.LIDB)
            }
        }
    }
}
