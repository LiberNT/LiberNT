/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test msvcrt's single-byte MBCS classifiers, character-count collation, console printf variants and legacy entry points
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <windows.h>

#ifndef _NLSCMPERROR
#define _NLSCMPERROR 2147483647
#endif

typedef int (__cdecl *PISMBB)(unsigned int);
typedef int (__cdecl *PMBSNCOLL)(const unsigned char *, const unsigned char *, size_t);
typedef int (__cdecl *PSETMBCP)(int);
typedef unsigned int (__cdecl *PGETSYSTIME)(struct tm *);
typedef int (__cdecl *PHEAPUSED)(size_t *, size_t *);
typedef int (__cdecl *PCRTCHECKMEMORY)(void);
typedef void *(__cdecl *PMALLOCDBG)(size_t, int, const char *, int);
typedef char *(__cdecl *PTEMPNAMDBG)(const char *, const char *, int, const char *, int);
typedef int (__cdecl *PCPRINTF)(const char *, ...);
typedef int (__cdecl *PCWPRINTF)(const wchar_t *, ...);
typedef void (__cdecl *PINVALIDHANDLER)(const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t);
typedef PINVALIDHANDLER (__cdecl *PSETINVALIDHANDLER)(PINVALIDHANDLER);

static HMODULE Crt;
static LONG InvalidParameters;

static void __cdecl
InvalidParameter(const wchar_t *Expression, const wchar_t *Function, const wchar_t *File, unsigned int Line, uintptr_t Reserved)
{
    InterlockedIncrement(&InvalidParameters);
}

static FARPROC
Get(const char *Name)
{
    FARPROC Proc = GetProcAddress(Crt, Name);

    ok(Proc != NULL, "%s is not exported\n", Name);
    return Proc;
}

static FARPROC
GetOptional(const char *Name)
{
    FARPROC Proc = GetProcAddress(Crt, Name);

    if (!Proc)
        trace("%s is not exported\n", Name);
    return Proc;
}

static void
TestClassifiers(void)
{
    PISMBB Alnum = (PISMBB)Get("_ismbbalnum"), Alpha = (PISMBB)Get("_ismbbalpha"), Graph = (PISMBB)Get("_ismbbgraph");
    PISMBB Print = (PISMBB)Get("_ismbbprint"), Punct = (PISMBB)Get("_ismbbpunct"), KAlnum = (PISMBB)Get("_ismbbkalnum");
    PISMBB KPrint = (PISMBB)Get("_ismbbkprint"), KPunct = (PISMBB)Get("_ismbbkpunct");
    PSETMBCP SetMbcp = (PSETMBCP)Get("_setmbcp");

    if (!Alnum || !Alpha || !Graph || !Print || !Punct || !KAlnum || !KPrint || !KPunct || !SetMbcp) return;

    ok(SetMbcp(1252) == 0, "_setmbcp(1252) failed\n");
    ok(Alnum('a') && Alnum('7') && !Alnum('!') && !Alnum(' '), "_ismbbalnum in code page 1252\n");
    ok(Alpha('Z') && !Alpha('7'), "_ismbbalpha in code page 1252\n");
    ok(Graph('!') && !Graph(' '), "_ismbbgraph in code page 1252\n");
    ok(Print(' ') && Print('x') && !Print('\n'), "_ismbbprint in code page 1252\n");
    ok(Punct('!') && !Punct('a'), "_ismbbpunct in code page 1252\n");
    ok(!KAlnum(0xb1) && !KPunct(0xa1) && !KPrint(0xb1), "the kana classes are empty in code page 1252\n");
    ok(Alnum(0x100 | 'a'), "_ismbbalnum ignores the high byte\n");

    if (SetMbcp(932) != 0)
    {
        skip("code page 932 is not available\n");
        return;
    }
    ok(KAlnum(0xb1) && KAlnum(0xdf), "half-width katakana are not kana alphanumerics\n");
    ok(KPunct(0xa1) && KPunct(0xa5), "half-width punctuation is not kana punctuation\n");
    ok(!KAlnum(0xa1) && !KPunct(0xb1), "the kana classes overlap\n");
    ok(KPrint(0xa1) && KPrint(0xb1) && !KPrint('a') && !KPrint(0x81), "_ismbbkprint in code page 932\n");
    ok(Alnum(0xb1) && Alpha(0xb1) && !Alnum(0xa1), "_ismbbalnum/_ismbbalpha with kana in code page 932\n");
    ok(Punct(0xa1) && Graph(0xa1) && Print(0xb1), "_ismbbpunct/_ismbbgraph/_ismbbprint with kana in code page 932\n");
    ok(!Alnum(0x81) && !Print(0x81), "a lead byte is classified as a character\n");
    SetMbcp(1252);
}

static void
TestCollation(void)
{
    PMBSNCOLL Coll = (PMBSNCOLL)Get("_mbsncoll"), ICase = (PMBSNCOLL)Get("_mbsnicoll");
    PSETMBCP SetMbcp = (PSETMBCP)Get("_setmbcp");
    PSETINVALIDHANDLER SetHandler = (PSETINVALIDHANDLER)GetOptional("_set_invalid_parameter_handler");
    PINVALIDHANDLER Old;
    int Ret;

    if (!Coll || !ICase || !SetMbcp) return;

    SetMbcp(1252);
    ok(Coll((const unsigned char *)"abc", (const unsigned char *)"abd", 2) == 0, "2 characters differ\n");
    ok(Coll((const unsigned char *)"abc", (const unsigned char *)"abd", 3) < 0, "3 characters compare equal\n");
    ok(Coll((const unsigned char *)"abd", (const unsigned char *)"abc", 3) > 0, "reverse order\n");
    ok(Coll((const unsigned char *)"abc", (const unsigned char *)"xyz", 0) == 0, "count 0\n");
    ok(Coll((const unsigned char *)"ab", (const unsigned char *)"abc", 10) < 0, "a shorter string\n");
    ok(ICase((const unsigned char *)"ABC", (const unsigned char *)"abd", 2) == 0, "case-insensitive 2 characters\n");
    ok(ICase((const unsigned char *)"ABC", (const unsigned char *)"abd", 3) < 0, "case-insensitive 3 characters\n");
    ok(Coll((const unsigned char *)"ABC", (const unsigned char *)"abc", 3) != 0, "the case-sensitive compare ignores case\n");

    if (SetMbcp(932) == 0)
    {
        ok(Coll((const unsigned char *)"\x82\xa0X", (const unsigned char *)"\x82\xa0Y", 1) == 0, "one double-byte character\n");
        ok(Coll((const unsigned char *)"\x82\xa0X", (const unsigned char *)"\x82\xa0Y", 2) < 0, "two characters in code page 932\n");
        ok(ICase((const unsigned char *)"\x82\xa0x", (const unsigned char *)"\x82\xa0X", 2) == 0, "case-insensitive in code page 932\n");
        SetMbcp(1252);
    }
    else
        skip("code page 932 is not available\n");

    if (!SetHandler)
    {
        skip("_set_invalid_parameter_handler is not exported\n");
        return;
    }
    {
        Old = SetHandler(InvalidParameter);
        InvalidParameters = 0;
        errno = 0;
        Ret = Coll(NULL, (const unsigned char *)"a", 1);
        ok(Ret == _NLSCMPERROR && InvalidParameters == 1 && errno == EINVAL, "NULL string: %d, %ld, %d\n", Ret, InvalidParameters, errno);
        Ret = ICase((const unsigned char *)"a", NULL, 1);
        ok(Ret == _NLSCMPERROR && InvalidParameters == 2, "NULL string (case-insensitive): %d, %ld\n", Ret, InvalidParameters);
        SetHandler(Old);
    }
}

static void
TestLegacy(void)
{
    PGETSYSTIME GetSysTime = (PGETSYSTIME)GetOptional("_getsystime");
    PHEAPUSED HeapUsed = (PHEAPUSED)GetOptional("_heapused");
    PCRTCHECKMEMORY CheckMemory = (PCRTCHECKMEMORY)Get("_CrtCheckMemory");
    PMALLOCDBG MallocDbg = (PMALLOCDBG)Get("_malloc_dbg");
    PTEMPNAMDBG TempnamDbg = (PTEMPNAMDBG)Get("_tempnam_dbg");
    SYSTEMTIME Now;
    struct tm Tm;
    size_t Used = 0, Commit = 0;
    unsigned int Ms;
    char *Name;
    void *Block;
    int Ret;

    if (GetSysTime)
    {
        memset(&Tm, 0xcc, sizeof(Tm));
        GetLocalTime(&Now);
        Ms = GetSysTime(&Tm);
        ok(Ms < 1000, "milliseconds %u\n", Ms);
        ok(Tm.tm_year + 1900 == Now.wYear || Tm.tm_year + 1900 == Now.wYear + 1, "year %d\n", Tm.tm_year);
        ok(Tm.tm_mon >= 0 && Tm.tm_mon <= 11 && Tm.tm_mday >= 1 && Tm.tm_mday <= 31, "month %d day %d\n", Tm.tm_mon, Tm.tm_mday);
        ok(Tm.tm_wday >= 0 && Tm.tm_wday <= 6 && Tm.tm_yday >= 0 && Tm.tm_yday <= 365, "weekday %d yearday %d\n", Tm.tm_wday, Tm.tm_yday);
        trace("_getsystime: isdst %d\n", Tm.tm_isdst);
    }
    if (HeapUsed)
    {
        errno = 0;
        Ret = HeapUsed(&Used, &Commit);
        ok(Ret == ENOSYS && errno == ENOSYS, "_heapused: %d, errno %d\n", Ret, errno);
    }
    if (CheckMemory)
        ok(CheckMemory() == TRUE, "_CrtCheckMemory reported corruption\n");
    if (MallocDbg)
    {
        Block = MallocDbg(64, 1, __FILE__, __LINE__);
        ok(Block != NULL, "_malloc_dbg failed\n");
        if (Block)
        {
            memset(Block, 0x5a, 64);
            free(Block);
        }
    }
    if (TempnamDbg)
    {
        Name = TempnamDbg(NULL, "lnt", 1, __FILE__, __LINE__);
        ok(Name != NULL && strstr(Name, "lnt") != NULL, "_tempnam_dbg: %s\n", Name ? Name : "(null)");
        free(Name);
    }
}

static void
TestConsolePrintf(void)
{
    PCPRINTF CPrintf = (PCPRINTF)Get("_cprintf"), CPrintfP = (PCPRINTF)Get("_cprintf_p"), CPrintfS = (PCPRINTF)Get("_cprintf_s");
    PCWPRINTF CWPrintfP = (PCWPRINTF)Get("_cwprintf_p"), CWPrintfS = (PCWPRINTF)Get("_cwprintf_s");
    PSETINVALIDHANDLER SetHandler = (PSETINVALIDHANDLER)GetOptional("_set_invalid_parameter_handler");
    PINVALIDHANDLER Old;
    int Ret;

    if (!CPrintf || !CPrintfP || !CPrintfS || !CWPrintfP || !CWPrintfS) return;

    Old = NULL;
    if (SetHandler)
    {
        Old = SetHandler(InvalidParameter);
        InvalidParameters = 0;
        Ret = CPrintfS(NULL);
        ok(Ret == -1 && InvalidParameters == 1, "_cprintf_s(NULL): %d, %ld\n", Ret, InvalidParameters);
        Ret = CPrintfP(NULL);
        ok(Ret == -1 && InvalidParameters == 2, "_cprintf_p(NULL): %d, %ld\n", Ret, InvalidParameters);
        Ret = CWPrintfS(NULL);
        ok(Ret == -1 && InvalidParameters == 3, "_cwprintf_s(NULL): %d, %ld\n", Ret, InvalidParameters);
    }

    if (CPrintf("%s", "") < 0)
    {
        skip("no console to print to\n");
        if (SetHandler) SetHandler(Old);
        return;
    }
    Ret = CPrintfP("%2$s%1$s\r", "a", "bc");
    ok(Ret == 4, "_cprintf_p with positional arguments printed %d characters\n", Ret);
    Ret = CPrintfP("%s%d\r", "x", 12);
    ok(Ret == 4, "_cprintf_p without positional arguments printed %d characters\n", Ret);
    if (SetHandler)
    {
        InvalidParameters = 0;
        Ret = CPrintfP("%1$s%s\r", "a", "b");
        ok(Ret < 0 && InvalidParameters == 1, "mixing positional and sequential arguments: %d, %ld\n", Ret, InvalidParameters);
    }
    Ret = CPrintfS("%s=%d\r", "n", 5);
    ok(Ret == 4, "_cprintf_s printed %d characters\n", Ret);
    Ret = CWPrintfP(L"%2$s%1$s\r", L"a", L"bc");
    ok(Ret == 4, "_cwprintf_p printed %d characters\n", Ret);
    Ret = CWPrintfS(L"%s\r", L"ab");
    ok(Ret == 3, "_cwprintf_s printed %d characters\n", Ret);
    if (SetHandler) SetHandler(Old);
}

START_TEST(legacy_exports)
{
    Crt = GetModuleHandleW(L"msvcrt.dll");
    TestClassifiers();
    TestCollation();
    TestLegacy();
    TestConsolePrintf();
}
