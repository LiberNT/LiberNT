/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Validate temporary stdio helpers
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <stdio.h>
#include <wchar.h>

static int HasDecimalSuffixA(const char *Name, const char *Prefix)
{
    size_t PrefixLength = strlen(Prefix);
    const char *Suffix;

    if (strncmp(Name, Prefix, PrefixLength) != 0)
        return 0;
    Suffix = Name + PrefixLength;
    if (*Suffix < '0' || *Suffix > '9')
        return 0;
    while (*Suffix)
    {
        if (*Suffix < '0' || *Suffix > '9')
            return 0;
        ++Suffix;
    }
    return 1;
}

static int HasDecimalSuffixW(const wchar_t *Name, const wchar_t *Prefix)
{
    size_t PrefixLength = wcslen(Prefix);
    const wchar_t *Suffix;

    if (wcsncmp(Name, Prefix, PrefixLength) != 0)
        return 0;
    Suffix = Name + PrefixLength;
    if (*Suffix < L'0' || *Suffix > L'9')
        return 0;
    while (*Suffix)
    {
        if (*Suffix < L'0' || *Suffix > L'9')
            return 0;
        ++Suffix;
    }
    return 1;
}

START_TEST(stdio_temp_helpers)
{
    char *Name;
    wchar_t *WideName;
    FILE *First;
    FILE *Second;
    FILE *Third;
    int Count;
    int Error;

    _rmdir("stdio-temp-dir");
    ok(_mkdir("stdio-temp-dir") == 0 || errno == EEXIST, "failed to create the temporary directory\n");
    ok(_putenv("TMP=stdio-temp-dir") == 0, "failed to set TMP\n");

    errno = 7;
    Name = _tempnam(NULL, "pre");
    Error = errno;
    ok(Name != NULL, "_tempnam returned null\n");
    ok(Error == 7, "_tempnam errno %d\n", Error);
    if (Name != NULL)
    {
        ok(HasDecimalSuffixA(Name, "stdio-temp-dir\\pre"), "_tempnam path shape differs: %s\n", Name);
        free(Name);
    }

    ok(_putenv("TMP=no-such-temp-dir") == 0, "failed to replace TMP\n");
    errno = 7;
    Name = _tempnam("stdio-temp-dir", "alt");
    Error = errno;
    ok(Name != NULL, "alternative _tempnam returned null\n");
    ok(Error == ENOENT, "alternative _tempnam errno %d\n", Error);
    if (Name != NULL)
    {
        ok(HasDecimalSuffixA(Name, "stdio-temp-dir\\alt"), "alternative _tempnam path shape differs: %s\n", Name);
        free(Name);
    }

    errno = 7;
    WideName = _wtempnam(L"stdio-temp-dir", L"wp");
    Error = errno;
    ok(WideName != NULL, "_wtempnam returned null\n");
    ok(Error == ENOENT, "_wtempnam errno %d\n", Error);
    if (WideName != NULL)
    {
        ok(HasDecimalSuffixW(WideName, L"stdio-temp-dir\\wp"), "_wtempnam path shape differs\n");
        free(WideName);
    }

    ok(_putenv("TMP=stdio-temp-dir") == 0, "failed to restore TMP\n");
    errno = 7;
    First = tmpfile();
    Second = tmpfile();
    ok(First != NULL, "first tmpfile returned null\n");
    ok(Second != NULL, "second tmpfile returned null\n");
    ok(errno == 7, "tmpfile errno %d\n", errno);
    if (First != NULL)
        ok(fputc('a', First) == 'a', "first tmpfile write failed\n");
    if (Second != NULL)
        ok(fputc('b', Second) == 'b', "second tmpfile write failed\n");

    errno = 7;
    Count = _rmtmp();
    Error = errno;
    ok(Count == 2, "_rmtmp count %d expected 2\n", Count);
    ok(Error == 7, "_rmtmp errno %d\n", Error);

    errno = 7;
    Third = tmpfile();
    Error = errno;
    ok(Third != NULL, "tmpfile after _rmtmp returned null\n");
    ok(Error == 7, "tmpfile after _rmtmp errno %d\n", Error);
    if (Third != NULL)
        ok(fclose(Third) == 0, "tmpfile after _rmtmp close failed\n");

    _rmdir("stdio-temp-dir");
}
