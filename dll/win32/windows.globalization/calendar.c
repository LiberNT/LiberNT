/*
 * PROJECT:     LiberNT Windows.Globalization
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Calendar class with its calendar systems and time zones
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "globalization.h"
#include "time_zone_names.h"

WINE_DEFAULT_DEBUG_CHANNEL(locale);

#define TICKS_PER_SECOND 10000000LL
#define TICKS_PER_MINUTE (60 * TICKS_PER_SECOND)
#define TICKS_PER_HOUR   (60 * TICKS_PER_MINUTE)
#define TICKS_PER_DAY    (24 * TICKS_PER_HOUR)

#define DAY_FIRST      (-584388)  /* 0001-01-01, counted from 1601-01-01 */
#define DAY_LAST       3067670    /* 9999-12-31 */
#define CAL_ID_JULIAN  13
#define LUNAR_FIRST    1901
#define LUNAR_ERA_BASE 1864

/* Until 1940 the Thai year started in April, and from 1941 on it starts in January. */
#define THAI_FIRST     543
#define THAI_REFORM    2483
#define MAX_ADJUSTMENT 200000

enum calendar_kind
{
    KIND_GREGORIAN,
    KIND_JULIAN,
    KIND_THAI,
    KIND_HEBREW,
    KIND_HIJRI,
    KIND_UMALQURA,
    KIND_PERSIAN,
    KIND_LUNAR,
};

struct calendar_system
{
    const WCHAR *name;
    enum calendar_kind kind;
    CALID id;
    INT32 year_offset;
    INT32 first_day;
    INT32 last_day;
    const WCHAR *native;
};

struct calendar_era
{
    INT32 first_day;
    INT32 first_year;
};

/* Years count from a fixed epoch here, whatever the era: the Gregorian year for the calendars that follow it. */
struct calendar_date
{
    INT32 days;
    INT32 era;
    INT32 year;
    INT32 month;
    INT32 day;
};

struct time_zone
{
    BOOL fixed;
    INT32 fixed_minutes;
    INT32 cached_year;
    BOOL cached;
    TIME_ZONE_INFORMATION cache;
    DYNAMIC_TIME_ZONE_INFORMATION key;
    WCHAR name[64];
};

struct calendar
{
    ICalendar ICalendar_iface;
    ITimeZoneOnCalendar ITimeZoneOnCalendar_iface;
    LONG ref;
    struct language_list *languages;
    const struct numeral_system *numerals;
    const struct calendar_system *system;
    BOOL twelve_hours;
    struct time_zone zone;
    INT64 ticks;
    INT32 extra_nanoseconds;
};

/* TODO: the Thai years before 1941, which started in April */
static const struct calendar_system calendar_systems[] =
{
    { L"GregorianCalendar",    KIND_GREGORIAN, CAL_GREGORIAN, 0,     DAY_FIRST, DAY_LAST, NULL },
    { L"JapaneseCalendar",     KIND_GREGORIAN, CAL_JAPAN,     0,     97519,     DAY_LAST, L"ja-JP" },
    { L"TaiwanCalendar",       KIND_GREGORIAN, CAL_TAIWAN,    -1911, 113589,    DAY_LAST, NULL },
    { L"KoreanCalendar",       KIND_GREGORIAN, CAL_KOREA,     2333,  DAY_FIRST, DAY_LAST, NULL },
    { L"ThaiCalendar",         KIND_THAI,      CAL_THAI,      0,     DAY_FIRST, DAY_LAST, NULL },
    { L"JulianCalendar",       KIND_JULIAN,    CAL_ID_JULIAN, 0,     DAY_FIRST, DAY_LAST, NULL },
    { L"HebrewCalendar",       KIND_HEBREW,    CAL_HEBREW,    0,     -6575,     233295,   L"he-IL" },
    { L"HijriCalendar",        KIND_HIJRI,     CAL_HIJRI,     0,     -357375,   DAY_LAST, L"ar-SA" },
    { L"UmAlQuraCalendar",     KIND_UMALQURA,  CAL_UMALQURA,  0,     109326,    174175,   L"ar-SA" },
    { L"PersianCalendar",      KIND_PERSIAN,   CAL_PERSIAN,   0,     -357493,   DAY_LAST, L"fa-IR" },
    { L"ChineseLunarCalendar", KIND_LUNAR,     0,             0,     109621,    182648,   NULL },
};

static const struct calendar_era japanese_eras[] =
{
    { 97519,  1868 },
    { 113800, 1912 },
    { 119061, 1926 },
    { 141721, 1989 },
    { 152791, 2019 },
};

static const WCHAR *const japanese_era_names[] =
{
    L"\x660e\x6cbb", L"\x5927\x6b63", L"\x662d\x548c", L"\x5e73\x6210", L"\x4ee4\x548c"
};

/* Bits 0 to 12: the months of 30 days. Bits 16 to 19: the position of the leap month, or 0. */
static const UINT32 lunar_years[] =
{
    0x00752, 0x00ea5, 0x6164a, 0x0064b, 0x00a9b, 0x51556, 0x0056a, 0x00b59,
    0x31752, 0x00752, 0x71b25, 0x00b25, 0x00a4b, 0x614ab, 0x002ad, 0x0056b,
    0x30b69, 0x00da9, 0x81d92, 0x00e92, 0x00d25, 0x61a4d, 0x00a56, 0x002b6,
    0x515b5, 0x006d4, 0x00ea9, 0x31e92, 0x00e92, 0x70d26, 0x0052b, 0x00a57,
    0x612b6, 0x00b5a, 0x006d4, 0x40ec9, 0x00749, 0x81693, 0x00a93, 0x0052b,
    0x70a5b, 0x00aad, 0x0056a, 0x51b55, 0x00ba4, 0x00b49, 0x31a93, 0x00a95,
    0x8152d, 0x00536, 0x00aad, 0x615aa, 0x005b2, 0x00da5, 0x41d4a, 0x00d4a,
    0x90a95, 0x00a97, 0x00556, 0x70ab5, 0x00ad5, 0x006d2, 0x50ea5, 0x00ea5,
    0x0064a, 0x40c97, 0x00a9b, 0x8155a, 0x0056a, 0x00b69, 0x61752, 0x00b52,
    0x00b25, 0x5164b, 0x00a4b, 0x914ab, 0x002ad, 0x0056d, 0x70b69, 0x00da9,
    0x00d92, 0x51d25, 0x00d25, 0xb1a4d, 0x00a56, 0x002b6, 0x705b5, 0x006d5,
    0x00ea9, 0x61e92, 0x00e92, 0x00d26, 0x40a56, 0x00a57, 0x914d6, 0x0035a,
    0x006d5, 0x616c9, 0x00749, 0x00693, 0x5152b, 0x0052b, 0x00a5b, 0x3155a,
    0x0056a, 0x81b55, 0x00ba4, 0x00b49, 0x61a93, 0x00a95, 0x0052d, 0x50aad,
    0x00ab5, 0xa15aa, 0x005d2, 0x00da5, 0x71d4a, 0x00d4a, 0x00c95, 0x5152e,
    0x00556, 0x00ab5, 0x315b2, 0x006d2, 0x70ea5, 0x00725, 0x0064b, 0x60c97,
    0x00cab, 0x0055a, 0x40ad6, 0x00b69, 0xc1752, 0x00b52, 0x00b25, 0x71a4b,
    0x00a4b, 0x004ab, 0x6055b, 0x005ad, 0x00b6a, 0x31b52, 0x00d92, 0x81d25,
    0x00d25, 0x00a55, 0x614ad, 0x004b6, 0x005b5, 0x40daa, 0x00ec9, 0x91e92,
    0x00e92, 0x00d26, 0x70a56, 0x00a57, 0x004d6, 0x506d5, 0x00755, 0x00749,
    0x40e93, 0x00693, 0x8152b, 0x0052b, 0x00a5b, 0x6155a, 0x0056a, 0x00b65,
    0x5174a, 0x00b4a, 0x91a95, 0x00a95, 0x0052d, 0x70aad, 0x00ab5, 0x005aa,
    0x50ba5, 0x00da5, 0x00d4a, 0x41c95, 0x00c96, 0x8194e, 0x00556, 0x00ab5,
    0x615b2, 0x006d2, 0x00ea5, 0x50e4a, 0x0064b, 0x90c97, 0x004ab, 0x0055b,
    0x70ad6, 0x00b6a, 0x00752, 0x51725, 0x00b25, 0x00a8b, 0x3149b, 0x004ab,
};

/* Bits 0 to 11: the months of 30 days, from 1318 on. */
static const UINT16 umalqura_years[] =
{
    0x2ea, 0x6e9, 0xed2, 0xea4, 0xd4a, 0xa96, 0x536, 0xab5, 0xdaa, 0xba4, 0xb49, 0xa93,
    0x52b, 0xa57, 0x4b6, 0xab5, 0x5aa, 0xd55, 0xd2a, 0xa56, 0x4ae, 0x95d, 0x2ec, 0x6d5,
    0x6aa, 0x555, 0x4ab, 0x95b, 0x2ba, 0x575, 0xbb2, 0x764, 0x749, 0x655, 0x2ab, 0x55b,
    0xada, 0x6d4, 0xec9, 0xd92, 0xd25, 0xa4d, 0x2ad, 0x56d, 0xb6a, 0xb52, 0xaa5, 0xa4b,
    0x497, 0x937, 0x2b6, 0x575, 0xd6a, 0xd52, 0xa96, 0x92d, 0x25d, 0x4dd, 0xada, 0x5d4,
    0xda9, 0xd52, 0xaaa, 0x4d6, 0x9b6, 0x374, 0x769, 0x752, 0x6a5, 0x54b, 0xaab, 0x55a,
    0xad5, 0xdd2, 0xda4, 0xd49, 0xa95, 0x52d, 0xa5d, 0x55a, 0xad5, 0x6aa, 0x695, 0x52b,
    0xa57, 0x4ae, 0x976, 0x56c, 0xb55, 0xaaa, 0xa55, 0x4ad, 0x95d, 0x2da, 0x5d9, 0xdb2,
    0xba4, 0xb4a, 0xa55, 0x2b5, 0x575, 0xb6a, 0xbd2, 0xbc4, 0xb89, 0xa95, 0x52d, 0x5ad,
    0xb6a, 0x6d4, 0xdc9, 0xd92, 0xaa6, 0x956, 0x2ae, 0x56d, 0x36a, 0xb55, 0xaaa, 0x94d,
    0x49d, 0x95d, 0x2ba, 0x5b5, 0x5aa, 0xd55, 0xa9a, 0x92e, 0x26e, 0x55d, 0xada, 0x6d4,
    0x6a5, 0x54b, 0xa97, 0x54e, 0xaae, 0x5ac, 0xba9, 0xd92, 0xb25, 0x64b, 0xcab, 0x55a,
    0xb55, 0x6d2, 0xea5, 0xe4a, 0xa95, 0x52d, 0xaad, 0x36c, 0x759, 0x6d2, 0x695, 0x52d,
    0xa5b, 0x4ba, 0x9ba, 0x3b4, 0xb69, 0xb52, 0xaa6, 0x4b6, 0x96d, 0x2ec, 0x6d9, 0xeb2,
    0xd54, 0xd2a, 0xa56, 0x4ae, 0x96d, 0xd6a, 0xb54, 0xb29, 0xa93, 0x52b, 0xa57, 0x536,
    0xab5, 0x6aa, 0xe93,
};

/* The leap years that come five years after the one before, and not four. */
static const UINT16 persian_late_leaps[] =
{
    5, 38, 71, 104, 137, 166, 199, 232, 265, 298, 327, 364, 397, 426, 459, 492,
    525, 558, 591, 624, 657, 686, 719, 752, 785, 818, 851, 884, 917, 950, 983, 1016,
    1049, 1082, 1111, 1144, 1181, 1210, 1243, 1276, 1309, 1342, 1375, 1408, 1441, 1474, 1503, 1536,
    1573, 1602, 1635, 1668, 1701, 1734, 1767, 1800, 1833, 1866, 1899, 1932, 1965, 1998, 2027, 2060,
    2093, 2130, 2159, 2192, 2225, 2258, 2291, 2324, 2357, 2390, 2423, 2456, 2489, 2522, 2555, 2584,
    2617, 2654, 2687, 2716, 2749, 2782, 2819, 2848, 2881, 2914, 2947, 2980, 3013, 3046, 3079, 3112,
    3141, 3178, 3211, 3244, 3273, 3306, 3339, 3372, 3405, 3438, 3471, 3504, 3537, 3570, 3603, 3636,
    3665, 3698, 3731, 3764, 3797, 3830, 3863, 3896, 3925, 3958, 3991, 4024, 4057, 4090, 4123, 4156,
    4185, 4218, 4251, 4284, 4317, 4350, 4383, 4416, 4445, 4478, 4511, 4544, 4577, 4610, 4643, 4672,
    4705, 4738, 4771, 4800, 4833, 4866, 4899, 4932, 4965, 4998, 5027, 5060, 5093, 5126, 5155, 5188,
    5221, 5254, 5283, 5316, 5349, 5382, 5411, 5444, 5477, 5506, 5539, 5572, 5601, 5634, 5667, 5700,
    5729, 5762, 5795, 5824, 5857, 5890, 5919, 5952, 5985, 6014, 6047, 6076, 6109, 6138, 6171, 6204,
    6233, 6266, 6299, 6328, 6361, 6394, 6423, 6452, 6485, 6518, 6547, 6580, 6613, 6642, 6671, 6704,
    6733, 6766, 6799, 6828, 6861, 6890, 6919, 6952, 6985, 7014, 7043, 7076, 7105, 7138, 7167, 7196,
    7229, 7258, 7291, 7320, 7349, 7382, 7411, 7444, 7473, 7502, 7531, 7564, 7593, 7626, 7655, 7684,
    7717, 7746, 7775, 7808, 7837, 7866, 7899, 7928, 7957, 7986, 8015, 8048, 8077, 8106, 8139, 8168,
    8197, 8226, 8255, 8288, 8317, 8346, 8375, 8408, 8437, 8466, 8495, 8524, 8553, 8586, 8615, 8644,
    8673, 8702, 8731, 8760, 8789, 8818, 8851, 8880, 8909, 8938, 8967, 8996, 9025, 9054, 9083, 9112,
    9141, 9170, 9199, 9228, 9257, 9286, 9315, 9344, 9373,
};

static INT64 floor_div(INT64 value, INT64 divisor)
{
    INT64 quotient = value / divisor;

    assert(divisor > 0);
    return value % divisor < 0 ? quotient - 1 : quotient;
}

static BOOL is_gregorian_leap(INT32 year)
{
    return !(year % 4) && (year % 100 || !(year % 400));
}

static BOOL is_hebrew_leap(INT32 year)
{
    return (7 * year + 1) % 19 < 7;
}

/* Day of the first new year candidate, after the rule that keeps it off Sunday, Wednesday and Friday. */
static INT32 hebrew_molad_day(INT32 year)
{
    INT32 months = (235 * year - 234) / 19, day = months * 29 + (INT32)((12084 + 13753LL * months) / 25920);

    return 3 * (day + 1) % 7 < 3 ? day + 1 : day;
}

static INT32 hebrew_year_start(INT32 year)
{
    INT32 before = hebrew_molad_day(year - 1), day = hebrew_molad_day(year), after = hebrew_molad_day(year + 1);

    if (after - day == 356) day += 2;
    else if (day - before == 382) day++;
    return day - 1957816;
}

static INT32 persian_year_start(INT32 year)
{
    INT32 leaps = 0, before = year - 1, last;
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(persian_late_leaps) && persian_late_leaps[i] <= before; i++)
    {
        last = i + 1 < ARRAYSIZE(persian_late_leaps) ? persian_late_leaps[i + 1] - 5 : before;
        leaps += (min(before, last) - persian_late_leaps[i]) / 4 + 1;
    }
    return before * 365 + leaps - 357493;
}

static void year_range_of(const struct calendar_system *system, INT32 *first, INT32 *last)
{
    switch (system->kind)
    {
    case KIND_HEBREW: *first = 5343; *last = 5999; break;
    case KIND_HIJRI: *first = 1; *last = 9666; break;
    case KIND_UMALQURA: *first = 1318; *last = 1318 + ARRAYSIZE(umalqura_years) - 1; break;
    case KIND_PERSIAN: *first = 1; *last = 9378; break;
    case KIND_THAI: *first = THAI_FIRST; *last = THAI_FIRST + 9999; break;
    case KIND_LUNAR: *first = LUNAR_FIRST; *last = LUNAR_FIRST + ARRAYSIZE(lunar_years) - 1; break;
    default: *first = 1; *last = 9999; break;
    }
}

static BOOL is_leap(const struct calendar_system *system, INT32 year)
{
    switch (system->kind)
    {
    case KIND_JULIAN: return !(year % 4);
    case KIND_HEBREW: return is_hebrew_leap(year);
    case KIND_HIJRI: return (11 * year + 14) % 30 < 11;
    case KIND_PERSIAN: return persian_year_start(year + 1) - persian_year_start(year) == 366;
    case KIND_LUNAR: return lunar_years[year - LUNAR_FIRST] >> 16 != 0;
    default: return is_gregorian_leap(year);
    }
}

static INT32 thai_first_month(INT32 year)
{
    return year > THAI_FIRST && year <= THAI_REFORM ? 4 : 1;
}

/* The months of a year count from 1 in its own order, the number is the one that people use. */
static INT32 month_number(const struct calendar_system *system, INT32 year, INT32 month)
{
    return system->kind == KIND_THAI ? (thai_first_month(year) + month - 2) % 12 + 1 : month;
}

static INT32 month_from_number(const struct calendar_system *system, INT32 year, INT32 number)
{
    return system->kind == KIND_THAI ? (number - thai_first_month(year) + 12) % 12 + 1 : number;
}

static INT32 months_in_year(const struct calendar_system *system, INT32 year)
{
    if (system->kind == KIND_THAI) return year == THAI_FIRST ? 3 : year == THAI_REFORM ? 9 : 12;
    return (system->kind == KIND_HEBREW || system->kind == KIND_LUNAR) && is_leap(system, year) ? 13 : 12;
}

static INT32 solar_month_length(INT32 month, BOOL leap)
{
    static const UINT8 lengths[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

    assert(month >= 1 && month <= 12);
    return lengths[month - 1] + (month == 2 && leap);
}

static INT32 hebrew_month_length(INT32 year, INT32 month)
{
    INT32 days = hebrew_year_start(year + 1) - hebrew_year_start(year);

    if (month == 2) return days % 10 == 5 ? 30 : 29;
    if (month == 3) return days % 10 == 3 ? 29 : 30;
    if (is_hebrew_leap(year) && month >= 6) return month & 1 ? 29 : 30;
    return month & 1 ? 30 : 29;
}

static INT32 month_length(const struct calendar_system *system, INT32 year, INT32 month)
{
    INT32 number, solar_year;

    assert(month >= 1 && month <= months_in_year(system, year));
    switch (system->kind)
    {
    case KIND_HEBREW: return hebrew_month_length(year, month);
    case KIND_HIJRI: return month & 1 || (month == 12 && is_leap(system, year)) ? 30 : 29;
    case KIND_UMALQURA: return umalqura_years[year - 1318] >> (month - 1) & 1 ? 30 : 29;
    case KIND_PERSIAN: return month <= 6 ? 31 : month < 12 || is_leap(system, year) ? 30 : 29;
    case KIND_THAI:
        number = month_number(system, year, month);
        solar_year = year == THAI_FIRST ? 1 : year - THAI_FIRST + (number < thai_first_month(year));
        return solar_month_length(number, is_gregorian_leap(solar_year));
    case KIND_LUNAR: return lunar_years[year - LUNAR_FIRST] >> (month - 1) & 1 ? 30 : 29;
    default: return solar_month_length(month, is_leap(system, year));
    }
}

static INT32 gregorian_year_start(INT32 year)
{
    INT32 before = year - 1;

    assert(year >= 1);
    return before * 365 + before / 4 - before / 100 + before / 400 + DAY_FIRST;
}

static INT32 year_start(const struct calendar_system *system, INT32 year)
{
    INT32 days = system->first_day, before = year - 1, i, month;

    switch (system->kind)
    {
    case KIND_JULIAN: return before * 365 + before / 4 + DAY_FIRST - 2;
    case KIND_HEBREW: return hebrew_year_start(year);
    case KIND_HIJRI: return 354 * before + (11 * before + 14) / 30 + system->first_day;
    case KIND_PERSIAN: return persian_year_start(year);
    case KIND_THAI:
        if (year == THAI_FIRST) return DAY_FIRST;
        return gregorian_year_start(year - THAI_FIRST) +
               (thai_first_month(year) == 4 ? 90 + is_gregorian_leap(year - THAI_FIRST) : 0);
    case KIND_UMALQURA:
    case KIND_LUNAR:
        for (i = system->kind == KIND_LUNAR ? LUNAR_FIRST : 1318; i < year; i++)
            for (month = 1; month <= months_in_year(system, i); month++) days += month_length(system, i, month);
        return days;
    default: return gregorian_year_start(year);
    }
}

static INT32 date_to_days(const struct calendar_system *system, INT32 year, INT32 month, INT32 day)
{
    INT32 days = year_start(system, year) + day - 1, i;

    assert(day >= 1 && day <= month_length(system, year, month));
    for (i = 1; i < month; i++) days += month_length(system, year, i);
    return days;
}

static INT32 year_of_day(const struct calendar_system *system, INT32 days, INT32 *start)
{
    INT32 first, last, middle;

    year_range_of(system, &first, &last);
    while (first < last)
    {
        middle = (first + last + 1) / 2;
        if (year_start(system, middle) <= days) first = middle;
        else last = middle - 1;
    }
    *start = year_start(system, first);
    return first;
}

static INT32 gregorian_year_of_day(INT32 days)
{
    INT32 start;

    return year_of_day(&calendar_systems[0], min(max(days, DAY_FIRST), DAY_LAST), &start);
}

static INT32 era_of(const struct calendar_system *system, INT32 days, INT32 year)
{
    INT32 era = 1;

    if (system->kind == KIND_LUNAR) return 77 + (year - LUNAR_ERA_BASE) / 60;
    if (system->id != CAL_JAPAN) return 1;
    while (era < (INT32)ARRAYSIZE(japanese_eras) && days >= japanese_eras[era].first_day) era++;
    return era;
}

static void date_from_days(const struct calendar_system *system, INT32 days, struct calendar_date *date)
{
    INT32 start;

    assert(days >= system->first_day && days <= system->last_day);
    date->days = days;
    date->year = year_of_day(system, days, &start);
    date->month = 1;
    date->day = days - start + 1;
    while (date->day > month_length(system, date->year, date->month))
        date->day -= month_length(system, date->year, date->month++);
    date->era = era_of(system, days, date->year);
}

static INT32 first_era(const struct calendar_system *system)
{
    return system->kind == KIND_LUNAR ? 77 : 1;
}

static INT32 last_era(const struct calendar_system *system)
{
    if (system->kind == KIND_LUNAR) return 80;
    return system->id == CAL_JAPAN ? ARRAYSIZE(japanese_eras) : 1;
}

static INT32 year_in_era(const struct calendar_system *system, INT32 era, INT32 year)
{
    if (system->kind == KIND_LUNAR) return (year - LUNAR_ERA_BASE) % 60 + 1;
    if (system->id == CAL_JAPAN) return year - japanese_eras[era - 1].first_year + 1;
    return year + system->year_offset;
}

static INT32 year_from_era(const struct calendar_system *system, INT32 era, INT32 year)
{
    if (system->kind == KIND_LUNAR) return (era - 77) * 60 + LUNAR_ERA_BASE + year - 1;
    if (system->id == CAL_JAPAN) return year + japanese_eras[era - 1].first_year - 1;
    return year - system->year_offset;
}

/* The first and last dates of an era. */
static void era_range(const struct calendar_system *system, INT32 era, struct calendar_date *first, struct calendar_date *last)
{
    INT32 low = system->first_day, high = system->last_day;

    assert(era >= first_era(system) && era <= last_era(system));
    if (system->id == CAL_JAPAN)
    {
        low = japanese_eras[era - 1].first_day;
        if (era < (INT32)ARRAYSIZE(japanese_eras)) high = japanese_eras[era].first_day - 1;
    }
    else if (system->kind == KIND_LUNAR)
    {
        if (era > first_era(system)) low = year_start(system, year_from_era(system, era, 1));
        if (era < last_era(system)) high = year_start(system, year_from_era(system, era + 1, 1)) - 1;
    }
    date_from_days(system, low, first);
    date_from_days(system, high, last);
}

static void month_range(const struct calendar_system *system, const struct calendar_date *date, INT32 *first, INT32 *last)
{
    struct calendar_date low, high;

    era_range(system, date->era, &low, &high);
    *first = low.year == date->year ? low.month : 1;
    *last = high.year == date->year ? high.month : months_in_year(system, date->year);
}

static void day_range(const struct calendar_system *system, const struct calendar_date *date, INT32 *first, INT32 *last)
{
    struct calendar_date low, high;

    era_range(system, date->era, &low, &high);
    *first = low.year == date->year && low.month == date->month ? low.day : 1;
    *last = high.year == date->year && high.month == date->month ? high.day : month_length(system, date->year, date->month);
}

static INT64 transition_ticks(const SYSTEMTIME *rule, INT32 year)
{
    INT32 days, weekday, length, day;

    assert(rule->wMonth >= 1 && rule->wMonth <= 12);
    length = solar_month_length(rule->wMonth, is_gregorian_leap(year));
    days = gregorian_year_start(year);
    for (day = 1; day < rule->wMonth; day++) days += solar_month_length(day, is_gregorian_leap(year));
    if (rule->wYear) day = rule->wDay;
    else
    {
        weekday = (INT32)((days + 1 - floor_div(days + 1, 7) * 7));
        day = 1 + (rule->wDayOfWeek - weekday + 7) % 7 + (rule->wDay - 1) * 7;
        while (day > length) day -= 7;
    }
    return (INT64)(days + day - 1) * TICKS_PER_DAY + rule->wHour * TICKS_PER_HOUR + rule->wMinute * TICKS_PER_MINUTE +
           rule->wSecond * TICKS_PER_SECOND + rule->wMilliseconds * 10000LL;
}

static const TIME_ZONE_INFORMATION *zone_rules(struct time_zone *zone, INT32 year)
{
    if (zone->cached && zone->cached_year == year) return &zone->cache;
    if (!GetTimeZoneInformationForYear((USHORT)year, &zone->key, &zone->cache)) return NULL;
    zone->cached = TRUE;
    zone->cached_year = year;
    return &zone->cache;
}

/* The distance from UTC to local time at a UTC moment. */
static INT64 zone_offset(struct time_zone *zone, INT64 ticks, BOOL *daylight)
{
    const TIME_ZONE_INFORMATION *rules;
    INT64 standard, start, end;
    BOOL summer;
    INT32 year;

    *daylight = FALSE;
    if (zone->fixed) return zone->fixed_minutes * TICKS_PER_MINUTE;

    year = gregorian_year_of_day((INT32)floor_div(ticks, TICKS_PER_DAY));
    if (!(rules = zone_rules(zone, year))) return 0;
    standard = -(INT64)(rules->Bias + rules->StandardBias) * TICKS_PER_MINUTE;

    year = gregorian_year_of_day((INT32)floor_div(ticks + standard, TICKS_PER_DAY));
    if (!(rules = zone_rules(zone, year))) return standard;
    standard = -(INT64)(rules->Bias + rules->StandardBias) * TICKS_PER_MINUTE;
    if (!rules->StandardDate.wMonth || !rules->DaylightDate.wMonth) return standard;

    start = transition_ticks(&rules->DaylightDate, year) - standard;
    end = transition_ticks(&rules->StandardDate, year) + (INT64)(rules->Bias + rules->DaylightBias) * TICKS_PER_MINUTE;
    summer = start < end ? ticks >= start && ticks < end : ticks >= start || ticks < end;
    if (!summer) return standard;
    *daylight = TRUE;
    return -(INT64)(rules->Bias + rules->DaylightBias) * TICKS_PER_MINUTE;
}

/* Local to UTC. A time that happens twice takes the wanted offset, or the first of the two moments. */
static BOOL local_to_utc(struct time_zone *zone, INT64 local, const INT64 *wanted, INT64 *ticks)
{
    INT64 before, after;
    BOOL daylight, before_valid, after_valid;

    before = zone_offset(zone, local - TICKS_PER_DAY, &daylight);
    after = zone_offset(zone, local + TICKS_PER_DAY, &daylight);
    before_valid = zone_offset(zone, local - before, &daylight) == before;
    after_valid = zone_offset(zone, local - after, &daylight) == after;

    *ticks = local - before;
    if (before_valid && !(after_valid && wanted && *wanted == after)) return TRUE;
    if (after_valid) *ticks = local - after;
    return after_valid;
}

static BOOL ascii_equals(const char *ascii, SIZE_T length, const WCHAR *wide)
{
    SIZE_T i;

    for (i = 0; i < length; i++)
        if (!wide[i] || wide[i] > 0x7f || (ascii[i] | 0x20) != (wide[i] | 0x20)) return FALSE;
    return !wide[length];
}

static void ascii_copy(const char *ascii, SIZE_T length, WCHAR *out, SIZE_T size)
{
    SIZE_T i;

    assert(length < size);
    for (i = 0; i < length; i++) out[i] = ascii[i];
    out[i] = 0;
}

static BOOL zone_find_names(struct time_zone *zone, const WCHAR *name)
{
    const char *names, *end;
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(time_zone_names); i++)
    {
        for (names = time_zone_names[i].names; *names; names = *end ? end + 1 : end)
        {
            if (!(end = strchr(names, ' '))) end = names + strlen(names);
            if (!ascii_equals(names, end - names, name)) continue;
            ascii_copy(names, end - names, zone->name, ARRAYSIZE(zone->name));
            wcscpy(zone->key.TimeZoneKeyName, time_zone_keys[time_zone_names[i].key]);
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL zone_parse_fixed(struct time_zone *zone, const WCHAR *name)
{
    INT32 hours;
    BOOL west;

    if (!_wcsicmp(name, L"UTC") || !_wcsicmp(name, L"Etc/UTC")) wcscpy(zone->name, L"Etc/UTC");
    else if (!_wcsicmp(name, L"GMT") || !_wcsicmp(name, L"Etc/GMT")) wcscpy(zone->name, L"Etc/GMT");
    else if (!_wcsnicmp(name, L"Etc/GMT", 7) && (name[7] == '+' || name[7] == '-') && name[8] >= '1' && name[8] <= '9')
    {
        west = name[7] == '+';
        hours = name[8] - '0';
        if (name[9] >= '0' && name[9] <= '9' && !name[10]) hours = hours * 10 + name[9] - '0';
        else if (name[9]) return FALSE;
        if (hours > (west ? 12 : 14)) return FALSE;
        swprintf(zone->name, ARRAYSIZE(zone->name), L"Etc/GMT%c%d", west ? '+' : '-', hours);
        zone->fixed_minutes = west ? -hours * 60 : hours * 60;
    }
    else return FALSE;
    zone->fixed = TRUE;
    return TRUE;
}

static BOOL zone_set(struct time_zone *zone, const WCHAR *name)
{
    struct time_zone found = {0};
    WCHAR canonical[64];
    UINT32 i;

    if (!zone_parse_fixed(&found, name))
    {
        for (i = 0; i < ARRAYSIZE(time_zone_aliases); i++)
        {
            if (!ascii_equals(time_zone_aliases[i].alias, strlen(time_zone_aliases[i].alias), name)) continue;
            ascii_copy(time_zone_aliases[i].name, strlen(time_zone_aliases[i].name), canonical, ARRAYSIZE(canonical));
            name = canonical;
            break;
        }
        if (!zone_find_names(&found, name) || !zone_rules(&found, 2000)) return FALSE;
    }
    *zone = found;
    return TRUE;
}

static void zone_set_default(struct time_zone *zone)
{
    const char *names, *end, *world = NULL, *local = NULL;
    DYNAMIC_TIME_ZONE_INFORMATION current;
    WCHAR territory[8], name[64];
    UINT32 i;

    if (GetDynamicTimeZoneInformation(&current) == TIME_ZONE_ID_INVALID) current.TimeZoneKeyName[0] = 0;
    if (!GetUserDefaultGeoName(territory, ARRAYSIZE(territory))) territory[0] = 0;

    for (i = 0; i < ARRAYSIZE(time_zone_names); i++)
    {
        if (_wcsicmp(time_zone_keys[time_zone_names[i].key], current.TimeZoneKeyName)) continue;
        if (!strcmp(time_zone_names[i].territory, "001")) world = time_zone_names[i].names;
        if (ascii_equals(time_zone_names[i].territory, strlen(time_zone_names[i].territory), territory))
            local = time_zone_names[i].names;
    }
    if ((names = local ? local : world))
    {
        if (!(end = strchr(names, ' '))) end = names + strlen(names);
        ascii_copy(names, end - names, name, ARRAYSIZE(name));
        if (zone_set(zone, name)) return;
    }
    if (!zone_set(zone, L"UTC")) assert(0);
}

static const struct calendar_system *find_system(const WCHAR *name)
{
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(calendar_systems); i++)
        if (!wcscmp(calendar_systems[i].name, name)) return &calendar_systems[i];
    return NULL;
}

static BOOL clock_is_valid(const WCHAR *clock)
{
    return !wcscmp(clock, L"12HourClock") || !wcscmp(clock, L"24HourClock");
}

HRESULT calendar_default_system(const WCHAR *locale, const WCHAR **system)
{
    DWORD type;
    UINT32 i;

    *system = CALENDAR_SYSTEM_GREGORIAN;
    if (!GetLocaleInfoEx(locale, LOCALE_ICALENDARTYPE | LOCALE_RETURN_NUMBER, (WCHAR *)&type, sizeof(type) / sizeof(WCHAR)))
        return S_OK;
    for (i = 0; i < ARRAYSIZE(calendar_systems); i++)
        if (calendar_systems[i].id == type) *system = calendar_systems[i].name;
    return S_OK;
}

const WCHAR *calendar_default_clock(const WCHAR *locale)
{
    DWORD type;

    if (!GetLocaleInfoEx(locale, LOCALE_ITIME | LOCALE_RETURN_NUMBER, (WCHAR *)&type, sizeof(type) / sizeof(WCHAR)))
        type = 0;
    return type ? L"24HourClock" : L"12HourClock";
}

/* Calendars with their own months take their names from the language they belong to. */
BOOL calendar_get_names(const WCHAR *name, const WCHAR *locale, WCHAR names_locale[LOCALE_NAME_MAX_LENGTH], CALID *id)
{
    const struct calendar_system *system = find_system(name);

    if (!system) return FALSE;
    *id = system->id;
    wcscpy(names_locale, system->native && wcsncmp(system->native, locale, 2) ? system->native : locale);
    return system->kind != KIND_LUNAR;
}

static inline struct calendar *impl_from_ICalendar(ICalendar *iface)
{
    return CONTAINING_RECORD(iface, struct calendar, ICalendar_iface);
}

static INT64 local_ticks(struct calendar *impl)
{
    BOOL daylight;

    return impl->ticks + zone_offset(&impl->zone, impl->ticks, &daylight);
}

static INT64 get_date(struct calendar *impl, struct calendar_date *date)
{
    INT64 local = local_ticks(impl), days = floor_div(local, TICKS_PER_DAY);

    date_from_days(impl->system, (INT32)min(max(days, impl->system->first_day), impl->system->last_day), date);
    return local - days * TICKS_PER_DAY;
}

static BOOL ticks_in_range(struct calendar *impl, INT64 ticks)
{
    BOOL daylight;
    INT64 local, days;

    if (ticks < (DAY_FIRST - 1) * TICKS_PER_DAY || ticks > (DAY_LAST + 2) * TICKS_PER_DAY) return FALSE;
    local = ticks + zone_offset(&impl->zone, ticks, &daylight);
    days = floor_div(local, TICKS_PER_DAY);
    return days >= impl->system->first_day && days <= impl->system->last_day;
}

static HRESULT set_ticks(struct calendar *impl, INT64 ticks)
{
    if (!ticks_in_range(impl, ticks)) return E_INVALIDARG;
    impl->ticks = ticks;
    return S_OK;
}

static HRESULT set_local(struct calendar *impl, INT64 local, BOOL exact)
{
    INT64 current = local_ticks(impl) - impl->ticks, ticks;

    if (!local_to_utc(&impl->zone, local, exact ? &current : NULL, &ticks) && exact) return E_INVALIDARG;
    return set_ticks(impl, ticks);
}

static HRESULT set_days(struct calendar *impl, INT32 days, INT64 time_of_day)
{
    return set_local(impl, days * TICKS_PER_DAY + time_of_day, FALSE);
}

static HRESULT add_ticks(struct calendar *impl, INT64 amount)
{
    return set_ticks(impl, impl->ticks + amount);
}

static HRESULT set_year_month(struct calendar *impl, INT32 year, INT32 month, INT32 day, INT64 time_of_day)
{
    day = min(day, month_length(impl->system, year, month));
    return set_days(impl, date_to_days(impl->system, year, month, day), time_of_day);
}

/* Moves to a year and month of an era and keeps the date inside both. */
/* The month with the same number in another year, or the nearest one when that year has none. */
static INT32 month_in_year(const struct calendar_system *system, const struct calendar_date *date, INT32 year)
{
    INT32 months = months_in_year(system, year), month;

    month = month_from_number(system, year, month_number(system, date->year, date->month));
    if (month <= months) return month;
    return system->kind == KIND_THAI && date->month <= months ? 1 : months;
}

static HRESULT set_era_date(struct calendar *impl, INT32 era, INT32 year, INT32 month, INT32 day, INT64 time_of_day)
{
    struct calendar_date date = {0}, first, last;
    INT32 low, high;

    era_range(impl->system, era, &first, &last);
    if (year < first.year || year > last.year) return E_INVALIDARG;
    assert(month >= 1);
    date.era = era;
    date.year = year;
    month_range(impl->system, &date, &low, &high);
    date.month = min(max(month, low), high);
    day_range(impl->system, &date, &low, &high);
    return set_year_month(impl, year, date.month, min(max(day, low), high), time_of_day);
}

static void calendar_names_locale(const struct calendar *impl, WCHAR locale[LOCALE_NAME_MAX_LENGTH])
{
    CALID id;

    calendar_get_names(impl->system->name, impl->languages->locale, locale, &id);
}

static HRESULT translate(const struct calendar *impl, struct string_buffer *plain, HSTRING *result)
{
    struct string_buffer out = {0};

    out.hr = plain->hr;
    if (SUCCEEDED(out.hr)) numeral_system_translate(impl->numerals, plain->text, plain->length, '.', &out);
    free(plain->text);
    return buffer_to_hstring(&out, result);
}

static void append_hebrew_number(struct string_buffer *out, UINT32 value)
{
    static const WCHAR units[] = { 0x05d0, 0x05d1, 0x05d2, 0x05d3, 0x05d4, 0x05d5, 0x05d6, 0x05d7, 0x05d8 };
    static const WCHAR tens[] = { 0x05d9, 0x05db, 0x05dc, 0x05de, 0x05e0, 0x05e1, 0x05e2, 0x05e4, 0x05e6 };
    static const WCHAR hundreds[] = { 0x05e7, 0x05e8, 0x05e9, 0x05ea };
    WCHAR letters[16];
    UINT32 count = 0;

    if (value >= 1000 && value < 10000)
    {
        buffer_append_char(out, units[value / 1000 - 1]);
        buffer_append_char(out, 0x05f3);
        value %= 1000;
    }
    if (!value || value >= 1000) return;
    for (; value >= 100; value -= min(value / 100, 4) * 100) letters[count++] = hundreds[min(value / 100, 4) - 1];
    if (value == 15 || value == 16)
    {
        letters[count++] = units[8];
        letters[count++] = units[value - 10];
    }
    else
    {
        if (value >= 10) letters[count++] = tens[value / 10 - 1];
        if (value % 10) letters[count++] = units[value % 10 - 1];
    }
    assert(count && count < ARRAYSIZE(letters));
    if (count == 1)
    {
        buffer_append_char(out, letters[0]);
        buffer_append_char(out, 0x05f3);
        return;
    }
    buffer_append(out, letters, count - 1);
    buffer_append_char(out, 0x05f4);
    buffer_append_char(out, letters[count - 1]);
}

static HRESULT number_string(const struct calendar *impl, UINT32 value, UINT32 min_digits, HSTRING *result)
{
    struct string_buffer plain = {0};

    if (impl->system->id == CAL_HEBREW && impl->numerals->zero == '0')
    {
        append_hebrew_number(&plain, value);
        return buffer_to_hstring(&plain, result);
    }
    buffer_append_number(&plain, value, min_digits);
    return translate(impl, &plain, result);
}

static HRESULT padded_string(const struct calendar *impl, UINT32 value, INT32 min_digits, HSTRING *result)
{
    *result = NULL;
    if (min_digits < 0) return E_INVALIDARG;
    return number_string(impl, value, min_digits, result);
}

/* Of the names a calendar has, the one whose length is nearest to the ideal, and the shorter of two as near. */
static HRESULT nearest_name(const WCHAR (*names)[80], UINT32 count, INT32 ideal, BOOL longest, HSTRING *result)
{
    const WCHAR *best = NULL;
    INT32 distance, best_distance = 0;
    UINT32 i;

    *result = NULL;
    if (ideal == CALENDAR_NAME_FULL) return string_to_hstring(names[0], result);
    if (ideal == CALENDAR_NAME_ABBREVIATED) return string_to_hstring(names[1], result);
    if (ideal < 1) return E_INVALIDARG;
    for (i = 0; i < count; i++)
    {
        if (!names[i][0]) continue;
        distance = abs((INT32)wcslen(names[i]) - ideal);
        if (best && (distance > best_distance || (distance == best_distance && (wcslen(names[i]) > wcslen(best)) != longest))) continue;
        best = names[i];
        best_distance = distance;
    }
    return string_to_hstring(best ? best : L"", result);
}

static HRESULT month_name(struct calendar *impl, BOOL solo, INT32 ideal, HSTRING *result)
{
    LCTYPE genitive = solo ? 0 : LOCALE_RETURN_GENITIVE_NAMES;
    WCHAR locale[LOCALE_NAME_MAX_LENGTH], names[2][80] = {{0}};
    struct string_buffer plain = {0};
    struct calendar_date date;
    INT32 month;
    UINT32 i;
    BOOL skip, chinese;

    *result = NULL;
    get_date(impl, &date);
    month = month_number(impl->system, date.year, date.month);
    if (impl->system->kind == KIND_LUNAR)
    {
        if (solo) return E_INVALIDARG;
        buffer_append_number(&plain, date.month, 0);
        buffer_append_char(&plain, 0x6708);
        return translate(impl, &plain, result);
    }

    skip = impl->system->kind == KIND_HEBREW && date.month > 6 && !is_hebrew_leap(date.year);
    calendar_names_locale(impl, locale);
    chinese = impl->system->kind < KIND_HEBREW && !wcsncmp(locale, L"zh", 2) && (!locale[2] || locale[2] == '-');
    if (chinese && !solo)
    {
        buffer_append_number(&plain, month, 0);
        buffer_append_char(&plain, 0x6708);
        return translate(impl, &plain, result);
    }
    for (i = 0; i < ARRAYSIZE(names); i++)
    {
        static const LCTYPE locale_types[] = { LOCALE_SMONTHNAME1, LOCALE_SABBREVMONTHNAME1 };
        static const CALTYPE calendar_types[] = { CAL_SMONTHNAME1, CAL_SABBREVMONTHNAME1 };

        assert(date.month >= 1 && date.month <= 13);
        if (impl->system->kind >= KIND_HEBREW)
            GetCalendarInfoEx(locale, impl->system->id, NULL, calendar_types[i] + (skip ? date.month : date.month - 1),
                              names[i], ARRAYSIZE(names[i]), NULL);
        else
            GetLocaleInfoEx(locale, (locale_types[i] + month - 1) | genitive, names[i], ARRAYSIZE(names[i]));
        if (impl->system->kind == KIND_HEBREW && date.month == 6 && is_hebrew_leap(date.year)) wcscat(names[i], L" \x05d0");
    }
    if (chinese) wcscpy(names[1], names[0]);
    return nearest_name(names, ARRAYSIZE(names), ideal, FALSE, result);
}

static DayOfWeek day_of_week(const struct calendar_date *date)
{
    return (DayOfWeek)(date->days + 1 - floor_div(date->days + 1, 7) * 7);
}

static HRESULT weekday_name(struct calendar *impl, INT32 ideal, HSTRING *result)
{
    static const LCTYPE types[] = { LOCALE_SDAYNAME1, LOCALE_SABBREVDAYNAME1, LOCALE_SSHORTESTDAYNAME1 };
    WCHAR locale[LOCALE_NAME_MAX_LENGTH], names[3][80] = {{0}};
    struct calendar_date date;
    UINT32 i;

    *result = NULL;
    if (impl->system->kind == KIND_LUNAR) return E_INVALIDARG;
    get_date(impl, &date);
    calendar_names_locale(impl, locale);
    for (i = 0; i < ARRAYSIZE(names); i++)
        GetLocaleInfoEx(locale, types[i] + (day_of_week(&date) + 6) % 7, names[i], ARRAYSIZE(names[i]));
    return nearest_name(names, ARRAYSIZE(names), ideal, FALSE, result);
}

static HRESULT era_name(struct calendar *impl, INT32 ideal, HSTRING *result)
{
    static const CALTYPE types[] = { CAL_SERASTRING, CAL_SABBREVERASTRING };
    WCHAR locale[LOCALE_NAME_MAX_LENGTH], names[2][80] = {{0}};
    struct calendar_date date;
    UINT32 i;

    *result = NULL;
    get_date(impl, &date);
    if (impl->system->id == CAL_JAPAN)
    {
        wcscpy(names[0], japanese_era_names[date.era - 1]);
        names[1][0] = names[0][0];
    }
    else if (impl->system->kind != KIND_LUNAR && impl->system->kind != KIND_JULIAN)
    {
        calendar_names_locale(impl, locale);
        for (i = 0; i < ARRAYSIZE(types); i++)
            GetCalendarInfoEx(locale, impl->system->id, NULL, types[i], names[i], ARRAYSIZE(names[i]), NULL);
        if (impl->system->id == CAL_THAI && !names[0][0])
            for (i = 0; i < ARRAYSIZE(types); i++)
                GetCalendarInfoEx(L"th-TH", CAL_THAI, NULL, types[i], names[i], ARRAYSIZE(names[i]), NULL);
    }
    return nearest_name(names, ARRAYSIZE(names), ideal, FALSE, result);
}

static INT32 hour_of_day(struct calendar *impl)
{
    struct calendar_date date;

    return (INT32)(get_date(impl, &date) / TICKS_PER_HOUR);
}

static HRESULT period_name(struct calendar *impl, INT32 ideal, HSTRING *result)
{
    WCHAR locale[LOCALE_NAME_MAX_LENGTH], names[2][80] = {{0}}, other[80] = {0};
    BOOL afternoon;

    *result = NULL;
    if (!impl->twelve_hours) return ideal < 0 && ideal != CALENDAR_NAME_ABBREVIATED ? E_INVALIDARG : S_OK;
    afternoon = hour_of_day(impl) >= 12;
    calendar_names_locale(impl, locale);
    GetLocaleInfoEx(locale, afternoon ? LOCALE_SPM : LOCALE_SAM, names[0], ARRAYSIZE(names[0]));
    GetLocaleInfoEx(locale, afternoon ? LOCALE_SAM : LOCALE_SPM, other, ARRAYSIZE(other));
    if (!names[0][0]) wcscpy(names[0], L".");
    if (names[0][0] != other[0]) names[1][0] = names[0][0];
    else wcscpy(names[1], names[0]);
    return nearest_name(names, ARRAYSIZE(names), ideal, TRUE, result);
}

static HRESULT WINAPI calendar_QueryInterface(ICalendar *iface, REFIID iid, void **out)
{
    struct calendar *impl = impl_from_ICalendar(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable) ||
        IsEqualGUID(iid, &IID_IAgileObject) || IsEqualGUID(iid, &IID_ICalendar))
        *out = &impl->ICalendar_iface;
    else if (IsEqualGUID(iid, &IID_ITimeZoneOnCalendar))
        *out = &impl->ITimeZoneOnCalendar_iface;
    else
    {
        FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        *out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&impl->ref);
    return S_OK;
}

static ULONG WINAPI calendar_AddRef(ICalendar *iface)
{
    LONG ref = InterlockedIncrement(&impl_from_ICalendar(iface)->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI calendar_Release(ICalendar *iface)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    LONG ref = InterlockedDecrement(&impl->ref);

    assert(ref >= 0);
    if (!ref)
    {
        language_list_release(impl->languages);
        free(impl);
    }
    return ref;
}

DEFINE_INSPECTABLE_INFO(calendar, ICalendar, RuntimeClass_Windows_Globalization_Calendar)

static const struct ICalendarVtbl calendar_vtbl;
static const struct ITimeZoneOnCalendarVtbl zone_vtbl;

static HRESULT WINAPI calendar_Clone(ICalendar *iface, ICalendar **value)
{
    struct calendar *impl = impl_from_ICalendar(iface), *clone;

    *value = NULL;
    if (!(clone = malloc(sizeof(*clone)))) return E_OUTOFMEMORY;
    *clone = *impl;
    clone->ref = 1;
    language_list_addref(clone->languages);
    *value = &clone->ICalendar_iface;
    return S_OK;
}

static HRESULT WINAPI calendar_SetToMin(ICalendar *iface)
{
    struct calendar *impl = impl_from_ICalendar(iface);

    local_to_utc(&impl->zone, impl->system->first_day * TICKS_PER_DAY, NULL, &impl->ticks);
    impl->extra_nanoseconds = 0;
    return S_OK;
}

static HRESULT WINAPI calendar_SetToMax(ICalendar *iface)
{
    struct calendar *impl = impl_from_ICalendar(iface);

    local_to_utc(&impl->zone, (impl->system->last_day + 1) * TICKS_PER_DAY - 1, NULL, &impl->ticks);
    impl->extra_nanoseconds = 99;
    return S_OK;
}

static HRESULT WINAPI calendar_get_Languages(ICalendar *iface, IVectorView_HSTRING **value)
{
    return language_list_get_view(impl_from_ICalendar(iface)->languages, value);
}

static HRESULT WINAPI calendar_get_NumeralSystem(ICalendar *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_ICalendar(iface)->numerals->name, value);
}

static HRESULT WINAPI calendar_put_NumeralSystem(ICalendar *iface, HSTRING value)
{
    const struct numeral_system *numerals = numeral_system_find(value);

    if (!numerals) return E_INVALIDARG;
    impl_from_ICalendar(iface)->numerals = numerals;
    return S_OK;
}

static HRESULT WINAPI calendar_GetCalendarSystem(ICalendar *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_ICalendar(iface)->system->name, value);
}

static HRESULT WINAPI calendar_ChangeCalendarSystem(ICalendar *iface, HSTRING value)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    const struct calendar_system *system = find_system(WindowsGetStringRawBuffer(value, NULL));
    struct calendar changed = *impl;

    if (!system) return E_INVALIDARG;
    changed.system = system;
    if (!ticks_in_range(&changed, impl->ticks)) return E_INVALIDARG;
    impl->system = system;
    return S_OK;
}

static HRESULT WINAPI calendar_GetClock(ICalendar *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_ICalendar(iface)->twelve_hours ? L"12HourClock" : L"24HourClock", value);
}

static HRESULT WINAPI calendar_ChangeClock(ICalendar *iface, HSTRING value)
{
    const WCHAR *clock = WindowsGetStringRawBuffer(value, NULL);

    if (!clock_is_valid(clock)) return E_INVALIDARG;
    impl_from_ICalendar(iface)->twelve_hours = clock[0] == '1';
    return S_OK;
}

static HRESULT WINAPI calendar_GetDateTime(ICalendar *iface, DateTime *result)
{
    result->UniversalTime = impl_from_ICalendar(iface)->ticks;
    return S_OK;
}

static HRESULT WINAPI calendar_SetDateTime(ICalendar *iface, DateTime value)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    HRESULT hr = set_ticks(impl, value.UniversalTime);

    if (SUCCEEDED(hr)) impl->extra_nanoseconds = 0;
    return hr;
}

static HRESULT WINAPI calendar_SetToNow(ICalendar *iface)
{
    FILETIME now;
    DateTime value;

    GetSystemTimePreciseAsFileTime(&now);
    value.UniversalTime = ((INT64)now.dwHighDateTime << 32) | now.dwLowDateTime;
    return calendar_SetDateTime(iface, value);
}

static HRESULT WINAPI calendar_get_FirstEra(ICalendar *iface, INT32 *value)
{
    *value = first_era(impl_from_ICalendar(iface)->system);
    return S_OK;
}

static HRESULT WINAPI calendar_get_LastEra(ICalendar *iface, INT32 *value)
{
    *value = last_era(impl_from_ICalendar(iface)->system);
    return S_OK;
}

static HRESULT WINAPI calendar_get_NumberOfEras(ICalendar *iface, INT32 *value)
{
    const struct calendar_system *system = impl_from_ICalendar(iface)->system;

    *value = last_era(system) - first_era(system) + 1;
    return S_OK;
}

static HRESULT WINAPI calendar_get_Era(ICalendar *iface, INT32 *value)
{
    struct calendar_date date;

    get_date(impl_from_ICalendar(iface), &date);
    *value = date.era;
    return S_OK;
}

static HRESULT move_to_era(struct calendar *impl, INT64 era)
{
    struct calendar_date date, first, last;
    INT64 time = get_date(impl, &date);
    INT32 year;

    if (era < first_era(impl->system) || era > last_era(impl->system)) return E_INVALIDARG;
    if (era == date.era) return S_OK;
    era_range(impl->system, (INT32)era, &first, &last);
    year = year_from_era(impl->system, (INT32)era, year_in_era(impl->system, date.era, date.year));
    year = min(max(year, first.year), last.year);
    return set_era_date(impl, (INT32)era, year, month_in_year(impl->system, &date, year), date.day, time);
}

static HRESULT WINAPI calendar_put_Era(ICalendar *iface, INT32 value)
{
    return move_to_era(impl_from_ICalendar(iface), value);
}

static HRESULT WINAPI calendar_AddEras(ICalendar *iface, INT32 eras)
{
    struct calendar_date date;

    get_date(impl_from_ICalendar(iface), &date);
    return move_to_era(impl_from_ICalendar(iface), (INT64)date.era + eras);
}

static HRESULT WINAPI calendar_EraAsFullString(ICalendar *iface, HSTRING *result)
{
    return era_name(impl_from_ICalendar(iface), 0, result);
}

static HRESULT WINAPI calendar_EraAsString(ICalendar *iface, INT32 ideal, HSTRING *result)
{
    return era_name(impl_from_ICalendar(iface), ideal ? ideal : -1, result);
}

static void year_range(struct calendar *impl, INT32 *first, INT32 *last)
{
    struct calendar_date date, low, high;

    get_date(impl, &date);
    era_range(impl->system, date.era, &low, &high);
    *first = year_in_era(impl->system, date.era, low.year);
    *last = year_in_era(impl->system, date.era, high.year);
}

static HRESULT WINAPI calendar_get_FirstYearInThisEra(ICalendar *iface, INT32 *value)
{
    INT32 last;

    year_range(impl_from_ICalendar(iface), value, &last);
    return S_OK;
}

static HRESULT WINAPI calendar_get_LastYearInThisEra(ICalendar *iface, INT32 *value)
{
    INT32 first;

    year_range(impl_from_ICalendar(iface), &first, value);
    return S_OK;
}

static HRESULT WINAPI calendar_get_NumberOfYearsInThisEra(ICalendar *iface, INT32 *value)
{
    INT32 first, last;

    year_range(impl_from_ICalendar(iface), &first, &last);
    *value = last - first + 1;
    return S_OK;
}

static INT32 current_year(struct calendar *impl)
{
    struct calendar_date date;

    get_date(impl, &date);
    return year_in_era(impl->system, date.era, date.year);
}

static HRESULT WINAPI calendar_get_Year(ICalendar *iface, INT32 *value)
{
    *value = current_year(impl_from_ICalendar(iface));
    return S_OK;
}

static HRESULT WINAPI calendar_put_Year(ICalendar *iface, INT32 value)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    struct calendar_date date;
    INT64 time = get_date(impl, &date);
    INT32 first, last;

    year_range(impl, &first, &last);
    if (value < first || value > last) return E_INVALIDARG;
    value = year_from_era(impl->system, date.era, value);
    return set_era_date(impl, date.era, value, month_in_year(impl->system, &date, value), date.day, time);
}

/* Steps over the year numbers: the year an era ends in counts once for each of the two eras. */
static HRESULT WINAPI calendar_AddYears(ICalendar *iface, INT32 years)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    struct calendar_date date, first, last;
    INT64 time = get_date(impl, &date), year = (INT64)date.year + years;

    era_range(impl->system, date.era, &first, &last);
    while (year < first.year)
    {
        if (date.era == first_era(impl->system)) return E_INVALIDARG;
        year -= first.year - 1;
        era_range(impl->system, --date.era, &first, &last);
        year += last.year;
    }
    while (year > last.year)
    {
        if (date.era == last_era(impl->system)) return E_INVALIDARG;
        year -= last.year + 1;
        era_range(impl->system, ++date.era, &first, &last);
        year += first.year;
    }
    get_date(impl, &first);
    return set_era_date(impl, date.era, (INT32)year, month_in_year(impl->system, &first, (INT32)year), date.day, time);
}

static HRESULT WINAPI calendar_YearAsString(ICalendar *iface, HSTRING *result)
{
    return number_string(impl_from_ICalendar(iface), current_year(impl_from_ICalendar(iface)), 0, result);
}

static HRESULT WINAPI calendar_YearAsTruncatedString(ICalendar *iface, INT32 digits, HSTRING *result)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    UINT32 year = current_year(impl), scale = 1;
    INT32 i;

    *result = NULL;
    if (digits < 1) return E_INVALIDARG;
    for (i = 0; i < digits && scale <= year; i++) scale *= 10;
    return number_string(impl, year % scale, min(digits, 5), result);
}

static HRESULT WINAPI calendar_YearAsPaddedString(ICalendar *iface, INT32 min_digits, HSTRING *result)
{
    return padded_string(impl_from_ICalendar(iface), current_year(impl_from_ICalendar(iface)), min_digits, result);
}

static HRESULT WINAPI calendar_get_FirstMonthInThisYear(ICalendar *iface, INT32 *value)
{
    struct calendar_date date;
    INT32 last;

    get_date(impl_from_ICalendar(iface), &date);
    month_range(impl_from_ICalendar(iface)->system, &date, value, &last);
    *value = month_number(impl_from_ICalendar(iface)->system, date.year, *value);
    return S_OK;
}

static HRESULT WINAPI calendar_get_LastMonthInThisYear(ICalendar *iface, INT32 *value)
{
    struct calendar_date date;
    INT32 first;

    get_date(impl_from_ICalendar(iface), &date);
    month_range(impl_from_ICalendar(iface)->system, &date, &first, value);
    *value = month_number(impl_from_ICalendar(iface)->system, date.year, *value);
    return S_OK;
}

static HRESULT WINAPI calendar_get_NumberOfMonthsInThisYear(ICalendar *iface, INT32 *value)
{
    struct calendar_date date;
    INT32 first, last;

    get_date(impl_from_ICalendar(iface), &date);
    month_range(impl_from_ICalendar(iface)->system, &date, &first, &last);
    *value = last - first + 1;
    return S_OK;
}

static INT32 current_month(struct calendar *impl)
{
    struct calendar_date date;

    get_date(impl, &date);
    return month_number(impl->system, date.year, date.month);
}

static HRESULT WINAPI calendar_get_Month(ICalendar *iface, INT32 *value)
{
    *value = current_month(impl_from_ICalendar(iface));
    return S_OK;
}

static HRESULT WINAPI calendar_put_Month(ICalendar *iface, INT32 value)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    struct calendar_date date;
    INT64 time = get_date(impl, &date);
    INT32 first, last;

    month_range(impl->system, &date, &first, &last);
    if (value < 1 || value > (impl->system->kind == KIND_THAI ? 12 : 13)) return E_INVALIDARG;
    value = month_from_number(impl->system, date.year, value);
    if (value < first || value > last) return E_INVALIDARG;
    return set_era_date(impl, date.era, date.year, value, date.day, time);
}

static HRESULT WINAPI calendar_AddMonths(ICalendar *iface, INT32 months)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    struct calendar_date date, first, last, unused;
    INT64 time = get_date(impl, &date);
    INT32 month;

    if (months < -MAX_ADJUSTMENT || months > MAX_ADJUSTMENT) return E_INVALIDARG;
    era_range(impl->system, first_era(impl->system), &first, &unused);
    era_range(impl->system, last_era(impl->system), &unused, &last);
    month = date.month + months;
    while (month < 1)
    {
        if (--date.year < first.year) return E_INVALIDARG;
        month += months_in_year(impl->system, date.year);
    }
    while (month > months_in_year(impl->system, date.year))
    {
        month -= months_in_year(impl->system, date.year);
        if (++date.year > last.year) return E_INVALIDARG;
    }
    return set_year_month(impl, date.year, month, date.day, time);
}

static HRESULT WINAPI calendar_MonthAsFullString(ICalendar *iface, HSTRING *result)
{
    return month_name(impl_from_ICalendar(iface), FALSE, 0, result);
}

static HRESULT WINAPI calendar_MonthAsString(ICalendar *iface, INT32 ideal, HSTRING *result)
{
    return month_name(impl_from_ICalendar(iface), FALSE, ideal ? ideal : -1, result);
}

static HRESULT WINAPI calendar_MonthAsFullSoloString(ICalendar *iface, HSTRING *result)
{
    return month_name(impl_from_ICalendar(iface), TRUE, 0, result);
}

static HRESULT WINAPI calendar_MonthAsSoloString(ICalendar *iface, INT32 ideal, HSTRING *result)
{
    return month_name(impl_from_ICalendar(iface), TRUE, ideal ? ideal : -1, result);
}

static HRESULT month_number_string(struct calendar *impl, UINT32 min_digits, HSTRING *result)
{
    struct string_buffer plain = {0};
    struct calendar_date date;
    INT32 leap;

    get_date(impl, &date);
    if (impl->system->kind != KIND_LUNAR) return number_string(impl, current_month(impl), min_digits, result);

    leap = lunar_years[date.year - LUNAR_FIRST] >> 16;
    buffer_append_number(&plain, leap && date.month >= leap ? date.month - 1 : date.month, min_digits);
    if (leap && date.month == leap) buffer_append_char(&plain, '*');
    return translate(impl, &plain, result);
}

static HRESULT WINAPI calendar_MonthAsNumericString(ICalendar *iface, HSTRING *result)
{
    return month_number_string(impl_from_ICalendar(iface), 0, result);
}

static HRESULT WINAPI calendar_MonthAsPaddedNumericString(ICalendar *iface, INT32 min_digits, HSTRING *result)
{
    *result = NULL;
    if (min_digits < 0) return E_INVALIDARG;
    return month_number_string(impl_from_ICalendar(iface), min_digits, result);
}

static HRESULT add_days(struct calendar *impl, INT64 amount)
{
    struct calendar_date date;
    INT64 time = get_date(impl, &date);

    if (date.days + amount < impl->system->first_day || date.days + amount > impl->system->last_day) return E_INVALIDARG;
    return set_days(impl, (INT32)(date.days + amount), time);
}

static HRESULT WINAPI calendar_AddWeeks(ICalendar *iface, INT32 weeks)
{
    return add_days(impl_from_ICalendar(iface), (INT64)weeks * 7);
}

static HRESULT WINAPI calendar_get_FirstDayInThisMonth(ICalendar *iface, INT32 *value)
{
    struct calendar_date date;
    INT32 last;

    get_date(impl_from_ICalendar(iface), &date);
    day_range(impl_from_ICalendar(iface)->system, &date, value, &last);
    return S_OK;
}

static HRESULT WINAPI calendar_get_LastDayInThisMonth(ICalendar *iface, INT32 *value)
{
    struct calendar_date date;
    INT32 first;

    get_date(impl_from_ICalendar(iface), &date);
    day_range(impl_from_ICalendar(iface)->system, &date, &first, value);
    return S_OK;
}

static HRESULT WINAPI calendar_get_NumberOfDaysInThisMonth(ICalendar *iface, INT32 *value)
{
    struct calendar_date date;
    INT32 first, last;

    get_date(impl_from_ICalendar(iface), &date);
    day_range(impl_from_ICalendar(iface)->system, &date, &first, &last);
    *value = last - first + 1;
    return S_OK;
}

static INT32 current_day(struct calendar *impl)
{
    struct calendar_date date;

    get_date(impl, &date);
    return date.day;
}

static HRESULT WINAPI calendar_get_Day(ICalendar *iface, INT32 *value)
{
    *value = current_day(impl_from_ICalendar(iface));
    return S_OK;
}

static HRESULT WINAPI calendar_put_Day(ICalendar *iface, INT32 value)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    struct calendar_date date;
    INT64 time = get_date(impl, &date);
    INT32 first, last;

    day_range(impl->system, &date, &first, &last);
    if (value < first || value > last) return E_INVALIDARG;
    return set_days(impl, date.days + value - date.day, time);
}

static HRESULT WINAPI calendar_AddDays(ICalendar *iface, INT32 days)
{
    return add_days(impl_from_ICalendar(iface), days);
}

static HRESULT WINAPI calendar_DayAsString(ICalendar *iface, HSTRING *result)
{
    return number_string(impl_from_ICalendar(iface), current_day(impl_from_ICalendar(iface)), 0, result);
}

static HRESULT WINAPI calendar_DayAsPaddedString(ICalendar *iface, INT32 min_digits, HSTRING *result)
{
    return padded_string(impl_from_ICalendar(iface), current_day(impl_from_ICalendar(iface)), min_digits, result);
}

static HRESULT WINAPI calendar_get_DayOfWeek(ICalendar *iface, DayOfWeek *value)
{
    struct calendar_date date;

    get_date(impl_from_ICalendar(iface), &date);
    *value = day_of_week(&date);
    return S_OK;
}

static HRESULT WINAPI calendar_DayOfWeekAsFullString(ICalendar *iface, HSTRING *result)
{
    return weekday_name(impl_from_ICalendar(iface), 0, result);
}

static HRESULT WINAPI calendar_DayOfWeekAsString(ICalendar *iface, INT32 ideal, HSTRING *result)
{
    return weekday_name(impl_from_ICalendar(iface), ideal ? ideal : -1, result);
}

static HRESULT WINAPI calendar_DayOfWeekAsFullSoloString(ICalendar *iface, HSTRING *result)
{
    return weekday_name(impl_from_ICalendar(iface), 0, result);
}

static HRESULT WINAPI calendar_DayOfWeekAsSoloString(ICalendar *iface, INT32 ideal, HSTRING *result)
{
    return weekday_name(impl_from_ICalendar(iface), ideal ? ideal : -1, result);
}

static HRESULT WINAPI calendar_get_FirstPeriodInThisDay(ICalendar *iface, INT32 *value)
{
    *value = 1;
    return S_OK;
}

static HRESULT WINAPI calendar_get_LastPeriodInThisDay(ICalendar *iface, INT32 *value)
{
    *value = impl_from_ICalendar(iface)->twelve_hours ? 2 : 1;
    return S_OK;
}

static HRESULT WINAPI calendar_get_NumberOfPeriodsInThisDay(ICalendar *iface, INT32 *value)
{
    *value = impl_from_ICalendar(iface)->twelve_hours ? 2 : 1;
    return S_OK;
}

static HRESULT WINAPI calendar_get_Period(ICalendar *iface, INT32 *value)
{
    struct calendar *impl = impl_from_ICalendar(iface);

    *value = impl->twelve_hours && hour_of_day(impl) >= 12 ? 2 : 1;
    return S_OK;
}

static HRESULT WINAPI calendar_put_Period(ICalendar *iface, INT32 value)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    INT32 current, last = impl->twelve_hours ? 2 : 1;

    if (value < 1 || value > last) return E_INVALIDARG;
    calendar_get_Period(iface, &current);
    if (value == current) return S_OK;
    return set_local(impl, local_ticks(impl) + (value - current) * 12 * TICKS_PER_HOUR, TRUE);
}

static HRESULT WINAPI calendar_AddPeriods(ICalendar *iface, INT32 periods)
{
    struct calendar *impl = impl_from_ICalendar(iface);

    return add_ticks(impl, (INT64)periods * (impl->twelve_hours ? 12 : 24) * TICKS_PER_HOUR);
}

static HRESULT WINAPI calendar_PeriodAsFullString(ICalendar *iface, HSTRING *result)
{
    return period_name(impl_from_ICalendar(iface), 0, result);
}

static HRESULT WINAPI calendar_PeriodAsString(ICalendar *iface, INT32 ideal, HSTRING *result)
{
    return period_name(impl_from_ICalendar(iface), ideal ? ideal : -1, result);
}

static HRESULT WINAPI calendar_get_FirstHourInThisPeriod(ICalendar *iface, INT32 *value)
{
    *value = impl_from_ICalendar(iface)->twelve_hours ? 12 : 0;
    return S_OK;
}

static HRESULT WINAPI calendar_get_LastHourInThisPeriod(ICalendar *iface, INT32 *value)
{
    *value = impl_from_ICalendar(iface)->twelve_hours ? 11 : 23;
    return S_OK;
}

static HRESULT WINAPI calendar_get_NumberOfHoursInThisPeriod(ICalendar *iface, INT32 *value)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    INT32 hours = impl->twelve_hours ? 12 : 24;
    struct calendar_date date;
    INT64 time, start, begin, end;

    time = get_date(impl, &date);
    start = local_ticks(impl) - time;
    if (impl->twelve_hours && time >= 12 * TICKS_PER_HOUR) start += 12 * TICKS_PER_HOUR;
    local_to_utc(&impl->zone, start, NULL, &begin);
    local_to_utc(&impl->zone, start + hours * TICKS_PER_HOUR, NULL, &end);
    *value = hours + (INT32)((end - begin - hours * TICKS_PER_HOUR) / TICKS_PER_HOUR);
    return S_OK;
}

static INT32 clock_hour(struct calendar *impl)
{
    INT32 hour = hour_of_day(impl);

    if (impl->twelve_hours) return hour % 12 ? hour % 12 : 12;
    return hour;
}

static HRESULT WINAPI calendar_get_Hour(ICalendar *iface, INT32 *value)
{
    *value = clock_hour(impl_from_ICalendar(iface));
    return S_OK;
}

static HRESULT WINAPI calendar_put_Hour(ICalendar *iface, INT32 value)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    INT32 hour = hour_of_day(impl), wanted = value;

    if (impl->twelve_hours ? value < 1 || value > 12 : value < 0 || value > 23) return E_INVALIDARG;
    if (impl->twelve_hours) wanted = value % 12 + (hour >= 12 ? 12 : 0);
    return set_local(impl, local_ticks(impl) + (wanted - hour) * TICKS_PER_HOUR, TRUE);
}

static HRESULT WINAPI calendar_AddHours(ICalendar *iface, INT32 hours)
{
    return add_ticks(impl_from_ICalendar(iface), hours * TICKS_PER_HOUR);
}

static HRESULT WINAPI calendar_HourAsString(ICalendar *iface, HSTRING *result)
{
    return number_string(impl_from_ICalendar(iface), clock_hour(impl_from_ICalendar(iface)), 0, result);
}

static HRESULT WINAPI calendar_HourAsPaddedString(ICalendar *iface, INT32 min_digits, HSTRING *result)
{
    return padded_string(impl_from_ICalendar(iface), clock_hour(impl_from_ICalendar(iface)), min_digits, result);
}

static INT32 current_minute(struct calendar *impl)
{
    struct calendar_date date;

    return (INT32)(get_date(impl, &date) / TICKS_PER_MINUTE % 60);
}

static HRESULT WINAPI calendar_get_Minute(ICalendar *iface, INT32 *value)
{
    *value = current_minute(impl_from_ICalendar(iface));
    return S_OK;
}

static HRESULT WINAPI calendar_put_Minute(ICalendar *iface, INT32 value)
{
    struct calendar *impl = impl_from_ICalendar(iface);

    if (value < 0 || value > 59) return E_INVALIDARG;
    return set_local(impl, local_ticks(impl) + (value - current_minute(impl)) * TICKS_PER_MINUTE, TRUE);
}

static HRESULT WINAPI calendar_AddMinutes(ICalendar *iface, INT32 minutes)
{
    return add_ticks(impl_from_ICalendar(iface), minutes * TICKS_PER_MINUTE);
}

static HRESULT WINAPI calendar_MinuteAsString(ICalendar *iface, HSTRING *result)
{
    return number_string(impl_from_ICalendar(iface), current_minute(impl_from_ICalendar(iface)), 0, result);
}

static HRESULT WINAPI calendar_MinuteAsPaddedString(ICalendar *iface, INT32 min_digits, HSTRING *result)
{
    return padded_string(impl_from_ICalendar(iface), current_minute(impl_from_ICalendar(iface)), min_digits, result);
}

static INT32 current_second(struct calendar *impl)
{
    struct calendar_date date;

    return (INT32)(get_date(impl, &date) / TICKS_PER_SECOND % 60);
}

static HRESULT WINAPI calendar_get_Second(ICalendar *iface, INT32 *value)
{
    *value = current_second(impl_from_ICalendar(iface));
    return S_OK;
}

static HRESULT WINAPI calendar_put_Second(ICalendar *iface, INT32 value)
{
    struct calendar *impl = impl_from_ICalendar(iface);

    if (value < 0 || value > 59) return E_INVALIDARG;
    return add_ticks(impl, (value - current_second(impl)) * TICKS_PER_SECOND);
}

static HRESULT WINAPI calendar_AddSeconds(ICalendar *iface, INT32 seconds)
{
    return add_ticks(impl_from_ICalendar(iface), seconds * TICKS_PER_SECOND);
}

static HRESULT WINAPI calendar_SecondAsString(ICalendar *iface, HSTRING *result)
{
    return number_string(impl_from_ICalendar(iface), current_second(impl_from_ICalendar(iface)), 0, result);
}

static HRESULT WINAPI calendar_SecondAsPaddedString(ICalendar *iface, INT32 min_digits, HSTRING *result)
{
    return padded_string(impl_from_ICalendar(iface), current_second(impl_from_ICalendar(iface)), min_digits, result);
}

static INT32 current_nanosecond(struct calendar *impl)
{
    struct calendar_date date;

    return (INT32)(get_date(impl, &date) % TICKS_PER_SECOND) * 100 + impl->extra_nanoseconds;
}

static HRESULT WINAPI calendar_get_Nanosecond(ICalendar *iface, INT32 *value)
{
    *value = current_nanosecond(impl_from_ICalendar(iface));
    return S_OK;
}

static HRESULT WINAPI calendar_AddNanoseconds(ICalendar *iface, INT32 nanoseconds)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    INT64 total = (INT64)impl->extra_nanoseconds + nanoseconds;
    HRESULT hr;

    if (FAILED(hr = add_ticks(impl, floor_div(total, 100)))) return hr;
    impl->extra_nanoseconds = (INT32)(total - floor_div(total, 100) * 100);
    assert(impl->extra_nanoseconds >= 0 && impl->extra_nanoseconds < 100);
    return S_OK;
}

static HRESULT WINAPI calendar_put_Nanosecond(ICalendar *iface, INT32 value)
{
    if (value < 0 || value > 999999999) return E_INVALIDARG;
    return calendar_AddNanoseconds(iface, value - current_nanosecond(impl_from_ICalendar(iface)));
}

static HRESULT WINAPI calendar_NanosecondAsString(ICalendar *iface, HSTRING *result)
{
    return number_string(impl_from_ICalendar(iface), current_nanosecond(impl_from_ICalendar(iface)), 0, result);
}

static HRESULT WINAPI calendar_NanosecondAsPaddedString(ICalendar *iface, INT32 min_digits, HSTRING *result)
{
    return padded_string(impl_from_ICalendar(iface), current_nanosecond(impl_from_ICalendar(iface)), min_digits, result);
}

static INT32 compare_ticks(INT64 left, INT64 right)
{
    return left < right ? -1 : left > right;
}

static HRESULT WINAPI calendar_Compare(ICalendar *iface, ICalendar *other, INT32 *result)
{
    struct calendar *impl = impl_from_ICalendar(iface), *right;

    *result = 0;
    if (!other) return E_POINTER;
    if (other->lpVtbl != &calendar_vtbl) return E_INVALIDARG;
    right = impl_from_ICalendar(other);
    *result = compare_ticks(impl->ticks, right->ticks);
    if (!*result) *result = compare_ticks(impl->extra_nanoseconds, right->extra_nanoseconds);
    return S_OK;
}

static HRESULT WINAPI calendar_CompareDateTime(ICalendar *iface, DateTime other, INT32 *result)
{
    struct calendar *impl = impl_from_ICalendar(iface);

    *result = compare_ticks(impl->ticks, other.UniversalTime);
    if (!*result && impl->extra_nanoseconds) *result = 1;
    return S_OK;
}

static HRESULT WINAPI calendar_CopyTo(ICalendar *iface, ICalendar *other)
{
    struct calendar *impl = impl_from_ICalendar(iface), *target;
    struct language_list *previous;

    if (!other) return E_POINTER;
    if (other->lpVtbl != &calendar_vtbl) return E_INVALIDARG;
    target = impl_from_ICalendar(other);
    previous = target->languages;
    target->languages = language_list_addref(impl->languages);
    language_list_release(previous);
    target->numerals = impl->numerals;
    target->system = impl->system;
    target->twelve_hours = impl->twelve_hours;
    target->zone = impl->zone;
    target->ticks = impl->ticks;
    target->extra_nanoseconds = impl->extra_nanoseconds;
    return S_OK;
}

/* Counts the minutes that share the hour on the clock. An hour can start late, or happen twice, around a transition. */
static void minute_range(struct calendar *impl, INT32 *first, INT32 *last, INT32 *count)
{
    INT64 minute = floor_div(impl->ticks, TICKS_PER_MINUTE) * TICKS_PER_MINUTE, hour, offset, ticks, local;
    BOOL daylight;
    INT32 i;

    *first = 0;
    *last = 59;
    *count = 60;
    if (zone_offset(&impl->zone, minute - 3 * TICKS_PER_HOUR, &daylight) ==
        zone_offset(&impl->zone, minute + 3 * TICKS_PER_HOUR, &daylight)) return;

    offset = zone_offset(&impl->zone, minute, &daylight);
    hour = floor_div(minute + offset, TICKS_PER_HOUR);
    *first = 59;
    *last = 0;
    *count = 0;
    for (i = -180; i <= 180; i++)
    {
        ticks = minute + i * TICKS_PER_MINUTE;
        local = ticks + zone_offset(&impl->zone, ticks, &daylight);
        if (floor_div(local, TICKS_PER_HOUR) != hour) continue;
        (*count)++;
        if (local - ticks != offset) continue;
        local = floor_div(local, TICKS_PER_MINUTE) - hour * 60;
        *first = min(*first, (INT32)local);
        *last = max(*last, (INT32)local);
    }
    assert(*count > 0);
    assert(*first <= *last);
}

static HRESULT WINAPI calendar_get_FirstMinuteInThisHour(ICalendar *iface, INT32 *value)
{
    INT32 last, count;

    minute_range(impl_from_ICalendar(iface), value, &last, &count);
    return S_OK;
}

static HRESULT WINAPI calendar_get_LastMinuteInThisHour(ICalendar *iface, INT32 *value)
{
    INT32 first, count;

    minute_range(impl_from_ICalendar(iface), &first, value, &count);
    return S_OK;
}

static HRESULT WINAPI calendar_get_NumberOfMinutesInThisHour(ICalendar *iface, INT32 *value)
{
    INT32 first, last;

    minute_range(impl_from_ICalendar(iface), &first, &last, value);
    return S_OK;
}

static HRESULT WINAPI calendar_get_FirstSecondInThisMinute(ICalendar *iface, INT32 *value)
{
    *value = 0;
    return S_OK;
}

static HRESULT WINAPI calendar_get_LastSecondInThisMinute(ICalendar *iface, INT32 *value)
{
    *value = 59;
    return S_OK;
}

static HRESULT WINAPI calendar_get_NumberOfSecondsInThisMinute(ICalendar *iface, INT32 *value)
{
    *value = 60;
    return S_OK;
}

static HRESULT WINAPI calendar_get_ResolvedLanguage(ICalendar *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_ICalendar(iface)->languages->resolved, value);
}

static HRESULT WINAPI calendar_get_IsDaylightSavingTime(ICalendar *iface, boolean *value)
{
    struct calendar *impl = impl_from_ICalendar(iface);
    BOOL daylight;

    zone_offset(&impl->zone, impl->ticks, &daylight);
    *value = !!daylight;
    return S_OK;
}

static const struct ICalendarVtbl calendar_vtbl =
{
    calendar_QueryInterface, calendar_AddRef, calendar_Release,
    calendar_GetIids, calendar_GetRuntimeClassName, calendar_GetTrustLevel,
    calendar_Clone,
    calendar_SetToMin,
    calendar_SetToMax,
    calendar_get_Languages,
    calendar_get_NumeralSystem,
    calendar_put_NumeralSystem,
    calendar_GetCalendarSystem,
    calendar_ChangeCalendarSystem,
    calendar_GetClock,
    calendar_ChangeClock,
    calendar_GetDateTime,
    calendar_SetDateTime,
    calendar_SetToNow,
    calendar_get_FirstEra,
    calendar_get_LastEra,
    calendar_get_NumberOfEras,
    calendar_get_Era,
    calendar_put_Era,
    calendar_AddEras,
    calendar_EraAsFullString,
    calendar_EraAsString,
    calendar_get_FirstYearInThisEra,
    calendar_get_LastYearInThisEra,
    calendar_get_NumberOfYearsInThisEra,
    calendar_get_Year,
    calendar_put_Year,
    calendar_AddYears,
    calendar_YearAsString,
    calendar_YearAsTruncatedString,
    calendar_YearAsPaddedString,
    calendar_get_FirstMonthInThisYear,
    calendar_get_LastMonthInThisYear,
    calendar_get_NumberOfMonthsInThisYear,
    calendar_get_Month,
    calendar_put_Month,
    calendar_AddMonths,
    calendar_MonthAsFullString,
    calendar_MonthAsString,
    calendar_MonthAsFullSoloString,
    calendar_MonthAsSoloString,
    calendar_MonthAsNumericString,
    calendar_MonthAsPaddedNumericString,
    calendar_AddWeeks,
    calendar_get_FirstDayInThisMonth,
    calendar_get_LastDayInThisMonth,
    calendar_get_NumberOfDaysInThisMonth,
    calendar_get_Day,
    calendar_put_Day,
    calendar_AddDays,
    calendar_DayAsString,
    calendar_DayAsPaddedString,
    calendar_get_DayOfWeek,
    calendar_DayOfWeekAsFullString,
    calendar_DayOfWeekAsString,
    calendar_DayOfWeekAsFullSoloString,
    calendar_DayOfWeekAsSoloString,
    calendar_get_FirstPeriodInThisDay,
    calendar_get_LastPeriodInThisDay,
    calendar_get_NumberOfPeriodsInThisDay,
    calendar_get_Period,
    calendar_put_Period,
    calendar_AddPeriods,
    calendar_PeriodAsFullString,
    calendar_PeriodAsString,
    calendar_get_FirstHourInThisPeriod,
    calendar_get_LastHourInThisPeriod,
    calendar_get_NumberOfHoursInThisPeriod,
    calendar_get_Hour,
    calendar_put_Hour,
    calendar_AddHours,
    calendar_HourAsString,
    calendar_HourAsPaddedString,
    calendar_get_Minute,
    calendar_put_Minute,
    calendar_AddMinutes,
    calendar_MinuteAsString,
    calendar_MinuteAsPaddedString,
    calendar_get_Second,
    calendar_put_Second,
    calendar_AddSeconds,
    calendar_SecondAsString,
    calendar_SecondAsPaddedString,
    calendar_get_Nanosecond,
    calendar_put_Nanosecond,
    calendar_AddNanoseconds,
    calendar_NanosecondAsString,
    calendar_NanosecondAsPaddedString,
    calendar_Compare,
    calendar_CompareDateTime,
    calendar_CopyTo,
    calendar_get_FirstMinuteInThisHour,
    calendar_get_LastMinuteInThisHour,
    calendar_get_NumberOfMinutesInThisHour,
    calendar_get_FirstSecondInThisMinute,
    calendar_get_LastSecondInThisMinute,
    calendar_get_NumberOfSecondsInThisMinute,
    calendar_get_ResolvedLanguage,
    calendar_get_IsDaylightSavingTime,
};

DEFINE_IINSPECTABLE(zone, ITimeZoneOnCalendar, struct calendar, ICalendar_iface)

static HRESULT WINAPI zone_GetTimeZone(ITimeZoneOnCalendar *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_ITimeZoneOnCalendar(iface)->zone.name, value);
}

static HRESULT WINAPI zone_ChangeTimeZone(ITimeZoneOnCalendar *iface, HSTRING value)
{
    const WCHAR *name;
    UINT32 length;

    if (!hstring_to_string(value, &name, &length)) return E_INVALIDARG;
    return zone_set(&impl_from_ITimeZoneOnCalendar(iface)->zone, name) ? S_OK : E_INVALIDARG;
}

static void append_offset(struct string_buffer *out, INT32 minutes, BOOL full)
{
    WCHAR text[16];
    INT32 size = abs(minutes);

    if (full) swprintf(text, ARRAYSIZE(text), L"GMT%c%02d:%02d", minutes < 0 ? '-' : '+', size / 60, size % 60);
    else if (size % 60) swprintf(text, ARRAYSIZE(text), L"GMT%c%d:%02d", minutes < 0 ? '-' : '+', size / 60, size % 60);
    else swprintf(text, ARRAYSIZE(text), L"GMT%c%d", minutes < 0 ? '-' : '+', size / 60);
    buffer_append_string(out, text);
}

/* FIXME: a zone takes the names of its Windows time zone, where Windows names its CLDR metazone */
static HRESULT WINAPI zone_TimeZoneAsFullString(ITimeZoneOnCalendar *iface, HSTRING *result)
{
    struct calendar *impl = impl_from_ITimeZoneOnCalendar(iface);
    const TIME_ZONE_INFORMATION *rules;
    struct string_buffer out = {0};
    BOOL daylight;
    INT64 offset;
    INT32 year;

    *result = NULL;
    if (impl->zone.fixed)
    {
        if (!wcscmp(impl->zone.name, L"Etc/UTC")) return string_to_hstring(L"Coordinated Universal Time", result);
        if (!wcscmp(impl->zone.name, L"Etc/GMT")) return string_to_hstring(L"Greenwich Mean Time", result);
        append_offset(&out, impl->zone.fixed_minutes, TRUE);
        return buffer_to_hstring(&out, result);
    }
    offset = zone_offset(&impl->zone, impl->ticks, &daylight);
    year = gregorian_year_of_day((INT32)floor_div(impl->ticks + offset, TICKS_PER_DAY));
    if (!(rules = zone_rules(&impl->zone, year))) return E_FAIL;
    return string_to_hstring(daylight ? rules->DaylightName : rules->StandardName, result);
}

static HRESULT WINAPI zone_TimeZoneAsString(ITimeZoneOnCalendar *iface, INT32 ideal, HSTRING *result)
{
    static const struct
    {
        const WCHAR *key;
        const WCHAR *standard;
        const WCHAR *daylight;
    } american[] =
    {
        { L"Eastern Standard Time",     L"EST",  L"EDT" },
        { L"US Eastern Standard Time",  L"EST",  L"EDT" },
        { L"Central Standard Time",     L"CST",  L"CDT" },
        { L"Mountain Standard Time",    L"MST",  L"MDT" },
        { L"US Mountain Standard Time", L"MST",  L"MST" },
        { L"Pacific Standard Time",     L"PST",  L"PDT" },
        { L"Alaskan Standard Time",     L"AKST", L"AKDT" },
        { L"Hawaiian Standard Time",    L"HST",  L"HST" },
    };
    struct calendar *impl = impl_from_ITimeZoneOnCalendar(iface);
    struct string_buffer out = {0};
    BOOL daylight;
    INT64 offset;
    UINT32 i;

    *result = NULL;
    if (ideal < 1) return E_INVALIDARG;
    if (!wcscmp(impl->zone.name, L"Etc/UTC")) return string_to_hstring(L"UTC", result);
    if (!wcscmp(impl->zone.name, L"Etc/GMT")) return string_to_hstring(L"GMT", result);
    offset = zone_offset(&impl->zone, impl->ticks, &daylight);
    for (i = 0; !wcscmp(impl->languages->locale, L"en-US") && i < ARRAYSIZE(american); i++)
        if (!wcscmp(impl->zone.key.TimeZoneKeyName, american[i].key))
            return string_to_hstring(daylight ? american[i].daylight : american[i].standard, result);
    if (!offset) return string_to_hstring(L"GMT", result);
    append_offset(&out, (INT32)(offset / TICKS_PER_MINUTE), FALSE);
    return buffer_to_hstring(&out, result);
}

static const struct ITimeZoneOnCalendarVtbl zone_vtbl =
{
    zone_QueryInterface, zone_AddRef, zone_Release,
    zone_GetIids, zone_GetRuntimeClassName, zone_GetTrustLevel,
    zone_GetTimeZone, zone_ChangeTimeZone, zone_TimeZoneAsFullString, zone_TimeZoneAsString,
};

/* A number in plain digits, also in the calendars that write their dates in letters. */
HRESULT calendar_digits(ICalendar *iface, UINT32 value, UINT32 min_digits, HSTRING *out)
{
    struct string_buffer plain = {0};

    assert(iface->lpVtbl == &calendar_vtbl);
    buffer_append_number(&plain, value, min_digits);
    return translate(impl_from_ICalendar(iface), &plain, out);
}

HRESULT calendar_name(ICalendar *iface, enum calendar_name_kind kind, INT32 ideal, HSTRING *out)
{
    struct calendar *impl = impl_from_ICalendar(iface);

    assert(iface->lpVtbl == &calendar_vtbl);
    switch (kind)
    {
    case CALENDAR_ERA: return era_name(impl, ideal, out);
    case CALENDAR_MONTH: return month_name(impl, FALSE, ideal, out);
    case CALENDAR_SOLO_MONTH: return month_name(impl, TRUE, ideal, out);
    case CALENDAR_WEEKDAY: return weekday_name(impl, ideal, out);
    case CALENDAR_PERIOD: return period_name(impl, ideal, out);
    }
    assert(0);
    return E_UNEXPECTED;
}

HRESULT calendar_create(struct language_list *languages, const struct numeral_system *numerals,
                        const WCHAR *system, const WCHAR *clock, const WCHAR *zone, ICalendar **out)
{
    const struct calendar_system *found = find_system(system);
    struct calendar *impl;
    HRESULT hr;

    *out = NULL;
    if (!found || !clock_is_valid(clock)) return E_INVALIDARG;
    if (!(impl = calloc(1, sizeof(*impl)))) return E_OUTOFMEMORY;
    impl->ICalendar_iface.lpVtbl = &calendar_vtbl;
    impl->ITimeZoneOnCalendar_iface.lpVtbl = &zone_vtbl;
    impl->ref = 1;
    impl->languages = language_list_addref(languages);
    impl->numerals = numerals ? numerals : languages->numerals;
    impl->system = found;
    impl->twelve_hours = clock[0] == '1';
    if (!zone) zone_set_default(&impl->zone);
    else if (!zone_set(&impl->zone, zone))
    {
        ICalendar_Release(&impl->ICalendar_iface);
        return E_INVALIDARG;
    }
    if (FAILED(hr = calendar_SetToNow(&impl->ICalendar_iface)))
    {
        ICalendar_Release(&impl->ICalendar_iface);
        return hr;
    }
    *out = &impl->ICalendar_iface;
    return S_OK;
}

static ICalendarFactory calendar_factory_iface;
static ICalendarFactory2 calendar_factory2_iface;

static void *calendar_factory_query(REFIID iid)
{
    if (IsEqualGUID(iid, &IID_ICalendarFactory)) return &calendar_factory_iface;
    if (IsEqualGUID(iid, &IID_ICalendarFactory2)) return &calendar_factory2_iface;
    return NULL;
}

DEFINE_STATIC_FACTORY(calendar_activation, RuntimeClass_Windows_Globalization_Calendar, calendar_factory_query)

static HRESULT create_with_defaults(struct language_list *languages, ICalendar **out)
{
    const WCHAR *system;
    HRESULT hr;

    if (FAILED(hr = calendar_default_system(languages->locale, &system))) return hr;
    return calendar_create(languages, NULL, system, calendar_default_clock(languages->locale), NULL, out);
}

static HRESULT WINAPI calendar_ActivateInstance(IActivationFactory *iface, IInspectable **out)
{
    struct language_list *languages;
    HRESULT hr;

    *out = NULL;
    if (FAILED(hr = language_list_create_default(&languages))) return hr;
    hr = create_with_defaults(languages, (ICalendar **)out);
    language_list_release(languages);
    return hr;
}

static const struct IActivationFactoryVtbl calendar_activation_vtbl =
{
    FACTORY_VTBL(calendar_activation), calendar_ActivateInstance
};

static IActivationFactory calendar_activation_iface = { &calendar_activation_vtbl };
IActivationFactory *calendar_factory = &calendar_activation_iface;

DEFINE_FACTORY_INTERFACE(factory, ICalendarFactory, &calendar_activation_iface)

static HRESULT WINAPI factory_CreateCalendarDefaultCalendarAndClock(ICalendarFactory *iface, IIterable_HSTRING *tags,
                                                                     ICalendar **out)
{
    struct language_list *languages;
    HRESULT hr;

    *out = NULL;
    if (FAILED(hr = language_list_create(tags, &languages))) return hr;
    hr = create_with_defaults(languages, out);
    language_list_release(languages);
    return hr;
}

static HRESULT create_from_names(IIterable_HSTRING *tags, HSTRING system, HSTRING clock, const WCHAR *zone, ICalendar **out)
{
    struct language_list *languages;
    HRESULT hr;

    *out = NULL;
    if (FAILED(hr = language_list_create(tags, &languages))) return hr;
    hr = calendar_create(languages, NULL, WindowsGetStringRawBuffer(system, NULL),
                         WindowsGetStringRawBuffer(clock, NULL), zone, out);
    language_list_release(languages);
    return hr;
}

static HRESULT WINAPI factory_CreateCalendar(ICalendarFactory *iface, IIterable_HSTRING *tags, HSTRING system,
                                             HSTRING clock, ICalendar **out)
{
    return create_from_names(tags, system, clock, NULL, out);
}

static const struct ICalendarFactoryVtbl factory_vtbl =
{
    FACTORY_VTBL(factory), factory_CreateCalendarDefaultCalendarAndClock, factory_CreateCalendar
};

static ICalendarFactory calendar_factory_iface = { &factory_vtbl };

DEFINE_FACTORY_INTERFACE(factory2, ICalendarFactory2, &calendar_activation_iface)

static HRESULT WINAPI factory2_CreateCalendarWithTimeZone(ICalendarFactory2 *iface, IIterable_HSTRING *tags,
                                                           HSTRING system, HSTRING clock, HSTRING zone, ICalendar **out)
{
    return create_from_names(tags, system, clock, WindowsGetStringRawBuffer(zone, NULL), out);
}

static const struct ICalendarFactory2Vtbl factory2_vtbl = { FACTORY_VTBL(factory2), factory2_CreateCalendarWithTimeZone };
static ICalendarFactory2 calendar_factory2_iface = { &factory2_vtbl };
