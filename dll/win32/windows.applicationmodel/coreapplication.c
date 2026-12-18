/*
 * PROJECT:     LiberNT Windows Runtime
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CoreApplication activation and the process property set
 * COPYRIGHT:   Copyright 2026 Ostap Brehin <osbre@protonmail.com>
 */

#include <assert.h>
#include "private.h"
#include "roapi.h"
#include "wine/debug.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(model);

struct core_application
{
    IActivationFactory IActivationFactory_iface;
    ICoreApplication ICoreApplication_iface;
    ICoreApplicationUnhandledError ICoreApplicationUnhandledError_iface;
    ICoreApplicationPrivate ICoreApplicationPrivate_iface;
    LONG ref;
};

struct error_handler
{
    struct list entry;
    unhandled_error_handler *handler;
};

const GUID IID_ICoreApplicationPrivate = {0x17b0e613, 0x942a, 0x422d, {0x90, 0x4c, 0xf9, 0x0d, 0xc7, 0x1a, 0x7d, 0xae}};

static SRWLOCK handlers_lock = SRWLOCK_INIT;
static struct list unhandled_handlers = LIST_INIT(unhandled_handlers);
static struct list final_handlers = LIST_INIT(final_handlers);

static INIT_ONCE properties_once = INIT_ONCE_STATIC_INIT;
static IPropertySet *properties;

static struct core_application *impl_from_factory(IActivationFactory *iface)
{
    return CONTAINING_RECORD(iface, struct core_application, IActivationFactory_iface);
}

static HRESULT WINAPI factory_QueryInterface(IActivationFactory *iface, REFIID iid, void **out)
{
    struct core_application *impl = impl_from_factory(iface);
    if (!out) return E_POINTER;
    *out = NULL;
    if (IsEqualGUID(iid, &IID_IUnknown) || IsEqualGUID(iid, &IID_IInspectable) ||
        IsEqualGUID(iid, &IID_IActivationFactory) || IsEqualGUID(iid, &IID_IAgileObject))
        *out = &impl->IActivationFactory_iface;
    else if (IsEqualGUID(iid, &IID_ICoreApplication))
        *out = &impl->ICoreApplication_iface;
    else if (IsEqualGUID(iid, &IID_ICoreApplicationUnhandledError))
        *out = &impl->ICoreApplicationUnhandledError_iface;
    else if (IsEqualGUID(iid, &IID_ICoreApplicationPrivate))
        *out = &impl->ICoreApplicationPrivate_iface;
    else
        return E_NOINTERFACE;
    IUnknown_AddRef((IUnknown *)*out);
    return S_OK;
}

static ULONG WINAPI factory_AddRef(IActivationFactory *iface)
{
    return InterlockedIncrement(&impl_from_factory(iface)->ref);
}

static ULONG WINAPI factory_Release(IActivationFactory *iface)
{
    ULONG ref = InterlockedDecrement(&impl_from_factory(iface)->ref);
    assert(ref != 0);
    return ref;
}

static HRESULT WINAPI factory_GetIids(IActivationFactory *iface, ULONG *count, IID **iids)
{
    if (!count || !iids) return E_POINTER;
    *count = 0;
    *iids = CoTaskMemAlloc(sizeof(**iids));
    if (!*iids) return E_OUTOFMEMORY;
    **iids = IID_ICoreApplication;
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI factory_GetRuntimeClassName(IActivationFactory *iface, HSTRING *name)
{
    const WCHAR *class_name = RuntimeClass_Windows_ApplicationModel_Core_CoreApplication;
    if (!name) return E_POINTER;
    return WindowsCreateString(class_name, wcslen(class_name), name);
}

static HRESULT WINAPI factory_GetTrustLevel(IActivationFactory *iface, TrustLevel *level)
{
    if (!level) return E_POINTER;
    *level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI factory_ActivateInstance(IActivationFactory *iface, IInspectable **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    return E_NOTIMPL;
}

static const IActivationFactoryVtbl factory_vtbl =
{
    factory_QueryInterface, factory_AddRef, factory_Release,
    factory_GetIids, factory_GetRuntimeClassName, factory_GetTrustLevel,
    factory_ActivateInstance
};

DEFINE_IINSPECTABLE_(core, ICoreApplication, struct core_application,
                     impl_from_core, ICoreApplication_iface, &impl->IActivationFactory_iface)

static HRESULT WINAPI core_get_Id(ICoreApplication *iface, HSTRING *value)
{
    if (!value) return E_POINTER;
    *value = NULL;
    /* TODO: Id needs the application identity of a packaged process */
    FIXME("iface %p, value %p stub!\n", iface, value);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_add_Suspending(ICoreApplication *iface, __FIEventHandler_1_Windows__CApplicationModel__CSuspendingEventArgs *handler,
                                          EventRegistrationToken *token)
{
    /* TODO: Suspending needs the process lifetime manager */
    FIXME("iface %p, handler %p, token %p stub!\n", iface, handler, token);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_remove_Suspending(ICoreApplication *iface, EventRegistrationToken token)
{
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_add_Resuming(ICoreApplication *iface, __FIEventHandler_1_IInspectable *handler,
                                        EventRegistrationToken *token)
{
    /* TODO: Resuming needs the process lifetime manager */
    FIXME("iface %p, handler %p, token %p stub!\n", iface, handler, token);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_remove_Resuming(ICoreApplication *iface, EventRegistrationToken token)
{
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static BOOL WINAPI create_properties(INIT_ONCE *once, void *param, void **context)
{
    static const WCHAR name[] = L"Windows.Foundation.Collections.PropertySet";
    IInspectable *inspectable = NULL;
    HSTRING class_name;
    HRESULT hr;

    hr = WindowsCreateString(name, ARRAY_SIZE(name) - 1, &class_name);
    if (SUCCEEDED(hr))
    {
        hr = RoActivateInstance(class_name, &inspectable);
        WindowsDeleteString(class_name);
    }
    if (SUCCEEDED(hr))
    {
        hr = IInspectable_QueryInterface(inspectable, &IID_IPropertySet, (void **)&properties);
        IInspectable_Release(inspectable);
    }
    *(HRESULT *)param = hr;
    assert(SUCCEEDED(hr) == (properties != NULL));
    return SUCCEEDED(hr);
}

static HRESULT WINAPI core_get_Properties(ICoreApplication *iface, IPropertySet **value)
{
    HRESULT hr = S_OK;

    if (!value) return E_POINTER;
    *value = NULL;
    if (!InitOnceExecuteOnce(&properties_once, create_properties, &hr, NULL))
        return FAILED(hr) ? hr : E_FAIL;
    assert(properties);
    IPropertySet_AddRef(properties);
    *value = properties;
    return S_OK;
}

static HRESULT WINAPI core_GetCurrentView(ICoreApplication *iface, ICoreApplicationView **value)
{
    if (!value) return E_POINTER;
    *value = NULL;
    /* TODO: GetCurrentView needs CoreApplicationView */
    FIXME("iface %p, value %p stub!\n", iface, value);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_Run(ICoreApplication *iface, IFrameworkViewSource *source)
{
    /* TODO: Run needs CoreApplicationView and a CoreWindow dispatcher */
    FIXME("iface %p, source %p stub!\n", iface, source);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_RunWithActivationFactories(ICoreApplication *iface, IGetActivationFactory *factory)
{
    /* TODO: RunWithActivationFactories needs CoreApplicationView and a CoreWindow dispatcher */
    FIXME("iface %p, factory %p stub!\n", iface, factory);
    return E_NOTIMPL;
}

static const ICoreApplicationVtbl core_vtbl =
{
    core_QueryInterface, core_AddRef, core_Release,
    core_GetIids, core_GetRuntimeClassName, core_GetTrustLevel,
    core_get_Id, core_add_Suspending, core_remove_Suspending,
    core_add_Resuming, core_remove_Resuming, core_get_Properties,
    core_GetCurrentView, core_Run, core_RunWithActivationFactories
};

/* TODO: no handler is called, RoReportUnhandledError does not reach this module */
static HRESULT add_error_handler(struct list *handlers, unhandled_error_handler *handler, EventRegistrationToken *token)
{
    struct error_handler *entry;

    if (!token) return E_POINTER;
    token->value = 0;
    if (!handler) return E_INVALIDARG;
    if (!(entry = malloc(sizeof(*entry)))) return E_OUTOFMEMORY;

    entry->handler = handler;
    __FIEventHandler_1_Windows__CApplicationModel__CCore__CUnhandledErrorDetectedEventArgs_AddRef(handler);
    AcquireSRWLockExclusive(&handlers_lock);
    list_add_tail(handlers, &entry->entry);
    ReleaseSRWLockExclusive(&handlers_lock);
    token->value = (ULONG_PTR)entry;
    return S_OK;
}

static HRESULT remove_error_handler(struct list *handlers, EventRegistrationToken token)
{
    struct error_handler *entry, *found = NULL;

    AcquireSRWLockExclusive(&handlers_lock);
    LIST_FOR_EACH_ENTRY(entry, handlers, struct error_handler, entry)
    {
        if ((ULONG_PTR)entry != token.value) continue;
        list_remove(&entry->entry);
        found = entry;
        break;
    }
    ReleaseSRWLockExclusive(&handlers_lock);

    if (found)
    {
        __FIEventHandler_1_Windows__CApplicationModel__CCore__CUnhandledErrorDetectedEventArgs_Release(found->handler);
        free(found);
    }
    return S_OK;
}

DEFINE_IINSPECTABLE_(core_error, ICoreApplicationUnhandledError, struct core_application,
                     impl_from_core_error, ICoreApplicationUnhandledError_iface, &impl->IActivationFactory_iface)

static HRESULT WINAPI core_error_add_UnhandledErrorDetected(ICoreApplicationUnhandledError *iface,
                                                            unhandled_error_handler *handler, EventRegistrationToken *token)
{
    TRACE("iface %p, handler %p, token %p.\n", iface, handler, token);
    return add_error_handler(&unhandled_handlers, handler, token);
}

static HRESULT WINAPI core_error_remove_UnhandledErrorDetected(ICoreApplicationUnhandledError *iface, EventRegistrationToken token)
{
    TRACE("iface %p.\n", iface);
    return remove_error_handler(&unhandled_handlers, token);
}

static const ICoreApplicationUnhandledErrorVtbl core_error_vtbl =
{
    core_error_QueryInterface, core_error_AddRef, core_error_Release,
    core_error_GetIids, core_error_GetRuntimeClassName, core_error_GetTrustLevel,
    core_error_add_UnhandledErrorDetected, core_error_remove_UnhandledErrorDetected
};

DEFINE_IINSPECTABLE_(core_private, ICoreApplicationPrivate, struct core_application,
                     impl_from_core_private, ICoreApplicationPrivate_iface, &impl->IActivationFactory_iface)

/* TODO: everything but the event and the main window state needs CoreApplicationView */
static HRESULT WINAPI core_private_get_Context(ICoreApplicationPrivate *iface, IPropertySet **value)
{
    if (!value) return E_POINTER;
    memset(value, 0, sizeof(*value));
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_private_get_PrivateProperties(ICoreApplicationPrivate *iface, IPropertySet **value)
{
    if (!value) return E_POINTER;
    memset(value, 0, sizeof(*value));
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_private_GetWindowFromThreadId(ICoreApplicationPrivate *iface, UINT32 thread, void **window)
{
    if (!window) return E_POINTER;
    memset(window, 0, sizeof(*window));
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_private_GetViewFromThreadId(ICoreApplicationPrivate *iface, UINT32 thread, void **view)
{
    if (!view) return E_POINTER;
    memset(view, 0, sizeof(*view));
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_private_GetAppDisplayName(ICoreApplicationPrivate *iface, HSTRING *name)
{
    if (!name) return E_POINTER;
    memset(name, 0, sizeof(*name));
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_private_add_FinalUnhandledErrorDetected(ICoreApplicationPrivate *iface,
                                                                   unhandled_error_handler *handler, EventRegistrationToken *token)
{
    TRACE("iface %p, handler %p, token %p.\n", iface, handler, token);
    return add_error_handler(&final_handlers, handler, token);
}

static HRESULT WINAPI core_private_remove_FinalUnhandledErrorDetected(ICoreApplicationPrivate *iface, EventRegistrationToken token)
{
    TRACE("iface %p.\n", iface);
    return remove_error_handler(&final_handlers, token);
}

static HRESULT WINAPI core_private_GetDispatcherFromHwnd(ICoreApplicationPrivate *iface, UINT32 window, void **dispatcher)
{
    if (!dispatcher) return E_POINTER;
    memset(dispatcher, 0, sizeof(*dispatcher));
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_private_IsMainWindowCreated(ICoreApplicationPrivate *iface, BOOLEAN *created)
{
    if (!created) return E_POINTER;
    *created = FALSE;
    return S_OK;
}

static HRESULT WINAPI core_private_GetComponentSiteFromSiteId(ICoreApplicationPrivate *iface, GUID id, IInspectable **site)
{
    if (!site) return E_POINTER;
    memset(site, 0, sizeof(*site));
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_private_GetCurrentView(ICoreApplicationPrivate *iface, UINT32 options, ICoreApplicationView **view)
{
    if (!view) return E_POINTER;
    memset(view, 0, sizeof(*view));
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_private_GetHwndFromViewOnASTA(ICoreApplicationPrivate *iface, ICoreApplicationView *view, UINT32 *window)
{
    if (!window) return E_POINTER;
    memset(window, 0, sizeof(*window));
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI core_private_GetComponentSiteByViewInstanceId(ICoreApplicationPrivate *iface, UINT32 id, IInspectable **site)
{
    if (!site) return E_POINTER;
    memset(site, 0, sizeof(*site));
    FIXME("iface %p stub!\n", iface);
    return E_NOTIMPL;
}

static const ICoreApplicationPrivateVtbl core_private_vtbl =
{
    core_private_QueryInterface, core_private_AddRef, core_private_Release,
    core_private_GetIids, core_private_GetRuntimeClassName, core_private_GetTrustLevel,
    core_private_get_Context, core_private_get_PrivateProperties, core_private_GetWindowFromThreadId,
    core_private_GetViewFromThreadId, core_private_GetAppDisplayName,
    core_private_add_FinalUnhandledErrorDetected, core_private_remove_FinalUnhandledErrorDetected,
    core_private_GetDispatcherFromHwnd, core_private_IsMainWindowCreated, core_private_GetComponentSiteFromSiteId,
    core_private_GetCurrentView, core_private_GetHwndFromViewOnASTA, core_private_GetComponentSiteByViewInstanceId
};

static struct core_application core_application =
{
    {&factory_vtbl}, {&core_vtbl}, {&core_error_vtbl}, {&core_private_vtbl}, 1
};
IActivationFactory *core_application_factory = &core_application.IActivationFactory_iface;
