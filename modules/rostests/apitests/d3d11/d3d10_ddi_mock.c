/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Mock D3D10.0 / D3D10.1 DDI software adapter DLL for d3d10_ddi test
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3d10_1.h>
#include <d3d11.h>
#include <dxgi.h>
#include <d3dkmthk.h>
#include <d3d10umddi.h>
#include "d3d10_ddi_mock.h"

static MOCK_UMD_STATE g_mock;

typedef struct MOCK_ADAPTER
{
    UINT magic;
} MOCK_ADAPTER;

typedef struct MOCK_DEVICE
{
    UINT magic;
} MOCK_DEVICE;

MOCK_UMD_STATE * CDECL MockUmdGetState(void)
{
    return &g_mock;
}

static VOID APIENTRY MockNoopUpdateSubresourceUP(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE r, UINT s,
        const D3D10_DDI_BOX *b, const VOID *d, UINT rp, UINT dp)
{
    (void)h; (void)r; (void)s; (void)b; (void)d; (void)rp; (void)dp;
}

static VOID APIENTRY MockNoopSetCB(D3D10DDI_HDEVICE h, UINT s, UINT c, const D3D10DDI_HRESOURCE *r)
{
    (void)h; (void)s; (void)c; (void)r;
}

static VOID APIENTRY MockNoopSetSRV(D3D10DDI_HDEVICE h, UINT s, UINT c, const D3D10DDI_HSHADERRESOURCEVIEW *v)
{
    (void)h; (void)s; (void)c; (void)v;
}

static VOID APIENTRY MockNoopSetShader(D3D10DDI_HDEVICE h, D3D10DDI_HSHADER s)
{
    (void)h; (void)s;
}

static VOID APIENTRY MockNoopDrawIndexed(D3D10DDI_HDEVICE h, UINT ic, UINT si, INT bv)
{
    (void)h; (void)ic; (void)si; (void)bv;
}

static VOID APIENTRY MockNoopDrawIndexedInstanced(D3D10DDI_HDEVICE h, UINT ic, UINT inc, UINT si, INT bv, UINT sin)
{
    (void)h; (void)ic; (void)inc; (void)si; (void)bv; (void)sin;
}

static VOID APIENTRY MockNoopDrawInstanced(D3D10DDI_HDEVICE h, UINT vc, UINT ic, UINT sv, UINT si)
{
    (void)h; (void)vc; (void)ic; (void)sv; (void)si;
}

static VOID APIENTRY MockNoopDrawAuto(D3D10DDI_HDEVICE h)
{
    (void)h;
}

static VOID APIENTRY MockNoopSetInputLayout(D3D10DDI_HDEVICE h, D3D10DDI_HELEMENTLAYOUT l)
{
    (void)h; (void)l;
}

static VOID APIENTRY MockNoopSetVertexBuffers(D3D10DDI_HDEVICE h, UINT s, UINT c,
        const D3D10DDI_HRESOURCE *b, const UINT *st, const UINT *off)
{
    (void)h; (void)s; (void)c; (void)b; (void)st; (void)off;
}

static VOID APIENTRY MockNoopSetIndexBuffer(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE b, DXGI_FORMAT f, UINT o)
{
    (void)h; (void)b; (void)f; (void)o;
}

static VOID APIENTRY MockNoopSetTopology(D3D10DDI_HDEVICE h, D3D10_DDI_PRIMITIVE_TOPOLOGY t)
{
    (void)h; (void)t;
}

static VOID APIENTRY MockNoopHazardSrv(D3D10DDI_HDEVICE h, D3D10DDI_HSHADERRESOURCEVIEW v, D3D10DDI_HRESOURCE r)
{
    (void)h; (void)v; (void)r;
}

static VOID APIENTRY MockNoopHazardRes(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE r)
{
    (void)h; (void)r;
}

static VOID APIENTRY MockNoopCopyRegion(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE dr, UINT ds,
        UINT dx, UINT dy, UINT dz, D3D10DDI_HRESOURCE sr, UINT ss, const D3D10_DDI_BOX *b)
{
    (void)h; (void)dr; (void)ds; (void)dx; (void)dy; (void)dz; (void)sr; (void)ss; (void)b;
}

static VOID APIENTRY MockNoopSoSetTargets(D3D10DDI_HDEVICE h, UINT n, UINT c,
        const D3D10DDI_HRESOURCE *b, const UINT *o)
{
    (void)h; (void)n; (void)c; (void)b; (void)o;
}

static VOID APIENTRY MockNoopSetViewports(D3D10DDI_HDEVICE h, UINT n, UINT c, const D3D10_DDI_VIEWPORT *v)
{
    (void)h; (void)n; (void)c; (void)v;
}

static VOID APIENTRY MockNoopSetScissorRects(D3D10DDI_HDEVICE h, UINT n, UINT c, const D3D10_DDI_RECT *r)
{
    (void)h; (void)n; (void)c; (void)r;
}

static VOID APIENTRY MockNoopSetPredication(D3D10DDI_HDEVICE h, D3D10DDI_HQUERY q, BOOL v)
{
    (void)h; (void)q; (void)v;
}

static VOID APIENTRY MockNoopGenMips(D3D10DDI_HDEVICE h, D3D10DDI_HSHADERRESOURCEVIEW v)
{
    (void)h; (void)v;
}

static VOID APIENTRY MockNoopResolve(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE d, UINT ds,
        D3D10DDI_HRESOURCE s, UINT ss, DXGI_FORMAT f)
{
    (void)h; (void)d; (void)ds; (void)s; (void)ss; (void)f;
}

static BOOL APIENTRY MockNoopIsStagingBusy(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE r)
{
    (void)h; (void)r;
    return FALSE;
}

static VOID APIENTRY MockNoopRelocate10(D3D10DDI_HDEVICE h, D3D10DDI_DEVICEFUNCS *f)
{
    (void)h; (void)f;
}

static VOID APIENTRY MockNoopRelocate10_1(D3D10DDI_HDEVICE h, D3D10_1DDI_DEVICEFUNCS *f)
{
    (void)h; (void)f;
}

static SIZE_T APIENTRY MockNoopCalcOpenedResource(D3D10DDI_HDEVICE h, const D3D10DDIARG_OPENRESOURCE *a)
{
    (void)h; (void)a;
    return 16;
}

static VOID APIENTRY MockNoopOpenResource(D3D10DDI_HDEVICE h, const D3D10DDIARG_OPENRESOURCE *a,
        D3D10DDI_HRESOURCE r, D3D10DDI_HRTRESOURCE rt)
{
    (void)h; (void)a; (void)r; (void)rt;
}

static VOID APIENTRY MockNoopCheckCounterInfo(D3D10DDI_HDEVICE h, D3D10DDI_COUNTER_INFO *i)
{
    (void)h;
    if (i) ZeroMemory(i, sizeof(*i));
}

static VOID APIENTRY MockNoopCheckCounter(D3D10DDI_HDEVICE h, D3D10DDI_QUERY q,
        D3D10DDI_COUNTER_TYPE *t, UINT *a, LPSTR n, UINT *nl, LPSTR u, UINT *ul, LPSTR d, UINT *dl)
{
    (void)h; (void)q; (void)t; (void)a; (void)n; (void)nl; (void)u; (void)ul; (void)d; (void)dl;
}

static VOID APIENTRY MockNoopSetTextFilterSize(D3D10DDI_HDEVICE h, UINT w, UINT ht)
{
    (void)h; (void)w; (void)ht;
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
    (void)h; (void)res; (void)rt;
    g_mock.create_resource_calls++;
    if (args && args->pMipInfoList)
    {
        g_mock.last_resource_width = args->pMipInfoList[0].TexelWidth;
        g_mock.last_resource_height = args->pMipInfoList[0].TexelHeight;
    }
    if (args)
    {
        g_mock.last_resource_format = args->Format;
        g_mock.last_resource_bind = args->BindFlags;
        g_mock.last_resource_misc = args->MiscFlags;
    }
}

static VOID APIENTRY MockDestroyResource(D3D10DDI_HDEVICE h, D3D10DDI_HRESOURCE res)
{
    (void)h; (void)res;
    g_mock.destroy_resource_calls++;
}

static SIZE_T APIENTRY MockCalcSrv10(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATESHADERRESOURCEVIEW *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateSrv10(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATESHADERRESOURCEVIEW *args,
        D3D10DDI_HSHADERRESOURCEVIEW view, D3D10DDI_HRTSHADERRESOURCEVIEW rt)
{
    (void)h; (void)view; (void)rt;
    g_mock.create_srv_calls++;
    if (args)
    {
        g_mock.last_srv_dimension = args->ResourceDimension;
        if (args->ResourceDimension == D3D10DDIRESOURCE_BUFFER)
        {
            g_mock.last_srv_first_element = args->Buffer.FirstElement;
            g_mock.last_srv_num_elements = args->Buffer.NumElements;
        }
    }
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
    if (args)
    {
        g_mock.last_srv_dimension = args->ResourceDimension;
        if (args->ResourceDimension == D3D10DDIRESOURCE_BUFFER)
        {
            g_mock.last_srv_first_element = args->Buffer.FirstElement;
            g_mock.last_srv_num_elements = args->Buffer.NumElements;
        }
        else if (args->ResourceDimension == D3D10DDIRESOURCE_TEXTURECUBE)
            g_mock.last_srv_num_cubes = args->TexCube.NumCubes;
    }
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

static SIZE_T APIENTRY MockCalcLayout(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATEELEMENTLAYOUT *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateLayout(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATEELEMENTLAYOUT *args,
        D3D10DDI_HELEMENTLAYOUT l, D3D10DDI_HRTELEMENTLAYOUT rt)
{
    (void)h; (void)args; (void)l; (void)rt;
    g_mock.create_layout_calls++;
}

static VOID APIENTRY MockDestroyLayout(D3D10DDI_HDEVICE h, D3D10DDI_HELEMENTLAYOUT l)
{
    (void)h; (void)l;
    g_mock.destroy_layout_calls++;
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

static SIZE_T APIENTRY MockCalcShader(D3D10DDI_HDEVICE h, const UINT *code,
        const D3D10DDIARG_STAGE_IO_SIGNATURES *sig)
{
    (void)h; (void)code; (void)sig;
    return 16;
}

static VOID APIENTRY MockCreateVS(D3D10DDI_HDEVICE h, const UINT *code,
        D3D10DDI_HSHADER s, D3D10DDI_HRTSHADER rt, const D3D10DDIARG_STAGE_IO_SIGNATURES *sig)
{
    (void)h; (void)code; (void)s; (void)rt; (void)sig;
    g_mock.create_vs_calls++;
}

static VOID APIENTRY MockCreateGS(D3D10DDI_HDEVICE h, const UINT *code,
        D3D10DDI_HSHADER s, D3D10DDI_HRTSHADER rt, const D3D10DDIARG_STAGE_IO_SIGNATURES *sig)
{
    (void)h; (void)code; (void)s; (void)rt; (void)sig;
}

static VOID APIENTRY MockCreatePS(D3D10DDI_HDEVICE h, const UINT *code,
        D3D10DDI_HSHADER s, D3D10DDI_HRTSHADER rt, const D3D10DDIARG_STAGE_IO_SIGNATURES *sig)
{
    (void)h; (void)code; (void)s; (void)rt; (void)sig;
}

static SIZE_T APIENTRY MockCalcGsSo(D3D10DDI_HDEVICE h,
        const D3D10DDIARG_CREATEGEOMETRYSHADERWITHSTREAMOUTPUT *args,
        const D3D10DDIARG_STAGE_IO_SIGNATURES *sig)
{
    (void)h; (void)args; (void)sig;
    return 16;
}

static VOID APIENTRY MockCreateGsSo(D3D10DDI_HDEVICE h,
        const D3D10DDIARG_CREATEGEOMETRYSHADERWITHSTREAMOUTPUT *args,
        D3D10DDI_HSHADER s, D3D10DDI_HRTSHADER rt,
        const D3D10DDIARG_STAGE_IO_SIGNATURES *sig)
{
    (void)h; (void)s; (void)rt; (void)sig;
    g_mock.create_gs_so_calls++;
    if (args)
    {
        g_mock.last_so_entries = args->NumEntries;
        g_mock.last_so_stride = args->StreamOutputStrideInBytes;
    }
}

static VOID APIENTRY MockDestroyShader(D3D10DDI_HDEVICE h, D3D10DDI_HSHADER s)
{
    (void)h; (void)s;
    g_mock.destroy_shader_calls++;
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

static SIZE_T APIENTRY MockCalcQuery(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATEQUERY *args)
{
    (void)h; (void)args;
    return 16;
}

static VOID APIENTRY MockCreateQuery(D3D10DDI_HDEVICE h, const D3D10DDIARG_CREATEQUERY *args,
        D3D10DDI_HQUERY q, D3D10DDI_HRTQUERY rt)
{
    (void)h; (void)q; (void)rt;
    g_mock.create_query_calls++;
    if (args)
        g_mock.last_query_type = args->Query;
}

static VOID APIENTRY MockDestroyQuery(D3D10DDI_HDEVICE h, D3D10DDI_HQUERY q)
{
    (void)h; (void)q;
    g_mock.destroy_query_calls++;
}

static VOID APIENTRY MockQueryBegin(D3D10DDI_HDEVICE h, D3D10DDI_HQUERY q)
{
    (void)h; (void)q;
    g_mock.query_begin_calls++;
}

static VOID APIENTRY MockQueryEnd(D3D10DDI_HDEVICE h, D3D10DDI_HQUERY q)
{
    (void)h; (void)q;
    g_mock.query_end_calls++;
}

static VOID APIENTRY MockQueryGetData(D3D10DDI_HDEVICE h, D3D10DDI_HQUERY q,
        VOID *data, UINT size, UINT flags)
{
    (void)h; (void)q; (void)flags;
    g_mock.query_getdata_calls++;
    g_mock.last_query_data_size = size;
    if (data && size == sizeof(D3D10_DDI_QUERY_DATA_PIPELINE_STATISTICS))
    {
        D3D10_DDI_QUERY_DATA_PIPELINE_STATISTICS *stats = (D3D10_DDI_QUERY_DATA_PIPELINE_STATISTICS *)data;
        stats->IAVertices = 30;
        stats->IAPrimitives = 10;
        stats->VSInvocations = 30;
        stats->GSInvocations = 10;
        stats->GSPrimitives = 10;
        stats->CInvocations = 10;
        stats->CPrimitives = 10;
        stats->PSInvocations = 640;
    }
}

static BOOL MockFormatAllowsMsaa(DXGI_FORMAT fmt)
{
    switch (fmt)
    {
        case DXGI_FORMAT_R32G32B32A32_TYPELESS:
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
        case DXGI_FORMAT_R32G32B32A32_UINT:
        case DXGI_FORMAT_R32G32B32A32_SINT:
        case DXGI_FORMAT_R16G16B16A16_TYPELESS:
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_UNORM:
        case DXGI_FORMAT_R16G16B16A16_UINT:
        case DXGI_FORMAT_R16G16B16A16_SNORM:
        case DXGI_FORMAT_R16G16B16A16_SINT:
        case DXGI_FORMAT_R32G32_TYPELESS:
        case DXGI_FORMAT_R32G32_FLOAT:
        case DXGI_FORMAT_R32G32_UINT:
        case DXGI_FORMAT_R32G32_SINT:
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
        case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R10G10B10A2_UINT:
        case DXGI_FORMAT_R11G11B10_FLOAT:
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_R8G8B8A8_UINT:
        case DXGI_FORMAT_R8G8B8A8_SNORM:
        case DXGI_FORMAT_R8G8B8A8_SINT:
        case DXGI_FORMAT_R16G16_TYPELESS:
        case DXGI_FORMAT_R16G16_FLOAT:
        case DXGI_FORMAT_R16G16_UNORM:
        case DXGI_FORMAT_R16G16_UINT:
        case DXGI_FORMAT_R16G16_SNORM:
        case DXGI_FORMAT_R16G16_SINT:
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_D32_FLOAT:
        case DXGI_FORMAT_R32_FLOAT:
        case DXGI_FORMAT_R32_UINT:
        case DXGI_FORMAT_R32_SINT:
        case DXGI_FORMAT_R24G8_TYPELESS:
        case DXGI_FORMAT_D24_UNORM_S8_UINT:
        case DXGI_FORMAT_R8G8_TYPELESS:
        case DXGI_FORMAT_R8G8_UNORM:
        case DXGI_FORMAT_R8G8_UINT:
        case DXGI_FORMAT_R8G8_SNORM:
        case DXGI_FORMAT_R8G8_SINT:
        case DXGI_FORMAT_R16_TYPELESS:
        case DXGI_FORMAT_R16_FLOAT:
        case DXGI_FORMAT_D16_UNORM:
        case DXGI_FORMAT_R16_UNORM:
        case DXGI_FORMAT_R16_UINT:
        case DXGI_FORMAT_R16_SNORM:
        case DXGI_FORMAT_R16_SINT:
        case DXGI_FORMAT_R8_TYPELESS:
        case DXGI_FORMAT_R8_UNORM:
        case DXGI_FORMAT_R8_UINT:
        case DXGI_FORMAT_R8_SNORM:
        case DXGI_FORMAT_R8_SINT:
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_TYPELESS:
        case DXGI_FORMAT_B8G8R8X8_UNORM:
        case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
            return TRUE;
        default:
            return FALSE;
    }
}

static VOID APIENTRY MockCheckFormatSupport(D3D10DDI_HDEVICE h, DXGI_FORMAT fmt, UINT *caps)
{
    (void)h;
    if (!caps)
        return;
    switch (fmt)
    {
        /* Standard float/unorm/snorm color render targets */
        case DXGI_FORMAT_R32G32B32A32_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_UNORM:
        case DXGI_FORMAT_R16G16B16A16_SNORM:
        case DXGI_FORMAT_R32G32_FLOAT:
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R11G11B10_FLOAT:
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_R8G8B8A8_SNORM:
        case DXGI_FORMAT_R16G16_FLOAT:
        case DXGI_FORMAT_R16G16_UNORM:
        case DXGI_FORMAT_R16G16_SNORM:
        case DXGI_FORMAT_R32_FLOAT:
        case DXGI_FORMAT_R8G8_UNORM:
        case DXGI_FORMAT_R8G8_SNORM:
        case DXGI_FORMAT_R16_FLOAT:
        case DXGI_FORMAT_R16_UNORM:
        case DXGI_FORMAT_R16_SNORM:
        case DXGI_FORMAT_R8_UNORM:
        case DXGI_FORMAT_R8_SNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8X8_UNORM:
        case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
            *caps = D3D10_DDI_FORMAT_SUPPORT_SHADER_SAMPLE
                  | D3D10_DDI_FORMAT_SUPPORT_RENDERTARGET
                  | D3D10_DDI_FORMAT_SUPPORT_BLENDABLE
                  | D3D10_DDI_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET
                  | D3D10_DDI_FORMAT_SUPPORT_MULTISAMPLE_LOAD;
            break;

        /* Integer render targets: never blendable, no linear shader sample */
        case DXGI_FORMAT_R32G32B32A32_UINT:
        case DXGI_FORMAT_R32G32B32A32_SINT:
        case DXGI_FORMAT_R16G16B16A16_UINT:
        case DXGI_FORMAT_R16G16B16A16_SINT:
        case DXGI_FORMAT_R32G32_UINT:
        case DXGI_FORMAT_R32G32_SINT:
        case DXGI_FORMAT_R10G10B10A2_UINT:
        case DXGI_FORMAT_R8G8B8A8_UINT:
        case DXGI_FORMAT_R8G8B8A8_SINT:
        case DXGI_FORMAT_R16G16_UINT:
        case DXGI_FORMAT_R16G16_SINT:
        case DXGI_FORMAT_R32_UINT:
        case DXGI_FORMAT_R32_SINT:
        case DXGI_FORMAT_R8G8_UINT:
        case DXGI_FORMAT_R8G8_SINT:
        case DXGI_FORMAT_R16_UINT:
        case DXGI_FORMAT_R16_SINT:
        case DXGI_FORMAT_R8_UINT:
        case DXGI_FORMAT_R8_SINT:
            *caps = D3D10_DDI_FORMAT_SUPPORT_RENDERTARGET
                  | D3D10_DDI_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET
                  | D3D10_DDI_FORMAT_SUPPORT_MULTISAMPLE_LOAD;
            break;

        /* Depth-stencil formats */
        case DXGI_FORMAT_D16_UNORM:
        case DXGI_FORMAT_D24_UNORM_S8_UINT:
        case DXGI_FORMAT_D32_FLOAT:
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
            *caps = D3D10_DDI_FORMAT_SUPPORT_MULTISAMPLE_RENDERTARGET;
            break;

        /* A8_UNORM: sample + RT + blend, no MSAA */
        case DXGI_FORMAT_A8_UNORM:
            *caps = D3D10_DDI_FORMAT_SUPPORT_SHADER_SAMPLE
                  | D3D10_DDI_FORMAT_SUPPORT_RENDERTARGET
                  | D3D10_DDI_FORMAT_SUPPORT_BLENDABLE;
            break;

        /* Sample-only formats (no RT, no MSAA) */
        case DXGI_FORMAT_R32G32B32_FLOAT:
        case DXGI_FORMAT_R9G9B9E5_SHAREDEXP:
        case DXGI_FORMAT_R8G8_B8G8_UNORM:
        case DXGI_FORMAT_G8R8_G8B8_UNORM:
        case DXGI_FORMAT_R1_UNORM:
        case DXGI_FORMAT_BC1_UNORM:
        case DXGI_FORMAT_BC1_UNORM_SRGB:
        case DXGI_FORMAT_BC2_UNORM:
        case DXGI_FORMAT_BC2_UNORM_SRGB:
        case DXGI_FORMAT_BC3_UNORM:
        case DXGI_FORMAT_BC3_UNORM_SRGB:
        case DXGI_FORMAT_BC4_UNORM:
        case DXGI_FORMAT_BC4_SNORM:
        case DXGI_FORMAT_BC5_UNORM:
        case DXGI_FORMAT_BC5_SNORM:
        case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
        case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
            *caps = D3D10_DDI_FORMAT_SUPPORT_SHADER_SAMPLE;
            break;

        /* Supported for creation/basic use only, no optional caps */
        case DXGI_FORMAT_R32G32B32_UINT:
        case DXGI_FORMAT_R32G32B32_SINT:
        case DXGI_FORMAT_X24_TYPELESS_G8_UINT:
        case DXGI_FORMAT_X32_TYPELESS_G8X24_UINT:
        case DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM:
        case DXGI_FORMAT_R32G32B32A32_TYPELESS:
        case DXGI_FORMAT_R32G32B32_TYPELESS:
        case DXGI_FORMAT_R16G16B16A16_TYPELESS:
        case DXGI_FORMAT_R32G32_TYPELESS:
        case DXGI_FORMAT_R32G8X24_TYPELESS:
        case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        case DXGI_FORMAT_R16G16_TYPELESS:
        case DXGI_FORMAT_R32_TYPELESS:
        case DXGI_FORMAT_R24G8_TYPELESS:
        case DXGI_FORMAT_R8G8_TYPELESS:
        case DXGI_FORMAT_R16_TYPELESS:
        case DXGI_FORMAT_R8_TYPELESS:
        case DXGI_FORMAT_BC1_TYPELESS:
        case DXGI_FORMAT_BC2_TYPELESS:
        case DXGI_FORMAT_BC3_TYPELESS:
        case DXGI_FORMAT_BC4_TYPELESS:
        case DXGI_FORMAT_BC5_TYPELESS:
        case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        case DXGI_FORMAT_B8G8R8X8_TYPELESS:
            *caps = 0;
            break;

        default:
            *caps = D3D10_DDI_FORMAT_SUPPORT_NOT_SUPPORTED;
            break;
    }
}

static VOID APIENTRY MockCheckMultisample(D3D10DDI_HDEVICE h, DXGI_FORMAT fmt, UINT samples, UINT *levels)
{
    (void)h;
    if (!levels)
        return;
    if (!MockFormatAllowsMsaa(fmt))
    {
        *levels = 0;
        return;
    }
    *levels = (samples == 1 || samples == 4) ? 1 : 0;
}

static VOID APIENTRY MockDestroyDevice(D3D10DDI_HDEVICE h)
{
    (void)h;
    g_mock.destroy_device_calls++;
}

static HRESULT APIENTRY MockDxgiPresent(DXGI_DDI_ARG_PRESENT *a) { (void)a; return S_OK; }
static HRESULT APIENTRY MockDxgiGetGammaCaps(DXGI_DDI_ARG_GET_GAMMA_CONTROL_CAPS *a) { (void)a; return S_OK; }
static HRESULT APIENTRY MockDxgiSetDisplayMode(DXGI_DDI_ARG_SETDISPLAYMODE *a) { (void)a; return S_OK; }
static HRESULT APIENTRY MockDxgiSetResourcePriority(DXGI_DDI_ARG_SETRESOURCEPRIORITY *a) { (void)a; return S_OK; }
static HRESULT APIENTRY MockDxgiQueryResidency(DXGI_DDI_ARG_QUERYRESOURCERESIDENCY *a) { (void)a; return S_OK; }
static HRESULT APIENTRY MockDxgiRotate(DXGI_DDI_ARG_ROTATE_RESOURCE_IDENTITIES *a) { (void)a; return S_OK; }
static HRESULT APIENTRY MockDxgiBlt(DXGI_DDI_ARG_BLT *a) { (void)a; return S_OK; }
static HRESULT APIENTRY MockDxgiResolveShared(DXGI_DDI_ARG_RESOLVESHAREDRESOURCE *a) { (void)a; return S_OK; }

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
    if (!caps || (caps->DataSize && !caps->pData)) return E_INVALIDARG;
    if (caps->DataSize)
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
    if (caps->Type == D3D11DDICAPS_SHADER)
    {
        g_mock.get_caps_shader_calls++;
        if (caps->DataSize >= sizeof(D3D11DDI_SHADER_CAPS))
        {
            D3D11DDI_SHADER_CAPS *s = (D3D11DDI_SHADER_CAPS *)caps->pData;
            s->Caps = D3D11DDICAPS_SHADER_COMPUTE_PLUS_RAW_AND_STRUCTURED_BUFFERS_IN_SHADER_4_X;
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

#define MOCK_FILL_COMMON_FUNCS(f) do { \
    (f)->pfnDefaultConstantBufferUpdateSubresourceUP = MockNoopUpdateSubresourceUP; \
    (f)->pfnVsSetConstantBuffers = MockNoopSetCB; \
    (f)->pfnPsSetShaderResources = MockNoopSetSRV; \
    (f)->pfnPsSetShader = MockNoopSetShader; \
    (f)->pfnPsSetSamplers = MockSetSamplers; \
    (f)->pfnVsSetShader = MockNoopSetShader; \
    (f)->pfnDrawIndexed = MockNoopDrawIndexed; \
    (f)->pfnDraw = MockDraw; \
    (f)->pfnDynamicIABufferMapNoOverwrite = MockNoopResourceMap; \
    (f)->pfnDynamicIABufferUnmap = MockNoopResourceUnmap; \
    (f)->pfnDynamicConstantBufferMapDiscard = MockNoopResourceMap; \
    (f)->pfnDynamicIABufferMapDiscard = MockNoopResourceMap; \
    (f)->pfnDynamicConstantBufferUnmap = MockNoopResourceUnmap; \
    (f)->pfnPsSetConstantBuffers = MockNoopSetCB; \
    (f)->pfnIaSetInputLayout = MockNoopSetInputLayout; \
    (f)->pfnIaSetVertexBuffers = MockNoopSetVertexBuffers; \
    (f)->pfnIaSetIndexBuffer = MockNoopSetIndexBuffer; \
    (f)->pfnDrawIndexedInstanced = MockNoopDrawIndexedInstanced; \
    (f)->pfnDrawInstanced = MockNoopDrawInstanced; \
    (f)->pfnDynamicResourceMapDiscard = MockNoopResourceMap; \
    (f)->pfnDynamicResourceUnmap = MockNoopResourceUnmap; \
    (f)->pfnGsSetConstantBuffers = MockNoopSetCB; \
    (f)->pfnGsSetShader = MockNoopSetShader; \
    (f)->pfnIaSetTopology = MockNoopSetTopology; \
    (f)->pfnStagingResourceMap = MockNoopResourceMap; \
    (f)->pfnStagingResourceUnmap = MockNoopResourceUnmap; \
    (f)->pfnVsSetShaderResources = MockNoopSetSRV; \
    (f)->pfnVsSetSamplers = MockSetSamplers; \
    (f)->pfnGsSetShaderResources = MockNoopSetSRV; \
    (f)->pfnGsSetSamplers = MockSetSamplers; \
    (f)->pfnSetRenderTargets = MockSetRenderTargets; \
    (f)->pfnShaderResourceViewReadAfterWriteHazard = MockNoopHazardSrv; \
    (f)->pfnResourceReadAfterWriteHazard = MockNoopHazardRes; \
    (f)->pfnSetBlendState = MockSetBlendState; \
    (f)->pfnSetDepthStencilState = MockSetDepthStencilState; \
    (f)->pfnSetRasterizerState = MockSetRasterizerState; \
    (f)->pfnQueryEnd = MockQueryEnd; \
    (f)->pfnQueryBegin = MockQueryBegin; \
    (f)->pfnResourceCopyRegion = MockNoopCopyRegion; \
    (f)->pfnResourceUpdateSubresourceUP = MockNoopUpdateSubresourceUP; \
    (f)->pfnSoSetTargets = MockNoopSoSetTargets; \
    (f)->pfnDrawAuto = MockNoopDrawAuto; \
    (f)->pfnSetViewports = MockNoopSetViewports; \
    (f)->pfnSetScissorRects = MockNoopSetScissorRects; \
    (f)->pfnClearRenderTargetView = MockClearRenderTargetView; \
    (f)->pfnClearDepthStencilView = MockClearDepthStencilView; \
    (f)->pfnSetPredication = MockNoopSetPredication; \
    (f)->pfnQueryGetData = MockQueryGetData; \
    (f)->pfnFlush = MockFlush; \
    (f)->pfnGenMips = MockNoopGenMips; \
    (f)->pfnResourceCopy = MockResourceCopy; \
    (f)->pfnResourceResolveSubresource = MockNoopResolve; \
    (f)->pfnResourceMap = MockNoopResourceMap; \
    (f)->pfnResourceUnmap = MockNoopResourceUnmap; \
    (f)->pfnResourceIsStagingBusy = MockNoopIsStagingBusy; \
    (f)->pfnCalcPrivateResourceSize = MockCalcResource; \
    (f)->pfnCalcPrivateOpenedResourceSize = MockNoopCalcOpenedResource; \
    (f)->pfnCreateResource = MockCreateResource; \
    (f)->pfnOpenResource = MockNoopOpenResource; \
    (f)->pfnDestroyResource = MockDestroyResource; \
    (f)->pfnDestroyShaderResourceView = MockDestroySrv; \
    (f)->pfnCalcPrivateRenderTargetViewSize = MockCalcRtv; \
    (f)->pfnCreateRenderTargetView = MockCreateRtv; \
    (f)->pfnDestroyRenderTargetView = MockDestroyRtv; \
    (f)->pfnCalcPrivateDepthStencilViewSize = MockCalcDsv; \
    (f)->pfnCreateDepthStencilView = MockCreateDsv; \
    (f)->pfnDestroyDepthStencilView = MockDestroyDsv; \
    (f)->pfnCalcPrivateElementLayoutSize = MockCalcLayout; \
    (f)->pfnCreateElementLayout = MockCreateLayout; \
    (f)->pfnDestroyElementLayout = MockDestroyLayout; \
    (f)->pfnDestroyBlendState = MockDestroyBlend; \
    (f)->pfnCalcPrivateDepthStencilStateSize = MockCalcDss; \
    (f)->pfnCreateDepthStencilState = MockCreateDss; \
    (f)->pfnDestroyDepthStencilState = MockDestroyDss; \
    (f)->pfnCalcPrivateRasterizerStateSize = MockCalcRast; \
    (f)->pfnCreateRasterizerState = MockCreateRast; \
    (f)->pfnDestroyRasterizerState = MockDestroyRast; \
    (f)->pfnCalcPrivateShaderSize = MockCalcShader; \
    (f)->pfnCreateVertexShader = MockCreateVS; \
    (f)->pfnCreateGeometryShader = MockCreateGS; \
    (f)->pfnCreatePixelShader = MockCreatePS; \
    (f)->pfnCalcPrivateGeometryShaderWithStreamOutput = MockCalcGsSo; \
    (f)->pfnCreateGeometryShaderWithStreamOutput = MockCreateGsSo; \
    (f)->pfnDestroyShader = MockDestroyShader; \
    (f)->pfnCalcPrivateSamplerSize = MockCalcSampler; \
    (f)->pfnCreateSampler = MockCreateSampler; \
    (f)->pfnDestroySampler = MockDestroySampler; \
    (f)->pfnCalcPrivateQuerySize = MockCalcQuery; \
    (f)->pfnCreateQuery = MockCreateQuery; \
    (f)->pfnDestroyQuery = MockDestroyQuery; \
    (f)->pfnCheckFormatSupport = MockCheckFormatSupport; \
    (f)->pfnCheckMultisampleQualityLevels = MockCheckMultisample; \
    (f)->pfnCheckCounterInfo = MockNoopCheckCounterInfo; \
    (f)->pfnCheckCounter = MockNoopCheckCounter; \
    (f)->pfnDestroyDevice = MockDestroyDevice; \
    (f)->pfnSetTextFilterSize = MockNoopSetTextFilterSize; \
} while (0)

static HRESULT APIENTRY MockCreateDevice(D3D10DDI_HADAPTER adapter, D3D10DDIARG_CREATEDEVICE *args)
{
    (void)adapter;
    if (!args) return E_INVALIDARG;
    g_mock.create_device_calls++;
    g_mock.create_device_interface = args->Interface;
    g_mock.create_device_flags = args->Flags;

    if (args->DXGIBaseDDI.pDXGIDDIBaseFunctions)
    {
        DXGI_DDI_BASE_FUNCTIONS *df = args->DXGIBaseDDI.pDXGIDDIBaseFunctions;
        df->pfnPresent = MockDxgiPresent;
        df->pfnGetGammaCaps = MockDxgiGetGammaCaps;
        df->pfnSetDisplayMode = MockDxgiSetDisplayMode;
        df->pfnSetResourcePriority = MockDxgiSetResourcePriority;
        df->pfnQueryResourceResidency = MockDxgiQueryResidency;
        df->pfnRotateResourceIdentities = MockDxgiRotate;
        df->pfnBlt = MockDxgiBlt;
        if (args->Interface == D3D10_0_7_DDI_INTERFACE_VERSION
                || args->Interface == D3D10_1_7_DDI_INTERFACE_VERSION)
            args->DXGIBaseDDI.pDXGIDDIBaseFunctions2->pfnResolveSharedResource = MockDxgiResolveShared;
    }

    if (args->Interface == D3D10_1_7_DDI_INTERFACE_VERSION
            || args->Interface == D3D10_1_x_DDI_INTERFACE_VERSION
            || args->Interface == D3D10_1_DDI_INTERFACE_VERSION)
    {
        D3D10_1DDI_DEVICEFUNCS *f = args->p10_1DeviceFuncs;
        ZeroMemory(f, sizeof(*f));
        MOCK_FILL_COMMON_FUNCS(f);
        f->pfnRelocateDeviceFuncs = MockNoopRelocate10_1;
        f->pfnCalcPrivateShaderResourceViewSize = MockCalcSrv10_1;
        f->pfnCreateShaderResourceView = MockCreateSrv10_1;
        f->pfnCalcPrivateBlendStateSize = MockCalcBlend10_1;
        f->pfnCreateBlendState = MockCreateBlend10_1;
        f->pfnResourceConvert = MockResourceCopy;
        f->pfnResourceConvertRegion = MockNoopCopyRegion;
        return S_OK;
    }

    if (args->Interface == D3D10_0_7_DDI_INTERFACE_VERSION
            || args->Interface == D3D10_0_x_DDI_INTERFACE_VERSION
            || args->Interface == D3D10_0_DDI_INTERFACE_VERSION)
    {
        D3D10DDI_DEVICEFUNCS *f = args->pDeviceFuncs;
        ZeroMemory(f, sizeof(*f));
        MOCK_FILL_COMMON_FUNCS(f);
        f->pfnRelocateDeviceFuncs = MockNoopRelocate10;
        f->pfnCalcPrivateShaderResourceViewSize = MockCalcSrv10;
        f->pfnCreateShaderResourceView = MockCreateSrv10;
        f->pfnCalcPrivateBlendStateSize = MockCalcBlend10;
        f->pfnCreateBlendState = MockCreateBlend10;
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

HRESULT APIENTRY OpenAdapter10(D3D10DDIARG_OPENADAPTER *args)
{
    MOCK_ADAPTER *a;
    if (!args || !args->pAdapterFuncs) return E_INVALIDARG;
    if (args->Interface != D3D10_0_DDI_INTERFACE_VERSION
            && args->Interface != D3D10_0_x_DDI_INTERFACE_VERSION
            && args->Interface != D3D10_0_7_DDI_INTERFACE_VERSION
            && (!g_mock.advertise_10_1
                || (args->Interface != D3D10_1_DDI_INTERFACE_VERSION
                    && args->Interface != D3D10_1_x_DDI_INTERFACE_VERSION
                    && args->Interface != D3D10_1_7_DDI_INTERFACE_VERSION)))
        return DXGI_ERROR_UNSUPPORTED;
    g_mock.open_adapter10_calls++;
    a = (MOCK_ADAPTER *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*a));
    if (!a) return E_OUTOFMEMORY;
    a->magic = 0x30314433;
    args->hAdapter.pDrvPrivate = a;
    args->pAdapterFuncs->pfnCalcPrivateDeviceSize = MockCalcPrivateDeviceSize;
    args->pAdapterFuncs->pfnCreateDevice = MockCreateDevice;
    args->pAdapterFuncs->pfnCloseAdapter = MockCloseAdapter;
    return S_OK;
}

HRESULT APIENTRY OpenAdapter10_2(D3D10DDIARG_OPENADAPTER *args)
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

/*
 * Software rasterizer D3DKMT thunks required by Windows DXGI/D3D11 when
 * loading a module via IDXGIFactory::CreateSoftwareAdapter / D3D_DRIVER_TYPE_SOFTWARE.
 */
NTSTATUS APIENTRY MockKmtOpenAdapterFromHdc(D3DKMT_OPENADAPTERFROMHDC *p)
{
    if (!p) return STATUS_INVALID_PARAMETER;
    p->hAdapter = 1;
    p->AdapterLuid.LowPart = 0;
    p->AdapterLuid.HighPart = 0;
    p->VidPnSourceId = 0;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY MockKmtOpenAdapterFromGdiDisplayName(D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME *p)
{
    if (!p) return STATUS_INVALID_PARAMETER;
    p->hAdapter = 1;
    p->AdapterLuid.LowPart = 0;
    p->AdapterLuid.HighPart = 0;
    p->VidPnSourceId = 0;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY MockKmtOpenAdapterFromDeviceName(D3DKMT_OPENADAPTERFROMDEVICENAME *p)
{
    if (!p) return STATUS_INVALID_PARAMETER;
    p->hAdapter = 1;
    p->AdapterLuid.LowPart = 0;
    p->AdapterLuid.HighPart = 0;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY MockKmtCloseAdapter(const D3DKMT_CLOSEADAPTER *p)
{
    (void)p;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY MockKmtCreateDevice(D3DKMT_CREATEDEVICE *p)
{
    if (!p) return STATUS_INVALID_PARAMETER;
    p->hDevice = 1;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY MockKmtDestroyDevice(const D3DKMT_DESTROYDEVICE *p)
{
    (void)p;
    return STATUS_SUCCESS;
}

NTSTATUS APIENTRY MockKmtQueryAdapterInfo(const D3DKMT_QUERYADAPTERINFO *p)
{
    if (!p || !p->pPrivateDriverData)
        return STATUS_INVALID_PARAMETER;

    switch (p->Type)
    {
        case KMTQAITYPE_UMDRIVERNAME:
        {
            D3DKMT_UMDFILENAMEINFO *info = (D3DKMT_UMDFILENAMEINFO *)p->pPrivateDriverData;
            HMODULE mod = NULL;
            if (p->PrivateDriverDataSize < sizeof(*info))
                return STATUS_BUFFER_TOO_SMALL;
            if (info->Version != KMTUMDVERSION_DX10 && info->Version != KMTUMDVERSION_DX11)
                return STATUS_INVALID_PARAMETER;
            if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                    | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    (LPCWSTR)MockKmtQueryAdapterInfo, &mod))
                return STATUS_UNSUCCESSFUL;
            if (!GetModuleFileNameW(mod, info->UmdFileName, ARRAYSIZE(info->UmdFileName)))
                return STATUS_UNSUCCESSFUL;
            return STATUS_SUCCESS;
        }
        case KMTQAITYPE_GETSEGMENTSIZE:
        {
            D3DKMT_SEGMENTSIZEINFO *info = (D3DKMT_SEGMENTSIZEINFO *)p->pPrivateDriverData;
            if (p->PrivateDriverDataSize < sizeof(*info))
                return STATUS_BUFFER_TOO_SMALL;
            ZeroMemory(info, sizeof(*info));
            info->SharedSystemMemorySize = 3ULL * 1024ULL * 1024ULL * 1024ULL;
            return STATUS_SUCCESS;
        }
        case KMTQAITYPE_CHECKDRIVERUPDATESTATUS:
        case KMTQAITYPE_CHECKDRIVERUPDATESTATUS_RENDER:
            if (p->PrivateDriverDataSize >= sizeof(BOOL))
                *(BOOL *)p->pPrivateDriverData = FALSE;
            return STATUS_SUCCESS;
        case KMTQAITYPE_DRIVERVERSION:
        case KMTQAITYPE_DRIVERVERSION_RENDER:
            if (p->PrivateDriverDataSize >= sizeof(UINT))
                *(UINT *)p->pPrivateDriverData = KMT_DRIVERVERSION_WDDM_1_1;
            return STATUS_SUCCESS;
        case KMTQAITYPE_ADAPTERTYPE:
        case KMTQAITYPE_ADAPTERTYPE_RENDER:
            if (p->PrivateDriverDataSize >= sizeof(D3DKMT_ADAPTERTYPE))
            {
                D3DKMT_ADAPTERTYPE *t = (D3DKMT_ADAPTERTYPE *)p->pPrivateDriverData;
                ZeroMemory(t, sizeof(*t));
                t->RenderSupported = 1;
                t->SoftwareDevice = 1;
            }
            return STATUS_SUCCESS;
        case KMTQAITYPE_UMD_DRIVER_VERSION:
            if (p->PrivateDriverDataSize >= sizeof(D3DKMT_UMD_DRIVER_VERSION))
            {
                D3DKMT_UMD_DRIVER_VERSION *v = (D3DKMT_UMD_DRIVER_VERSION *)p->pPrivateDriverData;
                v->DriverVersion.QuadPart = 0x000a000000010000ULL;
            }
            return STATUS_SUCCESS;
        case KMTQAITYPE_XBOX:
        case KMTQAITYPE_PHYSICALADAPTERDEVICEIDS:
            ZeroMemory(p->pPrivateDriverData, p->PrivateDriverDataSize);
            return STATUS_SUCCESS;
        case KMTQAITYPE_PHYSICALADAPTERCOUNT:
            if (p->PrivateDriverDataSize >= sizeof(UINT))
                *(UINT *)p->pPrivateDriverData = 1;
            return STATUS_SUCCESS;
        default:
            ZeroMemory(p->pPrivateDriverData, p->PrivateDriverDataSize);
            return STATUS_NOT_IMPLEMENTED;
    }
}

NTSTATUS APIENTRY MockKmtGetDeviceState(D3DKMT_GETDEVICESTATE *p)
{
    if (!p)
        return STATUS_INVALID_PARAMETER;
    switch (p->StateType)
    {
        case D3DKMT_DEVICESTATE_EXECUTION:
            p->ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
            return STATUS_SUCCESS;
        case D3DKMT_DEVICESTATE_PRESENT:
            ZeroMemory(&p->PresentState, sizeof(p->PresentState));
            return STATUS_SUCCESS;
        case D3DKMT_DEVICESTATE_RESET:
            p->ResetState.Value = 0;
            return STATUS_SUCCESS;
        default:
            return STATUS_INVALID_PARAMETER;
    }
}

NTSTATUS APIENTRY MockKmtWaitForVerticalBlankEvent(const D3DKMT_WAITFORVERTICALBLANKEVENT *p)
{
    (void)p;
    return STATUS_SUCCESS;
}

#define MOCK_KMT_STUB(Name) \
    NTSTATUS APIENTRY MockKmt##Name(void *p) { (void)p; return STATUS_NOT_IMPLEMENTED; }

MOCK_KMT_STUB(AcquireKeyedMutex)
MOCK_KMT_STUB(ConfigureSharedResource)
MOCK_KMT_STUB(CreateAllocation)
MOCK_KMT_STUB(CreateAllocation2)
MOCK_KMT_STUB(CreateContext)
MOCK_KMT_STUB(CreateKeyedMutex)
MOCK_KMT_STUB(CreateSynchronizationObject)
MOCK_KMT_STUB(CreateSynchronizationObject2)
MOCK_KMT_STUB(DestroyAllocation)
MOCK_KMT_STUB(DestroyContext)
MOCK_KMT_STUB(DestroyKeyedMutex)
MOCK_KMT_STUB(DestroySynchronizationObject)
MOCK_KMT_STUB(Escape)
MOCK_KMT_STUB(GetContextSchedulingPriority)
MOCK_KMT_STUB(GetDisplayModeList)
MOCK_KMT_STUB(GetMultisampleMethodList)
MOCK_KMT_STUB(GetRuntimeData)
MOCK_KMT_STUB(GetSharedPrimaryHandle)
MOCK_KMT_STUB(Lock)
MOCK_KMT_STUB(OpenKeyedMutex)
MOCK_KMT_STUB(OpenResource)
MOCK_KMT_STUB(OpenResource2)
MOCK_KMT_STUB(OpenSynchronizationObject)
MOCK_KMT_STUB(Present)
MOCK_KMT_STUB(QueryAllocationResidency)
MOCK_KMT_STUB(QueryResourceInfo)
MOCK_KMT_STUB(ReleaseKeyedMutex)
MOCK_KMT_STUB(Render)
MOCK_KMT_STUB(SetAllocationPriority)
MOCK_KMT_STUB(SetContextSchedulingPriority)
MOCK_KMT_STUB(SetDisplayMode)
MOCK_KMT_STUB(SetDisplayPrivateDriverFormat)
MOCK_KMT_STUB(SetGammaRamp)
MOCK_KMT_STUB(SetVidPnSourceOwner)
MOCK_KMT_STUB(SignalSynchronizationObject)
MOCK_KMT_STUB(SignalSynchronizationObject2)
MOCK_KMT_STUB(Unlock)
MOCK_KMT_STUB(WaitForSynchronizationObject)
MOCK_KMT_STUB(WaitForSynchronizationObject2)
