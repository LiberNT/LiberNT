/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure stream input validation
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

static FILE *OpenInput(const char *Name, const char *Text)
{
    FILE *File;

    remove(Name);
    if (fopen_s(&File, Name, "w+b") != 0 || File == NULL)
        return NULL;
    fwrite(Text, 1, strlen(Text), File);
    rewind(File);
    return File;
}

static FILE *OpenInputWide(const char *Name, const wchar_t *Text)
{
    FILE *File;

    remove(Name);
    if (fopen_s(&File, Name, "w+b") != 0 || File == NULL)
        return NULL;
    fwrite(Text, sizeof(wchar_t), wcslen(Text), File);
    rewind(File);
    return File;
}

static void CloseInput(FILE *File, const char *Name)
{
    if (File != NULL)
        fclose(File);
    remove(Name);
}

typedef struct
{
    const char *Name;
    int Ret;
    int Errno;
    unsigned Handler;
    int Value;
    long Position;
    int End;
    unsigned char Bytes[4];
} NARROW_ROW;

typedef struct
{
    const char *Name;
    int Ret;
    int Errno;
    unsigned Handler;
    int Value;
    long Position;
    int End;
    wchar_t Chars[4];
} WIDE_ROW;

static const NARROW_ROW NarrowRows[] =
{
    {"int", 1, 7, 0, -123, 6, 0, {0x5a,0x5a,0x5a,0x5a}},
    {"hex", 1, 7, 0, 31, 4, 1, {0x5a,0x5a,0x5a,0x5a}},
    {"empty-int", -1, 7, 0, 99, 0, 1, {0x5a,0x5a,0x5a,0x5a}},
    {"bad-int", 0, 7, 0, 99, 0, 0, {0x5a,0x5a,0x5a,0x5a}},
    {"width-int", 1, 7, 0, 12, 2, 0, {0x5a,0x5a,0x5a,0x5a}},
    {"null-file", -1, EINVAL, 1, 99, -99, -99, {0x5a,0x5a,0x5a,0x5a}},
    {"null-fmt", -1, EINVAL, 1, 99, 0, 0, {0x5a,0x5a,0x5a,0x5a}},
    {"string", 1, 7, 0, 0, 3, 0, {0x61,0x62,0x63,0x00}},
    {"str-short", 0, ENOMEM, 0, 0, 4, 0, {0x00,0x62,0x63,0x5a}},
    {"str-exact", 1, 7, 0, 0, 3, 1, {0x61,0x62,0x63,0x00}},
    {"char-exact", 1, 7, 0, 0, 1, 0, {0x78,0x5a,0x5a,0x5a}},
    {"char-short", -1, ENOMEM, 0, 0, 2, 1, {0x00,0x5a,0x5a,0x5a}},
};

static const WIDE_ROW WideRows[] =
{
    {"int", 1, 7, 0, -123, 12, 0, {0x007a,0x007a,0x007a,0x007a}},
    {"hex", 1, 7, 0, 31, 8, 1, {0x007a,0x007a,0x007a,0x007a}},
    {"empty-int", -1, 7, 0, 99, 0, 1, {0x007a,0x007a,0x007a,0x007a}},
    {"bad-int", 0, 7, 0, 99, 0, 0, {0x007a,0x007a,0x007a,0x007a}},
    {"width-int", 1, 7, 0, 12, 4, 0, {0x007a,0x007a,0x007a,0x007a}},
    {"null-file", -1, EINVAL, 1, 99, -99, -99, {0x007a,0x007a,0x007a,0x007a}},
    {"null-fmt", -1, EINVAL, 1, 99, 0, 0, {0x007a,0x007a,0x007a,0x007a}},
    {"string", 1, 7, 0, 0, 6, 0, {0x0061,0x0062,0x0063,0x0000}},
    {"str-short", 0, ENOMEM, 0, 0, 8, 0, {0x0000,0x0062,0x0063,0x5a5a}},
    {"str-exact", 1, 7, 0, 0, 6, 1, {0x0061,0x0062,0x0063,0x0000}},
    {"char-exact", 1, 7, 0, 0, 2, 0, {0x0078,0x5a5a,0x5a5a,0x5a5a}},
    {"char-short", -1, ENOMEM, 0, 0, 4, 1, {0x0000,0x5a5a,0x5a5a,0x5a5a}},
};

static void CheckNarrow(const char *Name, FILE *File, int Ret, int Value,
                        const char *String)
{
    long Position = File ? ftell(File) : -99;
    int End = File ? feof(File) : -99;
    const NARROW_ROW *Row = NULL;
    size_t i;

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
    ok(Position == Row->Position, "N %s position=%ld expected=%ld\n", Name, Position, Row->Position);
    ok(End == Row->End, "N %s eof=%d expected=%d\n", Name, End, Row->End);
    for (i = 0; i < 4; ++i)
        ok((unsigned char)String[i] == Row->Bytes[i],
           "N %s byte%u=%02x expected=%02x\n", Name, (unsigned)i,
           (unsigned char)String[i], Row->Bytes[i]);
}

static void CheckWide(const char *Name, FILE *File, int Ret, int Value,
                      const wchar_t *String)
{
    long Position = File ? ftell(File) : -99;
    int End = File ? feof(File) : -99;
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
    ok(Position == Row->Position, "W %s position=%ld expected=%ld\n", Name, Position, Row->Position);
    ok(End == Row->End, "W %s eof=%d expected=%d\n", Name, End, Row->End);
    for (i = 0; i < 4; ++i)
        ok(String[i] == Row->Chars[i],
           "W %s char%u=%04x expected=%04x\n", Name, (unsigned)i,
           (unsigned int)String[i], (unsigned int)Row->Chars[i]);
}

START_TEST(secure_streamin)
{
    int r, v;
    char s[8];
    wchar_t w[8];
    FILE *f;

    _set_invalid_parameter_handler(CountInvalidParameter);

    f = OpenInput("scanin8.tmp", "  -123x"); v = 99; ResetErrno(); r = fscanf_s(f, "%d", &v); CheckNarrow("int", f, r, v, "\x5a\x5a\x5a\x5a"); CloseInput(f, "scanin8.tmp");
    f = OpenInput("scanin8.tmp", "0x1f"); v = 99; ResetErrno(); r = fscanf_s(f, "%i", &v); CheckNarrow("hex", f, r, v, "\x5a\x5a\x5a\x5a"); CloseInput(f, "scanin8.tmp");
    f = OpenInput("scanin8.tmp", ""); v = 99; ResetErrno(); r = fscanf_s(f, "%d", &v); CheckNarrow("empty-int", f, r, v, "\x5a\x5a\x5a\x5a"); CloseInput(f, "scanin8.tmp");
    f = OpenInput("scanin8.tmp", "abc"); v = 99; ResetErrno(); r = fscanf_s(f, "%d", &v); CheckNarrow("bad-int", f, r, v, "\x5a\x5a\x5a\x5a"); CloseInput(f, "scanin8.tmp");
    f = OpenInput("scanin8.tmp", "12ab"); v = 99; ResetErrno(); r = fscanf_s(f, "%2d", &v); CheckNarrow("width-int", f, r, v, "\x5a\x5a\x5a\x5a"); CloseInput(f, "scanin8.tmp");
    f = OpenInput("scanin8.tmp", "1"); v = 99; ResetErrno(); r = fscanf_s(NULL, "%d", &v); CheckNarrow("null-file", NULL, r, v, "\x5a\x5a\x5a\x5a"); CloseInput(f, "scanin8.tmp");
    f = OpenInput("scanin8.tmp", "1"); v = 99; ResetErrno(); r = fscanf_s(f, NULL, &v); CheckNarrow("null-fmt", f, r, v, "\x5a\x5a\x5a\x5a"); CloseInput(f, "scanin8.tmp");

    f = OpenInput("scanin8.tmp", "abc def"); memset(s, 0x5a, sizeof(s)); ResetErrno(); r = fscanf_s(f, "%s", s, (unsigned)sizeof(s)); CheckNarrow("string", f, r, 0, s); CloseInput(f, "scanin8.tmp");
    f = OpenInput("scanin8.tmp", "abcdef"); memset(s, 0x5a, sizeof(s)); ResetErrno(); r = fscanf_s(f, "%s", s, 4u); CheckNarrow("str-short", f, r, 0, s); CloseInput(f, "scanin8.tmp");
    f = OpenInput("scanin8.tmp", "abc"); memset(s, 0x5a, sizeof(s)); ResetErrno(); r = fscanf_s(f, "%s", s, 4u); CheckNarrow("str-exact", f, r, 0, s); CloseInput(f, "scanin8.tmp");
    f = OpenInput("scanin8.tmp", "xy"); memset(s, 0x5a, sizeof(s)); ResetErrno(); r = fscanf_s(f, "%c", s, 1u); CheckNarrow("char-exact", f, r, 0, s); CloseInput(f, "scanin8.tmp");
    f = OpenInput("scanin8.tmp", "xy"); memset(s, 0x5a, sizeof(s)); ResetErrno(); r = fscanf_s(f, "%2c", s, 1u); CheckNarrow("char-short", f, r, 0, s); CloseInput(f, "scanin8.tmp");

    f = OpenInputWide("scaninw.tmp", L"  -123x"); v = 99; ResetErrno(); r = fwscanf_s(f, L"%d", &v); CheckWide("int", f, r, v, L"zzzz"); CloseInput(f, "scaninw.tmp");
    f = OpenInputWide("scaninw.tmp", L"0x1f"); v = 99; ResetErrno(); r = fwscanf_s(f, L"%i", &v); CheckWide("hex", f, r, v, L"zzzz"); CloseInput(f, "scaninw.tmp");
    f = OpenInputWide("scaninw.tmp", L""); v = 99; ResetErrno(); r = fwscanf_s(f, L"%d", &v); CheckWide("empty-int", f, r, v, L"zzzz"); CloseInput(f, "scaninw.tmp");
    f = OpenInputWide("scaninw.tmp", L"abc"); v = 99; ResetErrno(); r = fwscanf_s(f, L"%d", &v); CheckWide("bad-int", f, r, v, L"zzzz"); CloseInput(f, "scaninw.tmp");
    f = OpenInputWide("scaninw.tmp", L"12ab"); v = 99; ResetErrno(); r = fwscanf_s(f, L"%2d", &v); CheckWide("width-int", f, r, v, L"zzzz"); CloseInput(f, "scaninw.tmp");
    f = OpenInputWide("scaninw.tmp", L"1"); v = 99; ResetErrno(); r = fwscanf_s(NULL, L"%d", &v); CheckWide("null-file", NULL, r, v, L"zzzz"); CloseInput(f, "scaninw.tmp");
    f = OpenInputWide("scaninw.tmp", L"1"); v = 99; ResetErrno(); r = fwscanf_s(f, NULL, &v); CheckWide("null-fmt", f, r, v, L"zzzz"); CloseInput(f, "scaninw.tmp");

    f = OpenInputWide("scaninw.tmp", L"abc def"); memset(w, 0x5a, sizeof(w)); ResetErrno(); r = fwscanf_s(f, L"%ls", w, 8u); CheckWide("string", f, r, 0, w); CloseInput(f, "scaninw.tmp");
    f = OpenInputWide("scaninw.tmp", L"abcdef"); memset(w, 0x5a, sizeof(w)); ResetErrno(); r = fwscanf_s(f, L"%ls", w, 4u); CheckWide("str-short", f, r, 0, w); CloseInput(f, "scaninw.tmp");
    f = OpenInputWide("scaninw.tmp", L"abc"); memset(w, 0x5a, sizeof(w)); ResetErrno(); r = fwscanf_s(f, L"%ls", w, 4u); CheckWide("str-exact", f, r, 0, w); CloseInput(f, "scaninw.tmp");
    f = OpenInputWide("scaninw.tmp", L"xy"); memset(w, 0x5a, sizeof(w)); ResetErrno(); r = fwscanf_s(f, L"%lc", w, 1u); CheckWide("char-exact", f, r, 0, w); CloseInput(f, "scaninw.tmp");
    f = OpenInputWide("scaninw.tmp", L"xy"); memset(w, 0x5a, sizeof(w)); ResetErrno(); r = fwscanf_s(f, L"%2lc", w, 1u); CheckWide("char-short", f, r, 0, w); CloseInput(f, "scaninw.tmp");
}
