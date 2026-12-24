/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A new palette entry changes what an exclusive 8-bit primary shows without another draw
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <wine/test.h>

static COLORREF ScreenPixel(void)
{
    HDC dc = GetDC(NULL);
    COLORREF color = GetPixel(dc, 100, 100);

    ReleaseDC(NULL, dc);
    return color;
}

START_TEST(PaletteScreen)
{
    static const struct { BYTE red, green, blue; } colors[] = { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 }, { 128, 0, 0 } };
    DDSURFACEDESC2 desc = { sizeof(desc) };
    DDBLTFX fill = { sizeof(fill) };
    IDirectDrawSurface7 *primary = NULL;
    IDirectDrawPalette *palette = NULL;
    IDirectDraw7 *ddraw = NULL;
    PALETTEENTRY entries[256] = {{ 0 }};
    COLORREF expected, shown;
    HWND window;
    HRESULT hr;
    UINT i;

    window = CreateWindowExW(WS_EX_TOPMOST, L"static", L"PaletteScreen", WS_POPUP | WS_VISIBLE, 0, 0, 320, 240, NULL, NULL,
                             NULL, NULL);
    hr = DirectDrawCreateEx(NULL, (void **)&ddraw, &IID_IDirectDraw7, NULL);
    ok(hr == DD_OK, "DirectDrawCreateEx %#lx\n", hr);
    if (!window || !ddraw)
        return;
    hr = IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    ok(hr == DD_OK, "SetCooperativeLevel %#lx\n", hr);
    hr = IDirectDraw7_SetDisplayMode(ddraw, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), 8, 0, 0);
    if (hr != DD_OK)
    {
        skip("no 8-bit mode %#lx\n", hr);
        goto done;
    }
    desc.dwFlags = DDSD_CAPS;
    desc.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &primary, NULL);
    ok(hr == DD_OK, "CreateSurface %#lx\n", hr);
    entries[1].peRed = 255;
    hr = IDirectDraw7_CreatePalette(ddraw, DDPCAPS_8BIT | DDPCAPS_ALLOW256, entries, &palette, NULL);
    ok(hr == DD_OK, "CreatePalette %#lx\n", hr);
    if (!primary || !palette)
        goto done;
    hr = IDirectDrawSurface7_SetPalette(primary, palette);
    ok(hr == DD_OK, "SetPalette %#lx\n", hr);
    fill.dwFillColor = 1;
    hr = IDirectDrawSurface7_Blt(primary, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fill);
    ok(hr == DD_OK, "Blt %#lx\n", hr);
    shown = ScreenPixel();
    ok(shown == RGB(255, 0, 0), "the drawn picture shows %#lx\n", shown);
    for (i = 0; i < ARRAY_SIZE(colors); ++i)
    {
        entries[1].peRed = colors[i].red;
        entries[1].peGreen = colors[i].green;
        entries[1].peBlue = colors[i].blue;
        hr = IDirectDrawPalette_SetEntries(palette, 0, 1, 1, &entries[1]);
        ok(hr == DD_OK, "SetEntries %#lx\n", hr);
        expected = RGB(colors[i].red, colors[i].green, colors[i].blue);
        shown = ScreenPixel();
        ok(shown == expected, "colour %u: the screen shows %#lx, expected %#lx\n", i, shown, expected);
    }
done:
    if (primary)
        IDirectDrawSurface7_Release(primary);
    if (palette)
        IDirectDrawPalette_Release(palette);
    IDirectDraw7_RestoreDisplayMode(ddraw);
    IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_NORMAL);
    IDirectDraw7_Release(ddraw);
    DestroyWindow(window);
}
