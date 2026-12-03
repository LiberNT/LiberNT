/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure formatted input functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *SSCANF8)(const char *, const char *, ...);
typedef int (CDECL *SSCANFW)(const wchar_t *, const wchar_t *, ...);
static SSCANF8 psscanf_s;
static SSCANFW pswscanf_s;

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("sscanf_s",psscanf_s);G("swscanf_s",pswscanf_s);
#undef G
    return psscanf_s && pswscanf_s;
}

static void fill8(char *d) { memset(d, 0x5a, 16); }
static void fillw(wchar_t *d) { int i; for(i=0;i<16;i++) d[i]=0x5a5a; }
static void shape8(const char *tag, const char *d)
{
    printf("%s bytes=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x\n", tag,
       (unsigned char)d[0],(unsigned char)d[1],(unsigned char)d[2],(unsigned char)d[3],
       (unsigned char)d[4],(unsigned char)d[5],(unsigned char)d[6],(unsigned char)d[7]);
}
static void shapew(const char *tag, const wchar_t *d)
{
    printf("%s bytes=%04x,%04x,%04x,%04x,%04x,%04x\n", tag, d[0],d[1],d[2],d[3],d[4],d[5]);
}

START_TEST(secure_scanf)
{
    char d[16];
    wchar_t w[16];
    int x, y, r, e;
    unsigned ux;
    if (!load()) { skip("secure scanf exports missing\n"); return; }

    errno=0; x=7; r=psscanf_s("", "%d", &x); e=errno;
    ok(r == EOF, "n-empty ret=%d\n", r); ok(e == 0, "n-empty errno=%d\n", e); ok(x == 7, "n-empty x=%d\n", x);
    errno=0; x=7; r=psscanf_s("abc", "%d", &x); e=errno;
    ok(r == 0, "n-mismatch ret=%d\n", r); ok(e == 0, "n-mismatch errno=%d\n", e); ok(x == 7, "n-mismatch x=%d\n", x);
    errno=0; x=y=0; ux=0; r=psscanf_s("  -123 0x1f 077", "%d %x %i", &x, &ux, &y); e=errno;
    ok(r == 3, "n-int ret=%d\n", r); ok(e == 0, "n-int errno=%d\n", e);
    ok(x == -123, "n-int x=%d\n", x); ok(ux == 31, "n-int ux=%u\n", ux); ok(y == 63, "n-int y=%d\n", y);
    errno=0; x=y=0; r=psscanf_s("12,34", "%d,%d", &x, &y); e=errno;
    ok(r == 2, "n-lit ret=%d\n", r); ok(e == 0, "n-lit errno=%d\n", e); ok(x == 12 && y == 34, "n-lit values=%d,%d\n", x, y);
    errno=0; x=y=0; r=psscanf_s("12x34", "%d,%d", &x, &y); e=errno;
    ok(r == 1, "n-litmiss ret=%d\n", r); ok(e == 0, "n-litmiss errno=%d\n", e); ok(x == 12 && y == 0, "n-litmiss values=%d,%d\n", x, y);

    fill8(d); errno=0; r=psscanf_s("abc def", "%s", d, (unsigned)8); e=errno;
    ok(r == 1, "n-str ret=%d\n", r); ok(e == 0, "n-str errno=%d\n", e); ok(!strcmp(d,"abc"), "n-str out=%s\n", d); shape8("n-str",d);
    fill8(d); errno=0; r=psscanf_s("abc def", "%s", d, (unsigned)4); e=errno;
    ok(r == 1, "n-strexact ret=%d\n", r); ok(e == 0, "n-strexact errno=%d\n", e); ok(!strcmp(d,"abc"), "n-strexact out=%s\n", d); shape8("n-strexact",d);
    fill8(d); errno=0; r=psscanf_s("abc def", "%s", d, (unsigned)3); e=errno;
    ok(r == 0, "n-strshort ret=%d\n", r); ok(e == ENOMEM, "n-strshort errno=%d\n", e); shape8("n-strshort",d);
    fill8(d); errno=0; r=psscanf_s("abcdef", "%2s", d, (unsigned)8); e=errno;
    ok(r == 1, "n-strwidth ret=%d\n", r); ok(e == 0, "n-strwidth errno=%d\n", e); ok(!strcmp(d,"ab"), "n-strwidth out=%s\n", d); shape8("n-strwidth",d);
    fill8(d); errno=0; r=psscanf_s("abcdef", "%4s", d, (unsigned)3); e=errno;
    ok(r == 0, "n-strwidthshort ret=%d\n", r); ok(e == ENOMEM, "n-strwidthshort errno=%d\n", e); shape8("n-strwidthshort",d);
    fill8(d); errno=0; r=psscanf_s("abc", "%s", d, (unsigned)1); e=errno;
    ok(r == 0, "n-strsize1 ret=%d\n", r); ok(e == ENOMEM, "n-strsize1 errno=%d\n", e); shape8("n-strsize1",d);
    fill8(d); errno=0; r=psscanf_s("abc", "%s", d, (unsigned)0); e=errno;
    ok(r == 0, "n-strsize0 ret=%d\n", r); ok(e == ENOMEM, "n-strsize0 errno=%d\n", e); shape8("n-strsize0",d);
    fill8(d); errno=0; r=psscanf_s("", "%s", d, (unsigned)8); e=errno;
    ok(r == EOF, "n-streof ret=%d\n", r); ok(e == 0, "n-streof errno=%d\n", e); shape8("n-streof",d);

    fill8(d); errno=0; r=psscanf_s("x", "%c", d, (unsigned)1); e=errno;
    ok(r == 1, "n-char ret=%d\n", r); ok(e == 0, "n-char errno=%d\n", e); shape8("n-char",d);
    fill8(d); errno=0; r=psscanf_s("wxyz", "%4c", d, (unsigned)4); e=errno;
    ok(r == 1, "n-char4 ret=%d\n", r); ok(e == 0, "n-char4 errno=%d\n", e); shape8("n-char4",d);
    fill8(d); errno=0; r=psscanf_s("wxyz", "%4c", d, (unsigned)3); e=errno;
    ok(r == 0, "n-charshort ret=%d\n", r); ok(e == ENOMEM, "n-charshort errno=%d\n", e); shape8("n-charshort",d);

    fill8(d); errno=0; r=psscanf_s("abcd", "%[abc]", d, (unsigned)8); e=errno;
    ok(r == 1, "n-set ret=%d\n", r); ok(e == 0, "n-set errno=%d\n", e); ok(!strcmp(d,"abc"), "n-set out=%s\n", d); shape8("n-set",d);
    fill8(d); errno=0; r=psscanf_s("abcd", "%[abc]", d, (unsigned)4); e=errno;
    ok(r == 1, "n-setexact ret=%d\n", r); ok(e == 0, "n-setexact errno=%d\n", e); ok(!strcmp(d,"abc"), "n-setexact out=%s\n", d); shape8("n-setexact",d);
    fill8(d); errno=0; r=psscanf_s("abcd", "%[abc]", d, (unsigned)3); e=errno;
    ok(r == 0, "n-setshort ret=%d\n", r); ok(e == ENOMEM, "n-setshort errno=%d\n", e); shape8("n-setshort",d);
    fill8(d); errno=0; r=psscanf_s("abc,def", "%[^,]", d, (unsigned)8); e=errno;
    ok(r == 1, "n-setinv ret=%d\n", r); ok(e == 0, "n-setinv errno=%d\n", e); ok(!strcmp(d,"abc"), "n-setinv out=%s\n", d); shape8("n-setinv",d);

    x=0; errno=0; r=psscanf_s("abc 12", "%*s %d", &x); e=errno;
    ok(r == 1, "n-suppress ret=%d\n", r); ok(e == 0, "n-suppress errno=%d\n", e); ok(x == 12, "n-suppress x=%d\n", x);
    fill8(d); x=0; errno=0; r=psscanf_s("12 abc", "%d %s", &x, d, (unsigned)3); e=errno;
    ok(r == 1, "n-partial ret=%d\n", r); ok(e == ENOMEM, "n-partial errno=%d\n", e); ok(x == 12, "n-partial x=%d\n", x); shape8("n-partial",d);

    errno=0; x=7; r=pswscanf_s(L"", L"%d", &x); e=errno;
    ok(r == 0, "w-empty ret=%d\n", r); ok(e == 0, "w-empty errno=%d\n", e); ok(x == 7, "w-empty x=%d\n", x);
    errno=0; x=y=0; ux=0; r=pswscanf_s(L"  -123 0x1f 077", L"%d %x %i", &x, &ux, &y); e=errno;
    ok(r == 3, "w-int ret=%d\n", r); ok(e == 0, "w-int errno=%d\n", e);
    ok(x == -123, "w-int x=%d\n", x); ok(ux == 31, "w-int ux=%u\n", ux); ok(y == 63, "w-int y=%d\n", y);
    fillw(w); errno=0; r=pswscanf_s(L"abc def", L"%s", w, (unsigned)8); e=errno;
    ok(r == 1, "w-str ret=%d\n", r); ok(e == 0, "w-str errno=%d\n", e); ok(!wcscmp(w,L"abc"), "w-str differs\n"); shapew("w-str",w);
    fillw(w); errno=0; r=pswscanf_s(L"abc def", L"%s", w, (unsigned)4); e=errno;
    ok(r == 1, "w-strexact ret=%d\n", r); ok(e == 0, "w-strexact errno=%d\n", e); ok(!wcscmp(w,L"abc"), "w-strexact differs\n"); shapew("w-strexact",w);
    fillw(w); errno=0; r=pswscanf_s(L"abc def", L"%s", w, (unsigned)3); e=errno;
    ok(r == 0, "w-strshort ret=%d\n", r); ok(e == ENOMEM, "w-strshort errno=%d\n", e); shapew("w-strshort",w);
    fillw(w); errno=0; r=pswscanf_s(L"abcdef", L"%2s", w, (unsigned)8); e=errno;
    ok(r == 1, "w-strwidth ret=%d\n", r); ok(e == 0, "w-strwidth errno=%d\n", e); ok(!wcscmp(w,L"ab"), "w-strwidth differs\n"); shapew("w-strwidth",w);
    fillw(w); errno=0; r=pswscanf_s(L"wxyz", L"%4c", w, (unsigned)4); e=errno;
    ok(r == 1, "w-char4 ret=%d\n", r); ok(e == 0, "w-char4 errno=%d\n", e); shapew("w-char4",w);
    fillw(w); errno=0; r=pswscanf_s(L"wxyz", L"%4c", w, (unsigned)3); e=errno;
    ok(r == 0, "w-charshort ret=%d\n", r); ok(e == ENOMEM, "w-charshort errno=%d\n", e); shapew("w-charshort",w);
    fillw(w); errno=0; r=pswscanf_s(L"abcd", L"%[abc]", w, (unsigned)4); e=errno;
    ok(r == 1, "w-setexact ret=%d\n", r); ok(e == 0, "w-setexact errno=%d\n", e); ok(!wcscmp(w,L"abc"), "w-setexact differs\n"); shapew("w-setexact",w);
    fillw(w); errno=0; r=pswscanf_s(L"abcd", L"%[abc]", w, (unsigned)3); e=errno;
    ok(r == 0, "w-setshort ret=%d\n", r); ok(e == ENOMEM, "w-setshort errno=%d\n", e); shapew("w-setshort",w);

    x=7; errno=0; r=psscanf_s("1", NULL, &x); e=errno;
    ok(r == -1, "n-nullfmt ret=%d\n", r); ok(e == EINVAL, "n-nullfmt errno=%d\n", e); ok(x == 7, "n-nullfmt x=%d\n", x);
    x=7; errno=0; r=pswscanf_s(L"1", NULL, &x); e=errno;
    ok(r == -1, "w-nullfmt ret=%d\n", r); ok(e == EINVAL, "w-nullfmt errno=%d\n", e); ok(x == 7, "w-nullfmt x=%d\n", x);
}
