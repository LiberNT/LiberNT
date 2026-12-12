/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure formatted string output validation
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef struct
{
    const char *Label;
    int NullBuffer;
    size_t Size;
    const char *Format;
    int UseString;
    intptr_t Argument;
    int Result;
    int Error;
    unsigned Handler;
    unsigned char Bytes[12];
} SP8CASE;

typedef struct
{
    const char *Label;
    int NullBuffer;
    size_t Size;
    const wchar_t *Format;
    int UseString;
    intptr_t Argument;
    int Result;
    int Error;
    unsigned Handler;
    wchar_t Bytes[12];
} SPWCASE;

typedef struct
{
    const char *Label;
    int NullBuffer;
    size_t Size;
    size_t Count;
    const char *Format;
    int UseString;
    intptr_t Argument;
    int Result;
    int Error;
    unsigned Handler;
    unsigned char Bytes[12];
} SN8CASE;

typedef struct
{
    const char *Label;
    int NullBuffer;
    size_t Size;
    size_t Count;
    const wchar_t *Format;
    int UseString;
    intptr_t Argument;
    int Result;
    int Error;
    unsigned Handler;
    wchar_t Bytes[12];
} SNWCASE;

static unsigned InvalidParameters;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static void Fill8(char *d)
{
    memset(d, 0x5a, 16);
}

static void FillW(wchar_t *d)
{
    int i;

    for (i = 0; i < 16; ++i)
        d[i] = L'Z';
}

static const SP8CASE Sp8Cases[] =
{
    { "sp8-basic", 0, 16, "ab%d", 0, 12, 4, 7, 0, { 0x61, 0x62, 0x31, 0x32, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sp8-exact", 0, 5, "ab%d", 0, 12, 4, 7, 0, { 0x61, 0x62, 0x31, 0x32, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sp8-short", 0, 4, "ab%d", 0, 12, -1, ERANGE, 1, { 0x00, 0x62, 0x31, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sp8-zero", 0, 0, "ab%d", 0, 12, -1, EINVAL, 1, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sp8-nullbuf", 1, 16, "ab%d", 0, 12, -1, EINVAL, 1, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sp8-nullbuf-zero", 1, 0, "ab%d", 0, 12, -1, EINVAL, 1, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sp8-nullfmt", 0, 16, NULL, 0, 0, -1, EINVAL, 1, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sp8-nullarg", 0, 16, "x%sy", 1, 0, 8, 7, 0, { 0x78, 0x28, 0x6e, 0x75, 0x6c, 0x6c, 0x29, 0x79, 0x00, 0x5a, 0x5a, 0x5a } },
    { "sp8-badfmt", 0, 16, "abc%", 0, 0, -1, EINVAL, 1, { 0x00, 0x62, 0x63, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
};

static const SPWCASE SpWCases[] =
{
    { "spw-basic", 0, 16, L"ab%d", 0, 12, 4, 7, 0, { 0x0061, 0x0062, 0x0031, 0x0032, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "spw-exact", 0, 5, L"ab%d", 0, 12, 4, 7, 0, { 0x0061, 0x0062, 0x0031, 0x0032, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "spw-short", 0, 4, L"ab%d", 0, 12, -1, ERANGE, 1, { 0x0000, 0x0062, 0x0031, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "spw-zero", 0, 0, L"ab%d", 0, 12, -1, EINVAL, 1, { 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "spw-nullbuf", 1, 16, L"ab%d", 0, 12, -1, EINVAL, 1, { 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "spw-nullbuf-zero", 1, 0, L"ab%d", 0, 12, -1, EINVAL, 1, { 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "spw-nullfmt", 0, 16, NULL, 0, 0, -1, EINVAL, 1, { 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "spw-nullarg", 0, 16, L"x%sy", 1, 0, 8, 7, 0, { 0x0078, 0x0028, 0x006e, 0x0075, 0x006c, 0x006c, 0x0029, 0x0079, 0x0000, 0x005a, 0x005a, 0x005a } },
    { "spw-badfmt", 0, 16, L"abc%", 0, 0, -1, EINVAL, 1, { 0x0000, 0x0062, 0x0063, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
};

static const SN8CASE Sn8Cases[] =
{
    { "sn8-nullquery", 1, 0, 0, "ab%d", 0, 12, 0, 7, 0, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-nullqueryfmt", 1, 0, 0, NULL, 0, 0, -1, EINVAL, 1, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-nullsize", 1, 1, 0, "ab%d", 0, 12, -1, EINVAL, 1, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-nullcount", 1, 0, 1, "ab%d", 0, 12, -1, EINVAL, 1, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-zero", 0, 0, 0, "ab%d", 0, 12, -1, EINVAL, 1, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-count0", 0, 16, 0, "ab%d", 0, 12, -1, 7, 0, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-count2", 0, 4, 2, "ab%d", 0, 12, -1, 7, 0, { 0x61, 0x62, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-trunc", 0, 4, _TRUNCATE, "ab%d", 0, 12, -1, 7, 0, { 0x61, 0x62, 0x31, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-truncfit", 0, 5, _TRUNCATE, "ab%d", 0, 12, 4, 7, 0, { 0x61, 0x62, 0x31, 0x32, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-countfit", 0, 4, 2, "a%d", 0, 2, 2, 7, 0, { 0x61, 0x32, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-counteqfit", 0, 5, 5, "ab%d", 0, 12, 4, 7, 0, { 0x61, 0x62, 0x31, 0x32, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-counteqfull", 0, 4, 4, "ab%d", 0, 12, -1, ERANGE, 1, { 0x00, 0x62, 0x31, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-countgtfit", 0, 5, 8, "ab%d", 0, 12, 4, 7, 0, { 0x61, 0x62, 0x31, 0x32, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-countgtfull", 0, 4, 8, "ab%d", 0, 12, -1, ERANGE, 1, { 0x00, 0x62, 0x31, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-equalcap", 0, 4, 4, "abcd", 0, 0, -1, ERANGE, 1, { 0x00, 0x62, 0x63, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-emptyzero", 0, 4, 0, "", 0, 0, 0, 7, 0, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-invalidzero", 0, 4, 0, "%", 0, 0, -1, EINVAL, 1, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-trailingterm", 0, 6, 3, "a", 0, 0, 1, 7, 0, { 0x61, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "sn8-singlezero", 0, 4, 0, "a", 0, 0, -1, 7, 0, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
};

static const SNWCASE SnWCases[] =
{
    { "snw-nullquery", 1, 0, 0, L"ab%d", 0, 12, 0, 7, 0, { 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-nullqueryfmt", 1, 0, 0, NULL, 0, 0, -1, EINVAL, 1, { 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-nullsize", 1, 1, 0, L"ab%d", 0, 12, -1, EINVAL, 1, { 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-nullcount", 1, 0, 1, L"ab%d", 0, 12, -1, EINVAL, 1, { 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-zero", 0, 0, 0, L"ab%d", 0, 12, -1, EINVAL, 1, { 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-count0", 0, 16, 0, L"ab%d", 0, 12, -1, 7, 0, { 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-count2", 0, 4, 2, L"ab%d", 0, 12, -1, 7, 0, { 0x0061, 0x0062, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-trunc", 0, 4, _TRUNCATE, L"ab%d", 0, 12, -1, 7, 0, { 0x0061, 0x0062, 0x0031, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-truncfit", 0, 5, _TRUNCATE, L"ab%d", 0, 12, 4, 7, 0, { 0x0061, 0x0062, 0x0031, 0x0032, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-countfit", 0, 4, 2, L"a%d", 0, 2, 2, 7, 0, { 0x0061, 0x0032, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-counteqfit", 0, 5, 5, L"ab%d", 0, 12, 4, 7, 0, { 0x0061, 0x0062, 0x0031, 0x0032, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-counteqfull", 0, 4, 4, L"ab%d", 0, 12, -1, ERANGE, 1, { 0x0000, 0x0062, 0x0031, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-countgtfit", 0, 5, 8, L"ab%d", 0, 12, 4, 7, 0, { 0x0061, 0x0062, 0x0031, 0x0032, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-countgtfull", 0, 4, 8, L"ab%d", 0, 12, -1, ERANGE, 1, { 0x0000, 0x0062, 0x0031, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-equalcap", 0, 4, 4, L"abcd", 0, 0, -1, ERANGE, 1, { 0x0000, 0x0062, 0x0063, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-emptyzero", 0, 4, 0, L"", 0, 0, 0, 7, 0, { 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-invalidzero", 0, 4, 0, L"%", 0, 0, -1, EINVAL, 1, { 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-trailingterm", 0, 6, 3, L"a", 0, 0, 1, 7, 0, { 0x0061, 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
    { "snw-singlezero", 0, 4, 0, L"a", 0, 0, -1, 7, 0, { 0x0000, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a, 0x005a } },
};

static void ValidateSp8(const SP8CASE *Test)
{
    char d[16];
    int Result, Error;

    Fill8(d);
    InvalidParameters = 0;
    errno = 7;
    if (Test->UseString)
        Result = sprintf_s(Test->NullBuffer ? NULL : d, Test->Size, Test->Format,
                           (const char *)Test->Argument);
    else
        Result = sprintf_s(Test->NullBuffer ? NULL : d, Test->Size, Test->Format,
                           (int)Test->Argument);
    Error = errno;
    ok(Result == Test->Result, "%s result %d expected %d\n", Test->Label, Result, Test->Result);
    ok(Error == Test->Error, "%s errno %d expected %d\n", Test->Label, Error, Test->Error);
    ok(InvalidParameters == Test->Handler, "%s handler count %u expected %u\n",
       Test->Label, InvalidParameters, Test->Handler);
    ok(!memcmp(d, Test->Bytes, sizeof(Test->Bytes)), "%s destination differs\n", Test->Label);
}

static void ValidateSpW(const SPWCASE *Test)
{
    wchar_t d[16];
    int Result, Error;

    FillW(d);
    InvalidParameters = 0;
    errno = 7;
    if (Test->UseString)
        Result = swprintf_s(Test->NullBuffer ? NULL : d, Test->Size, Test->Format,
                            (const wchar_t *)Test->Argument);
    else
        Result = swprintf_s(Test->NullBuffer ? NULL : d, Test->Size, Test->Format,
                            (int)Test->Argument);
    Error = errno;
    ok(Result == Test->Result, "%s result %d expected %d\n", Test->Label, Result, Test->Result);
    ok(Error == Test->Error, "%s errno %d expected %d\n", Test->Label, Error, Test->Error);
    ok(InvalidParameters == Test->Handler, "%s handler count %u expected %u\n",
       Test->Label, InvalidParameters, Test->Handler);
    ok(!memcmp(d, Test->Bytes, sizeof(Test->Bytes)), "%s destination differs\n", Test->Label);
}

static void ValidateSn8(const SN8CASE *Test)
{
    char d[16];
    int Result, Error;

    Fill8(d);
    InvalidParameters = 0;
    errno = 7;
    if (Test->UseString)
        Result = _snprintf_s(Test->NullBuffer ? NULL : d, Test->Size, Test->Count,
                             Test->Format, (const char *)Test->Argument);
    else
        Result = _snprintf_s(Test->NullBuffer ? NULL : d, Test->Size, Test->Count,
                             Test->Format, (int)Test->Argument);
    Error = errno;
    ok(Result == Test->Result, "%s result %d expected %d\n", Test->Label, Result, Test->Result);
    ok(Error == Test->Error, "%s errno %d expected %d\n", Test->Label, Error, Test->Error);
    ok(InvalidParameters == Test->Handler, "%s handler count %u expected %u\n",
       Test->Label, InvalidParameters, Test->Handler);
    ok(!memcmp(d, Test->Bytes, sizeof(Test->Bytes)), "%s destination differs\n", Test->Label);
}

static void ValidateSnW(const SNWCASE *Test)
{
    wchar_t d[16];
    int Result, Error;

    FillW(d);
    InvalidParameters = 0;
    errno = 7;
    if (Test->UseString)
        Result = _snwprintf_s(Test->NullBuffer ? NULL : d, Test->Size, Test->Count,
                              Test->Format, (const wchar_t *)Test->Argument);
    else
        Result = _snwprintf_s(Test->NullBuffer ? NULL : d, Test->Size, Test->Count,
                              Test->Format, (int)Test->Argument);
    Error = errno;
    ok(Result == Test->Result, "%s result %d expected %d\n", Test->Label, Result, Test->Result);
    ok(Error == Test->Error, "%s errno %d expected %d\n", Test->Label, Error, Test->Error);
    ok(InvalidParameters == Test->Handler, "%s handler count %u expected %u\n",
       Test->Label, InvalidParameters, Test->Handler);
    ok(!memcmp(d, Test->Bytes, sizeof(Test->Bytes)), "%s destination differs\n", Test->Label);
}

START_TEST(secure_fmtout)
{
    _invalid_parameter_handler Previous;
    size_t i;

    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);
    for (i = 0; i < _countof(Sp8Cases); ++i)
        ValidateSp8(&Sp8Cases[i]);
    for (i = 0; i < _countof(SpWCases); ++i)
        ValidateSpW(&SpWCases[i]);
    for (i = 0; i < _countof(Sn8Cases); ++i)
        ValidateSn8(&Sn8Cases[i]);
    for (i = 0; i < _countof(SnWCases); ++i)
        ValidateSnW(&SnWCases[i]);
    _set_thread_local_invalid_parameter_handler(Previous);
}
