/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests for secure time conversion functions
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include <apitest.h>
#include <errno.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

typedef int (CDECL *ASCTIME8)(char *, size_t, const struct tm *);
typedef int (CDECL *ASCTIMEW)(wchar_t *, size_t, const struct tm *);
static ASCTIME8 p_asctime_s; static ASCTIMEW p_wasctime_s;

static int load(void)
{
    HMODULE m = LoadLibraryA(TEST_DLL_NAME);
    if(!m) return 0;
    p_asctime_s=(ASCTIME8)GetProcAddress(m,"asctime_s");
    p_wasctime_s=(ASCTIMEW)GetProcAddress(m,"_wasctime_s");
    return p_asctime_s && p_wasctime_s;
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
START_TEST(secure_time)
{
    if(!load()){skip("secure time exports missing\n");return;}
    asc_success8();asc_successw();asc_invalid8();asc_invalidw();
}
