/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that every explorer string loads with a Japanese user interface and is translated
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

#define FLYOUT_FIRST_ID 1008
#define FLYOUT_LAST_ID 1114
#define FLYOUT_CCH 160
#define CONNECTED_IP_ID 1046

#define LANG_EN MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)
#define LANG_JA MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT)
#define LANG_NONE MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL)

typedef struct _BLOCKS
{
    UINT Count;
    WORD Ids[4096];
} BLOCKS;

static BOOL CALLBACK
CollectBlock(HMODULE Module, LPCWSTR Type, LPWSTR Name, LONG_PTR Param)
{
    BLOCKS *Blocks = (BLOCKS *)Param;

    if (IS_INTRESOURCE(Name) && Blocks->Count < _countof(Blocks->Ids))
        Blocks->Ids[Blocks->Count++] = LOWORD(Name);
    return TRUE;
}

static BOOL CALLBACK
FindNeutral(HMODULE Module, LPCWSTR Type, LPCWSTR Name, WORD Lang, LONG_PTR Param)
{
    if (Lang == LANG_NONE)
        *(BOOL *)Param = TRUE;
    return TRUE;
}

static const WCHAR *
GetBlock(HMODULE Module, WORD Block, LANGID Lang)
{
    HRSRC Resource = FindResourceExW(Module, (PCWSTR)RT_STRING, MAKEINTRESOURCEW(Block), Lang);
    HGLOBAL Data;

    if (Lang == LANG_NONE)
    {
        BOOL Found = FALSE;

        EnumResourceLanguagesW(Module, (PCWSTR)RT_STRING, MAKEINTRESOURCEW(Block), FindNeutral, (LONG_PTR)&Found);
        if (!Found)
            return NULL;
    }
    if (!Resource)
        return NULL;
    Data = LoadResource(Module, Resource);
    return Data ? (const WCHAR *)LockResource(Data) : NULL;
}

static UINT
GetEntry(const WCHAR *Block, UINT Index, PWSTR Buffer, SIZE_T Count)
{
    UINT i, Length;

    Buffer[0] = UNICODE_NULL;
    if (!Block)
        return 0;
    for (i = 0; i < Index; i++)
        Block += *Block + 1;
    Length = *Block;
    StringCchCopyNW(Buffer, Count, Block + 1, Length);
    return Length;
}

static VOID
GetSpecifiers(PCWSTR Text, PSTR Out, SIZE_T Count, BOOL *Positional)
{
    PCWSTR p;
    SIZE_T n = 0;

    *Positional = FALSE;
    Out[0] = 0;
    for (p = Text; *p && n + 8 < Count; p++)
    {
        if (*p != L'%')
            continue;
        p++;
        if (*p == L'%')
            continue;
        if (*p >= L'1' && *p <= L'9')
        {
            *Positional = TRUE;
            Out[n++] = (CHAR)*p;
            Out[n++] = ' ';
            continue;
        }
        while (*p && wcschr(L"-+ #0123456789.lhI", *p))
            p++;
        if (!*p)
            break;
        Out[n++] = (CHAR)*p;
        Out[n++] = ' ';
    }
    Out[n] = 0;
}

static VOID
CheckConnectedIp(HMODULE Module, LANGID Lang, PCWSTR Expected)
{
    WCHAR Format[128], Text[128];
    DWORD_PTR Args[] = { 192, 0, 2, 1 };
    const WCHAR *Block = GetBlock(Module, CONNECTED_IP_ID / 16 + 1, Lang);
    DWORD Length;

    ok(GetEntry(Block, CONNECTED_IP_ID % 16, Format, _countof(Format)) != 0,
       "The connected address string is missing in language %04x\n", Lang);
    Length = FormatMessageW(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ARGUMENT_ARRAY, Format, 0, 0, Text,
                            _countof(Text), (va_list *)Args);
    ok(Length != 0, "FormatMessageW failed for language %04x: %lu\n", Lang, GetLastError());
    if (!Length)
        return;
    ok(!wcscmp(Text, Expected), "Language %04x shows '%ls', not '%ls'\n", Lang, Text, Expected);
}

static int __cdecl
CompareChar(const void *a, const void *b)
{
    return *(const CHAR *)a - *(const CHAR *)b;
}

START_TEST(ExplorerStrings)
{
    static BLOCKS Blocks;
    WCHAR Path[MAX_PATH], English[512], Japanese[512];
    CHAR EnglishSpecs[64], JapaneseSpecs[64];
    HMODULE Module;
    UINT i, j, Checked = 0;

    if (!is_reactos())
    {
        skip("The strings belong to the LiberNT explorer\n");
        return;
    }

    GetWindowsDirectoryW(Path, _countof(Path));
    StringCchCatW(Path, _countof(Path), L"\\explorer.exe");
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(Module != NULL, "explorer.exe could not be loaded: %lu\n", GetLastError());
    if (!Module)
        return;

    Blocks.Count = 0;
    ok(EnumResourceNamesW(Module, (PCWSTR)RT_STRING, CollectBlock, (LONG_PTR)&Blocks),
       "EnumResourceNamesW failed: %lu\n", GetLastError());
    for (i = 0; i < Blocks.Count; i++)
    {
        const WCHAR *EnglishBlock = GetBlock(Module, Blocks.Ids[i], LANG_EN);
        const WCHAR *JapaneseBlock = GetBlock(Module, Blocks.Ids[i], LANG_JA);
        const WCHAR *JapaneseUiBlock = GetBlock(Module, Blocks.Ids[i], LANG_NONE);

        if (!JapaneseUiBlock)
            JapaneseUiBlock = JapaneseBlock ? JapaneseBlock : EnglishBlock;

        for (j = 0; j < 16; j++)
        {
            UINT Id = (Blocks.Ids[i] - 1) * 16 + j;
            UINT EnglishLength = GetEntry(EnglishBlock, j, English, _countof(English));
            UINT JapaneseLength;
            BOOL EnglishPositional, JapanesePositional;

            if (!EnglishLength)
                continue;
            Checked++;
            ok(GetEntry(JapaneseUiBlock, j, Japanese, _countof(Japanese)) != 0,
               "String %u '%ls' cannot be loaded with a Japanese user interface\n", Id, English);
            JapaneseLength = GetEntry(JapaneseBlock, j, Japanese, _countof(Japanese));
            ok(JapaneseLength != 0, "String %u '%ls' has no Japanese translation\n", Id, English);
            if (!JapaneseLength)
                continue;

            GetSpecifiers(English, EnglishSpecs, sizeof(EnglishSpecs), &EnglishPositional);
            GetSpecifiers(Japanese, JapaneseSpecs, sizeof(JapaneseSpecs), &JapanesePositional);
            if (EnglishPositional || JapanesePositional)
            {
                qsort(EnglishSpecs, strlen(EnglishSpecs), 1, CompareChar);
                qsort(JapaneseSpecs, strlen(JapaneseSpecs), 1, CompareChar);
            }
            ok(!strcmp(EnglishSpecs, JapaneseSpecs), "String %u: '%ls' and '%ls' have different inserts\n",
               Id, English, Japanese);

            if (Id >= FLYOUT_FIRST_ID && Id <= FLYOUT_LAST_ID)
            {
                ok(EnglishLength < FLYOUT_CCH, "String %u '%ls' is too long for the flyout\n", Id, English);
                ok(JapaneseLength < FLYOUT_CCH, "String %u '%ls' is too long for the flyout\n", Id, Japanese);
            }
        }
    }
    ok(Checked > 0, "No string was checked\n");
    CheckConnectedIp(Module, LANG_EN, L"Connected \x2014 192.0.2.1");
    CheckConnectedIp(Module, LANG_JA, L"\x63a5\x7d9a\x6e08\x307f \x2014 192.0.2.1");
    trace("%u strings checked\n", Checked);

    FreeLibrary(Module);
}
