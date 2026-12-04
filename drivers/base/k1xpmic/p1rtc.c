/*
 * PROJECT:     LiberNT SpacemiT K1 PMIC Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SpacemiT P1 RTC control register (P1 datasheet, Table 7-33 RTC_CTRL)
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#ifndef UNIT_TEST
#include <ntddk.h>
#endif
#include "p1rtc.h"

UCHAR
P1RtcLpoControl(
    _In_ UCHAR Control)
{
    return (UCHAR)(Control | P1_RTC_CONTROL_CRYSTAL | P1_RTC_CONTROL_OUT_32K | P1_RTC_CONTROL_CLOCK_CRYSTAL);
}
