/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests how the caption button width and the minimum window width follow the non-client metrics
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "precomp.h"

#include <winreg.h>

#define MINIMUM_STORED_WIDTH 8

static NONCLIENTMETRICSW Initial;

static
BOOL
SetCaption(
    _In_ INT Width,
    _In_ INT Height)
{
    NONCLIENTMETRICSW Metrics = Initial;

    Metrics.iCaptionWidth = Width;
    Metrics.iCaptionHeight = Height;
    return SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0);
}

static
INT
ReportedCaptionWidth(VOID)
{
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };

    if (!SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
        return -1;
    return Metrics.iCaptionWidth;
}

static
INT
StoredCaptionWidth(VOID)
{
    WCHAR Value[32] = L"";
    DWORD Size = sizeof(Value) - sizeof(WCHAR);
    HKEY Key;
    LONG Number;
    INT Dpi;
    HDC Dc;

    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Control Panel\\Desktop\\WindowMetrics", 0, KEY_QUERY_VALUE, &Key) != ERROR_SUCCESS)
        return 0;
    if (RegQueryValueExW(Key, L"CaptionWidth", NULL, NULL, (PBYTE)Value, &Size) != ERROR_SUCCESS)
        Value[0] = UNICODE_NULL;
    RegCloseKey(Key);

    Dc = GetDC(NULL);
    Dpi = GetDeviceCaps(Dc, LOGPIXELSX);
    ReleaseDC(NULL, Dc);

    Number = _wtol(Value);
    return Number < 0 ? MulDiv(-Number, Dpi, 1440) : Number;
}

START_TEST(CaptionMetrics)
{
    static const INT Widths[] = { 60, 36, 22, MINIMUM_STORED_WIDTH, 4 };
    static const INT Heights[] = { 18, 30, 40, 66, 120 };
    INT Stored, DefaultMinimum, Base, Height, Button, Minimum, Expected;
    ULONG i;

    Initial.cbSize = sizeof(Initial);
    ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Initial), &Initial, 0), "The metrics cannot be read: %lu\n", GetLastError());
    Stored = StoredCaptionWidth();
    Height = GetSystemMetrics(SM_CYSIZE);
    Button = GetSystemMetrics(SM_CXSIZE);
    DefaultMinimum = GetSystemMetrics(SM_CXMIN);

    ok(Height == Initial.iCaptionHeight, "SM_CYSIZE is %d, the caption height %d\n", Height, Initial.iCaptionHeight);
    ok(Button == MulDiv(Height, 28, 17), "SM_CXSIZE is %d for a caption height of %d, expected %d\n", Button, Height, MulDiv(Height, 28, 17));
    ok(Initial.iCaptionWidth == Button, "The reported caption width is %d, SM_CXSIZE is %d\n", Initial.iCaptionWidth, Button);
    ok(Stored == 22, "The stored caption width is %d, expected 22\n", Stored);
    ok(GetSystemMetrics(SM_CXMINTRACK) == DefaultMinimum, "SM_CXMINTRACK is %d, SM_CXMIN %d\n", GetSystemMetrics(SM_CXMINTRACK), DefaultMinimum);

    ok(SetCaption(20, Initial.iCaptionHeight), "The metrics cannot be set: %lu\n", GetLastError());
    Base = GetSystemMetrics(SM_CXMIN);
    ok(GetSystemMetrics(SM_CXSIZE) == Button, "A stored width of 20 made SM_CXSIZE %d\n", GetSystemMetrics(SM_CXSIZE));
    ok(ReportedCaptionWidth() == Button, "A stored width of 20 is reported as %d, expected %d\n", ReportedCaptionWidth(), Button);

    for (i = 0; i < RTL_NUMBER_OF(Widths); i++)
    {
        ok(SetCaption(Widths[i], Initial.iCaptionHeight), "%d: the metrics cannot be set: %lu\n", Widths[i], GetLastError());
        Minimum = GetSystemMetrics(SM_CXMIN);
        Expected = Base + 3 * (max(Widths[i], MINIMUM_STORED_WIDTH) - 20);
        ok(Minimum == Expected, "A stored width of %d gives SM_CXMIN %d, expected %d\n", Widths[i], Minimum, Expected);
        ok(GetSystemMetrics(SM_CXMINTRACK) == Minimum, "A stored width of %d gives SM_CXMINTRACK %d, SM_CXMIN %d\n",
           Widths[i], GetSystemMetrics(SM_CXMINTRACK), Minimum);
        ok(GetSystemMetrics(SM_CXSIZE) == Button, "A stored width of %d made SM_CXSIZE %d\n", Widths[i], GetSystemMetrics(SM_CXSIZE));
        ok(ReportedCaptionWidth() == Button, "A stored width of %d is reported as %d, expected %d\n",
           Widths[i], ReportedCaptionWidth(), Button);
        if (Widths[i] == 22)
            ok(Minimum == DefaultMinimum, "A stored width of 22 gives SM_CXMIN %d, the default is %d\n", Minimum, DefaultMinimum);
    }

    for (i = 0; i < RTL_NUMBER_OF(Heights); i++)
    {
        ok(SetCaption(22, Heights[i]), "%d: the metrics cannot be set: %lu\n", Heights[i], GetLastError());
        ok(GetSystemMetrics(SM_CYSIZE) == Heights[i], "A caption height of %d gives SM_CYSIZE %d\n", Heights[i], GetSystemMetrics(SM_CYSIZE));
        Expected = MulDiv(Heights[i], 28, 17);
        ok(GetSystemMetrics(SM_CXSIZE) == Expected, "A caption height of %d gives SM_CXSIZE %d, expected %d\n",
           Heights[i], GetSystemMetrics(SM_CXSIZE), Expected);
        ok(ReportedCaptionWidth() == Expected, "A caption height of %d is reported with a width of %d, expected %d\n",
           Heights[i], ReportedCaptionWidth(), Expected);
    }

    ok(SetCaption(Stored ? Stored : 22, Initial.iCaptionHeight), "The metrics cannot be restored: %lu\n", GetLastError());
    ok(GetSystemMetrics(SM_CXMIN) == DefaultMinimum || Stored != 22, "SM_CXMIN is %d after the test, it was %d\n",
       GetSystemMetrics(SM_CXMIN), DefaultMinimum);
}
