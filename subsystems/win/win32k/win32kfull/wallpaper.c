/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The desktop wallpaper the session keeps and its drawing by PaintDesktop
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "userp.h"
#include "gdi/gdip.h"
#include <ntstrsafe.h>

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
    LONG Width;
    LONG Height;
    W32K_WALLPAPER_FIT Fit;
    ULONG Sequence;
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

    ASSERT(W32kIsUserLockedExclusive());

    Wallpaper->Bitmap = NULL;
    Wallpaper->Width = 0;
    Wallpaper->Height = 0;
    if (Bitmap != NULL)
        NtGdiDeleteObjectApp(Bitmap);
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
    Usable = !Bitmap->Dib.Present && Bitmap->SelectCount == 0 && Bitmap->Info.bmWidth > 0 &&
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
    HBITMAP Bitmap;
    LONG Width, Height;
    ULONG Sequence;

    PAGED_CODE();
    ASSERT(W32kIsUserLockedExclusive());

    Sequence = ++Wallpaper->Sequence;
    W32kDeleteWallpaper(Wallpaper);
    Wallpaper->Fit = W32kWallpaperFitOf(Settings->Style, Settings->Tile);
    if (Load && Settings->Path[0] != UNICODE_NULL)
    {
        Bitmap = W32kLoadWallpaperBitmap(Settings->Path, Flags);
        if (Bitmap != NULL)
            Bitmap = W32kAdoptWallpaperBitmap(Bitmap, &Width, &Height);
        if (Bitmap != NULL)
        {
            if (Wallpaper->Sequence != Sequence || Wallpaper->Bitmap != NULL)
            {
                NtGdiDeleteObjectApp(Bitmap);
            }
            else
            {
                Wallpaper->Bitmap = Bitmap;
                Wallpaper->Width = Width;
                Wallpaper->Height = Height;
            }
        }
    }
    if (Wallpaper->Sequence != Sequence)
        return;

    Desktop = W32kGetInputDesktop();
    Window = (Desktop != NULL) ? W32kGetDesktopWindow(Desktop) : NULL;
    if (Window != NULL)
        W32kRedrawWindow(Window, NULL, RDW_INVALIDATE | RDW_ERASE);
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
            Target.left = X;
            Target.top = Y;
            Target.right = X + Width;
            Target.bottom = Y + Height;
            Result = W32kDrawBitmapOnSurface(Dc, Bitmap, &Target, &Source) && Result;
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
    COLORREF Color;
    INT Mode;

    ASSERT(W32kIsUserLocked());
    ASSERT(Wallpaper->Watermark.Length <= sizeof(Wallpaper->WatermarkBuffer) - sizeof(WCHAR));
    ASSERT((Wallpaper->Watermark.Length % sizeof(WCHAR)) == 0);

    if (Wallpaper->Watermark.Length == 0)
        return;
    ASSERT(Wallpaper->Watermark.Buffer == Wallpaper->WatermarkBuffer);
    if (!W32kGetDcSurfaceBounds(Dc, &Bounds))
        return;
    if (!W32kGetMonitorRectsLocked(&Bounds, MONITOR_DEFAULTTOPRIMARY, &Area, &Work))
        return;
    Mode = W32kKSetBkMode(Dc, TRANSPARENT);
    Color = W32kKSetTextColor(Dc, RGB(255, 255, 255));
    W32kKDrawText(Dc, Wallpaper->Watermark.Buffer, Wallpaper->Watermark.Length / sizeof(WCHAR), &Work,
                  DT_RIGHT | DT_BOTTOM | DT_SINGLELINE | DT_NOPREFIX);
    W32kKSetTextColor(Dc, Color);
    W32kKSetBkMode(Dc, Mode);
}

/* PaintDesktop: the wallpaper over the background PaintDesktop filled, aligned with the screen */
BOOL
W32kPaintWallpaperLocked(
    _In_ HDC Dc)
{
    PW32K_WALLPAPER_SESSION Wallpaper = W32kWallpaperOf();
    RECT Bounds, Area, Work, Target, Source;
    PW32K_BITMAP Bitmap;
    BOOL Result;

    PAGED_CODE();
    ASSERT(W32kIsUserLocked());

    if (Wallpaper->Bitmap == NULL)
    {
        W32kPaintWatermarkLocked(Dc);
        return TRUE;
    }
    ASSERT(Wallpaper->Width > 0);
    ASSERT(Wallpaper->Height > 0);
    /* FIXME: surface coordinates are taken as screen coordinates, which holds while windows draw on the screen */
    if (!W32kGetDcSurfaceBounds(Dc, &Bounds))
        return TRUE;
    Bitmap = W32kReferenceBitmap(Wallpaper->Bitmap);
    if (Bitmap == NULL)
        return TRUE;

    if (Wallpaper->Fit == W32kWallpaperTile)
    {
        Result = W32kTileWallpaper(Dc, Bitmap, &Bounds, Wallpaper->Width, Wallpaper->Height);
    }
    else
    {
        if (Wallpaper->Fit == W32kWallpaperSpan)
        {
            W32kGetVirtualScreenLocked(&Area);
        }
        else if (!W32kGetMonitorRectsLocked(&Bounds, MONITOR_DEFAULTTONEAREST, &Area, &Work))
        {
            W32kGetScreenRect(&Area);
        }
        /* FIXME: bounds that cross monitors take the placement of the monitor nearest them */
        W32kPlaceWallpaper(&Area, Wallpaper->Width, Wallpaper->Height, Wallpaper->Fit, &Target);
        Source.left = 0;
        Source.top = 0;
        Source.right = Wallpaper->Width;
        Source.bottom = Wallpaper->Height;
        Result = W32kDrawBitmapOnSurface(Dc, Bitmap, &Target, &Source);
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
