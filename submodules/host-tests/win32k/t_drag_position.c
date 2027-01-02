/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check drag shadow state against applied window positions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

enum { FALSE, TRUE, SC_MOVE, HTCAPTION, WM_MOUSEMOVE, MK_LBUTTON, W32K_BEHAVIOR_MOUSE_DRAG = 8 };
typedef struct { int left, top; } RECT;
struct window { RECT WindowRect; int BehaviorFlags; };

int main(void)
{
    int i;
    for (i = 0; i < 128; ++i)
    {
        struct window w = {{0, 0}, i & 64 ? W32K_BEHAVIOR_MOUSE_DRAG : 0}, *Window = &w;
        struct { int message, wParam; } Message = { i & 1 ? WM_MOUSEMOVE : 0, i & 2 ? MK_LBUTTON : 0 };
        int Command = i & 4 ? SC_MOVE : 0, WParam = i & 8 ? HTCAPTION : 0;
        int MouseDrag = FALSE, Damage = 0, Expected = i == 63;
#define W32kWindowAlive(window) ((i & 16) != 0)
#define W32kDefSetSizeMovePos(window, sizing, hit) ((window)->WindowRect.left = i & 32)
#define W32kCompositionWindowChanged(window) (++Damage)
#include "drag_position.h"
        if (MouseDrag != Expected || Damage != Expected)
            return 1;
#include "drag_cleanup.h"
        if (Damage != 2 * Expected || Window->BehaviorFlags != (i & 64 ? W32K_BEHAVIOR_MOUSE_DRAG : 0))
            return 2;
    }
    return 0;
}
