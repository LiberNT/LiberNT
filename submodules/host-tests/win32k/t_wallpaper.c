/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A surface that crosses monitors shows the wallpaper on each of them as a surface of that monitor alone does
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/wallpaper.c"
#include <hostrt.h>
#include "session.h"
#include <string.h>

#define LEFT (-20)
#define TOP (-4)
#define COLUMNS 56
#define ROWS 24
#define UNPAINTED 0xFFFFFFFF
#define BACKGROUND 0xFFFFFFFE

static const PCW32K_SESSION_PART HostFullParts[] = { &W32kWallpaperSessionPart };
static PW32K_WALLPAPER_SESSION Session;
static W32K_BITMAP Picture;
static W32K_DC TestDc;
static RECT Monitors[2] = { { 0, 0, 32, 20 }, { -20, 4, 0, 16 } };
static RECT Surface;
static ULONG Pixels[ROWS][COLUMNS];
static LONG BitmapReferences;

BOOLEAN NTAPI W32kIsUserLocked(VOID) { return TRUE; }
PW32K_DESKTOP NTAPI W32kGetInputDesktop(VOID) { return NULL; }
PW32K_BITMAP W32kReferenceBitmap(HBITMAP Handle) { HOST_CHECK(Handle == Session->Bitmap); BitmapReferences++; return &Picture; }
VOID NTAPI W32kDereferenceGdiObject(PVOID Object) { HOST_CHECK(Object == &Picture); BitmapReferences--; }
PW32K_DC W32kLockDc(HDC Dc) { (VOID)Dc; return &TestDc; }
VOID W32kUnlockDc(PW32K_DC Dc) { HOST_CHECK(Dc == &TestDc); }
VOID W32kGetScreenRect(PRECT Rect) { *Rect = Monitors[0]; }
VOID NTAPI W32kGetVirtualScreenLocked(PRECT Rect) { *Rect = (RECT){ -20, 0, 32, 20 }; }

ULONG NTAPI W32kQueryMonitorAreas(PRECT Areas, PRECT Work, ULONG Max)
{
    HOST_CHECK(Max >= RTL_NUMBER_OF(Monitors));
    memcpy(Areas, Monitors, sizeof(Monitors));
    memcpy(Work, Monitors, sizeof(Monitors));
    return RTL_NUMBER_OF(Monitors);
}

BOOLEAN NTAPI W32kGetMonitorRectsLocked(const RECT *Rect, ULONG Flags, PRECT Monitor, PRECT Work)
{
    (VOID)Flags;
    *Monitor = *Work = Monitors[Rect->left < 0 && Rect->right <= 16];
    return TRUE;
}

BOOLEAN W32kGetDcSurfaceBounds(HDC Dc, PRECT Bounds, PPOINT ScreenOffset)
{
    (VOID)Dc;
    ScreenOffset->x = Surface.left;
    ScreenOffset->y = Surface.top;
    Bounds->left = Bounds->top = 0;
    Bounds->right = Surface.right - Surface.left;
    Bounds->bottom = Surface.bottom - Surface.top;
    return TRUE;
}

static VOID Paint(const RECT *Target, const RECT *Limit, BOOLEAN Background)
{
    LONG X, Y, Right = Surface.right - Surface.left, Bottom = Surface.bottom - Surface.top;
    LONG Width = Target->right - Target->left, Height = Target->bottom - Target->top;
    PULONG Pixel;

    for (Y = max(Target->top, 0); Y < min(Target->bottom, Bottom); Y++)
    {
        for (X = max(Target->left, 0); X < min(Target->right, Right); X++)
        {
            if (Limit != NULL && (X < Limit->left || X >= Limit->right || Y < Limit->top || Y >= Limit->bottom))
                continue;
            Pixel = &Pixels[Y + Surface.top - TOP][X + Surface.left - LEFT];
            HOST_CHECK_MSG(*Pixel == UNPAINTED, "%ld,%ld is painted twice", (long)X, (long)Y);
            *Pixel = Background ? BACKGROUND : (ULONG)((Y - Target->top) * Session->Height / Height * 256 +
                                                        (X - Target->left) * Session->Width / Width);
        }
    }
}

BOOL W32kFillDcBackground(HDC Dc, const RECT *Device, ULONG_PTR Background)
{
    (VOID)Dc;
    HOST_CHECK(Background == COLOR_BACKGROUND + 1);
    Paint(Device, NULL, TRUE);
    return TRUE;
}

BOOL W32kDrawBitmapOnSurface(HDC Dc, PW32K_BITMAP Bitmap, const RECT *Target, const RECT *Source, const RECT *Limit)
{
    (VOID)Dc;
    HOST_CHECK(Bitmap == &Picture);
    HOST_CHECK(Source->left == 0 && Source->top == 0 && Source->right == Session->Width && Source->bottom == Session->Height);
    Paint(Target, Limit, FALSE);
    return TRUE;
}

static VOID PaintSurface(LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    Surface = (RECT){ Left, Top, Right, Bottom };
    memset(Pixels, 0xFF, sizeof(Pixels));
    HOST_CHECK(W32kPaintWallpaperLocked((HDC)(ULONG_PTR)1));
    HOST_CHECK(BitmapReferences == 0);
}

static VOID TestFit(W32K_WALLPAPER_FIT Fit)
{
    ULONG Alone[RTL_NUMBER_OF(Monitors)][ROWS][COLUMNS];
    ULONG Monitor, Wrong[RTL_NUMBER_OF(Monitors)] = { 0 }, Gap = 0;
    LONG X, Y;

    Session->Fit = Fit;
    for (Monitor = 0; Monitor < RTL_NUMBER_OF(Monitors); Monitor++)
    {
        PaintSurface(Monitors[Monitor].left, Monitors[Monitor].top, Monitors[Monitor].right, Monitors[Monitor].bottom);
        memcpy(Alone[Monitor], Pixels, sizeof(Pixels));
    }
    PaintSurface(-20, 0, 32, 20);
    for (Y = 0; Y < 20; Y++)
    {
        for (X = -20; X < 32; X++)
        {
            Monitor = X < 0;
            if (Monitor == 1 && (Y < Monitors[1].top || Y >= Monitors[1].bottom))
                Gap += Pixels[Y - TOP][X - LEFT] != BACKGROUND;
            else
                Wrong[Monitor] += Pixels[Y - TOP][X - LEFT] != Alone[Monitor][Y - TOP][X - LEFT];
        }
    }
    HOST_CHECK_MSG(Wrong[0] == 0, "placement %u: %lu pixels of the main monitor are wrong", Fit, (unsigned long)Wrong[0]);
    HOST_CHECK_MSG(Wrong[1] == 0, "placement %u: %lu pixels of the second monitor are wrong", Fit, (unsigned long)Wrong[1]);
    HOST_CHECK_MSG(Gap == 0, "placement %u: %lu pixels outside the monitors are not background", Fit, (unsigned long)Gap);
}

int main(void)
{
    HostSessionState.FullState = HOST_SESSION_AREA(HostFullParts);
    Session = W32kWallpaperOf();
    Session->Bitmap = (HBITMAP)(ULONG_PTR)0x1234;
    Session->Width = 16;
    Session->Height = 8;
    TestFit(W32kWallpaperCenter);
    TestFit(W32kWallpaperStretch);
    TestFit(W32kWallpaperFit);
    TestFit(W32kWallpaperFill);
    return HOST_CHECK_DONE();
}
