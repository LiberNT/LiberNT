/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure environment functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *PUT8)(const char *, const char *);
typedef int (CDECL *PUTW)(const wchar_t *, const wchar_t *);
typedef int (CDECL *GET8)(size_t *, char *, size_t, const char *);
typedef int (CDECL *GETW)(size_t *, wchar_t *, size_t, const wchar_t *);
static PUT8 p_putenv_s; static PUTW p_wputenv_s;
static GET8 pgetenv_s; static GETW p_wgetenv_s;

static void fillc(char *d) { memset(d, 0x55, 16); }
static void fillw(wchar_t *d) { memset(d, 0x55, 16 * sizeof(*d)); }
static void putres(const char *n, int got, int err, int ret)
{
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == (ret == 0 ? 7 : ret), "%s errno=%d expected=%d\n", n, err, ret == 0 ? 7 : ret);
}
static void getres8(const char *n, int got, int err, int ret, size_t len, size_t explen, const char *d, const char *exp)
{
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == (ret == EINVAL ? EINVAL : 7), "%s errno=%d expected=%d\n", n, err, ret == EINVAL ? EINVAL : 7);
    ok(len == explen, "%s len=%u expected=%u\n", n, (unsigned)len, (unsigned)explen);
    if (exp)
    {
        size_t l = strlen(exp);
        if (!memchr(d, 0, 16))
            ok(0, "%s unterminated bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", n,
               (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3],
               (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
        else
            ok(!strcmp(d, exp), "%s got=%s expected=%s\n", n, d, exp);
        ok((unsigned char)d[l + 1] == 0x55, "%s sentinel=%02x\n", n, (unsigned char)d[l + 1]);
    }
}
static void getresw(const char *n, int got, int err, int ret, size_t len, size_t explen, const wchar_t *d, const wchar_t *exp)
{
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == (ret == EINVAL ? EINVAL : 7), "%s errno=%d expected=%d\n", n, err, ret == EINVAL ? EINVAL : 7);
    ok(len == explen, "%s len=%u expected=%u\n", n, (unsigned)len, (unsigned)explen);
    if (exp)
    {
        size_t l = wcslen(exp);
        ok(!wcscmp(d, exp), "%s wide value differs\n", n);
        ok((unsigned int)d[l + 1] == 0x5555, "%s sentinel=%04x\n", n, (unsigned int)d[l + 1]);
    }
}
static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("_putenv_s",p_putenv_s);G("_wputenv_s",p_wputenv_s);G("getenv_s",pgetenv_s);G("_wgetenv_s",p_wgetenv_s);
#undef G
    return p_putenv_s && p_wputenv_s && pgetenv_s && p_wgetenv_s;
}

START_TEST(secure_env)
{
    char c[16]; wchar_t w[16]; size_t n; int r, e;
    if (!load()) { skip("secure environment exports missing\n"); return; }

#define P8(name,value,expect) do{errno=7;r=p_putenv_s(name,value);e=errno;putres("put8-" #expect,r,e,expect);}while(0)
#define PW(name,value,expect) do{errno=7;r=p_wputenv_s(name,value);e=errno;putres("putw-" #expect,r,e,expect);}while(0)
#define G8(name,len,expect,explen,exp) do{fillc(c);n=77;errno=7;r=pgetenv_s(&n,c,len,name);e=errno;getres8("get8-" name "-" #len,r,e,expect,n,explen,c,exp);}while(0)
#define GW(name,len,expect,explen,exp) do{fillw(w);n=77;errno=7;r=p_wgetenv_s(&n,w,len,name);e=errno;getresw("getw-" #len,r,e,expect,n,explen,w,exp);}while(0)
    P8("SECENV_D_TEST","abc",0);
    G8("SECENV_D_TEST",16,0,4,"abc");
    G8("SECENV_D_TEST",4,0,4,"abc");
    G8("SECENV_D_TEST",3,ERANGE,4,"");
    errno=7;n=77;r=pgetenv_s(&n,NULL,0,"SECENV_D_TEST");e=errno;getres8("get8-query",r,e,0,n,4,c,NULL);
    G8("SECENV_D_MISSING",16,0,0,"");
    G8("secenv_d_test",16,0,4,"abc");
    PW(L"SECENV_D_WTEST",L"wxyz",0);
    GW(L"SECENV_D_WTEST",16,0,5,L"wxyz");
    GW(L"SECENV_D_WTEST",5,0,5,L"wxyz");
    GW(L"SECENV_D_WTEST",4,ERANGE,5,L"");
    errno=7;n=77;r=p_wgetenv_s(&n,NULL,0,L"SECENV_D_WTEST");e=errno;getresw("getw-query",r,e,0,n,5,w,NULL);
    GW(L"secenv_d_wtest",16,0,5,L"wxyz");
    G8("SECENV_D_WTEST",16,0,5,"wxyz");
    GW(L"SECENV_D_TEST",16,0,4,L"abc");

    errno=7;n=77;r=pgetenv_s(&n,c,16,NULL);e=errno;ok(r==0,"get8-null-name ret=%d\n",r);ok(e==7,"get8-null-name errno=%d\n",e);ok(n==0,"get8-null-name len=%u\n",(unsigned)n);
    errno=7;n=77;r=p_wgetenv_s(&n,w,16,NULL);e=errno;ok(r==0,"getw-null-name ret=%d\n",r);ok(e==7,"getw-null-name errno=%d\n",e);ok(n==0,"getw-null-name len=%u\n",(unsigned)n);
    errno=0;n=77;r=pgetenv_s(&n,NULL,4,"SECENV_D_TEST");e=errno;ok(r==EINVAL,"get8-null-buffer ret=%d\n",r);ok(e==EINVAL,"get8-null-buffer errno=%d\n",e);ok(n==0,"get8-null-buffer len=%u\n",(unsigned)n);
    fillc(c);errno=0;n=77;r=pgetenv_s(&n,c,0,"SECENV_D_TEST");e=errno;ok(r==EINVAL,"get8-zero-buffer ret=%d\n",r);ok(e==EINVAL,"get8-zero-buffer errno=%d\n",e);ok(n==0,"get8-zero-buffer len=%u\n",(unsigned)n);ok((unsigned char)c[0]==0x55,"get8-zero-buffer first=%02x\n",(unsigned char)c[0]);
    errno=0;r=pgetenv_s(NULL,c,16,"SECENV_D_TEST");e=errno;ok(r==EINVAL,"get8-null-len ret=%d\n",r);ok(e==EINVAL,"get8-null-len errno=%d\n",e);

    P8("SECENV_D_CASE","one",0);
    P8("secenv_d_case","two",0);
    G8("SECENV_D_CASE",16,0,4,"two");

    P8(NULL,"x",EINVAL);
    P8("SECENV_D_TEST",NULL,EINVAL);
    P8("","x",EINVAL);
    P8("SECENV=D_BAD","x",0);
    PW(NULL,L"x",EINVAL);
    PW(L"SECENV_D_WTEST",NULL,EINVAL);
    PW(L"",L"x",EINVAL);
    PW(L"SECENV=D_BAD",L"x",0);
    G8("SECENV",16,0,8,"D_BAD=x");
    GW(L"SECENV",16,0,8,L"D_BAD=x");
    P8("SECENV_D_TEST","",0);
    G8("SECENV_D_TEST",16,0,0,"");
    ok(getenv("SECENV_D_TEST") == NULL,"get8-empty plain result is not NULL\n");
    PW(L"SECENV_D_WTEST",L"",0);
    GW(L"SECENV_D_WTEST",16,0,0,L"");
    ok(_wgetenv(L"SECENV_D_WTEST") == NULL,"getw-empty plain result is not NULL\n");
}
