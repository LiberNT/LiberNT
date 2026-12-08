/*
 * PROJECT:     LiberNT Active Accessibility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Dynamic Annotation wrapper around the accessible objects handed out by oleacc
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS

#include <assert.h>
#include <stdlib.h>

#include "oleacc_private.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oleacc);

DEFINE_GUID(SID_AccFromDAWrapper, 0x33f139ee, 0xe509, 0x47f7, 0xbf,0x39, 0x83,0x76,0x44,0xf7,0x45,0x76);

struct da_wrapper
{
    IAccessible IAccessible_iface;
    IServiceProvider IServiceProvider_iface;
    LONG ref;

    IAccessible *acc;
    LONG annotation_checked;
};

static inline struct da_wrapper *impl_from_IAccessible(IAccessible *iface)
{
    return CONTAINING_RECORD(iface, struct da_wrapper, IAccessible_iface);
}

static inline struct da_wrapper *impl_from_IServiceProvider(IServiceProvider *iface)
{
    return CONTAINING_RECORD(iface, struct da_wrapper, IServiceProvider_iface);
}

/* Annotations are keyed on the identity of the wrapped object, or of its parent when it has none. */
static void da_wrapper_check_annotation(struct da_wrapper *wrapper)
{
    IAccIdentity *identity = NULL;
    IDispatch *parent = NULL;
    HRESULT hr;

    if (InterlockedExchange(&wrapper->annotation_checked, TRUE))
        return;

    hr = IAccessible_QueryInterface(wrapper->acc, &IID_IAccIdentity, (void **)&identity);
    if (FAILED(hr))
    {
        identity = NULL;
        hr = IAccessible_get_accParent(wrapper->acc, &parent);
        if (SUCCEEDED(hr) && parent)
        {
            hr = IDispatch_QueryInterface(parent, &IID_IAccIdentity, (void **)&identity);
            if (FAILED(hr))
                identity = NULL;
            IDispatch_Release(parent);
        }
    }

    if (identity)
    {
        /* FIXME: annotated property values are not looked up, the wrapped object answers every property */
        FIXME("Dynamic Annotation properties are not implemented\n");
        IAccIdentity_Release(identity);
    }
}

static HRESULT WINAPI da_wrapper_QueryInterface(IAccessible *iface, REFIID riid, void **ppv)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    TRACE("%p, %s, %p\n", iface, debugstr_guid(riid), ppv);

    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDispatch) || IsEqualIID(riid, &IID_IAccessible))
        *ppv = &wrapper->IAccessible_iface;
    else if (IsEqualIID(riid, &IID_IServiceProvider))
        *ppv = &wrapper->IServiceProvider_iface;
    else
        return E_NOINTERFACE;

    IUnknown_AddRef((IUnknown *)*ppv);
    return S_OK;
}

static ULONG WINAPI da_wrapper_AddRef(IAccessible *iface)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    ULONG ref = InterlockedIncrement(&wrapper->ref);

    TRACE("%p, refcount %lu\n", wrapper, ref);
    assert(ref > 1);
    return ref;
}

static ULONG WINAPI da_wrapper_Release(IAccessible *iface)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    ULONG ref = InterlockedDecrement(&wrapper->ref);

    TRACE("%p, refcount %lu\n", wrapper, ref);
    assert(ref != (ULONG)-1);
    if (!ref)
    {
        IAccessible_Release(wrapper->acc);
        free(wrapper);
    }

    return ref;
}

static HRESULT WINAPI da_wrapper_GetTypeInfoCount(IAccessible *iface, UINT *count)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_GetTypeInfoCount(wrapper->acc, count);
}

static HRESULT WINAPI da_wrapper_GetTypeInfo(IAccessible *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_GetTypeInfo(wrapper->acc, index, lcid, info);
}

static HRESULT WINAPI da_wrapper_GetIDsOfNames(IAccessible *iface, REFIID riid, LPOLESTR *names, UINT count,
        LCID lcid, DISPID *dispids)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_GetIDsOfNames(wrapper->acc, riid, names, count, lcid, dispids);
}

static HRESULT WINAPI da_wrapper_Invoke(IAccessible *iface, DISPID dispid, REFIID riid, LCID lcid, WORD flags,
        DISPPARAMS *params, VARIANT *result, EXCEPINFO *excep_info, UINT *arg_err)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_Invoke(wrapper->acc, dispid, riid, lcid, flags, params, result, excep_info, arg_err);
}

static HRESULT WINAPI da_wrapper_get_accParent(IAccessible *iface, IDispatch **parent)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_get_accParent(wrapper->acc, parent);
}

static HRESULT WINAPI da_wrapper_get_accChildCount(IAccessible *iface, LONG *count)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_get_accChildCount(wrapper->acc, count);
}

static HRESULT WINAPI da_wrapper_get_accChild(IAccessible *iface, VARIANT child_id, IDispatch **child)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_get_accChild(wrapper->acc, child_id, child);
}

static HRESULT WINAPI da_wrapper_get_accName(IAccessible *iface, VARIANT child_id, BSTR *name)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    da_wrapper_check_annotation(wrapper);
    return IAccessible_get_accName(wrapper->acc, child_id, name);
}

static HRESULT WINAPI da_wrapper_get_accValue(IAccessible *iface, VARIANT child_id, BSTR *value)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    da_wrapper_check_annotation(wrapper);
    return IAccessible_get_accValue(wrapper->acc, child_id, value);
}

static HRESULT WINAPI da_wrapper_get_accDescription(IAccessible *iface, VARIANT child_id, BSTR *description)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    da_wrapper_check_annotation(wrapper);
    return IAccessible_get_accDescription(wrapper->acc, child_id, description);
}

static HRESULT WINAPI da_wrapper_get_accRole(IAccessible *iface, VARIANT child_id, VARIANT *role)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    da_wrapper_check_annotation(wrapper);
    return IAccessible_get_accRole(wrapper->acc, child_id, role);
}

static HRESULT WINAPI da_wrapper_get_accState(IAccessible *iface, VARIANT child_id, VARIANT *state)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    da_wrapper_check_annotation(wrapper);
    return IAccessible_get_accState(wrapper->acc, child_id, state);
}

static HRESULT WINAPI da_wrapper_get_accHelp(IAccessible *iface, VARIANT child_id, BSTR *help)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    da_wrapper_check_annotation(wrapper);
    return IAccessible_get_accHelp(wrapper->acc, child_id, help);
}

static HRESULT WINAPI da_wrapper_get_accHelpTopic(IAccessible *iface, BSTR *help_file, VARIANT child_id,
        LONG *topic_id)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    da_wrapper_check_annotation(wrapper);
    return IAccessible_get_accHelpTopic(wrapper->acc, help_file, child_id, topic_id);
}

static HRESULT WINAPI da_wrapper_get_accKeyboardShortcut(IAccessible *iface, VARIANT child_id, BSTR *shortcut)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    da_wrapper_check_annotation(wrapper);
    return IAccessible_get_accKeyboardShortcut(wrapper->acc, child_id, shortcut);
}

static HRESULT WINAPI da_wrapper_get_accFocus(IAccessible *iface, VARIANT *focus)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_get_accFocus(wrapper->acc, focus);
}

static HRESULT WINAPI da_wrapper_get_accSelection(IAccessible *iface, VARIANT *selection)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_get_accSelection(wrapper->acc, selection);
}

static HRESULT WINAPI da_wrapper_get_accDefaultAction(IAccessible *iface, VARIANT child_id, BSTR *action)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    da_wrapper_check_annotation(wrapper);
    return IAccessible_get_accDefaultAction(wrapper->acc, child_id, action);
}

static HRESULT WINAPI da_wrapper_accSelect(IAccessible *iface, LONG flags, VARIANT child_id)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_accSelect(wrapper->acc, flags, child_id);
}

static HRESULT WINAPI da_wrapper_accLocation(IAccessible *iface, LONG *left, LONG *top, LONG *width, LONG *height,
        VARIANT child_id)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_accLocation(wrapper->acc, left, top, width, height, child_id);
}

static HRESULT WINAPI da_wrapper_accNavigate(IAccessible *iface, LONG dir, VARIANT start, VARIANT *end)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_accNavigate(wrapper->acc, dir, start, end);
}

static HRESULT WINAPI da_wrapper_accHitTest(IAccessible *iface, LONG left, LONG top, VARIANT *child_id)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_accHitTest(wrapper->acc, left, top, child_id);
}

static HRESULT WINAPI da_wrapper_accDoDefaultAction(IAccessible *iface, VARIANT child_id)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_accDoDefaultAction(wrapper->acc, child_id);
}

static HRESULT WINAPI da_wrapper_put_accName(IAccessible *iface, VARIANT child_id, BSTR name)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_put_accName(wrapper->acc, child_id, name);
}

static HRESULT WINAPI da_wrapper_put_accValue(IAccessible *iface, VARIANT child_id, BSTR value)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);

    return IAccessible_put_accValue(wrapper->acc, child_id, value);
}

static const IAccessibleVtbl da_wrapper_vtbl =
{
    da_wrapper_QueryInterface,
    da_wrapper_AddRef,
    da_wrapper_Release,
    da_wrapper_GetTypeInfoCount,
    da_wrapper_GetTypeInfo,
    da_wrapper_GetIDsOfNames,
    da_wrapper_Invoke,
    da_wrapper_get_accParent,
    da_wrapper_get_accChildCount,
    da_wrapper_get_accChild,
    da_wrapper_get_accName,
    da_wrapper_get_accValue,
    da_wrapper_get_accDescription,
    da_wrapper_get_accRole,
    da_wrapper_get_accState,
    da_wrapper_get_accHelp,
    da_wrapper_get_accHelpTopic,
    da_wrapper_get_accKeyboardShortcut,
    da_wrapper_get_accFocus,
    da_wrapper_get_accSelection,
    da_wrapper_get_accDefaultAction,
    da_wrapper_accSelect,
    da_wrapper_accLocation,
    da_wrapper_accNavigate,
    da_wrapper_accHitTest,
    da_wrapper_accDoDefaultAction,
    da_wrapper_put_accName,
    da_wrapper_put_accValue,
};

static HRESULT WINAPI da_wrapper_sp_QueryInterface(IServiceProvider *iface, REFIID riid, void **ppv)
{
    struct da_wrapper *wrapper = impl_from_IServiceProvider(iface);

    return IAccessible_QueryInterface(&wrapper->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI da_wrapper_sp_AddRef(IServiceProvider *iface)
{
    struct da_wrapper *wrapper = impl_from_IServiceProvider(iface);

    return IAccessible_AddRef(&wrapper->IAccessible_iface);
}

static ULONG WINAPI da_wrapper_sp_Release(IServiceProvider *iface)
{
    struct da_wrapper *wrapper = impl_from_IServiceProvider(iface);

    return IAccessible_Release(&wrapper->IAccessible_iface);
}

static HRESULT WINAPI da_wrapper_sp_QueryService(IServiceProvider *iface, REFGUID service, REFIID riid, void **ppv)
{
    struct da_wrapper *wrapper = impl_from_IServiceProvider(iface);
    IServiceProvider *sp;
    HRESULT hr;

    TRACE("%p, %s, %s, %p\n", iface, debugstr_guid(service), debugstr_guid(riid), ppv);

    *ppv = NULL;
    if (IsEqualGUID(service, &SID_AccFromDAWrapper))
        return IAccessible_QueryInterface(wrapper->acc, riid, ppv);

    hr = IAccessible_QueryInterface(wrapper->acc, &IID_IServiceProvider, (void **)&sp);
    if (FAILED(hr))
        return E_NOINTERFACE;

    hr = IServiceProvider_QueryService(sp, service, riid, ppv);
    IServiceProvider_Release(sp);
    return hr;
}

static const IServiceProviderVtbl da_wrapper_sp_vtbl =
{
    da_wrapper_sp_QueryInterface,
    da_wrapper_sp_AddRef,
    da_wrapper_sp_Release,
    da_wrapper_sp_QueryService,
};

BOOL da_is_wrapper(IAccessible *acc)
{
    return acc->lpVtbl == &da_wrapper_vtbl;
}

HRESULT da_wrap_object(REFIID riid, void **obj)
{
    struct da_wrapper *wrapper;
    IAccessible *acc;
    HRESULT hr;

    assert(obj);
    assert(*obj);
    if (!IsEqualIID(riid, &IID_IAccessible) && !IsEqualIID(riid, &IID_IDispatch) && !IsEqualIID(riid, &IID_IUnknown))
        return S_OK;

    hr = IUnknown_QueryInterface((IUnknown *)*obj, &IID_IAccessible, (void **)&acc);
    if (FAILED(hr))
        return S_OK;

    if (da_is_wrapper(acc))
    {
        IAccessible_Release(acc);
        return S_OK;
    }

    if (!(wrapper = calloc(1, sizeof(*wrapper))))
    {
        IAccessible_Release(acc);
        return E_OUTOFMEMORY;
    }

    wrapper->IAccessible_iface.lpVtbl = &da_wrapper_vtbl;
    wrapper->IServiceProvider_iface.lpVtbl = &da_wrapper_sp_vtbl;
    wrapper->ref = 1;
    wrapper->acc = acc;

    IUnknown_Release((IUnknown *)*obj);
    *obj = &wrapper->IAccessible_iface;
    return S_OK;
}
