/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test plain multibyte string length
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <locale.h>
#include <mbstring.h>

static const unsigned char Strings[][8] =
{
    { 0x00 },
    { 'a', 'b', 'c', 0x00 },
    { 'a', 0x82, 0xa0, 'b', 0x82, 0xa1, 'c', 0x00 },
    { 'a', 0x82, 0x00 },
    { 0x81, 0x20, 'a', 0x00 },
    { 0xa1, 0xdf, 'a', 0x00 },
    { 0x40, 0x7e, 'a', 0x00 },
    { 0xe0, 0xfc, 'a', 0x00 },
    { 0xfd, 0xfe, 'a', 0x00 }
};

static const size_t Lengths[] = { 0, 3, 7, 2, 3, 3, 3, 3, 3 };

static void TestLengths(const char *LocaleLabel)
{
    int i;

    for (i = 0; i < (int)(sizeof(Strings) / sizeof(Strings[0])); ++i)
    {
        size_t Result;
        int Error;

        errno = 7;
        Result = _mbslen(Strings[i]);
        Error = errno;
        ok(Result == Lengths[i], "%s row %d length %u expected %u\n",
           LocaleLabel, i, (unsigned int)Result, (unsigned int)Lengths[i]);
        ok(Error == 7, "%s row %d errno %d expected 7\n", LocaleLabel, i, Error);
    }
}

START_TEST(mbstring_plainlength)
{
    const char *LocaleName;

    LocaleName = setlocale(LC_CTYPE, "C");
    ok(LocaleName != NULL, "C locale is unavailable\n");
    TestLengths("C");
    LocaleName = setlocale(LC_CTYPE, ".932");
    ok(LocaleName != NULL, "CP932 locale is unavailable\n");
    TestLengths("CP932");
    LocaleName = setlocale(LC_CTYPE, "C");
    ok(LocaleName != NULL, "C locale restore failed\n");
}
