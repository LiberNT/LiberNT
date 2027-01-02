/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Registry Editor shows no English text with a Japanese user interface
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
} APP;

static const PCWSTR RegeditKept[] =
{
    L"LiberNT", L"regedit", L"MicroChannel", L"TurboChannel",
};

static const APP Apps[] =
{
    { L"regedit.exe", RegeditKept, _countof(RegeditKept) },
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
    { L"regedit.exe", 2019, CAPTION_ID, 0, L"\x30ea\x30bd\x30fc\x30b9\x4e00\x89a7" },
    { L"regedit.exe", 2019, 2021, 0, L"\x8868\x793a(&S)..." },
    { L"regedit.exe", 2022, STATIC_ID, 4, L"\x30c7\x30d0\x30a4\x30b9\x56fa\x6709\x306e\x30c7\x30fc\x30bf:" },
    { L"regedit.exe", 2022, STATIC_ID, 5, L"\x5171\x6709\x30c7\x30a3\x30b9\x30dd\x30b8\x30b7\x30e7\x30f3" },
    { L"regedit.exe", 2022, STATIC_ID, 6, L"\x30a4\x30f3\x30bf\x30fc\x30d5\x30a7\x30a4\x30b9\x306e\x7a2e\x985e:" },
    { L"regedit.exe", 2022, 2028, 0, L"\x672a\x5b9a\x7fa9" },
    { L"regedit.exe", 2022, 2030, 0, L"\x6392\x4ed6\x30c7\x30d0\x30a4\x30b9" },
    { L"regedit.exe", 2022, 2031, 0, L"\x6392\x4ed6\x30c9\x30e9\x30a4\x30d0\x30fc" },
    { L"regedit.exe", 2037, CAPTION_ID, 0, L"\x8981\x4ef6\x4e00\x89a7" },
    { L"regedit.exe", 2043, STATIC_ID, 2, L"\x914d\x7f6e:" },
    { L"regedit.exe", 2043, STATIC_ID, 5, L"\x5171\x6709\x30c7\x30a3\x30b9\x30dd\x30b8\x30b7\x30e7\x30f3:" },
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

    if (Size < 26 || Dialog[0] != 1 || Dialog[1] != 0xFFFF)
        return 0;
    Style = *(const DWORD *)(Base + 12);
    Items = *(const WORD *)(Base + 16);
    p = (const WCHAR *)(Base + 26);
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
        p = Advance(Dialog, p, End, 3 * sizeof(WORD), FALSE);
        p = SkipSzOrOrd(p, End, &Text, &Length);
    }
    for (i = 0; i < Items && p; i++)
    {
        p = Advance(Dialog, p, End, 0, TRUE);
        if (!Advance(Dialog, p, End, 24, FALSE))
            return 0;
        Id = *(const DWORD *)((const BYTE *)p + 20);
        p = Advance(Dialog, p, End, 24, FALSE);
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
        p = Advance(Dialog, p, End, Extra, FALSE);
    }
    return p ? Count : 0;
}

static void
TestStrings(const APP *App, HMODULE Module, UINT *Checked)
{
    static NAMES Blocks;
    WCHAR English[2048], Japanese[2048], Word[64];
    DWORD EnglishSize, JapaneseSize;
    UINT i, j;

    Blocks.Count = 0;
    ok(EnumResourceNamesW(Module, (PCWSTR)RT_STRING, CollectName, (LONG_PTR)&Blocks),
       "%ls: EnumResourceNamesW failed: %lu\n", App->File, GetLastError());
    for (i = 0; i < Blocks.Count; i++)
    {
        const WCHAR *EnglishBlock = GetResource(Module, (PCWSTR)RT_STRING, Blocks.Ids[i], LANG_EN, &EnglishSize);
        const WCHAR *JapaneseBlock = GetResource(Module, (PCWSTR)RT_STRING, Blocks.Ids[i], LANG_JA, &JapaneseSize);

        if (!EnglishBlock)
            continue;
        for (j = 0; j < 16; j++)
        {
            UINT Id = (Blocks.Ids[i] - 1) * 16 + j;

            if (!GetEntry(EnglishBlock, EnglishSize, j, English, _countof(English)))
                continue;
            (*Checked)++;
            ok(GetEntry(JapaneseBlock, JapaneseSize, j, Japanese, _countof(Japanese)) != 0,
               "%ls: string %u '%ls' has no Japanese entry\n", App->File, Id, English);
            ok(!FindEnglishWord(App, Japanese, wcslen(Japanese), Word, _countof(Word)),
               "%ls: string %u shows '%ls' in English\n", App->File, Id, Word);
        }
    }
}

static void
TestDialogs(const APP *App, HMODULE Module, UINT *Checked)
{
    static NAMES Dialogs;
    static DIALOG_TEXT Texts[256];
    WCHAR Word[64];
    DWORD Size;
    UINT i, j, Count;

    Dialogs.Count = 0;
    ok(EnumResourceNamesW(Module, (PCWSTR)RT_DIALOG, CollectName, (LONG_PTR)&Dialogs),
       "%ls: EnumResourceNamesW failed: %lu\n", App->File, GetLastError());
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
}

START_TEST(appstrings)
{
    WCHAR Path[MAX_PATH];
    HMODULE Module;
    UINT i, Strings, Texts;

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
        Strings = Texts = 0;
        TestStrings(&Apps[i], Module, &Strings);
        TestDialogs(&Apps[i], Module, &Texts);
        TestExpected(&Apps[i], Module);
        ok(Strings > 0, "%ls: no string was checked\n", Apps[i].File);
        ok(Texts > 0, "%ls: no dialog text was checked\n", Apps[i].File);
        trace("%ls: %u strings and %u dialog texts checked\n", Apps[i].File, Strings, Texts);
        FreeLibrary(Module);
    }
}
