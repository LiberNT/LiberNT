/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shapes, shaders and expected results of the clip and cull distance tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <math.h>
#include <stdio.h>

#define TILE 16
#define TILES 8
#define SIZE (TILE * TILES)
#define SHAPES (TILES * TILES)
#define DISTANCES 8
#define UNTOUCHED -1000.0f
#define NEAR_PLANE 4e-3
#define ALLOWED 2e-3

struct CORNER
{
    FLOAT Position[4];
    FLOAT Distances[DISTANCES];
};

/* How many distances each of the two registers carries, the clip ones first. */
static const struct
{
    UINT Clips0, Culls0, Clips1, Culls1;
} Layouts[] =
{
    { 1, 0, 0, 0 }, { 4, 0, 0, 0 }, { 4, 0, 4, 0 },
    { 0, 1, 0, 0 }, { 0, 4, 0, 4 },
    { 1, 1, 0, 0 }, { 2, 1, 0, 0 }, { 3, 1, 0, 0 },
    { 4, 0, 0, 1 }, { 4, 0, 0, 4 }, { 4, 0, 1, 3 }, { 2, 0, 0, 2 },
};

enum PATH { PathVertex, PathGeometry, PathDomain, PathCount };
enum USE { UseNone, UseAll, UseCulls, UseCount };

static const char *const PathNames[] = { "vertex", "geometry", "domain" };
static const char *const UseNames[] = { "nothing", "every distance", "the cull distances" };

static CORNER Corners[SHAPES * 3];
static FLOAT Whole[SIZE * SIZE][4];

static UINT Random(UINT &State)
{
    State = State * 1103515245 + 12345;
    return State >> 8;
}

static void AddMember(char *Members, char *Writes, char *Reads, const char *Kind, UINT Index, UINT Count, UINT &First, BOOL Wanted)
{
    char Line[160];

    if (!Count)
        return;
    sprintf(Line, "    float%u %s%u : SV_%sDistance%u;\n", Count, Kind, Index, Kind, Index);
    strcat(Members, Line);
    for (UINT Part = 0; Part < Count; Part++)
    {
        sprintf(Line, "    o.%s%u%s = d[%u];\n", Kind, Index, Count == 1 ? "" : Part == 0 ? ".x" : Part == 1 ? ".y" : Part == 2 ? ".z" : ".w", First + Part);
        strcat(Writes, Line);
        if (!Wanted)
            continue;
        sprintf(Line, "    r[%u] = i.%s%u%s;\n", First + Part, Kind, Index, Count == 1 ? "" : Part == 0 ? ".x" : Part == 1 ? ".y" : Part == 2 ? ".z" : ".w");
        strcat(Reads, Line);
    }
    First += Count;
}

static void MakeSource(UINT Layout, USE Use, char *Source)
{
    char Members[640] = "", Writes[640] = "", Reads[640] = "";
    UINT First = 0;

    if (Layout < ARRAYSIZE(Layouts))
    {
        AddMember(Members, Writes, Reads, "Clip", 0, Layouts[Layout].Clips0, First, Use == UseAll);
        AddMember(Members, Writes, Reads, "Cull", 0, Layouts[Layout].Culls0, First, Use != UseNone);
        AddMember(Members, Writes, Reads, "Clip", 1, Layouts[Layout].Clips1, First, Use == UseAll);
        AddMember(Members, Writes, Reads, "Cull", 1, Layouts[Layout].Culls1, First, Use != UseNone);
    }
    sprintf(Source,
            "struct I { float4 p : POSITION; float4 a : A; float4 b : B; };\n"
            "struct O\n{\n    float4 p : SV_Position;\n%s};\n"
            "O make(I i)\n{\n    O o;\n    float d[8] = { i.a.x, i.a.y, i.a.z, i.a.w, i.b.x, i.b.y, i.b.z, i.b.w };\n    o.p = i.p;\n%s    return o;\n}\n"
            "O vs(I i) { return make(i); }\n"
            "I through(I i) { return i; }\n"
            "[maxvertexcount(3)] void gs(triangle I i[3], inout TriangleStream<O> s)\n"
            "{\n    s.Append(make(i[0]));\n    s.Append(make(i[1]));\n    s.Append(make(i[2]));\n}\n"
            "struct T { float e[3] : SV_TessFactor; float i : SV_InsideTessFactor; };\n"
            "T factors(InputPatch<I, 3> p) { T t; t.e[0] = t.e[1] = t.e[2] = t.i = 1; return t; }\n"
            "[domain(\"tri\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(3)] [patchconstantfunc(\"factors\")]\n"
            "I hs(InputPatch<I, 3> p, uint n : SV_OutputControlPointID) { return p[n]; }\n"
            "[domain(\"tri\")] O ds(T t, float3 l : SV_DomainLocation, const OutputPatch<I, 3> p)\n"
            "{\n    I i;\n    i.p = p[0].p * l.x + p[1].p * l.y + p[2].p * l.z;\n"
            "    i.a = p[0].a * l.x + p[1].a * l.y + p[2].a * l.z;\n    i.b = p[0].b * l.x + p[1].b * l.y + p[2].b * l.z;\n    return make(i);\n}\n"
            "void ps(O i, out float4 x : SV_Target0, out float4 y : SV_Target1)\n"
            "{\n    float r[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };\n%s    x = float4(r[0], r[1], r[2], r[3]);\n    y = float4(r[4], r[5], r[6], r[7]);\n}\n",
            Members, Writes, Reads);
}

static BOOL IsClip(UINT Layout, UINT Index)
{
    const UINT First = Layouts[Layout].Clips0 + Layouts[Layout].Culls0;

    return Index < Layouts[Layout].Clips0 || (Index >= First && Index < First + Layouts[Layout].Clips1);
}

static UINT CountOf(UINT Layout)
{
    return Layouts[Layout].Clips0 + Layouts[Layout].Culls0 + Layouts[Layout].Clips1 + Layouts[Layout].Culls1;
}

static BOOL IsCulled(UINT Layout, const CORNER *Shape, UINT Count)
{
    for (UINT Index = 0; Index < CountOf(Layout); Index++)
    {
        UINT Out = 0;

        if (IsClip(Layout, Index))
            continue;
        for (UINT Corner = 0; Corner < Count; Corner++)
            Out += !(Shape[Corner].Distances[Index] >= 0);
        if (Out == Count)
            return TRUE;
    }
    return FALSE;
}

/* Every triangle fills the same half of its tile, the distances differ from tile to tile. */
static void MakeTriangles(void)
{
    static const double Places[3][2] = { { 0.5, 0.5 }, { 15.5, 0.5 }, { 0.5, 15.5 } };
    UINT State = 42;

    for (UINT Shape = 0; Shape < SHAPES; Shape++)
        for (UINT Corner = 0; Corner < 3; Corner++)
        {
            CORNER &Out = Corners[Shape * 3 + Corner];
            const double W = Shape % 3 ? 1 + (Random(State) % 5) / 4.0 : 1;

            Out.Position[0] = (FLOAT)(((Shape % TILES * TILE + Places[Corner][0]) / (SIZE / 2) - 1) * W);
            Out.Position[1] = (FLOAT)((1 - (Shape / TILES * TILE + Places[Corner][1]) / (SIZE / 2)) * W);
            Out.Position[2] = (FLOAT)(0.5 * W);
            Out.Position[3] = (FLOAT)W;
            for (UINT Index = 0; Index < DISTANCES; Index++)
                Out.Distances[Index] = ((int)(Random(State) % 200) - 60) / 64.0f;
        }
}

static void CheckTriangles(const FLOAT (*const Images[2])[4], UINT Layout, USE Use, const char *Name)
{
    UINT Extra = 0, Missing = 0, Wrong = 0, Lit = 0;
    double Worst = 0;

    for (UINT Y = 0; Y < SIZE; Y++)
        for (UINT X = 0; X < SIZE; X++)
        {
            const UINT Texel = Y * SIZE + X;
            const CORNER *Shape = Corners + (Y / TILE * TILES + X / TILE) * 3;
            const double B = (X % TILE) / 15.0, C = (Y % TILE) / 15.0;
            const double Weights[3] = { (1 - B - C) / Shape[0].Position[3], B / Shape[1].Position[3], C / Shape[2].Position[3] };
            double Values[DISTANCES];
            BOOL Close = FALSE, Expected = Whole[Texel][0] != UNTOUCHED && !IsCulled(Layout, Shape, 3);

            for (UINT Index = 0; Index < CountOf(Layout); Index++)
            {
                Values[Index] = (Weights[0] * Shape[0].Distances[Index] + Weights[1] * Shape[1].Distances[Index] + Weights[2] * Shape[2].Distances[Index])
                                / (Weights[0] + Weights[1] + Weights[2]);
                if (!IsClip(Layout, Index))
                    continue;
                Close |= fabs(Values[Index]) < NEAR_PLANE;
                Expected &= Values[Index] >= 0;
            }
            if (Close)
                continue;
            if (Images[0][Texel][0] == UNTOUCHED)
            {
                Missing += Expected;
                continue;
            }
            Extra += !Expected;
            Lit += Expected;
            for (UINT Index = 0; Index < DISTANCES && Expected; Index++)
            {
                const BOOL Read = Index < CountOf(Layout) && (Use == UseAll || (Use == UseCulls && !IsClip(Layout, Index)));
                const double Off = fabs(Images[Index / 4][Texel][Index % 4] - (Read ? Values[Index] : 0));

                Wrong += !(Off <= ALLOWED);
                if (!(Off <= Worst))
                    Worst = Off;
            }
        }
    ok(Lit != 0, "%s: nothing is drawn\n", Name);
    ok(!Missing, "%s: %u pixels are missing\n", Name, Missing);
    ok(!Extra, "%s: %u pixels should be cut\n", Name, Extra);
    ok(!Wrong, "%s: %u values are wrong, by up to %g\n", Name, Wrong, Worst);
}
