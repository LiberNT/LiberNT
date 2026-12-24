/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Every query takes a begin, and a timestamp has all of its 64 bits
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <d3d9.h>
#include <wine/test.h>

#define TEN_YEARS (10ull * 365 * 24 * 60 * 60)

static BOOL finish(IDirect3DQuery9 *query, void *data, DWORD size)
{
    HRESULT hr;

    do
        hr = IDirect3DQuery9_GetData(query, data, size, D3DGETDATA_FLUSH);
    while (hr == S_FALSE);
    ok(hr == S_OK, "GetData: %#lx\n", hr);
    return hr == S_OK;
}

START_TEST(queries)
{
    static const struct { D3DQUERYTYPE type; const char *name; } types[] =
    {
        { D3DQUERYTYPE_EVENT, "event" },
        { D3DQUERYTYPE_OCCLUSION, "occlusion" },
        { D3DQUERYTYPE_TIMESTAMPDISJOINT, "disjoint" },
        { D3DQUERYTYPE_TIMESTAMPFREQ, "frequency" },
        { D3DQUERYTYPE_TIMESTAMP, "timestamp" },
    };
    D3DPRESENT_PARAMETERS parameters;
    IDirect3DDevice9 *device = NULL;
    IDirect3DQuery9 *query;
    UINT64 data, frequency = 0;
    IDirect3D9 *d3d;
    HWND window;
    HRESULT hr;
    UINT i;

    d3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(d3d != NULL, "Direct3DCreate9 failed\n");
    if (!d3d)
        return;
    window = CreateWindowW(L"static", L"queries", WS_OVERLAPPEDWINDOW, 0, 0, 160, 120, NULL, NULL, NULL, NULL);
    memset(&parameters, 0, sizeof(parameters));
    parameters.Windowed = TRUE;
    parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    parameters.hDeviceWindow = window;
    hr = IDirect3D9_CreateDevice(d3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, window, D3DCREATE_HARDWARE_VERTEXPROCESSING,
                                 &parameters, &device);
    ok(hr == D3D_OK, "CreateDevice: %#lx\n", hr);
    for (i = 0; device && i < ARRAYSIZE(types); i++)
    {
        winetest_push_context("%s", types[i].name);
        if (IDirect3DDevice9_CreateQuery(device, types[i].type, &query) != D3D_OK)
        {
            skip("not supported\n");
            winetest_pop_context();
            continue;
        }
        hr = IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
        ok(hr == D3D_OK, "a begin: %#lx\n", hr);
        hr = IDirect3DQuery9_Issue(query, D3DISSUE_BEGIN);
        ok(hr == D3D_OK, "a second begin: %#lx\n", hr);
        hr = IDirect3DQuery9_Issue(query, D3DISSUE_END);
        ok(hr == D3D_OK, "an end: %#lx\n", hr);
        hr = IDirect3DQuery9_Issue(query, D3DISSUE_END);
        ok(hr == D3D_OK, "a second end: %#lx\n", hr);
        data = 0;
        if (finish(query, &data, IDirect3DQuery9_GetDataSize(query)))
        {
            if (types[i].type == D3DQUERYTYPE_EVENT)
                ok((BOOL)data == TRUE, "the event is %#lx\n", (DWORD)data);
            if (types[i].type == D3DQUERYTYPE_OCCLUSION)
                ok((DWORD)data == 0, "%lu pixels without a draw\n", (DWORD)data);
            if (types[i].type == D3DQUERYTYPE_TIMESTAMPFREQ)
                frequency = data;
            if (types[i].type == D3DQUERYTYPE_TIMESTAMP && frequency)
                ok(data && data / frequency < TEN_YEARS, "%#lx%08lx at %lu Hz\n", (DWORD)(data >> 32), (DWORD)data,
                   (DWORD)frequency);
        }
        IDirect3DQuery9_Release(query);
        winetest_pop_context();
    }
    if (device)
        IDirect3DDevice9_Release(device);
    DestroyWindow(window);
    IDirect3D9_Release(d3d);
}
