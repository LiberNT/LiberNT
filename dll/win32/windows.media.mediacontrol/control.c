/*
 * PROJECT:     LiberNT Windows Runtime
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Global system media transport controls sessions of every application
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "private.h"
#include "winuser.h"
#include "wine/debug.h"

#include "initguid.h"
#define WIDL_using_Windows_Media_Control
#include "windows.media.control.h"

#include <libernt/mediasession.h>

WINE_DEFAULT_DEBUG_CHANNEL(mediacontrol);

#define CONTROL_OBJECT( pfx, iface_type, impl_type, iface_iid, destroy )                                    \
    static inline impl_type *pfx##_impl( iface_type *iface )                                               \
    {                                                                                                      \
        return CONTAINING_RECORD( iface, impl_type, iface_type##_iface );                                  \
    }                                                                                                      \
    static HRESULT WINAPI pfx##_QueryInterface( iface_type *iface, REFIID iid, void **out )                \
    {                                                                                                      \
        if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IInspectable ) ||                  \
            IsEqualGUID( iid, &IID_IAgileObject ) || IsEqualGUID( iid, iface_iid ))                        \
        {                                                                                                  \
            *out = iface;                                                                                  \
            IInspectable_AddRef( (IInspectable *)iface );                                                  \
            return S_OK;                                                                                   \
        }                                                                                                  \
        *out = NULL;                                                                                       \
        return E_NOINTERFACE;                                                                              \
    }                                                                                                      \
    static ULONG WINAPI pfx##_AddRef( iface_type *iface )                                                  \
    {                                                                                                      \
        return InterlockedIncrement( &pfx##_impl( iface )->ref );                                          \
    }                                                                                                      \
    static ULONG WINAPI pfx##_Release( iface_type *iface )                                                 \
    {                                                                                                      \
        impl_type *impl = pfx##_impl( iface );                                                             \
        ULONG ref = InterlockedDecrement( &impl->ref );                                                    \
        if (!ref) destroy( impl );                                                                         \
        return ref;                                                                                        \
    }

#define CONTROL_INSPECTABLE( pfx, iface_type, class_name )                                                  \
    static HRESULT WINAPI pfx##_GetIids( iface_type *iface, ULONG *iid_count, IID **iids )                 \
    {                                                                                                      \
        FIXME( "iface %p, iid_count %p, iids %p stub!\n", iface, iid_count, iids );                        \
        return E_NOTIMPL;                                                                                  \
    }                                                                                                      \
    static HRESULT WINAPI pfx##_GetRuntimeClassName( iface_type *iface, HSTRING *name )                    \
    {                                                                                                      \
        return WindowsCreateString( class_name, wcslen( class_name ), name );                              \
    }                                                                                                      \
    static HRESULT WINAPI pfx##_GetTrustLevel( iface_type *iface, TrustLevel *trust_level )                \
    {                                                                                                      \
        *trust_level = BaseTrust;                                                                          \
        return S_OK;                                                                                       \
    }

static ULONG session_prop( HWND hwnd, const WCHAR *name )
{
    return (ULONG)(ULONG_PTR)GetPropW( hwnd, name );
}

static BOOL session_active( HWND hwnd )
{
    return session_prop( hwnd, MEDIA_SESSION_STATUS ) != 0;
}

static void free_object( void *impl )
{
    free( impl );
}

struct async_op
{
    IAsyncOperation_IInspectable IAsyncOperation_IInspectable_iface;
    IAsyncInfo IAsyncInfo_iface;
    LONG ref;
    const IID *iid;
    BOOL is_boolean;
    boolean boolean_result;
    IInspectable *result;
    IAsyncOperationCompletedHandler_IInspectable *handler;
};

static inline struct async_op *async_impl( IAsyncOperation_IInspectable *iface )
{
    return CONTAINING_RECORD( iface, struct async_op, IAsyncOperation_IInspectable_iface );
}

static HRESULT WINAPI async_QueryInterface( IAsyncOperation_IInspectable *iface, REFIID iid, void **out )
{
    struct async_op *impl = async_impl( iface );

    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) || IsEqualGUID( iid, impl->iid ))
    {
        *out = &impl->IAsyncOperation_IInspectable_iface;
        InterlockedIncrement( &impl->ref );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IAsyncInfo ))
    {
        *out = &impl->IAsyncInfo_iface;
        InterlockedIncrement( &impl->ref );
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI async_AddRef( IAsyncOperation_IInspectable *iface )
{
    return InterlockedIncrement( &async_impl( iface )->ref );
}

static ULONG WINAPI async_Release( IAsyncOperation_IInspectable *iface )
{
    struct async_op *impl = async_impl( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref)
    {
        if (impl->handler) IAsyncOperationCompletedHandler_IInspectable_Release( impl->handler );
        if (impl->result) IInspectable_Release( impl->result );
        free( impl );
    }
    return ref;
}

CONTROL_INSPECTABLE( async, IAsyncOperation_IInspectable, L"Windows.Foundation.IAsyncOperation`1" )

static HRESULT WINAPI async_put_Completed( IAsyncOperation_IInspectable *iface, IAsyncOperationCompletedHandler_IInspectable *handler )
{
    struct async_op *impl = async_impl( iface );

    if (!handler) return E_POINTER;
    if (InterlockedCompareExchangePointer( (void **)&impl->handler, handler, NULL )) return E_ILLEGAL_DELEGATE_ASSIGNMENT;
    IAsyncOperationCompletedHandler_IInspectable_AddRef( handler );
    IAsyncOperationCompletedHandler_IInspectable_Invoke( handler, iface, Completed );
    return S_OK;
}

static HRESULT WINAPI async_get_Completed( IAsyncOperation_IInspectable *iface, IAsyncOperationCompletedHandler_IInspectable **handler )
{
    struct async_op *impl = async_impl( iface );

    if (!handler) return E_POINTER;
    if ((*handler = impl->handler)) IAsyncOperationCompletedHandler_IInspectable_AddRef( *handler );
    return S_OK;
}

static HRESULT WINAPI async_GetResults( IAsyncOperation_IInspectable *iface, IInspectable **results )
{
    struct async_op *impl = async_impl( iface );

    if (!results) return E_POINTER;
    if (impl->is_boolean)
    {
        *(boolean *)results = impl->boolean_result;
        return S_OK;
    }
    if ((*results = impl->result)) IInspectable_AddRef( *results );
    return S_OK;
}

static const struct IAsyncOperation_IInspectableVtbl async_vtbl =
{
    async_QueryInterface,
    async_AddRef,
    async_Release,
    async_GetIids,
    async_GetRuntimeClassName,
    async_GetTrustLevel,
    async_put_Completed,
    async_get_Completed,
    async_GetResults,
};

DEFINE_IINSPECTABLE( async_info, IAsyncInfo, struct async_op, IAsyncOperation_IInspectable_iface )

static HRESULT WINAPI async_info_get_Id( IAsyncInfo *iface, UINT32 *id )
{
    if (!id) return E_POINTER;
    *id = 1;
    return S_OK;
}

static HRESULT WINAPI async_info_get_Status( IAsyncInfo *iface, AsyncStatus *status )
{
    if (!status) return E_POINTER;
    *status = Completed;
    return S_OK;
}

static HRESULT WINAPI async_info_get_ErrorCode( IAsyncInfo *iface, HRESULT *error_code )
{
    if (!error_code) return E_POINTER;
    *error_code = S_OK;
    return S_OK;
}

static HRESULT WINAPI async_info_Cancel( IAsyncInfo *iface )
{
    return S_OK;
}

static HRESULT WINAPI async_info_Close( IAsyncInfo *iface )
{
    return S_OK;
}

static const struct IAsyncInfoVtbl async_info_vtbl =
{
    async_info_QueryInterface,
    async_info_AddRef,
    async_info_Release,
    async_info_GetIids,
    async_info_GetRuntimeClassName,
    async_info_GetTrustLevel,
    async_info_get_Id,
    async_info_get_Status,
    async_info_get_ErrorCode,
    async_info_Cancel,
    async_info_Close,
};

static HRESULT async_create( const IID *iid, IInspectable *result, BOOL is_boolean, boolean boolean_result, void **out )
{
    struct async_op *impl;

    if (!out) return E_POINTER;
    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IAsyncOperation_IInspectable_iface.lpVtbl = &async_vtbl;
    impl->IAsyncInfo_iface.lpVtbl = &async_info_vtbl;
    impl->ref = 1;
    impl->iid = iid;
    impl->is_boolean = is_boolean;
    impl->boolean_result = boolean_result;
    if ((impl->result = result)) IInspectable_AddRef( result );
    *out = &impl->IAsyncOperation_IInspectable_iface;
    return S_OK;
}

static HRESULT async_boolean_create( BOOL result, IAsyncOperation_boolean **operation )
{
    return async_create( &IID_IAsyncOperation_boolean, NULL, TRUE, !!result, (void **)operation );
}

struct reference
{
    IReference_boolean IReference_boolean_iface;
    LONG ref;
    const IID *iid;
    UINT size;
    BYTE value[8];
};

static inline struct reference *reference_impl( IReference_boolean *iface )
{
    return CONTAINING_RECORD( iface, struct reference, IReference_boolean_iface );
}

static HRESULT WINAPI reference_QueryInterface( IReference_boolean *iface, REFIID iid, void **out )
{
    struct reference *impl = reference_impl( iface );

    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) || IsEqualGUID( iid, impl->iid ))
    {
        *out = iface;
        InterlockedIncrement( &impl->ref );
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI reference_AddRef( IReference_boolean *iface )
{
    return InterlockedIncrement( &reference_impl( iface )->ref );
}

static ULONG WINAPI reference_Release( IReference_boolean *iface )
{
    struct reference *impl = reference_impl( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref) free( impl );
    return ref;
}

CONTROL_INSPECTABLE( reference, IReference_boolean, L"Windows.Foundation.IReference`1" )

static HRESULT WINAPI reference_get_Value( IReference_boolean *iface, boolean *value )
{
    struct reference *impl = reference_impl( iface );

    if (!value) return E_POINTER;
    memcpy( value, impl->value, impl->size );
    return S_OK;
}

static const struct IReference_booleanVtbl reference_vtbl =
{
    reference_QueryInterface,
    reference_AddRef,
    reference_Release,
    reference_GetIids,
    reference_GetRuntimeClassName,
    reference_GetTrustLevel,
    reference_get_Value,
};

static HRESULT reference_create( const IID *iid, const void *value, UINT size, void **out )
{
    struct reference *impl;

    if (!out) return E_POINTER;
    *out = NULL;
    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IReference_boolean_iface.lpVtbl = &reference_vtbl;
    impl->ref = 1;
    impl->iid = iid;
    impl->size = size;
    memcpy( impl->value, value, size );
    *out = &impl->IReference_boolean_iface;
    return S_OK;
}

struct vector_view
{
    IVectorView_IInspectable IVectorView_IInspectable_iface;
    IIterable_IInspectable IIterable_IInspectable_iface;
    LONG ref;
    const IID *view_iid;
    const IID *iterable_iid;
    const IID *iterator_iid;
    UINT32 size;
    IInspectable *elements[1];
};

static inline struct vector_view *vector_impl( IVectorView_IInspectable *iface )
{
    return CONTAINING_RECORD( iface, struct vector_view, IVectorView_IInspectable_iface );
}

static HRESULT WINAPI vector_QueryInterface( IVectorView_IInspectable *iface, REFIID iid, void **out )
{
    struct vector_view *impl = vector_impl( iface );

    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) || IsEqualGUID( iid, impl->view_iid ))
    {
        *out = &impl->IVectorView_IInspectable_iface;
        InterlockedIncrement( &impl->ref );
        return S_OK;
    }
    if (IsEqualGUID( iid, impl->iterable_iid ))
    {
        *out = &impl->IIterable_IInspectable_iface;
        InterlockedIncrement( &impl->ref );
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI vector_AddRef( IVectorView_IInspectable *iface )
{
    return InterlockedIncrement( &vector_impl( iface )->ref );
}

static ULONG WINAPI vector_Release( IVectorView_IInspectable *iface )
{
    struct vector_view *impl = vector_impl( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref)
    {
        for (UINT32 i = 0; i < impl->size; i++) IInspectable_Release( impl->elements[i] );
        free( impl );
    }
    return ref;
}

CONTROL_INSPECTABLE( vector, IVectorView_IInspectable, L"Windows.Foundation.Collections.IVectorView`1" )

static HRESULT WINAPI vector_GetAt( IVectorView_IInspectable *iface, UINT32 index, IInspectable **value )
{
    struct vector_view *impl = vector_impl( iface );

    if (!value) return E_POINTER;
    *value = NULL;
    if (index >= impl->size) return E_BOUNDS;
    *value = impl->elements[index];
    IInspectable_AddRef( *value );
    return S_OK;
}

static HRESULT WINAPI vector_get_Size( IVectorView_IInspectable *iface, UINT32 *value )
{
    if (!value) return E_POINTER;
    *value = vector_impl( iface )->size;
    return S_OK;
}

static HRESULT WINAPI vector_IndexOf( IVectorView_IInspectable *iface, IInspectable *element, UINT32 *index, BOOLEAN *found )
{
    struct vector_view *impl = vector_impl( iface );

    if (!index || !found) return E_POINTER;
    *index = 0;
    *found = FALSE;
    for (UINT32 i = 0; i < impl->size; i++)
    {
        if (impl->elements[i] != element) continue;
        *index = i;
        *found = TRUE;
        break;
    }
    return S_OK;
}

static HRESULT WINAPI vector_GetMany( IVectorView_IInspectable *iface, UINT32 start, UINT32 count, IInspectable **items, UINT32 *returned )
{
    struct vector_view *impl = vector_impl( iface );
    UINT32 i;

    if (!returned || (count && !items)) return E_POINTER;
    for (i = 0; start + i < impl->size && i < count; i++)
    {
        items[i] = impl->elements[start + i];
        IInspectable_AddRef( items[i] );
    }
    *returned = i;
    return S_OK;
}

static const struct IVectorView_IInspectableVtbl vector_vtbl =
{
    vector_QueryInterface,
    vector_AddRef,
    vector_Release,
    vector_GetIids,
    vector_GetRuntimeClassName,
    vector_GetTrustLevel,
    vector_GetAt,
    vector_get_Size,
    vector_IndexOf,
    vector_GetMany,
};

struct iterator
{
    IIterator_IInspectable IIterator_IInspectable_iface;
    LONG ref;
    struct vector_view *view;
    UINT32 index;
};

static void iterator_destroy( struct iterator *impl )
{
    IVectorView_IInspectable_Release( &impl->view->IVectorView_IInspectable_iface );
    free( impl );
}

static inline struct iterator *iterator_impl( IIterator_IInspectable *iface )
{
    return CONTAINING_RECORD( iface, struct iterator, IIterator_IInspectable_iface );
}

static HRESULT WINAPI iterator_QueryInterface( IIterator_IInspectable *iface, REFIID iid, void **out )
{
    struct iterator *impl = iterator_impl( iface );

    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) || IsEqualGUID( iid, impl->view->iterator_iid ))
    {
        *out = iface;
        InterlockedIncrement( &impl->ref );
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI iterator_AddRef( IIterator_IInspectable *iface )
{
    return InterlockedIncrement( &iterator_impl( iface )->ref );
}

static ULONG WINAPI iterator_Release( IIterator_IInspectable *iface )
{
    struct iterator *impl = iterator_impl( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref) iterator_destroy( impl );
    return ref;
}

CONTROL_INSPECTABLE( iterator, IIterator_IInspectable, L"Windows.Foundation.Collections.IIterator`1" )

static HRESULT WINAPI iterator_get_Current( IIterator_IInspectable *iface, IInspectable **value )
{
    struct iterator *impl = iterator_impl( iface );

    return vector_GetAt( &impl->view->IVectorView_IInspectable_iface, impl->index, value );
}

static HRESULT WINAPI iterator_get_HasCurrent( IIterator_IInspectable *iface, boolean *value )
{
    struct iterator *impl = iterator_impl( iface );

    if (!value) return E_POINTER;
    *value = impl->index < impl->view->size;
    return S_OK;
}

static HRESULT WINAPI iterator_MoveNext( IIterator_IInspectable *iface, boolean *value )
{
    struct iterator *impl = iterator_impl( iface );

    if (!value) return E_POINTER;
    if (impl->index < impl->view->size) impl->index++;
    *value = impl->index < impl->view->size;
    return S_OK;
}

static HRESULT WINAPI iterator_GetMany( IIterator_IInspectable *iface, UINT32 count, IInspectable **items, UINT32 *returned )
{
    struct iterator *impl = iterator_impl( iface );
    HRESULT hr = vector_GetMany( &impl->view->IVectorView_IInspectable_iface, impl->index, count, items, returned );

    if (SUCCEEDED(hr)) impl->index += *returned;
    return hr;
}

static const struct IIterator_IInspectableVtbl iterator_vtbl =
{
    iterator_QueryInterface,
    iterator_AddRef,
    iterator_Release,
    iterator_GetIids,
    iterator_GetRuntimeClassName,
    iterator_GetTrustLevel,
    iterator_get_Current,
    iterator_get_HasCurrent,
    iterator_MoveNext,
    iterator_GetMany,
};

DEFINE_IINSPECTABLE( iterable, IIterable_IInspectable, struct vector_view, IVectorView_IInspectable_iface )

static HRESULT WINAPI iterable_First( IIterable_IInspectable *iface, IIterator_IInspectable **value )
{
    struct vector_view *impl = impl_from_IIterable_IInspectable( iface );
    struct iterator *iterator;

    if (!value) return E_POINTER;
    *value = NULL;
    if (!(iterator = calloc( 1, sizeof(*iterator) ))) return E_OUTOFMEMORY;
    iterator->IIterator_IInspectable_iface.lpVtbl = &iterator_vtbl;
    iterator->ref = 1;
    iterator->view = impl;
    IVectorView_IInspectable_AddRef( &impl->IVectorView_IInspectable_iface );
    *value = &iterator->IIterator_IInspectable_iface;
    return S_OK;
}

static const struct IIterable_IInspectableVtbl iterable_vtbl =
{
    iterable_QueryInterface,
    iterable_AddRef,
    iterable_Release,
    iterable_GetIids,
    iterable_GetRuntimeClassName,
    iterable_GetTrustLevel,
    iterable_First,
};

static struct vector_view *vector_create( const IID *view_iid, const IID *iterable_iid, const IID *iterator_iid, UINT32 capacity )
{
    struct vector_view *impl;

    if (!(impl = calloc( 1, offsetof( struct vector_view, elements[capacity ? capacity : 1] ) ))) return NULL;
    impl->IVectorView_IInspectable_iface.lpVtbl = &vector_vtbl;
    impl->IIterable_IInspectable_iface.lpVtbl = &iterable_vtbl;
    impl->ref = 1;
    impl->view_iid = view_iid;
    impl->iterable_iid = iterable_iid;
    impl->iterator_iid = iterator_iid;
    return impl;
}

struct media_properties
{
    IGlobalSystemMediaTransportControlsSessionMediaProperties IGlobalSystemMediaTransportControlsSessionMediaProperties_iface;
    LONG ref;
    HSTRING title;
    HSTRING artist;
    ULONG type;
};

static void media_properties_destroy( struct media_properties *impl )
{
    WindowsDeleteString( impl->title );
    WindowsDeleteString( impl->artist );
    free( impl );
}

CONTROL_OBJECT( media_properties, IGlobalSystemMediaTransportControlsSessionMediaProperties, struct media_properties,
                &IID_IGlobalSystemMediaTransportControlsSessionMediaProperties, media_properties_destroy )
CONTROL_INSPECTABLE( media_properties, IGlobalSystemMediaTransportControlsSessionMediaProperties,
                     RuntimeClass_Windows_Media_Control_GlobalSystemMediaTransportControlsSessionMediaProperties )

static HRESULT WINAPI media_properties_get_Title( IGlobalSystemMediaTransportControlsSessionMediaProperties *iface, HSTRING *value )
{
    if (!value) return E_POINTER;
    return WindowsDuplicateString( media_properties_impl( iface )->title, value );
}

static HRESULT WINAPI media_properties_get_Subtitle( IGlobalSystemMediaTransportControlsSessionMediaProperties *iface, HSTRING *value )
{
    if (!value) return E_POINTER;
    *value = NULL;
    return S_OK;
}

static HRESULT WINAPI media_properties_get_AlbumArtist( IGlobalSystemMediaTransportControlsSessionMediaProperties *iface, HSTRING *value )
{
    if (!value) return E_POINTER;
    *value = NULL;
    return S_OK;
}

static HRESULT WINAPI media_properties_get_Artist( IGlobalSystemMediaTransportControlsSessionMediaProperties *iface, HSTRING *value )
{
    if (!value) return E_POINTER;
    return WindowsDuplicateString( media_properties_impl( iface )->artist, value );
}

static HRESULT WINAPI media_properties_get_AlbumTitle( IGlobalSystemMediaTransportControlsSessionMediaProperties *iface, HSTRING *value )
{
    /* FIXME: the session window carries only the title and the artist */
    if (!value) return E_POINTER;
    *value = NULL;
    return S_OK;
}

static HRESULT WINAPI media_properties_get_TrackNumber( IGlobalSystemMediaTransportControlsSessionMediaProperties *iface, INT32 *value )
{
    if (!value) return E_POINTER;
    *value = 0;
    return S_OK;
}

static HRESULT WINAPI media_properties_get_Genres( IGlobalSystemMediaTransportControlsSessionMediaProperties *iface, IVectorView_HSTRING **value )
{
    struct vector_view *genres;

    if (!value) return E_POINTER;
    *value = NULL;
    if (!(genres = vector_create( &IID_IVectorView_HSTRING, &IID_IIterable_HSTRING, &IID_IIterator_HSTRING, 0 ))) return E_OUTOFMEMORY;
    *value = (IVectorView_HSTRING *)&genres->IVectorView_IInspectable_iface;
    return S_OK;
}

static HRESULT WINAPI media_properties_get_AlbumTrackCount( IGlobalSystemMediaTransportControlsSessionMediaProperties *iface, INT32 *value )
{
    if (!value) return E_POINTER;
    *value = 0;
    return S_OK;
}

static HRESULT WINAPI media_properties_get_PlaybackType( IGlobalSystemMediaTransportControlsSessionMediaProperties *iface, IReference_MediaPlaybackType **value )
{
    struct media_properties *impl = media_properties_impl( iface );
    MediaPlaybackType type = impl->type - 1;

    if (!value) return E_POINTER;
    *value = NULL;
    if (!impl->type) return S_OK;
    return reference_create( &IID_IReference_MediaPlaybackType, &type, sizeof(type), (void **)value );
}

static HRESULT WINAPI media_properties_get_Thumbnail( IGlobalSystemMediaTransportControlsSessionMediaProperties *iface, IRandomAccessStreamReference **value )
{
    /* TODO: the thumbnail once the session window carries one */
    if (!value) return E_POINTER;
    *value = NULL;
    return S_OK;
}

static const struct IGlobalSystemMediaTransportControlsSessionMediaPropertiesVtbl media_properties_vtbl =
{
    media_properties_QueryInterface,
    media_properties_AddRef,
    media_properties_Release,
    media_properties_GetIids,
    media_properties_GetRuntimeClassName,
    media_properties_GetTrustLevel,
    media_properties_get_Title,
    media_properties_get_Subtitle,
    media_properties_get_AlbumArtist,
    media_properties_get_Artist,
    media_properties_get_AlbumTitle,
    media_properties_get_TrackNumber,
    media_properties_get_Genres,
    media_properties_get_AlbumTrackCount,
    media_properties_get_PlaybackType,
    media_properties_get_Thumbnail,
};

struct playback_controls
{
    IGlobalSystemMediaTransportControlsSessionPlaybackControls IGlobalSystemMediaTransportControlsSessionPlaybackControls_iface;
    LONG ref;
    ULONG controls;
};

CONTROL_OBJECT( playback_controls, IGlobalSystemMediaTransportControlsSessionPlaybackControls, struct playback_controls,
                &IID_IGlobalSystemMediaTransportControlsSessionPlaybackControls, free_object )
CONTROL_INSPECTABLE( playback_controls, IGlobalSystemMediaTransportControlsSessionPlaybackControls,
                     RuntimeClass_Windows_Media_Control_GlobalSystemMediaTransportControlsSessionPlaybackControls )

static HRESULT playback_controls_bit( IGlobalSystemMediaTransportControlsSessionPlaybackControls *iface, ULONG mask, boolean *value )
{
    if (!value) return E_POINTER;
    *value = (playback_controls_impl( iface )->controls & mask) != 0;
    return S_OK;
}

#define PLAYBACK_CONTROL( name, mask )                                                                              \
    static HRESULT WINAPI playback_controls_get_##name( IGlobalSystemMediaTransportControlsSessionPlaybackControls *iface, \
                                                        boolean *value )                                            \
    {                                                                                                               \
        return playback_controls_bit( iface, mask, value );                                                         \
    }

PLAYBACK_CONTROL( IsPlayEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Play ) )
PLAYBACK_CONTROL( IsPauseEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Pause ) )
PLAYBACK_CONTROL( IsStopEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Stop ) )
PLAYBACK_CONTROL( IsRecordEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Record ) )
PLAYBACK_CONTROL( IsFastForwardEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_FastForward ) )
PLAYBACK_CONTROL( IsRewindEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Rewind ) )
PLAYBACK_CONTROL( IsNextEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Next ) )
PLAYBACK_CONTROL( IsPreviousEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Previous ) )
PLAYBACK_CONTROL( IsChannelUpEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_ChannelUp ) )
PLAYBACK_CONTROL( IsChannelDownEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_ChannelDown ) )
/* FIXME: the toggle, shuffle, repeat, rate and position controls are inferred from the buttons and request handlers */
PLAYBACK_CONTROL( IsPlayPauseToggleEnabled, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Play ) |
                                            MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Pause ) )
PLAYBACK_CONTROL( IsShuffleEnabled, MEDIA_SESSION_CONTROL_REQUEST( MEDIA_SESSION_REQUEST_SHUFFLE ) )
PLAYBACK_CONTROL( IsRepeatEnabled, MEDIA_SESSION_CONTROL_REQUEST( MEDIA_SESSION_REQUEST_REPEAT ) )
PLAYBACK_CONTROL( IsPlaybackRateEnabled, MEDIA_SESSION_CONTROL_REQUEST( MEDIA_SESSION_REQUEST_RATE ) )
PLAYBACK_CONTROL( IsPlaybackPositionEnabled, MEDIA_SESSION_CONTROL_REQUEST( MEDIA_SESSION_REQUEST_POSITION ) )

static const struct IGlobalSystemMediaTransportControlsSessionPlaybackControlsVtbl playback_controls_vtbl =
{
    playback_controls_QueryInterface,
    playback_controls_AddRef,
    playback_controls_Release,
    playback_controls_GetIids,
    playback_controls_GetRuntimeClassName,
    playback_controls_GetTrustLevel,
    playback_controls_get_IsPlayEnabled,
    playback_controls_get_IsPauseEnabled,
    playback_controls_get_IsStopEnabled,
    playback_controls_get_IsRecordEnabled,
    playback_controls_get_IsFastForwardEnabled,
    playback_controls_get_IsRewindEnabled,
    playback_controls_get_IsNextEnabled,
    playback_controls_get_IsPreviousEnabled,
    playback_controls_get_IsChannelUpEnabled,
    playback_controls_get_IsChannelDownEnabled,
    playback_controls_get_IsPlayPauseToggleEnabled,
    playback_controls_get_IsShuffleEnabled,
    playback_controls_get_IsRepeatEnabled,
    playback_controls_get_IsPlaybackRateEnabled,
    playback_controls_get_IsPlaybackPositionEnabled,
};

struct playback_info
{
    IGlobalSystemMediaTransportControlsSessionPlaybackInfo IGlobalSystemMediaTransportControlsSessionPlaybackInfo_iface;
    LONG ref;
    ULONG status;
    ULONG type;
    ULONG controls;
    ULONG shuffle;
    ULONG repeat;
    ULONG rate;
};

CONTROL_OBJECT( playback_info, IGlobalSystemMediaTransportControlsSessionPlaybackInfo, struct playback_info,
                &IID_IGlobalSystemMediaTransportControlsSessionPlaybackInfo, free_object )
CONTROL_INSPECTABLE( playback_info, IGlobalSystemMediaTransportControlsSessionPlaybackInfo,
                     RuntimeClass_Windows_Media_Control_GlobalSystemMediaTransportControlsSessionPlaybackInfo )

static HRESULT WINAPI playback_info_get_Controls( IGlobalSystemMediaTransportControlsSessionPlaybackInfo *iface,
                                                  IGlobalSystemMediaTransportControlsSessionPlaybackControls **value )
{
    struct playback_controls *controls;

    if (!value) return E_POINTER;
    *value = NULL;
    if (!(controls = calloc( 1, sizeof(*controls) ))) return E_OUTOFMEMORY;
    controls->IGlobalSystemMediaTransportControlsSessionPlaybackControls_iface.lpVtbl = &playback_controls_vtbl;
    controls->ref = 1;
    controls->controls = playback_info_impl( iface )->controls;
    *value = &controls->IGlobalSystemMediaTransportControlsSessionPlaybackControls_iface;
    return S_OK;
}

static HRESULT WINAPI playback_info_get_PlaybackStatus( IGlobalSystemMediaTransportControlsSessionPlaybackInfo *iface,
                                                        GlobalSystemMediaTransportControlsSessionPlaybackStatus *value )
{
    ULONG status = playback_info_impl( iface )->status;

    if (!value) return E_POINTER;
    *value = status <= 1 ? GlobalSystemMediaTransportControlsSessionPlaybackStatus_Closed : status;
    return S_OK;
}

static HRESULT WINAPI playback_info_get_PlaybackType( IGlobalSystemMediaTransportControlsSessionPlaybackInfo *iface,
                                                      IReference_MediaPlaybackType **value )
{
    struct playback_info *impl = playback_info_impl( iface );
    MediaPlaybackType type = impl->type - 1;

    if (!value) return E_POINTER;
    *value = NULL;
    if (!impl->type) return S_OK;
    return reference_create( &IID_IReference_MediaPlaybackType, &type, sizeof(type), (void **)value );
}

static HRESULT WINAPI playback_info_get_AutoRepeatMode( IGlobalSystemMediaTransportControlsSessionPlaybackInfo *iface,
                                                        IReference_MediaPlaybackAutoRepeatMode **value )
{
    struct playback_info *impl = playback_info_impl( iface );
    MediaPlaybackAutoRepeatMode mode = impl->repeat - 1;

    if (!value) return E_POINTER;
    *value = NULL;
    if (!impl->repeat) return S_OK;
    return reference_create( &IID_IReference_MediaPlaybackAutoRepeatMode, &mode, sizeof(mode), (void **)value );
}

static HRESULT WINAPI playback_info_get_PlaybackRate( IGlobalSystemMediaTransportControlsSessionPlaybackInfo *iface,
                                                      IReference_DOUBLE **value )
{
    struct playback_info *impl = playback_info_impl( iface );
    DOUBLE rate = impl->rate / 1000.0;

    if (!value) return E_POINTER;
    *value = NULL;
    if (!impl->rate) return S_OK;
    return reference_create( &IID_IReference_DOUBLE, &rate, sizeof(rate), (void **)value );
}

static HRESULT WINAPI playback_info_get_IsShuffleActive( IGlobalSystemMediaTransportControlsSessionPlaybackInfo *iface,
                                                         IReference_boolean **value )
{
    struct playback_info *impl = playback_info_impl( iface );
    boolean shuffle = impl->shuffle == 2;

    if (!value) return E_POINTER;
    *value = NULL;
    if (!impl->shuffle) return S_OK;
    return reference_create( &IID_IReference_boolean, &shuffle, sizeof(shuffle), (void **)value );
}

static const struct IGlobalSystemMediaTransportControlsSessionPlaybackInfoVtbl playback_info_vtbl =
{
    playback_info_QueryInterface,
    playback_info_AddRef,
    playback_info_Release,
    playback_info_GetIids,
    playback_info_GetRuntimeClassName,
    playback_info_GetTrustLevel,
    playback_info_get_Controls,
    playback_info_get_PlaybackStatus,
    playback_info_get_PlaybackType,
    playback_info_get_AutoRepeatMode,
    playback_info_get_PlaybackRate,
    playback_info_get_IsShuffleActive,
};

struct timeline_snapshot
{
    IGlobalSystemMediaTransportControlsSessionTimelineProperties IGlobalSystemMediaTransportControlsSessionTimelineProperties_iface;
    LONG ref;
    TimeSpan start;
    TimeSpan end;
    TimeSpan min_seek;
    TimeSpan max_seek;
    TimeSpan position;
    DateTime updated;
};

CONTROL_OBJECT( timeline_snapshot, IGlobalSystemMediaTransportControlsSessionTimelineProperties, struct timeline_snapshot,
                &IID_IGlobalSystemMediaTransportControlsSessionTimelineProperties, free_object )
CONTROL_INSPECTABLE( timeline_snapshot, IGlobalSystemMediaTransportControlsSessionTimelineProperties,
                     RuntimeClass_Windows_Media_Control_GlobalSystemMediaTransportControlsSessionTimelineProperties )

#define TIMELINE_SPAN( name, field )                                                                                \
    static HRESULT WINAPI timeline_snapshot_get_##name( IGlobalSystemMediaTransportControlsSessionTimelineProperties *iface, \
                                                        TimeSpan *value )                                           \
    {                                                                                                               \
        if (!value) return E_POINTER;                                                                               \
        *value = timeline_snapshot_impl( iface )->field;                                                            \
        return S_OK;                                                                                                \
    }

TIMELINE_SPAN( StartTime, start )
TIMELINE_SPAN( EndTime, end )
TIMELINE_SPAN( MinSeekTime, min_seek )
TIMELINE_SPAN( MaxSeekTime, max_seek )
TIMELINE_SPAN( Position, position )

static HRESULT WINAPI timeline_snapshot_get_LastUpdatedTime( IGlobalSystemMediaTransportControlsSessionTimelineProperties *iface,
                                                             DateTime *value )
{
    if (!value) return E_POINTER;
    *value = timeline_snapshot_impl( iface )->updated;
    return S_OK;
}

static const struct IGlobalSystemMediaTransportControlsSessionTimelinePropertiesVtbl timeline_snapshot_vtbl =
{
    timeline_snapshot_QueryInterface,
    timeline_snapshot_AddRef,
    timeline_snapshot_Release,
    timeline_snapshot_GetIids,
    timeline_snapshot_GetRuntimeClassName,
    timeline_snapshot_GetTrustLevel,
    timeline_snapshot_get_StartTime,
    timeline_snapshot_get_EndTime,
    timeline_snapshot_get_MinSeekTime,
    timeline_snapshot_get_MaxSeekTime,
    timeline_snapshot_get_Position,
    timeline_snapshot_get_LastUpdatedTime,
};

struct session
{
    IGlobalSystemMediaTransportControlsSession IGlobalSystemMediaTransportControlsSession_iface;
    LONG ref;
    HWND hwnd;
    HSTRING app_id;
};

static void session_destroy( struct session *impl )
{
    WindowsDeleteString( impl->app_id );
    free( impl );
}

CONTROL_OBJECT( session, IGlobalSystemMediaTransportControlsSession, struct session,
                &IID_IGlobalSystemMediaTransportControlsSession, session_destroy )
CONTROL_INSPECTABLE( session, IGlobalSystemMediaTransportControlsSession,
                     RuntimeClass_Windows_Media_Control_GlobalSystemMediaTransportControlsSession )

static HRESULT WINAPI session_get_SourceAppUserModelId( IGlobalSystemMediaTransportControlsSession *iface, HSTRING *value )
{
    if (!value) return E_POINTER;
    return WindowsDuplicateString( session_impl( iface )->app_id, value );
}

static HRESULT WINAPI session_TryGetMediaPropertiesAsync( IGlobalSystemMediaTransportControlsSession *iface,
                                                          IAsyncOperation_GlobalSystemMediaTransportControlsSessionMediaProperties **operation )
{
    struct session *session = session_impl( iface );
    struct media_properties *impl;
    WCHAR text[512], *artist = NULL;
    HRESULT hr;

    if (!operation) return E_POINTER;
    *operation = NULL;
    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IGlobalSystemMediaTransportControlsSessionMediaProperties_iface.lpVtbl = &media_properties_vtbl;
    impl->ref = 1;
    text[0] = 0;
    InternalGetWindowText( session->hwnd, text, ARRAY_SIZE(text) );
    if ((artist = wcschr( text, '\n' ))) *artist++ = 0;
    impl->type = session_prop( session->hwnd, MEDIA_SESSION_TYPE );
    hr = WindowsCreateString( text, wcslen( text ), &impl->title );
    if (SUCCEEDED(hr) && artist) hr = WindowsCreateString( artist, wcslen( artist ), &impl->artist );
    if (SUCCEEDED(hr))
        hr = async_create( &IID_IAsyncOperation_GlobalSystemMediaTransportControlsSessionMediaProperties,
                           (IInspectable *)&impl->IGlobalSystemMediaTransportControlsSessionMediaProperties_iface,
                           FALSE, FALSE, (void **)operation );
    IGlobalSystemMediaTransportControlsSessionMediaProperties_Release( &impl->IGlobalSystemMediaTransportControlsSessionMediaProperties_iface );
    return hr;
}

static TimeSpan session_span( HWND hwnd, const WCHAR *name, ULONG base )
{
    TimeSpan span;

    span.Duration = ((LONGLONG)base + session_prop( hwnd, name )) * 10000;
    return span;
}

static HRESULT WINAPI session_GetTimelineProperties( IGlobalSystemMediaTransportControlsSession *iface,
                                                     IGlobalSystemMediaTransportControlsSessionTimelineProperties **result )
{
    struct session *session = session_impl( iface );
    struct timeline_snapshot *impl;
    ULONG start = session_prop( session->hwnd, MEDIA_SESSION_START );
    DWORD age = GetTickCount() - session_prop( session->hwnd, MEDIA_SESSION_POSITION_TICK );
    ULARGE_INTEGER now;
    FILETIME file_time;

    if (!result) return E_POINTER;
    *result = NULL;
    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IGlobalSystemMediaTransportControlsSessionTimelineProperties_iface.lpVtbl = &timeline_snapshot_vtbl;
    impl->ref = 1;
    impl->start = session_span( session->hwnd, MEDIA_SESSION_START, 0 );
    impl->end = session_span( session->hwnd, MEDIA_SESSION_LENGTH, start );
    impl->min_seek = session_span( session->hwnd, MEDIA_SESSION_MIN_SEEK, 0 );
    impl->max_seek = session_span( session->hwnd, MEDIA_SESSION_MAX_SEEK, 0 );
    impl->position = session_span( session->hwnd, MEDIA_SESSION_POSITION, start );
    GetSystemTimeAsFileTime( &file_time );
    now.LowPart = file_time.dwLowDateTime;
    now.HighPart = file_time.dwHighDateTime;
    impl->updated.UniversalTime = now.QuadPart - (LONGLONG)age * 10000;
    *result = &impl->IGlobalSystemMediaTransportControlsSessionTimelineProperties_iface;
    return S_OK;
}

static HRESULT WINAPI session_GetPlaybackInfo( IGlobalSystemMediaTransportControlsSession *iface,
                                               IGlobalSystemMediaTransportControlsSessionPlaybackInfo **result )
{
    struct session *session = session_impl( iface );
    struct playback_info *impl;

    if (!result) return E_POINTER;
    *result = NULL;
    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IGlobalSystemMediaTransportControlsSessionPlaybackInfo_iface.lpVtbl = &playback_info_vtbl;
    impl->ref = 1;
    impl->status = session_prop( session->hwnd, MEDIA_SESSION_STATUS );
    impl->type = session_prop( session->hwnd, MEDIA_SESSION_TYPE );
    impl->controls = session_prop( session->hwnd, MEDIA_SESSION_CONTROLS );
    impl->shuffle = session_prop( session->hwnd, MEDIA_SESSION_SHUFFLE );
    impl->repeat = session_prop( session->hwnd, MEDIA_SESSION_REPEAT );
    impl->rate = session_prop( session->hwnd, MEDIA_SESSION_RATE );
    *result = &impl->IGlobalSystemMediaTransportControlsSessionPlaybackInfo_iface;
    return S_OK;
}

static HRESULT session_command( IGlobalSystemMediaTransportControlsSession *iface, ULONG mask, UINT command,
                                IAsyncOperation_boolean **operation )
{
    HWND hwnd = session_impl( iface )->hwnd;
    BOOL sent = FALSE;

    if (!operation) return E_POINTER;
    if (session_active( hwnd ) && (session_prop( hwnd, MEDIA_SESSION_CONTROLS ) & mask))
        sent = PostMessageW( hwnd, WM_APPCOMMAND, 0, MAKELPARAM( 0, command ) );
    return async_boolean_create( sent, operation );
}

static HRESULT session_change( IGlobalSystemMediaTransportControlsSession *iface, MEDIA_SESSION_REQUEST kind, LPARAM value,
                               IAsyncOperation_boolean **operation )
{
    HWND hwnd = session_impl( iface )->hwnd;
    UINT message = RegisterWindowMessageW( MEDIA_SESSION_REQUEST_MESSAGE );
    BOOL sent = FALSE;

    if (!operation) return E_POINTER;
    if (message && session_active( hwnd ) && (session_prop( hwnd, MEDIA_SESSION_CONTROLS ) & MEDIA_SESSION_CONTROL_REQUEST( kind )))
        sent = PostMessageW( hwnd, message, kind, value );
    return async_boolean_create( sent, operation );
}

#define SESSION_COMMAND( name, button, command )                                                                    \
    static HRESULT WINAPI session_##name( IGlobalSystemMediaTransportControlsSession *iface, IAsyncOperation_boolean **operation ) \
    {                                                                                                               \
        return session_command( iface, MEDIA_SESSION_CONTROL_BUTTON( button ), command, operation );                \
    }

SESSION_COMMAND( TryPlayAsync, SystemMediaTransportControlsButton_Play, APPCOMMAND_MEDIA_PLAY )
SESSION_COMMAND( TryPauseAsync, SystemMediaTransportControlsButton_Pause, APPCOMMAND_MEDIA_PAUSE )
SESSION_COMMAND( TryStopAsync, SystemMediaTransportControlsButton_Stop, APPCOMMAND_MEDIA_STOP )
SESSION_COMMAND( TryRecordAsync, SystemMediaTransportControlsButton_Record, APPCOMMAND_MEDIA_RECORD )
SESSION_COMMAND( TryFastForwardAsync, SystemMediaTransportControlsButton_FastForward, APPCOMMAND_MEDIA_FAST_FORWARD )
SESSION_COMMAND( TryRewindAsync, SystemMediaTransportControlsButton_Rewind, APPCOMMAND_MEDIA_REWIND )
SESSION_COMMAND( TrySkipNextAsync, SystemMediaTransportControlsButton_Next, APPCOMMAND_MEDIA_NEXTTRACK )
SESSION_COMMAND( TrySkipPreviousAsync, SystemMediaTransportControlsButton_Previous, APPCOMMAND_MEDIA_PREVIOUSTRACK )
SESSION_COMMAND( TryChangeChannelUpAsync, SystemMediaTransportControlsButton_ChannelUp, APPCOMMAND_MEDIA_CHANNEL_UP )
SESSION_COMMAND( TryChangeChannelDownAsync, SystemMediaTransportControlsButton_ChannelDown, APPCOMMAND_MEDIA_CHANNEL_DOWN )

static HRESULT WINAPI session_TryTogglePlayPauseAsync( IGlobalSystemMediaTransportControlsSession *iface, IAsyncOperation_boolean **operation )
{
    return session_command( iface, MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Play ) |
                                   MEDIA_SESSION_CONTROL_BUTTON( SystemMediaTransportControlsButton_Pause ),
                            APPCOMMAND_MEDIA_PLAY_PAUSE, operation );
}

static HRESULT WINAPI session_TryChangeAutoRepeatModeAsync( IGlobalSystemMediaTransportControlsSession *iface,
                                                            MediaPlaybackAutoRepeatMode mode, IAsyncOperation_boolean **operation )
{
    return session_change( iface, MEDIA_SESSION_REQUEST_REPEAT, mode, operation );
}

static HRESULT WINAPI session_TryChangePlaybackRateAsync( IGlobalSystemMediaTransportControlsSession *iface, DOUBLE rate,
                                                          IAsyncOperation_boolean **operation )
{
    return session_change( iface, MEDIA_SESSION_REQUEST_RATE, (LPARAM)(rate * 1000.0 + (rate < 0 ? -0.5 : 0.5)), operation );
}

static HRESULT WINAPI session_TryChangeShuffleActiveAsync( IGlobalSystemMediaTransportControlsSession *iface, boolean shuffle,
                                                           IAsyncOperation_boolean **operation )
{
    return session_change( iface, MEDIA_SESSION_REQUEST_SHUFFLE, !!shuffle, operation );
}

static HRESULT WINAPI session_TryChangePlaybackPositionAsync( IGlobalSystemMediaTransportControlsSession *iface, INT64 position,
                                                              IAsyncOperation_boolean **operation )
{
    if (position < 0) return async_boolean_create( FALSE, operation );
    return session_change( iface, MEDIA_SESSION_REQUEST_POSITION, (LPARAM)(position / 10000), operation );
}

static EventRegistrationToken next_event_token = {.value = 1};

static HRESULT event_add( IUnknown *handler, EventRegistrationToken *token )
{
    /* TODO: raise the change events once session windows notify their changes */
    if (!handler || !token) return E_INVALIDARG;
    token->value = InterlockedIncrement64( &next_event_token.value );
    return S_OK;
}

static HRESULT WINAPI session_add_TimelinePropertiesChanged( IGlobalSystemMediaTransportControlsSession *iface,
    ITypedEventHandler_GlobalSystemMediaTransportControlsSession_TimelinePropertiesChangedEventArgs *handler, EventRegistrationToken *token )
{
    return event_add( (IUnknown *)handler, token );
}

static HRESULT WINAPI session_remove_TimelinePropertiesChanged( IGlobalSystemMediaTransportControlsSession *iface, EventRegistrationToken token )
{
    return S_OK;
}

static HRESULT WINAPI session_add_PlaybackInfoChanged( IGlobalSystemMediaTransportControlsSession *iface,
    ITypedEventHandler_GlobalSystemMediaTransportControlsSession_PlaybackInfoChangedEventArgs *handler, EventRegistrationToken *token )
{
    return event_add( (IUnknown *)handler, token );
}

static HRESULT WINAPI session_remove_PlaybackInfoChanged( IGlobalSystemMediaTransportControlsSession *iface, EventRegistrationToken token )
{
    return S_OK;
}

static HRESULT WINAPI session_add_MediaPropertiesChanged( IGlobalSystemMediaTransportControlsSession *iface,
    ITypedEventHandler_GlobalSystemMediaTransportControlsSession_MediaPropertiesChangedEventArgs *handler, EventRegistrationToken *token )
{
    return event_add( (IUnknown *)handler, token );
}

static HRESULT WINAPI session_remove_MediaPropertiesChanged( IGlobalSystemMediaTransportControlsSession *iface, EventRegistrationToken token )
{
    return S_OK;
}

static const struct IGlobalSystemMediaTransportControlsSessionVtbl session_vtbl =
{
    session_QueryInterface,
    session_AddRef,
    session_Release,
    session_GetIids,
    session_GetRuntimeClassName,
    session_GetTrustLevel,
    session_get_SourceAppUserModelId,
    session_TryGetMediaPropertiesAsync,
    session_GetTimelineProperties,
    session_GetPlaybackInfo,
    session_TryPlayAsync,
    session_TryPauseAsync,
    session_TryStopAsync,
    session_TryRecordAsync,
    session_TryFastForwardAsync,
    session_TryRewindAsync,
    session_TrySkipNextAsync,
    session_TrySkipPreviousAsync,
    session_TryChangeChannelUpAsync,
    session_TryChangeChannelDownAsync,
    session_TryTogglePlayPauseAsync,
    session_TryChangeAutoRepeatModeAsync,
    session_TryChangePlaybackRateAsync,
    session_TryChangeShuffleActiveAsync,
    session_TryChangePlaybackPositionAsync,
    session_add_TimelinePropertiesChanged,
    session_remove_TimelinePropertiesChanged,
    session_add_PlaybackInfoChanged,
    session_remove_PlaybackInfoChanged,
    session_add_MediaPropertiesChanged,
    session_remove_MediaPropertiesChanged,
};

static HRESULT session_create( HWND hwnd, IGlobalSystemMediaTransportControlsSession **out )
{
    WCHAR path[MAX_PATH], *name = path;
    DWORD size = ARRAY_SIZE(path), pid = 0;
    struct session *impl;
    HANDLE process;
    HRESULT hr;

    *out = NULL;
    path[0] = 0;
    GetWindowThreadProcessId( hwnd, &pid );
    /* FIXME: an explicit application user model ID set by the process is not read */
    if ((process = OpenProcess( PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid )))
    {
        if (QueryFullProcessImageNameW( process, 0, path, &size ) && wcsrchr( path, '\\' )) name = wcsrchr( path, '\\' ) + 1;
        CloseHandle( process );
    }
    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IGlobalSystemMediaTransportControlsSession_iface.lpVtbl = &session_vtbl;
    impl->ref = 1;
    impl->hwnd = hwnd;
    if (FAILED(hr = WindowsCreateString( name, wcslen( name ), &impl->app_id )))
    {
        free( impl );
        return hr;
    }
    *out = &impl->IGlobalSystemMediaTransportControlsSession_iface;
    return S_OK;
}

struct manager
{
    IGlobalSystemMediaTransportControlsSessionManager IGlobalSystemMediaTransportControlsSessionManager_iface;
    LONG ref;
};

CONTROL_OBJECT( manager, IGlobalSystemMediaTransportControlsSessionManager, struct manager,
                &IID_IGlobalSystemMediaTransportControlsSessionManager, free_object )
CONTROL_INSPECTABLE( manager, IGlobalSystemMediaTransportControlsSessionManager,
                     RuntimeClass_Windows_Media_Control_GlobalSystemMediaTransportControlsSessionManager )

static HWND manager_current_window(void)
{
    HWND hwnd = NULL, best = NULL;
    BOOL best_playing = FALSE, playing;
    DWORD best_tick = 0, tick;

    while ((hwnd = FindWindowExW( HWND_MESSAGE, hwnd, MEDIA_SESSION_CLASS, NULL )))
    {
        if (!session_active( hwnd )) continue;
        playing = session_prop( hwnd, MEDIA_SESSION_STATUS ) == MediaPlaybackStatus_Playing + 1;
        tick = session_prop( hwnd, MEDIA_SESSION_TICK );
        if (!best || (playing && !best_playing) || (playing == best_playing && (LONG)(tick - best_tick) > 0))
        {
            best = hwnd;
            best_playing = playing;
            best_tick = tick;
        }
    }
    return best;
}

static HRESULT WINAPI manager_GetCurrentSession( IGlobalSystemMediaTransportControlsSessionManager *iface,
                                                 IGlobalSystemMediaTransportControlsSession **result )
{
    HWND hwnd;

    if (!result) return E_POINTER;
    *result = NULL;
    if (!(hwnd = manager_current_window())) return S_OK;
    return session_create( hwnd, result );
}

static HRESULT WINAPI manager_GetSessions( IGlobalSystemMediaTransportControlsSessionManager *iface,
                                           IVectorView_GlobalSystemMediaTransportControlsSession **result )
{
    IGlobalSystemMediaTransportControlsSession *session;
    struct vector_view *sessions;
    HWND hwnd = NULL;
    UINT32 count = 0;
    HRESULT hr;

    if (!result) return E_POINTER;
    *result = NULL;
    while ((hwnd = FindWindowExW( HWND_MESSAGE, hwnd, MEDIA_SESSION_CLASS, NULL ))) count += session_active( hwnd );
    if (!(sessions = vector_create( &IID_IVectorView_GlobalSystemMediaTransportControlsSession,
                                    &IID_IIterable_GlobalSystemMediaTransportControlsSession,
                                    &IID_IIterator_GlobalSystemMediaTransportControlsSession, count )))
        return E_OUTOFMEMORY;
    while (sessions->size < count && (hwnd = FindWindowExW( HWND_MESSAGE, hwnd, MEDIA_SESSION_CLASS, NULL )))
    {
        if (!session_active( hwnd )) continue;
        if (FAILED(hr = session_create( hwnd, &session )))
        {
            IVectorView_IInspectable_Release( &sessions->IVectorView_IInspectable_iface );
            return hr;
        }
        sessions->elements[sessions->size++] = (IInspectable *)session;
    }
    *result = (IVectorView_GlobalSystemMediaTransportControlsSession *)&sessions->IVectorView_IInspectable_iface;
    return S_OK;
}

static HRESULT WINAPI manager_add_CurrentSessionChanged( IGlobalSystemMediaTransportControlsSessionManager *iface,
    ITypedEventHandler_GlobalSystemMediaTransportControlsSessionManager_CurrentSessionChangedEventArgs *handler, EventRegistrationToken *token )
{
    return event_add( (IUnknown *)handler, token );
}

static HRESULT WINAPI manager_remove_CurrentSessionChanged( IGlobalSystemMediaTransportControlsSessionManager *iface, EventRegistrationToken token )
{
    return S_OK;
}

static HRESULT WINAPI manager_add_SessionsChanged( IGlobalSystemMediaTransportControlsSessionManager *iface,
    ITypedEventHandler_GlobalSystemMediaTransportControlsSessionManager_SessionsChangedEventArgs *handler, EventRegistrationToken *token )
{
    return event_add( (IUnknown *)handler, token );
}

static HRESULT WINAPI manager_remove_SessionsChanged( IGlobalSystemMediaTransportControlsSessionManager *iface, EventRegistrationToken token )
{
    return S_OK;
}

static const struct IGlobalSystemMediaTransportControlsSessionManagerVtbl manager_vtbl =
{
    manager_QueryInterface,
    manager_AddRef,
    manager_Release,
    manager_GetIids,
    manager_GetRuntimeClassName,
    manager_GetTrustLevel,
    manager_GetCurrentSession,
    manager_GetSessions,
    manager_add_CurrentSessionChanged,
    manager_remove_CurrentSessionChanged,
    manager_add_SessionsChanged,
    manager_remove_SessionsChanged,
};

struct manager_statics
{
    IActivationFactory IActivationFactory_iface;
    IGlobalSystemMediaTransportControlsSessionManagerStatics IGlobalSystemMediaTransportControlsSessionManagerStatics_iface;
};

static inline struct manager_statics *manager_statics_impl( IActivationFactory *iface )
{
    return CONTAINING_RECORD( iface, struct manager_statics, IActivationFactory_iface );
}

static HRESULT WINAPI manager_factory_QueryInterface( IActivationFactory *iface, REFIID iid, void **out )
{
    struct manager_statics *impl = manager_statics_impl( iface );

    if (IsEqualGUID( iid, &IID_IUnknown ) || IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) || IsEqualGUID( iid, &IID_IActivationFactory ))
    {
        *out = &impl->IActivationFactory_iface;
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IGlobalSystemMediaTransportControlsSessionManagerStatics ))
    {
        *out = &impl->IGlobalSystemMediaTransportControlsSessionManagerStatics_iface;
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI manager_factory_AddRef( IActivationFactory *iface )
{
    return 2;
}

static ULONG WINAPI manager_factory_Release( IActivationFactory *iface )
{
    return 1;
}

CONTROL_INSPECTABLE( manager_factory, IActivationFactory,
                     RuntimeClass_Windows_Media_Control_GlobalSystemMediaTransportControlsSessionManager )

static HRESULT WINAPI manager_factory_ActivateInstance( IActivationFactory *iface, IInspectable **instance )
{
    if (instance) *instance = NULL;
    return E_NOTIMPL;
}

static const struct IActivationFactoryVtbl manager_factory_vtbl =
{
    manager_factory_QueryInterface,
    manager_factory_AddRef,
    manager_factory_Release,
    manager_factory_GetIids,
    manager_factory_GetRuntimeClassName,
    manager_factory_GetTrustLevel,
    manager_factory_ActivateInstance,
};

DEFINE_IINSPECTABLE( manager_statics, IGlobalSystemMediaTransportControlsSessionManagerStatics, struct manager_statics, IActivationFactory_iface )

static HRESULT WINAPI manager_statics_RequestAsync( IGlobalSystemMediaTransportControlsSessionManagerStatics *iface,
                                                    IAsyncOperation_GlobalSystemMediaTransportControlsSessionManager **operation )
{
    struct manager *impl;
    HRESULT hr;

    if (!operation) return E_POINTER;
    *operation = NULL;
    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IGlobalSystemMediaTransportControlsSessionManager_iface.lpVtbl = &manager_vtbl;
    impl->ref = 1;
    hr = async_create( &IID_IAsyncOperation_GlobalSystemMediaTransportControlsSessionManager,
                       (IInspectable *)&impl->IGlobalSystemMediaTransportControlsSessionManager_iface, FALSE, FALSE,
                       (void **)operation );
    IGlobalSystemMediaTransportControlsSessionManager_Release( &impl->IGlobalSystemMediaTransportControlsSessionManager_iface );
    return hr;
}

static const struct IGlobalSystemMediaTransportControlsSessionManagerStaticsVtbl manager_statics_vtbl =
{
    manager_statics_QueryInterface,
    manager_statics_AddRef,
    manager_statics_Release,
    manager_statics_GetIids,
    manager_statics_GetRuntimeClassName,
    manager_statics_GetTrustLevel,
    manager_statics_RequestAsync,
};

static struct manager_statics manager_statics =
{
    {&manager_factory_vtbl},
    {&manager_statics_vtbl},
};

IActivationFactory *session_manager_factory = &manager_statics.IActivationFactory_iface;
