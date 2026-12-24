/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the Direct3D 7 device of a DirectDraw 7 object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wine/test.h>
#include <ddraw.h>
#include <d3d.h>
#include <float.h>

#define SIDE 64

static HRESULT CALLBACK count_devices(LPSTR description, LPSTR name, LPD3DDEVICEDESC7 desc, LPVOID context)
{
    if (IsEqualGUID(&desc->deviceGUID, &IID_IDirect3DHALDevice))
    {
        ++*(int *)context;
        ok(desc->dpcTriCaps.dwTextureCaps & D3DPTEXTURECAPS_ALPHA, "No texture alpha, caps %#lx\n",
           desc->dpcTriCaps.dwTextureCaps);
        ok(desc->dwMaxTextureWidth >= 256, "Got maximum texture width %lu\n", desc->dwMaxTextureWidth);
    }
    return D3DENUMRET_OK;
}

static DWORD pixel_at(IDirectDrawSurface7 *surface, UINT x, UINT y)
{
    DDSURFACEDESC2 desc = { sizeof(desc) };
    DWORD color;
    HRESULT hr;

    hr = IDirectDrawSurface7_Lock(surface, NULL, &desc, DDLOCK_WAIT | DDLOCK_READONLY, NULL);
    ok(hr == DD_OK, "Lock returned %#lx\n", hr);
    if (FAILED(hr))
        return 0xdeadbeef;
    color = ((DWORD *)((BYTE *)desc.lpSurface + y * desc.lPitch))[x] & 0xffffff;
    IDirectDrawSurface7_Unlock(surface, NULL);
    return color;
}

static void set_format(DDPIXELFORMAT *format, DWORD bits, DWORD r, DWORD g, DWORD b, DWORD a)
{
    format->dwSize = sizeof(*format);
    format->dwFlags = DDPF_RGB | (a ? DDPF_ALPHAPIXELS : 0);
    format->dwRGBBitCount = bits;
    format->dwRBitMask = r;
    format->dwGBitMask = g;
    format->dwBBitMask = b;
    format->dwRGBAlphaBitMask = a;
}

static void draw_test(IDirectDraw7 *ddraw, IDirect3D7 *d3d)
{
    D3DTLVERTEX quad[4];
    IDirectDrawSurface7 *target, *texture;
    IDirect3DDevice7 *device;
    DDSURFACEDESC2 desc;
    DDBLTFX fx = { sizeof(fx) };
    DWORD color;
    HRESULT hr;
    UINT i;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY;
    desc.dwWidth = desc.dwHeight = SIDE;
    set_format(&desc.ddpfPixelFormat, 32, 0xff0000, 0xff00, 0xff, 0);
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &target, NULL);
    ok(hr == DD_OK, "CreateSurface returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IDirect3D7_CreateDevice(d3d, &IID_IDirect3DHALDevice, target, &device);
    ok(hr == D3D_OK, "CreateDevice returned %#lx\n", hr);
    if (FAILED(hr))
    {
        IDirectDrawSurface7_Release(target);
        return;
    }

    hr = IDirect3DDevice7_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xff102030, 1.0f, 0);
    ok(hr == D3D_OK, "Clear returned %#lx\n", hr);
    color = pixel_at(target, 5, 5);
    ok(color == 0x102030, "Got %#lx after Clear\n", color);

    fx.dwFillColor = 0x0000ff;
    hr = IDirectDrawSurface7_Blt(target, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
    ok(hr == DD_OK, "Blt returned %#lx\n", hr);

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE;
    desc.ddsCaps.dwCaps2 = DDSCAPS2_TEXTUREMANAGE;
    desc.dwWidth = desc.dwHeight = 8;
    set_format(&desc.ddpfPixelFormat, 16, 0xf00, 0xf0, 0xf, 0xf000);
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &texture, NULL);
    ok(hr == DD_OK, "CreateSurface returned %#lx\n", hr);
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface7_Lock(texture, NULL, &desc, DDLOCK_WAIT, NULL);
    ok(hr == DD_OK, "Lock returned %#lx\n", hr);
    for (i = 0; i < 64; ++i)
        ((WORD *)((BYTE *)desc.lpSurface + (i / 8) * desc.lPitch))[i % 8] = (i % 8) < 4 ? 0xff00 : 0x0f00;
    IDirectDrawSurface7_Unlock(texture, NULL);

    memset(quad, 0, sizeof(quad));
    for (i = 0; i < 4; ++i)
    {
        quad[i].sx = (i & 2) ? 48.0f : 16.0f;
        quad[i].sy = (i & 1) ? 48.0f : 16.0f;
        quad[i].rhw = 1.0f;
        quad[i].color = 0xffffffff;
        quad[i].tu = (i & 2) ? 1.0f : 0.0f;
        quad[i].tv = (i & 1) ? 1.0f : 0.0f;
    }
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_LIGHTING, FALSE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHABLENDENABLE, TRUE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
    hr = IDirect3DDevice7_SetTexture(device, 0, texture);
    ok(hr == D3D_OK, "SetTexture returned %#lx\n", hr);
    hr = IDirect3DDevice7_BeginScene(device);
    ok(hr == D3D_OK, "BeginScene returned %#lx\n", hr);
    hr = IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_TLVERTEX, quad, 4, 0);
    ok(hr == D3D_OK, "DrawPrimitive returned %#lx\n", hr);
    hr = IDirect3DDevice7_EndScene(device);
    ok(hr == D3D_OK, "EndScene returned %#lx\n", hr);

    color = pixel_at(target, 24, 32);
    ok(color == 0xff0000, "Got %#lx under the opaque texels\n", color);
    color = pixel_at(target, 40, 32);
    ok(color == 0x0000ff, "Got %#lx under the transparent texels\n", color);
    color = pixel_at(target, 4, 4);
    ok(color == 0x0000ff, "Got %#lx outside the quad\n", color);

    ok(IDirect3DDevice7_Release(device) == 0, "The device has references left\n");
    ok(IDirectDrawSurface7_Release(texture) == 0, "The texture has references left\n");
    ok(IDirectDrawSurface7_Release(target) == 0, "The target has references left\n");
}

static IDirectDrawSurface7 *create_surface(IDirectDraw7 *ddraw, DWORD caps, DWORD caps2, UINT width, UINT height,
                                          UINT levels, DWORD fourcc)
{
    IDirectDrawSurface7 *surface = NULL;
    DDSURFACEDESC2 desc;
    HRESULT hr;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.ddsCaps.dwCaps = caps;
    desc.ddsCaps.dwCaps2 = caps2;
    desc.dwWidth = width;
    desc.dwHeight = height;
    if (levels)
    {
        desc.dwFlags |= DDSD_MIPMAPCOUNT;
        desc.ddsCaps.dwCaps |= DDSCAPS_COMPLEX | DDSCAPS_MIPMAP;
        desc.dwMipMapCount = levels;
    }
    if (fourcc)
    {
        desc.ddpfPixelFormat.dwSize = sizeof(desc.ddpfPixelFormat);
        desc.ddpfPixelFormat.dwFlags = DDPF_FOURCC;
        desc.ddpfPixelFormat.dwFourCC = fourcc;
    }
    else
        set_format(&desc.ddpfPixelFormat, 32, 0xff0000, 0xff00, 0xff, 0xff000000);
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &surface, NULL);
    ok(hr == DD_OK, "CreateSurface returned %#lx\n", hr);
    return surface;
}

static void fill(IDirectDrawSurface7 *surface, DWORD color)
{
    DDBLTFX fx = { sizeof(fx) };
    HRESULT hr;

    fx.dwFillColor = color;
    hr = IDirectDrawSurface7_Blt(surface, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
    ok(hr == DD_OK, "Blt returned %#lx\n", hr);
}

static IDirectDrawSurface7 *next_level(IDirectDrawSurface7 *surface)
{
    DDSCAPS2 caps = { DDSCAPS_TEXTURE | DDSCAPS_MIPMAP };
    IDirectDrawSurface7 *next = NULL;
    HRESULT hr;

    hr = IDirectDrawSurface7_GetAttachedSurface(surface, &caps, &next);
    ok(hr == DD_OK, "GetAttachedSurface returned %#lx\n", hr);
    if (next)
        IDirectDrawSurface7_Release(next);
    return next;
}

static void retired_state_test(IDirect3DDevice7 *device)
{
    static const D3DRENDERSTATETYPE states[] = { D3DRENDERSTATE_TEXTUREHANDLE, D3DRENDERSTATE_TEXTUREMAPBLEND };
    DWORD value;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAY_SIZE(states); ++i)
    {
        value = 0xdeadbeef;
        hr = IDirect3DDevice7_GetRenderState(device, states[i], &value);
        ok(hr == DDERR_INVALIDPARAMS, "State %u: GetRenderState returned %#lx\n", states[i], hr);
        ok(value == 0xdeadbeef, "State %u: got %#lx\n", states[i], value);
        hr = IDirect3DDevice7_SetRenderState(device, states[i], 1);
        ok(hr == DDERR_INVALIDPARAMS, "State %u: SetRenderState returned %#lx\n", states[i], hr);
    }
}

static void state_block_test(IDirect3DDevice7 *device)
{
    static const D3DSTATEBLOCKTYPE types[] = { D3DSBT_ALL, D3DSBT_PIXELSTATE, D3DSBT_VERTEXSTATE };
    static const struct { D3DRENDERSTATETYPE state; BOOL kept[3]; } tests[] =
    {
        { D3DRENDERSTATE_ZENABLE, { TRUE, TRUE, FALSE } },
        { D3DRENDERSTATE_ALPHABLENDENABLE, { TRUE, TRUE, FALSE } },
        { D3DRENDERSTATE_CULLMODE, { TRUE, FALSE, TRUE } },
        { D3DRENDERSTATE_LIGHTING, { TRUE, FALSE, TRUE } },
        { D3DRENDERSTATE_AMBIENT, { TRUE, FALSE, TRUE } },
    };
    DWORD block, old, value;
    HRESULT hr;
    UINT i, j;

    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        IDirect3DDevice7_GetRenderState(device, tests[i].state, &old);
        for (j = 0; j < ARRAY_SIZE(types); ++j)
        {
            IDirect3DDevice7_SetRenderState(device, tests[i].state, 1);
            hr = IDirect3DDevice7_CreateStateBlock(device, types[j], &block);
            ok(hr == D3D_OK, "CreateStateBlock returned %#lx\n", hr);
            IDirect3DDevice7_SetRenderState(device, tests[i].state, 0);
            hr = IDirect3DDevice7_ApplyStateBlock(device, block);
            ok(hr == D3D_OK, "ApplyStateBlock returned %#lx\n", hr);
            IDirect3DDevice7_GetRenderState(device, tests[i].state, &value);
            ok(value == tests[i].kept[j], "State %u, block type %u: got %#lx\n", tests[i].state, types[j], value);
            IDirect3DDevice7_DeleteStateBlock(device, block);
        }
        IDirect3DDevice7_SetRenderState(device, tests[i].state, old);
    }
}

static void plain_surface_as_texture_test(IDirectDraw7 *ddraw, IDirect3DDevice7 *device)
{
    IDirectDrawSurface7 *plain, *bound = (IDirectDrawSurface7 *)0xdeadbeef;
    HRESULT hr;

    plain = create_surface(ddraw, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY, 0, 8, 8, 0, 0);
    if (!plain)
        return;
    hr = IDirect3DDevice7_SetTexture(device, 0, plain);
    ok(hr == D3D_OK, "SetTexture returned %#lx\n", hr);
    hr = IDirect3DDevice7_GetTexture(device, 0, &bound);
    ok(hr == D3D_OK, "GetTexture returned %#lx\n", hr);
    ok(!bound, "Got texture %p\n", bound);
    IDirect3DDevice7_SetTexture(device, 0, NULL);
    ok(IDirectDrawSurface7_Release(plain) == 0, "The surface has references left\n");
}

static void load_test(IDirectDraw7 *ddraw, IDirect3DDevice7 *device)
{
    static const DWORD colors[] = { 0xffff0000, 0xff00ff00, 0xff0000ff };
    static const struct { RECT rect; POINT point; HRESULT expected; } tests[] =
    {
        { { 0, 0, 16, 16 }, { 0, 0 }, D3D_OK },
        { { 0, 0, 8, 8 }, { 8, 8 }, D3D_OK },
        { { 0, 0, 0, 0 }, { 0, 0 }, DDERR_INVALIDPARAMS },
        { { 8, 0, 4, 8 }, { 0, 0 }, DDERR_INVALIDPARAMS },
        { { 0, 0, 17, 16 }, { 0, 0 }, DDERR_INVALIDPARAMS },
        { { 0, 0, 16, 16 }, { 1, 0 }, DDERR_INVALIDPARAMS },
    };
    IDirectDrawSurface7 *source, *same, *smaller, *large, *single, *level;
    HRESULT hr;
    UINT i;

    source = create_surface(ddraw, DDSCAPS_TEXTURE | DDSCAPS_SYSTEMMEMORY, 0, 16, 16, 3, 0);
    same = create_surface(ddraw, DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY, 0, 16, 16, 3, 0);
    smaller = create_surface(ddraw, DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY, 0, 8, 8, 2, 0);
    large = create_surface(ddraw, DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY, 0, 32, 32, 1, 0);
    single = create_surface(ddraw, DDSCAPS_TEXTURE | DDSCAPS_SYSTEMMEMORY, 0, 16, 16, 1, 0);
    if (!source || !same || !smaller || !large || !single)
        return;
    for (i = 0, level = source; i < ARRAY_SIZE(colors) && level; ++i)
    {
        fill(level, colors[i]);
        if (i + 1 < ARRAY_SIZE(colors))
            level = next_level(level);
    }

    hr = IDirect3DDevice7_Load(device, same, NULL, source, NULL, 0);
    ok(hr == D3D_OK, "Load returned %#lx\n", hr);
    ok(pixel_at(same, 3, 3) == 0xff0000, "Got %#lx in the first level\n", pixel_at(same, 3, 3));
    level = next_level(same);
    ok(level && pixel_at(level, 3, 3) == 0x00ff00, "The second level was not loaded\n");

    hr = IDirect3DDevice7_Load(device, smaller, NULL, source, NULL, 0);
    ok(hr == D3D_OK, "Load returned %#lx\n", hr);
    ok(pixel_at(smaller, 3, 3) == 0x00ff00, "Got %#lx in the smaller texture\n", pixel_at(smaller, 3, 3));

    hr = IDirect3DDevice7_Load(device, large, NULL, source, NULL, 0);
    ok(hr == DDERR_INVALIDPARAMS, "Load into a larger texture returned %#lx\n", hr);
    hr = IDirect3DDevice7_Load(device, same, NULL, single, NULL, 0);
    ok(hr == DDERR_INVALIDPARAMS, "Load with missing levels returned %#lx\n", hr);

    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        RECT rect = tests[i].rect;
        POINT point = tests[i].point;

        hr = IDirect3DDevice7_Load(device, same, &point, source, &rect, 0);
        ok(hr == tests[i].expected, "Test %u: Load returned %#lx\n", i, hr);
    }
    IDirectDrawSurface7_Release(source);
    IDirectDrawSurface7_Release(same);
    IDirectDrawSurface7_Release(smaller);
    IDirectDrawSurface7_Release(large);
    IDirectDrawSurface7_Release(single);
}

static void compressed_write_test(IDirectDraw7 *ddraw)
{
    static const DWORD formats[] =
    {
        MAKEFOURCC('D', 'X', 'T', '1'), MAKEFOURCC('D', 'X', 'T', '3'), MAKEFOURCC('D', 'X', 'T', '5'),
    };
    IDirectDrawSurface7 *plain, *packed, *result;
    RECT half = { 0, 0, 8, 16 };
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAY_SIZE(formats); ++i)
    {
        plain = create_surface(ddraw, DDSCAPS_TEXTURE | DDSCAPS_SYSTEMMEMORY, 0, 16, 16, 0, 0);
        packed = create_surface(ddraw, DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY, 0, 16, 16, 0, formats[i]);
        result = create_surface(ddraw, DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY, 0, 16, 16, 0, 0);
        if (!plain || !packed || !result)
            return;
        fill(plain, 0xffff0000);
        hr = IDirectDrawSurface7_Blt(packed, NULL, plain, NULL, DDBLT_WAIT, NULL);
        ok(hr == DD_OK, "Format %u: Blt returned %#lx\n", i, hr);
        fill(plain, 0xff0000ff);
        hr = IDirectDrawSurface7_Blt(packed, &half, plain, &half, DDBLT_WAIT, NULL);
        ok(hr == DD_OK, "Format %u: Blt returned %#lx\n", i, hr);
        hr = IDirectDrawSurface7_Blt(result, NULL, packed, NULL, DDBLT_WAIT, NULL);
        ok(hr == DD_OK, "Format %u: Blt returned %#lx\n", i, hr);
        ok(pixel_at(result, 4, 8) == 0x0000ff, "Format %u: got %#lx on the left\n", i, pixel_at(result, 4, 8));
        ok(pixel_at(result, 12, 8) == 0xff0000, "Format %u: got %#lx on the right\n", i, pixel_at(result, 12, 8));
        IDirectDrawSurface7_Release(plain);
        IDirectDrawSurface7_Release(packed);
        IDirectDrawSurface7_Release(result);
    }
}

static void draw_quad(IDirect3DDevice7 *device, IDirectDrawSurface7 *target, IDirectDrawSurface7 *texture, DWORD color)
{
    D3DTLVERTEX quad[4];
    D3DVIEWPORT7 viewport = { 0, 0, SIDE, SIDE, 0.0f, 1.0f };
    HRESULT hr;
    UINT i;

    memset(quad, 0, sizeof(quad));
    for (i = 0; i < 4; ++i)
    {
        quad[i].sx = (i & 1) ? SIDE : 0.0f;
        quad[i].sy = (i & 2) ? SIDE : 0.0f;
        quad[i].sz = 0.5f;
        quad[i].rhw = 1.0f;
        quad[i].color = color;
        quad[i].tu = (i & 1) ? 1.0f : 0.0f;
        quad[i].tv = (i & 2) ? 1.0f : 0.0f;
    }
    hr = IDirect3DDevice7_SetTexture(device, 0, NULL);
    ok(hr == D3D_OK, "SetTexture returned %#lx\n", hr);
    hr = IDirect3DDevice7_SetRenderTarget(device, target, 0);
    ok(hr == D3D_OK, "SetRenderTarget returned %#lx\n", hr);
    hr = IDirect3DDevice7_SetViewport(device, (D3DVIEWPORT7 *)&viewport);
    ok(hr == D3D_OK, "SetViewport returned %#lx\n", hr);
    hr = IDirect3DDevice7_SetTexture(device, 0, texture);
    ok(hr == D3D_OK, "SetTexture returned %#lx\n", hr);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLOROP, texture ? D3DTOP_SELECTARG1 : D3DTOP_SELECTARG2);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_LIGHTING, FALSE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, D3DZB_FALSE);
    hr = IDirect3DDevice7_BeginScene(device);
    ok(hr == D3D_OK, "BeginScene returned %#lx\n", hr);
    hr = IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_TLVERTEX, quad, 4, 0);
    ok(hr == D3D_OK, "DrawPrimitive returned %#lx\n", hr);
    hr = IDirect3DDevice7_EndScene(device);
    ok(hr == D3D_OK, "EndScene returned %#lx\n", hr);
}

static void render_to_texture_test(IDirectDraw7 *ddraw, IDirect3DDevice7 *device, IDirectDrawSurface7 *target)
{
    static const DWORD colors[] = { 0xffff0000, 0xff00ff00, 0xff0000ff, 0xffff0000 };
    IDirectDrawSurface7 *texture;
    DWORD color;
    UINT i;

    texture = create_surface(ddraw, DDSCAPS_TEXTURE | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY, 0, SIDE, SIDE, 0, 0);
    if (!texture)
        return;
    for (i = 0; i < ARRAYSIZE(colors); ++i)
    {
        draw_quad(device, texture, NULL, colors[i]);
        draw_quad(device, target, texture, 0xffffffff);
        color = pixel_at(target, SIDE / 2, SIDE / 2);
        ok((color & 0xffffff) == (colors[i] & 0xffffff), "Picture %u: drew %#lx, expected %#lx\n", i, color, colors[i]);
        if (i == 1)
        {
            color = pixel_at(texture, SIDE / 2, SIDE / 2);
            ok((color & 0xffffff) == (colors[i] & 0xffffff), "Picture %u: the texture has %#lx\n", i, color);
        }
        if (i == 2)
        {
            fill(texture, 0xffffff00);
            draw_quad(device, target, texture, 0xffffffff);
            color = pixel_at(target, SIDE / 2, SIDE / 2);
            ok((color & 0xffffff) == 0xffff00, "After a fill: drew %#lx\n", color);
        }
    }
    IDirect3DDevice7_SetTexture(device, 0, NULL);
    ok(IDirectDrawSurface7_Release(texture) == 0, "The texture has references left\n");
}

static BOOL near_float(float a, float b)
{
    float size = a < 0.0f ? -a : a, distance = a < b ? b - a : a - b;

    return distance <= (size > 1.0f ? size : 1.0f) * 1.0e-6f;
}

static void zero_w_test(IDirect3D7 *d3d, IDirect3DDevice7 *device)
{
    static const float in[][3] =
    {
        { 1.0f, 2.0f, 3.0f }, { -1.0f, -2.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 0.5f, 0.25f, -1.0f }, { 0.0f, 0.0f, 1.0f },
    };
    static const float zero[][4] =
    {
        { 67108864.0f, -134217664.0f, 6291456.0f, 2097152.0f },
        { -67108864.0f, 134217792.0f, 0.0f, 2097152.0f },
        { 0.0f, 64.0f, 0.0f, 2097152.0f },
        { 33554432.0f, -16777152.0f, -2097152.0f, 2097152.0f },
        { 0.0f, 64.0f, 2097152.0f, 2097152.0f },
    };
    static const float depth[][4] =
    {
        { 128.0f / 3.0f, 32.0f / 3.0f, 1.0f, 1.0f / 3.0f },
        { -67108864.0f, 134217792.0f, 0.0f, 2097152.0f },
        { 0.0f, 64.0f, 0.0f, 2097152.0f },
        { 16.0f, 40.0f, 1.0f, -1.0f },
        { 32.0f, 32.0f, 1.0f, 1.0f },
    };
    static const D3DVIEWPORT7 viewport = { 0, 0, 64, 64, 0.0f, 1.0f };
    static const float ranges[][3] =
    {
        { 0.0f, 0.0f, 0.0f }, { 1.0f, 0.0f, 1.0f }, { 1.0f, 1.0f, 0.999f }, { 0.5f, 0.5f, 0.499f },
        { 0.5f, 0.4f, 0.5f }, { 0.5f, 0.5005f, 0.4995f }, { 0.499f, 0.499f, 0.499f }, { 0.0f, 0.0005f, 0.0f },
    };
    D3DVIEWPORT7 flat = { 8, 4, 32, 16, 0.0f, 0.0f }, kept;
    static const D3DVIEWPORT7 large = { 0, 0, 65, 64, 0.0f, 1.0f };
    IDirect3DVertexBuffer7 *source, *result;
    D3DVERTEXBUFFERDESC desc = { sizeof(desc) };
    D3DMATRIX projection;
    const float (*expected)[4];
    float *data;
    UINT pass, i, j;
    HRESULT hr;

    hr = IDirect3DDevice7_SetViewport(device, (D3DVIEWPORT7 *)&large);
    ok(hr == E_INVALIDARG, "A viewport larger than the target returned %#lx\n", hr);
    hr = IDirect3DDevice7_SetViewport(device, (D3DVIEWPORT7 *)&viewport);
    ok(hr == D3D_OK, "SetViewport returned %#lx\n", hr);
    desc.dwCaps = D3DVBCAPS_SYSTEMMEMORY;
    desc.dwNumVertices = ARRAYSIZE(in);
    desc.dwFVF = D3DFVF_XYZ;
    hr = IDirect3D7_CreateVertexBuffer(d3d, &desc, &source, 0);
    ok(hr == D3D_OK, "CreateVertexBuffer returned %#lx\n", hr);
    desc.dwFVF = D3DFVF_XYZRHW;
    hr = IDirect3D7_CreateVertexBuffer(d3d, &desc, &result, 0);
    ok(hr == D3D_OK, "CreateVertexBuffer returned %#lx\n", hr);
    hr = IDirect3DVertexBuffer7_Lock(source, 0, (void **)&data, NULL);
    ok(hr == D3D_OK, "Lock returned %#lx\n", hr);
    memcpy(data, in, sizeof(in));
    IDirect3DVertexBuffer7_Unlock(source);

    for (pass = 0; pass < 2; ++pass)
    {
        memset(&projection, 0, sizeof(projection));
        projection._11 = projection._22 = projection._33 = 1.0f;
        projection._34 = pass ? 1.0f : 0.0f;
        expected = pass ? depth : zero;
        hr = IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_PROJECTION, &projection);
        ok(hr == D3D_OK, "SetTransform returned %#lx\n", hr);
        hr = IDirect3DVertexBuffer7_ProcessVertices(result, D3DVOP_TRANSFORM, 0, ARRAYSIZE(in), source, 0, device, 0);
        ok(hr == D3D_OK, "ProcessVertices returned %#lx\n", hr);
        hr = IDirect3DVertexBuffer7_Lock(result, DDLOCK_READONLY, (void **)&data, NULL);
        ok(hr == D3D_OK, "Lock returned %#lx\n", hr);
        for (i = 0; i < ARRAYSIZE(in); ++i)
            for (j = 0; j < 4; ++j)
                ok(near_float(data[i * 4 + j], expected[i][j]), "Pass %u vertex %u value %u: %.8e, expected %.8e\n",
                   pass, i, j, data[i * 4 + j], expected[i][j]);
        IDirect3DVertexBuffer7_Unlock(result);
    }

    projection._34 = 0.0f;
    projection._44 = 1.0f;
    hr = IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_PROJECTION, &projection);
    ok(hr == D3D_OK, "SetTransform returned %#lx\n", hr);
    for (i = 0; i < ARRAYSIZE(ranges); ++i)
    {
        flat.dvMinZ = ranges[i][0];
        flat.dvMaxZ = ranges[i][1];
        hr = IDirect3DDevice7_SetViewport(device, &flat);
        ok(hr == D3D_OK, "Range %u: SetViewport returned %#lx\n", i, hr);
        hr = IDirect3DDevice7_GetViewport(device, &kept);
        ok(hr == D3D_OK, "Range %u: GetViewport returned %#lx\n", i, hr);
        ok(near_float(kept.dvMinZ, ranges[i][2]), "Range %u: near is %.8e\n", i, kept.dvMinZ);
        ok(near_float(kept.dvMaxZ, ranges[i][2] + 0.001f), "Range %u: far is %.8e\n", i, kept.dvMaxZ);
        hr = IDirect3DVertexBuffer7_ProcessVertices(result, D3DVOP_TRANSFORM, 0, ARRAYSIZE(in), source, 0, device, 0);
        ok(hr == D3D_OK, "Range %u: ProcessVertices returned %#lx\n", i, hr);
        hr = IDirect3DVertexBuffer7_Lock(result, DDLOCK_READONLY, (void **)&data, NULL);
        ok(hr == D3D_OK, "Lock returned %#lx\n", hr);
        ok(near_float(data[2 * 4 + 2], ranges[i][2]), "Range %u: near vertex at %.8e\n", i, data[2 * 4 + 2]);
        ok(near_float(data[4 * 4 + 2], ranges[i][2] + 0.001f), "Range %u: far vertex at %.8e\n", i, data[4 * 4 + 2]);
        IDirect3DVertexBuffer7_Unlock(result);
    }
    IDirect3DVertexBuffer7_Release(result);
    IDirect3DVertexBuffer7_Release(source);
}

static void light_matrix_test(IDirect3D7 *d3d, IDirect3DDevice7 *device)
{
    static const struct { D3DMATRIX world; DWORD color; } tests[] =
    {
        { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }, 0xff402659 },
        { { 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1 }, 0xff20132d },
        { { 2, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }, 0xff202659 },
        { { 1, 0, 0, 0, 0, 1, 0, 0, .5f, 0, 1, 0, 0, 0, 0, 1 }, 0xff402639 },
        { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 1 }, 0xff402659 },
        { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 2, .5f, 0, 0, 0, 1 }, 0xff40262d },
        { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, -1, 10, 10, 10, 0 }, 0 },
    };
    static const float in[] = { 0.0f, 0.0f, 0.5f, 0.5f, 0.3f, 0.7f, 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 1.0f };
    static D3DMATRIX identity = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
    IDirect3DVertexBuffer7 *source, *result;
    D3DVERTEXBUFFERDESC desc = { sizeof(desc) };
    D3DMATERIAL7 material;
    D3DLIGHT7 light;
    DWORD *data;
    HRESULT hr;
    UINT i, j;
    BOOL same;

    desc.dwCaps = D3DVBCAPS_SYSTEMMEMORY;
    desc.dwNumVertices = 2;
    desc.dwFVF = D3DFVF_XYZ | D3DFVF_NORMAL;
    hr = IDirect3D7_CreateVertexBuffer(d3d, &desc, &source, 0);
    ok(hr == D3D_OK, "CreateVertexBuffer returned %#lx\n", hr);
    desc.dwFVF = D3DFVF_XYZRHW | D3DFVF_DIFFUSE;
    hr = IDirect3D7_CreateVertexBuffer(d3d, &desc, &result, 0);
    ok(hr == D3D_OK, "CreateVertexBuffer returned %#lx\n", hr);
    hr = IDirect3DVertexBuffer7_Lock(source, 0, (void **)&data, NULL);
    ok(hr == D3D_OK, "Lock returned %#lx\n", hr);
    memcpy(data, in, sizeof(in));
    IDirect3DVertexBuffer7_Unlock(source);

    memset(&material, 0, sizeof(material));
    material.diffuse.r = material.diffuse.g = material.diffuse.b = material.diffuse.a = 1.0f;
    IDirect3DDevice7_SetMaterial(device, &material);
    IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_VIEW, &identity);
    IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_PROJECTION, &identity);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_NORMALIZENORMALS, FALSE);
    for (i = 0; i < 3; ++i)
    {
        memset(&light, 0, sizeof(light));
        light.dltType = D3DLIGHT_DIRECTIONAL;
        (&light.dcvDiffuse.r)[i] = 0.5f;
        (&light.dvDirection.x)[i] = -1.0f;
        hr = IDirect3DDevice7_SetLight(device, i, &light);
        ok(hr == D3D_OK, "SetLight returned %#lx\n", hr);
        IDirect3DDevice7_LightEnable(device, i, TRUE);
    }
    for (i = 0; i < ARRAYSIZE(tests); ++i)
    {
        hr = IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_LIGHTING, i & 1);
        ok(hr == D3D_OK, "SetRenderState returned %#lx\n", hr);
        hr = IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_WORLD, (D3DMATRIX *)&tests[i].world);
        ok(hr == D3D_OK, "SetTransform returned %#lx\n", hr);
        hr = IDirect3DVertexBuffer7_ProcessVertices(result, D3DVOP_TRANSFORM | D3DVOP_LIGHT, 0, 2, source, 0, device, 0);
        ok(hr == D3D_OK, "ProcessVertices returned %#lx\n", hr);
        hr = IDirect3DVertexBuffer7_Lock(result, DDLOCK_READONLY, (void **)&data, NULL);
        ok(hr == D3D_OK, "Lock returned %#lx\n", hr);
        if (tests[i].color)
        {
            for (j = 0, same = TRUE; j < 32; j += 8)
                if (abs((int)((data[4] >> j) & 0xff) - (int)((tests[i].color >> j) & 0xff)) > 1)
                    same = FALSE;
            ok(same, "Matrix %u: got %#lx, expected %#lx\n", i, data[4], tests[i].color);
        }
        else
            ok(data[9] == 0xff000000, "Matrix %u: got %#lx\n", i, data[9]);
        IDirect3DVertexBuffer7_Unlock(result);
    }
    for (i = 0; i < 3; ++i)
        IDirect3DDevice7_LightEnable(device, i, FALSE);
    IDirect3DDevice7_SetTransform(device, D3DTRANSFORMSTATE_WORLD, &identity);
    IDirect3DVertexBuffer7_Release(result);
    IDirect3DVertexBuffer7_Release(source);
}

struct depth_formats
{
    UINT count;
    DDPIXELFORMAT format[8];
};

static HRESULT CALLBACK store_depth_format(LPDDPIXELFORMAT format, LPVOID context)
{
    struct depth_formats *formats = context;

    if (formats->count < ARRAYSIZE(formats->format))
        formats->format[formats->count] = *format;
    ++formats->count;
    return D3DENUMRET_OK;
}

static void depth_precision_test(IDirectDraw7 *ddraw, IDirect3D7 *d3d, IDirect3DDevice7 *device,
                                 IDirectDrawSurface7 *target)
{
    static const struct
    {
        float cleared;
        DWORD expected;
    }
    tests[] = { { 1.0f, 0x00ff00 }, { 0.75f, 0x00ff00 }, { 0.25f, 0x0000ff }, { 0.0f, 0x0000ff } };
    IDirectDrawSurface7 *depth = NULL, *copy = NULL;
    struct depth_formats formats = { 0 };
    D3DTLVERTEX quad[4];
    DDSURFACEDESC2 desc;
    unsigned int control;
    DWORD color;
    HRESULT hr;
    UINT i;

    hr = IDirect3D7_EnumZBufferFormats(d3d, &IID_IDirect3DHALDevice, store_depth_format, &formats);
    ok(hr == D3D_OK, "EnumZBufferFormats returned %#lx\n", hr);
    for (i = 0; i < min(formats.count, ARRAYSIZE(formats.format)); ++i)
        if (formats.format[i].dwZBitMask == 0xffffff || formats.format[i].dwZBitMask == 0xffffff00)
            break;
    if (i >= min(formats.count, ARRAYSIZE(formats.format)))
    {
        skip("No 24-bit depth format\n");
        return;
    }
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
    desc.dwWidth = desc.dwHeight = SIDE;
    desc.ddpfPixelFormat = formats.format[i];
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &depth, NULL);
    ok(hr == DD_OK, "Creating the depth buffer returned %#lx\n", hr);
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &copy, NULL);
    ok(hr == DD_OK, "Creating the second depth buffer returned %#lx\n", hr);
    if (!depth || !copy)
        goto done;
    hr = IDirectDrawSurface7_AddAttachedSurface(target, depth);
    ok(hr == DD_OK, "AddAttachedSurface returned %#lx\n", hr);
    draw_quad(device, target, NULL, 0xffffffff);

    control = _controlfp(0, 0);
#if defined(_M_IX86)
    _controlfp(_PC_24, _MCW_PC);
#endif
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);
    for (i = 0; i < ARRAYSIZE(tests); ++i)
    {
        UINT corner;

        memset(quad, 0, sizeof(quad));
        for (corner = 0; corner < 4; ++corner)
        {
            quad[corner].sx = (corner & 1) ? SIDE : 0.0f;
            quad[corner].sy = (corner & 2) ? SIDE : 0.0f;
            quad[corner].sz = 0.5f;
            quad[corner].rhw = 1.0f;
            quad[corner].color = 0xff00ff00;
        }
        hr = IDirect3DDevice7_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff0000ff, tests[i].cleared, 0);
        ok(hr == D3D_OK, "Test %u: Clear returned %#lx\n", i, hr);
        hr = IDirectDrawSurface7_Blt(copy, NULL, depth, NULL, DDBLT_WAIT, NULL);
        ok(hr == DD_OK, "Test %u: copying out returned %#lx\n", i, hr);
        hr = IDirect3DDevice7_Clear(device, 0, NULL, D3DCLEAR_ZBUFFER, 0, 1.0f - tests[i].cleared, 0);
        ok(hr == D3D_OK, "Test %u: the second Clear returned %#lx\n", i, hr);
        hr = IDirectDrawSurface7_Blt(depth, NULL, copy, NULL, DDBLT_WAIT, NULL);
        ok(hr == DD_OK, "Test %u: copying back returned %#lx\n", i, hr);
        IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, D3DZB_TRUE);
        hr = IDirect3DDevice7_BeginScene(device);
        ok(hr == D3D_OK, "Test %u: BeginScene returned %#lx\n", i, hr);
        hr = IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_TLVERTEX, quad, 4, 0);
        ok(hr == D3D_OK, "Test %u: DrawPrimitive returned %#lx\n", i, hr);
        hr = IDirect3DDevice7_EndScene(device);
        ok(hr == D3D_OK, "Test %u: EndScene returned %#lx\n", i, hr);
        color = pixel_at(target, SIDE / 2, SIDE / 2) & 0xffffff;
        ok(color == tests[i].expected, "Test %u: got %#lx, expected %#lx\n", i, color, tests[i].expected);
    }
#if defined(_M_IX86)
    _controlfp(control, _MCW_PC);
#endif
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, D3DZB_FALSE);
    hr = IDirectDrawSurface7_DeleteAttachedSurface(target, 0, depth);
    ok(hr == DD_OK, "DeleteAttachedSurface returned %#lx\n", hr);
    hr = IDirect3DDevice7_SetRenderTarget(device, target, 0);
    ok(hr == D3D_OK, "SetRenderTarget returned %#lx\n", hr);
done:
    if (copy)
        ok(IDirectDrawSurface7_Release(copy) == 0, "The second depth buffer has references left\n");
    if (depth)
        ok(IDirectDrawSurface7_Release(depth) == 0, "The depth buffer has references left\n");
}

static WORD depth_at(IDirectDrawSurface7 *surface, UINT x, UINT y)
{
    DDSURFACEDESC2 desc;
    WORD depth = 0;
    HRESULT hr;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface7_Lock(surface, NULL, &desc, DDLOCK_WAIT | DDLOCK_READONLY, NULL);
    ok(hr == DD_OK, "Lock returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        depth = ((WORD *)((BYTE *)desc.lpSurface + y * desc.lPitch))[x];
        IDirectDrawSurface7_Unlock(surface, NULL);
    }
    return depth;
}

static void screen_depth_test(IDirectDraw7 *ddraw, IDirect3DDevice7 *device, IDirectDrawSurface7 *target)
{
    static const struct
    {
        float near_z, far_z;
    }
    ranges[] = { { 0.0f, 1.0f }, { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.25f, 0.4f }, { 2.0f, 3.0f }, { -5.0f, -2.0f }, { 0.0f, 7.5f } };
    IDirectDrawSurface7 *depth = NULL;
    D3DVIEWPORT7 viewport = { 0, 0, SIDE, SIDE, 0.0f, 1.0f };
    D3DTLVERTEX quad[4];
    struct
    {
        float x, y, z;
        DWORD color;
    }
    space[4];
    DDSURFACEDESC2 desc;
    DWORD color;
    HRESULT hr;
    WORD value;
    UINT i;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.ddsCaps.dwCaps = DDSCAPS_ZBUFFER | DDSCAPS_VIDEOMEMORY;
    desc.dwWidth = desc.dwHeight = SIDE;
    desc.ddpfPixelFormat.dwSize = sizeof(desc.ddpfPixelFormat);
    desc.ddpfPixelFormat.dwFlags = DDPF_ZBUFFER;
    desc.ddpfPixelFormat.dwZBufferBitDepth = 16;
    desc.ddpfPixelFormat.dwZBitMask = 0xffff;
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &depth, NULL);
    ok(hr == DD_OK, "Creating the depth buffer returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDirectDrawSurface7_AddAttachedSurface(target, depth);
    ok(hr == DD_OK, "AddAttachedSurface returned %#lx\n", hr);
    hr = IDirect3DDevice7_SetRenderTarget(device, target, 0);
    ok(hr == D3D_OK, "SetRenderTarget returned %#lx\n", hr);

    memset(quad, 0, sizeof(quad));
    for (i = 0; i < 4; ++i)
    {
        quad[i].sx = (i & 1) ? SIDE : 0.0f;
        quad[i].sy = (i & 2) ? SIDE : 0.0f;
        quad[i].sz = 0.5f;
        quad[i].rhw = 1.0f;
        quad[i].color = 0xff00ff00;
        space[i].x = (i & 1) ? 1.0f : -1.0f;
        space[i].y = (i & 2) ? -1.0f : 1.0f;
        space[i].z = 0.5f;
        space[i].color = 0xffff0000;
    }
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_LIGHTING, FALSE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, D3DZB_TRUE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZWRITEENABLE, TRUE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZFUNC, D3DCMP_ALWAYS);
    IDirect3DDevice7_SetTexture(device, 0, NULL);
    for (i = 0; i < ARRAYSIZE(ranges); ++i)
    {
        viewport.dvMinZ = ranges[i].near_z;
        viewport.dvMaxZ = ranges[i].far_z;
        hr = IDirect3DDevice7_SetViewport(device, &viewport);
        ok(hr == D3D_OK, "Range %u: SetViewport returned %#lx\n", i, hr);
        hr = IDirect3DDevice7_Clear(device, 0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER, 0xff0000ff, 1.0f, 0);
        ok(hr == D3D_OK, "Range %u: Clear returned %#lx\n", i, hr);
        IDirect3DDevice7_BeginScene(device);
        hr = IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_TLVERTEX, quad, 4, 0);
        ok(hr == D3D_OK, "Range %u: DrawPrimitive returned %#lx\n", i, hr);
        IDirect3DDevice7_EndScene(device);
        color = pixel_at(target, SIDE / 2, SIDE / 2) & 0xffffff;
        ok(color == 0x00ff00, "Range %u: got %#lx\n", i, color);
        value = depth_at(depth, SIDE / 2, SIDE / 2);
        ok(value >= 0x7ffe && value <= 0x8001, "Range %u: got depth %#x\n", i, value);
    }

    viewport.dvMinZ = 0.25f;
    viewport.dvMaxZ = 0.5f;
    IDirect3DDevice7_SetViewport(device, &viewport);
    IDirect3DDevice7_BeginScene(device);
    IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_TLVERTEX, quad, 4, 0);
    hr = IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_XYZ | D3DFVF_DIFFUSE, space, 4, 0);
    ok(hr == D3D_OK, "DrawPrimitive returned %#lx\n", hr);
    IDirect3DDevice7_EndScene(device);
    color = pixel_at(target, SIDE / 2, SIDE / 2) & 0xffffff;
    ok(color == 0xff0000, "Got %#lx\n", color);
    value = depth_at(depth, SIDE / 2, SIDE / 2);
    ok(value >= 0x5ffe && value <= 0x6001, "Got depth %#x for a vertex in space\n", value);

    viewport.dvMinZ = 0.0f;
    viewport.dvMaxZ = 1.0f;
    IDirect3DDevice7_SetViewport(device, &viewport);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, D3DZB_FALSE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZFUNC, D3DCMP_LESSEQUAL);
    hr = IDirectDrawSurface7_DeleteAttachedSurface(target, 0, depth);
    ok(hr == DD_OK, "DeleteAttachedSurface returned %#lx\n", hr);
    hr = IDirect3DDevice7_SetRenderTarget(device, target, 0);
    ok(hr == D3D_OK, "SetRenderTarget returned %#lx\n", hr);
    ok(IDirectDrawSurface7_Release(depth) == 0, "The depth buffer has references left\n");
}

static void stage_default_test(IDirectDraw7 *ddraw, IDirect3DDevice7 *device, IDirectDrawSurface7 *target)
{
    struct
    {
        float x, y, z, rhw, first[2], second[2];
    }
    quad[4];
    IDirectDrawSurface7 *texture;
    DDBLTFX fx = { sizeof(fx) };
    RECT right = { 4, 0, 8, 8 };
    DWORD value;
    HRESULT hr;
    UINT i;

    for (i = 0; i < 8; ++i)
    {
        value = 0xdeadbeef;
        hr = IDirect3DDevice7_GetTextureStageState(device, i, D3DTSS_TEXCOORDINDEX, &value);
        ok(hr == D3D_OK, "Stage %u: GetTextureStageState returned %#lx\n", i, hr);
        ok(value == 0, "Stage %u: got coordinates %#lx\n", i, value);
    }

    texture = create_surface(ddraw, DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY, 0, 8, 8, 0, 0);
    if (!texture)
        return;
    fill(texture, 0xffff0000);
    fx.dwFillColor = 0xff0000ff;
    hr = IDirectDrawSurface7_Blt(texture, &right, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
    ok(hr == DD_OK, "Blt returned %#lx\n", hr);
    for (i = 0; i < 4; ++i)
    {
        quad[i].x = (i & 1) ? SIDE : 0.0f;
        quad[i].y = (i & 2) ? SIDE : 0.0f;
        quad[i].z = 0.5f;
        quad[i].rhw = 1.0f;
        quad[i].first[0] = 0.125f;
        quad[i].second[0] = 0.875f;
        quad[i].first[1] = quad[i].second[1] = 0.5f;
    }
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, D3DZB_FALSE);
    IDirect3DDevice7_SetTexture(device, 0, texture);
    IDirect3DDevice7_SetTexture(device, 1, texture);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    IDirect3DDevice7_SetTextureStageState(device, 1, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    IDirect3DDevice7_SetTextureStageState(device, 1, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    IDirect3DDevice7_BeginScene(device);
    hr = IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_TEX2, quad, 4, 0);
    ok(hr == D3D_OK, "DrawPrimitive returned %#lx\n", hr);
    IDirect3DDevice7_EndScene(device);
    value = pixel_at(target, SIDE / 2, SIDE / 2) & 0xffffff;
    ok(value == 0xff0000, "The second stage drew %#lx\n", value);

    hr = IDirect3DDevice7_SetTextureStageState(device, 1, D3DTSS_TEXCOORDINDEX, 1);
    ok(hr == D3D_OK, "SetTextureStageState returned %#lx\n", hr);
    IDirect3DDevice7_BeginScene(device);
    IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_XYZRHW | D3DFVF_TEX2, quad, 4, 0);
    IDirect3DDevice7_EndScene(device);
    value = pixel_at(target, SIDE / 2, SIDE / 2) & 0xffffff;
    ok(value == 0x0000ff, "The second stage drew %#lx from the second coordinates\n", value);

    IDirect3DDevice7_SetTextureStageState(device, 1, D3DTSS_TEXCOORDINDEX, 0);
    IDirect3DDevice7_SetTextureStageState(device, 1, D3DTSS_COLOROP, D3DTOP_DISABLE);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    IDirect3DDevice7_SetTexture(device, 1, NULL);
    IDirect3DDevice7_SetTexture(device, 0, NULL);
    ok(IDirectDrawSurface7_Release(texture) == 0, "The texture has references left\n");
}

static void key_and_alpha_test(IDirectDraw7 *ddraw, IDirect3DDevice7 *device, IDirectDrawSurface7 *target)
{
    static const struct
    {
        BOOL test;
        DWORD func, ref, op, blend, alpha;
        BOOL drawn;
    }
    tests[] =
    {
        { FALSE, D3DCMP_ALWAYS, 0, D3DTOP_SELECTARG1, FALSE, 0xff, TRUE },
        { TRUE, D3DCMP_ALWAYS, 0, D3DTOP_SELECTARG1, FALSE, 0xff, TRUE },
        { TRUE, D3DCMP_GREATEREQUAL, 0, D3DTOP_SELECTARG1, FALSE, 0xff, TRUE },
        { TRUE, D3DCMP_GREATER, 0, D3DTOP_SELECTARG1, FALSE, 0xff, TRUE },
        { TRUE, D3DCMP_GREATER, 0, D3DTOP_SELECTARG2, FALSE, 0xff, TRUE },
        { TRUE, D3DCMP_GREATER, 0x80, D3DTOP_SELECTARG2, FALSE, 0x40, FALSE },
        { TRUE, D3DCMP_GREATEREQUAL, 0x40, D3DTOP_SELECTARG2, FALSE, 0x40, TRUE },
        { TRUE, D3DCMP_NOTEQUAL, 0, D3DTOP_SELECTARG2, FALSE, 0xff, TRUE },
        { TRUE, D3DCMP_GREATER, 0, D3DTOP_SELECTARG2, TRUE, 0xff, TRUE },
        { TRUE, D3DCMP_ALWAYS, 0, D3DTOP_SELECTARG2, TRUE, 0xff, TRUE },
        { TRUE, D3DCMP_GREATER, 0x80, D3DTOP_MODULATE, TRUE, 0xff, TRUE },
        { FALSE, D3DCMP_ALWAYS, 0, D3DTOP_SELECTARG2, TRUE, 0xff, TRUE },
    };
    IDirectDrawSurface7 *texture = NULL;
    DDCOLORKEY key = { 0xf81f, 0xf81f };
    D3DTLVERTEX quad[4];
    DDSURFACEDESC2 desc;
    DWORD color;
    HRESULT hr;
    UINT i, x;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT | DDSD_PIXELFORMAT;
    desc.ddsCaps.dwCaps = DDSCAPS_TEXTURE | DDSCAPS_VIDEOMEMORY;
    desc.dwWidth = desc.dwHeight = 8;
    set_format(&desc.ddpfPixelFormat, 16, 0xf800, 0x7e0, 0x1f, 0);
    hr = IDirectDraw7_CreateSurface(ddraw, &desc, &texture, NULL);
    ok(hr == DD_OK, "CreateSurface returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface7_Lock(texture, NULL, &desc, DDLOCK_WAIT, NULL);
    ok(hr == DD_OK, "Lock returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        for (i = 0; i < 8; ++i)
            for (x = 0; x < 8; ++x)
                ((WORD *)((BYTE *)desc.lpSurface + i * desc.lPitch))[x] = x < 4 ? 0xf81f : 0x07e0;
        IDirectDrawSurface7_Unlock(texture, NULL);
    }
    hr = IDirectDrawSurface7_SetColorKey(texture, DDCKEY_SRCBLT, &key);
    ok(hr == DD_OK, "SetColorKey returned %#lx\n", hr);

    memset(quad, 0, sizeof(quad));
    for (i = 0; i < 4; ++i)
    {
        quad[i].sx = (i & 1) ? SIDE : 0.0f;
        quad[i].sy = (i & 2) ? SIDE : 0.0f;
        quad[i].sz = 0.5f;
        quad[i].rhw = 1.0f;
        quad[i].tu = (i & 1) ? 1.0f : 0.0f;
        quad[i].tv = (i & 2) ? 1.0f : 0.0f;
    }
    IDirect3DDevice7_SetTexture(device, 0, texture);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ZENABLE, D3DZB_FALSE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_COLORKEYENABLE, TRUE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_SRCBLEND, D3DBLEND_SRCALPHA);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_DESTBLEND, D3DBLEND_INVSRCALPHA);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_ALPHAARG2, D3DTA_DIFFUSE);
    for (i = 0; i < ARRAYSIZE(tests); ++i)
    {
        for (x = 0; x < 4; ++x)
            quad[x].color = (tests[i].alpha << 24) | 0xffffff;
        IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHATESTENABLE, tests[i].test);
        IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHAFUNC, tests[i].func);
        IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHAREF, tests[i].ref);
        IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHABLENDENABLE, tests[i].blend);
        IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_ALPHAOP, tests[i].op);
        IDirect3DDevice7_Clear(device, 0, NULL, D3DCLEAR_TARGET, 0xff0000ff, 1.0f, 0);
        IDirect3DDevice7_BeginScene(device);
        hr = IDirect3DDevice7_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_TLVERTEX, quad, 4, 0);
        ok(hr == D3D_OK, "Test %u: DrawPrimitive returned %#lx\n", i, hr);
        IDirect3DDevice7_EndScene(device);
        color = pixel_at(target, SIDE / 4, SIDE / 2) & 0xffffff;
        ok(color == 0x0000ff, "Test %u: got %#lx under the color key\n", i, color);
        color = pixel_at(target, 3 * SIDE / 4, SIDE / 2) & 0xffffff;
        ok(color == (tests[i].drawn ? 0x00ff00 : 0x0000ff), "Test %u: got %#lx under the other texels\n", i, color);
    }
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHATESTENABLE, FALSE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHABLENDENABLE, FALSE);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHAFUNC, D3DCMP_ALWAYS);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_ALPHAREF, 0);
    IDirect3DDevice7_SetRenderState(device, D3DRENDERSTATE_COLORKEYENABLE, FALSE);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
    IDirect3DDevice7_SetTextureStageState(device, 0, D3DTSS_COLOROP, D3DTOP_MODULATE);
    IDirect3DDevice7_SetTexture(device, 0, NULL);
    ok(IDirectDrawSurface7_Release(texture) == 0, "The texture has references left\n");
}

static void device_test(IDirectDraw7 *ddraw, IDirect3D7 *d3d)
{
    IDirectDrawSurface7 *target;
    IDirect3DDevice7 *device;
    HRESULT hr;

    target = create_surface(ddraw, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY, 0, SIDE, SIDE, 0, 0);
    if (!target)
        return;
    hr = IDirect3D7_CreateDevice(d3d, &IID_IDirect3DHALDevice, target, &device);
    ok(hr == D3D_OK, "CreateDevice returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        stage_default_test(ddraw, device, target);
        key_and_alpha_test(ddraw, device, target);
        retired_state_test(device);
        state_block_test(device);
        plain_surface_as_texture_test(ddraw, device);
        load_test(ddraw, device);
        render_to_texture_test(ddraw, device, target);
        zero_w_test(d3d, device);
        light_matrix_test(d3d, device);
        depth_precision_test(ddraw, d3d, device, target);
        screen_depth_test(ddraw, device, target);
        ok(IDirect3DDevice7_Release(device) == 0, "The device has references left\n");
    }
    ok(IDirectDrawSurface7_Release(target) == 0, "The target has references left\n");
}

static void depth_format_test(IDirect3D7 *d3d)
{
    static const struct
    {
        const GUID *guid;
        HRESULT hr;
        BOOL empty;
    }
    devices[] =
    {
        { &IID_IDirect3DTnLHalDevice, D3D_OK, FALSE },
        { &IID_IDirect3DHALDevice, D3D_OK, FALSE },
        { &IID_IDirect3DRGBDevice, D3D_OK, FALSE },
        { &IID_IDirect3DMMXDevice, D3D_OK, FALSE },
        { &IID_IDirect3DRampDevice, D3D_OK, TRUE },
        { &IID_IDirect3DRefDevice, D3D_OK, TRUE },
        { &IID_IDirect3DNullDevice, D3D_OK, TRUE },
        { &IID_IUnknown, DDERR_INVALIDPARAMS, TRUE },
    };
    struct depth_formats formats;
    UINT i, j, plain16, stencil;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(devices); ++i)
    {
        memset(&formats, 0, sizeof(formats));
        hr = IDirect3D7_EnumZBufferFormats(d3d, devices[i].guid, store_depth_format, &formats);
        ok(hr == devices[i].hr, "Device %u: EnumZBufferFormats returned %#lx\n", i, hr);
        ok((formats.count == 0) == devices[i].empty, "Device %u: %u formats\n", i, formats.count);
        for (j = plain16 = stencil = 0; j < min(formats.count, ARRAYSIZE(formats.format)); ++j)
        {
            const DDPIXELFORMAT *format = &formats.format[j];

            ok(format->dwSize == sizeof(*format), "Device %u format %u: size %lu\n", i, j, format->dwSize);
            ok(!(format->dwZBitMask & format->dwStencilBitMask), "Device %u format %u: masks %#lx and %#lx\n", i, j,
               format->dwZBitMask, format->dwStencilBitMask);
            if (format->dwZBufferBitDepth == 16)
            {
                ok(format->dwFlags == DDPF_ZBUFFER, "Device %u format %u: flags %#lx\n", i, j, format->dwFlags);
                ok(format->dwZBitMask == 0xffff, "Device %u format %u: mask %#lx\n", i, j, format->dwZBitMask);
                ++plain16;
            }
            else
            {
                ok(format->dwZBufferBitDepth == 32, "Device %u format %u: %lu bits\n", i, j, format->dwZBufferBitDepth);
                ok(format->dwZBitMask == 0xffffff00, "Device %u format %u: mask %#lx\n", i, j, format->dwZBitMask);
            }
            if (format->dwFlags & DDPF_STENCILBUFFER)
            {
                ok(format->dwStencilBitDepth == 8, "Device %u format %u: %lu stencil bits\n", i, j,
                   format->dwStencilBitDepth);
                ok(format->dwStencilBitMask == 0xff, "Device %u format %u: stencil mask %#lx\n", i, j,
                   format->dwStencilBitMask);
                ++stencil;
            }
        }
        if (!devices[i].empty)
        {
            ok(plain16 != 0, "Device %u: no 16-bit format\n", i);
            ok(stencil == 1, "Device %u: %u stencil formats\n", i, stencil);
        }
    }
}

static void driver_caps_test(void)
{
    static const struct { GUID *driver; BOOL hardware, software; } tests[] =
    {
        { NULL, TRUE, TRUE },
        { (GUID *)DDCREATE_HARDWAREONLY, TRUE, FALSE },
        { (GUID *)DDCREATE_EMULATIONONLY, FALSE, TRUE },
    };
    const DWORD software = DDSCAPS_FLIP | DDSCAPS_OFFSCREENPLAIN | DDSCAPS_PALETTE | DDSCAPS_PRIMARYSURFACE |
                           DDSCAPS_TEXTURE | DDSCAPS_ZBUFFER | DDSCAPS_MIPMAP;
    IDirectDraw7 *ddraw;
    DDCAPS hal, hel;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(tests); ++i)
    {
        hr = DirectDrawCreateEx(tests[i].driver, (void **)&ddraw, &IID_IDirectDraw7, NULL);
        ok(hr == DD_OK, "Driver %u: DirectDrawCreateEx returned %#lx\n", i, hr);
        if (FAILED(hr))
            continue;
        memset(&hal, 0, sizeof(hal));
        memset(&hel, 0, sizeof(hel));
        hal.dwSize = sizeof(hal);
        hel.dwSize = sizeof(hel);
        hr = IDirectDraw7_GetCaps(ddraw, &hal, &hel);
        ok(hr == DD_OK, "Driver %u: GetCaps returned %#lx\n", i, hr);
        ok(!hal.ddsCaps.dwCaps == !tests[i].hardware, "Driver %u: hardware surfaces %#lx\n", i, hal.ddsCaps.dwCaps);
        ok(!!(hal.dwCaps & DDCAPS_NOHARDWARE) == !tests[i].hardware, "Driver %u: hardware %#lx\n", i, hal.dwCaps);
        ok(hel.ddsCaps.dwCaps == (tests[i].software ? software : 0), "Driver %u: software surfaces %#lx\n", i,
           hel.ddsCaps.dwCaps);
        ok(!hel.dwCaps == !tests[i].software, "Driver %u: software %#lx\n", i, hel.dwCaps);
        ok(!hel.dwVidMemTotal, "Driver %u: software video memory %lu\n", i, hel.dwVidMemTotal);
        IDirectDraw7_Release(ddraw);
    }
}

static void device_identifier_test(IDirectDraw7 *ddraw, IDirect3D7 *d3d)
{
    static const struct
    {
        const GUID *guid;
        HRESULT hr;
    }
    devices[] =
    {
        { &IID_IDirect3DTnLHalDevice, D3D_OK },
        { &IID_IDirect3DHALDevice, D3D_OK },
        { &IID_IDirect3DRGBDevice, D3D_OK },
        { &IID_IDirect3DMMXDevice, D3D_OK },
        { &IID_IDirect3DRampDevice, E_NOINTERFACE },
        { &IID_IDirect3DRefDevice, E_NOINTERFACE },
        { &IID_IDirect3DNullDevice, E_NOINTERFACE },
        { &IID_IUnknown, DDERR_INVALIDPARAMS },
    };
    IDirectDrawSurface7 *target;
    IDirect3DDevice7 *device;
    D3DDEVICEDESC7 desc;
    HRESULT hr;
    UINT i;

    target = create_surface(ddraw, DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY, 0, SIDE, SIDE, 0, 0);
    if (!target)
        return;
    for (i = 0; i < ARRAYSIZE(devices); ++i)
    {
        device = NULL;
        hr = IDirect3D7_CreateDevice(d3d, devices[i].guid, target, &device);
        ok(hr == devices[i].hr, "Device %u: CreateDevice returned %#lx\n", i, hr);
        if (FAILED(hr))
            continue;
        memset(&desc, 0, sizeof(desc));
        hr = IDirect3DDevice7_GetCaps(device, &desc);
        ok(hr == D3D_OK, "Device %u: GetCaps returned %#lx\n", i, hr);
        ok(desc.dpcTriCaps.dwTextureBlendCaps == 0xcf, "Device %u: texture blend caps %#lx\n", i,
           desc.dpcTriCaps.dwTextureBlendCaps);
        ok(IDirect3DDevice7_Release(device) == 0, "Device %u has references left\n", i);
    }
    ok(IDirectDrawSurface7_Release(target) == 0, "The target has references left\n");
}

START_TEST(Direct3D7)
{
    IDirectDraw7 *ddraw;
    IDirectDraw *legacy;
    IDirect3D7 *d3d;
    DDCAPS caps;
    int devices = 0;
    HWND window;
    HRESULT hr;

    driver_caps_test();
    hr = DirectDrawCreate(NULL, &legacy, NULL);
    ok(hr == DD_OK, "DirectDrawCreate returned %#lx\n", hr);
    hr = IDirectDraw_QueryInterface(legacy, &IID_IDirect3D7, (void **)&d3d);
    ok(hr == E_NOINTERFACE, "QueryInterface on an old object returned %#lx\n", hr);
    IDirectDraw_Release(legacy);

    hr = DirectDrawCreateEx(NULL, (void **)&ddraw, &IID_IDirectDraw7, NULL);
    ok(hr == DD_OK, "DirectDrawCreateEx returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    window = CreateWindowA("static", "d3d7", WS_OVERLAPPEDWINDOW, 0, 0, 200, 200, NULL, NULL, NULL, NULL);
    hr = IDirectDraw7_SetCooperativeLevel(ddraw, window, DDSCL_NORMAL);
    ok(hr == DD_OK, "SetCooperativeLevel returned %#lx\n", hr);

    memset(&caps, 0, sizeof(caps));
    caps.dwSize = sizeof(caps);
    hr = IDirectDraw7_GetCaps(ddraw, &caps, NULL);
    ok(hr == DD_OK, "GetCaps returned %#lx\n", hr);
    ok(caps.dwCaps & DDCAPS_3D, "No DDCAPS_3D in %#lx\n", caps.dwCaps);
    ok(caps.dwCaps2 & DDCAPS2_CANRENDERWINDOWED, "No DDCAPS2_CANRENDERWINDOWED in %#lx\n", caps.dwCaps2);

    hr = IDirectDraw7_QueryInterface(ddraw, &IID_IDirect3D7, (void **)&d3d);
    if (hr == E_NOINTERFACE && sizeof(void *) == 8)
    {
        skip("64-bit Windows has no Direct3D 7\n");
        IDirectDraw7_Release(ddraw);
        DestroyWindow(window);
        return;
    }
    ok(hr == S_OK, "QueryInterface returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDirect3D7_EnumDevices(d3d, count_devices, &devices);
        ok(hr == D3D_OK, "EnumDevices returned %#lx\n", hr);
        ok(devices == 1, "Got %d hardware devices\n", devices);
        draw_test(ddraw, d3d);
        depth_format_test(d3d);
        device_identifier_test(ddraw, d3d);
        device_test(ddraw, d3d);
        compressed_write_test(ddraw);
        IDirect3D7_Release(d3d);
    }
    ok(IDirectDraw7_Release(ddraw) == 0, "DirectDraw has references left\n");
    DestroyWindow(window);
}
