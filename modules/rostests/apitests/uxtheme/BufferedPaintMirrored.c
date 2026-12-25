/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for buffered painting on a surface that is mirrored
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#include <wingdi.h>
#include <winuser.h>
#include <uxtheme.h>

#define CX 60
#define CY 30

static const RECT Target = { 7, 4, 37, 20 };

typedef struct _SURFACE
{
    HDC Dc;
    HBITMAP Bitmap;
    HGDIOBJ Old;
    DWORD *Bits;
} SURFACE;

static BOOL
CreateSurface(_Out_ SURFACE *Surface, _In_ DWORD Layout)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER), CX, -CY, 1, 32, BI_RGB } };

    Surface->Dc = CreateCompatibleDC(NULL);
    Surface->Bitmap = CreateDIBSection(Surface->Dc, &Info, DIB_RGB_COLORS, (PVOID *)&Surface->Bits, NULL, 0);
    if (Surface->Dc == NULL || Surface->Bitmap == NULL)
        return FALSE;
    Surface->Old = SelectObject(Surface->Dc, Surface->Bitmap);
    PatBlt(Surface->Dc, 0, 0, CX, CY, WHITENESS);
    SetLayout(Surface->Dc, Layout);
    return TRUE;
}

static VOID
DeleteSurface(_In_ SURFACE *Surface)
{
    SelectObject(Surface->Dc, Surface->Old);
    DeleteObject(Surface->Bitmap);
    DeleteDC(Surface->Dc);
}

static VOID
FillPart(_In_ HDC Dc, _In_ LONG Left, _In_ LONG Top, _In_ LONG Right, _In_ LONG Bottom, _In_ COLORREF Color)
{
    RECT Part = { Left, Top, Right, Bottom };
    HBRUSH Brush = CreateSolidBrush(Color);

    FillRect(Dc, &Part, Brush);
    DeleteObject(Brush);
}

static VOID
DrawPicture(_In_ HDC Dc)
{
    FillPart(Dc, Target.left, Target.top, Target.right, Target.bottom, RGB(200, 0, 0));
    FillPart(Dc, Target.left, Target.top, Target.left + 5, Target.top + 3, RGB(0, 0, 200));
}

static UINT
CountOtherPixels(_In_ const SURFACE *First, _In_ const SURFACE *Second)
{
    UINT i, Count = 0;

    GdiFlush();
    for (i = 0; i < CX * CY; i++)
        Count += (First->Bits[i] ^ Second->Bits[i]) << 8 != 0;
    return Count;
}

START_TEST(BufferedPaintMirrored)
{
    static const BP_BUFFERFORMAT Formats[] = { BPBF_COMPATIBLEBITMAP, BPBF_DIB, BPBF_TOPDOWNDIB };
    BP_ANIMATIONPARAMS None = { sizeof(None), 0, BPAS_NONE, 0 };
    SURFACE Direct, Buffered, Animated;
    HANIMATIONBUFFER Animation;
    HPAINTBUFFER Buffer;
    UINT Mirrored, i, Other;
    HDC Dc, From;
    HRESULT Result;

    Result = BufferedPaintInit();
    ok(Result == S_OK, "BufferedPaintInit returned %#lx\n", Result);
    for (Mirrored = 0; Mirrored < 2; Mirrored++)
    {
        for (i = 0; i < _countof(Formats); i++)
        {
            if (!CreateSurface(&Direct, Mirrored ? LAYOUT_RTL : 0) || !CreateSurface(&Buffered, Mirrored ? LAYOUT_RTL : 0) ||
                !CreateSurface(&Animated, Mirrored ? LAYOUT_RTL : 0))
            {
                skip("no surface\n");
                return;
            }
            DrawPicture(Direct.Dc);

            Dc = NULL;
            Buffer = BeginBufferedPaint(Buffered.Dc, &Target, Formats[i], NULL, &Dc);
            ok(Buffer != NULL && Dc != NULL, "mirrored %u, format %u: no buffer\n", Mirrored, i);
            if (Dc != NULL)
            {
                ok(GetLayout(Dc) == (Mirrored ? LAYOUT_RTL : 0), "mirrored %u, format %u: layout %#lx\n", Mirrored, i, GetLayout(Dc));
                DrawPicture(Dc);
            }
            Result = EndBufferedPaint(Buffer, TRUE);
            ok(Result == S_OK, "mirrored %u, format %u: EndBufferedPaint returned %#lx\n", Mirrored, i, Result);
            Other = CountOtherPixels(&Direct, &Buffered);
            ok(Other == 0, "mirrored %u, format %u: %u pixels are different\n", Mirrored, i, Other);

            Dc = From = NULL;
            Animation = BeginBufferedAnimation(NULL, Animated.Dc, &Target, Formats[i], NULL, &None, &From, &Dc);
            ok(Animation != NULL && Dc != NULL, "mirrored %u, format %u: no animation\n", Mirrored, i);
            if (Dc != NULL)
                DrawPicture(Dc);
            Result = EndBufferedAnimation(Animation, TRUE);
            ok(Result == S_OK, "mirrored %u, format %u: EndBufferedAnimation returned %#lx\n", Mirrored, i, Result);
            Other = CountOtherPixels(&Direct, &Animated);
            ok(Other == 0, "mirrored %u, format %u: %u pixels of the animation are different\n", Mirrored, i, Other);

            DeleteSurface(&Direct);
            DeleteSurface(&Buffered);
            DeleteSurface(&Animated);
        }
    }
    BufferedPaintUnInit();
}
