/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests how precisely the BC1 to BC5 blocks are decoded and filtered
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <math.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>
#include "software_adapter.h"

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
#define BLOCKS 8
#define SIZE (BLOCKS * 4)

struct TEXEL
{
    double Value[4], Allowed[4];
};

static const struct
{
    DXGI_FORMAT Format;
    const char *Name;
    UINT Bytes;
    double Absolute, Filter;
} Formats[] =
{
    { DXGI_FORMAT_BC1_UNORM, "BC1_UNORM", 8, 2.0 / 255, 1.0 / 255 },
    { DXGI_FORMAT_BC2_UNORM, "BC2_UNORM", 16, 2.0 / 255, 1.0 / 255 },
    { DXGI_FORMAT_BC3_UNORM, "BC3_UNORM", 16, 2.0 / 255, 1.0 / 255 },
    { DXGI_FORMAT_BC4_UNORM, "BC4_UNORM", 8, 1.0 / 65535, 1.0 / 65535 },
    { DXGI_FORMAT_BC4_SNORM, "BC4_SNORM", 8, 1.0 / 32767, 1.0 / 32767 },
    { DXGI_FORMAT_BC5_UNORM, "BC5_UNORM", 16, 1.0 / 65535, 1.0 / 65535 },
    { DXGI_FORMAT_BC5_SNORM, "BC5_SNORM", 16, 1.0 / 32767, 1.0 / 32767 },
};

/* Values between two texels are taken halfway, which needs no precise filter weights. */
static const char Source[] =
    "Texture2D<float4> t : register(t0);\n"
    "SamplerState s : register(s0);\n"
    "RWStructuredBuffer<float4> o : register(u0);\n"
    "[numthreads(8, 8, 1)] void cs(uint3 i : SV_DispatchThreadID)\n"
    "{\n"
    "    uint n = (i.y * 32 + i.x) * 2;\n"
    "    o[n] = t.Load(int3(i.xy, 0));\n"
    "    o[n + 1] = t.SampleLevel(s, (i.xy + 1.0) / 32, 0);\n"
    "}\n";

static const BYTE Ends[][2] =
{
    { 0, 0 }, { 255, 255 }, { 0, 255 }, { 255, 0 }, { 100, 101 }, { 101, 100 }, { 200, 203 }, { 203, 200 },
    { 127, 128 }, { 128, 127 }, { 129, 128 }, { 128, 129 }, { 129, 127 }, { 127, 129 }, { 1, 0 }, { 0, 1 },
    { 254, 255 }, { 255, 254 }, { 64, 72 }, { 72, 64 }, { 30, 90 }, { 90, 30 }, { 17, 211 }, { 211, 17 },
    { 5, 5 }, { 130, 130 }, { 250, 3 }, { 3, 250 }, { 60, 61 }, { 61, 60 }, { 140, 150 }, { 150, 140 },
};

static BOOL Software;

static UINT Random(UINT &State)
{
    State = State * 1103515245 + 12345;
    return State >> 16;
}

static void SetTexel(TEXEL &Texel, UINT Channel, double Value, double Distance, double Absolute)
{
    Texel.Value[Channel] = Value;
    Texel.Allowed[Channel] = Value == 0 || Value == 1 || Value == -1 ? 0 : Absolute + 0.03 * Distance;
}

/* Every code is used: the first eight texels take them in order. */
static void MakeRamp(BYTE *Block, UINT Pair, BOOL Signed, double Absolute, UINT &State, TEXEL Texels[16], UINT Channel)
{
    const BYTE *End = Ends[Pair % ARRAYSIZE(Ends)];
    const int First = Signed ? (signed char)End[0] : End[0], Second = Signed ? (signed char)End[1] : End[1];
    const double Scale = Signed ? 127 : 255;
    /* -128 and -127 are both -1: hardware compares the values, the software adapter the bytes. */
    const BOOL Eight = Software || !Signed ? First > Second : max(First, -127) > max(Second, -127);
    const double A = max(First / Scale, -1.0), B = max(Second / Scale, -1.0);
    ULONGLONG Codes = 0;

    Block[0] = End[0];
    Block[1] = End[1];
    for (UINT Index = 0; Index < 16; Index++)
    {
        const UINT Code = Index < 8 ? Index : Random(State) & 7;
        double Value;

        Codes |= (ULONGLONG)Code << (Index * 3);
        if (Code < 2)
            Value = Code ? B : A;
        else if (Eight)
            Value = ((8 - Code) * A + (Code - 1) * B) / 7;
        else if (Code < 6)
            Value = ((6 - Code) * A + (Code - 1) * B) / 5;
        else
            Value = Code == 7 ? 1 : Signed ? -1 : 0;
        SetTexel(Texels[Index], Channel, Value, Code < 2 ? 0 : fabs(A - B), Absolute);
    }
    for (UINT Index = 0; Index < 6; Index++)
        Block[2 + Index] = (BYTE)(Codes >> (Index * 8));
}

static void MakeColors(BYTE *Block, BOOL Transparent, double Absolute, UINT &State, TEXEL Texels[16])
{
    const UINT First = Random(State) & 0xffff, Second = Random(State) & 0xffff;
    const UINT Shift[3] = { 11, 5, 0 }, Most[3] = { 31, 63, 31 };
    UINT Codes = 0;

    for (UINT Index = 0; Index < 16; Index++)
    {
        const UINT Code = Index < 8 ? Index & 3 : Random(State) & 3;

        Codes |= Code << (Index * 2);
        for (UINT Channel = 0; Channel < 3; Channel++)
        {
            const UINT X = First >> Shift[Channel] & Most[Channel], Y = Second >> Shift[Channel] & Most[Channel];
            const double A = (double)X / Most[Channel], B = (double)Y / Most[Channel];
            double Value = Code ? B : A, Distance = fabs(A - B);

            if (Code > 1)
            {
                if (First > Second || !Transparent)
                    Value = Code == 2 ? (2 * A + B) / 3 : (A + 2 * B) / 3;
                else
                    Value = Code == 2 ? (A + B) / 2 : 0;
            }
            SetTexel(Texels[Index], Channel, Value, Distance, Absolute);
        }
        if (Transparent)
            SetTexel(Texels[Index], 3, Code == 3 && First <= Second ? 0 : 1, 0, 0);
    }
    Block[0] = (BYTE)First;
    Block[1] = (BYTE)(First >> 8);
    Block[2] = (BYTE)Second;
    Block[3] = (BYTE)(Second >> 8);
    memcpy(Block + 4, &Codes, sizeof(Codes));
}

static void MakeBlock(DXGI_FORMAT Format, BYTE *Block, UINT Index, double Absolute, UINT &State, TEXEL Texels[16])
{
    for (UINT Texel = 0; Texel < 16; Texel++)
        for (UINT Channel = 0; Channel < 4; Channel++)
            SetTexel(Texels[Texel], Channel, Channel == 3, 0, 0);
    switch (Format)
    {
        case DXGI_FORMAT_BC1_UNORM:
            MakeColors(Block, TRUE, Absolute, State, Texels);
            break;
        case DXGI_FORMAT_BC2_UNORM:
            for (UINT Texel = 0; Texel < 16; Texel += 2)
            {
                const BYTE Value = (BYTE)Random(State);

                Block[Texel / 2] = Value;
                SetTexel(Texels[Texel], 3, (Value & 15) / 15.0, 0, Absolute);
                SetTexel(Texels[Texel + 1], 3, (Value >> 4) / 15.0, 0, Absolute);
            }
            MakeColors(Block + 8, FALSE, Absolute, State, Texels);
            break;
        case DXGI_FORMAT_BC3_UNORM:
            MakeRamp(Block, Index, FALSE, Absolute, State, Texels, 3);
            MakeColors(Block + 8, FALSE, Absolute, State, Texels);
            break;
        case DXGI_FORMAT_BC5_UNORM:
        case DXGI_FORMAT_BC5_SNORM:
            MakeRamp(Block + 8, Index * 5 + 3, Format == DXGI_FORMAT_BC5_SNORM, Absolute, State, Texels, 1);
        default:
            MakeRamp(Block, Index, Format == DXGI_FORMAT_BC4_SNORM || Format == DXGI_FORMAT_BC5_SNORM, Absolute, State, Texels, 0);
            break;
    }
}

static void CheckFormat(ID3D11Device *Device, ID3D11DeviceContext *Context, ID3D11Buffer *Output, ID3D11Buffer *Staging, UINT Which)
{
    static TEXEL Texels[SIZE][SIZE];
    static BYTE Data[BLOCKS * BLOCKS * 16];
    const UINT Bytes = Formats[Which].Bytes;
    const D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, Formats[Which].Format, { 1, 0 }, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE };
    const D3D11_SUBRESOURCE_DATA Initial = { Data, BLOCKS * Bytes, 0 };
    ID3D11ShaderResourceView *View = NULL;
    ID3D11Texture2D *Texture = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    UINT State = Which + 1;
    HRESULT Hr;

    for (UINT Index = 0; Index < BLOCKS * BLOCKS; Index++)
    {
        TEXEL Block[16];

        MakeBlock(Formats[Which].Format, Data + Index * Bytes, Index, Formats[Which].Absolute, State, Block);
        for (UINT Texel = 0; Texel < 16; Texel++)
            Texels[Index / BLOCKS * 4 + Texel / 4][Index % BLOCKS * 4 + Texel % 4] = Block[Texel];
    }
    Hr = Device->CreateTexture2D(&Desc, &Initial, &Texture);
    ok(Hr == S_OK, "%s: texture %#lx\n", Formats[Which].Name, Hr);
    if (Texture)
    {
        Hr = Device->CreateShaderResourceView(Texture, NULL, &View);
        ok(Hr == S_OK, "%s: view %#lx\n", Formats[Which].Name, Hr);
    }
    if (View)
    {
        Context->CSSetShaderResources(0, 1, &View);
        Context->Dispatch(SIZE / 8, SIZE / 8, 1);
        Context->CopyResource(Staging, Output);
        Hr = Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map);
        ok(Hr == S_OK, "%s: map %#lx\n", Formats[Which].Name, Hr);
        if (SUCCEEDED(Hr))
        {
            for (UINT Index = 0; Index < BLOCKS * BLOCKS * 2; Index++)
            {
                const BOOL Filtered = Index & 1;
                double Got = 0, Wanted = 0, Allowed = 0;
                UINT Bad = 0;

                for (UINT Texel = 0; Texel < 16; Texel++)
                {
                    const UINT Y = Index / 2 / BLOCKS * 4 + Texel / 4, X = Index / 2 % BLOCKS * 4 + Texel % 4;
                    const FLOAT *Values = (const FLOAT *)Map.pData + (Y * SIZE + X) * 8 + (Filtered ? 4 : 0);

                    for (UINT Channel = 0; Channel < 4; Channel++)
                    {
                        double Value = 0, Margin = 0;

                        for (UINT Corner = 0; Corner < (Filtered ? 4u : 1u); Corner++)
                        {
                            const TEXEL &Source = Texels[min(Y + Corner / 2, SIZE - 1)][min(X + Corner % 2, SIZE - 1)];

                            Value += Source.Value[Channel] / (Filtered ? 4 : 1);
                            Margin += Source.Allowed[Channel] / (Filtered ? 4 : 1);
                        }
                        if (Filtered)
                            Margin += Formats[Which].Filter;
                        /* The value itself is a 32-bit float. */
                        Margin += 1e-7;
                        if (fabs(Values[Channel] - Value) <= Margin)
                            continue;
                        if (!Bad++)
                        {
                            Got = Values[Channel];
                            Wanted = Value;
                            Allowed = Margin;
                        }
                    }
                }
                ok(!Bad, "%s, block %u, %s: %u values out of range, first %.7f instead of %.7f, allowed %.7f\n", Formats[Which].Name, Index / 2,
                   Filtered ? "filtered" : "loaded", Bad, Got, Wanted, Allowed);
            }
            Context->Unmap(Staging, 0);
        }
    }
    DROP(View);
    DROP(Texture);
}

START_TEST(block_precision)
{
    const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    D3D11_BUFFER_DESC Desc = { SIZE * SIZE * 32, D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, 16 };
    D3D11_SAMPLER_DESC SamplerDesc = {};
    ID3D11UnorderedAccessView *View = NULL;
    ID3D11Buffer *Output = NULL, *Staging = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11SamplerState *Sampler = NULL;
    ID3D11ComputeShader *Shader = NULL;
    ID3D11Device *Device = NULL;
    ID3DBlob *Code = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr))
        Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    Software = IsSoftwareDevice(Device);
    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, NULL, NULL, "cs", "cs_5_0", 0, 0, &Code, NULL);
    ok(Hr == S_OK, "compile: %#lx\n", Hr);
    if (Code)
    {
        Hr = Device->CreateComputeShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Shader);
        ok(Hr == S_OK, "shader: %#lx\n", Hr);
    }
    SamplerDesc.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    SamplerDesc.AddressU = SamplerDesc.AddressV = SamplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    SamplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
    Hr = Device->CreateSamplerState(&SamplerDesc, &Sampler);
    ok(Hr == S_OK, "sampler: %#lx\n", Hr);
    Hr = Device->CreateBuffer(&Desc, NULL, &Output);
    ok(Hr == S_OK, "output: %#lx\n", Hr);
    if (Output)
    {
        Hr = Device->CreateUnorderedAccessView(Output, NULL, &View);
        ok(Hr == S_OK, "output view: %#lx\n", Hr);
    }
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.MiscFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Device->CreateBuffer(&Desc, NULL, &Staging);
    ok(Hr == S_OK, "staging: %#lx\n", Hr);
    if (Shader && Sampler && View && Staging)
    {
        Context->CSSetShader(Shader, NULL, 0);
        Context->CSSetSamplers(0, 1, &Sampler);
        Context->CSSetUnorderedAccessViews(0, 1, &View, NULL);
        for (UINT Which = 0; Which < ARRAYSIZE(Formats); Which++)
            CheckFormat(Device, Context, Output, Staging, Which);
    }
    DROP(Staging);
    DROP(View);
    DROP(Output);
    DROP(Sampler);
    DROP(Shader);
    DROP(Code);
    DROP(Context);
    DROP(Device);
}
