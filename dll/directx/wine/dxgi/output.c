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
#include "d3d11.h"

#if defined(__LIBERNT__) && defined(REACTOS_DXGI_D3DKMT_ADAPTER_ORDER)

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

static BOOL dxgi_display_is_attached(const WCHAR *device_name)
{
    DISPLAY_DEVICEW display_dev;
    DWORD i;

    for (i = 0;; ++i)
    {
        memset(&display_dev, 0, sizeof(display_dev));
        display_dev.cb = sizeof(display_dev);
        if (!EnumDisplayDevicesW(NULL, i, &display_dev, 0))
            return FALSE;
        if (!wcsicmp(display_dev.DeviceName, device_name))
            return !!(display_dev.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP);
    }
}

static HRESULT dxgi_query_output_desc(struct dxgi_output *output, DXGI_OUTPUT_DESC *desc)
{
    struct dxgi_monitor_match match;
    DEVMODEW dm;

    memset(desc, 0, sizeof(*desc));
    lstrcpynW(desc->DeviceName, output->device_name, ARRAY_SIZE(desc->DeviceName));

    /* Only a detached or a duplicated display has no monitor of its own name */
    match.device_name = output->device_name;
    match.monitor = NULL;
    EnumDisplayMonitors(NULL, NULL, dxgi_match_monitor_proc, (LPARAM)&match);
    desc->AttachedToDesktop = match.monitor || dxgi_display_is_attached(output->device_name);
    if (!desc->AttachedToDesktop)
    {
        *desc = output->attached_desc;
        desc->AttachedToDesktop = FALSE;
        return S_OK;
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

    desc->Monitor = match.monitor ? match.monitor
            : MonitorFromRect(&desc->DesktopCoordinates, MONITOR_DEFAULTTOPRIMARY);
    return S_OK;
}

/* TODO: 10-bit and floating point modes */
static const DXGI_FORMAT dxgi_mode_formats[] =
{
    DXGI_FORMAT_R8G8B8A8_UNORM,
    DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
    DXGI_FORMAT_B8G8R8A8_UNORM,
    DXGI_FORMAT_B8G8R8A8_UNORM_SRGB,
};

enum dxgi_mode_field
{
    DXGI_MODE_FIELD_SCANLINE_ORDERING,
    DXGI_MODE_FIELD_SCALING,
    DXGI_MODE_FIELD_FORMAT,
    DXGI_MODE_FIELD_RESOLUTION,
    DXGI_MODE_FIELD_REFRESH_RATE,
    DXGI_MODE_FIELD_COUNT,
};

static int dxgi_compare_uint(UINT left, UINT right)
{
    return (left > right) - (left < right);
}

static int dxgi_mode_compare(const void *l, const void *r)
{
    const DXGI_MODE_DESC1 *left = l, *right = r;
    int order;

    if ((order = dxgi_compare_uint(left->Width, right->Width))
            || (order = dxgi_compare_uint(left->Height, right->Height))
            || (order = dxgi_compare_uint(left->Format, right->Format))
            || (order = dxgi_compare_uint(left->RefreshRate.Numerator, right->RefreshRate.Numerator))
            || (order = dxgi_compare_uint(left->RefreshRate.Denominator, right->RefreshRate.Denominator))
            || (order = dxgi_compare_uint(left->ScanlineOrdering, right->ScanlineOrdering)))
        return order;
    return dxgi_compare_uint(left->Scaling, right->Scaling);
}

static void dxgi_mode_from_devmode(const DEVMODEW *dm, DXGI_FORMAT format, DXGI_MODE_DESC1 *mode)
{
    memset(mode, 0, sizeof(*mode));
    mode->Width = dm->dmPelsWidth;
    mode->Height = dm->dmPelsHeight;
    mode->RefreshRate.Numerator = dm->dmDisplayFrequency > 1 ? dm->dmDisplayFrequency : 60;
    mode->RefreshRate.Denominator = 1;
    mode->Format = format;
    mode->ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_PROGRESSIVE;
    if ((dm->dmFields & DM_DISPLAYFLAGS) && (dm->dmDisplayFlags & DM_INTERLACED))
        mode->ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_UPPER_FIELD_FIRST;
    mode->Scaling = DXGI_MODE_SCALING_UNSPECIFIED;
    if (dm->dmFields & DM_DISPLAYFIXEDOUTPUT)
    {
        if (dm->dmDisplayFixedOutput == DMDFO_CENTER)
            mode->Scaling = DXGI_MODE_SCALING_CENTERED;
        else if (dm->dmDisplayFixedOutput == DMDFO_STRETCH)
            mode->Scaling = DXGI_MODE_SCALING_STRETCHED;
    }
}

static HRESULT dxgi_check_display_format(IUnknown *device, DXGI_FORMAT format)
{
    ID3D10Device *d3d10_device;
    ID3D11Device *d3d11_device;
    UINT support = 0;

    if (SUCCEEDED(IUnknown_QueryInterface(device, &IID_ID3D11Device, (void **)&d3d11_device)))
    {
        ID3D11Device_CheckFormatSupport(d3d11_device, format, &support);
        ID3D11Device_Release(d3d11_device);
    }
    else if (SUCCEEDED(IUnknown_QueryInterface(device, &IID_ID3D10Device, (void **)&d3d10_device)))
    {
        ID3D10Device_CheckFormatSupport(d3d10_device, format, &support);
        ID3D10Device_Release(d3d10_device);
    }
    return support & D3D11_FORMAT_SUPPORT_DISPLAY ? S_OK : DXGI_ERROR_UNSUPPORTED;
}

static HRESULT dxgi_output_enum_modes(const struct dxgi_output *output, DXGI_FORMAT format,
        IUnknown *device, DXGI_MODE_DESC1 **modes, unsigned int *mode_count)
{
    DXGI_FORMAT formats[ARRAY_SIZE(dxgi_mode_formats)];
    unsigned int format_count = 0, capacity = 0, count = 0, unique = 0, i;
    DXGI_MODE_DESC1 *list = NULL, *grown;
    DEVMODEW dm;
    DWORD idx;

    *modes = NULL;
    *mode_count = 0;

    for (i = 0; i < ARRAY_SIZE(dxgi_mode_formats); ++i)
    {
        if ((format == DXGI_FORMAT_UNKNOWN || format == dxgi_mode_formats[i])
                && (!device || SUCCEEDED(dxgi_check_display_format(device, dxgi_mode_formats[i]))))
            formats[format_count++] = dxgi_mode_formats[i];
    }
    if (!format_count)
        return S_OK;

    for (idx = 0; ; ++idx)
    {
        memset(&dm, 0, sizeof(dm));
        dm.dmSize = sizeof(dm);
        if (!EnumDisplaySettingsExW(output->device_name, idx, &dm, 0))
            break;
        if (dm.dmBitsPerPel != 32 || !dm.dmPelsWidth || !dm.dmPelsHeight)
            continue;
        if (capacity - count < format_count)
        {
            capacity = capacity ? capacity * 2 : 64;
            if (!(grown = realloc(list, capacity * sizeof(*list))))
            {
                free(list);
                return E_OUTOFMEMORY;
            }
            list = grown;
        }
        for (i = 0; i < format_count; ++i)
            dxgi_mode_from_devmode(&dm, formats[i], &list[count++]);
    }
    if (!count)
        return S_OK;

    assert(count <= capacity);
    qsort(list, count, sizeof(*list), dxgi_mode_compare);
    for (i = 0; i < count; ++i)
    {
        if (!unique || dxgi_mode_compare(&list[unique - 1], &list[i]))
            list[unique++] = list[i];
    }
    *modes = list;
    *mode_count = unique;
    return S_OK;
}

enum dxgi_mode_struct_version
{
    DXGI_MODE_STRUCT_VERSION_0,
    DXGI_MODE_STRUCT_VERSION_1,
};

static void dxgi_mode_desc_from_mode1(DXGI_MODE_DESC *desc, const DXGI_MODE_DESC1 *mode)
{
    desc->Width = mode->Width;
    desc->Height = mode->Height;
    desc->RefreshRate = mode->RefreshRate;
    desc->Format = mode->Format;
    desc->ScanlineOrdering = mode->ScanlineOrdering;
    desc->Scaling = mode->Scaling;
}

static HRESULT dxgi_output_get_display_mode_list(struct dxgi_output *output,
        DXGI_FORMAT format, UINT flags, unsigned int *mode_count, void *modes,
        enum dxgi_mode_struct_version struct_version)
{
    unsigned int list_count, count = 0, i;
    DXGI_MODE_DESC1 *list;
    HRESULT hr;

    if (!mode_count)
        return DXGI_ERROR_INVALID_CALL;
    if (format == DXGI_FORMAT_UNKNOWN)
    {
        *mode_count = 0;
        return S_OK;
    }
    if (FAILED(hr = dxgi_output_enum_modes(output, format, NULL, &list, &list_count)))
        return hr;

    for (i = 0; i < list_count; ++i)
    {
        if (!(flags & DXGI_ENUM_MODES_INTERLACED) && list[i].ScanlineOrdering > DXGI_MODE_SCANLINE_ORDER_PROGRESSIVE)
            continue;
        if (!(flags & DXGI_ENUM_MODES_SCALING) && list[i].Scaling > DXGI_MODE_SCALING_CENTERED)
            continue;
        if (modes && count >= *mode_count)
        {
            hr = DXGI_ERROR_MORE_DATA;
            break;
        }
        if (modes && struct_version == DXGI_MODE_STRUCT_VERSION_0)
            dxgi_mode_desc_from_mode1(&((DXGI_MODE_DESC *)modes)[count], &list[i]);
        else if (modes)
            ((DXGI_MODE_DESC1 *)modes)[count] = list[i];
        ++count;
    }

    *mode_count = count;
    free(list);
    return hr;
}

static double dxgi_mode_distance(enum dxgi_mode_field field, const DXGI_MODE_DESC1 *mode, const DXGI_MODE_DESC1 *wanted)
{
    static const BYTE ordering_ranks[][4] =
    {
        {3, 0, 1, 2},
        {3, 0, 1, 2},
        {3, 2, 0, 1},
        {3, 2, 1, 0},
    };
    static const BYTE scaling_ranks[][3] =
    {
        {2, 1, 0},
        {2, 0, 1},
        {2, 1, 0},
    };
    double left, right;

    assert(mode->ScanlineOrdering < ARRAY_SIZE(ordering_ranks[0]) && wanted->ScanlineOrdering < ARRAY_SIZE(ordering_ranks));
    assert(mode->Scaling < ARRAY_SIZE(scaling_ranks[0]) && wanted->Scaling < ARRAY_SIZE(scaling_ranks));

    switch (field)
    {
        case DXGI_MODE_FIELD_SCANLINE_ORDERING:
            return ordering_ranks[wanted->ScanlineOrdering][mode->ScanlineOrdering];

        case DXGI_MODE_FIELD_SCALING:
            return scaling_ranks[wanted->Scaling][mode->Scaling];

        case DXGI_MODE_FIELD_FORMAT:
            return mode->Format != wanted->Format;

        case DXGI_MODE_FIELD_RESOLUTION:
            if (mode->Width == wanted->Width && mode->Height == wanted->Height)
                return 0.0;
            left = (double)mode->Width * mode->Height;
            right = (double)wanted->Width * wanted->Height;
            return 1.0 + (left < right ? right - left : left - right);

        default:
            assert(mode->RefreshRate.Denominator && wanted->RefreshRate.Denominator);
            left = (double)mode->RefreshRate.Numerator / mode->RefreshRate.Denominator;
            right = (double)wanted->RefreshRate.Numerator / wanted->RefreshRate.Denominator;
            return left < right ? right - left : left - right;
    }
}

static BOOL dxgi_mode_field_specified(enum dxgi_mode_field field, const DXGI_MODE_DESC1 *mode)
{
    switch (field)
    {
        case DXGI_MODE_FIELD_SCANLINE_ORDERING: return mode->ScanlineOrdering != DXGI_MODE_SCANLINE_ORDER_UNSPECIFIED;
        case DXGI_MODE_FIELD_SCALING:           return mode->Scaling != DXGI_MODE_SCALING_UNSPECIFIED;
        case DXGI_MODE_FIELD_FORMAT:            return mode->Format != DXGI_FORMAT_UNKNOWN;
        case DXGI_MODE_FIELD_RESOLUTION:        return mode->Width != 0;
        default:                                return mode->RefreshRate.Numerator != 0;
    }
}

static void dxgi_mode_copy_field(enum dxgi_mode_field field, DXGI_MODE_DESC1 *mode, const DXGI_MODE_DESC1 *source)
{
    switch (field)
    {
        case DXGI_MODE_FIELD_SCANLINE_ORDERING:
            mode->ScanlineOrdering = source->ScanlineOrdering;
            break;

        case DXGI_MODE_FIELD_SCALING:
            mode->Scaling = source->Scaling;
            break;

        case DXGI_MODE_FIELD_FORMAT:
            mode->Format = source->Format;
            break;

        case DXGI_MODE_FIELD_RESOLUTION:
            mode->Width = source->Width;
            mode->Height = source->Height;
            break;

        default:
            mode->RefreshRate = source->RefreshRate;
            break;
    }
}

static HRESULT dxgi_validate_mode(const DXGI_MODE_DESC1 *mode, IUnknown *device)
{
    if (!mode->Width != !mode->Height)
        return DXGI_ERROR_INVALID_CALL;
    if (mode->RefreshRate.Numerator && !mode->RefreshRate.Denominator)
        return DXGI_ERROR_INVALID_CALL;
    if ((UINT)mode->ScanlineOrdering > DXGI_MODE_SCANLINE_ORDER_LOWER_FIELD_FIRST
            || (UINT)mode->Scaling > DXGI_MODE_SCALING_STRETCHED)
        return DXGI_ERROR_INVALID_CALL;
    if (!device)
        return mode->Format == DXGI_FORMAT_UNKNOWN ? DXGI_ERROR_INVALID_CALL : S_OK;
    if (mode->Format != DXGI_FORMAT_UNKNOWN && FAILED(dxgi_check_display_format(device, mode->Format)))
        return DXGI_ERROR_INVALID_CALL;
    return S_OK;
}

static HRESULT dxgi_output_match_mode1(struct dxgi_output *output,
        const DXGI_MODE_DESC1 *mode, DXGI_MODE_DESC1 *closest_match, IUnknown *device)
{
    enum dxgi_mode_field fields[DXGI_MODE_FIELD_COUNT];
    unsigned int mode_count, field_count = 0, kept, best, i, j;
    DXGI_MODE_DESC1 wanted, desktop, candidate, *modes;
    IDXGIDevice *dxgi_device;
    double distance, closest;
    DEVMODEW dm;
    HRESULT hr;

    if (!mode || !closest_match)
        return DXGI_ERROR_INVALID_CALL;
    if (device)
    {
        if (FAILED(IUnknown_QueryInterface(device, &IID_IDXGIDevice, (void **)&dxgi_device)))
            return DXGI_ERROR_INVALID_CALL;
        IDXGIDevice_Release(dxgi_device);
    }
    if (FAILED(hr = dxgi_validate_mode(mode, device)))
        return hr;

    memset(&dm, 0, sizeof(dm));
    dm.dmSize = sizeof(dm);
    if (!EnumDisplaySettingsExW(output->device_name, ENUM_CURRENT_SETTINGS, &dm, 0))
        return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
    dxgi_mode_from_devmode(&dm, DXGI_FORMAT_B8G8R8A8_UNORM, &desktop);

    /* TODO: stereo modes */
    if (mode->Stereo)
        return DXGI_ERROR_NOT_FOUND;
    if (FAILED(hr = dxgi_output_enum_modes(output, device ? DXGI_FORMAT_UNKNOWN : mode->Format, device, &modes, &mode_count)))
        return hr;
    if (!mode_count)
        return DXGI_ERROR_NOT_FOUND;

    wanted = *mode;
    for (i = 0; i < DXGI_MODE_FIELD_COUNT; ++i)
    {
        if (dxgi_mode_field_specified(i, mode))
            fields[field_count++] = i;
    }
    for (i = 0; i < DXGI_MODE_FIELD_COUNT; ++i)
    {
        if (dxgi_mode_field_specified(i, mode))
            continue;
        dxgi_mode_copy_field(i, &wanted, &desktop);
        fields[field_count++] = i;
    }
    assert(field_count == DXGI_MODE_FIELD_COUNT);

    for (i = 0; i < field_count; ++i)
    {
        best = 0;
        closest = dxgi_mode_distance(fields[i], &modes[0], &wanted);
        for (j = 1; j < mode_count; ++j)
        {
            distance = dxgi_mode_distance(fields[i], &modes[j], &wanted);
            if (distance < closest)
            {
                closest = distance;
                best = j;
            }
        }
        dxgi_mode_copy_field(fields[i], &wanted, &modes[best]);
        for (j = 0, kept = 0; j < mode_count; ++j)
        {
            candidate = modes[j];
            dxgi_mode_copy_field(fields[i], &candidate, &wanted);
            if (!dxgi_mode_compare(&candidate, &modes[j]))
                modes[kept++] = modes[j];
        }
        assert(kept);
        mode_count = kept;
    }

    *closest_match = wanted;
    free(modes);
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
        assert(!output->gamma || !output->gamma->kmt_device);
        free(output->gamma);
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
    return dxgi_output_get_display_mode_list(impl_from_IDXGIOutput6(iface),
            format, flags, mode_count, modes, DXGI_MODE_STRUCT_VERSION_0);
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
        dxgi_mode_desc_from_mode1(closest_match, &out1);
    return hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_WaitForVBlank(IDXGIOutput6 *iface)
{
    return dxgi_wait_wddm_vblank(impl_from_IDXGIOutput6(iface)->device_name);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_TakeOwnership(IDXGIOutput6 *iface, IUnknown *device, BOOL exclusive)
{
    ID3D12Device *d3d12_device;

    (void)iface; (void)exclusive;
    if (device && SUCCEEDED(IUnknown_QueryInterface(device, &IID_ID3D12Device, (void **)&d3d12_device)))
    {
        ID3D12Device_Release(d3d12_device);
        return DXGI_ERROR_INVALID_CALL;
    }
    return S_OK;
}

static void STDMETHODCALLTYPE dxgi_output_ReleaseOwnership(IDXGIOutput6 *iface)
{
    (void)iface;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetGammaControlCapabilities(IDXGIOutput6 *iface,
        DXGI_GAMMA_CONTROL_CAPABILITIES *gamma_caps)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);
    unsigned int i;

    if (!gamma_caps || !ReadAcquire(&output->owned))
        return DXGI_ERROR_INVALID_CALL;

    gamma_caps->ScaleAndOffsetSupported = FALSE;
    gamma_caps->MaxConvertedValue = 1.0f;
    gamma_caps->MinConvertedValue = 0.0f;
    gamma_caps->NumGammaControlPoints = dxgi_wddm_gamma_supported(output->device_name) ? 256 : 0;
    for (i = 0; i < gamma_caps->NumGammaControlPoints; ++i)
        gamma_caps->ControlPointPositions[i] = i / 255.0f;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_SetGammaControl(IDXGIOutput6 *iface,
        const DXGI_GAMMA_CONTROL *gamma_control)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);
    HRESULT hr;

    if (!gamma_control)
        return DXGI_ERROR_INVALID_CALL;

    dxgi_lock();
    if (!output->owned)
    {
        dxgi_unlock();
        return DXGI_ERROR_INVALID_CALL;
    }
    if (!output->gamma && !(output->gamma = calloc(1, sizeof(*output->gamma))))
    {
        dxgi_unlock();
        return E_OUTOFMEMORY;
    }
    output->gamma->control = *gamma_control;
    hr = dxgi_set_wddm_gamma(output->device_name, output->gamma);
    dxgi_unlock();
    return hr == DXGI_ERROR_DEVICE_REMOVED ? S_OK : hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetGammaControl(IDXGIOutput6 *iface,
        DXGI_GAMMA_CONTROL *gamma_control)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6(iface);
    HRESULT hr = DXGI_ERROR_INVALID_CALL;

    if (!gamma_control)
        return DXGI_ERROR_INVALID_CALL;

    dxgi_lock();
    if (output->owned && output->gamma)
    {
        *gamma_control = output->gamma->control;
        hr = S_OK;
    }
    dxgi_unlock();
    return hr;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_SetDisplaySurface(IDXGIOutput6 *iface, IDXGISurface *surface)
{
    (void)iface; (void)surface;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetDisplaySurfaceData(IDXGIOutput6 *iface, IDXGISurface *surface)
{
    if (!surface || !ReadAcquire(&impl_from_IDXGIOutput6(iface)->owned))
        return DXGI_ERROR_INVALID_CALL;
    /* TODO: copy the displayed surface */
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetFrameStatistics(IDXGIOutput6 *iface, DXGI_FRAME_STATISTICS *stats)
{
    if (!stats || !ReadAcquire(&impl_from_IDXGIOutput6(iface)->owned))
        return DXGI_ERROR_INVALID_CALL;
    /* TODO: statistics of the owning swap chain */
    memset(stats, 0, sizeof(*stats));
    return DXGI_ERROR_FRAME_STATISTICS_DISJOINT;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetDisplayModeList1(IDXGIOutput6 *iface,
        DXGI_FORMAT format, UINT flags, UINT *mode_count, DXGI_MODE_DESC1 *modes)
{
    return dxgi_output_get_display_mode_list(impl_from_IDXGIOutput6(iface),
            format, flags, mode_count, modes, DXGI_MODE_STRUCT_VERSION_1);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_FindClosestMatchingMode1(IDXGIOutput6 *iface,
        const DXGI_MODE_DESC1 *mode, DXGI_MODE_DESC1 *closest_match, IUnknown *device)
{
    return dxgi_output_match_mode1(impl_from_IDXGIOutput6(iface), mode, closest_match, device);
}

static HRESULT STDMETHODCALLTYPE dxgi_output_GetDisplaySurfaceData1(IDXGIOutput6 *iface, IDXGIResource *resource)
{
    if (!resource || !ReadAcquire(&impl_from_IDXGIOutput6(iface)->owned))
        return DXGI_ERROR_INVALID_CALL;
    /* TODO: copy the displayed surface */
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
    IDXGIDevice *dxgi_device;
    HRESULT hr;

    (void)iface; (void)format; (void)color_space;
    if (!device || !flags)
        return E_INVALIDARG;
    *flags = 0;
    if (FAILED(hr = IUnknown_QueryInterface(device, &IID_IDXGIDevice, (void **)&dxgi_device)))
        return hr;
    IDXGIDevice_Release(dxgi_device);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE dxgi_output_DuplicateOutput1(IDXGIOutput6 *iface,
        IUnknown *device, UINT flags, UINT format_count, const DXGI_FORMAT *formats,
        IDXGIOutputDuplication **output_duplication)
{
    UINT i;

    /* TODO: refuse callers that are not per-monitor DPI aware */
    if (!device || !output_duplication || (flags & ~DXGI_OUTDUPL_COMPOSITED_UI_CAPTURE_ONLY) || !format_count || !formats)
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
    (void)iface;
    if (!flags)
        return E_INVALIDARG;
    *flags = 0;
    return S_OK;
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

void WINAPI RosDxgiSetOutputOwned(IDXGIOutput *iface, BOOL owned)
{
    struct dxgi_output *output = impl_from_IDXGIOutput6((IDXGIOutput6 *)iface);

    if (!iface || output->IDXGIOutput6_iface.lpVtbl != &dxgi_output_vtbl)
        return;

    dxgi_lock();
    if (!owned && output->gamma)
        dxgi_reset_wddm_gamma(output->gamma);
    WriteRelease(&output->owned, !!owned);
    dxgi_unlock();
}

HRESULT dxgi_output_create_wddm(struct dxgi_adapter *adapter, const WCHAR *device_name,
        struct dxgi_output **output)
{
    struct dxgi_output *obj;
    DXGI_OUTPUT_DESC desc;

    if (!device_name || !output)
        return E_INVALIDARG;
    if (!(obj = calloc(1, sizeof(*obj))))
        return E_OUTOFMEMORY;

    obj->IDXGIOutput6_iface.lpVtbl = &dxgi_output_vtbl;
    obj->refcount = 1;
    lstrcpynW(obj->device_name, device_name, ARRAY_SIZE(obj->device_name));
    lstrcpynW(obj->attached_desc.DeviceName, device_name, ARRAY_SIZE(obj->attached_desc.DeviceName));
    obj->attached_desc.Rotation = DXGI_MODE_ROTATION_IDENTITY;
    if (SUCCEEDED(dxgi_query_output_desc(obj, &desc)))
        obj->attached_desc = desc;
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
