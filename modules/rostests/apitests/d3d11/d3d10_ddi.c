/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     D3D11 runtime driving D3D10.0 / D3D10.1 DDI-only user-mode drivers (11-on-10)
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 */

#define COBJMACROS
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3d10_1.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dkmthk.h>
#include <d3d10umddi.h>
#include <wine/test.h>

typedef struct MOCK_UMD_STATE
{
    BOOL advertise_10_1;
    BOOL zero_pipeline_caps;
    UINT open_adapter_calls;
    UINT get_versions_calls;
    UINT get_caps_pipeline_calls;
    UINT calc_device_interface;
    UINT create_device_interface;
    UINT create_device_calls;
    UINT destroy_device_calls;
    UINT close_adapter_calls;
    UINT create_resource_calls;
    UINT destroy_resource_calls;
    UINT open_resource_calls;
    UINT allocate_resource_calls;
    UINT deallocate_resource_calls;
    HRESULT allocate_resource_hr;
    HANDLE runtime_device;
    D3D10DDI_HRTCORELAYER runtime_core;
    PFND3D10DDI_SETERROR_CB set_error;
    const D3DDDI_DEVICECALLBACKS *kt_callbacks;
    HANDLE shared_runtime_resource;
    HANDLE opened_runtime_resource;
    UINT last_resource_width;
    UINT last_resource_height;
    DXGI_FORMAT last_resource_format;
    UINT create_rtv_calls;
    UINT destroy_rtv_calls;
    UINT create_srv_calls;
    UINT destroy_srv_calls;
    UINT last_srv_num_cubes;
    UINT create_dsv_calls;
    UINT destroy_dsv_calls;
    UINT create_blend_calls;
    UINT destroy_blend_calls;
    BOOL last_blend_alpha_to_cov;
    BOOL last_blend_enable0;
    BOOL last_blend_enable1;
    BOOL last_blend_independent;
    D3D10_DDI_BLEND last_blend_src;
    D3D10_DDI_BLEND last_blend_src1;
    UINT8 last_blend_mask0;
    UINT8 last_blend_mask1;
    UINT set_rt_calls;
    UINT last_set_rt_count;
    UINT clear_rtv_calls;
    UINT clear_dsv_calls;
    UINT copy_resource_calls;
    UINT draw_calls;
    UINT flush_calls;
} MOCK_UMD_STATE;

static MOCK_UMD_STATE g_mock;

typedef struct MOCK_ADAPTER
{
    UINT magic;
} MOCK_ADAPTER;

typedef struct MOCK_DEVICE
{
    UINT magic;
} MOCK_DEVICE;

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
    g_mock.draw_calls++;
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
        UINT num_rtvs, UINT clear_slots, D3D10DDI_HDEPTHSTENCILVIEW dsv)
{
    (void)h; (void)rtvs; (void)clear_slots; (void)dsv;
    g_mock.set_rt_calls++;
    g_mock.last_set_rt_count = num_rtvs;
}

static VOID APIENTRY MockClearRenderTargetView(D3D10DDI_HDEVICE h, D3D10DDI_HRENDERTARGETVIEW v, FLOAT color[4])
{
    (void)h; (void)v; (void)color;
    g_mock.clear_rtv_calls++;
}

static VOID APIENTRY MockClearDepthStencilView(D3D10DDI_HDEVICE h, D3D10DDI_HDEPTHSTENCILVIEW v,
        UINT flags, FLOAT depth, UINT8 stencil)
{
    (void)h; (void)v; (void)flags; (void)depth; (void)stencil;
    g_mock.clear_dsv_calls++;
}

static VOID APIENTRY MockFlush(D3D10DDI_HDEVICE h)
{
    (void)h;
    g_mock.flush_calls++;
}

static VOID APIENTRY MockResourceCopy(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE dst, D3D10DDI_HRESOURCE src)
{
    (void)h; (void)dst; (void)src;
    g_mock.copy_resource_calls++;
}

static SIZE_T APIENTRY MockCalcResource(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATERESOURCE *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateResource(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATERESOURCE *args,
        D3D10DDI_HRESOURCE res, D3D10DDI_HRTRESOURCE rt)
{
    (void)h; (void)res;
    g_mock.create_resource_calls++;
    if (args && args->pMipInfoList)
    {
        g_mock.last_resource_width = args->pMipInfoList[0].TexelWidth;
        g_mock.last_resource_height = args->pMipInfoList[0].TexelHeight;
    }
    if (args)
        g_mock.last_resource_format = args->Format;
    if (args && (args->MiscFlags & D3D10_DDI_RESOURCE_MISC_SHARED) &&
        g_mock.kt_callbacks && g_mock.kt_callbacks->pfnAllocateCb)
    {
        D3DDDI_ALLOCATIONINFO allocation = {0};
        D3DDDICB_ALLOCATE allocate = {0};
        allocate.hResource = rt.handle;
        allocate.NumAllocations = 1;
        allocate.pAllocationInfo = &allocation;
        g_mock.allocate_resource_calls++;
        g_mock.allocate_resource_hr = g_mock.kt_callbacks->pfnAllocateCb(g_mock.runtime_device, &allocate);
        if (SUCCEEDED(g_mock.allocate_resource_hr))
            g_mock.shared_runtime_resource = rt.handle;
    }
}

static VOID APIENTRY MockDestroyResource(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE res)
{
    (void)h; (void)res;
    g_mock.destroy_resource_calls++;
    if (g_mock.shared_runtime_resource && g_mock.kt_callbacks && g_mock.kt_callbacks->pfnDeallocateCb)
    {
        D3DDDICB_DEALLOCATE deallocate = {0};
        deallocate.hResource = g_mock.shared_runtime_resource;
        g_mock.deallocate_resource_calls++;
        (void)g_mock.kt_callbacks->pfnDeallocateCb(g_mock.runtime_device, &deallocate);
        g_mock.shared_runtime_resource = NULL;
    }
}

static SIZE_T APIENTRY MockCalcOpenedResource(D3D10DDI_HDEVICE h, const D3D10DDIARG_OPENRESOURCE *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockOpenResource(D3D10DDI_HDEVICE h, const D3D10DDIARG_OPENRESOURCE *args,
        D3D10DDI_HRESOURCE res, D3D10DDI_HRTRESOURCE rt)
{
    (void)h; (void)args; (void)res; (void)rt;
    g_mock.open_resource_calls++;
    g_mock.opened_runtime_resource = rt.handle;
    if (g_mock.set_error)
        g_mock.set_error(g_mock.runtime_core, E_OUTOFMEMORY);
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
    g_mock.create_srv_calls++;
}

static SIZE_T APIENTRY MockCalcSrv10_1(D3D10DDI_HDEVICE h, const D3D10_1DDIARG_CREATESHADERRESOURCEVIEW *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateSrv10_1(D3D10DDI_HDEVICE h, const D3D10_1DDIARG_CREATESHADERRESOURCEVIEW *args,
        D3D10DDI_HSHADERRESOURCEVIEW view, D3D10DDI_HRTSHADERRESOURCEVIEW rt)
{
    (void)h; (void)view; (void)rt;
    g_mock.create_srv_calls++;
    if (args && args->ResourceDimension == D3D10DDIRESOURCE_TEXTURECUBE)
        g_mock.last_srv_num_cubes = args->TexCube.NumCubes;
}

static VOID APIENTRY MockDestroySrv(D3D10DDI_HDEVICE h, D3D10DDI_HSHADERRESOURCEVIEW v)
{
    (void)h; (void)v;
    g_mock.destroy_srv_calls++;
}

static SIZE_T APIENTRY MockCalcRtv(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATERENDERTARGETVIEW *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateRtv(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATERENDERTARGETVIEW *args,
        D3D10DDI_HRENDERTARGETVIEW v, D3D10DDI_HRTRENDERTARGETVIEW rt)
{
    (void)h; (void)args; (void)v; (void)rt;
    g_mock.create_rtv_calls++;
}

static VOID APIENTRY MockDestroyRtv(D3D10DDI_HDEVICE h, D3D10DDI_HRENDERTARGETVIEW v)
{
    (void)h; (void)v;
    g_mock.destroy_rtv_calls++;
}

static SIZE_T APIENTRY MockCalcDsv(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATEDEPTHSTENCILVIEW *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateDsv(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATEDEPTHSTENCILVIEW *args,
        D3D10DDI_HDEPTHSTENCILVIEW v, D3D10DDI_HRTDEPTHSTENCILVIEW rt)
{
    (void)h; (void)args; (void)v; (void)rt;
    g_mock.create_dsv_calls++;
}

static VOID APIENTRY MockDestroyDsv(D3D10DDI_HDEVICE h, D3D10DDI_HDEPTHSTENCILVIEW v)
{
    (void)h; (void)v;
    g_mock.destroy_dsv_calls++;
}

static SIZE_T APIENTRY MockCalcBlend10(D3D10DDI_HDEVICE h, const D3D10_DDI_BLEND_DESC *desc)
{
    (void)h; (void)desc;
    return 16;
}

static VOID APIENTRY MockCreateBlend10(D3D10DDI_HDEVICE h, const D3D10_DDI_BLEND_DESC *desc,
        D3D10DDI_HBLENDSTATE s, D3D10DDI_HRTBLENDSTATE rt)
{
    (void)h; (void)s; (void)rt;
    g_mock.create_blend_calls++;
    if (desc)
    {
        g_mock.last_blend_alpha_to_cov = desc->AlphaToCoverageEnable;
        g_mock.last_blend_enable0 = desc->BlendEnable[0];
        g_mock.last_blend_enable1 = desc->BlendEnable[1];
        g_mock.last_blend_src = desc->SrcBlend;
        g_mock.last_blend_mask0 = desc->RenderTargetWriteMask[0];
        g_mock.last_blend_mask1 = desc->RenderTargetWriteMask[1];
    }
}

static SIZE_T APIENTRY MockCalcBlend10_1(D3D10DDI_HDEVICE h, const D3D10_1_DDI_BLEND_DESC *desc)
{
    (void)h; (void)desc;
    return 16;
}

static VOID APIENTRY MockCreateBlend10_1(D3D10DDI_HDEVICE h, const D3D10_1_DDI_BLEND_DESC *desc,
        D3D10DDI_HBLENDSTATE s, D3D10DDI_HRTBLENDSTATE rt)
{
    (void)h; (void)s; (void)rt;
    g_mock.create_blend_calls++;
    if (desc)
    {
        g_mock.last_blend_alpha_to_cov = desc->AlphaToCoverageEnable;
        g_mock.last_blend_independent = desc->IndependentBlendEnable;
        g_mock.last_blend_enable0 = desc->RenderTarget[0].BlendEnable;
        g_mock.last_blend_enable1 = desc->RenderTarget[1].BlendEnable;
        g_mock.last_blend_src = desc->RenderTarget[0].SrcBlend;
        g_mock.last_blend_src1 = desc->RenderTarget[1].SrcBlend;
        g_mock.last_blend_mask0 = desc->RenderTarget[0].RenderTargetWriteMask;
        g_mock.last_blend_mask1 = desc->RenderTarget[1].RenderTargetWriteMask;
    }
}

static VOID APIENTRY MockDestroyBlend(D3D10DDI_HDEVICE h, D3D10DDI_HBLENDSTATE s)
{
    (void)h; (void)s;
    g_mock.destroy_blend_calls++;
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
    (void)h; (void)fmt;
    if (caps)
        *caps = D3D10_DDI_FORMAT_SUPPORT_SHADER_SAMPLE
              | D3D10_DDI_FORMAT_SUPPORT_RENDERTARGET
              | D3D10_DDI_FORMAT_SUPPORT_BLENDABLE
              | D3D10_DDI_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET
              | D3D10_DDI_FORMAT_SUPPORT_MULTISAMPLE_LOAD;
}

static VOID APIENTRY MockCheckMultisample(D3D10DDI_HDEVICE h, DXGI_FORMAT fmt, UINT samples, UINT *levels)
{
    (void)h; (void)fmt;
    if (levels) *levels = (samples == 1) ? 1 : 0;
}

static VOID APIENTRY MockDestroyDevice(D3D10DDI_HDEVICE h)
{
    (void)h;
    g_mock.destroy_device_calls++;
}

static HRESULT APIENTRY MockGetSupportedVersions(D3D10DDI_HADAPTER adapter, UINT32 *count, UINT64 *versions)
{
    static const UINT64 v10_0[] = {
        D3D10_0_DDI_SUPPORTED,
        D3D10_0_x_DDI_SUPPORTED,
        D3D10_0_7_DDI_SUPPORTED,
    };
    static const UINT64 v10_1[] = {
        D3D10_0_DDI_SUPPORTED,
        D3D10_0_7_DDI_SUPPORTED,
        D3D10_1_DDI_SUPPORTED,
        D3D10_1_x_DDI_SUPPORTED,
        D3D10_1_7_DDI_SUPPORTED,
    };
    const UINT64 *src = g_mock.advertise_10_1 ? v10_1 : v10_0;
    UINT32 n = g_mock.advertise_10_1 ? ARRAYSIZE(v10_1) : ARRAYSIZE(v10_0);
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
    memcpy(versions, src, n * sizeof(UINT64));
    *count = n;
    return S_OK;
}

static HRESULT APIENTRY MockGetCaps(D3D10DDI_HADAPTER adapter, const D3D10_2DDIARG_GETCAPS *caps)
{
    (void)adapter;
    if (!caps || !caps->pData) return E_INVALIDARG;
    ZeroMemory(caps->pData, caps->DataSize);
    if (caps->Type == D3D11DDICAPS_3DPIPELINESUPPORT)
    {
        g_mock.get_caps_pipeline_calls++;
        if (!g_mock.zero_pipeline_caps && caps->DataSize >= sizeof(D3D11DDI_3DPIPELINESUPPORT_CAPS))
        {
            D3D11DDI_3DPIPELINESUPPORT_CAPS *p = (D3D11DDI_3DPIPELINESUPPORT_CAPS *)caps->pData;
            p->Caps = D3D11DDI_ENCODE_3DPIPELINESUPPORT_CAP(D3D11DDI_3DPIPELINELEVEL_10_0);
            if (g_mock.advertise_10_1)
                p->Caps |= D3D11DDI_ENCODE_3DPIPELINESUPPORT_CAP(D3D11DDI_3DPIPELINELEVEL_10_1);
        }
        return S_OK;
    }
    return S_OK;
}

static SIZE_T APIENTRY MockCalcPrivateDeviceSize(D3D10DDI_HADAPTER adapter,
        const D3D10DDIARG_CALCPRIVATEDEVICESIZE *args)
{
    (void)adapter;
    if (args) g_mock.calc_device_interface = args->Interface;
    return sizeof(MOCK_DEVICE);
}

static HRESULT APIENTRY MockCreateDevice(D3D10DDI_HADAPTER adapter, D3D10DDIARG_CREATEDEVICE *args)
{
    (void)adapter;
    if (!args) return E_INVALIDARG;
    g_mock.create_device_calls++;
    g_mock.create_device_interface = args->Interface;
    g_mock.runtime_device = args->hRTDevice.handle;
    g_mock.runtime_core = args->hRTCoreLayer;
    g_mock.kt_callbacks = args->pKTCallbacks;
    g_mock.set_error = args->pUMCallbacks ? args->pUMCallbacks->pfnSetErrorCb : NULL;

    if (args->Interface == D3D10_1_7_DDI_INTERFACE_VERSION
            || args->Interface == D3D10_1_x_DDI_INTERFACE_VERSION
            || args->Interface == D3D10_1_DDI_INTERFACE_VERSION)
    {
        D3D10_1DDI_DEVICEFUNCS *f = args->p10_1DeviceFuncs;
        ZeroMemory(f, sizeof(*f));
        f->pfnDraw = MockDraw;
        f->pfnStagingResourceMap = MockNoopResourceMap;
        f->pfnStagingResourceUnmap = MockNoopResourceUnmap;
        f->pfnVsSetSamplers = MockSetSamplers;
        f->pfnPsSetSamplers = MockSetSamplers;
        f->pfnGsSetSamplers = MockSetSamplers;
        f->pfnSetRenderTargets = MockSetRenderTargets;
        f->pfnSetBlendState = MockSetBlendState;
        f->pfnSetDepthStencilState = MockSetDepthStencilState;
        f->pfnSetRasterizerState = MockSetRasterizerState;
        f->pfnClearRenderTargetView = MockClearRenderTargetView;
        f->pfnClearDepthStencilView = MockClearDepthStencilView;
        f->pfnFlush = MockFlush;
        f->pfnResourceCopy = MockResourceCopy;
        f->pfnCalcPrivateResourceSize = MockCalcResource;
        f->pfnCreateResource = MockCreateResource;
        f->pfnDestroyResource = MockDestroyResource;
        f->pfnCalcPrivateOpenedResourceSize = MockCalcOpenedResource;
        f->pfnOpenResource = MockOpenResource;
        f->pfnCalcPrivateShaderResourceViewSize = MockCalcSrv10_1;
        f->pfnCreateShaderResourceView = MockCreateSrv10_1;
        f->pfnDestroyShaderResourceView = MockDestroySrv;
        f->pfnCalcPrivateRenderTargetViewSize = MockCalcRtv;
        f->pfnCreateRenderTargetView = MockCreateRtv;
        f->pfnDestroyRenderTargetView = MockDestroyRtv;
        f->pfnCalcPrivateDepthStencilViewSize = MockCalcDsv;
        f->pfnCreateDepthStencilView = MockCreateDsv;
        f->pfnDestroyDepthStencilView = MockDestroyDsv;
        f->pfnCalcPrivateBlendStateSize = MockCalcBlend10_1;
        f->pfnCreateBlendState = MockCreateBlend10_1;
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
        f->pfnCheckFormatSupport = MockCheckFormatSupport;
        f->pfnCheckMultisampleQualityLevels = MockCheckMultisample;
        f->pfnDestroyDevice = MockDestroyDevice;
        return S_OK;
    }

    if (args->Interface == D3D10_0_7_DDI_INTERFACE_VERSION
            || args->Interface == D3D10_0_x_DDI_INTERFACE_VERSION
            || args->Interface == D3D10_0_DDI_INTERFACE_VERSION)
    {
        D3D10DDI_DEVICEFUNCS *f = args->pDeviceFuncs;
        ZeroMemory(f, sizeof(*f));
        f->pfnDraw = MockDraw;
        f->pfnStagingResourceMap = MockNoopResourceMap;
        f->pfnStagingResourceUnmap = MockNoopResourceUnmap;
        f->pfnVsSetSamplers = MockSetSamplers;
        f->pfnPsSetSamplers = MockSetSamplers;
        f->pfnGsSetSamplers = MockSetSamplers;
        f->pfnSetRenderTargets = MockSetRenderTargets;
        f->pfnSetBlendState = MockSetBlendState;
        f->pfnSetDepthStencilState = MockSetDepthStencilState;
        f->pfnSetRasterizerState = MockSetRasterizerState;
        f->pfnClearRenderTargetView = MockClearRenderTargetView;
        f->pfnClearDepthStencilView = MockClearDepthStencilView;
        f->pfnFlush = MockFlush;
        f->pfnResourceCopy = MockResourceCopy;
        f->pfnCalcPrivateResourceSize = MockCalcResource;
        f->pfnCreateResource = MockCreateResource;
        f->pfnDestroyResource = MockDestroyResource;
        f->pfnCalcPrivateOpenedResourceSize = MockCalcOpenedResource;
        f->pfnOpenResource = MockOpenResource;
        f->pfnCalcPrivateShaderResourceViewSize = MockCalcSrv10;
        f->pfnCreateShaderResourceView = MockCreateSrv10;
        f->pfnDestroyShaderResourceView = MockDestroySrv;
        f->pfnCalcPrivateRenderTargetViewSize = MockCalcRtv;
        f->pfnCreateRenderTargetView = MockCreateRtv;
        f->pfnDestroyRenderTargetView = MockDestroyRtv;
        f->pfnCalcPrivateDepthStencilViewSize = MockCalcDsv;
        f->pfnCreateDepthStencilView = MockCreateDsv;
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
        f->pfnCheckFormatSupport = MockCheckFormatSupport;
        f->pfnCheckMultisampleQualityLevels = MockCheckMultisample;
        f->pfnDestroyDevice = MockDestroyDevice;
        return S_OK;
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

__declspec(dllexport) HRESULT APIENTRY OpenAdapter10_2(D3D10DDIARG_OPENADAPTER *args)
{
    MOCK_ADAPTER *a;
    if (!args || !args->pAdapterFuncs_2) return E_INVALIDARG;
    g_mock.open_adapter_calls++;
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

static void test_ddi10_0_only_umd(HMODULE self_mod)
{
    static const D3D_FEATURE_LEVEL levels_all[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };
    static const D3D_FEATURE_LEVEL level_11_only[] = { D3D_FEATURE_LEVEL_11_0 };
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *ctx = NULL;
    ID3D10Device1 *d3d10 = NULL;
    D3D_FEATURE_LEVEL fl = 0;
    HRESULT hr;

    /* 1. Simulate viogpu3d: only D3D10_0/10_0_x/10_0_7, GetCaps returns zeroes. */
    ZeroMemory(&g_mock, sizeof(g_mock));
    g_mock.advertise_10_1 = FALSE;
    g_mock.zero_pipeline_caps = TRUE;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_SOFTWARE, self_mod, 0,
            level_11_only, ARRAYSIZE(level_11_only), D3D11_SDK_VERSION, &device, &fl, &ctx);
    ok(FAILED(hr), "FL 11_0-only request on D3D10.0 DDI unexpectedly succeeded\n");
    if (ctx) { ID3D11DeviceContext_Release(ctx); ctx = NULL; }
    if (device) { ID3D11Device_Release(device); device = NULL; }

    ZeroMemory(&g_mock, sizeof(g_mock));
    g_mock.advertise_10_1 = FALSE;
    g_mock.zero_pipeline_caps = TRUE;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_SOFTWARE, self_mod, 0,
            levels_all, ARRAYSIZE(levels_all), D3D11_SDK_VERSION, &device, &fl, &ctx);
    ok(SUCCEEDED(hr), "D3D11CreateDevice on D3D10.0-only UMD failed: 0x%08lx\n", (ULONG)hr);
    if (FAILED(hr))
        return;

    ok(fl == D3D_FEATURE_LEVEL_10_0, "expected FL 10_0, got 0x%x\n", fl);
    ok(g_mock.open_adapter_calls == 1, "expected 1 OpenAdapter10_2 call, got %u\n", g_mock.open_adapter_calls);
    ok(g_mock.get_caps_pipeline_calls == 1, "expected 1 GetCaps(3DPIPELINESUPPORT) call, got %u\n",
            g_mock.get_caps_pipeline_calls);
    ok(g_mock.calc_device_interface == D3D10_0_7_DDI_INTERFACE_VERSION,
            "expected CalcPrivateDeviceSize interface 0x%x, got 0x%x\n",
            D3D10_0_7_DDI_INTERFACE_VERSION, g_mock.calc_device_interface);
    ok(g_mock.create_device_interface == D3D10_0_7_DDI_INTERFACE_VERSION,
            "expected CreateDevice interface 0x%x, got 0x%x\n",
            D3D10_0_7_DDI_INTERFACE_VERSION, g_mock.create_device_interface);

    hr = D3D10CreateDevice1(NULL, D3D10_DRIVER_TYPE_SOFTWARE, self_mod, 0,
            D3D10_FEATURE_LEVEL_10_0, D3D10_1_SDK_VERSION, &d3d10);
    ok(SUCCEEDED(hr) && d3d10 != NULL, "D3D10CreateDevice1 on D3D10.0-only UMD failed: 0x%08lx\n", (ULONG)hr);
    if (d3d10)
    {
        ok(ID3D10Device1_GetFeatureLevel(d3d10) == D3D10_FEATURE_LEVEL_10_0,
                "D3D10CreateDevice1 expected FL 10_0, got 0x%x\n", ID3D10Device1_GetFeatureLevel(d3d10));
        ID3D10Device1_Release(d3d10);
    }

    /* Texture2D + RTV + SRV + CopyResource */
    D3D11_TEXTURE2D_DESC td = {0};
    td.Width = 64;
    td.Height = 32;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    ID3D11Texture2D *tex = NULL, *tex2 = NULL;
    hr = ID3D11Device_CreateTexture2D(device, &td, NULL, &tex);
    ok(SUCCEEDED(hr), "CreateTexture2D failed: 0x%08lx\n", (ULONG)hr);
    ok(g_mock.create_resource_calls == 1 && g_mock.last_resource_width == 64
            && g_mock.last_resource_height == 32 && g_mock.last_resource_format == DXGI_FORMAT_R8G8B8A8_UNORM,
            "CreateResource bridge mismatch: calls=%u w=%u h=%u fmt=%u\n",
            g_mock.create_resource_calls, g_mock.last_resource_width,
            g_mock.last_resource_height, g_mock.last_resource_format);

    hr = ID3D11Device_CreateTexture2D(device, &td, NULL, &tex2);
    ok(SUCCEEDED(hr), "second CreateTexture2D failed: 0x%08lx\n", (ULONG)hr);

    ID3D11RenderTargetView *rtv = NULL;
    hr = ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)tex, NULL, &rtv);
    ok(SUCCEEDED(hr) && g_mock.create_rtv_calls == 1, "CreateRenderTargetView failed: 0x%08lx\n", (ULONG)hr);

    ID3D11ShaderResourceView *srv = NULL;
    hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)tex, NULL, &srv);
    ok(SUCCEEDED(hr) && g_mock.create_srv_calls == 1, "CreateShaderResourceView failed: 0x%08lx\n", (ULONG)hr);

    /* DepthStencil texture + DSV + read-only DSV rejection */
    D3D11_TEXTURE2D_DESC dsd = td;
    dsd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dsd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ID3D11Texture2D *ds_tex = NULL;
    hr = ID3D11Device_CreateTexture2D(device, &dsd, NULL, &ds_tex);
    ok(SUCCEEDED(hr), "CreateTexture2D(DS) failed: 0x%08lx\n", (ULONG)hr);

    D3D11_DEPTH_STENCIL_VIEW_DESC dsv_ro = {0};
    dsv_ro.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dsv_ro.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    dsv_ro.Flags = D3D11_DSV_READ_ONLY_DEPTH;
    ID3D11DepthStencilView *dsv = NULL;
    hr = ID3D11Device_CreateDepthStencilView(device, (ID3D11Resource *)ds_tex, &dsv_ro, &dsv);
    ok(hr == E_INVALIDARG, "read-only DSV on D3D10 DDI should fail with E_INVALIDARG, got 0x%08lx\n", (ULONG)hr);

    hr = ID3D11Device_CreateDepthStencilView(device, (ID3D11Resource *)ds_tex, NULL, &dsv);
    ok(SUCCEEDED(hr) && g_mock.create_dsv_calls == 1, "CreateDepthStencilView failed: 0x%08lx\n", (ULONG)hr);

    /* BlendState 11 -> 10.0 conversion */
    D3D11_BLEND_DESC bd = {0};
    bd.AlphaToCoverageEnable = TRUE;
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN;
    ID3D11BlendState *blend = NULL;
    hr = ID3D11Device_CreateBlendState(device, &bd, &blend);
    ok(SUCCEEDED(hr), "CreateBlendState failed: 0x%08lx\n", (ULONG)hr);
    ok(g_mock.last_blend_alpha_to_cov == TRUE && g_mock.last_blend_enable0 == TRUE
            && g_mock.last_blend_src == D3D10_DDI_BLEND_SRC_ALPHA
            && g_mock.last_blend_mask0 == (D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN),
            "BlendState 10.0 conversion mismatch\n");

    /* Context operations through bridged D3D10.0 table */
    FLOAT clear_color[4] = {0.25f, 0.5f, 0.75f, 1.0f};
    ID3D11DeviceContext_OMSetRenderTargets(ctx, 1, &rtv, dsv);
    ok(g_mock.set_rt_calls >= 1 && g_mock.last_set_rt_count == 1,
            "OMSetRenderTargets bridge failed: calls=%u count=%u\n",
            g_mock.set_rt_calls, g_mock.last_set_rt_count);
    ID3D11DeviceContext_ClearRenderTargetView(ctx, rtv, clear_color);
    ID3D11DeviceContext_ClearDepthStencilView(ctx, dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    ID3D11DeviceContext_Draw(ctx, 3, 0);
    ID3D11DeviceContext_CopyResource(ctx, (ID3D11Resource *)tex2, (ID3D11Resource *)tex);
    ID3D11DeviceContext_Flush(ctx);
    ok(g_mock.clear_rtv_calls == 1, "ClearRenderTargetView calls=%u\n", g_mock.clear_rtv_calls);
    ok(g_mock.clear_dsv_calls == 1, "ClearDepthStencilView calls=%u\n", g_mock.clear_dsv_calls);
    ok(g_mock.draw_calls == 1, "Draw calls=%u\n", g_mock.draw_calls);
    ok(g_mock.copy_resource_calls == 1, "CopyResource calls=%u\n", g_mock.copy_resource_calls);
    ok(g_mock.flush_calls == 1, "Flush calls=%u\n", g_mock.flush_calls);

    ID3D11DeviceContext_OMSetRenderTargets(ctx, 0, NULL, NULL);
    ID3D11BlendState_Release(blend);
    ID3D11DepthStencilView_Release(dsv);
    ID3D11ShaderResourceView_Release(srv);
    ID3D11RenderTargetView_Release(rtv);
    ID3D11Texture2D_Release(ds_tex);
    ID3D11Texture2D_Release(tex2);
    ID3D11Texture2D_Release(tex);
    ID3D11DeviceContext_Release(ctx);
    ID3D11Device_Release(device);

    ok(g_mock.destroy_resource_calls == 3, "expected 3 DestroyResource calls, got %u\n", g_mock.destroy_resource_calls);
    ok(g_mock.destroy_rtv_calls == 1, "expected 1 DestroyRTV call, got %u\n", g_mock.destroy_rtv_calls);
    ok(g_mock.destroy_srv_calls == 1, "expected 1 DestroySRV call, got %u\n", g_mock.destroy_srv_calls);
    ok(g_mock.destroy_dsv_calls == 1, "expected 1 DestroyDSV call, got %u\n", g_mock.destroy_dsv_calls);
    ok(g_mock.destroy_device_calls == 2, "expected 2 DestroyDevice calls, got %u\n", g_mock.destroy_device_calls);
    ok(g_mock.close_adapter_calls == 2, "expected 2 CloseAdapter calls, got %u\n", g_mock.close_adapter_calls);
}

static void test_ddi10_1_only_umd(HMODULE self_mod)
{
    static const D3D_FEATURE_LEVEL levels_all[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *ctx = NULL;
    D3D_FEATURE_LEVEL fl = 0;
    HRESULT hr;

    ZeroMemory(&g_mock, sizeof(g_mock));
    g_mock.advertise_10_1 = TRUE;
    g_mock.zero_pipeline_caps = FALSE;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_SOFTWARE, self_mod, 0,
            levels_all, ARRAYSIZE(levels_all), D3D11_SDK_VERSION, &device, &fl, &ctx);
    ok(SUCCEEDED(hr), "D3D11CreateDevice on D3D10.1-only UMD failed: 0x%08lx\n", (ULONG)hr);
    if (FAILED(hr))
        return;

    ok(fl == D3D_FEATURE_LEVEL_10_1, "expected FL 10_1, got 0x%x\n", fl);
    ok(g_mock.create_device_interface == D3D10_1_7_DDI_INTERFACE_VERSION,
            "expected CreateDevice interface 0x%x, got 0x%x\n",
            D3D10_1_7_DDI_INTERFACE_VERSION, g_mock.create_device_interface);

    /* IndependentBlendEnable passes directly through D3D10_1DDI_DEVICEFUNCS */
    D3D11_BLEND_DESC bd = {0};
    bd.IndependentBlendEnable = TRUE;
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    bd.RenderTarget[1].BlendEnable = TRUE;
    bd.RenderTarget[1].SrcBlend = D3D11_BLEND_DEST_COLOR;
    bd.RenderTarget[1].DestBlend = D3D11_BLEND_ZERO;
    bd.RenderTarget[1].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[1].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[1].DestBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[1].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_BLUE;
    ID3D11BlendState *blend = NULL;
    hr = ID3D11Device_CreateBlendState(device, &bd, &blend);
    ok(SUCCEEDED(hr), "CreateBlendState(10.1 independent) failed: 0x%08lx\n", (ULONG)hr);
    ok(g_mock.last_blend_independent == TRUE
            && g_mock.last_blend_src == D3D10_DDI_BLEND_SRC_ALPHA
            && g_mock.last_blend_src1 == D3D10_DDI_BLEND_DEST_COLOR
            && g_mock.last_blend_mask1 == D3D11_COLOR_WRITE_ENABLE_BLUE,
            "BlendState 10.1 passthrough mismatch\n");

    /* TextureCubeArray SRV (FL 10_1 feature) */
    D3D11_TEXTURE2D_DESC cube_td = {0};
    cube_td.Width = 16;
    cube_td.Height = 16;
    cube_td.MipLevels = 1;
    cube_td.ArraySize = 12;
    cube_td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    cube_td.SampleDesc.Count = 1;
    cube_td.Usage = D3D11_USAGE_DEFAULT;
    cube_td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    cube_td.MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE;
    ID3D11Texture2D *cube_tex = NULL;
    hr = ID3D11Device_CreateTexture2D(device, &cube_td, NULL, &cube_tex);
    ok(SUCCEEDED(hr), "CreateTexture2D(CubeArray) failed: 0x%08lx\n", (ULONG)hr);

    D3D11_SHADER_RESOURCE_VIEW_DESC cube_srv_desc = {0};
    cube_srv_desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    cube_srv_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
    cube_srv_desc.TextureCubeArray.MostDetailedMip = 0;
    cube_srv_desc.TextureCubeArray.MipLevels = 1;
    cube_srv_desc.TextureCubeArray.First2DArrayFace = 0;
    cube_srv_desc.TextureCubeArray.NumCubes = 2;
    ID3D11ShaderResourceView *cube_srv = NULL;
    hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource *)cube_tex, &cube_srv_desc, &cube_srv);
    ok(SUCCEEDED(hr) && g_mock.last_srv_num_cubes == 2,
            "CreateShaderResourceView(CubeArray) failed: hr=0x%08lx cubes=%u\n",
            (ULONG)hr, g_mock.last_srv_num_cubes);

    ID3D11ShaderResourceView_Release(cube_srv);
    ID3D11Texture2D_Release(cube_tex);
    ID3D11BlendState_Release(blend);
    ID3D11DeviceContext_Release(ctx);
    ID3D11Device_Release(device);
    ok(g_mock.destroy_device_calls == 1 && g_mock.close_adapter_calls == 1,
            "10.1 teardown mismatch: destroy=%u close=%u\n",
            g_mock.destroy_device_calls, g_mock.close_adapter_calls);
}

static void test_failed_open_resource_cleanup(HMODULE self_mod)
{
    static const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_10_0;
    ID3D11Device *device = NULL;
    ID3D11DeviceContext *ctx = NULL;
    ID3D11Texture2D *texture = NULL;
    ID3D11Texture2D *opened = NULL;
    IDXGIResource *dxgi = NULL;
    HANDLE share = NULL;
    D3D_FEATURE_LEVEL fl = 0;
    HRESULT hr;

    ZeroMemory(&g_mock, sizeof(g_mock));
    g_mock.advertise_10_1 = FALSE;
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_SOFTWARE, self_mod, 0,
            &level, 1, D3D11_SDK_VERSION, &device, &fl, &ctx);
    ok(SUCCEEDED(hr), "mock device creation failed: 0x%08lx\n", (ULONG)hr);
    if (FAILED(hr))
        return;

    D3D11_TEXTURE2D_DESC desc = {0};
    desc.Width = desc.Height = 1;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    hr = ID3D11Device_CreateTexture2D(device, &desc, NULL, &texture);
    ok(SUCCEEDED(hr), "shared texture creation failed: 0x%08lx\n", (ULONG)hr);
    ok(SUCCEEDED(g_mock.allocate_resource_hr), "mock shared allocation failed: 0x%08lx\n", (ULONG)g_mock.allocate_resource_hr);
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
    hr = ID3D11Device_OpenSharedResource(device, share, &IID_ID3D11Texture2D, (void **)&opened);
    ok(FAILED(hr), "forced OpenResource failure did not surface: 0x%08lx\n", (ULONG)hr);
    ok(opened == NULL, "failed OpenSharedResource returned object %p\n", opened);
    ok(g_mock.open_resource_calls == 1, "expected one UMD OpenResource call, got %u\n", g_mock.open_resource_calls);
    if (opened)
    {
        ID3D11Texture2D_Release(opened);
        opened = NULL;
    }

    ID3D11Texture2D_Release(texture);
    texture = NULL;
    if (dxgi)
    {
        IDXGIResource_Release(dxgi);
        dxgi = NULL;
    }

    {
        typedef HRESULT (WINAPI *GetHandles)(HANDLE, HANDLE, D3DKMT_HANDLE *, D3DKMT_HANDLE *);
        HMODULE runtime = GetModuleHandleW(L"d3dumdrt.dll");
        GetHandles get_handles = runtime ? (GetHandles)GetProcAddress(runtime, "D3DUmdRtGetResourceHandles") : NULL;
        D3DKMT_HANDLE kernel_resource = 0;
        HRESULT query_hr = E_NOTIMPL;
        ok(get_handles != NULL, "D3DUmdRtGetResourceHandles unavailable\n");
        if (get_handles)
            query_hr = get_handles(g_mock.runtime_device, g_mock.opened_runtime_resource, &kernel_resource, NULL);
        ok(FAILED(query_hr), "failed open runtime resource remained registered: 0x%08lx\n", (ULONG)query_hr);
    }

out:
    if (opened) ID3D11Texture2D_Release(opened);
    if (dxgi) IDXGIResource_Release(dxgi);
    if (texture) ID3D11Texture2D_Release(texture);
    if (ctx) ID3D11DeviceContext_Release(ctx);
    if (device) ID3D11Device_Release(device);
}

START_TEST(d3d10_ddi)
{
    HMODULE self_mod = GetModuleHandleW(NULL);
    ok(self_mod != NULL, "GetModuleHandleW(NULL) failed\n");
    ok(GetProcAddress(self_mod, "OpenAdapter10_2") != NULL,
            "OpenAdapter10_2 must be exported by test executable\n");
    if (!GetProcAddress(self_mod, "OpenAdapter10_2"))
        return;

    test_ddi10_0_only_umd(self_mod);
    test_ddi10_1_only_umd(self_mod);
    test_failed_open_resource_cleanup(self_mod);
}
