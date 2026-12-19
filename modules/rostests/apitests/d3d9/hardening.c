/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3D9 multithreading, A2R10G10B10, CONST2 shader constants, and alpha test parity
 * COPYRIGHT:   Copyright 2026 LiberNT Team
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <stdlib.h>
#include <wine/test.h>

#define RT_SIZE 32

typedef struct
{
    float x, y, z, rhw;
    DWORD color;
} COLOR_VERTEX;

typedef struct
{
    float x, y, z, rhw;
    float u, v;
} TEX_VERTEX;

typedef struct
{
    float x, y, z;
} POS3_VERTEX;

/* ps_2_0: mov oC0, c0 */
static const DWORD ConstantPixelShader2[] =
{
    0xFFFF0200,
    0x02000001, 0x800F0800, 0xA0E40000,
    0x0000FFFF,
};

/* vs_2_0: dcl_position v0; mov oPos, v0 */
static const DWORD SimpleVertexShader2[] =
{
    0xFFFE0200,
    0x0200001F, 0x80000000, 0x900F0000,
    0x02000001, 0xC00F0000, 0x90E40000,
    0x0000FFFF,
};

/* ps_2_0: dcl v0; mov oC0, v0 */
static const DWORD DiffusePixelShader2[] =
{
    0xFFFF0200,
    0x0200001F, 0x80000000, 0x900F0000,
    0x02000001, 0x800F0800, 0x90E40000,
    0x0000FFFF,
};

/* ps_3_0: dcl_color v0; mov oC0, v0 */
static const DWORD DiffusePixelShader3[] =
{
    0xFFFF0300,
    0x0200001F, 0x8000000A, 0x900F0000,
    0x02000001, 0x800F0800, 0x90E40000,
    0x0000FFFF,
};

/* vs_3_0: dcl_position v0; dcl_position o0; dcl_color o1; def c2048, 0.25, 0.5, 0.75, 1.0; mov o0, v0; mov o1, c2048 */
static const DWORD Const2DefVertexShader3[] =
{
    0xFFFE0300,
    0x0200001F, 0x80000000, 0x900F0000,
    0x0200001F, 0x80000000, 0xE00F0000,
    0x0200001F, 0x8000000A, 0xE00F0001,
    0x05000051, 0xB00F0800, 0x3E800000, 0x3F000000, 0x3F400000, 0x3F800000,
    0x02000001, 0xE00F0000, 0x90E40000,
    0x02000001, 0xE00F0001, 0xB0E40800,
    0x0000FFFF,
};

/* vs_2_0: dcl_position v0; def c1, 0.25, 0.5, 0.75, 1.0; mov oPos, v0; mov oD0, c1 */
static const DWORD DefConstVertexShader2[] =
{
    0xFFFE0200,
    0x0200001F, 0x80000000, 0x900F0000,
    0x05000051, 0xA00F0001, 0x3E800000, 0x3F000000, 0x3F400000, 0x3F800000,
    0x02000001, 0xC00F0000, 0x90E40000,
    0x02000001, 0xD00F0000, 0xA0E40001,
    0x0000FFFF,
};

static BOOL ReadSurfaceCenter(IDirect3DDevice9 *dev, IDirect3DSurface9 *rt, IDirect3DSurface9 *sysmem, DWORD *out_pixel)
{
    D3DLOCKED_RECT locked;
    HRESULT hr;

    hr = IDirect3DDevice9_GetRenderTargetData(dev, rt, sysmem);
    ok(hr == D3D_OK, "GetRenderTargetData failed: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;

    hr = IDirect3DSurface9_LockRect(sysmem, &locked, NULL, D3DLOCK_READONLY);
    ok(hr == D3D_OK, "LockRect failed: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;

    *out_pixel = *(const DWORD *)((const BYTE *)locked.pBits + (RT_SIZE / 2) * locked.Pitch + (RT_SIZE / 2) * sizeof(DWORD));
    IDirect3DSurface9_UnlockRect(sysmem);
    return TRUE;
}

static void DrawFullColorQuad(IDirect3DDevice9 *dev, DWORD color)
{
    COLOR_VERTEX quad[4] =
    {
        { 0.0f, 0.0f, 0.5f, 1.0f, color },
        { (float)RT_SIZE, 0.0f, 0.5f, 1.0f, color },
        { 0.0f, (float)RT_SIZE, 0.5f, 1.0f, color },
        { (float)RT_SIZE, (float)RT_SIZE, 0.5f, 1.0f, color },
    };
    HRESULT hr;

    hr = IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    ok(hr == D3D_OK, "SetFVF failed: %#lx\n", hr);
    hr = IDirect3DDevice9_BeginScene(dev);
    ok(hr == D3D_OK, "BeginScene failed: %#lx\n", hr);
    hr = IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
    ok(hr == D3D_OK, "DrawPrimitiveUP failed: %#lx\n", hr);
    hr = IDirect3DDevice9_EndScene(dev);
    ok(hr == D3D_OK, "EndScene failed: %#lx\n", hr);
}

static void TestA2R10G10B10(IDirect3D9 *d3d, IDirect3DDevice9 *dev, IDirect3DSurface9 *rt8, IDirect3DSurface9 *sys8)
{
    IDirect3DTexture9 *tex = NULL;
    IDirect3DSurface9 *rt10 = NULL;
    IDirect3DSurface9 *sys10 = NULL;
    D3DLOCKED_RECT locked;
    DWORD pixel = 0;
    HRESULT hr;

    hr = IDirect3DDevice9_CreateTexture(dev, 8, 8, 1, 0, D3DFMT_A2R10G10B10, D3DPOOL_MANAGED, &tex, NULL);
    ok(hr == D3D_OK, "CreateTexture(A2R10G10B10) failed: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDirect3DTexture9_LockRect(tex, 0, &locked, NULL, 0);
        ok(hr == D3D_OK, "Texture LockRect(A2R10G10B10) failed: %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            DWORD a2 = 3u;
            DWORD r10 = 900u;
            DWORD g10 = 400u;
            DWORD b10 = 80u;
            DWORD val = (a2 << 30) | (r10 << 20) | (g10 << 10) | b10;
            for (UINT y = 0; y < 8; ++y)
            {
                DWORD *row = (DWORD *)((BYTE *)locked.pBits + y * locked.Pitch);
                for (UINT x = 0; x < 8; ++x)
                    row[x] = val;
            }
            IDirect3DTexture9_UnlockRect(tex, 0);
        }

        IDirect3DDevice9_SetRenderTarget(dev, 0, rt8);
        IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
        IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHATESTENABLE, FALSE);
        IDirect3DDevice9_SetPixelShader(dev, NULL);
        IDirect3DDevice9_SetVertexShader(dev, NULL);
        IDirect3DDevice9_SetTexture(dev, 0, (IDirect3DBaseTexture9 *)tex);
        IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
        IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
        IDirect3DDevice9_SetSamplerState(dev, 0, D3DSAMP_MINFILTER, D3DTEXF_POINT);

        {
            TEX_VERTEX quad[4] =
            {
                { 0.0f, 0.0f, 0.5f, 1.0f, 0.5f, 0.5f },
                { (float)RT_SIZE, 0.0f, 0.5f, 1.0f, 0.5f, 0.5f },
                { 0.0f, (float)RT_SIZE, 0.5f, 1.0f, 0.5f, 0.5f },
                { (float)RT_SIZE, (float)RT_SIZE, 0.5f, 1.0f, 0.5f, 0.5f },
            };
            IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZRHW | D3DFVF_TEX1);
            IDirect3DDevice9_BeginScene(dev);
            IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
            IDirect3DDevice9_EndScene(dev);
        }
        IDirect3DDevice9_SetTexture(dev, 0, NULL);

        if (ReadSurfaceCenter(dev, rt8, sys8, &pixel))
        {
            UINT r = (pixel >> 16) & 0xFFu;
            UINT g = (pixel >> 8) & 0xFFu;
            UINT b = pixel & 0xFFu;
            ok(r >= 215 && r <= 235, "A2R10G10B10 sampled R=%u expected ~224 (pixel=0x%08lx)\n", r, pixel);
            ok(g >= 92 && g <= 108, "A2R10G10B10 sampled G=%u expected ~100 (pixel=0x%08lx)\n", g, pixel);
            ok(b >= 14 && b <= 26, "A2R10G10B10 sampled B=%u expected ~20 (pixel=0x%08lx)\n", b, pixel);
        }
        IDirect3DTexture9_Release(tex);
    }

    hr = IDirect3D9_CheckDeviceFormat(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, D3DFMT_X8R8G8B8,
                                      D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE, D3DFMT_A2R10G10B10);
    ok(hr == D3D_OK, "CheckDeviceFormat(RENDERTARGET, A2R10G10B10) returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDirect3DDevice9_CreateRenderTarget(dev, RT_SIZE, RT_SIZE, D3DFMT_A2R10G10B10,
                                                 D3DMULTISAMPLE_NONE, 0, FALSE, &rt10, NULL);
        ok(hr == D3D_OK, "CreateRenderTarget(A2R10G10B10) failed: %#lx\n", hr);
        hr |= IDirect3DDevice9_CreateOffscreenPlainSurface(dev, RT_SIZE, RT_SIZE, D3DFMT_A2R10G10B10,
                                                           D3DPOOL_SYSTEMMEM, &sys10, NULL);
        ok(hr == D3D_OK, "CreateOffscreenPlainSurface(A2R10G10B10) failed: %#lx\n", hr);
        if (rt10 && sys10)
        {
            IDirect3DDevice9_SetRenderTarget(dev, 0, rt10);
            IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, D3DCOLOR_ARGB(255, 220, 128, 32), 1.0f, 0);
            DrawFullColorQuad(dev, D3DCOLOR_ARGB(255, 220, 128, 32));
            if (ReadSurfaceCenter(dev, rt10, sys10, &pixel))
            {
                UINT a2 = (pixel >> 30) & 3u;
                UINT r10 = (pixel >> 20) & 0x3FFu;
                UINT g10 = (pixel >> 10) & 0x3FFu;
                UINT b10 = pixel & 0x3FFu;
                ok(a2 == 3u, "A2R10G10B10 RT A2=%u expected 3 (raw=0x%08lx)\n", a2, pixel);
                ok(r10 >= 860 && r10 <= 910, "A2R10G10B10 RT R10=%u expected ~883 (raw=0x%08lx)\n", r10, pixel);
                ok(g10 >= 490 && g10 <= 540, "A2R10G10B10 RT G10=%u expected ~513 (raw=0x%08lx)\n", g10, pixel);
                ok(b10 >= 110 && b10 <= 150, "A2R10G10B10 RT B10=%u expected ~128 (raw=0x%08lx)\n", b10, pixel);
            }
            IDirect3DDevice9_SetRenderTarget(dev, 0, rt8);
        }
        if (rt10) IDirect3DSurface9_Release(rt10);
        if (sys10) IDirect3DSurface9_Release(sys10);
    }
}

static void TestAlphaTestPrecision(IDirect3DDevice9 *dev, IDirect3DSurface9 *rt, IDirect3DSurface9 *sys)
{
    static const struct
    {
        D3DCMPFUNC func;
        const char *name;
        BOOL pass_127;
        BOOL pass_128;
        BOOL pass_129;
    } cases[] =
    {
        { D3DCMP_NEVER,        "NEVER",        FALSE, FALSE, FALSE },
        { D3DCMP_LESS,         "LESS",         TRUE,  FALSE, FALSE },
        { D3DCMP_EQUAL,        "EQUAL",        FALSE, TRUE,  FALSE },
        { D3DCMP_LESSEQUAL,    "LESSEQUAL",    TRUE,  TRUE,  FALSE },
        { D3DCMP_GREATER,      "GREATER",      FALSE, FALSE, TRUE  },
        { D3DCMP_NOTEQUAL,     "NOTEQUAL",     TRUE,  FALSE, TRUE  },
        { D3DCMP_GREATEREQUAL, "GREATEREQUAL", FALSE, TRUE,  TRUE  },
        { D3DCMP_ALWAYS,       "ALWAYS",       TRUE,  TRUE,  TRUE  },
    };
    static const BYTE alphas[3] = { 127, 128, 129 };
    IDirect3DPixelShader9 *ps = NULL;
    HRESULT hr;

    IDirect3DDevice9_SetRenderTarget(dev, 0, rt);
    IDirect3DDevice9_SetTexture(dev, 0, NULL);
    IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
    IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    IDirect3DDevice9_SetTextureStageState(dev, 0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);

    hr = IDirect3DDevice9_CreatePixelShader(dev, ConstantPixelShader2, &ps);
    ok(hr == D3D_OK, "CreatePixelShader(ps_2_0) failed: %#lx\n", hr);

    for (UINT mode = 0; mode < 2; ++mode)
    {
        if (mode == 1 && !ps)
            continue;
        for (UINT c = 0; c < ARRAYSIZE(cases); ++c)
        {
            const BOOL expected[3] = { cases[c].pass_127, cases[c].pass_128, cases[c].pass_129 };
            for (UINT a = 0; a < 3; ++a)
            {
                DWORD pixel = 0;
                BOOL passed;

                IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHATESTENABLE, FALSE);
                IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
                IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHATESTENABLE, TRUE);
                IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHAFUNC, cases[c].func);
                IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHAREF, 128);

                if (mode == 0)
                {
                    IDirect3DDevice9_SetPixelShader(dev, NULL);
                    DrawFullColorQuad(dev, D3DCOLOR_ARGB(alphas[a], 255, 255, 255));
                }
                else
                {
                    float col[4] = { 1.0f, 1.0f, 1.0f, alphas[a] / 255.0f };
                    IDirect3DDevice9_SetPixelShader(dev, ps);
                    IDirect3DDevice9_SetPixelShaderConstantF(dev, 0, col, 1);
                    DrawFullColorQuad(dev, 0xFFFFFFFFu);
                }

                if (ReadSurfaceCenter(dev, rt, sys, &pixel))
                {
                    passed = ((pixel & 0x00FFFFFFu) == 0x00FFFFFFu);
                    ok(passed == expected[a], "AlphaTest %s %s ref=128 alpha=%u: passed=%d expected=%d (pixel=0x%08lx)\n",
                       mode ? "PS2" : "FFP", cases[c].name, alphas[a], passed, expected[a], pixel);
                }
            }
        }
    }

    IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHATESTENABLE, FALSE);
    IDirect3DDevice9_SetPixelShader(dev, NULL);
    if (ps) IDirect3DPixelShader9_Release(ps);
}

static void TestConst2Shader(IDirect3D9 *d3d, HWND hwnd, IDirect3DDevice9 *dev, IDirect3DSurface9 *rt, IDirect3DSurface9 *sys)
{
    D3DCAPS9 caps = {};
    IDirect3DVertexShader9 *vs2 = NULL;
    IDirect3DPixelShader9 *ps2 = NULL;
    IDirect3DDevice9 *sw_dev = NULL;
    DWORD pixel = 0;
    HRESULT hr;

    hr = IDirect3DDevice9_CreateVertexShader(dev, DefConstVertexShader2, &vs2);
    ok(hr == D3D_OK, "CreateVertexShader(vs_2_0 def c1) failed: %#lx\n", hr);
    hr |= IDirect3DDevice9_CreatePixelShader(dev, DiffusePixelShader2, &ps2);
    ok(hr == D3D_OK, "CreatePixelShader(ps_2_0 diffuse) failed: %#lx\n", hr);
    if (vs2 && ps2)
    {
        static const POS3_VERTEX quad[4] =
        {
            { -1.0f,  1.0f, 0.5f },
            {  1.0f,  1.0f, 0.5f },
            { -1.0f, -1.0f, 0.5f },
            {  1.0f, -1.0f, 0.5f },
        };
        IDirect3DDevice9_SetRenderTarget(dev, 0, rt);
        IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
        IDirect3DDevice9_SetVertexShader(dev, vs2);
        IDirect3DDevice9_SetPixelShader(dev, ps2);
        IDirect3DDevice9_SetFVF(dev, D3DFVF_XYZ);
        IDirect3DDevice9_BeginScene(dev);
        IDirect3DDevice9_DrawPrimitiveUP(dev, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
        IDirect3DDevice9_EndScene(dev);
        if (ReadSurfaceCenter(dev, rt, sys, &pixel))
        {
            UINT r = (pixel >> 16) & 0xFFu;
            UINT g = (pixel >> 8) & 0xFFu;
            UINT b = pixel & 0xFFu;
            ok(r >= 60 && r <= 68 && g >= 124 && g <= 132 && b >= 187 && b <= 195,
               "vs_2_0 def c1 rendered 0x%08lx, expected ~(64, 128, 191)\n", pixel);
        }
        IDirect3DDevice9_SetVertexShader(dev, NULL);
        IDirect3DDevice9_SetPixelShader(dev, NULL);
    }
    if (ps2) IDirect3DPixelShader9_Release(ps2);
    if (vs2) IDirect3DVertexShader9_Release(vs2);

    IDirect3DDevice9_GetDeviceCaps(dev, &caps);
    if (caps.VertexShaderVersion < D3DVS_VERSION(3, 0))
    {
        skip("VS 3.0 not supported (ver=0x%08lx)\n", caps.VertexShaderVersion);
        return;
    }

    {
        D3DPRESENT_PARAMETERS pp = {};
        IDirect3DSurface9 *sw_rt = NULL;
        IDirect3DSurface9 *sw_sys = NULL;
        IDirect3DVertexShader9 *vs3 = NULL;
        IDirect3DPixelShader9 *sw_ps2 = NULL;

        pp.Windowed = TRUE;
        pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
        pp.BackBufferFormat = D3DFMT_A8R8G8B8;
        pp.BackBufferWidth = RT_SIZE;
        pp.BackBufferHeight = RT_SIZE;
        pp.hDeviceWindow = hwnd;

        hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd,
                                     D3DCREATE_SOFTWARE_VERTEXPROCESSING, &pp, &sw_dev);
        ok(hr == D3D_OK, "CreateDevice(SW_VP) failed: %#lx\n", hr);
        if (SUCCEEDED(hr) && sw_dev)
        {
            hr = IDirect3DDevice9_CreateVertexShader(sw_dev, Const2DefVertexShader3, &vs3);
            ok(hr == D3D_OK, "CreateVertexShader(vs_3_0 def c2048) failed: %#lx\n", hr);
            hr |= IDirect3DDevice9_CreatePixelShader(sw_dev, DiffusePixelShader3, &sw_ps2);
            hr |= IDirect3DDevice9_CreateRenderTarget(sw_dev, RT_SIZE, RT_SIZE, D3DFMT_A8R8G8B8,
                                                      D3DMULTISAMPLE_NONE, 0, FALSE, &sw_rt, NULL);
            hr |= IDirect3DDevice9_CreateOffscreenPlainSurface(sw_dev, RT_SIZE, RT_SIZE, D3DFMT_A8R8G8B8,
                                                               D3DPOOL_SYSTEMMEM, &sw_sys, NULL);
            if (SUCCEEDED(hr) && vs3 && sw_ps2 && sw_rt && sw_sys)
            {
                static const POS3_VERTEX quad[4] =
                {
                    { -1.0f,  1.0f, 0.5f },
                    {  1.0f,  1.0f, 0.5f },
                    { -1.0f, -1.0f, 0.5f },
                    {  1.0f, -1.0f, 0.5f },
                };
                float c0[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
                IDirect3DDevice9_SetRenderTarget(sw_dev, 0, sw_rt);
                IDirect3DDevice9_Clear(sw_dev, 0, NULL, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
                IDirect3DDevice9_SetVertexShaderConstantF(sw_dev, 0, c0, 1);
                IDirect3DDevice9_SetVertexShader(sw_dev, vs3);
                IDirect3DDevice9_SetPixelShader(sw_dev, sw_ps2);
                IDirect3DDevice9_SetFVF(sw_dev, D3DFVF_XYZ);
                IDirect3DDevice9_BeginScene(sw_dev);
                IDirect3DDevice9_DrawPrimitiveUP(sw_dev, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
                IDirect3DDevice9_EndScene(sw_dev);
                if (ReadSurfaceCenter(sw_dev, sw_rt, sw_sys, &pixel))
                {
                    UINT r = (pixel >> 16) & 0xFFu;
                    UINT g = (pixel >> 8) & 0xFFu;
                    UINT b = pixel & 0xFFu;
                    ok(r >= 60 && r <= 68 && g >= 124 && g <= 132 && b >= 187 && b <= 195,
                       "vs_3_0 def c2048 rendered 0x%08lx, expected ~(64, 128, 191)\n", pixel);
                }
            }
            if (sw_sys) IDirect3DSurface9_Release(sw_sys);
            if (sw_rt) IDirect3DSurface9_Release(sw_rt);
            if (sw_ps2) IDirect3DPixelShader9_Release(sw_ps2);
            if (vs3) IDirect3DVertexShader9_Release(vs3);
            IDirect3DDevice9_Release(sw_dev);
        }
    }
}

struct mt_worker_ctx
{
    IDirect3DDevice9 *dev;
    IDirect3DPixelShader9 *ps;
    IDirect3DVertexShader9 *vs;
    UINT id;
    HRESULT failure;
};

static DWORD WINAPI MtWorkerProc(void *param)
{
    struct mt_worker_ctx *ctx = (struct mt_worker_ctx *)param;
    for (UINT i = 0; i < 20; ++i)
    {
        IDirect3DTexture9 *tex = NULL;
        D3DLOCKED_RECT locked;
        float cf[4] = { (float)(i & 7) / 7.0f, 0.25f, 0.5f, 1.0f };
        HRESULT hr;

        hr = IDirect3DDevice9_SetRenderState(ctx->dev, D3DRS_ZENABLE, (i & 1) ? D3DZB_TRUE : D3DZB_FALSE);
        if (FAILED(hr)) { ctx->failure = hr; return 0; }
        hr = IDirect3DDevice9_SetPixelShaderConstantF(ctx->dev, 0, cf, 1);
        if (FAILED(hr)) { ctx->failure = hr; return 0; }
        hr = IDirect3DDevice9_SetVertexShaderConstantF(ctx->dev, 0, cf, 1);
        if (FAILED(hr)) { ctx->failure = hr; return 0; }

        hr = IDirect3DDevice9_CreateTexture(ctx->dev, 16, 16, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &tex, NULL);
        if (FAILED(hr)) { ctx->failure = hr; return 0; }
        hr = IDirect3DTexture9_LockRect(tex, 0, &locked, NULL, 0);
        if (FAILED(hr)) { IDirect3DTexture9_Release(tex); ctx->failure = hr; return 0; }
        memset(locked.pBits, (int)(ctx->id * 31 + i), 16 * 4);
        IDirect3DTexture9_UnlockRect(tex, 0);

        IDirect3DDevice9_SetTexture(ctx->dev, 0, (IDirect3DBaseTexture9 *)tex);
        IDirect3DDevice9_SetPixelShader(ctx->dev, (i & 1) ? ctx->ps : NULL);
        IDirect3DDevice9_SetVertexShader(ctx->dev, NULL);
        IDirect3DDevice9_Clear(ctx->dev, 0, NULL, D3DCLEAR_TARGET, 0xFF112233u, 1.0f, 0);
        IDirect3DDevice9_BeginScene(ctx->dev);
        {
            COLOR_VERTEX tri[3] =
            {
                { 0.0f, 0.0f, 0.5f, 1.0f, 0xFF445566u },
                { 16.0f, 0.0f, 0.5f, 1.0f, 0xFF445566u },
                { 0.0f, 16.0f, 0.5f, 1.0f, 0xFF445566u },
            };
            IDirect3DDevice9_SetFVF(ctx->dev, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
            IDirect3DDevice9_DrawPrimitiveUP(ctx->dev, D3DPT_TRIANGLELIST, 1, tri, sizeof(tri[0]));
        }
        IDirect3DDevice9_EndScene(ctx->dev);
        IDirect3DDevice9_SetTexture(ctx->dev, 0, NULL);
        IDirect3DTexture9_Release(tex);
    }
    return 0;
}

static void TestMultithreadedDevice(IDirect3D9 *d3d, HWND hwnd)
{
    D3DPRESENT_PARAMETERS pp = {};
    IDirect3DDevice9 *dev = NULL;
    IDirect3DSurface9 *rt = NULL;
    IDirect3DSurface9 *sys = NULL;
    IDirect3DPixelShader9 *ps = NULL;
    IDirect3DVertexShader9 *vs = NULL;
    struct mt_worker_ctx workers[4] = {};
    HANDLE threads[4] = {};
    DWORD wait_res;
    DWORD pixel = 0;
    HRESULT hr;

    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_A8R8G8B8;
    pp.BackBufferWidth = RT_SIZE;
    pp.BackBufferHeight = RT_SIZE;
    pp.hDeviceWindow = hwnd;

    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd,
                                 D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_MULTITHREADED, &pp, &dev);
    ok(hr == D3D_OK, "CreateDevice(MULTITHREADED) failed: %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IDirect3DDevice9_CreateRenderTarget(dev, RT_SIZE, RT_SIZE, D3DFMT_A8R8G8B8,
                                             D3DMULTISAMPLE_NONE, 0, FALSE, &rt, NULL);
    ok(hr == D3D_OK, "CreateRenderTarget failed: %#lx\n", hr);
    hr |= IDirect3DDevice9_CreateOffscreenPlainSurface(dev, RT_SIZE, RT_SIZE, D3DFMT_A8R8G8B8,
                                                       D3DPOOL_SYSTEMMEM, &sys, NULL);
    ok(hr == D3D_OK, "CreateOffscreenPlainSurface failed: %#lx\n", hr);
    hr |= IDirect3DDevice9_CreatePixelShader(dev, ConstantPixelShader2, &ps);
    hr |= IDirect3DDevice9_CreateVertexShader(dev, SimpleVertexShader2, &vs);
    if (rt && sys)
    {
        IDirect3DDevice9_SetRenderTarget(dev, 0, rt);
        for (UINT i = 0; i < 4; ++i)
        {
            workers[i].dev = dev;
            workers[i].ps = ps;
            workers[i].vs = vs;
            workers[i].id = i + 1;
            threads[i] = CreateThread(NULL, 0, MtWorkerProc, &workers[i], 0, NULL);
            ok(threads[i] != NULL, "CreateThread %u failed\n", i);
        }
        wait_res = WaitForMultipleObjects(4, threads, TRUE, 15000);
        ok(wait_res == WAIT_OBJECT_0, "multithreaded workers wait returned %lu\n", wait_res);
        for (UINT i = 0; i < 4; ++i)
        {
            ok(workers[i].failure == S_OK, "worker %u failed: %#lx\n", i, workers[i].failure);
            if (threads[i]) CloseHandle(threads[i]);
        }

        IDirect3DDevice9_SetRenderState(dev, D3DRS_ALPHATESTENABLE, FALSE);
        IDirect3DDevice9_SetRenderState(dev, D3DRS_ZENABLE, D3DZB_FALSE);
        IDirect3DDevice9_SetPixelShader(dev, NULL);
        IDirect3DDevice9_SetVertexShader(dev, NULL);
        IDirect3DDevice9_SetTexture(dev, 0, NULL);
        IDirect3DDevice9_Clear(dev, 0, NULL, D3DCLEAR_TARGET, 0xFF000000u, 1.0f, 0);
        DrawFullColorQuad(dev, 0xFF22AA44u);
        if (ReadSurfaceCenter(dev, rt, sys, &pixel))
            ok((pixel & 0x00FFFFFFu) == 0x0022AA44u, "post-MT readback pixel=0x%08lx expected 0x0022AA44\n", pixel);
    }

    if (vs) IDirect3DVertexShader9_Release(vs);
    if (ps) IDirect3DPixelShader9_Release(ps);
    if (sys) IDirect3DSurface9_Release(sys);
    if (rt) IDirect3DSurface9_Release(rt);
    IDirect3DDevice9_Release(dev);
}

START_TEST(hardening)
{
    IDirect3D9 *d3d;
    IDirect3DDevice9 *dev = NULL;
    IDirect3DSurface9 *rt = NULL;
    IDirect3DSurface9 *sys = NULL;
    D3DPRESENT_PARAMETERS pp = {};
    HWND hwnd;
    HRESULT hr;

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;

    hwnd = CreateWindowW(L"static", L"d3d9_hardening", WS_OVERLAPPEDWINDOW, 0, 0, 128, 128, NULL, NULL, NULL, NULL);
    ok(hwnd != NULL, "CreateWindowW failed\n");

    pp.Windowed = TRUE;
    pp.SwapEffect = D3DSWAPEFFECT_DISCARD;
    pp.BackBufferFormat = D3DFMT_A8R8G8B8;
    pp.BackBufferWidth = RT_SIZE;
    pp.BackBufferHeight = RT_SIZE;
    pp.hDeviceWindow = hwnd;

    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hwnd,
                                 D3DCREATE_HARDWARE_VERTEXPROCESSING, &pp, &dev);
    ok(hr == D3D_OK, "CreateDevice failed: %#lx\n", hr);
    if (SUCCEEDED(hr) && dev)
    {
        hr = IDirect3DDevice9_CreateRenderTarget(dev, RT_SIZE, RT_SIZE, D3DFMT_A8R8G8B8,
                                                 D3DMULTISAMPLE_NONE, 0, FALSE, &rt, NULL);
        ok(hr == D3D_OK, "CreateRenderTarget failed: %#lx\n", hr);
        hr |= IDirect3DDevice9_CreateOffscreenPlainSurface(dev, RT_SIZE, RT_SIZE, D3DFMT_A8R8G8B8,
                                                           D3DPOOL_SYSTEMMEM, &sys, NULL);
        ok(hr == D3D_OK, "CreateOffscreenPlainSurface failed: %#lx\n", hr);

        if (rt && sys)
        {
            TestA2R10G10B10(d3d, dev, rt, sys);
            TestAlphaTestPrecision(dev, rt, sys);
            TestConst2Shader(d3d, hwnd, dev, rt, sys);
        }

        if (sys) IDirect3DSurface9_Release(sys);
        if (rt) IDirect3DSurface9_Release(rt);
        IDirect3DDevice9_Release(dev);
    }

    TestMultithreadedDevice(d3d, hwnd);

    DestroyWindow(hwnd);
    IDirect3D9_Release(d3d);
}
