/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that every multisampled target a Direct3D 11 device reports as supported can be created
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11.h>

static const UINT Sizes[] = { 16, 64, 128, 256, 512 };

static const struct
{
    DXGI_FORMAT Format, Typed;
    UINT Bind;
} Targets[] =
{
    { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET },
    { DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE },
    { DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL },
    { DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_D32_FLOAT, D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE },
};

static void TestDevice(D3D_FEATURE_LEVEL Level)
{
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr))
        Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr))
    {
        skip("no device of level %#x: %#lx\n", Level, Hr);
        return;
    }
    for (UINT Target = 0; Target < ARRAYSIZE(Targets); ++Target)
        for (UINT Samples = 1; Samples <= 8; Samples *= 2)
        {
            UINT Levels = 0;

            Hr = Device->CheckMultisampleQualityLevels(Targets[Target].Typed, Samples, &Levels);
            ok(Hr == S_OK, "level %#x, target %u, %u samples: support %#lx\n", Level, Target, Samples, Hr);
            if (FAILED(Hr) || !Levels)
                continue;
            for (UINT Size = 0; Size < ARRAYSIZE(Sizes); ++Size)
            {
                const D3D11_TEXTURE2D_DESC Desc = { Sizes[Size], Sizes[Size], 1, 1, Targets[Target].Format, { Samples, 0 },
                                                    D3D11_USAGE_DEFAULT, Targets[Target].Bind };
                ID3D11Texture2D *Texture = NULL;

                Hr = Device->CreateTexture2D(&Desc, NULL, &Texture);
                ok(Hr == S_OK && Texture, "level %#x, target %u, %u samples, %u wide: %#lx\n", Level, Target, Samples, Sizes[Size], Hr);
                if (Texture)
                    Texture->Release();
            }
        }
    Context->Release();
    Device->Release();
}

START_TEST(multisample_targets)
{
    TestDevice(D3D_FEATURE_LEVEL_11_0);
    TestDevice(D3D_FEATURE_LEVEL_11_1);
}
