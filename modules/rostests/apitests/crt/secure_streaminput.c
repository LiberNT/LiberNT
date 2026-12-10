/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure stream formatted input functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *FSCANF8)(FILE *, const char *, ...);
typedef int (CDECL *FSCANFW)(FILE *, const wchar_t *, ...);
typedef int (CDECL *SCANF8)(const char *, ...);
typedef int (CDECL *SCANFW)(const wchar_t *, ...);

static FSCANF8 pfscanf_s;
static FSCANFW pfwscanf_s;
static SCANF8 pscanf_s;
static SCANFW pwscanf_s;

static FILE *
input_file_bytes(const char *data, size_t length)
{
    FILE *f = tmpfile();
    if (f)
    {
        fwrite(data, 1, length, f);
        rewind(f);
    }
    return f;
}

static FILE *
input_text_file(const char *data)
{
    FILE *f = fopen("secscan-text.tmp", "w+t");
    if (f)
    {
        fwrite(data, 1, strlen(data), f);
        rewind(f);
    }
    return f;
}

static void
expect_scan(const char *tag, int ret, int x, long pos, int error,
            int want_ret, int want_x, long want_pos, int want_error)
{
    ok(ret == want_ret, "%s ret=%d\n", tag, ret);
    ok(x == want_x, "%s x=%d\n", tag, x);
    ok(pos == want_pos, "%s pos=%ld\n", tag, pos);
    ok(error == want_error, "%s errno=%d\n", tag, error);
}

static void
expect_scan_eof(const char *tag, int ret, int x, long pos, int error, int eof,
                int want_ret, int want_x, long want_pos, int want_error, int want_eof)
{
    expect_scan(tag, ret, x, pos, error, want_ret, want_x, want_pos, want_error);
    ok((eof != 0) == want_eof, "%s eof=%d\n", tag, eof);
}

static void
test_narrow_file(void)
{
    FILE *f;
    int r, x, e;
    long pos;

    f = input_file_bytes("42", 2);
    x = 0;
    errno = 7;
    r = f ? pfscanf_s(f, "%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("f8-basic", r, x, pos, e, 1, 42, 2, 7);
    if (f) fclose(f);

    f = input_file_bytes("42", 2);
    x = 0;
    errno = 7;
    r = f ? pfscanf_s(f, "", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("f8-emptyfmt", r, x, pos, e, 0, 0, 0, 7);
    if (f) fclose(f);

    f = input_file_bytes("42", 2);
    x = 0;
    errno = 7;
    r = f ? pfscanf_s(f, NULL, &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("f8-nullfmt", r, x, pos, e, EOF, 0, 0, EINVAL);
    if (f) fclose(f);

    f = input_file_bytes("", 0);
    x = 0;
    errno = 7;
    r = f ? pfscanf_s(f, "%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan_eof("f8-eof", r, x, pos, e, f ? feof(f) : 0,
                    EOF, 0, 0, 7, 1);
    if (f) fclose(f);

    f = input_file_bytes("x", 1);
    x = 0;
    errno = 7;
    r = f ? pfscanf_s(f, "%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("f8-mismatch", r, x, pos, e, 0, 0, 0, 7);
    if (f) fclose(f);
}

static void
test_wide_file(void)
{
    static const char digits16[] = { '4', 0, '2', 0 };
    static const char x16[] = { 'x', 0 };
    FILE *f;
    int r, x, e;
    long pos;

    f = input_file_bytes("42", 2);
    x = 0;
    errno = 7;
    r = f ? pfwscanf_s(f, L"%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("fwbin-asciipair", r, x, pos, e, 0, 0, 0, 7);
    if (f) fclose(f);

    f = input_file_bytes(digits16, sizeof(digits16));
    x = 0;
    errno = 7;
    r = f ? pfwscanf_s(f, L"%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("fwbin-basic", r, x, pos, e, 1, 42, 4, 7);
    if (f) fclose(f);

    f = input_text_file("42");
    x = 0;
    errno = 7;
    r = f ? pfwscanf_s(f, L"%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("fwtxt-basic", r, x, pos, e, 1, 42, 2, 7);
    if (f) fclose(f);

    f = input_file_bytes(digits16, sizeof(digits16));
    x = 0;
    errno = 7;
    r = f ? pfwscanf_s(f, L"", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("fw-emptyfmt", r, x, pos, e, 0, 0, 0, 7);
    if (f) fclose(f);

    f = input_file_bytes(digits16, sizeof(digits16));
    x = 0;
    errno = 7;
    r = f ? pfwscanf_s(f, NULL, &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("fw-nullfmt", r, x, pos, e, EOF, 0, 0, EINVAL);
    if (f) fclose(f);

    f = input_file_bytes("", 0);
    x = 0;
    errno = 7;
    r = f ? pfwscanf_s(f, L"%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan_eof("fwbin-eof", r, x, pos, e, f ? feof(f) : 0,
                    0, 0, 0, 7, 1);
    if (f) fclose(f);

    f = input_text_file("");
    x = 0;
    errno = 7;
    r = f ? pfwscanf_s(f, L"%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan_eof("fwtxt-eof", r, x, pos, e, f ? feof(f) : 0,
                    0, 0, 0, 7, 1);
    if (f) fclose(f);

    f = input_file_bytes("x", 1);
    x = 0;
    errno = 7;
    r = f ? pfwscanf_s(f, L"%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("fwbin-short", r, x, pos, e, 0, 0, 1, 7);
    if (f) fclose(f);

    f = input_file_bytes(x16, sizeof(x16));
    x = 0;
    errno = 7;
    r = f ? pfwscanf_s(f, L"%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("fwbin-mismatch", r, x, pos, e, 0, 0, 0, 7);
    if (f) fclose(f);

    f = input_text_file("x");
    x = 0;
    errno = 7;
    r = f ? pfwscanf_s(f, L"%d", &x) : -99;
    e = errno;
    pos = f ? ftell(f) : -99;
    expect_scan("fwtxt-mismatch", r, x, pos, e, 0, 0, 0, 7);
    if (f) fclose(f);
    remove("secscan-text.tmp");
}

static void
test_stdin(void)
{
    int opened, r, x, e;
    long pos;

    opened = freopen("secscan-stdin.tmp", "w+", stdin) != NULL;
    ok(opened, "in8-reopen failed\n");
    if (opened)
    {
        fputs("77", stdin);
        rewind(stdin);
        x = 0;
        errno = 7;
        r = pscanf_s("%d", &x);
        e = errno;
        pos = ftell(stdin);
        expect_scan_eof("in8-first", r, x, pos, e, feof(stdin), 1, 77, 2, 7, 1);
        x = 0;
        errno = 7;
        r = pscanf_s("%d", &x);
        e = errno;
        pos = ftell(stdin);
        expect_scan_eof("in8-second", r, x, pos, e, feof(stdin), EOF, 0, 2, 7, 1);
    }

    opened = freopen("secscan-stdin.tmp", "w+", stdin) != NULL;
    ok(opened, "inw-reopen failed\n");
    if (opened)
    {
        fputs("78", stdin);
        rewind(stdin);
        x = 0;
        errno = 7;
        r = pwscanf_s(L"%d", &x);
        e = errno;
        pos = ftell(stdin);
        expect_scan_eof("inw-first", r, x, pos, e, feof(stdin), 1, 78, 2, 7, 1);
        x = 0;
        errno = 7;
        r = pwscanf_s(L"%d", &x);
        e = errno;
        pos = ftell(stdin);
        expect_scan_eof("inw-second", r, x, pos, e, feof(stdin), 0, 0, 2, 7, 1);
    }

    opened = freopen("secscan-stdin.tmp", "w+", stdin) != NULL;
    ok(opened, "in8-nullfmt-reopen failed\n");
    if (opened)
    {
        fputs("1", stdin);
        rewind(stdin);
        x = 0;
        errno = 7;
        r = pscanf_s(NULL, &x);
        e = errno;
        pos = ftell(stdin);
        expect_scan("in8-nullfmt", r, x, pos, e, EOF, 0, 0, EINVAL);
    }

    opened = freopen("secscan-stdin.tmp", "w+", stdin) != NULL;
    ok(opened, "inw-nullfmt-reopen failed\n");
    if (opened)
    {
        fputs("1", stdin);
        rewind(stdin);
        x = 0;
        errno = 7;
        r = pwscanf_s(NULL, &x);
        e = errno;
        pos = ftell(stdin);
        expect_scan("inw-nullfmt", r, x, pos, e, EOF, 0, 0, EINVAL);
    }
}

static void
test_null_file(void)
{
    int r, x, e;

    x = 0;
    errno = 7;
    r = pfscanf_s(NULL, "%d", &x);
    e = errno;
    ok(r == EOF, "f8-nullfile ret=%d\n", r);
    ok(x == 0, "f8-nullfile x=%d\n", x);
    ok(e == EINVAL, "f8-nullfile errno=%d\n", e);

    x = 0;
    errno = 7;
    r = pfwscanf_s(NULL, L"%d", &x);
    e = errno;
    ok(r == EOF, "fw-nullfile ret=%d\n", r);
    ok(x == 0, "fw-nullfile x=%d\n", x);
    ok(e == EINVAL, "fw-nullfile errno=%d\n", e);
}

START_TEST(secure_streaminput)
{
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);

    ok(m != NULL, "load failed\n");
    if (!m)
        return;
    pfscanf_s = (FSCANF8)GetProcAddress(m, "fscanf_s");
    pfwscanf_s = (FSCANFW)GetProcAddress(m, "fwscanf_s");
    pscanf_s = (SCANF8)GetProcAddress(m, "scanf_s");
    pwscanf_s = (SCANFW)GetProcAddress(m, "wscanf_s");
    ok(pfscanf_s != NULL, "fscanf_s missing\n");
    ok(pfwscanf_s != NULL, "fwscanf_s missing\n");
    ok(pscanf_s != NULL, "scanf_s missing\n");
    ok(pwscanf_s != NULL, "wscanf_s missing\n");
    if (!pfscanf_s || !pfwscanf_s || !pscanf_s || !pwscanf_s)
    {
        skip("secure stream input export missing\n");
        return;
    }

    test_narrow_file();
    test_wide_file();
    test_stdin();
    test_null_file();
}
