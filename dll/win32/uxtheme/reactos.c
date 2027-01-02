/* ReactOS native integration retained around the Wine uxtheme engine. */

#include "uxthemep.h"

#include <uxundoc.h>
#include <imm.h>
#include <immdev.h>
#include <imm32_undoc.h>
#include <ddeml.h>
#include <libernt/dwmframe.h>
#include <libernt/lntspi.h>

BOOL WINAPI NtUserLoadUserApiHook(void);

HINSTANCE hDllInst;
DWORD gdwErrorInfoTlsIndex = TLS_OUT_OF_INDEXES;

BOOL UXTHEME_UsesDefaultSysColors(void)
{
    return UserUsesLightColors();
}

void UXTHEME_NotifyWin32kThemeActive(BOOL Active)
{
    LNTSWITCH Switch = { sizeof(Switch), Active };

    SystemParametersInfoW(SPI_SETLNTTHEMEACTIVE, 0, &Switch, 0);
}

BOOL UXTHEME_ColorSchemeChanged(BOOL Light)
{
    return UserSetLightColorScheme(Light);
}

BOOL UXTHEME_IsDwmComposing(void)
{
    return DwmKmIsEnabled(0);
}

BOOL UXTHEME_LoadThemeHooks(void)
{
    if (!g_bThemeHooksActive && !RtlIsThreadWithinLoaderCallout())
        NtUserLoadUserApiHook();
    return g_bThemeHooksActive;
}

static BOOL CALLBACK send_theme_changed(HWND hwnd, LPARAM enable)
{
    SendMessageW(hwnd, WM_THEMECHANGED, enable, 0);
    RedrawWindow(hwnd, NULL, NULL, RDW_ERASE | RDW_FRAME | RDW_INVALIDATE);
    return TRUE;
}

BOOL CALLBACK UXTHEME_broadcast_theme_changed(HWND hwnd, LPARAM enable)
{
    if (!hwnd)
        EnumWindows(UXTHEME_broadcast_theme_changed, enable);
    else
    {
        send_theme_changed(hwnd, enable);
        EnumChildWindows(hwnd, send_theme_changed, enable);
    }
    return TRUE;
}

HTHEME WINAPI OpenThemeDataFromFile(HTHEMEFILE theme_file, HWND hwnd,
                                    const WCHAR *class_list, DWORD flags)
{
    PTHEME_CLASS theme;
    UINT dpi = GetDpiForWindow(hwnd);

    if (!theme_file || !class_list)
    {
        SetLastError(E_POINTER);
        return NULL;
    }
    if (!dpi)
        dpi = GetDpiForSystem();
    if (flags & ~OTD_NONCLIENT)
        FIXME("unhandled flags: %#lx\n", flags & ~OTD_NONCLIENT);

    theme = MSSTYLES_OpenThemeClassFromFile(theme_file, NULL, class_list, dpi);
    SetLastError(theme ? ERROR_SUCCESS : E_PROP_ID_UNSUPPORTED);
    return theme;
}

HRESULT WINAPI SetSystemVisualStyle(const WCHAR *style_file, const WCHAR *color,
                                    const WCHAR *size, UINT flags)
{
    PTHEME_FILE theme_file = NULL;
    HRESULT hr;

    if (style_file)
    {
        if (!g_bThemeHooksActive && !UXTHEME_LoadThemeHooks())
            return E_FAIL;
        if (color && !*color)
            color = NULL;
        if (size && !*size)
            size = NULL;
        if (FAILED(hr = MSSTYLES_OpenThemeFile(style_file, color, size, &theme_file)))
            return hr;
    }

    hr = ApplyTheme(theme_file, flags, NULL);
    if (theme_file)
        MSSTYLES_CloseThemeFile(theme_file);
    return hr;
}

BOOL WINAPI EnableTextScalingForCurrentProcess(void)
{
    return TRUE;
}

BOOL WINAPI EnableTextScalingForWindow(HWND hwnd)
{
    UNREFERENCED_PARAMETER(hwnd);
    return FALSE;
}
