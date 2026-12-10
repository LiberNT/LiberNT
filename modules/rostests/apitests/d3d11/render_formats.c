/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Float, 16-bit normalized and signed normalized formats render, multisample and resolve at feature level 11_0
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d11.h>

typedef struct _RENDER_FORMAT
{
    DXGI_FORMAT Format;
    UINT Bits;
    UINT TexelSize;
    BYTE One[16];
} RENDER_FORMAT;

static const RENDER_FORMAT Formats[] =
{
    {DXGI_FORMAT_R16_FLOAT, 16, 2, {0x00, 0x3c}},
    {DXGI_FORMAT_R16G16_FLOAT, 32, 4, {0x00, 0x3c, 0x00, 0x3c}},
    {DXGI_FORMAT_R16G16B16A16_FLOAT, 64, 8, {0x00, 0x3c, 0x00, 0x3c, 0x00, 0x3c, 0x00, 0x3c}},
    {DXGI_FORMAT_R32_FLOAT, 32, 4, {0x00, 0x00, 0x80, 0x3f}},
    {DXGI_FORMAT_R32G32_FLOAT, 64, 8, {0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x80, 0x3f}},
    {DXGI_FORMAT_R32G32B32A32_FLOAT, 128, 16, {0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x80, 0x3f,
                                               0x00, 0x00, 0x80, 0x3f, 0x00, 0x00, 0x80, 0x3f}},
    {DXGI_FORMAT_R11G11B10_FLOAT, 32, 4, {0xc0, 0x03, 0x1e, 0x78}},
    {DXGI_FORMAT_R16_UNORM, 16, 2, {0xff, 0xff}},
    {DXGI_FORMAT_R16G16_UNORM, 32, 4, {0xff, 0xff, 0xff, 0xff}},
    {DXGI_FORMAT_R16G16B16A16_UNORM, 64, 8, {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff}},
    {DXGI_FORMAT_R8_SNORM, 8, 1, {0x7f}},
    {DXGI_FORMAT_R8G8_SNORM, 16, 2, {0x7f, 0x7f}},
    {DXGI_FORMAT_R8G8B8A8_SNORM, 32, 4, {0x7f, 0x7f, 0x7f, 0x7f}},
    {DXGI_FORMAT_R16_SNORM, 16, 2, {0xff, 0x7f}},
    {DXGI_FORMAT_R16G16_SNORM, 32, 4, {0xff, 0x7f, 0xff, 0x7f}},
    {DXGI_FORMAT_R16G16B16A16_SNORM, 64, 8, {0xff, 0x7f, 0xff, 0x7f, 0xff, 0x7f, 0xff, 0x7f}},
};

static HRESULT CreateTarget(ID3D11Device *Device, DXGI_FORMAT Format, UINT Levels, UINT Samples, UINT Bind,
                            UINT Misc, ID3D11Texture2D **Texture)
{
    D3D11_TEXTURE2D_DESC Desc = {4, 4, Levels, 1, Format, {Samples, Samples > 1 ? D3D11_STANDARD_MULTISAMPLE_PATTERN : 0},
                                 D3D11_USAGE_DEFAULT, Bind, 0, Misc};

    *Texture = NULL;
    return ID3D11Device_CreateTexture2D(Device, &Desc, NULL, Texture);
}

static void CheckTexel(ID3D11Device *Device, ID3D11DeviceContext *Context, ID3D11Texture2D *Source,
                       const RENDER_FORMAT *Format, const char *What)
{
    D3D11_TEXTURE2D_DESC Desc = {4, 4, 1, 1, Format->Format, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0};
    D3D11_MAPPED_SUBRESOURCE Mapped;
    ID3D11Texture2D *Staging = NULL;
    HRESULT Hr;

    Hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Staging);
    ok(Hr == S_OK, "format %u %s: staging texture: %#lx\n", Format->Format, What, Hr);
    if (FAILED(Hr))
        return;
    ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource *)Staging, 0, 0, 0, 0,
                                              (ID3D11Resource *)Source, 0, NULL);
    Hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Staging, 0, D3D11_MAP_READ, 0, &Mapped);
    ok(Hr == S_OK, "format %u %s: map: %#lx\n", Format->Format, What, Hr);
    if (SUCCEEDED(Hr))
    {
        ok(!memcmp(Mapped.pData, Format->One, Format->TexelSize), "format %u %s: first texel %02x%02x%02x%02x\n",
           Format->Format, What, ((BYTE *)Mapped.pData)[0], ((BYTE *)Mapped.pData)[1],
           Format->TexelSize > 2 ? ((BYTE *)Mapped.pData)[2] : 0, Format->TexelSize > 3 ? ((BYTE *)Mapped.pData)[3] : 0);
        ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Staging, 0);
    }
    ID3D11Texture2D_Release(Staging);
}

static void TestSupport(ID3D11Device *Device, const RENDER_FORMAT *Format)
{
    const UINT Required = D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_MIP | D3D11_FORMAT_SUPPORT_RENDER_TARGET
            | D3D11_FORMAT_SUPPORT_BLENDABLE | D3D11_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET
            | D3D11_FORMAT_SUPPORT_MULTISAMPLE_RESOLVE | D3D11_FORMAT_SUPPORT_MULTISAMPLE_LOAD;
    UINT Support = 0, Quality;
    HRESULT Hr;

    Hr = ID3D11Device_CheckFormatSupport(Device, Format->Format, &Support);
    ok(Hr == S_OK, "format %u: CheckFormatSupport %#lx\n", Format->Format, Hr);
    ok((Support & Required) == Required, "format %u: support %#x lacks %#x\n", Format->Format, Support,
       Required & ~Support);

    Quality = 0;
    Hr = ID3D11Device_CheckMultisampleQualityLevels(Device, Format->Format, 4, &Quality);
    ok(Hr == S_OK, "format %u: 4x quality levels %#lx\n", Format->Format, Hr);
    ok(Quality >= 1, "format %u: 4x has %u quality levels\n", Format->Format, Quality);
    if (Format->Bits < 128)
    {
        Quality = 0;
        Hr = ID3D11Device_CheckMultisampleQualityLevels(Device, Format->Format, 8, &Quality);
        ok(Hr == S_OK, "format %u: 8x quality levels %#lx\n", Format->Format, Hr);
        ok(Quality >= 1, "format %u: 8x has %u quality levels\n", Format->Format, Quality);
    }
}

static void TestTarget(ID3D11Device *Device, ID3D11DeviceContext *Context, const RENDER_FORMAT *Format)
{
    static const float One[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    ID3D11RenderTargetView *Rtv = NULL;
    ID3D11ShaderResourceView *Srv = NULL;
    ID3D11Texture2D *Texture;
    HRESULT Hr;

    Hr = CreateTarget(Device, Format->Format, 0, 1, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET,
                      D3D11_RESOURCE_MISC_GENERATE_MIPS, &Texture);
    ok(Hr == S_OK, "format %u: mipmapped render target %#lx\n", Format->Format, Hr);
    if (FAILED(Hr))
        return;
    Hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Texture, NULL, &Rtv);
    ok(Hr == S_OK, "format %u: render target view %#lx\n", Format->Format, Hr);
    Hr = ID3D11Device_CreateShaderResourceView(Device, (ID3D11Resource *)Texture, NULL, &Srv);
    ok(Hr == S_OK, "format %u: shader resource view %#lx\n", Format->Format, Hr);
    if (Rtv)
    {
        ID3D11DeviceContext_ClearRenderTargetView(Context, Rtv, One);
        CheckTexel(Device, Context, Texture, Format, "clear");
        ID3D11RenderTargetView_Release(Rtv);
    }
    if (Srv)
    {
        ID3D11DeviceContext_GenerateMips(Context, Srv);
        ID3D11ShaderResourceView_Release(Srv);
    }
    ID3D11Texture2D_Release(Texture);
}

static void TestMultisampleTarget(ID3D11Device *Device, ID3D11DeviceContext *Context, const RENDER_FORMAT *Format)
{
    static const float One[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    ID3D11RenderTargetView *Rtv = NULL;
    ID3D11ShaderResourceView *Srv = NULL;
    ID3D11Texture2D *Texture, *Resolved;
    HRESULT Hr;

    Hr = CreateTarget(Device, Format->Format, 1, 4, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, &Texture);
    ok(Hr == S_OK, "format %u: 4x render target %#lx\n", Format->Format, Hr);
    if (FAILED(Hr))
        return;
    Hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Texture, NULL, &Rtv);
    ok(Hr == S_OK, "format %u: 4x render target view %#lx\n", Format->Format, Hr);
    Hr = ID3D11Device_CreateShaderResourceView(Device, (ID3D11Resource *)Texture, NULL, &Srv);
    ok(Hr == S_OK, "format %u: 4x shader resource view %#lx\n", Format->Format, Hr);
    if (Srv)
        ID3D11ShaderResourceView_Release(Srv);
    Hr = CreateTarget(Device, Format->Format, 1, 1, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, &Resolved);
    ok(Hr == S_OK, "format %u: resolve target %#lx\n", Format->Format, Hr);
    if (Rtv && Resolved)
    {
        ID3D11DeviceContext_ClearRenderTargetView(Context, Rtv, One);
        ID3D11DeviceContext_ResolveSubresource(Context, (ID3D11Resource *)Resolved, 0, (ID3D11Resource *)Texture, 0,
                                               Format->Format);
        CheckTexel(Device, Context, Resolved, Format, "resolve");
    }
    if (Resolved)
        ID3D11Texture2D_Release(Resolved);
    if (Rtv)
        ID3D11RenderTargetView_Release(Rtv);
    ID3D11Texture2D_Release(Texture);
}

static void TestSingleSamplePatterns(ID3D11Device *Device, const RENDER_FORMAT *Format)
{
    static const UINT Patterns[] = {D3D11_STANDARD_MULTISAMPLE_PATTERN, D3D11_CENTER_MULTISAMPLE_PATTERN};
    static const UINT InvalidQualities[] = {1, 2, 0xfffffffd};
    D3D11_TEXTURE2D_DESC Desc = {2, 2, 1, 1, Format->Format, {1, 0}, D3D11_USAGE_DEFAULT,
                                 D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
    ID3D11RenderTargetView *Rtv;
    ID3D11Texture2D *Texture;
    HRESULT Hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Patterns); i++)
    {
        Desc.SampleDesc.Quality = Patterns[i];
        Texture = NULL;
        Hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Texture);
        ok(Hr == S_OK, "format %u: 1x pattern %#x render target %#lx\n", Format->Format, Patterns[i], Hr);
        if (!Texture)
            continue;
        Rtv = NULL;
        Hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Texture, NULL, &Rtv);
        ok(Hr == S_OK, "format %u: 1x pattern %#x render target view %#lx\n", Format->Format, Patterns[i], Hr);
        if (Rtv)
            ID3D11RenderTargetView_Release(Rtv);
        ID3D11Texture2D_Release(Texture);
    }
    for (i = 0; i < ARRAYSIZE(InvalidQualities); i++)
    {
        Desc.SampleDesc.Quality = InvalidQualities[i];
        Texture = NULL;
        Hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Texture);
        ok(Hr == E_INVALIDARG, "format %u: 1x quality %#x render target %#lx\n", Format->Format, InvalidQualities[i], Hr);
        if (Texture)
            ID3D11Texture2D_Release(Texture);
    }
    Hr = ID3D11Device_GetDeviceRemovedReason(Device);
    ok(Hr == S_OK, "format %u: 1x patterns: device removed %#lx\n", Format->Format, Hr);
}

static void TestSampleCounts(ID3D11Device *Device, const RENDER_FORMAT *Format)
{
    ID3D11RenderTargetView *Rtv;
    ID3D11Texture2D *Texture;
    UINT Count, Quality;
    HRESULT Hr;

    for (Count = 2; Count <= D3D11_MAX_MULTISAMPLE_SAMPLE_COUNT; Count *= 2)
    {
        Quality = 0;
        Hr = ID3D11Device_CheckMultisampleQualityLevels(Device, Format->Format, Count, &Quality);
        ok(Hr == S_OK, "format %u: %ux quality levels %#lx\n", Format->Format, Count, Hr);
        trace("format %u: %ux has %u quality levels\n", Format->Format, Count, Quality);
        if (!Quality)
            continue;
        Hr = CreateTarget(Device, Format->Format, 1, Count, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0,
                          &Texture);
        if (Count <= 16)
            ok(Hr == S_OK, "format %u: %ux standard pattern render target %#lx\n", Format->Format, Count, Hr);
        else
            trace("format %u: %ux standard pattern render target %#lx\n", Format->Format, Count, Hr);
        if (SUCCEEDED(Hr))
        {
            Rtv = NULL;
            Hr = ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource *)Texture, NULL, &Rtv);
            ok(Hr == S_OK, "format %u: %ux render target view %#lx\n", Format->Format, Count, Hr);
            if (Rtv)
                ID3D11RenderTargetView_Release(Rtv);
            ID3D11Texture2D_Release(Texture);
        }
        Hr = ID3D11Device_GetDeviceRemovedReason(Device);
        ok(Hr == S_OK, "format %u: %ux standard pattern: device removed %#lx\n", Format->Format, Count, Hr);
    }
}

static void TestDevice(D3D_DRIVER_TYPE Type, const char *Name)
{
    static const D3D_FEATURE_LEVEL Levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    D3D_FEATURE_LEVEL Level;
    HRESULT Hr;
    UINT i;

    Hr = D3D11CreateDevice(NULL, Type, NULL, 0, Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION, &Device, &Level, &Context);
    if (FAILED(Hr))
    {
        skip("%s: no feature level 11 device: %#lx\n", Name, Hr);
        return;
    }
    trace("%s: feature level %#x\n", Name, Level);
    for (i = 0; i < ARRAYSIZE(Formats); i++)
    {
        TestSupport(Device, &Formats[i]);
        TestTarget(Device, Context, &Formats[i]);
        TestMultisampleTarget(Device, Context, &Formats[i]);
        TestSingleSamplePatterns(Device, &Formats[i]);
        TestSampleCounts(Device, &Formats[i]);
    }
    Hr = ID3D11Device_GetDeviceRemovedReason(Device);
    ok(Hr == S_OK, "%s: device removed %#lx\n", Name, Hr);
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}

static void TestLevel10Patterns(D3D_DRIVER_TYPE Type, const char *Name, D3D_FEATURE_LEVEL Level)
{
    static const UINT Patterns[] = {D3D11_STANDARD_MULTISAMPLE_PATTERN, D3D11_CENTER_MULTISAMPLE_PATTERN};
    D3D11_TEXTURE2D_DESC Desc = {2, 2, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT,
                                 D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, 0, 0};
    HRESULT Expected = Level >= D3D_FEATURE_LEVEL_10_1 ? S_OK : E_INVALIDARG;
    ID3D11Texture2D *Texture;
    ID3D11Device *Device = NULL;
    D3D_FEATURE_LEVEL Obtained;
    HRESULT Hr;
    UINT i;

    Hr = D3D11CreateDevice(NULL, Type, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, &Obtained, NULL);
    if (FAILED(Hr))
    {
        skip("%s: no feature level %#x device: %#lx\n", Name, Level, Hr);
        return;
    }
    ok(Obtained == Level, "%s: feature level %#x, expected %#x\n", Name, Obtained, Level);
    for (i = 0; i < ARRAYSIZE(Patterns); i++)
    {
        Desc.SampleDesc.Quality = Patterns[i];
        Texture = NULL;
        Hr = ID3D11Device_CreateTexture2D(Device, &Desc, NULL, &Texture);
        ok(Hr == Expected, "%s level %#x: 1x pattern %#x render target %#lx\n", Name, Level, Patterns[i], Hr);
        if (Texture)
            ID3D11Texture2D_Release(Texture);
    }
    Hr = ID3D11Device_GetDeviceRemovedReason(Device);
    ok(Hr == S_OK, "%s level %#x: device removed %#lx\n", Name, Level, Hr);
    ID3D11Device_Release(Device);
}

START_TEST(render_formats)
{
    TestDevice(D3D_DRIVER_TYPE_HARDWARE, "hardware");
    TestDevice(D3D_DRIVER_TYPE_WARP, "WARP");
    TestLevel10Patterns(D3D_DRIVER_TYPE_HARDWARE, "hardware", D3D_FEATURE_LEVEL_10_0);
    TestLevel10Patterns(D3D_DRIVER_TYPE_HARDWARE, "hardware", D3D_FEATURE_LEVEL_10_1);
    TestLevel10Patterns(D3D_DRIVER_TYPE_WARP, "WARP", D3D_FEATURE_LEVEL_10_0);
    TestLevel10Patterns(D3D_DRIVER_TYPE_WARP, "WARP", D3D_FEATURE_LEVEL_10_1);
}
