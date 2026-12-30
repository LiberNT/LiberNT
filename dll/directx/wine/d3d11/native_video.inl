/*
 * PROJECT:     LiberNT Direct3D 11 runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Direct3D 11 video decoding and processing through the 11.1 video DDI
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

static_assert(sizeof(D3D11_VIDEO_DECODER_DESC) == sizeof(D3D11_1DDI_VIDEO_DECODER_DESC)
        && offsetof(D3D11_VIDEO_DECODER_DESC, OutputFormat) == offsetof(D3D11_1DDI_VIDEO_DECODER_DESC, OutputFormat),
        "Video decoder desc ABI");
static_assert(sizeof(D3D11_VIDEO_DECODER_CONFIG) == sizeof(D3D11_1DDI_VIDEO_DECODER_CONFIG)
        && offsetof(D3D11_VIDEO_DECODER_CONFIG, ConfigDecoderSpecific)
        == offsetof(D3D11_1DDI_VIDEO_DECODER_CONFIG, ConfigDecoderSpecific),
        "Video decoder config ABI");
static_assert(sizeof(D3D11_ENCRYPTED_BLOCK_INFO) == sizeof(D3D11_1DDI_ENCRYPTED_BLOCK_INFO), "Encrypted block ABI");

#define NATIVE_DECODER_BUFFER_SLOTS (D3D11_1DDI_VIDEO_DECODER_BUFFER_HUFFMAN_TABLE + 1)

class NativeVideoDecoder final : public NativeChild<ID3D11VideoDecoder, &IID_ID3D11VideoDecoder>
{
public:
    D3D11_VIDEO_DECODER_DESC desc = {};
    D3D11_VIDEO_DECODER_CONFIG config = {};
    D3D11_1DDI_HDECODE handle = {};
    bool created = false;
    NativeBuffer *buffers[NATIVE_DECODER_BUFFER_SLOTS] = {};
    UINT sizes[NATIVE_DECODER_BUFFER_SLOTS] = {};
    bool mapped[NATIVE_DECODER_BUFFER_SLOTS] = {};
    bool staging[NATIVE_DECODER_BUFFER_SLOTS] = {};
    void Unmap(UINT slot)
    {
        if (staging[slot]) device->functions.pfnStagingResourceUnmap(device->driver_device, buffers[slot]->handle, 0);
        else device->functions.pfnDynamicResourceUnmap(device->driver_device, buffers[slot]->handle, 0);
        mapped[slot] = false;
    }
    explicit NativeVideoDecoder(NativeDevice *d) : NativeChild(d) {}
    ~NativeVideoDecoder()
    {
        NativeLock guard(device);
        for (UINT i = 0; i < NATIVE_DECODER_BUFFER_SLOTS; ++i)
        {
            if (!buffers[i]) continue;
            if (mapped[i]) Unmap(i);
            buffers[i]->Release();
        }
        if (created) device->video_functions.pfnDestroyVideoDecoder(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
    }
    HRESULT STDMETHODCALLTYPE GetCreationParameters(D3D11_VIDEO_DECODER_DESC *out_desc,
            D3D11_VIDEO_DECODER_CONFIG *out_config) override
    {
        if (!out_desc || !out_config) return E_INVALIDARG;
        *out_desc = desc;
        *out_config = config;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetDriverHandle(HANDLE *out) override
    {
        if (!out) return E_INVALIDARG;
        *out = NULL;
        if (!device->video_functions.pfnVideoDecoderGetHandle) return E_NOTIMPL;
        NativeLock guard(device);
        return device->video_functions.pfnVideoDecoderGetHandle(device->driver_device, handle, out);
    }
};

class NativeVideoDecoderOutputView final
    : public NativeChild<ID3D11VideoDecoderOutputView, &IID_ID3D11VideoDecoderOutputView>
{
public:
    ID3D11Resource *texture = NULL;
    D3D11_VIDEO_DECODER_OUTPUT_VIEW_DESC desc = {};
    D3D11_1DDI_HVIDEODECODEROUTPUTVIEW handle = {};
    bool created = false;
    explicit NativeVideoDecoderOutputView(NativeDevice *d) : NativeChild(d) {}
    ~NativeVideoDecoderOutputView()
    {
        NativeLock guard(device);
        if (created) device->video_functions.pfnDestroyVideoDecoderOutputView(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        if (texture) NativeDropResource(texture);
    }
    bool Extends(REFIID iid) override { return IsEqualGUID(iid, IID_ID3D11View); }
    void STDMETHODCALLTYPE GetResource(ID3D11Resource **out) override { if (out) { *out = texture; texture->AddRef(); } }
    void STDMETHODCALLTYPE GetDesc(D3D11_VIDEO_DECODER_OUTPUT_VIEW_DESC *out) override { if (out) *out = desc; }
};

template<class Interface> static bool NativeVideoOwned(Interface *object, NativeDevice *device)
{
    if (!object) return false;
    ID3D11Device *owner = NULL;
    object->GetDevice(&owner);
    bool same = owner == static_cast<ID3D11Device *>(device);
    if (owner) owner->Release();
    return same;
}

C_ASSERT(sizeof(D3D11_FEATURE_DATA_VIDEO_DECODER_HISTOGRAM) == 0x28);

static NativeVideoDecoder *NativeVideoDecoderOf(ID3D11VideoDecoder *decoder, NativeDevice *device)
{
    return NativeVideoOwned(decoder, device) ? static_cast<NativeVideoDecoder *>(decoder) : NULL;
}

static NativeVideoDecoderOutputView *NativeVideoOutputViewOf(ID3D11VideoDecoderOutputView *view, NativeDevice *device)
{
    return NativeVideoOwned(view, device) ? static_cast<NativeVideoDecoderOutputView *>(view) : NULL;
}

static bool NativeDecoderBufferSlot(D3D11_VIDEO_DECODER_BUFFER_TYPE type, UINT *slot)
{
    if (static_cast<UINT>(type) > D3D11_VIDEO_DECODER_BUFFER_HUFFMAN_TABLE) return false;
    *slot = static_cast<UINT>(type) + 1;
    return true;
}

void NativeDevice::RetrieveVideoFunctions()
{
    if (!retrieve_subobject) return;
    HRESULT hr = E_NOINTERFACE;
    if (!ddi11_1)
    {
        D3DWDDM2_1DDI_VIDEO_INPUT input = {};
        D3DWDDM2_1DDI_VIDEO_OUTPUT output = {};
        input.pWDDM2_1VideoDeviceFuncs = &video_functions;
        BeginCall();
        hr = retrieve_subobject(driver_device, D3DWDDM2_1DDI_VIDEO_FUNCTIONS, sizeof(input), &input,
                sizeof(output), &output);
        if (SUCCEEDED(hr)) hr = operation_error;
        video2_1 = video2_0 = SUCCEEDED(hr);
    }
    if (!ddi11_1 && !video2_1)
    {
        D3DWDDM2_0DDI_VIDEO_INPUT input = {};
        D3DWDDM2_0DDI_VIDEO_OUTPUT output = {};
        video_functions = {};
        input.pWDDM2_0VideoDeviceFuncs = reinterpret_cast<D3DWDDM2_0DDI_VIDEODEVICEFUNCS *>(&video_functions);
        BeginCall();
        hr = retrieve_subobject(driver_device, D3DWDDM2_0DDI_VIDEO_FUNCTIONS, sizeof(input), &input,
                sizeof(output), &output);
        if (SUCCEEDED(hr)) hr = operation_error;
        video2_0 = SUCCEEDED(hr);
    }
    if (!video2_0)
    {
        D3D11_1DDI_VIDEO_INPUT input = {};
        D3D11_1DDI_VIDEO_OUTPUT output = {};
        video_functions = {};
        input.p11VideoDeviceFuncs = reinterpret_cast<D3D11_1DDI_VIDEODEVICEFUNCS *>(&video_functions);
        BeginCall();
        hr = retrieve_subobject(driver_device, D3D11_1DDI_VIDEO_FUNCTIONS, sizeof(input), &input,
                sizeof(output), &output);
        if (SUCCEEDED(hr)) hr = operation_error;
    }
    if (FAILED(hr))
    {
        TRACE("Native UMD has no video device, hr %#lx.\n", hr);
        video_functions = {};
        return;
    }
    const D3DWDDM2_1DDI_VIDEODEVICEFUNCS &f = video_functions;
    video_decoding = f.pfnGetVideoDecoderProfileCount && f.pfnGetVideoDecoderProfile && f.pfnCheckVideoDecoderFormat
            && f.pfnGetVideoDecoderConfigCount && f.pfnGetVideoDecoderConfig && f.pfnGetVideoDecoderBufferTypeCount
            && f.pfnGetVideoDecoderBufferInfo && f.pfnCalcPrivateVideoDecoderSize && f.pfnCreateVideoDecoder
            && f.pfnDestroyVideoDecoder && f.pfnVideoDecoderBeginFrame && f.pfnVideoDecoderEndFrame
            && f.pfnVideoDecoderSubmitBuffers && f.pfnCalcPrivateVideoDecoderOutputViewSize
            && f.pfnCreateVideoDecoderOutputView && f.pfnDestroyVideoDecoderOutputView
            && functions.pfnDynamicResourceMapDiscard && functions.pfnDynamicResourceUnmap
            && functions.pfnStagingResourceMap && functions.pfnStagingResourceUnmap;
    video_processing = f.pfnCalcPrivateVideoProcessorEnumSize && f.pfnCreateVideoProcessorEnum
            && f.pfnDestroyVideoProcessorEnum && f.pfnCheckVideoProcessorFormat && f.pfnGetVideoProcessorCaps
            && f.pfnGetVideoProcessorRateConversionCaps && f.pfnGetVideoProcessorCustomRate
            && f.pfnGetVideoProcessorFilterRange && f.pfnCalcPrivateVideoProcessorSize && f.pfnCreateVideoProcessor
            && f.pfnDestroyVideoProcessor && f.pfnVideoProcessorSetOutputTargetRect
            && f.pfnVideoProcessorSetOutputBackgroundColor && f.pfnVideoProcessorSetOutputColorSpace
            && f.pfnVideoProcessorSetOutputAlphaFillMode && f.pfnVideoProcessorSetOutputConstriction
            && f.pfnVideoProcessorSetOutputStereoMode && f.pfnVideoProcessorSetStreamFrameFormat
            && f.pfnVideoProcessorSetStreamColorSpace && f.pfnVideoProcessorSetStreamOutputRate
            && f.pfnVideoProcessorSetStreamSourceRect && f.pfnVideoProcessorSetStreamDestRect
            && f.pfnVideoProcessorSetStreamAlpha && f.pfnVideoProcessorSetStreamPalette
            && f.pfnVideoProcessorSetStreamPixelAspectRatio && f.pfnVideoProcessorSetStreamLumaKey
            && f.pfnVideoProcessorSetStreamStereoFormat && f.pfnVideoProcessorSetStreamAutoProcessingMode
            && f.pfnVideoProcessorSetStreamFilter && f.pfnVideoProcessorBlt
            && f.pfnCalcPrivateVideoProcessorInputViewSize && f.pfnCreateVideoProcessorInputView
            && f.pfnDestroyVideoProcessorInputView && f.pfnCalcPrivateVideoProcessorOutputViewSize
            && f.pfnCreateVideoProcessorOutputView && f.pfnDestroyVideoProcessorOutputView;
    video = video_decoding || video_processing;
    TRACE("Native UMD video device: decoding %d, processing %d, 2.0 table %d, 2.1 table %d.\n", video_decoding,
            video_processing, video2_0, video2_1);
}

UINT STDMETHODCALLTYPE NativeDevice::GetVideoDecoderProfileCount()
{
    if (!video_decoding) return 0;
    NativeLock guard(this);
    UINT count = 0;
    BeginCall();
    video_functions.pfnGetVideoDecoderProfileCount(driver_device, &count);
    return SUCCEEDED(operation_error) ? count : 0;
}

HRESULT STDMETHODCALLTYPE NativeDevice::GetVideoDecoderProfile(UINT index, GUID *profile)
{
    if (!profile || !video_decoding) return E_INVALIDARG;
    NativeLock guard(this);
    const UINT count = GetVideoDecoderProfileCount();
    if (index > count) return E_INVALIDARG;
    /* The index one past the last profile is accepted, but names none. */
    *profile = GUID_NULL;
    if (index == count) return S_OK;
    BeginCall();
    video_functions.pfnGetVideoDecoderProfile(driver_device, index, profile);
    return operation_error;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CheckVideoDecoderFormat(const GUID *profile, DXGI_FORMAT format, BOOL *supported)
{
    if (!profile || !supported) return E_INVALIDARG;
    *supported = FALSE;
    if (!video_decoding) return E_INVALIDARG;
    NativeLock guard(this);
    BeginCall();
    video_functions.pfnCheckVideoDecoderFormat(driver_device, profile, format, supported);
    return operation_error;
}

HRESULT STDMETHODCALLTYPE NativeDevice::GetVideoDecoderConfigCount(const D3D11_VIDEO_DECODER_DESC *desc, UINT *count)
{
    if (!desc || !count) return E_INVALIDARG;
    *count = 0;
    if (!video_decoding) return E_INVALIDARG;
    D3D11_1DDI_VIDEO_DECODER_DESC ddi;
    memcpy(&ddi, desc, sizeof(ddi));
    NativeLock guard(this);
    BeginCall();
    video_functions.pfnGetVideoDecoderConfigCount(driver_device, &ddi, count);
    return operation_error;
}

HRESULT STDMETHODCALLTYPE NativeDevice::GetVideoDecoderConfig(const D3D11_VIDEO_DECODER_DESC *desc, UINT index,
        D3D11_VIDEO_DECODER_CONFIG *config)
{
    if (!desc || !config) return E_INVALIDARG;
    UINT count = 0;
    HRESULT hr = GetVideoDecoderConfigCount(desc, &count);
    if (FAILED(hr)) return hr;
    if (index >= count) return E_INVALIDARG;
    D3D11_1DDI_VIDEO_DECODER_DESC ddi;
    memcpy(&ddi, desc, sizeof(ddi));
    D3D11_1DDI_VIDEO_DECODER_CONFIG result = {};
    NativeLock guard(this);
    BeginCall();
    video_functions.pfnGetVideoDecoderConfig(driver_device, &ddi, index, &result);
    if (FAILED(operation_error)) return operation_error;
    memcpy(config, &result, sizeof(*config));
    return S_OK;
}

static HRESULT NativeCreateDecoderBuffers(NativeDevice *device, NativeVideoDecoder *decoder,
        const D3D11_1DDI_VIDEO_DECODER_DESC &desc)
{
    UINT count = 0;
    device->BeginCall();
    device->video_functions.pfnGetVideoDecoderBufferTypeCount(device->driver_device, &desc, &count);
    if (FAILED(device->operation_error)) return device->operation_error;
    for (UINT i = 0; i < count; ++i)
    {
        D3D11_1DDI_VIDEO_DECODER_BUFFER_INFO info = {};
        device->BeginCall();
        device->video_functions.pfnGetVideoDecoderBufferInfo(device->driver_device, &desc, i, &info);
        if (FAILED(device->operation_error)) return device->operation_error;
        UINT slot = static_cast<UINT>(info.Type);
        if (!slot || slot >= NATIVE_DECODER_BUFFER_SLOTS || !info.Size || decoder->buffers[slot]) return E_FAIL;
        if (info.Usage != D3D10_DDI_USAGE_DYNAMIC && info.Usage != D3D10_DDI_USAGE_STAGING) return E_FAIL;
        D3D11_BUFFER_DESC buffer_desc = {};
        buffer_desc.ByteWidth = info.Size;
        buffer_desc.Usage = info.Usage == D3D10_DDI_USAGE_STAGING ? D3D11_USAGE_STAGING : D3D11_USAGE_DYNAMIC;
        buffer_desc.BindFlags = D3D11_BIND_DECODER;
        buffer_desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ID3D11Buffer *buffer = NULL;
        HRESULT hr = device->CreateBufferObject(buffer_desc, NULL, &buffer, info.Type);
        if (FAILED(hr)) return hr;
        decoder->buffers[slot] = static_cast<NativeBuffer *>(buffer);
        decoder->staging[slot] = info.Usage == D3D10_DDI_USAGE_STAGING;
        decoder->sizes[slot] = info.Size;
    }
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateVideoDecoder(const D3D11_VIDEO_DECODER_DESC *desc,
        const D3D11_VIDEO_DECODER_CONFIG *config, ID3D11VideoDecoder **out)
{
    if (out) *out = NULL;
    if (!desc || !config || !out || !video_decoding) return E_INVALIDARG;
    D3D11_1DDIARG_CREATEVIDEODECODER args = {};
    memcpy(&args.Desc, desc, sizeof(args.Desc));
    memcpy(&args.Config, config, sizeof(args.Config));
    NativeLock guard(this);
    NativeVideoDecoder *decoder = new NativeVideoDecoder(this);
    if (!decoder) return E_OUTOFMEMORY;
    decoder->desc = *desc;
    decoder->config = *config;
    SIZE_T size = video_functions.pfnCalcPrivateVideoDecoderSize(driver_device, &args);
    decoder->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!decoder->handle.pDrvPrivate) { decoder->Release(); return E_OUTOFMEMORY; }
    D3D11_1DDI_HRTDECODE runtime_decoder = {decoder};
    HRESULT hr = video_functions.pfnCreateVideoDecoder(driver_device, &args, decoder->handle, runtime_decoder);
    if (FAILED(hr)) { decoder->Release(); return NativeDriverErrorToApi(hr); }
    decoder->created = true;
    hr = NativeCreateDecoderBuffers(this, decoder, args.Desc);
    if (FAILED(hr)) { decoder->Release(); return hr; }
    *out = decoder;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateVideoDecoderOutputView(ID3D11Resource *resource,
        const D3D11_VIDEO_DECODER_OUTPUT_VIEW_DESC *desc, ID3D11VideoDecoderOutputView **out)
{
    if (out) *out = NULL;
    if (!desc || !out || desc->ViewDimension != D3D11_VDOV_DIMENSION_TEXTURE2D || !video_decoding) return E_INVALIDARG;
    NativeTextureInfo info;
    NativeTextureInfo *texture = GetNativeTexture(resource, this, &info);
    if (!texture || texture->dimension != D3D10DDIRESOURCE_TEXTURE2D
            || !(texture->desc.BindFlags & D3D11_BIND_DECODER) || desc->Texture2D.ArraySlice >= texture->desc.ArraySize)
        return E_INVALIDARG;
    D3D11_1DDIARG_CREATEVIDEODECODEROUTPUTVIEW args = {};
    args.hDrvResource = texture->handle;
    args.DecodeProfile = desc->DecodeProfile;
    args.MipSlice = 0;
    args.FirstArraySlice = desc->Texture2D.ArraySlice;
    args.ArraySize = 1;
    NativeLock guard(this);
    NativeVideoDecoderOutputView *view = new NativeVideoDecoderOutputView(this);
    if (!view) return E_OUTOFMEMORY;
    view->texture = resource;
    NativeRetainResource(resource);
    view->desc = *desc;
    SIZE_T size = video_functions.pfnCalcPrivateVideoDecoderOutputViewSize(driver_device, &args);
    view->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!view->handle.pDrvPrivate) { view->Release(); return E_OUTOFMEMORY; }
    D3D11_1DDI_HRTVIDEODECODEROUTPUTVIEW runtime_view = {view};
    HRESULT hr = video_functions.pfnCreateVideoDecoderOutputView(driver_device, &args, view->handle, runtime_view);
    if (FAILED(hr)) { view->Release(); return NativeDriverErrorToApi(hr); }
    view->created = true;
    *out = view;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeContext::GetDecoderBuffer(ID3D11VideoDecoder *decoder,
        D3D11_VIDEO_DECODER_BUFFER_TYPE type, UINT *size, void **data)
{
    NativeVideoDecoder *native = NativeVideoDecoderOf(decoder, device);
    UINT slot;
    if (!native || !size || !data || !NativeDecoderBufferSlot(type, &slot)) return E_INVALIDARG;
    NativeLock guard(device);
    NativeBuffer *buffer = native->buffers[slot];
    if (!buffer) return E_INVALIDARG;
    if (native->mapped[slot]) return DXGI_ERROR_INVALID_CALL;
    D3D10DDI_MAPPED_SUBRESOURCE result = {};
    device->BeginCall();
    if (native->staging[slot])
        device->functions.pfnStagingResourceMap(device->driver_device, buffer->handle, 0, D3D10_DDI_MAP_WRITE, 0, &result);
    else
        device->functions.pfnDynamicResourceMapDiscard(device->driver_device, buffer->handle, 0,
                D3D10_DDI_MAP_WRITE_DISCARD, 0, &result);
    if (FAILED(device->operation_error)) return device->operation_error;
    if (!result.pData) return E_FAIL;
    native->mapped[slot] = true;
    *data = result.pData;
    *size = native->sizes[slot];
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeContext::ReleaseDecoderBuffer(ID3D11VideoDecoder *decoder,
        D3D11_VIDEO_DECODER_BUFFER_TYPE type)
{
    NativeVideoDecoder *native = NativeVideoDecoderOf(decoder, device);
    UINT slot;
    if (!native || !NativeDecoderBufferSlot(type, &slot)) return E_INVALIDARG;
    NativeLock guard(device);
    if (!native->buffers[slot]) return E_INVALIDARG;
    if (!native->mapped[slot]) return DXGI_ERROR_INVALID_CALL;
    device->BeginCall();
    native->Unmap(slot);
    return device->operation_error;
}

HRESULT STDMETHODCALLTYPE NativeContext::DecoderBeginFrame(ID3D11VideoDecoder *decoder,
        ID3D11VideoDecoderOutputView *view, UINT key_size, const void *key)
{
    NativeVideoDecoder *native = NativeVideoDecoderOf(decoder, device);
    NativeVideoDecoderOutputView *output = NativeVideoOutputViewOf(view, device);
    if (!native || !output || (key_size && !key)) return E_INVALIDARG;
    D3D11_1DDIARG_VIDEODECODERBEGINFRAME args = {};
    args.hOutputView = output->handle;
    args.pContentKey = key;
    args.ContentKeySize = key_size;
    NativeLock guard(device);
    return NativeDriverErrorToApi(device->video_functions.pfnVideoDecoderBeginFrame(device->driver_device,
            native->handle, &args));
}

HRESULT STDMETHODCALLTYPE NativeContext::DecoderEndFrame(ID3D11VideoDecoder *decoder)
{
    NativeVideoDecoder *native = NativeVideoDecoderOf(decoder, device);
    if (!native) return E_INVALIDARG;
    NativeLock guard(device);
    device->BeginCall();
    device->video_functions.pfnVideoDecoderEndFrame(device->driver_device, native->handle);
    return device->operation_error;
}

HRESULT STDMETHODCALLTYPE NativeContext::SubmitDecoderBuffers(ID3D11VideoDecoder *decoder, UINT count,
        const D3D11_VIDEO_DECODER_BUFFER_DESC *descs)
{
    NativeVideoDecoder *native = NativeVideoDecoderOf(decoder, device);
    SIZE_T bytes = static_cast<SIZE_T>(count) * sizeof(D3D11_1DDI_VIDEO_DECODER_BUFFER_DESC);
    if (!native || !count || !descs || bytes / sizeof(D3D11_1DDI_VIDEO_DECODER_BUFFER_DESC) != count) return E_INVALIDARG;
    D3D11_1DDI_VIDEO_DECODER_BUFFER_DESC *ddi = static_cast<D3D11_1DDI_VIDEO_DECODER_BUFFER_DESC *>(
            HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes));
    if (!ddi) return E_OUTOFMEMORY;
    NativeLock guard(device);
    HRESULT hr = S_OK;
    for (UINT i = 0; i < count && SUCCEEDED(hr); ++i)
    {
        UINT slot;
        const D3D11_VIDEO_DECODER_BUFFER_DESC &in = descs[i];
        if (!NativeDecoderBufferSlot(in.BufferType, &slot) || !native->buffers[slot] || native->mapped[slot]
                || in.DataOffset > native->sizes[slot] || in.DataSize > native->sizes[slot] - in.DataOffset)
        {
            hr = E_INVALIDARG;
            break;
        }
        ddi[i].hResource = native->buffers[slot]->handle;
        ddi[i].BufferType = static_cast<D3D11_1DDI_VIDEO_DECODER_BUFFER_TYPE>(slot);
        ddi[i].BufferIndex = in.BufferIndex;
        ddi[i].DataOffset = in.DataOffset;
        ddi[i].DataSize = in.DataSize;
        ddi[i].FirstMBaddress = in.FirstMBaddress;
        ddi[i].NumMBsInBuffer = in.NumMBsInBuffer;
        ddi[i].Width = in.Width;
        ddi[i].Height = in.Height;
        ddi[i].Stride = in.Stride;
        ddi[i].ReservedBits = in.ReservedBits;
        ddi[i].pIV = in.pIV;
        ddi[i].IVSize = in.IVSize;
        ddi[i].PartialEncryption = in.PartialEncryption;
        memcpy(&ddi[i].EncryptedBlockInfo, &in.EncryptedBlockInfo, sizeof(ddi[i].EncryptedBlockInfo));
    }
    if (SUCCEEDED(hr))
        hr = NativeDriverErrorToApi(device->video_functions.pfnVideoDecoderSubmitBuffers(device->driver_device,
                native->handle, count, ddi));
    HeapFree(GetProcessHeap(), 0, ddi);
    return hr;
}

HRESULT STDMETHODCALLTYPE NativeContext::DecoderExtension(ID3D11VideoDecoder *decoder,
        const D3D11_VIDEO_DECODER_EXTENSION *extension)
{
    NativeVideoDecoder *native = NativeVideoDecoderOf(decoder, device);
    if (!native || !extension || (extension->ResourceCount && !extension->ppResourceList)) return E_INVALIDARG;
    SIZE_T bytes = static_cast<SIZE_T>(extension->ResourceCount) * sizeof(D3D10DDI_HRESOURCE);
    if (bytes / sizeof(D3D10DDI_HRESOURCE) != extension->ResourceCount) return E_INVALIDARG;
    if (!device->video_functions.pfnVideoDecoderExtension) return E_NOTIMPL;
    D3D10DDI_HRESOURCE *resources = NULL;
    if (extension->ResourceCount)
    {
        resources = static_cast<D3D10DDI_HRESOURCE *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes));
        if (!resources) return E_OUTOFMEMORY;
    }
    for (UINT i = 0; i < extension->ResourceCount; ++i)
    {
        ID3D11Resource *resource = extension->ppResourceList[i];
        NativeTextureInfo info;
        if (NativeBuffer *buffer = GetNativeBuffer(resource, device)) resources[i] = buffer->handle;
        else if (NativeTextureInfo *texture = GetNativeTexture(resource, device, &info)) resources[i] = texture->handle;
        else
        {
            HeapFree(GetProcessHeap(), 0, resources);
            return E_INVALIDARG;
        }
    }
    D3D11_1DDIARG_VIDEODECODEREXTENSION args = {};
    args.Function = extension->Function;
    args.pPrivateInputData = extension->pPrivateInputData;
    args.PrivateInputDataSize = extension->PrivateInputDataSize;
    args.pPrivateOutputData = extension->pPrivateOutputData;
    args.PrivateOutputDataSize = extension->PrivateOutputDataSize;
    args.ResourceCount = extension->ResourceCount;
    args.pResourceList = resources;
    NativeLock guard(device);
    HRESULT hr = NativeDriverErrorToApi(device->video_functions.pfnVideoDecoderExtension(device->driver_device,
            native->handle, &args));
    HeapFree(GetProcessHeap(), 0, resources);
    return hr;
}

static_assert(sizeof(D3D11_VIDEO_PROCESSOR_CONTENT_DESC) == sizeof(D3D11_1DDI_VIDEO_PROCESSOR_CONTENT_DESC)
        && offsetof(D3D11_VIDEO_PROCESSOR_CONTENT_DESC, Usage) == offsetof(D3D11_1DDI_VIDEO_PROCESSOR_CONTENT_DESC, Usage),
        "Video processor content desc ABI");
static_assert(sizeof(D3D11_VIDEO_PROCESSOR_CAPS) == sizeof(D3D11_1DDI_VIDEO_PROCESSOR_CAPS), "Video processor caps ABI");
static_assert(sizeof(D3D11_VIDEO_PROCESSOR_RATE_CONVERSION_CAPS) == sizeof(D3D11_1DDI_VIDEO_PROCESSOR_RATE_CONVERSION_CAPS),
        "Video processor rate conversion caps ABI");
static_assert(sizeof(D3D11_VIDEO_PROCESSOR_CUSTOM_RATE) == sizeof(D3D11_1DDI_VIDEO_PROCESSOR_CUSTOM_RATE),
        "Video processor custom rate ABI");
static_assert(sizeof(D3D11_VIDEO_PROCESSOR_FILTER_RANGE) == sizeof(D3D11_1DDI_VIDEO_PROCESSOR_FILTER_RANGE),
        "Video processor filter range ABI");
static_assert(sizeof(D3D11_VIDEO_COLOR) == sizeof(D3D11_1DDI_VIDEO_COLOR), "Video color ABI");
static_assert(sizeof(D3D11_VIDEO_PROCESSOR_COLOR_SPACE) == sizeof(D3D11_1DDI_VIDEO_PROCESSOR_COLOR_SPACE),
        "Video processor color space ABI");

/* What the older structure says about a color space; it cannot name most of them, which read as all 0. */
static D3D11_VIDEO_PROCESSOR_COLOR_SPACE NativeOldColorSpace(DXGI_COLOR_SPACE_TYPE space)
{
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE old = {};

    switch (space)
    {
        case DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709:
        case DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P601:
            old.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
            break;
        case DXGI_COLOR_SPACE_RGB_STUDIO_G22_NONE_P709:
            old.RGB_Range = 1;
            old.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
            break;
        case DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601:
            old.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
            break;
        case DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709:
            old.YCbCr_Matrix = 1;
            old.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_16_235;
            break;
        case DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P709:
            old.YCbCr_Matrix = 1;
            old.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
            break;
        default:
            break;
    }
    return old;
}

#define NATIVE_HDR_METADATA_BYTES 128

struct NativeHdrMetadata
{
    DXGI_HDR_METADATA_TYPE type;
    UINT size;
    BYTE data[NATIVE_HDR_METADATA_BYTES];
};

#define NATIVE_VIDEO_FILTERS (D3D11_VIDEO_PROCESSOR_FILTER_STEREO_ADJUSTMENT + 1)
#define NATIVE_VIDEO_PALETTE_ENTRIES 16

struct NativeVideoStreamState
{
    D3D11_VIDEO_FRAME_FORMAT frame_format;
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE color_space;
    D3D11_VIDEO_PROCESSOR_OUTPUT_RATE output_rate;
    BOOL repeat_frame;
    DXGI_RATIONAL custom_rate;
    BOOL source_enable;
    RECT source;
    BOOL dest_enable;
    RECT dest;
    BOOL alpha_enable;
    float alpha;
    UINT palette_count;
    UINT palette[NATIVE_VIDEO_PALETTE_ENTRIES];
    BOOL aspect_enable;
    DXGI_RATIONAL source_aspect;
    DXGI_RATIONAL dest_aspect;
    BOOL luma_enable;
    float luma_lower;
    float luma_upper;
    BOOL stereo_enable;
    D3D11_VIDEO_PROCESSOR_STEREO_FORMAT stereo_format;
    BOOL left_view_frame0;
    BOOL base_view_frame0;
    D3D11_VIDEO_PROCESSOR_STEREO_FLIP_MODE flip_mode;
    int mono_offset;
    BOOL auto_processing;
    BOOL filter_enable[NATIVE_VIDEO_FILTERS];
    int filter_level[NATIVE_VIDEO_FILTERS];
    BOOL rotation_enable;
    D3D11_VIDEO_PROCESSOR_ROTATION rotation;
    DXGI_COLOR_SPACE_TYPE color_space1;
    NativeHdrMetadata hdr;
    BOOL mirror_enable;
    BOOL flip_horizontal;
    BOOL flip_vertical;
};

class NativeVideoProcessorEnumerator final
    : public NativeChild<ID3D11VideoProcessorEnumerator1, &IID_ID3D11VideoProcessorEnumerator>
{
public:
    bool Extends(REFIID iid) override
    {
        return device->video2_0 && device->video_functions.pfnCheckVideoProcessorFormatConversion
                && IsEqualGUID(iid, IID_ID3D11VideoProcessorEnumerator1);
    }
    HRESULT STDMETHODCALLTYPE CheckVideoProcessorFormatConversion(DXGI_FORMAT input_format,
            DXGI_COLOR_SPACE_TYPE input_space, DXGI_FORMAT output_format, DXGI_COLOR_SPACE_TYPE output_space,
            BOOL *supported) override
    {
        if (!supported) return E_INVALIDARG;
        *supported = FALSE;
        if (!device->video_functions.pfnCheckVideoProcessorFormatConversion) return E_NOTIMPL;
        D3DWDDM2_0DDI_CHECK_VIDEO_PROCESSOR_FORMAT_CONVERSION conversion = {};
        conversion.InputFormat = input_format;
        conversion.InputColorSpace = static_cast<D3DDDI_COLOR_SPACE_TYPE>(input_space);
        conversion.OutputFormat = output_format;
        conversion.OutputColorSpace = static_cast<D3DDDI_COLOR_SPACE_TYPE>(output_space);
        NativeLock guard(device);
        device->BeginCall();
        device->video_functions.pfnCheckVideoProcessorFormatConversion(device->driver_device, handle, &conversion);
        if (FAILED(device->operation_error)) return device->operation_error;
        *supported = conversion.Supported;
        return S_OK;
    }
    D3D11_VIDEO_PROCESSOR_CONTENT_DESC desc = {};
    D3D11_VIDEO_PROCESSOR_CAPS caps = {};
    D3D11_1DDI_HVIDEOPROCESSORENUM handle = {};
    bool created = false;
    explicit NativeVideoProcessorEnumerator(NativeDevice *d) : NativeChild(d) {}
    ~NativeVideoProcessorEnumerator()
    {
        NativeLock guard(device);
        if (created) device->video_functions.pfnDestroyVideoProcessorEnum(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
    }
    HRESULT STDMETHODCALLTYPE GetVideoProcessorContentDesc(D3D11_VIDEO_PROCESSOR_CONTENT_DESC *out) override
    {
        if (!out) return E_INVALIDARG;
        *out = desc;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CheckVideoProcessorFormat(DXGI_FORMAT format, UINT *flags) override
    {
        if (!flags) return E_INVALIDARG;
        *flags = 0;
        NativeLock guard(device);
        device->BeginCall();
        device->video_functions.pfnCheckVideoProcessorFormat(device->driver_device, handle, format, flags);
        return device->operation_error;
    }
    HRESULT STDMETHODCALLTYPE GetVideoProcessorCaps(D3D11_VIDEO_PROCESSOR_CAPS *out) override
    {
        if (!out) return E_INVALIDARG;
        *out = caps;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVideoProcessorRateConversionCaps(UINT index,
            D3D11_VIDEO_PROCESSOR_RATE_CONVERSION_CAPS *out) override
    {
        if (!out || index >= caps.RateConversionCapsCount) return E_INVALIDARG;
        D3D11_1DDI_VIDEO_PROCESSOR_RATE_CONVERSION_CAPS result = {};
        NativeLock guard(device);
        device->BeginCall();
        device->video_functions.pfnGetVideoProcessorRateConversionCaps(device->driver_device, handle, index, &result);
        if (FAILED(device->operation_error)) return device->operation_error;
        memcpy(out, &result, sizeof(*out));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVideoProcessorCustomRate(UINT index, UINT custom_index,
            D3D11_VIDEO_PROCESSOR_CUSTOM_RATE *out) override
    {
        D3D11_VIDEO_PROCESSOR_RATE_CONVERSION_CAPS rate;
        if (!out) return E_INVALIDARG;
        HRESULT hr = GetVideoProcessorRateConversionCaps(index, &rate);
        if (FAILED(hr)) return hr;
        if (custom_index >= rate.CustomRateCount) return E_INVALIDARG;
        D3D11_1DDI_VIDEO_PROCESSOR_CUSTOM_RATE result = {};
        NativeLock guard(device);
        device->BeginCall();
        device->video_functions.pfnGetVideoProcessorCustomRate(device->driver_device, handle, index, custom_index, &result);
        if (FAILED(device->operation_error)) return device->operation_error;
        memcpy(out, &result, sizeof(*out));
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetVideoProcessorFilterRange(D3D11_VIDEO_PROCESSOR_FILTER filter,
            D3D11_VIDEO_PROCESSOR_FILTER_RANGE *out) override
    {
        if (!out || static_cast<UINT>(filter) >= NATIVE_VIDEO_FILTERS || !(caps.FilterCaps & (1u << filter)))
            return E_INVALIDARG;
        D3D11_1DDI_VIDEO_PROCESSOR_FILTER_RANGE result = {};
        NativeLock guard(device);
        device->BeginCall();
        device->video_functions.pfnGetVideoProcessorFilterRange(device->driver_device, handle,
                static_cast<D3D11_1DDI_VIDEO_PROCESSOR_FILTER>(filter), &result);
        if (FAILED(device->operation_error)) return device->operation_error;
        memcpy(out, &result, sizeof(*out));
        return S_OK;
    }
};

static NativeVideoProcessorEnumerator *NativeVideoEnumeratorOf(ID3D11VideoProcessorEnumerator *enumerator,
        NativeDevice *device)
{
    return NativeVideoOwned(enumerator, device) ? static_cast<NativeVideoProcessorEnumerator *>(enumerator) : NULL;
}

class NativeVideoProcessor final : public NativeChild<ID3D11VideoProcessor, &IID_ID3D11VideoProcessor>
{
public:
    NativeVideoProcessorEnumerator *enumerator = NULL;
    D3D11_VIDEO_PROCESSOR_RATE_CONVERSION_CAPS rate_caps = {};
    D3D11_1DDI_HVIDEOPROCESSOR handle = {};
    bool created = false;
    BOOL target_enable = FALSE;
    RECT target = {};
    BOOL background_ycbcr = FALSE;
    D3D11_VIDEO_COLOR background = {};
    D3D11_VIDEO_PROCESSOR_COLOR_SPACE output_space = {};
    D3D11_VIDEO_PROCESSOR_ALPHA_FILL_MODE fill_mode = D3D11_VIDEO_PROCESSOR_ALPHA_FILL_MODE_OPAQUE;
    UINT fill_stream = 0;
    BOOL constriction_enable = FALSE;
    SIZE constriction = {1, 1};
    BOOL stereo_mode = FALSE;
    DXGI_COLOR_SPACE_TYPE output_space1 = DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    BOOL shader_usage = TRUE;
    NativeHdrMetadata output_hdr = {};
    UINT stream_count = 0;
    NativeVideoStreamState *streams = NULL;
    explicit NativeVideoProcessor(NativeDevice *d) : NativeChild(d) {}
    ~NativeVideoProcessor()
    {
        NativeLock guard(device);
        if (created) device->video_functions.pfnDestroyVideoProcessor(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        HeapFree(GetProcessHeap(), 0, streams);
        if (enumerator) enumerator->Drop();
    }
    NativeVideoStreamState *Stream(UINT index) { return index < stream_count ? &streams[index] : NULL; }
    void ApplyDefaults();
    void STDMETHODCALLTYPE GetContentDesc(D3D11_VIDEO_PROCESSOR_CONTENT_DESC *out) override
    {
        if (out) *out = enumerator->desc;
    }
    void STDMETHODCALLTYPE GetRateConversionCaps(D3D11_VIDEO_PROCESSOR_RATE_CONVERSION_CAPS *out) override
    {
        if (out) *out = rate_caps;
    }
};

static NativeVideoProcessor *NativeVideoProcessorOf(ID3D11VideoProcessor *processor, NativeDevice *device)
{
    return NativeVideoOwned(processor, device) ? static_cast<NativeVideoProcessor *>(processor) : NULL;
}

class NativeVideoProcessorInputView final
    : public NativeChild<ID3D11VideoProcessorInputView, &IID_ID3D11VideoProcessorInputView>
{
public:
    ID3D11Resource *texture = NULL;
    NativeVideoProcessorEnumerator *enumerator = NULL;
    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC desc = {};
    D3D11_1DDI_HVIDEOPROCESSORINPUTVIEW handle = {};
    bool created = false;
    explicit NativeVideoProcessorInputView(NativeDevice *d) : NativeChild(d) {}
    ~NativeVideoProcessorInputView()
    {
        NativeLock guard(device);
        if (created) device->video_functions.pfnDestroyVideoProcessorInputView(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        if (texture) NativeDropResource(texture);
        if (enumerator) enumerator->Drop();
    }
    bool Extends(REFIID iid) override { return IsEqualGUID(iid, IID_ID3D11View); }
    void STDMETHODCALLTYPE GetResource(ID3D11Resource **out) override { if (out) { *out = texture; texture->AddRef(); } }
    void STDMETHODCALLTYPE GetDesc(D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC *out) override { if (out) *out = desc; }
};

static NativeVideoProcessorInputView *NativeVideoInputViewOf(ID3D11VideoProcessorInputView *view, NativeDevice *device)
{
    return NativeVideoOwned(view, device) ? static_cast<NativeVideoProcessorInputView *>(view) : NULL;
}

class NativeVideoProcessorOutputView final
    : public NativeChild<ID3D11VideoProcessorOutputView, &IID_ID3D11VideoProcessorOutputView>
{
public:
    ID3D11Resource *texture = NULL;
    NativeVideoProcessorEnumerator *enumerator = NULL;
    D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC desc = {};
    D3D11_1DDI_HVIDEOPROCESSOROUTPUTVIEW handle = {};
    bool created = false;
    explicit NativeVideoProcessorOutputView(NativeDevice *d) : NativeChild(d) {}
    ~NativeVideoProcessorOutputView()
    {
        NativeLock guard(device);
        if (created) device->video_functions.pfnDestroyVideoProcessorOutputView(device->driver_device, handle);
        HeapFree(GetProcessHeap(), 0, handle.pDrvPrivate);
        if (texture) NativeDropResource(texture);
        if (enumerator) enumerator->Drop();
    }
    bool Extends(REFIID iid) override { return IsEqualGUID(iid, IID_ID3D11View); }
    void STDMETHODCALLTYPE GetResource(ID3D11Resource **out) override { if (out) { *out = texture; texture->AddRef(); } }
    void STDMETHODCALLTYPE GetDesc(D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC *out) override { if (out) *out = desc; }
};

static NativeVideoProcessorOutputView *NativeVideoOutputViewOf(ID3D11VideoProcessorOutputView *view, NativeDevice *device)
{
    return NativeVideoOwned(view, device) ? static_cast<NativeVideoProcessorOutputView *>(view) : NULL;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateVideoProcessorEnumerator(const D3D11_VIDEO_PROCESSOR_CONTENT_DESC *desc,
        ID3D11VideoProcessorEnumerator **out)
{
    if (out) *out = NULL;
    if (!desc || !out) return E_INVALIDARG;
    if (!video_processing) return E_NOTIMPL;
    D3D11_1DDIARG_CREATEVIDEOPROCESSORENUM args = {};
    memcpy(&args.Desc, desc, sizeof(args.Desc));
    NativeLock guard(this);
    NativeVideoProcessorEnumerator *enumerator = new NativeVideoProcessorEnumerator(this);
    if (!enumerator) return E_OUTOFMEMORY;
    enumerator->desc = *desc;
    SIZE_T size = video_functions.pfnCalcPrivateVideoProcessorEnumSize(driver_device, &args);
    enumerator->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!enumerator->handle.pDrvPrivate) { enumerator->Release(); return E_OUTOFMEMORY; }
    D3D11_1DDI_HRTVIDEOPROCESSORENUM runtime_enumerator = {enumerator};
    HRESULT hr = video_functions.pfnCreateVideoProcessorEnum(driver_device, &args, enumerator->handle, runtime_enumerator);
    if (FAILED(hr)) { enumerator->Release(); return NativeDriverErrorToApi(hr); }
    enumerator->created = true;
    D3D11_1DDI_VIDEO_PROCESSOR_CAPS caps = {};
    BeginCall();
    video_functions.pfnGetVideoProcessorCaps(driver_device, enumerator->handle, &caps);
    if (FAILED(operation_error)) { hr = operation_error; enumerator->Release(); return hr; }
    memcpy(&enumerator->caps, &caps, sizeof(enumerator->caps));
    *out = enumerator;
    return S_OK;
}

void NativeVideoProcessor::ApplyDefaults()
{
    const D3DWDDM2_1DDI_VIDEODEVICEFUNCS &f = device->video_functions;
    D3D10DDI_HDEVICE driver = device->driver_device;
    output_space.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
    background.RGBA.A = 1.0f;
    f.pfnVideoProcessorSetOutputTargetRect(driver, handle, FALSE, &target);
    f.pfnVideoProcessorSetOutputBackgroundColor(driver, handle, FALSE,
            reinterpret_cast<const D3D11_1DDI_VIDEO_COLOR *>(&background));
    f.pfnVideoProcessorSetOutputColorSpace(driver, handle,
            reinterpret_cast<const D3D11_1DDI_VIDEO_PROCESSOR_COLOR_SPACE *>(&output_space));
    f.pfnVideoProcessorSetOutputAlphaFillMode(driver, handle, D3D11_1DDI_VIDEO_PROCESSOR_ALPHA_FILL_MODE_OPAQUE, 0);
    f.pfnVideoProcessorSetOutputConstriction(driver, handle, FALSE, constriction);
    f.pfnVideoProcessorSetOutputStereoMode(driver, handle, FALSE);
    if (f.pfnVideoProcessorSetOutputShaderUsage) f.pfnVideoProcessorSetOutputShaderUsage(driver, handle, TRUE);
    for (UINT i = 0; i < stream_count; ++i)
    {
        NativeVideoStreamState &stream = streams[i];
        stream.color_space.Nominal_Range = D3D11_VIDEO_PROCESSOR_NOMINAL_RANGE_0_255;
        stream.custom_rate = {1, 1};
        stream.alpha = 1.0f;
        stream.source_aspect = {1, 1};
        stream.dest_aspect = {1, 1};
        stream.auto_processing = TRUE;
        f.pfnVideoProcessorSetStreamFrameFormat(driver, handle, i, D3D11_1DDI_VIDEO_FRAME_FORMAT_PROGRESSIVE);
        f.pfnVideoProcessorSetStreamColorSpace(driver, handle, i,
                reinterpret_cast<const D3D11_1DDI_VIDEO_PROCESSOR_COLOR_SPACE *>(&stream.color_space));
        f.pfnVideoProcessorSetStreamOutputRate(driver, handle, i, D3D11_1DDI_VIDEO_PROCESSOR_OUTPUT_RATE_NORMAL, FALSE,
                &stream.custom_rate);
        f.pfnVideoProcessorSetStreamSourceRect(driver, handle, i, FALSE, &stream.source);
        f.pfnVideoProcessorSetStreamDestRect(driver, handle, i, FALSE, &stream.dest);
        f.pfnVideoProcessorSetStreamAlpha(driver, handle, i, FALSE, stream.alpha);
        f.pfnVideoProcessorSetStreamPixelAspectRatio(driver, handle, i, FALSE, &stream.source_aspect, &stream.dest_aspect);
        f.pfnVideoProcessorSetStreamLumaKey(driver, handle, i, FALSE, 0.0f, 0.0f);
        f.pfnVideoProcessorSetStreamAutoProcessingMode(driver, handle, i, TRUE);
        if (f.pfnVideoProcessorSetStreamRotation)
            f.pfnVideoProcessorSetStreamRotation(driver, handle, i, FALSE, D3D11_1DDI_VIDEO_PROCESSOR_ROTATION_IDENTITY);
    }
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateVideoProcessor(ID3D11VideoProcessorEnumerator *enumerator, UINT rate_index,
        ID3D11VideoProcessor **out)
{
    if (out) *out = NULL;
    NativeVideoProcessorEnumerator *native = NativeVideoEnumeratorOf(enumerator, this);
    if (!native || !out) return E_INVALIDARG;
    D3D11_VIDEO_PROCESSOR_RATE_CONVERSION_CAPS rate_caps;
    HRESULT hr = native->GetVideoProcessorRateConversionCaps(rate_index, &rate_caps);
    if (FAILED(hr)) return hr;
    UINT stream_count = native->caps.MaxInputStreams;
    if (!stream_count) return E_INVALIDARG;
    D3D11_1DDIARG_CREATEVIDEOPROCESSOR args = {};
    args.hVideoProcessorEnum = native->handle;
    args.RateConversionCapsIndex = rate_index;
    NativeLock guard(this);
    NativeVideoProcessor *processor = new NativeVideoProcessor(this);
    if (!processor) return E_OUTOFMEMORY;
    native->Retain();
    processor->enumerator = native;
    processor->rate_caps = rate_caps;
    processor->streams = static_cast<NativeVideoStreamState *>(HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY,
            sizeof(NativeVideoStreamState) * stream_count));
    if (!processor->streams) { processor->Release(); return E_OUTOFMEMORY; }
    processor->stream_count = stream_count;
    SIZE_T size = video_functions.pfnCalcPrivateVideoProcessorSize(driver_device, &args);
    processor->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!processor->handle.pDrvPrivate) { processor->Release(); return E_OUTOFMEMORY; }
    D3D11_1DDI_HRTVIDEOPROCESSOR runtime_processor = {processor};
    hr = video_functions.pfnCreateVideoProcessor(driver_device, &args, processor->handle, runtime_processor);
    if (FAILED(hr)) { processor->Release(); return NativeDriverErrorToApi(hr); }
    processor->created = true;
    processor->ApplyDefaults();
    *out = processor;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateVideoProcessorInputView(ID3D11Resource *resource,
        ID3D11VideoProcessorEnumerator *enumerator, const D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC *desc,
        ID3D11VideoProcessorInputView **out)
{
    if (out) *out = NULL;
    NativeVideoProcessorEnumerator *native = NativeVideoEnumeratorOf(enumerator, this);
    if (!native || !desc || !out || desc->ViewDimension != D3D11_VPIV_DIMENSION_TEXTURE2D) return E_INVALIDARG;
    NativeTextureInfo info;
    NativeTextureInfo *texture = GetNativeTexture(resource, this, &info);
    if (!texture || texture->dimension != D3D10DDIRESOURCE_TEXTURE2D
            || desc->Texture2D.MipSlice >= texture->desc.MipLevels || desc->Texture2D.ArraySlice >= texture->desc.ArraySize)
        return E_INVALIDARG;
    /* FIXME: only the shader-resource-only case of the input bind rule is known; other bind combinations are accepted */
    if ((texture->desc.BindFlags & D3D11_BIND_SHADER_RESOURCE)
            && !(texture->desc.BindFlags & (D3D11_BIND_RENDER_TARGET | D3D11_BIND_DECODER)))
        return E_INVALIDARG;
    D3D11_1DDIARG_CREATEVIDEOPROCESSORINPUTVIEW args = {};
    args.hDrvResource = texture->handle;
    args.hDrvVideoProcessorEnum = native->handle;
    args.FourCC = desc->FourCC;
    args.MipSlice = desc->Texture2D.MipSlice;
    args.FirstArraySlice = desc->Texture2D.ArraySlice;
    args.ArraySize = 1;
    NativeLock guard(this);
    NativeVideoProcessorInputView *view = new NativeVideoProcessorInputView(this);
    if (!view) return E_OUTOFMEMORY;
    view->texture = resource;
    NativeRetainResource(resource);
    native->Retain();
    view->enumerator = native;
    view->desc = *desc;
    SIZE_T size = video_functions.pfnCalcPrivateVideoProcessorInputViewSize(driver_device, &args);
    view->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!view->handle.pDrvPrivate) { view->Release(); return E_OUTOFMEMORY; }
    D3D11_1DDI_HRTVIDEOPROCESSORINPUTVIEW runtime_view = {view};
    HRESULT hr = video_functions.pfnCreateVideoProcessorInputView(driver_device, &args, view->handle, runtime_view);
    if (FAILED(hr)) { view->Release(); return NativeDriverErrorToApi(hr); }
    view->created = true;
    *out = view;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CreateVideoProcessorOutputView(ID3D11Resource *resource,
        ID3D11VideoProcessorEnumerator *enumerator, const D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC *desc,
        ID3D11VideoProcessorOutputView **out)
{
    if (out) *out = NULL;
    NativeVideoProcessorEnumerator *native = NativeVideoEnumeratorOf(enumerator, this);
    if (!native || !desc || !out) return E_INVALIDARG;
    NativeTextureInfo info;
    NativeTextureInfo *texture = GetNativeTexture(resource, this, &info);
    if (!texture || texture->dimension != D3D10DDIRESOURCE_TEXTURE2D) return E_INVALIDARG;
    D3D11_1DDIARG_CREATEVIDEOPROCESSOROUTPUTVIEW args = {};
    args.hDrvResource = texture->handle;
    args.hDrvVideoProcessorEnum = native->handle;
    if (desc->ViewDimension == D3D11_VPOV_DIMENSION_TEXTURE2D)
    {
        args.MipSlice = desc->Texture2D.MipSlice;
        args.ArraySize = 1;
    }
    else if (desc->ViewDimension == D3D11_VPOV_DIMENSION_TEXTURE2DARRAY)
    {
        args.MipSlice = desc->Texture2DArray.MipSlice;
        args.FirstArraySlice = desc->Texture2DArray.FirstArraySlice;
        args.ArraySize = desc->Texture2DArray.ArraySize;
    }
    else return E_INVALIDARG;
    if (args.MipSlice >= texture->desc.MipLevels || !args.ArraySize || args.FirstArraySlice >= texture->desc.ArraySize
            || args.ArraySize > texture->desc.ArraySize - args.FirstArraySlice)
        return E_INVALIDARG;
    NativeLock guard(this);
    NativeVideoProcessorOutputView *view = new NativeVideoProcessorOutputView(this);
    if (!view) return E_OUTOFMEMORY;
    view->texture = resource;
    NativeRetainResource(resource);
    native->Retain();
    view->enumerator = native;
    view->desc = *desc;
    SIZE_T size = video_functions.pfnCalcPrivateVideoProcessorOutputViewSize(driver_device, &args);
    view->handle.pDrvPrivate = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, size ? size : 1);
    if (!view->handle.pDrvPrivate) { view->Release(); return E_OUTOFMEMORY; }
    D3D11_1DDI_HRTVIDEOPROCESSOROUTPUTVIEW runtime_view = {view};
    HRESULT hr = video_functions.pfnCreateVideoProcessorOutputView(driver_device, &args, view->handle, runtime_view);
    if (FAILED(hr)) { view->Release(); return NativeDriverErrorToApi(hr); }
    view->created = true;
    *out = view;
    return S_OK;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetOutputTargetRect(ID3D11VideoProcessor *processor, BOOL enable,
        const RECT *rect)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || (enable && !rect)) return;
    NativeLock guard(device);
    native->target_enable = enable;
    if (enable) native->target = *rect;
    device->video_functions.pfnVideoProcessorSetOutputTargetRect(device->driver_device, native->handle, enable,
            &native->target);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetOutputBackgroundColor(ID3D11VideoProcessor *processor, BOOL ycbcr,
        const D3D11_VIDEO_COLOR *color)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !color) return;
    NativeLock guard(device);
    native->background_ycbcr = ycbcr;
    native->background = *color;
    device->video_functions.pfnVideoProcessorSetOutputBackgroundColor(device->driver_device, native->handle, ycbcr,
            reinterpret_cast<const D3D11_1DDI_VIDEO_COLOR *>(color));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetOutputColorSpace(ID3D11VideoProcessor *processor,
        const D3D11_VIDEO_PROCESSOR_COLOR_SPACE *space)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !space) return;
    NativeLock guard(device);
    native->output_space = *space;
    device->video_functions.pfnVideoProcessorSetOutputColorSpace(device->driver_device, native->handle,
            reinterpret_cast<const D3D11_1DDI_VIDEO_PROCESSOR_COLOR_SPACE *>(space));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetOutputAlphaFillMode(ID3D11VideoProcessor *processor,
        D3D11_VIDEO_PROCESSOR_ALPHA_FILL_MODE mode, UINT stream)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native) return;
    NativeLock guard(device);
    native->fill_mode = mode;
    native->fill_stream = stream;
    device->video_functions.pfnVideoProcessorSetOutputAlphaFillMode(device->driver_device, native->handle,
            static_cast<D3D11_1DDI_VIDEO_PROCESSOR_ALPHA_FILL_MODE>(mode), stream);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetOutputConstriction(ID3D11VideoProcessor *processor, BOOL enable,
        SIZE size)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native) return;
    NativeLock guard(device);
    native->constriction_enable = enable;
    native->constriction = size;
    device->video_functions.pfnVideoProcessorSetOutputConstriction(device->driver_device, native->handle, enable, size);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetOutputStereoMode(ID3D11VideoProcessor *processor, BOOL enable)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native) return;
    NativeLock guard(device);
    native->stereo_mode = enable;
    device->video_functions.pfnVideoProcessorSetOutputStereoMode(device->driver_device, native->handle, enable);
}

HRESULT STDMETHODCALLTYPE NativeContext::VideoProcessorSetOutputExtension(ID3D11VideoProcessor *processor,
        const GUID *guid, UINT size, void *data)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !guid || (size && !data)) return E_INVALIDARG;
    if (!device->video_functions.pfnVideoProcessorSetOutputExtension) return E_NOTIMPL;
    NativeLock guard(device);
    return NativeDriverErrorToApi(device->video_functions.pfnVideoProcessorSetOutputExtension(device->driver_device,
            native->handle, guid, size, data));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetOutputTargetRect(ID3D11VideoProcessor *processor, BOOL *enabled,
        RECT *rect)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native) return;
    NativeLock guard(device);
    if (enabled) *enabled = native->target_enable;
    if (rect) *rect = native->target;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetOutputBackgroundColor(ID3D11VideoProcessor *processor, BOOL *ycbcr,
        D3D11_VIDEO_COLOR *color)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native) return;
    NativeLock guard(device);
    if (ycbcr) *ycbcr = native->background_ycbcr;
    if (color) *color = native->background;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetOutputColorSpace(ID3D11VideoProcessor *processor,
        D3D11_VIDEO_PROCESSOR_COLOR_SPACE *space)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !space) return;
    NativeLock guard(device);
    *space = native->output_space;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetOutputAlphaFillMode(ID3D11VideoProcessor *processor,
        D3D11_VIDEO_PROCESSOR_ALPHA_FILL_MODE *mode, UINT *stream)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native) return;
    NativeLock guard(device);
    if (mode) *mode = native->fill_mode;
    if (stream) *stream = native->fill_stream;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetOutputConstriction(ID3D11VideoProcessor *processor, BOOL *enabled,
        SIZE *size)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native) return;
    NativeLock guard(device);
    if (enabled) *enabled = native->constriction_enable;
    if (size) *size = native->constriction;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetOutputStereoMode(ID3D11VideoProcessor *processor, BOOL *enabled)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !enabled) return;
    NativeLock guard(device);
    *enabled = native->stereo_mode;
}

HRESULT STDMETHODCALLTYPE NativeContext::VideoProcessorGetOutputExtension(ID3D11VideoProcessor *processor,
        const GUID *guid, UINT size, void *data)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !guid || (size && !data)) return E_INVALIDARG;
    if (!device->video_functions.pfnVideoProcessorGetOutputExtension) return E_NOTIMPL;
    NativeLock guard(device);
    return NativeDriverErrorToApi(device->video_functions.pfnVideoProcessorGetOutputExtension(device->driver_device,
            native->handle, guid, size, data));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamFrameFormat(ID3D11VideoProcessor *processor, UINT index,
        D3D11_VIDEO_FRAME_FORMAT format)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    stream->frame_format = format;
    device->video_functions.pfnVideoProcessorSetStreamFrameFormat(device->driver_device, native->handle, index,
            static_cast<D3D11_1DDI_VIDEO_FRAME_FORMAT>(format));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamColorSpace(ID3D11VideoProcessor *processor, UINT index,
        const D3D11_VIDEO_PROCESSOR_COLOR_SPACE *space)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || !space) return;
    NativeLock guard(device);
    stream->color_space = *space;
    device->video_functions.pfnVideoProcessorSetStreamColorSpace(device->driver_device, native->handle, index,
            reinterpret_cast<const D3D11_1DDI_VIDEO_PROCESSOR_COLOR_SPACE *>(space));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamOutputRate(ID3D11VideoProcessor *processor, UINT index,
        D3D11_VIDEO_PROCESSOR_OUTPUT_RATE rate, BOOL repeat, const DXGI_RATIONAL *custom)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || (rate == D3D11_VIDEO_PROCESSOR_OUTPUT_RATE_CUSTOM && !custom)) return;
    NativeLock guard(device);
    stream->output_rate = rate;
    stream->repeat_frame = repeat;
    if (custom) stream->custom_rate = *custom;
    device->video_functions.pfnVideoProcessorSetStreamOutputRate(device->driver_device, native->handle, index,
            static_cast<D3D11_1DDI_VIDEO_PROCESSOR_OUTPUT_RATE>(rate), repeat, &stream->custom_rate);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamSourceRect(ID3D11VideoProcessor *processor, UINT index,
        BOOL enable, const RECT *rect)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || (enable && !rect)) return;
    NativeLock guard(device);
    stream->source_enable = enable;
    if (enable) stream->source = *rect;
    device->video_functions.pfnVideoProcessorSetStreamSourceRect(device->driver_device, native->handle, index, enable,
            &stream->source);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamDestRect(ID3D11VideoProcessor *processor, UINT index,
        BOOL enable, const RECT *rect)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || (enable && !rect)) return;
    NativeLock guard(device);
    stream->dest_enable = enable;
    if (enable) stream->dest = *rect;
    device->video_functions.pfnVideoProcessorSetStreamDestRect(device->driver_device, native->handle, index, enable,
            &stream->dest);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamAlpha(ID3D11VideoProcessor *processor, UINT index,
        BOOL enable, float alpha)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    stream->alpha_enable = enable;
    stream->alpha = alpha;
    device->video_functions.pfnVideoProcessorSetStreamAlpha(device->driver_device, native->handle, index, enable, alpha);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamPalette(ID3D11VideoProcessor *processor, UINT index,
        UINT count, const UINT *entries)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || count > NATIVE_VIDEO_PALETTE_ENTRIES || (count && !entries)) return;
    NativeLock guard(device);
    stream->palette_count = count;
    if (count) memcpy(stream->palette, entries, count * sizeof(*entries));
    device->video_functions.pfnVideoProcessorSetStreamPalette(device->driver_device, native->handle, index, count, entries);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamPixelAspectRatio(ID3D11VideoProcessor *processor, UINT index,
        BOOL enable, const DXGI_RATIONAL *source, const DXGI_RATIONAL *dest)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || (enable && (!source || !dest))) return;
    NativeLock guard(device);
    stream->aspect_enable = enable;
    if (enable)
    {
        stream->source_aspect = *source;
        stream->dest_aspect = *dest;
    }
    device->video_functions.pfnVideoProcessorSetStreamPixelAspectRatio(device->driver_device, native->handle, index,
            enable, &stream->source_aspect, &stream->dest_aspect);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamLumaKey(ID3D11VideoProcessor *processor, UINT index,
        BOOL enable, float lower, float upper)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    stream->luma_enable = enable;
    stream->luma_lower = lower;
    stream->luma_upper = upper;
    device->video_functions.pfnVideoProcessorSetStreamLumaKey(device->driver_device, native->handle, index, enable,
            lower, upper);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamStereoFormat(ID3D11VideoProcessor *processor, UINT index,
        BOOL enable, D3D11_VIDEO_PROCESSOR_STEREO_FORMAT format, BOOL left_view_frame0, BOOL base_view_frame0,
        D3D11_VIDEO_PROCESSOR_STEREO_FLIP_MODE flip_mode, int mono_offset)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    stream->stereo_enable = enable;
    stream->stereo_format = format;
    stream->left_view_frame0 = left_view_frame0;
    stream->base_view_frame0 = base_view_frame0;
    stream->flip_mode = flip_mode;
    stream->mono_offset = mono_offset;
    device->video_functions.pfnVideoProcessorSetStreamStereoFormat(device->driver_device, native->handle, index, enable,
            static_cast<D3D11_1DDI_VIDEO_PROCESSOR_STEREO_FORMAT>(format), left_view_frame0, base_view_frame0,
            static_cast<D3D11_1DDI_VIDEO_PROCESSOR_STEREO_FLIP_MODE>(flip_mode), mono_offset);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamAutoProcessingMode(ID3D11VideoProcessor *processor,
        UINT index, BOOL enable)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    stream->auto_processing = enable;
    device->video_functions.pfnVideoProcessorSetStreamAutoProcessingMode(device->driver_device, native->handle, index,
            enable);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamFilter(ID3D11VideoProcessor *processor, UINT index,
        D3D11_VIDEO_PROCESSOR_FILTER filter, BOOL enable, int level)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || static_cast<UINT>(filter) >= NATIVE_VIDEO_FILTERS) return;
    NativeLock guard(device);
    stream->filter_enable[filter] = enable;
    stream->filter_level[filter] = level;
    device->video_functions.pfnVideoProcessorSetStreamFilter(device->driver_device, native->handle, index,
            static_cast<D3D11_1DDI_VIDEO_PROCESSOR_FILTER>(filter), enable, level);
}

HRESULT STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamExtension(ID3D11VideoProcessor *processor, UINT index,
        const GUID *guid, UINT size, void *data)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !native->Stream(index) || !guid || (size && !data)) return E_INVALIDARG;
    if (!device->video_functions.pfnVideoProcessorSetStreamExtension) return E_NOTIMPL;
    NativeLock guard(device);
    return NativeDriverErrorToApi(device->video_functions.pfnVideoProcessorSetStreamExtension(device->driver_device,
            native->handle, index, guid, size, data));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamFrameFormat(ID3D11VideoProcessor *processor, UINT index,
        D3D11_VIDEO_FRAME_FORMAT *format)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || !format) return;
    NativeLock guard(device);
    *format = stream->frame_format;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamColorSpace(ID3D11VideoProcessor *processor, UINT index,
        D3D11_VIDEO_PROCESSOR_COLOR_SPACE *space)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || !space) return;
    NativeLock guard(device);
    *space = stream->color_space;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamOutputRate(ID3D11VideoProcessor *processor, UINT index,
        D3D11_VIDEO_PROCESSOR_OUTPUT_RATE *rate, BOOL *repeat, DXGI_RATIONAL *custom)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    if (rate) *rate = stream->output_rate;
    if (repeat) *repeat = stream->repeat_frame;
    if (custom) *custom = stream->custom_rate;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamSourceRect(ID3D11VideoProcessor *processor, UINT index,
        BOOL *enabled, RECT *rect)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    if (enabled) *enabled = stream->source_enable;
    if (rect) *rect = stream->source;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamDestRect(ID3D11VideoProcessor *processor, UINT index,
        BOOL *enabled, RECT *rect)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    if (enabled) *enabled = stream->dest_enable;
    if (rect) *rect = stream->dest;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamAlpha(ID3D11VideoProcessor *processor, UINT index,
        BOOL *enabled, float *alpha)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    if (enabled) *enabled = stream->alpha_enable;
    if (alpha) *alpha = stream->alpha;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamPalette(ID3D11VideoProcessor *processor, UINT index,
        UINT count, UINT *entries)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || !entries) return;
    NativeLock guard(device);
    for (UINT i = 0; i < count; ++i) entries[i] = i < stream->palette_count ? stream->palette[i] : 0;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamPixelAspectRatio(ID3D11VideoProcessor *processor,
        UINT index, BOOL *enabled, DXGI_RATIONAL *source, DXGI_RATIONAL *dest)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    if (enabled) *enabled = stream->aspect_enable;
    if (source) *source = stream->source_aspect;
    if (dest) *dest = stream->dest_aspect;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamLumaKey(ID3D11VideoProcessor *processor, UINT index,
        BOOL *enabled, float *lower, float *upper)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    if (enabled) *enabled = stream->luma_enable;
    if (lower) *lower = stream->luma_lower;
    if (upper) *upper = stream->luma_upper;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamStereoFormat(ID3D11VideoProcessor *processor, UINT index,
        BOOL *enabled, D3D11_VIDEO_PROCESSOR_STEREO_FORMAT *format, BOOL *left_view_frame0, BOOL *base_view_frame0,
        D3D11_VIDEO_PROCESSOR_STEREO_FLIP_MODE *flip_mode, int *mono_offset)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    if (enabled) *enabled = stream->stereo_enable;
    if (format) *format = stream->stereo_format;
    if (left_view_frame0) *left_view_frame0 = stream->left_view_frame0;
    if (base_view_frame0) *base_view_frame0 = stream->base_view_frame0;
    if (flip_mode) *flip_mode = stream->flip_mode;
    if (mono_offset) *mono_offset = stream->mono_offset;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamAutoProcessingMode(ID3D11VideoProcessor *processor,
        UINT index, BOOL *enabled)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || !enabled) return;
    NativeLock guard(device);
    *enabled = stream->auto_processing;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamFilter(ID3D11VideoProcessor *processor, UINT index,
        D3D11_VIDEO_PROCESSOR_FILTER filter, BOOL *enabled, int *level)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || static_cast<UINT>(filter) >= NATIVE_VIDEO_FILTERS) return;
    NativeLock guard(device);
    if (enabled) *enabled = stream->filter_enable[filter];
    if (level) *level = stream->filter_level[filter];
}

HRESULT STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamExtension(ID3D11VideoProcessor *processor, UINT index,
        const GUID *guid, UINT size, void *data)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !native->Stream(index) || !guid || (size && !data)) return E_INVALIDARG;
    if (!device->video_functions.pfnVideoProcessorGetStreamExtension) return E_NOTIMPL;
    NativeLock guard(device);
    return NativeDriverErrorToApi(device->video_functions.pfnVideoProcessorGetStreamExtension(device->driver_device,
            native->handle, index, guid, size, data));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamRotation(ID3D11VideoProcessor *processor, UINT index,
        BOOL enable, D3D11_VIDEO_PROCESSOR_ROTATION rotation)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || !device->video_functions.pfnVideoProcessorSetStreamRotation) return;
    NativeLock guard(device);
    stream->rotation_enable = enable;
    stream->rotation = rotation;
    device->video_functions.pfnVideoProcessorSetStreamRotation(device->driver_device, native->handle, index, enable,
            static_cast<D3D11_1DDI_VIDEO_PROCESSOR_ROTATION>(rotation));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamRotation(ID3D11VideoProcessor *processor, UINT index,
        BOOL *enabled, D3D11_VIDEO_PROCESSOR_ROTATION *rotation)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    if (enabled) *enabled = stream->rotation_enable;
    if (rotation) *rotation = stream->rotation;
}

static bool NativeVideoSurfaces(NativeDevice *device, UINT count, ID3D11VideoProcessorInputView *const *views,
        D3D11_1DDI_HVIDEOPROCESSORINPUTVIEW *handles)
{
    if (count && !views) return false;
    for (UINT i = 0; i < count; ++i)
    {
        NativeVideoProcessorInputView *view = NativeVideoInputViewOf(views[i], device);
        if (!view) return false;
        handles[i] = view->handle;
    }
    return true;
}

HRESULT STDMETHODCALLTYPE NativeContext::VideoProcessorBlt(ID3D11VideoProcessor *processor,
        ID3D11VideoProcessorOutputView *view, UINT frame, UINT count, const D3D11_VIDEO_PROCESSOR_STREAM *streams)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoProcessorOutputView *output = NativeVideoOutputViewOf(view, device);
    if (!native || !output || (count && !streams) || count > native->stream_count) return E_INVALIDARG;
    SIZE_T surfaces = 0;
    for (UINT i = 0; i < count; ++i)
    {
        const D3D11_VIDEO_PROCESSOR_STREAM &in = streams[i];
        if (in.PastFrames > native->rate_caps.PastFrames || in.FutureFrames > native->rate_caps.FutureFrames)
            return E_INVALIDARG;
        surfaces += 2 * (static_cast<SIZE_T>(in.PastFrames) + in.FutureFrames);
    }
    SIZE_T bytes = count * sizeof(D3D11_1DDI_VIDEO_PROCESSOR_STREAM)
            + surfaces * sizeof(D3D11_1DDI_HVIDEOPROCESSORINPUTVIEW);
    D3D11_1DDI_VIDEO_PROCESSOR_STREAM *ddi = static_cast<D3D11_1DDI_VIDEO_PROCESSOR_STREAM *>(
            HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes ? bytes : 1));
    if (!ddi) return E_OUTOFMEMORY;
    D3D11_1DDI_HVIDEOPROCESSORINPUTVIEW *handles = reinterpret_cast<D3D11_1DDI_HVIDEOPROCESSORINPUTVIEW *>(ddi + count);
    HRESULT hr = S_OK;
    for (UINT i = 0; i < count && SUCCEEDED(hr); ++i)
    {
        const D3D11_VIDEO_PROCESSOR_STREAM &in = streams[i];
        D3D11_1DDI_VIDEO_PROCESSOR_STREAM &out = ddi[i];
        out.Enable = in.Enable;
        out.OutputIndex = in.OutputIndex;
        out.InputFrameOrField = in.InputFrameOrField;
        out.PastFrames = in.PastFrames;
        out.FutureFrames = in.FutureFrames;
        if (!in.Enable) continue;
        NativeVideoProcessorInputView *input = NativeVideoInputViewOf(in.pInputSurface, device);
        if (!input) { hr = E_INVALIDARG; break; }
        out.hInputSurface = input->handle;
        if (in.pInputSurfaceRight)
        {
            NativeVideoProcessorInputView *right = NativeVideoInputViewOf(in.pInputSurfaceRight, device);
            if (!right) { hr = E_INVALIDARG; break; }
            out.hInputSurfaceRight = right->handle;
        }
        out.pPastSurfaces = handles;
        if (!NativeVideoSurfaces(device, in.PastFrames, in.ppPastSurfaces, handles)) { hr = E_INVALIDARG; break; }
        handles += in.PastFrames;
        out.pFutureSurfaces = handles;
        if (!NativeVideoSurfaces(device, in.FutureFrames, in.ppFutureSurfaces, handles)) { hr = E_INVALIDARG; break; }
        handles += in.FutureFrames;
        if (in.pInputSurfaceRight)
        {
            out.pPastSurfacesRight = handles;
            if (!NativeVideoSurfaces(device, in.PastFrames, in.ppPastSurfacesRight, handles)) { hr = E_INVALIDARG; break; }
            handles += in.PastFrames;
            out.pFutureSurfacesRight = handles;
            if (!NativeVideoSurfaces(device, in.FutureFrames, in.ppFutureSurfacesRight, handles)) { hr = E_INVALIDARG; break; }
            handles += in.FutureFrames;
        }
    }
    if (SUCCEEDED(hr))
    {
        NativeLock guard(device);
        hr = NativeDriverErrorToApi(device->video_functions.pfnVideoProcessorBlt(device->driver_device, native->handle,
                output->handle, frame, count, ddi));
    }
    HeapFree(GetProcessHeap(), 0, ddi);
    return hr;
}

HRESULT STDMETHODCALLTYPE NativeDevice::GetCryptoSessionPrivateDataSize(const GUID *crypto_type, const GUID *profile,
        const GUID *key_exchange_type, UINT *input_size, UINT *output_size)
{
    if (!crypto_type || !key_exchange_type || !input_size || !output_size) return E_INVALIDARG;
    *input_size = *output_size = 0;
    if (!video_functions.pfnGetCryptoSessionPrivateDataSize) return E_NOTIMPL;
    NativeLock guard(this);
    BeginCall();
    video_functions.pfnGetCryptoSessionPrivateDataSize(driver_device, crypto_type, profile, key_exchange_type,
            input_size, output_size);
    return operation_error;
}

HRESULT STDMETHODCALLTYPE NativeDevice::GetVideoDecoderCaps(const GUID *profile, UINT width, UINT height,
        const DXGI_RATIONAL *framerate, UINT bitrate, const GUID *crypto_type, UINT *caps)
{
    if (!profile || !framerate || !caps) return E_INVALIDARG;
    *caps = 0;
    if (!video_functions.pfnQueryVideoCapabilities) return E_NOTIMPL;
    D3DWDDM2_0DDI_VIDEO_CAPABILITY_DECODER_CAPS query = {};
    query.DecodeProfile = *profile;
    query.SampleWidth = width;
    query.SampleHeight = height;
    query.FrameRate = *framerate;
    query.BitRate = bitrate;
    query.pCryptoType = crypto_type;
    NativeLock guard(this);
    BeginCall();
    video_functions.pfnQueryVideoCapabilities(driver_device, D3DWDDM2_0DDI_VIDEO_CAPABILITY_QUERY_DECODER_CAPS,
            sizeof(query), &query);
    if (FAILED(operation_error)) return operation_error;
    if (query.Caps & D3DWDDM2_0DDI_VIDEO_DECODER_CAP_DOWNSAMPLE) *caps |= D3D11_VIDEO_DECODER_CAPS_DOWNSAMPLE;
    if (query.Caps & D3DWDDM2_0DDI_VIDEO_DECODER_CAP_NON_REAL_TIME) *caps |= D3D11_VIDEO_DECODER_CAPS_NON_REAL_TIME;
    if (query.Caps & D3DWDDM2_0DDI_VIDEO_DECODER_CAP_DOWNSAMPLE_REQUIRED)
        *caps |= D3D11_VIDEO_DECODER_CAPS_DOWNSAMPLE_REQUIRED;
    if (query.Caps & D3DWDDM2_0DDI_VIDEO_DECODER_CAP_UNSUPPORTED) *caps |= D3D11_VIDEO_DECODER_CAPS_UNSUPPORTED;
    /* TODO: D3D11_VIDEO_DECODER_CAPS_DOWNSAMPLE_DYNAMIC has no 2.0 DDI capability bit and is never reported */
    return S_OK;
}

static void NativeDownsampleDesc(const D3D11_VIDEO_DECODER_DESC &decoder, const D3D11_VIDEO_SAMPLE_DESC &sample,
        D3D11_1DDI_VIDEO_DECODER_DESC *out)
{
    out->Guid = decoder.Guid;
    out->SampleWidth = sample.Width;
    out->SampleHeight = sample.Height;
    out->OutputFormat = sample.Format;
}

HRESULT STDMETHODCALLTYPE NativeDevice::CheckVideoDecoderDownsampling(const D3D11_VIDEO_DECODER_DESC *input_desc,
        DXGI_COLOR_SPACE_TYPE input_space, const D3D11_VIDEO_DECODER_CONFIG *input_config,
        const DXGI_RATIONAL *framerate, const D3D11_VIDEO_SAMPLE_DESC *output_desc, BOOL *supported, BOOL *real_time)
{
    if (!input_desc || !input_config || !framerate || !output_desc || !supported || !real_time) return E_INVALIDARG;
    *supported = *real_time = FALSE;
    if (!video_functions.pfnQueryVideoCapabilities) return E_NOTIMPL;
    D3D11_1DDI_VIDEO_DECODER_DESC input, output;
    D3D11_1DDI_VIDEO_DECODER_CONFIG config;
    memcpy(&input, input_desc, sizeof(input));
    memcpy(&config, input_config, sizeof(config));
    NativeDownsampleDesc(*input_desc, *output_desc, &output);
    D3DWDDM2_0DDI_VIDEO_CAPABILITY_DECODER_DOWNSAMPLING query = {};
    query.pInputDesc = &input;
    query.InputColorSpace = static_cast<D3DDDI_COLOR_SPACE_TYPE>(input_space);
    query.pInputConfig = &config;
    query.pFrameRate = framerate;
    query.pOutputDesc = &output;
    query.OutputColorSpace = static_cast<D3DDDI_COLOR_SPACE_TYPE>(output_desc->ColorSpace);
    NativeLock guard(this);
    BeginCall();
    video_functions.pfnQueryVideoCapabilities(driver_device, D3DWDDM2_0DDI_VIDEO_CAPABILITY_QUERY_DECODER_DOWNSAMPLING,
            sizeof(query), &query);
    if (FAILED(operation_error)) return operation_error;
    *supported = query.Supported;
    *real_time = query.RealTime;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeDevice::RecommendVideoDecoderDownsampleParameters(
        const D3D11_VIDEO_DECODER_DESC *input_desc, DXGI_COLOR_SPACE_TYPE input_space,
        const D3D11_VIDEO_DECODER_CONFIG *input_config, const DXGI_RATIONAL *framerate,
        D3D11_VIDEO_SAMPLE_DESC *output_desc)
{
    if (!input_desc || !input_config || !framerate || !output_desc) return E_INVALIDARG;
    if (!video_functions.pfnQueryVideoCapabilities) return E_NOTIMPL;
    D3D11_1DDI_VIDEO_DECODER_DESC input, output = {};
    D3D11_1DDI_VIDEO_DECODER_CONFIG config;
    memcpy(&input, input_desc, sizeof(input));
    memcpy(&config, input_config, sizeof(config));
    D3DWDDM2_0DDI_VIDEO_CAPABILITY_RECOMMEND_DECODER_DOWNSAMPLING query = {};
    query.pInputDesc = &input;
    query.InputColorSpace = static_cast<D3DDDI_COLOR_SPACE_TYPE>(input_space);
    query.pInputConfig = &config;
    query.pFrameRate = framerate;
    query.pOutputDesc = &output;
    NativeLock guard(this);
    BeginCall();
    video_functions.pfnQueryVideoCapabilities(driver_device,
            D3DWDDM2_0DDI_VIDEO_CAPABILITY_QUERY_RECOMMEND_DECODER_DOWNSAMPLING, sizeof(query), &query);
    if (FAILED(operation_error)) return operation_error;
    output_desc->Width = output.SampleWidth;
    output_desc->Height = output.SampleHeight;
    output_desc->Format = output.OutputFormat;
    output_desc->ColorSpace = static_cast<DXGI_COLOR_SPACE_TYPE>(query.OutputColorSpace);
    return S_OK;
}

template <typename BufferDesc>
static HRESULT NativeSubmitDecoderBuffers(NativeDevice *device, ID3D11VideoDecoder *decoder, UINT count,
        const BufferDesc *descs)
{
    NativeVideoDecoder *native = NativeVideoDecoderOf(decoder, device);
    SIZE_T bytes = static_cast<SIZE_T>(count) * sizeof(D3DWDDM2_0DDI_VIDEO_DECODER_BUFFER_DESC1);
    if (!native || !count || !descs) return E_INVALIDARG;
    if (bytes / sizeof(D3DWDDM2_0DDI_VIDEO_DECODER_BUFFER_DESC1) != count) return E_INVALIDARG;
    if (!device->video_functions.pfnVideoDecoderSubmitBuffers1) return E_INVALIDARG;
    D3DWDDM2_0DDI_VIDEO_DECODER_BUFFER_DESC1 *ddi = static_cast<D3DWDDM2_0DDI_VIDEO_DECODER_BUFFER_DESC1 *>(
            HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, bytes));
    if (!ddi) return E_OUTOFMEMORY;
    NativeLock guard(device);
    HRESULT hr = S_OK;
    for (UINT i = 0; i < count; ++i)
    {
        UINT slot;
        const BufferDesc &in = descs[i];
        if (!NativeDecoderBufferSlot(in.BufferType, &slot) || !native->buffers[slot] || native->mapped[slot]
                || in.DataOffset > native->sizes[slot] || in.DataSize > native->sizes[slot] - in.DataOffset)
        {
            hr = E_INVALIDARG;
            break;
        }
        ddi[i].hResource = native->buffers[slot]->handle;
        ddi[i].BufferType = static_cast<D3D11_1DDI_VIDEO_DECODER_BUFFER_TYPE>(slot);
        ddi[i].DataOffset = in.DataOffset;
        ddi[i].DataSize = in.DataSize;
        ddi[i].pIV = in.pIV;
        ddi[i].IVSize = in.IVSize;
        ddi[i].pSubSampleMappingBlock = reinterpret_cast<D3DWDDM2_0DDI_VIDEO_DECODER_SUB_SAMPLE_MAPPING_BLOCK *>(
                in.pSubSampleMappingBlock);
        ddi[i].SubSampleMappingCount = in.SubSampleMappingCount;
    }
    if (SUCCEEDED(hr))
        hr = NativeDriverErrorToApi(device->video_functions.pfnVideoDecoderSubmitBuffers1(device->driver_device,
                native->handle, count, ddi));
    HeapFree(GetProcessHeap(), 0, ddi);
    return hr;
}

HRESULT STDMETHODCALLTYPE NativeContext::SubmitDecoderBuffers1(ID3D11VideoDecoder *decoder, UINT count,
        const D3D11_VIDEO_DECODER_BUFFER_DESC1 *descs)
{
    return NativeSubmitDecoderBuffers(device, decoder, count, descs);
}

HRESULT STDMETHODCALLTYPE NativeContext::SubmitDecoderBuffers2(ID3D11VideoDecoder *decoder, UINT count,
        const D3D11_VIDEO_DECODER_BUFFER_DESC2 *descs)
{
    /* TODO: stripe encryption through the 2.4 video DDI; older drivers never receive the two stripe counts */
    return NativeSubmitDecoderBuffers(device, decoder, count, descs);
}

HRESULT STDMETHODCALLTYPE NativeContext::DecoderBeginFrame1(ID3D11VideoDecoder *decoder,
        ID3D11VideoDecoderOutputView *view, UINT key_size, const void *key, UINT histogram_count,
        const UINT *histogram_offsets, ID3D11Buffer *const *histogram_buffers)
{
    if (!decoder || histogram_count > D3D11_4_VIDEO_DECODER_MAX_HISTOGRAM_COMPONENTS) return E_INVALIDARG;
    if (histogram_count && (!histogram_offsets || !histogram_buffers)) return E_INVALIDARG;
    /* TODO: decoder histograms through the 2.4 video DDI; no component is reported, so every buffer is refused */
    for (UINT i = 0; i < histogram_count; ++i)
        if (histogram_buffers[i]) return E_INVALIDARG;
    return DecoderBeginFrame(decoder, view, key_size, key);
}

HRESULT STDMETHODCALLTYPE NativeDevice::CheckFeatureSupport(D3D11_FEATURE_VIDEO feature, void *data, UINT size)
{
    if (feature != D3D11_FEATURE_VIDEO_DECODER_HISTOGRAM || !data
            || size != sizeof(D3D11_FEATURE_DATA_VIDEO_DECODER_HISTOGRAM)) return E_INVALIDARG;
    D3D11_FEATURE_DATA_VIDEO_DECODER_HISTOGRAM *histogram =
            static_cast<D3D11_FEATURE_DATA_VIDEO_DECODER_HISTOGRAM *>(data);
    /* TODO: decoder histograms through the 2.4 video DDI; reported as unsupported */
    histogram->Components = D3D11_VIDEO_DECODER_HISTOGRAM_COMPONENT_FLAG_NONE;
    histogram->BinCount = 0;
    histogram->CounterBitDepth = 0;
    return S_OK;
}

HRESULT STDMETHODCALLTYPE NativeContext::DecoderEnableDownsampling(ID3D11VideoDecoder *decoder,
        DXGI_COLOR_SPACE_TYPE input_space, const D3D11_VIDEO_SAMPLE_DESC *output_desc, UINT reference_count)
{
    NativeVideoDecoder *native = NativeVideoDecoderOf(decoder, device);
    if (!native || !output_desc) return E_INVALIDARG;
    if (!device->video_functions.pfnVideoDecoderEnableDownsampling) return E_NOTIMPL;
    D3D11_1DDI_VIDEO_DECODER_DESC output;
    NativeDownsampleDesc(native->desc, *output_desc, &output);
    NativeLock guard(device);
    return NativeDriverErrorToApi(device->video_functions.pfnVideoDecoderEnableDownsampling(device->driver_device,
            native->handle, static_cast<D3DDDI_COLOR_SPACE_TYPE>(input_space), &output,
            static_cast<D3DDDI_COLOR_SPACE_TYPE>(output_desc->ColorSpace), reference_count));
}

HRESULT STDMETHODCALLTYPE NativeContext::DecoderUpdateDownsampling(ID3D11VideoDecoder *decoder,
        const D3D11_VIDEO_SAMPLE_DESC *output_desc)
{
    NativeVideoDecoder *native = NativeVideoDecoderOf(decoder, device);
    if (!native || !output_desc) return E_INVALIDARG;
    if (!device->video_functions.pfnVideoDecoderUpdateDownsampling) return E_NOTIMPL;
    D3D11_1DDI_VIDEO_DECODER_DESC output;
    NativeDownsampleDesc(native->desc, *output_desc, &output);
    NativeLock guard(device);
    return NativeDriverErrorToApi(device->video_functions.pfnVideoDecoderUpdateDownsampling(device->driver_device,
            native->handle, &output, static_cast<D3DDDI_COLOR_SPACE_TYPE>(output_desc->ColorSpace)));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetOutputColorSpace1(ID3D11VideoProcessor *processor,
        DXGI_COLOR_SPACE_TYPE space)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !device->video_functions.pfnVideoProcessorSetOutputColorSpace1) return;
    NativeLock guard(device);
    native->output_space1 = space;
    native->output_space = NativeOldColorSpace(space);
    device->video_functions.pfnVideoProcessorSetOutputColorSpace1(device->driver_device, native->handle,
            static_cast<D3DDDI_COLOR_SPACE_TYPE>(space));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetOutputShaderUsage(ID3D11VideoProcessor *processor, BOOL usage)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !device->video_functions.pfnVideoProcessorSetOutputShaderUsage) return;
    NativeLock guard(device);
    native->shader_usage = usage;
    device->video_functions.pfnVideoProcessorSetOutputShaderUsage(device->driver_device, native->handle, usage);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetOutputColorSpace1(ID3D11VideoProcessor *processor,
        DXGI_COLOR_SPACE_TYPE *space)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !space) return;
    NativeLock guard(device);
    *space = native->output_space1;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetOutputShaderUsage(ID3D11VideoProcessor *processor, BOOL *usage)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !usage) return;
    NativeLock guard(device);
    *usage = native->shader_usage;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamColorSpace1(ID3D11VideoProcessor *processor, UINT index,
        DXGI_COLOR_SPACE_TYPE space)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || !device->video_functions.pfnVideoProcessorSetStreamColorSpace1) return;
    NativeLock guard(device);
    stream->color_space1 = space;
    stream->color_space = NativeOldColorSpace(space);
    device->video_functions.pfnVideoProcessorSetStreamColorSpace1(device->driver_device, native->handle, index,
            static_cast<D3DDDI_COLOR_SPACE_TYPE>(space));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamMirror(ID3D11VideoProcessor *processor, UINT index,
        BOOL enable, BOOL flip_horizontal, BOOL flip_vertical)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || !device->video_functions.pfnVideoProcessorSetStreamMirror) return;
    NativeLock guard(device);
    stream->mirror_enable = enable;
    stream->flip_horizontal = flip_horizontal;
    stream->flip_vertical = flip_vertical;
    device->video_functions.pfnVideoProcessorSetStreamMirror(device->driver_device, native->handle, index, enable,
            flip_horizontal, flip_vertical);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamColorSpace1(ID3D11VideoProcessor *processor, UINT index,
        DXGI_COLOR_SPACE_TYPE *space)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || !space) return;
    NativeLock guard(device);
    *space = stream->color_space1;
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamMirror(ID3D11VideoProcessor *processor, UINT index,
        BOOL *enable, BOOL *flip_horizontal, BOOL *flip_vertical)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    if (enable) *enable = stream->mirror_enable;
    if (flip_horizontal) *flip_horizontal = stream->flip_horizontal;
    if (flip_vertical) *flip_vertical = stream->flip_vertical;
}

HRESULT STDMETHODCALLTYPE NativeContext::VideoProcessorGetBehaviorHints(ID3D11VideoProcessor *processor,
        UINT width, UINT height, DXGI_FORMAT format, UINT count, const D3D11_VIDEO_PROCESSOR_STREAM_BEHAVIOR_HINT *streams,
        UINT *hints)
{
    static_assert(sizeof(D3D11_VIDEO_PROCESSOR_STREAM_BEHAVIOR_HINT)
            == sizeof(D3DWDDM2_0DDI_VIDEO_PROCESSOR_STREAM_BEHAVIOR_HINT), "Behavior hint ABI");
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !hints || (count && !streams)) return E_INVALIDARG;
    *hints = 0;
    if (!device->video_functions.pfnVideoProcessorGetBehaviorHints) return E_NOTIMPL;
    NativeLock guard(device);
    return NativeDriverErrorToApi(device->video_functions.pfnVideoProcessorGetBehaviorHints(device->driver_device,
            native->handle, width, height, format, count,
            reinterpret_cast<const D3DWDDM2_0DDI_VIDEO_PROCESSOR_STREAM_BEHAVIOR_HINT *>(streams), hints));
}

static bool NativeStoreHdr(NativeHdrMetadata *hdr, DXGI_HDR_METADATA_TYPE type, UINT size, const void *data)
{
    if (size && !data) return false;
    hdr->type = type;
    /* FIXME: getters return at most NATIVE_HDR_METADATA_BYTES of larger metadata */
    hdr->size = min(size, static_cast<UINT>(NATIVE_HDR_METADATA_BYTES));
    if (hdr->size) memcpy(hdr->data, data, hdr->size);
    return true;
}

static void NativeLoadHdr(const NativeHdrMetadata &hdr, DXGI_HDR_METADATA_TYPE *type, UINT size, void *data)
{
    if (type) *type = hdr.type;
    if (data && size) memcpy(data, hdr.data, min(size, hdr.size));
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetOutputHDRMetaData(ID3D11VideoProcessor *processor,
        DXGI_HDR_METADATA_TYPE type, UINT size, const void *data)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native || !device->video_functions.pfnVideoProcessorSetOutputHDRMetaData) return;
    NativeLock guard(device);
    if (!NativeStoreHdr(&native->output_hdr, type, size, data)) return;
    device->video_functions.pfnVideoProcessorSetOutputHDRMetaData(device->driver_device, native->handle,
            static_cast<D3DDDI_HDR_METADATA_TYPE>(type), size, data);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetOutputHDRMetaData(ID3D11VideoProcessor *processor,
        DXGI_HDR_METADATA_TYPE *type, UINT size, void *data)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    if (!native) return;
    NativeLock guard(device);
    NativeLoadHdr(native->output_hdr, type, size, data);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorSetStreamHDRMetaData(ID3D11VideoProcessor *processor, UINT index,
        DXGI_HDR_METADATA_TYPE type, UINT size, const void *data)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream || !device->video_functions.pfnVideoProcessorSetStreamHDRMetaData) return;
    NativeLock guard(device);
    if (!NativeStoreHdr(&stream->hdr, type, size, data)) return;
    device->video_functions.pfnVideoProcessorSetStreamHDRMetaData(device->driver_device, native->handle, index,
            static_cast<D3DDDI_HDR_METADATA_TYPE>(type), size, data);
}

void STDMETHODCALLTYPE NativeContext::VideoProcessorGetStreamHDRMetaData(ID3D11VideoProcessor *processor, UINT index,
        DXGI_HDR_METADATA_TYPE *type, UINT size, void *data)
{
    NativeVideoProcessor *native = NativeVideoProcessorOf(processor, device);
    NativeVideoStreamState *stream = native ? native->Stream(index) : NULL;
    if (!stream) return;
    NativeLock guard(device);
    NativeLoadHdr(stream->hdr, type, size, data);
}
