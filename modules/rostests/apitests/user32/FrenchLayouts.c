/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Type characters and accents on the French and Swiss French keyboard layouts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define SHIFT 1
#define CONTROL 2
#define ALTGR 4
#define CAPS_LOCK 8

typedef struct _TYPED_KEY
{
    UINT Key;
    UINT Modifiers;
} TYPED_KEY;

typedef struct _TYPED_TEXT
{
    TYPED_KEY Accent;
    TYPED_KEY Key;
    WCHAR Character;
} TYPED_TEXT;

static const TYPED_TEXT French[] =
{
    { { VK_OEM_6 }, { 'A', SHIFT }, 0x00C2 },
    { { VK_OEM_6 }, { 'E' }, 0x00EA },
    { { VK_OEM_6 }, { VK_SPACE }, 0x005E },
    { { VK_OEM_6, SHIFT }, { 'I' }, 0x00EF },
    { { VK_OEM_6, SHIFT }, { VK_SPACE }, 0x00A8 },
    { { '2', ALTGR }, { 'N' }, 0x00F1 },
    { { '2', ALTGR }, { VK_SPACE }, 0x007E },
    { { '7', ALTGR }, { 'A' }, 0x00E0 },
    { { '7', ALTGR }, { VK_SPACE }, 0x0060 },
    { { 0 }, { '1' }, L'&' },
    { { 0 }, { '1', CAPS_LOCK }, L'1' },
    { { 0 }, { VK_OEM_COMMA, CAPS_LOCK }, L'?' },
    { { 0 }, { '5', CONTROL | SHIFT }, 0x001B },
    { { 0 }, { VK_OEM_5, CONTROL }, 0x001C },
    { { 0 }, { VK_BACK, CONTROL }, 0x007F },
};

static const TYPED_TEXT SwissFrench[] =
{
    { { VK_OEM_3 }, { 'U' }, 0x00FC },
    { { VK_OEM_3 }, { VK_SPACE }, 0x0022 },
    { { VK_OEM_6 }, { 'A', SHIFT }, 0x00C2 },
    { { VK_OEM_6, SHIFT }, { 'E' }, 0x00E8 },
    { { VK_OEM_4, ALTGR }, { 'E' }, 0x00E9 },
    { { 0 }, { '1', ALTGR }, 0x00A6 },
    { { 0 }, { '7', ALTGR }, L'|' },
    { { 0 }, { VK_OEM_1, CONTROL }, 0x001B },
    { { 0 }, { VK_OEM_1, CAPS_LOCK }, 0x00E8 },
};

static int
TypeKey(
    _In_ HKL Layout,
    _In_ const TYPED_KEY *Key,
    _Out_writes_(4) PWSTR Text)
{
    BYTE State[256] = { 0 };

    if (Key->Modifiers & SHIFT)
        State[VK_SHIFT] = State[VK_LSHIFT] = 0x80;
    if (Key->Modifiers & (CONTROL | ALTGR))
        State[VK_CONTROL] = State[VK_LCONTROL] = 0x80;
    if (Key->Modifiers & ALTGR)
        State[VK_MENU] = State[VK_RMENU] = 0x80;
    if (Key->Modifiers & CAPS_LOCK)
        State[VK_CAPITAL] = 0x01;
    State[Key->Key] = 0x80;
    Text[0] = UNICODE_NULL;
    return ToUnicodeEx(Key->Key, MapVirtualKeyExW(Key->Key, MAPVK_VK_TO_VSC, Layout), State, Text, 4, 0, Layout);
}

static VOID
TestLayout(
    _In_ PCWSTR Name,
    _In_ LANGID Language,
    _In_reads_(Count) const TYPED_TEXT *Texts,
    _In_ UINT Count)
{
    WCHAR Text[4];
    UINT Index;
    HKL Layout;
    int Result;

    Layout = LoadKeyboardLayoutW(Name, KLF_NOTELLSHELL);
    if (!Layout || LOWORD(Layout) != Language)
    {
        skip("Layout %S is not installed\n", Name);
        return;
    }
    for (Index = 0; Index < Count; Index++)
    {
        if (Texts[Index].Accent.Key)
        {
            Result = TypeKey(Layout, &Texts[Index].Accent, Text);
            ok(Result == -1, "%S, text %u: the accent returned %d\n", Name, Index, Result);
        }
        Result = TypeKey(Layout, &Texts[Index].Key, Text);
        ok(Result == 1, "%S, text %u: returned %d\n", Name, Index, Result);
        ok(Text[0] == Texts[Index].Character, "%S, text %u: U+%04X, expected U+%04X\n", Name, Index, Text[0],
           Texts[Index].Character);
    }
    UnloadKeyboardLayout(Layout);
}

START_TEST(FrenchLayouts)
{
    TestLayout(L"0000040C", MAKELANGID(LANG_FRENCH, SUBLANG_FRENCH), French, RTL_NUMBER_OF(French));
    TestLayout(L"0000100C", MAKELANGID(LANG_FRENCH, SUBLANG_FRENCH_SWISS), SwissFrench, RTL_NUMBER_OF(SwissFrench));
}
