/*
 * PROJECT: ReactOS Direct3D 11 runtime
 * LICENSE: GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE: Native unordered access, output bindings, and compute commands
 */

/* Updating CPU state before a driver callback lets reentrant state refreshes
 * see the new bindings. Keep old DDI objects alive until that bind completes. */
template<class Interface, UINT Count> class NativeBindingSnapshot
{
    Interface *objects[Count];
public:
    explicit NativeBindingSnapshot(Interface *const *slots)
    {
        for (UINT i = 0; i < Count; ++i)
        {
            objects[i] = slots[i];
            if (objects[i]) NativeBindingObject(objects[i])->Retain();
        }
    }
    ~NativeBindingSnapshot()
    {
        for (UINT i = 0; i < Count; ++i) if (objects[i]) NativeBindingObject(objects[i])->Drop();
    }
};

HRESULT STDMETHODCALLTYPE NativeDevice::CreateUnorderedAccessView(ID3D11Resource *resource,
        const D3D11_UNORDERED_ACCESS_VIEW_DESC *input, ID3D11UnorderedAccessView **out)
{
    return CreateAccessView(resource, input, NATIVE_PLANE_OF_FORMAT, out);
}

HRESULT NativeDevice::CreateAccessView(ID3D11Resource *resource,
        const D3D11_UNORDERED_ACCESS_VIEW_DESC *input, UINT plane, ID3D11UnorderedAccessView **out)
{
    if (out) *out = NULL;
    if (!resource) return E_INVALIDARG;
    if (NativeTexture2D *texture = NativeTexture(resource, this))
        if (texture->read_only) return E_INVALIDARG;
    if (!functions.pfnCalcPrivateUnorderedAccessViewSize || !functions.pfnCreateUnorderedAccessView
            || !functions.pfnDestroyUnorderedAccessView) return E_NOTIMPL;
    D3D11_UNORDERED_ACCESS_VIEW_DESC desc;
    ZeroMemory(&desc, sizeof(desc));
    D3D11DDIARG_CREATEUNORDEREDACCESSVIEW args = {};
    if (input) desc = *input;
    if (NativeBuffer *buffer = GetNativeBuffer(resource, this))
    {
        if (!(buffer->desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS)) return E_INVALIDARG;
        bool structured = !!(buffer->desc.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_STRUCTURED);
        if (!input)
        {
            if (!structured) return E_INVALIDARG;
            desc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
            desc.Buffer.NumElements = buffer->desc.ByteWidth / buffer->desc.StructureByteStride;
        }
        if (desc.ViewDimension != D3D11_UAV_DIMENSION_BUFFER) return E_INVALIDARG;
        plane = 0;
        UINT flags = desc.Buffer.Flags, stride;
        if (flags & ~(D3D11_BUFFER_UAV_FLAG_RAW | D3D11_BUFFER_UAV_FLAG_APPEND | D3D11_BUFFER_UAV_FLAG_COUNTER))
            return E_INVALIDARG;
        if ((flags & D3D11_BUFFER_UAV_FLAG_APPEND) && (flags & D3D11_BUFFER_UAV_FLAG_COUNTER)) return E_INVALIDARG;
        if (structured)
        {
            if (desc.Format != DXGI_FORMAT_UNKNOWN || (flags & D3D11_BUFFER_UAV_FLAG_RAW)) return E_INVALIDARG;
            stride = buffer->desc.StructureByteStride;
        }
        else if (flags & D3D11_BUFFER_UAV_FLAG_RAW)
        {
            if (flags != D3D11_BUFFER_UAV_FLAG_RAW || desc.Format != DXGI_FORMAT_R32_TYPELESS
                    || desc.Buffer.FirstElement * sizeof(UINT) % D3D11_RAW_UAV_SRV_BYTE_ALIGNMENT
                    || !(buffer->desc.MiscFlags & D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS)) return E_INVALIDARG;
            stride = sizeof(UINT);
        }
        else
        {
            if (flags || FAILED(NativeBufferViewStride(this, desc.Format, false, &stride))) return E_INVALIDARG;
            UINT support = 0;
            if (FAILED(CheckFormatSupport(desc.Format, &support))
                    || !(support & D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW)) return E_INVALIDARG;
        }
        if (!NativeBufferViewRange(desc.Buffer.FirstElement, desc.Buffer.NumElements, stride, buffer->desc.ByteWidth))
            return E_INVALIDARG;
        args.ResourceDimension = D3D10DDIRESOURCE_BUFFER;
        args.hDrvResource = buffer->handle;
        args.Buffer.FirstElement = desc.Buffer.FirstElement;
        args.Buffer.NumElements = desc.Buffer.NumElements;
        args.Buffer.Flags = flags;
    }
    else
    {
        NativeTextureInfo info;
        if (!GetNativeTexture(resource, this, &info) || !(info.desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS)
                || info.desc.SampleDesc.Count != 1 || feature_level < D3D_FEATURE_LEVEL_11_0) return E_INVALIDARG;
        bool one = info.dimension == D3D10DDIRESOURCE_TEXTURE1D;
        bool volume = info.dimension == D3D10DDIRESOURCE_TEXTURE3D;
        if (!input)
        {
            desc.Format = info.desc.Format;
            desc.ViewDimension = volume ? D3D11_UAV_DIMENSION_TEXTURE3D : one
                    ? (info.desc.ArraySize > 1 ? D3D11_UAV_DIMENSION_TEXTURE1DARRAY : D3D11_UAV_DIMENSION_TEXTURE1D)
                    : (info.desc.ArraySize > 1 ? D3D11_UAV_DIMENSION_TEXTURE2DARRAY : D3D11_UAV_DIMENSION_TEXTURE2D);
            if (volume) desc.Texture3D.WSize = info.depth;
            else desc.Texture2DArray.ArraySize = info.desc.ArraySize;
        }
        if (desc.Format == DXGI_FORMAT_UNKNOWN) desc.Format = info.desc.Format;
        UINT support = 0;
        if ((!NativeViewFormatCompatible(info, desc.Format) && !NativeWordViewCompatible(info.desc.Format, desc.Format)
                && !NativeChromaWordView(info.desc.Format, desc.Format)) || FAILED(CheckFormatSupport(desc.Format, &support))
                || !(support & D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW)
                || !NativeViewPlane(info.desc.Format, desc.Format, plane, &plane)) return E_INVALIDARG;
        UINT mip = desc.Texture2D.MipSlice;
        if (mip >= info.desc.MipLevels) return E_INVALIDARG;
        args.hDrvResource = info.handle;
        if (desc.ViewDimension == D3D11_UAV_DIMENSION_TEXTURE3D)
        {
            if (!volume || !NativeViewSliceRange(desc.Texture3D.FirstWSlice, desc.Texture3D.WSize,
                    max(1u, info.depth >> mip))) return E_INVALIDARG;
            args.ResourceDimension = D3D10DDIRESOURCE_TEXTURE3D;
            args.Tex3D.MipSlice = mip;
            args.Tex3D.FirstW = desc.Texture3D.FirstWSlice;
            args.Tex3D.WSize = desc.Texture3D.WSize;
        }
        else
        {
            if (volume || (one ? (desc.ViewDimension != D3D11_UAV_DIMENSION_TEXTURE1D
                    && desc.ViewDimension != D3D11_UAV_DIMENSION_TEXTURE1DARRAY)
                    : (desc.ViewDimension != D3D11_UAV_DIMENSION_TEXTURE2D
                    && desc.ViewDimension != D3D11_UAV_DIMENSION_TEXTURE2DARRAY))) return E_INVALIDARG;
            bool array = desc.ViewDimension == D3D11_UAV_DIMENSION_TEXTURE1DARRAY
                    || desc.ViewDimension == D3D11_UAV_DIMENSION_TEXTURE2DARRAY;
            UINT first = array ? desc.Texture2DArray.FirstArraySlice : 0;
            UINT count = array ? desc.Texture2DArray.ArraySize : 1;
            if (!NativeViewSliceRange(first, count, info.desc.ArraySize)) return E_INVALIDARG;
            if (array) desc.Texture2DArray.ArraySize = count;
            args.ResourceDimension = one ? D3D10DDIRESOURCE_TEXTURE1D : D3D10DDIRESOURCE_TEXTURE2D;
            args.Tex2D.MipSlice = mip;
            args.Tex2D.FirstArraySlice = first;
            args.Tex2D.ArraySize = count;
        }
    }
    args.Format = desc.Format;
    if (!out) return S_FALSE;
    NativeLock guard(this);
    NativePlaneScope scope(this, plane);
    auto *view = new NativeUnorderedAccessView(this);
    if (!view) return E_OUTOFMEMORY;
    view->texture = resource;
    view->plane_slice = plane;
    NativeRetainResource(resource);
    view->resource_handle = args.hDrvResource;
    view->desc = desc;
    BeginCall();
    SIZE_T size = functions.pfnCalcPrivateUnorderedAccessViewSize(driver_device, &args);
    HRESULT hr = operation_error;
    if (FAILED(hr)) { view->Release(); return hr; }
    view->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!view->handle.pDrvPrivate) { view->Release(); return E_OUTOFMEMORY; }
    D3D11DDI_HRTUNORDEREDACCESSVIEW runtime_view = {view};
    BeginCall();
    functions.pfnCreateUnorderedAccessView(driver_device, &args, view->handle, runtime_view);
    hr = operation_error;
    if (FAILED(hr)) { view->Release(); return hr; }
    view->created = true;
    *out = view;
    return S_OK;
}

/* Always pass the complete OM state to the DDI. Counter resets are commands,
 * not pipeline state: refreshes and saved-state restoration must retain them. */
void NativeContext::RefreshOutputBindings(const UINT *initial)
{
    if (deferred || !device->functions.pfnSetRenderTargets) return;
    NativeLock guard(device);
    const UINT uav_slots = device->OutputUavSlots();
    D3D10DDI_HRENDERTARGETVIEW targets[8] = {};
    D3D11DDI_HUNORDEREDACCESSVIEW uavs[D3D11_1_UAV_SLOT_COUNT] = {};
    D3D10DDI_HDEPTHSTENCILVIEW depth = {};
    UINT counts[D3D11_1_UAV_SLOT_COUNT];
    for (UINT i = 0; i < 8; ++i)
    {
        auto *target = static_cast<NativeRenderTargetView *>(render_targets[i]);
        if (target && target->device == device) targets[i] = target->handle;
    }
    for (UINT i = 0; i < D3D11_1_UAV_SLOT_COUNT; ++i)
    {
        if (pixel_uavs[i]) uavs[i] = static_cast<NativeUnorderedAccessView *>(pixel_uavs[i])->handle;
        counts[i] = initial ? initial[i] : ~0u;
    }
    if (depth_view) depth = static_cast<NativeDepthView *>(depth_view)->handle;
    UINT uav_end = 0;
    for (UINT i = 0; i < uav_slots; ++i)
        if (uavs[i].pDrvPrivate) uav_end = i + 1;
    UINT uav_count = max(uav_end, driver_uav_end);
    uav_count = uav_count > render_target_count ? uav_count - render_target_count : 0;
    if (uav_count && render_target_count > driver_target_count)
        device->functions.pfnSetRenderTargets(device->driver_device, targets, render_target_count, 8 - render_target_count,
                depth, uavs + render_target_count, counts + render_target_count, render_target_count, 0,
                render_target_count, uav_slots - render_target_count);
    device->functions.pfnSetRenderTargets(device->driver_device, targets, render_target_count, 8 - render_target_count,
            depth, uavs + render_target_count, counts + render_target_count, render_target_count,
            uav_count, render_target_count, uav_count);
    driver_uav_end = uav_end;
    driver_target_count = render_target_count;
}

template<class View> static void NativeUnbindInputs(NativeContext *context, View *view)
{
    NativeViewRange range = NativeRange(view);
    if (!range.resource) return;
    NativeBindingSnapshot<ID3D11Buffer, 4> old_stream(context->stream_outputs);
    bool stream_changed = false;
    for (UINT i = 0; i < 4; ++i)
        if (context->stream_outputs[i] == range.resource)
        {
            ReplaceObject(context->stream_outputs[i], static_cast<ID3D11Buffer *>(NULL));
            stream_changed = true;
        }
    if (stream_changed) context->RefreshStreamOutput();
    for (UINT stage = 0; stage < 6; ++stage)
        for (UINT slot = 0; slot < 128; ++slot)
            if (NativeViewsOverlap(view, context->shader_resources[stage][slot]))
            {
                ID3D11ShaderResourceView *null_view = NULL;
                context->SetShaderResources(stage, slot, 1, &null_view);
            }
    NativeUnbindBufferInputs(context, range.resource);
}

void STDMETHODCALLTYPE NativeContext::CSSetUnorderedAccessViews(UINT start, UINT count,
        ID3D11UnorderedAccessView *const *input, const UINT *initial)
{
    if (StateCallIgnored()) return;
    UINT capacity = device->ComputeUavSlots();
    if (start > capacity || count > capacity - start || !device->functions.pfnCsSetUnorderedAccessViews) return;
    NativeLock guard(device);
    NativeBindingSnapshot<ID3D11RenderTargetView, 8> old_targets(render_targets);
    NativeBindingSnapshot<ID3D11UnorderedAccessView, D3D11_1_UAV_SLOT_COUNT> old_pixel_uavs(pixel_uavs);
    NativeBindingSnapshot<ID3D11DepthStencilView, 1> old_depth(&depth_view);
    NativeBindingSnapshot<ID3D11UnorderedAccessView, D3D11_1_UAV_SLOT_COUNT> old_compute_uavs(compute_uavs);
    ID3D11UnorderedAccessView *values[D3D11_1_UAV_SLOT_COUNT] = {};
    UINT counts[D3D11_1_UAV_SLOT_COUNT];
    for (UINT i = 0; i < count; ++i)
    {
        auto *view = input ? static_cast<NativeUnorderedAccessView *>(input[i]) : NULL;
        if (view && view->device != device) return;
        values[i] = view;
        counts[i] = initial ? initial[i] : ~0u;
        for (UINT j = 0; j < i; ++j) if (NativeViewsOverlap(values[i], values[j])) return;
    }
    NativeCommandArray<ID3D11UnorderedAccessView *> retained(count, values);
    if (!Captured(retained)) return;
    if (deferred && !recording_disabled)
    {
        NativeCommandArray<UINT> copied(count, counts);
        if (!Captured(copied)) return;
        Record([=](NativeContext *context) { context->CSSetUnorderedAccessViews(start, count, retained.Data(), copied.Data()); });
    }
    bool changed_output = false;
    for (UINT i = 0; i < count; ++i)
    {
        if (!values[i]) continue;
        if (!deferred) NativeWaitPendingRelease(static_cast<NativeUnorderedAccessView *>(values[i])->texture, device);
        NativeUnbindInputs(this, values[i]);
        for (UINT j = 0, end = NativeSlotEnd(compute_uavs); j < end; ++j)
        {
            if ((j < start || j >= start + count) && NativeViewsOverlap(values[i], compute_uavs[j]))
            {
                D3D11DDI_HUNORDEREDACCESSVIEW empty = {};
                UINT keep = ~0u;
                if (!deferred) device->functions.pfnCsSetUnorderedAccessViews(device->driver_device, j, 1, &empty, &keep);
                ReplaceObject(compute_uavs[j], static_cast<ID3D11UnorderedAccessView *>(NULL));
            }
        }
        for (UINT j = 0; j < 8; ++j)
            if (NativeViewsOverlap(values[i], render_targets[j]))
            { ReplaceObject(render_targets[j], static_cast<ID3D11RenderTargetView *>(NULL)); changed_output = true; }
        for (UINT j = 0, end = NativeSlotEnd(pixel_uavs); j < end; ++j)
            if (NativeViewsOverlap(values[i], pixel_uavs[j]))
            { ReplaceObject(pixel_uavs[j], static_cast<ID3D11UnorderedAccessView *>(NULL)); changed_output = true; }
        if (NativeViewsOverlap(values[i], depth_view))
        { ReplaceObject(depth_view, static_cast<ID3D11DepthStencilView *>(NULL)); changed_output = true; }
    }
    if (changed_output) RefreshOutputBindings();
    D3D11DDI_HUNORDEREDACCESSVIEW handles[D3D11_1_UAV_SLOT_COUNT] = {};
    for (UINT i = 0; i < count; ++i)
    {
        auto *view = static_cast<NativeUnorderedAccessView *>(values[i]);
        if (view) handles[i] = view->handle;
        ReplaceObject(compute_uavs[start + i], values[i]);
    }
    if (!deferred) device->functions.pfnCsSetUnorderedAccessViews(device->driver_device, start, count, handles, counts);
}

void STDMETHODCALLTYPE NativeContext::CSGetUnorderedAccessViews(UINT start, UINT count, ID3D11UnorderedAccessView **out)
{
    NativeGetSlots(device, compute_uavs, start, count, out);
}

void STDMETHODCALLTYPE NativeContext::OMSetRenderTargetsAndUnorderedAccessViews(UINT target_count,
        ID3D11RenderTargetView *const *targets, ID3D11DepthStencilView *depth, UINT start, UINT count,
        ID3D11UnorderedAccessView *const *input, const UINT *initial)
{
    if (StateCallIgnored()) return;
    bool keep_targets = target_count == D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL;
    bool keep_uavs = count == D3D11_KEEP_UNORDERED_ACCESS_VIEWS;
    if (keep_targets && keep_uavs) return;
    if (!keep_targets && (target_count > 8 || (target_count && !targets))) return;
    const UINT uav_slots = device->OutputUavSlots();
    if (!keep_uavs && (start > uav_slots || count > uav_slots - start)) return;
    if (!device->functions.pfnSetRenderTargets) return;
    NativeLock guard(device);
    NativeBindingSnapshot<ID3D11RenderTargetView, 8> old_targets(render_targets);
    NativeBindingSnapshot<ID3D11UnorderedAccessView, D3D11_1_UAV_SLOT_COUNT> old_pixel_uavs(pixel_uavs);
    NativeBindingSnapshot<ID3D11DepthStencilView, 1> old_depth(&depth_view);
    ID3D11RenderTargetView *next_targets[8] = {};
    ID3D11UnorderedAccessView *next_uavs[D3D11_1_UAV_SLOT_COUNT] = {};
    UINT counts[D3D11_1_UAV_SLOT_COUNT];
    if (keep_targets) { depth = depth_view; target_count = min(render_target_count, start); }
    else if (!keep_uavs) target_count = min(target_count, start);
    auto *depth_target = static_cast<NativeDepthView *>(depth);
    if (depth_target && depth_target->device != device) return;
    for (UINT i = 0; i < 8; ++i)
        if (i < target_count) next_targets[i] = keep_targets ? render_targets[i] : targets[i];
    for (UINT i = 0; i < D3D11_1_UAV_SLOT_COUNT; ++i)
    {
        next_uavs[i] = keep_uavs ? pixel_uavs[i] : i >= start && i - start < count && input ? input[i - start] : NULL;
        auto *view = static_cast<NativeUnorderedAccessView *>(next_uavs[i]);
        if (view && view->device != device) return;
        counts[i] = !keep_uavs && initial && i >= start && i - start < count ? initial[i - start] : ~0u;
    }
    if (keep_uavs)
        for (UINT i = 0; i < target_count; ++i) next_uavs[i] = NULL;
    const UINT uav_end = NativeSlotEnd(next_uavs), check_end = max(uav_end, 8u);
    for (UINT i = 0; i < check_end; ++i)
    {
        for (UINT j = 0; j < 8 && i < 8; ++j)
            if (i != j && NativeViewsOverlap(next_targets[i], next_targets[j])) return;
        for (UINT j = 0; j < uav_end; ++j)
        {
            if (i < 8 && NativeViewsOverlap(next_targets[i], next_uavs[j]))
            {
                if (keep_targets) next_targets[i] = NULL;
                else if (keep_uavs) next_uavs[j] = NULL;
                else return;
            }
            if (i != j && NativeViewsOverlap(next_uavs[i], next_uavs[j])) return;
        }
        if (NativeViewsOverlap(next_uavs[i], depth))
        {
            if (keep_uavs) next_uavs[i] = NULL;
            else return;
        }
    }
    /* Retain all new objects before unbinding conflicting old references. */
    NativeCommandArray<ID3D11RenderTargetView *> retained_targets(8, next_targets);
    NativeCommandArray<ID3D11UnorderedAccessView *> retained_uavs(uav_slots, next_uavs);
    NativeCommandRef<ID3D11DepthStencilView> retained_depth(depth);
    if (!Captured(retained_targets) || !Captured(retained_uavs)) return;
    if (deferred && !recording_disabled)
    {
        NativeCommandArray<UINT> copied(uav_slots, counts);
        if (!Captured(copied)) return;
        Record([=](NativeContext *context) {
            context->OMSetRenderTargetsAndUnorderedAccessViews(target_count, retained_targets.Data(), retained_depth.Get(),
                    target_count, uav_slots - target_count, retained_uavs.Data() + target_count, copied.Data() + target_count);
        });
    }
    for (UINT i = 0; i < check_end; ++i)
    {
        ID3D11RenderTargetView *target = i < 8 ? next_targets[i] : NULL;
        if (!deferred)
        {
            if (target)
                NativeWaitPendingRelease(static_cast<NativeRenderTargetView *>(target)->texture, device);
            if (next_uavs[i])
                NativeWaitPendingRelease(static_cast<NativeUnorderedAccessView *>(next_uavs[i])->texture, device);
        }
        NativeUnbindInputs(this, target);
        NativeUnbindInputs(this, next_uavs[i]);
        if (!target && !next_uavs[i] && (i || !depth)) continue;
        for (UINT j = 0, end = NativeSlotEnd(compute_uavs); j < end; ++j)
            if (NativeViewsOverlap(compute_uavs[j], target) || NativeViewsOverlap(compute_uavs[j], next_uavs[i])
                    || NativeViewsOverlap(compute_uavs[j], depth))
            {
                ID3D11UnorderedAccessView *empty = NULL;
                CSSetUnorderedAccessViews(j, 1, &empty, NULL);
            }
    }
    if (depth_target)
        for (UINT stage = 0; stage < 6; ++stage)
            for (UINT slot = 0; slot < 128; ++slot)
                if (depth_target->ConflictsWith(static_cast<NativeShaderResourceView *>(shader_resources[stage][slot])))
                {
                    ID3D11ShaderResourceView *empty = NULL;
                    SetShaderResources(stage, slot, 1, &empty);
                }
    for (UINT i = 0; i < D3D11_1_UAV_SLOT_COUNT; ++i)
        ReplaceObject(pixel_uavs[i], next_uavs[i]);
    for (UINT i = 0; i < 8; ++i)
    {
        ReplaceObject(render_targets[i], next_targets[i]);
        if (!deferred && next_targets[i] && device->functions.pfnResourceReadAfterWriteHazard
                && static_cast<NativeRenderTargetView *>(next_targets[i])->device == device)
            device->functions.pfnResourceReadAfterWriteHazard(device->driver_device,
                    static_cast<NativeRenderTargetView *>(next_targets[i])->resource_handle);
    }
    ReplaceObject(depth_view, depth);
    if (!deferred && depth_target && device->functions.pfnResourceReadAfterWriteHazard)
        device->functions.pfnResourceReadAfterWriteHazard(device->driver_device, depth_target->resource_handle);
    render_target_count = target_count;
    RefreshOutputBindings(counts);
}

void STDMETHODCALLTYPE NativeContext::OMGetRenderTargetsAndUnorderedAccessViews(UINT count,
        ID3D11RenderTargetView **targets, ID3D11DepthStencilView **depth, UINT start, UINT uav_count,
        ID3D11UnorderedAccessView **uavs)
{
    NativeLock guard(device);
    OMGetRenderTargets(count, targets, depth);
    NativeGetSlots(device, pixel_uavs, start, uav_count, uavs);
}

/* A clear copies the low bits of each value, as many as the channel of the view has */
static void NativeClearBits(DXGI_FORMAT format, const UINT values[4], UINT value[4])
{
    UINT bits[4] = {32, 32, 32, 32};
    bool sign = false;

    switch (format)
    {
        case DXGI_FORMAT_R16G16B16A16_SINT:
        case DXGI_FORMAT_R16G16_SINT:
        case DXGI_FORMAT_R16_SINT:
            bits[0] = bits[1] = bits[2] = bits[3] = 16;
            sign = true;
            break;
        case DXGI_FORMAT_R8G8B8A8_SINT:
        case DXGI_FORMAT_R8G8_SINT:
        case DXGI_FORMAT_R8_SINT:
            bits[0] = bits[1] = bits[2] = bits[3] = 8;
            sign = true;
            break;
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R16G16B16A16_UNORM:
        case DXGI_FORMAT_R16G16B16A16_UINT:
        case DXGI_FORMAT_R16G16B16A16_SNORM:
        case DXGI_FORMAT_R16G16_FLOAT:
        case DXGI_FORMAT_R16G16_UNORM:
        case DXGI_FORMAT_R16G16_UINT:
        case DXGI_FORMAT_R16G16_SNORM:
        case DXGI_FORMAT_R16_FLOAT:
        case DXGI_FORMAT_R16_UNORM:
        case DXGI_FORMAT_R16_UINT:
        case DXGI_FORMAT_R16_SNORM:
            bits[0] = bits[1] = bits[2] = bits[3] = 16;
            break;
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UINT:
        case DXGI_FORMAT_R8G8B8A8_SNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8X8_UNORM:
        case DXGI_FORMAT_R8G8_UNORM:
        case DXGI_FORMAT_R8G8_UINT:
        case DXGI_FORMAT_R8G8_SNORM:
        case DXGI_FORMAT_R8_UNORM:
        case DXGI_FORMAT_R8_UINT:
        case DXGI_FORMAT_R8_SNORM:
        case DXGI_FORMAT_A8_UNORM:
            bits[0] = bits[1] = bits[2] = bits[3] = 8;
            break;
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R10G10B10A2_UINT:
            bits[0] = bits[1] = bits[2] = 10;
            bits[3] = 2;
            break;
        case DXGI_FORMAT_R11G11B10_FLOAT:
            bits[0] = bits[1] = 11;
            bits[2] = 10;
            break;
        case DXGI_FORMAT_B5G6R5_UNORM:
            bits[0] = bits[2] = 5;
            bits[1] = 6;
            break;
        case DXGI_FORMAT_B5G5R5A1_UNORM:
            bits[0] = bits[1] = bits[2] = 5;
            bits[3] = 1;
            break;
        case DXGI_FORMAT_B4G4R4A4_UNORM:
            bits[0] = bits[1] = bits[2] = bits[3] = 4;
            break;
        default:
            break;
    }
    for (UINT i = 0; i < 4; ++i)
    {
        const UINT mask = ~0u >> (32 - bits[i]);

        value[i] = values[i] & mask;
        if (sign && (value[i] & (1u << (bits[i] - 1))))
            value[i] |= ~mask;
    }
}

#define NATIVE_CLEAR_UAV(Suffix, ValueType, Convert) \
void STDMETHODCALLTYPE NativeContext::ClearUnorderedAccessView##Suffix(ID3D11UnorderedAccessView *object, const ValueType values[4]) \
{ \
    auto *view = static_cast<NativeUnorderedAccessView *>(object); \
    if (!view || view->device != device || !values || !device->functions.pfnClearUnorderedAccessView##Suffix) return; \
    NativeLock guard(device); \
    if (deferred) \
    { \
        if (recording_disabled) return; \
        NativeCommandRef<ID3D11UnorderedAccessView> retained(object); \
        NativeCommandArray<ValueType> copied(4, values); \
        if (Captured(copied)) Record([=](NativeContext *context) { context->ClearUnorderedAccessView##Suffix(retained.Get(), copied.Data()); }); \
        return; \
    } \
    NativeWaitPendingRelease(view->texture, device); \
    ValueType value[4]; \
    Convert; \
    device->functions.pfnClearUnorderedAccessView##Suffix(device->driver_device, view->handle, value); \
}
NATIVE_CLEAR_UAV(Uint, UINT, NativeClearBits(view->desc.Format, values, value))
NATIVE_CLEAR_UAV(Float, FLOAT, NativeClearColor(values, value))
#undef NATIVE_CLEAR_UAV

void STDMETHODCALLTYPE NativeContext::Dispatch(UINT x, UINT y, UINT z)
{
    if (x > 65535 || y > 65535 || z > 65535 || (device->feature_level < D3D_FEATURE_LEVEL_11_0 && z != 1)
            || !device->functions.pfnDispatch) return;
    NativeLock guard(device);
    if (deferred)
    {
        if (!recording_disabled) Record([=](NativeContext *context) { context->Dispatch(x, y, z); });
        return;
    }
    device->functions.pfnDispatch(device->driver_device, x, y, z);
}

/* Arguments stay in GPU memory; deferred commands retain the buffer, not its
 * current contents, until playback. */
#define NATIVE_INDIRECT(Method, ArgumentCount) \
void STDMETHODCALLTYPE NativeContext::Method(ID3D11Buffer *buffer, UINT offset) \
{ \
    auto *args = GetNativeBuffer(buffer, device); \
    if (!args || !(args->desc.MiscFlags & D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS) || (offset & 3) \
            || offset > args->desc.ByteWidth || args->desc.ByteWidth - offset < ArgumentCount * sizeof(UINT) \
            || !device->functions.pfn##Method) return; \
    NativeLock guard(device); \
    if (deferred) \
    { \
        if (recording_disabled) return; \
        NativeCommandRef<ID3D11Buffer> retained(buffer); \
        Record([=](NativeContext *context) { context->Method(retained.Get(), offset); }); \
        return; \
    } \
    device->functions.pfn##Method(device->driver_device, args->handle, offset); \
}
NATIVE_INDIRECT(DispatchIndirect, 3)
NATIVE_INDIRECT(DrawInstancedIndirect, 4)
NATIVE_INDIRECT(DrawIndexedInstancedIndirect, 5)
#undef NATIVE_INDIRECT

void STDMETHODCALLTYPE NativeContext::CopyStructureCount(ID3D11Buffer *buffer, UINT offset, ID3D11UnorderedAccessView *object)
{
    auto *destination = GetNativeBuffer(buffer, device);
    auto *view = static_cast<NativeUnorderedAccessView *>(object);
    if (!destination || !view || view->device != device || (offset & 3)
            || offset > destination->desc.ByteWidth || destination->desc.ByteWidth - offset < sizeof(UINT)
            || view->desc.ViewDimension != D3D11_UAV_DIMENSION_BUFFER
            || !(view->desc.Buffer.Flags & (D3D11_BUFFER_UAV_FLAG_APPEND | D3D11_BUFFER_UAV_FLAG_COUNTER))
            || !device->functions.pfnCopyStructureCount) return;
    NativeLock guard(device);
    if (deferred)
    {
        if (recording_disabled) return;
        NativeCommandRef<ID3D11Buffer> retained_buffer(buffer);
        NativeCommandRef<ID3D11UnorderedAccessView> retained_view(object);
        Record([=](NativeContext *context) { context->CopyStructureCount(retained_buffer.Get(), offset, retained_view.Get()); });
        return;
    }
    device->functions.pfnCopyStructureCount(device->driver_device, destination->handle, offset, view->handle);
}

void NativeContext::RefreshStreamOutput()
{
    if (deferred || !device->functions.pfnSoSetTargets) return;
    NativeLock guard(device);
    D3D10DDI_HRESOURCE handles[4] = {};
    UINT offsets[4] = {~0u, ~0u, ~0u, ~0u};
    for (UINT i = 0; i < 4; ++i) if (stream_outputs[i]) handles[i] = GetNativeBuffer(stream_outputs[i], device)->handle;
    device->functions.pfnSoSetTargets(device->driver_device, 4, 0, handles, offsets);
}

void STDMETHODCALLTYPE NativeContext::SOSetTargets(UINT count, ID3D11Buffer *const *buffers, const UINT *offsets)
{
    if (StateCallIgnored()) return;
    if (count > 4 || (count && (!buffers || !offsets)) || !device->functions.pfnSoSetTargets) return;
    NativeLock guard(device);
    NativeBindingSnapshot<ID3D11RenderTargetView, 8> old_targets(render_targets);
    NativeBindingSnapshot<ID3D11UnorderedAccessView, D3D11_1_UAV_SLOT_COUNT> old_pixel_uavs(pixel_uavs);
    NativeBindingSnapshot<ID3D11DepthStencilView, 1> old_depth(&depth_view);
    D3D10DDI_HRESOURCE handles[4] = {};
    for (UINT i = 0; i < count; ++i)
    {
        if (!buffers[i]) continue;
        auto *buffer = GetNativeBuffer(buffers[i], device);
        if (!buffer || !(buffer->desc.BindFlags & D3D11_BIND_STREAM_OUTPUT)
                || (offsets[i] != ~0u && ((offsets[i] & 3) || offsets[i] > buffer->desc.ByteWidth))) return;
        for (UINT j = 0; j < i; ++j) if (buffers[j] == buffers[i]) return;
        handles[i] = buffer->handle;
    }
    NativeCommandArray<ID3D11Buffer *> retained(count, buffers);
    if (!Captured(retained)) return;
    if (deferred && !recording_disabled)
    {
        NativeCommandArray<UINT> copied(count, offsets);
        if (!Captured(copied)) return;
        Record([=](NativeContext *context) { context->SOSetTargets(count, retained.Data(), copied.Data()); });
    }
    bool changed_output = false;
    for (UINT i = 0; i < count; ++i)
    {
        if (!buffers[i]) continue;
        NativeUnbindBufferInputs(this, buffers[i]);
        for (UINT stage = 0; stage < 6; ++stage)
            for (UINT slot = 0; slot < 128; ++slot)
                if (NativeRange(shader_resources[stage][slot]).resource == buffers[i])
                {
                    ID3D11ShaderResourceView *empty = NULL;
                    SetShaderResources(stage, slot, 1, &empty);
                }
        for (UINT j = 0; j < D3D11_1_UAV_SLOT_COUNT; ++j)
        {
            if (NativeRange(compute_uavs[j]).resource == buffers[i])
            {
                ID3D11UnorderedAccessView *empty = NULL;
                CSSetUnorderedAccessViews(j, 1, &empty, NULL);
            }
            if (NativeRange(pixel_uavs[j]).resource == buffers[i])
            { ReplaceObject(pixel_uavs[j], static_cast<ID3D11UnorderedAccessView *>(NULL)); changed_output = true; }
        }
        for (UINT j = 0; j < 8; ++j)
            if (NativeRange(render_targets[j]).resource == buffers[i])
            { ReplaceObject(render_targets[j], static_cast<ID3D11RenderTargetView *>(NULL)); changed_output = true; }
    }
    if (changed_output) RefreshOutputBindings();
    if (!deferred) device->functions.pfnSoSetTargets(device->driver_device, count, 4 - count, handles, offsets);
    for (UINT i = 0; i < 4; ++i) ReplaceObject(stream_outputs[i], i < count ? buffers[i] : NULL);
}

void STDMETHODCALLTYPE NativeContext::SOGetTargets(UINT count, ID3D11Buffer **out)
{
    NativeGetSlots(device, stream_outputs, 0, count, out);
}

void STDMETHODCALLTYPE NativeContext::DrawAuto()
{
    if (!device->functions.pfnDrawAuto) return;
    NativeLock guard(device);
    if (deferred)
    {
        if (!recording_disabled) Record([](NativeContext *context) { context->DrawAuto(); });
        return;
    }
    device->functions.pfnDrawAuto(device->driver_device);
}
