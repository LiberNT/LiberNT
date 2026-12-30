/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the root signatures the shader compiler reads from shader source
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <locale.h>
#include <stdio.h>
#include <initguid.h>
#include <d3dcompiler.h>
#include <d3d12.h>

typedef HRESULT (WINAPI *DESERIALIZE)(const void *, SIZE_T, REFIID, void **);

typedef struct _ROOT_SIGNATURE_TEST
{
    const char *Text;
    const char *Words;
} ROOT_SIGNATURE_TEST;

/* The 32-bit words of the RTS0 part, or NULL where the compiler refuses the text. */
static const ROOT_SIGNATURE_TEST Tests[] =
{
    { "", "2 0 18 0 18 0" },
    { " ", "2 0 18 0 18 0" },
    { "CBV(b0)", "2 1 18 0 30 0 2 0 24 0 0 0" },
    { "cbv(B0)", NULL },
    { "CBV(b0,space=3)", "2 1 18 0 30 0 2 0 24 0 3 0" },
    { "CBV(b0, space = 0x10)", NULL },
    { "CBV(b0),", "2 1 18 0 30 0 2 0 24 0 0 0" },
    { ",CBV(b0)", NULL },
    { "CBV(b0) CBV(b1)", NULL },
    { "CBV()", NULL },
    { "CBV(b)", NULL },
    { "CBV(b-1)", NULL },
    { "CBV(b4294967295)", "2 1 18 0 30 0 2 0 24 ffffffff 0 0" },
    { "CBV(b4294967296)", NULL },
    { "CBV(t0)", NULL },
    { "SRV(t2)", "2 1 18 0 30 0 3 0 24 2 0 0" },
    { "UAV(u3)", "2 1 18 0 30 0 4 0 24 3 0 0" },
    { "CBV(b0, flags=DATA_STATIC)", "2 1 18 0 30 0 2 0 24 0 0 8" },
    { "CBV(b0, flags=DATA_VOLATILE)", "2 1 18 0 30 0 2 0 24 0 0 2" },
    { "CBV(b0, flags=DATA_STATIC_WHILE_SET_AT_EXECUTE)", "2 1 18 0 30 0 2 0 24 0 0 4" },
    { "CBV(b0, flags=0)", "2 1 18 0 30 0 2 0 24 0 0 0" },
    { "UAV(u0, flags=DATA_VOLATILE)", "2 1 18 0 30 0 4 0 24 0 0 2" },
    { "CBV(b0, flags=DATA_STATIC|DATA_VOLATILE)", NULL },
    { "CBV(b0, flags=DESCRIPTORS_VOLATILE)", NULL },
    { "CBV(b0, visibility=SHADER_VISIBILITY_PIXEL)", "2 1 18 0 30 0 2 5 24 0 0 0" },
    { "CBV(b0, visibility=SHADER_VISIBILITY_MESH)", NULL },
    { "CBV(b0, visibility=SHADER_VISIBILITY_ALL, space=1)", "2 1 18 0 30 0 2 0 24 0 1 0" },
    { "CBV(space=1, b0)", "2 1 18 0 30 0 2 0 24 0 1 0" },
    { "CBV(b0, space=1, space=2)", NULL },
    { "CBV(b0, b1)", NULL },
    { "RootConstants(num32BitConstants=8, b0)", "2 1 18 0 30 0 1 0 24 0 0 8" },
    { "RootConstants(b0, num32BitConstants=8)", "2 1 18 0 30 0 1 0 24 0 0 8" },
    { "RootConstants(num32BitConstants=8, b1, space=2, visibility=SHADER_VISIBILITY_VERTEX)", "2 1 18 0 30 0 1 1 24 1 2 8" },
    { "RootConstants(b0)", NULL },
    { "RootConstants(num32BitConstants=0, b0)", "2 1 18 0 30 0 1 0 24 0 0 0" },
    { "RootConstants(num32BitConstants=65, b0)", "2 1 18 0 30 0 1 0 24 0 0 41" },
    { "RootConstants(num32BitConstants=64, b0)", "2 1 18 0 30 0 1 0 24 0 0 40" },
    { "RootConstants(num32BitConstants=2)", NULL },
    { "DescriptorTable()", NULL },
    { "DescriptorTable(SRV(t0))", "2 1 18 0 44 0 0 0 24 1 2c 0 1 0 0 0 ffffffff" },
    { "DescriptorTable(CBV(b0))", "2 1 18 0 44 0 0 0 24 1 2c 2 1 0 0 0 ffffffff" },
    { "DescriptorTable(UAV(u0))", "2 1 18 0 44 0 0 0 24 1 2c 1 1 0 0 0 ffffffff" },
    { "DescriptorTable(Sampler(s0))", "2 1 18 0 44 0 0 0 24 1 2c 3 1 0 0 0 ffffffff" },
    { "DescriptorTable(SRV(t0,numDescriptors=9), UAV(u0,numDescriptors=3))", "2 1 18 0 5c 0 0 0 24 2 2c 0 9 0 0 0 ffffffff 1 3 0 0 0 ffffffff" },
    { "DescriptorTable(SRV(t0, numDescriptors=2), visibility=SHADER_VISIBILITY_PIXEL)", "2 1 18 0 44 0 0 5 24 1 2c 0 2 0 0 0 ffffffff" },
    { "DescriptorTable(visibility=SHADER_VISIBILITY_PIXEL, SRV(t0))", "2 1 18 0 44 0 0 5 24 1 2c 0 1 0 0 0 ffffffff" },
    { "DescriptorTable(SRV(t0, numDescriptors=unbounded))", "2 1 18 0 44 0 0 0 24 1 2c 0 ffffffff 0 0 0 ffffffff" },
    { "DescriptorTable(SRV(t0, numDescriptors=UNBOUNDED))", "2 1 18 0 44 0 0 0 24 1 2c 0 ffffffff 0 0 0 ffffffff" },
    { "DescriptorTable(SRV(t0, numDescriptors=-1))", NULL },
    { "DescriptorTable(SRV(t0, numDescriptors=4294967295))", "2 1 18 0 44 0 0 0 24 1 2c 0 ffffffff 0 0 0 ffffffff" },
    { "DescriptorTable(SRV(t0, numDescriptors=0))", NULL },
    { "DescriptorTable(SRV(t0, offset=5), UAV(u0, offset=DESCRIPTOR_RANGE_OFFSET_APPEND))", "2 1 18 0 5c 0 0 0 24 2 2c 0 1 0 0 0 5 1 1 0 0 0 ffffffff" },
    { "DescriptorTable(SRV(t0, numDescriptors=unbounded), SRV(t0, space=1))", NULL },
    { "DescriptorTable(SRV(t0), Sampler(s0))", NULL },
    { "DescriptorTable(SRV(t0, visibility=SHADER_VISIBILITY_PIXEL))", NULL },
    { "DescriptorTable(SRV(t0, flags=DESCRIPTORS_VOLATILE))", "2 1 18 0 44 0 0 0 24 1 2c 0 1 0 0 1 ffffffff" },
    { "DescriptorTable(SRV(t0, flags=DATA_STATIC))", "2 1 18 0 44 0 0 0 24 1 2c 0 1 0 0 8 ffffffff" },
    { "DescriptorTable(SRV(t0, flags=DESCRIPTORS_VOLATILE|DATA_VOLATILE))", "2 1 18 0 44 0 0 0 24 1 2c 0 1 0 0 3 ffffffff" },
    { "DescriptorTable(SRV(t0, flags=DESCRIPTORS_STATIC_KEEPING_BUFFER_BOUNDS_CHECKS))", "2 1 18 0 44 0 0 0 24 1 2c 0 1 0 0 10000 ffffffff" },
    { "DescriptorTable(SRV(t0, flags=0))", "2 1 18 0 44 0 0 0 24 1 2c 0 1 0 0 0 ffffffff" },
    { "DescriptorTable(Sampler(s0, flags=DESCRIPTORS_VOLATILE))", "2 1 18 0 44 0 0 0 24 1 2c 3 1 0 0 1 ffffffff" },
    { "DescriptorTable(Sampler(s0, flags=DATA_STATIC))", NULL },
    { "DescriptorTable(CBV(b0, flags=DESCRIPTORS_VOLATILE | DATA_STATIC))", NULL },
    { "Sampler(s0)", NULL },
    { "StaticSampler(s0)", "2 0 18 1 18 0 55 1 1 1 0 10 4 2 0 7f7fffff 0 0 0" },
    { "StaticSampler()", NULL },
    { "StaticSampler(s1, space=2, visibility=SHADER_VISIBILITY_PIXEL)", "2 0 18 1 18 0 55 1 1 1 0 10 4 2 0 7f7fffff 1 2 5" },
    { "StaticSampler(s0, filter=FILTER_MIN_MAG_MIP_POINT)", "2 0 18 1 18 0 0 1 1 1 0 10 4 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, filter = FILTER_MIN_MAG_LINEAR_MIP_POINT, addressU = TEXTURE_ADDRESS_CLAMP, addressV=TEXTURE_ADDRESS_MIRROR, addressW=TEXTURE_ADDRESS_BORDER)", "2 0 18 1 18 0 14 3 2 4 0 10 4 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, addressU=TEXTURE_ADDRESS_MIRROR_ONCE, addressV=TEXTURE_ADDRESS_WRAP)", "2 0 18 1 18 0 55 5 1 1 0 10 4 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, mipLODBias=-1.5, maxAnisotropy=4, minLOD=1, maxLOD=2.25f)", "2 0 18 1 18 0 55 1 1 1 bfc00000 4 4 2 3f800000 40100000 0 0 0" },
    { "StaticSampler(s0, mipLODBias=1e1, minLOD=.5, maxLOD=+3)", "2 0 18 1 18 0 55 1 1 1 41200000 10 4 2 3f000000 40400000 0 0 0" },
    { "StaticSampler(s0, comparisonFunc=COMPARISON_LESS, filter=FILTER_COMPARISON_MIN_MAG_MIP_LINEAR)", "2 0 18 1 18 0 95 1 1 1 0 10 2 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, comparisonFunc=COMPARISON_NEVER)", "2 0 18 1 18 0 55 1 1 1 0 10 1 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, comparisonFunc=COMPARISON_ALWAYS)", "2 0 18 1 18 0 55 1 1 1 0 10 8 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, borderColor=STATIC_BORDER_COLOR_TRANSPARENT_BLACK)", "2 0 18 1 18 0 55 1 1 1 0 10 4 0 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, borderColor=STATIC_BORDER_COLOR_OPAQUE_BLACK)", "2 0 18 1 18 0 55 1 1 1 0 10 4 1 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, borderColor=STATIC_BORDER_COLOR_OPAQUE_WHITE)", "2 0 18 1 18 0 55 1 1 1 0 10 4 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, borderColor=STATIC_BORDER_COLOR_OPAQUE_BLACK_UINT)", NULL },
    { "StaticSampler(s0, maxAnisotropy=17)", NULL },
    { "StaticSampler(s0, maxAnisotropy=0)", "2 0 18 1 18 0 55 1 1 1 0 0 4 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, mipLODBias=16)", NULL },
    { "StaticSampler(s0, filter=FILTER_ANISOTROPIC)", "2 0 18 1 18 0 55 1 1 1 0 10 4 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, filter=FILTER_COMPARISON_ANISOTROPIC)", "2 0 18 1 18 0 d5 1 1 1 0 10 4 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, filter=FILTER_MINIMUM_ANISOTROPIC)", "2 0 18 1 18 0 155 1 1 1 0 10 4 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0, filter=FILTER_MAXIMUM_MIN_MAG_MIP_POINT)", "2 0 18 1 18 0 180 1 1 1 0 10 4 2 0 7f7fffff 0 0 0" },
    { "StaticSampler(s0), StaticSampler(s0)", NULL },
    { "StaticSampler(s0), CBV(b0), StaticSampler(s1), SRV(t0)", "2 2 18 2 48 0 2 0 30 3 0 3c 0 0 0 0 0 0 55 1 1 1 0 10 4 2 0 7f7fffff 0 0 0 55 1 1 1 0 10 4 2 0 7f7fffff 1 0 0" },
    { "RootFlags(0)", "2 0 18 0 18 0" },
    { "RootFlags(1)", NULL },
    { "RootFlags()", NULL },
    { "RootFlags(ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT)", "2 0 18 0 18 1" },
    { "RootFlags( ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT | DENY_VERTEX_SHADER_ROOT_ACCESS | DENY_HULL_SHADER_ROOT_ACCESS | DENY_DOMAIN_SHADER_ROOT_ACCESS | DENY_GEOMETRY_SHADER_ROOT_ACCESS | DENY_PIXEL_SHADER_ROOT_ACCESS | ALLOW_STREAM_OUTPUT )", "2 0 18 0 18 7f" },
    { "RootFlags(LOCAL_ROOT_SIGNATURE)", NULL },
    { "RootFlags(DENY_AMPLIFICATION_SHADER_ROOT_ACCESS)", NULL },
    { "RootFlags(DENY_MESH_SHADER_ROOT_ACCESS)", NULL },
    { "RootFlags(CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED)", NULL },
    { "RootFlags(SAMPLER_HEAP_DIRECTLY_INDEXED)", NULL },
    { "RootFlags(XYZ)", NULL },
    { "CBV(b0), RootFlags(ALLOW_STREAM_OUTPUT)", "2 1 18 0 30 40 2 0 24 0 0 0" },
    { "RootFlags(0), RootFlags(0)", NULL },
    { "rootflags(allow_stream_output)", "2 0 18 0 18 40" },
    { "CBV(b0), CBV(b0)", NULL },
    { "CBV(b0), CBV(b0, space=1)", "2 2 18 0 48 0 2 0 30 2 0 3c 0 0 0 0 1 0" },
    { "CBV(b0, visibility=SHADER_VISIBILITY_PIXEL), CBV(b0, visibility=SHADER_VISIBILITY_VERTEX)", "2 2 18 0 48 0 2 5 30 2 1 3c 0 0 0 0 0 0" },
    { "CBV(b0), DescriptorTable(CBV(b0))", NULL },
    { "RootConstants(num32BitConstants=63, b0), CBV(b1)", "2 2 18 0 48 0 1 0 30 2 0 3c 0 0 3f 1 0 0" },
    { "Foo(b0)", NULL },
    { "CBV(b0", NULL },
    { "CBV b0", NULL },
    { "CBV(b 0)", NULL },
    { "CBV(b00)", "2 1 18 0 30 0 2 0 24 0 0 0" },
    { "CBV(b0x1)", "2 1 18 0 30 0 2 0 24 0 0 0" },
    { "CBV(b0), /* c */ SRV(t0)", NULL },
    { "CBV(b0) // c", NULL },
    { "CBV(b0, space=4294967280)", NULL },
    { "CBV(b0, space=4294967279)", "2 1 18 0 30 0 2 0 24 0 ffffffef 0" },
    { "CBV(b0,)", NULL },
    { "DescriptorTable(CBV(b0),)", NULL },
    { "  CBV ( b0 , space = 1 ) ", "2 1 18 0 30 0 2 0 24 0 1 0" },
    { "CBV(b0), DescriptorTable(SRV(t0,numDescriptors=9), UAV(u0,numDescriptors=3))", "2 2 18 0 74 0 2 0 30 0 0 3c 0 0 0 2 44 0 9 0 0 0 ffffffff 1 3 0 0 0 ffffffff" },
    { "RootConstants(num32BitConstants=3,b0), DescriptorTable(SRV(t0,numDescriptors=4), UAV(u0,numDescriptors=3)), UAV(u3), SRV(t4)", "2 4 18 0 a4 0 1 0 48 0 0 54 4 0 8c 3 0 98 0 0 3 2 5c 0 4 0 0 0 ffffffff 1 3 0 0 0 ffffffff 3 0 0 4 0 0" },
};

typedef struct _PROFILE_TEST
{
    const char *Source;
    const char *Profile;
    HRESULT Result;
    const char *Parts;
} PROFILE_TEST;

static const PROFILE_TEST Profiles[] =
{
    { "[RootSignature(\"CBV(b0)\")] [numthreads(1,1,1)] void main() {}", "cs_5_1", S_OK, "RDEF ISGN OSGN SHEX STAT RTS0" },
    { "[RootSignature(\"CBV(b0)\")] [numthreads(1,1,1)] void main() {}", "cs_5_0", S_OK, "RDEF ISGN OSGN SHEX STAT RTS0" },
    { "[RootSignature(\"CBV(b0)\")] float4 main() : SV_Target { return 0; }", "ps_5_1", S_OK, "RDEF ISGN OSGN SHEX STAT RTS0" },
    { "[RootSignature(\"CBV(b0)\")] float4 main() : SV_Position { return 0; }", "vs_5_1", S_OK, "RDEF ISGN OSGN SHEX STAT RTS0" },
    { "[RootSignature(\"CBV(b0)\")] float4 main() : SV_Position { return 0; }", "vs_5_0", S_OK, "RDEF ISGN OSGN SHEX STAT RTS0" },
    { "[RootSignature(\"CBV(b0),\" \"SRV(t0)\")] [numthreads(1,1,1)] void main() {}", "cs_5_1", S_OK, "RDEF ISGN OSGN SHEX STAT RTS0" },
    { "[RootSignature(\"CBV(b0)\")] [numthreads(1,1,1)] void main() {}", "cs_4_0", E_FAIL, NULL },
    { "[RootSignature(\"CBV(b0)\")] [RootSignature(\"SRV(t0)\")] [numthreads(1,1,1)] void main() {}", "cs_5_1", E_FAIL, NULL },
    { "[rootsignature(\"CBV(b0)\")] [numthreads(1,1,1)] void main() {}", "cs_5_1", S_OK, "RDEF ISGN OSGN SHEX STAT" },
    { "[RootSignature] [numthreads(1,1,1)] void main() {}", "cs_5_1", S_OK, "RDEF ISGN OSGN SHEX STAT" },
    { "[RootSignature(\"CBV(b0)\", \"SRV(t0)\")] [numthreads(1,1,1)] void main() {}", "cs_5_1", S_OK, "RDEF ISGN OSGN SHEX STAT" },
    { "[RootSignature(1)] [numthreads(1,1,1)] void main() {}", "cs_5_1", S_OK, "RDEF ISGN OSGN SHEX STAT" },
    { "[RootSignature(\"CBV(b0)\")] void f() {} [numthreads(1,1,1)] void main() { f(); }", "cs_5_1", S_OK, "RDEF ISGN OSGN SHEX STAT" },
    { "struct P { float4 v : POSITION; }; struct C { float e[3] : SV_TessFactor; float i : SV_InsideTessFactor; }; "
      "C f() { C c; c.e[0] = c.e[1] = c.e[2] = c.i = 1; return c; } "
      "[RootSignature(\"CBV(b0)\")] [domain(\"tri\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")] "
      "[outputcontrolpoints(3)] [patchconstantfunc(\"f\")] "
      "float4 main(InputPatch<P, 3> p, uint i : SV_OutputControlPointID) : POSITION { return p[i].v; }", "hs_5_0", S_OK, "RDEF ISGN OSGN PCSG SHEX STAT RTS0" },
    { "[RootSignature(\"CBV(b0)\")] float4 main(min16float4 a : A) : SV_Target { return a; }", "ps_5_0", S_OK, "RDEF ISG1 OSG1 SHEX SFI0 STAT RTS0" },
};

static HRESULT Compile(const char *Source, const char *Profile, ID3DBlob **Code)
{
    ID3DBlob *Messages = NULL;
    HRESULT Hr;

    *Code = NULL;
    Hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, "main", Profile, 0, 0, Code, &Messages);
    if (Messages)
        ID3D10Blob_Release(Messages);
    return Hr;
}

static void ListParts(ID3DBlob *Code, char *Parts, SIZE_T PartsSize, char *Words, SIZE_T WordsSize)
{
    const BYTE *Data = ID3D10Blob_GetBufferPointer(Code);
    UINT i, k, Count, Offset, Size, Value;

    *Parts = *Words = 0;
    memcpy(&Count, Data + 28, sizeof(Count));
    for (i = 0; i < Count; i++)
    {
        memcpy(&Offset, Data + 32 + i * sizeof(UINT), sizeof(Offset));
        memcpy(&Size, Data + Offset + 4, sizeof(Size));
        ok(Offset + 8 + Size <= ID3D10Blob_GetBufferSize(Code), "Part %u ends outside the code\n", i);
        if (Offset + 8 + Size > ID3D10Blob_GetBufferSize(Code))
            return;
        snprintf(Parts + strlen(Parts), PartsSize - strlen(Parts), "%s%.4s", i ? " " : "", (const char *)Data + Offset);
        if (memcmp(Data + Offset, "RTS0", 4))
            continue;
        for (k = 0; k < Size / sizeof(UINT); k++)
        {
            memcpy(&Value, Data + Offset + 8 + k * sizeof(UINT), sizeof(Value));
            snprintf(Words + strlen(Words), WordsSize - strlen(Words), "%s%x", k ? " " : "", Value);
        }
    }
}

static void Test_Text(void)
{
    char Source[1024], Parts[128], Words[1024];
    ID3DBlob *Code;
    HRESULT Hr;
    UINT i;

    for (i = 0; i < _countof(Tests); i++)
    {
        snprintf(Source, sizeof(Source), "[RootSignature(\"%s\")] [numthreads(1,1,1)] void main() {}", Tests[i].Text);
        Hr = Compile(Source, "cs_5_1", &Code);
        ok(Hr == (Tests[i].Words ? S_OK : E_FAIL), "'%s': %#lx\n", Tests[i].Text, Hr);
        if (!Code)
            continue;
        ListParts(Code, Parts, sizeof(Parts), Words, sizeof(Words));
        ok(Tests[i].Words && !strcmp(Words, Tests[i].Words), "'%s': '%s'\n", Tests[i].Text, Words);
        ID3D10Blob_Release(Code);
    }
}

static void Test_Profiles(void)
{
    char Parts[128], Words[1024];
    ID3DBlob *Code;
    HRESULT Hr;
    UINT i;

    for (i = 0; i < _countof(Profiles); i++)
    {
        Hr = Compile(Profiles[i].Source, Profiles[i].Profile, &Code);
        ok(Hr == Profiles[i].Result, "%u: %#lx\n", i, Hr);
        if (!Code)
            continue;
        ListParts(Code, Parts, sizeof(Parts), Words, sizeof(Words));
        ok(Profiles[i].Parts && !strcmp(Parts, Profiles[i].Parts), "%u: '%s'\n", i, Parts);
        ID3D10Blob_Release(Code);
    }
}

static void Test_Parts(void)
{
    static const char Expected[] = "2 2 18 0 5c 0 2 0 30 0 0 3c 0 0 0 1 44 0 1 0 0 0 ffffffff";
    static const char Source[] = "[RootSignature(\"CBV(b0), DescriptorTable(SRV(t0))\")] [numthreads(1,1,1)] void main() {}";
    ID3D12VersionedRootSignatureDeserializer *Deserializer = NULL;
    char Parts[128], Words[1024];
    ID3DBlob *Code, *Part;
    DESERIALIZE Deserialize;
    HMODULE Module;
    HRESULT Hr;

    Hr = Compile(Source, "cs_5_1", &Code);
    ok(Hr == S_OK, "D3DCompile: %#lx\n", Hr);
    if (!Code)
        return;

    Part = NULL;
    Hr = D3DGetBlobPart(ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code), D3D_BLOB_ROOT_SIGNATURE, 0, &Part);
    ok(Hr == S_OK, "D3DGetBlobPart: %#lx\n", Hr);
    if (Part)
    {
        ListParts(Part, Parts, sizeof(Parts), Words, sizeof(Words));
        ok(!strcmp(Parts, "RTS0"), "'%s'\n", Parts);
        ok(!strcmp(Words, Expected), "'%s'\n", Words);
        ID3D10Blob_Release(Part);
    }

    Part = NULL;
    Hr = D3DStripShader(ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code), D3DCOMPILER_STRIP_ROOT_SIGNATURE, &Part);
    ok(Hr == S_OK, "D3DStripShader: %#lx\n", Hr);
    if (Part)
    {
        ListParts(Part, Parts, sizeof(Parts), Words, sizeof(Words));
        ok(!strcmp(Parts, "RDEF ISGN OSGN SHEX STAT"), "'%s'\n", Parts);
        ID3D10Blob_Release(Part);
    }

    Part = NULL;
    Hr = D3DStripShader(ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code), D3DCOMPILER_STRIP_REFLECTION_DATA, &Part);
    ok(Hr == S_OK, "D3DStripShader: %#lx\n", Hr);
    if (Part)
    {
        ListParts(Part, Parts, sizeof(Parts), Words, sizeof(Words));
        ok(!strcmp(Parts, "ISGN OSGN SHEX RTS0"), "'%s'\n", Parts);
        ID3D10Blob_Release(Part);
    }

    Module = LoadLibraryW(L"d3d12.dll");
    ok(Module != NULL, "d3d12.dll: %lu\n", GetLastError());
    Deserialize = Module ? (DESERIALIZE)GetProcAddress(Module, "D3D12CreateVersionedRootSignatureDeserializer") : NULL;
    ok(Deserialize != NULL, "D3D12CreateVersionedRootSignatureDeserializer is missing\n");
    if (Deserialize)
    {
        Hr = Deserialize(ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code),
                         &IID_ID3D12VersionedRootSignatureDeserializer, (void **)&Deserializer);
        ok(Hr == S_OK, "Deserialize: %#lx\n", Hr);
        if (Deserializer)
            ID3D12VersionedRootSignatureDeserializer_Release(Deserializer);
    }
    if (Module)
        FreeLibrary(Module);
    ID3D10Blob_Release(Code);
}

static void Test_DecimalSeparator(void)
{
    static const struct
    {
        const char *Name;
        const char *Separator;
    } Locales[] = { { "C", "." }, { "German_Germany.1252", "," }, { "French_France.1252", "," } };
    static const char Source[] = "[RootSignature(\"StaticSampler(s0, mipLODBias=0.5f, minLOD=.25, maxLOD=2.5)\")] [numthreads(1,1,1)] void main() {}";
    static const char Expected[] = "2 0 18 1 18 0 55 1 1 1 3f000000 10 4 2 3e800000 40200000 0 0 0";
    char Parts[256], Words[1024];
    ID3DBlob *Code;
    HRESULT Hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Locales); i++)
    {
        ok(setlocale(LC_NUMERIC, Locales[i].Name) != NULL, "%s: the locale is missing\n", Locales[i].Name);
        ok(!strcmp(localeconv()->decimal_point, Locales[i].Separator), "%s: decimal separator '%s'\n",
           Locales[i].Name, localeconv()->decimal_point);
        Hr = Compile(Source, "cs_5_1", &Code);
        ok(Hr == S_OK, "%s: %#lx\n", Locales[i].Name, Hr);
        if (!Code)
            continue;
        ListParts(Code, Parts, sizeof(Parts), Words, sizeof(Words));
        ok(!strcmp(Words, Expected), "%s: '%s', expected '%s'\n", Locales[i].Name, Words, Expected);
        ID3D10Blob_Release(Code);
    }
    setlocale(LC_NUMERIC, "C");
}

START_TEST(RootSignatures)
{
    Test_Text();
    Test_DecimalSeparator();
    Test_Profiles();
    Test_Parts();
}
