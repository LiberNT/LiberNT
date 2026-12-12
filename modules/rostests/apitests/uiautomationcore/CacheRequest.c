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
    IRawElementProviderSimple3 IRawElementProviderSimple3_iface;
    IRawElementProviderFragment IRawElementProviderFragment_iface;
    IRawElementProviderFragmentRoot IRawElementProviderFragmentRoot_iface;
    LONG ref;
    const WCHAR *name;
    int id;
    HWND hwnd;
    BOOL exclude_control, exclude_content;
    struct TestProvider *parent;
    struct TestProvider *first_child;
    struct TestProvider *last_child;
    struct TestProvider *next;
    struct TestProvider *prev;
    BOOL provide_metadata, metadata_on_owner;
};

static struct TestProvider Root, Child1, Child2, Child3;
static unsigned int clickable_mode;
static BOOL clickable_fixture;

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
    else if (This->provide_metadata && (IsEqualIID(riid, &IID_IRawElementProviderSimple2) ||
            IsEqualIID(riid, &IID_IRawElementProviderSimple3)))
        *ppv = &This->IRawElementProviderSimple3_iface;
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
    if (impl_from_simple(iface)->metadata_on_owner)
        *ret_val |= ProviderOptions_UseComThreading;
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

    case UIA_ClickablePointPropertyId:
        if (clickable_mode)
        {
            LONG index = 4;
            double x = clickable_mode == 2 ? -90.7 : 160.9;
            double y = clickable_mode == 2 ? -33.3 : 158.6;
            SAFEARRAY *array = SafeArrayCreateVector(VT_R8, 4, clickable_mode == 3 ? 1 : 2);

            if (!array)
                return E_OUTOFMEMORY;
            SafeArrayPutElement(array, &index, &x);
            index++;
            if (clickable_mode != 3)
                SafeArrayPutElement(array, &index, &y);
            V_VT(ret_val) = VT_R8 | VT_ARRAY;
            V_ARRAY(ret_val) = array;
        }
        break;

    case UIA_ControlTypePropertyId:
        V_VT(ret_val) = VT_I4;
        V_I4(ret_val) = UIA_ButtonControlTypeId;
        break;

    case UIA_IsControlElementPropertyId:
        if (This->exclude_control)
        {
            V_VT(ret_val) = VT_BOOL;
            V_BOOL(ret_val) = VARIANT_FALSE;
        }
        break;

    case UIA_IsContentElementPropertyId:
        if (This->exclude_content)
        {
            V_VT(ret_val) = VT_BOOL;
            V_BOOL(ret_val) = VARIANT_FALSE;
        }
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

static struct TestProvider *impl_from_metadata(IRawElementProviderSimple3 *iface)
{
    return CONTAINING_RECORD(iface, struct TestProvider, IRawElementProviderSimple3_iface);
}

static HRESULT WINAPI Metadata_QueryInterface(IRawElementProviderSimple3 *iface, REFIID iid, void **out)
{
    return Simple_QueryInterface(&impl_from_metadata(iface)->IRawElementProviderSimple_iface, iid, out);
}

static ULONG WINAPI Metadata_AddRef(IRawElementProviderSimple3 *iface)
{
    return Simple_AddRef(&impl_from_metadata(iface)->IRawElementProviderSimple_iface);
}

static ULONG WINAPI Metadata_Release(IRawElementProviderSimple3 *iface)
{
    return Simple_Release(&impl_from_metadata(iface)->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI Metadata_get_ProviderOptions(IRawElementProviderSimple3 *iface, enum ProviderOptions *out)
{
    return Simple_get_ProviderOptions(&impl_from_metadata(iface)->IRawElementProviderSimple_iface, out);
}

static HRESULT WINAPI Metadata_GetPatternProvider(IRawElementProviderSimple3 *iface, PATTERNID pattern,
        IUnknown **out)
{
    return Simple_GetPatternProvider(&impl_from_metadata(iface)->IRawElementProviderSimple_iface, pattern, out);
}

static HRESULT WINAPI Metadata_GetPropertyValue(IRawElementProviderSimple3 *iface, PROPERTYID property, VARIANT *out)
{
    return Simple_GetPropertyValue(&impl_from_metadata(iface)->IRawElementProviderSimple_iface, property, out);
}

static HRESULT WINAPI Metadata_get_HostRawElementProvider(IRawElementProviderSimple3 *iface,
        IRawElementProviderSimple **out)
{
    return Simple_get_HostRawElementProvider(&impl_from_metadata(iface)->IRawElementProviderSimple_iface, out);
}

static LONG menu_calls, menu_provider, menu_owner;
static LONG menu_result = E_NOTIMPL;

static HRESULT WINAPI Metadata_ShowContextMenu(IRawElementProviderSimple3 *iface)
{
    InterlockedIncrement(&menu_calls);
    InterlockedExchange(&menu_provider, impl_from_metadata(iface)->id);
    InterlockedExchange(&menu_owner, GetCurrentThreadId());
    return InterlockedCompareExchange(&menu_result, 0, 0);
}

static LONG metadata_mode, metadata_calls, metadata_target, metadata_id, metadata_owner;

static HRESULT WINAPI Metadata_GetMetadataValue(IRawElementProviderSimple3 *iface, int target, METADATAID metadata,
        VARIANT *out)
{
    InterlockedIncrement(&metadata_calls);
    InterlockedExchange(&metadata_owner, GetCurrentThreadId());
    InterlockedExchange(&metadata_target, target);
    InterlockedExchange(&metadata_id, metadata);
    VariantInit(out);
    switch (InterlockedCompareExchange(&metadata_mode, 0, 0))
    {
    case 1:
        V_VT(out) = VT_I4;
        V_I4(out) = SayAsInterpretAs_Date;
        return S_OK;
    case 2:
        return S_OK;
    case 3:
        return E_ACCESSDENIED;
    case 4:
        V_VT(out) = VT_I4;
        V_I4(out) = SayAsInterpretAs_Number;
        return S_FALSE;
    case 5:
        V_VT(out) = VT_BSTR;
        V_BSTR(out) = SysAllocString(L"sample metadata");
        return S_OK;
    case 6:
        return E_NOTIMPL;
    default:
        V_VT(out) = VT_UNKNOWN;
        return UiaGetReservedNotSupportedValue(&V_UNKNOWN(out));
    }
}

static IRawElementProviderSimple3Vtbl MetadataVtbl =
{
    Metadata_QueryInterface,
    Metadata_AddRef,
    Metadata_Release,
    Metadata_get_ProviderOptions,
    Metadata_GetPatternProvider,
    Metadata_GetPropertyValue,
    Metadata_get_HostRawElementProvider,
    Metadata_ShowContextMenu,
    Metadata_GetMetadataValue,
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
    if (clickable_fixture && impl_from_fragment(iface) == &Child1)
    {
        ret_val->left = 140;
        ret_val->top = 140;
        ret_val->width = 80;
        ret_val->height = 50;
    }
    return S_OK;
}

static HRESULT WINAPI Fragment_GetEmbeddedFragmentRoots(IRawElementProviderFragment *iface, SAFEARRAY **ret_val)
{
    *ret_val = NULL;
    return S_OK;
}

static LONG focus_calls, focus_provider;
static HRESULT focus_result;

static HRESULT WINAPI Fragment_SetFocus(IRawElementProviderFragment *iface)
{
    InterlockedIncrement(&focus_calls);
    InterlockedExchange(&focus_provider, impl_from_fragment(iface)->id);
    return focus_result;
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

static const POINT provider_point = {180, 170};
static LONG point_mode, point_callbacks;

static HRESULT WINAPI FragmentRoot_ElementProviderFromPoint(IRawElementProviderFragmentRoot *iface, double x, double y,
        IRawElementProviderFragment **ret_val)
{
    LONG mode = InterlockedCompareExchange(&point_mode, 0, 0);

    *ret_val = NULL;
    InterlockedIncrement(&point_callbacks);
    if (!clickable_fixture)
        ok(x == provider_point.x && y == provider_point.y, "Provider got (%g, %g)\n", x, y);
    if (mode == 1)
        *ret_val = &Child1.IRawElementProviderFragment_iface;
    else if (mode == 2)
        *ret_val = &Root.IRawElementProviderFragment_iface;
    else if (mode == 3)
        return E_FAIL;
    else if (mode == 4)
        return E_NOTIMPL;
    if (*ret_val)
        IRawElementProviderFragment_AddRef(*ret_val);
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

static void check_runtime_id_match(IUIAutomation *automation, SAFEARRAY *left, SAFEARRAY *right,
        HRESULT expected_status, BOOL expected_match)
{
    BOOL match = 42;
    HRESULT hr = IUIAutomation_CompareRuntimeIds(automation, left, right, &match);

    ok(hr == expected_status, "CompareRuntimeIds returned %#lx, expected %#lx\n", hr, expected_status);
    ok(match == expected_match, "CompareRuntimeIds returned match %d, expected %d\n", match, expected_match);
}

static void check_element_match(IUIAutomation *automation, IUIAutomationElement *left,
        IUIAutomationElement *right, HRESULT expected_status, BOOL expected_match)
{
    BOOL match = 42;
    HRESULT hr = IUIAutomation_CompareElements(automation, left, right, &match);

    ok(hr == expected_status, "CompareElements returned %#lx, expected %#lx\n", hr, expected_status);
    ok(match == expected_match, "CompareElements returned match %d, expected %d\n", match, expected_match);
}

static SAFEARRAY *make_runtime_id(VARTYPE type, LONG bound, LONG count)
{
    SAFEARRAY *array = SafeArrayCreateVector(type, bound, count);
    LONG i, value;
    HRESULT hr;

    ok(!!array, "Creating a runtime ID failed\n");
    if (!array)
        return NULL;

    for (i = 0; i < count; i++)
    {
        LONG index = bound + i;

        value = i - 2;
        hr = SafeArrayPutElement(array, &index, &value);
        ok(hr == S_OK, "Writing runtime ID entry %ld returned %#lx\n", index, hr);
    }
    return array;
}

static void test_root_cache(IUIAutomation *automation)
{
    IUIAutomationElement *root = NULL, *cached, *sentinel = (void *)0xdeadbeef;
    IUIAutomationCacheRequest *request = NULL;
    BSTR name = NULL, current;
    SAFEARRAY *id;
    HRESULT hr;
    unsigned int i;

    hr = IUIAutomation_GetRootElement(automation, &root);
    ok(hr == S_OK && root, "Getting the desktop root returned %#lx\n", hr);
    if (!root)
        return;

    hr = IUIAutomationElement_get_CurrentName(root, &name);
    ok(hr == S_OK && name, "Getting the live root name returned %#lx\n", hr);
    hr = IUIAutomation_CreateCacheRequest(automation, &request);
    ok(hr == S_OK && request, "Creating a cache request returned %#lx\n", hr);
    if (!request)
        goto done;

    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_NamePropertyId);
    ok(hr == S_OK, "Adding the name property returned %#lx\n", hr);
    hr = IUIAutomation_GetRootElementBuildCache(automation, request, NULL);
    ok(hr == E_POINTER, "Getting the cached root without an output returned %#lx\n", hr);
    cached = sentinel;
    hr = IUIAutomation_GetRootElementBuildCache(automation, NULL, &cached);
    ok(hr == E_POINTER && !cached, "Getting the cached root without a request returned %#lx, %p\n", hr, cached);

    for (i = 0; i < 2; i++)
    {
        hr = IUIAutomationCacheRequest_put_AutomationElementMode(request,
                i ? AutomationElementMode_None : AutomationElementMode_Full);
        ok(hr == S_OK, "Setting automation element mode %u returned %#lx\n", i, hr);

        cached = NULL;
        hr = IUIAutomation_GetRootElementBuildCache(automation, request, &cached);
        ok(hr == S_OK && cached, "Getting the root with cache mode %u returned %#lx\n", i, hr);
        if (!cached)
            continue;

        check_element_match(automation, root, cached, S_OK, TRUE);
        if (name)
            check_cached_name(cached, name);
        id = NULL;
        hr = IUIAutomationElement_GetRuntimeId(cached, &id);
        ok(hr == S_OK && id, "Getting the cached root runtime ID returned %#lx\n", hr);
        SafeArrayDestroy(id);
        current = NULL;
        hr = IUIAutomationElement_get_CurrentName(cached, &current);
        ok(hr == (i ? E_FAIL : S_OK), "Getting the current root name in mode %u returned %#lx\n", i, hr);
        SysFreeString(current);
        IUIAutomationElement_Release(cached);
    }

    IUIAutomationCacheRequest_Release(request);
done:
    SysFreeString(name);
    IUIAutomationElement_Release(root);
}

static void test_content_condition(IUIAutomationCondition *condition)
{
    IUIAutomationNotCondition *not_condition = NULL;
    IUIAutomationOrCondition *or_condition = NULL;
    IUIAutomationCondition *child = NULL;
    SAFEARRAY *children = NULL;
    VARTYPE type;
    LONG i, lower, upper;
    HRESULT hr;

    hr = IUIAutomationCondition_QueryInterface(condition, &IID_IUIAutomationNotCondition, (void **)&not_condition);
    ok(hr == S_OK && not_condition, "Querying the content Not condition returned %#lx\n", hr);
    if (!not_condition)
        return;

    hr = IUIAutomationNotCondition_GetChild(not_condition, &child);
    ok(hr == S_OK && child, "Getting the content Not child returned %#lx\n", hr);
    if (child)
    {
        hr = IUIAutomationCondition_QueryInterface(child, &IID_IUIAutomationOrCondition, (void **)&or_condition);
        ok(hr == S_OK && or_condition, "Querying the content Or condition returned %#lx\n", hr);
        IUIAutomationCondition_Release(child);
    }
    IUIAutomationNotCondition_Release(not_condition);
    if (!or_condition)
        return;

    hr = IUIAutomationOrCondition_GetChildren(or_condition, &children);
    ok(hr == S_OK && children, "Getting the Or children array returned %#lx\n", hr);
    IUIAutomationOrCondition_Release(or_condition);
    if (!children)
        return;

    type = VT_EMPTY;
    hr = SafeArrayGetVartype(children, &type);
    ok(hr == S_OK && type == VT_UNKNOWN && SafeArrayGetDim(children) == 1, "Unexpected condition array type\n");
    lower = 0;
    upper = -1;
    SafeArrayGetLBound(children, 1, &lower);
    SafeArrayGetUBound(children, 1, &upper);
    ok(lower == 0 && upper == 1, "Unexpected condition array bounds %ld, %ld\n", lower, upper);

    if (type == VT_UNKNOWN && lower == 0 && upper == 1)
    {
        for (i = lower; i <= upper; i++)
        {
            IUIAutomationPropertyCondition *property = NULL;
            IUnknown *unknown = NULL;
            PROPERTYID id = 0;

            hr = SafeArrayGetElement(children, &i, &unknown);
            ok(hr == S_OK && unknown, "Reading condition %ld from the array returned %#lx\n", i, hr);
            if (!unknown)
                continue;

            hr = IUnknown_QueryInterface(unknown, &IID_IUIAutomationPropertyCondition, (void **)&property);
            ok(hr == S_OK && property, "Querying property condition %ld returned %#lx\n", i, hr);
            if (property)
            {
                hr = IUIAutomationPropertyCondition_get_PropertyId(property, &id);
                ok(hr == S_OK && id == (i ? UIA_IsContentElementPropertyId : UIA_IsControlElementPropertyId),
                        "Getting property condition %ld returned %#lx, ID %d\n", i, hr, id);
                IUIAutomationPropertyCondition_Release(property);
            }
            IUnknown_Release(unknown);
        }
    }
    SafeArrayDestroy(children);
}

static void test_filtered_siblings(IUIAutomationTreeWalker *walker, IUIAutomationElement *root,
        IUIAutomationElement *first)
{
    IUIAutomationElement *last = NULL, *sibling = NULL;
    BSTR name = NULL;
    HRESULT hr;

    hr = IUIAutomationTreeWalker_GetLastChildElement(walker, root, &last);
    ok(hr == S_OK && last, "Getting the last content child returned %#lx\n", hr);
    if (!last)
        return;

    hr = IUIAutomationElement_get_CurrentName(last, &name);
    ok(hr == S_OK && name && !wcscmp(name, L"Child3"), "Last content child is %S, hr %#lx\n",
            name ? name : L"(null)", hr);
    SysFreeString(name);

    hr = IUIAutomationTreeWalker_GetNextSiblingElement(walker, first, &sibling);
    ok(hr == S_OK && !sibling, "Getting the next content sibling returned %#lx, %p\n", hr, sibling);
    if (sibling)
        IUIAutomationElement_Release(sibling);

    sibling = NULL;
    hr = IUIAutomationTreeWalker_GetPreviousSiblingElement(walker, last, &sibling);
    ok(hr == S_OK && !sibling, "Getting the previous content sibling returned %#lx, %p\n", hr, sibling);
    if (sibling)
        IUIAutomationElement_Release(sibling);
    IUIAutomationElement_Release(last);
}

static void test_standard_views(IUIAutomation *automation, HWND hwnd)
{
    static const WCHAR *const first_names[] = { L"Child1", L"Child2", L"Child3" };
    IUIAutomationCondition *condition, *again;
    IUIAutomationTreeWalker *walker;
    IUIAutomationElement *root = NULL, *child, *normalized, *raw_child = NULL;
    IUIAutomationCacheRequest *request;
    BSTR name;
    HRESULT hr;
    unsigned int i;

    set_tree(hwnd, TRUE);
    Child1.exclude_control = TRUE;
    Child2.exclude_content = TRUE;
    init_provider(&Child3, L"Child3", 3);
    Child3.parent = &Child2;
    Child2.first_child = Child2.last_child = &Child3;
    hr = IUIAutomation_ElementFromHandle(automation, hwnd, &root);
    ok(hr == S_OK && root, "Getting the provider root returned %#lx\n", hr);
    if (!root)
        return;

    request = create_cache_request(automation, TreeScope_Element, AutomationElementMode_None);
    for (i = 0; i < ARRAYSIZE(first_names); i++)
    {
        HRESULT (WINAPI *get_condition)(IUIAutomation *, IUIAutomationCondition **) =
            i == 0 ? automation->lpVtbl->get_RawViewCondition :
            i == 1 ? automation->lpVtbl->get_ControlViewCondition : automation->lpVtbl->get_ContentViewCondition;
        HRESULT (WINAPI *get_walker)(IUIAutomation *, IUIAutomationTreeWalker **) =
            i == 0 ? automation->lpVtbl->get_RawViewWalker :
            i == 1 ? automation->lpVtbl->get_ControlViewWalker : automation->lpVtbl->get_ContentViewWalker;

        hr = get_condition(automation, NULL);
        ok(hr == E_POINTER, "Getting condition %u with no output returned %#lx\n", i, hr);
        condition = again = NULL;
        hr = get_condition(automation, &condition);
        ok(hr == S_OK && condition, "Getting condition %u returned %#lx\n", i, hr);
        hr = get_condition(automation, &again);
        ok(hr == S_OK && again && again == condition, "Getting condition %u again returned %#lx, %p\n", i, hr, again);
        if (again)
            IUIAutomationCondition_Release(again);

        hr = get_walker(automation, NULL);
        ok(hr == E_POINTER, "Getting walker %u with no output returned %#lx\n", i, hr);
        walker = NULL;
        hr = get_walker(automation, &walker);
        ok(hr == S_OK && walker, "Getting walker %u returned %#lx\n", i, hr);
        if (condition)
            IUIAutomationCondition_Release(condition);
        if (!walker)
            continue;

        again = NULL;
        hr = IUIAutomationTreeWalker_get_Condition(walker, &again);
        ok(hr == S_OK && again, "Getting the condition from walker %u returned %#lx\n", i, hr);
        if (again)
        {
            if (i == 2)
                test_content_condition(again);
            IUIAutomationCondition_Release(again);
        }

        child = NULL;
        hr = IUIAutomationTreeWalker_GetFirstChildElement(walker, root, &child);
        ok(hr == S_OK && (!!child == !!first_names[i]), "Getting child in view %u returned %#lx, %p\n",
                i, hr, child);
        if (child)
        {
            name = NULL;
            hr = IUIAutomationElement_get_CurrentName(child, &name);
            ok(hr == S_OK && name && first_names[i] && !wcscmp(name, first_names[i]),
                    "Getting child name in view %u returned %#lx, %S\n", i, hr, name ? name : L"(null)");
            SysFreeString(name);
            if (!i)
            {
                IUIAutomationElement_AddRef(child);
                raw_child = child;
            }
            if (i == 2)
                test_filtered_siblings(walker, root, child);
            IUIAutomationElement_Release(child);
        }

        if (raw_child)
        {
            normalized = NULL;
            hr = IUIAutomationTreeWalker_NormalizeElement(walker, raw_child, &normalized);
            ok(hr == S_OK && normalized, "Normalizing a child in view %u returned %#lx\n", i, hr);
            if (normalized)
            {
                check_element_match(automation, i ? root : raw_child, normalized, S_OK, TRUE);
                IUIAutomationElement_Release(normalized);
            }
            if (request)
            {
                normalized = NULL;
                hr = IUIAutomationTreeWalker_NormalizeElementBuildCache(walker, raw_child, request, &normalized);
                ok(hr == S_OK && normalized, "Normalizing with a cache in view %u returned %#lx\n", i, hr);
                if (normalized)
                {
                    check_cached_name(normalized, i ? L"Root" : L"Child1");
                    IUIAutomationElement_Release(normalized);
                }
            }
        }
        IUIAutomationTreeWalker_Release(walker);
    }

    if (raw_child)
        IUIAutomationElement_Release(raw_child);
    if (request)
        IUIAutomationCacheRequest_Release(request);
    IUIAutomationElement_Release(root);
}

START_TEST(RuntimeId)
{
    IUIAutomation *automation = NULL;
    IUIAutomationElement *first = NULL, *alias = NULL, *second = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request = NULL;
    SAFEARRAY *first_id = NULL, *alias_id = NULL, *second_id = NULL, *cached_id = NULL;
    SAFEARRAY *base, *shifted, *shorter, *wrong_type, *empty;
    HWND first_window = NULL, second_window = NULL;
    HRESULT hr;
    VARTYPE type;
    LONG first_index = 7, changed_value = 9;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "CoInitializeEx returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER,
            &IID_IUIAutomation, (void **)&automation);
    ok(hr == S_OK, "Creating UI Automation returned %#lx\n", hr);
    if (FAILED(hr))
        goto done;

    test_root_cache(automation);

    base = make_runtime_id(VT_I4, 0, 3);
    shifted = make_runtime_id(VT_I4, 7, 3);
    shorter = make_runtime_id(VT_I4, 0, 2);
    wrong_type = make_runtime_id(VT_UI4, 0, 3);
    empty = make_runtime_id(VT_I4, 0, 0);
    if (base && shifted && shorter && wrong_type && empty)
    {
        check_runtime_id_match(automation, base, shifted, S_OK, TRUE);
        hr = SafeArrayPutElement(shifted, &first_index, &changed_value);
        ok(hr == S_OK, "Changing a runtime ID returned %#lx\n", hr);
        check_runtime_id_match(automation, base, shifted, S_OK, FALSE);
        check_runtime_id_match(automation, base, shorter, S_OK, FALSE);
        check_runtime_id_match(automation, empty, empty, S_OK, TRUE);
        check_runtime_id_match(automation, base, wrong_type, E_INVALIDARG, FALSE);
        check_runtime_id_match(automation, NULL, base, E_POINTER, 42);
        hr = IUIAutomation_CompareRuntimeIds(automation, base, base, NULL);
        ok(hr == E_POINTER, "CompareRuntimeIds with no output returned %#lx\n", hr);
    }
    SafeArrayDestroy(empty);
    SafeArrayDestroy(wrong_type);
    SafeArrayDestroy(shorter);
    SafeArrayDestroy(shifted);
    SafeArrayDestroy(base);

    first_window = CreateWindowExW(WS_EX_TOOLWINDOW, L"Static", L"Runtime ID first", WS_POPUP | WS_VISIBLE,
            20, 30, 240, 60, NULL, NULL, GetModuleHandleW(NULL), NULL);
    second_window = CreateWindowExW(WS_EX_TOOLWINDOW, L"Static", L"Runtime ID second", WS_POPUP | WS_VISIBLE,
            20, 120, 240, 60, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(first_window && second_window, "Creating UI Automation test windows failed with %lu\n", GetLastError());
    if (!first_window || !second_window)
        goto done;

    hr = IUIAutomation_ElementFromHandle(automation, first_window, &first);
    ok(hr == S_OK && first, "Getting the first element returned %#lx\n", hr);
    hr = IUIAutomation_ElementFromHandle(automation, first_window, &alias);
    ok(hr == S_OK && alias, "Getting the first element again returned %#lx\n", hr);
    hr = IUIAutomation_ElementFromHandle(automation, second_window, &second);
    ok(hr == S_OK && second, "Getting the second element returned %#lx\n", hr);
    if (!first || !alias || !second)
        goto done;

    hr = IUIAutomationElement_GetRuntimeId(first, &first_id);
    ok(hr == S_OK && first_id, "Getting the first runtime ID returned %#lx\n", hr);
    hr = IUIAutomationElement_GetRuntimeId(alias, &alias_id);
    ok(hr == S_OK && alias_id, "Getting the first runtime ID again returned %#lx\n", hr);
    hr = IUIAutomationElement_GetRuntimeId(second, &second_id);
    ok(hr == S_OK && second_id, "Getting the second runtime ID returned %#lx\n", hr);
    hr = IUIAutomationElement_GetRuntimeId(first, NULL);
    ok(hr == E_POINTER, "GetRuntimeId with no output returned %#lx\n", hr);
    if (first_id && alias_id && second_id)
    {
        hr = SafeArrayGetVartype(first_id, &type);
        ok(hr == S_OK && type == VT_I4 && SafeArrayGetDim(first_id) == 1, "Unexpected runtime ID format\n");
        check_runtime_id_match(automation, first_id, alias_id, S_OK, TRUE);
        check_runtime_id_match(automation, first_id, second_id, S_OK, FALSE);
    }

    check_element_match(automation, first, alias, S_OK, TRUE);
    check_element_match(automation, first, second, S_OK, FALSE);
    check_element_match(automation, NULL, first, E_POINTER, 42);

    hr = IUIAutomation_CreateCacheRequest(automation, &request);
    ok(hr == S_OK, "Creating a cache request returned %#lx\n", hr);
    if (FAILED(hr))
        goto done;

    hr = IUIAutomationCacheRequest_put_AutomationElementMode(request, AutomationElementMode_None);
    ok(hr == S_OK, "Selecting cache-only elements returned %#lx\n", hr);
    hr = IUIAutomation_ElementFromHandleBuildCache(automation, first_window, request, &cached);
    ok(hr == S_OK && cached, "Getting a cached element from the window returned %#lx\n", hr);
    if (cached)
    {
        hr = IUIAutomationElement_GetRuntimeId(cached, &cached_id);
        ok(hr == S_OK && cached_id, "Getting the cached runtime ID returned %#lx\n", hr);
        if (first_id && cached_id)
            check_runtime_id_match(automation, first_id, cached_id, S_OK, TRUE);
        check_element_match(automation, first, cached, S_OK, TRUE);
    }

done:
    SafeArrayDestroy(cached_id);
    SafeArrayDestroy(second_id);
    SafeArrayDestroy(alias_id);
    SafeArrayDestroy(first_id);
    if (cached)
        IUIAutomationElement_Release(cached);
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (second)
        IUIAutomationElement_Release(second);
    if (alias)
        IUIAutomationElement_Release(alias);
    if (first)
        IUIAutomationElement_Release(first);
    if (second_window)
        DestroyWindow(second_window);
    if (first_window)
        DestroyWindow(first_window);
    if (automation)
    {
        WNDCLASSW wc = { 0 };
        HWND provider_window;

        wc.lpfnWndProc = TestWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"StandardViewTest";
        RegisterClassW(&wc);
        provider_window = CreateWindowW(wc.lpszClassName, L"Root", WS_POPUP, 0, 0, 100, 100, NULL, NULL,
                wc.hInstance, NULL);
        ok(provider_window != NULL, "Creating the provider window failed\n");
        if (provider_window)
        {
            test_standard_views(automation, provider_window);
            DestroyWindow(provider_window);
        }
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        IUIAutomation_Release(automation);
    }
    CoUninitialize();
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

static void test_cached_parent(IUIAutomation *uia, HWND hwnd)
{
    static const struct
    {
        enum TreeScope scope;
        enum AutomationElementMode mode;
    } cases[] =
    {
        {TreeScope_Element | TreeScope_Children, AutomationElementMode_Full},
        {TreeScope_Children, AutomationElementMode_Full},
        {TreeScope_Element | TreeScope_Children, AutomationElementMode_None},
    };
    unsigned int i;

    set_tree(hwnd, TRUE);
    for (i = 0; i < ARRAYSIZE(cases); i++)
    {
        IUIAutomationCacheRequest *request;
        IUIAutomationElement *root = NULL, *child = NULL, *parent;
        IUIAutomationElementArray *children = NULL;
        HRESULT hr;

        winetest_push_context("cached parent scope %d, mode %d", cases[i].scope, cases[i].mode);
        request = create_cache_request(uia, cases[i].scope, cases[i].mode);
        if (!request)
        {
            winetest_pop_context();
            continue;
        }

        hr = get_cached_element(uia, hwnd, request, &root);
        ok(hr == S_OK && root, "Building the tree cache returned %#lx, %p\n", hr, root);
        IUIAutomationCacheRequest_Release(request);
        if (!root)
        {
            winetest_pop_context();
            continue;
        }

        parent = (void *)0xdeadbeef;
        hr = IUIAutomationElement_GetCachedParent(root, &parent);
        ok(hr == S_OK && !parent, "Cached parent of the root returned %#lx, %p\n", hr, parent);
        if (parent && parent != (void *)0xdeadbeef)
            IUIAutomationElement_Release(parent);
        hr = IUIAutomationElement_GetCachedParent(root, NULL);
        ok(hr == E_POINTER, "Cached parent with no output returned %#lx\n", hr);

        hr = IUIAutomationElement_GetCachedChildren(root, &children);
        ok(hr == S_OK && children, "Cached children of the root returned %#lx, %p\n", hr, children);
        if (children)
        {
            hr = IUIAutomationElementArray_GetElement(children, 0, &child);
            ok(hr == S_OK && child, "Getting the first cached child returned %#lx, %p\n", hr, child);
            IUIAutomationElementArray_Release(children);
        }
        IUIAutomationElement_Release(root);

        if (child)
        {
            parent = (void *)0xdeadbeef;
            hr = IUIAutomationElement_GetCachedParent(child, &parent);
            ok(hr == S_OK && parent && parent != (void *)0xdeadbeef,
                    "Parent of the retained child returned %#lx, %p\n", hr, parent);
            if (parent && parent != (void *)0xdeadbeef)
            {
                if (cases[i].scope & TreeScope_Element)
                    check_cached_name(parent, L"Root");
                else
                {
                    BSTR name = NULL;

                    hr = IUIAutomationElement_get_CachedName(parent, &name);
                    ok(hr == E_INVALIDARG && !name, "Name of an uncached parent returned %#lx, %p\n", hr, name);
                    SysFreeString(name);
                }
                check_cached_children(parent);
                IUIAutomationElement_Release(parent);
            }
            IUIAutomationElement_Release(child);
        }
        winetest_pop_context();
    }
}

struct cached_tree_node
{
    const WCHAR *name;
    const struct cached_tree_node *children;
    int count;
};

static void check_cached_tree(IUIAutomationElement *element, const struct cached_tree_node *expected)
{
    IUIAutomationElementArray *children = NULL;
    IUIAutomationElement *child;
    int count = -1, i;
    HRESULT hr;

    if (expected->name)
        check_cached_name(element, expected->name);
    else
    {
        BSTR name = NULL;

        hr = IUIAutomationElement_get_CachedName(element, &name);
        ok(hr == E_INVALIDARG && !name, "Getting an uncached name returned %#lx, %p\n", hr, name);
        SysFreeString(name);
    }

    hr = IUIAutomationElement_GetCachedChildren(element, &children);
    ok(hr == S_OK && !!children == !!expected->count, "Getting cached descendants returned %#lx, %p\n", hr, children);
    if (!children)
        return;

    hr = IUIAutomationElementArray_get_Length(children, &count);
    ok(hr == S_OK && count == expected->count, "Getting the cached child count returned %#lx, %d\n", hr, count);
    for (i = 0; i < count && i < expected->count; i++)
    {
        child = NULL;
        hr = IUIAutomationElementArray_GetElement(children, i, &child);
        ok(hr == S_OK && child, "Getting cached child %d returned %#lx, %p\n", i, hr, child);
        if (child)
        {
            check_cached_tree(child, &expected->children[i]);
            IUIAutomationElement_Release(child);
        }
    }
    IUIAutomationElementArray_Release(children);
}

static void test_cache_subtrees(IUIAutomation *uia, HWND hwnd)
{
    static const enum TreeScope scopes[] =
    {
        TreeScope_Descendants, TreeScope_Element | TreeScope_Descendants,
        TreeScope_Children | TreeScope_Descendants, TreeScope_Subtree
    };
    static const struct cached_tree_node great_grandchild[] = {{L"GreatGrandchild"}};
    static const struct cached_tree_node grandchild[] =
    {
        {L"Grandchild", great_grandchild, ARRAY_SIZE(great_grandchild)}
    };
    static const struct cached_tree_node branches[] =
    {
        {L"Child1", grandchild, ARRAY_SIZE(grandchild)},
        {L"Child2"}
    };
    static const struct cached_tree_node filtered_branches[] =
    {
        {L"Grandchild", great_grandchild, ARRAY_SIZE(great_grandchild)},
        {L"Child2"}
    };
    static struct TestProvider grand_provider, great_provider;
    IUIAutomationCondition *excluded = NULL, *filter = NULL;
    IUIAutomationCacheRequest *request;
    IUIAutomationElement *element;
    struct cached_tree_node root;
    unsigned int i, filtered;
    HRESULT hr;
    VARIANT value;

    set_tree(hwnd, TRUE);
    init_provider(&grand_provider, L"Grandchild", 3);
    init_provider(&great_provider, L"GreatGrandchild", 4);
    Child1.first_child = Child1.last_child = &grand_provider;
    grand_provider.parent = &Child1;
    grand_provider.first_child = grand_provider.last_child = &great_provider;
    great_provider.parent = &grand_provider;
    Child1.exclude_control = TRUE;

    V_VT(&value) = VT_BOOL;
    V_BOOL(&value) = VARIANT_FALSE;
    hr = IUIAutomation_CreatePropertyCondition(uia, UIA_IsControlElementPropertyId, value, &excluded);
    ok(hr == S_OK && excluded, "Getting the exclusion condition returned %#lx, %p\n", hr, excluded);
    if (excluded)
    {
        hr = IUIAutomation_CreateNotCondition(uia, excluded, &filter);
        ok(hr == S_OK && filter, "Getting the tree filter returned %#lx, %p\n", hr, filter);
        IUIAutomationCondition_Release(excluded);
    }
    for (filtered = 0; filtered <= !!filter; filtered++)
    {
        for (i = 0; i < ARRAY_SIZE(scopes); i++)
        {
            winetest_push_context("tree scope %u, filtered %u", scopes[i], filtered);
            request = create_cache_request(uia, scopes[i], filtered ? AutomationElementMode_None : AutomationElementMode_Full);
            if (request)
            {
                if (filtered)
                {
                    hr = IUIAutomationCacheRequest_put_TreeFilter(request, filter);
                    ok(hr == S_OK, "Setting the tree filter returned %#lx\n", hr);
                }
                hr = get_cached_element(uia, hwnd, request, &element);
                ok(hr == S_OK && element, "Building the descendant cache returned %#lx, %p\n", hr, element);
                if (element)
                {
                    root.name = (scopes[i] & TreeScope_Element) ? L"Root" : NULL;
                    root.children = filtered ? filtered_branches : branches;
                    root.count = ARRAY_SIZE(branches);
                    check_cached_tree(element, &root);
                    IUIAutomationElement_Release(element);
                }
                IUIAutomationCacheRequest_Release(request);
            }
            winetest_pop_context();
        }
    }
    if (filter)
        IUIAutomationCondition_Release(filter);

    set_tree(hwnd, FALSE);
    for (i = 0; i < ARRAY_SIZE(scopes); i++)
    {
        request = create_cache_request(uia, scopes[i], AutomationElementMode_None);
        if (!request)
            continue;
        hr = get_cached_element(uia, hwnd, request, &element);
        ok(hr == S_OK && element, "Caching a leaf with scope %u returned %#lx, %p\n", scopes[i], hr, element);
        if (element)
        {
            root.name = (scopes[i] & TreeScope_Element) ? L"Root" : NULL;
            root.children = NULL;
            root.count = 0;
            check_cached_tree(element, &root);
            IUIAutomationElement_Release(element);
        }
        IUIAutomationCacheRequest_Release(request);
    }
}

static void test_scalar_cache_mode(HWND hwnd)
{
    static const enum AutomationElementMode modes[] = {AutomationElementMode_Full, AutomationElementMode_None};
    PROPERTYID prop_id = UIA_NamePropertyId;
    struct UiaCacheRequest request = {NULL, TreeScope_Element, &prop_id, 1};
    HUIANODE node, cached_node;
    SAFEARRAY *data;
    VARIANT value;
    BSTR tree;
    LONG index[2], upper;
    unsigned int i;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = UiaNodeFromHandle(hwnd, &node);
    ok(hr == S_OK && node, "Getting the root node returned %#lx, %p\n", hr, node);
    if (FAILED(hr) || !node)
        return;

    for (i = 0; i < ARRAY_SIZE(modes); i++)
    {
        winetest_push_context("scalar cache mode %u", modes[i]);
        data = NULL;
        tree = NULL;
        request.automationElementMode = modes[i];
        hr = UiaGetUpdatedCache(node, &request, NormalizeState_None, NULL, &data, &tree);
        ok(hr == S_OK && data && tree && !lstrcmpW(tree, L"P)"), "Getting the scalar cache returned %#lx, %p, %S\n",
                hr, data, tree);
        SysFreeString(tree);
        if (!data)
        {
            winetest_pop_context();
            continue;
        }
        upper = -1;
        hr = SafeArrayGetUBound(data, 1, &upper);
        ok(hr == S_OK && !upper, "Getting the row bound returned %#lx, %ld\n", hr, upper);
        upper = -1;
        hr = SafeArrayGetUBound(data, 2, &upper);
        ok(hr == S_OK && upper == 1, "Getting the column bound returned %#lx, %ld\n", hr, upper);

        index[0] = index[1] = 0;
        VariantInit(&value);
        hr = SafeArrayGetElement(data, index, &value);
        ok(hr == S_OK, "Getting the cached node variant returned %#lx\n", hr);
        if (modes[i] == AutomationElementMode_None)
            ok(V_VT(&value) == VT_EMPTY, "The cache-only node column had type %u\n", V_VT(&value));
        else
        {
            cached_node = NULL;
            hr = UiaHUiaNodeFromVariant(&value, &cached_node);
            ok(hr == S_OK && cached_node, "Getting the cached node returned %#lx, %p\n", hr, cached_node);
            if (cached_node)
                UiaNodeRelease(cached_node);
        }
        VariantClear(&value);
        index[1] = 1;
        hr = SafeArrayGetElement(data, index, &value);
        ok(hr == S_OK && V_VT(&value) == VT_BSTR && !lstrcmpW(V_BSTR(&value), L"Root"),
                "Getting the property column returned %#lx, type %u\n", hr, V_VT(&value));
        VariantClear(&value);
        SafeArrayDestroy(data);
        winetest_pop_context();
    }

    UiaNodeRelease(node);
}

static void test_property_filters(IUIAutomation *uia, HWND hwnd)
{
    static const struct
    {
        PROPERTYID property;
        const WCHAR *text;
        LONG integer;
        enum PropertyConditionFlags flags;
        int expected_count;
    } cases[] =
    {
        {UIA_NamePropertyId, L"Child1", 0, PropertyConditionFlags_None, 1},
        {UIA_NamePropertyId, L"child1", 0, PropertyConditionFlags_None, 0},
        {UIA_NamePropertyId, L"cHiLd1", 0, PropertyConditionFlags_IgnoreCase, 1},
        {UIA_NamePropertyId, L"ild", 0, (enum PropertyConditionFlags)0x02, 2},
        {UIA_NamePropertyId, L"ILD", 0, (enum PropertyConditionFlags)0x02, 0},
        {UIA_NamePropertyId, L"ILD", 0, (enum PropertyConditionFlags)0x02 | PropertyConditionFlags_IgnoreCase, 2},
        {UIA_NamePropertyId, L"", 0, (enum PropertyConditionFlags)0x02, 2},
        {UIA_NamePropertyId, L"", 0, PropertyConditionFlags_None, 0},
        {UIA_NamePropertyId, L"Child1", 0, (enum PropertyConditionFlags)0x40, 1},
        {UIA_ControlTypePropertyId, NULL, UIA_ButtonControlTypeId, PropertyConditionFlags_None, 2},
        {UIA_ControlTypePropertyId, NULL, UIA_EditControlTypeId, PropertyConditionFlags_None, 0},
        {UIA_ControlTypePropertyId, NULL, UIA_ButtonControlTypeId, PropertyConditionFlags_IgnoreCase, 2},
        {UIA_ControlTypePropertyId, NULL, UIA_ButtonControlTypeId, (enum PropertyConditionFlags)0x02, 0},
        {UIA_NamePropertyId, NULL, 0, PropertyConditionFlags_None, -1},
        {UIA_ControlTypePropertyId, L"button", 0, PropertyConditionFlags_None, -1},
    };
    IUIAutomationElement *root = NULL, *child;
    IUIAutomationCondition *condition;
    IUIAutomationElementArray *matches;
    VARIANT value;
    HRESULT hr, expected_hr;
    int length, index;
    unsigned int i;

    set_tree(hwnd, TRUE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting the condition provider returned %#lx, %p\n", hr, root);
    if (!root)
        return;
    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        VariantInit(&value);
        if (cases[i].text)
        {
            V_VT(&value) = VT_BSTR;
            V_BSTR(&value) = SysAllocString(cases[i].text);
        }
        else
        {
            V_VT(&value) = VT_I4;
            V_I4(&value) = cases[i].integer;
        }

        winetest_push_context("property filter %u", i);
        condition = (void *)0xdeadbeef;
        expected_hr = cases[i].expected_count < 0 ? E_INVALIDARG : S_OK;
        if (cases[i].flags == PropertyConditionFlags_None)
            hr = IUIAutomation_CreatePropertyCondition(uia, cases[i].property, value, &condition);
        else
            hr = IUIAutomation_CreatePropertyConditionEx(uia, cases[i].property, value, cases[i].flags, &condition);

        ok(hr == expected_hr && condition != (void *)0xdeadbeef && !!condition == !!SUCCEEDED(expected_hr),
                "Creating the condition returned %#lx, %p\n", hr, condition);
        if (condition && condition != (void *)0xdeadbeef)
        {
            matches = NULL;
            hr = IUIAutomationElement_FindAll(root, TreeScope_Children, condition, &matches);
            ok(hr == S_OK && matches, "Finding matching children returned %#lx, %p\n", hr, matches);
            if (matches)
            {
                length = -1;
                hr = IUIAutomationElementArray_get_Length(matches, &length);
                ok(hr == S_OK && length == cases[i].expected_count, "Getting the matching count returned %#lx, %d\n",
                        hr, length);
                for (index = 0; index < length && index < cases[i].expected_count; index++)
                {
                    BSTR name = NULL;

                    child = NULL;
                    hr = IUIAutomationElementArray_GetElement(matches, index, &child);
                    ok(hr == S_OK && child, "Getting matching child %d returned %#lx, %p\n", index, hr, child);
                    if (child)
                    {
                        hr = IUIAutomationElement_get_CurrentName(child, &name);
                        ok(hr == S_OK && name && !lstrcmpW(name, index ? L"Child2" : L"Child1"),
                                "Getting the matching name returned %#lx, %S\n", hr, name);
                        SysFreeString(name);
                        IUIAutomationElement_Release(child);
                    }
                }
                IUIAutomationElementArray_Release(matches);
            }
            IUIAutomationCondition_Release(condition);
        }
        winetest_pop_context();
        VariantClear(&value);
    }
    IUIAutomationElement_Release(root);
}

static IUIAutomationElement point_sentinel;

static void check_point_element(HRESULT hr, IUIAutomationElement *element, const WCHAR *name,
        HRESULT current_hr, HRESULT cached_hr)
{
    BSTR value = NULL;

    ok(hr == S_OK && element && element != &point_sentinel,
            "Point lookup returned %#lx, %p\n", hr, element);
    if (!element || element == &point_sentinel)
        return;

    hr = IUIAutomationElement_get_CurrentName(element, &value);
    ok(hr == current_hr, "CurrentName returned %#lx, expected %#lx\n", hr, current_hr);
    if (current_hr == S_OK)
        ok(value && !lstrcmpW(value, name), "CurrentName returned %s, expected %s\n",
                wine_dbgstr_w(value), wine_dbgstr_w(name));
    SysFreeString(value);

    value = NULL;
    hr = IUIAutomationElement_get_CachedName(element, &value);
    ok(hr == cached_hr, "CachedName returned %#lx, expected %#lx\n", hr, cached_hr);
    if (cached_hr == S_OK)
        ok(value && !lstrcmpW(value, name), "CachedName returned %s, expected %s\n",
                wine_dbgstr_w(value), wine_dbgstr_w(name));
    SysFreeString(value);
    IUIAutomationElement_Release(element);
}

static void check_point_matches(IUIAutomation *uia, IUIAutomationElement *expected, IUIAutomationElement *actual)
{
    BOOL same = FALSE;
    HRESULT hr;

    hr = IUIAutomation_CompareElements(uia, expected, actual, &same);
    ok(hr == S_OK && same, "CompareElements returned %#lx, %d\n", hr, same);
}

static void test_point_fragment(IUIAutomation *uia)
{
    static const struct
    {
        const WCHAR *name;
        HRESULT hr;
    }
    hits[] =
    {
        {L"Root", S_OK}, {L"Child1", S_OK}, {L"Root", S_OK}, {NULL, E_FAIL}, {NULL, E_NOTIMPL},
    };
    IUIAutomationCacheRequest *full, *cache_only;
    IUIAutomationElement *element;
    unsigned int mode, kind;
    HRESULT hr;

    full = create_cache_request(uia, TreeScope_Element, AutomationElementMode_Full);
    cache_only = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    for (mode = 0; mode < ARRAY_SIZE(hits); mode++)
    {
        InterlockedExchange(&point_mode, mode);
        for (kind = 0; kind < 3; kind++)
        {
            IUIAutomationCacheRequest *request = kind == 1 ? full : cache_only;

            if (kind && !request)
                continue;
            winetest_push_context("fragment hit %u, cache mode %u", mode, kind);
            InterlockedExchange(&point_callbacks, 0);
            element = &point_sentinel;
            if (kind)
                hr = IUIAutomation_ElementFromPointBuildCache(uia, provider_point, request, &element);
            else
                hr = IUIAutomation_ElementFromPoint(uia, provider_point, &element);
            ok(point_callbacks == 1, "Expected one provider call, got %ld\n", point_callbacks);
            if (FAILED(hits[mode].hr))
            {
                ok(hr == hits[mode].hr, "Point lookup returned %#lx, expected %#lx\n", hr, hits[mode].hr);
                ok(!element, "Point lookup returned %p\n", element);
                if (element && element != &point_sentinel)
                    IUIAutomationElement_Release(element);
            }
            else
                check_point_element(hr, element, hits[mode].name, kind == 2 ? E_FAIL : S_OK,
                        kind ? S_OK : E_INVALIDARG);
            winetest_pop_context();
        }
    }

    if (full)
        IUIAutomationCacheRequest_Release(full);
    if (cache_only)
        IUIAutomationCacheRequest_Release(cache_only);
    InterlockedExchange(&point_mode, 0);
}

static void test_native_point_lookup(void)
{
    static const struct
    {
        const WCHAR *name;
        HRESULT result;
    } cases[] =
    {
        {L"Root", S_OK}, {L"Child1", S_OK}, {L"Root", S_OK},
        {NULL, E_FAIL}, {NULL, E_NOTIMPL}, {L"Child1", S_OK},
    };
    static const enum AutomationElementMode modes[] = {AutomationElementMode_None, AutomationElementMode_Full};
    HRESULT (WINAPI *from_point)(double, double, struct UiaCacheRequest *, SAFEARRAY **, BSTR *);
    struct UiaCondition view = { ConditionType_True };
    PROPERTYID name_id = UIA_NamePropertyId;
    struct UiaCacheRequest request = { &view, TreeScope_Element, &name_id, 1, NULL, 0, AutomationElementMode_None };
    VARTYPE handle_type = sizeof(void *) == 8 ? VT_I8 : VT_I4;
    unsigned int i, mode;
    BOOL stub = FALSE;
    SAFEARRAY *data;
    HUIANODE node;
    BSTR tree;
    VARIANT value;
    LONG index[2] = {0, 0};
    HRESULT hr;
    double x, y;

    from_point = (void *)GetProcAddress(GetModuleHandleW(L"uiautomationcore.dll"), "UiaNodeFromPoint");
    ok(!!from_point, "Missing UiaNodeFromPoint export.\n");
    if (!from_point)
        return;

    for (mode = 0; mode < ARRAY_SIZE(modes) && !stub; mode++)
    {
        request.automationElementMode = modes[mode];
        for (i = 0; i < ARRAY_SIZE(cases); i++)
        {
            InterlockedExchange(&point_mode, i == 5 ? 1 : i);
            InterlockedExchange(&point_callbacks, 0);
            x = provider_point.x + (i == 5 ? 0.75 : 0);
            y = provider_point.y + (i == 5 ? 0.25 : 0);
            data = NULL;
            tree = NULL;
            _SEH2_TRY
            {
                hr = from_point(x, y, &request, &data, &tree);
            }
            _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
            {
                stub = TRUE;
            }
            _SEH2_END;
            ok(!stub, "UiaNodeFromPoint is a stub.\n");
            if (stub)
                break;

            ok(point_callbacks == 1, "Native point case %u mode %u called the provider %ld times.\n",
                    i, mode, point_callbacks);
            ok(hr == cases[i].result && !!data == !!cases[i].name && !!tree == !!cases[i].name,
                    "Native point case %u mode %u returned %#lx, %p, %p.\n", i, mode, hr, data, tree);
            if (data)
            {
                VariantInit(&value);
                index[1] = 0;
                hr = SafeArrayGetElement(data, index, &value);
                ok(hr == S_OK && V_VT(&value) == (mode ? handle_type : VT_EMPTY),
                        "Native point case %u mode %u returned handle type %u, status %#lx.\n",
                        i, mode, V_VT(&value), hr);
                if (V_VT(&value) == handle_type)
                {
                    node = NULL;
                    hr = UiaHUiaNodeFromVariant(&value, &node);
                    ok(hr == S_OK && node, "Getting the hit node returned %#lx, %p.\n", hr, node);
                    if (node)
                        UiaNodeRelease(node);
                }
                VariantClear(&value);
                index[1] = 1;
                hr = SafeArrayGetElement(data, index, &value);
                ok(hr == S_OK && V_VT(&value) == VT_BSTR && V_BSTR(&value) && cases[i].name &&
                        !wcscmp(V_BSTR(&value), cases[i].name),
                        "Native point case %u mode %u returned name type %u, status %#lx.\n",
                        i, mode, V_VT(&value), hr);
                VariantClear(&value);
                SafeArrayDestroy(data);
            }
            if (tree)
                ok(!wcscmp(tree, L"P)"), "Native point case %u mode %u returned tree %ls.\n", i, mode, tree);
            SysFreeString(tree);
        }
    }
    InterlockedExchange(&point_mode, 0);
}

static void test_point_lookup(IUIAutomation *uia, HWND hwnd)
{
    static const POINT outside = {-100000, -100000};
    IUIAutomationCacheRequest *full;
    IUIAutomationElement *element, *desktop = NULL;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    if (!SetWindowPos(hwnd, HWND_TOPMOST, 120, 120, 200, 120, SWP_NOACTIVATE | SWP_SHOWWINDOW))
    {
        ok(0, "Could not show the point lookup provider\n");
        return;
    }
    ok(WindowFromPoint(provider_point) == hwnd, "The point is outside the provider window\n");

    test_point_fragment(uia);
    test_native_point_lookup();

    element = NULL;
    hr = IUIAutomation_ElementFromPoint(uia, outside, &element);
    ok(hr == S_OK && element, "Outside point returned %#lx, %p\n", hr, element);
    hr = IUIAutomation_GetRootElement(uia, &desktop);
    ok(hr == S_OK && desktop, "GetRootElement returned %#lx, %p\n", hr, desktop);
    if (element && desktop)
        check_point_matches(uia, desktop, element);
    if (desktop)
        IUIAutomationElement_Release(desktop);
    if (element)
        IUIAutomationElement_Release(element);

    element = &point_sentinel;
    hr = IUIAutomation_ElementFromPointBuildCache(uia, provider_point, NULL, &element);
    ok(hr == E_POINTER, "Null cache request returned %#lx\n", hr);
    ok(!element, "Null cache request returned %p\n", element);
    if (element && element != &point_sentinel)
        IUIAutomationElement_Release(element);
    hr = IUIAutomation_ElementFromPoint(uia, provider_point, NULL);
    ok(hr == E_POINTER, "Null element output returned %#lx\n", hr);
    full = create_cache_request(uia, TreeScope_Element, AutomationElementMode_Full);
    if (full)
    {
        hr = IUIAutomation_ElementFromPointBuildCache(uia, provider_point, full, NULL);
        ok(hr == E_POINTER, "Null cached element output returned %#lx\n", hr);
        IUIAutomationCacheRequest_Release(full);
    }

    ShowWindow(hwnd, SW_HIDE);
}


struct point_thread
{
    HANDLE ready, stop;
    HWND hwnd;
    void (*configure)(void);
};

static DWORD WINAPI point_window_thread(void *arg)
{
    struct point_thread *thread = arg;
    MSG msg;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(hr))
    {
        SetEvent(thread->ready);
        return 1;
    }

    thread->hwnd = CreateWindowW(L"CacheRequestTest", L"Root", WS_POPUP, 120, 120, 200, 120, NULL, NULL,
            GetModuleHandleW(NULL), NULL);
    if (thread->hwnd)
    {
        set_tree(thread->hwnd, TRUE);
        if (thread->configure)
            thread->configure();
        SetWindowPos(thread->hwnd, HWND_TOPMOST, 120, 120, 200, 120, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    SetEvent(thread->ready);
    while (MsgWaitForMultipleObjects(1, &thread->stop, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
    }

    if (thread->hwnd)
        DestroyWindow(thread->hwnd);
    CoUninitialize();
    return 0;
}

static void test_point_lookup_other_thread(IUIAutomation *uia)
{
    struct point_thread data = {0};
    HANDLE thread = NULL;
    DWORD wait;

    data.ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    data.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(data.ready && data.stop, "Could not create point lookup events\n");
    if (!data.ready || !data.stop)
        goto done;

    thread = CreateThread(NULL, 0, point_window_thread, &data, 0, NULL);
    ok(thread != NULL, "Could not create the provider thread\n");
    if (!thread)
        goto done;

    wait = WaitForSingleObject(data.ready, 5000);
    ok(wait == WAIT_OBJECT_0, "Waiting for the provider returned %#lx\n", wait);
    if (wait == WAIT_OBJECT_0)
    {
        ok(data.hwnd && WindowFromPoint(provider_point) == data.hwnd, "The provider window did not cover the point\n");
        if (data.hwnd)
        {
            winetest_push_context("provider on another thread");
            test_point_fragment(uia);
            winetest_pop_context();
        }
    }
    SetEvent(data.stop);
    WaitForSingleObject(thread, INFINITE);

done:
    if (thread)
        CloseHandle(thread);
    if (data.stop)
        CloseHandle(data.stop);
    if (data.ready)
        CloseHandle(data.ready);
}

static void test_point_standard_hwnd(IUIAutomation *uia)
{
    static const enum AutomationElementMode modes[] = {AutomationElementMode_Full, AutomationElementMode_None};
    IUIAutomationElement *element, *from_handle = NULL;
    IUIAutomationCacheRequest *request;
    HWND parent, button;
    HRESULT hr;
    POINT point = {165, 155};
    unsigned int i;
    BOOL positioned, same;

    parent = CreateWindowW(L"Static", L"Point Parent", WS_POPUP, 120, 120, 240, 120, NULL, NULL,
            GetModuleHandleW(NULL), NULL);
    ok(parent != NULL, "Could not create the point lookup parent\n");
    if (!parent)
        return;
    button = CreateWindowW(L"Button", L"Point Button", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 20, 20, 120, 45,
            parent, NULL, GetModuleHandleW(NULL), NULL);
    ok(button != NULL, "Could not create the point lookup button\n");
    if (!button)
        goto done;
    positioned = SetWindowPos(parent, HWND_TOPMOST, 120, 120, 240, 120, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    ok(positioned && WindowFromPoint(point) == button, "The point is outside the button\n");
    if (!positioned)
        goto done;

    hr = IUIAutomation_ElementFromHandle(uia, (UIA_HWND)button, &from_handle);
    ok(hr == S_OK && from_handle, "Getting the target by HWND returned %#lx, %p\n", hr, from_handle);
    element = NULL;
    hr = IUIAutomation_ElementFromPoint(uia, point, &element);
    if (from_handle && element)
        check_point_matches(uia, from_handle, element);
    check_point_element(hr, element, L"Point Button", S_OK, E_INVALIDARG);

    for (i = 0; i < ARRAY_SIZE(modes); i++)
    {
        request = create_cache_request(uia, TreeScope_Element, modes[i]);
        if (request)
        {
            element = NULL;
            hr = IUIAutomation_ElementFromPointBuildCache(uia, point, request, &element);
            check_point_element(hr, element, L"Point Button", i ? E_FAIL : S_OK, S_OK);
            IUIAutomationCacheRequest_Release(request);
        }
    }
    EnableWindow(button, FALSE);
    element = NULL;
    hr = IUIAutomation_ElementFromPoint(uia, point, &element);
    if (from_handle && element)
        check_point_matches(uia, from_handle, element);
    check_point_element(hr, element, L"Point Button", S_OK, E_INVALIDARG);

    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (request)
    {
        element = NULL;
        hr = IUIAutomation_ElementFromPointBuildCache(uia, point, request, &element);
        check_point_element(hr, element, L"Point Button", E_FAIL, S_OK);
        IUIAutomationCacheRequest_Release(request);
    }

    ShowWindow(button, SW_HIDE);
    element = NULL;
    hr = IUIAutomation_ElementFromPoint(uia, point, &element);
    ok(hr == S_OK && element, "Lookup after hiding the button returned %#lx, %p\n", hr, element);
    if (element)
    {
        if (from_handle)
        {
            same = TRUE;
            hr = IUIAutomation_CompareElements(uia, from_handle, element, &same);
            ok(hr == S_OK && !same, "Comparing the hidden button returned %#lx, %d\n", hr, same);
        }
        IUIAutomationElement_Release(element);
    }
    if (from_handle)
        IUIAutomationElement_Release(from_handle);

done:
    DestroyWindow(parent);
}

static POINT check_clickable_point(IUIAutomationElement *element, HRESULT expected_hr, BOOL expected_found)
{
    POINT point = {987, 654};
    BOOL found = 42;
    HRESULT hr;

    hr = IUIAutomationElement_GetClickablePoint(element, &point, &found);
    ok(hr == expected_hr && found == expected_found,
            "GetClickablePoint returned %#lx, %d, (%ld, %ld)\n", hr, found, point.x, point.y);
    if (!expected_found)
        ok(!point.x && !point.y, "Expected an empty point, got (%ld, %ld)\n", point.x, point.y);
    return point;
}

static void check_clickable_coordinates(POINT point, LONG x, LONG y)
{
    ok(point.x == x && point.y == y, "Got (%ld, %ld), expected (%ld, %ld)\n", point.x, point.y, x, y);
}

static void check_clickable_property(HUIANODE node, BOOL present, double x, double y)
{
    VARIANT value;
    double coordinates[2];
    LONG lower, upper, second;
    HRESULT hr;

    VariantInit(&value);
    hr = UiaGetPropertyValue(node, UIA_ClickablePointPropertyId, &value);
    ok(hr == S_OK, "Getting the native clickable point property returned %#lx\n", hr);
    if (present)
    {
        ok(V_VT(&value) == (VT_ARRAY | VT_R8), "Got clickable property type %u\n", V_VT(&value));
        if (V_VT(&value) == (VT_ARRAY | VT_R8))
        {
            hr = SafeArrayGetLBound(V_ARRAY(&value), 1, &lower);
            ok(hr == S_OK, "Getting the first point coordinate index returned %#lx\n", hr);
            hr = SafeArrayGetUBound(V_ARRAY(&value), 1, &upper);
            ok(hr == S_OK && upper == lower + 1, "Getting the second coordinate index returned %#lx, %ld\n", hr, upper);
            second = lower + 1;
            if (SUCCEEDED(SafeArrayGetElement(V_ARRAY(&value), &lower, &coordinates[0])) &&
                SUCCEEDED(SafeArrayGetElement(V_ARRAY(&value), &second, &coordinates[1])))
                ok(coordinates[0] == x && coordinates[1] == y, "Got (%g, %g), expected (%g, %g)\n",
                        coordinates[0], coordinates[1], x, y);
        }
    }
    else
        ok(V_VT(&value) == VT_UNKNOWN, "Missing clickable point property used type %u\n", V_VT(&value));
    VariantClear(&value);
}

static void test_fragment_clickable_point(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *element = NULL, *child = NULL, *snapshot = NULL;
    IUIAutomationCacheRequest *request;
    IUIAutomationTreeWalker *walker = NULL;
    HUIANODE node = NULL;
    BOOL found;
    POINT point;
    HRESULT hr;
    unsigned int i;
    static const struct
    {
        LONG x, y;
        double property_x, property_y;
    }
    positions[] =
    {
        {220, 180, 0, 0},
        {160, 158, 160, 158},
        {220, 180, -90, -33},
        {220, 180, 160, 0},
    };

    set_tree(hwnd, TRUE);
    clickable_fixture = TRUE;
    SetWindowPos(hwnd, HWND_TOPMOST, 120, 120, 200, 120, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    hr = IUIAutomation_ElementFromHandle(uia, (UIA_HWND)hwnd, &element);
    ok(hr == S_OK && element, "Getting the clickable provider returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;
    hr = UiaNodeFromHandle(hwnd, &node);
    ok(hr == S_OK && node, "Getting the clickable provider node returned %#lx, %p\n", hr, node);

    for (i = 0; i < ARRAY_SIZE(positions); i++)
    {
        winetest_push_context("clickable point provider mode %u", i);
        clickable_mode = i;
        point = check_clickable_point(element, S_OK, TRUE);
        check_clickable_coordinates(point, positions[i].x, positions[i].y);
        if (node)
            check_clickable_property(node, i != 0, positions[i].property_x, positions[i].property_y);
        winetest_pop_context();
    }
    clickable_mode = 0;

    InterlockedExchange(&point_mode, 1);
    check_clickable_point(element, S_OK, FALSE);
    hr = IUIAutomation_get_RawViewWalker(uia, &walker);
    ok(hr == S_OK && walker, "Getting the raw view walker returned %#lx, %p\n", hr, walker);
    if (walker)
    {
        hr = IUIAutomationTreeWalker_GetFirstChildElement(walker, element, &child);
        ok(hr == S_OK && child, "Getting the clickable child returned %#lx, %p\n", hr, child);
        if (child)
        {
            point = check_clickable_point(child, S_OK, TRUE);
            check_clickable_coordinates(point, 180, 165);
            IUIAutomationElement_Release(child);
        }
        IUIAutomationTreeWalker_Release(walker);
    }
    InterlockedExchange(&point_mode, 3);
    check_clickable_point(element, E_FAIL, FALSE);
    InterlockedExchange(&point_mode, 0);

    found = 42;
    hr = IUIAutomationElement_GetClickablePoint(element, NULL, &found);
    ok(hr == E_POINTER && !found, "Null point returned %#lx, %d\n", hr, found);
    point.x = 987;
    point.y = 654;
    hr = IUIAutomationElement_GetClickablePoint(element, &point, NULL);
    ok(hr == E_POINTER, "Null found flag returned %#lx\n", hr);
    check_clickable_coordinates(point, 987, 654);

    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (request)
    {
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &snapshot);
        ok(hr == S_OK && snapshot, "Building the cache-only element returned %#lx, %p\n", hr, snapshot);
        if (snapshot)
        {
            check_clickable_point(snapshot, E_FAIL, FALSE);
            IUIAutomationElement_Release(snapshot);
        }
        IUIAutomationCacheRequest_Release(request);
    }
    if (node)
        UiaNodeRelease(node);
    IUIAutomationElement_Release(element);

done:
    ShowWindow(hwnd, SW_HIDE);
    clickable_fixture = FALSE;
}

static void test_hwnd_clickable_point(IUIAutomation *uia)
{
    IUIAutomationElement *element = NULL;
    HWND button, blocker;
    HRESULT hr;
    POINT point;

    button = CreateWindowExW(WS_EX_TOPMOST, L"Button", L"Clickable Button", WS_POPUP | WS_VISIBLE,
            120, 120, 160, 80, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(button != NULL, "Creating the clickable button failed\n");
    if (!button)
        return;
    hr = IUIAutomation_ElementFromHandle(uia, (UIA_HWND)button, &element);
    ok(hr == S_OK && element, "Getting the clickable button returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    point = check_clickable_point(element, S_OK, TRUE);
    check_clickable_coordinates(point, 200, 160);
    EnableWindow(button, FALSE);
    point = check_clickable_point(element, S_OK, TRUE);
    check_clickable_coordinates(point, 200, 160);
    EnableWindow(button, TRUE);

    blocker = CreateWindowExW(WS_EX_TOPMOST, L"Button", L"Blocking Window", WS_POPUP | WS_VISIBLE,
            120, 120, 160, 80, NULL, NULL, GetModuleHandleW(NULL), NULL);
    ok(blocker != NULL, "Creating the blocking window failed\n");
    if (blocker)
    {
        SetWindowPos(blocker, HWND_TOPMOST, 120, 120, 160, 80, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        check_clickable_point(element, S_OK, FALSE);
        SetWindowPos(blocker, HWND_TOPMOST, 120, 120, 120, 80, SWP_NOACTIVATE);
        point = check_clickable_point(element, S_OK, TRUE);
        ok(point.x >= 240 && point.x < 280 && point.y >= 120 && point.y < 200,
                "The alternate point (%ld, %ld) is outside the visible portion\n", point.x, point.y);
        SetWindowPos(blocker, HWND_TOPMOST, 120, 120, 157, 80, SWP_NOACTIVATE);
        point = check_clickable_point(element, S_OK, TRUE);
        ok(point.x >= 277 && point.x < 280 && point.y >= 120 && point.y < 200,
                "The point (%ld, %ld) is outside the narrow visible portion\n", point.x, point.y);
        DestroyWindow(blocker);
    }

    ShowWindow(button, SW_HIDE);
    check_clickable_point(element, S_OK, FALSE);
    IUIAutomationElement_Release(element);

done:
    DestroyWindow(button);
}

static IUIAutomationCondition condition_sentinel;

static void check_compound_condition(IUIAutomationCondition *condition, IUIAutomationCondition **children,
        int count, BOOL is_or, IUIAutomationElement *root)
{
    IUIAutomationOrCondition *or_condition = NULL;
    IUIAutomationAndCondition *and_condition = NULL;
    IUIAutomationCondition **native = NULL;
    IUIAutomationElementArray *matches = NULL;
    SAFEARRAY *array = NULL;
    HRESULT hr, count_hr, native_hr, array_hr;
    int reported_count = -1, native_count = -1, length = -1, expected_length;
    LONG lower = -1, upper = -2, i;
    VARTYPE type = VT_EMPTY;

    hr = IUIAutomationCondition_QueryInterface(condition, &IID_IUIAutomationAndCondition, (void **)&and_condition);
    ok(hr == (is_or ? E_NOINTERFACE : S_OK) && !!and_condition == !is_or,
            "Querying AND returned %#lx, %p\n", hr, and_condition);
    hr = IUIAutomationCondition_QueryInterface(condition, &IID_IUIAutomationOrCondition, (void **)&or_condition);
    ok(hr == (is_or ? S_OK : E_NOINTERFACE) && !!or_condition == is_or,
            "Querying OR returned %#lx, %p\n", hr, or_condition);
    if (and_condition)
    {
        count_hr = IUIAutomationAndCondition_get_ChildCount(and_condition, &reported_count);
        native_hr = IUIAutomationAndCondition_GetChildrenAsNativeArray(and_condition, &native, &native_count);
        array_hr = IUIAutomationAndCondition_GetChildren(and_condition, &array);
        IUIAutomationAndCondition_Release(and_condition);
    }
    else if (or_condition)
    {
        count_hr = IUIAutomationOrCondition_get_ChildCount(or_condition, &reported_count);
        native_hr = IUIAutomationOrCondition_GetChildrenAsNativeArray(or_condition, &native, &native_count);
        array_hr = IUIAutomationOrCondition_GetChildren(or_condition, &array);
    }
    if (or_condition)
        IUIAutomationOrCondition_Release(or_condition);
    if (!and_condition && !or_condition)
        return;

    ok(count_hr == S_OK && reported_count == count, "Getting child count returned %#lx, %d\n",
            count_hr, reported_count);
    ok(native_hr == S_OK && native_count == count && (native || !count),
            "Getting native children returned %#lx, %d, %p\n", native_hr, native_count, native);
    if (native)
    {
        for (i = 0; i < native_count; i++)
        {
            ok(i < count && native[i] == children[i], "Wrong child %ld: %p\n", i, native[i]);
            if (native[i])
                IUIAutomationCondition_Release(native[i]);
        }
        CoTaskMemFree(native);
    }
    ok(array_hr == S_OK && array, "Getting child SAFEARRAY returned %#lx, %p\n", array_hr, array);
    if (array)
    {
        ok(SafeArrayGetDim(array) == 1, "Wrong number of dimensions\n");
        hr = SafeArrayGetVartype(array, &type);
        ok(hr == S_OK && type == VT_UNKNOWN, "Getting child array type returned %#lx, %u\n", hr, type);
        hr = SafeArrayGetLBound(array, 1, &lower);
        ok(hr == S_OK && lower == 0, "Getting the lower bound returned %#lx, %ld\n", hr, lower);
        hr = SafeArrayGetUBound(array, 1, &upper);
        ok(hr == S_OK && upper == count - 1, "Getting the upper bound returned %#lx, %ld\n", hr, upper);
        for (i = 0; i < count && type == VT_UNKNOWN; i++)
        {
            IUnknown *child = NULL;

            hr = SafeArrayGetElement(array, &i, &child);
            ok(hr == S_OK && child == (IUnknown *)children[i], "Getting child %ld returned %#lx, %p\n", i, hr, child);
            if (child)
                IUnknown_Release(child);
        }
        SafeArrayDestroy(array);
    }

    expected_length = (is_or ? count != 0 : count < 2) ? 2 : 0;
    hr = IUIAutomationElement_FindAll(root, TreeScope_Children, condition, &matches);
    ok(hr == S_OK && matches, "Applying compound condition returned %#lx, %p\n", hr, matches);
    if (matches)
    {
        hr = IUIAutomationElementArray_get_Length(matches, &length);
        ok(hr == S_OK && length == expected_length, "Getting the match count returned %#lx, %d\n", hr, length);
        IUIAutomationElementArray_Release(matches);
    }
}

static void check_compound_error(HRESULT hr, IUIAutomationCondition *condition, HRESULT expected)
{
    ok(hr == expected && !condition, "Creating bad condition returned %#lx, %p, expected %#lx\n",
            hr, condition, expected);
    if (condition && condition != &condition_sentinel)
        IUIAutomationCondition_Release(condition);
}

static void test_compound_conditions(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationCondition *children[2] = {NULL}, *condition;
    IUIAutomationElement *root = NULL;
    SAFEARRAY *array;
    HRESULT hr;
    LONG index;
    int count, mode;

    set_tree(hwnd, TRUE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting compound condition root returned %#lx, %p\n", hr, root);
    if (!root)
        return;
    hr = IUIAutomation_CreateTrueCondition(uia, &children[0]);
    ok(hr == S_OK && children[0], "Creating true condition returned %#lx, %p\n", hr, children[0]);
    hr = IUIAutomation_CreateFalseCondition(uia, &children[1]);
    ok(hr == S_OK && children[1], "Creating false condition returned %#lx, %p\n", hr, children[1]);
    if (!children[0] || !children[1])
        goto done;

    for (mode = 0; mode < 2; mode++)
    {
        HRESULT (WINAPI *create_pair)(IUIAutomation *, IUIAutomationCondition *, IUIAutomationCondition *,
                IUIAutomationCondition **);
        HRESULT (WINAPI *create_array)(IUIAutomation *, SAFEARRAY *, IUIAutomationCondition **);
        HRESULT (WINAPI *create_native)(IUIAutomation *, IUIAutomationCondition **, int, IUIAutomationCondition **);

        create_pair = mode ? uia->lpVtbl->CreateOrCondition : uia->lpVtbl->CreateAndCondition;
        create_array = mode ? uia->lpVtbl->CreateOrConditionFromArray : uia->lpVtbl->CreateAndConditionFromArray;
        create_native = mode ? uia->lpVtbl->CreateOrConditionFromNativeArray : uia->lpVtbl->CreateAndConditionFromNativeArray;
        winetest_push_context("%s", mode ? "OR" : "AND");
        condition = NULL;
        hr = create_pair(uia, children[0], children[1], &condition);
        ok(hr == S_OK && condition, "Creating pair returned %#lx, %p\n", hr, condition);
        if (condition)
        {
            check_compound_condition(condition, children, 2, mode, root);
            IUIAutomationCondition_Release(condition);
        }

        for (count = 0; count <= 2; count++)
        {
            winetest_push_context("count %d", count);
            condition = NULL;
            hr = create_native(uia, children, count, &condition);
            ok(hr == S_OK && condition, "Creating from native array returned %#lx, %p\n", hr, condition);
            if (condition)
            {
                check_compound_condition(condition, children, count, mode, root);
                IUIAutomationCondition_Release(condition);
            }

            array = SafeArrayCreateVector(VT_UNKNOWN, 4, count);
            ok(array != NULL, "Cannot allocate input array\n");
            if (array)
            {
                for (index = 0; index < count; index++)
                {
                    LONG entry = index + 4;

                    hr = SafeArrayPutElement(array, &entry, children[index]);
                    ok(hr == S_OK, "Setting condition %ld returned %#lx\n", index, hr);
                }
                condition = NULL;
                hr = create_array(uia, array, &condition);
                ok(hr == S_OK && condition, "Creating from SAFEARRAY returned %#lx, %p\n", hr, condition);
                SafeArrayDestroy(array);
                if (condition)
                {
                    check_compound_condition(condition, children, count, mode, root);
                    IUIAutomationCondition_Release(condition);
                }
            }
            winetest_pop_context();
        }

        winetest_push_context("invalid arguments");
        condition = &condition_sentinel;
        hr = create_pair(uia, children[0], NULL, &condition);
        check_compound_error(hr, condition, E_POINTER);
        condition = &condition_sentinel;
        hr = create_native(uia, NULL, 0, &condition);
        check_compound_error(hr, condition, E_POINTER);
        condition = &condition_sentinel;
        hr = create_native(uia, NULL, 1, &condition);
        check_compound_error(hr, condition, E_POINTER);
        condition = &condition_sentinel;
        hr = create_native(uia, children, -1, &condition);
        check_compound_error(hr, condition, E_INVALIDARG);
        condition = &condition_sentinel;
        hr = create_array(uia, NULL, &condition);
        check_compound_error(hr, condition, E_POINTER);

        array = SafeArrayCreateVector(VT_UNKNOWN, -1, 2);
        ok(array != NULL, "Cannot allocate input array\n");
        if (array)
        {
            index = -1;
            hr = SafeArrayPutElement(array, &index, children[0]);
            ok(hr == S_OK, "Setting the first condition returned %#lx\n", hr);
            condition = &condition_sentinel;
            hr = create_array(uia, array, &condition);
            check_compound_error(hr, condition, E_INVALIDARG);
            index = 0;
            hr = SafeArrayPutElement(array, &index, uia);
            ok(hr == S_OK, "Setting the invalid condition returned %#lx\n", hr);
            condition = &condition_sentinel;
            hr = create_array(uia, array, &condition);
            check_compound_error(hr, condition, E_INVALIDARG);
            SafeArrayDestroy(array);
        }

        array = SafeArrayCreateVector(VT_VARIANT, 0, 2);
        ok(array != NULL, "Cannot allocate variant array\n");
        if (array)
        {
            condition = &condition_sentinel;
            hr = create_array(uia, array, &condition);
            check_compound_error(hr, condition, E_INVALIDARG);
            SafeArrayDestroy(array);
        }
        winetest_pop_context();
        winetest_pop_context();
    }

done:
    if (children[1])
        IUIAutomationCondition_Release(children[1]);
    if (children[0])
        IUIAutomationCondition_Release(children[0]);
    IUIAutomationElement_Release(root);
}

enum search_fixture_node
{
    SEARCH_ROOT, SEARCH_CHILD1, SEARCH_GRANDCHILD, SEARCH_CHILD2, SEARCH_UNBOUNDED
};

static const WCHAR *const search_fixture_names[] =
{
    L"TraversalFixture Root", L"TraversalFixture Child1", L"TraversalFixture Grandchild",
    L"TraversalFixture Child2",
};

static void check_search_name(IUIAutomationElement *element, enum search_fixture_node expected, BOOL cached)
{
    BSTR name = NULL;
    HRESULT hr;

    if (cached)
        hr = IUIAutomationElement_get_CachedName(element, &name);
    else
        hr = IUIAutomationElement_get_CurrentName(element, &name);
    ok(hr == S_OK && name && !lstrcmpW(name, search_fixture_names[expected]),
            "Reading the %s name returned %#lx, %s, expected %s\n",
            cached ? "cached" : "current", hr, wine_dbgstr_w(name), wine_dbgstr_w(search_fixture_names[expected]));
    SysFreeString(name);
}

static void check_search_options(IUIAutomationElement7 *start, enum TreeScope scope, enum TreeTraversalOptions order,
        IUIAutomationCondition *condition, IUIAutomationElement *boundary, IUIAutomationCacheRequest *request,
        BOOL cache_only, const enum search_fixture_node *expected, int expected_count)
{
    IUIAutomationElementArray *matches = NULL;
    IUIAutomationElement *element = NULL;
    int count = -1, i;
    HRESULT hr;

    if (request)
        hr = IUIAutomationElement7_FindFirstWithOptionsBuildCache(start, scope, condition, request, order, boundary,
                &element);
    else
        hr = IUIAutomationElement7_FindFirstWithOptions(start, scope, condition, order, boundary, &element);
    ok(hr == S_OK && !!element == !!expected_count, "FindFirst returned %#lx, %p for %d matches\n",
            hr, element, expected_count);
    if (element)
    {
        if (expected_count)
        {
            if (request)
                check_search_name(element, expected[0], TRUE);
            if (!cache_only)
                check_search_name(element, expected[0], FALSE);
        }
        IUIAutomationElement_Release(element);
    }

    if (request)
        hr = IUIAutomationElement7_FindAllWithOptionsBuildCache(start, scope, condition, request, order, boundary,
                &matches);
    else
        hr = IUIAutomationElement7_FindAllWithOptions(start, scope, condition, order, boundary, &matches);
    ok(hr == S_OK && matches, "FindAll returned %#lx, %p\n", hr, matches);
    if (!matches)
        return;
    hr = IUIAutomationElementArray_get_Length(matches, &count);
    ok(hr == S_OK && count == expected_count, "Getting the match count returned %#lx, %d, expected %d\n",
            hr, count, expected_count);
    for (i = 0; i < count && i < expected_count; i++)
    {
        element = NULL;
        hr = IUIAutomationElementArray_GetElement(matches, i, &element);
        ok(hr == S_OK && element, "Getting match %d returned %#lx, %p\n", i, hr, element);
        if (element)
        {
            if (request)
                check_search_name(element, expected[i], TRUE);
            if (!cache_only)
                check_search_name(element, expected[i], FALSE);
            IUIAutomationElement_Release(element);
        }
    }
    IUIAutomationElementArray_Release(matches);
}

static void check_search_options_error(IUIAutomationElement7 *start, IUIAutomationCondition *condition,
        IUIAutomationElement *boundary, IUIAutomationCacheRequest *request, HRESULT expected)
{
    static IUIAutomationElement element_sentinel;
    static IUIAutomationElementArray array_sentinel;
    IUIAutomationElement *first = &element_sentinel;
    IUIAutomationElementArray *all = &array_sentinel;
    HRESULT hr;

    hr = IUIAutomationElement7_FindFirstWithOptionsBuildCache(start, TreeScope_Subtree, condition, request,
            TreeTraversalOptions_Default, boundary, &first);
    ok(hr == expected && !first, "FindFirstWithOptionsBuildCache returned %#lx, %p, expected %#lx\n",
            hr, first, expected);
    if (first && first != &element_sentinel)
        IUIAutomationElement_Release(first);

    hr = IUIAutomationElement7_FindAllWithOptionsBuildCache(start, TreeScope_Subtree, condition, request,
            TreeTraversalOptions_Default, boundary, &all);
    ok(hr == expected && !all, "FindAllWithOptionsBuildCache returned %#lx, %p, expected %#lx\n",
            hr, all, expected);
    if (all && all != &array_sentinel)
        IUIAutomationElementArray_Release(all);
}

static void test_search_options(HWND hwnd, REFCLSID automation_class)
{
    static const struct
    {
        enum TreeScope scope;
        enum TreeTraversalOptions order;
        enum search_fixture_node start, boundary;
        int count;
        enum search_fixture_node matches[4];
    } cases[] =
    {
        {TreeScope_Subtree, TreeTraversalOptions_Default, SEARCH_ROOT, SEARCH_ROOT, 4,
            {SEARCH_ROOT, SEARCH_CHILD1, SEARCH_GRANDCHILD, SEARCH_CHILD2}},
        {TreeScope_Subtree, TreeTraversalOptions_PostOrder, SEARCH_ROOT, SEARCH_ROOT, 4,
            {SEARCH_GRANDCHILD, SEARCH_CHILD1, SEARCH_CHILD2, SEARCH_ROOT}},
        {TreeScope_Subtree, TreeTraversalOptions_LastToFirstOrder, SEARCH_ROOT, SEARCH_ROOT, 4,
            {SEARCH_ROOT, SEARCH_CHILD2, SEARCH_CHILD1, SEARCH_GRANDCHILD}},
        {TreeScope_Subtree, TreeTraversalOptions_PostOrder | TreeTraversalOptions_LastToFirstOrder,
            SEARCH_ROOT, SEARCH_ROOT, 4, {SEARCH_CHILD2, SEARCH_GRANDCHILD, SEARCH_CHILD1, SEARCH_ROOT}},
        {TreeScope_Subtree, TreeTraversalOptions_Default, SEARCH_ROOT, SEARCH_CHILD1, 3,
            {SEARCH_ROOT, SEARCH_CHILD1, SEARCH_GRANDCHILD}},
        {TreeScope_Subtree, TreeTraversalOptions_PostOrder, SEARCH_ROOT, SEARCH_CHILD1, 2,
            {SEARCH_GRANDCHILD, SEARCH_CHILD1}},
        {TreeScope_Subtree, TreeTraversalOptions_LastToFirstOrder, SEARCH_ROOT, SEARCH_CHILD2, 2,
            {SEARCH_ROOT, SEARCH_CHILD2}},
        {TreeScope_Children, TreeTraversalOptions_LastToFirstOrder, SEARCH_ROOT, SEARCH_ROOT, 2,
            {SEARCH_CHILD2, SEARCH_CHILD1}},
        {TreeScope_Descendants, TreeTraversalOptions_PostOrder, SEARCH_ROOT, SEARCH_ROOT, 3,
            {SEARCH_GRANDCHILD, SEARCH_CHILD1, SEARCH_CHILD2}},
        {TreeScope_Element, TreeTraversalOptions_Default, SEARCH_CHILD1, SEARCH_ROOT, 2,
            {SEARCH_CHILD1, SEARCH_CHILD2}},
        {TreeScope_Children, TreeTraversalOptions_PostOrder, SEARCH_CHILD1, SEARCH_ROOT, 3,
            {SEARCH_GRANDCHILD, SEARCH_CHILD2, SEARCH_ROOT}},
        {TreeScope_Subtree, TreeTraversalOptions_PostOrder, SEARCH_CHILD1, SEARCH_CHILD2, 3,
            {SEARCH_GRANDCHILD, SEARCH_CHILD1, SEARCH_CHILD2}},
        {TreeScope_Subtree, TreeTraversalOptions_Default, SEARCH_ROOT, SEARCH_UNBOUNDED, 4,
            {SEARCH_ROOT, SEARCH_CHILD1, SEARCH_GRANDCHILD, SEARCH_CHILD2}},
        {TreeScope_Subtree, (enum TreeTraversalOptions)0x40, SEARCH_ROOT, SEARCH_ROOT, 4,
            {SEARCH_ROOT, SEARCH_CHILD1, SEARCH_GRANDCHILD, SEARCH_CHILD2}},
        {TreeScope_None, TreeTraversalOptions_Default, SEARCH_ROOT, SEARCH_ROOT, 0},
        {TreeScope_Parent, TreeTraversalOptions_Default, SEARCH_ROOT, SEARCH_ROOT, 0},
        {(enum TreeScope)0x40, TreeTraversalOptions_Default, SEARCH_ROOT, SEARCH_ROOT, 0},
    };
    static const enum search_fixture_node control_children[] = {SEARCH_GRANDCHILD, SEARCH_CHILD2};
    static const enum search_fixture_node raw_children[] = {SEARCH_CHILD1, SEARCH_CHILD2};
    static struct TestProvider grandchild_provider;
    IUIAutomationElement *elements[SEARCH_UNBOUNDED + 1] = {NULL}, *cached = NULL;
    IUIAutomationElement7 *root = NULL, *child = NULL, *cached_start = NULL;
    IUIAutomationCondition *condition = NULL, *no_match = NULL, *control = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationElementArray *children = NULL;
    IUIAutomation *uia = NULL;
    VARIANT name;
    HRESULT hr;
    unsigned int i;

    hr = CoCreateInstance(automation_class, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating the automation object returned %#lx, %p\n", hr, uia);
    if (!uia)
        return;

    set_tree(hwnd, TRUE);
    Root.name = search_fixture_names[SEARCH_ROOT];
    Child1.name = search_fixture_names[SEARCH_CHILD1];
    Child2.name = search_fixture_names[SEARCH_CHILD2];
    init_provider(&grandchild_provider, search_fixture_names[SEARCH_GRANDCHILD], 3);
    Child1.first_child = Child1.last_child = &grandchild_provider;
    grandchild_provider.parent = &Child1;

    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &elements[SEARCH_ROOT]);
    ok(hr == S_OK && elements[SEARCH_ROOT], "Getting the fixture root returned %#lx, %p\n", hr, elements[SEARCH_ROOT]);
    if (!elements[SEARCH_ROOT])
        goto done;
    hr = IUIAutomationElement_QueryInterface(elements[SEARCH_ROOT], &IID_IUIAutomationElement7, (void **)&root);
    ok(hr == S_OK && root, "Getting the Element7 root returned %#lx, %p\n", hr, root);
    if (!root)
        goto done;

    V_VT(&name) = VT_BSTR;
    V_BSTR(&name) = SysAllocString(L"TraversalFixture");
    hr = IUIAutomation_CreatePropertyConditionEx(uia, UIA_NamePropertyId, name,
            (enum PropertyConditionFlags)0x02, &condition);
    VariantClear(&name);
    ok(hr == S_OK && condition, "Creating fixture search condition returned %#lx, %p\n", hr, condition);
    if (!condition)
        goto done;
    hr = IUIAutomationElement_FindAll(elements[SEARCH_ROOT], TreeScope_Children, condition, &children);
    ok(hr == S_OK && children, "Getting fixture children returned %#lx, %p\n", hr, children);
    if (!children)
        goto done;
    hr = IUIAutomationElementArray_GetElement(children, 0, &elements[SEARCH_CHILD1]);
    ok(hr == S_OK && elements[SEARCH_CHILD1], "Getting the first child returned %#lx\n", hr);
    hr = IUIAutomationElementArray_GetElement(children, 1, &elements[SEARCH_CHILD2]);
    ok(hr == S_OK && elements[SEARCH_CHILD2], "Getting the second child returned %#lx\n", hr);
    if (!elements[SEARCH_CHILD1] || !elements[SEARCH_CHILD2])
        goto done;
    hr = IUIAutomationElement_QueryInterface(elements[SEARCH_CHILD1], &IID_IUIAutomationElement7, (void **)&child);
    ok(hr == S_OK && child, "Getting the Element7 child returned %#lx, %p\n", hr, child);
    if (!child)
        goto done;

    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;
    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        IUIAutomationElement7 *start = cases[i].start == SEARCH_ROOT ? root : child;
        IUIAutomationElement *boundary = elements[cases[i].boundary];

        winetest_push_context("search options %u", i);
        check_search_options(start, cases[i].scope, cases[i].order, condition, boundary, NULL, FALSE,
                cases[i].matches, cases[i].count);
        check_search_options(start, cases[i].scope, cases[i].order, condition, boundary, request, TRUE,
                cases[i].matches, cases[i].count);
        winetest_pop_context();
    }

    winetest_push_context("search arguments");
    hr = IUIAutomation_CreateFalseCondition(uia, &no_match);
    ok(hr == S_OK && no_match, "Creating a false condition returned %#lx, %p\n", hr, no_match);
    if (no_match)
        check_search_options(root, TreeScope_Subtree, TreeTraversalOptions_Default, no_match, elements[SEARCH_ROOT],
                request, TRUE, NULL, 0);
    check_search_options_error(root, NULL, elements[SEARCH_ROOT], request, E_POINTER);
    check_search_options_error(root, condition, elements[SEARCH_ROOT], NULL, E_POINTER);
    hr = IUIAutomationElement_BuildUpdatedCache(elements[SEARCH_CHILD1], request, &cached);
    ok(hr == S_OK && cached, "Getting a cache-only boundary returned %#lx, %p\n", hr, cached);
    if (cached)
    {
        check_search_options_error(root, condition, cached, request, E_POINTER);
        hr = IUIAutomationElement_QueryInterface(cached, &IID_IUIAutomationElement7, (void **)&cached_start);
        ok(hr == S_OK && cached_start, "Getting the cache-only Element7 returned %#lx, %p\n", hr, cached_start);
        if (cached_start)
            check_search_options_error(cached_start, condition, elements[SEARCH_ROOT], request, E_FAIL);
    }
    winetest_pop_context();

    winetest_push_context("search view");
    Child1.exclude_control = TRUE;
    check_search_options(root, TreeScope_Children, TreeTraversalOptions_Default, condition, elements[SEARCH_ROOT], NULL,
            FALSE, control_children, ARRAY_SIZE(control_children));
    check_search_options(root, TreeScope_Children, TreeTraversalOptions_Default, condition, elements[SEARCH_ROOT],
            request, TRUE, raw_children, ARRAY_SIZE(raw_children));

    hr = IUIAutomation_get_ControlViewCondition(uia, &control);
    ok(hr == S_OK && control, "Getting control view condition returned %#lx, %p\n", hr, control);
    if (control)
    {
        hr = IUIAutomationCacheRequest_put_TreeFilter(request, control);
        ok(hr == S_OK, "Setting control view filter returned %#lx\n", hr);
        hr = IUIAutomationCacheRequest_put_AutomationElementMode(request, AutomationElementMode_Full);
        ok(hr == S_OK, "Setting full cache mode returned %#lx\n", hr);
        check_search_options(root, TreeScope_Children, TreeTraversalOptions_Default, condition, elements[SEARCH_ROOT],
                request, FALSE, control_children, ARRAY_SIZE(control_children));
    }
    winetest_pop_context();

done:
    if (control)
        IUIAutomationCondition_Release(control);
    if (cached_start)
        IUIAutomationElement7_Release(cached_start);
    if (cached)
        IUIAutomationElement_Release(cached);
    if (no_match)
        IUIAutomationCondition_Release(no_match);
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (child)
        IUIAutomationElement7_Release(child);
    if (children)
        IUIAutomationElementArray_Release(children);
    if (root)
        IUIAutomationElement7_Release(root);
    for (i = 0; i < ARRAY_SIZE(elements); i++)
        if (elements[i])
            IUIAutomationElement_Release(elements[i]);
    IUIAutomation_Release(uia);
}

static void check_element_versions(IUIAutomationElement *element)
{
    static const IID *const versions[] =
    {
        &IID_IUIAutomationElement, &IID_IUIAutomationElement2, &IID_IUIAutomationElement3,
        &IID_IUIAutomationElement4, &IID_IUIAutomationElement5, &IID_IUIAutomationElement6,
        &IID_IUIAutomationElement7, &IID_IUIAutomationElement8, &IID_IUIAutomationElement9,
    };
    static IUnknown sentinel;
    IUnknown *identity = NULL, *out, *other;
    unsigned int i;
    HRESULT hr;

    hr = IUIAutomationElement_QueryInterface(element, &IID_IUnknown, (void **)&identity);
    ok(hr == S_OK && identity, "Getting the element identity returned %#lx, %p\n", hr, identity);
    if (!identity)
        return;
    for (i = 0; i < ARRAY_SIZE(versions); i++)
    {
        out = NULL;
        hr = IUIAutomationElement_QueryInterface(element, versions[i], (void **)&out);
        ok(hr == S_OK && out, "Getting Element%u returned %#lx, %p\n", i + 1, hr, out);
        if (out)
        {
            other = NULL;
            hr = IUnknown_QueryInterface(out, &IID_IUnknown, (void **)&other);
            ok(hr == S_OK && other == identity, "Element%u identity returned %#lx, %p, expected %p\n",
                    i + 1, hr, other, identity);
            if (other)
                IUnknown_Release(other);
            IUnknown_Release(out);
        }
    }
    out = &sentinel;
    hr = IUIAutomationElement_QueryInterface(element, &IID_IUIAutomation, (void **)&out);
    ok(hr == E_NOINTERFACE && !out, "Querying an unsupported interface returned %#lx, %p\n", hr, out);
    if (out && out != &sentinel)
        IUnknown_Release(out);
    IUnknown_Release(identity);
}

static void test_element_versions(HWND hwnd, REFCLSID automation_class)
{
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUIAutomationCacheRequest *cache;
    IUIAutomation *uia = NULL;
    HRESULT hr;

    hr = CoCreateInstance(automation_class, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating the automation object returned %#lx, %p\n", hr, uia);
    if (!uia)
        return;
    set_tree(hwnd, TRUE);

    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the element returned %#lx, %p\n", hr, element);
    if (element)
    {
        check_element_versions(element);
        cache = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
        if (cache)
        {
            hr = IUIAutomationElement_BuildUpdatedCache(element, cache, &cached);
            ok(hr == S_OK && cached, "Getting the cache-only element returned %#lx, %p\n", hr, cached);
            if (cached)
            {
                check_element_versions(cached);
                IUIAutomationElement_Release(cached);
            }
            IUIAutomationCacheRequest_Release(cache);
        }
        IUIAutomationElement_Release(element);
    }
    IUIAutomation_Release(uia);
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

static void check_metadata_value(IUIAutomationElement7 *element, int target, METADATAID metadata,
        HRESULT expected_hr, VARTYPE expected_type, BOOL callback, LONG expected_number,
        IUnknown *expected_object)
{
    VARIANT value;
    HRESULT hr;

    V_VT(&value) = VT_I4;
    V_I4(&value) = 12345;
    InterlockedExchange(&metadata_calls, 0);
    InterlockedExchange(&metadata_target, -1);
    InterlockedExchange(&metadata_id, -1);
    hr = IUIAutomationElement7_GetCurrentMetadataValue(element, target, metadata, &value);
    ok(hr == expected_hr && V_VT(&value) == expected_type,
            "Getting metadata returned %#lx, type %u, expected %#lx, type %u\n",
            hr, V_VT(&value), expected_hr, expected_type);
    ok(metadata_calls == callback, "Metadata provider was called %ld times, expected %d\n", metadata_calls, callback);
    if (metadata_calls)
        ok(metadata_target == target && metadata_id == metadata, "Provider got %ld and %ld, expected %d and %d\n",
                metadata_target, metadata_id, target, metadata);

    if (V_VT(&value) == expected_type)
    {
        if (expected_type == VT_I4)
            ok(V_I4(&value) == expected_number, "Metadata number was %ld, expected %ld\n", V_I4(&value), expected_number);
        else if (expected_type == VT_BSTR)
            ok(V_BSTR(&value) && !lstrcmpW(V_BSTR(&value), L"sample metadata"),
                    "Metadata string was %s\n", wine_dbgstr_w(V_BSTR(&value)));
        else if (expected_type == VT_UNKNOWN)
            ok(V_UNKNOWN(&value) == expected_object, "Metadata object was %p, expected %p\n",
                    V_UNKNOWN(&value), expected_object);
    }
    VariantClear(&value);
}

static void test_current_metadata(HWND hwnd)
{
    static const struct
    {
        unsigned int mode;
        HRESULT hr;
        VARTYPE type;
        LONG number;
    } cases[] =
    {
        {1, S_OK, VT_I4, SayAsInterpretAs_Date},
        {2, S_OK, VT_EMPTY},
        {3, E_ACCESSDENIED, VT_EMPTY},
        {4, S_OK, VT_I4, SayAsInterpretAs_Number},
        {5, S_OK, VT_BSTR},
        {6, E_NOTIMPL, VT_EMPTY},
        {7, S_OK, VT_UNKNOWN},
    };
    static const int supported_targets[] =
    {
        UIA_NamePropertyId, UIA_HelpTextPropertyId, UIA_NativeWindowHandlePropertyId,
        UIA_ValueValuePropertyId, UIA_FullDescriptionPropertyId, 30175,
    };
    static const int invalid_targets[] = {29999, 30176, UIA_SayAsInterpretAsAttributeId, 0, -1};
    static const METADATAID invalid_metadata[] = {0, -1, 100001};
    IUIAutomation *uia = NULL;
    IUIAutomationElement *element = NULL, *child = NULL, *cached = NULL;
    IUIAutomationElement7 *live = NULL, *other = NULL, *cache_only = NULL;
    IUIAutomationCondition *condition = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUnknown *reserved = NULL;
    HRESULT hr;
    unsigned int i;

    hr = CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating an automation object returned %#lx, %p\n", hr, uia);
    if (!uia)
        return;

    set_tree(hwnd, TRUE);
    Root.provide_metadata = TRUE;
    Root.IRawElementProviderSimple3_iface.lpVtbl = &MetadataVtbl;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the metadata element returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;
    hr = IUIAutomationElement_QueryInterface(element, &IID_IUIAutomationElement7, (void **)&live);
    ok(hr == S_OK && live, "Getting Element7 returned %#lx, %p\n", hr, live);
    if (!live)
        goto done;

    hr = IUIAutomation_get_ReservedNotSupportedValue(uia, &reserved);
    ok(hr == S_OK && reserved, "Getting the reserved value returned %#lx, %p\n", hr, reserved);
    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        winetest_push_context("provider result %u", cases[i].mode);
        InterlockedExchange(&metadata_mode, cases[i].mode);
        check_metadata_value(live, UIA_NamePropertyId, UIA_SayAsInterpretAsMetadataId, cases[i].hr, cases[i].type,
                TRUE, cases[i].number, reserved);
        winetest_pop_context();
    }

    InterlockedExchange(&metadata_mode, 1);
    for (i = 0; i < ARRAY_SIZE(supported_targets); i++)
    {
        winetest_push_context("valid target %d", supported_targets[i]);
        check_metadata_value(live, supported_targets[i], UIA_SayAsInterpretAsMetadataId, S_OK, VT_I4,
                TRUE, SayAsInterpretAs_Date, NULL);
        winetest_pop_context();
    }
    for (i = 0; i < ARRAY_SIZE(invalid_targets); i++)
    {
        winetest_push_context("invalid target %d", invalid_targets[i]);
        check_metadata_value(live, invalid_targets[i], UIA_SayAsInterpretAsMetadataId, E_INVALIDARG, VT_EMPTY,
                FALSE, 0, NULL);
        winetest_pop_context();
    }
    for (i = 0; i < ARRAY_SIZE(invalid_metadata); i++)
    {
        winetest_push_context("invalid metadata ID %d", invalid_metadata[i]);
        check_metadata_value(live, UIA_NamePropertyId, invalid_metadata[i], E_INVALIDARG, VT_EMPTY, FALSE, 0, NULL);
        winetest_pop_context();
    }

    hr = IUIAutomation_CreateTrueCondition(uia, &condition);
    ok(hr == S_OK && condition, "Creating the search condition returned %#lx, %p\n", hr, condition);
    if (condition)
    {
        hr = IUIAutomationElement_FindFirst(element, TreeScope_Children, condition, &child);
        ok(hr == S_OK && child, "Getting the child returned %#lx, %p\n", hr, child);
        if (child)
        {
            hr = IUIAutomationElement_QueryInterface(child, &IID_IUIAutomationElement7, (void **)&other);
            ok(hr == S_OK && other, "Getting Element7 for the child returned %#lx, %p\n", hr, other);
            if (other)
                check_metadata_value(other, UIA_NamePropertyId, UIA_SayAsInterpretAsMetadataId, S_OK, VT_EMPTY,
                        FALSE, 0, NULL);
        }
    }

    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (request)
    {
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        ok(hr == S_OK && cached, "Getting the cache-only element returned %#lx, %p\n", hr, cached);
        if (cached)
        {
            hr = IUIAutomationElement_QueryInterface(cached, &IID_IUIAutomationElement7, (void **)&cache_only);
            ok(hr == S_OK && cache_only, "Getting cache-only Element7 returned %#lx, %p\n", hr, cache_only);
            if (cache_only)
                check_metadata_value(cache_only, UIA_NamePropertyId, UIA_SayAsInterpretAsMetadataId, E_FAIL, VT_EMPTY,
                        FALSE, 0, NULL);
        }
    }

done:
    if (reserved)
        IUnknown_Release(reserved);
    if (cache_only)
        IUIAutomationElement7_Release(cache_only);
    if (cached)
        IUIAutomationElement_Release(cached);
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (other)
        IUIAutomationElement7_Release(other);
    if (child)
        IUIAutomationElement_Release(child);
    if (condition)
        IUIAutomationCondition_Release(condition);
    if (live)
        IUIAutomationElement7_Release(live);
    if (element)
        IUIAutomationElement_Release(element);
    IUIAutomation_Release(uia);
}

static void configure_thread_metadata(void)
{
    Root.provide_metadata = TRUE;
    Root.metadata_on_owner = TRUE;
    Root.IRawElementProviderSimple3_iface.lpVtbl = &MetadataVtbl;
}

static void check_context_menu(IUIAutomationElement *element, HRESULT provider_result, HRESULT expected,
        LONG provider_id, DWORD thread_id);

static void test_metadata_other_thread(IUIAutomation *uia)
{
    struct point_thread data = {0};
    IUIAutomationElement *element = NULL;
    IUIAutomationElement7 *metadata = NULL;
    HANDLE thread = NULL;
    HRESULT hr;
    DWORD owner_id;

    data.configure = configure_thread_metadata;
    data.ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    data.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(data.ready && data.stop, "Could not create metadata provider events\n");
    if (!data.ready || !data.stop)
        goto done;
    thread = CreateThread(NULL, 0, point_window_thread, &data, 0, &owner_id);
    ok(thread != NULL, "Could not create the metadata provider thread\n");
    if (!thread)
        goto done;
    ok(WaitForSingleObject(data.ready, 5000) == WAIT_OBJECT_0, "The metadata provider did not start\n");
    ok(data.hwnd != NULL, "Could not create the metadata provider window\n");
    if (!data.hwnd)
        goto done;

    hr = IUIAutomation_ElementFromHandle(uia, data.hwnd, &element);
    ok(hr == S_OK && element, "Getting the metadata window returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;
    hr = IUIAutomationElement_QueryInterface(element, &IID_IUIAutomationElement7, (void **)&metadata);
    ok(hr == S_OK && metadata, "Getting the metadata interface returned %#lx, %p\n", hr, metadata);
    if (!metadata)
        goto done;

    InterlockedExchange(&metadata_mode, 1);
    InterlockedExchange(&metadata_owner, 0);
    check_metadata_value(metadata, UIA_NamePropertyId, UIA_SayAsInterpretAsMetadataId, S_OK, VT_I4, TRUE,
            SayAsInterpretAs_Date, NULL);
    ok(metadata_owner == owner_id, "The value callback ran on thread %ld, expected %lu\n", metadata_owner, owner_id);

    InterlockedExchange(&metadata_mode, 5);
    InterlockedExchange(&metadata_owner, 0);
    check_metadata_value(metadata, UIA_NamePropertyId, UIA_SayAsInterpretAsMetadataId, S_OK, VT_BSTR, TRUE, 0, NULL);
    ok(metadata_owner == owner_id, "The string callback ran on thread %ld, expected %lu\n", metadata_owner, owner_id);

    check_context_menu(element, S_OK, S_OK, Root.id, owner_id);
    check_context_menu(element, E_ACCESSDENIED, E_ACCESSDENIED, Root.id, owner_id);

done:
    if (metadata)
        IUIAutomationElement7_Release(metadata);
    if (element)
        IUIAutomationElement_Release(element);
    if (thread)
    {
        SetEvent(data.stop);
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
    }
    if (data.stop)
        CloseHandle(data.stop);
    if (data.ready)
        CloseHandle(data.ready);
}

static void check_context_menu(IUIAutomationElement *element, HRESULT provider_result, HRESULT expected,
        LONG provider_id, DWORD thread_id)
{
    IUIAutomationElement3 *context = NULL;
    HRESULT hr;

    hr = IUIAutomationElement_QueryInterface(element, &IID_IUIAutomationElement3, (void **)&context);
    ok(hr == S_OK && context, "Getting Element3 returned %#lx, %p\n", hr, context);
    if (!context)
        return;

    InterlockedExchange(&menu_result, provider_result);
    InterlockedExchange(&menu_calls, 0);
    InterlockedExchange(&menu_provider, -1);
    InterlockedExchange(&menu_owner, 0);
    hr = IUIAutomationElement3_ShowContextMenu(context);
    ok(hr == expected, "Showing the context menu returned %#lx, expected %#lx\n", hr, expected);
    ok(menu_calls == (provider_id >= 0), "The provider got %ld menu callbacks\n", menu_calls);
    ok(menu_provider == provider_id, "Menu callback went to %ld, expected %ld\n", menu_provider, provider_id);
    if (thread_id)
        ok(menu_owner == thread_id, "Menu callback ran on thread %ld, expected %lu\n", menu_owner, thread_id);
    IUIAutomationElement3_Release(context);
}

static void test_context_menu(IUIAutomation *uia, HWND hwnd)
{
    static const struct
    {
        HRESULT provider_result, expected;
    } cases[] =
    {
        {S_OK, S_OK},
        {E_NOTIMPL, S_OK},
        {S_FALSE, S_OK},
        {E_ACCESSDENIED, E_ACCESSDENIED},
        {UIA_E_NOTSUPPORTED, UIA_E_NOTSUPPORTED},
    };
    IUIAutomationElement *element = NULL, *first = NULL, *second = NULL;
    IUIAutomationTreeWalker *walker = NULL;
    HRESULT hr;
    unsigned int i;

    set_tree(hwnd, TRUE);
    Root.provide_metadata = Child2.provide_metadata = TRUE;
    Root.IRawElementProviderSimple3_iface.lpVtbl = Child2.IRawElementProviderSimple3_iface.lpVtbl = &MetadataVtbl;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the menu element returned %#lx, %p\n", hr, element);
    if (!element)
        return;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
        check_context_menu(element, cases[i].provider_result, cases[i].expected, Root.id, 0);

    hr = IUIAutomation_get_RawViewWalker(uia, &walker);
    ok(hr == S_OK && walker, "Getting the raw tree walker returned %#lx, %p\n", hr, walker);
    if (walker)
    {
        hr = IUIAutomationTreeWalker_GetFirstChildElement(walker, element, &first);
        ok(hr == S_OK && first, "Getting the first child returned %#lx, %p\n", hr, first);
        if (first)
        {
            check_context_menu(first, E_ACCESSDENIED, S_OK, -1, 0);
            hr = IUIAutomationTreeWalker_GetNextSiblingElement(walker, first, &second);
            ok(hr == S_OK && second, "Getting the second child returned %#lx, %p\n", hr, second);
            if (second)
            {
                for (i = 0; i < ARRAY_SIZE(cases); i++)
                    check_context_menu(second, cases[i].provider_result, cases[i].expected, Child2.id, 0);
                IUIAutomationElement_Release(second);
            }
            IUIAutomationElement_Release(first);
        }
        IUIAutomationTreeWalker_Release(walker);
    }
    IUIAutomationElement_Release(element);
}

typedef HRESULT (WINAPI *uia_set_focus_func)(HUIANODE);

static HRESULT call_node_set_focus(uia_set_focus_func set_focus, HUIANODE node)
{
    HRESULT hr = E_NOTIMPL;

    _SEH2_TRY
    {
        hr = set_focus(node);
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ?
            EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        hr = E_NOTIMPL;
    }
    _SEH2_END;
    return hr;
}

static void test_focus(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT results[] = {S_OK, S_FALSE, E_NOTIMPL, E_ACCESSDENIED, UIA_E_NOTSUPPORTED};
    IUIAutomationElement *native = NULL, *root = NULL, *child = NULL;
    IUIAutomationTreeWalker *walker = NULL;
    HMODULE mod = GetModuleHandleW(L"uiautomationcore.dll");
    uia_set_focus_func set_focus = (void *)GetProcAddress(mod, "UiaSetFocus");
    HUIANODE native_node = NULL, child_node = NULL;
    HINSTANCE instance = GetModuleHandleW(NULL);
    HWND outside, edit;
    HRESULT hr;
    unsigned int i;

    ok(set_focus != NULL, "UiaSetFocus is missing\n");
    set_tree(hwnd, TRUE);
    ShowWindow(hwnd, SW_SHOW);
    outside = CreateWindowW(L"Edit", L"Outside", WS_POPUP | WS_VISIBLE, 400, 200, 75, 20,
            NULL, NULL, instance, NULL);
    edit = CreateWindowW(L"Edit", L"Test", WS_CHILD | WS_VISIBLE, 0, 0, 75, 20,
            hwnd, NULL, instance, NULL);
    ok(outside && edit, "Creating the focus test windows failed\n");
    if (!outside || !edit)
        goto done;

    hr = IUIAutomation_ElementFromHandle(uia, edit, &native);
    ok(hr == S_OK && native, "Getting the native focus element returned %#lx, %p\n", hr, native);
    if (native)
    {
        SetFocus(outside);
        hr = IUIAutomationElement_SetFocus(native);
        ok(hr == S_OK, "Setting focus to an edit control returned %#lx\n", hr);
        ok(GetFocus() == edit, "The native edit control did not take focus\n");

        SetFocus(outside);
        EnableWindow(edit, FALSE);
        hr = IUIAutomationElement_SetFocus(native);
        ok(hr == S_OK, "Setting focus to a disabled edit control returned %#lx\n", hr);
        ok(GetFocus() == outside, "A disabled control changed the focus\n");
        EnableWindow(edit, TRUE);
    }
    if (set_focus)
    {
        hr = UiaNodeFromHandle(edit, &native_node);
        ok(hr == S_OK && native_node, "Getting the native focus node returned %#lx, %p\n", hr, native_node);
        if (native_node)
        {
            SetFocus(outside);
            hr = call_node_set_focus(set_focus, native_node);
            ok(hr == S_OK, "UiaSetFocus on the edit control returned %#lx\n", hr);
            ok(GetFocus() == edit, "UiaSetFocus did not focus the edit control\n");
            UiaNodeRelease(native_node);
        }
    }
    if (native)
    {
        IUIAutomationElement_Release(native);
        native = NULL;
    }
    DestroyWindow(edit);
    edit = NULL;

    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting the provider's root element returned %#lx, %p\n", hr, root);
    if (!root)
        goto done;
    hr = IUIAutomation_get_RawViewWalker(uia, &walker);
    ok(hr == S_OK && walker, "Getting the tree walker returned %#lx, %p\n", hr, walker);
    if (!walker)
        goto done;
    hr = IUIAutomationTreeWalker_GetFirstChildElement(walker, root, &child);
    ok(hr == S_OK && child, "Getting the windowless child returned %#lx, %p\n", hr, child);
    if (!child)
        goto done;

    SetFocus(outside);
    focus_calls = 0;
    focus_result = E_ACCESSDENIED;
    hr = IUIAutomationElement_SetFocus(root);
    ok(hr == S_OK, "Setting focus to the provider's host window returned %#lx\n", hr);
    ok(!focus_calls && GetFocus() == outside, "The provider's host window moved focus or got a callback\n");

    if (set_focus)
    {
        hr = UiaNodeFromProvider(&Child1.IRawElementProviderSimple_iface, &child_node);
        ok(hr == S_OK && child_node, "Getting the windowless focus node returned %#lx, %p\n", hr, child_node);
    }
    for (i = 0; i < ARRAY_SIZE(results); i++)
    {
        HRESULT expected = SUCCEEDED(results[i]) ? S_OK : results[i];

        focus_result = results[i];
        focus_calls = 0;
        focus_provider = -1;
        SetFocus(outside);
        hr = IUIAutomationElement_SetFocus(child);
        ok(hr == expected, "Setting focus to a windowless child returned %#lx, expected %#lx\n", hr, expected);
        ok(focus_calls == 1 && focus_provider == Child1.id, "The windowless child got %ld calls on element %ld\n",
                focus_calls, focus_provider);
        ok(GetFocus() == outside, "Focusing a windowless child changed the Win32 focus\n");

        if (child_node)
        {
            focus_calls = 0;
            focus_provider = -1;
            hr = call_node_set_focus(set_focus, child_node);
            ok(hr == results[i], "UiaSetFocus returned %#lx, expected %#lx\n", hr, results[i]);
            ok(focus_calls == 1 && focus_provider == Child1.id, "UiaSetFocus made %ld calls on element %ld\n",
                    focus_calls, focus_provider);
            ok(GetFocus() == outside, "UiaSetFocus moved the focus for a windowless child\n");
        }
    }

done:
    focus_result = S_OK;
    if (child_node)
        UiaNodeRelease(child_node);
    if (child)
        IUIAutomationElement_Release(child);
    if (walker)
        IUIAutomationTreeWalker_Release(walker);
    if (root)
        IUIAutomationElement_Release(root);
    if (native)
        IUIAutomationElement_Release(native);
    if (edit)
        DestroyWindow(edit);
    if (outside)
        DestroyWindow(outside);
    ShowWindow(hwnd, SW_HIDE);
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
    test_cached_parent(uia, hwnd);
    test_cache_subtrees(uia, hwnd);
    test_scalar_cache_mode(hwnd);
    test_property_filters(uia, hwnd);
    test_point_lookup(uia, hwnd);
    test_point_lookup_other_thread(uia);
    test_point_standard_hwnd(uia);
    test_fragment_clickable_point(uia, hwnd);
    test_hwnd_clickable_point(uia);
    test_compound_conditions(uia, hwnd);
    winetest_push_context("CUIAutomation");
    test_element_versions(hwnd, &CLSID_CUIAutomation);
    test_search_options(hwnd, &CLSID_CUIAutomation);
    winetest_pop_context();
    winetest_push_context("CUIAutomation8");
    test_element_versions(hwnd, &CLSID_CUIAutomation8);
    test_search_options(hwnd, &CLSID_CUIAutomation8);
    winetest_pop_context();
    test_element_mode_none(uia, hwnd);

    test_current_metadata(hwnd);
    test_metadata_other_thread(uia);
    test_context_menu(uia, hwnd);
    test_focus(uia, hwnd);

    DestroyWindow(hwnd);
    UnregisterClassW(L"CacheRequestTest", wc.hInstance);
    IUIAutomation_Release(uia);
    CoUninitialize();
}
