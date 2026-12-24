/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The first six clip planes cut, and no plane the device reports disturbs transformed vertices
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define SIZE 64
#define CUTTING_PLANES 6
#define DRAWN 0xffff0000
#define EMPTY 0xff0000ff

struct vertex { float x, y, z; DWORD color; };
struct transformed { float x, y, z, w; DWORD color; };

static const struct vertex quad[] =
{
    { -1.0f, -1.0f, 0.5f, DRAWN }, { -1.0f, 1.0f, 0.5f, DRAWN }, { 1.0f, -1.0f, 0.5f, DRAWN }, { 1.0f, 1.0f, 0.5f, DRAWN },
};
static const struct transformed screen_quad[] =
{
    { 0, SIZE, 0.5f, 1, DRAWN }, { 0, 0, 0.5f, 1, DRAWN }, { SIZE, SIZE, 0.5f, 1, DRAWN }, { SIZE, 0, 0.5f, 1, DRAWN },
};

static const DWORD shader_code[] =
{
    D3DVS_VERSION(2, 0),
    0x0200001f, 0x80000000, 0x900f0000, /* dcl_position v0 */
    0x0200001f, 0x8000000a, 0x900f0001, /* dcl_color v1 */
    0x02000001, 0xc00f0000, 0x90e40000, /* mov oPos, v0 */
    0x02000001, 0xd00f0000, 0x90e40001, /* mov oD0, v1 */
    0x0000ffff
};

static void check_halves(IDirect3DDevice9 *device, IDirect3DSurface9 *copy, DWORD left, DWORD right)
{
    IDirect3DSurface9 *target;
    D3DLOCKED_RECT locked;
    const DWORD *row;
    HRESULT hr;

    hr = IDirect3DDevice9_GetRenderTarget(device, 0, &target);
    ok(hr == D3D_OK, "GetRenderTarget: %#lx\n", hr);
    hr = IDirect3DDevice9_GetRenderTargetData(device, target, copy);
    ok(hr == D3D_OK, "GetRenderTargetData: %#lx\n", hr);
    IDirect3DSurface9_Release(target);
    hr = IDirect3DSurface9_LockRect(copy, &locked, NULL, D3DLOCK_READONLY);
    ok(hr == D3D_OK, "LockRect: %#lx\n", hr);
    if (hr != D3D_OK)
        return;
    row = (const DWORD *)((const BYTE *)locked.pBits + SIZE / 2 * locked.Pitch);
    ok(row[SIZE / 4] == left, "left %#lx, expected %#lx\n", row[SIZE / 4], left);
    ok(row[SIZE * 3 / 4] == right, "right %#lx, expected %#lx\n", row[SIZE * 3 / 4], right);
    IDirect3DSurface9_UnlockRect(copy);
}

static void draw(IDirect3DDevice9 *device, const void *vertices, UINT stride)
{
    HRESULT hr;

    hr = IDirect3DDevice9_Clear(device, 0, NULL, D3DCLEAR_TARGET, EMPTY, 1.0f, 0);
    ok(hr == D3D_OK, "Clear: %#lx\n", hr);
    hr = IDirect3DDevice9_BeginScene(device);
    ok(hr == D3D_OK, "BeginScene: %#lx\n", hr);
    hr = IDirect3DDevice9_DrawPrimitiveUP(device, D3DPT_TRIANGLESTRIP, 2, vertices, stride);
    ok(hr == D3D_OK, "DrawPrimitiveUP: %#lx\n", hr);
    hr = IDirect3DDevice9_EndScene(device);
    ok(hr == D3D_OK, "EndScene: %#lx\n", hr);
}

static void set_plane(IDirect3DDevice9 *device, UINT index, float a, float d)
{
    const float plane[4] = { a, 0.0f, 0.0f, d };
    HRESULT hr;

    hr = IDirect3DDevice9_SetClipPlane(device, index, plane);
    ok(hr == D3D_OK, "SetClipPlane %u: %#lx\n", index, hr);
}

static void test_planes(IDirect3DDevice9 *device, IDirect3DSurface9 *copy, UINT planes)
{
    UINT plane, other, all = (1u << planes) - 1;
    DWORD cut;

    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZ | D3DFVF_DIFFUSE);
    for (plane = 0; plane < planes; plane++)
    {
        winetest_push_context("plane %u", plane);
        cut = plane < CUTTING_PLANES ? EMPTY : DRAWN;
        for (other = 0; other < planes; other++)
            set_plane(device, other, other == plane ? 1.0f : 0.0f, other == plane ? 0.0f : 1.0f);
        IDirect3DDevice9_SetRenderState(device, D3DRS_CLIPPLANEENABLE, 1u << plane);
        draw(device, quad, sizeof(*quad));
        check_halves(device, copy, cut, DRAWN);
        IDirect3DDevice9_SetRenderState(device, D3DRS_CLIPPLANEENABLE, all);
        draw(device, quad, sizeof(*quad));
        check_halves(device, copy, cut, DRAWN);
        IDirect3DDevice9_SetRenderState(device, D3DRS_CLIPPLANEENABLE, all & ~(1u << plane));
        draw(device, quad, sizeof(*quad));
        check_halves(device, copy, DRAWN, DRAWN);
        winetest_pop_context();
    }
    IDirect3DDevice9_SetRenderState(device, D3DRS_CLIPPLANEENABLE, 0);
}

static void test_transformed(IDirect3DDevice9 *device, IDirect3DSurface9 *copy, UINT planes)
{
    UINT plane;

    IDirect3DDevice9_SetVertexShader(device, NULL);
    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
    for (plane = 0; plane < planes; plane++)
    {
        winetest_push_context("transformed after plane %u", plane);
        set_plane(device, plane, 0.0f, 0.0f);
        draw(device, screen_quad, sizeof(*screen_quad));
        check_halves(device, copy, DRAWN, DRAWN);
        winetest_pop_context();
    }
}

static void test_processing_switch(IDirect3DDevice9 *device, IDirect3DSurface9 *copy)
{
    UINT round;
    HRESULT hr;

    IDirect3DDevice9_SetFVF(device, D3DFVF_XYZ | D3DFVF_DIFFUSE);
    for (round = 0; round < 6; round++)
    {
        winetest_push_context("switch %u", round);
        hr = IDirect3DDevice9_SetSoftwareVertexProcessing(device, !(round & 1));
        ok(hr == D3D_OK, "SetSoftwareVertexProcessing: %#lx\n", hr);
        draw(device, quad, sizeof(*quad));
        check_halves(device, copy, DRAWN, DRAWN);
        winetest_pop_context();
    }
}

START_TEST(clip_planes)
{
    static const struct { DWORD flags; BOOL software; const char *name; } modes[] =
    {
        { D3DCREATE_HARDWARE_VERTEXPROCESSING, FALSE, "hardware" },
        { D3DCREATE_SOFTWARE_VERTEXPROCESSING, TRUE, "software" },
        { D3DCREATE_MIXED_VERTEXPROCESSING, FALSE, "mixed hardware" },
        { D3DCREATE_MIXED_VERTEXPROCESSING, TRUE, "mixed software" },
    };
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DVertexShader9 *shader;
    IDirect3DDevice9 *device;
    IDirect3DSurface9 *copy;
    IDirect3D9 *d3d;
    D3DCAPS9 caps;
    HWND window;
    HRESULT hr;
    UINT i;

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;
    window = CreateWindowW(L"static", L"clip planes", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
    for (i = 0; i < ARRAYSIZE(modes); i++)
    {
        winetest_push_context("%s", modes[i].name);
        memset(&parameters, 0, sizeof(parameters));
        parameters.Windowed = TRUE;
        parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
        parameters.hDeviceWindow = window;
        parameters.BackBufferWidth = parameters.BackBufferHeight = SIZE;
        parameters.BackBufferFormat = D3DFMT_A8R8G8B8;
        device = NULL;
        hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, modes[i].flags, &parameters, &device);
        ok(hr == D3D_OK, "CreateDevice: %#lx\n", hr);
        if (!device)
        {
            winetest_pop_context();
            continue;
        }
        if (modes[i].flags == D3DCREATE_MIXED_VERTEXPROCESSING)
            IDirect3DDevice9_SetSoftwareVertexProcessing(device, modes[i].software);
        hr = IDirect3DDevice9_GetDeviceCaps(device, &caps);
        ok(hr == D3D_OK, "GetDeviceCaps: %#lx\n", hr);
        trace("%lu clip planes\n", caps.MaxUserClipPlanes);
        ok(caps.MaxUserClipPlanes >= 1 && caps.MaxUserClipPlanes <= 8, "%lu clip planes\n", caps.MaxUserClipPlanes);
        copy = NULL;
        hr = IDirect3DDevice9_CreateOffscreenPlainSurface(device, SIZE, SIZE, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &copy, NULL);
        ok(hr == D3D_OK, "CreateOffscreenPlainSurface: %#lx\n", hr);
        IDirect3DDevice9_SetRenderState(device, D3DRS_LIGHTING, FALSE);
        IDirect3DDevice9_SetRenderState(device, D3DRS_CULLMODE, D3DCULL_NONE);

        winetest_push_context("fixed function");
        test_planes(device, copy, caps.MaxUserClipPlanes);
        winetest_pop_context();
        hr = IDirect3DDevice9_CreateVertexShader(device, shader_code, &shader);
        ok(hr == D3D_OK, "CreateVertexShader: %#lx\n", hr);
        if (hr == D3D_OK)
        {
            winetest_push_context("shader");
            IDirect3DDevice9_SetVertexShader(device, shader);
            test_planes(device, copy, caps.MaxUserClipPlanes);
            winetest_pop_context();
            IDirect3DDevice9_SetVertexShader(device, NULL);
            IDirect3DVertexShader9_Release(shader);
        }
        test_transformed(device, copy, caps.MaxUserClipPlanes);
        if (modes[i].flags == D3DCREATE_MIXED_VERTEXPROCESSING)
            test_processing_switch(device, copy);
        IDirect3DSurface9_Release(copy);
        IDirect3DDevice9_Release(device);
        winetest_pop_context();
    }
    DestroyWindow(window);
    IDirect3D9_Release(d3d);
}
