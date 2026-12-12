/*
 * Copyright 2009 Henri Verbeet for CodeWeavers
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

#include "dxgi_private.h"

#if defined(__REACTOS__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)

static inline struct dxgi_output *impl_from_IDXGIOutput6(IDXGIOutput6 *iface)
{
    return CONTAINING_RECORD(iface, struct dxgi_output, IDXGIOutput6_iface);
}

static DXGI_MODE_ROTATION dxgi_rotation_from_devmode(const DEVMODEW *dm)
{
    if (!(dm->dmFields & DM_DISPLAYORIENTATION))
        return DXGI_MODE_ROTATION_IDENTITY;
    switch (dm->dmDisplayOrientation)
    {
        case DMDO_90:  return DXGI_MODE_ROTATION_ROTATE90;
        case DMDO_180: return DXGI_MODE_ROTATION_ROTATE180;
        case DMDO_270: return DXGI_MODE_ROTATION_ROTATE270;
        default:       return DXGI_MODE_ROTATION_IDENTITY;
    }
}

static BOOL dxgi_is_32bpp_mode_format(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_B8G8R8A8_UNORM
            || format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB
            || format == DXGI_FORMAT_R8G8B8A8_UNORM
            || format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB
            || format == DXGI_FORMAT_B8G8R8X8_UNORM
            || format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
}

struct dxgi_monitor_match
{
    const WCHAR *device_name;
    HMONITOR monitor;
};

static BOOL CALLBACK dxgi_match_monitor_proc(HMONITOR monitor, HDC hdc, LPRECT rect, LPARAM lparam)
{
    struct dxgi_monitor_match *match = (struct dxgi_monitor_match *)lparam;
    MONITORINFOEXW info;

    (void)hdc;
    (void)rect;
    memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(monitor, (MONITORINFO *)&info)
            && !wcsicmp(info.szDevice, match->device_name))
    {
        match->monitor = monitor;
        return FALSE;
    }
    return TRUE;
}

static HRESULT dxgi_query_output_desc(struct dxgi_output *output, DXGI_OUTPUT_DESC *desc)
{
    struct dxgi_monitor_match match;
    DISPLAY_DEVICEW display_dev;
    DEVMODEW dm;
    DWORD i;

    memset(desc, 0, sizeof(*desc));
    lstrcpynW(desc->DeviceName, output->device_name, ARRAY_SIZE(desc->DeviceName));

    memset(&display_dev, 0, sizeof(display_dev));
    display_dev.cb = sizeof(display_dev);
    for (i = 0; EnumDisplayDevicesW(NULL, i, &display_dev, 0); ++i)
    {
        if (!wcsicmp(display_dev.DeviceName, output->device_name))
        {
            desc->AttachedToDesktop = !!(display_dev.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP);
            break;
        }
        memset(&display_dev, 0, sizeof(display_dev));
        display_dev.cb = sizeof(display_dev);
    }

    memset(&dm, 0, sizeof(dm));
    dm.dmSize = sizeof(dm);
    if (!EnumDisplaySettingsExW(output->device_name, ENUM_CURRENT_SETTINGS, &dm, 0))
        return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;

    desc->DesktopCoordinates.left = dm.dmPosition.x;
    desc->DesktopCoordinates.top = dm.dmPosition.y;
    desc->DesktopCoordinates.right = dm.dmPosition.x + (LONG)dm.dmPelsWidth;
    desc->DesktopCoordinates.bottom = dm.dmPosition.y + (LONG)dm.dmPelsHeight;
    desc->Rotation = dxgi_rotation_from_devmode(&dm);

    match.device_name = output->device_name;
    match.monitor = NULL;
    EnumDisplayMonitors(NULL, NULL, dxgi_match_monitor_proc, (LPARAM)&match);
    desc->Monitor = match.monitor ? match.monitor
            : MonitorFromRect(&desc->DesktopCoordinates, MONITOR_DEFAULTTOPRIMARY);
    return S_OK;
}

static int dxgi_mode_desc_compare(const void *l, const void *r)
{
    const DXGI_MODE_DESC *left = l, *right = r;
    ULONGLONG a, b;

    if (left->Width != right->Width)
        return left->Width < right->Width ? -1 : 1;
    if (left->Height != right->Height)
        return left->Height < right->Height ? -1 : 1;
    a = (ULONGLONG)left->RefreshRate.Numerator * right->RefreshRate.Denominator;
    b = (ULONGLONG)right->RefreshRate.Numerator * left->RefreshRate.Denominator;
    if (a != b)
        return a < b ? -1 : 1;
    return 0;
}

static int dxgi_mode_desc1_compare(const void *l, const void *r)
{
    const DXGI_MODE_DESC1 *left = l, *right = r;
    ULONGLONG a, b;

    if (left->Width != right->Width)
        return left->Width < right->Width ? -1 : 1;
    if (left->Height != right->Height)
        return left->Height < right->Height ? -1 : 1;
    a = (ULONGLONG)left->RefreshRate.Numerator * right->RefreshRate.Denominator;
    b = (ULONGLONG)right->RefreshRate.Numerator * left->RefreshRate.Denominator;
    if (a != b)
        return a < b ? -1 : 1;
    return 0;
}

enum dxgi_mode_struct_version
{
    DXGI_MODE_STRUCT_VERSION_0,
    DXGI_MODE_STRUCT_VERSION_1,
};

static HRESULT dxgi_output_get_display_mode_list(struct dxgi_output *output,
        DXGI_FORMAT format, unsigned int *mode_count, void *modes,
        enum dxgi_mode_struct_version struct_version)
{
    unsigned int count = 0;
    DEVMODEW dm;
    DWORD idx;

    if (!mode_count)
        return DXGI_ERROR_INVALID_CALL;

    if (format == DXGI_FORMAT_UNKNOWN || !dxgi_is_32bpp_mode_format(format))
    {
        *mode_count = 0;
        return S_OK;
    }

    for (idx = 0; ; ++idx)
    {
        memset(&dm, 0, sizeof(dm));
        dm.dmSize = sizeof(dm);
        if (!EnumDisplaySettingsExW(output->device_name, idx, &dm, 0))
            break;
        if (dm.dmBitsPerPel != 32 || !dm.dmPelsWidth || !dm.dmPelsHeight)
            continue;
        if (modes)
        {
            if (count >= *mode_count)
                return DXGI_ERROR_MORE_DATA;
            if (struct_version == DXGI_MODE_STRUCT_VERSION_0)
            {
                DXGI_MODE_DESC *desc = &((DXGI_MODE_DESC *)modes)[count];
                desc->Width = dm.dmPelsWidth;
                desc->Height = dm.dmPelsHeight;
                desc->RefreshRate.Numerator = dm.dmDisplayFrequency > 1 ? dm.dmDisplayFrequency : 60;
                desc->RefreshRate.Denominator = 1;
                desc->Format = format;
                desc->ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_PROGRESSIVE;
                desc->Scaling = DXGI_MODE_SCALING_UNSPECIFIED;
            }
            else
            {
                DXGI_MODE_DESC1 *desc = &((DXGI_MODE_DESC1 *)modes)[count];
                desc->Width = dm.dmPelsWidth;
                desc->Height = dm.dmPelsHeight;
                desc->RefreshRate.Numerator = dm.dmDisplayFrequency > 1 ? dm.dmDisplayFrequency : 60;
                desc->RefreshRate.Denominator = 1;
                desc->Format = format;
                desc->ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_PROGRESSIVE;
                desc->Scaling = DXGI_MODE_SCALING_UNSPECIFIED;
                desc->Stereo = FALSE;
            }
        }
        ++count;
    }

    *mode_count = count;
    if (modes && count > 1)
    {
        if (struct_version == DXGI_MODE_STRUCT_VERSION_0)
            qsort(modes, count, sizeof(DXGI_MODE_DESC), dxgi_mode_desc_compare);
        else
            qsort(modes, count, sizeof(DXGI_MODE_DESC1), dxgi_mode_desc1_compare);
    }
    return S_OK;
}

static HRESULT dxgi_output_match_mode1(struct dxgi_output *output,
        const DXGI_MODE_DESC1 *mode, DXGI_MODE_DESC1 *closest_match, IUnknown *device)
{
    DXGI_FORMAT target_fmt;
    UINT target_w, target_h, target_hz;
    DEVMODEW dm, best_dm;
    BOOL have_best = FALSE;
    ULONGLONG best_dist = ~(ULONGLONG)0;
    DWORD idx;

    if (!mode || !closest_match || (!mode->Width != !mode->Height) || mode->Stereo)
        return DXGI_ERROR_INVALID_CALL;
    target_fmt = mode->Format;
    if (target_fmt == DXGI_FORMAT_UNKNOWN)
    {
        if (!device)
            return DXGI_ERROR_INVALID_CALL;
        target_fmt = DXGI_FORMAT_B8G8R8A8_UNORM;
    }
    if (!dxgi_is_32bpp_mode_format(target_fmt))
        return DXGI_ERROR_UNSUPPORTED;

    memset(&dm, 0, sizeof(dm));
    dm.dmSize = sizeof(dm);
    if (!EnumDisplaySettingsExW(output->device_name, ENUM_CURRENT_SETTINGS, &dm, 0))
        return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;

    target_w = mode->Width ? mode->Width : dm.dmPelsWidth;
    target_h = mode->Height ? mode->Height : dm.dmPelsHeight;
    target_hz = (mode->RefreshRate.Numerator && mode->RefreshRate.Denominator)
            ? mode->RefreshRate.Numerator / mode->RefreshRate.Denominator
            : (dm.dmDisplayFrequency > 1 ? dm.dmDisplayFrequency : 60);

    for (idx = 0; ; ++idx)
    {
        ULONGLONG dw, dh, dhz, dist;
        UINT hz;

        memset(&dm, 0, sizeof(dm));
        dm.dmSize = sizeof(dm);
        if (!EnumDisplaySettingsExW(output->device_name, idx, &dm, 0))
            break;
        if (dm.dmBitsPerPel != 32 || !dm.dmPelsWidth || !dm.dmPelsHeight)
            continue;
        hz = dm.dmDisplayFrequency > 1 ? dm.dmDisplayFrequency : 60;
        dw = dm.dmPelsWidth > target_w ? dm.dmPelsWidth - target_w : target_w - dm.dmPelsWidth;
        dh = dm.dmPelsHeight > target_h ? dm.dmPelsHeight - target_h : target_h - dm.dmPelsHeight;
        dhz = hz > target_hz ? hz - target_hz : target_hz - hz;
        if (mode->Width)
            dist = (dw * dw + dh * dh) * 1000ULL + dhz;
        else
            dist = (dhz << 40) + dw * dw + dh * dh;
        if (!have_best || dist < best_dist)
        {
            best_dist = dist;
            best_dm = dm;
            have_best = TRUE;
        }
    }
    if (!have_best)
        return DXGI_ERROR_NOT_FOUND;

    closest_match->Width = best_dm.dmPelsWidth;
    closest_match->Height = best_dm.dmPelsHeight;
    closest_match->RefreshRate.Numerator = best_dm.dmDisplayFrequency > 1 ? best_dm.dmDisplayFrequency : 60;
    closest_match->RefreshRate.Denominator = 1;
    closest_match->Format = target_fmt;
    closest_match->ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_PROGRESSIVE;
    closest_match->Scaling = mode->Scaling ? mode->Scaling : DXGI_MODE_SCALING_UNSPECIFIED;
    closest_match->Stereo = FALSE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_QueryInterface(IDXGIOutput6 *iface, REFIID iid, void **object)
{
    if (IsEqualGUID(iid, &IID_IDXGIOutput6)
            || IsEqualGUID(iid, &IID_IDXGIOutput5)
            || IsEqualGUID(iid, &IID_IDXGIOutput4)
            || IsEqualGUID(iid, &IID_IDXGIOutput3)
            || IsEqualGUID(iid, &IID_IDXGIOutput2)
            || IsEqualGUID(iid, &IID_IDXGIOutput1)
            || IsEqualGUID(iid, &IID_IDXGIOutput)
            || IsEqualGUID(iid, &IID_IDXGIObject)
            || IsEqualGUID(iid, &IID_IUnknown))
    {
        IUnknown_AddRef(iface);
        *object = iface;
        return S_OK;
    }

    *object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE dxgi_output_AddRef(IDXGIOutput6 *iface)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);
    return InterlockedIncrement(&output->refcount);
}

static ULONG STDMETHODCALLTYPE dxgi_output_Release(IDXGIOutput6 *iface)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);
    ULONG refcount = InterlockedDecrement(&output->refcount);

    if (!refcount)
    {
        dxgi_private_store_cleanup(&output->private_store);
        IWineDXGIAdapter_Release(&output->adapter->IWineDXGIAdapter_iface);
        free(output);
    }
    return refcount;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_SetPrivateData(IDXGIOutput6 *iface,
        REFGUID guid, UINT data_size, const void *data)
{
    return dxgi_set_private_data(&impl_from_IDXGIOutput6(iface)->private_store, guid, data_size, data);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_SetPrivateDataInterface(IDXGIOutput6 *iface,
        REFGUID guid, const IUnknown *object)
{
    return dxgi_set_private_data_interface(&impl_from_IDXGIOutput6(iface)->private_store, guid, object);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetPrivateData(IDXGIOutput6 *iface,
        REFGUID guid, UINT *data_size, void *data)
{
    return dxgi_get_private_data(&impl_from_IDXGIOutput6(iface)->private_store, guid, data_size, data);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetParent(IDXGIOutput6 *iface, REFIID riid, void **parent)
{
    return IWineDXGIAdapter_QueryInterface(&impl_from_IDXGIOutput6(iface)->adapter->IWineDXGIAdapter_iface, riid, parent);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetDesc(IDXGIOutput6 *iface, DXGI_OUTPUT_DESC *desc)
{
    if (!desc)
        return E_INVALIDARG;
    return dxgi_query_output_desc(impl_from_IDXGIOutput6(iface), desc);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetDisplayModeList(IDXGIOutput6 *iface,
        DXGI_FORMAT format, UINT flags, UINT *mode_count, DXGI_MODE_DESC *modes)
{
    (void)flags;
    return dxgi_output_get_display_mode_list(impl_from_IDXGIOutput6(iface),
            format, mode_count, modes, DXGI_MODE_STRUCT_VERSION_0);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_FindClosestMatchingMode(IDXGIOutput6 *iface,
        const DXGI_MODE_DESC *mode, DXGI_MODE_DESC *closest_match, IUnknown *device)
{
    DXGI_MODE_DESC1 in1, out1;
    HRESULT hr;

    if (!mode || !closest_match)
        return DXGI_ERROR_INVALID_CALL;
    in1.Width = mode->Width;
    in1.Height = mode->Height;
    in1.RefreshRate = mode->RefreshRate;
    in1.Format = mode->Format;
    in1.ScanlineOrdering = mode->ScanlineOrdering;
    in1.Scaling = mode->Scaling;
    in1.Stereo = FALSE;
    if (SUCCEEDED(hr = dxgi_output_match_mode1(impl_from_IDXGIOutput6(iface), &in1, &out1, device)))
    {
        closest_match->Width = out1.Width;
        closest_match->Height = out1.Height;
        closest_match->RefreshRate = out1.RefreshRate;
        closest_match->Format = out1.Format;
        closest_match->ScanlineOrdering = out1.ScanlineOrdering;
        closest_match->Scaling = out1.Scaling;
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_WaitForVBlank(IDXGIOutput6 *iface)
{
    return dxgi_wait_wddm_vblank(impl_from_IDXGIOutput6(iface)->device_name);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_TakeOwnership(IDXGIOutput6 *iface, IUnknown *device, BOOL exclusive)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);
    IDXGIDevice *dxgi_device;

    (void)exclusive;
    if (!device)
        return DXGI_ERROR_INVALID_CALL;
    if (FAILED(IUnknown_QueryInterface(device, &IID_IDXGIDevice, (void **)&dxgi_device)))
        return E_NOINTERFACE;
    IDXGIDevice_Release(dxgi_device);

    dxgi_lock();
    output->owned = TRUE;
    dxgi_unlock();
    return S_OK;
}

static void STDMETHODCALLTYPE dxgi_output_ReleaseOwnership(IDXGIOutput6 *iface)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);

    dxgi_lock();
    output->owned = FALSE;
    dxgi_unlock();
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetGammaControlCapabilities(IDXGIOutput6 *iface,
        DXGI_GAMMA_CONTROL_CAPABILITIES *gamma_caps)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);
    unsigned int i;

    if (!gamma_caps)
        return E_INVALIDARG;
    if (!output->owned)
        return DXGI_ERROR_INVALID_CALL;

    gamma_caps->ScaleAndOffsetSupported = FALSE;
    gamma_caps->MaxConvertedValue = 1.0f;
    gamma_caps->MinConvertedValue = 0.0f;
    gamma_caps->NumGammaControlPoints = 256;
    for (i = 0; i < gamma_caps->NumGammaControlPoints; ++i)
        gamma_caps->ControlPointPositions[i] = i / 255.0f;
    return S_OK;
}

static WORD uint16_from_float(float f)
{
    f *= 65535.0f;
    if (f < 0.0f) f = 0.0f;
    else if (f > 65535.0f) f = 65535.0f;
    return (WORD)(f + 0.5f);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_SetGammaControl(IDXGIOutput6 *iface,
        const DXGI_GAMMA_CONTROL *gamma_control)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);
    WORD ramp[3][256];
    unsigned int i;
    HDC dc;

    if (!gamma_control)
        return E_INVALIDARG;
    if (!output->owned)
        return DXGI_ERROR_INVALID_CALL;
    for (i = 0; i < 256; ++i)
    {
        ramp[0][i] = uint16_from_float(gamma_control->GammaCurve[i].Red);
        ramp[1][i] = uint16_from_float(gamma_control->GammaCurve[i].Green);
        ramp[2][i] = uint16_from_float(gamma_control->GammaCurve[i].Blue);
    }
    dc = CreateDCW(NULL, output->device_name, NULL, NULL);
    if (dc)
    {
        SetDeviceGammaRamp(dc, ramp);
        DeleteDC(dc);
    }
    output->gamma_set = TRUE;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetGammaControl(IDXGIOutput6 *iface,
        DXGI_GAMMA_CONTROL *gamma_control)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);
    WORD ramp[3][256];
    unsigned int i;
    BOOL ok = FALSE;
    HDC dc;

    if (!gamma_control)
        return E_INVALIDARG;
    if (!output->owned || !output->gamma_set)
        return DXGI_ERROR_INVALID_CALL;

    dc = CreateDCW(NULL, output->device_name, NULL, NULL);
    if (dc)
    {
        ok = GetDeviceGammaRamp(dc, ramp);
        DeleteDC(dc);
    }
    memset(gamma_control, 0, sizeof(*gamma_control));
    gamma_control->Scale.Red = gamma_control->Scale.Green = gamma_control->Scale.Blue = 1.0f;
    for (i = 0; i < 256; ++i)
    {
        float v = ok ? 0.0f : (float)i / 255.0f;
        gamma_control->GammaCurve[i].Red   = ok ? ramp[0][i] / 65535.0f : v;
        gamma_control->GammaCurve[i].Green = ok ? ramp[1][i] / 65535.0f : v;
        gamma_control->GammaCurve[i].Blue  = ok ? ramp[2][i] / 65535.0f : v;
    }
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_SetDisplaySurface(IDXGIOutput6 *iface, IDXGISurface *surface)
{
    (void)iface; (void)surface;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetDisplaySurfaceData(IDXGIOutput6 *iface, IDXGISurface *surface)
{
    (void)iface; (void)surface;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetFrameStatistics(IDXGIOutput6 *iface, DXGI_FRAME_STATISTICS *stats)
{
    (void)iface; (void)stats;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetDisplayModeList1(IDXGIOutput6 *iface,
        DXGI_FORMAT format, UINT flags, UINT *mode_count, DXGI_MODE_DESC1 *modes)
{
    (void)flags;
    return dxgi_output_get_display_mode_list(impl_from_IDXGIOutput6(iface),
            format, mode_count, modes, DXGI_MODE_STRUCT_VERSION_1);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_FindClosestMatchingMode1(IDXGIOutput6 *iface,
        const DXGI_MODE_DESC1 *mode, DXGI_MODE_DESC1 *closest_match, IUnknown *device)
{
    return dxgi_output_match_mode1(impl_from_IDXGIOutput6(iface), mode, closest_match, device);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetDisplaySurfaceData1(IDXGIOutput6 *iface, IDXGIResource *resource)
{
    (void)iface; (void)resource;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_DuplicateOutput(IDXGIOutput6 *iface,
        IUnknown *device, IDXGIOutputDuplication **output_duplication)
{
    return dxgi_output_duplication_create((IDXGIOutput *)iface, device, output_duplication);
}

static BOOL STDMETHODCALLTYPE dxgi_output_SupportsOverlays(IDXGIOutput6 *iface)
{
    (void)iface;
    return FALSE;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_CheckOverlaySupport(IDXGIOutput6 *iface,
        DXGI_FORMAT format, IUnknown *device, UINT *flags)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);

    (void)format;
    if (!device || !flags)
        return E_INVALIDARG;
    *flags = 0;
    (void)dxgi_wddm_adapter_supports_mpo(output->adapter->wddm_luid);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_CheckOverlayColorSpaceSupport(IDXGIOutput6 *iface,
        DXGI_FORMAT format, DXGI_COLOR_SPACE_TYPE color_space, IUnknown *device, UINT *flags)
{
    (void)iface; (void)format; (void)color_space; (void)device; (void)flags;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_DuplicateOutput1(IDXGIOutput6 *iface,
        IUnknown *device, UINT flags, UINT format_count, const DXGI_FORMAT *formats,
        IDXGIOutputDuplication **output_duplication)
{
    UINT i;

    if (flags || !format_count || !formats)
        return E_INVALIDARG;
    for (i = 0; i < format_count; ++i)
    {
        if (formats[i] == DXGI_FORMAT_B8G8R8A8_UNORM)
            return dxgi_output_duplication_create((IDXGIOutput *)iface, device, output_duplication);
    }
    return DXGI_ERROR_UNSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetDesc1(IDXGIOutput6 *iface, DXGI_OUTPUT_DESC1 *desc)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);
    DXGI_OUTPUT_DESC base_desc;
    HRESULT hr;

    if (!desc)
        return E_INVALIDARG;
    if (FAILED(hr = dxgi_query_output_desc(output, &base_desc)))
        return hr;

    memset(desc, 0, sizeof(*desc));
    memcpy(desc->DeviceName, base_desc.DeviceName, sizeof(desc->DeviceName));
    desc->DesktopCoordinates = base_desc.DesktopCoordinates;
    desc->AttachedToDesktop = base_desc.AttachedToDesktop;
    desc->Rotation = base_desc.Rotation;
    desc->Monitor = base_desc.Monitor;
    desc->ColorSpace = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    dxgi_get_wddm_output_color(output->device_name, desc);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_CheckHardwareCompositionSupport(IDXGIOutput6 *iface, UINT *flags)
{
    (void)iface; (void)flags;
    return E_NOTIMPL;
}

static const struct IDXGIOutput6Vtbl dxgi_output_vtbl =
{
    dxgi_output_QueryInterface,
    dxgi_output_AddRef,
    dxgi_output_Release,
    dxgi_output_SetPrivateData,
    dxgi_output_SetPrivateDataInterface,
    dxgi_output_GetPrivateData,
    dxgi_output_GetParent,
    dxgi_output_GetDesc,
    dxgi_output_GetDisplayModeList,
    dxgi_output_FindClosestMatchingMode,
    dxgi_output_WaitForVBlank,
    dxgi_output_TakeOwnership,
    dxgi_output_ReleaseOwnership,
    dxgi_output_GetGammaControlCapabilities,
    dxgi_output_SetGammaControl,
    dxgi_output_GetGammaControl,
    dxgi_output_SetDisplaySurface,
    dxgi_output_GetDisplaySurfaceData,
    dxgi_output_GetFrameStatistics,
    dxgi_output_GetDisplayModeList1,
    dxgi_output_FindClosestMatchingMode1,
    dxgi_output_GetDisplaySurfaceData1,
    dxgi_output_DuplicateOutput,
    dxgi_output_SupportsOverlays,
    dxgi_output_CheckOverlaySupport,
    dxgi_output_CheckOverlayColorSpaceSupport,
    dxgi_output_DuplicateOutput1,
    dxgi_output_GetDesc1,
    dxgi_output_CheckHardwareCompositionSupport,
};

struct dxgi_output *unsafe_impl_from_IDXGIOutput(IDXGIOutput *iface)
{
    if (!iface)
        return NULL;
    assert(iface->lpVtbl == (IDXGIOutputVtbl *)&dxgi_output_vtbl);
    return CONTAINING_RECORD(iface, struct dxgi_output, IDXGIOutput6_iface);
}

HRESULT dxgi_output_create_wddm(struct dxgi_adapter *adapter, const WCHAR *device_name,
        struct dxgi_output **output)
{
    struct dxgi_output *obj;

    if (!device_name || !output)
        return E_INVALIDARG;
    if (!(obj = calloc(1, sizeof(*obj))))
        return E_OUTOFMEMORY;

    obj->IDXGIOutput6_iface.lpVtbl = &dxgi_output_vtbl;
    obj->refcount = 1;
    lstrcpynW(obj->device_name, device_name, ARRAY_SIZE(obj->device_name));
    dxgi_private_store_init(&obj->private_store);
    obj->adapter = adapter;
    IWineDXGIAdapter_AddRef(&adapter->IWineDXGIAdapter_iface);
    *output = obj;
    return S_OK;
}

#else

/* Legacy non-WDDM output path omitted when REACTOS_DXGI_D3DKMT_ADAPTER_ORDER is active. */
#error "REACTOS_DXGI_D3DKMT_ADAPTER_ORDER is required for LiberNT WDDM builds"

#endif
