/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Generated mip levels follow every change of the top level, and a clear stays inside the scissor rectangle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define TOP_SIZE 64
#define TARGET_SIZE 8

static IDirect3DDevice9 *device;
static IDirect3DSurface9 *target, *copy;

static D3DCOLOR pixel(UINT x, UINT y)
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
        color = ((D3DCOLOR *)((BYTE *)locked.pBits + y * locked.Pitch))[x] & 0xffffff;
        IDirect3DSurface9_UnlockRect(copy);
    }
    return color;
}

static void check_small(const char *how, IDirect3DTexture9 *texture, D3DCOLOR expected)
{
    static const struct { float x, y, z, w, u, v; } quad[] =
    {
        { -0.5f, -0.5f, 0.5f, 1.0f, 0.0f, 0.0f },
        { TARGET_SIZE - 0.5f, -0.5f, 0.5f, 1.0f, 1.0f, 0.0f },
        { -0.5f, TARGET_SIZE - 0.5f, 0.5f, 1.0f, 0.0f, 1.0f },
        { TARGET_SIZE - 0.5f, TARGET_SIZE - 0.5f, 0.5f, 1.0f, 1.0f, 1.0f },
    };
    D3DCOLOR color;
    HRESULT hr;

    IDirect3DDevice9_SetRenderTarget(device, 0, target);
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xff808080, 1.0f, 0);
    IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)texture);
    IDirect3DDevice9_BeginScene(device);
    hr = IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
    ok(hr == D3D_OK, "%s: DrawPrimitiveUP: %#lx\n", how, hr);
    IDirect3DDevice9_EndScene(device);
    color = pixel(4, 4);
    ok(color == (expected & 0xffffff), "%s: a small level shows %#lx, expected %#lx\n", how, color, expected & 0xffffff);
}

static void fill(IDirect3DTexture9 *texture, D3DCOLOR color)
{
    D3DLOCKED_RECT locked;
    HRESULT hr;
    UINT x, y;

    hr = IDirect3DTexture9_LockRect(texture, 0, &locked, NULL, 0);
    ok(hr == D3D_OK, "LockRect: %#lx\n", hr);
    if (FAILED(hr))
        return;
    for (y = 0; y < TOP_SIZE; y++)
        for (x = 0; x < TOP_SIZE; x++)
            ((D3DCOLOR *)((BYTE *)locked.pBits + y * locked.Pitch))[x] = color;
    IDirect3DTexture9_UnlockRect(texture, 0);
}

static IDirect3DTexture9 *create(DWORD usage, D3DPOOL pool, UINT levels)
{
    IDirect3DTexture9 *texture = NULL;
    HRESULT hr;

    hr = IDirect3DDevice9_CreateTexture(device, TOP_SIZE, TOP_SIZE, levels, usage, D3DFMT_A8R8G8B8, pool, &texture, NULL);
    ok(hr == D3D_OK, "usage %#lx, pool %u: %#lx\n", usage, pool, hr);
    return texture;
}

static void test_changes(void)
{
    IDirect3DTexture9 *managed, *video, *memory;
    IDirect3DSurface9 *top, *source;
    HRESULT hr;

    managed = create(D3DUSAGE_AUTOGENMIPMAP, D3DPOOL_MANAGED, 0);
    video = create(D3DUSAGE_AUTOGENMIPMAP | D3DUSAGE_RENDERTARGET, D3DPOOL_DEFAULT, 0);
    memory = create(0, D3DPOOL_SYSTEMMEM, 1);
    if (managed && video && memory)
    {
        fill(managed, 0xffff0000);
        check_small("a managed texture", managed, 0xffff0000);
        fill(managed, 0xff00ff00);
        check_small("a managed texture filled again while it is set", managed, 0xff00ff00);

        IDirect3DTexture9_GetSurfaceLevel(video, 0, &top);
        IDirect3DTexture9_GetSurfaceLevel(memory, 0, &source);

        fill(memory, 0xff0000ff);
        hr = IDirect3DDevice9_UpdateTexture(device, (IDirect3DBaseTexture9 *)memory, (IDirect3DBaseTexture9 *)video);
        ok(hr == D3D_OK, "UpdateTexture: %#lx\n", hr);
        check_small("UpdateTexture", video, 0xff0000ff);

        fill(memory, 0xffffff00);
        hr = IDirect3DDevice9_UpdateSurface(device, source, NULL, top, NULL);
        ok(hr == D3D_OK, "UpdateSurface: %#lx\n", hr);
        check_small("UpdateSurface", video, 0xffffff00);

        hr = IDirect3DDevice9_ColorFill(device, top, NULL, 0xff00ffff);
        ok(hr == D3D_OK, "ColorFill: %#lx\n", hr);
        check_small("ColorFill", video, 0xff00ffff);

        IDirect3DDevice9_SetTexture(device, 0, NULL);
        hr = IDirect3DDevice9_SetRenderTarget(device, 0, top);
        ok(hr == D3D_OK, "SetRenderTarget: %#lx\n", hr);
        IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xffff00ff, 1.0f, 0);
        check_small("a clear", video, 0xffff00ff);

        IDirect3DDevice9_SetTexture(device, 0, NULL);
        hr = IDirect3DDevice9_ColorFill(device, target, NULL, 0xff204060);
        ok(hr == D3D_OK, "ColorFill: %#lx\n", hr);
        hr = IDirect3DDevice9_StretchRect(device, target, NULL, top, NULL, D3DTEXF_POINT);
        ok(hr == D3D_OK, "StretchRect: %#lx\n", hr);
        check_small("StretchRect", video, 0xff204060);

        IDirect3DSurface9_Release(top);
        IDirect3DSurface9_Release(source);
    }
    IDirect3DDevice9_SetTexture(device, 0, NULL);
    if (managed)
        IDirect3DTexture9_Release(managed);
    if (video)
        IDirect3DTexture9_Release(video);
    if (memory)
        IDirect3DTexture9_Release(memory);
}

static void test_scissored_clear(void)
{
    static const RECT scissor = { 2, 2, 6, 6 }, outside = { 0, 0, 1, 1 };
    static const D3DRECT area = { 4, 4, 8, 8 };

    IDirect3DDevice9_SetRenderTarget(device, 0, target);
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xffffffff, 1.0f, 0);
    IDirect3DDevice9_SetScissorRect(device, &scissor);
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xff0000ff, 1.0f, 0);
    ok(pixel(0, 0) == 0x0000ff && pixel(7, 7) == 0x0000ff, "the rectangle counts without the test: %#lx\n", pixel(0, 0));

    IDirect3DDevice9_SetRenderState(device, D3DRS_SCISSORTESTENABLE, TRUE);
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xffff0000, 1.0f, 0);
    ok(pixel(3, 3) == 0xff0000 && pixel(5, 5) == 0xff0000, "inside: %#lx %#lx\n", pixel(3, 3), pixel(5, 5));
    ok(pixel(1, 1) == 0x0000ff && pixel(6, 6) == 0x0000ff, "outside: %#lx %#lx\n", pixel(1, 1), pixel(6, 6));
    IDirect3DDevice9_Clear(device, 1, &area, D3DCLEAR_TARGET, 0xff00ff00, 1.0f, 0);
    ok(pixel(5, 5) == 0x00ff00, "inside both: %#lx\n", pixel(5, 5));
    ok(pixel(3, 3) == 0xff0000 && pixel(7, 7) == 0x0000ff, "inside one: %#lx %#lx\n", pixel(3, 3), pixel(7, 7));
    IDirect3DDevice9_SetScissorRect(device, &outside);
    ok(IDirect3DDevice9_Clear(device, 1, &area, D3DCLEAR_TARGET, 0xff808080, 1.0f, 0) == D3D_OK, "an empty clear failed\n");
    ok(pixel(5, 5) == 0x00ff00, "an empty clear left %#lx\n", pixel(5, 5));
    IDirect3DDevice9_SetRenderState(device, D3DRS_SCISSORTESTENABLE, FALSE);
}

START_TEST(autogen_mips)
{
    D3DPRESENT_PARAMETERS parameters;
    IDirect3D9 *d3d;
    HWND window;
    HRESULT hr;

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;
    window = CreateWindowW(L"static", L"autogen_mips", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
    memset(&parameters, 0, sizeof(parameters));
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.hDeviceWindow = window;
    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING,
                                 &parameters, &device);
    ok(hr == D3D_OK, "CreateDevice: %#lx\n", hr);
    if (device)
    {
        hr = IDirect3DDevice9_CreateRenderTarget(device, TARGET_SIZE, TARGET_SIZE, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0,
                                                 FALSE, &target, NULL);
        ok(hr == D3D_OK, "CreateRenderTarget: %#lx\n", hr);
        hr = IDirect3DDevice9_CreateOffscreenPlainSurface(device, TARGET_SIZE, TARGET_SIZE, D3DFMT_A8R8G8B8,
                                                          D3DPOOL_SYSTEMMEM, &copy, NULL);
        ok(hr == D3D_OK, "CreateOffscreenPlainSurface: %#lx\n", hr);
        IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_TEX1);
        IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MIPFILTER, D3DTEXF_POINT);
        if (IDirect3D9_CheckDeviceFormat(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8, D3DUSAGE_AUTOGENMIPMAP,
                                         D3DRTYPE_TEXTURE, D3DFMT_A8R8G8B8) == D3D_OK)
            test_changes();
        else
            skip("no generated mip levels\n");
        test_scissored_clear();
        IDirect3DSurface9_Release(target);
        IDirect3DSurface9_Release(copy);
        IDirect3DDevice9_Release(device);
    }
    DestroyWindow(window);
    IDirect3D9_Release(d3d);
}
