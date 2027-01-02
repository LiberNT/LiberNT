/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that every LiberNT Setup string is translated into Japanese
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

static const PCWSTR ProductNames[] =
{
    L"LiberNT Update",
    L"LiberNT",
    L"Windows",
};

static BOOL CALLBACK
CollectBlock(HMODULE Module, LPCWSTR Type, LPWSTR Name, LONG_PTR Param)
{
    BLOCKS *Blocks = (BLOCKS *)Param;

    if (IS_INTRESOURCE(Name) && Blocks->Count < _countof(Blocks->Ids))
        Blocks->Ids[Blocks->Count++] = LOWORD(Name);
    return TRUE;
}

static const WCHAR *
GetBlock(HMODULE Module, WORD Block, LANGID Lang)
{
    HRSRC Resource = FindResourceExW(Module, (PCWSTR)RT_STRING, MAKEINTRESOURCEW(Block), Lang);
    HGLOBAL Data;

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

static BOOL
HasEnglishWords(PCWSTR Text)
{
    WCHAR Copy[512];
    PWSTR p, Found;
    UINT i, Run = 0;

    StringCchCopyW(Copy, _countof(Copy), Text);
    for (i = 0; i < _countof(ProductNames); i++)
    {
        while ((Found = wcsstr(Copy, ProductNames[i])) != NULL)
        {
            SIZE_T Length = wcslen(ProductNames[i]);

            memmove(Found, Found + Length, (wcslen(Found + Length) + 1) * sizeof(WCHAR));
        }
    }
    for (p = Copy; *p; p++)
    {
        if (*p == L'%')
        {
            while (p[1] && wcschr(L"-+ #0123456789.lhI", p[1]))
                p++;
            if (p[1])
                p++;
            Run = 0;
            continue;
        }
        Run = (*p >= L'a' && *p <= L'z') ? Run + 1 : 0;
        if (Run >= 3)
            return TRUE;
    }
    return FALSE;
}

START_TEST(setupstrings)
{
    static BLOCKS Blocks;
    WCHAR Path[MAX_PATH], English[512], Japanese[512];
    PWSTR Name;
    DWORD Length;
    HMODULE Module;
    UINT i, j, Checked = 0;

    Length = GetModuleFileNameW(NULL, Path, _countof(Path));
    Name = Length && Length < _countof(Path) ? wcsrchr(Path, L'\\') : NULL;
    if (!Name || FAILED(StringCchCopyW(Name, _countof(Path) - (Name - Path), L"\\libernt.exe")) ||
        GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES)
    {
        skip("libernt.exe is not beside the test\n");
        return;
    }

    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(Module != NULL, "libernt.exe could not be loaded: %lu\n", GetLastError());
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
            ok(GetEntry(JapaneseBlock, j, Japanese, _countof(Japanese)) != 0,
               "String %u '%ls' has no Japanese entry\n", Id, English);
            ok(wcscmp(English, Japanese) != 0 || !HasEnglishWords(English),
               "String %u '%ls' is not translated into Japanese\n", Id, English);
        }
    }
    ok(Checked > 0, "No string was checked\n");
    trace("%u strings checked\n", Checked);
    FreeLibrary(Module);
}
