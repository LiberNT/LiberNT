/*
 * PROJECT:     LiberNT Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3D-only compositor loop: pulls frame metadata from win32k, maps
 *              per-window section surfaces read-only and drives Direct3D composition.
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <stdio.h>
#include <dpfilter.h>
#include <libernt/dwmcore.h>
#include <libernt/dwmframe.h>
#include <libernt/ntdcomp.h>

#include "backdrop.h"
#include "canvas.h"
#include "dxsurface.h"
#include "gpucomp.h"
#include "gpupointer.h"
#include "gpuretry.h"
#include "presenttrace.h"
#include "settings.h"
#include "visualtree.h"

DWORD_PTR NTAPI NtUserCallOneParam(DWORD_PTR Param, DWORD Routine);
ULONG __cdecl DbgPrintEx(ULONG ComponentId, ULONG Level, PCSTR Format, ...);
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
        else if (g_views[i].Used && g_views[i].Id == w->SurfaceId &&
                 (sameIdOldest == NULL ||
                  g_views[i].LastSeenFrame < sameIdOldest->LastSeenFrame))
            sameIdOldest = &g_views[i];
    }
    if (slot != NULL && slot->Used)
    {
        slot->LastSeenFrame = g_frameSeq;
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
    return slot->View;
}

static void
DwmApplyResizeBorders(PDWM_WIN Window, PRECTL BlurRects, ULONG BlurRectTotal)
{
    LONG Left = Window->ResizeBorderLeft, Right = Window->ResizeBorderRight;
    LONG Bottom = Window->ResizeBorderBottom;
    ULONG Button;

    Window->ResizeBorderLeft = Window->ResizeBorderRight = Window->ResizeBorderBottom = 0;
    Window->SourceX = Window->SourceY = 0;
    if (Left < 0 || Right < 0 || Bottom < 0 || (Left == 0 && Right == 0 && Bottom == 0) ||
        Window->cx <= Left + Right || Window->cy <= Bottom)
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

        Window->AnimX += AnimLeft;
        Window->AnimCx -= AnimLeft + AnimRight;
        Window->AnimCy -= (LONG)((LONGLONG)Bottom * Window->AnimCy / Window->cy);
    }
    Window->x += Left;
    Window->cx -= Left + Right;
    Window->cy -= Bottom;
    Window->SourceX = Left;
    Window->ClientX -= Left;
    Window->DxClientX -= Left;
    Window->DxClip.left -= Left;
    Window->DxClip.right -= Left;
    for (Button = 0; Button < DWM_CAPTION_BUTTONS; ++Button)
    {
        Window->CaptionButtons[Button].left -= Left;
        Window->CaptionButtons[Button].right -= Left;
    }
    if (Window->BlurRectBase <= BlurRectTotal && Window->BlurRectCount <= BlurRectTotal - Window->BlurRectBase)
    {
        ULONG Index;

        for (Index = 0; Index < Window->BlurRectCount; ++Index)
        {
            BlurRects[Window->BlurRectBase + Index].left -= Left;
            BlurRects[Window->BlurRectBase + Index].right -= Left;
        }
    }
}

static void
DwmSweepViews(void)
{
    ULONG i;

    for (i = 0; i < DWM_VIEW_CACHE_SIZE; i++)
    {
        if (g_views[i].Used && (g_frameSeq - g_views[i].LastSeenFrame) > 256)
            DwmDropView(&g_views[i]);
    }
}

#define DWM_SHADOW_WIDE_EXTENT_96               24
#define DWM_SHADOW_TOP_MARGIN_96                12
#define DWM_SHADOW_BOTTOM_MARGIN_96             32
#define DWM_SHADOW_ACTIVE_OFFSET_NUMERATOR_96   32
#define DWM_SHADOW_INACTIVE_OFFSET_NUMERATOR_96 18
#define DWM_SHADOW_OFFSET_DENOMINATOR_96        3
#define DWM_SHADOW_ACTIVE_WIDE_OPACITY          280
#define DWM_SHADOW_ACTIVE_TIGHT_OPACITY         220
#define DWM_SHADOW_INACTIVE_WIDE_OPACITY        190
#define DWM_SHADOW_INACTIVE_TIGHT_OPACITY       150
#define DWM_SHADOW_DARK_ACTIVE_WIDE_OPACITY     560
#define DWM_SHADOW_DARK_ACTIVE_TIGHT_OPACITY    550
#define DWM_SHADOW_DARK_INACTIVE_OPACITY        370

#define DWM_BLUR_RADIUS_96                      10
#define DWM_BLUR_RADIUS_MAX                     48

static LONG g_shadowDpi;
static LONG g_shadowMarginLeft;
static LONG g_shadowMarginTop;
static LONG g_shadowMarginRight;
static LONG g_shadowMarginBottom;
static LONG g_shadowActiveOffset;
static LONG g_shadowInactiveOffset;

static void
DwmShadowInit(HDC hdcScreen)
{
    LONG dpi = GetDeviceCaps(hdcScreen, LOGPIXELSX);
    LONG wideExtent, support;

    if (dpi <= 0)
        dpi = 96;
    if (g_shadowDpi == dpi && g_shadowMarginLeft != 0)
        return;

    wideExtent = MulDiv(DWM_SHADOW_WIDE_EXTENT_96, dpi, 96);
    support = MulDiv(DWM_SHADOW_BOTTOM_MARGIN_96, dpi, 96);
    if (wideExtent < 3)
        wideExtent = 3;
    if (support < wideExtent)
        support = wideExtent;

    g_shadowDpi = dpi;
    g_shadowMarginLeft = wideExtent;
    g_shadowMarginTop = MulDiv(DWM_SHADOW_TOP_MARGIN_96, dpi, 96);
    g_shadowMarginRight = wideExtent;
    g_shadowMarginBottom = support;
    g_shadowActiveOffset = MulDiv(
        DWM_SHADOW_ACTIVE_OFFSET_NUMERATOR_96, dpi,
        96 * DWM_SHADOW_OFFSET_DENOMINATOR_96);
    g_shadowInactiveOffset = MulDiv(
        DWM_SHADOW_INACTIVE_OFFSET_NUMERATOR_96, dpi,
        96 * DWM_SHADOW_OFFSET_DENOMINATOR_96);
}

static LONG
DwmBlurRadius(void)
{
    LONG Radius = MulDiv(DWM_BLUR_RADIUS_96,
                         g_shadowDpi > 0 ? g_shadowDpi : 96, 96);

    if (Radius < 1)
        Radius = 1;
    if (Radius > DWM_BLUR_RADIUS_MAX)
        Radius = DWM_BLUR_RADIUS_MAX;
    return Radius;
}

static void
DwmUnionDamage(LONG *Left, LONG *Top, LONG *Right, LONG *Bottom,
               RECT *Parts, ULONG *PartCount,
               LONGLONG L, LONGLONG T, LONGLONG R, LONGLONG B)
{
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
DwmPrimaryOutputChanged(WCHAR *LastDevice, int *LastMonitors)
{
    MONITORINFOEXW Info;
    int Monitors = GetSystemMetrics(SM_CMONITORS);

    ZeroMemory(&Info, sizeof(Info));
    Info.cbSize = sizeof(Info);
    if (!GetMonitorInfoW(MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY), (MONITORINFO *)&Info) ||
        !DwmOutputsChanged(LastDevice, Info.szDevice, *LastMonitors, Monitors))
        return FALSE;
    lstrcpynW(LastDevice, Info.szDevice, CCHDEVICENAME);
    *LastMonitors = Monitors;
    return TRUE;
}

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
DwmComposeWindowShadow(LONG scrW, LONG scrH, const DWM_WIN *w)
{
    DWM_WIN AnimatedWindow;
    MONITORINFO monitorInfo;
    HMONITOR monitor;
    RECT ownerRect;
    LONGLONG ownerX, ownerY, ownerRight, ownerBottom;
    LONGLONG shadowLeft, shadowTop, shadowRight, shadowBottom;
    LONG x0, y0, x1, y1;
    ULONG wideOpacity, tightOpacity, windowAlpha = 255;
    LONG verticalOffset;
    BOOL active, dark;
    RECT Bounds;

    if (w->AnimFlags != 0)
    {
        if (w->AnimCx <= 0 || w->AnimCy <= 0)
            return TRUE;
        AnimatedWindow = *w;
        AnimatedWindow.x = w->AnimX;
        AnimatedWindow.y = w->AnimY;
        AnimatedWindow.cx = w->AnimCx;
        AnimatedWindow.cy = w->AnimCy;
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

        if (monitorInfo.rcWork.left > monitorInfo.rcMonitor.left && shadowLeft < workLeft)
            shadowLeft = workLeft;
        if (monitorInfo.rcWork.top > monitorInfo.rcMonitor.top && shadowTop < workTop)
            shadowTop = workTop;
        if (monitorInfo.rcWork.right < monitorInfo.rcMonitor.right && shadowRight > workRight)
            shadowRight = workRight;
        if (monitorInfo.rcWork.bottom < monitorInfo.rcMonitor.bottom && shadowBottom > workBottom)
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

    active = (w->LayerFlags & DWM_WINDOW_ACTIVE) != 0;
    dark = (w->LayerFlags & DWM_WINDOW_DARK) != 0;
    verticalOffset = active ? g_shadowActiveOffset : g_shadowInactiveOffset;
    if (dark)
    {
        if (active)
        {
            wideOpacity = DWM_SHADOW_DARK_ACTIVE_WIDE_OPACITY;
            tightOpacity = DWM_SHADOW_DARK_ACTIVE_TIGHT_OPACITY;
        }
        else
        {
            wideOpacity = DWM_SHADOW_DARK_INACTIVE_OPACITY;
            tightOpacity = 0;
        }
    }
    else if (active)
    {
        wideOpacity = DWM_SHADOW_ACTIVE_WIDE_OPACITY;
        tightOpacity = DWM_SHADOW_ACTIVE_TIGHT_OPACITY;
    }
    else
    {
        wideOpacity = DWM_SHADOW_INACTIVE_WIDE_OPACITY;
        tightOpacity = DWM_SHADOW_INACTIVE_TIGHT_OPACITY;
    }
    if (w->LayerFlags & DWM_LWA_ALPHA)
        windowAlpha = w->Alpha;

    SetRect(&Bounds, x0, y0, x1, y1);
    return DwmGpuComposeShadow(&Bounds, ownerX, ownerY, w->cx, w->cy,
                               verticalOffset, g_shadowMarginLeft,
                               (LONG)min(w->CornerRadius, (ULONG)min(w->cx / 2, w->cy / 2)),
                               active, wideOpacity, tightOpacity, windowAlpha);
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
    if (restoreGpu && DwmGpuComposeInitialize(W, H) != DWM_GPU_INITIALIZE_READY)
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
    BOOL pointerChanged;
    ULONG screenRead = 0;
    ULONG screenCaptureProbes = 0;
    LONG screenMirrorNeeded = 0;
    BOOL screenMirrorPrimed = FALSE;
    BOOL gpuDeferred = FALSE;
    BOOL occludedService = FALSE;
    DWORD occludedComposeLast = 0;
    DWORD gpuLastOutputCheck = 0;
    DWORD gpuRetryLast = GetTickCount();
    ULONG gpuRetryFailures = 0;
    BOOL gpuPreparing = FALSE;
    BOOL compositionStarted = FALSE;
    WCHAR primaryOutput[CCHDEVICENAME] = L"";
    int outputMonitors = 0;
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
        ReleaseDC(NULL, hdcScreen);
        return;
    }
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

    RtlZeroMemory(&att, sizeof(att));
    att.Attach = 1;
    if ((LONG)NtUserCallOneParam((DWORD_PTR)&att, DWM_ROUTINE_ATTACH) < 0)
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
        (void)NtUserCallOneParam((DWORD_PTR)&att, DWM_ROUTINE_ATTACH);
        CloseHandle(hWake);
        ReleaseDC(NULL, hdcScreen);
        return;
    }

    DwmCreateSessionShutdownEvent();

    InitializeResult = DwmGpuComposeInitialize(g_W, g_H);
    if (InitializeResult == DWM_GPU_INITIALIZE_READY)
    {
        compositionStarted = TRUE;
        DwmLog("DWM: Direct3D composition enabled; GPU copy to scanout\n");
    }
    else if (InitializeResult == DWM_GPU_INITIALIZE_FAILED)
    {
        DwmLog("DWM: Direct3D composition unavailable; falling back to direct display output\n");
        goto Cleanup;
    }
    gpuPreparing = InitializeResult == DWM_GPU_INITIALIZE_PENDING;

    if (DwmSettingsRead(&Settings.Effects) != ERROR_SUCCESS)
        DwmLog("DWM: could not read effect preferences\n");
    SettingsWindow = DwmSettingsCreateWindow(GetModuleHandleW(NULL), &Settings);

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
        if (Settings.Changed)
        {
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
                if (DwmGpuComposeInitialize(g_W, g_H) == DWM_GPU_INITIALIZE_READY)
                {
                    compositionStarted = TRUE;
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
            gpuRetryFailures = 0;
        }
        else if (DwmGpuComposePreparing())
        {
            gpuPreparing = TRUE;
        }
        else if (gpuPreparing || DwmGpuRetryDue(GetTickCount(), gpuRetryLast, gpuRetryFailures))
        {
            BOOL prepared = gpuPreparing;

            gpuPreparing = FALSE;
            gpuRetryLast = GetTickCount();
            InitializeResult = DwmGpuComposeInitialize(g_W, g_H);
            if (InitializeResult == DWM_GPU_INITIALIZE_READY)
            {
                compositionStarted = TRUE;
                DwmLog(prepared ? "DWM: Direct3D composition enabled; GPU copy to scanout\n"
                                : "DWM: Direct3D compositor available again\n");
                forceFull = TRUE;
                g_lastFrameQpc = 0;
            }
            else if (InitializeResult == DWM_GPU_INITIALIZE_PENDING)
            {
                gpuPreparing = TRUE;
            }
            else if (!compositionStarted)
            {
                DwmLog("DWM: Direct3D composition unavailable; falling back to direct display output\n");
                goto Cleanup;
            }
            else if (gpuRetryFailures < DWM_GPU_RETRY_MAX_DOUBLINGS)
            {
                ++gpuRetryFailures;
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

        if (hdr->Magic != DWM_FRAME_MAGIC ||
            hdr->WinArrayBase != DWM_WINARRAY_BASE ||
            hdr->BlurRectArrayBase != DWM_BLURRECTARRAY_BASE ||
            hdr->Count > DWM_MAX_WINDOWS ||
            hdr->BlurRectCount > DWM_MAX_BLUR_RECTS ||
            hdr->ScreenW > MAXLONG || hdr->ScreenH > MAXLONG)
        {
            DwmLog("DWM: invalid frame metadata\n");
            Sleep(50);
            continue;
        }

        wins = (PDWM_WIN)(g_buf + hdr->WinArrayBase);
        DwmDxHoldFrames(wins, hdr->Count);
        DwmDxSweepSurfaces(wins, hdr->Count);
        for (i = 0; i < hdr->Count; ++i)
            DwmApplyResizeBorders(&wins[i], (PRECTL)(g_buf + hdr->BlurRectArrayBase), hdr->BlurRectCount);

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
            {
                char Diag[160];
                _snprintf(Diag, sizeof(Diag), "DIAG(multimon) DWM canvas %ldx%ld at %ld,%ld, primary %ldx%ld\n",
                          (LONG)vw, (LONG)vh, g_originX, g_originY, primW, primH);
                Diag[sizeof(Diag) - 1] = 0;
                DwmLog(Diag);
            }
            DwmShadowInit(hdcScreen);
            if (!DwmGpuComposeIsActive() && DwmGpuComposeInitialize(g_W, g_H) == DWM_GPU_INITIALIZE_READY)
            {
                compositionStarted = TRUE;
                DwmLog("DWM: native Direct3D compositor available\n");
            }
            g_lastFrameQpc = 0;
            forceFull = TRUE;
            g_pointer.GpuActive = FALSE;
            screenCaptureProbes = 0;
            screenMirrorNeeded = 0;
            screenMirrorPrimed = FALSE;
            continue;
        }

        if (DwmPrimaryOutputChanged(primaryOutput, &outputMonitors))
        {
            {
                char Diag[200];
                _snprintf(Diag, sizeof(Diag), "DIAG(multimon) DWM primary output now %ls, canvas origin %ld,%ld, virtual %d,%d\n",
                          primaryOutput, g_originX, g_originY, GetSystemMetrics(SM_XVIRTUALSCREEN), GetSystemMetrics(SM_YVIRTUALSCREEN));
                Diag[sizeof(Diag) - 1] = 0;
                DwmLog(Diag);
            }
            if (DwmGpuComposeOutputMoved())
            {
                DwmGpuComposeShutdown();
                DwmLog("DWM: the desktop moved to an output the Direct3D compositor does not scan out\n");
            }
            gpuRetryFailures = 0;
            gpuRetryLast = GetTickCount();
            if (!DwmGpuComposeIsActive() && DwmGpuComposeInitialize(g_W, g_H) == DWM_GPU_INITIALIZE_READY)
            {
                compositionStarted = TRUE;
                DwmLog("DWM: native Direct3D compositor available on the new output\n");
            }
            g_lastFrameQpc = 0;
            forceFull = TRUE;
            g_pointer.GpuActive = FALSE;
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
                    NtUserCallOneParam(DWM_PRESENTED_OCCLUDED, DWM_ROUTINE_PRESENTED);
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

            if (dcompBatchSeq != 0)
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
            DwmVisualTreeAcknowledge(dcompBatchSeq);
            forceFull = TRUE;
            if (MsgWaitForMultipleObjects(1, &hStopEvent, FALSE, 50, QS_ALLINPUT) == WAIT_OBJECT_0)
                break;
            continue;
        }

        {
            LONG pl, pt, pr, pb;
            BOOL refreshBackdrop = forceFull || hdr->FullDamage;
            BOOL windowDamage = hdr->DmgR > hdr->DmgL && hdr->DmgB > hdr->DmgT;
            BOOL contentDamage = hdr->ContentR > hdr->ContentL && hdr->ContentB > hdr->ContentT;
            RECT damageParts[8];
            ULONG damagePartCount = 0;

            if (forceFull || hdr->FullDamage ||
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
                            if (damagePartCount + 2 < ARRAYSIZE(damageParts))
                            {
                                DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                               (LONGLONG)wins[i].x - g_originX,
                                               (LONGLONG)wins[i].y - g_originY,
                                               (LONGLONG)wins[i].x + wins[i].cx - g_originX,
                                               (LONGLONG)wins[i].y + wins[i].cy - g_originY);
                            }
                            else
                            {
                                pl = 0; pt = 0; pr = g_W; pb = g_H;
                                damagePartCount = 0;
                                break;
                            }
                        }
                    }
                    if (!anyDcompWin)
                    {
                        pl = 0; pt = 0; pr = g_W; pb = g_H;
                        damagePartCount = 0;
                    }
                }
                if (windowDamage)
                {
                    DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                   (LONGLONG)hdr->DmgL - g_originX - g_shadowMarginLeft,
                                   (LONGLONG)hdr->DmgT - g_originY - g_shadowMarginTop,
                                   (LONGLONG)hdr->DmgR - g_originX + g_shadowMarginRight,
                                   (LONGLONG)hdr->DmgB - g_originY + g_shadowMarginBottom);
                }
                if (contentDamage)
                {
                    static struct { ULONG SurfaceId; ULONGLONG UpdateId; } s_dxSeen[DWM_MAX_WINDOWS];
                    static ULONG s_dxSeenCount;
                    RECT splitRects[6];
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
                            RECT wr = {
                                wins[i].x + wins[i].DxClientX,
                                wins[i].y + wins[i].DxClientY,
                                wins[i].x + wins[i].DxClientX + (LONG)(wins[i].DxDrawWidth ? wins[i].DxDrawWidth : wins[i].DxWidth),
                                wins[i].y + wins[i].DxClientY + (LONG)(wins[i].DxDrawHeight ? wins[i].DxDrawHeight : wins[i].DxHeight)
                            };
                            if (wr.right > wr.left && wr.bottom > wr.top)
                            {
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
                                           (LONGLONG)splitRects[s].left - g_originX,
                                           (LONGLONG)splitRects[s].top - g_originY,
                                           (LONGLONG)splitRects[s].right - g_originX,
                                           (LONGLONG)splitRects[s].bottom - g_originY);
                        }
                    }
                    else
                    {
                        DwmUnionDamage(&pl, &pt, &pr, &pb, damageParts, &damagePartCount,
                                       (LONGLONG)hdr->ContentL - g_originX,
                                       (LONGLONG)hdr->ContentT - g_originY,
                                       (LONGLONG)hdr->ContentR - g_originX,
                                       (LONGLONG)hdr->ContentB - g_originY);
                    }
                }
                if (g_pointer.Composed)
                {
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
                    pl = min(pl, g_W - 1);
                    pt = min(pt, g_H - 1);
                    pr = pl + 1;
                    pb = pt + 1;
                }
            }

            for (i = 0; i < hdr->Count; ++i)
                DwmSettingsApplyWindow(&Settings, &wins[i]);

            forceFull = FALSE;

            if (pr > pl && pb > pt)
            {
                DPT_SCOPE FrameTrace;
                DPT_SCOPE AckTrace;
                ULONGLONG TraceDrawStart = 0, TraceDrawEnd = 0, TracePresentEnd = 0;
                BOOL gpuFrame, gpuStale = FALSE;
                DWM_GPU_RESULT gpuResult;
                RECT gpuDamage[ARRAYSIZE(damageParts)] = {{pl, pt, pr, pb}};
                ULONG gpuDamageCount = 1;
                RECT gpuShadowMargins = {g_shadowMarginLeft, g_shadowMarginTop,
                                         g_shadowMarginRight, g_shadowMarginBottom};

                if (refreshBackdrop)
                {
                    RECT fullBackdrop = {0, 0, g_W, g_H};

                    pl = 0; pt = 0; pr = g_W; pb = g_H;
                    gpuDamage[0] = fullBackdrop;
                    gpuDamageCount = 1;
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
                if (!refreshBackdrop && damagePartCount != 0)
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
                if (FrameTrace.Epoch)
                    TraceDrawStart = DptNow();

                DwmStatThreadTime(&statDrawCpuStart);
                for (i = 0; gpuFrame && i < hdr->Count; i++)
                {
                    const BYTE *gpix = NULL;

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
                    {
                        const RECTL *blurRects = wins[i].BlurRectCount != 0 ?
                            &((const RECTL *)(g_buf + hdr->BlurRectArrayBase))[wins[i].BlurRectBase] : NULL;
                        ULONG blurRadius = DwmBlurRadius();

                        if (!DwmGpuComposeCaptureBackdrop(&wins[i], blurRects, g_originX, g_originY, blurRadius) ||
                            !DwmComposeWindowShadow(g_W, g_H, &wins[i]) ||
                            !DwmGpuComposeBlurWindow(&wins[i], blurRects, g_originX, g_originY, blurRadius) ||
                            !DwmGpuComposeWindow(&wins[i], gpix, g_originX, g_originY) ||
                            !DwmGpuComposeWindowExtendedButtons(&wins[i], g_originX, g_originY) ||
                            !DwmGpuComposeVisualTree(&wins[i], FALSE, g_originX, g_originY) ||
                            !DwmGpuComposeVisualTree(&wins[i], TRUE, g_originX, g_originY) ||
                            !DwmGpuComposeWindowChrome(&wins[i], g_originX, g_originY))
                        {
                            gpuFrame = FALSE;
                        }
                    }
                }

                if (gpuFrame && (screenRead != 0 || (screenMirrorNeeded != 0 && !screenMirrorPrimed)))
                {
                    if (DwmGpuComposeMirror(hdcScreen, screenRead))
                        screenMirrorPrimed = TRUE;
                }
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
                if (FrameTrace.Epoch)
                    TraceDrawEnd = DptNow();

                if (gpuFrame && DwmGpuComposeClientCopiesRetired())
                {
                    AckTrace = DptBegin(&g_DwmPresentTrace, DPT_ACK);
                    for (i = 0; i < hdr->Count; ++i)
                        DwmDxAcknowledgeSurface(&wins[i]);
                    DptEnd(&g_DwmPresentTrace, AckTrace, TRUE, 0);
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
                    NtUserCallOneParam(DWM_PRESENTED_FRAME, DWM_ROUTINE_PRESENTED);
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
                    NtUserCallOneParam(DWM_PRESENTED_OCCLUDED, DWM_ROUTINE_PRESENTED);
                    continue;
                }
                DwmGpuComposeShutdown();
                for (i = 0; i < hdr->Count; ++i)
                    DwmDxAcknowledgeSurface(&wins[i]);
                DwmVisualTreeAcknowledge(dcompBatchSeq);
                if (DwmGpuComposeInitialize(g_W, g_H) == DWM_GPU_INITIALIZE_READY)
                {
                    compositionStarted = TRUE;
                    DwmLog("DWM: Direct3D device and swapchain recreated after frame failure\n");
                    forceFull = TRUE;
                    continue;
                }
                DwmLog("DWM: Direct3D device recreation deferred\n");
                forceFull = TRUE;
                continue;
            }
            if (dcompBatchSeq != 0)
                DwmVisualTreeAcknowledge(dcompBatchSeq);
        }

        g_frameSeq++;
        if ((g_frameSeq & 255) == 0)
            DwmSweepViews();
    }

Cleanup:
    if (SettingsWindow != NULL)
        DestroyWindow(SettingsWindow);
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
