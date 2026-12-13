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

enum da_inner_iface
{
    DA_INNER_ACCESSIBLE,
    DA_INNER_ENUMVARIANT,
    DA_INNER_OLEWINDOW,
    DA_INNER_IDENTITY,
    DA_INNER_SERVICE,
    DA_INNER_COUNT,
};

static const IID *const da_inner_iid[DA_INNER_COUNT] =
{
    &IID_IAccessible,
    &IID_IEnumVARIANT,
    &IID_IOleWindow,
    &IID_IAccIdentity,
    &IID_IServiceProvider,
};

struct da_wrapper
{
    IAccessible IAccessible_iface;
    IOleWindow IOleWindow_iface;
    IEnumVARIANT IEnumVARIANT_iface;
    IAccIdentity IAccIdentity_iface;
    IServiceProvider IServiceProvider_iface;
    LONG ref;

    IUnknown *inner;
    IUnknown *inner_iface[DA_INNER_COUNT];
    LONG inner_queried;

    LONG fake_identity_checked;
    HWND fake_identity_hwnd;
    LONG annotation_checked;
    HWND hwnd;
};

C_ASSERT(DA_INNER_COUNT <= 32);

static const IAccessibleVtbl da_wrapper_vtbl;
static const IOleWindowVtbl da_wrapper_ow_vtbl;
static const IEnumVARIANTVtbl da_wrapper_enum_vtbl;
static const IAccIdentityVtbl da_wrapper_identity_vtbl;
static const IServiceProviderVtbl da_wrapper_sp_vtbl;

static HRESULT da_wrap(IUnknown *obj, HWND hwnd, IUnknown **wrapped);

static inline struct da_wrapper *impl_from_IAccessible(IAccessible *iface)
{
    return CONTAINING_RECORD(iface, struct da_wrapper, IAccessible_iface);
}

static inline struct da_wrapper *impl_from_IOleWindow(IOleWindow *iface)
{
    return CONTAINING_RECORD(iface, struct da_wrapper, IOleWindow_iface);
}

static inline struct da_wrapper *impl_from_IEnumVARIANT(IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, struct da_wrapper, IEnumVARIANT_iface);
}

static inline struct da_wrapper *impl_from_IAccIdentity(IAccIdentity *iface)
{
    return CONTAINING_RECORD(iface, struct da_wrapper, IAccIdentity_iface);
}

static inline struct da_wrapper *impl_from_IServiceProvider(IServiceProvider *iface)
{
    return CONTAINING_RECORD(iface, struct da_wrapper, IServiceProvider_iface);
}

static IUnknown *da_cached_inner(struct da_wrapper *wrapper, enum da_inner_iface idx)
{
    assert(idx < DA_INNER_COUNT);
    return InterlockedCompareExchangePointer((void **)&wrapper->inner_iface[idx], NULL, NULL);
}

/* The wrapped object is asked once for each interface the wrapper forwards to. */
static HRESULT da_get_inner(struct da_wrapper *wrapper, enum da_inner_iface idx, IUnknown **out)
{
    IUnknown *unk = NULL, *prev;
    HRESULT hr;

    assert(idx < DA_INNER_COUNT);
    assert(out);
    *out = da_cached_inner(wrapper, idx);
    if (*out)
        return S_OK;

    if (InterlockedCompareExchange(&wrapper->inner_queried, 0, 0) & (1 << idx))
        return E_NOINTERFACE;

    hr = IUnknown_QueryInterface(wrapper->inner, da_inner_iid[idx], (void **)&unk);
    if (SUCCEEDED(hr) && !unk)
        hr = E_FAIL;
    if (FAILED(hr))
    {
        InterlockedOr(&wrapper->inner_queried, 1 << idx);
        return hr;
    }

    prev = InterlockedCompareExchangePointer((void **)&wrapper->inner_iface[idx], unk, NULL);
    if (prev)
    {
        IUnknown_Release(unk);
        unk = prev;
    }
    InterlockedOr(&wrapper->inner_queried, 1 << idx);

    *out = unk;
    return S_OK;
}

static IAccessible *da_acc(struct da_wrapper *wrapper)
{
    IUnknown *unk;

    if (FAILED(da_get_inner(wrapper, DA_INNER_ACCESSIBLE, &unk)))
        return NULL;
    return (IAccessible *)unk;
}

static BOOL da_already_wrapped(IUnknown *obj)
{
    IServiceProvider *sp = NULL;
    IUnknown *unk = NULL;
    HRESULT hr;

    hr = IUnknown_QueryInterface(obj, &IID_IServiceProvider, (void **)&sp);
    if (hr != S_OK || !sp)
        return FALSE;

    hr = IServiceProvider_QueryService(sp, &SID_AccFromDAWrapper, &IID_IUnknown, (void **)&unk);
    IServiceProvider_Release(sp);
    if (hr != S_OK || !unk)
        return FALSE;

    IUnknown_Release(unk);
    return TRUE;
}

/* Objects handed out by a wrapped object are wrapped as well, unless they already are. */
static HRESULT da_wrap_returned(IUnknown *obj, HWND hwnd, IUnknown **wrapped)
{
    assert(obj);
    if (da_already_wrapped(obj))
    {
        IUnknown_AddRef(obj);
        *wrapped = obj;
        return S_OK;
    }

    return da_wrap(obj, hwnd, wrapped);
}

static void da_process_dispatch(IDispatch **disp, HWND hwnd)
{
    IDispatch *disp2 = NULL;
    IUnknown *wrapped;
    HRESULT hr;

    if (!disp || !*disp)
        return;

    if (FAILED(da_wrap_returned((IUnknown *)*disp, hwnd, &wrapped)))
        return;

    hr = IUnknown_QueryInterface(wrapped, &IID_IDispatch, (void **)&disp2);
    IUnknown_Release(wrapped);
    IDispatch_Release(*disp);
    *disp = SUCCEEDED(hr) ? disp2 : NULL;
}

static void da_process_variant(VARIANT *v, BOOL wrap_unknown, HWND hwnd)
{
    IUnknown *wrapped;

    if (!v)
        return;

    if (wrap_unknown && V_VT(v) == VT_UNKNOWN && V_UNKNOWN(v))
    {
        if (SUCCEEDED(da_wrap_returned(V_UNKNOWN(v), hwnd, &wrapped)))
        {
            IUnknown_Release(V_UNKNOWN(v));
            V_UNKNOWN(v) = wrapped;
        }
    }
    else if (V_VT(v) == VT_DISPATCH)
        da_process_dispatch(&V_DISPATCH(v), hwnd);
}

static BOOL da_decode_hwnd_identity(const BYTE *str, DWORD len, HWND *hwnd, DWORD *object_id, DWORD *child_id)
{
    const DWORD *key = (const DWORD *)str;

    if (len != 4 * sizeof(DWORD) || key[0] != ACC_HWND_IDENTITY_MARKER)
        return FALSE;

    *hwnd = LongToHandle((LONG)key[1]);
    *object_id = key[2];
    *child_id = key[3];
    return TRUE;
}

/* An object without an identity of its own takes the client identity of the window that is its parent. */
static HWND da_wrapper_fake_identity_hwnd(struct da_wrapper *wrapper)
{
    IAccIdentity *parent_identity = NULL;
    IServiceProvider *sp = NULL;
    IDispatch *parent = NULL;
    IAccessible *acc;
    DWORD len = 0, object_id, child_id;
    BYTE *str = NULL;
    HWND hwnd = NULL;
    HRESULT hr;

    if (!(acc = da_acc(wrapper)))
        return NULL;

    hr = IAccessible_get_accParent(acc, &parent);
    if (hr != S_OK || !parent)
        return NULL;
    da_process_dispatch(&parent, NULL);
    if (!parent)
        return NULL;

    hr = IDispatch_QueryInterface(parent, &IID_IServiceProvider, (void **)&sp);
    IDispatch_Release(parent);
    if (hr != S_OK || !sp)
        return NULL;

    hr = IServiceProvider_QueryService(sp, &SID_AccFromDAWrapper, &IID_IAccIdentity, (void **)&parent_identity);
    IServiceProvider_Release(sp);
    if (hr != S_OK || !parent_identity)
        return NULL;

    hr = IAccIdentity_GetIdentityString(parent_identity, CHILDID_SELF, &str, &len);
    IAccIdentity_Release(parent_identity);
    if (hr != S_OK || !str)
        return NULL;

    if (da_decode_hwnd_identity(str, len, &hwnd, &object_id, &child_id) &&
            (object_id != OBJID_WINDOW || child_id != CHILDID_SELF))
        hwnd = NULL;
    CoTaskMemFree(str);
    return hwnd;
}

static HRESULT WINAPI da_wrapper_QueryInterface(IAccessible *iface, REFIID riid, void **ppv)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IUnknown *unk;
    HRESULT hr;

    TRACE("%p, %s, %p\n", iface, debugstr_guid(riid), ppv);

    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown))
        *ppv = &wrapper->IAccessible_iface;
    else if (IsEqualIID(riid, &IID_IDispatch) || IsEqualIID(riid, &IID_IAccessible))
    {
        hr = da_get_inner(wrapper, DA_INNER_ACCESSIBLE, &unk);
        if (FAILED(hr))
            return hr;
        *ppv = &wrapper->IAccessible_iface;
    }
    else if (IsEqualIID(riid, &IID_IEnumVARIANT))
    {
        hr = da_get_inner(wrapper, DA_INNER_ENUMVARIANT, &unk);
        if (FAILED(hr))
            return hr;
        *ppv = &wrapper->IEnumVARIANT_iface;
    }
    else if (IsEqualIID(riid, &IID_IOleWindow))
    {
        hr = da_get_inner(wrapper, DA_INNER_OLEWINDOW, &unk);
        if (FAILED(hr))
            return hr;
        *ppv = &wrapper->IOleWindow_iface;
    }
    else if (IsEqualIID(riid, &IID_IAccIdentity))
    {
        hr = da_get_inner(wrapper, DA_INNER_IDENTITY, &unk);
        if (FAILED(hr) && hr != E_NOINTERFACE)
            return hr;
        if (FAILED(hr))
        {
            if (!InterlockedExchange(&wrapper->fake_identity_checked, TRUE))
                InterlockedExchangePointer((void **)&wrapper->fake_identity_hwnd,
                        da_wrapper_fake_identity_hwnd(wrapper));
            if (!InterlockedCompareExchangePointer((void **)&wrapper->fake_identity_hwnd, NULL, NULL))
                return E_NOINTERFACE;
        }
        *ppv = &wrapper->IAccIdentity_iface;
    }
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
    int i;

    TRACE("%p, refcount %lu\n", wrapper, ref);
    assert(ref != (ULONG)-1);
    if (!ref)
    {
        for (i = 0; i < DA_INNER_COUNT; i++)
        {
            if (wrapper->inner_iface[i])
                IUnknown_Release(wrapper->inner_iface[i]);
        }
        IUnknown_Release(wrapper->inner);
        free(wrapper);
    }

    return ref;
}

/* The first annotatable property read looks up the identity annotations are keyed on. */
static void da_wrapper_check_annotation(struct da_wrapper *wrapper)
{
    IAccIdentity *identity = NULL;

    if (InterlockedExchange(&wrapper->annotation_checked, TRUE))
        return;

    if (SUCCEEDED(IAccessible_QueryInterface(&wrapper->IAccessible_iface, &IID_IAccIdentity, (void **)&identity)))
    {
        /* FIXME: annotated property values are not looked up, the wrapped object answers every property */
        FIXME("Dynamic Annotation properties are not implemented\n");
        IAccIdentity_Release(identity);
    }
}

static void da_wrapper_check_child_annotation(struct da_wrapper *wrapper, VARIANT *child_id)
{
    if (V_VT(child_id) == VT_I4)
        da_wrapper_check_annotation(wrapper);
}

static HRESULT WINAPI da_wrapper_GetTypeInfoCount(IAccessible *iface, UINT *count)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    return acc ? IAccessible_GetTypeInfoCount(acc, count) : E_NOINTERFACE;
}

static HRESULT WINAPI da_wrapper_GetTypeInfo(IAccessible *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    return acc ? IAccessible_GetTypeInfo(acc, index, lcid, info) : E_NOINTERFACE;
}

static HRESULT WINAPI da_wrapper_GetIDsOfNames(IAccessible *iface, REFIID riid, LPOLESTR *names, UINT count,
        LCID lcid, DISPID *dispids)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    return acc ? IAccessible_GetIDsOfNames(acc, riid, names, count, lcid, dispids) : E_NOINTERFACE;
}

static HRESULT WINAPI da_wrapper_Invoke(IAccessible *iface, DISPID dispid, REFIID riid, LCID lcid, WORD flags,
        DISPPARAMS *params, VARIANT *result, EXCEPINFO *excep_info, UINT *arg_err)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    return acc ? IAccessible_Invoke(acc, dispid, riid, lcid, flags, params, result, excep_info, arg_err) : E_NOINTERFACE;
}

static HRESULT WINAPI da_wrapper_get_accParent(IAccessible *iface, IDispatch **parent)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);
    HRESULT hr;

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_annotation(wrapper);
    hr = IAccessible_get_accParent(acc, parent);
    if (hr == S_OK)
        da_process_dispatch(parent, NULL);
    return hr;
}

static HRESULT WINAPI da_wrapper_get_accChildCount(IAccessible *iface, LONG *count)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    return acc ? IAccessible_get_accChildCount(acc, count) : E_NOINTERFACE;
}

static HRESULT WINAPI da_wrapper_get_accChild(IAccessible *iface, VARIANT child_id, IDispatch **child)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));
    HRESULT hr;

    if (!acc)
        return E_NOINTERFACE;

    hr = IAccessible_get_accChild(acc, child_id, child);
    if (hr == S_OK && child)
        da_process_dispatch(child, impl_from_IAccessible(iface)->hwnd);
    return hr;
}

static HRESULT WINAPI da_wrapper_get_accName(IAccessible *iface, VARIANT child_id, BSTR *name)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_child_annotation(wrapper, &child_id);
    return IAccessible_get_accName(acc, child_id, name);
}

static HRESULT WINAPI da_wrapper_get_accValue(IAccessible *iface, VARIANT child_id, BSTR *value)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_child_annotation(wrapper, &child_id);
    return IAccessible_get_accValue(acc, child_id, value);
}

static HRESULT WINAPI da_wrapper_get_accDescription(IAccessible *iface, VARIANT child_id, BSTR *description)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_child_annotation(wrapper, &child_id);
    return IAccessible_get_accDescription(acc, child_id, description);
}

static HRESULT WINAPI da_wrapper_get_accRole(IAccessible *iface, VARIANT child_id, VARIANT *role)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_child_annotation(wrapper, &child_id);
    return IAccessible_get_accRole(acc, child_id, role);
}

static HRESULT WINAPI da_wrapper_get_accState(IAccessible *iface, VARIANT child_id, VARIANT *state)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_child_annotation(wrapper, &child_id);
    return IAccessible_get_accState(acc, child_id, state);
}

static HRESULT WINAPI da_wrapper_get_accHelp(IAccessible *iface, VARIANT child_id, BSTR *help)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_child_annotation(wrapper, &child_id);
    return IAccessible_get_accHelp(acc, child_id, help);
}

static HRESULT WINAPI da_wrapper_get_accHelpTopic(IAccessible *iface, BSTR *help_file, VARIANT child_id,
        LONG *topic_id)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    return acc ? IAccessible_get_accHelpTopic(acc, help_file, child_id, topic_id) : E_NOINTERFACE;
}

static HRESULT WINAPI da_wrapper_get_accKeyboardShortcut(IAccessible *iface, VARIANT child_id, BSTR *shortcut)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_child_annotation(wrapper, &child_id);
    return IAccessible_get_accKeyboardShortcut(acc, child_id, shortcut);
}

static HRESULT WINAPI da_wrapper_get_accFocus(IAccessible *iface, VARIANT *focus)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);
    HRESULT hr;

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_annotation(wrapper);
    hr = IAccessible_get_accFocus(acc, focus);
    if (hr == S_OK)
        da_process_variant(focus, FALSE, wrapper->hwnd);
    return hr;
}

static HRESULT WINAPI da_wrapper_get_accSelection(IAccessible *iface, VARIANT *selection)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);
    HRESULT hr;

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_annotation(wrapper);
    hr = IAccessible_get_accSelection(acc, selection);
    if (hr == S_OK)
        da_process_variant(selection, TRUE, wrapper->hwnd);
    return hr;
}

static HRESULT WINAPI da_wrapper_get_accDefaultAction(IAccessible *iface, VARIANT child_id, BSTR *action)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);

    if (!acc)
        return E_NOINTERFACE;

    da_wrapper_check_child_annotation(wrapper, &child_id);
    return IAccessible_get_accDefaultAction(acc, child_id, action);
}

static HRESULT WINAPI da_wrapper_accSelect(IAccessible *iface, LONG flags, VARIANT child_id)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    return acc ? IAccessible_accSelect(acc, flags, child_id) : E_NOINTERFACE;
}

static HRESULT WINAPI da_wrapper_accLocation(IAccessible *iface, LONG *left, LONG *top, LONG *width, LONG *height,
        VARIANT child_id)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    /* TODO: the location of a top-level window object is not corrected for its window */
    return acc ? IAccessible_accLocation(acc, left, top, width, height, child_id) : E_NOINTERFACE;
}

static HRESULT WINAPI da_wrapper_accNavigate(IAccessible *iface, LONG dir, VARIANT start, VARIANT *end)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);
    HRESULT hr;

    if (!acc)
        return E_NOINTERFACE;

    /* The private window query of WindowFromAccessibleObject is answered with the window the object came from. */
    if (dir == NAVDIR_INTERNAL_HWND)
    {
        V_VT(end) = VT_I4;
        V_I4(end) = HandleToLong(wrapper->hwnd);
        return S_OK;
    }

    if (dir >= NAVDIR_UP && dir <= NAVDIR_LASTCHILD)
        da_wrapper_check_child_annotation(wrapper, &start);
    hr = IAccessible_accNavigate(acc, dir, start, end);
    if (hr == S_OK)
        da_process_variant(end, FALSE, wrapper->hwnd);
    return hr;
}

static HRESULT WINAPI da_wrapper_accHitTest(IAccessible *iface, LONG left, LONG top, VARIANT *child_id)
{
    struct da_wrapper *wrapper = impl_from_IAccessible(iface);
    IAccessible *acc = da_acc(wrapper);
    HRESULT hr;

    if (!acc)
        return E_NOINTERFACE;

    hr = IAccessible_accHitTest(acc, left, top, child_id);
    if (hr == S_OK)
        da_process_variant(child_id, FALSE, wrapper->hwnd);
    return hr;
}

static HRESULT WINAPI da_wrapper_accDoDefaultAction(IAccessible *iface, VARIANT child_id)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    return acc ? IAccessible_accDoDefaultAction(acc, child_id) : E_NOINTERFACE;
}

static HRESULT WINAPI da_wrapper_put_accName(IAccessible *iface, VARIANT child_id, BSTR name)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    return acc ? IAccessible_put_accName(acc, child_id, name) : E_NOINTERFACE;
}

static HRESULT WINAPI da_wrapper_put_accValue(IAccessible *iface, VARIANT child_id, BSTR value)
{
    IAccessible *acc = da_acc(impl_from_IAccessible(iface));

    return acc ? IAccessible_put_accValue(acc, child_id, value) : E_NOINTERFACE;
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

static HRESULT WINAPI da_wrapper_ow_QueryInterface(IOleWindow *iface, REFIID riid, void **ppv)
{
    return da_wrapper_QueryInterface(&impl_from_IOleWindow(iface)->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI da_wrapper_ow_AddRef(IOleWindow *iface)
{
    return da_wrapper_AddRef(&impl_from_IOleWindow(iface)->IAccessible_iface);
}

static ULONG WINAPI da_wrapper_ow_Release(IOleWindow *iface)
{
    return da_wrapper_Release(&impl_from_IOleWindow(iface)->IAccessible_iface);
}

static HRESULT WINAPI da_wrapper_ow_GetWindow(IOleWindow *iface, HWND *hwnd)
{
    IUnknown *ow = da_cached_inner(impl_from_IOleWindow(iface), DA_INNER_OLEWINDOW);

    assert(ow);
    return IOleWindow_GetWindow((IOleWindow *)ow, hwnd);
}

static HRESULT WINAPI da_wrapper_ow_ContextSensitiveHelp(IOleWindow *iface, BOOL enter_mode)
{
    IUnknown *ow = da_cached_inner(impl_from_IOleWindow(iface), DA_INNER_OLEWINDOW);

    assert(ow);
    return IOleWindow_ContextSensitiveHelp((IOleWindow *)ow, enter_mode);
}

static const IOleWindowVtbl da_wrapper_ow_vtbl =
{
    da_wrapper_ow_QueryInterface,
    da_wrapper_ow_AddRef,
    da_wrapper_ow_Release,
    da_wrapper_ow_GetWindow,
    da_wrapper_ow_ContextSensitiveHelp,
};

static HRESULT WINAPI da_wrapper_enum_QueryInterface(IEnumVARIANT *iface, REFIID riid, void **ppv)
{
    return da_wrapper_QueryInterface(&impl_from_IEnumVARIANT(iface)->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI da_wrapper_enum_AddRef(IEnumVARIANT *iface)
{
    return da_wrapper_AddRef(&impl_from_IEnumVARIANT(iface)->IAccessible_iface);
}

static ULONG WINAPI da_wrapper_enum_Release(IEnumVARIANT *iface)
{
    return da_wrapper_Release(&impl_from_IEnumVARIANT(iface)->IAccessible_iface);
}

static HRESULT WINAPI da_wrapper_enum_Next(IEnumVARIANT *iface, ULONG count, VARIANT *v, ULONG *fetched)
{
    IUnknown *enum_var = da_cached_inner(impl_from_IEnumVARIANT(iface), DA_INNER_ENUMVARIANT);
    ULONG i;
    HRESULT hr;

    assert(enum_var);
    hr = IEnumVARIANT_Next((IEnumVARIANT *)enum_var, count, v, fetched);
    if (hr != S_OK || !v || !fetched)
        return hr;

    for (i = 0; i < *fetched; i++)
    {
        if (V_VT(&v[i]) != VT_DISPATCH)
            continue;

        da_process_dispatch(&V_DISPATCH(&v[i]), impl_from_IEnumVARIANT(iface)->hwnd);
        if (V_DISPATCH(&v[i]))
            continue;

        for (i = 0; i < *fetched; i++)
            VariantClear(&v[i]);
        *fetched = 0;
        break;
    }

    return S_OK;
}

static HRESULT WINAPI da_wrapper_enum_Skip(IEnumVARIANT *iface, ULONG count)
{
    IUnknown *enum_var = da_cached_inner(impl_from_IEnumVARIANT(iface), DA_INNER_ENUMVARIANT);

    assert(enum_var);
    return IEnumVARIANT_Skip((IEnumVARIANT *)enum_var, count);
}

static HRESULT WINAPI da_wrapper_enum_Reset(IEnumVARIANT *iface)
{
    IUnknown *enum_var = da_cached_inner(impl_from_IEnumVARIANT(iface), DA_INNER_ENUMVARIANT);

    assert(enum_var);
    return IEnumVARIANT_Reset((IEnumVARIANT *)enum_var);
}

static HRESULT WINAPI da_wrapper_enum_Clone(IEnumVARIANT *iface, IEnumVARIANT **out)
{
    IUnknown *enum_var = da_cached_inner(impl_from_IEnumVARIANT(iface), DA_INNER_ENUMVARIANT);
    IEnumVARIANT *clone = NULL;
    IUnknown *wrapped;
    HRESULT hr;

    assert(enum_var);
    hr = IEnumVARIANT_Clone((IEnumVARIANT *)enum_var, out);
    if (hr != S_OK || !out || !*out)
        return hr;

    hr = da_wrap_returned((IUnknown *)*out, impl_from_IEnumVARIANT(iface)->hwnd, &wrapped);
    if (FAILED(hr))
        return hr;

    hr = IUnknown_QueryInterface(wrapped, &IID_IEnumVARIANT, (void **)&clone);
    IUnknown_Release(wrapped);
    IEnumVARIANT_Release(*out);
    *out = clone;
    return FAILED(hr) ? hr : S_OK;
}

static const IEnumVARIANTVtbl da_wrapper_enum_vtbl =
{
    da_wrapper_enum_QueryInterface,
    da_wrapper_enum_AddRef,
    da_wrapper_enum_Release,
    da_wrapper_enum_Next,
    da_wrapper_enum_Skip,
    da_wrapper_enum_Reset,
    da_wrapper_enum_Clone,
};

static HRESULT WINAPI da_wrapper_identity_QueryInterface(IAccIdentity *iface, REFIID riid, void **ppv)
{
    return da_wrapper_QueryInterface(&impl_from_IAccIdentity(iface)->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI da_wrapper_identity_AddRef(IAccIdentity *iface)
{
    return da_wrapper_AddRef(&impl_from_IAccIdentity(iface)->IAccessible_iface);
}

static ULONG WINAPI da_wrapper_identity_Release(IAccIdentity *iface)
{
    return da_wrapper_Release(&impl_from_IAccIdentity(iface)->IAccessible_iface);
}

static HRESULT WINAPI da_wrapper_identity_GetIdentityString(IAccIdentity *iface, DWORD child_id,
        BYTE **str, DWORD *len)
{
    struct da_wrapper *wrapper = impl_from_IAccIdentity(iface);
    IUnknown *identity;
    HWND hwnd;

    *str = NULL;
    *len = 0;
    if (!InterlockedCompareExchange(&wrapper->fake_identity_checked, 0, 0))
    {
        identity = da_cached_inner(wrapper, DA_INNER_IDENTITY);
        assert(identity);
        return IAccIdentity_GetIdentityString((IAccIdentity *)identity, child_id, str, len);
    }

    hwnd = InterlockedCompareExchangePointer((void **)&wrapper->fake_identity_hwnd, NULL, NULL);
    if (!hwnd)
        return E_FAIL;

    return acc_compose_hwnd_identity(hwnd, OBJID_CLIENT, child_id, str, len);
}

static const IAccIdentityVtbl da_wrapper_identity_vtbl =
{
    da_wrapper_identity_QueryInterface,
    da_wrapper_identity_AddRef,
    da_wrapper_identity_Release,
    da_wrapper_identity_GetIdentityString,
};

static HRESULT WINAPI da_wrapper_sp_QueryInterface(IServiceProvider *iface, REFIID riid, void **ppv)
{
    return da_wrapper_QueryInterface(&impl_from_IServiceProvider(iface)->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI da_wrapper_sp_AddRef(IServiceProvider *iface)
{
    return da_wrapper_AddRef(&impl_from_IServiceProvider(iface)->IAccessible_iface);
}

static ULONG WINAPI da_wrapper_sp_Release(IServiceProvider *iface)
{
    return da_wrapper_Release(&impl_from_IServiceProvider(iface)->IAccessible_iface);
}

static HRESULT WINAPI da_wrapper_sp_QueryService(IServiceProvider *iface, REFGUID service, REFIID riid, void **ppv)
{
    struct da_wrapper *wrapper = impl_from_IServiceProvider(iface);
    IUnknown *sp;

    TRACE("%p, %s, %s, %p\n", iface, debugstr_guid(service), debugstr_guid(riid), ppv);

    if (IsEqualGUID(service, &SID_AccFromDAWrapper))
        return IUnknown_QueryInterface(wrapper->inner, riid, ppv);

    if (FAILED(da_get_inner(wrapper, DA_INNER_SERVICE, &sp)))
        return E_INVALIDARG;

    return IServiceProvider_QueryService((IServiceProvider *)sp, service, riid, ppv);
}

static const IServiceProviderVtbl da_wrapper_sp_vtbl =
{
    da_wrapper_sp_QueryInterface,
    da_wrapper_sp_AddRef,
    da_wrapper_sp_Release,
    da_wrapper_sp_QueryService,
};

static HRESULT da_wrap(IUnknown *obj, HWND hwnd, IUnknown **wrapped)
{
    struct da_wrapper *wrapper;

    assert(obj);
    assert(wrapped);
    *wrapped = NULL;
    if (!(wrapper = calloc(1, sizeof(*wrapper))))
        return E_OUTOFMEMORY;

    wrapper->IAccessible_iface.lpVtbl = &da_wrapper_vtbl;
    wrapper->IOleWindow_iface.lpVtbl = &da_wrapper_ow_vtbl;
    wrapper->IEnumVARIANT_iface.lpVtbl = &da_wrapper_enum_vtbl;
    wrapper->IAccIdentity_iface.lpVtbl = &da_wrapper_identity_vtbl;
    wrapper->IServiceProvider_iface.lpVtbl = &da_wrapper_sp_vtbl;
    wrapper->ref = 1;
    wrapper->inner = obj;
    wrapper->hwnd = hwnd;
    IUnknown_AddRef(obj);

    *wrapped = (IUnknown *)&wrapper->IAccessible_iface;
    return S_OK;
}

HRESULT da_wrap_object(HWND hwnd, REFIID riid, void **obj)
{
    IAccessible *acc = NULL;
    IUnknown *wrapped;
    HRESULT hr;

    assert(obj);
    assert(*obj);
    hr = IUnknown_QueryInterface((IUnknown *)*obj, &IID_IAccessible, (void **)&acc);
    if (hr != S_OK || !acc)
        return S_OK;

    if (da_already_wrapped((IUnknown *)acc))
    {
        IAccessible_Release(acc);
        return S_OK;
    }

    hr = da_wrap((IUnknown *)acc, hwnd, &wrapped);
    IAccessible_Release(acc);
    if (FAILED(hr))
        return hr;

    IUnknown_Release((IUnknown *)*obj);
    *obj = NULL;
    hr = IUnknown_QueryInterface(wrapped, riid, obj);
    IUnknown_Release(wrapped);
    return hr;
}
