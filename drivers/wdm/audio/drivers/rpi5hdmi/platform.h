/*
 * PROJECT:     LiberNT Raspberry Pi HDMI Audio
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     BCM2711 and BCM2712 HDMI0 hardware differences
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#pragma once

static inline unsigned
RpiHdmiCoreOffset(int Bcm2711, unsigned Offset)
{
    if (!Bcm2711)
        return Offset;

    switch (Offset)
    {
        case 0x0a4:
        case 0x0a8:
        case 0x0c0:
        case 0x0c4:
        case 0x0cc:
        case 0x0d0:
        case 0x0d4:
        case 0x0d8:
        case 0x0e8:
            return Offset - 8;
        case 0x114:
            return 0x100;
        case 0x18c:
            return 0x170;
        case 0x1c8:
            return 0x1a8;
        default:
            return Offset;
    }
}

static inline unsigned long long
RpiHdmiPixelClock(int Bcm2711, unsigned DeepColor, unsigned Misc,
                 unsigned DividerRegister, unsigned RateManager)
{
    unsigned Divider;
    unsigned long long Clock;

    DeepColor &= 15;
    if ((DeepColor && DeepColor != 4) || (Misc & 15) ||
        !(RateManager & 0x80000000u))
        return 0;

    if (Bcm2711)
        Divider = (DividerRegister >> 8) & 255;
    else
    {
        if (!(DividerRegister & (1u << 10)))
            return 0;
        Divider = DividerRegister & 1023;
    }
    if (!Divider)
        return 0;

    Clock = (unsigned long long)(RateManager & 0x7fffffffu) * 54000000;
    Clock = (Clock + (1u << 20)) >> 21;
    Clock = (Clock + Divider * 5) / (Divider * 10);
    if (Clock < 1000000 || Clock > 600000000)
        return 0;
    return Clock;
}

static inline unsigned long long
RpiHdmiPeripheralAddress(int Bcm2711, unsigned long long Physical)
{
    return Bcm2711 ? Physical - 0x80000000ull + 0x400000000ull : Physical;
}
