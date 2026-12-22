/*
 * PROJECT:     LiberNT Themes
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Diagonal reflections of the glass surfaces of the shell
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* Light in levels of 255 at a point of a 1024x768 screen; Center is the middle of the window, which moves the bands a little. */
static __inline float
AeroLight(float x, float y, float Center)
{
    /* Measured on public Windows 7 screenshots, in tenths of a level. */
    static const struct { short At; short Light; } Stops[] =
    {
        { 40, 52 }, { 194, 58 }, { 234, 28 }, { 250, 96 }, { 260, 98 }, { 292, 76 }, { 320, 16 }, { 334, 31 }, { 340, 84 },
        { 346, 175 }, { 350, 193 }, { 386, 215 }, { 422, 214 }, { 460, 106 }, { 494, 67 }, { 502, 106 }, { 510, 177 }, { 532, 214 },
        { 540, 210 }, { 549, 118 }, { 556, 118 }, { 586, 142 }, { 598, 77 }, { 634, 27 }, { 642, 48 }, { 650, 172 }, { 654, 203 },
        { 670, 210 }, { 698, 188 }, { 704, 142 }, { 710, 57 }, { 718, 38 }, { 774, 75 }, { 834, 61 }, { 838, 70 }, { 846, 137 },
        { 850, 151 }, { 902, 188 }, { 942, 192 }, { 962, 126 }, { 984, 11 }, { 992, 0 }, { 996, 28 }, { 1002, 139 }, { 1006, 172 },
        { 1016, 152 }, { 1044, 9 }, { 1052, 31 }, { 1060, 160 }, { 1064, 176 }, { 1120, 172 }, { 1128, 155 }, { 1138, 90 }, { 1146, 58 },
        { 1160, 80 }, { 1190, 110 }, { 1235, 110 }, { 1265, 60 }
    };
    float u = x - (y - 731.0f) * 0.556f - (Center - 512.0f) * 0.116f;
    unsigned Last = sizeof(Stops) / sizeof(Stops[0]) - 1, i = 1;

    if (u <= Stops[0].At)
        return Stops[0].Light * 0.1f;
    if (u >= Stops[Last].At)
        return Stops[Last].Light * 0.1f;
    while (u > Stops[i].At)
        i++;
    return (Stops[i - 1].Light + (Stops[i].Light - Stops[i - 1].Light) * (u - Stops[i - 1].At) /
                                     (Stops[i].At - Stops[i - 1].At)) * 0.1f;
}
