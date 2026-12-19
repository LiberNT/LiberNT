/*
 * PROJECT:     LiberNT Windows.UI
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Drag and drop manager of a window
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "private.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(ui);

struct drag_drop_manager
{
    ICoreDragDropManager ICoreDragDropManager_iface;
    LONG ref;
    BOOLEAN concurrent;
    LONG64 last_token;
};

static inline struct drag_drop_manager *impl_from_ICoreDragDropManager(ICoreDragDropManager *iface)
{
    return CONTAINING_RECORD(iface, struct drag_drop_manager, ICoreDragDropManager_iface);
}

static HRESULT WINAPI manager_QueryInterface(ICoreDragDropManager *iface, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualGUID(iid, &IID_IUnknown) && !IsEqualGUID(iid, &IID_IInspectable) &&
        !IsEqualGUID(iid, &IID_IAgileObject) && !IsEqualGUID(iid, &IID_ICoreDragDropManager))
        return E_NOINTERFACE;
    ICoreDragDropManager_AddRef(iface);
    *out = iface;
    return S_OK;
}

static ULONG WINAPI manager_AddRef(ICoreDragDropManager *iface)
{
    return InterlockedIncrement(&impl_from_ICoreDragDropManager(iface)->ref);
}

static ULONG WINAPI manager_Release(ICoreDragDropManager *iface)
{
    struct drag_drop_manager *manager = impl_from_ICoreDragDropManager(iface);
    ULONG ref = InterlockedDecrement(&manager->ref);

    if (!ref) free(manager);
    return ref;
}

static HRESULT WINAPI manager_GetIids(ICoreDragDropManager *iface, ULONG *count, IID **iids)
{
    if (!count || !iids) return E_POINTER;
    if (!(*iids = CoTaskMemAlloc(sizeof(**iids)))) return E_OUTOFMEMORY;
    **iids = IID_ICoreDragDropManager;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI manager_GetRuntimeClassName(ICoreDragDropManager *iface, HSTRING *class_name)
{
    const WCHAR *name = RuntimeClass_Windows_ApplicationModel_DataTransfer_DragDrop_Core_CoreDragDropManager;

    if (!class_name) return E_POINTER;
    return WindowsCreateString(name, wcslen(name), class_name);
}

static HRESULT WINAPI manager_GetTrustLevel(ICoreDragDropManager *iface, TrustLevel *trust_level)
{
    if (!trust_level) return E_POINTER;
    *trust_level = BaseTrust;
    return S_OK;
}

/* TODO: OLE drag and drop does not reach the manager, so the event is never raised and the handler is not kept */
static HRESULT WINAPI manager_add_TargetRequested(ICoreDragDropManager *iface,
        __FITypedEventHandler_2_Windows__CApplicationModel__CDataTransfer__CDragDrop__CCore__CCoreDragDropManager_Windows__CApplicationModel__CDataTransfer__CDragDrop__CCore__CCoreDropOperationTargetRequestedEventArgs *handler,
        EventRegistrationToken *token)
{
    FIXME("iface %p, handler %p, token %p semi-stub!\n", iface, handler, token);
    if (!token) return E_POINTER;
    token->value = InterlockedIncrement64(&impl_from_ICoreDragDropManager(iface)->last_token);
    return S_OK;
}

static HRESULT WINAPI manager_remove_TargetRequested(ICoreDragDropManager *iface, EventRegistrationToken token)
{
    return S_OK;
}

static HRESULT WINAPI manager_get_AreConcurrentOperationsEnabled(ICoreDragDropManager *iface, boolean *value)
{
    if (!value) return E_POINTER;
    *value = impl_from_ICoreDragDropManager(iface)->concurrent;
    return S_OK;
}

static HRESULT WINAPI manager_put_AreConcurrentOperationsEnabled(ICoreDragDropManager *iface, boolean value)
{
    impl_from_ICoreDragDropManager(iface)->concurrent = !!value;
    return S_OK;
}

static const ICoreDragDropManagerVtbl manager_vtbl =
{
    manager_QueryInterface,
    manager_AddRef,
    manager_Release,
    manager_GetIids,
    manager_GetRuntimeClassName,
    manager_GetTrustLevel,
    manager_add_TargetRequested,
    manager_remove_TargetRequested,
    manager_get_AreConcurrentOperationsEnabled,
    manager_put_AreConcurrentOperationsEnabled,
};

struct drag_drop_factory
{
    IActivationFactory IActivationFactory_iface;
    IDragDropManagerInterop IDragDropManagerInterop_iface;
};

static struct drag_drop_factory factory;

static HRESULT WINAPI factory_QueryInterface(IActivationFactory *iface, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable) ||
        IsEqualGUID(iid, &IID_IAgileObject) || IsEqualGUID(iid, &IID_IActivationFactory))
        *out = iface;
    else if (IsEqualGUID(iid, &IID_IDragDropManagerInterop))
        *out = &factory.IDragDropManagerInterop_iface;
    else
        return E_NOINTERFACE;
    IInspectable_AddRef((IInspectable *)*out);
    return S_OK;
}

static ULONG WINAPI factory_AddRef(IActivationFactory *iface)
{
    return 2;
}

static ULONG WINAPI factory_Release(IActivationFactory *iface)
{
    return 1;
}

static HRESULT WINAPI factory_GetIids(IActivationFactory *iface, ULONG *count, IID **iids)
{
    if (!count || !iids) return E_POINTER;
    *count = 0;
    *iids = NULL;
    return S_OK;
}

static HRESULT WINAPI factory_GetRuntimeClassName(IActivationFactory *iface, HSTRING *class_name)
{
    if (!class_name) return E_POINTER;
    return WindowsCreateString(RuntimeClass_Windows_ApplicationModel_DataTransfer_DragDrop_Core_CoreDragDropManager, ARRAY_SIZE(RuntimeClass_Windows_ApplicationModel_DataTransfer_DragDrop_Core_CoreDragDropManager) - 1, class_name);
}

static HRESULT WINAPI factory_GetTrustLevel(IActivationFactory *iface, TrustLevel *trust_level)
{
    if (!trust_level) return E_POINTER;
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI factory_ActivateInstance(IActivationFactory *iface, IInspectable **instance)
{
    if (!instance) return E_POINTER;
    *instance = NULL;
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

DEFINE_IINSPECTABLE(interop, IDragDropManagerInterop, struct drag_drop_factory, IActivationFactory_iface)

static HRESULT WINAPI interop_GetForWindow(IDragDropManagerInterop *iface, HWND window, REFIID iid, void **out)
{
    struct drag_drop_manager *manager;
    HRESULT hr;

    TRACE("iface %p, window %p, iid %s, out %p.\n", iface, window, debugstr_guid(iid), out);

    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsWindow(window)) return HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE);
    if (!(manager = calloc(1, sizeof(*manager)))) return E_OUTOFMEMORY;
    manager->ICoreDragDropManager_iface.lpVtbl = &manager_vtbl;
    manager->ref = 1;
    hr = ICoreDragDropManager_QueryInterface(&manager->ICoreDragDropManager_iface, iid, out);
    ICoreDragDropManager_Release(&manager->ICoreDragDropManager_iface);
    return hr;
}

static const IDragDropManagerInteropVtbl interop_vtbl =
{
    interop_QueryInterface,
    interop_AddRef,
    interop_Release,
    interop_GetIids,
    interop_GetRuntimeClassName,
    interop_GetTrustLevel,
    interop_GetForWindow,
};

static struct drag_drop_factory factory = {{&factory_vtbl}, {&interop_vtbl}};

IActivationFactory *dragdropmanager_factory = &factory.IActivationFactory_iface;
