/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test environment variable operations against Windows 11 behavior
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Every row pinned to black-box Windows 11 behavior harvested 2026-12-16
 * (WoW64 and native amd64, byte-identical): empty-value assignment removes
 * the variable, missing/empty lookups leave errno untouched, malformed
 * assignments fail EINVAL, lookup is case-insensitive, _putenv copies the
 * caller's string, and narrow/wide share one environment block.
 */
#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

static void TestMissingAndEmpty(void)
{
    const char *v;

    errno = 7;
    v = getenv("NTTESTENV_DEFINITELY_MISSING");
    ok(v == NULL, "missing variable value %p\n", (void *)v);
    ok(errno == 7, "missing variable errno %d\n", errno);

    errno = 7;
    v = getenv("");
    ok(v == NULL, "empty name value %p\n", (void *)v);
    ok(errno == 7, "empty name errno %d\n", errno);

    errno = 7;
    ok(_wgetenv(L"NTTESTENV_DEFINITELY_MISSING") == NULL, "wide missing non-NULL\n");
    ok(errno == 7, "wide missing errno %d\n", errno);
}

static void TestSetAndRemoval(void)
{
    int Result;

    errno = 7;
    Result = _putenv("NTTESTENV_A=1");
    ok(Result == 0, "set failed %d\n", Result);
    ok(errno == 7, "set errno %d\n", errno);
    if (Result == 0)
    {
        const char *Value = getenv("NTTESTENV_A");
        ok(Value != NULL, "readback missing\n");
        if (Value)
            ok(strcmp(Value, "1") == 0, "readback mismatch\n");
    }

    /* Empty value removes the variable on Windows 11. */
    errno = 7;
    Result = _putenv("NTTESTENV_A=");
    ok(Result == 0, "empty assignment failed %d\n", Result);
    ok(errno == 7, "empty assignment errno %d\n", errno);
    ok(getenv("NTTESTENV_A") == NULL, "empty value did not remove\n");

    errno = 7;
    Result = _putenv("NTTESTENV_NOEQUALS");
    ok(Result == -1, "no-equals assignment returned %d\n", Result);
    ok(errno == EINVAL, "no-equals errno %d\n", errno);

    errno = 7;
    Result = _putenv("=x");
    ok(Result == -1, "empty-name assignment returned %d\n", Result);
    ok(errno == EINVAL, "empty-name errno %d\n", errno);
}

static void TestCaseAndCopySemantics(void)
{
    char Mutable[32];

    if (_putenv("NTTESTENV_CASE=upper") == 0)
    {
        const char *Value = getenv("nttestenv_case");
        ok(Value != NULL, "lowercase lookup missing\n");
        if (Value)
            ok(strcmp(Value, "upper") == 0, "lowercase lookup mismatch\n");
        Value = getenv("NTTESTENV_case");
        ok(Value != NULL, "mixed-case lookup missing\n");
        if (Value)
            ok(strcmp(Value, "upper") == 0, "mixed-case lookup mismatch\n");
    }
    else
    {
        ok(0, "case setup assignment failed\n");
    }

    /* Windows 11 copies the string: mutating the caller's buffer afterwards
     * changes neither getenv nor the _environ vector. */
    strcpy(Mutable, "NTTESTENV_MUT=first");
    if (_putenv(Mutable) == 0)
    {
        const char *Value;
        strcpy(Mutable, "NTTESTENV_MUT=secnd");
        Value = getenv("NTTESTENV_MUT");
        ok(Value != NULL, "mutable readback missing\n");
        if (Value)
            ok(strcmp(Value, "first") == 0, "copy semantics violated\n");
    }
    else
    {
        ok(0, "mutable setup assignment failed\n");
    }
}

static void TestEnvironCoherence(void)
{
    int Found = 0;
    char **e;

    _putenv("NTTESTENV_VEC=present");
    for (e = _environ; e && *e; e++)
    {
        if (strncmp(*e, "NTTESTENV_VEC=", 14) == 0)
        {
            Found = 1;
            ok(strcmp(*e, "NTTESTENV_VEC=present") == 0, "vector entry %s\n", *e);
            break;
        }
    }
    ok(Found == 1, "vector entry missing\n");
}

static void TestWideNarrowInteraction(void)
{
    /* One shared environment block: narrow sets are visible wide and back. */
    ok(_putenv("NTTESTENV_XW=narrow") == 0, "narrow cross setup failed\n");
    {
        const wchar_t *WideValue = _wgetenv(L"NTTESTENV_XW");
        ok(WideValue != NULL, "narrow set invisible wide\n");
        if (WideValue)
            ok(wcscmp(WideValue, L"narrow") == 0, "cross-visible value mismatch\n");
    }

    ok(_wputenv(L"NTTESTENV_WX=wide") == 0, "wide cross setup failed\n");
    {
        const char *Value = getenv("NTTESTENV_WX");
        ok(Value != NULL, "wide set invisible narrow\n");
        if (Value)
            ok(strcmp(Value, "wide") == 0, "reverse cross value mismatch\n");
    }

    errno = 7;
    ok(_wputenv(L"NTTESTENV_WX=") == 0, "wide empty assignment failed\n");
    ok(errno == 7, "wide empty assignment errno %d\n", errno);
    ok(_wgetenv(L"NTTESTENV_WX") == NULL, "wide empty value did not remove\n");

    ok(_wputenv(L"NTTESTENV_WCASE=wcval") == 0, "wide case setup failed\n");
    {
        const wchar_t *WideValue = _wgetenv(L"nttestenv_wcase");
        ok(WideValue != NULL, "wide lowercase lookup failed\n");
        if (WideValue)
            ok(wcscmp(WideValue, L"wcval") == 0, "wide lowercase value mismatch\n");
    }
}

START_TEST(env_validation)
{
    TestMissingAndEmpty();
    TestSetAndRemoval();
    TestCaseAndCopySemantics();
    TestEnvironCoherence();
    TestWideNarrowInteraction();
}
