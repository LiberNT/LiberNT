/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the border colour of every Direct3D 11 format
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <math.h>
#include <float.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "software_adapter.h"

#define QUERY_COUNT 7u

enum BORDER_KIND
{
    KIND_UNORM,
    KIND_SNORM,
    KIND_FLOAT,
    KIND_POSITIVE,
    KIND_SHARED_EXPONENT,
};

struct BORDER_FORMAT
{
    DXGI_FORMAT Format;
    BORDER_KIND Kind;
    UINT Channels;
};

static const BORDER_FORMAT Formats[] = {
    { DXGI_FORMAT_R32G32B32A32_FLOAT, KIND_FLOAT, 0xf },
    { DXGI_FORMAT_R32G32B32_FLOAT, KIND_FLOAT, 7 },
    { DXGI_FORMAT_R16G16B16A16_FLOAT, KIND_FLOAT, 0xf },
    { DXGI_FORMAT_R16G16B16A16_UNORM, KIND_UNORM, 0xf },
    { DXGI_FORMAT_R16G16B16A16_SNORM, KIND_SNORM, 0xf },
    { DXGI_FORMAT_R32G32_FLOAT, KIND_FLOAT, 3 },
    { DXGI_FORMAT_R10G10B10A2_UNORM, KIND_UNORM, 0xf },
    { DXGI_FORMAT_R11G11B10_FLOAT, KIND_POSITIVE, 7 },
    { DXGI_FORMAT_R8G8B8A8_UNORM, KIND_UNORM, 0xf },
    { DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, KIND_UNORM, 0xf },
    { DXGI_FORMAT_R8G8B8A8_SNORM, KIND_SNORM, 0xf },
    { DXGI_FORMAT_R16G16_FLOAT, KIND_FLOAT, 3 },
    { DXGI_FORMAT_R16G16_UNORM, KIND_UNORM, 3 },
    { DXGI_FORMAT_R16G16_SNORM, KIND_SNORM, 3 },
    { DXGI_FORMAT_R32_FLOAT, KIND_FLOAT, 1 },
    { DXGI_FORMAT_R8G8_UNORM, KIND_UNORM, 3 },
    { DXGI_FORMAT_R8G8_SNORM, KIND_SNORM, 3 },
    { DXGI_FORMAT_R16_FLOAT, KIND_FLOAT, 1 },
    { DXGI_FORMAT_R16_UNORM, KIND_UNORM, 1 },
    { DXGI_FORMAT_R16_SNORM, KIND_SNORM, 1 },
    { DXGI_FORMAT_R8_UNORM, KIND_UNORM, 1 },
    { DXGI_FORMAT_R8_SNORM, KIND_SNORM, 1 },
    { DXGI_FORMAT_A8_UNORM, KIND_UNORM, 8 },
    { DXGI_FORMAT_R9G9B9E5_SHAREDEXP, KIND_SHARED_EXPONENT, 7 },
    { DXGI_FORMAT_R8G8_B8G8_UNORM, KIND_UNORM, 7 },
    { DXGI_FORMAT_G8R8_G8B8_UNORM, KIND_UNORM, 7 },
    { DXGI_FORMAT_BC1_UNORM, KIND_UNORM, 0xf },
    { DXGI_FORMAT_BC1_UNORM_SRGB, KIND_UNORM, 0xf },
    { DXGI_FORMAT_BC2_UNORM, KIND_UNORM, 0xf },
    { DXGI_FORMAT_BC3_UNORM, KIND_UNORM, 0xf },
    { DXGI_FORMAT_BC4_UNORM, KIND_UNORM, 1 },
    { DXGI_FORMAT_BC4_SNORM, KIND_SNORM, 1 },
    { DXGI_FORMAT_BC5_UNORM, KIND_UNORM, 3 },
    { DXGI_FORMAT_BC5_SNORM, KIND_SNORM, 3 },
    { DXGI_FORMAT_B5G6R5_UNORM, KIND_UNORM, 7 },
    { DXGI_FORMAT_B5G5R5A1_UNORM, KIND_UNORM, 0xf },
    { DXGI_FORMAT_B8G8R8A8_UNORM, KIND_UNORM, 0xf },
    { DXGI_FORMAT_B8G8R8X8_UNORM, KIND_UNORM, 7 },
    { DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, KIND_UNORM, 0xf },
    { DXGI_FORMAT_B8G8R8X8_UNORM_SRGB, KIND_UNORM, 7 },
    { DXGI_FORMAT_BC6H_UF16, KIND_POSITIVE, 7 },
    { DXGI_FORMAT_BC6H_SF16, KIND_FLOAT, 7 },
    { DXGI_FORMAT_BC7_UNORM, KIND_UNORM, 0xf },
    { DXGI_FORMAT_B4G4R4A4_UNORM, KIND_UNORM, 0xf },
};

static const float Colors[][4] = {
    { 1, 0.25f, 0.5f, 0.75f }, { 0, 0, 0, 0 }, { 2, -2, 1.5f, -0.25f }, { -1, -0.5f, 3, 8 }, { 100000, -100000, 65504, 70000 }, { 1e-6f, 0.3f, 1e30f, 1e-40f },
};

static const char Source[] =
    "Texture2D<float4> t : register(t0);\n"
    "SamplerState p : register(s0);\n"
    "SamplerState l : register(s1);\n"
    "RWStructuredBuffer<float4> u : register(u0);\n"
    "[numthreads(1, 1, 1)] void main()\n"
    "{\n"
    "    u[0] = t.SampleLevel(p, float2(0.5, 0.5), 0);\n"
    "    u[1] = t.SampleLevel(p, float2(-1.5, 0.5), 0);\n"
    "    u[2] = t.SampleLevel(l, float2(0, 0.5), 0);\n"
    "    u[3] = t.GatherRed(p, float2(0.5, 3));\n"
    "    u[4] = t.GatherGreen(p, float2(0.5, 3));\n"
    "    u[5] = t.GatherBlue(p, float2(0.5, 3));\n"
    "    u[6] = t.GatherAlpha(p, float2(0.5, 3));\n"
    "}\n";

struct BORDER_TEST
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11ComputeShader *Shader;
    ID3D11Buffer *Output, *Readback;
    ID3D11UnorderedAccessView *View;
    ID3D11SamplerState *Samplers[ARRAYSIZE(Colors)][2];
};

static BOOL Init(BORDER_TEST *Test)
{
    D3D11_BUFFER_DESC Desc = { QUERY_COUNT * 16, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16 };
    ID3DBlob *Code = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "main", "cs_5_0", 0, 0, &Code, NULL);
    ok(hr == S_OK, "shader: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Test->Shader);
    ok(hr == S_OK, "compute shader: %#lx\n", hr);
    Code->Release();
    hr = Test->Device->CreateBuffer(&Desc, NULL, &Test->Output);
    ok(hr == S_OK, "output: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateUnorderedAccessView(Test->Output, NULL, &Test->View);
    ok(hr == S_OK, "output view: %#lx\n", hr);
    Desc = { QUERY_COUNT * 16, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ };
    hr = Test->Device->CreateBuffer(&Desc, NULL, &Test->Readback);
    ok(hr == S_OK, "readback: %#lx\n", hr);
    for (UINT Index = 0; Index < ARRAYSIZE(Colors) * 2; Index++)
    {
        D3D11_SAMPLER_DESC Sampler = { Index & 1 ? D3D11_FILTER_MIN_MAG_MIP_LINEAR : D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_BORDER, D3D11_TEXTURE_ADDRESS_BORDER, D3D11_TEXTURE_ADDRESS_BORDER, 0, 1,
                                       D3D11_COMPARISON_NEVER, {}, 0, FLT_MAX };

        memcpy(Sampler.BorderColor, Colors[Index / 2], sizeof(Sampler.BorderColor));
        hr = Test->Device->CreateSamplerState(&Sampler, &Test->Samplers[Index / 2][Index & 1]);
        ok(hr == S_OK, "sampler %u: %#lx\n", Index, hr);
        if (FAILED(hr))
            return FALSE;
    }
    return Test->Shader && Test->View && Test->Readback;
}

/* Set when the test runs on the software adapter of Windows. */
static BOOL Unclamped;
static BOOL Software;

static float Border(const BORDER_FORMAT *Format, const float *Color, UINT Channel)
{
    if (!(Format->Channels & 1 << Channel))
        return Channel == 3 ? 1.0f : 0.0f;
    /* The software adapter of Windows leaves float colours outside the range of the format. */
    if (Format->Kind == KIND_FLOAT || (Format->Kind >= KIND_FLOAT && Unclamped))
        return Color[Channel];
    if (Format->Kind >= KIND_FLOAT)
        return max(0.0f, Format->Kind == KIND_SHARED_EXPONENT ? min(Color[Channel], 65408.0f) : Color[Channel]);
    return max(Format->Kind == KIND_SNORM ? -1.0f : 0.0f, min(Color[Channel], 1.0f));
}

/* The colour may be rounded to the precision the format is filtered with. */
static BOOL Close(const BORDER_FORMAT *Format, float Value, float Wanted)
{
    return fabsf(Value - Wanted) <= (Format->Kind >= KIND_FLOAT ? max(fabsf(Wanted) / 1024, 1.0f / 1024) : 0.55f / 255);
}

static double Precision(const BORDER_FORMAT *Format, UINT Channel)
{
    if (Format->Format == DXGI_FORMAT_R10G10B10A2_UNORM && Channel == 3)
        return 0.55 / 3;
    if (Format->Format == DXGI_FORMAT_B5G5R5A1_UNORM && Channel == 3)
        return 0.55;
    if (Format->Format == DXGI_FORMAT_B4G4R4A4_UNORM)
        return 0.55 / 15;
    if (Format->Format == DXGI_FORMAT_B5G6R5_UNORM || Format->Format == DXGI_FORMAT_B5G5R5A1_UNORM)
        return 0.55 / 31;
    return 0.55 / (Format->Kind == KIND_SNORM ? 127 : 255);
}

/* Hardware snaps the colour to the precision of the format, clamps it to the 16-bit floats or to the range of the format, and may keep a sign or a channel the format lacks. */
static BOOL HardwareClose(const BORDER_FORMAT *Format, UINT Channel, float Value, float Color, float Wanted, float Other)
{
    const float Kept = max(-65504.0f, min(Color, 65504.0f));
    const float Choices[] = { Wanted, max(-65504.0f, min(Wanted, 65504.0f)), Kept };

    for (UINT Index = 0; Index < (Format->Kind >= KIND_FLOAT ? ARRAYSIZE(Choices) : 1); Index++)
    {
        const double Choice = Other < 0 ? Choices[Index] : (Choices[Index] + Other) / 2;

        if (fabs(Value - Choice) <= (Format->Kind >= KIND_FLOAT ? max(fabs(Choice) / 60, 1.0 / 60) : Precision(Format, Channel)))
            return TRUE;
    }
    return FALSE;
}

static void Check(BORDER_TEST *Test, const BORDER_FORMAT *Format)
{
    static const BYTE Zero[4 * 16 * 4] = {};
    const D3D11_TEXTURE2D_DESC Desc = { 4, 4, 1, 1, Format->Format, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE };
    const D3D11_SUBRESOURCE_DATA Data = { Zero, 64 };
    ID3D11ShaderResourceView *View = NULL;
    ID3D11Texture2D *Texture = NULL;
    UINT Support = 0;
    HRESULT hr;

    hr = Test->Device->CheckFormatSupport(Format->Format, &Support);
    if (FAILED(hr) || !(Support & D3D11_FORMAT_SUPPORT_SHADER_SAMPLE))
    {
        trace("format %u is not sampled, %#lx, %#x\n", Format->Format, hr, Support);
        return;
    }
    hr = Test->Device->CreateTexture2D(&Desc, &Data, &Texture);
    ok(hr == S_OK, "format %u: texture %#lx\n", Format->Format, hr);
    if (FAILED(hr))
        return;
    hr = Test->Device->CreateShaderResourceView(Texture, NULL, &View);
    ok(hr == S_OK, "format %u: view %#lx\n", Format->Format, hr);
    for (UINT Color = 0; View && Color < ARRAYSIZE(Colors); Color++)
    {
        D3D11_MAPPED_SUBRESOURCE Map;

        Test->Context->CSSetShader(Test->Shader, NULL, 0);
        Test->Context->CSSetShaderResources(0, 1, &View);
        Test->Context->CSSetSamplers(0, 2, Test->Samplers[Color]);
        Test->Context->CSSetUnorderedAccessViews(0, 1, &Test->View, NULL);
        Test->Context->Dispatch(1, 1, 1);
        Test->Context->CopyResource(Test->Readback, Test->Output);
        hr = Test->Context->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map);
        ok(hr == S_OK, "format %u: map %#lx\n", Format->Format, hr);
        if (FAILED(hr))
            break;
        for (UINT Channel = 0; Channel < 4; Channel++)
        {
            const float(*Value)[4] = (const float(*)[4])Map.pData;
            const float Wanted = Border(Format, Colors[Color], Channel), Half = (Value[0][Channel] + Wanted) / 2;

            if (!Software)
            {
                const float Raw = Colors[Color][Channel];

                ok(HardwareClose(Format, Channel, Value[1][Channel], Raw, Wanted, -1), "format %u, colour %u, channel %u: %g, expected %g\n", Format->Format, Color, Channel, Value[1][Channel], Wanted);
                ok(HardwareClose(Format, Channel, Value[2][Channel], Raw, Wanted, Value[0][Channel]), "format %u, colour %u, channel %u: edge %g, expected %g\n", Format->Format, Color, Channel, Value[2][Channel], Half);
                ok(HardwareClose(Format, Channel, Value[3 + Channel][0], Raw, Wanted, -1) && HardwareClose(Format, Channel, Value[3 + Channel][3], Raw, Wanted, -1), "format %u, colour %u, channel %u: gathered %g %g, expected %g\n",
                   Format->Format, Color, Channel, Value[3 + Channel][0], Value[3 + Channel][3], Wanted);
                continue;
            }
            ok(Close(Format, Value[1][Channel], Wanted), "format %u, colour %u, channel %u: %g, expected %g\n", Format->Format, Color, Channel, Value[1][Channel], Wanted);
            ok(Close(Format, Value[2][Channel], Half), "format %u, colour %u, channel %u: edge %g, expected %g\n", Format->Format, Color, Channel, Value[2][Channel], Half);
            ok(Close(Format, Value[3 + Channel][0], Wanted) && Close(Format, Value[3 + Channel][3], Wanted), "format %u, colour %u, channel %u: gathered %g %g, expected %g\n", Format->Format, Color, Channel,
               Value[3 + Channel][0], Value[3 + Channel][3], Wanted);
        }
        Test->Context->Unmap(Test->Readback, 0);
    }
    if (View)
        View->Release();
    Texture->Release();
}

START_TEST(border_colors)
{
    BORDER_TEST Test = {};

    if (Init(&Test))
    {
        Software = IsSoftwareDevice(Test.Device);
        Unclamped = !is_reactos() && Software;
        for (UINT Index = 0; Index < ARRAYSIZE(Formats); Index++)
            Check(&Test, &Formats[Index]);
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    for (UINT Index = 0; Index < ARRAYSIZE(Colors) * 2; Index++)
        if (Test.Samplers[Index / 2][Index & 1])
            Test.Samplers[Index / 2][Index & 1]->Release();
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.View)
        Test.View->Release();
    if (Test.Output)
        Test.Output->Release();
    if (Test.Shader)
        Test.Shader->Release();
    if (Test.Context)
        Test.Context->Release();
    if (Test.Device)
        Test.Device->Release();
}
