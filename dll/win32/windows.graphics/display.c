/*
 * PROJECT:     LiberNT Windows.Graphics
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     DisplayInformation and AdvancedColorInfo objects for a window or a monitor
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "private.h"

WINE_DEFAULT_DEBUG_CHANNEL(display);

#define DISPLAY_DEFAULT_DPI 96

struct display_info
{
    IDisplayInformation IDisplayInformation_iface;
    IDisplayInformation2 IDisplayInformation2_iface;
    IDisplayInformation3 IDisplayInformation3_iface;
    IDisplayInformation4 IDisplayInformation4_iface;
    IDisplayInformation5 IDisplayInformation5_iface;
    IAgileObject IAgileObject_iface;
    HWND window;
    HMONITOR monitor;
    LONG ref;
};

struct advanced_color_info
{
    IAdvancedColorInfo IAdvancedColorInfo_iface;
    IAgileObject IAgileObject_iface;
    LONG ref;
};

static HRESULT event_registration_unsupported( void )
{
    /* TODO: DisplayInformation events (orientation, DPI, color profile, advanced color, stereo) are never raised */
    return E_NOTIMPL;
}

static HRESULT create_iids( const IID *const *list, ULONG count, ULONG *iid_count, IID **iids )
{
    ULONG i;

    if (!iid_count || !iids) return E_POINTER;
    *iid_count = 0;
    *iids = CoTaskMemAlloc( count * sizeof(**iids) );
    if (!*iids) return E_OUTOFMEMORY;
    for (i = 0; i < count; i++) (*iids)[i] = *list[i];
    *iid_count = count;
    return S_OK;
}

static HRESULT create_class_name( const WCHAR *name, HSTRING *class_name )
{
    if (!class_name) return E_POINTER;
    return WindowsCreateString( name, (UINT32)wcslen( name ), class_name );
}

static inline struct advanced_color_info *impl_from_IAdvancedColorInfo( IAdvancedColorInfo *iface )
{
    return CONTAINING_RECORD( iface, struct advanced_color_info, IAdvancedColorInfo_iface );
}

static HRESULT WINAPI color_info_QueryInterface( IAdvancedColorInfo *iface, REFIID iid, void **out )
{
    struct advanced_color_info *impl = impl_from_IAdvancedColorInfo( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (!out) return E_POINTER;
    if (IsEqualGUID( iid, &IID_IUnknown )
        || IsEqualGUID( iid, &IID_IInspectable )
        || IsEqualGUID( iid, &IID_IAdvancedColorInfo ))
        *out = &impl->IAdvancedColorInfo_iface;
    else if (IsEqualGUID( iid, &IID_IAgileObject ))
        *out = &impl->IAgileObject_iface;
    else
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    IUnknown_AddRef( (IUnknown *)*out );
    return S_OK;
}

static ULONG WINAPI color_info_AddRef( IAdvancedColorInfo *iface )
{
    struct advanced_color_info *impl = impl_from_IAdvancedColorInfo( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );

    assert( ref > 1 );
    return ref;
}

static ULONG WINAPI color_info_Release( IAdvancedColorInfo *iface )
{
    struct advanced_color_info *impl = impl_from_IAdvancedColorInfo( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    assert( ref != (ULONG)-1 );
    if (!ref) free( impl );
    return ref;
}

static HRESULT WINAPI color_info_GetIids( IAdvancedColorInfo *iface, ULONG *iid_count, IID **iids )
{
    static const IID *const list[] = { &IID_IAdvancedColorInfo };

    return create_iids( list, ARRAY_SIZE(list), iid_count, iids );
}

static HRESULT WINAPI color_info_GetRuntimeClassName( IAdvancedColorInfo *iface, HSTRING *class_name )
{
    return create_class_name( RuntimeClass_Windows_Graphics_Display_AdvancedColorInfo, class_name );
}

static HRESULT WINAPI color_info_GetTrustLevel( IAdvancedColorInfo *iface, TrustLevel *trust_level )
{
    if (!trust_level) return E_POINTER;
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI color_info_get_CurrentAdvancedColorKind( IAdvancedColorInfo *iface, AdvancedColorKind *value )
{
    if (!value) return E_POINTER;
    /* FIXME: wide color gamut and high dynamic range outputs are not detected; every display reports SDR */
    *value = AdvancedColorKind_StandardDynamicRange;
    return S_OK;
}

static HRESULT color_info_get_point( Point *value )
{
    if (!value) return E_POINTER;
    /* FIXME: the EDID chromaticity of the display is not read; the primaries and white point are reported as 0 */
    value->X = 0.0f;
    value->Y = 0.0f;
    return S_OK;
}

static HRESULT WINAPI color_info_get_RedPrimary( IAdvancedColorInfo *iface, Point *value )
{
    return color_info_get_point( value );
}

static HRESULT WINAPI color_info_get_GreenPrimary( IAdvancedColorInfo *iface, Point *value )
{
    return color_info_get_point( value );
}

static HRESULT WINAPI color_info_get_BluePrimary( IAdvancedColorInfo *iface, Point *value )
{
    return color_info_get_point( value );
}

static HRESULT WINAPI color_info_get_WhitePoint( IAdvancedColorInfo *iface, Point *value )
{
    return color_info_get_point( value );
}

static HRESULT color_info_get_luminance( FLOAT *value )
{
    if (!value) return E_POINTER;
    /* FIXME: the EDID luminance data of the display is not read; the luminance is reported as 0 */
    *value = 0.0f;
    return S_OK;
}

static HRESULT WINAPI color_info_get_MaxLuminanceInNits( IAdvancedColorInfo *iface, FLOAT *value )
{
    return color_info_get_luminance( value );
}

static HRESULT WINAPI color_info_get_MinLuminanceInNits( IAdvancedColorInfo *iface, FLOAT *value )
{
    return color_info_get_luminance( value );
}

static HRESULT WINAPI color_info_get_MaxAverageFullFrameLuminanceInNits( IAdvancedColorInfo *iface, FLOAT *value )
{
    return color_info_get_luminance( value );
}

static HRESULT WINAPI color_info_get_SdrWhiteLevelInNits( IAdvancedColorInfo *iface, FLOAT *value )
{
    if (!value) return E_POINTER;
    *value = 80.0f;
    return S_OK;
}

static HRESULT WINAPI color_info_IsHdrMetadataFormatCurrentlySupported( IAdvancedColorInfo *iface,
        HdrMetadataFormat format, boolean *result )
{
    if (!result) return E_POINTER;
    *result = FALSE;
    return S_OK;
}

static HRESULT WINAPI color_info_IsAdvancedColorKindAvailable( IAdvancedColorInfo *iface, AdvancedColorKind kind,
        boolean *result )
{
    if (!result) return E_POINTER;
    *result = kind == AdvancedColorKind_StandardDynamicRange;
    return S_OK;
}

static const struct IAdvancedColorInfoVtbl color_info_vtbl =
{
    color_info_QueryInterface,
    color_info_AddRef,
    color_info_Release,
    /* IInspectable methods */
    color_info_GetIids,
    color_info_GetRuntimeClassName,
    color_info_GetTrustLevel,
    /* IAdvancedColorInfo methods */
    color_info_get_CurrentAdvancedColorKind,
    color_info_get_RedPrimary,
    color_info_get_GreenPrimary,
    color_info_get_BluePrimary,
    color_info_get_WhitePoint,
    color_info_get_MaxLuminanceInNits,
    color_info_get_MinLuminanceInNits,
    color_info_get_MaxAverageFullFrameLuminanceInNits,
    color_info_get_SdrWhiteLevelInNits,
    color_info_IsHdrMetadataFormatCurrentlySupported,
    color_info_IsAdvancedColorKindAvailable,
};

static inline struct advanced_color_info *color_info_from_IAgileObject( IAgileObject *iface )
{
    return CONTAINING_RECORD( iface, struct advanced_color_info, IAgileObject_iface );
}

static HRESULT WINAPI color_info_agile_QueryInterface( IAgileObject *iface, REFIID iid, void **out )
{
    return color_info_QueryInterface( &color_info_from_IAgileObject( iface )->IAdvancedColorInfo_iface, iid, out );
}

static ULONG WINAPI color_info_agile_AddRef( IAgileObject *iface )
{
    return color_info_AddRef( &color_info_from_IAgileObject( iface )->IAdvancedColorInfo_iface );
}

static ULONG WINAPI color_info_agile_Release( IAgileObject *iface )
{
    return color_info_Release( &color_info_from_IAgileObject( iface )->IAdvancedColorInfo_iface );
}

static const struct IAgileObjectVtbl color_info_agile_vtbl =
{
    color_info_agile_QueryInterface,
    color_info_agile_AddRef,
    color_info_agile_Release,
};

static HRESULT create_advanced_color_info( IAdvancedColorInfo **out )
{
    struct advanced_color_info *impl;

    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IAdvancedColorInfo_iface.lpVtbl = &color_info_vtbl;
    impl->IAgileObject_iface.lpVtbl = &color_info_agile_vtbl;
    impl->ref = 1;
    *out = &impl->IAdvancedColorInfo_iface;
    return S_OK;
}

static inline struct display_info *impl_from_IDisplayInformation( IDisplayInformation *iface )
{
    return CONTAINING_RECORD( iface, struct display_info, IDisplayInformation_iface );
}

static HMONITOR display_info_monitor( struct display_info *impl )
{
    if (impl->window && IsWindow( impl->window ))
        return MonitorFromWindow( impl->window, MONITOR_DEFAULTTONEAREST );
    return impl->monitor;
}

static HRESULT display_info_mode( struct display_info *impl, DEVMODEW *mode )
{
    MONITORINFOEXW info;

    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW( display_info_monitor( impl ), (MONITORINFO *)&info ))
        return HRESULT_FROM_WIN32( ERROR_INVALID_MONITOR_HANDLE );
    ZeroMemory( mode, sizeof(*mode) );
    mode->dmSize = sizeof(*mode);
    if (!EnumDisplaySettingsW( info.szDevice, ENUM_CURRENT_SETTINGS, mode )) return E_FAIL;
    return S_OK;
}

static HRESULT display_info_dpi( struct display_info *impl, MONITOR_DPI_TYPE type, UINT *dpi_x, UINT *dpi_y )
{
    return GetDpiForMonitor( display_info_monitor( impl ), type, dpi_x, dpi_y );
}

static DisplayOrientations display_info_native_orientation( const DEVMODEW *mode )
{
    BOOL rotated = mode->dmDisplayOrientation == DMDO_90 || mode->dmDisplayOrientation == DMDO_270;
    DWORD width = rotated ? mode->dmPelsHeight : mode->dmPelsWidth;
    DWORD height = rotated ? mode->dmPelsWidth : mode->dmPelsHeight;

    return width >= height ? DisplayOrientations_Landscape : DisplayOrientations_Portrait;
}

static HRESULT WINAPI display_info_QueryInterface( IDisplayInformation *iface, REFIID iid, void **out )
{
    struct display_info *impl = impl_from_IDisplayInformation( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (!out) return E_POINTER;
    if (IsEqualGUID( iid, &IID_IUnknown )
        || IsEqualGUID( iid, &IID_IInspectable )
        || IsEqualGUID( iid, &IID_IDisplayInformation ))
        *out = &impl->IDisplayInformation_iface;
    else if (IsEqualGUID( iid, &IID_IDisplayInformation2 ))
        *out = &impl->IDisplayInformation2_iface;
    else if (IsEqualGUID( iid, &IID_IDisplayInformation3 ))
        *out = &impl->IDisplayInformation3_iface;
    else if (IsEqualGUID( iid, &IID_IDisplayInformation4 ))
        *out = &impl->IDisplayInformation4_iface;
    else if (IsEqualGUID( iid, &IID_IDisplayInformation5 ))
        *out = &impl->IDisplayInformation5_iface;
    else if (IsEqualGUID( iid, &IID_IAgileObject ))
        *out = &impl->IAgileObject_iface;
    else
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    IUnknown_AddRef( (IUnknown *)*out );
    return S_OK;
}

static ULONG WINAPI display_info_AddRef( IDisplayInformation *iface )
{
    struct display_info *impl = impl_from_IDisplayInformation( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );

    assert( ref > 1 );
    return ref;
}

static ULONG WINAPI display_info_Release( IDisplayInformation *iface )
{
    struct display_info *impl = impl_from_IDisplayInformation( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    assert( ref != (ULONG)-1 );
    if (!ref) free( impl );
    return ref;
}

static HRESULT WINAPI display_info_GetIids( IDisplayInformation *iface, ULONG *iid_count, IID **iids )
{
    static const IID *const list[] =
    {
        &IID_IDisplayInformation,
        &IID_IDisplayInformation2,
        &IID_IDisplayInformation3,
        &IID_IDisplayInformation4,
        &IID_IDisplayInformation5,
    };

    return create_iids( list, ARRAY_SIZE(list), iid_count, iids );
}

static HRESULT WINAPI display_info_GetRuntimeClassName( IDisplayInformation *iface, HSTRING *class_name )
{
    return create_class_name( RuntimeClass_Windows_Graphics_Display_DisplayInformation, class_name );
}

static HRESULT WINAPI display_info_GetTrustLevel( IDisplayInformation *iface, TrustLevel *trust_level )
{
    if (!trust_level) return E_POINTER;
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI display_info_get_CurrentOrientation( IDisplayInformation *iface, DisplayOrientations *value )
{
    struct display_info *impl = impl_from_IDisplayInformation( iface );
    DisplayOrientations native;
    DEVMODEW mode;
    HRESULT hr;

    if (!value) return E_POINTER;
    if (FAILED(hr = display_info_mode( impl, &mode ))) return hr;
    native = display_info_native_orientation( &mode );
    /* FIXME: the rotated mappings follow the DEVMODE clockwise rotation and are not checked against Windows 11 */
    switch (mode.dmDisplayOrientation)
    {
    case DMDO_90:
        *value = native == DisplayOrientations_Landscape ? DisplayOrientations_Portrait
                                                         : DisplayOrientations_LandscapeFlipped;
        break;
    case DMDO_180:
        *value = native == DisplayOrientations_Landscape ? DisplayOrientations_LandscapeFlipped
                                                         : DisplayOrientations_PortraitFlipped;
        break;
    case DMDO_270:
        *value = native == DisplayOrientations_Landscape ? DisplayOrientations_PortraitFlipped
                                                         : DisplayOrientations_Landscape;
        break;
    default:
        *value = native;
        break;
    }
    return S_OK;
}

static HRESULT WINAPI display_info_get_NativeOrientation( IDisplayInformation *iface, DisplayOrientations *value )
{
    struct display_info *impl = impl_from_IDisplayInformation( iface );
    DEVMODEW mode;
    HRESULT hr;

    if (!value) return E_POINTER;
    if (FAILED(hr = display_info_mode( impl, &mode ))) return hr;
    *value = display_info_native_orientation( &mode );
    return S_OK;
}

static HRESULT WINAPI display_info_add_OrientationChanged( IDisplayInformation *iface,
        ITypedEventHandler_DisplayInformation_IInspectable *handler, EventRegistrationToken *token )
{
    return event_registration_unsupported();
}

static HRESULT WINAPI display_info_remove_OrientationChanged( IDisplayInformation *iface, EventRegistrationToken token )
{
    return event_registration_unsupported();
}

static HRESULT WINAPI display_info_get_ResolutionScale( IDisplayInformation *iface, ResolutionScale *value )
{
    struct display_info *impl = impl_from_IDisplayInformation( iface );
    DEVICE_SCALE_FACTOR scale;
    HRESULT hr;

    if (!value) return E_POINTER;
    if (FAILED(hr = GetScaleFactorForMonitor( display_info_monitor( impl ), &scale ))) return hr;
    *value = (ResolutionScale)scale;
    return S_OK;
}

static HRESULT WINAPI display_info_get_LogicalDpi( IDisplayInformation *iface, FLOAT *value )
{
    struct display_info *impl = impl_from_IDisplayInformation( iface );
    UINT dpi_x, dpi_y;
    HRESULT hr;

    if (!value) return E_POINTER;
    if (FAILED(hr = display_info_dpi( impl, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y ))) return hr;
    *value = (FLOAT)dpi_x;
    return S_OK;
}

static HRESULT WINAPI display_info_get_RawDpiX( IDisplayInformation *iface, FLOAT *value )
{
    struct display_info *impl = impl_from_IDisplayInformation( iface );
    UINT dpi_x, dpi_y;

    if (!value) return E_POINTER;
    *value = SUCCEEDED(display_info_dpi( impl, MDT_RAW_DPI, &dpi_x, &dpi_y )) ? (FLOAT)dpi_x : 0.0f;
    return S_OK;
}

static HRESULT WINAPI display_info_get_RawDpiY( IDisplayInformation *iface, FLOAT *value )
{
    struct display_info *impl = impl_from_IDisplayInformation( iface );
    UINT dpi_x, dpi_y;

    if (!value) return E_POINTER;
    *value = SUCCEEDED(display_info_dpi( impl, MDT_RAW_DPI, &dpi_x, &dpi_y )) ? (FLOAT)dpi_y : 0.0f;
    return S_OK;
}

static HRESULT WINAPI display_info_add_DpiChanged( IDisplayInformation *iface,
        ITypedEventHandler_DisplayInformation_IInspectable *handler, EventRegistrationToken *token )
{
    return event_registration_unsupported();
}

static HRESULT WINAPI display_info_remove_DpiChanged( IDisplayInformation *iface, EventRegistrationToken token )
{
    return event_registration_unsupported();
}

static HRESULT WINAPI display_info_get_StereoEnabled( IDisplayInformation *iface, boolean *value )
{
    if (!value) return E_POINTER;
    *value = FALSE;
    return S_OK;
}

static HRESULT WINAPI display_info_add_StereoEnabledChanged( IDisplayInformation *iface,
        ITypedEventHandler_DisplayInformation_IInspectable *handler, EventRegistrationToken *token )
{
    return event_registration_unsupported();
}

static HRESULT WINAPI display_info_remove_StereoEnabledChanged( IDisplayInformation *iface,
        EventRegistrationToken token )
{
    return event_registration_unsupported();
}

static HRESULT WINAPI display_info_GetColorProfileAsync( IDisplayInformation *iface,
        __FIAsyncOperation_1_Windows__CStorage__CStreams__CIRandomAccessStream **async_info )
{
    /* TODO: the color profile of the display is not exposed */
    if (async_info) *async_info = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI display_info_add_ColorProfileChanged( IDisplayInformation *iface,
        ITypedEventHandler_DisplayInformation_IInspectable *handler, EventRegistrationToken *token )
{
    return event_registration_unsupported();
}

static HRESULT WINAPI display_info_remove_ColorProfileChanged( IDisplayInformation *iface,
        EventRegistrationToken token )
{
    return event_registration_unsupported();
}

static const struct IDisplayInformationVtbl display_info_vtbl =
{
    display_info_QueryInterface,
    display_info_AddRef,
    display_info_Release,
    /* IInspectable methods */
    display_info_GetIids,
    display_info_GetRuntimeClassName,
    display_info_GetTrustLevel,
    /* IDisplayInformation methods */
    display_info_get_CurrentOrientation,
    display_info_get_NativeOrientation,
    display_info_add_OrientationChanged,
    display_info_remove_OrientationChanged,
    display_info_get_ResolutionScale,
    display_info_get_LogicalDpi,
    display_info_get_RawDpiX,
    display_info_get_RawDpiY,
    display_info_add_DpiChanged,
    display_info_remove_DpiChanged,
    display_info_get_StereoEnabled,
    display_info_add_StereoEnabledChanged,
    display_info_remove_StereoEnabledChanged,
    display_info_GetColorProfileAsync,
    display_info_add_ColorProfileChanged,
    display_info_remove_ColorProfileChanged,
};

DEFINE_IINSPECTABLE( display_info2, IDisplayInformation2, struct display_info, IDisplayInformation_iface )

static HRESULT WINAPI display_info2_get_RawPixelsPerViewPixel( IDisplayInformation2 *iface, DOUBLE *value )
{
    struct display_info *impl = impl_from_IDisplayInformation2( iface );
    UINT dpi_x, dpi_y;
    HRESULT hr;

    if (!value) return E_POINTER;
    if (FAILED(hr = display_info_dpi( impl, MDT_EFFECTIVE_DPI, &dpi_x, &dpi_y ))) return hr;
    *value = (DOUBLE)dpi_x / DISPLAY_DEFAULT_DPI;
    return S_OK;
}

static const struct IDisplayInformation2Vtbl display_info2_vtbl =
{
    display_info2_QueryInterface,
    display_info2_AddRef,
    display_info2_Release,
    /* IInspectable methods */
    display_info2_GetIids,
    display_info2_GetRuntimeClassName,
    display_info2_GetTrustLevel,
    /* IDisplayInformation2 methods */
    display_info2_get_RawPixelsPerViewPixel,
};

DEFINE_IINSPECTABLE( display_info3, IDisplayInformation3, struct display_info, IDisplayInformation_iface )

static HRESULT WINAPI display_info3_get_DiagonalSizeInInches( IDisplayInformation3 *iface, IReference_DOUBLE **value )
{
    if (!value) return E_POINTER;
    /* FIXME: the physical size of the display is not read; the diagonal is reported as unknown (null) */
    *value = NULL;
    return S_OK;
}

static const struct IDisplayInformation3Vtbl display_info3_vtbl =
{
    display_info3_QueryInterface,
    display_info3_AddRef,
    display_info3_Release,
    /* IInspectable methods */
    display_info3_GetIids,
    display_info3_GetRuntimeClassName,
    display_info3_GetTrustLevel,
    /* IDisplayInformation3 methods */
    display_info3_get_DiagonalSizeInInches,
};

DEFINE_IINSPECTABLE( display_info4, IDisplayInformation4, struct display_info, IDisplayInformation_iface )

static HRESULT WINAPI display_info4_get_ScreenWidthInRawPixels( IDisplayInformation4 *iface, UINT32 *value )
{
    struct display_info *impl = impl_from_IDisplayInformation4( iface );
    DEVMODEW mode;
    HRESULT hr;

    if (!value) return E_POINTER;
    if (FAILED(hr = display_info_mode( impl, &mode ))) return hr;
    *value = mode.dmPelsWidth;
    return S_OK;
}

static HRESULT WINAPI display_info4_get_ScreenHeightInRawPixels( IDisplayInformation4 *iface, UINT32 *value )
{
    struct display_info *impl = impl_from_IDisplayInformation4( iface );
    DEVMODEW mode;
    HRESULT hr;

    if (!value) return E_POINTER;
    if (FAILED(hr = display_info_mode( impl, &mode ))) return hr;
    *value = mode.dmPelsHeight;
    return S_OK;
}

static const struct IDisplayInformation4Vtbl display_info4_vtbl =
{
    display_info4_QueryInterface,
    display_info4_AddRef,
    display_info4_Release,
    /* IInspectable methods */
    display_info4_GetIids,
    display_info4_GetRuntimeClassName,
    display_info4_GetTrustLevel,
    /* IDisplayInformation4 methods */
    display_info4_get_ScreenWidthInRawPixels,
    display_info4_get_ScreenHeightInRawPixels,
};

DEFINE_IINSPECTABLE( display_info5, IDisplayInformation5, struct display_info, IDisplayInformation_iface )

static HRESULT WINAPI display_info5_GetAdvancedColorInfo( IDisplayInformation5 *iface, IAdvancedColorInfo **value )
{
    if (!value) return E_POINTER;
    return create_advanced_color_info( value );
}

static HRESULT WINAPI display_info5_add_AdvancedColorInfoChanged( IDisplayInformation5 *iface,
        ITypedEventHandler_DisplayInformation_IInspectable *handler, EventRegistrationToken *token )
{
    return event_registration_unsupported();
}

static HRESULT WINAPI display_info5_remove_AdvancedColorInfoChanged( IDisplayInformation5 *iface,
        EventRegistrationToken token )
{
    return event_registration_unsupported();
}

static const struct IDisplayInformation5Vtbl display_info5_vtbl =
{
    display_info5_QueryInterface,
    display_info5_AddRef,
    display_info5_Release,
    /* IInspectable methods */
    display_info5_GetIids,
    display_info5_GetRuntimeClassName,
    display_info5_GetTrustLevel,
    /* IDisplayInformation5 methods */
    display_info5_GetAdvancedColorInfo,
    display_info5_add_AdvancedColorInfoChanged,
    display_info5_remove_AdvancedColorInfoChanged,
};

static inline struct display_info *display_info_from_IAgileObject( IAgileObject *iface )
{
    return CONTAINING_RECORD( iface, struct display_info, IAgileObject_iface );
}

static HRESULT WINAPI display_info_agile_QueryInterface( IAgileObject *iface, REFIID iid, void **out )
{
    return display_info_QueryInterface( &display_info_from_IAgileObject( iface )->IDisplayInformation_iface, iid, out );
}

static ULONG WINAPI display_info_agile_AddRef( IAgileObject *iface )
{
    return display_info_AddRef( &display_info_from_IAgileObject( iface )->IDisplayInformation_iface );
}

static ULONG WINAPI display_info_agile_Release( IAgileObject *iface )
{
    return display_info_Release( &display_info_from_IAgileObject( iface )->IDisplayInformation_iface );
}

static const struct IAgileObjectVtbl display_info_agile_vtbl =
{
    display_info_agile_QueryInterface,
    display_info_agile_AddRef,
    display_info_agile_Release,
};

static HRESULT display_info_create( HWND window, HMONITOR monitor, REFIID riid, void **out )
{
    struct display_info *impl;
    HRESULT hr;

    assert( monitor != NULL );

    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IDisplayInformation_iface.lpVtbl = &display_info_vtbl;
    impl->IDisplayInformation2_iface.lpVtbl = &display_info2_vtbl;
    impl->IDisplayInformation3_iface.lpVtbl = &display_info3_vtbl;
    impl->IDisplayInformation4_iface.lpVtbl = &display_info4_vtbl;
    impl->IDisplayInformation5_iface.lpVtbl = &display_info5_vtbl;
    impl->IAgileObject_iface.lpVtbl = &display_info_agile_vtbl;
    impl->window = window;
    impl->monitor = monitor;
    impl->ref = 1;

    hr = display_info_QueryInterface( &impl->IDisplayInformation_iface, riid, out );
    display_info_Release( &impl->IDisplayInformation_iface );
    return hr;
}

static BOOL current_thread_has_dispatcher_queue( void )
{
    static const WCHAR name[] = L"Windows.System.DispatcherQueue";
    IDispatcherQueueStatics *statics = NULL;
    IDispatcherQueue *queue = NULL;
    HSTRING_HEADER header;
    HSTRING class_name;

    if (FAILED(WindowsCreateStringReference( name, ARRAY_SIZE(name) - 1, &header, &class_name ))) return FALSE;
    if (FAILED(RoGetActivationFactory( class_name, &IID_IDispatcherQueueStatics, (void **)&statics ))) return FALSE;
    if (FAILED(IDispatcherQueueStatics_GetForCurrentThread( statics, &queue ))) queue = NULL;
    IDispatcherQueueStatics_Release( statics );
    if (!queue) return FALSE;
    IDispatcherQueue_Release( queue );
    return TRUE;
}

HRESULT display_info_get_for_window( HWND window, REFIID riid, void **out )
{
    DWORD thread;

    TRACE( "window %p, riid %s, out %p.\n", window, debugstr_guid( riid ), out );

    if (!out) return E_POINTER;
    thread = GetWindowThreadProcessId( window, NULL );
    if (!thread) return HRESULT_FROM_WIN32( ERROR_INVALID_WINDOW_HANDLE );
    if (thread != GetCurrentThreadId()) return HRESULT_FROM_WIN32( ERROR_WINDOW_OF_OTHER_THREAD );
    if (GetWindowLongW( window, GWL_STYLE ) & WS_CHILD) return HRESULT_FROM_WIN32( ERROR_INVALID_WINDOW_STYLE );
    if (!current_thread_has_dispatcher_queue()) return E_NOTIMPL;

    *out = NULL;
    return display_info_create( window, MonitorFromWindow( window, MONITOR_DEFAULTTONEAREST ), riid, out );
}

HRESULT display_info_get_for_monitor( HMONITOR monitor, REFIID riid, void **out )
{
    MONITORINFO info;

    TRACE( "monitor %p, riid %s, out %p.\n", monitor, debugstr_guid( riid ), out );

    if (!out) return E_POINTER;
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW( monitor, &info )) return HRESULT_FROM_WIN32( ERROR_INVALID_MONITOR_HANDLE );
    return display_info_create( NULL, monitor, riid, out );
}
