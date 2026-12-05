/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure string copy and append functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#include <apitest.h>
#include <string.h>
#include <wchar.h>

typedef int (CDECL *CPY8)(char *, size_t, const char *);
typedef int (CDECL *CPY8N)(char *, size_t, const char *, size_t);
typedef int (CDECL *CPYW)(wchar_t *, size_t, const wchar_t *);
typedef int (CDECL *CPYWN)(wchar_t *, size_t, const wchar_t *, size_t);
typedef int (CDECL *SET8)(char *, size_t, int);
typedef int (CDECL *NSET8)(char *, size_t, int, size_t);
typedef int (CDECL *SETW)(wchar_t *, size_t, wchar_t);
typedef int (CDECL *NSETW)(wchar_t *, size_t, wchar_t, size_t);
static CPY8 pstrcpy_s, pstrcat_s;
static CPY8N pstrncpy_s, pstrncat_s;
static CPYW pwcscpy_s, pwcscat_s;
static CPYWN pwcsncpy_s, pwcsncat_s;
static SET8 p_strset_s; static NSET8 p_strnset_s;
static SETW p_wcsset_s; static NSETW p_wcsnset_s;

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
static void chk8e(const char *n, int got, int err, int experr, int ret, const char *d, const char *exp, size_t len)
{
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == experr, "%s errno=%d expected=%d\n", n, err, experr);
    ok(!memcmp(d, exp, len), "%s bytes differ got=%02x %02x %02x %02x %02x %02x %02x %02x\n", n, (unsigned char)d[0], (unsigned char)d[1], (unsigned char)d[2], (unsigned char)d[3], (unsigned char)d[4], (unsigned char)d[5], (unsigned char)d[6], (unsigned char)d[7]);
}
static void chkwe(const char *n, int got, int err, int experr, int ret, const wchar_t *d, const wchar_t *exp, size_t len)
{
    ok(got == ret, "%s ret=%d expected=%d\n", n, got, ret);
    ok(err == experr, "%s errno=%d expected=%d\n", n, err, experr);
    ok(!memcmp(d, exp, len * sizeof(*d)), "%s bytes differ got=%04x %04x %04x %04x %04x %04x %04x %04x\n", n, (unsigned int)d[0], (unsigned int)d[1], (unsigned int)d[2], (unsigned int)d[3], (unsigned int)d[4], (unsigned int)d[5], (unsigned int)d[6], (unsigned int)d[7]);
}
static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    ok(m != NULL, "load failed\n"); if (!m) return 0;
#define G(x) p##x=(void*)GetProcAddress(m,#x);ok(p##x!=NULL,#x " missing\n")
    G(strcpy_s);G(strcat_s);G(strncpy_s);G(strncat_s);G(wcscpy_s);G(wcscat_s);G(wcsncpy_s);G(wcsncat_s);G(_strset_s);G(_strnset_s);G(_wcsset_s);G(_wcsnset_s);
#undef G
    return pstrcpy_s&&pstrcat_s&&pstrncpy_s&&pstrncat_s&&pwcscpy_s&&pwcscat_s&&pwcsncpy_s&&pwcsncat_s&&p_strset_s&&p_strnset_s&&p_wcsset_s&&p_wcsnset_s;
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
    static const char cnullfirst[]={0,'b',0,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char caba[]={'a','b','a',0,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char cfullerr[]={0,'b','c','d','e','f','x',0x55,0x55,0x55,0x55,0x55};
    static const char cqerr[]={0,'q','q','q','q','q','q','q',0x55,0x55,0x55,0x55};
    static const wchar_t wnullfirst[]={0,L'b',0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t waba[]={L'a',L'b',L'a',0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wfullerr[]={0,L'b',L'c',L'd',L'e',L'f',L'x',0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wqerr[]={0,L'q',L'q',L'q',L'q',L'q',L'q',L'q',0x5555,0x5555,0x5555,0x5555};
    static const char czerofill[]={0,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char cshorterr[]={0,'b','a',0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const wchar_t wzerofill[]={0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wshorterr[]={0,L'b',L'a',0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const char cncpyerr[]={0,'b','c','d',0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char cncatfullerr[]={0,'b','a','b',0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const wchar_t wncpyerr[]={0,L'b',L'c',L'd',0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wncatfullerr[]={0,L'b',L'a',L'b',0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const char cx[]={'x',0,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const char cabab[]={'a','b','a','b',0,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
    static const wchar_t wx[]={L'x',0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    static const wchar_t wabab[]={L'a',L'b',L'a',L'b',0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
    if (!load()) { skip("secure string exports missing\n"); return; }

#define C8(fn,setup,size,src,count,expect,exp) do{setup;errno=0;r=fn(c,size,src,count);e=errno;chk8(#fn "-" #expect,r,e,expect,c,exp,12);}while(0)
#define C8U(fn,setup,size,src,expect,exp) do{setup;errno=0;r=fn(c,size,src);e=errno;chk8(#fn "-" #expect,r,e,expect,c,exp,12);}while(0)
#define CW(fn,setup,size,src,count,expect,exp) do{setup;errno=0;r=fn(w,size,src,count);e=errno;chkw(#fn "-" #expect,r,e,expect,w,exp,12);}while(0)
#define CWU(fn,setup,size,src,expect,exp) do{setup;errno=0;r=fn(w,size,src);e=errno;chkw(#fn "-" #expect,r,e,expect,w,exp,12);}while(0)
#define C8E(fn,setup,size,src,count,expect,experr,exp) do{setup;errno=7;r=fn(c,size,src,count);e=errno;chk8e(#fn "-" #expect,r,e,experr,expect,c,exp,12);}while(0)
#define C8EU(fn,setup,size,src,expect,experr,exp) do{setup;errno=7;r=fn(c,size,src);e=errno;chk8e(#fn "-" #expect,r,e,experr,expect,c,exp,12);}while(0)
#define CWE(fn,setup,size,src,count,expect,experr,exp) do{setup;errno=7;r=fn(w,size,src,count);e=errno;chkwe(#fn "-" #expect,r,e,experr,expect,w,exp,12);}while(0)
#define CWEU(fn,setup,size,src,expect,experr,exp) do{setup;errno=7;r=fn(w,size,src);e=errno;chkwe(#fn "-" #expect,r,e,experr,expect,w,exp,12);}while(0)
#define CN8U(fn,size,src) do{errno=0;r=fn(NULL,size,src);e=errno;ok(r==EINVAL,#fn "-null ret=%d\n",r);ok(e==EINVAL,#fn "-null errno=%d\n",e);}while(0)
#define CN8(fn,size,src,count) do{errno=0;r=fn(NULL,size,src,count);e=errno;ok(r==EINVAL,#fn "-null ret=%d\n",r);ok(e==EINVAL,#fn "-null errno=%d\n",e);}while(0)
#define CNWU(fn,size,src) do{errno=0;r=fn(NULL,size,src);e=errno;ok(r==EINVAL,#fn "-null ret=%d\n",r);ok(e==EINVAL,#fn "-null errno=%d\n",e);}while(0)
#define CNW(fn,size,src,count) do{errno=0;r=fn(NULL,size,src,count);e=errno;ok(r==EINVAL,#fn "-null ret=%d\n",r);ok(e==EINVAL,#fn "-null errno=%d\n",e);}while(0)
#define SC fillc(c)
#define SW fillw(w)
#define SAB fillc(c);memcpy(c,"ab",3)
#define SWAB fillw(w);memcpy(w,L"ab",3*sizeof(wchar_t))
#define SZ fillc(c);c[0]=0
#define SWZ fillw(w);w[0]=0
#define SQ fillc(c);memset(c,'q',8)
#define SWQ fillw(w);wmemset(w,L'q',8)
#define SFULL fillc(c);memcpy(c,"abcdef",7)
#define SWFULL fillw(w);memcpy(w,L"abcdef",7*sizeof(wchar_t))
    C8U(pstrcpy_s,SC,8,"xy",0,cxy);C8U(pstrcpy_s,SC,3,"xy",0,cxy);C8U(pstrcpy_s,SC,2,"xy",ERANGE,NULL);
    C8U(pstrcat_s,SAB,5,"x",0,cabx);C8U(pstrcat_s,SAB,4,"x",0,cabx);C8U(pstrcat_s,SAB,3,"x",ERANGE,NULL);
    C8(pstrncpy_s,SC,6,"abcd",2,0,cab);C8(pstrncpy_s,SC,6,"abcd",4,0,abcd);C8(pstrncpy_s,SC,3,"abcd",3,ERANGE,NULL);C8(pstrncpy_s,SC,3,"abcd",_TRUNCATE,STRUNCATE,cab);
    C8(pstrncat_s,SAB,7,"cdef",2,0,abcd);C8(pstrncat_s,SAB,7,"cdef",9,0,abcdef);C8(pstrncat_s,SAB,4,"cdef",4,ERANGE,NULL);C8(pstrncat_s,SAB,4,"cdef",_TRUNCATE,STRUNCATE,abc);
    CWU(pwcscpy_s,SW,8,L"xy",0,wxy);CWU(pwcscpy_s,SW,3,L"xy",0,wxy);CWU(pwcscpy_s,SW,2,L"xy",ERANGE,NULL);
    CWU(pwcscat_s,SWAB,5,L"x",0,wabx);CWU(pwcscat_s,SWAB,4,L"x",0,wabx);CWU(pwcscat_s,SWAB,3,L"x",ERANGE,NULL);
    CW(pwcsncpy_s,SW,6,L"abcd",2,0,wab);CW(pwcsncpy_s,SW,6,L"abcd",4,0,wabcd);CW(pwcsncpy_s,SW,3,L"abcd",3,ERANGE,NULL);CW(pwcsncpy_s,SW,3,L"abcd",_TRUNCATE,STRUNCATE,wab);
    CW(pwcsncat_s,SWAB,7,L"cdef",2,0,wabcd);CW(pwcsncat_s,SWAB,7,L"cdef",9,0,wabcdef);CW(pwcsncat_s,SWAB,4,L"cdef",4,ERANGE,NULL);CW(pwcsncat_s,SWAB,4,L"cdef",_TRUNCATE,STRUNCATE,wabc);

    C8U(pstrcpy_s,SAB,8,NULL,EINVAL,cnullfirst);C8U(pstrcpy_s,SAB,0,"x",EINVAL,cab);C8U(pstrcpy_s,SAB,1,"",0,cnullfirst);C8U(pstrcpy_s,SAB,1,"x",ERANGE,cnullfirst);
    C8(pstrncpy_s,SAB,8,NULL,2,EINVAL,cnullfirst);C8(pstrncpy_s,SAB,0,"x",0,EINVAL,cab);C8(pstrncpy_s,SAB,8,"x",0,0,cnullfirst);
    C8(pstrncpy_s,SZ,8,"abcd",2,0,cab);C8(pstrncpy_s,SZ,8,"abcd",4,0,abcd);C8(pstrncpy_s,SZ,3,"abcd",_TRUNCATE,STRUNCATE,cab);
    C8U(pstrcat_s,SAB,8,NULL,EINVAL,cnullfirst);C8U(pstrcat_s,SAB,3,"",0,cab);C8U(pstrcat_s,SAB,4,"",0,cab);C8U(pstrcat_s,SQ,8,"x",EINVAL,cqerr);C8U(pstrcat_s,SFULL,7,"x",ERANGE,cfullerr);
    C8(pstrncat_s,SAB,8,NULL,1,EINVAL,cnullfirst);C8(pstrncat_s,SAB,4,"x",0,0,cab);C8(pstrncat_s,SAB,4,"x",1,0,cabx);C8(pstrncat_s,SAB,4,"abcd",_TRUNCATE,STRUNCATE,caba);C8(pstrncat_s,SQ,8,"x",1,EINVAL,cqerr);
    CWU(pwcscpy_s,SWAB,8,NULL,EINVAL,wnullfirst);CWU(pwcscpy_s,SWAB,0,L"x",EINVAL,wab);CWU(pwcscpy_s,SWAB,1,L"",0,wnullfirst);CWU(pwcscpy_s,SWAB,1,L"x",ERANGE,wnullfirst);
    CW(pwcsncpy_s,SWAB,8,NULL,2,EINVAL,wnullfirst);CW(pwcsncpy_s,SWAB,0,L"x",0,EINVAL,wab);CW(pwcsncpy_s,SWAB,8,L"x",0,0,wnullfirst);
    CW(pwcsncpy_s,SWZ,8,L"abcd",2,0,wab);CW(pwcsncpy_s,SWZ,8,L"abcd",4,0,wabcd);CW(pwcsncpy_s,SWZ,3,L"abcd",_TRUNCATE,STRUNCATE,wab);
    CWU(pwcscat_s,SWAB,8,NULL,EINVAL,wnullfirst);CWU(pwcscat_s,SWAB,3,L"",0,wab);CWU(pwcscat_s,SWAB,4,L"",0,wab);CWU(pwcscat_s,SWQ,8,L"x",EINVAL,wqerr);CWU(pwcscat_s,SWFULL,7,L"x",ERANGE,wfullerr);
    CW(pwcsncat_s,SWAB,8,NULL,1,EINVAL,wnullfirst);CW(pwcsncat_s,SWAB,4,L"x",0,0,wab);CW(pwcsncat_s,SWAB,4,L"x",1,0,wabx);CW(pwcsncat_s,SWAB,4,L"abcd",_TRUNCATE,STRUNCATE,waba);CW(pwcsncat_s,SWQ,8,L"x",1,EINVAL,wqerr);

    CN8U(pstrcpy_s,1,"x");CN8U(pstrcpy_s,0,"x");CN8(pstrncpy_s,1,"x",0);CN8(pstrncpy_s,8,"x",1);CN8U(pstrcat_s,8,"x");CN8(pstrncat_s,8,"x",0);CN8(pstrncat_s,8,"x",1);
    CNWU(pwcscpy_s,1,L"x");CNWU(pwcscpy_s,0,L"x");CNW(pwcsncpy_s,1,L"x",0);CNW(pwcsncpy_s,8,L"x",1);CNWU(pwcscat_s,8,L"x");CNW(pwcsncat_s,8,L"x",0);CNW(pwcsncat_s,8,L"x",1);
    errno=0;r=pstrncpy_s(NULL,0,"x",0);e=errno;ok(r==0,"strncpy-null00 ret=%d\n",r);ok(e==0,"strncpy-null00 errno=%d\n",e);
    errno=0;r=pwcsncpy_s(NULL,0,L"x",0);e=errno;ok(r==0,"wcsncpy-null00 ret=%d\n",r);ok(e==0,"wcsncpy-null00 errno=%d\n",e);
    C8(pstrncpy_s,SAB,8,NULL,0,0,cnullfirst);C8U(pstrcat_s,SAB,0,"x",EINVAL,cab);C8(pstrncat_s,SAB,0,"x",1,EINVAL,cab);
    C8(pstrncpy_s,SZ,8,"abcd",5,0,abcd);C8(pstrncpy_s,SZ,8,"abcd",3,0,abc);C8(pstrncpy_s,SZ,8,"",2,0,czerofill);C8(pstrncpy_s,SZ,5,"abcd",_TRUNCATE,0,abcd);
    C8(pstrncat_s,SAB,4,NULL,0,0,cab);C8(pstrncat_s,SQ,8,"x",0,EINVAL,cqerr);C8(pstrncat_s,SAB,4,"",1,0,cab);
    C8(pstrncat_s,SAB,4,"a",1,0,caba);C8(pstrncat_s,SAB,4,"a",2,0,caba);C8(pstrncat_s,SAB,3,"a",1,ERANGE,cshorterr);C8(pstrncat_s,SAB,4,"a",_TRUNCATE,0,caba);C8(pstrncat_s,SAB,3,"a",_TRUNCATE,STRUNCATE,cab);
    CW(pwcsncpy_s,SWAB,8,NULL,0,0,wnullfirst);CWU(pwcscat_s,SWAB,0,L"x",EINVAL,wab);CW(pwcsncat_s,SWAB,0,L"x",1,EINVAL,wab);
    CW(pwcsncpy_s,SWZ,8,L"abcd",5,0,wabcd);CW(pwcsncpy_s,SWZ,8,L"abcd",3,0,wabc);CW(pwcsncpy_s,SWZ,8,L"",2,0,wzerofill);CW(pwcsncpy_s,SWZ,5,L"abcd",_TRUNCATE,0,wabcd);
    CW(pwcsncat_s,SWAB,4,NULL,0,0,wab);CW(pwcsncat_s,SWQ,8,L"x",0,EINVAL,wqerr);CW(pwcsncat_s,SWAB,4,L"",1,0,wab);
    CW(pwcsncat_s,SWAB,4,L"a",1,0,waba);CW(pwcsncat_s,SWAB,4,L"a",2,0,waba);CW(pwcsncat_s,SWAB,3,L"a",1,ERANGE,wshorterr);CW(pwcsncat_s,SWAB,4,L"a",_TRUNCATE,0,waba);CW(pwcsncat_s,SWAB,3,L"a",_TRUNCATE,STRUNCATE,wab);

    C8U(pstrcpy_s,SAB,0,NULL,EINVAL,cab);C8U(pstrcat_s,SQ,8,NULL,EINVAL,cqerr);C8U(pstrcat_s,SAB,0,NULL,EINVAL,cab);
    C8(pstrncpy_s,SAB,0,NULL,1,EINVAL,cab);C8(pstrncat_s,SQ,8,NULL,1,EINVAL,cqerr);C8(pstrncat_s,SAB,0,NULL,1,EINVAL,cab);
    errno=0;r=pstrncpy_s(NULL,0,"x",1);e=errno;ok(r==EINVAL,"strncpy-null0count ret=%d\n",r);ok(e==EINVAL,"strncpy-null0count errno=%d\n",e);
    errno=0;r=pwcsncpy_s(NULL,0,L"x",1);e=errno;ok(r==EINVAL,"wcsncpy-null0count ret=%d\n",r);ok(e==EINVAL,"wcsncpy-null0count errno=%d\n",e);
    errno=0;r=pstrncpy_s(NULL,0,NULL,0);e=errno;ok(r==0,"strncpy-null0countnull ret=%d\n",r);ok(e==0,"strncpy-null0countnull errno=%d\n",e);
    errno=0;r=pwcsncpy_s(NULL,0,NULL,0);e=errno;ok(r==0,"wcsncpy-null0countnull ret=%d\n",r);ok(e==0,"wcsncpy-null0countnull errno=%d\n",e);
    C8(pstrncpy_s,SZ,4,"abcdef",4,ERANGE,cncpyerr);C8(pstrncpy_s,SZ,4,"abcdef",3,0,abc);C8(pstrncpy_s,SZ,4,"abcd",9,ERANGE,cncpyerr);C8(pstrncpy_s,SZ,4,"abcdef",(size_t)-1,STRUNCATE,abc);C8(pstrncpy_s,SZ,4,"abcdef",_TRUNCATE,STRUNCATE,abc);
    C8(pstrncat_s,SAB,4,"ab",2,ERANGE,cncatfullerr);C8(pstrncat_s,SAB,4,"ab",1,0,caba);C8(pstrncat_s,SAB,4,"ab",(size_t)-1,STRUNCATE,caba);C8(pstrncat_s,SAB,4,"ab",_TRUNCATE,STRUNCATE,caba);
    C8(pstrncat_s,SAB,4,"abcd",1,0,caba);C8(pstrncat_s,SAB,4,"abcd",2,ERANGE,cncatfullerr);
    C8(pstrncat_s,SFULL,7,"",1,0,abcdef);C8U(pstrcat_s,SFULL,7,"",0,abcdef);C8U(pstrcat_s,SQ,8,"",EINVAL,cqerr);C8(pstrncat_s,SQ,8,"",1,EINVAL,cqerr);C8(pstrncat_s,SFULL,7,"",_TRUNCATE,0,abcdef);
    CWU(pwcscpy_s,SWAB,0,NULL,EINVAL,wab);CWU(pwcscat_s,SWQ,8,NULL,EINVAL,wqerr);CWU(pwcscat_s,SWAB,0,NULL,EINVAL,wab);
    CW(pwcsncpy_s,SWAB,0,NULL,1,EINVAL,wab);CW(pwcsncat_s,SWQ,8,NULL,1,EINVAL,wqerr);CW(pwcsncat_s,SWAB,0,NULL,1,EINVAL,wab);
    CW(pwcsncpy_s,SWZ,4,L"abcdef",4,ERANGE,wncpyerr);CW(pwcsncpy_s,SWZ,4,L"abcdef",3,0,wabc);CW(pwcsncpy_s,SWZ,4,L"abcd",9,ERANGE,wncpyerr);CW(pwcsncpy_s,SWZ,4,L"abcdef",(size_t)-1,STRUNCATE,wabc);CW(pwcsncpy_s,SWZ,4,L"abcdef",_TRUNCATE,STRUNCATE,wabc);
    CW(pwcsncat_s,SWAB,4,L"ab",2,ERANGE,wncatfullerr);CW(pwcsncat_s,SWAB,4,L"ab",1,0,waba);CW(pwcsncat_s,SWAB,4,L"ab",(size_t)-1,STRUNCATE,waba);CW(pwcsncat_s,SWAB,4,L"ab",_TRUNCATE,STRUNCATE,waba);
    CW(pwcsncat_s,SWAB,4,L"abcd",1,0,waba);CW(pwcsncat_s,SWAB,4,L"abcd",2,ERANGE,wncatfullerr);
    CW(pwcsncat_s,SWFULL,7,L"",1,0,wabcdef);CWU(pwcscat_s,SWFULL,7,L"",0,wabcdef);CWU(pwcscat_s,SWQ,8,L"",EINVAL,wqerr);CW(pwcsncat_s,SWQ,8,L"",1,EINVAL,wqerr);CW(pwcsncat_s,SWFULL,7,L"",_TRUNCATE,0,wabcdef);

    C8EU(pstrcpy_s,SZ,4,"x",0,7,cx);C8EU(pstrcpy_s,SZ,1,"x",ERANGE,ERANGE,czerofill);C8EU(pstrcpy_s,SAB,4,NULL,EINVAL,EINVAL,cnullfirst);
    C8E(pstrncpy_s,SAB,4,"x",0,0,7,cnullfirst);C8E(pstrncpy_s,SZ,4,"abcdef",_TRUNCATE,STRUNCATE,7,abc);C8E(pstrncpy_s,SZ,4,"abcdef",(size_t)-2,ERANGE,ERANGE,cncpyerr);
    C8EU(pstrcat_s,SAB,4,"x",0,7,cabx);C8EU(pstrcat_s,SFULL,7,"x",ERANGE,ERANGE,cfullerr);C8EU(pstrcat_s,SAB,4,NULL,EINVAL,EINVAL,cnullfirst);
    C8E(pstrncat_s,SAB,4,NULL,0,0,7,cab);C8E(pstrncat_s,SAB,4,"ab",_TRUNCATE,STRUNCATE,7,caba);C8E(pstrncat_s,SAB,4,"ab",(size_t)-2,ERANGE,ERANGE,cncatfullerr);
    C8E(pstrncpy_s,SZ,5,"abcd",5,0,7,abcd);C8E(pstrncat_s,SAB,5,"ab",2,0,7,cabab);C8E(pstrncpy_s,SZ,1,"",(size_t)-2,0,7,czerofill);C8E(pstrncat_s,SFULL,7,"",(size_t)-2,0,7,abcdef);
    CWEU(pwcscpy_s,SWZ,4,L"x",0,7,wx);CWEU(pwcscpy_s,SWZ,1,L"x",ERANGE,ERANGE,wzerofill);CWEU(pwcscpy_s,SWAB,4,NULL,EINVAL,EINVAL,wnullfirst);
    CWE(pwcsncpy_s,SWAB,4,L"x",0,0,7,wnullfirst);CWE(pwcsncpy_s,SWZ,4,L"abcdef",_TRUNCATE,STRUNCATE,7,wabc);CWE(pwcsncpy_s,SWZ,4,L"abcdef",(size_t)-2,ERANGE,ERANGE,wncpyerr);
    CWEU(pwcscat_s,SWAB,4,L"x",0,7,wabx);CWEU(pwcscat_s,SWFULL,7,L"x",ERANGE,ERANGE,wfullerr);CWEU(pwcscat_s,SWAB,4,NULL,EINVAL,EINVAL,wnullfirst);
    CWE(pwcsncat_s,SWAB,4,NULL,0,0,7,wab);CWE(pwcsncat_s,SWAB,4,L"ab",_TRUNCATE,STRUNCATE,7,waba);CWE(pwcsncat_s,SWAB,4,L"ab",(size_t)-2,ERANGE,ERANGE,wncatfullerr);
    CWE(pwcsncpy_s,SWZ,5,L"abcd",5,0,7,wabcd);CWE(pwcsncat_s,SWAB,5,L"ab",2,0,7,wabab);CWE(pwcsncpy_s,SWZ,1,L"",(size_t)-2,0,7,wzerofill);CWE(pwcsncat_s,SWFULL,7,L"",(size_t)-2,0,7,wabcdef);

    {
        static const char sx[]={'x','x','x','x','x','x',0,0x55,0x55,0x55,0x55,0x55};
        static const char sx3[]={'x','x','x','d','e','f',0,0x55,0x55,0x55,0x55,0x55};
        static const char serrset[]={0,'x','x','x','x','f',0,0x55,0x55,0x55,0x55,0x55};
        static const char serrnset[]={0,'x','c','d','e','f',0,0x55,0x55,0x55,0x55,0x55};
        static const wchar_t wx[]={L'x',L'x',L'x',L'x',L'x',L'x',0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wx3[]={L'x',L'x',L'x',L'd',L'e',L'f',0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t werrset[]={0,L'x',L'x',L'x',L'x',L'f',0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t werrnset[]={0,L'x',L'c',L'd',L'e',L'f',0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const char cone1err[]={0,0,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55,0x55};
        static const char cff[]={0xff,0xff,0xff,0xff,0xff,0xff,0,0x55,0x55,0x55,0x55,0x55};
        static const char cff2[]={0xff,0xff,'c','d','e','f',0,0x55,0x55,0x55,0x55,0x55};
        static const char ccount0err[]={0,'b','c','d','e','f',0,0x55,0x55,0x55,0x55,0x55};
        static const char cxx2[]={'x','x','c','d','e','f',0,0x55,0x55,0x55,0x55,0x55};
        static const wchar_t wone1err[]={0,0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wff[]={0x1ff,0x1ff,0x1ff,0x1ff,0x1ff,0x1ff,0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wff2[]={0x1ff,0x1ff,L'c',L'd',L'e',L'f',0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wcount0err[]={0,L'b',L'c',L'd',L'e',L'f',0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wxx2[]={L'x',L'x',L'c',L'd',L'e',L'f',0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wonex[]={L'x',0,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const char cszero[]={0,0,0,0,0,0,0,0x55,0x55,0x55,0x55,0x55};
        static const char cszero1[]={0,'b','c','d','e','f',0,0x55,0x55,0x55,0x55,0x55};
        static const char cszero3[]={0,0,0,'d','e','f',0,0x55,0x55,0x55,0x55,0x55};
        static const char sx5[]={'x','x','x','x','x','f',0,0x55,0x55,0x55,0x55,0x55};
        static const char cqxxerr[]={0,'x','x','q','q','q','q','q',0x55,0x55,0x55,0x55};
        static const char cq0err[]={0,'q','q','q','q','q','q','q',0x55,0x55,0x55,0x55};
        static const wchar_t wszero[]={0,0,0,0,0,0,0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wszero1[]={0,L'b',L'c',L'd',L'e',L'f',0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wszero3[]={0,0,0,L'd',L'e',L'f',0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wx5[]={L'x',L'x',L'x',L'x',L'x',L'f',0,0x5555,0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wqxxerr[]={0,L'x',L'x',L'q',L'q',L'q',L'q',L'q',0x5555,0x5555,0x5555,0x5555};
        static const wchar_t wq0err[]={0,L'q',L'q',L'q',L'q',L'q',L'q',L'q',0x5555,0x5555,0x5555,0x5555};
#define SABCDEF fillc(c);memcpy(c,"abcdef",7)
#define SWABCDEF fillw(w);memcpy(w,L"abcdef",7*sizeof(wchar_t))
#define SET8(setup,size,val,expect,exp) do{setup;errno=0;r=p_strset_s(c,size,val);e=errno;chk8("strset-" #expect,r,e,expect,c,exp,12);}while(0)
#define NSET8(setup,size,val,count,expect,exp) do{setup;errno=0;r=p_strnset_s(c,size,val,count);e=errno;chk8("strnset-" #expect,r,e,expect,c,exp,12);}while(0)
#define SETW(setup,size,val,expect,exp) do{setup;errno=0;r=p_wcsset_s(w,size,val);e=errno;chkw("wcsset-" #expect,r,e,expect,w,exp,12);}while(0)
#define NSETW(setup,size,val,count,expect,exp) do{setup;errno=0;r=p_wcsnset_s(w,size,val,count);e=errno;chkw("wcsnset-" #expect,r,e,expect,w,exp,12);}while(0)
        SET8(SABCDEF,7,'x',0,sx);SET8(SABCDEF,10,'x',0,sx);SET8(SABCDEF,6,'x',EINVAL,serrset);SET8(SABCDEF,0,'x',EINVAL,abcdef);
        NSET8(SABCDEF,7,'x',3,0,sx3);NSET8(SABCDEF,7,'x',9,0,sx);NSET8(SABCDEF,7,'x',0,0,abcdef);NSET8(SABCDEF,6,'x',2,EINVAL,serrnset);NSET8(SABCDEF,7,'x',6,0,sx);
        SETW(SWABCDEF,7,L'x',0,wx);SETW(SWABCDEF,6,L'x',EINVAL,werrset);
        NSETW(SWABCDEF,7,L'x',3,0,wx3);NSETW(SWABCDEF,7,L'x',9,0,wx);NSETW(SWABCDEF,6,L'x',2,EINVAL,werrnset);
        NSET8(SABCDEF,0,'x',0,EINVAL,abcdef);NSET8(SZ,1,'x',1,0,czerofill);NSET8(SZ,1,'x',0,0,czerofill);
        fillc(c);memcpy(c,"a",2);errno=0;r=p_strnset_s(c,2,'x',1);e=errno;chk8("strnset-one2",r,e,0,c,cx,12);
        fillc(c);memcpy(c,"a",2);errno=0;r=p_strnset_s(c,1,'x',1);e=errno;chk8("strnset-one1",r,e,EINVAL,c,cone1err,12);
        NSET8(SABCDEF,7,'x',(size_t)-1,0,sx);
        SET8(SZ,1,'x',0,czerofill);fillc(c);memcpy(c,"a",2);errno=0;r=p_strset_s(c,2,'x');e=errno;chk8("strset-one2",r,e,0,c,cx,12);
        SET8(SABCDEF,7,0x1ff,0,cff);NSET8(SABCDEF,7,0x1ff,2,0,cff2);
        C8EU(p_strset_s,SABCDEF,7,'x',0,7,sx);C8E(p_strnset_s,SABCDEF,7,'x',2,0,7,cxx2);C8E(p_strnset_s,SABCDEF,4,'x',0,EINVAL,EINVAL,ccount0err);C8EU(p_strset_s,SABCDEF,6,'x',EINVAL,EINVAL,serrset);
        NSETW(SWABCDEF,0,L'x',0,EINVAL,wabcdef);NSETW(SWZ,1,L'x',1,0,wzerofill);NSETW(SWZ,1,L'x',0,0,wzerofill);
        fillw(w);memcpy(w,L"a",2*sizeof(*w));errno=0;r=p_wcsnset_s(w,2,L'x',1);e=errno;chkw("wcsnset-one2",r,e,0,w,wonex,12);
        fillw(w);memcpy(w,L"a",2*sizeof(*w));errno=0;r=p_wcsnset_s(w,1,L'x',1);e=errno;chkw("wcsnset-one1",r,e,EINVAL,w,wone1err,12);fillw(w);memcpy(w,L"a",2*sizeof(*w));errno=0;r=p_wcsset_s(w,2,L'x');e=errno;chkw("wcsset-one2",r,e,0,w,wonex,12);
        NSETW(SWABCDEF,7,L'x',(size_t)-1,0,wx);SETW(SWZ,1,L'x',0,wzerofill);
        SETW(SWABCDEF,7,0x1ff,0,wff);NSETW(SWABCDEF,7,0x1ff,2,0,wff2);
        CWEU(p_wcsset_s,SWABCDEF,7,L'x',0,7,wx);CWE(p_wcsnset_s,SWABCDEF,7,L'x',2,0,7,wxx2);CWE(p_wcsnset_s,SWABCDEF,4,L'x',0,EINVAL,EINVAL,wcount0err);CWEU(p_wcsset_s,SWABCDEF,6,L'x',EINVAL,EINVAL,werrset);
        errno=0;r=p_strnset_s(NULL,1,'x',0);e=errno;ok(r==EINVAL,"strnset-null10 ret=%d\n",r);ok(e==EINVAL,"strnset-null10 errno=%d\n",e);
        errno=0;r=p_strnset_s(NULL,0,'x',1);e=errno;ok(r==EINVAL,"strnset-null01 ret=%d\n",r);ok(e==EINVAL,"strnset-null01 errno=%d\n",e);
        errno=0;r=p_wcsnset_s(NULL,1,L'x',0);e=errno;ok(r==EINVAL,"wcsnset-null10 ret=%d\n",r);ok(e==EINVAL,"wcsnset-null10 errno=%d\n",e);
        errno=0;r=p_wcsnset_s(NULL,0,L'x',1);e=errno;ok(r==EINVAL,"wcsnset-null01 ret=%d\n",r);ok(e==EINVAL,"wcsnset-null01 errno=%d\n",e);
        errno=0;r=p_strset_s(NULL,1,'x');e=errno;ok(r==EINVAL,"strset-null ret=%d\n",r);ok(e==EINVAL,"strset-null errno=%d\n",e);
        errno=0;r=p_strnset_s(NULL,1,'x',1);e=errno;ok(r==EINVAL,"strnset-null ret=%d\n",r);ok(e==EINVAL,"strnset-null errno=%d\n",e);
        errno=0;r=p_strnset_s(NULL,0,'x',0);e=errno;ok(r==0,"strnset-null000 ret=%d\n",r);ok(e==0,"strnset-null000 errno=%d\n",e);
        errno=0;r=p_wcsset_s(NULL,1,L'x');e=errno;ok(r==EINVAL,"wcsset-null ret=%d\n",r);ok(e==EINVAL,"wcsset-null errno=%d\n",e);
        errno=0;r=p_wcsnset_s(NULL,1,L'x',1);e=errno;ok(r==EINVAL,"wcsnset-null ret=%d\n",r);ok(e==EINVAL,"wcsnset-null errno=%d\n",e);
        errno=0;r=p_wcsnset_s(NULL,0,L'x',0);e=errno;ok(r==0,"wcsnset-null000 ret=%d\n",r);ok(e==0,"wcsnset-null000 errno=%d\n",e);
        SET8(SABCDEF,7,0,0,cszero);NSET8(SABCDEF,7,0,1,0,cszero1);NSET8(SABCDEF,7,0,3,0,cszero3);NSET8(SABCDEF,7,0,10,0,cszero);
        NSET8(SABCDEF,6,'x',5,EINVAL,serrset);NSET8(SABCDEF,6,'x',6,EINVAL,serrset);NSET8(SABCDEF,7,'x',5,0,sx5);NSET8(SABCDEF,10,'x',9,0,sx);
        SETW(SWABCDEF,7,0,0,wszero);NSETW(SWABCDEF,7,0,1,0,wszero1);NSETW(SWABCDEF,7,0,3,0,wszero3);NSETW(SWABCDEF,7,0,10,0,wszero);
        NSETW(SWABCDEF,6,L'x',5,EINVAL,werrset);NSETW(SWABCDEF,6,L'x',6,EINVAL,werrset);NSETW(SWABCDEF,7,L'x',5,0,wx5);NSETW(SWABCDEF,10,L'x',9,0,wx);
        SET8(SZ,0,'x',EINVAL,czerofill);SETW(SWZ,0,L'x',EINVAL,wzerofill);
        NSET8(SQ,4,'x',10,EINVAL,cqxxerr);NSET8(SQ,4,'x',0,EINVAL,cq0err);SET8(SQ,4,'x',EINVAL,cqxxerr);
        NSETW(SWQ,4,L'x',10,EINVAL,wqxxerr);NSETW(SWQ,4,L'x',0,EINVAL,wq0err);SETW(SWQ,4,L'x',EINVAL,wqxxerr);
        SABCDEF;errno=7;r=p_strnset_s(c,6,'x',2);e=errno;chk8e("strnset-unterm-errno",r,e,EINVAL,EINVAL,c,serrnset,12);
        SWABCDEF;errno=7;r=p_wcsnset_s(w,6,L'x',2);e=errno;chkwe("wcsnset-unterm-errno",r,e,EINVAL,EINVAL,w,werrnset,12);
        SABCDEF;errno=7;r=p_strnset_s(c,7,'x',0);e=errno;chk8e("strnset-count0-errno",r,e,7,0,c,abcdef,12);
        SWABCDEF;errno=7;r=p_wcsnset_s(w,7,L'x',0);e=errno;chkwe("wcsnset-count0-errno",r,e,7,0,w,wabcdef,12);
        errno=7;r=p_strnset_s(NULL,0,'x',0);e=errno;ok(r==0,"strnset-null000-errno ret=%d\n",r);ok(e==7,"strnset-null000-errno errno=%d\n",e);
        errno=7;r=p_wcsnset_s(NULL,0,L'x',0);e=errno;ok(r==0,"wcsnset-null000-errno ret=%d\n",r);ok(e==7,"wcsnset-null000-errno errno=%d\n",e);
        errno=7;r=p_strset_s(NULL,1,'x');e=errno;ok(r==EINVAL,"strset-null-errno ret=%d\n",r);ok(e==EINVAL,"strset-null-errno errno=%d\n",e);
        errno=7;r=p_wcsset_s(NULL,1,L'x');e=errno;ok(r==EINVAL,"wcsset-null-errno ret=%d\n",r);ok(e==EINVAL,"wcsset-null-errno errno=%d\n",e);
#undef SET8
#undef NSET8
#undef SETW
#undef NSETW
    }
}
