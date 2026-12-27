/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check what media sources and sinks do with the byte stream of their caller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include "RecorderStream.h"

STDAPI RtwqStartup(void);
STDAPI RtwqShutdown(void);

typedef HRESULT (WINAPI *PFN_GET_CLASS_OBJECT)(REFCLSID, REFIID, void **);
typedef HRESULT (WINAPI *PFN_CREATE_WAVE_SINK)(IMFByteStream *, IMFMediaType *, IMFMediaSink **);
typedef HRESULT (WINAPI *PFN_CREATE_MP4_SINK)(IMFByteStream *, IMFMediaType *, IMFMediaType *, IMFMediaSink **);

static const CLSID ClsidAvi = { 0x7afa253e, 0xf823, 0x42f6, { 0xa5, 0xd9, 0x71, 0x4b, 0xde, 0x46, 0x74, 0x12 } };
static const CLSID ClsidWav = { 0x42c9b9f5, 0x16fc, 0x47ef, { 0xaf, 0x22, 0xda, 0x05, 0xf7, 0xc8, 0x42, 0xe3 } };

static HANDLE Completed;
static IMFAsyncResult *Result;

static HRESULT WINAPI CallbackQueryInterface(IMFAsyncCallback *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IMFAsyncCallback))
        return E_NOINTERFACE;
    *Object = This;
    return S_OK;
}

static ULONG WINAPI CallbackAddRef(IMFAsyncCallback *This)
{
    return 2;
}

static ULONG WINAPI CallbackRelease(IMFAsyncCallback *This)
{
    return 1;
}

static HRESULT WINAPI CallbackGetParameters(IMFAsyncCallback *This, DWORD *Flags, DWORD *Queue)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI CallbackInvoke(IMFAsyncCallback *This, IMFAsyncResult *AsyncResult)
{
    IMFAsyncResult_AddRef(AsyncResult);
    Result = AsyncResult;
    SetEvent(Completed);
    return S_OK;
}

static const IMFAsyncCallbackVtbl CallbackVtbl =
{
    CallbackQueryInterface, CallbackAddRef, CallbackRelease, CallbackGetParameters, CallbackInvoke
};
static IMFAsyncCallback Callback = { &CallbackVtbl };

static void FillSource(RECORDER *Recorder, BOOL Avi)
{
    static const BYTE Samples[0x50000];
    static const WAVEFORMATEX Format = { WAVE_FORMAT_PCM, 1, 8000, 16000, 2, 16, 0 };
    ULONG Riff, Header, Stream, Movie, Main[14] = { 256000, 16000, 0, 0x10, 1, 0, 1, sizeof(Samples), 0, 0 };
    ULONG StreamHeader[14] = { 0 }, Index[4] = { 0, 0x10, 4, sizeof(Samples) };

    if (!Avi)
    {
        Riff = OpenList(Recorder, "RIFF", "WAVE");
        PutChunk(Recorder, "fmt ", &Format, 16);
        PutChunk(Recorder, "data", Samples, sizeof(Samples));
        CloseList(Recorder, Riff);
        return;
    }

    memcpy(StreamHeader, "auds", 4);
    StreamHeader[5] = 1;
    StreamHeader[6] = 8000;
    StreamHeader[8] = sizeof(Samples) / 2;
    StreamHeader[9] = sizeof(Samples);
    StreamHeader[10] = ~0u;
    StreamHeader[11] = 2;
    memcpy(Index, "00wb", 4);

    Riff = OpenList(Recorder, "RIFF", "AVI ");
    Header = OpenList(Recorder, "LIST", "hdrl");
    PutChunk(Recorder, "avih", Main, sizeof(Main));
    Stream = OpenList(Recorder, "LIST", "strl");
    PutChunk(Recorder, "strh", StreamHeader, sizeof(StreamHeader));
    PutChunk(Recorder, "strf", &Format, sizeof(Format));
    CloseList(Recorder, Stream);
    CloseList(Recorder, Header);
    Movie = OpenList(Recorder, "LIST", "movi");
    PutChunk(Recorder, "00wb", Samples, sizeof(Samples));
    CloseList(Recorder, Movie);
    PutChunk(Recorder, "idx1", Index, sizeof(Index));
    CloseList(Recorder, Riff);
}

static HRESULT CreateSource(HMODULE Module, const CLSID *Clsid, IMFByteStream *Stream, IMFMediaSource **Source)
{
    PFN_GET_CLASS_OBJECT GetClassObject = (PFN_GET_CLASS_OBJECT)GetProcAddress(Module, "DllGetClassObject");
    MF_OBJECT_TYPE Type = MF_OBJECT_INVALID;
    IMFByteStreamHandler *Handler;
    IClassFactory *Factory;
    IUnknown *Object;
    HRESULT hr;

    *Source = NULL;
    if (!GetClassObject)
        return E_NOINTERFACE;
    hr = GetClassObject(Clsid, &IID_IClassFactory, (void **)&Factory);
    if (FAILED(hr))
        return hr;
    hr = IClassFactory_CreateInstance(Factory, NULL, &IID_IMFByteStreamHandler, (void **)&Handler);
    IClassFactory_Release(Factory);
    if (FAILED(hr))
        return hr;

    hr = IMFByteStreamHandler_BeginCreateObject(Handler, Stream, NULL, MF_RESOLUTION_MEDIASOURCE, NULL, NULL,
                                                &Callback, NULL);
    if (SUCCEEDED(hr))
    {
        WaitForSingleObject(Completed, INFINITE);
        hr = IMFByteStreamHandler_EndCreateObject(Handler, Result, &Type, &Object);
        IMFAsyncResult_Release(Result);
        if (SUCCEEDED(hr))
        {
            hr = IUnknown_QueryInterface(Object, &IID_IMFMediaSource, (void **)Source);
            IUnknown_Release(Object);
        }
    }
    IMFByteStreamHandler_Release(Handler);
    return hr;
}

static HRESULT NextEvent(IMFMediaEventGenerator *Generator, MediaEventType *Type, PROPVARIANT *Value)
{
    IMFMediaEvent *Event;
    HRESULT hr, Status;

    *Type = MEUnknown;
    PropVariantInit(Value);
    hr = IMFMediaEventGenerator_GetEvent(Generator, 0, &Event);
    if (FAILED(hr))
        return hr;
    IMFMediaEvent_GetType(Event, Type);
    IMFMediaEvent_GetStatus(Event, &Status);
    IMFMediaEvent_GetValue(Event, Value);
    IMFMediaEvent_Release(Event);
    return Status;
}

static HRESULT ExpectEvent(void *Generator, MediaEventType Expected, PROPVARIANT *Value)
{
    MediaEventType Type;
    HRESULT hr = NextEvent(Generator, &Type, Value);

    ok_hr(hr, S_OK);
    ok_long(Type, Expected);
    return SUCCEEDED(hr) && Type == Expected ? S_OK : E_FAIL;
}

static HRESULT ReadSample(IMFMediaSource *Source, IMFMediaStream **Stream, IMFPresentationDescriptor *Descriptor,
                          LONGLONG Position)
{
    PROPVARIANT Start = { .vt = VT_I8 }, Value;
    LONGLONG Time = -1;
    DWORD Length = 0;
    HRESULT hr;

    Start.hVal.QuadPart = Position;
    hr = IMFMediaSource_Start(Source, Descriptor, NULL, &Start);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return hr;
    hr = ExpectEvent(Source, *Stream ? MEUpdatedStream : MENewStream, &Value);
    if (SUCCEEDED(hr) && !*Stream)
        hr = IUnknown_QueryInterface(Value.punkVal, &IID_IMFMediaStream, (void **)Stream);
    PropVariantClear(&Value);
    if (FAILED(hr))
        return hr;
    hr = ExpectEvent(Source, Position ? MESourceSeeked : MESourceStarted, &Value);
    PropVariantClear(&Value);
    if (FAILED(hr))
        return hr;
    hr = ExpectEvent(*Stream, Position ? MEStreamSeeked : MEStreamStarted, &Value);
    PropVariantClear(&Value);
    if (FAILED(hr))
        return hr;
    hr = IMFMediaStream_RequestSample(*Stream, NULL);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return hr;
    hr = ExpectEvent(*Stream, MEMediaSample, &Value);
    if (SUCCEEDED(hr))
    {
        ok_hr(IMFSample_GetSampleTime((IMFSample *)Value.punkVal, &Time), S_OK);
        ok_hr(IMFSample_GetTotalLength((IMFSample *)Value.punkVal, &Length), S_OK);
        ok(Time >= 0 && Time < Position + 10000000, "Unexpected time %d\n", (int)Time);
        ok(Length != 0, "The sample is empty\n");
    }
    PropVariantClear(&Value);
    return hr;
}

static void TestSource(HMODULE Module, BOOL Avi, BOOL Seekable)
{
    IMFMediaStream *Stream = NULL;
    IMFPresentationDescriptor *Descriptor;
    DWORD Characteristics = ~0u;
    IMFMediaSource *Source;
    RECORDER *Recorder;
    ULONG Round;
    HRESULT hr;

    winetest_push_context("%s, seekable %d", Avi ? "AVI" : "WAV", Seekable);
    Recorder = malloc(sizeof(*Recorder));
    InitRecorder(Recorder, MFBYTESTREAM_IS_READABLE | (Seekable ? MFBYTESTREAM_IS_SEEKABLE : 0));
    FillSource(Recorder, Avi);

    for (Round = 0; Round < 2; Round++)
    {
        winetest_push_context("round %lu", Round);
        hr = CreateSource(Module, Avi ? &ClsidAvi : &ClsidWav, &Recorder->IMFByteStream_iface, &Source);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            ok_hr(IMFMediaSource_GetCharacteristics(Source, &Characteristics), S_OK);
            ok_int(!!(Characteristics & MFMEDIASOURCE_CAN_SEEK), Seekable);
            hr = IMFMediaSource_CreatePresentationDescriptor(Source, &Descriptor);
            ok_hr(hr, S_OK);
            if (SUCCEEDED(hr))
            {
                winetest_push_context("start");
                hr = Seekable ? ReadSample(Source, &Stream, Descriptor, 0) : S_FALSE;
                winetest_pop_context();
                if (hr == S_OK)
                {
                    winetest_push_context("jump");
                    ReadSample(Source, &Stream, Descriptor, 10000000);
                    winetest_pop_context();
                }
                if (Stream)
                    IMFMediaStream_Release(Stream);
                Stream = NULL;
                IMFPresentationDescriptor_Release(Descriptor);
            }
            ok_hr(IMFMediaSource_Shutdown(Source), S_OK);
            IMFMediaSource_Release(Source);
        }
        ok_long(Recorder->Closes, Round + 1);
        if (!Seekable)
        {
            ok_long(Recorder->Moves, 0);
            Recorder->Position = 0;
        }
        winetest_pop_context();
    }
    /* A source can keep a reference for the rest of the test, so the recorder is not freed */
    winetest_pop_context();
}

static void TestClosedFile(HMODULE Module, BOOL Avi)
{
    const CLSID *Clsid = Avi ? &ClsidAvi : &ClsidWav;
    IMFMediaSource *Source;
    IMFByteStream *Stream;
    RECORDER *Recorder;
    ULONG Count;
    HRESULT hr;

    winetest_push_context("%s file", Avi ? "AVI" : "WAV");
    Recorder = malloc(sizeof(*Recorder));
    InitRecorder(Recorder, 0);
    FillSource(Recorder, Avi);
    hr = MFCreateTempFile(MF_ACCESSMODE_READWRITE, MF_OPENMODE_DELETE_IF_EXIST, MF_FILEFLAGS_NONE, &Stream);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok_hr(IMFByteStream_Write(Stream, Recorder->Data, Recorder->Length, &Count), S_OK);
        ok_hr(IMFByteStream_SetCurrentPosition(Stream, 0), S_OK);
        hr = CreateSource(Module, Clsid, Stream, &Source);
        ok_hr(hr, S_OK);
        if (SUCCEEDED(hr))
        {
            ok_hr(IMFMediaSource_Shutdown(Source), S_OK);
            IMFMediaSource_Release(Source);
        }
        hr = CreateSource(Module, Clsid, Stream, &Source);
        ok_hr(hr, MF_E_INVALIDREQUEST);
        if (SUCCEEDED(hr))
        {
            IMFMediaSource_Shutdown(Source);
            IMFMediaSource_Release(Source);
        }
        IMFByteStream_Release(Stream);
    }
    DeleteCriticalSection(&Recorder->Lock);
    free(Recorder);
    winetest_pop_context();
}

static void TestGarbage(HMODULE Module, BOOL Avi)
{
    IMFMediaSource *Source;
    RECORDER *Recorder;
    HRESULT hr;

    winetest_push_context("garbage, avi %d", Avi);
    Recorder = malloc(sizeof(*Recorder));
    InitRecorder(Recorder, MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_SEEKABLE);
    Recorder->Length = 0x1000;
    hr = CreateSource(Module, Avi ? &ClsidAvi : &ClsidWav, &Recorder->IMFByteStream_iface, &Source);
    trace("hr %#lx, closes %ld\n", hr, Recorder->Closes);
    ok_hr(hr, MF_E_INVALID_FILE_FORMAT);
    winetest_pop_context();
}

static void TestVideoFormat(HMODULE Module, DWORD Compression, WORD Bits, LONG Height, const GUID *Subtype,
                            LONG ExpectedStride)
{
    IMFPresentationDescriptor *Presentation;
    IMFMediaTypeHandler *Handler;
    IMFStreamDescriptor *Stream;
    IMFMediaSource *Source;
    IMFMediaType *Type;
    RECORDER *Recorder;
    UINT32 Stride = 0, Size = 0, Fixed = 0, Independent = 0, UserData = 0;
    UINT64 Frame = 0;
    GUID Actual;
    HRESULT hr;
    BOOL Selected;

    winetest_push_context("compression %#lx, %u bits, height %ld", Compression, Bits, Height);
    Recorder = malloc(sizeof(*Recorder));
    InitRecorder(Recorder, MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_SEEKABLE);
    FillVideo(Recorder, Compression, Bits, Height);
    hr = CreateSource(Module, &ClsidAvi, &Recorder->IMFByteStream_iface, &Source);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        winetest_pop_context();
        return;
    }
    ok_hr(IMFMediaSource_CreatePresentationDescriptor(Source, &Presentation), S_OK);
    ok_hr(IMFPresentationDescriptor_GetStreamDescriptorByIndex(Presentation, 0, &Selected, &Stream), S_OK);
    ok_hr(IMFStreamDescriptor_GetMediaTypeHandler(Stream, &Handler), S_OK);
    ok_hr(IMFMediaTypeHandler_GetCurrentMediaType(Handler, &Type), S_OK);
    ok_hr(IMFMediaType_GetGUID(Type, &MF_MT_SUBTYPE, &Actual), S_OK);
    IMFMediaType_GetUINT32(Type, &MF_MT_DEFAULT_STRIDE, &Stride);
    IMFMediaType_GetUINT32(Type, &MF_MT_SAMPLE_SIZE, &Size);
    IMFMediaType_GetUINT32(Type, &MF_MT_FIXED_SIZE_SAMPLES, &Fixed);
    IMFMediaType_GetUINT32(Type, &MF_MT_ALL_SAMPLES_INDEPENDENT, &Independent);
    IMFMediaType_GetUINT64(Type, &MF_MT_FRAME_SIZE, &Frame);
    ok(IsEqualGUID(&Actual, Subtype), "Unexpected subtype %s\n", wine_dbgstr_guid(&Actual));
    ok_long((LONG)Stride, ExpectedStride);
    ok_long(Size, 64 * 64 * Bits / 8);
    ok_long(Fixed, TRUE);
    ok_long(Independent, TRUE);
    ok(Frame == ((UINT64)64 << 32 | 64), "Unexpected frame size %#I64x\n", Frame);
    ok_hr(IMFMediaType_GetBlobSize(Type, &MF_MT_USER_DATA, &UserData), MF_E_ATTRIBUTENOTFOUND);
    IMFMediaType_Release(Type);
    IMFMediaTypeHandler_Release(Handler);
    IMFStreamDescriptor_Release(Stream);
    IMFPresentationDescriptor_Release(Presentation);
    IMFMediaSource_Shutdown(Source);
    IMFMediaSource_Release(Source);
    winetest_pop_context();
}

static HRESULT Resolve(IMFSourceResolver *Resolver, IMFByteStream *Stream, const WCHAR *Url, DWORD Flags, BOOL Async)
{
    MF_OBJECT_TYPE Type = MF_OBJECT_BYTESTREAM;
    IUnknown *Object = NULL;
    HRESULT hr, Status;

    if (Async)
    {
        hr = IMFSourceResolver_BeginCreateObjectFromByteStream(Resolver, Stream, Url, Flags, NULL, NULL, &Callback,
                                                               NULL);
        if (SUCCEEDED(hr))
        {
            WaitForSingleObject(Completed, INFINITE);
            Status = IMFAsyncResult_GetStatus(Result);
            hr = IMFSourceResolver_EndCreateObjectFromByteStream(Resolver, Result, &Type, &Object);
            ok_hr(Status, hr);
            IMFAsyncResult_Release(Result);
        }
    }
    else
        hr = IMFSourceResolver_CreateObjectFromByteStream(Resolver, Stream, Url, Flags, NULL, &Type, &Object);

    ok(SUCCEEDED(hr) == (Object != NULL), "hr %#lx, object %p\n", hr, Object);
    if (Object)
    {
        ok_int(Type, MF_OBJECT_MEDIASOURCE);
        IMFMediaSource_Shutdown((IMFMediaSource *)Object);
        IUnknown_Release(Object);
    }
    return hr;
}

static void TestResolver(BOOL Async)
{
    IMFSourceResolver *Resolver;
    IMFByteStream *Stream;
    RECORDER *Recorder, *Garbage;
    ULONG Count, Case;
    HRESULT hr;

    winetest_push_context("resolver, async %d", Async);
    hr = MFCreateSourceResolver(&Resolver);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        winetest_pop_context();
        return;
    }

    for (Case = 0; Case < 3; Case++)
    {
        winetest_push_context("case %lu", Case);
        Recorder = malloc(sizeof(*Recorder));
        InitRecorder(Recorder, MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_SEEKABLE);
        if (Case == 2)
            FillSource(Recorder, FALSE);
        else
            Recorder->Length = 0x1000;
        hr = Resolve(Resolver, &Recorder->IMFByteStream_iface, L"stream.wav", MF_RESOLUTION_MEDIASOURCE |
                     (Case ? MF_RESOLUTION_KEEP_BYTE_STREAM_ALIVE_ON_FAIL : 0), Async);
        trace("hr %#lx, closes %ld\n", hr, Recorder->Closes);
        ok_hr(hr, Case == 2 ? S_OK : MF_E_UNSUPPORTED_BYTESTREAM_TYPE);
        ok_long(Recorder->Closes, 1);
        winetest_pop_context();
    }

    Garbage = calloc(1, sizeof(*Garbage));
    for (Case = 0; Case < 8; Case++)
    {
        RECORDER *Stream = Case & 2 ? Garbage : Recorder;

        winetest_push_context("seekable %d, garbage %d, closed %d", !(Case & 1), !!(Case & 2), !!(Case & 4));
        if (Case & 2)
        {
            InitRecorder(Garbage, 0);
            Garbage->Length = 0x1000;
        }
        Stream->Closes = Stream->Moves = Stream->Position = 0;
        Stream->FailClosed = TRUE;
        Stream->Capabilities = MFBYTESTREAM_IS_READABLE | (Case & 1 ? 0 : MFBYTESTREAM_IS_SEEKABLE);
        if (Case & 4)
            IMFByteStream_Close(&Stream->IMFByteStream_iface);
        hr = Resolve(Resolver, &Stream->IMFByteStream_iface, L"stream.wav", MF_RESOLUTION_MEDIASOURCE, Async);
        trace("hr %#lx, closes %ld, moves %ld\n", hr, Stream->Closes, Stream->Moves);
        if (!(Case & 1))
            ok_hr(hr, Case & 4 ? MF_E_INVALIDREQUEST : Case & 2 ? MF_E_UNSUPPORTED_BYTESTREAM_TYPE : S_OK);
        else if (Case & 4)
            ok(FAILED(hr), "hr %#lx\n", hr);
        winetest_pop_context();
    }

    ok_hr(MFCreateTempFile(MF_ACCESSMODE_READWRITE, MF_OPENMODE_DELETE_IF_EXIST, MF_FILEFLAGS_NONE, &Stream), S_OK);
    ok_hr(IMFByteStream_Write(Stream, Recorder->Data, Recorder->Length, &Count), S_OK);
    ok_hr(IMFByteStream_SetCurrentPosition(Stream, 0), S_OK);
    ok_hr(Resolve(Resolver, Stream, L"stream.wav", MF_RESOLUTION_MEDIASOURCE, Async), S_OK);
    hr = Resolve(Resolver, Stream, L"stream.wav", MF_RESOLUTION_MEDIASOURCE, Async);
    ok(hr == MF_E_BYTESTREAM_NOT_SEEKABLE || hr == MF_E_INVALIDREQUEST, "hr %#lx\n", hr);
    IMFByteStream_Release(Stream);
    IMFSourceResolver_Release(Resolver);
    winetest_pop_context();
}

static void TestSink(BOOL Mp4, IMFMediaType *Type, void *Create, BOOL Finalize)
{
    IMFFinalizableMediaSink *Finalizable;
    IMFMediaSink *Sink;
    RECORDER *Recorder;
    HRESULT hr;

    winetest_push_context("%s sink, finalized %d", Mp4 ? "MP4" : "WAV", Finalize);
    Recorder = malloc(sizeof(*Recorder));
    InitRecorder(Recorder, MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_WRITABLE | MFBYTESTREAM_IS_SEEKABLE);
    if (Mp4)
        hr = ((PFN_CREATE_MP4_SINK)Create)(&Recorder->IMFByteStream_iface, NULL, Type, &Sink);
    else
        hr = ((PFN_CREATE_WAVE_SINK)Create)(&Recorder->IMFByteStream_iface, Type, &Sink);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr) && Finalize)
    {
        ok_hr(IMFMediaSink_QueryInterface(Sink, &IID_IMFFinalizableMediaSink, (void **)&Finalizable), S_OK);
        ok_hr(IMFFinalizableMediaSink_BeginFinalize(Finalizable, &Callback, NULL), S_OK);
        WaitForSingleObject(Completed, INFINITE);
        IMFFinalizableMediaSink_EndFinalize(Finalizable, Result);
        IMFAsyncResult_Release(Result);
        IMFFinalizableMediaSink_Release(Finalizable);
        ok_long(Recorder->Closes, Mp4 ? 1 : 0);
    }
    if (SUCCEEDED(hr))
    {
        ok_hr(IMFMediaSink_Shutdown(Sink), S_OK);
        IMFMediaSink_Release(Sink);
        ok_long(Recorder->Closes, Mp4 ? Finalize : 1);
    }
    winetest_pop_context();
}

static void TestSinks(HMODULE Module)
{
    static const BYTE AacData[] = { 0, 0, 0x29, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x12, 0x08 };
    HMODULE Mf = LoadLibraryW(L"mf.dll");
    IMFMediaType *Type;
    void *Create;
    ULONG Mp4;

    for (Mp4 = 0; Mp4 < 2; Mp4++)
    {
        Create = Mp4 ? (void *)GetProcAddress(Mf, "MFCreateMPEG4MediaSink")
                     : (void *)GetProcAddress(Module, "MFCreateWAVEMediaSink");
        ok(Create != NULL, "Sink %lu is not exported\n", Mp4);
        if (!Create)
            continue;
        ok_hr(MFCreateMediaType(&Type), S_OK);
        IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Mp4 ? &MFAudioFormat_AAC : &MFAudioFormat_PCM);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, 1);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, 44100);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BLOCK_ALIGNMENT, Mp4 ? 1 : 2);
        IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Mp4 ? 12000 : 88200);
        if (Mp4)
            IMFMediaType_SetBlob(Type, &MF_MT_USER_DATA, AacData, sizeof(AacData));
        TestSink(Mp4, Type, Create, FALSE);
        TestSink(Mp4, Type, Create, TRUE);
        IMFMediaType_Release(Type);
    }
}

START_TEST(StreamOwnership)
{
    HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    IMFMediaSource *Source;
    RECORDER *Recorder;
    HMODULE Module;
    ULONG Case;

    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = RtwqStartup();
    ok_hr(hr, S_OK);
    Completed = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(Completed != NULL, "CreateEvent failed, error %lu\n", GetLastError());
    Module = LoadLibraryW(L"mfsrcsnk.dll");
    ok(Module != NULL, "mfsrcsnk.dll did not load, error %lu\n", GetLastError());
    if (FAILED(hr) || !Completed || !Module)
        return;

    TestSinks(Module);

    Recorder = malloc(sizeof(*Recorder));
    InitRecorder(Recorder, MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_SEEKABLE);
    FillSource(Recorder, FALSE);
    hr = CreateSource(Module, &ClsidWav, &Recorder->IMFByteStream_iface, &Source);
    if (FAILED(hr) && !GetModuleHandleW(L"avformat-62.dll") && GetModuleHandleW(L"winedmo.dll"))
        skip("The demuxer is not installed, hr %#lx\n", hr);
    else
    {
        if (SUCCEEDED(hr))
        {
            IMFMediaSource_Shutdown(Source);
            IMFMediaSource_Release(Source);
        }
        for (Case = 0; Case < 4; Case++)
            TestSource(Module, Case & 1, !(Case & 2));
        TestClosedFile(Module, FALSE);
        TestClosedFile(Module, TRUE);
        TestGarbage(Module, FALSE);
        TestGarbage(Module, TRUE);
        TestVideoFormat(Module, BI_RGB, 32, 64, &MFVideoFormat_RGB32, -256);
        TestVideoFormat(Module, BI_RGB, 32, -64, &MFVideoFormat_RGB32, 256);
        TestVideoFormat(Module, BI_RGB, 24, 64, &MFVideoFormat_RGB24, -192);
        TestVideoFormat(Module, BI_RGB, 16, 64, &MFVideoFormat_RGB555, -128);
        TestVideoFormat(Module, MAKEFOURCC('Y', 'U', 'Y', '2'), 16, 64, &MFVideoFormat_YUY2, 128);
        TestVideoFormat(Module, MAKEFOURCC('I', '4', '2', '0'), 12, 64, &MFVideoFormat_I420, 64);
        TestResolver(FALSE);
        TestResolver(TRUE);
    }
    ok_hr(RtwqShutdown(), S_OK);
    CoUninitialize();
}
