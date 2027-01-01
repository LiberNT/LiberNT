/*
 * PROJECT:     LiberNT Windows Runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Discover audio and video codecs through Media Foundation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#define WIDL_using_Windows_Media_Core
#include "private.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <initguid.h>
#include "async_private.h"
#include <windows.media.core.h>

HRESULT async_operation_inspectable_create(const GUID *iid, IUnknown *invoker, IUnknown *param,
                                           async_operation_callback callback, IAsyncOperation_IInspectable **out);
HRESULT vector_hstring_create(IVector_HSTRING **out);
HRESULT vector_view_create(REFIID view_iid, REFIID iterable_iid, REFIID iterator_iid,
                           IInspectable **items, UINT32 count, void **out);

struct codec_factory
{
    IActivationFactory IActivationFactory_iface;
    ICodecSubtypesStatics ICodecSubtypesStatics_iface;
    LONG refs;
    const WCHAR *name;
};

struct codec_query
{
    ICodecQuery iface;
    LONG refs;
};

struct codec_info
{
    ICodecInfo iface;
    LONG refs;
    CodecKind kind;
    CodecCategory category;
    IVectorView_HSTRING *subtypes;
    HSTRING name;
    boolean trusted;
};

struct codec_request
{
    IUnknown iface;
    LONG refs;
    CodecKind kind;
    CodecCategory category;
    BOOL filtered;
    MFT_REGISTER_TYPE_INFO filter;
};

static ULONG addref(LONG *refs)
{
    LONG count = InterlockedIncrement(refs);
    assert(count > 1);
    return count;
}

static ULONG release(LONG *refs)
{
    LONG count = InterlockedDecrement(refs);
    assert(count >= 0);
    return count;
}

HRESULT get_iids(REFIID iid, ULONG *count, IID **iids)
{
    if (!count || !iids) return E_POINTER;
    *count = 0;
    *iids = CoTaskMemAlloc(sizeof(**iids));
    if (!*iids) return E_OUTOFMEMORY;
    **iids = *iid;
    *count = 1;
    return S_OK;
}

static HRESULT runtime_name(const WCHAR *name, HSTRING *out)
{
    if (!out) return E_POINTER;
    return WindowsCreateString(name, wcslen(name), out);
}

static HRESULT trust_level(TrustLevel *level)
{
    if (!level) return E_POINTER;
    *level = BaseTrust;
    return S_OK;
}

static HRESULT guid_string(REFGUID guid, HSTRING *out)
{
    WCHAR text[39];

    if (!out) return E_POINTER;
    if (!StringFromGUID2(guid, text, ARRAY_SIZE(text))) return E_FAIL;
    return WindowsCreateString(text, ARRAY_SIZE(text) - 1, out);
}

static HRESULT query_interface(IUnknown *iface, REFIID iid, REFIID object_iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IInspectable) &&
        !IsEqualIID(iid, &IID_IAgileObject) && !IsEqualIID(iid, object_iid))
        return E_NOINTERFACE;
    IUnknown_AddRef(iface);
    *out = iface;
    return S_OK;
}

static HRESULT WINAPI info_QueryInterface(ICodecInfo *iface, REFIID iid, void **out)
{
    return query_interface((IUnknown *)iface, iid, &IID_ICodecInfo, out);
}

static ULONG WINAPI info_AddRef(ICodecInfo *iface)
{
    return addref(&CONTAINING_RECORD(iface, struct codec_info, iface)->refs);
}

static ULONG WINAPI info_Release(ICodecInfo *iface)
{
    struct codec_info *info = CONTAINING_RECORD(iface, struct codec_info, iface);
    ULONG refs = release(&info->refs);

    if (!refs)
    {
        if (info->subtypes) IVectorView_HSTRING_Release(info->subtypes);
        WindowsDeleteString(info->name);
        free(info);
    }
    return refs;
}

static HRESULT WINAPI info_GetIids(ICodecInfo *iface, ULONG *count, IID **iids)
{
    return get_iids(&IID_ICodecInfo, count, iids);
}

static HRESULT WINAPI info_GetRuntimeClassName(ICodecInfo *iface, HSTRING *name)
{
    /* Windows 11 identifies the individual result with the iterator name. */
    return runtime_name(L"Windows.Foundation.Collections.IIterator`1<Windows.Media.Core.CodecInfo>", name);
}

static HRESULT WINAPI info_GetTrustLevel(ICodecInfo *iface, TrustLevel *level)
{
    return trust_level(level);
}

static HRESULT WINAPI info_get_Kind(ICodecInfo *iface, CodecKind *kind)
{
    if (!kind) return E_POINTER;
    *kind = CONTAINING_RECORD(iface, struct codec_info, iface)->kind;
    return S_OK;
}

static HRESULT WINAPI info_get_Category(ICodecInfo *iface, CodecCategory *category)
{
    if (!category) return E_POINTER;
    *category = CONTAINING_RECORD(iface, struct codec_info, iface)->category;
    return S_OK;
}

static HRESULT WINAPI info_get_Subtypes(ICodecInfo *iface, IVectorView_HSTRING **subtypes)
{
    struct codec_info *info = CONTAINING_RECORD(iface, struct codec_info, iface);

    if (!subtypes) return E_POINTER;
    assert(info->subtypes != NULL);
    IVectorView_HSTRING_AddRef(info->subtypes);
    *subtypes = info->subtypes;
    return S_OK;
}

static HRESULT WINAPI info_get_DisplayName(ICodecInfo *iface, HSTRING *name)
{
    if (!name) return E_POINTER;
    return WindowsDuplicateString(CONTAINING_RECORD(iface, struct codec_info, iface)->name, name);
}

static HRESULT WINAPI info_get_IsTrusted(ICodecInfo *iface, boolean *trusted)
{
    if (!trusted) return E_POINTER;
    *trusted = CONTAINING_RECORD(iface, struct codec_info, iface)->trusted;
    return S_OK;
}

static ICodecInfoVtbl info_vtbl =
{
    info_QueryInterface,
    info_AddRef,
    info_Release,
    info_GetIids,
    info_GetRuntimeClassName,
    info_GetTrustLevel,
    info_get_Kind,
    info_get_Category,
    info_get_Subtypes,
    info_get_DisplayName,
    info_get_IsTrusted
};

static HRESULT get_subtypes(const MFT_REGISTER_TYPE_INFO *types, UINT32 count, IVectorView_HSTRING **out)
{
    IVector_HSTRING *strings;
    UINT32 i;
    HRESULT hr;

    assert(!count || types);
    hr = vector_hstring_create(&strings);
    if (FAILED(hr)) return hr;
    for (i = 0; i < count; ++i)
    {
        HSTRING subtype;

        hr = guid_string(&types[i].guidSubtype, &subtype);
        if (FAILED(hr)) break;
        hr = IVector_HSTRING_Append(strings, subtype);
        WindowsDeleteString(subtype);
        if (FAILED(hr)) break;
    }
    if (SUCCEEDED(hr)) hr = IVector_HSTRING_GetView(strings, out);
    IVector_HSTRING_Release(strings);
    return hr;
}

static HRESULT read_registration(IMFActivate *activate, struct codec_info *info)
{
    BOOL decoder = info->category == CodecCategory_Decoder;
    const GUID *key = decoder ? &MFT_INPUT_TYPES_Attributes : &MFT_OUTPUT_TYPES_Attributes;
    MFT_REGISTER_TYPE_INFO *types = NULL;
    UINT32 length, size, count = 0;
    WCHAR *name = NULL;
    CLSID clsid;
    HRESULT hr;

    hr = IMFActivate_GetAllocatedString(activate, &MFT_FRIENDLY_NAME_Attribute, &name, &length);
    if (SUCCEEDED(hr))
    {
        hr = IMFActivate_GetAllocatedBlob(activate, key, (BYTE **)&types, &size);
        if (SUCCEEDED(hr))
        {
            if (size % sizeof(*types)) hr = MF_E_INVALIDTYPE;
            else count = size / sizeof(*types);
        }
    }
    if (hr == MF_E_ATTRIBUTENOTFOUND)
    {
        CoTaskMemFree(name);
        name = NULL;
        hr = IMFActivate_GetGUID(activate, &MFT_TRANSFORM_CLSID_Attribute, &clsid);
        if (SUCCEEDED(hr))
        {
            if (decoder) hr = MFTGetInfo(clsid, &name, &types, &count, NULL, NULL, NULL);
            else hr = MFTGetInfo(clsid, &name, NULL, NULL, &types, &count, NULL);
        }
    }
    if (SUCCEEDED(hr) && name) hr = runtime_name(name, &info->name);
    if (SUCCEEDED(hr)) hr = get_subtypes(types, count, &info->subtypes);
    CoTaskMemFree(types);
    CoTaskMemFree(name);
    return hr;
}

static HRESULT create_info(const struct codec_request *request, IMFActivate *activate, IInspectable **out)
{
    struct codec_info *info;
    UINT32 flags;
    HRESULT hr;

    hr = IMFActivate_GetUINT32(activate, &MF_TRANSFORM_FLAGS_Attribute, &flags);
    if (FAILED(hr)) return hr;
    info = calloc(1, sizeof(*info));
    if (!info) return E_OUTOFMEMORY;
    info->iface.lpVtbl = &info_vtbl;
    info->refs = 1;
    info->kind = request->kind;
    info->category = request->category;
    info->trusted = !(flags & MFT_ENUM_FLAG_UNTRUSTED_STOREMFT);
    hr = read_registration(activate, info);
    if (FAILED(hr)) info_Release(&info->iface);
    else *out = (IInspectable *)&info->iface;
    return hr;
}

static HRESULT WINAPI request_QueryInterface(IUnknown *iface, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown)) return E_NOINTERFACE;
    IUnknown_AddRef(iface);
    *out = iface;
    return S_OK;
}

static ULONG WINAPI request_AddRef(IUnknown *iface)
{
    return addref(&CONTAINING_RECORD(iface, struct codec_request, iface)->refs);
}

static ULONG WINAPI request_Release(IUnknown *iface)
{
    struct codec_request *request = CONTAINING_RECORD(iface, struct codec_request, iface);
    ULONG refs = release(&request->refs);

    if (!refs) free(request);
    return refs;
}

static IUnknownVtbl request_vtbl =
{
    request_QueryInterface,
    request_AddRef,
    request_Release
};

static HRESULT find_codecs(IUnknown *invoker, IUnknown *param, PROPVARIANT *result, BOOL async)
{
    const struct codec_request *request = CONTAINING_RECORD(param, struct codec_request, iface);
    const MFT_REGISTER_TYPE_INFO *input = NULL, *output = NULL;
    const GUID *category;
    const UINT32 flags = MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_HARDWARE |
                         MFT_ENUM_FLAG_SORTANDFILTER | MFT_ENUM_FLAG_UNTRUSTED_STOREMFT;
    IInspectable **items = NULL;
    IMFActivate **transforms;
    UINT32 count, i, used = 0;
    HRESULT hr;

    if (!async) return STATUS_PENDING;
    assert(request->kind == CodecKind_Video || request->kind == CodecKind_Audio);
    assert(request->category == CodecCategory_Decoder || request->category == CodecCategory_Encoder);
    if (request->category == CodecCategory_Decoder)
    {
        category = request->kind == CodecKind_Video ? &MFT_CATEGORY_VIDEO_DECODER : &MFT_CATEGORY_AUDIO_DECODER;
        if (request->filtered) input = &request->filter;
    }
    else
    {
        category = request->kind == CodecKind_Video ? &MFT_CATEGORY_VIDEO_ENCODER : &MFT_CATEGORY_AUDIO_ENCODER;
        if (request->filtered) output = &request->filter;
    }

    hr = MFTEnumEx(*category, flags, input, output, &transforms, &count);
    if (FAILED(hr)) return hr;
    if (count)
    {
        items = (IInspectable **)calloc(count, sizeof(*items));
        if (!items) hr = E_OUTOFMEMORY;
    }
    while (SUCCEEDED(hr) && used < count)
    {
        hr = create_info(request, transforms[used], &items[used]);
        if (SUCCEEDED(hr)) ++used;
    }
    if (SUCCEEDED(hr))
    {
        assert(used == count);
        hr = vector_view_create(&IID_IVectorView_CodecInfo, &IID_IIterable_CodecInfo, &IID_IIterator_CodecInfo,
                                items, used, (void **)&result->punkVal);
        if (SUCCEEDED(hr)) result->vt = VT_UNKNOWN;
    }
    for (i = 0; i < used; ++i) IInspectable_Release(items[i]);
    free((void *)items);
    for (i = 0; i < count; ++i) IMFActivate_Release(transforms[i]);
    CoTaskMemFree((void *)transforms);
    return hr;
}

static HRESULT parse_subtype(CodecKind kind, HSTRING subtype, GUID *guid)
{
    static const struct
    {
        CodecKind kind;
        const WCHAR *name;
        const GUID *guid;
    } names[] =
    {
        { CodecKind_Audio, L"AAC", &MFAudioFormat_AAC },
        { CodecKind_Audio, L"AC3", &MFAudioFormat_Dolby_AC3 },
        { CodecKind_Audio, L"AMRNB", &MFAudioFormat_AMR_NB },
        { CodecKind_Audio, L"AMRWB", &MFAudioFormat_AMR_WB },
        { CodecKind_Audio, L"DTS", &MFAudioFormat_DTS },
        { CodecKind_Audio, L"Float", &MFAudioFormat_Float },
        { CodecKind_Audio, L"MP3", &MFAudioFormat_MP3 },
        { CodecKind_Audio, L"PCM", &MFAudioFormat_PCM },
        { CodecKind_Video, L"H264ES", &MFVideoFormat_H264_ES },
        { CodecKind_Video, L"HEVCES", &MFVideoFormat_HEVC_ES },
        { CodecKind_Video, L"MPEG1", &MFVideoFormat_MPG1 },
        { CodecKind_Video, L"MPEG2", &MFVideoFormat_MPEG2 },
        { CodecKind_Video, L"VP8", &MFVideoFormat_VP80 },
        { CodecKind_Video, L"VP9", &MFVideoFormat_VP90 }
    };
    UINT32 i, length;
    const WCHAR *text = WindowsGetStringRawBuffer(subtype, &length);
    WCHAR buffer[39];

    if (length == 4)
    {
        *guid = MFVideoFormat_Base;
        guid->Data1 = MAKEFOURCC(text[0], text[1], text[2], text[3]);
        return S_OK;
    }
    for (i = 0; i < ARRAY_SIZE(names); ++i)
    {
        if (names[i].kind == kind && length == wcslen(names[i].name) && !wcsnicmp(text, names[i].name, length))
        {
            *guid = *names[i].guid;
            return S_OK;
        }
    }

    while (length && iswspace(*text))
    {
        ++text;
        --length;
    }
    while (length && iswspace(text[length - 1])) --length;
    if (length == 38 && text[0] == '{' && text[37] == '}')
    {
        ++text;
        length -= 2;
    }
    if (length != 36 && length != 32) return E_INVALIDARG;
    buffer[0] = '{';
    for (i = 1; i <= 36; ++i)
    {
        if (i == 9 || i == 14 || i == 19 || i == 24)
        {
            if (length == 36 && *text++ != '-') return E_INVALIDARG;
            buffer[i] = '-';
        }
        else buffer[i] = *text++;
    }
    buffer[37] = '}';
    buffer[38] = 0;
    return SUCCEEDED(IIDFromString(buffer, guid)) ? S_OK : E_INVALIDARG;
}

static HRESULT WINAPI query_QueryInterface(ICodecQuery *iface, REFIID iid, void **out)
{
    return query_interface((IUnknown *)iface, iid, &IID_ICodecQuery, out);
}

static ULONG WINAPI query_AddRef(ICodecQuery *iface)
{
    return addref(&CONTAINING_RECORD(iface, struct codec_query, iface)->refs);
}

static ULONG WINAPI query_Release(ICodecQuery *iface)
{
    struct codec_query *query = CONTAINING_RECORD(iface, struct codec_query, iface);
    ULONG refs = release(&query->refs);

    if (!refs) free(query);
    return refs;
}

static HRESULT WINAPI query_GetIids(ICodecQuery *iface, ULONG *count, IID **iids)
{
    return get_iids(&IID_ICodecQuery, count, iids);
}

static HRESULT WINAPI query_GetRuntimeClassName(ICodecQuery *iface, HSTRING *name)
{
    return runtime_name(RuntimeClass_Windows_Media_Core_CodecQuery, name);
}

static HRESULT WINAPI query_GetTrustLevel(ICodecQuery *iface, TrustLevel *level)
{
    return trust_level(level);
}

static HRESULT WINAPI query_FindAllAsync(ICodecQuery *iface, CodecKind kind, CodecCategory category,
                                         HSTRING subtype, IAsyncOperation_IVectorView_CodecInfo **out)
{
    struct codec_request *request;
    HRESULT hr = S_OK;

    if (!out) return E_POINTER;
    *out = NULL;
    if (kind != CodecKind_Audio && kind != CodecKind_Video) return E_INVALIDARG;
    if (category != CodecCategory_Encoder && category != CodecCategory_Decoder) return E_INVALIDARG;
    request = calloc(1, sizeof(*request));
    if (!request) return E_OUTOFMEMORY;
    request->iface.lpVtbl = &request_vtbl;
    request->refs = 1;
    request->kind = kind;
    request->category = category;
    request->filtered = WindowsGetStringLen(subtype) != 0;
    if (request->filtered)
    {
        request->filter.guidMajorType = kind == CodecKind_Video ? MFMediaType_Video : MFMediaType_Audio;
        hr = parse_subtype(kind, subtype, &request->filter.guidSubtype);
    }
    if (SUCCEEDED(hr))
        hr = async_operation_inspectable_create(&IID_IAsyncOperation_IVectorView_CodecInfo, NULL, &request->iface,
                                                find_codecs, (IAsyncOperation_IInspectable **)out);
    request_Release(&request->iface);
    return hr;
}

static ICodecQueryVtbl query_vtbl =
{
    query_QueryInterface,
    query_AddRef,
    query_Release,
    query_GetIids,
    query_GetRuntimeClassName,
    query_GetTrustLevel,
    query_FindAllAsync
};

static struct codec_factory subtypes_factory;

static HRESULT WINAPI factory_QueryInterface(IActivationFactory *iface, REFIID iid, void **out)
{
    struct codec_factory *factory = CONTAINING_RECORD(iface, struct codec_factory, IActivationFactory_iface);

    if (!out) return E_POINTER;
    if (factory == &subtypes_factory && IsEqualIID(iid, &IID_ICodecSubtypesStatics))
    {
        *out = &factory->ICodecSubtypesStatics_iface;
        IActivationFactory_AddRef(iface);
        return S_OK;
    }
    return query_interface((IUnknown *)iface, iid, &IID_IActivationFactory, out);
}

static ULONG WINAPI factory_AddRef(IActivationFactory *iface)
{
    return addref(&CONTAINING_RECORD(iface, struct codec_factory, IActivationFactory_iface)->refs);
}

static ULONG WINAPI factory_Release(IActivationFactory *iface)
{
    ULONG refs = release(&CONTAINING_RECORD(iface, struct codec_factory, IActivationFactory_iface)->refs);
    assert(refs > 0);
    return refs;
}

static HRESULT WINAPI factory_GetIids(IActivationFactory *iface, ULONG *count, IID **iids)
{
    if (iface != &subtypes_factory.IActivationFactory_iface) return get_iids(&IID_IActivationFactory, count, iids);
    if (!count || !iids) return E_POINTER;
    *count = 0;
    *iids = CoTaskMemAlloc(2 * sizeof(**iids));
    if (!*iids) return E_OUTOFMEMORY;
    (*iids)[0] = IID_IActivationFactory;
    (*iids)[1] = IID_ICodecSubtypesStatics;
    *count = 2;
    return S_OK;
}

static HRESULT WINAPI factory_GetRuntimeClassName(IActivationFactory *iface, HSTRING *name)
{
    return runtime_name(CONTAINING_RECORD(iface, struct codec_factory, IActivationFactory_iface)->name, name);
}

static HRESULT WINAPI factory_GetTrustLevel(IActivationFactory *iface, TrustLevel *level)
{
    return trust_level(level);
}

static HRESULT WINAPI factory_ActivateInstance(IActivationFactory *iface, IInspectable **instance)
{
    struct codec_query *query;

    if (!instance) return E_POINTER;
    *instance = NULL;
    if (iface == &subtypes_factory.IActivationFactory_iface) return E_NOTIMPL;
    query = calloc(1, sizeof(*query));
    if (!query) return E_OUTOFMEMORY;
    query->iface.lpVtbl = &query_vtbl;
    query->refs = 1;
    *instance = (IInspectable *)&query->iface;
    return S_OK;
}

static IActivationFactoryVtbl factory_vtbl =
{
    factory_QueryInterface,
    factory_AddRef,
    factory_Release,
    factory_GetIids,
    factory_GetRuntimeClassName,
    factory_GetTrustLevel,
    factory_ActivateInstance
};

DEFINE_IINSPECTABLE(subtypes, ICodecSubtypesStatics, struct codec_factory, IActivationFactory_iface)

#define CODEC_FORMATS(X) \
    X(VideoFormatDV25, MFVideoFormat_DV25) \
    X(VideoFormatDV50, MFVideoFormat_DV50) \
    X(VideoFormatDvc, MFVideoFormat_DVC) \
    X(VideoFormatDvh1, MFVideoFormat_DVH1) \
    X(VideoFormatDvhD, MFVideoFormat_DVHD) \
    X(VideoFormatDvsd, MFVideoFormat_DVSD) \
    X(VideoFormatDvsl, MFVideoFormat_DVSL) \
    X(VideoFormatH263, MFVideoFormat_H263) \
    X(VideoFormatH264, MFVideoFormat_H264) \
    X(VideoFormatH265, MFVideoFormat_H265) \
    X(VideoFormatH264ES, MFVideoFormat_H264_ES) \
    X(VideoFormatHevc, MFVideoFormat_HEVC) \
    X(VideoFormatHevcES, MFVideoFormat_HEVC_ES) \
    X(VideoFormatM4S2, MFVideoFormat_M4S2) \
    X(VideoFormatMjpg, MFVideoFormat_MJPG) \
    X(VideoFormatMP43, MFVideoFormat_MP43) \
    X(VideoFormatMP4S, MFVideoFormat_MP4S) \
    X(VideoFormatMP4V, MFVideoFormat_MP4V) \
    X(VideoFormatMpeg2, MFVideoFormat_MPEG2) \
    X(VideoFormatVP80, MFVideoFormat_VP80) \
    X(VideoFormatVP90, MFVideoFormat_VP90) \
    X(VideoFormatMpg1, MFVideoFormat_MPG1) \
    X(VideoFormatMss1, MFVideoFormat_MSS1) \
    X(VideoFormatMss2, MFVideoFormat_MSS2) \
    X(VideoFormatWmv1, MFVideoFormat_WMV1) \
    X(VideoFormatWmv2, MFVideoFormat_WMV2) \
    X(VideoFormatWmv3, MFVideoFormat_WMV3) \
    X(VideoFormatWvc1, MFVideoFormat_WVC1) \
    X(VideoFormat420O, MFVideoFormat_420O) \
    X(AudioFormatAac, MFAudioFormat_AAC) \
    X(AudioFormatAdts, MFAudioFormat_ADTS) \
    X(AudioFormatAlac, MFAudioFormat_ALAC) \
    X(AudioFormatAmrNB, MFAudioFormat_AMR_NB) \
    X(AudioFormatAmrWB, MFAudioFormat_AMR_WB) \
    X(AudioFormatAmrWP, MFAudioFormat_AMR_WP) \
    X(AudioFormatDolbyAC3, MFAudioFormat_Dolby_AC3) \
    X(AudioFormatDolbyAC3Spdif, MFAudioFormat_Dolby_AC3_SPDIF) \
    X(AudioFormatDolbyDDPlus, MFAudioFormat_Dolby_DDPlus) \
    X(AudioFormatDrm, MFAudioFormat_DRM) \
    X(AudioFormatDts, MFAudioFormat_DTS) \
    X(AudioFormatFlac, MFAudioFormat_FLAC) \
    X(AudioFormatFloat, MFAudioFormat_Float) \
    X(AudioFormatMP3, MFAudioFormat_MP3) \
    X(AudioFormatMPeg, MFAudioFormat_MPEG) \
    X(AudioFormatMsp1, MFAudioFormat_MSP1) \
    X(AudioFormatOpus, MFAudioFormat_Opus) \
    X(AudioFormatPcm, MFAudioFormat_PCM) \
    X(AudioFormatWmaSpdif, MFAudioFormat_WMASPDIF) \
    X(AudioFormatWMAudioLossless, MFAudioFormat_WMAudio_Lossless) \
    X(AudioFormatWMAudioV8, MFAudioFormat_WMAudioV8) \
    X(AudioFormatWMAudioV9, MFAudioFormat_WMAudioV9)

#define DEFINE_FORMAT(name, guid) \
    static HRESULT WINAPI subtypes_get_##name(ICodecSubtypesStatics *iface, HSTRING *out) \
    { \
        return guid_string(&guid, out); \
    }

CODEC_FORMATS(DEFINE_FORMAT)
#undef DEFINE_FORMAT

static ICodecSubtypesStaticsVtbl subtypes_vtbl =
{
    subtypes_QueryInterface,
    subtypes_AddRef,
    subtypes_Release,
    subtypes_GetIids,
    subtypes_GetRuntimeClassName,
    subtypes_GetTrustLevel,
#define FORMAT_ENTRY(name, guid) subtypes_get_##name,
    CODEC_FORMATS(FORMAT_ENTRY)
#undef FORMAT_ENTRY
};
#undef CODEC_FORMATS

static struct codec_factory subtypes_factory =
{
    { &factory_vtbl }, { &subtypes_vtbl }, 1, RuntimeClass_Windows_Media_Core_CodecSubtypes
};

static struct codec_factory query_factory =
{
    { &factory_vtbl }, { NULL }, 1, RuntimeClass_Windows_Media_Core_CodecQuery
};

HRESULT codec_get_factory(const WCHAR *name, IActivationFactory **factory)
{
    if (!wcscmp(name, query_factory.name)) *factory = &query_factory.IActivationFactory_iface;
    else if (!wcscmp(name, subtypes_factory.name)) *factory = &subtypes_factory.IActivationFactory_iface;
    else return CLASS_E_CLASSNOTAVAILABLE;
    IActivationFactory_AddRef(*factory);
    return S_OK;
}
