/*
 * PROJECT:     LiberNT color management
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Color profiles of displays named by adapter and source
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "wingdi.h"
#include "winuser.h"
#include "icm.h"

#include "mscms_priv.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(mscms);

static HRESULT get_display_device_key( LUID adapter, UINT32 source, WCHAR key[128] )
{
    DISPLAYCONFIG_SOURCE_DEVICE_NAME name = {{0}};
    DISPLAY_DEVICEW device = { sizeof(device) };

    name.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    name.header.size = sizeof(name);
    name.header.adapterId = adapter;
    name.header.id = source;
    if (DisplayConfigGetDeviceInfo( &name.header ) != ERROR_SUCCESS)
        return E_INVALIDARG;
    if (!EnumDisplayDevicesW( name.viewGdiDeviceName, 0, &device, 0 ))
        return HRESULT_FROM_WIN32( ERROR_FILE_NOT_FOUND );
    lstrcpynW( key, device.DeviceKey, 128 );
    return S_OK;
}

static HRESULT last_error_result(void)
{
    DWORD error = GetLastError();

    return error == ERROR_SUCCESS || error == ERROR_PROFILE_NOT_ASSOCIATED_WITH_DEVICE ?
           HRESULT_FROM_WIN32( ERROR_FILE_NOT_FOUND ) : HRESULT_FROM_WIN32( error );
}

/******************************************************************************
 * ColorProfileGetDisplayDefault               [MSCMS.234]
 */
HRESULT WINAPI ColorProfileGetDisplayDefault( WCS_PROFILE_MANAGEMENT_SCOPE scope, LUID adapter, UINT32 source,
                                              COLORPROFILETYPE type, COLORPROFILESUBTYPE subtype, LPWSTR *name )
{
    WCHAR key[128], *buffer;
    DWORD size = 0;
    HRESULT hr;

    TRACE( "%d, %08lx:%08lx, %u, %d, %d, %p\n", scope, adapter.HighPart, adapter.LowPart, source, type, subtype, name );

    if (type < CPT_ICC || type > CPT_GMMP)
        return E_INVALIDARG;
    if (scope != WCS_PROFILE_MANAGEMENT_SCOPE_CURRENT_USER)
        scope = WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE;
    if (FAILED(hr = get_display_device_key( adapter, source, key )))
        return hr;
    if (!WcsGetDefaultColorProfileSize( scope, key, type, subtype, 0, &size ) || !size)
        return last_error_result();
    if (!name)
        return E_INVALIDARG;
    if (!(buffer = LocalAlloc( LMEM_FIXED, size )))
        return E_OUTOFMEMORY;
    if (!WcsGetDefaultColorProfile( scope, key, type, subtype, 0, size, buffer ))
    {
        hr = last_error_result();
        LocalFree( buffer );
        return hr;
    }
    *name = buffer;
    return S_OK;
}

/******************************************************************************
 * ColorProfileGetDisplayUserScope             [MSCMS.235]
 */
HRESULT WINAPI ColorProfileGetDisplayUserScope( LUID adapter, UINT32 source, WCS_PROFILE_MANAGEMENT_SCOPE *scope )
{
    WCHAR key[128];
    BOOL per_user = FALSE;
    HRESULT hr;

    TRACE( "%08lx:%08lx, %u, %p\n", adapter.HighPart, adapter.LowPart, source, scope );

    if (FAILED(hr = get_display_device_key( adapter, source, key )))
        return hr;
    WcsGetUsePerUserProfiles( key, CLASS_MONITOR, &per_user );
    *scope = per_user ? WCS_PROFILE_MANAGEMENT_SCOPE_CURRENT_USER : WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE;
    return S_OK;
}
