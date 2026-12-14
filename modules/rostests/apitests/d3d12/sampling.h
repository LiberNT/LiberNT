/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Texture sampling in every filter, address mode and level of detail
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define SAMPLING_QUERIES 160u
#define SAMPLING_SLICES 3u

enum
{
    OP_2D_LEVEL,
    OP_2D_GRADIENT,
    OP_2D_OFFSET,
    OP_2D_GATHER,
    OP_2D_GATHER_OFFSET,
    OP_2D_GATHER_PROGRAMMABLE,
    OP_2D_ARRAY,
    OP_1D_LEVEL,
    OP_1D_ARRAY,
    OP_3D_LEVEL,
    OP_3D_OFFSET,
    OP_COMPARE,
    OP_COMPARE_GATHER,
    OP_COUNT,
};

enum
{
    TEXTURE_2D,
    TEXTURE_2D_ARRAY,
    TEXTURE_1D,
    TEXTURE_1D_ARRAY,
    TEXTURE_3D,
    TEXTURE_COMPARE,
    TEXTURE_COUNT,
};

struct SAMPLING_QUERY
{
    float At[3], Lod;
    float Dx[2], Dy[2];
    float Slice, Reference;
    INT Offset[2];
};

struct SAMPLING_STATE
{
    BOOL MinLinear, MagLinear, MipLinear;
    UINT Address[3];
    float Bias, MinLod, MaxLod;
    UINT Function;
    float Border[4];
};

struct SAMPLING_SHAPE
{
    UINT Dimensions, Width, Height, Depth, Slices, Mips, Channels;
};

typedef float SAMPLING_VALUE[4];

static const char SamplingShader[] =
    "struct Q { float3 at; float lod; float2 dx; float2 dy; float slice; float ref; int2 off; };\n"
    "StructuredBuffer<Q> q : register(t0);\n"
    "Texture2D<float4> a : register(t1);\n"
    "Texture2DArray<float4> b : register(t2);\n"
    "Texture1D<float4> c : register(t3);\n"
    "Texture1DArray<float4> d : register(t4);\n"
    "Texture3D<float4> e : register(t5);\n"
    "Texture2D<float> f : register(t6);\n"
    "SamplerState s : register(s0);\n"
    "SamplerComparisonState t : register(s1);\n"
    "RWStructuredBuffer<float4> u : register(u0);\n"
    "[numthreads(1, 1, 1)] void main(uint3 g : SV_GroupID)\n"
    "{\n"
    "    Q i = q[g.x]; uint o = g.x * 13;\n"
    "    u[o + 0] = a.SampleLevel(s, i.at.xy, i.lod);\n"
    "    u[o + 1] = a.SampleGrad(s, i.at.xy, i.dx, i.dy);\n"
    "    u[o + 2] = a.SampleLevel(s, i.at.xy, i.lod, int2(-8, 7));\n"
    "    u[o + 3] = a.Gather(s, i.at.xy);\n"
    "    u[o + 4] = a.GatherBlue(s, i.at.xy, int2(3, -2));\n"
    "    u[o + 5] = a.GatherGreen(s, i.at.xy, i.off);\n"
    "    u[o + 6] = b.SampleLevel(s, float3(i.at.xy, i.slice), i.lod);\n"
    "    u[o + 7] = c.SampleLevel(s, i.at.x, i.lod);\n"
    "    u[o + 8] = d.SampleLevel(s, float2(i.at.x, i.slice), i.lod);\n"
    "    u[o + 9] = e.SampleLevel(s, i.at, i.lod);\n"
    "    u[o + 10] = e.SampleLevel(s, i.at, i.lod, int3(-1, 2, -3));\n"
    "    u[o + 11] = f.SampleCmpLevelZero(t, i.at.xy, i.ref);\n"
    "    u[o + 12] = f.GatherCmp(t, i.at.xy, i.ref);\n"
    "}\n";

static SAMPLING_SHAPE SamplingShape(UINT Texture, BOOL Odd)
{
    static const SAMPLING_SHAPE Shapes[2][TEXTURE_COUNT] =
    {
        { { 2, 8, 4, 1, 1, 4, 4 }, { 2, 8, 4, 1, SAMPLING_SLICES, 4, 4 }, { 1, 16, 1, 1, 1, 5, 4 }, { 1, 16, 1, 1, SAMPLING_SLICES, 5, 4 }, { 3, 8, 4, 4, 1, 4, 4 }, { 2, 8, 8, 1, 1, 4, 1 } },
        { { 2, 5, 3, 1, 1, 3, 4 }, { 2, 3, 7, 1, SAMPLING_SLICES, 2, 4 }, { 1, 7, 1, 1, 1, 3, 4 }, { 1, 9, 1, 1, SAMPLING_SLICES, 4, 4 }, { 3, 3, 5, 7, 1, 3, 4 }, { 2, 7, 5, 1, 1, 3, 1 } },
    };

    return Shapes[Odd != FALSE][Texture];
}

static UINT SamplingMip(UINT Size, UINT Mip)
{
    return max(Size >> Mip, 1u);
}

static float SamplingTexel(UINT Slice, UINT Mip, UINT X, UINT Y, UINT Z, UINT Channel)
{
    return (float)((X * 7 + Y * 13 + Z * 29 + Slice * 61 + Mip * 97 + Channel * 31) % 64);
}

/* Fills one level, tightly packed, and returns its size in bytes. */
static UINT SamplingFill(const SAMPLING_SHAPE *Shape, UINT Slice, UINT Mip, BOOL Bytes, void *Data)
{
    UINT Count = 0;

    for (UINT Z = 0; Z < SamplingMip(Shape->Depth, Mip); Z++)
        for (UINT Y = 0; Y < SamplingMip(Shape->Height, Mip); Y++)
            for (UINT X = 0; X < SamplingMip(Shape->Width, Mip); X++)
                for (UINT Channel = 0; Channel < Shape->Channels; Channel++)
                {
                    const float Texel = SamplingTexel(Slice, Mip, X, Y, Z, Channel);

                    if (Bytes)
                        ((BYTE *)Data)[Count++] = (BYTE)Texel;
                    else
                        ((float *)Data)[Count++] = Texel;
                }
    return Count * (Bytes ? 1 : sizeof(float));
}

static void SamplingQueries(SAMPLING_QUERY *Queries)
{
    static const float Slices[] = { 0, 1, 2, 0.25f, 0.75f, 1.5f, 0.5f, 2.5f, -1, 7 };
    UINT State = 4711;

    for (UINT Index = 0; Index < SAMPLING_QUERIES; Index++)
    {
        SAMPLING_QUERY *Query = &Queries[Index];
        UINT Random[8];
        float Step;

        for (UINT Step = 0; Step < ARRAYSIZE(Random); Step++)
        {
            State = State * 1664525 + 1013904223;
            Random[Step] = State >> 12;
        }
        for (UINT Axis = 0; Axis < 3; Axis++)
            Query->At[Axis] = ((INT)(Random[Axis] % (Index < 80 ? 256 : 1600)) - (Index < 80 ? 0 : 700)) / 256.0f;
        Query->Lod = ((INT)(Random[3] % 1600) - 200) / 256.0f;
        if (Index % 5 == 0)
            Query->Lod = (INT)(Random[3] % 14) / 2.0f - 1;
        Step = (float)(1 << Random[4] % 5) / 32;
        Query->Dx[0] = Random[5] % 2 ? Step : -Step;
        Query->Dx[1] = 0;
        Query->Dy[0] = 0;
        Query->Dy[1] = Random[5] % 3 ? Step : 0;
        Query->Slice = Slices[Index % ARRAYSIZE(Slices)];
        Query->Reference = (float)(Random[6] % 66) - 1;
        Query->Offset[0] = (INT)(Random[7] % 64) - 32;
        Query->Offset[1] = (INT)(Random[7] / 64 % 64) - 32;
    }
}

/* Returns FALSE where the border color takes the place of the texel. */
static BOOL SamplingAddress(UINT Mode, INT Position, INT Size, UINT *Texel)
{
    switch (Mode)
    {
        case D3D11_TEXTURE_ADDRESS_WRAP:
            Position = (Position % Size + Size) % Size;
            break;
        case D3D11_TEXTURE_ADDRESS_MIRROR:
            Position = (Position % (2 * Size) + 2 * Size) % (2 * Size);
            if (Position >= Size)
                Position = 2 * Size - 1 - Position;
            break;
        case D3D11_TEXTURE_ADDRESS_BORDER:
            if (Position < 0 || Position >= Size)
                return FALSE;
            break;
        case D3D11_TEXTURE_ADDRESS_MIRROR_ONCE:
            if (Position < 0)
                Position = -1 - Position;
            break;
        default:
            break;
    }
    *Texel = min(max(Position, 0), Size - 1);
    return TRUE;
}

static BOOL SamplingCompare(UINT Function, float Reference, float Texel)
{
    switch (Function)
    {
        case D3D11_COMPARISON_NEVER: return FALSE;
        case D3D11_COMPARISON_LESS: return Reference < Texel;
        case D3D11_COMPARISON_EQUAL: return Reference == Texel;
        case D3D11_COMPARISON_LESS_EQUAL: return Reference <= Texel;
        case D3D11_COMPARISON_GREATER: return Reference > Texel;
        case D3D11_COMPARISON_NOT_EQUAL: return Reference != Texel;
        case D3D11_COMPARISON_GREATER_EQUAL: return Reference >= Texel;
        default: return TRUE;
    }
}

static void SamplingFetch(const SAMPLING_STATE *State, const SAMPLING_SHAPE *Shape, UINT Slice, UINT Mip, const INT *Position, const float *Reference, float *Value)
{
    const UINT Sizes[3] = { SamplingMip(Shape->Width, Mip), SamplingMip(Shape->Height, Mip), SamplingMip(Shape->Depth, Mip) };
    UINT Texel[3] = {};
    BOOL Inside = TRUE;

    for (UINT Axis = 0; Axis < Shape->Dimensions; Axis++)
        Inside &= SamplingAddress(State->Address[Axis], Position[Axis], Sizes[Axis], &Texel[Axis]);
    for (UINT Channel = 0; Channel < 4; Channel++)
    {
        Value[Channel] = Inside ? SamplingTexel(Slice, Mip, Texel[0], Texel[1], Texel[2], Channel) : State->Border[Channel];
        if (Reference)
            Value[Channel] = SamplingCompare(State->Function, *Reference, Inside ? SamplingTexel(Slice, Mip, Texel[0], Texel[1], Texel[2], 0) : State->Border[0]);
    }
}

static void SamplingLevel(const SAMPLING_STATE *State, const SAMPLING_SHAPE *Shape, UINT Slice, UINT Mip, BOOL Linear, const float *At, const INT *Offset, const float *Reference, float *Value)
{
    const UINT Sizes[3] = { Shape->Width, Shape->Height, Shape->Depth };
    INT First[3] = {};
    float Weight[3] = {};

    for (UINT Axis = 0; Axis < Shape->Dimensions; Axis++)
    {
        const float Scaled = At[Axis] * SamplingMip(Sizes[Axis], Mip) - (Linear ? 0.5f : 0);

        First[Axis] = (INT)floorf(Scaled) + (Offset ? Offset[Axis] : 0);
        Weight[Axis] = Linear ? Scaled - floorf(Scaled) : 0;
    }
    memset(Value, 0, sizeof(SAMPLING_VALUE));
    for (UINT Corner = 0; Corner < 1u << Shape->Dimensions; Corner++)
    {
        INT Position[3];
        SAMPLING_VALUE Texel;
        float Part = 1;

        for (UINT Axis = 0; Axis < 3; Axis++)
        {
            const UINT Step = Corner >> Axis & 1;

            Position[Axis] = First[Axis] + Step;
            Part *= Step ? Weight[Axis] : 1 - Weight[Axis];
        }
        if (Part == 0)
            continue;
        SamplingFetch(State, Shape, Slice, Mip, Position, Reference, Texel);
        for (UINT Channel = 0; Channel < 4; Channel++)
            Value[Channel] += Texel[Channel] * Part;
    }
}

/* Set when the test runs on the software adapter of Windows, which departs from the specification. */
static BOOL SamplingQuirks;

static void SamplingModel(const SAMPLING_STATE *State, const SAMPLING_SHAPE *Shape, float Slice, float Lod, const float *At, const INT *Offset, const float *Reference, float *Value)
{
    const UINT Layer = (UINT)min(max(floorf(Slice + 0.5f) - (Slice - floorf(Slice) == 0.5f && (INT)floorf(Slice) % 2 == 0 ? 1 : 0), 0.0f), (float)(Shape->Slices - 1));
    const float Clamped = min(max(Lod + State->Bias, State->MinLod), State->MaxLod);
    /* Windows' software adapter picks the filter before it clamps, minifies at 0 and ends the levels at the whole part of MaxLOD. */
    const BOOL Magnify = !SamplingQuirks ? Clamped <= 0 : Lod + State->Bias < 0;
    const BOOL Linear = Magnify ? State->MagLinear : State->MinLinear;
    const float Level = min(max(Clamped, 0.0f), (float)(Shape->Mips - 1));

    if (State->MipLinear)
    {
        const UINT Mip = (UINT)Level;
        const float Weight = Level - Mip;
        SAMPLING_VALUE Next;

        SamplingLevel(State, Shape, Layer, Mip, Linear, At, Offset, Reference, Value);
        if (Weight == 0)
            return;
        SamplingLevel(State, Shape, Layer, Mip + 1, Linear, At, Offset, Reference, Next);
        for (UINT Channel = 0; Channel < 4; Channel++)
            Value[Channel] += (Next[Channel] - Value[Channel]) * Weight;
        return;
    }
    SamplingLevel(State, Shape, Layer, min((UINT)(Level + 0.5f), !SamplingQuirks || State->MaxLod < 0 ? ~0u : (UINT)State->MaxLod), Linear, At, Offset, Reference, Value);
}

static void SamplingGather(const SAMPLING_STATE *State, const SAMPLING_SHAPE *Shape, const float *At, const INT *Offset, UINT Channel, const float *Reference, float *Value)
{
    static const INT Corners[4][2] = { { 0, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } };
    const INT First[2] = { (INT)floorf(At[0] * Shape->Width - 0.5f) + (Offset ? Offset[0] : 0), (INT)floorf(At[1] * Shape->Height - 0.5f) + (Offset ? Offset[1] : 0) };

    for (UINT Corner = 0; Corner < 4; Corner++)
    {
        const INT Position[3] = { First[0] + Corners[Corner][0], First[1] + Corners[Corner][1], 0 };
        SAMPLING_VALUE Texel;

        SamplingFetch(State, Shape, 0, 0, Position, Reference, Texel);
        Value[Corner] = Texel[Channel];
    }
}

static void SamplingWanted(const SAMPLING_STATE *State, const SAMPLING_QUERY *Query, BOOL Odd, UINT Op, float *Value)
{
    static const INT Offset2D[3] = { -8, 7, 0 }, Offset3D[3] = { -1, 2, -3 }, OffsetGather[2] = { 3, -2 };
    static const UINT Textures[OP_COUNT] = { TEXTURE_2D, TEXTURE_2D, TEXTURE_2D, TEXTURE_2D, TEXTURE_2D, TEXTURE_2D, TEXTURE_2D_ARRAY, TEXTURE_1D, TEXTURE_1D_ARRAY, TEXTURE_3D, TEXTURE_3D,
                                             TEXTURE_COMPARE, TEXTURE_COMPARE };
    const SAMPLING_SHAPE Shape = SamplingShape(Textures[Op], Odd);
    float Lod = Query->Lod;

    switch (Op)
    {
        case OP_2D_GRADIENT:
            Lod = log2f(max(fabsf(Query->Dx[0]) * Shape.Width, fabsf(Query->Dy[1]) * Shape.Height));
            SamplingModel(State, &Shape, 0, Lod, Query->At, NULL, NULL, Value);
            break;
        case OP_2D_GATHER:
            SamplingGather(State, &Shape, Query->At, NULL, 0, NULL, Value);
            break;
        case OP_2D_GATHER_OFFSET:
            SamplingGather(State, &Shape, Query->At, OffsetGather, 2, NULL, Value);
            break;
        case OP_2D_GATHER_PROGRAMMABLE:
            SamplingGather(State, &Shape, Query->At, Query->Offset, 1, NULL, Value);
            break;
        case OP_COMPARE:
            SamplingModel(State, &Shape, 0, 0, Query->At, NULL, &Query->Reference, Value);
            break;
        case OP_COMPARE_GATHER:
            SamplingGather(State, &Shape, Query->At, NULL, 0, &Query->Reference, Value);
            break;
        default:
            SamplingModel(State, &Shape, Query->Slice, Lod, Query->At, Op == OP_2D_OFFSET ? Offset2D : Op == OP_3D_OFFSET ? Offset3D : NULL, NULL, Value);
            break;
    }
}

/* Builds the sampler states one after another, FALSE past the last. */
static BOOL SamplingNext(UINT Number, SAMPLING_STATE *State, BOOL *Odd)
{
    static const float Lods[][3] = { { 0, 1, 2 }, { 1.5f, -100, 100 }, { -2.25f, -100, 100 }, { 0, 0.5f, 0.5f }, { 0, 2.25f, 100 }, { 0, -100, -1 }, { 15.99f, -100, 2.5f }, { -16, 1, 100 } };

    memset(State, 0, sizeof(*State));
    State->MinLod = -100;
    State->MaxLod = 100;
    State->Function = 1 + Number % 8;
    State->Border[0] = 80;
    State->Border[1] = -3.5f;
    State->Border[2] = 120;
    State->Border[3] = 0.25f;
    State->MinLinear = Number & 1;
    State->MagLinear = Number >> 1 & 1;
    State->MipLinear = Number >> 2 & 1;
    Number /= 8;
    *Odd = Number % 2;
    Number /= 2;
    if (Number < 7)
    {
        for (UINT Axis = 0; Axis < 3; Axis++)
            State->Address[Axis] = Number < 5 ? Number + 1 : (Number * 2 + Axis * 3) % 5 + 1;
        return TRUE;
    }
    Number -= 7;
    if (Number < ARRAYSIZE(Lods))
    {
        for (UINT Axis = 0; Axis < 3; Axis++)
            State->Address[Axis] = D3D11_TEXTURE_ADDRESS_WRAP;
        State->Bias = Lods[Number][0];
        State->MinLod = Lods[Number][1];
        State->MaxLod = Lods[Number][2];
        return TRUE;
    }
    return FALSE;
}

static UINT SamplingFilter(const SAMPLING_STATE *State)
{
    return (State->MipLinear ? 1 : 0) | (State->MagLinear ? 4 : 0) | (State->MinLinear ? 0x10 : 0);
}

static void SamplingCheck(const SAMPLING_STATE *State, UINT Number, BOOL Odd, BOOL Bytes, const SAMPLING_QUERY *Queries, const SAMPLING_VALUE *Values)
{
    for (UINT Op = 0; Op < OP_COUNT; Op++)
    {
        SAMPLING_VALUE Wanted, First = {}, Expected = {};
        /* The level of a gradient takes a logarithm, which need not be exact. */
        const float Tolerance = Op == OP_2D_GRADIENT ? Bytes ? 2.5f : 0.5f : Bytes ? 2.0f : 1e-3f;
        const BOOL Gathers = Op == OP_2D_GATHER || Op == OP_2D_GATHER_OFFSET || Op == OP_2D_GATHER_PROGRAMMABLE || Op == OP_COMPARE_GATHER;
        const BOOL Scaled = Bytes && Op != OP_COMPARE && Op != OP_COMPARE_GATHER;
        SAMPLING_STATE Shown = *State;
        UINT Wrong = 0, Bad = 0;

        for (UINT Channel = 0; Channel < 4; Channel++)
            Shown.Border[Channel] *= Scaled ? 255 : 1;
        /* Windows' software adapter swaps mirrored texels when the size is no power of two. */
        if (SamplingQuirks && Odd && Gathers && (State->Address[0] == D3D11_TEXTURE_ADDRESS_MIRROR_ONCE || State->Address[1] == D3D11_TEXTURE_ADDRESS_MIRROR_ONCE))
            continue;
        for (UINT Index = 0; Index < SAMPLING_QUERIES; Index++)
        {
            SAMPLING_VALUE Value;
            BOOL Same = TRUE;

            for (UINT Channel = 0; Channel < 4; Channel++)
                Value[Channel] = Values[Index * OP_COUNT + Op][Channel] * (Scaled ? 255 : 1);

            SamplingWanted(&Shown, &Queries[Index], Odd, Op, Wanted);
            for (UINT Channel = 0; Channel < 4; Channel++)
                Same &= fabsf(Value[Channel] - Wanted[Channel]) < Tolerance || (Op == OP_COMPARE && Channel);
            if (Same || Wrong++)
                continue;
            Bad = Index;
            memcpy(First, Value, sizeof(First));
            memcpy(Expected, Wanted, sizeof(Expected));
        }
        ok(!Wrong, "state %u, bytes %u, op %u, odd %u, filter %#x, address %u %u %u, bias %g, lod %g to %g, function %u: %u wrong, %u at %g %g %g lod %g slice %g dx %g dy %g ref %g off %d %d: %g %g %g %g, expected %g %g %g %g\n",
           Number, Bytes, Op, Odd, SamplingFilter(State), State->Address[0], State->Address[1], State->Address[2], State->Bias, State->MinLod, State->MaxLod, State->Function, Wrong, Bad,
           Queries[Bad].At[0], Queries[Bad].At[1], Queries[Bad].At[2], Queries[Bad].Lod, Queries[Bad].Slice, Queries[Bad].Dx[0], Queries[Bad].Dy[1], Queries[Bad].Reference,
           Queries[Bad].Offset[0], Queries[Bad].Offset[1], First[0], First[1], First[2], First[3], Expected[0], Expected[1], Expected[2], Expected[3]);
    }
}
