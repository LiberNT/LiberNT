/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What the DefaultWindowMonitor test and its program share
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#pragma once

#define SHARED_NAME    L"DefaultWindowMonitorPlaces"
#define STARTF_MONITOR 0x00000400
#define CASCADE        24
#define WIDTH          300
#define HEIGHT         200

typedef struct _PLACES
{
    DWORD Flags;
    HMONITOR Monitor;
    RECT Cascade[CASCADE];
    RECT Wide;
    RECT Maximized;
    RECT Placed;
} PLACES;
