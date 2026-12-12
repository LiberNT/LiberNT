/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include "../../../../base/system/dwm/gpugeometry.h"
#include "../../../../base/system/dwm/gpublurdamage.h"
#include "../../../../base/system/dwm/gpuscenecache.h"

static DWM_GPU_SCENE_CACHE Cache;

START_TEST(scene_cache)
{
    DWM_GPU_SCENE_SPACE Space = {0, 0, 1280, 720, 10, {24, 12, 24, 32}};
    DWM_WIN Old = {0}, Current, Windows[2];
    RECT ShadowCapture = {0, 662, 1280, 720};
    RECT ClientCapture = {100, 100, 200, 200};
    RECT EdgeCapture = {100, 644, 200, 650};
    BOOL Same[2];

    Old.x = Old.y = 12;
    Old.cx = 808;
    Old.cy = 636;
    Old.SurfaceId = 1;
    Old.Generation = 1;
    Old.LayerFlags = DWM_WINDOW_NC_SHADOW;
    Old.Alpha = 255;
    Old.DxGlobalShare = 1;
    Old.DxGeneration = 1;
    Old.DxUpdateId = 10;
    Old.DxClientX = 4;
    Old.DxClientY = 32;
    Old.DxWidth = 800;
    Old.DxHeight = 600;
    Old.DxDrawWidth = 800;
    Old.DxDrawHeight = 600;
    Old.BaseUpdateId = 3;
    Current = Old;
    ++Current.DxUpdateId;

#define SAME(a, b) DwmGpuSceneWindowSameForCapture(&Current, &Old, NULL, 0, NULL, 0, &Space, a, b)
    ok(SAME(&ShadowCapture, &ShadowCapture), "Client update invalidated an unchanged shadow\n");
    ok(!SAME(&ClientCapture, &ShadowCapture), "Current capture reads changed client pixels\n");
    ok(!SAME(&ShadowCapture, &ClientCapture), "Previous capture reads changed client pixels\n");
    ok(!SAME(&EdgeCapture, &EdgeCapture), "Bilinear sampling guard was lost\n");

    Current.DxUpdateId += 5;
    ok(SAME(&ShadowCapture, &ShadowCapture), "Skipped client publications are safe outside the entire client\n");
    Current.DxGlobalShare = 2;
    ok(SAME(&ShadowCapture, &ShadowCapture), "A retained frame in another buffer changed the shadow\n");
    ok(!SAME(&ClientCapture, &ShadowCapture), "A retained frame in another buffer kept stale client pixels\n");
    Current = Old; ++Current.DxUpdateId; ++Current.DxGeneration;
    ok(SAME(&ShadowCapture, &ShadowCapture), "A new buffer generation changed the shadow\n");
    Current = Old; ++Current.DxUpdateId; ++Current.x;
    ok(!SAME(&ShadowCapture, &ShadowCapture), "Moving the shadow must invalidate\n");
    Current = Old; ++Current.DxUpdateId; Current.Alpha = 128;
    ok(!SAME(&ShadowCapture, &ShadowCapture), "Changing opacity must invalidate\n");
    Current = Old; ++Current.DxUpdateId; Current.AnimFlags = 1;
    ok(!SAME(&ShadowCapture, &ShadowCapture), "Animated geometry must invalidate\n");
    Current = Old; ++Current.DxUpdateId; Current.DxDrawWidth = 0;
    ok(!SAME(&ShadowCapture, &ShadowCapture), "Invalid client geometry must invalidate\n");
    Current = Old; Current.DxUpdateId = 0;
    ok(!SAME(&ShadowCapture, &ShadowCapture), "Removing the client publication must invalidate\n");

    Current = Old; ++Current.DxUpdateId;
    ++Current.BaseUpdateId;
    Current.BasePreviousUpdateId = Old.BaseUpdateId;
    SetRect((RECT *)&Current.BaseDirtyRect, 0, 0, 100, 10);
    ok(SAME(&ShadowCapture, &ShadowCapture), "Independent out-of-capture GDI and client updates\n");
    Current.BasePreviousUpdateId = 1;
    ok(!SAME(&ShadowCapture, &ShadowCapture), "Missing GDI damage history must invalidate\n");
    Current.BasePreviousUpdateId = Old.BaseUpdateId;
    SetRect((RECT *)&Current.BaseDirtyRect, 0, 610, 100, 636);
    ok(!SAME(&ClientCapture, &ClientCapture), "Client change cannot be hidden by unrelated GDI damage\n");

    ZeroMemory(Windows, sizeof(Windows));
    Windows[0] = Old;
    Windows[1].x = 0; Windows[1].y = 672;
    Windows[1].cx = 1280; Windows[1].cy = 48;
    Windows[1].SurfaceId = 2; Windows[1].Generation = 1;
    Windows[1].Alpha = 255;
    Windows[1].BlurFlags = DWM_BLUR_ENABLE | DWM_BLUR_REGION_ENTIRE_WINDOW;
    ZeroMemory(&Cache, sizeof(Cache));
    DwmGpuCacheScene(&Cache, Windows, 2, NULL, 0, &Space, TRUE, Same);
    Cache.Valid = TRUE;
    ++Windows[0].DxUpdateId;
    DwmGpuCacheScene(&Cache, Windows, 2, NULL, 0, &Space, FALSE, Same);
    ok(Same[1], "Taskbar blur should reuse its unchanged shadow backdrop\n");
    Windows[0].y += 30;
    DwmGpuCacheScene(&Cache, Windows, 2, NULL, 0, &Space, FALSE, Same);
    ok(!Same[1], "Moved client entering taskbar capture must invalidate\n");
    ++Windows[0].DxUpdateId;
    DwmGpuCacheScene(&Cache, Windows, 2, NULL, 0, &Space, FALSE, Same);
    ok(!Same[1], "Overlapping client updates must refresh taskbar blur\n");

    {
        DWM_BACKDROP_PLAN Plan;
        DWM_WIN BackdropWin = {0};
        RECT Damage;
        ULONG CaptureRadius = 0;

        BackdropWin.x = 100;
        BackdropWin.y = 100;
        BackdropWin.cx = 300;
        BackdropWin.cy = 200;
        BackdropWin.Alpha = 255;
        BackdropWin.LayerFlags = DWM_WINDOW_FRAME_ALPHA | DWM_WINDOW_ACTIVE;
        BackdropWin.BackdropType = DWM_BACKDROP_MAIN;
        BackdropWin.BackdropRegion = DWM_BACKDROP_REGION_WINDOW;

        DwmBackdropEvaluatePlan(&BackdropWin, 16, &Plan);
        ok_eq_int(Plan.Policy, DwmBackdropPolicyFullBlur);
        ok_eq_int(Plan.Source, DwmBackdropSourceWallpaper);
        ok_eq_int(Plan.Effect, DwmBackdropEffectMica);
        ok(!DwmBackdropPlanNeedsLowerSceneCapture(&BackdropWin, 16, &CaptureRadius),
           "Mica samples wallpaper and must not capture lower scene\n");

        SetRect(&Damage, 120, 120, 140, 140);
        DwmGpuDamageExpandBlur(&Damage, 1280, 720, &BackdropWin, 1, 0, 0, 16, NULL);
        ok(Damage.left == 120 && Damage.right == 140,
           "Mica expanded lower-scene blur damage\n");

        BackdropWin.LayerFlags &= ~DWM_WINDOW_ACTIVE;
        DwmBackdropEvaluatePlan(&BackdropWin, 16, &Plan);
        ok_eq_int(Plan.Policy, DwmBackdropPolicySolidFallback);
        ok_eq_int(Plan.Effect, DwmBackdropEffectSolidFallback);

        BackdropWin.LayerFlags |= DWM_WINDOW_ACTIVE;
        BackdropWin.BackdropType = DWM_BACKDROP_TRANSIENT;
        DwmBackdropEvaluatePlan(&BackdropWin, 16, &Plan);
        ok_eq_int(Plan.Policy, DwmBackdropPolicyFullBlur);
        ok_eq_int(Plan.Source, DwmBackdropSourceLowerScene);
        ok_eq_int(Plan.Effect, DwmBackdropEffectGaussianAcrylic);
        ok(DwmBackdropPlanNeedsLowerSceneCapture(&BackdropWin, 16, &CaptureRadius) &&
           CaptureRadius > 0,
           "Acrylic under FullBlur must capture lower scene\n");

        BackdropWin.BackdropColor = RGB(120, 122, 124);
        BackdropWin.BackdropColorization = RGB(108, 155, 201);
        ok_eq_int(DwmBackdropMaterialTint(&BackdropWin), BackdropWin.BackdropColor);
        BackdropWin.LayerFlags = DWM_WINDOW_AERO_GLASS;
        ok_eq_int(DwmBackdropSecondKey(&BackdropWin), BackdropWin.BackdropColorization);
        BackdropWin.BackdropRegion = DWM_BACKDROP_REGION_NONCLIENT;
        ok_eq_int(DwmBackdropMaterialTint(&BackdropWin), BackdropWin.BackdropColorization);
        ok_eq_int(DwmBackdropSecondKey(&BackdropWin), BackdropWin.BackdropColor);
        BackdropWin.BaseUpdateId = 1;
        BackdropWin.LayerFlags = DWM_WINDOW_AERO_GLASS;
        BackdropWin.CaptionColor = DWM_COLOR_DEFAULT;
        BackdropWin.BackdropRegion = DWM_BACKDROP_REGION_NONCLIENT;
        DwmBackdropEvaluatePlan(&BackdropWin, 16, &Plan);
        ok_eq_int(Plan.Mask, DwmBackdropMaskNonClient);
        ok_eq_int(Plan.Source, DwmBackdropSourceLowerScene);
        ok_eq_int(Plan.BlurRadius, 12);
        BackdropWin.LayerFlags |= DWM_WINDOW_ACTIVE;
        ok(DwmBackdropPlanNeedsLowerSceneCapture(&BackdropWin, 16, &CaptureRadius) &&
           CaptureRadius == DwmGpuMaterialBlurRadius(&BackdropWin),
           "Aero damage and filter radii must agree\n");
        BackdropWin.LayerFlags &= ~DWM_WINDOW_AERO_GLASS;
        DwmBackdropEvaluatePlan(&BackdropWin, 16, &Plan);
        ok_eq_int(Plan.Policy, DwmBackdropPolicyDisabled);
        BackdropWin.LayerFlags |= DWM_WINDOW_FRAME_ALPHA;
        BackdropWin.BlurFlags |= DWM_BLUR_DISABLE_FILTER;
        DwmBackdropEvaluatePlan(&BackdropWin, 16, &Plan);
        ok_eq_int(Plan.Policy, DwmBackdropPolicySolidFallback);
        ok_eq_int(Plan.Effect, DwmBackdropEffectSolidFallback);
        ok(!DwmBackdropPlanNeedsLowerSceneCapture(&BackdropWin, 16, &CaptureRadius),
           "Acrylic under SolidFallback policy must not capture lower scene\n");
    }

    {
        DWM_WIN Stack[3];
        RECT Wallpaper = {0, 0, 1280, 720};
        RECT Client = {340, 280, 540, 430};
        RECT Beside = {900, 500, 1000, 600};
        LONGLONG Hidden;

        ZeroMemory(Stack, sizeof(Stack));
        Stack[0].cx = 1280; Stack[0].cy = 720;
        Stack[1].x = 300; Stack[1].y = 250; Stack[1].cx = 500; Stack[1].cy = 300;
        Stack[2].x = 330; Stack[2].y = 250; Stack[2].cx = 220; Stack[2].cy = 190;
        for (ULONG Index = 0; Index < ARRAYSIZE(Stack); ++Index)
        {
            Stack[Index].SurfaceId = 3 + Index;
            Stack[Index].Generation = 1;
            Stack[Index].BaseUpdateId = 1;
            Stack[Index].Alpha = 255;
        }

        Hidden = DwmGpuOccluderHiddenArea(Stack, 0, &Space, &Wallpaper);
        ok(Hidden == 0, "The bottom window hides %I64d pixels of lower layers\n", Hidden);
        Hidden = DwmGpuOccluderHiddenArea(Stack, 2, &Space, &Client);
        ok(Hidden == 2 * 200 * 150, "A client over two layers hides %I64d pixels\n", Hidden);
        Hidden = DwmGpuOccluderHiddenArea(Stack, 2, &Space, &Beside);
        ok(Hidden == 100 * 100, "A rectangle over the wallpaper alone hides %I64d pixels\n", Hidden);
        Hidden = DwmGpuOccluderHiddenArea(Stack, 1, &Space, &Client);
        ok(Hidden == 200 * 150, "A rectangle over one layer hides %I64d pixels\n", Hidden);
    }
#undef SAME
}
