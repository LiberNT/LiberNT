/*
 * PROJECT:     LiberNT SpacemiT K1 PMIC Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SpacemiT P1 RTC control register (P1 datasheet, Table 7-33 RTC_CTRL)
 * COPYRIGHT:   Copyright 2026 Matt Coburn <matt@coburntechsolutions.com.au>
 */

#pragma once

#define P1_RTC_CONTROL_CRYSTAL          (1U << 0)
#define P1_RTC_CONTROL_OUT_32K          (1U << 1)
#define P1_RTC_CONTROL_CLOCK_CRYSTAL    (1U << 3)

UCHAR
P1RtcLpoControl(
    _In_ UCHAR Control);
