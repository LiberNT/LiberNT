/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test that the compositor draws backdrop materials solid in a remote session
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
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
    SendMessageW(Window, DWM_SETTINGS_QUERY, 0, 0);
    ok(!Settings.Changed, "Query invalidated composition\n");
    SendMessageW(Window, WM_THEMECHANGED, 0, 0);
    ok(Settings.Changed, "Theme change did not invalidate composition\n");
    ok_eq_int(Settings.Effects, DWM_EFFECT_ALL);
    DestroyWindow(Window);
}

START_TEST(remote_materials)
{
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
