/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the lighting and visibility rules of the devices before Direct3D 7
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <wine/test.h>
#include <ddraw.h>
#include <d3d.h>

static IDirect3D3 *d3d;
static IDirect3DDevice3 *device;
static IDirect3DViewport3 *viewport;

static D3DMATRIX matrix(float scale, float x, float y, float z)
{
    D3DMATRIX m;

    memset(&m, 0, sizeof(m));
    m._11 = m._22 = m._33 = scale;
    m._41 = x;
    m._42 = y;
    m._43 = z;
    m._44 = 1.0f;
    return m;
}

static void set_transforms(D3DMATRIX world, D3DMATRIX view, D3DMATRIX projection)
{
    HRESULT hr;

    hr = IDirect3DDevice3_SetTransform(device, D3DTRANSFORMSTATE_WORLD, &world);
    ok(hr == D3D_OK, "SetTransform returned %#lx\n", hr);
    hr = IDirect3DDevice3_SetTransform(device, D3DTRANSFORMSTATE_VIEW, &view);
    ok(hr == D3D_OK, "SetTransform returned %#lx\n", hr);
    hr = IDirect3DDevice3_SetTransform(device, D3DTRANSFORMSTATE_PROJECTION, &projection);
    ok(hr == D3D_OK, "SetTransform returned %#lx\n", hr);
}

static void test_sphere_visibility(void)
{
    static const struct
    {
        float world, projection, x, y, z, radius;
        DWORD visibility;
    }
    tests[] =
    {
        { 1, 1, 0.0f, 0.0f, 0.5f, 0.25f, 0x1401 },
        { 1, 1, 0.0f, 0.0f, 0.5f, 0.75f, 0x1555 },
        { 1, 1, 0.0f, 0.0f, 0.3f, 0.1f, 0x0401 },
        { 1, 1, 0.0f, 0.0f, 0.3f, 0.3f, 0x1401 },
        { 1, 1, -1.0f, -1.0f, 0.5f, 1.0f, 0x1505 },
        { 1, 1, -1.0f, -1.0f, 0.5f, 1.75f, 0x1555 },
        { 1, 1, 0.5f, 0.0f, 0.5f, 0.25f, 0x1411 },
        { 1, 1, 0.5f, 0.0f, 0.5f, 0.75f, 0x1551 },
        { 1, 1, 0.0f, 0.0f, 2.0f, 0.25f, 0x2002 },
        { 1, 1, 0.0f, 0.0f, 2.0f, 0.75f, 0x2156 },
        { 1, 1, 0.0f, 0.0f, 2.0f, 1.25f, 0x1155 },
        { 1, 1, -3.0f, 0.0f, 0.5f, 0.25f, 0x140a },
        { 1, 1, -3.0f, 0.0f, 0.5f, 1.0f, 0x154a },
        { 1, 1, -3.0f, 0.0f, 0.5f, 3.0f, 0x1545 },
        { 1, 2, 0.5f, 0.25f, 0.5f, 0.125f, 0x1451 },
        { 1, 2, 0.5f, 0.25f, 0.5f, 0.375f, 0x1551 },
        { 2, 1, 0.5f, 0.25f, 0.5f, 0.125f, 0x1451 },
        { 2, 1, -1.0f, -1.0f, 0.5f, 0.25f, 0x160a },
    };
    D3DVECTOR center;
    DWORD visibility;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        D3DVALUE radius = tests[i].radius;

        set_transforms(matrix(tests[i].world, 0, 0, 0), matrix(1, 0, 0, 0), matrix(tests[i].projection, 0, 0, 0));
        center.x = tests[i].x;
        center.y = tests[i].y;
        center.z = tests[i].z;
        visibility = 0xdeadbeef;
        hr = IDirect3DDevice3_ComputeSphereVisibility(device, &center, &radius, 1, 0, &visibility);
        ok(hr == D3D_OK, "Test %u: got %#lx\n", i, hr);
        ok(visibility == tests[i].visibility, "Test %u: got %#lx, expected %#lx\n", i, visibility, tests[i].visibility);
    }
}

static BOOL near_color(DWORD a, DWORD b)
{
    UINT shift;

    for (shift = 0; shift < 32; shift += 8)
        if (abs((int)((a >> shift) & 0xff) - (int)((b >> shift) & 0xff)) > 1)
            return FALSE;
    return TRUE;
}

static void test_lighting(void)
{
    static const struct { float position[3], normal[3]; } vertices[] =
    {
        { { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, -1.0f } },
        { { 0.5f, 0.0f, 1.0f }, { 0.0f, 0.0f, -1.0f } },
        { { 0.0f, -0.5f, 1.0f }, { 0.0f, 0.0f, -1.0f } },
        { { 0.0f, 0.0f, 0.5f }, { 0.0f, 0.0f, -1.0f } },
    };
    static const struct
    {
        const char *name;
        D3DLIGHTTYPE type;
        float x, z, range, attenuation[3], power, world_x, world_z, view_x;
        DWORD colors[8];
    }
    tests[] =
    {
        { "constant", D3DLIGHT_POINT, 0, 0, 2, { 1, 0, 0 }, 30, 0, 0, 0,
          { 0x80ffff00, 0x00ff0000, 0x80e4e400, 0x00090000, 0x80e4e400, 0x00090000, 0x80ffff00, 0x00ff0000 } },
        { "half constant", D3DLIGHT_POINT, 0, 0, 2, { 0.5f, 0, 0 }, 30, 0, 0, 0,
          { 0x80808000, 0x00800000, 0x80727200, 0x00040000, 0x80727200, 0x00040000, 0x80808000, 0x00800000 } },
        { "linear", D3DLIGHT_POINT, 0, 0, 2, { 0, 1, 0 }, 30, 0, 0, 0,
          { 0x80808000, 0x00800000, 0x80656500, 0x00040000, 0x80656500, 0x00040000, 0x80bfbf00, 0x00bf0000 } },
        { "quadratic", D3DLIGHT_POINT, 0, 0, 2, { 0, 0, 1 }, 30, 0, 0, 0,
          { 0x80404000, 0x00400000, 0x802c2c00, 0x00020000, 0x802c2c00, 0x00020000, 0x808f8f00, 0x008f0000 } },
        { "negative", D3DLIGHT_POINT, 0, 0, 2, { 0, 0, -1 }, 30, 0, 0, 0,
          { 0x80000000, 0, 0x80000000, 0, 0x80000000, 0, 0x80000000, 0 } },
        { "no attenuation", D3DLIGHT_POINT, 0, 0, 2, { 0, 0, 0 }, 30, 0, 0, 0,
          { 0x80000000, 0, 0x80000000, 0, 0x80000000, 0, 0x80000000, 0 } },
        { "no power", D3DLIGHT_POINT, 0, 0, 2, { 1, 0, 0 }, 0, 0, 0, 0,
          { 0x80ffff00, 0, 0x80e4e400, 0, 0x80e4e400, 0, 0x80ffff00, 0 } },
        { "power one", D3DLIGHT_POINT, 0, 0, 2, { 1, 0, 0 }, 1, 0, 0, 0,
          { 0x80ffff00, 0x00ff0000, 0x80e4e400, 0x00e40000, 0x80e4e400, 0x00e40000, 0x80ffff00, 0x00ff0000 } },
        { "out of range", D3DLIGHT_POINT, 0, 0, 1.05f, { 1, 0, 0 }, 1, 0, 0, 0,
          { 0x80ffff00, 0x00ff0000, 0x80000000, 0, 0x80000000, 0, 0x80ffff00, 0x00ff0000 } },
        { "no range", D3DLIGHT_POINT, 0, 0, 0, { 1, 0, 0 }, 1, 0, 0, 0,
          { 0x80000000, 0, 0x80000000, 0, 0x80000000, 0, 0x80000000, 0 } },
        { "parallel point", D3DLIGHT_PARALLELPOINT, 0.5f, -1, 0.1f, { 0, 0, 0 }, 30, 0, 0, 0,
          { 0x80e4e400, 0x00710000, 0x80e4e400, 0x00ff0000, 0x80e4e400, 0x002c0000, 0x80e4e400, 0x00710000 } },
        { "parallel point, moved object", D3DLIGHT_PARALLELPOINT, 0.5f, -1, 2, { 0.5f, 0, 0 }, 30, 0, 0.25f, 0,
          { 0x80eded00, 0x00940000, 0x80eded00, 0x00ff0000, 0x80eded00, 0x00510000, 0x80eded00, 0x00940000 } },
        { "parallel point, moved view", D3DLIGHT_PARALLELPOINT, 0.5f, -1, 2, { 0.5f, 0, 0 }, 30, 0, 0, 1,
          { 0x80e4e400, 0x00ad0000, 0x80e4e400, 0x005c0000, 0x80e4e400, 0x00630000, 0x80e4e400, 0x00350000 } },
    };
    IDirect3DVertexBuffer *source, *result;
    IDirect3DMaterial3 *material;
    D3DVERTEXBUFFERDESC desc;
    D3DMATERIALHANDLE handle;
    D3DMATERIAL properties;
    IDirect3DLight *light;
    D3DLIGHT2 data;
    DWORD *colors;
    HRESULT hr;
    UINT i, j;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwNumVertices = ARRAY_SIZE(vertices);
    desc.dwFVF = D3DFVF_XYZ | D3DFVF_NORMAL;
    hr = IDirect3D3_CreateVertexBuffer(d3d, &desc, &source, 0, NULL);
    ok(hr == D3D_OK, "CreateVertexBuffer returned %#lx\n", hr);
    desc.dwFVF = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR;
    hr = IDirect3D3_CreateVertexBuffer(d3d, &desc, &result, 0, NULL);
    ok(hr == D3D_OK, "CreateVertexBuffer returned %#lx\n", hr);
    hr = IDirect3DVertexBuffer_Lock(source, 0, (void **)&colors, NULL);
    ok(hr == D3D_OK, "Lock returned %#lx\n", hr);
    memcpy(colors, vertices, sizeof(vertices));
    IDirect3DVertexBuffer_Unlock(source);
    IDirect3DDevice3_SetRenderState(device, D3DRENDERSTATE_SPECULARENABLE, TRUE);

    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        set_transforms(matrix(1, tests[i].world_x, 0, tests[i].world_z), matrix(1, tests[i].view_x, 0, 0),
                       matrix(1, 0, 0, 0));

        hr = IDirect3D3_CreateMaterial(d3d, &material, NULL);
        ok(hr == D3D_OK, "CreateMaterial returned %#lx\n", hr);
        memset(&properties, 0, sizeof(properties));
        properties.dwSize = sizeof(properties);
        properties.diffuse.r = properties.diffuse.g = 1.0f;
        properties.diffuse.a = 0.5f;
        properties.specular.r = 1.0f;
        properties.specular.a = 0.5f;
        properties.power = tests[i].power;
        hr = IDirect3DMaterial3_SetMaterial(material, &properties);
        ok(hr == D3D_OK, "SetMaterial returned %#lx\n", hr);
        hr = IDirect3DMaterial3_GetHandle(material, device, &handle);
        ok(hr == D3D_OK, "GetHandle returned %#lx\n", hr);
        hr = IDirect3DDevice3_SetLightState(device, D3DLIGHTSTATE_MATERIAL, handle);
        ok(hr == D3D_OK, "SetLightState returned %#lx\n", hr);

        hr = IDirect3D3_CreateLight(d3d, &light, NULL);
        ok(hr == D3D_OK, "CreateLight returned %#lx\n", hr);
        memset(&data, 0, sizeof(data));
        data.dwSize = sizeof(data);
        data.dltType = tests[i].type;
        data.dcvColor.r = data.dcvColor.g = data.dcvColor.b = 1.0f;
        data.dvPosition.x = tests[i].x;
        data.dvPosition.z = tests[i].z;
        data.dvRange = tests[i].range;
        data.dvAttenuation0 = tests[i].attenuation[0];
        data.dvAttenuation1 = tests[i].attenuation[1];
        data.dvAttenuation2 = tests[i].attenuation[2];
        data.dwFlags = D3DLIGHT_ACTIVE;
        hr = IDirect3DLight_SetLight(light, (D3DLIGHT *)&data);
        ok(hr == D3D_OK, "SetLight returned %#lx\n", hr);
        hr = IDirect3DViewport3_AddLight(viewport, light);
        ok(hr == D3D_OK, "AddLight returned %#lx\n", hr);

        hr = IDirect3DVertexBuffer_ProcessVertices(result, D3DVOP_TRANSFORM | D3DVOP_LIGHT, 0, ARRAY_SIZE(vertices),
                                                   source, 0, device, 0);
        ok(hr == D3D_OK, "%s: ProcessVertices returned %#lx\n", tests[i].name, hr);
        hr = IDirect3DVertexBuffer_Lock(result, 0, (void **)&colors, NULL);
        ok(hr == D3D_OK, "Lock returned %#lx\n", hr);
        for (j = 0; j < ARRAY_SIZE(vertices); ++j)
        {
            ok(near_color(colors[j * 6 + 4], tests[i].colors[j * 2]), "%s: vertex %u has diffuse %#lx, expected %#lx\n",
               tests[i].name, j, colors[j * 6 + 4], tests[i].colors[j * 2]);
            ok(near_color(colors[j * 6 + 5], tests[i].colors[j * 2 + 1]),
               "%s: vertex %u has specular %#lx, expected %#lx\n", tests[i].name, j, colors[j * 6 + 5],
               tests[i].colors[j * 2 + 1]);
        }
        IDirect3DVertexBuffer_Unlock(result);

        IDirect3DViewport3_DeleteLight(viewport, light);
        IDirect3DLight_Release(light);
        IDirect3DDevice3_SetLightState(device, D3DLIGHTSTATE_MATERIAL, 0);
        IDirect3DMaterial3_Release(material);
    }
    IDirect3DVertexBuffer_Release(source);
    IDirect3DVertexBuffer_Release(result);
}

static void test_light_matrices(void)
{
    static const D3DMATRIX worlds[] =
    {
        { 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1 },
        { 2, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, .1f, 0, 0, 1 },
        { 1, 0, 0, 0, 0, 1, 0, 0, .5f, 0, 1, 0, 0, 0, 0, 1 },
        { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, .5f, 1 },
        { 0, 0, 1, 0, 0, 1, 0, 0, -1, 0, 0, 0, .1f, .2f, .3f, 1 },
    };
    static const struct { D3DLIGHTTYPE type; BOOL moved, linear; BYTE colors[ARRAY_SIZE(worlds)][4]; } tests[] =
    {
        { D3DLIGHT_DIRECTIONAL, TRUE, FALSE,
          { { 0x92, 0x02, 0xb9, 0x00 }, { 0x92, 0x0a, 0xb9, 0x00 }, { 0x91, 0x0c, 0xbc, 0x00 },
            { 0x54, 0x24, 0x00, 0x00 }, { 0x10, 0x00, 0x00, 0x00 } } },
        { D3DLIGHT_POINT, FALSE, FALSE,
          { { 0x9e, 0x04, 0xa4, 0x00 }, { 0x9c, 0x04, 0xb0, 0x00 }, { 0x9b, 0x08, 0xb1, 0x00 },
            { 0x64, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00 } } },
        { D3DLIGHT_POINT, TRUE, FALSE,
          { { 0x9e, 0x0c, 0xa4, 0x00 }, { 0x9c, 0x0f, 0xb0, 0x00 }, { 0x9b, 0x18, 0xb1, 0x00 },
            { 0x64, 0x1d, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00 } } },
        { D3DLIGHT_POINT, FALSE, TRUE,
          { { 0x78, 0x03, 0x66, 0x00 }, { 0x69, 0x03, 0x68, 0x00 }, { 0x60, 0x05, 0x61, 0x00 },
            { 0x52, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00 } } },
        { D3DLIGHT_SPOT, FALSE, FALSE,
          { { 0x9c, 0x04, 0x9f, 0x00 }, { 0x9b, 0x04, 0xb0, 0x00 }, { 0x9b, 0x08, 0xb1, 0x00 },
            { 0x62, 0x00, 0x00, 0x00 }, { 0x00, 0x00, 0x00, 0x00 } } },
        { D3DLIGHT_PARALLELPOINT, TRUE, FALSE,
          { { 0x9c, 0x13, 0xb2, 0x00 }, { 0x9c, 0x1c, 0xb5, 0x00 }, { 0x9a, 0x1b, 0xb6, 0x00 },
            { 0x64, 0x1d, 0x00, 0x00 }, { 0x0d, 0x00, 0x00, 0x00 } } },
    };
    static const float in[] = { .2f, .1f, .5f, .3f, .5f, .6f, 0, 0, .25f, 0, 0, 1 };
    IDirect3DVertexBuffer *source, *result;
    IDirect3DMaterial3 *material;
    D3DVERTEXBUFFERDESC desc;
    D3DMATERIALHANDLE handle;
    D3DMATERIAL properties;
    IDirect3DLight *light;
    D3DLIGHT2 data;
    DWORD *colors;
    HRESULT hr;
    UINT i, j, k;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwCaps = D3DVBCAPS_SYSTEMMEMORY;
    desc.dwNumVertices = 2;
    desc.dwFVF = D3DFVF_XYZ | D3DFVF_NORMAL;
    hr = IDirect3D3_CreateVertexBuffer(d3d, &desc, &source, 0, NULL);
    ok(hr == D3D_OK, "CreateVertexBuffer returned %#lx\n", hr);
    desc.dwFVF = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_SPECULAR;
    hr = IDirect3D3_CreateVertexBuffer(d3d, &desc, &result, 0, NULL);
    ok(hr == D3D_OK, "CreateVertexBuffer returned %#lx\n", hr);
    hr = IDirect3DVertexBuffer_Lock(source, 0, (void **)&colors, NULL);
    ok(hr == D3D_OK, "Lock returned %#lx\n", hr);
    memcpy(colors, in, sizeof(in));
    IDirect3DVertexBuffer_Unlock(source);

    hr = IDirect3D3_CreateMaterial(d3d, &material, NULL);
    ok(hr == D3D_OK, "CreateMaterial returned %#lx\n", hr);
    memset(&properties, 0, sizeof(properties));
    properties.dwSize = sizeof(properties);
    properties.diffuse.b = properties.diffuse.a = properties.specular.b = 1.0f;
    properties.power = 2.0f;
    hr = IDirect3DMaterial3_SetMaterial(material, &properties);
    ok(hr == D3D_OK, "SetMaterial returned %#lx\n", hr);
    hr = IDirect3DMaterial3_GetHandle(material, device, &handle);
    ok(hr == D3D_OK, "GetHandle returned %#lx\n", hr);
    hr = IDirect3DDevice3_SetLightState(device, D3DLIGHTSTATE_MATERIAL, handle);
    ok(hr == D3D_OK, "SetLightState returned %#lx\n", hr);
    IDirect3DDevice3_SetRenderState(device, D3DRENDERSTATE_SPECULARENABLE, TRUE);

    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        hr = IDirect3D3_CreateLight(d3d, &light, NULL);
        ok(hr == D3D_OK, "CreateLight returned %#lx\n", hr);
        memset(&data, 0, sizeof(data));
        data.dwSize = sizeof(data);
        data.dltType = tests[i].type;
        data.dcvColor.r = data.dcvColor.g = data.dcvColor.b = 0.8f;
        data.dvPosition.x = 1.0f;
        data.dvPosition.y = 0.5f;
        data.dvPosition.z = 2.0f;
        data.dvDirection.x = -0.4f;
        data.dvDirection.y = -0.1f;
        data.dvDirection.z = -0.9f;
        data.dvRange = 5.0f;
        data.dvAttenuation0 = tests[i].linear ? 0.0f : 1.0f;
        data.dvAttenuation1 = tests[i].linear ? 1.0f : 0.0f;
        data.dvTheta = 0.3f;
        data.dvPhi = 2.5f;
        data.dvFalloff = 1.0f;
        data.dwFlags = D3DLIGHT_ACTIVE;
        hr = IDirect3DLight_SetLight(light, (D3DLIGHT *)&data);
        ok(hr == D3D_OK, "SetLight returned %#lx\n", hr);
        hr = IDirect3DViewport3_AddLight(viewport, light);
        ok(hr == D3D_OK, "AddLight returned %#lx\n", hr);
        for (j = 0; j < ARRAY_SIZE(worlds); ++j)
        {
            set_transforms(worlds[j], tests[i].moved ? matrix(1, 0.3f, 0, 1) : matrix(1, 0, 0, 0), matrix(1, 0, 0, 0));
            hr = IDirect3DVertexBuffer_ProcessVertices(result, D3DVOP_TRANSFORM | D3DVOP_LIGHT, 0, 2, source, 0,
                                                       device, 0);
            ok(hr == D3D_OK, "ProcessVertices returned %#lx\n", hr);
            hr = IDirect3DVertexBuffer_Lock(result, 0, (void **)&colors, NULL);
            ok(hr == D3D_OK, "Lock returned %#lx\n", hr);
            for (k = 0; k < 4; ++k)
            {
                DWORD color = colors[(k / 2) * 6 + 4 + k % 2] & 0xff;
                ok(near_color(color, tests[i].colors[j][k]), "Light %u matrix %u: value %u is %#lx, expected %#x\n",
                   i, j, k, color, tests[i].colors[j][k]);
            }
            IDirect3DVertexBuffer_Unlock(result);
        }
        IDirect3DViewport3_DeleteLight(viewport, light);
        IDirect3DLight_Release(light);
    }
    IDirect3DDevice3_SetLightState(device, D3DLIGHTSTATE_MATERIAL, 0);
    IDirect3DMaterial3_Release(material);
    IDirect3DVertexBuffer_Release(source);
    IDirect3DVertexBuffer_Release(result);
}

static void test_material_handles(void)
{
    IDirect3DMaterial3 *material;
    D3DMATERIALHANDLE first = 0, second = 0;
    HRESULT hr;

    hr = IDirect3D3_CreateMaterial(d3d, &material, NULL);
    ok(hr == D3D_OK, "CreateMaterial returned %#lx\n", hr);
    hr = IDirect3DMaterial3_GetHandle(material, device, &first);
    ok(hr == D3D_OK, "GetHandle returned %#lx\n", hr);
    hr = IDirect3DMaterial3_GetHandle(material, device, &second);
    ok(hr == D3D_OK, "GetHandle returned %#lx\n", hr);
    ok(first && first == second, "Got handles %#lx and %#lx\n", first, second);
    IDirect3DMaterial3_Release(material);
}

static void test_scaled_viewport(IDirectDrawSurface4 *target)
{
    D3DMATRIX world = matrix(1, 1, 0, 0), view = matrix(2, 0, 0, 0), projection = matrix(1, 0, 1, 0);
    RECT found = { 640, 480, 0, 0 };
    DDSURFACEDESC2 desc;
    D3DLVERTEX quad[4];
    D3DVIEWPORT data;
    DDBLTFX fx;
    HRESULT hr;
    LONG x, y;
    UINT i;

    memset(&fx, 0, sizeof(fx));
    fx.dwSize = sizeof(fx);
    fx.dwFillColor = 0x0000ff;
    hr = IDirectDrawSurface4_Blt(target, NULL, NULL, NULL, DDBLT_COLORFILL | DDBLT_WAIT, &fx);
    ok(hr == DD_OK, "Blt returned %#lx\n", hr);
    memset(&data, 0, sizeof(data));
    data.dwSize = sizeof(data);
    data.dwX = data.dwY = 20;
    data.dwWidth = 200;
    data.dwHeight = 400;
    data.dvScaleX = 20.0f;
    data.dvScaleY = 50.0f;
    data.dvMaxX = data.dvMaxY = 256.0f;
    data.dvMaxZ = 1.0f;
    hr = IDirect3DViewport3_SetViewport(viewport, &data);
    ok(hr == D3D_OK, "SetViewport returned %#lx\n", hr);
    set_transforms(world, view, projection);

    memset(quad, 0, sizeof(quad));
    for (i = 0; i < ARRAY_SIZE(quad); ++i)
    {
        quad[i].x = (i & 2) ? 0.5f : -0.75f;
        quad[i].y = (i & 1) ? 0.25f : -0.5f;
        quad[i].color = 0xffff0000;
    }
    IDirect3DDevice3_SetRenderState(device, D3DRENDERSTATE_CULLMODE, D3DCULL_NONE);
    hr = IDirect3DDevice3_BeginScene(device);
    ok(hr == D3D_OK, "BeginScene returned %#lx\n", hr);
    hr = IDirect3DDevice3_DrawPrimitive(device, D3DPT_TRIANGLESTRIP, D3DFVF_LVERTEX, quad, 4, 0);
    ok(hr == D3D_OK, "DrawPrimitive returned %#lx\n", hr);
    hr = IDirect3DDevice3_EndScene(device);
    ok(hr == D3D_OK, "EndScene returned %#lx\n", hr);

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    hr = IDirectDrawSurface4_Lock(target, NULL, &desc, DDLOCK_WAIT | DDLOCK_READONLY, NULL);
    ok(hr == DD_OK, "Lock returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    for (y = 0; y < 480; ++y)
        for (x = 0; x < 640; ++x)
            if ((((DWORD *)((BYTE *)desc.lpSurface + y * desc.lPitch))[x] & 0xffffff) == 0xff0000)
            {
                found.left = min(found.left, x);
                found.top = min(found.top, y);
                found.right = max(found.right, x + 1);
                found.bottom = max(found.bottom, y + 1);
            }
    IDirectDrawSurface4_Unlock(target, NULL);
    ok(abs(found.left - 130) <= 1 && abs(found.top - 145) <= 1 && abs(found.right - 180) <= 1 &&
       abs(found.bottom - 220) <= 1, "The quad covers %s\n", wine_dbgstr_rect(&found));
}

static void test_light_validation(void)
{
    static const D3DVECTOR forward = { { 0.0f }, { 0.0f }, { 1.0f } };
    D3DLIGHT2 light, stored;
    IDirect3DLight *object;
    HRESULT hr, expected;
    UINT type, aimed;

    for (aimed = 0; aimed < 2; ++aimed)
    {
        for (type = 0; type < 7; ++type)
        {
            hr = IDirect3D3_CreateLight(d3d, &object, NULL);
            ok(hr == D3D_OK, "CreateLight returned %#lx\n", hr);
            memset(&stored, 0xcc, sizeof(stored));
            stored.dwSize = sizeof(stored);
            hr = IDirect3DLight_GetLight(object, (D3DLIGHT *)&stored);
            ok(hr == D3D_OK, "GetLight on a new light returned %#lx\n", hr);
            ok((DWORD)stored.dltType == 0xcccccccc, "A new light has type %#x\n", stored.dltType);

            memset(&light, 0, sizeof(light));
            light.dwSize = sizeof(D3DLIGHT2);
            light.dltType = type;
            if (aimed)
                light.dvDirection = forward;
            expected = DDERR_INVALIDPARAMS;
            if (type == D3DLIGHT_POINT || type == D3DLIGHT_PARALLELPOINT ||
                (aimed && (type == D3DLIGHT_SPOT || type == D3DLIGHT_DIRECTIONAL)))
                expected = D3D_OK;
            hr = IDirect3DLight_SetLight(object, (D3DLIGHT *)&light);
            ok(hr == expected, "Type %u, direction %u: SetLight returned %#lx\n", type, aimed, hr);

            light.dwSize = sizeof(D3DLIGHT);
            hr = IDirect3DLight_SetLight(object, (D3DLIGHT *)&light);
            ok(hr == D3D_OK, "Type %u, direction %u: SetLight with D3DLIGHT returned %#lx\n", type, aimed, hr);
            hr = IDirect3DLight_GetLight(object, (D3DLIGHT *)&stored);
            ok(hr == D3D_OK, "GetLight returned %#lx\n", hr);
            ok(stored.dwSize == sizeof(D3DLIGHT), "GetLight stored size %lu\n", stored.dwSize);
            ok(stored.dltType == type, "GetLight stored type %u, not %u\n", stored.dltType, type);
            ok(stored.dwFlags == 0xcccccccc, "GetLight stored flags %#lx\n", stored.dwFlags);

            light.dwSize = sizeof(D3DLIGHT) - 4;
            hr = IDirect3DLight_SetLight(object, (D3DLIGHT *)&light);
            ok(hr == DDERR_INVALIDPARAMS, "SetLight with a short size returned %#lx\n", hr);
            light.dwSize = sizeof(D3DLIGHT2) + 4;
            hr = IDirect3DLight_SetLight(object, (D3DLIGHT *)&light);
            ok(hr == DDERR_INVALIDPARAMS, "SetLight with a long size returned %#lx\n", hr);
            hr = IDirect3DLight_GetLight(object, (D3DLIGHT *)&light);
            ok(hr == DDERR_INVALIDPARAMS, "GetLight with a long size returned %#lx\n", hr);
            IDirect3DLight_Release(object);
        }
    }
}

struct device_descriptions
{
    const GUID *guid;
    D3DDEVICEDESC hal, hel;
    UINT found;
};

static HRESULT CALLBACK store_descriptions(GUID *guid, LPSTR description, LPSTR name, LPD3DDEVICEDESC hal,
                                           LPD3DDEVICEDESC hel, LPVOID context)
{
    struct device_descriptions *store = context;

    if (!IsEqualGUID(guid, store->guid))
        return D3DENUMRET_OK;
    store->hal = *hal;
    store->hel = *hel;
    ++store->found;
    return D3DENUMRET_OK;
}

static HRESULT CALLBACK count_depth_formats(LPDDPIXELFORMAT format, LPVOID context)
{
    ++*(UINT *)context;
    return D3DENUMRET_OK;
}

static void test_device_identifiers(IDirectDraw4 *ddraw)
{
    static const struct
    {
        const GUID *guid;
        HRESULT hr, depth_hr;
        BOOL depth, software;
    }
    devices[] =
    {
        { &IID_IDirect3DHALDevice, D3D_OK, D3D_OK, TRUE, FALSE },
        { &IID_IDirect3DRGBDevice, D3D_OK, D3D_OK, TRUE, TRUE },
        { &IID_IDirect3DMMXDevice, D3D_OK, D3D_OK, TRUE, TRUE },
        { &IID_IDirect3DRampDevice, DDERR_INVALIDPARAMS, D3D_OK, TRUE },
        { &IID_IDirect3DRefDevice, E_NOINTERFACE, D3D_OK, FALSE },
        { &IID_IDirect3DNullDevice, E_NOINTERFACE, D3D_OK, FALSE },
        { &IID_IDirect3DTnLHalDevice, DDERR_INVALIDPARAMS, DDERR_INVALIDPARAMS, FALSE },
        { &IID_IUnknown, DDERR_INVALIDPARAMS, DDERR_INVALIDPARAMS, FALSE },
    };
    struct device_descriptions listed;
    IDirectDrawSurface4 *surface;
    IDirect3DDevice3 *created;
    D3DDEVICEDESC hal, hel;
    DDSURFACEDESC2 desc;
    UINT i, depth;
    HRESULT hr;

    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = desc.dwHeight = 64;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE | DDSCAPS_VIDEOMEMORY;
    hr = IDirectDraw4_CreateSurface(ddraw, &desc, &surface, NULL);
    ok(hr == DD_OK, "CreateSurface returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(devices); ++i)
    {
        depth = 0;
        hr = IDirect3D3_EnumZBufferFormats(d3d, devices[i].guid, count_depth_formats, &depth);
        ok(hr == devices[i].depth_hr, "Device %u: EnumZBufferFormats returned %#lx\n", i, hr);
        ok(!depth == !devices[i].depth, "Device %u: %u depth formats\n", i, depth);

        created = NULL;
        hr = IDirect3D3_CreateDevice(d3d, devices[i].guid, surface, &created, NULL);
        ok(hr == devices[i].hr, "Device %u: CreateDevice returned %#lx\n", i, hr);
        if (FAILED(hr))
            continue;
        memset(&hal, 0, sizeof(hal));
        memset(&hel, 0, sizeof(hel));
        hal.dwSize = hel.dwSize = sizeof(hal);
        hr = IDirect3DDevice3_GetCaps(created, &hal, &hel);
        ok(hr == D3D_OK, "Device %u: GetCaps returned %#lx\n", i, hr);
        ok(hal.dwFlags == (devices[i].software ? 0 : 0x1e3), "Device %u: hardware flags %#lx\n", i, hal.dwFlags);
        ok(hal.dpcTriCaps.dwTextureBlendCaps == (devices[i].software ? 0 : 0xcf), "Device %u: hardware blend caps %#lx\n",
           i, hal.dpcTriCaps.dwTextureBlendCaps);
        ok((hal.dwDevCaps == 0) == devices[i].software, "Device %u: hardware device caps %#lx\n", i, hal.dwDevCaps);
        ok(hel.dwFlags == (devices[i].software ? 0x7ff : 0x1f), "Device %u: software flags %#lx\n", i, hel.dwFlags);
        ok(hel.dwDevCaps == (devices[i].software ? 0x551 : 1), "Device %u: software device caps %#lx\n", i, hel.dwDevCaps);
        ok(hel.dpcTriCaps.dwTextureBlendCaps == (devices[i].software ? 0xcf : 0), "Device %u: software blend caps %#lx\n",
           i, hel.dpcTriCaps.dwTextureBlendCaps);

        memset(&listed, 0, sizeof(listed));
        listed.guid = devices[i].guid;
        hr = IDirect3D3_EnumDevices(d3d, store_descriptions, &listed);
        ok(hr == D3D_OK, "EnumDevices returned %#lx\n", hr);
        if (listed.found)
        {
            ok(listed.hal.dwFlags == hal.dwFlags, "Device %u: listed flags %#lx\n", i, listed.hal.dwFlags);
            ok(listed.hel.dwFlags == hel.dwFlags, "Device %u: listed software flags %#lx\n", i, listed.hel.dwFlags);
            ok(listed.hal.dwDevCaps == hal.dwDevCaps, "Device %u: listed caps %#lx, %#lx\n", i, listed.hal.dwDevCaps,
               hal.dwDevCaps);
        }
        ok(IDirect3DDevice3_Release(created) == 0, "Device %u has references left\n", i);
    }
    IDirectDrawSurface4_Release(surface);
}

struct kept_names
{
    UINT count;
    GUID *guid[8];
    char *description[8];
    char *name[8];
    char description_text[8][128];
    char name_text[8][64];
};

static HRESULT CALLBACK keep_names(GUID *guid, LPSTR description, LPSTR name, LPD3DDEVICEDESC hal, LPD3DDEVICEDESC hel,
                                   LPVOID context)
{
    struct kept_names *kept = context;

    if (kept->count < ARRAYSIZE(kept->name))
    {
        kept->guid[kept->count] = guid;
        kept->description[kept->count] = description;
        kept->name[kept->count] = name;
        lstrcpynA(kept->description_text[kept->count], description, ARRAYSIZE(kept->description_text[0]));
        lstrcpynA(kept->name_text[kept->count], name, ARRAYSIZE(kept->name_text[0]));
        ++kept->count;
    }
    return D3DENUMRET_OK;
}

static void test_kept_names(IDirectDraw4 *ddraw)
{
    struct kept_names first = { 0 }, second = { 0 }, older = { 0 };
    IDirect3D2 *d3d2;
    IDirect3D *d3d1;
    HRESULT hr;
    UINT i;

    hr = IDirect3D3_EnumDevices(d3d, keep_names, &first);
    ok(hr == D3D_OK, "EnumDevices returned %#lx\n", hr);
    ok(first.count == 2, "Got %u devices\n", first.count);
    hr = IDirect3D3_EnumDevices(d3d, keep_names, &second);
    ok(hr == D3D_OK, "EnumDevices returned %#lx\n", hr);
    for (i = 0; i < first.count; ++i)
    {
        ok(!strcmp(first.description[i], first.description_text[i]), "Device %u: '%s' became '%s'\n", i,
           first.description_text[i], first.description[i]);
        ok(!strcmp(first.name[i], first.name_text[i]), "Device %u: '%s' became '%s'\n", i, first.name_text[i],
           first.name[i]);
        ok(first.description[i] == second.description[i], "Device %u: the description moved\n", i);
        ok(first.name[i] == second.name[i], "Device %u: the name moved\n", i);
    }

    hr = IDirectDraw4_QueryInterface(ddraw, &IID_IDirect3D2, (void **)&d3d2);
    ok(hr == DD_OK, "QueryInterface returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDirect3D2_EnumDevices(d3d2, keep_names, &older);
        ok(hr == D3D_OK, "EnumDevices returned %#lx\n", hr);
        ok(older.count == 4, "Got %u devices\n", older.count);
        if (older.count == 4)
        {
            ok(!strcmp(older.name[0], "Ramp Emulation"), "Got '%s'\n", older.name[0]);
            ok(!strcmp(older.name[1], "RGB Emulation"), "Got '%s'\n", older.name[1]);
            ok(!strcmp(older.name[2], "Direct3D HAL"), "Got '%s'\n", older.name[2]);
            ok(!strcmp(older.name[3], "MMX Emulation"), "Got '%s'\n", older.name[3]);
            ok(!strcmp(older.description[3], "Microsoft Direct3D MMX Software Emulation"), "Got '%s'\n",
               older.description[3]);
        }
        IDirect3D2_Release(d3d2);
    }
    memset(&older, 0, sizeof(older));
    hr = IDirectDraw4_QueryInterface(ddraw, &IID_IDirect3D, (void **)&d3d1);
    ok(hr == DD_OK, "QueryInterface returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IDirect3D_EnumDevices(d3d1, keep_names, &older);
        ok(hr == D3D_OK, "EnumDevices returned %#lx\n", hr);
        ok(older.count == 3, "Got %u devices\n", older.count);
        IDirect3D_Release(d3d1);
    }
}

static void test_stage_defaults(void)
{
    DWORD value;
    HRESULT hr;
    UINT i;

    for (i = 0; i < 8; ++i)
    {
        value = 0xdeadbeef;
        hr = IDirect3DDevice3_GetTextureStageState(device, i, D3DTSS_TEXCOORDINDEX, &value);
        ok(hr == D3D_OK, "Stage %u: GetTextureStageState returned %#lx\n", i, hr);
        ok(value == 0, "Stage %u: got coordinates %#lx\n", i, value);
    }
}

START_TEST(Direct3D3)
{
    IDirectDrawSurface4 *target;
    D3DVIEWPORT2 view;
    DDSURFACEDESC2 desc;
    IDirectDraw4 *ddraw;
    IDirectDraw *ddraw1;
    HRESULT hr;
    HWND window;

    hr = DirectDrawCreate(NULL, &ddraw1, NULL);
    ok(hr == DD_OK, "DirectDrawCreate returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = IDirectDraw_QueryInterface(ddraw1, &IID_IDirectDraw4, (void **)&ddraw);
    ok(hr == DD_OK, "QueryInterface returned %#lx\n", hr);
    IDirectDraw_Release(ddraw1);
    if (FAILED(hr))
        return;
    hr = IDirectDraw4_QueryInterface(ddraw, &IID_IDirect3D3, (void **)&d3d);
    if (FAILED(hr))
    {
        skip("Direct3D 3 is not available: %#lx\n", hr);
        IDirectDraw4_Release(ddraw);
        return;
    }

    window = CreateWindowW(L"static", NULL, WS_OVERLAPPEDWINDOW, 0, 0, 640, 480, NULL, NULL, NULL, NULL);
    hr = IDirectDraw4_SetCooperativeLevel(ddraw, window, DDSCL_NORMAL);
    ok(hr == DD_OK, "SetCooperativeLevel returned %#lx\n", hr);
    memset(&desc, 0, sizeof(desc));
    desc.dwSize = sizeof(desc);
    desc.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
    desc.dwWidth = 640;
    desc.dwHeight = 480;
    desc.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_3DDEVICE;
    hr = IDirectDraw4_CreateSurface(ddraw, &desc, &target, NULL);
    ok(hr == DD_OK, "CreateSurface returned %#lx\n", hr);
    test_light_validation();
    test_kept_names(ddraw);
    test_device_identifiers(ddraw);
    hr = IDirect3D3_CreateDevice(d3d, &IID_IDirect3DHALDevice, target, &device, NULL);
    if (SUCCEEDED(hr))
    {
        hr = IDirect3D3_CreateViewport(d3d, &viewport, NULL);
        ok(hr == D3D_OK, "CreateViewport returned %#lx\n", hr);
        hr = IDirect3DDevice3_AddViewport(device, viewport);
        ok(hr == D3D_OK, "AddViewport returned %#lx\n", hr);
        memset(&view, 0, sizeof(view));
        view.dwSize = sizeof(view);
        view.dwWidth = 640;
        view.dwHeight = 480;
        view.dvClipX = -1.0f;
        view.dvClipY = 1.0f;
        view.dvClipWidth = view.dvClipHeight = 2.0f;
        view.dvMaxZ = 1.0f;
        hr = IDirect3DViewport3_SetViewport2(viewport, &view);
        ok(hr == D3D_OK, "SetViewport2 returned %#lx\n", hr);
        hr = IDirect3DDevice3_SetCurrentViewport(device, viewport);
        ok(hr == D3D_OK, "SetCurrentViewport returned %#lx\n", hr);

        test_stage_defaults();
        test_scaled_viewport(target);
        hr = IDirect3DViewport3_SetViewport2(viewport, &view);
        ok(hr == D3D_OK, "SetViewport2 returned %#lx\n", hr);
        test_sphere_visibility();
        test_lighting();
        test_light_matrices();
        test_material_handles();

        IDirect3DViewport3_Release(viewport);
        IDirect3DDevice3_Release(device);
    }
    else
        skip("No hardware device: %#lx\n", hr);
    IDirectDrawSurface4_Release(target);
    IDirect3D3_Release(d3d);
    IDirectDraw4_Release(ddraw);
    DestroyWindow(window);
}
