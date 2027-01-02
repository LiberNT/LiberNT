/*
 * System parameters functions
 *
 * Copyright 1994 Alexandre Julliard
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "ntstatus.h"
#define WIN32_NO_STATUS
#include "user_private.h"
#include "controls.h"
#include <w32kshared.h>
#include "../w32kclient/w32kclientp.h"
#include "wine/asm.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(system);


static HDC display_dc;
static CRITICAL_SECTION display_dc_section;
static CRITICAL_SECTION_DEBUG critsect_debug =
{
    0, 0, &display_dc_section,
    { &critsect_debug.ProcessLocksList, &critsect_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": display_dc_section") }
};
static CRITICAL_SECTION display_dc_section = { &critsect_debug, -1 ,0, 0, 0, 0 };


/* System parameters storage */
static UINT system_dpi;

static void SYSPARAMS_LogFont32WTo32A( const LOGFONTW* font32W, LPLOGFONTA font32A )
{
    font32A->lfHeight = font32W->lfHeight;
    font32A->lfWidth = font32W->lfWidth;
    font32A->lfEscapement = font32W->lfEscapement;
    font32A->lfOrientation = font32W->lfOrientation;
    font32A->lfWeight = font32W->lfWeight;
    font32A->lfItalic = font32W->lfItalic;
    font32A->lfUnderline = font32W->lfUnderline;
    font32A->lfStrikeOut = font32W->lfStrikeOut;
    font32A->lfCharSet = font32W->lfCharSet;
    font32A->lfOutPrecision = font32W->lfOutPrecision;
    font32A->lfClipPrecision = font32W->lfClipPrecision;
    font32A->lfQuality = font32W->lfQuality;
    font32A->lfPitchAndFamily = font32W->lfPitchAndFamily;
    WideCharToMultiByte( CP_ACP, 0, font32W->lfFaceName, -1, font32A->lfFaceName, LF_FACESIZE, NULL, NULL );
    font32A->lfFaceName[LF_FACESIZE-1] = 0;
}

static void SYSPARAMS_LogFont32ATo32W( const LOGFONTA* font32A, LPLOGFONTW font32W )
{
    font32W->lfHeight = font32A->lfHeight;
    font32W->lfWidth = font32A->lfWidth;
    font32W->lfEscapement = font32A->lfEscapement;
    font32W->lfOrientation = font32A->lfOrientation;
    font32W->lfWeight = font32A->lfWeight;
    font32W->lfItalic = font32A->lfItalic;
    font32W->lfUnderline = font32A->lfUnderline;
    font32W->lfStrikeOut = font32A->lfStrikeOut;
    font32W->lfCharSet = font32A->lfCharSet;
    font32W->lfOutPrecision = font32A->lfOutPrecision;
    font32W->lfClipPrecision = font32A->lfClipPrecision;
    font32W->lfQuality = font32A->lfQuality;
    font32W->lfPitchAndFamily = font32A->lfPitchAndFamily;
    MultiByteToWideChar( CP_ACP, 0, font32A->lfFaceName, -1, font32W->lfFaceName, LF_FACESIZE );
    font32W->lfFaceName[LF_FACESIZE-1] = 0;
}

static void SYSPARAMS_NonClientMetrics32WTo32A( const NONCLIENTMETRICSW* lpnm32W, LPNONCLIENTMETRICSA lpnm32A )
{
    lpnm32A->iBorderWidth	= lpnm32W->iBorderWidth;
    lpnm32A->iScrollWidth	= lpnm32W->iScrollWidth;
    lpnm32A->iScrollHeight	= lpnm32W->iScrollHeight;
    lpnm32A->iCaptionWidth	= lpnm32W->iCaptionWidth;
    lpnm32A->iCaptionHeight	= lpnm32W->iCaptionHeight;
    SYSPARAMS_LogFont32WTo32A(  &lpnm32W->lfCaptionFont,	&lpnm32A->lfCaptionFont );
    lpnm32A->iSmCaptionWidth	= lpnm32W->iSmCaptionWidth;
    lpnm32A->iSmCaptionHeight	= lpnm32W->iSmCaptionHeight;
    SYSPARAMS_LogFont32WTo32A( &lpnm32W->lfSmCaptionFont,	&lpnm32A->lfSmCaptionFont );
    lpnm32A->iMenuWidth		= lpnm32W->iMenuWidth;
    lpnm32A->iMenuHeight	= lpnm32W->iMenuHeight;
    SYSPARAMS_LogFont32WTo32A( &lpnm32W->lfMenuFont,		&lpnm32A->lfMenuFont );
    SYSPARAMS_LogFont32WTo32A( &lpnm32W->lfStatusFont,		&lpnm32A->lfStatusFont );
    SYSPARAMS_LogFont32WTo32A( &lpnm32W->lfMessageFont,		&lpnm32A->lfMessageFont );
    if (lpnm32A->cbSize > FIELD_OFFSET(NONCLIENTMETRICSA, iPaddedBorderWidth))
    {
        if (lpnm32W->cbSize > FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth))
            lpnm32A->iPaddedBorderWidth = lpnm32W->iPaddedBorderWidth;
        else
            lpnm32A->iPaddedBorderWidth = 0;
    }
}

static void SYSPARAMS_NonClientMetrics32ATo32W( const NONCLIENTMETRICSA* lpnm32A, LPNONCLIENTMETRICSW lpnm32W )
{
    lpnm32W->iBorderWidth	= lpnm32A->iBorderWidth;
    lpnm32W->iScrollWidth	= lpnm32A->iScrollWidth;
    lpnm32W->iScrollHeight	= lpnm32A->iScrollHeight;
    lpnm32W->iCaptionWidth	= lpnm32A->iCaptionWidth;
    lpnm32W->iCaptionHeight	= lpnm32A->iCaptionHeight;
    SYSPARAMS_LogFont32ATo32W(  &lpnm32A->lfCaptionFont,	&lpnm32W->lfCaptionFont );
    lpnm32W->iSmCaptionWidth	= lpnm32A->iSmCaptionWidth;
    lpnm32W->iSmCaptionHeight	= lpnm32A->iSmCaptionHeight;
    SYSPARAMS_LogFont32ATo32W( &lpnm32A->lfSmCaptionFont,	&lpnm32W->lfSmCaptionFont );
    lpnm32W->iMenuWidth		= lpnm32A->iMenuWidth;
    lpnm32W->iMenuHeight	= lpnm32A->iMenuHeight;
    SYSPARAMS_LogFont32ATo32W( &lpnm32A->lfMenuFont,		&lpnm32W->lfMenuFont );
    SYSPARAMS_LogFont32ATo32W( &lpnm32A->lfStatusFont,		&lpnm32W->lfStatusFont );
    SYSPARAMS_LogFont32ATo32W( &lpnm32A->lfMessageFont,		&lpnm32W->lfMessageFont );
    if (lpnm32W->cbSize > FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth))
    {
        if (lpnm32A->cbSize > FIELD_OFFSET(NONCLIENTMETRICSA, iPaddedBorderWidth))
            lpnm32W->iPaddedBorderWidth = lpnm32A->iPaddedBorderWidth;
        else
            lpnm32W->iPaddedBorderWidth = 0;
    }
}


/* Helper functions to retrieve monitors info */

HDC get_display_dc(void)
{
    EnterCriticalSection( &display_dc_section );
    if (!display_dc)
    {
        HDC dc;

        LeaveCriticalSection( &display_dc_section );
        dc = CreateDCW( L"DISPLAY", NULL, NULL, NULL );
        EnterCriticalSection( &display_dc_section );
        if (display_dc)
            DeleteDC(dc);
        else
            display_dc = dc;
    }
    return display_dc;
}

void release_display_dc( HDC hdc )
{
    LeaveCriticalSection( &display_dc_section );
}

/***********************************************************************
 *           SYSPARAMS_Init
 */
void SYSPARAMS_Init(void)
{
    WCHAR buffer[256];
    DWORD option;

    system_dpi = NtUserGetSystemDpiForProcess( NULL );
    W32kClientProcessDpiChanged();

    if (!LdrQueryImageFileExecutionOptions( &NtCurrentTeb()->Peb->ProcessParameters->ImagePathName,
                                            L"dpiAwareness", REG_DWORD, &option, sizeof(option), NULL ))
    {
        TRACE( "got option %lx\n", option );
        if (option <= 2)
        {
            SetProcessDpiAwarenessContext( (DPI_AWARENESS_CONTEXT)~(ULONG_PTR)option );
            return;
        }
    }

    if (QueryActCtxSettingsW( 0, NULL, L"http://schemas.microsoft.com/SMI/2016/WindowsSettings",
                              L"dpiAwareness", buffer, ARRAY_SIZE(buffer), NULL ))
    {
        static const WCHAR * const types[] = { L"unaware", L"system", L"permonitor", L"permonitorv2" };
        WCHAR *p, *start, *end;
        ULONG_PTR i;

        TRACE( "got dpiAwareness=%s\n", debugstr_w(buffer) );
        for (start = buffer; *start; start = end)
        {
            start += wcsspn( start, L" \t\r\n" );
            if (!(end = wcschr( start, ',' ))) end = start + lstrlenW(start);
            else *end++ = 0;
            if ((p = wcspbrk( start, L" \t\r\n" ))) *p = 0;
            for (i = 0; i < ARRAY_SIZE(types); i++)
            {
                if (wcsicmp( start, types[i] )) continue;
                SetProcessDpiAwarenessContext( (DPI_AWARENESS_CONTEXT)~i );
                return;
            }
        }
    }
    else if (QueryActCtxSettingsW( 0, NULL, L"http://schemas.microsoft.com/SMI/2005/WindowsSettings",
                                   L"dpiAware", buffer, ARRAY_SIZE(buffer), NULL ))
    {
        TRACE( "got dpiAware=%s\n", debugstr_w(buffer) );
        if (!wcsicmp( buffer, L"true" ))
            SetProcessDpiAwarenessContext( DPI_AWARENESS_CONTEXT_SYSTEM_AWARE );
        else if (!wcsicmp( buffer, L"true/pm" ) || !wcsicmp( buffer, L"per monitor" ))
            SetProcessDpiAwarenessContext( DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE );
        else
            SetProcessDpiAwarenessContext( DPI_AWARENESS_CONTEXT_UNAWARE );
    }
}

/***********************************************************************
 *	        SystemParametersInfoForDpi (USER32.@)
 */
BOOL WINAPI SystemParametersInfoForDpi( UINT action, UINT val, PVOID ptr, UINT winini, UINT dpi )
{
    return NtUserSystemParametersInfoForDpi( action, val, ptr, winini, dpi );
}


static RTL_SRWLOCK HighContrastLock = RTL_SRWLOCK_INIT;
static WCHAR HighContrastSchemeW[MAX_PATH];
static CHAR HighContrastSchemeA[MAX_PATH * 4];

static BOOL
QueryHighContrast(UINT uiParam, UINT fWinIni, HIGHCONTRASTW *Request, WCHAR *Scheme)
{
    DWORD Size = MAX_PATH * sizeof(WCHAR);

    Request->cbSize = sizeof(*Request);
    Request->dwFlags = 0;
    Request->lpszDefaultScheme = NULL;
    if (!NtUserSystemParametersInfo(SPI_GETHIGHCONTRAST, uiParam, Request, fWinIni))
        return FALSE;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Accessibility\\HighContrast", L"High Contrast Scheme",
            RRF_RT_REG_SZ, NULL, Scheme, &Size) != ERROR_SUCCESS)
        Scheme[0] = 0;
    return TRUE;
}

static BOOL
GetHighContrastW(UINT uiParam, LPHIGHCONTRASTW HighContrast, UINT fWinIni)
{
    HIGHCONTRASTW Request;
    WCHAR Scheme[MAX_PATH];

    if (!HighContrast || HighContrast->cbSize != sizeof(HIGHCONTRASTW))
        return NtUserSystemParametersInfo(SPI_GETHIGHCONTRAST, uiParam, HighContrast, fWinIni);
    if (!QueryHighContrast(uiParam, fWinIni, &Request, Scheme))
        return FALSE;

    RtlAcquireSRWLockExclusive(&HighContrastLock);
    if (wcscmp(HighContrastSchemeW, Scheme))
        RtlCopyMemory(HighContrastSchemeW, Scheme, (wcslen(Scheme) + 1) * sizeof(WCHAR));
    RtlReleaseSRWLockExclusive(&HighContrastLock);

    HighContrast->dwFlags = Request.dwFlags;
    HighContrast->lpszDefaultScheme = HighContrastSchemeW;
    return TRUE;
}

/***********************************************************************
 *		SystemParametersInfoW (USER32.@)
 */
BOOL WINAPI RealSystemParametersInfoW( UINT action, UINT val, void *ptr, UINT winini )
{
    if (action == SPI_GETHIGHCONTRAST)
        return GetHighContrastW(val, ptr, winini);
    return NtUserSystemParametersInfo( action, val, ptr, winini );
}


/***********************************************************************
 *		SystemParametersInfoA (USER32.@)
 */
BOOL WINAPI RealSystemParametersInfoA( UINT uiAction, UINT uiParam,
				   PVOID pvParam, UINT fuWinIni )
{
    BOOL ret;

    TRACE("(%u, %u, %p, %u)\n", uiAction, uiParam, pvParam, fuWinIni);

    switch (uiAction)
    {
    case SPI_SETDESKWALLPAPER:			/*     20 */
    case SPI_SETDESKPATTERN:			/*     21 */
    {
	WCHAR buffer[256];
	if (pvParam)
            if (!MultiByteToWideChar( CP_ACP, 0, pvParam, -1, buffer, ARRAY_SIZE( buffer )))
                buffer[ARRAY_SIZE(buffer)-1] = 0;
	ret = RealSystemParametersInfoW( uiAction, uiParam, pvParam ? buffer : NULL, fuWinIni );
	break;
    }

    case SPI_GETICONTITLELOGFONT:		/*     31 */
    {
	LOGFONTW tmp;
	ret = RealSystemParametersInfoW( uiAction, uiParam, pvParam ? &tmp : NULL, fuWinIni );
	if (ret && pvParam)
            SYSPARAMS_LogFont32WTo32A( &tmp, pvParam );
	break;
    }

    case SPI_GETNONCLIENTMETRICS: 		/*     41  WINVER >= 0x400 */
    {
	NONCLIENTMETRICSW tmp;
        LPNONCLIENTMETRICSA lpnmA = pvParam;
        if (lpnmA && (lpnmA->cbSize == sizeof(NONCLIENTMETRICSA) ||
                      lpnmA->cbSize == FIELD_OFFSET(NONCLIENTMETRICSA, iPaddedBorderWidth)))
	{
	    tmp.cbSize = sizeof(NONCLIENTMETRICSW);
	    ret = RealSystemParametersInfoW( uiAction, uiParam, &tmp, fuWinIni );
	    if (ret)
		SYSPARAMS_NonClientMetrics32WTo32A( &tmp, lpnmA );
	}
	else
	    ret = FALSE;
	break;
    }

    case SPI_SETNONCLIENTMETRICS: 		/*     42  WINVER >= 0x400 */
    {
        NONCLIENTMETRICSW tmp;
        LPNONCLIENTMETRICSA lpnmA = pvParam;
        if (lpnmA && (lpnmA->cbSize == sizeof(NONCLIENTMETRICSA) ||
                      lpnmA->cbSize == FIELD_OFFSET(NONCLIENTMETRICSA, iPaddedBorderWidth)))
        {
            tmp.cbSize = (lpnmA->cbSize == sizeof(NONCLIENTMETRICSA)) ? sizeof(NONCLIENTMETRICSW)
                                                                      : FIELD_OFFSET(NONCLIENTMETRICSW, iPaddedBorderWidth);
            SYSPARAMS_NonClientMetrics32ATo32W( lpnmA, &tmp );
            ret = RealSystemParametersInfoW( uiAction, uiParam, &tmp, fuWinIni );
        }
        else
            ret = FALSE;
        break;
    }

    case SPI_GETICONMETRICS:			/*     45  WINVER >= 0x400 */
    {
	ICONMETRICSW tmp;
        LPICONMETRICSA lpimA = pvParam;
	if (lpimA && lpimA->cbSize == sizeof(ICONMETRICSA))
	{
	    tmp.cbSize = sizeof(ICONMETRICSW);
	    ret = RealSystemParametersInfoW( uiAction, uiParam, &tmp, fuWinIni );
	    if (ret)
	    {
		lpimA->iHorzSpacing = tmp.iHorzSpacing;
		lpimA->iVertSpacing = tmp.iVertSpacing;
		lpimA->iTitleWrap   = tmp.iTitleWrap;
		SYSPARAMS_LogFont32WTo32A( &tmp.lfFont, &lpimA->lfFont );
	    }
	}
	else
	    ret = FALSE;
	break;
    }

    case SPI_SETICONMETRICS:			/*     46  WINVER >= 0x400 */
    {
        ICONMETRICSW tmp;
        LPICONMETRICSA lpimA = pvParam;
        if (lpimA && lpimA->cbSize == sizeof(ICONMETRICSA))
        {
            tmp.cbSize = sizeof(ICONMETRICSW);
            tmp.iHorzSpacing = lpimA->iHorzSpacing;
            tmp.iVertSpacing = lpimA->iVertSpacing;
            tmp.iTitleWrap = lpimA->iTitleWrap;
            SYSPARAMS_LogFont32ATo32W(  &lpimA->lfFont, &tmp.lfFont);
            ret = RealSystemParametersInfoW( uiAction, uiParam, &tmp, fuWinIni );
        }
        else
            ret = FALSE;
        break;
    }

    case SPI_GETHIGHCONTRAST:
    {
        LPHIGHCONTRASTA HighContrast = (LPHIGHCONTRASTA)pvParam;
        HIGHCONTRASTW Wide;
        WCHAR Scheme[MAX_PATH];
        CHAR AnsiScheme[sizeof(HighContrastSchemeA)];
        int Length;

        if (!HighContrast || HighContrast->cbSize != sizeof(HIGHCONTRASTA))
        {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }
        if (!QueryHighContrast(uiParam, fuWinIni, &Wide, Scheme))
            return FALSE;
        Length = WideCharToMultiByte(CP_ACP, 0, Scheme, -1, AnsiScheme, sizeof(AnsiScheme), NULL, NULL);
        if (!Length)
            return FALSE;

        RtlAcquireSRWLockExclusive(&HighContrastLock);
        if (strcmp(HighContrastSchemeA, AnsiScheme))
            RtlCopyMemory(HighContrastSchemeA, AnsiScheme, Length);
        RtlReleaseSRWLockExclusive(&HighContrastLock);

        HighContrast->dwFlags = Wide.dwFlags;
        HighContrast->lpszDefaultScheme = HighContrastSchemeA;
        return TRUE;
    }

    case SPI_GETDESKWALLPAPER:                  /*     115 */
    {
        WCHAR buffer[MAX_PATH];
        ret = (RealSystemParametersInfoW( SPI_GETDESKWALLPAPER, uiParam, buffer, fuWinIni ) &&
               WideCharToMultiByte(CP_ACP, 0, buffer, -1, pvParam, uiParam, NULL, NULL));
        break;
    }

    default:
        ret = RealSystemParametersInfoW( uiAction, uiParam, pvParam, fuWinIni );
        break;
    }
    return ret;
}


/***********************************************************************
 *		GetSystemMetrics (USER32.@)
 */
INT WINAPI RealGetSystemMetrics( INT index )
{
    return NtUserGetSystemMetrics( index );
}


/***********************************************************************
 *		GetSystemMetricsForDpi (USER32.@)
 */
INT WINAPI GetSystemMetricsForDpi( INT index, UINT dpi )
{
    return NtUserGetSystemMetricsForDpi( index, dpi );
}


/*************************************************************************
 *		GetSysColor (USER32.@)
 */
COLORREF WINAPI DECLSPEC_HOTPATCH GetSysColor( INT index )
{
    return NtUserGetSysColor( index );
}


/*************************************************************************
 *		SetSysColorsTemp (USER32.@)
 */
DWORD_PTR WINAPI SetSysColorsTemp( const COLORREF *pPens, const HBRUSH *pBrushes, DWORD_PTR n)
{
    FIXME( "no longer supported\n" );
    return FALSE;
}


/***********************************************************************
 *		GetSysColorBrush (USER32.@)
 */
HBRUSH WINAPI DECLSPEC_HOTPATCH GetSysColorBrush( INT index )
{
    return NtUserGetSysColorBrush( index );
}


/***********************************************************************
 *		SYSCOLOR_GetPen
 */
HPEN SYSCOLOR_GetPen( INT index )
{
    return NtUserGetSysColorPen( index );
}


/***********************************************************************
 *		SYSCOLOR_Get55AABrush
 */
HBRUSH SYSCOLOR_Get55AABrush(void)
{
    return NtUserGetSysColorBrush( COLOR_55AA_BRUSH );
}

/***********************************************************************
 *		ChangeDisplaySettingsA (USER32.@)
 */
LONG WINAPI ChangeDisplaySettingsA( LPDEVMODEA devmode, DWORD flags )
{
    if (devmode) devmode->dmDriverExtra = 0;

    return ChangeDisplaySettingsExA(NULL,devmode,NULL,flags,NULL);
}


/***********************************************************************
 *		ChangeDisplaySettingsW (USER32.@)
 */
LONG WINAPI ChangeDisplaySettingsW( LPDEVMODEW devmode, DWORD flags )
{
    if (devmode) devmode->dmDriverExtra = 0;

    return ChangeDisplaySettingsExW(NULL,devmode,NULL,flags,NULL);
}


/***********************************************************************
 *		ChangeDisplaySettingsExA (USER32.@)
 */
LONG WINAPI ChangeDisplaySettingsExA( LPCSTR devname, LPDEVMODEA devmode, HWND hwnd,
                                      DWORD flags, LPVOID lparam )
{
    LONG ret;
    UNICODE_STRING nameW;

    if (devname) RtlCreateUnicodeStringFromAsciiz(&nameW, devname);
    else nameW.Buffer = NULL;

    if (devmode)
    {
        DEVMODEW *devmodeW;

        devmodeW = GdiConvertToDevmodeW(devmode);
        if (devmodeW)
        {
            ret = ChangeDisplaySettingsExW(nameW.Buffer, devmodeW, hwnd, flags, lparam);
            HeapFree(GetProcessHeap(), 0, devmodeW);
        }
        else
            ret = DISP_CHANGE_SUCCESSFUL;
    }
    else
    {
        ret = ChangeDisplaySettingsExW(nameW.Buffer, NULL, hwnd, flags, lparam);
    }

    if (devname) RtlFreeUnicodeString(&nameW);
    return ret;
}


/***********************************************************************
 *		ChangeDisplaySettingsExW (USER32.@)
 */
LONG WINAPI ChangeDisplaySettingsExW( LPCWSTR devname, LPDEVMODEW devmode, HWND hwnd,
                                      DWORD flags, LPVOID lparam )
{
    UNICODE_STRING str;
    RtlInitUnicodeString( &str, devname );
    return NtUserChangeDisplaySettings( &str, devmode, hwnd, flags, lparam );
}


/* The fields of a mode that a structure of this size holds; the position and the orientation are always reported */
static DWORD get_devmode_fields( DWORD fields, WORD size, BOOL ansi )
{
#define FIELD_FITS(field) (size >= (ansi ? RTL_SIZEOF_THROUGH_FIELD(DEVMODEA, field) : RTL_SIZEOF_THROUGH_FIELD(DEVMODEW, field)))
    if (!FIELD_FITS(dmDisplayFixedOutput)) fields &= ~DM_DISPLAYFIXEDOUTPUT;
    if (!FIELD_FITS(dmBitsPerPel)) fields &= ~DM_BITSPERPEL;
    if (!FIELD_FITS(dmPelsWidth)) fields &= ~DM_PELSWIDTH;
    if (!FIELD_FITS(dmPelsHeight)) fields &= ~DM_PELSHEIGHT;
    if (!FIELD_FITS(dmDisplayFlags)) fields &= ~DM_DISPLAYFLAGS;
    if (!FIELD_FITS(dmDisplayFrequency)) fields &= ~DM_DISPLAYFREQUENCY;
#undef FIELD_FITS
    return fields;
}

static BOOL enum_display_settings( const WCHAR *device, DWORD mode, DEVMODEW *info, DWORD flags )
{
    UNICODE_STRING str;

    memset( info, 0, sizeof(*info) );
    info->dmSize = sizeof(*info);
    RtlInitUnicodeString( &str, device );
    return !NtUserEnumDisplaySettings( device ? &str : NULL, mode, info, flags );
}

static BOOL enum_display_settings_W( const WCHAR *device, DWORD mode, DEVMODEW *dev_mode, DWORD flags, WORD size )
{
    DEVMODEW info;

    if (!enum_display_settings( device, mode, &info, flags )) return FALSE;
    size = min( size, FIELD_OFFSET( DEVMODEW, dmICMMethod ));
    info.dmSize = size;
    info.dmFields = get_devmode_fields( info.dmFields, size, FALSE );
    /* A size that ends inside dmFields still gets all of it */
    if (size > FIELD_OFFSET( DEVMODEW, dmFields ) && size < RTL_SIZEOF_THROUGH_FIELD( DEVMODEW, dmFields ))
        size = RTL_SIZEOF_THROUGH_FIELD( DEVMODEW, dmFields );
    memcpy( dev_mode, &info, size );
    return TRUE;
}

static BOOL enum_display_settings_A( const char *device, DWORD mode, DEVMODEA *dev_mode, DWORD flags, WORD size )
{
    UNICODE_STRING name = { 0 };
    DEVMODEW info;
    DEVMODEA infoA;
    BOOL ret;

    if (device && !RtlCreateUnicodeStringFromAsciiz( &name, device )) return FALSE;
    ret = enum_display_settings( device ? name.Buffer : NULL, mode, &info, flags );
    RtlFreeUnicodeString( &name );
    if (!ret) return FALSE;

    size = min( size, FIELD_OFFSET( DEVMODEA, dmICMMethod ));
    memset( &infoA, 0, sizeof(infoA) );
    WideCharToMultiByte( CP_ACP, 0, info.dmDeviceName, -1, (LPSTR)infoA.dmDeviceName, CCHDEVICENAME, NULL, NULL );
    infoA.dmSpecVersion        = info.dmSpecVersion;
    infoA.dmDriverVersion      = info.dmDriverVersion;
    infoA.dmSize               = size;
    infoA.dmFields             = get_devmode_fields( info.dmFields, size, TRUE );
    infoA.dmPosition.x         = info.dmPosition.x;
    infoA.dmPosition.y         = info.dmPosition.y;
    infoA.dmDisplayOrientation = info.dmDisplayOrientation;
    infoA.dmDisplayFixedOutput = info.dmDisplayFixedOutput;
    infoA.dmBitsPerPel         = info.dmBitsPerPel;
    infoA.dmPelsWidth          = info.dmPelsWidth;
    infoA.dmPelsHeight         = info.dmPelsHeight;
    infoA.dmDisplayFlags       = info.dmDisplayFlags;
    infoA.dmDisplayFrequency   = info.dmDisplayFrequency;
    /* A size that ends inside dmFields still gets all of it */
    if (size > FIELD_OFFSET( DEVMODEA, dmFields ) && size < RTL_SIZEOF_THROUGH_FIELD( DEVMODEA, dmFields ))
        size = RTL_SIZEOF_THROUGH_FIELD( DEVMODEA, dmFields );
    memcpy( dev_mode, &infoA, size );
    return TRUE;
}


/***********************************************************************
 *		EnumDisplaySettingsW (USER32.@)
 *
 * The size of the structure is not looked at; the Ex functions keep to it.
 *
 * RETURNS
 *	TRUE if nth setting exists found (described in the LPDEVMODEW struct)
 *	FALSE if we do not have the nth setting
 */
BOOL WINAPI EnumDisplaySettingsW( LPCWSTR name, DWORD n, LPDEVMODEW devmode )
{
    return devmode && enum_display_settings_W( name, n, devmode, 0, sizeof(*devmode) );
}


/***********************************************************************
 *		EnumDisplaySettingsA (USER32.@)
 */
BOOL WINAPI EnumDisplaySettingsA(LPCSTR name,DWORD n,LPDEVMODEA devmode)
{
    return devmode && enum_display_settings_A( name, n, devmode, 0, sizeof(*devmode) );
}


/***********************************************************************
 *		EnumDisplaySettingsExA (USER32.@)
 */
BOOL WINAPI EnumDisplaySettingsExA(LPCSTR lpszDeviceName, DWORD iModeNum,
                                   LPDEVMODEA lpDevMode, DWORD dwFlags)
{
    return lpDevMode && enum_display_settings_A( lpszDeviceName, iModeNum, lpDevMode, dwFlags, lpDevMode->dmSize );
}


/***********************************************************************
 *             EnumDisplaySettingsExW (USER32.@)
 */
BOOL WINAPI EnumDisplaySettingsExW( const WCHAR *device, DWORD mode,
                                    DEVMODEW *dev_mode, DWORD flags )
{
    return dev_mode && enum_display_settings_W( device, mode, dev_mode, flags, dev_mode->dmSize );
}

static UINT get_ntuser_dpi_context( DPI_AWARENESS_CONTEXT context )
{
    switch ((UINT_PTR)context)
    {
    case (UINT_PTR)DPI_AWARENESS_CONTEXT_UNAWARE:              return NTUSER_DPI_UNAWARE;
    case (UINT_PTR)DPI_AWARENESS_CONTEXT_SYSTEM_AWARE:         return NTUSER_DPI_SYSTEM_AWARE;
    case (UINT_PTR)DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE:    return NTUSER_DPI_PER_MONITOR_AWARE;
    case (UINT_PTR)DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2: return NTUSER_DPI_PER_MONITOR_AWARE_V2;
    case (UINT_PTR)DPI_AWARENESS_CONTEXT_UNAWARE_GDISCALED:    return NTUSER_DPI_PER_UNAWARE_GDISCALED;
    }

    return (UINT_PTR)context;
}

/* keep in sync with win32u */
static BOOL is_valid_dpi_awareness_context( UINT context, UINT dpi )
{
    switch (NTUSER_DPI_CONTEXT_GET_AWARENESS( context ))
    {
    case DPI_AWARENESS_UNAWARE:
        if (NTUSER_DPI_CONTEXT_GET_FLAGS( context ) & ~NTUSER_DPI_CONTEXT_FLAG_VALID_MASK) return FALSE;
        if (NTUSER_DPI_CONTEXT_GET_VERSION( context ) != 1) return FALSE;
        if (NTUSER_DPI_CONTEXT_GET_DPI( context ) != USER_DEFAULT_SCREEN_DPI) return FALSE;
        return TRUE;

    case DPI_AWARENESS_SYSTEM_AWARE:
        if (NTUSER_DPI_CONTEXT_GET_FLAGS( context ) & ~NTUSER_DPI_CONTEXT_FLAG_VALID_MASK) return FALSE;
        if (NTUSER_DPI_CONTEXT_GET_FLAGS( context ) & NTUSER_DPI_CONTEXT_FLAG_GDISCALED) return FALSE;
        if (NTUSER_DPI_CONTEXT_GET_VERSION( context ) != 1) return FALSE;
        if (dpi && NTUSER_DPI_CONTEXT_GET_DPI( context ) % 24) return FALSE;
        if (dpi && (NTUSER_DPI_CONTEXT_GET_DPI( context ) < 96 || NTUSER_DPI_CONTEXT_GET_DPI( context ) > 480)) return FALSE;
        return TRUE;

    case DPI_AWARENESS_PER_MONITOR_AWARE:
        if (NTUSER_DPI_CONTEXT_GET_FLAGS( context ) & ~NTUSER_DPI_CONTEXT_FLAG_VALID_MASK) return FALSE;
        if (NTUSER_DPI_CONTEXT_GET_FLAGS( context ) & NTUSER_DPI_CONTEXT_FLAG_GDISCALED) return FALSE;
        if (NTUSER_DPI_CONTEXT_GET_VERSION( context ) != 1 && NTUSER_DPI_CONTEXT_GET_VERSION( context ) != 2) return FALSE;
        if (NTUSER_DPI_CONTEXT_GET_DPI( context )) return FALSE;
        return TRUE;
    }

    return FALSE;
}

/* keep in sync with win32u */
UINT set_thread_dpi_awareness_context( UINT context )
{
    struct ntuser_thread_info *info = NtUserGetThreadInfo();
    UINT prev;

    if (!is_valid_dpi_awareness_context( context, system_dpi ))
    {
        RtlSetLastWin32Error( ERROR_INVALID_PARAMETER );
        return 0;
    }

    if (!(prev = info->dpi_context)) prev = W32kClientProcessDpiContext() | NTUSER_DPI_CONTEXT_FLAG_PROCESS;
    if (NTUSER_DPI_CONTEXT_GET_FLAGS( context ) & NTUSER_DPI_CONTEXT_FLAG_PROCESS) info->dpi_context = 0;
    else info->dpi_context = context;

    return prev;
}

/**********************************************************************
 *              SetProcessDpiAwarenessContext   (USER32.@)
 */
BOOL WINAPI SetProcessDpiAwarenessContext( DPI_AWARENESS_CONTEXT context )
{
    UINT value = get_ntuser_dpi_context( context );
    BOOL ret = NtUserSetProcessDpiAwarenessContext( value, 0 );

    W32kClientProcessDpiChanged();
    return ret;
}

/**********************************************************************
 *              GetProcessDpiAwarenessInternal   (USER32.@)
 */
BOOL WINAPI GetProcessDpiAwarenessInternal( HANDLE process, DPI_AWARENESS *awareness )
{
    ULONG context = NtUserGetProcessDpiAwarenessContext( process );
    *awareness = NTUSER_DPI_CONTEXT_GET_AWARENESS( context );
    return TRUE;
}

/**********************************************************************
 *              SetProcessDpiAwarenessInternal   (USER32.@)
 */
BOOL WINAPI SetProcessDpiAwarenessInternal( DPI_AWARENESS awareness )
{
    static const DPI_AWARENESS_CONTEXT contexts[3] = { DPI_AWARENESS_CONTEXT_UNAWARE,
                                                       DPI_AWARENESS_CONTEXT_SYSTEM_AWARE,
                                                       DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE };

    if (awareness < DPI_AWARENESS_UNAWARE || awareness > DPI_AWARENESS_PER_MONITOR_AWARE)
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    return SetProcessDpiAwarenessContext( contexts[awareness] );
}

/***********************************************************************
 *              AreDpiAwarenessContextsEqual   (USER32.@)
 */
BOOL WINAPI AreDpiAwarenessContextsEqual( DPI_AWARENESS_CONTEXT ctx1, DPI_AWARENESS_CONTEXT ctx2 )
{
    UINT value1, value2;
    if (!(value1 = get_ntuser_dpi_context( ctx1 ))) return FALSE;
    if (!(value2 = get_ntuser_dpi_context( ctx2 ))) return FALSE;
    return (value1 & ~NTUSER_DPI_CONTEXT_FLAG_PROCESS) == (value2 & ~NTUSER_DPI_CONTEXT_FLAG_PROCESS);
}

/***********************************************************************
 *              GetAwarenessFromDpiAwarenessContext   (USER32.@)
 *              copied into win32u, make sure to keep that in sync
 */
DPI_AWARENESS WINAPI GetAwarenessFromDpiAwarenessContext( DPI_AWARENESS_CONTEXT context )
{
    UINT value = get_ntuser_dpi_context( context );
    if (!is_valid_dpi_awareness_context( value, system_dpi )) return DPI_AWARENESS_INVALID;
    return NTUSER_DPI_CONTEXT_GET_AWARENESS( value );
}

/***********************************************************************
 *              GetDpiFromDpiAwarenessContext   (USER32.@)
 */
UINT WINAPI GetDpiFromDpiAwarenessContext( DPI_AWARENESS_CONTEXT handle )
{
    UINT context = get_ntuser_dpi_context( handle );
    return NTUSER_DPI_CONTEXT_GET_DPI( context );
}

/***********************************************************************
 *              IsValidDpiAwarenessContext   (USER32.@)
 */
BOOL WINAPI IsValidDpiAwarenessContext( DPI_AWARENESS_CONTEXT context )
{
    UINT value = get_ntuser_dpi_context( context );
    return is_valid_dpi_awareness_context( value, system_dpi );
}

/***********************************************************************
 *              TransformPoint   (USER32.2557)
 */
BOOL WINAPI TransformPoint( POINT *point, DPI_AWARENESS_CONTEXT to, DPI_AWARENESS_CONTEXT from )
{
    UINT to_dpi, from_dpi;

    if (!IsValidDpiAwarenessContext( from ) || !IsValidDpiAwarenessContext( to ))
    {
        SetLastError( ERROR_INVALID_PARAMETER );
        return FALSE;
    }
    to_dpi = GetAwarenessFromDpiAwarenessContext( to ) == DPI_AWARENESS_UNAWARE ? USER_DEFAULT_SCREEN_DPI : system_dpi;
    from_dpi = GetAwarenessFromDpiAwarenessContext( from ) == DPI_AWARENESS_UNAWARE ? USER_DEFAULT_SCREEN_DPI : system_dpi;
    if (point && to_dpi != from_dpi)
    {
        point->x = MulDiv( point->x, to_dpi, from_dpi );
        point->y = MulDiv( point->y, to_dpi, from_dpi );
    }
    return TRUE;
}

/***********************************************************************
 *              SetProcessDPIAware   (USER32.@)
 */
BOOL WINAPI SetProcessDPIAware(void)
{
    TRACE("\n");
    NtUserSetProcessDpiAwarenessContext( NTUSER_DPI_SYSTEM_AWARE, 0 );
    W32kClientProcessDpiChanged();
    return TRUE;
}

/***********************************************************************
 *              IsProcessDPIAware   (USER32.@)
 */
BOOL WINAPI IsProcessDPIAware(void)
{
    return GetAwarenessFromDpiAwarenessContext( GetThreadDpiAwarenessContext() ) != DPI_AWARENESS_UNAWARE;
}

/***********************************************************************
 *              GetDpiForSystem   (USER32.@)
 */
UINT WINAPI GetDpiForSystem(void)
{
    if (!IsProcessDPIAware()) return USER_DEFAULT_SCREEN_DPI;
    return system_dpi;
}

/**********************************************************************
 *              GetThreadDpiAwarenessContext   (USER32.@)
 */
DPI_AWARENESS_CONTEXT WINAPI GetThreadDpiAwarenessContext(void)
{
    struct ntuser_thread_info *info = NtUserGetThreadInfo();

    if (info->dpi_context) return ULongToHandle( info->dpi_context );
    return ULongToHandle( W32kClientProcessDpiContext() );
}

/**********************************************************************
 *              SetThreadDpiAwarenessContext   (USER32.@)
 */
DPI_AWARENESS_CONTEXT WINAPI SetThreadDpiAwarenessContext( DPI_AWARENESS_CONTEXT context )
{
    return ULongToHandle( set_thread_dpi_awareness_context( get_ntuser_dpi_context( context ) ) );
}

/**********************************************************************
 *              GetThreadDpiHostingBehavior   (USER32.@)
 */
DPI_HOSTING_BEHAVIOR WINAPI GetThreadDpiHostingBehavior( void )
{
    return (DPI_HOSTING_BEHAVIOR)NtUserGetThreadInfo()->dpi_hosting;
}

/**********************************************************************
 *              SetThreadDpiHostingBehavior   (USER32.@)
 */
DPI_HOSTING_BEHAVIOR WINAPI SetThreadDpiHostingBehavior( DPI_HOSTING_BEHAVIOR value )
{
    struct ntuser_thread_info *info = NtUserGetThreadInfo();
    DPI_HOSTING_BEHAVIOR prev = (DPI_HOSTING_BEHAVIOR)info->dpi_hosting;

    if (value != DPI_HOSTING_BEHAVIOR_DEFAULT && value != DPI_HOSTING_BEHAVIOR_MIXED)
    {
        RtlSetLastWin32Error( ERROR_INVALID_PARAMETER );
        return DPI_HOSTING_BEHAVIOR_INVALID;
    }
    info->dpi_hosting = (WORD)value;
    return prev;
}

/***********************************************************************
 *		MonitorFromRect (USER32.@)
 */
HMONITOR WINAPI MonitorFromRect( const RECT *rect, DWORD flags )
{
    return NtUserMonitorFromRect( rect, flags );
}

/***********************************************************************
 *		MonitorFromPoint (USER32.@)
 */
HMONITOR WINAPI MonitorFromPoint( POINT pt, DWORD flags )
{
    RECT rect;

    SetRect( &rect, pt.x, pt.y, pt.x + 1, pt.y + 1 );
    return MonitorFromRect( &rect, flags );
}

/***********************************************************************
 *		MonitorFromWindow (USER32.@)
 */
HMONITOR WINAPI MonitorFromWindow( HWND hwnd, DWORD flags )
{
    return NtUserMonitorFromWindow( hwnd, flags );
}

/***********************************************************************
 *		GetMonitorInfoA (USER32.@)
 */
BOOL WINAPI GetMonitorInfoA( HMONITOR monitor, LPMONITORINFO info )
{
    MONITORINFOEXW miW;
    BOOL ret;

    if (info->cbSize == sizeof(MONITORINFO)) return GetMonitorInfoW( monitor, info );
    if (info->cbSize != sizeof(MONITORINFOEXA)) return FALSE;

    miW.cbSize = sizeof(miW);
    ret = GetMonitorInfoW( monitor, (MONITORINFO *)&miW );
    if (ret)
    {
        MONITORINFOEXA *miA = (MONITORINFOEXA *)info;
        miA->rcMonitor = miW.rcMonitor;
        miA->rcWork = miW.rcWork;
        miA->dwFlags = miW.dwFlags;
        WideCharToMultiByte(CP_ACP, 0, miW.szDevice, -1, miA->szDevice, sizeof(miA->szDevice), NULL, NULL);
    }
    return ret;
}

/***********************************************************************
 *		GetMonitorInfoW (USER32.@)
 */
BOOL WINAPI GetMonitorInfoW( HMONITOR monitor, LPMONITORINFO info )
{
    return NtUserGetMonitorInfo( monitor, info );
}

#if defined(__i386__) && defined(_MSC_VER) && !defined(__clang__)
static __declspec(naked) BOOL enum_mon_callback_wrapper( void *proc, HMONITOR monitor, HDC hdc, RECT *rect, LPARAM lparam )
{
    __asm
    {
        push ebp
        mov ebp, esp
        sub esp, 8
        push [ebp+24]
        mov ecx, [ebp+20]
        push ecx
        push [ebp+16]
        push [ebp+12]
        mov eax, [ebp+8]
        call eax
        leave
        ret
    }
}
#elif defined(__i386__)
/* Some apps pass a non-stdcall callback to EnumDisplayMonitors,
 * so we need a small assembly wrapper to call it.
 */
extern BOOL enum_mon_callback_wrapper( void *proc, HMONITOR monitor, HDC hdc, RECT *rect, LPARAM lparam );
__ASM_GLOBAL_FUNC( enum_mon_callback_wrapper,
    "pushl %ebp\n\t"
    __ASM_CFI(".cfi_adjust_cfa_offset 4\n\t")
    __ASM_CFI(".cfi_rel_offset %ebp,0\n\t")
    "movl %esp,%ebp\n\t"
    __ASM_CFI(".cfi_def_cfa_register %ebp\n\t")
    "subl $8,%esp\n\t"
    "pushl 24(%ebp)\n\t"        /* lparam */
    /* MJ's Help Diagnostic expects that %ecx contains the address to the rect. */
    "movl 20(%ebp),%ecx\n\t"    /* rect */
    "pushl %ecx\n\t"
    "pushl 16(%ebp)\n\t"        /* hdc */
    "pushl 12(%ebp)\n\t"        /* monitor */
    "movl 8(%ebp),%eax\n"       /* proc */
    "call *%eax\n\t"
    "leave\n\t"
    __ASM_CFI(".cfi_def_cfa %esp,4\n\t")
    __ASM_CFI(".cfi_same_value %ebp\n\t")
    "ret" )
#endif /* __i386__ */

NTSTATUS WINAPI User32CallEnumDisplayMonitor( void *args, ULONG size )
{
    struct enum_display_monitor_params *params = args;
    BOOL ret;
#ifdef __i386__
    ret = enum_mon_callback_wrapper( params->proc, params->monitor, params->hdc,
                                     &params->rect, params->lparam );
#else
    ret = params->proc( params->monitor, params->hdc, &params->rect, params->lparam );
#endif
    return NtCallbackReturn( &ret, sizeof(ret), STATUS_SUCCESS );
}

/***********************************************************************
 *		EnumDisplayDevicesA (USER32.@)
 */
BOOL WINAPI EnumDisplayDevicesA( LPCSTR device, DWORD index, DISPLAY_DEVICEA *info, DWORD flags )
{
    UNICODE_STRING deviceW;
    DISPLAY_DEVICEW ddW;
    BOOL ret;

    if (device)
        RtlCreateUnicodeStringFromAsciiz( &deviceW, device );
    else
        deviceW.Buffer = NULL;

    ddW.cb = sizeof(ddW);
    ret = EnumDisplayDevicesW( deviceW.Buffer, index, &ddW, flags );
    RtlFreeUnicodeString( &deviceW );

    if (!ret)
        return ret;

    WideCharToMultiByte( CP_ACP, 0, ddW.DeviceName, -1, info->DeviceName, sizeof(info->DeviceName), NULL, NULL );
    WideCharToMultiByte( CP_ACP, 0, ddW.DeviceString, -1, info->DeviceString, sizeof(info->DeviceString), NULL, NULL );
    info->StateFlags = ddW.StateFlags;

    if (info->cb >= offsetof(DISPLAY_DEVICEA, DeviceID) + sizeof(info->DeviceID))
        WideCharToMultiByte( CP_ACP, 0, ddW.DeviceID, -1, info->DeviceID, sizeof(info->DeviceID), NULL, NULL );
    if (info->cb >= offsetof(DISPLAY_DEVICEA, DeviceKey) + sizeof(info->DeviceKey))
        WideCharToMultiByte( CP_ACP, 0, ddW.DeviceKey, -1, info->DeviceKey, sizeof(info->DeviceKey), NULL, NULL );

    return TRUE;
}

/***********************************************************************
 *		EnumDisplayDevicesW (USER32.@)
 */
BOOL WINAPI EnumDisplayDevicesW( LPCWSTR device, DWORD index, DISPLAY_DEVICEW *info, DWORD flags )
{
    UNICODE_STRING str;
    RtlInitUnicodeString( &str, device );
    return NT_SUCCESS(NtUserEnumDisplayDevices( &str, index, info, flags ));
}

/* physical<->logical mapping functions from win8 that are nops in later versions */

/***********************************************************************
 *              GetPhysicalCursorPos   (USER32.@)
 */
BOOL WINAPI GetPhysicalCursorPos( POINT *point )
{
    return GetCursorPos( point );
}

/***********************************************************************
 *              SetPhysicalCursorPos   (USER32.@)
 */
BOOL WINAPI SetPhysicalCursorPos( INT x, INT y )
{
    return NtUserSetCursorPos( x, y );
}

HWND WINAPI NtUserWindowFromPhysicalPoint( LONG x, LONG y );

/***********************************************************************
 *		WindowFromPhysicalPoint (USER32.@)
 */
HWND WINAPI WindowFromPhysicalPoint( POINT pt )
{
    return NtUserWindowFromPhysicalPoint( pt.x, pt.y );
}

/***********************************************************************
 *              DisplayConfigGetDeviceInfo (USER32.@)
 */
LONG WINAPI DisplayConfigGetDeviceInfo(DISPLAYCONFIG_DEVICE_INFO_HEADER *packet)
{
    return RtlNtStatusToDosError(NtUserDisplayConfigGetDeviceInfo(packet));
}

NTSTATUS WINAPI NtUserDisplayConfigSetDeviceInfo( DISPLAYCONFIG_DEVICE_INFO_HEADER *packet );

/***********************************************************************
 *              DisplayConfigSetDeviceInfo (USER32.@)
 */
LONG WINAPI DisplayConfigSetDeviceInfo( DISPLAYCONFIG_DEVICE_INFO_HEADER *packet )
{
    return RtlNtStatusToDosError( NtUserDisplayConfigSetDeviceInfo( packet ) );
}


/***********************************************************************
 *      AdjustWindowRect (USER32.@)
 */
BOOL WINAPI DECLSPEC_HOTPATCH AdjustWindowRect( RECT *rect, DWORD style, BOOL menu )
{
    TRACE( "(%s) %08lx %d\n", wine_dbgstr_rect( rect ), style, menu );
    return NtUserAdjustWindowRect( rect, style, menu, 0, GetDpiForSystem() );
}


/***********************************************************************
 *      AdjustWindowRectEx (USER32.@)
 */
BOOL WINAPI RealAdjustWindowRectEx( RECT *rect, DWORD style, BOOL menu, DWORD ex_style )
{
    TRACE( "(%s) %08lx %d %08lx\n", wine_dbgstr_rect( rect ), style, menu, ex_style );
    return NtUserAdjustWindowRect( rect, style, menu, ex_style, GetDpiForSystem() );
}


/***********************************************************************
 *      AdjustWindowRectExForDpi (USER32.@)
 */
BOOL WINAPI DECLSPEC_HOTPATCH AdjustWindowRectExForDpi( RECT *rect, DWORD style, BOOL menu, DWORD ex_style, UINT dpi )
{
    TRACE( "(%s) %08lx %d %08lx %u\n", wine_dbgstr_rect( rect ), style, menu, ex_style, dpi );
    return NtUserAdjustWindowRect( rect, style, menu, ex_style, dpi );
}
