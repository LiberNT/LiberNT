/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the Calculator labels its 0.01 m/s velocity unit as per second in every language
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <strsafe.h>

#define IDS_VELOCITY_CMS_SECOND 3100
#define IDS_VELOCITY_FEET_HOUR 3102
#define VELOCITY_BLOCK (IDS_VELOCITY_CMS_SECOND / 16 + 1)

typedef struct _LANGS
{
    UINT Count;
    LANGID Ids[128];
} LANGS;

static BOOL CALLBACK
CollectLanguage(HMODULE Module, LPCWSTR Type, LPCWSTR Name, WORD Lang, LONG_PTR Param)
{
    LANGS *Langs = (LANGS *)Param;

    if (Langs->Count < _countof(Langs->Ids))
        Langs->Ids[Langs->Count++] = Lang;
    return TRUE;
}

static BOOL
GetEntry(HMODULE Module, LANGID Lang, UINT Id, PWSTR Buffer, SIZE_T Count)
{
    HRSRC Resource = FindResourceExW(Module, (PCWSTR)RT_STRING, MAKEINTRESOURCEW(Id / 16 + 1), Lang);
    HGLOBAL Data = Resource ? LoadResource(Module, Resource) : NULL;
    const WCHAR *Block = Data ? (const WCHAR *)LockResource(Data) : NULL;
    const WCHAR *End;
    UINT i;

    Buffer[0] = UNICODE_NULL;
    if (!Block)
        return FALSE;
    End = Block + SizeofResource(Module, Resource) / sizeof(WCHAR);
    for (i = 0; i < Id % 16; i++)
    {
        if (Block >= End || *Block >= End - Block)
            return FALSE;
        Block += *Block + 1;
    }
    if (Block >= End || *Block >= End - Block || !*Block)
        return FALSE;
    return SUCCEEDED(StringCchCopyNW(Buffer, Count, Block + 1, *Block));
}

static PCWSTR
GetPer(PCWSTR Label)
{
    PCWSTR Per = Label + wcslen(Label);

    while (Per > Label && !wcschr(L"/\xff0f ", Per[-1]))
        Per--;
    return Per;
}

static VOID
CheckLabel(HMODULE Module, LANGID Lang, PCWSTR Expected)
{
    WCHAR Label[64];

    ok(GetEntry(Module, Lang, IDS_VELOCITY_CMS_SECOND, Label, _countof(Label)),
       "Language %04x has no label for the unit\n", Lang);
    ok(!wcscmp(Label, Expected), "Language %04x labels the unit '%ls', not '%ls'\n", Lang, Label, Expected);
}

START_TEST(calcunits)
{
    WCHAR Path[MAX_PATH], Label[64], PerHour[64];
    LANGS Langs = { 0 };
    HMODULE Module;
    UINT Length, i;

    if (!is_reactos())
    {
        skip("The string IDs belong to the LiberNT calc.exe\n");
        return;
    }
    Length = GetSystemDirectoryW(Path, _countof(Path));
    ok(Length != 0 && Length < _countof(Path), "GetSystemDirectoryW failed: %lu\n", GetLastError());
    if (!Length || Length >= _countof(Path) || FAILED(StringCchCatW(Path, _countof(Path), L"\\calc.exe")))
        return;
    Module = LoadLibraryExW(Path, NULL, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    ok(Module != NULL, "calc.exe could not be loaded: %lu\n", GetLastError());
    if (!Module)
        return;

    CheckLabel(Module, MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), L"Centimeters/second");
    CheckLabel(Module, MAKELANGID(LANG_JAPANESE, SUBLANG_DEFAULT), L"\x30bb\x30f3\x30c1\x30e1\x30fc\x30c8\x30eb/\x79d2");

    ok(EnumResourceLanguagesW(Module, (PCWSTR)RT_STRING, MAKEINTRESOURCEW(VELOCITY_BLOCK), CollectLanguage,
                              (LONG_PTR)&Langs),
       "EnumResourceLanguagesW failed: %lu\n", GetLastError());
    ok(Langs.Count > 1, "Only %u languages have the velocity units\n", Langs.Count);
    for (i = 0; i < Langs.Count; i++)
    {
        if (!GetEntry(Module, Langs.Ids[i], IDS_VELOCITY_CMS_SECOND, Label, _countof(Label)) ||
            !GetEntry(Module, Langs.Ids[i], IDS_VELOCITY_FEET_HOUR, PerHour, _countof(PerHour)))
        {
            ok(0, "Language %04x lacks a velocity label\n", Langs.Ids[i]);
            continue;
        }
        ok(_wcsicmp(GetPer(Label), GetPer(PerHour)) != 0,
           "Language %04x labels the 0.01 m/s unit '%ls', per hour like '%ls'\n", Langs.Ids[i], Label, PerHour);
    }
    trace("%u languages checked\n", Langs.Count);
    FreeLibrary(Module);
}
