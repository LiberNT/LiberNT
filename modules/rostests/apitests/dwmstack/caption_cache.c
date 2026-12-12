/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test caption layout retained with front surfaces
 */
#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include "../../../../base/system/dwm/framebuttons.h"
#include "../../../../subsystems/win/win32k/user/ntuser/captioncache.h"

static VOID TestFrameChange(void)
{
    DWM_WIN Window = {0};
    ULONG Old = DwmFrameButtonSignature(&Window);
    ULONG Changed;

    DwmInvalidateCaptionTheme();
    DwmInvalidateCaptionTheme();
    ok(DwmFrameButtonSignature(&Window) == Old, "Pending change altered the current frame\n");
    ok(DwmFrameBeginCaptionTheme(FALSE), "Queued theme change was lost\n");
    Changed = DwmFrameButtonSignature(&Window);
    ok(Changed != Old, "Caption sprites retained the previous theme\n");
    ok(!DwmFrameBeginCaptionTheme(FALSE), "A single theme change invalidated multiple frames\n");
    ok(DwmFrameButtonSignature(&Window) == Changed, "Generation changed twice\n");
    ok(DwmFrameBeginCaptionTheme(TRUE), "New settings did not invalidate the atlas\n");
    ok(DwmFrameButtonSignature(&Window) != Changed, "Settings change retained the old signature\n");
}

static VOID TestFrameBounds(void)
{
    DWM_WIN Window = {0};
    RECTL Bounds;
    ULONG *Atlas;

    Window.ClientX = 8;
    Window.ClientY = 48;
    Window.ClientWidth = 480;
    Window.ClientHeight = 300;
    Window.MenuBarHeight = 20;
    Window.BackdropNcExtend = 10;
    DwmFrameInterior(&Window, &Bounds);
    ok_eq_int(Bounds.top, 58);
    ok_eq_int(Bounds.bottom, 348);
    Window.CaptionState = DWM_CAPTION_STATE_VALID | DWM_CAPTION_STATE_SPRITE;
    Window.CaptionButtons[0].right = 257;
    Window.CaptionButtons[0].bottom = 24;
    Atlas = DwmFrameButtonAtlas(&Window, &Bounds);
    ok(!Atlas, "Failed button produced a cacheable atlas\n");
    if (Atlas)
        HeapFree(GetProcessHeap(), 0, Atlas);
    Window.CaptionButtons[0].right = 44;
    Atlas = DwmFrameButtonAtlas(&Window, &Bounds);
    ok(Atlas && Bounds.right == 44, "Retry did not get the new caption layout\n");
    if (Atlas)
        HeapFree(GetProcessHeap(), 0, Atlas);
}

START_TEST(caption_cache)
{
    DWM_CAPTION_CACHE Cache = {0};
    DWM_WIN Window = {0};
    ULONG Restored = DWM_CAPTION_STATE_VALID | DWM_CAPTION_STATE_RIGHT(0);
    ULONG Maximized = Restored | DWM_CAPTION_STATE_RESTORE | DWM_CAPTION_STATE_HOT(0);

    TestFrameChange();
    TestFrameBounds();
    Window.ChromeFlags = DWM_CHROME_HAS_CAPTION | DWM_CHROME_SYSMENU;
    Window.BackdropType = DWM_BACKDROP_NONE;
    ok(!IntCompositionNeedsCaptionLayout(&Window, FALSE), "GDI caption got a second set of buttons\n");
    ok(IntCompositionNeedsCaptionLayout(&Window, TRUE), "Disabling the backdrop lost caption buttons\n");
    Window.BackdropType = DWM_BACKDROP_MAIN;
    Window.ContentBackdrop = TRUE;
    ok(IntCompositionNeedsCaptionLayout(&Window, TRUE), "Content replaced the themed caption layout\n");
    Window.LayerFlags = DWM_WINDOW_FRAME_ALPHA;
    ok(IntCompositionNeedsCaptionLayout(&Window, FALSE), "Extended frame lost caption buttons\n");
    Window.LayerFlags = 0;
    Window.ChromeFlags |= DWM_CHROME_NO_REDIRECTION;
    ok(IntCompositionNeedsCaptionLayout(&Window, FALSE), "Unredirected frame lost caption buttons\n");
    ZeroMemory(&Window, sizeof(Window));

    Window.CaptionButtons[0].top = 8;
    Window.CaptionState = Maximized;
    IntCompositionCaptionCache(&Cache, TRUE, 1, &Window);
    ok(!Cache.Valid && Window.CaptionButtons[0].top == 8, "First held front must retain live metadata\n");
    Window.CaptionButtons[0].top = 0;
    Window.CaptionButtons[0].bottom = 21;
    Window.CaptionState = Restored;
    Window.MenuBarHeight = 19;
    IntCompositionCaptionCache(&Cache, FALSE, 1, &Window);
    Window.MenuBarHeight = 38;
    Window.CaptionButtons[0].top = 8;
    Window.CaptionButtons[0].bottom = 29;
    Window.CaptionState = Maximized;
    IntCompositionCaptionCache(&Cache, TRUE, 1, &Window);
    ok_eq_int(Window.MenuBarHeight, 19);
    ok(Window.CaptionButtons[0].top == 0 && Window.CaptionButtons[0].bottom == 21,
       "Held front lost its original row\n");
    ok(Window.CaptionState == (Restored | DWM_CAPTION_STATE_HOT(0)), "Held layout or live hot state lost\n");
    Window.CaptionState = 0;
    IntCompositionCaptionCache(&Cache, TRUE, 1, &Window);
    ok(Window.CaptionState == Restored, "Invalid current state replaced retained layout\n");
    Window.CaptionButtons[0].top = 8;
    Window.CaptionState = Maximized;
    IntCompositionCaptionCache(&Cache, TRUE, 2, &Window);
    ok(Window.CaptionButtons[0].top == 8 && Window.CaptionState == Maximized,
       "Old generation contaminated another front\n");
    Window.MenuBarHeight = 38;
    IntCompositionCaptionCache(&Cache, FALSE, 2, &Window);
    Window.CaptionButtons[0].top = 0;
    Window.CaptionState = Restored;
    IntCompositionCaptionCache(&Cache, TRUE, 2, &Window);
    ok_eq_int(Window.MenuBarHeight, 38);
    ok(Window.CaptionButtons[0].top == 8 && (Window.CaptionState & DWM_CAPTION_STATE_RESTORE),
       "Newly published front did not replace the snapshot\n");
    Window.CaptionState = 0;
    ZeroMemory(Window.CaptionButtons, sizeof(Window.CaptionButtons));
    IntCompositionCaptionCache(&Cache, FALSE, 3, &Window);
    Window.CaptionButtons[0].top = 8;
    Window.CaptionState = Maximized;
    IntCompositionCaptionCache(&Cache, TRUE, 3, &Window);
    ok(Window.CaptionState == 0 && Window.CaptionButtons[0].top == 0,
       "A front without buttons gained current decorations\n");
    ZeroMemory(&Cache, sizeof(Cache));
    Window.CaptionButtons[0].top = 4;
    Window.CaptionState = Restored;
    IntCompositionCaptionCache(&Cache, TRUE, 2, &Window);
    ok(Window.CaptionButtons[0].top == 4 && !Cache.Valid, "Reused entry kept old metadata\n");
}
