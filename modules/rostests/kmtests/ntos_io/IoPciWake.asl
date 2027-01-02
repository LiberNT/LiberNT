/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Wake and sleep state objects of the PCI functions IoPciWake checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * QEMU names the function in slot n of the root bus S<8n>. The table needs, on a q35 machine:
 *   -device i82558b,bus=pcie.0,addr=X      for X in 5 6 7 c f 12
 *   -device edu,bus=pcie.0,addr=X          for X in 8 9 a b d e 10
 *   -device pcie-root-port,id=wakeport,bus=pcie.0,addr=11,chassis=17,slot=17 -device edu,bus=wakeport
 */
DefinitionBlock ("", "SSDT", 2, "LBRNT0", "PCIWAKE", 1)
{
    External (\_SB.PCI0.S30, DeviceObj)
    External (\_SB.PCI0.S38, DeviceObj)
    External (\_SB.PCI0.S40, DeviceObj)
    External (\_SB.PCI0.S48, DeviceObj)
    External (\_SB.PCI0.S50, DeviceObj)
    External (\_SB.PCI0.S58, DeviceObj)
    External (\_SB.PCI0.S60, DeviceObj)
    External (\_SB.PCI0.S68, DeviceObj)
    External (\_SB.PCI0.S70, DeviceObj)
    External (\_SB.PCI0.S78, DeviceObj)
    External (\_SB.PCI0.S80, DeviceObj)
    External (\_SB.PCI0.S88, DeviceObj)
    External (\_SB.PCI0.S90, DeviceObj)

    Scope (\_SB)
    {
        PowerResource (LPPR, 0, 0)
        {
            Name (STAT, One)
            Method (_STA) { Return (STAT) }
            Method (_ON) { STAT = One }
            Method (_OFF) { STAT = Zero }
        }
    }
    Scope (\_SB.PCI0.S30)
    {
        Name (_PRW, Package () { 0x0D, 3 })
        Name (TOLD, 0xFFFF)
        Method (_DSW, 3) { TOLD = Arg0 | (Arg1 << 4) | (Arg2 << 8) }
        Method (WHAT) { Return (TOLD) }
        Method (WAKE) { Notify (\_SB.PCI0.S30, 2) }
        Method (CHCK) { Notify (\_SB.PCI0.S30, One) }
    }
    Scope (\_SB.PCI0.S38) { Name (_PRW, Package () { 0x0D, 4 }) Name (_S3D, 2) }
    Scope (\_SB.PCI0.S40) { Name (_PRW, Package () { 0x0D, 4 }) Name (_S3D, 2) Name (_S4W, 3) }
    Scope (\_SB.PCI0.S48) { Name (_S3D, 2) }
    Scope (\_SB.PCI0.S50)
    {
        Name (_PRW, Package () { 0x0D, 3 })
        Name (TOLD, 0xFFFF)
        Method (_DSW, 3) { TOLD = Arg0 | (Arg1 << 4) | (Arg2 << 8) }
        Method (WHAT) { Return (TOLD) }
        Method (WAKE) { Notify (\_SB.PCI0.S50, 2) }
        Method (CHCK) { Notify (\_SB.PCI0.S50, One) }
    }
    Scope (\_SB.PCI0.S58) { Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, 2) }
    Scope (\_SB.PCI0.S60) { Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, 2) }
    Scope (\_SB.PCI0.S68) { Name (_PR0, Package () { \_SB.LPPR }) }
    Scope (\_SB.PCI0.S70) { Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, 3) Method (_PS0) { } Method (_PS3) { } }
    Scope (\_SB.PCI0.S78) { Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, 3) }
    Scope (\_SB.PCI0.S80) { Name (_PRW, Package () { 0x0D, 4 }) Name (_S3D, 3) Method (_PS0) { } Method (_PS3) { } }
    Scope (\_SB.PCI0.S88) { Name (_PR0, Package () { \_SB.LPPR }) }
    Scope (\_SB.PCI0.S90) { Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, 3) Method (_PS0) { } Method (_PS3) { } }
}
