/*
 * PROJECT:     LiberNT System Settings
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Moving a page smoothly to where the mouse wheel sent it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#pragma once

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _SCROLL_MOTION
{
    BOOL Running;
    int Target;
    int Shown;
    double Exact;
    LONGLONG Last;
} SCROLL_MOTION;

/* Sends the page further by the distance; FALSE if it already is where it has to go */
BOOL
SettingsScrollBy(SCROLL_MOTION *Motion, int Position, int Distance, int Maximum);

/* Where the page belongs now. The motion ends this near to its target, or when something else scrolled the page. */
int
SettingsScrollStep(SCROLL_MOTION *Motion, int Position, int Near);

/* Returns when the screen shows what was painted */
void
SettingsScrollWait(void);

typedef enum _SETTINGS_WORK
{
    SettingsWorkQuit,
    SettingsWorkMessage,
    SettingsWorkEvent,
    SettingsWorkFrame
} SETTINGS_WORK;

/* What the message loop has to do next. It waits only while no page moves. */
SETTINGS_WORK
SettingsNextWork(const SCROLL_MOTION *Motion, const HANDLE *Events, DWORD Count, MSG *Message);

#ifdef __cplusplus
}
#endif
