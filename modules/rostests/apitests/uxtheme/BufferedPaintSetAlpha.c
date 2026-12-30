/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check clipped alpha updates in bottom-up and top-down paint buffers
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <uxtheme.h>

static void TestAlpha(HDC Target, BP_BUFFERFORMAT Format)
{
    const RECT Area = {3, 6, 6, 8};
    const RECT Upper = {4, 5, 8, 7};
    const RECT Lower = {2, 7, 5, 9};
    HDC Memory;
    HPAINTBUFFER Buffer;
    RGBQUAD *Bits;
    int Stride, X, Y;
    HRESULT Hr;

    Buffer = BeginBufferedPaint(Target, &Area, Format, NULL, &Memory);
    ok(Buffer != NULL, "Format %d: BeginBufferedPaint failed\n", Format);
    if (!Buffer)
        return;

    Hr = GetBufferedPaintBits(Buffer, &Bits, &Stride);
    ok(Hr == S_OK && Bits && Stride >= 3, "Format %d: invalid buffer, hr %#lx\n", Format, Hr);
    if (Hr == S_OK && Bits && Stride >= 3)
    {
        for (Y = 0; Y < 2; ++Y)
            memset(Bits + Y * Stride, 0x5a, 3 * sizeof(*Bits));

        Hr = BufferedPaintSetAlpha(Buffer, &Upper, 0x11);
        ok(Hr == S_OK, "Format %d: upper update returned %#lx\n", Format, Hr);
        Hr = BufferedPaintSetAlpha(Buffer, &Lower, 0x22);
        ok(Hr == S_OK, "Format %d: lower update returned %#lx\n", Format, Hr);

        for (Y = 0; Y < 2; ++Y)
        {
            const RGBQUAD *Row = Bits + (Format == BPBF_DIB ? 1 - Y : Y) * Stride;
            for (X = 0; X < 3; ++X)
            {
                BYTE Alpha = Y == 0 ? (X > 0 ? 0x11 : 0x5a) : (X < 2 ? 0x22 : 0x5a);
                ok(Row[X].rgbReserved == Alpha && Row[X].rgbBlue == 0x5a &&
                   Row[X].rgbGreen == 0x5a && Row[X].rgbRed == 0x5a,
                   "Format %d at (%d,%d): got RGBA %02x%02x%02x%02x, expected alpha %02x\n",
                   Format, X, Y, Row[X].rgbRed, Row[X].rgbGreen, Row[X].rgbBlue, Row[X].rgbReserved, Alpha);
            }
        }
    }

    Hr = EndBufferedPaint(Buffer, FALSE);
    ok(Hr == S_OK, "Format %d: EndBufferedPaint returned %#lx\n", Format, Hr);
}

START_TEST(BufferedPaintSetAlpha)
{
    HDC Target;
    HRESULT Hr = BufferedPaintInit();

    ok(SUCCEEDED(Hr), "BufferedPaintInit returned %#lx\n", Hr);
    if (FAILED(Hr))
        return;

    Target = CreateCompatibleDC(NULL);
    ok(Target != NULL, "CreateCompatibleDC failed\n");
    if (Target)
    {
        TestAlpha(Target, BPBF_DIB);
        TestAlpha(Target, BPBF_TOPDOWNDIB);
        DeleteDC(Target);
    }
    BufferedPaintUnInit();
}
