/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Preview handlers that say what they got and on which thread
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

/* the last digit is the way in which the class takes its file */
#define PANE_HANDLER_CLSID L"{2F3A9E14-7C55-4B0C-8E7A-5D1C6B90A7%02X}"
#define PANE_HANDLER_SECTION L"lntpanehandler-data"
#define PANE_HANDLER_SHOWN L"lntpanehandler-shown"

enum { PANE_STREAM, PANE_ITEM, PANE_FILE, PANE_KINDS };

typedef struct _PANE_HANDLER_DATA
{
    LONG Created[PANE_KINDS];
    LONG Initialized[PANE_KINDS];
    DWORD Process;
    DWORD Thread;
    BOOL Named; /* the stream is the file itself and not a copy in memory */
    WCHAR Path[MAX_PATH];
} PANE_HANDLER_DATA;
