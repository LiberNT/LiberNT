/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a software compositor copies an opaque flip model client
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>

#include "frame_work.h"

#define PRESENTS 12
#define WIDTH    400
#define HEIGHT   300

START_TEST(client_copy)
{
    static DPT_SNAPSHOT Snapshot;
    const DPT_DOMAIN *Dwm = &Snapshot.Domain[0];
    HMODULE Profiler = LoadLibraryW(L"dwmprof.dll");
    PROFILE_START Start = Profiler ? (PROFILE_START)GetProcAddress(Profiler, "DwmProfileStartCapture") : NULL;
    PROFILE_STOP Stop = Profiler ? (PROFILE_STOP)GetProcAddress(Profiler, "DwmProfileStopCapture") : NULL;
    DXGI_SWAP_CHAIN_DESC Desc = {0};
    ID3D11RenderTargetView *View = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Texture2D *Buffer = NULL;
    IDXGISwapChain *SwapChain = NULL;
    ID3D11Device *Device = NULL;
    ULONGLONG Shaded = MAXULONGLONG;
    ULONG Session = 0, Step;
    BOOL Enabled = FALSE;
    HWND Window;
    HRESULT hr;

    if (!Start || !Stop || FAILED(DwmIsCompositionEnabled(&Enabled)) || !Enabled)
    {
        skip("The compositor or its profiler is not available\n");
        return;
    }
    if (!SoftwareCompositor())
    {
        skip("Only a software compositor copies opaque layers\n");
        return;
    }
    Window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", NULL, WS_POPUP | WS_VISIBLE,
                             200, 160, WIDTH, HEIGHT, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(Window != NULL, "CreateWindowExW failed, error %lu\n", GetLastError());
    if (!Window)
        return;
    Desc.BufferDesc.Width = WIDTH;
    Desc.BufferDesc.Height = HEIGHT;
    Desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = 2;
    Desc.OutputWindow = Window;
    Desc.Windowed = TRUE;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    hr = D3D11CreateDeviceAndSwapChain(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Desc,
                                       &SwapChain, &Device, NULL, &Context);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;
    hr = IDXGISwapChain_GetBuffer(SwapChain, 0, &IID_ID3D11Texture2D, (void **)&Buffer);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;
    hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Buffer, NULL, &View);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        goto Done;

    for (Step = 0; Step < PRESENTS + 4; ++Step)
    {
        const FLOAT Color[4] = {(Step & 1) ? 1.0f : 0.0f, 0.5f, 0.25f, 1.0f};
        ULONGLONG Pixels;

        ok_hr(Start(&Session), S_OK);
        ID3D11DeviceContext_ClearRenderTargetView(Context, View, Color);
        ok_hr(IDXGISwapChain_Present(SwapChain, 0, 0), S_OK);
        ok_hr(DwmFlush(), S_OK);
        ok_hr(Stop(Session, &Snapshot, sizeof(Snapshot)), S_OK);
        ok(Snapshot.Available & 1, "The compositor returned no counters\n");
        if (Dwm->Counter[DPT_BEGIN].Bytes / sizeof(ULONG) < WIDTH * HEIGHT)
            continue;
        Pixels = Dwm->Counter[DPT_SHARED_COMPOSE].Bytes / sizeof(ULONG);
        trace("%I64u pixels shaded in %I64u draws and %I64u frames for present %lu\n", Pixels,
              Dwm->Counter[DPT_SHARED_COMPOSE].Entered, Dwm->Counter[DPT_BEGIN].Entered, Step);
        Shaded = min(Shaded, Pixels);
    }
    /* Other windows can only add to a present, so the least of them is the client alone. */
    ok(Shaded != MAXULONGLONG, "No present was drawn whole\n");
    ok(Shaded < WIDTH * HEIGHT / 4, "Every present of %u pixels shaded at least %I64u pixels\n", WIDTH * HEIGHT, Shaded);

Done:
    if (View)
        ID3D11RenderTargetView_Release(View);
    if (Buffer)
        ID3D11Texture2D_Release(Buffer);
    if (Context)
        ID3D11DeviceContext_Release(Context);
    if (SwapChain)
        IDXGISwapChain_Release(SwapChain);
    if (Device)
        ID3D11Device_Release(Device);
    DestroyWindow(Window);
}
