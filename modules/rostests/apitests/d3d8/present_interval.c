/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the presentation intervals of windowed Direct3D 8 devices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d8.h>

#define FRAMES 60
/* Windows queues frames, and a virtual display can refresh faster than its mode says */
#define LEAST_REFRESHES 45

START_TEST(present_interval)
{
    static const struct { D3DSWAPEFFECT Effect; UINT Interval; HRESULT Result; BOOL Held; } Cases[] =
    {
        { D3DSWAPEFFECT_DISCARD, D3DPRESENT_INTERVAL_DEFAULT, D3D_OK, FALSE },
        { D3DSWAPEFFECT_DISCARD, D3DPRESENT_INTERVAL_ONE, D3DERR_INVALIDCALL, FALSE },
        { D3DSWAPEFFECT_DISCARD, D3DPRESENT_INTERVAL_TWO, D3DERR_INVALIDCALL, FALSE },
        { D3DSWAPEFFECT_DISCARD, D3DPRESENT_INTERVAL_IMMEDIATE, D3DERR_INVALIDCALL, FALSE },
        { D3DSWAPEFFECT_COPY, D3DPRESENT_INTERVAL_DEFAULT, D3D_OK, FALSE },
        { D3DSWAPEFFECT_COPY, D3DPRESENT_INTERVAL_IMMEDIATE, D3DERR_INVALIDCALL, FALSE },
        { D3DSWAPEFFECT_COPY_VSYNC, D3DPRESENT_INTERVAL_DEFAULT, D3D_OK, TRUE },
        { D3DSWAPEFFECT_COPY_VSYNC, D3DPRESENT_INTERVAL_ONE, D3DERR_INVALIDCALL, FALSE },
    };
    LARGE_INTEGER Frequency, Start, End;
    D3DPRESENT_PARAMETERS Params;
    IDirect3DDevice8 *Device;
    D3DDISPLAYMODE Mode;
    IDirect3D8 *D3D;
    HWND Window;
    HRESULT Hr;
    UINT i, Frame, Refreshes;

    Window = CreateWindowW(L"static", L"present_interval", WS_POPUP | WS_VISIBLE, 0, 0, 320, 240, NULL, NULL, NULL, NULL);
    D3D = Direct3DCreate8(D3D_SDK_VERSION);
    if (!Window || !D3D || FAILED(IDirect3D8_GetAdapterDisplayMode(D3D, D3DADAPTER_DEFAULT, &Mode)))
    {
        skip("no Direct3D 8\n");
        return;
    }
    for (i = 0; i < _countof(Cases); ++i)
    {
        ZeroMemory(&Params, sizeof(Params));
        Params.Windowed = TRUE;
        Params.BackBufferWidth = 320;
        Params.BackBufferHeight = 240;
        Params.BackBufferFormat = Mode.Format;
        Params.BackBufferCount = 1;
        Params.SwapEffect = Cases[i].Effect;
        Params.hDeviceWindow = Window;
        Params.FullScreen_PresentationInterval = Cases[i].Interval;
        Device = NULL;
        Hr = IDirect3D8_CreateDevice(D3D, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, Window, D3DCREATE_SOFTWARE_VERTEXPROCESSING,
                                     &Params, &Device);
        ok(Hr == Cases[i].Result, "effect %u interval %#x: %#lx, expected %#lx\n", Cases[i].Effect, Cases[i].Interval, Hr,
           Cases[i].Result);
        if (FAILED(Hr))
            continue;
        if (Cases[i].Held)
        {
            QueryPerformanceFrequency(&Frequency);
            QueryPerformanceCounter(&Start);
            for (Frame = 0; Frame < FRAMES; ++Frame)
                IDirect3DDevice8_Present(Device, NULL, NULL, NULL, NULL);
            QueryPerformanceCounter(&End);
            Refreshes = (UINT)((End.QuadPart - Start.QuadPart) * (Mode.RefreshRate ? Mode.RefreshRate : 60) / Frequency.QuadPart);
            ok(Refreshes >= LEAST_REFRESHES, "effect %u: %u frames in %u refreshes\n", Cases[i].Effect, FRAMES,
               Refreshes);
        }
        ZeroMemory(&Params, sizeof(Params));
        Params.Windowed = TRUE;
        Params.BackBufferWidth = 320;
        Params.BackBufferHeight = 240;
        Params.BackBufferFormat = Mode.Format;
        Params.SwapEffect = D3DSWAPEFFECT_DISCARD;
        Params.FullScreen_PresentationInterval = D3DPRESENT_INTERVAL_ONE;
        Hr = IDirect3DDevice8_Reset(Device, &Params);
        ok(Hr == D3D_OK, "Reset to a windowed interval: %#lx\n", Hr);
        IDirect3DDevice8_Release(Device);
    }
    IDirect3D8_Release(D3D);
    DestroyWindow(Window);
}
