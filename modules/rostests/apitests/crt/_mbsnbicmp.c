/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for _mbsnbicmp
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */
#include <apitest.h>
typedef int (CDECL *PFN_mbsnbicmp)(const unsigned char *, const unsigned char *, size_t);
static void pair(PFN_mbsnbicmp fn, const char *name, unsigned char a, unsigned char b, size_t len, int expected)
{
    unsigned char s1[2]={a,0},s2[2]={b,0};
#ifdef _M_IX86
    expected = (expected > 0) - (expected < 0);
#endif
    ok(fn(s1,s2,len)==expected,"%s: got %d, expected %d\n",name,fn(s1,s2,len),expected);
}
START_TEST(_mbsnbicmp)
{
    static const unsigned char az[]={'a','Z',0},a[]={'a',0};
    HMODULE dll=LoadLibraryA(TEST_DLL_NAME);
    PFN_mbsnbicmp fn;
    ok(dll!=NULL,"LoadLibraryA(%s) failed\n",TEST_DLL_NAME);
    if(!dll)return;
    fn=(PFN_mbsnbicmp)GetProcAddress(dll,"_mbsnbicmp");
    ok(fn!=NULL,"GetProcAddress(%s,_mbsnbicmp) failed\n",TEST_DLL_NAME);
    if(!fn)return;
    pair(fn,"A-a-0",'A','a',0,0);
    pair(fn,"A-a-1",'A','a',1,0);
    pair(fn,"a-Z-1",'a','Z',1,-25);
    pair(fn,"Z-a-1",'Z','a',1,25);
    pair(fn,"8a-9a-1",0x8a,0x9a,1,-16);
    pair(fn,"9a-8a-1",0x9a,0x8a,1,16);
    pair(fn,"c0-e0-1",0xc0,0xe0,1,-32);
    pair(fn,"ff-9f-1",0xff,0x9f,1,96);
    ok(fn(az,a,1)==0,"az-a-1 mismatch\n");
#ifdef _M_IX86
    ok(fn(az,a,2)==1,"az-a-2 mismatch\n");
#else
    ok(fn(az,a,2)==122,"az-a-2 mismatch\n");
#endif
}
