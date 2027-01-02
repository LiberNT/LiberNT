/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A window region stays in its place when the compositor cuts the resize border off the window
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "base/system/dwm/dwm.c"
#include <hostcheck.h>
#include "rects.h"

static void
CheckShape(const char *Name, const DWM_WIN *Given, LONG OriginX, LONG OriginY, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    DWM_WIN Window = *Given;
    RECT Rect;

    DwmApplyResizeBorders(&Window, NULL, 0);
    HOST_CHECK(DwmWindowShapeRect(&Window, 0, OriginX, OriginY, &Rect));
    HOST_CHECK_MSG(Rect.left == Left && Rect.top == Top && Rect.right == Right && Rect.bottom == Bottom,
                   "%s: the region is at (%d,%d)-(%d,%d) instead of (%d,%d)-(%d,%d)", Name, (int)Rect.left, (int)Rect.top,
                   (int)Rect.right, (int)Rect.bottom, (int)Left, (int)Top, (int)Right, (int)Bottom);
    HOST_CHECK(!DwmWindowShapeRect(&Window, 1, OriginX, OriginY, &Rect));
}

int main(void)
{
    const RECTL Whole = { 8, 8, 1288, 760 }, Part = { 40, 50, 140, 90 };
    DWM_WIN Window;

    memset(&Window, 0, sizeof(Window));
    Window.LayerFlags = DWM_WINDOW_SHAPED;
    Window.ShapeRectCount = 1;
    Window.x = Window.y = -8;
    Window.cx = 1296;
    Window.cy = 768;
    Window.ResizeBorderLeft = Window.ResizeBorderTop = Window.ResizeBorderRight = Window.ResizeBorderBottom = 8;
    Window.ChromeFlags = DWM_CHROME_MAXIMIZED;
    g_DwmShapeRects = &Whole;
    g_DwmShapeRectTotal = 1;
    CheckShape("maximized", &Window, 0, 0, 0, 0, 1280, 752);
    Window.x += 1280;
    CheckShape("maximized on the right", &Window, 0, 0, 1280, 0, 2560, 752);
    Window.x -= 2560;
    CheckShape("maximized on the left", &Window, -1280, 0, 0, 0, 1280, 752);

    Window.AnimFlags = DWM_ANIM_MAXIMIZE;
    Window.AnimX = 92;
    Window.AnimY = 92;
    Window.AnimCx = 1296;
    Window.AnimCy = 768;
    CheckShape("on its way to the whole screen", &Window, 0, 0, 100, 100, 1380, 852);
    Window.AnimFlags = 0;

    Window.ChromeFlags = 0;
    Window.x = 100;
    Window.y = 120;
    Window.cx = 300;
    Window.cy = 220;
    Window.ResizeBorderLeft = Window.ResizeBorderRight = Window.ResizeBorderBottom = 7;
    Window.ResizeBorderTop = 0;
    g_DwmShapeRects = &Part;
    CheckShape("framed", &Window, 0, 0, 140, 170, 240, 210);
    Window.ChromeFlags = DWM_CHROME_KEEP_RESIZE_BORDERS;
    CheckShape("framed with its resize borders", &Window, 0, 0, 140, 170, 240, 210);
    Window.ChromeFlags = 0;
    Window.ResizeBorderLeft = Window.ResizeBorderRight = Window.ResizeBorderBottom = 0;
    CheckShape("without a resize border", &Window, 0, 0, 140, 170, 240, 210);
    return HOST_CHECK_DONE();
}
