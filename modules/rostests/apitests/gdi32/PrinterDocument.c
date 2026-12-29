/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Printer DC and direct GDI document lifecycle
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define STANDALONE
#include <wine/test.h>
#include <wingdi.h>

static BOOL
ReadSetting(PCWSTR Name, PWSTR Value, DWORD Capacity)
{
    DWORD Length = GetEnvironmentVariableW(Name, Value, Capacity);

    return Length && Length < Capacity;
}

static BOOL
CheckPrinterGeometry(HDC Context)
{
    INT Width = GetDeviceCaps(Context, HORZRES);
    INT Height = GetDeviceCaps(Context, VERTRES);
    INT DpiX = GetDeviceCaps(Context, LOGPIXELSX);
    INT DpiY = GetDeviceCaps(Context, LOGPIXELSY);
    INT Technology = GetDeviceCaps(Context, TECHNOLOGY);

    ok(Technology == DT_RASPRINTER, "Printer technology %d\n", Technology);
    ok(Width > 0 && Height > 0, "Printable area %dx%d\n", Width, Height);
    ok(DpiX > 0 && DpiY > 0, "Printer resolution %dx%d\n", DpiX, DpiY);
    trace("Printable area %dx%d, DPI %dx%d, physical %dx%d, offset %d,%d\n",
          Width, Height, DpiX, DpiY,
          GetDeviceCaps(Context, PHYSICALWIDTH), GetDeviceCaps(Context, PHYSICALHEIGHT),
          GetDeviceCaps(Context, PHYSICALOFFSETX), GetDeviceCaps(Context, PHYSICALOFFSETY));
    return Width > 0 && Height > 0 && DpiX > 0 && DpiY > 0 && Technology == DT_RASPRINTER;
}

static BOOL
PrintPage(HDC Context, UINT Page)
{
    static const WCHAR Labels[][22] = {L"LNT-3912-PAGE-1", L"LNT-3912-PAGE-2"};
    INT Result;
    BOOL Drawn;

    Result = StartPage(Context);
    ok(Result > 0, "StartPage %u returned %d, last error %lu\n", Page + 1, Result, GetLastError());
    if (Result <= 0)
        return FALSE;

    Drawn = TextOutW(Context, 120, Page ? 240 : 120, Labels[Page], lstrlenW(Labels[Page]));
    ok(Drawn, "TextOutW on page %u failed, last error %lu\n", Page + 1, GetLastError());
    Drawn = Rectangle(Context, 120, 360, Page ? 280 : 440, 480) && Drawn;
    ok(Drawn, "Page %u drawing did not complete, last error %lu\n", Page + 1, GetLastError());
    if (!Drawn)
        return FALSE;

    Result = EndPage(Context);
    ok(Result > 0, "EndPage %u returned %d, last error %lu\n", Page + 1, Result, GetLastError());
    return Result > 0;
}

static void AbortPrinterPage(HDC Context, PCWSTR Output)
{
    DOCINFOW Document = {0};
    INT Result;
    DWORD Error;

    SetLastError(ERROR_SUCCESS);
    Error = GetFileAttributesW(Output) == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_ALREADY_EXISTS;
    if (Error != ERROR_FILE_NOT_FOUND)
    {
        skip("Use a fresh abort output file in an existing directory, attributes error %lu\n", Error);
        return;
    }

    Document.cbSize = sizeof(Document);
    Document.lpszDocName = L"LNT-3912 aborted GDI document";
    Document.lpszOutput = Output;
    Result = StartDocW(Context, &Document);
    ok(Result > 0, "StartDocW before AbortDoc returned %d, last error %lu\n", Result, GetLastError());
    if (Result <= 0)
        return;

    Result = StartPage(Context);
    ok(Result > 0, "StartPage before AbortDoc returned %d, last error %lu\n", Result, GetLastError());
    if (Result > 0)
        ok(Rectangle(Context, 120, 120, 300, 300), "Drawing before AbortDoc failed\n");

    Result = AbortDoc(Context);
    ok(Result > 0, "AbortDoc returned %d, last error %lu\n", Result, GetLastError());
}

START_TEST(PrinterDocument)
{
    WCHAR Queue[256], Output[MAX_PATH], AbortOutput[MAX_PATH];
    DOCINFOW Document = {0};
    HDC Context;
    INT Job, Result;
    DWORD Error;

    if (!ReadSetting(L"LNT_TEST_PDF_QUEUE", Queue, ARRAYSIZE(Queue)) ||
        !ReadSetting(L"LNT_TEST_PDF_OUTPUT", Output, ARRAYSIZE(Output)))
    {
        skip("Set LNT_TEST_PDF_QUEUE and LNT_TEST_PDF_OUTPUT for a disposable PDF queue and fresh absolute file\n");
        return;
    }

    SetLastError(ERROR_SUCCESS);
    Error = GetFileAttributesW(Output) == INVALID_FILE_ATTRIBUTES ? GetLastError() : ERROR_ALREADY_EXISTS;
    if (Error != ERROR_FILE_NOT_FOUND)
    {
        skip("Use a fresh file in an existing directory, attributes error %lu\n", Error);
        return;
    }

    Context = CreateICW(L"WINSPOOL", Queue, NULL, NULL);
    ok(Context != NULL, "CreateICW for '%ls' failed, last error %lu\n", Queue, GetLastError());
    if (Context)
    {
        CheckPrinterGeometry(Context);
        ok(DeleteDC(Context), "Deleting printer information context failed\n");
    }

    Context = CreateDCW(L"WINSPOOL", Queue, NULL, NULL);
    ok(Context != NULL, "CreateDCW for '%ls' failed, last error %lu\n", Queue, GetLastError());
    if (!Context)
        return;

    if (ReadSetting(L"LNT_TEST_PDF_ABORT_OUTPUT", AbortOutput, ARRAYSIZE(AbortOutput)))
    {
        if (lstrcmpiW(Output, AbortOutput))
        {
            AbortPrinterPage(Context, AbortOutput);
            ok(DeleteDC(Context), "Deleting the aborted printer DC failed\n");
            Context = CreateDCW(L"WINSPOOL", Queue, NULL, NULL);
            ok(Context != NULL, "Creating a new printer DC after abort failed, last error %lu\n", GetLastError());
            if (!Context)
                return;
        }
        else
            skip("Use a distinct file for the aborted document\n");
    }

    if (CheckPrinterGeometry(Context))
    {
        Document.cbSize = sizeof(Document);
        Document.lpszDocName = L"LNT-3912 two-page GDI probe";
        Document.lpszOutput = Output;
        Job = StartDocW(Context, &Document);
        ok(Job > 0, "StartDocW returned %d, last error %lu\n", Job, GetLastError());
        if (Job > 0)
        {
            trace("Spool job %d\n", Job);
            Result = PrintPage(Context, 0) && PrintPage(Context, 1) ? EndDoc(Context) : 0;
            ok(Result > 0, "Document completion returned %d, last error %lu\n", Result, GetLastError());
            if (Result <= 0)
                AbortDoc(Context);
        }
    }

    ok(DeleteDC(Context), "Deleting printer DC failed\n");
    /* The harness waits for the spooler and inspects the PDF independently. */
}
