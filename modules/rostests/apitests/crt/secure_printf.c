/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure formatted output functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *SPRINTF8)(char *, size_t, const char *, ...);
typedef int (CDECL *SPRINTFW)(wchar_t *, size_t, const wchar_t *, ...);
typedef int (CDECL *SNPRINTF8)(char *, size_t, size_t, const char *, ...);
typedef int (CDECL *SNPRINTFW)(wchar_t *, size_t, size_t, const wchar_t *, ...);
static SPRINTF8 psprintf_s;
static SPRINTFW pswprintf_s;
static SNPRINTF8 psnprintf_s;
static SNPRINTFW psnwprintf_s;

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("sprintf_s",psprintf_s);G("swprintf_s",pswprintf_s);
    G("_snprintf_s",psnprintf_s);G("_snwprintf_s",psnwprintf_s);
#undef G
    return psprintf_s && pswprintf_s && psnprintf_s && psnwprintf_s;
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
START_TEST(secure_printf)
{
    char d[16];
    wchar_t w[16];
    int r, e;
    if (!load()) { skip("secure printf exports missing\n"); return; }

    fill8(d); errno=0; r=psprintf_s(d,16,"ab%d",12); e=errno;
    ok(r == 4, "8-basic ret=%d\n", r); ok(e == 0, "8-basic errno=%d\n", e); ok(!strcmp(d,"ab12"), "8-basic out=%s\n", d); shape8("8-basic",d);
    fill8(d); errno=0; r=psprintf_s(d,5,"ab%d",12); e=errno;
    ok(r == 4, "8-exact ret=%d\n", r); ok(e == 0, "8-exact errno=%d\n", e); ok(!strcmp(d,"ab12"), "8-exact out=%s\n", d); shape8("8-exact",d);
    fill8(d); errno=0; r=psprintf_s(d,4,"ab%d",12); e=errno;
    ok(r == -1, "8-short ret=%d\n", r); ok(e == ERANGE, "8-short errno=%d\n", e); shape8("8-short",d);
    fill8(d); errno=0; r=psprintf_s(d,0,"ab%d",12); e=errno;
    ok(r == -1, "8-zero ret=%d\n", r); ok(e == EINVAL, "8-zero errno=%d\n", e); shape8("8-zero",d);
    fill8(d); errno=0; r=psprintf_s(d,16,NULL,12); e=errno;
    ok(r == -1, "8-nullfmt ret=%d\n", r); ok(e == EINVAL, "8-nullfmt errno=%d\n", e); shape8("8-nullfmt",d);
    fill8(d); errno=0; r=psprintf_s(d,16,"x%sy",(char *)NULL); e=errno;
    ok(r == 8, "8-nullarg ret=%d\n", r); ok(e == 0, "8-nullarg errno=%d\n", e); ok(!strcmp(d,"x(null)y"), "8-nullarg out=%s\n", d); shape8("8-nullarg",d);
    fill8(d); errno=0; r=psprintf_s(d,16,"abc%",12); e=errno;
    ok(r == -1, "8-badfmt ret=%d\n", r); ok(e == EINVAL, "8-badfmt errno=%d\n", e); shape8("8-badfmt",d);

    errno=0; r=psnprintf_s(NULL,0,0,"ab%d",12); e=errno;
    ok(r == 0, "n-nullquery ret=%d\n", r); ok(e == 0, "n-nullquery errno=%d\n", e);
    errno=0; r=psnprintf_s(NULL,0,0,NULL); e=errno;
    ok(r == -1, "n-nullquery-nullfmt ret=%d\n", r); ok(e == EINVAL, "n-nullquery-nullfmt errno=%d\n", e);
    errno=0; r=psnprintf_s(NULL,1,0,"ab%d",12); e=errno;
    ok(r == -1, "n-nullsize ret=%d\n", r); ok(e == EINVAL, "n-nullsize errno=%d\n", e);
    errno=0; r=psnprintf_s(NULL,0,1,"ab%d",12); e=errno;
    ok(r == -1, "n-nullcount ret=%d\n", r); ok(e == EINVAL, "n-nullcount errno=%d\n", e);
    fill8(d); errno=0; r=psnprintf_s(d,0,0,"ab%d",12); e=errno;
    ok(r == -1, "n-zero ret=%d\n", r); ok(e == EINVAL, "n-zero errno=%d\n", e); shape8("n-zero",d);
    fill8(d); errno=0; r=psnprintf_s(d,16,0,"ab%d",12); e=errno;
    ok(r == -1, "n-count0 ret=%d\n", r); ok(e == ERANGE, "n-count0 errno=%d\n", e); shape8("n-count0",d);
    fill8(d); errno=0; r=psnprintf_s(d,4,2,"ab%d",12); e=errno;
    ok(r == -1, "n-count2 ret=%d\n", r); ok(e == ERANGE, "n-count2 errno=%d\n", e); shape8("n-count2",d);
    fill8(d); errno=0; r=psnprintf_s(d,4,_TRUNCATE,"ab%d",12); e=errno;
    ok(r == -1, "n-trunc ret=%d\n", r); ok(e == ERANGE, "n-trunc errno=%d\n", e); shape8("n-trunc",d);
    fill8(d); errno=0; r=psnprintf_s(d,5,_TRUNCATE,"ab%d",12); e=errno;
    ok(r == 4, "n-truncfit ret=%d\n", r); ok(e == 0, "n-truncfit errno=%d\n", e); shape8("n-truncfit",d);
    fill8(d); errno=0; r=psnprintf_s(d,4,2,"a%d",2); e=errno;
    ok(r == 2, "n-countfit ret=%d\n", r); ok(e == 0, "n-countfit errno=%d\n", e); ok(!strcmp(d,"a2"), "n-countfit out=%s\n", d); shape8("n-countfit",d);
    fill8(d); errno=0; r=psnprintf_s(d,5,5,"ab%d",12); e=errno;
    ok(r == 4, "n-counteqfit ret=%d\n", r); ok(e == 0, "n-counteqfit errno=%d\n", e); ok(!strcmp(d,"ab12"), "n-counteqfit out=%s\n", d); shape8("n-counteqfit",d);
    fill8(d); errno=0; r=psnprintf_s(d,4,4,"ab%d",12); e=errno;
    ok(r == -1, "n-counteqfull ret=%d\n", r); ok(e == ERANGE, "n-counteqfull errno=%d\n", e); shape8("n-counteqfull",d);
    fill8(d); errno=0; r=psnprintf_s(d,5,8,"ab%d",12); e=errno;
    ok(r == 4, "n-countgtfit ret=%d\n", r); ok(e == 0, "n-countgtfit errno=%d\n", e); ok(!strcmp(d,"ab12"), "n-countgtfit out=%s\n", d); shape8("n-countgtfit",d);
    fill8(d); errno=0; r=psnprintf_s(d,4,8,"ab%d",12); e=errno;
    ok(r == -1, "n-countgtfull ret=%d\n", r); ok(e == ERANGE, "n-countgtfull errno=%d\n", e); shape8("n-countgtfull",d);

    fillw(w); errno=0; r=pswprintf_s(w,16,L"ab%d",12); e=errno;
    ok(r == 4, "w-basic ret=%d\n", r); ok(e == 0, "w-basic errno=%d\n", e); ok(!wcscmp(w,L"ab12"), "w-basic differs\n");
    fillw(w); errno=0; r=pswprintf_s(w,5,L"ab%d",12); e=errno;
    ok(r == 4, "w-exact ret=%d\n", r); ok(e == 0, "w-exact errno=%d\n", e); ok(!wcscmp(w,L"ab12"), "w-exact differs\n");
    fillw(w); errno=0; r=pswprintf_s(w,4,L"ab%d",12); e=errno;
    ok(r == -1, "w-short ret=%d\n", r); ok(e == ERANGE, "w-short errno=%d\n", e);
    printf("w-short bytes=%04x,%04x,%04x,%04x,%04x,%04x\n", w[0],w[1],w[2],w[3],w[4],w[5]);
    fillw(w); errno=0; r=pswprintf_s(w,0,L"ab%d",12); e=errno;
    ok(r == -1, "w-zero ret=%d\n", r); ok(e == EINVAL, "w-zero errno=%d\n", e);
    printf("w-zero bytes=%04x,%04x,%04x\n", w[0],w[1],w[2]);
    fillw(w); errno=0; r=pswprintf_s(w,16,NULL,12); e=errno;
    ok(r == -1, "w-nullfmt ret=%d\n", r); ok(e == EINVAL, "w-nullfmt errno=%d\n", e);
    printf("w-nullfmt bytes=%04x,%04x,%04x\n", w[0],w[1],w[2]);
    fillw(w); errno=0; r=pswprintf_s(w,16,L"x%sy",(char *)NULL); e=errno;
    ok(r == 8, "w-nullarg ret=%d\n", r); ok(e == 0, "w-nullarg errno=%d\n", e); ok(!wcscmp(w,L"x(null)y"), "w-nullarg differs\n");
    fillw(w); errno=0; r=pswprintf_s(w,16,L"abc%",12); e=errno;
    ok(r == -1, "w-badfmt ret=%d\n", r); ok(e == EINVAL, "w-badfmt errno=%d\n", e);
    printf("w-badfmt bytes=%04x,%04x,%04x\n", w[0],w[1],w[2]);

    errno=0; r=psnwprintf_s(NULL,0,0,L"ab%d",12); e=errno;
    ok(r == 0, "wn-nullquery ret=%d\n", r); ok(e == 0, "wn-nullquery errno=%d\n", e);
    fillw(w); errno=0; r=psnwprintf_s(w,16,0,L"ab%d",12); e=errno;
    ok(r == -1, "wn-count0 ret=%d\n", r); ok(e == 0, "wn-count0 errno=%d\n", e); shapew("wn-count0",w);
    fillw(w); errno=0; r=psnwprintf_s(w,4,2,L"ab%d",12); e=errno;
    ok(r == -1, "wn-count2 ret=%d\n", r); ok(e == 0, "wn-count2 errno=%d\n", e); shapew("wn-count2",w);
    fillw(w); errno=0; r=psnwprintf_s(w,4,_TRUNCATE,L"ab%d",12); e=errno;
    ok(r == -1, "wn-trunc ret=%d\n", r); ok(e == ERANGE, "wn-trunc errno=%d\n", e); shapew("wn-trunc",w);
    fillw(w); errno=0; r=psnwprintf_s(w,4,2,L"a%d",2); e=errno;
    ok(r == 2, "wn-countfit ret=%d\n", r); ok(e == 0, "wn-countfit errno=%d\n", e); ok(!wcscmp(w,L"a2"), "wn-countfit differs\n"); shapew("wn-countfit",w);
    fillw(w); errno=0; r=psnwprintf_s(w,5,5,L"ab%d",12); e=errno;
    ok(r == 4, "wn-counteqfit ret=%d\n", r); ok(e == 0, "wn-counteqfit errno=%d\n", e); ok(!wcscmp(w,L"ab12"), "wn-counteqfit differs\n"); shapew("wn-counteqfit",w);
    fillw(w); errno=0; r=psnwprintf_s(w,4,4,L"ab%d",12); e=errno;
    ok(r == -1, "wn-counteqfull ret=%d\n", r); ok(e == ERANGE, "wn-counteqfull errno=%d\n", e); shapew("wn-counteqfull",w);
    fillw(w); errno=0; r=psnwprintf_s(w,5,8,L"ab%d",12); e=errno;
    ok(r == 4, "wn-countgtfit ret=%d\n", r); ok(e == 0, "wn-countgtfit errno=%d\n", e); ok(!wcscmp(w,L"ab12"), "wn-countgtfit differs\n"); shapew("wn-countgtfit",w);
    fillw(w); errno=0; r=psnwprintf_s(w,4,8,L"ab%d",12); e=errno;
    ok(r == -1, "wn-countgtfull ret=%d\n", r); ok(e == ERANGE, "wn-countgtfull errno=%d\n", e); shapew("wn-countgtfull",w);
}
