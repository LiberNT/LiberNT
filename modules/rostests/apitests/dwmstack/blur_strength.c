/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the compositor scales theme glass and material blurs by the user's blur strength
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include "../../../../base/system/dwm/settings.h"
#include "../../../../base/system/dwm/backdrop.h"

static VOID
InitWindow(DWM_WIN *Window, ULONG Glass)
{
    memset(Window, 0, sizeof(*Window));
    Window->BackdropType = DWM_BACKDROP_TRANSIENT;
    Window->BackdropRegion = DWM_BACKDROP_REGION_WINDOW;
    Window->BackdropOpacity = 200;
    Window->BackdropGlass = Glass;
    Window->CaptionColor = DWM_COLOR_DEFAULT;
    Window->cx = Window->cy = 100;
    Window->BaseUpdateId = 1;
    Window->LayerFlags = DWM_WINDOW_FRAME_ALPHA | DWM_WINDOW_ACTIVE;
}

static VOID
TestPlan(VOID)
{
    static const struct
    {
        ULONG_PTR Scale;
        ULONG Material;
        ULONG Glass;
    } Cases[] = {
        { 0, DWM_GPU_MATERIAL_BLUR_RADIUS, 24 },
        { DWM_BLUR_SCALE(0), 1, 1 },
        { DWM_BLUR_SCALE(50), DWM_GPU_MATERIAL_BLUR_RADIUS / 2, 12 },
        { DWM_BLUR_SCALE(100), DWM_GPU_MATERIAL_BLUR_RADIUS, 24 },
        { DWM_BLUR_SCALE(DWM_BLUR_SCALE_MAX), 2 * DWM_GPU_MATERIAL_BLUR_RADIUS, 48 },
        { DWM_BLUR_SCALE(DWM_BLUR_SCALE_MAX) + 1, DWM_GPU_MATERIAL_BLUR_RADIUS, 24 },
    };
    DWM_BACKDROP_PLAN Plan;
    DWM_WIN Window;
    UINT Index;

    for (Index = 0; Index < _countof(Cases); Index++)
    {
        DwmBackdropBlurScale = Cases[Index].Scale;
        InitWindow(&Window, 0);
        DwmBackdropEvaluatePlan(&Window, 16, &Plan);
        ok(Plan.Effect == DwmBackdropEffectGaussianAcrylic && Plan.BlurRadius == Cases[Index].Material &&
               Plan.Filter == Cases[Index].Material,
           "scale %lu: the material blurs with effect %u by %lu, filter 0x%lx, instead of %lu\n",
           (ULONG)Cases[Index].Scale, (unsigned)Plan.Effect, Plan.BlurRadius, Plan.Filter, Cases[Index].Material);
        InitWindow(&Window, DWM_BACKDROP_GLASS(24, 170));
        DwmBackdropEvaluatePlan(&Window, 16, &Plan);
        ok(Plan.Effect == DwmBackdropEffectGaussianAcrylic && Plan.BlurRadius == Cases[Index].Glass &&
               Plan.Filter == Cases[Index].Glass,
           "scale %lu: the theme glass blurs with effect %u by %lu, filter 0x%lx, instead of %lu\n",
           (ULONG)Cases[Index].Scale, (unsigned)Plan.Effect, Plan.BlurRadius, Plan.Filter, Cases[Index].Glass);
    }
    DwmBackdropBlurScale = DWM_BLUR_SCALE(DWM_BLUR_SCALE_MAX);
    InitWindow(&Window, DWM_BACKDROP_GLASS(48, 170));
    DwmBackdropEvaluatePlan(&Window, 16, &Plan);
    ok(Plan.BlurRadius == 64, "A doubled 48 pixel glass blurs by %lu instead of the filter's 64\n", Plan.BlurRadius);
    DwmBackdropBlurScale = 0;
}

static VOID
TestUpdate(VOID)
{
    DWM_SETTINGS Settings = { DWM_EFFECT_ALL, FALSE, NULL, FALSE };
    HWND Desktop = GetDesktopWindow();
    HANDLE Before = GetPropW(Desktop, DWM_PROP_BLUR_SCALE);

    ok(SetPropW(Desktop, DWM_PROP_BLUR_SCALE, (HANDLE)DWM_BLUR_SCALE(50)), "Setting the blur strength failed\n");
    DwmSettingsUpdateBlurScale(&Settings);
    ok(DwmBackdropBlurScale == DWM_BLUR_SCALE(50), "The compositor took %lu instead of %lu\n",
       (ULONG)DwmBackdropBlurScale, (ULONG)DWM_BLUR_SCALE(50));
    ok(Settings.Changed, "A new blur strength did not mark the settings changed\n");
    Settings.Changed = FALSE;
    DwmSettingsUpdateBlurScale(&Settings);
    ok(!Settings.Changed, "An unchanged blur strength marked the settings changed\n");
    RemovePropW(Desktop, DWM_PROP_BLUR_SCALE);
    DwmSettingsUpdateBlurScale(&Settings);
    ok(DwmBackdropBlurScale == 0 && Settings.Changed, "The theme's own blur came back as %lu, changed %ld\n",
       (ULONG)DwmBackdropBlurScale, Settings.Changed);
    if (Before)
        SetPropW(Desktop, DWM_PROP_BLUR_SCALE, Before);
    DwmBackdropBlurScale = 0;
}

START_TEST(blur_strength)
{
    TestPlan();
    TestUpdate();
}
