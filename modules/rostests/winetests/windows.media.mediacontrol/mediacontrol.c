/*
 * Copyright (C) 2023 Mohamad Al-Jaf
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
#define COBJMACROS
#include "initguid.h"
#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "winstring.h"

#include "roapi.h"

#define WIDL_using_Windows_Foundation
#define WIDL_using_Windows_Foundation_Collections
#include "windows.foundation.h"
#define WIDL_using_Windows_Media
#define WIDL_using_Windows_Storage_Streams
#include "windows.media.h"
#include "systemmediatransportcontrolsinterop.h"

#include "wine/test.h"

#ifdef __REACTOS__
#include "winuser.h"
#include <libernt/mediasession.h>
#endif

#define check_interface( obj, iid ) check_interface_( __LINE__, obj, iid )
static void check_interface_( unsigned int line, void *obj, const IID *iid )
{
    IUnknown *iface = obj;
    IUnknown *unk;
    HRESULT hr;

    hr = IUnknown_QueryInterface( iface, iid, (void **)&unk );
    ok_(__FILE__, line)( hr == S_OK, "got hr %#lx.\n", hr );
    IUnknown_Release( unk );
}

static void check_interface_GetForWindow( void *media_control_interop_statics, HWND window, const IID *iid )
{
    ISystemMediaTransportControls *media_control_statics = NULL;
    HRESULT hr;

    hr = ISystemMediaTransportControlsInterop_GetForWindow( media_control_interop_statics, window, iid, (void **)&media_control_statics );
    ok( hr == S_OK || broken(hr == 0x80070578) /* Win8 */, "got hr %#lx.\n", hr );
    if (media_control_statics) ISystemMediaTransportControls_Release( media_control_statics );
}

#ifdef __REACTOS__
struct request_handler_test
{
    ITypedEventHandler_SystemMediaTransportControls_ShuffleEnabledChangeRequestedEventArgs iface;
    LONG ref;
    MEDIA_SESSION_REQUEST kind;
    LONG calls;
    ISystemMediaTransportControls *sender;
    HRESULT args_hr;
    boolean shuffle;
    MediaPlaybackAutoRepeatMode repeat;
    TimeSpan position;
};

static struct request_handler_test *impl_from_request_handler( ITypedEventHandler_SystemMediaTransportControls_ShuffleEnabledChangeRequestedEventArgs *iface )
{
    return CONTAINING_RECORD( iface, struct request_handler_test, iface );
}

static HRESULT WINAPI request_handler_QueryInterface( ITypedEventHandler_SystemMediaTransportControls_ShuffleEnabledChangeRequestedEventArgs *iface,
                                                      REFIID iid, void **out )
{
    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IAgileObject ))
    {
        *out = iface;
        InterlockedIncrement( &impl_from_request_handler( iface )->ref );
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI request_handler_AddRef( ITypedEventHandler_SystemMediaTransportControls_ShuffleEnabledChangeRequestedEventArgs *iface )
{
    return InterlockedIncrement( &impl_from_request_handler( iface )->ref );
}

static ULONG WINAPI request_handler_Release( ITypedEventHandler_SystemMediaTransportControls_ShuffleEnabledChangeRequestedEventArgs *iface )
{
    return InterlockedDecrement( &impl_from_request_handler( iface )->ref );
}

static HRESULT WINAPI request_handler_Invoke( ITypedEventHandler_SystemMediaTransportControls_ShuffleEnabledChangeRequestedEventArgs *iface,
                                              ISystemMediaTransportControls *sender, IShuffleEnabledChangeRequestedEventArgs *args )
{
    struct request_handler_test *impl = impl_from_request_handler( iface );
    IInspectable *typed = NULL;

    impl->calls++;
    impl->sender = sender;
    switch (impl->kind)
    {
    case MEDIA_SESSION_REQUEST_POSITION:
        impl->args_hr = IInspectable_QueryInterface( (IInspectable *)args, &IID_IPlaybackPositionChangeRequestedEventArgs, (void **)&typed );
        if (typed) impl->args_hr = IPlaybackPositionChangeRequestedEventArgs_get_RequestedPlaybackPosition( (IPlaybackPositionChangeRequestedEventArgs *)typed, &impl->position );
        break;
    case MEDIA_SESSION_REQUEST_SHUFFLE:
        impl->args_hr = IInspectable_QueryInterface( (IInspectable *)args, &IID_IShuffleEnabledChangeRequestedEventArgs, (void **)&typed );
        if (typed) impl->args_hr = IShuffleEnabledChangeRequestedEventArgs_get_RequestedShuffleEnabled( (IShuffleEnabledChangeRequestedEventArgs *)typed, &impl->shuffle );
        break;
    default:
        impl->args_hr = IInspectable_QueryInterface( (IInspectable *)args, &IID_IAutoRepeatModeChangeRequestedEventArgs, (void **)&typed );
        if (typed) impl->args_hr = IAutoRepeatModeChangeRequestedEventArgs_get_RequestedAutoRepeatMode( (IAutoRepeatModeChangeRequestedEventArgs *)typed, &impl->repeat );
        break;
    }
    if (typed) IInspectable_Release( typed );
    return S_OK;
}

static const ITypedEventHandler_SystemMediaTransportControls_ShuffleEnabledChangeRequestedEventArgsVtbl request_handler_vtbl =
{
    request_handler_QueryInterface,
    request_handler_AddRef,
    request_handler_Release,
    request_handler_Invoke,
};

static HWND find_media_session(void)
{
    HWND session = NULL;
    DWORD pid;

    while ((session = FindWindowExW( HWND_MESSAGE, session, L"LiberNTMediaSession", NULL )))
    {
        GetWindowThreadProcessId( session, &pid );
        if (pid == GetCurrentProcessId()) break;
    }
    return session;
}

static void test_TransportControlsRequests( ISystemMediaTransportControls *media_control, ISystemMediaTransportControls2 *media_control2 )
{
    struct request_handler_test position = {{&request_handler_vtbl}, 1, MEDIA_SESSION_REQUEST_POSITION};
    struct request_handler_test shuffle = {{&request_handler_vtbl}, 1, MEDIA_SESSION_REQUEST_SHUFFLE};
    struct request_handler_test repeat = {{&request_handler_vtbl}, 1, MEDIA_SESSION_REQUEST_REPEAT};
    EventRegistrationToken position_token, shuffle_token, repeat_token;
    UINT request = RegisterWindowMessageW( MEDIA_SESSION_REQUEST_MESSAGE );
    HWND session = find_media_session();
    boolean value;
    HRESULT hr;

    ok( session != NULL, "no media session window.\n" );
    if (!session) return;
    ok( GetPropW( session, L"LiberNTMediaShuffle" ) == (HANDLE)2, "got shuffle prop %p.\n", GetPropW( session, L"LiberNTMediaShuffle" ) );
    ok( GetPropW( session, L"LiberNTMediaRepeat" ) == (HANDLE)3, "got repeat prop %p.\n", GetPropW( session, L"LiberNTMediaRepeat" ) );
    ok( GetPropW( session, L"LiberNTMediaLength" ) == (HANDLE)225000, "got length prop %p.\n", GetPropW( session, L"LiberNTMediaLength" ) );
    ok( GetPropW( session, L"LiberNTMediaPosition" ) == (HANDLE)120000, "got position prop %p.\n", GetPropW( session, L"LiberNTMediaPosition" ) );

    hr = ISystemMediaTransportControls2_add_PlaybackPositionChangeRequested( media_control2,
        (ITypedEventHandler_SystemMediaTransportControls_PlaybackPositionChangeRequestedEventArgs *)&position.iface, &position_token );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls2_add_ShuffleEnabledChangeRequested( media_control2, &shuffle.iface, &shuffle_token );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls2_add_AutoRepeatModeChangeRequested( media_control2,
        (ITypedEventHandler_SystemMediaTransportControls_AutoRepeatModeChangeRequestedEventArgs *)&repeat.iface, &repeat_token );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( shuffle.ref == 2, "got ref %ld.\n", shuffle.ref );

    shuffle.shuffle = TRUE;
    SendMessageW( session, request, MEDIA_SESSION_REQUEST_SHUFFLE, FALSE );
    ok( shuffle.calls == 1, "got %ld shuffle calls.\n", shuffle.calls );
    ok( shuffle.args_hr == S_OK, "got hr %#lx.\n", shuffle.args_hr );
    ok( shuffle.shuffle == FALSE, "got requested shuffle %d.\n", shuffle.shuffle );
    ok( shuffle.sender == media_control, "got sender %p.\n", shuffle.sender );
    ok( repeat.calls == 0 && position.calls == 0, "got %ld repeat and %ld position calls.\n", repeat.calls, position.calls );
    value = FALSE;
    hr = ISystemMediaTransportControls2_get_ShuffleEnabled( media_control2, &value );
    ok( hr == S_OK && value == TRUE, "a request changed ShuffleEnabled to %d.\n", value );

    SendMessageW( session, request, MEDIA_SESSION_REQUEST_REPEAT, MediaPlaybackAutoRepeatMode_Track );
    ok( repeat.calls == 1, "got %ld repeat calls.\n", repeat.calls );
    ok( repeat.args_hr == S_OK, "got hr %#lx.\n", repeat.args_hr );
    ok( repeat.repeat == MediaPlaybackAutoRepeatMode_Track, "got requested repeat %d.\n", repeat.repeat );
    ok( shuffle.calls == 1 && position.calls == 0, "got %ld shuffle and %ld position calls.\n", shuffle.calls, position.calls );

    SendMessageW( session, request, MEDIA_SESSION_REQUEST_POSITION, 90000 );
    ok( position.calls == 1, "got %ld position calls.\n", position.calls );
    ok( position.args_hr == S_OK, "got hr %#lx.\n", position.args_hr );
    ok( position.position.Duration == 900000000, "got requested position %I64d.\n", position.position.Duration );
    ok( shuffle.calls == 1 && repeat.calls == 1, "got %ld shuffle and %ld repeat calls.\n", shuffle.calls, repeat.calls );

    hr = ISystemMediaTransportControls2_remove_PlaybackPositionChangeRequested( media_control2, position_token );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls2_remove_ShuffleEnabledChangeRequested( media_control2, shuffle_token );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls2_remove_AutoRepeatModeChangeRequested( media_control2, repeat_token );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( shuffle.ref == 1 && repeat.ref == 1 && position.ref == 1, "got refs %ld %ld %ld.\n", shuffle.ref, repeat.ref, position.ref );
    SendMessageW( session, request, MEDIA_SESSION_REQUEST_SHUFFLE, TRUE );
    ok( shuffle.calls == 1, "a removed handler was called, %ld calls.\n", shuffle.calls );
}

static void test_TransportControls2( ISystemMediaTransportControls *media_control )
{
    ISystemMediaTransportControlsTimelineProperties *timeline = NULL;
    ISystemMediaTransportControls2 *media_control2 = NULL;
    MediaPlaybackAutoRepeatMode repeat_mode;
    IInspectable *inspectable;
    TimeSpan span;
    boolean value;
    HSTRING str;
    DOUBLE rate;
    HRESULT hr;

    hr = ISystemMediaTransportControls_QueryInterface( media_control, &IID_ISystemMediaTransportControls2, (void **)&media_control2 );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    if (FAILED(hr)) return;

    hr = ISystemMediaTransportControls2_put_AutoRepeatMode( media_control2, MediaPlaybackAutoRepeatMode_List );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    repeat_mode = -1;
    hr = ISystemMediaTransportControls2_get_AutoRepeatMode( media_control2, &repeat_mode );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( repeat_mode == MediaPlaybackAutoRepeatMode_List, "got repeat_mode %d.\n", repeat_mode );

    hr = ISystemMediaTransportControls2_put_ShuffleEnabled( media_control2, TRUE );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    value = FALSE;
    hr = ISystemMediaTransportControls2_get_ShuffleEnabled( media_control2, &value );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( value == TRUE, "got value %d.\n", value );

    hr = ISystemMediaTransportControls2_put_PlaybackRate( media_control2, 1.5 );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    rate = 0.0;
    hr = ISystemMediaTransportControls2_get_PlaybackRate( media_control2, &rate );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( rate == 1.5, "got rate %f.\n", rate );

    hr = WindowsCreateString( RuntimeClass_Windows_Media_SystemMediaTransportControlsTimelineProperties,
                              wcslen( RuntimeClass_Windows_Media_SystemMediaTransportControlsTimelineProperties ), &str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = RoActivateInstance( str, &inspectable );
    WindowsDeleteString( str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    if (SUCCEEDED(hr))
    {
        hr = IInspectable_QueryInterface( inspectable, &IID_ISystemMediaTransportControlsTimelineProperties, (void **)&timeline );
        ok( hr == S_OK, "got hr %#lx.\n", hr );
        IInspectable_Release( inspectable );
    }
    if (timeline)
    {
        span.Duration = -1;
        hr = ISystemMediaTransportControlsTimelineProperties_get_EndTime( timeline, &span );
        ok( hr == S_OK, "got hr %#lx.\n", hr );
        ok( span.Duration == 0, "got EndTime %I64d.\n", span.Duration );
        span.Duration = 2250000000;
        hr = ISystemMediaTransportControlsTimelineProperties_put_EndTime( timeline, span );
        ok( hr == S_OK, "got hr %#lx.\n", hr );
        span.Duration = 1200000000;
        hr = ISystemMediaTransportControlsTimelineProperties_put_Position( timeline, span );
        ok( hr == S_OK, "got hr %#lx.\n", hr );
        span.Duration = 0;
        hr = ISystemMediaTransportControlsTimelineProperties_get_Position( timeline, &span );
        ok( hr == S_OK, "got hr %#lx.\n", hr );
        ok( span.Duration == 1200000000, "got Position %I64d.\n", span.Duration );
        span.Duration = 0;
        hr = ISystemMediaTransportControlsTimelineProperties_get_EndTime( timeline, &span );
        ok( hr == S_OK, "got hr %#lx.\n", hr );
        ok( span.Duration == 2250000000, "got EndTime %I64d.\n", span.Duration );
        hr = ISystemMediaTransportControls2_UpdateTimelineProperties( media_control2, timeline );
        ok( hr == S_OK, "got hr %#lx.\n", hr );
        ISystemMediaTransportControlsTimelineProperties_Release( timeline );
    }

    test_TransportControlsRequests( media_control, media_control2 );

    ISystemMediaTransportControls2_Release( media_control2 );
}
#endif

static void test_MediaControlStatics(void)
{
    static const WCHAR *media_control_statics_name = L"Windows.Media.SystemMediaTransportControls";
    ISystemMediaTransportControlsInterop *media_control_interop_statics = NULL;
    ISystemMediaTransportControlsDisplayUpdater *display_updater = NULL;
    ISystemMediaTransportControls *media_control_statics = NULL;
    IMusicDisplayProperties2 *music_properties2 = NULL;
    IMusicDisplayProperties *music_properties = NULL;
    IRandomAccessStreamReference *stream_ref;
    MediaPlaybackType playback_type;
    IActivationFactory *factory;
    HSTRING_HEADER header;
    HSTRING str, ret_str;
    HWND window = NULL;
    BOOLEAN value;
    HRESULT hr;
    INT32 res;
    LONG ref;

    hr = WindowsCreateString( media_control_statics_name, wcslen( media_control_statics_name ), &str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );

    hr = RoGetActivationFactory( str, &IID_IActivationFactory, (void **)&factory );
    WindowsDeleteString( str );
    ok( hr == S_OK || broken( hr == REGDB_E_CLASSNOTREG ), "got hr %#lx.\n", hr );
    if (hr == REGDB_E_CLASSNOTREG)
    {
        win_skip( "%s runtimeclass not registered, skipping tests.\n", wine_dbgstr_w( media_control_statics_name ) );
        return;
    }

    check_interface( factory, &IID_IUnknown );
    check_interface( factory, &IID_IInspectable );
    check_interface( factory, &IID_IAgileObject );

    hr = IActivationFactory_QueryInterface( factory, &IID_ISystemMediaTransportControlsInterop, (void **)&media_control_interop_statics );
    ok( hr == S_OK, "got hr %#lx.\n", hr );

    hr = ISystemMediaTransportControlsInterop_GetForWindow( media_control_interop_statics, NULL, &IID_ISystemMediaTransportControls, (void **)&media_control_statics );
    ok( hr == E_POINTER || broken(hr == 0x80070578) /* Win8 */, "got hr %#lx.\n", hr );

    window = CreateWindowExA( 0, "static", 0, 0, CW_USEDEFAULT, CW_USEDEFAULT, 800, 600, NULL, NULL, GetModuleHandleA( NULL ), 0 );
    ok( window != NULL, "Failed to create a window\n" );
    hr = ISystemMediaTransportControlsInterop_GetForWindow( media_control_interop_statics, window, &IID_ISystemMediaTransportControlsInterop, (void **)&media_control_statics );
    ok( hr == E_NOINTERFACE || broken(hr == 0x80070578) /* Win8 */, "got hr %#lx.\n", hr );

    check_interface_GetForWindow( media_control_interop_statics, window, &IID_IUnknown );
    check_interface_GetForWindow( media_control_interop_statics, window, &IID_IInspectable );
    check_interface_GetForWindow( media_control_interop_statics, window, &IID_IAgileObject );

    hr = ISystemMediaTransportControlsInterop_GetForWindow( media_control_interop_statics, window, &IID_ISystemMediaTransportControls, (void **)&media_control_statics );
    ok( hr == S_OK || broken(hr == 0x80070578) /* Win8 */, "got hr %#lx.\n", hr );
    if (!media_control_statics) goto done;

    hr = ISystemMediaTransportControls_put_PlaybackStatus( media_control_statics, -1 );
    ok( hr == E_INVALIDARG, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls_put_PlaybackStatus( media_control_statics, 5 );
    ok( hr == E_INVALIDARG, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls_put_PlaybackStatus( media_control_statics, MediaPlaybackStatus_Closed );
    ok( hr == S_OK || broken(hr == S_FALSE) /* Win10 1507,1607 */, "got hr %#lx.\n", hr );

    hr = ISystemMediaTransportControls_put_IsPlayEnabled( media_control_statics, FALSE );
    ok( hr == S_OK || broken(hr == S_FALSE) /* Win10 1507,1607 */, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls_put_IsStopEnabled( media_control_statics, FALSE );
    ok( hr == S_OK || broken(hr == S_FALSE) /* Win10 1507,1607 */, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls_put_IsPauseEnabled( media_control_statics, FALSE );
    ok( hr == S_OK || broken(hr == S_FALSE) /* Win10 1507,1607 */, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls_put_IsPreviousEnabled( media_control_statics, FALSE );
    ok( hr == S_OK || broken(hr == S_FALSE) /* Win10 1507,1607 */, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls_put_IsNextEnabled( media_control_statics, FALSE );
    ok( hr == S_OK || broken(hr == S_FALSE) /* Win10 1507,1607 */, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControls_put_IsEnabled( media_control_statics, FALSE );
    ok( hr == S_OK, "got hr %#lx.\n", hr );

    value = TRUE;
    hr = ISystemMediaTransportControls_get_IsPlayEnabled( media_control_statics, &value );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( value == FALSE, "got value %d.\n", value );

    value = TRUE;
    hr = ISystemMediaTransportControls_get_IsStopEnabled( media_control_statics, &value );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( value == FALSE, "got value %d.\n", value );

    value = TRUE;
    hr = ISystemMediaTransportControls_get_IsPauseEnabled( media_control_statics, &value );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( value == FALSE, "got value %d.\n", value );

    value = TRUE;
    hr = ISystemMediaTransportControls_get_IsPreviousEnabled( media_control_statics, &value );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( value == FALSE, "got value %d.\n", value );

    value = TRUE;
    hr = ISystemMediaTransportControls_get_IsNextEnabled( media_control_statics, &value );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( value == FALSE, "got value %d.\n", value );

    value = TRUE;
    hr = ISystemMediaTransportControls_get_IsEnabled( media_control_statics, &value );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( value == FALSE, "got value %d.\n", value );

    hr = ISystemMediaTransportControls_get_DisplayUpdater( media_control_statics, &display_updater );
    ok( hr == S_OK, "got hr %#lx.\n", hr );

    check_interface( display_updater, &IID_IUnknown );
    check_interface( display_updater, &IID_IInspectable );
    check_interface( display_updater, &IID_IAgileObject );

    hr = ISystemMediaTransportControlsDisplayUpdater_put_Type( display_updater, -1 );
    ok( hr == E_INVALIDARG, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControlsDisplayUpdater_put_Type( display_updater, 4 );
    ok( hr == E_INVALIDARG, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControlsDisplayUpdater_put_Type( display_updater, MediaPlaybackType_Music );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = ISystemMediaTransportControlsDisplayUpdater_put_Thumbnail( display_updater, NULL );
    ok( hr == S_OK, "got hr %#lx.\n", hr );

    playback_type = -1;
    hr = ISystemMediaTransportControlsDisplayUpdater_get_Type( display_updater, &playback_type );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( playback_type == MediaPlaybackType_Music, "got playback_type %d.\n", playback_type );

    hr = ISystemMediaTransportControlsDisplayUpdater_Update( display_updater );
    ok( hr == S_OK, "got hr %#lx.\n", hr );

    hr = ISystemMediaTransportControlsDisplayUpdater_get_MusicProperties( display_updater, &music_properties );
    ok( hr == S_OK, "got hr %#lx.\n", hr );

    stream_ref = (void *)0xdeadbeef;
    hr = ISystemMediaTransportControlsDisplayUpdater_get_Thumbnail( display_updater, &stream_ref );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( stream_ref == NULL, "got stream_ref %p.\n", stream_ref );

    check_interface( music_properties, &IID_IUnknown );
    check_interface( music_properties, &IID_IInspectable );
    check_interface( music_properties, &IID_IAgileObject );

    hr = IMusicDisplayProperties_put_Title( music_properties, NULL );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = WindowsCreateStringReference( L"Wine", wcslen( L"Wine" ), &header, &str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = IMusicDisplayProperties_put_Title( music_properties, str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = IMusicDisplayProperties_get_Title( music_properties, &ret_str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = WindowsCompareStringOrdinal( str, ret_str, &res );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( !res, "got string %s.\n", debugstr_hstring( ret_str ) );
    ok( str != ret_str, "got same HSTRINGs %p, %p.\n", str, ret_str );
    WindowsDeleteString( str );
    WindowsDeleteString( ret_str );

    hr = IMusicDisplayProperties_put_Artist( music_properties, NULL );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = WindowsCreateStringReference( L"The Wine Project", wcslen( L"The Wine Project" ), &header, &str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = IMusicDisplayProperties_put_Artist( music_properties, str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = IMusicDisplayProperties_get_Artist( music_properties, &ret_str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = WindowsCompareStringOrdinal( str, ret_str, &res );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( !res, "got string %s.\n", debugstr_hstring( ret_str ) );
    ok( str != ret_str, "got same HSTRINGs %p, %p.\n", str, ret_str );
    WindowsDeleteString( str );
    WindowsDeleteString( ret_str );

    hr = IMusicDisplayProperties_QueryInterface( music_properties, &IID_IMusicDisplayProperties2, (void **)&music_properties2 );
    ok( hr == S_OK, "got hr %#lx.\n", hr );

    hr = IMusicDisplayProperties2_put_AlbumTitle( music_properties2, NULL );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = WindowsCreateStringReference( L"Wine Hits", wcslen( L"Wine Hits" ), &header, &str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = IMusicDisplayProperties2_put_AlbumTitle( music_properties2, str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = IMusicDisplayProperties2_get_AlbumTitle( music_properties2, &ret_str );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    hr = WindowsCompareStringOrdinal( str, ret_str, &res );
    ok( hr == S_OK, "got hr %#lx.\n", hr );
    ok( !res, "got string %s.\n", debugstr_hstring( ret_str ) );
    ok( str != ret_str, "got same HSTRINGs %p, %p.\n", str, ret_str );
    WindowsDeleteString( str );
    WindowsDeleteString( ret_str );

    IMusicDisplayProperties2_Release( music_properties2 );
    IMusicDisplayProperties_Release( music_properties );
    ISystemMediaTransportControlsDisplayUpdater_Release( display_updater );
#ifdef __REACTOS__
    test_TransportControls2( media_control_statics );
#endif
    ISystemMediaTransportControls_Release( media_control_statics );
done:
    DestroyWindow( window );
    ref = ISystemMediaTransportControlsInterop_Release( media_control_interop_statics );
    ok( ref == 2, "got ref %ld.\n", ref );
    ref = IActivationFactory_Release( factory );
    ok( ref == 1, "got ref %ld.\n", ref );
}

START_TEST(mediacontrol)
{
    HRESULT hr;

    hr = RoInitialize( RO_INIT_MULTITHREADED );
    ok( hr == S_OK, "RoInitialize failed, hr %#lx\n", hr );

    test_MediaControlStatics();

    RoUninitialize();
}
