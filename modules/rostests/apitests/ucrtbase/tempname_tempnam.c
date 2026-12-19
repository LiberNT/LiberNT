/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test temporary-name generation in temporary directories
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <direct.h>
#include <errno.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static void CheckTempnam8(const char *Name, const char *Dir, const char *Prefix,
                          const char *Expected, int ExpectedErrno)
{
    char *Result;
    int Exists;

    errno = 7;
    Result = _tempnam(Dir, Prefix);
    ok(Result != NULL, "%s result is null\n", Name);
    ok(errno == ExpectedErrno, "%s errno %d\n", Name, errno);
    if (!Result)
        return;
    ok(strcmp(Result, Expected) == 0, "%s path %s expected %s\n", Name, Result, Expected);
    Exists = _access(Result, 0);
    ok(Exists == -1, "%s created file access %d\n", Name, Exists);
    free(Result);
}

static void CheckTempnamW(const char *Name, const wchar_t *Dir, const wchar_t *Prefix,
                          const wchar_t *Expected, int ExpectedErrno)
{
    wchar_t *Result;
    int Exists;

    errno = 7;
    Result = _wtempnam(Dir, Prefix);
    ok(Result != NULL, "%s result is null\n", Name);
    ok(errno == ExpectedErrno, "%s errno %d\n", Name, errno);
    if (!Result)
        return;
    ok(wcscmp(Result, Expected) == 0, "%s path mismatch\n", Name);
    Exists = _waccess(Result, 0);
    ok(Exists == -1, "%s created file access %d\n", Name, Exists);
    free(Result);
}

START_TEST(tempname_tempnam)
{
    _mkdir("tn-dir");
    _mkdir("tn-env");
    _putenv("TMP=tn-env");

    CheckTempnam8("explicit", "tn-dir", "pre", "tn-env\\pre2", 7);
    CheckTempnam8("nulldir", NULL, "pre", "tn-env\\pre3", 7);
    CheckTempnam8("nullprefix", "tn-dir", NULL, "tn-env\\4", 7);
    CheckTempnam8("nullboth", NULL, NULL, "tn-env\\5", 7);
    CheckTempnam8("emptydir", "", "pre", "tn-env\\pre2", 7);
    CheckTempnam8("emptyprefix", "tn-dir", "", "tn-env\\3", 7);
    CheckTempnam8("longprefix", "tn-dir", "abcdef", "tn-env\\abcdef2", 7);
    CheckTempnam8("missingdir", "tn-missing", "pre", "tn-env\\pre3", 7);

    CheckTempnamW("wide-explicit", L"tn-dir", L"pre", L"tn-env\\pre4", 7);
    CheckTempnamW("wide-nulldir", NULL, L"pre", L"tn-env\\pre5", 7);
    CheckTempnamW("wide-nullprefix", L"tn-dir", NULL, L"tn-env\\6", 7);
    CheckTempnamW("wide-nullboth", NULL, NULL, L"tn-env\\7", 7);
    CheckTempnamW("wide-longprefix", L"tn-dir", L"abcdef", L"tn-env\\abcdef2", 7);

    _putenv("TMP=tn-missing");
    CheckTempnam8("missingtmp-alt", "tn-dir", "pre", "tn-dir\\pre3", ENOENT);
    CheckTempnam8("missingtmp-null", NULL, "pre", "\\pre4", ENOENT);
    CheckTempnamW("wide-missingtmp-alt", L"tn-dir", L"pre", L"tn-dir\\pre5", ENOENT);
    _putenv("TMP=");
    CheckTempnam8("emptytmp-null", NULL, "pre", "\\pre6", 7);
    CheckTempnam8("emptytmp-alt", "tn-dir", "pre", "tn-dir\\pre7", 7);
    CheckTempnamW("wide-emptytmp-alt", L"tn-dir", L"pre", L"tn-dir\\pre8", 7);
    _putenv("TMP=\"tn-env\"");
    CheckTempnam8("quotedtmp", "tn-dir", "pre", "tn-env\\pre9", EINVAL);
    CheckTempnamW("wide-quotedtmp", L"tn-dir", L"pre", L"tn-env\\pre10", EINVAL);

    _rmdir("tn-dir");
    _rmdir("tn-env");
}
