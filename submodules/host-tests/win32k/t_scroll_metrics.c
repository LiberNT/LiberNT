/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Scroll bar geometry under the theme's scroll metrics: no arrows and the theme's minimum thumb
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/scroll.c"
#include <hostrt.h>
#include "unscaled.h"

#define ARROW 17
#define THUMB(Info) ((Info).xyThumbBottom - (Info).xyThumbTop)

static LNTSCROLLMETRICS Metrics;
static W32K_WINDOW Window;
static W32K_WINDOW_VIEW View;
static W32K_SCROLL_VIEW Bars;
static LONG LockDepth = 1;

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
PW32K_THREAD NTAPI W32kGetCurrentThread(VOID) { return NULL; }
PW32K_INPUT_QUEUE W32kThreadInput(PW32K_THREAD W32Thread) { (VOID)W32Thread; return NULL; }

LONG NTAPI W32kGetSystemMetric(INT Index)
{
    HOST_CHECK_MSG(Index == SM_CXVSCROLL || Index == SM_CYHSCROLL, "metric %d", Index);
    return ARROW;
}

const LNTSCROLLMETRICS *W32kLntScrollMetrics(VOID)
{
    HOST_CHECK(LockDepth > 0);
    return &Metrics;
}

static SCROLLBARINFO Query(INT Position)
{
    SCROLLBARINFO Info;

    Bars.Vertical.Position = Position;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    HOST_CHECK(W32kGetScrollBarInfoLocked(&Window, OBJID_VSCROLL, &Info));
    return Info;
}

static VOID TestSystemBar(VOID)
{
    SCROLLBARINFO Info;

    RtlZeroMemory(&Metrics, sizeof(Metrics));
    Info = Query(0);
    HOST_CHECK_MSG(Info.rcScrollBar.bottom - Info.rcScrollBar.top == 282, "the bar is %ld px long",
                   Info.rcScrollBar.bottom - Info.rcScrollBar.top);
    HOST_CHECK_MSG(Info.xyThumbTop == ARROW && Info.dxyLineButton == ARROW && THUMB(Info) == W32K_SCROLL_MIN_THUMB,
                   "the system bar starts its %d px thumb at %d", THUMB(Info), Info.xyThumbTop);
    Info = Query(990);
    HOST_CHECK_MSG(Info.xyThumbBottom == 282 - ARROW, "the system thumb ends at %d at the last position", Info.xyThumbBottom);
}

static VOID TestArrowless(VOID)
{
    SCROLLBARINFO Info;

    Metrics.cbSize = sizeof(Metrics);
    Metrics.bNoArrows = TRUE;
    Metrics.iMinThumb = 36;
    Info = Query(0);
    HOST_CHECK_MSG(Info.xyThumbTop == 0 && Info.xyThumbBottom == 36,
                   "at its first position the arrowless thumb is at %d-%d", Info.xyThumbTop, Info.xyThumbBottom);
    Info = Query(990);
    HOST_CHECK_MSG(Info.xyThumbBottom == 282 && Info.xyThumbTop == 282 - 36,
                   "at its last position the arrowless thumb is at %d-%d", Info.xyThumbTop, Info.xyThumbBottom);

    Metrics.bNoArrows = FALSE;
    Info = Query(0);
    HOST_CHECK_MSG(Info.xyThumbTop == ARROW && Info.dxyLineButton == ARROW && THUMB(Info) == 36,
                   "with arrows the theme's minimum thumb is %d px at %d", THUMB(Info), Info.xyThumbTop);
    Metrics.iMinThumb = 5;
    Info = Query(0);
    HOST_CHECK_MSG(THUMB(Info) == W32K_SCROLL_MIN_THUMB, "a theme minimum below the system one shrinks the thumb to %d",
                   THUMB(Info));

    Metrics.iMinThumb = 36;
    View.Dpi = 144;
    Info = Query(0);
    HOST_CHECK_MSG(THUMB(Info) == 54, "the theme's minimum thumb is %d px at 144 DPI", THUMB(Info));
    View.Dpi = 0;

    Bars.Vertical.Page = 0;
    Metrics.bNoArrows = TRUE;
    Info = Query(0);
    HOST_CHECK_MSG(Info.xyThumbTop == 0 && THUMB(Info) == 36, "a bar without a page has a %d px thumb at %d",
                   THUMB(Info), Info.xyThumbTop);
    Metrics.iMinThumb = 0;
    Info = Query(0);
    HOST_CHECK_MSG(THUMB(Info) == ARROW, "an arrowless bar without a page has a %d px thumb", THUMB(Info));
    Bars.Vertical.Page = 10;
    RtlZeroMemory(&Metrics, sizeof(Metrics));
}

int main(void)
{
    Window.Style = WS_VISIBLE | WS_VSCROLL;
    Window.WindowRect.left = 40;
    Window.WindowRect.top = 40;
    Window.WindowRect.right = 360;
    Window.WindowRect.bottom = 360;
    Window.ClientRect.left = 48;
    Window.ClientRect.top = 70;
    Window.ClientRect.right = 335;
    Window.ClientRect.bottom = 352;
    Window.View = &View;
    Window.Scroll = &Bars;
    Bars.Vertical.Maximum = 999;
    Bars.Vertical.Page = 10;
    Bars.Vertical.Flags = ESB_ENABLE_BOTH;
    Bars.Horizontal = Bars.Vertical;
    TestSystemBar();
    TestArrowless();
    return HOST_CHECK_DONE();
}
