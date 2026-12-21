/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Vertex input layouts and whether Direct3D takes them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define LAYOUT_APPEND 0xffffffffu
#define LAYOUT_SHADERS 5
#define LAYOUT_FORMATS 134
#define LAYOUT_MAX 33

/* Both interfaces describe their elements with this layout. */
struct LAYOUT_ELEMENT
{
    const char *Name;
    UINT Index, Format, Slot, Offset, Class, Rate;
};

struct LAYOUT_CASE
{
    LAYOUT_ELEMENT Elements[LAYOUT_MAX];
    UINT Count, Shader;
};

static const char *const LayoutShaders[LAYOUT_SHADERS] =
{
    "float4 main(float4 p : P) : SV_Position { return p; }",
    "float4 main(uint4 p : P, float4 t : T) : SV_Position { return p + t; }",
    "float4 main(float4 p : P, float4 t : T0, float4 u : T1) : SV_Position { return p + t; }",
    "float4 main(float4 p : P, uint v : SV_VertexID, uint i : SV_InstanceID) : SV_Position { return p + v + i; }",
    "float4 main(uint v : SV_VertexID) : SV_Position { return v; }",
};

/* The bytes of every vertex format. */
static UINT LayoutBytes(UINT Format)
{
    if (Format == 2 || Format == 3 || Format == 4)
        return 16;
    if (Format == 6 || Format == 7 || Format == 8)
        return 12;
    if ((Format >= 10 && Format <= 14) || (Format >= 16 && Format <= 18))
        return 8;
    if ((Format >= 24 && Format <= 26) || Format == 28 || (Format >= 30 && Format <= 32) || (Format >= 34 && Format <= 38) || (Format >= 41 && Format <= 43)
            || Format == 87 || Format == 88)
        return 4;
    if ((Format >= 49 && Format <= 52) || Format == 54 || (Format >= 56 && Format <= 59) || Format == 85 || Format == 86 || Format == 115)
        return 2;
    return Format >= 61 && Format <= 64 ? 1 : 0;
}

static BOOL LayoutOptional(UINT Format)
{
    return Format == 85 || Format == 86 || Format == 87 || Format == 88 || Format == 115;
}

/* Direct3D 11 aligns offsets, Direct3D 12 only wants them to agree on an aligned start of the buffer. */
static BOOL LayoutAllowed(const LAYOUT_CASE *Case, BOOL Relative, const BOOL *Formats)
{
    static const struct
    {
        const char *Name;
        UINT Index, Shaders;
    } Inputs[] = { { "P", 0, 0x0f }, { "T", 0, 0x06 }, { "T", 1, 0x04 } };
    UINT Next[32] = {}, Offsets[LAYOUT_MAX], Alignments[LAYOUT_MAX];

    if (Case->Count > 32)
        return FALSE;
    for (UINT Item = 0; Item < Case->Count; Item++)
    {
        const LAYOUT_ELEMENT &Element = Case->Elements[Item];
        const SIZE_T Length = Element.Name ? strlen(Element.Name) : 0;

        if (!Element.Name || (Length && isdigit((unsigned char)Element.Name[Length - 1])) || Element.Slot >= 32 || Element.Class > 1 || (!Element.Class && Element.Rate)
                || Element.Format >= LAYOUT_FORMATS || !Formats[Element.Format])
            return FALSE;
        Alignments[Item] = min(LayoutBytes(Element.Format), 4u);
        Offsets[Item] = Element.Offset == LAYOUT_APPEND ? (Next[Element.Slot] + Alignments[Item] - 1) / Alignments[Item] * Alignments[Item] : Element.Offset;
        Next[Element.Slot] = Offsets[Item] + LayoutBytes(Element.Format);
        if (!Relative && Offsets[Item] % Alignments[Item])
            return FALSE;
        for (UINT Other = 0; Other < Item; Other++)
        {
            const LAYOUT_ELEMENT &Earlier = Case->Elements[Other];

            if (Earlier.Index == Element.Index && !_stricmp(Earlier.Name, Element.Name))
                return FALSE;
            if (Earlier.Slot == Element.Slot && (Earlier.Class != Element.Class || Earlier.Rate != Element.Rate
                    || (Offsets[Item] - Offsets[Other]) % min(Alignments[Item], Alignments[Other])))
                return FALSE;
        }
    }
    for (UINT Input = 0; Input < ARRAYSIZE(Inputs); Input++)
    {
        BOOL Fed = !(Inputs[Input].Shaders >> Case->Shader & 1);

        for (UINT Item = 0; Item < Case->Count; Item++)
            Fed |= Case->Elements[Item].Index == Inputs[Input].Index && !_stricmp(Case->Elements[Item].Name, Inputs[Input].Name);
        if (!Fed)
            return FALSE;
    }
    return TRUE;
}

static UINT LayoutRandom(UINT *State, UINT Range)
{
    *State = *State * 1664525 + 1013904223;
    return (*State >> 16) % Range;
}

/* Builds the cases one after another, FALSE past the last. */
static BOOL LayoutNext(UINT Number, UINT *State, LAYOUT_CASE *Case)
{
    static const char *const Names[] = { "P", "p", "P0", "P1", "", "T", "t", "SV_Position", "SV_VertexID", "SV_InstanceID", "sv_vertexid", "SV_Target", "0", "1P", "P 0", "P_", "9", NULL, "X0Y" };
    static const UINT Offsets[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 2032, 2044, 2046, 2047, 2048, 4092, 65536, 0x7ffffffc, 0xfffffffc, 0xfffffffe, LAYOUT_APPEND };
    static const UINT Widths[] = { 2, 6, 10, 16, 28, 41, 49, 54, 61, 63 }, Slots[] = { 0, 15, 16, 31, 32, 33, 0xffffffff }, Classes[] = { 0, 1, 2, 0xffffffff };
    static const UINT Rates[] = { 0, 1, 0x80000000, 0xffffffff }, Counts[] = { 15, 16, 17, 31, 32, 33 };
    static const LAYOUT_ELEMENT Position = { "P", 0, 2, 0, 0, 0, 0 };

    memset(Case, 0, sizeof(*Case));
    Case->Elements[0] = Position;
    Case->Count = 1;
    if (Number < LAYOUT_FORMATS)
    {
        Case->Elements[0].Format = Number;
        return TRUE;
    }
    Number -= LAYOUT_FORMATS;
    if (Number < ARRAYSIZE(Widths) * ARRAYSIZE(Offsets))
    {
        Case->Elements[0].Format = Widths[Number / ARRAYSIZE(Offsets)];
        Case->Elements[0].Offset = Offsets[Number % ARRAYSIZE(Offsets)];
        return TRUE;
    }
    Number -= ARRAYSIZE(Widths) * ARRAYSIZE(Offsets);
    if (Number < ARRAYSIZE(Slots) * ARRAYSIZE(Classes) * ARRAYSIZE(Rates))
    {
        Case->Elements[0].Slot = Slots[Number % ARRAYSIZE(Slots)];
        Case->Elements[0].Class = Classes[Number / ARRAYSIZE(Slots) % ARRAYSIZE(Classes)];
        Case->Elements[0].Rate = Rates[Number / ARRAYSIZE(Slots) / ARRAYSIZE(Classes)];
        return TRUE;
    }
    Number -= ARRAYSIZE(Slots) * ARRAYSIZE(Classes) * ARRAYSIZE(Rates);
    if (Number < ARRAYSIZE(Names) * LAYOUT_SHADERS * 4)
    {
        Case->Shader = Number % LAYOUT_SHADERS;
        Number /= LAYOUT_SHADERS;
        Case->Count = Number / ARRAYSIZE(Names);
        Case->Elements[1] = Position;
        Case->Elements[1].Offset = 16;
        if (Case->Count)
            Case->Elements[Case->Count == 1 ? 0 : 1].Name = Names[Number % ARRAYSIZE(Names)];
        if (Case->Count == 3)
        {
            Case->Elements[1].Index = 1;
            Case->Elements[2] = { "T", 0, 2, 1, 0, 0, 0 };
        }
        return TRUE;
    }
    Number -= ARRAYSIZE(Names) * LAYOUT_SHADERS * 4;
    if (Number < ARRAYSIZE(Counts) * 2)
    {
        Case->Count = Counts[Number / 2];
        for (UINT Item = 0; Item < Case->Count; Item++)
            Case->Elements[Item] = { "P", Item, 41, Number % 2 ? Item % 32 : 0, LAYOUT_APPEND, 0, 0 };
        return TRUE;
    }
    Number -= ARRAYSIZE(Counts) * 2;
    if (Number >= 1500)
        return FALSE;
    Case->Shader = LayoutRandom(State, 4);
    Case->Count = 2 + LayoutRandom(State, 4);
    for (UINT Item = 1; Item < Case->Count; Item++)
    {
        Case->Elements[Item].Name = LayoutRandom(State, 4) ? "T" : "U";
        Case->Elements[Item].Index = LayoutRandom(State, 4);
    }
    for (UINT Item = 0; Item < Case->Count; Item++)
    {
        Case->Elements[Item].Format = Widths[LayoutRandom(State, ARRAYSIZE(Widths))];
        Case->Elements[Item].Slot = !LayoutRandom(State, 4);
        Case->Elements[Item].Offset = LayoutRandom(State, 3) ? Offsets[LayoutRandom(State, 9)] : LAYOUT_APPEND;
        Case->Elements[Item].Class = !LayoutRandom(State, 12);
        Case->Elements[Item].Rate = Case->Elements[Item].Class && LayoutRandom(State, 2);
    }
    return TRUE;
}

static void LayoutCheck(const LAYOUT_CASE *Case, UINT Number, HRESULT Result, HRESULT Expected, const char *What)
{
    const LAYOUT_ELEMENT &First = Case->Elements[0], &Second = Case->Elements[1];

    ok(Result == Expected, "%s, case %u: %#lx, expected %#lx; shader %u, %u elements: %s%u format %u slot %u offset %#x class %u rate %#x; %s%u format %u slot %u offset %#x class %u rate %#x\n",
       What, Number, Result, Expected, Case->Shader, Case->Count, First.Name ? First.Name : "(null)", First.Index, First.Format, First.Slot, First.Offset, First.Class, First.Rate,
       Second.Name ? Second.Name : "(null)", Second.Index, Second.Format, Second.Slot, Second.Offset, Second.Class, Second.Rate);
}
