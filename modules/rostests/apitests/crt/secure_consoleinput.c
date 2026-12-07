/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for secure console formatted input functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <wincon.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *CSCANF8)(const char *, ...);
typedef int (CDECL *CSCANFW)(const wchar_t *, ...);
typedef int (CDECL *CSCANF8L)(const char *, _locale_t, ...);
typedef int (CDECL *CSCANFWL)(const wchar_t *, _locale_t, ...);
typedef int (CDECL *GETCH)(void);
typedef int (CDECL *KBHIT)(void);

static CSCANF8 pcscanf_s;
static CSCANFW pcwscanf_s;
static CSCANF8L pcscanf_s_l;
static CSCANFWL pcwscanf_s_l;
static GETCH pgetch;
static GETCH pgetwch;
static KBHIT pkbhit;
static HANDLE conin;

static int
load(void)
{
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);
    if (!m)
    {
        skip("test dll missing\n");
        return 0;
    }
    pcscanf_s = (void *)GetProcAddress(m, "_cscanf_s");
    pcwscanf_s = (void *)GetProcAddress(m, "_cwscanf_s");
    pcscanf_s_l = (void *)GetProcAddress(m, "_cscanf_s_l");
    pcwscanf_s_l = (void *)GetProcAddress(m, "_cwscanf_s_l");
    pgetch = (void *)GetProcAddress(m, "_getch");
    pgetwch = (void *)GetProcAddress(m, "_getwch");
    pkbhit = (void *)GetProcAddress(m, "_kbhit");
    if (!pcscanf_s || !pcwscanf_s || !pcscanf_s_l || !pcwscanf_s_l || !pgetch || !pgetwch || !pkbhit)
    {
        skip("secure console input exports missing\n");
        return 0;
    }
    conin = CreateFileW(L"CONIN$", GENERIC_READ | GENERIC_WRITE,
                        FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (conin == INVALID_HANDLE_VALUE)
    {
        skip("console input unavailable\n");
        return 0;
    }
    return 1;
}

static int
reset_input(void)
{
    int drained = -1;
    FlushConsoleInputBuffer(conin);
    if (pkbhit())
        drained = pgetch();
    return drained;
}

static int
queue_input(const wchar_t *text)
{
    size_t i;
    for (i = 0; text[i]; i++)
    {
        INPUT_RECORD ir[2];
        DWORD written = 0;
        WORD vk = text[i] == 13 ? 0x0d : 0;

        ZeroMemory(ir, sizeof(ir));
        ir[0].EventType = KEY_EVENT;
        ir[0].Event.KeyEvent.bKeyDown = TRUE;
        ir[0].Event.KeyEvent.wRepeatCount = 1;
        ir[0].Event.KeyEvent.wVirtualKeyCode = vk;
        ir[0].Event.KeyEvent.wVirtualScanCode = 0;
        ir[0].Event.KeyEvent.uChar.UnicodeChar = text[i];
        ir[0].Event.KeyEvent.dwControlKeyState = 0;
        ir[1] = ir[0];
        ir[1].Event.KeyEvent.bKeyDown = FALSE;
        if (!WriteConsoleInputW(conin, ir, 2, &written) || written != 2)
            return 0;
    }
    return 1;
}

static void
drain_tail(int wide)
{
    queue_input(L"~");
    if (wide)
        pgetwch();
    else
        pgetch();
}

static void
hex8(const char *in, char *out)
{
    static const char hex[] = "0123456789abcdef";
    int i;
    for (i = 0; i < 8; i++)
    {
        out[i * 2] = hex[(unsigned char)in[i] >> 4];
        out[i * 2 + 1] = hex[(unsigned char)in[i] & 15];
    }
    out[16] = 0;
}

static void
hexw(const wchar_t *in, char *out)
{
    static const char hex[] = "0123456789abcdef";
    int i, j;
    for (i = 0; i < 4; i++)
    {
        unsigned v = (unsigned short)in[i];
        for (j = 0; j < 4; j++)
            out[i * 4 + j] = hex[(v >> (12 - j * 4)) & 15];
    }
    out[16] = 0;
}

static void
test_int8(const char *name, const wchar_t *input, int expected)
{
    int x = 7, r, e, q, dr;
    dr = reset_input();
    q = queue_input(input);
    errno = 7;
    r = pcscanf_s("%d", &x);
    e = errno;
    drain_tail(0);
    (void)dr;
    ok(q == 1, "%s queue=%d\n", name, q);
    ok(r == 1, "%s ret=%d\n", name, r);
    ok(e == 7, "%s errno=%d\n", name, e);
    ok(x == expected, "%s value=%d\n", name, x);
}

static void
test_intw(const char *name, const wchar_t *input, int expected)
{
    int x = 7, r, e, q, dr;
    dr = reset_input();
    q = queue_input(input);
    errno = 7;
    r = pcwscanf_s(L"%d", &x);
    e = errno;
    drain_tail(1);
    (void)dr;
    ok(q == 1, "%s queue=%d\n", name, q);
    ok(r == 1, "%s ret=%d\n", name, r);
    ok(e == 7, "%s errno=%d\n", name, e);
    ok(x == expected, "%s value=%d\n", name, x);
}

static void
test_str8(const char *name, const wchar_t *input, const char *format, unsigned size,
          int expected_ret, int expected_err, const char *expected_hex)
{
    char d[8], h[17];
    int r, e, q, dr;
    memset(d, 0x5a, sizeof(d));
    dr = reset_input();
    q = queue_input(input);
    errno = 7;
    r = pcscanf_s(format, d, size);
    e = errno;
    drain_tail(0);
    hex8(d, h);
    (void)dr;
    ok(q == 1, "%s queue=%d\n", name, q);
    ok(r == expected_ret, "%s ret=%d expected=%d\n", name, r, expected_ret);
    ok(e == expected_err, "%s errno=%d expected=%d\n", name, e, expected_err);
    ok(!strcmp(h, expected_hex), "%s bytes=%s expected=%s\n", name, h, expected_hex);
}

static void
test_strw(const char *name, const wchar_t *input, const wchar_t *format, unsigned size,
          int expected_ret, int expected_err, const char *expected_hex)
{
    wchar_t d[8];
    char h[17];
    int r, e, q, dr;
    d[0] = d[1] = d[2] = d[3] = 0x5a5a;
    d[4] = 0;
    dr = reset_input();
    q = queue_input(input);
    errno = 7;
    r = pcwscanf_s(format, d, size);
    e = errno;
    drain_tail(1);
    hexw(d, h);
    (void)dr;
    ok(q == 1, "%s queue=%d\n", name, q);
    ok(r == expected_ret, "%s ret=%d expected=%d\n", name, r, expected_ret);
    ok(e == expected_err, "%s errno=%d expected=%d\n", name, e, expected_err);
    ok(!strcmp(h, expected_hex), "%s bytes=%s expected=%s\n", name, h, expected_hex);
}

static void
test_char8(const char *name, const wchar_t *input, const char *format, unsigned size,
           int expected_ret, int expected_err, const char *expected_hex)
{
    char d[8], h[17];
    int r, e, q, dr;
    memset(d, 0x5a, sizeof(d));
    dr = reset_input();
    q = queue_input(input);
    errno = 7;
    r = pcscanf_s(format, d, size);
    e = errno;
    drain_tail(0);
    hex8(d, h);
    (void)dr;
    ok(q == 1, "%s queue=%d\n", name, q);
    ok(r == expected_ret, "%s ret=%d expected=%d\n", name, r, expected_ret);
    ok(e == expected_err, "%s errno=%d expected=%d\n", name, e, expected_err);
    ok(!strcmp(h, expected_hex), "%s bytes=%s expected=%s\n", name, h, expected_hex);
}

static void
test_charw(const char *name, const wchar_t *input, unsigned size, unsigned expected)
{
    wchar_t wc = 0x5a5a;
    int r, e, q, dr;
    dr = reset_input();
    q = queue_input(input);
    errno = 7;
    r = pcwscanf_s(L"%c", &wc, size);
    e = errno;
    drain_tail(1);
    (void)dr;
    ok(q == 1, "%s queue=%d\n", name, q);
    ok(r == 1, "%s ret=%d\n", name, r);
    ok(e == 7, "%s errno=%d\n", name, e);
    ok((unsigned short)wc == expected, "%s value=%x expected=%x\n",
       name, (unsigned short)wc, expected);
}

static void
test_narrow_widechar(const char *name, const wchar_t *input, unsigned size, unsigned expected)
{
    wchar_t wc = 0x5a5a;
    int r, e, q, dr;
    dr = reset_input();
    q = queue_input(input);
    errno = 7;
    r = pcscanf_s("%lc", &wc, size);
    e = errno;
    drain_tail(0);
    (void)dr;
    ok(q == 1, "%s queue=%d\n", name, q);
    ok(r == 1, "%s ret=%d\n", name, r);
    ok(e == 7, "%s errno=%d\n", name, e);
    ok((unsigned short)wc == expected, "%s value=%x expected=%x\n",
       name, (unsigned short)wc, expected);
}

static void
test_empty_null(void)
{
    int r, e;
    errno = 7;
    r = pcscanf_s("");
    e = errno;
    ok(r == 0, "n-empty ret=%d\n", r);
    ok(e == 7, "n-empty errno=%d\n", e);
    errno = 7;
    r = pcwscanf_s(L"");
    e = errno;
    ok(r == 0, "w-empty ret=%d\n", r);
    ok(e == 7, "w-empty errno=%d\n", e);
    errno = 7;
    r = pcscanf_s(NULL);
    e = errno;
    ok(r == -1, "n-nullfmt ret=%d\n", r);
    ok(e == EINVAL, "n-nullfmt errno=%d\n", e);
    errno = 7;
    r = pcwscanf_s(NULL);
    e = errno;
    ok(r == -1, "w-nullfmt ret=%d\n", r);
    ok(e == EINVAL, "w-nullfmt errno=%d\n", e);
}

static void
test_locale(void)
{
    int x = 7, r, e, q, dr;
    dr = reset_input();
    q = queue_input(L"456\r");
    errno = 7;
    r = pcscanf_s_l("%d", NULL, &x);
    e = errno;
    drain_tail(0);
    (void)dr;
    ok(q == 1, "n-locale-int queue=%d\n", q);
    ok(r == 1, "n-locale-int ret=%d\n", r);
    ok(e == 7, "n-locale-int errno=%d\n", e);
    ok(x == 456, "n-locale-int value=%d\n", x);
    x = 7;
    dr = reset_input();
    q = queue_input(L"457\r");
    errno = 7;
    r = pcwscanf_s_l(L"%d", NULL, &x);
    e = errno;
    drain_tail(1);
    (void)dr;
    ok(q == 1, "w-locale-int queue=%d\n", q);
    ok(r == 1, "w-locale-int ret=%d\n", r);
    ok(e == 7, "w-locale-int errno=%d\n", e);
    ok(x == 457, "w-locale-int value=%d\n", x);
}

START_TEST(secure_consoleinput)
{
    if (!load())
        return;

    test_int8("n-int", L"123\r", 123);
    test_intw("w-int", L"123\r", 123);
    test_str8("n-str-exact", L"abc\r", "%s", 4, 1, 7, "616263005a5a5a5a");
    test_strw("w-str-exact", L"abc\r", L"%s", 4, 1, 7, "0061006200630000");
    test_str8("n-str-tight", L"abc\r", "%s", 3, 0, ENOMEM, "00625a5a5a5a5a5a");
    test_strw("w-str-tight", L"abc\r", L"%s", 3, 0, ENOMEM, "000000625a5a5a5a");
    test_str8("n-str-width", L"abcd\r", "%2s", 3, 1, 7, "6162005a5a5a5a5a");
    test_strw("w-str-width", L"abcd\r", L"%2s", 3, 1, 7, "0061006200005a5a");
    test_char8("n-char-one", L"x\r", "%c", 1, 1, 7, "785a5a5a5a5a5a5a");
    test_charw("w-char-one", L"x\r", 1, 0x78);
    test_char8("n-char-two-fit", L"xy\r", "%2c", 2, 1, 7, "78795a5a5a5a5a5a");
    test_char8("n-char-two-tight", L"xy\r", "%2c", 1, 0, ENOMEM, "005a5a5a5a5a5a5a");
    test_charw("w-char-accent", L"\x00e9\r", 1, 0xe9);
    test_narrow_widechar("n-lc-accent", L"\x00e9\r", 1, 0x82);
    test_empty_null();
    test_locale();
    CloseHandle(conin);
}
