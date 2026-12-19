/*
 * PROJECT:     LiberNT Graphics Capture
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Activation factories of the Windows.Graphics.Capture runtime classes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include "private.h"

WINE_DEFAULT_DEBUG_CHANNEL(graphicscapture);

HRESULT
event_list_add(struct event_list *List, IUnknown *Handler, EventRegistrationToken *Token)
{
    struct event_entry *Entries;
    UINT Capacity;

    if (!Handler || !Token)
        return E_INVALIDARG;

    AcquireSRWLockExclusive(&List->Lock);
    if (List->Count == List->Capacity)
    {
        Capacity = List->Capacity ? List->Capacity * 2 : 4;
        Entries = realloc(List->Entries, Capacity * sizeof(*Entries));
        if (!Entries)
        {
            ReleaseSRWLockExclusive(&List->Lock);
            return E_OUTOFMEMORY;
        }
        List->Entries = Entries;
        List->Capacity = Capacity;
    }
    IUnknown_AddRef(Handler);
    List->Entries[List->Count].Handler = Handler;
    List->Entries[List->Count].Token = ++List->NextToken;
    Token->value = List->Entries[List->Count].Token;
    List->Count++;
    ReleaseSRWLockExclusive(&List->Lock);
    return S_OK;
}

HRESULT
event_list_remove(struct event_list *List, EventRegistrationToken Token)
{
    IUnknown *Handler = NULL;
    UINT Index;

    AcquireSRWLockExclusive(&List->Lock);
    for (Index = 0; Index < List->Count; Index++)
    {
        if (List->Entries[Index].Token != Token.value)
            continue;
        Handler = List->Entries[Index].Handler;
        List->Entries[Index] = List->Entries[--List->Count];
        break;
    }
    ReleaseSRWLockExclusive(&List->Lock);
    if (Handler)
        IUnknown_Release(Handler);
    return S_OK;
}

UINT
event_list_snapshot(struct event_list *List, IUnknown ***Handlers)
{
    UINT Count, Index;

    *Handlers = NULL;
    AcquireSRWLockShared(&List->Lock);
    Count = List->Count;
    if (Count && (*Handlers = malloc(Count * sizeof(**Handlers))))
    {
        for (Index = 0; Index < Count; Index++)
        {
            (*Handlers)[Index] = List->Entries[Index].Handler;
            IUnknown_AddRef((*Handlers)[Index]);
        }
    }
    else
    {
        Count = 0;
    }
    ReleaseSRWLockShared(&List->Lock);
    return Count;
}

void
event_list_release_snapshot(IUnknown **Handlers, UINT Count)
{
    UINT Index;

    for (Index = 0; Index < Count; Index++)
        IUnknown_Release(Handlers[Index]);
    free(Handlers);
}

void
event_list_clear(struct event_list *List)
{
    struct event_entry *Entries;
    UINT Count, Index;

    AcquireSRWLockExclusive(&List->Lock);
    Entries = List->Entries;
    Count = List->Count;
    List->Entries = NULL;
    List->Count = List->Capacity = 0;
    ReleaseSRWLockExclusive(&List->Lock);
    for (Index = 0; Index < Count; Index++)
        IUnknown_Release(Entries[Index].Handler);
    free(Entries);
}

HRESULT
inspectable_class_name(const WCHAR *Name, HSTRING *Value)
{
    if (!Value)
        return E_POINTER;
    return WindowsCreateString(Name, (UINT32)wcslen(Name), Value);
}

struct factory
{
    IActivationFactory IActivationFactory_iface;
    IInspectable *Statics[3];
    const IID *StaticsIid[3];
    const WCHAR *ClassName;
};

static inline struct factory *
factory_from_IActivationFactory(IActivationFactory *Iface)
{
    return CONTAINING_RECORD(Iface, struct factory, IActivationFactory_iface);
}

static HRESULT WINAPI
factory_QueryInterface(IActivationFactory *Iface, REFIID Iid, void **Out)
{
    struct factory *Factory = factory_from_IActivationFactory(Iface);
    UINT Index;

    if (!Out)
        return E_POINTER;
    *Out = NULL;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IInspectable) ||
        IsEqualGUID(Iid, &IID_IAgileObject) || IsEqualGUID(Iid, &IID_IActivationFactory))
    {
        *Out = &Factory->IActivationFactory_iface;
        return S_OK;
    }
    for (Index = 0; Index < ARRAYSIZE(Factory->Statics); Index++)
    {
        if (Factory->StaticsIid[Index] && IsEqualGUID(Iid, Factory->StaticsIid[Index]))
        {
            *Out = Factory->Statics[Index];
            return S_OK;
        }
    }
    return E_NOINTERFACE;
}

static ULONG WINAPI
factory_AddRef(IActivationFactory *Iface)
{
    return 2;
}

static ULONG WINAPI
factory_Release(IActivationFactory *Iface)
{
    return 1;
}

static HRESULT WINAPI
factory_GetIids(IActivationFactory *Iface, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
factory_GetRuntimeClassName(IActivationFactory *Iface, HSTRING *Name)
{
    return inspectable_class_name(factory_from_IActivationFactory(Iface)->ClassName, Name);
}

static HRESULT WINAPI
factory_GetTrustLevel(IActivationFactory *Iface, TrustLevel *Level)
{
    if (!Level)
        return E_POINTER;
    *Level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI
factory_ActivateInstance(IActivationFactory *Iface, IInspectable **Instance)
{
    if (Instance)
        *Instance = NULL;
    return E_NOTIMPL;
}

static const IActivationFactoryVtbl factory_vtbl =
{
    factory_QueryInterface,
    factory_AddRef,
    factory_Release,
    factory_GetIids,
    factory_GetRuntimeClassName,
    factory_GetTrustLevel,
    factory_ActivateInstance,
};

#define STATICS_IUNKNOWN(Prefix, Type, Index) \
    static HRESULT WINAPI Prefix##_QueryInterface(Type *Iface, REFIID Iid, void **Out) \
    { return IActivationFactory_QueryInterface(Prefix##_factory(), Iid, Out); } \
    static ULONG WINAPI Prefix##_AddRef(Type *Iface) { return 2; } \
    static ULONG WINAPI Prefix##_Release(Type *Iface) { return 1; } \
    static HRESULT WINAPI Prefix##_GetIids(Type *Iface, ULONG *Count, IID **Iids) { return E_NOTIMPL; } \
    static HRESULT WINAPI Prefix##_GetRuntimeClassName(Type *Iface, HSTRING *Name) \
    { return IActivationFactory_GetRuntimeClassName(Prefix##_factory(), Name); } \
    static HRESULT WINAPI Prefix##_GetTrustLevel(Type *Iface, TrustLevel *Level) \
    { return IActivationFactory_GetTrustLevel(Prefix##_factory(), Level); }

static struct factory item_factory_object;
static struct factory pool_factory_object;
static struct factory session_factory_object;
static struct factory access_factory_object;

static IActivationFactory *item_statics_factory(void) { return &item_factory_object.IActivationFactory_iface; }
static IActivationFactory *item_statics2_factory(void) { return &item_factory_object.IActivationFactory_iface; }
static IActivationFactory *pool_statics_factory(void) { return &pool_factory_object.IActivationFactory_iface; }
static IActivationFactory *pool_statics2_factory(void) { return &pool_factory_object.IActivationFactory_iface; }
static IActivationFactory *session_statics_factory(void) { return &session_factory_object.IActivationFactory_iface; }
static IActivationFactory *access_statics_factory(void) { return &access_factory_object.IActivationFactory_iface; }

static HRESULT WINAPI
item_interop_QueryInterface(IGraphicsCaptureItemInterop *Iface, REFIID Iid, void **Out)
{
    return IActivationFactory_QueryInterface(&item_factory_object.IActivationFactory_iface, Iid, Out);
}

static ULONG WINAPI
item_interop_AddRef(IGraphicsCaptureItemInterop *Iface)
{
    return 2;
}

static ULONG WINAPI
item_interop_Release(IGraphicsCaptureItemInterop *Iface)
{
    return 1;
}

static HRESULT
item_interop_return(struct capture_item *Item, REFIID Iid, void **Result)
{
    HRESULT Hr;

    Hr = IGraphicsCaptureItem_QueryInterface(&Item->IGraphicsCaptureItem_iface, Iid, Result);
    IGraphicsCaptureItem_Release(&Item->IGraphicsCaptureItem_iface);
    return Hr;
}

static HRESULT WINAPI
item_interop_CreateForWindow(IGraphicsCaptureItemInterop *Iface, HWND Window, REFIID Iid, void **Result)
{
    struct capture_item *Item;
    HRESULT Hr;

    TRACE("window %p, iid %s.\n", Window, debugstr_guid(Iid));
    if (!Result)
        return E_POINTER;
    *Result = NULL;
    if (!Window || !IsWindow(Window))
        return E_INVALIDARG;
    if (FAILED(Hr = capture_item_create(Window, NULL, &Item)))
        return Hr;
    return item_interop_return(Item, Iid, Result);
}

static HRESULT WINAPI
item_interop_CreateForMonitor(IGraphicsCaptureItemInterop *Iface, HMONITOR Monitor, REFIID Iid, void **Result)
{
    MONITORINFO Info = { sizeof(Info) };
    struct capture_item *Item;
    HRESULT Hr;

    TRACE("monitor %p, iid %s.\n", Monitor, debugstr_guid(Iid));
    if (!Result)
        return E_POINTER;
    *Result = NULL;
    if (!Monitor || !GetMonitorInfoW(Monitor, &Info))
        return E_INVALIDARG;
    if (FAILED(Hr = capture_item_create(NULL, Monitor, &Item)))
        return Hr;
    return item_interop_return(Item, Iid, Result);
}

static const IGraphicsCaptureItemInteropVtbl item_interop_vtbl =
{
    item_interop_QueryInterface,
    item_interop_AddRef,
    item_interop_Release,
    item_interop_CreateForWindow,
    item_interop_CreateForMonitor,
};

static IGraphicsCaptureItemInterop item_interop = { &item_interop_vtbl };

STATICS_IUNKNOWN(item_statics, IGraphicsCaptureItemStatics, 0)

static HRESULT WINAPI
item_statics_CreateFromVisual(IGraphicsCaptureItemStatics *Iface, IVisual *Visual, IGraphicsCaptureItem **Result)
{
    if (Result)
        *Result = NULL;
    /* TODO: capture items made from a composition visual */
    return E_NOTIMPL;
}

static const IGraphicsCaptureItemStaticsVtbl item_statics_vtbl =
{
    item_statics_QueryInterface,
    item_statics_AddRef,
    item_statics_Release,
    item_statics_GetIids,
    item_statics_GetRuntimeClassName,
    item_statics_GetTrustLevel,
    item_statics_CreateFromVisual,
};

static IGraphicsCaptureItemStatics item_statics = { &item_statics_vtbl };

STATICS_IUNKNOWN(item_statics2, IGraphicsCaptureItemStatics2, 0)

static HRESULT WINAPI
item_statics2_TryCreateFromWindowId(IGraphicsCaptureItemStatics2 *Iface, WindowId Id, IGraphicsCaptureItem **Result)
{
    HWND Window = (HWND)(ULONG_PTR)Id.Value;
    struct capture_item *Item;
    HRESULT Hr;

    if (!Result)
        return E_POINTER;
    *Result = NULL;
    if (!Window || !IsWindow(Window))
        return S_OK;
    if (FAILED(Hr = capture_item_create(Window, NULL, &Item)))
        return Hr;
    *Result = &Item->IGraphicsCaptureItem_iface;
    return S_OK;
}

static HRESULT WINAPI
item_statics2_TryCreateFromDisplayId(IGraphicsCaptureItemStatics2 *Iface, DisplayId Id, IGraphicsCaptureItem **Result)
{
    if (!Result)
        return E_POINTER;
    *Result = NULL;
    /* TODO: map a DisplayId to its monitor */
    return S_OK;
}

static const IGraphicsCaptureItemStatics2Vtbl item_statics2_vtbl =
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

static IGraphicsCaptureItemStatics2 item_statics2 = { &item_statics2_vtbl };

STATICS_IUNKNOWN(pool_statics, IDirect3D11CaptureFramePoolStatics, 0)

static HRESULT WINAPI
pool_statics_Create(IDirect3D11CaptureFramePoolStatics *Iface, IDirect3DDevice *Device, DirectXPixelFormat Format,
                    INT32 Buffers, SizeInt32 Size, IDirect3D11CaptureFramePool **Result)
{
    TRACE("device %p, format %u, buffers %d, size %dx%d.\n", Device, Format, Buffers, Size.Width, Size.Height);
    return frame_pool_create(Device, Format, Buffers, Size, FALSE, Result);
}

static const IDirect3D11CaptureFramePoolStaticsVtbl pool_statics_vtbl =
{
    pool_statics_QueryInterface,
    pool_statics_AddRef,
    pool_statics_Release,
    pool_statics_GetIids,
    pool_statics_GetRuntimeClassName,
    pool_statics_GetTrustLevel,
    pool_statics_Create,
};

static IDirect3D11CaptureFramePoolStatics pool_statics = { &pool_statics_vtbl };

STATICS_IUNKNOWN(pool_statics2, IDirect3D11CaptureFramePoolStatics2, 0)

static HRESULT WINAPI
pool_statics2_CreateFreeThreaded(IDirect3D11CaptureFramePoolStatics2 *Iface, IDirect3DDevice *Device,
                                 DirectXPixelFormat Format, INT32 Buffers, SizeInt32 Size,
                                 IDirect3D11CaptureFramePool **Result)
{
    TRACE("device %p, format %u, buffers %d, size %dx%d.\n", Device, Format, Buffers, Size.Width, Size.Height);
    return frame_pool_create(Device, Format, Buffers, Size, TRUE, Result);
}

static const IDirect3D11CaptureFramePoolStatics2Vtbl pool_statics2_vtbl =
{
    pool_statics2_QueryInterface,
    pool_statics2_AddRef,
    pool_statics2_Release,
    pool_statics2_GetIids,
    pool_statics2_GetRuntimeClassName,
    pool_statics2_GetTrustLevel,
    pool_statics2_CreateFreeThreaded,
};

static IDirect3D11CaptureFramePoolStatics2 pool_statics2 = { &pool_statics2_vtbl };

STATICS_IUNKNOWN(session_statics, IGraphicsCaptureSessionStatics, 0)

static HRESULT WINAPI
session_statics_IsSupported(IGraphicsCaptureSessionStatics *Iface, boolean *Result)
{
    if (!Result)
        return E_POINTER;
    *Result = TRUE;
    return S_OK;
}

static const IGraphicsCaptureSessionStaticsVtbl session_statics_vtbl =
{
    session_statics_QueryInterface,
    session_statics_AddRef,
    session_statics_Release,
    session_statics_GetIids,
    session_statics_GetRuntimeClassName,
    session_statics_GetTrustLevel,
    session_statics_IsSupported,
};

static IGraphicsCaptureSessionStatics session_statics = { &session_statics_vtbl };

struct access_operation
{
    IAsyncOperation_AppCapabilityAccessStatus IAsyncOperation_iface;
    IAsyncInfo IAsyncInfo_iface;
    LONG Refcount;
    SRWLOCK Lock;
    IAsyncOperationCompletedHandler_AppCapabilityAccessStatus *Handler;
    BOOL HandlerSet;
    BOOL Closed;
    AppCapabilityAccessStatus Result;
};

static inline struct access_operation *
access_operation_from_IAsyncOperation(IAsyncOperation_AppCapabilityAccessStatus *Iface)
{
    return CONTAINING_RECORD(Iface, struct access_operation, IAsyncOperation_iface);
}

static inline struct access_operation *
access_operation_from_IAsyncInfo(IAsyncInfo *Iface)
{
    return CONTAINING_RECORD(Iface, struct access_operation, IAsyncInfo_iface);
}

static HRESULT WINAPI
access_operation_QueryInterface(IAsyncOperation_AppCapabilityAccessStatus *Iface, REFIID Iid, void **Out)
{
    struct access_operation *Operation = access_operation_from_IAsyncOperation(Iface);

    if (!Out)
        return E_POINTER;
    *Out = NULL;
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IInspectable) ||
        IsEqualGUID(Iid, &IID_IAgileObject) || IsEqualGUID(Iid, &IID_IAsyncOperation_AppCapabilityAccessStatus))
        *Out = &Operation->IAsyncOperation_iface;
    else if (IsEqualGUID(Iid, &IID_IAsyncInfo))
        *Out = &Operation->IAsyncInfo_iface;
    else
        return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*Out);
    return S_OK;
}

static ULONG WINAPI
access_operation_AddRef(IAsyncOperation_AppCapabilityAccessStatus *Iface)
{
    struct access_operation *Operation = access_operation_from_IAsyncOperation(Iface);
    ULONG Refcount = InterlockedIncrement(&Operation->Refcount);

    assert(Refcount > 1);
    return Refcount;
}

static ULONG WINAPI
access_operation_Release(IAsyncOperation_AppCapabilityAccessStatus *Iface)
{
    struct access_operation *Operation = access_operation_from_IAsyncOperation(Iface);
    ULONG Refcount = InterlockedDecrement(&Operation->Refcount);

    assert(Refcount != ~0u);
    if (!Refcount)
    {
        if (Operation->Handler)
            IAsyncOperationCompletedHandler_AppCapabilityAccessStatus_Release(Operation->Handler);
        free(Operation);
    }
    return Refcount;
}

static HRESULT WINAPI
access_operation_GetIids(IAsyncOperation_AppCapabilityAccessStatus *Iface, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
access_operation_GetRuntimeClassName(IAsyncOperation_AppCapabilityAccessStatus *Iface, HSTRING *Name)
{
    return inspectable_class_name(L"Windows.Foundation.IAsyncOperation`1<Windows.Security.Authorization.AppCapabilityAccess.AppCapabilityAccessStatus>", Name);
}

static HRESULT WINAPI
access_operation_GetTrustLevel(IAsyncOperation_AppCapabilityAccessStatus *Iface, TrustLevel *Level)
{
    if (!Level)
        return E_POINTER;
    *Level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI
access_operation_put_Completed(IAsyncOperation_AppCapabilityAccessStatus *Iface,
                               IAsyncOperationCompletedHandler_AppCapabilityAccessStatus *Handler)
{
    struct access_operation *Operation = access_operation_from_IAsyncOperation(Iface);

    if (!Handler)
        return E_INVALIDARG;
    AcquireSRWLockExclusive(&Operation->Lock);
    if (Operation->Closed)
    {
        ReleaseSRWLockExclusive(&Operation->Lock);
        return E_ILLEGAL_METHOD_CALL;
    }
    if (Operation->HandlerSet)
    {
        ReleaseSRWLockExclusive(&Operation->Lock);
        return E_ILLEGAL_DELEGATE_ASSIGNMENT;
    }
    Operation->HandlerSet = TRUE;
    Operation->Handler = Handler;
    IAsyncOperationCompletedHandler_AppCapabilityAccessStatus_AddRef(Handler);
    ReleaseSRWLockExclusive(&Operation->Lock);
    return IAsyncOperationCompletedHandler_AppCapabilityAccessStatus_Invoke(Handler, Iface, Completed);
}

static HRESULT WINAPI
access_operation_get_Completed(IAsyncOperation_AppCapabilityAccessStatus *Iface,
                               IAsyncOperationCompletedHandler_AppCapabilityAccessStatus **Handler)
{
    struct access_operation *Operation = access_operation_from_IAsyncOperation(Iface);

    if (!Handler)
        return E_POINTER;
    AcquireSRWLockShared(&Operation->Lock);
    *Handler = Operation->Handler;
    if (*Handler)
        IAsyncOperationCompletedHandler_AppCapabilityAccessStatus_AddRef(*Handler);
    ReleaseSRWLockShared(&Operation->Lock);
    return S_OK;
}

static HRESULT WINAPI
access_operation_GetResults(IAsyncOperation_AppCapabilityAccessStatus *Iface, AppCapabilityAccessStatus *Result)
{
    struct access_operation *Operation = access_operation_from_IAsyncOperation(Iface);

    if (!Result)
        return E_POINTER;
    if (ReadAcquire((volatile LONG *)&Operation->Closed))
        return E_ILLEGAL_METHOD_CALL;
    *Result = Operation->Result;
    return S_OK;
}

static const IAsyncOperation_AppCapabilityAccessStatusVtbl access_operation_vtbl =
{
    access_operation_QueryInterface,
    access_operation_AddRef,
    access_operation_Release,
    access_operation_GetIids,
    access_operation_GetRuntimeClassName,
    access_operation_GetTrustLevel,
    access_operation_put_Completed,
    access_operation_get_Completed,
    access_operation_GetResults,
};

static HRESULT WINAPI
access_info_QueryInterface(IAsyncInfo *Iface, REFIID Iid, void **Out)
{
    return access_operation_QueryInterface(&access_operation_from_IAsyncInfo(Iface)->IAsyncOperation_iface, Iid, Out);
}

static ULONG WINAPI
access_info_AddRef(IAsyncInfo *Iface)
{
    return access_operation_AddRef(&access_operation_from_IAsyncInfo(Iface)->IAsyncOperation_iface);
}

static ULONG WINAPI
access_info_Release(IAsyncInfo *Iface)
{
    return access_operation_Release(&access_operation_from_IAsyncInfo(Iface)->IAsyncOperation_iface);
}

static HRESULT WINAPI
access_info_GetIids(IAsyncInfo *Iface, ULONG *Count, IID **Iids)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI
access_info_GetRuntimeClassName(IAsyncInfo *Iface, HSTRING *Name)
{
    return access_operation_GetRuntimeClassName(&access_operation_from_IAsyncInfo(Iface)->IAsyncOperation_iface, Name);
}

static HRESULT WINAPI
access_info_GetTrustLevel(IAsyncInfo *Iface, TrustLevel *Level)
{
    return access_operation_GetTrustLevel(&access_operation_from_IAsyncInfo(Iface)->IAsyncOperation_iface, Level);
}

static HRESULT WINAPI
access_info_get_Id(IAsyncInfo *Iface, UINT32 *Id)
{
    if (!Id)
        return E_POINTER;
    *Id = 1;
    return S_OK;
}

static HRESULT WINAPI
access_info_get_Status(IAsyncInfo *Iface, AsyncStatus *Status)
{
    struct access_operation *Operation = access_operation_from_IAsyncInfo(Iface);

    if (!Status)
        return E_POINTER;
    if (ReadAcquire((volatile LONG *)&Operation->Closed))
        return E_ILLEGAL_METHOD_CALL;
    *Status = Completed;
    return S_OK;
}

static HRESULT WINAPI
access_info_get_ErrorCode(IAsyncInfo *Iface, HRESULT *Error)
{
    struct access_operation *Operation = access_operation_from_IAsyncInfo(Iface);

    if (!Error)
        return E_POINTER;
    if (ReadAcquire((volatile LONG *)&Operation->Closed))
        return E_ILLEGAL_METHOD_CALL;
    *Error = S_OK;
    return S_OK;
}

static HRESULT WINAPI
access_info_Cancel(IAsyncInfo *Iface)
{
    return S_OK;
}

static HRESULT WINAPI
access_info_Close(IAsyncInfo *Iface)
{
    struct access_operation *Operation = access_operation_from_IAsyncInfo(Iface);

    WriteRelease((volatile LONG *)&Operation->Closed, TRUE);
    return S_OK;
}

static const IAsyncInfoVtbl access_info_vtbl =
{
    access_info_QueryInterface,
    access_info_AddRef,
    access_info_Release,
    access_info_GetIids,
    access_info_GetRuntimeClassName,
    access_info_GetTrustLevel,
    access_info_get_Id,
    access_info_get_Status,
    access_info_get_ErrorCode,
    access_info_Cancel,
    access_info_Close,
};

STATICS_IUNKNOWN(access_statics, IGraphicsCaptureAccessStatics, 0)

static HRESULT WINAPI
access_statics_RequestAccessAsync(IGraphicsCaptureAccessStatics *Iface, GraphicsCaptureAccessKind Kind,
                                  IAsyncOperation_AppCapabilityAccessStatus **Result)
{
    struct access_operation *Operation;

    TRACE("kind %u.\n", Kind);
    if (!Result)
        return E_POINTER;
    *Result = NULL;
    if (Kind != GraphicsCaptureAccessKind_Borderless && Kind != GraphicsCaptureAccessKind_Programmatic)
        return E_INVALIDARG;
    if (!(Operation = calloc(1, sizeof(*Operation))))
        return E_OUTOFMEMORY;
    Operation->IAsyncOperation_iface.lpVtbl = &access_operation_vtbl;
    Operation->IAsyncInfo_iface.lpVtbl = &access_info_vtbl;
    Operation->Refcount = 1;
    InitializeSRWLock(&Operation->Lock);
    /* TODO: consent and policy for programmatic and borderless capture */
    Operation->Result = AppCapabilityAccessStatus_Allowed;
    *Result = &Operation->IAsyncOperation_iface;
    return S_OK;
}

static const IGraphicsCaptureAccessStaticsVtbl access_statics_vtbl =
{
    access_statics_QueryInterface,
    access_statics_AddRef,
    access_statics_Release,
    access_statics_GetIids,
    access_statics_GetRuntimeClassName,
    access_statics_GetTrustLevel,
    access_statics_RequestAccessAsync,
};

static IGraphicsCaptureAccessStatics access_statics = { &access_statics_vtbl };

static struct factory item_factory_object =
{
    { &factory_vtbl },
    { (IInspectable *)&item_interop, (IInspectable *)&item_statics, (IInspectable *)&item_statics2 },
    { &IID_IGraphicsCaptureItemInterop, &IID_IGraphicsCaptureItemStatics, &IID_IGraphicsCaptureItemStatics2 },
    RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem,
};

static struct factory pool_factory_object =
{
    { &factory_vtbl },
    { (IInspectable *)&pool_statics, (IInspectable *)&pool_statics2, NULL },
    { &IID_IDirect3D11CaptureFramePoolStatics, &IID_IDirect3D11CaptureFramePoolStatics2, NULL },
    RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool,
};

static struct factory session_factory_object =
{
    { &factory_vtbl },
    { (IInspectable *)&session_statics, NULL, NULL },
    { &IID_IGraphicsCaptureSessionStatics, NULL, NULL },
    RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession,
};

static struct factory access_factory_object =
{
    { &factory_vtbl },
    { (IInspectable *)&access_statics, NULL, NULL },
    { &IID_IGraphicsCaptureAccessStatics, NULL, NULL },
    RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureAccess,
};

IActivationFactory *item_factory = &item_factory_object.IActivationFactory_iface;
IActivationFactory *pool_factory = &pool_factory_object.IActivationFactory_iface;
IActivationFactory *session_factory = &session_factory_object.IActivationFactory_iface;
IActivationFactory *access_factory = &access_factory_object.IActivationFactory_iface;

HRESULT WINAPI
DllGetActivationFactory(HSTRING ClassId, IActivationFactory **Factory)
{
    const WCHAR *Name = WindowsGetStringRawBuffer(ClassId, NULL);

    TRACE("class %s.\n", debugstr_w(Name));
    if (!Factory)
        return E_POINTER;
    *Factory = NULL;
    if (!wcscmp(Name, RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem))
        *Factory = item_factory;
    else if (!wcscmp(Name, RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool))
        *Factory = pool_factory;
    else if (!wcscmp(Name, RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureSession))
        *Factory = session_factory;
    else if (!wcscmp(Name, RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureAccess))
        *Factory = access_factory;
    else
        return CLASS_E_CLASSNOTAVAILABLE;
    IActivationFactory_AddRef(*Factory);
    return S_OK;
}

HRESULT WINAPI
DllCanUnloadNow(void)
{
    return S_FALSE;
}
