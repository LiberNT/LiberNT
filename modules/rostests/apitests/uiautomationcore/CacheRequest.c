/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the tree scope and element mode of UI Automation cache requests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <ole2.h>
#include <uiautomation.h>

struct TestProvider
{
    IRawElementProviderSimple IRawElementProviderSimple_iface;
    IRawElementProviderFragment IRawElementProviderFragment_iface;
    IRawElementProviderFragmentRoot IRawElementProviderFragmentRoot_iface;
    LONG ref;
    const WCHAR *name;
    int id;
    HWND hwnd;
    struct TestProvider *parent;
    struct TestProvider *first_child;
    struct TestProvider *last_child;
    struct TestProvider *next;
    struct TestProvider *prev;
};

static struct TestProvider Root, Child1, Child2;

static struct TestProvider *impl_from_simple(IRawElementProviderSimple *iface)
{
    return CONTAINING_RECORD(iface, struct TestProvider, IRawElementProviderSimple_iface);
}

static struct TestProvider *impl_from_fragment(IRawElementProviderFragment *iface)
{
    return CONTAINING_RECORD(iface, struct TestProvider, IRawElementProviderFragment_iface);
}

static struct TestProvider *impl_from_root(IRawElementProviderFragmentRoot *iface)
{
    return CONTAINING_RECORD(iface, struct TestProvider, IRawElementProviderFragmentRoot_iface);
}

static HRESULT WINAPI Simple_QueryInterface(IRawElementProviderSimple *iface, REFIID riid, void **ppv)
{
    struct TestProvider *This = impl_from_simple(iface);

    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IRawElementProviderSimple))
        *ppv = &This->IRawElementProviderSimple_iface;
    else if (IsEqualIID(riid, &IID_IRawElementProviderFragment))
        *ppv = &This->IRawElementProviderFragment_iface;
    else if (IsEqualIID(riid, &IID_IRawElementProviderFragmentRoot) && This == &Root)
        *ppv = &This->IRawElementProviderFragmentRoot_iface;
    else
        return E_NOINTERFACE;

    InterlockedIncrement(&This->ref);
    return S_OK;
}

static ULONG WINAPI Simple_AddRef(IRawElementProviderSimple *iface)
{
    return InterlockedIncrement(&impl_from_simple(iface)->ref);
}

static ULONG WINAPI Simple_Release(IRawElementProviderSimple *iface)
{
    return InterlockedDecrement(&impl_from_simple(iface)->ref);
}

static HRESULT WINAPI Simple_get_ProviderOptions(IRawElementProviderSimple *iface, enum ProviderOptions *ret_val)
{
    *ret_val = ProviderOptions_ServerSideProvider;
    return S_OK;
}

static HRESULT WINAPI Simple_GetPatternProvider(IRawElementProviderSimple *iface, PATTERNID pattern_id,
        IUnknown **ret_val)
{
    *ret_val = NULL;
    return S_OK;
}

static HRESULT WINAPI Simple_GetPropertyValue(IRawElementProviderSimple *iface, PROPERTYID prop_id, VARIANT *ret_val)
{
    struct TestProvider *This = impl_from_simple(iface);

    VariantInit(ret_val);
    switch (prop_id)
    {
    case UIA_NamePropertyId:
        V_VT(ret_val) = VT_BSTR;
        V_BSTR(ret_val) = SysAllocString(This->name);
        break;

    case UIA_ControlTypePropertyId:
        V_VT(ret_val) = VT_I4;
        V_I4(ret_val) = UIA_ButtonControlTypeId;
        break;

    default:
        break;
    }

    return S_OK;
}

static HRESULT WINAPI Simple_get_HostRawElementProvider(IRawElementProviderSimple *iface,
        IRawElementProviderSimple **ret_val)
{
    struct TestProvider *This = impl_from_simple(iface);

    *ret_val = NULL;
    if (This->hwnd)
        return UiaHostProviderFromHwnd(This->hwnd, ret_val);
    return S_OK;
}

static IRawElementProviderSimpleVtbl SimpleVtbl =
{
    Simple_QueryInterface,
    Simple_AddRef,
    Simple_Release,
    Simple_get_ProviderOptions,
    Simple_GetPatternProvider,
    Simple_GetPropertyValue,
    Simple_get_HostRawElementProvider,
};

static HRESULT WINAPI Fragment_QueryInterface(IRawElementProviderFragment *iface, REFIID riid, void **ppv)
{
    return Simple_QueryInterface(&impl_from_fragment(iface)->IRawElementProviderSimple_iface, riid, ppv);
}

static ULONG WINAPI Fragment_AddRef(IRawElementProviderFragment *iface)
{
    return InterlockedIncrement(&impl_from_fragment(iface)->ref);
}

static ULONG WINAPI Fragment_Release(IRawElementProviderFragment *iface)
{
    return InterlockedDecrement(&impl_from_fragment(iface)->ref);
}

static HRESULT WINAPI Fragment_Navigate(IRawElementProviderFragment *iface, enum NavigateDirection direction,
        IRawElementProviderFragment **ret_val)
{
    struct TestProvider *This = impl_from_fragment(iface);
    struct TestProvider *target = NULL;

    *ret_val = NULL;
    switch (direction)
    {
    case NavigateDirection_Parent:
        target = This->parent;
        break;
    case NavigateDirection_NextSibling:
        target = This->next;
        break;
    case NavigateDirection_PreviousSibling:
        target = This->prev;
        break;
    case NavigateDirection_FirstChild:
        target = This->first_child;
        break;
    case NavigateDirection_LastChild:
        target = This->last_child;
        break;
    default:
        return E_INVALIDARG;
    }

    if (target)
    {
        *ret_val = &target->IRawElementProviderFragment_iface;
        InterlockedIncrement(&target->ref);
    }
    return S_OK;
}

static HRESULT WINAPI Fragment_GetRuntimeId(IRawElementProviderFragment *iface, SAFEARRAY **ret_val)
{
    struct TestProvider *This = impl_from_fragment(iface);
    LONG idx;
    int val;

    *ret_val = NULL;
    if (This->hwnd)
        return S_OK;

    *ret_val = SafeArrayCreateVector(VT_I4, 0, 2);
    if (!*ret_val)
        return E_OUTOFMEMORY;

    idx = 0;
    val = UiaAppendRuntimeId;
    SafeArrayPutElement(*ret_val, &idx, &val);
    idx = 1;
    val = This->id;
    SafeArrayPutElement(*ret_val, &idx, &val);
    return S_OK;
}

static HRESULT WINAPI Fragment_get_BoundingRectangle(IRawElementProviderFragment *iface, struct UiaRect *ret_val)
{
    memset(ret_val, 0, sizeof(*ret_val));
    return S_OK;
}

static HRESULT WINAPI Fragment_GetEmbeddedFragmentRoots(IRawElementProviderFragment *iface, SAFEARRAY **ret_val)
{
    *ret_val = NULL;
    return S_OK;
}

static HRESULT WINAPI Fragment_SetFocus(IRawElementProviderFragment *iface)
{
    return S_OK;
}

static HRESULT WINAPI Fragment_get_FragmentRoot(IRawElementProviderFragment *iface,
        IRawElementProviderFragmentRoot **ret_val)
{
    *ret_val = &Root.IRawElementProviderFragmentRoot_iface;
    InterlockedIncrement(&Root.ref);
    return S_OK;
}

static IRawElementProviderFragmentVtbl FragmentVtbl =
{
    Fragment_QueryInterface,
    Fragment_AddRef,
    Fragment_Release,
    Fragment_Navigate,
    Fragment_GetRuntimeId,
    Fragment_get_BoundingRectangle,
    Fragment_GetEmbeddedFragmentRoots,
    Fragment_SetFocus,
    Fragment_get_FragmentRoot,
};

static HRESULT WINAPI FragmentRoot_QueryInterface(IRawElementProviderFragmentRoot *iface, REFIID riid, void **ppv)
{
    return Simple_QueryInterface(&impl_from_root(iface)->IRawElementProviderSimple_iface, riid, ppv);
}

static ULONG WINAPI FragmentRoot_AddRef(IRawElementProviderFragmentRoot *iface)
{
    return InterlockedIncrement(&impl_from_root(iface)->ref);
}

static ULONG WINAPI FragmentRoot_Release(IRawElementProviderFragmentRoot *iface)
{
    return InterlockedDecrement(&impl_from_root(iface)->ref);
}

static HRESULT WINAPI FragmentRoot_ElementProviderFromPoint(IRawElementProviderFragmentRoot *iface, double x, double y,
        IRawElementProviderFragment **ret_val)
{
    *ret_val = NULL;
    return S_OK;
}

static HRESULT WINAPI FragmentRoot_GetFocus(IRawElementProviderFragmentRoot *iface,
        IRawElementProviderFragment **ret_val)
{
    *ret_val = NULL;
    return S_OK;
}

static IRawElementProviderFragmentRootVtbl FragmentRootVtbl =
{
    FragmentRoot_QueryInterface,
    FragmentRoot_AddRef,
    FragmentRoot_Release,
    FragmentRoot_ElementProviderFromPoint,
    FragmentRoot_GetFocus,
};

static void init_provider(struct TestProvider *prov, const WCHAR *name, int id)
{
    memset(prov, 0, sizeof(*prov));
    prov->IRawElementProviderSimple_iface.lpVtbl = &SimpleVtbl;
    prov->IRawElementProviderFragment_iface.lpVtbl = &FragmentVtbl;
    prov->IRawElementProviderFragmentRoot_iface.lpVtbl = &FragmentRootVtbl;
    prov->ref = 1;
    prov->name = name;
    prov->id = id;
}

static void set_tree(HWND hwnd, BOOL with_children)
{
    init_provider(&Root, L"Root", 0);
    init_provider(&Child1, L"Child1", 1);
    init_provider(&Child2, L"Child2", 2);
    Root.hwnd = hwnd;
    if (!with_children)
        return;

    Root.first_child = &Child1;
    Root.last_child = &Child2;
    Child1.parent = Child2.parent = &Root;
    Child1.next = &Child2;
    Child2.prev = &Child1;
}

static LRESULT WINAPI TestWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_GETOBJECT && (LONG)lparam == UiaRootObjectId)
        return UiaReturnRawElementProvider(hwnd, wparam, lparam, &Root.IRawElementProviderSimple_iface);

    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static void check_cached_name_(IUIAutomationElement *elem, const WCHAR *name, int line)
{
    BSTR str = NULL;
    HRESULT hr;

    hr = IUIAutomationElement_get_CachedName(elem, &str);
    ok_(__FILE__, line)(hr == S_OK, "get_CachedName returned 0x%lx\n", hr);
    if (SUCCEEDED(hr))
        ok_(__FILE__, line)(str && !wcscmp(str, name), "Unexpected name %S\n", str ? str : L"(null)");
    SysFreeString(str);
}
#define check_cached_name(elem, name) check_cached_name_(elem, name, __LINE__)

static void check_cached_children_(IUIAutomationElement *elem, int line)
{
    IUIAutomationElementArray *children = NULL;
    IUIAutomationElement *child;
    int length = -1;
    HRESULT hr;

    hr = IUIAutomationElement_GetCachedChildren(elem, &children);
    ok_(__FILE__, line)(hr == S_OK, "GetCachedChildren returned 0x%lx\n", hr);
    ok_(__FILE__, line)(children != NULL, "No cached children\n");
    if (!children)
        return;

    hr = IUIAutomationElementArray_get_Length(children, &length);
    ok_(__FILE__, line)(hr == S_OK, "get_Length returned 0x%lx\n", hr);
    ok_(__FILE__, line)(length == 2, "Unexpected length %d\n", length);

    if (length == 2)
    {
        hr = IUIAutomationElementArray_GetElement(children, 0, &child);
        ok_(__FILE__, line)(hr == S_OK, "GetElement returned 0x%lx\n", hr);
        if (SUCCEEDED(hr))
        {
            check_cached_name_(child, L"Child1", line);
            IUIAutomationElement_Release(child);
        }

        hr = IUIAutomationElementArray_GetElement(children, 1, &child);
        ok_(__FILE__, line)(hr == S_OK, "GetElement returned 0x%lx\n", hr);
        if (SUCCEEDED(hr))
        {
            check_cached_name_(child, L"Child2", line);
            IUIAutomationElement_Release(child);
        }
    }

    IUIAutomationElementArray_Release(children);
}
#define check_cached_children(elem) check_cached_children_(elem, __LINE__)

static IUIAutomationCacheRequest *create_cache_request(IUIAutomation *uia, enum TreeScope scope,
        enum AutomationElementMode mode)
{
    IUIAutomationCacheRequest *cache_req = NULL;
    IUIAutomationCondition *cond = NULL;
    HRESULT hr;

    hr = IUIAutomation_CreateCacheRequest(uia, &cache_req);
    ok(hr == S_OK, "CreateCacheRequest returned 0x%lx\n", hr);
    if (FAILED(hr))
        return NULL;

    hr = IUIAutomation_get_RawViewCondition(uia, &cond);
    ok(hr == S_OK, "get_RawViewCondition returned 0x%lx\n", hr);
    hr = IUIAutomationCacheRequest_put_TreeFilter(cache_req, cond);
    ok(hr == S_OK, "put_TreeFilter returned 0x%lx\n", hr);
    IUIAutomationCondition_Release(cond);

    hr = IUIAutomationCacheRequest_AddProperty(cache_req, UIA_NamePropertyId);
    ok(hr == S_OK, "AddProperty returned 0x%lx\n", hr);
    hr = IUIAutomationCacheRequest_put_TreeScope(cache_req, scope);
    ok(hr == S_OK, "put_TreeScope(0x%x) returned 0x%lx\n", scope, hr);
    hr = IUIAutomationCacheRequest_put_AutomationElementMode(cache_req, mode);
    ok(hr == S_OK, "put_AutomationElementMode(%d) returned 0x%lx\n", mode, hr);
    return cache_req;
}

static HRESULT get_cached_element(IUIAutomation *uia, HWND hwnd, IUIAutomationCacheRequest *cache_req,
        IUIAutomationElement **out_elem)
{
    IUIAutomationElement *elem = NULL;
    HRESULT hr;

    *out_elem = NULL;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &elem);
    ok(hr == S_OK, "ElementFromHandle returned 0x%lx\n", hr);
    if (FAILED(hr))
        return hr;

    hr = IUIAutomationElement_BuildUpdatedCache(elem, cache_req, out_elem);
    IUIAutomationElement_Release(elem);
    return hr;
}

static void test_tree_scope_values(IUIAutomation *uia)
{
    static const struct
    {
        enum TreeScope scope;
        HRESULT hr;
    } tests[] =
    {
        { TreeScope_Element, S_OK },
        { TreeScope_Children, S_OK },
        { TreeScope_Element | TreeScope_Children, S_OK },
        { TreeScope_Descendants, S_OK },
        { TreeScope_Subtree, S_OK },
        { TreeScope_Parent, E_INVALIDARG },
        { TreeScope_Ancestors, E_INVALIDARG },
    };
    IUIAutomationCacheRequest *cache_req;
    enum AutomationElementMode mode;
    enum TreeScope scope;
    unsigned int i;
    HRESULT hr;

    hr = IUIAutomation_CreateCacheRequest(uia, &cache_req);
    ok(hr == S_OK, "CreateCacheRequest returned 0x%lx\n", hr);
    if (FAILED(hr))
        return;

    for (i = 0; i < ARRAYSIZE(tests); i++)
    {
        hr = IUIAutomationCacheRequest_put_TreeScope(cache_req, TreeScope_Element);
        ok(hr == S_OK, "put_TreeScope returned 0x%lx\n", hr);
        hr = IUIAutomationCacheRequest_put_TreeScope(cache_req, tests[i].scope);
        ok(hr == tests[i].hr, "%u: put_TreeScope(0x%x) returned 0x%lx\n", i, tests[i].scope, hr);
        scope = 0;
        hr = IUIAutomationCacheRequest_get_TreeScope(cache_req, &scope);
        ok(hr == S_OK, "get_TreeScope returned 0x%lx\n", hr);
        ok(scope == (SUCCEEDED(tests[i].hr) ? tests[i].scope : TreeScope_Element),
           "%u: Unexpected scope 0x%x\n", i, scope);
    }

    hr = IUIAutomationCacheRequest_put_AutomationElementMode(cache_req, AutomationElementMode_None);
    ok(hr == S_OK, "put_AutomationElementMode returned 0x%lx\n", hr);
    mode = -1;
    hr = IUIAutomationCacheRequest_get_AutomationElementMode(cache_req, &mode);
    ok(hr == S_OK, "get_AutomationElementMode returned 0x%lx\n", hr);
    ok(mode == AutomationElementMode_None, "Unexpected mode %d\n", mode);

    IUIAutomationCacheRequest_Release(cache_req);
}

static void test_cached_children(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElementArray *children;
    IUIAutomationCacheRequest *cache_req;
    IUIAutomationElement *elem, *elem2;
    BSTR str;
    HRESULT hr;

    /* Element and its children. */
    set_tree(hwnd, TRUE);
    cache_req = create_cache_request(uia, TreeScope_Element | TreeScope_Children, AutomationElementMode_Full);
    elem = NULL;
    hr = get_cached_element(uia, hwnd, cache_req, &elem);
    ok(hr == S_OK, "BuildUpdatedCache returned 0x%lx\n", hr);
    ok(elem != NULL, "No element\n");
    if (elem)
    {
        check_cached_name(elem, L"Root");
        check_cached_children(elem);
        IUIAutomationElement_Release(elem);
    }
    IUIAutomationCacheRequest_Release(cache_req);

    /* Children only: the element itself has neither cached values nor a live reference. */
    cache_req = create_cache_request(uia, TreeScope_Children, AutomationElementMode_Full);
    elem = NULL;
    hr = get_cached_element(uia, hwnd, cache_req, &elem);
    ok(hr == S_OK, "BuildUpdatedCache returned 0x%lx\n", hr);
    ok(elem != NULL, "No element\n");
    if (elem)
    {
        str = (BSTR)0xdeadbeef;
        hr = IUIAutomationElement_get_CachedName(elem, &str);
        ok(hr == E_INVALIDARG, "get_CachedName returned 0x%lx\n", hr);
        check_cached_children(elem);

        str = (BSTR)0xdeadbeef;
        hr = IUIAutomationElement_get_CurrentName(elem, &str);
        ok(hr == E_FAIL, "get_CurrentName returned 0x%lx\n", hr);
        ok(str == (BSTR)0xdeadbeef, "Unexpected name %p\n", str);
        IUIAutomationElement_Release(elem);
    }
    IUIAutomationCacheRequest_Release(cache_req);

    /* Children were not requested. */
    cache_req = create_cache_request(uia, TreeScope_Element, AutomationElementMode_Full);
    elem = NULL;
    hr = get_cached_element(uia, hwnd, cache_req, &elem);
    ok(hr == S_OK, "BuildUpdatedCache returned 0x%lx\n", hr);
    if (elem)
    {
        children = (void *)0xdeadbeef;
        hr = IUIAutomationElement_GetCachedChildren(elem, &children);
        ok(hr == S_OK, "GetCachedChildren returned 0x%lx\n", hr);
        ok(children == NULL, "Unexpected children %p\n", children);

        /* Updating the cache with a children scope. */
        IUIAutomationCacheRequest_Release(cache_req);
        cache_req = create_cache_request(uia, TreeScope_Element | TreeScope_Children, AutomationElementMode_Full);
        elem2 = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(elem, cache_req, &elem2);
        ok(hr == S_OK, "BuildUpdatedCache returned 0x%lx\n", hr);
        if (elem2)
        {
            check_cached_name(elem2, L"Root");
            check_cached_children(elem2);
            IUIAutomationElement_Release(elem2);
        }
        IUIAutomationElement_Release(elem);
    }
    IUIAutomationCacheRequest_Release(cache_req);

    /* Children requested, but there are none. */
    set_tree(hwnd, FALSE);
    cache_req = create_cache_request(uia, TreeScope_Element | TreeScope_Children, AutomationElementMode_Full);
    elem = NULL;
    hr = get_cached_element(uia, hwnd, cache_req, &elem);
    ok(hr == S_OK, "BuildUpdatedCache returned 0x%lx\n", hr);
    if (elem)
    {
        children = (void *)0xdeadbeef;
        hr = IUIAutomationElement_GetCachedChildren(elem, &children);
        ok(hr == S_OK, "GetCachedChildren returned 0x%lx\n", hr);
        ok(children == NULL, "Unexpected children %p\n", children);
        if (children && children != (void *)0xdeadbeef)
        {
            int length = -1;

            hr = IUIAutomationElementArray_get_Length(children, &length);
            ok(hr == S_OK, "get_Length returned 0x%lx\n", hr);
            ok(length == 0, "Unexpected length %d\n", length);
            IUIAutomationElementArray_Release(children);
        }
        IUIAutomationElement_Release(elem);
    }
    IUIAutomationCacheRequest_Release(cache_req);
}

static void test_element_mode_none(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationCacheRequest *cache_req;
    IUIAutomationElement *elem, *elem2;
    BSTR str;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    cache_req = create_cache_request(uia, TreeScope_Element | TreeScope_Children, AutomationElementMode_None);
    elem = NULL;
    hr = get_cached_element(uia, hwnd, cache_req, &elem);
    ok(hr == S_OK, "BuildUpdatedCache returned 0x%lx\n", hr);
    ok(elem != NULL, "No element\n");
    if (elem)
    {
        check_cached_name(elem, L"Root");
        check_cached_children(elem);

        str = (BSTR)0xdeadbeef;
        hr = IUIAutomationElement_get_CurrentName(elem, &str);
        ok(hr == E_FAIL, "get_CurrentName returned 0x%lx\n", hr);
        ok(str == (BSTR)0xdeadbeef, "Unexpected name %p\n", str);

        elem2 = (void *)0xdeadbeef;
        hr = IUIAutomationElement_BuildUpdatedCache(elem, cache_req, &elem2);
        ok(hr == E_FAIL, "BuildUpdatedCache returned 0x%lx\n", hr);
        ok(elem2 == NULL, "Unexpected element %p\n", elem2);
        if (elem2 && elem2 != (void *)0xdeadbeef)
            IUIAutomationElement_Release(elem2);
        IUIAutomationElement_Release(elem);
    }
    IUIAutomationCacheRequest_Release(cache_req);
}

static void check_string_property(HRESULT hr, VARIANT *value, const WCHAR *expected, const char *what)
{
    ok(hr == S_OK, "%s returned %#lx\n", what, hr);
    ok(V_VT(value) == VT_BSTR, "%s returned variant type %u\n", what, V_VT(value));
    if (V_VT(value) == VT_BSTR)
        ok(V_BSTR(value) && !lstrcmpW(V_BSTR(value), expected), "%s returned %s\n", what,
                wine_dbgstr_w(V_BSTR(value)));
    VariantClear(value);
}

static void check_unsupported_property(HRESULT hr, VARIANT *value, IUnknown *expected, const char *what)
{
    ok(hr == S_OK, "%s returned %#lx\n", what, hr);
    ok(V_VT(value) == VT_UNKNOWN && V_UNKNOWN(value) == expected,
            "%s returned type %u, expected the unsupported value\n", what, V_VT(value));
    VariantClear(value);
}

static void test_property_getters(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUnknown *not_supported = NULL;
    VARIANT value;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_get_ReservedNotSupportedValue(uia, &not_supported);
    ok(hr == S_OK && not_supported, "Getting the unsupported value returned %#lx, %p\n", hr, not_supported);
    if (!not_supported)
        return;

    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "ElementFromHandle returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    VariantInit(&value);
    hr = IUIAutomationElement_GetCurrentPropertyValue(element, UIA_NamePropertyId, &value);
    check_string_property(hr, &value, L"Root", "current name");
    hr = IUIAutomationElement_GetCurrentPropertyValue(element, UIA_FullDescriptionPropertyId, &value);
    check_string_property(hr, &value, L"", "current description");
    hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_FullDescriptionPropertyId, FALSE, &value);
    check_string_property(hr, &value, L"", "current description with defaults");
    hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_FullDescriptionPropertyId, TRUE, &value);
    check_unsupported_property(hr, &value, not_supported, "current description without defaults");

    hr = IUIAutomationElement_GetCurrentPropertyValue(element, UIA_NamePropertyId, NULL);
    ok(hr == E_POINTER, "Current property with null output returned %#lx\n", hr);
    V_VT(&value) = VT_I4;
    hr = IUIAutomationElement_GetCachedPropertyValue(element, UIA_NamePropertyId, &value);
    ok(hr == E_INVALIDARG && V_VT(&value) == VT_EMPTY,
            "Uncached name returned %#lx with variant type %u\n", hr, V_VT(&value));
    VariantClear(&value);

    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_FullDescriptionPropertyId);
    ok(hr == S_OK, "Adding the description returned %#lx\n", hr);
    hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
    ok(hr == S_OK && cached, "BuildUpdatedCache returned %#lx, %p\n", hr, cached);
    if (!cached)
        goto done;

    hr = IUIAutomationElement_GetCachedPropertyValue(cached, UIA_NamePropertyId, &value);
    check_string_property(hr, &value, L"Root", "cached name");
    hr = IUIAutomationElement_GetCachedPropertyValueEx(cached, UIA_FullDescriptionPropertyId, TRUE, &value);
    check_unsupported_property(hr, &value, not_supported, "cached description without defaults");
    hr = IUIAutomationElement_GetCachedPropertyValue(cached, UIA_FullDescriptionPropertyId, &value);
    check_string_property(hr, &value, L"", "cached description");
    hr = IUIAutomationElement_GetCachedPropertyValueEx(cached, UIA_FullDescriptionPropertyId, FALSE, &value);
    check_string_property(hr, &value, L"", "cached description with defaults");

    hr = IUIAutomationElement_GetCachedPropertyValue(cached, UIA_NamePropertyId, NULL);
    ok(hr == E_POINTER, "Cached property with null output returned %#lx\n", hr);
    V_VT(&value) = VT_I4;
    hr = IUIAutomationElement_GetCachedPropertyValue(cached, UIA_ItemStatusPropertyId, &value);
    ok(hr == E_INVALIDARG && V_VT(&value) == VT_EMPTY,
            "Unrequested property returned %#lx with variant type %u\n", hr, V_VT(&value));
    VariantClear(&value);
    V_VT(&value) = VT_I4;
    hr = IUIAutomationElement_GetCurrentPropertyValue(cached, UIA_NamePropertyId, &value);
    ok(hr == E_FAIL && V_VT(&value) == VT_EMPTY,
            "Cache-only current name returned %#lx with variant type %u\n", hr, V_VT(&value));
    VariantClear(&value);
    V_VT(&value) = VT_I4;
    hr = IUIAutomationElement_GetCurrentPropertyValueEx(cached, 39999, TRUE, &value);
    ok(hr == E_INVALIDARG && V_VT(&value) == VT_EMPTY,
            "Invalid cache-only current property returned %#lx with variant type %u\n", hr, V_VT(&value));
    VariantClear(&value);

done:
    if (cached)
        IUIAutomationElement_Release(cached);
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (element)
        IUIAutomationElement_Release(element);
    IUnknown_Release(not_supported);
}

START_TEST(CacheRequest)
{
    IUIAutomation *uia = NULL;
    WNDCLASSW wc = { 0 };
    HWND hwnd;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK, "CoCreateInstance returned 0x%lx\n", hr);
    if (FAILED(hr))
    {
        CoUninitialize();
        return;
    }

    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"CacheRequestTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(L"CacheRequestTest", L"Root", WS_POPUP, 0, 0, 100, 100, NULL, NULL,
                         wc.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindow failed\n");

    test_tree_scope_values(uia);
    test_cached_children(uia, hwnd);
    test_element_mode_none(uia, hwnd);
    test_property_getters(uia, hwnd);

    DestroyWindow(hwnd);
    UnregisterClassW(L"CacheRequestTest", wc.hInstance);
    IUIAutomation_Release(uia);
    CoUninitialize();
}
