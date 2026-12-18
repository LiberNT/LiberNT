/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure string scanning validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void ResetErrno(void)
{
    errno = 7;
    InvalidParameters = 0;
}

static void ResetWide(wchar_t *Buffer)
{
    int i;

    for (i = 0; i < 8; ++i)
        Buffer[i] = 0x5a;
}

typedef struct
{
    const char *Name;
    int Ret;
    int Errno;
    unsigned Handler;
    int Value;
    unsigned char Bytes[4];
} NARROW_ROW;

typedef struct
{
    const char *Name;
    int Ret;
    int Errno;
    unsigned Handler;
    int Value;
    wchar_t Chars[4];
} WIDE_ROW;

static const NARROW_ROW NarrowRows[] =
{
    {"int", 1, 7, 0, -123, {0x5a,0x5a,0x5a,0x5a}},
    {"hex", 1, 7, 0, 31, {0x5a,0x5a,0x5a,0x5a}},
    {"empty-int", -1, 7, 0, 99, {0x5a,0x5a,0x5a,0x5a}},
    {"bad-int", 0, 7, 0, 99, {0x5a,0x5a,0x5a,0x5a}},
    {"width-int", 1, 7, 0, 12, {0x5a,0x5a,0x5a,0x5a}},
    {"null-src", -1, EINVAL, 1, 99, {0x5a,0x5a,0x5a,0x5a}},
    {"null-fmt", -1, EINVAL, 1, 99, {0x5a,0x5a,0x5a,0x5a}},
    {"string", 1, 7, 0, 0, {0x61,0x62,0x63,0x00}},
    {"str-short", 0, ENOMEM, 0, 0, {0x00,0x62,0x63,0x5a}},
    {"str-exact", 1, 7, 0, 0, {0x61,0x62,0x63,0x00}},
    {"char-exact", 1, 7, 0, 0, {0x78,0x5a,0x5a,0x5a}},
    {"char-short", -1, ENOMEM, 0, 0, {0x00,0x5a,0x5a,0x5a}},
    {"count-int", 1, 7, 0, 12, {0x5a,0x5a,0x5a,0x5a}},
    {"count-str", 1, 7, 0, 0, {0x61,0x62,0x63,0x00}},
};

static const WIDE_ROW WideRows[] =
{
    {"int", 1, 7, 0, -123, {0x007a,0x007a,0x007a,0x007a}},
    {"hex", 1, 7, 0, 31, {0x007a,0x007a,0x007a,0x007a}},
    {"empty-int", -1, 7, 0, 99, {0x007a,0x007a,0x007a,0x007a}},
    {"bad-int", 0, 7, 0, 99, {0x007a,0x007a,0x007a,0x007a}},
    {"width-int", 1, 7, 0, 12, {0x007a,0x007a,0x007a,0x007a}},
    {"null-src", -1, EINVAL, 1, 99, {0x007a,0x007a,0x007a,0x007a}},
    {"null-fmt", -1, EINVAL, 1, 99, {0x007a,0x007a,0x007a,0x007a}},
    {"string", 1, 7, 0, 0, {0x0061,0x0062,0x0063,0x0000}},
    {"str-short", 0, ENOMEM, 0, 0, {0x0000,0x0062,0x0063,0x005a}},
    {"str-exact", 1, 7, 0, 0, {0x0061,0x0062,0x0063,0x0000}},
    {"char-exact", 1, 7, 0, 0, {0x0078,0x005a,0x005a,0x005a}},
    {"char-short", -1, ENOMEM, 0, 0, {0x0000,0x005a,0x005a,0x005a}},
    {"count-int", 1, 7, 0, 12, {0x007a,0x007a,0x007a,0x007a}},
    {"count-str", 1, 7, 0, 0, {0x0061,0x0062,0x0063,0x0000}},
};

static void CheckNarrow(const char *Name, int Ret, int Value,
                        const char *String, size_t StringSize)
{
    const NARROW_ROW *Row = NULL;
    size_t i;

    (void)StringSize;
    for (i = 0; i < sizeof(NarrowRows) / sizeof(NarrowRows[0]); ++i)
    {
        if (!strcmp(NarrowRows[i].Name, Name))
        {
            Row = &NarrowRows[i];
            break;
        }
    }

    ok(Row != NULL, "N %s row missing\n", Name);
    if (Row == NULL)
        return;
    ok(Ret == Row->Ret, "N %s ret=%d expected=%d\n", Name, Ret, Row->Ret);
    ok(errno == Row->Errno, "N %s errno=%d expected=%d\n", Name, errno, Row->Errno);
    ok(InvalidParameters == Row->Handler, "N %s handler=%u expected=%u\n", Name, InvalidParameters, Row->Handler);
    ok(Value == Row->Value, "N %s value=%d expected=%d\n", Name, Value, Row->Value);
    for (i = 0; i < 4; ++i)
        ok((unsigned char)String[i] == Row->Bytes[i],
           "N %s byte%u=%02x expected=%02x\n", Name, (unsigned)i,
           (unsigned char)String[i], Row->Bytes[i]);
}

static void CheckWide(const char *Name, int Ret, int Value,
                      const wchar_t *String)
{
    const WIDE_ROW *Row = NULL;
    size_t i;

    for (i = 0; i < sizeof(WideRows) / sizeof(WideRows[0]); ++i)
    {
        if (!strcmp(WideRows[i].Name, Name))
        {
            Row = &WideRows[i];
            break;
        }
    }

    ok(Row != NULL, "W %s row missing\n", Name);
    if (Row == NULL)
        return;
    ok(Ret == Row->Ret, "W %s ret=%d expected=%d\n", Name, Ret, Row->Ret);
    ok(errno == Row->Errno, "W %s errno=%d expected=%d\n", Name, errno, Row->Errno);
    ok(InvalidParameters == Row->Handler, "W %s handler=%u expected=%u\n", Name, InvalidParameters, Row->Handler);
    ok(Value == Row->Value, "W %s value=%d expected=%d\n", Name, Value, Row->Value);
    for (i = 0; i < 4; ++i)
        ok(String[i] == Row->Chars[i],
           "W %s char%u=%04x expected=%04x\n", Name, (unsigned)i,
           (unsigned int)String[i], (unsigned int)Row->Chars[i]);
}

START_TEST(secure_scanstr)
{
    int r, v;
    char s[8];
    wchar_t w[8];

    _set_invalid_parameter_handler(CountInvalidParameter);

    v = 99; ResetErrno(); r = sscanf_s("  -123x", "%d", &v); CheckNarrow("int", r, v, "\x5a\x5a\x5a\x5a", 4);
    v = 99; ResetErrno(); r = sscanf_s("0x1f", "%i", &v); CheckNarrow("hex", r, v, "\x5a\x5a\x5a\x5a", 4);
    v = 99; ResetErrno(); r = sscanf_s("", "%d", &v); CheckNarrow("empty-int", r, v, "\x5a\x5a\x5a\x5a", 4);
    v = 99; ResetErrno(); r = sscanf_s("abc", "%d", &v); CheckNarrow("bad-int", r, v, "\x5a\x5a\x5a\x5a", 4);
    v = 99; ResetErrno(); r = sscanf_s("12ab", "%2d", &v); CheckNarrow("width-int", r, v, "\x5a\x5a\x5a\x5a", 4);
    v = 99; ResetErrno(); r = sscanf_s(NULL, "%d", &v); CheckNarrow("null-src", r, v, "\x5a\x5a\x5a\x5a", 4);
    v = 99; ResetErrno(); r = sscanf_s("1", NULL, &v); CheckNarrow("null-fmt", r, v, "\x5a\x5a\x5a\x5a", 4);

    memset(s, 0x5a, sizeof(s)); ResetErrno(); r = sscanf_s("abc def", "%s", s, (unsigned)sizeof(s)); CheckNarrow("string", r, 0, s, sizeof(s));
    memset(s, 0x5a, sizeof(s)); ResetErrno(); r = sscanf_s("abcdef", "%s", s, 4u); CheckNarrow("str-short", r, 0, s, sizeof(s));
    memset(s, 0x5a, sizeof(s)); ResetErrno(); r = sscanf_s("abc", "%s", s, 4u); CheckNarrow("str-exact", r, 0, s, sizeof(s));
    memset(s, 0x5a, sizeof(s)); ResetErrno(); r = sscanf_s("xy", "%c", s, 1u); CheckNarrow("char-exact", r, 0, s, sizeof(s));
    memset(s, 0x5a, sizeof(s)); ResetErrno(); r = sscanf_s("xy", "%2c", s, 1u); CheckNarrow("char-short", r, 0, s, sizeof(s));
    v = 99; ResetErrno(); r = _snscanf_s("12345", 2, "%d", &v); CheckNarrow("count-int", r, v, "\x5a\x5a\x5a\x5a", 4);
    memset(s, 0x5a, sizeof(s)); ResetErrno(); r = _snscanf_s("abcdef", 3, "%s", s, 4u); CheckNarrow("count-str", r, 0, s, sizeof(s));

    v = 99; ResetErrno(); r = swscanf_s(L"  -123x", L"%d", &v); CheckWide("int", r, v, L"zzzz");
    v = 99; ResetErrno(); r = swscanf_s(L"0x1f", L"%i", &v); CheckWide("hex", r, v, L"zzzz");
    v = 99; ResetErrno(); r = swscanf_s(L"", L"%d", &v); CheckWide("empty-int", r, v, L"zzzz");
    v = 99; ResetErrno(); r = swscanf_s(L"abc", L"%d", &v); CheckWide("bad-int", r, v, L"zzzz");
    v = 99; ResetErrno(); r = swscanf_s(L"12ab", L"%2d", &v); CheckWide("width-int", r, v, L"zzzz");
    v = 99; ResetErrno(); r = swscanf_s(NULL, L"%d", &v); CheckWide("null-src", r, v, L"zzzz");
    v = 99; ResetErrno(); r = swscanf_s(L"1", NULL, &v); CheckWide("null-fmt", r, v, L"zzzz");

    ResetWide(w); ResetErrno(); r = swscanf_s(L"abc def", L"%ls", w, (unsigned)8); CheckWide("string", r, 0, w);
    ResetWide(w); ResetErrno(); r = swscanf_s(L"abcdef", L"%ls", w, 4u); CheckWide("str-short", r, 0, w);
    ResetWide(w); ResetErrno(); r = swscanf_s(L"abc", L"%ls", w, 4u); CheckWide("str-exact", r, 0, w);
    ResetWide(w); ResetErrno(); r = swscanf_s(L"xy", L"%lc", w, 1u); CheckWide("char-exact", r, 0, w);
    ResetWide(w); ResetErrno(); r = swscanf_s(L"xy", L"%2lc", w, 1u); CheckWide("char-short", r, 0, w);
    v = 99; ResetErrno(); r = _snwscanf_s(L"12345", 2, L"%d", &v); CheckWide("count-int", r, v, L"zzzz");
    ResetWide(w); ResetErrno(); r = _snwscanf_s(L"abcdef", 3, L"%ls", w, 4u); CheckWide("count-str", r, 0, w);
}
