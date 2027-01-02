/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test for the limits of the date, time, number and currency formats
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define KEPT 0xdead
#define ENGLISH MAKELCID(MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), SORT_DEFAULT)

static WCHAR Format[9000], Buffer[20000];
static CHAR AnsiFormat[9000], AnsiBuffer[20000];

static void
Fill(ULONG Length, WCHAR Character)
{
    ULONG i;

    for (i = 0; i < Length; i++)
    {
        Format[i] = Character;
        AnsiFormat[i] = (CHAR)Character;
    }
    Format[Length] = UNICODE_NULL;
    AnsiFormat[Length] = ANSI_NULL;
}

static void
TestDates(void)
{
    static const ULONG Lengths[] = { 10, 80, 128, 129, 254, 255, 256, 257, 1000, 8000 };
    static const SYSTEMTIME Time = { 2026, 12, 3, 30, 13, 5, 9, 7 };
    ULONG i, k, Expected;

    /* The first call of a process clears the last error */
    GetDateFormatW(ENGLISH, 0, &Time, NULL, Buffer, RTL_NUMBER_OF(Buffer));

    for (i = 0; i < RTL_NUMBER_OF(Lengths); i++)
    {
        winetest_push_context("%lu characters", Lengths[i]);
        Fill(Lengths[i], L'x');
        Expected = Lengths[i] < 256 ? Lengths[i] + 1 : 0;
        SetLastError(KEPT);
        ok_long(GetDateFormatW(ENGLISH, 0, &Time, Format, Buffer, RTL_NUMBER_OF(Buffer)), Expected);
        ok_long(GetLastError(), Expected ? KEPT : ERROR_INVALID_PARAMETER);
        ok_long(GetDateFormatW(ENGLISH, 0, &Time, Format, NULL, 0), Expected);
        SetLastError(KEPT);
        ok_long(GetTimeFormatW(ENGLISH, 0, &Time, Format, Buffer, RTL_NUMBER_OF(Buffer)), Expected);
        ok_long(GetLastError(), Expected ? KEPT : ERROR_INVALID_PARAMETER);
        ok_long(GetDateFormatA(ENGLISH, 0, &Time, AnsiFormat, AnsiBuffer, RTL_NUMBER_OF(AnsiBuffer)), Expected);
        ok_long(GetTimeFormatA(ENGLISH, 0, &Time, AnsiFormat, AnsiBuffer, RTL_NUMBER_OF(AnsiBuffer)), Expected);
        winetest_pop_context();
    }

    /* The text has a limit of its own: "Wed-" has as many characters as "ddd-", "Wednesday-" has more */
    for (i = 0; i < 60; i++)
    {
        Fill(0, L' ');
        for (k = 0; k < i; k++)
            wcscat(Format, L"dddd-");
        Expected = i * 10 + 1;
        if (i > 51 || Expected > 256)
            Expected = 0;
        SetLastError(KEPT);
        ok_long(GetDateFormatW(ENGLISH, 0, &Time, Format, Buffer, RTL_NUMBER_OF(Buffer)), i ? Expected : 1);
        if (i)
            ok_long(GetLastError(), Expected ? KEPT : ERROR_INVALID_PARAMETER);
    }
}

static void
CheckNumber(const NUMBERFMTW *Number, PCWSTR Expected)
{
    int Result;

    SetLastError(KEPT);
    Buffer[0] = UNICODE_NULL;
    Result = GetNumberFormatW(ENGLISH, 0, L"-1234567.891", Number, Buffer, RTL_NUMBER_OF(Buffer));
    ok_long(Result, Expected ? wcslen(Expected) + 1 : 0);
    ok_long(GetLastError(), Expected ? KEPT : ERROR_INVALID_PARAMETER);
    if (Expected)
        ok(!wcscmp(Buffer, Expected), "%S, expected %S\n", Buffer, Expected);
}

static void
TestNumbers(void)
{
    static const NUMBERFMTW Plain = { 2, 1, 3, L".", L",", 1 };
    static const ULONG Digits[] = { 10, 200, 255, 256, 1000, 8000 };
    static const struct
    {
        UINT NumDigits, LeadingZero, Grouping;
        PCWSTR Decimal, Thousand;
        UINT Order;
        PCWSTR Expected;
    } Numbers[] =
    {
        { 9, 1, 3, L".", L",", 1, L"-1,234,567.891000000" }, { 10, 1, 3, L".", L",", 1 }, { 1000, 1, 3, L".", L",", 1 },
        { ~0u, 1, 3, L".", L",", 1 }, { 2, 2, 3, L".", L",", 1 }, { 2, 1, 9999, L".", L",", 1, L"-1234567.89" },
        { 2, 1, 99999, L".", L",", 1 }, { 2, 1, 3, L"", L",", 1 }, { 2, 1, 3, L"sss", L"ttt", 1, L"-1ttt234ttt567sss89" },
        { 2, 1, 3, L"ssss", L",", 1 }, { 2, 1, 3, L".", L"tttt", 1 }, { 2, 1, 3, L".", L"", 1, L"-1234567.89" },
        { 2, 1, 3, L".", L",", 5 }
    };
    CURRENCYFMTW Currency = { 2, 1, 3, L".", L",", 1, 1, L"ssssssssssss" };
    NUMBERFMTW Number;
    ULONG i;

    CheckNumber(&Plain, L"-1,234,567.89");
    for (i = 0; i < RTL_NUMBER_OF(Numbers); i++)
    {
        winetest_push_context("number %lu", i);
        Number.NumDigits = Numbers[i].NumDigits;
        Number.LeadingZero = Numbers[i].LeadingZero;
        Number.Grouping = Numbers[i].Grouping;
        Number.lpDecimalSep = (PWSTR)Numbers[i].Decimal;
        Number.lpThousandSep = (PWSTR)Numbers[i].Thousand;
        Number.NegativeOrder = Numbers[i].Order;
        CheckNumber(&Number, Numbers[i].Expected);
        winetest_pop_context();
    }

    SetLastError(KEPT);
    ok_long(GetCurrencyFormatW(ENGLISH, 0, L"-1.5", &Currency, Buffer, RTL_NUMBER_OF(Buffer)), 18);
    ok_long(GetLastError(), KEPT);
    Currency.lpCurrencySymbol = L"sssssssssssss";
    ok_long(GetCurrencyFormatW(ENGLISH, 0, L"-1.5", &Currency, Buffer, RTL_NUMBER_OF(Buffer)), 0);
    ok_long(GetLastError(), ERROR_INVALID_PARAMETER);

    /* The order for the other sign counts too */
    Currency.lpCurrencySymbol = L"$";
    Currency.PositiveOrder = 4;
    ok_long(GetCurrencyFormatW(ENGLISH, 0, L"-1.5", &Currency, Buffer, RTL_NUMBER_OF(Buffer)), 0);
    Currency.PositiveOrder = 1;
    Currency.NegativeOrder = 16;
    ok_long(GetCurrencyFormatW(ENGLISH, 0, L"1.5", &Currency, Buffer, RTL_NUMBER_OF(Buffer)), 0);
    Number = Plain;
    Number.NegativeOrder = 5;
    ok_long(GetNumberFormatW(ENGLISH, 0, L"1.5", &Number, Buffer, RTL_NUMBER_OF(Buffer)), 0);

    for (i = 0; i < RTL_NUMBER_OF(Digits); i++)
    {
        ULONG Length = Digits[i] + (Digits[i] - 1) / 3 + 3;

        winetest_push_context("%lu digits", Digits[i]);
        Fill(Digits[i], L'1');
        ok_long(GetNumberFormatW(ENGLISH, LOCALE_NOUSEROVERRIDE, Format, NULL, Buffer, RTL_NUMBER_OF(Buffer)), Length + 1);
        ok_long(GetCurrencyFormatW(ENGLISH, LOCALE_NOUSEROVERRIDE, Format, NULL, Buffer, RTL_NUMBER_OF(Buffer)), Length + 2);
        winetest_pop_context();
    }

    ok_long(GetNumberFormatW(ENGLISH, 0, L"-0", &Plain, Buffer, RTL_NUMBER_OF(Buffer)), 5);
    ok(!wcscmp(Buffer, L"0.00"), "%S\n", Buffer);
    ok_long(GetNumberFormatW(ENGLISH, 0, L"-0.001", &Plain, Buffer, RTL_NUMBER_OF(Buffer)), 5);
    ok(!wcscmp(Buffer, L"0.00"), "%S\n", Buffer);

    Number = Plain;
    Number.NumDigits = 0;
    Number.LeadingZero = 0;
    ok_long(GetNumberFormatW(ENGLISH, 0, L"0", &Number, Buffer, RTL_NUMBER_OF(Buffer)), 2);
    ok(!wcscmp(Buffer, L"0"), "%S\n", Buffer);
    ok_long(GetNumberFormatW(ENGLISH, 0, L"0.0", &Number, Buffer, RTL_NUMBER_OF(Buffer)), 2);
    ok(!wcscmp(Buffer, L"0"), "%S\n", Buffer);
    ok_long(GetNumberFormatW(ENGLISH, 0, L"0.4", &Number, Buffer, RTL_NUMBER_OF(Buffer)), 2);
    ok(!wcscmp(Buffer, L"0"), "%S\n", Buffer);
    ok_long(GetNumberFormatW(ENGLISH, 0, L"-0", &Number, Buffer, RTL_NUMBER_OF(Buffer)), 2);
    ok(!wcscmp(Buffer, L"0"), "%S\n", Buffer);
    ok_long(GetNumberFormatW(ENGLISH, 0, L"0.5", &Number, Buffer, RTL_NUMBER_OF(Buffer)), 2);
    ok(!wcscmp(Buffer, L"1"), "%S\n", Buffer);
    Number.NumDigits = 2;
    ok_long(GetNumberFormatW(ENGLISH, 0, L"0", &Number, Buffer, RTL_NUMBER_OF(Buffer)), 4);
    ok(!wcscmp(Buffer, L".00"), "%S\n", Buffer);

    Currency.NumDigits = 0;
    Currency.LeadingZero = 0;
    Currency.PositiveOrder = 0;
    Currency.NegativeOrder = 0;
    Currency.lpCurrencySymbol = L"$";
    ok_long(GetCurrencyFormatW(ENGLISH, 0, L"0", &Currency, Buffer, RTL_NUMBER_OF(Buffer)), 3);
    ok(!wcscmp(Buffer, L"$0"), "%S\n", Buffer);
    ok_long(GetCurrencyFormatW(ENGLISH, 0, L"-0", &Currency, Buffer, RTL_NUMBER_OF(Buffer)), 3);
    ok(!wcscmp(Buffer, L"$0"), "%S\n", Buffer);
    Currency.NumDigits = 2;
    ok_long(GetCurrencyFormatW(ENGLISH, 0, L"0", &Currency, Buffer, RTL_NUMBER_OF(Buffer)), 5);
    ok(!wcscmp(Buffer, L"$.00"), "%S\n", Buffer);
}

START_TEST(FormatLimits)
{
    TestDates();
    TestNumbers();
}
