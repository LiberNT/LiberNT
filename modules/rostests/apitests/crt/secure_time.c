/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure time conversion functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

typedef int (CDECL *ASCTIME8)(char *, size_t, const struct tm *);
typedef int (CDECL *ASCTIMEW)(wchar_t *, size_t, const struct tm *);
typedef int (CDECL *GMTIME32)(struct tm *, const __time32_t *);
typedef int (CDECL *GMTIME64)(struct tm *, const __time64_t *);
static ASCTIME8 p_asctime_s; static ASCTIMEW p_wasctime_s;
static GMTIME32 p_gmtime32_s; static GMTIME64 p_gmtime64_s;

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    if(!m) return 0;
    p_asctime_s=(ASCTIME8)GetProcAddress(m,"asctime_s");
    p_wasctime_s=(ASCTIMEW)GetProcAddress(m,"_wasctime_s");
    p_gmtime32_s=(GMTIME32)GetProcAddress(m,"_gmtime32_s");
    p_gmtime64_s=(GMTIME64)GetProcAddress(m,"_gmtime64_s");
    return p_asctime_s && p_wasctime_s && p_gmtime32_s && p_gmtime64_s;
}
static struct tm base_tm(void)
{
    struct tm t;memset(&t,0,sizeof(t));t.tm_sec=5;t.tm_min=4;t.tm_hour=3;t.tm_mday=2;t.tm_mon=0;t.tm_year=102;t.tm_wday=3;return t;
}
static void asc_success8(void)
{
    char b[30];struct tm t=base_tm();int r,e;
    memset(b,0x6d,sizeof(b));errno=0;r=p_asctime_s(b,26,&t);e=errno;
    ok(r==0,"asc8 ret=%d\n",r);ok(e==0,"asc8 errno=%d\n",e);ok(!strcmp(b,"Wed Jan 02 03:04:05 2002\n"),"asc8 text=%s\n",b);ok(b[26]==0x6d,"asc8 sentinel=%02x\n",(unsigned char)b[26]);
}
static void asc_successw(void)
{
    wchar_t b[30];struct tm t=base_tm();int r,e;
    memset(b,0x6d,sizeof(b));errno=0;r=p_wasctime_s(b,26,&t);e=errno;
    ok(r==0,"ascw ret=%d\n",r);ok(e==0,"ascw errno=%d\n",e);ok(!wcscmp(b,L"Wed Jan 02 03:04:05 2002\n"),"ascw text=%ls\n",b);ok(b[26]!=0,"ascw sentinel zero\n");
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

START_TEST(secure_time)
{
    if(!load()){skip("secure time exports missing\n");return;}
    asc_success8();asc_successw();asc_invalid8();asc_invalidw();gm_tests();
}
