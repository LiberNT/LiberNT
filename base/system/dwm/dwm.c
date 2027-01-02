/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3D-only compositor loop: pulls frame metadata from win32k, maps
 *              per-window section surfaces read-only and drives Direct3D composition.
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <dpfilter.h>
#include <libernt/dwmcore.h>
#include <libernt/dwmframe.h>
#include <libernt/ntdcomp.h>

#include "backdrop.h"
#include "canvas.h"
#include "dxsurface.h"
#include "framebuttons.h"
#include "gpucomp.h"
#include "windowshape.h"
#include "gpupointer.h"
#include "gpumoves.h"
#include "gpuretry.h"
#include "presenttrace.h"
#include "settings.h"
#include "windowthread.h"
#include "visualtree.h"
#include "viewprune.h"

ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...);
#include "flipobserve.h"
static void DwmLog(const char *s) { DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "%s", s); }
void DwmGpuLog(const char *Message) { DwmLog(Message); }

static BOOL g_frameStats;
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
    BOOL   Pinned;
    DWM_WIN Window;
} DWM_SURFACE;

#define DWM_VIEW_CACHE_SIZE (DWM_MAX_WINDOWS * 2)
static DWM_SURFACE g_views[DWM_VIEW_CACHE_SIZE];
static ULONG g_frameSeq;
const RECTL *g_DwmShapeRects;
ULONG g_DwmShapeRectTotal;

static BOOL
DwmWindowHasBase(const DWM_WIN *Window)
{
    return Window->Generation != 0 && Window->BaseUpdateId != 0;
}

static void
DwmDropView(DWM_SURFACE *v)
{
    if (v->View)
        UnmapViewOfFile(v->View);
    if (v->hSection)
        CloseHandle(v->hSection);
    RtlZeroMemory(v, sizeof(*v));
}

static const BYTE *
DwmGetSurfaceView(const DWM_WIN *w)
{
    DWM_SURFACE *slot = NULL;
    DWM_SURFACE *sameIdOldest = NULL;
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
    if (slot->Used)
        DwmDropView(slot);

    req.SurfaceId = w->SurfaceId;
    req.Generation = w->Generation;
    req.hSection = NULL;
    if ((LONG)DwmKmOpenSurface((DWORD_PTR)&req) < 0 ||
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
    return slot->View;
}

static void
DwmApplyResizeBorders(PDWM_WIN Window, PRECTL BlurRects, ULONG BlurRectTotal)
{
    LONG Left = Window->ResizeBorderLeft, Right = Window->ResizeBorderRight;
    LONG Bottom = Window->ResizeBorderBottom, Top = Window->ResizeBorderTop;
    ULONG Button;

    Window->ResizeBorderLeft = Window->ResizeBorderRight = Window->ResizeBorderBottom = Window->ResizeBorderTop = 0;
    Window->SourceX = Window->SourceY = 0;
    if (Left < 0 || Right < 0 || Bottom < 0 || Top < 0 || (Left == 0 && Right == 0 && Bottom == 0 && Top == 0) ||
        Window->cx <= Left + Right || Window->cy <= Top + Bottom)
        return;
    if (Window->ChromeFlags & DWM_CHROME_KEEP_RESIZE_BORDERS)
    {
        Window->ResizeBorderLeft = Left;
        Window->ResizeBorderRight = Right;
        Window->ResizeBorderBottom = Bottom;
        return;
    }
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
    if (Window->CaptionHeight > 0)
        Window->CaptionHeight = max(0L, Window->CaptionHeight - Top);
    Window->FrameBorderX = max(0L, Window->FrameBorderX - Left);
    Window->FrameBorderY = max(0L, Window->FrameBorderY - Top);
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
DwmPruneViews(const DWM_WIN *Windows, ULONG Count)
{
    ULONG i;

    if ((Count != 0 && Windows == NULL) || Count > DWM_MAX_WINDOWS)
        return;

    for (i = 0; i < DWM_VIEW_CACHE_SIZE; i++)
    {
        if (!g_views[i].Used || g_views[i].Pinned)
            continue;

        if (!DwmViewIsLiveInFrame(g_views[i].Id, g_views[i].Generation, Windows, Count))
            DwmDropView(&g_views[i]);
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
    BOOL Used;
    DWM_SURFACE *View; /* NULL: the GPU compositor keeps its pictures */
    ULONG Start;
    ULONG Duration;
    ULONG Scale;
    ULONG Curve;
    ULONG AboveId;
    ULONG AboveGeneration;
} DWM_GHOST;

static DWM_GHOST g_ghosts[DWM_MAX_CLOSED_WINDOWS];
static DWM_WIN g_stack[DWM_MAX_WINDOWS];
static ULONG g_stackCount;

static VOID
DwmRememberStack(const DWM_WIN *Windows, ULONG Count)
{
    g_stackCount = min(Count, (ULONG)DWM_MAX_WINDOWS);
    RtlCopyMemory(g_stack, Windows, g_stackCount * sizeof(DWM_WIN));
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
    ULONG Index, View, Slot, Last;

    for (Index = 0; Index < Header->ClosedCount && Index < DWM_MAX_CLOSED_WINDOWS; ++Index)
    {
        const DWM_CLOSED_WINDOW *Closed = &Header->Closed[Index];
        DWM_SURFACE *Found = NULL;

        for (Slot = 0; Slot < ARRAYSIZE(g_ghosts) && g_ghosts[Slot].Used; ++Slot)
            ;
        if (Slot == ARRAYSIZE(g_ghosts))
            return;
        for (Last = 0; Last < g_stackCount; ++Last)
        {
            if (g_stack[Last].SurfaceId == Closed->SurfaceId && g_stack[Last].Generation == Closed->Generation)
                break;
        }
        for (View = 0; View < DWM_VIEW_CACHE_SIZE && Found == NULL; ++View)
        {
            if (g_views[View].Used && g_views[View].View != NULL && g_views[View].Id == Closed->SurfaceId &&
                g_views[View].Generation == Closed->Generation)
                Found = &g_views[View];
        }
        if (Last < g_stackCount && (g_stack[Last].BaseGlobalShare != 0 || g_stack[Last].DxGlobalShare != 0))
        {
            g_ghosts[Slot].Window = g_stack[Last];
            if (!DwmGpuComposeKeepClosedWindow(&g_ghosts[Slot].Window, DWM_MAX_SURFACES + Slot))
                continue;
            Found = NULL;
        }
        else
        {
            if (Found == NULL || Found->Pinned || Found->Window.BaseGlobalShare != 0 || Found->Window.DxGlobalShare != 0)
                continue;
            g_ghosts[Slot].Window = Found->Window;
            Found->Pinned = TRUE;
        }
        g_ghosts[Slot].Used = TRUE;
        g_ghosts[Slot].View = Found;
        g_ghosts[Slot].Start = GetTickCount();
        g_ghosts[Slot].Duration = ((Closed->Transition >> 10) & 0xFFu) * DWM_TRANSITION_UNIT_MS;
        g_ghosts[Slot].Scale = Closed->Transition & 0x3FFu;
        g_ghosts[Slot].Curve = Closed->Curve;
        g_ghosts[Slot].AboveId = g_ghosts[Slot].AboveGeneration = 0;
        if (Last + 1 < g_stackCount)
        {
            g_ghosts[Slot].AboveId = g_stack[Last + 1].SurfaceId;
            g_ghosts[Slot].AboveGeneration = g_stack[Last + 1].Generation;
        }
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

        if (!Ghost->Used)
            continue;
        Shown = TRUE;
        if (Driven >= 1 && Driven <= 1001)
            Progress = (Driven - 1) / 1000.0;
        else
            Progress = Ghost->Duration != 0 ? (GetTickCount() - Ghost->Start) / (double)Ghost->Duration : 1.0;
        if (Progress >= 1.0 || *Count >= DWM_MAX_WINDOWS ||
            (Ghost->View == NULL && !DwmGpuComposeHasClosedWindow(&Ghost->Window)))
        {
            if (Ghost->View != NULL)
                Ghost->View->Pinned = FALSE;
            Ghost->View = NULL;
            Ghost->Used = FALSE;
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
        Window.DxShownBase = Window.DxShownCount = 0;
        /* FIXME: a closing window shows its frame over the controls above it */
        Window.LayerFlags &= ~(DWM_WINDOW_SHAPED | DWM_WINDOW_DX_CLIPPED);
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

#define DWM_SHADOW_WIDE_EXTENT_96               24
#define DWM_SHADOW_TOP_MARGIN_96                12
#define DWM_SHADOW_BOTTOM_MARGIN_96             32
#define DWM_SHADOW_ACTIVE_OFFSET_NUMERATOR_96   32
#define DWM_SHADOW_INACTIVE_OFFSET_NUMERATOR_96 18
#define DWM_SHADOW_OFFSET_DENOMINATOR_96        3
#define DWM_SHADOW_ACTIVE_WIDE_OPACITY          420
#define DWM_SHADOW_ACTIVE_TIGHT_OPACITY         330
#define DWM_SHADOW_INACTIVE_WIDE_OPACITY        260
#define DWM_SHADOW_INACTIVE_TIGHT_OPACITY       150

#define DWM_BLUR_RADIUS_MAX                     48

typedef struct _DWM_SHADOW_STYLE
{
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
static BOOL g_glassClip;

static void
DwmShadowInit(HDC hdcScreen)
{
    static const ULONG SystemOpacity[2][2] = {
        { DWM_SHADOW_INACTIVE_WIDE_OPACITY, DWM_SHADOW_INACTIVE_TIGHT_OPACITY },
        { DWM_SHADOW_ACTIVE_WIDE_OPACITY, DWM_SHADOW_ACTIVE_TIGHT_OPACITY } };
    static const LONG SystemOffset[2] = { DWM_SHADOW_INACTIVE_OFFSET_NUMERATOR_96, DWM_SHADOW_ACTIVE_OFFSET_NUMERATOR_96 };
    LONG dpi = GetDeviceCaps(hdcScreen, LOGPIXELSX);
    LONG Left = 0, Top = 0, Bottom = 0;
    DWM_SHADOW_STYLE Style[2][2];
    ULONG Active, Layer;

    if (dpi <= 0)
        dpi = 96;
    if (g_shadowDpi == dpi)
        return;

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
                LONG Support;

                /* CSS draws a box-shadow blur radius as a Gaussian of half that deviation */
                Style[Active][Layer].Sigma = max(0.25, (double)Params->Blur * dpi / 192.0);
                Style[Active][Layer].Offset = MulDiv(Params->OffsetY, dpi, 96);
                Style[Active][Layer].Opacity = (Params->Alpha * 1000u + 127u) / 255u;
                Support = max(1L, (LONG)ceil(3.0 * Style[Active][Layer].Sigma));
                Left = max(Left, Support);
                Top = max(Top, Support - Style[Active][Layer].Offset);
                Bottom = max(Bottom, Support + Style[Active][Layer].Offset);
            }
        }
    }
    RtlCopyMemory(g_shadowStyle, Style, sizeof(Style));
    g_shadowDpi = dpi;
    g_shadowMarginLeft = Left;
    g_shadowMarginTop = max(0L, Top);
    g_shadowMarginRight = Left;
    g_shadowMarginBottom = max(0L, Bottom);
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

static void
DwmScaleWindowBlur(DWM_WIN *Window)
{
    ULONG Blur = DWM_BACKDROP_GLASS_BLUR(Window->BackdropGlass);

    if (Window->BackdropGlass != 0 && Blur != 0)
    {
        Window->BackdropGlass = DWM_BACKDROP_GLASS(DwmScaledBlurRadius((LONG)Blur),
                                                   DWM_BACKDROP_GLASS_SATURATION(Window->BackdropGlass));
    }
    if (Window->BackdropGlass != 0 && g_glassClip)
        Window->BlurFlags |= DWM_BLUR_INSIDE_WINDOW;
    if ((Window->BlurFlags & DWM_BLUR_PROGRESSIVE) && g_shadowDpi > 96)
    {
        ULONG Strength = DWM_PROGRESSIVE_STRENGTH(Window->ProgressiveBlur);

        Window->ProgressiveBlur = DWM_BACKGROUND_EFFECT_PROGRESSIVE(DWM_PROGRESSIVE_SIDE(Window->ProgressiveBlur),
                                                                    MulDiv(Strength, g_shadowDpi, 96));
    }
}

static void
DwmUnionDamage(LONG *Left, LONG *Top, LONG *Right, LONG *Bottom,
               RECT *Parts, ULONG *PartCount, ULONG PartCapacity,
               BOOL *PartsOverflow,
               LONGLONG L, LONGLONG T, LONGLONG R, LONGLONG B)
{
    assert(Left != NULL);
    assert(Top != NULL);
    assert(Right != NULL);
    assert(Bottom != NULL);
    assert(Parts != NULL);
    assert(PartCount != NULL);
    assert(PartsOverflow != NULL);
    assert(*PartCount <= PartCapacity);
    assert(!*PartsOverflow || *PartCount == 0);

    L = max(L, 0);
    T = max(T, 0);
    R = min(R, (LONGLONG)g_W);
    B = min(B, (LONGLONG)g_H);
    if (R <= L || B <= T)
        return;
    *Left = min(*Left, (LONG)L);
    *Top = min(*Top, (LONG)T);
    *Right = max(*Right, (LONG)R);
    *Bottom = max(*Bottom, (LONG)B);
    if (*PartsOverflow)
        return;
    if (*PartCount < PartCapacity)
    {
        SetRect(&Parts[(*PartCount)++], (LONG)L, (LONG)T, (LONG)R, (LONG)B);
    }
    else
    {
        *PartCount = 0;
        *PartsOverflow = TRUE;
    }
}

static DWM_POINTER g_pointer;
static DWM_PLACES g_places;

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
    LONG Hardware = 1;

    if (DwmPointerDeviceChanged(&g_pointer, DwmGpuComposeSupportsPointer()))
        g_pointer.NoHardware =
            ExtEscape(hdcScreen, CDD_ESCAPE_HW_POINTER, 0, NULL, sizeof(Hardware), (LPSTR)&Hardware) > 0 && !Hardware;
    g_pointer.Composed = DwmPointerComposed(&g_pointer);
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
DwmPrimaryOutputChanged(WCHAR *LastDevice, int *LastDisplays, int Displays, ULONG *LastTurns, ULONG Turns)
{
    MONITORINFOEXW Info;

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    if (!GetMonitorInfoW(MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&Info) ||
        !DwmOutputsChanged(LastDevice, Info.szDevice, *LastDisplays, Displays, *LastTurns, Turns))
        return FALSE;
    lstrcpynW(LastDevice, Info.szDevice, CCHDEVICENAME);
    *LastDisplays = Displays;
    *LastTurns = Turns;
    return TRUE;
}

static BOOL
DwmPointerUpdate(HDC hdcScreen, const DWM_FRAME_HEADER *Frame)
{
    BOOL ImageChanged = DwmPointerImageChanged(&g_pointer, Frame->PointerHandle, Frame->PointerStep,
                                               DwmGpuComposeHasPointerImage());

    g_pointer.Software = Frame->PointerSoftware != 0;
    if (!g_pointer.Composed)
    {
        /* A pointer the compositor stopped drawing is erased by one more frame */
        SetRectEmpty(&g_pointer.Rect);
        return !IsRectEmpty(&g_pointer.Drawn);
    }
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
DwmComposeWindowShadow(LONG scrW, LONG scrH, const DWM_WIN *w)
{
    DWM_WIN AnimatedWindow;
    MONITORINFO monitorInfo;
    HMONITOR monitor;
    RECT ownerRect;
    LONGLONG ownerX, ownerY, ownerRight, ownerBottom;
    LONGLONG shadowLeft, shadowTop, shadowRight, shadowBottom;
    LONG x0, y0, x1, y1;
    ULONG windowAlpha = 255;
    const DWM_SHADOW_STYLE *Style;
    RECT Bounds;

    const ULONG clientFrame = DWM_CHROME_NO_REDIRECTION | DWM_CHROME_KEEP_RESIZE_BORDERS;
    BOOL insetShadow = (w->ChromeFlags & (clientFrame | DWM_CHROME_HAS_CAPTION | DWM_CHROME_MAXIMIZED)) == clientFrame &&
                       w->ClientY == 0 && w->ClientX > 0 && w->ClientWidth > 0 && w->ClientHeight > 0 &&
                       w->cx - (LONGLONG)w->ClientWidth == 2LL * w->ClientX &&
                       w->cy - (LONGLONG)w->ClientHeight == w->ClientX;

    if (w->AnimFlags != 0 || insetShadow)
    {
        AnimatedWindow = *w;
        if (w->AnimFlags != 0)
        {
            if (w->AnimCx <= 0 || w->AnimCy <= 0)
                return TRUE;
            AnimatedWindow.x = w->AnimX;
            AnimatedWindow.y = w->AnimY;
            AnimatedWindow.cx = w->AnimCx;
            AnimatedWindow.cy = w->AnimCy;
        }
        if (insetShadow)
        {
            LONG side = w->ClientX, bottom = w->ClientX;

            if (w->AnimFlags != 0)
            {
                side = (LONG)((LONGLONG)side * AnimatedWindow.cx / w->cx);
                bottom = (LONG)((LONGLONG)bottom * AnimatedWindow.cy / w->cy);
            }

            if (AnimatedWindow.x > MAXLONG - side)
                return TRUE;
            AnimatedWindow.x += side;
            AnimatedWindow.cx -= 2 * side;
            AnimatedWindow.cy -= bottom;
        }
        w = &AnimatedWindow;
    }

    if (w->cx <= 0 || w->cy <= 0 || !(w->LayerFlags & DWM_WINDOW_NC_SHADOW))
        return TRUE;

    ownerX = (LONGLONG)w->x - g_originX;
    ownerY = (LONGLONG)w->y - g_originY;
    ownerRight = ownerX + w->cx;
    ownerBottom = ownerY + w->cy;
    shadowLeft = ownerX - g_shadowMarginLeft;
    shadowTop = ownerY - g_shadowMarginTop;
    shadowRight = ownerRight + g_shadowMarginRight;
    shadowBottom = ownerBottom + g_shadowMarginBottom;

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

        if (!g_shadowTheme && monitorInfo.rcWork.left > monitorInfo.rcMonitor.left && shadowLeft < workLeft)
            shadowLeft = workLeft;
        if (!g_shadowTheme && monitorInfo.rcWork.top > monitorInfo.rcMonitor.top && shadowTop < workTop)
            shadowTop = workTop;
        if (!g_shadowTheme && monitorInfo.rcWork.right < monitorInfo.rcMonitor.right && shadowRight > workRight)
            shadowRight = workRight;
        if (!g_shadowTheme && monitorInfo.rcWork.bottom < monitorInfo.rcMonitor.bottom && shadowBottom > workBottom)
            shadowBottom = workBottom;
    }

    if (shadowRight <= 0 || shadowLeft >= scrW || shadowBottom <= 0 || shadowTop >= scrH)
        return TRUE;

    x0 = (shadowLeft < 0) ? 0 : (LONG)shadowLeft;
    y0 = (shadowTop < 0) ? 0 : (LONG)shadowTop;
    x1 = (shadowRight > scrW) ? scrW : (LONG)shadowRight;
    y1 = (shadowBottom > scrH) ? scrH : (LONG)shadowBottom;
    if (x1 <= x0 || y1 <= y0)
        return TRUE;

    Style = g_shadowStyle[(w->LayerFlags & DWM_WINDOW_ACTIVE) != 0];
    if (w->LayerFlags & DWM_LWA_ALPHA)
        windowAlpha = w->Alpha;

    SetRect(&Bounds, x0, y0, x1, y1);
    return DwmGpuComposeShadow(&Bounds, ownerX, ownerY, w->cx, w->cy,
                               (FLOAT)Style[0].Sigma, (FLOAT)Style[1].Sigma, Style[0].Offset, Style[1].Offset,
                               (LONG)min(w->CornerRadius, (ULONG)min(w->cx / 2, w->cy / 2)),
                               Style[0].Opacity, Style[1].Opacity, windowAlpha);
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

static ULONGLONG g_qpcPerSecond;
static ULONGLONG g_refreshPeriodQpc;
static ULONGLONG g_lastFrameQpc;

#define DWM_STAT_FRAMES 60
static ULONG g_statFrames;
static ULONG g_statFirstFrames;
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
DwmStatCounter(LARGE_INTEGER *Counter)
{
    if (g_frameStats)
        QueryPerformanceCounter(Counter);
    else
        Counter->QuadPart = 0;
}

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
        ULONGLONG Filtered, Reused;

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

        DwmGpuComposeBlurStats(&Filtered, &Reused);
        _snprintf(Message, sizeof(Message) - 1,
                  "DWM: GPU blur filtered %llu, reused %llu over %llu frames\n",
                  Filtered, Reused, Frames);
        Message[sizeof(Message) - 1] = '\0';
        OutputDebugStringA(Message);
    }

    g_statFrames = 0;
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
    HDC hdcBackdropNew;
    HBITMAP hbmBackdropNew;
    void *backdropBitsNew = NULL;
    BOOL restoreGpu;

    if (W <= 0 || H <= 0 || (ULONG)W > ((ULONG)-1) / sizeof(ULONG) ||
        (ULONG)H > ((ULONG)-1) / ((ULONG)W * sizeof(ULONG)))
        return FALSE;

    hdcBackdropNew = CreateCompatibleDC(hdcScreen);
    if (hdcBackdropNew == NULL)
        return FALSE;

    RtlZeroMemory(&bmi, sizeof(bmi));
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = W;
    bmi.bmiHeader.biHeight = -H;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    hbmBackdropNew = CreateDIBSection(hdcScreen, &bmi, DIB_RGB_COLORS,
                                      &backdropBitsNew, NULL, 0);
    if (hbmBackdropNew == NULL || backdropBitsNew == NULL)
    {
        if (hbmBackdropNew != NULL)
            DeleteObject(hbmBackdropNew);
        DeleteDC(hdcBackdropNew);
        return FALSE;
    }
    if (SelectObject(hdcBackdropNew, hbmBackdropNew) == NULL)
    {
        DeleteObject(hbmBackdropNew);
        DeleteDC(hdcBackdropNew);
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
            return FALSE;
        }
    }

    restoreGpu = DwmGpuComposeIsActive();
    if (restoreGpu && !DwmGpuComposeResize(W, H))
        DwmGpuComposeShutdown();

    if (g_hdcBackdrop != NULL)
        DeleteDC(g_hdcBackdrop);
    if (g_hbmBackdrop != NULL)
        DeleteObject(g_hbmBackdrop);
    g_hdcBackdrop = hdcBackdropNew;
    g_hbmBackdrop = hbmBackdropNew;
    g_backdropBits = backdropBitsNew;

    g_W = W;
    g_H = H;
    if (restoreGpu && DwmGpuInitializeFailed(DwmGpuComposeInitialize(W, H)))
    {
        DwmGpuComposeShutdown();
        DwmLog("DWM: Direct3D output recreation deferred\n");
    }
    return TRUE;
}

static BOOL g_composeDetached;

#define DWM_OCCLUDED_FRAME_MS 16

/* Whether a client published a Direct3D frame since the last call; such a client waits for its buffer. */
static BOOL
DwmHasNewDxFrame(const DWM_WIN *Windows, ULONG Count)
{
    static ULONGLONG LastUpdate[DWM_MAX_WINDOWS];
    BOOL NewFrame = FALSE;
    ULONG Index;

    for (Index = 0; Index < Count; ++Index)
    {
        ULONG Slot = Windows[Index].SurfaceId % DWM_MAX_WINDOWS;

        if (Windows[Index].DxGlobalShare == 0 || Windows[Index].DxUpdateId == 0 ||
            Windows[Index].DxUpdateId == LastUpdate[Slot])
        {
            continue;
        }
        LastUpdate[Slot] = Windows[Index].DxUpdateId;
        NewFrame = TRUE;
    }
    return NewFrame;
}

static HWND
DwmCreateSettingsWindow(void *Context)
{
    return DwmSettingsCreateWindow(GetModuleHandleW(NULL), (DWM_SETTINGS *)Context);
}

/* A window the copy for screen reads leaves out: its region is empty */
static BOOL
DwmLeftOut(const DWM_WIN *Window)
{
    return (Window->LayerFlags & (DWM_WINDOW_CAPTURE_EXCLUDED | DWM_WINDOW_SHAPED)) ==
               (DWM_WINDOW_CAPTURE_EXCLUDED | DWM_WINDOW_SHAPED) && Window->ShapeRectCount == 0;
}

static BOOL
DwmComposeWindows(PDWM_WIN wins, ULONG Count, const RECTL *BlurRects, ULONG BlurRectCount, BOOL *gpuStale, BOOL *LeftOut)
{
    BOOL gpuFrame = TRUE;
    ULONG i;

    for (i = 0; gpuFrame && i < Count; i++)
    {
        const BYTE *gpix = NULL;

        if (DwmLeftOut(&wins[i]))
            continue;
        if (DwmGpuComposeNeedsSurfacePixels(&wins[i]))
        {
            gpix = DwmGetSurfaceView(&wins[i]);
            if (gpix == NULL)
            {
                *gpuStale = TRUE;
                gpuFrame = FALSE;
                break;
            }
        }
        DwmGpuComposePrepareWindow(&wins[i], i);
        if (wins[i].BlurRectBase > BlurRectCount ||
            wins[i].BlurRectCount > BlurRectCount - wins[i].BlurRectBase)
        {
            gpuFrame = FALSE;
            break;
        }
        {
            const RECTL *blurRects = wins[i].BlurRectCount != 0 ?
                &BlurRects[wins[i].BlurRectBase] : NULL;
            ULONG blurRadius = DwmBlurRadius();

            if (wins[i].AnimFlags != 0)
            {
                if (!DwmComposeWindowShadow(g_W, g_H, &wins[i]) ||
                    !DwmGpuComposeAnimatedWindow(&wins[i], gpix, g_originX, g_originY))
                {
                    gpuFrame = FALSE;
                }
            }
            else if (!DwmGpuComposeCaptureBackdrop(&wins[i], blurRects, g_originX, g_originY, blurRadius) ||
                     !DwmComposeWindowShadow(g_W, g_H, &wins[i]) ||
                     !DwmGpuComposeBlurWindow(&wins[i], blurRects, g_originX, g_originY, blurRadius) ||
                     !DwmGpuFrameOutline(&wins[i]) ||
                     !DwmGpuComposeWindow(&wins[i], gpix, g_originX, g_originY) ||
                     !DwmGpuComposeWindowExtendedButtons(&wins[i], g_originX, g_originY) ||
                     !DwmGpuComposeVisualTree(&wins[i], FALSE, g_originX, g_originY) ||
                     !DwmGpuComposeVisualTree(&wins[i], TRUE, g_originX, g_originY) ||
                     !DwmGpuComposeWindowChrome(&wins[i], g_originX, g_originY))
            {
                gpuFrame = FALSE;
            }
            else
            {
                DwmGpuComposeCommitStableWindow(&wins[i]);
            }
            if (!gpuFrame && DwmGpuComposeWindowFailure() == DWM_WINDOW_LEFT_OUT)
            {
                *LeftOut = TRUE;
                gpuFrame = TRUE;
            }
        }
    }
    return gpuFrame;
}

/* Adds a screen rectangle. Without room the last part grows. */
static void
DwmAddDamage(RECT *Damage, ULONG *Count, ULONG Capacity, RECT Area)
{
    assert(Capacity >= 1);
    assert(*Count <= Capacity);
    OffsetRect(&Area, -g_originX, -g_originY);
    if (*Count < Capacity)
        Damage[(*Count)++] = Area;
    else
        UnionRect(&Damage[Capacity - 1], &Damage[Capacity - 1], &Area);
}

/* What a window can cover on the screen, its shadow and an animation included */
static RECT
DwmWindowCover(const DWM_WIN *Window)
{
    RECT Area = {Window->x, Window->y, Window->x + Window->cx, Window->y + Window->cy};

    if (Window->AnimFlags != 0)
    {
        RECT Animated = {Window->AnimX, Window->AnimY, Window->AnimX + Window->AnimCx, Window->AnimY + Window->AnimCy};

        UnionRect(&Area, &Area, &Animated);
    }
    Area.left -= g_shadowMarginLeft;
    Area.top -= g_shadowMarginTop;
    Area.right += g_shadowMarginRight;
    Area.bottom += g_shadowMarginBottom;
    return Area;
}

static void
DwmComposeLoop(HANDLE hStopEvent)
{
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
    HWND SettingsWindow = NULL;
    DWM_GPU_INITIALIZE_RESULT InitializeResult;
    DWM_SETTINGS Settings = {DWM_EFFECT_ALL, FALSE, DwmGpuComposeIsActive};
    BOOL forceFull = TRUE;
    BOOL fading;
    BOOL backdropStale = TRUE;
    BOOL pointerChanged;
    ULONG screenRead = 0;
    ULONG screenCaptureProbes = 0;
    LONG screenMirrorNeeded = 0;
    ULONG captureStamp = 0;
    ULONG leftOutFrames = 0;
    BOOL screenMirrorPrimed = FALSE;
    BOOL gpuDeferred = FALSE;
    BOOL occludedService = FALSE;
    DWORD occludedComposeLast = 0;
    DWORD gpuLastOutputCheck = 0;
    DWM_GPU_START gpuStart = {FALSE, FALSE, FALSE, GetTickCount(), 0};
    WCHAR primaryOutput[CCHDEVICENAME] = L"";
    int outputDisplays = 0;
    ULONG outputTurns = 0;
    LONG vw, vh, primW, primH;
    ULONG ViewIndex;

    if (hdcScreen == NULL)
    {
        DwmLog("DWM: screen DC unavailable\n");
        return;
    }

    SetThreadDescription(GetCurrentThread(), DWM_DRAWING_THREAD_NAME);
    if (!SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL))
        DwmLog("DWM: could not raise drawing thread priority\n");

    DwmShadowInit(hdcScreen);

    {
        WCHAR Value[8];
        DWORD Length = GetEnvironmentVariableW(L"DWM_FRAME_STATS", Value,
                                               ARRAYSIZE(Value));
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

    if (!DwmGpuComposePrepare())
        DwmLog("DWM: Direct3D device could not be prepared\n");
    if (!DwmGpuComposeWaitPrepared(hStopEvent))
    {
        ReleaseDC(NULL, hdcScreen);
        return;
    }

    RtlZeroMemory(&att, sizeof(att));
    att.Attach = 1;
    if ((LONG)DwmKmAttach((DWORD_PTR)&att) < 0)
    {
        DwmLog("DWM: attach refused\n");
        ReleaseDC(NULL, hdcScreen);
        return;
    }
    hWake = att.hWake;
    if (att.hVblank != NULL)
        CloseHandle(att.hVblank);
    if (hWake == NULL)
    {
        DwmLog("DWM: attach refused (no composition on this display stack)\n");
        ReleaseDC(NULL, hdcScreen);
        return;
    }
    if (NtDCompositionCreateConnection(FALSE, hWake, &hConnection) < 0)
    {
        DwmLog("DWM: composition connection creation failed\n");
        RtlZeroMemory(&att, sizeof(att));
        att.Attach = 0;
        (void)DwmKmAttach((DWORD_PTR)&att);
        CloseHandle(hWake);
        ReleaseDC(NULL, hdcScreen);
        return;
    }

    DwmCreateSessionShutdownEvent();

    /* The desktop can change its size while the device is prepared, and an attach can wait for such a change. */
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
    /* A frame reports the size of the whole desktop, and is compared with these. */
    primW = vw;
    primH = vh;

    if (!DwmCreateSurfaces(hdcScreen, vw, vh))
    {
        DwmLog("DWM: surface creation failed\n");
        goto Cleanup;
    }

    InitializeResult = DwmGpuComposeInitialize(g_W, g_H);
    if (!DwmGpuStartContinues(&gpuStart, InitializeResult, GetTickCount()))
    {
        DwmLog("DWM: Direct3D composition unavailable; falling back to direct display output\n");
        goto Cleanup;
    }
    if (InitializeResult == DWM_GPU_INITIALIZE_READY)
        DwmLog("DWM: Direct3D composition enabled\n");

    if (DwmSettingsRead(&Settings.Effects) != ERROR_SUCCESS)
        DwmLog("DWM: could not read effect preferences\n");
    Settings.Thread = GetCurrentThreadId();
    SettingsWindow = DwmWindowThreadCreate(DwmCreateSettingsWindow, &Settings);

    for (;;)
    {
        PDWM_FRAME_HEADER hdr = (PDWM_FRAME_HEADER)g_buf;
        PDWM_WIN wins;
        LONG st;
        ULONG i;
        MSG message;
        DPT_SCOPE FetchTrace;

        DwmDxReleaseRedirectionMappings();

        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }

        DwmSettingsUpdateRemote(&Settings);
        DwmSettingsUpdateBlurScale(&Settings);
        if (InterlockedExchange(&Settings.Changed, FALSE))
            forceFull = backdropStale = TRUE;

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
                DwmKmPresented(DWM_PRESENTED_OCCLUDED);
                continue;
            }
            gpuDeferred = FALSE;
            forceFull = TRUE;
            g_lastFrameQpc = 0;
            if (Output == DWM_GPU_FAILED)
            {
                DwmGpuComposeShutdown();
                if (DwmGpuComposeInitialize(g_W, g_H) == DWM_GPU_INITIALIZE_READY)
                {
                    gpuStart.Started = TRUE;
                    DwmLog("DWM: Direct3D device and swapchain recreated\n");
                }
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
            gpuStart.Failures = 0;
        }
        else if (DwmGpuComposePreparing())
        {
            gpuStart.Preparing = TRUE;
        }
        else if (gpuStart.Preparing || DwmGpuRetryDue(GetTickCount(), gpuStart.Last, gpuStart.Failures))
        {
            BOOL prepared = gpuStart.Preparing;
            DWORD attemptTime = GetTickCount();

            InitializeResult = DwmGpuComposeInitialize(g_W, g_H);
            if (!DwmGpuStartContinues(&gpuStart, InitializeResult, attemptTime))
            {
                DwmLog("DWM: Direct3D composition unavailable; falling back to direct display output\n");
                goto Cleanup;
            }
            if (InitializeResult == DWM_GPU_INITIALIZE_READY)
            {
                DwmLog(prepared ? "DWM: Direct3D composition enabled\n"
                                : "DWM: Direct3D compositor available again\n");
                forceFull = TRUE;
                g_lastFrameQpc = 0;
            }
        }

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
        hdr->ScreenMirror = !g_pointer.GpuActive ? 0 :
                            DWM_MIRROR_POSSIBLE | (screenMirrorNeeded != 0 ? DWM_MIRROR_NEEDED : 0);
        hdr->ScreenReadServed = screenRead;

        DwmStatCounter(&statFetchStart);
        FetchTrace = DptBegin(&g_DwmPresentTrace, DPT_FETCH);
        st = (LONG)DwmKmGetFrame((DWORD_PTR)g_buf);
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

            /* A screen read under the hold gets the held frame instead of waiting the hold out */
            screenRead = hdr->ScreenReadRequest;
            if (screenRead != 0)
            {
                /* The canvas shows the windows excluded from capture; the last copy does not */
                if (DwmGpuComposeIsActive() && captureStamp == 0)
                    DwmGpuComposeMirror(hdcScreen, screenRead, 0);
                continue;
            }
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

        if (hdr->FullDamage)
            backdropStale = TRUE;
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
        if (hdr->ChromeRequest)
        {
            for (i = 0; i < hdr->Count; ++i)
                if (wins[i].WindowHandle == hdr->ChromeWindow)
                    break;
            if (!DwmGpuComposeReadChrome(i < hdr->Count ? &wins[i] : NULL, hdr->ChromeRequest, hdr->ChromeContent,
                                         g_originX, g_originY, DwmGetSurfaceView))
                forceFull = TRUE;
        }
        DwmGhostIntake(hdr);
        fading = DwmGhostFrame(wins, &hdr->Count, hdr->CloseProgress);
        if (fading)
            forceFull = TRUE;
        DwmRememberStack(wins, hdr->Count);
        DwmPruneViews(wins, hdr->Count);
        if (DwmShadowConfigure(hdcScreen, hdr->Shadow))
            forceFull = TRUE;
        if ((hdr->GlassClip != 0) != g_glassClip)
        {
            g_glassClip = hdr->GlassClip != 0;
            forceFull = TRUE;
        }

        if (DwmCanvasMoved(primW, primH, g_originX, g_originY, (LONG)hdr->ScreenW, (LONG)hdr->ScreenH,
                           GetSystemMetrics(SM_CXVIRTUALSCREEN) > 0 ? GetSystemMetrics(SM_XVIRTUALSCREEN) : 0,
                           GetSystemMetrics(SM_CYVIRTUALSCREEN) > 0 ? GetSystemMetrics(SM_YVIRTUALSCREEN) : 0))
        {
            LONG newPrimW = (LONG)hdr->ScreenW;
            LONG newPrimH = (LONG)hdr->ScreenH;
            LONG newOriginX = GetSystemMetrics(SM_XVIRTUALSCREEN);
            LONG newOriginY = GetSystemMetrics(SM_YVIRTUALSCREEN);

            vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
            vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
            if (vw <= 0 || vh <= 0)
            {
                vw = newPrimW;
                vh = newPrimH;
                newOriginX = newOriginY = 0;
            }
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
            if (!DwmGpuComposeIsActive())
            {
                InitializeResult = DwmGpuComposeInitialize(g_W, g_H);
                if (!DwmGpuStartContinues(&gpuStart, InitializeResult, GetTickCount()))
                {
                    DwmLog("DWM: Direct3D composition unavailable; falling back to direct display output\n");
                    goto Cleanup;
                }
                if (InitializeResult == DWM_GPU_INITIALIZE_READY)
                    DwmLog("DWM: native Direct3D compositor available\n");
            }
            g_lastFrameQpc = 0;
            forceFull = backdropStale = TRUE;
            DwmPointerOutputChanged(&g_pointer);
            screenCaptureProbes = 0;
            screenMirrorNeeded = 0;
            screenMirrorPrimed = FALSE;
            continue;
        }

        if (DwmPrimaryOutputChanged(primaryOutput, &outputDisplays, (int)hdr->Displays, &outputTurns, hdr->Turns))
        {
            if (DwmGpuComposeOutputMoved())
            {
                DwmGpuComposeShutdown();
                DwmLog("DWM: the desktop moved to an output the Direct3D compositor does not scan out\n");
            }
            gpuStart.Failures = 0;
            gpuStart.Last = GetTickCount();
            if (!DwmGpuComposeIsActive())
            {
                InitializeResult = DwmGpuComposeInitialize(g_W, g_H);
                if (!DwmGpuStartContinues(&gpuStart, InitializeResult, GetTickCount()))
                {
                    DwmLog("DWM: Direct3D composition unavailable; falling back to direct display output\n");
                    goto Cleanup;
                }
                if (InitializeResult == DWM_GPU_INITIALIZE_READY)
                    DwmLog("DWM: native Direct3D compositor available on the new output\n");
            }
            g_lastFrameQpc = 0;
            forceFull = backdropStale = TRUE;
            DwmPointerOutputChanged(&g_pointer);
            screenCaptureProbes = 0;
            screenMirrorNeeded = 0;
            screenMirrorPrimed = FALSE;
            continue;
        }

        BOOL dcompChanged = FALSE;
        BOOL dcompAnimating = FALSE;
        ULONGLONG dcompBatchSeq = 0;

        DwmVisualTreePull(&dcompBatchSeq, &dcompChanged, &dcompAnimating);

        pointerChanged = DwmPointerUpdate(hdcScreen, hdr);
        screenRead = hdr->ScreenReadRequest;
        captureStamp = hdr->CaptureStamp;
        if (occludedService)
        {
            BOOL newDxFrame = DwmHasNewDxFrame(wins, hdr->Count);
            DWORD sinceCompose = GetTickCount() - occludedComposeLast;

            /* An occluded output composes readers and commits at once and other updates once per refresh period; the fetch has already consumed a Direct3D frame. */
            forceFull = TRUE;
            if (screenRead == 0 && (screenMirrorNeeded == 0 || screenMirrorPrimed) &&
                !dcompChanged && !hdr->DCompPending)
            {
                if (newDxFrame)
                {
                    for (i = 0; i < hdr->Count; ++i)
                        DwmDxAcknowledgeSurface(&wins[i]);
                    DwmDxIdleFrames(NULL, 0);
                    DwmVisualTreeAcknowledge(dcompBatchSeq);
                    DwmKmPresented(DWM_PRESENTED_OCCLUDED);
                    continue;
                }
                if (sinceCompose < DWM_OCCLUDED_FRAME_MS)
                    Sleep(DWM_OCCLUDED_FRAME_MS - sinceCompose);
            }
            occludedComposeLast = GetTickCount();
        }
        if (hdr->Dirty == 0 && !hdr->DCompPending && !dcompChanged && !dcompAnimating &&
            !forceFull && !pointerChanged && screenRead == 0)
        {
            HANDLE WaitHandles[2] = {hStopEvent, hWake};

            DwmDxIdleFrames(NULL, 0);
            DwmVisualTreeAcknowledge(dcompBatchSeq);
            if (MsgWaitForMultipleObjects(ARRAYSIZE(WaitHandles), WaitHandles, FALSE,
                                          hdr->IdleRetryMs != 0 ? hdr->IdleRetryMs : INFINITE,
                                          QS_ALLINPUT) == WAIT_OBJECT_0)
                break;
            continue;
        }

        if (!DwmGpuComposeIsActive())
        {
            for (i = 0; i < hdr->Count; ++i)
                DwmDxAcknowledgeSurface(&wins[i]);
            DwmDxScanoutStopped();
            DwmDxIdleFrames(NULL, 0);
            DwmVisualTreeAcknowledge(dcompBatchSeq);
            forceFull = TRUE;
            if (MsgWaitForMultipleObjects(1, &hStopEvent, FALSE, 50, QS_ALLINPUT) == WAIT_OBJECT_0)
                break;
            continue;
        }

        {
            LONG pl, pt, pr, pb;
            BOOL redrawAll = forceFull || backdropStale;
            BOOL windowDamage = hdr->DmgR > hdr->DmgL && hdr->DmgB > hdr->DmgT;
            BOOL contentDamage = hdr->ContentR > hdr->ContentL && hdr->ContentB > hdr->ContentT;
            RECT damageParts[16];
            ULONG damagePartCount = 0;
            BOOL damageOverflow = FALSE;

            if (redrawAll ||
                (!windowDamage && !contentDamage && !pointerChanged && screenRead == 0 && !dcompChanged && !dcompAnimating))
            {
                pl = 0; pt = 0; pr = g_W; pb = g_H;
            }
            else
            {
                pl = g_W; pt = g_H; pr = 0; pb = 0;
                if (dcompChanged || dcompAnimating)
                {
                    BOOL anyDcompWin = FALSE;
                    for (i = 0; i < hdr->Count; ++i)
                    {
                        if (wins[i].DCompTargetFlags != 0 || DwmVisualTreeHasWindow(wins[i].WindowHandle))
                        {
                            anyDcompWin = TRUE;
                            /* Reserve slots for window, fallback content, and two pointer damage rectangles. */
                            if (damagePartCount + 4 < ARRAYSIZE(damageParts))
                            {
                                DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                               ARRAYSIZE(damageParts), &damageOverflow,
                                               (LONGLONG)wins[i].x - g_originX,
                                               (LONGLONG)wins[i].y - g_originY,
                                               (LONGLONG)wins[i].x + wins[i].cx - g_originX,
                                               (LONGLONG)wins[i].y + wins[i].cy - g_originY);
                            }
                            else
                            {
                                pl = 0; pt = 0; pr = g_W; pb = g_H;
                                damagePartCount = 0;
                                damageOverflow = TRUE;
                                break;
                            }
                        }
                    }
                    if (!anyDcompWin)
                    {
                        pl = 0; pt = 0; pr = g_W; pb = g_H;
                        damagePartCount = 0;
                        damageOverflow = TRUE;
                    }
                }
                if (windowDamage)
                {
                    DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                   ARRAYSIZE(damageParts), &damageOverflow,
                                   (LONGLONG)hdr->DmgL - g_originX - g_shadowMarginLeft,
                                   (LONGLONG)hdr->DmgT - g_originY - g_shadowMarginTop,
                                   (LONGLONG)hdr->DmgR - g_originX + g_shadowMarginRight,
                                   (LONGLONG)hdr->DmgB - g_originY + g_shadowMarginBottom);
                }
                if (contentDamage)
                {
                    static struct { ULONG SurfaceId; ULONGLONG UpdateId; } s_dxSeen[DWM_MAX_WINDOWS];
                    static ULONG s_dxSeenCount;
                    RECT splitRects[12];
                    RECT splitUnion = {0, 0, 0, 0};
                    ULONG splitCount = 0;
                    BOOL splitExact = TRUE;

                    for (i = 0; i < hdr->Count; ++i)
                    {
                        ULONG k;
                        ULONGLONG prevId = 0;
                        BOOL foundPrev = FALSE;

                        if (wins[i].DxGlobalShare == 0 || wins[i].DxUpdateId == 0)
                            continue;
                        for (k = 0; k < s_dxSeenCount; ++k)
                        {
                            if (s_dxSeen[k].SurfaceId == wins[i].SurfaceId)
                            {
                                prevId = s_dxSeen[k].UpdateId;
                                s_dxSeen[k].UpdateId = wins[i].DxUpdateId;
                                foundPrev = TRUE;
                                break;
                            }
                        }
                        if (!foundPrev && s_dxSeenCount < ARRAYSIZE(s_dxSeen))
                        {
                            s_dxSeen[s_dxSeenCount].SurfaceId = wins[i].SurfaceId;
                            s_dxSeen[s_dxSeenCount].UpdateId = wins[i].DxUpdateId;
                            ++s_dxSeenCount;
                        }
                        if (!foundPrev || prevId != wins[i].DxUpdateId)
                        {
                            const RECTL Layer = {0, 0,
                                (LONG)(wins[i].DxDrawWidth ? wins[i].DxDrawWidth : wins[i].DxWidth),
                                (LONG)(wins[i].DxDrawHeight ? wins[i].DxDrawHeight : wins[i].DxHeight)};
                            const BOOL Exact = wins[i].DxPreviousUpdateId != 0;
                            const ULONG Parts = Exact ? wins[i].DxDirty.Count : 1;
                            ULONG Part;

                            assert(Parts <= DWM_MAX_DX_DIRTY_RECTS);
                            for (Part = 0; Part < Parts; ++Part)
                            {
                                RECT wr = *(const RECT *)(Exact ? &wins[i].DxDirty.Rects[Part] : &Layer);

                                if (IsRectEmpty(&wr))
                                    continue;
                                OffsetRect(&wr, wins[i].x + wins[i].DxClientX, wins[i].y + wins[i].DxClientY);
                                if (splitCount < ARRAYSIZE(splitRects) &&
                                    damagePartCount + splitCount + 3 <= ARRAYSIZE(damageParts))
                                {
                                    splitRects[splitCount++] = wr;
                                    UnionRect(&splitUnion, &splitUnion, &wr);
                                }
                                else
                                {
                                    splitExact = FALSE;
                                }
                            }
                        }
                    }

                    if (splitExact && splitCount > 1 &&
                        splitUnion.left <= hdr->ContentL && splitUnion.top <= hdr->ContentT &&
                        splitUnion.right >= hdr->ContentR && splitUnion.bottom >= hdr->ContentB)
                    {
                        ULONG s;

                        for (s = 0; s < splitCount; ++s)
                        {
                            DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                           ARRAYSIZE(damageParts), &damageOverflow,
                                           (LONGLONG)splitRects[s].left - g_originX,
                                           (LONGLONG)splitRects[s].top - g_originY,
                                           (LONGLONG)splitRects[s].right - g_originX,
                                           (LONGLONG)splitRects[s].bottom - g_originY);
                        }
                    }
                    else
                    {
                        DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                       ARRAYSIZE(damageParts), &damageOverflow,
                                       (LONGLONG)hdr->ContentL - g_originX,
                                       (LONGLONG)hdr->ContentT - g_originY,
                                       (LONGLONG)hdr->ContentR - g_originX,
                                       (LONGLONG)hdr->ContentB - g_originY);
                    }
                }
                if (g_pointer.Composed || !IsRectEmpty(&g_pointer.Drawn))
                {
                    DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                   ARRAYSIZE(damageParts), &damageOverflow,
                                   (LONGLONG)g_pointer.Drawn.left - g_originX,
                                   (LONGLONG)g_pointer.Drawn.top - g_originY,
                                   (LONGLONG)g_pointer.Drawn.right - g_originX,
                                   (LONGLONG)g_pointer.Drawn.bottom - g_originY);
                    DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                   ARRAYSIZE(damageParts), &damageOverflow,
                                   (LONGLONG)g_pointer.Rect.left - g_originX,
                                   (LONGLONG)g_pointer.Rect.top - g_originY,
                                   (LONGLONG)g_pointer.Rect.right - g_originX,
                                   (LONGLONG)g_pointer.Rect.bottom - g_originY);
                }
                if (pr <= pl || pb <= pt)
                {
                    pl = min(pl, g_W - 1);
                    pt = min(pt, g_H - 1);
                    pr = pl + 1;
                    pb = pt + 1;
                }
            }

            for (i = 0; i < hdr->Count; ++i)
            {
                DwmSettingsApplyWindow(&Settings, &wins[i]);
                DwmScaleWindowBlur(&wins[i]);
            }

            forceFull = FALSE;

            if (pr > pl && pb > pt)
            {
                DPT_SCOPE FrameTrace;
                DPT_SCOPE AckTrace;
                ULONGLONG TraceDrawStart = 0, TraceDrawEnd = 0, TracePresentEnd = 0;
                BOOL gpuFrame = TRUE, gpuStale = FALSE, leftOut = FALSE;
                const RECTL *blurRectArray = (const RECTL *)(g_buf + hdr->BlurRectArrayBase);
                DWM_GPU_RESULT gpuResult;
                RECT gpuDamage[ARRAYSIZE(damageParts)] = {{pl, pt, pr, pb}};
                ULONG gpuDamageCount = 1;
                RECT gpuShadowMargins = {g_shadowMarginLeft, g_shadowMarginTop,
                                         g_shadowMarginRight, g_shadowMarginBottom};
                RECT canvas = {g_originX, g_originY, g_originX + g_W, g_originY + g_H};
                DWM_MOVE move = {0};

                if (backdropStale)
                {
                    RECT fullBackdrop = {0, 0, g_W, g_H};

                    POINT backdropViewport = DwmCanvasViewportOrigin(g_originX, g_originY);
                    BOOL backdropPainted;

                    SetViewportOrgEx(g_hdcBackdrop, backdropViewport.x, backdropViewport.y, NULL);
                    backdropPainted = PaintDesktop(g_hdcBackdrop);
                    SetViewportOrgEx(g_hdcBackdrop, 0, 0, NULL);
                    if (!backdropPainted &&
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

                FrameTrace = DptBegin(&g_DwmPresentTrace, DPT_FRAME);
                if (FrameTrace.Epoch && FrameTrace.Epoch == FetchTrace.Epoch)
                    FrameTrace.Start = FetchTrace.Start;
                assert(damagePartCount <= ARRAYSIZE(damageParts));
                assert(!damageOverflow || damagePartCount == 0);
                if (!redrawAll && damagePartCount != 0)
                {
                    memcpy(gpuDamage, damageParts, damagePartCount * sizeof(damageParts[0]));
                    gpuDamageCount = damagePartCount;
                }
                if (captureStamp != 0 && (screenRead != 0 || (screenMirrorNeeded != 0 && !screenMirrorPrimed)))
                {
                    static DWM_WIN captureWins[DWM_MAX_WINDOWS];
                    RECT excluded[ARRAYSIZE(gpuDamage)];
                    ULONG excludedCount = 0;

                    memcpy(captureWins, wins, hdr->Count * sizeof(wins[0]));
                    for (i = 0; i < hdr->Count; ++i)
                    {
                        if (!(wins[i].LayerFlags & DWM_WINDOW_CAPTURE_EXCLUDED))
                            continue;
                        captureWins[i].LayerFlags |= DWM_WINDOW_SHAPED;
                        captureWins[i].ShapeRectCount = 0;
                        DwmAddDamage(gpuDamage, &gpuDamageCount, ARRAYSIZE(gpuDamage), DwmWindowCover(&wins[i]));
                        DwmAddDamage(excluded, &excludedCount, ARRAYSIZE(excluded), DwmWindowCover(&wins[i]));
                    }
                    DwmGpuComposeScene(captureWins, hdr->Count, blurRectArray,
                                       hdr->BlurRectCount, g_originX, g_originY,
                                       redrawAll, DwmBlurRadius(), &gpuShadowMargins);
                    gpuFrame = DwmGpuComposeBegin(GetSysColor(COLOR_DESKTOP), g_backdropBits, backdropStale,
                                                  redrawAll ? NULL : gpuDamage, gpuDamageCount, TRUE);
                    if (gpuFrame)
                        backdropStale = FALSE;
                    gpuFrame = gpuFrame &&
                               DwmComposeWindows(captureWins, hdr->Count, blurRectArray, hdr->BlurRectCount, &gpuStale, &leftOut);
                    if (gpuFrame && DwmGpuComposeMirror(hdcScreen, screenRead, captureStamp))
                        screenMirrorPrimed = TRUE;
                    memcpy(gpuDamage, excluded, excludedCount * sizeof(excluded[0]));
                    gpuDamageCount = excludedCount;
                    if (g_pointer.Composed && g_pointer.Valid)
                        DwmAddDamage(gpuDamage, &gpuDamageCount, ARRAYSIZE(gpuDamage), g_pointer.Rect);
                    redrawAll = FALSE;
                }
                DwmGpuComposeScene(wins, hdr->Count, blurRectArray,
                                   hdr->BlurRectCount, g_originX, g_originY,
                                   redrawAll, DwmBlurRadius(), &gpuShadowMargins);
                gpuFrame = gpuFrame && DwmGpuComposeBegin(GetSysColor(COLOR_DESKTOP), g_backdropBits, backdropStale,
                                                          redrawAll ? NULL : gpuDamage, gpuDamageCount, FALSE);
                if (gpuFrame)
                    backdropStale = FALSE;

                DwmStatCounter(&statBackdropEnd);
                if (FrameTrace.Epoch)
                    TraceDrawStart = DptNow();

                DwmStatThreadTime(&statDrawCpuStart);
                gpuFrame = gpuFrame && DwmComposeWindows(wins, hdr->Count, blurRectArray, hdr->BlurRectCount, &gpuStale, &leftOut);

                if (gpuFrame && captureStamp == 0 && (screenRead != 0 || (screenMirrorNeeded != 0 && !screenMirrorPrimed)))
                {
                    if (DwmGpuComposeMirror(hdcScreen, screenRead, 0))
                        screenMirrorPrimed = TRUE;
                }
                if (gpuFrame && g_pointer.Composed && g_pointer.Valid)
                {
                    RECT PointerRect = g_pointer.Rect;

                    OffsetRect(&PointerRect, -g_originX, -g_originY);
                    gpuFrame = DwmGpuComposePointer(&PointerRect);
                }
                if (gpuFrame && !leftOut && !dcompAnimating && !dcompChanged && !fading &&
                    DwmFindMove(&g_places, wins, hdr->Count, &gpuShadowMargins, &canvas, &g_pointer, &move))
                {
                    OffsetRect(&move.Rect, -g_originX, -g_originY);
                    DwmGpuComposeMoved(&move.Rect, move.Offset);
                }
                else
                {
                    DwmGpuComposeMoved(NULL, move.Offset);
                }
                g_places.Valid = FALSE;
                g_pointer.Drawn = g_pointer.Rect;

                DwmStatThreadTime(&statDrawCpuEnd);
                if (statDrawCpuStart.Valid && statDrawCpuEnd.Valid)
                {
                    g_statGpuDrawKernel100ns += statDrawCpuEnd.Kernel - statDrawCpuStart.Kernel;
                    g_statGpuDrawUser100ns += statDrawCpuEnd.User - statDrawCpuStart.User;
                }
                DwmStatCounter(&statComposeEnd);
                if (FrameTrace.Epoch)
                    TraceDrawEnd = DptNow();

                if (gpuFrame && DwmGpuComposeClientCopiesRetired())
                {
                    AckTrace = DptBegin(&g_DwmPresentTrace, DPT_ACK);
                    for (i = 0; i < hdr->Count; ++i)
                        DwmDxAcknowledgeSurface(&wins[i]);
                    DptEnd(&g_DwmPresentTrace, AckTrace, TRUE, 0);
                }

                if (hdr->FlipDirect)
                {
                    RECT Direct = {hdr->FlipL, hdr->FlipT, hdr->FlipR, hdr->FlipB};

                    OffsetRect(&Direct, -g_originX, -g_originY);
                    DwmGpuComposeDirectOutput(&Direct);
                }
                else
                {
                    DwmGpuComposeDirectOutput(NULL);
                }
                gpuResult = gpuFrame ? DwmGpuComposeEnd() :
                            gpuStale ? DwmGpuComposeRetry() : DwmGpuComposeAbort();
                if (FrameTrace.Epoch)
                    TracePresentEnd = DptNow();
                if (gpuResult == DWM_GPU_COMPLETE || gpuResult == DWM_GPU_DEFERRED)
                {
                    DwmStatCounter(&statPresentEnd);
                    AckTrace = DptBegin(&g_DwmPresentTrace, DPT_ACK);
                    for (i = 0; i < hdr->Count; ++i)
                        DwmDxAcknowledgeSurface(&wins[i]);
                    DwmVisualTreeAcknowledge(dcompBatchSeq);
                    DptEnd(&g_DwmPresentTrace, AckTrace, TRUE, 0);
                }
                if (gpuResult == DWM_GPU_COMPLETE)
                {
                    if (!leftOut)
                        DwmRecordPlaces(&g_places, wins, hdr->Count, &gpuShadowMargins, &canvas);
                    DwmObserveFlip(hdr, wins, g_pointer.Composed && hdr->PointerHandle ? &g_pointer.Rect : NULL, dcompAnimating || dcompChanged || fading);
                    DwmKmPresented(DWM_PRESENTED_FRAME);
                    if (screenMirrorNeeded == 0 && screenCaptureProbes < 16)
                    {
                        ++screenCaptureProbes;
                        GetPixel(hdcScreen, 0, 0);
                        ExtEscape(hdcScreen, CDD_ESCAPE_MIRROR_NEEDED, 0, NULL,
                                  sizeof(screenMirrorNeeded), (LPSTR)&screenMirrorNeeded);
                    }
                    g_lastFrameQpc = (ULONGLONG)statFrameStart.QuadPart;
                    DwmFrameStat(
                        (ULONGLONG)(statBackdropEnd.QuadPart - statFrameStart.QuadPart),
                        (ULONGLONG)(statComposeEnd.QuadPart - statBackdropEnd.QuadPart),
                        (ULONGLONG)(statPresentEnd.QuadPart - statComposeEnd.QuadPart),
                        (ULONGLONG)((pr - pl) * (pb - pt)));
                    DptEnd(&g_DwmPresentTrace, FrameTrace, TRUE, 0);
                    DwmPresentTraceFrame(FrameTrace, TraceDrawStart, TraceDrawEnd, TracePresentEnd);
                    ++g_frameSeq;
                    if ((g_frameSeq & 255) == 0)
                        DwmSweepViews();
                    forceFull = screenMirrorNeeded != 0 && !screenMirrorPrimed;
                    if (DwmGpuRedrawAfterLeftOut(&leftOutFrames, leftOut))
                        forceFull = TRUE;
                    continue;
                }
                DptEnd(&g_DwmPresentTrace, FrameTrace, gpuResult == DWM_GPU_DEFERRED, 0);
                if (gpuResult == DWM_GPU_RETRY)
                {
                    DwmVisualTreeAcknowledge(dcompBatchSeq);
                    forceFull = TRUE;
                    continue;
                }
                if (gpuResult == DWM_GPU_DEFERRED)
                {
                    if (!gpuDeferred)
                        DwmLog("DWM: GPU output occluded; retaining composition until it is available\n");
                    gpuDeferred = TRUE;
                    gpuLastOutputCheck = GetTickCount();
                    forceFull = TRUE;
                    DwmDxScanoutStopped();
                    DwmKmPresented(DWM_PRESENTED_OCCLUDED);
                    continue;
                }
                DwmGpuComposeShutdown();
                DwmDxScanoutStopped();
                for (i = 0; i < hdr->Count; ++i)
                    DwmDxAcknowledgeSurface(&wins[i]);
                DwmVisualTreeAcknowledge(dcompBatchSeq);
                if (DwmGpuComposeInitialize(g_W, g_H) == DWM_GPU_INITIALIZE_READY)
                {
                    gpuStart.Started = TRUE;
                    DwmLog("DWM: Direct3D device and swapchain recreated after frame failure\n");
                    forceFull = TRUE;
                    continue;
                }
                DwmLog("DWM: Direct3D device recreation deferred\n");
                forceFull = TRUE;
                continue;
            }
            DwmVisualTreeAcknowledge(dcompBatchSeq);
        }

        g_frameSeq++;
        if ((g_frameSeq & 255) == 0)
            DwmSweepViews();
    }

Cleanup:
    if (SettingsWindow != NULL)
        DwmWindowThreadDestroy(SettingsWindow);
    DwmVisualTreeShutdown();
    DwmGpuComposeShutdown();
    DwmDxCleanupSurfaces();
    for (ViewIndex = 0; ViewIndex < DWM_VIEW_CACHE_SIZE; ++ViewIndex)
        DwmDropView(&g_views[ViewIndex]);
    if (g_hdcBackdrop != NULL)
    {
        DeleteDC(g_hdcBackdrop);
        g_hdcBackdrop = NULL;
    }
    if (g_hbmBackdrop != NULL)
    {
        DeleteObject(g_hbmBackdrop);
        g_hbmBackdrop = NULL;
    }
    g_backdropBits = NULL;
    (void)NtDCompositionDestroyConnection(hConnection);
    RtlZeroMemory(&att, sizeof(att));
    att.Attach = 0;
    (void)DwmKmAttach((DWORD_PTR)&att);
    CloseHandle(hWake);
    ReleaseDC(NULL, hdcScreen);
}

DWORD WINAPI
DwmCoreCompositorThread(LPVOID Parameter)
{
    if (!DwmWindowThreadStart())
        DwmLog("DWM: no window thread; windows answer between frames\n");
    do
    {
        g_composeDetached = FALSE;
        DwmComposeLoop((HANDLE)Parameter);
    } while (g_composeDetached && WaitForSingleObject((HANDLE)Parameter, 0) != WAIT_OBJECT_0);
    DwmWindowThreadStop();
    return 0;
}
