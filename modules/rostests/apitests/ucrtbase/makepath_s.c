/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Cover secure path assembly
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>

START_TEST(makepath_s)
{
    char ExactPath[sizeof("C:\\logs\\archive.tar")];
    char Path[32];
    wchar_t ExactWidePath[ARRAYSIZE(L"D:\\logs\\archive.tar")];
    wchar_t WidePath[32];
    errno_t Result;

    Result = _makepath_s(ExactPath, ARRAYSIZE(ExactPath), "C:", "\\logs", "archive", "tar");
    ok_int(Result, 0);
    if (!Result)
        ok_str(ExactPath, "C:\\logs\\archive.tar");

    Result = _makepath_s(Path, ARRAYSIZE(Path), NULL, "logs/", "archive", ".tar");
    ok_int(Result, 0);
    if (!Result)
        ok_str(Path, "logs/archive.tar");

    Result = _makepath_s(Path, ARRAYSIZE(Path), "E", NULL, "readme", NULL);
    ok_int(Result, 0);
    if (!Result)
        ok_str(Path, "E:readme");

    Result = _wmakepath_s(ExactWidePath, ARRAYSIZE(ExactWidePath), L"D", L"\\logs", L"archive", L"tar");
    ok_int(Result, 0);
    if (!Result)
        ok_wstr(ExactWidePath, L"D:\\logs\\archive.tar");

    Result = _wmakepath_s(WidePath, ARRAYSIZE(WidePath), NULL, L"logs/", L"archive", L".tar");
    ok_int(Result, 0);
    if (!Result)
        ok_wstr(WidePath, L"logs/archive.tar");
}
