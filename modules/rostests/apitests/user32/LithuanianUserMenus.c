/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Unicode labels in Lithuanian user32 menus
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windows.h>

typedef struct
{
    UINT Id;
    const WCHAR *Label;
} MENU_LABEL;

static BOOL CALLBACK
MatchLithuanian(HMODULE Module, LPCWSTR Type, LPCWSTR Name, WORD Language, LONG_PTR Found)
{
    if (Language != MAKELANGID(LANG_LITHUANIAN, SUBLANG_DEFAULT))
        return TRUE;
    *(BOOL *)Found = TRUE;
    return FALSE;
}

static void
CheckMenu(HMODULE Module, const WCHAR *Name, BOOL IsPopup, const MENU_LABEL *Labels, UINT Count)
{
    BOOL Found = FALSE;
    HRSRC Resource;
    HGLOBAL Data;
    HMENU Menu, Items;
    UINT Index;
    WCHAR Text[64];

    EnumResourceLanguagesW(Module, (LPCWSTR)RT_MENU, Name, MatchLithuanian, (LONG_PTR)&Found);
    if (!Found)
    {
        skip("The Lithuanian %ls resource is unavailable\n", Name);
        return;
    }

    Resource = FindResourceExW(Module, (LPCWSTR)RT_MENU, Name, MAKELANGID(LANG_LITHUANIAN, SUBLANG_DEFAULT));
    Data = Resource ? LoadResource(Module, Resource) : NULL;
    Menu = Data ? LoadMenuIndirectW(LockResource(Data)) : NULL;
    ok(Menu != NULL, "Could not load the Lithuanian %ls menu: %lu\n", Name, GetLastError());
    if (!Menu)
        return;

    Items = IsPopup ? GetSubMenu(Menu, 0) : Menu;
    ok(Items != NULL, "Missing items in the Lithuanian %ls menu\n", Name);
    if (Items)
    {
        for (Index = 0; Index < Count; Index++)
        {
            int Length = GetMenuStringW(Items, Labels[Index].Id, Text, ARRAY_SIZE(Text), MF_BYCOMMAND);
            ok(Length > 0, "%ls has no label for %x\n", Name, Labels[Index].Id);
            if (Length > 0)
                ok(!lstrcmpW(Text, Labels[Index].Label), "%ls has an incorrect label for %x: %ls\n",
                   Name, Labels[Index].Id, Text);
        }
    }
    DestroyMenu(Menu);
}

static void
CheckLithuanianUserMenus(HMODULE Module)
{
    static const MENU_LABEL Edit[] =
    {
        { EM_UNDO, L"&At\u0161aukti" },
        { WM_CUT, L"&I\u0161kirpti" },
        { WM_PASTE, L"\u012e&d\u0117ti" },
        { EM_SETSEL, L"Pa\u017eym\u0117ti &visk\u0105" }
    };
    static const MENU_LABEL System[] = { { SC_CLOSE, L"&U\u017everti\tAlt+F4" } };
    static const MENU_LABEL Mdi[] = { { SC_CLOSE, L"&U\u017everti\tVald-F4" } };

    CheckMenu(Module, L"EDITMENU", TRUE, Edit, ARRAY_SIZE(Edit));
    CheckMenu(Module, L"SYSMENU", FALSE, System, ARRAY_SIZE(System));
    CheckMenu(Module, L"SYSMENUMDI", FALSE, Mdi, ARRAY_SIZE(Mdi));
}

START_TEST(LithuanianUserMenus)
{
    HMODULE Module = GetModuleHandleW(L"user32.dll");
    ok(Module != NULL, "User32 is unavailable\n");
    if (Module)
        CheckLithuanianUserMenus(Module);
}
