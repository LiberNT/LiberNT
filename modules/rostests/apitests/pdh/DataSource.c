/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the real-time data source and the functions that take a data source handle
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <pdh.h>
#include <pdhmsg.h>

static WCHAR Plain[8192], Handled[8192];
static char PlainA[8192], HandledA[8192];

START_TEST(DataSource)
{
    PDH_HLOG Source = (PDH_HLOG)(ULONG_PTR)0x77, Bad = (PDH_HLOG)(ULONG_PTR)0x1234;
    PDH_HQUERY Query;
    PDH_HCOUNTER Counter;
    PDH_STATUS Status, StatusH;
    DWORD Size, SizeH, Size2, Size2H;

    ok(PdhBindInputDataSourceW(&Source, NULL) == ERROR_SUCCESS && Source == H_REALTIME_DATASOURCE, "real-time bind %p\n",
       Source);
    Source = (PDH_HLOG)(ULONG_PTR)0x77;
    ok(PdhBindInputDataSourceW(&Source, L"C:\\LiberNTNoSuchLog.blg\0") == PDH_FILE_NOT_FOUND &&
       Source == H_REALTIME_DATASOURCE, "missing log %p\n", Source);
    Source = H_REALTIME_DATASOURCE;

    ok(PdhOpenQueryH(Source, 5, &Query) == ERROR_SUCCESS, "PdhOpenQueryH failed\n");
    ok(PdhAddCounterW(Query, L"\\Processor(_Total)\\% Processor Time", 0, &Counter) == ERROR_SUCCESS, "add counter\n");
    ok(PdhCollectQueryData(Query) == ERROR_SUCCESS && PdhIsRealTimeQuery(Query), "collect\n");
    PdhCloseQuery(Query);
    ok(PdhOpenQueryH(Bad, 0, &Query) == PDH_INVALID_ARGUMENT, "unknown source query\n");

    Size = SizeH = ARRAYSIZE(Plain);
    Status = PdhEnumObjectsW(NULL, NULL, Plain, &Size, PERF_DETAIL_WIZARD, FALSE);
    StatusH = PdhEnumObjectsHW(Source, NULL, Handled, &SizeH, PERF_DETAIL_WIZARD, FALSE);
    ok(Status == ERROR_SUCCESS && StatusH == ERROR_SUCCESS && Size == SizeH && !memcmp(Plain, Handled, Size * sizeof(WCHAR)),
       "objects %lx %lx %lu %lu\n", Status, StatusH, Size, SizeH);
    SizeH = 0;
    ok(PdhEnumObjectsHW(Source, NULL, NULL, &SizeH, PERF_DETAIL_WIZARD, FALSE) == PDH_MORE_DATA && SizeH == Size,
       "objects size %lu\n", SizeH);
    SizeH = ARRAYSIZE(Handled);
    ok(PdhEnumObjectsHW(Bad, NULL, Handled, &SizeH, PERF_DETAIL_WIZARD, FALSE) == PDH_INVALID_HANDLE, "unknown source\n");
    Size = SizeH = sizeof(PlainA);
    Status = PdhEnumObjectsA(NULL, NULL, PlainA, &Size, PERF_DETAIL_WIZARD, FALSE);
    StatusH = PdhEnumObjectsHA(Source, NULL, HandledA, &SizeH, PERF_DETAIL_WIZARD, FALSE);
    ok(Status == ERROR_SUCCESS && StatusH == ERROR_SUCCESS && Size == SizeH && !memcmp(PlainA, HandledA, Size),
       "ANSI objects %lx %lx\n", Status, StatusH);

    Size = SizeH = 4096;
    Size2 = Size2H = 4096;
    Status = PdhEnumObjectItemsW(NULL, NULL, L"Processor", Plain, &Size, Plain + 4096, &Size2, PERF_DETAIL_WIZARD, 0);
    StatusH = PdhEnumObjectItemsHW(Source, NULL, L"Processor", Handled, &SizeH, Handled + 4096, &Size2H,
                                   PERF_DETAIL_WIZARD, 0);
    ok(Status == ERROR_SUCCESS && StatusH == ERROR_SUCCESS && Size == SizeH && Size2 == Size2H &&
       !memcmp(Plain, Handled, Size * sizeof(WCHAR)) && !memcmp(Plain + 4096, Handled + 4096, Size2 * sizeof(WCHAR)),
       "items %lx %lx\n", Status, StatusH);

    Size = SizeH = ARRAYSIZE(Plain);
    Status = PdhExpandWildCardPathW(NULL, L"\\Processor(*)\\% Processor Time", Plain, &Size, 0);
    StatusH = PdhExpandWildCardPathHW(Source, L"\\Processor(*)\\% Processor Time", Handled, &SizeH, 0);
    ok(Status == ERROR_SUCCESS && StatusH == ERROR_SUCCESS && Size == SizeH && !memcmp(Plain, Handled, Size * sizeof(WCHAR)),
       "expansion %lx %lx\n", Status, StatusH);

    Size = SizeH = ARRAYSIZE(Plain);
    Status = PdhEnumMachinesW(NULL, Plain, &Size);
    StatusH = PdhEnumMachinesHW(Source, Handled, &SizeH);
    ok(Status == ERROR_SUCCESS && StatusH == ERROR_SUCCESS && Size == SizeH && !memcmp(Plain, Handled, Size * sizeof(WCHAR)),
       "machines %lx %lx\n", Status, StatusH);

    SizeH = 64;
    wcscpy(Handled, L"untouched");
    ok(PdhGetDefaultPerfObjectHW(Bad, NULL, Handled, &SizeH) == ERROR_SUCCESS && !Handled[0] && SizeH == 0,
       "unknown source default object [%ls] %lu\n", Handled, SizeH);
    SizeH = 64;
    ok(PdhGetDefaultPerfObjectHW(Source, NULL, Handled, &SizeH) == ERROR_SUCCESS && !wcscmp(Handled, L"Processor") &&
       SizeH == 10, "default object [%ls] %lu\n", Handled, SizeH);
    SizeH = 64;
    ok(PdhGetDefaultPerfCounterHW(Source, NULL, L"Processor", Handled, &SizeH) == ERROR_SUCCESS &&
       !wcscmp(Handled, L"% Processor Time"), "default counter\n");

    ok(PdhCloseLog(Source, 0) == ERROR_SUCCESS, "close real-time source\n");
    ok(PdhCloseLog(Bad, 0) == PDH_INVALID_HANDLE, "close unknown source\n");
}
