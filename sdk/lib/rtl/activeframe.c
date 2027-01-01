/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The list of active frames of a thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

/*
 * @implemented
 */
PTEB_ACTIVE_FRAME
NTAPI
RtlGetFrame(VOID)
{
    return NtCurrentTeb()->ActiveFrame;
}

/*
 * @implemented
 */
VOID
NTAPI
RtlPushFrame(
    _In_ PTEB_ACTIVE_FRAME Frame)
{
    PTEB Teb = NtCurrentTeb();

    Frame->Previous = Teb->ActiveFrame;
    Teb->ActiveFrame = Frame;
}

/*
 * @implemented
 */
VOID
NTAPI
RtlPopFrame(
    _In_ PTEB_ACTIVE_FRAME Frame)
{
    NtCurrentTeb()->ActiveFrame = Frame->Previous;
}
