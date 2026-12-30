/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure environment allocation functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *DUP8)(char **, size_t *, const char *);
typedef int (CDECL *DUPW)(wchar_t **, size_t *, const wchar_t *);
typedef int (CDECL *PUT8)(const char *, const char *);
typedef int (CDECL *PUTW)(const wchar_t *, const wchar_t *);

static DUP8 p_dupenv_s;
static DUPW p_wdupenv_s;
static PUT8 p_putenv_s;
static PUTW p_wputenv_s;
static unsigned InvalidParameters;
static char *Sentinel8;
static wchar_t *SentinelW;

static void __cdecl CountInvalidParameter(const wchar_t *Expression,
                                          const wchar_t *Function,
                                          const wchar_t *File,
                                          unsigned Line,
                                          uintptr_t Reserved)
{
    ++InvalidParameters;
}

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("_dupenv_s",p_dupenv_s);
    G("_wdupenv_s",p_wdupenv_s);
    G("_putenv_s",p_putenv_s);
    G("_wputenv_s",p_wputenv_s);
#undef G
    return p_dupenv_s && p_wdupenv_s && p_putenv_s && p_wputenv_s;
}

static void check8(const char *label, int nullout, int nullcount, const char *name,
                   int expectret, unsigned expecthandlers, size_t expectcount,
                   int expectallocated, const char *expectvalue)
{
    char *out = Sentinel8;
    size_t count = 77;
    int r, e;

    InvalidParameters = 0;
    errno = 7;
    r = p_dupenv_s(nullout ? NULL : &out, nullcount ? NULL : &count, name);
    e = errno;
    ok(r == expectret, "%s ret=%d expected=%d\n", label, r, expectret);
    ok(e == (expectret == EINVAL ? EINVAL : 7), "%s errno=%d\n", label, e);
    ok(InvalidParameters == expecthandlers, "%s handlers=%u expected=%u\n", label, InvalidParameters, expecthandlers);
    if (!nullcount)
        ok(count == expectcount, "%s count=%u expected=%u\n", label, (unsigned)count, (unsigned)expectcount);
    if (!nullout)
    {
        if (expectallocated)
        {
            ok(out != NULL && out != Sentinel8, "%s output was not allocated\n", label);
            if (out && out != Sentinel8)
            {
                ok(!strcmp(out, expectvalue), "%s value differs\n", label);
                free(out);
            }
        }
        else if (nullout == 0 && expectret == EINVAL && expecthandlers != 0 && name == NULL)
            ok(out == NULL, "%s output was not reset\n", label);
        else if (nullout == 0 && expectret == 0)
            ok(out == NULL, "%s missing output=%p\n", label, out);
    }
}

static void checkW(const char *label, int nullout, int nullcount, const wchar_t *name,
                   int expectret, unsigned expecthandlers, size_t expectcount,
                   int expectallocated, const wchar_t *expectvalue)
{
    wchar_t *out = SentinelW;
    size_t count = 77;
    int r, e;

    InvalidParameters = 0;
    errno = 7;
    r = p_wdupenv_s(nullout ? NULL : &out, nullcount ? NULL : &count, name);
    e = errno;
    ok(r == expectret, "%s ret=%d expected=%d\n", label, r, expectret);
    ok(e == (expectret == EINVAL ? EINVAL : 7), "%s errno=%d\n", label, e);
    ok(InvalidParameters == expecthandlers, "%s handlers=%u expected=%u\n", label, InvalidParameters, expecthandlers);
    if (!nullcount)
        ok(count == expectcount, "%s count=%u expected=%u\n", label, (unsigned)count, (unsigned)expectcount);
    if (!nullout)
    {
        if (expectallocated)
        {
            ok(out != NULL && out != SentinelW, "%s output was not allocated\n", label);
            if (out && out != SentinelW)
            {
                ok(!wcscmp(out, expectvalue), "%s value differs\n", label);
                free(out);
            }
        }
        else if (nullout == 0 && expectret == EINVAL && expecthandlers != 0 && name == NULL)
            ok(out == NULL, "%s output was not reset\n", label);
        else if (nullout == 0 && expectret == 0)
            ok(out == NULL, "%s missing output=%p\n", label, out);
    }
}

static void put8(const char *label, const char *name, const char *value)
{
    int r, e;
    errno = 7;
    r = p_putenv_s(name, value);
    e = errno;
    ok(r == 0, "%s ret=%d\n", label, r);
    ok(e == 7, "%s errno=%d\n", label, e);
}

static void putW(const char *label, const wchar_t *name, const wchar_t *value)
{
    int r, e;
    errno = 7;
    r = p_wputenv_s(name, value);
    e = errno;
    ok(r == 0, "%s ret=%d\n", label, r);
    ok(e == 7, "%s errno=%d\n", label, e);
}

START_TEST(secure_dupenv)
{
    _invalid_parameter_handler Previous;
    char *copy;
    size_t count;
    int r, e;

    if (!load())
    {
        skip("secure environment allocation exports missing\n");
        return;
    }
    Sentinel8 = malloc(1);
    SentinelW = malloc(sizeof(*SentinelW));
    ok(Sentinel8 != NULL && SentinelW != NULL, "sentinel allocation failed\n");
    if (!Sentinel8 || !SentinelW)
    {
        free(Sentinel8);
        free(SentinelW);
        return;
    }
    *Sentinel8 = 0;
    *SentinelW = 0;
    Previous = _set_thread_local_invalid_parameter_handler(CountInvalidParameter);

    put8("setup-put8", "SECDUP_D_TEST", "abc");
    putW("setup-putw", L"SECDUP_D_WTEST", L"wxyz");
    put8("setup-puteq", "SECDUP=D_BAD", "eq");

    check8("nullout8", 1, 0, "SECDUP_D_TEST", EINVAL, 1, 77, 0, NULL);
    check8("nullcount8", 0, 1, "SECDUP_D_TEST", 0, 0, 0, 1, "abc");
    check8("nullname8", 0, 0, NULL, EINVAL, 1, 0, 0, NULL);
    check8("emptyname8", 0, 0, "", 0, 0, 0, 0, NULL);
    check8("missing8", 0, 0, "SECDUP_D_MISSING", 0, 0, 0, 0, NULL);
    check8("existing8", 0, 0, "SECDUP_D_TEST", 0, 0, 4, 1, "abc");
    check8("case8", 0, 0, "secdup_d_test", 0, 0, 4, 1, "abc");
    check8("crosswide8", 0, 0, "SECDUP_D_WTEST", 0, 0, 5, 1, "wxyz");
    check8("equalsname8", 0, 0, "SECDUP=D_BAD", 0, 0, 3, 1, "eq");
    check8("equalsbase8", 0, 0, "SECDUP", 0, 0, 9, 1, "D_BAD=eq");

    checkW("nulloutw", 1, 0, L"SECDUP_D_WTEST", EINVAL, 1, 77, 0, NULL);
    checkW("nullcountw", 0, 1, L"SECDUP_D_WTEST", 0, 0, 0, 1, L"wxyz");
    checkW("nullnamew", 0, 0, NULL, EINVAL, 1, 0, 0, NULL);
    checkW("emptynamew", 0, 0, L"", 0, 0, 0, 0, NULL);
    checkW("missingw", 0, 0, L"SECDUP_D_MISSING", 0, 0, 0, 0, NULL);
    checkW("existingw", 0, 0, L"SECDUP_D_WTEST", 0, 0, 5, 1, L"wxyz");
    checkW("casew", 0, 0, L"secdup_d_wtest", 0, 0, 5, 1, L"wxyz");
    checkW("crossnarroww", 0, 0, L"SECDUP_D_TEST", 0, 0, 4, 1, L"abc");
    checkW("equalsnamew", 0, 0, L"SECDUP=D_BAD", 0, 0, 3, 1, L"eq");
    checkW("equalsbasew", 0, 0, L"SECDUP", 0, 0, 9, 1, L"D_BAD=eq");

    copy = NULL;
    count = 77;
    errno = 7;
    r = p_dupenv_s(&copy, &count, "SECDUP_D_TEST");
    e = errno;
    ok(r == 0, "copy ret=%d\n", r);
    ok(e == 7, "copy errno=%d\n", e);
    ok(count == 4, "copy count=%u\n", (unsigned)count);
    ok(copy != NULL, "copy output is NULL\n");
    if (copy)
    {
        ok(!strcmp(copy, "abc"), "copy initial value differs\n");
        put8("copy-change", "SECDUP_D_TEST", "changed");
        ok(!strcmp(copy, "abc"), "copy is not independent\n");
        ok(count == 4, "copy count changed=%u\n", (unsigned)count);
        free(copy);
    }

    p_putenv_s("SECDUP_D_TEST", "");
    p_wputenv_s(L"SECDUP_D_WTEST", L"");
    p_putenv_s("SECDUP=D_BAD", "");
    _set_thread_local_invalid_parameter_handler(Previous);
    free(Sentinel8);
    free(SentinelW);
}
