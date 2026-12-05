/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure string case conversion functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *CASE8)(char *, size_t);
typedef int (CDECL *CASEW)(wchar_t *, size_t);
static CASE8 p_strlwr_s, p_strupr_s;
static CASEW p_wcslwr_s, p_wcsupr_s;

static void fillc(char *d) { memset(d, 0x55, 12); }
static void fillw(wchar_t *d) { memset(d, 0x55, 12 * sizeof(*d)); }
static void chk8(const char *n, int got, int err, int ret, const char *d, const char *exp)
{
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == (ret ? ret : 7), "%s errno=%d expected=%d\n", n, err, ret ? ret : 7);
    if (exp) ok(!memcmp(d, exp, 12), "%s bytes %02x %02x %02x %02x %02x %02x %02x %02x\n", n,
        (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3],
        (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
}
static void chkw(const char *n, int got, int err, int ret, const wchar_t *d, const wchar_t *exp)
{
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == (ret ? ret : 7), "%s errno=%d expected=%d\n", n, err, ret ? ret : 7);
    if (exp) ok(!memcmp(d, exp, 12 * sizeof(*d)), "%s bytes %04x %04x %04x %04x %04x %04x %04x %04x\n", n,
        (unsigned int)d[0], (unsigned int)d[1], (unsigned int)d[2], (unsigned int)d[3],
        (unsigned int)d[4], (unsigned int)d[5], (unsigned int)d[6], (unsigned int)d[7]);
}
static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n");
    if (!m) return 0;
#define G(n,p) p=(void*)GetProcAddress(m,n);ok(p!=NULL,n " missing\n")
    G("_strlwr_s",p_strlwr_s);G("_strupr_s",p_strupr_s);G("_wcslwr_s",p_wcslwr_s);G("_wcsupr_s",p_wcsupr_s);
#undef G
    return p_strlwr_s && p_strupr_s && p_wcslwr_s && p_wcsupr_s;
}

START_TEST(secure_case)
{
    char c[12]; wchar_t w[12]; int r, e;
    static const char lower[]={'a','b','c','-','x','y','z',0,0x55,0x55,0x55,0x55};
    static const char upper[]={'A','B','C','-','X','Y','Z',0,0x55,0x55,0x55,0x55};
    static const char zerolower[]={0,'b','C','-','X','Y','z',0,0x55,0x55,0x55,0x55};
    static const char zeroupper[]={0,'B','c','-','x','Y','Z',0,0x55,0x55,0x55,0x55};
    static const char emptyc[]={0,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char highin[]={'A',(char)0xc0,(char)0xdf,(char)0xe0,(char)0xff,'Z',0};
    static const char highlower[]={'a',(char)0xc0,(char)0xdf,(char)0xe0,(char)0xff,'z',0,0x55,0x55,0x55,0x55,0x55};
    static const char highupper[]={'A',(char)0xc0,(char)0xdf,(char)0xe0,(char)0xff,'Z',0,0x55,0x55,0x55,0x55,0x55};
    static const wchar_t wlower[]={L'a',L'b',L'c',L'-',L'x',L'y',L'z',0,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wupper[]={L'A',L'B',L'C',L'-',L'X',L'Y',L'Z',0,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wzerolower[]={0,L'b',L'C',L'-',L'X',L'Y',L'z',0,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wzeroupper[]={0,L'B',L'c',L'-',L'x',L'Y',L'Z',0,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wempty[]={0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t whighin[]={L'A',0x00c0,0x00df,0x00e0,0x00ff,L'Z',0};
    static const wchar_t whighlower[]={L'a',0x00c0,0x00df,0x00e0,0x00ff,L'z',0,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t whighupper[]={L'A',0x00c0,0x00df,0x00e0,0x00ff,L'Z',0,0x5555,0x5555,0x5555,0x5555,0x5555};

    if (!load()) { skip("secure case exports missing\n"); return; }

#define T8(fn,text,size,expect,exp) do{fillc(c);memcpy(c,text,sizeof(text));errno=7;r=fn(c,size);e=errno;chk8(#fn "-" #expect "-" #size,r,e,expect,c,exp);}while(0)
#define TW(fn,text,size,expect,exp) do{fillw(w);memcpy(w,text,sizeof(text));errno=7;r=fn(w,size);e=errno;chkw(#fn "-" #expect "-" #size,r,e,expect,w,exp);}while(0)
#define T8A(fn,text,copy,size,expect,exp) do{fillc(c);memcpy(c,text,copy);errno=7;r=fn(c,size);e=errno;chk8(#fn "-" #expect "-" #size,r,e,expect,c,exp);}while(0)
#define TWA(fn,text,copy,size,expect,exp) do{fillw(w);memcpy(w,text,(copy)*sizeof(*w));errno=7;r=fn(w,size);e=errno;chkw(#fn "-" #expect "-" #size,r,e,expect,w,exp);}while(0)
    T8(p_strlwr_s,"AbC-XYz",8,0,lower);
    T8(p_strlwr_s,"AbC-XYz",12,0,lower);
    T8(p_strlwr_s,"AbC-XYz",7,EINVAL,zerolower);
    T8(p_strlwr_s,"",1,0,emptyc);
    T8(p_strlwr_s,"",0,EINVAL,emptyc);
    T8A(p_strlwr_s,highin,sizeof(highin),7,0,highlower);
    T8A(p_strupr_s,highin,sizeof(highin),7,0,highupper);
    T8(p_strlwr_s,"AbC-XYz",0,EINVAL,zerolower);
    T8(p_strupr_s,"aBc-xYZ",8,0,upper);
    T8(p_strupr_s,"aBc-xYZ",7,EINVAL,zeroupper);
    T8(p_strupr_s,"aBc-xYZ",0,EINVAL,zeroupper);
    TW(p_wcslwr_s,L"AbC-XYz",8,0,wlower);
    TW(p_wcslwr_s,L"AbC-XYz",7,EINVAL,wzerolower);
    TW(p_wcslwr_s,L"",1,0,wempty);
    TW(p_wcslwr_s,L"",0,EINVAL,wempty);
    TWA(p_wcslwr_s,whighin,7,7,0,whighlower);
    TWA(p_wcsupr_s,whighin,7,7,0,whighupper);
    TW(p_wcslwr_s,L"AbC-XYz",0,EINVAL,wzerolower);
    TW(p_wcsupr_s,L"aBc-xYZ",8,0,wupper);
    TW(p_wcsupr_s,L"aBc-xYZ",7,EINVAL,wzeroupper);
    TW(p_wcsupr_s,L"aBc-xYZ",0,EINVAL,wzeroupper);

    errno=7; r=p_strlwr_s(NULL,4); e=errno; ok(r==EINVAL,"strlwr-null ret=%d\n",r); ok(e==EINVAL,"strlwr-null errno=%d\n",e);
    errno=7; r=p_wcsupr_s(NULL,4); e=errno; ok(r==EINVAL,"wcsupr-null ret=%d\n",r); ok(e==EINVAL,"wcsupr-null errno=%d\n",e);
    errno=7; r=p_strlwr_s(NULL,0); e=errno; ok(r==EINVAL,"strlwr-null-zero ret=%d\n",r); ok(e==EINVAL,"strlwr-null-zero errno=%d\n",e);
    errno=7; r=p_wcslwr_s(NULL,0); e=errno; ok(r==EINVAL,"wcslwr-null-zero ret=%d\n",r); ok(e==EINVAL,"wcslwr-null-zero errno=%d\n",e);
}
