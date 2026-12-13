/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A refused lockable multisampled back buffer leaves other threads free to create devices
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

struct create_args
{
    IDirect3D9 *d3d;
    HWND window;
    HRESULT hr;
};

static DWORD WINAPI CreateThread9(void *context)
{
    struct create_args *args = context;
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device = NULL;

    memset(&parameters, 0, sizeof(parameters));
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.hDeviceWindow = args->window;
    args->hr = IDirect3D9_CreateDevice(args->d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, args->window,
                                       D3DCREATE_SOFTWARE_VERTEXPROCESSING, &parameters, &device);
    if (device)
        IDirect3DDevice9_Release(device);
    return 0;
}

START_TEST(lockable)
{
    D3DPRESENT_PARAMETERS parameters;
    struct create_args args;
    IDirect3DDevice9 *device;
    IDirect3D9 *d3d;
    HANDLE thread;
    HWND window;
    DWORD wait = WAIT_OBJECT_0;
    HRESULT hr;

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;
    window = CreateWindowW(L"static", L"lockable", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);

    memset(&parameters, 0, sizeof(parameters));
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.hDeviceWindow = window;
    parameters.MultiSampleType = D3DMULTISAMPLE_4_SAMPLES;
    parameters.Flags = D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;
    device = NULL;
    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING,
                                 &parameters, &device);
    ok(hr == D3DERR_INVALIDCALL, "lockable multisampled back buffer: CreateDevice returned %#lx\n", hr);
    if (device)
        IDirect3DDevice9_Release(device);

    args.d3d = d3d;
    args.window = window;
    args.hr = E_FAIL;
    thread = CreateThread(NULL, 0, CreateThread9, &args, 0, NULL);
    ok(thread != NULL, "CreateThread failed\n");
    if (thread)
    {
        wait = WaitForSingleObject(thread, 5000);
        ok(wait == WAIT_OBJECT_0, "device creation on another thread did not finish: %lu\n", wait);
        if (wait == WAIT_OBJECT_0)
            ok(args.hr == D3D_OK, "CreateDevice on another thread returned %#lx\n", args.hr);
        else
            TerminateThread(thread, 0);
        CloseHandle(thread);
    }

    DestroyWindow(window);
    if (wait == WAIT_OBJECT_0)
        IDirect3D9_Release(d3d);
}
