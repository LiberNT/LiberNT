/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that every NetSh interface string loads with a Japanese user interface and is translated
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

#define LANG_EN MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)
#define LANG_JA MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT)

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

typedef struct _FIND_LANGUAGE
{
    LANGID Lang;
    BOOL Found;
} FIND_LANGUAGE;

static BOOL CALLBACK
FindLanguage(HMODULE Module, LPCWSTR Type, LPCWSTR Name, WORD Lang, LONG_PTR Param)
{
    FIND_LANGUAGE *Find = (FIND_LANGUAGE *)Param;

    if (Lang == Find->Lang)
        Find->Found = TRUE;
    return TRUE;
}

static const WCHAR *
GetBlock(HMODULE Module, WORD Block, LANGID Lang)
{
    FIND_LANGUAGE Find = { Lang, FALSE };
    HRSRC Resource;
    HGLOBAL Data;

    EnumResourceLanguagesW(Module, (PCWSTR)RT_STRING, MAKEINTRESOURCEW(Block), FindLanguage, (LONG_PTR)&Find);
    if (!Find.Found)
        return NULL;
    Resource = FindResourceExW(Module, (PCWSTR)RT_STRING, MAKEINTRESOURCEW(Block), Lang);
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

START_TEST(ifmonstrings)
{
    static BLOCKS Blocks;
    WCHAR Path[MAX_PATH], English[512], Japanese[512];
    HMODULE Module;
    UINT i, j, Checked = 0;

    if (!is_reactos())
    {
        skip("The strings belong to the LiberNT ifmon.dll\n");
        return;
    }

    GetSystemDirectoryW(Path, _countof(Path));
    StringCchCatW(Path, _countof(Path), L"\\ifmon.dll");
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(Module != NULL, "ifmon.dll could not be loaded: %lu\n", GetLastError());
    if (!Module)
        return;

    Blocks.Count = 0;
    ok(EnumResourceNamesW(Module, (PCWSTR)RT_STRING, CollectBlock, (LONG_PTR)&Blocks),
       "EnumResourceNamesW failed: %lu\n", GetLastError());
    for (i = 0; i < Blocks.Count; i++)
    {
        const WCHAR *EnglishBlock = GetBlock(Module, Blocks.Ids[i], LANG_EN);
        const WCHAR *JapaneseBlock = GetBlock(Module, Blocks.Ids[i], LANG_JA);

        if (!EnglishBlock)
            continue;
        for (j = 0; j < 16; j++)
        {
            UINT Id = (Blocks.Ids[i] - 1) * 16 + j;

            if (!GetEntry(EnglishBlock, j, English, _countof(English)))
                continue;
            Checked++;
            ok(GetEntry(JapaneseBlock ? JapaneseBlock : EnglishBlock, j, Japanese, _countof(Japanese)) != 0,
               "String %u '%ls' is empty with a Japanese user interface\n", Id, English);
            ok(GetEntry(JapaneseBlock, j, Japanese, _countof(Japanese)) != 0,
               "String %u '%ls' has no Japanese entry\n", Id, English);
        }
    }
    ok(Checked > 0, "No string was checked\n");
    trace("%u strings checked\n", Checked);
    FreeLibrary(Module);
}
