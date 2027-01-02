/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shaping writes only inside the arrays of the caller, also for texts that start or end with a mark
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <apitest.h>
#include <usp10.h>

#define GUARD 8
#define GLYPHS 32
#define PATTERN 0xA5

typedef struct
{
    BYTE *Base;
    SIZE_T Size, Element;
} GUARDED;

static const struct
{
    const char *Name;
    PCWSTR Text;
} s_Texts[] =
{
    { "Thai, sara am first",      L"\xE33\xE2A" },
    { "Thai, sara am alone",      L"\xE33" },
    { "Thai, sara am last",       L"\xE2A\xE33" },
    { "Thai, mark first",         L"\xE31\xE2A" },
    { "Thai, marks alone",        L"\xE31\xE49" },
    { "Thai, word",               L"\xE2A\xE27\xE31\xE2A" },
    { "Lao, sign am first",       L"\xEB3\xE81" },
    { "Lao, mark first",          L"\xEB1\xE81" },
    { "Hebrew, mark first",       L"\x5B8\x5D0" },
    { "Hebrew, mark last",        L"\x5D0\x5B8" },
    { "Arabic, mark first",       L"\x64B\x628" },
    { "Arabic, mark last",        L"\x628\x64B" },
    { "Syriac, mark first",       L"\x730\x710" },
    { "Thaana, mark first",       L"\x7A6\x780" },
    { "Devanagari, sign first",   L"\x93F\x915" },
    { "Devanagari, halant first", L"\x94D\x915" },
    { "Bengali, sign first",      L"\x9BF\x995" },
    { "Tamil, sign first",        L"\xBC6\xB95" },
    { "Sinhala, sign first",      L"\xDD9\xD9A" },
    { "Tibetan, mark first",      L"\xF72\xF40" },
    { "Khmer, sign first",        L"\x17B6\x1780" },
    { "Latin, mark first",        L"\x301" L"a" },
};

static void *
Arrange(GUARDED *Array, SIZE_T Count, SIZE_T Element)
{
    Array->Element = Element;
    Array->Size = (Count + 2 * GUARD) * Element;
    Array->Base = HeapAlloc(GetProcessHeap(), 0, Array->Size);
    memset(Array->Base, PATTERN, Array->Size);
    memset(Array->Base + GUARD * Element, 0, Count * Element);
    return Array->Base + GUARD * Element;
}

static void
Check(GUARDED *Array, const char *Name, const char *Call, const char *What)
{
    SIZE_T i, Before = 0, After = 0;

    for (i = 0; i < GUARD * Array->Element; i++)
    {
        Before += Array->Base[i] != PATTERN;
        After += Array->Base[Array->Size - 1 - i] != PATTERN;
    }
    ok(Before == 0, "%s, %s: %Iu bytes in front of %s changed\n", Name, Call, (size_t)Before, What);
    ok(After == 0, "%s, %s: %Iu bytes behind %s changed\n", Name, Call, (size_t)After, What);
    HeapFree(GetProcessHeap(), 0, Array->Base);
}

static void
TestText(HDC hdc, const char *Name, PCWSTR Text, BOOL Rtl, BOOL Logical)
{
    static const SCRIPT_CONTROL s_Control;
    SCRIPT_STATE State = { 0 };
    SCRIPT_ITEM Items[8];
    OPENTYPE_TAG Tags[8];
    GUARDED Clusters, CharProps, Glyphs, GlyphProps, Attributes;
    SCRIPT_CHARPROP *CharProp;
    SCRIPT_GLYPHPROP *GlyphProp;
    SCRIPT_VISATTR *Attribute;
    SCRIPT_CACHE Cache;
    WORD *Cluster, *Glyph;
    HRESULT Result;
    int i, Count, Start, Length, Made;

    State.uBidiLevel = Rtl;
    State.fOverrideDirection = Rtl;
    Result = ScriptItemizeOpenType(Text, lstrlenW(Text), _countof(Items) - 1, &s_Control, &State, Items, Tags, &Count);
    ok(Result == S_OK, "%s: itemized with %lx\n", Name, Result);
    if (Result != S_OK)
        return;
    for (i = 0; i < Count; i++)
    {
        Start = Items[i].iCharPos;
        Length = Items[i + 1].iCharPos - Start;
        Items[i].a.fLogicalOrder = Logical;

        Cache = NULL;
        Made = -1;
        Cluster = Arrange(&Clusters, Length, sizeof(WORD));
        CharProp = Arrange(&CharProps, Length, sizeof(SCRIPT_CHARPROP));
        Glyph = Arrange(&Glyphs, GLYPHS, sizeof(WORD));
        GlyphProp = Arrange(&GlyphProps, GLYPHS, sizeof(SCRIPT_GLYPHPROP));
        Result = ScriptShapeOpenType(hdc, &Cache, &Items[i].a, Tags[i], 0, NULL, NULL, 0, Text + Start, Length, GLYPHS,
                                     Cluster, CharProp, Glyph, GlyphProp, &Made);
        ok(Result == S_OK || Result == USP_E_SCRIPT_NOT_IN_FONT, "%s: ScriptShapeOpenType gave %lx\n", Name, Result);
        ok(Result != S_OK || (Made > 0 && Made <= GLYPHS), "%s: %d glyphs\n", Name, Made);
        Check(&Clusters, Name, "ScriptShapeOpenType", "the clusters");
        Check(&CharProps, Name, "ScriptShapeOpenType", "the character properties");
        Check(&Glyphs, Name, "ScriptShapeOpenType", "the glyphs");
        Check(&GlyphProps, Name, "ScriptShapeOpenType", "the glyph properties");
        ScriptFreeCache(&Cache);

        Cache = NULL;
        Cluster = Arrange(&Clusters, Length, sizeof(WORD));
        Glyph = Arrange(&Glyphs, GLYPHS, sizeof(WORD));
        Attribute = Arrange(&Attributes, GLYPHS, sizeof(SCRIPT_VISATTR));
        Result = ScriptShape(hdc, &Cache, Text + Start, Length, GLYPHS, &Items[i].a, Glyph, Cluster, Attribute, &Made);
        ok(Result == S_OK || Result == USP_E_SCRIPT_NOT_IN_FONT, "%s: ScriptShape gave %lx\n", Name, Result);
        Check(&Clusters, Name, "ScriptShape", "the clusters");
        Check(&Glyphs, Name, "ScriptShape", "the glyphs");
        Check(&Attributes, Name, "ScriptShape", "the attributes");
        ScriptFreeCache(&Cache);
        ok(HeapValidate(GetProcessHeap(), 0, NULL), "%s: the heap is damaged\n", Name);
    }
}

START_TEST(ScriptShapeBounds)
{
    static const PCWSTR s_Fonts[] = { L"Segoe UI", L"Tahoma", L"Arial" };
    HDC hdc = CreateCompatibleDC(NULL);
    UINT i, j, Mode;

    ok(hdc != NULL, "no DC\n");
    for (i = 0; i < _countof(s_Fonts); i++)
    {
        HFONT Font = CreateFontW(-24, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, s_Fonts[i]);
        HGDIOBJ Old = SelectObject(hdc, Font);

        for (j = 0; j < _countof(s_Texts); j++)
        {
            for (Mode = 0; Mode < 4; Mode++)
                TestText(hdc, s_Texts[j].Name, s_Texts[j].Text, Mode & 1, (Mode & 2) != 0);
        }
        SelectObject(hdc, Old);
        DeleteObject(Font);
    }
    DeleteDC(hdc);
}
