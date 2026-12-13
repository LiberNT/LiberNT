/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     User-mode compositor: pulls frame metadata from win32k, maps
 *              the per-window section surfaces read-only and composes them
 *              into the primary. See sdk/include/libernt/dwmframe.h.
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <libernt/dwmcore.h>
#include <libernt/dwmframe.h>
#include <libernt/ntdcomp.h>

#include "dxsurface.h"
#include "framebuttons.h"
#include "gpucomp.h"
#include "visualtree.h"
#include "windowshape.h"
#include "gpupointer.h"
#include "gpuretry.h"
#include "material.h"
#include "blurfinish.h"
#include "kawase.h"
#include "animation.h"
#include "presenttrace.h"
#include "settings.h"

DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine);
static void DwmLog(const char *s) { OutputDebugStringA(s); }

static BOOL g_frameStats;
static ULONGLONG g_statBlurDownTicks, g_statBlurFilterTicks, g_statBlurUpTicks;
static void DwmStatCounter(LARGE_INTEGER *Counter);

static LONG g_originX, g_originY;
static LONG g_W, g_H;

typedef struct _DWM_SURFACE
{
    ULONG  Id;
    ULONG  Generation;
    HANDLE hSection;
    BYTE  *View;
    ULONG  LastSeenFrame;
    BOOL   Used;
    ULONG  ReplacedBy;
    BOOL   Pinned;
    DWM_WIN Window;
} DWM_SURFACE;
#define DWM_VIEW_CACHE_SIZE (DWM_MAX_WINDOWS * 2)
static DWM_SURFACE g_views[DWM_VIEW_CACHE_SIZE];
static ULONG g_frameSeq;

static BOOL
DwmWindowHasBase(const DWM_WIN *Window)
{
    return Window->Generation != 0 && Window->BaseUpdateId != 0;
}

static void
DwmDropView(DWM_SURFACE *v)
{
    if (v->View)     UnmapViewOfFile(v->View);
    if (v->hSection) CloseHandle(v->hSection);
    RtlZeroMemory(v, sizeof(*v));
}

static const BYTE *
DwmGetSurfaceView(const DWM_WIN *w)
{
    DWM_SURFACE *slot = NULL;
    DWM_SURFACE *sameIdOldest = NULL;
    DWM_SURFACE *replaced = NULL;
    DWM_OPEN_SURFACE req;
    ULONG i;

    if (!DwmWindowHasBase(w))
        return NULL;
    if (w->BaseGlobalShare != 0)
        return DwmDxGetRedirectionSnapshot(w);

    for (i = 0; i < DWM_VIEW_CACHE_SIZE; i++)
    {
        if (g_views[i].Used && g_views[i].Id == w->SurfaceId &&
            g_views[i].Generation == w->Generation)
        {
            slot = &g_views[i];
            break;
        }
        if (g_views[i].Used && g_views[i].Id == w->SurfaceId &&
            (replaced == NULL || g_views[i].LastSeenFrame > replaced->LastSeenFrame))
            replaced = &g_views[i];
        if (!g_views[i].Used && slot == NULL)
            slot = &g_views[i];
        else if (g_views[i].Used && g_views[i].Id == w->SurfaceId && !g_views[i].Pinned &&
                 (sameIdOldest == NULL ||
                  g_views[i].LastSeenFrame < sameIdOldest->LastSeenFrame))
            sameIdOldest = &g_views[i];
    }
    if (slot != NULL && slot->Used)
    {
        slot->LastSeenFrame = g_frameSeq;
        slot->Window = *w;
        return slot->View;
    }

    if (slot == NULL)
        slot = sameIdOldest;
    if (slot == NULL)
        return NULL;
    if (replaced == slot)
        replaced = NULL;
    if (slot->Used)
        DwmDropView(slot);

    req.SurfaceId = w->SurfaceId;
    req.Generation = w->Generation;
    req.hSection = NULL;
    if ((LONG)NtUserCallOneParam((DWORD_PTR)&req, DWM_ROUTINE_OPENSURFACE) < 0 ||
        req.hSection == NULL)
        return NULL;

    slot->View = (BYTE *)MapViewOfFile(req.hSection, FILE_MAP_READ, 0, 0, 0);
    if (slot->View == NULL)
    {
        CloseHandle(req.hSection);
        return NULL;
    }
    slot->hSection = req.hSection;
    slot->Id = w->SurfaceId;
    slot->Generation = w->Generation;
    slot->LastSeenFrame = g_frameSeq;
    slot->Used = TRUE;
    slot->Window = *w;
    if (replaced != NULL && w->AnimFlags == DWM_ANIM_MAXIMIZE && w->Generation != 0)
        replaced->ReplacedBy = w->Generation;
    return slot->View;
}

static void
DwmApplyResizeBorders(PDWM_WIN Window, PRECTL BlurRects, ULONG BlurRectTotal)
{
    LONG Left = Window->ResizeBorderLeft, Right = Window->ResizeBorderRight;
    LONG Bottom = Window->ResizeBorderBottom, Top = Window->ResizeBorderTop;
    ULONG Button;

    if (Window->ChromeFlags & DWM_CHROME_KEEP_RESIZE_BORDERS)
    {
        Left = Right = Bottom = Top = 0;
    }
    Window->ResizeBorderLeft = Window->ResizeBorderRight = Window->ResizeBorderBottom = Window->ResizeBorderTop = 0;
    Window->SourceX = Window->SourceY = 0;
    if (Left < 0 || Right < 0 || Bottom < 0 || Top < 0 || (Left == 0 && Right == 0 && Bottom == 0 && Top == 0) ||
        Window->cx <= Left + Right || Window->cy <= Top + Bottom)
        return;
    if (Window->AnimFlags != 0)
    {
        LONG AnimLeft = (LONG)((LONGLONG)Left * Window->AnimCx / Window->cx);
        LONG AnimRight = (LONG)((LONGLONG)Right * Window->AnimCx / Window->cx);
        LONG AnimTop = (LONG)((LONGLONG)Top * Window->AnimCy / Window->cy);

        Window->AnimX += AnimLeft;
        Window->AnimY += AnimTop;
        Window->AnimCx -= AnimLeft + AnimRight;
        Window->AnimCy -= AnimTop + (LONG)((LONGLONG)Bottom * Window->AnimCy / Window->cy);
    }
    Window->x += Left;
    Window->y += Top;
    Window->cx -= Left + Right;
    Window->cy -= Top + Bottom;
    Window->SourceX = Left;
    Window->SourceY = Top;
    Window->ClientX -= Left;
    Window->ClientY -= Top;
    Window->DxClientX -= Left;
    Window->DxClientY -= Top;
    Window->DxClip.left -= Left;
    Window->DxClip.right -= Left;
    Window->DxClip.top -= Top;
    Window->DxClip.bottom -= Top;
    for (Button = 0; Button < DWM_CAPTION_BUTTONS; ++Button)
    {
        Window->CaptionButtons[Button].left -= Left;
        Window->CaptionButtons[Button].right -= Left;
        Window->CaptionButtons[Button].top -= Top;
        Window->CaptionButtons[Button].bottom -= Top;
    }
    if (Window->BlurRectBase <= BlurRectTotal && Window->BlurRectCount <= BlurRectTotal - Window->BlurRectBase)
    {
        ULONG Index;

        for (Index = 0; Index < Window->BlurRectCount; ++Index)
        {
            BlurRects[Window->BlurRectBase + Index].left -= Left;
            BlurRects[Window->BlurRectBase + Index].right -= Left;
            BlurRects[Window->BlurRectBase + Index].top -= Top;
            BlurRects[Window->BlurRectBase + Index].bottom -= Top;
        }
    }
}

static void
DwmSweepViews(void)
{
    ULONG i;
    for (i = 0; i < DWM_VIEW_CACHE_SIZE; i++)
    {
        if (g_views[i].Used && !g_views[i].Pinned && (g_frameSeq - g_views[i].LastSeenFrame) > 256)
            DwmDropView(&g_views[i]);
    }
}

/* A window that closed keeps its last frame on screen for the theme's close transition */
typedef struct _DWM_GHOST
{
    DWM_WIN Window;
    DWM_SURFACE *View;
    ULONG Start;
    ULONG Duration;
    ULONG Scale;
    ULONG Curve;
    ULONG AboveId;
    ULONG AboveGeneration;
} DWM_GHOST;

static DWM_GHOST g_ghosts[DWM_MAX_CLOSED_WINDOWS];
static ULONG g_stackId[DWM_MAX_WINDOWS];
static ULONG g_stackGeneration[DWM_MAX_WINDOWS];
static ULONG g_stackCount;

static VOID
DwmRememberStack(const DWM_WIN *Windows, ULONG Count)
{
    ULONG Index;

    g_stackCount = min(Count, (ULONG)DWM_MAX_WINDOWS);
    for (Index = 0; Index < g_stackCount; ++Index)
    {
        g_stackId[Index] = Windows[Index].SurfaceId;
        g_stackGeneration[Index] = Windows[Index].Generation;
    }
}

static double
DwmCurveAt(double Progress, ULONG Curve)
{
    double X1 = ((Curve >> 24) & 0xFFu) / 255.0, Y1 = ((Curve >> 16) & 0xFFu) / 255.0;
    double X2 = ((Curve >> 8) & 0xFFu) / 255.0, Y2 = (Curve & 0xFFu) / 255.0;
    double Low = 0.0, High = 1.0, T = Progress;
    int Step;

    if (Curve == 0)
        return Progress * Progress * (3.0 - 2.0 * Progress);
    for (Step = 0; Step < 40; ++Step)
    {
        T = (Low + High) / 2.0;
        if (3.0 * (1.0 - T) * (1.0 - T) * T * X1 + 3.0 * (1.0 - T) * T * T * X2 + T * T * T < Progress)
            Low = T;
        else
            High = T;
    }
    return 3.0 * (1.0 - T) * (1.0 - T) * T * Y1 + 3.0 * (1.0 - T) * T * T * Y2 + T * T * T;
}

static void
DwmGhostIntake(const DWM_FRAME_HEADER *Header)
{
    ULONG Index, View, Slot;

    for (Index = 0; Index < Header->ClosedCount && Index < DWM_MAX_CLOSED_WINDOWS; ++Index)
    {
        const DWM_CLOSED_WINDOW *Closed = &Header->Closed[Index];
        DWM_SURFACE *Found = NULL;

        for (View = 0; View < DWM_VIEW_CACHE_SIZE && Found == NULL; ++View)
        {
            if (g_views[View].Used && g_views[View].View != NULL && g_views[View].Id == Closed->SurfaceId &&
                g_views[View].Generation == Closed->Generation)
                Found = &g_views[View];
        }
        /* FIXME: the Direct3D compositor and GPU-backed windows play no close transition */
        if (Found == NULL || Found->Pinned || Found->Window.BaseGlobalShare != 0 || Found->Window.DxGlobalShare != 0 ||
            DwmGpuComposeIsActive())
            continue;
        for (Slot = 0; Slot < ARRAYSIZE(g_ghosts) && g_ghosts[Slot].View != NULL; ++Slot)
            ;
        if (Slot == ARRAYSIZE(g_ghosts))
            return;
        g_ghosts[Slot].Window = Found->Window;
        g_ghosts[Slot].View = Found;
        g_ghosts[Slot].Start = GetTickCount();
        g_ghosts[Slot].Duration = ((Closed->Transition >> 10) & 0xFFu) * DWM_TRANSITION_UNIT_MS;
        g_ghosts[Slot].Scale = Closed->Transition & 0x3FFu;
        g_ghosts[Slot].Curve = Closed->Curve;
        g_ghosts[Slot].AboveId = g_ghosts[Slot].AboveGeneration = 0;
        for (View = 0; View < g_stackCount; ++View)
        {
            if (g_stackId[View] == Closed->SurfaceId && g_stackGeneration[View] == Closed->Generation)
            {
                if (View + 1 < g_stackCount)
                {
                    g_ghosts[Slot].AboveId = g_stackId[View + 1];
                    g_ghosts[Slot].AboveGeneration = g_stackGeneration[View + 1];
                }
                break;
            }
        }
        Found->Pinned = TRUE;
    }
}

static BOOL
DwmGhostFrame(PDWM_WIN Windows, ULONG *Count, ULONG Driven)
{
    BOOL Shown = FALSE;
    ULONG Slot;

    for (Slot = 0; Slot < ARRAYSIZE(g_ghosts); ++Slot)
    {
        DWM_GHOST *Ghost = &g_ghosts[Slot];
        DWM_WIN Window;
        double Progress, Eased, Scale;
        LONG Width, Height;

        if (Ghost->View == NULL)
            continue;
        Shown = TRUE;
        if (Driven >= 1 && Driven <= 1001)
            Progress = (Driven - 1) / 1000.0;
        else
            Progress = Ghost->Duration != 0 ? (GetTickCount() - Ghost->Start) / (double)Ghost->Duration : 1.0;
        if (Progress >= 1.0 || *Count >= DWM_MAX_WINDOWS)
        {
            Ghost->View->Pinned = FALSE;
            Ghost->View = NULL;
            continue;
        }
        Eased = DwmCurveAt(Progress, Ghost->Curve);
        Scale = 1.0 - (1.0 - Ghost->Scale / 1000.0) * Eased;
        Window = Ghost->Window;
        Width = (LONG)(Window.cx * Scale + 0.5);
        Height = (LONG)(Window.cy * Scale + 0.5);
        Window.AnimFlags = DWM_ANIM_MOVE;
        Window.AnimX = Window.x + (Window.cx - Width) / 2;
        Window.AnimY = Window.y + (Window.cy - Height) / 2;
        Window.AnimCx = Width;
        Window.AnimCy = Height;
        Window.Alpha = (ULONG)(((Window.LayerFlags & DWM_LWA_ALPHA) ? Window.Alpha : 255u) * (1.0 - Eased) + 0.5);
        Window.LayerFlags |= DWM_LWA_ALPHA;
        Window.Damaged = 1;
        Window.BlurFlags = 0;
        Window.BlurRectBase = Window.BlurRectCount = 0;
        Window.ShapeRectBase = Window.ShapeRectCount = 0;
        Window.LayerFlags &= ~DWM_WINDOW_SHAPED;
        {
            ULONG Position = *Count, Index;

            if (Ghost->AboveId != 0)
            {
                for (Index = 0; Index < *Count; ++Index)
                {
                    if (Windows[Index].SurfaceId == Ghost->AboveId && Windows[Index].Generation == Ghost->AboveGeneration)
                    {
                        Position = Index;
                        break;
                    }
                }
            }
            RtlMoveMemory(&Windows[Position + 1], &Windows[Position], (*Count - Position) * sizeof(DWM_WIN));
            Windows[Position] = Window;
            (*Count)++;
        }
    }
    return Shown;
}

#define DWM_SHADOW_WIDE_EXTENT_96       24
#define DWM_SHADOW_TOP_MARGIN_96        12
#define DWM_SHADOW_BOTTOM_MARGIN_96     32
#define DWM_SHADOW_ACTIVE_OFFSET_NUMERATOR_96   32
#define DWM_SHADOW_INACTIVE_OFFSET_NUMERATOR_96 18
#define DWM_SHADOW_OFFSET_DENOMINATOR_96        3
#define DWM_SHADOW_ACTIVE_WIDE_OPACITY  420
#define DWM_SHADOW_ACTIVE_TIGHT_OPACITY 330
#define DWM_SHADOW_INACTIVE_WIDE_OPACITY 260
#define DWM_SHADOW_INACTIVE_TIGHT_OPACITY 150
#define DWM_SHADOW_WEIGHT_SCALE         1048576.0

typedef struct _DWM_SHADOW_KERNEL
{
    LONG Support;
    ULONGLONG Total;
    ULONGLONG *Prefix;
} DWM_SHADOW_KERNEL;

typedef struct _DWM_SHADOW_STYLE
{
    DWM_SHADOW_KERNEL Kernel;
    double Sigma;
    LONG Offset;
    ULONG Opacity;
} DWM_SHADOW_STYLE;

static LONG g_shadowDpi;
static LONG g_shadowMarginLeft;
static LONG g_shadowMarginTop;
static LONG g_shadowMarginRight;
static LONG g_shadowMarginBottom;
static DWM_SHADOW_STYLE g_shadowStyle[2][2];
static DWM_SHADOW_LAYER g_shadowParams[4];
static BOOL g_shadowTheme;
static ULONG *g_shadowCoverWide;
static ULONG *g_shadowCoverTight;
static LONG g_shadowCoverWidth;

static BOOL
DwmEnsureShadowCoverage(LONG Width)
{
    ULONG *Wide, *Tight;
    SIZE_T Bytes;

    if (Width <= 0 || (SIZE_T)Width > (SIZE_T)-1 / sizeof(ULONG))
        return FALSE;
    if (g_shadowCoverWide != NULL && g_shadowCoverTight != NULL &&
        g_shadowCoverWidth == Width)
        return TRUE;

    Bytes = (SIZE_T)Width * sizeof(ULONG);
    Wide = VirtualAlloc(NULL, Bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (Wide == NULL)
        return FALSE;
    Tight = VirtualAlloc(NULL, Bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (Tight == NULL)
    {
        VirtualFree(Wide, 0, MEM_RELEASE);
        return FALSE;
    }

    if (g_shadowCoverWide != NULL)
        VirtualFree(g_shadowCoverWide, 0, MEM_RELEASE);
    if (g_shadowCoverTight != NULL)
        VirtualFree(g_shadowCoverTight, 0, MEM_RELEASE);
    g_shadowCoverWide = Wide;
    g_shadowCoverTight = Tight;
    g_shadowCoverWidth = Width;
    return TRUE;
}

static void
DwmShadowFreeKernel(DWM_SHADOW_KERNEL *Kernel)
{
    if (Kernel->Prefix != NULL)
        VirtualFree(Kernel->Prefix, 0, MEM_RELEASE);
    RtlZeroMemory(Kernel, sizeof(*Kernel));
}

static BOOL
DwmShadowBuildKernel(DWM_SHADOW_KERNEL *Kernel, LONG Support, double Sigma)
{
    SIZE_T Count, Bytes;
    LONG Distance;

    RtlZeroMemory(Kernel, sizeof(*Kernel));
    if (Support <= 0 || Support > 4096 || Sigma <= 0.0)
        return FALSE;

    Count = (SIZE_T)Support * 2 + 1;
    if (Count > (((SIZE_T)-1) / sizeof(*Kernel->Prefix)) - 1)
        return FALSE;
    Bytes = (Count + 1) * sizeof(*Kernel->Prefix);
    Kernel->Prefix = (ULONGLONG *)VirtualAlloc(NULL, Bytes,
                                               MEM_COMMIT | MEM_RESERVE,
                                               PAGE_READWRITE);
    if (Kernel->Prefix == NULL)
        return FALSE;

    Kernel->Support = Support;
    Kernel->Prefix[0] = 0;
    for (Distance = -Support; Distance <= Support; ++Distance)
    {
        double Position = (double)Distance / Sigma;
        ULONGLONG Weight = (ULONGLONG)(exp(-0.5 * Position * Position) *
                                          DWM_SHADOW_WEIGHT_SCALE + 0.5);
        SIZE_T Index = (SIZE_T)(Distance + Support);

        Kernel->Prefix[Index + 1] = Kernel->Prefix[Index] + Weight;
    }
    Kernel->Total = Kernel->Prefix[Count];
    if (Kernel->Total == 0)
    {
        DwmShadowFreeKernel(Kernel);
        return FALSE;
    }
    return TRUE;
}

static VOID
DwmShadowFreeStyles(DWM_SHADOW_STYLE Style[2][2])
{
    ULONG Active, Layer;

    for (Active = 0; Active < 2; ++Active)
    {
        for (Layer = 0; Layer < 2; ++Layer)
            DwmShadowFreeKernel(&Style[Active][Layer].Kernel);
    }
}

static BOOL
DwmShadowInit(HDC hdcScreen)
{
    static const ULONG SystemOpacity[2][2] = {
        { DWM_SHADOW_INACTIVE_WIDE_OPACITY, DWM_SHADOW_INACTIVE_TIGHT_OPACITY },
        { DWM_SHADOW_ACTIVE_WIDE_OPACITY, DWM_SHADOW_ACTIVE_TIGHT_OPACITY } };
    static const LONG SystemOffset[2] = { DWM_SHADOW_INACTIVE_OFFSET_NUMERATOR_96, DWM_SHADOW_ACTIVE_OFFSET_NUMERATOR_96 };
    LONG dpi = GetDeviceCaps(hdcScreen, LOGPIXELSX);
    LONG Support[2][2], Left = 0, Top = 0, Bottom = 0;
    DWM_SHADOW_STYLE Style[2][2];
    ULONG Active, Layer;

    if (dpi <= 0)
        dpi = 96;
    if (g_shadowStyle[0][0].Kernel.Prefix != NULL && g_shadowDpi == dpi)
        return TRUE;

    RtlZeroMemory(Style, sizeof(Style));
    if (!g_shadowTheme)
    {
        LONG wideExtent = MulDiv(DWM_SHADOW_WIDE_EXTENT_96, dpi, 96);
        LONG support = MulDiv(DWM_SHADOW_BOTTOM_MARGIN_96, dpi, 96);

        if (wideExtent < 3)
            wideExtent = 3;
        if (support < wideExtent)
            support = wideExtent;
        for (Active = 0; Active < 2; ++Active)
        {
            for (Layer = 0; Layer < 2; ++Layer)
            {
                Style[Active][Layer].Sigma = Layer == 0 ? (double)wideExtent / 3.0 :
                                             (double)wideExtent * (Active ? 2.0 : 1.0) / 9.0;
                Style[Active][Layer].Offset = MulDiv(SystemOffset[Active], dpi, 96 * DWM_SHADOW_OFFSET_DENOMINATOR_96);
                Style[Active][Layer].Opacity = SystemOpacity[Active][Layer];
                Support[Active][Layer] = support;
            }
        }
        Left = wideExtent;
        Top = MulDiv(DWM_SHADOW_TOP_MARGIN_96, dpi, 96);
        Bottom = support;
    }
    else
    {
        for (Active = 0; Active < 2; ++Active)
        {
            for (Layer = 0; Layer < 2; ++Layer)
            {
                const DWM_SHADOW_LAYER *Params = &g_shadowParams[(Active ? 0 : 2) + Layer];

                /* CSS draws a box-shadow blur radius as a Gaussian of half that deviation */
                Style[Active][Layer].Sigma = max(0.25, (double)Params->Blur * dpi / 192.0);
                Style[Active][Layer].Offset = MulDiv(Params->OffsetY, dpi, 96);
                Style[Active][Layer].Opacity = (Params->Alpha * 1000u + 127u) / 255u;
                Support[Active][Layer] = max(1L, (LONG)ceil(3.0 * Style[Active][Layer].Sigma));
                Left = max(Left, Support[Active][Layer]);
                Top = max(Top, Support[Active][Layer] - Style[Active][Layer].Offset);
                Bottom = max(Bottom, Support[Active][Layer] + Style[Active][Layer].Offset);
            }
        }
    }
    for (Active = 0; Active < 2; ++Active)
    {
        for (Layer = 0; Layer < 2; ++Layer)
        {
            if (!DwmShadowBuildKernel(&Style[Active][Layer].Kernel, Support[Active][Layer], Style[Active][Layer].Sigma))
            {
                DwmShadowFreeStyles(Style);
                return FALSE;
            }
        }
    }

    DwmShadowFreeStyles(g_shadowStyle);
    RtlCopyMemory(g_shadowStyle, Style, sizeof(Style));
    g_shadowDpi = dpi;
    g_shadowMarginLeft = Left;
    g_shadowMarginTop = max(0L, Top);
    g_shadowMarginRight = Left;
    g_shadowMarginBottom = max(0L, Bottom);
    return TRUE;
}

/* Takes the window shadow the theme published; TRUE when it changed and every shadow must be drawn again */
static BOOL
DwmShadowConfigure(HDC hdcScreen, const DWM_SHADOW_LAYER Params[4])
{
    ULONG Index;
    BOOL Theme = FALSE;

    if (RtlEqualMemory(g_shadowParams, Params, sizeof(g_shadowParams)))
        return FALSE;
    for (Index = 0; Index < 4; ++Index)
        Theme = Theme || Params[Index].Blur != 0 || Params[Index].Alpha != 0 || Params[Index].OffsetY != 0;
    RtlCopyMemory(g_shadowParams, Params, sizeof(g_shadowParams));
    g_shadowTheme = Theme;
    g_shadowDpi = 0;
    DwmShadowInit(hdcScreen);
    return TRUE;
}

static ULONG
DwmShadowCoverage(const DWM_SHADOW_KERNEL *Kernel,
                  LONGLONG Position, LONG Length)
{
    LONGLONG Low, High;
    SIZE_T LowIndex, HighIndex;
    ULONGLONG Sum;

    Low = Position - (LONGLONG)Length + 1;
    High = Position;
    if (Low < -Kernel->Support)
        Low = -Kernel->Support;
    if (High > Kernel->Support)
        High = Kernel->Support;
    if (Low > High)
        return 0;

    LowIndex = (SIZE_T)(Low + Kernel->Support);
    HighIndex = (SIZE_T)(High + Kernel->Support + 1);
    Sum = Kernel->Prefix[HighIndex] - Kernel->Prefix[LowIndex];
    return (ULONG)((Sum * 65535u + Kernel->Total / 2) / Kernel->Total);
}

static ULONG *g_blurSource;
static ULONG *g_blurTemp;
static ULONG *g_blurPass;
static SIZE_T g_blurPixelCount;
static ULONG *g_blurLine;
static SIZE_T g_blurLineCount;
static BYTE g_noiseTile[64 * 64];
static BOOL g_noiseReady;

#define DWM_BLUR_RADIUS_96          10
#define DWM_BLUR_RADIUS_MAX         128
#define DWM_BLUR_PASSES             3

static BOOL
DwmEnsureBlurBuffers(LONG Width, LONG Height)
{
    ULONG *Source, *Temp, *Pass, *Line;
    SIZE_T PixelCount, Bytes, LineCount;

    if (Width <= 0 || Height <= 0 ||
        (SIZE_T)Width > (SIZE_T)-1 / (SIZE_T)Height)
        return FALSE;
    /* All three convolution surfaces are half-resolution. */
    PixelCount = (((SIZE_T)Width + 1) / 2) * (((SIZE_T)Height + 1) / 2);
    if (PixelCount > (SIZE_T)-1 / sizeof(ULONG))
        return FALSE;
    LineCount = (SIZE_T)(Width > Height ? Width : Height) +
                2 * DWM_BLUR_RADIUS_MAX + 8;
    if (LineCount > (SIZE_T)-1 / (3 * sizeof(ULONG)))
        return FALSE;
    if (g_blurSource != NULL && g_blurTemp != NULL && g_blurPass != NULL &&
        g_blurLine != NULL && g_blurPixelCount == PixelCount &&
        g_blurLineCount == LineCount)
        return TRUE;

    Bytes = PixelCount * sizeof(ULONG);
    Source = VirtualAlloc(NULL, Bytes, MEM_COMMIT | MEM_RESERVE,
                          PAGE_READWRITE);
    Temp = VirtualAlloc(NULL, Bytes, MEM_COMMIT | MEM_RESERVE,
                        PAGE_READWRITE);
    Pass = VirtualAlloc(NULL, Bytes, MEM_COMMIT | MEM_RESERVE,
                        PAGE_READWRITE);
    /* The horizontal pass uses pixels; the vertical pass reuses this
     * scratch for three 32-bit channel sums per column. */
    Line = VirtualAlloc(NULL, LineCount * 3 * sizeof(ULONG),
                        MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (Source == NULL || Temp == NULL || Pass == NULL || Line == NULL)
    {
        if (Source) VirtualFree(Source, 0, MEM_RELEASE);
        if (Temp) VirtualFree(Temp, 0, MEM_RELEASE);
        if (Pass) VirtualFree(Pass, 0, MEM_RELEASE);
        if (Line) VirtualFree(Line, 0, MEM_RELEASE);
        return FALSE;
    }

    if (g_blurSource != NULL)
        VirtualFree(g_blurSource, 0, MEM_RELEASE);
    if (g_blurTemp != NULL)
        VirtualFree(g_blurTemp, 0, MEM_RELEASE);
    if (g_blurPass != NULL)
        VirtualFree(g_blurPass, 0, MEM_RELEASE);
    if (g_blurLine != NULL)
        VirtualFree(g_blurLine, 0, MEM_RELEASE);
    g_blurSource = Source;
    g_blurTemp = Temp;
    g_blurPass = Pass;
    g_blurLine = Line;
    g_blurPixelCount = PixelCount;
    g_blurLineCount = LineCount;
    return TRUE;
}

static void
DwmEnsureNoise(void)
{
    LONG x, y;

    if (g_noiseReady)
        return;
    for (y = 0; y < 64; ++y)
    {
        for (x = 0; x < 64; ++x)
        {
            ULONG Hash = (ULONG)x * 0x9E3779B1u ^ (ULONG)y * 0x85EBCA77u;

            Hash ^= Hash >> 15;
            Hash *= 0x2C1B3C6Du;
            Hash ^= Hash >> 12;
            g_noiseTile[y * 64 + x] =
                (BYTE)(Hash % (2u * DWM_MATERIAL_NOISE + 1u));
        }
    }
    g_noiseReady = TRUE;
}

static LONG
DwmClampCoordinate(LONG Value, LONG Limit)
{
    if (Value < 0)
        return 0;
    if (Value >= Limit)
        return Limit - 1;
    return Value;
}

static ULONGLONG
DwmPackPixel(ULONG Pixel)
{
    return ((ULONGLONG)((Pixel >> 16) & 0xffu) << 40) |
           ((ULONGLONG)((Pixel >> 8) & 0xffu) << 20) |
           (ULONGLONG)(Pixel & 0xffu);
}

static ULONG
DwmUnpackAverage(ULONGLONG Sum, ULONGLONG Reciprocal)
{
    ULONG Red = (ULONG)((((Sum >> 40) & 0xfffffu) * Reciprocal) >> 24);
    ULONG Green = (ULONG)((((Sum >> 20) & 0xfffffu) * Reciprocal) >> 24);
    ULONG Blue = (ULONG)(((Sum & 0xfffffu) * Reciprocal) >> 24);

    return 0xff000000u | (Red << 16) | (Green << 8) | Blue;
}

static void
DwmDownsampleHalf(const ULONG *Composition, LONG Width, LONG Height,
                  ULONG * __restrict Half, LONG HalfWidth,
                  LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    LONG hx, hy;
    LONG InteriorRight = Right < Width / 2 ? Right : Width / 2;

    for (hy = Top; hy < Bottom; ++hy)
    {
        LONG y0 = hy * 2, y1 = (y0 + 1 < Height) ? y0 + 1 : y0;
        const ULONG *Row0 = Composition + (SIZE_T)y0 * Width;
        const ULONG *Row1 = Composition + (SIZE_T)y1 * Width;
        ULONG *Out = Half + (SIZE_T)hy * HalfWidth;

        for (hx = Left; hx < InteriorRight; ++hx)
        {
            LONG x0 = hx * 2, x1 = x0 + 1;
            ULONG p0 = Row0[x0], p1 = Row0[x1], p2 = Row1[x0], p3 = Row1[x1];
            ULONG rb = (p0 & 0xff00ffu) + (p1 & 0xff00ffu) +
                       (p2 & 0xff00ffu) + (p3 & 0xff00ffu);
            ULONG g = (p0 & 0xff00u) + (p1 & 0xff00u) +
                      (p2 & 0xff00u) + (p3 & 0xff00u);

            Out[hx] = 0xff000000u | ((rb >> 2) & 0xff00ffu) | ((g >> 2) & 0xff00u);
        }
        /* Only an odd-width last column needs a replicated neighbour.
         * Keeping it outside the interior loop permits paired vector loads. */
        if (hx < Right)
        {
            ULONG p0 = Row0[hx * 2], p1 = Row1[hx * 2];
            ULONG rb = (p0 & 0xff00ffu) + (p1 & 0xff00ffu);
            ULONG g = (p0 & 0xff00u) + (p1 & 0xff00u);
            Out[hx] = 0xff000000u | ((rb >> 1) & 0xff00ffu) | ((g >> 1) & 0xff00u);
        }
    }
}

static void
DwmBoxBlurPass(const ULONG *Source, ULONG *Dest, LONG Width, LONG Height,
               LONG Left, LONG Top, LONG Right, LONG Bottom, LONG Radius)
{
    const ULONG Divisor = (ULONG)Radius * 2u + 1u;
    const ULONGLONG Reciprocal = (0x1000000ull + Divisor - 1u) / Divisor;
    ULONG *Line = g_blurLine;
    LONG SampleTop, SampleBottom, x, y, i, Span;

    if (Right <= Left || Bottom <= Top || Radius <= 0)
        return;
    SampleTop = Top - Radius;
    if (SampleTop < 0)
        SampleTop = 0;
    SampleBottom = Bottom + Radius;
    if (SampleBottom > Height)
        SampleBottom = Height;

    Span = Right - Left + 2 * Radius + 1;
    for (y = SampleTop; y < SampleBottom; ++y)
    {
        const ULONG *Row = Source + (SIZE_T)y * Width;
        ULONG *Out = g_blurTemp + (SIZE_T)y * Width;
        ULONGLONG Sum = 0;

        for (i = 0; i < Span; ++i)
            Line[i] = Row[DwmClampCoordinate(Left - Radius + i, Width)];
        for (i = 0; i <= 2 * Radius; ++i)
            Sum += DwmPackPixel(Line[i]);
        for (x = Left; x < Right; ++x)
        {
            Out[x] = DwmUnpackAverage(Sum, Reciprocal);
            Sum += DwmPackPixel(Line[x - Left + 2 * Radius + 1]);
            Sum -= DwmPackPixel(Line[x - Left]);
        }
    }

    /* Separate channel sums keep the vertical pass contiguous and permit
     * four 32-bit channels to be averaged together by the compiler. Each
     * sum is at most Divisor*255; multiplying by ceil(2^24/Divisor) fits in
     * 32 bits for every supported radius and preserves the original floor. */
    {
        ULONG * __restrict Red = Line;
        ULONG * __restrict Green = Line + (Right - Left);
        ULONG * __restrict Blue = Line + 2 * (Right - Left);
        ULONG Factor = (ULONG)Reciprocal;

        for (x = Left; x < Right; ++x)
            Red[x - Left] = Green[x - Left] = Blue[x - Left] = 0;
        for (i = -Radius; i <= Radius; ++i)
        {
            const ULONG *Row = g_blurTemp +
                (SIZE_T)DwmClampCoordinate(Top + i, Height) * Width;
            for (x = Left; x < Right; ++x)
            {
                ULONG Pixel = Row[x];
                Red[x - Left] += (Pixel >> 16) & 255;
                Green[x - Left] += (Pixel >> 8) & 255;
                Blue[x - Left] += Pixel & 255;
            }
        }
        for (y = Top; y < Bottom; ++y)
        {
            ULONG * __restrict Out = Dest + (SIZE_T)y * Width;
            const ULONG *Entering = g_blurTemp +
                (SIZE_T)DwmClampCoordinate(y + Radius + 1, Height) * Width;
            const ULONG *Leaving = g_blurTemp +
                (SIZE_T)DwmClampCoordinate(y - Radius, Height) * Width;

            for (x = Left; x < Right; ++x)
            {
                Out[x] = 0xff000000u |
                         ((Red[x - Left] * Factor) >> 24 << 16) |
                         ((Green[x - Left] * Factor) >> 24 << 8) |
                         ((Blue[x - Left] * Factor) >> 24);
            }
            if (y + 1 < Bottom)
            {
                for (x = Left; x < Right; ++x)
                {
                    ULONG In = Entering[x], Old = Leaving[x];
                    Red[x - Left] += ((In >> 16) & 255) - ((Old >> 16) & 255);
                    Green[x - Left] += ((In >> 8) & 255) - ((Old >> 8) & 255);
                    Blue[x - Left] += (In & 255) - (Old & 255);
                }
            }
        }
    }
}


static LONG
DwmScaledBlurRadius(LONG Radius96)
{
    LONG Radius = MulDiv(Radius96,
                         g_shadowDpi > 0 ? g_shadowDpi : 96, 96);

    if (Radius < 1)
        Radius = 1;
    if (Radius > DWM_BLUR_RADIUS_MAX)
        Radius = DWM_BLUR_RADIUS_MAX;
    return Radius;
}

static LONG
DwmBlurRadius(void)
{
    return DwmScaledBlurRadius(DWM_BLUR_RADIUS_96);
}

static LONG
DwmMaterialBlurRadius(void)
{
    return DwmScaledBlurRadius(DWM_MATERIAL_BLUR_RADIUS_96);
}

/* Adds a buffer-relative rectangle, clipped to the buffer, to the damage
 * bounds and to the list of separately repaired parts. */
static void
DwmUnionDamage(LONG *Left, LONG *Top, LONG *Right, LONG *Bottom,
               RECT *Parts, ULONG *PartCount,
               LONGLONG L, LONGLONG T, LONGLONG R, LONGLONG B)
{
    L = max(L, 0); T = max(T, 0);
    R = min(R, (LONGLONG)g_W); B = min(B, (LONGLONG)g_H);
    if (R <= L || B <= T)
        return;
    *Left = min(*Left, (LONG)L);
    *Top = min(*Top, (LONG)T);
    *Right = max(*Right, (LONG)R);
    *Bottom = max(*Bottom, (LONG)B);
    SetRect(&Parts[(*PartCount)++], (LONG)L, (LONG)T, (LONG)R, (LONG)B);
}

typedef struct _DWM_POINTER
{
    BOOL GpuActive, Composed, Valid;
    ULONGLONG Handle;
    ULONG Step;
    LONG HotX, HotY, Width, Height;
    RECT Rect, Drawn;
} DWM_POINTER;

static DWM_POINTER g_pointer;

/* Windows 11 has this session event while the compositor runs: a second create collides. */
static VOID
DwmCreateSessionShutdownEvent(VOID)
{
    typedef HRESULT (WINAPI *PFN_CREATE_EVENT)(DWORD, HANDLE *);
    HMODULE Module = LoadLibraryW(L"dwmapi.dll");
    PFN_CREATE_EVENT Create = Module ? (PFN_CREATE_EVENT)GetProcAddress(Module, (LPCSTR)(ULONG_PTR)170) : NULL;
    static HANDLE Event;
    DWORD Session;

    if (Create != NULL && Event == NULL && ProcessIdToSessionId(GetCurrentProcessId(), &Session))
        Create(Session, &Event);
}

static VOID
DwmPointerSelectPath(HDC hdcScreen)
{
    BOOL Active = DwmGpuComposeSupportsPointer();
    LONG Hardware = 1;

    if (Active == g_pointer.GpuActive)
        return;
    g_pointer.GpuActive = Active;
    g_pointer.Composed = Active &&
        ExtEscape(hdcScreen, CDD_ESCAPE_HW_POINTER, 0, NULL, sizeof(Hardware), (LPSTR)&Hardware) > 0 && !Hardware;
}

static BOOL
DwmPointerLoadImage(HDC hdcScreen, HCURSOR Cursor, ULONG Step)
{
    BITMAPINFO Info = {{sizeof(BITMAPINFOHEADER)}};
    ICONINFO Icon;
    BITMAP Bitmap;
    HDC Dc = NULL;
    HBITMAP Dib = NULL, OldDib = NULL;
    ULONG *Bits = NULL, *Pixels = NULL;
    LONG Width, Height;
    ULONG Count;
    BOOL Ok = FALSE;

    if (!GetIconInfo(Cursor, &Icon))
        return FALSE;
    Ok = GetObjectW(Icon.hbmColor ? Icon.hbmColor : Icon.hbmMask, sizeof(Bitmap), &Bitmap) == sizeof(Bitmap);
    if (Icon.hbmColor) DeleteObject(Icon.hbmColor);
    if (Icon.hbmMask) DeleteObject(Icon.hbmMask);
    if (!Ok)
        return FALSE;
    Ok = FALSE;
    Width = Bitmap.bmWidth;
    Height = Icon.hbmColor ? Bitmap.bmHeight : Bitmap.bmHeight / 2;
    if (Width <= 0 || Height <= 0 || Width > DWM_POINTER_MAX_SIZE || Height > DWM_POINTER_MAX_SIZE)
        return FALSE;
    Count = (ULONG)Width * Height;

    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    Dc = CreateCompatibleDC(hdcScreen);
    Dib = CreateDIBSection(hdcScreen, &Info, DIB_RGB_COLORS, (void **)&Bits, NULL, 0);
    Pixels = (ULONG *)HeapAlloc(GetProcessHeap(), 0, Count * 3 * sizeof(ULONG));
    if (Dc != NULL && Dib != NULL && Bits != NULL && Pixels != NULL)
    {
        ULONG *Image = Pixels + Count, *Invert = Image + Count;

        OldDib = (HBITMAP)SelectObject(Dc, Dib);
        memset(Bits, 0x00, Count * sizeof(ULONG));
        if (DrawIconEx(Dc, 0, 0, Cursor, Width, Height, Step, NULL, DI_NORMAL))
        {
            GdiFlush();
            memcpy(Pixels, Bits, Count * sizeof(ULONG));
            memset(Bits, 0xFF, Count * sizeof(ULONG));
            if (DrawIconEx(Dc, 0, 0, Cursor, Width, Height, Step, NULL, DI_NORMAL))
            {
                BOOL Inverts;

                GdiFlush();
                Inverts = DwmPointerConvert(Pixels, Bits, Count, Image, Invert);
                Ok = DwmGpuComposeSetPointerImage(Width, Height, Image, Inverts ? Invert : NULL);
            }
        }
        SelectObject(Dc, OldDib);
    }
    if (Pixels != NULL) HeapFree(GetProcessHeap(), 0, Pixels);
    if (Dib != NULL) DeleteObject(Dib);
    if (Dc != NULL) DeleteDC(Dc);
    if (Ok)
    {
        g_pointer.Width = Width;
        g_pointer.Height = Height;
        g_pointer.HotX = (LONG)Icon.xHotspot;
        g_pointer.HotY = (LONG)Icon.yHotspot;
    }
    return Ok;
}

static BOOL
DwmPrimaryOutputChanged(WCHAR *LastDevice)
{
    MONITORINFOEXW Info;

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    if (!GetMonitorInfoW(MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&Info) ||
        !lstrcmpiW(Info.szDevice, LastDevice))
        return FALSE;
    lstrcpynW(LastDevice, Info.szDevice, CCHDEVICENAME);
    return TRUE;
}

/* TRUE when the pointer differs from what the last frame drew. */
static BOOL
DwmPointerUpdate(HDC hdcScreen, const DWM_FRAME_HEADER *Frame)
{
    BOOL ImageChanged = Frame->PointerHandle != g_pointer.Handle || Frame->PointerStep != g_pointer.Step ||
                        (g_pointer.Valid && !DwmGpuComposeHasPointerImage());

    if (!g_pointer.Composed)
        return FALSE;
    if (ImageChanged)
    {
        g_pointer.Handle = Frame->PointerHandle;
        g_pointer.Step = Frame->PointerStep;
        g_pointer.Valid = Frame->PointerHandle != 0 &&
                          DwmPointerLoadImage(hdcScreen, (HCURSOR)(ULONG_PTR)Frame->PointerHandle, Frame->PointerStep);
    }
    SetRectEmpty(&g_pointer.Rect);
    if (g_pointer.Valid)
        DwmPointerRect(&g_pointer.Rect, Frame->PointerX, Frame->PointerY, g_pointer.HotX, g_pointer.HotY,
                       g_pointer.Width, g_pointer.Height);
    return ImageChanged || !EqualRect(&g_pointer.Rect, &g_pointer.Drawn);
}

static BOOL
DwmClipBlurRect(const RECTL *Rectangle, LONG WindowX, LONG WindowY,
                const DWM_WIN *Window,
                LONG ClipLeft, LONG ClipTop, LONG ClipRight, LONG ClipBottom,
                LONG Width, LONG Height, RECTL *Out)
{
    LONG Left = WindowX + Rectangle->left;
    LONG Top = WindowY + Rectangle->top;
    LONG Right = WindowX + Rectangle->right;
    LONG Bottom = WindowY + Rectangle->bottom;
    LONG WindowRight = WindowX + Window->cx;
    LONG WindowBottom = WindowY + Window->cy;

    if (Left < WindowX) Left = WindowX;
    if (Top < WindowY) Top = WindowY;
    if (Right > WindowRight) Right = WindowRight;
    if (Bottom > WindowBottom) Bottom = WindowBottom;
    if (Left < ClipLeft) Left = ClipLeft;
    if (Top < ClipTop) Top = ClipTop;
    if (Right > ClipRight) Right = ClipRight;
    if (Bottom > ClipBottom) Bottom = ClipBottom;
    if (Left < 0) Left = 0;
    if (Top < 0) Top = 0;
    if (Right > Width) Right = Width;
    if (Bottom > Height) Bottom = Height;
    if (Right <= Left || Bottom <= Top)
        return FALSE;
    Out->left = Left;
    Out->top = Top;
    Out->right = Right;
    Out->bottom = Bottom;
    return TRUE;
}

/*
 * Which blur path won on this machine: negative while still measuring, 0 for
 * software, positive for hardware. Small taskbar strips and large window
 * backdrops have separate decisions because GPU setup and transfer costs do
 * not scale like the software filter.
 */
#define DWM_BLUR_CALIBRATION_SAMPLES 12
#define DWM_BLUR_LARGE_PIXELS 65536
static int g_blurUseGpu = -1;
static int g_blurLargeUseGpu = -1;
static ULONG g_blurCalibrationFrames;
static ULONG g_blurLargeCalibrationFrames;
static ULONGLONG g_blurGpuTicks, g_blurGpuPixels;
static ULONGLONG g_blurCpuTicks, g_blurCpuPixels;
static ULONGLONG g_blurLargeGpuTicks, g_blurLargeGpuPixels;
static ULONGLONG g_blurLargeCpuTicks, g_blurLargeCpuPixels;
static ULONG g_blurGpuDeclines;
static ULONG g_blurLargeGpuDeclines;
static BOOL g_blurGpuWarmed;

/* The software cascade, factored out so both callers run the same code. */
static const ULONG *
DwmBlurSoftwarePasses(LONG hL, LONG hT, LONG hR, LONG hB,
                      LONG HalfWidth, LONG HalfHeight, LONG HalfRadius)
{
    const ULONG *Result = g_blurSource;
    LONG Pass;

    for (Pass = DWM_BLUR_PASSES - 1; Pass >= 0; --Pass)
    {
        LONG Grow = HalfRadius * Pass;
        LONG Left = hL - Grow, Top = hT - Grow;
        LONG Right = hR + Grow, Bottom = hB + Grow;
        ULONG *Dest = (Result == g_blurSource) ? g_blurPass : g_blurSource;

        if (Left < 0) Left = 0;
        if (Top < 0) Top = 0;
        if (Right > HalfWidth) Right = HalfWidth;
        if (Bottom > HalfHeight) Bottom = HalfHeight;
        DwmBoxBlurPass(Result, Dest, HalfWidth, HalfHeight,
                       Left, Top, Right, Bottom, HalfRadius);
        Result = Dest;
    }
    return Result;
}

static RECTL
DwmBlurHalfBounds(const RECTL *Rect, LONG Grow, LONG Width, LONG Height)
{
    /* Bilinear upsampling reads the neighbour on either side of the output
     * interval. Include it before adding the convolution's dependency halo. */
    RECTL Half = {Rect->left / 2 - 1 - Grow,
                  Rect->top / 2 - 1 - Grow,
                  (Rect->right + 1) / 2 + 1 + Grow,
                  (Rect->bottom + 1) / 2 + 1 + Grow};

    if (Half.left < 0) Half.left = 0;
    if (Half.top < 0) Half.top = 0;
    if (Half.right > Width) Half.right = Width;
    if (Half.bottom > Height) Half.bottom = Height;
    return Half;
}

static const ULONG *
DwmBlurSoftwareRegions(const ULONG *Composition, LONG Width, LONG Height,
                        const RECTL *Regions, ULONG Count, LONG HalfRadius)
{
    LONG HalfWidth = (Width + 1) / 2, HalfHeight = (Height + 1) / 2;
    const ULONG *Result = g_blurSource;
    LONG Pass;
    ULONG Index;

    /* Snapshot every input before filtering. Processing one strip all the
     * way through upsampling first would blur its neighbours a second time. */
    for (Index = 0; Index < Count; ++Index)
    {
        RECTL Half = DwmBlurHalfBounds(&Regions[Index],
                                       HalfRadius * DWM_BLUR_PASSES,
                                       HalfWidth, HalfHeight);
        DwmDownsampleHalf(Composition, Width, Height, g_blurSource, HalfWidth,
                          Half.left, Half.top, Half.right, Half.bottom);
    }
    for (Pass = DWM_BLUR_PASSES - 1; Pass >= 0; --Pass)
    {
        ULONG *Dest = (Result == g_blurSource) ? g_blurPass : g_blurSource;

        for (Index = 0; Index < Count; ++Index)
        {
            RECTL Half = DwmBlurHalfBounds(&Regions[Index], HalfRadius * Pass,
                                           HalfWidth, HalfHeight);
            DwmBoxBlurPass(Result, Dest, HalfWidth, HalfHeight,
                           Half.left, Half.top, Half.right, Half.bottom,
                           HalfRadius);
        }
        Result = Dest;
    }
    return Result;
}

/*
 * Accumulates one timing sample and, once both paths have been exercised
 * enough, latches the faster.  Comparing time per pixel rather than per frame
 * keeps regions of different sizes commensurable.
 */
static void
DwmBlurRecordSample(BOOL Gpu, BOOL Large, const RECT *Region, LONGLONG Ticks)
{
    ULONGLONG Pixels;
    int *UseGpu = Large ? &g_blurLargeUseGpu : &g_blurUseGpu;
    ULONG *Frames = Large ? &g_blurLargeCalibrationFrames :
                            &g_blurCalibrationFrames;
    ULONGLONG *GpuTicks = Large ? &g_blurLargeGpuTicks : &g_blurGpuTicks;
    ULONGLONG *GpuPixels = Large ? &g_blurLargeGpuPixels : &g_blurGpuPixels;
    ULONGLONG *CpuTicks = Large ? &g_blurLargeCpuTicks : &g_blurCpuTicks;
    ULONGLONG *CpuPixels = Large ? &g_blurLargeCpuPixels : &g_blurCpuPixels;

    if (Ticks < 0)
        return;
    Pixels = (ULONGLONG)(Region->right - Region->left) *
             (ULONGLONG)(Region->bottom - Region->top);
    if (Pixels == 0)
        return;

    if (Gpu)
    {
        *GpuTicks += (ULONGLONG)Ticks;
        *GpuPixels += Pixels;
    }
    else
    {
        *CpuTicks += (ULONGLONG)Ticks;
        *CpuPixels += Pixels;
    }
    ++*Frames;

    if (*Frames < DWM_BLUR_CALIBRATION_SAMPLES ||
        *GpuPixels == 0 || *CpuPixels == 0)
    {
        return;
    }

    /*
     * Cross-multiplied so the comparison stays in integers:
     *   gpuTicks/gpuPixels < cpuTicks/cpuPixels
     */
    if (*GpuTicks * *CpuPixels < *CpuTicks * *GpuPixels)
    {
        *UseGpu = 1;
        OutputDebugStringA(Large ?
            "DWM: large blur path = GPU (measured faster)\n" :
            "DWM: small blur path = GPU (measured faster)\n");
    }
    else
    {
        *UseGpu = 0;
        OutputDebugStringA(Large ?
            "DWM: large blur path = software (measured faster)\n" :
            "DWM: small blur path = software (measured faster)\n");
    }
}

static ULONG *g_kawaseScratch;
static SIZE_T g_kawaseScratchCount;

static void
DwmApplyBackgroundEffect(const ULONG *Input, ULONG *Composition, LONG Width, LONG Height,
                         LONG ClipLeft, LONG ClipTop, LONG ClipRight, LONG ClipBottom,
                         const DWM_WIN *Window, const RECTL *Rectangles, ULONG Count, ULONG Alpha)
{
    LONG WindowX = Window->x - g_originX, WindowY = Window->y - g_originY;
    RECTL Bounds = {0, 0, 0, 0}, Rect;
    DWM_KAWASE_STEP Step = DwmKawaseStep(DWM_KAWASE_STRENGTH);
    SIZE_T Needed;
    BOOL Have = FALSE;
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        Rect.left = max(max(Rectangles[Index].left, 0) + WindowX, 0);
        Rect.top = max(max(Rectangles[Index].top, 0) + WindowY, 0);
        Rect.right = min(min(Rectangles[Index].right, Window->cx) + WindowX, Width);
        Rect.bottom = min(min(Rectangles[Index].bottom, Window->cy) + WindowY, Height);
        if (Rect.right <= Rect.left || Rect.bottom <= Rect.top)
            continue;
        if (!Have)
        {
            Bounds = Rect;
            Have = TRUE;
            continue;
        }
        Bounds.left = min(Bounds.left, Rect.left);
        Bounds.top = min(Bounds.top, Rect.top);
        Bounds.right = max(Bounds.right, Rect.right);
        Bounds.bottom = max(Bounds.bottom, Rect.bottom);
    }
    if (!Have)
        return;
    Needed = DwmKawaseScratchCount(Bounds.right - Bounds.left, Bounds.bottom - Bounds.top, Step.Iterations);
    if (Needed > g_kawaseScratchCount)
    {
        ULONG *Scratch = g_kawaseScratch ?
            HeapReAlloc(GetProcessHeap(), 0, g_kawaseScratch, Needed * sizeof(ULONG)) :
            HeapAlloc(GetProcessHeap(), 0, Needed * sizeof(ULONG));

        if (!Scratch)
            return;
        g_kawaseScratch = Scratch;
        g_kawaseScratchCount = Needed;
    }
    DwmKawaseBuild(Input, Width, &Bounds, DWM_KAWASE_STRENGTH, g_kawaseScratch);
    for (Index = 0; Index < Count; ++Index)
    {
        Rect.left = max(max(max(Rectangles[Index].left, 0) + WindowX, Bounds.left), ClipLeft);
        Rect.top = max(max(max(Rectangles[Index].top, 0) + WindowY, Bounds.top), ClipTop);
        Rect.right = min(min(min(Rectangles[Index].right, Window->cx) + WindowX, Bounds.right), ClipRight);
        Rect.bottom = min(min(min(Rectangles[Index].bottom, Window->cy) + WindowY, Bounds.bottom), ClipBottom);
        if (Rect.right <= Rect.left || Rect.bottom <= Rect.top)
            continue;
        DwmKawaseCompose(Composition, Width, &Bounds, &Rect, DWM_KAWASE_STRENGTH, g_kawaseScratch, Alpha,
                         DWM_KAWASE_NOISE, DWM_KAWASE_SATURATION, max(1L, (LONG)g_shadowDpi / 96));
    }
}

static float *g_progressive;
static SIZE_T g_progressiveCount;
static ULONG *g_progressiveInput;
static SIZE_T g_progressiveInputCount;
static struct
{
    BOOL Valid;
    LONG Width, Height, Band, Row;
    ULONG Effect, Dpi;
} g_progressiveKey;
static BOOL g_glassClip;

static LONG
DwmReflect(LONG Index, LONG Count)
{
    LONG Period = 2 * Count;

    if (Index >= 0 && Index < Count)
        return Index;
    Index %= Period;
    if (Index < 0)
        Index += Period;
    return Index < Count ? Index : Period - 1 - Index;
}

/* One line of a Gaussian with mirrored edges, as CSS backdrop-filter blurs: exact below 8 px, three boxes above */
static VOID
DwmProgressiveLine(float *Values, LONG Count, LONG Step, double Sigma, const float *Kernel, double Total, LONG First,
                   LONG Last, float *Line)
{
    LONG Index, Tap;

    for (Index = 0; Index < Count; ++Index)
        Line[Index] = Values[(SIZE_T)Index * Step];
    if (Sigma < 8.0)
    {
        LONG Radius = (LONG)ceil(3.0 * Sigma);

        for (Index = First; Index < Last; ++Index)
        {
            double Sum = 0.0;

            if (Index >= Radius && Index + Radius < Count)
            {
                const float *Taps = Line + Index - Radius;

                for (Tap = 0; Tap <= 2 * Radius; ++Tap)
                    Sum += Kernel[Tap] * Taps[Tap];
            }
            else
            {
                for (Tap = -Radius; Tap <= Radius; ++Tap)
                    Sum += Kernel[Tap + Radius] * Line[DwmReflect(Index + Tap, Count)];
            }
            Values[(SIZE_T)Index * Step] = (float)(Sum / Total);
        }
        return;
    }
    {
        double Ideal = sqrt(12.0 * Sigma * Sigma / 3.0 + 1.0);
        LONG Lower = (LONG)floor(Ideal), Pass, Boxes;

        if ((Lower & 1) == 0)
            --Lower;
        Boxes = (LONG)floor((12.0 * Sigma * Sigma - 3.0 * Lower * Lower - 12.0 * Lower - 9.0) / (-4.0 * Lower - 4.0) + 0.5);
        for (Pass = 0; Pass < 3; ++Pass)
        {
            LONG Radius = ((Pass < Boxes ? Lower : Lower + 2) - 1) / 2;
            float *Out = Line + Count;
            double Sum = 0.0;

            for (Tap = -Radius; Tap <= Radius; ++Tap)
                Sum += Line[DwmReflect(Tap, Count)];
            for (Index = 0; Index < Count; ++Index)
            {
                Out[Index] = (float)(Sum / (2 * Radius + 1));
                Sum += Line[DwmReflect(Index + Radius + 1, Count)] - Line[DwmReflect(Index - Radius, Count)];
            }
            memcpy(Line, Out, (SIZE_T)Count * sizeof(float));
        }
    }
    for (Index = 0; Index < Count; ++Index)
        Values[(SIZE_T)Index * Step] = Line[Index];
}

/* CSS backdrop-filter reads only the backdrop inside the element and mirrors it at the element's edges */
static VOID
DwmBlurMirrorOutside(ULONG *Half, LONG Stride, LONG Left, LONG Top, LONG Right, LONG Bottom, const RECTL *Inside)
{
    LONG Columns = Inside->right - Inside->left, Rows = Inside->bottom - Inside->top, x, y;

    if (Columns <= 0 || Rows <= 0)
        return;
    for (y = Top; y < Bottom; ++y)
    {
        const ULONG *From = Half + (SIZE_T)(Inside->top + DwmReflect(y - Inside->top, Rows)) * Stride;
        ULONG *To = Half + (SIZE_T)y * Stride;
        BOOL Row = y >= Inside->top && y < Inside->bottom;

        for (x = Left; x < Right; ++x)
        {
            if (Row && x >= Inside->left && x < Inside->right)
            {
                x = Inside->right - 1;
                continue;
            }
            To[x] = From[Inside->left + DwmReflect(x - Inside->left, Columns)];
        }
    }
}

static double
DwmProgressiveMask(ULONG Layer, double Fraction)
{
    double Start = Layer / 5.0, Full = (Layer + 1) / 5.0, Hold = min((Layer + 2) / 5.0, 1.0);

    if (Fraction <= Start)
        return 0.0;
    if (Fraction < Full)
        return (Fraction - Start) / (Full - Start);
    if (Fraction <= Hold || Layer >= 3)
        return 1.0;
    return Fraction < Hold + 0.2 ? 1.0 - (Fraction - Hold) / 0.2 : 0.0;
}

/* The band's last backdrop: the filtered planes stay valid while it and the band's geometry are unchanged */
static BOOL
DwmProgressiveInputUnchanged(const ULONG *Input, LONG Width, LONG Left, LONG Top, LONG W, LONG H,
                             const DWM_WIN *Window)
{
    SIZE_T Plane = (SIZE_T)W * H;
    LONG Row = Top - (Window->y - g_originY), y;
    ULONG Dpi = g_shadowDpi > 0 ? g_shadowDpi : 96;
    BOOL Same = g_progressiveKey.Valid && g_progressiveKey.Width == W && g_progressiveKey.Height == H &&
                g_progressiveKey.Band == Window->cy && g_progressiveKey.Row == Row &&
                g_progressiveKey.Effect == Window->ProgressiveBlur && g_progressiveKey.Dpi == Dpi;

    for (y = 0; Same && y < H; ++y)
        Same = !memcmp(g_progressiveInput + (SIZE_T)y * W, Input + (SIZE_T)(Top + y) * Width + Left, W * sizeof(ULONG));
    if (Same)
        return TRUE;
    g_progressiveKey.Valid = FALSE;
    if (Plane > g_progressiveInputCount)
    {
        ULONG *Buffer = g_progressiveInput ? HeapReAlloc(GetProcessHeap(), 0, g_progressiveInput, Plane * sizeof(ULONG)) :
                                             HeapAlloc(GetProcessHeap(), 0, Plane * sizeof(ULONG));

        if (!Buffer)
            return FALSE;
        g_progressiveInput = Buffer;
        g_progressiveInputCount = Plane;
    }
    for (y = 0; y < H; ++y)
        memcpy(g_progressiveInput + (SIZE_T)y * W, Input + (SIZE_T)(Top + y) * Width + Left, W * sizeof(ULONG));
    g_progressiveKey.Width = W;
    g_progressiveKey.Height = H;
    g_progressiveKey.Band = Window->cy;
    g_progressiveKey.Row = Row;
    g_progressiveKey.Effect = Window->ProgressiveBlur;
    g_progressiveKey.Dpi = Dpi;
    g_progressiveKey.Valid = TRUE;
    return FALSE;
}

static VOID
DwmProgressiveFilter(const ULONG *Input, LONG Width, LONG Left, LONG Top, LONG W, LONG H, const DWM_WIN *Window,
                     float *Current)
{
    SIZE_T Plane = (SIZE_T)W * H;
    LONG Band = Window->cy, x, y;
    double Scale = (g_shadowDpi > 0 ? g_shadowDpi : 96) / 96.0;
    ULONG Strength = DWM_PROGRESSIVE_STRENGTH(Window->ProgressiveBlur), Layer, Channel;
    BOOL Bottomward = DWM_PROGRESSIVE_SIDE(Window->ProgressiveBlur) == DWM_PROGRESSIVE_BOTTOM;
    float *Blurred, *Line;

    Blurred = Current + 3 * Plane;
    Line = Blurred + 3 * Plane;
    for (y = 0; y < H; ++y)
    {
        const ULONG *Row = Input + (SIZE_T)(Top + y) * Width + Left;

        for (x = 0; x < W; ++x)
        {
            Current[(SIZE_T)y * W + x] = (float)((Row[x] >> 16) & 0xFF);
            Current[Plane + (SIZE_T)y * W + x] = (float)((Row[x] >> 8) & 0xFF);
            Current[2 * Plane + (SIZE_T)y * W + x] = (float)(Row[x] & 0xFF);
        }
    }
    for (Layer = 0; Layer < 5; ++Layer)
    {
        double Sigma = Strength * Scale / (double)(1u << (4 - Layer));
        LONG Radius = Sigma < 8.0 ? (LONG)ceil(3.0 * Sigma) : 0, Tap;
        float Kernel[49];
        double Total = 0.0;

        for (Tap = -Radius; Tap <= Radius; ++Tap)
            Total += Kernel[Tap + Radius] = (float)exp(-0.5 * (Tap / Sigma) * (Tap / Sigma));
        LONG First = H, Last = 0, RowsFirst = 0, RowsLast = H;

        for (y = 0; y < H; ++y)
        {
            LONG Row = Top + y - (Window->y - g_originY);

            if (DwmProgressiveMask(Layer, (Bottomward ? Row + 0.5 : Band - Row - 0.5) / Band) > 0.0)
            {
                First = min(First, y);
                Last = y + 1;
            }
        }
        if (First >= Last)
            continue;
        /* An exact layer only feeds the rows its mask keeps, from the rows its kernel reaches */
        if (Radius > 0 && Radius < H)
        {
            RowsFirst = max(First - Radius, 0L);
            RowsLast = min(Last + Radius, H);
        }
        else
        {
            First = 0;
            Last = H;
        }
        memcpy(Blurred, Current, 3 * Plane * sizeof(float));
        for (Channel = 0; Channel < 3; ++Channel)
        {
            float *Values = Blurred + Channel * Plane;

            for (y = RowsFirst; y < RowsLast; ++y)
                DwmProgressiveLine(Values + (SIZE_T)y * W, W, 1, Sigma, Kernel, Total, 0, W, Line);
            for (x = 0; x < W; ++x)
                DwmProgressiveLine(Values + x, H, W, Sigma, Kernel, Total, First, Last, Line);
        }
        for (y = 0; y < H; ++y)
        {
            LONG Row = Top + y - (Window->y - g_originY);
            double Fraction = (Bottomward ? Row + 0.5 : Band - Row - 0.5) / Band;
            float Mask = (float)DwmProgressiveMask(Layer, Fraction);

            if (Mask <= 0.0f)
                continue;
            for (Channel = 0; Channel < 3; ++Channel)
            {
                float *To = Current + Channel * Plane + (SIZE_T)y * W;
                const float *From = Blurred + Channel * Plane + (SIZE_T)y * W;

                for (x = 0; x < W; ++x)
                    To[x] += (From[x] - To[x]) * Mask;
            }
        }
    }
}

/* The spec's progressive blur: layer t blurs what the layers below it left by Strength / 2^(4 - t) px, inside the
 * window only, under a mask that ramps in over the fifth of the window before its own and holds over the next */
static VOID
DwmApplyProgressiveBlur(const ULONG *Input, ULONG *Composition, LONG Width, LONG Height,
                        LONG ClipLeft, LONG ClipTop, LONG ClipRight, LONG ClipBottom,
                        const DWM_WIN *Window, ULONG Alpha)
{
    LONG Left = max(Window->x - g_originX, 0L), Top = max(Window->y - g_originY, 0L);
    LONG Right = min(Window->x - g_originX + Window->cx, Width), Bottom = min(Window->y - g_originY + Window->cy, Height);
    LONG W = Right - Left, H = Bottom - Top, Band = Window->cy, x, y;
    ULONG Strength = DWM_PROGRESSIVE_STRENGTH(Window->ProgressiveBlur), Channel;
    SIZE_T Plane, Needed;
    float *Current;

    if (W <= 0 || H <= 0 || Band <= 0 || Strength == 0 || Alpha == 0)
        return;
    Plane = (SIZE_T)W * H;
    Needed = 6 * Plane + 2 * (SIZE_T)max(W, H);
    if (Needed > g_progressiveCount)
    {
        float *Buffer = g_progressive ? HeapReAlloc(GetProcessHeap(), 0, g_progressive, Needed * sizeof(float)) :
                                        HeapAlloc(GetProcessHeap(), 0, Needed * sizeof(float));

        if (!Buffer)
            return;
        g_progressive = Buffer;
        g_progressiveCount = Needed;
    }
    Current = g_progressive;
    if (DwmProgressiveInputUnchanged(Input, Width, Left, Top, W, H, Window))
        DptCount(&g_DwmPresentTrace, DPT_BLUR_HIT, Plane * 4);
    else
    {
        DwmProgressiveFilter(Input, Width, Left, Top, W, H, Window, Current);
        DptCount(&g_DwmPresentTrace, DPT_BLUR_FILTER, Plane * 4);
    }
    for (y = max(Top, ClipTop); y < min(Bottom, ClipBottom); ++y)
    {
        const ULONG *Source = Input + (SIZE_T)y * Width;
        ULONG *Row = Composition + (SIZE_T)y * Width;

        for (x = max(Left, ClipLeft); x < min(Right, ClipRight); ++x)
        {
            SIZE_T At = (SIZE_T)(y - Top) * W + (x - Left);
            ULONG Pixel = Source[x], Out = Pixel & 0xFF000000u;

            for (Channel = 0; Channel < 3; ++Channel)
            {
                ULONG Shift = 16 - 8 * Channel;
                double Before = (Pixel >> Shift) & 0xFF;
                double After = Before + (Current[Channel * Plane + At] - Before) * Alpha / 255.0;

                Out |= (ULONG)min(255.0, max(0.0, floor(After + 0.5))) << Shift;
            }
            Row[x] = Out;
        }
    }
}

static void
DwmApplyBlur(const ULONG *Input, ULONG *Composition, LONG Width, LONG Height,
             LONG ClipLeft, LONG ClipTop, LONG ClipRight, LONG ClipBottom,
             const DWM_WIN *Window, const RECTL *Rectangles, LONG Radius)
{
    RECTL Entire = {0, 0, Window->cx, Window->cy};
    RECTL Union = {0, 0, 0, 0}, Clipped;
    RECTL Regions[4];
    const RECTL *Rectangle;
    ULONG Index, Count, Alpha = 255;
    LONG HalfRadius, HalfWidth, HalfHeight, WindowX, WindowY;
    LONG hL, hT, hR, hB, Reach;
    const ULONG *Result = NULL;
    BOOL HaveUnion = FALSE;
    ULONG RegionCount = 0;
    LARGE_INTEGER BlurStart, BlurDown, BlurFilter, BlurEnd;

    if (!(Window->BlurFlags & DWM_BLUR_ENABLE) ||
        Window->cx <= 0 || Window->cy <= 0)
        return;
    if (Window->LayerFlags & DWM_LWA_ALPHA)
        Alpha = Window->Alpha;
    if (Alpha == 0)
        return;
    if (Window->BlurFlags & DWM_BLUR_REGION_ENTIRE_WINDOW)
    {
        Rectangle = &Entire;
        Count = 1;
    }
    else
    {
        Rectangle = Rectangles;
        Count = Window->BlurRectCount;
        if (Rectangle == NULL || Count == 0)
            return;
    }
    if (Window->BackdropGlass != 0)
        Radius = DwmScaledBlurRadius((LONG)DWM_BACKDROP_GLASS_BLUR(Window->BackdropGlass));
    else if (Window->BlurFlags & DWM_BLUR_PROGRESSIVE)
    {
        DwmApplyProgressiveBlur(Input, Composition, Width, Height, ClipLeft, ClipTop, ClipRight, ClipBottom, Window,
                                Alpha);
        return;
    }
    else if (Window->BlurFlags & DWM_BLUR_BACKGROUND_EFFECT)
    {
        DwmApplyBackgroundEffect(Input, Composition, Width, Height, ClipLeft, ClipTop, ClipRight, ClipBottom,
                                 Window, Rectangle, Count, Alpha);
        return;
    }
    if (!DwmEnsureBlurBuffers(Width, Height))
        return;
    DwmEnsureNoise();

    HalfRadius = (Radius + 1) / 2;
    if (HalfRadius < 1)
        HalfRadius = 1;
    HalfWidth = (Width + 1) / 2;
    HalfHeight = (Height + 1) / 2;
    WindowX = Window->x - g_originX;
    WindowY = Window->y - g_originY;

    for (Index = 0; Index < Count; ++Index)
    {
        if (!DwmClipBlurRect(&Rectangle[Index], WindowX, WindowY, Window,
                             ClipLeft, ClipTop, ClipRight, ClipBottom,
                             Width, Height, &Clipped))
            continue;
        if (RegionCount < ARRAYSIZE(Regions))
            Regions[RegionCount++] = Clipped;
        if (!HaveUnion)
        {
            Union = Clipped;
            HaveUnion = TRUE;
            continue;
        }
        if (Clipped.left < Union.left) Union.left = Clipped.left;
        if (Clipped.top < Union.top) Union.top = Clipped.top;
        if (Clipped.right > Union.right) Union.right = Clipped.right;
        if (Clipped.bottom > Union.bottom) Union.bottom = Clipped.bottom;
    }
    if (!HaveUnion)
        return;

    DwmStatCounter(&BlurStart);
    BlurDown = BlurStart;

    /* Non-client glass is four thin strips, not the opaque client between
     * them. Filter the strips separately when their halos cost less than the
     * bounding box. Keep the existing GPU calibration for dense regions. */
    if (Count <= ARRAYSIZE(Regions) && RegionCount > 1 && !(Window->BackdropGlass != 0 && g_glassClip) &&
        (g_blurUseGpu == 0 || !DwmGpuIsActive()))
    {
        ULONGLONG SparsePixels = 0;
        RECTL Dense = DwmBlurHalfBounds(&Union,
                                        HalfRadius * DWM_BLUR_PASSES,
                                        HalfWidth, HalfHeight);

        for (Index = 0; Index < RegionCount; ++Index)
        {
            RECTL Half = DwmBlurHalfBounds(&Regions[Index],
                                           HalfRadius * DWM_BLUR_PASSES,
                                           HalfWidth, HalfHeight);
            SparsePixels += (ULONGLONG)(Half.right - Half.left) *
                            (Half.bottom - Half.top);
        }
        if (SparsePixels < (ULONGLONG)(Dense.right - Dense.left) *
                           (Dense.bottom - Dense.top))
        {
            Result = DwmBlurSoftwareRegions(Input, Width, Height,
                                             Regions, RegionCount, HalfRadius);
            goto Upsample;
        }
    }

    Clipped = DwmBlurHalfBounds(&Union, 0, HalfWidth, HalfHeight);
    hL = Clipped.left;
    hT = Clipped.top;
    hR = Clipped.right;
    hB = Clipped.bottom;
    Reach = HalfRadius * DWM_BLUR_PASSES + 2;
    DwmDownsampleHalf(Input, Width, Height, g_blurSource, HalfWidth,
                      (hL - Reach < 0) ? 0 : hL - Reach,
                      (hT - Reach < 0) ? 0 : hT - Reach,
                      (hR + Reach > HalfWidth) ? HalfWidth : hR + Reach,
                      (hB + Reach > HalfHeight) ? HalfHeight : hB + Reach);
    if (Window->BackdropGlass != 0 && g_glassClip)
    {
        RECTL Inside = {max(0L, (WindowX + 1) / 2), max(0L, (WindowY + 1) / 2),
                        min(HalfWidth, (WindowX + Window->cx) / 2), min(HalfHeight, (WindowY + Window->cy) / 2)};

        DwmBlurMirrorOutside(g_blurSource, HalfWidth, max(0L, hL - Reach), max(0L, hT - Reach),
                             min(HalfWidth, hR + Reach), min(HalfHeight, hB + Reach), &Inside);
    }

    DwmStatCounter(&BlurDown);

    /*
     * The software passes below are a sliding-window box blur: O(1) work per
     * pixel per axis, roughly six integer operations, independent of radius.
     * That is already cheap, so a GPU is not automatically the faster choice
     * here -- the hardware path has to pay an upload and a readback per
     * frame, which on a small GPU with uncached memory can cost more than
     * the convolution it saves.
     *
     * Rather than assume either way, measure both on this machine: spend the
     * first frames alternating between the two, accumulate time per pixel,
     * then latch whichever actually won and use it from then on.  Both paths
     * produce a blur, so the alternation is not visible.  The software path
     * remains the fallback and is what runs whenever the hardware path is
     * absent, declines a region, or loses the comparison.
     */
    {
        LONG GpuLeft = hL - HalfRadius * DWM_BLUR_PASSES;
        LONG GpuTop = hT - HalfRadius * DWM_BLUR_PASSES;
        LONG GpuRight = hR + HalfRadius * DWM_BLUR_PASSES;
        LONG GpuBottom = hB + HalfRadius * DWM_BLUR_PASSES;
        RECT GpuRect;
        BOOL TryGpu;
        BOOL Large;
        int *UseGpu;
        ULONG *CalibrationFrames, *GpuDeclines;

        if (GpuLeft < 0) GpuLeft = 0;
        if (GpuTop < 0) GpuTop = 0;
        if (GpuRight > HalfWidth) GpuRight = HalfWidth;
        if (GpuBottom > HalfHeight) GpuBottom = HalfHeight;
        GpuRect.left = GpuLeft;
        GpuRect.top = GpuTop;
        GpuRect.right = GpuRight;
        GpuRect.bottom = GpuBottom;
        Large = (ULONGLONG)(GpuRight - GpuLeft) *
                (ULONGLONG)(GpuBottom - GpuTop) >= DWM_BLUR_LARGE_PIXELS;
        UseGpu = Large ? &g_blurLargeUseGpu : &g_blurUseGpu;
        CalibrationFrames = Large ? &g_blurLargeCalibrationFrames :
                                    &g_blurCalibrationFrames;
        GpuDeclines = Large ? &g_blurLargeGpuDeclines : &g_blurGpuDeclines;

        if (!DwmGpuIsActive())
            TryGpu = FALSE;
        else if (*UseGpu > 0)
            TryGpu = TRUE;
        else if (*UseGpu == 0)
            TryGpu = FALSE;
        else
            TryGpu = (*CalibrationFrames & 1) != 0;

        if (TryGpu)
        {
            LARGE_INTEGER Start, End;
            BOOL Blurred;

            QueryPerformanceCounter(&Start);
            /* Match the reach of the box cascade so both paths look alike. */
            Blurred = DwmGpuBlurRect(g_blurSource, HalfWidth, HalfHeight,
                                     &GpuRect,
                                     (ULONG)(HalfRadius * DWM_BLUR_PASSES));
            QueryPerformanceCounter(&End);
            if (Blurred)
            {
                if (*UseGpu < 0)
                {
                    /* The first hardware call allocates persistent VC4
                     * resources. Exclude that one-time cost from the path
                     * decision, then immediately retry a measured sample. */
                    if (!g_blurGpuWarmed)
                    {
                        g_blurGpuWarmed = TRUE;
                        OutputDebugStringA(
                            "DWM: GPU blur warmup complete (sample ignored)\n");
                    }
                    else
                    {
                        DwmBlurRecordSample(TRUE, Large, &GpuRect,
                                            End.QuadPart - Start.QuadPart);
                    }
                }
                /* The hardware path blurs g_blurSource in place. */
                Result = g_blurSource;
                goto Upsample;
            }
            /*
             * Declined.  Every attempt still costs a context switch, and a
             * hardware path that never accepts a region would otherwise keep
             * the comparison open forever, since it contributes no samples.
             * Give up on it after a bounded number of refusals.
             */
            if (*UseGpu < 0 &&
                ++*GpuDeclines >= DWM_BLUR_CALIBRATION_SAMPLES)
            {
                *UseGpu = 0;
                OutputDebugStringA(Large ?
                    "DWM: large blur path = software (hardware declined)\n" :
                    "DWM: small blur path = software (hardware declined)\n");
            }
        }

        if (*UseGpu < 0 && DwmGpuIsActive())
        {
            LARGE_INTEGER Start, End;

            QueryPerformanceCounter(&Start);
            Result = DwmBlurSoftwarePasses(hL, hT, hR, hB, HalfWidth,
                                           HalfHeight, HalfRadius);
            QueryPerformanceCounter(&End);
            DwmBlurRecordSample(FALSE, Large, &GpuRect,
                                End.QuadPart - Start.QuadPart);
            goto Upsample;
        }
    }

    Result = DwmBlurSoftwarePasses(hL, hT, hR, hB, HalfWidth, HalfHeight,
                                   HalfRadius);

Upsample:
    DwmStatCounter(&BlurFilter);

    for (Index = 0; Index < Count; ++Index)
    {
        if (!DwmClipBlurRect(&Rectangle[Index], WindowX, WindowY, Window,
                             ClipLeft, ClipTop, ClipRight, ClipBottom,
                             Width, Height, &Clipped))
            continue;
        DwmBlurUpsample(Result, HalfWidth, HalfHeight, Composition, Width,
                        Clipped.left, Clipped.top, Clipped.right,
                        Clipped.bottom, Alpha, g_noiseTile, Window->BackdropGlass);
    }
    DwmStatCounter(&BlurEnd);
    if (g_frameStats)
    {
        g_statBlurDownTicks += BlurDown.QuadPart - BlurStart.QuadPart;
        g_statBlurFilterTicks += BlurFilter.QuadPart - BlurDown.QuadPart;
        g_statBlurUpTicks += BlurEnd.QuadPart - BlurFilter.QuadPart;
    }
}

static BOOL
DwmCaptureReads(const DWM_WIN *Windows, ULONG First, ULONG Last,
                LONGLONG Left, LONGLONG Top, LONGLONG Right, LONGLONG Bottom)
{
    LONG FilterReach = 2 * (((DwmBlurRadius() + 1) / 2) * DWM_BLUR_PASSES + 2);
    ULONG Index;

    for (Index = First; Index < Last; ++Index)
    {
        const DWM_WIN *Capture = &Windows[Index];
        LONGLONG X = (LONGLONG)Capture->x - g_originX;
        LONGLONG Y = (LONGLONG)Capture->y - g_originY;

        if (Capture->BackdropType == DWM_BACKDROP_TRANSIENT &&
            Capture->BackdropRegion != 0 &&
            !(Capture->BlurFlags & DWM_BLUR_DISABLE_FILTER) &&
            Left < X + Capture->cx + FilterReach &&
            Right > X - FilterReach &&
            Top < Y + Capture->cy + FilterReach &&
            Bottom > Y - FilterReach)
            return TRUE;
    }
    return FALSE;
}

const RECTL *g_DwmShapeRects;
ULONG g_DwmShapeRectTotal;

static BOOL
DwmWindowIsOpaque(const DWM_WIN *Window)
{
    if (!DwmWindowHasBase(Window))
        return FALSE;
    if (Window->LayerFlags & DWM_WINDOW_SHAPED)
        return FALSE;
    if (Window->cx <= 0 || Window->cy <= 0)
        return FALSE;
    if (Window->AnimFlags != 0)
        return FALSE;
    if (Window->LayerFlags & DWM_LWA_COLORKEY)
        return FALSE;
    if ((Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha < 255)
        return FALSE;
    if (Window->LayerFlags & (DWM_WINDOW_PREMULTIPLIED_ALPHA | DWM_WINDOW_FRAME_ALPHA))
        return FALSE;
    if (Window->BlurFlags & DWM_BLUR_ENABLE)
        return FALSE;
    if (Window->BackdropType >= DWM_BACKDROP_MAIN &&
        Window->BackdropType <= DWM_BACKDROP_TABBED &&
        Window->BackdropRegion != 0)
        return FALSE;
    return TRUE;
}

#define DWM_MOVE_PARTS    32
#define DWM_MOVE_MIN_AREA 4096

typedef struct _DWM_PLACE
{
    ULONG SurfaceId;
    ULONG Generation;
    LONG x, y, cx, cy;
    ULONG BaseGeneration;
    ULONG DxGeneration;
    ULONGLONG BaseUpdateId;
    ULONGLONG DxUpdateId;
    RECT Reach;
    RECT Inner;
    BOOL Movable;
} DWM_PLACE;

static DWM_PLACE g_places[DWM_MAX_WINDOWS];
static ULONG g_placeCount;
static LONG g_placeW, g_placeH;
static BOOL g_placesValid;

static VOID
DwmWindowReach(const DWM_WIN *Window, RECT *Reach)
{
    if (Window->AnimFlags != 0)
    {
        SetRect(Reach, Window->AnimX - g_originX, Window->AnimY - g_originY,
                Window->AnimX - g_originX + Window->AnimCx, Window->AnimY - g_originY + Window->AnimCy);
        return;
    }
    SetRect(Reach, Window->x - g_originX, Window->y - g_originY,
            Window->x - g_originX + Window->cx, Window->y - g_originY + Window->cy);
    if (Window->LayerFlags & DWM_WINDOW_NC_SHADOW)
    {
        Reach->left -= g_shadowMarginLeft;
        Reach->top -= g_shadowMarginTop;
        Reach->right += g_shadowMarginRight;
        Reach->bottom += g_shadowMarginBottom;
    }
}

static BOOL
DwmWindowInner(const DWM_WIN *Window, RECT *Inner)
{
    RECT Rounded;
    LONG Radius = (LONG)Window->CornerRadius;

    if (Window->cx <= 0 || Window->cy <= 0 || Window->ClientWidth <= 0 || Window->ClientHeight <= 0 ||
        Window->AnimFlags != 0 || Window->ContentBackdrop != 0 || Window->BlurRectCount != 0 ||
        (Window->LayerFlags & DWM_WINDOW_SHAPED) ||
        (Window->BlurFlags & DWM_BLUR_ENABLE) || Window->BackdropRegion == DWM_BACKDROP_REGION_WINDOW ||
        (Window->LayerFlags & (DWM_LWA_COLORKEY | DWM_WINDOW_PREMULTIPLIED_ALPHA |
                               DWM_WINDOW_DX_PREMULTIPLIED_ALPHA)) ||
        ((Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha < 255))
        return FALSE;
    SetRect(Inner, Window->ClientX + (LONG)Window->BackdropNcExtendLeft,
            Window->ClientY + (LONG)Window->BackdropNcExtend,
            Window->ClientX + Window->ClientWidth - (LONG)Window->BackdropNcExtendRight,
            Window->ClientY + Window->ClientHeight - (LONG)Window->BackdropNcExtendBottom);
    SetRect(&Rounded, Radius, Radius, Window->cx - Radius, Window->cy - Radius);
    return IntersectRect(Inner, Inner, &Rounded);
}

static VOID
DwmSubtractPart(RECT *Parts, ULONG *Count, const RECT *Cut)
{
    RECT Kept[DWM_MOVE_PARTS];
    ULONG Index, KeptCount = 0;

    for (Index = 0; Index < *Count; ++Index)
    {
        RECT Part = Parts[Index], Overlap, Piece[4];
        ULONG Pieces = 0, Next;

        if (!IntersectRect(&Overlap, &Part, Cut))
        {
            if (KeptCount < DWM_MOVE_PARTS)
                Kept[KeptCount++] = Part;
            continue;
        }
        if (Part.top < Overlap.top)
            SetRect(&Piece[Pieces++], Part.left, Part.top, Part.right, Overlap.top);
        if (Overlap.bottom < Part.bottom)
            SetRect(&Piece[Pieces++], Part.left, Overlap.bottom, Part.right, Part.bottom);
        if (Part.left < Overlap.left)
            SetRect(&Piece[Pieces++], Part.left, Overlap.top, Overlap.left, Overlap.bottom);
        if (Overlap.right < Part.right)
            SetRect(&Piece[Pieces++], Overlap.right, Overlap.top, Part.right, Overlap.bottom);
        for (Next = 0; Next < Pieces && KeptCount < DWM_MOVE_PARTS; ++Next)
            Kept[KeptCount++] = Piece[Next];
    }
    memcpy(Parts, Kept, KeptCount * sizeof(Kept[0]));
    *Count = KeptCount;
}

static VOID
DwmRecordPlaces(const DWM_WIN *Windows, ULONG Count)
{
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        DWM_PLACE *Place = &g_places[Index];
        const DWM_WIN *Window = &Windows[Index];

        Place->SurfaceId = Window->SurfaceId;
        Place->Generation = Window->Generation;
        Place->x = Window->x;
        Place->y = Window->y;
        Place->cx = Window->cx;
        Place->cy = Window->cy;
        Place->BaseGeneration = Window->BaseGeneration;
        Place->DxGeneration = Window->DxGeneration;
        Place->BaseUpdateId = Window->BaseUpdateId;
        Place->DxUpdateId = Window->DxUpdateId;
        DwmWindowReach(Window, &Place->Reach);
        Place->Movable = DwmWindowInner(Window, &Place->Inner);
    }
    g_placeCount = Count;
    g_placeW = g_W;
    g_placeH = g_H;
    g_placesValid = TRUE;
}

static ULONG
DwmFindMoves(const DWM_WIN *Windows, ULONG Count, DWM_MOVE_RECT *Moves)
{
    RECT Screen = {0, 0, g_W, g_H};
    ULONG Found = 0, Index;

    if (!g_placesValid || g_placeW != g_W || g_placeH != g_H)
        return 0;
    for (Index = Count; Index-- > 0 && Found < DWM_PRESENT_MAX_MOVES;)
    {
        const DWM_WIN *Window = &Windows[Index];
        const DWM_PLACE *Old = NULL;
        RECT Inner, Source, Cut, Parts[DWM_MOVE_PARTS];
        ULONG OldIndex, Above, PartCount = 1, Part;
        LONG Dx, Dy;

        for (OldIndex = 0; OldIndex < g_placeCount; ++OldIndex)
            if (g_places[OldIndex].SurfaceId == Window->SurfaceId && g_places[OldIndex].Generation == Window->Generation)
            {
                Old = &g_places[OldIndex];
                break;
            }
        if (Old == NULL || !Old->Movable || !DwmWindowInner(Window, &Inner))
            continue;
        Dx = Window->x - Old->x;
        Dy = Window->y - Old->y;
        if ((Dx == 0 && Dy == 0) || Window->cx != Old->cx || Window->cy != Old->cy ||
            !EqualRect(&Inner, &Old->Inner) || Window->BaseGeneration != Old->BaseGeneration ||
            Window->BaseUpdateId != Old->BaseUpdateId || Window->DxGeneration != Old->DxGeneration ||
            Window->DxUpdateId != Old->DxUpdateId)
            continue;
        OffsetRect(&Inner, Window->x - g_originX, Window->y - g_originY);
        Source = Screen;
        OffsetRect(&Source, Dx, Dy);
        if (!IntersectRect(&Parts[0], &Inner, &Screen) || !IntersectRect(&Parts[0], &Parts[0], &Source))
            continue;
        for (Above = Index + 1; Above < Count && PartCount != 0; ++Above)
        {
            DwmWindowReach(&Windows[Above], &Cut);
            DwmSubtractPart(Parts, &PartCount, &Cut);
        }
        for (Above = OldIndex + 1; Above < g_placeCount && PartCount != 0; ++Above)
        {
            Cut = g_places[Above].Reach;
            OffsetRect(&Cut, Dx, Dy);
            DwmSubtractPart(Parts, &PartCount, &Cut);
        }
        if (g_pointer.Composed)
        {
            Cut = g_pointer.Rect;
            OffsetRect(&Cut, -g_originX, -g_originY);
            DwmSubtractPart(Parts, &PartCount, &Cut);
            Cut = g_pointer.Drawn;
            OffsetRect(&Cut, Dx - g_originX, Dy - g_originY);
            DwmSubtractPart(Parts, &PartCount, &Cut);
        }
        for (Part = 0; Part < PartCount && Found < DWM_PRESENT_MAX_MOVES; ++Part)
        {
            const RECT *Rect = &Parts[Part];

            if ((LONGLONG)(Rect->right - Rect->left) * (Rect->bottom - Rect->top) < DWM_MOVE_MIN_AREA)
                continue;
            Moves[Found].SourcePoint.x = Rect->left - Dx;
            Moves[Found].SourcePoint.y = Rect->top - Dy;
            Moves[Found].DestRect.left = Rect->left;
            Moves[Found].DestRect.top = Rect->top;
            Moves[Found].DestRect.right = Rect->right;
            Moves[Found].DestRect.bottom = Rect->bottom;
            ++Found;
        }
    }
    return Found;
}

static BOOL
DwmWindowIsHidden(const DWM_WIN *Windows, ULONG Count, ULONG Index,
                  LONG ClipLeft, LONG ClipTop, LONG ClipRight, LONG ClipBottom)
{
    const DWM_WIN *Window = &Windows[Index];
    LONGLONG Left = (LONGLONG)Window->x - g_originX;
    LONGLONG Top = (LONGLONG)Window->y - g_originY;
    LONGLONG Right = Left + Window->cx;
    LONGLONG Bottom = Top + Window->cy;
    ULONG Above;

    if (Window->AnimFlags != 0)
    {
        Left = (LONGLONG)Window->AnimX - g_originX;
        Top = (LONGLONG)Window->AnimY - g_originY;
        Right = Left + Window->AnimCx;
        Bottom = Top + Window->AnimCy;
    }
    else if (Window->LayerFlags & DWM_WINDOW_NC_SHADOW)
    {
        Left -= g_shadowMarginLeft;
        Top -= g_shadowMarginTop;
        Right += g_shadowMarginRight;
        Bottom += g_shadowMarginBottom;
    }
    if (Left < ClipLeft) Left = ClipLeft;
    if (Top < ClipTop) Top = ClipTop;
    if (Right > ClipRight) Right = ClipRight;
    if (Bottom > ClipBottom) Bottom = ClipBottom;
    if (Right <= Left || Bottom <= Top)
        return TRUE;

    for (Above = Index + 1; Above < Count; ++Above)
    {
        const DWM_WIN *Cover = &Windows[Above];
        LONGLONG CoverLeft, CoverTop, CoverRight, CoverBottom;

        if (!DwmWindowIsOpaque(Cover))
            continue;
        CoverLeft = (LONGLONG)Cover->x - g_originX;
        CoverTop = (LONGLONG)Cover->y - g_originY;
        CoverRight = CoverLeft + Cover->cx;
        CoverBottom = CoverTop + Cover->cy;
        if (CoverLeft <= Left && CoverTop <= Top &&
            CoverRight >= Right && CoverBottom >= Bottom &&
            !DwmCaptureReads(Windows, Index + 1, Above + 1, Left, Top, Right, Bottom))
            return TRUE;
    }
    return FALSE;
}

static BOOL
DwmWindowBlursBackdrop(const DWM_WIN *Window)
{
    if (Window->AnimFlags != 0 && Window->BackdropType != DWM_BACKDROP_TRANSIENT &&
        !(Window->BlurFlags & DWM_BLUR_BACKGROUND_EFFECT))
        return FALSE;
    if (Window->BlurFlags & DWM_BLUR_ENABLE)
        return TRUE;
    return Window->BackdropType == DWM_BACKDROP_TRANSIENT &&
           Window->BackdropRegion != 0 &&
           !(Window->BlurFlags & DWM_BLUR_DISABLE_FILTER);
}

/* Pixels outside a blurred window's damage that its filter still reads, at its own radius */
static LONG
DwmWindowBlurReach(const DWM_WIN *Window)
{
    LONG Radius = Window->BackdropGlass != 0 ?
                  DwmScaledBlurRadius((LONG)DWM_BACKDROP_GLASS_BLUR(Window->BackdropGlass)) :
                  Window->BackdropType == DWM_BACKDROP_TRANSIENT ? DwmMaterialBlurRadius() : DwmBlurRadius();
    LONG Reach = 2 * (((Radius + 1) / 2) * DWM_BLUR_PASSES + 2);
    LONG Margin = DwmBlurRadius() * DWM_BLUR_PASSES + 1;

    return Reach > Margin ? Reach : Margin;
}

#define DWM_CORNER_MAX_RECTS 129

static ULONG
DwmChannelDistance(ULONG a, ULONG b)
{
    LONG dr = (LONG)((a >> 16) & 0xFFu) - (LONG)((b >> 16) & 0xFFu);
    LONG dg = (LONG)((a >> 8) & 0xFFu) - (LONG)((b >> 8) & 0xFFu);
    LONG db = (LONG)(a & 0xFFu) - (LONG)(b & 0xFFu);

    if (dr < 0) dr = -dr;
    if (dg < 0) dg = -dg;
    if (db < 0) db = -db;
    if (dg > dr) dr = dg;
    if (db > dr) dr = db;
    return (ULONG)dr;
}


static ULONG
DwmMaterialWeight(ULONG Color, ULONG Key)
{
    ULONG Weight = 255, Shift;

    for (Shift = 0; Shift < 24; Shift += 8)
    {
        ULONG c = (Color >> Shift) & 0xFFu, k = (Key >> Shift) & 0xFFu;
        ULONG Distance = c < k ? k - c : c - k;
        ULONG Extent = c < k ? k : 255u - k;
        ULONG Channel;

        if (Distance <= DWM_MATERIAL_TINT_BAND)
            continue;
        Channel = (Extent - Distance) * 255u / (Extent - DWM_MATERIAL_TINT_BAND);
        if (Channel < Weight)
            Weight = Channel;
    }
    return Weight;
}

static ULONG
DwmCornerAlpha(LONG x, LONG y, LONG cx, LONG cy, ULONG Radius)
{
    LONG r = (LONG)Radius;
    double dx, dy, Distance, Cover;

    if (r <= 0)
        return 255;
    if (r * 2 > cx)
        r = cx / 2;
    if (r * 2 > cy)
        r = cy / 2;
    if (r <= 0)
        return 255;
    if (x >= r && x < cx - r)
        return 255;
    if (y >= r && y < cy - r)
        return 255;

    dx = (x < r) ? (double)r - ((double)x + 0.5)
                 : ((double)x + 0.5) - (double)(cx - r);
    dy = (y < r) ? (double)r - ((double)y + 0.5)
                 : ((double)y + 0.5) - (double)(cy - r);
    if (dx < 0.0)
        dx = 0.0;
    if (dy < 0.0)
        dy = 0.0;

    Distance = sqrt(dx * dx + dy * dy);
    Cover = (double)r - Distance + 0.5;
    if (Cover <= 0.0)
        return 0;
    if (Cover >= 1.0)
        return 255;
    return (ULONG)(Cover * 255.0);
}

static LONG
DwmEdgeLines(const ULONG *Line, const DWM_WIN *Window, BOOL Left, LONG Width)
{
    ULONG Fill = Line[Left ? Width - 1 : Window->cx - Width] & 0x00FFFFFFu;
    LONG Lines;

    for (Lines = Width; Lines > 0; --Lines)
    {
        if ((Line[Left ? Lines - 1 : Window->cx - Lines] & 0x00FFFFFFu) != Fill)
            break;
    }
    return Lines;
}

static LONG
DwmClientTopEdge(const BYTE *Pixels, const DWM_WIN *Window, const ULONG **Line)
{
    LONG r = (LONG)Window->CornerRadius, Width = Window->ClientX;

    if (r * 2 > Window->cx)
        r = Window->cx / 2;
    if (r * 2 > Window->cy)
        r = Window->cy / 2;
    if (r > 0 && Width > r)
        Width = r;
    if (Width <= 0 || Window->ClientY >= Width)
        return 0;
    *Line = (const ULONG *)(Pixels + (SIZE_T)r * Window->Stride);
    return DwmEdgeLines(*Line, Window, TRUE, Width);
}

static ULONG
DwmClientTopEdgePixel(const ULONG *Line, const DWM_WIN *Window, LONG x, LONG y)
{
    LONG Depth = y;

    if (x < Depth)
        Depth = x;
    if (Window->cx - 1 - x < Depth)
        Depth = Window->cx - 1 - x;
    return Line[Depth];
}

static ULONG
DwmCornerEdgePixel(const BYTE *Pixels, const DWM_WIN *Window, LONG x, LONG y, ULONG Source)
{
    LONG r = (LONG)Window->CornerRadius, Width, Lines, Index, Column, Next;
    BOOL Left, Top;
    double dx, dy, Depth, Fraction;
    const ULONG *Line;
    ULONG Outer, Inner, Result = 0, Shift;

    if (r * 2 > Window->cx)
        r = Window->cx / 2;
    if (r * 2 > Window->cy)
        r = Window->cy / 2;
    if (r <= 0 || (x >= r && x < Window->cx - r) || (y >= r && y < Window->cy - r))
        return Source;
    Left = x < r;
    Top = y < r;
    Width = Left ? Window->ClientX : Window->cx - Window->ClientX - (LONG)Window->ClientWidth;
    if (Width > r)
        Width = r;
    if (Width <= 0)
        return Source;
    dx = Left ? (double)r - ((double)x + 0.5) : ((double)x + 0.5) - (double)(Window->cx - r);
    dy = Top ? (double)r - ((double)y + 0.5) : ((double)y + 0.5) - (double)(Window->cy - r);
    Depth = (double)r - sqrt(dx * dx + dy * dy);
    if (Depth >= (double)Width + 0.5)
        return Source;
    Line = (const ULONG *)(Pixels + (SIZE_T)(Top ? r : Window->cy - 1 - r) * Window->Stride);
    Lines = DwmEdgeLines(Line, Window, Left, Width);
    if (Lines == 0 || Depth >= (double)Lines + 0.5)
        return Source;
    Depth -= 0.5;
    if (Depth < 0.0)
        Depth = 0.0;
    Index = (LONG)Depth;
    Fraction = Depth - (double)Index;
    Column = Left ? Index : Window->cx - 1 - Index;
    Next = Left ? Index + 1 : Window->cx - 2 - Index;
    Outer = Line[Column];
    Inner = Index + 1 < Lines ? Line[Next] : Source;
    for (Shift = 0; Shift < 32; Shift += 8)
    {
        double Channel = (double)((Outer >> Shift) & 0xFFu) * (1.0 - Fraction) +
                         (double)((Inner >> Shift) & 0xFFu) * Fraction;

        Result |= (ULONG)(Channel + 0.5) << Shift;
    }
    return Result;
}

static ULONG
DwmBuildRoundedRects(RECTL *Rects, ULONG Max, LONG cx, LONG cy, ULONG Radius)
{
    LONG r = (LONG)Radius, y;
    ULONG Count = 0;

    if (r <= 0 || cx <= 0 || cy <= 0)
        return 0;
    if (r * 2 > cx)
        r = cx / 2;
    if (r * 2 > cy)
        r = cy / 2;
    if (r <= 0 || (ULONG)(r * 2 + 1) > Max)
        return 0;

    for (y = 0; y < r; ++y)
    {
        double dy = (double)r - ((double)y + 0.5);
        double dx = sqrt((double)r * (double)r - dy * dy);
        LONG Inset = r - (LONG)(dx + 0.5);

        if (Inset < 0)
            Inset = 0;
        Rects[Count].left = Inset;
        Rects[Count].top = y;
        Rects[Count].right = cx - Inset;
        Rects[Count].bottom = y + 1;
        Count++;
    }

    Rects[Count].left = 0;
    Rects[Count].top = r;
    Rects[Count].right = cx;
    Rects[Count].bottom = cy - r;
    Count++;

    for (y = cy - r; y < cy; ++y)
    {
        double dy = ((double)y + 0.5) - (double)(cy - r);
        double dx = sqrt((double)r * (double)r - dy * dy);
        LONG Inset = r - (LONG)(dx + 0.5);

        if (Inset < 0)
            Inset = 0;
        Rects[Count].left = Inset;
        Rects[Count].top = y;
        Rects[Count].right = cx - Inset;
        Rects[Count].bottom = y + 1;
        Count++;
    }

    return Count;
}

static LONG
DwmBackdropNcBottom(const DWM_WIN *Window)
{
    LONG Bottom = Window->ClientY + (LONG)Window->BackdropNcExtend;
    LONG Limit = Window->ClientY + Window->ClientHeight;

    if (Bottom > Limit)
        Bottom = Limit;
    return Bottom;
}

static LONG
DwmBackdropNcLeft(const DWM_WIN *Window)
{
    LONG Left = Window->ClientX + (LONG)Window->BackdropNcExtendLeft;
    LONG Limit = Window->ClientX + Window->ClientWidth;

    if (Left > Limit)
        Left = Limit;
    return Left;
}

static LONG
DwmBackdropInteriorRight(const DWM_WIN *Window)
{
    LONG Right = Window->ClientX + Window->ClientWidth - (LONG)Window->BackdropNcExtendRight;
    LONG Limit = DwmBackdropNcLeft(Window);

    if (Right < Limit)
        Right = Limit;
    return Right;
}

static LONG
DwmBackdropInteriorBottom(const DWM_WIN *Window)
{
    LONG Top = Window->ClientY + Window->ClientHeight - (LONG)Window->BackdropNcExtendBottom;
    LONG Limit = DwmBackdropNcBottom(Window);

    if (Top < Limit)
        Top = Limit;
    return Top;
}

/* Retain the last dense, screen-space backdrop blur. During a move, nearly
 * all of the new glass overlaps the preceding frame and the pixels below it
 * are usually identical. The cache compares those source pixels exactly;
 * changed content therefore takes the ordinary blur path with no stale
 * result. A source snapshot also lets the exposed edge strips be filtered
 * independently without one strip feeding another one's convolution. */
typedef struct
{
    ULONG *Input, *Output;
    LONG Width, Height;
    LONG Radius;
    ULONG Glass;
    RECTL Bounds, Source;
    BOOL Valid;
    DWM_WIN Lower[DWM_MAX_WINDOWS];
    ULONG LowerCount;
    ULONG OwnerId, OwnerGeneration;
    ULONGLONG Used;
} DWM_BACKDROP_CACHE;

static DWM_BACKDROP_CACHE g_backdropCaches[3];
static DWM_BACKDROP_CACHE *g_backdropCache = g_backdropCaches;
static ULONGLONG g_backdropCacheUses;
static ULONGLONG g_statBackdropCacheHits, g_statBackdropCachePartials;
static ULONGLONG g_statBackdropCacheMisses;
static ULONGLONG g_statBackdropMetadataHits;

static void
DwmFreeBackdropCache(void)
{
    if (g_backdropCache->Input != NULL)
        VirtualFree(g_backdropCache->Input, 0, MEM_RELEASE);
    if (g_backdropCache->Output != NULL)
        VirtualFree(g_backdropCache->Output, 0, MEM_RELEASE);
    g_backdropCache->Input = g_backdropCache->Output = NULL;
    g_backdropCache->Valid = FALSE;
    g_backdropCache->Width = g_backdropCache->Height = 0;
    g_backdropCache->LowerCount = 0;
}

static BOOL
DwmEnsureBackdropCache(LONG Width, LONG Height)
{
    SIZE_T Pixels, Bytes;

    if (Width <= 0 || Height <= 0 ||
        (SIZE_T)Width > (SIZE_T)-1 / (SIZE_T)Height)
        return FALSE;
    if (g_backdropCache->Input != NULL && g_backdropCache->Output != NULL &&
        g_backdropCache->Width == Width && g_backdropCache->Height == Height)
        return TRUE;
    DwmFreeBackdropCache();
    Pixels = (SIZE_T)Width * Height;
    if (Pixels > (SIZE_T)-1 / sizeof(ULONG))
        return FALSE;
    Bytes = Pixels * sizeof(ULONG);
    g_backdropCache->Input = VirtualAlloc(NULL, Bytes,
                                        MEM_COMMIT | MEM_RESERVE,
                                        PAGE_READWRITE);
    g_backdropCache->Output = VirtualAlloc(NULL, Bytes,
                                         MEM_COMMIT | MEM_RESERVE,
                                         PAGE_READWRITE);
    if (g_backdropCache->Input == NULL || g_backdropCache->Output == NULL)
    {
        DwmFreeBackdropCache();
        return FALSE;
    }
    g_backdropCache->Width = Width;
    g_backdropCache->Height = Height;
    return TRUE;
}

static RECTL
DwmBackdropSourceBounds(const RECTL *Output, LONG Radius,
                        LONG Width, LONG Height)
{
    LONG HalfRadius = (Radius + 1) / 2;
    LONG Margin = 2 * (HalfRadius * DWM_BLUR_PASSES + 3);
    RECTL Source = {Output->left - Margin, Output->top - Margin,
                    Output->right + Margin, Output->bottom + Margin};

    if (Source.left < 0) Source.left = 0;
    if (Source.top < 0) Source.top = 0;
    if (Source.right > Width) Source.right = Width;
    if (Source.bottom > Height) Source.bottom = Height;
    return Source;
}

static BOOL
DwmRectContains(const RECTL *Outer, const RECTL *Inner)
{
    return Inner->left >= Outer->left && Inner->top >= Outer->top &&
           Inner->right <= Outer->right && Inner->bottom <= Outer->bottom;
}

static void
DwmCopyBackdropRect(ULONG *Dest, const ULONG *Source, LONG Width,
                    const RECTL *Rect)
{
    LONG y;
    SIZE_T Bytes = (SIZE_T)(Rect->right - Rect->left) * sizeof(ULONG);

    for (y = Rect->top; y < Rect->bottom; ++y)
    {
        SIZE_T Offset = (SIZE_T)y * Width + Rect->left;
        RtlCopyMemory(Dest + Offset, Source + Offset, Bytes);
    }
}

static void
DwmCopyBackdropDifference(ULONG *Dest, const ULONG *Source, LONG Width,
                          const RECTL *Current, const RECTL *Overlap)
{
    RECTL Missing[4] = {
        {Current->left, Current->top, Current->right, Overlap->top},
        {Current->left, Overlap->bottom, Current->right, Current->bottom},
        {Current->left, Overlap->top, Overlap->left, Overlap->bottom},
        {Overlap->right, Overlap->top, Current->right, Overlap->bottom}
    };
    ULONG Index;

    for (Index = 0; Index < ARRAYSIZE(Missing); ++Index)
    {
        if (Missing[Index].right > Missing[Index].left &&
            Missing[Index].bottom > Missing[Index].top)
            DwmCopyBackdropRect(Dest, Source, Width, &Missing[Index]);
    }
}

static BOOL
DwmBackdropInputEqual(const ULONG *Current, LONG Width, const RECTL *Rect)
{
    LONG y;
    SIZE_T Bytes = (SIZE_T)(Rect->right - Rect->left) * sizeof(ULONG);

    for (y = Rect->top; y < Rect->bottom; ++y)
    {
        SIZE_T Offset = (SIZE_T)y * Width + Rect->left;
        if (memcmp(Current + Offset, g_backdropCache->Input + Offset, Bytes))
            return FALSE;
    }
    return TRUE;
}

static BOOL
DwmBackdropSceneEqual(const DWM_WIN *Window, const DWM_WIN *Lower,
                      ULONG LowerCount)
{
    ULONG Index;

    if (Window == NULL || Lower == NULL || LowerCount > DWM_MAX_WINDOWS ||
        Window->SurfaceId != g_backdropCache->OwnerId ||
        Window->Generation != g_backdropCache->OwnerGeneration ||
        LowerCount != g_backdropCache->LowerCount)
        return FALSE;
    for (Index = 0; Index < LowerCount; ++Index)
    {
        DWM_WIN Current = Lower[Index];

        /* Update IDs cover shared and section-backed surfaces. Retain the
         * damage check for metadata changes. Custom blur rectangles are not
         * copied into this small snapshot and retain the pixel comparison. */
        if (Current.Damaged || Current.BlurRectCount != 0)
            return FALSE;
        Current.Damaged = 0;
        if (memcmp(&Current, &g_backdropCache->Lower[Index], sizeof(Current)))
            return FALSE;
    }
    return TRUE;
}

static void
DwmBackdropStoreScene(const DWM_WIN *Window, const DWM_WIN *Lower,
                      ULONG LowerCount)
{
    ULONG Index;

    if (Window == NULL || LowerCount > DWM_MAX_WINDOWS)
    {
        g_backdropCache->LowerCount = 0;
        return;
    }
    for (Index = 0; Index < LowerCount; ++Index)
    {
        g_backdropCache->Lower[Index] = Lower[Index];
        g_backdropCache->Lower[Index].Damaged = 0;
    }
    g_backdropCache->OwnerId = Window->SurfaceId;
    g_backdropCache->OwnerGeneration = Window->Generation;
    g_backdropCache->LowerCount = LowerCount;
}

static void
DwmCopyBackdropShape(ULONG *Dest, const ULONG *Source, LONG Width, LONG Height,
                     LONG ClipLeft, LONG ClipTop, LONG ClipRight,
                     LONG ClipBottom, const DWM_WIN *Window,
                     const RECTL *Rectangles)
{
    RECTL Entire = {0, 0, Window->cx, Window->cy};
    const RECTL *Rectangle;
    RECTL Clipped;
    ULONG Count, Index;
    LONG WindowX = Window->x - g_originX;
    LONG WindowY = Window->y - g_originY;

    if (Window->BlurFlags & DWM_BLUR_REGION_ENTIRE_WINDOW)
    {
        Rectangle = &Entire;
        Count = 1;
    }
    else
    {
        Rectangle = Rectangles;
        Count = Window->BlurRectCount;
    }
    for (Index = 0; Rectangle != NULL && Index < Count; ++Index)
    {
        if (DwmClipBlurRect(&Rectangle[Index], WindowX, WindowY, Window,
                            ClipLeft, ClipTop, ClipRight, ClipBottom,
                            Width, Height, &Clipped))
            DwmCopyBackdropRect(Dest, Source, Width, &Clipped);
    }
}

static BOOL
DwmBackdropBlurBounds(LONG Width, LONG Height,
                      LONG ClipLeft, LONG ClipTop, LONG ClipRight,
                      LONG ClipBottom, const DWM_WIN *Window,
                      const RECTL *Rectangles, RECTL *Union,
                      ULONGLONG *Pixels)
{
    RECTL Entire = {0, 0, Window->cx, Window->cy};
    const RECTL *Rectangle;
    RECTL Clipped;
    ULONG Count, Index;
    LONG WindowX = Window->x - g_originX;
    LONG WindowY = Window->y - g_originY;
    BOOL Found = FALSE;

    *Pixels = 0;
    if (Window->BlurFlags & DWM_BLUR_REGION_ENTIRE_WINDOW)
    {
        Rectangle = &Entire;
        Count = 1;
    }
    else
    {
        Rectangle = Rectangles;
        Count = Window->BlurRectCount;
    }
    for (Index = 0; Rectangle != NULL && Index < Count; ++Index)
    {
        if (!DwmClipBlurRect(&Rectangle[Index], WindowX, WindowY, Window,
                             ClipLeft, ClipTop, ClipRight, ClipBottom,
                             Width, Height, &Clipped))
            continue;
        *Pixels += (ULONGLONG)(Clipped.right - Clipped.left) *
                   (ULONGLONG)(Clipped.bottom - Clipped.top);
        if (!Found)
        {
            *Union = Clipped;
            Found = TRUE;
        }
        else
        {
            if (Clipped.left < Union->left) Union->left = Clipped.left;
            if (Clipped.top < Union->top) Union->top = Clipped.top;
            if (Clipped.right > Union->right) Union->right = Clipped.right;
            if (Clipped.bottom > Union->bottom) Union->bottom = Clipped.bottom;
        }
    }
    return Found;
}

static BOOL
DwmSelectBackdropCache(const DWM_WIN *Window, LONG Width, LONG Height)
{
    DWM_BACKDROP_CACHE *Cache, *Selected = g_backdropCaches;

    for (Cache = g_backdropCaches;
         Cache < g_backdropCaches + ARRAYSIZE(g_backdropCaches); ++Cache)
    {
        if (Cache->Valid && Cache->OwnerId == Window->SurfaceId)
        {
            Selected = Cache;
            break;
        }
        if (Cache->Used < Selected->Used)
            Selected = Cache;
    }
    g_backdropCache = Selected;
    g_backdropCache->Used = ++g_backdropCacheUses;
    return DwmEnsureBackdropCache(Width, Height);
}

static const ULONG *
DwmApplyBackdropBlurCached(ULONG *Composition, LONG Width, LONG Height,
                           LONG ClipLeft, LONG ClipTop, LONG ClipRight,
                           LONG ClipBottom, const DWM_WIN *Window,
                           const RECTL *Rectangles, BOOL Direct,
                           const DWM_WIN *Lower, ULONG LowerCount)
{
    RECTL Current, CurrentSource, Overlap, OverlapSource, Missing[4];
    DWM_WIN CacheWindow;
    ULONGLONG Pixels, CurrentArea, OverlapArea;
    LONG Radius = Window->BackdropGlass != 0 ?
                  DwmScaledBlurRadius((LONG)DWM_BACKDROP_GLASS_BLUR(Window->BackdropGlass)) : DwmMaterialBlurRadius();
    ULONG Index;
    BOOL Reuse = FALSE;
    BOOL SceneEqual = FALSE;
    BOOL Faded = (Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha < 255;

    if (!DwmBackdropBlurBounds(Width, Height, ClipLeft, ClipTop,
                               ClipRight, ClipBottom, Window, Rectangles,
                               &Current, &Pixels))
        return NULL;
    CurrentArea = (ULONGLONG)(Current.right - Current.left) *
                  (ULONGLONG)(Current.bottom - Current.top);
    if (Faded && Window->Alpha == 0)
        return NULL;
    /* A faded glass shows over the sharp backdrop: blur it outside the composition */
    if ((!Faded &&
         ((DwmGpuIsActive() &&
           (Pixels >= DWM_BLUR_LARGE_PIXELS * 4ull ?
                g_blurLargeUseGpu : g_blurUseGpu) != 0) || Pixels < 65536 ||
          Pixels < CurrentArea / 2)) ||
        !DwmSelectBackdropCache(Window, Width, Height))
    {
        DptCount(&g_DwmPresentTrace, DPT_BLUR_FILTER, Pixels * 4);
        DwmApplyBlur(Composition, Composition, Width, Height,
                     ClipLeft, ClipTop, ClipRight, ClipBottom,
                     Window, Rectangles, Radius);
        return NULL;
    }

    Overlap.left = Current.left > g_backdropCache->Bounds.left ?
                   Current.left : g_backdropCache->Bounds.left;
    Overlap.top = Current.top > g_backdropCache->Bounds.top ?
                  Current.top : g_backdropCache->Bounds.top;
    Overlap.right = Current.right < g_backdropCache->Bounds.right ?
                    Current.right : g_backdropCache->Bounds.right;
    Overlap.bottom = Current.bottom < g_backdropCache->Bounds.bottom ?
                     Current.bottom : g_backdropCache->Bounds.bottom;
    if (g_backdropCache->Valid && g_backdropCache->Radius == Radius &&
        g_backdropCache->Glass == Window->BackdropGlass &&
        Overlap.right > Overlap.left && Overlap.bottom > Overlap.top)
    {
        OverlapArea = (ULONGLONG)(Overlap.right - Overlap.left) *
                      (ULONGLONG)(Overlap.bottom - Overlap.top);
        OverlapSource = DwmBackdropSourceBounds(&Overlap, Radius,
                                                Width, Height);
        SceneEqual = DwmBackdropSceneEqual(Window, Lower, LowerCount);
        Reuse = OverlapArea * 2 >= CurrentArea &&
                DwmRectContains(&g_backdropCache->Source, &OverlapSource) &&
                (SceneEqual ||
                 DwmBackdropInputEqual(Composition, Width, &OverlapSource));
        if (Reuse && SceneEqual && g_frameStats)
            ++g_statBackdropMetadataHits;
    }
    CurrentSource = DwmBackdropSourceBounds(&Current, Radius, Width, Height);
    if (Reuse && DwmRectContains(&g_backdropCache->Bounds, &Current))
    {
        DwmBackdropStoreScene(Window, Lower, LowerCount);
        DptCount(&g_DwmPresentTrace, DPT_BLUR_HIT,
                 (ULONGLONG)(Current.right - Current.left) * (Current.bottom - Current.top) * 4);
        if (g_frameStats) ++g_statBackdropCacheHits;
        if (Direct || Faded)
            return g_backdropCache->Output;
        DwmCopyBackdropShape(Composition, g_backdropCache->Output, Width, Height,
                             ClipLeft, ClipTop, ClipRight, ClipBottom,
                             Window, Rectangles);
        return NULL;
    }

    /* Preserve the complete lower-layer input before either cached pixels or
     * newly filtered strips are written into the composition surface. */
    if (Reuse)
        DwmCopyBackdropDifference(g_backdropCache->Input, Composition, Width,
                                  &CurrentSource, &OverlapSource);
    else
        DwmCopyBackdropRect(g_backdropCache->Input, Composition, Width,
                            &CurrentSource);
    CacheWindow = *Window;
    CacheWindow.LayerFlags &= ~DWM_LWA_ALPHA;
    CacheWindow.BlurFlags = DWM_BLUR_ENABLE |
                            DWM_BLUR_REGION_ENTIRE_WINDOW;
    CacheWindow.BlurRectCount = 0;
    DptCount(&g_DwmPresentTrace, DPT_BLUR_FILTER,
             (ULONGLONG)(Current.right - Current.left) * (Current.bottom - Current.top) * 4);
    if (!Reuse)
    {
        DwmApplyBlur(g_backdropCache->Input, g_backdropCache->Output,
                     Width, Height, Current.left, Current.top,
                     Current.right, Current.bottom, &CacheWindow, NULL,
                     Radius);
        if (g_frameStats) ++g_statBackdropCacheMisses;
    }
    else
    {
        Missing[0] = (RECTL){Current.left, Current.top,
                             Current.right, Overlap.top};
        Missing[1] = (RECTL){Current.left, Overlap.bottom,
                             Current.right, Current.bottom};
        Missing[2] = (RECTL){Current.left, Overlap.top,
                             Overlap.left, Overlap.bottom};
        Missing[3] = (RECTL){Overlap.right, Overlap.top,
                             Current.right, Overlap.bottom};
        for (Index = 0; Index < ARRAYSIZE(Missing); ++Index)
        {
            if (Missing[Index].right <= Missing[Index].left ||
                Missing[Index].bottom <= Missing[Index].top)
                continue;
            DwmApplyBlur(g_backdropCache->Input, g_backdropCache->Output,
                         Width, Height,
                         Missing[Index].left, Missing[Index].top,
                         Missing[Index].right, Missing[Index].bottom,
                         &CacheWindow, NULL, Radius);
        }
        if (g_frameStats) ++g_statBackdropCachePartials;
    }
    g_backdropCache->Bounds = Current;
    g_backdropCache->Source = CurrentSource;
    g_backdropCache->Radius = Radius;
    g_backdropCache->Glass = Window->BackdropGlass;
    g_backdropCache->Valid = TRUE;
    DwmBackdropStoreScene(Window, Lower, LowerCount);
    if (Direct || Faded)
        return g_backdropCache->Output;
    DwmCopyBackdropShape(Composition, g_backdropCache->Output, Width, Height,
                         ClipLeft, ClipTop, ClipRight, ClipBottom,
                         Window, Rectangles);
    return NULL;
}

static const ULONG *
DwmApplyBackdropBlur(ULONG *Composition, LONG Width, LONG Height,
                     LONG ClipLeft, LONG ClipTop, LONG ClipRight,
                     LONG ClipBottom, const DWM_WIN *Window,
                     const DWM_WIN *Lower, ULONG LowerCount)
{
    DWM_WIN BlurWindow;
    RECTL Rectangles[4];
    LONG NcBottom;

    if (Window->BackdropType != DWM_BACKDROP_TRANSIENT ||
        (Window->BlurFlags & DWM_BLUR_DISABLE_FILTER))
        return NULL;
    if (Window->BackdropGlass != 0 && DWM_BACKDROP_GLASS_BLUR(Window->BackdropGlass) == 0 &&
        DWM_BACKDROP_GLASS_SATURATION(Window->BackdropGlass) == 100)
        return NULL;

    BlurWindow = *Window;
    BlurWindow.BlurFlags = DWM_BLUR_ENABLE;
    if (Window->BackdropRegion == DWM_BACKDROP_REGION_WINDOW)
    {
        if (Window->CornerRadius != 0)
        {
            RECTL Rounded[DWM_CORNER_MAX_RECTS];
            ULONG Count = DwmBuildRoundedRects(Rounded, ARRAYSIZE(Rounded),
                                               Window->cx, Window->cy,
                                               Window->CornerRadius);
            if (Count != 0)
            {
                BlurWindow.BlurRectCount = Count;
                return DwmApplyBackdropBlurCached(
                    Composition, Width, Height, ClipLeft, ClipTop,
                    ClipRight, ClipBottom, &BlurWindow, Rounded,
                    !(Window->LayerFlags & (DWM_LWA_ALPHA |
                                             DWM_LWA_COLORKEY)) &&
                    !(Window->BlurFlags & DWM_BLUR_ENABLE),
                    Lower, LowerCount);
            }
        }
        BlurWindow.BlurFlags |= DWM_BLUR_REGION_ENTIRE_WINDOW;
        BlurWindow.BlurRectCount = 0;
        return DwmApplyBackdropBlurCached(
            Composition, Width, Height, ClipLeft, ClipTop, ClipRight,
            ClipBottom, &BlurWindow, NULL,
            !(Window->LayerFlags & (DWM_LWA_ALPHA | DWM_LWA_COLORKEY)) &&
            !(Window->BlurFlags & DWM_BLUR_ENABLE), Lower, LowerCount);
    }
    if (Window->BackdropRegion != DWM_BACKDROP_REGION_NONCLIENT)
        return NULL;

    NcBottom = DwmBackdropNcBottom(Window);
    Rectangles[0] = (RECTL){0, 0, Window->cx, NcBottom};
    Rectangles[1] = (RECTL){0, DwmBackdropInteriorBottom(Window),
                            Window->cx, Window->cy};
    Rectangles[2] = (RECTL){0, NcBottom, DwmBackdropNcLeft(Window),
                            DwmBackdropInteriorBottom(Window)};
    Rectangles[3] = (RECTL){DwmBackdropInteriorRight(Window),
                            NcBottom, Window->cx,
                            DwmBackdropInteriorBottom(Window)};
    BlurWindow.BlurRectCount = ARRAYSIZE(Rectangles);
    DwmApplyBackdropBlurCached(Composition, Width, Height,
                               ClipLeft, ClipTop, ClipRight, ClipBottom,
                               &BlurWindow, Rectangles, FALSE,
                               Lower, LowerCount);
    return NULL;
}

#define DWM_CORNER_KEEP_RADIUS 64

static ULONG g_cornerKeep[4 * DWM_CORNER_KEEP_RADIUS * DWM_CORNER_KEEP_RADIUS];

static void
DwmKeepCorners(ULONG *Composition, LONG Width, LONG Height, const DWM_WIN *Window, BOOL Restore)
{
    LONG r = (LONG)min(Window->CornerRadius, (ULONG)min(Window->cx / 2, Window->cy / 2));
    LONGLONG WindowX = (LONGLONG)Window->x - g_originX;
    LONGLONG WindowY = (LONGLONG)Window->y - g_originY;
    ULONG *Kept = g_cornerKeep;
    LONG Corner, Left, Top, x, y;

    if (r <= 0 || r > DWM_CORNER_KEEP_RADIUS)
        return;
    for (Corner = 0; Corner < 4; ++Corner)
    {
        Left = (Corner & 1) ? Window->cx - r : 0;
        Top = (Corner & 2) ? Window->cy - r : 0;
        for (y = Top; y < Top + r; ++y)
        {
            for (x = Left; x < Left + r; ++x, ++Kept)
            {
                LONGLONG ScreenX = WindowX + x, ScreenY = WindowY + y;
                ULONG *Pixel;

                if (ScreenX < 0 || ScreenY < 0 || ScreenX >= Width || ScreenY >= Height ||
                    DwmCornerAlpha(x, y, Window->cx, Window->cy, Window->CornerRadius) != 0)
                    continue;
                Pixel = Composition + (SIZE_T)ScreenY * Width + (SIZE_T)ScreenX;
                if (Restore)
                    *Pixel = *Kept;
                else
                    *Kept = *Pixel;
            }
        }
    }
}

static LONG
DwmShadowCornerInset(const DWM_WIN *Window, LONG y)
{
    LONG r = (LONG)min(Window->CornerRadius, (ULONG)min(Window->cx / 2, Window->cy / 2));
    LONG x;

    if (r <= 0 || (y >= r && y < Window->cy - r))
        return 0;

    for (x = 0; x < r; ++x)
    {
        if (DwmCornerAlpha(x, y, Window->cx, Window->cy, Window->CornerRadius) == 255)
            break;
    }
    return x;
}

static void
DwmBlendShadowSpan(ULONG *Row, LONG X0, LONG X1, ULONG WideY, ULONG TightY)
{
    LONG x;

    for (x = X0; x < X1; ++x)
    {
        ULONG WideAlpha = (g_shadowCoverWide[x] * WideY) >> 8;
        ULONG TightAlpha = (g_shadowCoverTight[x] * TightY) >> 8;
        ULONG Alpha = WideAlpha + TightAlpha - ((WideAlpha * TightAlpha) >> 8);
        ULONG Inverse, Pixel;

        if (Alpha == 0)
            continue;
        if (Alpha > 255)
            Alpha = 255;
        Inverse = 256u - Alpha;
        Pixel = Row[x];
        Row[x] = ((((Pixel & 0xff00ffu) * Inverse) >> 8) & 0xff00ffu) |
                 ((((Pixel & 0xff00u) * Inverse) >> 8) & 0xff00u);
    }
}

static VOID
DwmBlendFrameOutline(ULONG *comp, LONG clipL, LONG clipT, LONG clipR, LONG clipB, const DWM_WIN *w)
{
    RECT Clip = { clipL, clipT, clipR, clipB };
    DWM_WIN AnimatedWindow;
    ULONG Rgb;

    if (!DwmFrameOutlineColor(w, &Rgb))
        return;
    if (w->AnimFlags != 0)
    {
        AnimatedWindow = *w;
        AnimatedWindow.x = w->AnimX;
        AnimatedWindow.y = w->AnimY;
        AnimatedWindow.cx = w->AnimCx;
        AnimatedWindow.cy = w->AnimCy;
        w = &AnimatedWindow;
    }
    DwmFrameBlendOutline(comp, g_W, g_H, &Clip, g_originX, g_originY, w, Rgb);
}

static BOOL
DwmGpuFrameOutline(const DWM_WIN *w)
{
    DWM_WIN AnimatedWindow;
    ULONG Rgb;

    if (!DwmFrameOutlineColor(w, &Rgb))
        return TRUE;
    if (w->AnimFlags != 0)
    {
        AnimatedWindow = *w;
        AnimatedWindow.x = w->AnimX;
        AnimatedWindow.y = w->AnimY;
        AnimatedWindow.cx = w->AnimCx;
        AnimatedWindow.cy = w->AnimCy;
        w = &AnimatedWindow;
    }
    return DwmGpuComposeOutline(w, g_originX, g_originY, Rgb);
}

static BOOL
DwmBlendShadow(ULONG *comp, LONG scrW, LONG scrH,
               LONG clipL, LONG clipT, LONG clipR, LONG clipB,
               const DWM_WIN *w)
{
    DWM_WIN ShadowWindow;
    const ULONG clientFrame = DWM_CHROME_NO_REDIRECTION | DWM_CHROME_KEEP_RESIZE_BORDERS;
    BOOL insetShadow = (w->ChromeFlags & (clientFrame | DWM_CHROME_HAS_CAPTION | DWM_CHROME_MAXIMIZED)) == clientFrame &&
                       w->ClientY == 0 && w->ClientX > 0 && w->ClientWidth > 0 && w->ClientHeight > 0 &&
                       w->cx - (LONGLONG)w->ClientWidth == 2LL * w->ClientX &&
                       w->cy - (LONGLONG)w->ClientHeight == w->ClientX;

    if (w->AnimFlags != 0 || insetShadow)
    {
        ShadowWindow = *w;
        if (w->AnimFlags != 0)
        {
            if (w->AnimCx <= 0 || w->AnimCy <= 0)
                return TRUE;
            ShadowWindow.x = w->AnimX;
            ShadowWindow.y = w->AnimY;
            ShadowWindow.cx = w->AnimCx;
            ShadowWindow.cy = w->AnimCy;
        }
        if (insetShadow)
        {
            LONG side = w->ClientX, bottom = w->ClientX;

            if (w->AnimFlags != 0)
            {
                side = (LONG)((LONGLONG)side * ShadowWindow.cx / w->cx);
                bottom = (LONG)((LONGLONG)bottom * ShadowWindow.cy / w->cy);
            }

            if (ShadowWindow.x > MAXLONG - side)
                return TRUE;
            ShadowWindow.x += side;
            ShadowWindow.cx -= 2 * side;
            ShadowWindow.cy -= bottom;
        }
        w = &ShadowWindow;
    }

    MONITORINFO monitorInfo;
    HMONITOR monitor;
    RECT ownerRect;
    LONGLONG ownerX = (LONGLONG)w->x - g_originX;
    LONGLONG ownerY = (LONGLONG)w->y - g_originY;
    LONGLONG ownerRight = ownerX + w->cx;
    LONGLONG ownerBottom = ownerY + w->cy;
    LONGLONG shadowLeft = ownerX - g_shadowMarginLeft;
    LONGLONG shadowTop = ownerY - g_shadowMarginTop;
    LONGLONG shadowRight = ownerRight + g_shadowMarginRight;
    LONGLONG shadowBottom = ownerBottom + g_shadowMarginBottom;
    LONG y0, y1, x0, x1, x, y;
    ULONG windowAlpha = 255;
    const DWM_SHADOW_STYLE *wide, *tight;
    BOOL active;

    if (g_shadowStyle[0][0].Kernel.Prefix == NULL ||
        w->cx <= 0 || w->cy <= 0 ||
        !(w->LayerFlags & DWM_WINDOW_NC_SHADOW))
        return TRUE;

    ownerRect.left = w->x;
    ownerRect.top = w->y;
    ownerRect.right = w->x + w->cx;
    ownerRect.bottom = w->y + w->cy;
    monitor = MonitorFromRect(&ownerRect, MONITOR_DEFAULTTONEAREST);
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (monitor != NULL && GetMonitorInfoW(monitor, &monitorInfo))
    {
        LONGLONG workLeft = (LONGLONG)monitorInfo.rcWork.left - g_originX;
        LONGLONG workTop = (LONGLONG)monitorInfo.rcWork.top - g_originY;
        LONGLONG workRight = (LONGLONG)monitorInfo.rcWork.right - g_originX;
        LONGLONG workBottom = (LONGLONG)monitorInfo.rcWork.bottom - g_originY;

        /* Appbars occupy the monitor area excluded from rcWork. They are
         * shell layers, not ordinary framed windows, and must not acquire an
         * active/inactive non-client shadow when their focus state changes. */
        if ((monitorInfo.rcWork.left > monitorInfo.rcMonitor.left &&
             ownerRect.right <= monitorInfo.rcWork.left) ||
            (monitorInfo.rcWork.top > monitorInfo.rcMonitor.top &&
             ownerRect.bottom <= monitorInfo.rcWork.top) ||
            (monitorInfo.rcWork.right < monitorInfo.rcMonitor.right &&
             ownerRect.left >= monitorInfo.rcWork.right) ||
            (monitorInfo.rcWork.bottom < monitorInfo.rcMonitor.bottom &&
             ownerRect.top >= monitorInfo.rcWork.bottom))
        {
            return TRUE;
        }

        /* A theme shadow is drawn as CSS draws it: under the appbars stacked above the window */
        if (!g_shadowTheme && monitorInfo.rcWork.left > monitorInfo.rcMonitor.left &&
            shadowLeft < workLeft)
            shadowLeft = workLeft;
        if (!g_shadowTheme && monitorInfo.rcWork.top > monitorInfo.rcMonitor.top &&
            shadowTop < workTop)
            shadowTop = workTop;
        if (!g_shadowTheme && monitorInfo.rcWork.right < monitorInfo.rcMonitor.right &&
            shadowRight > workRight)
            shadowRight = workRight;
        if (!g_shadowTheme && monitorInfo.rcWork.bottom < monitorInfo.rcMonitor.bottom &&
            shadowBottom > workBottom)
            shadowBottom = workBottom;
    }

    if (shadowRight <= clipL || shadowLeft >= clipR ||
        shadowBottom <= clipT || shadowTop >= clipB)
        return TRUE;

    x0 = (shadowLeft < clipL) ? clipL : (LONG)shadowLeft;
    x1 = (shadowRight > clipR) ? clipR : (LONG)shadowRight;
    y0 = (shadowTop < clipT) ? clipT : (LONG)shadowTop;
    y1 = (shadowBottom > clipB) ? clipB : (LONG)shadowBottom;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > scrW) x1 = scrW;
    if (y1 > scrH) y1 = scrH;
    if (x1 <= x0 || y1 <= y0)
        return TRUE;

    active = (w->LayerFlags & DWM_WINDOW_ACTIVE) != 0;
    wide = &g_shadowStyle[active][0];
    tight = &g_shadowStyle[active][1];
    if (w->LayerFlags & DWM_LWA_ALPHA)
        windowAlpha = w->Alpha;

    if (DwmGpuComposeIsActive())
    {
        RECT Bounds = {x0, y0, x1, y1};
        return DwmGpuComposeShadow(&Bounds, ownerX, ownerY, w->cx, w->cy,
                                  (FLOAT)wide->Sigma, (FLOAT)tight->Sigma, wide->Offset, tight->Offset,
                                  (LONG)min(w->CornerRadius, (ULONG)min(w->cx / 2, w->cy / 2)),
                                  wide->Opacity, tight->Opacity, windowAlpha);
    }

    if (!DwmEnsureShadowCoverage(scrW))
        return TRUE;
    {
        LONG xs = x1, xe = x0;

        for (x = x0; x < x1; ++x)
        {
            LONGLONG Position = (LONGLONG)x - ownerX;
            ULONG Wide = DwmShadowCoverage(&wide->Kernel, Position, w->cx);
            ULONG Tight = DwmShadowCoverage(&tight->Kernel, Position, w->cx);

            g_shadowCoverWide[x] = (Wide * 256u + 32767u) / 65535u;
            g_shadowCoverTight[x] = (Tight * 256u + 32767u) / 65535u;
            if (g_shadowCoverWide[x] != 0 || g_shadowCoverTight[x] != 0)
            {
                if (x < xs) xs = x;
                xe = x + 1;
            }
        }
        x0 = xs;
        x1 = xe;
    }
    if (x1 <= x0)
        return TRUE;

    for (y = y0; y < y1; y++)
    {
        ULONG *row = comp + (SIZE_T)y * scrW;
        ULONG WideY = DwmShadowCoverage(&wide->Kernel, (LONGLONG)y - ownerY - wide->Offset, w->cy);
        ULONG TightY = DwmShadowCoverage(&tight->Kernel, (LONGLONG)y - ownerY - tight->Offset, w->cy);

        WideY = (ULONG)(((ULONGLONG)WideY * wide->Opacity * windowAlpha) /
                        (65535ull * 1000ull));
        TightY = (ULONG)(((ULONGLONG)TightY * tight->Opacity * windowAlpha) /
                         (65535ull * 1000ull));
        if (WideY == 0 && TightY == 0)
            continue;

        if ((LONGLONG)y >= ownerY && (LONGLONG)y < ownerBottom)
        {
            LONG inset = DwmShadowCornerInset(w, (LONG)((LONGLONG)y - ownerY));
            LONGLONG coverLeft = ownerX + inset;
            LONGLONG coverRight = ownerRight - inset;
            LONG leftEnd = (coverLeft <= x0) ? x0 :
                           (coverLeft >= x1) ? x1 : (LONG)coverLeft;
            LONG rightStart = (coverRight <= x0) ? x0 :
                              (coverRight >= x1) ? x1 : (LONG)coverRight;

            DwmBlendShadowSpan(row, x0, leftEnd, WideY, TightY);
            DwmBlendShadowSpan(row, rightStart, x1, WideY, TightY);
        }
        else
        {
            DwmBlendShadowSpan(row, x0, x1, WideY, TightY);
        }
    }
    return TRUE;
}


static ULONGLONG g_statGlassPixels, g_statBlitPixels;
static ULONGLONG g_statConstantGlassPixels, g_statFullWeightGlassPixels;

/* Exact signed /255 for every channel delta times an opacity.  Keeping this
 * in 32-bit arithmetic lets the ARM64 compiler process four pixels per
 * vector instead of widening each product to 64 bits. */
static LONG
DwmDivideChannel255(LONG Value)
{
    ULONG Magnitude = Value < 0 ? (ULONG)-Value : (ULONG)Value;
    LONG Quotient = (LONG)((Magnitude * 65794u) >> 24);

    return Value < 0 ? -Quotient : Quotient;
}

/* Uniform glass runs share all material classification. Keep the signed
 * division used by the scalar path: a weighted average rounds differently
 * when the backdrop channel is darker than the tint. */
static void
DwmBlendConstantGlass(ULONG * __restrict Dest,
                      const ULONG * __restrict Base, LONG Count,
                      ULONG Color, ULONG Key, ULONG ColorizationKey, ULONG Opacity, ULONG Weight, ULONG Glass)
{
    LONG Red = (Color >> 16) & 255, Green = (Color >> 8) & 255;
    LONG Blue = Color & 255;
    LONG KeyRed = (Key >> 16) & 255, KeyGreen = (Key >> 8) & 255;
    LONG KeyBlue = Key & 255;
    LONG Shift = (255u - Opacity) * Weight / 255u;
    LONG Index;

    Red += DwmThemeGlassTint(Glass, ColorizationKey, Key, 16, Opacity, Weight);
    Green += DwmThemeGlassTint(Glass, ColorizationKey, Key, 8, Opacity, Weight);
    Blue += DwmThemeGlassTint(Glass, ColorizationKey, Key, 0, Opacity, Weight);
    for (Index = 0; Index < Count; ++Index)
    {
        ULONG Under = DwmWindowGlassPixel(Glass, Base[Index], Key, ColorizationKey);
        LONG R = Red + DwmDivideChannel255(
            ((LONG)((Under >> 16) & 255) - KeyRed) * Shift);
        LONG G = Green + DwmDivideChannel255(
            ((LONG)((Under >> 8) & 255) - KeyGreen) * Shift);
        LONG B = Blue + DwmDivideChannel255(
            ((LONG)(Under & 255) - KeyBlue) * Shift);

        if (R < 0) R = 0; else if (R > 255) R = 255;
        if (G < 0) G = 0; else if (G > 255) G = 255;
        if (B < 0) B = 0; else if (B > 255) B = 255;
        Dest[Index] = ((ULONG)R << 16) | ((ULONG)G << 8) | (ULONG)B;
    }
}

static void
DwmBlendGlassSpan(ULONG * __restrict Dest, const ULONG * __restrict Base,
                  const ULONG * __restrict Source,
                  LONG Count, ULONG BackdropKey, ULONG ColorizationKey,
                  ULONG Opacity, ULONG Glass)
{
    LONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        ULONG Color = Source[Index], Under = DwmWindowGlassPixel(Glass, Base[Index], BackdropKey, ColorizationKey);
        ULONG Near = DwmChannelDistance(Color, BackdropKey);
        ULONG Other = DwmChannelDistance(Color, ColorizationKey);
        ULONG Key = Glass == 0 && Other < Near ? ColorizationKey : BackdropKey;
        ULONG Weight, Shift;
        LONG Red, Green, Blue;

        Weight = DwmMaterialWeight(Color, Key);
        if (Glass != 0)
            Weight = DwmThemeGlassWeight(Color, Opacity, Weight);
        Key = BackdropKey;
        Shift = (255u - Opacity) * Weight / 255u;
        Red = ((Color >> 16) & 255) + DwmDivideChannel255(
            ((LONG)((Under >> 16) & 255) -
             (LONG)((Key >> 16) & 255)) * (LONG)Shift);
        Green = ((Color >> 8) & 255) + DwmDivideChannel255(
            ((LONG)((Under >> 8) & 255) -
             (LONG)((Key >> 8) & 255)) * (LONG)Shift);
        Blue = (Color & 255) + DwmDivideChannel255(
            ((LONG)(Under & 255) - (LONG)(Key & 255)) * (LONG)Shift);
        Red += DwmThemeGlassTint(Glass, ColorizationKey, Key, 16, Opacity, Weight);
        Green += DwmThemeGlassTint(Glass, ColorizationKey, Key, 8, Opacity, Weight);
        Blue += DwmThemeGlassTint(Glass, ColorizationKey, Key, 0, Opacity, Weight);
        if (Red < 0) Red = 0; else if (Red > 255) Red = 255;
        if (Green < 0) Green = 0; else if (Green > 255) Green = 255;
        if (Blue < 0) Blue = 0; else if (Blue > 255) Blue = 255;
        Dest[Index] = ((ULONG)Red << 16) | ((ULONG)Green << 8) | (ULONG)Blue;
    }
}

static ULONG
DwmFrameMaterial(ULONG Source, ULONG Under, const DWM_WIN *Window,
                 ULONG BackdropKey, ULONG ColorizationKey,
                 const ULONG *Wallpaper)
{
    ULONG Near = DwmChannelDistance(Source, BackdropKey);
    ULONG Other = DwmChannelDistance(Source, ColorizationKey);
    ULONG Key = BackdropKey, Weight = 0, Shift;
    LONG Red, Green, Blue;

    /* A theme glass tints toward its colorization: only the backdrop colour it paints is glass */
    if (Other < Near && Window->BackdropGlass == 0)
    {
        Near = Other;
        Key = ColorizationKey;
    }
    if (Near == 0 && Wallpaper != NULL &&
        (Window->BackdropType == DWM_BACKDROP_MAIN ||
         Window->BackdropType == DWM_BACKDROP_TABBED))
    {
        ULONG Base = *Wallpaper;
        ULONG Opacity = Window->BackdropOpacity;
        ULONG Inverse = 255u - Opacity;

        return ((((Source >> 16) & 0xFFu) * Opacity + ((Base >> 16) & 0xFFu) * Inverse) / 255u << 16) |
               ((((Source >> 8) & 0xFFu) * Opacity + ((Base >> 8) & 0xFFu) * Inverse) / 255u << 8) |
               (((Source & 0xFFu) * Opacity + (Base & 0xFFu) * Inverse) / 255u);
    }
    Weight = DwmMaterialWeight(Source, Key);
    if (Weight == 0)
        return Source;

    Under = DwmWindowGlassPixel(Window->BackdropGlass, Under, BackdropKey, ColorizationKey);
    Key = BackdropKey;
    Shift = (255u - Window->BackdropOpacity) * Weight / 255u;
    Red = (LONG)((Source >> 16) & 0xFFu) +
          ((LONG)((Under >> 16) & 0xFFu) - (LONG)((Key >> 16) & 0xFFu)) * (LONG)Shift / 255;
    Green = (LONG)((Source >> 8) & 0xFFu) +
            ((LONG)((Under >> 8) & 0xFFu) - (LONG)((Key >> 8) & 0xFFu)) * (LONG)Shift / 255;
    Blue = (LONG)(Source & 0xFFu) +
           ((LONG)(Under & 0xFFu) - (LONG)(Key & 0xFFu)) * (LONG)Shift / 255;
    Red += DwmThemeGlassTint(Window->BackdropGlass, ColorizationKey, Key, 16, Window->BackdropOpacity, Weight);
    Green += DwmThemeGlassTint(Window->BackdropGlass, ColorizationKey, Key, 8, Window->BackdropOpacity, Weight);
    Blue += DwmThemeGlassTint(Window->BackdropGlass, ColorizationKey, Key, 0, Window->BackdropOpacity, Weight);
    if (Red < 0) Red = 0; else if (Red > 255) Red = 255;
    if (Green < 0) Green = 0; else if (Green > 255) Green = 255;
    if (Blue < 0) Blue = 0; else if (Blue > 255) Blue = 255;
    return ((ULONG)Red << 16) | ((ULONG)Green << 8) | (ULONG)Blue;
}

#define DWM_RIM_LEFT    0x01u
#define DWM_RIM_TOP     0x02u
#define DWM_RIM_RIGHT   0x04u
#define DWM_RIM_BOTTOM  0x08u
#define DWM_RIM_ENABLED 0x10u

/* TODO: bend the backdrop inward along the edge as the GPU material does */
static LONG
DwmRimLight(const DWM_WIN *Window, LONG X, LONG Row, ULONG Edges)
{
    const float Exposed[4] =
    {
        (Edges & DWM_RIM_LEFT) ? 1.0f : 0.0f, (Edges & DWM_RIM_TOP) ? 1.0f : 0.0f,
        (Edges & DWM_RIM_RIGHT) ? 1.0f : 0.0f, (Edges & DWM_RIM_BOTTOM) ? 1.0f : 0.0f
    };
    LONG Radius = (LONG)min(Window->CornerRadius, (ULONG)min(Window->cx / 2, Window->cy / 2));
    LONG Reach = Radius + DWM_MATERIAL_RIM_REACH;

    if (!((X < Reach && (Edges & DWM_RIM_LEFT)) || (Row < Reach && (Edges & DWM_RIM_TOP)) ||
          (X >= Window->cx - Reach && (Edges & DWM_RIM_RIGHT)) ||
          (Row >= Window->cy - Reach && (Edges & DWM_RIM_BOTTOM))))
        return 0;
    return (LONG)floorf(DwmMaterialRimLight(X + 0.5f, Row + 0.5f, (float)Window->cx, (float)Window->cy,
                                              (float)Radius, Exposed) + 0.5f);
}

static ULONG
DwmRimPixel(ULONG Pixel, LONG Light)
{
    LONG Red = (LONG)((Pixel >> 16) & 0xFFu) + Light;
    LONG Green = (LONG)((Pixel >> 8) & 0xFFu) + Light;
    LONG Blue = (LONG)(Pixel & 0xFFu) + Light;

    if (Red < 0) Red = 0; else if (Red > 255) Red = 255;
    if (Green < 0) Green = 0; else if (Green > 255) Green = 255;
    if (Blue < 0) Blue = 0; else if (Blue > 255) Blue = 255;
    return (Pixel & 0xFF000000u) | ((ULONG)Red << 16) | ((ULONG)Green << 8) | (ULONG)Blue;
}

static ULONG
DwmFrameButtonBackground(const DWM_WIN *Window, const BYTE *Pixels, ULONG Button)
{
    const RECTL *Rect = &Window->CaptionButtons[Button];
    ULONG Pixel;

    if (Pixels == NULL || Rect->left < 0 || Rect->top < 0 || Rect->right <= Rect->left || Rect->bottom <= Rect->top ||
        Rect->right > Window->cx || Rect->bottom > Window->cy)
        return DwmFrameKey(Window);
    Pixel = ((const ULONG *)(Pixels + (SIZE_T)Rect->top * Window->Stride))[Rect->left];
    return (Pixel >> 24) == 0 && (Pixel & 0x00FFFFFFu) != 0 ? Pixel & 0x00FFFFFFu : DwmFrameKey(Window);
}

static void
DwmBlendFrameBand(ULONG *Dest, const ULONG *Under, const ULONG *Source,
                  const ULONG *Wallpaper, LONG Count, LONG SourceX, LONG Row,
                  const DWM_WIN *Window,
                  BOOL UseBackdrop, ULONG BackdropKey, ULONG ColorizationKey,
                  ULONG Frame, const ULONG *const *Buttons, ULONG WindowAlpha,
                  const ULONG *Edge, LONG EdgeInset, ULONG RimEdges)
{
    LONG Index;
    ULONG Button;

    for (Index = 0; Index < Count; ++Index)
    {
        LONG X = SourceX + Index;
        ULONG s = Source[Index], f = Frame, Alpha = (s >> 24) & 0xFFu;
        ULONG Inverse = 255u - Alpha, Coverage = WindowAlpha, d;
        ULONG Red, Green, Blue, Out;
        BOOL Content = Alpha == 0 && (s & 0x00FFFFFFu) != 0;

        for (Button = 0; Button < DWM_CAPTION_BUTTONS; ++Button)
        {
            const RECTL *Rect = &Window->CaptionButtons[Button];

            if (Buttons[Button] != NULL && X >= Rect->left && X < Rect->right &&
                Row >= Rect->top && Row < Rect->bottom)
            {
                f = Buttons[Button][(SIZE_T)(Row - Rect->top) * (ULONG)(Rect->right - Rect->left) +
                                    (ULONG)(X - Rect->left)];
                if (Content)
                    s = f;
                break;
            }
        }
        if (Button == DWM_CAPTION_BUTTONS && Edge != NULL &&
            X >= EdgeInset && X < Window->cx - EdgeInset)
        {
            s = DwmClientTopEdgePixel(Edge, Window, X, Row);
            Content = TRUE;
        }
        if (Content)
        {
            Out = s & 0x00FFFFFFu;
        }
        else
        {
            if (UseBackdrop)
                f = DwmFrameMaterial(f, Under[Index], Window, BackdropKey, ColorizationKey,
                                     Wallpaper != NULL ? &Wallpaper[Index] : NULL);

            Red = ((s >> 16) & 0xFFu) + ((f >> 16) & 0xFFu) * Inverse / 255u;
            Green = ((s >> 8) & 0xFFu) + ((f >> 8) & 0xFFu) * Inverse / 255u;
            Blue = (s & 0xFFu) + (f & 0xFFu) * Inverse / 255u;
            if (Red > 255) Red = 255;
            if (Green > 255) Green = 255;
            if (Blue > 255) Blue = 255;
            Out = (Red << 16) | (Green << 8) | Blue;
        }
        if (RimEdges & DWM_RIM_ENABLED)
        {
            LONG Rim = DwmRimLight(Window, X, Row, RimEdges);

            if (Rim != 0)
                Out = DwmRimPixel(Out, Rim);
        }

        if (Window->CornerRadius != 0)
            Coverage = Coverage * DwmCornerAlpha(X, Row, Window->cx, Window->cy,
                                                 Window->CornerRadius) / 255u;
        if (Coverage >= 255)
        {
            Dest[Index] = Out;
            continue;
        }
        d = Dest[Index];
        Dest[Index] =
            ((((Out >> 16) & 0xFFu) * Coverage + ((d >> 16) & 0xFFu) * (255u - Coverage)) / 255u << 16) |
            ((((Out >> 8) & 0xFFu) * Coverage + ((d >> 8) & 0xFFu) * (255u - Coverage)) / 255u << 8) |
            (((Out & 0xFFu) * Coverage + (d & 0xFFu) * (255u - Coverage)) / 255u);
    }
}

static void
DwmBlitWindow(ULONG *comp, LONG scrW,
              LONG clipL, LONG clipT, LONG clipR, LONG clipB,
              const BYTE *pix, const ULONG *wallpaper,
              const ULONG *backdropBase, const DWM_WIN *w,
              const ULONG *const *FrameButtons)
{
    LONG r, r0, r1, x0, x1, srcx0, dy, x, width;
    LONGLONG wx = (LONGLONG)w->x - g_originX;
    LONGLONG wy = (LONGLONG)w->y - g_originY;
    LONGLONG right, bottom;
    BOOL useKey = (w->LayerFlags & DWM_LWA_COLORKEY) != 0;
    BOOL useCorner = w->CornerRadius != 0;
    LONG cornerRows = (LONG)min(w->CornerRadius, (ULONG)min(w->cx / 2, w->cy / 2));
    BOOL useAlpha = (w->LayerFlags & DWM_LWA_ALPHA) != 0 && w->Alpha < 255;
    BOOL usePremultiplied = (w->LayerFlags & DWM_WINDOW_PREMULTIPLIED_ALPHA) != 0;
    BOOL usePixelAlpha = usePremultiplied || (w->BlurFlags & DWM_BLUR_ENABLE) != 0;
    BOOL useBackdrop = w->BackdropType >= DWM_BACKDROP_MAIN &&
                       w->BackdropType <= DWM_BACKDROP_TABBED &&
                       w->BackdropRegion != 0 && w->BackdropOpacity < 255;
    LONG ncBottom = DwmBackdropNcBottom(w);
    LONG ncLeft = DwmBackdropNcLeft(w);
    LONG ncRight = DwmBackdropInteriorRight(w);
    LONG ncTop = DwmBackdropInteriorBottom(w);
    ULONG a = w->Alpha, key = 0, backdropKey = 0, colorizationKey = 0;
    BOOL useFrame = (w->LayerFlags & DWM_WINDOW_FRAME_ALPHA) != 0;
    ULONG frameKey = 0, frameAlpha = 255, button;
    const ULONG *frameButtons[DWM_CAPTION_BUTTONS] = { NULL };
    BOOL useEdge = useBackdrop && w->BackdropRegion == DWM_BACKDROP_REGION_WINDOW && w->BackdropGlass == 0;
    BOOL edgeLeft, edgeTop, edgeRight, edgeBottom;
    const ULONG *edgeLine = NULL;
    LONG edgeLines;
    ULONG rimEdges = 0;

    if (w->cx <= 0 || w->cy <= 0 ||
        (ULONG)w->cx > ((ULONG)-1) / sizeof(ULONG) ||
        w->Stride < (ULONG)w->cx * sizeof(ULONG))
        return;

    right = wx + w->cx;
    bottom = wy + w->cy;
    if (right <= clipL || wx >= clipR || bottom <= clipT || wy >= clipB)
        return;
    x0 = (wx < clipL) ? clipL : (LONG)wx;
    x1 = (right > clipR) ? clipR : (LONG)right;
    if (x1 <= x0) return;
    srcx0 = (LONG)(x0 - wx);
    width = x1 - x0;

    r0 = (wy < clipT) ? (LONG)(clipT - wy) : 0;
    r1 = (bottom > clipB) ? (LONG)(clipB - wy) : w->cy;
    if (r1 <= r0) return;
    edgeLines = useFrame ? DwmClientTopEdge(pix, w, &edgeLine) : 0;

    if (useKey)
    {
        ULONG c = w->ColorKey;
        key = ((c & 0xFFu) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFFu);
    }
    edgeLeft = wx > 0;
    edgeTop = wy > 0;
    edgeRight = right < g_W;
    edgeBottom = bottom < g_H;
    if (useEdge)
        rimEdges = DWM_RIM_ENABLED | (edgeLeft ? DWM_RIM_LEFT : 0) | (edgeTop ? DWM_RIM_TOP : 0) |
                   (edgeRight ? DWM_RIM_RIGHT : 0) | (edgeBottom ? DWM_RIM_BOTTOM : 0);
    if (useBackdrop)
    {
        ULONG c = w->BackdropColor;
        backdropKey = ((c & 0xFFu) << 16) |
                      (c & 0xFF00u) | ((c >> 16) & 0xFFu);
        c = w->BackdropColorization;
        colorizationKey = ((c & 0xFFu) << 16) |
                          (c & 0xFF00u) | ((c >> 16) & 0xFFu);
    }
    if (useFrame)
    {
        frameKey = DwmFrameKey(w);
        if (useAlpha)
            frameAlpha = a;
        for (button = 0; button < DWM_CAPTION_BUTTONS; ++button)
            frameButtons[button] = FrameButtons != NULL ? FrameButtons[button] :
                                   DwmFrameButtonImage(w, button, DwmFrameButtonBackground(w, pix, button));
    }

    for (r = r0; r < r1; r++)
    {
        const ULONG *srcrow;
        const ULONG *wallpaperrow = NULL;
        const ULONG *baserow;
        ULONG *dstrow;
        LONG opaqueStart = 0, opaqueEnd = 0;
        LONG glassStart = 0, glassEnd = width;
        LONG directStart = 0, directEnd = 0;
        BOOL glassRun = FALSE;
        LONG bandStart[2], bandEnd[2], bandCount = 0, band = 0, segEnd;
        const ULONG *topEdge = r >= w->ClientY && r < edgeLines ? edgeLine : NULL;

        if (g_frameStats) InterlockedExchangeAdd64((volatile LONG64 *)&g_statBlitPixels, width);
        dy = (LONG)(wy + r);
        srcrow = (const ULONG *)(pix + (SIZE_T)r * w->Stride) + srcx0;
        dstrow = comp + (SIZE_T)dy * scrW + x0;
        baserow = dstrow;
        if (wallpaper != NULL)
            wallpaperrow = wallpaper + (SIZE_T)dy * scrW + x0;
        if (backdropBase != NULL)
        {
            LONG Radius = (LONG)w->CornerRadius;
            LONG Inset = 0;

            baserow = backdropBase + (SIZE_T)dy * scrW + x0;
            if (Radius > w->cx / 2) Radius = w->cx / 2;
            if (Radius > w->cy / 2) Radius = w->cy / 2;
            if (Radius > 0 && (r < Radius || r >= w->cy - Radius))
            {
                double CornerY = r < Radius ?
                    (double)Radius - ((double)r + 0.5) :
                    ((double)r + 0.5) - (double)(w->cy - Radius);
                double CornerX = sqrt((double)Radius * Radius -
                                      CornerY * CornerY);
                Inset = Radius - (LONG)(CornerX + 0.5);
                if (Inset < 0) Inset = 0;
            }
            directStart = Inset > srcx0 ? Inset - srcx0 : 0;
            directEnd = w->cx - Inset - srcx0;
            if (directEnd > width) directEnd = width;
        }

        if (useFrame && r >= w->ClientY && r < w->ClientY + w->ClientHeight)
        {
            LONG Left[2], Right[2], Count = 1, Index;

            Left[0] = w->ClientX;
            Right[0] = w->ClientX + w->ClientWidth;
            if (r >= ncBottom && r < ncTop)
            {
                Right[0] = ncLeft;
                Left[1] = ncRight;
                Right[1] = w->ClientX + w->ClientWidth;
                Count = 2;
            }
            for (Index = 0; Index < Count; ++Index)
            {
                LONG Start = Left[Index] - srcx0, End = Right[Index] - srcx0;

                if (Start < 0) Start = 0;
                if (End > width) End = width;
                if (Start >= End)
                    continue;
                bandStart[bandCount] = Start;
                bandEnd[bandCount] = End;
                bandCount++;
            }
        }

        if (!useKey && !useAlpha && !usePixelAlpha && !useBackdrop &&
            (!useCorner || (r >= cornerRows && r < w->cy - cornerRows)) &&
            bandCount == 0 && topEdge == NULL)
        {
            RtlCopyMemory(dstrow, srcrow, (SIZE_T)width * 4);
            continue;
        }

        /* Glass and rounded corners do not make the interior of a normal
         * client translucent. Copy its span without evaluating material,
         * corner coverage and alpha for every pixel during a drag. */
        if (!useKey && !useAlpha && !usePixelAlpha && !useEdge && topEdge == NULL &&
            (!useBackdrop ||
             (w->BackdropRegion == DWM_BACKDROP_REGION_NONCLIENT &&
              r >= ncBottom && r < ncTop)))
        {
            LONG left = useBackdrop ? ncLeft : 0;
            LONG right = useBackdrop ? ncRight : w->cx;
            LONG radius = (LONG)w->CornerRadius;

            if (radius > w->cx / 2) radius = w->cx / 2;
            if (radius > w->cy / 2) radius = w->cy / 2;
            if (useCorner && (r < radius || r >= w->cy - radius))
            {
                if (left < radius) left = radius;
                if (right > w->cx - radius) right = w->cx - radius;
            }
            opaqueStart = left > srcx0 ? left - srcx0 : 0;
            opaqueEnd = right - srcx0;
            if (opaqueEnd > width) opaqueEnd = width;
        }

        if (!useKey && !useAlpha && !usePixelAlpha &&
            w->BackdropType == DWM_BACKDROP_TRANSIENT &&
            (w->BackdropRegion == DWM_BACKDROP_REGION_NONCLIENT ||
             w->BackdropRegion == DWM_BACKDROP_REGION_WINDOW) &&
            w->BackdropOpacity < 255)
        {
            LONG Radius = (LONG)w->CornerRadius;
            LONG Inset = 0;

            if (Radius > w->cx / 2) Radius = w->cx / 2;
            if (Radius > w->cy / 2) Radius = w->cy / 2;
            if (useCorner && (r < Radius || r >= w->cy - Radius))
                Inset = Radius;
            /* The scalar path still handles rounded coverage and the
             * material rim. Interior runs have full coverage. */
            if (useEdge) Inset += DWM_MATERIAL_RIM_REACH;
            if (glassStart < Inset - srcx0) glassStart = Inset - srcx0;
            if (glassEnd > w->cx - Inset - srcx0)
                glassEnd = w->cx - Inset - srcx0;
            if (backdropBase != NULL)
            {
                if (glassStart < directStart) glassStart = directStart;
                if (glassEnd > directEnd) glassEnd = directEnd;
            }
            if (topEdge == NULL &&
                (!useEdge || (r >= Radius + DWM_MATERIAL_RIM_REACH &&
                              r < w->cy - Radius - DWM_MATERIAL_RIM_REACH)))
                glassRun = TRUE;
        }

        x = 0;
next_segment:
        segEnd = band < bandCount ? bandStart[band] : width;
        for (; x < segEnd; x++)
        {
            if (x >= opaqueStart && x < opaqueEnd)
            {
                for (; x < opaqueEnd && x < segEnd; ++x)
                    dstrow[x] = srcrow[x] & 0x00ffffffu;
                --x;
                continue;
            }
            if (glassRun && x >= glassStart && x < glassEnd)
            {
                LONG sourceX = srcx0 + x;
                LONG Limit = glassEnd < segEnd ? glassEnd : segEnd, End;
                ULONG Color = srcrow[x] & 0x00ffffffu, Run = w->BackdropGlass != 0 ? 0xffffffffu : 0x00ffffffu;
                BOOL Material = w->BackdropRegion == DWM_BACKDROP_REGION_WINDOW ||
                                r < ncBottom || r >= ncTop;

                if (!Material && sourceX < ncLeft)
                {
                    Material = TRUE;
                    if (Limit > ncLeft - srcx0) Limit = ncLeft - srcx0;
                }
                if (sourceX >= ncRight) Material = TRUE;
                if (Material)
                {
                    for (End = x + 1; End < Limit; ++End)
                        if ((srcrow[End] & Run) != (srcrow[x] & Run)) break;
                    if (End - x >= 8)
                    {
                        ULONG Near = DwmChannelDistance(Color, backdropKey);
                        ULONG Other = DwmChannelDistance(Color, colorizationKey);
                        ULONG Key = backdropKey, Weight = 0;

                        if (Other < Near && w->BackdropGlass == 0)
                        {
                            Key = colorizationKey;
                        }
                        Weight = DwmMaterialWeight(Color, Key);
                        if (w->BackdropGlass != 0)
                            Weight = DwmThemeGlassWeight(srcrow[x], w->BackdropOpacity, Weight);
                        DwmBlendConstantGlass(dstrow + x, baserow + x,
                                             End - x, Color, backdropKey, colorizationKey,
                                             w->BackdropOpacity, Weight, w->BackdropGlass);
                        if (g_frameStats)
                        {
                            InterlockedExchangeAdd64((volatile LONG64 *)&g_statGlassPixels, End - x);
                            InterlockedExchangeAdd64((volatile LONG64 *)&g_statConstantGlassPixels, End - x);
                            if (Weight == 255)
                                InterlockedExchangeAdd64((volatile LONG64 *)&g_statFullWeightGlassPixels, End - x);
                        }
                        x = End - 1;
                        continue;
                    }
                    /* This interior span has no key, alpha, edge or corner
                     * work. Classify varying source colours in a bounded
                     * batch so the compiler can vectorize the channel math. */
                    End = x + 64;
                    if (End > Limit) End = Limit;
                    DwmBlendGlassSpan(dstrow + x, baserow + x, srcrow + x,
                                      End - x,
                                      backdropKey, colorizationKey,
                                      w->BackdropOpacity, w->BackdropGlass);
                    if (g_frameStats) InterlockedExchangeAdd64((volatile LONG64 *)&g_statGlassPixels, End - x);
                    x = End - 1;
                    continue;
                }
            }
            ULONG s = srcrow[x], d, under, pixelAlpha = 255, sourceScale = 255, cornerAlpha = 255;
            LONG sourceX = srcx0 + x;
            BOOL materialPixel = FALSE;
            ULONG materialWeight = 0, materialKey = 0;
            LONG edge = 0;

            if (useCorner)
            {
                cornerAlpha = DwmCornerAlpha(sourceX, r, w->cx, w->cy,
                                             w->CornerRadius);
                s = DwmCornerEdgePixel(pix, w, sourceX, r, s);
            }
            if (topEdge != NULL && sourceX >= cornerRows && sourceX < w->cx - cornerRows)
                s = DwmClientTopEdgePixel(topEdge, w, sourceX, r);
            if (useEdge)
                edge = DwmRimLight(w, sourceX, r, rimEdges);

            if (useKey && (s & 0x00FFFFFFu) == key)
                continue;
            if (useBackdrop)
            {
                if (w->BackdropRegion == DWM_BACKDROP_REGION_WINDOW ||
                    sourceX < ncLeft ||
                    sourceX >= ncRight ||
                    r < ncBottom ||
                    r >= ncTop)
                {
                    ULONG Near = DwmChannelDistance(s, backdropKey);
                    ULONG Other = DwmChannelDistance(s, colorizationKey);

                    materialKey = backdropKey;
                    if (Other < Near && w->BackdropGlass == 0)
                    {
                        Near = Other;
                        materialKey = colorizationKey;
                    }
                    if (Near == 0)
                    {
                        materialPixel = TRUE;
                        materialWeight = 255;
                    }
                    else
                    {
                        materialWeight = DwmMaterialWeight(s, materialKey);
                    }
                    if (w->BackdropGlass != 0)
                        materialWeight = DwmThemeGlassWeight(s, w->BackdropOpacity, materialWeight);
                }
            }
            if (usePixelAlpha)
                pixelAlpha = (s >> 24) & 0xffu;

            under = backdropBase != NULL && (useAlpha || (x >= directStart && x < directEnd)) ?
                    baserow[x] : dstrow[x];
            d = useAlpha ? dstrow[x] : under;
            if (materialPixel &&
                (w->BackdropType == DWM_BACKDROP_MAIN ||
                 w->BackdropType == DWM_BACKDROP_TABBED) &&
                wallpaperrow != NULL)
            {
                ULONG base = wallpaperrow[x];
                ULONG opacity = w->BackdropOpacity;
                ULONG inverse = 255u - opacity;

                s = ((((s >> 16) & 0xFFu) * opacity +
                      ((base >> 16) & 0xFFu) * inverse) / 255u << 16) |
                    ((((s >> 8) & 0xFFu) * opacity +
                      ((base >> 8) & 0xFFu) * inverse) / 255u << 8) |
                    (((s & 0xFFu) * opacity +
                      (base & 0xFFu) * inverse) / 255u);
            }
            else if (materialWeight != 0)
            {
                ULONG Shift = (255u - w->BackdropOpacity) * materialWeight / 255u;
                ULONG glass = DwmWindowGlassPixel(w->BackdropGlass, under, backdropKey, colorizationKey);
                LONG sr = (LONG)((s >> 16) & 0xFFu);
                LONG sg = (LONG)((s >> 8) & 0xFFu);
                LONG sb = (LONG)(s & 0xFFu);

                sr += ((LONG)((glass >> 16) & 0xFFu) -
                       (LONG)((backdropKey >> 16) & 0xFFu)) * (LONG)Shift / 255;
                sg += ((LONG)((glass >> 8) & 0xFFu) -
                       (LONG)((backdropKey >> 8) & 0xFFu)) * (LONG)Shift / 255;
                sb += ((LONG)(glass & 0xFFu) -
                       (LONG)(backdropKey & 0xFFu)) * (LONG)Shift / 255;
                sr += DwmThemeGlassTint(w->BackdropGlass, colorizationKey, backdropKey, 16, w->BackdropOpacity,
                                        materialWeight);
                sg += DwmThemeGlassTint(w->BackdropGlass, colorizationKey, backdropKey, 8, w->BackdropOpacity,
                                        materialWeight);
                sb += DwmThemeGlassTint(w->BackdropGlass, colorizationKey, backdropKey, 0, w->BackdropOpacity,
                                        materialWeight);
                if (sr < 0) sr = 0; else if (sr > 255) sr = 255;
                if (sg < 0) sg = 0; else if (sg > 255) sg = 255;
                if (sb < 0) sb = 0; else if (sb > 255) sb = 255;
                s = ((ULONG)sr << 16) | ((ULONG)sg << 8) | (ULONG)sb;
            }
            if (edge != 0)
                s = DwmRimPixel(s, edge);
            if (useAlpha)
            {
                pixelAlpha = pixelAlpha * a / 255u;
                sourceScale = sourceScale * a / 255u;
            }
            if (useCorner)
            {
                pixelAlpha = pixelAlpha * cornerAlpha / 255u;
                sourceScale = sourceScale * cornerAlpha / 255u;
            }
            if (pixelAlpha == 0)
                continue;
            if (pixelAlpha == 255)
            {
                dstrow[x] = s & 0x00ffffffu;
                continue;
            }
            {
                ULONG inverse = 255u - pixelAlpha;
                ULONG sourceWeight = usePremultiplied ? sourceScale : pixelAlpha;
                dstrow[x] =
                    ((((s >> 16) & 0xFFu) * sourceWeight +
                      ((d >> 16) & 0xFFu) * inverse) / 255u << 16) |
                    ((((s >> 8) & 0xFFu) * sourceWeight +
                      ((d >> 8) & 0xFFu) * inverse) / 255u << 8) |
                    (((s & 0xFFu) * sourceWeight +
                      (d & 0xFFu) * inverse) / 255u);
            }
        }
        if (band < bandCount)
        {
            DwmBlendFrameBand(dstrow + bandStart[band],
                              (backdropBase != NULL ? baserow : dstrow) + bandStart[band],
                              srcrow + bandStart[band],
                              wallpaperrow != NULL ? wallpaperrow + bandStart[band] : NULL,
                              bandEnd[band] - bandStart[band], srcx0 + bandStart[band], r,
                              w, useBackdrop,
                              backdropKey, colorizationKey, frameKey,
                              frameButtons, frameAlpha, topEdge, cornerRows, rimEdges);
            x = bandEnd[band];
            band++;
            goto next_segment;
        }
    }
}

/* Find one opaque cover, inset by the sampling reach of every intervening
 * blur. A skipped lower pixel can only affect pixels inside this cover before
 * its opaque client overwrites them. Keep shadows and blur passes intact. */
static BOOL
DwmFindOpaqueCover(const DWM_WIN *Windows, ULONG Count, ULONG Index,
                   LONG ClipLeft, LONG ClipTop, LONG ClipRight, LONG ClipBottom,
                   RECTL *Result)
{
    LONGLONG Reach = 0, BestArea = 0;
    LONG FilterReach = 2 * (((DwmBlurRadius() + 1) / 2) * DWM_BLUR_PASSES + 2);
    ULONG Above;

    /* GPU blur has its own sampling footprint. Use the uncropped path while
     * calibrating or using that filter. */
    if ((g_blurUseGpu != 0 || g_blurLargeUseGpu != 0) &&
        DwmGpuIsActive())
        return FALSE;
    for (Above = Index + 1; Above < Count; ++Above)
    {
        const DWM_WIN *Cover = &Windows[Above];
        LONGLONG Left = 0, Top = 0, Right = Cover->cx, Bottom = Cover->cy;
        LONGLONG X = (LONGLONG)Cover->x - g_originX;
        LONGLONG Y = (LONGLONG)Cover->y - g_originY;
        LONGLONG Radius = Cover->CornerRadius, Area;
        BOOL Backdrop = Cover->BackdropType >= DWM_BACKDROP_MAIN &&
                        Cover->BackdropType <= DWM_BACKDROP_TABBED &&
                        Cover->BackdropRegion != 0;

        if (Cover->AnimFlags != 0)
            return FALSE;
        if (Cover->BlurFlags & DWM_BLUR_ENABLE)
            Reach += FilterReach;
        if (Cover->BackdropType == DWM_BACKDROP_TRANSIENT &&
            Cover->BackdropRegion != 0 &&
            !(Cover->BlurFlags & DWM_BLUR_DISABLE_FILTER))
            Reach += FilterReach;
        if (!DwmWindowHasBase(Cover))
            continue;
        if (Cover->cx <= 0 || Cover->cy <= 0 ||
            (Cover->LayerFlags & (DWM_LWA_COLORKEY | DWM_WINDOW_SHAPED)) ||
            ((Cover->LayerFlags & DWM_LWA_ALPHA) && Cover->Alpha < 255) ||
            (Cover->LayerFlags & DWM_WINDOW_PREMULTIPLIED_ALPHA) ||
            (Cover->BlurFlags & DWM_BLUR_ENABLE))
            continue;
        if (Backdrop || (Cover->LayerFlags & DWM_WINDOW_FRAME_ALPHA))
        {
            if (Backdrop && Cover->BackdropRegion != DWM_BACKDROP_REGION_NONCLIENT)
                continue;
            Left = DwmBackdropNcLeft(Cover);
            Top = DwmBackdropNcBottom(Cover);
            Right = DwmBackdropInteriorRight(Cover);
            Bottom = DwmBackdropInteriorBottom(Cover);
        }
        if (Radius > Cover->cx / 2) Radius = Cover->cx / 2;
        if (Radius > Cover->cy / 2) Radius = Cover->cy / 2;
        if (Left < Radius) Left = Radius;
        if (Top < Radius) Top = Radius;
        if (Right > Cover->cx - Radius) Right = Cover->cx - Radius;
        if (Bottom > Cover->cy - Radius) Bottom = Cover->cy - Radius;
        Left += X + Reach; Top += Y + Reach;
        Right += X - Reach; Bottom += Y - Reach;
        if (Left < ClipLeft) Left = ClipLeft;
        if (Top < ClipTop) Top = ClipTop;
        if (Right > ClipRight) Right = ClipRight;
        if (Bottom > ClipBottom) Bottom = ClipBottom;
        if (Right <= Left || Bottom <= Top)
            continue;
        if (DwmCaptureReads(Windows, Index + 1, Above, Left, Top, Right, Bottom))
            continue;
        Area = (Right - Left) * (Bottom - Top);
        if (Area > BestArea)
        {
            Result->left = (LONG)Left; Result->top = (LONG)Top;
            Result->right = (LONG)Right; Result->bottom = (LONG)Bottom;
            BestArea = Area;
        }
    }
    return BestArea != 0;
}

#define DWM_BLIT_MAX_WORKERS 7
#define DWM_BLIT_PARALLEL_PIXELS 65536
#define DWM_BLIT_BAND_ROWS 16

typedef struct _DWM_BLIT_JOB
{
    ULONG *Composition;
    LONG Width;
    LONG Left, Top, Right, Bottom;
    const BYTE *Pixels;
    const ULONG *Wallpaper;
    const ULONG *BackdropBase;
    const DWM_WIN *Window;
    const ULONG *FrameButtons[DWM_CAPTION_BUTTONS];
    LONG BandRows;
    LONG Bands;
    volatile LONG NextBand;
    volatile LONG Active;
} DWM_BLIT_JOB;

static HANDLE g_blitThreads[DWM_BLIT_MAX_WORKERS];
static ULONG g_blitWorkers;
static HANDLE g_blitStart;
static HANDLE g_blitDone;
static DWM_BLIT_JOB *g_blitJob;
static volatile LONG g_blitStop;

static BOOL
DwmBlitRunBands(DWM_BLIT_JOB *Job)
{
    LONG Band;

    while ((Band = InterlockedIncrement(&Job->NextBand) - 1) < Job->Bands)
    {
        LONG Top = Job->Top + Band * Job->BandRows;
        LONG Bottom = Top + Job->BandRows;

        if (Bottom > Job->Bottom)
            Bottom = Job->Bottom;
        DwmBlitWindow(Job->Composition, Job->Width, Job->Left, Top,
                      Job->Right, Bottom, Job->Pixels, Job->Wallpaper,
                      Job->BackdropBase, Job->Window, Job->FrameButtons);
    }
    return InterlockedDecrement(&Job->Active) == 0;
}

static DWORD WINAPI
DwmBlitWorker(LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);

    for (;;)
    {
        if (WaitForSingleObject(g_blitStart, INFINITE) != WAIT_OBJECT_0 ||
            g_blitStop)
            return 0;
        if (DwmBlitRunBands(g_blitJob))
            SetEvent(g_blitDone);
    }
}

static void
DwmBlitStartWorkers(void)
{
    SYSTEM_INFO Info;
    ULONG Count, Index;

    GetSystemInfo(&Info);
    Count = Info.dwNumberOfProcessors > 1 ? Info.dwNumberOfProcessors - 1 : 0;
    if (Count > DWM_BLIT_MAX_WORKERS)
        Count = DWM_BLIT_MAX_WORKERS;
    if (Count == 0)
        return;

    g_blitStop = FALSE;
    g_blitStart = CreateSemaphoreW(NULL, 0, DWM_BLIT_MAX_WORKERS, NULL);
    g_blitDone = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (g_blitStart == NULL || g_blitDone == NULL)
    {
        if (g_blitStart != NULL)
            CloseHandle(g_blitStart);
        if (g_blitDone != NULL)
            CloseHandle(g_blitDone);
        g_blitStart = g_blitDone = NULL;
        return;
    }
    for (Index = 0; Index < Count; ++Index)
    {
        g_blitThreads[Index] = CreateThread(NULL, 0, DwmBlitWorker, NULL, 0, NULL);
        if (g_blitThreads[Index] == NULL)
            break;
    }
    g_blitWorkers = Index;
}

static void
DwmBlitStopWorkers(void)
{
    ULONG Index;

    if (g_blitWorkers != 0)
    {
        g_blitStop = TRUE;
        ReleaseSemaphore(g_blitStart, (LONG)g_blitWorkers, NULL);
        WaitForMultipleObjects(g_blitWorkers, g_blitThreads, TRUE, INFINITE);
        for (Index = 0; Index < g_blitWorkers; ++Index)
            CloseHandle(g_blitThreads[Index]);
        g_blitWorkers = 0;
    }
    if (g_blitStart != NULL)
        CloseHandle(g_blitStart);
    if (g_blitDone != NULL)
        CloseHandle(g_blitDone);
    g_blitStart = g_blitDone = NULL;
}

static void
DwmBlitWindowBands(ULONG *Composition, LONG Width,
                   LONG Left, LONG Top, LONG Right, LONG Bottom,
                   const BYTE *Pixels, const ULONG *Wallpaper,
                   const ULONG *BackdropBase, const DWM_WIN *Window)
{
    LONGLONG WindowLeft = (LONGLONG)Window->x - g_originX;
    LONGLONG WindowTop = (LONGLONG)Window->y - g_originY;
    LONGLONG RowTop = WindowTop > Top ? WindowTop : Top;
    LONGLONG RowBottom = WindowTop + Window->cy < Bottom ? WindowTop + Window->cy : Bottom;
    LONGLONG ColumnLeft = WindowLeft > Left ? WindowLeft : Left;
    LONGLONG ColumnRight = WindowLeft + Window->cx < Right ? WindowLeft + Window->cx : Right;
    DWM_BLIT_JOB Job;
    LONG Rows, Wake;
    ULONG Button;

    if (g_blitWorkers == 0 || RowBottom <= RowTop || ColumnRight <= ColumnLeft ||
        (RowBottom - RowTop) * (ColumnRight - ColumnLeft) < DWM_BLIT_PARALLEL_PIXELS ||
        RowBottom - RowTop < 2 * DWM_BLIT_BAND_ROWS)
    {
        DwmBlitWindow(Composition, Width, Left, Top, Right, Bottom,
                      Pixels, Wallpaper, BackdropBase, Window, NULL);
        return;
    }

    Rows = (LONG)(RowBottom - RowTop);
    Job.Composition = Composition;
    Job.Width = Width;
    Job.Left = Left;
    Job.Top = (LONG)RowTop;
    Job.Right = Right;
    Job.Bottom = (LONG)RowBottom;
    Job.Pixels = Pixels;
    Job.Wallpaper = Wallpaper;
    Job.BackdropBase = BackdropBase;
    Job.Window = Window;
    for (Button = 0; Button < DWM_CAPTION_BUTTONS; ++Button)
        Job.FrameButtons[Button] = (Window->LayerFlags & DWM_WINDOW_FRAME_ALPHA) ?
            DwmFrameButtonImage(Window, Button, DwmFrameButtonBackground(Window, Pixels, Button)) : NULL;
    Job.Bands = (LONG)(g_blitWorkers + 1) * 4;
    if (Job.Bands > Rows / DWM_BLIT_BAND_ROWS)
        Job.Bands = Rows / DWM_BLIT_BAND_ROWS;
    Job.BandRows = (Rows + Job.Bands - 1) / Job.Bands;
    Job.Bands = (Rows + Job.BandRows - 1) / Job.BandRows;
    Wake = Job.Bands - 1;
    if (Wake > (LONG)g_blitWorkers)
        Wake = (LONG)g_blitWorkers;
    Job.NextBand = 0;
    Job.Active = Wake + 1;
    g_blitJob = &Job;
    if (!ReleaseSemaphore(g_blitStart, Wake, NULL))
        Job.Active = 1;
    if (!DwmBlitRunBands(&Job))
        WaitForSingleObject(g_blitDone, INFINITE);
}

static void
DwmBlitWindowVisible(ULONG *Composition, LONG Width,
                     LONG Left, LONG Top, LONG Right, LONG Bottom,
                     const BYTE *Pixels, const ULONG *Wallpaper,
                     const ULONG *BackdropBase, const DWM_WIN *Window,
                     const RECTL *Cover)
{
    if (Cover == NULL)
    {
        DwmBlitWindowBands(Composition, Width, Left, Top, Right, Bottom,
                           Pixels, Wallpaper, BackdropBase, Window);
        return;
    }
    DwmBlitWindowBands(Composition, Width, Left, Top, Right, Cover->top,
                       Pixels, Wallpaper, BackdropBase, Window);
    DwmBlitWindowBands(Composition, Width, Left, Cover->bottom, Right, Bottom,
                       Pixels, Wallpaper, BackdropBase, Window);
    DwmBlitWindowBands(Composition, Width, Left, Cover->top, Cover->left, Cover->bottom,
                       Pixels, Wallpaper, BackdropBase, Window);
    DwmBlitWindowBands(Composition, Width, Cover->right, Cover->top, Right, Cover->bottom,
                       Pixels, Wallpaper, BackdropBase, Window);
}

static void
DwmBlitWindowShaped(const DWM_WIN *Shape, ULONG *Composition, LONG Width,
                    LONG Left, LONG Top, LONG Right, LONG Bottom,
                    const BYTE *Pixels, const ULONG *Wallpaper,
                    const ULONG *BackdropBase, const DWM_WIN *Window,
                    const RECTL *Cover)
{
    RECT Clip = {Left, Top, Right, Bottom}, Part;
    ULONG Index;

    for (Index = 0; DwmWindowShapeClip(Shape, Index, &Clip, g_originX, g_originY, &Part); ++Index)
    {
        if (!IsRectEmpty(&Part))
            DwmBlitWindowVisible(Composition, Width, Part.left, Part.top, Part.right, Part.bottom,
                                 Pixels, Wallpaper, BackdropBase, Window, Cover);
    }
}

#define DWM_ANIM_TAPS 4

static LONG *g_animCols;
static SIZE_T g_animColCount;

static BOOL
DwmEnsureAnimColumns(LONG Width)
{
    LONG *Cols;
    SIZE_T Count = (SIZE_T)Width * 3;

    if (Width <= 0)
        return FALSE;
    if (g_animCols != NULL && g_animColCount == Count)
        return TRUE;
    Cols = VirtualAlloc(NULL, Count * sizeof(LONG), MEM_COMMIT | MEM_RESERVE,
                        PAGE_READWRITE);
    if (Cols == NULL)
        return FALSE;
    if (g_animCols != NULL)
        VirtualFree(g_animCols, 0, MEM_RELEASE);
    g_animCols = Cols;
    g_animColCount = Count;
    return TRUE;
}

static ULONG
DwmCoverPixel(ULONG Prior, ULONG Pixel, ULONG Cover)
{
    ULONG Inverse = 255u - Cover;

    return ((((Pixel >> 16) & 0xFFu) * Cover + ((Prior >> 16) & 0xFFu) * Inverse) / 255u << 16) |
           ((((Pixel >> 8) & 0xFFu) * Cover + ((Prior >> 8) & 0xFFu) * Inverse) / 255u << 8) |
           (((Pixel & 0xFFu) * Cover + (Prior & 0xFFu) * Inverse) / 255u);
}

static void
DwmBlitScaled(ULONG *comp, LONG scrW,
              LONG clipL, LONG clipT, LONG clipR, LONG clipB,
              const BYTE *pix, LONG srcCx, LONG srcCy, ULONG srcStride,
              LONG dstX, LONG dstY, LONG dstCx, LONG dstCy, ULONG alpha,
              const DWM_WIN *material, const ULONG *backdropBase,
              ULONG cornerRadius)
{
    static const ULONG TapRecip[DWM_ANIM_TAPS * DWM_ANIM_TAPS + 1] =
    {
        0, 65536, 32768, 21846, 16384, 13108, 10923, 9363, 8192,
        7282, 6554, 5958, 5462, 5042, 4682, 4370, 4096
    };
    LONG y, x, y0, y1, x0, x1;
    LONG *sx0Tab, *sx1Tab, *stepXTab;
    ULONG matKey = 0xFFFFFFFFu, matKey2 = 0xFFFFFFFFu, matOpacity = 255;
    BOOL matWholeWindow = FALSE;
    BOOL premultiplied = material != NULL &&
                         (material->LayerFlags & DWM_WINDOW_PREMULTIPLIED_ALPHA) != 0;
    LONG matCx0 = 0, matCy0 = 0, matCx1 = 0, matCy1 = 0;
    ULONG lastColor = 0xFFFFFFFFu, lastKey = 0, lastWeight = 0;
    BOOL useFrame = material != NULL && (material->LayerFlags & DWM_WINDOW_FRAME_ALPHA) != 0;
    ULONG frameKey = 0, button;
    BOOL frameContent = FALSE;
    RECTL frameInterior = { 0, 0, 0, 0 };
    const ULONG *frameButtons[DWM_CAPTION_BUTTONS] = { NULL };

    if (useFrame)
    {
        frameKey = DwmFrameKey(material);
        DwmFrameInterior(material, &frameInterior);
        for (button = 0; button < DWM_CAPTION_BUTTONS; ++button)
            frameButtons[button] = DwmFrameButtonImage(material, button,
                                                       srcCx == material->cx && srcStride == material->Stride ?
                                                       DwmFrameButtonBackground(material, pix, button) : frameKey);
    }

    if (material != NULL &&
        material->BackdropType >= DWM_BACKDROP_MAIN &&
        material->BackdropType <= DWM_BACKDROP_TABBED &&
        material->BackdropRegion != 0)
    {
        ULONG c = material->BackdropColor;

        matWholeWindow =
            (material->BackdropRegion == DWM_BACKDROP_REGION_WINDOW);
        matCx0 = DwmBackdropNcLeft(material);
        matCy0 = DwmBackdropNcBottom(material);
        matCx1 = DwmBackdropInteriorRight(material);
        matCy1 = DwmBackdropInteriorBottom(material);

        matKey = ((c & 0xFFu) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFFu);
        c = material->BackdropColorization;
        matKey2 = ((c & 0xFFu) << 16) | (c & 0xFF00u) | ((c >> 16) & 0xFFu);
        matOpacity = material->BackdropOpacity;
    }

    if (pix == NULL || srcCx <= 0 || srcCy <= 0 || dstCx <= 0 || dstCy <= 0 ||
        alpha == 0)
        return;
    if ((ULONG)srcCx > ((ULONG)-1) / sizeof(ULONG) ||
        srcStride < (ULONG)srcCx * sizeof(ULONG))
        return;

    y0 = (dstY < clipT) ? clipT : dstY;
    y1 = (dstY + dstCy > clipB) ? clipB : dstY + dstCy;
    x0 = (dstX < clipL) ? clipL : dstX;
    x1 = (dstX + dstCx > clipR) ? clipR : dstX + dstCx;
    if (y1 <= y0 || x1 <= x0)
        return;
    if (!DwmEnsureAnimColumns(scrW))
        return;
    sx0Tab = g_animCols;
    sx1Tab = g_animCols + scrW;
    stepXTab = g_animCols + 2 * (SIZE_T)scrW;

    for (x = x0; x < x1; x++)
    {
        LONG sx0 = (LONG)(((LONGLONG)(x - dstX) * srcCx) / dstCx);
        LONG sx1 = (LONG)(((LONGLONG)(x - dstX + 1) * srcCx) / dstCx);
        LONG stepX;

        if (sx1 <= sx0) sx1 = sx0 + 1;
        if (sx1 > srcCx) sx1 = srcCx;
        stepX = (sx1 - sx0 + DWM_ANIM_TAPS - 1) / DWM_ANIM_TAPS;
        if (stepX < 1) stepX = 1;
        sx0Tab[x] = sx0;
        sx1Tab[x] = sx1;
        stepXTab[x] = stepX;
    }

    for (y = y0; y < y1; y++)
    {
        ULONG *dstrow = comp + (SIZE_T)y * scrW;
        LONG sy0 = (LONG)(((LONGLONG)(y - dstY) * srcCy) / dstCy);
        LONG sy1 = (LONG)(((LONGLONG)(y - dstY + 1) * srcCy) / dstCy);
        LONG stepY;
        BOOL cornerRow = cornerRadius != 0 &&
                         (y - dstY < (LONG)cornerRadius ||
                          y - dstY >= dstCy - (LONG)cornerRadius);
        const ULONG *glassRow = NULL;

        if (sy1 <= sy0) sy1 = sy0 + 1;
        if (sy1 > srcCy) sy1 = srcCy;
        stepY = (sy1 - sy0 + DWM_ANIM_TAPS - 1) / DWM_ANIM_TAPS;
        if (stepY < 1) stepY = 1;
        if (!cornerRow && !premultiplied && alpha >= 255 &&
            matWholeWindow && sy1 - sy0 <= stepY &&
            material->BackdropType == DWM_BACKDROP_TRANSIENT)
            glassRow = (const ULONG *)(pix + (SIZE_T)sy0 * srcStride);

        for (x = x0; x < x1; x++)
        {
            LONG sx0 = sx0Tab[x], sx1 = sx1Tab[x], stepX = stepXTab[x];
            LONG sy, sx;
            ULONG taps = 0, rb = 0, g = 0, sourceAlpha = 0, s, d, inverse, recip;
            ULONG cover = 255, prior = dstrow[x];

            if (cornerRow)
            {
                cover = DwmCornerAlpha(x - dstX, y - dstY, dstCx, dstCy, cornerRadius);
                if (cover == 0)
                    continue;
            }

            if (sy1 - sy0 <= stepY && sx1 - sx0 <= stepX)
            {
                ULONG c = ((const ULONG *)(pix + (SIZE_T)sy0 * srcStride))[sx0];

                s = c & 0x00FFFFFFu;
                sourceAlpha = c >> 24;
                recip = 65536u;
            }
            else
            {
                for (sy = sy0; sy < sy1; sy += stepY)
                {
                    const ULONG *srcrow =
                        (const ULONG *)(pix + (SIZE_T)sy * srcStride);

                    for (sx = sx0; sx < sx1; sx += stepX)
                    {
                        ULONG c = srcrow[sx];

                        rb += c & 0xFF00FFu;
                        g += c & 0xFF00u;
                        sourceAlpha += c >> 24;
                        taps++;
                    }
                }
                if (taps == 0)
                    continue;
                recip = (taps <= DWM_ANIM_TAPS * DWM_ANIM_TAPS) ? TapRecip[taps]
                                                                : 65536u / taps;
                s = ((((rb >> 16) & 0xFFFFu) * recip >> 16) << 16) |
                    ((((g >> 8) & 0xFFFFu) * recip >> 16) << 8) |
                    ((rb & 0xFFFFu) * recip >> 16);
            }
            frameContent = FALSE;
            if (useFrame &&
                sx0 >= material->ClientX && sy0 >= material->ClientY &&
                sx0 < material->ClientX + material->ClientWidth &&
                sy0 < material->ClientY + material->ClientHeight &&
                (sx0 < frameInterior.left || sy0 < frameInterior.top ||
                 sx0 >= frameInterior.right || sy0 >= frameInterior.bottom))
            {
                ULONG frameInverse = 255u - min(255u, sourceAlpha * recip >> 16);
                ULONG f = frameKey, red, green, blue;
                BOOL content = sourceAlpha == 0 && (s & 0x00FFFFFFu) != 0;

                for (button = 0; button < DWM_CAPTION_BUTTONS; ++button)
                {
                    const RECTL *Rect = &material->CaptionButtons[button];

                    if (frameButtons[button] != NULL && sx0 >= Rect->left && sx0 < Rect->right &&
                        sy0 >= Rect->top && sy0 < Rect->bottom)
                    {
                        f = frameButtons[button][(SIZE_T)(sy0 - Rect->top) * (ULONG)(Rect->right - Rect->left) +
                                                 (ULONG)(sx0 - Rect->left)];
                        if (content)
                            s = f;
                        break;
                    }
                }
                frameContent = content;
                if (!content)
                {
                    red = ((s >> 16) & 0xFFu) + ((f >> 16) & 0xFFu) * frameInverse / 255u;
                    green = ((s >> 8) & 0xFFu) + ((f >> 8) & 0xFFu) * frameInverse / 255u;
                    blue = (s & 0xFFu) + (f & 0xFFu) * frameInverse / 255u;

                    s = (min(red, 255u) << 16) | (min(green, 255u) << 8) | min(blue, 255u);
                }
            }
            if (premultiplied)
            {
                ULONG pixelAlpha = (sourceAlpha * recip >> 16) * alpha / 255u;

                if (pixelAlpha == 0)
                    continue;
                if (pixelAlpha == 255 && alpha == 255)
                {
                    dstrow[x] = cover < 255 ? DwmCoverPixel(prior, s, cover) : s;
                    continue;
                }
                d = dstrow[x];
                inverse = 255u - pixelAlpha;
                dstrow[x] =
                    ((((s >> 16) & 0xFFu) * alpha + ((d >> 16) & 0xFFu) * inverse) / 255u << 16) |
                    ((((s >> 8) & 0xFFu) * alpha + ((d >> 8) & 0xFFu) * inverse) / 255u << 8) |
                    (((s & 0xFFu) * alpha + (d & 0xFFu) * inverse) / 255u);
                if (cover < 255)
                    dstrow[x] = DwmCoverPixel(prior, dstrow[x], cover);
                continue;
            }
            if (matKey != 0xFFFFFFFFu && !frameContent &&
                (matWholeWindow ||
                 sx0 < matCx0 || sx0 >= matCx1 ||
                 sy0 < matCy0 || sy0 >= matCy1))
            {
                ULONG Key = lastKey, Weight = lastWeight;

                if (s != lastColor)
                {
                    ULONG Near = DwmChannelDistance(s, matKey);
                    ULONG Other = DwmChannelDistance(s, matKey2);

                    Key = matKey;
                    Weight = 0;
                    if (Other < Near && material->BackdropGlass == 0)
                    {
                        Key = matKey2;
                    }
                    Weight = DwmMaterialWeight(s, Key);
                    lastColor = s;
                    lastKey = Key;
                    lastWeight = Weight;
                }
                if (Weight != 0 && glassRow != NULL && sx1 - sx0 <= stepX)
                {
                    LONG End = x + 1;

                    while (End < x1 && sx1Tab[End] - sx0Tab[End] <= stepXTab[End] &&
                           (glassRow[sx0Tab[End]] & 0x00FFFFFFu) == s)
                        ++End;
                    if (End - x >= 8)
                    {
                        DwmBlendConstantGlass(
                            dstrow + x,
                            (backdropBase != NULL ? backdropBase + (SIZE_T)y * scrW : dstrow) + x,
                            End - x, s, matKey, matKey2, matOpacity, Weight, material->BackdropGlass);
                        x = End - 1;
                        continue;
                    }
                }
                if (Weight != 0)
                {
                    ULONG Shift = (255u - matOpacity) * Weight / 255u;
                    LONG sr = (LONG)((s >> 16) & 0xFFu);
                    LONG sg = (LONG)((s >> 8) & 0xFFu);
                    LONG sb = (LONG)(s & 0xFFu);

                    d = DwmWindowGlassPixel(material->BackdropGlass,
                                            backdropBase != NULL ? backdropBase[(SIZE_T)y * scrW + x] : dstrow[x],
                                            matKey, matKey2);
                    sr += DwmDivideChannel255(((LONG)((d >> 16) & 0xFFu) -
                                               (LONG)((matKey >> 16) & 0xFFu)) * (LONG)Shift);
                    sg += DwmDivideChannel255(((LONG)((d >> 8) & 0xFFu) -
                                               (LONG)((matKey >> 8) & 0xFFu)) * (LONG)Shift);
                    sb += DwmDivideChannel255(((LONG)(d & 0xFFu) -
                                               (LONG)(matKey & 0xFFu)) * (LONG)Shift);
                    sr += DwmThemeGlassTint(material->BackdropGlass, matKey2, matKey, 16, matOpacity, Weight);
                    sg += DwmThemeGlassTint(material->BackdropGlass, matKey2, matKey, 8, matOpacity, Weight);
                    sb += DwmThemeGlassTint(material->BackdropGlass, matKey2, matKey, 0, matOpacity, Weight);
                    if (sr < 0) sr = 0; else if (sr > 255) sr = 255;
                    if (sg < 0) sg = 0; else if (sg > 255) sg = 255;
                    if (sb < 0) sb = 0; else if (sb > 255) sb = 255;
                    s = ((ULONG)sr << 16) | ((ULONG)sg << 8) | (ULONG)sb;
                }
            }
            if (alpha >= 255)
            {
                dstrow[x] = cover < 255 ? DwmCoverPixel(prior, s, cover) : s;
                continue;
            }
            d = dstrow[x];
            inverse = 255u - alpha;
            dstrow[x] =
                ((((s >> 16) & 0xFFu) * alpha +
                  ((d >> 16) & 0xFFu) * inverse) / 255u << 16) |
                ((((s >> 8) & 0xFFu) * alpha +
                  ((d >> 8) & 0xFFu) * inverse) / 255u << 8) |
                (((s & 0xFFu) * alpha + (d & 0xFFu) * inverse) / 255u);
            if (cover < 255)
                dstrow[x] = DwmCoverPixel(prior, dstrow[x], cover);
        }
    }
}

static void
DwmBlitWindowAnimated(ULONG *comp, LONG scrW,
                      LONG clipL, LONG clipT, LONG clipR, LONG clipB,
                      const BYTE *pix, const BYTE *dxpix, ULONG dxPitch, const DWM_WIN *w,
                      const ULONG *backdropBase)
{
    LONG dstX = w->AnimX - g_originX;
    LONG dstY = w->AnimY - g_originY;
    LONG drawCx = w->AnimCx, drawCy = w->AnimCy;
    ULONG alpha = 255;

    if (w->cx <= 0 || w->cy <= 0 || w->AnimCx <= 0 || w->AnimCy <= 0)
        return;
    if ((w->LayerFlags & DWM_LWA_ALPHA) && w->Alpha < 255)
        alpha = w->Alpha;
    if (w->AnimFlags == DWM_ANIM_MAXIMIZE)
    {
        drawCx = w->cx;
        drawCy = w->cy;
        clipL = max(clipL, dstX);
        clipT = max(clipT, dstY);
        clipR = min(clipR, dstX + w->AnimCx);
        clipB = min(clipB, dstY + w->AnimCy);
        if (clipL >= clipR || clipT >= clipB)
            return;
    }

    if (pix != NULL)
    {
        DwmBlitScaled(comp, scrW, clipL, clipT, clipR, clipB,
                      pix, w->cx, w->cy, w->Stride,
                      dstX, dstY, drawCx, drawCy, alpha, w,
                      backdropBase, w->CornerRadius);
    }

    if (dxpix != NULL && w->DxWidth != 0 && w->DxHeight != 0)
    {
        LONG cx = (LONG)((LONGLONG)w->DxDrawWidth * drawCx / w->cx);
        LONG cy = (LONG)((LONGLONG)w->DxDrawHeight * drawCy / w->cy);

        clipL = max(clipL, dstX + (LONG)((LONGLONG)w->DxClip.left * drawCx / w->cx));
        clipT = max(clipT, dstY + (LONG)((LONGLONG)w->DxClip.top * drawCy / w->cy));
        clipR = min(clipR, dstX + (LONG)((LONGLONG)w->DxClip.right * drawCx / w->cx));
        clipB = min(clipB, dstY + (LONG)((LONGLONG)w->DxClip.bottom * drawCy / w->cy));
        if (clipL >= clipR || clipT >= clipB)
            return;
        if (cx < 1) cx = 1;
        if (cy < 1) cy = 1;
        {
            const DWM_WIN *material = NULL;
            DWM_WIN dxWindow;

            if (w->LayerFlags & DWM_WINDOW_DX_PREMULTIPLIED_ALPHA)
            {
                dxWindow = *w;
                dxWindow.LayerFlags &= ~(DWM_WINDOW_FRAME_ALPHA | DWM_LWA_COLORKEY |
                                         DWM_WINDOW_PREMULTIPLIED_ALPHA);
                dxWindow.LayerFlags |= DWM_WINDOW_PREMULTIPLIED_ALPHA;
                dxWindow.BackdropType = 0;
                dxWindow.BackdropRegion = 0;
                dxWindow.BlurFlags = 0;
                material = &dxWindow;
            }
            DwmBlitScaled(comp, scrW, clipL, clipT, clipR, clipB,
                          dxpix, (LONG)w->DxSourceWidth, (LONG)w->DxSourceHeight, dxPitch,
                          dstX + (LONG)((LONGLONG)w->DxClientX * drawCx / w->cx),
                          dstY + (LONG)((LONGLONG)w->DxClientY * drawCy / w->cy),
                          cx, cy, alpha, material, NULL, 0);
        }
    }
}

static void
DwmBlitReplaced(ULONG *comp, LONG scrW,
                LONG clipL, LONG clipT, LONG clipR, LONG clipB,
                const DWM_WIN *w)
{
    DWM_SURFACE *source = NULL;
    LONG dstX = w->AnimX - g_originX;
    LONG dstY = w->AnimY - g_originY;
    ULONG alpha, i;

    if (w->AnimFlags != DWM_ANIM_MAXIMIZE || w->Generation == 0)
        return;
    for (i = 0; source == NULL && i < DWM_VIEW_CACHE_SIZE; i++)
    {
        if (g_views[i].Used && g_views[i].Id == w->SurfaceId &&
            g_views[i].ReplacedBy == w->Generation)
            source = &g_views[i];
    }
    if (source == NULL || source->View == NULL ||
        source->Window.cx <= 0 || source->Window.cy <= 0)
    {
        return;
    }
    source->LastSeenFrame = g_frameSeq;
    alpha = ((source->Window.LayerFlags & DWM_LWA_ALPHA) ? min(source->Window.Alpha, 255u) : 255u) *
            DwmAnimationSourceAlpha(&source->Window, w) / 255u;
    if (alpha == 0)
        return;
    clipL = max(clipL, dstX);
    clipT = max(clipT, dstY);
    clipR = min(clipR, dstX + w->AnimCx);
    clipB = min(clipB, dstY + w->AnimCy);
    if (clipL >= clipR || clipT >= clipB)
        return;
    DwmBlitScaled(comp, scrW, clipL, clipT, clipR, clipB,
                  source->View, source->Window.cx, source->Window.cy, source->Window.Stride,
                  dstX, dstY, source->Window.cx, source->Window.cy, alpha, &source->Window,
                  NULL, source->Window.CornerRadius);
}

static HDC     g_hdcComp;
static HBITMAP g_hbmComp;
static void   *g_compBits;
static ULONGLONG g_qpcPerSecond;
static ULONGLONG g_refreshPeriodQpc;
static ULONGLONG g_lastFrameQpc;

/*
 * Frame accounting.  The compositor's cost is dominated by whole-surface work
 * -- clearing the backdrop, blitting each window, and the final blit to the
 * screen -- all of which scale with the damaged area rather than with the
 * number of effects, so the useful measure is nanoseconds per damaged pixel
 * alongside the wall-clock split between composing and presenting.
 * Set DWM_FRAME_STATS=1 to enable the stage timers and serial reports.
 */
/* Amortize serial output so an enabled diagnostic does not dominate a drag. */
#define DWM_STAT_FRAMES 60
static ULONG g_statFrames;
static ULONG g_statFirstFrames;

static void
DwmStatCounter(LARGE_INTEGER *Counter)
{
    if (g_frameStats)
        QueryPerformanceCounter(Counter);
    else
        Counter->QuadPart = 0;
}

static ULONGLONG g_statBlurTicks;
static ULONGLONG g_statBackdropBlurTicks;
static ULONGLONG g_statShadowTicks;
static ULONGLONG g_statBlitTicks;
static ULONGLONG g_statAnimTicks;
static ULONG g_statWindows;
static ULONGLONG g_statComposeTicks;
static ULONGLONG g_statPresentTicks;
static ULONGLONG g_statBackdropTicks;
static ULONGLONG g_statPixels;
static ULONGLONG g_statFrameMin;
static ULONGLONG g_statFrameMax;
static ULONGLONG g_statFetchTicks;
static ULONGLONG g_statPrepareTicks;
static ULONGLONG g_frameFetchTicks;
static ULONGLONG g_framePrepareTicks;
static ULONGLONG g_statGpuDrawKernel100ns;
static ULONGLONG g_statGpuDrawUser100ns;

typedef struct
{
    ULONGLONG Kernel, User;
    BOOL Valid;
} DWM_THREAD_TIME;

static void
DwmStatThreadTime(DWM_THREAD_TIME *Time)
{
    FILETIME Creation, Exit, Kernel, User;
    Time->Valid = g_frameStats && GetThreadTimes(GetCurrentThread(), &Creation,
                                                &Exit, &Kernel, &User);
    if (Time->Valid)
    {
        Time->Kernel = ((ULONGLONG)Kernel.dwHighDateTime << 32) | Kernel.dwLowDateTime;
        Time->User = ((ULONGLONG)User.dwHighDateTime << 32) | User.dwLowDateTime;
    }
}


static void
DwmFrameStat(ULONGLONG BackdropTicks, ULONGLONG ComposeTicks,
             ULONGLONG PresentTicks, ULONGLONG Pixels)
{
    ULONGLONG Total = BackdropTicks + ComposeTicks + PresentTicks;
    char Message[224];

    if (!g_frameStats)
        return;

    g_statFetchTicks += g_frameFetchTicks;
    g_statPrepareTicks += g_framePrepareTicks;
    g_statBackdropTicks += BackdropTicks;
    g_statComposeTicks += ComposeTicks;
    g_statPresentTicks += PresentTicks;
    g_statPixels += Pixels;
    if (g_statFrames == 0 || Total < g_statFrameMin)
        g_statFrameMin = Total;
    if (Total > g_statFrameMax)
        g_statFrameMax = Total;
    if (g_qpcPerSecond == 0)
        return;

    if (g_statFirstFrames < 4)
    {
        _snprintf(Message, sizeof(Message) - 1,
                  "DWM: frame#%lu %llu us (backdrop %llu, compose %llu, "
                  "present %llu) %llu px\n",
                  (unsigned long)g_statFirstFrames,
                  (Total * 1000000ull) / g_qpcPerSecond,
                  (BackdropTicks * 1000000ull) / g_qpcPerSecond,
                  (ComposeTicks * 1000000ull) / g_qpcPerSecond,
                  (PresentTicks * 1000000ull) / g_qpcPerSecond,
                  Pixels);
        Message[sizeof(Message) - 1] = '\0';
        OutputDebugStringA(Message);

        ++g_statFirstFrames;
    }

    if (++g_statFrames < DWM_STAT_FRAMES)
        return;

    {
        ULONGLONG Us = 1000000ull;
        ULONGLONG Frames = g_statFrames;
        ULONGLONG AllTicks = g_statBackdropTicks + g_statComposeTicks +
                             g_statPresentTicks;

        _snprintf(Message, sizeof(Message) - 1,
                  "DWM: GPU draw CPU avg user %llu us, kernel %llu us over %llu frames\n",
                  g_statGpuDrawUser100ns / (10 * Frames),
                  g_statGpuDrawKernel100ns / (10 * Frames), Frames);
        Message[sizeof(Message) - 1] = '\0';
        OutputDebugStringA(Message);

        _snprintf(Message, sizeof(Message) - 1,
                  "DWM: preparation avg fetch %llu us, backdrop/metadata %llu us, "
                  "render %llu us over %llu frames\n",
                  (g_statFetchTicks * Us) / (g_qpcPerSecond * Frames),
                  (g_statPrepareTicks * Us) / (g_qpcPerSecond * Frames),
                  (AllTicks * Us) / (g_qpcPerSecond * Frames), Frames);
        Message[sizeof(Message) - 1] = '\0';
        OutputDebugStringA(Message);

        _snprintf(Message, sizeof(Message) - 1,
                  "DWM: frame avg %llu us (backdrop %llu, compose %llu, "
                  "present %llu) min %llu max %llu, %llu Mpix, %llu ns/pix\n",
                  (AllTicks * Us) / (g_qpcPerSecond * Frames),
                  (g_statBackdropTicks * Us) / (g_qpcPerSecond * Frames),
                  (g_statComposeTicks * Us) / (g_qpcPerSecond * Frames),
                  (g_statPresentTicks * Us) / (g_qpcPerSecond * Frames),
                  (g_statFrameMin * Us) / g_qpcPerSecond,
                  (g_statFrameMax * Us) / g_qpcPerSecond,
                  g_statPixels / 1048576ull,
                  g_statPixels ? (AllTicks * 1000000000ull) /
                                     (g_qpcPerSecond * g_statPixels) : 0);
        Message[sizeof(Message) - 1] = '\0';
        OutputDebugStringA(Message);

        if (DwmGpuComposeIsActive())
        {
            ULONGLONG Filtered, Reused;
            DwmGpuComposeBlurStats(&Filtered, &Reused);
            _snprintf(Message, sizeof(Message) - 1,
                      "DWM: GPU blur filtered %llu, reused %llu over %llu frames\n",
                      Filtered, Reused, Frames);
            Message[sizeof(Message) - 1] = '\0';
            OutputDebugStringA(Message);
        }

        _snprintf(Message, sizeof(Message) - 1,
                  "DWM: compose split blur %llu, backdrop %llu, shadow %llu, "
                  "blit %llu, anim %llu us/frame over %lu window-visits, glass %llu/%llu px\n",
                  (g_statBlurTicks * Us) / (g_qpcPerSecond * Frames),
                  (g_statBackdropBlurTicks * Us) / (g_qpcPerSecond * Frames),
                  (g_statShadowTicks * Us) / (g_qpcPerSecond * Frames),
                  (g_statBlitTicks * Us) / (g_qpcPerSecond * Frames),
                  (g_statAnimTicks * Us) / (g_qpcPerSecond * Frames),
                  (unsigned long)g_statWindows, g_statGlassPixels, g_statBlitPixels);
        Message[sizeof(Message) - 1] = '\0';
        OutputDebugStringA(Message);

        _snprintf(Message, sizeof(Message) - 1,
                  "DWM: glass constant %llu px, full-weight %llu px of %llu fast px\n",
                  g_statConstantGlassPixels, g_statFullWeightGlassPixels,
                  g_statGlassPixels);
        Message[sizeof(Message) - 1] = '\0';
        OutputDebugStringA(Message);
    }
    {
        char Message[192];
        _snprintf(Message, sizeof(Message) - 1,
                  "DWM: blur split down %llu, filter %llu, finish %llu us/frame, "
                  "backdrop cache %llu full/%llu partial/%llu miss, %llu metadata\n",
                  g_statBlurDownTicks * 1000000ull / (g_qpcPerSecond * g_statFrames),
                  g_statBlurFilterTicks * 1000000ull / (g_qpcPerSecond * g_statFrames),
                  g_statBlurUpTicks * 1000000ull / (g_qpcPerSecond * g_statFrames),
                  g_statBackdropCacheHits, g_statBackdropCachePartials,
                  g_statBackdropCacheMisses, g_statBackdropMetadataHits);
        Message[sizeof(Message) - 1] = '\0';
        OutputDebugStringA(Message);
    }
    g_statBlurDownTicks = g_statBlurFilterTicks = g_statBlurUpTicks = 0;
    g_statBackdropCacheHits = g_statBackdropCachePartials = 0;
    g_statBackdropCacheMisses = 0;
    g_statBackdropMetadataHits = 0;
    g_statFrames = 0;
    g_statBlurTicks = 0;
    g_statBackdropBlurTicks = 0;
    g_statShadowTicks = 0;
    g_statBlitTicks = 0;
    g_statAnimTicks = 0;
    g_statWindows = 0;
    g_statGlassPixels = g_statBlitPixels = 0;
    g_statConstantGlassPixels = g_statFullWeightGlassPixels = 0;
    g_statBackdropTicks = 0;
    g_statComposeTicks = 0;
    g_statPresentTicks = 0;
    g_statPixels = 0;
    g_statFrameMin = 0;
    g_statFrameMax = 0;
    g_statFetchTicks = g_statPrepareTicks = 0;
    g_statGpuDrawKernel100ns = g_statGpuDrawUser100ns = 0;
}
static HDC     g_hdcBackdrop;
static HBITMAP g_hbmBackdrop;
static void   *g_backdropBits;
static BYTE   *g_buf;
static ULONG   g_bufSize;

static BOOL
DwmCreateSurfaces(HDC hdcScreen, LONG W, LONG H)
{
    BITMAPINFO bmi;
    HDC hdcNew;
    HDC hdcBackdropNew;
    HBITMAP hbmNew;
    HBITMAP hbmBackdropNew;
    void *bitsNew = NULL;
    void *backdropBitsNew = NULL;
    BOOL restoreGpu;

    if (W <= 0 || H <= 0 || (ULONG)W > ((ULONG)-1) / sizeof(ULONG) ||
        (ULONG)H > ((ULONG)-1) / ((ULONG)W * sizeof(ULONG)))
        return FALSE;

    hdcNew = CreateCompatibleDC(hdcScreen);
    if (hdcNew == NULL)
        return FALSE;

    RtlZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = W;
    bmi.bmiHeader.biHeight = -H;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    hbmNew = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS, &bitsNew, NULL, 0);
    if (hbmNew == NULL || bitsNew == NULL)
    {
        if (hbmNew != NULL)
            DeleteObject(hbmNew);
        DeleteDC(hdcNew);
        return FALSE;
    }
    if (SelectObject(hdcNew, hbmNew) == NULL)
    {
        DeleteObject(hbmNew);
        DeleteDC(hdcNew);
        return FALSE;
    }

    hdcBackdropNew = CreateCompatibleDC(hdcScreen);
    if (hdcBackdropNew == NULL)
    {
        DeleteDC(hdcNew);
        DeleteObject(hbmNew);
        return FALSE;
    }

    hbmBackdropNew = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS,
                                      &backdropBitsNew, NULL, 0);
    if (hbmBackdropNew == NULL || backdropBitsNew == NULL)
    {
        if (hbmBackdropNew != NULL)
            DeleteObject(hbmBackdropNew);
        DeleteDC(hdcBackdropNew);
        DeleteDC(hdcNew);
        DeleteObject(hbmNew);
        return FALSE;
    }
    if (SelectObject(hdcBackdropNew, hbmBackdropNew) == NULL)
    {
        DeleteObject(hbmBackdropNew);
        DeleteDC(hdcBackdropNew);
        DeleteDC(hdcNew);
        DeleteObject(hbmNew);
        return FALSE;
    }

    if (g_buf == NULL)
    {
        g_bufSize = DWM_FRAME_BYTES;
        g_buf = (BYTE *)VirtualAlloc(NULL, g_bufSize, MEM_COMMIT | MEM_RESERVE,
                                     PAGE_READWRITE);
        if (g_buf == NULL)
        {
            DeleteDC(hdcBackdropNew);
            DeleteObject(hbmBackdropNew);
            DeleteDC(hdcNew);
            DeleteObject(hbmNew);
            return FALSE;
        }
    }

    /* Allocate every replacement before retiring the old output. The GPU
     * canvas and wallpaper use that output's dimensions; they must stop
     * reading before either CPU bitmap is replaced by a different size. */
    restoreGpu = DwmGpuComposeIsActive();
    if (restoreGpu && !DwmGpuComposeResize(W, H))
        DwmGpuComposeShutdown();

    if (g_hdcComp != NULL)
        DeleteDC(g_hdcComp);
    if (g_hbmComp != NULL)
        DeleteObject(g_hbmComp);
    if (g_hdcBackdrop != NULL)
        DeleteDC(g_hdcBackdrop);
    if (g_hbmBackdrop != NULL)
        DeleteObject(g_hbmBackdrop);
    g_hdcComp = hdcNew;
    g_hbmComp = hbmNew;
    g_compBits = bitsNew;
    g_hdcBackdrop = hdcBackdropNew;
    g_hbmBackdrop = hbmBackdropNew;
    g_backdropBits = backdropBitsNew;

    g_W = W;
    g_H = H;
    if (restoreGpu && !DwmGpuComposeInitialize(W, H))
    {
        /* Registration has immutable geometry. Recreate the Direct3D carrier
         * and its source claim together; the main loop keeps the last scanout
         * visible until the complete WDDM chain can be created again. */
        DwmGpuComposeShutdown();
        DwmLog("DWM: Direct3D output recreation deferred\n");
    }
    return TRUE;
}

static BOOL g_composeDetached;

static void
DwmComposeLoop(HANDLE hStopEvent)
{
    LARGE_INTEGER stgA = {{0}};
    LARGE_INTEGER stgB = {{0}};
    LARGE_INTEGER statFrameStart = {{0}};
    LARGE_INTEGER statFetchStart = {{0}};
    LARGE_INTEGER statFetchEnd = {{0}};
    DWM_THREAD_TIME statDrawCpuStart, statDrawCpuEnd;
    LARGE_INTEGER statBackdropEnd = {{0}};
    LARGE_INTEGER statComposeEnd = {{0}};
    LARGE_INTEGER statPresentEnd = {{0}};
    HDC hdcScreen = GetDC(NULL);
    DWM_ATTACH att;
    HANDLE hWake;
    HANDLE hConnection;
    HWND SettingsWindow;
    DWM_SETTINGS Settings = {DWM_EFFECT_ALL, FALSE, DwmGpuComposeIsActive};
    BOOL forceFull = TRUE;
    BOOL pointerChanged;
    ULONG screenRead = 0;
    ULONG screenCaptureProbes = 0;
    LONG screenMirrorNeeded = 0;
    BOOL gpuDeferred = FALSE;
    BOOL occludedService = FALSE;
    DWORD gpuLastOutputCheck = 0;
    DWORD gpuRetryLast = GetTickCount();
    ULONG gpuRetryFailures = 0;
    WCHAR primaryOutput[CCHDEVICENAME] = L"";
    LONG vw, vh, primW, primH;
    ULONG ViewIndex;

    if (hdcScreen == NULL)
    {
        DwmLog("DWM: screen DC unavailable\n");
        return;
    }

    primW = GetSystemMetrics(SM_CXSCREEN);
    primH = GetSystemMetrics(SM_CYSCREEN);
    vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    g_originX = GetSystemMetrics(SM_XVIRTUALSCREEN);
    g_originY = GetSystemMetrics(SM_YVIRTUALSCREEN);
    if (vw <= 0 || vh <= 0)
    {
        vw = (primW > 0) ? primW : 800;
        vh = (primH > 0) ? primH : 600;
        g_originX = g_originY = 0;
    }

    if (!DwmCreateSurfaces(hdcScreen, vw, vh))
    {
        DwmLog("DWM: surface creation failed\n");
        return;
    }
    DwmShadowInit(hdcScreen);

    {
        WCHAR Value[8];
        DWORD Length = GetEnvironmentVariableW(L"DWM_FRAME_STATS", Value,
                                               ARRAYSIZE(Value));
        /* Profiling must not add thread queries or serial traffic by default. */
        g_frameStats = Length == 1 && Value[0] == L'1';
    }

    {
        LARGE_INTEGER Frequency;
        LONG Hz = GetDeviceCaps(hdcScreen, VREFRESH);

        if (QueryPerformanceFrequency(&Frequency) && Frequency.QuadPart > 0)
        {
            g_qpcPerSecond = (ULONGLONG)Frequency.QuadPart;
            if (Hz < 24 || Hz > 480)
                Hz = 60;
            g_refreshPeriodQpc = g_qpcPerSecond / (ULONGLONG)Hz;
        }
    }

    RtlZeroMemory(&att, sizeof(att));
    att.Attach = 1;
    if ((LONG)NtUserCallOneParam((DWORD_PTR)&att, DWM_ROUTINE_ATTACH) < 0)
    {
        DwmLog("DWM: attach refused\n");
        return;
    }
    hWake = att.hWake;
    if (att.hVblank != NULL)
        CloseHandle(att.hVblank);
    if (hWake == NULL)
    {
        DwmLog("DWM: attach refused (no composition on this display stack)\n");
        return;
    }
    if (NtDCompositionCreateConnection(FALSE, hWake, &hConnection) < 0)
    {
        DwmLog("DWM: composition connection creation failed\n");
        RtlZeroMemory(&att, sizeof(att));
        att.Attach = 0;
        (void)NtUserCallOneParam((DWORD_PTR)&att, DWM_ROUTINE_ATTACH);
        CloseHandle(hWake);
        ReleaseDC(NULL, hdcScreen);
        return;
    }

    DwmCreateSessionShutdownEvent();

    /* Registration of the trusted Direct3D swapchain is accepted only after
     * this process has attached as the desktop compositor. OpenGL is a separate
     * ICD contract and is never used to conceal a Direct3D/WDDM failure. */
    if (DwmGpuComposeInitialize(g_W, g_H))
        OutputDebugStringA("DWM: Direct3D composition enabled; GPU copy to scanout\n");

    if (DwmSettingsRead(&Settings.Effects) != ERROR_SUCCESS)
        DwmLog("DWM: could not read effect preferences\n");
    SettingsWindow = DwmSettingsCreateWindow(GetModuleHandleW(NULL), &Settings);
    DwmBlitStartWorkers();

    for (;;)
    {
        PDWM_FRAME_HEADER hdr = (PDWM_FRAME_HEADER)g_buf;
        PDWM_WIN wins;
        PRECTL blurRects;
        LONG st;
        ULONG i;
        MSG message;
        DPT_SCOPE FetchTrace;

        DwmDxReleaseRedirectionMappings();

        /* This thread owns the GPU carrier. Service sent messages even
         * while composition is idle, so broadcasts cannot block Explorer. */
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        DwmSettingsUpdateRemote(&Settings);
        if (Settings.Changed)
        {
            /* A preference change can expose pixels outside ordinary
             * window damage. Rebuild the scene and its cached backdrops. */
            forceFull = TRUE;
            Settings.Changed = FALSE;
        }

        if (WaitForSingleObject(hStopEvent, 0) == WAIT_OBJECT_0)
            break;

        occludedService = FALSE;
        if (gpuDeferred)
        {
            DWORD Elapsed = GetTickCount() - gpuLastOutputCheck;

            /* Keep servicing this thread's windows while an exclusive owner
             * has the output. Dirty notifications must not turn suspension
             * into a render loop; a wake only fetches the frame, which
             * serves pending screen reads, and output availability is tested
             * periodically. */
            if (Elapsed < 200)
            {
                HANDLE WaitHandles[2] = {hStopEvent, hWake};
                DWORD Wait = MsgWaitForMultipleObjects(ARRAYSIZE(WaitHandles), WaitHandles, FALSE,
                                                       200 - Elapsed, QS_ALLINPUT);

                if (Wait == WAIT_OBJECT_0)
                    break;
                if (Wait != WAIT_OBJECT_0 + 1)
                    continue;
                occludedService = TRUE;
            }
        }
        if (gpuDeferred && !occludedService)
        {
            DWM_GPU_RESULT Output;

            Output = DwmGpuComposeCheckOutput();
            gpuLastOutputCheck = GetTickCount();
            if (Output == DWM_GPU_DEFERRED)
            {
                NtUserCallOneParam(DWM_PRESENTED_OCCLUDED, DWM_ROUTINE_PRESENTED);
                continue;
            }
            gpuDeferred = FALSE;
            forceFull = TRUE;
            g_lastFrameQpc = 0;
            if (Output == DWM_GPU_FAILED)
            {
                DwmGpuComposeShutdown();
                if (DwmGpuComposeInitialize(g_W, g_H))
                    DwmLog("DWM: Direct3D device and swapchain recreated\n");
                else
                    DwmLog("DWM: Direct3D output recovery deferred\n");
                continue;
            }
            else
            {
                DwmLog("DWM: GPU output available; repairing the desktop\n");
            }
        }

        if (DwmGpuComposeIsActive())
        {
            gpuRetryFailures = 0;
        }
        else if (DwmGpuRetryDue(GetTickCount(), gpuRetryLast, gpuRetryFailures))
        {
            gpuRetryLast = GetTickCount();
            if (DwmGpuComposeInitialize(g_W, g_H))
            {
                DwmLog("DWM: Direct3D compositor available again\n");
                forceFull = TRUE;
                g_lastFrameQpc = 0;
            }
            else if (gpuRetryFailures < DWM_GPU_RETRY_MAX_DOUBLINGS)
            {
                ++gpuRetryFailures;
            }
        }

        /* Budget from the start of the last frame. Waiting a full refresh
         * period after presentation adds rendering time to every interval. */
        if (g_refreshPeriodQpc != 0 && g_lastFrameQpc != 0)
        {
            LARGE_INTEGER Counter;
            ULONGLONG Elapsed;
            QueryPerformanceCounter(&Counter);
            Elapsed = (ULONGLONG)Counter.QuadPart - g_lastFrameQpc;
            if (Elapsed < g_refreshPeriodQpc)
            {
                DWORD WaitMs = (DWORD)(((g_refreshPeriodQpc - Elapsed) *
                                        1000ull) / g_qpcPerSecond);

                if (WaitMs != 0)
                {
                    if (DwmDxWaitForVBlank())
                    {
                        if (WaitForSingleObject(hStopEvent, 0) == WAIT_OBJECT_0)
                            break;
                    }
                    else if (WaitForSingleObject(hStopEvent, WaitMs) == WAIT_OBJECT_0)
                        break;
                }
            }
        }

        hdr->Magic = DWM_FRAME_MAGIC;
        hdr->BufBytes = g_bufSize;
        DwmPointerSelectPath(hdcScreen);
        hdr->PointerComposed = g_pointer.Composed;
        if (g_pointer.GpuActive && screenMirrorNeeded == 0)
        {
            ExtEscape(hdcScreen, CDD_ESCAPE_MIRROR_NEEDED, 0, NULL,
                      sizeof(screenMirrorNeeded), (LPSTR)&screenMirrorNeeded);
        }
        hdr->ScreenMirror = g_pointer.GpuActive && screenMirrorNeeded != 0;
        hdr->ScreenReadServed = screenRead;

        DwmStatCounter(&statFetchStart);
        FetchTrace = DptBegin(&g_DwmPresentTrace, DPT_FETCH);
        st = (LONG)NtUserCallOneParam((DWORD_PTR)g_buf, DWM_ROUTINE_GETFRAME);
        DptEnd(&g_DwmPresentTrace, FetchTrace, st >= 0, 0);
        DwmStatCounter(&statFetchEnd);
        g_frameFetchTicks = (ULONGLONG)(statFetchEnd.QuadPart - statFetchStart.QuadPart);
        if (st == STATUS_ACCESS_DENIED)
        {
            DwmLog("DWM: composition was detached; attaching again\n");
            g_composeDetached = TRUE;
            break;
        }
        if (st < 0)
        {
            Sleep(50);
            continue;
        }
        if (hdr->Magic == DWM_FRAME_MAGIC && hdr->Held)
        {
            HANDLE WaitHandles[2] = {hStopEvent, hWake};

            if (MsgWaitForMultipleObjects(ARRAYSIZE(WaitHandles), WaitHandles, FALSE, hdr->IdleRetryMs, QS_ALLINPUT) ==
                WAIT_OBJECT_0)
                break;
            continue;
        }

        if (hdr->Magic != DWM_FRAME_MAGIC ||
            hdr->WinArrayBase != DWM_WINARRAY_BASE ||
            hdr->BlurRectArrayBase != DWM_BLURRECTARRAY_BASE ||
            hdr->ShapeRectArrayBase != DWM_SHAPERECTARRAY_BASE ||
            hdr->Count > DWM_MAX_WINDOWS ||
            hdr->BlurRectCount > DWM_MAX_BLUR_RECTS ||
            hdr->ShapeRectCount > DWM_MAX_SHAPE_RECTS ||
            hdr->ScreenW > MAXLONG || hdr->ScreenH > MAXLONG)
        {
            DwmLog("DWM: invalid frame metadata\n");
            Sleep(50);
            continue;
        }

        wins = (PDWM_WIN)(g_buf + hdr->WinArrayBase);
        g_DwmShapeRects = (const RECTL *)(g_buf + hdr->ShapeRectArrayBase);
        g_DwmShapeRectTotal = hdr->ShapeRectCount;
        for (i = 0; i < hdr->Count; ++i)
        {
            if (wins[i].ShapeRectBase > hdr->ShapeRectCount ||
                wins[i].ShapeRectCount > hdr->ShapeRectCount - wins[i].ShapeRectBase)
            {
                wins[i].LayerFlags |= DWM_WINDOW_SHAPED;
                wins[i].ShapeRectCount = 0;
            }
        }
        DwmDxHoldFrames(wins, hdr->Count);
        DwmDxSweepSurfaces(wins, hdr->Count);
        for (i = 0; i < hdr->Count; ++i)
            DwmApplyResizeBorders(&wins[i], (PRECTL)(g_buf + hdr->BlurRectArrayBase), hdr->BlurRectCount);
        DwmGhostIntake(hdr);
        if (DwmGhostFrame(wins, &hdr->Count, hdr->CloseProgress))
            forceFull = TRUE;
        DwmRememberStack(wins, hdr->Count);
        if (DwmShadowConfigure(hdcScreen, hdr->Shadow))
            forceFull = TRUE;
        if ((hdr->GlassClip != 0) != g_glassClip)
        {
            g_glassClip = hdr->GlassClip != 0;
            forceFull = TRUE;
        }

        if ((LONG)hdr->ScreenW != primW || (LONG)hdr->ScreenH != primH)
        {
            LONG newPrimW = (LONG)hdr->ScreenW;
            LONG newPrimH = (LONG)hdr->ScreenH;
            LONG newOriginX = GetSystemMetrics(SM_XVIRTUALSCREEN);
            LONG newOriginY = GetSystemMetrics(SM_YVIRTUALSCREEN);

            vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
            vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            if (vw <= 0 || vh <= 0) { vw = newPrimW; vh = newPrimH; newOriginX = newOriginY = 0; }
            if (newPrimW == 0 || newPrimH == 0 || !DwmCreateSurfaces(hdcScreen, vw, vh))
            {
                Sleep(50);
                continue;
            }
            primW = newPrimW;
            primH = newPrimH;
            g_originX = newOriginX;
            g_originY = newOriginY;
            DwmShadowInit(hdcScreen);
            if (!DwmGpuComposeIsActive() && DwmGpuComposeInitialize(g_W, g_H))
                DwmLog("DWM: native Direct3D compositor available\n");
            g_lastFrameQpc = 0;
            forceFull = TRUE;
            g_pointer.GpuActive = FALSE;
            screenCaptureProbes = 0;
            screenMirrorNeeded = 0;
            continue;
        }

        if (DwmPrimaryOutputChanged(primaryOutput))
        {
            if (DwmGpuComposeOutputMoved())
            {
                DwmGpuComposeShutdown();
                DwmLog("DWM: the desktop moved to an output the Direct3D compositor does not scan out\n");
            }
            gpuRetryFailures = 0;
            gpuRetryLast = GetTickCount();
            if (!DwmGpuComposeIsActive() && DwmGpuComposeInitialize(g_W, g_H))
                DwmLog("DWM: native Direct3D compositor available on the new output\n");
            g_lastFrameQpc = 0;
            forceFull = TRUE;
            g_pointer.GpuActive = FALSE;
            screenCaptureProbes = 0;
            screenMirrorNeeded = 0;
            continue;
        }

        BOOL dcompChanged = FALSE, dcompAnimating = FALSE;
        ULONGLONG dcompBatchSeq = 0;

        DwmVisualTreePull(&dcompBatchSeq, &dcompChanged, &dcompAnimating);
        pointerChanged = DwmPointerUpdate(hdcScreen, hdr);
        screenRead = hdr->ScreenReadRequest;
        if (occludedService)
        {
            /* The fetched damage is redrawn in full once the output returns; an occluded output composes only for a screen read. */
            forceFull = TRUE;
            if (screenRead == 0)
            {
                DwmVisualTreeAcknowledge(dcompBatchSeq);
                continue;
            }
        }
        if (hdr->Dirty == 0 && !hdr->DCompPending && !dcompChanged && !dcompAnimating &&
            !forceFull && !pointerChanged && screenRead == 0)
        {
            HANDLE WaitHandles[2] = {hStopEvent, hWake};

            DwmVisualTreeAcknowledge(dcompBatchSeq);
            if (MsgWaitForMultipleObjects(ARRAYSIZE(WaitHandles), WaitHandles, FALSE,
                                          hdr->IdleRetryMs != 0 ? hdr->IdleRetryMs : INFINITE,
                                          QS_ALLINPUT) == WAIT_OBJECT_0)
                break;
            continue;
        }

        {
            LONG pl, pt, pr, pb;
            LONG cl, ct, cr, cb;
            BOOL completeFrame = TRUE;
            BOOL refreshBackdrop = forceFull || hdr->FullDamage;
            BOOL windowDamage = hdr->DmgR > hdr->DmgL && hdr->DmgB > hdr->DmgT;
            BOOL contentDamage = hdr->ContentR > hdr->ContentL && hdr->ContentB > hdr->ContentT;
            RECT damageParts[4];
            ULONG damagePartCount = 0;

            if (forceFull || hdr->FullDamage ||
                (!windowDamage && !contentDamage && !pointerChanged && screenRead == 0 && !dcompChanged && !dcompAnimating))
            {
                pl = 0; pt = 0; pr = g_W; pb = g_H;
            }
            else
            {
                pl = g_W; pt = g_H; pr = 0; pb = 0;
                if (windowDamage)
                {
                    /* Window damage can move or reveal a shadow. */
                    DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                   (LONGLONG)hdr->DmgL - g_originX - g_shadowMarginLeft,
                                   (LONGLONG)hdr->DmgT - g_originY - g_shadowMarginTop,
                                   (LONGLONG)hdr->DmgR - g_originX + g_shadowMarginRight,
                                   (LONGLONG)hdr->DmgB - g_originY + g_shadowMarginBottom);
                }
                if (contentDamage)
                {
                    DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                   (LONGLONG)hdr->ContentL - g_originX,
                                   (LONGLONG)hdr->ContentT - g_originY,
                                   (LONGLONG)hdr->ContentR - g_originX,
                                   (LONGLONG)hdr->ContentB - g_originY);
                }
                if (dcompChanged || dcompAnimating)
                {
                    for (i = 0; i < hdr->Count; ++i)
                    {
                        if (wins[i].DCompTargetFlags == 0 && !DwmVisualTreeHasWindow(wins[i].WindowHandle))
                            continue;
                        DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                       (LONGLONG)wins[i].x - g_originX,
                                       (LONGLONG)wins[i].y - g_originY,
                                       (LONGLONG)wins[i].x + wins[i].cx - g_originX,
                                       (LONGLONG)wins[i].y + wins[i].cy - g_originY);
                    }
                }
                if (g_pointer.Composed)
                {
                    /* The pointer must never straddle a repair edge and blend twice. */
                    DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                   (LONGLONG)g_pointer.Drawn.left - g_originX,
                                   (LONGLONG)g_pointer.Drawn.top - g_originY,
                                   (LONGLONG)g_pointer.Drawn.right - g_originX,
                                   (LONGLONG)g_pointer.Drawn.bottom - g_originY);
                    DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                   (LONGLONG)g_pointer.Rect.left - g_originX,
                                   (LONGLONG)g_pointer.Rect.top - g_originY,
                                   (LONGLONG)g_pointer.Rect.right - g_originX,
                                   (LONGLONG)g_pointer.Rect.bottom - g_originY);
                }
                if (pr <= pl || pb <= pt)
                {
                    /* Offscreen damage still needs a frame that consumes
                     * its publications. */
                    pl = min(pl, g_W - 1);
                    pt = min(pt, g_H - 1);
                    pr = pl + 1;
                    pb = pt + 1;
                }
            }
            for (i = 0; i < hdr->Count; ++i)
                DwmSettingsApplyWindow(&Settings, &wins[i]);

            cl = pl; ct = pt; cr = pr; cb = pb;
            for (i = 0; i < hdr->Count; i++)
            {
                LONGLONG wl, wt, wr, wb;
                LONG margin;

                if (!DwmWindowBlursBackdrop(&wins[i]))
                    continue;
                wl = (LONGLONG)wins[i].x - g_originX;
                wt = (LONGLONG)wins[i].y - g_originY;
                wr = wl + wins[i].cx;
                wb = wt + wins[i].cy;
                if (wins[i].AnimFlags != 0)
                {
                    wl = (LONGLONG)wins[i].AnimX - g_originX;
                    wt = (LONGLONG)wins[i].AnimY - g_originY;
                    wr = wl + wins[i].AnimCx;
                    wb = wt + wins[i].AnimCy;
                }
                if (wr <= pl || wl >= pr || wb <= pt || wt >= pb)
                    continue;
                margin = DwmWindowBlurReach(&wins[i]);
                cl = min(cl, pl - margin); ct = min(ct, pt - margin);
                cr = max(cr, pr + margin); cb = max(cb, pb + margin);
                if (wins[i].BlurFlags & DWM_BLUR_BACKGROUND_EFFECT)
                {
                    cl = (LONG)min((LONGLONG)cl, wl); ct = (LONG)min((LONGLONG)ct, wt);
                    cr = (LONG)max((LONGLONG)cr, wr); cb = (LONG)max((LONGLONG)cb, wb);
                }
                if (cl < 0) cl = 0;
                if (ct < 0) ct = 0;
                if (cr > g_W) cr = g_W;
                if (cb > g_H) cb = g_H;
            }

            forceFull = FALSE;

            if (pr > pl && pb > pt)
            {
                if (refreshBackdrop)
                {
                    RECT fullBackdrop = {0, 0, g_W, g_H};

                    /* A refreshed wallpaper also changes glass outside the
                     * original window damage, such as the bottom of a tall
                     * taskbar. Present the whole refreshed scene. */
                    pl = cl = 0; pt = ct = 0;
                    pr = cr = g_W; pb = cb = g_H;
                    for (i = 0; i < ARRAYSIZE(g_backdropCaches); i++)
                        g_backdropCaches[i].Valid = FALSE;
                    if (!PaintDesktop(g_hdcBackdrop) &&
                        !FillRect(g_hdcBackdrop, &fullBackdrop,
                                  GetSysColorBrush(COLOR_DESKTOP)))
                    {
                        forceFull = TRUE;
                        continue;
                    }
                }

                QueryPerformanceCounter(&statFrameStart);
                g_framePrepareTicks = g_frameStats ?
                    (ULONGLONG)(statFrameStart.QuadPart - statFetchEnd.QuadPart) : 0;

                /* Hardware frame. Every window is drawn from a resident
                 * texture and the finished frame reaches scanout through the
                 * native Direct3D/WDDM presentation path without CPU readback. */
                if (DwmGpuComposeIsActive())
                {
                    DPT_SCOPE FrameTrace = DptBegin(&g_DwmPresentTrace, DPT_FRAME);
                    DPT_SCOPE AckTrace;
                    ULONGLONG TraceDrawStart = 0, TraceDrawEnd = 0, TracePresentEnd = 0;
                    BOOL gpuFrame, gpuStale = FALSE;
                    DWM_GPU_RESULT gpuResult;
                    RECT gpuDamage[ARRAYSIZE(damageParts)] = {{pl, pt, pr, pb}};
                    ULONG gpuDamageCount = 1;
                    RECT gpuShadowMargins = {g_shadowMarginLeft, g_shadowMarginTop,
                                              g_shadowMarginRight, g_shadowMarginBottom};
                    g_placesValid = FALSE;
                    /* A dirty frame includes metadata/preparation before Begin.
                     * The fetch counter also exposes an unfinished metadata call. */
                    if (FrameTrace.Epoch && FrameTrace.Epoch == FetchTrace.Epoch)
                        FrameTrace.Start = FetchTrace.Start;
                    /* Repair window and content damage apart: one bounding
                     * box of both can span most of the screen. */
                    if ((pl != 0 || pt != 0 || pr != g_W || pb != g_H) && damagePartCount != 0)
                    {
                        memcpy(gpuDamage, damageParts, damagePartCount * sizeof(damageParts[0]));
                        gpuDamageCount = damagePartCount;
                    }
                    DwmGpuComposeScene(wins, hdr->Count,
                                        (const RECTL *)(g_buf + hdr->BlurRectArrayBase),
                                        hdr->BlurRectCount, g_originX, g_originY,
                                        refreshBackdrop, DwmBlurRadius(), &gpuShadowMargins);
                    gpuFrame = DwmGpuComposeBegin(GetSysColor(COLOR_DESKTOP),
                                                       g_backdropBits, refreshBackdrop,
                                                       gpuDamage, gpuDamageCount);

                    DwmStatCounter(&statBackdropEnd);
                    if (FrameTrace.Epoch) TraceDrawStart = DptNow();

                    DwmStatThreadTime(&statDrawCpuStart);
                    for (i = 0; gpuFrame && i < hdr->Count; i++)
                    {
                        const BYTE *gpix;

                        /* Submit the scene in order. Begin's scissor limits
                         * raster work to the repaired buffer region. */
                        gpix = NULL;
                        if (DwmGpuComposeNeedsSurfacePixels(&wins[i]))
                        {
                            gpix = DwmGetSurfaceView(&wins[i]);
                            if (gpix == NULL)
                            {
                                gpuStale = TRUE;
                                gpuFrame = FALSE;
                                break;
                            }
                        }
                        DwmGpuComposePrepareWindow(&wins[i], i);
                        if (wins[i].BlurRectBase > hdr->BlurRectCount ||
                            wins[i].BlurRectCount > hdr->BlurRectCount - wins[i].BlurRectBase)
                        {
                            gpuFrame = FALSE;
                            break;
                        }
                        if (!DwmGpuComposeBlurWindow(&wins[i],
                                wins[i].BlurRectCount != 0 ?
                                    &((const RECTL *)(g_buf + hdr->BlurRectArrayBase))[wins[i].BlurRectBase] : NULL,
                                g_originX, g_originY, DwmBlurRadius()) ||
                            !DwmBlendShadow(NULL, g_W, g_H, 0, 0, g_W, g_H, &wins[i]) ||
                            !DwmGpuFrameOutline(&wins[i]) ||
                            !DwmGpuComposeWindow(&wins[i], gpix,
                                                 g_originX, g_originY) ||
                            !DwmGpuComposeVisualTree(&wins[i], FALSE, g_originX, g_originY) ||
                            !DwmGpuComposeVisualTree(&wins[i], TRUE, g_originX, g_originY))
                        {
                            gpuFrame = FALSE;
                        }
                    }

                    if (gpuFrame && screenRead != 0)
                        DwmGpuComposeMirror(hdcScreen, screenRead);
                    if (gpuFrame && g_pointer.Composed && g_pointer.Valid)
                    {
                        RECT PointerRect = g_pointer.Rect;

                        OffsetRect(&PointerRect, -g_originX, -g_originY);
                        gpuFrame = DwmGpuComposePointer(&PointerRect);
                    }
                    g_pointer.Drawn = g_pointer.Rect;

                    DwmStatThreadTime(&statDrawCpuEnd);
                    if (statDrawCpuStart.Valid && statDrawCpuEnd.Valid)
                    {
                        g_statGpuDrawKernel100ns += statDrawCpuEnd.Kernel - statDrawCpuStart.Kernel;
                        g_statGpuDrawUser100ns += statDrawCpuEnd.User - statDrawCpuStart.User;
                    }
                    DwmStatCounter(&statComposeEnd);
                    if (FrameTrace.Epoch) TraceDrawEnd = DptNow();

                    /* Presenting waits for scanout. Return the producers'
                     * shared buffers once DWM's copies of them are done. */
                    if (gpuFrame && DwmGpuComposeClientCopiesRetired())
                    {
                        AckTrace = DptBegin(&g_DwmPresentTrace, DPT_ACK);
                        for (i = 0; i < hdr->Count; ++i)
                            DwmDxAcknowledgeSurface(&wins[i]);
                        DptEnd(&g_DwmPresentTrace, AckTrace, TRUE, 0);
                    }

                    gpuResult = gpuFrame ? DwmGpuComposeEnd() :
                                gpuStale ? DwmGpuComposeRetry() : DwmGpuComposeAbort();
                    if (FrameTrace.Epoch) TracePresentEnd = DptNow();
                    if (gpuResult == DWM_GPU_COMPLETE ||
                        gpuResult == DWM_GPU_DEFERRED)
                    {
                        DwmStatCounter(&statPresentEnd);
                        /* A deferred present has still completed the GPU
                         * copies into DWM-owned textures. Release those client
                         * publications without claiming output was displayed. */
                        AckTrace = DptBegin(&g_DwmPresentTrace, DPT_ACK);
                        for (i = 0; i < hdr->Count; ++i)
                            DwmDxAcknowledgeSurface(&wins[i]);
                        DwmVisualTreeAcknowledge(dcompBatchSeq);
                        DptEnd(&g_DwmPresentTrace, AckTrace, TRUE, 0);
                    }
                    if (gpuResult == DWM_GPU_COMPLETE)
                    {
                        gpuDeferred = FALSE;
                        NtUserCallOneParam(DWM_PRESENTED_FRAME, DWM_ROUTINE_PRESENTED);
                        /* A read tells CDD whether the driver can capture, before any client reads;
                         * one issued before the compositor owns the output finds nothing yet. */
                        if (screenMirrorNeeded == 0 && screenCaptureProbes < 16)
                        {
                            ++screenCaptureProbes;
                            GetPixel(hdcScreen, 0, 0);
                        }
                        g_lastFrameQpc = (ULONGLONG)statFrameStart.QuadPart;
                        /* On the GPU path these fields mean clear/context,
                         * window draw/upload, and swap/direct-flip.  Keeping
                         * the existing labels makes the serial format stable
                         * while exposing where a slow hardware frame waits. */
                        DwmFrameStat(
                                     (ULONGLONG)(statBackdropEnd.QuadPart -
                                                 statFrameStart.QuadPart),
                                     (ULONGLONG)(statComposeEnd.QuadPart -
                                                 statBackdropEnd.QuadPart),
                                     (ULONGLONG)(statPresentEnd.QuadPart -
                                                 statComposeEnd.QuadPart),
                                     (ULONGLONG)((pr - pl) * (pb - pt)));
                        DptEnd(&g_DwmPresentTrace, FrameTrace, TRUE, 0);
                        DwmPresentTraceFrame(FrameTrace, TraceDrawStart, TraceDrawEnd, TracePresentEnd);
                        ++g_frameSeq;
                        if ((g_frameSeq & 255) == 0)
                            DwmSweepViews();
                        forceFull = FALSE;
                        continue;
                    }
                    DptEnd(&g_DwmPresentTrace, FrameTrace, FALSE, 0);
                    if (gpuResult == DWM_GPU_RETRY)
                    {
                        /* A GDI FRONT can be replaced after GETFRAME but
                         * before its OpenResource. Preserve the last complete
                         * scanout and pull current metadata before retrying. */
                        DwmVisualTreeAcknowledge(dcompBatchSeq);
                        forceFull = TRUE;
                        continue;
                    }
                    if (gpuResult == DWM_GPU_DEFERRED)
                    {
                        gpuDeferred = TRUE;
                        gpuLastOutputCheck = GetTickCount();
                        forceFull = TRUE;
                        NtUserCallOneParam(DWM_PRESENTED_OCCLUDED, DWM_ROUTINE_PRESENTED);
                        DwmLog("DWM: GPU output occluded; retaining composition until it is available\n");
                        continue;
                    }
                    /* Direct3D device removal invalidates the whole interface
                     * chain. Release it, retire publications only after all
                     * reads have stopped, and recreate every device resource. */
                    DwmGpuComposeShutdown();
                    for (i = 0; i < hdr->Count; ++i)
                        DwmDxAcknowledgeSurface(&wins[i]);
                    DwmVisualTreeAcknowledge(dcompBatchSeq);
                    if (DwmGpuComposeInitialize(g_W, g_H))
                    {
                        DwmLog("DWM: Direct3D device and swapchain recreated after frame failure\n");
                        forceFull = TRUE;
                        continue;
                    }
                    DwmLog("DWM: Direct3D device recreation deferred\n");
                    forceFull = TRUE;
                    continue;
                }

                /* TODO: draw DirectComposition visual trees without a Direct3D device; their windows stay empty here. */
                {
                    BOOL covered = FALSE;

                    for (i = 0; i < hdr->Count; i++)
                    {
                        LONGLONG wl, wt, wr, wb;

                        if (!DwmWindowIsOpaque(&wins[i]))
                            continue;
                        wl = (LONGLONG)wins[i].x - g_originX;
                        wt = (LONGLONG)wins[i].y - g_originY;
                        wr = wl + wins[i].cx;
                        wb = wt + wins[i].cy;
                        if (wl <= cl && wt <= ct && wr >= cr && wb >= cb)
                        {
                            covered = TRUE;
                            break;
                        }
                    }

                    if (!covered &&
                        !BitBlt(g_hdcComp, cl, ct, cr - cl, cb - ct,
                                g_hdcBackdrop, cl, ct, SRCCOPY))
                    {
                        forceFull = TRUE;
                        continue;
                    }
                }

                DwmStatCounter(&statBackdropEnd);

                blurRects = (PRECTL)(g_buf + hdr->BlurRectArrayBase);
                for (i = 0; i < hdr->Count; i++)
                {
                    const BYTE *pix;
                    const BYTE *dxpix;
                    ULONG dxPitch;
                    const ULONG *backdropBase;
                    const RECTL *windowBlurRects = NULL;
                    RECTL Cover;
                    BOOL HaveCover;
                    BOOL HasBase;
                    RECT FrameClip = {cl, ct, cr, cb}, Part;
                    ULONG Shape;

                    if (DwmWindowIsHidden(wins, hdr->Count, i, cl, ct, cr, cb))
                        continue;
                    HaveCover = DwmFindOpaqueCover(wins, hdr->Count, i,
                                                    cl, ct, cr, cb, &Cover);
                    HasBase = DwmWindowHasBase(&wins[i]);
                    pix = HasBase ? DwmGetSurfaceView(&wins[i]) : NULL;
                    if (HasBase && pix == NULL)
                    {
                        completeFrame = FALSE;
                        break;
                    }
                    pix += (SIZE_T)wins[i].SourceY * wins[i].Stride + (SIZE_T)wins[i].SourceX * sizeof(ULONG);
                    if (wins[i].BlurRectBase > hdr->BlurRectCount ||
                        wins[i].BlurRectCount >
                            hdr->BlurRectCount - wins[i].BlurRectBase)
                    {
                        completeFrame = FALSE;
                        break;
                    }
                    if (wins[i].BlurRectCount != 0)
                        windowBlurRects = &blurRects[wins[i].BlurRectBase];
                    if (g_frameStats)
                        ++g_statWindows;
                    if (wins[i].AnimFlags != 0)
                    {
                        DWM_WIN Animated = wins[i];
                        const ULONG *animatedBackdrop;

                        Animated.x = wins[i].AnimX;
                        Animated.y = wins[i].AnimY;
                        Animated.cx = wins[i].AnimCx;
                        Animated.cy = wins[i].AnimCy;
                        Animated.AnimFlags = 0;
                        animatedBackdrop = NULL;
                        if (HasBase)
                        {
                            DwmKeepCorners((ULONG *)g_compBits, g_W, g_H, &Animated, FALSE);
                            animatedBackdrop = DwmApplyBackdropBlur(
                                (ULONG *)g_compBits, g_W, g_H,
                                pl, pt, pr, pb, &Animated, wins, i);
                            if ((Animated.BlurFlags & DWM_BLUR_BACKGROUND_EFFECT) &&
                                Animated.cx == wins[i].cx && Animated.cy == wins[i].cy)
                            {
                                DwmApplyBlur((const ULONG *)g_compBits, (ULONG *)g_compBits, g_W, g_H,
                                             pl, pt, pr, pb, &Animated, windowBlurRects, DwmBlurRadius());
                            }
                            DwmKeepCorners((ULONG *)g_compBits, g_W, g_H, &Animated, TRUE);
                        }
                        DwmBlendShadow((ULONG *)g_compBits, g_W, g_H,
                                       cl, ct, cr, cb, &wins[i]);
                        DwmBlendFrameOutline((ULONG *)g_compBits, cl, ct, cr, cb, &wins[i]);
                        DwmStatCounter(&stgA);
                        dxpix = DwmDxGetSurfacePixels(&wins[i], &dxPitch);
                        for (Shape = 0; DwmWindowShapeClip(&wins[i], Shape, &FrameClip, g_originX, g_originY, &Part);
                             ++Shape)
                        {
                            if (IsRectEmpty(&Part))
                                continue;
                            DwmBlitWindowAnimated((ULONG *)g_compBits, g_W,
                                                  Part.left, Part.top, Part.right, Part.bottom, pix,
                                                  dxpix, dxPitch, &wins[i], animatedBackdrop);
                            DwmBlitReplaced((ULONG *)g_compBits, g_W, Part.left, Part.top, Part.right, Part.bottom,
                                            &wins[i]);
                        }
                        DwmStatCounter(&stgB);
                        if (g_frameStats)
                            g_statAnimTicks += (ULONGLONG)(stgB.QuadPart - stgA.QuadPart);
                        continue;
                    }
                    DwmStatCounter(&stgA);
                    backdropBase = NULL;
                    if (HasBase)
                    {
                        DwmKeepCorners((ULONG *)g_compBits, g_W, g_H, &wins[i], FALSE);
                        DwmApplyBlur((const ULONG *)g_compBits,
                                     (ULONG *)g_compBits, g_W, g_H,
                                     pl, pt, pr, pb, &wins[i],
                                     windowBlurRects, DwmBlurRadius());
                    }
                    DwmStatCounter(&stgB);
                    if (g_frameStats)
                        g_statBlurTicks += (ULONGLONG)(stgB.QuadPart - stgA.QuadPart);
                    if (HasBase)
                    {
                        backdropBase = DwmApplyBackdropBlur(
                            (ULONG *)g_compBits, g_W, g_H,
                            pl, pt, pr, pb, &wins[i], wins, i);
                        DwmKeepCorners((ULONG *)g_compBits, g_W, g_H, &wins[i], TRUE);
                    }
                    DwmStatCounter(&stgA);
                    if (g_frameStats)
                        g_statBackdropBlurTicks += (ULONGLONG)(stgA.QuadPart - stgB.QuadPart);
                    /* A non-client shadow is a compositor layer immediately
                     * below its owner. Since wins[] is bottom-to-top, higher
                     * windows and their shadows naturally occlude lower ones. */
                    DwmBlendShadow((ULONG *)g_compBits, g_W, g_H,
                                   cl, ct, cr, cb, &wins[i]);
                    DwmBlendFrameOutline((ULONG *)g_compBits, cl, ct, cr, cb, &wins[i]);
                    DwmStatCounter(&stgB);
                    if (g_frameStats)
                        g_statShadowTicks += (ULONGLONG)(stgB.QuadPart - stgA.QuadPart);
                    if (HasBase)
                    {
                        DwmBlitWindowShaped(&wins[i], (ULONG *)g_compBits, g_W, cl, ct, cr, cb,
                                            pix, (const ULONG *)g_backdropBits,
                                            backdropBase, &wins[i],
                                            HaveCover ? &Cover : NULL);
                    }
                    DwmStatCounter(&stgA);
                    if (g_frameStats)
                        g_statBlitTicks += (ULONGLONG)(stgA.QuadPart - stgB.QuadPart);

                    dxpix = DwmDxGetSurfacePixels(&wins[i], &dxPitch);
                    if (dxpix != NULL)
                    {
                        DWM_WIN client = wins[i];
                        LONG ClipL = max(cl, wins[i].x - g_originX + wins[i].DxClip.left);
                        LONG ClipT = max(ct, wins[i].y - g_originY + wins[i].DxClip.top);
                        LONG ClipR = min(cr, wins[i].x - g_originX + wins[i].DxClip.right);
                        LONG ClipB = min(cb, wins[i].y - g_originY + wins[i].DxClip.bottom);

                        client.x += wins[i].DxClientX;
                        client.y += wins[i].DxClientY;
                        client.cx = (LONG)wins[i].DxWidth;
                        client.cy = (LONG)wins[i].DxHeight;
                        client.Stride = dxPitch;
                        if (client.BackdropRegion == DWM_BACKDROP_REGION_NONCLIENT)
                            client.BackdropType = 0;
                        if (wins[i].LayerFlags & DWM_WINDOW_DX_PREMULTIPLIED_ALPHA)
                        {
                            client.LayerFlags &= ~(DWM_WINDOW_FRAME_ALPHA | DWM_LWA_COLORKEY |
                                                   DWM_WINDOW_PREMULTIPLIED_ALPHA);
                            client.LayerFlags |= DWM_WINDOW_PREMULTIPLIED_ALPHA;
                            client.BackdropType = 0;
                            client.BackdropRegion = 0;
                            client.BlurFlags = 0;
                        }
                        if (ClipL < ClipR && ClipT < ClipB &&
                            (wins[i].DxSourceWidth != wins[i].DxDrawWidth ||
                             wins[i].DxSourceHeight != wins[i].DxDrawHeight))
                        {
                            RECT DxClip = {ClipL, ClipT, ClipR, ClipB};

                            for (Shape = 0;
                                 DwmWindowShapeClip(&wins[i], Shape, &DxClip, g_originX, g_originY, &Part);
                                 ++Shape)
                            {
                                if (IsRectEmpty(&Part))
                                    continue;
                                DwmBlitScaled((ULONG *)g_compBits, g_W, Part.left, Part.top, Part.right, Part.bottom,
                                              dxpix, (LONG)wins[i].DxSourceWidth, (LONG)wins[i].DxSourceHeight,
                                              dxPitch, client.x - g_originX, client.y - g_originY,
                                              (LONG)wins[i].DxDrawWidth, (LONG)wins[i].DxDrawHeight,
                                              (wins[i].LayerFlags & DWM_WINDOW_DX_PREMULTIPLIED_ALPHA) &&
                                              (client.LayerFlags & DWM_LWA_ALPHA) ? client.Alpha : 255,
                                              (wins[i].LayerFlags & DWM_WINDOW_DX_PREMULTIPLIED_ALPHA) ?
                                              &client : NULL, NULL, 0);
                            }
                        }
                        else if (ClipL < ClipR && ClipT < ClipB)
                        {
                            DwmBlitWindowShaped(&wins[i], (ULONG *)g_compBits, g_W,
                                                ClipL, ClipT, ClipR, ClipB, dxpix,
                                                (const ULONG *)g_backdropBits,
                                                NULL, &client,
                                                HaveCover ? &Cover : NULL);
                        }
                    }
                }

                /* Never replace the last complete scan-out with a partially
                 * composed buffer. A surface can legitimately be recreated
                 * between GETFRAME and OPENSURFACE; the next idle metadata
                 * pull contains all current FRONTs and retries this frame. */
                if (!completeFrame)
                {
                    forceFull = TRUE;
                }
                else
                {
                    BOOL bltResult;
                    BOOL flushResult;

                    DwmStatCounter(&statComposeEnd);
                    DWM_PRESENT_BITMAP publication;
                    publication.Bitmap = (ULONG_PTR)g_hbmComp;
                    publication.Rect = (RECTL){pl, pt, pr, pb};
                    publication.MoveCount = DwmFindMoves(wins, hdr->Count, publication.Moves);
                    bltResult = g_originX == 0 && g_originY == 0 &&
                        ExtEscape(hdcScreen, DWM_ESCAPE_PRESENT_BITMAP,
                                  sizeof(publication), (LPCSTR)&publication,
                                  0, NULL) > 0;
                    if (bltResult)
                    {
                        static BOOL Reported;
                        flushResult = TRUE; /* The escape completes synchronously. */
                        if (g_frameStats && !Reported)
                        {
                            OutputDebugStringA("DWM: cached bitmap presentation active\n");
                            Reported = TRUE;
                        }
                    }
                    else
                    {
                        bltResult = BitBlt(hdcScreen, g_originX + pl, g_originY + pt,
                                           pr - pl, pb - pt, g_hdcComp, pl, pt,
                                           SRCCOPY);
                        flushResult = GdiFlush();
                    }
                    DwmStatCounter(&statPresentEnd);
                    DwmFrameStat(
                        (ULONGLONG)(statBackdropEnd.QuadPart - statFrameStart.QuadPart),
                        (ULONGLONG)(statComposeEnd.QuadPart - statBackdropEnd.QuadPart),
                        (ULONGLONG)(statPresentEnd.QuadPart - statComposeEnd.QuadPart),
                        (ULONGLONG)((pr - pl) * (pb - pt)));
                    if (!bltResult || !flushResult)
                    {
                        g_placesValid = FALSE;
                        forceFull = TRUE;
                    }
                    else
                    {
                        DwmRecordPlaces(wins, hdr->Count);
                        g_lastFrameQpc = (ULONGLONG)statFrameStart.QuadPart;
                        DptCount(&g_DwmPresentTrace, DPT_FRAME, (ULONGLONG)(pr - pl) * (pb - pt) * 4);
                        for (i = 0; i < hdr->Count; ++i)
                        {
                            /* A native GPU texture is used only once read back. */
                            if (DwmDxSurfaceReadBack(&wins[i]))
                                DwmDxAcknowledgeSurface(&wins[i]);
                        }
                        NtUserCallOneParam(DWM_PRESENTED_FRAME, DWM_ROUTINE_PRESENTED);
                    }
                }
            }
            DwmVisualTreeAcknowledge(dcompBatchSeq);
        }

        g_frameSeq++;
        if ((g_frameSeq & 255) == 0)
            DwmSweepViews();
    }

    DwmBlitStopWorkers();
    if (SettingsWindow != NULL)
        DestroyWindow(SettingsWindow);
    DwmVisualTreeShutdown();
    DwmGpuComposeShutdown();
    for (g_backdropCache = g_backdropCaches;
         g_backdropCache < g_backdropCaches + ARRAYSIZE(g_backdropCaches);
         ++g_backdropCache)
    {
        DwmFreeBackdropCache();
    }
    g_backdropCache = g_backdropCaches;
    DwmDxCleanupSurfaces();
    for (ViewIndex = 0; ViewIndex < DWM_VIEW_CACHE_SIZE; ++ViewIndex)
        DwmDropView(&g_views[ViewIndex]);
    (void)NtDCompositionDestroyConnection(hConnection);
    RtlZeroMemory(&att, sizeof(att));
    att.Attach = 0;
    (void)NtUserCallOneParam((DWORD_PTR)&att, DWM_ROUTINE_ATTACH);
    CloseHandle(hWake);
    ReleaseDC(NULL, hdcScreen);
}

DWORD WINAPI
DwmCoreCompositorThread(LPVOID Parameter)
{
    do
    {
        g_composeDetached = FALSE;
        DwmComposeLoop((HANDLE)Parameter);
    } while (g_composeDetached && WaitForSingleObject((HANDLE)Parameter, 0) != WAIT_OBJECT_0);
    return 0;
}
