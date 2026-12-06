/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the default objects and counters, English path translation and real-time queries
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <pdh.h>
#include <pdhmsg.h>

typedef PDH_STATUS (WINAPI *TRANSLATE_009)(LPWSTR, LPWSTR, LPDWORD);

static VOID CheckDefaultCounter(PCWSTR Object, PDH_STATUS Expected, PCWSTR Counter)
{
    WCHAR Buffer[64];
    DWORD Size = ARRAYSIZE(Buffer);
    PDH_STATUS Status;

    Status = PdhGetDefaultPerfCounterW(NULL, NULL, Object, Buffer, &Size);
    ok(Status == Expected, "%ls: %lx\n", Object, Status);
    if (Counter && Status == ERROR_SUCCESS)
        ok(!wcscmp(Buffer, Counter) && Size == wcslen(Counter) + 1, "%ls: [%ls] %lu\n", Object, Buffer, Size);
}

static VOID CheckTranslate(TRANSLATE_009 Translate, PCWSTR Path, PDH_STATUS Expected)
{
    WCHAR Buffer[128];
    DWORD Size = ARRAYSIZE(Buffer);
    PDH_STATUS Status;

    Status = Translate((LPWSTR)Path, Buffer, &Size);
    ok(Status == Expected, "%ls: %lx\n", Path, Status);
    if (Expected == ERROR_SUCCESS && Status == ERROR_SUCCESS)
        ok(!wcscmp(Buffer, Path) && Size == wcslen(Path) + 1, "%ls: [%ls] %lu\n", Path, Buffer, Size);
}

START_TEST(Defaults)
{
    TRANSLATE_009 Translate = (TRANSLATE_009)GetProcAddress(GetModuleHandleW(L"pdh.dll"), "PdhTranslate009CounterW");
    WCHAR Buffer[64], Remote[MAX_PATH];
    char Ansi[64];
    PDH_HQUERY Query;
    DWORD Size;

    ok(PdhOpenQueryW(NULL, 0, &Query) == ERROR_SUCCESS, "PdhOpenQueryW failed\n");
    ok(PdhIsRealTimeQuery(Query), "real-time query not reported\n");
    ok(!PdhIsRealTimeQuery(NULL), "no query reported as real-time\n");
    PdhCloseQuery(Query);

    Size = ARRAYSIZE(Buffer);
    ok(PdhGetDefaultPerfObjectW(NULL, NULL, Buffer, &Size) == ERROR_SUCCESS && !wcscmp(Buffer, L"Processor") &&
       Size == 10, "default object [%ls] %lu\n", Buffer, Size);
    Size = 0;
    ok(PdhGetDefaultPerfObjectW(NULL, NULL, NULL, &Size) == PDH_MORE_DATA && Size == 10, "object size %lu\n", Size);
    Size = 3;
    ok(PdhGetDefaultPerfObjectW(NULL, NULL, Buffer, &Size) == PDH_MORE_DATA && Size == 10, "short object %lu\n", Size);
    Size = sizeof(Ansi);
    ok(PdhGetDefaultPerfObjectA(NULL, NULL, Ansi, &Size) == ERROR_SUCCESS && !strcmp(Ansi, "Processor") && Size == 10,
       "ANSI default object [%s] %lu\n", Ansi, Size);

    CheckDefaultCounter(L"Processor", ERROR_SUCCESS, L"% Processor Time");
    CheckDefaultCounter(L"processor", ERROR_SUCCESS, L"% Processor Time");
    CheckDefaultCounter(L"Processor Information", ERROR_SUCCESS, L"% Processor Time");
    CheckDefaultCounter(L"System", ERROR_SUCCESS, L"File Data Operations/sec");
    CheckDefaultCounter(L"Nope", PDH_CSTATUS_NO_OBJECT, NULL);
    Size = ARRAYSIZE(Buffer);
    ok(PdhGetDefaultPerfCounterW(NULL, NULL, NULL, Buffer, &Size) == PDH_INVALID_ARGUMENT, "no object\n");
    Size = 5;
    ok(PdhGetDefaultPerfCounterW(NULL, NULL, L"Processor", Buffer, &Size) == PDH_MORE_DATA && Size == 17,
       "short counter %lu\n", Size);
    Size = 0;
    ok(PdhGetDefaultPerfCounterW(NULL, NULL, L"Processor", NULL, &Size) == PDH_MORE_DATA && Size == 17,
       "counter size %lu\n", Size);
    Size = sizeof(Ansi);
    ok(PdhGetDefaultPerfCounterA(NULL, NULL, "Processor", Ansi, &Size) == ERROR_SUCCESS &&
       !strcmp(Ansi, "% Processor Time") && Size == 17, "ANSI default counter [%s] %lu\n", Ansi, Size);

    ok(Translate != NULL, "PdhTranslate009CounterW missing\n");
    if (!Translate)
        return;
    CheckTranslate(Translate, L"\\Processor(_Total)\\% Processor Time", ERROR_SUCCESS);
    CheckTranslate(Translate, L"\\System\\System Up Time", ERROR_SUCCESS);
    CheckTranslate(Translate, L"\\Processor Information(0,0)\\Processor Frequency", ERROR_SUCCESS);
    CheckTranslate(Translate, L"\\Processor(_Total)\\Nope", PDH_CSTATUS_NO_COUNTER);
    CheckTranslate(Translate, L"\\Nope\\Nothing", PDH_CSTATUS_NO_OBJECT);
    wcscpy(Remote, L"\\\\LIBERNTNOMACHINE\\System\\System Up Time");
    CheckTranslate(Translate, Remote, PDH_CSTATUS_NO_MACHINE);
    Size = 0;
    ok(Translate((LPWSTR)L"\\System\\System Up Time", NULL, &Size) == PDH_MORE_DATA && Size == 23,
       "translation size %lu\n", Size);
    Size = 3;
    ok(Translate((LPWSTR)L"\\System\\System Up Time", Buffer, &Size) == PDH_MORE_DATA && Size == 23,
       "short translation %lu\n", Size);
}
