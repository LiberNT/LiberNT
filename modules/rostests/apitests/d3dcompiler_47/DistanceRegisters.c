/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the registers the shader compiler gives to clip and cull distances
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <initguid.h>
#include <d3dcompiler.h>
#include <d3d11shader.h>

typedef struct _DISTANCE_TEST
{
    const char *First;
    const char *Second;
    const char *FirstKind;
    const char *SecondKind;
    const char *Registers;
    HRESULT PixelResult;
} DISTANCE_TEST;

/* The registers are those of the two distances, then those of two ordinary values with the same declarations. */
static const DISTANCE_TEST Tests[] =
{
    { "float", "float", "SV_ClipDistance0", "SV_ClipDistance1", "1.1 1.2 2.1 2.2" },
    { "linear float", "linear float", "SV_ClipDistance0", "SV_ClipDistance1", "1.1 1.2 2.1 2.2" },
    { "linear float", "linear float", "SV_CullDistance0", "SV_CullDistance1", "1.1 1.2 2.1 2.2" },
    { "linear float", "linear float", "SV_ClipDistance0", "SV_CullDistance0", "1.1 1.2 2.1 2.2" },
    { "centroid float", "centroid float", "SV_ClipDistance0", "SV_ClipDistance1", "1.1 2.1 3.1 3.2" },
    { "centroid float", "centroid float", "SV_CullDistance0", "SV_CullDistance1", "1.1 2.1 3.1 3.2" },
    { "centroid float", "centroid float", "SV_ClipDistance0", "SV_CullDistance0", "1.1 2.1 3.1 3.2" },
    { "sample float", "sample float", "SV_ClipDistance0", "SV_ClipDistance1", "1.1 2.1 3.1 3.2" },
    { "sample float", "sample float", "SV_CullDistance0", "SV_CullDistance1", "1.1 2.1 3.1 3.2" },
    { "centroid float2", "centroid float2", "SV_ClipDistance0", "SV_ClipDistance1", "1.3 2.3 3.3 3.c" },
    { "sample float3", "sample float", "SV_ClipDistance0", "SV_CullDistance0", "1.7 2.1 3.7 3.8" },
    { "linear float", "centroid float", "SV_ClipDistance0", "SV_ClipDistance1", "1.1 2.1 3.1 4.1" },
    { "centroid float", "linear float", "SV_ClipDistance0", "SV_ClipDistance1", "1.1 2.1 3.1 4.1" },
    { "centroid float", "sample float", "SV_ClipDistance0", "SV_ClipDistance1", "1.1 2.1 3.1 4.1" },
    { "noperspective float", "noperspective float", "SV_ClipDistance0", "SV_ClipDistance1", "1.1 2.1 3.1 3.2", E_FAIL },
    { "noperspective centroid float", "noperspective centroid float", "SV_CullDistance0", "SV_CullDistance1", "1.1 2.1 3.1 3.2", E_FAIL },
    { "nointerpolation float", "nointerpolation float", "SV_ClipDistance0", "SV_ClipDistance1", "1.1 2.1 3.1 3.2", E_FAIL },
};

static void Describe(ID3DBlob *Code, BOOL Output, char *Text)
{
    ID3D11ShaderReflection *Reflection;
    D3D11_SIGNATURE_PARAMETER_DESC Desc;
    HRESULT Hr;
    UINT i;

    *Text = 0;
    Hr = D3DReflect(ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code), &IID_ID3D11ShaderReflection, (void **)&Reflection);
    ok(Hr == S_OK, "D3DReflect: %#lx\n", Hr);
    if (Hr != S_OK)
        return;
    for (i = 1; i < 5; i++)
    {
        if (Output)
            Hr = Reflection->lpVtbl->GetOutputParameterDesc(Reflection, i, &Desc);
        else
            Hr = Reflection->lpVtbl->GetInputParameterDesc(Reflection, i, &Desc);
        ok(Hr == S_OK, "parameter %u: %#lx\n", i, Hr);
        if (Hr != S_OK)
            break;
        Text += sprintf(Text, "%s%u.%x", i > 1 ? " " : "", Desc.Register, Desc.Mask);
    }
    Reflection->lpVtbl->Release(Reflection);
}

static void CheckStage(const DISTANCE_TEST *Test, const char *Entry, const char *Target, BOOL Output, HRESULT Expected)
{
    static const char Source[] =
        "struct V { float4 p : SV_Position; FIRST a : KIND0; SECOND b : KIND1; FIRST c : C; SECOND d : D; };\n"
        "V vs(float4 p : P) { V v; v.p = p; v.a = p.x; v.b = p.y; v.c = p.z; v.d = p.w; return v; }\n"
        "float4 ps(V v) : SV_Target { return float4(v.a.x, v.b.x, v.c.x, v.d.x); }\n"
        "[maxvertexcount(1)] void gs(point float4 p[1] : P, inout PointStream<V> s)\n"
        "{ V v; v.p = p[0]; v.a = p[0].x; v.b = p[0].y; v.c = p[0].z; v.d = p[0].w; s.Append(v); }\n";
    const D3D_SHADER_MACRO Macros[] =
    {
        { "FIRST", Test->First }, { "SECOND", Test->Second }, { "KIND0", Test->FirstKind }, { "KIND1", Test->SecondKind }, { NULL, NULL }
    };
    ID3DBlob *Code = NULL;
    char Text[96];
    HRESULT Hr;

    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, Macros, NULL, Entry, Target, 0, 0, &Code, NULL);
    ok(Hr == Expected, "%s, %s %s, %s %s: compile: %#lx, expected %#lx\n", Target, Test->First, Test->FirstKind,
       Test->Second, Test->SecondKind, Hr, Expected);
    if (Hr != S_OK || Expected != S_OK)
    {
        if (Code)
            ID3D10Blob_Release(Code);
        return;
    }
    Describe(Code, Output, Text);
    ok(!strcmp(Text, Test->Registers), "%s, %s %s, %s %s: registers %s, expected %s\n", Target, Test->First, Test->FirstKind,
       Test->Second, Test->SecondKind, Text, Test->Registers);
    ID3D10Blob_Release(Code);
}

/* All the distances of a shader have to fit in two registers. */
static void CheckThree(const char *Mode, HRESULT Expected)
{
    static const char Source[] =
        "struct V { float4 p : SV_Position; MODE float a : SV_ClipDistance0; MODE float b : SV_ClipDistance1; MODE float c : SV_CullDistance0; };\n"
        "V vs(float4 p : P) { V v; v.p = p; v.a = p.x; v.b = p.y; v.c = p.z; return v; }\n";
    const D3D_SHADER_MACRO Macros[] = { { "MODE", Mode }, { NULL, NULL } };
    ID3DBlob *Code = NULL;
    HRESULT Hr;

    Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, Macros, NULL, "vs", "vs_5_0", 0, 0, &Code, NULL);
    ok(Hr == Expected, "three %s distances: %#lx, expected %#lx\n", Mode, Hr, Expected);
    if (Code)
        ID3D10Blob_Release(Code);
}

START_TEST(DistanceRegisters)
{
    UINT i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        CheckStage(&Tests[i], "vs", "vs_5_0", TRUE, S_OK);
        CheckStage(&Tests[i], "gs", "gs_5_0", TRUE, S_OK);
        CheckStage(&Tests[i], "ps", "ps_5_0", FALSE, Tests[i].PixelResult);
    }
    CheckThree("linear", S_OK);
    CheckThree("centroid", E_FAIL);
    CheckThree("sample", E_FAIL);
    CheckThree("noperspective", E_FAIL);
}
