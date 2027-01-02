/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Translated texts of the screen that names the applications blocking the end of a session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

static const WORD s_Texts[] = { 200, 201, 202, 203, 210, 211, 212, 213, 220, 221, 222, 223, 230, 231 };

static LPCWSTR
FindText(HMODULE Module, WORD Id, WORD Language, PWORD Length)
{
    HRSRC Resource = FindResourceExW(Module, (LPCWSTR)RT_STRING, MAKEINTRESOURCEW(Id / 16 + 1), Language);
    LPCWSTR Text;
    WORD Index;

    *Length = 0;
    if (Resource == NULL)
        return NULL;
    Text = LockResource(LoadResource(Module, Resource));
    if (Text == NULL)
        return NULL;
    for (Index = 0; Index < Id % 16; Index++)
        Text += *Text + 1;
    *Length = *Text;
    return Text + 1;
}

static UINT
CountInserts(LPCWSTR Text, WORD Length)
{
    UINT Count = 0;
    WORD Index;

    for (Index = 0; Index + 1 < Length; Index++)
        Count += Text[Index] == L'%' && Text[Index + 1] == L'u';
    return Count;
}

static void
TestLanguage(HMODULE Server, WORD Language)
{
    LPCWSTR Text, English;
    WORD Length, EnglishLength;
    UINT Index;

    if (FindResourceExW(GetModuleHandleW(L"user32.dll"), (LPCWSTR)RT_MENU, L"SYSMENU", Language) == NULL)
    {
        skip("The system is built without language 0x%x\n", Language);
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(s_Texts); Index++)
    {
        English = FindText(Server, s_Texts[Index], MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), &EnglishLength);
        Text = FindText(Server, s_Texts[Index], Language, &Length);
        ok(Length != 0, "Language 0x%x: text %u is missing\n", Language, s_Texts[Index]);
        ok(CountInserts(Text, Length) == CountInserts(English, EnglishLength),
           "Language 0x%x: text %u has %u numbers\n", Language, s_Texts[Index], CountInserts(Text, Length));
        ok(Length != EnglishLength || memcmp(Text, English, Length * sizeof(WCHAR)) != 0,
           "Language 0x%x: text %u is the English one\n", Language, s_Texts[Index]);
    }
}

START_TEST(BlockScreenText)
{
    static const WORD Languages[] =
    {
        MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT),
        MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED),
        MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_TRADITIONAL),
    };
    HMODULE Server = LoadLibraryExW(L"winsrv.dll", NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_SEARCH_SYSTEM32);
    WORD Length;
    UINT Index;

    if (Server == NULL || (FindText(Server, 231, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), &Length), Length == 0))
    {
        skip("The user server keeps its texts elsewhere\n");
        if (Server != NULL)
            FreeLibrary(Server);
        return;
    }
    for (Index = 0; Index < ARRAYSIZE(Languages); Index++)
        TestLanguage(Server, Languages[Index]);
    FreeLibrary(Server);
}
