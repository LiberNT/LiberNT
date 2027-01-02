/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware devices with every kind of identifier AcpiDeviceNames checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "DEVNAMES", 1)
{
    External (\_SB.PCI0, DeviceObj)

    Scope (\_SB)
    {
        Device (NT01)
        {
            Name (_HID, "LNTT0001")
            Name (_UID, "Unit 1")
            Name (_SUB, "LNTS0002")
            Name (_HRV, 0x12)
            Name (_CID, Package () { EisaId ("LNT0C01"), "LNTC0002", "ACPI\\LNTC0003" })
            Name (_CLS, Package () { 0x01, 0x06, 0x02 })
        }
        Device (NT02)
        {
            Name (_HID, EisaId ("LNT0002"))
            Name (_HRV, 0x01010006)
            Name (_CID, "LNTC0004")
        }
        Device (NT03)
        {
            Name (_HID, "LNTT0003")
            Name (_UID, 0x1122334455661ABC)
            Name (_SUB, "LNT0B0B")
        }
        Device (NT04)
        {
            Name (_HID, "LNTT0004")
            Name (_UID, Zero)
            Name (_HRV, 0x12)
            Name (_CLS, Package () { 0xFE, 0x00, 0x15 })
        }
        Device (NT05)
        {
            Name (_HID, "LNTT0005")
            Name (_UID, One)
            Name (_CID, EisaId ("LNT0C05"))
        }
        Device (NT06)
        {
            Name (_HID, "LNTT0006")
            Name (_UID, One)
            Name (_CID, EisaId ("PNP0C0F"))
        }
        Device (NT07)
        {
            Name (_ADR, 7)
            Name (_CID, EisaId ("LNT0007"))
        }
        Device (NR00) { Name (_HID, "LNTR0000") Name (_UID, One) Name (_CID, EisaId ("PNP0D80")) }
        Device (NR01) { Name (_HID, "LNTR0001") Name (_UID, One) Name (_CID, EisaId ("PNP0A05")) }
        Device (NR02) { Name (_HID, "LNTR0002") Name (_UID, One) Name (_CID, EisaId ("PNP0A06")) }
        Device (NR03) { Name (_HID, "LNTR0003") Name (_UID, One) Name (_CID, "ACPI0010") }
        Device (NR04) { Name (_HID, "LNTR0004") Name (_UID, One) Name (_CID, "ACPI0004") }
        Device (NR05) { Name (_HID, "LNTR0005") Name (_UID, One) Name (_CID, EisaId ("PNP0B00")) }
        Device (NR06) { Name (_HID, "LNTR0006") Name (_UID, One) Name (_CID, EisaId ("PNP0C32")) }
        Device (NT09)
        {
            Name (_HID, "LNTT0009")
            Name (_UID, One)
            Name (_STA, 0x0B)
            Method (_EJ0, 1) { }
            Method (_RMV) { Return (Zero) }
        }
        Device (NT10)
        {
            Name (_HID, "LNTT0010")
            Name (_UID, One)
            Name (_STA, 0x07)
            Method (_RMV) { Return (One) }
        }
        Device (NT11)
        {
            Name (_HID, "LNTT0011")
            Name (_UID, One)
            Name (_STA, 0x08)
        }
    }
    Scope (\_SB.PCI0)
    {
        Device (NT08) { Name (_HID, EisaId ("LNT0008")) }
    }
}
