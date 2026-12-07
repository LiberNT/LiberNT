/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the characters ScriptIsComplex counts for each of its flags
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <usp10.h>

static BOOL IsAsciiNeutral(WCHAR Char)
{
    return Char == 0x0c ||
           (Char >= 0x20 && Char <= 0x2f) ||
           (Char >= 0x3a && Char <= 0x40) ||
           (Char >= 0x5b && Char <= 0x60) ||
           (Char >= 0x7b && Char <= 0x7e);
}

static void TestAscii(void)
{
    WCHAR Char;
    HRESULT hr, Expected;

    for (Char = 0; Char < 0x80; Char++)
    {
        hr = ScriptIsComplex(&Char, 1, SIC_NEUTRAL);
        Expected = IsAsciiNeutral(Char) ? S_OK : S_FALSE;
        ok(hr == Expected, "U+%04x: SIC_NEUTRAL returned 0x%08lx, expected 0x%08lx\n", Char, hr, Expected);

        hr = ScriptIsComplex(&Char, 1, SIC_ASCIIDIGIT);
        Expected = (Char >= '0' && Char <= '9') ? S_OK : S_FALSE;
        ok(hr == Expected, "U+%04x: SIC_ASCIIDIGIT returned 0x%08lx, expected 0x%08lx\n", Char, hr, Expected);

        hr = ScriptIsComplex(&Char, 1, 0);
        ok(hr == S_FALSE, "U+%04x: no flag returned 0x%08lx\n", Char, hr);
    }
}

static void TestStrings(void)
{
    static const DWORD Flags[] =
    {
        0, SIC_NEUTRAL, SIC_COMPLEX, SIC_ASCIIDIGIT, SIC_NEUTRAL | SIC_COMPLEX,
        SIC_NEUTRAL | SIC_ASCIIDIGIT, SIC_COMPLEX | SIC_ASCIIDIGIT
    };
    static const struct
    {
        PCWSTR Text;
        HRESULT Expected[ARRAYSIZE(Flags)];
    } Tests[] =
    {
        { L"\x202a" L"1\x202c", { S_FALSE, S_FALSE, S_OK,    S_OK,    S_OK,    S_OK,    S_OK } },
        { L"1",                 { S_FALSE, S_FALSE, S_FALSE, S_OK,    S_FALSE, S_OK,    S_OK } },
        { L"a b",               { S_FALSE, S_OK,    S_FALSE, S_FALSE, S_OK,    S_OK,    S_FALSE } },
        { L"a",                 { S_FALSE, S_FALSE, S_FALSE, S_FALSE, S_FALSE, S_FALSE, S_FALSE } },
        { L" ",                 { S_FALSE, S_OK,    S_FALSE, S_FALSE, S_OK,    S_OK,    S_FALSE } },
        { L"\x05d0",            { S_FALSE, S_FALSE, S_OK,    S_FALSE, S_OK,    S_FALSE, S_OK } },
        { L"\x05d0 ",           { S_FALSE, S_OK,    S_OK,    S_FALSE, S_OK,    S_OK,    S_OK } },
        { L"",                  { S_FALSE, S_FALSE, S_FALSE, S_FALSE, S_FALSE, S_FALSE, S_FALSE } },
    };
    UINT i, j;
    HRESULT hr;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        for (j = 0; j < ARRAYSIZE(Flags); j++)
        {
            hr = ScriptIsComplex(Tests[i].Text, lstrlenW(Tests[i].Text), Flags[j]);
            ok(hr == Tests[i].Expected[j], "String %u, flags %#lx: returned 0x%08lx, expected 0x%08lx\n",
               i, Flags[j], hr, Tests[i].Expected[j]);
        }
    }
}

START_TEST(ScriptIsComplex)
{
    TestAscii();
    TestStrings();
}
