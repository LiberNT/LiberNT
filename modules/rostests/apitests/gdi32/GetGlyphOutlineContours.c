/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests GetGlyphOutline on glyphs with contours of a single point
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#include "precomp.h"

typedef struct _CONTOUR_CASE
{
    PCSTR Name;
    PCSTR Contours;
    BOOL Shape;
} CONTOUR_CASE;

typedef struct _CONTOUR_POINT
{
    SHORT x;
    SHORT y;
    BYTE OnCurve;
} CONTOUR_POINT;

static const CONTOUR_CASE s_Cases[] =
{
    { "shape", "S", TRUE },
    { "point first", "PS", TRUE },
    { "point last", "SP", TRUE },
    { "two points first", "PPS", TRUE },
    { "points around", "PSP", TRUE },
    { "control point last", "SC", TRUE },
    { "point alone", "P", FALSE },
    { "two points alone", "PP", FALSE },
};

static const CONTOUR_POINT s_Shape[] =
{
    { 100, 0, 1 }, { 100, 500, 1 }, { 300, 700, 0 }, { 500, 500, 1 }, { 500, 0, 1 },
};

static void Put16(BYTE *Data, LONG Value)
{
    Data[0] = (BYTE)(Value >> 8);
    Data[1] = (BYTE)Value;
}

static void Put32(BYTE *Data, ULONG Value)
{
    Put16(Data, Value >> 16);
    Put16(Data + 2, Value);
}

static ULONG Get16(const BYTE *Data)
{
    return (Data[0] << 8) | Data[1];
}

static ULONG Get32(const BYTE *Data)
{
    return (Get16(Data) << 16) | Get16(Data + 2);
}

static BYTE *FindEntry(BYTE *Font, PCSTR Tag)
{
    ULONG i;

    for (i = 0; i < Get16(Font + 4); i++)
    {
        if (!memcmp(Font + 12 + i * 16, Tag, 4))
            return Font + 12 + i * 16;
    }
    return NULL;
}

static ULONG WriteGlyph(BYTE *Glyph, PCSTR Contours)
{
    CONTOUR_POINT Points[32];
    ULONG Count = 0, ContourCount = lstrlenA(Contours), Size = 10, i;
    LONG Last;

    Put16(Glyph, ContourCount);
    Put16(Glyph + 2, 100);
    Put16(Glyph + 4, 0);
    Put16(Glyph + 6, 900);
    Put16(Glyph + 8, 700);
    for (i = 0; i < ContourCount; i++)
    {
        if (Contours[i] == 'S')
        {
            CopyMemory(&Points[Count], s_Shape, sizeof(s_Shape));
            Count += ARRAYSIZE(s_Shape);
        }
        else
        {
            Points[Count].x = (SHORT)(700 + 100 * i);
            Points[Count].y = 300;
            Points[Count].OnCurve = Contours[i] == 'P';
            Count++;
        }
        Put16(Glyph + Size, Count - 1);
        Size += 2;
    }
    Put16(Glyph + Size, 0);
    Size += 2;
    for (i = 0; i < Count; i++)
        Glyph[Size++] = Points[i].OnCurve;
    for (i = 0, Last = 0; i < Count; Last = Points[i++].x, Size += 2)
        Put16(Glyph + Size, Points[i].x - Last);
    for (i = 0, Last = 0; i < Count; Last = Points[i++].y, Size += 2)
        Put16(Glyph + Size, Points[i].y - Last);
    return (Size + 3) & ~3;
}

static ULONG BuildFont(BYTE *Font, const BYTE *Original, ULONG Size, PCSTR Contours)
{
    BYTE *Glyf, *Loca, *Maxp;
    ULONG Start, Length;

    ZeroMemory(Font, Size + 1024);
    CopyMemory(Font, Original, Size);
    Glyf = FindEntry(Font, "glyf");
    Loca = FindEntry(Font, "loca");
    Maxp = FindEntry(Font, "maxp");
    if (!Glyf || !Loca || !Maxp)
        return 0;

    Start = (Size + 3) & ~3;
    Loca = Font + Get32(Loca + 8);
    Length = Get16(Loca + 6) * 2;
    CopyMemory(Font + Start, Original + Get32(Glyf + 8), Length);
    Length += WriteGlyph(Font + Start + Length, Contours);
    Put16(Loca + 8, Length / 2);
    Put32(Glyf + 8, Start);
    Put32(Glyf + 12, Length);
    Maxp = Font + Get32(Maxp + 8);
    Put16(Maxp + 6, 16);
    Put16(Maxp + 8, 4);
    return Start + Length;
}

static BOOL IsFontSelected(HDC Dc, BYTE *Font)
{
    BYTE Data[1024], *Glyf = FindEntry(Font, "glyf");
    WCHAR Face[LF_FACESIZE] = L"";
    DWORD Tag, Length = Get32(Glyf + 12);

    CopyMemory(&Tag, "glyf", sizeof(Tag));
    GetTextFaceW(Dc, ARRAYSIZE(Face), Face);
    return !lstrcmpW(Face, L"EnglishDisplayName") &&
           Length <= sizeof(Data) &&
           GetFontData(Dc, Tag, 0, NULL, 0) == Length &&
           GetFontData(Dc, Tag, 0, Data, Length) == Length &&
           !memcmp(Data, Font + Get32(Glyf + 8), Length);
}

static ULONG CheckContours(PCSTR Name, UINT Format, const BYTE *Outline, ULONG Size)
{
    ULONG Offset = 0, Count = 0;

    while (Offset + sizeof(TTPOLYGONHEADER) <= Size)
    {
        const TTPOLYGONHEADER *Header = (const TTPOLYGONHEADER *)(Outline + Offset);

        ok(Header->dwType == TT_POLYGON_TYPE, "%s, format %u: type %lu\n", Name, Format, Header->dwType);
        ok(Header->cb > sizeof(*Header), "%s, format %u: contour of %lu bytes\n", Name, Format, Header->cb);
        if (Header->cb < sizeof(*Header))
            break;
        Offset += Header->cb;
        Count++;
    }
    ok(Offset == Size, "%s, format %u: contours use %lu of %lu bytes\n", Name, Format, Offset, Size);
    return Count;
}

START_TEST(GetGlyphOutlineContours)
{
    static const MAT2 Identity = { { 0, 1 }, { 0, 0 }, { 0, 0 }, { 0, 1 } };
    static const UINT Formats[] = { GGO_NATIVE, GGO_BEZIER, GGO_NATIVE | GGO_UNHINTED, GGO_BEZIER | GGO_UNHINTED };
    static BYTE Reference[ARRAYSIZE(Formats)][1024];
    static ULONG ReferenceSize[ARRAYSIZE(Formats)];
    BYTE Outline[1024], *Font = NULL;
    const BYTE *Original = NULL;
    HGLOBAL Data = NULL;
    HRSRC Resource;
    ULONG Size = 0, FontSize, i, j;
    HDC Dc;

    Resource = FindResourceA(GetModuleHandleA(NULL), "ExampleFont.ttf", MAKEINTRESOURCEA(RT_RCDATA));
    ok(Resource != NULL, "ExampleFont.ttf resource not found\n");
    if (Resource)
    {
        Size = SizeofResource(GetModuleHandleA(NULL), Resource);
        Data = LoadResource(GetModuleHandleA(NULL), Resource);
    }
    if (Data)
        Original = LockResource(Data);
    ok(Original != NULL && Size != 0, "ExampleFont.ttf not loaded, %lu bytes\n", Size);
    if (Original && Size)
        Font = HeapAlloc(GetProcessHeap(), 0, Size + 1024);
    ok(Font != NULL, "No memory for the font\n");
    Dc = CreateCompatibleDC(NULL);
    ok(Dc != NULL, "CreateCompatibleDC failed\n");
    if (!Font || !Dc)
    {
        skip("Cannot prepare the font\n");
        goto Cleanup;
    }

    for (i = 0; i < ARRAYSIZE(s_Cases); i++)
    {
        const CONTOUR_CASE *Case = &s_Cases[i];
        HANDLE Loaded;
        HFONT FontHandle;
        HGDIOBJ OldFont = NULL;
        DWORD Count = 0;
        BOOL Selected = FALSE, Removed;

        FontSize = BuildFont(Font, Original, Size, Case->Contours);
        ok(FontSize != 0, "%s: font not changed\n", Case->Name);
        if (!FontSize)
            continue;
        Loaded = AddFontMemResourceEx(Font, FontSize, NULL, &Count);
        ok(Loaded && Count == 1, "%s: added %lu fonts\n", Case->Name, Count);
        if (!Loaded)
            continue;
        FontHandle = CreateFontW(-1000, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                                 CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY, DEFAULT_PITCH, L"EnglishDisplayName");
        ok(FontHandle != NULL, "%s: CreateFontW failed\n", Case->Name);
        if (FontHandle)
        {
            OldFont = SelectObject(Dc, FontHandle);
            ok(OldFont != NULL, "%s: SelectObject failed\n", Case->Name);
        }
        if (OldFont)
        {
            Selected = IsFontSelected(Dc, Font);
            ok(Selected, "%s: another font is selected\n", Case->Name);
        }

        for (j = 0; Selected && j < ARRAYSIZE(Formats); j++)
        {
            GLYPHMETRICS Metrics;
            DWORD Needed, Written;
            ULONG Contours;

            Needed = GetGlyphOutlineW(Dc, L'A', Formats[j], &Metrics, 0, NULL, &Identity);
            if (Needed == GDI_ERROR || Needed > sizeof(Outline))
            {
                ok(0, "%s, format %u: needs %ld bytes\n", Case->Name, Formats[j], Needed);
                continue;
            }
            Written = GetGlyphOutlineW(Dc, L'A', Formats[j], &Metrics, Needed, Outline, &Identity);
            ok(Needed == Written, "%s, format %u: needs %ld bytes, wrote %ld\n", Case->Name, Formats[j], Needed, Written);
            if (Needed != Written)
                continue;
            Contours = CheckContours(Case->Name, Formats[j], Outline, Written);
            ok(Contours == (Case->Shape ? 1 : 0), "%s, format %u: %lu contours\n", Case->Name, Formats[j], Contours);
            if (!i)
            {
                CopyMemory(Reference[j], Outline, Written);
                ReferenceSize[j] = Written;
            }
            else if (Case->Shape && !ReferenceSize[j])
            {
                skip("%s, format %u: no outline of the shape alone\n", Case->Name, Formats[j]);
            }
            else if (Case->Shape)
            {
                ok(Written == ReferenceSize[j] && !memcmp(Outline, Reference[j], Written),
                   "%s, format %u: another outline than the shape alone\n", Case->Name, Formats[j]);
            }
        }

        if (OldFont)
            SelectObject(Dc, OldFont);
        if (FontHandle)
            DeleteObject(FontHandle);
        Removed = RemoveFontMemResourceEx(Loaded);
        ok(Removed, "%s: RemoveFontMemResourceEx failed\n", Case->Name);
        if (!Removed)
        {
            skip("The font of %s is still loaded\n", Case->Name);
            break;
        }
    }

Cleanup:
    if (Dc)
        DeleteDC(Dc);
    if (Font)
        HeapFree(GetProcessHeap(), 0, Font);
}
