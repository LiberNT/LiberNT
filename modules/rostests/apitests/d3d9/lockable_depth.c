/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program reads and writes the depth buffers whose format says it can
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define SIDE 64

static BOOL near_depth(const BYTE *row, UINT x, D3DFORMAT format, float expected)
{
    float value;

    if (format == D3DFMT_D16_LOCKABLE)
        value = ((const WORD *)row)[x] / 65535.0f;
    else
        value = ((const float *)row)[x];
    return value > expected - 0.0001f && value < expected + 0.0001f;
}

static DWORD color_at(IDirect3DDevice9 *device, IDirect3DSurface9 *target, IDirect3DSurface9 *staging, UINT x, UINT y)
{
    D3DLOCKED_RECT locked;
    DWORD color = 0xdeadbeef;
    HRESULT hr;

    hr = IDirect3DDevice9_GetRenderTargetData(device, target, staging);
    ok(hr == D3D_OK, "GetRenderTargetData returned %#lx\n", hr);
    hr = IDirect3DSurface9_LockRect(staging, &locked, NULL, D3DLOCK_READONLY);
    ok(hr == D3D_OK, "LockRect returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        color = ((DWORD *)((BYTE *)locked.pBits + y * locked.Pitch))[x] & 0xffffff;
        IDirect3DSurface9_UnlockRect(staging);
    }
    return color;
}

static void draw(IDirect3DDevice9 *device, float right, float depth, DWORD color)
{
    struct
    {
        float x, y, z, rhw;
        DWORD color;
    }
    quad[4];
    HRESULT hr;
    UINT i;

    for (i = 0; i < 4; ++i)
    {
        quad[i].x = (i & 1) ? right : 0.0f;
        quad[i].y = (i & 2) ? SIDE : 0.0f;
        quad[i].z = depth;
        quad[i].rhw = 1.0f;
        quad[i].color = color;
    }
    IDirect3DDevice9_BeginScene(device);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    hr = IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
    ok(hr == D3D_OK, "DrawPrimitiveUP returned %#lx\n", hr);
    IDirect3DDevice9_EndScene(device);
}

static void test_format(IDirect3D9 *d3d, IDirect3DDevice9 *device, D3DFORMAT format)
{
    IDirect3DSurface9 *depth = NULL, *target = NULL, *staging = NULL;
    D3DLOCKED_RECT locked;
    DWORD color;
    HRESULT hr;
    UINT x, y;

    hr = IDirect3D9_CheckDeviceFormat(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_DEPTHSTENCIL,
                                      D3DRTYPE_SURFACE, format);
    ok(hr == D3D_OK, "Format %u: CheckDeviceFormat returned %#lx\n", format, hr);
    hr = IDirect3D9_CheckDepthStencilMatch(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DFMT_X8R8G8B8, format);
    ok(hr == D3D_OK, "Format %u: CheckDepthStencilMatch returned %#lx\n", format, hr);
    hr = IDirect3DDevice9_CreateDepthStencilSurface(device, SIDE, SIDE, format, D3DMULTISAMPLE_NONE, 0, FALSE, &depth, NULL);
    ok(hr == D3D_OK, "Format %u: CreateDepthStencilSurface returned %#lx\n", format, hr);
    if (FAILED(hr))
        return;
    hr = IDirect3DDevice9_CreateRenderTarget(device, SIDE, SIDE, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, NULL);
    ok(hr == D3D_OK, "CreateRenderTarget returned %#lx\n", hr);
    hr = IDirect3DDevice9_CreateOffscreenPlainSurface(device, SIDE, SIDE, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &staging, NULL);
    ok(hr == D3D_OK, "CreateOffscreenPlainSurface returned %#lx\n", hr);
    if (!target || !staging)
        goto done;

    IDirect3DDevice9_SetDepthStencilSurface(device, NULL);
    hr = IDirect3DDevice9_SetRenderTarget(device, 0, target);
    ok(hr == D3D_OK, "SetRenderTarget returned %#lx\n", hr);
    hr = IDirect3DDevice9_SetDepthStencilSurface(device, depth);
    ok(hr == D3D_OK, "Format %u: SetDepthStencilSurface returned %#lx\n", format, hr);
    IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, D3DZB_TRUE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_ZWRITEENABLE, TRUE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);
    hr = IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff0000ff, 0.75f, 0);
    ok(hr == D3D_OK, "Format %u: Clear returned %#lx\n", format, hr);
    draw(device, SIDE / 2, 0.25f, 0xff00ff00);

    hr = IDirect3DSurface9_LockRect(depth, &locked, NULL, D3DLOCK_READONLY);
    ok(hr == D3D_OK, "Format %u: LockRect for reading returned %#lx\n", format, hr);
    if (SUCCEEDED(hr))
    {
        const BYTE *row = (const BYTE *)locked.pBits + SIDE / 2 * locked.Pitch;

        ok(near_depth(row, SIDE / 4, format, 0.25f), "Format %u: wrong depth under the quad\n", format);
        ok(near_depth(row, 3 * SIDE / 4, format, 0.75f), "Format %u: wrong depth beside the quad\n", format);
        hr = IDirect3DSurface9_UnlockRect(depth);
        ok(hr == D3D_OK, "Format %u: UnlockRect returned %#lx\n", format, hr);
    }

    hr = IDirect3DSurface9_LockRect(depth, &locked, NULL, 0);
    ok(hr == D3D_OK, "Format %u: LockRect for writing returned %#lx\n", format, hr);
    if (SUCCEEDED(hr))
    {
        for (y = 0; y < SIDE; ++y)
        {
            BYTE *row = (BYTE *)locked.pBits + y * locked.Pitch;

            for (x = 0; x < SIDE; ++x)
            {
                const float value = y < SIDE / 2 ? 0.125f : 0.875f;

                if (format == D3DFMT_D16_LOCKABLE)
                    ((WORD *)row)[x] = (WORD)(value * 65535.0f);
                else
                    ((float *)row)[x] = value;
            }
        }
        IDirect3DSurface9_UnlockRect(depth);
    }
    draw(device, SIDE, 0.5f, 0xffff0000);
    color = color_at(device, target, staging, 3 * SIDE / 4, SIDE / 4);
    ok(color == 0x0000ff, "Format %u: got %#lx behind the depth the program wrote\n", format, color);
    color = color_at(device, target, staging, 3 * SIDE / 4, 3 * SIDE / 4);
    ok(color == 0xff0000, "Format %u: got %#lx before the depth the program wrote\n", format, color);

done:
    IDirect3DDevice9_SetDepthStencilSurface(device, NULL);
    if (staging)
        IDirect3DSurface9_Release(staging);
    if (depth)
        IDirect3DSurface9_Release(depth);
    if (target)
    {
        IDirect3DSurface9 *back;

        if (SUCCEEDED(IDirect3DDevice9_GetBackBuffer(device, 0, 0, D3DBACKBUFFER_TYPE_MONO, &back)))
        {
            IDirect3DDevice9_SetRenderTarget(device, 0, back);
            IDirect3DSurface9_Release(back);
        }
        IDirect3DSurface9_Release(target);
    }
}

START_TEST(lockable_depth)
{
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device = NULL;
    IDirect3DSurface9 *surface;
    D3DLOCKED_RECT locked;
    IDirect3D9 *d3d;
    HWND window;
    HRESULT hr;

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;
    window = CreateWindowW(L"static", L"lockable_depth", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
    memset(&parameters, 0, sizeof(parameters));
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.hDeviceWindow = window;
    parameters.BackBufferWidth = parameters.BackBufferHeight = SIDE;
    parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING,
                                 &parameters, &device);
    ok(hr == D3D_OK, "CreateDevice returned %#lx\n", hr);
    if (device)
    {
        test_format(d3d, device, D3DFMT_D16_LOCKABLE);
        test_format(d3d, device, D3DFMT_D32F_LOCKABLE);
        hr = IDirect3DDevice9_CreateDepthStencilSurface(device, SIDE, SIDE, D3DFMT_D16, D3DMULTISAMPLE_NONE, 0, FALSE,
                                                        &surface, NULL);
        ok(hr == D3D_OK, "CreateDepthStencilSurface returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IDirect3DSurface9_LockRect(surface, &locked, NULL, D3DLOCK_READONLY);
            ok(hr == D3DERR_INVALIDCALL, "Locking D3DFMT_D16 returned %#lx\n", hr);
            IDirect3DSurface9_Release(surface);
        }
        IDirect3DDevice9_Release(device);
    }
    DestroyWindow(window);
    IDirect3D9_Release(d3d);
}
