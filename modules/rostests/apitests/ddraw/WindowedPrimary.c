/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A windowed primary surface shows the screen and changes only the pixels that are written
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <ddraw.h>
#include <wine/test.h>

#define LEFT 100
#define TOP 100
#define SIZE 200
#define PAINT RGB(10, 20, 30)
#define PAINT_PIXEL 0x0a141e
#define UNTOUCHED 0xff00ff

static HWND window;
static HDC window_dc;

static void paint(void)
{
    RECT all = { 0, 0, SIZE, SIZE };
    HBRUSH brush = CreateSolidBrush(PAINT);

    FillRect(window_dc, &all, brush);
    GdiFlush();
    DeleteObject(brush);
}

static COLORREF shown(int x, int y)
{
    return GetPixel(window_dc, x - LEFT, y - TOP);
}

static IDirectDrawSurface7 *create_surface(IDirectDraw7 *ddraw, DWORD caps, DWORD backs, UINT size)
{
    IDirectDrawSurface7 *surface = NULL;
    DDSURFACEDESC2 desc;
    HRESULT hr;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | (backs ? DDSD_BACKBUFFERCOUNT : 0) | (size ? DDSD_WIDTH | DDSD_HEIGHT : 0);
    desc.dwWidth = size;
    desc.dwHeight = size;
    desc.dwBackBufferCount = backs;
    desc.ddsCaps.dwCaps = caps;
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &surface, NULL);
    ok(hr == DD_OK, "surface with caps %#lx: %#lx\n", caps, hr);
    return surface;
}

static void fill(IDirectDrawSurface7 *surface, RECT *rect, DWORD color)
{
    DDBLTFX fx;
    HRESULT hr;

    memset(&fx, 0, sizeof(fx));
    fx.dwSize = sizeof(fx);
    fx.dwFillColor = color;
    hr = IDirectDrawSurface7_Blt(surface, rect, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
    ok(hr == DD_OK, "fill: %#lx\n", hr);
}

static DWORD pixel(IDirectDrawSurface7 *surface, int x, int y)
{
    RECT rect = { x, y, x + 1, y + 1 };
    DDSURFACEDESC2 desc;
    DWORD value;
    HRESULT hr;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface7_Lock(surface, &rect, &desc, DDLOCK_WAIT | DDLOCK_READONLY, NULL);
    ok(hr == DD_OK, "lock at %d, %d: %#lx\n", x, y, hr);
    if (FAILED(hr))
        return 0xdeadbeef;
    value = *(DWORD *)desc.lpSurface & 0xffffff;
    IDirectDrawSurface7_Unlock(surface, &rect);
    return value;
}

static void test_locks(IDirectDrawSurface7 *primary)
{
    RECT rect = { 110, 110, 150, 150 };
    DDSURFACEDESC2 desc;
    DWORD *row;
    HRESULT hr;

    paint();
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface7_Lock(primary, &rect, &desc, DDLOCK_WAIT, NULL);
    ok(hr == DD_OK, "lock: %#lx\n", hr);
    if (FAILED(hr))
        return;
    row = desc.lpSurface;
    ok(row[0] == UNTOUCHED, "the locked primary starts with %#lx\n", row[0]);
    row[0] = 0xff8040;
    row[1] = UNTOUCHED;
    row[2] = 0xff000000 | UNTOUCHED;
    row[3] = 0x123456;
    hr = IDirectDrawSurface7_Unlock(primary, &rect);
    ok(hr == DD_OK, "unlock: %#lx\n", hr);
    ok(shown(110, 110) == RGB(0xff, 0x80, 0x40), "written pixel shows %#lx\n", shown(110, 110));
    ok(shown(111, 110) == PAINT, "untouched colour shows %#lx\n", shown(111, 110));
    ok(shown(112, 110) == PAINT, "untouched colour with alpha shows %#lx\n", shown(112, 110));
    ok(shown(113, 110) == RGB(0x12, 0x34, 0x56), "fourth pixel shows %#lx\n", shown(113, 110));
    ok(shown(130, 130) == PAINT, "a pixel left alone in the lock shows %#lx\n", shown(130, 130));
    ok(shown(160, 160) == PAINT, "a pixel outside the lock shows %#lx\n", shown(160, 160));

    paint();
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface7_Lock(primary, NULL, &desc, DDLOCK_WAIT, NULL);
    ok(hr == DD_OK, "whole lock: %#lx\n", hr);
    if (FAILED(hr))
        return;
    row = (DWORD *)((BYTE *)desc.lpSurface + 120 * desc.lPitch);
    ok(row[120] == UNTOUCHED, "the whole locked primary holds %#lx\n", row[120]);
    row[120] = 0xff8040;
    IDirectDrawSurface7_Unlock(primary, NULL);
    ok(shown(120, 120) == RGB(0xff, 0x80, 0x40), "written pixel of the whole lock shows %#lx\n", shown(120, 120));
    ok(shown(130, 130) == PAINT, "a pixel left alone in the whole lock shows %#lx\n", shown(130, 130));
}

static void test_dc(IDirectDrawSurface7 *primary)
{
    RECT rect = { 120, 120, 140, 140 };
    HBRUSH brush;
    HRESULT hr;
    HDC dc;

    paint();
    hr = IDirectDrawSurface7_GetDC(primary, &dc);
    ok(hr == DD_OK, "GetDC: %#lx\n", hr);
    if (FAILED(hr))
        return;
    ok(GetPixel(dc, 130, 130) == UNTOUCHED, "the DC of the primary holds %#lx\n", GetPixel(dc, 130, 130));
    brush = CreateSolidBrush(RGB(0xff, 0x80, 0x40));
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
    hr = IDirectDrawSurface7_ReleaseDC(primary, dc);
    ok(hr == DD_OK, "ReleaseDC: %#lx\n", hr);
    ok(shown(130, 130) == RGB(0xff, 0x80, 0x40), "the DC's rectangle shows %#lx\n", shown(130, 130));
    ok(shown(160, 160) == PAINT, "beside the DC's rectangle: %#lx\n", shown(160, 160));
}

static void test_copies(IDirectDraw7 *ddraw, IDirectDrawSurface7 *primary)
{
    RECT whole = { LEFT, TOP, LEFT + SIZE, TOP + SIZE }, part = { 120, 120, 220, 220 };
    IDirectDrawSurface7 *memory = create_surface(ddraw, DDSCAPS_OFFSCREENPLAIN, 0, SIZE);
    HRESULT hr;

    if (!memory)
        return;
    paint();
    hr = IDirectDrawSurface7_Blt(memory, NULL, primary, &whole, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "copy of the screen: %#lx\n", hr);
    ok(pixel(memory, 30, 30) == PAINT_PIXEL, "the copy of the screen holds %#lx\n", pixel(memory, 30, 30));

    fill(memory, NULL, 0xff8040);
    hr = IDirectDrawSurface7_Blt(primary, &part, memory, NULL, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "stretched copy to the screen: %#lx\n", hr);
    ok(shown(130, 130) == RGB(0xff, 0x80, 0x40), "the stretched copy shows %#lx\n", shown(130, 130));
    ok(shown(110, 110) == PAINT, "beside the stretched copy: %#lx\n", shown(110, 110));

    hr = IDirectDrawSurface7_Blt(primary, &whole, memory, NULL, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "copy to the screen: %#lx\n", hr);
    ok(shown(110, 110) == RGB(0xff, 0x80, 0x40), "the copy shows %#lx\n", shown(110, 110));
    IDirectDrawSurface7_Release(memory);
}

/* The clock only gives a lower bound, load makes the flips take longer */
static void test_flips(IDirectDraw7 *ddraw)
{
    static const DWORD flags[] = { DDFLIP_WAIT, 0, DDFLIP_WAIT | DDFLIP_NOVSYNC, DDFLIP_DONOTWAIT };
    LARGE_INTEGER start, end, frequency;
    IDirectDrawSurface7 *front;
    DWORD refresh = 0, elapsed;
    UINT i, flip;
    HRESULT hr;

    hr = IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    ok(hr == DD_OK, "exclusive mode: %#lx\n", hr);
    front = create_surface(ddraw, DDSCAPS_PRIMARYSURFACE | DDSCAPS_COMPLEX | DDSCAPS_FLIP, 1, 0);
    if (!front)
        return;
    IDirectDraw7_GetMonitorFrequency(ddraw, &refresh);
    if (!refresh)
        refresh = 60;
    QueryPerformanceFrequency(&frequency);
    for (i = 0; i < ARRAYSIZE(flags); i++)
    {
        QueryPerformanceCounter(&start);
        for (flip = 0; flip < 40; flip++)
        {
            hr = IDirectDrawSurface7_Flip(front, NULL, flags[i]);
            ok(hr == DD_OK, "flags %#lx, flip %u: %#lx\n", flags[i], flip, hr);
        }
        QueryPerformanceCounter(&end);
        elapsed = (DWORD)((end.QuadPart - start.QuadPart) * 1000 / frequency.QuadPart);
        ok(elapsed >= 20 * 1000 / refresh, "flags %#lx: 40 flips at %lu Hz took %lu ms\n", flags[i], refresh, elapsed);
    }
    IDirectDrawSurface7_Release(front);
}

START_TEST(WindowedPrimary)
{
    IDirectDrawSurface7 *primary;
    IDirectDrawClipper *clipper;
    IDirectDraw7 *ddraw;
    HRESULT hr;
    UINT pass;
    MSG msg;

    window = CreateWindowExA(WS_EX_TOPMOST, "static", "", WS_POPUP | WS_VISIBLE, LEFT, TOP, SIZE, SIZE, NULL, NULL, NULL, NULL);
    ok(window != NULL, "no window\n");
    SetForegroundWindow(window);
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&msg);
    window_dc = GetDC(window);

    for (pass = 0; pass < 2; pass++)
    {
        winetest_push_context("%s", pass ? "with a clipper" : "without a clipper");
        hr = DirectDrawCreateEx(NULL, (void **)&ddraw, &IID_IDirectDraw7, NULL);
        ok(hr == DD_OK, "DirectDrawCreateEx: %#lx\n", hr);
        hr = IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_NORMAL);
        ok(hr == DD_OK, "SetCooperativeLevel: %#lx\n", hr);
        primary = create_surface(ddraw, DDSCAPS_PRIMARYSURFACE, 0, 0);
        if (primary)
        {
            if (pass)
            {
                hr = IDirectDraw7_CreateClipper(ddraw, 0, &clipper, NULL);
                ok(hr == DD_OK, "CreateClipper: %#lx\n", hr);
                IDirectDrawClipper_SetHWnd(clipper, 0, window);
                IDirectDrawSurface7_SetClipper(primary, clipper);
                IDirectDrawClipper_Release(clipper);
            }
            test_locks(primary);
            test_dc(primary);
            test_copies(ddraw, primary);
            IDirectDrawSurface7_Release(primary);
        }
        if (pass)
            test_flips(ddraw);
        IDirectDraw7_Release(ddraw);
        winetest_pop_context();
    }
    ReleaseDC(window, window_dc);
    DestroyWindow(window);
}
