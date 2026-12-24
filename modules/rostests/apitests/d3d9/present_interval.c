/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that windowed Direct3D 9 presents with a sync interval are held to the display
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define FRAMES 60
/* Windows queues frames, and a virtual display can refresh faster than its mode says */
#define LEAST_REFRESHES 45

static void test_interval(IDirect3D9 *d3d, HWND window, D3DSWAPEFFECT effect, UINT interval, BOOL held)
{
    D3DPRESENT_PARAMETERS params;
    LARGE_INTEGER frequency, start, end;
    IDirect3DDevice9 *device;
    D3DDISPLAYMODE mode;
    UINT i, refreshes, presented = 0;
    HRESULT hr;

    hr = IDirect3D9_GetAdapterDisplayMode(d3d, D3DADAPTER_DEFAULT, &mode);
    ok(hr == D3D_OK, "GetAdapterDisplayMode %#lx\n", hr);
    ZeroMemory(&params, sizeof(params));
    params.Windowed = TRUE;
    params.BackBufferWidth = 320;
    params.BackBufferHeight = 240;
    params.BackBufferCount = 1;
    params.SwapEffect = effect;
    params.hDeviceWindow = window;
    params.PresentationInterval = interval;
    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING,
                                 &params, &device);
    if (FAILED(hr))
    {
        skip("no device %#lx\n", hr);
        return;
    }
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    for (i = 0; i < FRAMES; ++i)
    {
        IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, i & 1 ? 0xff404040 : 0xff808080, 1.0f, 0);
        if (IDirect3DDevice9_Present(device, NULL, NULL, NULL, NULL) == D3D_OK)
            ++presented;
    }
    QueryPerformanceCounter(&end);
    ok(presented == FRAMES, "effect %u interval %#x: %u frames presented\n", effect, interval, presented);
    refreshes = (UINT)((end.QuadPart - start.QuadPart) * (mode.RefreshRate ? mode.RefreshRate : 60) / frequency.QuadPart);
    trace("effect %u interval %#x: %u frames in %u refreshes\n", effect, interval, FRAMES, refreshes);
    if (held)
        ok(refreshes >= LEAST_REFRESHES, "effect %u interval %#x: %u frames in %u refreshes\n", effect, interval,
           FRAMES, refreshes);
    IDirect3DDevice9_Release(device);
}

START_TEST(present_interval)
{
    static const D3DSWAPEFFECT effects[] = { D3DSWAPEFFECT_DISCARD, D3DSWAPEFFECT_FLIP, D3DSWAPEFFECT_COPY };
    IDirect3D9 *d3d;
    HWND window;
    UINT i;

    window = CreateWindowW(L"static", L"present_interval", WS_POPUP | WS_VISIBLE, 0, 0, 320, 240, NULL, NULL, NULL, NULL);
    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    if (!window || !d3d)
    {
        skip("no Direct3D 9\n");
        return;
    }
    for (i = 0; i < ARRAY_SIZE(effects); ++i)
    {
        test_interval(d3d, window, effects[i], D3DPRESENT_INTERVAL_DEFAULT, TRUE);
        test_interval(d3d, window, effects[i], D3DPRESENT_INTERVAL_ONE, TRUE);
        test_interval(d3d, window, effects[i], D3DPRESENT_INTERVAL_IMMEDIATE, FALSE);
    }
    IDirect3D9_Release(d3d);
    DestroyWindow(window);
}
