/*
 * PROJECT:     LiberNT Direct3D 11 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 10.0 / 10.1 DDI adapters for 11-on-10 user-mode drivers
 * COPYRIGHT:   Copyright 2026 LiberNT WDDM Team
 */

template<> D3D10DDI_DEVICEFUNCS &NativeDriverFunctions<D3D10DDI_DEVICEFUNCS>(NativeDevice *device)
{
    return device->ddi10_functions;
}

template<> D3D10_1DDI_DEVICEFUNCS &NativeDriverFunctions<D3D10_1DDI_DEVICEFUNCS>(NativeDevice *device)
{
    return device->ddi10_1_functions;
}

static D3D10DDIARG_CREATERESOURCE NativeDdi10ConvertResource(const D3D11DDIARG_CREATERESOURCE &src)
{
    const UINT ddi10_misc_mask = D3D10_DDI_RESOURCE_AUTO_GEN_MIP_MAP
            | D3D10_DDI_RESOURCE_MISC_SHARED
            | D3D10_DDI_RESOURCE_MISC_DISCARD_ON_PRESENT
            | D3D10_DDI_RESOURCE_MISC_REMOTE;
    assert(!(src.BindFlags & ~D3D10_DDI_BIND_MASK));
    assert(!(src.MiscFlags & ~ddi10_misc_mask));
    D3D10DDIARG_CREATERESOURCE dst = {};
    dst.pMipInfoList = src.pMipInfoList;
    dst.pInitialDataUP = src.pInitialDataUP;
    dst.ResourceDimension = src.ResourceDimension;
    dst.Usage = src.Usage;
    dst.BindFlags = src.BindFlags & D3D10_DDI_BIND_MASK;
    dst.MapFlags = src.MapFlags;
    dst.MiscFlags = src.MiscFlags & ddi10_misc_mask;
    dst.Format = src.Format;
    dst.SampleDesc = src.SampleDesc;
    dst.MipLevels = src.MipLevels;
    dst.ArraySize = src.ArraySize;
    dst.pPrimaryDesc = src.pPrimaryDesc;
    return dst;
}

static D3D10DDIARG_CREATESHADERRESOURCEVIEW NativeDdi10ConvertSrv(const D3D11DDIARG_CREATESHADERRESOURCEVIEW &src)
{
    D3D10DDIARG_CREATESHADERRESOURCEVIEW dst = {};
    dst.hDrvResource = src.hDrvResource;
    dst.Format = src.Format;
    dst.ResourceDimension = src.ResourceDimension;
    switch (src.ResourceDimension)
    {
        case D3D10DDIRESOURCE_BUFFER:
            dst.Buffer = src.Buffer;
            break;
        case D3D11DDIRESOURCE_BUFFEREX:
            assert(!(src.BufferEx.Flags & D3D11_BUFFEREX_SRV_FLAG_RAW));
            dst.ResourceDimension = D3D10DDIRESOURCE_BUFFER;
            dst.Buffer.FirstElement = src.BufferEx.FirstElement;
            dst.Buffer.NumElements = src.BufferEx.NumElements;
            break;
        case D3D10DDIRESOURCE_TEXTURE1D: dst.Tex1D = src.Tex1D; break;
        case D3D10DDIRESOURCE_TEXTURE2D: dst.Tex2D = src.Tex2D; break;
        case D3D10DDIRESOURCE_TEXTURE3D: dst.Tex3D = src.Tex3D; break;
        case D3D10DDIRESOURCE_TEXTURECUBE:
            assert(src.TexCube.First2DArrayFace == 0);
            assert(src.TexCube.NumCubes <= 1);
            dst.TexCube.MostDetailedMip = src.TexCube.MostDetailedMip;
            dst.TexCube.MipLevels = src.TexCube.MipLevels;
            break;
        default:
            assert(0 && "Unexpected D3D10 SRV dimension");
            break;
    }
    return dst;
}

static D3D10_1DDIARG_CREATESHADERRESOURCEVIEW NativeDdi10_1ConvertSrv(const D3D11DDIARG_CREATESHADERRESOURCEVIEW &src)
{
    D3D10_1DDIARG_CREATESHADERRESOURCEVIEW dst = {};
    dst.hDrvResource = src.hDrvResource;
    dst.Format = src.Format;
    dst.ResourceDimension = src.ResourceDimension;
    switch (src.ResourceDimension)
    {
        case D3D10DDIRESOURCE_BUFFER:
            dst.Buffer = src.Buffer;
            break;
        case D3D11DDIRESOURCE_BUFFEREX:
            assert(!(src.BufferEx.Flags & D3D11_BUFFEREX_SRV_FLAG_RAW));
            dst.ResourceDimension = D3D10DDIRESOURCE_BUFFER;
            dst.Buffer.FirstElement = src.BufferEx.FirstElement;
            dst.Buffer.NumElements = src.BufferEx.NumElements;
            break;
        case D3D10DDIRESOURCE_TEXTURE1D: dst.Tex1D = src.Tex1D; break;
        case D3D10DDIRESOURCE_TEXTURE2D: dst.Tex2D = src.Tex2D; break;
        case D3D10DDIRESOURCE_TEXTURE3D: dst.Tex3D = src.Tex3D; break;
        case D3D10DDIRESOURCE_TEXTURECUBE: dst.TexCube = src.TexCube; break;
        default:
            assert(0 && "Unexpected D3D10.1 SRV dimension");
            break;
    }
    return dst;
}

static D3D10DDIARG_CREATEDEPTHSTENCILVIEW NativeDdi10ConvertDsv(const D3D11DDIARG_CREATEDEPTHSTENCILVIEW &src)
{
    assert(src.Flags == 0);
    D3D10DDIARG_CREATEDEPTHSTENCILVIEW dst = {};
    dst.hDrvResource = src.hDrvResource;
    dst.Format = src.Format;
    dst.ResourceDimension = src.ResourceDimension;
    switch (src.ResourceDimension)
    {
        case D3D10DDIRESOURCE_TEXTURE1D: dst.Tex1D = src.Tex1D; break;
        case D3D10DDIRESOURCE_TEXTURE2D: dst.Tex2D = src.Tex2D; break;
        case D3D10DDIRESOURCE_TEXTURECUBE: dst.TexCube = src.TexCube; break;
        default:
            assert(0 && "Unexpected D3D10 DSV dimension");
            break;
    }
    return dst;
}

static D3D10_DDI_BLEND_DESC NativeDdi10ConvertBlend(const D3D10_1_DDI_BLEND_DESC &src)
{
    D3D10_DDI_BLEND_DESC dst = {};
    UINT primary = 0;
    for (UINT i = 0; i < D3D10_DDI_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
    {
        if (src.RenderTarget[i].BlendEnable)
        {
            primary = i;
            break;
        }
    }
    dst.AlphaToCoverageEnable = src.AlphaToCoverageEnable;
    dst.SrcBlend = src.RenderTarget[primary].SrcBlend;
    dst.DestBlend = src.RenderTarget[primary].DestBlend;
    dst.BlendOp = src.RenderTarget[primary].BlendOp;
    dst.SrcBlendAlpha = src.RenderTarget[primary].SrcBlendAlpha;
    dst.DestBlendAlpha = src.RenderTarget[primary].DestBlendAlpha;
    dst.BlendOpAlpha = src.RenderTarget[primary].BlendOpAlpha;
    for (UINT i = 0; i < D3D10_DDI_SIMULTANEOUS_RENDER_TARGET_COUNT; ++i)
    {
        dst.BlendEnable[i] = src.RenderTarget[i].BlendEnable;
        dst.RenderTargetWriteMask[i] = src.RenderTarget[i].RenderTargetWriteMask;
    }
    return dst;
}

template<typename Table>
static void APIENTRY NativeDdi10SetRenderTargets(D3D10DDI_HDEVICE h,
        const D3D10DDI_HRENDERTARGETVIEW *rtvs, UINT num_rtvs, UINT clear_slots,
        D3D10DDI_HDEPTHSTENCILVIEW dsv,
        const D3D11DDI_HUNORDEREDACCESSVIEW *, const UINT *, UINT, UINT num_uavs, UINT, UINT)
{
    assert(num_uavs == 0);
    (void)num_uavs;
    NativeDriverFunctions<Table>(NativeWddm20Device(h)).pfnSetRenderTargets(h, rtvs, num_rtvs, clear_slots, dsv);
}

template<typename Table>
static SIZE_T APIENTRY NativeDdi10CalcPrivateResourceSize(D3D10DDI_HDEVICE h,
        const D3D11DDIARG_CREATERESOURCE *args)
{
    D3D10DDIARG_CREATERESOURCE converted = NativeDdi10ConvertResource(*args);
    return NativeDriverFunctions<Table>(NativeWddm20Device(h)).pfnCalcPrivateResourceSize(h, &converted);
}

template<typename Table>
static void APIENTRY NativeDdi10CreateResource(D3D10DDI_HDEVICE h,
        const D3D11DDIARG_CREATERESOURCE *args, D3D10DDI_HRESOURCE res, D3D10DDI_HRTRESOURCE rt)
{
    D3D10DDIARG_CREATERESOURCE converted = NativeDdi10ConvertResource(*args);
    NativeDriverFunctions<Table>(NativeWddm20Device(h)).pfnCreateResource(h, &converted, res, rt);
}

static SIZE_T APIENTRY NativeDdi10CalcPrivateShaderResourceViewSize(D3D10DDI_HDEVICE h,
        const D3D11DDIARG_CREATESHADERRESOURCEVIEW *args)
{
    D3D10DDIARG_CREATESHADERRESOURCEVIEW converted = NativeDdi10ConvertSrv(*args);
    return NativeWddm20Device(h)->ddi10_functions.pfnCalcPrivateShaderResourceViewSize(h, &converted);
}

static void APIENTRY NativeDdi10CreateShaderResourceView(D3D10DDI_HDEVICE h,
        const D3D11DDIARG_CREATESHADERRESOURCEVIEW *args,
        D3D10DDI_HSHADERRESOURCEVIEW view, D3D10DDI_HRTSHADERRESOURCEVIEW rt)
{
    D3D10DDIARG_CREATESHADERRESOURCEVIEW converted = NativeDdi10ConvertSrv(*args);
    NativeWddm20Device(h)->ddi10_functions.pfnCreateShaderResourceView(h, &converted, view, rt);
}

static SIZE_T APIENTRY NativeDdi10_1CalcPrivateShaderResourceViewSize(D3D10DDI_HDEVICE h,
        const D3D11DDIARG_CREATESHADERRESOURCEVIEW *args)
{
    D3D10_1DDIARG_CREATESHADERRESOURCEVIEW converted = NativeDdi10_1ConvertSrv(*args);
    return NativeWddm20Device(h)->ddi10_1_functions.pfnCalcPrivateShaderResourceViewSize(h, &converted);
}

static void APIENTRY NativeDdi10_1CreateShaderResourceView(D3D10DDI_HDEVICE h,
        const D3D11DDIARG_CREATESHADERRESOURCEVIEW *args,
        D3D10DDI_HSHADERRESOURCEVIEW view, D3D10DDI_HRTSHADERRESOURCEVIEW rt)
{
    D3D10_1DDIARG_CREATESHADERRESOURCEVIEW converted = NativeDdi10_1ConvertSrv(*args);
    NativeWddm20Device(h)->ddi10_1_functions.pfnCreateShaderResourceView(h, &converted, view, rt);
}

template<typename Table>
static SIZE_T APIENTRY NativeDdi10CalcPrivateDepthStencilViewSize(D3D10DDI_HDEVICE h,
        const D3D11DDIARG_CREATEDEPTHSTENCILVIEW *args)
{
    D3D10DDIARG_CREATEDEPTHSTENCILVIEW converted = NativeDdi10ConvertDsv(*args);
    return NativeDriverFunctions<Table>(NativeWddm20Device(h)).pfnCalcPrivateDepthStencilViewSize(h, &converted);
}

template<typename Table>
static void APIENTRY NativeDdi10CreateDepthStencilView(D3D10DDI_HDEVICE h,
        const D3D11DDIARG_CREATEDEPTHSTENCILVIEW *args,
        D3D10DDI_HDEPTHSTENCILVIEW view, D3D10DDI_HRTDEPTHSTENCILVIEW rt)
{
    D3D10DDIARG_CREATEDEPTHSTENCILVIEW converted = NativeDdi10ConvertDsv(*args);
    NativeDriverFunctions<Table>(NativeWddm20Device(h)).pfnCreateDepthStencilView(h, &converted, view, rt);
}

static SIZE_T APIENTRY NativeDdi10CalcPrivateBlendStateSize(D3D10DDI_HDEVICE h,
        const D3D10_1_DDI_BLEND_DESC *desc)
{
    D3D10_DDI_BLEND_DESC converted = NativeDdi10ConvertBlend(*desc);
    return NativeWddm20Device(h)->ddi10_functions.pfnCalcPrivateBlendStateSize(h, &converted);
}

static void APIENTRY NativeDdi10CreateBlendState(D3D10DDI_HDEVICE h,
        const D3D10_1_DDI_BLEND_DESC *desc, D3D10DDI_HBLENDSTATE state, D3D10DDI_HRTBLENDSTATE rt)
{
    D3D10_DDI_BLEND_DESC converted = NativeDdi10ConvertBlend(*desc);
    NativeWddm20Device(h)->ddi10_functions.pfnCreateBlendState(h, &converted, state, rt);
}

template<typename Table>
static SIZE_T APIENTRY NativeDdi10CalcPrivateGeometryShaderWithStreamOutput(D3D10DDI_HDEVICE h,
        const D3D11DDIARG_CREATEGEOMETRYSHADERWITHSTREAMOUTPUT *args,
        const D3D10DDIARG_STAGE_IO_SIGNATURES *signatures)
{
    assert(args->RasterizedStream == 0);
    D3D10DDIARG_STREAM_OUTPUT_DECLARATION_ENTRY stack_entries[64];
    D3D10DDIARG_STREAM_OUTPUT_DECLARATION_ENTRY *entries = stack_entries;
    if (args->NumEntries > ARRAYSIZE(stack_entries))
    {
        entries = static_cast<D3D10DDIARG_STREAM_OUTPUT_DECLARATION_ENTRY *>(
                HeapAlloc(GetProcessHeap(), 0, args->NumEntries * sizeof(*entries)));
        if (!entries)
        {
            NativeWddm20Device(h)->operation_error = E_OUTOFMEMORY;
            return 0;
        }
    }
    for (UINT i = 0; i < args->NumEntries; ++i)
    {
        assert(args->pOutputStreamDecl[i].Stream == 0);
        entries[i].OutputSlot = args->pOutputStreamDecl[i].OutputSlot;
        entries[i].RegisterIndex = args->pOutputStreamDecl[i].RegisterIndex;
        entries[i].RegisterMask = args->pOutputStreamDecl[i].RegisterMask;
    }
    D3D10DDIARG_CREATEGEOMETRYSHADERWITHSTREAMOUTPUT converted = {};
    converted.pShaderCode = args->pShaderCode;
    converted.pOutputStreamDecl = args->NumEntries ? entries : NULL;
    converted.NumEntries = args->NumEntries;
    converted.StreamOutputStrideInBytes =
            (args->NumStrides && args->BufferStridesInBytes) ? args->BufferStridesInBytes[0] : 0;
    SIZE_T size = NativeDriverFunctions<Table>(NativeWddm20Device(h))
            .pfnCalcPrivateGeometryShaderWithStreamOutput(h, &converted, signatures);
    if (entries != stack_entries) HeapFree(GetProcessHeap(), 0, entries);
    return size;
}

template<typename Table>
static void APIENTRY NativeDdi10CreateGeometryShaderWithStreamOutput(D3D10DDI_HDEVICE h,
        const D3D11DDIARG_CREATEGEOMETRYSHADERWITHSTREAMOUTPUT *args,
        D3D10DDI_HSHADER shader, D3D10DDI_HRTSHADER rt,
        const D3D10DDIARG_STAGE_IO_SIGNATURES *signatures)
{
    assert(args->RasterizedStream == 0);
    D3D10DDIARG_STREAM_OUTPUT_DECLARATION_ENTRY stack_entries[64];
    D3D10DDIARG_STREAM_OUTPUT_DECLARATION_ENTRY *entries = stack_entries;
    if (args->NumEntries > ARRAYSIZE(stack_entries))
    {
        entries = static_cast<D3D10DDIARG_STREAM_OUTPUT_DECLARATION_ENTRY *>(
                HeapAlloc(GetProcessHeap(), 0, args->NumEntries * sizeof(*entries)));
        if (!entries)
        {
            NativeWddm20Device(h)->operation_error = E_OUTOFMEMORY;
            return;
        }
    }
    for (UINT i = 0; i < args->NumEntries; ++i)
    {
        assert(args->pOutputStreamDecl[i].Stream == 0);
        entries[i].OutputSlot = args->pOutputStreamDecl[i].OutputSlot;
        entries[i].RegisterIndex = args->pOutputStreamDecl[i].RegisterIndex;
        entries[i].RegisterMask = args->pOutputStreamDecl[i].RegisterMask;
    }
    D3D10DDIARG_CREATEGEOMETRYSHADERWITHSTREAMOUTPUT converted = {};
    converted.pShaderCode = args->pShaderCode;
    converted.pOutputStreamDecl = args->NumEntries ? entries : NULL;
    converted.NumEntries = args->NumEntries;
    converted.StreamOutputStrideInBytes =
            (args->NumStrides && args->BufferStridesInBytes) ? args->BufferStridesInBytes[0] : 0;
    NativeDriverFunctions<Table>(NativeWddm20Device(h))
            .pfnCreateGeometryShaderWithStreamOutput(h, &converted, shader, rt, signatures);
    if (entries != stack_entries) HeapFree(GetProcessHeap(), 0, entries);
}

template<typename Table>
static void NativeDdi10InstallCommon(NativeDevice *device, const Table &d)
{
    auto &f = device->functions;
#define SAME(Name) f.pfn##Name = d.pfn##Name
#define LIVE(Name) f.pfn##Name = d.pfn##Name ? NATIVE_LIVE(Table, Name) : NULL
    LIVE(DefaultConstantBufferUpdateSubresourceUP); LIVE(VsSetConstantBuffers); LIVE(PsSetShaderResources);
    LIVE(PsSetShader); LIVE(PsSetSamplers); LIVE(VsSetShader); LIVE(DrawIndexed); LIVE(Draw);
    LIVE(DynamicIABufferMapNoOverwrite); LIVE(DynamicIABufferUnmap); LIVE(DynamicConstantBufferMapDiscard);
    LIVE(DynamicIABufferMapDiscard); LIVE(DynamicConstantBufferUnmap); LIVE(PsSetConstantBuffers);
    LIVE(IaSetInputLayout); LIVE(IaSetVertexBuffers); LIVE(IaSetIndexBuffer); LIVE(DrawIndexedInstanced);
    LIVE(DrawInstanced); LIVE(DynamicResourceMapDiscard); LIVE(DynamicResourceUnmap); LIVE(GsSetConstantBuffers);
    LIVE(GsSetShader); LIVE(IaSetTopology); LIVE(StagingResourceMap); LIVE(StagingResourceUnmap);
    LIVE(VsSetShaderResources); LIVE(VsSetSamplers); LIVE(GsSetShaderResources); LIVE(GsSetSamplers);
    f.pfnSetRenderTargets = d.pfnSetRenderTargets ? NativeDdi10SetRenderTargets<Table> : NULL;
    LIVE(ShaderResourceViewReadAfterWriteHazard); LIVE(ResourceReadAfterWriteHazard);
    LIVE(SetBlendState); LIVE(SetDepthStencilState); LIVE(SetRasterizerState); LIVE(QueryEnd); LIVE(QueryBegin);
    LIVE(ResourceCopyRegion); LIVE(ResourceUpdateSubresourceUP); LIVE(SoSetTargets); LIVE(DrawAuto);
    LIVE(SetViewports); LIVE(SetScissorRects); LIVE(ClearRenderTargetView); LIVE(ClearDepthStencilView);
    LIVE(SetPredication); LIVE(QueryGetData); LIVE(Flush); LIVE(GenMips); LIVE(ResourceCopy);
    LIVE(ResourceResolveSubresource); LIVE(ResourceMap); LIVE(ResourceUnmap); LIVE(ResourceIsStagingBusy);
    f.pfnCalcPrivateResourceSize = d.pfnCalcPrivateResourceSize ? NativeDdi10CalcPrivateResourceSize<Table> : NULL;
    SAME(CalcPrivateOpenedResourceSize);
    f.pfnCreateResource = d.pfnCreateResource ? NativeDdi10CreateResource<Table> : NULL;
    SAME(OpenResource); SAME(DestroyResource); SAME(DestroyShaderResourceView);
    SAME(CalcPrivateRenderTargetViewSize); SAME(CreateRenderTargetView); SAME(DestroyRenderTargetView);
    f.pfnCalcPrivateDepthStencilViewSize = d.pfnCalcPrivateDepthStencilViewSize
            ? NativeDdi10CalcPrivateDepthStencilViewSize<Table> : NULL;
    f.pfnCreateDepthStencilView = d.pfnCreateDepthStencilView
            ? NativeDdi10CreateDepthStencilView<Table> : NULL;
    SAME(DestroyDepthStencilView); SAME(CalcPrivateElementLayoutSize); SAME(CreateElementLayout);
    SAME(DestroyElementLayout); SAME(DestroyBlendState);
    SAME(CalcPrivateDepthStencilStateSize); SAME(CreateDepthStencilState); SAME(DestroyDepthStencilState);
    SAME(CalcPrivateRasterizerStateSize); SAME(CreateRasterizerState); SAME(DestroyRasterizerState);
    SAME(CalcPrivateShaderSize); SAME(CreateVertexShader); SAME(CreateGeometryShader); SAME(CreatePixelShader);
    f.pfnCalcPrivateGeometryShaderWithStreamOutput = d.pfnCalcPrivateGeometryShaderWithStreamOutput
            ? NativeDdi10CalcPrivateGeometryShaderWithStreamOutput<Table> : NULL;
    f.pfnCreateGeometryShaderWithStreamOutput = d.pfnCreateGeometryShaderWithStreamOutput
            ? NativeDdi10CreateGeometryShaderWithStreamOutput<Table> : NULL;
    SAME(DestroyShader); SAME(CalcPrivateSamplerSize); SAME(CreateSampler); SAME(DestroySampler);
    SAME(CalcPrivateQuerySize); SAME(CreateQuery); SAME(DestroyQuery);
    SAME(CheckFormatSupport); SAME(CheckMultisampleQualityLevels); SAME(CheckCounterInfo); SAME(CheckCounter);
    SAME(DestroyDevice); LIVE(SetTextFilterSize);
#undef LIVE
#undef SAME
}

static void NativeDdi10InstallFunctions(NativeDevice *device)
{
    assert(device->ddi10);
    auto &f = device->functions;
    if (device->ddi10_1)
    {
        const auto &d = device->ddi10_1_functions;
        NativeDdi10InstallCommon(device, d);
        f.pfnCalcPrivateShaderResourceViewSize = d.pfnCalcPrivateShaderResourceViewSize
                ? NativeDdi10_1CalcPrivateShaderResourceViewSize : NULL;
        f.pfnCreateShaderResourceView = d.pfnCreateShaderResourceView
                ? NativeDdi10_1CreateShaderResourceView : NULL;
        f.pfnCalcPrivateBlendStateSize = d.pfnCalcPrivateBlendStateSize;
        f.pfnCreateBlendState = d.pfnCreateBlendState;
        f.pfnResourceConvert = d.pfnResourceConvert ? NATIVE_LIVE(D3D10_1DDI_DEVICEFUNCS, ResourceConvert) : NULL;
        f.pfnResourceConvertRegion = d.pfnResourceConvertRegion
                ? NATIVE_LIVE(D3D10_1DDI_DEVICEFUNCS, ResourceConvertRegion) : NULL;
    }
    else
    {
        const auto &d = device->ddi10_functions;
        NativeDdi10InstallCommon(device, d);
        f.pfnCalcPrivateShaderResourceViewSize = d.pfnCalcPrivateShaderResourceViewSize
                ? NativeDdi10CalcPrivateShaderResourceViewSize : NULL;
        f.pfnCreateShaderResourceView = d.pfnCreateShaderResourceView
                ? NativeDdi10CreateShaderResourceView : NULL;
        f.pfnCalcPrivateBlendStateSize = d.pfnCalcPrivateBlendStateSize ? NativeDdi10CalcPrivateBlendStateSize : NULL;
        f.pfnCreateBlendState = d.pfnCreateBlendState ? NativeDdi10CreateBlendState : NULL;
    }
}
