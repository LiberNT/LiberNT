/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Win32k printer DC document and page transitions
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/print.c"
#include <hostrt.h>

#define TEST_DC ((HDC)(ULONG_PTR)0x00010040)

static W32K_DC Dc;
static W32K_SURFACE Surface;
static W32K_PRINTER_PDEV ResetPrinter;
static ULONG LastError;

PW32K_DC W32kLockDc(HDC Handle)
{
    if (Handle != TEST_DC)
    {
        W32kSetLastError(ERROR_INVALID_HANDLE);
        return NULL;
    }
    HOST_CHECK(Dc.Lock == 0);
    Dc.Lock = 1;
    return &Dc;
}

VOID W32kUnlockDc(PW32K_DC Locked)
{
    HOST_CHECK(Locked == &Dc);
    HOST_CHECK(Dc.Lock == 1);
    Dc.Lock = 0;
}

VOID NTAPI W32kSetLastError(ULONG Error)
{
    LastError = Error;
}

int main(void)
{
    HOST_CHECK(!NtGdiStartDoc(NULL, NULL, NULL, 1));
    HOST_CHECK(LastError == ERROR_INVALID_HANDLE);

    Dc.Kind = W32kDcDisplay;
    HOST_CHECK(!NtGdiStartPage(TEST_DC));
    HOST_CHECK(LastError == ERROR_INVALID_PARAMETER);

    Dc.Kind = W32kDcPrinter;
    HOST_CHECK(!NtGdiStartDoc(TEST_DC, NULL, NULL, 1));
    HOST_CHECK(LastError == ERROR_INVALID_PARAMETER);
    Dc.Surface = &Surface;

    HOST_CHECK(!NtGdiStartDoc(TEST_DC, NULL, NULL, 0));
    HOST_CHECK(!NtGdiEndDoc(TEST_DC));
    Dc.ResetPrinter = &ResetPrinter;
    HOST_CHECK(!NtGdiStartDoc(TEST_DC, NULL, NULL, 7));
    HOST_CHECK(LastError == ERROR_INVALID_PRINTER_STATE);
    HOST_CHECK(Dc.PrintJob == 0);
    Dc.ResetPrinter = NULL;

    HOST_CHECK(NtGdiStartDoc(TEST_DC, NULL, NULL, 7) == 7);
    HOST_CHECK(!NtGdiStartDoc(TEST_DC, NULL, NULL, 8));
    HOST_CHECK(Dc.PrintJob == 7);
    HOST_CHECK(!NtGdiEndPage(TEST_DC));

    Dc.ResetPrinter = &ResetPrinter;
    HOST_CHECK(!NtGdiStartPage(TEST_DC));
    HOST_CHECK(!NtGdiEndDoc(TEST_DC));
    HOST_CHECK(!NtGdiAbortDoc(TEST_DC));
    HOST_CHECK(Dc.PrintJob == 7 && !Dc.PrintPageOpen);
    Dc.ResetPrinter = NULL;

    HOST_CHECK(NtGdiStartPage(TEST_DC));
    HOST_CHECK(Dc.PrintPageOpen);
    HOST_CHECK(!NtGdiStartPage(TEST_DC));
    HOST_CHECK(!NtGdiEndDoc(TEST_DC));
    HOST_CHECK(NtGdiEndPage(TEST_DC));
    HOST_CHECK(!Dc.PrintPageOpen);
    HOST_CHECK(NtGdiStartPage(TEST_DC));
    HOST_CHECK(NtGdiEndPage(TEST_DC));
    HOST_CHECK(NtGdiEndDoc(TEST_DC));
    HOST_CHECK(Dc.PrintJob == 0);

    HOST_CHECK(NtGdiStartDoc(TEST_DC, NULL, NULL, 9) == 9);
    HOST_CHECK(NtGdiStartPage(TEST_DC));
    HOST_CHECK(NtGdiAbortDoc(TEST_DC));
    HOST_CHECK(Dc.PrintJob == 0 && !Dc.PrintPageOpen && Dc.PrintAborted);
    HOST_CHECK(!NtGdiStartDoc(TEST_DC, NULL, NULL, 10));
    HOST_CHECK(!NtGdiAbortDoc(TEST_DC));
    HOST_CHECK(Dc.Lock == 0);
    return 0;
}
