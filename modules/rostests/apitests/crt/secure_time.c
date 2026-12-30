/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure time conversion functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

typedef int (CDECL *ASCTIME8)(char *, size_t, const struct tm *);
typedef int (CDECL *ASCTIMEW)(wchar_t *, size_t, const struct tm *);
typedef int (CDECL *GMTIME32)(struct tm *, const __time32_t *);
typedef int (CDECL *GMTIME64)(struct tm *, const __time64_t *);
typedef int (CDECL *LTIME32)(struct tm *, const __time32_t *);
typedef int (CDECL *LTIME64)(struct tm *, const __time64_t *);
typedef int (CDECL *CTIME32)(char *, size_t, const __time32_t *);
typedef int (CDECL *CTIME64)(char *, size_t, const __time64_t *);
typedef int (CDECL *WCTIME32)(wchar_t *, size_t, const __time32_t *);
typedef int (CDECL *WCTIME64)(wchar_t *, size_t, const __time64_t *);
typedef int (CDECL *STIME8)(char *, size_t);
typedef int (CDECL *STIMEW)(wchar_t *, size_t);
typedef __time32_t (CDECL *MKGMT32)(struct tm *);
typedef __time64_t (CDECL *MKGMT64)(struct tm *);
static ASCTIME8 p_asctime_s; static ASCTIMEW p_wasctime_s;
static GMTIME32 p_gmtime32_s; static GMTIME64 p_gmtime64_s;
static LTIME32 p_localtime32_s; static LTIME64 p_localtime64_s;
static CTIME32 p_ctime32_s; static CTIME64 p_ctime64_s;
static WCTIME32 p_wctime32_s; static WCTIME64 p_wctime64_s;
static STIME8 p_strdate_s,p_strtime_s; static STIMEW p_wstrdate_s,p_wstrtime_s;
static MKGMT32 p_mkgmtime32; static MKGMT64 p_mkgmtime64;

static int load(void)
{
    HMODULE m = GetModuleHandleA(TEST_DLL_NAME);
    if(!m) return 0;
    p_asctime_s=(ASCTIME8)GetProcAddress(m,"asctime_s");
    p_wasctime_s=(ASCTIMEW)GetProcAddress(m,"_wasctime_s");
    p_gmtime32_s=(GMTIME32)GetProcAddress(m,"_gmtime32_s");
    p_gmtime64_s=(GMTIME64)GetProcAddress(m,"_gmtime64_s");
    p_localtime32_s=(LTIME32)GetProcAddress(m,"_localtime32_s");
    p_localtime64_s=(LTIME64)GetProcAddress(m,"_localtime64_s");
    p_ctime32_s=(CTIME32)GetProcAddress(m,"_ctime32_s");
    p_ctime64_s=(CTIME64)GetProcAddress(m,"_ctime64_s");
    p_wctime32_s=(WCTIME32)GetProcAddress(m,"_wctime32_s");
    p_wctime64_s=(WCTIME64)GetProcAddress(m,"_wctime64_s");
    p_strdate_s=(STIME8)GetProcAddress(m,"_strdate_s");
    p_strtime_s=(STIME8)GetProcAddress(m,"_strtime_s");
    p_wstrdate_s=(STIMEW)GetProcAddress(m,"_wstrdate_s");
    p_wstrtime_s=(STIMEW)GetProcAddress(m,"_wstrtime_s");
    p_mkgmtime32=(MKGMT32)GetProcAddress(m,"_mkgmtime32");
    p_mkgmtime64=(MKGMT64)GetProcAddress(m,"_mkgmtime64");
    return p_asctime_s && p_wasctime_s && p_gmtime32_s && p_gmtime64_s &&
        p_localtime32_s && p_localtime64_s && p_ctime32_s && p_ctime64_s && p_wctime32_s && p_wctime64_s &&
        p_strdate_s && p_strtime_s && p_wstrdate_s && p_wstrtime_s &&
        p_mkgmtime32 && p_mkgmtime64;
}
static struct tm base_tm(void)
{
    struct tm t;memset(&t,0,sizeof(t));t.tm_sec=5;t.tm_min=4;t.tm_hour=3;t.tm_mday=2;t.tm_mon=0;t.tm_year=102;t.tm_wday=3;return t;
}
static void asc_success8(void)
{
    char b[30];struct tm t=base_tm();int r,e;
    memset(b,0x6d,sizeof(b));errno=0;r=p_asctime_s(b,26,&t);e=errno;
    ok(r==0,"asc8 ret=%d\n",r);ok(e==0,"asc8 errno=%d\n",e);ok(!memcmp(b,"Wed Jan 02 03:04:05 2002\n",26),"asc8 timestamp differs\n");ok(b[26]==0x6d,"asc8 sentinel=%02x\n",(unsigned char)b[26]);
}
static void asc_successw(void)
{
    wchar_t b[30];struct tm t=base_tm();int r,e;
    memset(b,0x6d,sizeof(b));errno=0;r=p_wasctime_s(b,26,&t);e=errno;
    ok(r==0,"ascw ret=%d\n",r);ok(e==0,"ascw errno=%d\n",e);ok(!memcmp(b,L"Wed Jan 02 03:04:05 2002\n",26 * sizeof(*b)),"ascw timestamp differs\n");ok(b[26]==0x6d6d,"ascw sentinel=%04x\n",(unsigned)b[26]);
}
static void asc_case8(const char *tag,size_t size,struct tm *t,int want)
{
    char b[32];int r,e;memset(b,0x6d,sizeof(b));errno=0;r=p_asctime_s(b,size,t);e=errno;
    ok(r==want,"asc8-%s ret=%d want=%d\n",tag,r,want);ok(e==want,"asc8-%s errno=%d want=%d\n",tag,e,want);if(want)ok(b[0]==0,"asc8-%s first=%02x\n",tag,(unsigned char)b[0]);else ok(b[0]!=0,"asc8-%s first=%02x\n",tag,(unsigned char)b[0]);
}
static void asc_casew(const char *tag,size_t size,struct tm *t,int want)
{
    wchar_t b[32];int r,e;memset(b,0x6d,sizeof(b));errno=0;r=p_wasctime_s(b,size,t);e=errno;
    ok(r==want,"ascw-%s ret=%d want=%d\n",tag,r,want);ok(e==want,"ascw-%s errno=%d want=%d\n",tag,e,want);if(want)ok(b[0]==0,"ascw-%s first=%04x\n",tag,(unsigned)b[0]);else ok(b[0]!=0,"ascw-%s first=%04x\n",tag,(unsigned)b[0]);
}
static void asc_invalid8(void)
{
    struct tm t=base_tm();int r,e;char b[8];
    errno=0;r=p_asctime_s(NULL,26,&t);e=errno;ok(r==EINVAL,"asc8-nullout ret=%d\n",r);ok(e==EINVAL,"asc8-nullout errno=%d\n",e);
    memset(b,0x6d,sizeof(b));errno=0;r=p_asctime_s(b,0,&t);e=errno;ok(r==EINVAL,"asc8-size0 ret=%d\n",r);ok(e==EINVAL,"asc8-size0 errno=%d\n",e);ok(b[0]==0x6d,"asc8-size0 first=%02x\n",(unsigned char)b[0]);
    asc_case8("size25",25,&t,EINVAL);
    asc_case8("nulltm",26,NULL,EINVAL);
#define C(n,f,v) t=base_tm();t.f=v;asc_case8(n,26,&t,EINVAL)
    C("secneg",tm_sec,-1);C("sec60",tm_sec,60);C("min60",tm_min,60);C("hour24",tm_hour,24);C("mon12",tm_mon,12);C("wday7",tm_wday,7);C("yearneg",tm_year,-1);C("mday0",tm_mday,0);C("mday32",tm_mday,32);
    t.tm_mon=1;t.tm_mday=29;t.tm_year=101;asc_case8("nonleap",26,&t,EINVAL);
    t=base_tm();t.tm_mon=1;t.tm_mday=29;t.tm_year=100;asc_case8("leapvalid",26,&t,0);
#undef C
}
static void asc_invalidw(void)
{
    struct tm t=base_tm();int r,e;wchar_t b[8];
    errno=0;r=p_wasctime_s(NULL,26,&t);e=errno;ok(r==EINVAL,"ascw-nullout ret=%d\n",r);ok(e==EINVAL,"ascw-nullout errno=%d\n",e);
    memset(b,0x6d,sizeof(b));errno=0;r=p_wasctime_s(b,0,&t);e=errno;ok(r==EINVAL,"ascw-size0 ret=%d\n",r);ok(e==EINVAL,"ascw-size0 errno=%d\n",e);ok(b[0]!=0,"ascw-size0 cleared\n");
    asc_casew("size25",25,&t,EINVAL);asc_casew("nulltm",26,NULL,EINVAL);
    t.tm_mday=0;asc_casew("mday0",26,&t,EINVAL);
    t=base_tm();t.tm_mon=1;t.tm_mday=29;t.tm_year=101;asc_casew("nonleap",26,&t,EINVAL);
    t=base_tm();t.tm_mon=1;t.tm_mday=29;t.tm_year=100;asc_casew("leapvalid",26,&t,0);
}

static void gm_valid(const char *tag,int is64,__time64_t v,int sec,int min,int hour,int mday,int mon,int year,int wday,int yday)
{
    struct tm out;int r,e;__time32_t v32=(__time32_t)v;
    memset(&out,0x6d,sizeof(out));errno=0;
    r=is64?p_gmtime64_s(&out,&v):p_gmtime32_s(&out,&v32);e=errno;
    ok(r==0,"gm%s-%s ret=%d\n",is64?"64":"32",tag,r);ok(e==0,"gm%s-%s errno=%d\n",is64?"64":"32",tag,e);
    ok(out.tm_sec==sec,"gm%s-%s sec=%d\n",is64?"64":"32",tag,out.tm_sec);
    ok(out.tm_min==min,"gm%s-%s min=%d\n",is64?"64":"32",tag,out.tm_min);
    ok(out.tm_hour==hour,"gm%s-%s hour=%d\n",is64?"64":"32",tag,out.tm_hour);
    ok(out.tm_mday==mday,"gm%s-%s mday=%d\n",is64?"64":"32",tag,out.tm_mday);
    ok(out.tm_mon==mon,"gm%s-%s mon=%d\n",is64?"64":"32",tag,out.tm_mon);
    ok(out.tm_year==year,"gm%s-%s year=%d\n",is64?"64":"32",tag,out.tm_year);
    ok(out.tm_wday==wday,"gm%s-%s wday=%d\n",is64?"64":"32",tag,out.tm_wday);
    ok(out.tm_yday==yday,"gm%s-%s yday=%d\n",is64?"64":"32",tag,out.tm_yday);
    ok(out.tm_isdst==0,"gm%s-%s isdst=%d\n",is64?"64":"32",tag,out.tm_isdst);
}
static int tm_invalid(const struct tm *t)
{
    return t->tm_sec==-1&&t->tm_min==-1&&t->tm_hour==-1&&t->tm_mday==-1&&t->tm_mon==-1&&t->tm_year==-1&&t->tm_wday==-1&&t->tm_yday==-1&&t->tm_isdst==-1;
}
static void gm_invalid(const char *tag,int is64,__time64_t v,int want)
{
    struct tm out;int r,e;__time32_t v32=(__time32_t)v;
    memset(&out,0,sizeof(out));errno=0;
    r=is64?p_gmtime64_s(&out,&v):p_gmtime32_s(&out,&v32);e=errno;
    ok(r==want,"gm%s-%s ret=%d want=%d\n",is64?"64":"32",tag,r,want);
    ok(e==want,"gm%s-%s errno=%d want=%d\n",is64?"64":"32",tag,e,want);
    if(want)ok(tm_invalid(&out),"gm%s-%s invalid fields\n",is64?"64":"32",tag);
}
static void gm_tests(void)
{
    struct tm out;int r,e;__time32_t z32=0;__time64_t z64=0;
    gm_valid("zero32",0,0,0,0,0,1,0,70,4,0);
    gm_valid("zero64",1,0,0,0,0,1,0,70,4,0);
    gm_valid("billion32",0,1000000000,40,46,1,9,8,101,0,251);
    gm_valid("billion64",1,1000000000,40,46,1,9,8,101,0,251);
    gm_valid("max32",0,2147483647,7,14,3,19,0,138,2,18);
    gm_valid("maxedge64",1,32535244799,59,59,7,1,0,1101,4,0);
    gm_valid("abovemaxedge64",1,32535244800,0,0,8,1,0,1101,4,0);
    gm_valid("msvcrtmax64",1,32535291599,59,59,20,1,0,1101,4,0);
    gm_invalid("abovemsvcrtmax64",1,32535291600,EINVAL);
    gm_valid("neg1-32",0,-1,-1,0,0,1,0,70,4,0);
    gm_valid("neg61-32",0,-61,-1,-1,0,1,0,70,4,0);
    gm_valid("neg3601-32",0,-3601,-1,0,-1,1,0,70,4,0);
    gm_valid("neg43200-32",0,-43200,0,0,-12,1,0,70,4,0);
    gm_valid("neg1-64",1,-1,59,59,23,31,11,69,4,364);
    gm_valid("neg61-64",1,-61,59,58,23,31,11,69,4,364);
    gm_valid("neg3601-64",1,-3601,59,59,22,31,11,69,4,364);
    gm_valid("neg43200-64",1,-43200,0,0,12,31,11,69,4,364);
    gm_invalid("neg43201-32",0,-43201,EINVAL);
    gm_invalid("neg43201-64",1,-43201,EINVAL);
    memset(&out,0,sizeof(out));errno=0;r=p_gmtime32_s(&out,NULL);e=errno;
    ok(r==EINVAL,"gm32-nulltime ret=%d\n",r);ok(e==EINVAL,"gm32-nulltime errno=%d\n",e);ok(tm_invalid(&out),"gm32-nulltime invalid fields\n");
    memset(&out,0,sizeof(out));errno=0;r=p_gmtime64_s(&out,NULL);e=errno;
    ok(r==EINVAL,"gm64-nulltime ret=%d\n",r);ok(e==EINVAL,"gm64-nulltime errno=%d\n",e);ok(tm_invalid(&out),"gm64-nulltime invalid fields\n");
    errno=0;r=p_gmtime32_s(NULL,&z32);e=errno;ok(r==EINVAL,"gm32-nullout ret=%d\n",r);ok(e==EINVAL,"gm32-nullout errno=%d\n",e);
    errno=0;r=p_gmtime64_s(NULL,&z64);e=errno;ok(r==EINVAL,"gm64-nullout ret=%d\n",r);ok(e==EINVAL,"gm64-nullout errno=%d\n",e);
}


static void ct_case8(const char *tag,int is64,__time64_t v,size_t size,int want,int wanterr,int first,int nulltime)
{
    char b[32];int r,e;__time32_t v32=(__time32_t)v;
    memset(b,0x6d,sizeof(b));errno=0;
    if(is64)r=p_ctime64_s(b,size,nulltime?NULL:&v);
    else r=p_ctime32_s(b,size,nulltime?NULL:&v32);
    e=errno;
    ok(r==want,"ct8-%s ret=%d want=%d\n",tag,r,want);
    ok(e==wanterr,"ct8-%s errno=%d want=%d\n",tag,e,wanterr);
    ok((unsigned char)b[0]==first,"ct8-%s first=%02x want=%02x\n",tag,(unsigned char)b[0],first);
}
static void ct_casew(const char *tag,int is64,__time64_t v,size_t size,int want,int wanterr,int first,int nulltime)
{
    wchar_t b[32];int r,e;__time32_t v32=(__time32_t)v;
    memset(b,0x6d,sizeof(b));errno=0;
    if(is64)r=p_wctime64_s(b,size,nulltime?NULL:&v);
    else r=p_wctime32_s(b,size,nulltime?NULL:&v32);
    e=errno;
    ok(r==want,"ctw-%s ret=%d want=%d\n",tag,r,want);
    ok(e==wanterr,"ctw-%s errno=%d want=%d\n",tag,e,wanterr);
    ok((unsigned)b[0]==first,"ctw-%s first=%04x want=%02x\n",tag,(unsigned)b[0],first);
}
static int ct_shape8(const char *b)
{
    return memchr(b, 0, 26) == b + 25 && b[24]=='\n'&&b[25]=='\0';
}
static int ct_shapew(const wchar_t *b)
{
    return wmemchr(b, 0, 26) == b + 25 && b[24]==L'\n'&&b[25]==0;
}
static int ct_equal8w(const char *a,const wchar_t *w)
{
    int i;
    for(i=0;i<26;i++)if((unsigned char)a[i]!=(unsigned)w[i])return 0;
    return 1;
}
static void ct_success(void)
{
    char a32[32],a64[32];wchar_t w32[32],w64[32];
    __time32_t v32=1000000000;__time64_t v64=1000000000;int r32,r64,rw32,rw64,e;
    memset(a32,0x6d,sizeof(a32));memset(a64,0x6d,sizeof(a64));memset(w32,0x6d,sizeof(w32));memset(w64,0x6d,sizeof(w64));
    errno=0;r32=p_ctime32_s(a32,26,&v32);e=errno;ok(r32==0,"ct8-success32 ret=%d\n",r32);ok(e==0,"ct8-success32 errno=%d\n",e);
    errno=0;r64=p_ctime64_s(a64,26,&v64);e=errno;ok(r64==0,"ct8-success64 ret=%d\n",r64);ok(e==0,"ct8-success64 errno=%d\n",e);
    errno=0;rw32=p_wctime32_s(w32,26,&v32);e=errno;ok(rw32==0,"ctw-success32 ret=%d\n",rw32);ok(e==0,"ctw-success32 errno=%d\n",e);
    errno=0;rw64=p_wctime64_s(w64,26,&v64);e=errno;ok(rw64==0,"ctw-success64 ret=%d\n",rw64);ok(e==0,"ctw-success64 errno=%d\n",e);
    ok(ct_shape8(a32),"ct8-shape32 invalid\n");ok(ct_shape8(a64),"ct8-shape64 invalid\n");
    ok(ct_shapew(w32),"ctw-shape32 invalid\n");ok(ct_shapew(w64),"ctw-shape64 invalid\n");
    ok(!memcmp(a32,a64,26),"ct8-3264 differ\n");
    ok(ct_equal8w(a32,w32),"ct-32 narrow/wide differ\n");ok(ct_equal8w(a64,w64),"ct-64 narrow/wide differ\n");
    ok(a32[26]==0x6d,"ct8-sentinel32=%02x\n",(unsigned char)a32[26]);ok(a64[26]==0x6d,"ct8-sentinel64=%02x\n",(unsigned char)a64[26]);
    ok(w32[26]==0x6d6d,"ctw-sentinel32=%04x\n",(unsigned)w32[26]);ok(w64[26]==0x6d6d,"ctw-sentinel64=%04x\n",(unsigned)w64[26]);
}
static void ct_invalid(void)
{
    __time32_t v32=1000000000;__time64_t v64=1000000000;int r,e;
    ct_case8("size0-32",0,v64,0,EINVAL,EINVAL,0x6d,0);ct_case8("size1-32",0,v64,1,EINVAL,EINVAL,0,0);ct_case8("size25-32",0,v64,25,EINVAL,EINVAL,0,0);
    ct_case8("nulltime-32",0,v64,26,EINVAL,EINVAL,0,1);ct_case8("negative-32",0,-1,26,EINVAL,EINVAL,0,0);
    ct_case8("size0-64",1,v64,0,EINVAL,EINVAL,0x6d,0);ct_case8("size1-64",1,v64,1,EINVAL,EINVAL,0,0);ct_case8("size25-64",1,v64,25,EINVAL,EINVAL,0,0);
    ct_case8("nulltime-64",1,v64,26,EINVAL,EINVAL,0,1);ct_case8("negative-64",1,-1,26,EINVAL,EINVAL,0,0);
    ct_casew("size0-32",0,v64,0,EINVAL,EINVAL,0x6d6d,0);ct_casew("size1-32",0,v64,1,EINVAL,EINVAL,0,0);ct_casew("size25-32",0,v64,25,EINVAL,EINVAL,0,0);
    ct_casew("nulltime-32",0,v64,26,EINVAL,EINVAL,0,1);ct_casew("negative-32",0,-1,26,EINVAL,EINVAL,0,0);
    ct_casew("size0-64",1,v64,0,EINVAL,EINVAL,0x6d6d,0);ct_casew("size1-64",1,v64,1,EINVAL,EINVAL,0,0);ct_casew("size25-64",1,v64,25,EINVAL,EINVAL,0,0);
    ct_casew("nulltime-64",1,v64,26,EINVAL,EINVAL,0,1);ct_casew("negative-64",1,-1,26,EINVAL,EINVAL,0,0);
    errno=0;r=p_ctime32_s(NULL,26,&v32);e=errno;ok(r==EINVAL,"ct8-nullout32 ret=%d\n",r);ok(e==EINVAL,"ct8-nullout32 errno=%d\n",e);
    errno=0;r=p_ctime64_s(NULL,26,&v64);e=errno;ok(r==EINVAL,"ct8-nullout64 ret=%d\n",r);ok(e==EINVAL,"ct8-nullout64 errno=%d\n",e);
    errno=0;r=p_wctime32_s(NULL,26,&v32);e=errno;ok(r==EINVAL,"ctw-nullout32 ret=%d\n",r);ok(e==EINVAL,"ctw-nullout32 errno=%d\n",e);
    errno=0;r=p_wctime64_s(NULL,26,&v64);e=errno;ok(r==EINVAL,"ctw-nullout64 ret=%d\n",r);ok(e==EINVAL,"ctw-nullout64 errno=%d\n",e);
}


static void lt_valid(const char *tag,int is64,__time64_t v,int sec,int min,int hour,int mday,int mon,int year,int wday,int yday)
{
    struct tm out;int r,e;__time32_t v32=(__time32_t)v;
    memset(&out,0x6d,sizeof(out));errno=0;
    r=is64?p_localtime64_s(&out,&v):p_localtime32_s(&out,&v32);e=errno;
    ok(r==0,"lt%s-%s ret=%d\n",is64?"64":"32",tag,r);ok(e==0,"lt%s-%s errno=%d\n",is64?"64":"32",tag,e);
    ok(out.tm_sec==sec,"lt%s-%s sec=%d\n",is64?"64":"32",tag,out.tm_sec);
    ok(out.tm_min==min,"lt%s-%s min=%d\n",is64?"64":"32",tag,out.tm_min);
    ok(out.tm_hour==hour,"lt%s-%s hour=%d\n",is64?"64":"32",tag,out.tm_hour);
    ok(out.tm_mday==mday,"lt%s-%s mday=%d\n",is64?"64":"32",tag,out.tm_mday);
    ok(out.tm_mon==mon,"lt%s-%s mon=%d\n",is64?"64":"32",tag,out.tm_mon);
    ok(out.tm_year==year,"lt%s-%s year=%d\n",is64?"64":"32",tag,out.tm_year);
    ok(out.tm_wday==wday,"lt%s-%s wday=%d\n",is64?"64":"32",tag,out.tm_wday);
    ok(out.tm_yday==yday,"lt%s-%s yday=%d\n",is64?"64":"32",tag,out.tm_yday);
    ok(out.tm_isdst==0,"lt%s-%s isdst=%d\n",is64?"64":"32",tag,out.tm_isdst);
}
static void lt_invalid(const char *tag,int is64,__time64_t v,int nulltime)
{
    struct tm out;int r,e;__time32_t v32=(__time32_t)v;
    memset(&out,0,sizeof(out));errno=0;
    r=is64?p_localtime64_s(&out,nulltime?NULL:&v):p_localtime32_s(&out,nulltime?NULL:&v32);e=errno;
    ok(r==EINVAL,"lt%s-%s ret=%d\n",is64?"64":"32",tag,r);
    ok(e==EINVAL,"lt%s-%s errno=%d\n",is64?"64":"32",tag,e);
    ok(tm_invalid(&out),"lt%s-%s invalid fields\n",is64?"64":"32",tag);
}
static void lt_tests(void)
{
    int r,e;__time32_t z32=0;__time64_t z64=0,max64=((__time64_t)0x00000007<<32)|0x93406fff;
    const char *zone = getenv("TZ");
    char *saved = zone ? _strdup(zone) : NULL;

    ok(!zone || saved, "Cannot save TZ\n");
    if (zone && !saved) return;
    r = _putenv_s("TZ", "UTC0");
    ok(!r, "Cannot select UTC, ret=%d\n", r);
    if (r) { free(saved); return; }
    _tzset();
    lt_valid("zero32",0,0,0,0,0,1,0,70,4,0);
    lt_valid("zero64",1,0,0,0,0,1,0,70,4,0);
    lt_valid("billion32",0,1000000000,40,46,1,9,8,101,0,251);
    lt_valid("billion64",1,1000000000,40,46,1,9,8,101,0,251);
    lt_valid("max32",0,2147483647,7,14,3,19,0,138,2,18);
    lt_valid("max64",1,max64,59,59,7,1,0,1101,4,0);
    lt_invalid("neg1-32",0,-1,0);lt_invalid("neg1-64",1,-1,0);
    lt_invalid("neg43200-32",0,-43200,0);lt_invalid("neg43200-64",1,-43200,0);
    lt_invalid("maxplus64",1,max64+1,0);
    lt_invalid("nulltime-32",0,0,1);lt_invalid("nulltime-64",1,0,1);
    errno=0;r=p_localtime32_s(NULL,&z32);e=errno;ok(r==EINVAL,"lt32-nullout ret=%d\n",r);ok(e==EINVAL,"lt32-nullout errno=%d\n",e);
    errno=0;r=p_localtime64_s(NULL,&z64);e=errno;ok(r==EINVAL,"lt64-nullout ret=%d\n",r);ok(e==EINVAL,"lt64-nullout errno=%d\n",e);
    r = _putenv_s("TZ", saved ? saved : "");
    ok(!r, "Cannot restore TZ, ret=%d\n", r);
    _tzset();
    free(saved);
}


static int digit8(char c){return c>='0'&&c<='9';}
static int digitw(wchar_t c){return c>=L'0'&&c<=L'9';}
static int st_shape8(const char *b,int date)
{
    int i,v;
    if(b[8]||b[2]!=(date?'/':':')||b[5]!=(date?'/':':'))return 0;
    for(i=0;i<8;i++)if(i!=2&&i!=5&&!digit8(b[i]))return 0;
    if(date){v=(b[0]-'0')*10+b[1]-'0';if(v<1||v>12)return 0;v=(b[3]-'0')*10+b[4]-'0';return v>=1&&v<=31;}
    v=(b[0]-'0')*10+b[1]-'0';if(v>23)return 0;v=(b[3]-'0')*10+b[4]-'0';if(v>59)return 0;v=(b[6]-'0')*10+b[7]-'0';return v<=59;
}
static int st_shapew(const wchar_t *b,int date)
{
    int i,v;
    if(b[8]||b[2]!=(date?L'/':L':')||b[5]!=(date?L'/':L':'))return 0;
    for(i=0;i<8;i++)if(i!=2&&i!=5&&!digitw(b[i]))return 0;
    if(date){v=(b[0]-L'0')*10+b[1]-L'0';if(v<1||v>12)return 0;v=(b[3]-L'0')*10+b[4]-L'0';return v>=1&&v<=31;}
    v=(b[0]-L'0')*10+b[1]-L'0';if(v>23)return 0;v=(b[3]-L'0')*10+b[4]-L'0';if(v>59)return 0;v=(b[6]-L'0')*10+b[7]-L'0';return v<=59;
}
static void st_success8(const char *tag,STIME8 fn,int date,size_t size)
{
    char b[12];int r,e;memset(b,0x6d,sizeof(b));errno=0;r=fn(b,size);e=errno;
    ok(r==0,"st8-%s ret=%d\n",tag,r);ok(e==0,"st8-%s errno=%d\n",tag,e);ok(st_shape8(b,date),"st8-%s shape\n",tag);
    ok(b[9]==0x6d,"st8-%s sentinel=%02x\n",tag,(unsigned char)b[9]);
}
static void st_successw(const char *tag,STIMEW fn,int date,size_t size)
{
    wchar_t b[12];int r,e;memset(b,0x6d,sizeof(b));errno=0;r=fn(b,size);e=errno;
    ok(r==0,"stw-%s ret=%d\n",tag,r);ok(e==0,"stw-%s errno=%d\n",tag,e);ok(st_shapew(b,date),"stw-%s shape\n",tag);
    ok(b[9]==0x6d6d,"stw-%s sentinel=%04x\n",tag,(unsigned)b[9]);
}
static void st_case8(const char *tag,STIME8 fn,size_t size,int first,int want)
{
    char b[12];int r,e;memset(b,0x6d,sizeof(b));errno=0;r=fn(b,size);e=errno;
    ok(r==want,"st8-%s ret=%d want=%d\n",tag,r,want);ok(e==want,"st8-%s errno=%d want=%d\n",tag,e,want);ok((unsigned char)b[0]==first,"st8-%s first=%02x want=%02x\n",tag,(unsigned char)b[0],first);
}
static void st_casew(const char *tag,STIMEW fn,size_t size,int first,int want)
{
    wchar_t b[12];int r,e;memset(b,0x6d,sizeof(b));errno=0;r=fn(b,size);e=errno;
    ok(r==want,"stw-%s ret=%d want=%d\n",tag,r,want);ok(e==want,"stw-%s errno=%d want=%d\n",tag,e,want);ok((unsigned)b[0]==first,"stw-%s first=%04x want=%02x\n",tag,(unsigned)b[0],first);
}
static void st_one8(const char *name,STIME8 fn,int date)
{
    char tag[40];int r,e;
#define S8(n,size,first,want) do{strcpy(tag,name);strcat(tag,n);st_case8(tag,fn,size,first,want);}while(0)
#define V8(n,size) do{strcpy(tag,name);strcat(tag,n);st_success8(tag,fn,date,size);}while(0)
    S8("-size0",0,0x6d,EINVAL);S8("-size1",1,0,ERANGE);S8("-size8",8,0,ERANGE);V8("-size9",9);V8("-size10",10);
    errno=0;r=fn(NULL,9);e=errno;strcpy(tag,name);strcat(tag,"-nullout");ok(r==EINVAL,"st8-%s ret=%d\n",tag,r);ok(e==EINVAL,"st8-%s errno=%d\n",tag,e);
#undef S8
#undef V8
}
static void st_onew(const char *name,STIMEW fn,int date)
{
    char tag[40];int r,e;
#define SW(n,size,first,want) do{strcpy(tag,name);strcat(tag,n);st_casew(tag,fn,size,first,want);}while(0)
#define VW(n,size) do{strcpy(tag,name);strcat(tag,n);st_successw(tag,fn,date,size);}while(0)
    SW("-size0",0,0x6d6d,EINVAL);SW("-size1",1,0,ERANGE);SW("-size8",8,0,ERANGE);VW("-size9",9);VW("-size10",10);
    errno=0;r=fn(NULL,9);e=errno;strcpy(tag,name);strcat(tag,"-nullout");ok(r==EINVAL,"stw-%s ret=%d\n",tag,r);ok(e==EINVAL,"stw-%s errno=%d\n",tag,e);
#undef SW
#undef VW
}
static void st_tests(void)
{
    st_one8("date",p_strdate_s,1);st_one8("time",p_strtime_s,0);st_onew("wdate",p_wstrdate_s,1);st_onew("wtime",p_wstrtime_s,0);
}


static struct tm mk_input(int year,int mon,int mday,int hour,int min,int sec,int isdst)
{
    struct tm t;memset(&t,0,sizeof(t));t.tm_year=year;t.tm_mon=mon;t.tm_mday=mday;t.tm_hour=hour;t.tm_min=min;t.tm_sec=sec;t.tm_isdst=isdst;t.tm_wday=99;t.tm_yday=99;return t;
}
static void mk_valid(const char *tag,int is64,struct tm in,__time64_t want,int sec,int min,int hour,int mday,int mon,int year,int wday,int yday)
{
    int e;__time64_t r;
    errno=0;r=is64?p_mkgmtime64(&in):p_mkgmtime32(&in);e=errno;
    ok(r==want,"mk%s-%s ret=%I64d want=%I64d\n",is64?"64":"32",tag,r,want);
    ok(e==0,"mk%s-%s errno=%d\n",is64?"64":"32",tag,e);
    ok(in.tm_sec==sec,"mk%s-%s sec=%d\n",is64?"64":"32",tag,in.tm_sec);
    ok(in.tm_min==min,"mk%s-%s min=%d\n",is64?"64":"32",tag,in.tm_min);
    ok(in.tm_hour==hour,"mk%s-%s hour=%d\n",is64?"64":"32",tag,in.tm_hour);
    ok(in.tm_mday==mday,"mk%s-%s mday=%d\n",is64?"64":"32",tag,in.tm_mday);
    ok(in.tm_mon==mon,"mk%s-%s mon=%d\n",is64?"64":"32",tag,in.tm_mon);
    ok(in.tm_year==year,"mk%s-%s year=%d\n",is64?"64":"32",tag,in.tm_year);
    ok(in.tm_wday==wday,"mk%s-%s wday=%d\n",is64?"64":"32",tag,in.tm_wday);
    ok(in.tm_yday==yday,"mk%s-%s yday=%d\n",is64?"64":"32",tag,in.tm_yday);
    ok(in.tm_isdst==0,"mk%s-%s isdst=%d\n",is64?"64":"32",tag,in.tm_isdst);
}
static void mk_error(const char *tag,int is64,struct tm in,int wanterr)
{
    struct tm original = in;
    int e;__time64_t r;
    errno=0;r=is64?p_mkgmtime64(&in):p_mkgmtime32(&in);e=errno;
    ok(r==-1,"mk%s-%s ret=%I64d want=-1\n",is64?"64":"32",tag,r);
    ok(e==wanterr,"mk%s-%s errno=%d want=%d\n",is64?"64":"32",tag,e,wanterr);
    ok(!memcmp(&in, &original, sizeof(in)), "mk%s-%s changed the input on error\n", is64 ? "64" : "32", tag);
}
static void mk_tests(void)
{
    struct tm t;
    t=mk_input(70,0,1,0,0,0,-1);mk_valid("zero32",0,t,0,0,0,0,1,0,70,4,0);
    t=mk_input(70,0,1,0,0,0,1);mk_valid("zero64",1,t,0,0,0,0,1,0,70,4,0);
    t=mk_input(101,8,9,1,46,40,-1);mk_valid("billion32",0,t,1000000000,40,46,1,9,8,101,0,251);
    t=mk_input(101,8,9,1,46,40,1);mk_valid("billion64",1,t,1000000000,40,46,1,9,8,101,0,251);
    t=mk_input(70,12,1,0,0,0,0);mk_valid("mon12-64",1,t,31536000,0,0,0,1,0,71,5,0);
    t=mk_input(71,-1,1,0,0,0,0);mk_valid("monneg-64",1,t,28857600,0,0,0,1,11,70,2,334);
    t=mk_input(70,0,1,0,0,60,0);mk_valid("sec60-64",1,t,60,0,1,0,1,0,70,4,0);
    t=mk_input(100,1,29,0,0,0,0);mk_valid("leap-64",1,t,951782400,0,0,0,29,1,100,2,59);
    t=mk_input(138,0,19,3,14,7,0);mk_valid("max32",0,t,2147483647,7,14,3,19,0,138,2,18);
    t=mk_input(1100,11,31,23,59,59,0);mk_valid("max64",1,t,32535215999,59,59,23,31,11,1100,3,364);
    t=mk_input(69,11,31,23,59,59,0);mk_valid("minus-one-64",1,t,-1,59,59,23,31,11,69,4,364);
    t=mk_input(69,11,31,23,59,59,0);mk_valid("minus-one-32",0,t,-1,-1,0,0,1,0,70,4,0);
    t=mk_input(1101,0,1,0,0,0,0);mk_valid("year1101-64",1,t,32535216000,0,0,0,1,0,1101,4,0);
    mk_error("year1102-64",1,mk_input(1102,0,1,0,0,0,0),EINVAL);
    mk_error("year3100-64",1,mk_input(3100,0,1,0,0,0,0),EINVAL);
    mk_error("end3001-64",1,mk_input(1101,11,31,23,59,59,0),EINVAL);
    mk_error("over3001-64",1,mk_input(1101,11,32,0,0,0,0),EINVAL);
    t=mk_input(69,11,31,12,0,0,0);mk_valid("min64",1,t,-43200,0,0,12,31,11,69,4,364);
    mk_error("belowmin-64",1,mk_input(69,11,31,11,59,59,0),EINVAL);
    t=mk_input(1101,0,1,7,59,59,0);mk_valid("maxedge64",1,t,32535244799,59,59,7,1,0,1101,4,0);
    t=mk_input(1101,0,1,8,0,0,0);mk_valid("abovemax-64",1,t,32535244800,0,0,8,1,0,1101,4,0);
    t=mk_input(1101,0,1,20,59,59,0);mk_valid("msvcrtmax-64",1,t,32535291599,59,59,20,1,0,1101,4,0);
    mk_error("abovemsvcrtmax-64",1,mk_input(1101,0,1,21,0,0,0),EINVAL);
    t=mk_input(69,11,31,12,0,0,0);mk_valid("min32",0,t,-43200,0,0,-12,1,0,70,4,0);
    mk_error("belowmin-32",0,mk_input(69,11,31,11,59,59,0),EINVAL);
    mk_error("beforeepoch-64",1,mk_input(70,0,0,0,0,0,0),EINVAL);
    mk_error("over32-32",0,mk_input(138,0,19,3,14,8,0),EINVAL);

    mk_error("below-year-range", 1, mk_input(68, 23, 31, 24, 0, 0, -1), EINVAL);
    mk_error("above-year-range", 0, mk_input(1102, -12, 1, 0, 0, 0, -1), EINVAL);
    mk_error("large-day", 1, mk_input(70, 0, INT_MAX, 0, 0, 0, -1), EINVAL);
    mk_error("past-64",1,mk_input(69,11,30,0,0,0,0),EINVAL);
}

START_TEST(secure_time)
{
    if(!load()){skip("secure time exports missing\n");return;}
    asc_success8();asc_successw();asc_invalid8();asc_invalidw();gm_tests();ct_success();ct_invalid();lt_tests();st_tests();mk_tests();
}
