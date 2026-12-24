/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The taskbar never waits for the icon of a window whose program is stopped
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>

typedef int BOOL;
typedef unsigned int UINT;
typedef void *HWND;
typedef void *HICON;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM;
typedef intptr_t LRESULT;
typedef uintptr_t DWORD_PTR;
#define _In_
#define _Out_
#define WM_GETICON 0x7F
#define SMTO_ABORTIFHUNG 2
#define SMTO_NOTIMEOUTIFNOTHUNG 8

static BOOL Stopped, WaitsForever;
static int Failures;

/* Windows 11: a window whose thread is suspended or stopped in a debugger never counts as hung */
static LRESULT
SendMessageTimeoutW(HWND Window, UINT Message, WPARAM wParam, LPARAM lParam, UINT Flags, UINT Timeout, DWORD_PTR *Result)
{
    (void)Window;
    (void)lParam;
    if (Stopped)
    {
        WaitsForever |= (Flags & SMTO_NOTIMEOUTIFNOTHUNG) != 0 || Timeout == 0;
        *Result = 0;
        return 0;
    }
    *Result = Message == WM_GETICON ? 100 + wParam : 0;
    return 1;
}

#include "base/shell/explorer/windowicon.h"

static void
Check(int Condition, const char *Message)
{
    if (!Condition)
    {
        fprintf(stderr, "FAIL: %s\n", Message);
        Failures++;
    }
}

int main(void)
{
    HICON Icon = &Icon;

    Check(AskWindowForIcon(&Icon, 2, &Icon) && Icon == (HICON)102, "a running window answers with its icon");
    Stopped = 1;
    Check(!AskWindowForIcon(&Icon, 2, &Icon) && Icon == NULL, "a stopped window gives no icon");
    Check(!WaitsForever, "a stopped window holds up the taskbar");
    return Failures != 0;
}
