/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check the events of the media engine
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfmediaengine.h>
#include <mferror.h>
#include <dxgiformat.h>
#include "RecorderStream.h"

static struct
{
    CRITICAL_SECTION Lock;
    HANDLE Signal;
    IMFMediaEngine *Engine;
    ULONG Count;
    struct { DWORD Event, Param2, Tick; DWORD_PTR Param1; USHORT Ready, Network; double Time; } Events[256];
} Log;

static HRESULT WINAPI NotifyQueryInterface(IMFMediaEngineNotify *This, REFIID Iid, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IMFMediaEngineNotify))
        return E_NOINTERFACE;
    *Object = This;
    return S_OK;
}

static ULONG WINAPI NotifyAddRef(IMFMediaEngineNotify *This)
{
    return 2;
}

static ULONG WINAPI NotifyRelease(IMFMediaEngineNotify *This)
{
    return 1;
}

static HRESULT WINAPI NotifyEvent(IMFMediaEngineNotify *This, DWORD Event, DWORD_PTR Param1, DWORD Param2)
{
    USHORT Ready = 0, Network = 0;
    double Time = 0;

    if (Log.Engine)
    {
        Ready = IMFMediaEngine_GetReadyState(Log.Engine);
        Network = IMFMediaEngine_GetNetworkState(Log.Engine);
        Time = IMFMediaEngine_GetCurrentTime(Log.Engine);
    }

    EnterCriticalSection(&Log.Lock);
    if (Log.Count < _countof(Log.Events))
    {
        Log.Events[Log.Count].Event = Event;
        Log.Events[Log.Count].Param1 = Param1;
        Log.Events[Log.Count].Param2 = Param2;
        Log.Events[Log.Count].Tick = GetTickCount();
        Log.Events[Log.Count].Ready = Ready;
        Log.Events[Log.Count].Network = Network;
        Log.Events[Log.Count].Time = Time;
        Log.Count++;
    }
    LeaveCriticalSection(&Log.Lock);
    SetEvent(Log.Signal);
    return S_OK;
}

static const IMFMediaEngineNotifyVtbl NotifyVtbl =
{
    NotifyQueryInterface, NotifyAddRef, NotifyRelease, NotifyEvent
};
static IMFMediaEngineNotify Notify = { &NotifyVtbl };

static ULONG CountOf(DWORD Event)
{
    ULONG i, Count = 0;

    EnterCriticalSection(&Log.Lock);
    for (i = 0; i < Log.Count; i++)
        Count += Log.Events[i].Event == Event;
    LeaveCriticalSection(&Log.Lock);
    return Count;
}

static BOOL WaitFor(DWORD Event)
{
    LONGLONG Time;

    while (!CountOf(Event))
    {
        if (CountOf(MF_MEDIA_ENGINE_EVENT_TIMEUPDATE) > 20)
            return FALSE;
        IMFMediaEngine_OnVideoStreamTick(Log.Engine, &Time);
        if (WaitForSingleObject(Log.Signal, 1000) != WAIT_OBJECT_0)
            return FALSE;
    }
    return TRUE;
}

static IMFMediaEngine *CreateEngine(void)
{
    IMFMediaEngineClassFactory *Factory;
    IMFAttributes *Attributes;
    IMFMediaEngine *Engine = NULL;
    HRESULT hr;

    hr = CoCreateInstance(&CLSID_MFMediaEngineClassFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IMFMediaEngineClassFactory,
                          (void **)&Factory);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return NULL;
    ok_hr(MFCreateAttributes(&Attributes, 2), S_OK);
    IMFAttributes_SetUnknown(Attributes, &MF_MEDIA_ENGINE_CALLBACK, (IUnknown *)&Notify);
    IMFAttributes_SetUINT32(Attributes, &MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8X8_UNORM);
    ok_hr(IMFMediaEngineClassFactory_CreateInstance(Factory, 0, Attributes, &Engine), S_OK);
    IMFAttributes_Release(Attributes);
    IMFMediaEngineClassFactory_Release(Factory);
    return Engine;
}

static void CheckEvents(const char *Name, const DWORD *Expected)
{
    char Line[1024];
    DWORD Event;
    ULONG i, Used = 0;
    BOOL Same = TRUE;

    EnterCriticalSection(&Log.Lock);
    for (i = 0; i < Log.Count; i++)
    {
        Event = Log.Events[i].Event;
        Used += sprintf(Line + Used, " %lu", Event);
        if (Event == MF_MEDIA_ENGINE_EVENT_TIMEUPDATE)
            continue;
        if (Same && *Expected == Event)
            Expected++;
        else
            Same = FALSE;
    }
    ok(Same && !*Expected, "%s: next expected %lu, events%s\n", Name, *Expected, Line);
    Log.Count = 0;
    LeaveCriticalSection(&Log.Lock);
}

static ULONG UpdatesBeforeEnd(void)
{
    ULONG i, Count = 0;

    EnterCriticalSection(&Log.Lock);
    for (i = 0; i < Log.Count; i++)
    {
        if (Log.Events[i].Event == MF_MEDIA_ENGINE_EVENT_PLAYING)
            Count = 0;
        else if (Log.Events[i].Event == MF_MEDIA_ENGINE_EVENT_TIMEUPDATE)
            Count++;
    }
    ok(i > 1 && Log.Events[i - 2].Event == MF_MEDIA_ENGINE_EVENT_TIMEUPDATE, "No time update at the end\n");
    LeaveCriticalSection(&Log.Lock);
    return Count;
}

static void CheckError(HRESULT Status)
{
    ULONG i;

    for (i = 0; i < Log.Count && Log.Events[i].Event != MF_MEDIA_ENGINE_EVENT_ERROR; i++);
    ok(i < Log.Count, "No error event\n");
    if (i == Log.Count)
        return;
    ok(Log.Events[i].Param1 == MF_MEDIA_ENGINE_ERR_SRC_NOT_SUPPORTED, "Unexpected error %#Ix\n",
       (size_t)Log.Events[i].Param1);
    ok_hr(Log.Events[i].Param2, Status);
    ok_int(Log.Events[i].Network, MF_MEDIA_ENGINE_NETWORK_NO_SOURCE);
    ok_int(Log.Events[i].Ready, MF_MEDIA_ENGINE_READY_HAVE_NOTHING);
}

static RECORDER *Open(const char *Name, BOOL Seekable, BOOL Valid, BOOL Closed, BOOL AutoPlay, IMFMediaEngineEx **Engine)
{
    RECORDER *Recorder;
    BSTR Url;

    winetest_push_context("%s", Name);
    Log.Count = 0;
    Log.Engine = CreateEngine();
    if (!Log.Engine)
    {
        winetest_pop_context();
        return NULL;
    }
    Recorder = malloc(sizeof(*Recorder));
    InitRecorder(Recorder, MFBYTESTREAM_IS_READABLE | (Seekable ? MFBYTESTREAM_IS_SEEKABLE : 0));
    if (Valid)
        FillVideo(Recorder, BI_RGB, 32, 64);
    else
        Recorder->Length = 0x1000;
    Recorder->FailClosed = TRUE;
    if (Closed)
        IMFByteStream_Close(&Recorder->IMFByteStream_iface);

    ok_hr(IMFMediaEngine_QueryInterface(Log.Engine, &IID_IMFMediaEngineEx, (void **)Engine), S_OK);
    if (AutoPlay)
        ok_hr(IMFMediaEngineEx_SetAutoPlay(*Engine, TRUE), S_OK);
    Url = SysAllocString(L"video.avi");
    ok_hr(IMFMediaEngineEx_SetSourceFromByteStream(*Engine, &Recorder->IMFByteStream_iface, Url), S_OK);
    SysFreeString(Url);
    return Recorder;
}

static void Close(IMFMediaEngineEx *Engine)
{
    ok_hr(IMFMediaEngineEx_Shutdown(Engine), S_OK);
    IMFMediaEngine_Release(Log.Engine);
    Log.Engine = NULL;
    IMFMediaEngineEx_Release(Engine);
    winetest_pop_context();
}

#define EV(x) MF_MEDIA_ENGINE_EVENT_##x

static void TestPlayback(void)
{
    static const DWORD Load[] =
    {
        EV(PURGEQUEUEDEVENTS), EV(LOADSTART), EV(DURATIONCHANGE), EV(LOADEDMETADATA), EV(LOADEDDATA), EV(CANPLAY),
        EV(CANPLAYTHROUGH), EV(FIRSTFRAMEREADY), 0
    };
    static const DWORD Play[] = { EV(PLAY), EV(PLAYING), EV(ENDED), 0 };
    static const DWORD Again[] = { EV(SEEKING), EV(SEEKED), EV(PLAYING), EV(ENDED), 0 };
    static const DWORD Pause[] = { EV(SEEKING), EV(SEEKED), EV(PLAYING), EV(PAUSE), 0 };
    static const DWORD Resume[] = { EV(PLAY), EV(PLAYING), EV(SEEKING), EV(SEEKED), EV(ENDED), 0 };
    IMFMediaEngineEx *Engine;
    RECORDER *Recorder = Open("playback", TRUE, TRUE, FALSE, FALSE, &Engine);

    if (!Recorder)
        return;
    WaitFor(EV(FIRSTFRAMEREADY));
    CheckEvents("load", Load);
    ok_hr(IMFMediaEngineEx_Play(Engine), S_OK);
    WaitFor(EV(ENDED));
    ok(UpdatesBeforeEnd() >= 2, "No time updates\n");
    CheckEvents("play", Play);
    ok(!IMFMediaEngineEx_IsPaused(Engine) && IMFMediaEngineEx_IsEnded(Engine), "Not ended\n");

    ok_hr(IMFMediaEngineEx_Play(Engine), S_OK);
    WaitFor(EV(ENDED));
    CheckEvents("play after the end", Again);

    ok_hr(IMFMediaEngineEx_Play(Engine), S_OK);
    WaitFor(EV(PLAYING));
    ok_hr(IMFMediaEngineEx_Play(Engine), S_OK);
    ok_hr(IMFMediaEngineEx_Pause(Engine), S_OK);
    ok_hr(IMFMediaEngineEx_Pause(Engine), S_OK);
    WaitFor(EV(PAUSE));
    CheckEvents("play and pause", Pause);

    ok_hr(IMFMediaEngineEx_Play(Engine), S_OK);
    WaitFor(EV(PLAYING));
    ok_hr(IMFMediaEngineEx_SetCurrentTime(Engine, 0.3), S_OK);
    WaitFor(EV(ENDED));
    CheckEvents("resume and seek", Resume);

    Close(Engine);
    ok_long(Recorder->Closes, 0);
}

static void TestAutoPlay(void)
{
    static const DWORD Play[] =
    {
        EV(PURGEQUEUEDEVENTS), EV(LOADSTART), EV(DURATIONCHANGE), EV(LOADEDMETADATA), EV(LOADEDDATA), EV(CANPLAY),
        EV(CANPLAYTHROUGH), EV(PLAY), EV(FIRSTFRAMEREADY), EV(PLAYING), EV(ENDED), 0
    };
    IMFMediaEngineEx *Engine;
    RECORDER *Recorder = Open("autoplay", TRUE, TRUE, FALSE, TRUE, &Engine);

    if (!Recorder)
        return;
    WaitFor(EV(ENDED));
    CheckEvents("play", Play);
    Close(Engine);
    ok_long(Recorder->Closes, 0);
}

static void TestError(const char *Name, BOOL Seekable, BOOL Closed, HRESULT Status)
{
    static const DWORD Load[] = { EV(PURGEQUEUEDEVENTS), EV(LOADSTART), EV(ERROR), 0 };
    static const DWORD Play[] = { EV(PLAY), EV(WAITING), 0 };
    IMFMediaEngineEx *Engine;
    RECORDER *Recorder = Open(Name, Seekable, FALSE, Closed, FALSE, &Engine);

    if (!Recorder)
        return;
    WaitFor(EV(ERROR));
    CheckError(Status);
    CheckEvents("load", Load);
    ok_hr(IMFMediaEngineEx_Play(Engine), S_OK);
    WaitFor(EV(WAITING));
    CheckEvents("play", Play);
    Close(Engine);
    ok_long(Recorder->Closes, Closed);
}

static void TestLoop(void)
{
    static const DWORD Loop[] = { EV(PLAY), EV(PLAYING), EV(SEEKING), EV(SEEKED), 0 };
    IMFMediaEngineEx *Engine;
    RECORDER *Recorder = Open("loop", TRUE, TRUE, FALSE, FALSE, &Engine);

    if (!Recorder)
        return;
    WaitFor(EV(FIRSTFRAMEREADY));
    Log.Count = 0;
    ok_hr(IMFMediaEngineEx_SetLoop(Engine, TRUE), S_OK);
    ok_hr(IMFMediaEngineEx_Play(Engine), S_OK);
    WaitFor(EV(SEEKED));
    CheckEvents("loop", Loop);
    Close(Engine);
}

START_TEST(EngineEvents)
{
    HRESULT hr;

    InitializeCriticalSection(&Log.Lock);
    Log.Signal = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok_hr(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
    hr = MFStartup(MF_VERSION, MFSTARTUP_FULL);
    ok_hr(hr, S_OK);
    if (FAILED(hr))
        return;

    TestPlayback();
    TestError("garbage", TRUE, FALSE, MF_E_UNSUPPORTED_BYTESTREAM_TYPE);
    TestError("closed", TRUE, TRUE, MF_E_INVALIDREQUEST);
    TestError("closed, not seekable", FALSE, TRUE, MF_E_INVALIDREQUEST);
    TestLoop();
    TestAutoPlay();

    ok_hr(MFShutdown(), S_OK);
    CoUninitialize();
}
