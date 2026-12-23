/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for OpenPrinter2A/OpenPrinter2W
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define WIN32_NO_STATUS
#include <windef.h>
#include <winbase.h>
#include <wingdi.h>
#include <winspool.h>

typedef BOOL (WINAPI *PFN_OPEN_PRINTER2W)(LPCWSTR, LPHANDLE, LPPRINTER_DEFAULTSW, PPRINTER_OPTIONSW);
typedef BOOL (WINAPI *PFN_OPEN_PRINTER2A)(LPCSTR, LPHANDLE, LPPRINTER_DEFAULTSA, PPRINTER_OPTIONSA);

static PFN_OPEN_PRINTER2W pOpenPrinter2W;
static PFN_OPEN_PRINTER2A pOpenPrinter2A;

static
void
OpenReference(
    _In_opt_ LPWSTR Name,
    _Out_ PBOOL Opened,
    _Out_ PDWORD Error)
{
    HANDLE Printer = NULL;

    SetLastError(0xDEADBEEF);
    *Opened = OpenPrinterW(Name, &Printer, NULL);
    *Error = GetLastError();
    if (*Opened)
        ClosePrinter(Printer);
}

static
void
TestOpenW(
    _In_opt_ LPWSTR Name,
    _In_opt_ PPRINTER_OPTIONSW Options)
{
    HANDLE Printer = NULL;
    BOOL Expected, Opened;
    DWORD ExpectedError, Error;

    OpenReference(Name, &Expected, &ExpectedError);

    SetLastError(0xDEADBEEF);
    Opened = pOpenPrinter2W(Name, &Printer, NULL, Options);
    Error = GetLastError();
    ok_eq_bool(Opened, Expected);
    ok_eq_ulong(Error, ExpectedError);
    if (Opened)
    {
        ok(Printer != NULL, "Printer is NULL\n");
        ok(ClosePrinter(Printer), "ClosePrinter failed with %lu\n", GetLastError());
    }
}

static
void
TestOpenA(
    _In_opt_ LPSTR Name,
    _In_opt_ PPRINTER_OPTIONSA Options)
{
    HANDLE Printer = NULL;

    SetLastError(0xDEADBEEF);
    ok_eq_bool(pOpenPrinter2A(Name, &Printer, NULL, Options), FALSE);
    ok_eq_ulong(GetLastError(), ERROR_NOT_SUPPORTED);
    ok_eq_pointer(Printer, NULL);
}

START_TEST(OpenPrinter2)
{
    HMODULE Winspool = GetModuleHandleW(L"winspool.drv");
    PRINTER_OPTIONSW OptionsW;
    PRINTER_OPTIONSA OptionsA;

    ok(Winspool != NULL, "winspool.drv is not loaded\n");
    if (Winspool == NULL)
        return;

    pOpenPrinter2W = (PFN_OPEN_PRINTER2W)GetProcAddress(Winspool, "OpenPrinter2W");
    pOpenPrinter2A = (PFN_OPEN_PRINTER2A)GetProcAddress(Winspool, "OpenPrinter2A");
    ok(pOpenPrinter2W != NULL, "OpenPrinter2W is not exported\n");
    ok(pOpenPrinter2A != NULL, "OpenPrinter2A is not exported\n");
    if (pOpenPrinter2W == NULL || pOpenPrinter2A == NULL)
        return;

    SetLastError(0xDEADBEEF);
    ok_eq_bool(pOpenPrinter2W(NULL, NULL, NULL, NULL), FALSE);
    ok_eq_ulong(GetLastError(), ERROR_INVALID_PARAMETER);

    SetLastError(0xDEADBEEF);
    ok_eq_bool(pOpenPrinter2A(NULL, NULL, NULL, NULL), FALSE);
    ok_eq_ulong(GetLastError(), ERROR_NOT_SUPPORTED);

    OptionsW.cbSize = sizeof(OptionsW);
    OptionsW.dwFlags = PRINTER_OPTION_NO_CACHE;
    OptionsA.cbSize = sizeof(OptionsA);
    OptionsA.dwFlags = PRINTER_OPTION_NO_CACHE;

    TestOpenW(NULL, NULL);
    TestOpenW(NULL, &OptionsW);
    TestOpenW(L"LiberNT Missing Printer", &OptionsW);
    TestOpenA(NULL, NULL);
    TestOpenA(NULL, &OptionsA);
    TestOpenA("LiberNT Missing Printer", &OptionsA);

    OptionsW.cbSize = 0;
    OptionsW.dwFlags = 0;
    TestOpenW(NULL, &OptionsW);
    OptionsW.cbSize = sizeof(OptionsW);
    OptionsW.dwFlags = 0;
    TestOpenW(NULL, &OptionsW);
    OptionsW.cbSize = 4;
    TestOpenW(NULL, &OptionsW);
    OptionsW.cbSize = sizeof(OptionsW);
    OptionsW.dwFlags = 0x100;
    TestOpenW(NULL, &OptionsW);
    OptionsW.dwFlags = PRINTER_OPTION_CACHE | PRINTER_OPTION_CLIENT_CHANGE;
    TestOpenW(NULL, &OptionsW);
}
