/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The desktop wallpaper the session keeps and its drawing by PaintDesktop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "gdi/gdip.h"
#include <ndk/inbvfuncs.h>
#include <ntstrsafe.h>
#include <libernt/dwmframe.h>

/* How the wallpaper covers a monitor, from the WallpaperStyle and TileWallpaper values the shell writes */
typedef enum _W32K_WALLPAPER_FIT
{
    W32kWallpaperCenter,
    W32kWallpaperTile,
    W32kWallpaperStretch,
    W32kWallpaperFit,
    W32kWallpaperFill,
    W32kWallpaperSpan
} W32K_WALLPAPER_FIT;

typedef struct _W32K_WALLPAPER_SESSION
{
    HBITMAP Bitmap;
    /* The darkened copy, made by the first paint the theme wants dimmed; Dim is then 1 above the thousandths taken away */
    HBITMAP DimBitmap;
    volatile LONG Dim;
    LONG Width;
    LONG Height;
    W32K_WALLPAPER_FIT Fit;
    ULONG Sequence;
    BOOLEAN BootScreen;
    BOOLEAN Applied;
    UNICODE_STRING Watermark;
    WCHAR WatermarkBuffer[128];
} W32K_WALLPAPER_SESSION, *PW32K_WALLPAPER_SESSION;

W32K_DEFINE_SESSION_PART(W32kWallpaperSession, W32K_WALLPAPER_SESSION, NULL);

#define W32kWallpaperOf() W32K_FULL_SESSION(W32kWallpaperSession, W32K_WALLPAPER_SESSION)

static
W32K_WALLPAPER_FIT
W32kWallpaperFitOf(
    _In_ LONG Style,
    _In_ LONG Tile)
{
    switch (Style)
    {
        case 2:
            return W32kWallpaperStretch;
        case 6:
            return W32kWallpaperFit;
        case 10:
            return W32kWallpaperFill;
        case 22:
            return W32kWallpaperSpan;
        default:
            /* FIXME: a style value the shell does not write is taken as centred or tiled */
            return (Tile != 0) ? W32kWallpaperTile : W32kWallpaperCenter;
    }
}

static
VOID
W32kDeleteWallpaper(
    _Inout_ PW32K_WALLPAPER_SESSION Wallpaper)
{
    HBITMAP Bitmap = Wallpaper->Bitmap;
    HBITMAP DimBitmap = Wallpaper->DimBitmap;

    ASSERT(W32kIsUserLockedExclusive());

    Wallpaper->Bitmap = NULL;
    Wallpaper->DimBitmap = NULL;
    Wallpaper->Dim = 0;
    Wallpaper->Width = 0;
    Wallpaper->Height = 0;
    if (Bitmap != NULL)
        NtGdiDeleteObjectApp(Bitmap);
    if (DimBitmap != NULL)
        NtGdiDeleteObjectApp(DimBitmap);
}

#define W32K_MAX_WALLPAPER_DIM 500

/* The dim follows the mean luma of the wallpaper: clamp((luma - .32) * .9, 0, .5), in thousandths */
static
ULONG
W32kMeasureWallpaperDim(
    _In_ const SURFOBJ *Surface)
{
    ULONGLONG Sum = 0, Total;
    LONGLONG Excess;
    const ULONG *Row;
    LONG X, Y;

    ASSERT(Surface->iBitmapFormat == BMF_32BPP);
    ASSERT(Surface->sizlBitmap.cx > 0);
    ASSERT(Surface->sizlBitmap.cy > 0);

    for (Y = 0; Y < Surface->sizlBitmap.cy; Y++)
    {
        Row = (const ULONG *)((const UCHAR *)Surface->pvScan0 + (LONG_PTR)Y * Surface->lDelta);
        for (X = 0; X < Surface->sizlBitmap.cx; X++)
            Sum += 2126 * ((Row[X] >> 16) & 0xFF) + 7152 * ((Row[X] >> 8) & 0xFF) + 722 * (Row[X] & 0xFF);
    }
    Total = (ULONGLONG)Surface->sizlBitmap.cx * Surface->sizlBitmap.cy * 255;
    Sum /= 10000;
    ASSERT(Sum <= Total);
    Excess = (LONGLONG)(Sum * 1000) - (LONGLONG)(320 * Total);
    return Excess > 0 ? (ULONG)min((ULONGLONG)(Excess * 9 + 5 * Total) / (10 * Total), W32K_MAX_WALLPAPER_DIM) : 0;
}

static
HBITMAP
W32kDarkenWallpaper(
    _In_ const SURFOBJ *Surface,
    _In_ ULONG Dim)
{
    UCHAR Levels[256];
    PW32K_BITMAP Bitmap;
    HBITMAP Handle;
    const ULONG *From;
    PULONG To;
    ULONG Level;
    LONG X, Y;

    ASSERT(Dim != 0);
    ASSERT(Dim <= W32K_MAX_WALLPAPER_DIM);

    Handle = NtGdiCreateBitmap(Surface->sizlBitmap.cx, Surface->sizlBitmap.cy, 1, 32, NULL);
    if (Handle == NULL)
        return NULL;
    Bitmap = W32kReferenceBitmap(Handle);
    if (Bitmap == NULL)
    {
        NtGdiDeleteObjectApp(Handle);
        return NULL;
    }
    ASSERT(Bitmap->Surface.SurfObj.iBitmapFormat == BMF_32BPP);
    for (Level = 0; Level < RTL_NUMBER_OF(Levels); Level++)
        Levels[Level] = (UCHAR)((Level * (1000 - Dim) + 500) / 1000);
    for (Y = 0; Y < Surface->sizlBitmap.cy; Y++)
    {
        From = (const ULONG *)((const UCHAR *)Surface->pvScan0 + (LONG_PTR)Y * Surface->lDelta);
        To = (PULONG)((PUCHAR)Bitmap->Surface.SurfObj.pvScan0 + (LONG_PTR)Y * Bitmap->Surface.SurfObj.lDelta);
        for (X = 0; X < Surface->sizlBitmap.cx; X++)
        {
            To[X] = (From[X] & 0xFF000000) | ((ULONG)Levels[(From[X] >> 16) & 0xFF] << 16) |
                    ((ULONG)Levels[(From[X] >> 8) & 0xFF] << 8) | Levels[From[X] & 0xFF];
        }
    }
    W32kDereferenceGdiObject(Bitmap);
    if (NtGdiMakeObjectXferable(Handle, 0))
        return Handle;
    NtGdiDeleteObjectApp(Handle);
    return NULL;
}

/* The bitmap a paint shows: the darkened copy when the theme dims the wallpaper and the wallpaper is bright */
static
PW32K_BITMAP
W32kReferenceShownWallpaper(
    _Inout_ PW32K_WALLPAPER_SESSION Wallpaper)
{
    PW32K_DESKTOP Desktop = W32kGetInputDesktop();
    PW32K_WINDOW DesktopWindow = (Desktop != NULL) ? W32kGetDesktopWindow(Desktop) : NULL;
    PW32K_BITMAP Bitmap, DimBitmap;
    HBITMAP Handle;
    ULONG Dim;

    ASSERT(W32kIsUserLocked());

    Bitmap = (Wallpaper->Bitmap != NULL) ? W32kReferenceBitmap(Wallpaper->Bitmap) : NULL;
    if (Bitmap == NULL || DesktopWindow == NULL || W32kGetPropertyByName(DesktopWindow, DWM_PROP_WALLPAPER_DIM) == NULL)
        return Bitmap;
    /* TODO: dim a wallpaper that is not kept with 32 bits per pixel */
    if (Bitmap->Surface.SurfObj.iBitmapFormat != BMF_32BPP || Bitmap->Surface.SurfObj.pvScan0 == NULL)
        return Bitmap;
    if (ReadAcquire(&Wallpaper->Dim) == 0)
    {
        Dim = W32kMeasureWallpaperDim(&Bitmap->Surface.SurfObj);
        if (Dim != 0)
        {
            Handle = W32kDarkenWallpaper(&Bitmap->Surface.SurfObj, Dim);
            if (Handle == NULL)
                return Bitmap;
            if (InterlockedCompareExchangePointer((PVOID *)&Wallpaper->DimBitmap, Handle, NULL) != NULL)
                NtGdiDeleteObjectApp(Handle);
        }
        InterlockedExchange(&Wallpaper->Dim, (LONG)Dim + 1);
    }
    if (Wallpaper->DimBitmap == NULL)
        return Bitmap;
    DimBitmap = W32kReferenceBitmap(Wallpaper->DimBitmap);
    if (DimBitmap == NULL)
        return Bitmap;
    ASSERT(DimBitmap->Info.bmWidth == Wallpaper->Width);
    ASSERT(DimBitmap->Info.bmHeight == Wallpaper->Height);
    W32kDereferenceGdiObject(Bitmap);
    return DimBitmap;
}

/* The bitmap user32 made for the calling process becomes the session's; a DIB section would die with the process */
static
HBITMAP
W32kAdoptWallpaperBitmap(
    _In_ HBITMAP Handle,
    _Out_ PLONG Width,
    _Out_ PLONG Height)
{
    PW32K_BITMAP Bitmap;
    BOOLEAN Usable;

    *Width = 0;
    *Height = 0;
    Bitmap = W32kReferenceBitmap(Handle);
    if (Bitmap == NULL)
        return NULL;
    Usable = !Bitmap->Dib.Present && ReadAcquire(&Bitmap->Surface.Header.Selections) == 0 && Bitmap->Info.bmWidth > 0 &&
             Bitmap->Info.bmHeight > 0;
    if (Usable)
    {
        *Width = Bitmap->Info.bmWidth;
        *Height = Bitmap->Info.bmHeight;
    }
    W32kDereferenceGdiObject(Bitmap);
    /* The handle comes from user mode: only an object the caller owns, never a stock one, is made public */
    if (Usable && NtGdiMakeObjectXferable(Handle, 0))
        return Handle;
    NtGdiDeleteObjectApp(Handle);
    return NULL;
}

static
HBITMAP
W32kLoadWallpaperBitmap(
    _In_ PCWSTR Path,
    _In_ UINT Flags)
{
    W32K_LOAD_WALLPAPER_PARAMS Params;
    HANDLE Handle = NULL;
    ULONG OutputLength;
    PVOID Output;
    NTSTATUS Status;

    ASSERT(W32kIsUserLockedExclusive());

    RtlZeroMemory(&Params, sizeof(Params));
    Params.Flags = Flags;
    RtlStringCchCopyW(Params.Path, RTL_NUMBER_OF(Params.Path), Path);
    Status = W32kCallClient(W32kCallbackLoadWallpaper, &Params, sizeof(Params), &Output, &OutputLength);
    ASSERT(W32kIsUserLockedExclusive());
    if (!NT_SUCCESS(Status) || Output == NULL || OutputLength < sizeof(HANDLE))
        return NULL;
    _SEH2_TRY
    {
        ProbeForRead(Output, sizeof(HANDLE), sizeof(UCHAR));
        Handle = *(volatile HANDLE *)Output;
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Handle = NULL;
    }
    _SEH2_END;
    return (HBITMAP)Handle;
}

VOID
NTAPI
W32kWallpaperChanged(
    _In_ const W32K_WALLPAPER_SETTINGS *Settings,
    _In_ BOOLEAN Load,
    _In_ UINT Flags)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();
    PW32K_DESKTOP Desktop;
    PW32K_WINDOW Window;
    HBITMAP Bitmap = NULL;
    LONG Width = 0, Height = 0;
    ULONG Sequence;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    /* The boot screen stays on the desktop until the shell sets a wallpaper */
    if (!Load && Wallpaper->BootScreen)
        return;
    Sequence = ++Wallpaper->Sequence;
    Wallpaper->BootScreen = FALSE;
    Wallpaper->Applied |= Load;
    /* The old wallpaper stays until the next one is loaded: windows paint while the client loads it */
    if (Load && Settings->Path[0] != UNICODE_NULL)
    {
        Bitmap = W32kLoadWallpaperBitmap(Settings->Path, Flags);
        if (Bitmap != NULL)
            Bitmap = W32kAdoptWallpaperBitmap(Bitmap, &Width, &Height);
        if (Wallpaper->Sequence != Sequence)
        {
            if (Bitmap != NULL)
                NtGdiDeleteObjectApp(Bitmap);
            return;
        }
    }
    if (Load || Settings->Path[0] == UNICODE_NULL)
    {
        W32kDeleteWallpaper(Wallpaper);
        Wallpaper->Bitmap = Bitmap;
        Wallpaper->Width = Width;
        Wallpaper->Height = Height;
    }
    ASSERT((Wallpaper->Bitmap != NULL) == (Wallpaper->Width > 0 && Wallpaper->Height > 0));
    Wallpaper->Fit = W32kWallpaperFitOf(Settings->Style, Settings->Tile);
    W32kCompositionDesktopChanged();

    Desktop = W32kGetInputDesktop();
    Window = (Desktop != NULL) ? W32kGetDesktopWindow(Desktop) : NULL;
    if (Window != NULL)
        W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_ERASE);
    /* The children of the shell window cover it and show the wallpaper too */
    Window = (Desktop != NULL && Desktop->Info != NULL) ? W32kValidateWindow(UlongToHandle(Desktop->Info->ShellWindow)) : NULL;
    if (Window != NULL)
        W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
}

VOID
W32kKeepBootScreenWallpaper(VOID)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();
    ULONG Width = 0, Height = 0;
    PW32K_BITMAP Bitmap = NULL;
    HBITMAP Handle = NULL;
    NTSTATUS Status = STATUS_NO_MEMORY;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());
    ASSERT(!Wallpaper->BootScreen);

    if (Wallpaper->Applied)
    {
        InbvDiscardBootScreen();
        return;
    }
    if (InbvQueryBootScreen(NULL, 0, &Width, &Height) != STATUS_BUFFER_TOO_SMALL)
        return;
    if (Width != 0 && Height != 0 && Width <= MAXLONG && Height <= MAXLONG)
        Bitmap = W32kCreateBitmapObject((LONG)Width, (LONG)Height, 32, W32K_GDI_CREATE_PUBLIC, &Handle);
    if (Bitmap != NULL)
    {
        Status = InbvQueryBootScreen(Bitmap->Surface.SurfObj.pvScan0, Bitmap->Surface.SurfObj.lDelta, &Width, &Height);
        ASSERT(!NT_SUCCESS(Status) || (Width == (ULONG)Bitmap->Info.bmWidth && Height == (ULONG)Bitmap->Info.bmHeight));
        W32kDereferenceGdiObject(Bitmap);
    }
    if (!NT_SUCCESS(Status))
    {
        InbvDiscardBootScreen();
        if (Handle != NULL)
            NtGdiDeleteObjectApp(Handle);
        return;
    }
    W32kDeleteWallpaper(Wallpaper);
    Wallpaper->Sequence++;
    Wallpaper->Bitmap = Handle;
    Wallpaper->Width = (LONG)Width;
    Wallpaper->Height = (LONG)Height;
    Wallpaper->Fit = W32kWallpaperFill;
    Wallpaper->BootScreen = TRUE;
}

/* The rectangle the wallpaper covers inside Area, which is a monitor or, spanned, the virtual screen */
static
VOID
W32kPlaceWallpaper(
    _In_ const RECT *Area,
    _In_ LONG Width,
    _In_ LONG Height,
    _In_ W32K_WALLPAPER_FIT Fit,
    _Out_ PRECT Target)
{
    LONG AreaWidth = Area->right - Area->left;
    LONG AreaHeight = Area->bottom - Area->top;
    LONGLONG PlacedWidth = Width, PlacedHeight = Height;

    ASSERT(Width > 0);
    ASSERT(Height > 0);
    ASSERT(AreaWidth >= 0);
    ASSERT(AreaHeight >= 0);

    if (Fit == W32kWallpaperStretch)
    {
        *Target = *Area;
        return;
    }
    if (Fit == W32kWallpaperFit || Fit == W32kWallpaperFill || Fit == W32kWallpaperSpan)
    {
        if ((Fit == W32kWallpaperFit) == ((LONGLONG)AreaWidth * Height <= (LONGLONG)AreaHeight * Width))
        {
            PlacedWidth = AreaWidth;
            PlacedHeight = (LONGLONG)Height * AreaWidth / Width;
        }
        else
        {
            PlacedHeight = AreaHeight;
            PlacedWidth = (LONGLONG)Width * AreaHeight / Height;
        }
    }
    Target->left = Area->left + (LONG)((AreaWidth - PlacedWidth) / 2);
    Target->top = Area->top + (LONG)((AreaHeight - PlacedHeight) / 2);
    Target->right = Target->left + (LONG)PlacedWidth;
    Target->bottom = Target->top + (LONG)PlacedHeight;
}

static
BOOL
W32kTileWallpaper(
    _In_ HDC Dc,
    _In_ PW32K_BITMAP Bitmap,
    _In_ const RECT *Bounds,
    _In_ POINT ScreenOffset,
    _In_ LONG Width,
    _In_ LONG Height)
{
    RECT Target, Source;
    LONG X, Y, StartX, StartY;
    BOOL Result = TRUE;

    ASSERT(Width > 0);
    ASSERT(Height > 0);

    Source.left = 0;
    Source.top = 0;
    Source.right = Width;
    Source.bottom = Height;
    /* The tiles are aligned with the origin of the screen */
    StartX = Bounds->left - (LONG)(((Bounds->left % Width) + Width) % Width);
    StartY = Bounds->top - (LONG)(((Bounds->top % Height) + Height) % Height);
    /* FIXME: each tile is a blit of its own */
    for (Y = StartY; Y < Bounds->bottom; Y += Height)
    {
        for (X = StartX; X < Bounds->right; X += Width)
        {
            Target.left = X - ScreenOffset.x;
            Target.top = Y - ScreenOffset.y;
            Target.right = Target.left + Width;
            Target.bottom = Target.top + Height;
            Result = W32kDrawBitmapOnSurface(Dc, Bitmap, &Target, &Source, NULL) && Result;
        }
    }
    return Result;
}

/* FIXME: the font, color and placement of the watermark are not measured; the DC's font draws it white at the bottom right of the work area */
static
VOID
W32kPaintWatermarkLocked(
    _In_ HDC Dc)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();
    RECT Bounds, Area, Work;
    POINT ScreenOffset, Origin;
    PW32K_DC Object;
    COLORREF Color;
    INT Mode;

    ASSERT(W32kIsUserLocked());
    ASSERT(Wallpaper->Watermark.Length <= sizeof(Wallpaper->WatermarkBuffer) - sizeof(WCHAR));
    ASSERT((Wallpaper->Watermark.Length % sizeof(WCHAR)) == 0);

    if (Wallpaper->Watermark.Length == 0)
        return;
    ASSERT(Wallpaper->Watermark.Buffer == Wallpaper->WatermarkBuffer);
    if (!W32kGetDcSurfaceBounds(Dc, &Bounds, &ScreenOffset))
        return;
    W32kOffsetRect(&Bounds, ScreenOffset.x, ScreenOffset.y);
    if (!W32kGetMonitorRectsLocked(&Bounds, MONITOR_DEFAULTTOPRIMARY, &Area, &Work))
        return;
    Object = W32kLockDc(Dc);
    if (Object == NULL)
        return;
    Origin.x = Object->Origin.x;
    Origin.y = Object->Origin.y;
    W32kUnlockDc(Object);
    W32kOffsetRect(&Work, -(ScreenOffset.x + Origin.x), -(ScreenOffset.y + Origin.y));
    Mode = W32kKSetBkMode(Dc, TRANSPARENT);
    Color = W32kKSetTextColor(Dc, RGB(255, 255, 255));
    W32kKDrawText(Dc, Wallpaper->Watermark.Buffer, Wallpaper->Watermark.Length / sizeof(WCHAR), &Work,
                  DT_RIGHT | DT_BOTTOM | DT_SINGLELINE | DT_NOPREFIX);
    W32kKSetTextColor(Dc, Color);
    W32kKSetBkMode(Dc, Mode);
}

/* The background color of the surface around the rectangle the wallpaper covers */
static
BOOL
W32kFillAroundWallpaper(
    _In_ HDC Dc,
    _In_ const RECT *Bounds,
    _In_ POINT ScreenOffset,
    _In_ const RECT *Covered)
{
    RECT Parts[4];
    RECT Inner;
    PW32K_DC Object;
    POINT Origin;
    ULONG Index;
    BOOL Result = TRUE;

    ASSERT(Bounds->left < Bounds->right);
    ASSERT(Bounds->top < Bounds->bottom);

    Object = W32kLockDc(Dc);
    if (Object == NULL)
        return FALSE;
    Origin.x = Object->Origin.x + ScreenOffset.x;
    Origin.y = Object->Origin.y + ScreenOffset.y;
    W32kUnlockDc(Object);

    Inner.left = min(max(Covered->left, Bounds->left), Bounds->right);
    Inner.top = min(max(Covered->top, Bounds->top), Bounds->bottom);
    Inner.right = max(min(Covered->right, Bounds->right), Inner.left);
    Inner.bottom = max(min(Covered->bottom, Bounds->bottom), Inner.top);
    if (Inner.left == Inner.right)
        Inner.bottom = Inner.top;
    for (Index = 0; Index < RTL_NUMBER_OF(Parts); Index++)
        Parts[Index] = *Bounds;
    Parts[0].bottom = Inner.top;
    Parts[1].top = Inner.bottom;
    Parts[2].top = Parts[3].top = Inner.top;
    Parts[2].bottom = Parts[3].bottom = Inner.bottom;
    Parts[2].right = Inner.left;
    Parts[3].left = Inner.right;
    for (Index = 0; Index < RTL_NUMBER_OF(Parts); Index++)
    {
        if (Parts[Index].left >= Parts[Index].right || Parts[Index].top >= Parts[Index].bottom)
            continue;
        Parts[Index].left -= Origin.x;
        Parts[Index].right -= Origin.x;
        Parts[Index].top -= Origin.y;
        Parts[Index].bottom -= Origin.y;
        Result = W32kFillDcBackground(Dc, &Parts[Index], COLOR_BACKGROUND + 1) && Result;
    }
    return Result;
}

/* The wallpaper is placed on each area of its own; what lies outside all of them gets the background color */
static
BOOL
W32kPaintWallpaperAreas(
    _In_ HDC Dc,
    _In_ const W32K_WALLPAPER_SESSION *Wallpaper,
    _In_ PW32K_BITMAP Bitmap,
    _In_ const RECT *Bounds,
    _In_ POINT ScreenOffset,
    _In_reads_(Count) const RECT *Areas,
    _In_ ULONG Count)
{
    RECT Source = { 0, 0, Wallpaper->Width, Wallpaper->Height };
    RECT Nothing = { 0, 0, 0, 0 };
    RECT Part, Target;
    const RECT *Rects;
    W32K_RGN Outside;
    BOOL Result = TRUE;
    ULONG Index;

    ASSERT(Count != 0);

    W32kRgnInitialize(&Outside);
    W32kRgnSetRect(&Outside, Bounds->left, Bounds->top, Bounds->right, Bounds->bottom);
    for (Index = 0; Index < Count; Index++)
    {
        if (!W32kRgnCombineRect(&Outside, &Outside, &Areas[Index], RGN_DIFF))
        {
            /* Better nothing outside the monitors than the background over the wallpaper */
            W32kRgnSetRect(&Outside, 0, 0, 0, 0);
            Result = FALSE;
        }
        Part.left = max(Bounds->left, Areas[Index].left);
        Part.top = max(Bounds->top, Areas[Index].top);
        Part.right = min(Bounds->right, Areas[Index].right);
        Part.bottom = min(Bounds->bottom, Areas[Index].bottom);
        if (Part.left >= Part.right || Part.top >= Part.bottom)
            continue;
        W32kPlaceWallpaper(&Areas[Index], Wallpaper->Width, Wallpaper->Height, Wallpaper->Fit, &Target);
        Result = W32kFillAroundWallpaper(Dc, &Part, ScreenOffset, &Target) && Result;
        W32kOffsetRect(&Target, -ScreenOffset.x, -ScreenOffset.y);
        W32kOffsetRect(&Part, -ScreenOffset.x, -ScreenOffset.y);
        Result = W32kDrawBitmapOnSurface(Dc, Bitmap, &Target, &Source, &Part) && Result;
    }
    Rects = W32kRgnRects(&Outside);
    for (Index = 0; Index < Outside.Count; Index++)
        Result = W32kFillAroundWallpaper(Dc, &Rects[Index], ScreenOffset, &Nothing) && Result;
    W32kRgnFree(&Outside);
    return Result;
}

/* PaintDesktop: the wallpaper, aligned with the screen, and the background around it. The compositor may take the
 * surface at any moment, so no pixel is painted with the background first */
BOOL
W32kPaintWallpaperLocked(
    _In_ HDC Dc)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();
    RECT Areas[W32K_MAX_MONITORS], Work[W32K_MAX_MONITORS];
    RECT Bounds;
    PW32K_BITMAP Bitmap;
    POINT ScreenOffset;
    ULONG Count = 1;
    BOOL Result;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (!W32kGetDcSurfaceBounds(Dc, &Bounds, &ScreenOffset))
        return TRUE;
    W32kOffsetRect(&Bounds, ScreenOffset.x, ScreenOffset.y);
    Bitmap = W32kReferenceShownWallpaper(Wallpaper);
    if (Bitmap == NULL)
    {
        Result = W32kFillDcBackground(Dc, NULL, COLOR_BACKGROUND + 1);
        W32kPaintWatermarkLocked(Dc);
        return Result;
    }
    ASSERT(Wallpaper->Width > 0);
    ASSERT(Wallpaper->Height > 0);

    if (Wallpaper->Fit == W32kWallpaperTile)
    {
        Result = W32kTileWallpaper(Dc, Bitmap, &Bounds, ScreenOffset, Wallpaper->Width, Wallpaper->Height);
    }
    else
    {
        if (Wallpaper->Fit == W32kWallpaperSpan)
        {
            W32kGetVirtualScreenLocked(&Areas[0]);
        }
        else
        {
            Count = W32kQueryMonitorAreas(Areas, Work, RTL_NUMBER_OF(Areas));
            if (Count == 0)
            {
                W32kGetScreenRect(&Areas[0]);
                Count = 1;
            }
        }
        Result = W32kPaintWallpaperAreas(Dc, Wallpaper, Bitmap, &Bounds, ScreenOffset, Areas, Count);
    }
    W32kDereferenceGdiObject(Bitmap);
    W32kPaintWatermarkLocked(Dc);
    return Result;
}

/* FIXME: who may set the watermark is not measured; any caller of the session may. NULL or an empty string removes it */
BOOL
APIENTRY
NtUserSetWatermarkStrings(
    _In_opt_ PCUNICODE_STRING UserString)
{
    PW32K_WALLPAPER_SESSION Wallpaper;
    WCHAR Buffer[RTL_NUMBER_OF(Wallpaper->WatermarkBuffer)];
    UNICODE_STRING String;
    PW32K_DESKTOP Desktop;
    PW32K_WINDOW Window;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    RtlZeroMemory(&String, sizeof(String));
    if (UserString != NULL)
    {
        _SEH2_TRY
        {
            ProbeForRead(UserString, sizeof(*UserString), sizeof(ULONG));
            String = *UserString;
            if ((String.Length % sizeof(WCHAR)) != 0 || String.Length > sizeof(Buffer) - sizeof(WCHAR) ||
                (String.Length != 0 && String.Buffer == NULL))
            {
                Status = STATUS_INVALID_PARAMETER;
            }
            else if (String.Length != 0)
            {
                ProbeForRead(String.Buffer, String.Length, sizeof(WCHAR));
                RtlCopyMemory(Buffer, String.Buffer, String.Length);
            }
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;
        if (!NT_SUCCESS(Status))
        {
            W32kSetLastNtError(Status);
            return FALSE;
        }
    }

    W32kEnterUserExclusive();
    Wallpaper = W32kWallpaperOf();
    RtlZeroMemory(Wallpaper->WatermarkBuffer, sizeof(Wallpaper->WatermarkBuffer));
    RtlCopyMemory(Wallpaper->WatermarkBuffer, Buffer, String.Length);
    Wallpaper->Watermark.Buffer = Wallpaper->WatermarkBuffer;
    Wallpaper->Watermark.Length = String.Length;
    Wallpaper->Watermark.MaximumLength = sizeof(Wallpaper->WatermarkBuffer);
    Desktop = W32kGetInputDesktop();
    Window = (Desktop != NULL) ? W32kGetDesktopWindow(Desktop) : NULL;
    if (Window != NULL)
        W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_ERASE);
    W32kLeaveUser();
    return TRUE;
}
