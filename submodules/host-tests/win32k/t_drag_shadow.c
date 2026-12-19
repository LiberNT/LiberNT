/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test frame shadow selection during a remote window move
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>

enum { WS_MINIMIZE = 1, WS_MAXIMIZE = 2, WS_BORDER = 4 };
enum { DWM_ANIM_MOVE = 1, DWM_ANIM_MAXIMIZE = 2 };
enum { DWM_WINDOW_NC_SHADOW = 1 };

static int
UserHasWindowEdge(unsigned int style, unsigned int exStyle)
{
    (void)exStyle;
    return (style & WS_BORDER) != 0;
}

static int
HasShadow(unsigned int style, int suppressed, int animation, int pending)
{
    struct { unsigned int style, ExStyle; } window = { style, 0 }, *w = &window;
    struct { int DragShadowSuppressed, AnimPending; } entry = { suppressed, pending }, *e = &entry;
    struct { int AnimFlags; } g_DwmFrameWindows[] = { { animation } };
    unsigned int count = 0, lf = 0;

#include "frame_shadow.h"

    return (lf & DWM_WINDOW_NC_SHADOW) != 0;
}

int
main(void)
{
    static const struct
    {
        const char *name;
        unsigned int style;
        int suppressed, animation, pending, expected;
    } cases[] =
    {
        { "stationary", WS_BORDER, 0, 0, 0, 1 },
        { "remote drag", WS_BORDER, 1, 0, 0, 0 },
        { "borderless", 0, 0, 0, 0, 0 },
        { "minimized", WS_BORDER | WS_MINIMIZE, 0, 0, 0, 0 },
        { "maximized", WS_BORDER | WS_MAXIMIZE, 0, 0, 0, 0 },
        { "restore move", WS_BORDER | WS_MAXIMIZE, 0, DWM_ANIM_MOVE, 0, 1 },
        { "drag during restore", WS_BORDER | WS_MAXIMIZE, 1, DWM_ANIM_MOVE, 0, 0 },
        { "maximize animation", WS_BORDER | WS_MAXIMIZE, 0, DWM_ANIM_MAXIMIZE, 0, 1 },
        { "pending animation", WS_BORDER | WS_MAXIMIZE, 0, 0, 1, 1 }
    };
    unsigned int i, failures = 0;

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        int actual = HasShadow(cases[i].style, cases[i].suppressed, cases[i].animation, cases[i].pending);
        if (actual != cases[i].expected)
        {
            fprintf(stderr, "%s: expected %d, got %d\n", cases[i].name, cases[i].expected, actual);
            ++failures;
        }
    }
    return failures != 0;
}
