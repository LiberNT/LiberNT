/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test frame shadow selection during a remote window move
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>

#define WS_MINIMIZE 1u
#define WS_MAXIMIZE 2u
#define WS_BORDER 4u
enum { DWM_ANIM_MOVE = 1, DWM_ANIM_MAXIMIZE = 2 };
#include "shadow_effects.h"
#include "drag_flags.h"

static int
UserHasWindowEdge(unsigned int style, unsigned int exStyle)
{
    (void)exStyle;
    return (style & WS_BORDER) != 0;
}

static int
HasShadow(unsigned int style, int dragging, int animation, int pending, unsigned int Effects, unsigned int lf)
{
    struct { unsigned int style, ExStyle; } window = { style, 0 }, *w = &window;
    struct { int RemoteDragActive, AnimPending; } entry = { dragging, pending }, *e = &entry;
    struct { int AnimFlags; } g_DwmFrameWindows[] = { { animation } };
    struct { unsigned int LayerFlags; } frame, *Window = &frame;
    unsigned int count = 0;

#include "frame_shadow.h"

    Window->LayerFlags = lf;
#include "apply_shadow.h"

    return (Window->LayerFlags & DWM_WINDOW_NC_SHADOW) != 0;
}

int
main(void)
{
    static const struct
    {
        const char *name;
        unsigned int style;
        int dragging, animation, pending, expected;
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
        int actual = HasShadow(cases[i].style, cases[i].dragging, cases[i].animation, cases[i].pending, DWM_EFFECT_ALL, 0);
        if (actual != cases[i].expected)
        {
            fprintf(stderr, "%s: expected %d, got %d\n", cases[i].name, cases[i].expected, actual);
            ++failures;
        }
    }
    if (!HasShadow(WS_BORDER, 1, 0, 0, DWM_EFFECT_DEFAULTS, 0) ||
        HasShadow(WS_BORDER, 1, 0, 0, DWM_EFFECT_DEFAULTS & ~DWM_EFFECT_SHADOWS, 0) ||
        HasShadow(WS_BORDER, 0, 0, 0, DWM_EFFECT_ALL & ~DWM_EFFECT_SHADOWS, 0))
    {
        fprintf(stderr, "Remote drag preference or global shadow override failed\n");
        ++failures;
    }
    if (!HasShadow(WS_BORDER, 0, 0, 0, DWM_EFFECT_ALL, DWM_WINDOW_LAST_CHILD_LAYER))
    {
        fprintf(stderr, "Last child layer mistaken for a remote drag\n");
        ++failures;
    }
    return failures != 0;
}
