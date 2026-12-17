/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that every explorer string loads with a Japanese user interface
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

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

START_TEST(ExplorerStrings)
{
    static BLOCKS Blocks;
    WCHAR Path[MAX_PATH], English[512], Japanese[512];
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
        const WCHAR *JapaneseUiBlock = GetBlock(Module, Blocks.Ids[i], LANG_NONE);

        if (!JapaneseUiBlock)
            JapaneseUiBlock = GetBlock(Module, Blocks.Ids[i], LANG_JA);
        if (!JapaneseUiBlock)
            JapaneseUiBlock = EnglishBlock;

        for (j = 0; j < 16; j++)
        {
            UINT Id = (Blocks.Ids[i] - 1) * 16 + j;
            UINT EnglishLength = GetEntry(EnglishBlock, j, English, _countof(English));

            if (!EnglishLength)
                continue;
            Checked++;
            ok(GetEntry(JapaneseUiBlock, j, Japanese, _countof(Japanese)) != 0,
               "String %u '%ls' cannot be loaded with a Japanese user interface\n", Id, English);
        }
    }
    ok(Checked > 0, "No string was checked\n");
    trace("%u strings checked\n", Checked);

    FreeLibrary(Module);
}
