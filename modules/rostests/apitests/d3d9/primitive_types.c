/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Draws of an undefined primitive type succeed and draw nothing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define SIDE 8

static IDirect3DDevice9 *device;
static IDirect3DSurface9 *target, *copy;

static D3DCOLOR read_pixel(void)
{
    D3DCOLOR color = 0xdeadbeef;
    D3DLOCKED_RECT locked;
    HRESULT hr;

    hr = IDirect3DDevice9_GetRenderTargetData(device, target, copy);
    ok(hr == D3D_OK, "GetRenderTargetData: %#lx\n", hr);
    hr = IDirect3DSurface9_LockRect(copy, &locked, NULL, D3DLOCK_READONLY);
    ok(hr == D3D_OK, "LockRect: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        color = ((D3DCOLOR *)((BYTE *)locked.pBits + 2 * locked.Pitch))[2] & 0xffffff;
        IDirect3DSurface9_UnlockRect(copy);
    }
    return color;
}

START_TEST(primitive_types)
{
    static const struct { float x, y, z, w; D3DCOLOR color; } triangle[] =
    {
        { -0.5f, -0.5f, 0.5f, 1.0f, 0xff20c040 },
        { 2 * SIDE - 0.5f, -0.5f, 0.5f, 1.0f, 0xff20c040 },
        { -0.5f, 2 * SIDE - 0.5f, 0.5f, 1.0f, 0xff20c040 },
    };
    static const struct { D3DPRIMITIVETYPE type; D3DCOLOR color; } types[] =
    {
        { D3DPT_TRIANGLELIST, 0x20c040 }, { 0, 0x808080 }, { D3DPT_TRIANGLELIST, 0x20c040 }, { 7, 0x808080 },
        { D3DPT_TRIANGLELIST, 0x20c040 },
    };
    D3DPRESENT_PARAMETERS parameters = {0};
    IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);
    HWND window = CreateWindowA("static", "types", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    IDirect3DVertexBuffer9 *buffer;
    D3DCOLOR color;
    void *data;
    HRESULT hr;
    UINT i, j;

    ok(d3d != NULL && window != NULL, "No Direct3D or window\n");
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.BackBufferWidth = parameters.BackBufferHeight = SIDE;
    parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &parameters, &device);
    ok(hr == D3D_OK, "CreateDevice: %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDirect3DDevice9_CreateRenderTarget(device, SIDE, SIDE, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, NULL);
    ok(hr == D3D_OK, "CreateRenderTarget: %#lx\n", hr);
    hr = IDirect3DDevice9_CreateOffscreenPlainSurface(device, SIDE, SIDE, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, NULL);
    ok(hr == D3D_OK, "CreateOffscreenPlainSurface: %#lx\n", hr);
    hr = IDirect3DDevice9_CreateVertexBuffer(device, sizeof(triangle), 0, 0, D3DPOOL_MANAGED, &buffer, NULL);
    ok(hr == D3D_OK, "CreateVertexBuffer: %#lx\n", hr);
    hr = IDirect3DVertexBuffer9_Lock(buffer, 0, 0, &data, 0);
    ok(hr == D3D_OK, "Lock: %#lx\n", hr);
    memcpy(data, triangle, sizeof(triangle));
    IDirect3DVertexBuffer9_Unlock(buffer);
    IDirect3DDevice9_SetRenderTarget(device, 0, target);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);

    for (j = 0; j < 2; j++)
    {
        for (i = 0; i < ARRAY_SIZE(types); i++)
        {
            /* Windows runs out of memory over type 7 read from application memory */
            if (j && types[i].type == 7)
                continue;
            IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xff808080, 1.0f, 0);
            IDirect3DDevice9_SetStreamSource(device, 0, buffer, 0, sizeof(triangle[0]));
            IDirect3DDevice9_BeginScene(device);
            if (j)
                hr = IDirect3DDevice9_DrawPrimitiveUP(device, types[i].type, 1, triangle, sizeof(triangle[0]));
            else
                hr = IDirect3DDevice9_DrawPrimitive(device, types[i].type, 0, 1);
            ok(hr == D3D_OK, "%u: type %u: %#lx\n", j, types[i].type, hr);
            IDirect3DDevice9_EndScene(device);
            color = read_pixel();
            ok(color == types[i].color, "%u: type %u shows %#lx\n", j, types[i].type, color);
        }
    }

    IDirect3DVertexBuffer9_Release(buffer);
    IDirect3DSurface9_Release(copy);
    IDirect3DSurface9_Release(target);
    IDirect3DDevice9_Release(device);
    IDirect3D9_Release(d3d);
    DestroyWindow(window);
}
