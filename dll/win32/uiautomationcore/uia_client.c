/*
 * Copyright 2022 Connor McAdams for CodeWeavers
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

#include "uia_private.h"
#include "resource.h"
#ifdef __LIBERNT__
#include "libloaderapi.h"
#include <limits.h>
#endif

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(uiautomation);

static const struct UiaCondition UiaFalseCondition = { ConditionType_False };
#ifdef __LIBERNT__
static const struct UiaCondition UiaTrueCondition = { ConditionType_True };
#endif

struct uia_node_entry {
    HUIANODE node;
    int depth;
};

struct uia_node_array {
    struct uia_node_entry *nodes;
    int node_count;
    SIZE_T node_arr_size;
};

static void clear_node_array(struct uia_node_array *nodes)
{
    if (nodes->nodes)
    {
        int i;

        for (i = 0; i < nodes->node_count; i++)
            UiaNodeRelease(nodes->nodes[i].node);

        free(nodes->nodes);
    }

    memset(nodes, 0, sizeof(*nodes));
}

static HRESULT add_node_to_node_array(struct uia_node_array *out_nodes, HUIANODE node, int depth)
{
    if (!uia_array_reserve((void **)&out_nodes->nodes, &out_nodes->node_arr_size, out_nodes->node_count + 1,
                sizeof(*out_nodes->nodes)))
        return E_OUTOFMEMORY;

    IWineUiaNode_AddRef((IWineUiaNode *)node);
    out_nodes->nodes[out_nodes->node_count].node = node;
    out_nodes->nodes[out_nodes->node_count].depth = depth;
    out_nodes->node_count++;

    return S_OK;
}

static void clear_uia_node_ptr_safearray(SAFEARRAY *sa, LONG elems)
{
    HUIANODE node;
    HRESULT hr;
    LONG i;

    for (i = 0; i < elems; i++)
    {
        hr = SafeArrayGetElement(sa, &i, &node);
        if (FAILED(hr))
            break;
        UiaNodeRelease(node);
    }
}

static HRESULT uia_get_provider_array_element(SAFEARRAY *array, LONG index, VARTYPE type, VARIANT *element)
{
    HRESULT hr;

    VariantInit(element);
    if (type == VT_VARIANT)
    {
        hr = SafeArrayGetElement(array, &index, element);
        if (SUCCEEDED(hr) && V_VT(element) != VT_UNKNOWN && V_VT(element) != VT_DISPATCH)
            return E_INVALIDARG;
        return hr;
    }

    V_VT(element) = type;
    V_UNKNOWN(element) = NULL;
    return SafeArrayGetElement(array, &index, &V_UNKNOWN(element));
}

HRESULT uia_node_from_provider_array_element(SAFEARRAY *selection, LONG index, VARTYPE type, HUIANODE *node)
{
    IRawElementProviderSimple *raw;
    IUnknown *value;
    VARIANT element;
    HRESULT hr;

    hr = uia_get_provider_array_element(selection, index, type, &element);
    if (SUCCEEDED(hr))
    {
        value = V_UNKNOWN(&element);
        hr = value ? IUnknown_QueryInterface(value, &IID_IRawElementProviderSimple, (void **)&raw) : E_INVALIDARG;
        if (SUCCEEDED(hr))
        {
            hr = UiaNodeFromProvider(raw, node);
            IRawElementProviderSimple_Release(raw);
        }
    }
    VariantClear(&element);
    return hr;
}

static void create_uia_node_safearray(SAFEARRAY *selection, VARIANT *out)
{
    LONG i, lower, count;
    HUIANODE node;
    SAFEARRAY *array;
    VARTYPE type;
    HRESULT hr = S_OK;

    if (FAILED(SafeArrayGetVartype(selection, &type)) ||
            (type != VT_UNKNOWN && type != VT_DISPATCH && type != VT_VARIANT) ||
            FAILED(get_safearray_bounds(selection, &lower, &count)))
        return;

    if (!(array = SafeArrayCreateVector(VT_UINT_PTR, 0, count)))
        return;

    for (i = 0; i < count; i++)
    {
        hr = uia_node_from_provider_array_element(selection, lower + i, type, &node);
        if (FAILED(hr))
            break;
        hr = SafeArrayPutElement(array, &i, &node);
        if (FAILED(hr))
        {
            UiaNodeRelease(node);
            break;
        }
    }

    if (FAILED(hr))
    {
        clear_uia_node_ptr_safearray(array, i);
        SafeArrayDestroy(array);
        return;
    }

    V_VT(out) = VT_UINT_PTR | VT_ARRAY;
    V_ARRAY(out) = array;
}

/* Convert a VT_UINT_PTR SAFEARRAY to VT_UNKNOWN. */
static void uia_node_ptr_to_unk_safearray(VARIANT *in)
{
    SAFEARRAY *sa = NULL;
    LONG ubound, i;
    HUIANODE node;
    HRESULT hr;

    hr = SafeArrayGetUBound(V_ARRAY(in), 1, &ubound);
    if (FAILED(hr))
        goto exit;

    if (!(sa = SafeArrayCreateVector(VT_UNKNOWN, 0, ubound + 1)))
    {
        hr = E_FAIL;
        goto exit;
    }

    for (i = 0; i < (ubound + 1); i++)
    {
        hr = SafeArrayGetElement(V_ARRAY(in), &i, &node);
        if (FAILED(hr))
            break;

        hr = SafeArrayPutElement(sa, &i, node);
        if (FAILED(hr))
            break;

        UiaNodeRelease(node);
    }

exit:
    if (FAILED(hr))
    {
        clear_uia_node_ptr_safearray(V_ARRAY(in), ubound + 1);
        if (sa)
            SafeArrayDestroy(sa);
    }

    VariantClear(in);
    if (SUCCEEDED(hr))
    {
        V_VT(in) = VT_UNKNOWN | VT_ARRAY;
        V_ARRAY(in) = sa;
    }
}

#ifdef __LIBERNT__
static HWND get_hwnd_from_host_provider(IRawElementProviderSimple *elprov)
{
    IRawElementProviderSimple *host_prov;
    HWND hwnd = NULL;
    HRESULT hr;
    VARIANT v;

    VariantInit(&v);
    hr = IRawElementProviderSimple_get_HostRawElementProvider(elprov, &host_prov);
    if (FAILED(hr) || !host_prov)
        return NULL;

    hr = IRawElementProviderSimple_GetPropertyValue(host_prov, UIA_NativeWindowHandlePropertyId, &v);
    if (SUCCEEDED(hr) && (V_VT(&v) == VT_I4))
        hwnd = UlongToHandle(V_I4(&v));
    VariantClear(&v);
    IRawElementProviderSimple_Release(host_prov);
    return hwnd;
}
#endif

static HWND get_hwnd_from_provider(IRawElementProviderSimple *elprov)
{
    IRawElementProviderSimple *host_prov;
    HRESULT hr;
    VARIANT v;
    HWND hwnd;

    hwnd = NULL;
    VariantInit(&v);
    hr = IRawElementProviderSimple_get_HostRawElementProvider(elprov, &host_prov);
    if (SUCCEEDED(hr) && host_prov)
    {
        hr = IRawElementProviderSimple_GetPropertyValue(host_prov, UIA_NativeWindowHandlePropertyId, &v);
        if (SUCCEEDED(hr) && (V_VT(&v) == VT_I4))
            hwnd = UlongToHandle(V_I4(&v));

        VariantClear(&v);
        IRawElementProviderSimple_Release(host_prov);
    }

    if (!IsWindow(hwnd))
    {
        hr = IRawElementProviderSimple_GetPropertyValue(elprov, UIA_NativeWindowHandlePropertyId, &v);
        if (SUCCEEDED(hr) && (V_VT(&v) == VT_I4))
            hwnd = UlongToHandle(V_I4(&v));
        VariantClear(&v);
    }

    return hwnd;
}

static IRawElementProviderSimple *get_provider_hwnd_fragment_root(IRawElementProviderSimple *elprov, HWND *hwnd)
{
    IRawElementProviderFragmentRoot *elroot, *elroot2;
    IRawElementProviderSimple *elprov2, *ret;
    IRawElementProviderFragment *elfrag;
    HRESULT hr;
    int depth;

    *hwnd = NULL;

    hr = IRawElementProviderSimple_QueryInterface(elprov, &IID_IRawElementProviderFragment, (void **)&elfrag);
    if (FAILED(hr) || !elfrag)
        return NULL;

    depth = 0;
    ret = NULL;
    elroot = elroot2 = NULL;

    /*
     * Recursively walk up the fragment root chain until:
     * We get a fragment root that has an HWND associated with it.
     * We get a NULL fragment root.
     * We get the same fragment root as the current fragment root.
     * We've gone up the chain ten times.
     */
    while (depth < 10)
    {
        hr = IRawElementProviderFragment_get_FragmentRoot(elfrag, &elroot);
        IRawElementProviderFragment_Release(elfrag);
        if (FAILED(hr) || !elroot || (elroot == elroot2))
            break;

        hr = IRawElementProviderFragmentRoot_QueryInterface(elroot, &IID_IRawElementProviderSimple, (void **)&elprov2);
        if (FAILED(hr) || !elprov2)
            break;

        *hwnd = get_hwnd_from_provider(elprov2);
        if (IsWindow(*hwnd))
        {
            ret = elprov2;
            break;
        }

        hr = IRawElementProviderSimple_QueryInterface(elprov2, &IID_IRawElementProviderFragment, (void **)&elfrag);
        IRawElementProviderSimple_Release(elprov2);
        if (FAILED(hr) || !elfrag)
            break;

        if (elroot2)
            IRawElementProviderFragmentRoot_Release(elroot2);
        elroot2 = elroot;
        elroot = NULL;
        depth++;
    }

    if (elroot)
        IRawElementProviderFragmentRoot_Release(elroot);
    if (elroot2)
        IRawElementProviderFragmentRoot_Release(elroot2);

    return ret;
}

int get_node_provider_type_at_idx(struct uia_node *node, int idx)
{
    int i, prov_idx;

    for (i = prov_idx = 0; i < PROV_TYPE_COUNT; i++)
    {
        if (node->prov[i])
        {
            if (prov_idx == idx)
                return i;
            else
                prov_idx++;
        }
    }

    ERR("Node %p has no provider at idx %d\n", node, idx);
    return 0;
}

static HRESULT get_prop_val_from_node_provider(IWineUiaNode *node, const struct uia_prop_info *prop_info, int idx,
        VARIANT *out_val)
{
    IWineUiaProvider *prov;
    HRESULT hr;

    VariantInit(out_val);
    hr = IWineUiaNode_get_provider(node, idx, &prov);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaProvider_get_prop_val(prov, prop_info, out_val);
    IWineUiaProvider_Release(prov);

    return hr;
}

static HRESULT get_prov_opts_from_node_provider(IWineUiaNode *node, int idx, int *out_opts)
{
    IWineUiaProvider *prov;
    HRESULT hr;

    *out_opts = 0;
    hr = IWineUiaNode_get_provider(node, idx, &prov);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaProvider_get_prov_opts(prov, out_opts);
    IWineUiaProvider_Release(prov);

    return hr;
}

static HRESULT get_has_parent_from_node_provider(IWineUiaNode *node, int idx, BOOL *out_val)
{
    IWineUiaProvider *prov;
    HRESULT hr;

    *out_val = FALSE;
    hr = IWineUiaNode_get_provider(node, idx, &prov);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaProvider_has_parent(prov, out_val);
    IWineUiaProvider_Release(prov);

    return hr;
}

static HRESULT get_navigate_from_node_provider(IWineUiaNode *node, int idx, int nav_dir, VARIANT *ret_val)
{
    IWineUiaProvider *prov;
    HRESULT hr;

    VariantInit(ret_val);
    hr = IWineUiaNode_get_provider(node, idx, &prov);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaProvider_navigate(prov, nav_dir, ret_val);
    IWineUiaProvider_Release(prov);

    return hr;
}

HRESULT get_focus_from_node_provider(IWineUiaNode *node, int idx, LONG flags, VARIANT *ret_val)
{
    IWineUiaProvider *prov;
    HRESULT hr;

    VariantInit(ret_val);
    hr = IWineUiaNode_get_provider(node, idx, &prov);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaProvider_get_focus(prov, flags, ret_val);
    IWineUiaProvider_Release(prov);

    return hr;
}

#ifdef __LIBERNT__
HRESULT uia_get_supported_patterns(IWineUiaNode *node, ULONGLONG *patterns)
{
    IWineUiaProvider *provider;
    ULONGLONG supported;
    HRESULT hr;
    int i;

    *patterns = 0;
    for (i = 0; i < PROV_TYPE_COUNT; i++)
    {
        hr = IWineUiaNode_get_provider(node, i, &provider);
        if (hr == E_INVALIDARG)
            break;
        if (FAILED(hr))
            return hr;

        hr = IWineUiaProvider_get_supported_patterns(provider, &supported);
        IWineUiaProvider_Release(provider);
        if (FAILED(hr))
            return hr;

        *patterns |= supported;
    }
    return S_OK;
}

static HRESULT uia_set_focus_on_node(IWineUiaNode *node, BOOL *handled)
{
    IWineUiaProvider *provider;
    HRESULT hr;
    int i;

    *handled = FALSE;
    for (i = 0; i < PROV_TYPE_COUNT; i++)
    {
        hr = IWineUiaNode_get_provider(node, i, &provider);
        if (hr == E_INVALIDARG)
            break;
        if (FAILED(hr))
            return hr;

        hr = IWineUiaProvider_set_focus(provider, handled);
        IWineUiaProvider_Release(provider);
        if (FAILED(hr) || *handled)
            return hr;
    }
    return S_OK;
}

HRESULT uia_show_context_menu(IWineUiaNode *node)
{
    IWineUiaProvider *provider;
    HRESULT hr;
    int i;

    for (i = 0; i < PROV_TYPE_COUNT; i++)
    {
        hr = IWineUiaNode_get_provider(node, i, &provider);
        if (hr == E_INVALIDARG)
            break;
        if (FAILED(hr))
            return hr;

        hr = IWineUiaProvider_show_context_menu(provider);
        IWineUiaProvider_Release(provider);
        if (hr != S_FALSE)
            return hr;
    }
    return S_FALSE;
}

HRESULT uia_get_metadata_value(IWineUiaNode *node, int target_id, METADATAID metadata_id, VARIANT *out_val)
{
    IWineUiaProvider *provider;
    HRESULT hr;
    int i;

    VariantInit(out_val);
    for (i = 0; i < PROV_TYPE_COUNT; i++)
    {
        hr = IWineUiaNode_get_provider(node, i, &provider);
        if (hr == E_INVALIDARG)
            break;
        if (FAILED(hr))
            return hr;

        hr = IWineUiaProvider_get_metadata_value(provider, target_id, metadata_id, out_val);
        IWineUiaProvider_Release(provider);
        if (FAILED(hr))
        {
            VariantClear(out_val);
            return hr;
        }
        if (V_VT(out_val) != VT_EMPTY)
            break;
    }
    return S_OK;
}

static HRESULT get_point_from_node_provider(IWineUiaNode *node, int idx, LONG x, LONG y, VARIANT *ret_val)
{
    IWineUiaProvider *prov;
    HRESULT hr;

    VariantInit(ret_val);
    hr = IWineUiaNode_get_provider(node, idx, &prov);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaProvider_get_element_at_point(prov, x, y, ret_val);
    IWineUiaProvider_Release(prov);
    return hr;
}
#endif

static HRESULT attach_event_to_node_provider(IWineUiaNode *node, int idx, HUIAEVENT huiaevent)
{
    IWineUiaProvider *prov;
    HRESULT hr;

    hr = IWineUiaNode_get_provider(node, idx, &prov);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaProvider_attach_event(prov, (LONG_PTR)huiaevent);
    IWineUiaProvider_Release(prov);

    return hr;
}

HRESULT respond_to_win_event_on_node_provider(IWineUiaNode *node, int idx, DWORD win_event, HWND hwnd, LONG obj_id,
        LONG child_id, IProxyProviderWinEventSink *sink)
{
    IWineUiaProvider *prov;
    HRESULT hr;

    hr = IWineUiaNode_get_provider(node, idx, &prov);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaProvider_respond_to_win_event(prov, win_event, HandleToUlong(hwnd), obj_id, child_id, sink);
    IWineUiaProvider_Release(prov);

    return hr;
}

HRESULT create_node_from_node_provider(IWineUiaNode *node, int idx, LONG flags, VARIANT *ret_val)
{
    IWineUiaProvider *prov;
    HRESULT hr;

    VariantInit(ret_val);
    hr = IWineUiaNode_get_provider(node, idx, &prov);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaProvider_create_node_from_prov(prov, flags, ret_val);
    IWineUiaProvider_Release(prov);

    return hr;
}

/*
 * IWineUiaNode interface.
 */
static HRESULT WINAPI uia_node_QueryInterface(IWineUiaNode *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IWineUiaNode) || IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else
        return E_NOINTERFACE;

    IWineUiaNode_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_node_AddRef(IWineUiaNode *iface)
{
    struct uia_node *node = impl_from_IWineUiaNode(iface);
    ULONG ref = InterlockedIncrement(&node->ref);

    TRACE("%p, refcount %ld\n", node, ref);
    return ref;
}

static ULONG WINAPI uia_node_Release(IWineUiaNode *iface)
{
    struct uia_node *node = impl_from_IWineUiaNode(iface);
    ULONG ref = InterlockedDecrement(&node->ref);

    TRACE("%p, refcount %ld\n", node, ref);
    if (!ref)
    {
        int i;

        for (i = 0; i < PROV_TYPE_COUNT; i++)
        {
            if (node->git_cookie[i])
            {
                if (FAILED(unregister_interface_in_git(node->git_cookie[i])))
                    WARN("Failed to get revoke provider interface from GIT\n");
            }

            if (node->prov[i])
                IWineUiaProvider_Release(node->prov[i]);
        }

        if (!list_empty(&node->prov_thread_list_entry))
            uia_provider_thread_remove_node((HUIANODE)iface);
        if (node->nested_node)
            uia_stop_provider_thread();

        free(node);
    }

    return ref;
}

static HRESULT uia_node_get_provider_of_type(struct uia_node *node, int prov_type, IWineUiaProvider **out_prov)
{
    if (node->git_cookie[prov_type])
    {
        IWineUiaProvider *prov;
        HRESULT hr;

        hr = get_interface_in_git(&IID_IWineUiaProvider, node->git_cookie[prov_type], (IUnknown **)&prov);
        if (FAILED(hr))
            return hr;

        *out_prov = prov;
    }
    else
    {
        *out_prov = node->prov[prov_type];
        IWineUiaProvider_AddRef(node->prov[prov_type]);
    }

    return S_OK;
}

static HRESULT WINAPI uia_node_get_provider(IWineUiaNode *iface, int idx, IWineUiaProvider **out_prov)
{
    struct uia_node *node = impl_from_IWineUiaNode(iface);

    TRACE("(%p, %d, %p)\n", iface, idx, out_prov);

    *out_prov = NULL;
    if (node->disconnected)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (idx >= node->prov_count)
        return E_INVALIDARG;

    return uia_node_get_provider_of_type(node, get_node_provider_type_at_idx(node, idx), out_prov);
}

static HRESULT WINAPI uia_node_get_raw_provider(IWineUiaNode *iface, IRawElementProviderSimple **out)
{
    struct uia_node *node = impl_from_IWineUiaNode(iface);
    IWineUiaProvider *provider;
    HRESULT hr;

    *out = NULL;
    if (node->disconnected || !node->prov[node->creator_prov_type])
        return UIA_E_ELEMENTNOTAVAILABLE;

    hr = uia_node_get_provider_of_type(node, node->creator_prov_type, &provider);
    if (FAILED(hr))
        return hr;

    hr = IWineUiaProvider_get_raw_provider(provider, out);
    IWineUiaProvider_Release(provider);
    return hr;
}

static HRESULT WINAPI uia_node_get_prop_val(IWineUiaNode *iface, const GUID *prop_guid,
        VARIANT *ret_val)
{
    int prop_id = UiaLookupId(AutomationIdentifierType_Property, prop_guid);
    struct uia_node *node = impl_from_IWineUiaNode(iface);
    HRESULT hr;
    VARIANT v;

    TRACE("%p, %s, %p\n", iface, debugstr_guid(prop_guid), ret_val);

    if (node->disconnected)
    {
        VariantInit(ret_val);
        return UIA_E_ELEMENTNOTAVAILABLE;
    }

    hr = UiaGetPropertyValue((HUIANODE)iface, prop_id, &v);

    /* VT_UNKNOWN is UiaGetReservedNotSupported value, no need to marshal it. */
    if (V_VT(&v) == VT_UNKNOWN)
        V_VT(ret_val) = VT_EMPTY;
    else
        *ret_val = v;

    return hr;
}

static HRESULT WINAPI uia_node_disconnect(IWineUiaNode *iface)
{
    struct uia_node *node = impl_from_IWineUiaNode(iface);
    int prov_type;

    TRACE("%p\n", node);

    if (node->disconnected)
    {
        ERR("Attempted to disconnect node which was already disconnected.\n");
        return E_FAIL;
    }

    /* Nested nodes can only have one provider. */
    prov_type = get_node_provider_type_at_idx(node, 0);
    if (node->git_cookie[prov_type])
    {
        if (FAILED(unregister_interface_in_git(node->git_cookie[prov_type])))
            WARN("Failed to get revoke provider interface from GIT\n");
        node->git_cookie[prov_type] = 0;
    }

    IWineUiaProvider_Release(node->prov[prov_type]);
    node->prov[prov_type] = NULL;

    node->disconnected = TRUE;
    node->prov_count = 0;

    return S_OK;
}

static HRESULT WINAPI uia_node_get_hwnd(IWineUiaNode *iface, ULONG *out_hwnd)
{
    struct uia_node *node = impl_from_IWineUiaNode(iface);

    TRACE("%p, %p\n", node, out_hwnd);

    *out_hwnd = HandleToUlong(node->hwnd);

    return S_OK;
}

static HRESULT WINAPI uia_node_attach_event(IWineUiaNode *iface, LONG proc_id, LONG event_cookie,
        IWineUiaEvent **ret_event)
{
    struct uia_node *node = impl_from_IWineUiaNode(iface);
    struct uia_event *event = NULL;
    int old_event_advisers_count;
    HRESULT hr;

    TRACE("%p, %ld, %ld, %p\n", node, proc_id, event_cookie, ret_event);

    *ret_event = NULL;
    hr = create_serverside_uia_event(&event, proc_id, event_cookie);
    if (FAILED(hr))
        return hr;

    /* Newly created serverside event. */
    if (hr == S_OK)
        *ret_event = &event->IWineUiaEvent_iface;

    old_event_advisers_count = event->event_advisers_count;
    hr = attach_event_to_node_provider(iface, 0, (HUIAEVENT)event);
    if (FAILED(hr))
    {
        IWineUiaEvent_Release(&event->IWineUiaEvent_iface);
        *ret_event = NULL;
        return hr;
    }

    /*
     * Pre-existing serverside event that has already had its initial
     * advise call and gotten event data - if we've got new advisers, we need
     * to advise them here.
     */
    if (!(*ret_event) && event->event_id && (event->event_advisers_count != old_event_advisers_count))
        hr = IWineUiaEvent_advise_events(&event->IWineUiaEvent_iface, TRUE, old_event_advisers_count);

    return hr;
}

static HRESULT WINAPI uia_node_get_pattern_provider(IWineUiaNode *iface, LONG pattern_id, IUnknown **out)
{
    struct uia_node *node = impl_from_IWineUiaNode(iface);
    IWineUiaProvider *provider;
    HRESULT hr;
    int i;

    *out = NULL;
    if (node->disconnected)
        return UIA_E_ELEMENTNOTAVAILABLE;

    for (i = 0; i < node->prov_count; i++)
    {
        hr = IWineUiaNode_get_provider(iface, i, &provider);
        if (FAILED(hr))
            return hr;

        hr = IWineUiaProvider_get_pattern_provider(provider, pattern_id, out);
        IWineUiaProvider_Release(provider);
        if (FAILED(hr) || *out)
            return hr;
    }

    return S_OK;
}

static const IWineUiaNodeVtbl uia_node_vtbl = {
    uia_node_QueryInterface,
    uia_node_AddRef,
    uia_node_Release,
    uia_node_get_provider,
    uia_node_get_prop_val,
    uia_node_disconnect,
    uia_node_get_hwnd,
    uia_node_attach_event,
    uia_node_get_pattern_provider,
    uia_node_get_raw_provider,
};

static struct uia_node *unsafe_impl_from_IWineUiaNode(IWineUiaNode *iface)
{
    if (!iface || (iface->lpVtbl != &uia_node_vtbl))
        return NULL;

    return CONTAINING_RECORD(iface, struct uia_node, IWineUiaNode_iface);
}

static HRESULT create_uia_node(struct uia_node **out_node, int node_flags)
{
    struct uia_node *node;

    *out_node = NULL;
    if (!(node = calloc(1, sizeof(*node))))
        return E_OUTOFMEMORY;

    node->IWineUiaNode_iface.lpVtbl = &uia_node_vtbl;
    list_init(&node->prov_thread_list_entry);
    list_init(&node->node_map_list_entry);
    node->ref = 1;
    if (node_flags & NODE_FLAG_IGNORE_CLIENTSIDE_HWND_PROVS)
        node->ignore_clientside_hwnd_provs = TRUE;
    if (node_flags & NODE_FLAG_NO_PREPARE)
        node->no_prepare = TRUE;
    if (node_flags & NODE_FLAG_IGNORE_COM_THREADING)
        node->ignore_com_threading = TRUE;

    *out_node = node;
    return S_OK;
}

static BOOL is_nested_node_provider(IWineUiaProvider *iface);
#ifdef __LIBERNT__
static HRESULT create_wine_uia_provider(struct uia_node *node, IRawElementProviderSimple *elprov, int prov_type);

/* A main provider with an identity gets an annotation provider in front of it. */
static HRESULT uia_node_add_annotation_provider(struct uia_node *node)
{
    IRawElementProviderSimple *annotation;
    DWORD identity_len = 0;
    BYTE *identity = NULL;
    HRESULT hr;

    if (node->prov[PROV_TYPE_ANNOTATION] || !node->prov[PROV_TYPE_MAIN])
        return S_OK;

    /* TODO: the identity of a main provider living in another thread or process is not asked for */
    if (is_nested_node_provider(node->prov[PROV_TYPE_MAIN]))
        return S_OK;

    hr = uia_get_provider_identity(impl_from_IWineUiaProvider(node->prov[PROV_TYPE_MAIN])->elprov, &identity,
            &identity_len);
    if (FAILED(hr))
        return hr;
    if (!identity)
        return S_OK;

    hr = create_annotation_provider(identity, identity_len, &annotation);
    if (FAILED(hr))
    {
        CoTaskMemFree(identity);
        return hr;
    }

    hr = create_wine_uia_provider(node, annotation, PROV_TYPE_ANNOTATION);
    IRawElementProviderSimple_Release(annotation);
    return hr;
}

#endif
static HRESULT prepare_uia_node(struct uia_node *node)
{
    int i, prov_idx;
    HRESULT hr;

    if (node->no_prepare)
        return S_OK;

#ifdef __LIBERNT__
    hr = uia_node_add_annotation_provider(node);
    if (FAILED(hr))
        return hr;

#endif
    /* Get the provider index for the provider that created the node. */
    for (i = prov_idx = 0; i < PROV_TYPE_COUNT; i++)
    {
        if (i == node->creator_prov_type)
        {
            node->creator_prov_idx = prov_idx;
            break;
        }
        else if (node->prov[i])
            prov_idx++;
    }

    /*
     * HUIANODEs can only have one 'parent link' provider, which handles
     * parent and sibling navigation for the entire HUIANODE. Each provider is
     * queried for a parent in descending order, starting with the override
     * provider. The first provider to have a valid parent is made parent
     * link. If no providers return a valid parent, the provider at index 0
     * is made parent link by default.
     */
#ifdef __LIBERNT__
    node->no_parent = TRUE;
#endif
    for (i = prov_idx = 0; i < PROV_TYPE_COUNT; i++)
    {
        BOOL has_parent;

        if (!node->prov[i])
            continue;

        hr = get_has_parent_from_node_provider(&node->IWineUiaNode_iface, prov_idx, &has_parent);
#ifdef __LIBERNT__
        if (FAILED(hr) || has_parent)
            node->no_parent = FALSE;
#endif
        if (SUCCEEDED(hr) && has_parent)
        {
            node->parent_link_idx = prov_idx;
            break;
        }

        prov_idx++;
    }

    if (node->ignore_com_threading)
        return S_OK;

    for (i = 0; i < PROV_TYPE_COUNT; i++)
    {
        enum ProviderOptions prov_opts;
        struct uia_provider *prov;
        HRESULT hr;

        /* Only regular providers need to be queried for UseComThreading. */
        if (!node->prov[i] || is_nested_node_provider(node->prov[i]))
            continue;

        prov = impl_from_IWineUiaProvider(node->prov[i]);
        hr = IRawElementProviderSimple_get_ProviderOptions(prov->elprov, &prov_opts);
        if (FAILED(hr))
            continue;

        /*
        * If the UseComThreading ProviderOption is specified, all calls to the
        * provided IRawElementProviderSimple need to respect the apartment type
        * of the thread that creates the HUIANODE. i.e, if it's created in an
        * STA, and the HUIANODE is used in an MTA, we need to provide a proxy.
        */
        if (prov_opts & ProviderOptions_UseComThreading)
        {
            hr = register_interface_in_git((IUnknown *)&prov->IWineUiaProvider_iface, &IID_IWineUiaProvider,
                    &node->git_cookie[i]);
            if (FAILED(hr))
                return hr;
        }
    }

    return S_OK;
}

HRESULT uia_node_register_server_providers(HUIANODE huianode)
{
    struct uia_node *node = impl_from_IWineUiaNode((IWineUiaNode *)huianode);
    HRESULT hr;
    int i;

    assert(!node->disconnected);
    assert(list_empty(&node->prov_thread_list_entry));
    if (node->ignore_com_threading)
        return S_OK;

    for (i = 0; i < PROV_TYPE_COUNT; i++)
    {
        if (!node->prov[i] || node->git_cookie[i] || is_nested_node_provider(node->prov[i]))
            continue;

        hr = register_interface_in_git((IUnknown *)node->prov[i], &IID_IWineUiaProvider, &node->git_cookie[i]);
        if (FAILED(hr))
            return hr;
    }

    return S_OK;
}

static HRESULT create_wine_uia_provider(struct uia_node *node, IRawElementProviderSimple *elprov, int prov_type);
HRESULT clone_uia_node(HUIANODE in_node, HUIANODE *out_node)
{
    struct uia_node *in_node_data = impl_from_IWineUiaNode((IWineUiaNode *)in_node);
    struct uia_node *node;
    HRESULT hr = S_OK;
    int i;

    *out_node = NULL;
    if (in_node_data->nested_node)
    {
        FIXME("Cloning of nested nodes currently unimplemented\n");
        return E_NOTIMPL;
    }

    for (i = 0; i < PROV_TYPE_COUNT; i++)
    {
        if (in_node_data->prov[i] && is_nested_node_provider(in_node_data->prov[i]))
        {
            FIXME("Cloning of nested node providers currently unimplemented\n");
            return E_NOTIMPL;
        }
    }

    hr = create_uia_node(&node, 0);
    if (FAILED(hr))
        return hr;

    node->hwnd = in_node_data->hwnd;
    for (i = 0; i < PROV_TYPE_COUNT; i++)
    {
        struct uia_provider *in_prov_data;

        if (!in_node_data->prov[i])
            continue;

        in_prov_data = impl_from_IWineUiaProvider(in_node_data->prov[i]);
        hr = create_wine_uia_provider(node, in_prov_data->elprov, i);
        if (FAILED(hr))
            goto exit;

        if (in_node_data->git_cookie[i])
        {
            hr = register_interface_in_git((IUnknown *)node->prov[i], &IID_IWineUiaProvider, &node->git_cookie[i]);
            if (FAILED(hr))
                goto exit;
        }
    }

    node->parent_link_idx = in_node_data->parent_link_idx;
#ifdef __LIBERNT__
    node->no_parent = in_node_data->no_parent;
#endif
    node->creator_prov_idx = in_node_data->creator_prov_idx;
    node->creator_prov_type = in_node_data->creator_prov_type;

    *out_node = (void *)&node->IWineUiaNode_iface;
    TRACE("Created clone node %p from node %p\n", *out_node, in_node);

exit:
    if (FAILED(hr))
        IWineUiaNode_Release(&node->IWineUiaNode_iface);

    return hr;
}

static BOOL node_creator_is_parent_link(struct uia_node *node)
{
    if (node->creator_prov_idx == node->parent_link_idx)
        return TRUE;
    else
        return FALSE;
}

static HRESULT get_sibling_from_node_provider(struct uia_node *node, int prov_idx, int nav_dir,
        VARIANT *out_node)
{
    HUIANODE tmp_node;
    HRESULT hr;
    VARIANT v;

    hr = get_navigate_from_node_provider(&node->IWineUiaNode_iface, prov_idx, nav_dir, &v);
    if (FAILED(hr))
        return hr;

    hr = UiaHUiaNodeFromVariant(&v, &tmp_node);
    if (FAILED(hr))
        goto exit;

    while (1)
    {
        struct uia_node *node_data = impl_from_IWineUiaNode((IWineUiaNode *)tmp_node);

        /*
         * If our sibling provider is the parent link of it's HUIANODE, then
         * it is a valid sibling of this node.
         */
        if (node_creator_is_parent_link(node_data))
            break;

        /*
         * If our sibling provider is not the parent link of it's HUIANODE, we
         * need to try the next sibling.
         */
        hr = get_navigate_from_node_provider((IWineUiaNode *)tmp_node, node_data->creator_prov_idx, nav_dir, &v);
        UiaNodeRelease(tmp_node);
        if (FAILED(hr))
            return hr;

        tmp_node = NULL;
        hr = UiaHUiaNodeFromVariant(&v, &tmp_node);
        if (FAILED(hr))
            break;
    }

exit:
    if (tmp_node)
        *out_node = v;

    return S_OK;
}

static HRESULT get_child_for_node(struct uia_node *node, int start_prov_idx, int nav_dir, VARIANT *out_node)
{
    int prov_idx = start_prov_idx;
    HUIANODE tmp_node = NULL;
    HRESULT hr;
    VARIANT v;

    while ((prov_idx >= 0) && (prov_idx < node->prov_count))
    {
        struct uia_node *node_data;

        hr = get_navigate_from_node_provider(&node->IWineUiaNode_iface, prov_idx, nav_dir, &v);
        if (FAILED(hr))
            return hr;

        if (nav_dir == NavigateDirection_FirstChild)
            prov_idx--;
        else
            prov_idx++;

        /* If we failed to get a child, try the next provider. */
        hr = UiaHUiaNodeFromVariant(&v, &tmp_node);
        if (FAILED(hr))
            continue;

        node_data = impl_from_IWineUiaNode((IWineUiaNode *)tmp_node);

        /* This child is the parent link of its node, so we can return it. */
        if (node_creator_is_parent_link(node_data))
            break;

        /*
         * If the first child provider isn't the parent link of it's HUIANODE,
         * we need to check the child provider for any valid siblings.
         */
        if (nav_dir == NavigateDirection_FirstChild)
            hr = get_sibling_from_node_provider(node_data, node_data->creator_prov_idx,
                    NavigateDirection_NextSibling, &v);
        else
            hr = get_sibling_from_node_provider(node_data, node_data->creator_prov_idx,
                    NavigateDirection_PreviousSibling, &v);

        UiaNodeRelease(tmp_node);
        if (FAILED(hr))
            return hr;

        /* If we got a valid sibling from the child provider, return it. */
        hr = UiaHUiaNodeFromVariant(&v, &tmp_node);
        if (SUCCEEDED(hr))
            break;
    }

    if (tmp_node)
        *out_node = v;

    return S_OK;
}

HRESULT navigate_uia_node(struct uia_node *node, int nav_dir, HUIANODE *out_node)
{
    HRESULT hr;
    VARIANT v;

    *out_node = NULL;

    VariantInit(&v);
    switch (nav_dir)
    {
    case NavigateDirection_FirstChild:
    case NavigateDirection_LastChild:
        /* First child always comes from last provider index. */
        if (nav_dir == NavigateDirection_FirstChild)
            hr = get_child_for_node(node, node->prov_count - 1, nav_dir, &v);
        else
            hr = get_child_for_node(node, 0, nav_dir, &v);
        if (FAILED(hr))
            WARN("Child navigation failed with hr %#lx\n", hr);
        break;

    case NavigateDirection_NextSibling:
    case NavigateDirection_PreviousSibling:
    {
        struct uia_node *node_data;
        HUIANODE parent;
        VARIANT tmp;

        hr = get_sibling_from_node_provider(node, node->parent_link_idx, nav_dir, &v);
        if (FAILED(hr))
        {
            WARN("Sibling navigation failed with hr %#lx\n", hr);
            break;
        }

        if (V_VT(&v) != VT_EMPTY)
            break;

        hr = get_navigate_from_node_provider(&node->IWineUiaNode_iface, node->parent_link_idx,
                NavigateDirection_Parent, &tmp);
        if (FAILED(hr))
        {
            WARN("Parent navigation failed with hr %#lx\n", hr);
            break;
        }

        hr = UiaHUiaNodeFromVariant(&tmp, &parent);
        if (FAILED(hr))
            break;

        /*
         * If the parent node has multiple providers, attempt to get a sibling
         * from one of them.
         */
        node_data = impl_from_IWineUiaNode((IWineUiaNode *)parent);
        if (node_data->prov_count > 1)
        {
            if (nav_dir == NavigateDirection_NextSibling)
                hr = get_child_for_node(node_data, node_data->creator_prov_idx - 1, NavigateDirection_FirstChild, &v);
            else
                hr = get_child_for_node(node_data, node_data->creator_prov_idx + 1, NavigateDirection_LastChild, &v);
        }

#ifdef __LIBERNT__
        /* Without a sibling from the parent's providers, the parent node is built a second time. */
        if (SUCCEEDED(hr) && V_VT(&v) == VT_EMPTY && node_data->prov_count > 1)
        {
            HUIANODE parent2;

            /* FIXME: the second parent build is only done for a parent with several providers */
            if (SUCCEEDED(get_navigate_from_node_provider(&node->IWineUiaNode_iface, node->parent_link_idx,
                    NavigateDirection_Parent, &tmp)) && SUCCEEDED(UiaHUiaNodeFromVariant(&tmp, &parent2)))
                UiaNodeRelease(parent2);
        }
#endif

        UiaNodeRelease(parent);
        break;
    }

    case NavigateDirection_Parent:
        hr = get_navigate_from_node_provider(&node->IWineUiaNode_iface, node->parent_link_idx, nav_dir, &v);
        if (FAILED(hr))
            WARN("Parent navigation failed with hr %#lx\n", hr);
        break;

    default:
        WARN("Invalid NavigateDirection %d\n", nav_dir);
        return E_INVALIDARG;
    }

    if (V_VT(&v) != VT_EMPTY)
    {
        hr = UiaHUiaNodeFromVariant(&v, (HUIANODE *)out_node);
        if (FAILED(hr))
            WARN("UiaHUiaNodeFromVariant failed with hr %#lx\n", hr);
    }

    return S_OK;
}

#ifdef __LIBERNT__
static HRESULT navigate_uia_node_in_view(struct uia_node *node, int direction, struct UiaCondition *condition,
        HUIANODE *out_node);
#endif

static HRESULT conditional_navigate_uia_node(struct uia_node *node, int nav_dir, struct UiaCondition *cond,
        HUIANODE *out_node)
{
    HRESULT hr;

    *out_node = NULL;
    switch (nav_dir)
    {
    case NavigateDirection_Parent:
    {
        struct uia_node *node_data = node;
        HUIANODE parent;

        IWineUiaNode_AddRef(&node_data->IWineUiaNode_iface);
        while (1)
        {
            hr = navigate_uia_node(node_data, NavigateDirection_Parent, &parent);
            if (FAILED(hr) || !parent)
                break;

            hr = uia_condition_check(parent, cond);
            if (FAILED(hr))
            {
                UiaNodeRelease(parent);
                break;
            }

            if (uia_condition_matched(hr))
            {
                *out_node = parent;
                break;
            }

            IWineUiaNode_Release(&node_data->IWineUiaNode_iface);
            node_data = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)parent);
        }
        IWineUiaNode_Release(&node_data->IWineUiaNode_iface);
        break;
    }

    case NavigateDirection_NextSibling:
    case NavigateDirection_PreviousSibling:
    case NavigateDirection_FirstChild:
    case NavigateDirection_LastChild:
        if (cond->ConditionType != ConditionType_True)
        {
#ifdef __LIBERNT__
            return navigate_uia_node_in_view(node, nav_dir, cond, out_node);
#else
            FIXME("ConditionType %d based navigation for dir %d is not implemented.\n", cond->ConditionType, nav_dir);
            return E_NOTIMPL;
#endif
        }

        hr = navigate_uia_node(node, nav_dir, out_node);
        break;

    default:
        WARN("Invalid NavigateDirection %d\n", nav_dir);
        return E_INVALIDARG;
    }

    return hr;
}

/*
 * Assuming we have a tree that looks like this:
 *                  +-------+
 *                  |       |
 *                  |   1   |
 *                  |       |
 *                  +---+---+
 *                      |
 *          +-----------+-----------+
 *          |           |           |
 *      +---+---+   +---+---+   +---+---+
 *      |       |   |       |   |       |
 *      |   2   +---|   3   +---+   4   |
 *      |       |   |       |   |       |
 *      +---+---+   +-------+   +-------+
 *          |
 *      +---+---+
 *      |       |
 *      |   5   |
 *      |       |
 *      +-------+
 * If we start navigation of the tree from node 1, our visit order for a
 * depth first search would be 1 -> 2 -> 5 -> 3 -> 4.
 *
 * However, if we start from the middle of the sequence at node 5 without the
 * prior context of navigating from nodes 1 and 2, we need to use the function
 * below to reach node 3, so we can visit the nodes within the tree in the
 * same order of 5 -> 3 -> 4.
 */
static HRESULT traverse_uia_node_tree_siblings(HUIANODE huianode, struct UiaCondition *ascending_stop_cond,
        int dir, BOOL at_root_level, HUIANODE *out_node)
{
    struct uia_node *node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)huianode);
    HUIANODE node2 = NULL;
    HRESULT hr;

    *out_node = NULL;

    IWineUiaNode_AddRef(&node->IWineUiaNode_iface);
    while (1)
    {
        hr = navigate_uia_node(node, dir, &node2);
        if (FAILED(hr) || node2 || !at_root_level)
            break;

        hr = navigate_uia_node(node, NavigateDirection_Parent, &node2);
        if (FAILED(hr) || !node2)
            break;

        hr = uia_condition_check(node2, ascending_stop_cond);
        if (FAILED(hr) || uia_condition_matched(hr))
        {
            UiaNodeRelease(node2);
            node2 = NULL;
            break;
        }

        IWineUiaNode_Release(&node->IWineUiaNode_iface);
        node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)node2);
    }

    IWineUiaNode_Release(&node->IWineUiaNode_iface);
    *out_node = node2;

    return hr;
}

/*
 * This function is used to traverse the 'raw' tree of HUIANODEs using a
 * depth-first search. As each node in the tree is visited, it is checked
 * against two conditions.
 *
 * The first is the view condition, which is a filter for what is considered to
 * be a valid node in the current tree 'view'. The view condition essentially
 * creates a sort of 'virtual' tree. UI Automation provides three default tree
 * views:
 * -The 'raw' view has the view condition as ConditionType_True, so the tree
 *  is completely unfiltered. All nodes are valid.
 * -The 'control' view contains only nodes that do not return VARIANT_FALSE
 *  for UIA_IsControlElementPropertyId.
 * -The 'content' view contains only nodes that do not return VARIANT_FALSE
 *  for both UIA_IsControlElementPropertyId and UIA_IsContentElementPropertyId.
 *
 * If the currently visited node is considered to be valid within our view
 * condition, it is then checked against the search condition to determine if
 * it should be returned.
 */
static HRESULT traverse_uia_node_tree(HUIANODE huianode, struct UiaCondition *view_cond,
        struct UiaCondition *search_cond, struct UiaCondition *pre_sibling_nav_stop_cond,
        struct UiaCondition *ascending_stop_cond, int traversal_opts, BOOL at_root_level, BOOL find_first,
        BOOL *root_found, int max_depth, int *cur_depth, struct uia_node_array *out_nodes)
{
    HUIANODE node = huianode;
    HRESULT hr;

    while (1)
    {
        struct uia_node *node_data = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)node);
        BOOL incr_depth = FALSE;
        HUIANODE node2 = NULL;

        hr = uia_condition_check(node, view_cond);
        if (FAILED(hr))
            break;

        if (uia_condition_matched(hr))
        {
            /*
             * If this is a valid node within our treeview, we need to increment
             * our current depth within the tree.
             */
            incr_depth = TRUE;

            if (*root_found)
            {
                hr = uia_condition_check(node, search_cond);
                if (FAILED(hr))
                    break;

                if (uia_condition_matched(hr))
                {
                    hr = add_node_to_node_array(out_nodes, node, *cur_depth);
                    if (FAILED(hr))
                        break;

                    if (find_first)
                    {
                        hr = S_FALSE;
                        break;
                    }
                }
            }

            *root_found = TRUE;
        }

        if (incr_depth)
            (*cur_depth)++;

        /* If we haven't exceeded our maximum traversal depth, visit children of this node. */
        if (max_depth < 0 || (*cur_depth) <= max_depth)
        {
            if (traversal_opts & TreeTraversalOptions_LastToFirstOrder)
                hr = navigate_uia_node(node_data, NavigateDirection_LastChild, &node2);
            else
                hr = navigate_uia_node(node_data, NavigateDirection_FirstChild, &node2);

            if (SUCCEEDED(hr) && node2)
                hr = traverse_uia_node_tree(node2, view_cond, search_cond, pre_sibling_nav_stop_cond, ascending_stop_cond,
                        traversal_opts, FALSE, find_first, root_found, max_depth, cur_depth, out_nodes);

            if (FAILED(hr) || hr == S_FALSE)
                break;
        }

        if (incr_depth)
            (*cur_depth)--;

        /*
         * Before attempting to visit any siblings of huianode, make sure
         * huianode doesn't match our stop condition.
         */
        hr = uia_condition_check(node, pre_sibling_nav_stop_cond);
        if (FAILED(hr) || uia_condition_matched(hr))
            break;

        /* Now, check for any siblings to visit. */
        if (traversal_opts & TreeTraversalOptions_LastToFirstOrder)
            hr = traverse_uia_node_tree_siblings(node, ascending_stop_cond, NavigateDirection_PreviousSibling,
                    at_root_level, &node2);
        else
            hr = traverse_uia_node_tree_siblings(node, ascending_stop_cond, NavigateDirection_NextSibling,
                    at_root_level, &node2);

        if (FAILED(hr) || !node2)
            break;

        UiaNodeRelease(node);
        node = node2;
    }

    UiaNodeRelease(node);

    return hr;
}

#ifdef __LIBERNT__
static HRESULT navigate_uia_node_in_view(struct uia_node *node, int direction, struct UiaCondition *condition,
        HUIANODE *out_node)
{
    BOOL siblings = direction == NavigateDirection_NextSibling || direction == NavigateDirection_PreviousSibling;
    BOOL reverse = direction == NavigateDirection_LastChild || direction == NavigateDirection_PreviousSibling;
    struct uia_node_array matches = { 0 };
    HUIANODE start = NULL;
    BOOL root_found = TRUE;
    int depth = 0;
    HRESULT hr;

    if (condition->ConditionType == ConditionType_False)
        return S_OK;

    if (siblings)
        hr = traverse_uia_node_tree_siblings((HUIANODE)&node->IWineUiaNode_iface, condition, direction, TRUE, &start);
    else
        hr = navigate_uia_node(node, direction, &start);
    if (FAILED(hr) || !start)
        return hr;

    hr = traverse_uia_node_tree(start, condition, (struct UiaCondition *)&UiaTrueCondition,
            (struct UiaCondition *)&UiaFalseCondition, condition,
            reverse ? TreeTraversalOptions_LastToFirstOrder : TreeTraversalOptions_Default,
            siblings, TRUE, &root_found, 0, &depth, &matches);
    if (SUCCEEDED(hr) && matches.node_count)
    {
        *out_node = matches.nodes[0].node;
        matches.node_count = 0;
    }
    clear_node_array(&matches);
    return SUCCEEDED(hr) ? S_OK : hr;
}
#endif

static HRESULT bstrcat_realloc(BSTR *bstr, const WCHAR *cat_str)
{
    if (!SysReAllocStringLen(bstr, NULL, SysStringLen(*bstr) + lstrlenW(cat_str)))
    {
        SysFreeString(*bstr);
        *bstr = NULL;
        return E_OUTOFMEMORY;
    }

    lstrcatW(*bstr, cat_str);
    return S_OK;
}

static const WCHAR *prov_desc_type_str[] = {
#ifdef __LIBERNT__
    L"Annotation",
#endif
    L"Override",
    L"Main",
    L"Nonclient",
    L"Hwnd",
};

static HRESULT get_node_provider_description_string(struct uia_node *node, VARIANT *out_desc)
{
    const struct uia_prop_info *prop_info = uia_prop_info_from_id(UIA_ProviderDescriptionPropertyId);
    WCHAR buf[256] = { 0 };
    HRESULT hr = S_OK;
    BSTR node_desc;
    int i;

    VariantInit(out_desc);

    /*
     * If we have a single provider, and it's a nested node provider, we just
     * return the string directly from the nested node.
     */
    if ((node->prov_count == 1) && is_nested_node_provider(node->prov[get_node_provider_type_at_idx(node, 0)]))
        return get_prop_val_from_node_provider(&node->IWineUiaNode_iface, prop_info, 0, out_desc);

    wsprintfW(buf, L"[pid:%d,providerId:%#x ", GetCurrentProcessId(), node->hwnd);
    if (!(node_desc = SysAllocString(buf)))
        return E_OUTOFMEMORY;

    for (i = 0; i < node->prov_count; i++)
    {
        int prov_type = get_node_provider_type_at_idx(node, i);
        VARIANT v;

        buf[0] = 0;
        /* There's a provider preceding this one, add a "; " separator. */
        if (i)
            lstrcatW(buf, L"; ");

        /* Generate the provider type prefix string. */
        lstrcatW(buf, prov_desc_type_str[prov_type]);
        if (node->parent_link_idx == i)
            lstrcatW(buf, L"(parent link)");
        lstrcatW(buf, L":");
        if (is_nested_node_provider(node->prov[prov_type]))
            lstrcatW(buf, L"Nested ");

        hr = bstrcat_realloc(&node_desc, buf);
        if (FAILED(hr))
            goto exit;

        VariantInit(&v);
        hr = get_prop_val_from_node_provider(&node->IWineUiaNode_iface, prop_info, i, &v);
        if (FAILED(hr))
            goto exit;

        hr = bstrcat_realloc(&node_desc, V_BSTR(&v));
        VariantClear(&v);
        if (FAILED(hr))
            goto exit;
    }

    hr = bstrcat_realloc(&node_desc, L"]");
    if (SUCCEEDED(hr))
    {
        V_VT(out_desc) = VT_BSTR;
        V_BSTR(out_desc) = node_desc;
    }

exit:
    if (FAILED(hr))
        SysFreeString(node_desc);

    return hr;
}

HRESULT attach_event_to_uia_node(HUIANODE node, struct uia_event *event)
{
    struct uia_node *node_data = impl_from_IWineUiaNode((IWineUiaNode *)node);
    HRESULT hr = S_OK;
    int i;

    for (i = 0; i < node_data->prov_count; i++)
    {
        hr = attach_event_to_node_provider(&node_data->IWineUiaNode_iface, i, (HUIAEVENT)event);
        if (FAILED(hr))
            return hr;
    }

    return hr;
}

/*
 * IWineUiaProvider interface.
 */
static HRESULT WINAPI uia_provider_QueryInterface(IWineUiaProvider *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IWineUiaProvider) || IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else
        return E_NOINTERFACE;

    IWineUiaProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_provider_AddRef(IWineUiaProvider *iface)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);
    ULONG ref = InterlockedIncrement(&prov->ref);

    TRACE("%p, refcount %ld\n", prov, ref);
    return ref;
}

static void uia_stop_client_thread(void);
static ULONG WINAPI uia_provider_Release(IWineUiaProvider *iface)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);
    ULONG ref = InterlockedDecrement(&prov->ref);

    TRACE("%p, refcount %ld\n", prov, ref);
    if (!ref)
    {
        IRawElementProviderSimple_Release(prov->elprov);
        free(prov);
    }

    return ref;
}

static HRESULT get_variant_for_elprov_node(IRawElementProviderSimple *elprov, BOOL out_nested,
        BOOL refuse_hwnd_providers, VARIANT *v)
{
    HUIANODE node;
    HRESULT hr;

    VariantInit(v);

    hr = create_uia_node_from_elprov(elprov, &node, !refuse_hwnd_providers, 0);
    IRawElementProviderSimple_Release(elprov);
    if (SUCCEEDED(hr))
    {
        if (out_nested)
        {
            LRESULT lr = uia_lresult_from_node(node);

            if (!lr)
                return E_FAIL;

            V_VT(v) = VT_I4;
            V_I4(v) = lr;
        }
        else
            get_variant_for_node(node, v);
    }

    return S_OK;
}

static HRESULT uia_provider_get_elem_prop_val(struct uia_provider *prov,
        const struct uia_prop_info *prop_info, VARIANT *ret_val)
{
    HRESULT hr;
    VARIANT v;

    VariantInit(&v);
    hr = IRawElementProviderSimple_GetPropertyValue(prov->elprov, prop_info->prop_id, &v);
    if (FAILED(hr))
        goto exit;

    switch (prop_info->type)
    {
    case UIAutomationType_Int:
        if (V_VT(&v) != VT_I4)
        {
            WARN("Invalid vt %d for UIAutomationType_Int\n", V_VT(&v));
            goto exit;
        }
        *ret_val = v;
        break;

    case UIAutomationType_IntArray:
        if (V_VT(&v) != (VT_I4 | VT_ARRAY))
        {
            WARN("Invalid vt %d for UIAutomationType_IntArray\n", V_VT(&v));
            goto exit;
        }
        *ret_val = v;
        break;

    case UIAutomationType_Double:
        if (V_VT(&v) != VT_R8)
        {
            WARN("Invalid vt %d for UIAutomationType_Double\n", V_VT(&v));
            goto exit;
        }
        *ret_val = v;
        break;

    case UIAutomationType_DoubleArray:
        if (V_VT(&v) != (VT_R8 | VT_ARRAY))
        {
            WARN("Invalid vt %d for UIAutomationType_DoubleArray\n", V_VT(&v));
            goto exit;
        }
        *ret_val = v;
        break;

    case UIAutomationType_Bool:
        if (V_VT(&v) != VT_BOOL)
        {
            WARN("Invalid vt %d for UIAutomationType_Bool\n", V_VT(&v));
            goto exit;
        }
        *ret_val = v;
        break;

    case UIAutomationType_String:
        if (V_VT(&v) != VT_BSTR)
        {
            WARN("Invalid vt %d for UIAutomationType_String\n", V_VT(&v));
            goto exit;
        }
        *ret_val = v;
        break;

    case UIAutomationType_Element:
    {
        IRawElementProviderSimple *elprov;

        if (V_VT(&v) != VT_UNKNOWN)
        {
            WARN("Invalid vt %d for UIAutomationType_Element\n", V_VT(&v));
            goto exit;
        }

        hr = IUnknown_QueryInterface(V_UNKNOWN(&v), &IID_IRawElementProviderSimple,
                (void **)&elprov);
        VariantClear(&v);
        if (FAILED(hr))
            goto exit;

        hr = get_variant_for_elprov_node(elprov, prov->return_nested_node, prov->refuse_hwnd_node_providers, ret_val);
        if (FAILED(hr))
            return hr;

        break;
    }

    case UIAutomationType_ElementArray:
        if (V_VT(&v) != (VT_UNKNOWN | VT_ARRAY))
        {
            WARN("Invalid vt %d for UIAutomationType_ElementArray\n", V_VT(&v));
            goto exit;
        }
        create_uia_node_safearray(V_ARRAY(&v), ret_val);
        if (V_VT(ret_val) == (VT_UINT_PTR | VT_ARRAY))
            VariantClear(&v);
        break;

    default:
        break;
    }

exit:
    if (V_VT(ret_val) == VT_EMPTY)
    {
        VariantClear(&v);
        if (prop_info->prop_id == UIA_ProcessIdPropertyId)
        {
            enum ProviderOptions prov_opts;

            /* FIXME: the options are queried but not used for the process id fallback. */
            IRawElementProviderSimple_get_ProviderOptions(prov->elprov, &prov_opts);
        }
    }

    return S_OK;
}

#ifdef __LIBERNT__
static HRESULT uia_get_clickable_point_property(IRawElementProviderSimple *provider, VARIANT *out_val)
{
    double coordinates[2] = {0};
    LONG index, count, lower;
    HRESULT hr;
    VARIANT value;
    SAFEARRAY *array;
    unsigned int i;

    VariantInit(&value);
    hr = IRawElementProviderSimple_GetPropertyValue(provider, UIA_ClickablePointPropertyId, &value);
    if (FAILED(hr) || V_VT(&value) != (VT_R8 | VT_ARRAY) || !V_ARRAY(&value) ||
        FAILED(get_safearray_bounds(V_ARRAY(&value), &lower, &count)) || count <= 0)
    {
        VariantClear(&value);
        return S_OK;
    }

    for (i = 0; i < ARRAY_SIZE(coordinates) && i < count; i++)
    {
        index = lower + i;
        hr = SafeArrayGetElement(V_ARRAY(&value), &index, &coordinates[i]);
        if (FAILED(hr) || !(coordinates[i] >= LONG_MIN && coordinates[i] <= LONG_MAX))
        {
            VariantClear(&value);
            return S_OK;
        }
        coordinates[i] = (LONG)coordinates[i];
    }
    VariantClear(&value);

    array = SafeArrayCreateVector(VT_R8, 0, ARRAY_SIZE(coordinates));
    if (!array)
        return E_OUTOFMEMORY;
    for (index = 0; index < ARRAY_SIZE(coordinates); index++)
    {
        hr = SafeArrayPutElement(array, &index, &coordinates[index]);
        if (FAILED(hr))
        {
            SafeArrayDestroy(array);
            return hr;
        }
    }
    V_VT(out_val) = VT_R8 | VT_ARRAY;
    V_ARRAY(out_val) = array;
    return S_OK;
}
#endif

static SAFEARRAY *append_uia_runtime_id(SAFEARRAY *sa, HWND hwnd, enum ProviderOptions root_opts);
static HRESULT uia_provider_get_special_prop_val(struct uia_provider *prov,
        const struct uia_prop_info *prop_info, VARIANT *ret_val)
{
    HRESULT hr;

    switch (prop_info->prop_id)
    {
#ifdef __LIBERNT__
    case UIA_ClickablePointPropertyId:
        return uia_get_clickable_point_property(prov->elprov, ret_val);
#endif

    case UIA_RuntimeIdPropertyId:
    {
        IRawElementProviderFragment *elfrag;
        SAFEARRAY *sa = NULL;
        LONG lbound;
        int val;

        hr = IRawElementProviderSimple_QueryInterface(prov->elprov, &IID_IRawElementProviderFragment, (void **)&elfrag);
        if (FAILED(hr) || !elfrag)
            break;

        hr = IRawElementProviderFragment_GetRuntimeId(elfrag, &sa);
        IRawElementProviderFragment_Release(elfrag);
        if (FAILED(hr) || !sa)
            break;

        hr = SafeArrayGetLBound(sa, 1, &lbound);
        if (FAILED(hr))
        {
            SafeArrayDestroy(sa);
            break;
        }

        hr = SafeArrayGetElement(sa, &lbound, &val);
        if (FAILED(hr))
        {
            SafeArrayDestroy(sa);
            break;
        }

        if (val == UiaAppendRuntimeId)
        {
            enum ProviderOptions prov_opts = 0;
            IRawElementProviderSimple *elprov;
            HWND hwnd;

            elprov = get_provider_hwnd_fragment_root(prov->elprov, &hwnd);
            if (!elprov)
            {
                SafeArrayDestroy(sa);
                return E_FAIL;
            }

            hr = IRawElementProviderSimple_get_ProviderOptions(elprov, &prov_opts);
            IRawElementProviderSimple_Release(elprov);
            if (FAILED(hr))
                WARN("get_ProviderOptions for root provider failed with %#lx\n", hr);

            if (!(sa = append_uia_runtime_id(sa, hwnd, prov_opts)))
                break;
        }

        V_VT(ret_val) = VT_I4 | VT_ARRAY;
        V_ARRAY(ret_val) = sa;
        break;
    }

    case UIA_BoundingRectanglePropertyId:
    {
        IRawElementProviderFragment *elfrag;
        struct UiaRect rect = { 0 };
        double rect_vals[4];
        SAFEARRAY *sa;
        LONG idx;

        hr = IRawElementProviderSimple_QueryInterface(prov->elprov, &IID_IRawElementProviderFragment, (void **)&elfrag);
        if (FAILED(hr) || !elfrag)
            break;

        hr = IRawElementProviderFragment_get_BoundingRectangle(elfrag, &rect);
        IRawElementProviderFragment_Release(elfrag);
        if (FAILED(hr) || (rect.width <= 0 || rect.height <= 0))
            break;

        if (!(sa = SafeArrayCreateVector(VT_R8, 0, ARRAY_SIZE(rect_vals))))
            break;

        rect_vals[0] = rect.left;
        rect_vals[1] = rect.top;
        rect_vals[2] = rect.width;
        rect_vals[3] = rect.height;
        for (idx = 0; idx < ARRAY_SIZE(rect_vals); idx++)
        {
            hr = SafeArrayPutElement(sa, &idx, &rect_vals[idx]);
            if (FAILED(hr))
            {
                SafeArrayDestroy(sa);
                break;
            }
        }

        V_VT(ret_val) = VT_R8 | VT_ARRAY;
        V_ARRAY(ret_val) = sa;
        break;
    }

    case UIA_ProviderDescriptionPropertyId:
    {
        /* FIXME: Get actual name of the executable our provider comes from. */
        static const WCHAR *provider_origin = L" (unmanaged:uiautomationcore.dll)";
        static const WCHAR *default_desc = L"Unidentified provider";
        BSTR prov_desc_str;
        const WCHAR *str;
        VARIANT v;

        hr = uia_provider_get_elem_prop_val(prov, prop_info, &v);
        if (FAILED(hr))
            return hr;

        str = V_VT(&v) == VT_BSTR ? V_BSTR(&v) : default_desc;
        prov_desc_str = SysAllocStringLen(NULL, lstrlenW(str) + lstrlenW(provider_origin));

        VariantClear(&v);
        if (!prov_desc_str)
            return E_OUTOFMEMORY;

        /* Append the name of the executable our provider comes from. */
        wcscpy(prov_desc_str, str);
        wcscat(prov_desc_str, provider_origin);

        V_VT(ret_val) = VT_BSTR;
        V_BSTR(ret_val) = prov_desc_str;
        break;
    }

    default:
        break;
    }

    return S_OK;
}

static HWND get_legacy_provider_host(IRawElementProviderSimple *provider, BOOL *is_root)
{
    IRawElementProviderFragment *fragment = NULL, *parent = NULL;
    IRawElementProviderFragmentRoot *root = NULL;
    IRawElementProviderSimple *root_provider = NULL;
    HWND hwnd;
    HRESULT hr;

    *is_root = FALSE;
    hr = IRawElementProviderSimple_QueryInterface(provider, &IID_IRawElementProviderFragment, (void **)&fragment);
    if (FAILED(hr) || !fragment)
        return NULL;

    hwnd = get_hwnd_from_provider(provider);
    if (IsWindow(hwnd))
    {
        *is_root = TRUE;
        goto done;
    }

    hwnd = NULL;
    hr = IRawElementProviderFragment_Navigate(fragment, NavigateDirection_Parent, &parent);
    if (FAILED(hr) || !parent)
        goto done;

    IRawElementProviderFragment_Release(parent);
    hr = IRawElementProviderFragment_get_FragmentRoot(fragment, &root);
    if (FAILED(hr) || !root)
        goto done;

    hr = IRawElementProviderFragmentRoot_QueryInterface(root, &IID_IRawElementProviderSimple, (void **)&root_provider);
    IRawElementProviderFragmentRoot_Release(root);
    if (SUCCEEDED(hr) && root_provider)
    {
        hwnd = get_hwnd_from_provider(root_provider);
        IRawElementProviderSimple_Release(root_provider);
    }

done:
    IRawElementProviderFragment_Release(fragment);
    return IsWindow(hwnd) ? hwnd : NULL;
}

static HRESULT get_provider_pattern(struct uia_provider *prov, PATTERNID pattern_id, IUnknown **out)
{
    BOOL is_root;
    HWND hwnd;

    *out = uia_query_provider_pattern(prov->elprov, pattern_id);
    if (*out || pattern_id != UIA_LegacyIAccessiblePatternId)
        return S_OK;

    hwnd = get_legacy_provider_host(prov->elprov, &is_root);
    if (!hwnd)
        return S_OK;

    *out = uia_query_provider_pattern(prov->elprov, pattern_id);
    if (*out)
        return S_OK;
    return create_hosted_legacy_provider(prov->elprov, hwnd, is_root, out);
}

static HRESULT WINAPI uia_provider_get_pattern_provider(IWineUiaProvider *iface, LONG pattern_id, IUnknown **out)
{
    return get_provider_pattern(impl_from_IWineUiaProvider(iface), pattern_id, out);
}

static void get_legacy_pattern_prop_val(ILegacyIAccessibleProvider *pattern, PROPERTYID id, VARIANT *out)
{
    HRESULT (WINAPI *get_string)(ILegacyIAccessibleProvider *, BSTR *);
    SAFEARRAY *selection = NULL;
    BSTR string = NULL;
    DWORD number;
    int child_id;

    switch (id)
    {
    case UIA_LegacyIAccessibleChildIdPropertyId:
        if (SUCCEEDED(ILegacyIAccessibleProvider_get_ChildId(pattern, &child_id)))
            variant_init_i4(out, child_id);
        return;
    case UIA_LegacyIAccessibleRolePropertyId:
        if (SUCCEEDED(ILegacyIAccessibleProvider_get_Role(pattern, &number)))
            variant_init_i4(out, number);
        return;
    case UIA_LegacyIAccessibleStatePropertyId:
        if (SUCCEEDED(ILegacyIAccessibleProvider_get_State(pattern, &number)))
            variant_init_i4(out, number);
        return;
    case UIA_LegacyIAccessibleSelectionPropertyId:
        if (SUCCEEDED(ILegacyIAccessibleProvider_GetSelection(pattern, &selection)) && selection)
            create_uia_node_safearray(selection, out);
        SafeArrayDestroy(selection);
        return;
    case UIA_LegacyIAccessibleNamePropertyId:
        get_string = pattern->lpVtbl->get_Name;
        break;
    case UIA_LegacyIAccessibleValuePropertyId:
        get_string = pattern->lpVtbl->get_Value;
        break;
    case UIA_LegacyIAccessibleDescriptionPropertyId:
        get_string = pattern->lpVtbl->get_Description;
        break;
    case UIA_LegacyIAccessibleHelpPropertyId:
        get_string = pattern->lpVtbl->get_Help;
        break;
    case UIA_LegacyIAccessibleKeyboardShortcutPropertyId:
        get_string = pattern->lpVtbl->get_KeyboardShortcut;
        break;
    case UIA_LegacyIAccessibleDefaultActionPropertyId:
        get_string = pattern->lpVtbl->get_DefaultAction;
        break;
    default:
        return;
    }

    if (SUCCEEDED(get_string(pattern, &string)))
    {
        V_VT(out) = VT_BSTR;
        V_BSTR(out) = string;
    }
    else
        SysFreeString(string);
}

HRESULT uia_get_value_property(IValueProvider *provider, PROPERTYID id, VARIANT *out)
{
    BOOL read_only = FALSE;
    BSTR value = NULL;
    HRESULT hr;

    switch (id)
    {
    case UIA_ValueIsReadOnlyPropertyId:
        hr = IValueProvider_get_IsReadOnly(provider, &read_only);
        if (SUCCEEDED(hr))
            variant_init_bool(out, read_only);
        return hr;

    case UIA_ValueValuePropertyId:
        hr = IValueProvider_get_Value(provider, &value);
        if (SUCCEEDED(hr))
        {
            V_VT(out) = VT_BSTR;
            V_BSTR(out) = value;
        }
        else
            SysFreeString(value);
        return hr;

    default:
        return E_INVALIDARG;
    }
}

HRESULT uia_get_range_value_property(IRangeValueProvider *provider, PROPERTYID id, VARIANT *out)
{
    HRESULT (WINAPI *get_value)(IRangeValueProvider *, double *);
    BOOL read_only = TRUE;
    double value = 0.0;
    HRESULT hr;

    switch (id)
    {
    case UIA_RangeValueIsReadOnlyPropertyId:
        hr = IRangeValueProvider_get_IsReadOnly(provider, &read_only);
        if (SUCCEEDED(hr))
            variant_init_bool(out, read_only);
        return hr;
    case UIA_RangeValueValuePropertyId:
        get_value = provider->lpVtbl->get_Value;
        break;
    case UIA_RangeValueMaximumPropertyId:
        get_value = provider->lpVtbl->get_Maximum;
        break;
    case UIA_RangeValueMinimumPropertyId:
        get_value = provider->lpVtbl->get_Minimum;
        break;
    case UIA_RangeValueLargeChangePropertyId:
        get_value = provider->lpVtbl->get_LargeChange;
        break;
    case UIA_RangeValueSmallChangePropertyId:
        get_value = provider->lpVtbl->get_SmallChange;
        break;
    default:
        return E_INVALIDARG;
    }

    hr = get_value(provider, &value);
    if (SUCCEEDED(hr))
    {
        V_VT(out) = VT_R8;
        V_R8(out) = value;
    }
    return hr;
}

HRESULT uia_get_scroll_property(IScrollProvider *provider, PROPERTYID id, VARIANT *out)
{
    HRESULT (WINAPI *get_double)(IScrollProvider *, double *);
    HRESULT (WINAPI *get_bool)(IScrollProvider *, BOOL *);
    double double_value = 0.0;
    BOOL bool_value = FALSE;
    HRESULT hr;

    switch (id)
    {
    case UIA_ScrollHorizontalScrollPercentPropertyId:
        get_double = provider->lpVtbl->get_HorizontalScrollPercent;
        break;
    case UIA_ScrollVerticalScrollPercentPropertyId:
        get_double = provider->lpVtbl->get_VerticalScrollPercent;
        break;
    case UIA_ScrollHorizontalViewSizePropertyId:
        get_double = provider->lpVtbl->get_HorizontalViewSize;
        break;
    case UIA_ScrollVerticalViewSizePropertyId:
        get_double = provider->lpVtbl->get_VerticalViewSize;
        break;
    case UIA_ScrollHorizontallyScrollablePropertyId:
        get_bool = provider->lpVtbl->get_HorizontallyScrollable;
        hr = get_bool(provider, &bool_value);
        if (SUCCEEDED(hr))
            variant_init_bool(out, bool_value);
        return hr;
    case UIA_ScrollVerticallyScrollablePropertyId:
        get_bool = provider->lpVtbl->get_VerticallyScrollable;
        hr = get_bool(provider, &bool_value);
        if (SUCCEEDED(hr))
            variant_init_bool(out, bool_value);
        return hr;
    default:
        return E_INVALIDARG;
    }

    hr = get_double(provider, &double_value);
    if (SUCCEEDED(hr))
    {
        V_VT(out) = VT_R8;
        V_R8(out) = double_value;
    }
    return hr;
}

HRESULT uia_get_grid_item_property(IGridItemProvider *provider, PROPERTYID id, BOOL nested,
        BOOL refuse_hwnd_providers, VARIANT *out)
{
    HRESULT (WINAPI *getter)(IGridItemProvider *, int *);
    int number = 0;
    HRESULT hr;

    switch (id)
    {
    case UIA_GridItemContainingGridPropertyId:
    {
        IRawElementProviderSimple *grid = NULL;

        hr = IGridItemProvider_get_ContainingGrid(provider, &grid);
        if (SUCCEEDED(hr) && grid)
            return get_variant_for_elprov_node(grid, nested, refuse_hwnd_providers, out);
        if (grid)
            IRawElementProviderSimple_Release(grid);
        return hr;
    }
    case UIA_GridItemRowPropertyId:
        getter = provider->lpVtbl->get_Row;
        break;
    case UIA_GridItemColumnPropertyId:
        getter = provider->lpVtbl->get_Column;
        break;
    case UIA_GridItemRowSpanPropertyId:
        getter = provider->lpVtbl->get_RowSpan;
        break;
    case UIA_GridItemColumnSpanPropertyId:
        getter = provider->lpVtbl->get_ColumnSpan;
        break;
    default:
        return E_INVALIDARG;
    }

    hr = getter(provider, &number);
    if (SUCCEEDED(hr))
        variant_init_i4(out, number);
    return hr;
}

HRESULT uia_get_table_headers(IUnknown *provider, PROPERTYID id, SAFEARRAY **headers)
{
    switch (id)
    {
    case UIA_TableRowHeadersPropertyId:
        return ITableProvider_GetRowHeaders((ITableProvider *)provider, headers);
    case UIA_TableColumnHeadersPropertyId:
        return ITableProvider_GetColumnHeaders((ITableProvider *)provider, headers);
    case UIA_TableItemRowHeaderItemsPropertyId:
        return ITableItemProvider_GetRowHeaderItems((ITableItemProvider *)provider, headers);
    case UIA_TableItemColumnHeaderItemsPropertyId:
        return ITableItemProvider_GetColumnHeaderItems((ITableItemProvider *)provider, headers);
    default:
        return E_INVALIDARG;
    }
}

HRESULT uia_get_annotation_property(IAnnotationProvider *provider, PROPERTYID id, BOOL nested,
        BOOL refuse_hwnd_providers, VARIANT *out)
{
    HRESULT (WINAPI *getter)(IAnnotationProvider *, BSTR *);
    BSTR text = NULL;
    HRESULT hr;

    switch (id)
    {
    case UIA_AnnotationAnnotationTypeIdPropertyId:
    {
        int type = AnnotationType_Unknown;

        hr = IAnnotationProvider_get_AnnotationTypeId(provider, &type);
        if (SUCCEEDED(hr))
            variant_init_i4(out, type);
        return hr;
    }
    case UIA_AnnotationTargetPropertyId:
    {
        IRawElementProviderSimple *target = NULL;

        hr = IAnnotationProvider_get_Target(provider, &target);
        if (SUCCEEDED(hr) && target)
            return get_variant_for_elprov_node(target, nested, refuse_hwnd_providers, out);
        if (target)
            IRawElementProviderSimple_Release(target);
        return hr;
    }
    case UIA_AnnotationAnnotationTypeNamePropertyId:
        getter = provider->lpVtbl->get_AnnotationTypeName;
        break;
    case UIA_AnnotationAuthorPropertyId:
        getter = provider->lpVtbl->get_Author;
        break;
    case UIA_AnnotationDateTimePropertyId:
        getter = provider->lpVtbl->get_DateTime;
        break;
    default:
        return E_INVALIDARG;
    }

    hr = getter(provider, &text);
    if (SUCCEEDED(hr))
    {
        V_VT(out) = VT_BSTR;
        V_BSTR(out) = text;
    }
    else
        SysFreeString(text);
    return hr;
}

static HRESULT uia_get_standard_style_name(IStylesProvider *provider, BSTR *out)
{
    const WCHAR *name = L"";
    HMODULE module;
    int style_id = 0, length = 0;
    HRESULT hr;

    hr = IStylesProvider_get_StyleId(provider, &style_id);
    if (uia_is_pattern_property_error(hr))
        return hr;

    if (SUCCEEDED(hr) && style_id >= 70001 && style_id <= 70016)
    {
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                (const WCHAR *)&huia_module, &module))
            return HRESULT_FROM_WIN32(GetLastError());
        length = LoadStringW(module, IDS_UIA_STYLE_HEADING_1 + style_id - 70001, (WCHAR *)&name, 0);
    }
    *out = SysAllocStringLen(name, length);
    return *out ? S_OK : E_OUTOFMEMORY;
}

HRESULT uia_get_styles_property(IStylesProvider *provider, PROPERTYID id, VARIANT *out)
{
    HRESULT (WINAPI *get_int)(IStylesProvider *, int *) = NULL;
    HRESULT (WINAPI *get_string)(IStylesProvider *, BSTR *) = NULL;
    HRESULT hr;

    switch (id)
    {
    case UIA_StylesStyleIdPropertyId:
        get_int = provider->lpVtbl->get_StyleId;
        break;
    case UIA_StylesFillColorPropertyId:
        get_int = provider->lpVtbl->get_FillColor;
        break;
    case UIA_StylesFillPatternColorPropertyId:
        get_int = provider->lpVtbl->get_FillPatternColor;
        break;
    case UIA_StylesStyleNamePropertyId:
        get_string = provider->lpVtbl->get_StyleName;
        break;
    case UIA_StylesFillPatternStylePropertyId:
        get_string = provider->lpVtbl->get_FillPatternStyle;
        break;
    case UIA_StylesShapePropertyId:
        get_string = provider->lpVtbl->get_Shape;
        break;
    case UIA_StylesExtendedPropertiesPropertyId:
        get_string = provider->lpVtbl->get_ExtendedProperties;
        break;
    default:
        return E_INVALIDARG;
    }

    if (get_int)
    {
        int value = 0;

        hr = get_int(provider, &value);
        if (SUCCEEDED(hr))
            variant_init_i4(out, value);
    }
    else
    {
        BSTR value = NULL;

        hr = get_string(provider, &value);
        if (SUCCEEDED(hr) && !value && id == UIA_StylesStyleNamePropertyId)
            hr = uia_get_standard_style_name(provider, &value);
        if (SUCCEEDED(hr))
        {
            V_VT(out) = VT_BSTR;
            V_BSTR(out) = value;
        }
        else
            SysFreeString(value);
    }
    return hr;
}

HRESULT uia_get_spreadsheet_item_property(ISpreadsheetItemProvider *provider, PROPERTYID id, VARIANT *out)
{
    SAFEARRAY *array = NULL;
    BSTR formula = NULL;
    VARTYPE type;
    HRESULT hr;

    if (id == UIA_SpreadsheetItemFormulaPropertyId)
    {
        hr = ISpreadsheetItemProvider_get_Formula(provider, &formula);
        if (SUCCEEDED(hr))
        {
            V_VT(out) = VT_BSTR;
            V_BSTR(out) = formula;
        }
        else
            SysFreeString(formula);
        return hr;
    }

    if (id == UIA_SpreadsheetItemAnnotationObjectsPropertyId)
    {
        hr = ISpreadsheetItemProvider_GetAnnotationObjects(provider, &array);
        if (SUCCEEDED(hr))
        {
            if (array)
                create_uia_node_safearray(array, out);
            else if ((V_ARRAY(out) = SafeArrayCreateVector(VT_UINT_PTR, 0, 0)))
                V_VT(out) = VT_UINT_PTR | VT_ARRAY;
        }
        SafeArrayDestroy(array);
        return hr;
    }

    if (id != UIA_SpreadsheetItemAnnotationTypesPropertyId)
        return E_INVALIDARG;

    hr = ISpreadsheetItemProvider_GetAnnotationTypes(provider, &array);
    if (FAILED(hr))
    {
        SafeArrayDestroy(array);
        return hr;
    }
    if (array)
    {
        if (FAILED(SafeArrayGetVartype(array, &type)) || type != VT_I4 || SafeArrayGetDim(array) != 1)
        {
            SafeArrayDestroy(array);
            return E_INVALIDARG;
        }
    }
    else if (!(array = SafeArrayCreateVector(VT_I4, 0, 0)))
        return E_OUTOFMEMORY;

    V_VT(out) = VT_I4 | VT_ARRAY;
    V_ARRAY(out) = array;
    return S_OK;
}

static HRESULT uia_get_dragdrop_property(IUnknown *provider, PROPERTYID id, VARIANT *out)
{
    SAFEARRAY *array = NULL;
    BSTR text = NULL;
    BOOL grabbed = FALSE;
    VARTYPE type;
    HRESULT hr;

    switch (id)
    {
    case UIA_DragIsGrabbedPropertyId:
        hr = IDragProvider_get_IsGrabbed((IDragProvider *)provider, &grabbed);
        if (SUCCEEDED(hr))
            variant_init_bool(out, grabbed);
        return hr;
    case UIA_DragGrabbedItemsPropertyId:
        hr = IDragProvider_GetGrabbedItems((IDragProvider *)provider, &array);
        if (SUCCEEDED(hr))
        {
            if (array)
                create_uia_node_safearray(array, out);
            else if ((V_ARRAY(out) = SafeArrayCreateVector(VT_UINT_PTR, 0, 0)))
                V_VT(out) = VT_UINT_PTR | VT_ARRAY;
        }
        SafeArrayDestroy(array);
        return hr;
    case UIA_DragDropEffectPropertyId:
        hr = IDragProvider_get_DropEffect((IDragProvider *)provider, &text);
        break;
    case UIA_DropTargetDropTargetEffectPropertyId:
        hr = IDropTargetProvider_get_DropTargetEffect((IDropTargetProvider *)provider, &text);
        break;
    case UIA_DragDropEffectsPropertyId:
        hr = IDragProvider_get_DropEffects((IDragProvider *)provider, &array);
        break;
    case UIA_DropTargetDropTargetEffectsPropertyId:
        hr = IDropTargetProvider_get_DropTargetEffects((IDropTargetProvider *)provider, &array);
        break;
    default:
        return E_INVALIDARG;
    }

    if (id == UIA_DragDropEffectPropertyId || id == UIA_DropTargetDropTargetEffectPropertyId)
    {
        if (SUCCEEDED(hr))
        {
            V_VT(out) = VT_BSTR;
            V_BSTR(out) = text;
        }
        else
            SysFreeString(text);
        return hr;
    }

    if (SUCCEEDED(hr))
    {
        if (!array)
        {
            if (!(array = SafeArrayCreateVector(VT_BSTR, 0, 0)))
                return E_OUTOFMEMORY;
        }
        else if (FAILED(SafeArrayGetVartype(array, &type)) || type != VT_BSTR || SafeArrayGetDim(array) != 1)
            hr = E_INVALIDARG;
    }
    if (SUCCEEDED(hr))
    {
        V_VT(out) = VT_BSTR | VT_ARRAY;
        V_ARRAY(out) = array;
    }
    else
        SafeArrayDestroy(array);
    return hr;
}

HRESULT uia_selection_get_bool(ISelectionProvider *provider, PROPERTYID id, BOOL *out)
{
    return id == UIA_SelectionCanSelectMultiplePropertyId ? ISelectionProvider_get_CanSelectMultiple(provider, out) :
            ISelectionProvider_get_IsSelectionRequired(provider, out);
}

static HRESULT get_selection_pattern_prop_val(ISelectionProvider *provider, PROPERTYID id, VARIANT *out)
{
    SAFEARRAY *selection = NULL;
    BOOL flag = FALSE;
    HRESULT hr;

    if (id != UIA_SelectionSelectionPropertyId)
    {
        hr = uia_selection_get_bool(provider, id, &flag);
        if (SUCCEEDED(hr))
            variant_init_bool(out, flag);
        return hr;
    }

    hr = ISelectionProvider_GetSelection(provider, &selection);
    if (SUCCEEDED(hr) && selection)
        create_uia_node_safearray(selection, out);
    SafeArrayDestroy(selection);
    return hr;
}

HRESULT uia_get_selection2_property(ISelectionProvider2 *provider, PROPERTYID id, BOOL nested,
        BOOL refuse_hwnd_providers, VARIANT *out)
{
    HRESULT (WINAPI *getter)(ISelectionProvider2 *, IRawElementProviderSimple **);
    IRawElementProviderSimple *item = NULL;
    HRESULT hr;

    switch (id)
    {
    case UIA_Selection2FirstSelectedItemPropertyId:
        getter = provider->lpVtbl->get_FirstSelectedItem;
        break;
    case UIA_Selection2LastSelectedItemPropertyId:
        getter = provider->lpVtbl->get_LastSelectedItem;
        break;
    case UIA_Selection2CurrentSelectedItemPropertyId:
        getter = provider->lpVtbl->get_CurrentSelectedItem;
        break;
    case UIA_Selection2ItemCountPropertyId:
    {
        int count = 0;

        hr = ISelectionProvider2_get_ItemCount(provider, &count);
        if (SUCCEEDED(hr))
            variant_init_i4(out, count);
        return hr;
    }
    default:
        return E_INVALIDARG;
    }

    hr = getter(provider, &item);
    if (SUCCEEDED(hr) && item)
        return get_variant_for_elprov_node(item, nested, refuse_hwnd_providers, out);
    if (item)
        IRawElementProviderSimple_Release(item);
    return hr;
}

static HRESULT get_table_pattern_prop_val(IUnknown *provider, PROPERTYID id, VARIANT *out)
{
    SAFEARRAY *headers = NULL;
    enum RowOrColumnMajor major = RowOrColumnMajor_Indeterminate;
    HRESULT hr;

    if (id == UIA_TableRowOrColumnMajorPropertyId)
    {
        hr = ITableProvider_get_RowOrColumnMajor((ITableProvider *)provider, &major);
        if (SUCCEEDED(hr))
            variant_init_i4(out, major);
        return hr;
    }

    hr = uia_get_table_headers(provider, id, &headers);
    if (SUCCEEDED(hr))
    {
        if (headers)
            create_uia_node_safearray(headers, out);
        else
        {
            V_ARRAY(out) = SafeArrayCreateVector(VT_UINT_PTR, 0, 0);
            if (V_ARRAY(out))
                V_VT(out) = VT_UINT_PTR | VT_ARRAY;
        }
    }
    SafeArrayDestroy(headers);
    return hr;
}

HRESULT uia_get_multiple_view_property(IMultipleViewProvider *provider, PROPERTYID id, VARIANT *out)
{
    SAFEARRAY *views = NULL;
    VARTYPE type;
    int view = 0;
    HRESULT hr;

    if (id == UIA_MultipleViewCurrentViewPropertyId)
    {
        hr = IMultipleViewProvider_get_CurrentView(provider, &view);
        if (SUCCEEDED(hr))
            variant_init_i4(out, view);
        return hr;
    }

    hr = IMultipleViewProvider_GetSupportedViews(provider, &views);
    if (FAILED(hr))
    {
        SafeArrayDestroy(views);
        return hr;
    }

    if (views)
    {
        if (FAILED(SafeArrayGetVartype(views, &type)) || type != VT_I4)
        {
            SafeArrayDestroy(views);
            return E_INVALIDARG;
        }
    }
    else if (!(views = SafeArrayCreateVector(VT_I4, 0, 0)))
        return E_OUTOFMEMORY;

    V_VT(out) = VT_I4 | VT_ARRAY;
    V_ARRAY(out) = views;
    return S_OK;
}

HRESULT uia_get_transform_property(ITransformProvider *provider, PROPERTYID id, VARIANT *out)
{
    BOOL capability = FALSE;
    HRESULT hr;

    switch (id)
    {
    case UIA_TransformCanMovePropertyId:
        hr = ITransformProvider_get_CanMove(provider, &capability);
        break;
    case UIA_TransformCanResizePropertyId:
        hr = ITransformProvider_get_CanResize(provider, &capability);
        break;
    case UIA_TransformCanRotatePropertyId:
        hr = ITransformProvider_get_CanRotate(provider, &capability);
        break;
    default:
        return E_INVALIDARG;
    }

    if (SUCCEEDED(hr))
        variant_init_bool(out, capability);
    return hr;
}

HRESULT uia_get_window_property(IWindowProvider *provider, PROPERTYID id, VARIANT *out)
{
    enum WindowInteractionState interaction = WindowInteractionState_Running;
    enum WindowVisualState visual = WindowVisualState_Normal;
    BOOL capability = FALSE;
    HRESULT hr;

    switch (id)
    {
    case UIA_WindowCanMaximizePropertyId:
        hr = IWindowProvider_get_CanMaximize(provider, &capability);
        break;
    case UIA_WindowCanMinimizePropertyId:
        hr = IWindowProvider_get_CanMinimize(provider, &capability);
        break;
    case UIA_WindowIsModalPropertyId:
        hr = IWindowProvider_get_IsModal(provider, &capability);
        break;
    case UIA_WindowIsTopmostPropertyId:
        hr = IWindowProvider_get_IsTopmost(provider, &capability);
        break;
    case UIA_WindowWindowVisualStatePropertyId:
        hr = IWindowProvider_get_WindowVisualState(provider, &visual);
        if (SUCCEEDED(hr))
            variant_init_i4(out, visual);
        return hr;
    case UIA_WindowWindowInteractionStatePropertyId:
        hr = IWindowProvider_get_WindowInteractionState(provider, &interaction);
        if (SUCCEEDED(hr))
            variant_init_i4(out, interaction);
        return hr;
    default:
        return E_INVALIDARG;
    }

    if (SUCCEEDED(hr))
        variant_init_bool(out, capability);
    return hr;
}

static HRESULT uia_provider_get_pattern_prop_val(struct uia_provider *prov,
        const struct uia_prop_info *prop_info, VARIANT *ret_val)
{
    IUnknown *pattern_prov;
    HRESULT hr;

    hr = get_provider_pattern(prov, prop_info->pattern_id, &pattern_prov);
    if (FAILED(hr) || !pattern_prov)
        return hr;

    if (prop_info->prop_type == PROP_TYPE_PATTERN_AVAILABILITY)
    {
        variant_init_bool(ret_val, TRUE);
        IUnknown_Release(pattern_prov);
        return S_OK;
    }

    if (prop_info->pattern_id == UIA_LegacyIAccessiblePatternId)
        get_legacy_pattern_prop_val((ILegacyIAccessibleProvider *)pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->prop_id == UIA_ToggleToggleStatePropertyId)
    {
        enum ToggleState state;

        if (SUCCEEDED(IToggleProvider_get_ToggleState((IToggleProvider *)pattern_prov, &state)))
            variant_init_i4(ret_val, state);
    }
    else if (prop_info->prop_id == UIA_DockDockPositionPropertyId)
    {
        enum DockPosition position = DockPosition_None;

        hr = IDockProvider_get_DockPosition((IDockProvider *)pattern_prov, &position);
        if (SUCCEEDED(hr))
            variant_init_i4(ret_val, position);
    }
    else if (prop_info->prop_id == UIA_ExpandCollapseExpandCollapseStatePropertyId)
    {
        enum ExpandCollapseState state;

        hr = IExpandCollapseProvider_get_ExpandCollapseState((IExpandCollapseProvider *)pattern_prov, &state);
        if (SUCCEEDED(hr))
            variant_init_i4(ret_val, state);
    }
    else if (prop_info->pattern_id == UIA_WindowPatternId)
        hr = uia_get_window_property((IWindowProvider *)pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->pattern_id == UIA_TransformPatternId)
        hr = uia_get_transform_property((ITransformProvider *)pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->pattern_id == UIA_RangeValuePatternId)
        hr = uia_get_range_value_property((IRangeValueProvider *)pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->pattern_id == UIA_ScrollPatternId)
        hr = uia_get_scroll_property((IScrollProvider *)pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->pattern_id == UIA_GridPatternId)
    {
        int count = 0;

        hr = uia_grid_get_count((IGridProvider *)pattern_prov, prop_info->prop_id == UIA_GridRowCountPropertyId, &count);
        if (SUCCEEDED(hr))
            variant_init_i4(ret_val, count);
    }
    else if (prop_info->pattern_id == UIA_GridItemPatternId)
        hr = uia_get_grid_item_property((IGridItemProvider *)pattern_prov, prop_info->prop_id,
                prov->return_nested_node, prov->refuse_hwnd_node_providers, ret_val);
    else if (prop_info->pattern_id == UIA_SpreadsheetItemPatternId)
        hr = uia_get_spreadsheet_item_property((ISpreadsheetItemProvider *)pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->pattern_id == UIA_DragPatternId || prop_info->pattern_id == UIA_DropTargetPatternId)
        hr = uia_get_dragdrop_property(pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->pattern_id == UIA_StylesPatternId)
        hr = uia_get_styles_property((IStylesProvider *)pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->pattern_id == UIA_AnnotationPatternId)
        hr = uia_get_annotation_property((IAnnotationProvider *)pattern_prov, prop_info->prop_id,
                prov->return_nested_node, prov->refuse_hwnd_node_providers, ret_val);
    else if (prop_info->pattern_id == UIA_TablePatternId || prop_info->pattern_id == UIA_TableItemPatternId)
        hr = get_table_pattern_prop_val(pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->pattern_id == UIA_SelectionPatternId)
        hr = get_selection_pattern_prop_val((ISelectionProvider *)pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->pattern_id == UIA_SelectionPattern2Id)
        hr = uia_get_selection2_property((ISelectionProvider2 *)pattern_prov, prop_info->prop_id,
                prov->return_nested_node, prov->refuse_hwnd_node_providers, ret_val);
    else if (prop_info->pattern_id == UIA_MultipleViewPatternId)
        hr = uia_get_multiple_view_property((IMultipleViewProvider *)pattern_prov, prop_info->prop_id, ret_val);
    else if (prop_info->pattern_id == UIA_ValuePatternId)
        hr = uia_get_value_property((IValueProvider *)pattern_prov, prop_info->prop_id, ret_val);

    IUnknown_Release(pattern_prov);
    return uia_is_pattern_property_error(hr) ? hr : S_OK;
}

static HRESULT WINAPI uia_provider_get_prop_val(IWineUiaProvider *iface,
        const struct uia_prop_info *prop_info, VARIANT *ret_val)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);

    TRACE("%p, %p, %p\n", iface, prop_info, ret_val);

    VariantInit(ret_val);
    switch (prop_info->prop_type)
    {
    case PROP_TYPE_ELEM_PROP:
        return uia_provider_get_elem_prop_val(prov, prop_info, ret_val);

    case PROP_TYPE_SPECIAL:
        return uia_provider_get_special_prop_val(prov, prop_info, ret_val);

    case PROP_TYPE_PATTERN_PROP:
    case PROP_TYPE_PATTERN_AVAILABILITY:
        return uia_provider_get_pattern_prop_val(prov, prop_info, ret_val);

    default:
        break;
    }

    return S_OK;
}

static HRESULT WINAPI uia_provider_get_prov_opts(IWineUiaProvider *iface, int *out_opts)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);
    enum ProviderOptions prov_opts;
    HRESULT hr;

    TRACE("%p, %p\n", iface, out_opts);

    *out_opts = 0;
    hr = IRawElementProviderSimple_get_ProviderOptions(prov->elprov, &prov_opts);
    if (SUCCEEDED(hr))
        *out_opts = prov_opts;

    return S_OK;
}

static HRESULT WINAPI uia_provider_has_parent(IWineUiaProvider *iface, BOOL *out_val)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);

    TRACE("%p, %p\n", iface, out_val);

    if (!prov->parent_check_ran)
    {
        IRawElementProviderFragment *elfrag, *elfrag2;
        HRESULT hr;

        prov->has_parent = FALSE;
        hr = IRawElementProviderSimple_QueryInterface(prov->elprov, &IID_IRawElementProviderFragment, (void **)&elfrag);
        if (SUCCEEDED(hr) && elfrag)
        {
            hr = IRawElementProviderFragment_Navigate(elfrag, NavigateDirection_Parent, &elfrag2);
            IRawElementProviderFragment_Release(elfrag);
            if (SUCCEEDED(hr) && elfrag2)
            {
                prov->has_parent = TRUE;
                IRawElementProviderFragment_Release(elfrag2);
            }
        }

        prov->parent_check_ran = TRUE;
    }

    *out_val = prov->has_parent;

    return S_OK;
}

static HRESULT WINAPI uia_provider_navigate(IWineUiaProvider *iface, int nav_dir, VARIANT *out_val)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);
    IRawElementProviderFragment *elfrag, *elfrag2;
    HRESULT hr;

    TRACE("%p, %d, %p\n", iface, nav_dir, out_val);

    VariantInit(out_val);
    hr = IRawElementProviderSimple_QueryInterface(prov->elprov, &IID_IRawElementProviderFragment, (void **)&elfrag);
    if (FAILED(hr) || !elfrag)
        return S_OK;

    hr = IRawElementProviderFragment_Navigate(elfrag, nav_dir, &elfrag2);
    IRawElementProviderFragment_Release(elfrag);
    if (SUCCEEDED(hr) && elfrag2)
    {
        IRawElementProviderSimple *elprov;

        hr = IRawElementProviderFragment_QueryInterface(elfrag2, &IID_IRawElementProviderSimple, (void **)&elprov);
        IRawElementProviderFragment_Release(elfrag2);
        if (FAILED(hr) || !elprov)
            return hr;

        hr = get_variant_for_elprov_node(elprov, prov->return_nested_node, prov->refuse_hwnd_node_providers, out_val);
        if (FAILED(hr))
            return hr;
    }

    return S_OK;
}

static HRESULT WINAPI uia_provider_get_focus(IWineUiaProvider *iface, LONG flags, VARIANT *out_val)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);
    IRawElementProviderFragmentRoot *elroot;
    IRawElementProviderFragment *elfrag;
    IRawElementProviderSimple *elprov;
    HRESULT hr;

    TRACE("%p, %#lx, %p\n", iface, flags, out_val);

    if (flags & PROV_METHOD_FLAG_RETURN_NODE_LRES)
        FIXME("PROV_METHOD_FLAG_RETURN_NODE_LRES ignored for normal providers.\n");

    VariantInit(out_val);
    hr = IRawElementProviderSimple_QueryInterface(prov->elprov, &IID_IRawElementProviderFragmentRoot, (void **)&elroot);
    if (FAILED(hr))
        return S_OK;

    hr = IRawElementProviderFragmentRoot_GetFocus(elroot, &elfrag);
    IRawElementProviderFragmentRoot_Release(elroot);
    if (FAILED(hr) || !elfrag)
        return hr;

    hr = IRawElementProviderFragment_QueryInterface(elfrag, &IID_IRawElementProviderSimple, (void **)&elprov);
    IRawElementProviderFragment_Release(elfrag);
    if (SUCCEEDED(hr))
    {
        hr = get_variant_for_elprov_node(elprov, prov->return_nested_node, prov->refuse_hwnd_node_providers, out_val);
        if (FAILED(hr))
            VariantClear(out_val);
    }

    return hr;
}

static HRESULT WINAPI uia_provider_attach_event(IWineUiaProvider *iface, LONG_PTR huiaevent)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);
    struct uia_event *event = (struct uia_event *)huiaevent;
    IRawElementProviderFragmentRoot *elroot = NULL;
    IRawElementProviderFragment *elfrag;
    SAFEARRAY *embedded_roots = NULL;
    HRESULT hr;

    TRACE("%p, %#Ix\n", iface, huiaevent);

    hr = IRawElementProviderSimple_QueryInterface(prov->elprov, &IID_IRawElementProviderFragment, (void **)&elfrag);
    if (FAILED(hr))
        return S_OK;

    hr = IRawElementProviderFragment_get_FragmentRoot(elfrag, &elroot);
    if (FAILED(hr))
        goto exit;

    /*
     * For now, we only support embedded fragment roots on providers that
     * don't represent a nested node.
     */
    if (event->scope & (TreeScope_Descendants | TreeScope_Children) && !prov->return_nested_node)
    {
        hr = IRawElementProviderFragment_GetEmbeddedFragmentRoots(elfrag, &embedded_roots);
        if (FAILED(hr))
            WARN("GetEmbeddedFragmentRoots failed with hr %#lx\n", hr);
    }

    if (elroot)
    {
        IProxyProviderWinEventHandler *winevent_handler;
        IRawElementProviderAdviseEvents *advise_events;

        if (!prov->return_nested_node && SUCCEEDED(IRawElementProviderFragmentRoot_QueryInterface(elroot,
                        &IID_IProxyProviderWinEventHandler, (void **)&winevent_handler)))
        {
            hr = uia_event_add_win_event_hwnd(event, prov->hwnd);
            if (FAILED(hr))
                WARN("Failed to add hwnd for win_event, hr %#lx\n", hr);
            IProxyProviderWinEventHandler_Release(winevent_handler);
        }
        else if (SUCCEEDED(IRawElementProviderFragmentRoot_QueryInterface(elroot, &IID_IRawElementProviderAdviseEvents,
                        (void **)&advise_events)))
        {
            hr = uia_event_add_provider_event_adviser(advise_events, event);
            IRawElementProviderAdviseEvents_Release(advise_events);
            if (FAILED(hr))
                goto exit;
        }
    }

    if (embedded_roots)
    {
        LONG lbound, elems, i;
        HUIANODE node;

        hr = get_safearray_bounds(embedded_roots, &lbound, &elems);
        if (FAILED(hr))
            goto exit;

        for (i = 0; i < elems; i++)
        {
            IRawElementProviderSimple *elprov;
            IUnknown *unk;
            LONG idx;

            idx = lbound + i;
            hr = SafeArrayGetElement(embedded_roots, &idx, &unk);
            if (FAILED(hr))
                goto exit;

            hr = IUnknown_QueryInterface(unk, &IID_IRawElementProviderSimple, (void **)&elprov);
            IUnknown_Release(unk);
            if (FAILED(hr))
                goto exit;

            hr = create_uia_node_from_elprov(elprov, &node, !prov->refuse_hwnd_node_providers, 0);
            IRawElementProviderSimple_Release(elprov);
            if (SUCCEEDED(hr))
            {
                hr = attach_event_to_uia_node(node, event);
                UiaNodeRelease(node);
                if (FAILED(hr))
                {
                    WARN("attach_event_to_uia_node failed with hr %#lx\n", hr);
                    goto exit;
                }
            }
        }
    }

exit:
    if (elroot)
        IRawElementProviderFragmentRoot_Release(elroot);
    IRawElementProviderFragment_Release(elfrag);
    SafeArrayDestroy(embedded_roots);

    return hr;
}

static HRESULT WINAPI uia_provider_respond_to_win_event(IWineUiaProvider *iface, DWORD win_event, ULONG hwnd, LONG obj_id,
        LONG child_id, IProxyProviderWinEventSink *sink)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);
    IProxyProviderWinEventHandler *handler;
    HRESULT hr;

    hr = IRawElementProviderSimple_QueryInterface(prov->elprov, &IID_IProxyProviderWinEventHandler, (void **)&handler);
    if (FAILED(hr))
        return S_OK;

    hr = IProxyProviderWinEventHandler_RespondToWinEvent(handler, win_event, UlongToHandle(hwnd), obj_id, child_id, sink);
    IProxyProviderWinEventHandler_Release(handler);

    return hr;
}

static HRESULT WINAPI uia_provider_create_node_from_prov(IWineUiaProvider *iface, LONG flags, VARIANT *ret_val)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);
    IRawElementProviderSimple *elprov;
    HRESULT hr;

    TRACE("%p, %#lx, %p\n", iface, flags, ret_val);

    if (flags & PROV_METHOD_FLAG_RETURN_NODE_LRES)
        FIXME("PROV_METHOD_FLAG_RETURN_NODE_LRES ignored for normal providers.\n");

    VariantInit(ret_val);
    hr = IRawElementProviderSimple_QueryInterface(prov->elprov, &IID_IRawElementProviderSimple, (void **)&elprov);
    if (FAILED(hr))
        return hr;

    /* get_variant_for_elprov_node will release our provider upon failure. */
    return get_variant_for_elprov_node(elprov, prov->return_nested_node, prov->refuse_hwnd_node_providers, ret_val);
}

#ifdef __LIBERNT__
static HRESULT WINAPI uia_provider_get_supported_patterns(IWineUiaProvider *iface, ULONGLONG *patterns)
{
    struct uia_provider *provider = impl_from_IWineUiaProvider(iface);
    PATTERNID id;

    *patterns = 0;
    for (id = UIA_InvokePatternId; uia_pattern_programmatic_name(id); id++)
    {
        IUnknown *pattern = NULL;
        HRESULT hr = IRawElementProviderSimple_GetPatternProvider(provider->elprov, id, &pattern);

        if (pattern)
        {
            if (SUCCEEDED(hr))
                *patterns |= (ULONGLONG)1 << (id - UIA_InvokePatternId);
            IUnknown_Release(pattern);
        }
    }
    return S_OK;
}

#endif

static HRESULT WINAPI uia_provider_get_raw_provider(IWineUiaProvider *iface, IRawElementProviderSimple **out)
{
    *out = impl_from_IWineUiaProvider(iface)->elprov;
    IRawElementProviderSimple_AddRef(*out);
    return S_OK;
}

#ifdef __LIBERNT__
static HRESULT uia_set_hwnd_focus(HWND hwnd)
{
    DWORD thread_id = GetWindowThreadProcessId(hwnd, NULL);
    DWORD current_id = GetCurrentThreadId();
    HRESULT hr;

    if (!thread_id)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (!IsWindowEnabled(hwnd))
        return S_OK;

    if (thread_id != current_id && !AttachThreadInput(current_id, thread_id, TRUE))
        return uia_get_hr_for_last_error();

    SetLastError(ERROR_SUCCESS);
    SetFocus(hwnd);
    hr = GetFocus() == hwnd ? S_OK : uia_get_hr_for_last_error();

    if (thread_id != current_id)
        AttachThreadInput(current_id, thread_id, FALSE);
    return hr;
}

static HRESULT WINAPI uia_provider_set_focus(IWineUiaProvider *iface, BOOL *handled)
{
    struct uia_provider *provider = impl_from_IWineUiaProvider(iface);
    IRawElementProviderFragment *fragment;
    HRESULT hr;

    *handled = FALSE;
    if (provider->hwnd)
    {
        enum ProviderOptions opts;

        hr = IRawElementProviderSimple_get_ProviderOptions(provider->elprov, &opts);
        if (FAILED(hr))
            return hr;

        *handled = TRUE;
        if ((opts & ProviderOptions_ServerSideProvider) && !is_msaa_provider(provider->elprov))
            return S_OK;
        return uia_set_hwnd_focus(provider->hwnd);
    }

    hr = IRawElementProviderSimple_QueryInterface(provider->elprov, &IID_IRawElementProviderFragment, (void **)&fragment);
    if (hr == E_NOINTERFACE)
        return S_OK;
    if (FAILED(hr))
        return hr;

    *handled = TRUE;
    hr = IRawElementProviderFragment_SetFocus(fragment);
    IRawElementProviderFragment_Release(fragment);
    return hr;
}

static HRESULT WINAPI uia_provider_show_context_menu(IWineUiaProvider *iface)
{
    struct uia_provider *provider = impl_from_IWineUiaProvider(iface);
    IRawElementProviderSimple2 *simple;
    HRESULT hr;

    hr = IRawElementProviderSimple_QueryInterface(provider->elprov, &IID_IRawElementProviderSimple2, (void **)&simple);
    if (hr == E_NOINTERFACE)
        return S_FALSE;
    if (FAILED(hr))
        return hr;

    hr = IRawElementProviderSimple2_ShowContextMenu(simple);
    IRawElementProviderSimple2_Release(simple);
    return SUCCEEDED(hr) || hr == E_NOTIMPL ? S_OK : hr;
}

static HRESULT WINAPI uia_provider_get_metadata_value(IWineUiaProvider *iface, int target_id,
        METADATAID metadata_id, VARIANT *out_val)
{
    struct uia_provider *provider = impl_from_IWineUiaProvider(iface);
    IRawElementProviderSimple3 *simple;
    HRESULT hr;

    VariantInit(out_val);
    hr = IRawElementProviderSimple_QueryInterface(provider->elprov, &IID_IRawElementProviderSimple3, (void **)&simple);
    if (hr == E_NOINTERFACE)
        return S_OK;
    if (FAILED(hr))
        return hr;

    hr = IRawElementProviderSimple3_GetMetadataValue(simple, target_id, metadata_id, out_val);
    IRawElementProviderSimple3_Release(simple);
    return hr;
}

static HRESULT WINAPI uia_provider_get_element_at_point(IWineUiaProvider *iface, LONG x, LONG y, VARIANT *out_val)
{
    struct uia_provider *prov = impl_from_IWineUiaProvider(iface);
    IRawElementProviderFragmentRoot *root;
    IRawElementProviderFragment *fragment = NULL;
    IRawElementProviderSimple *elprov;
    HRESULT hr;

    VariantInit(out_val);
    hr = IRawElementProviderSimple_QueryInterface(prov->elprov, &IID_IRawElementProviderFragmentRoot, (void **)&root);
    if (hr == E_NOINTERFACE)
        return S_OK;
    if (FAILED(hr))
        return hr;

    hr = IRawElementProviderFragmentRoot_ElementProviderFromPoint(root, x, y, &fragment);
    if (hr == E_NOTIMPL && is_msaa_fragment_root(root))
        hr = S_OK;
    IRawElementProviderFragmentRoot_Release(root);
    if (FAILED(hr))
    {
        if (fragment)
            IRawElementProviderFragment_Release(fragment);
        return hr;
    }
    if (!fragment)
        return S_OK;

    hr = IRawElementProviderFragment_QueryInterface(fragment, &IID_IRawElementProviderSimple, (void **)&elprov);
    IRawElementProviderFragment_Release(fragment);
    if (FAILED(hr))
        return hr;

    hr = get_variant_for_elprov_node(elprov, prov->return_nested_node, prov->refuse_hwnd_node_providers, out_val);
    if (SUCCEEDED(hr) && V_VT(out_val) == VT_EMPTY)
        return E_FAIL;
    return hr;
}
#endif

static const IWineUiaProviderVtbl uia_provider_vtbl = {
    uia_provider_QueryInterface,
    uia_provider_AddRef,
    uia_provider_Release,
    uia_provider_get_prop_val,
    uia_provider_get_prov_opts,
    uia_provider_has_parent,
    uia_provider_navigate,
    uia_provider_get_focus,
    uia_provider_attach_event,
    uia_provider_respond_to_win_event,
    uia_provider_create_node_from_prov,
#ifdef __LIBERNT__
    uia_provider_get_supported_patterns,
#endif
    uia_provider_get_pattern_provider,
    uia_provider_get_raw_provider,
#ifdef __LIBERNT__
    uia_provider_get_element_at_point,
    uia_provider_get_metadata_value,
    uia_provider_show_context_menu,
    uia_provider_set_focus,
#endif
};

static HRESULT create_wine_uia_provider(struct uia_node *node, IRawElementProviderSimple *elprov,
        int prov_type)
{
    struct uia_provider *prov = calloc(1, sizeof(*prov));

    if (!prov)
        return E_OUTOFMEMORY;

    prov->IWineUiaProvider_iface.lpVtbl = &uia_provider_vtbl;
    prov->elprov = elprov;
    prov->ref = 1;
    prov->hwnd = node->hwnd;
    node->prov[prov_type] = &prov->IWineUiaProvider_iface;
    if (!node->prov_count)
        node->creator_prov_type = prov_type;
    node->prov_count++;

    IRawElementProviderSimple_AddRef(elprov);
    return S_OK;
}

static HRESULT uia_get_providers_for_hwnd(struct uia_node *node);
HRESULT create_uia_node_from_elprov(IRawElementProviderSimple *elprov, HUIANODE *out_node,
        BOOL get_hwnd_providers, int node_flags)
{
    static const int unsupported_prov_opts = ProviderOptions_ProviderOwnsSetFocus | ProviderOptions_HasNativeIAccessible |
        ProviderOptions_UseClientCoordinates;
    enum ProviderOptions prov_opts;
    struct uia_node *node;
    int prov_type;
    HRESULT hr;

    *out_node = NULL;

    hr = IRawElementProviderSimple_get_ProviderOptions(elprov, &prov_opts);
    if (FAILED(hr))
        return hr;

    if (prov_opts & unsupported_prov_opts)
        FIXME("Ignoring unsupported ProviderOption(s) %#x\n", prov_opts & unsupported_prov_opts);

    if (prov_opts & ProviderOptions_OverrideProvider)
        prov_type = PROV_TYPE_OVERRIDE;
    else if (prov_opts & ProviderOptions_NonClientAreaProvider)
        prov_type = PROV_TYPE_NONCLIENT;
    else if (prov_opts & ProviderOptions_ServerSideProvider)
        prov_type = PROV_TYPE_MAIN;
    else if (prov_opts & ProviderOptions_ClientSideProvider)
        prov_type = PROV_TYPE_HWND;
    else
        prov_type = PROV_TYPE_MAIN;

    hr = create_uia_node(&node, node_flags);
    if (FAILED(hr))
        return hr;

#ifdef __LIBERNT__
    /* A client-side provider is first asked for its own window handle. */
    if (prov_type == PROV_TYPE_HWND)
    {
        HWND hwnd = NULL;
        VARIANT v;

        VariantInit(&v);
        hr = IRawElementProviderSimple_GetPropertyValue(elprov, UIA_NativeWindowHandlePropertyId, &v);
        if (SUCCEEDED(hr) && (V_VT(&v) == VT_I4))
            hwnd = UlongToHandle(V_I4(&v));
        VariantClear(&v);

        node->hwnd = get_hwnd_from_host_provider(elprov);
        if (!IsWindow(node->hwnd))
            node->hwnd = IsWindow(hwnd) ? hwnd : NULL;
    }
    else
#endif
    node->hwnd = get_hwnd_from_provider(elprov);

    hr = create_wine_uia_provider(node, elprov, prov_type);
    if (FAILED(hr))
    {
        free(node);
        return hr;
    }

    if (node->hwnd && get_hwnd_providers)
    {
        hr = uia_get_providers_for_hwnd(node);
        if (FAILED(hr))
            WARN("uia_get_providers_for_hwnd failed with hr %#lx\n", hr);
    }

    hr = prepare_uia_node(node);
    if (FAILED(hr))
    {
        IWineUiaNode_Release(&node->IWineUiaNode_iface);
        return hr;
    }

    *out_node = (void *)&node->IWineUiaNode_iface;

    return S_OK;
}

/***********************************************************************
 *          UiaNodeFromProvider (uiautomationcore.@)
 */
HRESULT WINAPI UiaNodeFromProvider(IRawElementProviderSimple *elprov, HUIANODE *huianode)
{
    TRACE("(%p, %p)\n", elprov, huianode);

    if (!elprov || !huianode)
        return E_INVALIDARG;

    return create_uia_node_from_elprov(elprov, huianode, TRUE, 0);
}

/*
 * UI Automation client thread functions.
 */
struct uia_client_thread
{
    CO_MTA_USAGE_COOKIE mta_cookie;
    HANDLE hthread;
    HWND hwnd;
    LONG ref;
};

struct uia_get_node_prov_args {
    LRESULT lr;
    BOOL unwrap;
};

static struct uia_client_thread client_thread;
static CRITICAL_SECTION client_thread_cs;
static CRITICAL_SECTION_DEBUG client_thread_cs_debug =
{
    0, 0, &client_thread_cs,
    { &client_thread_cs_debug.ProcessLocksList, &client_thread_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": client_thread_cs") }
};
static CRITICAL_SECTION client_thread_cs = { &client_thread_cs_debug, -1, 0, 0, 0, 0 };

#define WM_UIA_CLIENT_GET_NODE_PROV (WM_USER + 1)
#define WM_UIA_CLIENT_THREAD_STOP (WM_USER + 2)
static HRESULT create_wine_uia_nested_node_provider(struct uia_node *node, LRESULT lr, BOOL unwrap);
#ifdef __LIBERNT__
#define WM_UIA_CLIENT_GET_HWND_OVERRIDE (WM_USER + 3)
struct uia_get_hwnd_override_args {
    LRESULT lr;
    BOOL unwrap;
    HWND hwnd;
    IRawElementProviderSimple *override;
};
static void uia_client_get_hwnd_override(struct uia_get_hwnd_override_args *args);
#endif
static LRESULT CALLBACK uia_client_thread_msg_proc(HWND hwnd, UINT msg, WPARAM wparam,
        LPARAM lparam)
{
    switch (msg)
    {
    case WM_UIA_CLIENT_GET_NODE_PROV:
    {
        struct uia_get_node_prov_args *args = (struct uia_get_node_prov_args *)wparam;
        return create_wine_uia_nested_node_provider((struct uia_node *)lparam, args->lr, args->unwrap);
    }

#ifdef __LIBERNT__
    case WM_UIA_CLIENT_GET_HWND_OVERRIDE:
        uia_client_get_hwnd_override((struct uia_get_hwnd_override_args *)wparam);
        return 0;
#endif

    default:
        break;
    }

    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static DWORD WINAPI uia_client_thread_proc(void *arg)
{
    HANDLE initialized_event = arg;
    HWND hwnd;
    MSG msg;

    hwnd = CreateWindowW(L"Message", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    if (!hwnd)
    {
        WARN("CreateWindow failed: %ld\n", GetLastError());
        FreeLibraryAndExitThread(huia_module, 1);
    }

    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)uia_client_thread_msg_proc);
    client_thread.hwnd = hwnd;

    /* Initialization complete, thread can now process window messages. */
    SetEvent(initialized_event);
    TRACE("Client thread started.\n");
    while (GetMessageW(&msg, NULL, 0, 0))
    {
        if (msg.message == WM_UIA_CLIENT_THREAD_STOP)
            break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    TRACE("Shutting down UI Automation client thread.\n");

    DestroyWindow(hwnd);
    FreeLibraryAndExitThread(huia_module, 0);
}

static BOOL uia_start_client_thread(void)
{
    BOOL started = TRUE;

    EnterCriticalSection(&client_thread_cs);
    if (++client_thread.ref == 1)
    {
        HANDLE ready_event = NULL;
        HANDLE events[2];
        HMODULE hmodule;
        DWORD wait_obj;
        HRESULT hr;

        /*
         * We use CoIncrementMTAUsage here instead of CoInitialize because it
         * allows us to exit the implicit MTA immediately when the thread
         * reference count hits 0, rather than waiting for the thread to
         * shutdown and call CoUninitialize like the provider thread.
         */
        hr = CoIncrementMTAUsage(&client_thread.mta_cookie);
        if (FAILED(hr))
        {
            started = FALSE;
            goto exit;
        }

        /* Increment DLL reference count. */
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                (const WCHAR *)uia_start_client_thread, &hmodule);

        events[0] = ready_event = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (!(client_thread.hthread = CreateThread(NULL, 0, uia_client_thread_proc,
                ready_event, 0, NULL)))
        {
            FreeLibrary(hmodule);
            started = FALSE;
            goto exit;
        }

        events[1] = client_thread.hthread;
        wait_obj = WaitForMultipleObjects(2, events, FALSE, INFINITE);
        if (wait_obj != WAIT_OBJECT_0)
        {
            CloseHandle(client_thread.hthread);
            started = FALSE;
        }

exit:
        if (ready_event)
            CloseHandle(ready_event);
        if (!started)
        {
            WARN("Failed to start client thread\n");
            if (client_thread.mta_cookie)
                CoDecrementMTAUsage(client_thread.mta_cookie);
            memset(&client_thread, 0, sizeof(client_thread));
        }
    }

    LeaveCriticalSection(&client_thread_cs);
    return started;
}

static void uia_stop_client_thread(void)
{
    EnterCriticalSection(&client_thread_cs);
    if (!--client_thread.ref)
    {
        PostMessageW(client_thread.hwnd, WM_UIA_CLIENT_THREAD_STOP, 0, 0);
        CoDecrementMTAUsage(client_thread.mta_cookie);
        CloseHandle(client_thread.hthread);
        memset(&client_thread, 0, sizeof(client_thread));
    }
    LeaveCriticalSection(&client_thread_cs);
}

/*
 * IWineUiaProvider interface for nested node providers.
 *
 * Nested node providers represent an HUIANODE that resides in another
 * thread or process. We retrieve values from this HUIANODE through the
 * IWineUiaNode interface.
 */
struct uia_nested_node_provider {
    IWineUiaProvider IWineUiaProvider_iface;
    LONG ref;

    IWineUiaNode *nested_node;
};

static inline struct uia_nested_node_provider *impl_from_nested_node_IWineUiaProvider(IWineUiaProvider *iface)
{
    return CONTAINING_RECORD(iface, struct uia_nested_node_provider, IWineUiaProvider_iface);
}

static HRESULT WINAPI uia_nested_node_provider_QueryInterface(IWineUiaProvider *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IWineUiaProvider) || IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else
        return E_NOINTERFACE;

    IWineUiaProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_nested_node_provider_AddRef(IWineUiaProvider *iface)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);
    ULONG ref = InterlockedIncrement(&prov->ref);

    TRACE("%p, refcount %ld\n", prov, ref);
    return ref;
}

static ULONG WINAPI uia_nested_node_provider_Release(IWineUiaProvider *iface)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);
    ULONG ref = InterlockedDecrement(&prov->ref);

    TRACE("%p, refcount %ld\n", prov, ref);
    if (!ref)
    {
        IWineUiaNode_Release(prov->nested_node);
        uia_stop_client_thread();
        free(prov);
    }

    return ref;
}

static HRESULT WINAPI uia_nested_node_provider_get_prop_val(IWineUiaProvider *iface,
        const struct uia_prop_info *prop_info, VARIANT *ret_val)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);
    HRESULT hr;
    VARIANT v;

    TRACE("%p, %p, %p\n", iface, prop_info, ret_val);

    VariantInit(ret_val);
    if (prop_info->type == UIAutomationType_ElementArray)
    {
        FIXME("Element array property types currently unsupported for nested nodes.\n");
        return E_NOTIMPL;
    }

    hr = IWineUiaNode_get_prop_val(prov->nested_node, prop_info->guid, &v);
    if (FAILED(hr))
        return hr;

    switch (prop_info->type)
    {
    case UIAutomationType_Element:
    {
        HUIANODE node;

        hr = uia_node_from_lresult((LRESULT)V_I4(&v), &node, 0);
        if (FAILED(hr))
            return hr;

        get_variant_for_node(node, ret_val);
        VariantClear(&v);
        break;
    }

    default:
        *ret_val = v;
        break;
    }

    return S_OK;
}

static HRESULT WINAPI uia_nested_node_provider_get_prov_opts(IWineUiaProvider *iface, int *out_opts)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);

    TRACE("%p, %p\n", iface, out_opts);

    return get_prov_opts_from_node_provider(prov->nested_node, 0, out_opts);
}

static HRESULT WINAPI uia_nested_node_provider_has_parent(IWineUiaProvider *iface, BOOL *out_val)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);

    TRACE("%p, %p\n", iface, out_val);

    return get_has_parent_from_node_provider(prov->nested_node, 0, out_val);
}

static HRESULT WINAPI uia_nested_node_provider_navigate(IWineUiaProvider *iface, int nav_dir, VARIANT *out_val)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);
    HUIANODE node;
    HRESULT hr;
    VARIANT v;

    TRACE("%p, %d, %p\n", iface, nav_dir, out_val);

    VariantInit(out_val);
    hr = get_navigate_from_node_provider(prov->nested_node, 0, nav_dir, &v);
    if (FAILED(hr) || V_VT(&v) == VT_EMPTY)
        return hr;

    hr = uia_node_from_lresult((LRESULT)V_I4(&v), &node, 0);
    if (FAILED(hr))
        return hr;

    get_variant_for_node(node, out_val);
    VariantClear(&v);

    return S_OK;
}

static HRESULT WINAPI uia_nested_node_provider_get_focus(IWineUiaProvider *iface, LONG flags, VARIANT *out_val)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);
    HUIANODE node;
    HRESULT hr;
    VARIANT v;

    TRACE("%p, %#lx, %p\n", iface, flags, out_val);

    VariantInit(out_val);
    hr = get_focus_from_node_provider(prov->nested_node, 0, 0, &v);
    if (FAILED(hr) || V_VT(&v) == VT_EMPTY)
        return hr;

    if (flags & PROV_METHOD_FLAG_RETURN_NODE_LRES)
    {
        *out_val = v;
        return S_OK;
    }

    hr = uia_node_from_lresult((LRESULT)V_I4(&v), &node, 0);
    if (FAILED(hr))
        return hr;

    get_variant_for_node(node, out_val);
    VariantClear(&v);

    return S_OK;
}

static HRESULT WINAPI uia_nested_node_provider_attach_event(IWineUiaProvider *iface, LONG_PTR huiaevent)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);
    struct uia_event *event = (struct uia_event *)huiaevent;
    IWineUiaEvent *remote_event = NULL;
    HRESULT hr;

    TRACE("%p, %#Ix\n", iface, huiaevent);

    hr = IWineUiaNode_attach_event(prov->nested_node, GetCurrentProcessId(), event->event_cookie, &remote_event);
    if (FAILED(hr) || !remote_event)
        return hr;

    hr = uia_event_add_serverside_event_adviser(remote_event, event);
    IWineUiaEvent_Release(remote_event);

    return hr;
}

static HRESULT WINAPI uia_nested_node_provider_respond_to_win_event(IWineUiaProvider *iface, DWORD win_event, ULONG hwnd,
        LONG obj_id, LONG child_id, IProxyProviderWinEventSink *sink)
{
    FIXME("%p, %#lx, #%lx, %#lx, %#lx, %p: stub\n", iface, win_event, hwnd, obj_id, child_id, sink);
    /* This should not be called. */
    assert(0);
    return E_FAIL;
}

static HRESULT WINAPI uia_nested_node_provider_create_node_from_prov(IWineUiaProvider *iface, LONG flags, VARIANT *ret_val)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);
    HUIANODE node;
    HRESULT hr;
    VARIANT v;

    TRACE("%p, %#lx, %p\n", iface, flags, ret_val);

    VariantInit(ret_val);
    hr = create_node_from_node_provider(prov->nested_node, 0, 0, &v);
    if (FAILED(hr) || V_VT(&v) == VT_EMPTY)
        return hr;

    if (flags & PROV_METHOD_FLAG_RETURN_NODE_LRES)
    {
        *ret_val = v;
        return S_OK;
    }

    hr = uia_node_from_lresult((LRESULT)V_I4(&v), &node, 0);
    if (FAILED(hr))
        return hr;

    get_variant_for_node(node, ret_val);
    VariantClear(&v);

    return S_OK;
}

#ifdef __LIBERNT__
static HRESULT WINAPI uia_nested_node_provider_get_supported_patterns(IWineUiaProvider *iface, ULONGLONG *patterns)
{
    struct uia_nested_node_provider *provider = impl_from_nested_node_IWineUiaProvider(iface);

    return uia_get_supported_patterns(provider->nested_node, patterns);
}

#endif

static HRESULT WINAPI uia_nested_node_provider_get_pattern_provider(IWineUiaProvider *iface, LONG pattern_id,
        IUnknown **out)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);

    return IWineUiaNode_get_pattern_provider(prov->nested_node, pattern_id, out);
}

static HRESULT WINAPI uia_nested_node_provider_get_raw_provider(IWineUiaProvider *iface,
        IRawElementProviderSimple **out)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);

    return IWineUiaNode_get_raw_provider(prov->nested_node, out);
}

#ifdef __LIBERNT__
static HRESULT WINAPI uia_nested_node_provider_set_focus(IWineUiaProvider *iface, BOOL *handled)
{
    struct uia_nested_node_provider *provider = impl_from_nested_node_IWineUiaProvider(iface);

    return uia_set_focus_on_node(provider->nested_node, handled);
}

static HRESULT WINAPI uia_nested_node_provider_show_context_menu(IWineUiaProvider *iface)
{
    struct uia_nested_node_provider *provider = impl_from_nested_node_IWineUiaProvider(iface);

    return uia_show_context_menu(provider->nested_node);
}

static HRESULT WINAPI uia_nested_node_provider_get_metadata_value(IWineUiaProvider *iface, int target_id,
        METADATAID metadata_id, VARIANT *out_val)
{
    struct uia_nested_node_provider *provider = impl_from_nested_node_IWineUiaProvider(iface);

    return uia_get_metadata_value(provider->nested_node, target_id, metadata_id, out_val);
}

static HRESULT WINAPI uia_nested_node_provider_get_element_at_point(IWineUiaProvider *iface, LONG x, LONG y,
        VARIANT *out_val)
{
    struct uia_nested_node_provider *prov = impl_from_nested_node_IWineUiaProvider(iface);
    HUIANODE node;
    HRESULT hr;
    VARIANT v;

    VariantInit(out_val);
    hr = get_point_from_node_provider(prov->nested_node, 0, x, y, &v);
    if (FAILED(hr) || V_VT(&v) == VT_EMPTY)
        return hr;

    hr = uia_node_from_lresult((LRESULT)V_I4(&v), &node, 0);
    if (SUCCEEDED(hr))
        get_variant_for_node(node, out_val);
    return hr;
}
#endif

static const IWineUiaProviderVtbl uia_nested_node_provider_vtbl = {
    uia_nested_node_provider_QueryInterface,
    uia_nested_node_provider_AddRef,
    uia_nested_node_provider_Release,
    uia_nested_node_provider_get_prop_val,
    uia_nested_node_provider_get_prov_opts,
    uia_nested_node_provider_has_parent,
    uia_nested_node_provider_navigate,
    uia_nested_node_provider_get_focus,
    uia_nested_node_provider_attach_event,
    uia_nested_node_provider_respond_to_win_event,
    uia_nested_node_provider_create_node_from_prov,
#ifdef __LIBERNT__
    uia_nested_node_provider_get_supported_patterns,
#endif
    uia_nested_node_provider_get_pattern_provider,
    uia_nested_node_provider_get_raw_provider,
#ifdef __LIBERNT__
    uia_nested_node_provider_get_element_at_point,
    uia_nested_node_provider_get_metadata_value,
    uia_nested_node_provider_show_context_menu,
    uia_nested_node_provider_set_focus,
#endif
};

static BOOL is_nested_node_provider(IWineUiaProvider *iface)
{
    if (iface->lpVtbl == &uia_nested_node_provider_vtbl)
        return TRUE;

    return FALSE;
}

static HRESULT create_wine_uia_nested_node_provider(struct uia_node *node, LRESULT lr,
        BOOL unwrap)
{
    IWineUiaProvider *provider_iface = NULL;
    struct uia_nested_node_provider *prov;
    IWineUiaNode *nested_node;
    int prov_opts, prov_type;
    DWORD git_cookie;
    HRESULT hr;

    hr = ObjectFromLresult(lr, &IID_IWineUiaNode, 0, (void **)&nested_node);
    if (FAILED(hr))
    {
        uia_stop_client_thread();
        return hr;
    }

    hr = get_prov_opts_from_node_provider(nested_node, 0, &prov_opts);
    if (FAILED(hr))
    {
        WARN("Failed to get provider options for node %p with hr %#lx\n", nested_node, hr);
        IWineUiaNode_Release(nested_node);
        uia_stop_client_thread();
        return hr;
    }

    /* Nested nodes can only serve as override or main providers. */
    if (prov_opts & ProviderOptions_OverrideProvider)
        prov_type = PROV_TYPE_OVERRIDE;
    else
        prov_type = PROV_TYPE_MAIN;

    if (node->prov[prov_type])
    {
        TRACE("Already have a provider of type %d for this node.\n", prov_type);
        IWineUiaNode_Release(nested_node);
        uia_stop_client_thread();
        return S_OK;
    }

    /*
     * If we're retrieving a node from an HWND that belongs to the same thread
     * as the client making the request, return a normal provider instead of a
     * nested node provider.
     */
    if (unwrap)
    {
        struct uia_node *node_data = unsafe_impl_from_IWineUiaNode(nested_node);
        struct uia_provider *prov_data;

        if (node_data)
        {
            provider_iface = node_data->prov[get_node_provider_type_at_idx(node_data, 0)];
            git_cookie = 0;

            IWineUiaProvider_AddRef(provider_iface);
            prov_data = impl_from_IWineUiaProvider(provider_iface);
            prov_data->refuse_hwnd_node_providers = FALSE;
            prov_data->return_nested_node = FALSE;
            prov_data->parent_check_ran = FALSE;

            IWineUiaNode_Release(nested_node);
            uia_stop_client_thread();
        }
        else
            unwrap = FALSE;
    }
    if (!unwrap)
    {
        prov = calloc(1, sizeof(*prov));
        if (!prov)
        {
            IWineUiaNode_Release(nested_node);
            uia_stop_client_thread();
            return E_OUTOFMEMORY;
        }

        prov->IWineUiaProvider_iface.lpVtbl = &uia_nested_node_provider_vtbl;
        prov->nested_node = nested_node;
        prov->ref = 1;
        provider_iface = &prov->IWineUiaProvider_iface;

        /*
         * We need to use the GIT on all nested node providers so that our
         * IWineUiaNode proxy is used in the correct apartment.
         */
        hr = register_interface_in_git((IUnknown *)(IUnknown *)&prov->IWineUiaProvider_iface,
                &IID_IWineUiaProvider, &git_cookie);
        if (FAILED(hr))
        {
            IWineUiaProvider_Release(&prov->IWineUiaProvider_iface);
            return hr;
        }

        if (!node->hwnd)
        {
            ULONG hwnd;

            hr = IWineUiaNode_get_hwnd(nested_node, &hwnd);
            if (SUCCEEDED(hr))
                node->hwnd = UlongToHandle(hwnd);
        }
    }

    node->prov[prov_type] = provider_iface;
    node->git_cookie[prov_type] = git_cookie;
    if (!node->prov_count)
        node->creator_prov_type = prov_type;
    node->prov_count++;

    return S_OK;
}

HRESULT uia_node_from_lresult(LRESULT lr, HUIANODE *huianode, int node_flags)
{
    struct uia_node *node;
    HRESULT hr;

    *huianode = NULL;

    hr = create_uia_node(&node, node_flags);
    if (FAILED(hr))
    {
        uia_node_lresult_release(lr);
        return hr;
    }

    uia_start_client_thread();
    hr = create_wine_uia_nested_node_provider(node, lr, FALSE);
    if (FAILED(hr))
    {
        free(node);
        return hr;
    }

    if (node->hwnd)
    {
        hr = uia_get_providers_for_hwnd(node);
        if (FAILED(hr))
            WARN("uia_get_providers_for_hwnd failed with hr %#lx\n", hr);
    }

    hr = prepare_uia_node(node);
    if (FAILED(hr))
    {
        IWineUiaNode_Release(&node->IWineUiaNode_iface);
        return hr;
    }

    *huianode = (void *)&node->IWineUiaNode_iface;

    return hr;
}

void uia_node_lresult_release(LRESULT lr)
{
    IWineUiaNode *node;

    if (lr && SUCCEEDED(ObjectFromLresult(lr, &IID_IWineUiaNode, 0, (void **)&node)))
        IWineUiaNode_Release(node);
}

/*
 * UiaNodeFromHandle is expected to work even if the calling thread hasn't
 * initialized COM. We marshal our node on a separate thread that initializes
 * COM for this reason.
 */
static HRESULT uia_get_provider_from_hwnd(struct uia_node *node)
{
    struct uia_get_node_prov_args args;

    if (!uia_start_client_thread())
        return E_FAIL;

    args.lr = SendMessageW(node->hwnd, WM_GETOBJECT, 0, UiaRootObjectId);
    if (!args.lr)
    {
        BOOL window_exists = IsWindow(node->hwnd);

        uia_stop_client_thread();
        return window_exists ? S_FALSE : UIA_E_ELEMENTNOTAVAILABLE;
    }

    args.unwrap = GetCurrentThreadId() == GetWindowThreadProcessId(node->hwnd, NULL);
    return SendMessageW(client_thread.hwnd, WM_UIA_CLIENT_GET_NODE_PROV, (WPARAM)&args, (LPARAM)node);
}

HRESULT create_uia_node_from_hwnd(HWND hwnd, HUIANODE *out_node, int node_flags)
{
    struct uia_node *node;
    HRESULT hr;

    if (!out_node)
        return E_INVALIDARG;

    *out_node = NULL;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;

#ifdef __LIBERNT__
    {
        CO_MTA_USAGE_COOKIE mta_cookie = NULL;

        /* The providers of the window are gathered inside the implicit MTA. */
        hr = CoIncrementMTAUsage(&mta_cookie);
        if (FAILED(hr))
            return hr;

        hr = create_uia_node(&node, node_flags);
        if (SUCCEEDED(hr))
        {
            node->hwnd = hwnd;
            hr = uia_get_providers_for_hwnd(node);
            if (FAILED(hr))
                free(node);
            else
            {
                hr = prepare_uia_node(node);
                if (FAILED(hr))
                    IWineUiaNode_Release(&node->IWineUiaNode_iface);
            }
        }

        CoDecrementMTAUsage(mta_cookie);
        if (FAILED(hr))
            return hr;
    }
#else
    hr = create_uia_node(&node, node_flags);
    if (FAILED(hr))
        return hr;

    node->hwnd = hwnd;
    hr = uia_get_providers_for_hwnd(node);
    if (FAILED(hr))
    {
        free(node);
        return hr;
    }

    hr = prepare_uia_node(node);
    if (FAILED(hr))
    {
        IWineUiaNode_Release(&node->IWineUiaNode_iface);
        return hr;
    }
#endif

    *out_node = (void *)&node->IWineUiaNode_iface;

    return S_OK;
}

/***********************************************************************
 *          UiaNodeFromHandle (uiautomationcore.@)
 */
HRESULT WINAPI UiaNodeFromHandle(HWND hwnd, HUIANODE *huianode)
{
    TRACE("(%p, %p)\n", hwnd, huianode);

    return create_uia_node_from_hwnd(hwnd, huianode, 0);
}

/***********************************************************************
 *          UiaGetRootNode (uiautomationcore.@)
 */
HRESULT WINAPI UiaGetRootNode(HUIANODE *huianode)
{
    TRACE("(%p)\n", huianode);

    return UiaNodeFromHandle(GetDesktopWindow(), huianode);
}

#ifdef __LIBERNT__
static HWND uia_hwnd_from_point(POINT pt)
{
    HWND desktop = GetDesktopWindow(), parent = desktop, child;
    POINT relative;

    for (;;)
    {
        relative = pt;
        if (parent != desktop && !ScreenToClient(parent, &relative))
            break;
        child = ChildWindowFromPointEx(parent, relative, CWP_SKIPINVISIBLE | CWP_SKIPTRANSPARENT);
        if (!child || child == parent)
            break;
        parent = child;
    }

    if (parent != desktop && !IsWindowEnabled(parent))
        return parent;
    return WindowFromPhysicalPoint(pt);
}

HRESULT uia_node_from_point(POINT pt, HUIANODE *out_node)
{
    HWND hwnd = uia_hwnd_from_point(pt);
    struct uia_node *node;
    HUIANODE hwnd_node;
    HRESULT hr;
    int i;

    *out_node = NULL;
    if (!hwnd || hwnd == GetDesktopWindow())
        return UiaGetRootNode(out_node);

    hr = UiaNodeFromHandle(hwnd, &hwnd_node);
    if (FAILED(hr))
        return hr;

    node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)hwnd_node);
    for (i = 0; i < node->prov_count; i++)
    {
        int type = get_node_provider_type_at_idx(node, i);
        VARIANT hit;

        if (type != PROV_TYPE_OVERRIDE && type != PROV_TYPE_MAIN)
            continue;

        hr = get_point_from_node_provider(&node->IWineUiaNode_iface, i, pt.x, pt.y, &hit);
        if (FAILED(hr) || V_VT(&hit) != VT_EMPTY)
        {
            if (SUCCEEDED(hr))
                hr = UiaHUiaNodeFromVariant(&hit, out_node);
            VariantClear(&hit);
            UiaNodeRelease(hwnd_node);
            return hr;
        }
    }

    *out_node = hwnd_node;
    return S_OK;
}

HRESULT WINAPI UiaNodeFromPoint(double x, double y, struct UiaCacheRequest *cache_req, SAFEARRAY **out_req,
        BSTR *tree_struct)
{
    HUIANODE node;
    POINT point;
    HRESULT hr;

    if (!cache_req || !out_req || !tree_struct)
        return E_INVALIDARG;
    *out_req = NULL;
    *tree_struct = NULL;
    if (!(x >= (LONG)MINLONG && x <= MAXLONG && y >= (LONG)MINLONG && y <= MAXLONG))
        return E_INVALIDARG;

    point.x = (LONG)x;
    point.y = (LONG)y;
    hr = uia_node_from_point(point, &node);
    if (SUCCEEDED(hr))
    {
        hr = UiaGetUpdatedCache(node, cache_req, NormalizeState_View, NULL, out_req, tree_struct);
        UiaNodeRelease(node);
    }
    return hr;
}
#endif

/***********************************************************************
 *          UiaHasServerSideProvider (uiautomationcore.@)
 */
BOOL WINAPI UiaHasServerSideProvider(HWND hwnd)
{
    HUIANODE node = NULL;
    HRESULT hr;

    TRACE("(%p)\n", hwnd);

    hr = create_uia_node_from_hwnd(hwnd, &node, NODE_FLAG_NO_PREPARE | NODE_FLAG_IGNORE_CLIENTSIDE_HWND_PROVS);
    UiaNodeRelease(node);

    return SUCCEEDED(hr);
}

static HRESULT get_focused_uia_node(HUIANODE in_node, HUIANODE *out_node)
{
    struct uia_node *node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)in_node);
    const BOOL desktop_node = (node->hwnd == GetDesktopWindow());
    HRESULT hr = S_OK;
    VARIANT v;
    int i;

    *out_node = NULL;
    VariantInit(&v);
    for (i = 0; i < node->prov_count; i++)
    {
        /*
         * When getting focus from nodes other than the desktop, we ignore
         * both the node's creator provider and its HWND provider. This avoids
         * the problem of returning the same provider twice from GetFocus.
         */
        if (!desktop_node && ((i == node->creator_prov_idx) ||
                    (get_node_provider_type_at_idx(node, i) == PROV_TYPE_HWND)))
            continue;

        hr = get_focus_from_node_provider(&node->IWineUiaNode_iface, i, 0, &v);
        if (FAILED(hr))
            break;

        if (V_VT(&v) != VT_EMPTY)
        {
            hr = UiaHUiaNodeFromVariant(&v, out_node);
            if (FAILED(hr))
                *out_node = NULL;
            break;
        }
    }

    return hr;
}

/***********************************************************************
 *          UiaNodeFromFocus (uiautomationcore.@)
 */
HRESULT uia_node_from_focus(struct UiaCacheRequest *cache_req, SAFEARRAY **out_req, BSTR *tree_struct)
{
    HUIANODE node, node2;
    HRESULT hr;

    TRACE("(%p, %p, %p)\n", cache_req, out_req, tree_struct);

    if (!cache_req || !out_req || !tree_struct)
        return E_INVALIDARG;

    *out_req = NULL;
    *tree_struct = NULL;

    hr = UiaGetRootNode(&node);
    if (FAILED(hr))
        return hr;

    while (1)
    {
        hr = get_focused_uia_node(node, &node2);
        if (FAILED(hr))
            goto exit;

        if (!node2)
            break;

        UiaNodeRelease(node);
        node = node2;
    }

    hr = uia_get_updated_cache(node, cache_req, NormalizeState_View, NULL, out_req, tree_struct);
    if (FAILED(hr))
        WARN("UiaGetUpdatedCache failed with hr %#lx\n", hr);
exit:
    UiaNodeRelease(node);

    return hr;
}

/***********************************************************************
 *          UiaNodeRelease (uiautomationcore.@)
 */
BOOL WINAPI UiaNodeRelease(HUIANODE huianode)
{
    struct uia_node *node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)huianode);

    TRACE("(%p)\n", huianode);

    if (!node)
        return FALSE;

    IWineUiaNode_Release(&node->IWineUiaNode_iface);
    return TRUE;
}

HRESULT WINAPI UiaSetFocus(HUIANODE huianode)
{
#ifdef __LIBERNT__
    struct uia_node *node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)huianode);
    BOOL handled;

    TRACE("%p\n", huianode);

    if (!node)
        return E_INVALIDARG;

    return uia_set_focus_on_node(&node->IWineUiaNode_iface, &handled);
#else
    FIXME("%p: stub\n", huianode);
    return E_NOTIMPL;
#endif
}

static HRESULT get_prop_val_from_node(struct uia_node *node,
        const struct uia_prop_info *prop_info, VARIANT *v)
{
    HRESULT hr = S_OK;
    int i;

    VariantInit(v);
    for (i = 0; i < node->prov_count; i++)
    {
        hr = get_prop_val_from_node_provider(&node->IWineUiaNode_iface, prop_info, i, v);
        if (FAILED(hr) || V_VT(v) != VT_EMPTY)
            break;
    }

    return hr;
}

#ifdef __LIBERNT__
static HRESULT get_localized_control_type(struct uia_node *node, VARIANT *out_val)
{
    const struct uia_prop_info *control_type = uia_prop_info_from_id(UIA_ControlTypePropertyId);
    const WCHAR *label;
    HRESULT hr;
    VARIANT type;
    int i, length;
    HMODULE module;

    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (const WCHAR *)&huia_module, &module))
        return HRESULT_FROM_WIN32(GetLastError());

    for (i = 0; i < node->prov_count; i++)
    {
        hr = get_prop_val_from_node_provider(&node->IWineUiaNode_iface, control_type, i, &type);
        if (FAILED(hr))
            return hr;

        if (V_VT(&type) != VT_I4 || !uia_control_type_info_from_id(V_I4(&type)))
        {
            VariantClear(&type);
            continue;
        }

        length = LoadStringW(module, V_I4(&type), (WCHAR *)&label, 0);
        if (!length)
            continue;

        V_BSTR(out_val) = SysAllocStringLen(label, length);
        if (!V_BSTR(out_val))
            return E_OUTOFMEMORY;
        V_VT(out_val) = VT_BSTR;
        break;
    }
    return S_OK;
}
#endif

/***********************************************************************
 *          UiaGetPropertyValue (uiautomationcore.@)
 */
HRESULT WINAPI UiaGetPropertyValue(HUIANODE huianode, PROPERTYID prop_id, VARIANT *out_val)
{
    struct uia_node *node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)huianode);
    const struct uia_prop_info *prop_info;
    HRESULT hr;
    VARIANT v;

    TRACE("(%p, %d, %p)\n", huianode, prop_id, out_val);

    if (!node || !out_val)
        return E_INVALIDARG;

    V_VT(out_val) = VT_UNKNOWN;
    UiaGetReservedNotSupportedValue(&V_UNKNOWN(out_val));

    prop_info = uia_prop_info_from_id(prop_id);
    if (!prop_info)
        return E_INVALIDARG;

    if (!prop_info->type)
    {
        FIXME("No type info for prop_id %d\n", prop_id);
        return E_NOTIMPL;
    }

    switch (prop_id)
    {
    case UIA_RuntimeIdPropertyId:
    {
        SAFEARRAY *sa;

        hr = UiaGetRuntimeId(huianode, &sa);
        if (SUCCEEDED(hr) && sa)
        {
            V_VT(out_val) = VT_I4 | VT_ARRAY;
            V_ARRAY(out_val) = sa;
        }
        return S_OK;
    }

    case UIA_ProviderDescriptionPropertyId:
        hr = get_node_provider_description_string(node, &v);
        if (SUCCEEDED(hr) && (V_VT(&v) == VT_BSTR))
            *out_val = v;
        return hr;

    default:
        break;
    }

    hr = get_prop_val_from_node(node, prop_info, &v);
#ifdef __LIBERNT__
    if (SUCCEEDED(hr) && V_VT(&v) == VT_EMPTY && prop_id == UIA_LocalizedControlTypePropertyId)
    {
        hr = get_localized_control_type(node, &v);
        if (FAILED(hr))
            return hr;
    }
#endif
    if (SUCCEEDED(hr) && V_VT(&v) != VT_EMPTY)
    {
        /*
         * ElementArray types come back as an array of pointers to prevent the
         * HUIANODEs from getting marshaled. We need to convert them to
         * VT_UNKNOWN here.
         */
        if (prop_info->type == UIAutomationType_ElementArray)
        {
            uia_node_ptr_to_unk_safearray(&v);
            if (V_VT(&v) != VT_EMPTY)
                *out_val = v;
        }
        else
            *out_val = v;
    }

    return hr;
}

enum fragment_root_prov_type_ids {
    FRAGMENT_ROOT_NONCLIENT_TYPE_ID = 0x03,
    FRAGMENT_ROOT_MAIN_TYPE_ID      = 0x04,
    FRAGMENT_ROOT_OVERRIDE_TYPE_ID  = 0x05,
};

static SAFEARRAY *append_uia_runtime_id(SAFEARRAY *sa, HWND hwnd, enum ProviderOptions root_opts)
{
    LONG i, idx, lbound, elems;
    SAFEARRAY *sa2, *ret;
    HRESULT hr;
    int val;

    ret = sa2 = NULL;
    hr = get_safearray_bounds(sa, &lbound, &elems);
    if (FAILED(hr))
        goto exit;

    /* elems includes the UiaAppendRuntimeId value, so we only add 2. */
    if (!(sa2 = SafeArrayCreateVector(VT_I4, 0, elems + 2)))
        goto exit;

    hr = write_runtime_id_base(sa2, hwnd);
    if (FAILED(hr))
        goto exit;

    if (root_opts & ProviderOptions_NonClientAreaProvider)
        val = FRAGMENT_ROOT_NONCLIENT_TYPE_ID;
    else if (root_opts & ProviderOptions_OverrideProvider)
        val = FRAGMENT_ROOT_OVERRIDE_TYPE_ID;
    else
        val = FRAGMENT_ROOT_MAIN_TYPE_ID;

    idx = 2;
    hr = SafeArrayPutElement(sa2, &idx, &val);
    if (FAILED(hr))
        goto exit;

    for (i = 0; i < (elems - 1); i++)
    {
        idx = (lbound + 1) + i;
        hr = SafeArrayGetElement(sa, &idx, &val);
        if (FAILED(hr))
            goto exit;

        idx = (3 + i);
        hr = SafeArrayPutElement(sa2, &idx, &val);
        if (FAILED(hr))
            goto exit;
    }

    ret = sa2;

exit:

    if (!ret)
        SafeArrayDestroy(sa2);

    SafeArrayDestroy(sa);
    return ret;
}

/***********************************************************************
 *          UiaGetRuntimeId (uiautomationcore.@)
 */
HRESULT WINAPI UiaGetRuntimeId(HUIANODE huianode, SAFEARRAY **runtime_id)
{
    const struct uia_prop_info *prop_info = uia_prop_info_from_id(UIA_RuntimeIdPropertyId);
    struct uia_node *node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)huianode);
    HRESULT hr;

    TRACE("(%p, %p)\n", huianode, runtime_id);

    if (!node || !runtime_id)
        return E_INVALIDARG;

    *runtime_id = NULL;

    /* Provide an HWND based runtime ID if the node has an HWND. */
    if (node->hwnd)
    {
        SAFEARRAY *sa;

        if (!(sa = SafeArrayCreateVector(VT_I4, 0, 2)))
            return E_FAIL;

        hr = write_runtime_id_base(sa, node->hwnd);
        if (FAILED(hr))
        {
            SafeArrayDestroy(sa);
            return hr;
        }

        *runtime_id = sa;
        return S_OK;
    }
    else
    {
        VARIANT v;

        hr = get_prop_val_from_node(node, prop_info, &v);
        if (FAILED(hr))
        {
            VariantClear(&v);
            return hr;
        }

        if (V_VT(&v) == (VT_I4 | VT_ARRAY))
            *runtime_id = V_ARRAY(&v);
    }

    return S_OK;
}

/***********************************************************************
 *          UiaHUiaNodeFromVariant (uiautomationcore.@)
 */
HRESULT WINAPI UiaHUiaNodeFromVariant(VARIANT *in_val, HUIANODE *huianode)
{
    const VARTYPE expected_vt = sizeof(void *) == 8 ? VT_I8 : VT_I4;

    TRACE("(%p, %p)\n", in_val, huianode);

    if (!in_val || !huianode)
        return E_INVALIDARG;

    *huianode = NULL;
    if ((V_VT(in_val) != expected_vt) && (V_VT(in_val) != VT_UNKNOWN))
    {
        WARN("Invalid vt %d\n", V_VT(in_val));
        return E_INVALIDARG;
    }

    if (V_VT(in_val) == VT_UNKNOWN)
    {
        if (V_UNKNOWN(in_val))
            IUnknown_AddRef(V_UNKNOWN(in_val));
        *huianode = (HUIANODE)V_UNKNOWN(in_val);
    }
    else
    {
#ifdef _WIN64
        *huianode = (HUIANODE)V_I8(in_val);
#else
        *huianode = (HUIANODE)V_I4(in_val);
#endif
    }

    return S_OK;
}

#ifdef __LIBERNT__
static SAFEARRAY* WINAPI default_uia_provider_callback(HWND hwnd, enum ProviderType prov_type)
#else
static SAFEARRAY WINAPI *default_uia_provider_callback(HWND hwnd, enum ProviderType prov_type)
#endif
{
    IRawElementProviderSimple *elprov = NULL;
#ifndef __LIBERNT__
    static BOOL fixme_once;
#endif
    SAFEARRAY *sa = NULL;
    HRESULT hr;

    switch (prov_type)
    {
    case ProviderType_Proxy:
        hr = create_default_msaa_provider(hwnd, &elprov);
        if (FAILED(hr))
            WARN("Failed to create MSAA proxy provider with hr %#lx\n", hr);
        break;

    case ProviderType_NonClientArea:
#ifdef __LIBERNT__
        hr = create_nonclient_provider(hwnd, &elprov);
        if (FAILED(hr))
            WARN("create_nonclient_provider failed with hr %#lx\n", hr);
#else
        if (!fixme_once++)
            FIXME("Default ProviderType_NonClientArea provider unimplemented.\n");
#endif
        break;

    case ProviderType_BaseHwnd:
        hr = create_base_hwnd_provider(hwnd, &elprov);
        if (FAILED(hr))
            WARN("create_base_hwnd_provider failed with hr %#lx\n", hr);
        break;

    default:
        break;
    }

    if (elprov)
    {
        LONG idx = 0;

        sa = SafeArrayCreateVector(VT_UNKNOWN, 0, 1);
        if (sa)
            SafeArrayPutElement(sa, &idx, (void *)elprov);

        IRawElementProviderSimple_Release(elprov);
    }

    return sa;
}

static UiaProviderCallback *uia_provider_callback = default_uia_provider_callback;

static HRESULT uia_get_clientside_provider(struct uia_node *node, int prov_type,
        int node_prov_type)
{
    IRawElementProviderSimple *elprov;
    LONG lbound, elems;
    SAFEARRAY *sa;
    IUnknown *unk;
    VARTYPE vt;
    HRESULT hr;

    if (node->ignore_clientside_hwnd_provs)
        return S_OK;

    if (!(sa = uia_provider_callback(node->hwnd, prov_type)))
        return S_OK;

    hr = SafeArrayGetVartype(sa, &vt);
    if (FAILED(hr) || (vt != VT_UNKNOWN))
        goto exit;

    hr = get_safearray_bounds(sa, &lbound, &elems);
    if (FAILED(hr))
        goto exit;

    /* Returned SAFEARRAY can only have 1 element. */
    if (elems != 1)
    {
        WARN("Invalid element count %ld for returned SAFEARRAY\n", elems);
        goto exit;
    }

    hr = SafeArrayGetElement(sa, &lbound, &unk);
    if (FAILED(hr))
        goto exit;

    hr = IUnknown_QueryInterface(unk, &IID_IRawElementProviderSimple, (void **)&elprov);
    IUnknown_Release(unk);
    if (FAILED(hr) || !elprov)
    {
        WARN("Failed to get IRawElementProviderSimple from returned SAFEARRAY.\n");
        hr = S_OK;
        goto exit;
    }

    hr = create_wine_uia_provider(node, elprov, node_prov_type);
    IRawElementProviderSimple_Release(elprov);

exit:
    if (FAILED(hr))
        WARN("Failed to get clientside provider, hr %#lx\n", hr);
    SafeArrayDestroy(sa);
    return hr;
}

#ifdef __LIBERNT__
static IRawElementProviderSimple *uia_get_clientside_elprov(HWND hwnd, int prov_type)
{
    IRawElementProviderSimple *elprov = NULL;
    LONG lbound, elems;
    IUnknown *unk;
    SAFEARRAY *sa;
    VARTYPE vt;

    if (!(sa = uia_provider_callback(hwnd, prov_type)))
        return NULL;

    if (SUCCEEDED(SafeArrayGetVartype(sa, &vt)) && vt == VT_UNKNOWN &&
            SUCCEEDED(get_safearray_bounds(sa, &lbound, &elems)) && elems == 1 &&
            SUCCEEDED(SafeArrayGetElement(sa, &lbound, &unk)))
    {
        if (FAILED(IUnknown_QueryInterface(unk, &IID_IRawElementProviderSimple, (void **)&elprov)))
            elprov = NULL;
        IUnknown_Release(unk);
    }

    SafeArrayDestroy(sa);
    return elprov;
}

static IRawElementProviderSimple *uia_get_hwnd_override(IRawElementProviderSimple *elprov, HWND hwnd)
{
    IRawElementProviderSimple *override = NULL;
    IRawElementProviderHwndOverride *hwnd_override;

    if (FAILED(IRawElementProviderSimple_QueryInterface(elprov, &IID_IRawElementProviderHwndOverride,
            (void **)&hwnd_override)) || !hwnd_override)
        return NULL;

    if (FAILED(IRawElementProviderHwndOverride_GetOverrideProviderForHwnd(hwnd_override, hwnd, &override)))
        override = NULL;
    IRawElementProviderHwndOverride_Release(hwnd_override);
    return override;
}

static void uia_client_get_hwnd_override(struct uia_get_hwnd_override_args *args)
{
    IWineUiaNode *nested_node;
    struct uia_node *node_data;
    IWineUiaProvider *prov;

    if (SUCCEEDED(ObjectFromLresult(args->lr, &IID_IWineUiaNode, 0, (void **)&nested_node)))
    {
        node_data = args->unwrap ? unsafe_impl_from_IWineUiaNode(nested_node) : NULL;
        if (node_data && node_data->prov_count)
        {
            prov = node_data->prov[get_node_provider_type_at_idx(node_data, 0)];
            if (!is_nested_node_provider(prov))
                args->override = uia_get_hwnd_override(impl_from_IWineUiaProvider(prov)->elprov, args->hwnd);
        }
        /* TODO: ask a parent provider that lives in another thread or process for its HWND override */
        IWineUiaNode_Release(nested_node);
    }
    uia_stop_client_thread();
}

/* The providers of the parent window can supply an override provider for a child window. */
static HRESULT uia_get_override_provider_for_hwnd(struct uia_node *node)
{
    struct uia_get_hwnd_override_args args = { 0 };
    IRawElementProviderSimple *proxy;
    HWND parent;
    HRESULT hr;

    if (node->prov[PROV_TYPE_OVERRIDE] || node->ignore_clientside_hwnd_provs)
        return S_OK;

    parent = GetAncestor(node->hwnd, GA_PARENT);
    if (!parent)
        return S_OK;

    args.hwnd = node->hwnd;
    if (uia_start_client_thread())
    {
        args.lr = SendMessageW(parent, WM_GETOBJECT, 0, UiaRootObjectId);
        if (args.lr)
        {
            args.unwrap = GetCurrentThreadId() == GetWindowThreadProcessId(parent, NULL);
            SendMessageW(client_thread.hwnd, WM_UIA_CLIENT_GET_HWND_OVERRIDE, (WPARAM)&args, 0);
        }
        else
            uia_stop_client_thread();
    }

    /* The default proxies do not override the providers of child windows. */
    if (!args.override && uia_provider_callback != default_uia_provider_callback &&
            (proxy = uia_get_clientside_elprov(parent, ProviderType_Proxy)))
    {
        args.override = uia_get_hwnd_override(proxy, node->hwnd);
        IRawElementProviderSimple_Release(proxy);
    }

    if (!args.override)
        return S_OK;

    hr = create_wine_uia_provider(node, args.override, PROV_TYPE_OVERRIDE);
    IRawElementProviderSimple_Release(args.override);
    return hr;
}

#endif
static HRESULT uia_get_providers_for_hwnd(struct uia_node *node)
{
#ifndef __LIBERNT__
    static BOOL fixme_once;
#endif
    HRESULT hr;

    hr = uia_get_provider_from_hwnd(node);
    if (FAILED(hr))
        return hr;

    if (!node->prov[PROV_TYPE_MAIN])
    {
        hr = uia_get_clientside_provider(node, ProviderType_Proxy, PROV_TYPE_MAIN);
        if (FAILED(hr))
            return hr;
    }

#ifdef __LIBERNT__
    hr = uia_get_override_provider_for_hwnd(node);
    if (FAILED(hr))
        return hr;
#else
    if (!node->prov[PROV_TYPE_OVERRIDE] && !fixme_once++)
        FIXME("Override provider callback currently unimplemented.\n");
#endif

    if (!node->prov[PROV_TYPE_NONCLIENT])
    {
        int options = 0;

        if (node->prov[PROV_TYPE_MAIN])
            IWineUiaProvider_get_prov_opts(node->prov[PROV_TYPE_MAIN], &options);
        if (!(options & ProviderOptions_RefuseNonClientSupport))
        {
            hr = uia_get_clientside_provider(node, ProviderType_NonClientArea, PROV_TYPE_NONCLIENT);
            if (FAILED(hr))
                return hr;
        }
    }

    if (!node->prov[PROV_TYPE_HWND])
    {
        hr = uia_get_clientside_provider(node, ProviderType_BaseHwnd, PROV_TYPE_HWND);
        if (FAILED(hr))
            return hr;
    }

    if (!node->prov_count)
    {
        if (uia_provider_callback == default_uia_provider_callback)
            return E_NOTIMPL;
        else
            return E_FAIL;
    }

    return S_OK;
}

/***********************************************************************
 *          UiaRegisterProviderCallback (uiautomationcore.@)
 */
void WINAPI UiaRegisterProviderCallback(UiaProviderCallback *callback)
{
    TRACE("(%p)\n", callback);

    if (callback)
        uia_provider_callback = callback;
    else
        uia_provider_callback = default_uia_provider_callback;
}

BOOL uia_condition_matched(HRESULT hr)
{
    if (hr == S_FALSE)
        return FALSE;
    else
        return TRUE;
}

#ifdef __LIBERNT__
static UINT uia_bstr_c_len(BSTR string)
{
    return string ? lstrlenW(string) : 0;
}

static BOOL uia_string_condition_matches(BSTR text, BSTR value, enum PropertyConditionFlags flags)
{
    UINT text_length = uia_bstr_c_len(text), value_length = uia_bstr_c_len(value);
    BOOL ignore_case = !!(flags & PropertyConditionFlags_IgnoreCase);

    if (!value_length)
        return !text_length || (flags & PropertyConditionFlags_MatchSubstring);
    if (text_length < value_length)
        return FALSE;
    if (flags & PropertyConditionFlags_MatchSubstring)
        return FindStringOrdinal(FIND_FROMSTART, text, text_length, value, value_length, ignore_case) >= 0;
    return CompareStringOrdinal(text, text_length, value, value_length, ignore_case) == CSTR_EQUAL;
}
#endif

static HRESULT uia_property_condition_check(HUIANODE node, struct UiaPropertyCondition *prop_cond)
{
    const struct uia_prop_info *prop_info = uia_prop_info_from_id(prop_cond->PropertyId);
    HRESULT hr;
    VARIANT v;

    if (!prop_info)
        return E_INVALIDARG;

    switch (prop_info->type)
    {
    case UIAutomationType_Bool:
#ifdef __LIBERNT__
    case UIAutomationType_Int:
    case UIAutomationType_String:
#endif
    case UIAutomationType_IntArray:
        break;

    default:
        FIXME("PropertyCondition comparison unimplemented for type %#x\n", prop_info->type);
        return E_NOTIMPL;
    }

#ifdef __LIBERNT__
    if ((prop_cond->Flags & PropertyConditionFlags_MatchSubstring) && prop_info->type != UIAutomationType_String)
        return S_FALSE;
#endif

    hr = UiaGetPropertyValue(node, prop_info->prop_id, &v);
    if (FAILED(hr))
        return S_FALSE;
#ifdef __LIBERNT__
    if (V_VT(&v) == VT_UNKNOWN)
    {
        if (prop_info->type == UIAutomationType_String)
        {
            VariantClear(&v);
            V_VT(&v) = VT_BSTR;
            V_BSTR(&v) = NULL;
        }
        else if (prop_info->type == UIAutomationType_Int && prop_info->prop_type == PROP_TYPE_ELEM_PROP)
        {
            LONG default_value = 0;

            if (prop_info->prop_id == UIA_HeadingLevelPropertyId)
                default_value = HeadingLevel_None;
            else if (prop_info->prop_id == UIA_ControlTypePropertyId)
                default_value = UIA_CustomControlTypeId;
            VariantClear(&v);
            variant_init_i4(&v, default_value);
        }
    }
#endif
    if (V_VT(&v) == VT_UNKNOWN)
    {
        VariantClear(&v);
        return S_FALSE;
    }

    if (V_VT(&v) == V_VT(&prop_cond->Value))
    {
        switch (prop_info->type)
        {
        case UIAutomationType_Bool:
            if (V_BOOL(&v) == V_BOOL(&prop_cond->Value))
                hr = S_OK;
            else
                hr = S_FALSE;
            break;

#ifdef __LIBERNT__
        case UIAutomationType_Int:
            hr = V_I4(&v) == V_I4(&prop_cond->Value) ? S_OK : S_FALSE;
            break;

        case UIAutomationType_String:
            hr = uia_string_condition_matches(V_BSTR(&v), V_BSTR(&prop_cond->Value), prop_cond->Flags) ? S_OK : S_FALSE;
            break;
#endif

        case UIAutomationType_IntArray:
            if (!uia_compare_safearrays(V_ARRAY(&v), V_ARRAY(&prop_cond->Value), prop_info->type))
                hr = S_OK;
            else
                hr = S_FALSE;
            break;

        default:
            break;
        }
    }
    else
        hr = S_FALSE;

    VariantClear(&v);
    return hr;
}

HRESULT uia_condition_check(HUIANODE node, struct UiaCondition *condition)
{
    HRESULT hr;

    switch (condition->ConditionType)
    {
    case ConditionType_True:
        return S_OK;

    case ConditionType_False:
        return S_FALSE;

    case ConditionType_Not:
    {
        struct UiaNotCondition *not_cond = (struct UiaNotCondition *)condition;

        hr = uia_condition_check(node, not_cond->pConditions);
        if (FAILED(hr))
            return hr;

        if (uia_condition_matched(hr))
            return S_FALSE;
        else
            return S_OK;
    }

    case ConditionType_And:
    case ConditionType_Or:
    {
        struct UiaAndOrCondition *and_or_cond = (struct UiaAndOrCondition *)condition;
        int i;

        for (i = 0; i < and_or_cond->cConditions; i++)
        {
            hr = uia_condition_check(node, and_or_cond->ppConditions[i]);
            if (FAILED(hr))
                return hr;

            if (condition->ConditionType == ConditionType_And && !uia_condition_matched(hr))
                return S_FALSE;
            else if (condition->ConditionType == ConditionType_Or && uia_condition_matched(hr))
                return S_OK;
        }

        if (condition->ConditionType == ConditionType_Or)
            return S_FALSE;
        else
            return S_OK;
    }

    case ConditionType_Property:
        return uia_property_condition_check(node, (struct UiaPropertyCondition *)condition);

    default:
        WARN("Invalid condition type %d\n", condition->ConditionType);
        return E_INVALIDARG;
    }
}

static HRESULT uia_node_normalize(HUIANODE huianode, struct UiaCondition *cond, HUIANODE *normalized_node)
{
    struct uia_node *node = impl_from_IWineUiaNode((IWineUiaNode *)huianode);
    HRESULT hr;

    *normalized_node = NULL;
    if (cond)
    {
        hr = uia_condition_check(huianode, cond);
        if (FAILED(hr))
            return hr;

        /*
         * If our initial node doesn't match our normalization condition, need
         * to get the nearest ancestor that does.
         */
#ifdef __LIBERNT__
        if (!uia_condition_matched(hr))
        {
            /* The walk towards the root starts by checking the initial node again. */
            hr = uia_condition_check(huianode, cond);
            if (FAILED(hr))
                return hr;
            if (uia_condition_matched(hr))
            {
                *normalized_node = huianode;
                IWineUiaNode_AddRef(&node->IWineUiaNode_iface);
                return S_OK;
            }

            /* A node whose providers reported no parent when it was created is not asked again. */
            if (node->no_parent)
                return S_OK;

            return conditional_navigate_uia_node(node, NavigateDirection_Parent, cond, normalized_node);
        }
#else
        if (!uia_condition_matched(hr))
            return conditional_navigate_uia_node(node, NavigateDirection_Parent, cond, normalized_node);
#endif
    }

    *normalized_node = huianode;
    IWineUiaNode_AddRef(&node->IWineUiaNode_iface);
    return S_OK;
}

static HRESULT uia_create_pattern_object(HUIANODE node, PATTERNID id, IUnknown **out);

static HRESULT uia_write_cache_row(HUIANODE node, struct UiaCacheRequest *request, BOOL include_node,
        SAFEARRAY *data, LONG row, BOOL *node_written)
{
    LONG index[2] = {row, 0};
    BOOL has_pattern = FALSE;
    VARIANT value;
    HRESULT hr;
    int i;

    if (node_written)
        *node_written = FALSE;

    for (i = 0; i < request->cProperties; i++)
    {
        VariantInit(&value);
        hr = UiaGetPropertyValue(node, request->pProperties[i], &value);
        if (SUCCEEDED(hr) || hr == E_NOTIMPL)
        {
            index[1] = 1 + i;
            hr = SafeArrayPutElement(data, index, &value);
        }
        VariantClear(&value);
        if (FAILED(hr))
            return hr;
    }

    for (i = 0; i < request->cPatterns; i++)
    {
        IUnknown *provider = NULL;

        hr = uia_create_pattern_object(node, request->pPatterns[i], &provider);
        if (SUCCEEDED(hr) && provider)
        {
            has_pattern = TRUE;
            index[1] = 1 + request->cProperties + i;
            V_VT(&value) = VT_UNKNOWN;
            V_UNKNOWN(&value) = provider;
            hr = SafeArrayPutElement(data, index, &value);
        }
        if (provider)
            IUnknown_Release(provider);
        if (FAILED(hr))
            return hr;
    }

    if (include_node || has_pattern)
    {
        index[1] = 0;
        get_variant_for_node(node, &value);
        hr = SafeArrayPutElement(data, index, &value);
        if (FAILED(hr))
            return hr;
        if (node_written)
            *node_written = TRUE;
    }

    return S_OK;
}

#ifdef __LIBERNT__
static HRESULT uia_get_tree_cache(HUIANODE root, struct UiaCacheRequest *request, SAFEARRAY **out_req,
        BSTR *tree_struct)
{
    struct uia_node *root_node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)root);
    BOOL include_root = !!(request->Scope & TreeScope_Element), root_found = TRUE;
    BOOL include_node = (request->automationElementMode == AutomationElementMode_Full);
    struct UiaCondition *true_condition = (struct UiaCondition *)&UiaTrueCondition;
    struct UiaCondition *false_condition = (struct UiaCondition *)&UiaFalseCondition;
    struct UiaCondition *view = request->pViewCondition ? request->pViewCondition : true_condition;
    int max_depth = (request->Scope & TreeScope_Descendants) ? -1 : 1;
    struct uia_node_array nodes = {0};
    SAFEARRAYBOUND bounds[2];
    int depth = 1, i;
    HUIANODE child;
    SAFEARRAY *data = NULL;
    BOOL *node_written = NULL;
    WCHAR *cursor;
    BSTR tree = NULL;
    HRESULT hr;

    if (include_root)
    {
        hr = add_node_to_node_array(&nodes, root, 0);
        if (FAILED(hr))
            goto done;
    }
    hr = navigate_uia_node(root_node, NavigateDirection_FirstChild, &child);
    if (SUCCEEDED(hr) && child)
        hr = traverse_uia_node_tree(child, view, true_condition, false_condition, false_condition,
                TreeTraversalOptions_Default, FALSE, FALSE, &root_found, max_depth, &depth, &nodes);
    if (FAILED(hr))
        goto done;

    if (!nodes.node_count)
    {
        *tree_struct = SysAllocString(L"()");
        hr = *tree_struct ? S_OK : E_OUTOFMEMORY;
        goto done;
    }

    bounds[0].lLbound = bounds[1].lLbound = 0;
    bounds[0].cElements = nodes.node_count;
    bounds[1].cElements = 1 + request->cProperties + request->cPatterns;
    data = SafeArrayCreate(VT_VARIANT, 2, bounds);
    tree = SysAllocStringLen(NULL, 2u * nodes.node_count + (include_root ? 0 : 2));
    node_written = calloc(nodes.node_count, sizeof(*node_written));
    if (!data || !tree || !node_written)
    {
        hr = E_OUTOFMEMORY;
        goto done;
    }

    /* Rows follow preorder. Each P opens a cached element and each ) closes it. */
    cursor = tree;
    depth = 0;
    if (!include_root)
    {
        *cursor++ = '(';
        depth = 1;
    }
    for (i = 0; i < nodes.node_count; i++)
    {
        while (depth > nodes.nodes[i].depth)
        {
            *cursor++ = ')';
            depth--;
        }
        *cursor++ = 'P';
        depth++;
        hr = uia_write_cache_row(nodes.nodes[i].node, request, include_node, data, i, &node_written[i]);
        if (FAILED(hr))
            goto done;
    }
    while (depth--)
        *cursor++ = ')';
    *cursor = 0;

    /* The completed rows own the node references that were written into them. */
    for (i = 0; i < nodes.node_count; i++)
        if (node_written[i])
            IWineUiaNode_AddRef((IWineUiaNode *)nodes.nodes[i].node);

    *out_req = data;
    *tree_struct = tree;
    data = NULL;
    tree = NULL;

done:
    free(node_written);
    SafeArrayDestroy(data);
    SysFreeString(tree);
    clear_node_array(&nodes);
    return hr;
}
#endif

struct uia_pattern_object
{
    IUnknown IUnknown_iface;
    LONG ref;
    PATTERNID id;
    IUnknown *provider;
};

static struct uia_pattern_object *impl_from_pattern_object(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, struct uia_pattern_object, IUnknown_iface);
}

static HRESULT WINAPI uia_pattern_object_QueryInterface(IUnknown *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown))
        return E_NOINTERFACE;

    *out = iface;
    IUnknown_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_pattern_object_AddRef(IUnknown *iface)
{
    struct uia_pattern_object *object = impl_from_pattern_object(iface);

    return InterlockedIncrement(&object->ref);
}

static ULONG WINAPI uia_pattern_object_Release(IUnknown *iface)
{
    struct uia_pattern_object *object = impl_from_pattern_object(iface);
    ULONG ref = InterlockedDecrement(&object->ref);

    if (!ref)
    {
        IUnknown_Release(object->provider);
        free(object);
    }
    return ref;
}

static const IUnknownVtbl uia_pattern_object_vtbl =
{
    uia_pattern_object_QueryInterface,
    uia_pattern_object_AddRef,
    uia_pattern_object_Release,
};

static struct uia_pattern_object *uia_pattern_object_from_handle(HUIAPATTERNOBJECT handle)
{
    IUnknown *object = (IUnknown *)handle;

    return object && object->lpVtbl == &uia_pattern_object_vtbl ? impl_from_pattern_object(object) : NULL;
}

IUnknown *uia_pattern_object_provider(HUIAPATTERNOBJECT handle, PATTERNID id)
{
    struct uia_pattern_object *object = uia_pattern_object_from_handle(handle);

    return object && object->id == id ? object->provider : NULL;
}

static HRESULT uia_create_pattern_object(HUIANODE node, PATTERNID id, IUnknown **out)
{
    struct uia_pattern_object *object;
    IUnknown *provider = NULL;
    HRESULT hr;

    *out = NULL;
    hr = IWineUiaNode_get_pattern_provider((IWineUiaNode *)node, id, &provider);
    if (FAILED(hr) || !provider)
    {
        if (provider)
            IUnknown_Release(provider);
        return hr;
    }

    if (!(object = calloc(1, sizeof(*object))))
    {
        IUnknown_Release(provider);
        return E_OUTOFMEMORY;
    }

    object->IUnknown_iface.lpVtbl = &uia_pattern_object_vtbl;
    object->ref = 1;
    object->id = id;
    object->provider = provider;
    *out = (IUnknown *)object;
    return S_OK;
}

/***********************************************************************
 *          UiaGetUpdatedCache (uiautomationcore.@)
 */
HRESULT uia_get_updated_cache(HUIANODE huianode, struct UiaCacheRequest *cache_req, enum NormalizeState normalize_state,
        struct UiaCondition *normalize_cond, SAFEARRAY **out_req, BSTR *tree_struct)
{
    struct uia_node *node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)huianode);
    struct UiaCondition *cond;
    SAFEARRAYBOUND sabound[2];
    HUIANODE ret_node;
    BOOL include_node = TRUE;
    SAFEARRAY *sa;
    BOOL node_written = FALSE;
    BSTR tree = NULL;
    HRESULT hr;
    int i;

    TRACE("(%p, %p, %u, %p, %p, %p)\n", huianode, cache_req, normalize_state, normalize_cond, out_req, tree_struct);

    if (!node || !out_req || !tree_struct || !cache_req)
        return E_INVALIDARG;

    *tree_struct = NULL;
    *out_req = NULL;

#ifdef __LIBERNT__
    if (!cache_req->Scope || (cache_req->Scope & ~TreeScope_Subtree))
#else
    if (cache_req->Scope != TreeScope_Element)
#endif
    {
        FIXME("Unsupported cache request scope %#x\n", cache_req->Scope);
        return E_NOTIMPL;
    }

    if (cache_req->cProperties < 0 || cache_req->cPatterns < 0 ||
            cache_req->cProperties > INT_MAX - 1 - cache_req->cPatterns ||
            (cache_req->cProperties && !cache_req->pProperties) ||
            (cache_req->cPatterns && !cache_req->pPatterns))
        return E_INVALIDARG;

    for (i = 0; i < cache_req->cProperties; i++)
        if (!uia_prop_info_from_id(cache_req->pProperties[i]))
            return E_INVALIDARG;
    for (i = 0; i < cache_req->cPatterns; i++)
        if (!uia_pattern_info_from_id(cache_req->pPatterns[i]))
            return E_INVALIDARG;

    switch (normalize_state)
    {
    case NormalizeState_None:
        cond = NULL;
        break;

    case NormalizeState_View:
        cond = cache_req->pViewCondition;
        break;

    case NormalizeState_Custom:
        cond = normalize_cond;
        break;

    default:
        WARN("Invalid normalize_state %d\n", normalize_state);
        return E_INVALIDARG;
    }

    hr = uia_node_normalize(huianode, cond, &ret_node);
    if (FAILED(hr))
        return hr;

    if (!ret_node)
    {
        *tree_struct = SysAllocString(L"");
        return *tree_struct ? S_OK : E_OUTOFMEMORY;
    }

#ifdef __LIBERNT__
    if (cache_req->Scope != TreeScope_Element)
    {
        hr = uia_get_tree_cache(ret_node, cache_req, out_req, tree_struct);
        UiaNodeRelease(ret_node);
        return hr;
    }
    include_node = (cache_req->automationElementMode == AutomationElementMode_Full);
#endif

    sabound[0].cElements = 1;
    sabound[1].cElements = 1 + cache_req->cProperties + cache_req->cPatterns;
    sabound[0].lLbound = sabound[1].lLbound = 0;
    sa = SafeArrayCreate(VT_VARIANT, 2, sabound);
    tree = SysAllocString(L"P)");
    if (!sa || !tree)
    {
        hr = E_OUTOFMEMORY;
        goto failed;
    }

    hr = uia_write_cache_row(ret_node, cache_req, include_node, sa, 0, &node_written);
    if (FAILED(hr))
        goto failed;

    *out_req = sa;
    *tree_struct = tree;
    if (!node_written)
        UiaNodeRelease(ret_node);
    return S_OK;

failed:
    SysFreeString(tree);
    SafeArrayDestroy(sa);
    UiaNodeRelease(ret_node);
    return hr;
}

static void uia_cache_export_handle(VARIANT *value)
{
    UINT_PTR handle;

    if (V_VT(value) != VT_UNKNOWN)
        return;

    handle = (UINT_PTR)V_UNKNOWN(value);
    if (sizeof(handle) == sizeof(LONGLONG))
    {
        V_VT(value) = VT_I8;
        V_I8(value) = handle;
    }
    else
    {
        V_VT(value) = VT_I4;
        V_I4(value) = handle;
    }
}

HRESULT uia_cache_export_handles(const struct UiaCacheRequest *request, SAFEARRAY *cache)
{
    VARIANT *values;
    LONG lower, rows, row;
    HRESULT hr;
    int i;

    if (!cache)
        return S_OK;
    hr = get_safearray_dim_bounds(cache, 1, &lower, &rows);
    if (FAILED(hr))
        return hr;
    hr = SafeArrayAccessData(cache, (void **)&values);
    if (FAILED(hr))
        return hr;

    for (row = 0; row < rows; row++)
        uia_cache_export_handle(&values[row]);
    for (i = 0; i < request->cPatterns; i++)
    {
        VARIANT *column = values + (1 + request->cProperties + i) * (SIZE_T)rows;

        for (row = 0; row < rows; row++)
            uia_cache_export_handle(&column[row]);
    }
    SafeArrayUnaccessData(cache);
    return S_OK;
}

static HRESULT uia_export_cache(const struct UiaCacheRequest *request, SAFEARRAY **cache, BSTR *tree)
{
    HRESULT hr = uia_cache_export_handles(request, *cache);

    if (FAILED(hr))
    {
        SafeArrayDestroy(*cache);
        SysFreeString(*tree);
        *cache = NULL;
        *tree = NULL;
    }
    return hr;
}

HRESULT WINAPI UiaGetUpdatedCache(HUIANODE node, struct UiaCacheRequest *cache_req, enum NormalizeState normalize_state,
        struct UiaCondition *normalize_cond, SAFEARRAY **out_req, BSTR *tree_struct)
{
    HRESULT hr = uia_get_updated_cache(node, cache_req, normalize_state, normalize_cond, out_req, tree_struct);

    if (SUCCEEDED(hr))
        hr = uia_export_cache(cache_req, out_req, tree_struct);
    return hr;
}

HRESULT WINAPI UiaNodeFromFocus(struct UiaCacheRequest *cache_req, SAFEARRAY **out_req, BSTR *tree_struct)
{
    HRESULT hr = uia_node_from_focus(cache_req, out_req, tree_struct);

    if (SUCCEEDED(hr))
        hr = uia_export_cache(cache_req, out_req, tree_struct);
    return hr;
}

BOOL WINAPI UiaPatternRelease(HUIAPATTERNOBJECT pattern)
{
    struct uia_pattern_object *object = uia_pattern_object_from_handle(pattern);

    if (!object)
        return FALSE;

    IUnknown_Release(&object->IUnknown_iface);
    return TRUE;
}

HRESULT WINAPI UiaGetPatternProvider(HUIANODE node, PATTERNID id, HUIAPATTERNOBJECT *out)
{
    IUnknown *object;
    HRESULT hr;

    TRACE("(%p, %d, %p)\n", node, id, out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!node || !uia_pattern_info_from_id(id))
        return E_INVALIDARG;

    hr = uia_create_pattern_object(node, id, &object);
    *out = (HUIAPATTERNOBJECT)object;
    return hr;
}

HRESULT WINAPI UiaHPatternObjectFromVariant(VARIANT *value, HUIAPATTERNOBJECT *out)
{
    const VARTYPE expected_type = sizeof(void *) == 8 ? VT_I8 : VT_I4;

    TRACE("(%p, %p)\n", value, out);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!value || V_VT(value) != expected_type)
        return E_INVALIDARG;

    *out = (HUIAPATTERNOBJECT)(UINT_PTR)(expected_type == VT_I8 ? V_I8(value) : (UINT32)V_I4(value));
    return S_OK;
}

HRESULT WINAPI InvokePattern_Invoke(HUIAPATTERNOBJECT pattern)
{
    IInvokeProvider *provider = (IInvokeProvider *)uia_pattern_object_provider(pattern, UIA_InvokePatternId);

    if (!provider)
        return E_INVALIDARG;
    return IInvokeProvider_Invoke(provider);
}

HRESULT WINAPI TogglePattern_Toggle(HUIAPATTERNOBJECT pattern)
{
    IToggleProvider *provider = (IToggleProvider *)uia_pattern_object_provider(pattern, UIA_TogglePatternId);

    if (!provider)
        return E_INVALIDARG;
    return IToggleProvider_Toggle(provider);
}

HRESULT WINAPI DockPattern_SetDockPosition(HUIAPATTERNOBJECT pattern, enum DockPosition position)
{
    IDockProvider *provider = (IDockProvider *)uia_pattern_object_provider(pattern, UIA_DockPatternId);

    if (!provider)
        return E_INVALIDARG;
    return IDockProvider_SetDockPosition(provider, position);
}

HRESULT WINAPI ValuePattern_SetValue(HUIAPATTERNOBJECT pattern, LPCWSTR value)
{
    IValueProvider *provider = (IValueProvider *)uia_pattern_object_provider(pattern, UIA_ValuePatternId);

    if (!provider)
        return E_INVALIDARG;
    return IValueProvider_SetValue(provider, value);
}

HRESULT WINAPI ScrollPattern_Scroll(HUIAPATTERNOBJECT pattern, enum ScrollAmount horizontal,
        enum ScrollAmount vertical)
{
    IScrollProvider *provider = (IScrollProvider *)uia_pattern_object_provider(pattern, UIA_ScrollPatternId);

    if (!provider)
        return E_INVALIDARG;
    return IScrollProvider_Scroll(provider, horizontal, vertical);
}

HRESULT WINAPI ScrollPattern_SetScrollPercent(HUIAPATTERNOBJECT pattern, double horizontal, double vertical)
{
    IScrollProvider *provider = (IScrollProvider *)uia_pattern_object_provider(pattern, UIA_ScrollPatternId);

    if (!provider)
        return E_INVALIDARG;
    return IScrollProvider_SetScrollPercent(provider, horizontal, vertical);
}

HRESULT WINAPI SelectionItemPattern_Select(HUIAPATTERNOBJECT pattern)
{
    ISelectionItemProvider *provider = (ISelectionItemProvider *)uia_pattern_object_provider(pattern,
            UIA_SelectionItemPatternId);

    if (!provider)
        return E_INVALIDARG;
    return ISelectionItemProvider_Select(provider);
}

HRESULT WINAPI SelectionItemPattern_AddToSelection(HUIAPATTERNOBJECT pattern)
{
    ISelectionItemProvider *provider = (ISelectionItemProvider *)uia_pattern_object_provider(pattern,
            UIA_SelectionItemPatternId);

    if (!provider)
        return E_INVALIDARG;
    return ISelectionItemProvider_AddToSelection(provider);
}

HRESULT WINAPI SelectionItemPattern_RemoveFromSelection(HUIAPATTERNOBJECT pattern)
{
    ISelectionItemProvider *provider = (ISelectionItemProvider *)uia_pattern_object_provider(pattern,
            UIA_SelectionItemPatternId);

    if (!provider)
        return E_INVALIDARG;
    return ISelectionItemProvider_RemoveFromSelection(provider);
}

HRESULT WINAPI SynchronizedInputPattern_StartListening(HUIAPATTERNOBJECT pattern,
        enum SynchronizedInputType input_type)
{
    ISynchronizedInputProvider *provider = (ISynchronizedInputProvider *)uia_pattern_object_provider(pattern,
            UIA_SynchronizedInputPatternId);

    if (!provider)
        return E_INVALIDARG;
    return ISynchronizedInputProvider_StartListening(provider, input_type);
}

HRESULT WINAPI SynchronizedInputPattern_Cancel(HUIAPATTERNOBJECT pattern)
{
    ISynchronizedInputProvider *provider = (ISynchronizedInputProvider *)uia_pattern_object_provider(pattern,
            UIA_SynchronizedInputPatternId);

    if (!provider)
        return E_INVALIDARG;
    return ISynchronizedInputProvider_Cancel(provider);
}

struct uia_text_range
{
    IUnknown IUnknown_iface;
    LONG ref;
    ITextRangeProvider *provider;
};

static struct uia_text_range *impl_from_text_range(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, struct uia_text_range, IUnknown_iface);
}

static HRESULT WINAPI uia_text_range_QueryInterface(IUnknown *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown))
        return E_NOINTERFACE;

    *out = iface;
    IUnknown_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI uia_text_range_AddRef(IUnknown *iface)
{
    struct uia_text_range *range = impl_from_text_range(iface);

    return InterlockedIncrement(&range->ref);
}

static ULONG WINAPI uia_text_range_Release(IUnknown *iface)
{
    struct uia_text_range *range = impl_from_text_range(iface);
    ULONG ref = InterlockedDecrement(&range->ref);

    if (!ref)
    {
        ITextRangeProvider_Release(range->provider);
        free(range);
    }
    return ref;
}

static const IUnknownVtbl uia_text_range_vtbl =
{
    uia_text_range_QueryInterface,
    uia_text_range_AddRef,
    uia_text_range_Release,
};

static struct uia_text_range *uia_text_range_from_handle(HUIATEXTRANGE handle)
{
    IUnknown *object = (IUnknown *)handle;

    return object && object->lpVtbl == &uia_text_range_vtbl ? impl_from_text_range(object) : NULL;
}

#ifndef __LIBERNT__
static
#endif
HRESULT uia_export_text_range(HRESULT hr, ITextRangeProvider *provider, HUIATEXTRANGE *out)
{
    struct uia_text_range *range;

    if (FAILED(hr) || !provider)
    {
        if (provider)
            ITextRangeProvider_Release(provider);
        return hr;
    }
    if (!(range = calloc(1, sizeof(*range))))
    {
        ITextRangeProvider_Release(provider);
        return E_OUTOFMEMORY;
    }
    range->IUnknown_iface.lpVtbl = &uia_text_range_vtbl;
    range->ref = 1;
    range->provider = provider;
    *out = (HUIATEXTRANGE)range;
    return hr;
}

HRESULT WINAPI TextPattern_get_SupportedTextSelection(HUIAPATTERNOBJECT pattern,
        enum SupportedTextSelection *out)
{
    ITextProvider *provider = (ITextProvider *)uia_pattern_object_provider(pattern, UIA_TextPatternId);

    enum SupportedTextSelection selection = SupportedTextSelection_None;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = SupportedTextSelection_None;
    if (!provider)
        return E_INVALIDARG;
    hr = ITextProvider_get_SupportedTextSelection(provider, &selection);
    if (SUCCEEDED(hr))
        *out = selection;
    return hr;
}

HRESULT WINAPI TextPattern_get_DocumentRange(HUIAPATTERNOBJECT pattern, HUIATEXTRANGE *out)
{
    ITextProvider *provider = (ITextProvider *)uia_pattern_object_provider(pattern, UIA_TextPatternId);
    ITextRangeProvider *range = NULL;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!provider)
        return E_INVALIDARG;
    hr = ITextProvider_get_DocumentRange(provider, &range);
    return uia_export_text_range(hr, range, out);
}

HRESULT WINAPI TextPattern_RangeFromPoint(HUIAPATTERNOBJECT pattern, struct UiaPoint point, HUIATEXTRANGE *out)
{
    ITextProvider *provider = (ITextProvider *)uia_pattern_object_provider(pattern, UIA_TextPatternId);
    ITextRangeProvider *range = NULL;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!provider)
        return E_INVALIDARG;
    hr = ITextProvider_RangeFromPoint(provider, point, &range);
    return uia_export_text_range(hr, range, out);
}

HRESULT WINAPI TextRange_Clone(HUIATEXTRANGE handle, HUIATEXTRANGE *out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    ITextRangeProvider *copy = NULL;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!range)
        return E_INVALIDARG;
    hr = ITextRangeProvider_Clone(range->provider, &copy);
    return uia_export_text_range(hr, copy, out);
}

HRESULT WINAPI TextRange_GetText(HUIATEXTRANGE handle, int max_length, BSTR *out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!range)
        return E_INVALIDARG;
    return ITextRangeProvider_GetText(range->provider, max_length, out);
}

BOOL WINAPI UiaTextRangeRelease(HUIATEXTRANGE handle)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);

    if (!range)
        return FALSE;
    IUnknown_Release(&range->IUnknown_iface);
    return TRUE;
}

HRESULT WINAPI UiaHTextRangeFromVariant(VARIANT *value, HUIATEXTRANGE *out)
{
    const VARTYPE type = sizeof(void *) == 8 ? VT_I8 : VT_I4;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!value || V_VT(value) != type)
        return E_INVALIDARG;

    *out = (HUIATEXTRANGE)(UINT_PTR)(type == VT_I8 ? V_I8(value) : (UINT32)V_I4(value));
    return S_OK;
}

#ifndef __LIBERNT__
static
#endif
HRESULT uia_get_text_range_provider(SAFEARRAY *ranges, LONG index, VARTYPE type, ITextRangeProvider **out)
{
    VARIANT element;
    HRESULT hr;

    *out = NULL;
    hr = uia_get_provider_array_element(ranges, index, type, &element);
    if (SUCCEEDED(hr))
        hr = V_UNKNOWN(&element) ? IUnknown_QueryInterface(V_UNKNOWN(&element),
                &IID_ITextRangeProvider, (void **)out) : E_INVALIDARG;
    VariantClear(&element);
    return hr;
}

static HRESULT uia_export_text_range_array(SAFEARRAY *ranges, SAFEARRAY **out)
{
    const VARTYPE handle_type = sizeof(void *) == 8 ? VT_I8 : VT_I4;
    LONG i, lower, count;
    ITextRangeProvider *provider;
    HUIATEXTRANGE handle;
    VARIANT *values;
    SAFEARRAY *result;
    VARTYPE type;
    HRESULT hr;

    if (FAILED(SafeArrayGetVartype(ranges, &type)) ||
            (type != VT_UNKNOWN && type != VT_DISPATCH && type != VT_VARIANT) ||
            FAILED(get_safearray_bounds(ranges, &lower, &count)))
        return E_INVALIDARG;

    if (!(result = SafeArrayCreateVector(VT_VARIANT, 0, count)))
        return E_OUTOFMEMORY;
    hr = SafeArrayAccessData(result, (void **)&values);
    if (FAILED(hr))
    {
        SafeArrayDestroy(result);
        return hr;
    }

    for (i = 0; i < count; i++)
    {
        handle = NULL;
        hr = uia_get_text_range_provider(ranges, lower + i, type, &provider);
        hr = uia_export_text_range(hr, provider, &handle);
        if (FAILED(hr))
            break;

        V_VT(&values[i]) = handle_type;
        if (handle_type == VT_I8)
            V_I8(&values[i]) = (INT_PTR)handle;
        else
            V_I4(&values[i]) = (LONG_PTR)handle;
    }

    if (FAILED(hr))
    {
        while (i--)
        {
            UiaHTextRangeFromVariant(&values[i], &handle);
            UiaTextRangeRelease(handle);
        }
    }
    SafeArrayUnaccessData(result);
    if (FAILED(hr))
        SafeArrayDestroy(result);
    else
        *out = result;
    return hr;
}

static HRESULT uia_text_pattern_get_ranges(HUIAPATTERNOBJECT pattern, BOOL visible, SAFEARRAY **out)
{
    ITextProvider *provider = (ITextProvider *)uia_pattern_object_provider(pattern, UIA_TextPatternId);
    SAFEARRAY *ranges = NULL;
    HRESULT hr, converted;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!provider)
        return E_INVALIDARG;

    hr = visible ? ITextProvider_GetVisibleRanges(provider, &ranges) : ITextProvider_GetSelection(provider, &ranges);
    if (ranges)
    {
        if (SUCCEEDED(hr) && FAILED(converted = uia_export_text_range_array(ranges, out)))
            hr = converted;
        SafeArrayDestroy(ranges);
    }
    return hr;
}

HRESULT WINAPI TextPattern_GetSelection(HUIAPATTERNOBJECT pattern, SAFEARRAY **out)
{
    return uia_text_pattern_get_ranges(pattern, FALSE, out);
}

HRESULT WINAPI TextPattern_GetVisibleRanges(HUIAPATTERNOBJECT pattern, SAFEARRAY **out)
{
    return uia_text_pattern_get_ranges(pattern, TRUE, out);
}

#ifndef __LIBERNT__
static
#endif
HRESULT uia_text_pattern_range_from_child(ITextProvider *provider, HUIANODE child, HUIATEXTRANGE *out)
{
    IRawElementProviderSimple *raw = NULL;
    ITextRangeProvider *range = NULL;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!provider || !child || !unsafe_impl_from_IWineUiaNode((IWineUiaNode *)child))
        return E_INVALIDARG;

    hr = IWineUiaNode_get_raw_provider((IWineUiaNode *)child, &raw);
    if (FAILED(hr))
        return hr;
    if (!raw)
        return UIA_E_ELEMENTNOTAVAILABLE;
    hr = ITextProvider_RangeFromChild(provider, raw, &range);
    IRawElementProviderSimple_Release(raw);
    return uia_export_text_range(hr, range, out);
}

HRESULT WINAPI TextPattern_RangeFromChild(HUIAPATTERNOBJECT pattern, HUIANODE child, HUIATEXTRANGE *out)
{
    ITextProvider *provider = (ITextProvider *)uia_pattern_object_provider(pattern, UIA_TextPatternId);

    return uia_text_pattern_range_from_child(provider, child, out);
}

HRESULT WINAPI TextRange_Compare(HUIATEXTRANGE handle, HUIATEXTRANGE other_handle, BOOL *out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    struct uia_text_range *other = uia_text_range_from_handle(other_handle);
    BOOL same = FALSE;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = FALSE;
    if (!range || !other)
        return E_INVALIDARG;

    hr = ITextRangeProvider_Compare(range->provider, other->provider, &same);
    if (SUCCEEDED(hr))
        *out = same;
    return hr;
}

HRESULT WINAPI TextRange_CompareEndpoints(HUIATEXTRANGE handle, enum TextPatternRangeEndpoint endpoint,
        HUIATEXTRANGE other_handle, enum TextPatternRangeEndpoint other_endpoint, int *out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    struct uia_text_range *other = uia_text_range_from_handle(other_handle);
    int distance = 0;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = 0;
    if (!range || !other)
        return E_INVALIDARG;

    hr = ITextRangeProvider_CompareEndpoints(range->provider, endpoint, other->provider, other_endpoint, &distance);
    if (SUCCEEDED(hr))
        *out = distance;
    return hr;
}

HRESULT WINAPI TextRange_ExpandToEnclosingUnit(HUIATEXTRANGE handle, enum TextUnit unit)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);

    if (!range)
        return E_INVALIDARG;
    return ITextRangeProvider_ExpandToEnclosingUnit(range->provider, unit);
}

HRESULT WINAPI TextRange_Move(HUIATEXTRANGE handle, enum TextUnit unit, int count, int *out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    int moved = 0;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = 0;
    if (!range)
        return E_INVALIDARG;

    hr = ITextRangeProvider_Move(range->provider, unit, count, &moved);
    if (SUCCEEDED(hr))
        *out = moved;
    return hr;
}

HRESULT WINAPI TextRange_MoveEndpointByUnit(HUIATEXTRANGE handle, enum TextPatternRangeEndpoint endpoint,
        enum TextUnit unit, int count, int *out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    int moved = 0;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = 0;
    if (!range)
        return E_INVALIDARG;

    hr = ITextRangeProvider_MoveEndpointByUnit(range->provider, endpoint, unit, count, &moved);
    if (SUCCEEDED(hr))
        *out = moved;
    return hr;
}

HRESULT WINAPI TextRange_MoveEndpointByRange(HUIATEXTRANGE handle, enum TextPatternRangeEndpoint endpoint,
        HUIATEXTRANGE other_handle, enum TextPatternRangeEndpoint other_endpoint)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    struct uia_text_range *other = uia_text_range_from_handle(other_handle);

    if (!range || !other)
        return E_INVALIDARG;
    return ITextRangeProvider_MoveEndpointByRange(range->provider, endpoint, other->provider, other_endpoint);
}

HRESULT WINAPI TextRange_FindAttribute(HUIATEXTRANGE handle, TEXTATTRIBUTEID id, VARIANT value,
        BOOL backward, HUIATEXTRANGE *out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    ITextRangeProvider *match = NULL;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!range)
        return E_INVALIDARG;

    hr = ITextRangeProvider_FindAttribute(range->provider, id, value, backward, &match);
    return uia_export_text_range(hr, match, out);
}

HRESULT WINAPI TextRange_FindText(HUIATEXTRANGE handle, BSTR text, BOOL backward,
        BOOL ignore_case, HUIATEXTRANGE *out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    ITextRangeProvider *match = NULL;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!range)
        return E_INVALIDARG;

    hr = ITextRangeProvider_FindText(range->provider, text, backward, ignore_case, &match);
    return uia_export_text_range(hr, match, out);
}

HRESULT WINAPI TextRange_GetAttributeValue(HUIATEXTRANGE handle, TEXTATTRIBUTEID id, VARIANT *out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    VARIANT value;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    VariantInit(out);
    if (!range)
        return E_INVALIDARG;

    VariantInit(&value);
    hr = ITextRangeProvider_GetAttributeValue(range->provider, id, &value);
    if (SUCCEEDED(hr) && V_VT(&value) != VT_EMPTY)
    {
        *out = value;
        return hr;
    }

    VariantClear(&value);
    hr = UiaGetReservedNotSupportedValue(&V_UNKNOWN(out));
    if (SUCCEEDED(hr))
        V_VT(out) = VT_UNKNOWN;
    return hr;
}

HRESULT WINAPI TextRange_GetBoundingRectangles(HUIATEXTRANGE handle, SAFEARRAY **out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    SAFEARRAY *rectangles = NULL;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!range)
        return E_INVALIDARG;

    hr = ITextRangeProvider_GetBoundingRectangles(range->provider, &rectangles);
    if (SUCCEEDED(hr))
        *out = rectangles;
    else
        SafeArrayDestroy(rectangles);
    return hr;
}

HRESULT WINAPI TextRange_GetEnclosingElement(HUIATEXTRANGE handle, HUIANODE *out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    IRawElementProviderSimple *provider = NULL;
    HRESULT hr;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!range)
        return E_INVALIDARG;

    hr = ITextRangeProvider_GetEnclosingElement(range->provider, &provider);
    if (provider)
    {
        if (SUCCEEDED(hr))
            hr = UiaNodeFromProvider(provider, out);
        IRawElementProviderSimple_Release(provider);
    }
    return hr;
}

HRESULT WINAPI TextRange_Select(HUIATEXTRANGE handle)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);

    return range ? ITextRangeProvider_Select(range->provider) : E_INVALIDARG;
}

HRESULT WINAPI TextRange_AddToSelection(HUIATEXTRANGE handle)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);

    return range ? ITextRangeProvider_AddToSelection(range->provider) : E_INVALIDARG;
}

HRESULT WINAPI TextRange_RemoveFromSelection(HUIATEXTRANGE handle)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);

    return range ? ITextRangeProvider_RemoveFromSelection(range->provider) : E_INVALIDARG;
}

HRESULT WINAPI TextRange_ScrollIntoView(HUIATEXTRANGE handle, BOOL align_top)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);

    return range ? ITextRangeProvider_ScrollIntoView(range->provider, align_top) : E_INVALIDARG;
}

static HRESULT uia_export_text_children(SAFEARRAY *children, SAFEARRAY **out)
{
    LONG i, lower, count;
    SAFEARRAY *nodes;
    VARTYPE type;
    HRESULT hr = S_OK;

    if (FAILED(SafeArrayGetVartype(children, &type)) ||
            (type != VT_UNKNOWN && type != VT_DISPATCH && type != VT_VARIANT) ||
            FAILED(get_safearray_bounds(children, &lower, &count)))
        return E_INVALIDARG;
    if (!(nodes = SafeArrayCreateVector(VT_UNKNOWN, 0, count)))
        return E_OUTOFMEMORY;

    for (i = 0; i < count; i++)
    {
        HUIANODE node = NULL;

        hr = uia_node_from_provider_array_element(children, lower + i, type, &node);
        if (SUCCEEDED(hr))
        {
            hr = SafeArrayPutElement(nodes, &i, node);
            if (node)
                UiaNodeRelease(node);
        }
        if (FAILED(hr))
            break;
    }

    if (FAILED(hr))
        SafeArrayDestroy(nodes);
    else
        *out = nodes;
    return hr;
}

HRESULT WINAPI TextRange_GetChildren(HUIATEXTRANGE handle, SAFEARRAY **out)
{
    struct uia_text_range *range = uia_text_range_from_handle(handle);
    SAFEARRAY *children = NULL;
    HRESULT hr, converted;

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!range)
        return E_INVALIDARG;

    hr = ITextRangeProvider_GetChildren(range->provider, &children);
    if (children)
    {
        if (SUCCEEDED(hr) && FAILED(converted = uia_export_text_children(children, out)))
            hr = converted;
        SafeArrayDestroy(children);
    }
    return hr;
}

HRESULT WINAPI TransformPattern_Move(HUIAPATTERNOBJECT pattern, double x, double y)
{
    ITransformProvider *provider = (ITransformProvider *)uia_pattern_object_provider(pattern, UIA_TransformPatternId);

    if (!provider)
        return E_INVALIDARG;
    return ITransformProvider_Move(provider, x, y);
}

HRESULT WINAPI TransformPattern_Resize(HUIAPATTERNOBJECT pattern, double width, double height)
{
    ITransformProvider *provider = (ITransformProvider *)uia_pattern_object_provider(pattern, UIA_TransformPatternId);

    if (!provider)
        return E_INVALIDARG;
    return ITransformProvider_Resize(provider, width, height);
}

HRESULT WINAPI TransformPattern_Rotate(HUIAPATTERNOBJECT pattern, double degrees)
{
    ITransformProvider *provider = (ITransformProvider *)uia_pattern_object_provider(pattern, UIA_TransformPatternId);

    if (!provider)
        return E_INVALIDARG;
    return ITransformProvider_Rotate(provider, degrees);
}

HRESULT WINAPI WindowPattern_Close(HUIAPATTERNOBJECT pattern)
{
    IWindowProvider *provider = (IWindowProvider *)uia_pattern_object_provider(pattern, UIA_WindowPatternId);

    if (!provider)
        return E_INVALIDARG;
    return IWindowProvider_Close(provider);
}

HRESULT WINAPI WindowPattern_SetWindowVisualState(HUIAPATTERNOBJECT pattern, enum WindowVisualState state)
{
    IWindowProvider *provider = (IWindowProvider *)uia_pattern_object_provider(pattern, UIA_WindowPatternId);

    if (!provider)
        return E_INVALIDARG;
    return IWindowProvider_SetVisualState(provider, state);
}

HRESULT WINAPI WindowPattern_WaitForInputIdle(HUIAPATTERNOBJECT pattern, int milliseconds, BOOL *out)
{
    IWindowProvider *provider = (IWindowProvider *)uia_pattern_object_provider(pattern, UIA_WindowPatternId);

    if (!provider || !out)
        return E_INVALIDARG;
    *out = FALSE;
    return IWindowProvider_WaitForInputIdle(provider, milliseconds, out);
}

HRESULT WINAPI ExpandCollapsePattern_Expand(HUIAPATTERNOBJECT pattern)
{
    IExpandCollapseProvider *provider = (IExpandCollapseProvider *)uia_pattern_object_provider(pattern,
            UIA_ExpandCollapsePatternId);

    if (!provider)
        return E_INVALIDARG;
    return IExpandCollapseProvider_Expand(provider);
}

HRESULT WINAPI ExpandCollapsePattern_Collapse(HUIAPATTERNOBJECT pattern)
{
    IExpandCollapseProvider *provider = (IExpandCollapseProvider *)uia_pattern_object_provider(pattern,
            UIA_ExpandCollapsePatternId);

    if (!provider)
        return E_INVALIDARG;
    return IExpandCollapseProvider_Collapse(provider);
}

HRESULT WINAPI MultipleViewPattern_GetViewName(HUIAPATTERNOBJECT pattern, int view_id, BSTR *out)
{
    IMultipleViewProvider *provider = (IMultipleViewProvider *)uia_pattern_object_provider(pattern,
            UIA_MultipleViewPatternId);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!provider)
        return E_INVALIDARG;
    return IMultipleViewProvider_GetViewName(provider, view_id, out);
}

HRESULT WINAPI MultipleViewPattern_SetCurrentView(HUIAPATTERNOBJECT pattern, int view_id)
{
    IMultipleViewProvider *provider = (IMultipleViewProvider *)uia_pattern_object_provider(pattern,
            UIA_MultipleViewPatternId);

    if (!provider)
        return E_INVALIDARG;
    return IMultipleViewProvider_SetCurrentView(provider, view_id);
}

HRESULT WINAPI RangeValuePattern_SetValue(HUIAPATTERNOBJECT pattern, double value)
{
    IRangeValueProvider *provider = (IRangeValueProvider *)uia_pattern_object_provider(pattern, UIA_RangeValuePatternId);

    if (!provider)
        return E_INVALIDARG;
    return IRangeValueProvider_SetValue(provider, value);
}

HRESULT uia_grid_get_item(IGridProvider *provider, int row, int column, HUIANODE *out)
{
    IRawElementProviderSimple *item = NULL;
    HRESULT hr;

    *out = NULL;
    hr = IGridProvider_GetItem(provider, row, column, &item);
    if (SUCCEEDED(hr) && item)
        hr = UiaNodeFromProvider(item, out);
    if (item)
        IRawElementProviderSimple_Release(item);
    return hr;
}

HRESULT uia_item_container_find_item(IItemContainerProvider *provider, HUIANODE start_after, PROPERTYID id,
        VARIANT value, HUIANODE *out)
{
    IRawElementProviderSimple *start = NULL, *found = NULL;
    HRESULT hr;

    *out = NULL;
    if (start_after)
    {
        if (!unsafe_impl_from_IWineUiaNode((IWineUiaNode *)start_after))
            return E_INVALIDARG;
        hr = IWineUiaNode_get_raw_provider((IWineUiaNode *)start_after, &start);
        if (FAILED(hr))
            return hr;
    }

    hr = IItemContainerProvider_FindItemByProperty(provider, start, id, value, &found);
    if (start)
        IRawElementProviderSimple_Release(start);
    if (SUCCEEDED(hr))
        hr = found ? UiaNodeFromProvider(found, out) : S_OK;
    if (found)
        IRawElementProviderSimple_Release(found);
    return hr;
}

HRESULT WINAPI ItemContainerPattern_FindItemByProperty(HUIAPATTERNOBJECT pattern, HUIANODE start_after,
        PROPERTYID id, VARIANT value, HUIANODE *out)
{
    IItemContainerProvider *provider = (IItemContainerProvider *)uia_pattern_object_provider(pattern,
            UIA_ItemContainerPatternId);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!provider)
        return E_INVALIDARG;
    return uia_item_container_find_item(provider, start_after, id, value, out);
}

HRESULT WINAPI GridPattern_GetItem(HUIAPATTERNOBJECT pattern, int row, int column, HUIANODE *out)
{
    IGridProvider *provider = (IGridProvider *)uia_pattern_object_provider(pattern, UIA_GridPatternId);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!provider)
        return E_INVALIDARG;
    return uia_grid_get_item(provider, row, column, out);
}

HRESULT WINAPI ScrollItemPattern_ScrollIntoView(HUIAPATTERNOBJECT pattern)
{
    IScrollItemProvider *provider = (IScrollItemProvider *)uia_pattern_object_provider(pattern, UIA_ScrollItemPatternId);

    if (!provider)
        return E_INVALIDARG;
    return IScrollItemProvider_ScrollIntoView(provider);
}

HRESULT WINAPI VirtualizedItemPattern_Realize(HUIAPATTERNOBJECT pattern)
{
    IVirtualizedItemProvider *provider = (IVirtualizedItemProvider *)uia_pattern_object_provider(pattern, UIA_VirtualizedItemPatternId);

    if (!provider)
        return E_INVALIDARG;
    return IVirtualizedItemProvider_Realize(provider);
}

HRESULT WINAPI LegacyIAccessiblePattern_DoDefaultAction(HUIAPATTERNOBJECT pattern)
{
    ILegacyIAccessibleProvider *provider = (ILegacyIAccessibleProvider *)uia_pattern_object_provider(pattern,
            UIA_LegacyIAccessiblePatternId);

    if (!provider)
        return E_INVALIDARG;
    return ILegacyIAccessibleProvider_DoDefaultAction(provider);
}

HRESULT WINAPI LegacyIAccessiblePattern_GetIAccessible(HUIAPATTERNOBJECT pattern, IAccessible **out)
{
    ILegacyIAccessibleProvider *provider = (ILegacyIAccessibleProvider *)uia_pattern_object_provider(pattern,
            UIA_LegacyIAccessiblePatternId);

    if (!out)
        return E_INVALIDARG;
    *out = NULL;
    if (!provider)
        return E_INVALIDARG;
    return ILegacyIAccessibleProvider_GetIAccessible(provider, out);
}

HRESULT WINAPI LegacyIAccessiblePattern_Select(HUIAPATTERNOBJECT pattern, LONG flags)
{
    ILegacyIAccessibleProvider *provider = (ILegacyIAccessibleProvider *)uia_pattern_object_provider(pattern,
            UIA_LegacyIAccessiblePatternId);

    if (!provider)
        return E_INVALIDARG;
    return ILegacyIAccessibleProvider_Select(provider, flags);
}

HRESULT WINAPI LegacyIAccessiblePattern_SetValue(HUIAPATTERNOBJECT pattern, LPCWSTR value)
{
    ILegacyIAccessibleProvider *provider = (ILegacyIAccessibleProvider *)uia_pattern_object_provider(pattern,
            UIA_LegacyIAccessiblePatternId);

    if (!provider)
        return E_INVALIDARG;
    return ILegacyIAccessibleProvider_SetValue(provider, value);
}

/***********************************************************************
 *          UiaNavigate (uiautomationcore.@)
 */
HRESULT uia_navigate(HUIANODE huianode, enum NavigateDirection dir, struct UiaCondition *nav_condition,
        struct UiaCacheRequest *cache_req, SAFEARRAY **out_req, BSTR *tree_struct)
{
    struct uia_node *node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)huianode);
    HUIANODE node2 = NULL;
    HRESULT hr;

    TRACE("(%p, %u, %p, %p, %p, %p)\n", huianode, dir, nav_condition, cache_req, out_req,
            tree_struct);

    if (!node || !nav_condition || !cache_req || !out_req || !tree_struct)
        return E_INVALIDARG;

    *out_req = NULL;
    *tree_struct = NULL;

    hr = conditional_navigate_uia_node(node, dir, nav_condition, &node2);
    if (SUCCEEDED(hr) && node2)
    {
        hr = uia_get_updated_cache(node2, cache_req, NormalizeState_None, NULL, out_req, tree_struct);
        if (FAILED(hr))
            WARN("UiaGetUpdatedCache failed with hr %#lx\n", hr);
        UiaNodeRelease(node2);
    }

    return hr;
}

HRESULT WINAPI UiaNavigate(HUIANODE node, enum NavigateDirection dir, struct UiaCondition *nav_condition,
        struct UiaCacheRequest *cache_req, SAFEARRAY **out_req, BSTR *tree_struct)
{
    HRESULT hr = uia_navigate(node, dir, nav_condition, cache_req, out_req, tree_struct);

    if (SUCCEEDED(hr))
        hr = uia_export_cache(cache_req, out_req, tree_struct);
    return hr;
}

struct uia_ordered_search {
    HUIANODE boundary;
    struct UiaPropertyCondition boundary_id;
    struct UiaCondition *view, *condition;
    struct uia_node_array *matches;
    BOOL find_first, postorder;
    enum NavigateDirection child_direction, sibling_direction;
};

static HRESULT add_ordered_match(const struct uia_ordered_search *search, HUIANODE node, int depth)
{
    HRESULT hr;

    hr = uia_condition_check(node, search->condition);
    if (FAILED(hr))
        return hr;
    if (!uia_condition_matched(hr))
        return S_OK;

    hr = add_node_to_node_array(search->matches, node, depth);
    if (SUCCEEDED(hr) && search->find_first)
        return S_FALSE;
    return hr;
}

static BOOL is_search_boundary(const struct uia_ordered_search *search, HUIANODE node)
{
    return node == search->boundary || (V_ARRAY(&search->boundary_id.Value) &&
            uia_condition_check(node, (struct UiaCondition *)&search->boundary_id) == S_OK);
}

static HRESULT find_ordered_subtree(const struct uia_ordered_search *search, HUIANODE node, int depth,
        int max_depth, BOOL include_root)
{
    struct uia_node *data = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)node);
    BOOL in_view, match_here;
    HUIANODE child;
    HRESULT hr;

    hr = uia_condition_check(node, search->view);
    if (FAILED(hr))
        return hr;

    in_view = uia_condition_matched(hr);
    match_here = in_view && include_root;
    if (match_here && !search->postorder)
    {
        hr = add_ordered_match(search, node, depth);
        if (hr != S_OK)
            return hr;
    }

    if (max_depth < 0 || depth + in_view <= max_depth)
    {
        hr = navigate_uia_node(data, search->child_direction, &child);
        while (SUCCEEDED(hr) && child)
        {
            HUIANODE next = NULL;

            hr = find_ordered_subtree(search, child, depth + in_view, max_depth, TRUE);
            if (hr == S_OK)
                hr = navigate_uia_node(unsafe_impl_from_IWineUiaNode((IWineUiaNode *)child),
                        search->sibling_direction, &next);
            UiaNodeRelease(child);
            if (hr != S_OK)
                return hr;
            child = next;
        }
        if (FAILED(hr))
            return hr;
    }

    if (match_here && search->postorder)
    {
        hr = add_ordered_match(search, node, depth);
        if (hr != S_OK)
            return hr;
    }

    return is_search_boundary(search, node) ? S_FALSE : S_OK;
}

static HRESULT find_ordered_nodes(HUIANODE start, const struct UiaFindParams *params, struct UiaCondition *view,
        const struct uia_search_options *options, struct uia_node_array *matches)
{
    struct uia_ordered_search search = {0};
    HUIANODE node = start, next;
    HRESULT hr;

    search.boundary = options->boundary;
    search.view = view;
    search.condition = params->pFindCondition;
    search.matches = matches;
    search.find_first = params->FindFirst;
    search.postorder = !!(options->order & TreeTraversalOptions_PostOrder);
    if (options->order & TreeTraversalOptions_LastToFirstOrder)
    {
        search.child_direction = NavigateDirection_LastChild;
        search.sibling_direction = NavigateDirection_PreviousSibling;
    }
    else
    {
        search.child_direction = NavigateDirection_FirstChild;
        search.sibling_direction = NavigateDirection_NextSibling;
    }

    if (search.boundary)
    {
        search.boundary_id.ConditionType = ConditionType_Property;
        search.boundary_id.PropertyId = UIA_RuntimeIdPropertyId;
        V_VT(&search.boundary_id.Value) = VT_I4 | VT_ARRAY;
        hr = UiaGetRuntimeId(search.boundary, &V_ARRAY(&search.boundary_id.Value));
        if (FAILED(hr))
        {
            VariantClear(&search.boundary_id.Value);
            return hr;
        }
    }

    IWineUiaNode_AddRef((IWineUiaNode *)node);
    hr = find_ordered_subtree(&search, node, 0, params->MaxDepth, !params->ExcludeRoot);
    while (hr == S_OK)
    {
        struct uia_node *data = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)node);
        BOOL sibling;

        hr = navigate_uia_node(data, search.sibling_direction, &next);
        if (FAILED(hr))
            break;
        sibling = !!next;
        if (!sibling)
        {
            hr = navigate_uia_node(data, NavigateDirection_Parent, &next);
            if (FAILED(hr) || !next)
                break;
        }

        UiaNodeRelease(node);
        node = next;
        if (sibling)
            hr = find_ordered_subtree(&search, node, 0, -1, TRUE);
        else
        {
            if (search.postorder)
            {
                hr = uia_condition_check(node, search.view);
                if (FAILED(hr))
                    break;
                if (uia_condition_matched(hr))
                    hr = add_ordered_match(&search, node, 0);
                else
                    hr = S_OK;
            }
            if (hr == S_OK && is_search_boundary(&search, node))
                hr = S_FALSE;
        }
    }
    UiaNodeRelease(node);
    VariantClear(&search.boundary_id.Value);
    return SUCCEEDED(hr) ? S_OK : hr;
}

/* Combine multiple cache requests into a single SAFEARRAY. */
static HRESULT uia_cache_request_combine(SAFEARRAY **reqs, int reqs_count, SAFEARRAY *out_req)
{
    LONG idx[2], lbound[2], elems[2], cur_offset;
    int i, x, y;
    HRESULT hr;
    VARIANT v;

    for (i = cur_offset = 0; i < reqs_count; i++)
    {
        if (!reqs[i])
            continue;

        for (x = 0; x < 2; x++)
        {
            hr = get_safearray_dim_bounds(reqs[i], 1 + x, &lbound[x], &elems[x]);
            if (FAILED(hr))
                return hr;
        }

        for (x = 0; x < elems[0]; x++)
        {
            for (y = 0; y < elems[1]; y++)
            {
                idx[0] = x + lbound[0];
                idx[1] = y + lbound[1];
                hr = SafeArrayGetElement(reqs[i], idx, &v);
                if (FAILED(hr))
                    return hr;

                idx[0] = x + cur_offset;
                idx[1] = y;
                hr = SafeArrayPutElement(out_req, idx, &v);
                VariantClear(&v);
                if (FAILED(hr))
                    return hr;
            }
        }

        cur_offset += elems[0];
    }

    return S_OK;
}

static HRESULT find_default_nodes(HUIANODE node, const struct UiaFindParams *params, struct UiaCondition *view,
        struct uia_node_array *nodes)
{
    struct UiaPropertyCondition property = {ConditionType_Property, UIA_RuntimeIdPropertyId};
    struct UiaCondition *stop = (struct UiaCondition *)&UiaFalseCondition;
    BOOL include_root = !params->ExcludeRoot;
    SAFEARRAY *runtime_id;
    int depth = 0;
    HRESULT hr;

    hr = UiaGetRuntimeId(node, &runtime_id);
    if (SUCCEEDED(hr) && runtime_id)
    {
        V_VT(&property.Value) = VT_I4 | VT_ARRAY;
        V_ARRAY(&property.Value) = runtime_id;
        stop = (struct UiaCondition *)&property;
    }

    IWineUiaNode_AddRef((IWineUiaNode *)node);
    hr = traverse_uia_node_tree(node, view, params->pFindCondition, stop, view, TreeTraversalOptions_Default, TRUE,
            params->FindFirst, &include_root, params->MaxDepth, &depth, nodes);
    VariantClear(&property.Value);
    return hr;
}

/***********************************************************************
 *          UiaFind (uiautomationcore.@)
 */
HRESULT uia_find(HUIANODE huianode, struct UiaFindParams *find_params, struct UiaCacheRequest *cache_req,
        const struct uia_search_options *options, SAFEARRAY **out_req, SAFEARRAY **out_offsets, SAFEARRAY **out_tree_structs)
{
    struct uia_node *node = unsafe_impl_from_IWineUiaNode((IWineUiaNode *)huianode);
    SAFEARRAY *req, *offsets, *tree_structs, **tmp_reqs;
    struct uia_node_array nodes = { 0 };
    LONG idx, lbound, elems, cur_offset;
    SAFEARRAYBOUND sabound[2];
    BSTR tree_struct;
    int i;
    HRESULT hr;

    TRACE("(%p, %p, %p, %p, %p, %p)\n", huianode, find_params, cache_req, out_req, out_offsets, out_tree_structs);

    if (!node || !find_params || !cache_req || !out_req || !out_offsets || !out_tree_structs)
        return E_INVALIDARG;

    *out_tree_structs = *out_offsets = *out_req = tree_structs = offsets = req = NULL;
    tmp_reqs = NULL;

    if (options)
        hr = find_ordered_nodes(huianode, find_params, cache_req->pViewCondition, options, &nodes);
    else
        hr = find_default_nodes(huianode, find_params, cache_req->pViewCondition, &nodes);
    if (FAILED(hr) || !nodes.node_count)
        goto exit;

    if (!(offsets = SafeArrayCreateVector(VT_I4, 0, nodes.node_count)))
    {
        hr = E_FAIL;
        goto exit;
    }

    if (!(tree_structs = SafeArrayCreateVector(VT_BSTR, 0, nodes.node_count)))
    {
        hr = E_FAIL;
        goto exit;
    }

    if (!(tmp_reqs = calloc(nodes.node_count, sizeof(*tmp_reqs))))
    {
        hr = E_OUTOFMEMORY;
        goto exit;
    }

    /*
     * Get a count of how many total nodes we'll need to return, as well as
     * set the tree structure strings and cache request offsets for our final
     * combined SAFEARRAY.
     */
    for (i = cur_offset = 0; i < nodes.node_count; i++)
    {
        hr = uia_get_updated_cache(nodes.nodes[i].node, cache_req, NormalizeState_None, NULL, &tmp_reqs[i], &tree_struct);
        if (FAILED(hr))
            goto exit;

        idx = i;
        hr = SafeArrayPutElement(tree_structs, &idx, tree_struct);
        SysFreeString(tree_struct);
        if (FAILED(hr))
            goto exit;

        hr = SafeArrayPutElement(offsets, &idx, &cur_offset);
        if (FAILED(hr))
            goto exit;

        if (!tmp_reqs[i])
            continue;

        hr = get_safearray_dim_bounds(tmp_reqs[i], 1, &lbound, &elems);
        if (FAILED(hr))
            goto exit;

        cur_offset += elems;
    }

    if (nodes.node_count == 1)
    {
        req = tmp_reqs[0];
        free(tmp_reqs);
        tmp_reqs = NULL;
    }
    else
    {
        sabound[0].lLbound = sabound[1].lLbound = 0;
        sabound[0].cElements = cur_offset;
        sabound[1].cElements = 1 + cache_req->cProperties + cache_req->cPatterns;
        if (!(req = SafeArrayCreate(VT_VARIANT, 2, sabound)))
        {
            hr = E_FAIL;
            goto exit;
        }

        hr = uia_cache_request_combine(tmp_reqs, nodes.node_count, req);
        if (FAILED(hr))
            goto exit;
    }

    *out_tree_structs = tree_structs;
    *out_offsets = offsets;
    *out_req = req;

exit:
    if (tmp_reqs)
    {
        for (i = 0; i < nodes.node_count; i++)
            SafeArrayDestroy(tmp_reqs[i]);
        free(tmp_reqs);
    }
    clear_node_array(&nodes);

    if (FAILED(hr))
    {
        SafeArrayDestroy(tree_structs);
        SafeArrayDestroy(offsets);
        SafeArrayDestroy(req);
    }

    return hr;
}

HRESULT WINAPI UiaFind(HUIANODE node, struct UiaFindParams *find_params, struct UiaCacheRequest *cache_req,
        SAFEARRAY **out_req, SAFEARRAY **out_offsets, SAFEARRAY **out_tree_structs)
{
    HRESULT hr = uia_find(node, find_params, cache_req, NULL, out_req, out_offsets, out_tree_structs);

    if (SUCCEEDED(hr))
    {
        hr = uia_cache_export_handles(cache_req, *out_req);
        if (FAILED(hr))
        {
            SafeArrayDestroy(*out_req);
            SafeArrayDestroy(*out_offsets);
            SafeArrayDestroy(*out_tree_structs);
            *out_req = *out_offsets = *out_tree_structs = NULL;
        }
    }
    return hr;
}

/***********************************************************************
 *          UiaEventRemoveWindow (uiautomationcore.@)
 */
HRESULT WINAPI UiaEventRemoveWindow(HUIAEVENT huiaevent, HWND hwnd)
{
    FIXME("(%p, %p): stub\n", huiaevent, hwnd);
    return E_NOTIMPL;
}
