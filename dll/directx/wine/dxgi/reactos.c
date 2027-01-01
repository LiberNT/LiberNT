/* ReactOS-specific DXGI integration. */

#ifdef __LIBERNT__

#define WIN32_NO_STATUS
#include "dxgi_private.h"

#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <d3dkmthk.h>
#include <libernt/rddm/rxgkadvcolor.h>

#ifndef NT_SUCCESS
#define NT_SUCCESS(status) ((NTSTATUS)(status) >= 0)
#endif

WINE_DEFAULT_DEBUG_CHANNEL(dxgi);

static BOOL dxgi_luid_equal(const LUID *a, const LUID *b)
{
    return a->LowPart == b->LowPart && a->HighPart == b->HighPart;
}

static BOOL dxgi_get_wddm_display_owner(const WCHAR *device_name, LUID *owner)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open_adapter;
    D3DKMT_CLOSEADAPTER close_adapter;

    memset(&open_adapter, 0, sizeof(open_adapter));
    lstrcpynW(open_adapter.DeviceName, device_name, ARRAY_SIZE(open_adapter.DeviceName));
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromGdiDisplayName(&open_adapter)))
        return FALSE;
    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    *owner = open_adapter.AdapterLuid;
    return TRUE;
}

static BOOL dxgi_wddm_adapter_is_render_capable(LUID luid, KMTQUERYADAPTERINFOTYPE role)
{
    D3DKMT_OPENADAPTERFROMLUID open_adapter = {0};
    D3DKMT_CLOSEADAPTER close_adapter;
    D3DKMT_QUERYADAPTERINFO query = {0};
    D3DKMT_ADAPTERTYPE type = {0};
    BOOL found;

    open_adapter.AdapterLuid = luid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open_adapter)))
        return FALSE;
    query.hAdapter = open_adapter.hAdapter;
    query.Type = role;
    query.pPrivateDriverData = &type;
    query.PrivateDriverDataSize = sizeof(type);
    found = NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)) && type.RenderSupported;
    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    return found;
}

static BOOL dxgi_get_wddm_first_adapter(struct dxgi_factory *factory, LUID *first)
{
    UINT wined3d_idx;
    BOOL foreign;

    if (!factory->first_adapter_known)
    {
        if (FAILED(dxgi_get_wddm_adapter(factory, 0, dxgi_get_user_gpu_preference(), &wined3d_idx,
                &factory->first_adapter_luid, &foreign)))
            return FALSE;
        factory->first_adapter_known = TRUE;
    }
    *first = factory->first_adapter_luid;
    return TRUE;
}

static BOOL dxgi_wddm_adapter_keeps_outputs(LUID owner, LUID first)
{
    if (dxgi_wddm_adapter_is_render_capable(owner, KMTQAITYPE_ADAPTERTYPE))
        return TRUE;
    return !dxgi_wddm_adapter_is_render_capable(first, KMTQAITYPE_ADAPTERTYPE)
            && dxgi_wddm_adapter_is_render_capable(owner, KMTQAITYPE_ADAPTERTYPE_RENDER);
}

/* The first adapter of the process enumerates the outputs of the adapter that
 * scans out the primary display; that adapter then enumerates none of them. */
static BOOL dxgi_get_wddm_primary_move(struct dxgi_factory *factory, LUID *owner, LUID *first)
{
    DISPLAY_DEVICEW device;
    DWORD i;

    if (!dxgi_get_wddm_first_adapter(factory, first))
        return FALSE;

    memset(&device, 0, sizeof(device));
    device.cb = sizeof(device);
    for (i = 0; EnumDisplayDevicesW(NULL, i, &device, 0); ++i)
    {
        if (device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE)
            break;
    }
    if (!(device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) || !dxgi_get_wddm_display_owner(device.DeviceName, owner))
        return FALSE;
    return !dxgi_luid_equal(owner, first);
}

struct dxgi_display_place
{
    const WCHAR *device_name;
    POINT position;
    BOOL has_monitor;
    BOOL covered;
};

static BOOL CALLBACK dxgi_display_place_proc(HMONITOR monitor, HDC hdc, LPRECT rect, LPARAM lparam)
{
    struct dxgi_display_place *place = (struct dxgi_display_place *)lparam;
    MONITORINFOEXW info;

    (void)hdc;
    (void)rect;
    memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, (MONITORINFO *)&info))
        return TRUE;
    if (!lstrcmpiW(info.szDevice, place->device_name))
        place->has_monitor = TRUE;
    else if (PtInRect(&info.rcMonitor, place->position))
        place->covered = TRUE;
    return TRUE;
}

/* Displays that duplicate each other share one monitor, named after one of them */
static BOOL dxgi_display_is_duplicate(const WCHAR *device_name)
{
    struct dxgi_display_place place;
    DEVMODEW mode;

    memset(&mode, 0, sizeof(mode));
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsExW(device_name, ENUM_CURRENT_SETTINGS, &mode, 0))
        return FALSE;
    memset(&place, 0, sizeof(place));
    place.device_name = device_name;
    place.position.x = mode.dmPosition.x;
    place.position.y = mode.dmPosition.y;
    EnumDisplayMonitors(NULL, NULL, dxgi_display_place_proc, (LPARAM)&place);
    return place.covered && !place.has_monitor;
}

HRESULT dxgi_get_wddm_output_device_name(struct dxgi_factory *factory, const LUID *luid,
        UINT output_idx, WCHAR device_name[CCHDEVICENAME])
{
    LUID primary_owner, first, owner;
    DISPLAY_DEVICEW device;
    BOOL have_first, move;
    DWORD i;

    if (!luid || !device_name)
        return E_INVALIDARG;
    device_name[0] = 0;
    have_first = dxgi_get_wddm_first_adapter(factory, &first);
    move = have_first && dxgi_get_wddm_primary_move(factory, &primary_owner, &first);

    memset(&device, 0, sizeof(device));
    device.cb = sizeof(device);
    for (i = 0; EnumDisplayDevicesW(NULL, i, &device, 0); ++i)
    {
        if (!(device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
                || !dxgi_get_wddm_display_owner(device.DeviceName, &owner)
                || dxgi_display_is_duplicate(device.DeviceName))
        {
            memset(&device, 0, sizeof(device));
            device.cb = sizeof(device);
            continue;
        }
        if (have_first && (!dxgi_wddm_adapter_keeps_outputs(owner, first)
                || (move && dxgi_luid_equal(&owner, &primary_owner))))
            owner = first;
        if (dxgi_luid_equal(&owner, luid))
        {
            if (!output_idx--)
            {
                lstrcpynW(device_name, device.DeviceName, CCHDEVICENAME);
                return S_OK;
            }
        }
        memset(&device, 0, sizeof(device));
        device.cb = sizeof(device);
    }
    return DXGI_ERROR_NOT_FOUND;
}

static BOOL dxgi_get_wddm_display_state(const WCHAR *device_name, DWORD *state)
{
    DISPLAY_DEVICEW device;
    DWORD i;

    memset(&device, 0, sizeof(device));
    device.cb = sizeof(device);
    for (i = 0; EnumDisplayDevicesW(NULL, i, &device, 0); ++i)
    {
        if (!lstrcmpiW(device.DeviceName, device_name))
        {
            *state = device.StateFlags;
            return TRUE;
        }
        memset(&device, 0, sizeof(device));
        device.cb = sizeof(device);
    }
    return FALSE;
}

BOOL dxgi_wddm_display_is_detached(const WCHAR *device_name)
{
    DWORD state;

    return dxgi_get_wddm_display_state(device_name, &state) && !(state & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP);
}

BOOL dxgi_wddm_display_is_primary(const WCHAR *device_name)
{
    DWORD state;

    return dxgi_get_wddm_display_state(device_name, &state) && (state & DISPLAY_DEVICE_PRIMARY_DEVICE);
}

HRESULT dxgi_wait_wddm_vblank(const WCHAR *device_name)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open_adapter = {0};
    D3DKMT_WAITFORVERTICALBLANKEVENT wait_vblank = {0};
    D3DKMT_CLOSEADAPTER close_adapter = {0};
    NTSTATUS status;

    if (!device_name || !device_name[0])
        return DXGI_ERROR_INVALID_CALL;
    lstrcpynW(open_adapter.DeviceName, device_name, ARRAY_SIZE(open_adapter.DeviceName));
    status = D3DKMTOpenAdapterFromGdiDisplayName(&open_adapter);
    if (!NT_SUCCESS(status))
        return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
    wait_vblank.hAdapter = open_adapter.hAdapter;
    wait_vblank.VidPnSourceId = open_adapter.VidPnSourceId;
    status = D3DKMTWaitForVerticalBlankEvent(&wait_vblank);
    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    return NT_SUCCESS(status) ? S_OK : DXGI_ERROR_DEVICE_REMOVED;
}

BOOL dxgi_wddm_gamma_supported(const WCHAR *device_name)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open_adapter = {0};
    D3DKMT_QUERYADAPTERINFO query = {0};
    D3DKMT_CLOSEADAPTER close_adapter;
    D3DKMT_WDDM_1_2_CAPS caps = {{0}};
    NTSTATUS status;

    lstrcpynW(open_adapter.DeviceName, device_name, ARRAY_SIZE(open_adapter.DeviceName));
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromGdiDisplayName(&open_adapter)))
        return FALSE;
    query.hAdapter = open_adapter.hAdapter;
    query.Type = KMTQAITYPE_WDDM_1_2_CAPS;
    query.pPrivateDriverData = &caps;
    query.PrivateDriverDataSize = sizeof(caps);
    status = D3DKMTQueryAdapterInfo(&query);
    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    return NT_SUCCESS(status) && caps.SupportGammaRamp;
}

static USHORT uint16_from_float(float f)
{
    f *= 65535.0f;
    if (!(f > 0.0f)) f = 0.0f;
    else if (f > 65535.0f) f = 65535.0f;
    return (USHORT)(f + 0.5f);
}

void dxgi_reset_wddm_gamma(struct dxgi_output_gamma *gamma)
{
    D3DKMT_DESTROYDEVICE destroy_device = {0};
    D3DKMT_CLOSEADAPTER close_adapter;

    assert(gamma->kmt_adapter || !gamma->kmt_device);
    if (gamma->kmt_device)
    {
        destroy_device.hDevice = gamma->kmt_device;
        D3DKMTDestroyDevice(&destroy_device);
    }
    if (gamma->kmt_adapter)
    {
        close_adapter.hAdapter = gamma->kmt_adapter;
        D3DKMTCloseAdapter(&close_adapter);
    }
    gamma->kmt_device = gamma->kmt_adapter = 0;
}

/* The kernel drops the ramp with the device that set it. */
HRESULT dxgi_set_wddm_gamma(const WCHAR *device_name, struct dxgi_output_gamma *gamma)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open_adapter = {0};
    D3DKMT_CREATEDEVICE create_device = {0};
    D3DKMT_SETGAMMARAMP set_ramp = {0};
    D3DDDI_GAMMA_RAMP_RGB256x3x16 ramp;
    DXGI_GAMMA_CONTROL control;
    unsigned int i;
    NTSTATUS status;

    if (!gamma->kmt_device)
    {
        lstrcpynW(open_adapter.DeviceName, device_name, ARRAY_SIZE(open_adapter.DeviceName));
        if (!NT_SUCCESS(D3DKMTOpenAdapterFromGdiDisplayName(&open_adapter)))
            return E_FAIL;
        gamma->kmt_adapter = open_adapter.hAdapter;
        gamma->source_id = open_adapter.VidPnSourceId;
        create_device.hAdapter = open_adapter.hAdapter;
        if (!NT_SUCCESS(D3DKMTCreateDevice(&create_device)))
        {
            dxgi_reset_wddm_gamma(gamma);
            return E_FAIL;
        }
        gamma->kmt_device = create_device.hDevice;
    }

    set_ramp.hDevice = gamma->kmt_device;
    set_ramp.VidPnSourceId = gamma->source_id;
    if (dxgi_wddm_gamma_supported(device_name))
    {
        for (i = 0; i < ARRAY_SIZE(ramp.Red); ++i)
        {
            ramp.Red[i] = uint16_from_float(gamma->control.GammaCurve[i].Red);
            ramp.Green[i] = uint16_from_float(gamma->control.GammaCurve[i].Green);
            ramp.Blue[i] = uint16_from_float(gamma->control.GammaCurve[i].Blue);
        }
        set_ramp.Type = D3DDDI_GAMMARAMP_RGB256x3x16;
        set_ramp.pGammaRampRgb256x3x16 = &ramp;
        set_ramp.Size = sizeof(ramp);
    }
    else
    {
        C_ASSERT(sizeof(control) == sizeof(D3DDDI_GAMMA_RAMP_DXGI_1));
        control = gamma->control;
        control.Scale.Red = control.Scale.Green = control.Scale.Blue = 1.0f;
        control.Offset.Red = control.Offset.Green = control.Offset.Blue = 0.0f;
        set_ramp.Type = D3DDDI_GAMMARAMP_DXGI_1;
        set_ramp.pGammaRampDXGI1 = (D3DDDI_GAMMA_RAMP_DXGI_1 *)&control;
        set_ramp.Size = sizeof(control);
    }
    status = D3DKMTSetGammaRamp(&set_ramp);

    switch (status)
    {
        case STATUS_GRAPHICS_SOURCE_NOT_IN_TOPOLOGY:
            return DXGI_STATUS_MODE_CHANGED;
        case STATUS_DEVICE_REMOVED:
            return DXGI_ERROR_DEVICE_REMOVED;
        default:
            return NT_SUCCESS(status) ? S_OK : E_FAIL;
    }
}

LONG dxgi_open_wddm_adapter(LUID luid)
{
    D3DKMT_OPENADAPTERFROMLUID open_adapter = {0};

    open_adapter.AdapterLuid = luid;
    return NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open_adapter)) ? (LONG)open_adapter.hAdapter : 0;
}

void dxgi_close_wddm_adapter(LONG kmt_adapter)
{
    D3DKMT_CLOSEADAPTER close_adapter;

    close_adapter.hAdapter = (D3DKMT_HANDLE)kmt_adapter;
    D3DKMTCloseAdapter(&close_adapter);
}

HRESULT dxgi_query_wddm_video_memory_info(LONG kmt_adapter, UINT node_index, DXGI_MEMORY_SEGMENT_GROUP segment_group,
        DXGI_QUERY_VIDEO_MEMORY_INFO *info)
{
    D3DKMT_QUERYVIDEOMEMORYINFO query = {0};
    NTSTATUS status;

    query.hAdapter = (D3DKMT_HANDLE)kmt_adapter;
    query.PhysicalAdapterIndex = node_index;
    query.MemorySegmentGroup = (D3DKMT_MEMORY_SEGMENT_GROUP)segment_group;
    status = D3DKMTQueryVideoMemoryInfo(&query);
    if (!NT_SUCCESS(status))
    {
        WARN("Failed to query video memory info, status %#lx.\n", status);
        return status == STATUS_INVALID_PARAMETER ? E_INVALIDARG : E_FAIL;
    }
    info->Budget = query.Budget;
    info->CurrentUsage = query.CurrentUsage;
    info->AvailableForReservation = query.AvailableForReservation;
    info->CurrentReservation = query.CurrentReservation;
    return S_OK;
}

HRESULT dxgi_set_wddm_video_memory_reservation(LONG kmt_adapter, UINT node_index,
        DXGI_MEMORY_SEGMENT_GROUP segment_group, UINT64 reservation)
{
    D3DKMT_CHANGEVIDEOMEMORYRESERVATION change = {0};
    NTSTATUS status;

    change.hAdapter = (D3DKMT_HANDLE)kmt_adapter;
    change.PhysicalAdapterIndex = node_index;
    change.MemorySegmentGroup = (D3DKMT_MEMORY_SEGMENT_GROUP)segment_group;
    change.Reservation = reservation;
    status = D3DKMTChangeVideoMemoryReservation(&change);
    if (NT_SUCCESS(status))
        return S_OK;
    WARN("Failed to change the video memory reservation, status %#lx.\n", status);
    return status == STATUS_INVALID_PARAMETER ? E_INVALIDARG : E_FAIL;
}

static BOOL dxgi_display_uses_renderer(D3DKMT_HANDLE display, D3DKMT_HANDLE renderer)
{
    D3DKMT_QUERYADAPTERINFO query = {0};
    GUID partner, guid;

    query.hAdapter = display;
    query.Type = KMTQAITYPE_ADAPTERGUID_RENDER;
    query.pPrivateDriverData = &partner;
    query.PrivateDriverDataSize = sizeof(partner);
    if (!NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)))
        return FALSE;
    query.hAdapter = renderer;
    query.Type = KMTQAITYPE_ADAPTERGUID;
    query.pPrivateDriverData = &guid;
    return NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)) && IsEqualGUID(&partner, &guid);
}

HRESULT dxgi_get_shared_resource_luid(HANDLE resource, LUID *luid)
{
    D3DKMT_GETSHAREDRESOURCEADAPTERLUID query = {0};

    /* Both kinds of shared handle arrive here and nothing in the value tells them apart. */
    query.hGlobalShare = (D3DKMT_HANDLE)(ULONG_PTR)resource;
    if (!NT_SUCCESS(D3DKMTGetSharedResourceAdapterLuid(&query)))
    {
        memset(&query, 0, sizeof(query));
        query.hNtHandle = resource;
        if (!NT_SUCCESS(D3DKMTGetSharedResourceAdapterLuid(&query)))
            return DXGI_SHARED_RESOURCE_UNKNOWN;
    }
    *luid = query.AdapterLuid;
    return S_OK;
}

BOOL dxgi_wddm_adapter_supports_mpo(LUID luid)
{
    D3DKMT_OPENADAPTERFROMLUID open_adapter = {0};
    D3DKMT_MULTIPLANEOVERLAY_SUPPORT support = {0};
    D3DKMT_QUERYADAPTERINFO query = {0};
    D3DKMT_CLOSEADAPTER close_adapter;
    NTSTATUS status;

    open_adapter.AdapterLuid = luid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open_adapter)))
        return FALSE;
    query.hAdapter = open_adapter.hAdapter;
    query.Type = KMTQAITYPE_MULTIPLANEOVERLAY_SUPPORT;
    query.pPrivateDriverData = &support;
    query.PrivateDriverDataSize = sizeof(support);
    status = D3DKMTQueryAdapterInfo(&query);
    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    return NT_SUCCESS(status) && support.Supported;
}

static UINT dxgi_preemption_granularity(UINT kernel)
{
    /* The kernel counts the granularities in hundreds from the DMA buffer boundary, DXGI from zero. */
    return kernel >= 200 && kernel <= 500 && !(kernel % 100) ? kernel / 100 - 1 : 0;
}

static BOOL dxgi_query_render_version(D3DKMT_HANDLE adapter, D3DKMT_DRIVERVERSION *version)
{
    D3DKMT_QUERYADAPTERINFO query = {0};

    query.hAdapter = adapter;
    query.Type = KMTQAITYPE_DRIVERVERSION_RENDER;
    query.pPrivateDriverData = version;
    query.PrivateDriverDataSize = sizeof(*version);
    return NT_SUCCESS(D3DKMTQueryAdapterInfo(&query));
}

/* Every entry holds an adapter handle that the caller closes. */
static D3DKMT_ADAPTERINFO *dxgi_enum_wddm_adapters(UINT *count)
{
    D3DKMT_ENUMADAPTERS2 enum_adapters = {0};
    D3DKMT_ADAPTERINFO *adapters;

    if (!NT_SUCCESS(D3DKMTEnumAdapters2(&enum_adapters)) || !enum_adapters.NumAdapters)
        return NULL;
    if (!(adapters = calloc(enum_adapters.NumAdapters, sizeof(*adapters))))
        return NULL;
    enum_adapters.pAdapters = adapters;
    if (!NT_SUCCESS(D3DKMTEnumAdapters2(&enum_adapters)))
    {
        free(adapters);
        return NULL;
    }
    *count = enum_adapters.NumAdapters;
    return adapters;
}

/* Adapters driven by older models synchronize with monitored fence ones through non-monitored fences, so every adapter
 * of a system mixing both announces them. */
BOOL dxgi_wddm_adapters_mix_fences(void)
{
    BOOL monitored = FALSE, older = FALSE;
    D3DKMT_ADAPTERINFO *adapters;
    D3DKMT_DRIVERVERSION version;
    D3DKMT_CLOSEADAPTER close_adapter;
    UINT count, i;

    if (!(adapters = dxgi_enum_wddm_adapters(&count)))
        return FALSE;
    for (i = 0; i < count; ++i)
    {
        if (dxgi_query_render_version(adapters[i].hAdapter, &version))
        {
            if (version >= KMT_DRIVERVERSION_WDDM_2_0)
                monitored = TRUE;
            else
                older = TRUE;
        }
        close_adapter.hAdapter = adapters[i].hAdapter;
        D3DKMTCloseAdapter(&close_adapter);
    }
    free(adapters);
    return monitored && older;
}

HRESULT dxgi_get_wddm_adapter_desc(LUID luid, DXGI_ADAPTER_DESC3 *desc)
{
    D3DKMT_OPENADAPTERFROMLUID open_adapter = {0};
    D3DKMT_CLOSEADAPTER close_adapter;
    D3DKMT_QUERYADAPTERINFO query = {0};
    D3DKMT_QUERY_DEVICE_IDS ids = {0};
    D3DKMT_ADAPTERREGISTRYINFO registry = {0};
    D3DKMT_DRIVER_DESCRIPTION *driver_desc;
    BOOL have_description = FALSE;
    D3DKMT_SEGMENTSIZEINFO segments = {0};
    D3DKMT_ADAPTERTYPE type = {0};
    D3DKMT_WDDM_1_2_CAPS caps = {{0}};
    D3DKMT_DRIVERVERSION version;
    HRESULT hr = E_FAIL;

    open_adapter.AdapterLuid = luid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open_adapter)))
        return E_FAIL;
    query.hAdapter = open_adapter.hAdapter;
    query.Type = KMTQAITYPE_ADAPTERTYPE;
    query.pPrivateDriverData = &type;
    query.PrivateDriverDataSize = sizeof(type);
    if (!NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)))
        goto done;
    query.Type = KMTQAITYPE_PHYSICALADAPTERDEVICEIDS;
    query.pPrivateDriverData = &ids;
    query.PrivateDriverDataSize = sizeof(ids);
    if (NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)))
    {
        desc->VendorId = ids.DeviceIds.VendorID;
        desc->DeviceId = ids.DeviceIds.DeviceID;
        desc->SubSysId = ids.DeviceIds.SubVendorID | (ids.DeviceIds.SubSystemID << 16);
        desc->Revision = ids.DeviceIds.RevisionID;
    }
    else if (type.SoftwareDevice)
    {
        desc->VendorId = 0x1414;
        desc->DeviceId = 0x008c;
        desc->SubSysId = 0;
        desc->Revision = 0;
    }
    desc->Flags = type.SoftwareDevice ? DXGI_ADAPTER_FLAG3_SOFTWARE : DXGI_ADAPTER_FLAG3_NONE;
    if (type.ACGSupported)
        desc->Flags |= DXGI_ADAPTER_FLAG3_ACG_COMPATIBLE;
    if (dxgi_query_render_version(open_adapter.hAdapter, &version))
    {
        if (version >= KMT_DRIVERVERSION_WDDM_2_0)
            desc->Flags |= DXGI_ADAPTER_FLAG3_SUPPORT_MONITORED_FENCES;
        if (version >= KMT_DRIVERVERSION_WDDM_1_3)
            desc->Flags |= DXGI_ADAPTER_FLAG3_KEYED_MUTEX_CONFORMANCE;
    }
    query.Type = KMTQAITYPE_WDDM_1_2_CAPS;
    query.pPrivateDriverData = &caps;
    query.PrivateDriverDataSize = sizeof(caps);
    if (NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)))
    {
        desc->GraphicsPreemptionGranularity = dxgi_preemption_granularity(caps.PreemptionCaps.GraphicsPreemptionGranularity);
        desc->ComputePreemptionGranularity = dxgi_preemption_granularity(caps.PreemptionCaps.ComputePreemptionGranularity);
    }
    if ((driver_desc = calloc(1, sizeof(*driver_desc))))
    {
        query.Type = KMTQAITYPE_DRIVER_DESCRIPTION;
        query.pPrivateDriverData = driver_desc;
        query.PrivateDriverDataSize = sizeof(*driver_desc);
        if (NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)) && driver_desc->DriverDescription[0])
        {
            lstrcpynW(desc->Description, driver_desc->DriverDescription, ARRAY_SIZE(desc->Description));
            have_description = TRUE;
        }
        free(driver_desc);
    }
    query.Type = KMTQAITYPE_ADAPTERREGISTRYINFO;
    query.pPrivateDriverData = &registry;
    query.PrivateDriverDataSize = sizeof(registry);
    if (!have_description && NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)) && registry.AdapterString[0])
        lstrcpynW(desc->Description, registry.AdapterString, ARRAY_SIZE(desc->Description));
    query.Type = KMTQAITYPE_GETSEGMENTSIZE;
    query.pPrivateDriverData = &segments;
    query.PrivateDriverDataSize = sizeof(segments);
    if (NT_SUCCESS(D3DKMTQueryAdapterInfo(&query))
            && (segments.DedicatedVideoMemorySize || segments.DedicatedSystemMemorySize
            || segments.SharedSystemMemorySize))
    {
        desc->DedicatedVideoMemory = segments.DedicatedVideoMemorySize;
        desc->DedicatedSystemMemory = segments.DedicatedSystemMemorySize;
        desc->SharedSystemMemory = segments.SharedSystemMemorySize;
    }
    /* Windows 11 pairs an adapter that displays but cannot render (and is not an indirect display) with the WARP
     * render-only adapter (DxgkpGetPairingAdapters), and DXGI describes it as that renderer: "Microsoft Basic Render
     * Driver" 1414:008c with the display adapter's LUID and outputs, whoever wrote its display-only driver. */
    if (type.SoftwareDevice || (type.DisplaySupported && !type.RenderSupported && !type.IndirectDisplayDevice))
    {
        desc->VendorId = 0x1414;
        desc->DeviceId = 0x008c;
        desc->SubSysId = 0;
        desc->Revision = 0;
        desc->DedicatedVideoMemory = 0;
        desc->DedicatedSystemMemory = 0;
        lstrcpynW(desc->Description, L"Microsoft Basic Render Driver", ARRAY_SIZE(desc->Description));
    }
    hr = S_OK;
done:
    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    return hr;
}

BOOL dxgi_wddm_adapter_is_render_only_software(LUID luid)
{
    D3DKMT_OPENADAPTERFROMLUID open_adapter = {0};
    D3DKMT_CLOSEADAPTER close_adapter;
    D3DKMT_QUERYADAPTERINFO query = {0};
    D3DKMT_ADAPTERTYPE type = {0};
    BOOL found;

    open_adapter.AdapterLuid = luid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open_adapter)))
        return FALSE;
    query.hAdapter = open_adapter.hAdapter;
    query.Type = KMTQAITYPE_ADAPTERTYPE;
    query.pPrivateDriverData = &type;
    query.PrivateDriverDataSize = sizeof(type);
    found = NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)) && type.RenderSupported && type.SoftwareDevice &&
            !type.DisplaySupported;
    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    return found;
}

BOOL dxgi_wddm_adapter_is_software_render(LUID luid)
{
    D3DKMT_OPENADAPTERFROMLUID open_adapter = {0};
    D3DKMT_CLOSEADAPTER close_adapter;
    D3DKMT_QUERYADAPTERINFO query = {0};
    D3DKMT_ADAPTERTYPE type = {0};
    BOOL found;

    open_adapter.AdapterLuid = luid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open_adapter)))
        return FALSE;
    query.hAdapter = open_adapter.hAdapter;
    query.Type = KMTQAITYPE_ADAPTERTYPE;
    query.pPrivateDriverData = &type;
    query.PrivateDriverDataSize = sizeof(type);
    found = NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)) && type.RenderSupported && type.SoftwareDevice;
    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    return found;
}

BOOL dxgi_wddm_adapter_has_d3d11_umd(LUID luid)
{
    static const KMTUMDVERSION versions[] = {KMTUMDVERSION_DX11, KMTUMDVERSION_DX10};
    D3DKMT_OPENADAPTERFROMLUID open_adapter = {0};
    D3DKMT_CLOSEADAPTER close_adapter;
    BOOL found = FALSE;
    unsigned int i;

    open_adapter.AdapterLuid = luid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open_adapter)))
        return FALSE;
    for (i = 0; i < ARRAY_SIZE(versions) && !found; ++i)
    {
        D3DKMT_QUERYADAPTERINFO query = {0};
        D3DKMT_UMDFILENAMEINFO name = {0};

        name.Version = versions[i];
        query.hAdapter = open_adapter.hAdapter;
        query.Type = KMTQAITYPE_UMDRIVERNAME;
        query.pPrivateDriverData = &name;
        query.PrivateDriverDataSize = sizeof(name);
        found = NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)) && name.UmdFileName[0];
    }
    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    return found;
}

HRESULT dxgi_get_wddm_umd_version(LUID luid, LARGE_INTEGER *version)
{
    D3DKMT_OPENADAPTERFROMLUID open_adapter = {0};
    D3DKMT_CLOSEADAPTER close_adapter;
    D3DKMT_QUERYADAPTERINFO query = {0};
    D3DKMT_UMD_DRIVER_VERSION umd = {0};
    NTSTATUS status;

    open_adapter.AdapterLuid = luid;
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromLuid(&open_adapter)))
        return E_FAIL;
    query.hAdapter = open_adapter.hAdapter;
    query.Type = KMTQAITYPE_UMD_DRIVER_VERSION;
    query.pPrivateDriverData = &umd;
    query.PrivateDriverDataSize = sizeof(umd);
    status = D3DKMTQueryAdapterInfo(&query);
    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    if (!NT_SUCCESS(status))
        return E_FAIL;
    *version = umd.DriverVersion;
    return S_OK;
}

BOOL dxgi_wddm_adapters_have_d3d11_umd(void)
{
    D3DKMT_ADAPTERINFO *adapters;
    D3DKMT_CLOSEADAPTER close_adapter;
    BOOL result;
    UINT count, i;

    if (!(adapters = dxgi_enum_wddm_adapters(&count)))
        return FALSE;
    result = count != 0;
    for (i = 0; i < count; ++i)
    {
        if (!dxgi_wddm_adapter_has_d3d11_umd(adapters[i].AdapterLuid))
            result = FALSE;
        close_adapter.hAdapter = adapters[i].hAdapter;
        D3DKMTCloseAdapter(&close_adapter);
    }
    free(adapters);
    return result;
}

DXGI_GPU_PREFERENCE dxgi_get_user_gpu_preference(void)
{
    WCHAR path[MAX_PATH], setting[256];
    DWORD size = sizeof(setting) - sizeof(WCHAR), type = 0, length;
    const WCHAR *value;
    HKEY key;
    LONG ret;

    length = GetModuleFileNameW(NULL, path, ARRAY_SIZE(path));
    if (!length || length >= ARRAY_SIZE(path))
        return DXGI_GPU_PREFERENCE_UNSPECIFIED;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\DirectX\\UserGpuPreferences", 0,
            KEY_QUERY_VALUE, &key))
        return DXGI_GPU_PREFERENCE_UNSPECIFIED;
    memset(setting, 0, sizeof(setting));
    ret = RegQueryValueExW(key, path, NULL, &type, (BYTE *)setting, &size);
    RegCloseKey(key);
    if (ret || type != REG_SZ || !(value = wcsstr(setting, L"GpuPreference=")))
        return DXGI_GPU_PREFERENCE_UNSPECIFIED;
    switch (value[14])
    {
        case '1': return DXGI_GPU_PREFERENCE_MINIMUM_POWER;
        case '2': return DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE;
        default: return DXGI_GPU_PREFERENCE_UNSPECIFIED;
    }
}

enum dxgi_wddm_output_class
{
    DXGI_WDDM_OUTPUTS_PRIMARY,
    DXGI_WDDM_OUTPUTS_OTHER,
    DXGI_WDDM_OUTPUTS_NONE,
};

struct dxgi_wddm_candidate
{
    unsigned int index;
    enum dxgi_wddm_output_class outputs;
    unsigned int priority;
    BOOL integrated;
    BOOL display_only;
    ULONGLONG dedicated_memory;
};

static void dxgi_classify_wddm_outputs(const D3DKMT_ADAPTERINFO *adapters, struct dxgi_wddm_candidate *candidates,
        unsigned int count)
{
    enum dxgi_wddm_output_class output_class;
    DISPLAY_DEVICEW device;
    unsigned int i;
    LUID owner;
    DWORD d;

    for (i = 0; i < count; ++i)
        candidates[i].outputs = DXGI_WDDM_OUTPUTS_NONE;
    memset(&device, 0, sizeof(device));
    device.cb = sizeof(device);
    for (d = 0; EnumDisplayDevicesW(NULL, d, &device, 0); ++d)
    {
        if (!(device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)
                || !dxgi_get_wddm_display_owner(device.DeviceName, &owner))
            continue;
        output_class = (device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) ? DXGI_WDDM_OUTPUTS_PRIMARY
                : DXGI_WDDM_OUTPUTS_OTHER;
        for (i = 0; i < count; ++i)
        {
            if (dxgi_luid_equal(&adapters[candidates[i].index].AdapterLuid, &owner)
                    && output_class < candidates[i].outputs)
                candidates[i].outputs = output_class;
        }
    }
}

static BOOL dxgi_describe_wddm_candidate(const D3DKMT_ADAPTERINFO *adapter, struct dxgi_wddm_candidate *candidate)
{
    D3DKMT_QUERYADAPTERINFO query = {0};
    D3DKMT_SEGMENTSIZEINFO segments = {0};
    D3DKMT_ADAPTERTYPE type = {0};
    BOOL render_supported = FALSE;

    candidate->priority = 2;
    query.hAdapter = adapter->hAdapter;
    query.Type = KMTQAITYPE_ADAPTERTYPE;
    query.pPrivateDriverData = &type;
    query.PrivateDriverDataSize = sizeof(type);
    if (NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)))
    {
        candidate->integrated = type.HybridIntegrated;
        render_supported = type.RenderSupported;
        if (render_supported)
            candidate->priority = type.SoftwareDevice ? 1 : 0;
        candidate->display_only = type.DisplaySupported && !type.RenderSupported && !type.IndirectDisplayDevice;
    }
    query.Type = KMTQAITYPE_GETSEGMENTSIZE;
    query.pPrivateDriverData = &segments;
    query.PrivateDriverDataSize = sizeof(segments);
    if (NT_SUCCESS(D3DKMTQueryAdapterInfo(&query)))
        candidate->dedicated_memory = segments.DedicatedVideoMemorySize;
    return render_supported;
}

static BOOL dxgi_wddm_candidate_precedes(const struct dxgi_wddm_candidate *a, const struct dxgi_wddm_candidate *b,
        DXGI_GPU_PREFERENCE preference)
{
    if (a->priority != b->priority)
        return a->priority < b->priority;
    if (a->priority)
        return a->index < b->index;
    if (preference == DXGI_GPU_PREFERENCE_UNSPECIFIED)
    {
        if (a->outputs != b->outputs)
            return a->outputs < b->outputs;
        return a->index < b->index;
    }
    if (a->integrated != b->integrated)
        return preference == DXGI_GPU_PREFERENCE_MINIMUM_POWER ? a->integrated : b->integrated;
    if (a->dedicated_memory != b->dedicated_memory)
        return preference == DXGI_GPU_PREFERENCE_MINIMUM_POWER ? a->dedicated_memory < b->dedicated_memory
                : a->dedicated_memory > b->dedicated_memory;
    if (a->outputs != b->outputs)
        return a->outputs < b->outputs;
    return a->index < b->index;
}

/* Keep D3DKMT as the authoritative adapter set while returning complete Wine
 * DXGI adapter objects.  Preserve order within capability classes, with
 * hardware render adapters before display-only and software fallbacks. */
HRESULT dxgi_get_wddm_adapter(struct dxgi_factory *factory, UINT wddm_adapter_idx, DXGI_GPU_PREFERENCE preference,
        UINT *wined3d_adapter_idx, LUID *luid, BOOL *foreign)
{
    D3DKMT_ENUMADAPTERS2 enum_adapters = {0};
    struct dxgi_wddm_candidate *candidates = NULL;
    D3DKMT_ADAPTERINFO *adapters;
    unsigned int capacity;
    unsigned int candidate_count = 0;
    unsigned int first_display;
    unsigned int selected_idx;
    unsigned int i, j;
    NTSTATUS status;
    HRESULT hr;

    (void)factory;
    status = D3DKMTEnumAdapters2(&enum_adapters);
    if (!NT_SUCCESS(status))
    {
        WARN("D3DKMTEnumAdapters2 count query failed, status %#lx.\n", status);
        return DXGI_ERROR_NOT_FOUND;
    }

    if (wddm_adapter_idx >= enum_adapters.NumAdapters)
        return DXGI_ERROR_NOT_FOUND;

    capacity = enum_adapters.NumAdapters;
    if (!(adapters = calloc(capacity, sizeof(*adapters))))
        return E_OUTOFMEMORY;

    enum_adapters.pAdapters = adapters;
    status = D3DKMTEnumAdapters2(&enum_adapters);
    if (!NT_SUCCESS(status))
    {
        WARN("D3DKMTEnumAdapters2 enumeration failed, status %#lx.\n", status);
        hr = DXGI_ERROR_NOT_FOUND;
        goto done;
    }

    if (enum_adapters.NumAdapters > capacity || wddm_adapter_idx >= enum_adapters.NumAdapters)
    {
        hr = DXGI_ERROR_NOT_FOUND;
        goto done;
    }

    if (!(candidates = calloc(enum_adapters.NumAdapters, sizeof(*candidates))))
    {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    first_display = enum_adapters.NumAdapters;
    for (i = 0; i < enum_adapters.NumAdapters; ++i)
    {
        struct dxgi_wddm_candidate candidate = {0};

        candidate.index = i;
        if (dxgi_describe_wddm_candidate(&adapters[i], &candidate))
            candidates[candidate_count++] = candidate;
        else if (candidate.display_only)
            candidates[--first_display] = candidate;
    }
    if (candidate_count == 1 && candidates[0].priority == 1)
    {
        D3DKMT_HANDLE renderer = adapters[candidates[0].index].hAdapter;

        for (i = first_display; i < enum_adapters.NumAdapters; ++i)
        {
            if (!dxgi_display_uses_renderer(adapters[candidates[i].index].hAdapter, renderer))
                continue;
            candidates[candidate_count] = candidates[i];
            candidates[candidate_count++].priority = 0;
        }
    }
    if (!candidate_count)
    {
        for (i = 0; i < enum_adapters.NumAdapters; ++i)
        {
            candidates[i].index = i;
            dxgi_describe_wddm_candidate(&adapters[i], &candidates[i]);
        }
        candidate_count = enum_adapters.NumAdapters;
    }
    if (wddm_adapter_idx >= candidate_count)
    {
        hr = DXGI_ERROR_NOT_FOUND;
        goto done;
    }
    dxgi_classify_wddm_outputs(adapters, candidates, candidate_count);
    for (i = 1; i < candidate_count; ++i)
    {
        struct dxgi_wddm_candidate candidate = candidates[i];

        for (j = i; j && dxgi_wddm_candidate_precedes(&candidate, &candidates[j - 1], preference); --j)
            candidates[j] = candidates[j - 1];
        candidates[j] = candidate;
    }
    selected_idx = candidates[wddm_adapter_idx].index;

    *luid = adapters[selected_idx].AdapterLuid;
    *foreign = TRUE;
    *wined3d_adapter_idx = selected_idx;
    hr = S_OK;

done:
    for (i = 0; i < enum_adapters.NumAdapters && i < capacity; ++i)
    {
        D3DKMT_CLOSEADAPTER close_adapter;

        if (!adapters[i].hAdapter)
            continue;
        close_adapter.hAdapter = adapters[i].hAdapter;
        D3DKMTCloseAdapter(&close_adapter);
    }
    free(candidates);
    free(adapters);
    return hr;
}

/* The colour description of a display output, from dxgkrnl: the monitor's
 * primaries and luminance from its EDID, and the colour space and depth of
 * the signal it is driven with.  Left as SDR defaults when unknown. */
void dxgi_get_wddm_output_color(const WCHAR *device_name, DXGI_OUTPUT_DESC1 *desc)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME open_adapter;
    D3DKMT_CLOSEADAPTER close_adapter;
    RXGK_ADVANCED_COLOR_PACKET color;
    D3DKMT_ESCAPE escape;
    NTSTATUS status;

    memset(&open_adapter, 0, sizeof(open_adapter));
    lstrcpynW(open_adapter.DeviceName, device_name, ARRAY_SIZE(open_adapter.DeviceName));
    if (!NT_SUCCESS(D3DKMTOpenAdapterFromGdiDisplayName(&open_adapter)))
        return;

    memset(&color, 0, sizeof(color));
    color.Size = sizeof(color);
    color.Version = RXGK_ADVANCED_COLOR_VERSION_1;
    color.Operation = RXGK_ADVANCED_COLOR_GET;
    color.VidPnSourceId = open_adapter.VidPnSourceId;
    memset(&escape, 0, sizeof(escape));
    escape.hAdapter = open_adapter.hAdapter;
    escape.Type = (D3DKMT_ESCAPETYPE)RXGK_ESCAPE_ADVANCED_COLOR;
    escape.pPrivateDriverData = &color;
    escape.PrivateDriverDataSize = sizeof(color);
    status = D3DKMTEscape(&escape);

    close_adapter.hAdapter = open_adapter.hAdapter;
    D3DKMTCloseAdapter(&close_adapter);
    if (!NT_SUCCESS(status))
    {
        WARN("No colour description for %s, status %#lx.\n", debugstr_w(device_name), status);
        return;
    }

    desc->BitsPerColor = color.BitsPerColorChannel;
    desc->ColorSpace = (color.Flags & RXGK_ADVANCED_COLOR_ENABLED)
            ? DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    /* Chromaticity in 1/1024, luminance in 1/10000 nit. */
    desc->RedPrimary[0] = color.RedPrimary[0] / 1024.0f;
    desc->RedPrimary[1] = color.RedPrimary[1] / 1024.0f;
    desc->GreenPrimary[0] = color.GreenPrimary[0] / 1024.0f;
    desc->GreenPrimary[1] = color.GreenPrimary[1] / 1024.0f;
    desc->BluePrimary[0] = color.BluePrimary[0] / 1024.0f;
    desc->BluePrimary[1] = color.BluePrimary[1] / 1024.0f;
    desc->WhitePoint[0] = color.WhitePoint[0] / 1024.0f;
    desc->WhitePoint[1] = color.WhitePoint[1] / 1024.0f;
    if (color.Flags & RXGK_ADVANCED_COLOR_EDID_LUMINANCE)
    {
        desc->MinLuminance = color.MinLuminance / 10000.0f;
        desc->MaxLuminance = color.MaxLuminance / 10000.0f;
        desc->MaxFullFrameLuminance = color.MaxFullFrameLuminance / 10000.0f;
    }
}

static LONG dxgi_adapter_removal_support;

HRESULT WINAPI DXGIDeclareAdapterRemovalSupport(void)
{
    if (InterlockedExchange(&dxgi_adapter_removal_support, 1))
        return DXGI_ERROR_ALREADY_EXISTS;
    return S_OK;
}

#endif /* __LIBERNT__ */
