/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests building the paths of counters
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <pdh.h>
#include <pdhmsg.h>

static const struct
{
    const WCHAR *Machine;
    const WCHAR *Instance;
    const WCHAR *Parent;
    DWORD Index;
    const WCHAR *Path;
} Paths[] =
{
    { NULL, NULL, NULL, 0, L"\\Obj\\Ctr" },
    { NULL, NULL, NULL, 1, L"\\Obj\\Ctr" },
    { NULL, NULL, L"par", 1, L"\\Obj\\Ctr" },
    { L"box", NULL, NULL, 0, L"\\\\box\\Obj\\Ctr" },
    { L"\\\\box", NULL, NULL, 0, L"\\\\box\\Obj\\Ctr" },
    { L"\\box", NULL, NULL, 0, L"\\\\\\box\\Obj\\Ctr" },
    { L"", NULL, NULL, 0, NULL },
    { L"\\\\box", L"*", NULL, 0, L"\\\\box\\Obj(*)\\Ctr" },
    { L"\\\\box", L"*", L"par", 2, L"\\\\box\\Obj(*)\\Ctr" },
    { L"\\\\box", L"_Total", NULL, 0, L"\\\\box\\Obj(_Total)\\Ctr" },
    { L"\\\\box", L"_Total", NULL, 1, L"\\\\box\\Obj(_Total#1)\\Ctr" },
    { L"\\\\box", L"_Total", NULL, (DWORD)-1, L"\\\\box\\Obj(_Total)\\Ctr" },
    { L"\\\\box", L"_Total", NULL, 0x80000000, L"\\\\box\\Obj(_Total#-2147483648)\\Ctr" },
    { L"\\\\box", L"_Total", L"par", 0, L"\\\\box\\Obj(par/_Total)\\Ctr" },
    { L"\\\\box", L"_Total", L"par", 2, L"\\\\box\\Obj(par/_Total#2)\\Ctr" },
    { L"\\\\box", L"a#1", NULL, 1, L"\\\\box\\Obj(a#1#1)\\Ctr" },
    { L"\\\\box", L"", NULL, 0, NULL },
    { L"\\\\box", L"_Total", L"", 0, NULL }
};

static
VOID
TestDefaultPath(const WCHAR *Path)
{
    static BYTE Data[4096];
    PDH_COUNTER_PATH_ELEMENTS_W *Elements = (PDH_COUNTER_PATH_ELEMENTS_W *)Data;
    WCHAR Text[PDH_MAX_COUNTER_PATH];
    PDH_HCOUNTER Counter;
    PDH_HQUERY Query;
    DWORD Size = sizeof(Data);

    winetest_push_context("%ls", Path);
    ok(PdhParseCounterPathW(Path, Elements, &Size, 0) == ERROR_SUCCESS, "not parsed\n");
    Size = ARRAYSIZE(Text);
    ok(PdhMakeCounterPathW(Elements, Text, &Size, 0) == ERROR_SUCCESS, "not built\n");
    ok(PdhValidatePathW(Text) == ERROR_SUCCESS, "%ls is not valid\n", Text);
    ok(PdhOpenQueryW(NULL, 0, &Query) == ERROR_SUCCESS, "no query\n");
    ok(PdhAddCounterW(Query, Text, 0, &Counter) == ERROR_SUCCESS, "%ls not added\n", Text);
    ok(PdhCollectQueryData(Query) == ERROR_SUCCESS, "no data for %ls\n", Text);
    PdhCloseQuery(Query);
    winetest_pop_context();
}

START_TEST(MakePath)
{
    PDH_COUNTER_PATH_ELEMENTS_W Elements;
    PDH_STATUS Status, Expected;
    WCHAR Buffer[128];
    DWORD Size, Length;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Paths); i++)
    {
        winetest_push_context("%lu", i);
        Elements.szMachineName = (WCHAR *)Paths[i].Machine;
        Elements.szObjectName = (WCHAR *)L"Obj";
        Elements.szInstanceName = (WCHAR *)Paths[i].Instance;
        Elements.szParentInstance = (WCHAR *)Paths[i].Parent;
        Elements.dwInstanceIndex = Paths[i].Index;
        Elements.szCounterName = (WCHAR *)L"Ctr";
        Expected = Paths[i].Path ? ERROR_SUCCESS : PDH_INVALID_ARGUMENT;
        Length = Paths[i].Path ? lstrlenW(Paths[i].Path) + 1 : ARRAYSIZE(Buffer);
        Size = ARRAYSIZE(Buffer);
        lstrcpyW(Buffer, L"-");
        Status = PdhMakeCounterPathW(&Elements, Buffer, &Size, 0);
        ok(Status == Expected, "status 0x%lx\n", Status);
        ok(Size == Length, "size %lu, expected %lu\n", Size, Length);
        ok(!lstrcmpW(Buffer, Paths[i].Path ? Paths[i].Path : L""), "path %ls\n", Buffer);
        if (Paths[i].Path)
        {
            Size = Length - 1;
            Status = PdhMakeCounterPathW(&Elements, Buffer, &Size, 0);
            ok(Status == PDH_MORE_DATA, "small buffer: status 0x%lx\n", Status);
            ok(Size == Length, "small buffer: size %lu, expected %lu\n", Size, Length);
        }
        winetest_pop_context();
    }
    TestDefaultPath(L"\\processor(_total)\\% processor time");
    TestDefaultPath(L"\\memory\\% committed bytes in use");
    TestDefaultPath(L"\\memory\\cache faults/sec");
}
