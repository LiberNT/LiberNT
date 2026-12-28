/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check how the source resolver reports a byte stream nobody can open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <mfapi.h>
#include <mfidl.h>
#include <mferror.h>
#include "RecorderStream.h"

static RECORDER *Recorders[16];
static ULONG RecorderCount;
static HANDLE Completed;
static IMFAsyncResult *Result;

static HRESULT WINAPI QueryInterface(IMFAsyncCallback *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IMFAsyncCallback))
        return E_NOINTERFACE;
    *Object = This;
    IMFAsyncCallback_AddRef(This);
    return S_OK;
}

static ULONG WINAPI AddRef(IMFAsyncCallback *This)
{
    return 2;
}

static ULONG WINAPI Release(IMFAsyncCallback *This)
{
    return 1;
}

static HRESULT WINAPI GetParameters(IMFAsyncCallback *This, DWORD *Flags, DWORD *Queue)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI Invoke(IMFAsyncCallback *This, IMFAsyncResult *AsyncResult)
{
    IMFAsyncResult_AddRef(AsyncResult);
    Result = AsyncResult;
    SetEvent(Completed);
    return S_OK;
}

static const IMFAsyncCallbackVtbl CallbackVtbl = { QueryInterface, AddRef, Release, GetParameters, Invoke };
static IMFAsyncCallback Callback = { &CallbackVtbl };

static RECORDER *CreateRecorder(void)
{
    RECORDER *Recorder;

    if (RecorderCount == ARRAYSIZE(Recorders) || !(Recorder = malloc(sizeof(*Recorder))))
    {
        ok(FALSE, "Cannot create recorder %lu\n", RecorderCount);
        return NULL;
    }
    InitRecorder(Recorder, MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_SEEKABLE);
    Recorders[RecorderCount++] = Recorder;
    return Recorder;
}

/* The media platform must be shut down, because a source can use its stream until then */
static void FreeRecorders(void)
{
    ULONG Index;

    for (Index = 0; Index < RecorderCount; Index++)
    {
        ok(Recorders[Index]->References == 1, "Stream %lu has %ld references\n", Index, Recorders[Index]->References);
        if (Recorders[Index]->References != 1)
            continue;
        DeleteCriticalSection(&Recorders[Index]->Lock);
        free(Recorders[Index]);
    }
}

static void TestBegin(IMFSourceResolver *Resolver, const WCHAR *Url, DWORD Flags, BOOL Video)
{
    HRESULT hr, Expected = Video ? S_OK : MF_E_UNSUPPORTED_BYTESTREAM_TYPE;
    IUnknown *Object = NULL, *Cookie = (IUnknown *)Resolver, *State;
    MF_OBJECT_TYPE Type = MF_OBJECT_BYTESTREAM;
    RECORDER *Recorder;

    if (!(Recorder = CreateRecorder()))
        return;
    winetest_push_context("url %s, flags %#lx, video %d", wine_dbgstr_w(Url), Flags, Video);
    if (Video)
        FillVideo(Recorder, BI_RGB, 32, 64);
    else
    {
        Recorder->Length = 0x1000;
        memset(Recorder->Data, 'x', Recorder->Length);
    }

    hr = IMFSourceResolver_BeginCreateObjectFromByteStream(Resolver, &Recorder->IMFByteStream_iface, Url, Flags, NULL,
                                                           &Cookie, &Callback, (IUnknown *)Resolver);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        ok(Cookie == NULL, "Unexpected cookie %p\n", Cookie);
        WaitForSingleObject(Completed, INFINITE);
        ok_hr(IMFAsyncResult_GetStatus(Result), Expected);
        ok_hr(IMFAsyncResult_GetState(Result, &State), S_OK);
        ok(State == (IUnknown *)Resolver, "Unexpected state %p\n", State);
        IUnknown_Release(State);
        hr = IMFSourceResolver_EndCreateObjectFromByteStream(Resolver, Result, &Type, &Object);
        ok_hr(hr, Expected);
        ok((Object != NULL) == Video, "Unexpected object %p\n", Object);
        ok_int(Type, Video ? MF_OBJECT_MEDIASOURCE : MF_OBJECT_BYTESTREAM);
        if (Object)
        {
            IMFMediaSource_Shutdown((IMFMediaSource *)Object);
            IUnknown_Release(Object);
        }
        IMFAsyncResult_Release(Result);
    }
    if (!Video)
    {
        Type = MF_OBJECT_BYTESTREAM;
        hr = IMFSourceResolver_CreateObjectFromByteStream(Resolver, &Recorder->IMFByteStream_iface, Url, Flags, NULL, &Type,
                                                          &Object);
        ok_hr(hr, MF_E_UNSUPPORTED_BYTESTREAM_TYPE);
        ok_int(Type, MF_OBJECT_BYTESTREAM);
    }
    winetest_pop_context();
}

static void TestUrl(IMFSourceResolver *Resolver, const WCHAR *Url, HRESULT Expected)
{
    IUnknown *Object = NULL;
    MF_OBJECT_TYPE Type = MF_OBJECT_BYTESTREAM;
    HRESULT hr;

    winetest_push_context("url %s", wine_dbgstr_w(Url));
    hr = IMFSourceResolver_BeginCreateObjectFromURL(Resolver, Url, MF_RESOLUTION_MEDIASOURCE, NULL, NULL, &Callback, NULL);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        WaitForSingleObject(Completed, INFINITE);
        ok_hr(IMFAsyncResult_GetStatus(Result), Expected);
        hr = IMFSourceResolver_EndCreateObjectFromURL(Resolver, Result, &Type, &Object);
        ok_hr(hr, Expected);
        ok(Object == NULL, "Unexpected object %p\n", Object);
        ok_int(Type, MF_OBJECT_BYTESTREAM);
        IMFAsyncResult_Release(Result);
    }

    Object = NULL;
    Type = MF_OBJECT_BYTESTREAM;
    hr = IMFSourceResolver_CreateObjectFromURL(Resolver, Url, MF_RESOLUTION_MEDIASOURCE, NULL, &Type, &Object);
    ok_hr(hr, Expected);
    ok(Object == NULL, "Unexpected object %p\n", Object);
    ok_int(Type, MF_OBJECT_BYTESTREAM);
    winetest_pop_context();
}

static void TestArguments(IMFSourceResolver *Resolver)
{
    static RECORDER Recorder;
    HRESULT hr;

    InitRecorder(&Recorder, MFBYTESTREAM_IS_READABLE | MFBYTESTREAM_IS_SEEKABLE);
    Recorder.Length = 0x1000;
    hr = IMFSourceResolver_BeginCreateObjectFromByteStream(Resolver, &Recorder.IMFByteStream_iface, NULL,
        MF_RESOLUTION_MEDIASOURCE | MF_RESOLUTION_KEEP_BYTE_STREAM_ALIVE_ON_FAIL |
        MF_RESOLUTION_CONTENT_DOES_NOT_HAVE_TO_MATCH_EXTENSION_OR_MIME_TYPE, NULL, NULL, &Callback, NULL);
    ok_hr(hr, MF_E_SOURCERESOLVER_MUTUALLY_EXCLUSIVE_FLAGS);

    hr = IMFSourceResolver_BeginCreateObjectFromByteStream(Resolver, &Recorder.IMFByteStream_iface, L"stream.unknown",
                                                           MF_RESOLUTION_MEDIASOURCE, NULL, NULL, NULL, NULL);
    ok_hr(hr, E_POINTER);
    DeleteCriticalSection(&Recorder.Lock);

    hr = S_OK;
    StartSeh()
    {
        hr = IMFSourceResolver_BeginCreateObjectFromByteStream(Resolver, NULL, L"stream.avi", MF_RESOLUTION_MEDIASOURCE, NULL,
                                                               NULL, &Callback, NULL);
    }
    EndSeh(STATUS_SUCCESS);
    ok_hr(hr, E_POINTER);
}

START_TEST(ResolverFailure)
{
    static const WCHAR *const Urls[] = { NULL, L"stream", L"stream.unknown", L"stream.wav" };
    static const DWORD Flags[] =
    {
        MF_RESOLUTION_MEDIASOURCE,
        MF_RESOLUTION_MEDIASOURCE | MF_RESOLUTION_KEEP_BYTE_STREAM_ALIVE_ON_FAIL,
        MF_RESOLUTION_MEDIASOURCE | MF_RESOLUTION_CONTENT_DOES_NOT_HAVE_TO_MATCH_EXTENSION_OR_MIME_TYPE
    };
    IMFSourceResolver *Resolver;
    ULONG Index, Flag;
    BOOL Demuxer;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }
    Completed = CreateEventW(NULL, FALSE, FALSE, NULL);
    hr = MFCreateSourceResolver(&Resolver);
    ok_hr(hr, S_OK);
    if (SUCCEEDED(hr))
    {
        LoadLibraryW(L"mfsrcsnk.dll");
        Demuxer = !GetModuleHandleW(L"winedmo.dll") || LoadLibraryW(L"avformat-62.dll");
        if (!Demuxer)
            skip("The demuxer is not installed\n");
        for (Index = 0; Index < (Demuxer ? ARRAYSIZE(Urls) : 3); Index++)
        {
            for (Flag = 0; Flag < ARRAYSIZE(Flags); Flag++)
                TestBegin(Resolver, Urls[Index], Flags[Flag], FALSE);
        }
        if (Demuxer)
            TestBegin(Resolver, L"stream.avi", MF_RESOLUTION_MEDIASOURCE, TRUE);
        TestUrl(Resolver, L"file:///C:/missing/stream.avi", HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND));
        TestArguments(Resolver);
        IMFSourceResolver_Release(Resolver);
    }
    CloseHandle(Completed);
    ok_hr(MFShutdown(), S_OK);
    FreeRecorders();
    CoUninitialize();
}
