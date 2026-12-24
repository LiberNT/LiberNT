/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that applications show no English text with a Japanese user interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

#define LANG_EN MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)
#define LANG_JA MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT)

#define CAPTION_ID 0xFFFFFFFE
#define STATIC_ID 0xFFFFFFFF

typedef struct _NAMES
{
    UINT Count;
    WORD Ids[4096];
} NAMES;

typedef struct _APP
{
    PCWSTR File;
    const PCWSTR *Kept;
    UINT KeptCount;
    const WORD *Strings;
    UINT StringCount;
    const WORD *Menus;
    UINT MenuCount;
} APP;

static const PCWSTR RegeditKept[] =
{
    L"LiberNT", L"regedit", L"MicroChannel", L"TurboChannel",
};

static const PCWSTR ConsoleKept[] =
{
    L"LiberNT", L"CACLS", L"TASKLIST",
};

static const PCWSTR DeskKept[] =
{
    L"LiberNT", L"High", L"True", L"Color", L"FreeType",
};

static const PCWSTR NotepadKept[] =
{
    L"LiberNT", L"Unicode", L"Windows", L"Unix",
    L"Copyright", L"Marcel", L"Baur", L"Mike", L"McCormack", L"Sylvain", L"Petreolle", L"Andriy", L"Palamarchuk",
};

static const PCWSTR DevmgrKept[] =
{
    L"LiberNT", L"Interrupt", L"Request", L"Devnode", L"CSConfig", L"Copyright", L"Murphy",
};

static const PCWSTR LntdrvKept[] =
{
    L"LiberNT", L"Microsoft", L"Windows", L"Update", L"Corporation", L"lntdrv",
    L"Copyright", L"Ahmed", L"rights", L"reserved",
};

static const PCWSTR DxdiagKept[] =
{
    L"LiberX", L"DirectDraw", L"DirectPlay", L"DirectSound", L"DirectMusic", L"DirectInput", L"OpenGL", L"General",
};

static const PCWSTR Shell32Kept[] =
{
    L"LiberNT",
};

static const WORD Shell32Strings[] =
{
    60048, 30602, 30603, 30604, 30605, 30606, 30607,
};

static const WORD Shell32Menus[] =
{
    0x104,
};

static const APP Apps[] =
{
    { L"regedit.exe", RegeditKept, _countof(RegeditKept) },
    { L"system32\\cacls.exe", ConsoleKept, _countof(ConsoleKept) },
    { L"system32\\tasklist.exe", ConsoleKept, _countof(ConsoleKept) },
    { L"system32\\desk.cpl", DeskKept, _countof(DeskKept) },
    { L"system32\\notepad.exe", NotepadKept, _countof(NotepadKept) },
    { L"system32\\devmgr.dll", DevmgrKept, _countof(DevmgrKept) },
    { L"system32\\lntdrv.exe", LntdrvKept, _countof(LntdrvKept) },
    { L"system32\\dxdiag.exe", DxdiagKept, _countof(DxdiagKept) },
    { L"system32\\shell32.dll", Shell32Kept, _countof(Shell32Kept),
      Shell32Strings, _countof(Shell32Strings), Shell32Menus, _countof(Shell32Menus) },
};

typedef struct _EXPECTED_STRING
{
    PCWSTR File;
    UINT Id;
    PCWSTR Japanese;
} EXPECTED_STRING;

static const EXPECTED_STRING ExpectedStrings[] =
{
    { L"regedit.exe", 31522, L"\x30e9\x30c3\x30c1\x6e08\x307f" },
    { L"regedit.exe", 31612, L"\x8a18\x8ff0\x5b50" },
    { L"system32\\dxdiag.exe", 10140,
      L"%s: \x6bce\x79d2 %lu.%lu \x30d5\x30ec\x30fc\x30e0 (%u \x30d5\x30ec\x30fc\x30e0 / %lu ms)" },
    { L"system32\\dxdiag.exe", 10141,
      L"%s: %S \x3067\x30c6\x30b9\x30c8\x304c\x5931\x6557\x3057\x307e\x3057\x305f (0x%08lX)" },
    { L"system32\\dxdiag.exe", 10142, L"\x30a6\x30a3\x30f3\x30c9\x30a6\x8868\x793a\x306e DirectDraw" },
    { L"system32\\dxdiag.exe", 10143, L"\x5168\x753b\x9762\x8868\x793a\x306e DirectDraw" },
    { L"system32\\tasklist.exe", 1016, L"\x30b5\x30fc\x30d3\x30b9" },
};

typedef struct _EXPECTED_CONTROL
{
    PCWSTR File;
    WORD Dialog;
    DWORD Id;
    UINT Occurrence;
    PCWSTR Japanese;
} EXPECTED_CONTROL;

static const EXPECTED_CONTROL ExpectedControls[] =
{
    { L"regedit.exe", 2037, CAPTION_ID, 0, L"\x8981\x4ef6\x4e00\x89a7" },
    { L"regedit.exe", 2043, STATIC_ID, 2, L"\x914d\x7f6e:" },
    { L"regedit.exe", 2043, STATIC_ID, 5, L"\x5171\x6709\x30c7\x30a3\x30b9\x30dd\x30b8\x30b7\x30e7\x30f3:" },
    { L"system32\\dxdiag.exe", 102, STATIC_ID, 14, L"\x6a5f\x80fd\x30ec\x30d9\x30eb:" },
    { L"system32\\desk.cpl", 107, 3908, 0, L"\x3054\x307f\x7bb1" },
    { L"system32\\dxdiag.exe", 102, STATIC_ID, 15, L"\x30c9\x30e9\x30a4\x30d0\x30fc \x30e2\x30c7\x30eb:" },
};

typedef struct _EXPECTED_MENU_ITEM
{
    PCWSTR File;
    WORD Menu;
    UINT Popup;
    UINT Item;
    PCWSTR Japanese;
} EXPECTED_MENU_ITEM;

static const EXPECTED_MENU_ITEM ExpectedMenuItems[] =
{
    { L"system32\\shell32.dll", 0x104, 0, 0, L"\x9078\x629e(&L)" },
};

typedef struct _DIALOG_TEXT
{
    DWORD Id;
    PCWSTR Text;
    SIZE_T Length;
} DIALOG_TEXT;

typedef struct _FIND_LANGUAGE
{
    LANGID Lang;
    BOOL Found;
} FIND_LANGUAGE;

static BOOL CALLBACK
CollectName(HMODULE Module, LPCWSTR Type, LPWSTR Name, LONG_PTR Param)
{
    NAMES *Names = (NAMES *)Param;

    if (IS_INTRESOURCE(Name) && Names->Count < _countof(Names->Ids))
        Names->Ids[Names->Count++] = LOWORD(Name);
    return TRUE;
}

static BOOL CALLBACK
FindLanguage(HMODULE Module, LPCWSTR Type, LPCWSTR Name, WORD Lang, LONG_PTR Param)
{
    FIND_LANGUAGE *Find = (FIND_LANGUAGE *)Param;

    if (Lang == Find->Lang)
        Find->Found = TRUE;
    return TRUE;
}

static const WCHAR *
GetResource(HMODULE Module, PCWSTR Type, WORD Name, LANGID Lang, DWORD *Size)
{
    FIND_LANGUAGE Find = { Lang, FALSE };
    HRSRC Resource;
    HGLOBAL Data;

    *Size = 0;
    EnumResourceLanguagesW(Module, Type, MAKEINTRESOURCEW(Name), FindLanguage, (LONG_PTR)&Find);
    if (!Find.Found)
        return NULL;
    Resource = FindResourceExW(Module, Type, MAKEINTRESOURCEW(Name), Lang);
    if (!Resource)
        return NULL;
    Data = LoadResource(Module, Resource);
    if (!Data)
        return NULL;
    *Size = SizeofResource(Module, Resource);
    return (const WCHAR *)LockResource(Data);
}

static UINT
GetEntry(const WCHAR *Block, DWORD Size, UINT Index, PWSTR Buffer, SIZE_T Count)
{
    const WCHAR *End;
    UINT i, Length;

    Buffer[0] = UNICODE_NULL;
    if (!Block)
        return 0;
    End = Block + Size / sizeof(WCHAR);
    for (i = 0; i < Index; i++)
    {
        if (Block >= End || *Block >= End - Block)
            return 0;
        Block += *Block + 1;
    }
    if (Block >= End || *Block >= End - Block)
        return 0;
    Length = *Block;
    if (FAILED(StringCchCopyNW(Buffer, Count, Block + 1, Length)))
        return 0;
    return Length;
}

static UINT
GetString(HMODULE Module, UINT Id, LANGID Lang, PWSTR Buffer, SIZE_T Count)
{
    DWORD Size;
    const WCHAR *Block = GetResource(Module, (PCWSTR)RT_STRING, (WORD)(Id / 16 + 1), Lang, &Size);

    return GetEntry(Block, Size, Id % 16, Buffer, Count);
}

static BOOL
IsWordChar(WCHAR c)
{
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') ||
           (c && wcschr(L"_.\\/:-", c));
}

static BOOL
FindEnglishWord(const APP *App, PCWSTR Text, SIZE_T Length, PWSTR Word, SIZE_T WordCount)
{
    SIZE_T Start = 0, End, Last, i;

    while (Start < Length)
    {
        UINT Run = 0, Lower = 0;
        BOOL Path = FALSE;

        if (!IsWordChar(Text[Start]))
        {
            Start++;
            continue;
        }
        for (End = Start; End < Length && IsWordChar(Text[End]); End++)
            ;
        Last = End;
        while (Last > Start && wcschr(L".:-", Text[Last - 1]))
            Last--;
        for (i = Start; i < Last; i++)
        {
            WCHAR c = Text[i];

            if ((c >= L'0' && c <= L'9') || wcschr(L"_.\\/:", c))
                Path = TRUE;
            Run = (c >= L'a' && c <= L'z') ? Run + 1 : 0;
            if (Run > Lower)
                Lower = Run;
        }
        if (!Path && Lower >= 3)
        {
            BOOL Kept = FALSE;

            for (i = 0; i < App->KeptCount; i++)
            {
                if (wcslen(App->Kept[i]) == Last - Start && !wcsncmp(App->Kept[i], Text + Start, Last - Start))
                    Kept = TRUE;
            }
            if (!Kept)
            {
                StringCchCopyNW(Word, WordCount, Text + Start, Last - Start);
                return TRUE;
            }
        }
        Start = End;
    }
    return FALSE;
}

static const WCHAR *
SkipSzOrOrd(const WCHAR *p, const WCHAR *End, PCWSTR *Text, SIZE_T *Length)
{
    *Text = NULL;
    *Length = 0;
    if (!p || p >= End)
        return NULL;
    if (*p == 0xFFFF)
        return End - p >= 2 ? p + 2 : NULL;
    *Text = p;
    while (p < End && *p)
        p++;
    if (p >= End)
    {
        *Text = NULL;
        return NULL;
    }
    *Length = p - *Text;
    return p + 1;
}

static const WCHAR *
Advance(const WCHAR *Base, const WCHAR *p, const WCHAR *End, SIZE_T Bytes, BOOL Align)
{
    SIZE_T Offset;

    if (!p)
        return NULL;
    Offset = (const BYTE *)p - (const BYTE *)Base;
    if (Align)
        Offset = (Offset + 3) & ~(SIZE_T)3;
    if (Offset + Bytes > (SIZE_T)((const BYTE *)End - (const BYTE *)Base))
        return NULL;
    return (const WCHAR *)((const BYTE *)Base + Offset + Bytes);
}

static UINT
GetDialogTexts(const WCHAR *Dialog, DWORD Size, DIALOG_TEXT *Texts, UINT Max)
{
    const BYTE *Base = (const BYTE *)Dialog;
    const WCHAR *End = (const WCHAR *)(Base + (Size & ~(DWORD)1));
    const WCHAR *p;
    PCWSTR Text;
    SIZE_T Length;
    DWORD Style, Id;
    WORD Items, i, Extra;
    UINT Count = 0;
    BOOL Extended;

    if (Size >= 26 && Dialog[0] == 1 && Dialog[1] == 0xFFFF)
    {
        Extended = TRUE;
        Style = *(const DWORD *)(Base + 12);
        Items = *(const WORD *)(Base + 16);
        p = (const WCHAR *)(Base + 26);
    }
    else if (Size >= 18)
    {
        Extended = FALSE;
        Style = *(const DWORD *)Base;
        Items = *(const WORD *)(Base + 8);
        p = (const WCHAR *)(Base + 18);
    }
    else
    {
        return 0;
    }
    p = SkipSzOrOrd(p, End, &Text, &Length);
    p = SkipSzOrOrd(p, End, &Text, &Length);
    p = SkipSzOrOrd(p, End, &Text, &Length);
    if (!p)
        return 0;
    if (Text && Count < Max)
    {
        Texts[Count].Id = CAPTION_ID;
        Texts[Count].Text = Text;
        Texts[Count++].Length = Length;
    }
    if (Style & DS_SETFONT)
    {
        p = Advance(Dialog, p, End, (Extended ? 3 : 1) * sizeof(WORD), FALSE);
        p = SkipSzOrOrd(p, End, &Text, &Length);
    }
    for (i = 0; i < Items && p; i++)
    {
        p = Advance(Dialog, p, End, 0, TRUE);
        if (!Advance(Dialog, p, End, Extended ? 24 : 18, FALSE))
            return 0;
        if (Extended)
            Id = *(const DWORD *)((const BYTE *)p + 20);
        else
            Id = (DWORD)(LONG)*(const SHORT *)((const BYTE *)p + 16);
        p = Advance(Dialog, p, End, Extended ? 24 : 18, FALSE);
        p = SkipSzOrOrd(p, End, &Text, &Length);
        p = SkipSzOrOrd(p, End, &Text, &Length);
        if (!p || p >= End)
            return 0;
        if (Text && Count < Max)
        {
            Texts[Count].Id = Id;
            Texts[Count].Text = Text;
            Texts[Count++].Length = Length;
        }
        Extra = *p++;
        if (!Extended && Extra >= sizeof(WORD))
            Extra -= sizeof(WORD);
        p = Advance(Dialog, p, End, Extra, FALSE);
    }
    return p ? Count : 0;
}

static void
CheckString(const APP *App, HMODULE Module, UINT Id, BOOL Required, UINT *Checked)
{
    WCHAR English[2048], Japanese[2048], Word[64];

    if (!GetString(Module, Id, LANG_EN, English, _countof(English)))
    {
        ok(!Required, "%ls: string %u has no English entry\n", App->File, Id);
        return;
    }
    (*Checked)++;
    ok(GetString(Module, Id, LANG_JA, Japanese, _countof(Japanese)) != 0,
       "%ls: string %u '%ls' has no Japanese entry\n", App->File, Id, English);
    ok(!FindEnglishWord(App, Japanese, wcslen(Japanese), Word, _countof(Word)),
       "%ls: string %u shows '%ls' in English\n", App->File, Id, Word);
}

static void
TestStrings(const APP *App, HMODULE Module, UINT *Checked)
{
    static NAMES Blocks;
    UINT i, j;

    if (App->Strings)
    {
        for (i = 0; i < App->StringCount; i++)
            CheckString(App, Module, App->Strings[i], TRUE, Checked);
        return;
    }

    Blocks.Count = 0;
    ok(EnumResourceNamesW(Module, (PCWSTR)RT_STRING, CollectName, (LONG_PTR)&Blocks),
       "%ls: EnumResourceNamesW failed: %lu\n", App->File, GetLastError());
    for (i = 0; i < Blocks.Count; i++)
    {
        for (j = 0; j < 16; j++)
            CheckString(App, Module, (Blocks.Ids[i] - 1) * 16 + j, FALSE, Checked);
    }
}

static void
CheckMenuItems(const APP *App, WORD MenuId, HMENU Menu, UINT *Checked)
{
    WCHAR Text[256], Word[64];
    int i, Count = GetMenuItemCount(Menu);

    for (i = 0; i < Count; i++)
    {
        MENUITEMINFOW Info = { sizeof(Info) };

        Info.fMask = MIIM_FTYPE | MIIM_SUBMENU | MIIM_STRING;
        Info.dwTypeData = Text;
        Info.cch = _countof(Text);
        Text[0] = UNICODE_NULL;
        if (!GetMenuItemInfoW(Menu, i, TRUE, &Info))
            continue;
        if (!(Info.fType & (MFT_SEPARATOR | MFT_BITMAP | MFT_OWNERDRAW)) && Text[0])
        {
            PWSTR Tab = wcschr(Text, L'\t');

            if (Tab)
                *Tab = UNICODE_NULL;
            (*Checked)++;
            ok(!FindEnglishWord(App, Text, wcslen(Text), Word, _countof(Word)),
               "%ls: menu %u item shows '%ls' in English\n", App->File, MenuId, Word);
        }
        if (Info.hSubMenu)
            CheckMenuItems(App, MenuId, Info.hSubMenu, Checked);
    }
}

static void
CheckMenu(const APP *App, HMODULE Module, WORD MenuId, BOOL Required, UINT *Checked)
{
    const WCHAR *Template;
    DWORD Size;
    HMENU Menu;

    if (!GetResource(Module, (PCWSTR)RT_MENU, MenuId, LANG_EN, &Size))
    {
        ok(!Required, "%ls: menu %u has no English version\n", App->File, MenuId);
        return;
    }
    Template = GetResource(Module, (PCWSTR)RT_MENU, MenuId, LANG_JA, &Size);
    ok(Template != NULL, "%ls: menu %u has no Japanese version\n", App->File, MenuId);
    if (!Template)
        return;
    Menu = LoadMenuIndirectW(Template);
    ok(Menu != NULL, "%ls: menu %u could not be loaded: %lu\n", App->File, MenuId, GetLastError());
    if (!Menu)
        return;
    CheckMenuItems(App, MenuId, Menu, Checked);
    DestroyMenu(Menu);
}

static void
TestMenus(const APP *App, HMODULE Module, UINT *Checked)
{
    static NAMES Menus;
    UINT i;

    if (App->Menus)
    {
        for (i = 0; i < App->MenuCount; i++)
            CheckMenu(App, Module, App->Menus[i], TRUE, Checked);
        return;
    }

    Menus.Count = 0;
    EnumResourceNamesW(Module, (PCWSTR)RT_MENU, CollectName, (LONG_PTR)&Menus);
    for (i = 0; i < Menus.Count; i++)
        CheckMenu(App, Module, Menus.Ids[i], FALSE, Checked);
}

static void
TestDialogs(const APP *App, HMODULE Module, UINT *Checked)
{
    static NAMES Dialogs;
    static DIALOG_TEXT Texts[256];
    WCHAR Word[64];
    DWORD Size, Error;
    UINT i, j, Count;
    BOOL Found;

    Dialogs.Count = 0;
    Found = EnumResourceNamesW(Module, (PCWSTR)RT_DIALOG, CollectName, (LONG_PTR)&Dialogs);
    Error = GetLastError();
    ok(Found || Error == ERROR_RESOURCE_TYPE_NOT_FOUND,
       "%ls: EnumResourceNamesW failed: %lu\n", App->File, Error);
    for (i = 0; i < Dialogs.Count; i++)
    {
        const WCHAR *Dialog;

        if (!GetResource(Module, (PCWSTR)RT_DIALOG, Dialogs.Ids[i], LANG_EN, &Size))
            continue;
        Dialog = GetResource(Module, (PCWSTR)RT_DIALOG, Dialogs.Ids[i], LANG_JA, &Size);
        ok(Dialog != NULL, "%ls: dialog %u has no Japanese version\n", App->File, Dialogs.Ids[i]);
        if (!Dialog)
            continue;
        Count = GetDialogTexts(Dialog, Size, Texts, _countof(Texts));
        ok(Count > 0, "%ls: dialog %u could not be read\n", App->File, Dialogs.Ids[i]);
        for (j = 0; j < Count; j++)
        {
            (*Checked)++;
            ok(!FindEnglishWord(App, Texts[j].Text, Texts[j].Length, Word, _countof(Word)),
               "%ls: dialog %u text shows '%ls' in English\n", App->File, Dialogs.Ids[i], Word);
        }
    }
}

static void
TestExpected(const APP *App, HMODULE Module)
{
    static DIALOG_TEXT Texts[256];
    WCHAR Text[256];
    DWORD Size;
    UINT i, j, Count, Seen;

    for (i = 0; i < _countof(ExpectedStrings); i++)
    {
        if (wcscmp(ExpectedStrings[i].File, App->File))
            continue;
        GetString(Module, ExpectedStrings[i].Id, LANG_JA, Text, _countof(Text));
        ok(!wcscmp(Text, ExpectedStrings[i].Japanese), "%ls: string %u is not the expected Japanese text\n",
           App->File, ExpectedStrings[i].Id);
    }
    for (i = 0; i < _countof(ExpectedControls); i++)
    {
        const EXPECTED_CONTROL *Expected = &ExpectedControls[i];
        const WCHAR *Dialog;

        if (wcscmp(Expected->File, App->File))
            continue;
        Dialog = GetResource(Module, (PCWSTR)RT_DIALOG, Expected->Dialog, LANG_JA, &Size);
        Count = Dialog ? GetDialogTexts(Dialog, Size, Texts, _countof(Texts)) : 0;
        Text[0] = UNICODE_NULL;
        for (j = 0, Seen = 0; j < Count; j++)
        {
            if (Texts[j].Id != Expected->Id || Seen++ != Expected->Occurrence)
                continue;
            StringCchCopyNW(Text, _countof(Text), Texts[j].Text, Texts[j].Length);
            break;
        }
        ok(!wcscmp(Text, Expected->Japanese), "%ls: dialog %u control %ld #%u is not the expected Japanese text\n",
           App->File, Expected->Dialog, (LONG)Expected->Id, Expected->Occurrence);
    }
    for (i = 0; i < _countof(ExpectedMenuItems); i++)
    {
        const EXPECTED_MENU_ITEM *Expected = &ExpectedMenuItems[i];
        const WCHAR *Template;
        HMENU Menu;

        if (wcscmp(Expected->File, App->File))
            continue;
        Template = GetResource(Module, (PCWSTR)RT_MENU, Expected->Menu, LANG_JA, &Size);
        Menu = Template ? LoadMenuIndirectW(Template) : NULL;
        Text[0] = UNICODE_NULL;
        if (Menu)
        {
            GetMenuStringW(GetSubMenu(Menu, Expected->Popup), Expected->Item, Text, _countof(Text), MF_BYPOSITION);
            DestroyMenu(Menu);
        }
        ok(!wcscmp(Text, Expected->Japanese), "%ls: menu %u item %u is not the expected Japanese text\n",
           App->File, Expected->Menu, Expected->Item);
    }
}

START_TEST(appstrings)
{
    WCHAR Path[MAX_PATH];
    HMODULE Module;
    UINT i, Strings, Texts, MenuItems;

    if (!is_reactos())
    {
        skip("The resources belong to the LiberNT applications\n");
        return;
    }
    for (i = 0; i < _countof(Apps); i++)
    {
        UINT Length = GetWindowsDirectoryW(Path, _countof(Path));

        if (!Length || Length >= _countof(Path) ||
            FAILED(StringCchCatW(Path, _countof(Path), L"\\")) ||
            FAILED(StringCchCatW(Path, _countof(Path), Apps[i].File)) ||
            GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
        {
            ok(FALSE, "%ls is not installed\n", Apps[i].File);
            continue;
        }
        Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        ok(Module != NULL, "%ls could not be loaded: %lu\n", Apps[i].File, GetLastError());
        if (!Module)
            continue;
        Strings = Texts = MenuItems = 0;
        TestStrings(&Apps[i], Module, &Strings);
        if (!Apps[i].Strings)
            TestDialogs(&Apps[i], Module, &Texts);
        TestMenus(&Apps[i], Module, &MenuItems);
        TestExpected(&Apps[i], Module);
        ok(Strings > 0, "%ls: no string was checked\n", Apps[i].File);
        ok(!Apps[i].Menus || MenuItems > 0, "%ls: no menu item was checked\n", Apps[i].File);
        trace("%ls: %u strings, %u dialog texts and %u menu items checked\n", Apps[i].File, Strings, Texts,
              MenuItems);
        FreeLibrary(Module);
    }
}
