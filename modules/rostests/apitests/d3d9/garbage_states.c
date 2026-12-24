/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     States outside their range are accepted, drawn with, and leave nothing behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define SIDE 8

static IDirect3DDevice9 *device;
static IDirect3DSurface9 *target, *copy;

static const DWORD garbage[] = { 0, 5, 99, 0x100, 0xffffffff };

static void draw(const char *kind, UINT state, DWORD value)
{
    static const struct { float x, y, z, w; D3DCOLOR color; float u, v; } quad[] =
    {
        { -0.5f, -0.5f, 0.5f, 1.0f, 0xff20c040, 0.0f, 0.0f },
        { SIDE - 0.5f, -0.5f, 0.5f, 1.0f, 0xff20c040, 1.0f, 0.0f },
        { -0.5f, SIDE - 0.5f, 0.5f, 1.0f, 0xff20c040, 0.0f, 1.0f },
        { SIDE - 0.5f, SIDE - 0.5f, 0.5f, 1.0f, 0xff20c040, 1.0f, 1.0f },
    };
    HRESULT hr;

    hr = IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xff808080, 1.0f, 0);
    ok(hr == D3D_OK, "%s %u %#lx: Clear: %#lx\n", kind, state, value, hr);
    IDirect3DDevice9_BeginScene(device);
    hr = IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
    ok(hr == D3D_OK, "%s %u %#lx: DrawPrimitiveUP: %#lx\n", kind, state, value, hr);
    IDirect3DDevice9_EndScene(device);
}

static void check(const char *kind, UINT state, DWORD value)
{
    D3DCOLOR color = 0;
    D3DLOCKED_RECT locked;
    HRESULT hr;

    draw(kind, state, value);
    if (SUCCEEDED(IDirect3DSurface9_LockRect(copy, &locked, NULL, 0)))
    {
        memset(locked.pBits, 0, SIDE * locked.Pitch);
        IDirect3DSurface9_UnlockRect(copy);
    }
    hr = IDirect3DDevice9_GetRenderTargetData(device, target, copy);
    ok(hr == D3D_OK, "%s %u %#lx: GetRenderTargetData: %#lx\n", kind, state, value, hr);
    hr = IDirect3DSurface9_LockRect(copy, &locked, NULL, D3DLOCK_READONLY);
    ok(hr == D3D_OK, "%s %u %#lx: LockRect: %#lx\n", kind, state, value, hr);
    if (SUCCEEDED(hr))
    {
        color = ((D3DCOLOR *)((BYTE *)locked.pBits + 4 * locked.Pitch))[4] & 0xffffff;
        IDirect3DSurface9_UnlockRect(copy);
    }
    ok(color == 0x20c040, "%s %u %#lx: the next draw shows %#lx\n", kind, state, value, color);
}

static void enable_everything(BOOL enable)
{
    static const D3DRENDERSTATETYPE switches[] =
    {
        D3DRS_ZENABLE, D3DRS_STENCILENABLE, D3DRS_TWOSIDEDSTENCILMODE, D3DRS_ALPHABLENDENABLE,
        D3DRS_SEPARATEALPHABLENDENABLE, D3DRS_ALPHATESTENABLE, D3DRS_FOGENABLE,
    };
    UINT i;

    for (i = 0; i < ARRAY_SIZE(switches); i++)
        IDirect3DDevice9_SetRenderState(device, switches[i], enable);
}

static void test_render_states(void)
{
    static const struct { BYTE first, last; } defined[] =
    {
        { 7, 9 }, { 14, 16 }, { 19, 20 }, { 22, 29 }, { 34, 38 }, { 48, 48 }, { 52, 60 }, { 128, 137 }, { 139, 143 },
        { 145, 148 }, { 151, 152 }, { 154, 158 }, { 161, 163 }, { 165, 168 }, { 170, 175 }, { 178, 195 }, { 198, 209 },
    };
    DWORD before, got;
    HRESULT hr;
    UINT range, i, j;

    for (range = 0; range < ARRAY_SIZE(defined); range++)
    {
        for (i = defined[range].first; i <= defined[range].last; i++)
        {
            for (j = 0; j < ARRAY_SIZE(garbage); j++)
            {
                enable_everything(TRUE);
                IDirect3DDevice9_GetRenderState(device, i, &before);
                hr = IDirect3DDevice9_SetRenderState(device, i, garbage[j]);
                ok(hr == D3D_OK, "render state %u %#lx: %#lx\n", i, garbage[j], hr);
                hr = IDirect3DDevice9_GetRenderState(device, i, &got);
                ok(hr == D3D_OK && got == garbage[j], "render state %u %#lx: %#lx, %#lx\n", i, garbage[j], hr, got);
                draw("render state", i, garbage[j]);
                IDirect3DDevice9_SetRenderState(device, i, before);
                enable_everything(FALSE);
                check("render state", i, garbage[j]);
            }
        }
    }
}

/* Both drivers of Windows 11 look at the lowest bit of a depth switch, W-buffering included */
static void test_switches(void)
{
    static const DWORD values[] = { 1, 2, 3, 0x100 };
    static const struct { float x, y, z, w; D3DCOLOR color; float u, v; } far_quad[] =
    {
        { -0.5f, -0.5f, 0.9f, 1.0f, 0xffff0000, 0.0f, 0.0f },
        { SIDE - 0.5f, -0.5f, 0.9f, 1.0f, 0xffff0000, 1.0f, 0.0f },
        { -0.5f, SIDE - 0.5f, 0.9f, 1.0f, 0xffff0000, 0.0f, 1.0f },
        { SIDE - 0.5f, SIDE - 0.5f, 0.9f, 1.0f, 0xffff0000, 1.0f, 1.0f },
    };
    D3DLOCKED_RECT locked;
    D3DCOLOR color;
    UINT i, j;

    for (i = 0; i < 2; i++)
    {
        for (j = 0; j < ARRAY_SIZE(values); j++)
        {
            IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, i ? D3DZB_TRUE : values[j]);
            IDirect3DDevice9_SetRenderState(device, D3DRS_ZWRITEENABLE, i ? values[j] : TRUE);
            draw("switch", i, values[j]);
            IDirect3DDevice9_BeginScene(device);
            IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, far_quad, sizeof(far_quad[0]));
            IDirect3DDevice9_EndScene(device);
            IDirect3DDevice9_GetRenderTargetData(device, target, copy);
            color = 0;
            if (SUCCEEDED(IDirect3DSurface9_LockRect(copy, &locked, NULL, D3DLOCK_READONLY)))
            {
                color = ((D3DCOLOR *)((BYTE *)locked.pBits + 4 * locked.Pitch))[4] & 0xffffff;
                IDirect3DSurface9_UnlockRect(copy);
            }
            ok(color == ((values[j] & 1) ? 0x20c040 : 0xff0000), "%s %#lx: the depth test shows %#lx\n", i ? "ZWRITEENABLE" : "ZENABLE", values[j], color);
        }
    }
    IDirect3DDevice9_SetRenderState(device, D3DRS_ZENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_ZWRITEENABLE, TRUE);
}

static void test_samplers(void)
{
    DWORD before;
    HRESULT hr;
    UINT i, j;

    for (j = 0; j < ARRAY_SIZE(garbage); j++)
    {
        for (i = D3DSAMP_ADDRESSU; i <= D3DSAMP_DMAPOFFSET; i++)
        {
            IDirect3DDevice9_GetSamplerState(device, 0, i, &before);
            hr = IDirect3DDevice9_SetSamplerState(device, 0, i, garbage[j]);
            ok(hr == D3D_OK, "sampler state %u %#lx: %#lx\n", i, garbage[j], hr);
            draw("sampler state", i, garbage[j]);
            IDirect3DDevice9_SetSamplerState(device, 0, i, before);
            check("sampler state", i, garbage[j]);
        }
        for (i = D3DTSS_COLOROP; i <= D3DTSS_CONSTANT; i++)
        {
            if (FAILED(IDirect3DDevice9_GetTextureStageState(device, 0, i, &before)))
                continue;
            hr = IDirect3DDevice9_SetTextureStageState(device, 0, i, garbage[j]);
            ok(hr == D3D_OK, "stage state %u %#lx: %#lx\n", i, garbage[j], hr);
            draw("stage state", i, garbage[j]);
            IDirect3DDevice9_SetTextureStageState(device, 0, i, before);
            check("stage state", i, garbage[j]);
        }
    }
}

START_TEST(garbage_states)
{
    D3DPRESENT_PARAMETERS parameters = {0};
    IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);
    HWND window = CreateWindowA("static", "garbage", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    IDirect3DTexture9 *texture;
    D3DLOCKED_RECT locked;
    HRESULT hr;

    ok(d3d != NULL && window != NULL, "No Direct3D or window\n");
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.BackBufferWidth = parameters.BackBufferHeight = SIDE;
    parameters.BackBufferFormat = D3DFMT_X8R8G8B8;
    parameters.EnableAutoDepthStencil = TRUE;
    parameters.AutoDepthStencilFormat = D3DFMT_D24S8;
    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_SOFTWARE_VERTEXPROCESSING, &parameters, &device);
    ok(hr == D3D_OK, "CreateDevice: %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDirect3DDevice9_CreateRenderTarget(device, SIDE, SIDE, D3DFMT_X8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, NULL);
    ok(hr == D3D_OK, "CreateRenderTarget: %#lx\n", hr);
    hr = IDirect3DDevice9_CreateOffscreenPlainSurface(device, SIDE, SIDE, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, NULL);
    ok(hr == D3D_OK, "CreateOffscreenPlainSurface: %#lx\n", hr);
    hr = IDirect3DDevice9_CreateTexture(device, 1, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, NULL);
    ok(hr == D3D_OK, "CreateTexture: %#lx\n", hr);
    hr = IDirect3DTexture9_LockRect(texture, 0, &locked, NULL, 0);
    ok(hr == D3D_OK, "LockRect: %#lx\n", hr);
    *(D3DCOLOR *)locked.pBits = 0xffffffff;
    IDirect3DTexture9_UnlockRect(texture, 0);
    IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)texture);
    IDirect3DDevice9_SetRenderTarget(device, 0, target);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
    IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
    enable_everything(FALSE);

    test_switches();
    test_render_states();
    test_samplers();

    IDirect3DDevice9_SetTexture(device, 0, NULL);
    IDirect3DTexture9_Release(texture);
    IDirect3DSurface9_Release(copy);
    IDirect3DSurface9_Release(target);
    IDirect3DDevice9_Release(device);
    IDirect3D9_Release(d3d);
    DestroyWindow(window);
}
