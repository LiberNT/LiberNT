/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IDirect3D9::CreateDevice checks the present flags and the windowed presentation parameters
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

START_TEST(presentparams)
{
    static const struct
    {
        const char *name;
        DWORD flags;
        BOOL depth;
        UINT interval;
        UINT refresh;
        HRESULT expected;
    }
    tests[] =
    {
        { "plain", 0, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0, D3D_OK },
        { "lockable", D3DPRESENTFLAG_LOCKABLE_BACKBUFFER, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0, D3D_OK },
        { "device clip", D3DPRESENTFLAG_DEVICECLIP, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0, D3D_OK },
        { "video", D3DPRESENTFLAG_VIDEO, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0, D3D_OK },
        { "unpruned", D3DPRESENTFLAG_UNPRUNEDMODE, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0, D3D_OK },
        { "restricted", D3DPRESENTFLAG_RESTRICTED_CONTENT, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0, D3D_OK },
        { "discard with depth", D3DPRESENTFLAG_DISCARD_DEPTHSTENCIL, TRUE, D3DPRESENT_INTERVAL_DEFAULT, 0, D3D_OK },
        { "one", 0, FALSE, D3DPRESENT_INTERVAL_ONE, 0, D3D_OK },
        { "immediate", 0, FALSE, D3DPRESENT_INTERVAL_IMMEDIATE, 0, D3D_OK },
        { "discard without depth", D3DPRESENTFLAG_DISCARD_DEPTHSTENCIL, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0,
          D3DERR_INVALIDCALL },
        { "flag 0x8", 0x8, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0, D3DERR_INVALIDCALL },
        { "flag 0x1000", 0x1000, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0, D3DERR_INVALIDCALL },
        { "flag 0x80000000", 0x80000000, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0, D3DERR_INVALIDCALL },
        { "windowed no autorotate", D3DPRESENTFLAG_NOAUTOROTATE, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 0,
          D3DERR_INVALIDCALL },
        { "windowed interval two", 0, FALSE, D3DPRESENT_INTERVAL_TWO, 0, D3DERR_INVALIDCALL },
        { "windowed interval three", 0, FALSE, D3DPRESENT_INTERVAL_THREE, 0, D3DERR_INVALIDCALL },
        { "windowed interval four", 0, FALSE, D3DPRESENT_INTERVAL_FOUR, 0, D3DERR_INVALIDCALL },
        { "windowed refresh", 0, FALSE, D3DPRESENT_INTERVAL_DEFAULT, 60, D3DERR_INVALIDCALL },
    };
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device;
    BOOL depth_supported;
    IDirect3D9 *d3d;
    HRESULT hr;
    HWND window;
    UINT i;

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;
    window = CreateWindowW(L"static", L"presentparams", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);

    memset(&parameters, 0, sizeof(parameters));
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.hDeviceWindow = window;
    parameters.EnableAutoDepthStencil = TRUE;
    parameters.AutoDepthStencilFormat = D3DFMT_D16;
    device = NULL;
    depth_supported = SUCCEEDED(IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
                                                        D3DCREATE_SOFTWARE_VERTEXPROCESSING, &parameters, &device));
    if (device)
        IDirect3DDevice9_Release(device);

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        memset(&parameters, 0, sizeof(parameters));
        parameters.Windowed = TRUE;
        parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
        parameters.hDeviceWindow = window;
        parameters.Flags = tests[i].flags;
        parameters.EnableAutoDepthStencil = tests[i].depth;
        parameters.AutoDepthStencilFormat = D3DFMT_D16;
        parameters.PresentationInterval = tests[i].interval;
        parameters.FullScreen_RefreshRateInHz = tests[i].refresh;
        device = NULL;
        hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window,
                                     D3DCREATE_SOFTWARE_VERTEXPROCESSING, &parameters, &device);
        if (SUCCEEDED(tests[i].expected) && tests[i].depth && !depth_supported)
        {
            skip("%s: no D16 automatic depth stencil\n", tests[i].name);
            if (device)
                IDirect3DDevice9_Release(device);
            continue;
        }
        ok(hr == tests[i].expected, "%s: CreateDevice returned %#lx\n", tests[i].name, hr);
        if (device)
            IDirect3DDevice9_Release(device);
    }

    DestroyWindow(window);
    IDirect3D9_Release(d3d);
}
