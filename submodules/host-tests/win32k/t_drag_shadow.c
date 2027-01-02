/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test frame shadow selection during a remote window move
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drag_flags.h"
#include "shadow_effects.h"

int main(void)
{
    struct { unsigned int LayerFlags; } frame, *Window = &frame;
    struct { int Remote; } settings, *Settings = &settings;
    unsigned int Effects, Flags, i;

    for (i = 0; i < 64; ++i)
    {
        Settings->Remote = !!(i & 1);
        Effects = (i & 2 ? DWM_EFFECT_SHADOWS : 0) | (i & 4 ? DWM_EFFECT_HIDE_REMOTE_DRAG_SHADOW : 0);
        Flags = (i & 8 ? DWM_WINDOW_MOUSE_DRAG : 0) | (i & 16 ? DWM_WINDOW_CAPTURE_EXCLUDED : 0) |
                (i & 32 ? DWM_WINDOW_NC_SHADOW : 0);
        Window->LayerFlags = Flags;
        {
#include "apply_shadow.h"
        }
        if (!(i & 2) || (i & 13) == 13)
            Flags &= ~DWM_WINDOW_NC_SHADOW;
        if (Window->LayerFlags != Flags)
            return 1;
    }
    return DWM_WINDOW_CAPTURE_EXCLUDED == DWM_WINDOW_MOUSE_DRAG ||
           (DWM_EFFECT_DEFAULTS & DWM_EFFECT_HIDE_REMOTE_DRAG_SHADOW) != 0;
}
