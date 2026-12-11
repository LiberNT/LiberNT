/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the global system media transport controls session manager
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winrt_apitest.h"

#define WIDL_using_Windows_Media
#define WIDL_using_Windows_Media_Control
#define WIDL_using_Windows_Storage_Streams
#include <windows.media.h>
#include <windows.media.control.h>
#include <systemmediatransportcontrolsinterop.h>

typedef struct _TEST_COMPLETED
{
    IAsyncOperationCompletedHandler_IInspectable IAsyncOperationCompletedHandler_IInspectable_iface;
    LONG Ref;
    HANDLE Event;
    AsyncStatus Status;
    LONG Calls;
} TEST_COMPLETED;

static TEST_COMPLETED *
CompletedFromIface(IAsyncOperationCompletedHandler_IInspectable *Iface)
{
    return CONTAINING_RECORD(Iface, TEST_COMPLETED, IAsyncOperationCompletedHandler_IInspectable_iface);
}

static HRESULT WINAPI
Completed_QueryInterface(IAsyncOperationCompletedHandler_IInspectable *Iface, REFIID Iid, void **Out)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IAgileObject))
    {
        *Out = Iface;
        InterlockedIncrement(&CompletedFromIface(Iface)->Ref);
        return S_OK;
    }
    *Out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Completed_AddRef(IAsyncOperationCompletedHandler_IInspectable *Iface)
{
    return InterlockedIncrement(&CompletedFromIface(Iface)->Ref);
}

static ULONG WINAPI
Completed_Release(IAsyncOperationCompletedHandler_IInspectable *Iface)
{
    TEST_COMPLETED *Completed = CompletedFromIface(Iface);
    ULONG Ref = InterlockedDecrement(&Completed->Ref);

    if (!Ref)
    {
        CloseHandle(Completed->Event);
        HeapFree(GetProcessHeap(), 0, Completed);
    }
    return Ref;
}

static HRESULT WINAPI
Completed_Invoke(IAsyncOperationCompletedHandler_IInspectable *Iface, IAsyncOperation_IInspectable *Operation,
                 AsyncStatus Status)
{
    TEST_COMPLETED *Completed = CompletedFromIface(Iface);

    Completed->Status = Status;
    InterlockedIncrement(&Completed->Calls);
    SetEvent(Completed->Event);
    return S_OK;
}

static IAsyncOperationCompletedHandler_IInspectableVtbl CompletedVtbl =
{
    Completed_QueryInterface,
    Completed_AddRef,
    Completed_Release,
    Completed_Invoke,
};

static AsyncStatus
AwaitOperation(void *Operation)
{
    TEST_COMPLETED *Completed = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Completed));
    AsyncStatus Status;
    HRESULT hr;

    if (!Completed)
        return Error;
    Completed->IAsyncOperationCompletedHandler_IInspectable_iface.lpVtbl = &CompletedVtbl;
    Completed->Ref = 1;
    Completed->Event = CreateEventW(NULL, TRUE, FALSE, NULL);
    Completed->Status = Error;
    hr = IAsyncOperation_IInspectable_put_Completed((IAsyncOperation_IInspectable *)Operation,
                                                    &Completed->IAsyncOperationCompletedHandler_IInspectable_iface);
    ok(hr == S_OK, "put_Completed returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        WaitForSingleObject(Completed->Event, INFINITE);
    ok(Completed->Calls == 1, "The completed handler ran %ld times\n", Completed->Calls);
    Status = Completed->Status;
    Completed_Release(&Completed->IAsyncOperationCompletedHandler_IInspectable_iface);
    return Status;
}

typedef struct _TEST_BUTTONS
{
    ITypedEventHandler_SystemMediaTransportControls_SystemMediaTransportControlsButtonPressedEventArgs
        ITypedEventHandler_SystemMediaTransportControls_SystemMediaTransportControlsButtonPressedEventArgs_iface;
    LONG Ref;
    LONG Calls;
    SystemMediaTransportControlsButton Button;
} TEST_BUTTONS;

static TEST_BUTTONS *
ButtonsFromIface(ITypedEventHandler_SystemMediaTransportControls_SystemMediaTransportControlsButtonPressedEventArgs *Iface)
{
    return CONTAINING_RECORD(Iface, TEST_BUTTONS,
                             ITypedEventHandler_SystemMediaTransportControls_SystemMediaTransportControlsButtonPressedEventArgs_iface);
}

static HRESULT WINAPI
Buttons_QueryInterface(ITypedEventHandler_SystemMediaTransportControls_SystemMediaTransportControlsButtonPressedEventArgs *Iface,
                       REFIID Iid, void **Out)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IAgileObject))
    {
        *Out = Iface;
        InterlockedIncrement(&ButtonsFromIface(Iface)->Ref);
        return S_OK;
    }
    *Out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Buttons_AddRef(ITypedEventHandler_SystemMediaTransportControls_SystemMediaTransportControlsButtonPressedEventArgs *Iface)
{
    return InterlockedIncrement(&ButtonsFromIface(Iface)->Ref);
}

static ULONG WINAPI
Buttons_Release(ITypedEventHandler_SystemMediaTransportControls_SystemMediaTransportControlsButtonPressedEventArgs *Iface)
{
    return InterlockedDecrement(&ButtonsFromIface(Iface)->Ref);
}

static HRESULT WINAPI
Buttons_Invoke(ITypedEventHandler_SystemMediaTransportControls_SystemMediaTransportControlsButtonPressedEventArgs *Iface,
               ISystemMediaTransportControls *Sender, ISystemMediaTransportControlsButtonPressedEventArgs *Args)
{
    TEST_BUTTONS *Buttons = ButtonsFromIface(Iface);

    InterlockedIncrement(&Buttons->Calls);
    ISystemMediaTransportControlsButtonPressedEventArgs_get_Button(Args, &Buttons->Button);
    return S_OK;
}

static ITypedEventHandler_SystemMediaTransportControls_SystemMediaTransportControlsButtonPressedEventArgsVtbl ButtonsVtbl =
{
    Buttons_QueryInterface,
    Buttons_AddRef,
    Buttons_Release,
    Buttons_Invoke,
};

static VOID
PumpMessages(VOID)
{
    MSG Message;

    while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&Message);
}

static BOOL
IsHString(HSTRING String, const WCHAR *Expected)
{
    const WCHAR *Buffer = WindowsGetStringRawBuffer(String, NULL);

    return !wcscmp(Buffer ? Buffer : L"", Expected);
}

static ISystemMediaTransportControls *
CreateTransportControls(HWND Window)
{
    ISystemMediaTransportControlsInterop *Interop = NULL;
    ISystemMediaTransportControls *Controls = NULL;
    ISystemMediaTransportControls2 *Controls2 = NULL;
    ISystemMediaTransportControlsDisplayUpdater *Updater = NULL;
    IMusicDisplayProperties *Music = NULL;
    ISystemMediaTransportControlsTimelineProperties *Timeline = NULL;
    IInspectable *Instance = NULL;
    HSTRING String;
    TimeSpan Span;
    HRESULT hr;

    hr = GetFactory(RuntimeClass_Windows_Media_SystemMediaTransportControls, &IID_ISystemMediaTransportControlsInterop,
                    (void **)&Interop);
    ok(hr == S_OK, "The transport controls interop factory returned 0x%lx\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = ISystemMediaTransportControlsInterop_GetForWindow(Interop, Window, &IID_ISystemMediaTransportControls,
                                                           (void **)&Controls);
    ISystemMediaTransportControlsInterop_Release(Interop);
    ok(hr == S_OK, "GetForWindow returned 0x%lx\n", hr);
    if (FAILED(hr))
        return NULL;
    ISystemMediaTransportControls_put_IsEnabled(Controls, TRUE);
    ISystemMediaTransportControls_put_IsPlayEnabled(Controls, TRUE);
    ISystemMediaTransportControls_put_IsPauseEnabled(Controls, TRUE);
    ISystemMediaTransportControls_put_IsNextEnabled(Controls, TRUE);
    ISystemMediaTransportControls_put_PlaybackStatus(Controls, MediaPlaybackStatus_Playing);
    if (SUCCEEDED(ISystemMediaTransportControls_get_DisplayUpdater(Controls, &Updater)))
    {
        ISystemMediaTransportControlsDisplayUpdater_put_Type(Updater, MediaPlaybackType_Music);
        if (SUCCEEDED(ISystemMediaTransportControlsDisplayUpdater_get_MusicProperties(Updater, &Music)))
        {
            String = CreateHString(L"Sunrise over the Harbour");
            IMusicDisplayProperties_put_Title(Music, String);
            WindowsDeleteString(String);
            String = CreateHString(L"LiberNT Ensemble");
            IMusicDisplayProperties_put_Artist(Music, String);
            WindowsDeleteString(String);
            IMusicDisplayProperties_Release(Music);
        }
        ISystemMediaTransportControlsDisplayUpdater_Update(Updater);
        ISystemMediaTransportControlsDisplayUpdater_Release(Updater);
    }
    if (SUCCEEDED(ISystemMediaTransportControls_QueryInterface(Controls, &IID_ISystemMediaTransportControls2,
                                                               (void **)&Controls2)))
    {
        ISystemMediaTransportControls2_put_ShuffleEnabled(Controls2, TRUE);
        ISystemMediaTransportControls2_put_AutoRepeatMode(Controls2, MediaPlaybackAutoRepeatMode_List);
        String = CreateHString(RuntimeClass_Windows_Media_SystemMediaTransportControlsTimelineProperties);
        if (SUCCEEDED(RoActivateInstance(String, &Instance)) &&
            SUCCEEDED(IInspectable_QueryInterface(Instance, &IID_ISystemMediaTransportControlsTimelineProperties,
                                                  (void **)&Timeline)))
        {
            Span.Duration = 2250000000;
            ISystemMediaTransportControlsTimelineProperties_put_EndTime(Timeline, Span);
            ISystemMediaTransportControlsTimelineProperties_put_MaxSeekTime(Timeline, Span);
            Span.Duration = 600000000;
            ISystemMediaTransportControlsTimelineProperties_put_Position(Timeline, Span);
            ISystemMediaTransportControls2_UpdateTimelineProperties(Controls2, Timeline);
            ISystemMediaTransportControlsTimelineProperties_Release(Timeline);
        }
        if (Instance)
            IInspectable_Release(Instance);
        WindowsDeleteString(String);
        ISystemMediaTransportControls2_Release(Controls2);
    }
    return Controls;
}

static IGlobalSystemMediaTransportControlsSession *
FindOwnSession(IGlobalSystemMediaTransportControlsSessionManager *Manager, const WCHAR *AppId, UINT32 *Count)
{
    IVectorView_GlobalSystemMediaTransportControlsSession *Sessions = NULL;
    IGlobalSystemMediaTransportControlsSession *Session, *Found = NULL;
    UINT32 Size = 0;
    HSTRING Id;
    HRESULT hr;

    *Count = 0;
    hr = IGlobalSystemMediaTransportControlsSessionManager_GetSessions(Manager, &Sessions);
    ok(hr == S_OK, "GetSessions returned 0x%lx\n", hr);
    if (FAILED(hr))
        return NULL;
    IVectorView_GlobalSystemMediaTransportControlsSession_get_Size(Sessions, &Size);
    for (UINT32 Index = 0; Index < Size; Index++)
    {
        if (FAILED(IVectorView_GlobalSystemMediaTransportControlsSession_GetAt(Sessions, Index, &Session)))
            continue;
        Id = NULL;
        IGlobalSystemMediaTransportControlsSession_get_SourceAppUserModelId(Session, &Id);
        if (IsHString(Id, AppId))
        {
            (*Count)++;
            if (!Found)
            {
                Found = Session;
                IGlobalSystemMediaTransportControlsSession_AddRef(Found);
            }
        }
        WindowsDeleteString(Id);
        IGlobalSystemMediaTransportControlsSession_Release(Session);
    }
    IVectorView_GlobalSystemMediaTransportControlsSession_Release(Sessions);
    return Found;
}

static VOID
TestMediaProperties(IGlobalSystemMediaTransportControlsSession *Session)
{
    IAsyncOperation_GlobalSystemMediaTransportControlsSessionMediaProperties *Operation = NULL;
    IGlobalSystemMediaTransportControlsSessionMediaProperties *Properties = NULL;
    IVectorView_HSTRING *Genres = NULL;
    IReference_MediaPlaybackType *Type = NULL;
    IRandomAccessStreamReference *Thumbnail = (IRandomAccessStreamReference *)0xdeadbeef;
    MediaPlaybackType TypeValue = MediaPlaybackType_Unknown;
    UINT32 Size = 1;
    INT32 Track = -1;
    HSTRING String;
    HRESULT hr;

    hr = IGlobalSystemMediaTransportControlsSession_TryGetMediaPropertiesAsync(Session, &Operation);
    ok(hr == S_OK, "TryGetMediaPropertiesAsync returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;
    ok(AwaitOperation(Operation) == Completed, "Reading the media properties did not complete\n");
    hr = IAsyncOperation_GlobalSystemMediaTransportControlsSessionMediaProperties_GetResults(Operation, &Properties);
    ok(hr == S_OK && Properties, "GetResults returned 0x%lx, %p\n", hr, Properties);
    IAsyncOperation_GlobalSystemMediaTransportControlsSessionMediaProperties_Release(Operation);
    if (!Properties)
        return;
    String = NULL;
    IGlobalSystemMediaTransportControlsSessionMediaProperties_get_Title(Properties, &String);
    ok(IsHString(String, L"Sunrise over the Harbour"), "The title is %ls\n", WindowsGetStringRawBuffer(String, NULL));
    WindowsDeleteString(String);
    String = NULL;
    IGlobalSystemMediaTransportControlsSessionMediaProperties_get_Artist(Properties, &String);
    ok(IsHString(String, L"LiberNT Ensemble"), "The artist is %ls\n", WindowsGetStringRawBuffer(String, NULL));
    WindowsDeleteString(String);
    String = NULL;
    hr = IGlobalSystemMediaTransportControlsSessionMediaProperties_get_AlbumTitle(Properties, &String);
    ok(hr == S_OK && IsHString(String, L""), "The album title is 0x%lx %ls\n", hr, WindowsGetStringRawBuffer(String, NULL));
    WindowsDeleteString(String);
    hr = IGlobalSystemMediaTransportControlsSessionMediaProperties_get_TrackNumber(Properties, &Track);
    ok(hr == S_OK && Track == 0, "The track number is 0x%lx %d\n", hr, Track);
    hr = IGlobalSystemMediaTransportControlsSessionMediaProperties_get_Genres(Properties, &Genres);
    ok(hr == S_OK && Genres, "Genres returned 0x%lx %p\n", hr, Genres);
    if (Genres)
    {
        IVectorView_HSTRING_get_Size(Genres, &Size);
        ok(Size == 0, "%u genres\n", Size);
        IVectorView_HSTRING_Release(Genres);
    }
    hr = IGlobalSystemMediaTransportControlsSessionMediaProperties_get_PlaybackType(Properties, &Type);
    ok(hr == S_OK && Type, "PlaybackType returned 0x%lx %p\n", hr, Type);
    if (Type)
    {
        IReference_MediaPlaybackType_get_Value(Type, &TypeValue);
        ok(TypeValue == MediaPlaybackType_Music, "The playback type is %d\n", TypeValue);
        IReference_MediaPlaybackType_Release(Type);
    }
    hr = IGlobalSystemMediaTransportControlsSessionMediaProperties_get_Thumbnail(Properties, &Thumbnail);
    ok(hr == S_OK && !Thumbnail, "Thumbnail returned 0x%lx %p\n", hr, Thumbnail);
    IGlobalSystemMediaTransportControlsSessionMediaProperties_Release(Properties);
}

static VOID
TestPlaybackInfo(IGlobalSystemMediaTransportControlsSession *Session)
{
    IGlobalSystemMediaTransportControlsSessionPlaybackInfo *Info = NULL;
    IGlobalSystemMediaTransportControlsSessionPlaybackControls *Controls = NULL;
    IGlobalSystemMediaTransportControlsSessionTimelineProperties *Timeline = NULL;
    GlobalSystemMediaTransportControlsSessionPlaybackStatus Status = GlobalSystemMediaTransportControlsSessionPlaybackStatus_Closed;
    IReference_boolean *Shuffle = NULL;
    IReference_MediaPlaybackAutoRepeatMode *Repeat = NULL;
    MediaPlaybackAutoRepeatMode RepeatValue = MediaPlaybackAutoRepeatMode_None;
    boolean Value = FALSE, Play = FALSE, Pause = FALSE, Next = FALSE, Previous = TRUE, Stop = TRUE;
    TimeSpan Span;
    HRESULT hr;

    hr = IGlobalSystemMediaTransportControlsSession_GetPlaybackInfo(Session, &Info);
    ok(hr == S_OK && Info, "GetPlaybackInfo returned 0x%lx %p\n", hr, Info);
    if (Info)
    {
        IGlobalSystemMediaTransportControlsSessionPlaybackInfo_get_PlaybackStatus(Info, &Status);
        ok(Status == GlobalSystemMediaTransportControlsSessionPlaybackStatus_Playing, "The playback status is %d\n", Status);
        hr = IGlobalSystemMediaTransportControlsSessionPlaybackInfo_get_Controls(Info, &Controls);
        ok(hr == S_OK && Controls, "Controls returned 0x%lx %p\n", hr, Controls);
        if (Controls)
        {
            IGlobalSystemMediaTransportControlsSessionPlaybackControls_get_IsPlayEnabled(Controls, &Play);
            IGlobalSystemMediaTransportControlsSessionPlaybackControls_get_IsPauseEnabled(Controls, &Pause);
            IGlobalSystemMediaTransportControlsSessionPlaybackControls_get_IsNextEnabled(Controls, &Next);
            IGlobalSystemMediaTransportControlsSessionPlaybackControls_get_IsPreviousEnabled(Controls, &Previous);
            IGlobalSystemMediaTransportControlsSessionPlaybackControls_get_IsStopEnabled(Controls, &Stop);
            ok(Play && Pause && Next && !Previous && !Stop, "Play %d pause %d next %d previous %d stop %d\n", Play, Pause,
               Next, Previous, Stop);
            IGlobalSystemMediaTransportControlsSessionPlaybackControls_Release(Controls);
        }
        hr = IGlobalSystemMediaTransportControlsSessionPlaybackInfo_get_IsShuffleActive(Info, &Shuffle);
        ok(hr == S_OK && Shuffle, "IsShuffleActive returned 0x%lx %p\n", hr, Shuffle);
        if (Shuffle)
        {
            IReference_boolean_get_Value(Shuffle, &Value);
            ok(Value == TRUE, "Shuffle is %d\n", Value);
            IReference_boolean_Release(Shuffle);
        }
        hr = IGlobalSystemMediaTransportControlsSessionPlaybackInfo_get_AutoRepeatMode(Info, &Repeat);
        ok(hr == S_OK && Repeat, "AutoRepeatMode returned 0x%lx %p\n", hr, Repeat);
        if (Repeat)
        {
            IReference_MediaPlaybackAutoRepeatMode_get_Value(Repeat, &RepeatValue);
            ok(RepeatValue == MediaPlaybackAutoRepeatMode_List, "The repeat mode is %d\n", RepeatValue);
            IReference_MediaPlaybackAutoRepeatMode_Release(Repeat);
        }
        IGlobalSystemMediaTransportControlsSessionPlaybackInfo_Release(Info);
    }
    hr = IGlobalSystemMediaTransportControlsSession_GetTimelineProperties(Session, &Timeline);
    ok(hr == S_OK && Timeline, "GetTimelineProperties returned 0x%lx %p\n", hr, Timeline);
    if (Timeline)
    {
        Span.Duration = -1;
        IGlobalSystemMediaTransportControlsSessionTimelineProperties_get_StartTime(Timeline, &Span);
        ok(Span.Duration == 0, "StartTime %I64d\n", Span.Duration);
        IGlobalSystemMediaTransportControlsSessionTimelineProperties_get_EndTime(Timeline, &Span);
        ok(Span.Duration == 2250000000, "EndTime %I64d\n", Span.Duration);
        IGlobalSystemMediaTransportControlsSessionTimelineProperties_get_MaxSeekTime(Timeline, &Span);
        ok(Span.Duration == 2250000000, "MaxSeekTime %I64d\n", Span.Duration);
        IGlobalSystemMediaTransportControlsSessionTimelineProperties_get_Position(Timeline, &Span);
        ok(Span.Duration == 600000000, "Position %I64d\n", Span.Duration);
        IGlobalSystemMediaTransportControlsSessionTimelineProperties_Release(Timeline);
    }
}

static boolean
AwaitBoolean(IAsyncOperation_boolean *Operation)
{
    boolean Result = 2;

    ok(AwaitOperation(Operation) == Completed, "The command did not complete\n");
    ok(IAsyncOperation_boolean_GetResults(Operation, &Result) == S_OK, "GetResults failed\n");
    IAsyncOperation_boolean_Release(Operation);
    return Result;
}

static VOID
TestCommands(IGlobalSystemMediaTransportControlsSession *Session, ISystemMediaTransportControls *Controls)
{
    TEST_BUTTONS Buttons = { { &ButtonsVtbl }, 1, 0, SystemMediaTransportControlsButton_Play };
    IAsyncOperation_boolean *Operation = NULL;
    EventRegistrationToken Token;
    HRESULT hr;

    hr = ISystemMediaTransportControls_add_ButtonPressed(
        Controls, &Buttons.ITypedEventHandler_SystemMediaTransportControls_SystemMediaTransportControlsButtonPressedEventArgs_iface,
        &Token);
    ok(hr == S_OK, "add_ButtonPressed returned 0x%lx\n", hr);
    hr = IGlobalSystemMediaTransportControlsSession_TryPauseAsync(Session, &Operation);
    ok(hr == S_OK, "TryPauseAsync returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        ok(AwaitBoolean(Operation) == TRUE, "Pausing a session whose pause button is enabled failed\n");
    PumpMessages();
    ok(Buttons.Calls == 1 && Buttons.Button == SystemMediaTransportControlsButton_Pause,
       "The application saw %ld presses, the last %d\n", Buttons.Calls, Buttons.Button);
    hr = IGlobalSystemMediaTransportControlsSession_TryStopAsync(Session, &Operation);
    ok(hr == S_OK, "TryStopAsync returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        ok(AwaitBoolean(Operation) == FALSE, "Stopping a session whose stop button is disabled succeeded\n");
    PumpMessages();
    ok(Buttons.Calls == 1, "The application saw %ld presses after a disabled stop\n", Buttons.Calls);
    ISystemMediaTransportControls_remove_ButtonPressed(Controls, Token);
}

START_TEST(MediaSessionManager)
{
    IGlobalSystemMediaTransportControlsSessionManagerStatics *Statics = NULL;
    IAsyncOperation_GlobalSystemMediaTransportControlsSessionManager *Operation = NULL;
    IGlobalSystemMediaTransportControlsSessionManager *Manager = NULL;
    IGlobalSystemMediaTransportControlsSession *Session, *Current = NULL;
    ISystemMediaTransportControls *Controls;
    WCHAR Path[MAX_PATH], *AppId;
    UINT32 Count;
    HSTRING Id = NULL;
    HWND Window;
    HRESULT hr;

    hr = RoInitialize(RO_INIT_MULTITHREADED);
    ok(hr == S_OK, "RoInitialize returned 0x%lx\n", hr);
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    AppId = wcsrchr(Path, L'\\') ? wcsrchr(Path, L'\\') + 1 : Path;
    Window = CreateWindowExW(0, L"STATIC", L"media", WS_POPUP, 0, 0, 10, 10, NULL, NULL, NULL, NULL);
    ok(Window != NULL, "CreateWindowExW failed\n");
    Controls = CreateTransportControls(Window);

    hr = GetFactory(RuntimeClass_Windows_Media_Control_GlobalSystemMediaTransportControlsSessionManager,
                    &IID_IGlobalSystemMediaTransportControlsSessionManagerStatics, (void **)&Statics);
    ok(hr == S_OK, "The session manager factory returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
    {
        hr = IGlobalSystemMediaTransportControlsSessionManagerStatics_RequestAsync(Statics, &Operation);
        ok(hr == S_OK, "RequestAsync returned 0x%lx\n", hr);
        IGlobalSystemMediaTransportControlsSessionManagerStatics_Release(Statics);
    }
    if (Operation)
    {
        ok(AwaitOperation(Operation) == Completed, "Requesting the session manager did not complete\n");
        hr = IAsyncOperation_GlobalSystemMediaTransportControlsSessionManager_GetResults(Operation, &Manager);
        ok(hr == S_OK && Manager, "GetResults returned 0x%lx %p\n", hr, Manager);
        IAsyncOperation_GlobalSystemMediaTransportControlsSessionManager_Release(Operation);
    }
    if (Manager && Controls)
    {
        Session = FindOwnSession(Manager, AppId, &Count);
        ok(Count == 1, "The process has %u sessions named %ls\n", Count, AppId);
        if (Session)
        {
            TestMediaProperties(Session);
            TestPlaybackInfo(Session);
            TestCommands(Session, Controls);
            IGlobalSystemMediaTransportControlsSession_Release(Session);
        }
        hr = IGlobalSystemMediaTransportControlsSessionManager_GetCurrentSession(Manager, &Current);
        ok(hr == S_OK && Current, "GetCurrentSession returned 0x%lx %p\n", hr, Current);
        if (Current)
        {
            IGlobalSystemMediaTransportControlsSession_get_SourceAppUserModelId(Current, &Id);
            ok(IsHString(Id, AppId), "The current session is %ls\n", WindowsGetStringRawBuffer(Id, NULL));
            WindowsDeleteString(Id);
            IGlobalSystemMediaTransportControlsSession_Release(Current);
        }
        ISystemMediaTransportControls_put_IsEnabled(Controls, FALSE);
        Session = FindOwnSession(Manager, AppId, &Count);
        ok(Count == 0, "A disabled session is still listed %u times\n", Count);
        if (Session)
            IGlobalSystemMediaTransportControlsSession_Release(Session);
    }
    if (Manager)
        IGlobalSystemMediaTransportControlsSessionManager_Release(Manager);
    if (Controls)
        ISystemMediaTransportControls_Release(Controls);
    DestroyWindow(Window);
    RoUninitialize();
}
