/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure string copy and append functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *CPY8)(char *, size_t, const char *);
typedef int (CDECL *CPY8N)(char *, size_t, const char *, size_t);
typedef int (CDECL *CPYW)(wchar_t *, size_t, const wchar_t *);
typedef int (CDECL *CPYWN)(wchar_t *, size_t, const wchar_t *, size_t);
static CPY8 pstrcpy_s, pstrcat_s;
static CPY8N pstrncpy_s, pstrncat_s;
static CPYW pwcscpy_s, pwcscat_s;
static CPYWN pwcsncpy_s, pwcsncat_s;

static void fillc(char *d) { memset(d, 0x55, 12); }
static void fillw(wchar_t *d) { memset(d, 0x55, 12 * sizeof(*d)); }
static void chk8(const char *n, int got, int err, int ret, const char *d, const char *exp, size_t len)
{
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == (ret == STRUNCATE ? 0 : (ret ? ret : 0)), "%s errno=%d\n", n, err);
    if (exp) ok(!memcmp(d, exp, len), "%s bytes differ got=%02x %02x %02x %02x %02x %02x %02x %02x\n", n, (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3], (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
    else ok(d[0] == 0, "%s first byte %x\n", n, (unsigned char)d[0]);
}
static void chkw(const char *n, int got, int err, int ret, const wchar_t *d, const wchar_t *exp, size_t len)
{
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == (ret == STRUNCATE ? 0 : (ret ? ret : 0)), "%s errno=%d\n", n, err);
    if (exp) ok(!memcmp(d, exp, len * sizeof(*d)), "%s bytes differ got=%04x %04x %04x %04x %04x %04x %04x %04x\n", n, (unsigned int)d[0], (unsigned int)d[1], (unsigned int)d[2], (unsigned int)d[3], (unsigned int)d[4], (unsigned int)d[5], (unsigned int)d[6], (unsigned int)d[7]);
    else ok(d[0] == 0, "%s first byte %x\n", n, (unsigned int)d[0]);
}
static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n"); if (!m) return 0;
#define G(x) p##x=(void*)GetProcAddress(m,#x);ok(p##x!=NULL,#x " missing\n")
    G(strcpy_s);G(strcat_s);G(strncpy_s);G(strncat_s);G(wcscpy_s);G(wcscat_s);G(wcsncpy_s);G(wcsncat_s);
#undef G
    return pstrcpy_s&&pstrcat_s&&pstrncpy_s&&pstrncat_s&&pwcscpy_s&&pwcscat_s&&pwcsncpy_s&&pwcsncat_s;
}
START_TEST(secure_string)
{
    char c[12]; wchar_t w[12]; int r, e;
    static const char cxy[]={'x','y',0,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char cabx[]={'a','b','x',0,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char cab[]={'a','b',0,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char abc[]={'a','b','c',0,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char abcd[]={'a','b','c','d',0,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char abcdef[]={'a','b','c','d','e','f',0,0x55,0x55,0x55,0x55,0x55};
    static const wchar_t wxy[]={L'x',L'y',0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wabx[]={L'a',L'b',L'x',0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wab[]={L'a',L'b',0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wabc[]={L'a',L'b',L'c',0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wabcd[]={L'a',L'b',L'c',L'd',0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wabcdef[]={L'a',L'b',L'c',L'd',L'e',L'f',0,0x5555,0x5555,0x5555,0x5555,0x5555};
    if (!load()) { skip("secure string exports missing\n"); return; }
#define C8(fn,setup,size,src,count,expect,exp) do{setup;errno=0;r=fn(c,size,src,count);e=errno;chk8(#fn "-" #expect,r,e,expect,c,exp,12);}while(0)
#define C8U(fn,setup,size,src,expect,exp) do{setup;errno=0;r=fn(c,size,src);e=errno;chk8(#fn "-" #expect,r,e,expect,c,exp,12);}while(0)
#define CW(fn,setup,size,src,count,expect,exp) do{setup;errno=0;r=fn(w,size,src,count);e=errno;chkw(#fn "-" #expect,r,e,expect,w,exp,12);}while(0)
#define CWU(fn,setup,size,src,expect,exp) do{setup;errno=0;r=fn(w,size,src);e=errno;chkw(#fn "-" #expect,r,e,expect,w,exp,12);}while(0)
#define SC fillc(c)
#define SW fillw(w)
#define SAB fillc(c);memcpy(c,"ab",3)
#define SWAB fillw(w);memcpy(w,L"ab",3*sizeof(wchar_t))
    C8U(pstrcpy_s,SC,8,"xy",0,cxy);C8U(pstrcpy_s,SC,3,"xy",0,cxy);C8U(pstrcpy_s,SC,2,"xy",ERANGE,NULL);
    C8U(pstrcat_s,SAB,5,"x",0,cabx);C8U(pstrcat_s,SAB,4,"x",0,cabx);C8U(pstrcat_s,SAB,3,"x",ERANGE,NULL);
    C8(pstrncpy_s,SC,6,"abcd",2,0,cab);C8(pstrncpy_s,SC,6,"abcd",4,0,abcd);C8(pstrncpy_s,SC,3,"abcd",3,ERANGE,NULL);C8(pstrncpy_s,SC,3,"abcd",_TRUNCATE,STRUNCATE,cab);
    C8(pstrncat_s,SAB,7,"cdef",2,0,abcd);C8(pstrncat_s,SAB,7,"cdef",9,0,abcdef);C8(pstrncat_s,SAB,4,"cdef",4,ERANGE,NULL);C8(pstrncat_s,SAB,4,"cdef",_TRUNCATE,STRUNCATE,abc);
    CWU(pwcscpy_s,SW,8,L"xy",0,wxy);CWU(pwcscpy_s,SW,3,L"xy",0,wxy);CWU(pwcscpy_s,SW,2,L"xy",ERANGE,NULL);
    CWU(pwcscat_s,SWAB,5,L"x",0,wabx);CWU(pwcscat_s,SWAB,4,L"x",0,wabx);CWU(pwcscat_s,SWAB,3,L"x",ERANGE,NULL);
    CW(pwcsncpy_s,SW,6,L"abcd",2,0,wab);CW(pwcsncpy_s,SW,6,L"abcd",4,0,wabcd);CW(pwcsncpy_s,SW,3,L"abcd",3,ERANGE,NULL);CW(pwcsncpy_s,SW,3,L"abcd",_TRUNCATE,STRUNCATE,wab);
    CW(pwcsncat_s,SWAB,7,L"cdef",2,0,wabcd);CW(pwcsncat_s,SWAB,7,L"cdef",9,0,wabcdef);CW(pwcsncat_s,SWAB,4,L"cdef",4,ERANGE,NULL);CW(pwcsncat_s,SWAB,4,L"cdef",_TRUNCATE,STRUNCATE,wabc);
}
