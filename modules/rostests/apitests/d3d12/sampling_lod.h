/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Choice of mip levels from gradients, samplers, views and resource clamps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define LOD_WIDTH 64u
#define LOD_HEIGHT 32u
#define LOD_MIPS 7u
#define LOD_OPS 15u
#define LOD_REFERENCE 15.0f

enum
{
    LOD_SAMPLE,
    LOD_BIAS,
    LOD_LEVEL,
    LOD_GRADIENT,
    LOD_QUERY,
    LOD_LOAD_1,
    LOD_LOAD_3,
    LOD_GATHER,
    LOD_COMPARE,
    LOD_COMPARE_ZERO,
    LOD_COMPARE_GATHER,
    LOD_SIZE,
    LOD_COMPARE_LOW,
    LOD_COMPARE_GATHER_LOW,
    LOD_ONE_CHANNEL,
};

struct LOD_CONSTANTS
{
    float Step[2], Level, Bias;
};

struct LOD_CASE
{
    UINT First, Mips, Filter, Anisotropy;
    float ResourceMin, SamplerBias, MinLod, MaxLod;
    float Texels[2];
    struct LOD_CONSTANTS Constants;
};

typedef float LOD_VALUE[4];

static const char LodVertexShader[] =
    "float4 main(uint i : SV_VertexID) : SV_Position { return float4(i == 2 ? 3 : -1, i == 1 ? 3 : -1, 0, 1); }\n";

static const char LodPixelShader[] =
    "cbuffer K : register(b0) { float2 step; float level; float bias; };\n"
    "Texture2D<float4> a : register(t0);\n"
    "Texture2D<float> b : register(t1);\n"
    "Texture2D<float4> c : register(t2);\n"
    "SamplerState s : register(s0);\n"
    "SamplerComparisonState t : register(s1);\n"
    "float4 main(float4 p : SV_Position) : SV_Target\n"
    "{\n"
    "    float2 at = p.xy * step + 0.3; float4 r[15]; uint w, h, n;\n"
    "    r[0] = a.Sample(s, at);\n"
    "    r[1] = a.SampleBias(s, at, bias);\n"
    "    r[2] = a.SampleLevel(s, at, level);\n"
    "    r[3] = a.SampleGrad(s, at, float2(step.x, 0), float2(0, step.y));\n"
    "    r[4] = float4(a.CalculateLevelOfDetail(s, at), a.CalculateLevelOfDetailUnclamped(s, at), 0, 0);\n"
    "    r[5] = a.Load(int3(0, 0, 1));\n"
    "    r[6] = a.Load(int3(0, 0, 3));\n"
    "    r[7] = a.Gather(s, at);\n"
    "    r[8] = b.SampleCmp(t, at, 15);\n"
    "    r[9] = b.SampleCmpLevelZero(t, at, 15);\n"
    "    r[10] = b.GatherCmp(t, at, 15);\n"
    "    a.GetDimensions(0, w, h, n); r[11] = float4(w, h, n, 1);\n"
    "    r[12] = b.SampleCmp(t, at, -1);\n"
    "    r[13] = b.GatherCmp(t, at, -1);\n"
    "    r[14] = c.Sample(s, at);\n"
    "    return r[(uint)p.x / 2];\n"
    "}\n";

static float LodTexel(UINT Mip, UINT Channel)
{
    return 10.0f * (Mip + 1) + Channel;
}

static BOOL LodNext(UINT Number, LOD_CASE *Case)
{
    static const UINT Views[][2] = { { 0, LOD_MIPS }, { 1, 3 }, { 2, 5 }, { 3, 1 } };
    static const float Clamps[] = { 0, 0.1f, 1, 1.125f, 2.5f, 3, 3.5f, 4.375f, 6, 6.125f, 9 };
    static const float Texels[][2] = { { 1, 1 }, { 0.25f, 0.125f }, { 2, 2 }, { 3, 2.5f }, { 11, 5 }, { 0.75f, 0.75f }, { 1.5f, 1.4375f }, { 200, 100 } };
    static const float Samplers[][3] = { { 0, -100, 100 }, { -1.5f, -100, 100 }, { 0.5f, -100, 100 }, { 0, 1.25f, 3 }, { 0, 0, 0 }, { 0, 2, 1 }, { 0.75f, 0.5f, 0.5f }, { 0, -100, 2.25f } };
    static const float Levels[] = { -2, 0.25f, 1.5f, 2.75f, 9, 0, 1 };
    static const float Biases[] = { 1.25f, -0.5f, 0, 3 };
    const UINT Filters = 3;
    UINT View, Clamp;

    if (Number >= ARRAYSIZE(Views) * ARRAYSIZE(Clamps) * ARRAYSIZE(Samplers) * Filters)
        return FALSE;
    memset(Case, 0, sizeof(*Case));
    View = Number % ARRAYSIZE(Views);
    Clamp = Number / ARRAYSIZE(Views) % ARRAYSIZE(Clamps);
    Case->First = Views[View][0];
    Case->Mips = Views[View][1];
    Case->ResourceMin = Clamps[Clamp];
    Number /= ARRAYSIZE(Views) * ARRAYSIZE(Clamps);
    Case->SamplerBias = Samplers[Number % ARRAYSIZE(Samplers)][0];
    Case->MinLod = Samplers[Number % ARRAYSIZE(Samplers)][1];
    Case->MaxLod = Samplers[Number % ARRAYSIZE(Samplers)][2];
    Number = Number * 5 + View * 3 + Clamp;
    Case->Texels[0] = Texels[Number % ARRAYSIZE(Texels)][0];
    Case->Texels[1] = Texels[Number % ARRAYSIZE(Texels)][1];
    Case->Constants.Step[0] = Case->Texels[0] / (LOD_WIDTH >> Case->First);
    Case->Constants.Step[1] = Case->Texels[1] / (LOD_HEIGHT >> Case->First);
    Case->Constants.Level = Levels[Number % ARRAYSIZE(Levels)];
    Case->Constants.Bias = Biases[Number % ARRAYSIZE(Biases)];
    /* Points, linear between the levels, anisotropic. */
    Case->Filter = Number / 5 / ARRAYSIZE(Samplers);
    Case->Filter = Case->Filter == 0 ? 0x14 : Case->Filter == 1 ? 0x15 : 0x55;
    Case->Anisotropy = Case->Filter == 0x55 ? 16 : 1;
    return TRUE;
}

/*
 * Windows' software adapter departs from the specification: views of one level ignore the resource clamp unless the
 * filter is anisotropic, gathers measure it from the first level of the resource, queries of an empty view return 0
 * twice, its missing channels read as 0, and the limits of samplers without mip filter lose their fraction.
 */
static BOOL LodQuirks(void)
{
    return !is_reactos();
}

static void LodLevel(const LOD_CASE *Case, float Lod, float Bias, BOOL Anisotropic, BOOL Compare, float *Value, float *Clamped)
{
    const float Last = Case->Mips - 1.0f, ViewMin = Case->ResourceMin - Case->First;
    const BOOL Whole = LodQuirks() && !(Case->Filter & 1);
    float Level = Lod + Case->SamplerBias + Bias, Part;
    UINT Mip;

    memset(Value, 0, sizeof(LOD_VALUE));
    *Clamped = 0;
    if (ViewMin > Last && !(LodQuirks() && Case->Mips == 1 && !Anisotropic))
        return;
    if (Whole)
        Level = max(max(floorf(Case->MinLod), min(floorf(Case->MaxLod), floorf(Level + 0.5f))), floorf(ViewMin));
    else
        Level = max(max(Case->MinLod, min(Case->MaxLod, Level)), ViewMin);
    Level = min(max(Level, 0.0f), Last);
    *Clamped = Level;
    if (!(Case->Filter & 1))
        Level = floorf(Level + 0.5f);
    Mip = (UINT)Level;
    Part = Level - Mip;
    for (UINT Channel = 0; Channel < 4; Channel++)
    {
        const float Near = LodTexel(Case->First + Mip, Channel), Far = LodTexel(Case->First + Mip + 1, Channel);

        Value[Channel] = Compare ? (LOD_REFERENCE <= Near ? 1 - Part : 0) + (LOD_REFERENCE <= Far ? Part : 0) : Near * (1 - Part) + Far * Part;
    }
}

static void LodWanted(const LOD_CASE *Case, UINT Op, float *Value)
{
    const float Major = max(Case->Texels[0], Case->Texels[1]), Minor = min(Case->Texels[0], Case->Texels[1]);
    const float Ratio = min(Major / Minor, (float)Case->Anisotropy);
    const BOOL Anisotropic = Case->Anisotropy > 1;
    /* An anisotropic level below 0 may count as 0 before the bias. */
    const float Lod = log2f(LodQuirks() && Anisotropic ? max(Major / Ratio, 1.0f) : Major / Ratio), ViewMin = Case->ResourceMin - Case->First;
    const BOOL Empty = ViewMin > Case->Mips - 1.0f;
    float Clamped;

    memset(Value, 0, sizeof(LOD_VALUE));
    switch (Op)
    {
        case LOD_SAMPLE:
        case LOD_GRADIENT:
            LodLevel(Case, Lod, 0, Anisotropic, FALSE, Value, &Clamped);
            break;
        case LOD_BIAS:
            LodLevel(Case, Lod, Case->Constants.Bias, Anisotropic, FALSE, Value, &Clamped);
            break;
        case LOD_LEVEL:
            LodLevel(Case, Case->Constants.Level, 0, FALSE, FALSE, Value, &Clamped);
            break;
        case LOD_QUERY:
            LodLevel(Case, Lod, 0, Anisotropic, FALSE, Value, &Clamped);
            Value[0] = Clamped;
            Value[1] = LodQuirks() && Empty ? 0 : Lod + Case->SamplerBias;
            Value[2] = Value[3] = 0;
            break;
        case LOD_COMPARE:
            LodLevel(Case, Lod, 0, Anisotropic, TRUE, Value, &Clamped);
            break;
        case LOD_COMPARE_ZERO:
            LodLevel(Case, 0, 0, FALSE, TRUE, Value, &Clamped);
            break;
        case LOD_LOAD_1:
        case LOD_LOAD_3:
        {
            const UINT Mip = Op == LOD_LOAD_1 ? 1 : 3;

            for (UINT Channel = 0; Channel < 4 && !Empty && Mip < Case->Mips && Mip >= floorf(ViewMin); Channel++)
                Value[Channel] = LodTexel(Case->First + Mip, Channel);
            break;
        }
        case LOD_GATHER:
        case LOD_COMPARE_GATHER:
            for (UINT Channel = 0; Channel < 4; Channel++)
            {
                const float Texel = Empty || floorf(LodQuirks() ? Case->ResourceMin : ViewMin) > 0 ? 0 : LodTexel(Case->First, 0);

                Value[Channel] = Op == LOD_GATHER ? Texel : LOD_REFERENCE <= Texel;
            }
            break;
        case LOD_COMPARE_LOW:
        case LOD_COMPARE_GATHER_LOW:
            for (UINT Channel = 0; Channel < 4; Channel++)
                Value[Channel] = 1;
            break;
        case LOD_ONE_CHANNEL:
            LodLevel(Case, Lod, 0, Anisotropic, FALSE, Value, &Clamped);
            Value[1] = Value[2] = 0;
            Value[3] = LodQuirks() && Empty && (Anisotropic || Case->Mips > 1) ? 0.0f : 1.0f;
            break;
        default:
            Value[0] = (float)(LOD_WIDTH >> Case->First);
            Value[1] = (float)(LOD_HEIGHT >> Case->First);
            Value[2] = (float)Case->Mips;
            Value[3] = 1;
            break;
    }
}

static void LodCheck(const LOD_CASE *Case, UINT Number, const BYTE *Row)
{
    for (UINT Op = 0; Op < LOD_OPS; Op++)
    {
        const float *Value = (const float *)Row + Op * 2 * 4;
        LOD_VALUE Wanted;
        BOOL Same = TRUE;

        LodWanted(Case, Op, Wanted);
        for (UINT Channel = 0; Channel < 4; Channel++)
            /* The clamped level is undefined without a mip filter. */
            Same &= (Op == LOD_QUERY && !Channel && !(Case->Filter & 1)) || fabsf(Value[Channel] - Wanted[Channel]) < (Op == LOD_COMPARE || Op == LOD_QUERY ? 0.015f : 0.1f);
        ok(Same, "case %u, op %u, view %u + %u, filter %#x, resource min %g, bias %g, lod %g to %g, texels %g %g, level %g, shader bias %g: %g %g %g %g, expected %g %g %g %g\n", Number, Op, Case->First,
           Case->Mips, Case->Filter, Case->ResourceMin, Case->SamplerBias, Case->MinLod, Case->MaxLod, Case->Texels[0], Case->Texels[1], Case->Constants.Level, Case->Constants.Bias, Value[0], Value[1],
           Value[2], Value[3], Wanted[0], Wanted[1], Wanted[2], Wanted[3]);
    }
}
