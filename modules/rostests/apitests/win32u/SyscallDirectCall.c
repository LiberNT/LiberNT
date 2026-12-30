/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test direct calls of win32u system services from x64 code
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "win32nt.h"
#include <direct_call.h>

#define SIZE 8
#define BACKGROUND 0x00FFFFFF

#define CALL(Name, ...) DIRECT_CALL_FUNCTION(L"win32u.dll", Name, __VA_ARGS__)

typedef struct _SURFACE
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ OldBitmap;
    DWORD *Pixels;
} SURFACE;

static const BITMAPINFO BitmapInfo = { { sizeof(BITMAPINFOHEADER), SIZE, -SIZE, 1, 32, BI_RGB } };

static DWORD
SourcePixel(
    _In_ INT X,
    _In_ INT Y)
{
    return 0x00102030 + ((Y * SIZE + X) << 8);
}

static BOOL
CreateSurface(
    _Out_ SURFACE *Surface)
{
    Surface->Dc = CreateCompatibleDC(NULL);
    Surface->Bitmap = CreateDIBSection(NULL, &BitmapInfo, DIB_RGB_COLORS, (PVOID *)&Surface->Pixels, NULL, 0);
    Surface->OldBitmap = SelectObject(Surface->Dc, Surface->Bitmap);
    ok(Surface->OldBitmap != NULL, "No surface, error %lu\n", GetLastError());
    return Surface->OldBitmap != NULL;
}

static VOID
DeleteSurface(
    _In_ const SURFACE *Surface)
{
    SelectObject(Surface->Dc, Surface->OldBitmap);
    DeleteObject(Surface->Bitmap);
    DeleteDC(Surface->Dc);
}

static VOID
CheckPixels(
    _In_ PCSTR Name,
    _In_ const SURFACE *Surface,
    _In_ const RECT *Changed,
    _In_ INT OffsetX,
    _In_ INT OffsetY,
    _In_ BOOL Copied)
{
    ULONG Wrong = 0;
    DWORD Expected;
    INT X, Y;

    GdiFlush();
    for (Y = 0; Y < SIZE; Y++)
    {
        for (X = 0; X < SIZE; X++)
        {
            Expected = BACKGROUND;
            if (PtInRect(Changed, (POINT){ X, Y }))
                Expected = Copied ? SourcePixel(X + OffsetX, Y + OffsetY) : 0;
            Wrong += (Surface->Pixels[Y * SIZE + X] & 0x00FFFFFF) != Expected;
            Surface->Pixels[Y * SIZE + X] = BACKGROUND;
        }
    }
    ok(Wrong == 0, "%s: %lu wrong pixels\n", Name, Wrong);
}

static VOID
TestDrawing(
    _In_ const SURFACE *Target,
    _In_ const SURFACE *Source)
{
    static const RECT Pixel = { 3, 5, 4, 6 }, Pattern = { 1, 2, 5, 4 }, Copy = { 2, 1, 5, 6 };
    static const WORD NoBits[SIZE];
    DWORD Bits[SIZE * SIZE];
    HBITMAP Bitmap, Mask;
    PVOID Section = NULL;
    BITMAP Information;
    RECT Clip;
    INT i;

    for (i = 0; i < SIZE * SIZE; i++)
    {
        Bits[i] = Source->Pixels[i] = SourcePixel(i % SIZE, i / SIZE);
        Target->Pixels[i] = BACKGROUND;
    }

    CALL("NtGdiSetPixel", PTR(Target->Dc), LONG_ARGUMENT(3), LONG_ARGUMENT(5), LONG_ARGUMENT(RGB(0, 0, 0)));
    CheckPixels("NtGdiSetPixel with 4 arguments", Target, &Pixel, 0, 0, FALSE);

    CALL("NtGdiIntersectClipRect", PTR(Target->Dc), LONG_ARGUMENT(1), LONG_ARGUMENT(2), LONG_ARGUMENT(5),
         LONG_ARGUMENT(6));
    GetClipBox(Target->Dc, &Clip);
    ok(Clip.left == 1 && Clip.top == 2 && Clip.right == 5 && Clip.bottom == 6,
       "NtGdiIntersectClipRect with 5 arguments: got %ld,%ld-%ld,%ld\n", Clip.left, Clip.top, Clip.right, Clip.bottom);
    SelectClipRgn(Target->Dc, NULL);

    ok(CALL("NtGdiPatBlt", PTR(Target->Dc), LONG_ARGUMENT(1), LONG_ARGUMENT(2), LONG_ARGUMENT(4), LONG_ARGUMENT(2),
            LONG_ARGUMENT(BLACKNESS)) != FALSE, "NtGdiPatBlt failed\n");
    CheckPixels("NtGdiPatBlt with 6 arguments", Target, &Pattern, 0, 0, FALSE);

    Bitmap = UlongToHandle(CALL("NtGdiCreateDIBSection", 0, 0, LONG_ARGUMENT(0), PTR(&BitmapInfo),
                                LONG_ARGUMENT(DIB_RGB_COLORS), LONG_ARGUMENT(sizeof(BITMAPINFOHEADER)),
                                LONG_ARGUMENT(0), 0, PTR(&Section)));
    ok(Bitmap != NULL, "NtGdiCreateDIBSection failed\n");
    ok(Section != NULL, "Argument 9 of 9 is lost\n");
    ok(GetObjectW(Bitmap, sizeof(Information), &Information) == sizeof(Information) && Information.bmWidth == SIZE,
       "NtGdiCreateDIBSection made no bitmap\n");
    DeleteObject(Bitmap);

    ok(CALL("NtGdiBitBlt", PTR(Target->Dc), LONG_ARGUMENT(2), LONG_ARGUMENT(1), LONG_ARGUMENT(3), LONG_ARGUMENT(5),
            PTR(Source->Dc), LONG_ARGUMENT(3), LONG_ARGUMENT(2), LONG_ARGUMENT(SRCCOPY), LONG_ARGUMENT(0),
            LONG_ARGUMENT(0)) != FALSE, "NtGdiBitBlt failed\n");
    CheckPixels("NtGdiBitBlt with 11 arguments", Target, &Copy, 1, 1, TRUE);

    ok(CALL("NtGdiStretchBlt", PTR(Target->Dc), LONG_ARGUMENT(2), LONG_ARGUMENT(1), LONG_ARGUMENT(3), LONG_ARGUMENT(5),
            PTR(Source->Dc), LONG_ARGUMENT(3), LONG_ARGUMENT(2), LONG_ARGUMENT(3), LONG_ARGUMENT(5),
            LONG_ARGUMENT(SRCCOPY), LONG_ARGUMENT(0)) != FALSE, "NtGdiStretchBlt failed\n");
    CheckPixels("NtGdiStretchBlt with 12 arguments", Target, &Copy, 1, 1, TRUE);

    Mask = CreateBitmap(SIZE, SIZE, 1, 1, NoBits);
    ok(Mask != NULL, "CreateBitmap failed\n");
    ok(CALL("NtGdiMaskBlt", PTR(Target->Dc), LONG_ARGUMENT(2), LONG_ARGUMENT(1), LONG_ARGUMENT(3), LONG_ARGUMENT(5),
            PTR(Source->Dc), LONG_ARGUMENT(3), LONG_ARGUMENT(2), PTR(Mask), LONG_ARGUMENT(0), LONG_ARGUMENT(0),
            LONG_ARGUMENT(MAKEROP4(BLACKNESS, SRCCOPY)), LONG_ARGUMENT(0)) != FALSE, "NtGdiMaskBlt failed\n");
    CheckPixels("NtGdiMaskBlt with 13 arguments", Target, &Copy, 1, 1, TRUE);
    DeleteObject(Mask);

    ok(CALL("NtGdiStretchDIBitsInternal", PTR(Target->Dc), LONG_ARGUMENT(2), LONG_ARGUMENT(1), LONG_ARGUMENT(3),
            LONG_ARGUMENT(5), LONG_ARGUMENT(0), LONG_ARGUMENT(0), LONG_ARGUMENT(SIZE), LONG_ARGUMENT(SIZE), PTR(Bits),
            PTR(&BitmapInfo), LONG_ARGUMENT(DIB_RGB_COLORS), LONG_ARGUMENT(BLACKNESS),
            LONG_ARGUMENT(sizeof(BITMAPINFOHEADER)), LONG_ARGUMENT(sizeof(Bits)), 0) != 0,
       "NtGdiStretchDIBitsInternal failed\n");
    CheckPixels("NtGdiStretchDIBitsInternal with 16 arguments", Target, &Copy, 0, 0, FALSE);
}

static VOID
TestWindow(VOID)
{
    HWND Window, Child, List[4] = { NULL };
    ULONG Count = 0;
    RECT Rect;

    Window = CreateWindowExW(WS_EX_NOACTIVATE, L"static", NULL, WS_POPUP, 10, 10, 50, 50, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;

    ok(CALL("NtUserSetWindowPos", PTR(Window), 0, LONG_ARGUMENT(20), LONG_ARGUMENT(30), LONG_ARGUMENT(140),
            LONG_ARGUMENT(150), LONG_ARGUMENT(SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE)) != FALSE,
       "NtUserSetWindowPos failed\n");
    GetWindowRect(Window, &Rect);
    ok(Rect.left == 10 && Rect.top == 10 && Rect.right == 150 && Rect.bottom == 160,
       "NtUserSetWindowPos with 7 arguments: got %ld,%ld-%ld,%ld\n", Rect.left, Rect.top, Rect.right, Rect.bottom);

    Child = CreateWindowExW(0, L"static", NULL, WS_CHILD, 0, 0, 10, 10, Window, NULL, NULL, NULL);
    ok(Child != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    ok_ntstatus(CALL("NtUserBuildHwndList", 0, PTR(Window), BYTE_ARGUMENT(TRUE), BYTE_ARGUMENT(FALSE), LONG_ARGUMENT(0),
                     LONG_ARGUMENT(RTL_NUMBER_OF(List)), PTR(List), PTR(&Count)), STATUS_SUCCESS);
    ok(List[0] == Child, "Argument 7 of 8: got window %p, not %p\n", List[0], Child);
    ok(Count >= 1 && Count <= 2, "Argument 8 of 8: got %lu windows\n", Count);
    DestroyWindow(Window);
}

START_TEST(SyscallDirectCall)
{
    SURFACE Target, Source;

    if (CreateSurface(&Target))
    {
        if (CreateSurface(&Source))
        {
            TestDrawing(&Target, &Source);
            DeleteSurface(&Source);
        }
        DeleteSurface(&Target);
    }
    TestWindow();
}
