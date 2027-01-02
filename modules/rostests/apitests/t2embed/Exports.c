/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the exports, character conversion and exclusion list of t2embed
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include "t2embed_apitest.h"

#define EXCLUDE_KEY L"SOFTWARE\\Microsoft\\Shared Tools\\t2embed"

static void TestOrdinals(void)
{
    static const PCSTR Names[] =
    {
#ifdef _WIN64
        "TTCharToUnicode", "TTDeleteEmbeddedFont", "TTEmbedFont", "TTEmbedFontEx", "TTEmbedFontFromFileA",
        "TTEnableEmbeddingForFacename", "TTGetEmbeddedFontInfo", "TTGetEmbeddingType", "TTGetNewFontName",
        "TTIsEmbeddingEnabled", "TTIsEmbeddingEnabledForFacename", "TTLoadEmbeddedFont", "TTRunValidationTests",
        "TTRunValidationTestsEx",
#else
        "TTCharToUnicode", "TTDeleteEmbeddedFont", "TTEmbedFont", "TTEmbedFontFromFileA", "TTEnableEmbeddingForFacename",
        "TTGetEmbeddedFontInfo", "TTGetEmbeddingType", "TTIsEmbeddingEnabled", "TTIsEmbeddingEnabledForFacename",
        "TTLoadEmbeddedFont", "TTRunValidationTests", "_TTCharToUnicode@24", "_TTDeleteEmbeddedFont@12", "_TTEmbedFont@44",
        "_TTEmbedFontFromFileA@52", "_TTEnableEmbeddingForFacename@8", "_TTGetEmbeddedFontInfo@28", "_TTGetEmbeddingType@8",
        "_TTIsEmbeddingEnabled@8", "_TTIsEmbeddingEnabledForFacename@8", "_TTLoadEmbeddedFont@40", "_TTRunValidationTests@8",
        "TTEmbedFontEx", "TTRunValidationTestsEx", "TTGetNewFontName",
#endif
    };
    HMODULE Module = GetModuleHandleW(L"t2embed.dll");
    FARPROC Address;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Names); i++)
    {
        Address = GetProcAddress(Module, Names[i]);
        ok(Address != NULL, "%s is missing\n", Names[i]);
        ok(Address == GetProcAddress(Module, (PCSTR)(ULONG_PTR)(i + 1)), "%s is not ordinal %lu\n", Names[i], i + 1);
    }
    ok(!GetProcAddress(Module, (PCSTR)(ULONG_PTR)(ARRAYSIZE(Names) + 1)), "Ordinal %lu exists\n", (ULONG)ARRAYSIZE(Names) + 1);
#ifdef _WIN64
    ok(!GetProcAddress(Module, "_TTEmbedFont@44"), "The decorated name is exported\n");
#endif
}

static void TestCharToUnicode(void)
{
    static UCHAR Codes[] = { 'A', 0xE9, 0x80 };
    static const USHORT Latin[] = { 'A', 0xE9, 0x20AC };
    HDC Dc = CreateCompatibleDC(NULL);
    TEST_FONT_INFO Info;
    USHORT Output[4];
    HFONT OldFont;
    TEST_FONT Font;
    HANDLE Memory;
    DWORD Count;
    LONG Result;

    InitFontInfo(&Info, L"Chars");
    BuildFont(&Font, &Info);
    Memory = AddFontMemResourceEx(Font.Data, Font.Size, NULL, &Count);
    ok(Memory != NULL, "AddFontMemResourceEx failed\n");
    OldFont = SelectTestFont(Dc, Info.Family, FW_NORMAL, FALSE);

    memset(Output, 0x77, sizeof(Output));
    Result = TTCharToUnicode(Dc, Codes, ARRAYSIZE(Codes), Output, ARRAYSIZE(Output), 0);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    ok(!memcmp(Output, Latin, sizeof(Latin)), "got %x %x %x\n", Output[0], Output[1], Output[2]);
    ok(Output[3] == 0x7777, "got %x after the output\n", Output[3]);

    memset(Output, 0x77, sizeof(Output));
    Result = TTCharToUnicode(Dc, Codes, ARRAYSIZE(Codes), Output, 2, 0);
    ok(Result == E_ERRORCONVERTINGCHARS, "returned %#lx\n", Result);
    ok(Output[1] == 0xE9 && Output[2] == 0x7777, "got %x %x\n", Output[1], Output[2]);

    Result = TTCharToUnicode(Dc, Codes, ARRAYSIZE(Codes), Output, 0, 0);
    ok(Result == ARRAYSIZE(Codes), "returned %#lx\n", Result);
    Result = TTCharToUnicode(Dc, NULL, 1, Output, 1, 0);
    ok(Result == E_ERRORCONVERTINGCHARS, "returned %#lx\n", Result);
    Result = TTCharToUnicode(Dc, Codes, 1, NULL, 1, 0);
    ok(Result == E_ERRORCONVERTINGCHARS, "returned %#lx\n", Result);
    Result = TTCharToUnicode(Dc, Codes, 0, Output, 1, 0);
    ok(Result == E_ERRORCONVERTINGCHARS, "returned %#lx\n", Result);
    Result = TTCharToUnicode(NULL, Codes, 1, Output, 1, 0);
    ok(Result == E_HDCINVALID, "returned %#lx\n", Result);

    DeleteObject(SelectObject(Dc, OldFont));
    SelectObject(Dc, GetStockObject(SYSTEM_FONT));
    Result = TTCharToUnicode(Dc, Codes, 1, Output, 1, 0);
    ok(Result == E_ERRORCONVERTINGCHARS, "returned %#lx\n", Result);
    DeleteDC(Dc);
    RemoveFontMemResourceEx(Memory);
}

static void TestExcludeList(void)
{
    DWORD Value = 1, Size = sizeof(Value), Type = 0;
    BOOL Enabled = FALSE, KeyExisted;
    CHAR FaceName[32];
    LONG Result;
    HKEY Key;

    Result = TTEnableEmbeddingForFacename(NULL, FALSE);
    ok(Result == E_FACENAMEINVALID, "returned %#lx\n", Result);

    sprintf(FaceName, "T2E Exclude %lx", GetCurrentProcessId());
    KeyExisted = !RegOpenKeyExW(HKEY_LOCAL_MACHINE, EXCLUDE_KEY, 0, KEY_READ, &Key);
    if (KeyExisted)
        RegCloseKey(Key);

    Result = TTEnableEmbeddingForFacename(FaceName, FALSE);
    if (Result == E_ERRORACCESSINGEXCLUDELIST)
    {
        Result = RegCreateKeyExW(HKEY_LOCAL_MACHINE, EXCLUDE_KEY, 0, NULL, 0, KEY_SET_VALUE, NULL, &Key, NULL);
        if (Result == ERROR_SUCCESS)
            RegCloseKey(Key);
        ok(Result == ERROR_ACCESS_DENIED, "The key is accessible, error %ld\n", Result);
        skip("The exclusion list needs administrator rights\n");
        return;
    }
    ok(Result == E_NONE, "returned %#lx\n", Result);

    Result = RegOpenKeyExW(HKEY_LOCAL_MACHINE, EXCLUDE_KEY, 0, KEY_READ, &Key);
    ok(Result == ERROR_SUCCESS, "The key was not created, error %ld\n", Result);
    if (Result)
        return;

    Result = RegQueryValueExA(Key, FaceName, NULL, &Type, (BYTE *)&Value, &Size);
    ok(Result == ERROR_SUCCESS && Type == REG_DWORD && !Value, "got error %ld, type %lu, value %lu\n", Result, Type, Value);
    Result = TTIsEmbeddingEnabledForFacename(FaceName, &Enabled);
    ok(Result == E_NONE && !Enabled, "returned %#lx, enabled %d\n", Result, Enabled);

    Result = TTEnableEmbeddingForFacename(FaceName, TRUE);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    Result = RegQueryValueExA(Key, FaceName, NULL, NULL, NULL, NULL);
    ok(Result == ERROR_FILE_NOT_FOUND, "The value is still there, error %ld\n", Result);
    Result = TTEnableEmbeddingForFacename(FaceName, TRUE);
    ok(Result == E_NONE, "returned %#lx\n", Result);
    RegCloseKey(Key);

    if (!KeyExisted)
        RegDeleteKeyW(HKEY_LOCAL_MACHINE, EXCLUDE_KEY);
}

static void TestValidation(void)
{
    LONG Result;

    Result = TTRunValidationTests(NULL, NULL);
    ok(Result == E_API_NOTIMPL, "returned %#lx\n", Result);
    Result = TTRunValidationTestsEx(NULL, NULL);
    ok(Result == E_API_NOTIMPL, "returned %#lx\n", Result);
}

START_TEST(Exports)
{
    RUN_CASES(TestOrdinals);
    RUN_CASES(TestCharToUnicode);
    RUN_CASES(TestExcludeList);
    RUN_CASES(TestValidation);
}
