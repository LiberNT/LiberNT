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
static SPRINTF8 psprintf_s;
static SPRINTFW pswprintf_s;

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("sprintf_s",psprintf_s);G("swprintf_s",pswprintf_s);
#undef G
    return psprintf_s && pswprintf_s;
}

static void fill8(char *d) { memset(d, 0x5a, 16); }
static void fillw(wchar_t *d) { int i; for(i=0;i<16;i++) d[i]=0x5a5a; }
static void shape8(const char *tag, const char *d)
{
    printf("%s bytes=%02x,%02x,%02x,%02x,%02x,%02x,%02x,%02x\n", tag,
       (unsigned char)d[0],(unsigned char)d[1],(unsigned char)d[2],(unsigned char)d[3],
       (unsigned char)d[4],(unsigned char)d[5],(unsigned char)d[6],(unsigned char)d[7]);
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
}
