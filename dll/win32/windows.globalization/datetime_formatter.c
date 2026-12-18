/*
 * PROJECT:     LiberNT Windows.Globalization
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DateTimeFormatter class, its templates and its patterns
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "globalization.h"

WINE_DEFAULT_DEBUG_CHANNEL(locale);

#define MARK_LEFT   0x200e
#define MARK_RIGHT  0x200f
#define MAX_TOKENS  32
#define TOKEN_TEXT  32

#define HOUR_MINUTES L"00"

enum field
{
    FIELD_LITERAL,
    FIELD_YEAR,
    FIELD_MONTH,
    FIELD_DAY,
    FIELD_WEEKDAY,
    FIELD_HOUR,
    FIELD_MINUTE,
    FIELD_SECOND,
    FIELD_ZONE,
    FIELD_ERA,
    FIELD_PERIOD,
    FIELD_COUNT,
};

#define MASK(field)  (1u << FIELD_##field)
#define MASK_DATE    (MASK(YEAR) | MASK(MONTH) | MASK(DAY) | MASK(WEEKDAY))
#define MASK_TIME    (MASK(HOUR) | MASK(MINUTE) | MASK(SECOND))

enum style
{
    STYLE_NONE,
    STYLE_DEFAULT,
    STYLE_ABBREVIATED,
    STYLE_FULL,
    STYLE_NUMERIC,
};

enum whole
{
    WHOLE_NONE,
    WHOLE_SHORT,
    WHOLE_LONG,
};

static const WCHAR *const field_names[FIELD_COUNT] =
{
    L"", L"year", L"month", L"day", L"dayofweek", L"hour", L"minute", L"second", L"timezone", L"era", L"period"
};

static const WCHAR *const style_names[] = { L"", L"", L".abbreviated", L".full", L".numeric" };

struct token
{
    enum field field;
    WCHAR text[TOKEN_TEXT];
};

struct pattern
{
    UINT32 count;
    struct token tokens[MAX_TOKENS];
};

struct pattern_list
{
    HRESULT hr;
    UINT32 count;
    UINT32 capacity;
    struct pattern *items;
};

struct template
{
    enum style styles[FIELD_COUNT];
    enum whole date;
    enum whole time;
};

struct datetime_formatter
{
    IDateTimeFormatter IDateTimeFormatter_iface;
    IDateTimeFormatter2 IDateTimeFormatter2_iface;
    LONG ref;
    struct language_list *languages;
    const struct numeral_system *numerals;
    HSTRING region;
    HSTRING template_text;
    struct template template;
    ICalendar *calendar;
    UINT32 pattern_count;
    HSTRING *patterns;
};

static void pattern_add(struct pattern *pattern, enum field field, const WCHAR *text, SIZE_T length)
{
    struct token *token = pattern->count ? &pattern->tokens[pattern->count - 1] : NULL;
    SIZE_T used, i;

    for (i = 0; i < length;)
    {
        if (field != FIELD_LITERAL || !token || token->field != FIELD_LITERAL || wcslen(token->text) == TOKEN_TEXT - 1)
        {
            if (pattern->count == MAX_TOKENS) return;
            token = &pattern->tokens[pattern->count++];
            token->field = field;
            token->text[0] = 0;
        }
        for (used = wcslen(token->text); used < TOKEN_TEXT - 1 && i < length; used++) token->text[used] = text[i++];
        token->text[used] = 0;
        assert(field == FIELD_LITERAL || i == length);
    }
}

static void pattern_add_string(struct pattern *pattern, enum field field, const WCHAR *text)
{
    pattern_add(pattern, field, text, wcslen(text));
}

static void pattern_remove(struct pattern *pattern, UINT32 index)
{
    assert(index < pattern->count);
    memmove(&pattern->tokens[index], &pattern->tokens[index + 1], (--pattern->count - index) * sizeof(pattern->tokens[0]));
}

static INT32 pattern_find(const struct pattern *pattern, enum field field)
{
    UINT32 i;

    for (i = 0; i < pattern->count; i++)
        if (pattern->tokens[i].field == field) return i;
    return -1;
}

static UINT32 pattern_fields(const struct pattern *pattern)
{
    UINT32 i, mask = 0;

    for (i = 0; i < pattern->count; i++) mask |= 1u << pattern->tokens[i].field;
    return mask & ~(MASK(LITERAL) | MASK(ERA) | MASK(PERIOD));
}

static void pattern_set(struct pattern *pattern, enum field field, const WCHAR *text)
{
    INT32 index = pattern_find(pattern, field);

    assert(wcslen(text) < TOKEN_TEXT);
    if (index >= 0) wcscpy(pattern->tokens[index].text, text);
}

/* Takes a field out with the text that tied it to its neighbours. */
static void pattern_drop(struct pattern *pattern, enum field field)
{
    INT32 index = pattern_find(pattern, field);
    UINT32 next;

    if (index < 0) return;
    for (next = index + 1; next < pattern->count && pattern->tokens[next].field == FIELD_LITERAL;) next++;
    if (next == pattern->count)
    {
        while (index && pattern->tokens[index - 1].field == FIELD_LITERAL) index--;
        pattern->count = index;
        return;
    }
    pattern_remove(pattern, index);
    while ((UINT32)index < pattern->count && pattern->tokens[index].field == FIELD_LITERAL) pattern_remove(pattern, index);
}

static enum style month_style(const struct pattern *pattern)
{
    INT32 index = pattern_find(pattern, FIELD_MONTH);

    if (index < 0) return STYLE_NONE;
    if (!wcsncmp(pattern->tokens[index].text, L"integer", 7)) return STYLE_NUMERIC;
    return wcsstr(pattern->tokens[index].text, L"abbreviated") ? STYLE_ABBREVIATED : STYLE_FULL;
}

static void list_add(struct pattern_list *list, const struct pattern *pattern)
{
    struct pattern *items;
    UINT32 i, j;

    if (FAILED(list->hr) || !pattern->count) return;
    for (i = 0; i < list->count; i++)
    {
        if (list->items[i].count != pattern->count) continue;
        for (j = 0; j < pattern->count; j++)
            if (list->items[i].tokens[j].field != pattern->tokens[j].field ||
                wcscmp(list->items[i].tokens[j].text, pattern->tokens[j].text)) break;
        if (j == pattern->count) return;
    }
    if (list->count == list->capacity)
    {
        if (!(items = realloc(list->items, (list->capacity + 16) * sizeof(*items))))
        {
            list->hr = E_OUTOFMEMORY;
            return;
        }
        list->items = items;
        list->capacity += 16;
    }
    list->items[list->count++] = *pattern;
}

static void list_free(struct pattern_list *list)
{
    free(list->items);
    memset(list, 0, sizeof(*list));
}

static const WCHAR *picture_field(WCHAR ch, UINT32 count, BOOL hebrew, enum field *field)
{
    static const WCHAR *const digits[] = { L"integer", L"integer(2)" };
    static const WCHAR *const names[] = { L"abbreviated", L"full" };

    switch (ch)
    {
    case 'd':
        *field = count > 2 ? FIELD_WEEKDAY : FIELD_DAY;
        return count > 2 ? names[count > 3] : digits[count - 1];
    case 'M':
        *field = FIELD_MONTH;
        return count > 2 ? names[count > 3] : digits[count - 1];
    case 'y':
        *field = FIELD_YEAR;
        if (hebrew) return L"abbreviated(3)";
        if (count > 2) return names[1];
        return count == 2 ? L"abbreviated(2)" : names[0];
    case 'g':
        *field = FIELD_ERA;
        return names[0];
    case 'h':
    case 'H':
        *field = FIELD_HOUR;
        return digits[count > 1];
    case 'm':
        *field = FIELD_MINUTE;
        return digits[count > 1];
    case 's':
        *field = FIELD_SECOND;
        return digits[count > 1];
    case 't':
        *field = FIELD_PERIOD;
        return count > 1 ? names[0] : L"abbreviated(1)";
    default:
        return NULL;
    }
}

static void pattern_from_picture(const WCHAR *picture, BOOL hebrew, struct pattern *pattern)
{
    const WCHAR *text;
    enum field field;
    UINT32 count;
    WCHAR ch;

    pattern->count = 0;
    while ((ch = *picture))
    {
        if (ch == '\'')
        {
            for (picture++; *picture; picture++)
            {
                if (*picture == '\'' && *++picture != '\'') break;
                pattern_add(pattern, FIELD_LITERAL, picture, 1);
            }
            continue;
        }
        for (count = 1; picture[count] == ch;) count++;
        if ((text = picture_field(ch, count, hebrew, &field)))
        {
            pattern_add_string(pattern, field, text);
            picture += count;
        }
        else if (ch == MARK_LEFT || ch == MARK_RIGHT) picture++;
        else pattern_add(pattern, FIELD_LITERAL, picture++, 1);
    }
}

struct enumeration
{
    struct pattern_list *list;
    CALID calendar;
    BOOL solo;
    BOOL twelve_hours;
    BOOL matching;
};

static BOOL CALLBACK add_date_picture(WCHAR *picture, CALID calendar, LPARAM param)
{
    struct enumeration *context = (struct enumeration *)param;
    struct pattern pattern;
    enum style style;

    if (calendar != context->calendar) return TRUE;
    pattern_from_picture(picture, calendar == CAL_HEBREW, &pattern);
    style = month_style(&pattern);
    if (context->solo && style == STYLE_FULL) pattern_set(&pattern, FIELD_MONTH, L"solo.full");
    if (context->solo && style == STYLE_ABBREVIATED) pattern_set(&pattern, FIELD_MONTH, L"solo.abbreviated");
    list_add(context->list, &pattern);
    return SUCCEEDED(context->list->hr);
}

static BOOL picture_has(const WCHAR *picture, WCHAR wanted)
{
    BOOL quoted = FALSE;

    for (; *picture; picture++)
    {
        if (*picture == '\'') quoted = !quoted;
        else if (*picture == wanted && !quoted) return TRUE;
    }
    return FALSE;
}

static BOOL CALLBACK add_time_picture(WCHAR *picture, LPARAM param)
{
    struct enumeration *context = (struct enumeration *)param;
    struct pattern pattern;

    if (picture_has(picture, context->twelve_hours ? 'h' : 'H') != context->matching) return TRUE;
    pattern_from_picture(picture, FALSE, &pattern);
    if (!context->matching && !context->twelve_hours) pattern_drop(&pattern, FIELD_PERIOD);
    if (!context->matching && context->twelve_hours)
    {
        if (context->list->count) return FALSE;
        pattern_set(&pattern, FIELD_HOUR, L"integer");
        pattern_add_string(&pattern, FIELD_LITERAL, L" ");
        pattern_add_string(&pattern, FIELD_PERIOD, L"abbreviated");
    }
    list_add(context->list, &pattern);
    return SUCCEEDED(context->list->hr);
}

static void add_dates(struct pattern_list *list, const WCHAR *locale, CALID calendar, DWORD kind)
{
    struct enumeration context = { list, calendar, kind == DATE_YEARMONTH };
    UINT32 count = list->count;

    EnumDateFormatsExEx(add_date_picture, locale, kind, (LPARAM)&context);
    if (list->count != count || calendar == CAL_GREGORIAN || FAILED(list->hr)) return;
    context.calendar = CAL_GREGORIAN;
    EnumDateFormatsExEx(add_date_picture, locale, kind, (LPARAM)&context);
}

static void add_times(struct pattern_list *list, const WCHAR *locale, BOOL twelve_hours, BOOL seconds)
{
    struct enumeration context = { list, 0, FALSE, twelve_hours, TRUE };

    EnumTimeFormatsEx(add_time_picture, locale, seconds ? 0 : TIME_NOSECONDS, (LPARAM)&context);
    if (list->count || FAILED(list->hr)) return;
    context.matching = FALSE;
    EnumTimeFormatsEx(add_time_picture, locale, seconds ? 0 : TIME_NOSECONDS, (LPARAM)&context);
}

static BOOL is_language(const WCHAR *locale, const WCHAR *language)
{
    SIZE_T length = wcslen(language);

    return !wcsncmp(locale, language, length) && (!locale[length] || locale[length] == '-');
}

static void year_pattern(const WCHAR *locale, CALID calendar, enum style style, struct pattern *pattern)
{
    static const struct
    {
        const WCHAR *language;
        const WCHAR *suffix;
    } suffixes[] =
    {
        { L"ja", L"\x5e74" },
        { L"zh", L"\x5e74" },
        { L"ko", L"\xb144" },
        { L"az", L"-c\x00fc il" },
        { L"ba", L" \x0439" },
        { L"bg", L" \x0433." },
        { L"ka", L" \x10ec\x10d4\x10da\x10d8" },
        { L"kk", L" \x0436." },
        { L"ky", L"-\x0436." },
        { L"lt", L" m." },
        { L"lv", L". gada" },
        { L"ru", L" \x0433." },
        { L"sah", L" \x0441." },
        { L"tg", L" \x0441." },
        { L"tk", L" \x00fdyl." },
        { L"tt", L" \x0435\x043b" },
        { L"uk", L" \x0440." },
        { L"uz-Cyrl", L" \x0439\x0438\x043b" },
        { L"uz", L" yil" },
    };
    UINT32 i;

    if (calendar == CAL_JAPAN)
    {
        pattern_add_string(pattern, FIELD_ERA, L"abbreviated");
        pattern_add_string(pattern, FIELD_LITERAL, L" ");
    }
    pattern_add_string(pattern, FIELD_YEAR, style == STYLE_ABBREVIATED ? L"abbreviated" : L"full");
    if (!calendar)
    {
        pattern_add_string(pattern, FIELD_LITERAL, suffixes[0].suffix);
        return;
    }
    for (i = 0; i < ARRAYSIZE(suffixes); i++)
    {
        if (!is_language(locale, suffixes[i].language)) continue;
        if (style != STYLE_ABBREVIATED || suffixes[i].suffix[0] > 0x2000)
            pattern_add_string(pattern, FIELD_LITERAL, suffixes[i].suffix);
        break;
    }
}

static const WCHAR *style_text(enum style style)
{
    return style == STYLE_ABBREVIATED ? L"abbreviated" : L"full";
}

static const WCHAR *day_suffix(const WCHAR *locale)
{
    if (is_language(locale, L"ja") || is_language(locale, L"zh")) return L"\x65e5";
    return is_language(locale, L"ko") ? L"\xc77c" : NULL;
}

static void weekday_and_day(const WCHAR *locale, struct pattern *pattern)
{
    const WCHAR *suffix = day_suffix(locale);

    if (suffix)
    {
        pattern_add_string(pattern, FIELD_DAY, L"integer");
        pattern_add_string(pattern, FIELD_LITERAL, suffix);
        pattern_add_string(pattern, FIELD_LITERAL, L" (");
        pattern_add_string(pattern, FIELD_WEEKDAY, is_language(locale, L"ja") ? L"abbreviated" : L"full");
        pattern_add_string(pattern, FIELD_LITERAL, L")");
    }
    else if (is_language(locale, L"de") || is_language(locale, L"da"))
    {
        pattern_add_string(pattern, FIELD_DAY, L"integer");
        pattern_add_string(pattern, FIELD_LITERAL, L". ");
        pattern_add_string(pattern, FIELD_WEEKDAY, L"abbreviated");
    }
    else
    {
        pattern_add_string(pattern, FIELD_WEEKDAY, L"abbreviated");
        pattern_add_string(pattern, FIELD_LITERAL, L" ");
        pattern_add_string(pattern, FIELD_DAY, L"integer");
    }
}

/* The locale pictures with exactly the wanted fields. Without one in the wanted month style, the others take it. */
static void select_dates(struct pattern_list *out, const struct pattern_list *all, UINT32 mask, enum style month)
{
    UINT32 before = out->count, i;
    struct pattern pattern;

    for (i = 0; i < all->count; i++)
        if (pattern_fields(&all->items[i]) == mask && (month <= STYLE_DEFAULT || month_style(&all->items[i]) == month))
            list_add(out, &all->items[i]);
    if (out->count != before || month <= STYLE_DEFAULT || month == STYLE_NUMERIC) return;
    for (i = 0; i < all->count; i++)
    {
        if (pattern_fields(&all->items[i]) != mask || month_style(&all->items[i]) == STYLE_NUMERIC) continue;
        pattern = all->items[i];
        pattern_set(&pattern, FIELD_MONTH, style_text(month));
        list_add(out, &pattern);
    }
}

static BOOL has_year_style(const struct pattern *pattern, enum style style)
{
    INT32 index = pattern_find(pattern, FIELD_YEAR);

    return index >= 0 && !wcsncmp(pattern->tokens[index].text, style_text(style), wcslen(style_text(style)));
}

/* Of the patterns with exactly the wanted fields, keeps those in the wanted year style when there are any. */
static void prefer_year_style(struct pattern_list *list, UINT32 mask, enum style style)
{
    UINT32 i, kept = 0;
    BOOL found = FALSE;

    for (i = 0; i < list->count; i++) found |= pattern_fields(&list->items[i]) == mask && has_year_style(&list->items[i], style);
    if (!found) return;
    for (i = 0; i < list->count; i++)
        if (pattern_fields(&list->items[i]) != mask || has_year_style(&list->items[i], style)) list->items[kept++] = list->items[i];
    list->count = kept;
}

static void date_patterns(struct pattern_list *out, const struct template *template, const WCHAR *locale, CALID calendar)
{
    const enum style *styles = template->styles;
    struct pattern_list all = {0}, dropped = {0}, native = {0}, numeric = {0}, abbreviated = {0};
    enum style month = styles[FIELD_MONTH];
    UINT32 mask = 0, i, wanted;
    struct pattern pattern = {0};
    BOOL has_numeric = FALSE;
    WCHAR picture[80];

    for (i = FIELD_YEAR; i <= FIELD_WEEKDAY; i++)
        if (styles[i] != STYLE_NONE) mask |= 1u << i;

    if (template->date != WHOLE_NONE)
    {
        add_dates(out, locale, calendar, template->date == WHOLE_LONG ? DATE_LONGDATE : DATE_SHORTDATE);
        return;
    }
    switch (mask)
    {
    case 0:
        return;
    case MASK(YEAR):
        year_pattern(locale, calendar, styles[FIELD_YEAR], &pattern);
        list_add(out, &pattern);
        return;
    case MASK(MONTH):
        pattern_add_string(&pattern, FIELD_MONTH, styles[FIELD_MONTH] == STYLE_NUMERIC ? L"integer" :
                           styles[FIELD_MONTH] == STYLE_ABBREVIATED ? L"solo.abbreviated" : L"solo.full");
        list_add(out, &pattern);
        return;
    case MASK(DAY):
        pattern_add_string(&pattern, FIELD_DAY, L"integer");
        if (!calendar) pattern_add_string(&pattern, FIELD_LITERAL, L"\x65e5");
        else if (day_suffix(locale)) pattern_add_string(&pattern, FIELD_LITERAL, day_suffix(locale));
        list_add(out, &pattern);
        return;
    case MASK(WEEKDAY):
        pattern_add_string(&pattern, FIELD_WEEKDAY, template->styles[FIELD_HOUR] || template->time ?
                           style_text(styles[FIELD_WEEKDAY]) : styles[FIELD_WEEKDAY] == STYLE_ABBREVIATED ? L"solo.abbreviated" : L"solo.full");
        list_add(out, &pattern);
        return;
    case MASK(WEEKDAY) | MASK(DAY):
        weekday_and_day(locale, &pattern);
        list_add(out, &pattern);
        return;
    case MASK(YEAR) | MASK(MONTH):
        add_dates(&all, locale, calendar, DATE_YEARMONTH);
        for (i = 0; i < all.count; i++) has_numeric |= month_style(&all.items[i]) == STYLE_NUMERIC;
        for (i = 0; i < all.count; i++)
            if (month == STYLE_DEFAULT ||
                month_style(&all.items[i]) == (month == STYLE_NUMERIC && has_numeric ? STYLE_NUMERIC : STYLE_FULL))
                list_add(out, &all.items[i]);
        if (!out->count && all.count) list_add(out, &all.items[0]);
        for (i = 0; i < out->count; i++)
        {
            if (styles[FIELD_MONTH] == STYLE_ABBREVIATED) pattern_set(&out->items[i], FIELD_MONTH, L"solo.abbreviated");
            if (styles[FIELD_YEAR] == STYLE_ABBREVIATED) pattern_set(&out->items[i], FIELD_YEAR, L"abbreviated");
        }
        if (FAILED(all.hr)) out->hr = all.hr;
        list_free(&all);
        return;
    default:
        break;
    }

    if (mask & MASK(WEEKDAY) && month == STYLE_NUMERIC) month = STYLE_DEFAULT;
    add_dates(&all, locale, calendar, DATE_LONGDATE);
    add_dates(&all, locale, calendar, DATE_SHORTDATE);
    if (styles[FIELD_YEAR] > STYLE_DEFAULT) prefer_year_style(&all, mask, styles[FIELD_YEAR]);
    if (mask == (MASK(MONTH) | MASK(DAY)) && calendar != CAL_HEBREW)
    {
        if (GetLocaleInfoEx(locale, LOCALE_SMONTHDAY, picture, ARRAYSIZE(picture)))
        {
            pattern_from_picture(picture, FALSE, &pattern);
            list_add(&native, &pattern);
        }
        add_dates(&native, locale, calendar, DATE_MONTHDAY);
    }
    select_dates(out, &native, mask, month);
    if (!out->count) select_dates(out, &all, mask, month);
    if (!(mask & MASK(YEAR)))
    {
        wanted = mask | MASK(YEAR);
        for (i = 0; i < all.count; i++)
        {
            if (pattern_fields(&all.items[i]) != wanted) continue;
            pattern = all.items[i];
            pattern_drop(&pattern, FIELD_ERA);
            pattern_drop(&pattern, FIELD_YEAR);
            list_add(&dropped, &pattern);
        }
        if (!out->count)
        {
            select_dates(out, &dropped, mask, month);
            if (out->count) out->count = 1;
        }
        if (month == STYLE_ABBREVIATED && out->count) out->count = 1;
        if (mask == (MASK(MONTH) | MASK(DAY)) && month == STYLE_DEFAULT && native.count < 2)
        {
            /* The locale data has one picture only: the short date gives the numeric one. */
            select_dates(&numeric, &dropped, mask, STYLE_NUMERIC);
            if (numeric.count)
            {
                pattern_set(&numeric.items[0], FIELD_MONTH, L"integer");
                pattern_set(&numeric.items[0], FIELD_DAY, L"integer");
                list_add(out, &numeric.items[0]);
            }
            select_dates(&abbreviated, &native, mask, STYLE_ABBREVIATED);
            if (abbreviated.count) list_add(out, &abbreviated.items[0]);
        }
    }
    if (!out->count && mask & MASK(WEEKDAY))
    {
        wanted = mask & ~MASK(WEEKDAY);
        select_dates(out, wanted & MASK(YEAR) ? &all : &dropped, wanted, month);
        for (i = 0; i < out->count; i++)
        {
            UINT32 j;

            memset(&pattern, 0, sizeof(pattern));
            pattern_add_string(&pattern, FIELD_WEEKDAY, L"full");
            pattern_add_string(&pattern, FIELD_LITERAL, L", ");
            for (j = 0; j < out->items[i].count; j++)
                pattern_add_string(&pattern, out->items[i].tokens[j].field, out->items[i].tokens[j].text);
            out->items[i] = pattern;
        }
    }
    if (!out->count) select_dates(out, &native, mask, STYLE_DEFAULT);
    if (!out->count) select_dates(out, &all, mask, STYLE_DEFAULT);
    if (!out->count) select_dates(out, &dropped, mask, STYLE_DEFAULT);
    for (i = 0; i < out->count; i++)
    {
        if (styles[FIELD_YEAR] > STYLE_DEFAULT && !has_year_style(&out->items[i], styles[FIELD_YEAR]))
            pattern_set(&out->items[i], FIELD_YEAR, style_text(styles[FIELD_YEAR]));
        if (styles[FIELD_WEEKDAY] > STYLE_DEFAULT) pattern_set(&out->items[i], FIELD_WEEKDAY, style_text(styles[FIELD_WEEKDAY]));
    }
    if (FAILED(all.hr)) out->hr = all.hr;
    if (FAILED(dropped.hr)) out->hr = dropped.hr;
    if (FAILED(native.hr)) out->hr = native.hr;
    list_free(&all);
    list_free(&dropped);
    list_free(&native);
    list_free(&numeric);
    list_free(&abbreviated);
}

static void time_patterns(struct pattern_list *out, const struct template *template, const WCHAR *locale, BOOL twelve_hours)
{
    BOOL hour_only = !template->time && !template->styles[FIELD_MINUTE];
    struct pattern_list all = {0};
    struct pattern pattern;
    INT32 index;
    UINT32 i;

    if (!template->time && !template->styles[FIELD_HOUR])
    {
        if (!template->styles[FIELD_ZONE]) return;
        pattern.count = 0;
        pattern_add_string(&pattern, FIELD_ZONE, style_text(template->styles[FIELD_ZONE] == STYLE_FULL ? STYLE_FULL : STYLE_ABBREVIATED));
        list_add(out, &pattern);
        return;
    }

    add_times(&all, locale, twelve_hours, template->time ? template->time == WHOLE_LONG : template->styles[FIELD_SECOND]);
    for (i = 0; i < all.count; i++)
    {
        pattern = all.items[i];
        if (hour_only && (index = pattern_find(&pattern, FIELD_MINUTE)) >= 0)
        {
            if (twelve_hours)
            {
                pattern_remove(&pattern, index);
                while (index && pattern.tokens[index - 1].field == FIELD_LITERAL) pattern_remove(&pattern, --index);
            }
            else wcscpy(pattern.tokens[index].text, HOUR_MINUTES);
        }
        if (template->styles[FIELD_ZONE])
        {
            if (pattern.count < MAX_TOKENS)
            {
                pattern.tokens[pattern.count].field = FIELD_LITERAL;
                wcscpy(pattern.tokens[pattern.count++].text, L" ");
            }
            pattern_add_string(&pattern, FIELD_ZONE, style_text(template->styles[FIELD_ZONE] == STYLE_FULL ? STYLE_FULL : STYLE_ABBREVIATED));
        }
        list_add(out, &pattern);
    }
    if (FAILED(all.hr)) out->hr = all.hr;
    list_free(&all);
}

static BOOL locale_is_right_to_left(const WCHAR *locale)
{
    DWORD layout = 0;

    GetLocaleInfoEx(locale, LOCALE_IREADINGLAYOUT | LOCALE_RETURN_NUMBER, (WCHAR *)&layout, sizeof(layout) / sizeof(WCHAR));
    return layout == 1;
}

static BOOL pattern_has_name(const struct pattern *pattern)
{
    return pattern_find(pattern, FIELD_WEEKDAY) >= 0 || (pattern_find(pattern, FIELD_MONTH) >= 0 && month_style(pattern) != STYLE_NUMERIC);
}

static WCHAR pattern_mark(const struct pattern *pattern, const WCHAR *locale, CALID calendar)
{
    INT32 zone = pattern_find(pattern, FIELD_ZONE);

    if (calendar == CAL_HEBREW && pattern_fields(pattern) & MASK_DATE) return MARK_RIGHT;
    if (!locale_is_right_to_left(locale)) return MARK_LEFT;
    if (zone >= 0 && !wcscmp(pattern->tokens[zone].text, L"full")) return MARK_RIGHT;
    if (!(pattern_fields(pattern) & MASK_DATE)) return MARK_LEFT;
    return !is_language(locale, L"he") || pattern_has_name(pattern) ? MARK_RIGHT : MARK_LEFT;
}

static void append_pattern(struct string_buffer *out, const struct pattern *pattern, WCHAR mark)
{
    UINT32 i;

    for (i = 0; i < pattern->count; i++)
    {
        buffer_append_char(out, mark);
        if (pattern->tokens[i].field == FIELD_LITERAL || !wcscmp(pattern->tokens[i].text, HOUR_MINUTES))
        {
            buffer_append_string(out, pattern->tokens[i].text);
            continue;
        }
        buffer_append_char(out, '{');
        buffer_append_string(out, field_names[pattern->tokens[i].field]);
        buffer_append_char(out, '.');
        buffer_append_string(out, pattern->tokens[i].text);
        buffer_append_char(out, '}');
    }
}

static HRESULT build_patterns(struct datetime_formatter *impl, const WCHAR *system, BOOL twelve_hours)
{
    struct pattern_list dates = {0}, times = {0};
    WCHAR locale[LOCALE_NAME_MAX_LENGTH];
    const struct template *template = &impl->template;
    struct string_buffer text = {0};
    BOOL has_date, has_time;
    UINT32 i, j, total;
    HRESULT hr = S_OK;
    CALID calendar;

    has_date = template->date || template->styles[FIELD_YEAR] || template->styles[FIELD_MONTH] ||
               template->styles[FIELD_DAY] || template->styles[FIELD_WEEKDAY];
    has_time = template->time || template->styles[FIELD_HOUR] || template->styles[FIELD_ZONE];
    assert(has_date || has_time);

    if (!calendar_get_names(system, impl->languages->locale, locale, &calendar) &&
        (template->date || (template->styles[FIELD_YEAR] && template->styles[FIELD_MONTH]) ||
         (template->styles[FIELD_MONTH] && template->styles[FIELD_DAY]))) return E_INVALIDARG;

    if (has_date) date_patterns(&dates, template, locale, calendar);
    if (has_time) time_patterns(&times, template, impl->languages->locale, twelve_hours);
    if (FAILED(dates.hr)) hr = dates.hr;
    if (FAILED(times.hr)) hr = times.hr;
    if (SUCCEEDED(hr) && ((has_date && !dates.count) || (has_time && !times.count))) hr = E_FAIL;

    if (SUCCEEDED(hr))
    {
        total = (has_date ? dates.count : 1) * (has_time ? times.count : 1);
        if (!(impl->patterns = calloc(total, sizeof(*impl->patterns)))) hr = E_OUTOFMEMORY;
    }
    for (i = 0; SUCCEEDED(hr) && i < (has_date ? dates.count : 1); i++)
    {
        for (j = 0; SUCCEEDED(hr) && j < (has_time ? times.count : 1); j++)
        {
            memset(&text, 0, sizeof(text));
            if (has_date) append_pattern(&text, &dates.items[i], pattern_mark(&dates.items[i], locale, calendar));
            if (has_date && has_time)
            {
                buffer_append_char(&text, pattern_mark(&dates.items[i], locale, calendar));
                buffer_append_char(&text, ' ');
            }
            if (has_time) append_pattern(&text, &times.items[j], pattern_mark(&times.items[j], impl->languages->locale, CAL_GREGORIAN));
            if (SUCCEEDED(hr = buffer_to_hstring(&text, &impl->patterns[impl->pattern_count]))) impl->pattern_count++;
        }
    }
    list_free(&dates);
    list_free(&times);
    return hr;
}

static BOOL template_is_valid(const struct template *template)
{
    static const UINT8 dates[] =
    {
        0,
        MASK(YEAR), MASK(MONTH), MASK(YEAR) | MASK(MONTH), MASK(DAY),
        MASK(MONTH) | MASK(DAY), MASK(YEAR) | MASK(MONTH) | MASK(DAY),
        MASK(WEEKDAY), MASK(WEEKDAY) | MASK(DAY), MASK(WEEKDAY) | MASK(MONTH) | MASK(DAY), MASK_DATE,
    };
    const enum style *styles = template->styles;
    UINT32 mask = 0, i;
    BOOL has_time;

    if ((styles[FIELD_MINUTE] && !styles[FIELD_HOUR]) || (styles[FIELD_SECOND] && !styles[FIELD_MINUTE])) return FALSE;
    if (template->time && styles[FIELD_HOUR]) return FALSE;
    for (i = FIELD_YEAR; i <= FIELD_WEEKDAY; i++)
        if (styles[i]) mask |= 1u << i;
    if (template->date && mask) return FALSE;
    has_time = template->time || styles[FIELD_HOUR];
    if (styles[FIELD_ZONE] && !has_time && (mask || template->date)) return FALSE;

    for (i = 0; i < ARRAYSIZE(dates); i++)
        if (dates[i] == mask) break;
    if (i == ARRAYSIZE(dates)) return FALSE;
    if (mask && has_time && i < 5) return FALSE;
    return mask || template->date || has_time || styles[FIELD_ZONE];
}

static BOOL template_add_word(struct template *template, const WCHAR *word, SIZE_T length)
{
    static const struct
    {
        const WCHAR *name;
        BOOL time;
        enum whole whole;
    } wholes[] =
    {
        { L"shortdate", FALSE, WHOLE_SHORT },
        { L"longdate",  FALSE, WHOLE_LONG },
        { L"shorttime", TRUE,  WHOLE_SHORT },
        { L"longtime",  TRUE,  WHOLE_LONG },
    };
    enum whole *whole;
    enum style style;
    SIZE_T size;
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(wholes); i++)
    {
        if (wcslen(wholes[i].name) != length || wcsncmp(wholes[i].name, word, length)) continue;
        whole = wholes[i].time ? &template->time : &template->date;
        if (*whole) return FALSE;
        *whole = wholes[i].whole;
        return TRUE;
    }

    for (i = FIELD_YEAR; i <= FIELD_ZONE; i++)
    {
        size = wcslen(field_names[i]);
        if (length < size || wcsncmp(field_names[i], word, size)) continue;
        if (length != size && word[size] != '.') continue;
        if (template->styles[i]) return FALSE;
        if (length == size)
        {
            template->styles[i] = STYLE_DEFAULT;
            return TRUE;
        }
        for (style = STYLE_ABBREVIATED; style <= STYLE_NUMERIC; style++)
        {
            if (wcslen(style_names[style]) != length - size || wcsncmp(style_names[style], word + size, length - size)) continue;
            if (style == STYLE_NUMERIC && i != FIELD_MONTH) return FALSE;
            if (i != FIELD_YEAR && i != FIELD_MONTH && i != FIELD_WEEKDAY && i != FIELD_ZONE) return FALSE;
            template->styles[i] = style;
            return TRUE;
        }
        return FALSE;
    }
    return FALSE;
}

static BOOL template_parse(struct template *template, const WCHAR *text)
{
    const WCHAR *end;

    memset(template, 0, sizeof(*template));
    while (*text)
    {
        for (end = text; *end && *end != ' ';) end++;
        if (end != text && !template_add_word(template, text, end - text)) return FALSE;
        text = *end ? end + 1 : end;
    }
    return template_is_valid(template);
}

static void append_word(struct string_buffer *out, const WCHAR *word, const WCHAR *suffix)
{
    if (out->length) buffer_append_char(out, ' ');
    buffer_append_string(out, word);
    buffer_append_string(out, suffix);
}

static HRESULT template_to_string(const struct template *template, HSTRING *out)
{
    struct string_buffer text = {0};
    UINT32 i;

    if (template->date) append_word(&text, template->date == WHOLE_LONG ? L"longdate" : L"shortdate", L"");
    for (i = FIELD_YEAR; i <= FIELD_WEEKDAY; i++)
        if (template->styles[i]) append_word(&text, field_names[i], style_names[template->styles[i]]);
    if (template->time) append_word(&text, template->time == WHOLE_LONG ? L"longtime" : L"shorttime", L"");
    for (i = FIELD_HOUR; i <= FIELD_ZONE; i++)
        if (template->styles[i]) append_word(&text, field_names[i], style_names[template->styles[i]]);
    return buffer_to_hstring(&text, out);
}

static const struct element
{
    enum field field;
    BOOL solo;
    enum style style;
    BOOL sized;
    const WCHAR *name;
} elements[] =
{
    { FIELD_ERA,     FALSE, STYLE_ABBREVIATED, TRUE,  L"era.abbreviated" },
    { FIELD_YEAR,    FALSE, STYLE_FULL,        TRUE,  L"year.full" },
    { FIELD_YEAR,    FALSE, STYLE_ABBREVIATED, TRUE,  L"year.abbreviated" },
    { FIELD_MONTH,   FALSE, STYLE_FULL,        FALSE, L"month.full" },
    { FIELD_MONTH,   FALSE, STYLE_ABBREVIATED, TRUE,  L"month.abbreviated" },
    { FIELD_MONTH,   TRUE,  STYLE_FULL,        FALSE, L"month.solo.full" },
    { FIELD_MONTH,   TRUE,  STYLE_ABBREVIATED, TRUE,  L"month.solo.abbreviated" },
    { FIELD_MONTH,   FALSE, STYLE_NUMERIC,     TRUE,  L"month.integer" },
    { FIELD_DAY,     FALSE, STYLE_NUMERIC,     TRUE,  L"day.integer" },
    { FIELD_WEEKDAY, FALSE, STYLE_FULL,        FALSE, L"dayofweek.full" },
    { FIELD_WEEKDAY, FALSE, STYLE_ABBREVIATED, TRUE,  L"dayofweek.abbreviated" },
    { FIELD_WEEKDAY, TRUE,  STYLE_FULL,        FALSE, L"dayofweek.solo.full" },
    { FIELD_WEEKDAY, TRUE,  STYLE_ABBREVIATED, TRUE,  L"dayofweek.solo.abbreviated" },
    { FIELD_HOUR,    FALSE, STYLE_NUMERIC,     TRUE,  L"hour.integer" },
    { FIELD_MINUTE,  FALSE, STYLE_NUMERIC,     TRUE,  L"minute.integer" },
    { FIELD_SECOND,  FALSE, STYLE_NUMERIC,     TRUE,  L"second.integer" },
    { FIELD_PERIOD,  FALSE, STYLE_ABBREVIATED, TRUE,  L"period.abbreviated" },
    { FIELD_ZONE,    FALSE, STYLE_FULL,        FALSE, L"timezone.full" },
    { FIELD_ZONE,    FALSE, STYLE_ABBREVIATED, TRUE,  L"timezone.abbreviated" },
};

/* Reads the element behind an opening brace and returns what follows its closing brace. */
static const WCHAR *element_parse(const WCHAR *text, const struct element **element, INT32 *size)
{
    const WCHAR *end = text;
    UINT32 i;

    while (*end && *end != '}' && *end != '(') end++;
    for (i = 0; i < ARRAYSIZE(elements); i++)
        if (wcslen(elements[i].name) == (SIZE_T)(end - text) && !wcsncmp(elements[i].name, text, end - text)) break;
    if (i == ARRAYSIZE(elements)) return NULL;

    *element = &elements[i];
    *size = 0;
    if (*end == '(')
    {
        if (!elements[i].sized || end[1] < '1' || end[1] > '9' || end[2] != ')') return NULL;
        *size = end[1] - '0';
        end += 3;
    }
    return *end == '}' ? end + 1 : NULL;
}

static BOOL pattern_is_valid(const WCHAR *text)
{
    const struct element *element;
    BOOL found = FALSE;
    INT32 size;

    while (*text)
    {
        if (*text == '}') return FALSE;
        if (*text != '{')
        {
            text++;
            continue;
        }
        if (!wcsncmp(text, L"{openbrace}", 11)) text += 11;
        else if (!wcsncmp(text, L"{closebrace}", 12)) text += 12;
        else if (!(text = element_parse(text + 1, &element, &size))) return FALSE;
        else found = TRUE;
    }
    return found;
}

static HRESULT element_format(ICalendar *calendar, const struct element *element, INT32 size, HSTRING *out)
{
    INT32 ideal = element->style == STYLE_FULL ? CALENDAR_NAME_FULL : size ? size : CALENDAR_NAME_ABBREVIATED, value;
    ITimeZoneOnCalendar *zone;
    HRESULT hr;

    switch (element->field)
    {
    case FIELD_ERA:
        return calendar_name(calendar, CALENDAR_ERA, size ? size : CALENDAR_NAME_FULL, out);
    case FIELD_YEAR:
        if (element->style == STYLE_FULL) return ICalendar_YearAsPaddedString(calendar, max(size, 1), out);
        if (FAILED(hr = ICalendar_get_Year(calendar, &value))) return hr;
        return ICalendar_YearAsTruncatedString(calendar, size ? size : value < 10 ? 1 : 2, out);
    case FIELD_MONTH:
        if (element->style == STYLE_NUMERIC) return ICalendar_MonthAsPaddedNumericString(calendar, max(size, 1), out);
        return calendar_name(calendar, element->solo ? CALENDAR_SOLO_MONTH : CALENDAR_MONTH, ideal, out);
    case FIELD_DAY:
        return ICalendar_DayAsPaddedString(calendar, max(size, 1), out);
    case FIELD_WEEKDAY:
        return calendar_name(calendar, CALENDAR_WEEKDAY, ideal, out);
    case FIELD_HOUR:
        if (FAILED(hr = ICalendar_get_Hour(calendar, &value))) return hr;
        return calendar_digits(calendar, value, max(size, 1), out);
    case FIELD_MINUTE:
        if (FAILED(hr = ICalendar_get_Minute(calendar, &value))) return hr;
        return calendar_digits(calendar, value, max(size, 1), out);
    case FIELD_SECOND:
        if (FAILED(hr = ICalendar_get_Second(calendar, &value))) return hr;
        return calendar_digits(calendar, value, max(size, 1), out);
    case FIELD_PERIOD:
        return calendar_name(calendar, CALENDAR_PERIOD, size ? size : CALENDAR_NAME_FULL, out);
    case FIELD_ZONE:
        if (FAILED(hr = ICalendar_QueryInterface(calendar, &IID_ITimeZoneOnCalendar, (void **)&zone))) return hr;
        if (element->style == STYLE_FULL) hr = ITimeZoneOnCalendar_TimeZoneAsFullString(zone, out);
        else hr = ITimeZoneOnCalendar_TimeZoneAsString(zone, size ? size : 3, out);
        ITimeZoneOnCalendar_Release(zone);
        return hr;
    default:
        assert(0);
        return E_UNEXPECTED;
    }
}

static HRESULT format_date(struct datetime_formatter *impl, DateTime value, const HSTRING *zone_name, HSTRING *result)
{
    struct string_buffer text = {0};
    const struct element *element;
    ITimeZoneOnCalendar *zone;
    const WCHAR *p, *raw;
    ICalendar *calendar;
    HSTRING part;
    UINT32 length;
    INT32 size;
    HRESULT hr;

    *result = NULL;
    if (FAILED(hr = ICalendar_Clone(impl->calendar, &calendar))) return hr;
    if (zone_name && SUCCEEDED(hr = ICalendar_QueryInterface(calendar, &IID_ITimeZoneOnCalendar, (void **)&zone)))
    {
        hr = ITimeZoneOnCalendar_ChangeTimeZone(zone, *zone_name);
        ITimeZoneOnCalendar_Release(zone);
    }
    if (SUCCEEDED(hr) && SUCCEEDED(hr = string_to_hstring(impl->numerals->name, &part)))
    {
        hr = ICalendar_put_NumeralSystem(calendar, part);
        WindowsDeleteString(part);
    }
    if (SUCCEEDED(hr)) hr = ICalendar_SetDateTime(calendar, value);

    assert(impl->pattern_count != 0);
    p = WindowsGetStringRawBuffer(impl->patterns[0], NULL);
    while (SUCCEEDED(hr) && *p)
    {
        if (*p != '{')
        {
            buffer_append_char(&text, *p++);
            continue;
        }
        if (!wcsncmp(p, L"{openbrace}", 11))
        {
            buffer_append_char(&text, '{');
            p += 11;
            continue;
        }
        if (!wcsncmp(p, L"{closebrace}", 12))
        {
            buffer_append_char(&text, '}');
            p += 12;
            continue;
        }
        p = element_parse(p + 1, &element, &size);
        assert(p != NULL);
        if (FAILED(hr = element_format(calendar, element, size, &part))) break;
        raw = WindowsGetStringRawBuffer(part, &length);
        buffer_append(&text, raw, length);
        WindowsDeleteString(part);
    }
    ICalendar_Release(calendar);
    if (FAILED(hr) && SUCCEEDED(text.hr)) text.hr = hr;
    return buffer_to_hstring(&text, result);
}

static inline struct datetime_formatter *impl_from_IDateTimeFormatter(IDateTimeFormatter *iface)
{
    return CONTAINING_RECORD(iface, struct datetime_formatter, IDateTimeFormatter_iface);
}

static HRESULT WINAPI formatter_QueryInterface(IDateTimeFormatter *iface, REFIID iid, void **out)
{
    struct datetime_formatter *impl = impl_from_IDateTimeFormatter(iface);

    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable) ||
        IsEqualGUID(iid, &IID_IAgileObject) || IsEqualGUID(iid, &IID_IDateTimeFormatter))
        *out = &impl->IDateTimeFormatter_iface;
    else if (IsEqualGUID(iid, &IID_IDateTimeFormatter2))
        *out = &impl->IDateTimeFormatter2_iface;
    else
    {
        FIXME("%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid(iid));
        *out = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&impl->ref);
    return S_OK;
}

static ULONG WINAPI formatter_AddRef(IDateTimeFormatter *iface)
{
    LONG ref = InterlockedIncrement(&impl_from_IDateTimeFormatter(iface)->ref);

    assert(ref > 1);
    return ref;
}

static ULONG WINAPI formatter_Release(IDateTimeFormatter *iface)
{
    struct datetime_formatter *impl = impl_from_IDateTimeFormatter(iface);
    LONG ref = InterlockedDecrement(&impl->ref);
    UINT32 i;

    assert(ref >= 0);
    if (!ref)
    {
        for (i = 0; i < impl->pattern_count; i++) WindowsDeleteString(impl->patterns[i]);
        free(impl->patterns);
        if (impl->calendar) ICalendar_Release(impl->calendar);
        WindowsDeleteString(impl->template_text);
        WindowsDeleteString(impl->region);
        language_list_release(impl->languages);
        free(impl);
    }
    return ref;
}

DEFINE_INSPECTABLE_INFO(formatter, IDateTimeFormatter, RuntimeClass_Windows_Globalization_DateTimeFormatting_DateTimeFormatter)

static HRESULT WINAPI formatter_get_Languages(IDateTimeFormatter *iface, IVectorView_HSTRING **value)
{
    return language_list_get_view(impl_from_IDateTimeFormatter(iface)->languages, value);
}

static HRESULT WINAPI formatter_get_GeographicRegion(IDateTimeFormatter *iface, HSTRING *value)
{
    return WindowsDuplicateString(impl_from_IDateTimeFormatter(iface)->region, value);
}

static HRESULT WINAPI formatter_get_Calendar(IDateTimeFormatter *iface, HSTRING *value)
{
    return ICalendar_GetCalendarSystem(impl_from_IDateTimeFormatter(iface)->calendar, value);
}

static HRESULT WINAPI formatter_get_Clock(IDateTimeFormatter *iface, HSTRING *value)
{
    return ICalendar_GetClock(impl_from_IDateTimeFormatter(iface)->calendar, value);
}

static HRESULT WINAPI formatter_get_NumeralSystem(IDateTimeFormatter *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_IDateTimeFormatter(iface)->numerals->name, value);
}

static HRESULT WINAPI formatter_put_NumeralSystem(IDateTimeFormatter *iface, HSTRING value)
{
    const struct numeral_system *numerals = numeral_system_find(value);

    if (!numerals) return E_INVALIDARG;
    impl_from_IDateTimeFormatter(iface)->numerals = numerals;
    return S_OK;
}

static HRESULT WINAPI formatter_get_Patterns(IDateTimeFormatter *iface, IVectorView_HSTRING **value)
{
    struct datetime_formatter *impl = impl_from_IDateTimeFormatter(iface);

    return hstring_vector_create_copy(impl->patterns, impl->pattern_count, value);
}

static HRESULT WINAPI formatter_get_Template(IDateTimeFormatter *iface, HSTRING *value)
{
    return WindowsDuplicateString(impl_from_IDateTimeFormatter(iface)->template_text, value);
}

static HRESULT WINAPI formatter_Format(IDateTimeFormatter *iface, DateTime value, HSTRING *result)
{
    return format_date(impl_from_IDateTimeFormatter(iface), value, NULL, result);
}

#define DEFINE_INCLUDE(name, field)                                                                 \
    static HRESULT WINAPI formatter_get_Include##name(IDateTimeFormatter *iface, name##Format *value) \
    {                                                                                               \
        *value = (name##Format)impl_from_IDateTimeFormatter(iface)->template.styles[field];         \
        return S_OK;                                                                                \
    }

DEFINE_INCLUDE(Year, FIELD_YEAR)
DEFINE_INCLUDE(Month, FIELD_MONTH)
DEFINE_INCLUDE(DayOfWeek, FIELD_WEEKDAY)
DEFINE_INCLUDE(Day, FIELD_DAY)
DEFINE_INCLUDE(Hour, FIELD_HOUR)
DEFINE_INCLUDE(Minute, FIELD_MINUTE)
DEFINE_INCLUDE(Second, FIELD_SECOND)

static HRESULT WINAPI formatter_get_ResolvedLanguage(IDateTimeFormatter *iface, HSTRING *value)
{
    return string_to_hstring(impl_from_IDateTimeFormatter(iface)->languages->resolved, value);
}

static HRESULT WINAPI formatter_get_ResolvedGeographicRegion(IDateTimeFormatter *iface, HSTRING *value)
{
    return string_to_hstring(L"ZZ", value);
}

static const struct IDateTimeFormatterVtbl formatter_vtbl =
{
    formatter_QueryInterface, formatter_AddRef, formatter_Release,
    formatter_GetIids, formatter_GetRuntimeClassName, formatter_GetTrustLevel,
    formatter_get_Languages, formatter_get_GeographicRegion, formatter_get_Calendar, formatter_get_Clock,
    formatter_get_NumeralSystem, formatter_put_NumeralSystem, formatter_get_Patterns, formatter_get_Template,
    formatter_Format,
    formatter_get_IncludeYear, formatter_get_IncludeMonth, formatter_get_IncludeDayOfWeek, formatter_get_IncludeDay,
    formatter_get_IncludeHour, formatter_get_IncludeMinute, formatter_get_IncludeSecond,
    formatter_get_ResolvedLanguage, formatter_get_ResolvedGeographicRegion,
};

DEFINE_IINSPECTABLE(formatter2, IDateTimeFormatter2, struct datetime_formatter, IDateTimeFormatter_iface)

static HRESULT WINAPI formatter2_FormatUsingTimeZone(IDateTimeFormatter2 *iface, DateTime value, HSTRING zone, HSTRING *result)
{
    return format_date(impl_from_IDateTimeFormatter2(iface), value, &zone, result);
}

static const struct IDateTimeFormatter2Vtbl formatter2_vtbl =
{
    formatter2_QueryInterface, formatter2_AddRef, formatter2_Release,
    formatter2_GetIids, formatter2_GetRuntimeClassName, formatter2_GetTrustLevel,
    formatter2_FormatUsingTimeZone,
};

static HRESULT formatter_create(const WCHAR *text, const struct template *template, struct language_list *languages,
                                HSTRING region, const WCHAR *system, const WCHAR *clock, IDateTimeFormatter **out)
{
    struct datetime_formatter *impl;
    HRESULT hr;

    *out = NULL;
    if (!(impl = calloc(1, sizeof(*impl)))) return E_OUTOFMEMORY;
    impl->IDateTimeFormatter_iface.lpVtbl = &formatter_vtbl;
    impl->IDateTimeFormatter2_iface.lpVtbl = &formatter2_vtbl;
    impl->ref = 1;
    impl->languages = language_list_addref(languages);
    impl->numerals = languages->numerals;

    hr = WindowsDuplicateString(region, &impl->region);
    if (SUCCEEDED(hr)) hr = calendar_create(languages, NULL, system, clock, NULL, &impl->calendar);
    if (SUCCEEDED(hr) && template)
    {
        impl->template = *template;
        if (!template_is_valid(template)) hr = E_INVALIDARG;
        if (SUCCEEDED(hr)) hr = template_to_string(template, &impl->template_text);
        if (SUCCEEDED(hr)) hr = build_patterns(impl, system, clock[0] == '1');
    }
    else if (SUCCEEDED(hr) && wcschr(text, '{'))
    {
        if (!pattern_is_valid(text)) hr = E_INVALIDARG;
        else if (!(impl->patterns = calloc(1, sizeof(*impl->patterns)))) hr = E_OUTOFMEMORY;
        else if (SUCCEEDED(hr = string_to_hstring(text, &impl->patterns[0]))) impl->pattern_count = 1;
    }
    else if (SUCCEEDED(hr))
    {
        if (!template_parse(&impl->template, text)) hr = E_INVALIDARG;
        if (SUCCEEDED(hr)) hr = template_to_string(&impl->template, &impl->template_text);
        if (SUCCEEDED(hr)) hr = build_patterns(impl, system, clock[0] == '1');
    }
    if (FAILED(hr))
    {
        IDateTimeFormatter_Release(&impl->IDateTimeFormatter_iface);
        return hr;
    }
    *out = &impl->IDateTimeFormatter_iface;
    return S_OK;
}

static HRESULT formatter_create_defaults(const WCHAR *text, const struct template *template, struct language_list *languages,
                                         IDateTimeFormatter **out)
{
    const WCHAR *system;
    HSTRING region;
    HRESULT hr;

    *out = NULL;
    if (FAILED(hr = calendar_default_system(languages->locale, &system))) return hr;
    if (FAILED(hr = string_to_hstring(L"ZZ", &region))) return hr;
    hr = formatter_create(text, template, languages, region, system, calendar_default_clock(languages->locale), out);
    WindowsDeleteString(region);
    return hr;
}

static HRESULT formatter_create_for(const WCHAR *text, const struct template *template, IIterable_HSTRING *tags,
                                    BOOL default_languages, IDateTimeFormatter **out)
{
    struct language_list *languages;
    HRESULT hr;

    *out = NULL;
    if (FAILED(hr = default_languages ? language_list_create_default(&languages) : language_list_create(tags, &languages))) return hr;
    hr = formatter_create_defaults(text, template, languages, out);
    language_list_release(languages);
    return hr;
}

static HRESULT formatter_create_context(const WCHAR *text, const struct template *template, IIterable_HSTRING *tags,
                                        HSTRING region, HSTRING calendar, HSTRING clock, IDateTimeFormatter **out)
{
    struct language_list *languages;
    HRESULT hr;

    *out = NULL;
    if (!tags) return E_POINTER;
    if (!geographic_region_is_valid(region)) return E_INVALIDARG;
    if (FAILED(hr = language_list_create(tags, &languages))) return hr;
    hr = formatter_create(text, template, languages, region, WindowsGetStringRawBuffer(calendar, NULL),
                          WindowsGetStringRawBuffer(clock, NULL), out);
    language_list_release(languages);
    return hr;
}

static BOOL template_from_formats(struct template *template, YearFormat year, MonthFormat month, DayFormat day,
                                  DayOfWeekFormat weekday, HourFormat hour, MinuteFormat minute, SecondFormat second)
{
    memset(template, 0, sizeof(*template));
    if (year < YearFormat_None || year > YearFormat_Full || month < MonthFormat_None || month > MonthFormat_Numeric ||
        day < DayFormat_None || day > DayFormat_Default || weekday < DayOfWeekFormat_None || weekday > DayOfWeekFormat_Full ||
        hour < HourFormat_None || hour > HourFormat_Default || minute < MinuteFormat_None || minute > MinuteFormat_Default ||
        second < SecondFormat_None || second > SecondFormat_Default) return FALSE;
    template->styles[FIELD_YEAR] = (enum style)year;
    template->styles[FIELD_MONTH] = (enum style)month;
    template->styles[FIELD_DAY] = (enum style)day;
    template->styles[FIELD_WEEKDAY] = (enum style)weekday;
    template->styles[FIELD_HOUR] = (enum style)hour;
    template->styles[FIELD_MINUTE] = (enum style)minute;
    template->styles[FIELD_SECOND] = (enum style)second;
    return TRUE;
}

static IDateTimeFormatterFactory formatter_factory_iface;
static IDateTimeFormatterStatics formatter_statics_iface;

static void *formatter_factory_query(REFIID iid)
{
    if (IsEqualGUID(iid, &IID_IDateTimeFormatterFactory)) return &formatter_factory_iface;
    if (IsEqualGUID(iid, &IID_IDateTimeFormatterStatics)) return &formatter_statics_iface;
    return NULL;
}

DEFINE_STATIC_FACTORY(activation, RuntimeClass_Windows_Globalization_DateTimeFormatting_DateTimeFormatter, formatter_factory_query)

static HRESULT WINAPI activation_ActivateInstance(IActivationFactory *iface, IInspectable **out)
{
    *out = NULL;
    return E_NOTIMPL;
}

static const struct IActivationFactoryVtbl activation_vtbl = { FACTORY_VTBL(activation), activation_ActivateInstance };
static IActivationFactory activation_iface = { &activation_vtbl };
IActivationFactory *datetime_formatter_factory = &activation_iface;

DEFINE_FACTORY_INTERFACE(factory, IDateTimeFormatterFactory, &activation_iface)

static HRESULT WINAPI factory_CreateDateTimeFormatter(IDateTimeFormatterFactory *iface, HSTRING text, IDateTimeFormatter **out)
{
    return formatter_create_for(WindowsGetStringRawBuffer(text, NULL), NULL, NULL, TRUE, out);
}

static HRESULT WINAPI factory_CreateDateTimeFormatterLanguages(IDateTimeFormatterFactory *iface, HSTRING text,
                                                               IIterable_HSTRING *languages, IDateTimeFormatter **out)
{
    return formatter_create_for(WindowsGetStringRawBuffer(text, NULL), NULL, languages, FALSE, out);
}

static HRESULT WINAPI factory_CreateDateTimeFormatterContext(IDateTimeFormatterFactory *iface, HSTRING text,
                                                             IIterable_HSTRING *languages, HSTRING region,
                                                             HSTRING calendar, HSTRING clock, IDateTimeFormatter **out)
{
    return formatter_create_context(WindowsGetStringRawBuffer(text, NULL), NULL, languages, region, calendar, clock, out);
}

static HRESULT WINAPI factory_CreateDateTimeFormatterDate(IDateTimeFormatterFactory *iface, YearFormat year, MonthFormat month,
                                                          DayFormat day, DayOfWeekFormat weekday, IDateTimeFormatter **out)
{
    struct template template;

    *out = NULL;
    if (!template_from_formats(&template, year, month, day, weekday, HourFormat_None, MinuteFormat_None, SecondFormat_None))
        return E_INVALIDARG;
    return formatter_create_for(NULL, &template, NULL, TRUE, out);
}

static HRESULT WINAPI factory_CreateDateTimeFormatterTime(IDateTimeFormatterFactory *iface, HourFormat hour, MinuteFormat minute,
                                                          SecondFormat second, IDateTimeFormatter **out)
{
    struct template template;

    *out = NULL;
    if (!template_from_formats(&template, YearFormat_None, MonthFormat_None, DayFormat_None, DayOfWeekFormat_None, hour,
                               minute, second)) return E_INVALIDARG;
    return formatter_create_for(NULL, &template, NULL, TRUE, out);
}

static HRESULT WINAPI factory_CreateDateTimeFormatterDateTimeLanguages(IDateTimeFormatterFactory *iface, YearFormat year,
                                                                       MonthFormat month, DayFormat day, DayOfWeekFormat weekday,
                                                                       HourFormat hour, MinuteFormat minute, SecondFormat second,
                                                                       IIterable_HSTRING *languages, IDateTimeFormatter **out)
{
    struct template template;

    *out = NULL;
    if (!template_from_formats(&template, year, month, day, weekday, hour, minute, second)) return E_INVALIDARG;
    return formatter_create_for(NULL, &template, languages, FALSE, out);
}

static HRESULT WINAPI factory_CreateDateTimeFormatterDateTimeContext(IDateTimeFormatterFactory *iface, YearFormat year,
                                                                     MonthFormat month, DayFormat day, DayOfWeekFormat weekday,
                                                                     HourFormat hour, MinuteFormat minute, SecondFormat second,
                                                                     IIterable_HSTRING *languages, HSTRING region,
                                                                     HSTRING calendar, HSTRING clock, IDateTimeFormatter **out)
{
    struct template template;

    *out = NULL;
    if (!template_from_formats(&template, year, month, day, weekday, hour, minute, second)) return E_INVALIDARG;
    return formatter_create_context(NULL, &template, languages, region, calendar, clock, out);
}

static const struct IDateTimeFormatterFactoryVtbl factory_vtbl =
{
    FACTORY_VTBL(factory), factory_CreateDateTimeFormatter, factory_CreateDateTimeFormatterLanguages,
    factory_CreateDateTimeFormatterContext, factory_CreateDateTimeFormatterDate, factory_CreateDateTimeFormatterTime,
    factory_CreateDateTimeFormatterDateTimeLanguages, factory_CreateDateTimeFormatterDateTimeContext,
};

static IDateTimeFormatterFactory formatter_factory_iface = { &factory_vtbl };

DEFINE_FACTORY_INTERFACE(statics, IDateTimeFormatterStatics, &activation_iface)

static HRESULT WINAPI statics_get_LongDate(IDateTimeFormatterStatics *iface, IDateTimeFormatter **value)
{
    return formatter_create_for(L"longdate", NULL, NULL, TRUE, value);
}

static HRESULT WINAPI statics_get_LongTime(IDateTimeFormatterStatics *iface, IDateTimeFormatter **value)
{
    return formatter_create_for(L"longtime", NULL, NULL, TRUE, value);
}

static HRESULT WINAPI statics_get_ShortDate(IDateTimeFormatterStatics *iface, IDateTimeFormatter **value)
{
    return formatter_create_for(L"shortdate", NULL, NULL, TRUE, value);
}

static HRESULT WINAPI statics_get_ShortTime(IDateTimeFormatterStatics *iface, IDateTimeFormatter **value)
{
    return formatter_create_for(L"shorttime", NULL, NULL, TRUE, value);
}

static const struct IDateTimeFormatterStaticsVtbl statics_vtbl =
{
    FACTORY_VTBL(statics), statics_get_LongDate, statics_get_LongTime, statics_get_ShortDate, statics_get_ShortTime
};

static IDateTimeFormatterStatics formatter_statics_iface = { &statics_vtbl };
