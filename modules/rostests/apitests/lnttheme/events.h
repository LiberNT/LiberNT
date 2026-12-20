/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared layout of the window messages the hook DLL records for the theme engine tests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

/* 1 asks for a count of the folders a window reads for the timer a WM_NULL names, which comes back plus 2 */
#define LNT_TEST_SEARCH_PROP L"LiberNT.Test.Searches"
#define LNT_TEST_EVENT_PROP    L"LiberNT.Test.Record"
#define LNT_TEST_EVENT_MAPPING L"LiberNT.Test.Events"
#define LNT_TEST_EVENT_MAX     256

typedef struct _LNT_TEST_EVENT
{
    ULONG Tag;
    UINT Message;
    BOOL Visible;
    BOOL Child;
    BOOL Held;
    RECT Region;
} LNT_TEST_EVENT;

typedef struct _LNT_TEST_EVENTS
{
    LONG Count;
    LNT_TEST_EVENT Events[LNT_TEST_EVENT_MAX];
} LNT_TEST_EVENTS;
