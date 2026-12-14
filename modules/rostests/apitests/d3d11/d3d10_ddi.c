/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Software-adapter presentation and shared-resource rollback tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3d10_1.h>
#include <d3d11.h>
#include <dxgi.h>
#include <dxgi1_2.h>
#include <d3dkmthk.h>
#include <d3d10umddi.h>
#include <libernt/drivers/directx/softgpu_2d_shared.h>
#include <wine/test.h>


typedef struct MOCK_UMD_STATE
{
    UINT open_adapter_calls;
    UINT get_versions_calls;
    UINT create_device_calls;
    UINT destroy_device_calls;
    UINT close_adapter_calls;
    UINT create_device_interface;
    UINT create_resource_calls;
    UINT destroy_resource_calls;
    UINT open_resource_calls;
    BOOL fail_open;
    UINT allocate_resource_calls;
    UINT allocate_shared_resource_calls;
    UINT allocate_present_resource_calls;
    HRESULT allocate_resource_hr;
    /* counted in the hooked runtime callback table on LiberNT, in the module's D3DKMTDestroyAllocation on Windows */
    UINT deallocate_count;
    HANDLE deallocated_resource;
    HRESULT deallocate_hr;
    UINT flush_calls;
    UINT clear_rtv_calls;
    UINT copy_resource_calls;
    UINT copy_region_calls;
    UINT blt_calls;
    UINT present_calls;
    UINT present_callback_calls;
    UINT cpu_present_calls;
    UINT gdi_present_calls;
    UINT gdi_present_failures;
    HWND gdi_present_window;
    D3DKMT_HANDLE cpu_context_source;
    UINT cpu_context_flags;
    UINT cpu_context_subrects;
    UINT cpu_context_count;
    RECT cpu_context_src_rect;
    RECT cpu_context_dst_rect;
    UINT present_has_dst;
    UINT present_flags;
    UINT rotate_calls;
    UINT kmt_present_calls;
    HRESULT present_callback_hr;
    BOOL reject_present_source;
    void *cleared_resource;
    void *copy_source;
    void *copy_destination;
    void *presented_resource;
    FLOAT clear_color[4];
    BOOL presented_color_valid;
    HANDLE runtime_device;
    HANDLE present_context;
    UINT create_context_cb_calls;
    UINT destroy_context_cb_calls;
    D3D10DDI_HRTCORELAYER runtime_core;
    PFND3D10DDI_SETERROR_CB set_error;
    const D3DDDI_DEVICECALLBACKS *kt_callbacks;
    const DXGI_DDI_BASE_CALLBACKS *dxgi_callbacks;
    PFND3DDDI_DEALLOCATECB original_deallocate;
    BOOL deallocate_hooked;
    HANDLE shared_runtime_resource;
    HANDLE opened_runtime_resource;
    UINT kmt_open_instances;
    UINT kmt_destroy_calls;
    UINT kmt_open_adapter_calls;
    UINT kmt_create_device_calls;
    UINT kmt_create_allocation_calls;
    UINT kmt_create_context_calls;
    UINT kmt_render_calls;
    UINT kmt_lock_calls;
    UINT kmt_sync_calls;
    UINT kmt_display_modes_calls;
    BOOL kmt_present_pixel_valid;
    BYTE kmt_present_pixel[4];
    /* negotiation diagnostics: what the runtime asked of the driver */
    UINT open_iface;
    UINT open_version;
    UINT getcaps_calls;
    UINT calc_size_calls;
    UINT caps_types[16];
    UINT caps_types_count;
} MOCK_UMD_STATE;

static MOCK_UMD_STATE g_mock;

typedef struct MOCK_ADAPTER
{
    UINT magic;
} MOCK_ADAPTER;

typedef struct MOCK_RESOURCE
{
    UINT magic;
    HANDLE rt_handle;
    D3DKMT_HANDLE allocation;
    BOOL has_color;
    FLOAT color[4];
    DXGI_FORMAT format;
    UINT width;
    UINT height;
    UINT pitch;
    BYTE *pixels;
    SIZE_T pixel_size;
} MOCK_RESOURCE;

#define MOCK_RESOURCE_MAGIC 0x63657352

typedef struct MOCK_VIEW
{
    D3D10DDI_HRESOURCE resource;
} MOCK_VIEW;

typedef struct MOCK_DEVICE
{
    HANDLE runtime_device;
    HANDLE present_context;
    D3D10DDI_HRTCORELAYER runtime_core;
    PFND3D10DDI_SETERROR_CB set_error;
    const D3DDDI_DEVICECALLBACKS *kt_callbacks;
    const DXGI_DDI_BASE_CALLBACKS *dxgi_callbacks;
} MOCK_DEVICE;

static MOCK_DEVICE *mock_device(D3D10DDI_HDEVICE h)
{
    return (MOCK_DEVICE *)h.pDrvPrivate;
}

static MOCK_DEVICE *mock_dxgi_device(DXGI_DDI_HDEVICE h)
{
    return (MOCK_DEVICE *)(ULONG_PTR)h;
}

static VOID APIENTRY MockNoopResourceMap(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE r, UINT s,
        D3D10_DDI_MAP m, UINT f, D3D10DDI_MAPPED_SUBRESOURCE *out)
{
    (void)h; (void)r; (void)s; (void)m; (void)f;
    if (out) ZeroMemory(out, sizeof(*out));
}

static VOID APIENTRY MockNoopResourceUnmap(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE r, UINT s)
{
    (void)h; (void)r; (void)s;
}

static VOID APIENTRY MockDraw(D3D10DDI_HDEVICE h, UINT count, UINT start)
{
    (void)h; (void)count; (void)start;
}

static VOID APIENTRY MockSetSamplers(D3D10DDI_HDEVICE h, UINT start, UINT count, const D3D10DDI_HSAMPLER *s)
{
    (void)h; (void)start; (void)count; (void)s;
}

static VOID APIENTRY MockSetBlendState(D3D10DDI_HDEVICE h, D3D10DDI_HBLENDSTATE s, const FLOAT f[4], UINT m)
{
    (void)h; (void)s; (void)f; (void)m;
}

static VOID APIENTRY MockSetDepthStencilState(D3D10DDI_HDEVICE h, D3D10DDI_HDEPTHSTENCILSTATE s, UINT r)
{
    (void)h; (void)s; (void)r;
}

static VOID APIENTRY MockSetRasterizerState(D3D10DDI_HDEVICE h, D3D10DDI_HRASTERIZERSTATE s)
{
    (void)h; (void)s;
}

static VOID APIENTRY MockSetRenderTargets(D3D10DDI_HDEVICE h, const D3D10DDI_HRENDERTARGETVIEW *rtvs,
        UINT num_rtvs, UINT clear_slots, D3D10DDI_HDEPTHSTENCILVIEW dsv,
        const D3D11DDI_HUNORDEREDACCESSVIEW *uavs, const UINT *initials,
        UINT uav_start, UINT num_uavs, UINT uav_range_start, UINT uav_range_size)
{
    (void)h; (void)rtvs; (void)num_rtvs; (void)clear_slots; (void)dsv;
    (void)uavs; (void)initials; (void)uav_start; (void)num_uavs;
    (void)uav_range_start; (void)uav_range_size;
}

static BYTE mock_color_byte(FLOAT value)
{
    if (value <= 0.0f) return 0;
    if (value >= 1.0f) return 255;
    return (BYTE)(value * 255.0f + 0.5f);
}

static void mock_fill_frame_data(MOCK_RESOURCE *resource, const FLOAT color[4])
{
    BYTE rgba[4];
    BYTE order[4];
    SIZE_T i;

    if (!resource || !resource->pixels || resource->pixel_size < 4 || !color)
        return;
    rgba[0] = mock_color_byte(color[0]);
    rgba[1] = mock_color_byte(color[1]);
    rgba[2] = mock_color_byte(color[2]);
    rgba[3] = mock_color_byte(color[3]);
    if (resource->format == DXGI_FORMAT_B8G8R8A8_UNORM || resource->format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)
    {
        order[0] = rgba[2];
        order[1] = rgba[1];
        order[2] = rgba[0];
        order[3] = rgba[3];
    }
    else
        memcpy(order, rgba, sizeof(order));
    for (i = 0; i + 4 <= resource->pixel_size; i += 4)
        memcpy(resource->pixels + i, order, sizeof(order));
}

static VOID APIENTRY MockClearRenderTargetView(D3D10DDI_HDEVICE h, D3D10DDI_HRENDERTARGETVIEW v, FLOAT color[4])
{
    MOCK_VIEW *view = v.pDrvPrivate;
    MOCK_RESOURCE *resource = view ? view->resource.pDrvPrivate : NULL;

    (void)h;
    g_mock.clear_rtv_calls++;
    if (resource && resource->magic == MOCK_RESOURCE_MAGIC && color)
    {
        resource->has_color = TRUE;
        memcpy(resource->color, color, sizeof(resource->color));
        memcpy(g_mock.clear_color, color, sizeof(g_mock.clear_color));
        mock_fill_frame_data(resource, color);
        g_mock.cleared_resource = resource;
    }
}

static VOID APIENTRY MockClearDepthStencilView(D3D10DDI_HDEVICE h, D3D10DDI_HDEPTHSTENCILVIEW v,
        UINT flags, FLOAT depth, UINT8 stencil)
{
    (void)h; (void)v; (void)flags; (void)depth; (void)stencil;
}

static VOID APIENTRY MockSetPredication(D3D10DDI_HDEVICE h, D3D10DDI_HQUERY query, BOOL value)
{
    (void)h; (void)query; (void)value;
}

static VOID APIENTRY MockFlush(D3D10DDI_HDEVICE h)
{
    (void)h;
    g_mock.flush_calls++;
}

static void mock_copy_frame_data(MOCK_RESOURCE *d, MOCK_RESOURCE *s)
{
    if (!d || !s || d->magic != MOCK_RESOURCE_MAGIC || s->magic != MOCK_RESOURCE_MAGIC)
        return;
    d->has_color = s->has_color;
    memcpy(d->color, s->color, sizeof(d->color));
    if (d->pixels && s->pixels)
        memcpy(d->pixels, s->pixels, d->pixel_size < s->pixel_size ? d->pixel_size : s->pixel_size);
    g_mock.copy_source = s;
    g_mock.copy_destination = d;
}

static MOCK_RESOURCE *mock_dxgi_resource(DXGI_DDI_HRESOURCE resource)
{
    /* DXGI passes the driver-private resource pointer in this handle. */
    return (MOCK_RESOURCE *)(ULONG_PTR)resource;
}

static VOID APIENTRY MockResourceCopy(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE dst, D3D10DDI_HRESOURCE src)
{
    (void)h;
    g_mock.copy_resource_calls++;
    mock_copy_frame_data((MOCK_RESOURCE *)dst.pDrvPrivate, (MOCK_RESOURCE *)src.pDrvPrivate);
}

static VOID APIENTRY MockResourceCopyRegion(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE dst, UINT dst_sub,
        UINT dst_x, UINT dst_y, UINT dst_z, D3D10DDI_HRESOURCE src, UINT src_sub, const D3D10_DDI_BOX *box)
{
    (void)h; (void)dst_sub; (void)dst_x; (void)dst_y; (void)dst_z; (void)src_sub; (void)box;
    g_mock.copy_region_calls++;
    mock_copy_frame_data((MOCK_RESOURCE *)dst.pDrvPrivate, (MOCK_RESOURCE *)src.pDrvPrivate);
}

static SIZE_T APIENTRY MockCalcResource(D3D10DDI_HDEVICE h, const D3D11DDIARG_CREATERESOURCE *args)
{
    (void)h; (void)args;
    return sizeof(MOCK_RESOURCE);
}

static void mock_create_resource(MOCK_DEVICE *device, D3D10DDI_HRESOURCE res, D3D10DDI_HRTRESOURCE rt,
        UINT misc_flags, UINT bind_flags, DXGI_FORMAT format, UINT width, UINT height)
{
    MOCK_RESOURCE *storage = res.pDrvPrivate;
    BOOL shared = !!(misc_flags & D3D10_DDI_RESOURCE_MISC_SHARED);
    BOOL presentable = !!(bind_flags & D3D10_DDI_BIND_PRESENT);

    g_mock.create_resource_calls++;
    if (storage)
    {
        ZeroMemory(storage, sizeof(*storage));
        storage->magic = MOCK_RESOURCE_MAGIC;
        storage->rt_handle = rt.handle;
        storage->format = format;
        storage->width = width;
        storage->height = height;
        if (presentable && width && height && width <= 4096 && height <= 4096)
        {
            storage->pitch = width * 4;
            storage->pixel_size = (SIZE_T)storage->pitch * height;
            if (storage->pixel_size < 4096)
                storage->pixel_size = 4096;
        }
    }
    if ((shared || presentable) && device
        && device->kt_callbacks && device->kt_callbacks->pfnAllocateCb)
    {
        SOFTGPU_SWD3D_ALLOCATION_DATA allocation_private = {0};
        D3DDDI_ALLOCATIONINFO allocation = {0};
        D3DDDICB_ALLOCATE allocate = {0};
        if (shared) g_mock.allocate_shared_resource_calls++;
        if (presentable) g_mock.allocate_present_resource_calls++;
        allocation_private.Width = width;
        allocation_private.Height = height;
        allocation_private.BitsPerPixel = 32;
        allocation_private.Magic = SOFTGPU_SWD3D_ALLOCATION_MAGIC;
        allocation_private.Version = SOFTGPU_SWD3D_ALLOCATION_VERSION;
        allocation_private.ByteSize = storage && storage->pixel_size ? (ULONG)storage->pixel_size
                : width && height ? width * height * 4 : 4;
        allocation_private.Stride = storage && storage->pitch ? storage->pitch : width * 4;
        allocation_private.ResourceDimension = D3D10DDIRESOURCE_TEXTURE2D;
        allocation_private.BindFlags = bind_flags;
        allocation_private.MiscFlags = misc_flags;
        allocation_private.Format = format;
        allocation_private.SampleCount = 1;
        allocation_private.MipLevels = 1;
        allocation_private.ArraySize = 1;
        allocation_private.Depth = 1;
        allocation.pPrivateDriverData = &allocation_private;
        allocation.PrivateDriverDataSize = sizeof(allocation_private);
        allocate.hResource = rt.handle;
        allocate.NumAllocations = 1;
        allocate.pAllocationInfo = &allocation;
        g_mock.allocate_resource_calls++;
        g_mock.allocate_resource_hr = device->kt_callbacks->pfnAllocateCb(device->runtime_device, &allocate);
        if (SUCCEEDED(g_mock.allocate_resource_hr))
        {
            if (storage)
                storage->allocation = allocation.hAllocation;
            if (shared)
                g_mock.shared_runtime_resource = rt.handle;
            if (storage && presentable && allocation.hAllocation && device->kt_callbacks->pfnLockCb)
            {
                D3DDDICB_LOCK lock = {0};
                lock.hAllocation = allocation.hAllocation;
                lock.Flags.IgnoreSync = 1;
                if (SUCCEEDED(device->kt_callbacks->pfnLockCb(device->runtime_device, &lock)))
                    storage->pixels = (BYTE *)lock.pData;
            }
        }
    }
}

static VOID APIENTRY MockCreateResource(D3D10DDI_HDEVICE h, const D3D11DDIARG_CREATERESOURCE *args,
        D3D10DDI_HRESOURCE res, D3D10DDI_HRTRESOURCE rt)
{
    mock_create_resource(mock_device(h), res, rt, args ? args->MiscFlags : 0,
            args ? args->BindFlags : 0, args ? args->Format : DXGI_FORMAT_UNKNOWN,
            args && args->pMipInfoList ? args->pMipInfoList[0].TexelWidth : 0,
            args && args->pMipInfoList ? args->pMipInfoList[0].TexelHeight : 0);
}

static VOID APIENTRY MockDestroyResource(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE res)
{
    MOCK_DEVICE *device = mock_device(h);
    HANDLE rt = res.pDrvPrivate ? ((MOCK_RESOURCE *)res.pDrvPrivate)->rt_handle : NULL;
    g_mock.destroy_resource_calls++;
    if (res.pDrvPrivate && device && device->kt_callbacks)
    {
        MOCK_RESOURCE *storage = (MOCK_RESOURCE *)res.pDrvPrivate;
        if (storage->pixels && storage->allocation && device->kt_callbacks->pfnUnlockCb)
        {
            D3DDDICB_UNLOCK unlock = {0};
            unlock.NumAllocations = 1;
            unlock.phAllocations = &storage->allocation;
            (void)device->kt_callbacks->pfnUnlockCb(device->runtime_device, &unlock);
        }
    }
    if (rt && device && device->kt_callbacks && device->kt_callbacks->pfnDeallocateCb)
    {
        D3DDDICB_DEALLOCATE deallocate = {0};
        deallocate.hResource = rt;
        (void)device->kt_callbacks->pfnDeallocateCb(device->runtime_device, &deallocate);
    }
}

static SIZE_T APIENTRY MockCalcOpenedResource(D3D10DDI_HDEVICE h, const D3D10DDIARG_OPENRESOURCE *args)
{
    (void)h; (void)args;
    return sizeof(MOCK_RESOURCE);
}

static VOID APIENTRY MockOpenResource(D3D10DDI_HDEVICE h, const D3D10DDIARG_OPENRESOURCE *args,
        D3D10DDI_HRESOURCE res, D3D10DDI_HRTRESOURCE rt)
{
    MOCK_DEVICE *device = mock_device(h);
    (void)args;
    g_mock.open_resource_calls++;
    g_mock.opened_runtime_resource = rt.handle;
    if (res.pDrvPrivate)
    {
        MOCK_RESOURCE *storage = res.pDrvPrivate;
        ZeroMemory(storage, sizeof(*storage));
        storage->magic = MOCK_RESOURCE_MAGIC;
        storage->rt_handle = rt.handle;
        if (args && args->NumAllocations && args->pOpenAllocationInfo)
            storage->allocation = args->pOpenAllocationInfo[0].hAllocation;
    }
    if (g_mock.fail_open && device && device->set_error)
        device->set_error(device->runtime_core, E_OUTOFMEMORY);
}

static SIZE_T APIENTRY MockCalcSrv(D3D10DDI_HDEVICE h, const D3D11DDIARG_CREATESHADERRESOURCEVIEW *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateSrv(D3D10DDI_HDEVICE h, const D3D11DDIARG_CREATESHADERRESOURCEVIEW *args,
        D3D10DDI_HSHADERRESOURCEVIEW view, D3D10DDI_HRTSHADERRESOURCEVIEW rt)
{
    (void)h; (void)args; (void)view; (void)rt;
}

static VOID APIENTRY MockDestroySrv(D3D10DDI_HDEVICE h, D3D10DDI_HSHADERRESOURCEVIEW v)
{
    (void)h; (void)v;
}

static SIZE_T APIENTRY MockCalcRtv(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATERENDERTARGETVIEW *args)
{
    (void)h; (void)args;
    return sizeof(MOCK_VIEW);
}

static VOID APIENTRY MockCreateRtv(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATERENDERTARGETVIEW *args,
        D3D10DDI_HRENDERTARGETVIEW v, D3D10DDI_HRTRENDERTARGETVIEW rt)
{
    (void)h; (void)rt;
    if (v.pDrvPrivate && args)
        ((MOCK_VIEW *)v.pDrvPrivate)->resource = args->hDrvResource;
}

static VOID APIENTRY MockDestroyRtv(D3D10DDI_HDEVICE h, D3D10DDI_HRENDERTARGETVIEW v)
{
    (void)h; (void)v;
}

static SIZE_T APIENTRY MockCalcDsv(D3D10DDI_HDEVICE h, const D3D11DDIARG_CREATEDEPTHSTENCILVIEW *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateDsv(D3D10DDI_HDEVICE h, const D3D11DDIARG_CREATEDEPTHSTENCILVIEW *args,
        D3D10DDI_HDEPTHSTENCILVIEW v, D3D10DDI_HRTDEPTHSTENCILVIEW rt)
{
    (void)h; (void)args; (void)v; (void)rt;
}

static VOID APIENTRY MockDestroyDsv(D3D10DDI_HDEVICE h, D3D10DDI_HDEPTHSTENCILVIEW v)
{
    (void)h; (void)v;
}

static SIZE_T APIENTRY MockCalcBlend(D3D10DDI_HDEVICE h, const D3D10_1_DDI_BLEND_DESC *desc)
{
    (void)h; (void)desc;
    return 16;
}

static VOID APIENTRY MockCreateBlend(D3D10DDI_HDEVICE h, const D3D10_1_DDI_BLEND_DESC *desc,
        D3D10DDI_HBLENDSTATE s, D3D10DDI_HRTBLENDSTATE rt)
{
    (void)h; (void)desc; (void)s; (void)rt;
}

static VOID APIENTRY MockDestroyBlend(D3D10DDI_HDEVICE h, D3D10DDI_HBLENDSTATE s)
{
    (void)h; (void)s;
}

static SIZE_T APIENTRY MockCalcDss(D3D10DDI_HDEVICE h, const D3D10_DDI_DEPTH_STENCIL_DESC *d)
{
    (void)h; (void)d;
    return 16;
}

static VOID APIENTRY MockCreateDss(D3D10DDI_HDEVICE h, const D3D10_DDI_DEPTH_STENCIL_DESC *d,
        D3D10DDI_HDEPTHSTENCILSTATE s, D3D10DDI_HRTDEPTHSTENCILSTATE rt)
{
    (void)h; (void)d; (void)s; (void)rt;
}

static VOID APIENTRY MockDestroyDss(D3D10DDI_HDEVICE h, D3D10DDI_HDEPTHSTENCILSTATE s)
{
    (void)h; (void)s;
}

static SIZE_T APIENTRY MockCalcRast(D3D10DDI_HDEVICE h, const D3D10_DDI_RASTERIZER_DESC *d)
{
    (void)h; (void)d;
    return 16;
}

static VOID APIENTRY MockCreateRast(D3D10DDI_HDEVICE h, const D3D10_DDI_RASTERIZER_DESC *d,
        D3D10DDI_HRASTERIZERSTATE s, D3D10DDI_HRTRASTERIZERSTATE rt)
{
    (void)h; (void)d; (void)s; (void)rt;
}

static VOID APIENTRY MockDestroyRast(D3D10DDI_HDEVICE h, D3D10DDI_HRASTERIZERSTATE s)
{
    (void)h; (void)s;
}

static SIZE_T APIENTRY MockCalcSampler(D3D10DDI_HDEVICE h, const D3D10_DDI_SAMPLER_DESC *d)
{
    (void)h; (void)d;
    return 16;
}

static VOID APIENTRY MockCreateSampler(D3D10DDI_HDEVICE h, const D3D10_DDI_SAMPLER_DESC *d,
        D3D10DDI_HSAMPLER s, D3D10DDI_HRTSAMPLER rt)
{
    (void)h; (void)d; (void)s; (void)rt;
}

static VOID APIENTRY MockDestroySampler(D3D10DDI_HDEVICE h, D3D10DDI_HSAMPLER s)
{
    (void)h; (void)s;
}

static VOID APIENTRY MockCheckFormatSupport(D3D10DDI_HDEVICE h, DXGI_FORMAT fmt, UINT *caps)
{
    (void)h;
    if (!caps) return;
    switch (fmt)
    {
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        *caps = D3D10_DDI_FORMAT_SUPPORT_SHADER_SAMPLE
              | D3D10_DDI_FORMAT_SUPPORT_RENDERTARGET
              | D3D10_DDI_FORMAT_SUPPORT_BLENDABLE;
        break;
    default:
        *caps = 0;
        break;
    }
}

static VOID APIENTRY MockCheckMultisample(D3D10DDI_HDEVICE h, DXGI_FORMAT fmt, UINT samples, UINT *levels)
{
    (void)h; (void)fmt;
    if (levels) *levels = (samples == 1) ? 1 : 0;
}

static VOID APIENTRY MockRelocateDeviceFuncs(D3D10DDI_HDEVICE h, struct D3D11DDI_DEVICEFUNCS *funcs)
{
    /* Nothing in the mock table is copied or relocated by value. */
    (void)h; (void)funcs;
}

static VOID APIENTRY MockDestroyDevice(D3D10DDI_HDEVICE h)
{
    MOCK_DEVICE *device = mock_device(h);
    g_mock.destroy_device_calls++;
    if (device && device->present_context && device->kt_callbacks && device->kt_callbacks->pfnDestroyContextCb)
    {
        D3DDDICB_DESTROYCONTEXT destroy = {0};
        destroy.hContext = device->present_context;
        if (SUCCEEDED(device->kt_callbacks->pfnDestroyContextCb(device->runtime_device, &destroy)))
            g_mock.destroy_context_cb_calls++;
        device->present_context = NULL;
    }
}

static HRESULT APIENTRY MockGetSupportedVersions(D3D10DDI_HADAPTER adapter, UINT32 *count, UINT64 *versions)
{
    /* the LiberNT runtime drives exactly D3D11_0; the rest are what the Windows runtime negotiates */
    static const UINT64 supported[] = {
        D3D10_0_DDI_SUPPORTED,
        D3D10_0_x_DDI_SUPPORTED,
        D3D10_0_7_DDI_SUPPORTED,
        D3D11_0_DDI_SUPPORTED,
        D3D11_0_7_DDI_SUPPORTED,
    };
    UINT32 n = ARRAYSIZE(supported);
    (void)adapter;
    g_mock.get_versions_calls++;
    if (!versions)
    {
        *count = n;
        return S_OK;
    }
    if (*count < n)
    {
        *count = n;
        return E_OUTOFMEMORY;
    }
    memcpy(versions, supported, n * sizeof(UINT64));
    *count = n;
    return S_OK;
}

static HRESULT APIENTRY MockGetCaps(D3D10DDI_HADAPTER adapter, const D3D10_2DDIARG_GETCAPS *caps)
{
    UINT i;
    (void)adapter;
    g_mock.getcaps_calls++;
    if (caps && g_mock.caps_types_count < ARRAYSIZE(g_mock.caps_types))
    {
        for (i = 0; i < g_mock.caps_types_count; i++)
            if (g_mock.caps_types[i] == caps->Type)
                break;
        if (i == g_mock.caps_types_count)
            g_mock.caps_types[g_mock.caps_types_count++] = caps->Type;
    }
    if (!caps || !caps->pData) return E_INVALIDARG;
    ZeroMemory(caps->pData, caps->DataSize);
    if (caps->Type == D3D11DDICAPS_3DPIPELINESUPPORT)
    {
        D3D11DDI_3DPIPELINESUPPORT_CAPS *p;
        if (caps->DataSize < sizeof(*p)) return E_INVALIDARG;
        p = (D3D11DDI_3DPIPELINESUPPORT_CAPS *)caps->pData;
        p->Caps = D3D11DDI_ENCODE_3DPIPELINESUPPORT_CAP(D3D11DDI_3DPIPELINELEVEL_10_0)
                | D3D11DDI_ENCODE_3DPIPELINESUPPORT_CAP(D3D11DDI_3DPIPELINELEVEL_10_1)
                | D3D11DDI_ENCODE_3DPIPELINESUPPORT_CAP(D3D11DDI_3DPIPELINELEVEL_11_0);
        return S_OK;
    }
    if (caps->Type == D3D11DDICAPS_SHADER)
    {
        D3D11DDI_SHADER_CAPS *p;
        if (caps->DataSize < sizeof(*p)) return E_INVALIDARG;
        p = (D3D11DDI_SHADER_CAPS *)caps->pData;
        p->Caps = D3D11DDICAPS_SHADER_DOUBLES
                | D3D11DDICAPS_SHADER_COMPUTE_PLUS_RAW_AND_STRUCTURED_BUFFERS_IN_SHADER_4_X;
        return S_OK;
    }
    if (caps->Type == D3D11DDICAPS_THREADING && caps->DataSize < sizeof(D3D11DDI_THREADING_CAPS))
        return E_INVALIDARG;
    return S_OK;
}

static SIZE_T APIENTRY MockCalcResource10(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATERESOURCE *args)
{
    (void)h; (void)args;
    return sizeof(MOCK_RESOURCE);
}

static VOID APIENTRY MockCreateResource10(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATERESOURCE *args,
        D3D10DDI_HRESOURCE res, D3D10DDI_HRTRESOURCE rt)
{
    mock_create_resource(mock_device(h), res, rt, args ? args->MiscFlags : 0,
            args ? args->BindFlags : 0, args ? args->Format : DXGI_FORMAT_UNKNOWN,
            args && args->pMipInfoList ? args->pMipInfoList[0].TexelWidth : 0,
            args && args->pMipInfoList ? args->pMipInfoList[0].TexelHeight : 0);
}

static SIZE_T APIENTRY MockCalcSrv10(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATESHADERRESOURCEVIEW *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateSrv10(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATESHADERRESOURCEVIEW *args,
        D3D10DDI_HSHADERRESOURCEVIEW view, D3D10DDI_HRTSHADERRESOURCEVIEW rt)
{
    (void)h; (void)args; (void)view; (void)rt;
}

static VOID APIENTRY MockSetRenderTargets10(D3D10DDI_HDEVICE h, const D3D10DDI_HRENDERTARGETVIEW *rtv,
        UINT num, UINT clear_slots, D3D10DDI_HDEPTHSTENCILVIEW dsv)
{
    (void)h; (void)rtv; (void)num; (void)clear_slots; (void)dsv;
}

static SIZE_T APIENTRY MockCalcDsv10(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATEDEPTHSTENCILVIEW *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateDsv10(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATEDEPTHSTENCILVIEW *args,
        D3D10DDI_HDEPTHSTENCILVIEW v, D3D10DDI_HRTDEPTHSTENCILVIEW rt)
{
    (void)h; (void)args; (void)v; (void)rt;
}

static SIZE_T APIENTRY MockCalcBlend10(D3D10DDI_HDEVICE h, const D3D10_DDI_BLEND_DESC *desc)
{
    (void)h; (void)desc;
    return 16;
}

static VOID APIENTRY MockCreateBlend10(D3D10DDI_HDEVICE h, const D3D10_DDI_BLEND_DESC *desc,
        D3D10DDI_HBLENDSTATE s, D3D10DDI_HRTBLENDSTATE rt)
{
    (void)h; (void)desc; (void)s; (void)rt;
}

static SIZE_T APIENTRY MockCalcPrivateDeviceSize(D3D10DDI_HADAPTER adapter,
        const D3D10DDIARG_CALCPRIVATEDEVICESIZE *args)
{
    (void)adapter;
    g_mock.calc_size_calls++;
    if (args) g_mock.create_device_interface = args->Interface;
    return sizeof(MOCK_DEVICE);
}

static SIZE_T APIENTRY MockCalcQuery(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATEQUERY *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateQuery(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATEQUERY *args,
        D3D10DDI_HQUERY query, D3D10DDI_HRTQUERY rt)
{
    (void)h; (void)args; (void)query; (void)rt;
}

static VOID APIENTRY MockDestroyQuery(D3D10DDI_HDEVICE h, D3D10DDI_HQUERY query)
{
    (void)h; (void)query;
}

static VOID APIENTRY MockCheckCounterInfo(D3D10DDI_HDEVICE h, D3D10DDI_COUNTER_INFO *info)
{
    (void)h;
    if (info) ZeroMemory(info, sizeof(*info));
}

static VOID APIENTRY MockCheckCounter(D3D10DDI_HDEVICE h, D3D10DDI_QUERY query,
        D3D10DDI_COUNTER_TYPE *type, UINT *active, LPSTR name, UINT *name_len,
        LPSTR units, UINT *units_len, LPSTR desc, UINT *desc_len)
{
    (void)h; (void)query; (void)name; (void)units; (void)desc;
    if (type) *type = D3D10DDI_COUNTER_TYPE_UINT32;
    if (active) *active = 0;
    if (name_len) *name_len = 0;
    if (units_len) *units_len = 0;
    if (desc_len) *desc_len = 0;
}

static VOID APIENTRY MockSetTextFilterSize(D3D10DDI_HDEVICE h, UINT width, UINT height)
{
    (void)h; (void)width; (void)height;
}

static BOOL mock_present_gdi(MOCK_RESOURCE *source, DXGI_DDI_ARG_PRESENT *args)
{
    /* CPU rasterizers such as Mesa d3d10sw receive a D3DKMT_PRESENT template in
     * this context and perform the window copy themselves; there is no kernel copy. */
    const D3DKMT_PRESENT *present = args ? (const D3DKMT_PRESENT *)args->pDXGIContext : NULL;
    BITMAPINFO bitmap;
    RECT client;
    HDC hdc;
    BYTE *frame = NULL;
    SIZE_T frame_bytes;
    UINT x;
    UINT y;
    BOOL rgba;
    BOOL bgra;
    BOOL copied = FALSE;
    int lines;

    if (!source || !present || !present->hWindow || !source->pixels ||
        !source->width || !source->height || source->width > 4096 || source->height > 4096)
    {
        return FALSE;
    }
    rgba = source->format == DXGI_FORMAT_R8G8B8A8_UNORM ||
           source->format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    bgra = source->format == DXGI_FORMAT_B8G8R8A8_UNORM ||
           source->format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
           source->format == DXGI_FORMAT_B8G8R8X8_UNORM ||
           source->format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
    if ((!rgba && !bgra) || source->pitch < source->width * 4 ||
        source->pixel_size < (SIZE_T)(source->height - 1) * source->pitch + source->width * 4)
    {
        return FALSE;
    }

    g_mock.gdi_present_calls++;
    g_mock.gdi_present_window = present->hWindow;
    g_mock.cpu_context_source = present->hSource;
    g_mock.cpu_context_flags = present->Flags.Value;
    g_mock.cpu_context_subrects = present->SubRectCnt;
    g_mock.cpu_context_count = present->PresentCount;
    g_mock.cpu_context_src_rect = present->SrcRect;
    g_mock.cpu_context_dst_rect = present->DstRect;
    if (!IsWindow(present->hWindow) || !GetClientRect(present->hWindow, &client) ||
        client.right <= client.left || client.bottom <= client.top)
    {
        g_mock.gdi_present_failures++;
        return FALSE;
    }
    hdc = GetDC(present->hWindow);
    if (!hdc)
    {
        g_mock.gdi_present_failures++;
        return FALSE;
    }

    frame_bytes = (SIZE_T)source->width * source->height * 4;
    frame = (BYTE *)HeapAlloc(GetProcessHeap(), 0, frame_bytes);
    if (frame)
    {
        for (y = 0; y < source->height; ++y)
        {
            const BYTE *src_row = source->pixels + (SIZE_T)y * source->pitch;
            BYTE *dst_row = frame + (SIZE_T)y * source->width * 4;
            for (x = 0; x < source->width; ++x)
            {
                const BYTE *src = src_row + (SIZE_T)x * 4;
                BYTE *dst = dst_row + (SIZE_T)x * 4;
                if (rgba)
                {
                    dst[0] = src[2];
                    dst[1] = src[1];
                    dst[2] = src[0];
                    dst[3] = src[3];
                }
                else
                {
                    memcpy(dst, src, 4);
                    if (source->format == DXGI_FORMAT_B8G8R8X8_UNORM ||
                        source->format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB)
                    {
                        dst[3] = 255;
                    }
                }
            }
        }

        ZeroMemory(&bitmap, sizeof(bitmap));
        bitmap.bmiHeader.biSize = sizeof(bitmap.bmiHeader);
        bitmap.bmiHeader.biWidth = (LONG)source->width;
        bitmap.bmiHeader.biHeight = -(LONG)source->height;
        bitmap.bmiHeader.biPlanes = 1;
        bitmap.bmiHeader.biBitCount = 32;
        bitmap.bmiHeader.biCompression = BI_RGB;
        lines = StretchDIBits(hdc, 0, 0, client.right - client.left, client.bottom - client.top,
                0, 0, source->width, source->height, frame, &bitmap, DIB_RGB_COLORS, SRCCOPY);
        copied = lines > 0;
        GdiFlush();
        HeapFree(GetProcessHeap(), 0, frame);
    }
    ReleaseDC(present->hWindow, hdc);
    if (!copied)
        g_mock.gdi_present_failures++;
    return copied;
}

static HRESULT APIENTRY MockPresent(DXGI_DDI_ARG_PRESENT *args)
{
    MOCK_DEVICE *device = args ? mock_dxgi_device(args->hDevice) : NULL;
    MOCK_RESOURCE *source = args ? mock_dxgi_resource(args->hSurfaceToPresent) : NULL;
    DXGIDDICB_PRESENT callback;
    HRESULT hr;

    g_mock.present_calls++;
    if (args)
    {
        g_mock.present_has_dst = args->hDstResource != 0;
        g_mock.present_flags = args->Flags.Value;
    }
    if (source)
    {
        g_mock.presented_resource = source;
        g_mock.presented_color_valid = source->magic == MOCK_RESOURCE_MAGIC && source->has_color
                && !memcmp(source->color, g_mock.clear_color, sizeof(source->color));
    }
    if (!args || !source || source->magic != MOCK_RESOURCE_MAGIC)
        return E_INVALIDARG;
    if (g_mock.reject_present_source)
    {
        if (!device || !device->dxgi_callbacks || !device->dxgi_callbacks->pfnPresentCb)
            return E_UNEXPECTED;
        ZeroMemory(&callback, sizeof(callback));
        callback.pDXGIContext = args->pDXGIContext;
        g_mock.present_callback_hr = device->dxgi_callbacks->pfnPresentCb(device->runtime_device, &callback);
        return S_OK;
    }
    if (mock_present_gdi(source, args))
        return S_OK;
    if (!device || !source->allocation || !device->present_context
            || !device->dxgi_callbacks || !device->dxgi_callbacks->pfnPresentCb)
    {
        g_mock.cpu_present_calls++;
        return S_OK;
    }

    ZeroMemory(&callback, sizeof(callback));
    callback.hSrcAllocation = source->allocation;
    callback.pDXGIContext = args->pDXGIContext;
    callback.hContext = device->present_context;
    hr = device->dxgi_callbacks->pfnPresentCb(device->runtime_device, &callback);
    g_mock.present_callback_hr = hr;
    if (SUCCEEDED(hr))
        g_mock.present_callback_calls++;
    return hr;
}

static HRESULT APIENTRY MockGetGammaCaps(DXGI_DDI_ARG_GET_GAMMA_CONTROL_CAPS *args)
{
    (void)args;
    return E_NOTIMPL;
}

static HRESULT APIENTRY MockSetDisplayMode(DXGI_DDI_ARG_SETDISPLAYMODE *args)
{
    (void)args;
    return S_OK;
}

static HRESULT APIENTRY MockSetResourcePriority(DXGI_DDI_ARG_SETRESOURCEPRIORITY *args)
{
    (void)args;
    return S_OK;
}

static HRESULT APIENTRY MockQueryResourceResidency(DXGI_DDI_ARG_QUERYRESOURCERESIDENCY *args)
{
    UINT i;

    if (!args || (args->Resources && !args->pStatus))
        return E_INVALIDARG;
    for (i = 0; i < args->Resources; i++)
        args->pStatus[i] = DXGI_DDI_RESIDENCY_FULLY_RESIDENT;
    return S_OK;
}

static HRESULT APIENTRY MockRotateResourceIdentities(DXGI_DDI_ARG_ROTATE_RESOURCE_IDENTITIES *args)
{
    D3DKMT_HANDLE first_allocation;
    BOOL first_has_color;
    FLOAT first_color[4];
    UINT i;

    if (!args || !args->pResources || args->Resources < 2)
        return E_INVALIDARG;
    g_mock.rotate_calls++;
    for (i = 0; i < args->Resources; i++)
    {
        MOCK_RESOURCE *resource = mock_dxgi_resource(args->pResources[i]);
        if (!resource || resource->magic != MOCK_RESOURCE_MAGIC)
            return E_INVALIDARG;
    }

    {
        MOCK_RESOURCE *first = mock_dxgi_resource(args->pResources[0]);
        first_allocation = first->allocation;
        first_has_color = first->has_color;
        memcpy(first_color, first->color, sizeof(first_color));
    }
    for (i = 0; i + 1 < args->Resources; i++)
    {
        MOCK_RESOURCE *dst = mock_dxgi_resource(args->pResources[i]);
        MOCK_RESOURCE *src = mock_dxgi_resource(args->pResources[i + 1]);
        dst->allocation = src->allocation;
        dst->has_color = src->has_color;
        memcpy(dst->color, src->color, sizeof(dst->color));
    }
    {
        MOCK_RESOURCE *last = mock_dxgi_resource(args->pResources[args->Resources - 1]);
        last->allocation = first_allocation;
        last->has_color = first_has_color;
        memcpy(last->color, first_color, sizeof(last->color));
    }
    return S_OK;
}

static HRESULT APIENTRY MockBlt(DXGI_DDI_ARG_BLT *args)
{
    if (!args)
        return E_INVALIDARG;
    g_mock.blt_calls++;
    mock_copy_frame_data(mock_dxgi_resource(args->hDstResource), mock_dxgi_resource(args->hSrcResource));
    return S_OK;
}

static void mock_fill_dxgi_functions(DXGI_DDI_BASE_FUNCTIONS *f)
{
    if (!f)
        return;
    f->pfnPresent = MockPresent;
    f->pfnGetGammaCaps = MockGetGammaCaps;
    f->pfnSetDisplayMode = MockSetDisplayMode;
    f->pfnSetResourcePriority = MockSetResourcePriority;
    f->pfnQueryResourceResidency = MockQueryResourceResidency;
    f->pfnRotateResourceIdentities = MockRotateResourceIdentities;
    f->pfnBlt = MockBlt;
}

/* Only the LiberNT runtime callback table is writable in device storage. */
static HRESULT APIENTRY MockCountingDeallocate(HANDLE device, CONST D3DDDICB_DEALLOCATE *data)
{
    g_mock.deallocate_count++;
    g_mock.deallocated_resource = data->hResource;
    g_mock.deallocate_hr = g_mock.original_deallocate(device, data);
    return g_mock.deallocate_hr;
}

static HRESULT mock_create_present_context(MOCK_DEVICE *device)
{
    D3DDDICB_CREATECONTEXT create = {0};
    HRESULT hr;

    if (!device->kt_callbacks || !device->kt_callbacks->pfnCreateContextCb)
        return E_NOINTERFACE;
    create.EngineAffinity = 1;
    hr = device->kt_callbacks->pfnCreateContextCb(device->runtime_device, &create);
    if (FAILED(hr))
        return hr;
    device->present_context = create.hContext;
    g_mock.create_context_cb_calls++;
    return S_OK;
}

static HRESULT APIENTRY MockCreateDevice(D3D10DDI_HADAPTER adapter, D3D10DDIARG_CREATEDEVICE *args)
{
    (void)adapter;
    MOCK_DEVICE *device;
    if (!args || !args->hDrvDevice.pDrvPrivate) return E_INVALIDARG;
    device = (MOCK_DEVICE *)args->hDrvDevice.pDrvPrivate;
    ZeroMemory(device, sizeof(*device));
    g_mock.create_device_calls++;
    g_mock.create_device_interface = args->Interface;
    device->runtime_device = args->hRTDevice.handle;
    device->runtime_core = args->hRTCoreLayer;
    device->kt_callbacks = args->pKTCallbacks;
    device->set_error = args->pUMCallbacks ? args->pUMCallbacks->pfnSetErrorCb : NULL;
    device->dxgi_callbacks = args->DXGIBaseDDI.pDXGIBaseCallbacks;
    g_mock.runtime_device = device->runtime_device;
    g_mock.runtime_core = device->runtime_core;
    g_mock.kt_callbacks = device->kt_callbacks;
    g_mock.set_error = device->set_error;
    g_mock.dxgi_callbacks = device->dxgi_callbacks;
    if (args->DXGIBaseDDI.pDXGIDDIBaseFunctions)
    {
        ZeroMemory(args->DXGIBaseDDI.pDXGIDDIBaseFunctions, sizeof(DXGI_DDI_BASE_FUNCTIONS));
        mock_fill_dxgi_functions(args->DXGIBaseDDI.pDXGIDDIBaseFunctions);
    }

    if (args->Interface == D3D11_0_DDI_INTERFACE_VERSION
            || args->Interface == D3D11_0_7_DDI_INTERFACE_VERSION)
    {
        D3D11DDI_DEVICEFUNCS *f = args->p11DeviceFuncs;
        ZeroMemory(f, sizeof(*f));
        f->pfnDraw = MockDraw;
        f->pfnStagingResourceMap = MockNoopResourceMap;
        f->pfnStagingResourceUnmap = MockNoopResourceUnmap;
        f->pfnVsSetSamplers = MockSetSamplers;
        f->pfnPsSetSamplers = MockSetSamplers;
        f->pfnGsSetSamplers = MockSetSamplers;
        f->pfnHsSetSamplers = MockSetSamplers;
        f->pfnDsSetSamplers = MockSetSamplers;
        f->pfnCsSetSamplers = MockSetSamplers;
        f->pfnSetRenderTargets = MockSetRenderTargets;
        f->pfnSetBlendState = MockSetBlendState;
        f->pfnSetDepthStencilState = MockSetDepthStencilState;
        f->pfnSetRasterizerState = MockSetRasterizerState;
        f->pfnClearRenderTargetView = MockClearRenderTargetView;
        f->pfnClearDepthStencilView = MockClearDepthStencilView;
        f->pfnSetPredication = MockSetPredication;
        f->pfnFlush = MockFlush;
        f->pfnResourceCopy = MockResourceCopy;
        f->pfnResourceCopyRegion = MockResourceCopyRegion;
        f->pfnCalcPrivateResourceSize = MockCalcResource;
        f->pfnCreateResource = MockCreateResource;
        f->pfnDestroyResource = MockDestroyResource;
        f->pfnCalcPrivateOpenedResourceSize = MockCalcOpenedResource;
        f->pfnOpenResource = MockOpenResource;
        f->pfnCalcPrivateShaderResourceViewSize = MockCalcSrv;
        f->pfnCreateShaderResourceView = MockCreateSrv;
        f->pfnDestroyShaderResourceView = MockDestroySrv;
        f->pfnCalcPrivateRenderTargetViewSize = MockCalcRtv;
        f->pfnCreateRenderTargetView = MockCreateRtv;
        f->pfnDestroyRenderTargetView = MockDestroyRtv;
        f->pfnCalcPrivateDepthStencilViewSize = MockCalcDsv;
        f->pfnCreateDepthStencilView = MockCreateDsv;
        f->pfnDestroyDepthStencilView = MockDestroyDsv;
        f->pfnCalcPrivateBlendStateSize = MockCalcBlend;
        f->pfnCreateBlendState = MockCreateBlend;
        f->pfnDestroyBlendState = MockDestroyBlend;
        f->pfnCalcPrivateDepthStencilStateSize = MockCalcDss;
        f->pfnCreateDepthStencilState = MockCreateDss;
        f->pfnDestroyDepthStencilState = MockDestroyDss;
        f->pfnCalcPrivateRasterizerStateSize = MockCalcRast;
        f->pfnCreateRasterizerState = MockCreateRast;
        f->pfnDestroyRasterizerState = MockDestroyRast;
        f->pfnCalcPrivateSamplerSize = MockCalcSampler;
        f->pfnCreateSampler = MockCreateSampler;
        f->pfnDestroySampler = MockDestroySampler;
        f->pfnCalcPrivateQuerySize = MockCalcQuery;
        f->pfnCreateQuery = MockCreateQuery;
        f->pfnDestroyQuery = MockDestroyQuery;
        f->pfnCheckCounterInfo = MockCheckCounterInfo;
        f->pfnCheckCounter = MockCheckCounter;
        f->pfnSetTextFilterSize = MockSetTextFilterSize;
        f->pfnCheckFormatSupport = MockCheckFormatSupport;
        f->pfnCheckMultisampleQualityLevels = MockCheckMultisample;
        f->pfnRelocateDeviceFuncs = MockRelocateDeviceFuncs;
        f->pfnDestroyDevice = MockDestroyDevice;

        if (is_reactos() && args->pKTCallbacks && args->pKTCallbacks->pfnDeallocateCb
                && !g_mock.deallocate_hooked)
        {
            D3DDDI_DEVICECALLBACKS *writable = (D3DDDI_DEVICECALLBACKS *)args->pKTCallbacks;
            g_mock.original_deallocate = args->pKTCallbacks->pfnDeallocateCb;
            writable->pfnDeallocateCb = MockCountingDeallocate;
            g_mock.deallocate_hooked = TRUE;
        }
        {
            HRESULT context_hr = mock_create_present_context(device);
            if (FAILED(context_hr)) return context_hr;
        }
        return DXGI_STATUS_NO_REDIRECTION;
    }

    if (args->Interface == D3D10_0_DDI_INTERFACE_VERSION
            || args->Interface == D3D10_0_x_DDI_INTERFACE_VERSION
            || args->Interface == D3D10_0_7_DDI_INTERFACE_VERSION)
    {
        /* the Windows runtime bridges D3D11 feature levels over the 10.0 table of the same driver */
        D3D10DDI_DEVICEFUNCS *f = args->pDeviceFuncs;
        ZeroMemory(f, sizeof(*f));
        f->pfnDraw = MockDraw;
        f->pfnStagingResourceMap = MockNoopResourceMap;
        f->pfnStagingResourceUnmap = MockNoopResourceUnmap;
        f->pfnVsSetSamplers = MockSetSamplers;
        f->pfnPsSetSamplers = MockSetSamplers;
        f->pfnGsSetSamplers = MockSetSamplers;
        f->pfnSetRenderTargets = MockSetRenderTargets10;
        f->pfnSetBlendState = MockSetBlendState;
        f->pfnSetDepthStencilState = MockSetDepthStencilState;
        f->pfnSetRasterizerState = MockSetRasterizerState;
        f->pfnClearRenderTargetView = MockClearRenderTargetView;
        f->pfnClearDepthStencilView = MockClearDepthStencilView;
        f->pfnSetPredication = MockSetPredication;
        f->pfnFlush = MockFlush;
        f->pfnResourceCopy = MockResourceCopy;
        f->pfnResourceCopyRegion = MockResourceCopyRegion;
        f->pfnCalcPrivateResourceSize = MockCalcResource10;
        f->pfnCreateResource = MockCreateResource10;
        f->pfnDestroyResource = MockDestroyResource;
        f->pfnCalcPrivateOpenedResourceSize = MockCalcOpenedResource;
        f->pfnOpenResource = MockOpenResource;
        f->pfnCalcPrivateShaderResourceViewSize = MockCalcSrv10;
        f->pfnCreateShaderResourceView = MockCreateSrv10;
        f->pfnDestroyShaderResourceView = MockDestroySrv;
        f->pfnCalcPrivateRenderTargetViewSize = MockCalcRtv;
        f->pfnCreateRenderTargetView = MockCreateRtv;
        f->pfnDestroyRenderTargetView = MockDestroyRtv;
        f->pfnCalcPrivateDepthStencilViewSize = MockCalcDsv10;
        f->pfnCreateDepthStencilView = MockCreateDsv10;
        f->pfnDestroyDepthStencilView = MockDestroyDsv;
        f->pfnCalcPrivateBlendStateSize = MockCalcBlend10;
        f->pfnCreateBlendState = MockCreateBlend10;
        f->pfnDestroyBlendState = MockDestroyBlend;
        f->pfnCalcPrivateDepthStencilStateSize = MockCalcDss;
        f->pfnCreateDepthStencilState = MockCreateDss;
        f->pfnDestroyDepthStencilState = MockDestroyDss;
        f->pfnCalcPrivateRasterizerStateSize = MockCalcRast;
        f->pfnCreateRasterizerState = MockCreateRast;
        f->pfnDestroyRasterizerState = MockDestroyRast;
        f->pfnCalcPrivateSamplerSize = MockCalcSampler;
        f->pfnCreateSampler = MockCreateSampler;
        f->pfnDestroySampler = MockDestroySampler;
        f->pfnCalcPrivateQuerySize = MockCalcQuery;
        f->pfnCreateQuery = MockCreateQuery;
        f->pfnDestroyQuery = MockDestroyQuery;
        f->pfnCheckCounterInfo = MockCheckCounterInfo;
        f->pfnCheckCounter = MockCheckCounter;
        f->pfnSetTextFilterSize = MockSetTextFilterSize;
        f->pfnCheckFormatSupport = MockCheckFormatSupport;
        f->pfnCheckMultisampleQualityLevels = MockCheckMultisample;
        f->pfnDestroyDevice = MockDestroyDevice;
        {
            HRESULT context_hr = mock_create_present_context(device);
            if (FAILED(context_hr)) return context_hr;
        }
        return DXGI_STATUS_NO_REDIRECTION;
    }

    return DXGI_ERROR_UNSUPPORTED;
}

static HRESULT APIENTRY MockCloseAdapter(D3D10DDI_HADAPTER adapter)
{
    g_mock.close_adapter_calls++;
    if (adapter.pDrvPrivate)
        HeapFree(GetProcessHeap(), 0, adapter.pDrvPrivate);
    return S_OK;
}

/* Windows software adapters supply these D3DKMT thunks; shapes follow d3dkmthk.h and Mesa d3d10umd. */
#define MOCK_KMT_MAX_RESOURCES 16
#define MOCK_KMT_MAX_ALLOCS    8
#define MOCK_KMT_MAX_OPENS     16
#define MOCK_KMT_MAX_CONTEXTS  8
#define MOCK_KMT_COMMAND_SIZE  0x1000
#define MOCK_KMT_LIST_LENGTH   0x100
#define MOCK_KMT_MEMORY_SIZE   (1024 * 1024)

typedef struct _MOCK_KMT_RESOURCE
{
    BOOL used;
    D3DKMT_HANDLE resource;
    D3DKMT_HANDLE global_share;
    UINT open_count;
    BYTE *rt_data;
    UINT rt_size;
    BYTE *res_priv;
    UINT res_priv_size;
    UINT num_allocs;
    struct
    {
        BYTE *data;
        BYTE *memory;
        BOOL external_memory;
        UINT size;
        D3DKMT_HANDLE handle;
    } allocs[MOCK_KMT_MAX_ALLOCS];
} MOCK_KMT_RESOURCE;

static MOCK_KMT_RESOURCE g_kmt_resources[MOCK_KMT_MAX_RESOURCES];
static struct
{
    D3DKMT_HANDLE handle;
    MOCK_KMT_RESOURCE *res;
} g_kmt_opens[MOCK_KMT_MAX_OPENS];

typedef struct _MOCK_KMT_CONTEXT
{
    D3DKMT_HANDLE handle;
    BYTE *command;
    D3DDDI_ALLOCATIONLIST *allocations;
    D3DDDI_PATCHLOCATIONLIST *patch_locations;
} MOCK_KMT_CONTEXT;

static MOCK_KMT_CONTEXT g_kmt_contexts[MOCK_KMT_MAX_CONTEXTS];
static D3DKMT_HANDLE g_kmt_next_handle = 0x100;

static D3DKMT_HANDLE mock_kmt_handle(void)
{
    return g_kmt_next_handle += 0x10;
}

static MOCK_KMT_RESOURCE *mock_kmt_find_share(D3DKMT_HANDLE share)
{
    UINT i;
    for (i = 0; i < MOCK_KMT_MAX_RESOURCES; i++)
        if (g_kmt_resources[i].used && g_kmt_resources[i].global_share == share)
            return &g_kmt_resources[i];
    return NULL;
}

static MOCK_KMT_RESOURCE *mock_kmt_find_resource(D3DKMT_HANDLE resource)
{
    UINT i;
    for (i = 0; i < MOCK_KMT_MAX_RESOURCES; i++)
        if (g_kmt_resources[i].used && g_kmt_resources[i].resource == resource)
            return &g_kmt_resources[i];
    return NULL;
}

static MOCK_KMT_CONTEXT *mock_kmt_find_context(D3DKMT_HANDLE handle)
{
    UINT i;
    for (i = 0; i < MOCK_KMT_MAX_CONTEXTS; i++)
        if (g_kmt_contexts[i].handle == handle)
            return &g_kmt_contexts[i];
    return NULL;
}

static void mock_kmt_free_context(MOCK_KMT_CONTEXT *context)
{
    HeapFree(GetProcessHeap(), 0, context->command);
    HeapFree(GetProcessHeap(), 0, context->allocations);
    HeapFree(GetProcessHeap(), 0, context->patch_locations);
    ZeroMemory(context, sizeof(*context));
}

static BOOL mock_kmt_find_allocation(D3DKMT_HANDLE handle, MOCK_KMT_RESOURCE **resource_out, UINT *index_out)
{
    UINT i, j;
    for (i = 0; i < MOCK_KMT_MAX_RESOURCES; i++)
    {
        if (!g_kmt_resources[i].used) continue;
        for (j = 0; j < g_kmt_resources[i].num_allocs; j++)
            if (g_kmt_resources[i].allocs[j].handle == handle)
            {
                *resource_out = &g_kmt_resources[i];
                *index_out = j;
                return TRUE;
            }
    }
    return FALSE;
}

static void mock_kmt_free_resource(MOCK_KMT_RESOURCE *res)
{
    UINT i;
    HeapFree(GetProcessHeap(), 0, res->rt_data);
    HeapFree(GetProcessHeap(), 0, res->res_priv);
    for (i = 0; i < res->num_allocs; i++)
    {
        HeapFree(GetProcessHeap(), 0, res->allocs[i].data);
        if (!res->allocs[i].external_memory)
            HeapFree(GetProcessHeap(), 0, res->allocs[i].memory);
    }
    ZeroMemory(res, sizeof(*res));
}

static void mock_kmt_release_reference(MOCK_KMT_RESOURCE *res)
{
    if (res->open_count)
        --res->open_count;
    if (!res->open_count)
        mock_kmt_free_resource(res);
}

static BYTE *mock_kmt_copy(const VOID *data, UINT size)
{
    BYTE *copy;
    if (!data || !size) return NULL;
    copy = (BYTE *)HeapAlloc(GetProcessHeap(), 0, size);
    if (copy) memcpy(copy, data, size);
    return copy;
}

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdll-attribute-on-redeclaration"
#endif

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTCreateAllocation(D3DKMT_CREATEALLOCATION *args)
{
    MOCK_KMT_RESOURCE *res = NULL;
    UINT i, n;

    if (!args || args->NumAllocations > MOCK_KMT_MAX_ALLOCS)
        return STATUS_INVALID_PARAMETER;
    g_mock.kmt_create_allocation_calls++;

    if (args->hResource)
    {
        res = mock_kmt_find_resource(args->hResource);
        if (!res) return STATUS_INVALID_PARAMETER;
    }
    else
    {
        for (i = 0; i < MOCK_KMT_MAX_RESOURCES; i++)
            if (!g_kmt_resources[i].used)
            {
                res = &g_kmt_resources[i];
                break;
            }
        if (!res) return STATUS_NO_MEMORY;
        ZeroMemory(res, sizeof(*res));
        res->used = TRUE;
        res->resource = mock_kmt_handle();
        args->hResource = res->resource;
        args->hGlobalShare = mock_kmt_handle();
        res->global_share = args->hGlobalShare;
        res->open_count = 1;
        res->rt_size = args->PrivateRuntimeDataSize;
        res->rt_data = mock_kmt_copy(args->pPrivateRuntimeData, args->PrivateRuntimeDataSize);
        res->res_priv_size = args->PrivateDriverDataSize;
        res->res_priv = mock_kmt_copy(args->pPrivateDriverData, args->PrivateDriverDataSize);
    }

    n = res->num_allocs;
    for (i = 0; i < args->NumAllocations && n + i < MOCK_KMT_MAX_ALLOCS; i++)
    {
        D3DDDI_ALLOCATIONINFO *info = &args->pAllocationInfo[i];
        res->allocs[n + i].size = info->PrivateDriverDataSize;
        res->allocs[n + i].data = mock_kmt_copy(info->pPrivateDriverData, info->PrivateDriverDataSize);
        res->allocs[n + i].memory = (BYTE *)(ULONG_PTR)info->pSystemMem;
        res->allocs[n + i].external_memory = info->pSystemMem != NULL;
        res->allocs[n + i].handle = mock_kmt_handle();
        info->hAllocation = res->allocs[n + i].handle;
    }
    res->num_allocs = n + i;
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTQueryResourceInfo(D3DKMT_QUERYRESOURCEINFO *args)
{
    MOCK_KMT_RESOURCE *res;
    UINT i, total = 0, copy;

    if (!args) return STATUS_INVALID_PARAMETER;
    res = mock_kmt_find_share(args->hGlobalShare);
    if (!res) return STATUS_INVALID_PARAMETER;

    if (args->pPrivateRuntimeData && res->rt_data)
    {
        copy = res->rt_size < args->PrivateRuntimeDataSize ? res->rt_size : args->PrivateRuntimeDataSize;
        memcpy(args->pPrivateRuntimeData, res->rt_data, copy);
    }
    args->PrivateRuntimeDataSize = res->rt_size;
    for (i = 0; i < res->num_allocs; i++)
        total += res->allocs[i].size;
    args->TotalPrivateDriverDataSize = total;
    args->ResourcePrivateDriverDataSize = res->res_priv_size;
    args->NumAllocations = res->num_allocs;
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTOpenResource(D3DKMT_OPENRESOURCE *args)
{
    MOCK_KMT_RESOURCE *res;
    UINT i, written = 0, copy;

    if (!args) return STATUS_INVALID_PARAMETER;
    res = mock_kmt_find_share(args->hGlobalShare);
    if (!res) return STATUS_INVALID_PARAMETER;

    if (args->pPrivateRuntimeData && res->rt_data)
    {
        copy = res->rt_size < args->PrivateRuntimeDataSize ? res->rt_size : args->PrivateRuntimeDataSize;
        memcpy(args->pPrivateRuntimeData, res->rt_data, copy);
    }
    if (args->pResourcePrivateDriverData && res->res_priv)
    {
        copy = res->res_priv_size < args->ResourcePrivateDriverDataSize
                ? res->res_priv_size : args->ResourcePrivateDriverDataSize;
        memcpy(args->pResourcePrivateDriverData, res->res_priv, copy);
    }
    for (i = 0; i < res->num_allocs; i++)
    {
        if (res->allocs[i].size > UINT_MAX - written)
            return STATUS_INTEGER_OVERFLOW;
        written += res->allocs[i].size;
    }
    if (args->NumAllocations < res->num_allocs || !args->pOpenAllocationInfo ||
            (written && (!args->pTotalPrivateDriverDataBuffer ||
             args->TotalPrivateDriverDataBufferSize < written)))
    {
        return STATUS_INVALID_PARAMETER;
    }
    written = 0;
    for (i = 0; i < res->num_allocs; i++)
    {
        D3DDDI_OPENALLOCATIONINFO *open = &args->pOpenAllocationInfo[i];
        open->hAllocation = res->allocs[i].handle;
        open->PrivateDriverDataSize = res->allocs[i].size;
        open->pPrivateDriverData = res->allocs[i].size
                ? (BYTE *)args->pTotalPrivateDriverDataBuffer + written : NULL;
        if (res->allocs[i].size && res->allocs[i].data)
            memcpy((VOID *)open->pPrivateDriverData, res->allocs[i].data, res->allocs[i].size);
        written += res->allocs[i].size;
    }
    args->NumAllocations = res->num_allocs;
    args->PrivateRuntimeDataSize = res->rt_size;
    args->ResourcePrivateDriverDataSize = res->res_priv_size;
    args->TotalPrivateDriverDataBufferSize = written;
    /* Every open is its own kernel object; destroying it must not disturb the
     * resource it references. */
    for (i = 0; i < MOCK_KMT_MAX_OPENS; i++)
    {
        if (!g_kmt_opens[i].handle)
        {
            g_kmt_opens[i].handle = mock_kmt_handle();
            g_kmt_opens[i].res = res;
            args->hResource = g_kmt_opens[i].handle;
            ++res->open_count;
            ++g_mock.kmt_open_instances;
            return STATUS_SUCCESS;
        }
    }
    return STATUS_NO_MEMORY;
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTDestroyAllocation(CONST D3DKMT_DESTROYALLOCATION *args)
{
    UINT i;
    if (!args) return STATUS_INVALID_PARAMETER;
    ++g_mock.kmt_destroy_calls;
    ++g_mock.deallocate_count;
    for (i = 0; i < MOCK_KMT_MAX_OPENS; i++)
    {
        if (g_kmt_opens[i].handle == args->hResource)
        {
            /* An open reference is dropped; the shared resource itself is
             * freed only when its last reference goes away. */
            MOCK_KMT_RESOURCE *res = g_kmt_opens[i].res;
            g_kmt_opens[i].handle = 0;
            g_kmt_opens[i].res = NULL;
            if (res && res->used)
                mock_kmt_release_reference(res);
            return STATUS_SUCCESS;
        }
    }
    for (i = 0; i < MOCK_KMT_MAX_RESOURCES; i++)
        if (g_kmt_resources[i].used && g_kmt_resources[i].resource == args->hResource)
        {
            mock_kmt_release_reference(&g_kmt_resources[i]);
            return STATUS_SUCCESS;
        }
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTQueryAdapterInfo(CONST D3DKMT_QUERYADAPTERINFO *args)
{
    if (!args) return STATUS_INVALID_PARAMETER;
    switch (args->Type)
    {
    case KMTQAITYPE_UMDRIVERNAME:
    {
        D3DKMT_UMDFILENAMEINFO *info = (D3DKMT_UMDFILENAMEINFO *)args->pPrivateDriverData;
        HMODULE self;
        if (info->Version != KMTUMDVERSION_DX10 && info->Version != KMTUMDVERSION_DX11)
            return STATUS_INVALID_PARAMETER;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                (LPCWSTR)&D3DKMTQueryAdapterInfo, &self))
            return STATUS_UNSUCCESSFUL;
        if (!GetModuleFileNameW(self, info->UmdFileName, MAX_PATH))
            return STATUS_UNSUCCESSFUL;
        return STATUS_SUCCESS;
    }
    case KMTQAITYPE_GETSEGMENTSIZE:
    {
        D3DKMT_SEGMENTSIZEINFO *info = (D3DKMT_SEGMENTSIZEINFO *)args->pPrivateDriverData;
        info->DedicatedVideoMemorySize = 0;
        info->DedicatedSystemMemorySize = 0;
        info->SharedSystemMemorySize = 3ULL * 1024ULL * 1024ULL * 1024ULL;
        return STATUS_SUCCESS;
    }
    case KMTQAITYPE_CHECKDRIVERUPDATESTATUS:
        *(BOOL *)args->pPrivateDriverData = FALSE;
        return STATUS_SUCCESS;
    case KMTQAITYPE_DRIVERVERSION:
        *(D3DKMT_DRIVERVERSION *)args->pPrivateDriverData = KMT_DRIVERVERSION_WDDM_1_0;
        return STATUS_SUCCESS;
    case KMTQAITYPE_PHYSICALADAPTERCOUNT:
        *(UINT *)args->pPrivateDriverData = 1;
        return STATUS_SUCCESS;
    case KMTQAITYPE_PHYSICALADAPTERDEVICEIDS:
        ZeroMemory(args->pPrivateDriverData, args->PrivateDriverDataSize);
        return STATUS_SUCCESS;
    default:
        ZeroMemory(args->pPrivateDriverData, args->PrivateDriverDataSize);
        return STATUS_NOT_IMPLEMENTED;
    }
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTGetDeviceState(D3DKMT_GETDEVICESTATE *args)
{
    if (!args) return STATUS_INVALID_PARAMETER;
    switch (args->StateType)
    {
    case D3DKMT_DEVICESTATE_EXECUTION:
        args->ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
        return STATUS_SUCCESS;
    case D3DKMT_DEVICESTATE_PRESENT:
        ZeroMemory(&args->PresentState.PresentStats, sizeof(args->PresentState.PresentStats));
        return STATUS_SUCCESS;
    case D3DKMT_DEVICESTATE_RESET:
        args->ResetState.Value = 0;
        return STATUS_SUCCESS;
    default:
        return STATUS_INVALID_PARAMETER;
    }
}

static NTSTATUS APIENTRY mock_kmt_open_adapter(D3DKMT_HANDLE *out)
{
    g_mock.kmt_open_adapter_calls++;
    *out = mock_kmt_handle();
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *args)
{
    NTSTATUS status;
    if (!args) return STATUS_INVALID_PARAMETER;
    status = mock_kmt_open_adapter(&args->hAdapter);
    args->AdapterLuid.LowPart = 0;
    args->AdapterLuid.HighPart = 0;
    args->VidPnSourceId = 1;
    return status;
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTOpenAdapterFromDeviceName(D3DKMT_OPENADAPTERFROMDEVICENAME *args)
{
    if (!args) return STATUS_INVALID_PARAMETER;
    args->AdapterLuid.LowPart = 0;
    args->AdapterLuid.HighPart = 0;
    return mock_kmt_open_adapter(&args->hAdapter);
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTCreateDevice(D3DKMT_CREATEDEVICE *args)
{
    if (!args) return STATUS_INVALID_PARAMETER;
    g_mock.kmt_create_device_calls++;
    args->hDevice = mock_kmt_handle();
    return STATUS_SUCCESS;
}

#define MOCK_KMT_SUCCESS(name, paramtype) \
    __declspec(dllexport) NTSTATUS APIENTRY name(paramtype *args) \
    { \
        (void)args; \
        return STATUS_SUCCESS; \
    }

#define MOCK_KMT_UNIMPLEMENTED(name, paramtype) \
    __declspec(dllexport) NTSTATUS APIENTRY name(paramtype *args) \
    { \
        (void)args; \
        return STATUS_NOT_IMPLEMENTED; \
    }

MOCK_KMT_SUCCESS(D3DKMTCloseAdapter, CONST D3DKMT_CLOSEADAPTER)
MOCK_KMT_SUCCESS(D3DKMTDestroyDevice, CONST D3DKMT_DESTROYDEVICE)
MOCK_KMT_SUCCESS(D3DKMTWaitForVerticalBlankEvent, CONST D3DKMT_WAITFORVERTICALBLANKEVENT)

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTCreateContext(D3DKMT_CREATECONTEXT *args)
{
    UINT i;
    MOCK_KMT_CONTEXT *context = NULL;

    if (!args) return STATUS_INVALID_PARAMETER;
    g_mock.kmt_create_context_calls++;
    for (i = 0; i < MOCK_KMT_MAX_CONTEXTS; i++)
        if (!g_kmt_contexts[i].handle)
        {
            context = &g_kmt_contexts[i];
            break;
        }
    if (!context) return STATUS_NO_MEMORY;
    context->command = (BYTE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, MOCK_KMT_COMMAND_SIZE);
    context->allocations = (D3DDDI_ALLOCATIONLIST *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
            MOCK_KMT_LIST_LENGTH * sizeof(*context->allocations));
    context->patch_locations = (D3DDDI_PATCHLOCATIONLIST *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
            MOCK_KMT_LIST_LENGTH * sizeof(*context->patch_locations));
    if (!context->command || !context->allocations || !context->patch_locations)
    {
        mock_kmt_free_context(context);
        return STATUS_NO_MEMORY;
    }
    context->handle = mock_kmt_handle();
    args->hContext = context->handle;
    args->pCommandBuffer = context->command;
    args->CommandBufferSize = MOCK_KMT_COMMAND_SIZE;
    args->pAllocationList = context->allocations;
    args->AllocationListSize = MOCK_KMT_LIST_LENGTH;
    args->pPatchLocationList = context->patch_locations;
    args->PatchLocationListSize = MOCK_KMT_LIST_LENGTH;
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTDestroyContext(CONST D3DKMT_DESTROYCONTEXT *args)
{
    MOCK_KMT_CONTEXT *context;
    if (!args) return STATUS_INVALID_PARAMETER;
    context = mock_kmt_find_context(args->hContext);
    if (!context) return STATUS_INVALID_PARAMETER;
    mock_kmt_free_context(context);
    return STATUS_SUCCESS;
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTCreateSynchronizationObject(D3DKMT_CREATESYNCHRONIZATIONOBJECT *args)
{
    if (!args) return STATUS_INVALID_PARAMETER;
    g_mock.kmt_sync_calls++;
    args->hSyncObject = mock_kmt_handle();
    return STATUS_SUCCESS;
}

MOCK_KMT_SUCCESS(D3DKMTDestroySynchronizationObject, CONST D3DKMT_DESTROYSYNCHRONIZATIONOBJECT)
MOCK_KMT_UNIMPLEMENTED(D3DKMTEscape, CONST D3DKMT_ESCAPE)
MOCK_KMT_UNIMPLEMENTED(D3DKMTGetContextSchedulingPriority, D3DKMT_GETCONTEXTSCHEDULINGPRIORITY)

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTGetDisplayModeList(D3DKMT_GETDISPLAYMODELIST *args)
{
    D3DKMT_DISPLAYMODE *mode;

    if (!args) return STATUS_INVALID_PARAMETER;
    g_mock.kmt_display_modes_calls++;
    if (!args->pModeList || !args->ModeCount)
    {
        args->ModeCount = 1;
        return STATUS_SUCCESS;
    }
    mode = &args->pModeList[0];
    ZeroMemory(mode, sizeof(*mode));
    mode->Width = 1024;
    mode->Height = 768;
    mode->Format = D3DDDIFMT_A8R8G8B8;
    mode->IntegerRefreshRate = 60;
    mode->RefreshRate.Numerator = 60;
    mode->RefreshRate.Denominator = 1;
    mode->ScanLineOrdering = D3DDDI_VSSLO_PROGRESSIVE;
    mode->DisplayOrientation = D3DDDI_ROTATION_IDENTITY;
    args->ModeCount = 1;
    return STATUS_SUCCESS;
}

MOCK_KMT_UNIMPLEMENTED(D3DKMTGetMultisampleMethodList, D3DKMT_GETMULTISAMPLEMETHODLIST)
MOCK_KMT_UNIMPLEMENTED(D3DKMTGetRuntimeData, CONST D3DKMT_GETRUNTIMEDATA)
MOCK_KMT_UNIMPLEMENTED(D3DKMTGetSharedPrimaryHandle, D3DKMT_GETSHAREDPRIMARYHANDLE)

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTLock(D3DKMT_LOCK *args)
{
    MOCK_KMT_RESOURCE *res = NULL;
    UINT index = 0;

    if (!args) return STATUS_INVALID_PARAMETER;
    g_mock.kmt_lock_calls++;
    if (!mock_kmt_find_allocation(args->hAllocation, &res, &index))
        return STATUS_INVALID_PARAMETER;
    if (!res->allocs[index].memory)
    {
        res->allocs[index].memory = (BYTE *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, MOCK_KMT_MEMORY_SIZE);
        res->allocs[index].external_memory = FALSE;
    }
    if (!res->allocs[index].memory) return STATUS_NO_MEMORY;
    args->pData = res->allocs[index].memory;
    args->GpuVirtualAddress = 0;
    return STATUS_SUCCESS;
}
__declspec(dllexport) NTSTATUS APIENTRY D3DKMTPresent(D3DKMT_PRESENT *args)
{
    MOCK_KMT_RESOURCE *res = NULL;
    UINT index = 0;

    if (!args || !args->hSource) return STATUS_INVALID_PARAMETER;
    g_mock.kmt_present_calls++;
    if (!mock_kmt_find_allocation(args->hSource, &res, &index))
        return STATUS_INVALID_PARAMETER;
    if (res->allocs[index].memory && res->allocs[index].data
            && res->allocs[index].size >= sizeof(SOFTGPU_SWD3D_ALLOCATION_DATA))
    {
        SOFTGPU_SWD3D_ALLOCATION_DATA *priv = (SOFTGPU_SWD3D_ALLOCATION_DATA *)res->allocs[index].data;
        if (priv->Magic == SOFTGPU_SWD3D_ALLOCATION_MAGIC
                && priv->Version == SOFTGPU_SWD3D_ALLOCATION_VERSION && priv->ByteSize >= 4)
        {
            memcpy(g_mock.kmt_present_pixel, res->allocs[index].memory, sizeof(g_mock.kmt_present_pixel));
            g_mock.kmt_present_pixel_valid = TRUE;
        }
    }
    return STATUS_SUCCESS;
}
MOCK_KMT_UNIMPLEMENTED(D3DKMTQueryAllocationResidency, CONST D3DKMT_QUERYALLOCATIONRESIDENCY)

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTRender(D3DKMT_RENDER *args)
{
    MOCK_KMT_CONTEXT *context;

    if (!args) return STATUS_INVALID_PARAMETER;
    g_mock.kmt_render_calls++;
    context = mock_kmt_find_context(args->hContext);
    if (!context) return STATUS_INVALID_PARAMETER;
    ZeroMemory(context->command, MOCK_KMT_COMMAND_SIZE);
    ZeroMemory(context->allocations, MOCK_KMT_LIST_LENGTH * sizeof(*context->allocations));
    ZeroMemory(context->patch_locations, MOCK_KMT_LIST_LENGTH * sizeof(*context->patch_locations));
    args->pNewCommandBuffer = context->command;
    args->NewCommandBufferSize = MOCK_KMT_COMMAND_SIZE;
    args->pNewAllocationList = context->allocations;
    args->NewAllocationListSize = MOCK_KMT_LIST_LENGTH;
    args->pNewPatchLocationList = context->patch_locations;
    args->NewPatchLocationListSize = MOCK_KMT_LIST_LENGTH;
    return STATUS_SUCCESS;
}
MOCK_KMT_UNIMPLEMENTED(D3DKMTSetAllocationPriority, CONST D3DKMT_SETALLOCATIONPRIORITY)
MOCK_KMT_UNIMPLEMENTED(D3DKMTSetContextSchedulingPriority, CONST D3DKMT_SETCONTEXTSCHEDULINGPRIORITY)
MOCK_KMT_UNIMPLEMENTED(D3DKMTSetDisplayMode, CONST D3DKMT_SETDISPLAYMODE)
MOCK_KMT_UNIMPLEMENTED(D3DKMTSetDisplayPrivateDriverFormat, CONST D3DKMT_SETDISPLAYPRIVATEDRIVERFORMAT)
MOCK_KMT_UNIMPLEMENTED(D3DKMTSetGammaRamp, CONST D3DKMT_SETGAMMARAMP)
MOCK_KMT_UNIMPLEMENTED(D3DKMTSetVidPnSourceOwner, CONST D3DKMT_SETVIDPNSOURCEOWNER)
MOCK_KMT_UNIMPLEMENTED(D3DKMTSignalSynchronizationObject, CONST D3DKMT_SIGNALSYNCHRONIZATIONOBJECT)
MOCK_KMT_UNIMPLEMENTED(D3DKMTUnlock, CONST D3DKMT_UNLOCK)
MOCK_KMT_UNIMPLEMENTED(D3DKMTWaitForSynchronizationObject, CONST D3DKMT_WAITFORSYNCHRONIZATIONOBJECT)

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTCreateAllocation2(D3DKMT_CREATEALLOCATION *args)
{
    return D3DKMTCreateAllocation(args);
}

__declspec(dllexport) NTSTATUS APIENTRY D3DKMTOpenResource2(D3DKMT_OPENRESOURCE *args)
{
    return D3DKMTOpenResource(args);
}

/* not declared in this tree's d3dkmthk.h; same single-argument thunk shape */
#define MOCK_KMT_UNTYPED(name) \
    __declspec(dllexport) NTSTATUS APIENTRY name(void *args) \
    { \
        (void)args; \
        return STATUS_NOT_IMPLEMENTED; \
    }

MOCK_KMT_UNTYPED(D3DKMTGetDeviceSchedulingPriority)
MOCK_KMT_UNTYPED(D3DKMTSetDeviceSchedulingPriority)

#if defined(__clang__)
#pragma clang diagnostic pop
#endif

__declspec(dllexport) HRESULT APIENTRY OpenAdapter10_2(D3D10DDIARG_OPENADAPTER *args)
{
    MOCK_ADAPTER *a;
    if (!args || !args->pAdapterFuncs_2) return E_INVALIDARG;
    g_mock.open_adapter_calls++;
    g_mock.open_iface = args->Interface;
    g_mock.open_version = args->Version;
    a = (MOCK_ADAPTER *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*a));
    if (!a) return E_OUTOFMEMORY;
    a->magic = 0x30314433;
    args->hAdapter.pDrvPrivate = a;
    args->pAdapterFuncs_2->pfnCalcPrivateDeviceSize = MockCalcPrivateDeviceSize;
    args->pAdapterFuncs_2->pfnCreateDevice = MockCreateDevice;
    args->pAdapterFuncs_2->pfnCloseAdapter = MockCloseAdapter;
    args->pAdapterFuncs_2->pfnGetSupportedVersions = MockGetSupportedVersions;
    args->pAdapterFuncs_2->pfnGetCaps = MockGetCaps;
    return S_OK;
}


typedef HRESULT (WINAPI *GETRESOURCEHANDLES)(HANDLE, HANDLE, D3DKMT_HANDLE *, D3DKMT_HANDLE *);

static GETRESOURCEHANDLES mock_get_handles(void)
{
    HMODULE runtime = GetModuleHandleW(L"d3dumdrt.dll");
    return runtime ? (GETRESOURCEHANDLES)GetProcAddress(runtime, "D3DUmdRtGetResourceHandles") : NULL;
}

static ID3D11Device *mock_create_device_level(HMODULE self_mod, D3D_FEATURE_LEVEL level,
        ID3D11DeviceContext **ctx_out, HRESULT *hr_out)
{
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *ctx = NULL;
    D3D_FEATURE_LEVEL fl = 0;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_SOFTWARE, self_mod, 0,
            &level, 1, D3D11_SDK_VERSION, &device, &fl, &ctx);
    if (hr == E_NOTIMPL)
    {
        skip("software UMD adapter creation is not implemented on this system\n");
        *hr_out = hr;
        return NULL;
    }
    if (FAILED(hr))
    {
        UINT i;
        char types[ARRAYSIZE(g_mock.caps_types) * 9 + 1] = "";
        for (i = 0; i < g_mock.caps_types_count; i++)
        {
            char one[16];
            sprintf(one, "%s%x", i ? "," : "", g_mock.caps_types[i]);
            strcat(types, one);
        }
        ok(SUCCEEDED(hr), "mock device creation failed: 0x%08lx\n"
                "open=%u versions=%u caps=%u[%s] calcsize=%u createdevice=%u contexts=%u/%u iface=%x\n",
                (ULONG)hr, g_mock.open_adapter_calls, g_mock.get_versions_calls, g_mock.getcaps_calls,
                types, g_mock.calc_size_calls, g_mock.create_device_calls,
                g_mock.create_context_cb_calls, g_mock.destroy_context_cb_calls, g_mock.open_iface);
    }
    else
    {
        ok(SUCCEEDED(hr), "mock device creation failed: 0x%08lx\n", (ULONG)hr);
    }
    ok(g_mock.create_device_interface != 0, "runtime never called the driver's CreateDevice\n");
    if (FAILED(hr))
    {
        if (ctx) ID3D11DeviceContext_Release(ctx);
        if (device) ID3D11Device_Release(device);
        *hr_out = hr;
        return NULL;
    }
    *ctx_out = ctx;
    *hr_out = hr;
    return device;
}

static IDXGIFactory2 *mock_factory2(ID3D11Device *device)
{
    IDXGIDevice *dxgi = NULL;
    IDXGIAdapter *adapter = NULL;
    IDXGIFactory2 *factory = NULL;
    HRESULT hr;

    hr = ID3D11Device_QueryInterface(device, &IID_IDXGIDevice, (void **)&dxgi);
    ok(SUCCEEDED(hr) && dxgi != NULL, "IDXGIDevice query failed: 0x%08lx\n", (ULONG)hr);
    if (dxgi)
        hr = IDXGIDevice_GetAdapter(dxgi, &adapter);
    ok(SUCCEEDED(hr) && adapter != NULL, "adapter query failed: 0x%08lx\n", (ULONG)hr);
    if (adapter)
        hr = IDXGIAdapter_GetParent(adapter, &IID_IDXGIFactory2, (void **)&factory);
    ok(SUCCEEDED(hr) && factory != NULL, "IDXGIFactory2 query failed: 0x%08lx\n", (ULONG)hr);
    if (adapter) IDXGIAdapter_Release(adapter);
    if (dxgi) IDXGIDevice_Release(dxgi);
    return factory;
}

static HWND mock_test_window(void)
{
    WNDCLASSW cls = {0};
    HINSTANCE instance = GetModuleHandleW(NULL);

    cls.lpfnWndProc = DefWindowProcW;
    cls.hInstance = instance;
    cls.lpszClassName = L"d3d11apitest-window";
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return NULL;
    return CreateWindowExW(WS_EX_TOOLWINDOW, cls.lpszClassName, L"d3d11-apitest", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            100, 100, 64, 64, NULL, NULL, instance, NULL);
}

static void mock_reset_observations(void)
{
    HANDLE runtime_device = g_mock.runtime_device;
    D3D10DDI_HRTCORELAYER runtime_core = g_mock.runtime_core;
    const D3DDDI_DEVICECALLBACKS *kt_callbacks = g_mock.kt_callbacks;
    PFND3D10DDI_SETERROR_CB set_error = g_mock.set_error;
    const DXGI_DDI_BASE_CALLBACKS *dxgi_callbacks = g_mock.dxgi_callbacks;
    PFND3DDDI_DEALLOCATECB original_deallocate = g_mock.original_deallocate;
    BOOL deallocate_hooked = g_mock.deallocate_hooked;

    ZeroMemory(&g_mock, sizeof(g_mock));
    g_mock.runtime_device = runtime_device;
    g_mock.runtime_core = runtime_core;
    g_mock.kt_callbacks = kt_callbacks;
    g_mock.set_error = set_error;
    g_mock.dxgi_callbacks = dxgi_callbacks;
    g_mock.original_deallocate = original_deallocate;
    g_mock.deallocate_hooked = deallocate_hooked;
}

static void mock_wait_for_composition(void)
{
    typedef HRESULT (WINAPI *DwmIsCompositionEnabledFn)(BOOL *);
    HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
    DwmIsCompositionEnabledFn is_enabled = NULL;
    UINT i;

    if (dwm)
        is_enabled = (DwmIsCompositionEnabledFn)(void *)GetProcAddress(dwm, "DwmIsCompositionEnabled");
    if (!is_enabled)
        return;
    for (i = 0; i < 80; ++i)
    {
        BOOL enabled = FALSE;
        if (SUCCEEDED(is_enabled(&enabled)) && enabled)
            break;
        Sleep(250);
    }
    FreeLibrary(dwm);
}

static UINT mock_channel_delta(UINT actual, UINT expected)
{
    return actual > expected ? actual - expected : expected - actual;
}

static BOOL mock_write_frame_probe(UINT x, UINT y, BYTE red, BYTE green, BYTE blue)
{
    MOCK_RESOURCE *resource = (MOCK_RESOURCE *)g_mock.cleared_resource;
    BYTE *pixel;

    if (!resource || resource->magic != MOCK_RESOURCE_MAGIC || !resource->pixels ||
        x >= resource->width || y >= resource->height ||
        (SIZE_T)y * resource->pitch + x * 4 + 4 > resource->pixel_size)
    {
        return FALSE;
    }
    pixel = resource->pixels + (SIZE_T)y * resource->pitch + x * 4;
    if (resource->format == DXGI_FORMAT_B8G8R8A8_UNORM ||
        resource->format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
        resource->format == DXGI_FORMAT_B8G8R8X8_UNORM ||
        resource->format == DXGI_FORMAT_B8G8R8X8_UNORM_SRGB)
    {
        pixel[0] = blue;
        pixel[1] = green;
        pixel[2] = red;
    }
    else
    {
        pixel[0] = red;
        pixel[1] = green;
        pixel[2] = blue;
    }
    pixel[3] = 255;
    return TRUE;
}

/* A caller-supplied module is a real UMD; its present path must transport the rendered frame. */
static void test_software_present_transport(ID3D11Device *device, ID3D11DeviceContext *ctx)
{
    static const FLOAT color[4] = { 0.25f, 0.5f, 0.75f, 1.0f };
    IDXGIFactory2 *factory = NULL;
    IDXGIFactory *factory1 = NULL;
    IDXGISwapChain *chain = NULL;
    IDXGISwapChain1 *composition_chain = NULL;
    ID3D11Texture2D *buffer = NULL;
    ID3D11RenderTargetView *view = NULL;
    DXGI_SWAP_CHAIN_DESC1 desc = {0};
    DXGI_SWAP_CHAIN_DESC window_desc = {0};
    HWND window = NULL;
    HRESULT hr;

    mock_reset_observations();
    mock_wait_for_composition();
    factory = mock_factory2(device);
    if (!factory)
        goto out;

    desc.Width = 16;
    desc.Height = 16;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    hr = IDXGIFactory2_CreateSwapChainForComposition(factory, (IUnknown *)device, &desc, NULL, &composition_chain);
    trace("software composition chain: hr=0x%08lx\n", (ULONG)hr);
    ok(hr == DXGI_ERROR_INVALID_CALL, "software composition chain returned 0x%08lx\n", (ULONG)hr);
    if (composition_chain)
    {
        IDXGISwapChain1_Release(composition_chain);
        composition_chain = NULL;
    }
    {
        window = mock_test_window();
        ok(window != NULL, "software UMD test window creation failed: %lu\n", GetLastError());
        if (!window)
            goto out;
        hr = IDXGIFactory2_QueryInterface(factory, &IID_IDXGIFactory, (void **)&factory1);
        ok(hr == S_OK && factory1 != NULL, "IDXGIFactory query failed: 0x%08lx\n", (ULONG)hr);
        if (!factory1)
            goto out;
        {
            RECT client = {0};
            UINT width;
            UINT height;

            ok(GetClientRect(window, &client) != 0, "GetClientRect failed for the software test window\n");
            width = client.right > client.left ? client.right - client.left : 0;
            height = client.bottom > client.top ? client.bottom - client.top : 0;
            ok(width >= 16 && height >= 16, "software test window client is too small: %ux%u\n", width, height);
            window_desc.BufferDesc.Width = width;
            window_desc.BufferDesc.Height = height;
        }
        window_desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        window_desc.SampleDesc.Count = 1;
        window_desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        window_desc.BufferCount = 1;
        window_desc.OutputWindow = window;
        window_desc.Windowed = TRUE;
        window_desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        hr = IDXGIFactory_CreateSwapChain(factory1, (IUnknown *)device, &window_desc, &chain);
        trace("software windowed chain: hr=0x%08lx\n", (ULONG)hr);
        if (window)
        {
            DWORD session = 0;
            ProcessIdToSessionId(GetCurrentProcessId(), &session);
            trace("software window: visible=%d iconic=%d session=%lu\n",
                    IsWindowVisible(window), IsIconic(window), (ULONG)session);
        }
        ok(hr == S_OK && chain != NULL, "software UMD windowed chain creation failed: 0x%08lx\n", (ULONG)hr);
    }
    if (!chain)
        goto out;

    hr = IDXGISwapChain_GetBuffer(chain, 0, &IID_ID3D11Texture2D, (void **)&buffer);
    ok(hr == S_OK && buffer != NULL, "swap chain GetBuffer failed: 0x%08lx\n", (ULONG)hr);
    if (buffer)
        hr = ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)buffer, NULL, &view);
    ok(hr == S_OK && view != NULL, "back buffer RTV creation failed: 0x%08lx\n", (ULONG)hr);
    if (!view)
        goto out;

    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &view, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(ctx, view, color);
    ok(mock_write_frame_probe(8, 8, 201, 37, 99),
            "could not write the non-uniform probe pixel into the CPU frame\n");
    hr = IDXGISwapChain_Present(chain, 0, 0);
    trace("software present hr: 0x%08lx\n", (ULONG)hr);
    ok(hr != DXGI_STATUS_OCCLUDED, "software UMD presentation was occluded\n");
    if (hr == DXGI_STATUS_OCCLUDED)
        goto out;
    ok(SUCCEEDED(hr), "software UMD Present failed: 0x%08lx\n", (ULONG)hr);
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    if (FAILED(hr))
        goto out;

    ok(g_mock.clear_rtv_calls != 0, "the UMD clear entry point did not run\n");
    ok(g_mock.cleared_resource != NULL, "the clear did not reach a mock resource\n");
    ok(g_mock.present_calls != 0, "the UMD DXGI Present entry point did not run\n");
    ok(g_mock.presented_resource != NULL, "the UMD Present entry point received no source resource\n");
    ok(g_mock.presented_color_valid,
            "the presented resource does not carry the cleared frame color (cleared=%p copy %p->%p presented=%p)\n",
            g_mock.cleared_resource, g_mock.copy_source, g_mock.copy_destination, g_mock.presented_resource);
    ok(g_mock.allocate_shared_resource_calls == 0,
            "a no-redirection software device used the shared allocation path %u times\n",
            g_mock.allocate_shared_resource_calls);
    ok(g_mock.allocate_present_resource_calls != 0,
            "the software UMD did not allocate a presentable CPU frame\n");
    ok(g_mock.copy_resource_calls + g_mock.copy_region_calls + g_mock.blt_calls == 0,
            "the runtime inserted %u frame-transport copies before driver presentation\n",
            g_mock.copy_resource_calls + g_mock.copy_region_calls + g_mock.blt_calls);
    ok(g_mock.gdi_present_calls != 0,
            "the software UMD did not use the CPU present context for GDI frame transport\n");
    ok(g_mock.gdi_present_failures == 0,
            "the software UMD GDI frame transport failed %u times\n", g_mock.gdi_present_failures);
    ok(g_mock.gdi_present_window == window,
            "the CPU present context supplied window %p instead of %p\n",
            g_mock.gdi_present_window, window);
    ok(g_mock.present_callback_calls == 0,
            "the software UMD used the kernel present callback despite successful CPU frame transport\n");
    ok(g_mock.cpu_present_calls == 0,
            "the UMD used its local fallback despite allocating a presentable CPU frame\n");
    ok(g_mock.presented_resource == g_mock.cleared_resource,
            "UMD Present received %p instead of the cleared back buffer %p\n",
            g_mock.presented_resource, g_mock.cleared_resource);
    {
        HDC hdc = GetDC(window);
        COLORREF probe = hdc ? GetPixel(hdc, 8, 8) : CLR_INVALID;
        COLORREF uniform = hdc ? GetPixel(hdc, 2, 2) : CLR_INVALID;
        UINT probe_red = probe != CLR_INVALID ? GetRValue(probe) : 0;
        UINT probe_green = probe != CLR_INVALID ? GetGValue(probe) : 0;
        UINT probe_blue = probe != CLR_INVALID ? GetBValue(probe) : 0;
        UINT uniform_red = uniform != CLR_INVALID ? GetRValue(uniform) : 0;
        UINT uniform_green = uniform != CLR_INVALID ? GetGValue(uniform) : 0;
        UINT uniform_blue = uniform != CLR_INVALID ? GetBValue(uniform) : 0;

        trace("software window pixels: dc=%p probe=0x%08lx rgb=%u,%u,%u uniform=0x%08lx rgb=%u,%u,%u\n",
                hdc, (ULONG)probe, probe_red, probe_green, probe_blue,
                (ULONG)uniform, uniform_red, uniform_green, uniform_blue);
        ok(probe != CLR_INVALID && uniform != CLR_INVALID,
                "could not read the software-presented window pixels: probe=0x%08lx uniform=0x%08lx\n",
                (ULONG)probe, (ULONG)uniform);
        ok(mock_channel_delta(probe_red, 201) <= 1 && mock_channel_delta(probe_green, 37) <= 1 &&
                mock_channel_delta(probe_blue, 99) <= 1,
                "probe pixel rgb=%u,%u,%u instead of the non-uniform frame pixel 201,37,99\n",
                probe_red, probe_green, probe_blue);
        ok(mock_channel_delta(uniform_red, 64) <= 1 && mock_channel_delta(uniform_green, 128) <= 1 &&
                mock_channel_delta(uniform_blue, 191) <= 1,
                "uniform pixel rgb=%u,%u,%u instead of the clear color 64,128,191\n",
                uniform_red, uniform_green, uniform_blue);
        if (hdc)
            ReleaseDC(window, hdc);
    }

    if (is_reactos())
    {
        UINT before = 0, after = 0;
        hr = IDXGISwapChain_GetLastPresentCount(chain, &before);
        ok(hr == S_OK, "GetLastPresentCount before rejected callback returned %#lx\n", (ULONG)hr);
        g_mock.reject_present_source = TRUE;
        g_mock.present_callback_hr = S_OK;
        hr = IDXGISwapChain_Present(chain, 0, 0);
        g_mock.reject_present_source = FALSE;
        ok(g_mock.present_callback_hr == E_INVALIDARG, "missing source callback returned %#lx\n",
                (ULONG)g_mock.present_callback_hr);
        ok(hr == E_INVALIDARG, "driver S_OK hid the callback failure, Present returned %#lx\n", (ULONG)hr);
        hr = IDXGISwapChain_GetLastPresentCount(chain, &after);
        ok(hr == S_OK && before == after, "rejected present advanced frame count %u -> %u, hr %#lx\n",
                before, after, (ULONG)hr);
    }
out:
    trace("software present: copies=%u/%u blts=%u presents=%u callbacks=%u cpu=%u gdi=%u/%u hwnd=%p dst=%u flags=%x rotates=%u kmt=%u flush=%u alloc=%u/%u/%u ahr=0x%08lx\n",
            g_mock.copy_resource_calls, g_mock.copy_region_calls, g_mock.blt_calls,
            g_mock.present_calls, g_mock.present_callback_calls, g_mock.cpu_present_calls,
            g_mock.gdi_present_calls, g_mock.gdi_present_failures, g_mock.gdi_present_window,
            g_mock.present_has_dst, g_mock.present_flags, g_mock.rotate_calls,
            g_mock.kmt_present_calls, g_mock.flush_calls,
            g_mock.allocate_resource_calls, g_mock.allocate_shared_resource_calls,
            g_mock.allocate_present_resource_calls, (ULONG)g_mock.allocate_resource_hr);
    trace("software cpu context: source=%x flags=%x subrects=%u count=%u src=%ld,%ld,%ld,%ld dst=%ld,%ld,%ld,%ld\n",
            g_mock.cpu_context_source, g_mock.cpu_context_flags, g_mock.cpu_context_subrects,
            g_mock.cpu_context_count,
            (LONG)g_mock.cpu_context_src_rect.left, (LONG)g_mock.cpu_context_src_rect.top,
            (LONG)g_mock.cpu_context_src_rect.right, (LONG)g_mock.cpu_context_src_rect.bottom,
            (LONG)g_mock.cpu_context_dst_rect.left, (LONG)g_mock.cpu_context_dst_rect.top,
            (LONG)g_mock.cpu_context_dst_rect.right, (LONG)g_mock.cpu_context_dst_rect.bottom);
    trace("software kmt: adapters=%u devices=%u allocs=%u contexts=%u renders=%u locks=%u syncs=%u modes=%u\n",
            g_mock.kmt_open_adapter_calls, g_mock.kmt_create_device_calls, g_mock.kmt_create_allocation_calls,
            g_mock.kmt_create_context_calls, g_mock.kmt_render_calls, g_mock.kmt_lock_calls,
            g_mock.kmt_sync_calls, g_mock.kmt_display_modes_calls);
    if (view) ID3D11RenderTargetView_Release(view);
    if (buffer) ID3D11Texture2D_Release(buffer);
    if (chain) IDXGISwapChain_Release(chain);
    if (factory1) IDXGIFactory_Release(factory1);
    if (factory) IDXGIFactory2_Release(factory);
    if (window) DestroyWindow(window);
}

static void test_null_driver_present(void)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_10_0;
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *ctx = NULL;
    IDXGIFactory2 *factory2 = NULL;
    IDXGIFactory *factory = NULL;
    IDXGISwapChain *chain = NULL;
    DXGI_SWAP_CHAIN_DESC desc = {0};
    D3D_FEATURE_LEVEL got_level = 0;
    UINT present_count = 0;
    COLORREF pixel_before = CLR_INVALID;
    COLORREF pixel_after = CLR_INVALID;
    HWND window = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_NULL, NULL, 0, &level, 1,
            D3D11_SDK_VERSION, &device, &got_level, &ctx);
    trace("null device: hr=0x%08lx level=0x%x\n", (ULONG)hr, got_level);
    if (FAILED(hr))
    {
        skip("NULL driver device creation failed: 0x%08lx\n", (ULONG)hr);
        return;
    }
    factory2 = mock_factory2(device);
    if (!factory2)
        goto out;
    hr = IDXGIFactory2_QueryInterface(factory2, &IID_IDXGIFactory, (void **)&factory);
    ok(hr == S_OK && factory != NULL, "IDXGIFactory query failed: 0x%08lx\n", (ULONG)hr);
    if (!factory)
        goto out;
    window = mock_test_window();
    ok(window != NULL, "NULL driver test window creation failed: %lu\n", GetLastError());
    if (!window)
        goto out;
    ShowWindow(window, SW_SHOW);
    UpdateWindow(window);

    desc.BufferDesc.Width = 16;
    desc.BufferDesc.Height = 16;
    desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 1;
    desc.OutputWindow = window;
    desc.Windowed = TRUE;
    desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
    hr = IDXGIFactory_CreateSwapChain(factory, (IUnknown *)device, &desc, &chain);
    trace("null windowed chain: hr=0x%08lx\n", (ULONG)hr);
    if (window)
    {
        DWORD session = 0;
        ProcessIdToSessionId(GetCurrentProcessId(), &session);
        trace("null window: visible=%d iconic=%d session=%lu\n",
                IsWindowVisible(window), IsIconic(window), (ULONG)session);
    }
    if (FAILED(hr))
    {
        skip("NULL driver windowed chain creation failed: 0x%08lx\n", (ULONG)hr);
        goto out;
    }

    {
        HDC hdc = GetDC(window);
        if (hdc)
        {
            SetPixel(hdc, 8, 8, RGB(255, 0, 255));
            GdiFlush();
            pixel_before = GetPixel(hdc, 8, 8);
            ReleaseDC(window, hdc);
        }
    }
    ok(pixel_before == RGB(255, 0, 255),
            "could not establish the NULL-driver sentinel pixel: 0x%08lx\n", (ULONG)pixel_before);

    hr = IDXGISwapChain_Present(chain, 0, 0);
    Sleep(50);
    {
        HDC hdc = GetDC(window);
        if (hdc)
        {
            pixel_after = GetPixel(hdc, 8, 8);
            ReleaseDC(window, hdc);
        }
    }
    if (SUCCEEDED(IDXGISwapChain_GetLastPresentCount(chain, &present_count)))
        trace("null present: hr=0x%08lx count=%u sentinel=%08lx/%08lx\n",
                (ULONG)hr, present_count, (ULONG)pixel_before, (ULONG)pixel_after);
    ok(hr == S_OK, "NULL driver Present failed: 0x%08lx\n", (ULONG)hr);
    ok(present_count == 1, "NULL driver present count is %u\n", present_count);
    ok(pixel_after == RGB(255, 0, 255),
            "NULL driver presentation altered the window pixel: before=0x%08lx after=0x%08lx\n",
            (ULONG)pixel_before, (ULONG)pixel_after);

out:
    if (chain) IDXGISwapChain_Release(chain);
    if (window) DestroyWindow(window);
    if (factory) IDXGIFactory_Release(factory);
    if (factory2) IDXGIFactory2_Release(factory2);
    if (ctx) ID3D11DeviceContext_Release(ctx);
    if (device) ID3D11Device_Release(device);
}

static void mock_check_rollback(const char *shape, HANDLE failed_rt, UINT destroys_before,
        UINT deallocations_before)
{
    GETRESOURCEHANDLES get_handles = mock_get_handles();
    D3DKMT_HANDLE kernel_resource = 0;
    HRESULT query_hr;

    ok(g_mock.destroy_resource_calls == destroys_before,
            "%s: UMD DestroyResource ran for the rejected open (%u -> %u)\n",
            shape, destroys_before, g_mock.destroy_resource_calls);

    if (is_reactos() && !g_mock.deallocate_hooked)
    {
        skip("deallocation hook unavailable on this runtime\n");
    }
    else
    {
        ok(g_mock.deallocate_count == deallocations_before + 1,
                "%s: expected exactly one deallocation of the adopted resource, got %u\n",
                shape, g_mock.deallocate_count - deallocations_before);
    }

    if (g_mock.deallocate_hooked)
    {
        ok(g_mock.deallocated_resource == failed_rt,
                "%s: deallocated %p instead of rejected resource %p\n",
                shape, g_mock.deallocated_resource, failed_rt);
        ok(SUCCEEDED(g_mock.deallocate_hr), "%s: rollback deallocation failed with %#lx\n",
                shape, (ULONG)g_mock.deallocate_hr);
    }
    ok(failed_rt != NULL, "%s: failed-open runtime handle was not captured\n", shape);
    if (!get_handles)
    {
        skip("D3DUmdRtGetResourceHandles unavailable on this runtime\n");
    }
    else
    {
        if (g_mock.shared_runtime_resource)
        {
            query_hr = get_handles(g_mock.runtime_device, g_mock.shared_runtime_resource,
                    &kernel_resource, NULL);
            ok(SUCCEEDED(query_hr) && kernel_resource != 0,
                    "%s: source resource lost its kernel resource in the failed open: 0x%08lx\n",
                    shape, (ULONG)query_hr);
        }
        else
        {
            ok(g_mock.shared_runtime_resource != NULL, "%s: shared source runtime handle missing\n", shape);
        }
        if (failed_rt)
        {
            kernel_resource = 0;
            query_hr = get_handles(g_mock.runtime_device, failed_rt, &kernel_resource, NULL);
            ok(FAILED(query_hr), "%s: failed open runtime resource remained registered: 0x%08lx\n",
                    shape, (ULONG)query_hr);
        }
    }
}

static void test_failed_open_resource_cleanup(ID3D11Device *device)
{
    ID3D11Texture2D *texture = NULL;
    ID3D11Texture2D *opened = NULL;
    IDXGIResource *dxgi = NULL;
    HANDLE share = NULL;
    HRESULT hr;

    mock_reset_observations();

    D3D11_TEXTURE2D_DESC desc = {0};
    desc.Width = desc.Height = 1;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    hr = ID3D11Device_CreateTexture2D(device, &desc, NULL, &texture);
    ok(SUCCEEDED(hr), "shared texture creation failed: 0x%08lx\n", (ULONG)hr);
    ok(g_mock.allocate_resource_calls != 0, "source allocation callback did not run\n");
    ok(SUCCEEDED(g_mock.allocate_resource_hr), "mock shared allocation failed: 0x%08lx\n",
            (ULONG)g_mock.allocate_resource_hr);
    if (FAILED(hr) || FAILED(g_mock.allocate_resource_hr))
        goto out;

    hr = ID3D11Texture2D_QueryInterface(texture, &IID_IDXGIResource, (void **)&dxgi);
    ok(SUCCEEDED(hr), "IDXGIResource query failed: 0x%08lx\n", (ULONG)hr);
    if (SUCCEEDED(hr))
        hr = IDXGIResource_GetSharedHandle(dxgi, &share);
    ok(SUCCEEDED(hr) && share != NULL, "shared handle unavailable: hr=0x%08lx handle=%p\n", (ULONG)hr, share);
    if (!share)
        goto out;

    opened = (ID3D11Texture2D *)(ULONG_PTR)0xdeadbeef;
    g_mock.fail_open = TRUE;
    HANDLE failed_rt;
    UINT destroys_before = g_mock.destroy_resource_calls;
    UINT deallocations_before = g_mock.deallocate_count;
    hr = ID3D11Device_OpenSharedResource(device, share, &IID_ID3D11Texture2D, (void **)&opened);
    ok(FAILED(hr), "forced OpenResource failure did not surface: 0x%08lx\n", (ULONG)hr);
    ok(opened == NULL, "failed OpenSharedResource returned object %p\n", opened);
    ok(g_mock.open_resource_calls == 1, "expected one UMD OpenResource call, got %u\n", g_mock.open_resource_calls);
    if (opened && opened != (ID3D11Texture2D *)(ULONG_PTR)0xdeadbeef)
    {
        ID3D11Texture2D_Release(opened);
        opened = NULL;
    }
    else if (opened)
    {
        /* the implementation left the output untouched: no object exists to release */
        opened = NULL;
    }
    failed_rt = g_mock.opened_runtime_resource;

    /* the failed open must not disturb the source resource */
    {
        D3D11_TEXTURE2D_DESC again = {0};
        ID3D11Texture2D_GetDesc(texture, &again);
        ok(again.Width == 1 && again.Format == DXGI_FORMAT_B8G8R8A8_UNORM,
                "original resource damaged by the failed open: width=%u format=%u\n", again.Width, again.Format);
    }

    mock_check_rollback("texture", failed_rt, destroys_before, deallocations_before);

    /* The shared resource itself survived the rolled-back open: opening it
     * again with a cooperating driver succeeds and yields a usable object. */
    trace("texture rollback: before reopen\n");
    g_mock.fail_open = FALSE;
    opened = NULL;
    g_mock.opened_runtime_resource = NULL;
    hr = ID3D11Device_OpenSharedResource(device, share, &IID_ID3D11Texture2D, (void **)&opened);
    trace("texture rollback: reopen hr=0x%08lx opened=%p\n", (ULONG)hr, opened);
    ok(SUCCEEDED(hr), "reopen of the shared handle after the rolled-back open failed: 0x%08lx\n", (ULONG)hr);
    ok(opened != NULL, "reopened texture object missing\n");
    if (opened)
    {
        D3D11_TEXTURE2D_DESC reopen_desc = {0};
        ID3D11Texture2D_GetDesc(opened, &reopen_desc);
        ok(reopen_desc.Width == 1 && reopen_desc.Format == DXGI_FORMAT_B8G8R8A8_UNORM,
                "reopened texture damaged: width=%u format=%u\n", reopen_desc.Width, reopen_desc.Format);
        trace("texture rollback: before reopened release\n");
        ID3D11Texture2D_Release(opened);
        opened = NULL;
        trace("texture rollback: after reopened release\n");
    }

out:
    if (opened && opened != (ID3D11Texture2D *)(ULONG_PTR)0xdeadbeef) ID3D11Texture2D_Release(opened);
    if (dxgi) IDXGIResource_Release(dxgi);
    if (texture) ID3D11Texture2D_Release(texture);
}

static void test_failed_open_buffer_cleanup(ID3D11Device *device)
{
    ID3D11Buffer *buffer = NULL;
    ID3D11Buffer *opened = NULL;
    IDXGIResource *dxgi = NULL;
    HANDLE share = NULL;
    HRESULT hr;

    mock_reset_observations();

    D3D11_BUFFER_DESC desc = {0};
    desc.ByteWidth = 16;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    hr = ID3D11Device_CreateBuffer(device, &desc, NULL, &buffer);
    ok(SUCCEEDED(hr), "shared buffer creation failed: 0x%08lx\n", (ULONG)hr);
    ok(g_mock.allocate_resource_calls != 0, "source allocation callback did not run\n");
    ok(SUCCEEDED(g_mock.allocate_resource_hr), "mock shared allocation failed: 0x%08lx\n",
            (ULONG)g_mock.allocate_resource_hr);
    if (FAILED(hr) || FAILED(g_mock.allocate_resource_hr))
        goto out;

    hr = ID3D11Buffer_QueryInterface(buffer, &IID_IDXGIResource, (void **)&dxgi);
    ok(SUCCEEDED(hr), "IDXGIResource query failed: 0x%08lx\n", (ULONG)hr);
    if (SUCCEEDED(hr))
        hr = IDXGIResource_GetSharedHandle(dxgi, &share);
    ok(SUCCEEDED(hr) && share != NULL, "shared handle unavailable: hr=0x%08lx handle=%p\n", (ULONG)hr, share);
    if (!share)
        goto out;

    opened = (ID3D11Buffer *)(ULONG_PTR)0xdeadbeef;
    g_mock.fail_open = TRUE;
    HANDLE failed_rt;
    UINT destroys_before = g_mock.destroy_resource_calls;
    UINT deallocations_before = g_mock.deallocate_count;
    hr = ID3D11Device_OpenSharedResource(device, share, &IID_ID3D11Buffer, (void **)&opened);
    ok(FAILED(hr), "forced OpenResource failure did not surface: 0x%08lx\n", (ULONG)hr);
    ok(opened == NULL, "failed OpenSharedResource returned object %p\n", opened);
    ok(g_mock.open_resource_calls == 1, "expected one UMD OpenResource call, got %u\n", g_mock.open_resource_calls);
    if (opened && opened != (ID3D11Buffer *)(ULONG_PTR)0xdeadbeef)
    {
        ID3D11Buffer_Release(opened);
        opened = NULL;
    }
    else if (opened)
    {
        opened = NULL;
    }
    failed_rt = g_mock.opened_runtime_resource;

    /* the failed buffer open must not disturb the source resource either */
    {
        D3D11_BUFFER_DESC again = {0};
        ID3D11Buffer_GetDesc(buffer, &again);
        ok(again.ByteWidth == 16, "original buffer damaged by the failed open: width=%u\n", again.ByteWidth);
    }

    mock_check_rollback("buffer", failed_rt, destroys_before, deallocations_before);

    /* the shared resource survives: reopening with a cooperating driver works */
    g_mock.fail_open = FALSE;
    opened = NULL;
    g_mock.opened_runtime_resource = NULL;
    hr = ID3D11Device_OpenSharedResource(device, share, &IID_ID3D11Buffer, (void **)&opened);
    ok(SUCCEEDED(hr), "reopen of the shared handle after the rolled-back open failed: 0x%08lx\n", (ULONG)hr);
    ok(opened != NULL, "reopened buffer object missing\n");
    if (opened)
    {
        ID3D11Buffer_Release(opened);
        opened = NULL;
    }

out:
    if (opened && opened != (ID3D11Buffer *)(ULONG_PTR)0xdeadbeef) ID3D11Buffer_Release(opened);
    if (dxgi) IDXGIResource_Release(dxgi);
    if (buffer) ID3D11Buffer_Release(buffer);
}

static void run_software_driver_test(BOOL present)
{
    HMODULE self_mod = GetModuleHandleW(NULL);
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *ctx = NULL;
    HRESULT software_hr;

    ok(self_mod != NULL, "GetModuleHandleW(NULL) failed\n");
    ok(GetProcAddress(self_mod, "OpenAdapter10_2") != NULL,
            "OpenAdapter10_2 must be exported by test executable\n");
    if (!GetProcAddress(self_mod, "OpenAdapter10_2"))
        return;

    if (present)
        test_null_driver_present();
    device = mock_create_device_level(self_mod, D3D_FEATURE_LEVEL_11_0, &ctx, &software_hr);
    if (device)
    {
        if (present)
            test_software_present_transport(device, ctx);
        else
        {
            test_failed_open_resource_cleanup(device);
            test_failed_open_buffer_cleanup(device);
        }
    }
    if (ctx) ID3D11DeviceContext_Release(ctx);
    if (device) ID3D11Device_Release(device);
}

START_TEST(d3d10_ddi)
{
    run_software_driver_test(FALSE);
}

START_TEST(software_present)
{
    run_software_driver_test(TRUE);
}
