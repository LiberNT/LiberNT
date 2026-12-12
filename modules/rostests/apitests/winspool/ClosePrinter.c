/*
 * PROJECT:     ReactOS Print Spooler DLL API Tests
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Tests for ClosePrinter
 * COPYRIGHT:   Copyright 2015 Colin Finck (colin@reactos.org)
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>

static void
Test_ClosePrinterAfterEndDocKeepsScheduledJob(void)
{
    BYTE Data[] = { 'L', 'N', 'T' };
    DOC_INFO_1W DocInfo;
    DWORD cchPrinterName;
    DWORD cbNeeded = 0;
    DWORD cbWritten = 0;
    DWORD dwJobID = 0;
    HANDLE hPrinter = NULL;
    HANDLE hVerify = NULL;
    union
    {
        JOB_INFO_1W JobInfo1;
        BYTE Buffer[1024];
    } JobInfo = { 0 };
    WCHAR wszPrinterName[MAX_PATH];
    BOOL bEndDoc = FALSE;
    BOOL bJobVisible = FALSE;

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

    DocInfo.pDocName = (PWSTR)L"ClosePrinter ownership probe";
    DocInfo.pOutputFile = NULL;
    DocInfo.pDatatype = (PWSTR)L"RAW";

    dwJobID = StartDocPrinterW(hPrinter, 1, (PBYTE)&DocInfo);
    ok(dwJobID != 0, "StartDocPrinterW failed with error %lu\n", GetLastError());
    if (!dwJobID)
        goto Cleanup;

    ok(WritePrinter(hPrinter, Data, sizeof(Data), &cbWritten), "WritePrinter failed with error %lu\n", GetLastError());
    ok(cbWritten == sizeof(Data), "WritePrinter wrote %lu bytes\n", cbWritten);
    ok(SetJobW(hPrinter, dwJobID, 0, NULL, JOB_CONTROL_PAUSE), "SetJobW pause failed with error %lu\n", GetLastError());
    ok(EndDocPrinter(hPrinter), "EndDocPrinter failed with error %lu\n", GetLastError());
    bEndDoc = TRUE;
    ok(ClosePrinter(hPrinter), "ClosePrinter failed with error %lu\n", GetLastError());
    hPrinter = NULL;

    ok(OpenPrinterW(wszPrinterName, &hVerify, NULL), "verification OpenPrinterW failed with error %lu\n", GetLastError());
    if (hVerify)
    {
        cbNeeded = 0;
        bJobVisible = GetJobW(hVerify, dwJobID, 1, (LPBYTE)&JobInfo, sizeof(JobInfo), &cbNeeded) != 0;
        ok(bJobVisible, "scheduled job %lu disappeared when its document handle closed, error %lu\n", dwJobID, GetLastError());
        if (bJobVisible)
        {
            ok(JobInfo.JobInfo1.JobId == dwJobID, "GetJobW returns job %lu\n", JobInfo.JobInfo1.JobId);
            ok((JobInfo.JobInfo1.Status & JOB_STATUS_PAUSED) != 0, "job %lu status 0x%lx is not paused\n", dwJobID, JobInfo.JobInfo1.Status);
        }

        SetJobW(hVerify, dwJobID, 0, NULL, JOB_CONTROL_CANCEL);
    }

Cleanup:
    if (hVerify)
        ClosePrinter(hVerify);
    if (hPrinter)
    {
        if (dwJobID && !bEndDoc)
            AbortPrinter(hPrinter);
        ClosePrinter(hPrinter);
    }
}

START_TEST(ClosePrinter)
{
    SetLastError(0xDEADBEEF);
    ok(!ClosePrinter(NULL), "ClosePrinter returns TRUE!\n");
    ok(GetLastError() == ERROR_INVALID_HANDLE, "ClosePrinter returns error %lu!\n", GetLastError());

    Test_ClosePrinterAfterEndDocKeepsScheduledJob();
}
