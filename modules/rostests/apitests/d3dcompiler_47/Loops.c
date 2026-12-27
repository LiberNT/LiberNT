/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which loops stay loops in compiled shaders and how strict maths is marked
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <string.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#define TAG_SHEX 0x58454853
#define TAG_SHDR 0x52444853
#define OP_CUSTOMDATA 0x35
#define OP_LOOP 0x30
#define OP_MUL 0x38
#define OP_DCL_GLOBAL_FLAGS 0x6a
#define REFACTORING_ALLOWED (1u << 11)
#define PRECISE_MASK (0xfu << 19)
#define VALUES 16

typedef struct _CODE_FACTS
{
    UINT Loops;
    UINT Multiplications;
    UINT PreciseMultiplications;
    BOOL Refactoring;
} CODE_FACTS;

static const char ComputeSource[] =
    "RWByteAddressBuffer o : register(u0);\n"
    "ByteAddressBuffer s : register(t0);\n"
    "Texture2D t : register(t1);\n"
    "Texture2D ta[4] : register(t4);\n"
    "cbuffer c : register(b0) { uint k; float f; float4 v; uint4 arr[4]; };\n"
    "groupshared uint gs[16];\n"
    "[numthreads(16, 1, 1)]\n"
    "void main(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    uint a = id.x; float g = f; float4 w = v;\n"
    "    ATTRIBUTE for (uint i = 0; i < 4; ++i) { BODY }\n"
    "    o.Store(id.x * 4, a + (uint)(g + w.x));\n"
    "}\n";

static const struct
{
    const char *Body;
    UINT Loops;
} LoopTests[] =
{
    { "a ^= a << 3;", 0 },
    { "a += k * i;", 0 },
    { "a += arr[i].x;", 0 },
    { "g = g * f + 1;", 0 },
    { "g = rsqrt(g) + i;", 0 },
    { "w = normalize(w) * f;", 0 },
    { "a |= (a == i) << i;", 0 },
    { "if (i == 1) continue; a ^= a << 2;", 0 },
    { "if (i >= 1) break; a += s.Load(a & 63);", 0 },
    { "[unroll] for (uint j = 0; j < 2; ++j) a ^= a << (j + 1);", 0 },
    { "g += ta[i].Load(int3(0, 0, 0)).x;", 0 },
    { "g += t.Load(int3(0, 0, 0), int2(i, 0)).x;", 0 },
    { "a += s.Load(i * 4);", 1 },
    { "g += t.Load(int3(i, 0, 0)).x;", 1 },
    { "o.Store(i * 4 + 64, a);", 1 },
    { "o.InterlockedAdd(64, a);", 1 },
    { "InterlockedAdd(gs[i], 1, a);", 1 },
    { "if (a == i) a += k;", 1 },
    { "a = a == i ? k : a;", 1 },
    { "if (a == k + i) break; a += 5;", 1 },
    { "if (i == 2) a += s.Load(4); a ^= a << 1;", 1 },
    { "a /= (k + i);", 1 },
    { "a = countbits(a) + i;", 1 },
    { "a = firstbithigh(a);", 1 },
    { "g = sqrt(g) + i;", 1 },
    { "g = log2(g);", 1 },
    { "g = cos(g);", 1 },
    { "for (uint j = 0; j < 3; ++j) a ^= a << j;", 1 },
    { "for (uint j = 0; j < 3; ++j) a += s.Load(j * 4 + i * 4);", 2 },
};

static const char StrictSource[] =
    "RWByteAddressBuffer o : register(u0);\n"
    "cbuffer c : register(b0) { float f; };\n"
    "[numthreads(1, 1, 1)]\n"
    "void main(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    QUALIFIER float g = f * id.x;\n"
    "    o.Store(0, asuint(g));\n"
    "}\n";

static const char PixelSource[] =
    "float f;\n"
    "RESOURCE\n"
    "float4 main(float4 p : TEXCOORD0) : SV_Target { return p * f VALUE; }\n";

static ID3D10Blob *Compile(const char *Source, const D3D_SHADER_MACRO *Macros, const char *Profile, UINT Flags)
{
    ID3D10Blob *Code = NULL, *Errors = NULL;
    HRESULT Hr;

    Hr = D3DCompile(Source, strlen(Source), NULL, Macros, NULL, "main", Profile, Flags, 0, &Code, &Errors);
    ok(Hr == S_OK, "%s, %s: D3DCompile: %#lx %s\n", Macros[0].Definition, Profile, Hr,
       Errors ? (char *)ID3D10Blob_GetBufferPointer(Errors) : "");
    if (Errors)
        ID3D10Blob_Release(Errors);
    return Hr == S_OK ? Code : NULL;
}

static void ReadCode(ID3D10Blob *Code, CODE_FACTS *Facts)
{
    const UINT *Data = ID3D10Blob_GetBufferPointer(Code);
    UINT Chunk, Position, End, Length;

    memset(Facts, 0, sizeof(*Facts));
    for (Chunk = 0; Chunk < Data[7]; Chunk++)
    {
        const UINT *Part = Data + Data[8 + Chunk] / sizeof(UINT);

        if (Part[0] != TAG_SHEX && Part[0] != TAG_SHDR)
            continue;
        End = 2 + Part[3];
        for (Position = 4; Position < End; Position += Length)
        {
            UINT Token = Part[Position];

            Length = (Token & 0x7ff) == OP_CUSTOMDATA ? Part[Position + 1] : (Token >> 24) & 0x7f;
            ok(Length != 0, "an instruction has no length\n");
            if (Length == 0)
                return;
            switch (Token & 0x7ff)
            {
                case OP_LOOP:
                    Facts->Loops++;
                    break;
                case OP_MUL:
                    Facts->Multiplications++;
                    if (Token & PRECISE_MASK)
                        Facts->PreciseMultiplications++;
                    break;
                case OP_DCL_GLOBAL_FLAGS:
                    Facts->Refactoring = (Token & REFACTORING_ALLOWED) != 0;
                    break;
            }
        }
    }
}

static void TestLoops(void)
{
    D3D_SHADER_MACRO Macros[] = { { "BODY" }, { "ATTRIBUTE", "" }, { NULL } };
    ID3D10Blob *Code;
    CODE_FACTS Facts;
    UINT i;

    for (i = 0; i < ARRAYSIZE(LoopTests); i++)
    {
        Macros[0].Definition = LoopTests[i].Body;
        Code = Compile(ComputeSource, Macros, "cs_5_0", 0);
        if (Code == NULL)
            continue;
        ReadCode(Code, &Facts);
        ok(Facts.Loops == LoopTests[i].Loops, "%s: %u loops, expected %u\n",
           LoopTests[i].Body, Facts.Loops, LoopTests[i].Loops);
        ID3D10Blob_Release(Code);
    }

    Macros[0].Definition = "a += s.Load(i * 4);";
    Macros[1].Definition = "[unroll]";
    Code = Compile(ComputeSource, Macros, "cs_5_0", 0);
    if (Code)
    {
        ReadCode(Code, &Facts);
        ok(Facts.Loops == 0, "[unroll]: %u loops\n", Facts.Loops);
        ID3D10Blob_Release(Code);
    }
    Macros[1].Definition = "";
    Code = Compile(ComputeSource, Macros, "cs_5_0", D3DCOMPILE_AVOID_FLOW_CONTROL);
    if (Code)
    {
        ReadCode(Code, &Facts);
        ok(Facts.Loops == 0, "D3DCOMPILE_AVOID_FLOW_CONTROL: %u loops\n", Facts.Loops);
        ID3D10Blob_Release(Code);
    }
    Macros[0].Definition = "g += ta[i].Load(int3(0, 0, 0)).x;";
    Code = Compile(ComputeSource, Macros, "cs_5_1", 0);
    if (Code)
    {
        ReadCode(Code, &Facts);
        ok(Facts.Loops == 1, "an array of textures in shader model 5.1: %u loops\n", Facts.Loops);
        ID3D10Blob_Release(Code);
    }
}

static void TestStrictness(void)
{
    static const char * const Profiles[] = { "cs_4_0", "cs_4_1", "cs_5_0", "cs_5_1" };
    static const struct
    {
        const char *Qualifier;
        UINT Flags;
        BOOL Precise;
    } Tests[] =
    {
        { "", 0, FALSE },
        { "precise", 0, TRUE },
        { "", D3DCOMPILE_IEEE_STRICTNESS, TRUE },
    };
    static const struct
    {
        const char *Profile, *Resource, *Value;
        UINT Flags;
        BOOL Refactoring;
    } PixelTests[] =
    {
        { "ps_4_0", "", "", 0, FALSE },
        { "ps_4_0", "ByteAddressBuffer b;", "+ b.Load(0)", 0, TRUE },
        { "ps_4_0", "ByteAddressBuffer b;", "+ b.Load(0)", D3DCOMPILE_IEEE_STRICTNESS, FALSE },
        { "ps_4_1", "", "", 0, TRUE },
        { "ps_4_1", "", "", D3DCOMPILE_IEEE_STRICTNESS, FALSE },
        { "ps_5_0", "", "", D3DCOMPILE_IEEE_STRICTNESS, TRUE },
    };
    D3D_SHADER_MACRO PixelMacros[] = { { "RESOURCE" }, { "VALUE" }, { NULL } };
    D3D_SHADER_MACRO Macros[] = { { "QUALIFIER" }, { NULL } };
    ID3D10Blob *Code;
    CODE_FACTS Facts;
    UINT i, j;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        for (j = 0; j < ARRAYSIZE(Profiles); j++)
        {
            BOOL Precise = Tests[i].Precise && Profiles[j][3] == '5';

            Macros[0].Definition = Tests[i].Qualifier;
            Code = Compile(StrictSource, Macros, Profiles[j], Tests[i].Flags);
            if (Code == NULL)
                continue;
            ReadCode(Code, &Facts);
            ok(Facts.Refactoring == (Profiles[j][3] == '5' || !Tests[i].Precise), "%s \"%s\" flags %#x: the driver may simplify the maths: %d\n",
               Profiles[j], Tests[i].Qualifier, Tests[i].Flags, Facts.Refactoring);
            ok(Facts.Multiplications == 1, "%s \"%s\" flags %#x: %u multiplications\n",
               Profiles[j], Tests[i].Qualifier, Tests[i].Flags, Facts.Multiplications);
            ok(Facts.PreciseMultiplications == (Precise ? 1 : 0), "%s \"%s\" flags %#x: %u precise multiplications\n",
               Profiles[j], Tests[i].Qualifier, Tests[i].Flags, Facts.PreciseMultiplications);
            ID3D10Blob_Release(Code);
        }
    }

    for (i = 0; i < ARRAYSIZE(PixelTests); i++)
    {
        PixelMacros[0].Definition = PixelTests[i].Resource;
        PixelMacros[1].Definition = PixelTests[i].Value;
        Code = Compile(PixelSource, PixelMacros, PixelTests[i].Profile, PixelTests[i].Flags);
        if (Code == NULL)
            continue;
        ReadCode(Code, &Facts);
        ok(Facts.Refactoring == PixelTests[i].Refactoring, "%s \"%s\" flags %#x: the driver may simplify the maths: %d\n",
           PixelTests[i].Profile, PixelTests[i].Resource, PixelTests[i].Flags, Facts.Refactoring);
        ID3D10Blob_Release(Code);
    }
}

static BOOL Run(ID3D11Device *Device, ID3D11DeviceContext *Context, ID3D10Blob *Code, UINT Results[2 * VALUES])
{
    D3D11_BUFFER_DESC Desc = { 2 * VALUES * sizeof(UINT), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
    D3D11_BUFFER_DESC ReadDesc = { 2 * VALUES * sizeof(UINT), D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ };
    D3D11_UNORDERED_ACCESS_VIEW_DESC ViewDesc = { DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER };
    D3D11_SHADER_RESOURCE_VIEW_DESC InputDesc = { DXGI_FORMAT_R32_TYPELESS, D3D11_SRV_DIMENSION_BUFFEREX };
    float Constants[24] = { 0 };
    D3D11_BUFFER_DESC ConstantDesc = { sizeof(Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    UINT Input[VALUES], Zero[2 * VALUES] = { 0 }, i;
    D3D11_BUFFER_DESC SourceDesc = { sizeof(Input), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
    D3D11_SUBRESOURCE_DATA Data = { Zero }, InputData = { Input }, ConstantData = { Constants };
    ID3D11Buffer *Buffer = NULL, *ReadBuffer = NULL, *Source = NULL, *ConstantBuffer = NULL;
    ID3D11UnorderedAccessView *View = NULL;
    ID3D11ShaderResourceView *SourceView = NULL;
    ID3D11ComputeShader *Shader = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    BOOL Done = FALSE;
    HRESULT Hr;

    for (i = 0; i < VALUES; i++)
        Input[i] = i * 7 + 1;
    ((UINT *)Constants)[0] = 3;
    Constants[1] = 1.0f;
    ViewDesc.Buffer.NumElements = 2 * VALUES;
    ViewDesc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
    InputDesc.BufferEx.NumElements = VALUES;
    InputDesc.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;

    Hr = ID3D11Device_CreateComputeShader(Device, ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code), NULL, &Shader);
    ok(Hr == S_OK, "CreateComputeShader: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &Desc, &Data, &Buffer);
    ok(Hr == S_OK, "CreateBuffer: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &ReadDesc, NULL, &ReadBuffer);
    ok(Hr == S_OK, "CreateBuffer for reading: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &SourceDesc, &InputData, &Source);
    ok(Hr == S_OK, "CreateBuffer for the input: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &ConstantDesc, &ConstantData, &ConstantBuffer);
    ok(Hr == S_OK, "CreateBuffer for the constants: %#lx\n", Hr);
    if (Buffer && Source)
    {
        Hr = ID3D11Device_CreateUnorderedAccessView(Device, (ID3D11Resource *)Buffer, &ViewDesc, &View);
        ok(Hr == S_OK, "CreateUnorderedAccessView: %#lx\n", Hr);
        Hr = ID3D11Device_CreateShaderResourceView(Device, (ID3D11Resource *)Source, &InputDesc, &SourceView);
        ok(Hr == S_OK, "CreateShaderResourceView: %#lx\n", Hr);
    }
    if (Shader && ReadBuffer && ConstantBuffer && View && SourceView)
    {
        ID3D11DeviceContext_CSSetShader(Context, Shader, NULL, 0);
        ID3D11DeviceContext_CSSetConstantBuffers(Context, 0, 1, &ConstantBuffer);
        ID3D11DeviceContext_CSSetShaderResources(Context, 0, 1, &SourceView);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(Context, 0, 1, &View, NULL);
        ID3D11DeviceContext_Dispatch(Context, 1, 1, 1);
        ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)ReadBuffer, (ID3D11Resource *)Buffer);
        Hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)ReadBuffer, 0, D3D11_MAP_READ, 0, &Map);
        ok(Hr == S_OK, "Map: %#lx\n", Hr);
        if (Hr == S_OK)
        {
            memcpy(Results, Map.pData, 2 * VALUES * sizeof(UINT));
            ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)ReadBuffer, 0);
            Done = TRUE;
        }
        ID3D11DeviceContext_ClearState(Context);
    }
    if (SourceView)
        ID3D11ShaderResourceView_Release(SourceView);
    if (View)
        ID3D11UnorderedAccessView_Release(View);
    if (ConstantBuffer)
        ID3D11Buffer_Release(ConstantBuffer);
    if (Source)
        ID3D11Buffer_Release(Source);
    if (ReadBuffer)
        ID3D11Buffer_Release(ReadBuffer);
    if (Buffer)
        ID3D11Buffer_Release(Buffer);
    if (Shader)
        ID3D11ComputeShader_Release(Shader);
    return Done;
}

static void TestResults(void)
{
    static const struct
    {
        const char *Body;
        UINT First, Last;
    } Tests[] =
    {
        { "a += s.Load(i * 4);", 47, 62 },
        { "if (a == k + i) break; a += 5;", 21, 36 },
        { "for (uint j = 0; j < 3; ++j) a += s.Load(j * 4 + i * 4);", 223, 238 },
        { "if (i == 2) continue; a += s.Load(i * 4);", 32, 47 },
    };
    D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    D3D_SHADER_MACRO Macros[] = { { "BODY" }, { "ATTRIBUTE" }, { NULL } };
    ID3D11DeviceContext *Context;
    ID3D11Device *Device;
    ID3D10Blob *Code;
    UINT Results[2][2 * VALUES], i, j;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr))
        Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Hr == S_OK, "D3D11CreateDevice: %#lx\n", Hr);
    if (Hr != S_OK)
        return;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        BOOL Done = TRUE;

        Macros[0].Definition = Tests[i].Body;
        for (j = 0; j < 2; j++)
        {
            Macros[1].Definition = j ? "[unroll]" : "";
            Code = Compile(ComputeSource, Macros, "cs_5_0", 0);
            if (Code == NULL)
            {
                Done = FALSE;
                continue;
            }
            Done &= Run(Device, Context, Code, Results[j]);
            ID3D10Blob_Release(Code);
        }
        if (!Done)
            continue;
        ok(memcmp(Results[0], Results[1], sizeof(Results[0])) == 0, "%s: the loop and the unrolled code differ\n", Tests[i].Body);
        ok(Results[0][0] == Tests[i].First, "%s: thread 0 got %u, expected %u\n", Tests[i].Body, Results[0][0], Tests[i].First);
        ok(Results[0][VALUES - 1] == Tests[i].Last, "%s: thread 15 got %u, expected %u\n", Tests[i].Body, Results[0][VALUES - 1], Tests[i].Last);
    }
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}

START_TEST(Loops)
{
    TestLoops();
    TestStrictness();
    TestResults();
}
