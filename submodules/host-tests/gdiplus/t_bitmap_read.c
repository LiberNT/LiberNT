/*
 * PROJECT:     LiberNT host tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check HBITMAP header queries, pixel copies and cleanup in GDI+
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* The library maps these to min and max, which the C library headers cannot declare */
#undef fmin
#undef fmax
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "dll/win32/gdiplus/image.c"
#include <hostwine.h>

#define SCREEN_DC ((HDC)(ULONG_PTR)0x1234)
#define PICTURE ((HBITMAP)(ULONG_PTR)0x5678)

enum { Success, NoDC, NoHeader, ShortRead };
static int Mode, Queries, Copies, Contexts;

int WINAPI GetObjectA(HANDLE Object, int Size, LPVOID Data)
{
    BITMAP *Bitmap = Data;

    HOST_CHECK(Object == PICTURE && Size == sizeof(*Bitmap));
    memset(Bitmap, 0, sizeof(*Bitmap));
    Bitmap->bmWidth = 256;
    Bitmap->bmHeight = 171;
    Bitmap->bmBitsPixel = 32;
    return Size;
}

HDC WINAPI CreateCompatibleDC(HDC Source)
{
    HOST_CHECK(!Source);
    if (Mode == NoDC)
        return NULL;
    Contexts++;
    return SCREEN_DC;
}

HDC WINAPI GetDC(HWND Window) { return (HDC)(ULONG_PTR)0x4321; }
int WINAPI ReleaseDC(HWND Window, HDC Context) { return 1; }
int WINAPI GetDeviceCaps(HDC Context, int Index) { return 96; }

BOOLEAN WINAPI TryAcquireSRWLockExclusive(PSRWLOCK Lock)
{
    if (Lock->Ptr)
        return FALSE;
    Lock->Ptr = Lock;
    return TRUE;
}

VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock)
{
    HOST_CHECK(Lock->Ptr == Lock);
    Lock->Ptr = NULL;
}

BOOL WINAPI DeleteDC(HDC Context)
{
    HOST_CHECK(Context == SCREEN_DC);
    Contexts--;
    return TRUE;
}

int WINAPI GetDIBits(HDC Context, HBITMAP Bitmap, UINT First, UINT Count, LPVOID Bits, LPBITMAPINFO Info, UINT Usage)
{
    BITMAPINFOHEADER *Header = &Info->bmiHeader;

    HOST_CHECK(Context == SCREEN_DC && Bitmap == PICTURE && !First && Usage == DIB_RGB_COLORS);
    if (!Bits)
    {
        Queries++;
        HOST_CHECK(!Count && Header->biSize == sizeof(*Header) && !Header->biBitCount);
        HOST_CHECK(!Header->biWidth && !Header->biHeight && !Header->biCompression);
        if (Mode == NoHeader)
            return 0;
        Header->biWidth = 256;
        Header->biHeight = 171;
        Header->biBitCount = 32;
        return 1;
    }
    Copies++;
    HOST_CHECK(Mode != NoHeader && Count == 171 && Header->biHeight == -171);
    memset(Bits, 0x5A, 256 * 171 * 4);
    return Mode == ShortRead ? Count - 1 : Count;
}

int main(void)
{
    for (Mode = Success; Mode <= ShortRead; Mode++)
    {
        GpBitmap *Bitmap = NULL;
        GpStatus Status;

        Queries = Copies = 0;
        Status = GdipCreateBitmapFromHBITMAP(PICTURE, NULL, &Bitmap);
        HOST_CHECK_MSG(Status == (Mode == Success ? Ok : GenericError), "case %d: status %d", Mode, Status);
        HOST_CHECK_MSG(!Bitmap == (Mode != Success), "case %d", Mode);
        HOST_CHECK_MSG(Queries == (Mode != NoDC), "case %d", Mode);
        HOST_CHECK_MSG(Copies == (Mode == Success || Mode == ShortRead), "case %d", Mode);
        HOST_CHECK_MSG(!Contexts, "case %d: %d contexts left", Mode, Contexts);
        if (Bitmap)
        {
            HOST_CHECK(!Bitmap->lockmode && !Bitmap->image.lock.Ptr);
            HOST_CHECK(Bitmap->bits[0] == 0x5A && Bitmap->bits[256 * 171 * 4 - 1] == 0x5A);
            GdipDisposeImage(&Bitmap->image);
        }
    }
    return HOST_CHECK_DONE();
}
