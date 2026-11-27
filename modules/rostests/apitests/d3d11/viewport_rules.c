/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Viewport calls the rasterizer stage keeps or ignores
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <wine/test.h>

START_TEST(viewport_rules)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    static const D3D11_VIEWPORT valid[2] = { { 0, 0, 64, 32, 0.0f, 1.0f }, { 8, 8, 16, 16, 0.25f, 0.75f } };
    static const struct
    {
        const char *name;
        D3D11_VIEWPORT viewport;
        BOOL kept;
    }
    tests[] =
    {
        { "minimum depth above maximum", { 0, 0, 10, 10, 0.9f, 0.1f }, FALSE },
        { "equal depths", { 0, 0, 10, 10, 0.5f, 0.5f }, TRUE },
        { "minimum depth below 0", { 0, 0, 10, 10, -0.5f, 1.0f }, FALSE },
        { "maximum depth above 1", { 0, 0, 10, 10, 0.0f, 1.5f }, FALSE },
        { "negative width", { 0, 0, -10, 10, 0.0f, 1.0f }, FALSE },
        { "negative height", { 0, 0, 10, -10, 0.0f, 1.0f }, FALSE },
        { "empty", { 0, 0, 0, 0, 0.0f, 1.0f }, TRUE },
    };
    ID3D11DeviceContext *context = NULL;
    D3D11_VIEWPORT got[3];
    ID3D11Device *device = NULL;
    UINT count, i;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &level, 1, D3D11_SDK_VERSION, &device, NULL,
            &context);
    if (FAILED(hr))
    {
        skip("no feature level 11_0 device: %#lx\n", hr);
        return;
    }
    for (i = 0; i < ARRAYSIZE(tests); ++i)
    {
        ID3D11DeviceContext_RSSetViewports(context, 2, valid);
        ID3D11DeviceContext_RSSetViewports(context, 1, &tests[i].viewport);
        memset(got, 0, sizeof(got));
        count = ARRAYSIZE(got);
        ID3D11DeviceContext_RSGetViewports(context, &count, got);
        if (tests[i].kept)
            ok(count == 1 && !memcmp(&got[0], &tests[i].viewport, sizeof(got[0])), "%s: %u viewports\n",
               tests[i].name, count);
        else
            ok(count == 2 && !memcmp(got, valid, sizeof(valid)), "%s: %u viewports, first %.2f %.2f\n",
               tests[i].name, count, got[0].Width, got[0].MinDepth);
    }
    ID3D11DeviceContext_Release(context);
    ID3D11Device_Release(device);
}
