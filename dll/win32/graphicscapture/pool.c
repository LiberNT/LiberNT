/*
 * PROJECT:     LiberNT Graphics Capture
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D11CaptureFramePool, Direct3D11CaptureFrame and GraphicsCaptureSession
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "private.h"

WINE_DEFAULT_DEBUG_CHANNEL(graphicscapture);

struct pool_buffer
{
    ID3D11Texture2D *Producer;
    IDirect3DSurface *Surface;
    BOOL Busy;
};

struct frame_pool
{
    IDirect3D11CaptureFramePool IDirect3D11CaptureFramePool_iface;
    IClosable IClosable_iface;
    struct weak_reference_source WeakSource;
    CRITICAL_SECTION Lock;
    BOOL Closed;
    BOOL FreeThreaded;
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11Query *Query;
    DirectXPixelFormat Format;
    SizeInt32 Size;
    UINT Generation;
    UINT BufferCount;
    struct pool_buffer *Buffers;
    UINT *Ready;
    UINT ReadyHead;
    UINT ReadyCount;
    SizeInt32 *ReadyContent;
    INT64 *ReadyTime;
    struct event_list FrameArrived;
};

struct capture_frame
{
    IDirect3D11CaptureFrame IDirect3D11CaptureFrame_iface;
    IClosable IClosable_iface;
    LONG Refcount;
    struct frame_pool *Pool;
    UINT Generation;
    UINT Index;
    IDirect3DSurface *Surface;
    SizeInt32 Content;
    INT64 Time;
    LONG Returned;
};

struct capture_engine
{
    LONG Refcount;
    struct frame_pool *Pool;
    struct capture_item *Item;
    volatile LONG Cursor;
    HANDLE Stop;
    HANDLE Thread;
};

struct capture_session
{
    IGraphicsCaptureSession IGraphicsCaptureSession_iface;
    IGraphicsCaptureSession2 IGraphicsCaptureSession2_iface;
    IGraphicsCaptureSession3 IGraphicsCaptureSession3_iface;
    IClosable IClosable_iface;
    LONG Refcount;
    SRWLOCK Lock;
    struct capture_engine *Engine;
    BOOL Started;
    BOOL Closed;
    BOOL Border;
};

static void pool_return_buffer(struct frame_pool *Pool, UINT Generation, UINT Index);

static inline struct frame_pool *
pool_from_IDirect3D11CaptureFramePool(IDirect3D11CaptureFramePool *Iface)
{
    return CONTAINING_RECORD(Iface, struct frame_pool, IDirect3D11CaptureFramePool_iface);
}

static inline struct frame_pool *
pool_from_IClosable(IClosable *Iface)
{
    return CONTAINING_RECORD(Iface, struct frame_pool, IClosable_iface);
}

static inline struct capture_frame *
frame_from_IDirect3D11CaptureFrame(IDirect3D11CaptureFrame *Iface)
{
    return CONTAINING_RECORD(Iface, struct capture_frame, IDirect3D11CaptureFrame_iface);
}

static inline struct capture_frame *
frame_from_IClosable(IClosable *Iface)
{
    return CONTAINING_RECORD(Iface, struct capture_frame, IClosable_iface);
}

static HRESULT WINAPI
frame_QueryInterface(IDirect3D11CaptureFrame *Iface, REFIID Iid, void **Out)
{
    struct capture_frame *Frame = frame_from_IDirect3D11CaptureFrame(Iface);

    if (!Out)
        return E_POINTER;
    *Out = NULL;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IInspectable) ||
        IsEqualGUID(Iid, &IID_IAgileObject) || IsEqualGUID(Iid, &IID_IDirect3D11CaptureFrame))
        *Out = &Frame->IDirect3D11CaptureFrame_iface;
    else if (IsEqualGUID(Iid, &IID_IClosable))
        *Out = &Frame->IClosable_iface;
    else
        return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*Out);
    return S_OK;
}

static ULONG WINAPI
frame_AddRef(IDirect3D11CaptureFrame *Iface)
{
    struct capture_frame *Frame = frame_from_IDirect3D11CaptureFrame(Iface);
    ULONG Refcount = InterlockedIncrement(&Frame->Refcount);

    assert(Refcount > 1);
    return Refcount;
}

static void
frame_return(struct capture_frame *Frame)
{
    if (InterlockedExchange(&Frame->Returned, TRUE))
        return;
    pool_return_buffer(Frame->Pool, Frame->Generation, Frame->Index);
}

static ULONG WINAPI
frame_Release(IDirect3D11CaptureFrame *Iface)
{
    struct capture_frame *Frame = frame_from_IDirect3D11CaptureFrame(Iface);
    ULONG Refcount = InterlockedDecrement(&Frame->Refcount);

    assert(Refcount != ~0u);
    if (!Refcount)
    {
        frame_return(Frame);
        IDirect3DSurface_Release(Frame->Surface);
        IDirect3D11CaptureFramePool_Release(&Frame->Pool->IDirect3D11CaptureFramePool_iface);
        free(Frame);
    }
    return Refcount;
}

static HRESULT WINAPI
frame_GetIids(IDirect3D11CaptureFrame *Iface, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
frame_GetRuntimeClassName(IDirect3D11CaptureFrame *Iface, HSTRING *Name)
{
    return inspectable_class_name(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFrame, Name);
}

static HRESULT WINAPI
frame_GetTrustLevel(IDirect3D11CaptureFrame *Iface, TrustLevel *Level)
{
    if (!Level)
        return E_POINTER;
    *Level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI
frame_get_Surface(IDirect3D11CaptureFrame *Iface, IDirect3DSurface **Value)
{
    struct capture_frame *Frame = frame_from_IDirect3D11CaptureFrame(Iface);

    if (!Value)
        return E_POINTER;
    *Value = NULL;
    if (ReadAcquire(&Frame->Returned))
        return RO_E_CLOSED;
    *Value = Frame->Surface;
    IDirect3DSurface_AddRef(*Value);
    return S_OK;
}

static HRESULT WINAPI
frame_get_SystemRelativeTime(IDirect3D11CaptureFrame *Iface, TimeSpan *Value)
{
    if (!Value)
        return E_POINTER;
    Value->Duration = frame_from_IDirect3D11CaptureFrame(Iface)->Time;
    return S_OK;
}

static HRESULT WINAPI
frame_get_ContentSize(IDirect3D11CaptureFrame *Iface, SizeInt32 *Value)
{
    if (!Value)
        return E_POINTER;
    *Value = frame_from_IDirect3D11CaptureFrame(Iface)->Content;
    return S_OK;
}

static const IDirect3D11CaptureFrameVtbl frame_vtbl =
{
    frame_QueryInterface,
    frame_AddRef,
    frame_Release,
    frame_GetIids,
    frame_GetRuntimeClassName,
    frame_GetTrustLevel,
    frame_get_Surface,
    frame_get_SystemRelativeTime,
    frame_get_ContentSize,
};

static HRESULT WINAPI
frame_closable_QueryInterface(IClosable *Iface, REFIID Iid, void **Out)
{
    return frame_QueryInterface(&frame_from_IClosable(Iface)->IDirect3D11CaptureFrame_iface, Iid, Out);
}

static ULONG WINAPI
frame_closable_AddRef(IClosable *Iface)
{
    return frame_AddRef(&frame_from_IClosable(Iface)->IDirect3D11CaptureFrame_iface);
}

static ULONG WINAPI
frame_closable_Release(IClosable *Iface)
{
    return frame_Release(&frame_from_IClosable(Iface)->IDirect3D11CaptureFrame_iface);
}

static HRESULT WINAPI
frame_closable_GetIids(IClosable *Iface, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
frame_closable_GetRuntimeClassName(IClosable *Iface, HSTRING *Name)
{
    return frame_GetRuntimeClassName(&frame_from_IClosable(Iface)->IDirect3D11CaptureFrame_iface, Name);
}

static HRESULT WINAPI
frame_closable_GetTrustLevel(IClosable *Iface, TrustLevel *Level)
{
    return frame_GetTrustLevel(&frame_from_IClosable(Iface)->IDirect3D11CaptureFrame_iface, Level);
}

static HRESULT WINAPI
frame_closable_Close(IClosable *Iface)
{
    frame_return(frame_from_IClosable(Iface));
    return S_OK;
}

static const IClosableVtbl frame_closable_vtbl =
{
    frame_closable_QueryInterface,
    frame_closable_AddRef,
    frame_closable_Release,
    frame_closable_GetIids,
    frame_closable_GetRuntimeClassName,
    frame_closable_GetTrustLevel,
    frame_closable_Close,
};

static void
pool_release_buffers(struct pool_buffer *Buffers, UINT Count)
{
    UINT Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (Buffers[Index].Surface)
            IDirect3DSurface_Release(Buffers[Index].Surface);
        if (Buffers[Index].Producer)
            ID3D11Texture2D_Release(Buffers[Index].Producer);
    }
    free(Buffers);
}

static void
pool_release_device(struct frame_pool *Pool)
{
    if (Pool->Query)
        ID3D11Query_Release(Pool->Query);
    if (Pool->Context)
        ID3D11DeviceContext_Release(Pool->Context);
    if (Pool->Device)
        ID3D11Device_Release(Pool->Device);
    Pool->Query = NULL;
    Pool->Context = NULL;
    Pool->Device = NULL;
}

static HRESULT
pool_create_buffer(ID3D11Device *Producer, ID3D11Device *Consumer, const D3D11_TEXTURE2D_DESC *Desc,
                   struct pool_buffer *Buffer)
{
    IDXGIResource *Resource = NULL;
    ID3D11Texture2D *Opened = NULL;
    IDXGISurface *Surface = NULL;
    IInspectable *Inspectable = NULL;
    HANDLE Share = NULL;
    HRESULT Hr;

    Hr = ID3D11Device_CreateTexture2D(Producer, Desc, NULL, &Buffer->Producer);
    if (SUCCEEDED(Hr))
        Hr = ID3D11Texture2D_QueryInterface(Buffer->Producer, &IID_IDXGIResource, (void **)&Resource);
    if (SUCCEEDED(Hr))
        Hr = IDXGIResource_GetSharedHandle(Resource, &Share);
    if (SUCCEEDED(Hr))
        Hr = ID3D11Device_OpenSharedResource(Consumer, Share, &IID_ID3D11Texture2D, (void **)&Opened);
    if (SUCCEEDED(Hr))
        Hr = ID3D11Texture2D_QueryInterface(Opened, &IID_IDXGISurface, (void **)&Surface);
    if (SUCCEEDED(Hr))
        Hr = CreateDirect3D11SurfaceFromDXGISurface(Surface, &Inspectable);
    if (SUCCEEDED(Hr))
        Hr = IInspectable_QueryInterface(Inspectable, &IID_IDirect3DSurface, (void **)&Buffer->Surface);

    if (Inspectable)
        IInspectable_Release(Inspectable);
    if (Surface)
        IDXGISurface_Release(Surface);
    if (Opened)
        ID3D11Texture2D_Release(Opened);
    if (Resource)
        IDXGIResource_Release(Resource);
    return Hr;
}

static HRESULT
pool_setup(struct frame_pool *Pool, IDirect3DDevice *WinrtDevice, DirectXPixelFormat Format, INT32 Count,
           SizeInt32 Size)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    IDirect3DDxgiInterfaceAccess *Access = NULL;
    ID3D11Device *Consumer = NULL, *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    ID3D11Query *Query = NULL;
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    struct pool_buffer *Buffers = NULL;
    UINT *Ready = NULL;
    SizeInt32 *ReadyContent = NULL;
    INT64 *ReadyTime = NULL;
    D3D11_TEXTURE2D_DESC Desc;
    D3D11_QUERY_DESC QueryDesc = { D3D11_QUERY_EVENT, 0 };
    UINT Index;
    HRESULT Hr;

    if (!WinrtDevice)
        return E_INVALIDARG;
    if (Count < 1 || Size.Width < 1 || Size.Height < 1)
        return E_INVALIDARG;
    if (Format != DirectXPixelFormat_B8G8R8A8UIntNormalized && Format != DirectXPixelFormat_R16G16B16A16Float)
        return E_INVALIDARG;

    Hr = IDirect3DDevice_QueryInterface(WinrtDevice, &IID_IDirect3DDxgiInterfaceAccess, (void **)&Access);
    if (SUCCEEDED(Hr))
        Hr = IDirect3DDxgiInterfaceAccess_GetInterface(Access, &IID_ID3D11Device, (void **)&Consumer);
    if (SUCCEEDED(Hr))
        Hr = ID3D11Device_QueryInterface(Consumer, &IID_IDXGIDevice, (void **)&DxgiDevice);
    if (SUCCEEDED(Hr))
        Hr = IDXGIDevice_GetAdapter(DxgiDevice, &Adapter);
    if (SUCCEEDED(Hr))
        Hr = D3D11CreateDevice(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                               Levels, ARRAYSIZE(Levels), D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (SUCCEEDED(Hr))
        Hr = ID3D11Device_CreateQuery(Device, &QueryDesc, &Query);
    if (SUCCEEDED(Hr) && (!(Buffers = calloc(Count, sizeof(*Buffers))) || !(Ready = calloc(Count, sizeof(*Ready))) ||
                          !(ReadyContent = calloc(Count, sizeof(*ReadyContent))) ||
                          !(ReadyTime = calloc(Count, sizeof(*ReadyTime)))))
    {
        Hr = E_OUTOFMEMORY;
    }

    Desc.Width = Size.Width;
    Desc.Height = Size.Height;
    Desc.MipLevels = 1;
    Desc.ArraySize = 1;
    Desc.Format = Format == DirectXPixelFormat_R16G16B16A16Float ? DXGI_FORMAT_R16G16B16A16_FLOAT
                                                                  : DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.SampleDesc.Quality = 0;
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    Desc.CPUAccessFlags = 0;
    Desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
    for (Index = 0; SUCCEEDED(Hr) && Index < (UINT)Count; Index++)
        Hr = pool_create_buffer(Device, Consumer, &Desc, &Buffers[Index]);

    if (Adapter)
        IDXGIAdapter_Release(Adapter);
    if (DxgiDevice)
        IDXGIDevice_Release(DxgiDevice);
    if (Consumer)
        ID3D11Device_Release(Consumer);
    if (Access)
        IDirect3DDxgiInterfaceAccess_Release(Access);
    if (FAILED(Hr))
    {
        WARN("Failed to set up the frame pool, hr %#lx.\n", Hr);
        if (Buffers)
            pool_release_buffers(Buffers, Count);
        free(Ready);
        free(ReadyContent);
        free(ReadyTime);
        if (Query)
            ID3D11Query_Release(Query);
        if (Context)
            ID3D11DeviceContext_Release(Context);
        if (Device)
            ID3D11Device_Release(Device);
        return Hr;
    }

    if (Pool->Buffers)
        pool_release_buffers(Pool->Buffers, Pool->BufferCount);
    free(Pool->Ready);
    free(Pool->ReadyContent);
    free(Pool->ReadyTime);
    pool_release_device(Pool);
    Pool->Device = Device;
    Pool->Context = Context;
    Pool->Query = Query;
    Pool->Buffers = Buffers;
    Pool->Ready = Ready;
    Pool->ReadyContent = ReadyContent;
    Pool->ReadyTime = ReadyTime;
    Pool->BufferCount = Count;
    Pool->ReadyHead = 0;
    Pool->ReadyCount = 0;
    Pool->Format = Format;
    Pool->Size = Size;
    Pool->Generation++;
    return S_OK;
}

static void
pool_return_buffer(struct frame_pool *Pool, UINT Generation, UINT Index)
{
    EnterCriticalSection(&Pool->Lock);
    if (Pool->Generation == Generation && Index < Pool->BufferCount)
    {
        assert(Pool->Buffers[Index].Busy);
        Pool->Buffers[Index].Busy = FALSE;
    }
    LeaveCriticalSection(&Pool->Lock);
}

static HRESULT WINAPI
pool_QueryInterface(IDirect3D11CaptureFramePool *Iface, REFIID Iid, void **Out)
{
    struct frame_pool *Pool = pool_from_IDirect3D11CaptureFramePool(Iface);

    if (!Out)
        return E_POINTER;
    *Out = NULL;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IInspectable) ||
        IsEqualGUID(Iid, &IID_IAgileObject) || IsEqualGUID(Iid, &IID_IDirect3D11CaptureFramePool))
        *Out = &Pool->IDirect3D11CaptureFramePool_iface;
    else if (IsEqualGUID(Iid, &IID_IClosable))
        *Out = &Pool->IClosable_iface;
    else if (IsEqualGUID(Iid, &IID_IWeakReferenceSource))
        *Out = &Pool->WeakSource.IWeakReferenceSource_iface;
    else
        return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*Out);
    return S_OK;
}

static ULONG WINAPI
pool_AddRef(IDirect3D11CaptureFramePool *Iface)
{
    struct frame_pool *Pool = pool_from_IDirect3D11CaptureFramePool(Iface);
    ULONG Refcount = weak_reference_strong_add_ref(&Pool->WeakSource);

    assert(Refcount > 1);
    return Refcount;
}

static ULONG WINAPI
pool_Release(IDirect3D11CaptureFramePool *Iface)
{
    struct frame_pool *Pool = pool_from_IDirect3D11CaptureFramePool(Iface);
    ULONG Refcount = weak_reference_strong_release(&Pool->WeakSource);

    assert(Refcount != ~0u);
    if (!Refcount)
    {
        event_list_clear(&Pool->FrameArrived);
        if (Pool->Buffers)
            pool_release_buffers(Pool->Buffers, Pool->BufferCount);
        free(Pool->Ready);
        free(Pool->ReadyContent);
        free(Pool->ReadyTime);
        pool_release_device(Pool);
        DeleteCriticalSection(&Pool->Lock);
        free(Pool);
    }
    return Refcount;
}

static HRESULT WINAPI
pool_GetIids(IDirect3D11CaptureFramePool *Iface, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
pool_GetRuntimeClassName(IDirect3D11CaptureFramePool *Iface, HSTRING *Name)
{
    return inspectable_class_name(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool, Name);
}

static HRESULT WINAPI
pool_GetTrustLevel(IDirect3D11CaptureFramePool *Iface, TrustLevel *Level)
{
    if (!Level)
        return E_POINTER;
    *Level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI
pool_Recreate(IDirect3D11CaptureFramePool *Iface, IDirect3DDevice *Device, DirectXPixelFormat Format,
              INT32 Count, SizeInt32 Size)
{
    struct frame_pool *Pool = pool_from_IDirect3D11CaptureFramePool(Iface);
    HRESULT Hr;

    TRACE("device %p, format %u, buffers %d, size %dx%d.\n", Device, Format, Count, Size.Width, Size.Height);
    EnterCriticalSection(&Pool->Lock);
    Hr = Pool->Closed ? RO_E_CLOSED : pool_setup(Pool, Device, Format, Count, Size);
    LeaveCriticalSection(&Pool->Lock);
    return Hr;
}

static HRESULT WINAPI
pool_TryGetNextFrame(IDirect3D11CaptureFramePool *Iface, IDirect3D11CaptureFrame **Result)
{
    struct frame_pool *Pool = pool_from_IDirect3D11CaptureFramePool(Iface);
    struct capture_frame *Frame;
    UINT Index, Slot;

    if (!Result)
        return E_POINTER;
    *Result = NULL;
    if (!(Frame = calloc(1, sizeof(*Frame))))
        return E_OUTOFMEMORY;

    EnterCriticalSection(&Pool->Lock);
    if (Pool->Closed)
    {
        LeaveCriticalSection(&Pool->Lock);
        free(Frame);
        return RO_E_CLOSED;
    }
    if (!Pool->ReadyCount)
    {
        LeaveCriticalSection(&Pool->Lock);
        free(Frame);
        return S_OK;
    }
    Slot = Pool->ReadyHead;
    Index = Pool->Ready[Slot];
    assert(Index < Pool->BufferCount);
    assert(Pool->Buffers[Index].Busy);
    Pool->ReadyHead = (Pool->ReadyHead + 1) % Pool->BufferCount;
    Pool->ReadyCount--;
    Frame->IDirect3D11CaptureFrame_iface.lpVtbl = &frame_vtbl;
    Frame->IClosable_iface.lpVtbl = &frame_closable_vtbl;
    Frame->Refcount = 1;
    Frame->Pool = Pool;
    Frame->Generation = Pool->Generation;
    Frame->Index = Index;
    Frame->Surface = Pool->Buffers[Index].Surface;
    Frame->Content = Pool->ReadyContent[Slot];
    Frame->Time = Pool->ReadyTime[Slot];
    IDirect3DSurface_AddRef(Frame->Surface);
    IDirect3D11CaptureFramePool_AddRef(&Pool->IDirect3D11CaptureFramePool_iface);
    LeaveCriticalSection(&Pool->Lock);

    *Result = &Frame->IDirect3D11CaptureFrame_iface;
    return S_OK;
}

static HRESULT WINAPI
pool_add_FrameArrived(IDirect3D11CaptureFramePool *Iface,
                      ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *Handler,
                      EventRegistrationToken *Token)
{
    return event_list_add(&pool_from_IDirect3D11CaptureFramePool(Iface)->FrameArrived, (IUnknown *)Handler, Token);
}

static HRESULT WINAPI
pool_remove_FrameArrived(IDirect3D11CaptureFramePool *Iface, EventRegistrationToken Token)
{
    return event_list_remove(&pool_from_IDirect3D11CaptureFramePool(Iface)->FrameArrived, Token);
}

static HRESULT session_create(struct frame_pool *Pool, struct capture_item *Item, IGraphicsCaptureSession **Result);

static HRESULT WINAPI
pool_CreateCaptureSession(IDirect3D11CaptureFramePool *Iface, IGraphicsCaptureItem *ItemIface,
                          IGraphicsCaptureSession **Result)
{
    struct frame_pool *Pool = pool_from_IDirect3D11CaptureFramePool(Iface);
    struct capture_item *Item = capture_item_from_interface(ItemIface);
    BOOL Closed;

    if (!Result)
        return E_POINTER;
    *Result = NULL;
    if (!Item)
        return E_INVALIDARG;
    EnterCriticalSection(&Pool->Lock);
    Closed = Pool->Closed;
    LeaveCriticalSection(&Pool->Lock);
    if (Closed)
        return RO_E_CLOSED;
    return session_create(Pool, Item, Result);
}

static HRESULT WINAPI
pool_get_DispatcherQueue(IDirect3D11CaptureFramePool *Iface, IDispatcherQueue **Value)
{
    if (!Value)
        return E_POINTER;
    /* TODO: the DispatcherQueue of the thread that created a pool with Create */
    *Value = NULL;
    return S_OK;
}

static const IDirect3D11CaptureFramePoolVtbl pool_vtbl =
{
    pool_QueryInterface,
    pool_AddRef,
    pool_Release,
    pool_GetIids,
    pool_GetRuntimeClassName,
    pool_GetTrustLevel,
    pool_Recreate,
    pool_TryGetNextFrame,
    pool_add_FrameArrived,
    pool_remove_FrameArrived,
    pool_CreateCaptureSession,
    pool_get_DispatcherQueue,
};

static HRESULT WINAPI
pool_closable_QueryInterface(IClosable *Iface, REFIID Iid, void **Out)
{
    return pool_QueryInterface(&pool_from_IClosable(Iface)->IDirect3D11CaptureFramePool_iface, Iid, Out);
}

static ULONG WINAPI
pool_closable_AddRef(IClosable *Iface)
{
    return pool_AddRef(&pool_from_IClosable(Iface)->IDirect3D11CaptureFramePool_iface);
}

static ULONG WINAPI
pool_closable_Release(IClosable *Iface)
{
    return pool_Release(&pool_from_IClosable(Iface)->IDirect3D11CaptureFramePool_iface);
}

static HRESULT WINAPI
pool_closable_GetIids(IClosable *Iface, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
pool_closable_GetRuntimeClassName(IClosable *Iface, HSTRING *Name)
{
    return pool_GetRuntimeClassName(&pool_from_IClosable(Iface)->IDirect3D11CaptureFramePool_iface, Name);
}

static HRESULT WINAPI
pool_closable_GetTrustLevel(IClosable *Iface, TrustLevel *Level)
{
    return pool_GetTrustLevel(&pool_from_IClosable(Iface)->IDirect3D11CaptureFramePool_iface, Level);
}

static HRESULT WINAPI
pool_closable_Close(IClosable *Iface)
{
    struct frame_pool *Pool = pool_from_IClosable(Iface);

    EnterCriticalSection(&Pool->Lock);
    Pool->Closed = TRUE;
    Pool->ReadyCount = 0;
    LeaveCriticalSection(&Pool->Lock);
    event_list_clear(&Pool->FrameArrived);
    return S_OK;
}

static const IClosableVtbl pool_closable_vtbl =
{
    pool_closable_QueryInterface,
    pool_closable_AddRef,
    pool_closable_Release,
    pool_closable_GetIids,
    pool_closable_GetRuntimeClassName,
    pool_closable_GetTrustLevel,
    pool_closable_Close,
};

HRESULT
frame_pool_create(IDirect3DDevice *Device, DirectXPixelFormat Format, INT32 Count, SizeInt32 Size,
                  BOOL FreeThreaded, IDirect3D11CaptureFramePool **Result)
{
    struct frame_pool *Pool;
    HRESULT Hr;

    if (!Result)
        return E_POINTER;
    *Result = NULL;
    if (!(Pool = calloc(1, sizeof(*Pool))))
        return E_OUTOFMEMORY;
    Pool->IDirect3D11CaptureFramePool_iface.lpVtbl = &pool_vtbl;
    Pool->IClosable_iface.lpVtbl = &pool_closable_vtbl;
    /* TODO: raise FrameArrived on the DispatcherQueue of the creating thread for Create */
    Pool->FreeThreaded = FreeThreaded;
    InitializeCriticalSection(&Pool->Lock);
    InitializeSRWLock(&Pool->FrameArrived.Lock);
    if (FAILED(Hr = pool_setup(Pool, Device, Format, Count, Size)))
    {
        DeleteCriticalSection(&Pool->Lock);
        free(Pool);
        return Hr;
    }
    if (FAILED(Hr = weak_reference_source_init(&Pool->WeakSource,
                                               (IUnknown *)&Pool->IDirect3D11CaptureFramePool_iface)))
    {
        pool_release_buffers(Pool->Buffers, Pool->BufferCount);
        free(Pool->Ready);
        free(Pool->ReadyContent);
        free(Pool->ReadyTime);
        pool_release_device(Pool);
        DeleteCriticalSection(&Pool->Lock);
        free(Pool);
        return Hr;
    }
    *Result = &Pool->IDirect3D11CaptureFramePool_iface;
    return S_OK;
}

static USHORT
half_from_float(float Value)
{
    union { float f; UINT u; } Bits = { Value };
    UINT Sign = (Bits.u >> 16) & 0x8000;
    INT Exponent = (INT)((Bits.u >> 23) & 0xff) - 127 + 15;
    UINT Mantissa = Bits.u & 0x7fffff;

    if (Exponent <= 0)
        return (USHORT)Sign;
    if (Exponent >= 31)
        return (USHORT)(Sign | 0x7c00);
    return (USHORT)(Sign | (Exponent << 10) | (Mantissa >> 13));
}

static float
srgb_to_linear(BYTE Value)
{
    float Channel = Value / 255.0f;

    if (Channel <= 0.04045f)
        return Channel / 12.92f;
    return powf((Channel + 0.055f) / 1.055f, 2.4f);
}

struct capture_surface
{
    HDC Screen;
    HDC Memory;
    HBITMAP Bitmap;
    HGDIOBJ Previous;
    BYTE *Bits;
    LONG Width;
    LONG Height;
    USHORT *Wide;
    float Linear[256];
};

static BOOL
capture_surface_reserve(struct capture_surface *Surface, LONG Width, LONG Height)
{
    BITMAPINFO Info = { { sizeof(BITMAPINFOHEADER) } };
    void *Bits;
    HBITMAP Bitmap;

    if (Surface->Bitmap && Surface->Width >= Width && Surface->Height >= Height)
        return TRUE;
    Width = max(Width, Surface->Width);
    Height = max(Height, Surface->Height);
    Info.bmiHeader.biWidth = Width;
    Info.bmiHeader.biHeight = -Height;
    Info.bmiHeader.biPlanes = 1;
    Info.bmiHeader.biBitCount = 32;
    Info.bmiHeader.biCompression = BI_RGB;
    if (!(Bitmap = CreateDIBSection(Surface->Screen, &Info, DIB_RGB_COLORS, &Bits, NULL, 0)))
        return FALSE;
    if (Surface->Bitmap)
    {
        SelectObject(Surface->Memory, Surface->Previous);
        DeleteObject(Surface->Bitmap);
    }
    Surface->Previous = SelectObject(Surface->Memory, Bitmap);
    Surface->Bitmap = Bitmap;
    Surface->Bits = Bits;
    Surface->Width = Width;
    Surface->Height = Height;
    free(Surface->Wide);
    Surface->Wide = NULL;
    return TRUE;
}

static void
capture_surface_free(struct capture_surface *Surface)
{
    if (Surface->Bitmap)
    {
        SelectObject(Surface->Memory, Surface->Previous);
        DeleteObject(Surface->Bitmap);
    }
    if (Surface->Memory)
        DeleteDC(Surface->Memory);
    if (Surface->Screen)
        ReleaseDC(NULL, Surface->Screen);
    free(Surface->Wide);
}

static BOOL
capture_surface_grab(struct capture_surface *Surface, const RECT *Rect, BOOL Cursor)
{
    LONG Width = Rect->right - Rect->left, Height = Rect->bottom - Rect->top;
    CURSORINFO CursorInfo = { sizeof(CursorInfo) };
    ICONINFO Icon;
    LONG X, Y;
    BYTE *Row;

    if (Width < 1 || Height < 1)
        return FALSE;
    if (!capture_surface_reserve(Surface, Width, Height))
        return FALSE;
    /* FIXME: frames are read back from the composed desktop, so covered parts of a window show what covers them */
    if (!BitBlt(Surface->Memory, 0, 0, Width, Height, Surface->Screen, Rect->left, Rect->top, SRCCOPY | CAPTUREBLT))
        return FALSE;
    if (Cursor && GetCursorInfo(&CursorInfo) && (CursorInfo.flags & CURSOR_SHOWING) &&
        GetIconInfo(CursorInfo.hCursor, &Icon))
    {
        DrawIconEx(Surface->Memory, CursorInfo.ptScreenPos.x - Rect->left - (LONG)Icon.xHotspot,
                   CursorInfo.ptScreenPos.y - Rect->top - (LONG)Icon.yHotspot, CursorInfo.hCursor, 0, 0, 0, NULL,
                   DI_NORMAL);
        if (Icon.hbmMask)
            DeleteObject(Icon.hbmMask);
        if (Icon.hbmColor)
            DeleteObject(Icon.hbmColor);
    }
    GdiFlush();
    for (Y = 0; Y < Height; Y++)
    {
        Row = Surface->Bits + (SIZE_T)Y * Surface->Width * 4;
        for (X = 0; X < Width; X++)
            Row[X * 4 + 3] = 0xff;
    }
    return TRUE;
}

static void
capture_surface_upload(struct capture_surface *Surface, struct frame_pool *Pool, ID3D11Texture2D *Texture,
                       LONG Width, LONG Height)
{
    D3D11_BOX Box = { 0, 0, 0, (UINT)Width, (UINT)Height, 1 };
    const BYTE *Source;
    USHORT *Target;
    LONG X, Y;
    UINT Index;

    if (Pool->Format == DirectXPixelFormat_B8G8R8A8UIntNormalized)
    {
        ID3D11DeviceContext_UpdateSubresource(Pool->Context, (ID3D11Resource *)Texture, 0, &Box, Surface->Bits,
                                              Surface->Width * 4, 0);
        return;
    }
    if (!Surface->Wide)
    {
        if (!(Surface->Wide = malloc((SIZE_T)Surface->Width * Surface->Height * 8)))
            return;
        for (Index = 0; Index < 256; Index++)
            Surface->Linear[Index] = srgb_to_linear((BYTE)Index);
    }
    for (Y = 0; Y < Height; Y++)
    {
        Source = Surface->Bits + (SIZE_T)Y * Surface->Width * 4;
        Target = Surface->Wide + (SIZE_T)Y * Surface->Width * 4;
        for (X = 0; X < Width; X++)
        {
            Target[X * 4 + 0] = half_from_float(Surface->Linear[Source[X * 4 + 2]]);
            Target[X * 4 + 1] = half_from_float(Surface->Linear[Source[X * 4 + 1]]);
            Target[X * 4 + 2] = half_from_float(Surface->Linear[Source[X * 4 + 0]]);
            Target[X * 4 + 3] = half_from_float(1.0f);
        }
    }
    ID3D11DeviceContext_UpdateSubresource(Pool->Context, (ID3D11Resource *)Texture, 0, &Box, Surface->Wide,
                                          Surface->Width * 8, 0);
}

static BOOL
pool_publish(struct frame_pool *Pool, struct capture_surface *Surface, const RECT *Rect)
{
    LARGE_INTEGER Counter, Frequency;
    SizeInt32 Content;
    UINT Index, Slot;
    LONG Width, Height;

    EnterCriticalSection(&Pool->Lock);
    if (Pool->Closed)
    {
        LeaveCriticalSection(&Pool->Lock);
        return FALSE;
    }
    for (Index = 0; Index < Pool->BufferCount; Index++)
    {
        if (!Pool->Buffers[Index].Busy)
            break;
    }
    if (Index == Pool->BufferCount)
    {
        LeaveCriticalSection(&Pool->Lock);
        return FALSE;
    }
    Content.Width = Rect->right - Rect->left;
    Content.Height = Rect->bottom - Rect->top;
    Width = min(Content.Width, Pool->Size.Width);
    Height = min(Content.Height, Pool->Size.Height);
    capture_surface_upload(Surface, Pool, Pool->Buffers[Index].Producer, Width, Height);
    ID3D11DeviceContext_End(Pool->Context, (ID3D11Asynchronous *)Pool->Query);
    ID3D11DeviceContext_Flush(Pool->Context);
    while (ID3D11DeviceContext_GetData(Pool->Context, (ID3D11Asynchronous *)Pool->Query, NULL, 0, 0) == S_FALSE)
        SwitchToThread();
    QueryPerformanceCounter(&Counter);
    QueryPerformanceFrequency(&Frequency);
    Pool->Buffers[Index].Busy = TRUE;
    Slot = (Pool->ReadyHead + Pool->ReadyCount) % Pool->BufferCount;
    assert(Pool->ReadyCount < Pool->BufferCount);
    Pool->Ready[Slot] = Index;
    Pool->ReadyContent[Slot] = Content;
    Pool->ReadyTime[Slot] = (INT64)((double)Counter.QuadPart * 10000000.0 / (double)Frequency.QuadPart);
    Pool->ReadyCount++;
    LeaveCriticalSection(&Pool->Lock);
    return TRUE;
}

static void
pool_raise_frame_arrived(struct frame_pool *Pool)
{
    IUnknown **Handlers;
    UINT Count, Index;

    Count = event_list_snapshot(&Pool->FrameArrived, &Handlers);
    for (Index = 0; Index < Count; Index++)
    {
        ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable_Invoke(
            (ITypedEventHandler_Direct3D11CaptureFramePool_IInspectable *)Handlers[Index],
            &Pool->IDirect3D11CaptureFramePool_iface, NULL);
    }
    event_list_release_snapshot(Handlers, Count);
}

static void
engine_release(struct capture_engine *Engine)
{
    LONG Refcount = InterlockedDecrement(&Engine->Refcount);

    assert(Refcount >= 0);
    if (Refcount)
        return;
    if (Engine->Thread)
        CloseHandle(Engine->Thread);
    CloseHandle(Engine->Stop);
    IDirect3D11CaptureFramePool_Release(&Engine->Pool->IDirect3D11CaptureFramePool_iface);
    IGraphicsCaptureItem_Release(&Engine->Item->IGraphicsCaptureItem_iface);
    free(Engine);
}

static DWORD
engine_period(void)
{
    DEVMODEW Mode = { 0 };

    Mode.dmSize = sizeof(Mode);
    if (EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Mode) && Mode.dmDisplayFrequency > 1)
        return max(1000 / Mode.dmDisplayFrequency, 1);
    return 16;
}

static DWORD WINAPI
engine_thread(void *Context)
{
    struct capture_engine *Engine = Context;
    struct capture_surface Surface = { 0 };
    DWORD Period = engine_period();
    BOOL Gone;
    RECT Rect;

    Surface.Screen = GetDC(NULL);
    Surface.Memory = Surface.Screen ? CreateCompatibleDC(Surface.Screen) : NULL;
    while (Surface.Memory && WaitForSingleObject(Engine->Stop, Period) == WAIT_TIMEOUT)
    {
        if (!capture_item_get_rect(Engine->Item, &Rect, &Gone))
        {
            if (Gone)
            {
                capture_item_raise_closed(Engine->Item);
                break;
            }
            continue;
        }
        if (Engine->Item->Window && IsIconic(Engine->Item->Window))
            continue;
        if (!capture_surface_grab(&Surface, &Rect, ReadAcquire(&Engine->Cursor)))
            continue;
        if (pool_publish(Engine->Pool, &Surface, &Rect))
            pool_raise_frame_arrived(Engine->Pool);
    }
    capture_surface_free(&Surface);
    engine_release(Engine);
    return 0;
}

static void
engine_stop(struct capture_engine *Engine)
{
    SetEvent(Engine->Stop);
}

static inline struct capture_session *
session_from_IGraphicsCaptureSession(IGraphicsCaptureSession *Iface)
{
    return CONTAINING_RECORD(Iface, struct capture_session, IGraphicsCaptureSession_iface);
}

static void
session_close(struct capture_session *Session)
{
    struct capture_engine *Engine;

    AcquireSRWLockExclusive(&Session->Lock);
    Engine = Session->Engine;
    Session->Engine = NULL;
    Session->Closed = TRUE;
    ReleaseSRWLockExclusive(&Session->Lock);
    if (!Engine)
        return;
    engine_stop(Engine);
    engine_release(Engine);
}

static HRESULT WINAPI
session_QueryInterface(IGraphicsCaptureSession *Iface, REFIID Iid, void **Out)
{
    struct capture_session *Session = session_from_IGraphicsCaptureSession(Iface);

    if (!Out)
        return E_POINTER;
    *Out = NULL;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IInspectable) ||
        IsEqualGUID(Iid, &IID_IAgileObject) || IsEqualGUID(Iid, &IID_IGraphicsCaptureSession))
        *Out = &Session->IGraphicsCaptureSession_iface;
    else if (IsEqualGUID(Iid, &IID_IGraphicsCaptureSession2))
        *Out = &Session->IGraphicsCaptureSession2_iface;
    else if (IsEqualGUID(Iid, &IID_IGraphicsCaptureSession3))
        *Out = &Session->IGraphicsCaptureSession3_iface;
    else if (IsEqualGUID(Iid, &IID_IClosable))
        *Out = &Session->IClosable_iface;
    else
        return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*Out);
    return S_OK;
}

static ULONG WINAPI
session_AddRef(IGraphicsCaptureSession *Iface)
{
    struct capture_session *Session = session_from_IGraphicsCaptureSession(Iface);
    ULONG Refcount = InterlockedIncrement(&Session->Refcount);

    assert(Refcount > 1);
    return Refcount;
}

static ULONG WINAPI
session_Release(IGraphicsCaptureSession *Iface)
{
    struct capture_session *Session = session_from_IGraphicsCaptureSession(Iface);
    ULONG Refcount = InterlockedDecrement(&Session->Refcount);

    assert(Refcount != ~0u);
    if (!Refcount)
    {
        session_close(Session);
        free(Session);
    }
    return Refcount;
}

static HRESULT WINAPI
session_GetIids(IGraphicsCaptureSession *Iface, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
session_GetRuntimeClassName(IGraphicsCaptureSession *Iface, HSTRING *Name)
{
    return inspectable_class_name(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession, Name);
}

static HRESULT WINAPI
session_GetTrustLevel(IGraphicsCaptureSession *Iface, TrustLevel *Level)
{
    if (!Level)
        return E_POINTER;
    *Level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI
session_StartCapture(IGraphicsCaptureSession *Iface)
{
    struct capture_session *Session = session_from_IGraphicsCaptureSession(Iface);
    struct capture_engine *Engine;
    HRESULT Hr = S_OK;

    AcquireSRWLockExclusive(&Session->Lock);
    Engine = Session->Engine;
    if (Session->Closed || !Engine)
    {
        Hr = RO_E_CLOSED;
    }
    else if (!Session->Started)
    {
        InterlockedIncrement(&Engine->Refcount);
        Engine->Thread = CreateThread(NULL, 0, engine_thread, Engine, 0, NULL);
        if (Engine->Thread)
        {
            Session->Started = TRUE;
        }
        else
        {
            Hr = HRESULT_FROM_WIN32(GetLastError());
            InterlockedDecrement(&Engine->Refcount);
        }
    }
    /* TODO: the result of a second StartCapture on Windows 11 */
    ReleaseSRWLockExclusive(&Session->Lock);
    return Hr;
}

static const IGraphicsCaptureSessionVtbl session_vtbl =
{
    session_QueryInterface,
    session_AddRef,
    session_Release,
    session_GetIids,
    session_GetRuntimeClassName,
    session_GetTrustLevel,
    session_StartCapture,
};

#define SESSION_FORWARD(Prefix, Type, Member) \
    static inline struct capture_session *Prefix##_session(Type *Iface) \
    { return CONTAINING_RECORD(Iface, struct capture_session, Member); } \
    static HRESULT WINAPI Prefix##_QueryInterface(Type *Iface, REFIID Iid, void **Out) \
    { return session_QueryInterface(&Prefix##_session(Iface)->IGraphicsCaptureSession_iface, Iid, Out); } \
    static ULONG WINAPI Prefix##_AddRef(Type *Iface) \
    { return session_AddRef(&Prefix##_session(Iface)->IGraphicsCaptureSession_iface); } \
    static ULONG WINAPI Prefix##_Release(Type *Iface) \
    { return session_Release(&Prefix##_session(Iface)->IGraphicsCaptureSession_iface); } \
    static HRESULT WINAPI Prefix##_GetIids(Type *Iface, ULONG *Count, IID **Iids) { return E_NOTIMPL; } \
    static HRESULT WINAPI Prefix##_GetRuntimeClassName(Type *Iface, HSTRING *Name) \
    { return session_GetRuntimeClassName(&Prefix##_session(Iface)->IGraphicsCaptureSession_iface, Name); } \
    static HRESULT WINAPI Prefix##_GetTrustLevel(Type *Iface, TrustLevel *Level) \
    { return session_GetTrustLevel(&Prefix##_session(Iface)->IGraphicsCaptureSession_iface, Level); }

SESSION_FORWARD(session2, IGraphicsCaptureSession2, IGraphicsCaptureSession2_iface)

static HRESULT WINAPI
session2_get_IsCursorCaptureEnabled(IGraphicsCaptureSession2 *Iface, boolean *Value)
{
    struct capture_session *Session = session2_session(Iface);

    if (!Value)
        return E_POINTER;
    AcquireSRWLockShared(&Session->Lock);
    *Value = Session->Engine ? ReadAcquire(&Session->Engine->Cursor) != 0 : TRUE;
    ReleaseSRWLockShared(&Session->Lock);
    return S_OK;
}

static HRESULT WINAPI
session2_put_IsCursorCaptureEnabled(IGraphicsCaptureSession2 *Iface, boolean Value)
{
    struct capture_session *Session = session2_session(Iface);

    AcquireSRWLockShared(&Session->Lock);
    if (Session->Engine)
        InterlockedExchange(&Session->Engine->Cursor, Value != 0);
    ReleaseSRWLockShared(&Session->Lock);
    return S_OK;
}

static const IGraphicsCaptureSession2Vtbl session2_vtbl =
{
    session2_QueryInterface,
    session2_AddRef,
    session2_Release,
    session2_GetIids,
    session2_GetRuntimeClassName,
    session2_GetTrustLevel,
    session2_get_IsCursorCaptureEnabled,
    session2_put_IsCursorCaptureEnabled,
};

SESSION_FORWARD(session3, IGraphicsCaptureSession3, IGraphicsCaptureSession3_iface)

static HRESULT WINAPI
session3_get_IsBorderRequired(IGraphicsCaptureSession3 *Iface, boolean *Value)
{
    struct capture_session *Session = session3_session(Iface);

    if (!Value)
        return E_POINTER;
    AcquireSRWLockShared(&Session->Lock);
    *Value = Session->Border;
    ReleaseSRWLockShared(&Session->Lock);
    return S_OK;
}

static HRESULT WINAPI
session3_put_IsBorderRequired(IGraphicsCaptureSession3 *Iface, boolean Value)
{
    struct capture_session *Session = session3_session(Iface);

    AcquireSRWLockExclusive(&Session->Lock);
    /* TODO: draw the capture border around the captured item */
    Session->Border = Value != 0;
    ReleaseSRWLockExclusive(&Session->Lock);
    return S_OK;
}

static const IGraphicsCaptureSession3Vtbl session3_vtbl =
{
    session3_QueryInterface,
    session3_AddRef,
    session3_Release,
    session3_GetIids,
    session3_GetRuntimeClassName,
    session3_GetTrustLevel,
    session3_get_IsBorderRequired,
    session3_put_IsBorderRequired,
};

SESSION_FORWARD(session_closable, IClosable, IClosable_iface)

static HRESULT WINAPI
session_closable_Close(IClosable *Iface)
{
    session_close(session_closable_session(Iface));
    return S_OK;
}

static const IClosableVtbl session_closable_vtbl =
{
    session_closable_QueryInterface,
    session_closable_AddRef,
    session_closable_Release,
    session_closable_GetIids,
    session_closable_GetRuntimeClassName,
    session_closable_GetTrustLevel,
    session_closable_Close,
};

static HRESULT
session_create(struct frame_pool *Pool, struct capture_item *Item, IGraphicsCaptureSession **Result)
{
    struct capture_session *Session;
    struct capture_engine *Engine;

    if (!(Session = calloc(1, sizeof(*Session))))
        return E_OUTOFMEMORY;
    if (!(Engine = calloc(1, sizeof(*Engine))) || !(Engine->Stop = CreateEventW(NULL, TRUE, FALSE, NULL)))
    {
        free(Engine);
        free(Session);
        return E_OUTOFMEMORY;
    }
    Engine->Refcount = 1;
    Engine->Pool = Pool;
    Engine->Item = Item;
    Engine->Cursor = TRUE;
    IDirect3D11CaptureFramePool_AddRef(&Pool->IDirect3D11CaptureFramePool_iface);
    IGraphicsCaptureItem_AddRef(&Item->IGraphicsCaptureItem_iface);

    Session->IGraphicsCaptureSession_iface.lpVtbl = &session_vtbl;
    Session->IGraphicsCaptureSession2_iface.lpVtbl = &session2_vtbl;
    Session->IGraphicsCaptureSession3_iface.lpVtbl = &session3_vtbl;
    Session->IClosable_iface.lpVtbl = &session_closable_vtbl;
    Session->Refcount = 1;
    Session->Border = TRUE;
    Session->Engine = Engine;
    InitializeSRWLock(&Session->Lock);
    *Result = &Session->IGraphicsCaptureSession_iface;
    return S_OK;
}
