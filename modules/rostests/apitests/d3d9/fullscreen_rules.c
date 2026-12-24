/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The modes, rates and flags a fullscreen Direct3D 9 device accepts and the window it leaves behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

static D3DDISPLAYMODE desktop;

static HWND make_window(DWORD style)
{
    return CreateWindowW(L"static", L"fullscreen_rules", style, 20, 30, 640, 480, NULL, NULL, NULL, NULL);
}

static void fill(D3DPRESENT_PARAMETERS *parameters, HWND window)
{
    memset(parameters, 0, sizeof(*parameters));
    parameters->BackBufferWidth = desktop.Width;
    parameters->BackBufferHeight = desktop.Height;
    parameters->BackBufferFormat = D3DFMT_X8R8G8B8;
    parameters->BackBufferCount = 1;
    parameters->SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters->hDeviceWindow = window;
}

static HRESULT create(IDirect3D9 *d3d, D3DPRESENT_PARAMETERS *parameters, DWORD flags, IDirect3DDevice9 **device)
{
    *device = NULL;
    return IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, parameters->hDeviceWindow,
                                   D3DCREATE_HARDWARE_VERTEXPROCESSING | flags, parameters, device);
}

static UINT kept_rate(IDirect3DDevice9 *device)
{
    D3DPRESENT_PARAMETERS kept = { 0 };
    IDirect3DSwapChain9 *chain;

    if (FAILED(IDirect3DDevice9_GetSwapChain(device, 0, &chain)))
        return ~0u;
    IDirect3DSwapChain9_GetPresentParameters(chain, &kept);
    IDirect3DSwapChain9_Release(chain);
    return kept.FullScreen_RefreshRateInHz;
}

static void test_rates(IDirect3D9 *d3d)
{
    static const UINT rates[] = { 0, 1, 30, 59, 60, 75, 85, 144, 1000, 0x7fffffff, 0xffffffff };
    const HWND window = make_window(WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device;
    D3DDISPLAYMODE shown;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(rates); i++)
    {
        const UINT next = rates[(i + 1) % ARRAYSIZE(rates)];

        fill(&parameters, window);
        parameters.FullScreen_RefreshRateInHz = rates[i];
        hr = create(d3d, &parameters, 0, &device);
        ok(hr == D3D_OK, "%u Hz: CreateDevice returned %#lx\n", rates[i], hr);
        if (FAILED(hr))
            continue;
        ok(kept_rate(device) == (rates[i] ? rates[i] : desktop.RefreshRate), "%u Hz: the chain keeps %u Hz\n", rates[i],
           kept_rate(device));
        memset(&shown, 0, sizeof(shown));
        hr = IDirect3DDevice9_GetDisplayMode(device, 0, &shown);
        ok(hr == D3D_OK && shown.Width == desktop.Width && shown.Height == desktop.Height, "%u Hz: %#lx, %ux%u\n", rates[i],
           hr, shown.Width, shown.Height);
        parameters.FullScreen_RefreshRateInHz = next;
        hr = IDirect3DDevice9_Reset(device, &parameters);
        ok(hr == D3D_OK, "%u to %u Hz: Reset returned %#lx\n", rates[i], next, hr);
        IDirect3DDevice9_Release(device);
    }
    DestroyWindow(window);
}

static void test_sizes(IDirect3D9 *d3d)
{
    static const struct { UINT width, height; } sizes[] = { { 1234, 777 }, { 333, 222 }, { 640, 1 } };
    const HWND window = make_window(WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(sizes); i++)
    {
        fill(&parameters, window);
        parameters.BackBufferWidth = sizes[i].width;
        parameters.BackBufferHeight = sizes[i].height;
        hr = create(d3d, &parameters, 0, &device);
        ok(hr == D3DERR_INVALIDCALL && !device, "%ux%u: CreateDevice returned %#lx\n", sizes[i].width, sizes[i].height, hr);
        if (device)
            IDirect3DDevice9_Release(device);
    }
    DestroyWindow(window);
}

static void test_flags(IDirect3D9 *d3d)
{
    static const struct { DWORD flags; HRESULT windowed, fullscreen; } tests[] =
    {
        { 0, D3D_OK, D3D_OK },
        { D3DPRESENTFLAG_VIDEO, D3D_OK, D3D_OK },
        { D3DPRESENTFLAG_UNPRUNEDMODE, D3D_OK, D3D_OK },
        { D3DPRESENTFLAG_RESTRICTED_CONTENT, D3D_OK, D3DERR_INVALIDCALL },
        { D3DPRESENTFLAG_RESTRICT_SHARED_RESOURCE_DRIVER, D3DERR_INVALIDCALL, D3D_OK },
    };
    const HWND window = make_window(WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device;
    UINT i, windowed;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        for (windowed = 0; windowed < 2; windowed++)
        {
            fill(&parameters, window);
            parameters.Windowed = windowed;
            parameters.Flags = tests[i].flags;
            hr = create(d3d, &parameters, 0, &device);
            ok(hr == (windowed ? tests[i].windowed : tests[i].fullscreen), "windowed %u, flags %#lx: %#lx\n", windowed,
               tests[i].flags, hr);
            if (device)
                IDirect3DDevice9_Release(device);
        }
    }
    DestroyWindow(window);
}

static BOOL gdi_lists_16_bits(void)
{
    DEVMODEW mode;
    DWORD i;

    memset(&mode, 0, sizeof(mode));
    mode.dmSize = sizeof(mode);
    for (i = 0; EnumDisplaySettingsW(NULL, i, &mode); i++)
    {
        if (mode.dmBitsPerPel == 16)
            return TRUE;
    }
    return FALSE;
}

static void test_16_bit_modes(IDirect3D9 *d3d)
{
    const UINT count = IDirect3D9_GetAdapterModeCount(d3d, D3DADAPTER_DEFAULT, D3DFMT_X8R8G8B8);
    const UINT count_16 = IDirect3D9_GetAdapterModeCount(d3d, D3DADAPTER_DEFAULT, D3DFMT_R5G6B5);
    const HWND window = make_window(WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    const BOOL listed = gdi_lists_16_bits();
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device;
    D3DDISPLAYMODE mode, twin;
    HRESULT hr;
    UINT i;

    ok(count && count_16 == (listed ? count : 0), "%u modes of 32 bits, %u of 16\n", count, count_16);
    for (i = 0; i < count && i < count_16; i++)
    {
        hr = IDirect3D9_EnumAdapterModes(d3d, D3DADAPTER_DEFAULT, D3DFMT_X8R8G8B8, i, &mode);
        ok(hr == D3D_OK, "mode %u: %#lx\n", i, hr);
        hr = IDirect3D9_EnumAdapterModes(d3d, D3DADAPTER_DEFAULT, D3DFMT_R5G6B5, i, &twin);
        ok(hr == D3D_OK && twin.Format == D3DFMT_R5G6B5 && twin.Width == mode.Width && twin.Height == mode.Height &&
           twin.RefreshRate == mode.RefreshRate, "mode %u: %#lx, %ux%u@%u, format %u\n", i, hr, twin.Width, twin.Height,
           twin.RefreshRate, twin.Format);
    }
    fill(&parameters, window);
    parameters.BackBufferFormat = D3DFMT_R5G6B5;
    hr = create(d3d, &parameters, 0, &device);
    ok(hr == (listed ? D3D_OK : D3DERR_INVALIDCALL), "a 16 bit device: %#lx\n", hr);
    if (device)
    {
        memset(&mode, 0, sizeof(mode));
        IDirect3DDevice9_GetDisplayMode(device, 0, &mode);
        ok(mode.Format == desktop.Format, "a 16 bit device shows format %u\n", mode.Format);
        IDirect3DDevice9_Release(device);
        IDirect3D9_GetAdapterDisplayMode(d3d, D3DADAPTER_DEFAULT, &mode);
        ok(mode.Format == desktop.Format, "the desktop is left in format %u\n", mode.Format);
    }
    DestroyWindow(window);
}

static void test_extra_chain(IDirect3D9 *d3d)
{
    const HWND window = make_window(WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    D3DPRESENT_PARAMETERS parameters, kept;
    IDirect3DSwapChain9 *chain = NULL;
    IDirect3DDevice9 *device;
    RECT client;
    HRESULT hr;

    GetClientRect(window, &client);
    fill(&parameters, window);
    parameters.Windowed = TRUE;
    hr = create(d3d, &parameters, 0, &device);
    ok(hr == D3D_OK, "CreateDevice returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    memset(&parameters, 0, sizeof(parameters));
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    hr = IDirect3DDevice9_CreateAdditionalSwapChain(device, &parameters, &chain);
    ok(hr == D3D_OK, "CreateAdditionalSwapChain returned %#lx\n", hr);
    ok(parameters.BackBufferFormat == desktop.Format && parameters.BackBufferWidth == (UINT)client.right &&
       parameters.BackBufferHeight == (UINT)client.bottom && parameters.BackBufferCount == 1, "%ux%u, format %u, %u buffers\n",
       parameters.BackBufferWidth, parameters.BackBufferHeight, parameters.BackBufferFormat, parameters.BackBufferCount);
    if (chain)
    {
        memset(&kept, 0, sizeof(kept));
        IDirect3DSwapChain9_GetPresentParameters(chain, &kept);
        ok(kept.BackBufferFormat == desktop.Format, "the chain keeps format %u\n", kept.BackBufferFormat);
        IDirect3DSwapChain9_Release(chain);
    }
    IDirect3DDevice9_Release(device);
    DestroyWindow(window);
}

static SIZE frame_of(HWND window)
{
    RECT outside, inside;
    MSG message;
    SIZE frame;

    while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&message);
    GetWindowRect(window, &outside);
    GetClientRect(window, &inside);
    frame.cx = outside.right - outside.left - inside.right;
    frame.cy = outside.bottom - outside.top - inside.bottom;
    return frame;
}

static void test_frame(IDirect3D9 *d3d)
{
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device;
    SIZE before, after;
    HWND window;
    HRESULT hr;
    UINT reset;

    for (reset = 0; reset < 2; reset++)
    {
        window = make_window(WS_OVERLAPPEDWINDOW | WS_VISIBLE);
        before = frame_of(window);
        fill(&parameters, window);
        hr = create(d3d, &parameters, 0, &device);
        ok(hr == D3D_OK, "CreateDevice returned %#lx\n", hr);
        if (FAILED(hr))
            continue;
        after = frame_of(window);
        ok(!after.cx && !after.cy, "a fullscreen window has a frame of %ldx%ld\n", after.cx, after.cy);
        if (reset)
        {
            parameters.Windowed = TRUE;
            hr = IDirect3DDevice9_Reset(device, &parameters);
            ok(hr == D3D_OK, "Reset returned %#lx\n", hr);
        }
        else
        {
            IDirect3DDevice9_Release(device);
        }
        while (!(after = frame_of(window)).cx)
            MsgWaitForMultipleObjects(0, NULL, FALSE, INFINITE, QS_ALLINPUT);
        ok(before.cx && after.cx == before.cx && after.cy == before.cy, "reset %u: a frame of %ldx%ld, before %ldx%ld\n", reset,
           after.cx, after.cy, before.cx, before.cy);
        if (reset)
            IDirect3DDevice9_Release(device);
        DestroyWindow(window);
    }
}

static void test_foreground(IDirect3D9 *d3d)
{
    const HWND window = make_window(WS_OVERLAPPEDWINDOW);
    const HWND front = make_window(WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device;
    RECT rect;
    HRESULT hr;

    SetForegroundWindow(front);
    ok(GetForegroundWindow() == front, "the other window is not in front\n");
    fill(&parameters, window);
    hr = create(d3d, &parameters, D3DCREATE_NOWINDOWCHANGES, &device);
    ok(hr == D3D_OK, "CreateDevice returned %#lx\n", hr);
    ok(GetForegroundWindow() == window, "the focus window is not in front\n");
    GetWindowRect(window, &rect);
    ok(rect.left == 20 && rect.top == 30 && !IsWindowVisible(window), "the window was changed\n");
    if (device)
        IDirect3DDevice9_Release(device);
    DestroyWindow(front);
    DestroyWindow(window);
}

START_TEST(fullscreen_rules)
{
    IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);

    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;
    IDirect3D9_GetAdapterDisplayMode(d3d, D3DADAPTER_DEFAULT, &desktop);
    test_rates(d3d);
    test_sizes(d3d);
    test_flags(d3d);
    test_16_bit_modes(d3d);
    test_extra_chain(d3d);
    test_frame(d3d);
    test_foreground(d3d);
    IDirect3D9_Release(d3d);
}
