/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows.Media.Core codec discovery and runtime metadata
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "winrt_apitest.h"
#include <rometadataresolution.h>
#include <corhdr.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <initguid.h>
#define WIDL_using_Windows_Media_Core
#include <windows.media.core.h>

typedef IAsyncOperation_IVectorView_CodecInfo Operation;
typedef IAsyncOperationCompletedHandler_IVectorView_CodecInfo Handler;

struct completion
{
    Handler iface;
    LONG refs;
    HANDLE event;
    Operation *operation;
    AsyncStatus status;
};

static ULONG WINAPI handler_addref(Handler *iface)
{
    struct completion *handler = CONTAINING_RECORD(iface, struct completion, iface);
    return InterlockedIncrement(&handler->refs);
}

static ULONG WINAPI handler_release(Handler *iface)
{
    struct completion *handler = CONTAINING_RECORD(iface, struct completion, iface);
    ULONG refs = InterlockedDecrement(&handler->refs);

    if (!refs)
    {
        CloseHandle(handler->event);
        free(handler);
    }
    return refs;
}

static HRESULT WINAPI handler_query(Handler *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAgileObject) &&
        !IsEqualIID(iid, &IID_IAsyncOperationCompletedHandler_IVectorView_CodecInfo))
        return E_NOINTERFACE;
    *out = iface;
    handler_addref(iface);
    return S_OK;
}

static HRESULT WINAPI handler_invoke(Handler *iface, Operation *operation, AsyncStatus status)
{
    struct completion *handler = CONTAINING_RECORD(iface, struct completion, iface);

    handler->operation = operation;
    handler->status = status;
    SetEvent(handler->event);
    return S_OK;
}

static IAsyncOperationCompletedHandler_IVectorView_CodecInfoVtbl handler_vtbl =
{
    handler_query,
    handler_addref,
    handler_release,
    handler_invoke
};

static void check_iids(void)
{
    static const struct
    {
        const IID *iid;
        const WCHAR *text;
    } ids[] =
    {
        { &IID_ICodecQuery, L"{222A953A-AF61-4E04-808A-A4634E2F3AC4}" },
        { &IID_ICodecInfo, L"{51E89F85-EA97-499C-86AC-4CE5E73F3A42}" },
        { &IID_ICodecSubtypesStatics, L"{A66AC4F2-888B-4224-8CF6-2A8D4EB02382}" },
        { &IID_IIterable_CodecInfo, L"{552F7709-3BC3-59FB-93E6-1EBD28D3C008}" },
        { &IID_IIterator_CodecInfo, L"{D4141D5B-23F6-564B-B85C-5D4609F81863}" },
        { &IID_IVectorView_CodecInfo, L"{1FD24A93-C3DA-513D-B216-0C4C7F412B88}" },
        { &IID_IAsyncOperation_IVectorView_CodecInfo, L"{C1C59EFC-71DF-5534-B03F-E18A8FBE78BB}" },
        { &IID_IAsyncOperationCompletedHandler_IVectorView_CodecInfo, L"{58BF2D7C-AE9B-5F1B-8B66-5FF1BBB1029A}" }
    };
    WCHAR actual[39];
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(ids); ++i)
    {
        StringFromGUID2(ids[i].iid, actual, ARRAYSIZE(actual));
        ok(!wcscmp(actual, ids[i].text), "IID %ls expected %ls\n", actual, ids[i].text);
    }
}

static void check_metadata(const WCHAR *name, const WCHAR *attribute)
{
    HSTRING string = CreateHString(name);
    IMetaDataImport2 *scope = NULL;
    mdTypeDef type;
    const BYTE *data;
    ULONG size = 0, version = 0;
    HRESULT hr;

    hr = RoGetMetaDataFile(string, NULL, NULL, &scope, &type);
    WindowsDeleteString(string);
    ok(hr == S_OK && scope, "Opening %ls returned %#lx\n", name, hr);
    if (!scope) return;
    hr = IMetaDataImport2_GetCustomAttributeByName(scope, type, L"Windows.Foundation.Metadata.ContractVersionAttribute", &data, &size);
    if (hr == S_OK && size >= 9) memcpy(&version, data + size - 6, sizeof(version));
    ok(version == 0x40000, "%ls contract returned %#lx, version %#lx\n", name, hr, version);
    if (!wcscmp(name, L"Windows.Media.Core.ICodecQuery"))
    {
        mdMethodDef method;
        const COR_SIGNATURE *sig;
        hr = IMetaDataImport2_FindMethod(scope, type, L"FindAllAsync", NULL, 0, &method);
        ok_hr(hr, S_OK);
        if (hr == S_OK)
        {
            hr = IMetaDataImport2_GetMethodProps(scope, method, NULL, NULL, 0, NULL, NULL, &sig, &size, NULL, NULL);
            ok(hr == S_OK && size > 4 && sig[0] == IMAGE_CEE_CS_CALLCONV_HASTHIS && sig[1] == 3 &&
               sig[2] == ELEMENT_TYPE_GENERICINST && sig[3] == ELEMENT_TYPE_CLASS, "FindAllAsync signature %#lx, size %lu\n", hr, size);
        }
    }
    if (attribute)
    {
        hr = IMetaDataImport2_GetCustomAttributeByName(scope, type, attribute, &data, &size);
        ok(hr == S_OK && size >= 2 && data[0] == 1 && data[1] == 0, "%ls attribute %ls returned %#lx\n", name, attribute, hr);
    }
    IMetaDataImport2_Release(scope);
}

static HMODULE media;

static HRESULT get_factory(const WCHAR *name, IActivationFactory **factory)
{
    HRESULT hr = GetFactory(name, &IID_IActivationFactory, (void **)factory);
    HRESULT (WINAPI *get)(HSTRING, IActivationFactory **);
    HSTRING class_name;
    HKEY key;

    if (hr == REGDB_E_CLASSNOTREG && !RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\MiniNT", 0, KEY_READ, &key))
    {
        RegCloseKey(key);
        if (!media) media = LoadLibraryW(L"Windows.Media.dll");
        get = media ? (void *)GetProcAddress(media, "DllGetActivationFactory") : NULL;
        if (get)
        {
            class_name = CreateHString(name);
            hr = get(class_name, factory);
            WindowsDeleteString(class_name);
        }
    }
    ok(hr == S_OK, "Factory for %ls returned %#lx\n", name, hr);
    return hr;
}

static void check_subtypes(void)
{
    IActivationFactory *factory;
    ICodecSubtypesStatics *statics;
    HSTRING value;
    WCHAR expected[39];
    HRESULT hr;

    if (FAILED(get_factory(RuntimeClass_Windows_Media_Core_CodecSubtypes, &factory))) return;
    hr = IActivationFactory_QueryInterface(factory, &IID_ICodecSubtypesStatics, (void **)&statics);
    IActivationFactory_Release(factory);
    ok(hr == S_OK, "ICodecSubtypesStatics returned %#lx\n", hr);
    if (FAILED(hr)) return;
#define TEST_FORMAT(name, format) \
    value = NULL; \
    StringFromGUID2(&format, expected, ARRAYSIZE(expected)); \
    hr = ICodecSubtypesStatics_get_##name(statics, &value); \
    ok(hr == S_OK, #name " returned %#lx\n", hr); \
    ok_hstring(value, expected)

    TEST_FORMAT(VideoFormatDV25, MFVideoFormat_DV25);
    TEST_FORMAT(VideoFormatDV50, MFVideoFormat_DV50);
    TEST_FORMAT(VideoFormatDvc, MFVideoFormat_DVC);
    TEST_FORMAT(VideoFormatDvh1, MFVideoFormat_DVH1);
    TEST_FORMAT(VideoFormatDvhD, MFVideoFormat_DVHD);
    TEST_FORMAT(VideoFormatDvsd, MFVideoFormat_DVSD);
    TEST_FORMAT(VideoFormatDvsl, MFVideoFormat_DVSL);
    TEST_FORMAT(VideoFormatH263, MFVideoFormat_H263);
    TEST_FORMAT(VideoFormatH264, MFVideoFormat_H264);
    TEST_FORMAT(VideoFormatH265, MFVideoFormat_H265);
    TEST_FORMAT(VideoFormatH264ES, MFVideoFormat_H264_ES);
    TEST_FORMAT(VideoFormatHevc, MFVideoFormat_HEVC);
    TEST_FORMAT(VideoFormatHevcES, MFVideoFormat_HEVC_ES);
    TEST_FORMAT(VideoFormatM4S2, MFVideoFormat_M4S2);
    TEST_FORMAT(VideoFormatMjpg, MFVideoFormat_MJPG);
    TEST_FORMAT(VideoFormatMP43, MFVideoFormat_MP43);
    TEST_FORMAT(VideoFormatMP4S, MFVideoFormat_MP4S);
    TEST_FORMAT(VideoFormatMP4V, MFVideoFormat_MP4V);
    TEST_FORMAT(VideoFormatMpeg2, MFVideoFormat_MPEG2);
    TEST_FORMAT(VideoFormatVP80, MFVideoFormat_VP80);
    TEST_FORMAT(VideoFormatVP90, MFVideoFormat_VP90);
    TEST_FORMAT(VideoFormatMpg1, MFVideoFormat_MPG1);
    TEST_FORMAT(VideoFormatMss1, MFVideoFormat_MSS1);
    TEST_FORMAT(VideoFormatMss2, MFVideoFormat_MSS2);
    TEST_FORMAT(VideoFormatWmv1, MFVideoFormat_WMV1);
    TEST_FORMAT(VideoFormatWmv2, MFVideoFormat_WMV2);
    TEST_FORMAT(VideoFormatWmv3, MFVideoFormat_WMV3);
    TEST_FORMAT(VideoFormatWvc1, MFVideoFormat_WVC1);
    TEST_FORMAT(VideoFormat420O, MFVideoFormat_420O);
    TEST_FORMAT(AudioFormatAac, MFAudioFormat_AAC);
    TEST_FORMAT(AudioFormatAdts, MFAudioFormat_ADTS);
    TEST_FORMAT(AudioFormatAlac, MFAudioFormat_ALAC);
    TEST_FORMAT(AudioFormatAmrNB, MFAudioFormat_AMR_NB);
    TEST_FORMAT(AudioFormatAmrWB, MFAudioFormat_AMR_WB);
    TEST_FORMAT(AudioFormatAmrWP, MFAudioFormat_AMR_WP);
    TEST_FORMAT(AudioFormatDolbyAC3, MFAudioFormat_Dolby_AC3);
    TEST_FORMAT(AudioFormatDolbyAC3Spdif, MFAudioFormat_Dolby_AC3_SPDIF);
    TEST_FORMAT(AudioFormatDolbyDDPlus, MFAudioFormat_Dolby_DDPlus);
    TEST_FORMAT(AudioFormatDrm, MFAudioFormat_DRM);
    TEST_FORMAT(AudioFormatDts, MFAudioFormat_DTS);
    TEST_FORMAT(AudioFormatFlac, MFAudioFormat_FLAC);
    TEST_FORMAT(AudioFormatFloat, MFAudioFormat_Float);
    TEST_FORMAT(AudioFormatMP3, MFAudioFormat_MP3);
    TEST_FORMAT(AudioFormatMPeg, MFAudioFormat_MPEG);
    TEST_FORMAT(AudioFormatMsp1, MFAudioFormat_MSP1);
    TEST_FORMAT(AudioFormatOpus, MFAudioFormat_Opus);
    TEST_FORMAT(AudioFormatPcm, MFAudioFormat_PCM);
    TEST_FORMAT(AudioFormatWmaSpdif, MFAudioFormat_WMASPDIF);
    TEST_FORMAT(AudioFormatWMAudioLossless, MFAudioFormat_WMAudio_Lossless);
    TEST_FORMAT(AudioFormatWMAudioV8, MFAudioFormat_WMAudioV8);
    TEST_FORMAT(AudioFormatWMAudioV9, MFAudioFormat_WMAudioV9);
#undef TEST_FORMAT
    ICodecSubtypesStatics_Release(statics);
}

static void check_item(ICodecInfo *item, IMFActivate *transform, CodecKind kind, CodecCategory category)
{
    CLSID clsid;
    MFT_REGISTER_TYPE_INFO *types = NULL;
    UINT32 i, type_count = 0, count = 0, flags = 0;
    IVectorView_HSTRING *subtypes = NULL;
    CodecKind actual_kind = kind == CodecKind_Video ? CodecKind_Audio : CodecKind_Video;
    CodecCategory actual_category = category == CodecCategory_Decoder ? CodecCategory_Encoder : CodecCategory_Decoder;
    WCHAR *name = NULL, expected[39];
    HSTRING value = NULL;
    boolean trusted = 2;
    ICodecInfo *other = NULL;
    HRESULT hr;
    ULONG refs, remaining;

    hr = ICodecInfo_QueryInterface(item, &IID_ICodecInfo, (void **)&other);
    ok(hr == S_OK && other == item, "ICodecInfo returned %#lx, %p vs %p\n", hr, other, item);
    if (other) ICodecInfo_Release(other);
    refs = ICodecInfo_AddRef(item);
    remaining = ICodecInfo_Release(item);
    ok(refs >= 2 && remaining == refs - 1, "CodecInfo refs %lu -> %lu\n", refs, remaining);
    hr = ICodecInfo_get_Kind(item, &actual_kind);
    ok(hr == S_OK && actual_kind == kind, "Kind %#lx %d expected %d\n", hr, actual_kind, kind);
    hr = ICodecInfo_get_Category(item, &actual_category);
    ok(hr == S_OK && actual_category == category, "Category %#lx %d expected %d\n", hr, actual_category, category);
    hr = IMFActivate_GetUINT32(transform, &MF_TRANSFORM_FLAGS_Attribute, &flags);
    ok_hr(hr, S_OK);
    hr = ICodecInfo_get_IsTrusted(item, &trusted);
    ok(hr == S_OK && trusted == !(flags & MFT_ENUM_FLAG_UNTRUSTED_STOREMFT), "IsTrusted %#lx %u flags %#x\n", hr, trusted, flags);
    hr = ICodecInfo_GetRuntimeClassName(item, &value);
    ok_hr(hr, S_OK);
    ok_hstring(value, L"Windows.Foundation.Collections.IIterator`1<Windows.Media.Core.CodecInfo>");
    value = NULL;
    hr = IMFActivate_GetGUID(transform, &MFT_TRANSFORM_CLSID_Attribute, &clsid);
    ok_hr(hr, S_OK);
    if (FAILED(hr)) return;
    if (category == CodecCategory_Decoder)
        hr = MFTGetInfo(clsid, &name, &types, &type_count, NULL, NULL, NULL);
    else
        hr = MFTGetInfo(clsid, &name, NULL, NULL, &types, &type_count, NULL);
    ok_hr(hr, S_OK);
    hr = ICodecInfo_get_DisplayName(item, &value);
    ok(hr == S_OK && WindowsGetStringLen(value) == (name ? wcslen(name) : 0), "DisplayName returned %#lx for %s\n", hr, wine_dbgstr_w(name));
    ok_hstring(value, name ? name : L"");
    CoTaskMemFree(name);
    hr = ICodecInfo_get_Subtypes(item, &subtypes);
    ok(hr == S_OK && subtypes, "Subtypes returned %#lx\n", hr);
    if (subtypes)
    {
        hr = IVectorView_HSTRING_get_Size(subtypes, &count);
        ok(hr == S_OK && count == type_count, "Subtype count %#lx %u vs %u\n", hr, count, type_count);
        for (i = 0; types && i < count && i < type_count; ++i)
        {
            StringFromGUID2(&types[i].guidSubtype, expected, ARRAYSIZE(expected));
            value = NULL;
            hr = IVectorView_HSTRING_GetAt(subtypes, i, &value);
            ok_hr(hr, S_OK);
            ok_hstring(value, expected);
        }
        IVectorView_HSTRING_Release(subtypes);
    }
    CoTaskMemFree(types);
}

static void check_view(IVectorView_CodecInfo *view, CodecKind kind, CodecCategory category, const GUID *subtype)
{
    static const GUID *const categories[2][2] =
    {
        { &MFT_CATEGORY_AUDIO_ENCODER, &MFT_CATEGORY_AUDIO_DECODER },
        { &MFT_CATEGORY_VIDEO_ENCODER, &MFT_CATEGORY_VIDEO_DECODER }
    };
    UINT32 flags = MFT_ENUM_FLAG_SYNCMFT | MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_HARDWARE |
                   MFT_ENUM_FLAG_SORTANDFILTER | MFT_ENUM_FLAG_UNTRUSTED_STOREMFT;
    MFT_REGISTER_TYPE_INFO type, *filter = NULL;
    IMFActivate **transforms = NULL;
    IIterable_CodecInfo *iterable = NULL;
    IIterator_CodecInfo *iterator = NULL;
    ICodecInfo *item = NULL, *items[2] = {NULL};
    UINT32 i, count = 0, expected = 0, got = 99, index = 99;
    boolean found = TRUE;
    HRESULT hr;

    if (subtype)
    {
        type.guidMajorType = kind == CodecKind_Video ? MFMediaType_Video : MFMediaType_Audio;
        type.guidSubtype = *subtype;
        filter = &type;
    }
    hr = MFTEnumEx(*categories[kind][category], flags, category == CodecCategory_Decoder ? filter : NULL,
                   category == CodecCategory_Encoder ? filter : NULL, &transforms, &expected);
    ok_hr(hr, S_OK);
    if (FAILED(hr)) return;
    hr = IVectorView_CodecInfo_get_Size(view, &count);
    ok(hr == S_OK && count == expected, "Size %#lx %u, MFTEnumEx %u\n", hr, count, expected);
    if (subtype == &MFVideoFormat_H264 && category == CodecCategory_Decoder)
        trace("H264 decoders %u, MFTEnumEx %u\n", count, expected);
    hr = IVectorView_CodecInfo_GetAt(view, count, &item);
    ok(hr == E_BOUNDS && !item, "GetAt(end) %#lx %p\n", hr, item);
    hr = IVectorView_CodecInfo_IndexOf(view, NULL, &index, &found);
    ok(hr == S_OK && !found && !index, "IndexOf(NULL) %#lx %u %u\n", hr, found, index);
    hr = IVectorView_CodecInfo_GetMany(view, count, 1, items, &got);
    ok(hr == S_OK && !got, "GetMany(end) %#lx %u\n", hr, got);
    got = 99;
    hr = IVectorView_CodecInfo_GetMany(view, count + 1, 1, items, &got);
    ok(hr == E_BOUNDS && !got, "GetMany past end %#lx %u\n", hr, got);
    hr = IVectorView_CodecInfo_QueryInterface(view, &IID_IIterable_CodecInfo, (void **)&iterable);
    ok_hr(hr, S_OK);
    if (iterable)
    {
        hr = IIterable_CodecInfo_First(iterable, &iterator);
        ok_hr(hr, S_OK);
        IIterable_CodecInfo_Release(iterable);
    }
    for (i = 0; i < count && i < expected; ++i)
    {
        hr = IVectorView_CodecInfo_GetAt(view, i, &item);
        ok(hr == S_OK && item, "GetAt(%u) %#lx %p\n", i, hr, item);
        if (FAILED(hr) || !item) break;
        hr = IVectorView_CodecInfo_IndexOf(view, item, &index, &found);
        ok(hr == S_OK && found && index == i, "IndexOf(%u) %#lx %u %u\n", i, hr, found, index);
        got = 0;
        hr = IVectorView_CodecInfo_GetMany(view, i, ARRAYSIZE(items), items, &got);
        ok(hr == S_OK && got == min(2, count - i) && items[0] == item, "GetMany(%u) %#lx %u\n", i, hr, got);
        while (got && got <= ARRAYSIZE(items))
        {
            --got;
            if (items[got]) ICodecInfo_Release(items[got]);
        }
        if (iterator)
        {
            ICodecInfo *current = NULL;
            hr = IIterator_CodecInfo_get_Current(iterator, &current);
            ok(hr == S_OK && current == item, "Current(%u) %#lx %p\n", i, hr, current);
            if (current) ICodecInfo_Release(current);
            hr = IIterator_CodecInfo_MoveNext(iterator, &found);
            ok(hr == S_OK && found == (i + 1 < count), "MoveNext(%u) %#lx %u\n", i, hr, found);
        }
        check_item(item, transforms[i], kind, category);
        ICodecInfo_Release(item);
    }
    if (iterator) IIterator_CodecInfo_Release(iterator);
    for (i = 0; i < expected; ++i) IMFActivate_Release(transforms[i]);
    CoTaskMemFree((void *)transforms);
}

static void check_operation(Operation *operation, CodecKind kind, CodecCategory category, const GUID *subtype)
{
    struct completion *handler = calloc(1, sizeof(*handler));
    IVectorView_CodecInfo *view = NULL, *same = NULL;
    Operation *other = NULL;
    IAsyncInfo *info = NULL;
    AsyncStatus status = Started;
    HRESULT hr, error = E_FAIL;
    UINT32 id = 0;

    ok(handler != NULL, "Cannot allocate handler\n");
    if (!handler) return;
    handler->iface.lpVtbl = &handler_vtbl;
    handler->refs = 1;
    handler->event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(handler->event != NULL, "Cannot create completion event\n");
    if (!handler->event)
    {
        free(handler);
        return;
    }
    hr = operation->lpVtbl->QueryInterface(operation, &IID_IAsyncOperation_IVectorView_CodecInfo, (void **)&other);
    ok(hr == S_OK && other == operation, "Operation IID returned %#lx, %p\n", hr, other);
    if (other) other->lpVtbl->Release(other);
    hr = operation->lpVtbl->put_Completed(operation, &handler->iface);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        DWORD wait = WaitForSingleObject(handler->event, INFINITE);
        ok(wait == WAIT_OBJECT_0 && handler->operation == operation && handler->status == Completed,
           "Completion wait %lu operation %p status %d\n", wait, handler->operation, handler->status);
        hr = operation->lpVtbl->put_Completed(operation, &handler->iface);
        ok_hr(hr, E_ILLEGAL_DELEGATE_ASSIGNMENT);
        hr = operation->lpVtbl->QueryInterface(operation, &IID_IAsyncInfo, (void **)&info);
        ok_hr(hr, S_OK);
        if (info)
        {
            hr = IAsyncInfo_get_Status(info, &status);
            ok(hr == S_OK && status == Completed, "Status %#lx %d\n", hr, status);
            hr = IAsyncInfo_get_ErrorCode(info, &error);
            ok(hr == S_OK && error == S_OK, "ErrorCode %#lx %#lx\n", hr, error);
            hr = IAsyncInfo_get_Id(info, &id);
            ok(hr == S_OK && id, "Id %#lx %u\n", hr, id);
            IAsyncInfo_Release(info);
        }
        hr = operation->lpVtbl->GetResults(operation, &view);
        ok(hr == S_OK && view, "GetResults returned %#lx %p\n", hr, view);
        if (view)
        {
            hr = IVectorView_CodecInfo_QueryInterface(view, &IID_IVectorView_CodecInfo, (void **)&same);
            ok(hr == S_OK && same, "View IID returned %#lx %p\n", hr, same);
            if (same) IVectorView_CodecInfo_Release(same);
            check_view(view, kind, category, subtype);
            IVectorView_CodecInfo_Release(view);
        }
    }
    handler_release(&handler->iface);
}

static void check_queries(ICodecQuery *query)
{
    static const GUID lower_h264 = {0x34363268, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71}};
    static const struct
    {
        CodecKind kind;
        CodecCategory category;
        const WCHAR *text;
        const GUID *subtype;
        HRESULT expected;
    } cases[] =
    {
        { CodecKind_Video, CodecCategory_Decoder, L"H264", &MFVideoFormat_H264, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"h264", &lower_h264, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"{34363248-0000-0010-8000-00AA00389B71}", &MFVideoFormat_H264, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"34363248-0000-0010-8000-00aa00389b71", &MFVideoFormat_H264, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"3436324800000010800000AA00389B71", &MFVideoFormat_H264, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"{00000000-0000-0000-0000-000000000000}", &GUID_NULL, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"h264es", &MFVideoFormat_H264_ES, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"HEVCES", &MFVideoFormat_HEVC_ES, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"MPEG1", &MFVideoFormat_MPG1, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"mpeg2", &MFVideoFormat_MPEG2, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"VP9", &MFVideoFormat_VP90, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"VP8", &MFVideoFormat_VP80, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"", NULL, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, NULL, NULL, S_OK },
        { CodecKind_Video, CodecCategory_Encoder, NULL, NULL, S_OK },
        { CodecKind_Video, CodecCategory_Encoder, L"H264", &MFVideoFormat_H264, S_OK },
        { CodecKind_Audio, CodecCategory_Decoder, NULL, NULL, S_OK },
        { CodecKind_Audio, CodecCategory_Decoder, L"aac", &MFAudioFormat_AAC, S_OK },
        { CodecKind_Audio, CodecCategory_Decoder, L"MP3", &MFAudioFormat_MP3, S_OK },
        { CodecKind_Audio, CodecCategory_Decoder, L"PCM", &MFAudioFormat_PCM, S_OK },
        { CodecKind_Audio, CodecCategory_Decoder, L"Float", &MFAudioFormat_Float, S_OK },
        { CodecKind_Audio, CodecCategory_Decoder, L"AC3", &MFAudioFormat_Dolby_AC3, S_OK },
        { CodecKind_Audio, CodecCategory_Decoder, L"DTS", &MFAudioFormat_DTS, S_OK },
        { CodecKind_Audio, CodecCategory_Decoder, L"AMRNB", &MFAudioFormat_AMR_NB, S_OK },
        { CodecKind_Audio, CodecCategory_Decoder, L"AMRWB", &MFAudioFormat_AMR_WB, S_OK },
        { CodecKind_Audio, CodecCategory_Encoder, NULL, NULL, S_OK },
        { CodecKind_Audio, CodecCategory_Encoder, L"AAC", &MFAudioFormat_AAC, S_OK },
        { CodecKind_Video, CodecCategory_Decoder, L"invalid", NULL, E_INVALIDARG },
        { CodecKind_Video, CodecCategory_Decoder, L"AAC", NULL, E_INVALIDARG },
        { CodecKind_Video, CodecCategory_Decoder, L"{34363248-0000-0010-8000-00AA00389B71", NULL, E_INVALIDARG },
        { 2, CodecCategory_Decoder, NULL, NULL, E_INVALIDARG },
        { CodecKind_Video, 2, NULL, NULL, E_INVALIDARG }
    };
    UINT32 i;

    for (i = 0; i < ARRAYSIZE(cases); ++i)
    {
        HSTRING text = cases[i].text ? CreateHString(cases[i].text) : NULL;
        Operation *operation = NULL;
        HRESULT hr = ICodecQuery_FindAllAsync(query, cases[i].kind, cases[i].category, text, &operation);

        WindowsDeleteString(text);
        ok(hr == cases[i].expected && !!operation == SUCCEEDED(hr), "Case %u (%s) returned %#lx %p\n",
           i, wine_dbgstr_w(cases[i].text), hr, operation);
        if (!operation) continue;
        if (SUCCEEDED(cases[i].expected))
            check_operation(operation, cases[i].kind, cases[i].category, cases[i].subtype);
        operation->lpVtbl->Release(operation);
    }
}

START_TEST(CodecQuery)
{
    IActivationFactory *factory;
    IInspectable *instance;
    ICodecQuery *query;
    HRESULT hr = RoInitialize(RO_INIT_MULTITHREADED);

    ok(SUCCEEDED(hr), "RoInitialize returned %#lx\n", hr);
    if (FAILED(hr)) return;
    check_iids();
    check_metadata(L"Windows.Media.Core.CodecKind", NULL);
    check_metadata(L"Windows.Media.Core.CodecCategory", NULL);
    check_metadata(L"Windows.Media.Core.ICodecInfo", NULL);
    check_metadata(L"Windows.Media.Core.ICodecQuery", NULL);
    check_metadata(L"Windows.Media.Core.ICodecSubtypesStatics", NULL);
    check_metadata(RuntimeClass_Windows_Media_Core_CodecInfo, NULL);
    check_metadata(RuntimeClass_Windows_Media_Core_CodecQuery, L"Windows.Foundation.Metadata.ActivatableAttribute");
    check_metadata(RuntimeClass_Windows_Media_Core_CodecSubtypes, L"Windows.Foundation.Metadata.StaticAttribute");
    check_subtypes();
    if (SUCCEEDED(get_factory(RuntimeClass_Windows_Media_Core_CodecQuery, &factory)))
    {
        hr = IActivationFactory_ActivateInstance(factory, &instance);
        ok_hr(hr, S_OK);
        IActivationFactory_Release(factory);
        if (SUCCEEDED(hr))
        {
            hr = IInspectable_QueryInterface(instance, &IID_ICodecQuery, (void **)&query);
            IInspectable_Release(instance);
            ok_hr(hr, S_OK);
            if (SUCCEEDED(hr))
            {
                check_queries(query);
                ICodecQuery_Release(query);
            }
        }
    }
    if (media) FreeLibrary(media);
    RoUninitialize();
}
