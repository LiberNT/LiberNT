/*
 * Copyright 2015 Jacek Caban for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include "wmvcore_private.h"
#include "wmsdkidl.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wmvcore);

typedef struct {
    IWMWriter IWMWriter_iface;
    IWMWriterAdvanced3 IWMWriterAdvanced3_iface;
    IWMWriterPreprocess IWMWriterPreprocess_iface;
    IWMHeaderInfo3 IWMHeaderInfo3_iface;
    LONG ref;
} WMWriter;

static inline WMWriter *impl_from_IWMWriter(IWMWriter *iface)
{
    return CONTAINING_RECORD(iface, WMWriter, IWMWriter_iface);
}

static HRESULT WINAPI WMWriter_QueryInterface(IWMWriter *iface, REFIID riid, void **ppv)
{
    WMWriter *This = impl_from_IWMWriter(iface);

    if(IsEqualGUID(&IID_IUnknown, riid)) {
        TRACE("(%p)->(IID_IUnknown %p)\n", This, ppv);
        *ppv = &This->IWMWriter_iface;
    }else if(IsEqualGUID(&IID_IWMWriter, riid)) {
        TRACE("(%p)->(IID_IWMWriter %p)\n", This, ppv);
        *ppv = &This->IWMWriter_iface;
    }else if(IsEqualGUID(&IID_IWMWriterAdvanced, riid)) {
        TRACE("(%p)->(IID_IWMWriterAdvanced %p)\n", This, ppv);
        *ppv = &This->IWMWriterAdvanced3_iface;
    }else if(IsEqualGUID(&IID_IWMWriterAdvanced2, riid)) {
        TRACE("(%p)->(IID_IWMWriterAdvanced2 %p)\n", This, ppv);
        *ppv = &This->IWMWriterAdvanced3_iface;
    }else if(IsEqualGUID(&IID_IWMWriterAdvanced3, riid)) {
        TRACE("(%p)->(IID_IWMWriterAdvanced3 %p)\n", This, ppv);
        *ppv = &This->IWMWriterAdvanced3_iface;
    }else if(IsEqualGUID(&IID_IWMWriterPreprocess, riid)) {
        TRACE("(%p)->(IID_IWMWriterPreprocess %p)\n", This, ppv);
        *ppv = &This->IWMWriterPreprocess_iface;
    }else if(IsEqualGUID(&IID_IWMHeaderInfo, riid) || IsEqualGUID(&IID_IWMHeaderInfo2, riid)
            || IsEqualGUID(&IID_IWMHeaderInfo3, riid)) {
        TRACE("(%p)->(%s %p)\n", This, debugstr_guid(riid), ppv);
        *ppv = &This->IWMHeaderInfo3_iface;
    }else {
        FIXME("Unsupported iface %s\n", debugstr_guid(riid));
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown*)*ppv);
    return S_OK;
}

static ULONG WINAPI WMWriter_AddRef(IWMWriter *iface)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    LONG ref = InterlockedIncrement(&This->ref);

    TRACE("(%p) ref=%ld\n", This, ref);

    return ref;
}

static ULONG WINAPI WMWriter_Release(IWMWriter *iface)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    LONG ref = InterlockedDecrement(&This->ref);

    TRACE("(%p) ref=%ld\n", This, ref);

    if(!ref)
        free(This);

    return ref;
}

static HRESULT WINAPI WMWriter_SetProfileByID(IWMWriter *iface, REFGUID guidProfile)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)->(%s)\n", This, debugstr_guid(guidProfile));
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_SetProfile(IWMWriter *iface, IWMProfile *profile)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)->(%p)\n", This, profile);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_SetOutputFilename(IWMWriter *iface, const WCHAR *filename)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)->(%s)\n", This, debugstr_w(filename));
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_GetInputCount(IWMWriter *iface, DWORD *pcInputs)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)->(%p)\n", This, pcInputs);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_GetInputProps(IWMWriter *iface, DWORD dwInputNum, IWMInputMediaProps **input)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)->(%ld %p)\n", This, dwInputNum, input);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_SetInputProps(IWMWriter *iface, DWORD dwInputNum, IWMInputMediaProps *input)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)->(%ld %p)\n", This, dwInputNum, input);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_GetInputFormatCount(IWMWriter *iface, DWORD dwInputNumber, DWORD *pcFormat)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)->(%ld %p)\n", This, dwInputNumber, pcFormat);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_GetInputFormat(IWMWriter *iface, DWORD dwInputNumber, DWORD dwFormatNumber,
        IWMInputMediaProps **props)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)->(%ld %ld %p)\n", This, dwInputNumber, dwFormatNumber, props);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_BeginWriting(IWMWriter *iface)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)\n", This);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_EndWriting(IWMWriter *iface)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)\n", This);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_AllocateSample(IWMWriter *iface, DWORD size, INSSBuffer **sample)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)->(%ld %p)\n", This, size, sample);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_WriteSample(IWMWriter *iface, DWORD dwInputNum, QWORD cnsSampleTime,
        DWORD flags, INSSBuffer *sample)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)->(%ld %s %lx %p)\n", This, dwInputNum, wine_dbgstr_longlong(cnsSampleTime), flags, sample);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriter_Flush(IWMWriter *iface)
{
    WMWriter *This = impl_from_IWMWriter(iface);
    FIXME("(%p)\n", This);
    return E_NOTIMPL;
}

static const IWMWriterVtbl WMWriterVtbl = {
    WMWriter_QueryInterface,
    WMWriter_AddRef,
    WMWriter_Release,
    WMWriter_SetProfileByID,
    WMWriter_SetProfile,
    WMWriter_SetOutputFilename,
    WMWriter_GetInputCount,
    WMWriter_GetInputProps,
    WMWriter_SetInputProps,
    WMWriter_GetInputFormatCount,
    WMWriter_GetInputFormat,
    WMWriter_BeginWriting,
    WMWriter_EndWriting,
    WMWriter_AllocateSample,
    WMWriter_WriteSample,
    WMWriter_Flush
};

static inline WMWriter *impl_from_IWMWriterAdvanced3(IWMWriterAdvanced3 *iface)
{
    return CONTAINING_RECORD(iface, WMWriter, IWMWriterAdvanced3_iface);
}

static HRESULT WINAPI WMWriterAdvanced_QueryInterface(IWMWriterAdvanced3 *iface, REFIID riid, void **ppv)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    return IWMWriter_QueryInterface(&This->IWMWriter_iface, riid, ppv);
}

static ULONG WINAPI WMWriterAdvanced_AddRef(IWMWriterAdvanced3 *iface)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    return IWMWriter_AddRef(&This->IWMWriter_iface);
}

static ULONG WINAPI WMWriterAdvanced_Release(IWMWriterAdvanced3 *iface)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    return IWMWriter_Release(&This->IWMWriter_iface);
}

static HRESULT WINAPI WMWriterAdvanced_GetSinkCount(IWMWriterAdvanced3 *iface, DWORD *sinks)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%p)\n", This, sinks);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced_GetSink(IWMWriterAdvanced3 *iface, DWORD sink_num, IWMWriterSink **sink)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%lu %p)\n", This, sink_num, sink);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced_AddSink(IWMWriterAdvanced3 *iface, IWMWriterSink *sink)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%p)\n", This, sink);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced_RemoveSink(IWMWriterAdvanced3 *iface, IWMWriterSink *sink)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%p)\n", This, sink);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced_WriteStreamSample(IWMWriterAdvanced3 *iface, WORD stream_num,
        QWORD sample_time, DWORD sample_send_time, QWORD sample_duration, DWORD flags, INSSBuffer *sample)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%u %s %lu %s %lx %p)\n", This, stream_num, wine_dbgstr_longlong(sample_time),
          sample_send_time, wine_dbgstr_longlong(sample_duration), flags, sample);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced_SetLiveSource(IWMWriterAdvanced3 *iface, BOOL is_live_source)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%x)\n", This, is_live_source);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced_IsRealTime(IWMWriterAdvanced3 *iface, BOOL *real_time)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%p)\n", This, real_time);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced_GetWriterTime(IWMWriterAdvanced3 *iface, QWORD *current_time)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%p)\n", This, current_time);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced_GetStatistics(IWMWriterAdvanced3 *iface, WORD stream_num, WM_WRITER_STATISTICS *stats)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%u %p)\n", This, stream_num, stats);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced_SetSyncTolerance(IWMWriterAdvanced3 *iface, DWORD window)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%lu)\n", This, window);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced_GetSyncTolerance(IWMWriterAdvanced3 *iface, DWORD *window)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%p)\n", This, window);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced2_GetInputSetting(IWMWriterAdvanced3 *iface, DWORD input_num,
        const WCHAR *name, WMT_ATTR_DATATYPE *time, BYTE *value, WORD *length)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%lu %s %p %p %p)\n", This, input_num, debugstr_w(name), time, value, length);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced2_SetInputSetting(IWMWriterAdvanced3 *iface, DWORD input_num,
        const WCHAR *name, WMT_ATTR_DATATYPE type, const BYTE *value, WORD length)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%lu %s %d %p %u)\n", This, input_num, debugstr_w(name), type, value, length);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced3_GetStatisticsEx(IWMWriterAdvanced3 *iface, WORD stream_num,
        WM_WRITER_STATISTICS_EX *stats)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)->(%u %p)\n", This, stream_num, stats);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterAdvanced3_SetNonBlocking(IWMWriterAdvanced3 *iface)
{
    WMWriter *This = impl_from_IWMWriterAdvanced3(iface);
    FIXME("(%p)\n", This);
    return E_NOTIMPL;
}

static const IWMWriterAdvanced3Vtbl WMWriterAdvanced3Vtbl = {
    WMWriterAdvanced_QueryInterface,
    WMWriterAdvanced_AddRef,
    WMWriterAdvanced_Release,
    WMWriterAdvanced_GetSinkCount,
    WMWriterAdvanced_GetSink,
    WMWriterAdvanced_AddSink,
    WMWriterAdvanced_RemoveSink,
    WMWriterAdvanced_WriteStreamSample,
    WMWriterAdvanced_SetLiveSource,
    WMWriterAdvanced_IsRealTime,
    WMWriterAdvanced_GetWriterTime,
    WMWriterAdvanced_GetStatistics,
    WMWriterAdvanced_SetSyncTolerance,
    WMWriterAdvanced_GetSyncTolerance,
    WMWriterAdvanced2_GetInputSetting,
    WMWriterAdvanced2_SetInputSetting,
    WMWriterAdvanced3_GetStatisticsEx,
    WMWriterAdvanced3_SetNonBlocking
};

static inline WMWriter *impl_from_IWMWriterPreprocess(IWMWriterPreprocess *iface)
{
    return CONTAINING_RECORD(iface, WMWriter, IWMWriterPreprocess_iface);
}

static HRESULT WINAPI WMWriterPreprocess_QueryInterface(IWMWriterPreprocess *iface, REFIID riid, void **ppv)
{
    WMWriter *This = impl_from_IWMWriterPreprocess(iface);
    return IWMWriter_QueryInterface(&This->IWMWriter_iface, riid, ppv);
}

static ULONG WINAPI WMWriterPreprocess_AddRef(IWMWriterPreprocess *iface)
{
    WMWriter *This = impl_from_IWMWriterPreprocess(iface);
    return IWMWriter_AddRef(&This->IWMWriter_iface);
}

static ULONG WINAPI WMWriterPreprocess_Release(IWMWriterPreprocess *iface)
{
    WMWriter *This = impl_from_IWMWriterPreprocess(iface);
    return IWMWriter_Release(&This->IWMWriter_iface);
}

/* TODO: preprocessing passes need an encoder behind the writer inputs */
static HRESULT WINAPI WMWriterPreprocess_GetMaxPreprocessingPasses(IWMWriterPreprocess *iface,
        DWORD input, DWORD flags, DWORD *passes)
{
    FIXME("(%p)->(%lu %#lx %p)\n", iface, input, flags, passes);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterPreprocess_SetNumPreprocessingPasses(IWMWriterPreprocess *iface,
        DWORD input, DWORD flags, DWORD passes)
{
    FIXME("(%p)->(%lu %#lx %lu)\n", iface, input, flags, passes);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterPreprocess_BeginPreprocessingPass(IWMWriterPreprocess *iface, DWORD input, DWORD flags)
{
    FIXME("(%p)->(%lu %#lx)\n", iface, input, flags);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterPreprocess_PreprocessSample(IWMWriterPreprocess *iface,
        DWORD input, QWORD sample_time, DWORD flags, INSSBuffer *sample)
{
    FIXME("(%p)->(%lu %s %#lx %p)\n", iface, input, wine_dbgstr_longlong(sample_time), flags, sample);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterPreprocess_EndPreprocessingPass(IWMWriterPreprocess *iface, DWORD input, DWORD flags)
{
    FIXME("(%p)->(%lu %#lx)\n", iface, input, flags);
    return E_NOTIMPL;
}

static const IWMWriterPreprocessVtbl WMWriterPreprocessVtbl = {
    WMWriterPreprocess_QueryInterface,
    WMWriterPreprocess_AddRef,
    WMWriterPreprocess_Release,
    WMWriterPreprocess_GetMaxPreprocessingPasses,
    WMWriterPreprocess_SetNumPreprocessingPasses,
    WMWriterPreprocess_BeginPreprocessingPass,
    WMWriterPreprocess_PreprocessSample,
    WMWriterPreprocess_EndPreprocessingPass
};

static inline WMWriter *impl_from_IWMHeaderInfo3(IWMHeaderInfo3 *iface)
{
    return CONTAINING_RECORD(iface, WMWriter, IWMHeaderInfo3_iface);
}

static HRESULT WINAPI WMWriterHeaderInfo_QueryInterface(IWMHeaderInfo3 *iface, REFIID riid, void **ppv)
{
    WMWriter *This = impl_from_IWMHeaderInfo3(iface);
    return IWMWriter_QueryInterface(&This->IWMWriter_iface, riid, ppv);
}

static ULONG WINAPI WMWriterHeaderInfo_AddRef(IWMHeaderInfo3 *iface)
{
    WMWriter *This = impl_from_IWMHeaderInfo3(iface);
    return IWMWriter_AddRef(&This->IWMWriter_iface);
}

static ULONG WINAPI WMWriterHeaderInfo_Release(IWMHeaderInfo3 *iface)
{
    WMWriter *This = impl_from_IWMHeaderInfo3(iface);
    return IWMWriter_Release(&This->IWMWriter_iface);
}

/* TODO: store the attributes, markers, scripts and codec descriptions the writer puts in the header */
static HRESULT WINAPI WMWriterHeaderInfo_GetAttributeCount(IWMHeaderInfo3 *iface, WORD stream_num, WORD *attributes)
{
    FIXME("(%p)->(%u %p)\n", iface, stream_num, attributes);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetAttributeByIndex(IWMHeaderInfo3 *iface, WORD index, WORD *stream_num,
        WCHAR *name, WORD *name_len, WMT_ATTR_DATATYPE *type, BYTE *value, WORD *length)
{
    FIXME("(%p)->(%u %p %p %p %p %p %p)\n", iface, index, stream_num, name, name_len, type, value, length);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetAttributeByName(IWMHeaderInfo3 *iface, WORD *stream_num,
        const WCHAR *name, WMT_ATTR_DATATYPE *type, BYTE *value, WORD *length)
{
    FIXME("(%p)->(%p %s %p %p %p)\n", iface, stream_num, debugstr_w(name), type, value, length);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_SetAttribute(IWMHeaderInfo3 *iface, WORD stream_num,
        const WCHAR *name, WMT_ATTR_DATATYPE type, const BYTE *value, WORD length)
{
    FIXME("(%p)->(%u %s %#x %p %u)\n", iface, stream_num, debugstr_w(name), type, value, length);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetMarkerCount(IWMHeaderInfo3 *iface, WORD *markers)
{
    FIXME("(%p)->(%p)\n", iface, markers);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetMarker(IWMHeaderInfo3 *iface, WORD index, WCHAR *marker_name,
        WORD *marker_len, QWORD *marker_time)
{
    FIXME("(%p)->(%u %p %p %p)\n", iface, index, marker_name, marker_len, marker_time);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_AddMarker(IWMHeaderInfo3 *iface, LPCWSTR_WMSDK_TYPE_SAFE marker_name,
        QWORD marker_time)
{
    FIXME("(%p)->(%p %s)\n", iface, marker_name, wine_dbgstr_longlong(marker_time));
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_RemoveMarker(IWMHeaderInfo3 *iface, WORD index)
{
    FIXME("(%p)->(%u)\n", iface, index);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetScriptCount(IWMHeaderInfo3 *iface, WORD *scripts)
{
    FIXME("(%p)->(%p)\n", iface, scripts);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetScript(IWMHeaderInfo3 *iface, WORD index, WCHAR *type,
        WORD *type_len, WCHAR *command, WORD *command_len, QWORD *script_time)
{
    FIXME("(%p)->(%u %p %p %p %p %p)\n", iface, index, type, type_len, command, command_len, script_time);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_AddScript(IWMHeaderInfo3 *iface, LPCWSTR_WMSDK_TYPE_SAFE type,
        LPCWSTR_WMSDK_TYPE_SAFE command, QWORD script_time)
{
    FIXME("(%p)->(%p %p %s)\n", iface, type, command, wine_dbgstr_longlong(script_time));
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_RemoveScript(IWMHeaderInfo3 *iface, WORD index)
{
    FIXME("(%p)->(%u)\n", iface, index);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetCodecInfoCount(IWMHeaderInfo3 *iface, DWORD *codec_infos)
{
    FIXME("(%p)->(%p)\n", iface, codec_infos);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetCodecInfo(IWMHeaderInfo3 *iface, DWORD index, WORD *name_len,
        WCHAR *name, WORD *description_len, WCHAR *description, WMT_CODEC_INFO_TYPE *codec_type,
        WORD *codec_info_cnt, BYTE *codec_info)
{
    FIXME("(%p)->(%lu %p %p %p %p %p %p %p)\n", iface, index, name_len, name, description_len,
            description, codec_type, codec_info_cnt, codec_info);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetAttributeCountEx(IWMHeaderInfo3 *iface, WORD stream_num, WORD *attributes)
{
    FIXME("(%p)->(%u %p)\n", iface, stream_num, attributes);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetAttributeIndices(IWMHeaderInfo3 *iface, WORD stream_num,
        const WCHAR *name, WORD *lang_index, WORD *indices, WORD *count)
{
    FIXME("(%p)->(%u %s %p %p %p)\n", iface, stream_num, debugstr_w(name), lang_index, indices, count);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_GetAttributeByIndexEx(IWMHeaderInfo3 *iface, WORD stream_num,
        WORD index, WCHAR *name, WORD *name_len, WMT_ATTR_DATATYPE *type, WORD *lang_index,
        BYTE *value, DWORD *data_len)
{
    FIXME("(%p)->(%u %u %p %p %p %p %p %p)\n", iface, stream_num, index, name, name_len, type,
            lang_index, value, data_len);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_ModifyAttribute(IWMHeaderInfo3 *iface, WORD stream_num, WORD index,
        WMT_ATTR_DATATYPE type, WORD lang_index, const BYTE *value, DWORD length)
{
    FIXME("(%p)->(%u %u %#x %u %p %lu)\n", iface, stream_num, index, type, lang_index, value, length);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_AddAttribute(IWMHeaderInfo3 *iface, WORD stream_num, const WCHAR *name,
        WORD *index, WMT_ATTR_DATATYPE type, WORD lang_index, const BYTE *value, DWORD length)
{
    FIXME("(%p)->(%u %s %p %#x %u %p %lu)\n", iface, stream_num, debugstr_w(name), index, type,
            lang_index, value, length);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_DeleteAttribute(IWMHeaderInfo3 *iface, WORD stream_num, WORD index)
{
    FIXME("(%p)->(%u %u)\n", iface, stream_num, index);
    return E_NOTIMPL;
}

static HRESULT WINAPI WMWriterHeaderInfo_AddCodecInfo(IWMHeaderInfo3 *iface, LPCWSTR_WMSDK_TYPE_SAFE name,
        LPCWSTR_WMSDK_TYPE_SAFE description, WMT_CODEC_INFO_TYPE codec_type, WORD codec_info_cnt,
        BYTE *codec_info)
{
    FIXME("(%p)->(%p %p %#x %u %p)\n", iface, name, description, codec_type, codec_info_cnt, codec_info);
    return E_NOTIMPL;
}

static const IWMHeaderInfo3Vtbl WMWriterHeaderInfo3Vtbl = {
    WMWriterHeaderInfo_QueryInterface,
    WMWriterHeaderInfo_AddRef,
    WMWriterHeaderInfo_Release,
    WMWriterHeaderInfo_GetAttributeCount,
    WMWriterHeaderInfo_GetAttributeByIndex,
    WMWriterHeaderInfo_GetAttributeByName,
    WMWriterHeaderInfo_SetAttribute,
    WMWriterHeaderInfo_GetMarkerCount,
    WMWriterHeaderInfo_GetMarker,
    WMWriterHeaderInfo_AddMarker,
    WMWriterHeaderInfo_RemoveMarker,
    WMWriterHeaderInfo_GetScriptCount,
    WMWriterHeaderInfo_GetScript,
    WMWriterHeaderInfo_AddScript,
    WMWriterHeaderInfo_RemoveScript,
    WMWriterHeaderInfo_GetCodecInfoCount,
    WMWriterHeaderInfo_GetCodecInfo,
    WMWriterHeaderInfo_GetAttributeCountEx,
    WMWriterHeaderInfo_GetAttributeIndices,
    WMWriterHeaderInfo_GetAttributeByIndexEx,
    WMWriterHeaderInfo_ModifyAttribute,
    WMWriterHeaderInfo_AddAttribute,
    WMWriterHeaderInfo_DeleteAttribute,
    WMWriterHeaderInfo_AddCodecInfo
};

HRESULT WINAPI WMCreateWriter(IUnknown *reserved, IWMWriter **writer)
{
    WMWriter *ret;

    TRACE("(%p %p)\n", reserved, writer);

    ret = malloc(sizeof(*ret));
    if(!ret)
        return E_OUTOFMEMORY;

    ret->IWMWriter_iface.lpVtbl = &WMWriterVtbl;
    ret->IWMWriterAdvanced3_iface.lpVtbl = &WMWriterAdvanced3Vtbl;
    ret->IWMWriterPreprocess_iface.lpVtbl = &WMWriterPreprocessVtbl;
    ret->IWMHeaderInfo3_iface.lpVtbl = &WMWriterHeaderInfo3Vtbl;
    ret->ref = 1;

    *writer = &ret->IWMWriter_iface;
    return S_OK;
}

HRESULT WINAPI WMCreateWriterPriv(IWMWriter **writer)
{
    return WMCreateWriter(NULL, writer);
}
