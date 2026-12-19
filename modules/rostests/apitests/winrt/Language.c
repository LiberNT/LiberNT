/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the static methods of Windows.Globalization.Language
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_Globalization
#include <windows.globalization.h>

static const struct
{
    const WCHAR *Tag;
    BOOL WellFormed;
} Tags[] =
{
    { L"en", TRUE }, { L"en-US", TRUE }, { L"EN-us", TRUE }, { L"fra", TRUE }, { L"xx", TRUE }, { L"qaa", TRUE },
    { L"zh-Hans-CN", TRUE }, { L"zh-cmn-Hans-CN", TRUE }, { L"sl-rozaj-biske-nedis", TRUE }, { L"de-1996", TRUE },
    { L"de-CH-1996", TRUE }, { L"en-a-bbb", TRUE }, { L"en-u-co-phonebk", TRUE }, { L"en-x-private", TRUE },
    { L"x-private", TRUE }, { L"x-a-b-c", TRUE }, { L"i-klingon", TRUE }, { L"en-GB-oed", TRUE }, { L"zh-min-nan", TRUE },
    { L"es-419", TRUE }, { L"de-1996-1996", TRUE }, { L"zh-yue", TRUE },
    { L"en-abc", TRUE }, { L"ar-a-aaa-b-bbb-x-y", TRUE },
    { L"", FALSE }, { L"e", FALSE }, { L"1", FALSE }, { L"abcdefghi", FALSE }, { L"en-", FALSE }, { L"-en", FALSE },
    { L"en--US", FALSE }, { L"en_US", FALSE }, { L"en US", FALSE }, { L"en-US-", FALSE }, { L"en-a", FALSE },
    { L"en-x", FALSE }, { L"x", FALSE }, { L"x-", FALSE }, { L"en-US-GB", FALSE }, { L"en-123456789", FALSE },
    { L"en-a-bbb-a-ccc", FALSE }, { L"abcd", FALSE }, { L"abcde", FALSE }, { L"abcdefgh", FALSE },
    { L"zh-Hans-Hant", FALSE }, { L"e1", FALSE },
    { L"i-unknown", FALSE }, { L"en-\x00e9t", FALSE }, { L"12-34", FALSE }, { L"en-a-b", FALSE },
    { L"zh-abc-def-ghi-jkl", FALSE }, { L"en-abc-def-ghi", FALSE }, { L"en-abc-def", FALSE }, { L"en-0-abc", TRUE },
};

static void CheckWellFormed(ILanguageStatics *Statics)
{
    boolean Result;
    HSTRING Tag;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Tags); i++)
    {
        WindowsCreateString(Tags[i].Tag, lstrlenW(Tags[i].Tag), &Tag);
        Result = 0xcc;
        hr = ILanguageStatics_IsWellFormed(Statics, Tag, &Result);
        ok(hr == S_OK, "%s: got 0x%08lx\n", wine_dbgstr_w(Tags[i].Tag), hr);
        ok(Result == Tags[i].WellFormed, "%s: got %u\n", wine_dbgstr_w(Tags[i].Tag), Result);
        WindowsDeleteString(Tag);
    }
}

static void CheckInputLanguage(ILanguageStatics *Statics)
{
    WCHAR Expected[LOCALE_NAME_MAX_LENGTH];
    HSTRING Tag = NULL;
    const WCHAR *Text;
    HRESULT hr;

    hr = ILanguageStatics_get_CurrentInputMethodLanguageTag(Statics, &Tag);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    LCIDToLocaleName(LOWORD(GetKeyboardLayout(0)), Expected, ARRAYSIZE(Expected), 0);
    Text = WindowsGetStringRawBuffer(Tag, NULL);
    ok(!lstrcmpW(Text, Expected), "got %s, the keyboard has %s\n", wine_dbgstr_w(Text), wine_dbgstr_w(Expected));
    WindowsDeleteString(Tag);
}

START_TEST(Language)
{
    ILanguageStatics2 *Statics2 = NULL;
    ILanguageStatics *Statics = NULL;
    boolean Result;
    HSTRING Tag;
    HRESULT hr;

    RoInitialize(RO_INIT_SINGLETHREADED);
    hr = GetFactory(L"Windows.Globalization.Language", &IID_ILanguageStatics, (void **)&Statics);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckWellFormed(Statics);
        CheckInputLanguage(Statics);
        hr = ILanguageStatics_QueryInterface(Statics, &IID_ILanguageStatics2, (void **)&Statics2);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            Result = 0xcc;
            WindowsCreateString(L"not a tag", 9, &Tag);
            hr = ILanguageStatics2_TrySetInputMethodLanguageTag(Statics2, Tag, &Result);
            ok(hr == S_OK, "got 0x%08lx\n", hr);
            ok(Result == FALSE, "got %u\n", Result);
            WindowsDeleteString(Tag);
            CheckInputLanguage(Statics);
            ILanguageStatics2_Release(Statics2);
        }
        ILanguageStatics_Release(Statics);
    }
    RoUninitialize();
}
