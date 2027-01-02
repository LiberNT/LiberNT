/*
 * PROJECT:     ReactOS Print Spooler DLL API Tests
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Tests for StartDocPrinterA/StartDocPrinterW
 * COPYRIGHT:   Copyright 2015 Colin Finck (colin@reactos.org)
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>
#include <strsafe.h>

static void
Test_StartDocPrinter_DefaultPrinter(void)
{
    BYTE Data[] = { 'L', 'N', 'T' };
    DOC_INFO_1W DocInfo1 = { L"StartDocPrinter test", L"NUL", L"RAW" };
    DWORD cchPrinterName;
    DWORD cbWritten;
    DWORD dwJobID;
    DWORD cbNeeded;
    HANDLE hJob = NULL;
    HANDLE hPrinter;
    union
    {
        JOB_INFO_1W JobInfo1;
        BYTE Buffer[1024];
    } JobInfo = { 0 };
    WCHAR wszJobName[MAX_PATH + 16];
    WCHAR wszPrinterName[MAX_PATH];

    cchPrinterName = _countof(wszPrinterName);
    if (!GetDefaultPrinterW(wszPrinterName, &cchPrinterName))
    {
        skip("No default printer\n");
        return;
    }

    if (!OpenPrinterW(wszPrinterName, &hPrinter, NULL))
    {
        skip("OpenPrinterW failed with error %lu\n", GetLastError());
        return;
    }

    SetLastError(0xDEADBEEF);
    dwJobID = StartDocPrinterW(hPrinter, 1, (LPBYTE)&DocInfo1);
    ok(dwJobID != 0, "StartDocPrinterW failed with error %lu\n", GetLastError());
    if (dwJobID)
    {
        cbWritten = 0;
        SetLastError(0xDEADBEEF);
        ok(WritePrinter(hPrinter, Data, sizeof(Data), &cbWritten), "WritePrinter failed with error %lu\n", GetLastError());
        ok(cbWritten == sizeof(Data), "WritePrinter wrote %lu bytes\n", cbWritten);

        SetLastError(0xDEADBEEF);
        ok(EndDocPrinter(hPrinter), "EndDocPrinter failed with error %lu\n", GetLastError());
    }

    DocInfo1.pDatatype = NULL;
    SetLastError(0xDEADBEEF);
    dwJobID = StartDocPrinterW(hPrinter, 1, (LPBYTE)&DocInfo1);
    ok(dwJobID != 0, "StartDocPrinterW failed with error %lu\n", GetLastError());
    if (dwJobID)
    {
        StringCchPrintfW(wszJobName, _countof(wszJobName), L"%s, Job %lu", wszPrinterName, dwJobID);
        SetLastError(0xDEADBEEF);
        ok(OpenPrinterW(wszJobName, &hJob, NULL), "OpenPrinterW failed for the job with error %lu\n", GetLastError());
        if (hJob)
            ok(ClosePrinter(hJob), "ClosePrinter failed for the job with error %lu\n", GetLastError());

        cbNeeded = 0;
        SetLastError(0xDEADBEEF);
        ok(GetJobW(hPrinter, dwJobID, 1, (LPBYTE)&JobInfo, sizeof(JobInfo), &cbNeeded), "GetJobW failed with error %lu\n", GetLastError());
        ok(JobInfo.JobInfo1.JobId == dwJobID, "GetJobW returns job %lu\n", JobInfo.JobInfo1.JobId);

        SetLastError(0xDEADBEEF);
        ok(AbortPrinter(hPrinter), "AbortPrinter failed with error %lu\n", GetLastError());

        SetLastError(0xDEADBEEF);
        ok(!EndDocPrinter(hPrinter), "EndDocPrinter succeeded after AbortPrinter\n");
        ok(GetLastError() == ERROR_SPL_NO_STARTDOC, "EndDocPrinter returns error %lu\n", GetLastError());
    }

    ok(ClosePrinter(hPrinter), "ClosePrinter failed with error %lu\n", GetLastError());
}

static void
Test_StartDocPrinter_ValidationOrder(void)
{
    DOC_INFO_1W DocInfo1 = { L"StartDocPrinter validation", L"NUL", L"RAW" };
    DWORD cchPrinterName;
    DWORD dwResult;
    HANDLE hPrinter;
    WCHAR wszPrinterName[MAX_PATH];

    /* Windows 11 checks the document information pointer before anything
     * else: a valid handle with a NULL DOC_INFO_1 is ERROR_INVALID_PARAMETER. */
    cchPrinterName = _countof(wszPrinterName);
    if (!GetDefaultPrinterW(wszPrinterName, &cchPrinterName))
    {
        skip("No default printer\n");
        return;
    }

    if (!OpenPrinterW(wszPrinterName, &hPrinter, NULL))
    {
        skip("OpenPrinterW failed with error %lu\n", GetLastError());
        return;
    }

    SetLastError(0xDEADBEEF);
    dwResult = StartDocPrinterW(hPrinter, 1, NULL);
    ok(dwResult == 0, "StartDocPrinterW returns %lu!\n", dwResult);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "StartDocPrinter returns error %lu!\n", GetLastError());

    /* The handle is validated before the level. */
    SetLastError(0xDEADBEEF);
    dwResult = StartDocPrinterW(hPrinter, 0, (LPBYTE)&DocInfo1);
    ok(dwResult == 0, "StartDocPrinterW returns %lu!\n", dwResult);
    ok(GetLastError() == ERROR_INVALID_LEVEL, "StartDocPrinter returns error %lu!\n", GetLastError());

    SetLastError(0xDEADBEEF);
    dwResult = StartDocPrinterW(hPrinter, 2, (LPBYTE)&DocInfo1);
    ok(dwResult == 0, "StartDocPrinterW returns %lu!\n", dwResult);
    ok(GetLastError() == ERROR_INVALID_LEVEL, "StartDocPrinter returns error %lu!\n", GetLastError());

    ok(ClosePrinter(hPrinter), "ClosePrinter failed with error %lu\n", GetLastError());
}

START_TEST(StartDocPrinter)
{
    DWORD dwResult;
    DOCINFOW docInfo = { 0 };

    /* Windows 11 validates the document information pointer before the
     * printer handle, so even a NULL handle yields ERROR_INVALID_PARAMETER
     * when the DOC_INFO_1 pointer is NULL. */
    SetLastError(0xDEADBEEF);
    dwResult = StartDocPrinterW(NULL, 0, NULL);
    ok(dwResult == 0, "StartDocPrinterW returns %lu!\n", dwResult);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "StartDocPrinter returns error %lu!\n", GetLastError());

    SetLastError(0xDEADBEEF);
    dwResult = StartDocPrinterW(NULL, 1, NULL);
    ok(dwResult == 0, "StartDocPrinterW returns %lu!\n", dwResult);
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "StartDocPrinter returns error %lu!\n", GetLastError());

    /* With a non-NULL document information pointer the handle is validated
     * first, before the level. */
    SetLastError(0xDEADBEEF);
    dwResult = StartDocPrinterW(NULL, 0, (LPBYTE)&docInfo);
    ok(dwResult == 0, "StartDocPrinterW returns %lu!\n", dwResult);
    ok(GetLastError() == ERROR_INVALID_HANDLE, "StartDocPrinter returns error %lu!\n", GetLastError());

    SetLastError(0xDEADBEEF);
    dwResult = StartDocPrinterW(NULL, 1, (LPBYTE)&docInfo);
    ok(dwResult == 0, "StartDocPrinterW returns %lu!\n", dwResult);
    ok(GetLastError() == ERROR_INVALID_HANDLE, "StartDocPrinter returns error %lu!\n", GetLastError());

    Test_StartDocPrinter_ValidationOrder();
    Test_StartDocPrinter_DefaultPrinter();
}
