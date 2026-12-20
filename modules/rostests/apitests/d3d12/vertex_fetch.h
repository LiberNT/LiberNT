/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex data in every format and place, and what shaders have to read of it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <math.h>

#define FETCH_DATA_SIZE 0x24000u
#define FETCH_VERTICES 8u
#define FETCH_MAX 64u
#define FETCH_PER_VERTEX 0xfffffffeu

struct FETCH_CASE
{
    UINT Format, Offset, Stride, Rate, ViewOffset, ViewSize, Vertices, Instances, FirstVertex, FirstInstance;
};

typedef UINT FETCH_VALUE[4];

static const char FetchShader[] =
    "#ifdef INTEGER\n"
    "#define T uint4\n"
    "#else\n"
    "#define T float4\n"
    "#endif\n"
    "struct O { float4 p : SV_Position; uint4 v : V; };\n"
    "O main(T a : A) { O o; o.p = 0; o.v = asuint(a); return o; }\n";

/* Bits per channel, and U(int), S(int), N (unorm), M (snorm), F(loat). */
static const struct
{
    BYTE Format, Bits[4];
    char Type;
    BYTE Bgra;
} FetchFormats[] =
{
    { 2, { 32, 32, 32, 32 }, 'F' }, { 3, { 32, 32, 32, 32 }, 'U' }, { 4, { 32, 32, 32, 32 }, 'S' }, { 6, { 32, 32, 32 }, 'F' }, { 7, { 32, 32, 32 }, 'U' }, { 8, { 32, 32, 32 }, 'S' },
    { 10, { 16, 16, 16, 16 }, 'F' }, { 11, { 16, 16, 16, 16 }, 'N' }, { 12, { 16, 16, 16, 16 }, 'U' }, { 13, { 16, 16, 16, 16 }, 'M' }, { 14, { 16, 16, 16, 16 }, 'S' },
    { 16, { 32, 32 }, 'F' }, { 17, { 32, 32 }, 'U' }, { 18, { 32, 32 }, 'S' }, { 24, { 10, 10, 10, 2 }, 'N' }, { 25, { 10, 10, 10, 2 }, 'U' }, { 26, { 11, 11, 10 }, 'F' },
    { 28, { 8, 8, 8, 8 }, 'N' }, { 30, { 8, 8, 8, 8 }, 'U' }, { 31, { 8, 8, 8, 8 }, 'M' }, { 32, { 8, 8, 8, 8 }, 'S' }, { 34, { 16, 16 }, 'F' }, { 35, { 16, 16 }, 'N' },
    { 36, { 16, 16 }, 'U' }, { 37, { 16, 16 }, 'M' }, { 38, { 16, 16 }, 'S' }, { 41, { 32 }, 'F' }, { 42, { 32 }, 'U' }, { 43, { 32 }, 'S' }, { 49, { 8, 8 }, 'N' }, { 50, { 8, 8 }, 'U' },
    { 51, { 8, 8 }, 'M' }, { 52, { 8, 8 }, 'S' }, { 54, { 16 }, 'F' }, { 56, { 16 }, 'N' }, { 57, { 16 }, 'U' }, { 58, { 16 }, 'M' }, { 59, { 16 }, 'S' }, { 61, { 8 }, 'N' },
    { 62, { 8 }, 'U' }, { 63, { 8 }, 'M' }, { 64, { 8 }, 'S' }, { 85, { 5, 6, 5 }, 'N', 1 }, { 86, { 5, 5, 5, 1 }, 'N', 1 }, { 87, { 8, 8, 8, 8 }, 'N', 1 }, { 88, { 8, 8, 8, 8 }, 'N', 2 },
    { 115, { 4, 4, 4, 4 }, 'N', 1 },
};

static UINT FetchEntry(UINT Format)
{
    UINT Entry = 0;

    while (FetchFormats[Entry].Format != Format)
        Entry++;
    return Entry;
}

/* Windows' software adapter reports the packed 16-bit formats, but its vertex shaders crash on them. */
static BOOL FetchCrashes(UINT Format)
{
    return !is_reactos() && (Format == 85 || Format == 86 || Format == 115);
}

static UINT FetchBytes(UINT Entry)
{
    UINT Bits = 0;

    for (UINT Channel = 0; Channel < 4; Channel++)
        Bits += FetchFormats[Entry].Bits[Channel];
    return Bits / 8;
}

static BOOL FetchInteger(UINT Format)
{
    const char Type = FetchFormats[FetchEntry(Format)].Type;

    return Type == 'U' || Type == 'S';
}

static UINT FloatBits(double Value)
{
    const float Single = (float)Value;
    UINT Bits;

    memcpy(&Bits, &Single, sizeof(Bits));
    return Bits;
}

static UINT FetchChannel(UINT Raw, UINT Bits, char Type)
{
    const UINT Mask = Bits == 32 ? ~0u : (1u << Bits) - 1;
    const INT Signed = Bits == 32 ? (INT)Raw : (INT)(Raw << (32 - Bits)) >> (32 - Bits);

    if (Type == 'U' || Bits == 32)
        return Raw;
    if (Type == 'S')
        return (UINT)Signed;
    if (Type == 'N')
        return FloatBits((double)Raw / Mask);
    if (Type == 'M')
        return FloatBits(max(-1.0, (double)Signed / (Mask >> 1)));
    const UINT Mantissa = Bits == 16 ? 10 : Bits - 5, Exponent = Raw >> Mantissa & 31, Fraction = Raw & ((1u << Mantissa) - 1);
    const UINT Sign = Bits == 16 && Raw >> 15 ? 0x80000000u : 0;

    if (Exponent == 31)
        return Sign | 0x7f800000 | Fraction << (23 - Mantissa);
    return Sign | FloatBits(Exponent ? ldexp(1.0 + (double)Fraction / (1u << Mantissa), (int)Exponent - 15) : ldexp((double)Fraction / (1u << Mantissa), -14));
}

static void FetchModel(const FETCH_CASE *Case, const BYTE *Data, UINT Vertex, UINT Instance, FETCH_VALUE Value)
{
    const UINT Entry = FetchEntry(Case->Format), Bytes = FetchBytes(Entry), One = FetchInteger(Case->Format) ? 1 : 0x3f800000;
    const UINT Index = Case->Rate == FETCH_PER_VERTEX ? Case->FirstVertex + Vertex : Case->FirstInstance + (Case->Rate ? Instance / Case->Rate : 0);
    /* The input assembler counts in 32 bits. */
    const UINT64 Address = Index * Case->Stride + Case->Offset;
    BYTE Raw[20] = {};
    UINT Bit = 0;

    Value[0] = Value[1] = Value[2] = 0;
    Value[3] = One;
    if (Address + Bytes <= Case->ViewSize)
        memcpy(Raw, Data + Case->ViewOffset + Address, Bytes);
    for (UINT Channel = 0; Channel < 4; Channel++)
    {
        const UINT Bits = FetchFormats[Entry].Bits[Channel], Target = FetchFormats[Entry].Bgra && Channel < 3 ? 2 - Channel : Channel;
        UINT64 Word = 0;

        if (!Bits)
            break;
        memcpy(&Word, Raw + Bit / 8, sizeof(Word));
        Word >>= Bit % 8;
        Bit += Bits;
        if (Channel < 3 || FetchFormats[Entry].Bgra != 2)
            Value[Target] = FetchChannel(Bits == 32 ? (UINT)Word : (UINT)Word & ((1u << Bits) - 1), Bits, FetchFormats[Entry].Type);
    }
}

static BOOL FetchSame(UINT Format, UINT Got, UINT Wanted)
{
    if (Got == Wanted)
        return TRUE;
    if (FetchInteger(Format))
        return FALSE;
    if ((Got & 0x7fffffff) > 0x7f800000)
        return (Wanted & 0x7fffffff) > 0x7f800000;
    /* Normalized values may be one step off. */
    return Got - Wanted + 1 <= 2 && FetchFormats[FetchEntry(Format)].Type != 'F';
}

static void FetchFill(BYTE *Data)
{
    UINT State = 90;

    for (UINT Index = 0; Index < FETCH_DATA_SIZE; Index++)
    {
        State = State * 1664525 + 1013904223;
        Data[Index] = (BYTE)(State >> 16);
    }
}

/* Builds the cases one after another, FALSE past the last. */
static BOOL FetchNext(UINT Number, FETCH_CASE *Case)
{
    static const UINT Offsets[] = { 0, 4, 2044, 4096, 65532, 65536, 65552, 0x20000 }, Strides[] = { 0, 4, 12, 16, 20, 256, 2048 }, Kinds[] = { 2, 7, 13, 16, 26, 28, 41, 49, 61, 88 };
    static const UINT Rates[] = { FETCH_PER_VERTEX, 0, 1, 2, 3, 0x80000000, 0xffffffff }, Firsts[] = { 0, 1, 5, 1000, 0x7fffffff, 0xfffffffc };
    static const UINT Places[] = { 0xfffc, 0x10000, 0x23ffc, 0x24000, 0x100000, 0x7ffffffc, 0x80000000, 0xfffffff0, 0xfffffffc };
    UINT Step;

    *Case = { 2, 0, 20, FETCH_PER_VERTEX, 0, FETCH_DATA_SIZE, FETCH_VERTICES, 1, 0, 0 };
    if (Number < ARRAYSIZE(FetchFormats) * ARRAYSIZE(Offsets))
    {
        Case->Format = FetchFormats[Number / ARRAYSIZE(Offsets)].Format;
        Case->Offset = Offsets[Number % ARRAYSIZE(Offsets)];
        return TRUE;
    }
    Number -= ARRAYSIZE(FetchFormats) * ARRAYSIZE(Offsets);
    Case->Format = Kinds[Number % ARRAYSIZE(Kinds)];
    Number /= ARRAYSIZE(Kinds);
    if (Number < ARRAYSIZE(Strides))
    {
        Case->Stride = Strides[Number];
        return TRUE;
    }
    Number -= ARRAYSIZE(Strides);
    if (Number < ARRAYSIZE(Rates) * ARRAYSIZE(Firsts) * 2)
    {
        Case->Vertices = 2;
        Case->Instances = 7;
        Case->Rate = Rates[Number % ARRAYSIZE(Rates)];
        Case->FirstInstance = Firsts[Number / ARRAYSIZE(Rates) % ARRAYSIZE(Firsts)];
        Case->FirstVertex = Number / ARRAYSIZE(Rates) / ARRAYSIZE(Firsts) * 3;
        return TRUE;
    }
    Number -= ARRAYSIZE(Rates) * ARRAYSIZE(Firsts) * 2;
    if (Number < ARRAYSIZE(Firsts))
    {
        Case->FirstVertex = Firsts[Number];
        return TRUE;
    }
    Number -= ARRAYSIZE(Firsts);
    if (Number < 24)
    {
        /* The end of the buffer passes through the vertices. */
        Case->ViewOffset = 64;
        Case->Offset = 8;
        Case->ViewSize = 60 + Number * 4;
        return TRUE;
    }
    Number -= 24;
    if (Number < ARRAYSIZE(Places) * 3)
    {
        Step = Number / ARRAYSIZE(Places);
        Case->Offset = Places[Number % ARRAYSIZE(Places)];
        Case->ViewOffset = Step * 16;
        Case->ViewSize -= Case->ViewOffset;
        Case->FirstVertex = Step == 2;
        return TRUE;
    }
    return FALSE;
}

static void FetchCheck(const FETCH_CASE *Case, UINT Number, const BYTE *Data, const FETCH_VALUE *Values)
{
    UINT Wrong = 0, Bad = 0;
    FETCH_VALUE Wanted, First = {};

    for (UINT Index = 0; Index < Case->Vertices * Case->Instances; Index++)
    {
        BOOL Same = TRUE;

        FetchModel(Case, Data, Index % Case->Vertices, Index / Case->Vertices, Wanted);
        for (UINT Channel = 0; Channel < 4; Channel++)
            Same &= FetchSame(Case->Format, Values[Index][Channel], Wanted[Channel]);
        if (!Same && !Wrong++)
        {
            Bad = Index;
            memcpy(First, Wanted, sizeof(First));
        }
    }
    ok(!Wrong, "case %u, format %u, offset %#x, stride %u, rate %#x, view %#x of %#x, vertices %u from %#x, instances %u from %#x: %u wrong, %u: %#x %#x %#x %#x, expected %#x %#x %#x %#x\n",
       Number, Case->Format, Case->Offset, Case->Stride, Case->Rate, Case->ViewSize, Case->ViewOffset, Case->Vertices, Case->FirstVertex, Case->Instances, Case->FirstInstance, Wrong, Bad,
       Values[Bad][0], Values[Bad][1], Values[Bad][2], Values[Bad][3], First[0], First[1], First[2], First[3]);
}
