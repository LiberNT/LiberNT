/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the number formatters and rounders of Windows.Globalization.NumberFormatting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winrt_apitest.h"
#include <math.h>

#define WIDL_using_Windows_Globalization_NumberFormatting
#include <windows.globalization.numberformatting.h>

#define NAMESPACE L"Windows.Globalization.NumberFormatting."

static INumberFormatter *CreateFormatter(const WCHAR *Kind, const WCHAR *Language)
{
    IIterable_HSTRING *Languages = CreateStringList(Language);
    HSTRING Region = CreateHString(L"US");
    IPermilleFormatterFactory *Permille;
    IDecimalFormatterFactory *Decimal;
    INumberFormatter *Formatter = NULL;
    IPercentFormatterFactory *Percent;
    WCHAR Class[128];
    HRESULT hr;

    swprintf(Class, ARRAYSIZE(Class), NAMESPACE L"%ls", Kind);
    if (!wcscmp(Kind, L"DecimalFormatter"))
    {
        hr = GetFactory(Class, &IID_IDecimalFormatterFactory, (void **)&Decimal);
        ok(hr == S_OK, "%ls: got 0x%08lx\n", Kind, hr);
        if (SUCCEEDED(hr))
        {
            hr = IDecimalFormatterFactory_CreateDecimalFormatter(Decimal, Languages, Region, &Formatter);
            IDecimalFormatterFactory_Release(Decimal);
        }
    }
    else if (!wcscmp(Kind, L"PercentFormatter"))
    {
        hr = GetFactory(Class, &IID_IPercentFormatterFactory, (void **)&Percent);
        ok(hr == S_OK, "%ls: got 0x%08lx\n", Kind, hr);
        if (SUCCEEDED(hr))
        {
            hr = IPercentFormatterFactory_CreatePercentFormatter(Percent, Languages, Region, &Formatter);
            IPercentFormatterFactory_Release(Percent);
        }
    }
    else
    {
        hr = GetFactory(Class, &IID_IPermilleFormatterFactory, (void **)&Permille);
        ok(hr == S_OK, "%ls: got 0x%08lx\n", Kind, hr);
        if (SUCCEEDED(hr))
        {
            hr = IPermilleFormatterFactory_CreatePermilleFormatter(Permille, Languages, Region, &Formatter);
            IPermilleFormatterFactory_Release(Permille);
        }
    }
    ok(hr == S_OK, "%ls %ls: got 0x%08lx\n", Kind, Language, hr);
    WindowsDeleteString(Region);
    IIterable_HSTRING_Release(Languages);
    return Formatter;
}

static void CheckFormat(INumberFormatter *Formatter)
{
    static const struct
    {
        double Value;
        const WCHAR *Text;
    } Values[] =
    {
        { 0.0, L"0.00" }, { 0.045, L"0.045" }, { 2.675, L"2.675" }, { 1e21, L"1000000000000000000000.00" },
        { 100.0, L"100.00" }, { 99.995, L"99.995" }, { -0.5, L"-0.50" },
    };
    INumberFormatterOptions *Options;
    HSTRING Text;
    boolean Flag;
    INT32 Digits;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        hr = INumberFormatter_FormatDouble(Formatter, Values[i].Value, &Text);
        ok(hr == S_OK, "%u: got 0x%08lx\n", i, hr);
        ok_hstring(Text, Values[i].Text);
    }
    INumberFormatter_FormatDouble(Formatter, NAN, &Text);
    ok_hstring(Text, L"NaN");
    INumberFormatter_FormatDouble(Formatter, INFINITY, &Text);
    ok_hstring(Text, L"\x221e");
    INumberFormatter_FormatDouble(Formatter, -INFINITY, &Text);
    ok_hstring(Text, L"-\x221e");
    INumberFormatter_FormatInt(Formatter, MINLONGLONG, &Text);
    ok_hstring(Text, L"-9223372036854775808.00");
    INumberFormatter_FormatUInt(Formatter, MAXULONGLONG, &Text);
    ok_hstring(Text, L"18446744073709551615.00");

    hr = INumberFormatter_QueryInterface(Formatter, &IID_INumberFormatterOptions, (void **)&Options);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    INumberFormatterOptions_get_IntegerDigits(Options, &Digits);
    ok(Digits == 1, "got %d\n", Digits);
    INumberFormatterOptions_get_FractionDigits(Options, &Digits);
    ok(Digits == 2, "got %d\n", Digits);
    INumberFormatterOptions_get_IsGrouped(Options, &Flag);
    ok(!Flag, "got %u\n", Flag);
    INumberFormatterOptions_get_NumeralSystem(Options, &Text);
    ok_hstring(Text, L"Latn");
    INumberFormatterOptions_get_ResolvedLanguage(Options, &Text);
    ok_hstring(Text, L"en-US");
    INumberFormatterOptions_put_IsGrouped(Options, TRUE);
    INumberFormatter_FormatDouble(Formatter, -1234567.891, &Text);
    ok_hstring(Text, L"-1,234,567.891");
    INumberFormatterOptions_put_IsGrouped(Options, FALSE);
    INumberFormatterOptions_Release(Options);
}

static void CheckParse(INumberFormatter *Formatter)
{
    static const struct
    {
        const WCHAR *Text;
        BOOL IsInteger;
        BOOL IsDouble;
        double Value;
    } Values[] =
    {
        { L"0", TRUE, TRUE, 0.0 }, { L"-1", TRUE, TRUE, -1.0 }, { L"+1", FALSE, FALSE }, { L"12.5", FALSE, TRUE, 12.5 },
        { L"1,234", TRUE, TRUE, 1234.0 }, { L"1,234.5", FALSE, TRUE, 1234.5 }, { L"1,2,3", FALSE, FALSE },
        { L"1234,5", FALSE, FALSE }, { L",1", FALSE, FALSE }, { L"1,", TRUE, TRUE, 1.0 }, { L".5", FALSE, TRUE, 0.5 },
        { L"5.", TRUE, TRUE, 5.0 }, { L"", FALSE, FALSE }, { L" 1", FALSE, FALSE }, { L"1 ", FALSE, FALSE },
        { L"1e5", FALSE, FALSE }, { L"1a", FALSE, FALSE }, { L"-", FALSE, FALSE }, { L".", FALSE, FALSE },
        { L"00012", TRUE, TRUE, 12.0 }, { L"$5", FALSE, FALSE }, { L"(5)", FALSE, FALSE }, { L"5-", FALSE, FALSE },
        { L"1.0", TRUE, TRUE, 1.0 }, { L"9223372036854775808", FALSE, TRUE, 9223372036854775808.0 },
        { L"\x0661\x0662", TRUE, TRUE, 12.0 }, { L"\xff11\xff12", TRUE, TRUE, 12.0 }, { L"\x2212\x0035", FALSE, FALSE },
    };
    IReference_DOUBLE *Double;
    IReference_INT64 *Integer;
    INumberParser *Parser;
    double Number;
    HSTRING Text;
    INT64 Value;
    HRESULT hr;
    UINT i;

    hr = INumberFormatter_QueryInterface(Formatter, &IID_INumberParser, (void **)&Parser);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        Text = CreateHString(Values[i].Text);
        Integer = NULL;
        hr = INumberParser_ParseInt(Parser, Text, &Integer);
        ok(hr == S_OK, "%s: got 0x%08lx\n", wine_dbgstr_w(Values[i].Text), hr);
        ok(!!Integer == Values[i].IsInteger, "%s: got %p\n", wine_dbgstr_w(Values[i].Text), Integer);
        if (Integer)
        {
            IReference_INT64_get_Value(Integer, &Value);
            ok(Value == (INT64)Values[i].Value, "%s: got %I64d\n", wine_dbgstr_w(Values[i].Text), Value);
            IReference_INT64_Release(Integer);
        }
        Double = NULL;
        hr = INumberParser_ParseDouble(Parser, Text, &Double);
        ok(hr == S_OK, "%s: got 0x%08lx\n", wine_dbgstr_w(Values[i].Text), hr);
        ok(!!Double == Values[i].IsDouble, "%s: got %p\n", wine_dbgstr_w(Values[i].Text), Double);
        if (Double)
        {
            IReference_DOUBLE_get_Value(Double, &Number);
            ok(Number == Values[i].Value, "%s: got %.17g\n", wine_dbgstr_w(Values[i].Text), Number);
            IReference_DOUBLE_Release(Double);
        }
        WindowsDeleteString(Text);
    }
    INumberParser_Release(Parser);
}

static void CheckIncrement(INumberFormatter *Formatter)
{
    static const struct
    {
        RoundingAlgorithm Algorithm;
        double Increment;
        double Value;
        double Result;
    } Values[] =
    {
        { RoundingAlgorithm_RoundTowardsZero, 0.25, 1.4, 1.25 }, { RoundingAlgorithm_RoundTowardsZero, 0.25, -1.6, -1.5 },
        { RoundingAlgorithm_RoundTowardsZero, 0.25, 1234.5678, 1234.5 }, { RoundingAlgorithm_RoundTowardsZero, 1, -2.5, -2 },
        { RoundingAlgorithm_RoundTowardsZero, 1, 12345678, 12345678 }, { RoundingAlgorithm_RoundTowardsZero, 1, 1e17, 1e17 },
    };
    INumberRounderOption *Option;
    IIncrementNumberRounder *Increment;
    INumberRounder *Rounder;
    IInspectable *Object;
    HSTRING Class, Text;
    double Result;
    HRESULT hr;
    UINT i;

    Class = CreateHString(NAMESPACE L"IncrementNumberRounder");
    hr = RoActivateInstance(Class, &Object);
    WindowsDeleteString(Class);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    IInspectable_QueryInterface(Object, &IID_INumberRounder, (void **)&Rounder);
    hr = IInspectable_QueryInterface(Object, &IID_IIncrementNumberRounder, (void **)&Increment);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = IIncrementNumberRounder_put_Increment(Increment, 0.0);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    hr = IIncrementNumberRounder_put_Increment(Increment, 1.5);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    hr = IIncrementNumberRounder_put_RoundingAlgorithm(Increment, RoundingAlgorithm_None);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        hr = IIncrementNumberRounder_put_RoundingAlgorithm(Increment, Values[i].Algorithm);
        ok(hr == S_OK, "%u: got 0x%08lx\n", i, hr);
        hr = IIncrementNumberRounder_put_Increment(Increment, Values[i].Increment);
        ok(hr == S_OK, "%u: got 0x%08lx\n", i, hr);
        hr = INumberRounder_RoundDouble(Rounder, Values[i].Value, &Result);
        ok(hr == S_OK, "%u: got 0x%08lx\n", i, hr);
        ok(Result == Values[i].Result, "%u: got %.17g\n", i, Result);
    }

    IIncrementNumberRounder_put_Increment(Increment, 0.25);
    hr = INumberFormatter_QueryInterface(Formatter, &IID_INumberRounderOption, (void **)&Option);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    hr = INumberRounderOption_put_NumberRounder(Option, Rounder);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    INumberFormatter_FormatDouble(Formatter, 1.4, &Text);
    ok_hstring(Text, L"1.25");
    INumberRounderOption_put_NumberRounder(Option, NULL);
    INumberRounderOption_Release(Option);
    IIncrementNumberRounder_Release(Increment);
    INumberRounder_Release(Rounder);
    IInspectable_Release(Object);
}

static void CheckSignificantDigits(void)
{
    static const struct
    {
        RoundingAlgorithm Algorithm;
        double Value;
        double Result;
    } Values[] =
    {
        { RoundingAlgorithm_RoundHalfUp, 1234.5678, 1230 }, { RoundingAlgorithm_RoundHalfUp, -1234.5678, -1230 },
        { RoundingAlgorithm_RoundHalfUp, 2.675, 2.68 }, { RoundingAlgorithm_RoundHalfToOdd, 2.675, 2.67 },
        { RoundingAlgorithm_RoundHalfUp, 1e17, 1e17 }, { RoundingAlgorithm_RoundHalfUp, 1e-7, 1e-7 },
        { RoundingAlgorithm_RoundHalfUp, 0.0, 0.0 },
    };
    ISignificantDigitsNumberRounder *Digits;
    RoundingAlgorithm Algorithm;
    INumberRounder *Rounder;
    IInspectable *Object;
    HSTRING Class;
    double Result;
    UINT32 Count;
    HRESULT hr;
    UINT i;

    Class = CreateHString(NAMESPACE L"SignificantDigitsNumberRounder");
    hr = RoActivateInstance(Class, &Object);
    WindowsDeleteString(Class);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return;
    IInspectable_QueryInterface(Object, &IID_INumberRounder, (void **)&Rounder);
    hr = IInspectable_QueryInterface(Object, &IID_ISignificantDigitsNumberRounder, (void **)&Digits);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    ISignificantDigitsNumberRounder_get_RoundingAlgorithm(Digits, &Algorithm);
    ok(Algorithm == RoundingAlgorithm_RoundHalfUp, "got %u\n", Algorithm);
    hr = ISignificantDigitsNumberRounder_put_SignificantDigits(Digits, 0);
    ok(hr == E_INVALIDARG, "got 0x%08lx\n", hr);
    ISignificantDigitsNumberRounder_get_SignificantDigits(Digits, &Count);
    ok(Count == 1, "got %u\n", Count);
    ISignificantDigitsNumberRounder_put_SignificantDigits(Digits, 3);
    for (i = 0; i < ARRAYSIZE(Values); i++)
    {
        ISignificantDigitsNumberRounder_put_RoundingAlgorithm(Digits, Values[i].Algorithm);
        hr = INumberRounder_RoundDouble(Rounder, Values[i].Value, &Result);
        ok(hr == S_OK, "%u: got 0x%08lx\n", i, hr);
        ok(Result == Values[i].Result, "%u: got %.17g\n", i, Result);
    }
    ISignificantDigitsNumberRounder_Release(Digits);
    INumberRounder_Release(Rounder);
    IInspectable_Release(Object);
}

START_TEST(NumberFormatting)
{
    INumberFormatter *Formatter;
    HSTRING Text;

    RoInitialize(RO_INIT_SINGLETHREADED);
    Formatter = CreateFormatter(L"DecimalFormatter", L"en-US");
    if (Formatter)
    {
        CheckFormat(Formatter);
        CheckParse(Formatter);
        CheckIncrement(Formatter);
        INumberFormatter_Release(Formatter);
    }
    CheckSignificantDigits();
    Formatter = CreateFormatter(L"DecimalFormatter", L"de-DE");
    if (Formatter)
    {
        INumberFormatter_FormatDouble(Formatter, 12345.6, &Text);
        ok_hstring(Text, L"12345,60");
        INumberFormatter_Release(Formatter);
    }
    Formatter = CreateFormatter(L"PercentFormatter", L"en-US");
    if (Formatter)
    {
        INumberFormatter_FormatDouble(Formatter, 0.5, &Text);
        ok_hstring(Text, L"50.00%");
        INumberFormatter_Release(Formatter);
    }
    Formatter = CreateFormatter(L"PermilleFormatter", L"en-US");
    if (Formatter)
    {
        INumberFormatter_FormatDouble(Formatter, 0.5, &Text);
        ok_hstring(Text, L"500.00\x2030");
        INumberFormatter_Release(Formatter);
    }
    RoUninitialize();
}
