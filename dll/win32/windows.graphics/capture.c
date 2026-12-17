/* WinRT Windows.Graphics.Capture Implementation
 *
 * Copyright 2026 Numan Bashir <kemnem56@gmail.com>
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

#include "private.h"
#include "d3d11.h"
#include "dxgi.h"
#include "wingdi.h"
#include "winuser.h"
#include "roerrorapi.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(display);

#ifndef RO_E_CLOSED
#define RO_E_CLOSED ((HRESULT)0x80000013L)
#endif
#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

static INT64 query_system_relative_time_100ns( void )
{
    LARGE_INTEGER counter, freq;

    QueryPerformanceCounter( &counter );
    QueryPerformanceFrequency( &freq );
    if (freq.QuadPart <= 0)
        return 0;
    return (INT64)((counter.QuadPart * 10000000LL) / freq.QuadPart);
}

static DXGI_FORMAT dxgi_format_from_pixel_format( DirectXPixelFormat pixel_format )
{
    switch (pixel_format)
    {
    case DirectXPixelFormat_B8G8R8A8UIntNormalized:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DirectXPixelFormat_R8G8B8A8UIntNormalized:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DirectXPixelFormat_R16G16B16A16Float:
        return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default:
        return (DXGI_FORMAT)pixel_format;
    }
}

/* ---- Direct3D11 WinRT Surface wrapper (IDirect3DSurface + IDirect3DDxgiInterfaceAccess) ---- */

struct capture_surface
{
    IDirect3DSurface IDirect3DSurface_iface;
    IDirect3DDxgiInterfaceAccess IDirect3DDxgiInterfaceAccess_iface;
    IClosable IClosable_iface;
    LONG ref;
    CRITICAL_SECTION cs;
    ID3D11Texture2D *texture;
    Direct3DSurfaceDescription desc;
    BOOL closed;
};

static inline struct capture_surface *surface_from_IDirect3DSurface( IDirect3DSurface *iface )
{
    return CONTAINING_RECORD( iface, struct capture_surface, IDirect3DSurface_iface );
}

static inline struct capture_surface *surface_from_IDirect3DDxgiInterfaceAccess( IDirect3DDxgiInterfaceAccess *iface )
{
    return CONTAINING_RECORD( iface, struct capture_surface, IDirect3DDxgiInterfaceAccess_iface );
}

static HRESULT WINAPI capture_surface_QueryInterface( IDirect3DSurface *iface, REFIID iid, void **out )
{
    struct capture_surface *impl = surface_from_IDirect3DSurface( iface );

    if (!out)
        return E_POINTER;

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IDirect3DSurface ))
    {
        *out = &impl->IDirect3DSurface_iface;
        IDirect3DSurface_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IDirect3DDxgiInterfaceAccess ))
    {
        *out = &impl->IDirect3DDxgiInterfaceAccess_iface;
        IDirect3DDxgiInterfaceAccess_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IClosable ))
    {
        *out = &impl->IClosable_iface;
        IClosable_AddRef( *out );
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI capture_surface_AddRef( IDirect3DSurface *iface )
{
    struct capture_surface *impl = surface_from_IDirect3DSurface( iface );
    return InterlockedIncrement( &impl->ref );
}

static ULONG WINAPI capture_surface_Release( IDirect3DSurface *iface )
{
    struct capture_surface *impl = surface_from_IDirect3DSurface( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref)
    {
        if (impl->texture)
            ID3D11Texture2D_Release( impl->texture );
        DeleteCriticalSection( &impl->cs );
        HeapFree( GetProcessHeap(), 0, impl );
    }
    return ref;
}

static HRESULT WINAPI capture_surface_GetIids( IDirect3DSurface *iface, ULONG *iid_count, IID **iids )
{
    *iid_count = 0;
    *iids = NULL;
    return S_OK;
}

static HRESULT WINAPI capture_surface_GetRuntimeClassName( IDirect3DSurface *iface, HSTRING *class_name )
{
    return WindowsCreateString( L"Windows.Graphics.DirectX.Direct3D11.IDirect3DSurface", 52, class_name );
}

static HRESULT WINAPI capture_surface_GetTrustLevel( IDirect3DSurface *iface, TrustLevel *trust_level )
{
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI capture_surface_get_Description( IDirect3DSurface *iface, Direct3DSurfaceDescription *value )
{
    struct capture_surface *impl = surface_from_IDirect3DSurface( iface );

    if (!value)
        return E_POINTER;

    EnterCriticalSection( &impl->cs );
    if (impl->closed)
    {
        LeaveCriticalSection( &impl->cs );
        return RO_E_CLOSED;
    }
    *value = impl->desc;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static const struct IDirect3DSurfaceVtbl capture_surface_vtbl =
{
    capture_surface_QueryInterface,
    capture_surface_AddRef,
    capture_surface_Release,
    capture_surface_GetIids,
    capture_surface_GetRuntimeClassName,
    capture_surface_GetTrustLevel,
    capture_surface_get_Description,
};

static HRESULT WINAPI capture_surface_dxgi_QueryInterface( IDirect3DDxgiInterfaceAccess *iface, REFIID iid, void **out )
{
    struct capture_surface *impl = surface_from_IDirect3DDxgiInterfaceAccess( iface );
    return IDirect3DSurface_QueryInterface( &impl->IDirect3DSurface_iface, iid, out );
}

static ULONG WINAPI capture_surface_dxgi_AddRef( IDirect3DDxgiInterfaceAccess *iface )
{
    struct capture_surface *impl = surface_from_IDirect3DDxgiInterfaceAccess( iface );
    return IDirect3DSurface_AddRef( &impl->IDirect3DSurface_iface );
}

static ULONG WINAPI capture_surface_dxgi_Release( IDirect3DDxgiInterfaceAccess *iface )
{
    struct capture_surface *impl = surface_from_IDirect3DDxgiInterfaceAccess( iface );
    return IDirect3DSurface_Release( &impl->IDirect3DSurface_iface );
}

static HRESULT WINAPI capture_surface_dxgi_GetInterface( IDirect3DDxgiInterfaceAccess *iface, REFIID iid, void **out )
{
    struct capture_surface *impl = surface_from_IDirect3DDxgiInterfaceAccess( iface );
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;

    EnterCriticalSection( &impl->cs );
    if (impl->closed || !impl->texture)
        hr = RO_E_CLOSED;
    else
        hr = ID3D11Texture2D_QueryInterface( impl->texture, iid, out );
    LeaveCriticalSection( &impl->cs );
    return hr;
}

static const struct IDirect3DDxgiInterfaceAccessVtbl capture_surface_dxgi_vtbl =
{
    capture_surface_dxgi_QueryInterface,
    capture_surface_dxgi_AddRef,
    capture_surface_dxgi_Release,
    capture_surface_dxgi_GetInterface,
};

DEFINE_IINSPECTABLE_( capture_surface_closable, IClosable, struct capture_surface,
        capture_surface_from_IClosable, IClosable_iface, &impl->IDirect3DSurface_iface )

static HRESULT WINAPI capture_surface_closable_Close( IClosable *iface )
{
    struct capture_surface *impl = capture_surface_from_IClosable( iface );
    ID3D11Texture2D *tex = NULL;

    EnterCriticalSection( &impl->cs );
    impl->closed = TRUE;
    tex = impl->texture;
    impl->texture = NULL;
    LeaveCriticalSection( &impl->cs );

    if (tex)
        ID3D11Texture2D_Release( tex );
    return S_OK;
}

static const struct IClosableVtbl capture_surface_closable_vtbl =
{
    capture_surface_closable_QueryInterface,
    capture_surface_closable_AddRef,
    capture_surface_closable_Release,
    capture_surface_closable_GetIids,
    capture_surface_closable_GetRuntimeClassName,
    capture_surface_closable_GetTrustLevel,
    capture_surface_closable_Close,
};

static struct capture_surface *create_capture_surface( ID3D11Texture2D *texture,
        DirectXPixelFormat format, INT32 width, INT32 height )
{
    struct capture_surface *impl = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*impl) );

    if (!impl)
        return NULL;

    impl->IDirect3DSurface_iface.lpVtbl = &capture_surface_vtbl;
    impl->IDirect3DDxgiInterfaceAccess_iface.lpVtbl = &capture_surface_dxgi_vtbl;
    impl->IClosable_iface.lpVtbl = &capture_surface_closable_vtbl;
    impl->ref = 1;
    InitializeCriticalSection( &impl->cs );
    impl->texture = texture;
    if (texture)
        ID3D11Texture2D_AddRef( texture );
    impl->desc.Width = width;
    impl->desc.Height = height;
    impl->desc.Format = format;
    impl->desc.MultisampleDescription.Count = 1;
    impl->desc.MultisampleDescription.Quality = 0;
    return impl;
}

/* ---- Direct3D11CaptureFrame ---- */

struct capture_frame
{
    IDirect3D11CaptureFrame IDirect3D11CaptureFrame_iface;
    IClosable IClosable_iface;
    LONG ref;
    CRITICAL_SECTION cs;
    struct capture_surface *surface;
    TimeSpan system_relative_time;
    SizeInt32 content_size;
    BOOL closed;
};

static inline struct capture_frame *frame_from_IDirect3D11CaptureFrame( IDirect3D11CaptureFrame *iface )
{
    return CONTAINING_RECORD( iface, struct capture_frame, IDirect3D11CaptureFrame_iface );
}

static HRESULT WINAPI capture_frame_QueryInterface( IDirect3D11CaptureFrame *iface, REFIID iid, void **out )
{
    struct capture_frame *impl = frame_from_IDirect3D11CaptureFrame( iface );

    if (!out)
        return E_POINTER;

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IDirect3D11CaptureFrame ))
    {
        *out = &impl->IDirect3D11CaptureFrame_iface;
        IDirect3D11CaptureFrame_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IClosable ))
    {
        *out = &impl->IClosable_iface;
        IClosable_AddRef( *out );
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI capture_frame_AddRef( IDirect3D11CaptureFrame *iface )
{
    struct capture_frame *impl = frame_from_IDirect3D11CaptureFrame( iface );
    return InterlockedIncrement( &impl->ref );
}

static ULONG WINAPI capture_frame_Release( IDirect3D11CaptureFrame *iface )
{
    struct capture_frame *impl = frame_from_IDirect3D11CaptureFrame( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref)
    {
        if (impl->surface)
            IDirect3DSurface_Release( &impl->surface->IDirect3DSurface_iface );
        DeleteCriticalSection( &impl->cs );
        HeapFree( GetProcessHeap(), 0, impl );
    }
    return ref;
}

static HRESULT WINAPI capture_frame_GetIids( IDirect3D11CaptureFrame *iface, ULONG *iid_count, IID **iids )
{
    *iid_count = 0;
    *iids = NULL;
    return S_OK;
}

static HRESULT WINAPI capture_frame_GetRuntimeClassName( IDirect3D11CaptureFrame *iface, HSTRING *class_name )
{
    return WindowsCreateString( RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFrame,
            wcslen( RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFrame ), class_name );
}

static HRESULT WINAPI capture_frame_GetTrustLevel( IDirect3D11CaptureFrame *iface, TrustLevel *trust_level )
{
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI capture_frame_get_Surface( IDirect3D11CaptureFrame *iface, IDirect3DSurface **value )
{
    struct capture_frame *impl = frame_from_IDirect3D11CaptureFrame( iface );

    if (!value)
        return E_POINTER;
    *value = NULL;

    EnterCriticalSection( &impl->cs );
    if (impl->closed || !impl->surface)
    {
        LeaveCriticalSection( &impl->cs );
        return RO_E_CLOSED;
    }
    *value = &impl->surface->IDirect3DSurface_iface;
    IDirect3DSurface_AddRef( *value );
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static HRESULT WINAPI capture_frame_get_SystemRelativeTime( IDirect3D11CaptureFrame *iface, TimeSpan *value )
{
    struct capture_frame *impl = frame_from_IDirect3D11CaptureFrame( iface );

    if (!value)
        return E_POINTER;

    EnterCriticalSection( &impl->cs );
    if (impl->closed)
    {
        LeaveCriticalSection( &impl->cs );
        return RO_E_CLOSED;
    }
    *value = impl->system_relative_time;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static HRESULT WINAPI capture_frame_get_ContentSize( IDirect3D11CaptureFrame *iface, SizeInt32 *value )
{
    struct capture_frame *impl = frame_from_IDirect3D11CaptureFrame( iface );

    if (!value)
        return E_POINTER;

    EnterCriticalSection( &impl->cs );
    if (impl->closed)
    {
        LeaveCriticalSection( &impl->cs );
        return RO_E_CLOSED;
    }
    *value = impl->content_size;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static const struct IDirect3D11CaptureFrameVtbl capture_frame_vtbl =
{
    capture_frame_QueryInterface,
    capture_frame_AddRef,
    capture_frame_Release,
    capture_frame_GetIids,
    capture_frame_GetRuntimeClassName,
    capture_frame_GetTrustLevel,
    capture_frame_get_Surface,
    capture_frame_get_SystemRelativeTime,
    capture_frame_get_ContentSize,
};

DEFINE_IINSPECTABLE_( capture_frame_closable, IClosable, struct capture_frame,
        capture_frame_from_IClosable, IClosable_iface, &impl->IDirect3D11CaptureFrame_iface )

static HRESULT WINAPI capture_frame_closable_Close( IClosable *iface )
{
    struct capture_frame *impl = capture_frame_from_IClosable( iface );
    struct capture_surface *surf = NULL;

    EnterCriticalSection( &impl->cs );
    impl->closed = TRUE;
    surf = impl->surface;
    impl->surface = NULL;
    LeaveCriticalSection( &impl->cs );

    if (surf)
    {
        IClosable_Close( &surf->IClosable_iface );
        IDirect3DSurface_Release( &surf->IDirect3DSurface_iface );
    }
    return S_OK;
}

static const struct IClosableVtbl capture_frame_closable_vtbl =
{
    capture_frame_closable_QueryInterface,
    capture_frame_closable_AddRef,
    capture_frame_closable_Release,
    capture_frame_closable_GetIids,
    capture_frame_closable_GetRuntimeClassName,
    capture_frame_closable_GetTrustLevel,
    capture_frame_closable_Close,
};

static struct capture_frame *create_capture_frame( struct capture_surface *surface,
        INT64 timestamp_100ns, SizeInt32 content_size )
{
    struct capture_frame *impl = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*impl) );

    if (!impl)
        return NULL;

    impl->IDirect3D11CaptureFrame_iface.lpVtbl = &capture_frame_vtbl;
    impl->IClosable_iface.lpVtbl = &capture_frame_closable_vtbl;
    impl->ref = 1;
    InitializeCriticalSection( &impl->cs );
    impl->surface = surface;
    if (surface)
        IDirect3DSurface_AddRef( &surface->IDirect3DSurface_iface );
    impl->system_relative_time.Duration = timestamp_100ns;
    impl->content_size = content_size;
    return impl;
}

/* ---- GraphicsCaptureItem ---- */

struct item_closed_handler
{
    struct list entry;
    EventRegistrationToken token;
    ITypedEventHandler_GraphicsCaptureItem_IInspectable *handler;
};

struct capture_item
{
    IGraphicsCaptureItem IGraphicsCaptureItem_iface;
    LONG ref;
    CRITICAL_SECTION cs;
    BOOL is_monitor;
    HMONITOR monitor;
    HWND hwnd;
    HSTRING display_name;
    SizeInt32 size;
    struct list closed_handlers;
    INT64 next_token;
};

static const struct IGraphicsCaptureItemVtbl capture_item_vtbl;

static inline struct capture_item *item_from_IGraphicsCaptureItem( IGraphicsCaptureItem *iface )
{
    return CONTAINING_RECORD( iface, struct capture_item, IGraphicsCaptureItem_iface );
}

static void notify_item_closed( struct capture_item *item )
{
    struct item_closed_handler *node;
    ITypedEventHandler_GraphicsCaptureItem_IInspectable **snapshot = NULL;
    SIZE_T count = 0, i = 0;

    EnterCriticalSection( &item->cs );
    LIST_FOR_EACH_ENTRY( node, &item->closed_handlers, struct item_closed_handler, entry )
        count++;
    if (count)
    {
        snapshot = HeapAlloc( GetProcessHeap(), 0, count * sizeof(*snapshot) );
        if (snapshot)
        {
            LIST_FOR_EACH_ENTRY( node, &item->closed_handlers, struct item_closed_handler, entry )
            {
                snapshot[i] = node->handler;
                ITypedEventHandler_GraphicsCaptureItem_IInspectable_AddRef( snapshot[i] );
                i++;
            }
        }
    }
    LeaveCriticalSection( &item->cs );

    if (snapshot)
    {
        for (i = 0; i < count; i++)
        {
            ITypedEventHandler_GraphicsCaptureItem_IInspectable_Invoke(
                    snapshot[i], &item->IGraphicsCaptureItem_iface, NULL );
            ITypedEventHandler_GraphicsCaptureItem_IInspectable_Release( snapshot[i] );
        }
        HeapFree( GetProcessHeap(), 0, snapshot );
    }
}

static HRESULT WINAPI capture_item_QueryInterface( IGraphicsCaptureItem *iface, REFIID iid, void **out )
{
    struct capture_item *impl = item_from_IGraphicsCaptureItem( iface );

    if (!out)
        return E_POINTER;

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IGraphicsCaptureItem ))
    {
        *out = &impl->IGraphicsCaptureItem_iface;
        IGraphicsCaptureItem_AddRef( *out );
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI capture_item_AddRef( IGraphicsCaptureItem *iface )
{
    struct capture_item *impl = item_from_IGraphicsCaptureItem( iface );
    return InterlockedIncrement( &impl->ref );
}

static ULONG WINAPI capture_item_Release( IGraphicsCaptureItem *iface )
{
    struct capture_item *impl = item_from_IGraphicsCaptureItem( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref)
    {
        struct item_closed_handler *node, *next;
        LIST_FOR_EACH_ENTRY_SAFE( node, next, &impl->closed_handlers, struct item_closed_handler, entry )
        {
            list_remove( &node->entry );
            ITypedEventHandler_GraphicsCaptureItem_IInspectable_Release( node->handler );
            HeapFree( GetProcessHeap(), 0, node );
        }
        if (impl->display_name)
            WindowsDeleteString( impl->display_name );
        DeleteCriticalSection( &impl->cs );
        HeapFree( GetProcessHeap(), 0, impl );
    }
    return ref;
}

static HRESULT WINAPI capture_item_GetIids( IGraphicsCaptureItem *iface, ULONG *iid_count, IID **iids )
{
    *iid_count = 0;
    *iids = NULL;
    return S_OK;
}

static HRESULT WINAPI capture_item_GetRuntimeClassName( IGraphicsCaptureItem *iface, HSTRING *class_name )
{
    return WindowsCreateString( RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem,
            wcslen( RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem ), class_name );
}

static HRESULT WINAPI capture_item_GetTrustLevel( IGraphicsCaptureItem *iface, TrustLevel *trust_level )
{
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI capture_item_get_DisplayName( IGraphicsCaptureItem *iface, HSTRING *value )
{
    struct capture_item *impl = item_from_IGraphicsCaptureItem( iface );

    if (!value)
        return E_POINTER;
    return WindowsDuplicateString( impl->display_name, value );
}

static HRESULT WINAPI capture_item_get_Size( IGraphicsCaptureItem *iface, SizeInt32 *value )
{
    struct capture_item *impl = item_from_IGraphicsCaptureItem( iface );

    if (!value)
        return E_POINTER;
    *value = impl->size;
    return S_OK;
}

static HRESULT WINAPI capture_item_add_Closed( IGraphicsCaptureItem *iface,
        ITypedEventHandler_GraphicsCaptureItem_IInspectable *handler, EventRegistrationToken *token )
{
    struct capture_item *impl = item_from_IGraphicsCaptureItem( iface );
    struct item_closed_handler *node;

    if (!handler || !token)
        return E_POINTER;

    node = HeapAlloc( GetProcessHeap(), 0, sizeof(*node) );
    if (!node)
        return E_OUTOFMEMORY;

    EnterCriticalSection( &impl->cs );
    node->token.value = ++impl->next_token;
    node->handler = handler;
    ITypedEventHandler_GraphicsCaptureItem_IInspectable_AddRef( handler );
    list_add_tail( &impl->closed_handlers, &node->entry );
    *token = node->token;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static HRESULT WINAPI capture_item_remove_Closed( IGraphicsCaptureItem *iface, EventRegistrationToken token )
{
    struct capture_item *impl = item_from_IGraphicsCaptureItem( iface );
    struct item_closed_handler *node, *next;

    EnterCriticalSection( &impl->cs );
    LIST_FOR_EACH_ENTRY_SAFE( node, next, &impl->closed_handlers, struct item_closed_handler, entry )
    {
        if (node->token.value == token.value)
        {
            list_remove( &node->entry );
            LeaveCriticalSection( &impl->cs );
            ITypedEventHandler_GraphicsCaptureItem_IInspectable_Release( node->handler );
            HeapFree( GetProcessHeap(), 0, node );
            return S_OK;
        }
    }
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static const struct IGraphicsCaptureItemVtbl capture_item_vtbl =
{
    capture_item_QueryInterface,
    capture_item_AddRef,
    capture_item_Release,
    capture_item_GetIids,
    capture_item_GetRuntimeClassName,
    capture_item_GetTrustLevel,
    capture_item_get_DisplayName,
    capture_item_get_Size,
    capture_item_add_Closed,
    capture_item_remove_Closed,
};

static HRESULT create_capture_item_for_monitor( HMONITOR monitor, REFIID iid, void **out )
{
    MONITORINFOEXW mi;
    struct capture_item *impl;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!monitor)
        return E_INVALIDARG;

    memset( &mi, 0, sizeof(mi) );
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW( monitor, (LPMONITORINFO)&mi ))
        return E_INVALIDARG;

    impl = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*impl) );
    if (!impl)
        return E_OUTOFMEMORY;

    impl->IGraphicsCaptureItem_iface.lpVtbl = &capture_item_vtbl;
    impl->ref = 1;
    InitializeCriticalSection( &impl->cs );
    list_init( &impl->closed_handlers );
    impl->is_monitor = TRUE;
    impl->monitor = monitor;
    impl->size.Width = mi.rcMonitor.right - mi.rcMonitor.left;
    impl->size.Height = mi.rcMonitor.bottom - mi.rcMonitor.top;
    WindowsCreateString( mi.szDevice, wcslen( mi.szDevice ), &impl->display_name );

    hr = IGraphicsCaptureItem_QueryInterface( &impl->IGraphicsCaptureItem_iface, iid, out );
    IGraphicsCaptureItem_Release( &impl->IGraphicsCaptureItem_iface );
    return hr;
}

static HRESULT create_capture_item_for_window( HWND hwnd, REFIID iid, void **out )
{
    RECT rect;
    WCHAR title[256];
    int title_len;
    struct capture_item *impl;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!hwnd || !IsWindow( hwnd ))
        return E_INVALIDARG;
    if (!GetWindowRect( hwnd, &rect ))
        return HRESULT_FROM_WIN32( GetLastError() );

    impl = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*impl) );
    if (!impl)
        return E_OUTOFMEMORY;

    impl->IGraphicsCaptureItem_iface.lpVtbl = &capture_item_vtbl;
    impl->ref = 1;
    InitializeCriticalSection( &impl->cs );
    list_init( &impl->closed_handlers );
    impl->is_monitor = FALSE;
    impl->hwnd = hwnd;
    impl->size.Width = rect.right - rect.left;
    impl->size.Height = rect.bottom - rect.top;
    title[0] = 0;
    title_len = GetWindowTextW( hwnd, title, ARRAY_SIZE(title) );
    WindowsCreateString( title, title_len > 0 ? (UINT32)title_len : 0, &impl->display_name );

    hr = IGraphicsCaptureItem_QueryInterface( &impl->IGraphicsCaptureItem_iface, iid, out );
    IGraphicsCaptureItem_Release( &impl->IGraphicsCaptureItem_iface );
    return hr;
}

/* ---- GraphicsCaptureItem Activation Factory ---- */

struct capture_item_statics
{
    IActivationFactory IActivationFactory_iface;
    IGraphicsCaptureItemStatics IGraphicsCaptureItemStatics_iface;
    IGraphicsCaptureItemStatics2 IGraphicsCaptureItemStatics2_iface;
    IGraphicsCaptureItemInterop IGraphicsCaptureItemInterop_iface;
    LONG ref;
};

static inline struct capture_item_statics *item_statics_from_IActivationFactory( IActivationFactory *iface )
{
    return CONTAINING_RECORD( iface, struct capture_item_statics, IActivationFactory_iface );
}

static inline struct capture_item_statics *item_statics_from_IGraphicsCaptureItemInterop( IGraphicsCaptureItemInterop *iface )
{
    return CONTAINING_RECORD( iface, struct capture_item_statics, IGraphicsCaptureItemInterop_iface );
}

static HRESULT WINAPI item_factory_QueryInterface( IActivationFactory *iface, REFIID iid, void **out )
{
    struct capture_item_statics *impl = item_statics_from_IActivationFactory( iface );

    if (!out)
        return E_POINTER;

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IActivationFactory ))
    {
        *out = &impl->IActivationFactory_iface;
        IActivationFactory_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IGraphicsCaptureItemStatics ))
    {
        *out = &impl->IGraphicsCaptureItemStatics_iface;
        IGraphicsCaptureItemStatics_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IGraphicsCaptureItemStatics2 ))
    {
        *out = &impl->IGraphicsCaptureItemStatics2_iface;
        IGraphicsCaptureItemStatics2_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IGraphicsCaptureItemInterop ))
    {
        *out = &impl->IGraphicsCaptureItemInterop_iface;
        IGraphicsCaptureItemInterop_AddRef( *out );
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI item_factory_AddRef( IActivationFactory *iface )
{
    struct capture_item_statics *impl = item_statics_from_IActivationFactory( iface );
    return InterlockedIncrement( &impl->ref );
}

static ULONG WINAPI item_factory_Release( IActivationFactory *iface )
{
    struct capture_item_statics *impl = item_statics_from_IActivationFactory( iface );
    return InterlockedDecrement( &impl->ref );
}

static HRESULT WINAPI item_factory_GetIids( IActivationFactory *iface, ULONG *iid_count, IID **iids )
{
    *iid_count = 0;
    *iids = NULL;
    return S_OK;
}

static HRESULT WINAPI item_factory_GetRuntimeClassName( IActivationFactory *iface, HSTRING *class_name )
{
    return WindowsCreateString( RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem,
            wcslen( RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem ), class_name );
}

static HRESULT WINAPI item_factory_GetTrustLevel( IActivationFactory *iface, TrustLevel *trust_level )
{
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI item_factory_ActivateInstance( IActivationFactory *iface, IInspectable **instance )
{
    if (instance)
        *instance = NULL;
    return E_NOTIMPL;
}

static const struct IActivationFactoryVtbl item_factory_vtbl =
{
    item_factory_QueryInterface,
    item_factory_AddRef,
    item_factory_Release,
    item_factory_GetIids,
    item_factory_GetRuntimeClassName,
    item_factory_GetTrustLevel,
    item_factory_ActivateInstance,
};

DEFINE_IINSPECTABLE( item_statics, IGraphicsCaptureItemStatics, struct capture_item_statics, IActivationFactory_iface )

static HRESULT WINAPI item_statics_CreateFromVisual( IGraphicsCaptureItemStatics *iface,
        IVisual *visual, IGraphicsCaptureItem **result )
{
    if (result)
        *result = NULL;
    FIXME( "iface %p, visual %p, result %p stub!\n", iface, visual, result );
    return E_NOTIMPL;
}

static const struct IGraphicsCaptureItemStaticsVtbl item_statics_vtbl =
{
    item_statics_QueryInterface,
    item_statics_AddRef,
    item_statics_Release,
    item_statics_GetIids,
    item_statics_GetRuntimeClassName,
    item_statics_GetTrustLevel,
    item_statics_CreateFromVisual,
};

DEFINE_IINSPECTABLE( item_statics2, IGraphicsCaptureItemStatics2, struct capture_item_statics, IActivationFactory_iface )

static HRESULT WINAPI item_statics2_TryCreateFromWindowId( IGraphicsCaptureItemStatics2 *iface,
        WindowId window_id, IGraphicsCaptureItem **result )
{
    return create_capture_item_for_window( (HWND)(ULONG_PTR)window_id.Value, &IID_IGraphicsCaptureItem, (void **)result );
}

static HRESULT WINAPI item_statics2_TryCreateFromDisplayId( IGraphicsCaptureItemStatics2 *iface,
        DisplayId display_id, IGraphicsCaptureItem **result )
{
    return create_capture_item_for_monitor( (HMONITOR)(ULONG_PTR)display_id.Value, &IID_IGraphicsCaptureItem, (void **)result );
}

static const struct IGraphicsCaptureItemStatics2Vtbl item_statics2_vtbl =
{
    item_statics2_QueryInterface,
    item_statics2_AddRef,
    item_statics2_Release,
    item_statics2_GetIids,
    item_statics2_GetRuntimeClassName,
    item_statics2_GetTrustLevel,
    item_statics2_TryCreateFromWindowId,
    item_statics2_TryCreateFromDisplayId,
};

static HRESULT WINAPI item_interop_QueryInterface( IGraphicsCaptureItemInterop *iface, REFIID iid, void **out )
{
    struct capture_item_statics *impl = item_statics_from_IGraphicsCaptureItemInterop( iface );
    return IActivationFactory_QueryInterface( &impl->IActivationFactory_iface, iid, out );
}

static ULONG WINAPI item_interop_AddRef( IGraphicsCaptureItemInterop *iface )
{
    struct capture_item_statics *impl = item_statics_from_IGraphicsCaptureItemInterop( iface );
    return IActivationFactory_AddRef( &impl->IActivationFactory_iface );
}

static ULONG WINAPI item_interop_Release( IGraphicsCaptureItemInterop *iface )
{
    struct capture_item_statics *impl = item_statics_from_IGraphicsCaptureItemInterop( iface );
    return IActivationFactory_Release( &impl->IActivationFactory_iface );
}

static HRESULT WINAPI item_interop_CreateForWindow( IGraphicsCaptureItemInterop *iface,
        HWND window, REFIID iid, void **result )
{
    return create_capture_item_for_window( window, iid, result );
}

static HRESULT WINAPI item_interop_CreateForMonitor( IGraphicsCaptureItemInterop *iface,
        HMONITOR monitor, REFIID iid, void **result )
{
    return create_capture_item_for_monitor( monitor, iid, result );
}

static const struct IGraphicsCaptureItemInteropVtbl item_interop_vtbl =
{
    item_interop_QueryInterface,
    item_interop_AddRef,
    item_interop_Release,
    item_interop_CreateForWindow,
    item_interop_CreateForMonitor,
};

static struct capture_item_statics capture_item_statics_obj =
{
    { &item_factory_vtbl },
    { &item_statics_vtbl },
    { &item_statics2_vtbl },
    { &item_interop_vtbl },
    1,
};

IActivationFactory *capture_item_factory = &capture_item_statics_obj.IActivationFactory_iface;

/* ---- Direct3D11CaptureFramePool & GraphicsCaptureSession ---- */

struct pool_arrived_handler
{
    struct list entry;
    EventRegistrationToken token;
    ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *handler;
};

struct capture_frame_pool
{
    IDirect3D11CaptureFramePool IDirect3D11CaptureFramePool_iface;
    IClosable IClosable_iface;
    LONG ref;
    CRITICAL_SECTION cs;
    ID3D11Device *d3d_device;
    DirectXPixelFormat pixel_format;
    INT32 max_buffers;
    SizeInt32 size;
    struct capture_frame **queue;
    INT32 queue_head;
    INT32 queue_count;
    struct list handlers;
    INT64 next_token;
    BOOL closed;
};

struct capture_session
{
    IGraphicsCaptureSession IGraphicsCaptureSession_iface;
    IGraphicsCaptureSession2 IGraphicsCaptureSession2_iface;
    IGraphicsCaptureSession3 IGraphicsCaptureSession3_iface;
    IClosable IClosable_iface;
    LONG ref;
    CRITICAL_SECTION cs;
    struct capture_frame_pool *pool;
    struct capture_item *item;
    HANDLE stop_event;
    HANDLE worker_thread;
    boolean cursor_capture_enabled;
    boolean border_required;
    BOOL started;
    BOOL closed;
};

static HRESULT extract_d3d11_device( IDirect3DDevice *winrt_device, ID3D11Device **out_device )
{
    IDirect3DDxgiInterfaceAccess *access = NULL;
    IDXGIDevice *dxgi_device = NULL;
    HRESULT hr;

    *out_device = NULL;
    if (!winrt_device)
        return E_INVALIDARG;

    hr = IDirect3DDevice_QueryInterface( winrt_device, &IID_IDirect3DDxgiInterfaceAccess, (void **)&access );
    if (FAILED(hr))
        return hr;

    hr = IDirect3DDxgiInterfaceAccess_GetInterface( access, &IID_ID3D11Device, (void **)out_device );
    if (FAILED(hr))
    {
        hr = IDirect3DDxgiInterfaceAccess_GetInterface( access, &IID_IDXGIDevice, (void **)&dxgi_device );
        if (SUCCEEDED(hr))
        {
            hr = IDXGIDevice_QueryInterface( dxgi_device, &IID_ID3D11Device, (void **)out_device );
            IDXGIDevice_Release( dxgi_device );
        }
    }
    IDirect3DDxgiInterfaceAccess_Release( access );
    return hr;
}

static void pool_push_frame_and_notify( struct capture_frame_pool *pool, struct capture_frame *frame )
{
    struct capture_frame *dropped = NULL;
    struct pool_arrived_handler *node;
    ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable **snapshot = NULL;
    SIZE_T count = 0, i = 0;

    EnterCriticalSection( &pool->cs );
    if (pool->closed || !pool->queue || pool->max_buffers <= 0)
    {
        LeaveCriticalSection( &pool->cs );
        IDirect3D11CaptureFrame_Release( &frame->IDirect3D11CaptureFrame_iface );
        return;
    }

    if (pool->queue_count >= pool->max_buffers)
    {
        dropped = pool->queue[pool->queue_head];
        pool->queue[pool->queue_head] = NULL;
        pool->queue_head = (pool->queue_head + 1) % pool->max_buffers;
        pool->queue_count--;
    }

    pool->queue[(pool->queue_head + pool->queue_count) % pool->max_buffers] = frame;
    pool->queue_count++;

    LIST_FOR_EACH_ENTRY( node, &pool->handlers, struct pool_arrived_handler, entry )
        count++;
    if (count)
    {
        snapshot = HeapAlloc( GetProcessHeap(), 0, count * sizeof(*snapshot) );
        if (snapshot)
        {
            LIST_FOR_EACH_ENTRY( node, &pool->handlers, struct pool_arrived_handler, entry )
            {
                snapshot[i] = node->handler;
                ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable_AddRef( snapshot[i] );
                i++;
            }
        }
    }
    LeaveCriticalSection( &pool->cs );

    if (dropped)
        IDirect3D11CaptureFrame_Release( &dropped->IDirect3D11CaptureFrame_iface );

    if (snapshot)
    {
        for (i = 0; i < count; i++)
        {
            ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable_Invoke(
                    snapshot[i], &pool->IDirect3D11CaptureFramePool_iface, NULL );
            ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable_Release( snapshot[i] );
        }
        HeapFree( GetProcessHeap(), 0, snapshot );
    }
}

static void capture_one_frame( struct capture_session *session )
{
    struct capture_frame_pool *pool = session->pool;
    struct capture_item *item = session->item;
    ID3D11Device *device = NULL;
    DirectXPixelFormat pixel_format;
    SizeInt32 pool_size, content_size;
    RECT src_rect;
    HDC src_dc = NULL, mem_dc = NULL;
    HBITMAP dib = NULL, old_bmp = NULL;
    BITMAPINFO bmi;
    void *bits = NULL;
    D3D11_TEXTURE2D_DESC tex_desc;
    D3D11_SUBRESOURCE_DATA init_data;
    ID3D11Texture2D *texture = NULL;
    struct capture_surface *surface = NULL;
    struct capture_frame *frame = NULL;
    HRESULT hr;

    if (item->is_monitor)
    {
        MONITORINFO mi;
        memset( &mi, 0, sizeof(mi) );
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW( item->monitor, &mi ))
        {
            notify_item_closed( item );
            SetEvent( session->stop_event );
            return;
        }
        src_rect = mi.rcMonitor;
    }
    else
    {
        if (!IsWindow( item->hwnd ) || !GetWindowRect( item->hwnd, &src_rect ))
        {
            notify_item_closed( item );
            SetEvent( session->stop_event );
            return;
        }
    }

    content_size.Width = src_rect.right - src_rect.left;
    content_size.Height = src_rect.bottom - src_rect.top;
    if (content_size.Width <= 0 || content_size.Height <= 0)
        return;

    EnterCriticalSection( &pool->cs );
    if (pool->closed || !pool->d3d_device || pool->size.Width <= 0 || pool->size.Height <= 0)
    {
        LeaveCriticalSection( &pool->cs );
        return;
    }
    device = pool->d3d_device;
    ID3D11Device_AddRef( device );
    pixel_format = pool->pixel_format;
    pool_size = pool->size;
    LeaveCriticalSection( &pool->cs );

    memset( &bmi, 0, sizeof(bmi) );
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = pool_size.Width;
    bmi.bmiHeader.biHeight = -pool_size.Height; /* top-down */
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    src_dc = GetDC( NULL );
    if (!src_dc)
        goto done;
    mem_dc = CreateCompatibleDC( src_dc );
    if (!mem_dc)
        goto done;
    dib = CreateDIBSection( mem_dc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0 );
    if (!dib || !bits)
        goto done;
    old_bmp = SelectObject( mem_dc, dib );

    if (item->is_monitor)
    {
        BitBlt( mem_dc, 0, 0, pool_size.Width, pool_size.Height,
                src_dc, src_rect.left, src_rect.top, SRCCOPY | CAPTUREBLT );
    }
    else
    {
        if (!PrintWindow( item->hwnd, mem_dc, PW_RENDERFULLCONTENT ))
        {
            BitBlt( mem_dc, 0, 0, pool_size.Width, pool_size.Height,
                    src_dc, src_rect.left, src_rect.top, SRCCOPY | CAPTUREBLT );
        }
    }

    memset( &tex_desc, 0, sizeof(tex_desc) );
    tex_desc.Width = (UINT)pool_size.Width;
    tex_desc.Height = (UINT)pool_size.Height;
    tex_desc.MipLevels = 1;
    tex_desc.ArraySize = 1;
    tex_desc.Format = dxgi_format_from_pixel_format( pixel_format );
    tex_desc.SampleDesc.Count = 1;
    tex_desc.Usage = D3D11_USAGE_DEFAULT;
    tex_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;

    memset( &init_data, 0, sizeof(init_data) );
    init_data.pSysMem = bits;
    init_data.SysMemPitch = (UINT)pool_size.Width * 4;

    hr = ID3D11Device_CreateTexture2D( device, &tex_desc, &init_data, &texture );
    if (FAILED(hr))
        goto done;

    surface = create_capture_surface( texture, pixel_format, pool_size.Width, pool_size.Height );
    if (!surface)
        goto done;

    frame = create_capture_frame( surface, query_system_relative_time_100ns(), content_size );
    if (!frame)
        goto done;

    pool_push_frame_and_notify( pool, frame );
    frame = NULL;

done:
    if (frame)
        IDirect3D11CaptureFrame_Release( &frame->IDirect3D11CaptureFrame_iface );
    if (surface)
        IDirect3DSurface_Release( &surface->IDirect3DSurface_iface );
    if (texture)
        ID3D11Texture2D_Release( texture );
    if (old_bmp)
        SelectObject( mem_dc, old_bmp );
    if (dib)
        DeleteObject( dib );
    if (mem_dc)
        DeleteDC( mem_dc );
    if (src_dc)
        ReleaseDC( NULL, src_dc );
    if (device)
        ID3D11Device_Release( device );
}

static DWORD WINAPI capture_session_thread( void *arg )
{
    struct capture_session *session = arg;

    for (;;)
    {
        capture_one_frame( session );
        if (WaitForSingleObject( session->stop_event, 16 ) == WAIT_OBJECT_0)
            break;
    }
    return 0;
}

static inline struct capture_session *session_from_IGraphicsCaptureSession( IGraphicsCaptureSession *iface )
{
    return CONTAINING_RECORD( iface, struct capture_session, IGraphicsCaptureSession_iface );
}

static HRESULT WINAPI capture_session_QueryInterface( IGraphicsCaptureSession *iface, REFIID iid, void **out )
{
    struct capture_session *impl = session_from_IGraphicsCaptureSession( iface );

    if (!out)
        return E_POINTER;

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IGraphicsCaptureSession ))
    {
        *out = &impl->IGraphicsCaptureSession_iface;
        IGraphicsCaptureSession_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IGraphicsCaptureSession2 ))
    {
        *out = &impl->IGraphicsCaptureSession2_iface;
        IGraphicsCaptureSession2_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IGraphicsCaptureSession3 ))
    {
        *out = &impl->IGraphicsCaptureSession3_iface;
        IGraphicsCaptureSession3_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IClosable ))
    {
        *out = &impl->IClosable_iface;
        IClosable_AddRef( *out );
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI capture_session_AddRef( IGraphicsCaptureSession *iface )
{
    struct capture_session *impl = session_from_IGraphicsCaptureSession( iface );
    return InterlockedIncrement( &impl->ref );
}

static void capture_session_stop( struct capture_session *impl )
{
    HANDLE thread = NULL;

    EnterCriticalSection( &impl->cs );
    impl->closed = TRUE;
    if (impl->stop_event)
        SetEvent( impl->stop_event );
    thread = impl->worker_thread;
    impl->worker_thread = NULL;
    LeaveCriticalSection( &impl->cs );

    if (thread)
    {
        WaitForSingleObject( thread, INFINITE );
        CloseHandle( thread );
    }
}

static ULONG WINAPI capture_session_Release( IGraphicsCaptureSession *iface )
{
    struct capture_session *impl = session_from_IGraphicsCaptureSession( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref)
    {
        capture_session_stop( impl );
        if (impl->stop_event)
            CloseHandle( impl->stop_event );
        if (impl->pool)
            IDirect3D11CaptureFramePool_Release( &impl->pool->IDirect3D11CaptureFramePool_iface );
        if (impl->item)
            IGraphicsCaptureItem_Release( &impl->item->IGraphicsCaptureItem_iface );
        DeleteCriticalSection( &impl->cs );
        HeapFree( GetProcessHeap(), 0, impl );
    }
    return ref;
}

static HRESULT WINAPI capture_session_GetIids( IGraphicsCaptureSession *iface, ULONG *iid_count, IID **iids )
{
    *iid_count = 0;
    *iids = NULL;
    return S_OK;
}

static HRESULT WINAPI capture_session_GetRuntimeClassName( IGraphicsCaptureSession *iface, HSTRING *class_name )
{
    return WindowsCreateString( RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession,
            wcslen( RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession ), class_name );
}

static HRESULT WINAPI capture_session_GetTrustLevel( IGraphicsCaptureSession *iface, TrustLevel *trust_level )
{
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI capture_session_StartCapture( IGraphicsCaptureSession *iface )
{
    struct capture_session *impl = session_from_IGraphicsCaptureSession( iface );
    HRESULT hr = S_OK;

    EnterCriticalSection( &impl->cs );
    if (impl->closed)
    {
        hr = RO_E_CLOSED;
    }
    else if (!impl->started)
    {
        ResetEvent( impl->stop_event );
        impl->worker_thread = CreateThread( NULL, 0, capture_session_thread, impl, 0, NULL );
        if (!impl->worker_thread)
            hr = HRESULT_FROM_WIN32( GetLastError() );
        else
            impl->started = TRUE;
    }
    LeaveCriticalSection( &impl->cs );
    return hr;
}

static const struct IGraphicsCaptureSessionVtbl capture_session_vtbl =
{
    capture_session_QueryInterface,
    capture_session_AddRef,
    capture_session_Release,
    capture_session_GetIids,
    capture_session_GetRuntimeClassName,
    capture_session_GetTrustLevel,
    capture_session_StartCapture,
};

DEFINE_IINSPECTABLE( capture_session2, IGraphicsCaptureSession2, struct capture_session, IGraphicsCaptureSession_iface )

static HRESULT WINAPI capture_session2_get_IsCursorCaptureEnabled( IGraphicsCaptureSession2 *iface, boolean *value )
{
    struct capture_session *impl = impl_from_IGraphicsCaptureSession2( iface );

    if (!value)
        return E_POINTER;
    EnterCriticalSection( &impl->cs );
    *value = impl->cursor_capture_enabled;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static HRESULT WINAPI capture_session2_put_IsCursorCaptureEnabled( IGraphicsCaptureSession2 *iface, boolean value )
{
    struct capture_session *impl = impl_from_IGraphicsCaptureSession2( iface );

    EnterCriticalSection( &impl->cs );
    impl->cursor_capture_enabled = value;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static const struct IGraphicsCaptureSession2Vtbl capture_session2_vtbl =
{
    capture_session2_QueryInterface,
    capture_session2_AddRef,
    capture_session2_Release,
    capture_session2_GetIids,
    capture_session2_GetRuntimeClassName,
    capture_session2_GetTrustLevel,
    capture_session2_get_IsCursorCaptureEnabled,
    capture_session2_put_IsCursorCaptureEnabled,
};

DEFINE_IINSPECTABLE( capture_session3, IGraphicsCaptureSession3, struct capture_session, IGraphicsCaptureSession_iface )

static HRESULT WINAPI capture_session3_get_IsBorderRequired( IGraphicsCaptureSession3 *iface, boolean *value )
{
    struct capture_session *impl = impl_from_IGraphicsCaptureSession3( iface );

    if (!value)
        return E_POINTER;
    EnterCriticalSection( &impl->cs );
    *value = impl->border_required;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static HRESULT WINAPI capture_session3_put_IsBorderRequired( IGraphicsCaptureSession3 *iface, boolean value )
{
    struct capture_session *impl = impl_from_IGraphicsCaptureSession3( iface );

    EnterCriticalSection( &impl->cs );
    impl->border_required = value;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static const struct IGraphicsCaptureSession3Vtbl capture_session3_vtbl =
{
    capture_session3_QueryInterface,
    capture_session3_AddRef,
    capture_session3_Release,
    capture_session3_GetIids,
    capture_session3_GetRuntimeClassName,
    capture_session3_GetTrustLevel,
    capture_session3_get_IsBorderRequired,
    capture_session3_put_IsBorderRequired,
};

DEFINE_IINSPECTABLE_( capture_session_closable, IClosable, struct capture_session,
        capture_session_from_IClosable, IClosable_iface, &impl->IGraphicsCaptureSession_iface )

static HRESULT WINAPI capture_session_closable_Close( IClosable *iface )
{
    struct capture_session *impl = capture_session_from_IClosable( iface );
    capture_session_stop( impl );
    return S_OK;
}

static const struct IClosableVtbl capture_session_closable_vtbl =
{
    capture_session_closable_QueryInterface,
    capture_session_closable_AddRef,
    capture_session_closable_Release,
    capture_session_closable_GetIids,
    capture_session_closable_GetRuntimeClassName,
    capture_session_closable_GetTrustLevel,
    capture_session_closable_Close,
};

/* ---- Direct3D11CaptureFramePool methods ---- */

static inline struct capture_frame_pool *pool_from_IDirect3D11CaptureFramePool( IDirect3D11CaptureFramePool *iface )
{
    return CONTAINING_RECORD( iface, struct capture_frame_pool, IDirect3D11CaptureFramePool_iface );
}

static void pool_clear_queue_locked( struct capture_frame_pool *impl )
{
    INT32 i;

    if (!impl->queue)
        return;
    for (i = 0; i < impl->queue_count; i++)
    {
        INT32 idx = (impl->queue_head + i) % impl->max_buffers;
        if (impl->queue[idx])
        {
            IDirect3D11CaptureFrame_Release( &impl->queue[idx]->IDirect3D11CaptureFrame_iface );
            impl->queue[idx] = NULL;
        }
    }
    impl->queue_head = 0;
    impl->queue_count = 0;
}

static HRESULT WINAPI frame_pool_QueryInterface( IDirect3D11CaptureFramePool *iface, REFIID iid, void **out )
{
    struct capture_frame_pool *impl = pool_from_IDirect3D11CaptureFramePool( iface );

    if (!out)
        return E_POINTER;

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IDirect3D11CaptureFramePool ))
    {
        *out = &impl->IDirect3D11CaptureFramePool_iface;
        IDirect3D11CaptureFramePool_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IClosable ))
    {
        *out = &impl->IClosable_iface;
        IClosable_AddRef( *out );
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI frame_pool_AddRef( IDirect3D11CaptureFramePool *iface )
{
    struct capture_frame_pool *impl = pool_from_IDirect3D11CaptureFramePool( iface );
    return InterlockedIncrement( &impl->ref );
}

static ULONG WINAPI frame_pool_Release( IDirect3D11CaptureFramePool *iface )
{
    struct capture_frame_pool *impl = pool_from_IDirect3D11CaptureFramePool( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    if (!ref)
    {
        struct pool_arrived_handler *node, *next;
        pool_clear_queue_locked( impl );
        HeapFree( GetProcessHeap(), 0, impl->queue );
        LIST_FOR_EACH_ENTRY_SAFE( node, next, &impl->handlers, struct pool_arrived_handler, entry )
        {
            list_remove( &node->entry );
            ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable_Release( node->handler );
            HeapFree( GetProcessHeap(), 0, node );
        }
        if (impl->d3d_device)
            ID3D11Device_Release( impl->d3d_device );
        DeleteCriticalSection( &impl->cs );
        HeapFree( GetProcessHeap(), 0, impl );
    }
    return ref;
}

static HRESULT WINAPI frame_pool_GetIids( IDirect3D11CaptureFramePool *iface, ULONG *iid_count, IID **iids )
{
    *iid_count = 0;
    *iids = NULL;
    return S_OK;
}

static HRESULT WINAPI frame_pool_GetRuntimeClassName( IDirect3D11CaptureFramePool *iface, HSTRING *class_name )
{
    return WindowsCreateString( RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool,
            wcslen( RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool ), class_name );
}

static HRESULT WINAPI frame_pool_GetTrustLevel( IDirect3D11CaptureFramePool *iface, TrustLevel *trust_level )
{
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI frame_pool_Recreate( IDirect3D11CaptureFramePool *iface, IDirect3DDevice *device,
        DirectXPixelFormat pixel_format, INT32 number_of_buffers, SizeInt32 size )
{
    struct capture_frame_pool *impl = pool_from_IDirect3D11CaptureFramePool( iface );
    ID3D11Device *new_device = NULL;
    struct capture_frame **new_queue;
    HRESULT hr;

    if (!device || number_of_buffers <= 0 || size.Width <= 0 || size.Height <= 0)
        return E_INVALIDARG;

    hr = extract_d3d11_device( device, &new_device );
    if (FAILED(hr))
        return hr;

    new_queue = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)number_of_buffers * sizeof(*new_queue) );
    if (!new_queue)
    {
        ID3D11Device_Release( new_device );
        return E_OUTOFMEMORY;
    }

    EnterCriticalSection( &impl->cs );
    if (impl->closed)
    {
        LeaveCriticalSection( &impl->cs );
        HeapFree( GetProcessHeap(), 0, new_queue );
        ID3D11Device_Release( new_device );
        return RO_E_CLOSED;
    }
    pool_clear_queue_locked( impl );
    HeapFree( GetProcessHeap(), 0, impl->queue );
    if (impl->d3d_device)
        ID3D11Device_Release( impl->d3d_device );
    impl->d3d_device = new_device;
    impl->pixel_format = pixel_format;
    impl->max_buffers = number_of_buffers;
    impl->size = size;
    impl->queue = new_queue;
    impl->queue_head = 0;
    impl->queue_count = 0;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static HRESULT WINAPI frame_pool_TryGetNextFrame( IDirect3D11CaptureFramePool *iface,
        IDirect3D11CaptureFrame **result )
{
    struct capture_frame_pool *impl = pool_from_IDirect3D11CaptureFramePool( iface );
    struct capture_frame *frame = NULL;

    if (!result)
        return E_POINTER;
    *result = NULL;

    EnterCriticalSection( &impl->cs );
    if (impl->closed)
    {
        LeaveCriticalSection( &impl->cs );
        return RO_E_CLOSED;
    }
    if (impl->queue_count > 0)
    {
        frame = impl->queue[impl->queue_head];
        impl->queue[impl->queue_head] = NULL;
        impl->queue_head = (impl->queue_head + 1) % impl->max_buffers;
        impl->queue_count--;
    }
    LeaveCriticalSection( &impl->cs );

    if (frame)
        *result = &frame->IDirect3D11CaptureFrame_iface;
    return S_OK;
}

static HRESULT WINAPI frame_pool_add_FrameArrived( IDirect3D11CaptureFramePool *iface,
        ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *handler, EventRegistrationToken *token )
{
    struct capture_frame_pool *impl = pool_from_IDirect3D11CaptureFramePool( iface );
    struct pool_arrived_handler *node;

    if (!handler || !token)
        return E_POINTER;

    node = HeapAlloc( GetProcessHeap(), 0, sizeof(*node) );
    if (!node)
        return E_OUTOFMEMORY;

    EnterCriticalSection( &impl->cs );
    if (impl->closed)
    {
        LeaveCriticalSection( &impl->cs );
        HeapFree( GetProcessHeap(), 0, node );
        return RO_E_CLOSED;
    }
    node->token.value = ++impl->next_token;
    node->handler = handler;
    ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable_AddRef( handler );
    list_add_tail( &impl->handlers, &node->entry );
    *token = node->token;
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static HRESULT WINAPI frame_pool_remove_FrameArrived( IDirect3D11CaptureFramePool *iface,
        EventRegistrationToken token )
{
    struct capture_frame_pool *impl = pool_from_IDirect3D11CaptureFramePool( iface );
    struct pool_arrived_handler *node, *next;

    EnterCriticalSection( &impl->cs );
    LIST_FOR_EACH_ENTRY_SAFE( node, next, &impl->handlers, struct pool_arrived_handler, entry )
    {
        if (node->token.value == token.value)
        {
            list_remove( &node->entry );
            LeaveCriticalSection( &impl->cs );
            ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable_Release( node->handler );
            HeapFree( GetProcessHeap(), 0, node );
            return S_OK;
        }
    }
    LeaveCriticalSection( &impl->cs );
    return S_OK;
}

static HRESULT WINAPI frame_pool_CreateCaptureSession( IDirect3D11CaptureFramePool *iface,
        IGraphicsCaptureItem *item, IGraphicsCaptureSession **result )
{
    struct capture_frame_pool *impl = pool_from_IDirect3D11CaptureFramePool( iface );
    struct capture_session *session;

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!item || item->lpVtbl != &capture_item_vtbl)
        return E_INVALIDARG;

    EnterCriticalSection( &impl->cs );
    if (impl->closed)
    {
        LeaveCriticalSection( &impl->cs );
        return RO_E_CLOSED;
    }
    LeaveCriticalSection( &impl->cs );

    session = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*session) );
    if (!session)
        return E_OUTOFMEMORY;

    session->stop_event = CreateEventW( NULL, TRUE, FALSE, NULL );
    if (!session->stop_event)
    {
        HeapFree( GetProcessHeap(), 0, session );
        return HRESULT_FROM_WIN32( GetLastError() );
    }

    session->IGraphicsCaptureSession_iface.lpVtbl = &capture_session_vtbl;
    session->IGraphicsCaptureSession2_iface.lpVtbl = &capture_session2_vtbl;
    session->IGraphicsCaptureSession3_iface.lpVtbl = &capture_session3_vtbl;
    session->IClosable_iface.lpVtbl = &capture_session_closable_vtbl;
    session->ref = 1;
    InitializeCriticalSection( &session->cs );
    session->pool = impl;
    IDirect3D11CaptureFramePool_AddRef( &impl->IDirect3D11CaptureFramePool_iface );
    session->item = item_from_IGraphicsCaptureItem( item );
    IGraphicsCaptureItem_AddRef( item );
    session->cursor_capture_enabled = TRUE;
    session->border_required = TRUE;

    *result = &session->IGraphicsCaptureSession_iface;
    return S_OK;
}

static HRESULT WINAPI frame_pool_get_DispatcherQueue( IDirect3D11CaptureFramePool *iface,
        IDispatcherQueue **value )
{
    if (!value)
        return E_POINTER;
    *value = NULL;
    return S_OK;
}

static const struct IDirect3D11CaptureFramePoolVtbl frame_pool_vtbl =
{
    frame_pool_QueryInterface,
    frame_pool_AddRef,
    frame_pool_Release,
    frame_pool_GetIids,
    frame_pool_GetRuntimeClassName,
    frame_pool_GetTrustLevel,
    frame_pool_Recreate,
    frame_pool_TryGetNextFrame,
    frame_pool_add_FrameArrived,
    frame_pool_remove_FrameArrived,
    frame_pool_CreateCaptureSession,
    frame_pool_get_DispatcherQueue,
};

DEFINE_IINSPECTABLE_( frame_pool_closable, IClosable, struct capture_frame_pool,
        frame_pool_from_IClosable, IClosable_iface, &impl->IDirect3D11CaptureFramePool_iface )

static HRESULT WINAPI frame_pool_closable_Close( IClosable *iface )
{
    struct capture_frame_pool *impl = frame_pool_from_IClosable( iface );
    ID3D11Device *dev = NULL;

    EnterCriticalSection( &impl->cs );
    impl->closed = TRUE;
    pool_clear_queue_locked( impl );
    dev = impl->d3d_device;
    impl->d3d_device = NULL;
    LeaveCriticalSection( &impl->cs );

    if (dev)
        ID3D11Device_Release( dev );
    return S_OK;
}

static const struct IClosableVtbl frame_pool_closable_vtbl =
{
    frame_pool_closable_QueryInterface,
    frame_pool_closable_AddRef,
    frame_pool_closable_Release,
    frame_pool_closable_GetIids,
    frame_pool_closable_GetRuntimeClassName,
    frame_pool_closable_GetTrustLevel,
    frame_pool_closable_Close,
};

static HRESULT create_frame_pool( IDirect3DDevice *device, DirectXPixelFormat pixel_format,
        INT32 number_of_buffers, SizeInt32 size, IDirect3D11CaptureFramePool **result )
{
    struct capture_frame_pool *impl;
    ID3D11Device *d3d_device = NULL;
    HRESULT hr;

    if (!result)
        return E_POINTER;
    *result = NULL;
    if (!device || number_of_buffers <= 0 || size.Width <= 0 || size.Height <= 0)
        return E_INVALIDARG;

    hr = extract_d3d11_device( device, &d3d_device );
    if (FAILED(hr))
        return hr;

    impl = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*impl) );
    if (!impl)
    {
        ID3D11Device_Release( d3d_device );
        return E_OUTOFMEMORY;
    }

    impl->queue = HeapAlloc( GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)number_of_buffers * sizeof(*impl->queue) );
    if (!impl->queue)
    {
        ID3D11Device_Release( d3d_device );
        HeapFree( GetProcessHeap(), 0, impl );
        return E_OUTOFMEMORY;
    }

    impl->IDirect3D11CaptureFramePool_iface.lpVtbl = &frame_pool_vtbl;
    impl->IClosable_iface.lpVtbl = &frame_pool_closable_vtbl;
    impl->ref = 1;
    InitializeCriticalSection( &impl->cs );
    list_init( &impl->handlers );
    impl->d3d_device = d3d_device;
    impl->pixel_format = pixel_format;
    impl->max_buffers = number_of_buffers;
    impl->size = size;

    *result = &impl->IDirect3D11CaptureFramePool_iface;
    return S_OK;
}

/* ---- Direct3D11CaptureFramePool Activation Factory ---- */

struct frame_pool_statics
{
    IActivationFactory IActivationFactory_iface;
    IDirect3D11CaptureFramePoolStatics IDirect3D11CaptureFramePoolStatics_iface;
    IDirect3D11CaptureFramePoolStatics2 IDirect3D11CaptureFramePoolStatics2_iface;
    LONG ref;
};

static inline struct frame_pool_statics *pool_statics_from_IActivationFactory( IActivationFactory *iface )
{
    return CONTAINING_RECORD( iface, struct frame_pool_statics, IActivationFactory_iface );
}

static HRESULT WINAPI pool_factory_QueryInterface( IActivationFactory *iface, REFIID iid, void **out )
{
    struct frame_pool_statics *impl = pool_statics_from_IActivationFactory( iface );

    if (!out)
        return E_POINTER;

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IActivationFactory ))
    {
        *out = &impl->IActivationFactory_iface;
        IActivationFactory_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IDirect3D11CaptureFramePoolStatics ))
    {
        *out = &impl->IDirect3D11CaptureFramePoolStatics_iface;
        IDirect3D11CaptureFramePoolStatics_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IDirect3D11CaptureFramePoolStatics2 ))
    {
        *out = &impl->IDirect3D11CaptureFramePoolStatics2_iface;
        IDirect3D11CaptureFramePoolStatics2_AddRef( *out );
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI pool_factory_AddRef( IActivationFactory *iface )
{
    struct frame_pool_statics *impl = pool_statics_from_IActivationFactory( iface );
    return InterlockedIncrement( &impl->ref );
}

static ULONG WINAPI pool_factory_Release( IActivationFactory *iface )
{
    struct frame_pool_statics *impl = pool_statics_from_IActivationFactory( iface );
    return InterlockedDecrement( &impl->ref );
}

static HRESULT WINAPI pool_factory_GetIids( IActivationFactory *iface, ULONG *iid_count, IID **iids )
{
    *iid_count = 0;
    *iids = NULL;
    return S_OK;
}

static HRESULT WINAPI pool_factory_GetRuntimeClassName( IActivationFactory *iface, HSTRING *class_name )
{
    return WindowsCreateString( RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool,
            wcslen( RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool ), class_name );
}

static HRESULT WINAPI pool_factory_GetTrustLevel( IActivationFactory *iface, TrustLevel *trust_level )
{
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI pool_factory_ActivateInstance( IActivationFactory *iface, IInspectable **instance )
{
    if (instance)
        *instance = NULL;
    return E_NOTIMPL;
}

static const struct IActivationFactoryVtbl pool_factory_vtbl =
{
    pool_factory_QueryInterface,
    pool_factory_AddRef,
    pool_factory_Release,
    pool_factory_GetIids,
    pool_factory_GetRuntimeClassName,
    pool_factory_GetTrustLevel,
    pool_factory_ActivateInstance,
};

DEFINE_IINSPECTABLE( pool_statics, IDirect3D11CaptureFramePoolStatics, struct frame_pool_statics, IActivationFactory_iface )

static HRESULT WINAPI pool_statics_Create( IDirect3D11CaptureFramePoolStatics *iface,
        IDirect3DDevice *device, DirectXPixelFormat pixel_format, INT32 number_of_buffers,
        SizeInt32 size, IDirect3D11CaptureFramePool **result )
{
    return create_frame_pool( device, pixel_format, number_of_buffers, size, result );
}

static const struct IDirect3D11CaptureFramePoolStaticsVtbl pool_statics_vtbl =
{
    pool_statics_QueryInterface,
    pool_statics_AddRef,
    pool_statics_Release,
    pool_statics_GetIids,
    pool_statics_GetRuntimeClassName,
    pool_statics_GetTrustLevel,
    pool_statics_Create,
};

DEFINE_IINSPECTABLE( pool_statics2, IDirect3D11CaptureFramePoolStatics2, struct frame_pool_statics, IActivationFactory_iface )

static HRESULT WINAPI pool_statics2_CreateFreeThreaded( IDirect3D11CaptureFramePoolStatics2 *iface,
        IDirect3DDevice *device, DirectXPixelFormat pixel_format, INT32 number_of_buffers,
        SizeInt32 size, IDirect3D11CaptureFramePool **result )
{
    return create_frame_pool( device, pixel_format, number_of_buffers, size, result );
}

static const struct IDirect3D11CaptureFramePoolStatics2Vtbl pool_statics2_vtbl =
{
    pool_statics2_QueryInterface,
    pool_statics2_AddRef,
    pool_statics2_Release,
    pool_statics2_GetIids,
    pool_statics2_GetRuntimeClassName,
    pool_statics2_GetTrustLevel,
    pool_statics2_CreateFreeThreaded,
};

static struct frame_pool_statics frame_pool_statics_obj =
{
    { &pool_factory_vtbl },
    { &pool_statics_vtbl },
    { &pool_statics2_vtbl },
    1,
};

IActivationFactory *capture_frame_pool_factory = &frame_pool_statics_obj.IActivationFactory_iface;

/* ---- GraphicsCaptureSession Activation Factory ---- */

struct session_statics
{
    IActivationFactory IActivationFactory_iface;
    IGraphicsCaptureSessionStatics IGraphicsCaptureSessionStatics_iface;
    LONG ref;
};

static inline struct session_statics *session_statics_from_IActivationFactory( IActivationFactory *iface )
{
    return CONTAINING_RECORD( iface, struct session_statics, IActivationFactory_iface );
}

static HRESULT WINAPI session_factory_QueryInterface( IActivationFactory *iface, REFIID iid, void **out )
{
    struct session_statics *impl = session_statics_from_IActivationFactory( iface );

    if (!out)
        return E_POINTER;

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IActivationFactory ))
    {
        *out = &impl->IActivationFactory_iface;
        IActivationFactory_AddRef( *out );
        return S_OK;
    }
    if (IsEqualGUID( iid, &IID_IGraphicsCaptureSessionStatics ))
    {
        *out = &impl->IGraphicsCaptureSessionStatics_iface;
        IGraphicsCaptureSessionStatics_AddRef( *out );
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI session_factory_AddRef( IActivationFactory *iface )
{
    struct session_statics *impl = session_statics_from_IActivationFactory( iface );
    return InterlockedIncrement( &impl->ref );
}

static ULONG WINAPI session_factory_Release( IActivationFactory *iface )
{
    struct session_statics *impl = session_statics_from_IActivationFactory( iface );
    return InterlockedDecrement( &impl->ref );
}

static HRESULT WINAPI session_factory_GetIids( IActivationFactory *iface, ULONG *iid_count, IID **iids )
{
    *iid_count = 0;
    *iids = NULL;
    return S_OK;
}

static HRESULT WINAPI session_factory_GetRuntimeClassName( IActivationFactory *iface, HSTRING *class_name )
{
    return WindowsCreateString( RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession,
            wcslen( RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession ), class_name );
}

static HRESULT WINAPI session_factory_GetTrustLevel( IActivationFactory *iface, TrustLevel *trust_level )
{
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI session_factory_ActivateInstance( IActivationFactory *iface, IInspectable **instance )
{
    if (instance)
        *instance = NULL;
    return E_NOTIMPL;
}

static const struct IActivationFactoryVtbl session_factory_vtbl =
{
    session_factory_QueryInterface,
    session_factory_AddRef,
    session_factory_Release,
    session_factory_GetIids,
    session_factory_GetRuntimeClassName,
    session_factory_GetTrustLevel,
    session_factory_ActivateInstance,
};

DEFINE_IINSPECTABLE( session_statics_impl, IGraphicsCaptureSessionStatics, struct session_statics, IActivationFactory_iface )

static HRESULT WINAPI session_statics_impl_IsSupported( IGraphicsCaptureSessionStatics *iface, boolean *result )
{
    if (!result)
        return E_POINTER;
    *result = TRUE;
    return S_OK;
}

static const struct IGraphicsCaptureSessionStaticsVtbl session_statics_vtbl =
{
    session_statics_impl_QueryInterface,
    session_statics_impl_AddRef,
    session_statics_impl_Release,
    session_statics_impl_GetIids,
    session_statics_impl_GetRuntimeClassName,
    session_statics_impl_GetTrustLevel,
    session_statics_impl_IsSupported,
};

static struct session_statics session_statics_obj =
{
    { &session_factory_vtbl },
    { &session_statics_vtbl },
    1,
};

IActivationFactory *capture_session_factory = &session_statics_obj.IActivationFactory_iface;
