/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Firmware devices with the wake and sleep state objects IoAcpiWake checks
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "SSDT", 2, "LBRNT0", "DEVWAKE", 1)
{
    Name (\_S1, Package () { One, One, Zero, Zero })

    Scope (\_SB)
    {
        PowerResource (LWPR, 0, 0)
        {
            Name (STAT, One)
            Method (_STA) { Return (STAT) }
            Method (_ON) { STAT = One }
            Method (_OFF) { STAT = Zero }
        }
        PowerResource (LWP3, 3, 0)
        {
            Name (STAT, One)
            Method (_STA) { Return (STAT) }
            Method (_ON) { STAT = One }
            Method (_OFF) { STAT = Zero }
        }
        PowerResource (LWP1, 1, 0)
        {
            Name (STAT, One)
            Method (_STA) { Return (STAT) }
            Method (_ON) { STAT = One }
            Method (_OFF) { STAT = Zero }
        }
        Device (LW00) { Name (_HID, "LNTW0000") Name (_UID, Zero) }
        Device (LW01) { Name (_HID, "LNTW0001") Name (_UID, Zero) Name (_S3D, 2) }
        Device (LW02) { Name (_HID, "LNTW0002") Name (_UID, Zero) Name (_S1D, One) Name (_S3D, One) Name (_S4D, 2) }
        Device (LW03) { Name (_HID, "LNTW0003") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) }
        Device (LW04) { Name (_HID, "LNTW0004") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) }
        Device (LW05) { Name (_HID, "LNTW0005") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 5 }) }
        Device (LW06) { Name (_HID, "LNTW0006") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, Zero }) }
        Device (LW07) { Name (_HID, "LNTW0007") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3D, 2) }
        Device (LW08) { Name (_HID, "LNTW0008") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3D, 2) Name (_S3W, 3) }
        Device (LW09) { Name (_HID, "LNTW0009") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, 2) }
        Device (LW0A) { Name (_HID, "LNTW000A") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S3D, 2) Name (_S4D, 3) Name (_S3W, 2) Name (_S4W, 3) }
        Device (LW0B) { Name (_HID, "LNTW000B") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Method (_PS0) { } Method (_PS3) { } }
        Device (LW0C) { Name (_HID, "LNTW000C") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Method (_PS0) { } Method (_PS1) { } Method (_PS2) { } Method (_PS3) { } }
        Device (LW0D) { Name (_HID, "LNTW000D") Name (_UID, Zero) Method (_PS0) { } Method (_PS1) { } Method (_PS2) { } Method (_PS3) { } }
        Device (LW0E) { Name (_HID, "LNTW000E") Name (_UID, Zero) Name (_PR0, Package () { LWPR }) Name (_PR2, Package () { LWPR }) Name (_PR3, Package () { LWPR }) Name (_PRW, Package () { 0x0D, 3 }) }
        Device (LW0F) { Name (_HID, "LNTW000F") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3, LWPR }) Name (_PR0, Package () { LWPR }) }
        Device (LW10) { Name (_HID, "LNTW0010") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S0W, 3) }
        Device (LW11) { Name (_HID, "LNTW0011") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S0W, 4) Name (_S3W, 4) }
        Device (LW12) { Name (_HID, "LNTW0012") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 2 }) }
        Device (LW13) { Name (_HID, "LNTW0013") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, One }) Name (_S1D, One) }
        Device (LW14) { Name (_HID, "LNTW0014") Name (_UID, Zero) Name (_S3W, 2) Name (_S0W, 2) }
        Device (LW15) { Name (_HID, "LNTW0015") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3D, Zero) }
        Device (LW16) { Name (_HID, "LNTW0016") Name (_UID, Zero) Name (_S3D, 4) Name (_S4D, 7) }
        Device (LW17) { Name (_HID, "LNTW0017") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3D, 3) Name (_S3W, One) }
        Device (LW18) { Name (_HID, "LNTW0018") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S4W, 2) }
        Device (LW19) { Name (_HID, "LNTW0019") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S3D, One) }
        Device (LW1A) { Name (_HID, "LNTW001A") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S3W, One) }
        Device (LW1B) { Name (_HID, "LNTW001B") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, 3) }
        Device (LW1C) { Name (_HID, "LNTW001C") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S0W, 4) }
        Device (LW1D) { Name (_HID, "LNTW001D") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, 4) }
        Device (LW1E) { Name (_HID, "LNTW001E") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Method (_PS0) { } Method (_PS1) { } Method (_PS2) { } Method (_PS3) { } }
        Device (LW1F) { Name (_HID, "LNTW001F") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_PR0, Package () { LWP3 }) }
        Device (LW20) { Name (_HID, "LNTW0020") Name (_UID, Zero) Name (_PR0, Package () { LWPR }) }
        Device (LW21) { Name (_HID, "LNTW0021") Name (_UID, Zero) Name (_PR0, Package () { LWP3 }) }
        Device (LW22) { Name (_HID, "LNTW0022") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_PR0, Package () { LWPR }) Name (_S3D, 2) }
        Device (LW23) { Name (_HID, "LNTW0023") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S4D, 2) }
        Device (LW24) { Name (_HID, "LNTW0024") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S3D, One) Name (_S4D, 2) }
        Device (LW25) { Name (_HID, "LNTW0025") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3, LWP3 }) }
        Device (LW26) { Name (_HID, "LNTW0026") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3, LWPR }) }
        Device (LW27) { Name (_HID, "LNTW0027") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, Zero) }
        Device (LW28) { Name (_HID, "LNTW0028") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3D, One) Name (_S3W, Zero) }
        Device (LW29) { Name (_HID, "LNTW0029") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_PR0, Package () { LWPR }) Name (_PR1, Package () { LWP3 }) Name (_PR2, Package () { LWP3 }) }
        Device (LW2A) { Name (_HID, "LNTW002A") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_PR0, Package () { LWPR }) Name (_S3W, 2) }
        Device (LW2B) { Name (_HID, "LNTW002B") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S3W, 2) Name (_S4W, 3) }
        Device (LW2C) { Name (_HID, "LNTW002C") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 5 }) Name (_S3D, One) }
        Device (LW2D) { Name (_HID, "LNTW002D") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S1D, One) }
        Device (LW2E) { Name (_HID, "LNTW002E") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, One }) }
        Device (LW2F) { Name (_HID, "LNTW002F") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S3W, 3) Name (_S4W, 2) }
        Device (LW30) { Name (_HID, "LNTW0030") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S4W, 2) }
        Device (LW31) { Name (_HID, "LNTW0031") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S1W, 2) }
        Device (LW32) { Name (_HID, "LNTW0032") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S1W, 3) Name (_S3W, One) }
        Device (LW33) { Name (_HID, "LNTW0033") Name (_UID, Zero) Name (_PR0, Package () { LWPR }) Name (_S3D, Zero) }
        Device (LW34) { Name (_HID, "LNTW0034") Name (_UID, Zero) Name (_PR0, Package () { LWPR }) Name (_PR1, Package () { LWP3 }) }
        Device (LW35) { Name (_HID, "LNTW0035") Name (_UID, Zero) Name (_PR0, Package () { LWPR }) Name (_PR2, Package () { LWPR }) Name (_S3D, 2) }
        Device (LW36) { Name (_HID, "LNTW0036") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, One }) Name (_S1D, One) }
        Device (LW37) { Name (_HID, "LNTW0037") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, One }) Name (_S1W, 3) }
        Device (LW38) { Name (_HID, "LNTW0038") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S1D, One) Name (_S3W, 3) }
        Device (LW39) { Name (_HID, "LNTW0039") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3D, 3) }
        Device (LW3A) { Name (_HID, "LNTW003A") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S3D, 3) }
        Device (LW3B) { Name (_HID, "LNTW003B") Name (_UID, Zero) Name (_S1D, 2) Name (_S3D, One) }
        Device (LW3C) { Name (_HID, "LNTW003C") Name (_UID, Zero) Name (_S1D, One) Name (_S3D, 3) }
        Device (LW3D) { Name (_HID, "LNTW003D") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_PR0, Package () { LWP3, LWPR }) }
        Device (LW3E) { Name (_HID, "LNTW003E") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 2 }) Name (_S1W, 2) Name (_S2W, 3) }
        Device (LW3F) { Name (_HID, "LNTW003F") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 7 }) }
        Device (LW40) { Name (_HID, "LNTW0040") Name (_UID, Zero) Method (_PRW) { Return (Package () { 0x0D, 3 }) } }
        Device (LW41) { Name (_HID, "LNTW0041") Name (_UID, Zero) Method (_S3D) { Return (2) } }
        Device (LW42) { Name (_HID, "LNTW0042") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S4D, 2) Name (_S4W, 2) }
        Device (LW43) { Name (_HID, "LNTW0043") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, One) Name (_S4W, 2) }
        Device (LW44) { Name (_HID, "LNTW0044") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S1W, 3) Name (_S3W, 2) }
        Device (LW45) { Name (_HID, "LNTW0045") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S2W, One) }
        Device (LW46) { Name (_HID, "LNTW0046") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, One }) Name (_S1D, 2) Name (_S3W, 3) }
        Device (LW47) { Name (_HID, "LNTW0047") Name (_UID, Zero) Name (_PR0, Package () { LWP1 }) }
        Device (LW48) { Name (_HID, "LNTW0048") Name (_UID, Zero) Name (_PR0, Package () { LWPR }) Name (_PR1, Package () { LWP1 }) }
        Device (LW49) { Name (_HID, "LNTW0049") Name (_UID, Zero) Name (_S1D, 2) }
        Device (LW4A) { Name (_HID, "LNTW004A") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S1W, One) Name (_S3W, 2) }
        Device (LW4B) { Name (_HID, "LNTW004B") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, One }) Name (_S3W, 2) Name (_S4W, One) }
        Device (LW4C) { Name (_HID, "LNTW004C") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S1W, One) Name (_S4W, 2) }
        Device (LW4D) { Name (_HID, "LNTW004D") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S1W, 2) Name (_S4W, One) }
        Device (LW4E) { Name (_HID, "LNTW004E") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 3 }) Name (_S3W, 2) Method (_PS0) { } Method (_PS1) { } Method (_PS2) { } Method (_PS3) { } }
        Device (LW4F) { Name (_HID, "LNTW004F") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S4W, One) Method (_PS0) { } Method (_PS1) { } Method (_PS2) { } Method (_PS3) { } }
        Device (LW50) { Name (_HID, "LNTW0050") Name (_UID, Zero) Name (_PRW, Package () { 0x0D, 4 }) Name (_S3W, 2) Name (_PR0, Package () { LWPR }) Method (_PS0) { } Method (_PS1) { } Method (_PS2) { } Method (_PS3) { } }
        PowerResource (LWPW, 0, 0)
        {
            Name (STAT, Zero)
            Method (_STA) { Return (STAT) }
            Method (_ON) { STAT = One }
            Method (_OFF) { STAT = Zero }
        }
        Device (LQ00)
        {
            Name (_HID, "LNTQ0000") Name (_CID, "PNP0A06") Name (_UID, Zero)
            Name (_PRW, Package () { 0x0D, 3, LWPW })
            Name (TOLD, 0xFFFF)
            Method (_DSW, 3) { TOLD = Arg0 | (Arg1 << 4) | (Arg2 << 8) }
            Method (WHAT) { Return (TOLD | (\_SB.LWPW.STAT << 16)) }
            Method (WAKE) { Notify (LQ00, 2) }
            Method (CHCK) { Notify (LQ00, One) }
        }
        Device (LQ01)
        {
            Name (_HID, "LNTQ0001") Name (_CID, "PNP0A06") Name (_UID, Zero)
            Name (_PRW, Package () { 0x0E, 3 })
            Name (TOLD, 0xFFFF)
            Method (_PSW, 1) { TOLD = Arg0 }
            Method (WHAT) { Return (TOLD) }
            Method (WAKE) { Notify (LQ01, 2) }
            Method (CHCK) { Notify (LQ01, One) }
        }
        Device (LQ02)
        {
            Name (_HID, "LNTQ0002") Name (_CID, "PNP0A06") Name (_UID, Zero)
            Method (WHAT) { Return (Zero) }
            Method (WAKE) { Notify (LQ02, 2) }
        }
        Device (LQ03)
        {
            Name (_HID, "LNTQ0003") Name (_CID, "PNP0A06") Name (_UID, Zero)
            Name (_PRW, Package () { 0x0D, 4 })
            Name (TOLD, 0xFFFF)
            Method (_DSW, 3) { TOLD = Arg0 | (Arg1 << 4) | (Arg2 << 8) }
            Method (_PSW, 1) { TOLD = 0xEEEE }
            Method (WHAT) { Return (TOLD) }
            Method (WAKE) { Notify (LQ03, 2) }
            Method (CHCK) { Notify (LQ03, One) }
        }
        Device (LQ04)
        {
            Name (_HID, "LNTQ0004") Name (_CID, "PNP0A06") Name (_UID, Zero)
            Name (_PRW, Package () { 0x0D, Zero })
            Name (TOLD, 0xFFFF)
            Method (_DSW, 3) { TOLD = Arg0 | (Arg1 << 4) | (Arg2 << 8) }
            Method (WHAT) { Return (TOLD) }
            Method (WAKE) { Notify (LQ04, 2) }
            Method (CHCK) { Notify (LQ04, One) }
        }
    }
}
