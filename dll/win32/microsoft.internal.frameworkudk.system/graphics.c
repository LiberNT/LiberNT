/*
 * PROJECT:     LiberNT Framework UDK system functions
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D helpers of the Windows App SDK
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#define WIN32_NO_STATUS
#include <windows.h>
#include <ndk/rtlfuncs.h>
#include <initguid.h>
#include <d3d10.h>
#include <d3d11.h>
#include <d3d11guard.h>

#define NDEBUG
#include <debug.h>

#include "private.h"

static const GUID IID_IWarpPalLockSubresourceExtension = {0x6d8dceda, 0xa488, 0x422a, {0x86, 0xa8, 0x97, 0x23, 0x83, 0xd7, 0xba, 0x69}};
static const GUID IID_IWarpPalCreateSharedResourceExtension = {0x975ff2f7, 0x89e8, 0x4ace, {0x9d, 0x4b, 0x81, 0x15, 0x2e, 0x45, 0x0d, 0x39}};
static const GUID IID_IWarpPalFlushAndWaitExtension = {0x79ea45a6, 0x1cb4, 0x4ce3, {0xa2, 0x79, 0x9e, 0xba, 0x17, 0x6d, 0x82, 0xd6}};

/* Every object here has one interface, one reference count and the device it works on */
typedef struct _DEVICE_OBJECT
{
    const void *Table;
    LONG References;
    const GUID *Iid;
    ID3D11Device *Device;
    CRITICAL_SECTION Lock;
    LIST_ENTRY Locked;
} DEVICE_OBJECT;

typedef struct _LOCKED_SUBRESOURCE
{
    LIST_ENTRY Entry;
    ID3D11Texture2D *Texture;
    ID3D11Texture2D *Staging;
    UINT Subresource;
    BOOL Written;
} LOCKED_SUBRESOURCE;

static ULONG WINAPI
DeviceObject_AddRef(DEVICE_OBJECT *This)
{
    return InterlockedIncrement(&This->References);
}

static void
FreeLockedSubresource(LOCKED_SUBRESOURCE *Locked)
{
    RemoveEntryList(&Locked->Entry);
    ID3D11Texture2D_Release(Locked->Staging);
    ID3D11Texture2D_Release(Locked->Texture);
    free(Locked);
}

static ULONG WINAPI
DeviceObject_Release(DEVICE_OBJECT *This)
{
    ULONG References = InterlockedDecrement(&This->References);

    if (References == 0)
    {
        while (!IsListEmpty(&This->Locked))
            FreeLockedSubresource(CONTAINING_RECORD(This->Locked.Flink, LOCKED_SUBRESOURCE, Entry));
        DeleteCriticalSection(&This->Lock);
        ID3D11Device_Release(This->Device);
        free(This);
    }
    return References;
}

static HRESULT WINAPI
DeviceObject_QueryInterface(DEVICE_OBJECT *This, REFIID Iid, void **Object)
{
    if (!IsEqualIID(Iid, &IID_IUnknown) && (!This->Iid || !IsEqualIID(Iid, This->Iid)))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    DeviceObject_AddRef(This);
    *Object = This;
    return S_OK;
}

static HRESULT
CreateDeviceObject(IUnknown *Device, const void *Table, const GUID *Iid, void **Object)
{
    DEVICE_OBJECT *This;
    HRESULT hr;

    *Object = NULL;
    This = calloc(1, sizeof(*This));
    if (!This)
        return E_OUTOFMEMORY;
    hr = IUnknown_QueryInterface(Device, &IID_ID3D11Device, (void **)&This->Device);
    if (FAILED(hr))
    {
        free(This);
        return hr;
    }
    This->Table = Table;
    This->References = 1;
    This->Iid = Iid;
    InitializeCriticalSection(&This->Lock);
    InitializeListHead(&This->Locked);
    *Object = This;
    return S_OK;
}

/* A default texture cannot be mapped, so the caller works on a copy that goes back when the lock ends */
static HRESULT WINAPI
Lock_LockSubresource(DEVICE_OBJECT *This, IDXGIResource *Resource, UINT Subresource, D3D10_MAP Type, UINT Flags,
                     D3D10_MAPPED_TEXTURE2D *Mapped)
{
    ID3D11DeviceContext *Context;
    D3D11_MAPPED_SUBRESOURCE Data;
    LOCKED_SUBRESOURCE *Locked;
    D3D11_TEXTURE2D_DESC Desc;
    HRESULT hr;

    UNREFERENCED_PARAMETER(Flags);

    Locked = calloc(1, sizeof(*Locked));
    if (!Locked)
        return E_OUTOFMEMORY;
    hr = IDXGIResource_QueryInterface(Resource, &IID_ID3D11Texture2D, (void **)&Locked->Texture);
    if (FAILED(hr))
    {
        free(Locked);
        return hr;
    }

    ID3D11Texture2D_GetDesc(Locked->Texture, &Desc);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.MiscFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ | D3D11_CPU_ACCESS_WRITE;
    hr = ID3D11Device_CreateTexture2D(This->Device, &Desc, NULL, &Locked->Staging);
    if (FAILED(hr))
    {
        ID3D11Texture2D_Release(Locked->Texture);
        free(Locked);
        return hr;
    }
    Locked->Subresource = Subresource;
    Locked->Written = Type != D3D10_MAP_READ;

    EnterCriticalSection(&This->Lock);
    InsertTailList(&This->Locked, &Locked->Entry);
    LeaveCriticalSection(&This->Lock);

    ID3D11Device_GetImmediateContext(This->Device, &Context);
    if (Type != D3D10_MAP_WRITE_DISCARD)
        ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource *)Locked->Staging, Subresource, 0, 0, 0,
                                                  (ID3D11Resource *)Locked->Texture, Subresource, NULL);
    hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)Locked->Staging, Subresource, D3D11_MAP_READ_WRITE, 0, &Data);
    ID3D11DeviceContext_Release(Context);
    if (FAILED(hr))
    {
        EnterCriticalSection(&This->Lock);
        FreeLockedSubresource(Locked);
        LeaveCriticalSection(&This->Lock);
        return hr;
    }
    Mapped->pData = Data.pData;
    Mapped->RowPitch = Data.RowPitch;
    return S_OK;
}

static HRESULT WINAPI
Lock_UnlockSubresource(DEVICE_OBJECT *This, IDXGIResource *Resource, UINT Subresource)
{
    LOCKED_SUBRESOURCE *Locked = NULL;
    ID3D11DeviceContext *Context;
    ID3D11Texture2D *Texture;
    PLIST_ENTRY Entry;
    HRESULT hr;

    hr = IDXGIResource_QueryInterface(Resource, &IID_ID3D11Texture2D, (void **)&Texture);
    if (FAILED(hr))
        return hr;

    EnterCriticalSection(&This->Lock);
    for (Entry = This->Locked.Flink; Entry != &This->Locked; Entry = Entry->Flink)
    {
        Locked = CONTAINING_RECORD(Entry, LOCKED_SUBRESOURCE, Entry);
        if (Locked->Texture == Texture && Locked->Subresource == Subresource)
            break;
        Locked = NULL;
    }
    if (Locked)
    {
        ID3D11Device_GetImmediateContext(This->Device, &Context);
        ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)Locked->Staging, Subresource);
        if (Locked->Written)
            ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource *)Texture, Subresource, 0, 0, 0,
                                                      (ID3D11Resource *)Locked->Staging, Subresource, NULL);
        ID3D11DeviceContext_Release(Context);
        FreeLockedSubresource(Locked);
    }
    LeaveCriticalSection(&This->Lock);
    ID3D11Texture2D_Release(Texture);
    return Locked ? S_OK : E_INVALIDARG;
}

static HRESULT WINAPI
Flush_FlushAndWait(DEVICE_OBJECT *This)
{
    D3D11_QUERY_DESC Desc = { D3D11_QUERY_EVENT, 0 };
    ID3D11DeviceContext *Context;
    ID3D11Query *Query;
    BOOL Done;
    HRESULT hr;

    hr = ID3D11Device_CreateQuery(This->Device, &Desc, &Query);
    if (FAILED(hr))
        return hr;
    ID3D11Device_GetImmediateContext(This->Device, &Context);
    ID3D11DeviceContext_End(Context, (ID3D11Asynchronous *)Query);
    ID3D11DeviceContext_Flush(Context);
    while ((hr = ID3D11DeviceContext_GetData(Context, (ID3D11Asynchronous *)Query, &Done, sizeof(Done), 0)) == S_FALSE)
        SwitchToThread();
    ID3D11DeviceContext_Release(Context);
    ID3D11Query_Release(Query);
    return hr;
}

static const void * const LockTable[] =
{
    DeviceObject_QueryInterface,
    DeviceObject_AddRef,
    DeviceObject_Release,
    Lock_LockSubresource,
    Lock_UnlockSubresource
};

static const void * const FlushTable[] =
{
    DeviceObject_QueryInterface,
    DeviceObject_AddRef,
    DeviceObject_Release,
    Flush_FlushAndWait
};

/* TODO: the security and the name of shared resources */
static HRESULT WINAPI
Shared_BeginCreateSharedResource(DEVICE_OBJECT *This, SECURITY_ATTRIBUTES *Security)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Security);
    return E_NOTIMPL;
}

static HRESULT WINAPI
Shared_EndCreateSharedResource(DEVICE_OBJECT *This, PWSTR Name, UINT Length)
{
    UNREFERENCED_PARAMETER(This);
    UNREFERENCED_PARAMETER(Name);
    UNREFERENCED_PARAMETER(Length);
    return E_NOTIMPL;
}

static const void * const SharedTable[] =
{
    DeviceObject_QueryInterface,
    DeviceObject_AddRef,
    DeviceObject_Release,
    Shared_BeginCreateSharedResource,
    Shared_EndCreateSharedResource
};

static HRESULT WINAPI
Factory_CreateExtension(DEVICE_OBJECT *This, REFIID Iid, void **Object)
{
    if (IsEqualIID(Iid, &IID_IWarpPalLockSubresourceExtension))
        return CreateDeviceObject((IUnknown *)This->Device, LockTable, &IID_IWarpPalLockSubresourceExtension, Object);
    if (IsEqualIID(Iid, &IID_IWarpPalFlushAndWaitExtension))
        return CreateDeviceObject((IUnknown *)This->Device, FlushTable, &IID_IWarpPalFlushAndWaitExtension, Object);

    if (IsEqualIID(Iid, &IID_IWarpPalCreateSharedResourceExtension))
        return CreateDeviceObject((IUnknown *)This->Device, SharedTable, &IID_IWarpPalCreateSharedResourceExtension, Object);
    /* TODO: the alpha blit extension, without which WinUI draws with shaders as it does on a GPU */
    DPRINT1("Extension %08lx is not implemented\n", Iid->Data1);
    *Object = NULL;
    return E_NOINTERFACE;
}

static const void * const FactoryTable[] =
{
    DeviceObject_QueryInterface,
    DeviceObject_AddRef,
    DeviceObject_Release,
    Factory_CreateExtension
};

HRESULT __cdecl
DxPrivates_WarpPalCreateExtensionFactory(IUnknown *Device, void **Factory)
{
    return CreateDeviceObject(Device, FactoryTable, NULL, Factory);
}

/* TODO: only capability 0 is known */
HRESULT __cdecl
DxPrivates_WarpPalGetDeviceCaps(INT Capability, INT *Value)
{
    if (Capability != 0)
    {
        DPRINT1("Capability %d is not implemented\n", Capability);
        return E_NOTIMPL;
    }
    *Value = 0x800000;
    return S_OK;
}

static HRESULT WINAPI
Partner_Unsupported(DEVICE_OBJECT *This)
{
    UNREFERENCED_PARAMETER(This);
    return DXGI_ERROR_UNSUPPORTED;
}

static UINT WINAPI
Partner_GetPartnerCaps(DEVICE_OBJECT *This)
{
    UNREFERENCED_PARAMETER(This);
    return 0;
}

static HRESULT WINAPI
Partner_BeginGuardRectangleSupport(DEVICE_OBJECT *This)
{
    ILiberNTGuardedDevice *Guarded;

    if (FAILED(ID3D11Device_QueryInterface(This->Device, &IID_ILiberNTGuardedDevice, (void **)&Guarded)))
        return DXGI_ERROR_UNSUPPORTED;
    Guarded->lpVtbl->Release(Guarded);
    return S_OK;
}

static void WINAPI
Partner_EndGuardRectangleSupport(DEVICE_OBJECT *This)
{
    UNREFERENCED_PARAMETER(This);
}

static HRESULT WINAPI
Partner_CreateGuardableTexture2D(DEVICE_OBJECT *This, const D3D11_TEXTURE2D_DESC *Desc,
                                 const D3D11_SUBRESOURCE_DATA *Data, ID3D11Texture2D **Texture)
{
    return ID3D11Device_CreateTexture2D(This->Device, Desc, Data, Texture);
}

static void
SetGuard(DEVICE_OBJECT *This, ID3D11Texture2D *Texture, const RECT *Rect)
{
    ILiberNTGuardedDevice *Guarded;

    if (FAILED(ID3D11Device_QueryInterface(This->Device, &IID_ILiberNTGuardedDevice, (void **)&Guarded)))
        return;
    Guarded->lpVtbl->SetGuardRect(Guarded, Texture, Rect);
    Guarded->lpVtbl->Release(Guarded);
}

static void WINAPI
Partner_SetGuardRect(DEVICE_OBJECT *This, ID3D11Texture2D *Texture, RECT Rect)
{
    SetGuard(This, Texture, &Rect);
}

static void WINAPI
Partner_SetEmptyGuardRect(DEVICE_OBJECT *This, ID3D11Texture2D *Texture)
{
    static const RECT Empty;

    SetGuard(This, Texture, &Empty);
}

static void WINAPI
Partner_SetUnguarded(DEVICE_OBJECT *This, ID3D11Texture2D *Texture)
{
    SetGuard(This, Texture, NULL);
}

static void WINAPI
Partner_GetGuardRect(DEVICE_OBJECT *This, ID3D11Texture2D *Texture, BOOL *Guarded, RECT *Rect)
{
    ILiberNTGuardedDevice *Device;

    *Guarded = FALSE;
    SetRectEmpty(Rect);
    if (FAILED(ID3D11Device_QueryInterface(This->Device, &IID_ILiberNTGuardedDevice, (void **)&Device)))
        return;
    *Guarded = Device->lpVtbl->GetGuardRect(Device, Texture, Rect) == S_OK && !IsRectEmpty(Rect);
    Device->lpVtbl->Release(Device);
}

static const void * const PartnerTable[] =
{
    DeviceObject_QueryInterface,
    DeviceObject_AddRef,
    DeviceObject_Release,
    Partner_BeginGuardRectangleSupport,
    Partner_EndGuardRectangleSupport,
    Partner_CreateGuardableTexture2D,
    Partner_SetGuardRect,
    Partner_SetEmptyGuardRect,
    Partner_SetUnguarded,
    Partner_Unsupported,        /* OfferResourcesInternal */
    Partner_Unsupported,        /* ReclaimResourcesInternal */
    Partner_GetPartnerCaps,
    Partner_Unsupported,        /* CreateCompositionBuffer */
    Partner_Unsupported,        /* PresentCompositionBuffers */
    Partner_GetGuardRect
};

HRESULT __cdecl
DxPrivates_PartnerDeviceFromDevice(IUnknown *Device, void **Partner)
{
    return CreateDeviceObject(Device, PartnerTable, NULL, Partner);
}
