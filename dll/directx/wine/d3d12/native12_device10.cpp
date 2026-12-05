/*
 * PROJECT:     LiberNT Direct3D 12 runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     ID3D12Device6 to ID3D12Device14 methods
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 */

#include "native12.h"
#include "native12_device.h"
#include "native12_objects.h"

WINE_DEFAULT_DEBUG_CHANNEL(d3d12);

HRESULT STDMETHODCALLTYPE Native12Device::SetBackgroundProcessingMode(D3D12_BACKGROUND_PROCESSING_MODE mode,
        D3D12_MEASUREMENTS_ACTION action, HANDLE event, BOOL *further_measurements_desired)
{
    if (mode > D3D12_BACKGROUND_PROCESSING_MODE_DISABLE_PROFILING_BY_SYSTEM
            || action > D3D12_MEASUREMENTS_ACTION_DISCARD_PREVIOUS)
        return E_INVALIDARG;
    if (mode == D3D12_BACKGROUND_PROCESSING_MODE_DISABLE_BACKGROUND_WORK
            || mode == D3D12_BACKGROUND_PROCESSING_MODE_DISABLE_PROFILING_BY_SYSTEM
            || action == D3D12_MEASUREMENTS_ACTION_COMMIT_RESULTS_HIGH_PRIORITY)
        return DXGI_ERROR_SDK_COMPONENT_MISSING;
    if (event && action != D3D12_MEASUREMENTS_ACTION_COMMIT_RESULTS) return E_INVALIDARG;
    if (!background_supported)
    {
        if (action == D3D12_MEASUREMENTS_ACTION_COMMIT_RESULTS)
        {
            if (further_measurements_desired) *further_measurements_desired = FALSE;
            if (event) SetEvent(event);
        }
        return S_OK;
    }

    BOOL further = FALSE;
    BOOL *further_target = further_measurements_desired ? further_measurements_desired : &further;
    Native12BackgroundWork *deferred = NULL;
    bool signal = false;

    AcquireSRWLockExclusive(&background_lock);
    functions.pfnSetBackgroundProcessingMode(driver_device, static_cast<D3D12DDI_BACKGROUND_PROCESSING_MODE_0062>(mode),
            static_cast<D3D12DDI_MEASUREMENTS_ACTION_0062>(action), further_target);
    background_disabled = mode == D3D12_BACKGROUND_PROCESSING_MODE_DISABLE_BACKGROUND_WORK
            || mode == D3D12_BACKGROUND_PROCESSING_MODE_DISABLE_PROFILING_BY_SYSTEM;
    if (!background_disabled)
    {
        deferred = background_deferred;
        background_deferred = NULL;
        for (Native12BackgroundWork *work = deferred; work; work = work->next) ++background_running;
    }
    if (event)
    {
        signal = !background_running;
        for (UINT i = 0; !signal && i < ARRAYSIZE(background_events); ++i)
        {
            if (background_events[i]) continue;
            background_events[i] = event;
            break;
        }
    }
    ReleaseSRWLockExclusive(&background_lock);
    while (deferred)
    {
        Native12BackgroundWork *next = deferred->next;
        if (!QueueUserWorkItem(Native12BackgroundWorker, deferred, WT_EXECUTEDEFAULT))
        {
            HeapFree(GetProcessHeap(), 0, deferred);
            BackgroundDone();
            Release();
        }
        deferred = next;
    }
    if (signal) SetEvent(event);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Device::AddToStateObject(const D3D12_STATE_OBJECT_DESC *, ID3D12StateObject *,
        REFIID, void **out)
{
    if (out) *out = NULL;
    return E_NOTIMPL;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateProtectedResourceSession1(const D3D12_PROTECTED_RESOURCE_SESSION_DESC1 *,
        REFIID, void **)
{
    return E_INVALIDARG;
}

static bool Native12FeedbackFormat(DXGI_FORMAT format)
{
    return format == DXGI_FORMAT_SAMPLER_FEEDBACK_MIN_MIP_OPAQUE
            || format == DXGI_FORMAT_SAMPLER_FEEDBACK_MIP_REGION_USED_OPAQUE;
}

static bool Native12PowerOfTwo(UINT value)
{
    return value && !(value & (value - 1));
}

D3D12_SAMPLER_FEEDBACK_TIER Native12Device::SamplerFeedbackTier() const
{
    if (highest_shader_model < D3D_SHADER_MODEL_6_5) return D3D12_SAMPLER_FEEDBACK_TIER_NOT_SUPPORTED;
    return static_cast<D3D12_SAMPLER_FEEDBACK_TIER>(options.SamplerFeedbackTier);
}

static bool Native12ValidMipRegion(const D3D12_RESOURCE_DESC1 *desc, D3D12_SAMPLER_FEEDBACK_TIER tier)
{
    const D3D12_MIP_REGION &region = desc->SamplerFeedbackMipRegion;

    if (!Native12FeedbackFormat(desc->Format)) return !region.Width && !region.Height && !region.Depth;
    return tier != D3D12_SAMPLER_FEEDBACK_TIER_NOT_SUPPORTED && desc->Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D
            && desc->SampleDesc.Count == 1 && !desc->SampleDesc.Quality && desc->Layout == D3D12_TEXTURE_LAYOUT_UNKNOWN
            && region.Depth <= 1
            && Native12PowerOfTwo(region.Width) && Native12PowerOfTwo(region.Height) && region.Width >= 4
            && region.Height >= 4 && region.Width <= desc->Width / 2 && region.Height <= desc->Height / 2;
}

static bool Native12ResourceDesc(const D3D12_RESOURCE_DESC1 *in, D3D12_RESOURCE_DESC *out)
{
    out->Dimension = in->Dimension;
    out->Alignment = in->Alignment;
    out->Width = in->Width;
    out->Height = in->Height;
    out->DepthOrArraySize = in->DepthOrArraySize;
    out->MipLevels = in->MipLevels;
    out->Format = in->Format;
    out->SampleDesc = in->SampleDesc;
    out->Layout = in->Layout;
    out->Flags = in->Flags;
    return !in->SamplerFeedbackMipRegion.Width && !in->SamplerFeedbackMipRegion.Height
            && !in->SamplerFeedbackMipRegion.Depth;
}

D3D12_RESOURCE_ALLOCATION_INFO *STDMETHODCALLTYPE Native12Device::GetResourceAllocationInfo2(
        D3D12_RESOURCE_ALLOCATION_INFO *result, UINT visible_mask, UINT count, const D3D12_RESOURCE_DESC1 *descs,
        D3D12_RESOURCE_ALLOCATION_INFO1 *infos)
{
    UINT64 offset = 0, alignment = 0;
    for (UINT i = 0; i < count; ++i)
    {
        D3D12_RESOURCE_ALLOCATION_INFO info;
        D3D12_RESOURCE_DESC desc;
        bool valid = Native12ValidMipRegion(&descs[i], SamplerFeedbackTier());
        Native12ResourceDesc(&descs[i], &desc);
        GetResourceAllocationInfoRegion(&info, 1, &desc, &descs[i].SamplerFeedbackMipRegion);
        if (!valid || info.SizeInBytes == ~(UINT64)0)
        {
            result->SizeInBytes = ~(UINT64)0;
            result->Alignment = info.Alignment;
            return result;
        }
        offset = (offset + info.Alignment - 1) & ~(info.Alignment - 1);
        if (infos)
        {
            infos[i].Offset = offset;
            infos[i].Alignment = info.Alignment;
            infos[i].SizeInBytes = info.SizeInBytes;
        }
        offset += info.SizeInBytes;
        if (info.Alignment > alignment) alignment = info.Alignment;
    }
    result->SizeInBytes = offset;
    result->Alignment = alignment;
    return result;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateCommittedResource2(const D3D12_HEAP_PROPERTIES *properties,
        D3D12_HEAP_FLAGS flags, const D3D12_RESOURCE_DESC1 *desc, D3D12_RESOURCE_STATES state,
        const D3D12_CLEAR_VALUE *clear, ID3D12ProtectedResourceSession *session, REFIID iid, void **out)
{
    D3D12_RESOURCE_DESC desc0;
    if (!desc) return CreateCommittedResource1(properties, flags, NULL, state, clear, session, iid, out);
    if (session || !Native12ValidMipRegion(desc, SamplerFeedbackTier()))
    {
        if (out) *out = NULL;
        return E_INVALIDARG;
    }
    Native12ResourceDesc(desc, &desc0);
    return CreateCommittedResourceRegion(properties, flags, &desc0, state, clear, &desc->SamplerFeedbackMipRegion, iid,
            out);
}

HRESULT STDMETHODCALLTYPE Native12Device::CreatePlacedResource1(ID3D12Heap *heap, UINT64 offset,
        const D3D12_RESOURCE_DESC1 *desc, D3D12_RESOURCE_STATES state, const D3D12_CLEAR_VALUE *clear, REFIID iid,
        void **out)
{
    D3D12_RESOURCE_DESC desc0;
    if (!desc) return CreatePlacedResource(heap, offset, NULL, state, clear, iid, out);
    if (!Native12ValidMipRegion(desc, SamplerFeedbackTier()))
    {
        if (out) *out = NULL;
        return E_INVALIDARG;
    }
    Native12ResourceDesc(desc, &desc0);
    return CreatePlacedResourceRegion(heap, offset, &desc0, state, clear, &desc->SamplerFeedbackMipRegion, iid, out);
}

void STDMETHODCALLTYPE Native12Device::CreateSamplerFeedbackUnorderedAccessView(ID3D12Resource *targeted,
        ID3D12Resource *feedback, D3D12_CPU_DESCRIPTOR_HANDLE descriptor)
{
    D3D12DDI_HRESOURCE target = {};
    D3D12DDI_CPU_DESCRIPTOR_HANDLE handle;

    if (!feedback || SamplerFeedbackTier() == D3D12_SAMPLER_FEEDBACK_TIER_NOT_SUPPORTED
            || !Native12FeedbackFormat(Native12UnwrapResource(feedback)->desc.Format)
            || !functions.pfnCreateSamplerFeedbackUnorderedAccessView)
    {
        WARN("Invalid sampler feedback view.\n");
        return;
    }
    if (targeted) target = Native12UnwrapResource(targeted)->driver;
    handle.ptr = descriptor.ptr;
    functions.pfnCreateSamplerFeedbackUnorderedAccessView(driver_device, target, Native12UnwrapResource(feedback)->driver,
            handle);
}

void STDMETHODCALLTYPE Native12Device::GetCopyableFootprints1(const D3D12_RESOURCE_DESC1 *desc, UINT first,
        UINT count, UINT64 base_offset, D3D12_PLACED_SUBRESOURCE_FOOTPRINT *layouts, UINT *rows, UINT64 *row_sizes,
        UINT64 *total_bytes)
{
    D3D12_RESOURCE_DESC desc0;
    if (desc) Native12ResourceDesc(desc, &desc0);
    GetCopyableFootprints(desc ? &desc0 : NULL, first, count, base_offset, layouts, rows, row_sizes, total_bytes);
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateShaderCacheSession(const D3D12_SHADER_CACHE_SESSION_DESC *desc,
        REFIID iid, void **out)
{
    return vkd3d_create_shader_cache_session(static_cast<ID3D12Device10 *>(this), desc, &iid, out);
}

HRESULT STDMETHODCALLTYPE Native12Device::ShaderCacheControl(D3D12_SHADER_CACHE_KIND_FLAGS kinds,
        D3D12_SHADER_CACHE_CONTROL_FLAGS control)
{
    const UINT all_kinds = D3D12_SHADER_CACHE_KIND_FLAG_IMPLICIT_D3D_CACHE_FOR_DRIVER
            | D3D12_SHADER_CACHE_KIND_FLAG_IMPLICIT_D3D_CONVERSIONS | D3D12_SHADER_CACHE_KIND_FLAG_IMPLICIT_DRIVER_MANAGED
            | D3D12_SHADER_CACHE_KIND_FLAG_APPLICATION_MANAGED;
    const UINT all_controls = D3D12_SHADER_CACHE_CONTROL_FLAG_DISABLE | D3D12_SHADER_CACHE_CONTROL_FLAG_ENABLE
            | D3D12_SHADER_CACHE_CONTROL_FLAG_CLEAR;

    if (!kinds || (kinds & ~all_kinds) || !control || (control & ~all_controls)
            || ((control & D3D12_SHADER_CACHE_CONTROL_FLAG_DISABLE) && (control & D3D12_SHADER_CACHE_CONTROL_FLAG_ENABLE)))
        return E_INVALIDARG;
    if ((control & D3D12_SHADER_CACHE_CONTROL_FLAG_ENABLE) && (kinds & ~shader_cache_disabled_kinds)) return E_INVALIDARG;
    if (!Native12DeveloperModeEnabled()) return DXGI_ERROR_SDK_COMPONENT_MISSING;
    if (control & D3D12_SHADER_CACHE_CONTROL_FLAG_DISABLE) shader_cache_disabled_kinds |= kinds;
    if (control & D3D12_SHADER_CACHE_CONTROL_FLAG_ENABLE) shader_cache_disabled_kinds &= ~kinds;
    if ((kinds & D3D12_SHADER_CACHE_KIND_FLAG_IMPLICIT_DRIVER_MANAGED) && functions.pfnImplicitShaderCacheControl)
        functions.pfnImplicitShaderCacheControl(driver_device, static_cast<D3D12DDI_IMPLICIT_SHADER_CACHE_CONTROL_FLAGS_0080>(control));
    if (kinds & D3D12_SHADER_CACHE_KIND_FLAG_APPLICATION_MANAGED) vkd3d_shader_cache_control(control);
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateCommandQueue1(const D3D12_COMMAND_QUEUE_DESC *desc, REFIID,
        REFIID iid, void **out)
{
    return CreateCommandQueue(desc, iid, out);
}

static bool Native12LayoutState(D3D12_BARRIER_LAYOUT layout, D3D12_RESOURCE_STATES *state)
{
    switch (layout)
    {
        case D3D12_BARRIER_LAYOUT_UNDEFINED: case D3D12_BARRIER_LAYOUT_COMMON:
        case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COMMON: case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COMMON:
        case D3D12_BARRIER_LAYOUT_VIDEO_QUEUE_COMMON:
            *state = D3D12_RESOURCE_STATE_COMMON;
            return true;
        case D3D12_BARRIER_LAYOUT_GENERIC_READ: case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ:
        case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_GENERIC_READ:
        case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_GENERIC_READ_COMPUTE_QUEUE_ACCESSIBLE:
            *state = D3D12_RESOURCE_STATE_GENERIC_READ;
            return true;
        case D3D12_BARRIER_LAYOUT_RENDER_TARGET:
            *state = D3D12_RESOURCE_STATE_RENDER_TARGET;
            return true;
        case D3D12_BARRIER_LAYOUT_UNORDERED_ACCESS: case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_UNORDERED_ACCESS:
        case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_UNORDERED_ACCESS:
            *state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            return true;
        case D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_WRITE:
            *state = D3D12_RESOURCE_STATE_DEPTH_WRITE;
            return true;
        case D3D12_BARRIER_LAYOUT_DEPTH_STENCIL_READ:
            *state = D3D12_RESOURCE_STATE_DEPTH_READ;
            return true;
        case D3D12_BARRIER_LAYOUT_SHADER_RESOURCE: case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_SHADER_RESOURCE:
        case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_SHADER_RESOURCE:
            *state = static_cast<D3D12_RESOURCE_STATES>(static_cast<UINT>(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)
                    | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            return true;
        case D3D12_BARRIER_LAYOUT_COPY_SOURCE: case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_SOURCE:
        case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_SOURCE:
            *state = D3D12_RESOURCE_STATE_COPY_SOURCE;
            return true;
        case D3D12_BARRIER_LAYOUT_COPY_DEST: case D3D12_BARRIER_LAYOUT_DIRECT_QUEUE_COPY_DEST:
        case D3D12_BARRIER_LAYOUT_COMPUTE_QUEUE_COPY_DEST:
            *state = D3D12_RESOURCE_STATE_COPY_DEST;
            return true;
        case D3D12_BARRIER_LAYOUT_RESOLVE_SOURCE:
            *state = D3D12_RESOURCE_STATE_RESOLVE_SOURCE;
            return true;
        case D3D12_BARRIER_LAYOUT_RESOLVE_DEST:
            *state = D3D12_RESOURCE_STATE_RESOLVE_DEST;
            return true;
        case D3D12_BARRIER_LAYOUT_SHADING_RATE_SOURCE:
            *state = D3D12_RESOURCE_STATE_SHADING_RATE_SOURCE;
            return true;
        case D3D12_BARRIER_LAYOUT_VIDEO_DECODE_READ:
            *state = D3D12_RESOURCE_STATE_VIDEO_DECODE_READ;
            return true;
        case D3D12_BARRIER_LAYOUT_VIDEO_DECODE_WRITE:
            *state = D3D12_RESOURCE_STATE_VIDEO_DECODE_WRITE;
            return true;
        case D3D12_BARRIER_LAYOUT_VIDEO_PROCESS_READ:
            *state = D3D12_RESOURCE_STATE_VIDEO_PROCESS_READ;
            return true;
        case D3D12_BARRIER_LAYOUT_VIDEO_PROCESS_WRITE:
            *state = D3D12_RESOURCE_STATE_VIDEO_PROCESS_WRITE;
            return true;
        case D3D12_BARRIER_LAYOUT_VIDEO_ENCODE_READ:
            *state = D3D12_RESOURCE_STATE_VIDEO_ENCODE_READ;
            return true;
        case D3D12_BARRIER_LAYOUT_VIDEO_ENCODE_WRITE:
            *state = D3D12_RESOURCE_STATE_VIDEO_ENCODE_WRITE;
            return true;
        default:
            return false;
    }
}

/* TODO: ValidateResourceStateCore also checks the layout against the resource flags and heap type */
HRESULT Native12Device::ValidateCreationLayout(const D3D12_RESOURCE_DESC *desc, D3D12_BARRIER_LAYOUT layout,
        UINT32 castable_count, const DXGI_FORMAT *castable_formats)
{
    D3D12_RESOURCE_STATES state;

    if (!EnhancedBarriersSupported() && (castable_count || !Native12LayoutState(layout, &state))) return E_INVALIDARG;
    if (castable_count && (!castable_formats || !relaxed_casting.RelaxedFormatCastingSupported)) return E_INVALIDARG;
    if (desc->Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
        return layout == D3D12_BARRIER_LAYOUT_UNDEFINED ? S_OK : E_INVALIDARG;
    if ((desc->Flags & D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS) && layout != D3D12_BARRIER_LAYOUT_COMMON)
        return E_INVALIDARG;
    return S_OK;
}

static D3D12_RESOURCE_STATES Native12LayoutHeapState(D3D12_HEAP_TYPE type)
{
    if (type == D3D12_HEAP_TYPE_UPLOAD) return D3D12_RESOURCE_STATE_GENERIC_READ;
    if (type == D3D12_HEAP_TYPE_READBACK) return D3D12_RESOURCE_STATE_COPY_DEST;
    return D3D12_RESOURCE_STATE_COMMON;
}

/* Without enhanced barriers a creation layout becomes the matching initial state of a texture. */
static const Native12CreationLayout *Native12LegacyCreation(bool enhanced, const D3D12_RESOURCE_DESC *desc,
        const Native12CreationLayout *creation, D3D12_RESOURCE_STATES *state)
{
    if (enhanced) return creation;
    if (desc->Dimension != D3D12_RESOURCE_DIMENSION_BUFFER) Native12LayoutState(creation->layout, state);
    return NULL;
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateCommittedResource3(const D3D12_HEAP_PROPERTIES *properties,
        D3D12_HEAP_FLAGS flags, const D3D12_RESOURCE_DESC1 *desc, D3D12_BARRIER_LAYOUT layout,
        const D3D12_CLEAR_VALUE *clear, ID3D12ProtectedResourceSession *session, UINT32 castable_count,
        DXGI_FORMAT *castable_formats, REFIID iid, void **out)
{
    Native12CreationLayout creation = { layout, castable_count, castable_formats };
    const Native12CreationLayout *used;
    D3D12_RESOURCE_STATES state;
    D3D12_RESOURCE_DESC desc0;

    if (out) *out = NULL;
    if (!desc || !properties || session || !Native12ValidMipRegion(desc, SamplerFeedbackTier())) return E_INVALIDARG;
    Native12ResourceDesc(desc, &desc0);
    if (FAILED(ValidateCreationLayout(&desc0, layout, castable_count, castable_formats))) return E_INVALIDARG;
    state = Native12LayoutHeapState(properties->Type);
    used = Native12LegacyCreation(EnhancedBarriersSupported(), &desc0, &creation, &state);
    return CreateCommittedResourceRegion(properties, flags, &desc0, state, clear, &desc->SamplerFeedbackMipRegion, iid,
            out, used);
}

HRESULT STDMETHODCALLTYPE Native12Device::CreatePlacedResource2(ID3D12Heap *heap, UINT64 offset,
        const D3D12_RESOURCE_DESC1 *desc, D3D12_BARRIER_LAYOUT layout, const D3D12_CLEAR_VALUE *clear,
        UINT32 castable_count, DXGI_FORMAT *castable_formats, REFIID iid, void **out)
{
    Native12CreationLayout creation = { layout, castable_count, castable_formats };
    const Native12CreationLayout *used;
    D3D12_RESOURCE_STATES state;
    D3D12_RESOURCE_DESC desc0;

    if (out) *out = NULL;
    if (!desc || !heap || !Native12ValidMipRegion(desc, SamplerFeedbackTier())) return E_INVALIDARG;
    Native12ResourceDesc(desc, &desc0);
    if (FAILED(ValidateCreationLayout(&desc0, layout, castable_count, castable_formats))) return E_INVALIDARG;
    state = Native12LayoutHeapState(static_cast<Native12Heap *>(heap)->desc.Properties.Type);
    used = Native12LegacyCreation(EnhancedBarriersSupported(), &desc0, &creation, &state);
    return CreatePlacedResourceRegion(heap, offset, &desc0, state, clear, &desc->SamplerFeedbackMipRegion, iid, out,
            used);
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateReservedResource2(const D3D12_RESOURCE_DESC *desc,
        D3D12_BARRIER_LAYOUT layout, const D3D12_CLEAR_VALUE *clear, ID3D12ProtectedResourceSession *session,
        UINT32 castable_count, DXGI_FORMAT *castable_formats, REFIID iid, void **out)
{
    Native12CreationLayout creation = { layout, castable_count, castable_formats };
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
    const Native12CreationLayout *used;

    if (out) *out = NULL;
    if (!desc || session || FAILED(ValidateCreationLayout(desc, layout, castable_count, castable_formats)))
        return E_INVALIDARG;
    used = Native12LegacyCreation(EnhancedBarriersSupported(), desc, &creation, &state);
    return CreateReservedResourceRegion(desc, state, clear, iid, out, used);
}

D3D12_RESOURCE_ALLOCATION_INFO *STDMETHODCALLTYPE Native12Device::GetResourceAllocationInfo3(
        D3D12_RESOURCE_ALLOCATION_INFO *result, UINT visible_mask, UINT count, const D3D12_RESOURCE_DESC1 *descs,
        const UINT32 *, const DXGI_FORMAT *const *, D3D12_RESOURCE_ALLOCATION_INFO1 *infos)
{
    return GetResourceAllocationInfo2(result, visible_mask, count, descs, infos);
}

HRESULT STDMETHODCALLTYPE Native12Device::OpenExistingHeapFromAddress1(const void *address, SIZE_T, REFIID iid,
        void **out)
{
    return OpenExistingHeapFromAddress(address, iid, out);
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateRootSignatureFromSubobjectInLibrary(UINT, const void *, SIZE_T,
        LPCWSTR, REFIID, void **out)
{
    if (out) *out = NULL;
    return E_INVALIDARG;
}

D3D12_DEVICE_CONFIGURATION_DESC *STDMETHODCALLTYPE Native12Device::GetDesc(D3D12_DEVICE_CONFIGURATION_DESC *desc)
{
    desc->Flags = static_cast<D3D12_DEVICE_FLAGS>(configuration_flags);
    desc->GpuBasedValidationFlags = D3D12_GPU_BASED_VALIDATION_FLAGS_NONE;
    desc->SDKVersion = 612;
    desc->NumEnabledExperimentalFeatures = 0;
    return desc;
}

HRESULT STDMETHODCALLTYPE Native12Device::GetEnabledExperimentalFeatures(GUID *, UINT)
{
    return S_OK;
}

HRESULT STDMETHODCALLTYPE Native12Device::SerializeVersionedRootSignature(const D3D12_VERSIONED_ROOT_SIGNATURE_DESC *desc,
        ID3DBlob **blob, ID3DBlob **error)
{
    return D3D12SerializeVersionedRootSignature(desc, blob, error);
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateVersionedRootSignatureDeserializer(const void *data, SIZE_T size,
        REFIID iid, void **out)
{
    return D3D12CreateVersionedRootSignatureDeserializer(data, size, iid, out);
}

HRESULT STDMETHODCALLTYPE Native12Device::CreateVersionedRootSignatureDeserializerFromSubobjectInLibrary(const void *,
        SIZE_T, LPCWSTR, REFIID, void **out)
{
    if (out) *out = NULL;
    return E_INVALIDARG;
}
