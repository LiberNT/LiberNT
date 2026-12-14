/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a theme change leaves the stored caption button width alone
 * COPYRIGHT:   Copyright 2026 Eitan Hadar
 */

#include <apitest.h>
#include <winreg.h>
#include <wingdi.h>
#include <winuser.h>
#include <libernt/lnttheme.h>

static INT
StoredCaptionWidth(VOID)
{
    WCHAR Value[32] = L"";
    DWORD Size = sizeof(Value);
    LONG Number;
    HDC Dc;
    INT Dpi;

    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop\\WindowMetrics", L"CaptionWidth", RRF_RT_REG_SZ, NULL,
                     Value, &Size) != ERROR_SUCCESS)
    {
        return 0;
    }
    Dc = GetDC(NULL);
    Dpi = GetDeviceCaps(Dc, LOGPIXELSX);
    ReleaseDC(NULL, Dc);
    Number = _wtol(Value);
    return Number < 0 ? MulDiv(-Number, Dpi, 1440) : Number;
}

START_TEST(lntcaptionwidth)
{
    static const PCWSTR Themes[] = { L"org.libernt.earzu", L"org.kde.breeze.desktop", L"org.libernt.liber",
                                     L"org.libernt.default" };
    HMODULE Engine = LoadLibraryW(L"lnttheme.dll");
    HRESULT (WINAPI *pApply)(PCWSTR) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeApplyGlobalTheme") : NULL;
    HRESULT (WINAPI *pClear)(VOID) = Engine ? (PVOID)GetProcAddress(Engine, "LntThemeClearSelection") : NULL;
    NONCLIENTMETRICSW Metrics = { sizeof(Metrics) };
    WCHAR Previous[MAX_PATH] = L"";
    DWORD Size = sizeof(Previous);
    INT Before = StoredCaptionWidth();
    UINT i;

    if (!pApply || !pClear)
    {
        skip("The theme engine is not available\n");
        return;
    }
    if (RegGetValueW(HKEY_CURRENT_USER, LNT_THEME_KEY, LNT_THEME_VALUE_GLOBAL, RRF_RT_REG_SZ, NULL, Previous, &Size) !=
        ERROR_SUCCESS)
    {
        Previous[0] = 0;
    }
    ok(SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0), "The metrics cannot be read\n");
    Metrics.iCaptionWidth = 24;
    ok(SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, SPIF_UPDATEINIFILE),
       "The metrics cannot be stored\n");
    ok(StoredCaptionWidth() == 24, "The stored caption width is %d instead of 24\n", StoredCaptionWidth());
    for (i = 0; i < ARRAYSIZE(Themes); i++)
    {
        ok(pApply(Themes[i]) == S_OK, "The theme %S could not be applied\n", Themes[i]);
        ok(StoredCaptionWidth() == 24, "%S changed the stored caption width to %d\n", Themes[i], StoredCaptionWidth());
    }
    ok(pClear() == S_OK, "The theme could not be cleared\n");
    ok(StoredCaptionWidth() == 24, "Clearing the theme changed the stored caption width to %d\n", StoredCaptionWidth());
    if (Previous[0])
        pApply(Previous);
    if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, 0))
    {
        Metrics.iCaptionWidth = Before;
        SystemParametersInfoW(SPI_SETNONCLIENTMETRICS, sizeof(Metrics), &Metrics, SPIF_UPDATEINIFILE);
    }
}
