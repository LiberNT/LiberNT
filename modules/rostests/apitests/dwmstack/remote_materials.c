/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that the compositor draws backdrop materials solid in a remote session
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include <libernt/desktoppeek.h>
#include "../../../../base/system/dwm/settings.h"
#include "../../../../base/system/dwm/backdrop.h"

static void InitWindow(DWM_WIN *Window, ULONG Type, ULONG Region)
{
    memset(Window, 0, sizeof(*Window));
    Window->BackdropType = Type;
    Window->BackdropRegion = Region;
    Window->BackdropOpacity = 200;
    Window->CaptionColor = DWM_COLOR_DEFAULT;
    Window->cx = Window->cy = 100;
    Window->BaseUpdateId = 1;
    Window->LayerFlags = DWM_WINDOW_NC_SHADOW | DWM_WINDOW_FRAME_ALPHA | DWM_WINDOW_ACTIVE;
}

static void TestBackdrop(BOOL Remote, ULONG Type, ULONG Region, DWM_BACKDROP_EFFECT_KIND ExpectedEffect)
{
    DWM_SETTINGS Settings = {DWM_EFFECT_ALL, FALSE, NULL, Remote};
    DWM_BACKDROP_PLAN Plan;
    DWM_WIN Window;

    InitWindow(&Window, Type, Region);
    DwmSettingsApplyWindow(&Settings, &Window);
    ok(Window.BackdropType == Type, "remote %d: type %lu, expected %lu\n", Remote, Window.BackdropType, Type);
    ok(Window.BackdropRegion == Region, "remote %d type %lu: region %lu, expected %lu\n", Remote, Type,
       Window.BackdropRegion, Region);
    ok(Window.BackdropOpacity == 200, "remote %d type %lu: opacity %lu, expected 200\n", Remote, Type,
       Window.BackdropOpacity);
    DwmBackdropEvaluatePlan(&Window, 16, &Plan);
    ok(Plan.Effect == ExpectedEffect, "remote %d type %lu: effect %u, expected %u\n", Remote, Type,
       (unsigned)Plan.Effect, (unsigned)ExpectedEffect);
    if (ExpectedEffect == DwmBackdropEffectSolidFallback)
    {
        DWM_BACKDROP_MASK_KIND Mask = Region == DWM_BACKDROP_REGION_WINDOW ?
                                     DwmBackdropMaskWindow : DwmBackdropMaskNonClient;
        ok(Plan.Mask == Mask, "remote %d type %lu: mask %u, expected %u\n", Remote, Type,
           (unsigned)Plan.Mask, (unsigned)Mask);
    }
    ok(Window.LayerFlags & DWM_WINDOW_NC_SHADOW, "remote %d type %lu: the shadow was dropped\n", Remote, Type);
    ok(Settings.Effects == DWM_EFFECT_ALL, "remote %d type %lu: the user's effects changed to 0x%lx\n", Remote, Type,
       Settings.Effects);
}

static void TestBlur(BOOL Remote, BOOL ExpectFilter)
{
    DWM_SETTINGS Settings = {DWM_EFFECT_ALL, FALSE, NULL, Remote};
    DWM_WIN Window;

    InitWindow(&Window, DWM_BACKDROP_NONE, 0);
    Window.BlurFlags = DWM_BLUR_ENABLE | DWM_BLUR_REGION_ENTIRE_WINDOW;
    Window.BlurRectCount = 3;
    DwmSettingsApplyWindow(&Settings, &Window);
    ok(((Window.BlurFlags & DWM_BLUR_DISABLE_FILTER) == 0) == ExpectFilter, "remote %d: blur flags 0x%lx\n", Remote,
       Window.BlurFlags);
    ok((Window.BlurRectCount == 3) == ExpectFilter, "remote %d: %lu blur rectangles\n", Remote, Window.BlurRectCount);
    ok(Window.BlurFlags & DWM_BLUR_ENABLE, "remote %d: the pixel alpha rule was dropped\n", Remote);
}

static void TestUpdate(void)
{
    BOOL Remote = GetSystemMetrics(SM_REMOTESESSION) != 0;
    DWM_SETTINGS Settings = {DWM_EFFECT_ALL, FALSE, NULL, Remote};

    DwmSettingsUpdateRemote(&Settings);
    ok(Settings.Remote == Remote && !Settings.Changed, "an unchanged session state marked the settings changed\n");
    Settings.Remote = !Remote;
    DwmSettingsUpdateRemote(&Settings);
    ok(Settings.Remote == Remote, "the session state was not picked up\n");
    ok(Settings.Changed, "a session state change did not mark the settings changed\n");
}

static BOOL TestGpuActive(void)
{
    return TRUE;
}

static void TestThemeInvalidation(void)
{
    DWM_SETTINGS Settings = {DWM_EFFECT_ALL, FALSE, TestGpuActive, FALSE};
    HWND Window = DwmSettingsCreateWindow(GetModuleHandleW(NULL), &Settings);
    ok(Window != NULL, "Settings window creation failed %lu\n", GetLastError());
    if (!Window)
        return;
    Settings.Changed = FALSE;
    SendMessageW(Window, DWM_SETTINGS_PEEK, (WPARAM)Window, 0);
    ok(!Settings.PeekButton && !DwmSettingsUpdatePeek(&Settings), "Accepted non-shell request\n");
    Settings.PeekButton = Window;
    Settings.Peeking = TRUE;
    ok(DwmSettingsUpdatePeek(&Settings), "Missing cleanup damage\n");
    ok(!Settings.Peeking && !Settings.PeekButton, "Stale Peek state\n");
    ok(!DwmSettingsUpdatePeek(&Settings), "Repeated cleanup damage\n");
    SendMessageW(Window, DWM_SETTINGS_QUERY, 0, 0);
    ok(!Settings.Changed, "Query invalidated composition\n");
    SendMessageW(Window, WM_THEMECHANGED, 0, 0);
    ok(Settings.Changed, "Theme change did not invalidate composition\n");
    ok_eq_int(Settings.Effects, DWM_EFFECT_ALL);
    DestroyWindow(Window);
}

static void TestDesktopPeek(void)
{
    DWM_SETTINGS Settings = {DWM_EFFECT_ALL, FALSE, TestGpuActive, FALSE};
    DWM_WIN Normal, Window;
    ULONG i;
    const ULONG Cases[] = { DWM_CHROME_HAS_CAPTION,
                            DWM_CHROME_NO_REDIRECTION | DWM_CHROME_HAS_CAPTION,
                            DWM_CHROME_MAXIMIZED | DWM_CHROME_THEMED };

    InitWindow(&Normal, DWM_BACKDROP_TRANSIENT, DWM_BACKDROP_REGION_NONCLIENT);
    Normal.SurfaceId = 12;
    Normal.DxGlobalShare = 101;
    Normal.DxUpdateId = 9;
    Normal.CaptionState = DWM_CAPTION_STATE_VALID;
    Normal.BlurRectCount = 1;
    Normal.LayerFlags |= DWM_WINDOW_AERO_GLASS;
    Normal.BorderColor = DWM_COLOR_DEFAULT;
    Normal.ChromeFlags = DWM_CHROME_PEEK_ELIGIBLE;
    Window = Normal;
    DwmSettingsApplyWindow(&Settings, &Window);
    ok(!memcmp(&Normal, &Window, sizeof(Window)), "Peek applied when idle\n");
    Settings.Peeking = TRUE;
    for (i = 0; i < ARRAYSIZE(Cases); ++i)
    {
        Window = Normal;
        Window.ChromeFlags |= Cases[i];
        DwmSettingsApplyWindow(&Settings, &Window);
        ok_eq_int(Window.ChromeFlags, DWM_CHROME_HAS_BORDER | DWM_CHROME_PEEK);
        ok_eq_int(Window.BorderColor, RGB(240,249,255));
        ok_eq_int(Window.BackdropType, DWM_BACKDROP_NONE);
        ok_eq_int(Window.BlurRectCount, 0);
        ok_eq_int(Window.CaptionState, 0);
        ok(Window.LayerFlags & DWM_LWA_ALPHA, "Opaque occluder\n");
        ok(!(Window.LayerFlags & DWM_WINDOW_NC_SHADOW), "Shadow remained on screen\n");
        ok(Window.Alpha > 0 && Window.Alpha < 255, "Missing translucent border\n");
        ok(Window.DxGlobalShare == Normal.DxGlobalShare && Window.DxUpdateId == Normal.DxUpdateId &&
           Window.SurfaceId == Normal.SurfaceId && Window.BaseUpdateId == Normal.BaseUpdateId,
           "Peek changed publication IDs\n");
    }

    Window = Normal;
    Window.LayerFlags |= DWM_LWA_ALPHA;
    Window.Alpha = 0;
    DwmSettingsApplyWindow(&Settings, &Window);
    ok_eq_int(Window.Alpha, 0);
    Window = Normal;
    Window.LayerFlags |= DWM_LWA_ALPHA;
    Window.Alpha = 111;
    DwmSettingsApplyWindow(&Settings, &Window);
    ok(Window.Alpha > 0 && Window.Alpha < 111, "Lost existing transition alpha\n");

    Window = Normal;
    Window.ChromeFlags = DWM_CHROME_HAS_CAPTION;
    DwmSettingsApplyWindow(&Settings, &Window);
    ok_eq_int(Window.ChromeFlags, DWM_CHROME_HAS_CAPTION);
    ok_eq_int(Window.BackdropType, DWM_BACKDROP_TRANSIENT);
    Settings.Remote = TRUE;
    Window = Normal;
    DwmSettingsApplyWindow(&Settings, &Window);
    ok_eq_int(Window.ChromeFlags, Normal.ChromeFlags);
    ok(!Settings.Changed, "Peek invalidated button textures\n");
}

START_TEST(remote_materials)
{
    TestDesktopPeek();
    TestThemeInvalidation();
    TestBackdrop(FALSE, DWM_BACKDROP_MAIN, DWM_BACKDROP_REGION_WINDOW, DwmBackdropEffectMica);
    TestBackdrop(FALSE, DWM_BACKDROP_TABBED, DWM_BACKDROP_REGION_NONCLIENT, DwmBackdropEffectMicaAlt);
    TestBackdrop(FALSE, DWM_BACKDROP_TRANSIENT, DWM_BACKDROP_REGION_WINDOW, DwmBackdropEffectGaussianAcrylic);
    TestBackdrop(TRUE, DWM_BACKDROP_MAIN, DWM_BACKDROP_REGION_WINDOW, DwmBackdropEffectSolidFallback);
    TestBackdrop(TRUE, DWM_BACKDROP_TABBED, DWM_BACKDROP_REGION_NONCLIENT, DwmBackdropEffectSolidFallback);
    TestBackdrop(TRUE, DWM_BACKDROP_TRANSIENT, DWM_BACKDROP_REGION_WINDOW, DwmBackdropEffectSolidFallback);
    TestBackdrop(TRUE, DWM_BACKDROP_NONE, 0, DwmBackdropEffectNone);
    TestBlur(FALSE, TRUE);
    TestBlur(TRUE, FALSE);
    TestUpdate();
}
