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
typedef int (CDECL *SNSSCANF8)(const char *, size_t, const char *, ...);
typedef int (CDECL *SNSSCANFW)(const wchar_t *, size_t, const wchar_t *, ...);
static SSCANF8 psscanf_s;
static SSCANFW pswscanf_s;
static SNSSCANF8 psnscanf_s;
static SNSSCANFW psnwscanf_s;

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("sscanf_s",psscanf_s);G("swscanf_s",pswscanf_s);
    G("_snscanf_s",psnscanf_s);G("_snwscanf_s",psnwscanf_s);
#undef G
    return psscanf_s && pswscanf_s && psnscanf_s && psnwscanf_s;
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
    float f;
    double g;
    char bounded8[4] = {'1','2','9','\0'};
    wchar_t boundedw[4] = {L'1',L'2',L'9',L'\0'};
    char embed8[7] = {'a','b','c','\0','X','Y','\0'};
    wchar_t embedw[7] = {L'a',L'b',L'c',L'\0',L'X',L'Y',L'\0'};
    char floatnul8[6] = {'1','.','5','\0','X','\0'};
    wchar_t floatnulw[6] = {L'1',L'.',L'5',L'\0',L'X',L'\0'};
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
    fill8(d); errno=0; r=psscanf_s("x", "%2c", d, (unsigned)8); e=errno;
    ok(r == 1, "n-charpartial ret=%d\n", r); ok(e == 0, "n-charpartial errno=%d\n", e); shape8("n-charpartial",d);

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
    fillw(w); errno=0; r=pswscanf_s(L"x", L"%2c", w, (unsigned)8); e=errno;
    ok(r == 1, "w-charpartial ret=%d\n", r); ok(e == 0, "w-charpartial errno=%d\n", e); shapew("w-charpartial",w);
    fillw(w); errno=0; r=pswscanf_s(L"abcd", L"%[abc]", w, (unsigned)4); e=errno;
    ok(r == 1, "w-setexact ret=%d\n", r); ok(e == 0, "w-setexact errno=%d\n", e); ok(!wcscmp(w,L"abc"), "w-setexact differs\n"); shapew("w-setexact",w);
    fillw(w); errno=0; r=pswscanf_s(L"abcd", L"%[abc]", w, (unsigned)3); e=errno;
    ok(r == 0, "w-setshort ret=%d\n", r); ok(e == ENOMEM, "w-setshort errno=%d\n", e); shapew("w-setshort",w);


    x=y=0; errno=0; r=psnscanf_s("12 34",2,"%d %d",&x,&y); e=errno;
    ok(r == 1, "ln-cut ret=%d\n", r); ok(e == 0, "ln-cut errno=%d\n", e); ok(x == 12 && y == 0, "ln-cut values=%d,%d\n", x, y);
    x=y=0; errno=0; r=psnscanf_s("12 34",5,"%d %d",&x,&y); e=errno;
    ok(r == 2, "ln-exact ret=%d\n", r); ok(e == 0, "ln-exact errno=%d\n", e); ok(x == 12 && y == 34, "ln-exact values=%d,%d\n", x, y);
    x=0; errno=0; r=psnscanf_s(bounded8,2,"%d",&x); e=errno;
    ok(r == 1, "ln-bounded ret=%d\n", r); ok(e == 0, "ln-bounded errno=%d\n", e); ok(x == 12, "ln-bounded x=%d\n", x);
    x=0; errno=0; r=psnscanf_s(bounded8,3,"%d",&x); e=errno;
    ok(r == 1, "ln-boundedfull ret=%d\n", r); ok(e == 0, "ln-boundedfull errno=%d\n", e); ok(x == 129, "ln-boundedfull x=%d\n", x);
    fill8(d); errno=0; r=psnscanf_s("abcdef",2,"%s",d,(unsigned)8); e=errno;
    ok(r == 1, "ln-strcut ret=%d\n", r); ok(e == 0, "ln-strcut errno=%d\n", e); ok(!strcmp(d,"ab"), "ln-strcut out=%s\n", d); shape8("ln-strcut",d);
    fill8(d); errno=0; r=psnscanf_s(embed8,5,"%s",d,(unsigned)8); e=errno;
    ok(r == 1, "ln-embed ret=%d\n", r); ok(e == 0, "ln-embed errno=%d\n", e);
    ok((unsigned char)d[0] == 'a' && (unsigned char)d[1] == 'b' && (unsigned char)d[2] == 'c' &&
       (unsigned char)d[3] == 0 && (unsigned char)d[4] == 'X' && (unsigned char)d[5] == 0,
       "ln-embed bytes differ\n"); shape8("ln-embed",d);
    fill8(d); errno=0; r=psnscanf_s(embed8 + 3,1,"%c",d,(unsigned)8); e=errno;
    ok(r == 1, "ln-charnul ret=%d\n", r); ok(e == 0, "ln-charnul errno=%d\n", e);
    ok((unsigned char)d[0] == 0, "ln-charnul byte=%02x\n", (unsigned char)d[0]); shape8("ln-charnul",d);
    x=7; errno=0; r=psnscanf_s("",1,"%d",&x); e=errno;
    ok(r == 0, "ln-empty ret=%d\n", r); ok(e == 0, "ln-empty errno=%d\n", e); ok(x == 7, "ln-empty x=%d\n", x);

    f=0; g=0; errno=0; r=psscanf_s("1.5 -2.25", "%f %lf", &f, &g); e=errno;
    ok(r == 2, "n-float ret=%d\n", r); ok(e == 0, "n-float errno=%d\n", e); ok(f == 1.5f && g == -2.25, "n-float values=%f,%f\n", f, g);
    f=0; errno=0; r=psscanf_s("1e3", "%f", &f); e=errno;
    ok(r == 1, "n-exp ret=%d\n", r); ok(e == 0, "n-exp errno=%d\n", e); ok(f == 1000.0f, "n-exp value=%f\n", f);
    f=9; errno=0; r=psscanf_s("abc", "%f", &f); e=errno;
    ok(r == 0, "n-floatbad ret=%d\n", r); ok(e == 0, "n-floatbad errno=%d\n", e); ok(f == 9, "n-floatbad value=%f\n", f);
    f=0; errno=0; r=psscanf_s("1e2", "%f", &f); e=errno;
    ok(r == 1, "n-floatexp ret=%d\n", r); ok(e == 0, "n-floatexp errno=%d\n", e); ok(f == 100.0f, "n-floatexp f=%f\n", f);
    f=0; errno=0; r=psscanf_s(".5", "%f", &f); e=errno;
    ok(r == 1, "n-floatdotlead ret=%d\n", r); ok(e == 0, "n-floatdotlead errno=%d\n", e); ok(f == 0.5f, "n-floatdotlead f=%f\n", f);
    f=0; errno=0; r=psscanf_s("1.", "%f", &f); e=errno;
    ok(r == 1, "n-floatdottrail ret=%d\n", r); ok(e == 0, "n-floatdottrail errno=%d\n", e); ok(f == 1.0f, "n-floatdottrail f=%f\n", f);
    f=7; fill8(d); errno=0; r=psscanf_s("1ex", "%f%c", &f, d, (unsigned)1); e=errno;
    ok(r == 2, "n-floatexpshort ret=%d\n", r); ok(e == 0, "n-floatexpshort errno=%d\n", e); ok(f == 1.0f, "n-floatexpshort f=%f\n", f); shape8("n-floatexpshort",d);
    f=7; fill8(d); errno=0; r=psscanf_s("1e+x", "%f%c", &f, d, (unsigned)1); e=errno;
    ok(r == 2, "n-floatexpsign ret=%d\n", r); ok(e == 0, "n-floatexpsign errno=%d\n", e); ok(f == 1.0f, "n-floatexpsign f=%f\n", f); shape8("n-floatexpsign",d);
    f=0; errno=0; r=psscanf_s("1e", "%f", &f); e=errno;
    ok(r == 1, "n-floatexpend ret=%d\n", r); ok(e == 0, "n-floatexpend errno=%d\n", e); ok(f == 1.0f, "n-floatexpend f=%f\n", f);
    f=0; errno=0; r=psscanf_s("1e+", "%f", &f); e=errno;
    ok(r == 1, "n-floatexpsignend ret=%d\n", r); ok(e == 0, "n-floatexpsignend errno=%d\n", e); ok(f == 1.0f, "n-floatexpsignend f=%f\n", f);
    f=7; fill8(d); errno=0; r=psscanf_s("1.2e4", "%4f%c", &f, d, (unsigned)1); e=errno;
    ok(r == 2, "n-floatwidthx ret=%d\n", r); ok(e == 0, "n-floatwidthx errno=%d\n", e); ok(f == 1.2f, "n-floatwidthx f=%f\n", f); shape8("n-floatwidthx",d);

    x=y=0; errno=0; r=psnwscanf_s(L"12 34",2,L"%d %d",&x,&y); e=errno;
    ok(r == 1, "lw-cut ret=%d\n", r); ok(e == 0, "lw-cut errno=%d\n", e); ok(x == 12 && y == 0, "lw-cut values=%d,%d\n", x, y);
    x=y=0; errno=0; r=psnwscanf_s(L"12 34",5,L"%d %d",&x,&y); e=errno;
    ok(r == 2, "lw-exact ret=%d\n", r); ok(e == 0, "lw-exact errno=%d\n", e); ok(x == 12 && y == 34, "lw-exact values=%d,%d\n", x, y);
    x=0; errno=0; r=psnwscanf_s(boundedw,2,L"%d",&x); e=errno;
    ok(r == 1, "lw-bounded ret=%d\n", r); ok(e == 0, "lw-bounded errno=%d\n", e); ok(x == 12, "lw-bounded x=%d\n", x);
    x=0; errno=0; r=psnwscanf_s(boundedw,3,L"%d",&x); e=errno;
    ok(r == 1, "lw-boundedfull ret=%d\n", r); ok(e == 0, "lw-boundedfull errno=%d\n", e); ok(x == 129, "lw-boundedfull x=%d\n", x);
    fillw(w); errno=0; r=psnwscanf_s(L"abcdef",2,L"%s",w,(unsigned)8); e=errno;
    ok(r == 1, "lw-strcut ret=%d\n", r); ok(e == 0, "lw-strcut errno=%d\n", e); ok(!wcscmp(w,L"ab"), "lw-strcut differs\n"); shapew("lw-strcut",w);
    fillw(w); errno=0; r=psnwscanf_s(embedw,5,L"%s",w,(unsigned)8); e=errno;
    ok(r == 1, "lw-embed ret=%d\n", r); ok(e == 0, "lw-embed errno=%d\n", e);
    ok(w[0] == L'a' && w[1] == L'b' && w[2] == L'c' && w[3] == 0 && w[4] == L'X' && w[5] == 0,
       "lw-embed bytes differ\n"); shapew("lw-embed",w);
    fillw(w); errno=0; r=psnwscanf_s(embedw + 3,1,L"%c",w,(unsigned)8); e=errno;
    ok(r == 1, "lw-charnul ret=%d\n", r); ok(e == 0, "lw-charnul errno=%d\n", e);
    ok(w[0] == 0, "lw-charnul byte=%04x\n", w[0]); shapew("lw-charnul",w);
    x=7; errno=0; r=psnwscanf_s(L"",1,L"%d",&x); e=errno;
    ok(r == 0, "lw-empty ret=%d\n", r); ok(e == 0, "lw-empty errno=%d\n", e); ok(x == 7, "lw-empty x=%d\n", x);

    f=0; g=0; errno=0; r=pswscanf_s(L"1.5 -2.25", L"%f %lf", &f, &g); e=errno;
    ok(r == 2, "w-float ret=%d\n", r); ok(e == 0, "w-float errno=%d\n", e); ok(f == 1.5f && g == -2.25, "w-float values=%f,%f\n", f, g);
    f=7; fillw(w); errno=0; r=pswscanf_s(L"1e+x", L"%f%c", &f, w, (unsigned)1); e=errno;
    ok(r == 2, "w-floatexpsign ret=%d\n", r); ok(e == 0, "w-floatexpsign errno=%d\n", e); ok(f == 1.0f, "w-floatexpsign f=%f\n", f); shapew("w-floatexpsign",w);
    f=9; errno=0; r=pswscanf_s(L"abc", L"%f", &f); e=errno;
    ok(r == 0, "w-floatbad ret=%d\n", r); ok(e == 0, "w-floatbad errno=%d\n", e); ok(f == 9, "w-floatbad value=%f\n", f);

    x=7; errno=0; r=psnscanf_s("1",0,"%d",&x); e=errno;
    ok(r == EOF, "ln-zero ret=%d\n", r); ok(e == 0, "ln-zero errno=%d\n", e); ok(x == 7, "ln-zero x=%d\n", x);
    x=7; errno=0; r=psnwscanf_s(L"1",0,L"%d",&x); e=errno;
    ok(r == 0, "lw-zero ret=%d\n", r); ok(e == 0, "lw-zero errno=%d\n", e); ok(x == 7, "lw-zero x=%d\n", x);
    f=7; fill8(d); errno=0; r=psnscanf_s("1.5x",3,"%f%c",&f,d,(unsigned)1); e=errno;
    ok(r == 1, "ln-floatlen ret=%d\n", r); ok(e == 0, "ln-floatlen errno=%d\n", e); ok(f == 1.5f, "ln-floatlen f=%f\n", f); shape8("ln-floatlen",d);
    f=7; fill8(d); errno=0; r=psnscanf_s("1.5x",4,"%3f%c",&f,d,(unsigned)1); e=errno;
    ok(r == 2, "ln-floatwidth ret=%d\n", r); ok(e == 0, "ln-floatwidth errno=%d\n", e); ok(f == 1.5f, "ln-floatwidth f=%f\n", f); shape8("ln-floatwidth",d);
    f=7; fillw(w); errno=0; r=psnwscanf_s(L"1.5x",3,L"%f%c",&f,w,(unsigned)1); e=errno;
    ok(r == 1, "lw-floatlen ret=%d\n", r); ok(e == 0, "lw-floatlen errno=%d\n", e); ok(f == 1.5f, "lw-floatlen f=%f\n", f); shapew("lw-floatlen",w);
    f=7; x=0; fill8(d); errno=0; r=psscanf_s("1.5x","%f%n%c",&f,&x,d,(unsigned)1); e=errno;
    ok(r == 2, "n-floatcount ret=%d\n", r); ok(e == 0, "n-floatcount errno=%d\n", e); ok(f == 1.5f && x == 3, "n-floatcount values=%f,%d\n", f, x); shape8("n-floatcount",d);
    f=7; x=0; fill8(d); errno=0; r=psscanf_s("1.5x","%3f%n%c",&f,&x,d,(unsigned)1); e=errno;
    ok(r == 2, "n-floatcountwidth ret=%d\n", r); ok(e == 0, "n-floatcountwidth errno=%d\n", e); ok(f == 1.5f && x == 3, "n-floatcountwidth values=%f,%d\n", f, x); shape8("n-floatcountwidth",d);
    f=7; x=0; errno=0; r=psnscanf_s("1.5",3,"%f%n",&f,&x); e=errno;
    ok(r == 1, "ln-floatcount ret=%d\n", r); ok(e == 0, "ln-floatcount errno=%d\n", e); ok(f == 1.5f && x == 3, "ln-floatcount values=%f,%d\n", f, x);
    f=7; fill8(d); errno=0; r=psnscanf_s(floatnul8,5,"%f%c",&f,d,(unsigned)1); e=errno;
    ok(r == 2, "ln-floatnul ret=%d\n", r); ok(e == 0, "ln-floatnul errno=%d\n", e); ok(f == 1.5f, "ln-floatnul f=%f\n", f); shape8("ln-floatnul",d);
    f=7; fillw(w); errno=0; r=psnwscanf_s(floatnulw,5,L"%f%c",&f,w,(unsigned)1); e=errno;
    ok(r == 2, "lw-floatnul ret=%d\n", r); ok(e == 0, "lw-floatnul errno=%d\n", e); ok(f == 1.5f, "lw-floatnul f=%f\n", f); shapew("lw-floatnul",w);
    x=7; errno=0; r=psnscanf_s("1",1,NULL,&x); e=errno;
    ok(r == EOF, "ln-nullfmt ret=%d\n", r); ok(e == EINVAL, "ln-nullfmt errno=%d\n", e); ok(x == 7, "ln-nullfmt x=%d\n", x);
    x=7; errno=0; r=psnwscanf_s(L"1",1,NULL,&x); e=errno;
    ok(r == EOF, "lw-nullfmt ret=%d\n", r); ok(e == EINVAL, "lw-nullfmt errno=%d\n", e); ok(x == 7, "lw-nullfmt x=%d\n", x);

    x=7; errno=0; r=psscanf_s("1", NULL, &x); e=errno;
    ok(r == -1, "n-nullfmt ret=%d\n", r); ok(e == EINVAL, "n-nullfmt errno=%d\n", e); ok(x == 7, "n-nullfmt x=%d\n", x);
    x=7; errno=0; r=pswscanf_s(L"1", NULL, &x); e=errno;
    ok(r == -1, "w-nullfmt ret=%d\n", r); ok(e == EINVAL, "w-nullfmt errno=%d\n", e); ok(x == 7, "w-nullfmt x=%d\n", x);
}
