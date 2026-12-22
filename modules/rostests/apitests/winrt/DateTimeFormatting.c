/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests the templates and patterns of Windows.Globalization.DateTimeFormatting
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_Globalization
#include <windows.globalization.h>
#define WIDL_using_Windows_Globalization_DateTimeFormatting
#include <windows.globalization.datetimeformatting.h>

/* Every field and every literal starts with a left-to-right mark. */
#define M L"\x200e"

static HRESULT CreateFormatter(IDateTimeFormatterFactory *Factory, const WCHAR *Template, const WCHAR *Language,
                               const WCHAR *Clock, IDateTimeFormatter **Formatter)
{
    HSTRING Strings[4] = { CreateHString(Template), CreateHString(L"US"), CreateHString(L"GregorianCalendar"), CreateHString(Clock) };
    IIterable_HSTRING *Languages = CreateStringList(Language);
    HRESULT hr;
    UINT i;

    *Formatter = NULL;
    hr = IDateTimeFormatterFactory_CreateDateTimeFormatterContext(Factory, Strings[0], Languages, Strings[1], Strings[2],
                                                                  Strings[3], Formatter);
    IIterable_HSTRING_Release(Languages);
    for (i = 0; i < ARRAYSIZE(Strings); i++)
        WindowsDeleteString(Strings[i]);
    return hr;
}

static void CheckTemplates(IDateTimeFormatterFactory *Factory)
{
    static const struct
    {
        const WCHAR *Language;
        const WCHAR *Clock;
        const WCHAR *Template;
        const WCHAR *Pattern;
        const WCHAR *Text;
    } Templates[] =
    {
        { L"en-US", L"24HourClock", L"month year", M L"{month.solo.full}" M L" " M L"{year.full}", M L"February" M L" " M L"2024" },
        { L"en-US", L"24HourClock", L"year", M L"{year.full}", M L"2024" },
        { L"en-US", L"24HourClock", L"month", M L"{month.solo.full}", M L"February" },
        { L"en-US", L"24HourClock", L"day", M L"{day.integer}", M L"29" },
        { L"en-US", L"24HourClock", L"dayofweek", M L"{dayofweek.solo.full}", M L"Thursday" },
        { L"en-US", L"24HourClock", L"dayofweek.abbreviated", M L"{dayofweek.solo.abbreviated}", M L"Thu" },
        { L"en-US", L"24HourClock", L"day month.full year", M L"{month.full}" M L" " M L"{day.integer}" M L", " M L"{year.full}",
          M L"February" M L" " M L"29" M L", " M L"2024" },
        { L"en-US", L"24HourClock", L"month day", M L"{month.full}" M L" " M L"{day.integer}", M L"February" M L" " M L"29" },
        { L"en-US", L"24HourClock", L"month.abbreviated day", M L"{month.abbreviated}" M L" " M L"{day.integer}",
          M L"Feb" M L" " M L"29" },
        { L"en-US", L"24HourClock", L"shortdate", M L"{month.integer}" M L"/" M L"{day.integer}" M L"/" M L"{year.full}",
          M L"2" M L"/" M L"29" M L"/" M L"2024" },
        { L"en-US", L"24HourClock", L"longdate",
          M L"{dayofweek.full}" M L", " M L"{month.full}" M L" " M L"{day.integer}" M L", " M L"{year.full}",
          M L"Thursday" M L", " M L"February" M L" " M L"29" M L", " M L"2024" },
        { L"en-US", L"12HourClock", L"shorttime", M L"{hour.integer}" M L":" M L"{minute.integer(2)}" M L" " M L"{period.abbreviated}",
          M L"1" M L":" M L"05" M L" " M L"PM" },
        { L"en-US", L"12HourClock", L"hour", M L"{hour.integer}" M L" " M L"{period.abbreviated}", M L"1" M L" " M L"PM" },
        { L"en-US", L"24HourClock", L"{day.integer}/{month.integer}/{year.full}", L"{day.integer}/{month.integer}/{year.full}", L"29/2/2024" },
        { L"en-US", L"24HourClock", L"{dayofweek.abbreviated(2)}", L"{dayofweek.abbreviated(2)}", L"Th" },
        { L"en-US", L"24HourClock", L"text {day.integer} more", L"text {day.integer} more", L"text 29 more" },
        { L"ja-JP", L"24HourClock", L"year", M L"{year.full}" M L"\x5e74", M L"2024" M L"\x5e74" },
        { L"ja-JP", L"24HourClock", L"day", M L"{day.integer}" M L"\x65e5", M L"29" M L"\x65e5" },
    };
    static const SYSTEMTIME LocalTime = { 2024, 2, 4, 29, 13, 5, 9, 0 };
    DateTime Time = { 0 };
    SYSTEMTIME SystemTime;
    FILETIME FileTime;
    IVectorView_HSTRING *Patterns;
    IDateTimeFormatter *Formatter;
    HSTRING Text;
    UINT32 Count;
    HRESULT hr;
    UINT i;

    /* The formatter shows the time in the zone of the machine */
    ok(TzSpecificLocalTimeToSystemTime(NULL, &LocalTime, &SystemTime) && SystemTimeToFileTime(&SystemTime, &FileTime),
       "converting the time failed %lu\n", GetLastError());
    Time.UniversalTime = ((LONGLONG)FileTime.dwHighDateTime << 32) | FileTime.dwLowDateTime;

    for (i = 0; i < ARRAYSIZE(Templates); i++)
    {
        winetest_push_context("%ls %ls", Templates[i].Language, Templates[i].Template);
        hr = CreateFormatter(Factory, Templates[i].Template, Templates[i].Language, Templates[i].Clock, &Formatter);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = IDateTimeFormatter_get_Patterns(Formatter, &Patterns);
            ok(hr == S_OK, "got 0x%08lx\n", hr);
            IVectorView_HSTRING_get_Size(Patterns, &Count);
            ok(Count >= 1, "got %u\n", Count);
            Text = NULL;
            IVectorView_HSTRING_GetAt(Patterns, 0, &Text);
            ok_hstring(Text, Templates[i].Pattern);
            IVectorView_HSTRING_Release(Patterns);
            hr = IDateTimeFormatter_Format(Formatter, Time, &Text);
            ok(hr == S_OK, "got 0x%08lx\n", hr);
            ok_hstring(Text, Templates[i].Text);
            IDateTimeFormatter_Release(Formatter);
        }
        winetest_pop_context();
    }
}

static void CheckInvalid(IDateTimeFormatterFactory *Factory)
{
    static const WCHAR *const Templates[] =
    {
        L"minute", L"second", L"", L"bogus", L"{bogus}", L"{day}", L"{month}", L"{day.integer", L"day}",
    };
    IDateTimeFormatter *Formatter;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Templates); i++)
    {
        hr = CreateFormatter(Factory, Templates[i], L"en-US", L"24HourClock", &Formatter);
        ok(hr == E_INVALIDARG, "%ls: got 0x%08lx\n", Templates[i], hr);
        if (Formatter)
            IDateTimeFormatter_Release(Formatter);
    }
}

static void CheckPatternsLifetime(IDateTimeFormatterFactory *Factory)
{
    static const WCHAR Pattern[] = L"text {day.integer} more";
    const DateTime Time = { 133536855091234567LL };
    WCHAR Filler[ARRAYSIZE(Pattern)];
    IVectorView_HSTRING *Patterns;
    IDateTimeFormatter *Formatter;
    HSTRING Strings[64], Text;
    HRESULT hr;
    UINT i, j;

    hr = CreateFormatter(Factory, Pattern, L"en-US", L"24HourClock", &Formatter);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(Filler) - 1; i++)
        Filler[i] = L'x';
    Filler[i] = UNICODE_NULL;

    for (i = 0; i < 2; i++)
    {
        hr = IDateTimeFormatter_get_Patterns(Formatter, &Patterns);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        IVectorView_HSTRING_Release(Patterns);
        for (j = 0; j < ARRAYSIZE(Strings); j++)
            Strings[j] = CreateHString(Filler);

        Text = NULL;
        hr = IDateTimeFormatter_Format(Formatter, Time, &Text);
        ok(hr == S_OK, "got 0x%08lx\n", hr);
        ok_hstring(Text, L"text 29 more");
        WindowsDeleteString(Text);
        for (j = 0; j < ARRAYSIZE(Strings); j++)
            WindowsDeleteString(Strings[j]);
    }
    IDateTimeFormatter_Release(Formatter);
}

START_TEST(DateTimeFormatting)
{
    IDateTimeFormatterFactory *Factory;
    HRESULT hr;

    RoInitialize(RO_INIT_SINGLETHREADED);
    hr = GetFactory(L"Windows.Globalization.DateTimeFormatting.DateTimeFormatter", &IID_IDateTimeFormatterFactory, (void **)&Factory);
    ok(hr == S_OK, "got 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckTemplates(Factory);
        CheckInvalid(Factory);
        CheckPatternsLifetime(Factory);
        IDateTimeFormatterFactory_Release(Factory);
    }
    RoUninitialize();
}
