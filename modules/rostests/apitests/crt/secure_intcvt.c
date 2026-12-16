/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure integer conversion functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *I8)(int, char *, size_t, int);
typedef int (CDECL *L8)(long, char *, size_t, int);
typedef int (CDECL *U8)(unsigned long, char *, size_t, int);
typedef int (CDECL *I64)(long long, char *, size_t, int);
typedef int (CDECL *U64)(unsigned long long, char *, size_t, int);
typedef int (CDECL *IW)(int, wchar_t *, size_t, int);
typedef int (CDECL *LW)(long, wchar_t *, size_t, int);
typedef int (CDECL *UW)(unsigned long, wchar_t *, size_t, int);
typedef int (CDECL *I64W)(long long, wchar_t *, size_t, int);
typedef int (CDECL *U64W)(unsigned long long, wchar_t *, size_t, int);
static I8 p_itoa_s; static L8 p_ltoa_s; static U8 p_ultoa_s;
static I64 p_i64toa_s; static U64 p_ui64toa_s;
static IW p_itow_s; static LW p_ltow_s; static UW p_ultow_s;
static I64W p_i64tow_s; static U64W p_ui64tow_s;

static void fillc(char *d) { memset(d, 0x55, 24); }
static void fillw(wchar_t *d) { memset(d, 0x55, 24 * sizeof(*d)); }
static void okcstr(const char *n, int got, int err, const char *d, const char *exp)
{
    size_t len = strlen(exp);
    ok(got == 0, "%s ret=%d\n", n, got);
    ok(err == 7, "%s errno=%d\n", n, err);
    ok(!strcmp(d, exp), "%s got=%s expected=%s\n", n, d, exp);
    ok((unsigned char)d[len + 1] == 0x55, "%s sentinel=%02x\n", n, (unsigned char)d[len + 1]);
}
static void okwstr(const char *n, int got, int err, const wchar_t *d, const wchar_t *exp)
{
    size_t len = wcslen(exp);
    ok(got == 0, "%s ret=%d\n", n, got);
    ok(err == 7, "%s errno=%d\n", n, err);
    ok(!wcscmp(d, exp), "%s wide result differs\n", n);
    ok((unsigned int)d[len + 1] == 0x5555, "%s sentinel=%04x\n", n, (unsigned int)d[len + 1]);
}
static void okcerr(const char *n, int got, int err, int ret, const char *d, int expect_unchanged)
{
    int i;
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == ret, "%s errno=%d expected=%d\n", n, err, ret);
    for (i = 1; i < 8; i++)
        if ((unsigned char)d[i] != 0x55) break;
    if (expect_unchanged)
        ok((unsigned char)d[0] == 0x55 && i == 8, "%s bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", n,
           (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3],
           (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
    else
        ok(d[0] == 0 && i == 8, "%s bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", n,
           (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3],
           (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
}
static void okwerr(const char *n, int got, int err, int ret, const wchar_t *d, int expect_unchanged)
{
    int i;
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == ret, "%s errno=%d expected=%d\n", n, err, ret);
    for (i = 1; i < 8; i++)
        if ((unsigned int)d[i] != 0x5555) break;
    if (expect_unchanged)
        ok((unsigned int)d[0] == 0x5555 && i == 8, "%s bytes %04x %04x %04x %04x\n", n,
           (unsigned int)d[0], (unsigned int)d[1], (unsigned int)d[2], (unsigned int)d[3]);
    else
        ok(d[0] == 0 && i == 8, "%s bytes %04x %04x %04x %04x\n", n,
           (unsigned int)d[0], (unsigned int)d[1], (unsigned int)d[2], (unsigned int)d[3]);
}
static void okcback(const char *n, int got, int err, const char *d, const char *digits)
{
    size_t len = strlen(digits), i;
    ok(got == ERANGE, "%s ret=%d expected=%d\n", n, got, ERANGE);
    ok(err == ERANGE, "%s errno=%d expected=%d\n", n, err, ERANGE);
    ok(d[0] == 0, "%s first=%02x\n", n, (unsigned char)d[0]);
    ok(!memcmp(d + 1, digits, len), "%s digits %02x %02x %02x %02x %02x %02x %02x %02x\n", n,
       (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3], (unsigned char)d[4],
       (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7], (unsigned char)d[8]);
    for (i = len + 1; i < 8; i++)
        if ((unsigned char)d[i] != 0x55) break;
    ok(i == 8 || (unsigned char)d[len + 1] == 0x55, "%s tail %02x %02x %02x %02x\n", n,
       (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
}
static void okwback(const char *n, int got, int err, const wchar_t *d, const wchar_t *digits)
{
    size_t len = wcslen(digits), i;
    ok(got == ERANGE, "%s ret=%d expected=%d\n", n, got, ERANGE);
    ok(err == ERANGE, "%s errno=%d expected=%d\n", n, err, ERANGE);
    ok(d[0] == 0, "%s first=%04x\n", n, (unsigned int)d[0]);
    ok(!memcmp(d + 1, digits, len * sizeof(*d)), "%s digits %04x %04x %04x %04x\n", n,
       (unsigned int)d[1], (unsigned int)d[2], (unsigned int)d[3], (unsigned int)d[4]);
    for (i = len + 1; i < 8; i++)
        if ((unsigned int)d[i] != 0x5555) break;
    ok(i == 8 || (unsigned int)d[len + 1] == 0x5555, "%s tail %04x %04x %04x %04x\n", n,
       (unsigned int)d[4], (unsigned int)d[5], (unsigned int)d[6], (unsigned int)d[7]);
}
static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("_itoa_s",p_itoa_s);G("_ltoa_s",p_ltoa_s);G("_ultoa_s",p_ultoa_s);G("_i64toa_s",p_i64toa_s);G("_ui64toa_s",p_ui64toa_s);
    G("_itow_s",p_itow_s);G("_ltow_s",p_ltow_s);G("_ultow_s",p_ultow_s);G("_i64tow_s",p_i64tow_s);G("_ui64tow_s",p_ui64tow_s);
#undef G
    return p_itoa_s&&p_ltoa_s&&p_ultoa_s&&p_i64toa_s&&p_ui64toa_s&&p_itow_s&&p_ltow_s&&p_ultow_s&&p_i64tow_s&&p_ui64tow_s;
}

START_TEST(secure_intcvt)
{
    char c[24]; wchar_t w[24]; int r, e;
    long long i64min = -9223372036854775807LL - 1;
    if (!load()) { skip("secure integer conversion exports missing\n"); return; }

#define C8(fn,val,size,radix,exp) do{fillc(c);errno=7;r=fn(val,c,size,radix);e=errno;okcstr(#fn "-" #val "-" #radix,r,e,c,exp);}while(0)
#define CW(fn,val,size,radix,exp) do{fillw(w);errno=7;r=fn(val,w,size,radix);e=errno;okwstr(#fn "-" #val "-" #radix,r,e,w,L##exp);}while(0)
#define E8(fn,val,size,radix,expect,unchanged) do{fillc(c);errno=7;r=fn(val,c,size,radix);e=errno;okcerr(#fn "-" #expect "-" #size "-" #radix,r,e,expect,c,unchanged);}while(0)
#define EW(fn,val,size,radix,expect,unchanged) do{fillw(w);errno=7;r=fn(val,w,size,radix);e=errno;okwerr(#fn "-" #expect "-" #size "-" #radix,r,e,expect,w,unchanged);}while(0)
#define B8(fn,val,size,radix,digits) do{fillc(c);errno=7;r=fn(val,c,size,radix);e=errno;okcback(#fn "-" #size "-" #radix,r,e,c,digits);}while(0)
#define BW(fn,val,size,radix,digits) do{fillw(w);errno=7;r=fn(val,w,size,radix);e=errno;okwback(#fn "-" #size "-" #radix,r,e,w,L##digits);}while(0)
    C8(p_itoa_s,-123,5,10,"-123");
    C8(p_itoa_s,-123,12,16,"ffffff85");
    C8(p_ltoa_s,0,2,10,"0");
    C8(p_i64toa_s,i64min,21,10,"-9223372036854775808");
    C8(p_i64toa_s,-1,17,16,"ffffffffffffffff");
    C8(p_ultoa_s,0xffffffffUL,9,16,"ffffffff");
    C8(p_ui64toa_s,35,2,36,"z");
    C8(p_itoa_s,5,4,2,"101");
    C8(p_itoa_s,35,2,36,"z");
    C8(p_ui64toa_s,0xffffffffffffffffULL,14,36,"3w5e11264sgsf");
    B8(p_ultoa_s,0xffffffffUL,7,36,"z141z1");
    CW(p_itow_s,-123,5,10,"-123");
    CW(p_ltow_s,0,2,10,"0");
    CW(p_i64tow_s,i64min,21,10,"-9223372036854775808");
    CW(p_ultow_s,0xffffffffUL,9,16,"ffffffff");
    CW(p_ui64tow_s,35,2,36,"z");
    CW(p_itow_s,5,4,2,"101");
    CW(p_itow_s,35,2,36,"z");
    CW(p_ui64tow_s,0xffffffffffffffffULL,14,36,"3w5e11264sgsf");

    B8(p_itoa_s,-123,4,10,"321");
    B8(p_ltoa_s,123456,6,10,"54321");
    B8(p_i64toa_s,i64min,20,10,"8085774586302733229");
    B8(p_ultoa_s,0xffffffffUL,8,16,"fffffff");
    B8(p_ui64toa_s,0xffffffffffffffffULL,16,16,"fffffffffffffff");
    BW(p_itow_s,-123,4,10,"321");
    BW(p_ltow_s,123456,6,10,"54321");
    BW(p_i64tow_s,i64min,20,10,"8085774586302733229");
    BW(p_ultow_s,0xffffffffUL,8,16,"fffffff");
    BW(p_ui64tow_s,0xffffffffffffffffULL,16,16,"fffffffffffffff");

    E8(p_itoa_s,123,8,1,EINVAL,0);
    E8(p_i64toa_s,123,8,37,EINVAL,0);
    E8(p_ui64toa_s,123,8,1,EINVAL,0);
    EW(p_itow_s,123,8,1,EINVAL,0);
    EW(p_i64tow_s,123,8,37,EINVAL,0);
    EW(p_ui64tow_s,123,8,1,EINVAL,0);
    E8(p_itoa_s,123,0,10,EINVAL,1);
    E8(p_ui64toa_s,123,0,10,EINVAL,1);
    EW(p_itow_s,123,0,10,EINVAL,1);
    EW(p_ui64tow_s,123,0,10,EINVAL,1);

    errno=0; r=p_itoa_s(123,NULL,8,10); e=errno; ok(r==EINVAL,"itoa-null ret=%d\n",r); ok(e==EINVAL,"itoa-null errno=%d\n",e);
    errno=0; r=p_ui64tow_s(123,NULL,8,10); e=errno; ok(r==EINVAL,"ui64tow-null ret=%d\n",r); ok(e==EINVAL,"ui64tow-null errno=%d\n",e);
}
