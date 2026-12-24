/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     States that hold no number are accepted, drawn with, and leave nothing behind
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define SIDE 8

static IDirect3DDevice9 *device;
static IDirect3DSurface9 *target, *copy;

static const DWORD garbage[] = { 0xffffffff, 0x7fc00000, 0x7f800001, 0x7f800000, 0xff800000, 0x7f7fffff, 0x80000000, 0x00000001 };

static void draw(const char *state, DWORD value)
{
    static const struct { float x, y, z, w; D3DCOLOR color; } quad[] =
    {
        { -0.5f, -0.5f, 0.5f, 1.0f, 0xff20c040 },
        { SIDE - 0.5f, -0.5f, 0.5f, 1.0f, 0xff20c040 },
        { -0.5f, SIDE - 0.5f, 0.5f, 1.0f, 0xff20c040 },
        { SIDE - 0.5f, SIDE - 0.5f, 0.5f, 1.0f, 0xff20c040 },
    };
    HRESULT hr;

    hr = IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xff808080, 1.0f, 0);
    ok(hr == D3D_OK, "%s %#lx: Clear: %#lx\n", state, value, hr);
    IDirect3DDevice9_BeginScene(device);
    hr = IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
    ok(hr == D3D_OK, "%s %#lx: DrawPrimitiveUP: %#lx\n", state, value, hr);
    hr = IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_POINTLIST, 1, quad, sizeof(quad[0]));
    ok(hr == D3D_OK, "%s %#lx: DrawPrimitiveUP of a point: %#lx\n", state, value, hr);
    IDirect3DDevice9_EndScene(device);
}

static void check(const char *state, DWORD value)
{
    D3DCOLOR color = 0;
    D3DLOCKED_RECT locked;
    HRESULT hr;

    draw(state, value);
    hr = IDirect3DSurface9_LockRect(copy, &locked, NULL, 0);
    ok(hr == D3D_OK, "%s %#lx: LockRect to clear: %#lx\n", state, value, hr);
    if (SUCCEEDED(hr))
    {
        memset(locked.pBits, 0, SIDE * locked.Pitch);
        IDirect3DSurface9_UnlockRect(copy);
    }
    hr = IDirect3DDevice9_GetRenderTargetData(device, target, copy);
    ok(hr == D3D_OK, "%s %#lx: GetRenderTargetData: %#lx\n", state, value, hr);
    hr = IDirect3DSurface9_LockRect(copy, &locked, NULL, D3DLOCK_READONLY);
    ok(hr == D3D_OK, "%s %#lx: LockRect: %#lx\n", state, value, hr);
    if (SUCCEEDED(hr))
    {
        color = ((D3DCOLOR *)((BYTE *)locked.pBits + 4 * locked.Pitch))[4] & 0xffffff;
        IDirect3DSurface9_UnlockRect(copy);
    }
    ok(color == 0x20c040, "%s %#lx: the next draw shows %#lx\n", state, value, color);
}

static void test_render_states(DWORD fog)
{
    static const struct { const char *name; D3DRENDERSTATETYPE state; } states[] =
    {
        { "FOGSTART", D3DRS_FOGSTART }, { "FOGEND", D3DRS_FOGEND }, { "FOGDENSITY", D3DRS_FOGDENSITY },
        { "POINTSIZE", D3DRS_POINTSIZE }, { "POINTSIZE_MIN", D3DRS_POINTSIZE_MIN }, { "POINTSIZE_MAX", D3DRS_POINTSIZE_MAX },
        { "POINTSCALE_A", D3DRS_POINTSCALE_A }, { "DEPTHBIAS", D3DRS_DEPTHBIAS },
        { "SLOPESCALEDEPTHBIAS", D3DRS_SLOPESCALEDEPTHBIAS }, { "TWEENFACTOR", D3DRS_TWEENFACTOR },
    };
    DWORD before, got;
    HRESULT hr;
    UINT i, j;

    for (i = 0; i < ARRAY_SIZE(states); i++)
    {
        IDirect3DDevice9_GetRenderState(device, states[i].state, &before);
        for (j = 0; j < ARRAY_SIZE(garbage); j++)
        {
            IDirect3DDevice9_SetRenderState(device, D3DRS_FOGENABLE, fog != D3DFOG_NONE);
            IDirect3DDevice9_SetRenderState(device, D3DRS_FOGTABLEMODE, fog);
            hr = IDirect3DDevice9_SetRenderState(device, states[i].state, garbage[j]);
            ok(hr == D3D_OK, "%s %#lx: SetRenderState: %#lx\n", states[i].name, garbage[j], hr);
            hr = IDirect3DDevice9_GetRenderState(device, states[i].state, &got);
            ok(hr == D3D_OK && got == garbage[j], "%s %#lx: GetRenderState: %#lx, %#lx\n", states[i].name, garbage[j], hr, got);
            draw(states[i].name, garbage[j]);
            IDirect3DDevice9_SetRenderState(device, states[i].state, before);
            IDirect3DDevice9_SetRenderState(device, D3DRS_FOGENABLE, FALSE);
            IDirect3DDevice9_SetRenderState(device, D3DRS_FOGTABLEMODE, D3DFOG_NONE);
            check(states[i].name, garbage[j]);
        }
    }
}

static void test_stages(void)
{
    static const struct { const char *name; D3DTEXTURESTAGESTATETYPE state; } states[] =
    {
        { "BUMPENVMAT00", D3DTSS_BUMPENVMAT00 }, { "BUMPENVMAT11", D3DTSS_BUMPENVMAT11 },
        { "BUMPENVLSCALE", D3DTSS_BUMPENVLSCALE }, { "BUMPENVLOFFSET", D3DTSS_BUMPENVLOFFSET },
    };
    float plane[4];
    HRESULT hr;
    UINT i, j;

    for (j = 0; j < ARRAY_SIZE(garbage); j++)
    {
        for (i = 0; i < ARRAY_SIZE(states); i++)
        {
            hr = IDirect3DDevice9_SetTextureStageState(device, 0, states[i].state, garbage[j]);
            ok(hr == D3D_OK, "%s %#lx: SetTextureStageState: %#lx\n", states[i].name, garbage[j], hr);
            draw(states[i].name, garbage[j]);
            IDirect3DDevice9_SetTextureStageState(device, 0, states[i].state, 0);
            check(states[i].name, garbage[j]);
        }
        hr = IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MIPMAPLODBIAS, garbage[j]);
        ok(hr == D3D_OK, "MIPMAPLODBIAS %#lx: SetSamplerState: %#lx\n", garbage[j], hr);
        draw("MIPMAPLODBIAS", garbage[j]);
        IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MIPMAPLODBIAS, 0);
        check("MIPMAPLODBIAS", garbage[j]);

        for (i = 0; i < 4; i++)
            memcpy(&plane[i], &garbage[j], sizeof(plane[i]));
        hr = IDirect3DDevice9_SetClipPlane(device, 0, plane);
        ok(hr == D3D_OK, "clip plane %#lx: SetClipPlane: %#lx\n", garbage[j], hr);
        IDirect3DDevice9_SetRenderState(device, D3DRS_CLIPPLANEENABLE, 1);
        draw("clip plane", garbage[j]);
        IDirect3DDevice9_SetRenderState(device, D3DRS_CLIPPLANEENABLE, 0);
        check("clip plane", garbage[j]);
    }
}

static void test_bias(void)
{
    static const D3DCOLOR levels[] = { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffffffff };
    static const struct { float x, y, z, w, u, v; } quad[] =
    {
        { -0.5f, -0.5f, 0.5f, 1.0f, 0.0f, 0.0f },
        { SIDE - 0.5f, -0.5f, 0.5f, 1.0f, 1.0f, 0.0f },
        { -0.5f, SIDE - 0.5f, 0.5f, 1.0f, 0.0f, 1.0f },
        { SIDE - 0.5f, SIDE - 0.5f, 0.5f, 1.0f, 1.0f, 1.0f },
    };
    static const struct { DWORD value; UINT level; } tests[] =
    {
        { 0x00000000, 0 }, { 0x3f800000, 1 }, { 0x40000000, 2 }, { 0x40400000, 3 }, { 0x417e0000, 3 }, { 0x41800000, 3 },
        { 0x41a00000, 3 }, { 0x447a0000, 3 }, { 0x7f7fffff, 3 }, { 0x7f800000, 3 }, { 0xbf800000, 0 }, { 0xc1800000, 0 },
        { 0xc1880000, 0 }, { 0xc47a0000, 0 }, { 0xff7fffff, 0 }, { 0xff800000, 0 }, { 0x3f800000, 1 },
    };
    IDirect3DTexture9 *texture;
    D3DLOCKED_RECT locked;
    HRESULT hr;
    UINT i, x, y;

    hr = IDirect3DDevice9_CreateTexture(device, SIDE, SIDE, ARRAY_SIZE(levels), 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &texture, NULL);
    ok(hr == D3D_OK, "CreateTexture: %#lx\n", hr);
    if (FAILED(hr))
        return;
    for (i = 0; i < ARRAY_SIZE(levels); i++)
    {
        hr = IDirect3DTexture9_LockRect(texture, i, &locked, NULL, 0);
        ok(hr == D3D_OK, "LockRect of level %u: %#lx\n", i, hr);
        for (y = 0; y < SIDE >> i; y++)
            for (x = 0; x < SIDE >> i; x++)
                ((D3DCOLOR *)((BYTE *)locked.pBits + y * locked.Pitch))[x] = levels[i];
        IDirect3DTexture9_UnlockRect(texture, i);
    }
    IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)texture);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_TEX1);
    IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MIPFILTER, D3DTEXF_POINT);
    for (i = 0; i < ARRAY_SIZE(tests); i++)
    {
        D3DCOLOR color = 0;

        hr = IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MIPMAPLODBIAS, tests[i].value);
        ok(hr == D3D_OK, "bias %#lx: SetSamplerState: %#lx\n", tests[i].value, hr);
        IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xff808080, 1.0f, 0);
        IDirect3DDevice9_BeginScene(device);
        hr = IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
        ok(hr == D3D_OK, "bias %#lx: DrawPrimitiveUP: %#lx\n", tests[i].value, hr);
        IDirect3DDevice9_EndScene(device);
        hr = IDirect3DDevice9_GetRenderTargetData(device, target, copy);
        ok(hr == D3D_OK, "bias %#lx: GetRenderTargetData: %#lx\n", tests[i].value, hr);
        hr = IDirect3DSurface9_LockRect(copy, &locked, NULL, 0);
        ok(hr == D3D_OK, "bias %#lx: LockRect: %#lx\n", tests[i].value, hr);
        if (SUCCEEDED(hr))
        {
            color = ((D3DCOLOR *)((BYTE *)locked.pBits + 4 * locked.Pitch))[4];
            memset(locked.pBits, 0, SIDE * locked.Pitch);
            IDirect3DSurface9_UnlockRect(copy);
        }
        ok((color & 0xffffff) == (levels[tests[i].level] & 0xffffff), "bias %#lx: %#lx instead of level %u\n",
           tests[i].value, color, tests[i].level);
    }
    IDirect3DDevice9_SetSamplerState(device, 0, D3DSAMP_MIPMAPLODBIAS, 0);
    IDirect3DDevice9_SetTexture(device, 0, NULL);
    IDirect3DTexture9_Release(texture);
}

START_TEST(garbage_floats)
{
    D3DPRESENT_PARAMETERS parameters = {0};
    IDirect3D9 *d3d = Direct3DCreate9(D3D_SDK_VERSION);
    HWND window = CreateWindowA("static", "garbage", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, NULL, NULL);
    HRESULT hr;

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
    IDirect3DDevice9_SetRenderTarget(device, 0, target);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);

    test_render_states(D3DFOG_NONE);
    test_render_states(D3DFOG_LINEAR);
    test_render_states(D3DFOG_EXP);
    test_stages();
    test_bias();

    IDirect3DSurface9_Release(copy);
    IDirect3DSurface9_Release(target);
    IDirect3DDevice9_Release(device);
    IDirect3D9_Release(d3d);
    DestroyWindow(window);
}
