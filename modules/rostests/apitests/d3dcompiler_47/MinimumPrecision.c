/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the minimum precision the shader compiler records in the signatures of a shader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <initguid.h>
#include <d3dcompiler.h>

#define CHUNK_ISGN 0x4e475349
#define CHUNK_ISG1 0x31475349
#define CHUNK_OSGN 0x4e47534f
#define CHUNK_OSG1 0x3147534f
#define CHUNK_OSG5 0x3547534f
#define CHUNK_PCSG 0x47534350
#define CHUNK_PSG1 0x31475350

#define PATCH "struct P { float4 a : A; }; struct F { float e[3] : SV_TessFactor; min16float i : SV_InsideTessFactor; min16float2 b : B; }; "

/* name index:minimum precision, as D3D_MIN_PRECISION: 0 full, 1 float 16, 2 float 2.8, 4 sint 16, 5 uint 16.
   A signature without the field is written with '-'. */
static const struct
{
    const char *Target;
    const char *Source;
    const char *Input;
    const char *Output;
    const char *Patch;
} Tests[] =
{
    { "ps_5_0", "float4 main(float4 a : A) : SV_Target { return a; }", "A0:-", "SV_Target0:-" },
    { "ps_5_0", "float4 main(min16float4 a : A) : SV_Target { return a; }", "A0:1", "SV_Target0:0" },
    { "ps_5_0", "float4 main(min10float4 a : A) : SV_Target { return a; }", "A0:2", "SV_Target0:0" },
    { "ps_5_0", "float4 main(nointerpolation min16int4 a : A) : SV_Target { return a; }", "A0:4", "SV_Target0:0" },
    { "ps_5_0", "float4 main(nointerpolation min12int4 a : A) : SV_Target { return a; }", "A0:4", "SV_Target0:0" },
    { "ps_5_0", "float4 main(nointerpolation min16uint4 a : A) : SV_Target { return a; }", "A0:5", "SV_Target0:0" },
    { "ps_5_0", "min16float4 main(float4 a : A) : SV_Target { return a; }", "A0:0", "SV_Target0:1" },
    { "ps_5_0", "min16uint4 main(float4 a : A) : SV_Target { return a; }", "A0:0", "SV_Target0:5" },
    { "ps_5_0", "min16int4 main(float4 a : A) : SV_Target { return a; }", "A0:0", "SV_Target0:4" },
    { "ps_5_0", "float4 main(min16float a : A, min10float2 b : B, float c : C) : SV_Target { return a + b.xyxy + c; }", "A0:1 B0:2 C0:0", "SV_Target0:0" },
    { "ps_5_0", "float4 main(min16float2 a[2] : A) : SV_Target { return float4(a[0], a[1]); }", "A0:1 A1:1", "SV_Target0:0" },
    { "ps_5_0", "float4 main(min16float2x2 a : A) : SV_Target { return float4(a[0], a[1]); }", "A0:1 A1:1", "SV_Target0:0" },
    { "ps_5_0", "struct S { min16float4 a : A; float b : B; min10float3 c : C; }; float4 main(S s) : SV_Target { return s.a + s.b + s.c.xyzx; }", "A0:1 B0:0 C0:2", "SV_Target0:0" },
    { "ps_5_0", "typedef min16float4 T; float4 main(T a : A) : SV_Target { return a; }", "A0:1", "SV_Target0:0" },
    { "ps_5_0", "float4 main(half4 a : A) : SV_Target { return a; }", "A0:-", "SV_Target0:-" },
    { "vs_5_0", "struct S { float4 p : SV_Position; min16float4 a : A; min10float b : B; }; S main(float4 p : P) { S s; s.p = s.a = p; s.b = p.x; return s; }", "P0:0", "SV_Position0:0 A0:1 B0:2" },
    { "vs_5_0", "float4 main(min16float4 p : P, min16uint i : I) : SV_Position { return p + i; }", "P0:1 I0:5", "SV_Position0:0" },
    { "vs_5_0", "void main(float4 p : P, out min16float4 a : A, out min16int b : B) { a = p; b = p.x; }", "P0:0", "A0:1 B0:4" },
    { "vs_4_0", "float4 main(min16float4 p : P) : SV_Position { return p; }", "P0:1", "SV_Position0:0" },
    { "gs_5_0", "struct S { float4 p : SV_Position; min16float2 a : A; }; [maxvertexcount(1)] void main(point S i[1], inout PointStream<S> o) { o.Append(i[0]); }", "SV_Position0:0 A0:1", "SV_Position0:0 A0:1" },
    { "hs_5_0", PATCH "F f(InputPatch<P, 3> p) { F r; r.e[0] = r.e[1] = r.e[2] = r.i = p[0].a.x; r.b = p[1].a.xy; return r; } "
      "[domain(\"tri\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(3)] [patchconstantfunc(\"f\")] "
      "P main(InputPatch<P, 3> p, uint i : SV_OutputControlPointID) { return p[i]; }", "A0:0", "A0:0", "SV_TessFactor0:0 B0:1 SV_TessFactor1:0 SV_TessFactor2:0 SV_InsideTessFactor0:1" },
    { "ds_5_0", PATCH "[domain(\"tri\")] float4 main(F f, float3 l : SV_DomainLocation, const OutputPatch<P, 3> p) : SV_Position { return p[0].a * l.x + f.b.xyxy; }",
      "A0:0", "SV_Position0:0", "SV_TessFactor0:0 B0:1 SV_TessFactor1:0 SV_TessFactor2:0 SV_InsideTessFactor0:1" },
};

static void Describe(const DWORD *Container, DWORD Plain, DWORD Precise, char *Text, size_t Size)
{
    DWORD Part, Index;

    Text[0] = 0;
    for (Part = 0; Part < Container[7]; Part++)
    {
        const DWORD *Chunk = (const DWORD *)((const BYTE *)Container + Container[8 + Part]);
        const BYTE *Data = (const BYTE *)(Chunk + 2);
        const DWORD Words = Chunk[0] == Precise ? 8 : Chunk[0] == CHUNK_OSG5 ? 7 : 6;

        if (Chunk[0] != Plain && Chunk[0] != Precise && (Plain != CHUNK_OSGN || Chunk[0] != CHUNK_OSG5))
            continue;
        for (Index = 0; Index < Chunk[2]; Index++)
        {
            const DWORD *Entry = Chunk + 4 + Index * Words, *Name = Entry + (Words != 6);
            const size_t Used = strlen(Text);

            if (Words == 8)
                snprintf(Text + Used, Size - Used, "%s%s%lu:%lu", Index ? " " : "", (const char *)Data + Name[0], Name[1], Entry[7]);
            else
                snprintf(Text + Used, Size - Used, "%s%s%lu:-", Index ? " " : "", (const char *)Data + Name[0], Name[1]);
        }
    }
}

START_TEST(MinimumPrecision)
{
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(Tests); Index++)
    {
        ID3DBlob *Code = NULL, *Messages = NULL;
        char Text[256];
        HRESULT Hr;

        Hr = D3DCompile(Tests[Index].Source, strlen(Tests[Index].Source), NULL, NULL, NULL, "main", Tests[Index].Target, 0, 0, &Code, &Messages);
        ok(Hr == S_OK, "%u, %s: %#lx %s\n", Index, Tests[Index].Source, Hr, Messages ? (char *)ID3D10Blob_GetBufferPointer(Messages) : "");
        if (Messages)
            ID3D10Blob_Release(Messages);
        if (FAILED(Hr))
            continue;
        Describe(ID3D10Blob_GetBufferPointer(Code), CHUNK_ISGN, CHUNK_ISG1, Text, sizeof(Text));
        ok(!strcmp(Text, Tests[Index].Input), "%u, %s: input %s, expected %s\n", Index, Tests[Index].Source, Text, Tests[Index].Input);
        Describe(ID3D10Blob_GetBufferPointer(Code), CHUNK_OSGN, CHUNK_OSG1, Text, sizeof(Text));
        ok(!strcmp(Text, Tests[Index].Output), "%u, %s: output %s, expected %s\n", Index, Tests[Index].Source, Text, Tests[Index].Output);
        Describe(ID3D10Blob_GetBufferPointer(Code), CHUNK_PCSG, CHUNK_PSG1, Text, sizeof(Text));
        ok(!strcmp(Text, Tests[Index].Patch ? Tests[Index].Patch : ""), "%u, %s: patch constants %s, expected %s\n", Index, Tests[Index].Source, Text, Tests[Index].Patch ? Tests[Index].Patch : "none");
        ID3D10Blob_Release(Code);
    }
}
