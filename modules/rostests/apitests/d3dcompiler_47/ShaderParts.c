/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names and order of the parts of a compiled shader
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>

#include <stdio.h>

#define COBJMACROS
#include <d3dcompiler.h>

#define HULL_TYPES \
    "struct P { float4 v : POSITION; }; struct C { float e[3] : SV_TessFactor; float i : SV_InsideTessFactor; }; " \
    "C f() { C c; c.e[0] = c.e[1] = c.e[2] = c.i = 1; return c; } "
#define HULL_SHADER \
    "[domain(\"tri\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(3)] " \
    "[patchconstantfunc(\"f\")] float4 main(InputPatch<P, 3> p, uint i : SV_OutputControlPointID) : POSITION { return p[i].v; }"
#define DOMAIN_SHADER \
    "[domain(\"tri\")] float4 main(float e[3] : SV_TessFactor, float i : SV_InsideTessFactor) : SV_Position { return i; }"
static const struct
{
    const char *Source, *Profile, *Parts;
}
Tests[] =
{
    { "[numthreads(1,1,1)] void main() {}", "cs_5_1", "RDEF ISGN OSGN SHEX STAT" },
    { "[numthreads(1,1,1)] void main() {}", "cs_4_0", "RDEF ISGN OSGN SHEX STAT" },
    { "float4 main() : SV_Target { return 0; }", "ps_4_0", "RDEF ISGN OSGN SHDR STAT" },
    { "float4 main() : SV_Target { return 0; }", "ps_4_1", "RDEF ISGN OSGN SHDR STAT" },
    { "float4 main() : SV_Position { return 0; }", "vs_4_0", "RDEF ISGN OSGN SHDR STAT" },
    { HULL_TYPES HULL_SHADER, "hs_5_0", "RDEF ISGN OSGN PCSG SHEX STAT" },
    { DOMAIN_SHADER, "ds_5_0", "RDEF ISGN PCSG OSGN SHEX STAT" },
    { "float4 main(min16float4 a : A) : SV_Target { return a; }", "ps_5_0", "RDEF ISG1 OSG1 SHEX SFI0 STAT" },
};

START_TEST(ShaderParts)
{
    UINT i, k, Count, Offset;
    char Parts[128];
    const BYTE *Data;
    ID3DBlob *Code;
    HRESULT Hr;

    for (i = 0; i < _countof(Tests); i++)
    {
        Code = NULL;
        Hr = D3DCompile(Tests[i].Source, strlen(Tests[i].Source), NULL, NULL, NULL, "main", Tests[i].Profile, 0, 0, &Code, NULL);
        ok(Hr == S_OK, "%u: %#lx\n", i, Hr);
        if (!Code)
            continue;
        Data = ID3D10Blob_GetBufferPointer(Code);
        memcpy(&Count, Data + 28, sizeof(Count));
        *Parts = 0;
        for (k = 0; k < Count; k++)
        {
            memcpy(&Offset, Data + 32 + k * sizeof(UINT), sizeof(Offset));
            snprintf(Parts + strlen(Parts), sizeof(Parts) - strlen(Parts), "%s%.4s", k ? " " : "", (const char *)Data + Offset);
        }
        ok(!strcmp(Parts, Tests[i].Parts), "%u: '%s'\n", i, Parts);
        ID3D10Blob_Release(Code);
    }
}
