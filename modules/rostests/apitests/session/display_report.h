/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Share what the desktops of a remote display session saw across a display change
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#pragma once

#define DISPLAY_DESKTOPS 3
#define DISPLAY_INPUT    0
#define DISPLAY_SECOND   1
#define DISPLAY_OTHER    2

typedef struct _DISPLAY_DESKTOP_REPORT
{
    BOOL Window;
    LONG Received;
    DWORD Bits;
    DWORD Size;
    RECT MessageRect;
    RECT QueriedRect;
} DISPLAY_DESKTOP_REPORT;

typedef struct _DISPLAY_REPORT
{
    DWORD SessionId;
    DWORD ProcessId;
    DWORD Stage;
    DWORD Error;
    DWORD RemoteCount;
    DWORD ModeWidth;
    DWORD ModeHeight;
    DWORD ModeBits;
    DWORD ModeCount;
    BOOL Switched;
    DISPLAY_DESKTOP_REPORT Desktop[DISPLAY_DESKTOPS];
} DISPLAY_REPORT;

static VOID
DisplayStepEventName(WCHAR Name[64], DWORD SessionId)
{
    _snwprintf(Name, 64, L"Global\\LiberNTDisplayStep-%lu", SessionId);
}
