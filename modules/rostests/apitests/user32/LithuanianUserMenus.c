/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check Unicode labels in Lithuanian user32 menus
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <windows.h>
#include <wchar.h>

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

static HRSRC
FindLithuanianLabel(HMODULE Module, LPCWSTR Type, LPCWSTR Name)
{
    BOOL Found = FALSE;

    EnumResourceLanguagesW(Module, Type, Name, MatchLithuanian, (LONG_PTR)&Found);
    if (!Found)
    {
        skip("The Lithuanian resource is unavailable\n");
        return NULL;
    }
    HRSRC Resource = FindResourceExW(Module, Type, Name, MAKELANGID(LANG_LITHUANIAN, SUBLANG_DEFAULT));
    ok(Resource != NULL, "Could not find the Lithuanian resource: %lu\n", GetLastError());
    return Resource;
}

static INT_PTR CALLBACK
LabelDialogProc(HWND Dialog, UINT Message, WPARAM wParam, LPARAM lParam)
{
    return FALSE;
}

static void
CheckSelectWindowTitle(HMODULE Module)
{
    HRSRC Resource = FindLithuanianLabel(Module, (LPCWSTR)RT_DIALOG, L"SELWINDOW");
    HGLOBAL Data = Resource ? LoadResource(Module, Resource) : NULL;
    const void *Template = Data ? LockResource(Data) : NULL;
    if (!Resource)
        return;
    ok(Template != NULL, "Could not load the select-window dialog resource\n");
    if (!Template)
        return;

    HWND Dialog = CreateDialogIndirectParamW(GetModuleHandleW(NULL), Template, NULL, LabelDialogProc, 0);
    ok(Dialog != NULL, "Could not create the select-window dialog: %lu\n", GetLastError());
    if (Dialog)
    {
        WCHAR Text[64] = {0};
        int Length = GetWindowTextW(Dialog, Text, ARRAY_SIZE(Text));
        ok(Length > 0 && !lstrcmpW(Text, L"Pasirinkti lang\u0105"), "Wrong dialog caption %ls\n", Text);
        DestroyWindow(Dialog);
    }
}

static void
CheckStringLabel(HMODULE Module, UINT Id, PCWSTR Expected)
{
    HRSRC Resource = FindLithuanianLabel(Module, (LPCWSTR)RT_STRING, MAKEINTRESOURCEW(Id / 16 + 1));
    HGLOBAL Data = Resource ? LoadResource(Module, Resource) : NULL;
    const WCHAR *Text = Data ? LockResource(Data) : NULL;
    if (!Resource)
        return;
    ok(Text != NULL, "Could not load the Lithuanian string block for %u\n", Id);
    if (!Text)
        return;

    DWORD Remaining = SizeofResource(Module, Resource) / sizeof(WCHAR);
    UINT Index = Id % 16;
    while (Index && Remaining && *Text < Remaining)
    {
        DWORD Entry = *Text + 1;
        Text += Entry;
        Remaining -= Entry;
        --Index;
    }
    ok(!Index && Remaining && *Text < Remaining && *Text == lstrlenW(Expected) &&
       !wmemcmp(Text + 1, Expected, *Text), "Wrong Lithuanian string %u\n", Id);
}


START_TEST(LithuanianUserLabels)
{
    HMODULE Module = GetModuleHandleW(L"user32.dll");
    ok(Module != NULL, "User32 is unavailable\n");
    if (!Module)
        return;
    CheckSelectWindowTitle(Module);
    CheckStringLabel(Module, 800, L"Gerai");
    CheckStringLabel(Module, 807, L"&U\u017everti");
    CheckStringLabel(Module, 809, L"&Bandyti v\u0117l");
    CheckStringLabel(Module, 810, L"T\u0119&sti");
    CheckStringLabel(Module, 13, L"&Daugiau lang\u0173...");
}
