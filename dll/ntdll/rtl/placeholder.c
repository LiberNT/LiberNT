/*
 * PROJECT:     LiberNT NT User-Mode DLL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Process and thread placeholder compatibility modes
 * COPYRIGHT:   Copyright 2026 Siddharth Upadhyay <siddharthu333@gmail.com>
 */

#include <ntdll.h>

CHAR
NTAPI
RtlQueryProcessPlaceholderCompatibilityMode(VOID)
{
    PPEB Peb = NtCurrentPeb();

    if (!Peb)
        return PHCM_ERROR_NO_PEB;

    return ReadNoFence8((volatile CHAR *)&Peb->PlaceholderCompatibilityMode);
}

CHAR
NTAPI
RtlSetProcessPlaceholderCompatibilityMode(
    _In_ CHAR Mode)
{
    PPEB Peb = NtCurrentPeb();

    if (Mode < PHCM_APPLICATION_DEFAULT || Mode > PHCM_MAX)
        return PHCM_ERROR_INVALID_PARAMETER;
    if (!Peb)
        return PHCM_ERROR_NO_PEB;

    return InterlockedExchange8((volatile CHAR *)&Peb->PlaceholderCompatibilityMode, Mode);
}

CHAR
NTAPI
RtlQueryThreadPlaceholderCompatibilityMode(VOID)
{
    PTEB Teb = NtCurrentTeb();

    if (!Teb)
        return PHCM_ERROR_NO_TEB;

    return Teb->PlaceholderCompatibilityMode;
}

CHAR
NTAPI
RtlSetThreadPlaceholderCompatibilityMode(
    _In_ CHAR Mode)
{
    PTEB Teb = NtCurrentTeb();
    CHAR Previous;

    if (Mode < PHCM_APPLICATION_DEFAULT || Mode > PHCM_MAX)
        return PHCM_ERROR_INVALID_PARAMETER;
    if (!Teb)
        return PHCM_ERROR_NO_TEB;

    Previous = Teb->PlaceholderCompatibilityMode;
    Teb->PlaceholderCompatibilityMode = Mode;
    ASSERT(Teb->PlaceholderCompatibilityMode == Mode);
    return Previous;
}
