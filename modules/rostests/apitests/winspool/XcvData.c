/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for XcvDataW
 * COPYRIGHT:   Copyright 2026 xor2003 <1642627+xor2003@users.noreply.github.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>

static void
Test_XcvDataRejectsPrinterHandle(void)
{
    DWORD cbNeeded = 0;
    DWORD dwStatus = 0xDEADBEEF;
    DWORD dwTimeout = 0;
    DWORD cchPrinterName;
    HANDLE hPrinter = NULL;
    WCHAR wszPrinterName[MAX_PATH];
    BOOL bResult;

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

    SetLastError(ERROR_SUCCESS);
    bResult = XcvDataW(hPrinter, L"GetTransmissionRetryTimeout", NULL, 0,
                       (PBYTE)&dwTimeout, sizeof(dwTimeout), &cbNeeded, &dwStatus);
    ok(!bResult, "XcvDataW succeeds on a printer handle, status %lu\n", dwStatus);
    ok(GetLastError() == ERROR_INVALID_HANDLE, "XcvDataW printer-handle error %lu\n", GetLastError());

    ClosePrinter(hPrinter);
}

static void
Test_XcvDataMonitorStatus(void)
{
    DWORD cbNeeded;
    DWORD dwStatus;
    DWORD dwTimeout = 0;
    HANDLE hXcv = NULL;
    BOOL bResult;

    if (!OpenPrinterW((PWSTR)L",XcvMonitor Local Port", &hXcv, NULL))
    {
        skip("opening the Local Port Xcv monitor failed with error %lu\n", GetLastError());
        return;
    }

    cbNeeded = 0;
    dwStatus = 0xDEADBEEF;
    bResult = XcvDataW(hXcv, L"GetTransmissionRetryTimeout", NULL, 0,
                       (PBYTE)&dwTimeout, sizeof(dwTimeout), &cbNeeded, &dwStatus);
    ok(bResult, "XcvDataW successful command failed with error %lu\n", GetLastError());
    ok(dwStatus == ERROR_SUCCESS, "successful Xcv command status %lu\n", dwStatus);
    ok(cbNeeded == sizeof(dwTimeout), "successful Xcv command needs %lu bytes\n", cbNeeded);

    cbNeeded = 0;
    dwStatus = ERROR_SUCCESS;
    bResult = XcvDataW(hXcv, L"LiberNTNoSuchXcvCommand", NULL, 0,
                       NULL, 0, &cbNeeded, &dwStatus);
    ok(bResult, "XcvDataW did not invoke the monitor for an unknown command, error %lu\n", GetLastError());
    ok(dwStatus == ERROR_INVALID_PARAMETER, "unknown Xcv command status %lu\n", dwStatus);

    ClosePrinter(hXcv);
}

START_TEST(XcvData)
{
    Test_XcvDataRejectsPrinterHandle();
    Test_XcvDataMonitorStatus();
}
