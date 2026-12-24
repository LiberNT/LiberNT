/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Copies, flips and locks see what Direct3D 7 drew, and Direct3D 7 draws over what they wrote
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <ddraw.h>
#include <d3d.h>
#include <wine/test.h>

#define SIZE 128
#define RED 0xff0000
#define GREEN 0x00ff00
#define BLUE 0x0000ff
#define WHITE 0xffffff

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

static void check(int line, IDirectDrawSurface7 *surface, int x, int y, DWORD expected)
{
    RECT rect = { x, y, x + 1, y + 1 };
    DDSURFACEDESC2 desc;
    DWORD value;
    HRESULT hr;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface7_Lock(surface, &rect, &desc, DDLOCK_WAIT | DDLOCK_READONLY, NULL);
    ok_(__FILE__, line)(hr == DD_OK, "lock at %d, %d: %#lx\n", x, y, hr);
    if (FAILED(hr))
        return;
    value = *(DWORD *)desc.lpSurface & 0xffffff;
    IDirectDrawSurface7_Unlock(surface, &rect);
    ok_(__FILE__, line)(value == expected, "%d, %d holds %06lx, expected %06lx\n", x, y, value, expected);
}
#define CHECK(surface, x, y, color) check(__LINE__, surface, x, y, color)

static void clear(IDirect3DDevice7 *device, DWORD color, int left, int top, int right, int bottom)
{
    D3DRECT rect = { { left }, { top }, { right }, { bottom } };
    HRESULT hr = IDirect3DDevice7_Clear(device, 1, &rect, D3DCLEAR_TARGET, color, 0.0f, 0);

    ok(hr == D3D_OK, "clear: %#lx\n", hr);
}

static void draw(IDirect3DDevice7 *device, DWORD color, float left, float top, float right, float bottom)
{
    struct { float x, y, z, rhw; DWORD color; } quad[4] =
    {
        { left, top, 0.5f, 1.0f, color }, { right, top, 0.5f, 1.0f, color },
        { left, bottom, 0.5f, 1.0f, color }, { right, bottom, 0.5f, 1.0f, color },
    };
    HRESULT hr;

    hr = IDirect3DDevice7_BeginScene(device);
    ok(hr == D3D_OK, "begin: %#lx\n", hr);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_LIGHTING, FALSE);
    hr = IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_DIFFUSE, quad, 4, 0);
    ok(hr == D3D_OK, "draw: %#lx\n", hr);
    hr = IDirect3DDevice7_EndScene(device);
    ok(hr == D3D_OK, "end: %#lx\n", hr);
}

static IDirect3DDevice7 *create_device(IDirectDraw7 *ddraw, IDirectDrawSurface7 *target)
{
    IDirect3DDevice7 *device = NULL;
    IDirect3D7 *d3d;
    D3DVIEWPORT7 viewport = { 0, 0, SIZE, SIZE, 0.0f, 1.0f };
    HRESULT hr;

    hr = IDirectDraw7_QueryInterface(ddraw, &IID_IDirect3D7, (void **)&d3d);
    if (FAILED(hr))
        return NULL;
    hr = IDirect3D7_CreateDevice(d3d, &IID_IDirect3DHALDevice, target, &device);
    if (FAILED(hr))
        hr = IDirect3D7_CreateDevice(d3d, &IID_IDirect3DRGBDevice, target, &device);
    ok(hr == D3D_OK, "device: %#lx\n", hr);
    IDirect3D7_Release(d3d);
    if (device)
        IDirect3DDevice7_SetViewport(device, &viewport);
    return device;
}

static void copies(IDirectDraw7 *ddraw, IDirect3DDevice7 *device, IDirectDrawSurface7 *target)
{
    IDirectDrawSurface7 *plain = create_surface(ddraw, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, 0, SIZE);
    IDirectDrawSurface7 *memory = create_surface(ddraw, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY, 0, SIZE);
    RECT quarter = { 0, 0, SIZE / 2, SIZE / 2 }, middle = { 32, 32, 96, 96 }, left = { 0, 0, SIZE / 2, SIZE };
    DDCOLORKEY key = { GREEN, GREEN };
    DDBLTFX fx;
    HRESULT hr;

    if (!plain || !memory)
        return;
    fill(plain, NULL, BLUE);
    clear(device, RED, 0, 0, SIZE, SIZE);
    draw(device, GREEN, -0.5f, -0.5f, SIZE / 2 - 0.5f, SIZE / 2 - 0.5f);

    hr = IDirectDrawSurface7_Blt(plain, &middle, target, &middle, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "part: %#lx\n", hr);
    CHECK(plain, 10, 10, BLUE);
    CHECK(plain, 40, 40, GREEN);
    CHECK(plain, 80, 80, RED);
    CHECK(plain, 31, 40, BLUE);
    CHECK(plain, 96, 40, BLUE);

    hr = IDirectDrawSurface7_Blt(plain, NULL, target, NULL, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "whole: %#lx\n", hr);
    fill(plain, &quarter, WHITE);
    hr = IDirectDrawSurface7_BltFast(plain, 64, 64, target, &quarter, DDBLTFAST_WAIT);
    ok(hr == DD_OK, "BltFast: %#lx\n", hr);
    CHECK(plain, 10, 10, WHITE);
    CHECK(plain, 80, 10, RED);
    CHECK(plain, 80, 80, GREEN);

    clear(device, BLUE, 0, 0, SIZE, SIZE);
    CHECK(plain, 80, 80, GREEN);
    CHECK(target, 80, 80, BLUE);

    clear(device, RED, 0, 0, SIZE, SIZE);
    clear(device, GREEN, 0, 0, SIZE / 2, SIZE);
    hr = IDirectDrawSurface7_Blt(plain, NULL, target, &quarter, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "stretched: %#lx\n", hr);
    CHECK(plain, 100, 100, GREEN);
    hr = IDirectDrawSurface7_Blt(plain, &quarter, target, NULL, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "shrunk: %#lx\n", hr);
    CHECK(plain, 10, 10, GREEN);
    CHECK(plain, 50, 10, RED);
    CHECK(plain, 100, 100, GREEN);
    memset(&fx, 0, sizeof(fx));
    fx.dwSize = sizeof(fx);
    fx.dwDDFX = DDBLTFX_MIRRORLEFTRIGHT;
    hr = IDirectDrawSurface7_Blt(plain, NULL, target, NULL, DDBLT_WAIT | DDBLT_DDFX, &fx);
    ok(hr == DD_OK, "mirrored: %#lx\n", hr);
    CHECK(plain, 10, 10, RED);
    CHECK(plain, 100, 10, GREEN);
    fill(plain, NULL, BLUE);
    IDirectDrawSurface7_SetColorKey(target, DDCKEY_SRCBLT, &key);
    hr = IDirectDrawSurface7_Blt(plain, NULL, target, NULL, DDBLT_WAIT | DDBLT_KEYSRC, NULL);
    ok(hr == DD_OK, "keyed: %#lx\n", hr);
    CHECK(plain, 10, 10, BLUE);
    CHECK(plain, 100, 10, RED);
    IDirectDrawSurface7_SetColorKey(target, DDCKEY_SRCBLT, NULL);

    hr = IDirectDrawSurface7_Blt(memory, NULL, target, NULL, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "to system memory: %#lx\n", hr);
    CHECK(memory, 10, 10, GREEN);
    fill(memory, NULL, WHITE);
    hr = IDirectDrawSurface7_Blt(target, &left, memory, &left, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "from system memory: %#lx\n", hr);
    draw(device, BLUE, -0.5f, -0.5f, 9.5f, 9.5f);
    CHECK(target, 5, 5, BLUE);
    CHECK(target, 20, 20, WHITE);
    CHECK(target, 100, 20, RED);

    hr = IDirectDrawSurface7_Blt(plain, NULL, target, NULL, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "out: %#lx\n", hr);
    clear(device, GREEN, 0, 0, SIZE, SIZE);
    hr = IDirectDrawSurface7_Blt(target, &middle, plain, &quarter, DDBLT_WAIT, NULL);
    ok(hr == DD_OK, "in: %#lx\n", hr);
    CHECK(target, 35, 35, BLUE);
    CHECK(target, 60, 60, WHITE);
    CHECK(target, 10, 10, GREEN);

    IDirectDrawSurface7_Release(memory);
    IDirectDrawSurface7_Release(plain);
}

static void windowed(HWND window)
{
    RECT part = { 164, 164, 196, 196 }, whole = { 100, 100, 100 + SIZE, 100 + SIZE }, all = { 0, 0, SIZE, SIZE };
    IDirectDrawSurface7 *primary, *target;
    IDirectDrawClipper *clipper;
    IDirect3DDevice7 *device;
    IDirectDraw7 *ddraw;
    HRESULT hr;
    HDC dc;

    hr = DirectDrawCreateEx(NULL, (void **)&ddraw, &IID_IDirectDraw7, NULL);
    ok(hr == DD_OK, "DirectDrawCreateEx: %#lx\n", hr);
    hr = IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_NORMAL);
    ok(hr == DD_OK, "SetCooperativeLevel: %#lx\n", hr);
    primary = create_surface(ddraw, DDSCAPS_PRIMARYSURFACE, 0, 0);
    target = create_surface(ddraw, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY, 0, SIZE);
    if (primary && target)
    {
        IDirectDraw7_CreateClipper(ddraw, 0, &clipper, NULL);
        IDirectDrawClipper_SetHWnd(clipper, 0, window);
        IDirectDrawSurface7_SetClipper(primary, clipper);
        IDirectDrawClipper_Release(clipper);
        device = create_device(ddraw, target);
        if (device)
        {
            copies(ddraw, device, target);
            dc = GetDC(window);
            FillRect(dc, &all, GetStockObject(WHITE_BRUSH));
            GdiFlush();
            clear(device, RED, 0, 0, SIZE, SIZE);
            clear(device, GREEN, 0, 0, SIZE / 2, SIZE);
            hr = IDirectDrawSurface7_Blt(primary, &part, target, NULL, DDBLT_WAIT, NULL);
            ok(hr == DD_OK, "part of the window: %#lx\n", hr);
            ok(GetPixel(dc, 70, 80) == RGB(0, 255, 0), "left half shows %#lx\n", GetPixel(dc, 70, 80));
            ok(GetPixel(dc, 90, 80) == RGB(255, 0, 0), "right half shows %#lx\n", GetPixel(dc, 90, 80));
            ok(GetPixel(dc, 20, 20) == RGB(255, 255, 255), "beside the copy: %#lx\n", GetPixel(dc, 20, 20));
            hr = IDirectDrawSurface7_Blt(primary, &whole, target, NULL, DDBLT_WAIT, NULL);
            ok(hr == DD_OK, "window: %#lx\n", hr);
            ok(GetPixel(dc, 20, 20) == RGB(0, 255, 0), "left half of the window: %#lx\n", GetPixel(dc, 20, 20));
            ok(GetPixel(dc, 100, 20) == RGB(255, 0, 0), "right half of the window: %#lx\n", GetPixel(dc, 100, 20));
            ReleaseDC(window, dc);
            IDirect3DDevice7_Release(device);
        }
        else
            skip("no Direct3D 7 device\n");
    }
    if (target)
        IDirectDrawSurface7_Release(target);
    if (primary)
        IDirectDrawSurface7_Release(primary);
    IDirectDraw7_Release(ddraw);
}

static void flips(HWND window, UINT backs)
{
    static const DWORD colors[] = { RED, GREEN, BLUE };
    DDSCAPS2 caps = { DDSCAPS_BACKBUFFER };
    IDirectDrawSurface7 *front, *back;
    RECT corner = { 0, 0, 16, 16 };
    IDirect3DDevice7 *device;
    IDirectDraw7 *ddraw;
    HRESULT hr;
    UINT i;

    hr = DirectDrawCreateEx(NULL, (void **)&ddraw, &IID_IDirectDraw7, NULL);
    ok(hr == DD_OK, "DirectDrawCreateEx: %#lx\n", hr);
    hr = IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_EXCLUSIVE | DDSCL_FULLSCREEN);
    ok(hr == DD_OK, "SetCooperativeLevel: %#lx\n", hr);
    front = create_surface(ddraw, DDSCAPS_PRIMARYSURFACE | DDSCAPS_COMPLEX | DDSCAPS_FLIP | DDSCAPS_3DDEVICE, backs, 0);
    if (front)
    {
        hr = IDirectDrawSurface7_GetAttachedSurface(front, &caps, &back);
        ok(hr == DD_OK, "back buffer: %#lx\n", hr);
        device = create_device(ddraw, back);
        if (device)
        {
            for (i = 0; i <= backs; i++)
            {
                clear(device, colors[i], 0, 0, SIZE, SIZE);
                if (i < backs)
                {
                    hr = IDirectDrawSurface7_Flip(front, NULL, DDFLIP_WAIT);
                    ok(hr == DD_OK, "flip %u: %#lx\n", i, hr);
                }
            }
            CHECK(back, 40, 40, colors[backs]);

            fill(back, &corner, WHITE);
            for (i = 0; i <= backs; i++)
            {
                hr = IDirectDrawSurface7_Flip(front, NULL, DDFLIP_WAIT);
                ok(hr == DD_OK, "later flip %u: %#lx\n", i, hr);
                if (!i)
                {
                    CHECK(front, 5, 5, WHITE);
                    CHECK(front, 40, 40, colors[backs]);
                }
            }
            CHECK(back, 5, 5, WHITE);
            draw(device, 0x808080, 31.5f, 31.5f, 47.5f, 47.5f);
            CHECK(back, 5, 5, WHITE);
            CHECK(back, 40, 40, 0x808080);
            CHECK(back, 60, 60, colors[backs]);
            CHECK(front, 40, 40, colors[backs - 1]);

            clear(device, GREEN, 0, 0, SIZE, SIZE);
            hr = IDirectDrawSurface7_Blt(front, NULL, back, NULL, DDBLT_WAIT, NULL);
            ok(hr == DD_OK, "copy to the front: %#lx\n", hr);
            clear(device, RED, 0, 0, SIZE, SIZE);
            CHECK(front, 40, 40, GREEN);
            CHECK(back, 40, 40, RED);
            hr = IDirectDrawSurface7_Flip(front, NULL, DDFLIP_WAIT);
            ok(hr == DD_OK, "last flip: %#lx\n", hr);
            CHECK(front, 40, 40, RED);
            IDirect3DDevice7_Release(device);
        }
        else
            skip("no Direct3D 7 device\n");
        IDirectDrawSurface7_Release(back);
        IDirectDrawSurface7_Release(front);
    }
    IDirectDraw7_Release(ddraw);
}

START_TEST(RenderedCopies)
{
    HWND window;
    MSG msg;

    window = CreateWindowExA(WS_EX_TOPMOST, "static", "", WS_POPUP | WS_VISIBLE, 100, 100, SIZE, SIZE, NULL, NULL, NULL, NULL);
    ok(window != NULL, "no window\n");
    SetForegroundWindow(window);
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&msg);
    windowed(window);
    flips(window, 1);
    flips(window, 2);
    DestroyWindow(window);
}
