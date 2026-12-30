/*
 * PROJECT:     LiberNT Headers
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tells display drivers that the memory of the firmware's screen goes to another owner
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/*
 * The first argument of the callback is an INBV_SCREEN_GIVEN_UP. When the callback returns, the driver must not touch
 * that memory any more. A driver that cannot let go sets Status. Runs at PASSIVE_LEVEL.
 */
#define INBV_SCREEN_GIVEN_UP_CALLBACK L"\\Callback\\BootScreenGivenUp"

typedef struct _INBV_SCREEN_GIVEN_UP
{
    ULONG64 Address;
    ULONG64 Length;
    NTSTATUS Status;
} INBV_SCREEN_GIVEN_UP, *PINBV_SCREEN_GIVEN_UP;

FORCEINLINE
BOOLEAN
InbvScreenMemoryOverlaps(
    _In_ const INBV_SCREEN_GIVEN_UP *GivenUp,
    _In_ ULONG64 Address,
    _In_ ULONG64 Length)
{
    return Length != 0 && GivenUp->Length != 0 &&
           Address <= GivenUp->Address + (GivenUp->Length - 1) &&
           GivenUp->Address <= Address + (Length - 1);
}
