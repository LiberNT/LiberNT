/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure formatted input functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <locale.h>
#include <string.h>
#include <wchar.h>

typedef int(CDECL *SSCANF8)(const char *, const char *, ...);
typedef int(CDECL *SSCANFW)(const wchar_t *, const wchar_t *, ...);
typedef int(CDECL *SNSSCANF8)(const char *, size_t, const char *, ...);
typedef int(CDECL *SNSSCANFW)(const wchar_t *, size_t, const wchar_t *, ...);
typedef char *(CDECL *PSETLOCALE)(int, const char *);
static SSCANF8 psscanf_s;
static SSCANFW pswscanf_s;
static SNSSCANF8 psnscanf_s;
static SNSSCANFW psnwscanf_s;
static PSETLOCALE psetlocale;

static int
load(void)
{
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m)
        return 0;
    psscanf_s = (void *)GetProcAddress(m, "sscanf_s");
    ok(psscanf_s != NULL, "sscanf_s missing\n");
    pswscanf_s = (void *)GetProcAddress(m, "swscanf_s");
    ok(pswscanf_s != NULL, "swscanf_s missing\n");
    psnscanf_s = (void *)GetProcAddress(m, "_snscanf_s");
    ok(psnscanf_s != NULL, "_snscanf_s missing\n");
    psnwscanf_s = (void *)GetProcAddress(m, "_snwscanf_s");
    ok(psnwscanf_s != NULL, "_snwscanf_s missing\n");
    psetlocale = (void *)GetProcAddress(m, "setlocale");
    return psscanf_s && pswscanf_s && psnscanf_s && psnwscanf_s;
}

static void
fill8(char *d)
{
    memset(d, 0x5a, 16);
}
static void
fillw(wchar_t *d)
{
    int i;
    for (i = 0; i < 16; i++)
        d[i] = L'Z';
}
static void
test_bounded_float(void)
{
    static const struct
    {
        unsigned length;
        int assignments;
        int character;
    } cases[] = {{2, 1, 'Z'}, {3, 1, 'Z'}, {4, 2, 0}, {5, 2, 0}};
    unsigned i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i)
    {
        char ch = 'Z';
        wchar_t wc = L'Z';
        float value = 0;
        int count = -1;
        int result = psnscanf_s("1.5\0X", cases[i].length, "%f%n%c", &value, &count, &ch, 1u);
        ok(result == cases[i].assignments && ch == cases[i].character, "length %u: narrow returned %d, character %#x\n",
           cases[i].length, result, ch);
        ok(count == (cases[i].length == 2 ? 2 : 3) && value == (cases[i].length == 2 ? 1.f : 1.5f),
           "length %u: narrow consumed %d, value %f\n", cases[i].length, count, value);
        value = 0;
        count = -1;
        result = psnwscanf_s(L"1.5\0X", cases[i].length, L"%f%n%c", &value, &count, &wc, 1u);
        ok(result == cases[i].assignments && wc == cases[i].character, "length %u: wide returned %d, character %#x\n",
           cases[i].length, result, wc);
        ok(count == (cases[i].length == 2 ? 2 : 3) && value == (cases[i].length == 2 ? 1.f : 1.5f),
           "length %u: wide consumed %d, value %f\n", cases[i].length, count, value);
    }
}

static void
test_legacy_lexical(void)
{
    char d[16];
    wchar_t w[16];
    int x, y, r, e;
    float f;

    fill8(d);
    f = 9;
    errno = 0;
    r = psscanf_s("infx", "%f%c", &f, d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-floatinf ret=%d\n", r);
    ok(e == 0, "n-floatinf errno=%d\n", e);
    ok(f == 9, "n-floatinf f=%f\n", f);
    ok(!memcmp(d, "ZZZZZ", 5), "n-floatinf destination differs\n");
    fill8(d);
    f = 9;
    errno = 0;
    r = psscanf_s("infinityx", "%f%c", &f, d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-floatinfinity ret=%d\n", r);
    ok(e == 0, "n-floatinfinity errno=%d\n", e);
    ok(f == 9, "n-floatinfinity f=%f\n", f);
    ok(!memcmp(d, "ZZZZZ", 5), "n-floatinfinity destination differs\n");
    fill8(d);
    f = 9;
    errno = 0;
    r = psscanf_s("nanx", "%f%c", &f, d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-floatnan ret=%d\n", r);
    ok(e == 0, "n-floatnan errno=%d\n", e);
    ok(f == 9, "n-floatnan f=%f\n", f);
    ok(!memcmp(d, "ZZZZZ", 5), "n-floatnan destination differs\n");
    fill8(d);
    f = 9;
    errno = 0;
    r = psscanf_s("-infx", "%f%c", &f, d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-floatneginf ret=%d\n", r);
    ok(e == 0, "n-floatneginf errno=%d\n", e);
    ok(f == 9, "n-floatneginf f=%f\n", f);
    ok(!memcmp(d, "ZZZZZ", 5), "n-floatneginf destination differs\n");
    fill8(d);
    f = 9;
    errno = 0;
    r = psscanf_s("0x1p2x", "%f%c", &f, d, (unsigned)1);
    e = errno;
    ok(r == 2, "n-hexfloat ret=%d\n", r);
    ok(e == 0, "n-hexfloat errno=%d\n", e);
    ok(f == 0.0f, "n-hexfloat f=%f\n", f);
    ok(!memcmp(d, "xZZZZ", 5), "n-hexfloat destination differs\n");
    x = 0;
    f = 9;
    errno = 0;
    r = psscanf_s("0x1p2", "%f%n", &f, &x);
    e = errno;
    ok(r == 1, "n-hexfloatcount ret=%d\n", r);
    ok(e == 0, "n-hexfloatcount errno=%d\n", e);
    ok(f == 0.0f && x == 1, "n-hexfloatcount values=%f,%d\n", f, x);
    f = 0;
    errno = 0;
    r = psscanf_s("1.5", "%a", &f);
    e = errno;
    ok(r == 0, "n-scanfa ret=%d\n", r);
    ok(e == EINVAL, "n-scanfa errno=%d\n", e);
    ok(f == 0.0f, "n-scanfa f=%f\n", f);

    fill8(d);
    errno = 0;
    r = psscanf_s("aX", "%a%c", d, (unsigned)1);
    e = errno;
    ok(r == 1, "n-invalida-match ret=%d\n", r);
    ok(e == 0, "n-invalida-match errno=%d\n", e);
    ok((unsigned char)d[0] == 'X', "n-invalida-match byte=%02x\n", (unsigned char)d[0]);
    x = 0;
    errno = 0;
    r = psscanf_s("q7", "%q%d", &x);
    e = errno;
    ok(r == 1, "n-invalidq-match ret=%d\n", r);
    ok(e == 0, "n-invalidq-match errno=%d\n", e);
    ok(x == 7, "n-invalidq-match x=%d\n", x);
    x = 0;
    errno = 0;
    r = psscanf_s("x7", "%q%d", &x);
    e = errno;
    ok(r == 0, "n-invalidq-miss ret=%d\n", r);
    ok(e == EINVAL, "n-invalidq-miss errno=%d\n", e);
    ok(x == 0, "n-invalidq-miss x=%d\n", x);

    fill8(d);
    x = 7;
    errno = 0;
    r = psscanf_s("0xg", "%i%c", &x, d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-int0xi ret=%d\n", r);
    ok(e == 0, "n-int0xi errno=%d\n", e);
    ok(x == 7, "n-int0xi x=%d\n", x);
    ok(!memcmp(d, "ZZZZZ", 5), "n-int0xi destination differs\n");
    fill8(d);
    x = 7;
    errno = 0;
    r = psscanf_s("0xg", "%x%c", &x, d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-int0xx ret=%d\n", r);
    ok(e == 0, "n-int0xx errno=%d\n", e);
    ok(x == 7, "n-int0xx x=%d\n", x);
    ok(!memcmp(d, "ZZZZZ", 5), "n-int0xx destination differs\n");
    fill8(d);
    x = 7;
    errno = 0;
    r = psscanf_s("-0xg", "%i%c", &x, d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-intneg0x ret=%d\n", r);
    ok(e == 0, "n-intneg0x errno=%d\n", e);
    ok(x == 7, "n-intneg0x x=%d\n", x);
    ok(!memcmp(d, "ZZZZZ", 5), "n-intneg0x destination differs\n");
    x = 7;
    y = 0;
    errno = 0;
    r = psscanf_s("0x", "%i%n", &x, &y);
    e = errno;
    ok(r == EOF, "n-int0xend ret=%d\n", r);
    ok(e == 0, "n-int0xend errno=%d\n", e);
    ok(x == 7 && y == 0, "n-int0xend values=%d,%d\n", x, y);
    fill8(d);
    x = 7;
    errno = 0;
    r = psscanf_s("0xg", "%2i%c", &x, d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-int0xw2 ret=%d\n", r);
    ok(e == 0, "n-int0xw2 errno=%d\n", e);
    ok(x == 7, "n-int0xw2 x=%d\n", x);
    ok(!memcmp(d, "ZZZZZ", 5), "n-int0xw2 destination differs\n");
    fill8(d);
    x = 7;
    errno = 0;
    r = psscanf_s("0xg", "%3i%c", &x, d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-int0xw3 ret=%d\n", r);
    ok(e == 0, "n-int0xw3 errno=%d\n", e);
    ok(x == 7, "n-int0xw3 x=%d\n", x);
    ok(!memcmp(d, "ZZZZZ", 5), "n-int0xw3 destination differs\n");

    fill8(d);
    errno = 0;
    r = psscanf_s("abcd", "%[a-c]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setrange ret=%d\n", r);
    ok(e == 0, "n-setrange errno=%d\n", e);
    ok(!strcmp(d, "abc"), "n-setrange out=%s\n", d);
    ok(!memcmp(d, "abc\0ZZZZ", 8), "n-setrange destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abcd", "%[c-a]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setrevrange ret=%d\n", r);
    ok(e == 0, "n-setrevrange errno=%d\n", e);
    ok(!strcmp(d, "abc"), "n-setrevrange out=%s\n", d);
    ok(!memcmp(d, "abc\0ZZZZ", 8), "n-setrevrange destination differs\n");

    x = 7;
    errno = 0;
    r = psscanf_s("+", "%d", &x);
    e = errno;
    ok(r == EOF, "n-intsignend ret=%d\n", r);
    ok(e == 0, "n-intsignend errno=%d\n", e);
    ok(x == 7, "n-intsignend x=%d\n", x);
    x = 7;
    errno = 0;
    r = psscanf_s("-", "%d", &x);
    e = errno;
    ok(r == EOF, "n-intnegend ret=%d\n", r);
    ok(e == 0, "n-intnegend errno=%d\n", e);
    ok(x == 7, "n-intnegend x=%d\n", x);
    x = 7;
    errno = 0;
    r = psscanf_s("0x", "%x", &x);
    e = errno;
    ok(r == EOF, "n-inthexend ret=%d\n", r);
    ok(e == 0, "n-inthexend errno=%d\n", e);
    ok(x == 7, "n-inthexend x=%d\n", x);
    x = 7;
    errno = 0;
    r = psscanf_s("+x", "%d", &x);
    e = errno;
    ok(r == 0, "n-intsignbad ret=%d\n", r);
    ok(e == 0, "n-intsignbad errno=%d\n", e);
    ok(x == 7, "n-intsignbad x=%d\n", x);

    fillw(w);
    f = 9;
    errno = 0;
    r = pswscanf_s(L"infx", L"%f%c", &f, w, (unsigned)1);
    e = errno;
    ok(r == 0, "w-floatinf ret=%d\n", r);
    ok(e == 0, "w-floatinf errno=%d\n", e);
    ok(f == 9, "w-floatinf f=%f\n", f);
    ok(!memcmp(w, L"ZZZZZ", 5 * sizeof(*w)), "w-floatinf destination differs\n");
    fillw(w);
    f = 9;
    errno = 0;
    r = pswscanf_s(L"0x1p2x", L"%f%c", &f, w, (unsigned)1);
    e = errno;
    ok(r == 2, "w-hexfloat ret=%d\n", r);
    ok(e == 0, "w-hexfloat errno=%d\n", e);
    ok(f == 0.0f, "w-hexfloat f=%f\n", f);
    ok(!memcmp(w, L"xZZZZ", 5 * sizeof(*w)), "w-hexfloat destination differs\n");
    fillw(w);
    x = 7;
    errno = 0;
    r = pswscanf_s(L"0xg", L"%i%c", &x, w, (unsigned)1);
    e = errno;
    ok(r == 0, "w-int0xi ret=%d\n", r);
    ok(e == 0, "w-int0xi errno=%d\n", e);
    ok(x == 7, "w-int0xi x=%d\n", x);
    ok(!memcmp(w, L"ZZZZZ", 5 * sizeof(*w)), "w-int0xi destination differs\n");
    x = 7;
    y = 0;
    errno = 0;
    r = pswscanf_s(L"0x", L"%i%n", &x, &y);
    e = errno;
    ok(r == 0, "w-int0xend ret=%d\n", r);
    ok(e == 0, "w-int0xend errno=%d\n", e);
    ok(x == 7 && y == 0, "w-int0xend values=%d,%d\n", x, y);
    x = 7;
    errno = 0;
    r = pswscanf_s(L"+", L"%d", &x);
    e = errno;
    ok(r == 0, "w-intsignend ret=%d\n", r);
    ok(e == 0, "w-intsignend errno=%d\n", e);
    ok(x == 7, "w-intsignend x=%d\n", x);
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abcd", L"%[a-c]", w, (unsigned)8);
    e = errno;
    ok(r == 1, "w-setrange ret=%d\n", r);
    ok(e == 0, "w-setrange errno=%d\n", e);
    ok(!wcscmp(w, L"abc"), "w-setrange differs\n");
    ok(!memcmp(w, L"abc\0ZZ", 6 * sizeof(*w)), "w-setrange destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abcd", L"%[c-a]", w, (unsigned)8);
    e = errno;
    ok(r == 1, "w-setrevrange ret=%d\n", r);
    ok(e == 0, "w-setrevrange errno=%d\n", e);
    ok(!wcscmp(w, L"abc"), "w-setrevrange differs\n");
    ok(!memcmp(w, L"abc\0ZZ", 6 * sizeof(*w)), "w-setrevrange destination differs\n");
}

static void
test_literal_edges(void)
{
    int x, r, e;

    x = 0;
    errno = 0;
    r = psscanf_s("%7", "%%%d", &x);
    e = errno;
    ok(r == 1, "n-pctmatch ret=%d\n", r);
    ok(e == 0, "n-pctmatch errno=%d\n", e);
    ok(x == 7, "n-pctmatch x=%d\n", x);
    x = 0;
    errno = 0;
    r = psscanf_s("x7", "%%%d", &x);
    e = errno;
    ok(r == 0, "n-pctmiss ret=%d\n", r);
    ok(e == 0, "n-pctmiss errno=%d\n", e);
    ok(x == 0, "n-pctmiss x=%d\n", x);
    x = 0;
    errno = 0;
    r = psscanf_s(" %7", "%%%d", &x);
    e = errno;
    ok(r == 0, "n-pctspace ret=%d\n", r);
    ok(e == 0, "n-pctspace errno=%d\n", e);
    ok(x == 0, "n-pctspace x=%d\n", x);
    x = 0;
    errno = 0;
    r = psscanf_s(" q7", "%q%d", &x);
    e = errno;
    ok(r == 1, "n-invalidqspace ret=%d\n", r);
    ok(e == 0, "n-invalidqspace errno=%d\n", e);
    ok(x == 7, "n-invalidqspace x=%d\n", x);
    x = 0;
    errno = 0;
    r = psscanf_s(" ", "%q%d", &x);
    e = errno;
    ok(r == EOF, "n-invalidqeof ret=%d\n", r);
    ok(e == 0, "n-invalidqeof errno=%d\n", e);
    ok(x == 0, "n-invalidqeof x=%d\n", x);
    x = 0;
    errno = 0;
    r = psscanf_s(" ", "%%%d", &x);
    e = errno;
    ok(r == 0, "n-pcteof ret=%d\n", r);
    ok(e == 0, "n-pcteof errno=%d\n", e);
    ok(x == 0, "n-pcteof x=%d\n", x);
    x = 0;
    errno = 0;
    r = pswscanf_s(L" %7", L"%%%d", &x);
    e = errno;
    ok(r == 0, "w-pctspace ret=%d\n", r);
    ok(e == 0, "w-pctspace errno=%d\n", e);
    ok(x == 0, "w-pctspace x=%d\n", x);
    x = 0;
    errno = 0;
    r = pswscanf_s(L" ", L"%q%d", &x);
    e = errno;
    ok(r == 0, "w-invalidqeof ret=%d\n", r);
    ok(e == 0, "w-invalidqeof errno=%d\n", e);
    ok(x == 0, "w-invalidqeof x=%d\n", x);
}

static void
test_integer_overflow(void)
{
    int x, r, e;
    unsigned ux;

    x = 0;
    errno = 0;
    r = psscanf_s("2147483647", "%d", &x);
    e = errno;
    ok(r == 1, "n-intmax ret=%d\n", r);
    ok(e == 0, "n-intmax errno=%d\n", e);
    ok((unsigned)x == 0x7fffffffu, "n-intmax x=%08x\n", (unsigned)x);
    x = 0;
    errno = 0;
    r = psscanf_s("2147483648", "%d", &x);
    e = errno;
    ok(r == 1, "n-intover ret=%d\n", r);
    ok(e == 0, "n-intover errno=%d\n", e);
    ok((unsigned)x == 0x80000000u, "n-intover x=%08x\n", (unsigned)x);
    x = 0;
    errno = 0;
    r = psscanf_s("-2147483648", "%d", &x);
    e = errno;
    ok(r == 1, "n-intmin ret=%d\n", r);
    ok(e == 0, "n-intmin errno=%d\n", e);
    ok((unsigned)x == 0x80000000u, "n-intmin x=%08x\n", (unsigned)x);
    x = 0;
    errno = 0;
    r = psscanf_s("-2147483649", "%d", &x);
    e = errno;
    ok(r == 1, "n-intunder ret=%d\n", r);
    ok(e == 0, "n-intunder errno=%d\n", e);
    ok((unsigned)x == 0x7fffffffu, "n-intunder x=%08x\n", (unsigned)x);
    ux = 0;
    errno = 0;
    r = psscanf_s("4294967295", "%u", &ux);
    e = errno;
    ok(r == 1, "n-uintmax ret=%d\n", r);
    ok(e == 0, "n-uintmax errno=%d\n", e);
    ok(ux == 0xffffffffu, "n-uintmax x=%08x\n", ux);
    ux = 0;
    errno = 0;
    r = psscanf_s("4294967296", "%u", &ux);
    e = errno;
    ok(r == 1, "n-uintover ret=%d\n", r);
    ok(e == 0, "n-uintover errno=%d\n", e);
    ok(ux == 0, "n-uintover x=%08x\n", ux);
    ux = 0;
    errno = 0;
    r = psscanf_s("ffffffff", "%x", &ux);
    e = errno;
    ok(r == 1, "n-hexmax ret=%d\n", r);
    ok(e == 0, "n-hexmax errno=%d\n", e);
    ok(ux == 0xffffffffu, "n-hexmax x=%08x\n", ux);
    ux = 0;
    errno = 0;
    r = psscanf_s("100000000", "%x", &ux);
    e = errno;
    ok(r == 1, "n-hexover ret=%d\n", r);
    ok(e == 0, "n-hexover errno=%d\n", e);
    ok(ux == 0, "n-hexover x=%08x\n", ux);
    x = 0;
    errno = 0;
    r = pswscanf_s(L"2147483648", L"%d", &x);
    e = errno;
    ok(r == 1, "w-intover ret=%d\n", r);
    ok(e == 0, "w-intover errno=%d\n", e);
    ok((unsigned)x == 0x80000000u, "w-intover x=%08x\n", (unsigned)x);
    x = 0;
    errno = 0;
    r = pswscanf_s(L"-2147483649", L"%d", &x);
    e = errno;
    ok(r == 1, "w-intunder ret=%d\n", r);
    ok(e == 0, "w-intunder errno=%d\n", e);
    ok((unsigned)x == 0x7fffffffu, "w-intunder x=%08x\n", (unsigned)x);
    ux = 0;
    errno = 0;
    r = pswscanf_s(L"4294967296", L"%u", &ux);
    e = errno;
    ok(r == 1, "w-uintover ret=%d\n", r);
    ok(e == 0, "w-uintover errno=%d\n", e);
    ok(ux == 0, "w-uintover x=%08x\n", ux);
    ux = 0;
    errno = 0;
    r = pswscanf_s(L"100000000", L"%x", &ux);
    e = errno;
    ok(r == 1, "w-hexover ret=%d\n", r);
    ok(e == 0, "w-hexover errno=%d\n", e);
    ok(ux == 0, "w-hexover x=%08x\n", ux);
}


static void
test_scanset_edges(void)
{
    char d[16];
    wchar_t w[16];
    int x, r, e;

    fill8(d);
    errno = 0;
    r = psscanf_s("]x", "%[]]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setclose ret=%d\n", r);
    ok(e == 0, "n-setclose errno=%d\n", e);
    ok((unsigned char)d[0] == ']' && d[1] == 0, "n-setclose bytes=%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1]);
    fill8(d);
    errno = 0;
    r = psscanf_s("]x", "%[]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setopenclose ret=%d\n", r);
    ok(e == 0, "n-setopenclose errno=%d\n", e);
    ok((unsigned char)d[0] == ']' && (unsigned char)d[1] == 'x' && d[2] == 0,
       "n-setopenclose bytes=%02x,%02x,%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3]);
    fill8(d);
    errno = 0;
    r = psscanf_s("x", "%[]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setopenmiss ret=%d\n", r);
    ok(e == 0, "n-setopenmiss errno=%d\n", e);
    ok((unsigned char)d[0] == 'x' && d[1] == 0, "n-setopenmiss bytes=%02x,%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2]);
    fill8(d);
    errno = 0;
    r = psscanf_s("ax", "%[a", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setunterminated ret=%d\n", r);
    ok(e == 0, "n-setunterminated errno=%d\n", e);
    ok((unsigned char)d[0] == 'a' && (unsigned char)d[1] == 'x' && d[2] == 0,
       "n-setunterminated bytes=%02x,%02x,%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3]);
    fill8(d);
    errno = 0;
    r = psscanf_s("x y", "%[]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setopenspace ret=%d\n", r);
    ok(e == 0, "n-setopenspace errno=%d\n", e);
    ok(!memcmp(d, "x y\0Z", 5), "n-setopenspace bytes=%02x,%02x,%02x,%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3], (unsigned char)d[4]);
    fill8(d);
    errno = 0;
    r = psscanf_s("a x", "%[a", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setunterminatedspace ret=%d\n", r);
    ok(e == 0, "n-setunterminatedspace errno=%d\n", e);
    ok(!memcmp(d, "a x\0Z", 5), "n-setunterminatedspace bytes=%02x,%02x,%02x,%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3], (unsigned char)d[4]);

    fill8(d);
    errno = 0;
    r = psscanf_s("abc]", "%[^]", d, (unsigned)8);
    e = errno;
    ok(r == 0, "n-setinvopen ret=%d\n", r);
    ok(e == 0, "n-setinvopen errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-setinvopen destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abc]", "%[^]]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setinvclose ret=%d\n", r);
    ok(e == 0, "n-setinvclose errno=%d\n", e);
    ok(!memcmp(d, "abc\0Z", 5), "n-setinvclose bytes=%02x,%02x,%02x,%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3], (unsigned char)d[4]);

    fill8(d);
    errno = 0;
    r = psscanf_s("-a", "%[a-]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-settraildash ret=%d\n", r);
    ok(e == 0, "n-settraildash errno=%d\n", e);
    ok(!memcmp(d, "-a\0Z", 4), "n-settraildash bytes=%02x,%02x,%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3]);
    fill8(d);
    errno = 0;
    r = psscanf_s("-a", "%[-a]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setleaddash ret=%d\n", r);
    ok(e == 0, "n-setleaddash errno=%d\n", e);
    ok(!memcmp(d, "-a\0Z", 4), "n-setleaddash bytes=%02x,%02x,%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3]);
    fill8(d);
    errno = 0;
    r = psscanf_s("-", "%[a-b-c]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setdashrange ret=%d\n", r);
    ok(e == 0, "n-setdashrange errno=%d\n", e);
    ok((unsigned char)d[0] == '-' && d[1] == 0, "n-setdashrange bytes=%02x,%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2]);
    fill8(d);
    errno = 0;
    r = psscanf_s("c", "%[a-b-c]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setafterrange ret=%d\n", r);
    ok(e == 0, "n-setafterrange errno=%d\n", e);
    ok((unsigned char)d[0] == 'c' && d[1] == 0, "n-setafterrange bytes=%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1]);
    fill8(d);
    errno = 0;
    r = psscanf_s("5", "%[a-b-c]", d, (unsigned)8);
    e = errno;
    ok(r == 0, "n-setrangeliteral ret=%d\n", r);
    ok(e == 0, "n-setrangeliteral errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-setrangeliteral destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("-", "%[^a-b-c]", d, (unsigned)8);
    e = errno;
    ok(r == 0, "n-setinvdashrange ret=%d\n", r);
    ok(e == 0, "n-setinvdashrange errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-setinvdashrange destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"-", L"%[a-b-c]", w, (unsigned)8);
    e = errno;
    ok(r == 1, "w-setdashrange ret=%d\n", r);
    ok(e == 0, "w-setdashrange errno=%d\n", e);
    ok(w[0] == L'-' && w[1] == 0, "w-setdashrange characters=%04x,%04x\n", w[0], w[1]);

    fill8(d);
    errno = 0;
    r = psscanf_s("abc", "%1[abc]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setwidth1 ret=%d\n", r);
    ok(e == 0, "n-setwidth1 errno=%d\n", e);
    ok((unsigned char)d[0] == 'a' && d[1] == 0, "n-setwidth1 bytes=%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1]);
    fill8(d);
    errno = 0;
    r = psscanf_s("abc", "%0[abc]", d, (unsigned)8);
    e = errno;
    ok(r == 0, "n-setwidth0 ret=%d\n", r);
    ok(e == 0, "n-setwidth0 errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-setwidth0 destination differs\n");

    fill8(d);
    errno = 0;
    r = psscanf_s("", "%[abc]", d, (unsigned)8);
    e = errno;
    ok(r == EOF, "n-seteof ret=%d\n", r);
    ok(e == 0, "n-seteof errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-seteof destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"", L"%[abc]", w, (unsigned)8);
    e = errno;
    ok(r == 0, "w-seteof ret=%d\n", r);
    ok(e == 0, "w-seteof errno=%d\n", e);
    ok(!memcmp(w, L"ZZZZZ", 5 * sizeof(*w)), "w-seteof destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s(" ", " %[abc]", d, (unsigned)8);
    e = errno;
    ok(r == EOF, "n-setwseof ret=%d\n", r);
    ok(e == 0, "n-setwseof errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-setwseof destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L" ", L" %[abc]", w, (unsigned)8);
    e = errno;
    ok(r == 0, "w-setwseof ret=%d\n", r);
    ok(e == 0, "w-setwseof errno=%d\n", e);
    ok(!memcmp(w, L"ZZZZZ", 5 * sizeof(*w)), "w-setwseof destination differs\n");
    fill8(d);
    x = 7;
    errno = 0;
    r = psscanf_s("1", "%d%[abc]", &x, d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setafterint ret=%d\n", r);
    ok(e == 0, "n-setafterint errno=%d\n", e);
    ok(x == 1, "n-setafterint x=%d\n", x);
    ok(!memcmp(d, "ZZZZZ", 5), "n-setafterint destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abc", "%*s%[abc]", d, (unsigned)8);
    e = errno;
    ok(r == 0, "n-setaftersuppresseof ret=%d\n", r);
    ok(e == 0, "n-setaftersuppresseof errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-setaftersuppresseof destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abc", L"%*s%[abc]", w, (unsigned)8);
    e = errno;
    ok(r == 0, "w-setaftersuppresseof ret=%d\n", r);
    ok(e == 0, "w-setaftersuppresseof errno=%d\n", e);
    ok(!memcmp(w, L"ZZZZZ", 5 * sizeof(*w)), "w-setaftersuppresseof destination differs\n");

    fill8(d);
    errno = 0;
    r = psscanf_s("x", "%[abc]", d, (unsigned)8);
    e = errno;
    ok(r == 0, "n-setmiss ret=%d\n", r);
    ok(e == 0, "n-setmiss errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-setmiss destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"x", L"%[abc]", w, (unsigned)8);
    e = errno;
    ok(r == 0, "w-setmiss ret=%d\n", r);
    ok(e == 0, "w-setmiss errno=%d\n", e);
    ok(!memcmp(w, L"ZZZZZ", 5 * sizeof(*w)), "w-setmiss destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("\xa0x", "%[\xa0]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-sethigh ret=%d\n", r);
    ok(e == 0, "n-sethigh errno=%d\n", e);
    ok((unsigned char)d[0] == 0xa0 && d[1] == 0, "n-sethigh bytes=%02x,%02x\n",
       (unsigned char)d[0], (unsigned char)d[1]);
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"\x20acx", L"%[\x20ac]", w, (unsigned)8);
    e = errno;
    ok(r == 1, "w-seteuro ret=%d\n", r);
    ok(e == 0, "w-seteuro errno=%d\n", e);
    ok(w[0] == 0x20ac && w[1] == 0, "w-seteuro characters=%04x,%04x\n", w[0], w[1]);
}

static void
test_zero_width(void)
{
    char d[16];
    wchar_t w[16];
    int x, r, e;
    float f;
    char ch;
    wchar_t wc;

    x = 7;
    errno = 0;
    r = psscanf_s("123", "%0d", &x);
    e = errno;
    ok(r == 0, "n-intwidth0 ret=%d\n", r);
    ok(e == 0, "n-intwidth0 errno=%d\n", e);
    ok(x == 7, "n-intwidth0 x=%d\n", x);
    x = 7;
    errno = 0;
    r = pswscanf_s(L"123", L"%0d", &x);
    e = errno;
    ok(r == 0, "w-intwidth0 ret=%d\n", r);
    ok(e == 0, "w-intwidth0 errno=%d\n", e);
    ok(x == 7, "w-intwidth0 x=%d\n", x);
    x = 7;
    errno = 0;
    r = psscanf_s("ff", "%0x", &x);
    e = errno;
    ok(r == 0, "n-hexwidth0 ret=%d\n", r);
    ok(e == 0, "n-hexwidth0 errno=%d\n", e);
    ok(x == 7, "n-hexwidth0 x=%d\n", x);
    f = 9;
    errno = 0;
    r = psscanf_s("1.5", "%0f", &f);
    e = errno;
    ok(r == 0, "n-floatwidth0 ret=%d\n", r);
    ok(e == 0, "n-floatwidth0 errno=%d\n", e);
    ok(f == 9, "n-floatwidth0 f=%f\n", f);

    fill8(d);
    errno = 0;
    r = psscanf_s("abc", "%0s", d, (unsigned)8);
    e = errno;
    ok(r == 0, "n-strwidth0 ret=%d\n", r);
    ok(e == 0, "n-strwidth0 errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-strwidth0 destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abc", L"%0s", w, (unsigned)8);
    e = errno;
    ok(r == 0, "w-strwidth0 ret=%d\n", r);
    ok(e == 0, "w-strwidth0 errno=%d\n", e);
    ok(!memcmp(w, L"ZZZZZ", 5 * sizeof(*w)), "w-strwidth0 destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("x", "%0c", d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-charwidth0 ret=%d\n", r);
    ok(e == 0, "n-charwidth0 errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-charwidth0 destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"x", L"%0[abc]", w, (unsigned)8);
    e = errno;
    ok(r == 0, "w-setwidth0 ret=%d\n", r);
    ok(e == 0, "w-setwidth0 errno=%d\n", e);
    ok(!memcmp(w, L"ZZZZZ", 5 * sizeof(*w)), "w-setwidth0 destination differs\n");

    x = 0;
    errno = 0;
    r = psscanf_s("123", "%01d", &x);
    e = errno;
    ok(r == 1, "n-intwidth01 ret=%d\n", r);
    ok(e == 0, "n-intwidth01 errno=%d\n", e);
    ok(x == 1, "n-intwidth01 x=%d\n", x);
    x = 7;
    errno = 0;
    r = psscanf_s("123", "%00d", &x);
    e = errno;
    ok(r == 0, "n-intwidth00 ret=%d\n", r);
    ok(e == 0, "n-intwidth00 errno=%d\n", e);
    ok(x == 7, "n-intwidth00 x=%d\n", x);

    ch = 'Z';
    errno = 0;
    r = psscanf_s("123x", "%*0d%c", &ch, (unsigned)1);
    e = errno;
    ok(r == 0, "n-suppressintwidth0 ret=%d\n", r);
    ok(e == 0, "n-suppressintwidth0 errno=%d\n", e);
    ok(ch == 'Z', "n-suppressintwidth0 ch=%02x\n", (unsigned char)ch);
    ch = 'Z';
    errno = 0;
    r = psscanf_s("abcx", "%*0[abc]%c", &ch, (unsigned)1);
    e = errno;
    ok(r == 0, "n-suppresssetwidth0 ret=%d\n", r);
    ok(e == 0, "n-suppresssetwidth0 errno=%d\n", e);
    ok(ch == 'Z', "n-suppresssetwidth0 ch=%02x\n", (unsigned char)ch);
    wc = L'Z';
    errno = 0;
    r = pswscanf_s(L"123x", L"%*0d%c", &wc, (unsigned)1);
    e = errno;
    ok(r == 0, "w-suppressintwidth0 ret=%d\n", r);
    ok(e == 0, "w-suppressintwidth0 errno=%d\n", e);
    ok(wc == L'Z', "w-suppressintwidth0 ch=%04x\n", wc);

    fill8(d);
    errno = 0;
    r = psscanf_s("abc", "%[abc]", d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-setsize1 ret=%d\n", r);
    ok(e == ENOMEM, "n-setsize1 errno=%d\n", e);
    ok(!memcmp(d, "\0ZZZZ", 5), "n-setsize1 destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abc", "%[abc]", d, (unsigned)0);
    e = errno;
    ok(r == 0, "n-setsize0 ret=%d\n", r);
    ok(e == ENOMEM, "n-setsize0 errno=%d\n", e);
    ok(!memcmp(d, "\0ZZZZ", 5), "n-setsize0 destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abc", L"%[abc]", w, (unsigned)1);
    e = errno;
    ok(r == 0, "w-setsize1 ret=%d\n", r);
    ok(e == ENOMEM, "w-setsize1 errno=%d\n", e);
    ok(!memcmp(w, L"\0ZZZZ", 5 * sizeof(*w)), "w-setsize1 destination differs\n");

    ch = 'Z';
    errno = 0;
    r = psscanf_s("abcx", "%*[abc]%c", &ch, (unsigned)1);
    e = errno;
    ok(r == 1, "n-suppressset ret=%d\n", r);
    ok(e == 0, "n-suppressset errno=%d\n", e);
    ok(ch == 'x', "n-suppressset ch=%02x\n", (unsigned char)ch);
    wc = L'Z';
    errno = 0;
    r = pswscanf_s(L"abcx", L"%*[abc]%c", &wc, (unsigned)1);
    e = errno;
    ok(r == 1, "w-suppressset ret=%d\n", r);
    ok(e == 0, "w-suppressset errno=%d\n", e);
    ok(wc == L'x', "w-suppressset ch=%04x\n", wc);
}


static void
test_character_encoding(void)
{
    char d[16];
    wchar_t w[16];
    char in80[] = { (char)0x80, 0 };
    char in80x[] = { (char)0x80, 'x', 0 };
    int r, e;
    char ch;
    wchar_t wc;

    ch = 'Z';
    errno = 0;
    r = pswscanf_s(L"x", L"%hc", &ch, (unsigned)1);
    e = errno;
    ok(r == 1, "w-ncharascii ret=%d\n", r);
    ok(e == 0, "w-ncharascii errno=%d\n", e);
    ok(ch == 'x', "w-ncharascii ch=%02x\n", (unsigned char)ch);
    ch = 'Z';
    errno = 0;
    r = pswscanf_s(L"\x20ac", L"%hc", &ch, (unsigned)1);
    e = errno;
    ok(r == 0, "w-nchareuro ret=%d\n", r);
    ok(e == EILSEQ, "w-nchareuro errno=%d\n", e);
    ok(ch == 0, "w-nchareuro ch=%02x\n", (unsigned char)ch);
    ch = 'Z';
    errno = 0;
    r = pswscanf_s(L"\xe9", L"%hc", &ch, (unsigned)1);
    e = errno;
    ok(r == 1, "w-nchare9 ret=%d\n", r);
    ok(e == 0, "w-nchare9 errno=%d\n", e);
    ok((unsigned char)ch == 0xe9, "w-nchare9 ch=%02x\n", (unsigned char)ch);
    fill8(d);
    errno = 0;
    r = pswscanf_s(L"\x20ac", L"%hs", d, (unsigned)8);
    e = errno;
    ok(r == 0, "w-nstreuroonly ret=%d\n", r);
    ok(e == EILSEQ, "w-nstreuroonly errno=%d\n", e);
    ok((unsigned char)d[0] == 0, "w-nstreuroonly byte0=%02x\n", (unsigned char)d[0]);
    ok((unsigned char)d[1] == 'Z', "w-nstreuroonly byte1=%02x\n", (unsigned char)d[1]);
    fill8(d);
    errno = 0;
    r = pswscanf_s(L"\x20acx", L"%2hc", d, (unsigned)2);
    e = errno;
    ok(r == 1, "w-nchar2eurox ret=%d\n", r);
    ok(e == EILSEQ, "w-nchar2eurox errno=%d\n", e);
    ok((unsigned char)d[0] == 'x', "w-nchar2eurox byte0=%02x\n", (unsigned char)d[0]);
    ok((unsigned char)d[1] == 'Z', "w-nchar2eurox byte1=%02x\n", (unsigned char)d[1]);
    fill8(d);
    errno = 0;
    r = pswscanf_s(L"\x20acx", L"%hs", d, (unsigned)8);
    e = errno;
    ok(r == 1, "w-nstreuro ret=%d\n", r);
    ok(e == EILSEQ, "w-nstreuro errno=%d\n", e);
    ok((unsigned char)d[0] == 'x', "w-nstreuro byte0=%02x\n", (unsigned char)d[0]);
    ok((unsigned char)d[1] == 0, "w-nstreuro byte1=%02x\n", (unsigned char)d[1]);
    ok((unsigned char)d[2] == 'Z', "w-nstreuro byte2=%02x\n", (unsigned char)d[2]);
    ok((unsigned char)d[3] == 'Z', "w-nstreuro byte3=%02x\n", (unsigned char)d[3]);

    wc = 0;
    errno = 0;
    r = psscanf_s("x", "%lc", &wc, (unsigned)1);
    e = errno;
    ok(r == 1, "n-wcharascii ret=%d\n", r);
    ok(e == 0, "n-wcharascii errno=%d\n", e);
    ok(wc == L'x', "n-wcharascii ch=%04x\n", wc);
    wc = 0;
    errno = 0;
    r = psscanf_s(in80, "%lc", &wc, (unsigned)1);
    e = errno;
    ok(r == 1, "n-wchar80 ret=%d\n", r);
    ok(e == 0, "n-wchar80 errno=%d\n", e);
    ok(wc == 0x0080, "n-wchar80 ch=%04x\n", wc);
    fillw(w);
    errno = 0;
    r = psscanf_s(in80x, "%ls", w, (unsigned)8);
    e = errno;
    ok(r == 1, "n-wstr80 ret=%d\n", r);
    ok(e == 0, "n-wstr80 errno=%d\n", e);
    ok(w[0] == 0x0080, "n-wstr80 char0=%04x\n", w[0]);
    ok(w[1] == L'x', "n-wstr80 char1=%04x\n", w[1]);
    ok(w[2] == 0, "n-wstr80 char2=%04x\n", w[2]);
    ok(w[3] == L'Z', "n-wstr80 char3=%04x\n", w[3]);
}


static void
check_width_prefix_case(const char *name, const char *format,
                        const void *narrow_expected, const void *wide_expected)
{
    union { unsigned char b[32]; wchar_t w[16]; } u;
    wchar_t wf[64];
    unsigned k;
    int r, e;

    for (k = 0; format[k]; k++)
        wf[k] = (unsigned char)format[k];
    wf[k] = 0;
    memset(u.b, 'Z', sizeof(u.b));
    errno = 0;
    r = psscanf_s("abc", format, u.b, (unsigned)8);
    e = errno;
    ok(r == 1, "n-%s ret=%d\n", name, r);
    ok(e == 0, "n-%s errno=%d\n", name, e);
    ok(!memcmp(u.b, narrow_expected, 8), "n-%s destination differs\n", name);
    memset(u.b, 'Z', sizeof(u.b));
    errno = 0;
    r = pswscanf_s(L"abc", wf, u.b, (unsigned)8);
    e = errno;
    ok(r == 1, "w-%s ret=%d\n", name, r);
    ok(e == 0, "w-%s errno=%d\n", name, e);
    ok(!memcmp(u.b, wide_expected, 8), "w-%s destination differs\n", name);
}



static void
check_char_width_prefix_case(const char *name, const char *seq, int upper,
                             const void *narrow_expected, const void *wide_expected)
{
    union { unsigned char b[32]; wchar_t w[16]; } u;
    char format[40];
    wchar_t wf[64];
    unsigned k;
    int r, e, count;

    sprintf(format, "%%2%s%c%%n", seq, upper ? 'C' : 'c');
    for (k = 0; format[k]; k++)
        wf[k] = (unsigned char)format[k];
    wf[k] = 0;
    memset(u.b, 'Z', sizeof(u.b));
    count = -7;
    errno = 0;
    r = psscanf_s("abc", format, u.b, (unsigned)8, &count);
    e = errno;
    ok(r == 1, "n-%s ret=%d\n", name, r);
    ok(e == 0, "n-%s errno=%d\n", name, e);
    ok(count == 2, "n-%s count=%d\n", name, count);
    ok(!memcmp(u.b, narrow_expected, 8), "n-%s destination differs\n", name);
    memset(u.b, 'Z', sizeof(u.b));
    count = -7;
    errno = 0;
    r = pswscanf_s(L"abc", wf, u.b, (unsigned)8, &count);
    e = errno;
    ok(r == 1, "w-%s ret=%d\n", name, r);
    ok(e == 0, "w-%s errno=%d\n", name, e);
    ok(count == 2, "w-%s count=%d\n", name, count);
    ok(!memcmp(u.b, wide_expected, 8), "w-%s destination differs\n", name);
}

static void
test_char_width_prefixes(void)
{
    static const unsigned char narrow_ab[] = { 'a', 'b', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' };
    static const unsigned char wide_ab[] = { 'a', 0, 'b', 0, 'Z', 'Z', 'Z', 'Z' };

    check_char_width_prefix_case("charpf-c-base", "", 0, narrow_ab, wide_ab);
    check_char_width_prefix_case("charpf-c-h", "h", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("charpf-c-hh", "hh", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("charpf-c-l", "l", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("charpf-c-ll", "ll", 0, narrow_ab, wide_ab);
    check_char_width_prefix_case("charpf-c-w", "w", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("charpf-c-hl", "hl", 0, narrow_ab, wide_ab);
    check_char_width_prefix_case("charpf-c-lh", "lh", 0, narrow_ab, wide_ab);
    check_char_width_prefix_case("charpf-c-hw", "hw", 0, narrow_ab, wide_ab);
    check_char_width_prefix_case("charpf-c-wh", "wh", 0, narrow_ab, wide_ab);
    check_char_width_prefix_case("charpf-c-lw", "lw", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("charpf-c-wl", "wl", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("charpf-C-base", "", 1, wide_ab, narrow_ab);
    check_char_width_prefix_case("charpf-C-h", "h", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("charpf-C-hh", "hh", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("charpf-C-l", "l", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("charpf-C-ll", "ll", 1, wide_ab, narrow_ab);
    check_char_width_prefix_case("charpf-C-w", "w", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("charpf-C-hl", "hl", 1, wide_ab, narrow_ab);
    check_char_width_prefix_case("charpf-C-lh", "lh", 1, wide_ab, narrow_ab);
    check_char_width_prefix_case("charpf-C-hw", "hw", 1, wide_ab, narrow_ab);
    check_char_width_prefix_case("charpf-C-wh", "wh", 1, wide_ab, narrow_ab);
    check_char_width_prefix_case("charpf-C-lw", "lw", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("charpf-C-wl", "wl", 1, wide_ab, wide_ab);
}

static void
test_string_width_prefixes(void)
{
    static const char narrow_ab[] = "ab\0ZZZZZ";
    static const char wide_ab[] = "a\0b\0\0\0ZZ";

    check_width_prefix_case("strpf-base", "%2s", narrow_ab, wide_ab);
    check_width_prefix_case("strpf-h", "%2hs", narrow_ab, narrow_ab);
    check_width_prefix_case("strpf-hh", "%2hhs", narrow_ab, narrow_ab);
    check_width_prefix_case("strpf-l", "%2ls", wide_ab, wide_ab);
    check_width_prefix_case("strpf-ll", "%2lls", narrow_ab, wide_ab);
    check_width_prefix_case("strpf-w", "%2ws", wide_ab, wide_ab);
    check_width_prefix_case("strpf-hl", "%2hls", narrow_ab, wide_ab);
    check_width_prefix_case("strpf-lh", "%2lhs", narrow_ab, wide_ab);
    check_width_prefix_case("strpf-hw", "%2hws", narrow_ab, wide_ab);
    check_width_prefix_case("strpf-wh", "%2whs", narrow_ab, wide_ab);
    check_width_prefix_case("strpf-lw", "%2lws", wide_ab, wide_ab);
    check_width_prefix_case("strpf-wl", "%2wls", wide_ab, wide_ab);
    check_width_prefix_case("setpf-base", "%2[ab]", narrow_ab, wide_ab);
    check_width_prefix_case("setpf-h", "%2h[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("setpf-hh", "%2hh[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("setpf-l", "%2l[ab]", wide_ab, wide_ab);
    check_width_prefix_case("setpf-ll", "%2ll[ab]", narrow_ab, wide_ab);
    check_width_prefix_case("setpf-w", "%2w[ab]", wide_ab, wide_ab);
    check_width_prefix_case("setpf-hl", "%2hl[ab]", narrow_ab, wide_ab);
    check_width_prefix_case("setpf-lh", "%2lh[ab]", narrow_ab, wide_ab);
    check_width_prefix_case("setpf-hw", "%2hw[ab]", narrow_ab, wide_ab);
    check_width_prefix_case("setpf-wh", "%2wh[ab]", narrow_ab, wide_ab);
    check_width_prefix_case("setpf-lw", "%2lw[ab]", wide_ab, wide_ab);
    check_width_prefix_case("setpf-wl", "%2wl[ab]", wide_ab, wide_ab);
    check_width_prefix_case("str3-hhh", "%2hhhs", narrow_ab, narrow_ab);
    check_width_prefix_case("str3-lll", "%2llls", wide_ab, wide_ab);
    check_width_prefix_case("str3-www", "%2wwws", wide_ab, wide_ab);
    check_width_prefix_case("str3-hhl", "%2hhls", narrow_ab, narrow_ab);
    check_width_prefix_case("str3-hlh", "%2hlhs", narrow_ab, narrow_ab);
    check_width_prefix_case("str3-lhh", "%2lhhs", narrow_ab, narrow_ab);
    check_width_prefix_case("str3-llh", "%2llhs", narrow_ab, narrow_ab);
    check_width_prefix_case("str3-lhl", "%2lhls", wide_ab, wide_ab);
    check_width_prefix_case("str3-hll", "%2hlls", narrow_ab, narrow_ab);
    check_width_prefix_case("str3-hhw", "%2hhws", narrow_ab, narrow_ab);
    check_width_prefix_case("str3-hwh", "%2hwhs", narrow_ab, narrow_ab);
    check_width_prefix_case("str3-whh", "%2whhs", narrow_ab, narrow_ab);
    check_width_prefix_case("str3-wwh", "%2wwhs", wide_ab, wide_ab);
    check_width_prefix_case("str3-whw", "%2whws", wide_ab, wide_ab);
    check_width_prefix_case("str3-hww", "%2hwws", wide_ab, wide_ab);
    check_width_prefix_case("str3-llw", "%2llws", wide_ab, wide_ab);
    check_width_prefix_case("str3-lwl", "%2lwls", wide_ab, wide_ab);
    check_width_prefix_case("str3-wll", "%2wlls", wide_ab, wide_ab);
    check_width_prefix_case("str3-wwl", "%2wwls", wide_ab, wide_ab);
    check_width_prefix_case("str3-wlw", "%2wlws", wide_ab, wide_ab);
    check_width_prefix_case("str3-lww", "%2lwws", wide_ab, wide_ab);
    check_width_prefix_case("str3-hlw", "%2hlws", wide_ab, wide_ab);
    check_width_prefix_case("str3-hwl", "%2hwls", wide_ab, wide_ab);
    check_width_prefix_case("str3-lhw", "%2lhws", wide_ab, wide_ab);
    check_width_prefix_case("str3-lwh", "%2lwhs", wide_ab, wide_ab);
    check_width_prefix_case("str3-whl", "%2whls", wide_ab, wide_ab);
    check_width_prefix_case("str3-wlh", "%2wlhs", wide_ab, wide_ab);
    check_width_prefix_case("set3-hhh", "%2hhh[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("set3-lll", "%2lll[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-www", "%2www[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-hhl", "%2hhl[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("set3-hlh", "%2hlh[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("set3-lhh", "%2lhh[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("set3-llh", "%2llh[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("set3-lhl", "%2lhl[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-hll", "%2hll[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("set3-hhw", "%2hhw[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("set3-hwh", "%2hwh[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("set3-whh", "%2whh[ab]", narrow_ab, narrow_ab);
    check_width_prefix_case("set3-wwh", "%2wwh[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-whw", "%2whw[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-hww", "%2hww[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-llw", "%2llw[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-lwl", "%2lwl[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-wll", "%2wll[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-wwl", "%2wwl[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-wlw", "%2wlw[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-lww", "%2lww[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-hlw", "%2hlw[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-hwl", "%2hwl[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-lhw", "%2lhw[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-lwh", "%2lwh[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-whl", "%2whl[ab]", wide_ab, wide_ab);
    check_width_prefix_case("set3-wlh", "%2wlh[ab]", wide_ab, wide_ab);
}

static void
test_scanset_prefixes(void)
{
    char d[16];
    wchar_t w[16];
    char in80[] = { (char)0x80, 0 };
    int r, e;

    fill8(d);
    errno = 0;
    r = psscanf_s("abc", "%h[ab]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setprefixh ret=%d\n", r);
    ok(e == 0, "n-setprefixh errno=%d\n", e);
    ok(!memcmp(d, "ab\0ZZZZZ", 8), "n-setprefixh destination differs\n");
    fillw(w);
    errno = 0;
    r = psscanf_s("abc", "%l[ab]", w, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setprefixl ret=%d\n", r);
    ok(e == 0, "n-setprefixl errno=%d\n", e);
    ok(!memcmp(w, L"ab\0ZZZZZ", 8 * sizeof(*w)), "n-setprefixl destination differs\n");
    fillw(w);
    errno = 0;
    r = psscanf_s(in80, "%l[\x80]", w, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setprefixl80 ret=%d\n", r);
    ok(e == 0, "n-setprefixl80 errno=%d\n", e);
    ok(w[0] == 0x0080 && w[1] == 0 && w[2] == L'Z',
       "n-setprefixl80 characters=%04x,%04x,%04x\n", w[0], w[1], w[2]);

    fill8(d);
    errno = 0;
    r = pswscanf_s(L"abc", L"%h[ab]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "w-setprefixh ret=%d\n", r);
    ok(e == 0, "w-setprefixh errno=%d\n", e);
    ok(!memcmp(d, "ab\0ZZZZZ", 8), "w-setprefixh destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abc", L"%l[ab]", w, (unsigned)8);
    e = errno;
    ok(r == 1, "w-setprefixl ret=%d\n", r);
    ok(e == 0, "w-setprefixl errno=%d\n", e);
    ok(!memcmp(w, L"ab\0ZZZZZ", 8 * sizeof(*w)), "w-setprefixl destination differs\n");
    fill8(d);
    errno = 0;
    r = pswscanf_s(L"\x20ac", L"%h[\x20ac]", d, (unsigned)8);
    e = errno;
    ok(r == 0, "w-setprefixheuro ret=%d\n", r);
    ok(e == EILSEQ, "w-setprefixheuro errno=%d\n", e);
    ok((unsigned char)d[0] == 0, "w-setprefixheuro byte0=%02x\n", (unsigned char)d[0]);
    ok((unsigned char)d[1] == 'Z', "w-setprefixheuro byte1=%02x\n", (unsigned char)d[1]);
}


static void
test_scanset_conversion_edges(void)
{
    char d[16];
    wchar_t w[16];
    char ch;
    int r, e;

    fillw(w);
    errno = 0;
    r = psscanf_s("abc", "%w[ab]", w, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setprefixw ret=%d\n", r);
    ok(e == 0, "n-setprefixw errno=%d\n", e);
    ok(!memcmp(w, L"ab\0ZZZZZ", 8 * sizeof(*w)), "n-setprefixw destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abc", L"%w[ab]", w, (unsigned)8);
    e = errno;
    ok(r == 1, "w-setprefixw ret=%d\n", r);
    ok(e == 0, "w-setprefixw errno=%d\n", e);
    ok(!memcmp(w, L"ab\0ZZZZZ", 8 * sizeof(*w)), "w-setprefixw destination differs\n");

    fill8(d);
    errno = 0;
    r = pswscanf_s(L"\u20acab", L"%h[\u20acab]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "w-seteuroab ret=%d\n", r);
    ok(e == EILSEQ, "w-seteuroab errno=%d\n", e);
    ok(!memcmp(d, "ab\0ZZZZZ", 8), "w-seteuroab destination differs\n");
    fill8(d);
    errno = 0;
    r = pswscanf_s(L"a\u20acb", L"%h[\u20acab]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "w-setaeurob ret=%d\n", r);
    ok(e == EILSEQ, "w-setaeurob errno=%d\n", e);
    ok(!memcmp(d, "ab\0ZZZZZ", 8), "w-setaeurob destination differs\n");

    fill8(d);
    ch = 'Z';
    errno = 0;
    r = pswscanf_s(L"\u20acab", L"%2h[\u20acab]%hc", d, (unsigned)8, &ch, (unsigned)1);
    e = errno;
    ok(r == 2, "w-setwidthconv ret=%d\n", r);
    ok(e == EILSEQ, "w-setwidthconv errno=%d\n", e);
    ok(!memcmp(d, "a\0ZZZZZZ", 8), "w-setwidthconv destination differs\n");
    ok(ch == 'b', "w-setwidthconv ch=%02x\n", (unsigned char)ch);

    fill8(d);
    errno = 0;
    r = pswscanf_s(L"ab", L"%h[ab]", d, (unsigned)2);
    e = errno;
    ok(r == 0, "w-setsize2 ret=%d\n", r);
    ok(e == ENOMEM, "w-setsize2 errno=%d\n", e);
    ok((unsigned char)d[0] == 0, "w-setsize2 byte0=%02x\n", (unsigned char)d[0]);
    ok((unsigned char)d[1] == 'Z', "w-setsize2 byte1=%02x\n", (unsigned char)d[1]);
    fill8(d);
    errno = 0;
    r = pswscanf_s(L"ab", L"%h[ab]", d, (unsigned)3);
    e = errno;
    ok(r == 1, "w-setsize3 ret=%d\n", r);
    ok(e == 0, "w-setsize3 errno=%d\n", e);
    ok(!memcmp(d, "ab\0ZZZZZ", 8), "w-setsize3 destination differs\n");

    ch = 'Z';
    errno = 0;
    r = psscanf_s("abx", "%*l[ab]%c", &ch, (unsigned)1);
    e = errno;
    ok(r == 1, "n-suppresssetl ret=%d\n", r);
    ok(e == 0, "n-suppresssetl errno=%d\n", e);
    ok(ch == 'x', "n-suppresssetl ch=%02x\n", (unsigned char)ch);
    ch = 'Z';
    errno = 0;
    r = pswscanf_s(L"abx", L"%*h[ab]%hc", &ch, (unsigned)1);
    e = errno;
    ok(r == 1, "w-suppressseth ret=%d\n", r);
    ok(e == 0, "w-suppressseth errno=%d\n", e);
    ok(ch == 'x', "w-suppressseth ch=%02x\n", (unsigned char)ch);
}


static void
test_float_type_letters(void)
{
    char d[16];
    wchar_t w[16];
    char ch;
    wchar_t wc;
    float f;
    double g;
    int r, e;

    f = 9;
    ch = 'Z';
    errno = 0;
    r = psscanf_s("1.5x", "%F%c", &f, &ch, (unsigned)1);
    e = errno;
    ok(r == 0, "n-floatF ret=%d\n", r);
    ok(e == EINVAL, "n-floatF errno=%d\n", e);
    ok(f == 9, "n-floatF f=%f\n", f);
    ok(ch == 'Z', "n-floatF ch=%02x\n", (unsigned char)ch);
    f = 9;
    wc = L'Z';
    errno = 0;
    r = pswscanf_s(L"1.5x", L"%F%c", &f, &wc, (unsigned)1);
    e = errno;
    ok(r == 0, "w-floatF ret=%d\n", r);
    ok(e == EINVAL, "w-floatF errno=%d\n", e);
    ok(f == 9, "w-floatF f=%f\n", f);
    ok(wc == L'Z', "w-floatF ch=%04x\n", wc);

    f = 9;
    ch = 'Z';
    errno = 0;
    r = psscanf_s("0x1.8p1y", "%a%c", &f, &ch, (unsigned)1);
    e = errno;
    ok(r == 0, "n-floata ret=%d\n", r);
    ok(e == EINVAL, "n-floata errno=%d\n", e);
    ok(f == 9, "n-floata f=%f\n", f);
    ok(ch == 'Z', "n-floata ch=%02x\n", (unsigned char)ch);
    f = 9;
    ch = 'Z';
    errno = 0;
    r = psscanf_s("0X1.8P1y", "%A%c", &f, &ch, (unsigned)1);
    e = errno;
    ok(r == 0, "n-floatA ret=%d\n", r);
    ok(e == EINVAL, "n-floatA errno=%d\n", e);
    ok(f == 9, "n-floatA f=%f\n", f);
    ok(ch == 'Z', "n-floatA ch=%02x\n", (unsigned char)ch);
    g = 9;
    ch = 'Z';
    errno = 0;
    r = psscanf_s("0x1.8p1y", "%la%c", &g, &ch, (unsigned)1);
    e = errno;
    ok(r == 0, "n-floatla ret=%d\n", r);
    ok(e == EINVAL, "n-floatla errno=%d\n", e);
    ok(g == 9, "n-floatla g=%f\n", g);
    ok(ch == 'Z', "n-floatla ch=%02x\n", (unsigned char)ch);
    f = 9;
    wc = L'Z';
    errno = 0;
    r = pswscanf_s(L"0x1.8p1y", L"%a%c", &f, &wc, (unsigned)1);
    e = errno;
    ok(r == 0, "w-floata ret=%d\n", r);
    ok(e == EINVAL, "w-floata errno=%d\n", e);
    ok(f == 9, "w-floata f=%f\n", f);
    ok(wc == L'Z', "w-floata ch=%04x\n", wc);

    f = 9;
    errno = 0;
    r = psscanf_s("", "%F", &f);
    e = errno;
    ok(r == EOF, "n-floatFempty ret=%d\n", r);
    ok(e == 0, "n-floatFempty errno=%d\n", e);
    ok(f == 9, "n-floatFempty f=%f\n", f);
    f = 9;
    errno = 0;
    r = psscanf_s(" ", "%F", &f);
    e = errno;
    ok(r == EOF, "n-floatFspaceeof ret=%d\n", r);
    ok(e == 0, "n-floatFspaceeof errno=%d\n", e);
    ok(f == 9, "n-floatFspaceeof f=%f\n", f);
    f = 9;
    errno = 0;
    r = pswscanf_s(L" ", L"%F", &f);
    e = errno;
    ok(r == 0, "w-floatFspaceeof ret=%d\n", r);
    ok(e == 0, "w-floatFspaceeof errno=%d\n", e);
    ok(f == 9, "w-floatFspaceeof f=%f\n", f);
    fill8(d);
    errno = 0;
    r = psscanf_s("Fx", "%F%c", d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-floatFlit ret=%d\n", r);
    ok(e == EINVAL, "n-floatFlit errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZ", 5), "n-floatFlit destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("Ax", "%A%c", d, (unsigned)1);
    e = errno;
    ok(r == 1, "n-floatAlit ret=%d\n", r);
    ok(e == 0, "n-floatAlit errno=%d\n", e);
    ok(!memcmp(d, "xZZZZ", 5), "n-floatAlit destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("ax", "%a%c", d, (unsigned)1);
    e = errno;
    ok(r == 1, "n-floatalit ret=%d\n", r);
    ok(e == 0, "n-floatalit errno=%d\n", e);
    ok(!memcmp(d, "xZZZZ", 5), "n-floatalit destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"Fx", L"%F%c", w, (unsigned)1);
    e = errno;
    ok(r == 0, "w-floatFlit ret=%d\n", r);
    ok(e == EINVAL, "w-floatFlit errno=%d\n", e);
    ok(!memcmp(w, L"ZZZZZ", 5 * sizeof(*w)), "w-floatFlit destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"ax", L"%a%c", w, (unsigned)1);
    e = errno;
    ok(r == 1, "w-floatalit ret=%d\n", r);
    ok(e == 0, "w-floatalit errno=%d\n", e);
    ok(!memcmp(w, L"xZZZZ", 5 * sizeof(*w)), "w-floatalit destination differs\n");
}


static void
test_integer_size_prefixes(void)
{
    unsigned char b[8];
    union { unsigned char b[12]; long long v; } nu;
    short sh[2];
    long long llv;
    int x;
    char ch;
    wchar_t wc;
    int r, e;

    memset(b, 'Z', sizeof(b));
    ch = 'Z';
    errno = 0;
    r = psscanf_s("42x", "%hhd%c", b, &ch, (unsigned)1);
    e = errno;
    ok(r == 2, "n-inthhd ret=%d\n", r);
    ok(e == 0, "n-inthhd errno=%d\n", e);
    ok(b[0] == 42, "n-inthhd byte0=%02x\n", b[0]);
    ok(b[1] == 0 && b[2] == 0 && b[3] == 0,
       "n-inthhd bytes=%02x,%02x,%02x\n", b[1], b[2], b[3]);
    ok(ch == 'x', "n-inthhd ch=%02x\n", (unsigned char)ch);
    memset(b, 'Z', sizeof(b));
    wc = L'Z';
    errno = 0;
    r = pswscanf_s(L"42x", L"%hhd%c", b, &wc, (unsigned)1);
    e = errno;
    ok(r == 2, "w-inthhd ret=%d\n", r);
    ok(e == 0, "w-inthhd errno=%d\n", e);
    ok(b[0] == 42, "w-inthhd byte0=%02x\n", b[0]);
    ok(b[1] == 0 && b[2] == 0 && b[3] == 0,
       "w-inthhd bytes=%02x,%02x,%02x\n", b[1], b[2], b[3]);
    ok(wc == L'x', "w-inthhd ch=%04x\n", wc);

    sh[0] = 0;
    sh[1] = 0x5a5a;
    errno = 0;
    r = psscanf_s("42", "%hd", sh);
    e = errno;
    ok(r == 1, "n-inthd ret=%d\n", r);
    ok(e == 0, "n-inthd errno=%d\n", e);
    ok(sh[0] == 42 && sh[1] == 0x5a5a, "n-inthd values=%x,%x\n", sh[0], sh[1]);

    llv = 0;
    ch = 'Z';
    errno = 0;
    r = psscanf_s("-42x", "%lld%c", &llv, &ch, (unsigned)1);
    e = errno;
    ok(r == 2, "n-intlld ret=%d\n", r);
    ok(e == 0, "n-intlld errno=%d\n", e);
    ok(llv == -42, "n-intlld value=%lld\n", llv);
    ok(ch == 'x', "n-intlld ch=%02x\n", (unsigned char)ch);
    x = 0;
    errno = 0;
    r = psscanf_s("-42", "%I32d", &x);
    e = errno;
    ok(r == 1, "n-intI32 ret=%d\n", r);
    ok(e == 0, "n-intI32 errno=%d\n", e);
    ok(x == -42, "n-intI32 value=%d\n", x);
    llv = 0;
    errno = 0;
    r = psscanf_s("-42", "%I64d", &llv);
    e = errno;
    ok(r == 1, "n-intI64 ret=%d\n", r);
    ok(e == 0, "n-intI64 errno=%d\n", e);
    ok(llv == -42, "n-intI64 value=%lld\n", llv);
    llv = 0;
    errno = 0;
    r = psscanf_s("-42", "%zd", &llv);
    e = errno;
    ok(r == 1, "n-intzd ret=%d\n", r);
    ok(e == 0, "n-intzd errno=%d\n", e);
    ok(llv == -42, "n-intzd value=%lld\n", llv);

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%hhn", nu.b);
    e = errno;
    ok(r == 0, "n-inthhn ret=%d\n", r);
    ok(e == 0, "n-inthhn errno=%d\n", e);
    ok(nu.b[0] == 0, "n-inthhn byte0=%02x\n", nu.b[0]);
    ok(nu.b[1] == 0 && nu.b[2] == 0 && nu.b[3] == 0,
       "n-inthhn bytes=%02x,%02x,%02x\n", nu.b[1], nu.b[2], nu.b[3]);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%hn", nu.b);
    e = errno;
    ok(r == 0, "n-inthn ret=%d\n", r);
    ok(e == 0, "n-inthn errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0ZZZZZZZZZZ", 12), "n-inthn destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%ln", nu.b);
    e = errno;
    ok(r == 0, "n-intln ret=%d\n", r);
    ok(e == 0, "n-intln errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0ZZZZZZZZ", 12), "n-intln destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%I32n", nu.b);
    e = errno;
    ok(r == 0, "n-intI32n ret=%d\n", r);
    ok(e == 0, "n-intI32n errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0ZZZZZZZZ", 12), "n-intI32n destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%I64n", nu.b);
    e = errno;
    ok(r == 0, "n-intI64n ret=%d\n", r);
    ok(e == 0, "n-intI64n errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0\0\0\0\0ZZZZ", 12), "n-intI64n destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%lln", &nu.v);
    e = errno;
    ok(r == 0, "n-intlln ret=%d\n", r);
    ok(e == 0, "n-intlln errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0\0\0\0\0ZZZZ", 12), "n-intlln destination differs\n");
}


static void
test_count_input_end(void)
{
    union { unsigned char b[12]; long long v; } nu;
    char ch, zbuf[8];
    wchar_t zwide[8];
    float zf;
    void *zp;
    int r, e;

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("", "%n", nu.b);
    e = errno;
    ok(r == 0, "n-counteof ret=%d\n", r);
    ok(e == 0, "n-counteof errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0ZZZZZZZZ", 12), "n-counteof destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = pswscanf_s(L"", L"%n", nu.b);
    e = errno;
    ok(r == 0, "w-counteof ret=%d\n", r);
    ok(e == 0, "w-counteof errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0ZZZZZZZZ", 12), "w-counteof destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("", "%hn", nu.b);
    e = errno;
    ok(r == 0, "n-counteofh ret=%d\n", r);
    ok(e == 0, "n-counteofh errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0ZZZZZZZZZZ", 12), "n-counteofh destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("", "%lln", &nu.v);
    e = errno;
    ok(r == 0, "n-counteofll ret=%d\n", r);
    ok(e == 0, "n-counteofll errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0\0\0\0\0ZZZZ", 12), "n-counteofll destination differs\n");

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psnscanf_s("1", 0, "%n", nu.b);
    e = errno;
    ok(r == 0, "ln-counteof ret=%d\n", r);
    ok(e == 0, "ln-counteof errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0ZZZZZZZZ", 12), "ln-counteof destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psnwscanf_s(L"1", 0, L"%n", nu.b);
    e = errno;
    ok(r == 0, "lw-counteof ret=%d\n", r);
    ok(e == 0, "lw-counteof errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0ZZZZZZZZ", 12), "lw-counteof destination differs\n");

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("", "%zn", nu.b);
    e = errno;
    ok(r == EOF, "n-countzempty ret=%d\n", r);
    ok(e == 0, "n-countzempty errno=%d\n", e);
    ok(!memcmp(nu.b, "ZZZZZZZZZZZZ", 12), "n-countzempty destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%zn", nu.b);
    e = errno;
    ok(r == 0, "n-countzx ret=%d\n", r);
    ok(e == EINVAL, "n-countzx errno=%d\n", e);
    ok(!memcmp(nu.b, "ZZZZZZZZZZZZ", 12), "n-countzx destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("zn", "%zn", nu.b);
    e = errno;
    ok(r == 0, "n-countzlit ret=%d\n", r);
    ok(e == 0, "n-countzlit errno=%d\n", e);
    ok(!memcmp(nu.b, "ZZZZZZZZZZZZ", 12), "n-countzlit destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("znx", "%zn", nu.b);
    e = errno;
    ok(r == 0, "n-countztail ret=%d\n", r);
    ok(e == 0, "n-countztail errno=%d\n", e);
    ok(!memcmp(nu.b, "ZZZZZZZZZZZZ", 12), "n-countztail destination differs\n");

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("123", "%zd", nu.b);
    e = errno;
    ok(r == 1, "n-zint ret=%d\n", r);
    ok(e == 0, "n-zint errno=%d\n", e);
    ok(!memcmp(nu.b, "\x7b\0\0\0\0\0\0\0ZZZZ", 12), "n-zint destination differs\n");

    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%zc", zbuf, (unsigned)1);
    e = errno;
    ok(r == 0, "n-zchar ret=%d\n", r);
    ok(e == EINVAL, "n-zchar errno=%d\n", e);
    ok(!memcmp(zbuf, "ZZZZZZZZ", 8), "n-zchar destination differs\n");
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%zs", zbuf, (unsigned)8);
    e = errno;
    ok(r == 0, "n-zstr ret=%d\n", r);
    ok(e == EINVAL, "n-zstr errno=%d\n", e);
    ok(!memcmp(zbuf, "ZZZZZZZZ", 8), "n-zstr destination differs\n");
    zf = 9.0f;
    errno = 0;
    r = psscanf_s("1", "%zf", &zf);
    e = errno;
    ok(r == 0, "n-zfloat ret=%d\n", r);
    ok(e == EINVAL, "n-zfloat errno=%d\n", e);
    ok(zf == 9.0f, "n-zfloat value=%f\n", zf);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1f", "%zx", nu.b);
    e = errno;
    ok(r == 1, "n-zhex ret=%d\n", r);
    ok(e == 0, "n-zhex errno=%d\n", e);
    ok(!memcmp(nu.b, "\x1f\0\0\0\0\0\0\0ZZZZ", 12), "n-zhex destination differs\n");

    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%z[abc]", zbuf, (unsigned)8);
    e = errno;
    ok(r == 0, "n-zset ret=%d\n", r);
    ok(e == EINVAL, "n-zset errno=%d\n", e);
    ok(!memcmp(zbuf, "ZZZZZZZZ", 8), "n-zset destination differs\n");
    fillw(zwide);
    errno = 0;
    r = psscanf_s("x", "%zC", zwide, (unsigned)1);
    e = errno;
    ok(r == 0, "n-zwchar ret=%d\n", r);
    ok(e == EINVAL, "n-zwchar errno=%d\n", e);
    ok(zwide[0] == L'Z', "n-zwchar destination differs\n");
    fillw(zwide);
    errno = 0;
    r = psscanf_s("x", "%zS", zwide, (unsigned)8);
    e = errno;
    ok(r == 0, "n-zwstr ret=%d\n", r);
    ok(e == EINVAL, "n-zwstr errno=%d\n", e);
    ok(zwide[0] == L'Z', "n-zwstr destination differs\n");
    zf = 9.0f;
    errno = 0;
    r = psscanf_s("1", "%zF", &zf);
    e = errno;
    ok(r == 0, "n-zfloatcap ret=%d\n", r);
    ok(e == EINVAL, "n-zfloatcap errno=%d\n", e);
    ok(zf == 9.0f, "n-zfloatcap value=%f\n", zf);
    zp = &zp;
    errno = 0;
    r = psscanf_s("1", "%zp", &zp);
    e = errno;
    ok(r == 0, "n-zptr ret=%d\n", r);
    ok(e == EINVAL, "n-zptr errno=%d\n", e);
    ok(zp == &zp, "n-zptr value differs\n");

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("123", "%zi", nu.b);
    e = errno;
    ok(r == 1, "n-zintauto ret=%d\n", r);
    ok(e == 0, "n-zintauto errno=%d\n", e);
    ok(!memcmp(nu.b, "\x7b\0\0\0\0\0\0\0ZZZZ", 12), "n-zintauto destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("17", "%zo", nu.b);
    e = errno;
    ok(r == 1, "n-zoct ret=%d\n", r);
    ok(e == 0, "n-zoct errno=%d\n", e);
    ok(!memcmp(nu.b, "\x0f\0\0\0\0\0\0\0ZZZZ", 12), "n-zoct destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("123", "%zu", nu.b);
    e = errno;
    ok(r == 1, "n-zuint ret=%d\n", r);
    ok(e == 0, "n-zuint errno=%d\n", e);
    ok(!memcmp(nu.b, "\x7b\0\0\0\0\0\0\0ZZZZ", 12), "n-zuint destination differs\n");

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%jd", nu.b);
    e = errno;
    ok(r == 1, "n-jint ret=%d\n", r);
    ok(e == 0, "n-jint errno=%d\n", e);
    ok(!memcmp(nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12), "n-jint destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%td", nu.b);
    e = errno;
    ok(r == 1, "n-tint ret=%d\n", r);
    ok(e == 0, "n-tint errno=%d\n", e);
    ok(!memcmp(nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12), "n-tint destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%jn", nu.b);
    e = errno;
    ok(r == 0, "n-jcount ret=%d\n", r);
    ok(e == 0, "n-jcount errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0\0\0\0\0ZZZZ", 12), "n-jcount destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%tn", nu.b);
    e = errno;
    ok(r == 0, "n-tcount ret=%d\n", r);
    ok(e == EINVAL, "n-tcount errno=%d\n", e);
    ok(!memcmp(nu.b, "ZZZZZZZZZZZZ", 12), "n-tcount destination differs\n");
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%jc", zbuf, (unsigned)1);
    e = errno;
    ok(r == 1, "n-jchar ret=%d\n", r);
    ok(e == 0, "n-jchar errno=%d\n", e);
    ok(!memcmp(zbuf, "xZZZZZZZ", 8), "n-jchar destination differs\n");
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%tc", zbuf, (unsigned)1);
    e = errno;
    ok(r == 0, "n-tchar ret=%d\n", r);
    ok(e == EINVAL, "n-tchar errno=%d\n", e);
    ok(!memcmp(zbuf, "ZZZZZZZZ", 8), "n-tchar destination differs\n");

    memset(nu.b, 'Z', sizeof(nu.b));
    ch = 'Z';
    errno = 0;
    r = psscanf_s("", "%n%c", nu.b, &ch, (unsigned)1);
    e = errno;
    ok(r == 0, "n-counteofc ret=%d\n", r);
    ok(e == 0, "n-counteofc errno=%d\n", e);
    ok(!memcmp(nu.b, "\0\0\0\0ZZZZZZZZ", 12), "n-counteofc destination differs\n");
    ok(ch == 'Z', "n-counteofc ch=%02x\n", (unsigned char)ch);

    errno = 0;
    r = psscanf_s("", "x");
    e = errno;
    ok(r == EOF, "n-emptyliteral ret=%d\n", r);
    ok(e == 0, "n-emptyliteral errno=%d\n", e);
    errno = 0;
    r = psscanf_s("", " ");
    e = errno;
    ok(r == 0, "n-emptyspace ret=%d\n", r);
    ok(e == 0, "n-emptyspace errno=%d\n", e);
    errno = 0;
    r = psscanf_s("", "%%");
    e = errno;
    ok(r == EOF, "n-emptypct ret=%d\n", r);
    ok(e == 0, "n-emptypct errno=%d\n", e);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("", "%c", nu.b, (unsigned)1);
    e = errno;
    ok(r == EOF, "n-emptychar ret=%d\n", r);
    ok(e == 0, "n-emptychar errno=%d\n", e);
    ok(!memcmp(nu.b, "ZZZZZZZZZZZZ", 12), "n-emptychar destination differs\n");
    errno = 0;
    r = psscanf_s("", "%q");
    e = errno;
    ok(r == EOF, "n-emptyinvalid ret=%d\n", r);
    ok(e == 0, "n-emptyinvalid errno=%d\n", e);

}


static void
check_valid_prefix_bytes(const char *name, int r, int e, const unsigned char *actual,
                         const void *expected, size_t len)
{
    ok(r == 1, "%s ret=%d\n", name, r);
    ok(e == 0, "%s errno=%d\n", name, e);
    ok(!memcmp(actual, expected, len), "%s destination differs\n", name);
}

static void
test_integer_prefix_combinations(void)
{
    union { unsigned char b[12]; long long v; } nu;
    char zbuf[16];
    wchar_t zwide[8];
    int r, e;

    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%I32c", zbuf, (unsigned)1);
    e = errno;
    check_valid_prefix_bytes("n-I32c", r, e, (unsigned char *)zbuf, "xZZZZZZZ", 8);
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%I32s", zbuf, (unsigned)8);
    e = errno;
    check_valid_prefix_bytes("n-I32s", r, e, (unsigned char *)zbuf, "x\0ZZZZZZ", 8);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1", "%I32f", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-I32f", r, e, nu.b, "\0\0\x80\x3fZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1", "%I32p", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-I32p", r, e, nu.b, "\1\0\0\0\0\0\0\0ZZZZ", 12);
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("a", "%I32[abc]", zbuf, (unsigned)8);
    e = errno;
    check_valid_prefix_bytes("n-I32set", r, e, (unsigned char *)zbuf, "a\0ZZZZZZ", 8);
    fillw(zwide);
    errno = 0;
    r = psscanf_s("x", "%I32C", zwide, (unsigned)1);
    e = errno;
    ok(r == 1, "n-I32C ret=%d\n", r);
    ok(e == 0, "n-I32C errno=%d\n", e);
    ok(zwide[0] == L'x' && zwide[1] == L'Z', "n-I32C destination differs\n");

    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%I64c", zbuf, (unsigned)1);
    e = errno;
    check_valid_prefix_bytes("n-I64c", r, e, (unsigned char *)zbuf, "xZZZZZZZ", 8);
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%I64s", zbuf, (unsigned)8);
    e = errno;
    check_valid_prefix_bytes("n-I64s", r, e, (unsigned char *)zbuf, "x\0ZZZZZZ", 8);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1", "%I64f", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-I64f", r, e, nu.b, "\0\0\x80\x3fZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1", "%I64p", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-I64p", r, e, nu.b, "\1\0\0\0\0\0\0\0ZZZZ", 12);
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("a", "%I64[abc]", zbuf, (unsigned)8);
    e = errno;
    check_valid_prefix_bytes("n-I64set", r, e, (unsigned char *)zbuf, "a\0ZZZZZZ", 8);

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%I32I64d", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-I32I64d", r, e, nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%I64I32d", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-I64I32d", r, e, nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%hI64d", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-hI64d", r, e, nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%I64hd", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-I64hd", r, e, nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%hld", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-hld", r, e, nu.b, "\xff\xff\xff\xffZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%lhd", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-lhd", r, e, nu.b, "\xff\xff\xff\xffZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%hhhd", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-hhhd", r, e, nu.b, "\xff\xff\xff\xffZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%llld", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-llld", r, e, nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12);
}


static void
check_valid_count_bytes(const char *name, int r, int e, const unsigned char *actual,
                        const void *expected, size_t len)
{
    ok(r == 0, "%s ret=%d\n", name, r);
    ok(e == 0, "%s errno=%d\n", name, e);
    ok(!memcmp(actual, expected, len), "%s destination differs\n", name);
}

static void
test_w_prefix_integer_width(void)
{
    union { unsigned char b[12]; long long v; } nu;
    int r, e;

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%wd", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-wd", r, e, nu.b, "\xff\xff\xff\xffZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%w8d", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-w8d", r, e, nu.b, "\xff\xff\xff\xffZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%w16d", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-w16d", r, e, nu.b, "\xff\xff\xff\xffZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%w32d", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-w32d", r, e, nu.b, "\xff\xff\xff\xffZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%w64d", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-w64d", r, e, nu.b, "\xff\xff\xff\xffZZZZZZZZ", 12);

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%w8n", nu.b);
    e = errno;
    check_valid_count_bytes("n-w8n", r, e, nu.b, "\0\0\0\0ZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%w16n", nu.b);
    e = errno;
    check_valid_count_bytes("n-w16n", r, e, nu.b, "\0\0\0\0ZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%w32n", nu.b);
    e = errno;
    check_valid_count_bytes("n-w32n", r, e, nu.b, "\0\0\0\0ZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%w64n", nu.b);
    e = errno;
    check_valid_count_bytes("n-w64n", r, e, nu.b, "\0\0\0\0ZZZZZZZZ", 12);

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%wwd", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-wwd", r, e, nu.b, "\xff\xff\xff\xffZZZZZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%wI64d", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-wI64d", r, e, nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%I64wd", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-I64wd", r, e, nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12);
}


static void
check_invalid_prefix_bytes(const char *name, int r, int e, const unsigned char *actual, size_t len)
{
    ok(r == 0, "%s ret=%d\n", name, r);
    ok(e == EINVAL, "%s errno=%d\n", name, e);
    ok(!memcmp(actual, "ZZZZZZZZZZZZ", len), "%s destination differs\n", name);
}

static void
check_failed_integer_bytes(const char *name, int r, int e, const unsigned char *actual)
{
    ok(r == 0, "%s ret=%d\n", name, r);
    ok(e == 0, "%s errno=%d\n", name, e);
    ok(!memcmp(actual, "ZZZZZZZZZZZZ", 12), "%s destination differs\n", name);
}

static void
test_legacy_integer_prefixes(void)
{
    union { unsigned char b[12]; long long v; } nu;
    char zbuf[16];
    wchar_t zwide[8];
    int r, e;

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("19", "%I", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-Idec", r, e, nu.b, "\x13\0\0\0\0\0\0\0ZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("010", "%I", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-Ioct", r, e, nu.b, "\x08\0\0\0\0\0\0\0ZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("0x1f", "%I", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-Ihex", r, e, nu.b, "\x1f\0\0\0\0\0\0\0ZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%I", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-Ineg", r, e, nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%I", nu.b);
    e = errno;
    check_failed_integer_bytes("n-Ibad", r, e, nu.b);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("", "%I", nu.b);
    e = errno;
    ok(r == EOF, "n-Iempty ret=%d\n", r);
    ok(e == 0, "n-Iempty errno=%d\n", e);
    ok(!memcmp(nu.b, "ZZZZZZZZZZZZ", 12), "n-Iempty destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("0x", "%I", nu.b);
    e = errno;
    ok(r == EOF, "n-Ihexend ret=%d\n", r);
    ok(e == 0, "n-Ihexend errno=%d\n", e);
    ok(!memcmp(nu.b, "ZZZZZZZZZZZZ", 12), "n-Ihexend destination differs\n");
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("0xg", "%I", nu.b);
    e = errno;
    check_failed_integer_bytes("n-Ihexbad", r, e, nu.b);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("12345", "%3I", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-Iwidth", r, e, nu.b, "\x7b\0\0\0\0\0\0\0ZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1", "%0I", nu.b);
    e = errno;
    check_failed_integer_bytes("n-Izerowidth", r, e, nu.b);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("19", "%*I", nu.b);
    e = errno;
    check_failed_integer_bytes("n-Isuppressed", r, e, nu.b);

    memset(nu.b, 'Z', sizeof(nu.b));
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("1fz", "%I%c", nu.b, zbuf, (unsigned)1);
    e = errno;
    ok(r == 2, "n-Ichar ret=%d\n", r);
    ok(e == 0, "n-Ichar errno=%d\n", e);
    ok(!memcmp(nu.b, "\1\0\0\0\0\0\0\0ZZZZ", 12), "n-Ichar destination differs\n");
    ok(zbuf[0] == 'f', "n-Ichar ch=%02x\n", (unsigned char)zbuf[0]);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1", "%If", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-If", r, e, nu.b, "\1\0\0\0\0\0\0\0ZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%In", nu.b);
    e = errno;
    check_failed_integer_bytes("n-In", r, e, nu.b);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%I8d", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-I8d", r, e, nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%I16d", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-I16d", r, e, nu.b, "\xff\xff\xff\xff\xff\xff\xff\xffZZZZ", 12);

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%qd", nu.b);
    e = errno;
    check_invalid_prefix_bytes("n-qd", r, e, nu.b, 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("x", "%qn", nu.b);
    e = errno;
    check_invalid_prefix_bytes("n-qn", r, e, nu.b, 12);
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%qc", zbuf, (unsigned)1);
    e = errno;
    check_invalid_prefix_bytes("n-qc", r, e, (unsigned char *)zbuf, 8);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1", "%qf", nu.b);
    e = errno;
    check_invalid_prefix_bytes("n-qf", r, e, nu.b, 12);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1", "%qp", nu.b);
    e = errno;
    check_invalid_prefix_bytes("n-qp", r, e, nu.b, 12);
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("a", "%q[abc]", zbuf, (unsigned)8);
    e = errno;
    check_invalid_prefix_bytes("n-qset", r, e, (unsigned char *)zbuf, 8);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("-1", "%Qd", nu.b);
    e = errno;
    check_invalid_prefix_bytes("n-Qd", r, e, nu.b, 12);

    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1", "%jf", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-jfloat", r, e, nu.b, "\0\0\x80\x3fZZZZZZZZ", 12);
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("x", "%js", zbuf, (unsigned)8);
    e = errno;
    check_valid_prefix_bytes("n-jstr", r, e, (unsigned char *)zbuf, "x\0ZZZZZZ", 8);
    memset(nu.b, 'Z', sizeof(nu.b));
    errno = 0;
    r = psscanf_s("1", "%jp", nu.b);
    e = errno;
    check_valid_prefix_bytes("n-jptr", r, e, nu.b, "\1\0\0\0\0\0\0\0ZZZZ", 12);
    fill8(zbuf);
    errno = 0;
    r = psscanf_s("a", "%j[abc]", zbuf, (unsigned)8);
    e = errno;
    check_valid_prefix_bytes("n-jset", r, e, (unsigned char *)zbuf, "a\0ZZZZZZ", 8);
    fillw(zwide);
    errno = 0;
    r = psscanf_s("x", "%jC", zwide, (unsigned)1);
    e = errno;
    ok(r == 1, "n-jwchar ret=%d\n", r);
    ok(e == 0, "n-jwchar errno=%d\n", e);
    ok(zwide[0] == L'x' && zwide[1] == L'Z', "n-jwchar destination differs\n");
}



static void
test_char3_width_prefixes(void)
{
    static const unsigned char narrow_ab[] = { 'a', 'b', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' };
    static const unsigned char wide_ab[] = { 'a', 0, 'b', 0, 'Z', 'Z', 'Z', 'Z' };

    check_char_width_prefix_case("char3-c-hhh", "hhh", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-c-hhl", "hhl", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-c-hhw", "hhw", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-c-hlh", "hlh", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-c-hll", "hll", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-c-hlw", "hlw", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-hwh", "hwh", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-c-hwl", "hwl", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-hww", "hww", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-lhh", "lhh", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-c-lhl", "lhl", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-lhw", "lhw", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-llh", "llh", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-c-lll", "lll", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-llw", "llw", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-lwh", "lwh", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-lwl", "lwl", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-lww", "lww", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-whh", "whh", 0, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-c-whl", "whl", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-whw", "whw", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-wlh", "wlh", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-wll", "wll", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-wlw", "wlw", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-wwh", "wwh", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-wwl", "wwl", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-c-www", "www", 0, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-hhh", "hhh", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-C-hhl", "hhl", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-C-hhw", "hhw", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-C-hlh", "hlh", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-C-hll", "hll", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-C-hlw", "hlw", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-hwh", "hwh", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-C-hwl", "hwl", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-hww", "hww", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-lhh", "lhh", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-C-lhl", "lhl", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-lhw", "lhw", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-llh", "llh", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-C-lll", "lll", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-llw", "llw", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-lwh", "lwh", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-lwl", "lwl", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-lww", "lww", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-whh", "whh", 1, narrow_ab, narrow_ab);
    check_char_width_prefix_case("char3-C-whl", "whl", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-whw", "whw", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-wlh", "wlh", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-wll", "wll", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-wlw", "wlw", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-wwh", "wwh", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-wwl", "wwl", 1, wide_ab, wide_ab);
    check_char_width_prefix_case("char3-C-www", "www", 1, wide_ab, wide_ab);
}


typedef struct
{
    const char *name;
    const char *input;
    const char *format;
    unsigned size;
    int ret;
    int err;
    int count;
    unsigned char expected[12];
} CHAR_EDGE_NCASE;

typedef struct
{
    const char *name;
    const wchar_t *input;
    const wchar_t *format;
    unsigned size;
    int ret;
    int err;
    int count;
    unsigned char expected[12];
} CHAR_EDGE_WCASE;

static void
check_char_edge_n(const CHAR_EDGE_NCASE *test)
{
    union { unsigned char b[32]; wchar_t w[16]; } u;
    int r, e, count;

    memset(u.b, 'Z', sizeof(u.b));
    count = -7;
    errno = 0;
    r = psscanf_s(test->input, test->format, u.b, test->size, &count);
    e = errno;
    ok(r == test->ret, "%s ret=%d\n", test->name, r);
    ok(e == test->err, "%s errno=%d\n", test->name, e);
    ok(count == test->count, "%s count=%d\n", test->name, count);
    ok(!memcmp(u.b, test->expected, sizeof(test->expected)), "%s destination differs\n", test->name);
}

static void
check_char_edge_w(const CHAR_EDGE_WCASE *test)
{
    union { unsigned char b[32]; wchar_t w[16]; } u;
    int r, e, count;

    memset(u.b, 'Z', sizeof(u.b));
    count = -7;
    errno = 0;
    r = pswscanf_s(test->input, test->format, u.b, test->size, &count);
    e = errno;
    ok(r == test->ret, "%s ret=%d\n", test->name, r);
    ok(e == test->err, "%s errno=%d\n", test->name, e);
    ok(count == test->count, "%s count=%d\n", test->name, count);
    ok(!memcmp(u.b, test->expected, sizeof(test->expected)), "%s destination differs\n", test->name);
}

static void
test_char_edges(void)
{
    static const CHAR_EDGE_NCASE narrow_cases[] = {
    { "n-c4-s0", "wxyz", "%4c%n", 0, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n-c4-s1", "wxyz", "%4c%n", 1, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n-c4-s3", "wxyz", "%4c%n", 3, 0, ENOMEM, -7, { 0x00, 0x78, 0x79, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n-c4-s4", "wxyz", "%4c%n", 4, 1, 0, 4, { 0x77, 0x78, 0x79, 0x7a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n-c4-shortin-s0", "a", "%4c%n", 0, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n-c4-shortin-s1", "a", "%4c%n", 1, 1, 0, 1, { 0x61, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n-c4-shortin-s4", "a", "%4c%n", 4, 1, 0, 1, { 0x61, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } }
    };
    static const CHAR_EDGE_WCASE wide_cases[] = {
    { "w-c4-s0", L"wxyz", L"%4c%n", 0, 0, ENOMEM, -7, { 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w-c4-s1", L"wxyz", L"%4c%n", 1, 0, ENOMEM, -7, { 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w-c4-s3", L"wxyz", L"%4c%n", 3, 0, ENOMEM, -7, { 0x00, 0x00, 0x78, 0x00, 0x79, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w-c4-s4", L"wxyz", L"%4c%n", 4, 1, 0, 4, { 0x77, 0x00, 0x78, 0x00, 0x79, 0x00, 0x7a, 0x00, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w-c4-shortin-s0", L"a", L"%4c%n", 0, 0, ENOMEM, -7, { 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w-c4-shortin-s1", L"a", L"%4c%n", 1, 1, 0, 1, { 0x61, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w-c4-shortin-s4", L"a", L"%4c%n", 4, 1, 0, 1, { 0x61, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-h-s2", L"\x20acx", L"%2hc%n", 2, 1, EILSEQ, 2, { 0x78, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-hh-s2", L"\x20acx", L"%2hhc%n", 2, 1, EILSEQ, 2, { 0x78, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-l-s4", L"\x20acx", L"%2lc%n", 4, 1, 0, 2, { 0xac, 0x20, 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-ll-s4", L"\x20acx", L"%2llc%n", 4, 1, 0, 2, { 0xac, 0x20, 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-hl-s4", L"\x20acx", L"%2hlc%n", 4, 1, 0, 2, { 0xac, 0x20, 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-hlh-s2", L"\x20acx", L"%2hlhc%n", 2, 1, EILSEQ, 2, { 0x78, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-hll-s2", L"\x20acx", L"%2hllc%n", 2, 1, EILSEQ, 2, { 0x78, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-h-s0", L"\x20acx", L"%2hc%n", 0, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-h-s1", L"\x20acx", L"%2hc%n", 1, 1, EILSEQ, 2, { 0x78, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-hlh-s0", L"\x20acx", L"%2hlhc%n", 0, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "euro-hlh-s1", L"\x20acx", L"%2hlhc%n", 1, 1, EILSEQ, 2, { 0x78, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "mb1-h-s0", L"\x3042", L"%hc%n", 0, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "mb1-h-s1", L"\x3042", L"%hc%n", 1, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "mb1-h-s2", L"\x3042", L"%hc%n", 2, 1, 0, 1, { 0x82, 0xa0, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "mb2-h-s2", L"\x3042\x3042", L"%2hc%n", 2, 0, ENOMEM, -7, { 0x00, 0xa0, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "mb2-h-s3", L"\x3042\x3042", L"%2hc%n", 3, 0, ENOMEM, -7, { 0x00, 0xa0, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "mb2-h-s4", L"\x3042\x3042", L"%2hc%n", 4, 1, 0, 2, { 0x82, 0xa0, 0x82, 0xa0, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "mbx-h-s2", L"\x3042x", L"%2hc%n", 2, 0, ENOMEM, -7, { 0x00, 0xa0, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "mbx-h-s3", L"\x3042x", L"%2hc%n", 3, 1, 0, 2, { 0x82, 0xa0, 0x78, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } }
    };
    unsigned i;
    char *loc;

    for (i = 0; i < sizeof(narrow_cases) / sizeof(narrow_cases[0]); i++)
        check_char_edge_n(&narrow_cases[i]);
    for (i = 0; i < sizeof(wide_cases) / sizeof(wide_cases[0]); i++) {
        if (!strncmp(wide_cases[i].name, "mb", 2))
            break;
        check_char_edge_w(&wide_cases[i]);
    }

    ok(psetlocale != NULL, "setlocale missing\n");
    loc = psetlocale ? psetlocale(LC_CTYPE, "Japanese_Japan.932") : NULL;
    ok(loc != NULL, "Japanese_Japan.932 locale unavailable\n");
    if (loc) {
        for (; i < sizeof(wide_cases) / sizeof(wide_cases[0]); i++)
            check_char_edge_w(&wide_cases[i]);
        psetlocale(LC_CTYPE, "C");
    }
}



static void
check_float_prefix_case(const char *name, const char *seq, const void *expected)
{
    union { unsigned char b[32]; float f; double d; } u;
    char format[48];
    wchar_t wf[64];
    unsigned k;
    int r, e, count;

    sprintf(format, "%%%sf%%n", seq);
    for (k = 0; format[k]; k++)
        wf[k] = (unsigned char)format[k];
    wf[k] = 0;
    memset(u.b, 'Z', sizeof(u.b));
    count = -7;
    errno = 0;
    r = psscanf_s("1.5", format, u.b, &count);
    e = errno;
    ok(r == 1, "n-%s ret=%d\n", name, r);
    ok(e == 0, "n-%s errno=%d\n", name, e);
    ok(count == 3, "n-%s count=%d\n", name, count);
    ok(!memcmp(u.b, expected, 12), "n-%s destination differs\n", name);
    memset(u.b, 'Z', sizeof(u.b));
    count = -7;
    errno = 0;
    r = pswscanf_s(L"1.5", wf, u.b, &count);
    e = errno;
    ok(r == 1, "w-%s ret=%d\n", name, r);
    ok(e == 0, "w-%s errno=%d\n", name, e);
    ok(count == 3, "w-%s count=%d\n", name, count);
    ok(!memcmp(u.b, expected, 12), "w-%s destination differs\n", name);
}

static void
test_float_prefixes(void)
{
    static const unsigned char float15[] = { 0x00, 0x00, 0xc0, 0x3f, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' };
    static const unsigned char double15[] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x3f, 'Z', 'Z', 'Z', 'Z' };

    check_float_prefix_case("fp-base", "", float15);
    check_float_prefix_case("fp-h", "h", double15);
    check_float_prefix_case("fp-hh", "hh", double15);
    check_float_prefix_case("fp-l", "l", double15);
    check_float_prefix_case("fp-ll", "ll", float15);
    check_float_prefix_case("fp-w", "w", float15);
    check_float_prefix_case("fp-hl", "hl", float15);
    check_float_prefix_case("fp-lh", "lh", float15);
    check_float_prefix_case("fp-hw", "hw", double15);
    check_float_prefix_case("fp-wh", "wh", double15);
    check_float_prefix_case("fp-lw", "lw", double15);
    check_float_prefix_case("fp-wl", "wl", double15);
    check_float_prefix_case("fp-L", "L", double15);
    check_float_prefix_case("fp-Lh", "Lh", float15);
    check_float_prefix_case("fp-hL", "hL", float15);
    check_float_prefix_case("fp-Ll", "Ll", double15);
    check_float_prefix_case("fp-lL", "lL", double15);
    check_float_prefix_case("fp-Lw", "Lw", double15);
    check_float_prefix_case("fp-wL", "wL", double15);
    check_float_prefix_case("fp-hhh", "hhh", double15);
    check_float_prefix_case("fp-lll", "lll", double15);
    check_float_prefix_case("fp-www", "www", float15);
    check_float_prefix_case("fp-hhl", "hhl", double15);
    check_float_prefix_case("fp-hlh", "hlh", double15);
    check_float_prefix_case("fp-lhh", "lhh", double15);
    check_float_prefix_case("fp-llh", "llh", double15);
    check_float_prefix_case("fp-lhl", "lhl", double15);
    check_float_prefix_case("fp-hll", "hll", double15);
    check_float_prefix_case("fp-ww", "ww", float15);
    check_float_prefix_case("fp-LL", "LL", double15);
    check_float_prefix_case("fp-LLh", "LLh", double15);
    check_float_prefix_case("fp-Lhh", "Lhh", double15);
    check_float_prefix_case("fp-hLh", "hLh", double15);
    check_float_prefix_case("fp-lLh", "lLh", double15);
    check_float_prefix_case("fp-Lwh", "Lwh", float15);
    check_float_prefix_case("fp-Lhw", "Lhw", float15);
    check_float_prefix_case("fp-wLh", "wLh", float15);
    check_float_prefix_case("fp-lww", "lww", double15);
    check_float_prefix_case("fp-hww", "hww", double15);
    check_float_prefix_case("fp-wwh", "wwh", double15);
    check_float_prefix_case("fp-LLhh", "LLhh", float15);
    check_float_prefix_case("fp-lLhh", "lLhh", float15);
    check_float_prefix_case("fp-Lll", "Lll", double15);
    check_float_prefix_case("fp-llL", "llL", double15);
    check_float_prefix_case("fp-hlw", "hlw", float15);
    check_float_prefix_case("fp-lhw", "lhw", float15);
    check_float_prefix_case("fp-hhlw", "hhlw", double15);
}


static void
check_count_prefix_case(const char *name, const char *seq, const void *expected)
{
    union { unsigned char b[32]; long long v; } u;
    char format[56], label[80];
    wchar_t wf[80];
    unsigned k;
    int r, e;

    sprintf(format, "%%*3d%%%sn", seq);
    for (k = 0; format[k]; k++)
        wf[k] = (unsigned char)format[k];
    wf[k] = 0;
    memset(u.b, 'Z', sizeof(u.b));
    errno = 0;
    r = psscanf_s("123x", format, u.b);
    e = errno;
    sprintf(label, "n-%s", name);
    check_valid_count_bytes(label, r, e, u.b, expected, 12);
    memset(u.b, 'Z', sizeof(u.b));
    errno = 0;
    r = pswscanf_s(L"123x", wf, u.b);
    e = errno;
    sprintf(label, "w-%s", name);
    check_valid_count_bytes(label, r, e, u.b, expected, 12);
}

static void
test_count_prefixes(void)
{
    static const unsigned char count_int[] = { 0x03, 0x00, 0x00, 0x00, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' };
    static const unsigned char count_short[] = { 0x03, 0x00, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' };
    static const unsigned char count_zero64[] = { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 'Z', 'Z', 'Z', 'Z' };

    check_count_prefix_case("np-base", "", count_int);
    check_count_prefix_case("np-h", "h", count_short);
    check_count_prefix_case("np-hh", "hh", count_int);
    check_count_prefix_case("np-l", "l", count_int);
    check_count_prefix_case("np-ll", "ll", count_zero64);
    check_count_prefix_case("np-w", "w", count_int);
    check_count_prefix_case("np-hl", "hl", count_int);
    check_count_prefix_case("np-lh", "lh", count_int);
    check_count_prefix_case("np-hw", "hw", count_short);
    check_count_prefix_case("np-wh", "wh", count_short);
    check_count_prefix_case("np-lw", "lw", count_int);
    check_count_prefix_case("np-wl", "wl", count_int);
    check_count_prefix_case("np-L", "L", count_int);
    check_count_prefix_case("np-Lh", "Lh", count_int);
    check_count_prefix_case("np-hL", "hL", count_int);
    check_count_prefix_case("np-Ll", "Ll", count_int);
    check_count_prefix_case("np-lL", "lL", count_int);
    check_count_prefix_case("np-Lw", "Lw", count_int);
    check_count_prefix_case("np-wL", "wL", count_int);
    check_count_prefix_case("np-hhh", "hhh", count_int);
    check_count_prefix_case("np-lll", "lll", count_zero64);
    check_count_prefix_case("np-www", "www", count_int);
    check_count_prefix_case("np-hhl", "hhl", count_short);
    check_count_prefix_case("np-hlh", "hlh", count_short);
    check_count_prefix_case("np-lhh", "lhh", count_short);
    check_count_prefix_case("np-llh", "llh", count_zero64);
    check_count_prefix_case("np-lhl", "lhl", count_int);
    check_count_prefix_case("np-hll", "hll", count_zero64);
    check_count_prefix_case("np-ww", "ww", count_int);
    check_count_prefix_case("np-LL", "LL", count_int);
    check_count_prefix_case("np-LLh", "LLh", count_int);
    check_count_prefix_case("np-Lhh", "Lhh", count_short);
    check_count_prefix_case("np-hLh", "hLh", count_short);
    check_count_prefix_case("np-lLh", "lLh", count_int);
    check_count_prefix_case("np-Lwh", "Lwh", count_int);
    check_count_prefix_case("np-Lhw", "Lhw", count_int);
    check_count_prefix_case("np-wLh", "wLh", count_int);
    check_count_prefix_case("np-lww", "lww", count_int);
    check_count_prefix_case("np-hww", "hww", count_short);
    check_count_prefix_case("np-wwh", "wwh", count_short);
    check_count_prefix_case("np-LLhh", "LLhh", count_int);
    check_count_prefix_case("np-lLhh", "lLhh", count_int);
    check_count_prefix_case("np-Lll", "Lll", count_zero64);
    check_count_prefix_case("np-llL", "llL", count_zero64);
    check_count_prefix_case("np-hlw", "hlw", count_int);
    check_count_prefix_case("np-lhw", "lhw", count_int);
    check_count_prefix_case("np-hhlw", "hhlw", count_short);
    check_count_prefix_case("np-I32", "I32", count_int);
    check_count_prefix_case("np-I64", "I64", count_zero64);
    check_count_prefix_case("np-j", "j", count_zero64);
    check_count_prefix_case("np-hI64", "hI64", count_zero64);
    check_count_prefix_case("np-I64h", "I64h", count_zero64);
    check_count_prefix_case("np-lI64", "lI64", count_zero64);
    check_count_prefix_case("np-I64l", "I64l", count_zero64);
    check_count_prefix_case("np-hhw", "hhw", count_int);
    check_count_prefix_case("np-hhww", "hhww", count_int);
    check_count_prefix_case("np-hlhh", "hlhh", count_int);
}



static void
check_int_prefix_case(const char *name, const char *seq, const void *expected)
{
    union { unsigned char b[32]; long long v; } u;
    char format[56], label[80];
    wchar_t wf[80];
    unsigned k;
    int r, e;

    sprintf(format, "%%%sd", seq);
    for (k = 0; format[k]; k++)
        wf[k] = (unsigned char)format[k];
    wf[k] = 0;
    memset(u.b, 'Z', sizeof(u.b));
    errno = 0;
    r = psscanf_s("1x", format, u.b);
    e = errno;
    sprintf(label, "n-%s", name);
    ok(r == 1, "%s ret=%d\n", label, r);
    ok(e == 0, "%s errno=%d\n", label, e);
    ok(!memcmp(u.b, expected, 12), "%s destination differs\n", label);
    memset(u.b, 'Z', sizeof(u.b));
    errno = 0;
    r = pswscanf_s(L"1x", wf, u.b);
    e = errno;
    sprintf(label, "w-%s", name);
    ok(r == 1, "%s ret=%d\n", label, r);
    ok(e == 0, "%s errno=%d\n", label, e);
    ok(!memcmp(u.b, expected, 12), "%s destination differs\n", label);
}

static void
test_int_prefixes(void)
{
    static const unsigned char int1[] = { 0x01, 0x00, 0x00, 0x00, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' };
    static const unsigned char short1[] = { 0x01, 0x00, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' };
    static const unsigned char i64v1[] = { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 'Z', 'Z', 'Z', 'Z' };

    check_int_prefix_case("ip-base", "", int1);
    check_int_prefix_case("ip-h", "h", short1);
    check_int_prefix_case("ip-hh", "hh", int1);
    check_int_prefix_case("ip-l", "l", int1);
    check_int_prefix_case("ip-ll", "ll", i64v1);
    check_int_prefix_case("ip-w", "w", int1);
    check_int_prefix_case("ip-hl", "hl", int1);
    check_int_prefix_case("ip-lh", "lh", int1);
    check_int_prefix_case("ip-hw", "hw", short1);
    check_int_prefix_case("ip-wh", "wh", short1);
    check_int_prefix_case("ip-lw", "lw", int1);
    check_int_prefix_case("ip-wl", "wl", int1);
    check_int_prefix_case("ip-L", "L", int1);
    check_int_prefix_case("ip-Lh", "Lh", int1);
    check_int_prefix_case("ip-hL", "hL", int1);
    check_int_prefix_case("ip-Ll", "Ll", int1);
    check_int_prefix_case("ip-lL", "lL", int1);
    check_int_prefix_case("ip-Lw", "Lw", int1);
    check_int_prefix_case("ip-wL", "wL", int1);
    check_int_prefix_case("ip-hhh", "hhh", int1);
    check_int_prefix_case("ip-lll", "lll", i64v1);
    check_int_prefix_case("ip-www", "www", int1);
    check_int_prefix_case("ip-hhl", "hhl", short1);
    check_int_prefix_case("ip-hlh", "hlh", short1);
    check_int_prefix_case("ip-lhh", "lhh", short1);
    check_int_prefix_case("ip-llh", "llh", i64v1);
    check_int_prefix_case("ip-lhl", "lhl", int1);
    check_int_prefix_case("ip-hll", "hll", i64v1);
    check_int_prefix_case("ip-ww", "ww", int1);
    check_int_prefix_case("ip-LL", "LL", int1);
    check_int_prefix_case("ip-LLh", "LLh", int1);
    check_int_prefix_case("ip-Lhh", "Lhh", short1);
    check_int_prefix_case("ip-hLh", "hLh", short1);
    check_int_prefix_case("ip-lLh", "lLh", int1);
    check_int_prefix_case("ip-Lwh", "Lwh", int1);
    check_int_prefix_case("ip-Lhw", "Lhw", int1);
    check_int_prefix_case("ip-wLh", "wLh", int1);
    check_int_prefix_case("ip-lww", "lww", int1);
    check_int_prefix_case("ip-hww", "hww", short1);
    check_int_prefix_case("ip-wwh", "wwh", short1);
    check_int_prefix_case("ip-LLhh", "LLhh", int1);
    check_int_prefix_case("ip-lLhh", "lLhh", int1);
    check_int_prefix_case("ip-Lll", "Lll", i64v1);
    check_int_prefix_case("ip-llL", "llL", i64v1);
    check_int_prefix_case("ip-hlw", "hlw", int1);
    check_int_prefix_case("ip-lhw", "lhw", int1);
    check_int_prefix_case("ip-hhlw", "hhlw", short1);
    check_int_prefix_case("ip-I32", "I32", int1);
    check_int_prefix_case("ip-I64", "I64", i64v1);
    check_int_prefix_case("ip-j", "j", i64v1);
    check_int_prefix_case("ip-hI64", "hI64", i64v1);
    check_int_prefix_case("ip-I64h", "I64h", i64v1);
    check_int_prefix_case("ip-lI64", "lI64", i64v1);
    check_int_prefix_case("ip-I64l", "I64l", i64v1);
    check_int_prefix_case("ip-hhw", "hhw", int1);
    check_int_prefix_case("ip-hhww", "hhww", int1);
    check_int_prefix_case("ip-hlhh", "hlhh", int1);
}



typedef struct {
    const char *name;
    const char *input;
    const char *format;
    unsigned size;
    int expected_ret;
    int expected_errno;
    int expected_count;
    unsigned char expected[16];
} MBS_N2W_CASE;

typedef struct {
    const char *name;
    const wchar_t *input;
    const wchar_t *format;
    unsigned size;
    int expected_ret;
    int expected_errno;
    int expected_count;
    unsigned char expected[16];
} MBS_W2N_CASE;

static void
check_mbs_n2w(const MBS_N2W_CASE *test)
{
    union { unsigned char b[32]; wchar_t w[16]; } u;
    int r, e, count;

    memset(u.b, 'Z', sizeof(u.b));
    count = -7;
    errno = 0;
    r = psscanf_s(test->input, test->format, u.w, test->size, &count);
    e = errno;
    ok(r == test->expected_ret, "%s ret=%d\n", test->name, r);
    ok(e == test->expected_errno, "%s errno=%d\n", test->name, e);
    ok(count == test->expected_count, "%s count=%d\n", test->name, count);
    ok(!memcmp(u.b, test->expected, sizeof(test->expected)), "%s destination differs\n", test->name);
}

static void
check_mbs_w2n(const MBS_W2N_CASE *test)
{
    union { unsigned char b[32]; wchar_t w[16]; } u;
    int r, e, count;

    memset(u.b, 'Z', sizeof(u.b));
    count = -7;
    errno = 0;
    r = pswscanf_s(test->input, test->format, u.b, test->size, &count);
    e = errno;
    ok(r == test->expected_ret, "%s ret=%d\n", test->name, r);
    ok(e == test->expected_errno, "%s errno=%d\n", test->name, e);
    ok(count == test->expected_count, "%s count=%d\n", test->name, count);
    ok(!memcmp(u.b, test->expected, sizeof(test->expected)), "%s destination differs\n", test->name);
}

static void
test_mbs_conversion(void)
{
    static const MBS_N2W_CASE narrow_cases[] = {
    { "n2w-c-base", "\x82\xa0x", "%lc%n", 4, 1, 0, 2, { 0x42, 0x30, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-w1", "\x82\xa0x", "%1lc%n", 4, 1, 0, 2, { 0x42, 0x30, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-w2", "\x82\xa0x", "%2lc%n", 6, 1, 0, 3, { 0x42, 0x30, 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-two", "\x82\xa0\x82\xa0x", "%2lc%n", 6, 1, 0, 4, { 0x42, 0x30, 0x42, 0x30, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-s0", "\x82\xa0x", "%lc%n", 0, 0, ENOMEM, -7, { 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-s1", "\x82\xa0x", "%lc%n", 1, 1, 0, 2, { 0x42, 0x30, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-ascii-s1", "x", "%lc%n", 1, 1, 0, 1, { 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-base", "\x82\xa0 x", "%ls%n", 4, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-two", "\x82\xa0\x82\xa0 x", "%ls%n", 6, 1, 0, 4, { 0x42, 0x30, 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-w1", "\x82\xa0 x", "%1ls%n", 4, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-w2", "\x82\xa0 x", "%2ls%n", 4, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-w3", "\x82\xa0 x", "%3ls%n", 4, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-s0", "\x82\xa0 x", "%ls%n", 0, 0, ENOMEM, -7, { 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-s1", "\x82\xa0 x", "%ls%n", 1, 0, ENOMEM, -7, { 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-s2", "\x82\xa0 x", "%ls%n", 2, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-s3", "\x82\xa0 x", "%ls%n", 3, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-ascii", "xy z", "%ls%n", 4, 1, 0, 2, { 0x78, 0x00, 0x79, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-leadonly", "\x82", "%lc%n", 4, 1, 0, 2, { 0xfb, 0x30, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-invalid", "\xffx", "%lc%n", 4, 1, 42, 1, { 0xf3, 0xf8, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-leadascii", "\x82x", "%lc%n", 4, 1, 0, 2, { 0x39, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-ff2", "\xffx", "%2lc%n", 6, 1, 42, 2, { 0xf3, 0xf8, 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-mixed", "\x82\xa0\xffx", "%3lc%n", 8, 1, 42, 4, { 0x42, 0x30, 0xf3, 0xf8, 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-c-fullspace", "\x81\x40x", "%lc%n", 4, 1, 0, 2, { 0x00, 0x30, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-leadspace", "\x82 x", "%ls%n", 4, 1, 0, 3, { 0xfb, 0x30, 0x78, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-two-w1", "\x82\xa0\x82\xa0", "%1ls%n", 6, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-two-w2", "\x82\xa0\x82\xa0", "%2ls%n", 6, 1, 0, 4, { 0x42, 0x30, 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-mbascii", "\x82\xa0x y", "%ls%n", 6, 1, 0, 3, { 0x42, 0x30, 0x78, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-ff", "\xff x", "%ls%n", 5, 1, 42, 1, { 0xf3, 0xf8, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-ffx", "\xffx y", "%ls%n", 6, 1, 42, 2, { 0xf3, 0xf8, 0x78, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-fullspace", "\x81\x40x", "%ls%n", 6, 1, 0, 3, { 0x00, 0x30, 0x78, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-s-mixed", "\x82\xa0\xffx y", "%ls%n", 8, 1, 42, 4, { 0x42, 0x30, 0xf3, 0xf8, 0x78, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-set-valid", "\x82\xa0 x", "%l[^ ]%n", 8, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-set-leadonly", "\x82", "%l[^ ]%n", 8, 1, 0, 2, { 0xfb, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-set-invalid", "\xff x", "%l[^ ]%n", 8, 1, 42, 1, { 0xf3, 0xf8, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-set-leadascii", "\x82x ", "%l[^ ]%n", 8, 1, 0, 2, { 0x39, 0xff, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-set-mixed", "\x82\xa0\xffx y", "%l[^ ]%n", 10, 1, 42, 4, { 0x42, 0x30, 0xf3, 0xf8, 0x78, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-set-w1", "\x82\xa0\x82\xa0", "%1l[^ ]%n", 8, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-set-w2", "\x82\xa0\x82\xa0", "%2l[^ ]%n", 8, 1, 0, 4, { 0x42, 0x30, 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-set-s2", "\x82\xa0 x", "%l[^ ]%n", 2, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-set-s3", "\x82\xa0 x", "%l[^ ]%n", 3, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-posset-pairset", "\x82\xa0x", "%l[\x82\xa0]%n", 8, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-posset-leadset", "\x82\xa0x", "%l[\x82]%n", 8, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-posset-trailset", "\x82\xa0x", "%l[\xa0]%n", 8, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-posset-asciiset", "\x82\xa0x", "%l[x]%n", 8, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-posset-invalidset", "\xffx", "%l[\xff]%n", 8, 1, 42, 1, { 0xf3, 0xf8, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-posset-range", "\x82\xa0x", "%l[\x82-\x84]%n", 8, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-posset-w1", "\x82\xa0\x82\xa0x", "%1l[\x82\xa0]%n", 8, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-posset-w2", "\x82\xa0\x82\xa0x", "%2l[\x82\xa0]%n", 8, 1, 0, 4, { 0x42, 0x30, 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-posset-s3", "\x82\xa0x", "%l[\x82\xa0]%n", 3, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-posset-s2", "\x82\xa0x", "%l[\x82\xa0]%n", 2, 1, 0, 2, { 0x42, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-bound-lead-eof", "\x82", "%l[\x82]%n", 8, 1, 0, 2, { 0xfb, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-bound-leadascii", "\x82x", "%l[\x82]%n", 8, 1, 0, 2, { 0x39, 0xff, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-bound-leadascii-more", "\x82xy", "%l[\x82]%n", 8, 1, 0, 2, { 0x39, 0xff, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-bound-pair-ascii", "\x82x", "%l[\x82\xa0]%n", 8, 1, 0, 2, { 0x39, 0xff, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-bound-w1-ascii", "\x82xy", "%1l[\x82]%n", 8, 1, 0, 2, { 0x39, 0xff, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-bound-leadinvalid", "\x82\xffx", "%l[\x82]%n", 8, 1, 0, 2, { 0xfb, 0x30, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-bound-invalid-eof", "\xff", "%l[\xff]%n", 8, 1, 42, 1, { 0xf3, 0xf8, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "n2w-bound-lead-s2", "\x82x", "%l[\x82]%n", 2, 1, 0, 2, { 0x39, 0xff, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    };
    static const MBS_W2N_CASE wide_cases[] = {
    { "w2n-s-base", L"\x3042 x", L"%hs%n", 4, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-two", L"\x3042\x3042 x", L"%hs%n", 6, 1, 0, 2, { 0x82, 0xa0, 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-w1", L"\x3042 x", L"%1hs%n", 4, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-w2", L"\x3042 x", L"%2hs%n", 4, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-w3", L"\x3042 x", L"%3hs%n", 4, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-s0", L"\x3042 x", L"%hs%n", 0, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-s1", L"\x3042 x", L"%hs%n", 1, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-s2", L"\x3042 x", L"%hs%n", 2, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-s3", L"\x3042 x", L"%hs%n", 3, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-ascii", L"xy z", L"%hs%n", 4, 1, 0, 2, { 0x78, 0x79, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-two-w1", L"\x3042\x3042 x", L"%1hs%n", 8, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-two-w2", L"\x3042\x3042 x", L"%2hs%n", 8, 1, 0, 2, { 0x82, 0xa0, 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-two-s4", L"\x3042\x3042 x", L"%hs%n", 4, 0, ENOMEM, -7, { 0x00, 0xa0, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-two-s5", L"\x3042\x3042 x", L"%hs%n", 5, 1, 0, 2, { 0x82, 0xa0, 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-mbascii", L"\x3042x y", L"%hs%n", 6, 1, 0, 2, { 0x82, 0xa0, 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-s-euro", L"\x20acx z", L"%hs%n", 6, 1, 42, 2, { 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-set-valid", L"\x3042 x", L"%h[^ ]%n", 8, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-set-two", L"\x3042\x3042 x", L"%h[^ ]%n", 8, 1, 0, 2, { 0x82, 0xa0, 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-set-w1", L"\x3042\x3042 x", L"%1h[^ ]%n", 8, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-set-w2", L"\x3042\x3042 x", L"%2h[^ ]%n", 8, 1, 0, 2, { 0x82, 0xa0, 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-set-s4", L"\x3042\x3042 x", L"%h[^ ]%n", 4, 0, ENOMEM, -7, { 0x00, 0xa0, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-set-s5", L"\x3042\x3042 x", L"%h[^ ]%n", 5, 1, 0, 2, { 0x82, 0xa0, 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-set-mixed", L"\x3042x y", L"%h[^ ]%n", 8, 1, 0, 2, { 0x82, 0xa0, 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-set-euro", L"\x20acx z", L"%h[^ ]%n", 8, 1, 42, 2, { 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-set-euro2", L"\x20ac\x3042 z", L"%h[^ ]%n", 8, 1, 42, 2, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-posset-exact", L"\x3042x", L"%h[\x3042]%n", 8, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-posset-exactx", L"\x3042x", L"%h[\x3042x]%n", 8, 1, 0, 2, { 0x82, 0xa0, 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-posset-w1", L"\x3042\x3042x", L"%1h[\x3042]%n", 8, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-posset-w2", L"\x3042\x3042x", L"%2h[\x3042]%n", 8, 1, 0, 2, { 0x82, 0xa0, 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-posset-euroset", L"\x20acx", L"%h[\x20ac]%n", 8, 0, 42, -7, { 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-posset-euroxset", L"\x20acx", L"%h[\x20acx]%n", 8, 1, 42, 2, { 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-posset-range", L"\x3042x", L"%h[\x3041-\x3043]%n", 8, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-posset-nomatch", L"\x3042x", L"%h[x]%n", 8, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-euro-eof-n", L"\x20ac", L"%h[\x20ac]%n", 8, 0, 42, -7, { 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-euro-eof-s1", L"\x20ac", L"%h[\x20ac]%n", 1, 0, 12, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-euro-eof-s2", L"\x20ac", L"%h[\x20ac]%n", 2, 0, 12, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-euro-c", L"\x20ac", L"%hc%n", 8, 0, 42, -7, { 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-euro-c2", L"\x20acx", L"%2hc%n", 8, 1, 42, 2, { 0x78, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-euro-s", L"\x20ac x", L"%hs%n", 8, 0, 42, -7, { 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-euro-sx", L"\x20acx z", L"%hs%n", 8, 1, 42, 2, { 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-set-end", L"\x20ac", L"%h[\x20ac]", 8, 0, 42, -7, { 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-set-lit", L"\x20acx", L"%h[\x20ac]x", 8, 0, 42, -7, { 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-ascii-s1", L"a", L"%h[a]%n", 1, 0, 12, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-ascii-s2", L"a", L"%h[a]%n", 2, 1, 0, 1, { 0x61, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-ascii-s3", L"a", L"%h[a]%n", 3, 1, 0, 1, { 0x61, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-mb-s2", L"\x3042", L"%h[\x3042]%n", 2, 0, 12, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-mb-s3", L"\x3042", L"%h[\x3042]%n", 3, 1, 0, 1, { 0x82, 0xa0, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-bound-euro-s-eof", L"\x20ac", L"%hs%n", 8, 0, 42, -7, { 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-unconv-c-s0", L"\x20ac", L"%hc%n", 0, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-unconv-c-s1", L"\x20ac", L"%hc%n", 1, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-unconv-c-s2", L"\x20ac", L"%hc%n", 2, 0, EILSEQ, -7, { 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-unconv-c2-s3", L"\x20acx", L"%2hc%n", 3, 1, EILSEQ, 2, { 0x78, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-unconv-s-s0", L"\x20ac x", L"%hs%n", 0, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-unconv-s-s1", L"\x20ac x", L"%hs%n", 1, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-unconv-s-s2", L"\x20ac x", L"%hs%n", 2, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-unconv-s-s3", L"\x20ac x", L"%hs%n", 3, 0, EILSEQ, -7, { 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-unconv-sx-s2", L"\x20acx z", L"%hs%n", 2, 0, ENOMEM, -7, { 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    { "w2n-unconv-sx-s3", L"\x20acx z", L"%hs%n", 3, 1, EILSEQ, 2, { 0x78, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    };
    unsigned i;
    char *loc;

    ok(psetlocale != NULL, "setlocale missing\n");
    loc = psetlocale ? psetlocale(LC_CTYPE, "Japanese_Japan.932") : NULL;
    ok(loc != NULL, "Japanese_Japan.932 locale unavailable\n");
    if (!loc)
        return;
    for (i = 0; i < sizeof(narrow_cases) / sizeof(narrow_cases[0]); i++)
        check_mbs_n2w(&narrow_cases[i]);
    for (i = 0; i < sizeof(wide_cases) / sizeof(wide_cases[0]); i++)
        check_mbs_w2n(&wide_cases[i]);

    {
        struct { const char *name; const void *input; int wide; int ret; int x; int count; } cases[] = {
            { "ws-int-n-fullspace", "\x81\x40" "7", 0, 0, -7, -7 },
            { "ws-int-n-ascii", " 7", 0, 1, 7, 2 },
            { "ws-int-w-fullspace", L"\x3000" L"7", 1, 1, 7, 2 },
            { "ws-int-w-ascii", L" 7", 1, 1, 7, 2 },
        };
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            int r, e, x, count;
            x = -7;
            count = -7;
            errno = 0;
            if (cases[i].wide)
                r = pswscanf_s((const wchar_t *)cases[i].input, L"%d%n", &x, &count);
            else
                r = psscanf_s((const char *)cases[i].input, "%d%n", &x, &count);
            e = errno;
            ok(r == cases[i].ret && e == 0 && x == cases[i].x && count == cases[i].count,
               "%s ret=%d errno=%d x=%d count=%d\n", cases[i].name, r, e, x, count);
        }
    }
    {
        union { unsigned char b[32]; wchar_t w[16]; } u;
        static const struct { const char *name; const void *input; int wide; int count; unsigned char expected[16]; } cases[] = {
            { "ws-str-n-fullspace", "a\x81\x40" "b", 0, 4, { 0x61, 0x81, 0x40, 0x62, 0x00, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' } },
            { "ws-str-n-ascii", "a b", 0, 1, { 0x61, 0x00, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' } },
            { "ws-str-w-fullspace", L"a\x3000" L"b", 1, 3, { 0x61, 0x00, 0x00, 0x30, 0x62, 0x00, 0x00, 0x00, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' } },
            { "ws-str-w-ascii", L"a b", 1, 1, { 0x61, 0x00, 0x00, 0x00, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' } },
            { "ws-strlead-n-fullspace", "\x81\x40" "x", 0, 3, { 0x81, 0x40, 0x78, 0x00, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' } },
            { "ws-strlead-w-fullspace", L"\x3000" L"x", 1, 2, { 0x78, 0x00, 0x00, 0x00, 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z', 'Z' } },
        };
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            int r, e, count;
            memset(u.b, 'Z', sizeof(u.b));
            count = -7;
            errno = 0;
            if (cases[i].wide)
                r = pswscanf_s((const wchar_t *)cases[i].input, L"%s%n", u.w, 16u, &count);
            else
                r = psscanf_s((const char *)cases[i].input, "%s%n", u.b, 16u, &count);
            e = errno;
            ok(r == 1 && e == 0 && count == cases[i].count,
               "%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
            ok(!memcmp(u.b, cases[i].expected, sizeof(cases[i].expected)), "%s destination differs\n", cases[i].name);
        }
    }
    {
        union { unsigned char b[32]; wchar_t w[16]; } u;
        static const struct { const char *name; const void *input; int wide; int count; unsigned char expected[4]; } cases[] = {
            { "ws-fmt-n-fullspace", "\x81\x40" "x", 0, 1, { 0x81, 'Z', 'Z', 'Z' } },
            { "ws-fmt-n-ascii", " x", 0, 2, { 0x78, 'Z', 'Z', 'Z' } },
            { "ws-fmt-w-fullspace", L"\x3000" L"x", 1, 2, { 0x78, 0x00, 'Z', 'Z' } },
            { "ws-fmt-w-ascii", L" x", 1, 2, { 0x78, 0x00, 'Z', 'Z' } },
        };
        for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
            int r, e, count;
            memset(u.b, 'Z', sizeof(u.b));
            count = -7;
            errno = 0;
            if (cases[i].wide)
                r = pswscanf_s((const wchar_t *)cases[i].input, L" %c%n", u.w, 1u, &count);
            else
                r = psscanf_s((const char *)cases[i].input, " %c%n", u.b, 1u, &count);
            e = errno;
            ok(r == 1 && e == 0 && count == cases[i].count && !memcmp(u.b, cases[i].expected, sizeof(cases[i].expected)),
               "%s ret=%d errno=%d count=%d bytes=%02x%02x%02x%02x\n",
               cases[i].name, r, e, count, u.b[0], u.b[1], u.b[2], u.b[3]);
        }
    }

    psetlocale(LC_CTYPE, "C");
}



static void
test_float_width_pushback(void)
{
    static const struct { const char *name; const char *input; const char *format; int ret; unsigned bits; int count; unsigned ch; } cases[] = {
        { "expplus-full-w1", "1e+2x", "%1f%n%c", 2, 0x3f800000, 1, 0x65 },
        { "expplus-full-w2", "1e+2x", "%2f%n%c", 2, 0x3f800000, 2, 0x2b },
        { "expplus-full-w3", "1e+2x", "%3f%n%c", 2, 0x3f800000, 3, 0x32 },
        { "expplus-full-w4", "1e+2x", "%4f%n%c", 2, 0x42c80000, 4, 0x78 },
        { "expplus-full-w5", "1e+2x", "%5f%n%c", 2, 0x42c80000, 4, 0x78 },
        { "expminus-full-w3", "1e-2x", "%3f%n%c", 2, 0x3f800000, 3, 0x32 },
        { "expminus-full-w4", "1e-2x", "%4f%n%c", 2, 0x3c23d70a, 4, 0x78 },
        { "expminus-truncated", "1e-x", "%f%n%c", 2, 0x3f800000, 3, 0x78 },
        { "expplus-truncated-w2", "1e+x", "%2f%n%c", 2, 0x3f800000, 2, 0x2b },
        { "expplus-truncated-w3", "1e+x", "%3f%n%c", 2, 0x3f800000, 3, 0x78 },
        { "expplus-end", "1e+", "%f%n%c", 1, 0x3f800000, 3, 0x5a },
        { "expminus-end", "1e-", "%f%n%c", 1, 0x3f800000, 3, 0x5a },
        { "leadexp-w1", " 1e+2x", "%1f%n%c", 2, 0x3f800000, 2, 0x65 },
        { "leadexp-w2", " 1e+2x", "%2f%n%c", 2, 0x3f800000, 3, 0x2b },
        { "leadexp-w3", " 1e+2x", "%3f%n%c", 2, 0x3f800000, 4, 0x32 },
        { "leadexp-w4", " 1e+2x", "%4f%n%c", 2, 0x42c80000, 5, 0x78 },
        { "leadexp-w5", " 1e+2x", "%5f%n%c", 2, 0x42c80000, 5, 0x78 },
        { "leadexp-w6", " 1e+2x", "%6f%n%c", 2, 0x42c80000, 5, 0x78 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        float f;
        unsigned bits;
        int r, e, count;
        char ch;
        wchar_t winput[32], wformat[32], wch;
        unsigned k;
        f = 9.0f;
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psscanf_s(cases[i].input, cases[i].format, &f, &count, &ch, 1u);
        e = errno;
        memcpy(&bits, &f, sizeof(bits));
        ok(r == cases[i].ret && e == 0 && bits == cases[i].bits && count == cases[i].count,
           "n-fwp-%s ret=%d errno=%d bits=%08x count=%d\n", cases[i].name, r, e, bits, count);
        ok((unsigned char)ch == cases[i].ch, "n-fwp-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; cases[i].input[k]; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        f = 9.0f;
        count = -7;
        wch = L'Z';
        errno = 0;
        r = pswscanf_s(winput, wformat, &f, &count, &wch, 1u);
        e = errno;
        memcpy(&bits, &f, sizeof(bits));
        ok(r == cases[i].ret && e == 0 && bits == cases[i].bits && count == cases[i].count,
           "w-fwp-%s ret=%d errno=%d bits=%08x count=%d\n", cases[i].name, r, e, bits, count);
        ok((unsigned)wch == cases[i].ch, "w-fwp-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}



static void
test_bounded_float_width_pushback(void)
{
    static const struct { const char *name; const char *input; unsigned length; const char *format; int ret; unsigned bits; int count; unsigned ch; } cases[] = {
        { "len1", "1e+2x", 1, "%f%n%c", 1, 0x3f800000, 1, 0x5a },
        { "len2", "1e+2x", 2, "%f%n%c", 1, 0x3f800000, 2, 0x5a },
        { "len3", "1e+2x", 3, "%f%n%c", 1, 0x3f800000, 3, 0x5a },
        { "len4", "1e+2x", 4, "%f%n%c", 1, 0x42c80000, 4, 0x5a },
        { "len5", "1e+2x", 5, "%f%n%c", 2, 0x42c80000, 4, 0x78 },
        { "w1", "1e+2x", 5, "%1f%n%c", 2, 0x3f800000, 1, 0x65 },
        { "w2", "1e+2x", 5, "%2f%n%c", 2, 0x3f800000, 2, 0x2b },
        { "w3", "1e+2x", 5, "%3f%n%c", 2, 0x3f800000, 3, 0x32 },
        { "w4", "1e+2x", 5, "%4f%n%c", 2, 0x42c80000, 4, 0x78 },
        { "w5", "1e+2x", 5, "%5f%n%c", 2, 0x42c80000, 4, 0x78 },
        { "w4len3", "1e+2x", 3, "%4f%n%c", 1, 0x3f800000, 3, 0x5a },
        { "w4len4", "1e+2x", 4, "%4f%n%c", 1, 0x42c80000, 4, 0x5a },
        { "leadlen4", " 1e+2x", 4, "%3f%n%c", 1, 0x3f800000, 4, 0x5a },
        { "leadlen5", " 1e+2x", 5, "%3f%n%c", 2, 0x3f800000, 4, 0x32 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        float f;
        unsigned bits;
        int r, e, count;
        char ch;
        wchar_t winput[32], wformat[32], wch;
        unsigned k;
        f = 9.0f;
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, &f, &count, &ch, 1u);
        e = errno;
        memcpy(&bits, &f, sizeof(bits));
        ok(r == cases[i].ret && e == 0 && bits == cases[i].bits && count == cases[i].count,
           "ln-fwp-%s ret=%d errno=%d bits=%08x count=%d\n", cases[i].name, r, e, bits, count);
        ok((unsigned char)ch == cases[i].ch, "ln-fwp-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; cases[i].input[k]; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        f = 9.0f;
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, &f, &count, &wch, 1u);
        e = errno;
        memcpy(&bits, &f, sizeof(bits));
        ok(r == cases[i].ret && e == 0 && bits == cases[i].bits && count == cases[i].count,
           "lw-fwp-%s ret=%d errno=%d bits=%08x count=%d\n", cases[i].name, r, e, bits, count);
        ok((unsigned)wch == cases[i].ch, "lw-fwp-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_bounded_mb_conversion(void)
{
    static const struct { const char *name; const char *input; unsigned length; const char *format; int count; unsigned out0; unsigned out1; unsigned out2; unsigned out3; } cases[] = {
        { "c-trunc", "\x82\xa0x", 1, "%lc%n", 2, 0x30fb, 0x5a, 0x5a, 0x5a },
        { "c-full", "\x82\xa0x", 2, "%lc%n", 2, 0x3042, 0x5a, 0x5a, 0x5a },
        { "c-fullx", "\x82\xa0x", 3, "%lc%n", 2, 0x3042, 0x5a, 0x5a, 0x5a },
        { "c2-trunc", "\x82\xa0\x82\xa0x", 3, "%2lc%n", 4, 0x3042, 0x30fb, 0x5a, 0x5a },
        { "c2-full", "\x82\xa0\x82\xa0x", 4, "%2lc%n", 4, 0x3042, 0x3042, 0x5a, 0x5a },
        { "s-trunc", "\x82\xa0x", 1, "%ls%n", 2, 0x30fb, 0, 0x5a, 0x5a },
        { "s-full", "\x82\xa0x", 2, "%ls%n", 2, 0x3042, 0, 0x5a, 0x5a },
        { "s-fullx", "\x82\xa0x", 3, "%ls%n", 3, 0x3042, 0x78, 0, 0x5a },
        { "s2-trunc", "\x82\xa0\x82\xa0x", 3, "%ls%n", 4, 0x3042, 0x30fb, 0, 0x5a },
        { "s2-full", "\x82\xa0\x82\xa0x", 4, "%ls%n", 4, 0x3042, 0x3042, 0, 0x5a },
        { "s2-fullx", "\x82\xa0\x82\xa0x", 5, "%ls%n", 5, 0x3042, 0x3042, 0x78, 0 },
        { "set-trunc", "\x82\xa0x", 1, "%l[\x82]%n", 2, 0x30fb, 0, 0x5a, 0x5a },
        { "set-full", "\x82\xa0x", 2, "%l[\x82]%n", 2, 0x3042, 0, 0x5a, 0x5a },
        { "set-fullx", "\x82\xa0x", 3, "%l[\x82]%n", 2, 0x3042, 0, 0x5a, 0x5a },
    };
    unsigned int i;
    char *loc;
    ok(psetlocale != NULL, "setlocale missing\n");
    loc = psetlocale ? psetlocale(LC_CTYPE, "Japanese_Japan.932") : NULL;
    ok(loc != NULL, "Japanese_Japan.932 locale unavailable\n");
    if (!loc)
        return;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        wchar_t out[8];
        int r, e, count;
        unsigned k;
        for (k = 0; k < 8; k++) out[k] = L'Z';
        count = -7;
        errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, out, 8u, &count);
        e = errno;
        ok(r == 1 && e == 0 && count == cases[i].count,
           "bm-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok((unsigned)out[0] == cases[i].out0 && (unsigned)out[1] == cases[i].out1 &&
           (unsigned)out[2] == cases[i].out2 && (unsigned)out[3] == cases[i].out3,
           "bm-%s out=%04x,%04x,%04x,%04x\n", cases[i].name,
           (unsigned)out[0], (unsigned)out[1], (unsigned)out[2], (unsigned)out[3]);
    }
    psetlocale(LC_CTYPE, "C");
}



static void
test_bounded_nul_float(void)
{
    static const struct { const char *name; const char *input; unsigned size; unsigned length; int ret; int count; unsigned ch; } cases[] = {
        { "digit-len1", "1\0x", 3, 1, 1, 1, 0x5a },
        { "digit-len2", "1\0x", 3, 2, 2, 1, 0x00 },
        { "digit-len3", "1\0x", 3, 3, 2, 1, 0x00 },
        { "exp-len2", "1e\0x", 4, 2, 1, 2, 0x5a },
        { "exp-len3", "1e\0x", 4, 3, 2, 2, 0x00 },
        { "exp-len4", "1e\0x", 4, 4, 2, 2, 0x00 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        float f;
        unsigned bits, k;
        int r, e, count;
        char ch;
        wchar_t winput[8], wformat[16], wch;
        f = 9.0f;
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, "%f%n%c", &f, &count, &ch, 1u);
        e = errno;
        memcpy(&bits, &f, sizeof(bits));
        ok(r == cases[i].ret && e == 0 && bits == 0x3f800000 && count == cases[i].count,
           "ln-nulf-%s ret=%d errno=%d bits=%08x count=%d\n", cases[i].name, r, e, bits, count);
        ok((unsigned char)ch == cases[i].ch, "ln-nulf-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; k < cases[i].size; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; "%f%n%c"[k]; k++) wformat[k] = (unsigned char)"%f%n%c"[k];
        wformat[k] = 0;
        f = 9.0f;
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, &f, &count, &wch, 1u);
        e = errno;
        memcpy(&bits, &f, sizeof(bits));
        ok(r == cases[i].ret && e == 0 && bits == 0x3f800000 && count == cases[i].count,
           "lw-nulf-%s ret=%d errno=%d bits=%08x count=%d\n", cases[i].name, r, e, bits, count);
        ok((unsigned)wch == cases[i].ch, "lw-nulf-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_bounded_nul_mb_conversion(void)
{
    static const struct { const char *name; unsigned length; const char *format; int ret; int err; int count; unsigned out0; unsigned out1; unsigned out2; unsigned ch; } cases[] = {
        { "c-trunc", 1, "%lc%n%c", 1, 0, 2, 0x30fb, 0x5a, 0x5a, 0x5a },
        { "c-nul", 2, "%lc%n%c", 1, 42, 2, 0x003f, 0x5a, 0x5a, 0x5a },
        { "c-nulx", 3, "%lc%n%c", 2, 42, 2, 0x003f, 0x5a, 0x5a, 0x78 },
        { "s-trunc", 1, "%ls%n", 1, 0, 2, 0x30fb, 0, 0x5a, 0x5a },
        { "s-nul", 2, "%ls%n", 1, 42, 2, 0x003f, 0, 0x5a, 0x5a },
        { "s-nulx", 3, "%ls%n", 1, 42, 3, 0x003f, 0x78, 0, 0x5a },
        { "set-trunc", 1, "%l[\x82]%n", 1, 0, 2, 0x30fb, 0, 0x5a, 0x5a },
        { "set-nul", 2, "%l[\x82]%n", 1, 42, 2, 0x003f, 0, 0x5a, 0x5a },
        { "set-nulx", 3, "%l[\x82]%n", 1, 42, 2, 0x003f, 0, 0x5a, 0x5a },
    };
    unsigned int i;
    char *loc;
    ok(psetlocale != NULL, "setlocale missing\n");
    loc = psetlocale ? psetlocale(LC_CTYPE, "Japanese_Japan.932") : NULL;
    ok(loc != NULL, "Japanese_Japan.932 locale unavailable\n");
    if (!loc)
        return;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        wchar_t out[8];
        int r, e, count;
        char ch;
        unsigned k;
        for (k = 0; k < 8; k++) out[k] = L'Z';
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s("\x82\0x", cases[i].length, cases[i].format, out, 8u, &count, &ch, 1u);
        e = errno;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count,
           "bnm-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok((unsigned)out[0] == cases[i].out0 && (unsigned)out[1] == cases[i].out1 &&
           (unsigned)out[2] == cases[i].out2 && (unsigned char)ch == cases[i].ch,
           "bnm-%s out=%04x,%04x,%04x ch=%02x\n", cases[i].name,
           (unsigned)out[0], (unsigned)out[1], (unsigned)out[2], (unsigned char)ch);
    }
    psetlocale(LC_CTYPE, "C");
}




static void
test_pointer_width(void)
{
    static const struct { const char *name; const char *input; unsigned length; const char *format; int count; unsigned long long ptr; unsigned ch; } cases[] = {
        { "hex", "1234x", 5, "%p%n%c", 4, 0x1234, 0x78 },
        { "hexprefix", "0x1234x", 7, "%p%n%c", 1, 0, 0x78 },
        { "prefixonly", "0x", 2, "%p%n%c", 1, 0, 0x78 },
        { "plus", "+123x", 5, "%p%n%c", 4, 0x123, 0x78 },
        { "minus", "-123x", 5, "%p%n%c", 4, 0xfffffffffffffeddULL, 0x78 },
        { "width4", "123456", 6, "%4p%n%c", 4, 0x1234, 0x35 },
        { "width5prefix", "0x1234x", 7, "%5p%n%c", 1, 0, 0x78 },
        { "space-width2", " 123x", 5, "%2p%n%c", 3, 0x12, 0x33 },
        { "uppercase", "0XABcDx", 7, "%p%n%c", 1, 0, 0x58 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        void *ptr;
        unsigned long long pv;
        int r, e, count;
        char ch;
        wchar_t winput[16], wformat[16], wch;
        unsigned k;
        ptr = (void *)(uintptr_t)0x5a5a5a5a5a5a5a5aULL;
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, &ptr, &count, &ch, 1u);
        e = errno;
        pv = (unsigned long long)(uintptr_t)ptr;
        ok(r == 2 && e == 0 && count == cases[i].count,
           "lp-n-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok(pv == cases[i].ptr && (unsigned char)ch == cases[i].ch,
           "lp-n-%s ptr=%llx ch=%02x\n", cases[i].name, pv, (unsigned char)ch);
        for (k = 0; k < cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        ptr = (void *)(uintptr_t)0x5a5a5a5a5a5a5a5aULL;
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, &ptr, &count, &wch, 1u);
        e = errno;
        pv = (unsigned long long)(uintptr_t)ptr;
        ok(r == 2 && e == 0 && count == cases[i].count,
           "lp-w-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok(pv == cases[i].ptr && (unsigned)wch == cases[i].ch,
           "lp-w-%s ptr=%llx ch=%04x\n", cases[i].name, pv, (unsigned)wch);
    }
}




static void
test_pointer_prefixes(void)
{
    static const char *formats[] = {
        "%p%n%c", "%hp%n%c", "%hhp%n%c", "%hhhp%n%c", "%lp%n%c", "%llp%n%c",
        "%wp%n%c", "%Lp%n%c", "%jp%n%c", "%I32p%n%c", "%I64p%n%c"
    };
    unsigned int i;
    for (i = 0; i < sizeof(formats) / sizeof(formats[0]); i++) {
        unsigned char out[16];
        int r, e, count, k;
        char ch;
        wchar_t winput[8], wformat[24], wch;
        memset(out, 'Z', sizeof(out));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s("123x", 4, formats[i], out, &count, &ch, 1u);
        e = errno;
        ok(r == 2 && e == 0 && count == 3,
           "pp-n-%s ret=%d errno=%d count=%d\n", formats[i], r, e, count);
        ok(!memcmp(out, "\x23\x01\0\0\0\0\0\0ZZZZ", 12) && ch == 'x',
           "pp-n-%s out=%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x ch=%02x\n",
           formats[i], out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7],
           out[8], out[9], out[10], out[11], (unsigned char)ch);
        for (k = 0; k < 4; k++) winput[k] = (unsigned char)"123x"[k];
        winput[4] = 0;
        for (k = 0; formats[i][k]; k++) wformat[k] = (unsigned char)formats[i][k];
        wformat[k] = 0;
        memset(out, 'Z', sizeof(out));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, 4, wformat, out, &count, &wch, 1u);
        e = errno;
        ok(r == 2 && e == 0 && count == 3,
           "pp-w-%s ret=%d errno=%d count=%d\n", formats[i], r, e, count);
        ok(!memcmp(out, "\x23\x01\0\0\0\0\0\0ZZZZ", 12) && wch == L'x',
           "pp-w-%s out=%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x ch=%04x\n",
           formats[i], out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7],
           out[8], out[9], out[10], out[11], (unsigned)wch);
    }
}




static void
test_uppercase_conversions(void)
{
    static const struct { const char *name; const char *input; unsigned length; const char *format; int ret; int err; int count; unsigned char expected[12]; unsigned ch; } cases[] = {
        { "float-E", "1.5x", 4, "%E%n%c", 2, 0, 3, { 0x00, 0x00, 0xc0, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "float-G", "1.5x", 4, "%G%n%c", 2, 0, 3, { 0x00, 0x00, 0xc0, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "hex-X", "1fx", 3, "%X%n%c", 2, 0, 2, { 0x1f, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "octal-O", "17x", 3, "%O%n%c", 2, 0, 2, { 0x0f, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "unsigned-U", "17x", 3, "%U%n%c", 2, 0, 2, { 0x11, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "decimal-D", "-17x", 4, "%D%n%c", 2, 0, 3, { 0xef, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "pointer-P", "123x", 4, "%P%n%c", 2, 0, 3, { 0x23, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { float f; unsigned int u; void *p; unsigned char b[16]; } out;
        unsigned char hex[33];
        int r, e, count, k;
        char ch;
        wchar_t winput[12], wformat[20], wch;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "uc-n-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "uc-n-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; k < cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "uc-w-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "uc-w-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}




static void
test_uppercase_integer_prefixes(void)
{
    static const struct { const char *name; const char *input; unsigned length; const char *format; int ret; int err; int count; unsigned char expected[12]; unsigned ch; } cases[] = {
        { "z-octal", "17x", 3, "%zO%n%c", 0, 22, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "z-unsigned", "17x", 3, "%zU%n%c", 0, 22, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "z-decimal", "-17x", 4, "%zD%n%c", 0, 22, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "t-octal", "17x", 3, "%tO%n%c", 0, 22, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "t-unsigned", "17x", 3, "%tU%n%c", 0, 22, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "t-decimal", "-17x", 4, "%tD%n%c", 0, 22, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "width0-octal", "17x", 3, "%0O%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "width0-unsigned", "17x", 3, "%0U%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "width0-decimal", "-17x", 4, "%0D%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "amb-unsigned", "17u", 3, "%Iu%n%c", 2, 0, 2, { 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x75 },
        { "amb-decimal", "-17d", 4, "%Id%n%c", 2, 0, 3, { 0xef, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a }, 0x64 },
        { "amb-auto", "0x17i", 5, "%Ii%n%c", 2, 0, 4, { 0x17, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x69 },
        { "amb-octal", "17o", 3, "%Io%n%c", 2, 0, 2, { 0x0f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x6f },
        { "amb-hex", "1fx", 3, "%Ix%n%c", 2, 0, 2, { 0x1f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "amb-hexcaps", "1fX", 3, "%IX%n%c", 2, 0, 2, { 0x1f, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x58 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { float f; unsigned int u; void *p; unsigned char b[16]; } out;
        unsigned char hex[33];
        int r, e, count, k;
        char ch;
        wchar_t winput[12], wformat[20], wch;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "up-n-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "up-n-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; k < cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "up-w-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "up-w-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}




static void
test_integer_base_prefixes(void)
{
    static const struct { const char *name; const char *input; unsigned length; const char *format; int ret; int err; int count; unsigned char expected[12]; unsigned ch; } cases[] = {
        { "uhex-auto", "0X1fz", 5, "%i%n%c", 2, 0, 4, { 0x1f, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "uhex-hex", "0X1fz", 5, "%x%n%c", 2, 0, 4, { 0x1f, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "neg-uhex-auto", "-0X1fz", 6, "%i%n%c", 2, 0, 5, { 0xe1, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "pos-uhex-hex", "+0X1fz", 6, "%x%n%c", 2, 0, 5, { 0x1f, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "oct-zerohex", "0x1f", 4, "%o%n%c", 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dec-zerohex", "0x1f", 4, "%d%n%c", 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "uns-zerohex", "0x1f", 4, "%u%n%c", 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "auto-oct8", "08z", 3, "%i%n%c", 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x38 },
        { "oct-oct8", "08z", 3, "%o%n%c", 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x38 },
        { "w1-auto", "0x1", 3, "%1i%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "w2-auto", "0x1", 3, "%2i%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "w3-auto", "0x1", 3, "%3i%n%c", 1, 0, 3, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "w1-hex", "0x1", 3, "%1x%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "w2-hex", "0x1", 3, "%2x%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "w3-hex", "0x1", 3, "%3x%n%c", 1, 0, 3, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "w1-sign", "-1z", 3, "%1d%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "w2-sign", "-1z", 3, "%2d%n%c", 2, 0, 2, { 0xff, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "w3-neghex", "-0x1z", 5, "%3i%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "w4-neghex", "-0x1z", 5, "%4i%n%c", 2, 0, 4, { 0xff, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "w3-upauto", "0X1z", 4, "%3i%n%c", 2, 0, 3, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "w3-uphex", "0X1z", 4, "%3x%n%c", 2, 0, 3, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "zero-auto", "0z", 2, "%i%n%c", 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "zero-hex", "0z", 2, "%x%n%c", 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "zero-oct", "0z", 2, "%o%n%c", 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "mal-upauto", "0Xg", 3, "%i%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "mal-uphex", "0Xg", 3, "%x%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "mal-negup", "-0Xg", 4, "%i%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { float f; unsigned int u; void *p; unsigned char b[16]; } out;
        unsigned char hex[33];
        int r, e, count, k;
        char ch;
        wchar_t winput[12], wformat[20], wch;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "ib-n-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "ib-n-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; k < cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "ib-w-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "ib-w-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}




static void
test_integer_width1_prefixes(void)
{
    static const struct { const char *name; const char *input; unsigned length; const char *format; int nret; int wret; int err; int count; unsigned char expected[12]; unsigned ch; } cases[] = {
        { "zero-auto", "0z", 2, "%1i%n%c", 1, 1, 0, 2, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "zero-hex", "0z", 2, "%1x%n%c", 2, 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "dec-zerohex", "0x1", 3, "%1d%n%c", 2, 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "uns-zerohex", "0x1", 3, "%1u%n%c", 2, 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "oct-zerohex", "0x1", 3, "%1o%n%c", 2, 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "upzerohex", "0X1", 3, "%1i%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "auto-xend", "0x", 2, "%1i%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "hex-xend", "0x", 2, "%1x%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned long long ull; void *p; unsigned char b[16]; } out;
        unsigned char hex[33];
        int r, e, count, k;
        char ch;
        wchar_t winput[12], wformat[20], wch;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].nret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "iw-n-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "iw-n-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; k < cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].wret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "iw-w-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "iw-w-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}


static void
test_integer_width1_digits(void)
{
    static const struct { const char *name; const char *input; unsigned length; const char *format; int ret; int err; int count; unsigned char expected[12]; unsigned ch; } cases[] = {
        { "auto-07", "07z", 3, "%1i%n%c", 2, 0, 2, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "auto-08", "08z", 3, "%1i%n%c", 2, 0, 2, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "auto-00", "00z", 3, "%1i%n%c", 2, 0, 2, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "hex-1f", "1fz", 3, "%1x%n%c", 2, 0, 1, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x66 },
        { "auto-1x", "1xz", 3, "%1i%n%c", 2, 0, 1, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "w2-zero", "0z", 2, "%2i%n%c", 2, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { float f; unsigned int u; void *p; unsigned char b[16]; } out;
        unsigned char hex[33];
        int r, e, count, k;
        char ch;
        wchar_t winput[12], wformat[20], wch;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "id-n-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "id-n-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; k < cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "id-w-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "id-w-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}




static void
test_float_lexical(void)
{
    static const struct { const char *name; const char *input; const char *format; int ret; unsigned bits; int count; unsigned ch; } cases[] = {
        { "inf-lower", "infx", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "inf-upper", "INFx", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "infinity-lower", "infinityx", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "infinity-mixed", "InFiNiTyx", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "nan-lower", "nanx", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "nan-upper", "NANx", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "nan-parens", "nan(abc)x", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "nan-empty-parens", "nan()x", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "neginf", "-infx", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "plusinf", "+infx", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "partial-i", "ix", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "partial-in", "inx", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "partial-infi", "infix", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "partial-infin", "infimx", "%f%n%c", 0, 0x41100000, -7, 0x5a },
        { "inf-w1", "infx", "%1f%n%c", 0, 0x41100000, -7, 0x5a },
        { "inf-w2", "infx", "%2f%n%c", 0, 0x41100000, -7, 0x5a },
        { "inf-w3", "infx", "%3f%n%c", 0, 0x41100000, -7, 0x5a },
        { "infinity-w8", "infinityx", "%8f%n%c", 0, 0x41100000, -7, 0x5a },
        { "hex", "0x1p2x", "%f%n%c", 2, 0x00000000, 1, 0x78 },
        { "hex-upper", "0X1P+2x", "%f%n%c", 2, 0x00000000, 1, 0x58 },
        { "hex-exp-end", "0x1p+", "%f%n%c", 2, 0x00000000, 1, 0x78 },
        { "hex-exp-x", "0x1p+x", "%f%n%c", 2, 0x00000000, 1, 0x78 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        float f;
        unsigned bits;
        int r, e, count;
        char ch;
        wchar_t winput[40], wformat[20], wch;
        unsigned k;
        f = 9.0f;
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psscanf_s(cases[i].input, cases[i].format, &f, &count, &ch, 1u);
        e = errno;
        memcpy(&bits, &f, sizeof(bits));
        ok(r == cases[i].ret && e == 0 && bits == cases[i].bits && count == cases[i].count,
           "n-flx-%s ret=%d errno=%d bits=%08x count=%d\n",
           cases[i].name, r, e, bits, count);
        ok((unsigned char)ch == cases[i].ch, "n-flx-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; cases[i].input[k]; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        f = 9.0f;
        count = -7;
        wch = L'Z';
        errno = 0;
        r = pswscanf_s(winput, wformat, &f, &count, &wch, 1u);
        e = errno;
        memcpy(&bits, &f, sizeof(bits));
        ok(r == cases[i].ret && e == 0 && bits == cases[i].bits && count == cases[i].count,
           "w-flx-%s ret=%d errno=%d bits=%08x count=%d\n",
           cases[i].name, r, e, bits, count);
        ok((unsigned)wch == cases[i].ch, "w-flx-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}










static void
test_float_range(void)
{
    static const struct { const char *name; const char *input; const char *format; int ret; int err; int count; unsigned char expected[12]; unsigned ch; } cases[] = {
        { "fmax", "3.402823466e38x", "%f%n%c", 2, 0, 14, { 0xff, 0xff, 0x7f, 0x7f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "fover", "3.402823568e38x", "%f%n%c", 2, 0, 14, { 0x00, 0x00, 0x80, 0x7f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "fhuge", "1e39x", "%f%n%c", 2, 0, 4, { 0x00, 0x00, 0x80, 0x7f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "fneghuge", "-1e39x", "%f%n%c", 2, 0, 5, { 0x00, 0x00, 0x80, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "fminsub", "1.401298464e-45x", "%f%n%c", 2, 0, 15, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "fhalfsub", "7.006492321e-46x", "%f%n%c", 2, 0, 15, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "funder", "1e-46x", "%f%n%c", 2, 0, 5, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "fnegunder", "-1e-46x", "%f%n%c", 2, 0, 6, { 0x00, 0x00, 0x00, 0x80, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dmax", "1.7976931348623157e308x", "%lf%n%c", 2, 0, 22, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xef, 0x7f, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dover", "1.7976931348623159e308x", "%lf%n%c", 2, 0, 22, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf0, 0x7f, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dhuge", "1e309x", "%lf%n%c", 2, 0, 5, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf0, 0x7f, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dneghuge", "-1e309x", "%lf%n%c", 2, 0, 6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf0, 0xff, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dminsub", "4.9406564584124654e-324x", "%lf%n%c", 2, 0, 23, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dhalfsub", "2.4703282292062327e-324x", "%lf%n%c", 2, 0, 23, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dunder", "1e-324x", "%lf%n%c", 2, 0, 6, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dnegunder", "-1e-324x", "%lf%n%c", 2, 0, 7, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dexp", "1d2x", "%f%n%c", 2, 0, 1, { 0x00, 0x00, 0x80, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x64 },
        { "Dexp", "1D2x", "%f%n%c", 2, 0, 1, { 0x00, 0x00, 0x80, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x44 },
        { "exphugepos", "1e999999999999999999x", "%lf%n%c", 2, 0, 20, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf0, 0x7f, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "exphugeneg", "1e-999999999999999999x", "%lf%n%c", 2, 0, 21, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned char b[16]; double d; float f; } out;
        unsigned char hex[33];
        wchar_t winput[64], wformat[32], wch;
        int r, e, count, k;
        char ch;
        unsigned length = strlen(cases[i].input);

        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count &&
           !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "n-fr-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "n-fr-%s ch=%02x\n", cases[i].name, (unsigned char)ch);

        for (k = 0; k < (int)length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count &&
           !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "w-fr-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "w-fr-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_numeric_signs(void)
{
    static const struct { const char *name; const char *input; const char *format; int nret; int wret; int err; int count; unsigned char expected[12]; unsigned ch; } cases[] = {
        { "plus-end", "+", "%d%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "minus-end", "-", "%d%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "plus-x", "+x", "%d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "minus-x", "-x", "%d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "plusplus", "++1x", "%d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "minusminus", "--1x", "%d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "plusminus", "+-1x", "%d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "minusplus", "-+1x", "%d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "plus-space", "+ 1x", "%d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "plus-w1", "+1x", "%1d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "plus-w2", "+1x", "%2d%n%c", 2, 2, 0, 2, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "plus-w3", "+1x", "%3d%n%c", 2, 2, 0, 2, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "minus-w1", "-1x", "%1d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "plus-u-x", "+x", "%u%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "plus-i-x", "+x", "%i%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "plus-hex-x", "+x", "%x%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "plus-p-x", "+x", "%p%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "minus-p-x", "-x", "%p%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fplus-end", "+", "%f%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fplus-x", "+x", "%f%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fplus-w1", "+1x", "%1f%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fplus-w2", "+1x", "%2f%n%c", 2, 2, 0, 2, { 0x00, 0x00, 0x80, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "fplusdot-x", "+.x", "%f%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fminusdot-x", "-.x", "%f%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fplusdot5", "+.5x", "%f%n%c", 2, 2, 0, 3, { 0x00, 0x00, 0x00, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "fdoubleplus", "++1x", "%f%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned char b[16]; double d; float f; void *p; } out;
        unsigned char hex[33];
        wchar_t winput[64], wformat[32], wch;
        int r, e, count, k;
        char ch;
        unsigned length = strlen(cases[i].input);

        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].nret && e == cases[i].err && count == cases[i].count &&
           !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "n-sgn-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "n-sgn-%s ch=%02x\n", cases[i].name, (unsigned char)ch);

        for (k = 0; k < (int)length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].wret && e == cases[i].err && count == cases[i].count &&
           !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "w-sgn-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "w-sgn-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_sign_end_boundaries(void)
{
    static const struct { const char *name; const char *input; const char *format; int nret; int wret; int err; int count; unsigned char expected[12]; unsigned ch; } cases[] = {
        { "fplus-w1-end", "+", "%1f%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fminus-w1-end", "-", "%1f%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fplus-w2-end", "+", "%2f%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fminus-w2-end", "-", "%2f%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fplus-w2-x-end", "+x", "%2f%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fplus-w2-digit-end", "+1", "%2f%n%c", 1, 1, 0, 2, { 0x00, 0x00, 0x80, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fplus-w2-dot-end", "+.", "%2f%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "fplus-w3-dot-end", "+.", "%3f%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "dplus-w1-end", "+", "%1d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "dminus-w1-end", "-", "%1d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "dplus-w2-end", "+", "%2d%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "dplus-w2-x-end", "+x", "%2d%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "dplus-w2-digit-end", "+1", "%2d%n%c", 1, 1, 0, 2, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "iplus-w1-end", "+", "%1i%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "xplus-w1-end", "+", "%1x%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned char b[16]; double d; float f; void *p; } out;
        unsigned char hex[33];
        wchar_t winput[64], wformat[32], wch;
        int r, e, count, k;
        char ch;
        unsigned length = strlen(cases[i].input);

        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].nret && e == cases[i].err && count == cases[i].count &&
           !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "n-se-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "n-se-%s ch=%02x\n", cases[i].name, (unsigned char)ch);

        for (k = 0; k < (int)length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].wret && e == cases[i].err && count == cases[i].count &&
           !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "w-se-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "w-se-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_signed_base_prefixes(void)
{
    static const struct { const char *name; const char *input; const char *format; int nret; int wret; int err; int count; unsigned char expected[12]; unsigned ch; } cases[] = {
        { "auto-plushex", "+0x1x", "%i%n%c", 2, 2, 0, 4, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "auto-minushex", "-0x1x", "%i%n%c", 2, 2, 0, 4, { 0xff, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "hex-plushex", "+0X1x", "%x%n%c", 2, 2, 0, 4, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "auto-plushex-end", "+0x", "%i%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "hex-plushex-end", "+0x", "%x%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "auto-plushex-w4", "+0x", "%4i%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "auto-plushex-w3", "+0x", "%3i%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "auto-plushex-w2", "+0x", "%2i%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "hex-plushex-w4", "+0x1x", "%4x%n%c", 2, 2, 0, 4, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "hex-plushex-w5", "+0x1x", "%5x%n%c", 2, 2, 0, 4, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "auto-pluszero-w2", "+0", "%2i%n%c", 1, 1, 0, 3, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "auto-pluszero-w1", "+0", "%1i%n%c", 0, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "auto-plus07-w2", "+07x", "%2i%n%c", 2, 2, 0, 3, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "hex-pluszero-w2", "+0x", "%2x%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "oct-plus07", "+07x", "%o%n%c", 2, 2, 0, 3, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "dec-plushex", "+0x1x", "%d%n%c", 2, 2, 0, 2, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
        { "unsigned-minushex", "-0x1x", "%u%n%c", 2, 2, 0, 2, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned char b[16]; double d; float f; void *p; } out;
        unsigned char hex[33];
        wchar_t winput[64], wformat[32], wch;
        int r, e, count, k;
        char ch;
        unsigned length = strlen(cases[i].input);

        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].nret && e == cases[i].err && count == cases[i].count &&
           !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "n-sb-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "n-sb-%s ch=%02x\n", cases[i].name, (unsigned char)ch);

        for (k = 0; k < (int)length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].wret && e == cases[i].err && count == cases[i].count &&
           !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "w-sb-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "w-sb-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_jprefix_interactions(void)
{
    static const struct { const char *name; const char *input; const char *format; int stringlike; int nret; int wret; int nerr; int werr; int ncount; int wcount; unsigned char nexpected[12]; unsigned char wexpected[12]; unsigned nch; unsigned wch; } cases[] = {
        { "jf-basic", "1.5x", "%jf%n%c", 0, 2, 2, 0, 0, 3, 3, { 0x00, 0x00, 0xc0, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x00, 0x00, 0xc0, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "je-basic", "-2.5x", "%je%n%c", 0, 2, 2, 0, 0, 4, 4, { 0x00, 0x00, 0x20, 0xc0, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x00, 0x00, 0x20, 0xc0, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "jg-basic", "1.5x", "%jg%n%c", 0, 2, 2, 0, 0, 3, 3, { 0x00, 0x00, 0xc0, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x00, 0x00, 0xc0, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "jf-w3", "1.5x", "%3jf%n%c", 0, 2, 2, 0, 0, 3, 3, { 0x00, 0x00, 0xc0, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x00, 0x00, 0xc0, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "ljf-order", "1.5x", "%ljf%n%c", 0, 2, 2, 0, 0, 3, 3, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "jlf-order", "1.5x", "%jlf%n%c", 0, 2, 2, 0, 0, 3, 3, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xf8, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "jp-basic", "1x", "%jp%n%c", 0, 2, 2, 0, 0, 1, 1, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "jhex-control", "100000001x", "%jx%n%c", 0, 2, 2, 0, 0, 9, 9, { 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "jhd-order", "4294967297x", "%jhd%n%c", 0, 2, 2, 0, 0, 10, 10, { 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "hjd-order", "4294967297x", "%hjd%n%c", 0, 2, 2, 0, 0, 10, 10, { 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "jI32-order", "4294967297x", "%jI32d%n%c", 0, 2, 2, 0, 0, 10, 10, { 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "I32j-order", "4294967297x", "%I32jd%n%c", 0, 2, 2, 0, 0, 10, 10, { 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
        { "js-basic", "ab x", "%js%n%c", 1, 2, 2, 0, 0, 2, 2, { 0x61, 0x62, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x61, 0x00, 0x62, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x20, 0x20 },
        { "jS-basic", "ab x", "%jS%n%c", 1, 2, 2, 0, 0, 2, 2, { 0x61, 0x00, 0x62, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x61, 0x62, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x20, 0x20 },
        { "jc-basic", "ab", "%jc%n%c", 1, 2, 2, 0, 0, 1, 1, { 0x61, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x61, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x62, 0x62 },
        { "jC-basic", "ab", "%jC%n%c", 1, 2, 2, 0, 0, 1, 1, { 0x61, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x61, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x62, 0x62 },
        { "jset-basic", "abx", "%j[ab]%n%c", 1, 2, 2, 0, 0, 2, 2, { 0x61, 0x62, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x61, 0x00, 0x62, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x78, 0x78 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned char b[16]; double d; float f; void *p; } out;
        unsigned char hex[33];
        wchar_t winput[64], wformat[32], wch;
        int r, e, count, k;
        char ch;
        unsigned length = strlen(cases[i].input);

        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        if (cases[i].stringlike)
            r = psnscanf_s(cases[i].input, length, cases[i].format, &out, 8u, &count, &ch, 1u);
        else
            r = psnscanf_s(cases[i].input, length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].nret && e == cases[i].nerr && count == cases[i].ncount &&
           !memcmp(out.b, cases[i].nexpected, sizeof(cases[i].nexpected)),
           "n-jp-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].nch, "n-jp-%s ch=%02x\n", cases[i].name, (unsigned char)ch);

        for (k = 0; k < (int)length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        if (cases[i].stringlike)
            r = psnwscanf_s(winput, length, wformat, &out, 8u, &count, &wch, 1u);
        else
            r = psnwscanf_s(winput, length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].wret && e == cases[i].werr && count == cases[i].wcount &&
           !memcmp(out.b, cases[i].wexpected, sizeof(cases[i].wexpected)),
           "w-jp-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].wch, "w-jp-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_suppression_boundaries(void)
{
    static const struct { const char *name; const char *input; const char *format; int nret; int wret; int nerr; int werr; int ncount; int wcount; unsigned nch; unsigned wch; } cases[] = {
        { "d-basic", "123x", "%*d%n%c", 1, 1, 0, 0, 3, 3, 0x78, 0x78 },
        { "d-w2", "123x", "%*2d%n%c", 1, 1, 0, 0, 2, 2, 0x33, 0x33 },
        { "d-malformed", "x", "%*d%n%c", 0, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "d-empty", "", "%*d%n%c", -1, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "d-sign-end", "-", "%*d%n%c", -1, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "d-sign-w1-end", "-", "%*1d%n%c", 0, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "i-hex", "+0x1x", "%*i%n%c", 1, 1, 0, 0, 4, 4, 0x78, 0x78 },
        { "i-prefix-end", "+0x", "%*i%n%c", -1, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "x-prefix-end", "+0x", "%*x%n%c", -1, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "f-basic", "1.5x", "%*f%n%c", 1, 1, 0, 0, 3, 3, 0x78, 0x78 },
        { "f-w2", "1.5x", "%*2f%n%c", 1, 1, 0, 0, 2, 2, 0x35, 0x35 },
        { "f-malformed", "+x", "%*f%n%c", 0, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "f-exp-sign-end", "1e+", "%*f%n%c", 0, 0, 0, 0, 3, 3, 0x5a, 0x5a },
        { "p-basic", "1x", "%*p%n%c", 1, 1, 0, 0, 1, 1, 0x78, 0x78 },
        { "p-malformed", "x", "%*p%n%c", 0, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "c-basic", "ab", "%*c%n%c", 1, 1, 0, 0, 1, 1, 0x62, 0x62 },
        { "c-w2", "abc", "%*2c%n%c", 1, 1, 0, 0, 2, 2, 0x63, 0x63 },
        { "c-empty", "", "%*c%n%c", -1, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "s-basic", "ab x", "%*s%n%c", 1, 1, 0, 0, 2, 2, 0x20, 0x20 },
        { "s-w3", "abcd x", "%*3s%n%c", 1, 1, 0, 0, 3, 3, 0x64, 0x64 },
        { "s-space-end", "   ", "%*s%n%c", -1, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "set-basic", "abx", "%*[ab]%n%c", 1, 1, 0, 0, 2, 2, 0x78, 0x78 },
        { "set-w1", "abx", "%*1[ab]%n%c", 1, 1, 0, 0, 1, 1, 0x62, 0x62 },
        { "set-miss", "x", "%*[ab]%n%c", 0, 0, 0, 0, -7, -7, 0x5a, 0x5a },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        wchar_t winput[64], wformat[32], wch;
        int r, e, count, k;
        char ch;
        unsigned length = strlen(cases[i].input);

        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, length, cases[i].format, &count, &ch, 1u);
        e = errno;
        ok(r == cases[i].nret && e == cases[i].nerr && count == cases[i].ncount,
           "n-sup-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok((unsigned char)ch == cases[i].nch, "n-sup-%s ch=%02x\n", cases[i].name, (unsigned char)ch);

        for (k = 0; k < (int)length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, length, wformat, &count, &wch, 1u);
        e = errno;
        ok(r == cases[i].wret && e == cases[i].werr && count == cases[i].wcount,
           "w-sup-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok((unsigned)wch == cases[i].wch, "w-sup-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_format_end_edges(void)
{
    static const struct { const char *name; const char *input; const char *format; int nret; int wret; int nerr; int werr; int ncount; int wcount; unsigned char nexpected[12]; unsigned char wexpected[12]; } cases[] = {
        { "bare-end", "", "%", -1, 0, 0, 0, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "bare-percent", "%", "%", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "bare-x", "x", "%", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "bareh-end", "", "%h", -1, 0, 0, 0, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "bareh-percent", "%", "%h", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "bareh-x", "x", "%h", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barewidth-x", "x", "%5", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barewidthzero-x", "x", "%0", 0, 0, 0, 0, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barestar-x", "x", "%*", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barestarwidth-x", "x", "%*5", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barej-x", "x", "%j", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "bareI32-x", "x", "%I32", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barespace-space", " ", "% ", -1, 0, 0, 0, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barespace-x", "x", "% ", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "bareq-q", "q", "%q", 0, 0, 0, 0, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "bareq-x", "x", "%q", 0, 0, 22, 22, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailbare-end", "7", "%d%n%", 1, 1, 0, 0, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailbare-percent", "7%", "%d%n%", 1, 1, 22, 22, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailbare-x", "7x", "%d%n%", 1, 1, 22, 22, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailh-end", "7", "%d%n%h", 1, 1, 0, 0, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailh-x", "7x", "%d%n%h", 1, 1, 22, 22, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailwidth-x", "7x", "%d%n%5", 1, 1, 22, 22, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailstar-x", "7x", "%d%n%*", 1, 1, 22, 22, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailspaceend-end", "7", "%d%n ", 1, 1, 0, 0, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailspaceend-space", "7 ", "%d%n ", 1, 1, 0, 0, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailspaceend-x", "7x", "%d%n ", 1, 1, 0, 0, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailq-q", "7q", "%d%n%q", 1, 1, 0, 0, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailq-x", "7x", "%d%n%q", 1, 1, 22, 22, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barewidthzero-end", "", "%0", -1, 0, 0, 0, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barewidthzero-percent", "%", "%0", 0, 0, 0, 0, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barewidthzero-q", "q", "%0q", 0, 0, 0, 0, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barewidthzero-xq", "x", "%0q", 0, 0, 0, 0, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "barewidthzero-pctfmt", "%", "%0%", 0, 0, 0, 0, -7, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailwidthzero-x", "7x", "%d%n%0", 1, 1, 0, 0, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "trailwidthzero-q", "7q", "%d%n%0q", 1, 1, 0, 0, 1, 1, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, { 0x07, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned char b[16]; int x; } out;
        unsigned char hex[33];
        wchar_t winput[64], wformat[32];
        int r, e, count, k;
        char ch;
        unsigned length = strlen(cases[i].input);

        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].nret && e == cases[i].nerr && count == cases[i].ncount &&
           !memcmp(out.b, cases[i].nexpected, sizeof(cases[i].nexpected)),
           "n-fe-%s ret=%d errno=%d count=%d out=%s\n", cases[i].name, r, e, count, hex);

        for (k = 0; k < (int)length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnwscanf_s(winput, length, wformat, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].wret && e == cases[i].werr && count == cases[i].wcount &&
           !memcmp(out.b, cases[i].wexpected, sizeof(cases[i].wexpected)),
           "w-fe-%s ret=%d errno=%d count=%d out=%s\n", cases[i].name, r, e, count, hex);
    }
}

static void
test_zero_width_control_edges(void)
{
    static const struct { const char *name; const char *input; const char *format; int nret; int wret; int nerr; int werr; int ncount; int wcount; unsigned nch; unsigned wch; } cases[] = {
        { "q-match", "7qx", "%d%n%0q%c", 1, 1, 0, 0, 1, 1, 0x5a, 0x5a },
        { "q-miss", "7xx", "%d%n%0q%c", 1, 1, 0, 0, 1, 1, 0x5a, 0x5a },
        { "pct-match", "7%x", "%d%n%0%c", 1, 1, 0, 0, 1, 1, 0x5a, 0x5a },
        { "d-control", "71x", "%d%n%0d%c", 1, 1, 0, 0, 2, 2, 0x5a, 0x5a },
        { "empty-d", "", "%0d", -1, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "empty-q", "", "%0q", -1, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "empty-pct", "", "%0%", -1, 0, 0, 0, -7, -7, 0x5a, 0x5a },
        { "space-d", " ", "%0d", -1, 0, 0, 0, -7, -7, 0x5a, 0x5a },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned char b[16]; int x; } out;
        wchar_t winput[64], wformat[32], wch;
        int r, e, count, k;
        char ch;
        unsigned length = strlen(cases[i].input);
        memset(out.b, 'Z', sizeof(out.b)); count = -7; ch = 'Z'; errno = 0;
        r = psnscanf_s(cases[i].input, length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        ok(r == cases[i].nret && e == cases[i].nerr && count == cases[i].ncount,
           "n-zc-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok((unsigned char)ch == cases[i].nch, "n-zc-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; k < (int)length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b)); count = -7; wch = L'Z'; errno = 0;
        r = psnwscanf_s(winput, length, wformat, &out, &count, &wch, 1u);
        e = errno;
        ok(r == cases[i].wret && e == cases[i].werr && count == cases[i].wcount,
           "w-zc-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok((unsigned)wch == cases[i].wch, "w-zc-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_width_conversion_classes(void)
{
    enum { ZW_COUNT, ZW_COUNT_AFTER, ZW_CHAR, ZW_STRING, ZW_LITERAL };
    static const struct { const char *name; const char *input; const char *format; int kind; int nret; int wret; int nerr; int werr; int ncount; int wcount; int nx; int wx; unsigned nch; unsigned wch; unsigned nd0; unsigned wd0; unsigned nd1; unsigned wd1; } cases[] = {
        { "n-empty", "", "%0n", ZW_COUNT, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "n-x", "x", "%0n%c", ZW_COUNT, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "n-space", " ", "%0n%c", ZW_COUNT, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "n-afterdigit", "7x", "%d%0n%c", ZW_COUNT_AFTER, 1, 1, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "c-empty", "", "%0c", ZW_CHAR, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "c-space", " ", "%0c%c", ZW_CHAR, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "c-x", "x", "%0c%c", ZW_CHAR, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "s-empty", "", "%0s", ZW_STRING, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "s-space", " ", "%0s%c", ZW_STRING, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "s-x", "x", "%0s%c", ZW_STRING, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "set-empty", "", "%0[a]", ZW_STRING, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "set-space", " ", "%0[a]%c", ZW_STRING, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "set-a", "a", "%0[a]%c", ZW_STRING, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "setinv-space", " ", "%0[^a]%c", ZW_STRING, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "pct-empty", "", "%0%", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "pct-space", " ", "%0%%c", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "pct-match", "%x", "%0%%c", ZW_LITERAL, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "q-empty", "", "%0q", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "q-space", " ", "%0q%c", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "q-leadmatch", " qx", "%0q%c", ZW_LITERAL, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "incomplete-empty", "", "%0", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "incomplete-space", " ", "%0", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "C-empty", "", "%0C", ZW_CHAR, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "C-space", " ", "%0C%c", ZW_CHAR, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "C-x", "x", "%0C%c", ZW_CHAR, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "S-empty", "", "%0S", ZW_STRING, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "S-space", " ", "%0S%c", ZW_STRING, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "S-x", "x", "%0S%c", ZW_STRING, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "hc-space", " ", "%0hc%c", ZW_CHAR, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "lc-x", "x", "%0lc%c", ZW_CHAR, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "hs-space", " ", "%0hs%c", ZW_STRING, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "ls-x", "x", "%0ls%c", ZW_STRING, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "hset-space", " ", "%0h[a]%c", ZW_STRING, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "lset-a", "a", "%0l[a]%c", ZW_STRING, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sd-empty", "", "%*0d", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sd-space", " ", "%*0d%c", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sd-x", "x", "%*0d%c", ZW_LITERAL, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sc-empty", "", "%*0c", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sc-space", " ", "%*0c%c", ZW_LITERAL, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sc-x", "x", "%*0c%c", ZW_LITERAL, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "ss-empty", "", "%*0s", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "ss-space", " ", "%*0s%c", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sset-empty", "", "%*0[a]", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sset-space", " ", "%*0[a]%c", ZW_LITERAL, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sq-space", " ", "%*0q%c", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "spct-space", " ", "%*0%%c", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sn-empty", "", "%*0n", ZW_LITERAL, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "sn-x", "x", "%*0n%c", ZW_LITERAL, 0, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "n1-empty", "", "%1n", ZW_COUNT, 0, 0, 0, 0, 0, 0, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "n1-x", "x", "%1n%c", ZW_COUNT, 1, 1, 0, 0, 0, 0, 7, 7, 0x78, 0x78, 0x5a, 0x5a, 0x5a, 0x5a },
        { "n5-x", "x", "%5n%c", ZW_COUNT, 1, 1, 0, 0, 0, 0, 7, 7, 0x78, 0x78, 0x5a, 0x5a, 0x5a, 0x5a },
        { "n1-afterdigit", "7x", "%d%1n%c", ZW_COUNT_AFTER, 2, 2, 0, 0, 1, 1, 7, 7, 0x78, 0x78, 0x5a, 0x5a, 0x5a, 0x5a },
        { "pct1-empty", "", "%1%", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "pct1-match", "%x", "%1%%c", ZW_LITERAL, 1, 1, 0, 0, -7, -7, 7, 7, 0x78, 0x78, 0x5a, 0x5a, 0x5a, 0x5a },
        { "pct5-match", "%x", "%5%%c", ZW_LITERAL, 1, 1, 0, 0, -7, -7, 7, 7, 0x78, 0x78, 0x5a, 0x5a, 0x5a, 0x5a },
        { "pct1-miss", "x", "%1%%c", ZW_LITERAL, 0, 0, 22, 22, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "pct1-space", " ", "%1%%c", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "q1-empty", "", "%1q", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "q1-match", "qx", "%1q%c", ZW_LITERAL, 1, 1, 0, 0, -7, -7, 7, 7, 0x78, 0x78, 0x5a, 0x5a, 0x5a, 0x5a },
        { "q5-match", "qx", "%5q%c", ZW_LITERAL, 1, 1, 0, 0, -7, -7, 7, 7, 0x78, 0x78, 0x5a, 0x5a, 0x5a, 0x5a },
        { "q1-miss", "x", "%1q%c", ZW_LITERAL, 0, 0, 22, 22, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "q1-space-match", " qx", "%1q%c", ZW_LITERAL, 1, 1, 0, 0, -7, -7, 7, 7, 0x78, 0x78, 0x5a, 0x5a, 0x5a, 0x5a },
        { "inc1-empty", "", "%1", ZW_LITERAL, -1, 0, 0, 0, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "inc1-x", "x", "%1", ZW_LITERAL, 0, 0, 22, 22, -7, -7, 7, 7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        wchar_t winput[64], wformat[64], wd[16], wch;
        unsigned int length = strlen(cases[i].input);
        int r, e, count, x, k;
        char d[16], ch;
        memset(d, 'Z', sizeof(d)); count = -7; x = 7; ch = 'Z'; errno = 0;
        if (cases[i].kind == ZW_COUNT)
            r = psnscanf_s(cases[i].input, length, cases[i].format, &count, &ch, 1u);
        else if (cases[i].kind == ZW_COUNT_AFTER)
            r = psnscanf_s(cases[i].input, length, cases[i].format, &x, &count, &ch, 1u);
        else if (cases[i].kind == ZW_CHAR)
            r = psnscanf_s(cases[i].input, length, cases[i].format, d, 1u, &ch, 1u);
        else if (cases[i].kind == ZW_STRING)
            r = psnscanf_s(cases[i].input, length, cases[i].format, d, 8u, &ch, 1u);
        else
            r = psnscanf_s(cases[i].input, length, cases[i].format, &ch, 1u);
        e = errno;
        ok(r == cases[i].nret && e == cases[i].nerr && count == cases[i].ncount && x == cases[i].nx,
           "n-zw-%s ret=%d errno=%d count=%d x=%08x\n", cases[i].name, r, e, count, x);
        ok((unsigned char)ch == cases[i].nch && (unsigned char)d[0] == cases[i].nd0 && (unsigned char)d[1] == cases[i].nd1,
           "n-zw-%s outputs ch=%02x d=%02x,%02x\n", cases[i].name, (unsigned char)ch, (unsigned char)d[0], (unsigned char)d[1]);
        for (k = 0; k < length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        for (k = 0; k < 16; k++) wd[k] = L'Z';
        count = -7; x = 7; wch = L'Z'; errno = 0;
        if (cases[i].kind == ZW_COUNT)
            r = psnwscanf_s(winput, length, wformat, &count, &wch, 1u);
        else if (cases[i].kind == ZW_COUNT_AFTER)
            r = psnwscanf_s(winput, length, wformat, &x, &count, &wch, 1u);
        else if (cases[i].kind == ZW_CHAR)
            r = psnwscanf_s(winput, length, wformat, wd, 1u, &wch, 1u);
        else if (cases[i].kind == ZW_STRING)
            r = psnwscanf_s(winput, length, wformat, wd, 8u, &wch, 1u);
        else
            r = psnwscanf_s(winput, length, wformat, &wch, 1u);
        e = errno;
        ok(r == cases[i].wret && e == cases[i].werr && count == cases[i].wcount && x == cases[i].wx,
           "w-zw-%s ret=%d errno=%d count=%d x=%08x\n", cases[i].name, r, e, count, x);
        ok((unsigned)wch == cases[i].wch && (unsigned)wd[0] == cases[i].wd0 && (unsigned)wd[1] == cases[i].wd1,
           "w-zw-%s outputs ch=%04x d=%04x,%04x\n", cases[i].name, (unsigned)wch, (unsigned)wd[0], (unsigned)wd[1]);
    }
}

static void
test_scanset_width_boundary_edges(void)
{
    static const struct { const char *name; const char *input; unsigned int length; const char *format; int nret; int nerr; int ncount; unsigned nch; unsigned nd[4]; int wret; int werr; int wcount; unsigned wch; unsigned wd[4]; } cases[] = {
        { "p-nul-short", "a\0x", 2, "%[ab]%n%c", 2, 0, 1, 0x0, {0x61,0x0,0x5a,0x5a}, 2, 0, 1, 0x0, {0x61,0x0,0x5a,0x5a} },
        { "p-nul-full", "a\0x", 3, "%[ab]%n%c", 2, 0, 1, 0x0, {0x61,0x0,0x5a,0x5a}, 2, 0, 1, 0x0, {0x61,0x0,0x5a,0x5a} },
        { "p-width1-nul", "abx", 3, "%1[ab]%n%c", 2, 0, 1, 0x62, {0x61,0x0,0x5a,0x5a}, 2, 0, 1, 0x62, {0x61,0x0,0x5a,0x5a} },
        { "p-width2-exact", "abx", 2, "%2[ab]%n%c", 1, 0, 2, 0x5a, {0x61,0x62,0x0,0x5a}, 1, 0, 2, 0x5a, {0x61,0x62,0x0,0x5a} },
        { "p-width2-next", "abx", 3, "%2[ab]%n%c", 2, 0, 2, 0x78, {0x61,0x62,0x0,0x5a}, 2, 0, 2, 0x78, {0x61,0x62,0x0,0x5a} },
        { "p-width3-short", "abx", 2, "%3[ab]%n%c", 1, 0, 2, 0x5a, {0x61,0x62,0x0,0x5a}, 1, 0, 2, 0x5a, {0x61,0x62,0x0,0x5a} },
        { "p-space-nomatch", " x", 2, "%[ab]%n%c", 0, 0, -7, 0x5a, {0x5a,0x5a,0x5a,0x5a}, 0, 0, -7, 0x5a, {0x5a,0x5a,0x5a,0x5a} },
        { "p-space-member", " abx", 4, "%[ ab]%n%c", 2, 0, 3, 0x78, {0x20,0x61,0x62,0x0}, 2, 0, 3, 0x78, {0x20,0x61,0x62,0x0} },
        { "i-nul-short", "a\0x", 2, "%[^x]%n%c", 1, 0, 2, 0x5a, {0x61,0x0,0x0,0x5a}, 1, 0, 2, 0x5a, {0x61,0x0,0x0,0x5a} },
        { "i-nul-full", "a\0x", 3, "%[^x]%n%c", 2, 0, 2, 0x78, {0x61,0x0,0x0,0x5a}, 2, 0, 2, 0x78, {0x61,0x0,0x0,0x5a} },
        { "i-width1", "a\0x", 3, "%1[^x]%n%c", 2, 0, 1, 0x0, {0x61,0x0,0x5a,0x5a}, 2, 0, 1, 0x0, {0x61,0x0,0x5a,0x5a} },
        { "i-width2-exact", "a\0x", 2, "%2[^x]%n%c", 1, 0, 2, 0x5a, {0x61,0x0,0x0,0x5a}, 1, 0, 2, 0x5a, {0x61,0x0,0x0,0x5a} },
        { "i-width2-next", "a\0x", 3, "%2[^x]%n%c", 2, 0, 2, 0x78, {0x61,0x0,0x0,0x5a}, 2, 0, 2, 0x78, {0x61,0x0,0x0,0x5a} },
        { "i-width3-full", "a\0x", 3, "%3[^x]%n%c", 2, 0, 2, 0x78, {0x61,0x0,0x0,0x5a}, 2, 0, 2, 0x78, {0x61,0x0,0x0,0x5a} },
        { "p-empty", "", 0, "%1[ab]%n%c", -1, 0, -7, 0x5a, {0x5a,0x5a,0x5a,0x5a}, 0, 0, -7, 0x5a, {0x5a,0x5a,0x5a,0x5a} },
        { "i-empty", "", 0, "%1[^x]%n%c", -1, 0, -7, 0x5a, {0x5a,0x5a,0x5a,0x5a}, 0, 0, -7, 0x5a, {0x5a,0x5a,0x5a,0x5a} },
        { "p-width1-exact", "ax", 1, "%1[ab]%n%c", 1, 0, 1, 0x5a, {0x61,0x0,0x5a,0x5a}, 1, 0, 1, 0x5a, {0x61,0x0,0x5a,0x5a} },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        wchar_t winput[64], wformat[64], wd[16], wch;
        int r, e, count, k;
        char d[16], ch;
        memset(d, 'Z', sizeof(d)); count = -7; ch = 'Z'; errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, d, 8u, &count, &ch, 1u);
        e = errno;
        ok(r == cases[i].nret && e == cases[i].nerr && count == cases[i].ncount,
           "n-ssb-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok((unsigned char)ch == cases[i].nch && (unsigned char)d[0] == cases[i].nd[0] &&
           (unsigned char)d[1] == cases[i].nd[1] && (unsigned char)d[2] == cases[i].nd[2] &&
           (unsigned char)d[3] == cases[i].nd[3],
           "n-ssb-%s outputs ch=%02x d=%02x,%02x,%02x,%02x\n", cases[i].name, (unsigned char)ch,
           (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3]);
        for (k = 0; k < (int)cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        for (k = 0; k < 16; k++) wd[k] = L'Z';
        count = -7; wch = L'Z'; errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, wd, 8u, &count, &wch, 1u);
        e = errno;
        ok(r == cases[i].wret && e == cases[i].werr && count == cases[i].wcount,
           "w-ssb-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok((unsigned)wch == cases[i].wch && (unsigned)wd[0] == cases[i].wd[0] &&
           (unsigned)wd[1] == cases[i].wd[1] && (unsigned)wd[2] == cases[i].wd[2] &&
           (unsigned)wd[3] == cases[i].wd[3],
           "w-ssb-%s outputs ch=%04x d=%04x,%04x,%04x,%04x\n", cases[i].name, (unsigned)wch,
           (unsigned)wd[0], (unsigned)wd[1], (unsigned)wd[2], (unsigned)wd[3]);
    }
}
static void
test_char_string_nul_boundary_edges(void)
{
    enum { K_CHAR, K_STR };
    static const struct { const char *name; const char *input; unsigned int length; const char *format; int kind; int nret; int nerr; int ncount; unsigned nch; unsigned nd[4]; int wret; int werr; int wcount; unsigned wch; unsigned wd[4]; } cases[] = {
        { "c-exact", "a", 1, "%c%n%c", K_CHAR, 1, 0, 1, 0x5a, {0x61,0x5a,0x5a,0x5a}, 1, 0, 1, 0x5a, {0x61,0x5a,0x5a,0x5a} },
        { "c-width-short", "a", 1, "%2c%n%c", K_CHAR, 1, 0, 1, 0x5a, {0x61,0x5a,0x5a,0x5a}, 1, 0, 1, 0x5a, {0x61,0x5a,0x5a,0x5a} },
        { "c-width-exact", "ab", 2, "%2c%n%c", K_CHAR, 1, 0, 2, 0x5a, {0x61,0x62,0x5a,0x5a}, 1, 0, 2, 0x5a, {0x61,0x62,0x5a,0x5a} },
        { "c-width-long-short", "ab", 2, "%3c%n%c", K_CHAR, 1, 0, 2, 0x5a, {0x61,0x62,0x5a,0x5a}, 1, 0, 2, 0x5a, {0x61,0x62,0x5a,0x5a} },
        { "c-nul-first", "\0x", 2, "%c%n%c", K_CHAR, 2, 0, 1, 0x78, {0x0,0x5a,0x5a,0x5a}, 2, 0, 1, 0x78, {0x0,0x5a,0x5a,0x5a} },
        { "c-width-nul-exact", "a\0x", 2, "%2c%n%c", K_CHAR, 1, 0, 2, 0x5a, {0x61,0x0,0x5a,0x5a}, 1, 0, 2, 0x5a, {0x61,0x0,0x5a,0x5a} },
        { "c-width-nul-next", "a\0x", 3, "%2c%n%c", K_CHAR, 2, 0, 2, 0x78, {0x61,0x0,0x5a,0x5a}, 2, 0, 2, 0x78, {0x61,0x0,0x5a,0x5a} },
        { "c-width3-nul-exact", "a\0x", 3, "%3c%n%c", K_CHAR, 1, 0, 3, 0x5a, {0x61,0x0,0x78,0x5a}, 1, 0, 3, 0x5a, {0x61,0x0,0x78,0x5a} },
        { "s-nul-short", "a\0x", 2, "%s%n%c", K_STR, 1, 0, 2, 0x5a, {0x61,0x0,0x0,0x5a}, 1, 0, 2, 0x5a, {0x61,0x0,0x0,0x5a} },
        { "s-nul-full", "a\0x", 3, "%s%n%c", K_STR, 1, 0, 3, 0x5a, {0x61,0x0,0x78,0x0}, 1, 0, 3, 0x5a, {0x61,0x0,0x78,0x0} },
        { "s-width-nul-short", "a\0x", 2, "%2s%n%c", K_STR, 1, 0, 2, 0x5a, {0x61,0x0,0x0,0x5a}, 1, 0, 2, 0x5a, {0x61,0x0,0x0,0x5a} },
        { "s-width-nul-next", "a\0x", 3, "%2s%n%c", K_STR, 2, 0, 2, 0x78, {0x61,0x0,0x0,0x5a}, 2, 0, 2, 0x78, {0x61,0x0,0x0,0x5a} },
        { "s-width3-nul-full", "a\0x", 3, "%3s%n%c", K_STR, 1, 0, 3, 0x5a, {0x61,0x0,0x78,0x0}, 1, 0, 3, 0x5a, {0x61,0x0,0x78,0x0} },
        { "s-nul-first", "\0x", 2, "%s%n%c", K_STR, 1, 0, 2, 0x5a, {0x0,0x78,0x0,0x5a}, 1, 0, 2, 0x5a, {0x0,0x78,0x0,0x5a} },
        { "s-width3-exact", "abcx", 3, "%3s%n%c", K_STR, 1, 0, 3, 0x5a, {0x61,0x62,0x63,0x0}, 1, 0, 3, 0x5a, {0x61,0x62,0x63,0x0} },
        { "s-width3-next", "abcx", 4, "%3s%n%c", K_STR, 2, 0, 3, 0x78, {0x61,0x62,0x63,0x0}, 2, 0, 3, 0x78, {0x61,0x62,0x63,0x0} },
        { "s-lead-width3-exact", " ab", 3, "%3s%n%c", K_STR, 1, 0, 3, 0x5a, {0x61,0x62,0x0,0x5a}, 1, 0, 3, 0x5a, {0x61,0x62,0x0,0x5a} },
        { "s-lead-width3-next", " abxy", 5, "%3s%n%c", K_STR, 2, 0, 4, 0x79, {0x61,0x62,0x78,0x0}, 2, 0, 4, 0x79, {0x61,0x62,0x78,0x0} },
        { "c-lead-space-width2", " ab", 3, "%2c%n%c", K_CHAR, 2, 0, 2, 0x62, {0x20,0x61,0x5a,0x5a}, 2, 0, 2, 0x62, {0x20,0x61,0x5a,0x5a} },
        { "c-lead-space-width1", " ab", 3, "%1c%n%c", K_CHAR, 2, 0, 1, 0x61, {0x20,0x5a,0x5a,0x5a}, 2, 0, 1, 0x61, {0x20,0x5a,0x5a,0x5a} },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        wchar_t winput[64], wformat[64], wd[16], wch;
        int r, e, count, k;
        char d[16], ch;
        memset(d, 'Z', sizeof(d)); count = -7; ch = 'Z'; errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, d, 8u, &count, &ch, 1u);
        e = errno;
        ok(r == cases[i].nret && e == cases[i].nerr && count == cases[i].ncount,
           "n-csn-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok((unsigned char)ch == cases[i].nch && (unsigned char)d[0] == cases[i].nd[0] &&
           (unsigned char)d[1] == cases[i].nd[1] && (unsigned char)d[2] == cases[i].nd[2] &&
           (unsigned char)d[3] == cases[i].nd[3],
           "n-csn-%s outputs ch=%02x d=%02x,%02x,%02x,%02x\n", cases[i].name, (unsigned char)ch,
           (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3]);
        for (k = 0; k < (int)cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        for (k = 0; k < 16; k++) wd[k] = L'Z';
        count = -7; wch = L'Z'; errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, wd, 8u, &count, &wch, 1u);
        e = errno;
        ok(r == cases[i].wret && e == cases[i].werr && count == cases[i].wcount,
           "w-csn-%s ret=%d errno=%d count=%d\n", cases[i].name, r, e, count);
        ok((unsigned)wch == cases[i].wch && (unsigned)wd[0] == cases[i].wd[0] &&
           (unsigned)wd[1] == cases[i].wd[1] && (unsigned)wd[2] == cases[i].wd[2] &&
           (unsigned)wd[3] == cases[i].wd[3],
           "w-csn-%s outputs ch=%04x d=%04x,%04x,%04x,%04x\n", cases[i].name, (unsigned)wch,
           (unsigned)wd[0], (unsigned)wd[1], (unsigned)wd[2], (unsigned)wd[3]);
    }
}
static void
test_mixed_count_position_edges(void)
{
    enum { K_PREN, K_INT, K_INT_END, K_FIRSTC, K_STR, K_SUPP, K_COUNTCH };
    static const struct { const char *name; const char *input; const char *format; int kind; int nret; int nerr; int nx; int ncount; unsigned nch; unsigned nd0; unsigned nd1; int wret; int werr; int wx; int wcount; unsigned wch; unsigned wd0; unsigned wd1; } cases[] = {
        { "pre-n1", "123x", "%1n%d%c", K_PREN, 2, 0, 123, 0, 0x78, 0x5a, 0x5a, 2, 0, 123, 0, 0x78, 0x5a, 0x5a },
        { "pre-n5", "123x", "%5n%d%c", K_PREN, 2, 0, 123, 0, 0x78, 0x5a, 0x5a, 2, 0, 123, 0, 0x78, 0x5a, 0x5a },
        { "post-d-w1", "123x", "%1d%5n%c", K_INT, 2, 0, 1, 1, 0x32, 0x5a, 0x5a, 2, 0, 1, 1, 0x32, 0x5a, 0x5a },
        { "post-d-w3", "123x", "%3d%1n%c", K_INT, 2, 0, 123, 3, 0x78, 0x5a, 0x5a, 2, 0, 123, 3, 0x78, 0x5a, 0x5a },
        { "post-d-exact", "123", "%3d%1n%c", K_INT, 1, 0, 123, 3, 0x5a, 0x5a, 0x5a, 1, 0, 123, 3, 0x5a, 0x5a, 0x5a },
        { "post-d-endfmt", "123", "%3d%1n", K_INT_END, 1, 0, 123, 3, 0x5a, 0x5a, 0x5a, 1, 0, 123, 3, 0x5a, 0x5a, 0x5a },
        { "post-c", "abx", "%c%5n%c", K_FIRSTC, 2, 0, 7, 1, 0x62, 0x61, 0x5a, 2, 0, 7, 1, 0x62, 0x61, 0x5a },
        { "post-s", "ab x", "%s%1n%c", K_STR, 2, 0, 7, 2, 0x20, 0x61, 0x62, 2, 0, 7, 2, 0x20, 0x61, 0x62 },
        { "post-sw", "abx", "%1s%5n%c", K_STR, 2, 0, 7, 1, 0x62, 0x61, 0x0, 2, 0, 7, 1, 0x62, 0x61, 0x0 },
        { "supp-d", "123x", "%*3d%5n%c", K_SUPP, 1, 0, 7, 3, 0x78, 0x5a, 0x5a, 1, 0, 7, 3, 0x78, 0x5a, 0x5a },
        { "supp-c", "abx", "%*2c%1n%c", K_SUPP, 1, 0, 7, 2, 0x78, 0x5a, 0x5a, 1, 0, 7, 2, 0x78, 0x5a, 0x5a },
        { "supp-s", "abx", "%*1s%5n%c", K_SUPP, 1, 0, 7, 1, 0x62, 0x5a, 0x5a, 1, 0, 7, 1, 0x62, 0x5a, 0x5a },
        { "empty-countc", "", "%1n%c", K_COUNTCH, 0, 0, 7, 0, 0x5a, 0x5a, 0x5a, 0, 0, 7, 0, 0x5a, 0x5a, 0x5a },
        { "space-countc", " ", "%1n%c", K_COUNTCH, 1, 0, 7, 0, 0x20, 0x5a, 0x5a, 1, 0, 7, 0, 0x20, 0x5a, 0x5a },
        { "lead-int", " 7x", "%d%1n%c", K_INT, 2, 0, 7, 2, 0x78, 0x5a, 0x5a, 2, 0, 7, 2, 0x78, 0x5a, 0x5a },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        wchar_t winput[64], wformat[64], wd[16], wch;
        unsigned int length = strlen(cases[i].input);
        int r, e, x, count, k;
        char d[16], ch;
        memset(d, 'Z', sizeof(d)); x = 7; count = -7; ch = 'Z'; errno = 0;
        if (cases[i].kind == K_PREN)
            r = psnscanf_s(cases[i].input, length, cases[i].format, &count, &x, &ch, 1u);
        else if (cases[i].kind == K_INT)
            r = psnscanf_s(cases[i].input, length, cases[i].format, &x, &count, &ch, 1u);
        else if (cases[i].kind == K_INT_END)
            r = psnscanf_s(cases[i].input, length, cases[i].format, &x, &count);
        else if (cases[i].kind == K_FIRSTC)
            r = psnscanf_s(cases[i].input, length, cases[i].format, d, 1u, &count, &ch, 1u);
        else if (cases[i].kind == K_STR)
            r = psnscanf_s(cases[i].input, length, cases[i].format, d, 8u, &count, &ch, 1u);
        else
            r = psnscanf_s(cases[i].input, length, cases[i].format, &count, &ch, 1u);
        e = errno;
        ok(r == cases[i].nret && e == cases[i].nerr && x == cases[i].nx && count == cases[i].ncount,
           "n-mcp-%s ret=%d errno=%d x=%08x count=%d\n", cases[i].name, r, e, x, count);
        ok((unsigned char)ch == cases[i].nch && (unsigned char)d[0] == cases[i].nd0 && (unsigned char)d[1] == cases[i].nd1,
           "n-mcp-%s outputs ch=%02x d=%02x,%02x\n", cases[i].name, (unsigned char)ch, (unsigned char)d[0], (unsigned char)d[1]);
        for (k = 0; k < (int)length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        for (k = 0; k < 16; k++) wd[k] = L'Z';
        x = 7; count = -7; wch = L'Z'; errno = 0;
        if (cases[i].kind == K_PREN)
            r = psnwscanf_s(winput, length, wformat, &count, &x, &wch, 1u);
        else if (cases[i].kind == K_INT)
            r = psnwscanf_s(winput, length, wformat, &x, &count, &wch, 1u);
        else if (cases[i].kind == K_INT_END)
            r = psnwscanf_s(winput, length, wformat, &x, &count);
        else if (cases[i].kind == K_FIRSTC)
            r = psnwscanf_s(winput, length, wformat, wd, 1u, &count, &wch, 1u);
        else if (cases[i].kind == K_STR)
            r = psnwscanf_s(winput, length, wformat, wd, 8u, &count, &wch, 1u);
        else
            r = psnwscanf_s(winput, length, wformat, &count, &wch, 1u);
        e = errno;
        ok(r == cases[i].wret && e == cases[i].werr && x == cases[i].wx && count == cases[i].wcount,
           "w-mcp-%s ret=%d errno=%d x=%08x count=%d\n", cases[i].name, r, e, x, count);
        ok((unsigned)wch == cases[i].wch && (unsigned)wd[0] == cases[i].wd0 && (unsigned)wd[1] == cases[i].wd1,
           "w-mcp-%s outputs ch=%04x d=%04x,%04x\n", cases[i].name, (unsigned)wch, (unsigned)wd[0], (unsigned)wd[1]);
    }
}
static void
test_length_secure_boundary_edges(void)
{
    enum { K_INT, K_STR, K_SET };
    static const struct { const char *name; const char *input; unsigned int length; const char *format; int kind; int nret; int nerr; int nx; int ncount; unsigned nch; unsigned nd[4]; int wret; int werr; int wx; int wcount; unsigned wch; unsigned wd[4]; } cases[] = {
        { "int-digit-len1", "123x", 1, "%d%n%c", K_INT, 1, 0, 1, 1, 0x5a, {0x5a,0x5a,0x5a,0x5a}, 1, 0, 1, 1, 0x5a, {0x5a,0x5a,0x5a,0x5a} },
        { "int-digit-len2", "123x", 2, "%d%n%c", K_INT, 1, 0, 12, 2, 0x5a, {0x5a,0x5a,0x5a,0x5a}, 1, 0, 12, 2, 0x5a, {0x5a,0x5a,0x5a,0x5a} },
        { "int-digit-exact", "123x", 3, "%d%n%c", K_INT, 1, 0, 123, 3, 0x5a, {0x5a,0x5a,0x5a,0x5a}, 1, 0, 123, 3, 0x5a, {0x5a,0x5a,0x5a,0x5a} },
        { "int-digit-next", "123x", 4, "%d%n%c", K_INT, 2, 0, 123, 3, 0x78, {0x5a,0x5a,0x5a,0x5a}, 2, 0, 123, 3, 0x78, {0x5a,0x5a,0x5a,0x5a} },
        { "int-lead-exact", " 123x", 4, "%d%n%c", K_INT, 1, 0, 123, 4, 0x5a, {0x5a,0x5a,0x5a,0x5a}, 1, 0, 123, 4, 0x5a, {0x5a,0x5a,0x5a,0x5a} },
        { "int-lead-next", " 123x", 5, "%d%n%c", K_INT, 2, 0, 123, 4, 0x78, {0x5a,0x5a,0x5a,0x5a}, 2, 0, 123, 4, 0x78, {0x5a,0x5a,0x5a,0x5a} },
        { "str-token-len2", "abc x", 2, "%s%n%c", K_STR, 1, 0, 7, 2, 0x5a, {0x61,0x62,0x0,0x5a}, 1, 0, 7, 2, 0x5a, {0x61,0x62,0x0,0x5a} },
        { "str-token-exact", "abc x", 3, "%s%n%c", K_STR, 1, 0, 7, 3, 0x5a, {0x61,0x62,0x63,0x0}, 1, 0, 7, 3, 0x5a, {0x61,0x62,0x63,0x0} },
        { "str-token-delim", "abc x", 4, "%s%n%c", K_STR, 2, 0, 7, 3, 0x20, {0x61,0x62,0x63,0x0}, 2, 0, 7, 3, 0x20, {0x61,0x62,0x63,0x0} },
        { "str-lead-exact", " abc x", 4, "%s%n%c", K_STR, 1, 0, 7, 4, 0x5a, {0x61,0x62,0x63,0x0}, 1, 0, 7, 4, 0x5a, {0x61,0x62,0x63,0x0} },
        { "str-lead-delim", " abc x", 5, "%s%n%c", K_STR, 2, 0, 7, 4, 0x20, {0x61,0x62,0x63,0x0}, 2, 0, 7, 4, 0x20, {0x61,0x62,0x63,0x0} },
        { "str-width-exact", "ab x", 2, "%2s%n%c", K_STR, 1, 0, 7, 2, 0x5a, {0x61,0x62,0x0,0x5a}, 1, 0, 7, 2, 0x5a, {0x61,0x62,0x0,0x5a} },
        { "str-width-delim", "ab x", 3, "%2s%n%c", K_STR, 2, 0, 7, 2, 0x20, {0x61,0x62,0x0,0x5a}, 2, 0, 7, 2, 0x20, {0x61,0x62,0x0,0x5a} },
        { "set-token-len1", "abx", 1, "%[abc]%n%c", K_SET, 1, 0, 7, 1, 0x5a, {0x61,0x0,0x5a,0x5a}, 1, 0, 7, 1, 0x5a, {0x61,0x0,0x5a,0x5a} },
        { "set-token-exact", "abx", 2, "%[abc]%n%c", K_SET, 1, 0, 7, 2, 0x5a, {0x61,0x62,0x0,0x5a}, 1, 0, 7, 2, 0x5a, {0x61,0x62,0x0,0x5a} },
        { "set-token-next", "abx", 3, "%[abc]%n%c", K_SET, 2, 0, 7, 2, 0x78, {0x61,0x62,0x0,0x5a}, 2, 0, 7, 2, 0x78, {0x61,0x62,0x0,0x5a} },
        { "set-width-exact", "abx", 1, "%1[abc]%n%c", K_SET, 1, 0, 7, 1, 0x5a, {0x61,0x0,0x5a,0x5a}, 1, 0, 7, 1, 0x5a, {0x61,0x0,0x5a,0x5a} },
        { "set-width-next", "abx", 2, "%1[abc]%n%c", K_SET, 2, 0, 7, 1, 0x62, {0x61,0x0,0x5a,0x5a}, 2, 0, 7, 1, 0x62, {0x61,0x0,0x5a,0x5a} },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        wchar_t winput[64], wformat[64], wd[16], wch;
        int r, e, x, count, k;
        char d[16], ch;
        memset(d, 'Z', sizeof(d)); x = 7; count = -7; ch = 'Z'; errno = 0;
        if (cases[i].kind == K_INT)
            r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, &x, &count, &ch, 1u);
        else
            r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, d, 8u, &count, &ch, 1u);
        e = errno;
        ok(r == cases[i].nret && e == cases[i].nerr && x == cases[i].nx && count == cases[i].ncount,
           "n-lsb-%s ret=%d errno=%d x=%08x count=%d\n", cases[i].name, r, e, x, count);
        ok((unsigned char)ch == cases[i].nch && (unsigned char)d[0] == cases[i].nd[0] &&
           (unsigned char)d[1] == cases[i].nd[1] && (unsigned char)d[2] == cases[i].nd[2] &&
           (unsigned char)d[3] == cases[i].nd[3],
           "n-lsb-%s outputs ch=%02x d=%02x,%02x,%02x,%02x\n", cases[i].name, (unsigned char)ch,
           (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3]);
        for (k = 0; k < (int)cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        for (k = 0; k < 16; k++) wd[k] = L'Z';
        x = 7; count = -7; wch = L'Z'; errno = 0;
        if (cases[i].kind == K_INT)
            r = psnwscanf_s(winput, cases[i].length, wformat, &x, &count, &wch, 1u);
        else
            r = psnwscanf_s(winput, cases[i].length, wformat, wd, 8u, &count, &wch, 1u);
        e = errno;
        ok(r == cases[i].wret && e == cases[i].werr && x == cases[i].wx && count == cases[i].wcount,
           "w-lsb-%s ret=%d errno=%d x=%08x count=%d\n", cases[i].name, r, e, x, count);
        ok((unsigned)wch == cases[i].wch && (unsigned)wd[0] == cases[i].wd[0] &&
           (unsigned)wd[1] == cases[i].wd[1] && (unsigned)wd[2] == cases[i].wd[2] &&
           (unsigned)wd[3] == cases[i].wd[3],
           "w-lsb-%s outputs ch=%04x d=%04x,%04x,%04x,%04x\n", cases[i].name, (unsigned)wch,
           (unsigned)wd[0], (unsigned)wd[1], (unsigned)wd[2], (unsigned)wd[3]);
    }
}
static void
test_suppressed_nonzero_literal_edges(void)
{
    enum { ARGS_CH, ARGS_XCH };
    static const struct { const char *name; const char *input; const char *format; int args; int nret; int nerr; int nx; unsigned nch; int wret; int werr; int wx; unsigned wch; } cases[] = {
        { "sn-empty", "\0", "%*1n", ARGS_CH, 0, 0, 7, 0x5a, 0, 0, 7, 0x5a },
        { "sn-x", "x", "%*1n%c", ARGS_CH, 1, 0, 7, 0x78, 1, 0, 7, 0x78 },
        { "sn-space", " ", "%*1n%c", ARGS_CH, 1, 0, 7, 0x20, 1, 0, 7, 0x20 },
        { "sn-afterdigit", "7x", "%d%*1n%c", ARGS_XCH, 2, 0, 7, 0x78, 2, 0, 7, 0x78 },
        { "spct-empty", "\0", "%*1%", ARGS_CH, -1, 0, 7, 0x5a, 0, 0, 7, 0x5a },
        { "spct-match", "%x", "%*1%%c", ARGS_CH, 1, 0, 7, 0x78, 1, 0, 7, 0x78 },
        { "spct-miss", "x", "%*1%%c", ARGS_CH, 0, 22, 7, 0x5a, 0, 22, 7, 0x5a },
        { "spct-space", " ", "%*1%%c", ARGS_CH, -1, 0, 7, 0x5a, 0, 0, 7, 0x5a },
        { "spct-spacematch", " %x", "%*1%%c", ARGS_CH, 1, 0, 7, 0x78, 1, 0, 7, 0x78 },
        { "sq-empty", "\0", "%*1q", ARGS_CH, -1, 0, 7, 0x5a, 0, 0, 7, 0x5a },
        { "sq-match", "qx", "%*1q%c", ARGS_CH, 1, 0, 7, 0x78, 1, 0, 7, 0x78 },
        { "sq-miss", "x", "%*1q%c", ARGS_CH, 0, 22, 7, 0x5a, 0, 22, 7, 0x5a },
        { "sq-space", " ", "%*1q%c", ARGS_CH, -1, 0, 7, 0x5a, 0, 0, 7, 0x5a },
        { "sq-spacematch", " qx", "%*1q%c", ARGS_CH, 1, 0, 7, 0x78, 1, 0, 7, 0x78 },
        { "sinc-empty", "\0", "%*1", ARGS_CH, -1, 0, 7, 0x5a, 0, 0, 7, 0x5a },
        { "sinc-x", "x", "%*1", ARGS_CH, 0, 22, 7, 0x5a, 0, 22, 7, 0x5a },
        { "sinc-space", " ", "%*1", ARGS_CH, -1, 0, 7, 0x5a, 0, 0, 7, 0x5a },
        { "wpct-spacematch", " %x", "%1%%c", ARGS_CH, 1, 0, 7, 0x78, 1, 0, 7, 0x78 },
        { "wpct-spacemiss", " x", "%1%%c", ARGS_CH, 0, 22, 7, 0x5a, 0, 22, 7, 0x5a },
        { "ppct-spacematch", " %x", "%%%c", ARGS_CH, 0, 0, 7, 0x5a, 0, 0, 7, 0x5a },
        { "ppct-spacemiss", " x", "%%%c", ARGS_CH, 0, 0, 7, 0x5a, 0, 0, 7, 0x5a },
        { "ppct-match", "%x", "%%%c", ARGS_CH, 1, 0, 7, 0x78, 1, 0, 7, 0x78 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        wchar_t winput[64], wformat[64], wch;
        unsigned int length = strlen(cases[i].input);
        int r, e, x, k;
        char ch;
        x = 7; ch = 'Z'; errno = 0;
        if (cases[i].args == ARGS_XCH)
            r = psnscanf_s(cases[i].input, length, cases[i].format, &x, &ch, 1u);
        else
            r = psnscanf_s(cases[i].input, length, cases[i].format, &ch, 1u);
        e = errno;
        ok(r == cases[i].nret && e == cases[i].nerr && x == cases[i].nx,
           "n-snl-%s ret=%d errno=%d x=%08x\n", cases[i].name, r, e, x);
        ok((unsigned char)ch == cases[i].nch, "n-snl-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; k < (int)length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        x = 7; wch = L'Z'; errno = 0;
        if (cases[i].args == ARGS_XCH)
            r = psnwscanf_s(winput, length, wformat, &x, &wch, 1u);
        else
            r = psnwscanf_s(winput, length, wformat, &wch, 1u);
        e = errno;
        ok(r == cases[i].wret && e == cases[i].werr && x == cases[i].wx,
           "w-snl-%s ret=%d errno=%d x=%08x\n", cases[i].name, r, e, x);
        ok((unsigned)wch == cases[i].wch, "w-snl-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}
static void
test_nonzero_count_prefix_edges(void)
{
    static const struct { const char *name; const char *input; unsigned int length; const char *format; int nret; int nerr; unsigned char nd[12]; int wret; int werr; unsigned char wd[12]; } cases[] = {
        { "post-base", "123x", 4, "%*3d%1n", 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "post-h", "123x", 4, "%*3d%1hn", 0, 0, {0x03,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x03,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "post-hh", "123x", 4, "%*3d%1hhn", 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "post-l", "123x", 4, "%*3d%1ln", 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "post-ll", "123x", 4, "%*3d%1lln", 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a} },
        { "post-w", "123x", 4, "%*3d%1wn", 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "post-hl", "123x", 4, "%*3d%1hln", 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "post-hw", "123x", 4, "%*3d%1hwn", 0, 0, {0x03,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x03,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "post-I32", "123x", 4, "%*3d%1I32n", 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x03,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "post-I64", "123x", 4, "%*3d%1I64n", 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a} },
        { "post-j", "123x", 4, "%*3d%1jn", 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a} },
        { "post-hI64", "123x", 4, "%*3d%1hI64n", 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a} },
        { "empty-h", "\0", 0, "%1hn", 0, 0, {0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x00,0x00,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "empty-ll", "\0", 0, "%1lln", 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a} },
        { "empty-I64", "\0", 0, "%1I64n", 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a} },
        { "empty-j", "\0", 0, "%1jn", 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x5a,0x5a,0x5a,0x5a} },
        { "z-x", "x", 1, "%1zn", 0, 22, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 22, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "z-lit", "zn", 2, "%1zn", 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "z-tail", "znx", 3, "%1zn", 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "z-empty", "\0", 0, "%1zn", -1, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "z-space", " ", 1, "%1zn", -1, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "t-x", "x", 1, "%1tn", 0, 22, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 22, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "t-lit", "tn", 2, "%1tn", 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "t-tail", "tnx", 3, "%1tn", 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "t-empty", "\0", 0, "%1tn", -1, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
        { "t-space", " ", 1, "%1tn", -1, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a}, 0, 0, {0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a,0x5a} },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned char b[16]; long long v; } u;
        wchar_t winput[64], wformat[64];
        int r, e, k;
        memset(u.b, 'Z', sizeof(u.b)); errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, u.b);
        e = errno;
        ok(r == cases[i].nret && e == cases[i].nerr,
           "n-ncp-%s ret=%d errno=%d\n", cases[i].name, r, e);
        ok(!memcmp(u.b, cases[i].nd, 12),
           "n-ncp-%s outputs %02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x\n", cases[i].name,
           u.b[0], u.b[1], u.b[2], u.b[3], u.b[4], u.b[5],
           u.b[6], u.b[7], u.b[8], u.b[9], u.b[10], u.b[11]);
        for (k = 0; k < (int)cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(u.b, 'Z', sizeof(u.b)); errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, u.b);
        e = errno;
        ok(r == cases[i].wret && e == cases[i].werr,
           "w-ncp-%s ret=%d errno=%d\n", cases[i].name, r, e);
        ok(!memcmp(u.b, cases[i].wd, 12),
           "w-ncp-%s outputs %02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x%02x\n", cases[i].name,
           u.b[0], u.b[1], u.b[2], u.b[3], u.b[4], u.b[5],
           u.b[6], u.b[7], u.b[8], u.b[9], u.b[10], u.b[11]);
    }
}

static void
test_bounded_nul_control_edges(void)
{
    enum { BN_NUM, BN_SET };
    static const struct { const char *name; const char *input; unsigned int length; const char *format; int kind; int nret; int wret; int nerr; int werr; int nx; int wx; int ncount; int wcount; unsigned nch; unsigned wch; unsigned nd0; unsigned wd0; unsigned nd1; unsigned wd1; unsigned nd2; unsigned wd2; } cases[] = {
        { "d-nul-only", "\0", 1, "%d%n%c", BN_NUM, 0, 0, 0, 0, 7, 7, -7, -7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "d-nulx", "\0x", 2, "%d%n%c", BN_NUM, 0, 0, 0, 0, 7, 7, -7, -7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "d-digit-nul", "1\0x", 3, "%d%n%c", BN_NUM, 2, 2, 0, 0, 1, 1, 1, 1, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "d-digit-nul-end", "1\0", 2, "%d%n%c", BN_NUM, 2, 2, 0, 0, 1, 1, 1, 1, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "i-zero-nul", "0\0x", 3, "%i%n%c", BN_NUM, 2, 2, 0, 0, 0, 0, 1, 1, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "i-hexprefix-nul", "0x\0", 3, "%i%n%c", BN_NUM, 0, 0, 0, 0, 7, 7, -7, -7, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "f-digitdot-nul", "1.\0", 3, "%f%n%c", BN_NUM, 2, 2, 0, 0, 1065353216, 1065353216, 2, 2, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "f-expsign-nul", "1e+\0", 4, "%f%n%c", BN_NUM, 2, 2, 0, 0, 1065353216, 1065353216, 3, 3, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a },
        { "setinv-nulx", "\0x", 2, "%[^x]%n%c", BN_SET, 2, 2, 0, 0, 7, 7, 1, 1, 0x78, 0x78, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a },
        { "setinv-nul-end", "\0", 1, "%[^x]%n%c", BN_SET, 1, 1, 0, 0, 7, 7, 1, 1, 0x5a, 0x5a, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a },
        { "setinv-nulspace", "\0 x", 3, "%[^x]%n%c", BN_SET, 2, 2, 0, 0, 7, 7, 2, 2, 0x78, 0x78, 0x00, 0x00, 0x20, 0x20, 0x00, 0x00 },
        { "setinv-width-nul", "\0ab", 3, "%1[^x]%n%c", BN_SET, 2, 2, 0, 0, 7, 7, 1, 1, 0x61, 0x61, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a },
        { "setinv-space-nul", " \0x", 3, "%[^x]%n%c", BN_SET, 2, 2, 0, 0, 7, 7, 2, 2, 0x78, 0x78, 0x20, 0x20, 0x00, 0x00, 0x00, 0x00 },
        { "setinv-digit-nul", "a\0x", 3, "%[^x]%n%c", BN_SET, 2, 2, 0, 0, 7, 7, 2, 2, 0x78, 0x78, 0x61, 0x61, 0x00, 0x00, 0x00, 0x00 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        wchar_t winput[64], wformat[64], wd[16], wch;
        unsigned int length = cases[i].length;
        int r, e, count, x, k;
        char d[16], ch;
        memset(d, 'Z', sizeof(d)); count = -7; x = 7; ch = 'Z'; errno = 0;
        if (cases[i].kind == BN_NUM)
            r = psnscanf_s(cases[i].input, length, cases[i].format, &x, &count, &ch, 1u);
        else
            r = psnscanf_s(cases[i].input, length, cases[i].format, d, 8u, &count, &ch, 1u);
        e = errno;
        ok(r == cases[i].nret && e == cases[i].nerr && x == cases[i].nx && count == cases[i].ncount,
           "n-bn-%s ret=%d errno=%d x=%08x count=%d\n", cases[i].name, r, e, x, count);
        ok((unsigned char)ch == cases[i].nch && (unsigned char)d[0] == cases[i].nd0 &&
           (unsigned char)d[1] == cases[i].nd1 && (unsigned char)d[2] == cases[i].nd2,
           "n-bn-%s outputs ch=%02x d=%02x,%02x,%02x\n", cases[i].name, (unsigned char)ch,
           (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2]);
        for (k = 0; k < length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        for (k = 0; k < 16; k++) wd[k] = L'Z';
        count = -7; x = 7; wch = L'Z'; errno = 0;
        if (cases[i].kind == BN_NUM)
            r = psnwscanf_s(winput, length, wformat, &x, &count, &wch, 1u);
        else
            r = psnwscanf_s(winput, length, wformat, wd, 8u, &count, &wch, 1u);
        e = errno;
        ok(r == cases[i].wret && e == cases[i].werr && x == cases[i].wx && count == cases[i].wcount,
           "w-bn-%s ret=%d errno=%d x=%08x count=%d\n", cases[i].name, r, e, x, count);
        ok((unsigned)wch == cases[i].wch && (unsigned)wd[0] == cases[i].wd0 &&
           (unsigned)wd[1] == cases[i].wd1 && (unsigned)wd[2] == cases[i].wd2,
           "w-bn-%s outputs ch=%04x d=%04x,%04x,%04x\n", cases[i].name, (unsigned)wch,
           (unsigned)wd[0], (unsigned)wd[1], (unsigned)wd[2]);
    }
}

static void
test_character_classes(void)
{
    static const struct { const char *name; wchar_t first; wchar_t second; int ret; int count; int x; unsigned ch; } num_cases[] = {
        { "cc-num-tab", L'\t', L'7', 2, 2, 7, 0x007a },
        { "cc-num-nbsp", 0x00a0, L'7', 2, 2, 7, 0x007a },
        { "cc-num-ogham", 0x1680, L'7', 2, 2, 7, 0x007a },
        { "cc-num-enquad", 0x2000, L'7', 2, 2, 7, 0x007a },
        { "cc-num-linesep", 0x2028, L'7', 2, 2, 7, 0x007a },
        { "cc-num-parasep", 0x2029, L'7', 2, 2, 7, 0x007a },
        { "cc-num-zwsp", 0x200b, L'7', 0, -7, -7, 0x005a },
        { "cc-num-fullspace", 0x3000, L'7', 2, 2, 7, 0x007a },
        { "cc-dig-ascii", L'1', L'2', 2, 2, 12, 0x007a },
        { "cc-dig-fullwidth", 0xff11, 0xff12, 0, -7, -7, 0x005a },
        { "cc-dig-arabic", 0x0661, 0x0662, 0, -7, -7, 0x005a },
        { "cc-dig-devanagari", 0x0967, 0x0968, 0, -7, -7, 0x005a },
    };
    static const struct { const char *name; wchar_t wc; int ret; int count; unsigned ch; wchar_t expected[4]; } str_cases[] = {
        { "cc-str-tab", 0x0009, 2, 1, 0x0009, { 0x0061, 0x0000, 0x005a, 0x005a } },
        { "cc-str-nbsp", 0x00a0, 1, 3, 0x005a, { 0x0061, 0x00a0, 0x0062, 0x0000 } },
        { "cc-str-ogham", 0x1680, 1, 3, 0x005a, { 0x0061, 0x1680, 0x0062, 0x0000 } },
        { "cc-str-enquad", 0x2000, 1, 3, 0x005a, { 0x0061, 0x2000, 0x0062, 0x0000 } },
        { "cc-str-linesep", 0x2028, 1, 3, 0x005a, { 0x0061, 0x2028, 0x0062, 0x0000 } },
        { "cc-str-parasep", 0x2029, 1, 3, 0x005a, { 0x0061, 0x2029, 0x0062, 0x0000 } },
        { "cc-str-zwsp", 0x200b, 1, 3, 0x005a, { 0x0061, 0x200b, 0x0062, 0x0000 } },
        { "cc-str-fullspace", 0x3000, 1, 3, 0x005a, { 0x0061, 0x3000, 0x0062, 0x0000 } },
    };
    static const struct { const char *name; const char *input; unsigned length; int ret; int count; int x; unsigned ch; } narrow_cases[] = {
        { "cc-n-tab", "\t7z", 3, 2, 2, 7, 0x7a },
        { "cc-n-nbsp", "\xa0" "7z", 3, 0, -7, -7, 0x5a },
        { "cc-n-fulldigits", "\x82\x50\x82\x51" "z", 5, 0, -7, -7, 0x5a },
    };
    unsigned i;
    char *loc;

    ok(psetlocale != NULL, "setlocale missing\n");
    loc = psetlocale ? psetlocale(LC_CTYPE, "Japanese_Japan.932") : NULL;
    ok(loc != NULL, "Japanese_Japan.932 locale unavailable\n");
    if (!loc)
        return;
    for (i = 0; i < sizeof(num_cases) / sizeof(num_cases[0]); i++) {
        wchar_t input[4], wch;
        int x, count, r, e;
        input[0] = num_cases[i].first; input[1] = num_cases[i].second; input[2] = L'z'; input[3] = 0;
        x = -7; count = -7; wch = L'Z'; errno = 0;
        r = psnwscanf_s(input, 3, L"%d%n%c", &x, &count, &wch, 1u);
        e = errno;
        ok(r == num_cases[i].ret && e == 0 && count == num_cases[i].count &&
           x == num_cases[i].x && (unsigned)wch == num_cases[i].ch,
           "%s ret=%d errno=%d count=%d x=%x ch=%04x\n",
           num_cases[i].name, r, e, count, (unsigned)x, (unsigned)wch);
    }
    for (i = 0; i < sizeof(str_cases) / sizeof(str_cases[0]); i++) {
        wchar_t input[4], out[8], wch;
        int count, r, e, k;
        input[0] = L'a'; input[1] = str_cases[i].wc; input[2] = L'b'; input[3] = 0;
        for (k = 0; k < 8; k++) out[k] = L'Z';
        count = -7; wch = L'Z'; errno = 0;
        r = psnwscanf_s(input, 3, L"%s%n%c", out, 8u, &count, &wch, 1u);
        e = errno;
        ok(r == str_cases[i].ret && e == 0 && count == str_cases[i].count &&
           (unsigned)wch == str_cases[i].ch && !memcmp(out, str_cases[i].expected, sizeof(str_cases[i].expected)),
           "%s ret=%d errno=%d count=%d ch=%04x out=%04x%04x%04x%04x\n",
           str_cases[i].name, r, e, count, (unsigned)wch,
           (unsigned)out[0], (unsigned)out[1], (unsigned)out[2], (unsigned)out[3]);
    }
    for (i = 0; i < sizeof(narrow_cases) / sizeof(narrow_cases[0]); i++) {
        int x, count, r, e;
        char ch;
        x = -7; count = -7; ch = 'Z'; errno = 0;
        r = psnscanf_s(narrow_cases[i].input, narrow_cases[i].length, "%d%n%c", &x, &count, &ch, 1u);
        e = errno;
        ok(r == narrow_cases[i].ret && e == 0 && count == narrow_cases[i].count &&
           x == narrow_cases[i].x && (unsigned char)ch == narrow_cases[i].ch,
           "%s ret=%d errno=%d count=%d x=%x ch=%02x\n",
           narrow_cases[i].name, r, e, count, (unsigned)x, (unsigned char)ch);
    }
    psetlocale(LC_CTYPE, "C");
}

static void
test_width_overflow(void)
{
    static const struct { const char *name; const char *format; int ret; int err; int count; unsigned char expected[16]; unsigned ch; } cases[] = {
        { "w32zero", "%4294967296d%n%c", 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "w32one", "%4294967297d%n%c", 2, 0, 1, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x32 },
        { "w32two", "%4294967298d%n%c", 2, 0, 2, { 0x0c, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "w32minus1", "%4294967295d%n%c", 2, 0, 2, { 0x0c, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "w31min", "%2147483648d%n%c", 2, 0, 2, { 0x0c, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "w31minplus", "%2147483649d%n%c", 2, 0, 2, { 0x0c, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "hugepos20", "%99999999999999999999d%n%c", 2, 0, 2, { 0x0c, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "hugeneg24", "%999999999999999999999999d%n%c", 2, 0, 2, { 0x0c, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x7a },
        { "leadingzero", "%00000000004294967297d%n%c", 2, 0, 1, { 0x01, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x32 },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned long long ull; unsigned char b[16]; } out;
        unsigned char hex[33];
        int r, e, count, k;
        char ch;
        wchar_t winput[8], wformat[64], wch;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s("12z", 3, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 16; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[32] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "wo-n-%s ret=%d errno=%d count=%d out=%s\n", cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "wo-n-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        winput[0] = L'1'; winput[1] = L'2'; winput[2] = L'z'; winput[3] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, 3, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 16; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[32] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "wo-w-%s ret=%d errno=%d count=%d out=%s\n", cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "wo-w-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_integer_overflow_boundaries(void)
{
    static const struct { const char *name; const char *input; const char *format; int ret; int err; int count; unsigned char expected[16]; } cases[] = {
        { "pos-huge", "999999999999999999999999999999", "%d%n%c", 1, 0, 30, { 0xff, 0xff, 0xff, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "neg-uwrap", "-4294967296", "%d%n%c", 1, 0, 11, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "neg-huge", "-999999999999999999999999999999", "%d%n%c", 1, 0, 31, { 0x01, 0x00, 0x00, 0xc0, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "upos-huge", "999999999999999999999999999999", "%u%n%c", 1, 0, 30, { 0xff, 0xff, 0xff, 0x3f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "uneg-1", "-1", "%u%n%c", 1, 0, 2, { 0xff, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "uneg-over", "-4294967297", "%u%n%c", 1, 0, 11, { 0xff, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "hex64-over", "ffffffffffffffff", "%x%n%c", 1, 0, 16, { 0xff, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "oct-over", "20000000000", "%o%n%c", 1, 0, 11, { 0x00, 0x00, 0x00, 0x80, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "auto-hex-over", "0x100000000", "%i%n%c", 1, 0, 11, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "ll-max", "9223372036854775807", "%lld%n%c", 1, 0, 19, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "ll-over", "9223372036854775808", "%lld%n%c", 1, 0, 19, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "ll-umax", "18446744073709551615", "%lld%n%c", 1, 0, 20, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "ll-uwrap", "18446744073709551616", "%lld%n%c", 1, 0, 20, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "ll-huge", "999999999999999999999999999999", "%lld%n%c", 1, 0, 30, { 0xff, 0xff, 0xff, 0x3f, 0xea, 0xed, 0x74, 0x46, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "ll-negmin", "-9223372036854775808", "%lld%n%c", 1, 0, 20, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x80, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "ll-negover", "-9223372036854775809", "%lld%n%c", 1, 0, 20, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x7f, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "ll-neguwrap", "-18446744073709551617", "%lld%n%c", 1, 0, 21, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "llu-max", "18446744073709551615", "%llu%n%c", 1, 0, 20, { 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
        { "llu-over", "18446744073709551616", "%llu%n%c", 1, 0, 20, { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a } },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned long long ull; void *p; unsigned char b[16]; } out;
        unsigned char hex[33];
        int r, e, count, k;
        char ch;
        wchar_t winput[64], wformat[20], wch;
        size_t len = strlen(cases[i].input);
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, len, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 16; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[32] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "iob-n-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == 0x5a, "iob-n-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; k < len; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, len, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 16; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[32] = 0;
        ok(r == cases[i].ret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "iob-w-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == 0x5a, "iob-w-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}

static void
test_integer_exact_end(void)
{
    static const struct { const char *name; const char *input; unsigned length; const char *format; int nret; int wret; int err; int count; unsigned char expected[12]; unsigned ch; } cases[] = {
        { "zero-auto", "0", 1, "%1i%n%c", 1, 1, 0, 2, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "zero-hex", "0", 1, "%1x%n%c", 1, 1, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "zero-dec", "0", 1, "%1d%n%c", 1, 1, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "zero-uns", "0", 1, "%1u%n%c", 1, 1, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "zero-oct", "0", 1, "%1o%n%c", 1, 1, 0, 1, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "auto07-end", "07", 2, "%1i%n%c", 1, 1, 0, 2, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "auto08-end", "08", 2, "%1i%n%c", 1, 1, 0, 2, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "auto00-end", "00", 2, "%1i%n%c", 1, 1, 0, 2, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "auto-xend-w2", "0x", 2, "%2i%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "hex-xend-w2", "0x", 2, "%2x%n%c", -1, 0, 0, -7, { 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "signzero-w2", "-0", 2, "%2i%n%c", 1, 1, 0, 3, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
        { "signauto07-w2", "-07", 3, "%2i%n%c", 1, 1, 0, 3, { 0x00, 0x00, 0x00, 0x00, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a, 0x5a }, 0x5a },
    };
    unsigned int i;
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        union { unsigned long long ull; void *p; unsigned char b[16]; } out;
        unsigned char hex[33];
        int r, e, count, k;
        char ch;
        wchar_t winput[12], wformat[20], wch;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        ch = 'Z';
        errno = 0;
        r = psnscanf_s(cases[i].input, cases[i].length, cases[i].format, &out, &count, &ch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].nret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "ie-n-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned char)ch == cases[i].ch, "ie-n-%s ch=%02x\n", cases[i].name, (unsigned char)ch);
        for (k = 0; k < cases[i].length; k++) winput[k] = (unsigned char)cases[i].input[k];
        winput[k] = 0;
        for (k = 0; cases[i].format[k]; k++) wformat[k] = (unsigned char)cases[i].format[k];
        wformat[k] = 0;
        memset(out.b, 'Z', sizeof(out.b));
        count = -7;
        wch = L'Z';
        errno = 0;
        r = psnwscanf_s(winput, cases[i].length, wformat, &out, &count, &wch, 1u);
        e = errno;
        for (k = 0; k < 12; k++) sprintf((char *)hex + 2*k, "%02x", out.b[k]);
        hex[24] = 0;
        ok(r == cases[i].wret && e == cases[i].err && count == cases[i].count && !memcmp(out.b, cases[i].expected, sizeof(cases[i].expected)),
           "ie-w-%s ret=%d errno=%d count=%d out=%s\n",
           cases[i].name, r, e, count, hex);
        ok((unsigned)wch == cases[i].ch, "ie-w-%s ch=%04x\n", cases[i].name, (unsigned)wch);
    }
}


START_TEST(secure_scanf)
{
    char d[16];
    wchar_t w[16];
    int x, y, r, e;
    unsigned ux;
    float f;
    double g;
    char bounded8[4] = {'1', '2', '9', '\0'};
    wchar_t boundedw[4] = {L'1', L'2', L'9', L'\0'};
    char embed8[7] = {'a', 'b', 'c', '\0', 'X', 'Y', '\0'};
    wchar_t embedw[7] = {L'a', L'b', L'c', L'\0', L'X', L'Y', L'\0'};
    if (!load())
    {
        skip("secure scanf exports missing\n");
        return;
    }

    errno = 0;
    x = 7;
    r = psscanf_s("", "%d", &x);
    e = errno;
    ok(r == EOF, "n-empty ret=%d\n", r);
    ok(e == 0, "n-empty errno=%d\n", e);
    ok(x == 7, "n-empty x=%d\n", x);
    errno = 0;
    x = 7;
    r = psscanf_s("abc", "%d", &x);
    e = errno;
    ok(r == 0, "n-mismatch ret=%d\n", r);
    ok(e == 0, "n-mismatch errno=%d\n", e);
    ok(x == 7, "n-mismatch x=%d\n", x);
    errno = 0;
    x = y = 0;
    ux = 0;
    r = psscanf_s("  -123 0x1f 077", "%d %x %i", &x, &ux, &y);
    e = errno;
    ok(r == 3, "n-int ret=%d\n", r);
    ok(e == 0, "n-int errno=%d\n", e);
    ok(x == -123, "n-int x=%d\n", x);
    ok(ux == 31, "n-int ux=%u\n", ux);
    ok(y == 63, "n-int y=%d\n", y);
    errno = 0;
    x = y = 0;
    r = psscanf_s("12,34", "%d,%d", &x, &y);
    e = errno;
    ok(r == 2, "n-lit ret=%d\n", r);
    ok(e == 0, "n-lit errno=%d\n", e);
    ok(x == 12 && y == 34, "n-lit values=%d,%d\n", x, y);
    errno = 0;
    x = y = 0;
    r = psscanf_s("12x34", "%d,%d", &x, &y);
    e = errno;
    ok(r == 1, "n-litmiss ret=%d\n", r);
    ok(e == 0, "n-litmiss errno=%d\n", e);
    ok(x == 12 && y == 0, "n-litmiss values=%d,%d\n", x, y);

    fill8(d);
    errno = 0;
    r = psscanf_s("abc def", "%s", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-str ret=%d\n", r);
    ok(e == 0, "n-str errno=%d\n", e);
    ok(!strcmp(d, "abc"), "n-str out=%s\n", d);
    ok(!memcmp(d, "abc\0ZZZZ", 8), "n-str destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abc def", "%s", d, (unsigned)4);
    e = errno;
    ok(r == 1, "n-strexact ret=%d\n", r);
    ok(e == 0, "n-strexact errno=%d\n", e);
    ok(!strcmp(d, "abc"), "n-strexact out=%s\n", d);
    ok(!memcmp(d, "abc\0ZZZZ", 8), "n-strexact destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abc def", "%s", d, (unsigned)3);
    e = errno;
    ok(r == 0, "n-strshort ret=%d\n", r);
    ok(e == ENOMEM, "n-strshort errno=%d\n", e);
    ok(!memcmp(d, "\0bZZZZZZ", 8), "n-strshort destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abcdef", "%2s", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-strwidth ret=%d\n", r);
    ok(e == 0, "n-strwidth errno=%d\n", e);
    ok(!strcmp(d, "ab"), "n-strwidth out=%s\n", d);
    ok(!memcmp(d, "ab\0ZZZZZ", 8), "n-strwidth destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abcdef", "%4s", d, (unsigned)3);
    e = errno;
    ok(r == 0, "n-strwidthshort ret=%d\n", r);
    ok(e == ENOMEM, "n-strwidthshort errno=%d\n", e);
    ok(!memcmp(d, "\0bZZZZZZ", 8), "n-strwidthshort destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abc", "%s", d, (unsigned)1);
    e = errno;
    ok(r == 0, "n-strsize1 ret=%d\n", r);
    ok(e == ENOMEM, "n-strsize1 errno=%d\n", e);
    ok(!memcmp(d, "\0ZZZZZZZ", 8), "n-strsize1 destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abc", "%s", d, (unsigned)0);
    e = errno;
    ok(r == 0, "n-strsize0 ret=%d\n", r);
    ok(e == ENOMEM, "n-strsize0 errno=%d\n", e);
    ok(!memcmp(d, "\0ZZZZZZZ", 8), "n-strsize0 destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("", "%s", d, (unsigned)8);
    e = errno;
    ok(r == EOF, "n-streof ret=%d\n", r);
    ok(e == 0, "n-streof errno=%d\n", e);
    ok(!memcmp(d, "ZZZZZZZZ", 8), "n-streof destination differs\n");

    fill8(d);
    errno = 0;
    r = psscanf_s("x", "%c", d, (unsigned)1);
    e = errno;
    ok(r == 1, "n-char ret=%d\n", r);
    ok(e == 0, "n-char errno=%d\n", e);
    ok(!memcmp(d, "xZZZZZZZ", 8), "n-char destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("wxyz", "%4c", d, (unsigned)4);
    e = errno;
    ok(r == 1, "n-char4 ret=%d\n", r);
    ok(e == 0, "n-char4 errno=%d\n", e);
    ok(!memcmp(d, "wxyzZZZZ", 8), "n-char4 destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("wxyz", "%4c", d, (unsigned)3);
    e = errno;
    ok(r == 0, "n-charshort ret=%d\n", r);
    ok(e == ENOMEM, "n-charshort errno=%d\n", e);
    ok(!memcmp(d, "\0xyZZZZZ", 8), "n-charshort destination differs\n");

    fill8(d);
    errno = 0;
    r = psscanf_s("abcd", "%[abc]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-set ret=%d\n", r);
    ok(e == 0, "n-set errno=%d\n", e);
    ok(!strcmp(d, "abc"), "n-set out=%s\n", d);
    ok(!memcmp(d, "abc\0ZZZZ", 8), "n-set destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abcd", "%[abc]", d, (unsigned)4);
    e = errno;
    ok(r == 1, "n-setexact ret=%d\n", r);
    ok(e == 0, "n-setexact errno=%d\n", e);
    ok(!strcmp(d, "abc"), "n-setexact out=%s\n", d);
    ok(!memcmp(d, "abc\0ZZZZ", 8), "n-setexact destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abcd", "%[abc]", d, (unsigned)3);
    e = errno;
    ok(r == 0, "n-setshort ret=%d\n", r);
    ok(e == ENOMEM, "n-setshort errno=%d\n", e);
    ok(!memcmp(d, "\0bZZZZZZ", 8), "n-setshort destination differs\n");
    fill8(d);
    errno = 0;
    r = psscanf_s("abc,def", "%[^,]", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-setinv ret=%d\n", r);
    ok(e == 0, "n-setinv errno=%d\n", e);
    ok(!strcmp(d, "abc"), "n-setinv out=%s\n", d);
    ok(!memcmp(d, "abc\0ZZZZ", 8), "n-setinv destination differs\n");

    x = 0;
    errno = 0;
    r = psscanf_s("abc 12", "%*s %d", &x);
    e = errno;
    ok(r == 1, "n-suppress ret=%d\n", r);
    ok(e == 0, "n-suppress errno=%d\n", e);
    ok(x == 12, "n-suppress x=%d\n", x);
    fill8(d);
    x = 0;
    errno = 0;
    r = psscanf_s("12 abc", "%d %s", &x, d, (unsigned)3);
    e = errno;
    ok(r == 1, "n-partial ret=%d\n", r);
    ok(e == ENOMEM, "n-partial errno=%d\n", e);
    ok(x == 12, "n-partial x=%d\n", x);
    ok(!memcmp(d, "\0bZZZZZZ", 8), "n-partial destination differs\n");

    errno = 0;
    x = 7;
    r = pswscanf_s(L"", L"%d", &x);
    e = errno;
    ok(r == 0, "w-empty ret=%d\n", r);
    ok(e == 0, "w-empty errno=%d\n", e);
    ok(x == 7, "w-empty x=%d\n", x);
    errno = 0;
    x = y = 0;
    ux = 0;
    r = pswscanf_s(L"  -123 0x1f 077", L"%d %x %i", &x, &ux, &y);
    e = errno;
    ok(r == 3, "w-int ret=%d\n", r);
    ok(e == 0, "w-int errno=%d\n", e);
    ok(x == -123, "w-int x=%d\n", x);
    ok(ux == 31, "w-int ux=%u\n", ux);
    ok(y == 63, "w-int y=%d\n", y);
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abc def", L"%s", w, (unsigned)8);
    e = errno;
    ok(r == 1, "w-str ret=%d\n", r);
    ok(e == 0, "w-str errno=%d\n", e);
    ok(!wcscmp(w, L"abc"), "w-str differs\n");
    ok(!memcmp(w, L"abc\0ZZ", 6 * sizeof(*w)), "w-str destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abc def", L"%s", w, (unsigned)4);
    e = errno;
    ok(r == 1, "w-strexact ret=%d\n", r);
    ok(e == 0, "w-strexact errno=%d\n", e);
    ok(!wcscmp(w, L"abc"), "w-strexact differs\n");
    ok(!memcmp(w, L"abc\0ZZ", 6 * sizeof(*w)), "w-strexact destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abc def", L"%s", w, (unsigned)3);
    e = errno;
    ok(r == 0, "w-strshort ret=%d\n", r);
    ok(e == ENOMEM, "w-strshort errno=%d\n", e);
    ok(!memcmp(w, L"\0bZZZZ", 6 * sizeof(*w)), "w-strshort destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abcdef", L"%2s", w, (unsigned)8);
    e = errno;
    ok(r == 1, "w-strwidth ret=%d\n", r);
    ok(e == 0, "w-strwidth errno=%d\n", e);
    ok(!wcscmp(w, L"ab"), "w-strwidth differs\n");
    ok(!memcmp(w, L"ab\0ZZZ", 6 * sizeof(*w)), "w-strwidth destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"wxyz", L"%4c", w, (unsigned)4);
    e = errno;
    ok(r == 1, "w-char4 ret=%d\n", r);
    ok(e == 0, "w-char4 errno=%d\n", e);
    ok(!memcmp(w, L"wxyzZZ", 6 * sizeof(*w)), "w-char4 destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"wxyz", L"%4c", w, (unsigned)3);
    e = errno;
    ok(r == 0, "w-charshort ret=%d\n", r);
    ok(e == ENOMEM, "w-charshort errno=%d\n", e);
    ok(!memcmp(w, L"\0xyZZZ", 6 * sizeof(*w)), "w-charshort destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abcd", L"%[abc]", w, (unsigned)4);
    e = errno;
    ok(r == 1, "w-setexact ret=%d\n", r);
    ok(e == 0, "w-setexact errno=%d\n", e);
    ok(!wcscmp(w, L"abc"), "w-setexact differs\n");
    ok(!memcmp(w, L"abc\0ZZ", 6 * sizeof(*w)), "w-setexact destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"abcd", L"%[abc]", w, (unsigned)3);
    e = errno;
    ok(r == 0, "w-setshort ret=%d\n", r);
    ok(e == ENOMEM, "w-setshort errno=%d\n", e);
    ok(!memcmp(w, L"\0bZZZZ", 6 * sizeof(*w)), "w-setshort destination differs\n");

    x = y = 0;
    errno = 0;
    r = psnscanf_s("12 34", 2, "%d %d", &x, &y);
    e = errno;
    ok(r == 1, "ln-cut ret=%d\n", r);
    ok(e == 0, "ln-cut errno=%d\n", e);
    ok(x == 12 && y == 0, "ln-cut values=%d,%d\n", x, y);
    x = y = 0;
    errno = 0;
    r = psnscanf_s("12 34", 5, "%d %d", &x, &y);
    e = errno;
    ok(r == 2, "ln-exact ret=%d\n", r);
    ok(e == 0, "ln-exact errno=%d\n", e);
    ok(x == 12 && y == 34, "ln-exact values=%d,%d\n", x, y);
    x = 0;
    errno = 0;
    r = psnscanf_s(bounded8, 2, "%d", &x);
    e = errno;
    ok(r == 1, "ln-bounded ret=%d\n", r);
    ok(e == 0, "ln-bounded errno=%d\n", e);
    ok(x == 12, "ln-bounded x=%d\n", x);
    x = 0;
    errno = 0;
    r = psnscanf_s(bounded8, 3, "%d", &x);
    e = errno;
    ok(r == 1, "ln-boundedfull ret=%d\n", r);
    ok(e == 0, "ln-boundedfull errno=%d\n", e);
    ok(x == 129, "ln-boundedfull x=%d\n", x);
    fill8(d);
    errno = 0;
    r = psnscanf_s("abcdef", 2, "%s", d, (unsigned)8);
    e = errno;
    ok(r == 1, "ln-strcut ret=%d\n", r);
    ok(e == 0, "ln-strcut errno=%d\n", e);
    ok(!strcmp(d, "ab"), "ln-strcut out=%s\n", d);
    ok(!memcmp(d, "ab\0ZZZZZ", 8), "ln-strcut destination differs\n");
    fill8(d);
    errno = 0;
    r = psnscanf_s(embed8, 5, "%s", d, (unsigned)8);
    e = errno;
    ok(r == 1, "ln-embed ret=%d\n", r);
    ok(e == 0, "ln-embed errno=%d\n", e);
    ok((unsigned char)d[0] == 'a' && (unsigned char)d[1] == 'b' && (unsigned char)d[2] == 'c' &&
           (unsigned char)d[3] == 0 && (unsigned char)d[4] == 'X' && (unsigned char)d[5] == 0,
       "ln-embed bytes differ\n");
    ok(!memcmp(d, "abc\0X\0ZZ", 8), "ln-embed destination differs\n");
    fill8(d);
    errno = 0;
    r = psnscanf_s(embed8 + 3, 1, "%c", d, (unsigned)8);
    e = errno;
    ok(r == 1, "ln-charnul ret=%d\n", r);
    ok(e == 0, "ln-charnul errno=%d\n", e);
    ok((unsigned char)d[0] == 0, "ln-charnul byte=%02x\n", (unsigned char)d[0]);
    ok(!memcmp(d, "\0ZZZZZZZ", 8), "ln-charnul destination differs\n");
    x = 7;
    errno = 0;
    r = psnscanf_s("", 1, "%d", &x);
    e = errno;
    ok(r == 0, "ln-empty ret=%d\n", r);
    ok(e == 0, "ln-empty errno=%d\n", e);
    ok(x == 7, "ln-empty x=%d\n", x);

    f = 0;
    g = 0;
    errno = 0;
    r = psscanf_s("1.5 -2.25", "%f %lf", &f, &g);
    e = errno;
    ok(r == 2, "n-float ret=%d\n", r);
    ok(e == 0, "n-float errno=%d\n", e);
    ok(f == 1.5f && g == -2.25, "n-float values=%f,%f\n", f, g);
    f = 0;
    errno = 0;
    r = psscanf_s("1e3", "%f", &f);
    e = errno;
    ok(r == 1, "n-exp ret=%d\n", r);
    ok(e == 0, "n-exp errno=%d\n", e);
    ok(f == 1000.0f, "n-exp value=%f\n", f);
    f = 9;
    errno = 0;
    r = psscanf_s("abc", "%f", &f);
    e = errno;
    ok(r == 0, "n-floatbad ret=%d\n", r);
    ok(e == 0, "n-floatbad errno=%d\n", e);
    ok(f == 9, "n-floatbad value=%f\n", f);

    x = y = 0;
    errno = 0;
    r = psnwscanf_s(L"12 34", 2, L"%d %d", &x, &y);
    e = errno;
    ok(r == 1, "lw-cut ret=%d\n", r);
    ok(e == 0, "lw-cut errno=%d\n", e);
    ok(x == 12 && y == 0, "lw-cut values=%d,%d\n", x, y);
    x = y = 0;
    errno = 0;
    r = psnwscanf_s(L"12 34", 5, L"%d %d", &x, &y);
    e = errno;
    ok(r == 2, "lw-exact ret=%d\n", r);
    ok(e == 0, "lw-exact errno=%d\n", e);
    ok(x == 12 && y == 34, "lw-exact values=%d,%d\n", x, y);
    x = 0;
    errno = 0;
    r = psnwscanf_s(boundedw, 2, L"%d", &x);
    e = errno;
    ok(r == 1, "lw-bounded ret=%d\n", r);
    ok(e == 0, "lw-bounded errno=%d\n", e);
    ok(x == 12, "lw-bounded x=%d\n", x);
    x = 0;
    errno = 0;
    r = psnwscanf_s(boundedw, 3, L"%d", &x);
    e = errno;
    ok(r == 1, "lw-boundedfull ret=%d\n", r);
    ok(e == 0, "lw-boundedfull errno=%d\n", e);
    ok(x == 129, "lw-boundedfull x=%d\n", x);
    fillw(w);
    errno = 0;
    r = psnwscanf_s(L"abcdef", 2, L"%s", w, (unsigned)8);
    e = errno;
    ok(r == 1, "lw-strcut ret=%d\n", r);
    ok(e == 0, "lw-strcut errno=%d\n", e);
    ok(!wcscmp(w, L"ab"), "lw-strcut differs\n");
    ok(!memcmp(w, L"ab\0ZZZ", 6 * sizeof(*w)), "lw-strcut destination differs\n");
    fillw(w);
    errno = 0;
    r = psnwscanf_s(embedw, 5, L"%s", w, (unsigned)8);
    e = errno;
    ok(r == 1, "lw-embed ret=%d\n", r);
    ok(e == 0, "lw-embed errno=%d\n", e);
    ok(w[0] == L'a' && w[1] == L'b' && w[2] == L'c' && w[3] == 0 && w[4] == L'X' && w[5] == 0,
       "lw-embed bytes differ\n");
    ok(!memcmp(w, L"abc\0X\0", 6 * sizeof(*w)), "lw-embed destination differs\n");
    fillw(w);
    errno = 0;
    r = psnwscanf_s(embedw + 3, 1, L"%c", w, (unsigned)8);
    e = errno;
    ok(r == 1, "lw-charnul ret=%d\n", r);
    ok(e == 0, "lw-charnul errno=%d\n", e);
    ok(w[0] == 0, "lw-charnul byte=%04x\n", w[0]);
    ok(!memcmp(w, L"\0ZZZZZ", 6 * sizeof(*w)), "lw-charnul destination differs\n");
    x = 7;
    errno = 0;
    r = psnwscanf_s(L"", 1, L"%d", &x);
    e = errno;
    ok(r == 0, "lw-empty ret=%d\n", r);
    ok(e == 0, "lw-empty errno=%d\n", e);
    ok(x == 7, "lw-empty x=%d\n", x);

    f = 0;
    g = 0;
    errno = 0;
    r = pswscanf_s(L"1.5 -2.25", L"%f %lf", &f, &g);
    e = errno;
    ok(r == 2, "w-float ret=%d\n", r);
    ok(e == 0, "w-float errno=%d\n", e);
    ok(f == 1.5f && g == -2.25, "w-float values=%f,%f\n", f, g);
    f = 9;
    errno = 0;
    r = pswscanf_s(L"abc", L"%f", &f);
    e = errno;
    ok(r == 0, "w-floatbad ret=%d\n", r);
    ok(e == 0, "w-floatbad errno=%d\n", e);
    ok(f == 9, "w-floatbad value=%f\n", f);

    x = 7;
    errno = 0;
    r = psnscanf_s("1", 0, "%d", &x);
    e = errno;
    ok(r == EOF, "ln-zero ret=%d\n", r);
    ok(e == 0, "ln-zero errno=%d\n", e);
    ok(x == 7, "ln-zero x=%d\n", x);
    x = 7;
    errno = 0;
    r = psnwscanf_s(L"1", 0, L"%d", &x);
    e = errno;
    ok(r == 0, "lw-zero ret=%d\n", r);
    ok(e == 0, "lw-zero errno=%d\n", e);
    ok(x == 7, "lw-zero x=%d\n", x);
    x = 7;
    errno = 0;
    r = psnscanf_s("1", 1, NULL, &x);
    e = errno;
    ok(r == EOF, "ln-nullfmt ret=%d\n", r);
    ok(e == EINVAL, "ln-nullfmt errno=%d\n", e);
    ok(x == 7, "ln-nullfmt x=%d\n", x);
    x = 7;
    errno = 0;
    r = psnwscanf_s(L"1", 1, NULL, &x);
    e = errno;
    ok(r == EOF, "lw-nullfmt ret=%d\n", r);
    ok(e == EINVAL, "lw-nullfmt errno=%d\n", e);
    ok(x == 7, "lw-nullfmt x=%d\n", x);

    x = 7;
    errno = 0;
    r = psscanf_s("1", NULL, &x);
    e = errno;
    ok(r == -1, "n-nullfmt ret=%d\n", r);
    ok(e == EINVAL, "n-nullfmt errno=%d\n", e);
    ok(x == 7, "n-nullfmt x=%d\n", x);
    x = 7;
    errno = 0;
    r = pswscanf_s(L"1", NULL, &x);
    e = errno;
    ok(r == -1, "w-nullfmt ret=%d\n", r);
    ok(e == EINVAL, "w-nullfmt errno=%d\n", e);
    ok(x == 7, "w-nullfmt x=%d\n", x);
    f = 7;
    fill8(d);
    errno = 0;
    r = psnscanf_s("1.5x", 3, "%f%c", &f, d, (unsigned)1);
    e = errno;
    ok(r == 1, "ln-floatlen ret=%d\n", r);
    ok(e == 0, "ln-floatlen errno=%d\n", e);
    ok(f == 1.5f, "ln-floatlen f=%f\n", f);
    ok(!memcmp(d, "ZZZZZ", 5 * sizeof(*d)), "ln-floatlen destination differs\n");
    f = 7;
    fill8(d);
    errno = 0;
    r = psnscanf_s("1.5x", 4, "%3f%c", &f, d, (unsigned)1);
    e = errno;
    ok(r == 2, "ln-floatwidth ret=%d\n", r);
    ok(e == 0, "ln-floatwidth errno=%d\n", e);
    ok(f == 1.5f, "ln-floatwidth f=%f\n", f);
    ok(!memcmp(d, "xZZZZ", 5 * sizeof(*d)), "ln-floatwidth destination differs\n");
    f = 7;
    fillw(w);
    errno = 0;
    r = psnwscanf_s(L"1.5x", 3, L"%f%c", &f, w, (unsigned)1);
    e = errno;
    ok(r == 1, "lw-floatlen ret=%d\n", r);
    ok(e == 0, "lw-floatlen errno=%d\n", e);
    ok(f == 1.5f, "lw-floatlen f=%f\n", f);
    ok(!memcmp(w, L"ZZZZZ", 5 * sizeof(*w)), "lw-floatlen destination differs\n");
    x = 7;
    errno = 0;
    r = psnscanf_s("1x", (size_t)INT_MAX + 1, "%d", &x);
    ok(r == EOF && errno == EINVAL && x == 7, "oversized narrow input returned %d, errno %d, value %d\n", r, errno, x);
    x = 7;
    errno = 0;
    r = psnwscanf_s(L"1x", INT_MAX / sizeof(wchar_t) + 1, L"%d", &x);
    ok(r == EOF && errno == EINVAL && x == 7, "oversized wide input returned %d, errno %d, value %d\n", r, errno, x);
    test_bounded_float();

    fill8(d);
    r = psnscanf_s("x", 1, "%[abc]", d, 16u);
    ok(r == 0 && d[0] == 'Z', "unmatched scanset returned %d, first byte %#x\n", r, d[0]);
    fillw(w);
    r = psnwscanf_s(L"x", 1, L"%[abc]", w, 16u);
    ok(r == 0 && w[0] == L'Z', "unmatched scanset returned %d, first character %#x\n", r, w[0]);

    fill8(d);
    errno = 0;
    r = psscanf_s("x", "%2c", d, (unsigned)8);
    e = errno;
    ok(r == 1, "n-charpartial ret=%d\n", r);
    ok(e == 0, "n-charpartial errno=%d\n", e);
    ok(!memcmp(d, "xZZZZ", 5 * sizeof(*d)), "n-charpartial destination differs\n");
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"x", L"%2c", w, (unsigned)8);
    e = errno;
    ok(r == 1, "w-charpartial ret=%d\n", r);
    ok(e == 0, "w-charpartial errno=%d\n", e);
    ok(!memcmp(w, L"xZZZZ", 5 * sizeof(*w)), "w-charpartial destination differs\n");
    f = 0;
    errno = 0;
    r = psscanf_s("1e2", "%f", &f);
    e = errno;
    ok(r == 1, "n-floatexp ret=%d\n", r);
    ok(e == 0, "n-floatexp errno=%d\n", e);
    ok(f == 100.0f, "n-floatexp f=%f\n", f);
    f = 0;
    errno = 0;
    r = psscanf_s(".5", "%f", &f);
    e = errno;
    ok(r == 1, "n-floatdotlead ret=%d\n", r);
    ok(e == 0, "n-floatdotlead errno=%d\n", e);
    ok(f == 0.5f, "n-floatdotlead f=%f\n", f);
    f = 0;
    errno = 0;
    r = psscanf_s("1.", "%f", &f);
    e = errno;
    ok(r == 1, "n-floatdottrail ret=%d\n", r);
    ok(e == 0, "n-floatdottrail errno=%d\n", e);
    ok(f == 1.0f, "n-floatdottrail f=%f\n", f);
    f = 7;
    fill8(d);
    errno = 0;
    r = psscanf_s("1ex", "%f%c", &f, d, (unsigned)1);
    e = errno;
    ok(r == 2, "n-floatexpshort ret=%d\n", r);
    ok(e == 0, "n-floatexpshort errno=%d\n", e);
    ok(f == 1.0f, "n-floatexpshort f=%f\n", f);
    ok(!memcmp(d, "xZZZZ", 5 * sizeof(*d)), "n-floatexpshort destination differs\n");
    f = 7;
    fill8(d);
    errno = 0;
    r = psscanf_s("1e+x", "%f%c", &f, d, (unsigned)1);
    e = errno;
    ok(r == 2, "n-floatexpsign ret=%d\n", r);
    ok(e == 0, "n-floatexpsign errno=%d\n", e);
    ok(f == 1.0f, "n-floatexpsign f=%f\n", f);
    ok(!memcmp(d, "xZZZZ", 5 * sizeof(*d)), "n-floatexpsign destination differs\n");
    f = 0;
    errno = 0;
    r = psscanf_s("1e", "%f", &f);
    e = errno;
    ok(r == 1, "n-floatexpend ret=%d\n", r);
    ok(e == 0, "n-floatexpend errno=%d\n", e);
    ok(f == 1.0f, "n-floatexpend f=%f\n", f);
    f = 0;
    errno = 0;
    r = psscanf_s("1e+", "%f", &f);
    e = errno;
    ok(r == 1, "n-floatexpsignend ret=%d\n", r);
    ok(e == 0, "n-floatexpsignend errno=%d\n", e);
    ok(f == 1.0f, "n-floatexpsignend f=%f\n", f);
    f = 7;
    fill8(d);
    errno = 0;
    x = -1;
    r = psscanf_s("1.2e4", "%4f%n%c", &f, &x, d, (unsigned)1);
    e = errno;
    ok(r == 2, "n-floatwidthx ret=%d\n", r);
    ok(e == 0, "n-floatwidthx errno=%d\n", e);
    ok(f == 1.2f, "n-floatwidthx f=%f\n", f);
    ok(x == 4, "n-floatwidthx consumed=%d\n", x);
    ok(!memcmp(d, "4ZZZZ", 5 * sizeof(*d)), "n-floatwidthx destination differs\n");
    f = 7;
    fillw(w);
    errno = 0;
    r = pswscanf_s(L"1e+x", L"%f%c", &f, w, (unsigned)1);
    e = errno;
    ok(r == 2, "w-floatexpsign ret=%d\n", r);
    ok(e == 0, "w-floatexpsign errno=%d\n", e);
    ok(f == 1.0f, "w-floatexpsign f=%f\n", f);
    ok(!memcmp(w, L"xZZZZ", 5 * sizeof(*w)), "w-floatexpsign destination differs\n");

    f = 9;
    errno = 0;
    r = psscanf_s("+x", "%f", &f);
    e = errno;
    ok(r == 0, "n-floatplusbad ret=%d\n", r);
    ok(e == 0, "n-floatplusbad errno=%d\n", e);
    ok(f == 9, "n-floatplusbad f=%f\n", f);
    f = 9;
    errno = 0;
    r = psscanf_s(".x", "%f", &f);
    e = errno;
    ok(r == 0, "n-floatdotbad ret=%d\n", r);
    ok(e == 0, "n-floatdotbad errno=%d\n", e);
    ok(f == 9, "n-floatdotbad f=%f\n", f);
    f = 9;
    errno = 0;
    r = psscanf_s("-.x", "%f", &f);
    e = errno;
    ok(r == 0, "n-floatsigndotbad ret=%d\n", r);
    ok(e == 0, "n-floatsigndotbad errno=%d\n", e);
    ok(f == 9, "n-floatsigndotbad f=%f\n", f);
    f = 0;
    errno = 0;
    r = psscanf_s("+.5", "%f", &f);
    e = errno;
    ok(r == 1, "n-floatplusdot ret=%d\n", r);
    ok(e == 0, "n-floatplusdot errno=%d\n", e);
    ok(f == 0.5f, "n-floatplusdot f=%f\n", f);
    f = 9;
    errno = 0;
    r = pswscanf_s(L"+x", L"%f", &f);
    e = errno;
    ok(r == 0, "w-floatplusbad ret=%d\n", r);
    ok(e == 0, "w-floatplusbad errno=%d\n", e);
    ok(f == 9, "w-floatplusbad f=%f\n", f);
    f = 9;
    errno = 0;
    r = pswscanf_s(L".x", L"%f", &f);
    e = errno;
    ok(r == 0, "w-floatdotbad ret=%d\n", r);
    ok(e == 0, "w-floatdotbad errno=%d\n", e);
    ok(f == 9, "w-floatdotbad f=%f\n", f);
    f = 9;
    errno = 0;
    r = pswscanf_s(L"-.x", L"%f", &f);
    e = errno;
    ok(r == 0, "w-floatsigndotbad ret=%d\n", r);
    ok(e == 0, "w-floatsigndotbad errno=%d\n", e);
    ok(f == 9, "w-floatsigndotbad f=%f\n", f);
    f = 0;
    errno = 0;
    r = pswscanf_s(L"+.5", L"%f", &f);
    e = errno;
    ok(r == 1, "w-floatplusdot ret=%d\n", r);
    ok(e == 0, "w-floatplusdot errno=%d\n", e);
    ok(f == 0.5f, "w-floatplusdot f=%f\n", f);

    test_float_width_pushback();
    test_bounded_float_width_pushback();
    test_bounded_mb_conversion();
    test_bounded_nul_float();
    test_bounded_nul_mb_conversion();
    test_pointer_width();
    test_pointer_prefixes();
    test_uppercase_conversions();
    test_uppercase_integer_prefixes();
    test_integer_base_prefixes();
    test_integer_width1_prefixes();
    test_integer_width1_digits();
    test_float_lexical();
    test_float_range();
    test_numeric_signs();
    test_sign_end_boundaries();
    test_signed_base_prefixes();
    test_jprefix_interactions();
    test_suppression_boundaries();
    test_format_end_edges();
    test_zero_width_control_edges();
    test_width_conversion_classes();
    test_scanset_width_boundary_edges();
    test_char_string_nul_boundary_edges();
    test_mixed_count_position_edges();
    test_length_secure_boundary_edges();
    test_suppressed_nonzero_literal_edges();
    test_nonzero_count_prefix_edges();
    test_bounded_nul_control_edges();
    test_character_classes();
    test_width_overflow();
    test_integer_overflow_boundaries();
    test_integer_exact_end();
    test_legacy_lexical();
    test_literal_edges();
    test_integer_overflow();
    test_scanset_edges();
    test_zero_width();
    test_character_encoding();
    test_scanset_prefixes();
    test_scanset_conversion_edges();
    test_float_type_letters();
    test_integer_size_prefixes();
    test_count_input_end();
    test_integer_prefix_combinations();
    test_w_prefix_integer_width();
    test_legacy_integer_prefixes();
    test_string_width_prefixes();
    test_char_width_prefixes();
    test_char3_width_prefixes();
    test_char_edges();
    test_float_prefixes();
    test_count_prefixes();
    test_int_prefixes();
    test_mbs_conversion();
}
