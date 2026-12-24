/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The alpha test finds every 8 bit alpha equal to the same reference value
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define WIDTH 256
#define GRADIENT 2048

static IDirect3DDevice9 *device;
static IDirect3DSurface9 *target, *memory;

static UINT draw(UINT width, DWORD left, DWORD right, UINT *which)
{
    struct { float x, y, z, rhw; DWORD color; float u, v; } quad[4];
    D3DLOCKED_RECT locked;
    UINT i, count = 0;
    HRESULT hr;

    *which = ~0u;
    IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0, 1.0f, 0);
    IDirect3DDevice9_BeginScene(device);
    for (i = 0; i < 4; i++)
    {
        quad[i].x = (i & 1) * (float)width - 0.5f;
        quad[i].y = (i >> 1) * 4.0f - 0.5f;
        quad[i].z = 0.5f;
        quad[i].rhw = 1.0f;
        quad[i].color = (i & 1) ? right : left;
        quad[i].u = (float)(i & 1);
        quad[i].v = (float)(i >> 1);
    }
    hr = IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, quad, sizeof(quad[0]));
    ok(hr == D3D_OK, "draw: %#lx\n", hr);
    IDirect3DDevice9_EndScene(device);
    IDirect3DDevice9_GetRenderTargetData(device, target, memory);
    hr = IDirect3DSurface9_LockRect(memory, &locked, NULL, D3DLOCK_READONLY);
    ok(hr == D3D_OK, "lock: %#lx\n", hr);
    if (FAILED(hr))
        return 0;
    for (i = 0; i < width; i++)
    {
        if (((DWORD *)locked.pBits)[i] & 0xffffff)
        {
            count++;
            *which = i;
        }
    }
    IDirect3DSurface9_UnlockRect(memory);
    return count;
}

static void references(void)
{
    static const struct { D3DCMPFUNC func; BOOL passes; } funcs[] =
    {
        { D3DCMP_EQUAL, TRUE }, { D3DCMP_LESSEQUAL, TRUE }, { D3DCMP_GREATEREQUAL, TRUE },
        { D3DCMP_NOTEQUAL, FALSE }, { D3DCMP_LESS, FALSE }, { D3DCMP_GREATER, FALSE },
    };
    UINT ref, i, count, which;

    for (ref = 0; ref < 256; ref++)
    {
        IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHAREF, ref);
        IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHAFUNC, D3DCMP_EQUAL);
        IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
        count = draw(WIDTH, ~0u, ~0u, &which);
        ok(count == 1 && which == ref, "texture, reference %u: %u pixels pass, one is %u\n", ref, count, which);
        IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAARG1, D3DTA_DIFFUSE);
        for (i = 0; i < ARRAYSIZE(funcs); i++)
        {
            IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHAFUNC, funcs[i].func);
            count = draw(16, ref << 24 | 0xffffff, ref << 24 | 0xffffff, &which);
            ok(count == (funcs[i].passes ? 16 : 0), "vertex colour, function %u, reference %u: %u pixels pass\n",
               funcs[i].func, ref, count);
        }
    }

    IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHAFUNC, D3DCMP_EQUAL);
    for (ref = 51; ref < 255; ref += 51)
    {
        IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHAREF, ref);
        count = draw(GRADIENT, 0x00ffffff, 0xffffffff, &which);
        ok(count == 0, "gradient, reference %u: %u pixels pass, one is %u\n", ref, count, which);
    }
}

START_TEST(alpha_reference)
{
    D3DPRESENT_PARAMETERS parameters = { 0 };
    IDirect3DTexture9 *texture = NULL;
    D3DLOCKED_RECT locked;
    IDirect3D9 *d3d;
    HWND window;
    HRESULT hr;
    UINT i;

    window = CreateWindowA("static", "", WS_POPUP, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.hDeviceWindow = window;
    hr = d3d ? IDirect3D9_CreateDevice(d3d, 0, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING, &parameters, &device)
             : E_FAIL;
    if (FAILED(hr))
    {
        skip("no device: %#lx\n", hr);
        return;
    }
    IDirect3DDevice9_CreateRenderTarget(device, GRADIENT, 4, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &target, NULL);
    IDirect3DDevice9_CreateOffscreenPlainSurface(device, GRADIENT, 4, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &memory, NULL);
    hr = IDirect3DDevice9_CreateTexture(device, WIDTH, 1, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, NULL);
    ok(hr == D3D_OK && target && memory, "resources: %#lx, %p, %p\n", hr, target, memory);
    if (texture && target && memory)
    {
        IDirect3DTexture9_LockRect(texture, 0, &locked, NULL, 0);
        for (i = 0; i < WIDTH; i++)
            ((DWORD *)locked.pBits)[i] = i << 24 | 0xffffff;
        IDirect3DTexture9_UnlockRect(texture, 0);
        IDirect3DDevice9_SetRenderTarget(device, 0, target);
        IDirect3DDevice9_SetTexture(device, 0, (IDirect3DBaseTexture9 *)texture);
        IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1);
        IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
        IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);
        IDirect3DDevice9_SetRenderState(device, D3DRS_ALPHATESTENABLE, TRUE);
        IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
        IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_DIFFUSE);
        IDirect3DDevice9_SetTextureStageState(device, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
        references();
        IDirect3DDevice9_SetTexture(device, 0, NULL);
    }
    if (texture)
        IDirect3DTexture9_Release(texture);
    if (memory)
        IDirect3DSurface9_Release(memory);
    if (target)
        IDirect3DSurface9_Release(target);
    IDirect3DDevice9_Release(device);
    IDirect3D9_Release(d3d);
    DestroyWindow(window);
}
