/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <apitest.h>
#include <windows.h>
#include <libernt/dwmframe.h>
#include "../../../../base/system/dwm/gpugeometry.h"
#include "../../../../base/system/dwm/gpublurdamage.h"
#include "../../../../base/system/dwm/gpuscenecache.h"

static DWM_GPU_SCENE_CACHE Cache;

static void
TestCapture(const DWM_WIN *Window, const RECTL *Regions, ULONG Filter, LONG Left, LONG Top, LONG Right, LONG Bottom,
            const char *Name)
{
    RECT Expected = {Left, Top, Right, Bottom}, Capture = {0};
    ULONG Found = 0;
    BOOL Servable = DwmGpuServableCapture(Window, Regions, 20, 0, 0, 1280, 720, &Found, &Capture);

    ok(Servable == (Filter != 0), "%s: servable %d\n", Name, Servable);
    if (!Servable || Filter == 0)
        return;
    ok(Found == Filter, "%s: filter %#lx, expected %#lx\n", Name, Found, Filter);
    ok(EqualRect(&Capture, &Expected), "%s: capture %ld,%ld,%ld,%ld\n", Name, Capture.left, Capture.top,
       Capture.right, Capture.bottom);
}

static void
TestServableCapture(void)
{
    RECTL Regions[] = {{0, 0, 10, 10}, {390, 50, 400, 60}};
    DWM_WIN Plain = {0}, Window;

    Plain.x = 100;
    Plain.y = 600;
    Plain.cx = 400;
    Plain.cy = 60;
    Plain.SurfaceId = Plain.Generation = Plain.BaseUpdateId = 1;
    Plain.Alpha = 255;
    Plain.CaptionColor = DWM_COLOR_DEFAULT;
    TestCapture(&Plain, NULL, 0, 0, 0, 0, 0, "No backdrop");

    Window = Plain;
    Window.BlurFlags = DWM_BLUR_ENABLE | DWM_BLUR_REGION_ENTIRE_WINDOW;
    TestCapture(&Window, NULL, 20, 80, 580, 520, 680, "Whole blur");
    Window.BlurFlags |= DWM_BLUR_BACKGROUND_EFFECT;
    TestCapture(&Window, NULL, DWM_BACKDROP_FILTER_KAWASE, 100, 600, 500, 660, "Background effect");
    Window.BlurFlags = DWM_BLUR_ENABLE;
    Window.BlurRectCount = ARRAYSIZE(Regions);
    TestCapture(&Window, Regions, 20, 80, 580, 520, 680, "Blur regions");
    Window.BlurRectCount = 1;
    TestCapture(&Window, Regions, 20, 80, 580, 130, 630, "One blur region");
    TestCapture(&Window, NULL, 0, 0, 0, 0, 0, "Missing blur regions");
    Window.x = 1300;
    TestCapture(&Window, Regions, 0, 0, 0, 0, 0, "Blur off the screen");

    Window = Plain;
    Window.BackdropType = DWM_BACKDROP_TRANSIENT;
    Window.BackdropRegion = DWM_BACKDROP_REGION_WINDOW;
    Window.BackdropGlass = DWM_BACKDROP_GLASS(12, 150);
    TestCapture(&Window, NULL, 12, 88, 588, 512, 672, "Theme glass");
    Window.BlurFlags = DWM_BLUR_INSIDE_WINDOW;
    TestCapture(&Window, NULL, 12 | DWM_BACKDROP_FILTER_MIRROR, 100, 600, 500, 660, "Theme glass clipped to its window");
    Window.BlurFlags |= DWM_BLUR_ENABLE | DWM_BLUR_REGION_ENTIRE_WINDOW;
    TestCapture(&Window, NULL, 12 | DWM_BACKDROP_FILTER_MIRROR, 100, 600, 500, 660, "Theme glass with a blur");
    Window.AnimFlags = DWM_ANIM_MAXIMIZE;
    TestCapture(&Window, NULL, 0, 0, 0, 0, 0, "Animated glass");
    Window.AnimFlags = 0;
    Window.DCompTargetFlags = 1;
    TestCapture(&Window, NULL, 0, 0, 0, 0, 0, "Glass under a visual tree");
}

static void
TestStripChanges(const DWM_WIN *Lower, const DWM_GPU_SCENE_SPACE *Space)
{
    DWM_WIN Windows[2] = {*Lower};
    ULONG Changes[2], Count, Index;
    RECT Strips[4];

    Windows[1].x = 200;
    Windows[1].y = 150;
    Windows[1].cx = 500;
    Windows[1].cy = 400;
    Windows[1].ClientX = 8;
    Windows[1].ClientY = 32;
    Windows[1].ClientWidth = 484;
    Windows[1].ClientHeight = 360;
    Windows[1].SurfaceId = 2;
    Windows[1].Generation = 1;
    Windows[1].BaseUpdateId = 1;
    Windows[1].Alpha = 255;
    Windows[1].LayerFlags = DWM_WINDOW_FRAME_ALPHA;
    Windows[1].BackdropType = DWM_BACKDROP_TRANSIENT;
    Windows[1].BackdropRegion = DWM_BACKDROP_REGION_NONCLIENT;
    Windows[1].CaptionColor = DWM_COLOR_DEFAULT;
    Count = DwmGpuFrameBlurInterests(&Windows[1], Space->BlurRadius, 0, 0, Space->Width, Space->Height, Strips);
    ok(Count == 4, "The frame has %lu strips\n", Count);
    for (Index = 0; Index <= Count; ++Index)
    {
        const LONG X = Index < Count ? (Strips[Index].left + Strips[Index].right) / 2 : 450;
        const LONG Y = Index < Count ? (Strips[Index].top + Strips[Index].bottom) / 2 : 350;
        const ULONG Expected = Index < Count ? 1u << Index : 0;
        RECT *Dirty = (RECT *)&Windows[0].DxDirty.Rects[0];

        Windows[0] = *Lower;
        ZeroMemory(&Cache, sizeof(Cache));
        DwmGpuCacheScene(&Cache, Windows, 2, NULL, 0, Space, TRUE, Changes);
        ok(Changes[1] == DWM_GPU_LOWER_UNKNOWN, "The first scene reports the changes %#lx\n", Changes[1]);
        Cache.Valid = TRUE;
        Windows[0].DxPreviousUpdateId = Windows[0].DxUpdateId++;
        Windows[0].DxDirty.Count = 1;
        SetRect(Dirty, X, Y, X + 4, Y + 4);
        OffsetRect(Dirty, -Lower->x - Lower->DxClientX, -Lower->y - Lower->DxClientY);
        DwmGpuCacheScene(&Cache, Windows, 2, NULL, 0, Space, FALSE, Changes);
        ok(Changes[1] == Expected, "A change at %ld,%ld reports the strips %#lx\n", X, Y, Changes[1]);
    }
}

/* The upper glass shows the lower one, which blurs what lies out of the reach of the upper one. */
static void
TestStackedChanges(const DWM_WIN *Lower, const DWM_GPU_SCENE_SPACE *Space)
{
    static const struct { LONG Offset; BOOL Stacked, Changed; } Cases[] =
    {
        {-2, FALSE, FALSE}, {-2, TRUE, TRUE}, {2, FALSE, TRUE}, {2, TRUE, TRUE}, {-60, TRUE, FALSE},
    };
    DWM_WIN Windows[3] = {*Lower}, Glass = {0};
    ULONG Changes[3], Count, Index;
    RECT Strips[4];

    Glass.x = 200;
    Glass.y = 150;
    Glass.cx = 500;
    Glass.cy = 400;
    Glass.ClientX = 8;
    Glass.ClientY = 32;
    Glass.ClientWidth = 484;
    Glass.ClientHeight = 360;
    Glass.SurfaceId = 3;
    Glass.Generation = 1;
    Glass.BaseUpdateId = 1;
    Glass.Alpha = 255;
    Glass.LayerFlags = DWM_WINDOW_FRAME_ALPHA;
    Glass.BackdropType = DWM_BACKDROP_TRANSIENT;
    Glass.BackdropRegion = DWM_BACKDROP_REGION_NONCLIENT;
    Glass.CaptionColor = DWM_COLOR_DEFAULT;
    Count = DwmGpuFrameBlurInterests(&Glass, Space->BlurRadius, 0, 0, Space->Width, Space->Height, Strips);
    ok(Count == 4, "The frame has %lu strips\n", Count);
    if (Count != 4)
        return;
    for (Index = 0; Index < ARRAYSIZE(Cases); ++Index)
    {
        const ULONG Top = Cases[Index].Stacked ? 2 : 1;
        const LONG X = Strips[2].left + Cases[Index].Offset, Y = 350;
        RECT *Dirty = (RECT *)&Windows[0].DxDirty.Rects[0];

        Windows[0] = *Lower;
        Windows[1] = Glass;
        Windows[1].SurfaceId = 2;
        Windows[1].x -= 24;
        Windows[Top] = Glass;
        ZeroMemory(&Cache, sizeof(Cache));
        DwmGpuCacheScene(&Cache, Windows, Top + 1, NULL, 0, Space, TRUE, Changes);
        Cache.Valid = TRUE;
        Windows[0].DxPreviousUpdateId = Windows[0].DxUpdateId++;
        Windows[0].DxDirty.Count = 1;
        SetRect(Dirty, X, Y, X + 1, Y + 4);
        OffsetRect(Dirty, -Lower->x - Lower->DxClientX, -Lower->y - Lower->DxClientY);
        DwmGpuCacheScene(&Cache, Windows, Top + 1, NULL, 0, Space, FALSE, Changes);
        ok(((Changes[Top] >> 2) & 1) == (ULONG)Cases[Index].Changed && Changes[Top] != DWM_GPU_LOWER_UNKNOWN,
           "A change %ld pixels from the reach of the %s glass reports the strips %#lx\n", Cases[Index].Offset,
           Cases[Index].Stacked ? "stacked" : "single", Changes[Top]);
    }
}

START_TEST(scene_cache)
{
    DWM_GPU_SCENE_SPACE Space = {0, 0, 1280, 720, 10, {24, 12, 24, 32}};
    DWM_WIN Old = {0}, Current, Windows[2];
    RECT ShadowCapture = {0, 662, 1280, 720};
    RECT ClientCapture = {100, 100, 200, 200};
    RECT EdgeCapture = {100, 644, 200, 650};
    ULONG Changes[2];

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

    /* The client starts at 16,44 on the screen. */
    Current = Old; Current.DxUpdateId += 3;
    Current.DxPreviousUpdateId = Old.DxUpdateId;
    Current.DxDirty.Count = 2;
    SetRect((RECT *)&Current.DxDirty.Rects[0], 0, 0, 20, 20);
    SetRect((RECT *)&Current.DxDirty.Rects[1], 700, 500, 720, 520);
    ok(SAME(&ClientCapture, &ClientCapture), "Client changes on both sides of the capture invalidated it\n");
    SetRect((RECT *)&Current.DxDirty.Rects[1], 100, 100, 101, 101);
    ok(!SAME(&ClientCapture, &ShadowCapture), "The second change is inside the current capture\n");
    ok(!SAME(&ShadowCapture, &ClientCapture), "The second change is inside the previous capture\n");
    SetRect((RECT *)&Current.DxDirty.Rects[1], 184, 100, 190, 110);
    ok(!SAME(&ClientCapture, &ClientCapture), "The sampling guard of a change was lost\n");
    SetRect((RECT *)&Current.DxDirty.Rects[1], 185, 100, 190, 110);
    ok(SAME(&ClientCapture, &ClientCapture), "A change two pixels from the capture invalidated it\n");
    Current.DxPreviousUpdateId = Old.DxUpdateId - 1;
    ok(SAME(&ClientCapture, &ClientCapture), "Changes since an earlier frame also hold those since the last\n");
    Current.DxPreviousUpdateId = Old.DxUpdateId + 1;
    ok(!SAME(&ClientCapture, &ClientCapture), "Changes since a later frame miss some\n");
    Current.DxPreviousUpdateId = 0;
    ok(!SAME(&ClientCapture, &ClientCapture), "Unknown client changes kept the capture\n");
    Current = Old;
    Current.DxPreviousUpdateId = Old.DxUpdateId;
    Current.DxDirty.Count = 1;
    ok(SAME(&ClientCapture, &ClientCapture), "The history of an unchanged frame invalidated the capture\n");

    TestStripChanges(&Old, &Space);
    TestStackedChanges(&Old, &Space);

    ZeroMemory(Windows, sizeof(Windows));
    Windows[0] = Old;
    Windows[1].x = 0; Windows[1].y = 672;
    Windows[1].cx = 1280; Windows[1].cy = 48;
    Windows[1].SurfaceId = 2; Windows[1].Generation = 1;
    Windows[1].Alpha = 255;
    Windows[1].BlurFlags = DWM_BLUR_ENABLE | DWM_BLUR_REGION_ENTIRE_WINDOW;
    ZeroMemory(&Cache, sizeof(Cache));
    DwmGpuCacheScene(&Cache, Windows, 2, NULL, 0, &Space, TRUE, Changes);
    Cache.Valid = TRUE;
    ++Windows[0].DxUpdateId;
    DwmGpuCacheScene(&Cache, Windows, 2, NULL, 0, &Space, FALSE, Changes);
    ok(Changes[1] == 0, "Taskbar blur should reuse its unchanged shadow backdrop\n");
    Windows[0].y += 30;
    DwmGpuCacheScene(&Cache, Windows, 2, NULL, 0, &Space, FALSE, Changes);
    ok(Changes[1] == DWM_GPU_LOWER_UNKNOWN, "Moved client entering taskbar capture must invalidate\n");
    ++Windows[0].DxUpdateId;
    DwmGpuCacheScene(&Cache, Windows, 2, NULL, 0, &Space, FALSE, Changes);
    ok(Changes[1] == DWM_GPU_LOWER_UNKNOWN, "Overlapping client updates must refresh taskbar blur\n");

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
    TestServableCapture();
}
