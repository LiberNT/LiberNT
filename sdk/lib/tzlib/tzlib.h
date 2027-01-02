/*
 * PROJECT:     LiberNT Time Zone Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Time zone registry helpers shared by setup and the control panel
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

typedef struct _REG_TZI_FORMAT
{
    LONG Bias;
    LONG StandardBias;
    LONG DaylightBias;
    SYSTEMTIME StandardDate;
    SYSTEMTIME DaylightDate;
} REG_TZI_FORMAT, *PREG_TZI_FORMAT;

/* Calls back for each zone of the registry. What the callback returns is not used. */
typedef LONG (*PENUM_TIMEZONE_CALLBACK)(_In_ HKEY Zone, _In_ PCWSTR Name, _In_opt_ PVOID Context);

VOID EnumerateTimeZoneList(_In_ PENUM_TIMEZONE_CALLBACK Callback, _In_opt_ PVOID Context);

/* Sizes are in bytes. A name is only read when both its buffer and its size are given. */
LONG QueryTimeZoneData(_In_ HKEY Zone, _Out_opt_ PULONG Index, _Out_ PREG_TZI_FORMAT Rules,
                       _Out_opt_ PWCHAR Display, _Inout_opt_ PULONG DisplaySize,
                       _Out_opt_ PWCHAR Standard, _Inout_opt_ PULONG StandardSize,
                       _Out_opt_ PWCHAR Daylight, _Inout_opt_ PULONG DaylightSize);

/* The choices of this computer */
BOOL GetTimeZoneListIndex(_Inout_ PULONG Index);
BOOL GetAutoDaylight(VOID);
VOID SetAutoDaylight(_In_ BOOL Enable);
