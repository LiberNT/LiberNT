/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the power flyout strings of explorer are translated
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

#define FIRST_ID 1008

static const struct
{
    PCSTR Name;
    DWORD_PTR Args[2];
    PCWSTR English;
} Strings[] =
{
    { "NOBATTERY", { 0, 0 }, L"No battery is detected" },
    { "PLUGGEDIN", { 0, 0 }, L"Plugged in" },
    { "FULL", { 0, 0 }, NULL },
    { "CHARGING", { 42, 0 }, L"42% available (plugged in, charging)" },
    { "NOTCHARGING", { 42, 0 }, L"42% available (plugged in, not charging)" },
    { "REMAINING", { 42, 0 }, L"42% remaining" },
    { "HOURS", { 3, 5 }, L"3 hr 05 min remaining" },
    { "MINUTES", { 25, 0 }, L"25 min remaining" },
    { "MODE", { 0, 0 }, L"Power mode" },
    { "SETTINGS", { 0, 0 }, L"Power & battery settings" },
    { "EFFICIENCY", { 0, 0 }, L"Best power efficiency" },
    { "BALANCED", { 0, 0 }, L"Balanced" },
    { "PERFORMANCE", { 0, 0 }, L"Best performance" },
};

static BOOL
GetString(HMODULE Module, UINT Id, LANGID Lang, PWSTR Buffer, SIZE_T Count)
{
    HRSRC Resource;
    HGLOBAL Data;
    const WCHAR *p;
    UINT i;

    Buffer[0] = UNICODE_NULL;
    Resource = FindResourceExW(Module, (PCWSTR)RT_STRING, MAKEINTRESOURCEW(Id / 16 + 1), Lang);
    if (!Resource)
        return FALSE;
    Data = LoadResource(Module, Resource);
    p = Data ? (const WCHAR *)LockResource(Data) : NULL;
    if (!p)
        return FALSE;
    for (i = 0; i < Id % 16; i++)
        p += *p + 1;
    if (!*p)
        return FALSE;
    return SUCCEEDED(StringCchCopyNW(Buffer, Count, p + 1, *p));
}

static VOID
Format(PCWSTR Source, const DWORD_PTR *Args, PWSTR Buffer, SIZE_T Count)
{
    DWORD_PTR Copy[2] = { Args[0], Args[1] };

    if (!FormatMessageW(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ARGUMENT_ARRAY, Source, 0, 0,
                        Buffer, (DWORD)Count, (va_list *)Copy))
    {
        Buffer[0] = UNICODE_NULL;
    }
}

START_TEST(PowerFlyoutStrings)
{
    WCHAR Path[MAX_PATH], English[128], Japanese[128], Text[128], JapaneseText[128];
    HMODULE Module;
    UINT i;

    if (!is_reactos())
    {
        skip("The resource IDs belong to the LiberNT explorer\n");
        return;
    }

    GetWindowsDirectoryW(Path, _countof(Path));
    StringCchCatW(Path, _countof(Path), L"\\explorer.exe");
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(Module != NULL, "explorer.exe could not be loaded: %lu\n", GetLastError());
    if (!Module)
        return;

    for (i = 0; i < _countof(Strings); i++)
    {
        UINT Id = FIRST_ID + i;

        ok(GetString(Module, Id, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), English, _countof(English)),
           "%s: no English string\n", Strings[i].Name);
        ok(GetString(Module, Id, MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), Japanese, _countof(Japanese)),
           "%s: no Japanese string\n", Strings[i].Name);
        if (!English[0] || !Japanese[0])
            continue;

        if (Strings[i].Args[0])
        {
            Format(English, Strings[i].Args, Text, _countof(Text));
            Format(Japanese, Strings[i].Args, JapaneseText, _countof(JapaneseText));
            ok(JapaneseText[0] != UNICODE_NULL, "%s: the Japanese string does not format\n", Strings[i].Name);
            ok(wcschr(JapaneseText, L'!') == NULL, "%s: the Japanese string formats as '%ls'\n",
               Strings[i].Name, JapaneseText);
        }
        else
        {
            StringCchCopyW(Text, _countof(Text), English);
        }
        if (Strings[i].English)
            ok(!wcscmp(Text, Strings[i].English), "%s: got '%ls'\n", Strings[i].Name, Text);
        ok(wcscmp(English, Japanese) != 0, "%s: the Japanese string is the English one\n", Strings[i].Name);
    }

    FreeLibrary(Module);
}
