/*
 * PROJECT:     LiberNT Print Spooler DLL API Tests
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     Tests for OpenPrinter2W
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>
#include <string.h>

typedef BOOL (WINAPI *POPENPRINTER2W)(LPCWSTR, LPHANDLE, LPPRINTER_DEFAULTS, PPRINTER_OPTIONS);

START_TEST(OpenPrinter2)
{
    HANDLE hPrinter;
    PRINTER_OPTIONS Options;
    BOOL Success;
    HMODULE Winspool;
    POPENPRINTER2W pOpenPrinter2W;

    Winspool = GetModuleHandleW(L"winspool.drv");
    ok(Winspool != NULL, "winspool.drv not loaded\n");
    if (!Winspool)
        return;
    pOpenPrinter2W = (POPENPRINTER2W)GetProcAddress(Winspool, "OpenPrinter2W");
    ok(pOpenPrinter2W != NULL, "OpenPrinter2W missing from winspool.drv\n");
    if (!pOpenPrinter2W)
        return;

    /* Give no handle at all, this has to fail (win11: ERROR_INVALID_PARAMETER) */
    SetLastError(0xDEADBEEF);
    ok(!pOpenPrinter2W(NULL, NULL, NULL, NULL), "OpenPrinter2W returns TRUE!\n");
    ok(GetLastError() == ERROR_INVALID_PARAMETER, "OpenPrinter2W returns error %lu!\n", GetLastError());

    /*
     * A wrong cbSize is not validated on Windows 11: the outcome is the
     * same as without options. Use the local print server name so the
     * open itself succeeds and only validation could fail it.
     */
    memset(&Options, 0, sizeof(Options));
    Options.cbSize = 4;
    SetLastError(0xDEADBEEF);
    Success = pOpenPrinter2W(NULL, &hPrinter, NULL, &Options);
    ok(Success, "OpenPrinter2W with wrong cbSize returns FALSE, error %lu!\n", GetLastError());
    if (Success)
        ClosePrinter(hPrinter);

    /* Unknown flag bits are not validated either */
    Options.cbSize = sizeof(Options);
    Options.dwFlags = 0x100;
    SetLastError(0xDEADBEEF);
    Success = pOpenPrinter2W(NULL, &hPrinter, NULL, &Options);
    ok(Success, "OpenPrinter2W with unknown flags returns FALSE, error %lu!\n", GetLastError());
    if (Success)
        ClosePrinter(hPrinter);

    /* A proper options structure opens the local print server */
    Options.cbSize = sizeof(Options);
    Options.dwFlags = 0;
    SetLastError(0xDEADBEEF);
    Success = pOpenPrinter2W(NULL, &hPrinter, NULL, &Options);
    ok(Success, "OpenPrinter2W returns FALSE, error %lu!\n", GetLastError());
    if (Success)
        ClosePrinter(hPrinter);

    /* Without options it behaves exactly like OpenPrinterW */
    SetLastError(0xDEADBEEF);
    Success = pOpenPrinter2W(NULL, &hPrinter, NULL, NULL);
    ok(Success, "OpenPrinter2W returns FALSE, error %lu!\n", GetLastError());
    if (Success)
        ClosePrinter(hPrinter);
}
