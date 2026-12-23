/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Indexed draws and the vertices that they have to reach
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define INDEX_DATA_SIZE 512u
#define INDEX_VERTICES 64u
#define INDEX_FIRST_VALUE 1000u
#define INDEX_MAX 192u
#define INDEX_DRAWN 24u

struct INDEX_CASE
{
    UINT Bytes, ViewOffset, ViewSize, First, Count, Topology, Instances, Cuts, Unbound;
    INT Base;
};

typedef UINT INDEX_VALUE[4];

/* Set for a hardware adapter: it does not wrap vertex addresses at 32 bits and may read the index across the end of the view. */
static BOOL IndexHardware;
static UINT IndexWhole[INDEX_MAX];
/* Set where the interface leaves open whether a cut value ends the points, lines and triangles of a list. */
static BOOL IndexListCutsOpen;

static const char IndexShader[] =
    "struct O { float4 p : SV_Position; uint4 v : V; };\n"
    "O main(uint a : A, uint v : SV_VertexID, uint i : SV_InstanceID) { O o; o.p = 0; o.v = uint4(a, v, i, 77); return o; }\n";

/* Small indices with a few far ones and cut values between them. */
static void IndexFill(BYTE *Data, UINT Bytes, UINT Cuts)
{
    static const UINT Far[] = { 63, 64, 65, 4000, 0xfffe, 0x8000 };
    UINT State = 91 + Bytes;

    for (UINT Index = 0; Index < INDEX_DATA_SIZE / Bytes; Index++)
    {
        UINT Value;

        State = State * 1664525 + 1013904223;
        Value = (State >> 16) % 60;
        if (Index % 11 == 7)
            Value = Far[(State >> 24) % ARRAYSIZE(Far)];
        if (Bytes == 4 && Index % 29 == 13)
            Value = 0xfffffff0 + Index % 15;
        if (Cuts && (Index % 7 == 5 || Index % 13 == 6))
            Value = ~0u;
        memcpy(Data + Index * Bytes, &Value, Bytes);
    }
}

static UINT IndexRead(const INDEX_CASE *Case, const BYTE *Data, UINT Position)
{
    const UINT64 Address = ((UINT64)Case->First + Position) * Case->Bytes;
    UINT Value = 0;

    if (!Case->Unbound && Address + Case->Bytes <= Case->ViewSize)
        memcpy(&Value, Data + Case->ViewOffset + Address, Case->Bytes);
    return Value;
}

/* The index across the end of the view as the buffer holds it, 0 for every other one. */
static UINT IndexAcross(const INDEX_CASE *Case, const BYTE *Data, UINT Position)
{
    const UINT64 Address = ((UINT64)Case->First + Position) * Case->Bytes;
    UINT Value = 0;

    if (!Case->Unbound && Address < max(Case->ViewSize, 1u) && Address + Case->Bytes > Case->ViewSize)
        memcpy(&Value, Data + Case->ViewOffset + Address, Case->Bytes);
    return Value;
}

static UINT IndexModel(const INDEX_CASE *Case, const BYTE *Data, INDEX_VALUE *Values)
{
    const BOOL Strip = Case->Topology == D3D_PRIMITIVE_TOPOLOGY_LINESTRIP || Case->Topology == D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
    const UINT Corners = Case->Topology == D3D_PRIMITIVE_TOPOLOGY_POINTLIST ? 1
                       : Case->Topology == D3D_PRIMITIVE_TOPOLOGY_LINELIST || Case->Topology == D3D_PRIMITIVE_TOPOLOGY_LINESTRIP ? 2 : 3;
    const UINT Cut = Case->Bytes == 4 ? 0xffffffff : 0xffff;
    UINT Written = 0;

    for (UINT Instance = 0; Instance < Case->Instances; Instance++)
    {
        UINT Run[3], Whole[3], Length = 0, Odd = 0;

        for (UINT Position = 0; Position < Case->Count; Position++)
        {
            const UINT Index = IndexRead(Case, Data, Position);

            if (Case->Cuts && Index == Cut)
            {
                Length = Odd = 0;
                continue;
            }
            Whole[Length] = IndexAcross(Case, Data, Position);
            Run[Length++] = Index;
            if (Length < Corners)
                continue;
            for (UINT Corner = 0; Corner < Corners; Corner++)
            {
                const UINT Place = Corner && Corners == 3 && Odd ? 3 - Corner : Corner;
                const UINT From = Run[Place], Address = (From + Case->Base) * (UINT)sizeof(UINT);

                IndexWhole[Written] = Whole[Place];
                Values[Written][0] = Address < INDEX_VERTICES * sizeof(UINT) ? INDEX_FIRST_VALUE + Address / (UINT)sizeof(UINT) : 0;
                Values[Written][1] = From;
                Values[Written][2] = Instance;
                Values[Written++][3] = 77;
            }
            Length = 0;
            if (Strip)
            {
                for (; Length < Corners - 1; Length++)
                {
                    Run[Length] = Run[Length + 1];
                    Whole[Length] = Whole[Length + 1];
                }
                Odd = !Odd;
            }
        }
    }
    return Written;
}

/* Builds the cases one after another, FALSE past the last. */
static BOOL IndexNext(UINT Number, INDEX_CASE *Case)
{
    static const UINT Topologies[] = { D3D_PRIMITIVE_TOPOLOGY_POINTLIST, D3D_PRIMITIVE_TOPOLOGY_LINELIST, D3D_PRIMITIVE_TOPOLOGY_LINESTRIP, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
                                       D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP };
    static const UINT Firsts[] = { 1, 100, 127, 128, 250, 256, 0x3fffffff, 0x40000000, 0x7ffffff8, 0x80000000, 0xfffffff8, 0xffffffff };
    static const INT Bases[] = { 1, 10, -1, -5, -60, 0x7fffffff, (INT)0x80000000, 0x7fffffc0 };
    const UINT Bytes = Number % 2 ? 4 : 2, Topology = Topologies[Number / 2 % ARRAYSIZE(Topologies)];

    *Case = { Bytes, 0, INDEX_DATA_SIZE, 0, INDEX_DRAWN, Topology, 1 };
    Number /= 2 * ARRAYSIZE(Topologies);
    if (Number < 4)
    {
        Case->Cuts = Number & 1;
        Case->Instances = Number & 2 ? 3 : 1;
        Case->Count -= Number;
        return TRUE;
    }
    Number -= 4;
    if (Number < ARRAYSIZE(Firsts))
    {
        Case->First = Firsts[Number];
        return TRUE;
    }
    Number -= ARRAYSIZE(Firsts);
    if (Number < ARRAYSIZE(Bases) * 2)
    {
        Case->Base = Bases[Number / 2];
        Case->Cuts = Number % 2;
        return TRUE;
    }
    Number -= ARRAYSIZE(Bases) * 2;
    if (Number < 12)
    {
        /* The view ends under the draw, from an offset within the buffer. */
        Case->ViewOffset = 64 + Number % 3 * Bytes;
        Case->ViewSize = Number * 6;
        Case->First = Number % 4;
        return TRUE;
    }
    Number -= 12;
    if (Number < 2)
    {
        Case->Unbound = 1;
        Case->Base = Number * 5;
        return TRUE;
    }
    return FALSE;
}

static UINT IndexCompare(const INDEX_CASE *Case, const BYTE *Data, const INDEX_VALUE *Values, INDEX_VALUE *Wanted, UINT *First, UINT *Drawn)
{
    UINT Wrong = 0;

    memset(Wanted, 0, INDEX_MAX * sizeof(*Wanted));
    memset(IndexWhole, 0, sizeof(IndexWhole));
    *First = 0;
    *Drawn = IndexModel(Case, Data, Wanted);
    for (UINT Index = 0; Index < INDEX_MAX; Index++)
    {
        const INT64 Vertex = (INT64)Wanted[Index][1] + Case->Base;

        if (!memcmp(Values[Index], Wanted[Index], sizeof(Wanted[Index])))
            continue;
        if (IndexHardware && !Values[Index][0] && !memcmp(&Values[Index][1], &Wanted[Index][1], 3 * sizeof(UINT)) && (Vertex < 0 || Vertex >= INDEX_VERTICES))
            continue;
        if (IndexHardware && IndexWhole[Index] && Values[Index][1] == IndexWhole[Index] && !memcmp(&Values[Index][2], &Wanted[Index][2], 2 * sizeof(UINT)))
            continue;
        if (!Wrong++)
            *First = Index;
    }
    return Wrong;
}

static void IndexCheck(const INDEX_CASE *Case, UINT Number, const BYTE *Data, const INDEX_VALUE *Values)
{
    const BOOL Strip = Case->Topology == D3D_PRIMITIVE_TOPOLOGY_LINESTRIP || Case->Topology == D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
    static INDEX_VALUE Wanted[INDEX_MAX];
    UINT Count, Wrong, Bad;

    if (IndexListCutsOpen && Case->Cuts && !Strip)
    {
        INDEX_CASE Uncut = *Case;

        Uncut.Cuts = 0;
        if (!IndexCompare(&Uncut, Data, Values, Wanted, &Bad, &Count))
            return;
    }
    Wrong = IndexCompare(Case, Data, Values, Wanted, &Bad, &Count);
    ok(!Wrong, "case %u, %u bytes, view %u of %u, first %#x of %u, topology %u, instances %u, cuts %u, unbound %u, base %#x: %u wrong, %u of %u: %u %#x %u %u, expected %u %#x %u %u\n",
       Number, Case->Bytes, Case->ViewSize, Case->ViewOffset, Case->First, Case->Count, Case->Topology, Case->Instances, Case->Cuts, Case->Unbound, Case->Base, Wrong, Bad, Count,
       Values[Bad][0], Values[Bad][1], Values[Bad][2], Values[Bad][3], Wanted[Bad][0], Wanted[Bad][1], Wanted[Bad][2], Wanted[Bad][3]);
}
