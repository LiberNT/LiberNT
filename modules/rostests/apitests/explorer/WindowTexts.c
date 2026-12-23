/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the texts of the folder window exist in every language
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <apitest.h>
#include <winuser.h>

#define FIRST_TEXT 12000
#define LAST_TEXT  12079
#define ENGLISH    MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US)

static const WCHAR *LoadBlock(HMODULE Module, PCWSTR Block, WORD Language)
{
    HRSRC Resource = FindResourceExW(Module, (PCWSTR)RT_STRING, Block, Language);

    return Resource ? LockResource(LoadResource(Module, Resource)) : NULL;
}

/* LoadString does not look for a text in English once a block of the language is there */
static BOOL CALLBACK CheckLanguage(HMODULE Module, PCWSTR Type, PCWSTR Block, WORD Language, LONG_PTR Count)
{
    const WCHAR *English = LoadBlock(Module, Block, ENGLISH), *Text = LoadBlock(Module, Block, Language);
    UINT i;

    ok(English != NULL && Text != NULL, "Block %u is missing\n", LOWORD(Block));
    for (i = 0; English && Text && i < 16; i++)
    {
        ok(!*English || *Text, "Language 0x%04x has no text %u\n", Language, (LOWORD(Block) - 1) * 16 + i);
        English += *English + 1;
        Text += *Text + 1;
    }
    ++*(UINT *)Count;
    return TRUE;
}

START_TEST(WindowTexts)
{
    HMODULE Module = LoadLibraryExW(L"explorerframe.dll", NULL, LOAD_LIBRARY_AS_DATAFILE);
    UINT Block, Languages = 0;

    ok(Module != NULL, "error %lu\n", GetLastError());
    if (!LoadBlock(Module, MAKEINTRESOURCEW(LAST_TEXT / 16 + 1), ENGLISH))
    {
        skip("The texts of the folder window are not in this explorerframe.dll\n");
        return;
    }
    for (Block = FIRST_TEXT / 16 + 1; Block <= LAST_TEXT / 16 + 1; Block++)
        EnumResourceLanguagesW(Module, (PCWSTR)RT_STRING, MAKEINTRESOURCEW(Block), CheckLanguage, (LONG_PTR)&Languages);
    ok(Languages > 1, "%u languages\n", Languages);
    FreeLibrary(Module);
}
