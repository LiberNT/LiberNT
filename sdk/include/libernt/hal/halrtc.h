/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Platform real time clock a driver registers with the ARM HAL
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* For a platform clock a driver brings up after the HAL started, such as the ACPI time and alarm device. */
typedef struct _HAL_ARM64_REAL_TIME_CLOCK
{
    PCSTR Name;
    NTSTATUS (NTAPI *Query)(_Out_ PTIME_FIELDS TimeFields);
    NTSTATUS (NTAPI *Set)(_In_ PTIME_FIELDS TimeFields);
} HAL_ARM64_REAL_TIME_CLOCK, *PHAL_ARM64_REAL_TIME_CLOCK;

/* Query and Set run at PASSIVE_LEVEL; Set may be NULL. STATUS_TOO_LATE when a clock is registered already. */
NTSTATUS
NTAPI
HalArm64RegisterRealTimeClock(
    _In_ const HAL_ARM64_REAL_TIME_CLOCK *Clock);

/* Returns once no Query of Clock is running. */
VOID
NTAPI
HalArm64UnregisterRealTimeClock(
    _In_ const HAL_ARM64_REAL_TIME_CLOCK *Clock);
