/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the tree scope and element mode of UI Automation cache requests
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>

#define COBJMACROS
#include <windows.h>
#include <commctrl.h>
#include <corerror.h>
#include <initguid.h>
#include <math.h>
#include <ole2.h>
#include <uiautomation.h>
#include <pseh/pseh2.h>


struct TestProvider
{
    IRawElementProviderSimple IRawElementProviderSimple_iface;
    IRawElementProviderSimple3 IRawElementProviderSimple3_iface;
    IRawElementProviderFragment IRawElementProviderFragment_iface;
    IRawElementProviderFragmentRoot IRawElementProviderFragmentRoot_iface;
    LONG ref;
    const WCHAR *name;
    BOOL provide_strings;
    BOOL support_value, support_invoke, support_toggle, support_legacy, legacy_password;
    BOOL support_expand_collapse, support_range_value, support_item_actions, support_grid, support_grid_item;
    BOOL provide_integers;
    BOOL provide_relations;
    BOOL provide_structure;
    BOOL provide_annotations;
    unsigned int boolean_mode;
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

static BOOL refuse_test_nonclient_support;

static HRESULT WINAPI Simple_get_ProviderOptions(IRawElementProviderSimple *iface, enum ProviderOptions *ret_val)
{
    *ret_val = ProviderOptions_ServerSideProvider;
    if (refuse_test_nonclient_support)
        *ret_val |= ProviderOptions_RefuseNonClientSupport;
    if (impl_from_simple(iface)->metadata_on_owner)
        *ret_val |= ProviderOptions_UseComThreading;
    return S_OK;
}

static LONG poll_property_calls, poll_pattern_calls, poll_pattern_ref = 1;
static BOOL test_native_value, native_value_read_only;
static HRESULT native_value_status;
static unsigned int native_value_calls, native_value_read_only_calls;
static WCHAR native_value_text[32];

static HRESULT WINAPI PollValue_QueryInterface(IValueProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IValueProvider) && !IsEqualIID(iid, &IID_IUnknown))
        return E_NOINTERFACE;
    *out = iface;
    IValueProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI PollValue_AddRef(IValueProvider *iface)
{
    return InterlockedIncrement(&poll_pattern_ref);
}

static ULONG WINAPI PollValue_Release(IValueProvider *iface)
{
    return InterlockedDecrement(&poll_pattern_ref);
}

static HRESULT WINAPI PollValue_SetValue(IValueProvider *iface, LPCWSTR value)
{
    if (!test_native_value)
        return E_NOTIMPL;
    native_value_calls++;
    lstrcpynW(native_value_text, value, ARRAY_SIZE(native_value_text));
    return native_value_status;
}

static HRESULT WINAPI PollValue_get_Value(IValueProvider *iface, BSTR *out)
{
    *out = SysAllocString(L"diagnostic value");
    return *out ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI PollValue_get_IsReadOnly(IValueProvider *iface, BOOL *out)
{
    if (test_native_value)
        native_value_read_only_calls++;
    *out = !test_native_value || native_value_read_only;
    return S_OK;
}

static IValueProviderVtbl poll_value_vtbl =
{
    PollValue_QueryInterface,
    PollValue_AddRef,
    PollValue_Release,
    PollValue_SetValue,
    PollValue_get_Value,
    PollValue_get_IsReadOnly,
};

static IValueProvider poll_value = {&poll_value_vtbl};

static HRESULT WINAPI PollInvoke_QueryInterface(IInvokeProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IInvokeProvider) && !IsEqualIID(iid, &IID_IUnknown))
        return E_NOINTERFACE;
    *out = iface;
    IInvokeProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI PollInvoke_AddRef(IInvokeProvider *iface)
{
    return InterlockedIncrement(&poll_pattern_ref);
}

static ULONG WINAPI PollInvoke_Release(IInvokeProvider *iface)
{
    return InterlockedDecrement(&poll_pattern_ref);
}

static LONG invoke_calls;
static HRESULT invoke_result;

static HRESULT WINAPI PollInvoke_Invoke(IInvokeProvider *iface)
{
    InterlockedIncrement(&invoke_calls);
    return invoke_result;
}

static IInvokeProviderVtbl poll_invoke_vtbl =
{
    PollInvoke_QueryInterface,
    PollInvoke_AddRef,
    PollInvoke_Release,
    PollInvoke_Invoke,
};

static IInvokeProvider poll_invoke = {&poll_invoke_vtbl};
static HRESULT pattern_result;
static BOOL wrong_pattern_interface;
static int explicit_value_availability;
static PATTERNID queried_pattern;

static unsigned int legacy_default_calls;
static LONG legacy_select_flags;
static WCHAR legacy_set_value[32];
static HRESULT legacy_action_result;
static BOOL legacy_include_selection;
static LONG legacy_ref = 1;

static HRESULT WINAPI Legacy_QueryInterface(ILegacyIAccessibleProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ILegacyIAccessibleProvider))
        return E_NOINTERFACE;
    *out = iface;
    ILegacyIAccessibleProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI Legacy_AddRef(ILegacyIAccessibleProvider *iface)
{
    return InterlockedIncrement(&legacy_ref);
}

static ULONG WINAPI Legacy_Release(ILegacyIAccessibleProvider *iface)
{
    return InterlockedDecrement(&legacy_ref);
}

static HRESULT WINAPI Legacy_Select(ILegacyIAccessibleProvider *iface, LONG flags)
{
    legacy_select_flags = flags;
    return legacy_action_result;
}

static HRESULT WINAPI Legacy_DoDefaultAction(ILegacyIAccessibleProvider *iface)
{
    legacy_default_calls++;
    return legacy_action_result;
}

static HRESULT WINAPI Legacy_SetValue(ILegacyIAccessibleProvider *iface, LPCWSTR value)
{
    lstrcpynW(legacy_set_value, value, ARRAY_SIZE(legacy_set_value));
    return legacy_action_result;
}

static HRESULT WINAPI Legacy_GetIAccessible(ILegacyIAccessibleProvider *iface, IAccessible **accessible)
{
    *accessible = NULL;
    return S_FALSE;
}

static HRESULT WINAPI Legacy_get_ChildId(ILegacyIAccessibleProvider *iface, int *child)
{
    *child = 12;
    return S_FALSE;
}

static HRESULT WINAPI Legacy_get_Name(ILegacyIAccessibleProvider *iface, BSTR *value)
{
    *value = SysAllocString(L"Explicit legacy name");
    return *value ? S_FALSE : E_OUTOFMEMORY;
}

static HRESULT WINAPI Legacy_get_Value(ILegacyIAccessibleProvider *iface, BSTR *value)
{
    *value = SysAllocString(L"Explicit legacy value");
    return *value ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI Legacy_get_Description(ILegacyIAccessibleProvider *iface, BSTR *value)
{
    *value = SysAllocString(L"Explicit legacy description");
    return *value ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI Legacy_get_Role(ILegacyIAccessibleProvider *iface, DWORD *role)
{
    *role = ROLE_SYSTEM_LINK;
    return S_FALSE;
}

static HRESULT WINAPI Legacy_get_State(ILegacyIAccessibleProvider *iface, DWORD *state)
{
    *state = STATE_SYSTEM_FOCUSED | STATE_SYSTEM_FOCUSABLE;
    return S_FALSE;
}

static HRESULT WINAPI Legacy_get_Help(ILegacyIAccessibleProvider *iface, BSTR *value)
{
    *value = SysAllocString(L"Explicit legacy help");
    return *value ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI Legacy_get_KeyboardShortcut(ILegacyIAccessibleProvider *iface, BSTR *value)
{
    *value = SysAllocString(L"Explicit legacy shortcut");
    return *value ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI Legacy_GetSelection(ILegacyIAccessibleProvider *iface, SAFEARRAY **array)
{
    LONG index = 0;
    HRESULT hr;

    *array = SafeArrayCreateVectorEx(VT_UNKNOWN, 0, legacy_include_selection, (void *)&IID_IRawElementProviderSimple);
    if (!*array)
        return E_OUTOFMEMORY;
    if (!legacy_include_selection)
        return S_OK;

    hr = SafeArrayPutElement(*array, &index, &Child1.IRawElementProviderSimple_iface);
    if (FAILED(hr))
    {
        SafeArrayDestroy(*array);
        *array = NULL;
    }
    return hr;
}

static HRESULT WINAPI Legacy_get_DefaultAction(ILegacyIAccessibleProvider *iface, BSTR *value)
{
    *value = SysAllocString(L"Explicit legacy action");
    return *value ? S_OK : E_OUTOFMEMORY;
}

static ILegacyIAccessibleProviderVtbl legacy_vtbl =
{
    Legacy_QueryInterface,
    Legacy_AddRef,
    Legacy_Release,
    Legacy_Select,
    Legacy_DoDefaultAction,
    Legacy_SetValue,
    Legacy_GetIAccessible,
    Legacy_get_ChildId,
    Legacy_get_Name,
    Legacy_get_Value,
    Legacy_get_Description,
    Legacy_get_Role,
    Legacy_get_State,
    Legacy_get_Help,
    Legacy_get_KeyboardShortcut,
    Legacy_GetSelection,
    Legacy_get_DefaultAction,
};

static ILegacyIAccessibleProvider legacy_provider = {&legacy_vtbl};

static LONG toggle_calls, toggle_state_calls;
static HRESULT toggle_result;
static enum ToggleState supplied_toggle_state;

static HRESULT WINAPI Toggle_QueryInterface(IToggleProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IToggleProvider))
        return E_NOINTERFACE;
    *out = iface;
    IToggleProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI Toggle_AddRef(IToggleProvider *iface)
{
    return InterlockedIncrement(&poll_pattern_ref);
}

static ULONG WINAPI Toggle_Release(IToggleProvider *iface)
{
    return InterlockedDecrement(&poll_pattern_ref);
}

static HRESULT WINAPI Toggle_Toggle(IToggleProvider *iface)
{
    InterlockedIncrement(&toggle_calls);
    return toggle_result;
}

static HRESULT WINAPI Toggle_get_ToggleState(IToggleProvider *iface, enum ToggleState *state)
{
    InterlockedIncrement(&toggle_state_calls);
    *state = supplied_toggle_state;
    return toggle_result;
}

static IToggleProviderVtbl toggle_vtbl =
{
    Toggle_QueryInterface, Toggle_AddRef, Toggle_Release, Toggle_Toggle, Toggle_get_ToggleState,
};

static IToggleProvider toggle_provider = {&toggle_vtbl};

static HRESULT expand_collapse_action_result, expand_collapse_state_result;
static LONG expand_calls, collapse_calls, expand_collapse_state_calls;
static enum ExpandCollapseState supplied_expand_collapse_state;

static HRESULT WINAPI ExpandCollapse_QueryInterface(IExpandCollapseProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IExpandCollapseProvider) && !IsEqualIID(iid, &IID_IUnknown))
        return E_NOINTERFACE;
    *out = iface;
    IExpandCollapseProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI ExpandCollapse_AddRef(IExpandCollapseProvider *iface)
{
    return InterlockedIncrement(&poll_pattern_ref);
}

static ULONG WINAPI ExpandCollapse_Release(IExpandCollapseProvider *iface)
{
    return InterlockedDecrement(&poll_pattern_ref);
}

static HRESULT WINAPI ExpandCollapse_Expand(IExpandCollapseProvider *iface)
{
    InterlockedIncrement(&expand_calls);
    return expand_collapse_action_result;
}

static HRESULT WINAPI ExpandCollapse_Collapse(IExpandCollapseProvider *iface)
{
    InterlockedIncrement(&collapse_calls);
    return expand_collapse_action_result;
}

static HRESULT WINAPI ExpandCollapse_get_ExpandCollapseState(IExpandCollapseProvider *iface,
        enum ExpandCollapseState *out)
{
    InterlockedIncrement(&expand_collapse_state_calls);
    *out = supplied_expand_collapse_state;
    return expand_collapse_state_result;
}

static IExpandCollapseProviderVtbl expand_collapse_vtbl =
{
    ExpandCollapse_QueryInterface,
    ExpandCollapse_AddRef,
    ExpandCollapse_Release,
    ExpandCollapse_Expand,
    ExpandCollapse_Collapse,
    ExpandCollapse_get_ExpandCollapseState,
};

static IExpandCollapseProvider expand_collapse_provider = {&expand_collapse_vtbl};

static BOOL range_read_only;
static HRESULT range_read_result, range_set_result;
static unsigned int range_set_calls;
static double range_value, range_last_set;

static HRESULT WINAPI RangeValue_QueryInterface(IRangeValueProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IRangeValueProvider) && !IsEqualIID(iid, &IID_IUnknown))
        return E_NOINTERFACE;
    *out = iface;
    IRangeValueProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI RangeValue_AddRef(IRangeValueProvider *iface)
{
    return InterlockedIncrement(&poll_pattern_ref);
}

static ULONG WINAPI RangeValue_Release(IRangeValueProvider *iface)
{
    return InterlockedDecrement(&poll_pattern_ref);
}

static HRESULT WINAPI RangeValue_SetValue(IRangeValueProvider *iface, double value)
{
    range_set_calls++;
    range_last_set = value;
    return range_set_result;
}

static HRESULT WINAPI RangeValue_Value(IRangeValueProvider *iface, double *out)
{
    *out = range_value;
    return range_read_result;
}

static HRESULT WINAPI RangeValue_IsReadOnly(IRangeValueProvider *iface, BOOL *out)
{
    *out = range_read_only;
    return range_read_result;
}

static HRESULT WINAPI RangeValue_Maximum(IRangeValueProvider *iface, double *out)
{
    *out = 100.5;
    return range_read_result;
}

static HRESULT WINAPI RangeValue_Minimum(IRangeValueProvider *iface, double *out)
{
    *out = -20.25;
    return range_read_result;
}

static HRESULT WINAPI RangeValue_LargeChange(IRangeValueProvider *iface, double *out)
{
    *out = 9.5;
    return range_read_result;
}

static HRESULT WINAPI RangeValue_SmallChange(IRangeValueProvider *iface, double *out)
{
    *out = 0.25;
    return range_read_result;
}

static IRangeValueProviderVtbl range_value_vtbl =
{
    RangeValue_QueryInterface, RangeValue_AddRef, RangeValue_Release, RangeValue_SetValue, RangeValue_Value,
    RangeValue_IsReadOnly, RangeValue_Maximum, RangeValue_Minimum, RangeValue_LargeChange, RangeValue_SmallChange,
};

static IRangeValueProvider range_value_provider = {&range_value_vtbl};

static HRESULT item_action_result;
static unsigned int action_calls[2];

#define TEST_ITEM_PROVIDER(name, type, method, slot) \
    static HRESULT WINAPI name##_QueryInterface(type *iface, REFIID iid, void **out) \
    { \
        *out = NULL; \
        if (!IsEqualIID(iid, &IID_##type) && !IsEqualIID(iid, &IID_IUnknown)) \
            return E_NOINTERFACE; \
        *out = iface; \
        IUnknown_AddRef((IUnknown *)iface); \
        return S_OK; \
    } \
    static ULONG WINAPI name##_AddRef(type *iface) \
    { \
        return InterlockedIncrement(&poll_pattern_ref); \
    } \
    static ULONG WINAPI name##_Release(type *iface) \
    { \
        return InterlockedDecrement(&poll_pattern_ref); \
    } \
    static HRESULT WINAPI name##_##method(type *iface) \
    { \
        action_calls[slot]++; \
        return item_action_result; \
    } \
    static type##Vtbl name##_vtbl = {name##_QueryInterface, name##_AddRef, name##_Release, name##_##method}; \
    static type name##_provider = {&name##_vtbl};

TEST_ITEM_PROVIDER(scroll_item, IScrollItemProvider, ScrollIntoView, 0)
TEST_ITEM_PROVIDER(virtual_item, IVirtualizedItemProvider, Realize, 1)

#undef TEST_ITEM_PROVIDER

static HRESULT grid_value_status, grid_item_status;
static BOOL grid_supply_item;
static int grid_rows, grid_columns;
static unsigned int grid_item_calls;
static int grid_seen_row, grid_seen_column;

static HRESULT WINAPI Grid_QueryInterface(IGridProvider *iface, REFIID riid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IGridProvider) && !IsEqualIID(riid, &IID_IUnknown))
        return E_NOINTERFACE;
    *out = iface;
    IGridProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI Grid_AddRef(IGridProvider *iface)
{
    return InterlockedIncrement(&poll_pattern_ref);
}

static ULONG WINAPI Grid_Release(IGridProvider *iface)
{
    return InterlockedDecrement(&poll_pattern_ref);
}

static HRESULT WINAPI Grid_GetItem(IGridProvider *iface, int row, int column, IRawElementProviderSimple **out)
{
    grid_seen_row = row;
    grid_seen_column = column;
    grid_item_calls++;
    *out = NULL;
    if (SUCCEEDED(grid_item_status) && grid_supply_item)
    {
        *out = &Child1.IRawElementProviderSimple_iface;
        IRawElementProviderSimple_AddRef(*out);
    }
    return grid_item_status;
}

static HRESULT WINAPI Grid_get_RowCount(IGridProvider *iface, int *out)
{
    *out = grid_rows;
    return grid_value_status;
}

static HRESULT WINAPI Grid_get_ColumnCount(IGridProvider *iface, int *out)
{
    *out = grid_columns;
    return grid_value_status;
}

static IGridProviderVtbl grid_vtbl =
{
    Grid_QueryInterface, Grid_AddRef, Grid_Release, Grid_GetItem,
    Grid_get_RowCount, Grid_get_ColumnCount,
};

static IGridProvider grid_provider = {&grid_vtbl};

static BOOL supply_containing_grid;
static int grid_position = 1;
static HRESULT grid_item_value_status;

static HRESULT WINAPI GridItem_QueryInterface(IGridItemProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IGridItemProvider) && !IsEqualIID(iid, &IID_IUnknown))
        return E_NOINTERFACE;
    *out = iface;
    IGridItemProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI GridItem_AddRef(IGridItemProvider *iface)
{
    return InterlockedIncrement(&poll_pattern_ref);
}

static ULONG WINAPI GridItem_Release(IGridItemProvider *iface)
{
    return InterlockedDecrement(&poll_pattern_ref);
}

#define GRID_ITEM_TEST_PROPERTY(name, value) \
    static HRESULT WINAPI GridItem_get_##name(IGridItemProvider *iface, int *out) \
    { \
        *out = value; \
        return grid_item_value_status; \
    }

GRID_ITEM_TEST_PROPERTY(Row, grid_position)
GRID_ITEM_TEST_PROPERTY(Column, 2)
GRID_ITEM_TEST_PROPERTY(RowSpan, 3)
GRID_ITEM_TEST_PROPERTY(ColumnSpan, 4)
#undef GRID_ITEM_TEST_PROPERTY

static HRESULT WINAPI GridItem_get_ContainingGrid(IGridItemProvider *iface, IRawElementProviderSimple **out)
{
    *out = NULL;
    if (SUCCEEDED(grid_item_value_status) && supply_containing_grid)
    {
        *out = &Root.IRawElementProviderSimple_iface;
        IRawElementProviderSimple_AddRef(*out);
    }
    return grid_item_value_status;
}

static IGridItemProviderVtbl grid_item_vtbl =
{
    GridItem_QueryInterface, GridItem_AddRef, GridItem_Release, GridItem_get_Row, GridItem_get_Column,
    GridItem_get_RowSpan, GridItem_get_ColumnSpan, GridItem_get_ContainingGrid,
};
static IGridItemProvider grid_item_provider = {&grid_item_vtbl};

static BOOL show_table, show_table_item, provide_headers;
static HRESULT header_status;
static unsigned int header_count;
static enum RowOrColumnMajor table_major;

#define PROBE_TABLE_IUNKNOWN(name, type) \
    static HRESULT WINAPI name##_QueryInterface(type *iface, REFIID iid, void **out) \
    { \
        *out = NULL; \
        if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_##type)) \
            return E_NOINTERFACE; \
        *out = iface; \
        IUnknown_AddRef((IUnknown *)iface); \
        return S_OK; \
    } \
    static ULONG WINAPI name##_AddRef(type *iface) \
    { \
        return InterlockedIncrement(&poll_pattern_ref); \
    } \
    static ULONG WINAPI name##_Release(type *iface) \
    { \
        return InterlockedDecrement(&poll_pattern_ref); \
    }

PROBE_TABLE_IUNKNOWN(Table, ITableProvider)
PROBE_TABLE_IUNKNOWN(TableItem, ITableItemProvider)
#undef PROBE_TABLE_IUNKNOWN

static HRESULT table_headers(BOOL reverse, SAFEARRAY **out)
{
    IRawElementProviderSimple *first = &Child1.IRawElementProviderSimple_iface;
    IRawElementProviderSimple *second = &Child2.IRawElementProviderSimple_iface;
    LONG index = 0;
    HRESULT hr = S_OK;

    *out = NULL;
    if (FAILED(header_status) || !provide_headers)
        return header_status;
    *out = SafeArrayCreateVectorEx(VT_UNKNOWN, 0, header_count, (void *)&IID_IRawElementProviderSimple);
    if (!*out)
        return E_OUTOFMEMORY;
    if (header_count)
        hr = SafeArrayPutElement(*out, &index, reverse ? first : second);
    if (SUCCEEDED(hr) && header_count > 1)
    {
        index++;
        hr = SafeArrayPutElement(*out, &index, reverse ? second : first);
    }
    if (FAILED(hr))
    {
        SafeArrayDestroy(*out);
        *out = NULL;
        return hr;
    }
    return header_status;
}

static HRESULT WINAPI Table_GetRowHeaders(ITableProvider *iface, SAFEARRAY **out)
{
    return table_headers(FALSE, out);
}

static HRESULT WINAPI Table_GetColumnHeaders(ITableProvider *iface, SAFEARRAY **out)
{
    return table_headers(TRUE, out);
}

static HRESULT WINAPI Table_get_RowOrColumnMajor(ITableProvider *iface, enum RowOrColumnMajor *out)
{
    *out = table_major;
    return header_status;
}

static HRESULT WINAPI TableItem_GetRowHeaderItems(ITableItemProvider *iface, SAFEARRAY **out)
{
    return table_headers(FALSE, out);
}

static HRESULT WINAPI TableItem_GetColumnHeaderItems(ITableItemProvider *iface, SAFEARRAY **out)
{
    return table_headers(TRUE, out);
}

static ITableProviderVtbl table_vtbl =
{
    Table_QueryInterface, Table_AddRef, Table_Release, Table_GetRowHeaders, Table_GetColumnHeaders,
    Table_get_RowOrColumnMajor,
};
static ITableProvider table_provider = {&table_vtbl};

static ITableItemProviderVtbl table_item_vtbl =
{
    TableItem_QueryInterface, TableItem_AddRef, TableItem_Release, TableItem_GetRowHeaderItems, TableItem_GetColumnHeaderItems,
};
static ITableItemProvider table_item_provider = {&table_item_vtbl};

static BOOL show_item_container, item_container_supply;
static HRESULT item_container_result;
static LONG item_container_calls;
static IRawElementProviderSimple *item_seen_start;
static PROPERTYID item_seen_property;
static VARTYPE item_seen_type;
static LONG item_seen_number;

static HRESULT WINAPI ItemContainer_QueryInterface(IItemContainerProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IItemContainerProvider))
        return E_NOINTERFACE;

    *out = iface;
    IItemContainerProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI ItemContainer_AddRef(IItemContainerProvider *iface)
{
    return InterlockedIncrement(&poll_pattern_ref);
}

static ULONG WINAPI ItemContainer_Release(IItemContainerProvider *iface)
{
    return InterlockedDecrement(&poll_pattern_ref);
}

static HRESULT WINAPI ItemContainer_FindItemByProperty(IItemContainerProvider *iface,
        IRawElementProviderSimple *start, PROPERTYID property, VARIANT value, IRawElementProviderSimple **out)
{
    item_seen_start = start;
    item_seen_property = property;
    item_seen_type = V_VT(&value);
    item_seen_number = V_VT(&value) == VT_I4 ? V_I4(&value) :
            V_VT(&value) == VT_BSTR && V_BSTR(&value) ? !wcscmp(V_BSTR(&value), L"Target") :
            V_VT(&value) == VT_BOOL ? V_BOOL(&value) : 0;
    InterlockedIncrement(&item_container_calls);
    *out = NULL;
    if (item_container_supply && SUCCEEDED(item_container_result))
    {
        *out = start ? &Child2.IRawElementProviderSimple_iface : &Child1.IRawElementProviderSimple_iface;
        IRawElementProviderSimple_AddRef(*out);
    }
    return item_container_result;
}

static IItemContainerProviderVtbl item_container_vtbl =
{
    ItemContainer_QueryInterface, ItemContainer_AddRef, ItemContainer_Release, ItemContainer_FindItemByProperty,
};

static IItemContainerProvider item_container_provider = {&item_container_vtbl};

static BOOL show_native_selection;
static HRESULT native_selection_status;
static unsigned int native_selection_operation;
static BOOL native_selected;

static HRESULT WINAPI NativeSelection_QueryInterface(ISelectionItemProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ISelectionItemProvider))
        return E_NOINTERFACE;
    *out = iface;
    ISelectionItemProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI NativeSelection_AddRef(ISelectionItemProvider *iface)
{
    return 2;
}

static ULONG WINAPI NativeSelection_Release(ISelectionItemProvider *iface)
{
    return 1;
}

static HRESULT WINAPI NativeSelection_Select(ISelectionItemProvider *iface)
{
    native_selection_operation = 1;
    if (SUCCEEDED(native_selection_status))
        native_selected = TRUE;
    return native_selection_status;
}

static HRESULT WINAPI NativeSelection_AddToSelection(ISelectionItemProvider *iface)
{
    native_selection_operation = 2;
    if (SUCCEEDED(native_selection_status))
        native_selected = TRUE;
    return native_selection_status;
}

static HRESULT WINAPI NativeSelection_RemoveFromSelection(ISelectionItemProvider *iface)
{
    native_selection_operation = 3;
    if (SUCCEEDED(native_selection_status))
        native_selected = FALSE;
    return native_selection_status;
}

static HRESULT WINAPI NativeSelection_get_IsSelected(ISelectionItemProvider *iface, BOOL *out)
{
    *out = native_selected;
    return S_OK;
}

static HRESULT WINAPI NativeSelection_get_SelectionContainer(ISelectionItemProvider *iface,
        IRawElementProviderSimple **out)
{
    *out = &Root.IRawElementProviderSimple_iface;
    IRawElementProviderSimple_AddRef(*out);
    return S_OK;
}

static ISelectionItemProviderVtbl native_selection_vtbl =
{
    NativeSelection_QueryInterface, NativeSelection_AddRef, NativeSelection_Release,
    NativeSelection_Select, NativeSelection_AddToSelection, NativeSelection_RemoveFromSelection,
    NativeSelection_get_IsSelected, NativeSelection_get_SelectionContainer,
};

static ISelectionItemProvider native_selection_provider = {&native_selection_vtbl};

static BOOL show_selection_container, selection_multiple, selection_required, selection_empty;
static HRESULT selection_status;
static BOOL show_selection2, selection2_current_last;

static HRESULT WINAPI SelectionContainer_QueryInterface(ISelectionProvider2 *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ISelectionProvider) &&
            !(show_selection2 && IsEqualIID(iid, &IID_ISelectionProvider2)))
        return E_NOINTERFACE;
    *out = iface;
    ISelectionProvider2_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI SelectionContainer_AddRef(ISelectionProvider2 *iface)
{
    return 2;
}

static ULONG WINAPI SelectionContainer_Release(ISelectionProvider2 *iface)
{
    return 1;
}

static HRESULT WINAPI SelectionContainer_GetSelection(ISelectionProvider2 *iface, SAFEARRAY **out)
{
    SAFEARRAY *items;
    LONG index = 0;
    HRESULT hr;

    *out = NULL;
    if (FAILED(selection_status) || selection_empty)
        return selection_status;
    items = SafeArrayCreateVector(VT_UNKNOWN, 0, 2);
    if (!items)
        return E_OUTOFMEMORY;
    hr = SafeArrayPutElement(items, &index, &Child1.IRawElementProviderSimple_iface);
    if (SUCCEEDED(hr))
    {
        ++index;
        hr = SafeArrayPutElement(items, &index, &Child2.IRawElementProviderSimple_iface);
    }
    if (FAILED(hr))
    {
        SafeArrayDestroy(items);
        return hr;
    }
    *out = items;
    return selection_status;
}

static HRESULT WINAPI SelectionContainer_get_CanSelectMultiple(ISelectionProvider2 *iface, BOOL *out)
{
    if (SUCCEEDED(selection_status))
        *out = selection_multiple;
    return selection_status;
}

static HRESULT WINAPI SelectionContainer_get_IsSelectionRequired(ISelectionProvider2 *iface, BOOL *out)
{
    if (SUCCEEDED(selection_status))
        *out = selection_required;
    return selection_status;
}

static HRESULT WINAPI SelectionContainer_get_FirstSelectedItem(ISelectionProvider2 *iface,
        IRawElementProviderSimple **out)
{
    *out = NULL;
    if (SUCCEEDED(selection_status) && !selection_empty)
    {
        *out = &Child1.IRawElementProviderSimple_iface;
        IRawElementProviderSimple_AddRef(*out);
    }
    return selection_status;
}

static HRESULT WINAPI SelectionContainer_get_LastSelectedItem(ISelectionProvider2 *iface,
        IRawElementProviderSimple **out)
{
    *out = NULL;
    if (SUCCEEDED(selection_status) && !selection_empty)
    {
        *out = &Child2.IRawElementProviderSimple_iface;
        IRawElementProviderSimple_AddRef(*out);
    }
    return selection_status;
}

static HRESULT WINAPI SelectionContainer_get_CurrentSelectedItem(ISelectionProvider2 *iface,
        IRawElementProviderSimple **out)
{
    return selection2_current_last ? SelectionContainer_get_LastSelectedItem(iface, out) :
            SelectionContainer_get_FirstSelectedItem(iface, out);
}

static HRESULT WINAPI SelectionContainer_get_ItemCount(ISelectionProvider2 *iface, int *out)
{
    if (SUCCEEDED(selection_status))
        *out = selection_empty ? 0 : 2;
    return selection_status;
}

static ISelectionProvider2Vtbl selection_container_vtbl =
{
    SelectionContainer_QueryInterface,
    SelectionContainer_AddRef,
    SelectionContainer_Release,
    SelectionContainer_GetSelection,
    SelectionContainer_get_CanSelectMultiple,
    SelectionContainer_get_IsSelectionRequired,
    SelectionContainer_get_FirstSelectedItem,
    SelectionContainer_get_LastSelectedItem,
    SelectionContainer_get_CurrentSelectedItem,
    SelectionContainer_get_ItemCount,
};

static ISelectionProvider2 selection_container_provider = {&selection_container_vtbl};


static BOOL show_native_text, show_native_text2;
static HRESULT native_text_status;
static enum SupportedTextSelection native_text_selection;
static unsigned int native_text_operation, native_range_operation;
static int native_text_limit;
static struct UiaPoint native_text_point;
static LONG native_text_range_refs;

static HRESULT WINAPI NativeRange_QueryInterface(ITextRangeProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ITextRangeProvider))
        return E_NOINTERFACE;
    *out = iface;
    ITextRangeProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI NativeRange_AddRef(ITextRangeProvider *iface)
{
    return InterlockedIncrement(&native_text_range_refs);
}

static ULONG WINAPI NativeRange_Release(ITextRangeProvider *iface)
{
    return InterlockedDecrement(&native_text_range_refs);
}

static HRESULT WINAPI NativeRange_Clone(ITextRangeProvider *iface, ITextRangeProvider **out)
{
    native_range_operation = 1;
    *out = NULL;
    if (SUCCEEDED(native_text_status))
    {
        *out = iface;
        ITextRangeProvider_AddRef(iface);
    }
    return native_text_status;
}

static ITextRangeProvider native_range_second_provider, native_range_caret_provider;

static HRESULT WINAPI NativeRange_GetText(ITextRangeProvider *iface, int limit, BSTR *out)
{
    const WCHAR *text = iface == &native_range_second_provider ? L"Second text" : L"Native text";
    unsigned int length;

    if (iface == &native_range_caret_provider)
        text = L"";
    length = lstrlenW(text);

    native_range_operation = 2;
    native_text_limit = limit;
    *out = NULL;
    if (SUCCEEDED(native_text_status))
    {
        if (limit >= 0 && (unsigned int)limit < length)
            length = limit;
        if (!(*out = SysAllocStringLen(text, length)))
            return E_OUTOFMEMORY;
    }
    return native_text_status;
}

static enum TextUnit native_range_unit;
static enum TextPatternRangeEndpoint native_range_endpoint, native_range_other_endpoint;
static ITextRangeProvider *native_range_other;
static int native_range_count;

static HRESULT WINAPI NativeRange_Compare(ITextRangeProvider *iface, ITextRangeProvider *other, BOOL *out)
{
    native_range_operation = 3;
    native_range_other = other;
    if (SUCCEEDED(native_text_status))
        *out = iface == other;
    return native_text_status;
}

static HRESULT WINAPI NativeRange_CompareEndpoints(ITextRangeProvider *iface, enum TextPatternRangeEndpoint endpoint,
        ITextRangeProvider *other, enum TextPatternRangeEndpoint other_endpoint, int *out)
{
    native_range_operation = 4;
    native_range_endpoint = endpoint;
    native_range_other = other;
    native_range_other_endpoint = other_endpoint;
    if (SUCCEEDED(native_text_status))
        *out = -9;
    return native_text_status;
}

static HRESULT WINAPI NativeRange_ExpandToEnclosingUnit(ITextRangeProvider *iface, enum TextUnit unit)
{
    native_range_operation = 5;
    native_range_unit = unit;
    return native_text_status;
}

static HRESULT WINAPI NativeRange_Move(ITextRangeProvider *iface, enum TextUnit unit, int count, int *out)
{
    native_range_operation = 6;
    native_range_unit = unit;
    native_range_count = count;
    if (SUCCEEDED(native_text_status))
        *out = -2;
    return native_text_status;
}

static HRESULT WINAPI NativeRange_MoveEndpointByUnit(ITextRangeProvider *iface,
        enum TextPatternRangeEndpoint endpoint, enum TextUnit unit, int count, int *out)
{
    native_range_operation = 7;
    native_range_endpoint = endpoint;
    native_range_unit = unit;
    native_range_count = count;
    if (SUCCEEDED(native_text_status))
        *out = 3;
    return native_text_status;
}

static HRESULT WINAPI NativeRange_MoveEndpointByRange(ITextRangeProvider *iface,
        enum TextPatternRangeEndpoint endpoint, ITextRangeProvider *other, enum TextPatternRangeEndpoint other_endpoint)
{
    native_range_operation = 8;
    native_range_endpoint = endpoint;
    native_range_other = other;
    native_range_other_endpoint = other_endpoint;
    return native_text_status;
}

static const double native_range_rectangle[] = {12.5, -2.75, 43.0, 8.5};
static BOOL native_range_search_arguments, native_range_no_match, native_range_empty_attribute;

static HRESULT WINAPI NativeRange_FindAttribute(ITextRangeProvider *iface, TEXTATTRIBUTEID id, VARIANT value,
        BOOL backward, ITextRangeProvider **out)
{
    native_range_operation = 9;
    native_range_search_arguments =
            id == UIA_IsItalicAttributeId && V_VT(&value) == VT_BOOL && V_BOOL(&value) == VARIANT_TRUE && !backward;
    *out = NULL;
    if (SUCCEEDED(native_text_status) && !native_range_no_match)
    {
        *out = &native_range_second_provider;
        ITextRangeProvider_AddRef(*out);
    }
    return native_text_status;
}

static HRESULT WINAPI NativeRange_FindText(ITextRangeProvider *iface, BSTR text, BOOL backward, BOOL ignore_case,
        ITextRangeProvider **out)
{
    native_range_operation = 10;
    native_range_search_arguments = text && !wcscmp(text, L"N\x00e9" L"edle") && backward && ignore_case;
    *out = NULL;
    if (SUCCEEDED(native_text_status) && !native_range_no_match)
    {
        *out = &native_range_second_provider;
        ITextRangeProvider_AddRef(*out);
    }
    return native_text_status;
}

static HRESULT WINAPI NativeRange_GetAttributeValue(ITextRangeProvider *iface, TEXTATTRIBUTEID id, VARIANT *out)
{
    native_range_operation = 11;
    native_range_search_arguments = id == UIA_FontNameAttributeId;
    VariantInit(out);
    if (SUCCEEDED(native_text_status) && !native_range_empty_attribute)
    {
        if (!(V_BSTR(out) = SysAllocString(L"Mock face")))
            return E_OUTOFMEMORY;
        V_VT(out) = VT_BSTR;
    }
    return native_text_status;
}

static HRESULT WINAPI NativeRange_GetBoundingRectangles(ITextRangeProvider *iface, SAFEARRAY **out)
{
    SAFEARRAY *array;
    LONG index;
    HRESULT hr;

    native_range_operation = 12;
    *out = NULL;
    if (FAILED(native_text_status))
        return native_text_status;
    array = SafeArrayCreateVector(VT_R8, 0, ARRAY_SIZE(native_range_rectangle));
    if (!array)
        return E_OUTOFMEMORY;
    for (index = 0; index < (LONG)ARRAY_SIZE(native_range_rectangle); ++index)
    {
        double position = native_range_rectangle[index];
        hr = SafeArrayPutElement(array, &index, &position);
        if (FAILED(hr))
        {
            SafeArrayDestroy(array);
            return hr;
        }
    }
    *out = array;
    return native_text_status;
}

static HRESULT WINAPI NativeRange_GetEnclosingElement(ITextRangeProvider *iface, IRawElementProviderSimple **out)
{
    native_range_operation = 13;
    *out = NULL;
    if (SUCCEEDED(native_text_status))
    {
        *out = &Child1.IRawElementProviderSimple_iface;
        IRawElementProviderSimple_AddRef(*out);
    }
    return native_text_status;
}

static BOOL native_range_align_top, native_range_empty_children;

static HRESULT WINAPI NativeRange_Select(ITextRangeProvider *iface)
{
    native_range_operation = 14;
    return native_text_status;
}

static HRESULT WINAPI NativeRange_AddToSelection(ITextRangeProvider *iface)
{
    native_range_operation = 15;
    return native_text_status;
}

static HRESULT WINAPI NativeRange_RemoveFromSelection(ITextRangeProvider *iface)
{
    native_range_operation = 16;
    return native_text_status;
}

static HRESULT WINAPI NativeRange_ScrollIntoView(ITextRangeProvider *iface, BOOL align_top)
{
    native_range_operation = 17;
    native_range_align_top = align_top;
    return native_text_status;
}

static HRESULT WINAPI NativeRange_GetChildren(ITextRangeProvider *iface, SAFEARRAY **out)
{
    SAFEARRAY *children;
    LONG position = 0;
    HRESULT hr;

    native_range_operation = 18;
    *out = NULL;
    if (FAILED(native_text_status) || native_range_empty_children)
        return native_text_status;
    children = SafeArrayCreateVector(VT_UNKNOWN, 0, 2);
    if (!children)
        return E_OUTOFMEMORY;
    hr = SafeArrayPutElement(children, &position, &Child1.IRawElementProviderSimple_iface);
    if (SUCCEEDED(hr))
    {
        position = 1;
        hr = SafeArrayPutElement(children, &position, &Child2.IRawElementProviderSimple_iface);
    }
    if (FAILED(hr))
    {
        SafeArrayDestroy(children);
        return hr;
    }
    *out = children;
    return native_text_status;
}

static ITextRangeProviderVtbl native_range_vtbl =
{
    .QueryInterface = NativeRange_QueryInterface,
    .AddRef = NativeRange_AddRef,
    .Release = NativeRange_Release,
    .Clone = NativeRange_Clone,
    .GetText = NativeRange_GetText,
    .Compare = NativeRange_Compare,
    .CompareEndpoints = NativeRange_CompareEndpoints,
    .ExpandToEnclosingUnit = NativeRange_ExpandToEnclosingUnit,
    .Move = NativeRange_Move,
    .MoveEndpointByUnit = NativeRange_MoveEndpointByUnit,
    .MoveEndpointByRange = NativeRange_MoveEndpointByRange,
    .FindAttribute = NativeRange_FindAttribute,
    .FindText = NativeRange_FindText,
    .GetAttributeValue = NativeRange_GetAttributeValue,
    .GetBoundingRectangles = NativeRange_GetBoundingRectangles,
    .GetEnclosingElement = NativeRange_GetEnclosingElement,
    .Select = NativeRange_Select,
    .AddToSelection = NativeRange_AddToSelection,
    .RemoveFromSelection = NativeRange_RemoveFromSelection,
    .ScrollIntoView = NativeRange_ScrollIntoView,
    .GetChildren = NativeRange_GetChildren,
};

static ITextRangeProvider native_range_provider = {&native_range_vtbl};
static ITextRangeProvider native_range_second_provider = {&native_range_vtbl};
static ITextRangeProvider native_range_caret_provider = {&native_range_vtbl};

static HRESULT WINAPI NativeText_QueryInterface(ITextProvider2 *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ITextProvider) &&
            !(show_native_text2 && IsEqualIID(iid, &IID_ITextProvider2)))
        return E_NOINTERFACE;
    *out = iface;
    ITextProvider2_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI NativeText_AddRef(ITextProvider2 *iface)
{
    return 2;
}

static ULONG WINAPI NativeText_Release(ITextProvider2 *iface)
{
    return 1;
}

static HRESULT WINAPI NativeText_RangeFromPoint(ITextProvider2 *iface, struct UiaPoint point,
        ITextRangeProvider **out)
{
    native_text_operation = 2;
    native_text_point = point;
    *out = NULL;
    if (SUCCEEDED(native_text_status))
    {
        *out = &native_range_second_provider;
        ITextRangeProvider_AddRef(*out);
    }
    return native_text_status;
}

static HRESULT WINAPI NativeText_get_DocumentRange(ITextProvider2 *iface, ITextRangeProvider **out)
{
    native_text_operation = 3;
    *out = NULL;
    if (SUCCEEDED(native_text_status))
    {
        *out = &native_range_provider;
        ITextRangeProvider_AddRef(*out);
    }
    return native_text_status;
}

static HRESULT WINAPI NativeText_get_SupportedTextSelection(ITextProvider2 *iface,
        enum SupportedTextSelection *out)
{
    native_text_operation = 1;
    if (SUCCEEDED(native_text_status))
        *out = native_text_selection;
    return native_text_status;
}

static BOOL native_text_empty_arrays;
static BOOL native_text_child_seen;

static HRESULT native_text_build_array(BOOL visible, SAFEARRAY **out)
{
    LONG index = 0;
    SAFEARRAY *array;
    HRESULT hr;

    *out = NULL;
    if (FAILED(native_text_status) || native_text_empty_arrays)
        return native_text_status;
    array = SafeArrayCreateVector(VT_UNKNOWN, 0, 2);
    if (!array)
        return E_OUTOFMEMORY;
    hr = SafeArrayPutElement(array, &index, visible ? &native_range_second_provider : &native_range_provider);
    if (SUCCEEDED(hr))
    {
        index = 1;
        hr = SafeArrayPutElement(array, &index, visible ? &native_range_provider : &native_range_second_provider);
    }
    if (FAILED(hr))
    {
        SafeArrayDestroy(array);
        return hr;
    }
    *out = array;
    return native_text_status;
}

static HRESULT WINAPI NativeText_GetSelection(ITextProvider2 *iface, SAFEARRAY **out)
{
    native_text_operation = 4;
    return native_text_build_array(FALSE, out);
}

static HRESULT WINAPI NativeText_GetVisibleRanges(ITextProvider2 *iface, SAFEARRAY **out)
{
    native_text_operation = 5;
    return native_text_build_array(TRUE, out);
}

static HRESULT WINAPI NativeText_RangeFromChild(ITextProvider2 *iface, IRawElementProviderSimple *child,
        ITextRangeProvider **out)
{
    native_text_operation = 6;
    native_text_child_seen = child == &Child1.IRawElementProviderSimple_iface;
    *out = NULL;
    if (SUCCEEDED(native_text_status))
    {
        *out = &native_range_second_provider;
        ITextRangeProvider_AddRef(*out);
    }
    return native_text_status;
}

static BOOL native_caret_active, native_text_annotation_seen;

static HRESULT WINAPI NativeText_RangeFromAnnotation(ITextProvider2 *iface, IRawElementProviderSimple *annotation,
        ITextRangeProvider **out)
{
    native_text_annotation_seen = annotation == &Child2.IRawElementProviderSimple_iface;
    *out = NULL;
    if (SUCCEEDED(native_text_status))
    {
        *out = &native_range_second_provider;
        ITextRangeProvider_AddRef(*out);
    }
    return native_text_status;
}

static HRESULT WINAPI NativeText_GetCaretRange(ITextProvider2 *iface, BOOL *active, ITextRangeProvider **out)
{
    *active = native_caret_active;
    *out = NULL;
    if (SUCCEEDED(native_text_status))
    {
        *out = &native_range_caret_provider;
        ITextRangeProvider_AddRef(*out);
    }
    return native_text_status;
}

static ITextProvider2Vtbl native_text_vtbl =
{
    .QueryInterface = NativeText_QueryInterface,
    .AddRef = NativeText_AddRef,
    .Release = NativeText_Release,
    .GetSelection = NativeText_GetSelection,
    .GetVisibleRanges = NativeText_GetVisibleRanges,
    .RangeFromChild = NativeText_RangeFromChild,
    .RangeFromPoint = NativeText_RangeFromPoint,
    .get_DocumentRange = NativeText_get_DocumentRange,
    .get_SupportedTextSelection = NativeText_get_SupportedTextSelection,
    .RangeFromAnnotation = NativeText_RangeFromAnnotation,
    .GetCaretRange = NativeText_GetCaretRange,
};

static ITextProvider2 native_text_provider = {&native_text_vtbl};

static BOOL show_text_edit, text_edit_has_ranges;
static HRESULT text_edit_status;

static HRESULT WINAPI TextEdit_QueryInterface(ITextEditProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ITextProvider) &&
            !IsEqualIID(iid, &IID_ITextEditProvider))
        return E_NOINTERFACE;
    *out = iface;
    ITextEditProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI TextEdit_AddRef(ITextEditProvider *iface)
{
    return 2;
}

static ULONG WINAPI TextEdit_Release(ITextEditProvider *iface)
{
    return 1;
}

static HRESULT WINAPI TextEdit_GetSelection(ITextEditProvider *iface, SAFEARRAY **out)
{
    return NativeText_GetSelection(&native_text_provider, out);
}

static HRESULT WINAPI TextEdit_GetVisibleRanges(ITextEditProvider *iface, SAFEARRAY **out)
{
    return NativeText_GetVisibleRanges(&native_text_provider, out);
}

static HRESULT WINAPI TextEdit_RangeFromChild(ITextEditProvider *iface, IRawElementProviderSimple *child,
        ITextRangeProvider **out)
{
    return NativeText_RangeFromChild(&native_text_provider, child, out);
}

static HRESULT WINAPI TextEdit_RangeFromPoint(ITextEditProvider *iface, struct UiaPoint point,
        ITextRangeProvider **out)
{
    return NativeText_RangeFromPoint(&native_text_provider, point, out);
}

static HRESULT WINAPI TextEdit_get_DocumentRange(ITextEditProvider *iface, ITextRangeProvider **out)
{
    return NativeText_get_DocumentRange(&native_text_provider, out);
}

static HRESULT WINAPI TextEdit_get_SupportedTextSelection(ITextEditProvider *iface,
        enum SupportedTextSelection *out)
{
    return NativeText_get_SupportedTextSelection(&native_text_provider, out);
}

static HRESULT text_edit_get_range(ITextRangeProvider *range, ITextRangeProvider **out)
{
    *out = NULL;
    if (SUCCEEDED(text_edit_status) && text_edit_has_ranges)
    {
        *out = range;
        ITextRangeProvider_AddRef(range);
    }
    return text_edit_status;
}

static HRESULT WINAPI TextEdit_GetActiveComposition(ITextEditProvider *iface, ITextRangeProvider **out)
{
    return text_edit_get_range(&native_range_provider, out);
}

static HRESULT WINAPI TextEdit_GetConversionTarget(ITextEditProvider *iface, ITextRangeProvider **out)
{
    return text_edit_get_range(&native_range_second_provider, out);
}

static ITextEditProviderVtbl text_edit_vtbl =
{
    .QueryInterface = TextEdit_QueryInterface,
    .AddRef = TextEdit_AddRef,
    .Release = TextEdit_Release,
    .GetSelection = TextEdit_GetSelection,
    .GetVisibleRanges = TextEdit_GetVisibleRanges,
    .RangeFromChild = TextEdit_RangeFromChild,
    .RangeFromPoint = TextEdit_RangeFromPoint,
    .get_DocumentRange = TextEdit_get_DocumentRange,
    .get_SupportedTextSelection = TextEdit_get_SupportedTextSelection,
    .GetActiveComposition = TextEdit_GetActiveComposition,
    .GetConversionTarget = TextEdit_GetConversionTarget,
};

static ITextEditProvider text_edit_provider = {&text_edit_vtbl};

static BOOL show_text_child;
static HRESULT text_child_status;

static HRESULT WINAPI TextChild_QueryInterface(ITextChildProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ITextChildProvider))
        return E_NOINTERFACE;
    *out = iface;
    ITextChildProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI TextChild_AddRef(ITextChildProvider *iface)
{
    return 2;
}

static ULONG WINAPI TextChild_Release(ITextChildProvider *iface)
{
    return 1;
}

static HRESULT WINAPI TextChild_get_TextContainer(ITextChildProvider *iface, IRawElementProviderSimple **out)
{
    *out = NULL;
    if (text_child_status == S_OK)
    {
        *out = &Root.IRawElementProviderSimple_iface;
        IRawElementProviderSimple_AddRef(*out);
    }
    return text_child_status;
}

static HRESULT WINAPI TextChild_get_TextRange(ITextChildProvider *iface, ITextRangeProvider **out)
{
    *out = NULL;
    if (text_child_status == S_OK)
    {
        *out = &native_range_provider;
        ITextRangeProvider_AddRef(*out);
    }
    return text_child_status;
}

static ITextChildProviderVtbl text_child_vtbl =
{
    TextChild_QueryInterface, TextChild_AddRef, TextChild_Release,
    TextChild_get_TextContainer, TextChild_get_TextRange,
};

static ITextChildProvider text_child_provider = {&text_child_vtbl};

static BOOL show_synchronized_input;
static HRESULT synchronized_input_status;
static unsigned int synchronized_input_operation;
static enum SynchronizedInputType synchronized_input_type;

static HRESULT WINAPI SynchronizedInput_QueryInterface(ISynchronizedInputProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ISynchronizedInputProvider))
        return E_NOINTERFACE;
    *out = iface;
    ISynchronizedInputProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI SynchronizedInput_AddRef(ISynchronizedInputProvider *iface)
{
    return 2;
}

static ULONG WINAPI SynchronizedInput_Release(ISynchronizedInputProvider *iface)
{
    return 1;
}

static HRESULT WINAPI SynchronizedInput_StartListening(ISynchronizedInputProvider *iface,
        enum SynchronizedInputType type)
{
    synchronized_input_operation = 1;
    synchronized_input_type = type;
    return synchronized_input_status;
}

static HRESULT WINAPI SynchronizedInput_Cancel(ISynchronizedInputProvider *iface)
{
    synchronized_input_operation = 2;
    return synchronized_input_status;
}

static ISynchronizedInputProviderVtbl synchronized_input_vtbl =
{
    SynchronizedInput_QueryInterface, SynchronizedInput_AddRef, SynchronizedInput_Release,
    SynchronizedInput_StartListening, SynchronizedInput_Cancel,
};

static ISynchronizedInputProvider synchronized_input_provider = {&synchronized_input_vtbl};

static BOOL show_scroll_pattern;
static HRESULT scroll_status;
static unsigned int scroll_operation;
static double scroll_horizontal, scroll_vertical;

static HRESULT WINAPI TestScroll_QueryInterface(IScrollProvider *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IScrollProvider))
    {
        *out = iface;
        IScrollProvider_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI TestScroll_AddRef(IScrollProvider *iface)
{
    return 2;
}

static ULONG WINAPI TestScroll_Release(IScrollProvider *iface)
{
    return 1;
}

static HRESULT WINAPI TestScroll_Scroll(IScrollProvider *iface, enum ScrollAmount horizontal, enum ScrollAmount vertical)
{
    scroll_operation = 1;
    scroll_horizontal = horizontal;
    scroll_vertical = vertical;
    return scroll_status;
}

static HRESULT WINAPI TestScroll_SetScrollPercent(IScrollProvider *iface, double horizontal, double vertical)
{
    scroll_operation = 2;
    scroll_horizontal = horizontal;
    scroll_vertical = vertical;
    return scroll_status;
}

#define SCROLL_PROVIDER_GETTER(name, type, value) \
    static HRESULT WINAPI TestScroll_get_##name(IScrollProvider *iface, type *out) \
    { \
        *out = value; \
        return S_OK; \
    }

SCROLL_PROVIDER_GETTER(HorizontalScrollPercent, double, 42.25)
SCROLL_PROVIDER_GETTER(VerticalScrollPercent, double, -1.0)
SCROLL_PROVIDER_GETTER(HorizontalViewSize, double, 18.5)
SCROLL_PROVIDER_GETTER(VerticalViewSize, double, 100.0)
SCROLL_PROVIDER_GETTER(HorizontallyScrollable, BOOL, TRUE)
SCROLL_PROVIDER_GETTER(VerticallyScrollable, BOOL, FALSE)

#undef SCROLL_PROVIDER_GETTER

static IScrollProviderVtbl TestScrollVtbl =
{
    TestScroll_QueryInterface, TestScroll_AddRef, TestScroll_Release,
    TestScroll_Scroll, TestScroll_SetScrollPercent,
    TestScroll_get_HorizontalScrollPercent, TestScroll_get_VerticalScrollPercent,
    TestScroll_get_HorizontalViewSize, TestScroll_get_VerticalViewSize,
    TestScroll_get_HorizontallyScrollable, TestScroll_get_VerticallyScrollable,
};

static IScrollProvider test_scroll_provider = {&TestScrollVtbl};

static BOOL show_window_pattern;
static HRESULT window_pattern_status;
static unsigned int window_pattern_operation;
static int window_pattern_argument;
static BOOL window_pattern_idle, window_pattern_writes_idle;
static BOOL window_capabilities[4];
static enum WindowVisualState window_visual_state;
static enum WindowInteractionState window_interaction_state;

static HRESULT WINAPI TestWindow_QueryInterface(IWindowProvider *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IWindowProvider))
    {
        *out = iface;
        IWindowProvider_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI TestWindow_AddRef(IWindowProvider *iface)
{
    return 2;
}

static ULONG WINAPI TestWindow_Release(IWindowProvider *iface)
{
    return 1;
}

static HRESULT WINAPI TestWindow_SetVisualState(IWindowProvider *iface, enum WindowVisualState state)
{
    window_pattern_operation = 1;
    window_pattern_argument = state;
    return window_pattern_status;
}

static HRESULT WINAPI TestWindow_Close(IWindowProvider *iface)
{
    window_pattern_operation = 2;
    window_pattern_argument = 0;
    return window_pattern_status;
}

static HRESULT WINAPI TestWindow_WaitForInputIdle(IWindowProvider *iface, int milliseconds, BOOL *out)
{
    window_pattern_operation = 3;
    window_pattern_argument = milliseconds;
    if (out && (SUCCEEDED(window_pattern_status) || window_pattern_writes_idle))
        *out = window_pattern_idle;
    return window_pattern_status;
}

#define WINDOW_PROVIDER_GETTER(name, type, value) \
    static HRESULT WINAPI TestWindow_get_##name(IWindowProvider *iface, type *out) \
    { \
        if (SUCCEEDED(window_pattern_status)) \
            *out = value; \
        return window_pattern_status; \
    }

WINDOW_PROVIDER_GETTER(CanMaximize, BOOL, window_capabilities[0])
WINDOW_PROVIDER_GETTER(CanMinimize, BOOL, window_capabilities[1])
WINDOW_PROVIDER_GETTER(IsModal, BOOL, window_capabilities[2])
WINDOW_PROVIDER_GETTER(IsTopmost, BOOL, window_capabilities[3])
WINDOW_PROVIDER_GETTER(WindowVisualState, enum WindowVisualState, window_visual_state)
WINDOW_PROVIDER_GETTER(WindowInteractionState, enum WindowInteractionState, window_interaction_state)

#undef WINDOW_PROVIDER_GETTER

static IWindowProviderVtbl TestWindowVtbl =
{
    TestWindow_QueryInterface, TestWindow_AddRef, TestWindow_Release,
    TestWindow_SetVisualState, TestWindow_Close, TestWindow_WaitForInputIdle,
    TestWindow_get_CanMaximize, TestWindow_get_CanMinimize, TestWindow_get_IsModal,
    TestWindow_get_WindowVisualState, TestWindow_get_WindowInteractionState, TestWindow_get_IsTopmost,
};

static IWindowProvider test_window_provider = {&TestWindowVtbl};

static BOOL show_transform;
static HRESULT transform_status;
static BOOL transform_capabilities[3];
static unsigned int transform_operation;
static double transform_first, transform_second;

static HRESULT WINAPI Transform_QueryInterface(ITransformProvider *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_ITransformProvider))
    {
        *out = iface;
        ITransformProvider_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Transform_AddRef(ITransformProvider *iface)
{
    return 2;
}

static ULONG WINAPI Transform_Release(ITransformProvider *iface)
{
    return 1;
}

static HRESULT WINAPI Transform_Move(ITransformProvider *iface, double x, double y)
{
    transform_operation = 1;
    transform_first = x;
    transform_second = y;
    return transform_status;
}

static HRESULT WINAPI Transform_Resize(ITransformProvider *iface, double width, double height)
{
    transform_operation = 2;
    transform_first = width;
    transform_second = height;
    return transform_status;
}

static HRESULT WINAPI Transform_Rotate(ITransformProvider *iface, double degrees)
{
    transform_operation = 3;
    transform_first = degrees;
    transform_second = 0.0;
    return transform_status;
}

static HRESULT WINAPI Transform_get_CanMove(ITransformProvider *iface, BOOL *value)
{
    if (SUCCEEDED(transform_status))
        *value = transform_capabilities[0];
    return transform_status;
}

static HRESULT WINAPI Transform_get_CanResize(ITransformProvider *iface, BOOL *value)
{
    if (SUCCEEDED(transform_status))
        *value = transform_capabilities[1];
    return transform_status;
}

static HRESULT WINAPI Transform_get_CanRotate(ITransformProvider *iface, BOOL *value)
{
    if (SUCCEEDED(transform_status))
        *value = transform_capabilities[2];
    return transform_status;
}

static ITransformProviderVtbl TransformVtbl =
{
    Transform_QueryInterface, Transform_AddRef, Transform_Release,
    Transform_Move, Transform_Resize, Transform_Rotate,
    Transform_get_CanMove, Transform_get_CanResize, Transform_get_CanRotate,
};

static ITransformProvider Transform = {&TransformVtbl};

static BOOL show_dock;
static HRESULT dock_status;
static enum DockPosition dock_position, seen_dock_position;

static HRESULT WINAPI Dock_QueryInterface(IDockProvider *iface, REFIID riid, void **out)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDockProvider))
    {
        *out = iface;
        IDockProvider_AddRef(iface);
        return S_OK;
    }
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Dock_AddRef(IDockProvider *iface)
{
    return 2;
}

static ULONG WINAPI Dock_Release(IDockProvider *iface)
{
    return 1;
}

static HRESULT WINAPI Dock_SetDockPosition(IDockProvider *iface, enum DockPosition position)
{
    seen_dock_position = position;
    return dock_status;
}

static HRESULT WINAPI Dock_get_DockPosition(IDockProvider *iface, enum DockPosition *out)
{
    if (SUCCEEDED(dock_status))
        *out = dock_position;
    return dock_status;
}

static IDockProviderVtbl DockVtbl =
{
    Dock_QueryInterface, Dock_AddRef, Dock_Release, Dock_SetDockPosition, Dock_get_DockPosition,
};

static IDockProvider Dock = {&DockVtbl};

static BOOL show_named_spreadsheet, named_seen_null;
static HRESULT named_spreadsheet_status;
static WCHAR named_seen[32];
static unsigned int named_calls;

static HRESULT WINAPI NamedSpreadsheet_QueryInterface(ISpreadsheetProvider *iface, REFIID id, void **out)
{
    *out = NULL;
    if (!IsEqualIID(id, &IID_IUnknown) && !IsEqualIID(id, &IID_ISpreadsheetProvider))
        return E_NOINTERFACE;
    *out = iface;
    ISpreadsheetProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI NamedSpreadsheet_AddRef(ISpreadsheetProvider *iface)
{
    return 2;
}

static ULONG WINAPI NamedSpreadsheet_Release(ISpreadsheetProvider *iface)
{
    return 1;
}

static HRESULT WINAPI NamedSpreadsheet_GetItemByName(ISpreadsheetProvider *iface, LPCWSTR name,
        IRawElementProviderSimple **out)
{
    ++named_calls;
    named_seen_null = !name;
    lstrcpynW(named_seen, name ? name : L"", ARRAY_SIZE(named_seen));
    if (FAILED(named_spreadsheet_status))
        return named_spreadsheet_status;
    *out = NULL;
    if (name && !lstrcmpW(name, L"A1"))
        *out = &Child1.IRawElementProviderSimple_iface;
    else if (name && !lstrcmpW(name, L" Named Cell "))
        *out = &Child2.IRawElementProviderSimple_iface;
    if (*out)
        IRawElementProviderSimple_AddRef(*out);
    return named_spreadsheet_status;
}

static ISpreadsheetProviderVtbl NamedSpreadsheetVtbl = {
    NamedSpreadsheet_QueryInterface, NamedSpreadsheet_AddRef, NamedSpreadsheet_Release,
    NamedSpreadsheet_GetItemByName,
};
static ISpreadsheetProvider NamedSpreadsheet = {&NamedSpreadsheetVtbl};

static BOOL show_spreadsheet;
static HRESULT spreadsheet_status;
static unsigned int spreadsheet_revision;
static int spreadsheet_array_count;
static const WCHAR *spreadsheet_formula;

static HRESULT WINAPI Spreadsheet_QueryInterface(ISpreadsheetItemProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ISpreadsheetItemProvider))
        return E_NOINTERFACE;
    *out = iface;
    ISpreadsheetItemProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI Spreadsheet_AddRef(ISpreadsheetItemProvider *iface)
{
    return 2;
}

static ULONG WINAPI Spreadsheet_Release(ISpreadsheetItemProvider *iface)
{
    return 1;
}

static HRESULT WINAPI Spreadsheet_get_Formula(ISpreadsheetItemProvider *iface, BSTR *out)
{
    if (SUCCEEDED(spreadsheet_status))
        *out = SysAllocString(spreadsheet_formula);
    return spreadsheet_status;
}

static HRESULT WINAPI Spreadsheet_GetAnnotationObjects(ISpreadsheetItemProvider *iface, SAFEARRAY **out)
{
    IRawElementProviderSimple *objects[] = {
        &Child1.IRawElementProviderSimple_iface, &Child2.IRawElementProviderSimple_iface,
    };
    LONG i;

    if (FAILED(spreadsheet_status))
        return spreadsheet_status;
    *out = NULL;
    if (spreadsheet_array_count < 0)
        return spreadsheet_status;
    *out = SafeArrayCreateVectorEx(VT_UNKNOWN, 0, spreadsheet_array_count, (void *)&IID_IRawElementProviderSimple);
    if (!*out)
        return E_OUTOFMEMORY;
    for (i = 0; i < spreadsheet_array_count; ++i)
        SafeArrayPutElement(*out, &i, objects[(i + spreadsheet_revision) % ARRAY_SIZE(objects)]);
    return spreadsheet_status;
}

static HRESULT WINAPI Spreadsheet_GetAnnotationTypes(ISpreadsheetItemProvider *iface, SAFEARRAY **out)
{
    LONG ids[] = {AnnotationType_Comment, AnnotationType_FormulaError};
    LONG i;

    if (FAILED(spreadsheet_status))
        return spreadsheet_status;
    *out = NULL;
    if (spreadsheet_array_count < 0)
        return spreadsheet_status;
    *out = SafeArrayCreateVector(VT_I4, 0, spreadsheet_array_count);
    if (!*out)
        return E_OUTOFMEMORY;
    for (i = 0; i < spreadsheet_array_count; ++i)
        SafeArrayPutElement(*out, &i, ids + (i + spreadsheet_revision) % ARRAY_SIZE(ids));
    return spreadsheet_status;
}

static ISpreadsheetItemProviderVtbl SpreadsheetVtbl = {
    Spreadsheet_QueryInterface, Spreadsheet_AddRef, Spreadsheet_Release,
    Spreadsheet_get_Formula, Spreadsheet_GetAnnotationObjects, Spreadsheet_GetAnnotationTypes,
};
static ISpreadsheetItemProvider Spreadsheet = {&SpreadsheetVtbl};

static BOOL show_dragdrop;
static unsigned int dragdrop_revision;

#define DRAGDROP_PROVIDER_IDENTITY(type, name) \
static HRESULT WINAPI name##_QueryInterface(type *iface, REFIID iid, void **out) \
{ \
    *out = NULL; \
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_##type)) \
        return E_NOINTERFACE; \
    *out = iface; \
    return S_OK; \
} \
static ULONG WINAPI name##_AddRef(type *iface) \
{ \
    return 2; \
} \
static ULONG WINAPI name##_Release(type *iface) \
{ \
    return 1; \
}

DRAGDROP_PROVIDER_IDENTITY(IDragProvider, Drag)
DRAGDROP_PROVIDER_IDENTITY(IDropTargetProvider, DropTarget)

#undef DRAGDROP_PROVIDER_IDENTITY

static const WCHAR *drag_effects[][2] = {{L"Copy", L"Move"}, {L"Link", L"Copy"}};
static const WCHAR *target_effects[][2] = {{L"Accept", L"Reject"}, {L"Insert", L"Replace"}};

static HRESULT dragdrop_make_effects(const WCHAR *const *effects, SAFEARRAY **out)
{
    BSTR value;
    LONG i;
    HRESULT hr = S_OK;

    *out = SafeArrayCreateVector(VT_BSTR, 0, 2);
    if (!*out)
        return E_OUTOFMEMORY;
    for (i = 0; i < 2 && SUCCEEDED(hr); ++i)
    {
        value = SysAllocString(effects[i]);
        hr = value ? SafeArrayPutElement(*out, &i, value) : E_OUTOFMEMORY;
        SysFreeString(value);
    }
    if (FAILED(hr))
    {
        SafeArrayDestroy(*out);
        *out = NULL;
    }
    return hr;
}

static HRESULT WINAPI Drag_get_IsGrabbed(IDragProvider *iface, BOOL *out)
{
    *out = !dragdrop_revision;
    return S_OK;
}

static HRESULT WINAPI Drag_get_DropEffect(IDragProvider *iface, BSTR *out)
{
    *out = SysAllocString(drag_effects[dragdrop_revision][0]);
    return *out ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI Drag_get_DropEffects(IDragProvider *iface, SAFEARRAY **out)
{
    return dragdrop_make_effects(drag_effects[dragdrop_revision], out);
}

static HRESULT WINAPI Drag_GetGrabbedItems(IDragProvider *iface, SAFEARRAY **out)
{
    IRawElementProviderSimple *items[] = {
        &Child1.IRawElementProviderSimple_iface, &Child2.IRawElementProviderSimple_iface
    };
    LONG i;
    HRESULT hr = S_OK;

    *out = SafeArrayCreateVectorEx(VT_UNKNOWN, 0, 2 - dragdrop_revision, (void *)&IID_IRawElementProviderSimple);
    if (!*out)
        return E_OUTOFMEMORY;
    for (i = 0; i < 2 - dragdrop_revision && SUCCEEDED(hr); ++i)
        hr = SafeArrayPutElement(*out, &i, items[i + dragdrop_revision]);
    if (FAILED(hr))
    {
        SafeArrayDestroy(*out);
        *out = NULL;
    }
    return hr;
}

static HRESULT WINAPI DropTarget_get_DropTargetEffect(IDropTargetProvider *iface, BSTR *out)
{
    *out = SysAllocString(target_effects[dragdrop_revision][0]);
    return *out ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI DropTarget_get_DropTargetEffects(IDropTargetProvider *iface, SAFEARRAY **out)
{
    return dragdrop_make_effects(target_effects[dragdrop_revision], out);
}

static IDragProviderVtbl DragVtbl = {
    Drag_QueryInterface, Drag_AddRef, Drag_Release, Drag_get_IsGrabbed, Drag_get_DropEffect,
    Drag_get_DropEffects, Drag_GetGrabbedItems,
};
static IDragProvider Drag = {&DragVtbl};

static IDropTargetProviderVtbl DropTargetVtbl = {
    DropTarget_QueryInterface, DropTarget_AddRef, DropTarget_Release,
    DropTarget_get_DropTargetEffect, DropTarget_get_DropTargetEffects,
};
static IDropTargetProvider DropTarget = {&DropTargetVtbl};

static BOOL show_styles;
static int styles_revision;
static HRESULT styles_status;
static const WCHAR *styles_name, *styles_properties;

static HRESULT WINAPI Styles_QueryInterface(IStylesProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IStylesProvider))
        return E_NOINTERFACE;
    *out = iface;
    IStylesProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI Styles_AddRef(IStylesProvider *iface)
{
    return 2;
}

static ULONG WINAPI Styles_Release(IStylesProvider *iface)
{
    return 1;
}

#define STYLE_INT(name, val) \
    static HRESULT WINAPI Styles_get_##name(IStylesProvider *iface, int *out) \
    { \
        if (SUCCEEDED(styles_status)) \
            *out = (val) + styles_revision; \
        return styles_status; \
    }

STYLE_INT(StyleId, 70003)
STYLE_INT(FillColor, 0x112233)
STYLE_INT(FillPatternColor, 0x445566)

#undef STYLE_INT

#define STYLE_STRING(name, val) \
    static HRESULT WINAPI Styles_get_##name(IStylesProvider *iface, BSTR *out) \
    { \
        if (SUCCEEDED(styles_status)) \
            *out = SysAllocString(val); \
        return styles_status; \
    }

STYLE_STRING(StyleName, styles_name)
STYLE_STRING(FillPatternStyle, L"Diagonal")
STYLE_STRING(Shape, L"Rectangle")
STYLE_STRING(ExtendedProperties, styles_properties)

#undef STYLE_STRING

static IStylesProviderVtbl StylesVtbl =
{
    Styles_QueryInterface, Styles_AddRef, Styles_Release, Styles_get_StyleId, Styles_get_StyleName,
    Styles_get_FillColor, Styles_get_FillPatternStyle, Styles_get_Shape, Styles_get_FillPatternColor,
    Styles_get_ExtendedProperties,
};
static IStylesProvider Styles = {&StylesVtbl};

static BOOL show_annotation;
static HRESULT annotation_status;
static int annotation_type;
static const WCHAR *annotation_author;
static struct TestProvider *annotation_target;

static HRESULT WINAPI Annotation_QueryInterface(IAnnotationProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IAnnotationProvider))
        return E_NOINTERFACE;
    *out = iface;
    IAnnotationProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI Annotation_AddRef(IAnnotationProvider *iface)
{
    return 2;
}

static ULONG WINAPI Annotation_Release(IAnnotationProvider *iface)
{
    return 1;
}

static HRESULT WINAPI Annotation_get_Type(IAnnotationProvider *iface, int *out)
{
    if (SUCCEEDED(annotation_status))
        *out = annotation_type;
    return annotation_status;
}

static HRESULT annotation_string(const WCHAR *text, BSTR *out)
{
    if (FAILED(annotation_status))
        return annotation_status;
    *out = text ? SysAllocString(text) : NULL;
    return text && !*out ? E_OUTOFMEMORY : annotation_status;
}

static HRESULT WINAPI Annotation_get_TypeName(IAnnotationProvider *iface, BSTR *out)
{
    return annotation_string(L"Test annotation", out);
}

static HRESULT WINAPI Annotation_get_Author(IAnnotationProvider *iface, BSTR *out)
{
    return annotation_string(annotation_author, out);
}

static HRESULT WINAPI Annotation_get_DateTime(IAnnotationProvider *iface, BSTR *out)
{
    return annotation_string(L"2026-01-02T12:00:00Z", out);
}

static HRESULT WINAPI Annotation_get_Target(IAnnotationProvider *iface, IRawElementProviderSimple **out)
{
    if (FAILED(annotation_status))
        return annotation_status;
    *out = annotation_target ? &annotation_target->IRawElementProviderSimple_iface : NULL;
    if (*out)
        IRawElementProviderSimple_AddRef(*out);
    return annotation_status;
}

static IAnnotationProviderVtbl AnnotationVtbl =
{
    Annotation_QueryInterface, Annotation_AddRef, Annotation_Release,
    Annotation_get_Type, Annotation_get_TypeName, Annotation_get_Author, Annotation_get_DateTime,
    Annotation_get_Target,
};

static IAnnotationProvider Annotation = {&AnnotationVtbl};

static BOOL show_multiple_view, supply_views, supply_view_name;
static unsigned int supported_view_count;
static HRESULT view_status;
static int current_view, seen_view;

static HRESULT WINAPI View_QueryInterface(IMultipleViewProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IMultipleViewProvider))
        return E_NOINTERFACE;
    *out = iface;
    IMultipleViewProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI View_AddRef(IMultipleViewProvider *iface)
{
    return InterlockedIncrement(&poll_pattern_ref);
}

static ULONG WINAPI View_Release(IMultipleViewProvider *iface)
{
    return InterlockedDecrement(&poll_pattern_ref);
}

static HRESULT WINAPI View_GetViewName(IMultipleViewProvider *iface, int id, BSTR *out)
{
    *out = NULL;
    seen_view = id;
    if (SUCCEEDED(view_status) && supply_view_name)
    {
        if (!(*out = SysAllocString(L"Details")))
            return E_OUTOFMEMORY;
    }
    return view_status;
}

static HRESULT WINAPI View_SetCurrentView(IMultipleViewProvider *iface, int id)
{
    seen_view = id;
    return view_status;
}

static HRESULT WINAPI View_get_CurrentView(IMultipleViewProvider *iface, int *out)
{
    *out = current_view;
    return view_status;
}

static HRESULT WINAPI View_GetSupportedViews(IMultipleViewProvider *iface, SAFEARRAY **out)
{
    LONG index = -2, view = current_view;
    HRESULT hr = S_OK;

    *out = NULL;
    if (FAILED(view_status) || !supply_views)
        return view_status;
    if (!(*out = SafeArrayCreateVector(VT_I4, index, supported_view_count)))
        return E_OUTOFMEMORY;
    if (supported_view_count)
        hr = SafeArrayPutElement(*out, &index, &view);
    if (SUCCEEDED(hr) && supported_view_count > 1)
    {
        index++;
        view += 5;
        hr = SafeArrayPutElement(*out, &index, &view);
    }
    if (FAILED(hr))
    {
        SafeArrayDestroy(*out);
        *out = NULL;
        return hr;
    }
    return view_status;
}

static IMultipleViewProviderVtbl view_vtbl =
{
    View_QueryInterface, View_AddRef, View_Release, View_GetViewName, View_SetCurrentView,
    View_get_CurrentView, View_GetSupportedViews,
};
static IMultipleViewProvider view_provider = {&view_vtbl};

static HRESULT WINAPI Simple_GetPatternProvider(IRawElementProviderSimple *iface, PATTERNID pattern_id,
        IUnknown **ret_val)
{
    struct TestProvider *provider = impl_from_simple(iface);

    InterlockedIncrement(&poll_pattern_calls);
    queried_pattern = pattern_id;
    *ret_val = NULL;
    if (pattern_id == UIA_RangeValuePatternId && provider->support_range_value)
    {
        *ret_val = (IUnknown *)&range_value_provider;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_ScrollItemPatternId && provider->support_item_actions)
    {
        *ret_val = (IUnknown *)&scroll_item_provider;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_VirtualizedItemPatternId && provider->support_item_actions)
    {
        *ret_val = (IUnknown *)&virtual_item_provider;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_GridPatternId && provider->support_grid)
    {
        *ret_val = (IUnknown *)&grid_provider;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_GridItemPatternId && provider->support_grid_item)
    {
        *ret_val = (IUnknown *)&grid_item_provider;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_ScrollPatternId && show_scroll_pattern && provider == &Root)
    {
        *ret_val = (IUnknown *)&test_scroll_provider;
        IScrollProvider_AddRef(&test_scroll_provider);
    }
    if (pattern_id == UIA_WindowPatternId && show_window_pattern && provider == &Root)
    {
        *ret_val = (IUnknown *)&test_window_provider;
        IWindowProvider_AddRef(&test_window_provider);
    }
    if (pattern_id == UIA_TransformPatternId && show_transform && provider == &Root)
    {
        *ret_val = (IUnknown *)&Transform;
        ITransformProvider_AddRef(&Transform);
    }
    if (pattern_id == UIA_DockPatternId && show_dock && provider == &Root)
    {
        *ret_val = (IUnknown *)&Dock;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_DragPatternId && show_dragdrop && provider == &Root)
    {
        *ret_val = (IUnknown *)&Drag;
        IDragProvider_AddRef(&Drag);
        return S_OK;
    }
    if (pattern_id == UIA_DropTargetPatternId && show_dragdrop && provider == &Root)
    {
        *ret_val = (IUnknown *)&DropTarget;
        IDropTargetProvider_AddRef(&DropTarget);
        return S_OK;
    }
    if (pattern_id == UIA_SpreadsheetPatternId && show_named_spreadsheet && provider == &Root)
    {
        ISpreadsheetProvider_AddRef(&NamedSpreadsheet);
        *ret_val = (IUnknown *)&NamedSpreadsheet;
        return S_OK;
    }
    if (pattern_id == UIA_SpreadsheetItemPatternId && show_spreadsheet &&
            (provider == &Root || show_named_spreadsheet))
    {
        ISpreadsheetItemProvider_AddRef(&Spreadsheet);
        *ret_val = (IUnknown *)&Spreadsheet;
        return S_OK;
    }
    if (pattern_id == UIA_StylesPatternId && show_styles && provider == &Root)
    {
        IStylesProvider_AddRef(&Styles);
        *ret_val = (IUnknown *)&Styles;
        return S_OK;
    }
    if (pattern_id == UIA_AnnotationPatternId &&
            ((show_annotation && provider == &Root) || (show_native_text2 && provider == &Child2)))
    {
        IAnnotationProvider_AddRef(&Annotation);
        *ret_val = (IUnknown *)&Annotation;
        return S_OK;
    }
    if (pattern_id == UIA_MultipleViewPatternId && show_multiple_view && provider == &Root)
    {
        *ret_val = (IUnknown *)&view_provider;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_ItemContainerPatternId && show_item_container && provider == &Root)
    {
        *ret_val = (IUnknown *)&item_container_provider;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_TablePatternId && show_table && provider == &Root)
    {
        *ret_val = (IUnknown *)&table_provider;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_TableItemPatternId && show_table_item && provider == &Child1)
    {
        *ret_val = (IUnknown *)&table_item_provider;
        IUnknown_AddRef(*ret_val);
    }
    if ((pattern_id == UIA_TextPatternId && show_native_text && provider == &Root) ||
            ((pattern_id == UIA_TextPatternId || pattern_id == UIA_TextPattern2Id) &&
             show_native_text2 && provider == &Child1))
    {
        *ret_val = (IUnknown *)&native_text_provider;
        ITextProvider2_AddRef(&native_text_provider);
    }
    if (pattern_id == UIA_TextChildPatternId && show_text_child && provider == &Child1)
    {
        *ret_val = (IUnknown *)&text_child_provider;
        ITextChildProvider_AddRef(&text_child_provider);
    }
    if (pattern_id == UIA_TextEditPatternId && show_text_edit && provider == &Root)
    {
        *ret_val = (IUnknown *)&text_edit_provider;
        ITextEditProvider_AddRef(&text_edit_provider);
    }
    if (pattern_id == UIA_SynchronizedInputPatternId && show_synchronized_input && provider == &Root)
    {
        *ret_val = (IUnknown *)&synchronized_input_provider;
        ISynchronizedInputProvider_AddRef(&synchronized_input_provider);
    }
    if (pattern_id == UIA_SelectionItemPatternId && show_native_selection && provider == &Child1)
    {
        *ret_val = (IUnknown *)&native_selection_provider;
        ISelectionItemProvider_AddRef(&native_selection_provider);
    }
    if (show_selection_container && provider == &Root &&
            (pattern_id == UIA_SelectionPatternId || (show_selection2 && pattern_id == UIA_SelectionPattern2Id)))
    {
        *ret_val = (IUnknown *)&selection_container_provider;
        ISelectionProvider2_AddRef(&selection_container_provider);
    }
    if (pattern_id == UIA_ValuePatternId && provider->support_value)
    {
        if (FAILED(pattern_result))
            return pattern_result;
        *ret_val = (IUnknown *)&poll_value;
        IValueProvider_AddRef(&poll_value);
        return pattern_result;
    }
    if (pattern_id == UIA_InvokePatternId && provider->support_invoke)
    {
        if (wrong_pattern_interface)
            *ret_val = (IUnknown *)&poll_value;
        else
            *ret_val = (IUnknown *)&poll_invoke;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_TogglePatternId && provider->support_toggle)
    {
        *ret_val = (IUnknown *)&toggle_provider;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_ExpandCollapsePatternId && provider->support_expand_collapse)
    {
        *ret_val = (IUnknown *)&expand_collapse_provider;
        IUnknown_AddRef(*ret_val);
    }
    if (pattern_id == UIA_LegacyIAccessiblePatternId && provider->support_legacy)
    {
        *ret_val = (IUnknown *)&legacy_provider;
        IUnknown_AddRef(*ret_val);
    }
    return S_OK;
}

static const WCHAR *get_test_string(PROPERTYID prop_id)
{
    switch (prop_id)
    {
    case UIA_AcceleratorKeyPropertyId:
        return L"LiberNT AcceleratorKey";
    case UIA_AccessKeyPropertyId:
        return L"LiberNT AccessKey";
    case UIA_AutomationIdPropertyId:
        return L"LiberNT AutomationId";
    case UIA_ClassNamePropertyId:
        return L"LiberNT ClassName";
    case UIA_HelpTextPropertyId:
        return L"LiberNT HelpText";
    case UIA_ItemTypePropertyId:
        return L"LiberNT ItemType";
    case UIA_FrameworkIdPropertyId:
        return L"LiberNT FrameworkId";
    case UIA_ItemStatusPropertyId:
        return L"LiberNT ItemStatus";
    case UIA_FullDescriptionPropertyId:
        return L"LiberNT FullDescription";
    case UIA_AriaRolePropertyId:
        return L"heading";
    case UIA_AriaPropertiesPropertyId:
        return L"level=3";
    case UIA_LocalizedLandmarkTypePropertyId:
        return L"search tools";
    default:
        return NULL;
    }
}

static BOOL localize_test_control;
static int localized_test_type;
static const WCHAR *localized_test_label;

static HRESULT WINAPI Simple_GetPropertyValue(IRawElementProviderSimple *iface, PROPERTYID prop_id, VARIANT *ret_val)
{
    struct TestProvider *This = impl_from_simple(iface);

    const WCHAR *string = This->provide_strings ? get_test_string(prop_id) : NULL;

    InterlockedIncrement(&poll_property_calls);
    if (explicit_value_availability && prop_id == UIA_IsValuePatternAvailablePropertyId)
    {
        V_VT(ret_val) = VT_BOOL;
        V_BOOL(ret_val) = explicit_value_availability > 0 ? VARIANT_TRUE : VARIANT_FALSE;
        return S_OK;
    }

    VariantInit(ret_val);
    if (This->legacy_password && prop_id == UIA_IsPasswordPropertyId)
    {
        V_VT(ret_val) = VT_BOOL;
        V_BOOL(ret_val) = VARIANT_TRUE;
        return S_OK;
    }

    if (localize_test_control && prop_id == UIA_ControlTypePropertyId)
    {
        if (localized_test_type)
        {
            V_VT(ret_val) = VT_I4;
            V_I4(ret_val) = localized_test_type;
        }
        return S_OK;
    }
    if (localize_test_control && prop_id == UIA_LocalizedControlTypePropertyId)
        string = localized_test_label;
    if (string)
    {
        V_BSTR(ret_val) = SysAllocString(string);
        if (!V_BSTR(ret_val))
            return E_OUTOFMEMORY;
        V_VT(ret_val) = VT_BSTR;
        return S_OK;
    }
    if (This->provide_annotations && prop_id == UIA_AnnotationTypesPropertyId)
    {
        static const LONG ids[] = {AnnotationType_Comment, AnnotationType_SpellingError};
        SAFEARRAY *array = SafeArrayCreateVector(VT_I4, 0, ARRAY_SIZE(ids));
        HRESULT hr;
        LONG i;

        if (!array)
            return E_OUTOFMEMORY;
        for (i = 0; i < ARRAY_SIZE(ids); i++)
        {
            hr = SafeArrayPutElement(array, &i, (void *)&ids[i]);
            if (FAILED(hr))
            {
                SafeArrayDestroy(array);
                return hr;
            }
        }
        V_VT(ret_val) = VT_I4 | VT_ARRAY;
        V_ARRAY(ret_val) = array;
        return S_OK;
    }
    if (This->provide_structure)
    {
        int integer = 0;

        switch (prop_id)
        {
        case UIA_LiveSettingPropertyId: integer = Assertive; break;
        case UIA_PositionInSetPropertyId: integer = 3; break;
        case UIA_SizeOfSetPropertyId: integer = 6; break;
        case UIA_LevelPropertyId: integer = 2; break;
        case UIA_LandmarkTypePropertyId: integer = UIA_SearchLandmarkTypeId; break;
        case UIA_HeadingLevelPropertyId: integer = 80053; break;
        default: break;
        }
        if (integer)
        {
            V_VT(ret_val) = VT_I4;
            V_I4(ret_val) = integer;
            return S_OK;
        }
    }
    if (This->provide_relations || (This->provide_annotations && prop_id == UIA_AnnotationObjectsPropertyId))
    {
        if (prop_id == UIA_LabeledByPropertyId)
        {
            V_VT(ret_val) = VT_UNKNOWN;
            V_UNKNOWN(ret_val) = (IUnknown *)&Child1.IRawElementProviderSimple_iface;
            IUnknown_AddRef(V_UNKNOWN(ret_val));
            return S_OK;
        }
        if (prop_id == UIA_ControllerForPropertyId || prop_id == UIA_DescribedByPropertyId ||
                prop_id == UIA_FlowsToPropertyId || prop_id == UIA_FlowsFromPropertyId ||
                prop_id == UIA_AnnotationObjectsPropertyId)
        {
            SAFEARRAY *array = SafeArrayCreateVector(VT_UNKNOWN, 0, 2);
            LONG idx = 0;
            HRESULT hr;

            if (!array)
                return E_OUTOFMEMORY;
            hr = SafeArrayPutElement(array, &idx, &Child1.IRawElementProviderSimple_iface);
            if (SUCCEEDED(hr))
            {
                idx = 1;
                hr = SafeArrayPutElement(array, &idx, &Child2.IRawElementProviderSimple_iface);
            }
            if (FAILED(hr))
            {
                SafeArrayDestroy(array);
                return hr;
            }
            V_VT(ret_val) = VT_ARRAY | VT_UNKNOWN;
            V_ARRAY(ret_val) = array;
            return S_OK;
        }
    }
    if (This->provide_integers && (prop_id == UIA_CulturePropertyId || prop_id == UIA_OrientationPropertyId))
    {
        V_VT(ret_val) = VT_I4;
        V_I4(ret_val) = prop_id == UIA_CulturePropertyId ? 0x0411 : OrientationType_Vertical;
        return S_OK;
    }
    if (This->boolean_mode)
    {
        switch (prop_id)
        {
        case UIA_HasKeyboardFocusPropertyId:
        case UIA_IsKeyboardFocusablePropertyId:
        case UIA_IsEnabledPropertyId:
        case UIA_IsControlElementPropertyId:
        case UIA_IsContentElementPropertyId:
        case UIA_IsPasswordPropertyId:
        case UIA_IsOffscreenPropertyId:
        case UIA_IsRequiredForFormPropertyId:
        case UIA_IsDataValidForFormPropertyId:
        case UIA_OptimizeForVisualContentPropertyId:
        case UIA_IsPeripheralPropertyId:
        case UIA_IsDialogPropertyId:
            V_VT(ret_val) = VT_BOOL;
            V_BOOL(ret_val) = This->boolean_mode == 1 ? VARIANT_TRUE : VARIANT_FALSE;
            return S_OK;
        }
    }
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

static unsigned int clicked_count, clicked_id;
static HWND watched_trackbar;
static unsigned int trackbar_scroll_calls, trackbar_scroll_code;

static LRESULT WINAPI TestWndProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_GETOBJECT && (LONG)lparam == UiaRootObjectId)
        return UiaReturnRawElementProvider(hwnd, wparam, lparam, &Root.IRawElementProviderSimple_iface);

    if ((msg == WM_HSCROLL || msg == WM_VSCROLL) && (HWND)lparam == watched_trackbar)
    {
        trackbar_scroll_calls++;
        trackbar_scroll_code = LOWORD(wparam);
    }

    if (msg == WM_COMMAND && HIWORD(wparam) == BN_CLICKED && lparam)
    {
        clicked_count++;
        clicked_id = LOWORD(wparam);
    }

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

static void check_poll_result(IUIAutomation *uia, IUIAutomationElement *element, BOOL patterns,
        HRESULT expected_hr, LONG expected_count, const LONG *suffix, LONG suffix_count)
{
    SAFEARRAY *ids = NULL, *names = NULL;
    VARTYPE type;
    LONG lower, upper, index, id, previous_id = 0;
    HRESULT hr;

    InterlockedExchange(&poll_property_calls, 0);
    InterlockedExchange(&poll_pattern_calls, 0);
    if (patterns)
        hr = IUIAutomation_PollForPotentialSupportedPatterns(uia, element, &ids, &names);
    else
        hr = IUIAutomation_PollForPotentialSupportedProperties(uia, element, &ids, &names);

    ok(hr == expected_hr, "Poll returned %#lx, expected %#lx\n", hr, expected_hr);
    ok(poll_property_calls == 0, "Poll requested %ld property values\n", poll_property_calls);
    ok(poll_pattern_calls == (expected_hr == S_OK ? 36 : 0), "Poll queried %ld pattern providers\n",
            poll_pattern_calls);
    if (FAILED(expected_hr))
        ok(!ids && !names, "Poll returned arrays on failure: %p, %p\n", ids, names);
    else
        ok(ids && names, "Poll did not return both arrays: %p, %p\n", ids, names);

    if (ids && names)
    {
        ok(SafeArrayGetDim(ids) == 1 && SafeArrayGetDim(names) == 1, "Expected one-dimensional arrays\n");
        hr = SafeArrayGetVartype(ids, &type);
        ok(hr == S_OK && type == VT_I4, "ID array type is %u (%#lx)\n", type, hr);
        hr = SafeArrayGetVartype(names, &type);
        ok(hr == S_OK && type == VT_BSTR, "Name array type is %u (%#lx)\n", type, hr);
        hr = SafeArrayGetLBound(ids, 1, &lower);
        ok(hr == S_OK && lower == 0, "ID array lower bound is %ld (%#lx)\n", lower, hr);
        hr = SafeArrayGetUBound(ids, 1, &upper);
        ok(hr == S_OK && upper == expected_count - 1, "ID array upper bound is %ld (%#lx)\n", upper, hr);
        hr = SafeArrayGetLBound(names, 1, &lower);
        ok(hr == S_OK && lower == 0, "Name array lower bound is %ld (%#lx)\n", lower, hr);
        hr = SafeArrayGetUBound(names, 1, &upper);
        ok(hr == S_OK && upper == expected_count - 1, "Name array upper bound is %ld (%#lx)\n", upper, hr);

        for (index = 0; index < expected_count; index++)
        {
            BSTR name = NULL, expected_name = NULL;

            hr = SafeArrayGetElement(ids, &index, &id);
            ok(hr == S_OK, "Reading ID %ld returned %#lx\n", index, hr);
            if (FAILED(hr))
                break;
            if (index >= expected_count - suffix_count)
                ok(id == suffix[index - (expected_count - suffix_count)], "ID %ld was %ld\n", index, id);
            else
                ok(id > previous_id, "Generic ID %ld followed %ld\n", id, previous_id);
            previous_id = id;

            hr = SafeArrayGetElement(names, &index, &name);
            ok(hr == S_OK && name, "Reading name %ld returned %#lx, %p\n", index, hr, name);
            if (patterns)
                hr = IUIAutomation_GetPatternProgrammaticName(uia, id, &expected_name);
            else
                hr = IUIAutomation_GetPropertyProgrammaticName(uia, id, &expected_name);
            ok(hr == S_OK && expected_name, "Getting name for %ld returned %#lx, %p\n", id, hr, expected_name);
            ok(name && expected_name && !lstrcmpW(name, expected_name), "ID %ld has name %s, expected %s\n",
                    id, wine_dbgstr_w(name), wine_dbgstr_w(expected_name));
            SysFreeString(expected_name);
            SysFreeString(name);
        }
    }
    SafeArrayDestroy(names);
    SafeArrayDestroy(ids);
}

static void test_poll_supported(IUIAutomation *uia, HWND hwnd)
{
    static const LONG general_suffix[] = {UIA_HeadingLevelPropertyId, UIA_IsDialogPropertyId, 30175};
    static const LONG value_suffix[] = {30175, UIA_ValueValuePropertyId, UIA_ValueIsReadOnlyPropertyId};
    static const LONG value_pattern[] = {UIA_ValuePatternId};
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the element to poll returned %#lx, %p\n", hr, element);
    if (!element)
        return;

    check_poll_result(uia, element, TRUE, S_OK, 0, NULL, 0);
    check_poll_result(uia, element, FALSE, S_OK, 92, general_suffix, ARRAY_SIZE(general_suffix));

    Root.support_value = TRUE;
    check_poll_result(uia, element, TRUE, S_OK, 1, value_pattern, ARRAY_SIZE(value_pattern));
    check_poll_result(uia, element, FALSE, S_OK, 94, value_suffix, ARRAY_SIZE(value_suffix));
    ok(poll_pattern_ref == 1, "The value pattern retained %ld references\n", poll_pattern_ref);

    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (request)
    {
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        ok(hr == S_OK && cached, "Building the cache-only element returned %#lx, %p\n", hr, cached);
        if (cached)
        {
            check_poll_result(uia, cached, TRUE, E_POINTER, 0, NULL, 0);
            check_poll_result(uia, cached, FALSE, E_POINTER, 0, NULL, 0);
            IUIAutomationElement_Release(cached);
        }
        IUIAutomationCacheRequest_Release(request);
    }
    IUIAutomationElement_Release(element);
}

static void check_pattern_availability(IUIAutomationElement *element, PROPERTYID property, PATTERNID pattern,
        BOOL cached, BOOL ignore_default, BOOL supported, IUnknown *not_supported)
{
    VARIANT value;
    HRESULT hr;

    VariantInit(&value);
    InterlockedExchange(&poll_property_calls, 0);
    InterlockedExchange(&poll_pattern_calls, 0);
    queried_pattern = 0;
    if (cached)
        hr = IUIAutomationElement_GetCachedPropertyValueEx(element, property, ignore_default, &value);
    else
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, property, ignore_default, &value);
    ok(hr == S_OK, "Reading availability for %d returned %#lx\n", property, hr);
    ok(!poll_property_calls, "Availability queried the raw property %ld times\n", poll_property_calls);
    ok(poll_pattern_calls == !cached, "Availability queried %ld pattern providers\n", poll_pattern_calls);
    ok(!poll_pattern_calls || queried_pattern == pattern, "Requested pattern %d, expected %d\n",
            queried_pattern, pattern);
    if (!supported && ignore_default)
        ok(V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value) == not_supported,
                "Availability for %d did not return the reserved value, type %u\n", property, V_VT(&value));
    else
        ok(V_VT(&value) == VT_BOOL && V_BOOL(&value) == (supported ? VARIANT_TRUE : VARIANT_FALSE),
                "Availability for %d returned type %u and value %d\n", property, V_VT(&value),
                V_VT(&value) == VT_BOOL ? V_BOOL(&value) : 0);
    VariantClear(&value);
}

static void test_pattern_availability(IUIAutomation *uia, HWND hwnd)
{
    static const struct
    {
        BOOL provided;
        HRESULT result;
        int raw_value;
        BOOL available;
    } cases[] =
    {
        {FALSE, S_OK, 0, FALSE},
        {TRUE, S_OK, 0, TRUE},
        {TRUE, S_FALSE, 0, TRUE},
        {TRUE, E_ACCESSDENIED, 0, FALSE},
        {FALSE, S_OK, 1, FALSE},
        {TRUE, S_OK, -1, TRUE},
    };
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request;
    IUnknown *not_supported = NULL;
    unsigned int i;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the element to query returned %#lx, %p\n", hr, element);
    if (!element)
        return;
    hr = IUIAutomation_get_ReservedNotSupportedValue(uia, &not_supported);
    ok(hr == S_OK && not_supported, "Getting the reserved value returned %#lx, %p\n", hr, not_supported);

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        Root.support_value = cases[i].provided;
        pattern_result = cases[i].result;
        explicit_value_availability = cases[i].raw_value;
        check_pattern_availability(element, UIA_IsValuePatternAvailablePropertyId, UIA_ValuePatternId,
                FALSE, FALSE, cases[i].available, not_supported);
        check_pattern_availability(element, UIA_IsValuePatternAvailablePropertyId, UIA_ValuePatternId,
                FALSE, TRUE, cases[i].available, not_supported);
    }

    Root.support_invoke = TRUE;
    wrong_pattern_interface = TRUE;
    check_pattern_availability(element, UIA_IsInvokePatternAvailablePropertyId, UIA_InvokePatternId,
            FALSE, TRUE, FALSE, not_supported);
    wrong_pattern_interface = FALSE;
    check_pattern_availability(element, UIA_IsInvokePatternAvailablePropertyId, UIA_InvokePatternId,
            FALSE, TRUE, TRUE, not_supported);

    explicit_value_availability = 0;
    pattern_result = S_OK;
    Root.support_invoke = FALSE;
    Root.support_value = TRUE;
    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (request)
    {
        hr = IUIAutomationCacheRequest_AddProperty(request, UIA_IsValuePatternAvailablePropertyId);
        ok(hr == S_OK, "Adding value availability to the cache returned %#lx\n", hr);
        hr = IUIAutomationCacheRequest_AddProperty(request, UIA_IsInvokePatternAvailablePropertyId);
        ok(hr == S_OK, "Adding invoke availability to the cache returned %#lx\n", hr);
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        ok(hr == S_OK && cached, "Caching availability returned %#lx, %p\n", hr, cached);
        if (cached)
        {
            Root.support_invoke = TRUE;
            Root.support_value = FALSE;
            check_pattern_availability(cached, UIA_IsValuePatternAvailablePropertyId, UIA_ValuePatternId,
                    TRUE, TRUE, TRUE, not_supported);
            check_pattern_availability(cached, UIA_IsInvokePatternAvailablePropertyId, UIA_InvokePatternId,
                    TRUE, TRUE, FALSE, not_supported);
            check_pattern_availability(element, UIA_IsValuePatternAvailablePropertyId, UIA_ValuePatternId,
                    FALSE, TRUE, FALSE, not_supported);
            check_pattern_availability(element, UIA_IsInvokePatternAvailablePropertyId, UIA_InvokePatternId,
                    FALSE, TRUE, TRUE, not_supported);
            IUIAutomationElement_Release(cached);
        }
        IUIAutomationCacheRequest_Release(request);
    }
    ok(poll_pattern_ref == 1, "Pattern providers retained %ld references\n", poll_pattern_ref);
    if (not_supported)
        IUnknown_Release(not_supported);
    IUIAutomationElement_Release(element);
}

static SAFEARRAY *rectangle_array(LONG lower, const double *parts, ULONG count)
{
    SAFEARRAY *array = SafeArrayCreateVector(VT_R8, lower, count);
    ULONG i;

    if (!array)
        return NULL;
    for (i = 0; i < count; i++, lower++)
        if (FAILED(SafeArrayPutElement(array, &lower, (void *)&parts[i])))
        {
            SafeArrayDestroy(array);
            return NULL;
        }
    return array;
}

static void test_rectangles(IUIAutomation *uia)
{
    static const struct
    {
        RECT rect;
        double values[4];
    } cases[] =
    {
        {{-17, 6, 20, 54}, {-17, 6, 37, 48}},
        {{192, -21, 192, -21}, {192, -21, 0, 0}},
        {{11, 12, -20, 5}, {11, 12, -31, -7}},
        {{-1800000000, -1700000000, 1800000000, 1700000000},
                {-1800000000, -1700000000, -694967296, -894967296}},
    };
    static const double parts[] = {12.75, -10.9, 5.75, 4.8, -44.4, 3.5, -5.4, 9.6};
    static const RECT expected[] = {{12, -10, 18, -6}, {-44, 3, -49, 13}};
    static const LONG offsets[] = {0, -3, 7};
    SAFEARRAY *array;
    VARIANT value;
    HRESULT hr;
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        LONG lower = -1, upper = -1, j;

        VariantInit(&value);
        hr = IUIAutomation_RectToVariant(uia, cases[i].rect, &value);
        ok(hr == S_OK && V_VT(&value) == (VT_R8 | VT_ARRAY), "Encoding rectangle %u returned %#lx and type %u\n",
                i, hr, V_VT(&value));
        if (SUCCEEDED(hr) && V_VT(&value) == (VT_R8 | VT_ARRAY) && V_ARRAY(&value))
        {
            hr = SafeArrayGetLBound(V_ARRAY(&value), 1, &lower);
            ok(hr == S_OK && lower == 0, "Encoded rectangle %u has lower bound %ld (%#lx)\n", i, lower, hr);
            hr = SafeArrayGetUBound(V_ARRAY(&value), 1, &upper);
            ok(hr == S_OK && upper == 3, "Encoded rectangle %u has upper bound %ld (%#lx)\n", i, upper, hr);
            for (j = 0; j < 4; j++)
            {
                double part = 0;

                hr = SafeArrayGetElement(V_ARRAY(&value), &j, &part);
                ok(hr == S_OK && part == cases[i].values[j], "Rectangle %u part %ld was %g (%#lx), expected %g\n",
                        i, j, part, hr, cases[i].values[j]);
            }
        }
        VariantClear(&value);
    }

    for (i = 0; i < ARRAY_SIZE(offsets); i++)
    {
        RECT decoded = {0}, *rectangles = NULL;
        int count = 0;

        array = rectangle_array(offsets[i], parts, 4);
        ok(array != NULL, "Could not create a rectangle array\n");
        if (array)
        {
            V_VT(&value) = VT_R8 | VT_ARRAY;
            V_ARRAY(&value) = array;
            hr = IUIAutomation_VariantToRect(uia, value, &decoded);
            ok(hr == S_OK, "Decoding a rectangle with offset %ld returned %#lx\n", offsets[i], hr);
            ok(EqualRect(&decoded, &expected[0]), "Decoded rectangle was (%ld,%ld)-(%ld,%ld)\n",
                    decoded.left, decoded.top, decoded.right, decoded.bottom);
            VariantClear(&value);
        }

        array = rectangle_array(offsets[i], parts, ARRAY_SIZE(parts));
        ok(array != NULL, "Could not create an array of rectangles\n");
        if (array)
        {
            hr = IUIAutomation_SafeArrayToRectNativeArray(uia, array, &rectangles, &count);
            ok(hr == S_OK && rectangles && count == ARRAY_SIZE(expected),
                    "Decoding rectangular data with offset %ld returned %#lx, %d, %p\n",
                    offsets[i], hr, count, rectangles);
            if (SUCCEEDED(hr) && rectangles && count == ARRAY_SIZE(expected))
            {
                ok(EqualRect(&rectangles[0], &expected[0]), "Wrong first rectangle for offset %ld\n", offsets[i]);
                ok(EqualRect(&rectangles[1], &expected[1]), "Wrong second rectangle for offset %ld\n", offsets[i]);
            }
            CoTaskMemFree(rectangles);
            SafeArrayDestroy(array);
        }
    }
}

static HRESULT set_test_value(IUIAutomationValuePattern *pattern, const WCHAR *value)
{
    BSTR text = SysAllocString(value);
    HRESULT hr;

    if (!text)
        return E_OUTOFMEMORY;
    hr = IUIAutomationValuePattern_SetValue(pattern, text);
    SysFreeString(text);
    return hr;
}

static void test_value_pattern(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationValuePattern *pattern = NULL, *cached_pattern = NULL;
    IUIAutomationCacheRequest *request;
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUnknown *object = NULL;
    BOOL read_only = TRUE;
    BSTR text = NULL;
    VARIANT value;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the value element returned %#lx, %p\n", hr, element);
    if (!element)
        return;

    hr = IUIAutomationElement_GetCurrentPattern(element, UIA_ValuePatternId, &object);
    ok(hr == S_OK && !object, "Getting the absent Value pattern returned %#lx, %p\n", hr, object);
    if (object)
        IUnknown_Release(object);
    object = NULL;

    Root.support_value = TRUE;
    test_native_value = TRUE;
    native_value_read_only = FALSE;
    native_value_status = S_OK;
    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_ValuePatternId,
            &IID_IUIAutomationValuePattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting the Value pattern returned %#lx, %p\n", hr, pattern);
    if (pattern)
    {
        hr = IUIAutomationValuePattern_get_CurrentValue(pattern, &text);
        ok(hr == S_OK && text && !lstrcmpW(text, L"diagnostic value"),
                "CurrentValue returned %#lx, %s\n", hr, wine_dbgstr_w(text));
        SysFreeString(text);
        text = NULL;

        read_only = TRUE;
        hr = IUIAutomationValuePattern_get_CurrentIsReadOnly(pattern, &read_only);
        ok(hr == S_OK && !read_only, "CurrentIsReadOnly returned %#lx, %d\n", hr, read_only);

        native_value_calls = 0;
        memset(native_value_text, 0, sizeof(native_value_text));
        hr = set_test_value(pattern, L"pattern value");
        ok(hr == S_OK && native_value_calls == 1 && !lstrcmpW(native_value_text, L"pattern value"),
                "SetValue returned %#lx, calls %u, text %s\n", hr, native_value_calls,
                wine_dbgstr_w(native_value_text));

        hr = IUIAutomationValuePattern_get_CurrentValue(pattern, NULL);
        ok(hr == E_POINTER, "Null CurrentValue output returned %#lx\n", hr);
        hr = IUIAutomationValuePattern_get_CurrentIsReadOnly(pattern, NULL);
        ok(hr == E_POINTER, "Null CurrentIsReadOnly output returned %#lx\n", hr);
    }

    VariantInit(&value);
    hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_ValueValuePropertyId, TRUE, &value);
    ok(hr == S_OK && V_VT(&value) == VT_BSTR && V_BSTR(&value) &&
            !lstrcmpW(V_BSTR(&value), L"diagnostic value"),
            "Current Value property returned %#lx, type %u, %s\n", hr, V_VT(&value),
            V_VT(&value) == VT_BSTR ? wine_dbgstr_w(V_BSTR(&value)) : "(not a string)");
    VariantClear(&value);

    VariantInit(&value);
    hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_ValueIsReadOnlyPropertyId, TRUE, &value);
    ok(hr == S_OK && V_VT(&value) == VT_BOOL && V_BOOL(&value) == VARIANT_FALSE,
            "Current Value read-only property returned %#lx, type %u, value %d\n", hr, V_VT(&value),
            V_VT(&value) == VT_BOOL ? V_BOOL(&value) : 0);
    VariantClear(&value);

    if (pattern)
    {
        request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
        ok(request != NULL, "Could not create the value cache request\n");
        if (request)
        {
            hr = IUIAutomationCacheRequest_AddPattern(request, UIA_ValuePatternId);
            ok(hr == S_OK, "Requesting Value returned %#lx\n", hr);
            hr = IUIAutomationCacheRequest_AddProperty(request, UIA_ValueValuePropertyId);
            ok(hr == S_OK, "Requesting Value.Value returned %#lx\n", hr);
            hr = IUIAutomationCacheRequest_AddProperty(request, UIA_ValueIsReadOnlyPropertyId);
            ok(hr == S_OK, "Requesting Value.IsReadOnly returned %#lx\n", hr);

            cached = NULL;
            hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
            IUIAutomationCacheRequest_Release(request);
            ok(hr == S_OK && cached, "Building the value cache returned %#lx, %p\n", hr, cached);
        }
        if (cached)
        {
            native_value_read_only = TRUE;
            hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_ValuePatternId,
                    &IID_IUIAutomationValuePattern, (void **)&cached_pattern);
            ok(hr == S_OK && cached_pattern, "Getting the cached Value pattern returned %#lx, %p\n",
                    hr, cached_pattern);
            if (cached_pattern)
            {
                hr = IUIAutomationValuePattern_get_CachedValue(cached_pattern, &text);
                ok(hr == S_OK && text && !lstrcmpW(text, L"diagnostic value"),
                        "CachedValue returned %#lx, %s\n", hr, wine_dbgstr_w(text));
                SysFreeString(text);
                text = NULL;

                read_only = TRUE;
                hr = IUIAutomationValuePattern_get_CachedIsReadOnly(cached_pattern, &read_only);
                ok(hr == S_OK && !read_only, "CachedIsReadOnly returned %#lx, %d\n", hr, read_only);

                read_only = FALSE;
                hr = IUIAutomationValuePattern_get_CurrentIsReadOnly(cached_pattern, &read_only);
                ok(hr == S_OK && read_only, "Live read-only state through the cached pattern returned %#lx, %d\n",
                        hr, read_only);

                IUIAutomationValuePattern_Release(cached_pattern);
            }
            IUIAutomationElement_Release(cached);
        }
    }

    if (pattern)
    {
        Root.support_value = FALSE;
        hr = IUIAutomationValuePattern_get_CurrentValue(pattern, &text);
        ok(hr == S_OK && text && !text[0], "Value after the pattern disappeared returned %#lx, %s\n",
                hr, wine_dbgstr_w(text));
        SysFreeString(text);
        text = NULL;

        read_only = FALSE;
        hr = IUIAutomationValuePattern_get_CurrentIsReadOnly(pattern, &read_only);
        ok(hr == S_OK && read_only, "IsReadOnly after the pattern disappeared returned %#lx, %d\n", hr, read_only);

        native_value_calls = 0;
        hr = set_test_value(pattern, L"ignored value");
        ok(hr == UIA_E_INVALIDOPERATION && !native_value_calls,
                "SetValue after the pattern disappeared returned %#lx, calls %u\n", hr, native_value_calls);
        Root.support_value = TRUE;
        IUIAutomationValuePattern_Release(pattern);
    }

    native_value_read_only = FALSE;
    native_value_status = S_OK;
    test_native_value = FALSE;
    Root.support_value = FALSE;
    IUIAutomationElement_Release(element);
}

static void test_native_edit_value(IUIAutomation *uia, HWND parent)
{
    static const struct
    {
        DWORD style;
        HRESULT get_hr;
        HRESULT set_hr;
        BOOL read_only;
        const WCHAR *value;
        const WCHAR *text_after_set;
    } cases[] =
    {
        {0, S_OK, S_OK, FALSE, L"Initial", L"changed text"},
        {ES_MULTILINE, S_OK, S_OK, FALSE, L"Initial", L"changed text"},
        {ES_READONLY, S_OK, UIA_E_INVALIDOPERATION, TRUE, L"Initial", L"Initial"},
        {WS_DISABLED, S_OK, UIA_E_ELEMENTNOTENABLED, FALSE, L"Initial", L"Initial"},
        {ES_PASSWORD, S_OK, S_OK, FALSE, L"", L"changed text"},
    };
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        IUIAutomationValuePattern *pattern = NULL;
        IUIAutomationElement *element = NULL;
        WCHAR window_text[64];
        BOOL read_only = FALSE;
        BSTR text = NULL;
        VARIANT value;
        HRESULT hr;
        HWND edit;

        winetest_push_context("edit value case %u", i);
        edit = CreateWindowW(L"Edit", L"Initial", WS_CHILD | WS_VISIBLE | cases[i].style, 0, 0, 100, 24,
                parent, NULL, GetModuleHandleW(NULL), NULL);
        ok(edit != NULL, "Could not create the edit control\n");
        if (!edit)
        {
            winetest_pop_context();
            continue;
        }

        hr = IUIAutomation_ElementFromHandle(uia, edit, &element);
        ok(hr == S_OK && element, "Getting the edit element returned %#lx, %p\n", hr, element);
        if (!element)
            goto next;

        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_IsValuePatternAvailablePropertyId,
                TRUE, &value);
        ok(hr == S_OK && V_VT(&value) == VT_BOOL && V_BOOL(&value) == VARIANT_TRUE,
                "Edit Value availability returned %#lx, type %u, value %d\n", hr, V_VT(&value),
                V_VT(&value) == VT_BOOL ? V_BOOL(&value) : 0);
        VariantClear(&value);

        hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_ValuePatternId,
                &IID_IUIAutomationValuePattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Getting the edit Value pattern returned %#lx, %p\n", hr, pattern);
        if (!pattern)
            goto next;

        hr = IUIAutomationValuePattern_get_CurrentValue(pattern, &text);
        ok(hr == cases[i].get_hr, "Edit CurrentValue returned %#lx, expected %#lx\n", hr, cases[i].get_hr);
        if (hr == S_OK)
            ok(text && !lstrcmpW(text, cases[i].value), "Edit CurrentValue returned %s, expected %s\n",
                    wine_dbgstr_w(text), wine_dbgstr_w(cases[i].value));
        SysFreeString(text);
        text = NULL;

        read_only = !cases[i].read_only;
        hr = IUIAutomationValuePattern_get_CurrentIsReadOnly(pattern, &read_only);
        ok(hr == S_OK && read_only == cases[i].read_only, "Edit IsReadOnly returned %#lx, %d, expected %d\n",
                hr, read_only, cases[i].read_only);

        hr = set_test_value(pattern, L"changed text");
        ok(hr == cases[i].set_hr, "Edit SetValue returned %#lx, expected %#lx\n", hr, cases[i].set_hr);
        memset(window_text, 0, sizeof(window_text));
        GetWindowTextW(edit, window_text, ARRAY_SIZE(window_text));
        ok(!lstrcmpW(window_text, cases[i].text_after_set), "Edit text after SetValue is %s, expected %s\n",
                wine_dbgstr_w(window_text), wine_dbgstr_w(cases[i].text_after_set));

        DestroyWindow(edit);

        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_IsValuePatternAvailablePropertyId,
                TRUE, &value);
        ok(hr == S_OK && V_VT(&value) == VT_BOOL && V_BOOL(&value) == VARIANT_TRUE,
                "Destroyed edit Value availability returned %#lx, type %u, value %d\n", hr, V_VT(&value),
                V_VT(&value) == VT_BOOL ? V_BOOL(&value) : 0);
        VariantClear(&value);

        hr = IUIAutomationValuePattern_get_CurrentValue(pattern, &text);
        ok(hr == S_OK && !text, "Destroyed edit CurrentValue returned %#lx, %s\n",
                hr, wine_dbgstr_w(text));
        SysFreeString(text);
        text = NULL;

        read_only = TRUE;
        hr = IUIAutomationValuePattern_get_CurrentIsReadOnly(pattern, &read_only);
        ok(hr == S_OK && !read_only, "Destroyed edit IsReadOnly returned %#lx, %d\n", hr, read_only);

        hr = set_test_value(pattern, L"ignored text");
        ok(hr == UIA_E_ELEMENTNOTENABLED, "Destroyed edit SetValue returned %#lx\n", hr);

        IUIAutomationValuePattern_Release(pattern);
        pattern = NULL;
        edit = NULL;

next:
        if (pattern)
            IUIAutomationValuePattern_Release(pattern);
        if (element)
            IUIAutomationElement_Release(element);
        if (edit)
            DestroyWindow(edit);
        winetest_pop_context();
    }
}

static void test_provider_invoke(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT results[] = { S_OK, S_FALSE, E_NOTIMPL, E_ACCESSDENIED, UIA_E_ELEMENTNOTENABLED };
    IUIAutomationInvokePattern *pattern = NULL;
    IUIAutomationElement *element = NULL;
    IUnknown *object = NULL;
    unsigned int i;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the raw element returned %#lx, %p\n", hr, element);
    if (!element)
        return;

    hr = IUIAutomationElement_GetCurrentPattern(element, UIA_InvokePatternId, &object);
    ok(hr == S_OK && !object, "Getting the absent Invoke pattern returned %#lx, %p\n", hr, object);
    if (object)
        IUnknown_Release(object);
    object = NULL;

    Root.support_invoke = TRUE;
    hr = IUIAutomationElement_GetCurrentPattern(element, UIA_InvokePatternId, &object);
    ok(hr == S_OK && object, "Getting the Invoke pattern returned %#lx, %p\n", hr, object);
    if (object)
    {
        hr = IUnknown_QueryInterface(object, &IID_IUIAutomationInvokePattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Querying for IUIAutomationInvokePattern returned %#lx, %p\n", hr, pattern);
        if (pattern)
            IUIAutomationInvokePattern_Release(pattern);
        IUnknown_Release(object);
        object = NULL;
        pattern = NULL;
    }

    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_InvokePatternId, &IID_IValueProvider, (void **)&object);
    ok(hr == E_NOINTERFACE && !object, "Getting the wrong Invoke interface returned %#lx, %p\n", hr, object);
    if (object)
        IUnknown_Release(object);

    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_InvokePatternId,
            &IID_IUIAutomationInvokePattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting the typed Invoke pattern returned %#lx, %p\n", hr, pattern);
    IUIAutomationElement_Release(element);
    if (pattern)
    {
        for (i = 0; i < ARRAY_SIZE(results); i++)
        {
            HRESULT expected = SUCCEEDED(results[i]) ? S_OK : results[i];

            invoke_result = results[i];
            InterlockedExchange(&invoke_calls, 0);
            hr = IUIAutomationInvokePattern_Invoke(pattern);
            ok(hr == expected, "Provider result %#lx returned %#lx, expected %#lx\n", results[i], hr, expected);
            ok(invoke_calls == 1, "The Invoke provider was called %ld times\n", invoke_calls);
        }
        IUIAutomationInvokePattern_Release(pattern);
    }
    invoke_result = S_OK;
    Root.support_invoke = FALSE;
}

static void wait_for_button_clicks(unsigned int count)
{
    DWORD timeout = GetTickCount() + 3000;
    MSG msg;

    do
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
        if (clicked_count >= count)
            break;
        MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
    }
    while ((LONG)(GetTickCount() - timeout) < 0);
}

static void test_native_invoke(IUIAutomation *uia, HWND hwnd)
{
    static const struct
    {
        DWORD style;
        BOOL supported;
        unsigned int clicks;
    } cases[] =
    {
        {BS_PUSHBUTTON, TRUE, 1},
        {BS_DEFPUSHBUTTON, TRUE, 1},
        {BS_AUTOCHECKBOX, TRUE, 1},
        {BS_AUTORADIOBUTTON, TRUE, 2},
        {BS_GROUPBOX, FALSE, 0},
        {BS_PUSHBUTTON | WS_DISABLED, TRUE, 0},
        {BS_CHECKBOX, TRUE, 1},
        {BS_RADIOBUTTON, TRUE, 2},
        {BS_3STATE, TRUE, 1},
        {BS_AUTO3STATE, TRUE, 1},
        {BS_USERBUTTON, TRUE, 1},
        {BS_OWNERDRAW, TRUE, 1},
        {BS_SPLITBUTTON, TRUE, 1},
        {BS_DEFSPLITBUTTON, TRUE, 1},
        {BS_COMMANDLINK, TRUE, 1},
        {BS_DEFCOMMANDLINK, TRUE, 1},
        {BS_AUTOCHECKBOX | BS_PUSHLIKE, TRUE, 1},
        {BS_PUSHBOX, TRUE, 1},
    };
    unsigned int i;

    ShowWindow(hwnd, SW_SHOW);
    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        IRawElementProviderSimple *host = NULL;
        IUIAutomationInvokePattern *pattern = NULL;
        IUIAutomationElement *element = NULL;
        DWORD style = cases[i].style;
        IUnknown *provider = NULL;
        HWND button;
        VARIANT available;
        HRESULT hr, expected;

        button = CreateWindowW(L"Button", L"Control", WS_CHILD | WS_VISIBLE | style,
                0, 0, 90, 50, hwnd, (HMENU)(ULONG_PTR)(500 + i), GetModuleHandleW(NULL), NULL);
        ok(button != NULL, "Creating button style %#lx failed\n", style);
        if (!button)
            continue;

        hr = UiaHostProviderFromHwnd(button, &host);
        ok(hr == S_OK && host, "Getting the host provider for style %#lx returned %#lx, %p\n", style, hr, host);
        if (host)
        {
            hr = IRawElementProviderSimple_GetPatternProvider(host, UIA_InvokePatternId, &provider);
            ok(hr == S_OK && !provider, "The host for style %#lx returned %#lx, %p\n", style, hr, provider);
            if (provider)
                IUnknown_Release(provider);
            IRawElementProviderSimple_Release(host);
        }

        hr = IUIAutomation_ElementFromHandle(uia, button, &element);
        ok(hr == S_OK && element, "Getting the element for style %#lx returned %#lx, %p\n", style, hr, element);
        if (element)
        {
            VariantInit(&available);
            hr = IUIAutomationElement_GetCurrentPropertyValue(element,
                    UIA_IsInvokePatternAvailablePropertyId, &available);
            ok(hr == S_OK && V_VT(&available) == VT_BOOL &&
                    V_BOOL(&available) == (cases[i].supported ? VARIANT_TRUE : VARIANT_FALSE),
                    "Invoke availability for style %#lx returned %#lx, type %u\n", style, hr, V_VT(&available));
            VariantClear(&available);
            hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_InvokePatternId,
                    &IID_IUIAutomationInvokePattern, (void **)&pattern);
            ok(hr == S_OK && !!pattern == cases[i].supported, "Invoke pattern for style %#lx returned %#lx, %p\n",
                    style, hr, pattern);
            IUIAutomationElement_Release(element);
        }
        if (pattern)
        {
            clicked_count = clicked_id = 0;
            expected = style & WS_DISABLED ? UIA_E_ELEMENTNOTENABLED : S_OK;
            hr = IUIAutomationInvokePattern_Invoke(pattern);
            IUIAutomationInvokePattern_Release(pattern);
            ok(hr == expected, "Invoking style %#lx returned %#lx, expected %#lx\n", style, hr, expected);
            wait_for_button_clicks(cases[i].clicks);
            ok(clicked_count == cases[i].clicks && (!clicked_count || clicked_id == 500 + i),
                    "Invoking style %#lx delivered %u clicks to button %u\n", style, clicked_count, clicked_id);
        }
        DestroyWindow(button);
    }
    ShowWindow(hwnd, SW_HIDE);
}

static WNDPROC original_button_proc;

static LRESULT WINAPI RawButtonProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_GETOBJECT && (LONG)lparam == UiaRootObjectId)
        return UiaReturnRawElementProvider(hwnd, wparam, lparam, &Root.IRawElementProviderSimple_iface);

    return CallWindowProcW(original_button_proc, hwnd, msg, wparam, lparam);
}

static void test_native_button_with_raw_provider(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *element = NULL;
    IUnknown *pattern = NULL;
    HWND button;
    HRESULT hr;

    button = CreateWindowW(L"Button", L"Control", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 90, 50, hwnd, NULL, GetModuleHandleW(NULL), NULL);
    ok(button != NULL, "Creating the button with a raw provider failed\n");
    if (!button)
        return;

    set_tree(button, FALSE);
    original_button_proc = (WNDPROC)SetWindowLongPtrW(button, GWLP_WNDPROC, (LONG_PTR)RawButtonProc);
    ok(original_button_proc != NULL, "Subclassing the button failed\n");
    if (original_button_proc)
    {
        hr = IUIAutomation_ElementFromHandle(uia, button, &element);
        ok(hr == S_OK && element, "Getting the button with a raw provider returned %#lx, %p\n", hr, element);
        if (element)
        {
            hr = IUIAutomationElement_GetCurrentPattern(element, UIA_InvokePatternId, &pattern);
            ok(hr == S_OK && !pattern, "The button's raw provider returned Invoke %#lx, %p\n", hr, pattern);
            if (pattern)
                IUnknown_Release(pattern);
            IUIAutomationElement_Release(element);
        }
    }
    DestroyWindow(button);
}

static void check_legacy_string(IUIAutomationLegacyIAccessiblePattern *pattern,
        HRESULT (WINAPI *get)(IUIAutomationLegacyIAccessiblePattern *, BSTR *), const WCHAR *expected)
{
    BSTR value = NULL;
    HRESULT hr = get(pattern, &value);

    ok(hr == S_OK && value && !wcscmp(value, expected), "Legacy string returned %#lx, %S, expected %S\n",
            hr, value ? value : L"(null)", expected);
    SysFreeString(value);
}

static void test_legacy_current_pattern(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationLegacyIAccessiblePattern *pattern = NULL;
    IUIAutomationElementArray *selection = NULL;
    IUIAutomationElement *element = NULL;
    IAccessible *accessible = NULL;
    BSTR value = NULL;
    int child_id = -1, count = -1;
    DWORD role = 0, state = 0;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    Root.support_legacy = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the raw element for LegacyIAccessible returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;
    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_LegacyIAccessiblePatternId,
            &IID_IUIAutomationLegacyIAccessiblePattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting the typed LegacyIAccessible pattern returned %#lx, %p\n", hr, pattern);
    IUIAutomationElement_Release(element);
    if (!pattern)
        goto done;

    hr = IUIAutomationLegacyIAccessiblePattern_get_CurrentChildId(pattern, &child_id);
    ok(hr == S_OK && child_id == 12, "The child ID returned %#lx, %d\n", hr, child_id);
    hr = IUIAutomationLegacyIAccessiblePattern_get_CurrentRole(pattern, &role);
    ok(hr == S_OK && role == ROLE_SYSTEM_LINK, "The role returned %#lx, %lu\n", hr, role);
    hr = IUIAutomationLegacyIAccessiblePattern_get_CurrentState(pattern, &state);
    ok(hr == S_OK && state == (STATE_SYSTEM_FOCUSED | STATE_SYSTEM_FOCUSABLE),
            "The state returned %#lx, %#lx\n", hr, state);

    check_legacy_string(pattern, pattern->lpVtbl->get_CurrentName, L"Explicit legacy name");
    check_legacy_string(pattern, pattern->lpVtbl->get_CurrentValue, L"Explicit legacy value");
    check_legacy_string(pattern, pattern->lpVtbl->get_CurrentDescription, L"Explicit legacy description");
    check_legacy_string(pattern, pattern->lpVtbl->get_CurrentHelp, L"Explicit legacy help");
    check_legacy_string(pattern, pattern->lpVtbl->get_CurrentKeyboardShortcut, L"Explicit legacy shortcut");
    check_legacy_string(pattern, pattern->lpVtbl->get_CurrentDefaultAction, L"Explicit legacy action");

    hr = IUIAutomationLegacyIAccessiblePattern_get_CachedName(pattern, &value);
    ok(hr == E_INVALIDARG && !value, "The cached name of a current pattern returned %#lx, %p\n", hr, value);
    SysFreeString(value);
    hr = IUIAutomationLegacyIAccessiblePattern_GetIAccessible(pattern, &accessible);
    ok(hr == S_FALSE && !accessible, "Getting the accessible object returned %#lx, %p\n", hr, accessible);
    if (accessible)
        IAccessible_Release(accessible);

    hr = IUIAutomationLegacyIAccessiblePattern_GetCurrentSelection(pattern, &selection);
    ok(hr == S_OK && selection, "Getting the empty selection returned %#lx, %p\n", hr, selection);
    if (selection)
    {
        hr = IUIAutomationElementArray_get_Length(selection, &count);
        ok(hr == S_OK && !count, "Getting the empty selection length returned %#lx, %d\n", hr, count);
        IUIAutomationElementArray_Release(selection);
    }

    legacy_include_selection = TRUE;
    selection = NULL;
    hr = IUIAutomationLegacyIAccessiblePattern_GetCurrentSelection(pattern, &selection);
    ok(hr == S_OK && selection, "Getting the nonempty selection returned %#lx, %p\n", hr, selection);
    if (selection)
    {
        IUIAutomationElement *selected = NULL;

        hr = IUIAutomationElementArray_get_Length(selection, &count);
        ok(hr == S_OK && count == 1, "Getting the selection length returned %#lx, %d\n", hr, count);
        hr = IUIAutomationElementArray_GetElement(selection, 0, &selected);
        ok(hr == S_OK && selected, "Getting the selected element returned %#lx, %p\n", hr, selected);
        if (selected)
        {
            value = NULL;
            hr = IUIAutomationElement_get_CurrentName(selected, &value);
            ok(hr == S_OK && value && !wcscmp(value, L"Child1"), "The selected name returned %#lx, %S\n",
                    hr, value ? value : L"(null)");
            SysFreeString(value);
            IUIAutomationElement_Release(selected);
        }
        IUIAutomationElementArray_Release(selection);
    }
    legacy_include_selection = FALSE;

    legacy_action_result = S_FALSE;
    legacy_default_calls = 0;
    legacy_select_flags = 0;
    legacy_set_value[0] = 0;
    hr = IUIAutomationLegacyIAccessiblePattern_DoDefaultAction(pattern);
    ok(hr == S_FALSE && legacy_default_calls == 1, "The default action returned %#lx with %u callbacks\n",
            hr, legacy_default_calls);
    hr = IUIAutomationLegacyIAccessiblePattern_Select(pattern, SELFLAG_TAKEFOCUS);
    ok(hr == S_FALSE && legacy_select_flags == SELFLAG_TAKEFOCUS, "Select returned %#lx with flags %#lx\n",
            hr, legacy_select_flags);
    hr = IUIAutomationLegacyIAccessiblePattern_SetValue(pattern, L"New text");
    ok(hr == S_FALSE && !wcscmp(legacy_set_value, L"New text"), "SetValue returned %#lx with value %S\n",
            hr, legacy_set_value);
    legacy_action_result = E_ACCESSDENIED;
    hr = IUIAutomationLegacyIAccessiblePattern_DoDefaultAction(pattern);
    ok(hr == E_ACCESSDENIED && legacy_default_calls == 2, "The rejected action returned %#lx with %u callbacks\n",
            hr, legacy_default_calls);
    IUIAutomationLegacyIAccessiblePattern_Release(pattern);

done:
    Root.support_legacy = FALSE;
}

static void test_legacy_native_pattern(IUIAutomation *uia, HWND hwnd)
{
    static const struct
    {
        DWORD style, role, state;
        const WCHAR *action;
        HRESULT action_result;
    } buttons[] =
    {
        {BS_PUSHBUTTON, ROLE_SYSTEM_PUSHBUTTON, 0, L"Press", S_OK},
        {BS_DEFPUSHBUTTON, ROLE_SYSTEM_PUSHBUTTON, STATE_SYSTEM_DEFAULT, L"Press", S_OK},
        {BS_AUTOCHECKBOX, ROLE_SYSTEM_CHECKBUTTON, STATE_SYSTEM_CHECKED, L"Uncheck", S_OK},
        {BS_AUTO3STATE, ROLE_SYSTEM_CHECKBUTTON, STATE_SYSTEM_CHECKED, L"Toggle", S_OK},
        {BS_AUTORADIOBUTTON, ROLE_SYSTEM_RADIOBUTTON, STATE_SYSTEM_CHECKED, L"Check", S_OK},
        {BS_GROUPBOX, ROLE_SYSTEM_GROUPING, 0, NULL, COR_E_INVALIDOPERATION},
        {BS_PUSHBUTTON | WS_DISABLED, ROLE_SYSTEM_PUSHBUTTON, STATE_SYSTEM_UNAVAILABLE, NULL, UIA_E_ELEMENTNOTENABLED},
        {BS_SPLITBUTTON, ROLE_SYSTEM_SPLITBUTTON, STATE_SYSTEM_HASPOPUP, L"Press", S_OK},
        {BS_DEFCOMMANDLINK, ROLE_SYSTEM_PUSHBUTTON, STATE_SYSTEM_DEFAULT, L"Press", S_OK},
    };
    unsigned int i;

    ShowWindow(hwnd, SW_SHOW);
    for (i = 0; i < ARRAY_SIZE(buttons); i++)
    {
        IUIAutomationLegacyIAccessiblePattern *pattern = NULL;
        IUIAutomationElement *element = NULL;
        IAccessible *accessible = NULL;
        DWORD role = 0, state = 0;
        BSTR action = NULL;
        HWND button;
        HRESULT hr;

        button = CreateWindowW(L"Button", L"Legacy &name", WS_CHILD | WS_VISIBLE | buttons[i].style,
                0, 0, 90, 50, hwnd, (HMENU)(ULONG_PTR)(600 + i), GetModuleHandleW(NULL), NULL);
        ok(button != NULL, "Creating the legacy button for style %#lx failed\n", buttons[i].style);
        if (!button)
            continue;
        hr = IUIAutomation_ElementFromHandle(uia, button, &element);
        ok(hr == S_OK && element, "Getting the legacy button element for style %#lx returned %#lx, %p\n",
                buttons[i].style, hr, element);
        if (element)
        {
            hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_LegacyIAccessiblePatternId,
                    &IID_IUIAutomationLegacyIAccessiblePattern, (void **)&pattern);
            ok(hr == S_OK && pattern, "Getting the legacy button pattern for style %#lx returned %#lx, %p\n",
                    buttons[i].style, hr, pattern);
            IUIAutomationElement_Release(element);
        }
        if (pattern)
        {
            if (buttons[i].state == STATE_SYSTEM_CHECKED)
                SendMessageW(button, BM_SETCHECK, BST_CHECKED, 0);
            hr = IUIAutomationLegacyIAccessiblePattern_get_CurrentRole(pattern, &role);
            ok(hr == S_OK && role == buttons[i].role, "Button style %#lx returned legacy role %#lx, %lu\n",
                    buttons[i].style, hr, role);
            hr = IUIAutomationLegacyIAccessiblePattern_get_CurrentState(pattern, &state);
            ok(hr == S_OK && (state & (buttons[i].state | STATE_SYSTEM_FOCUSABLE)) ==
                    (buttons[i].state | STATE_SYSTEM_FOCUSABLE), "Button style %#lx returned legacy state %#lx, %#lx\n",
                    buttons[i].style, hr, state);
            check_legacy_string(pattern, pattern->lpVtbl->get_CurrentName, L"Legacy name");
            check_legacy_string(pattern, pattern->lpVtbl->get_CurrentKeyboardShortcut, L"Alt+n");
            hr = IUIAutomationLegacyIAccessiblePattern_get_CurrentDefaultAction(pattern, &action);
            ok(hr == S_OK && (buttons[i].action ? action && !wcscmp(action, buttons[i].action) : !action),
                    "Button style %#lx returned legacy action %#lx, %S\n", buttons[i].style, hr,
                    action ? action : L"(null)");
            SysFreeString(action);
            hr = IUIAutomationLegacyIAccessiblePattern_GetIAccessible(pattern, &accessible);
            ok(hr == S_OK && !accessible, "Button style %#lx returned an accessible object %#lx, %p\n",
                    buttons[i].style, hr, accessible);
            if (accessible)
                IAccessible_Release(accessible);
            clicked_count = clicked_id = 0;
            hr = IUIAutomationLegacyIAccessiblePattern_DoDefaultAction(pattern);
            ok(hr == buttons[i].action_result, "Button style %#lx returned default action %#lx\n",
                    buttons[i].style, hr);
            if (buttons[i].style == BS_PUSHBUTTON && hr == S_OK)
            {
                wait_for_button_clicks(1);
                ok(clicked_count == 1 && clicked_id == 600 + i,
                        "The legacy push action delivered %u clicks to %u\n", clicked_count, clicked_id);
            }
            if (buttons[i].style == BS_AUTORADIOBUTTON)
            {
                DWORD timeout;
                MSG msg;

                SendMessageW(button, BM_SETCHECK, BST_UNCHECKED, 0);
                hr = IUIAutomationLegacyIAccessiblePattern_Select(pattern, SELFLAG_TAKESELECTION);
                ok(hr == S_OK, "Selecting an automatic radio button returned %#lx\n", hr);
                timeout = GetTickCount() + 1000;
                do
                {
                    while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
                        DispatchMessageW(&msg);
                    if (SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED)
                        break;
                    MsgWaitForMultipleObjects(0, NULL, FALSE, 10, QS_ALLINPUT);
                }
                while ((LONG)(GetTickCount() - timeout) < 0);
                ok(SendMessageW(button, BM_GETCHECK, 0, 0) == BST_CHECKED, "The radio button stayed unchecked\n");
            }
            IUIAutomationLegacyIAccessiblePattern_Release(pattern);
        }
        DestroyWindow(button);
    }
    ShowWindow(hwnd, SW_HIDE);
}

static void check_hosted_legacy_availability(struct TestProvider *provider, BOOL supported, const char *label)
{
    HUIANODE node = NULL;
    VARIANT value;
    HRESULT hr;

    hr = UiaNodeFromProvider(&provider->IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Creating the %s node returned %#lx, %p\n", label, hr, node);
    if (!node)
        return;
    VariantInit(&value);
    hr = UiaGetPropertyValue(node, UIA_IsLegacyIAccessiblePatternAvailablePropertyId, &value);
    ok(hr == S_OK, "Getting %s LegacyIAccessible availability returned %#lx\n", label, hr);
    if (supported)
        ok(V_VT(&value) == VT_BOOL && V_BOOL(&value) == VARIANT_TRUE,
                "The %s availability returned type %u\n", label, V_VT(&value));
    else
        ok(V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value), "The %s availability returned type %u\n",
                label, V_VT(&value));
    VariantClear(&value);
    UiaNodeRelease(node);
}

static void check_hosted_legacy_pattern(IUIAutomationLegacyIAccessiblePattern *pattern, const WCHAR *name)
{
    IAccessible *accessible = NULL;
    DWORD role = 0;
    int child_id = -1;
    HRESULT hr;

    hr = IUIAutomationLegacyIAccessiblePattern_get_CurrentChildId(pattern, &child_id);
    ok(hr == S_OK && !child_id, "Getting the hosted child ID returned %#lx, %d\n", hr, child_id);
    hr = IUIAutomationLegacyIAccessiblePattern_get_CurrentRole(pattern, &role);
    ok(hr == S_OK && role == ROLE_SYSTEM_PUSHBUTTON, "Getting the hosted role returned %#lx, %lu\n", hr, role);
    check_legacy_string(pattern, pattern->lpVtbl->get_CurrentName, name);
    check_legacy_string(pattern, pattern->lpVtbl->get_CurrentDefaultAction, L"Press");
    hr = IUIAutomationLegacyIAccessiblePattern_GetIAccessible(pattern, &accessible);
    ok(hr == S_OK && !accessible, "Getting the hosted accessible object returned %#lx, %p\n", hr, accessible);
    if (accessible)
        IAccessible_Release(accessible);
}

static void test_hosted_legacy(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationLegacyIAccessiblePattern *pattern = NULL;
    IUIAutomationElement *root = NULL, *child = NULL;
    IUIAutomationElementArray *children = NULL;
    IUIAutomationCacheRequest *request;
    DWORD state = 0;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    Root.provide_structure = Child1.provide_structure = TRUE;
    check_hosted_legacy_availability(&Root, TRUE, "hosted root");
    check_hosted_legacy_availability(&Child1, TRUE, "hosted child");
    init_provider(&Child2, L"Independent", 2);
    check_hosted_legacy_availability(&Child2, FALSE, "independent fragment");
    set_tree(hwnd, TRUE);
    Root.provide_structure = Child1.provide_structure = TRUE;
    Root.provide_strings = TRUE;
    request = create_cache_request(uia, TreeScope_Element | TreeScope_Children, AutomationElementMode_Full);
    if (!request)
        return;
    hr = get_cached_element(uia, hwnd, request, &root);
    ok(hr == S_OK && root, "Getting the hosted root returned %#lx, %p\n", hr, root);
    IUIAutomationCacheRequest_Release(request);
    if (!root)
        return;

    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_LegacyIAccessiblePatternId,
            &IID_IUIAutomationLegacyIAccessiblePattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Reading the hosted root pattern returned %#lx, %p\n", hr, pattern);
    if (pattern)
    {
        check_hosted_legacy_pattern(pattern, L"Root");
        check_legacy_string(pattern, pattern->lpVtbl->get_CurrentHelp, L"LiberNT HelpText");
        Root.support_value = Root.support_invoke = TRUE;
        check_legacy_string(pattern, pattern->lpVtbl->get_CurrentValue, L"diagnostic value");
        Root.legacy_password = TRUE;
        check_legacy_string(pattern, pattern->lpVtbl->get_CurrentValue, L"");
        hr = IUIAutomationLegacyIAccessiblePattern_get_CurrentState(pattern, &state);
        ok(hr == S_OK && (state & STATE_SYSTEM_PROTECTED), "Getting protected state returned %#lx, %#lx\n",
                hr, state);
        Root.legacy_password = FALSE;
        invoke_result = E_ACCESSDENIED;
        InterlockedExchange(&invoke_calls, 0);
        hr = IUIAutomationLegacyIAccessiblePattern_DoDefaultAction(pattern);
        ok(hr == S_OK && invoke_calls == 1, "The hosted default action returned %#lx with %ld calls\n", hr, invoke_calls);
        invoke_result = S_OK;
        hr = IUIAutomationLegacyIAccessiblePattern_Select(pattern, SELFLAG_TAKESELECTION);
        ok(hr == DISP_E_MEMBERNOTFOUND, "Hosted selection without a selection pattern returned %#lx\n", hr);
        IUIAutomationLegacyIAccessiblePattern_Release(pattern);
        pattern = NULL;
    }

    hr = IUIAutomationElement_GetCachedChildren(root, &children);
    ok(hr == S_OK && children, "Getting the hosted children returned %#lx, %p\n", hr, children);
    if (children)
    {
        hr = IUIAutomationElementArray_GetElement(children, 0, &child);
        ok(hr == S_OK && child, "Getting the hosted child returned %#lx, %p\n", hr, child);
        IUIAutomationElementArray_Release(children);
    }
    if (child)
    {
        hr = IUIAutomationElement_GetCurrentPatternAs(child, UIA_LegacyIAccessiblePatternId,
                &IID_IUIAutomationLegacyIAccessiblePattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Reading the hosted child pattern returned %#lx, %p\n", hr, pattern);
        if (pattern)
        {
            check_hosted_legacy_pattern(pattern, L"Child1");
            IUIAutomationLegacyIAccessiblePattern_Release(pattern);
        }
        IUIAutomationElement_Release(child);
    }
    IUIAutomationElement_Release(root);
}

struct legacy_property_case
{
    PROPERTYID id;
    VARTYPE type;
    LONG number;
    const WCHAR *string;
};

static void check_legacy_scalar(IUIAutomationElement *element, BOOL cached, const struct legacy_property_case *test)
{
    VARIANT value;
    HRESULT hr;

    VariantInit(&value);
    if (cached)
        hr = IUIAutomationElement_GetCachedPropertyValueEx(element, test->id, TRUE, &value);
    else
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, test->id, TRUE, &value);
    ok(hr == S_OK && V_VT(&value) == test->type, "Legacy property %d (cached %d) returned %#lx, type %u\n",
            test->id, cached, hr, V_VT(&value));
    if (V_VT(&value) == VT_I4)
        ok(V_I4(&value) == test->number, "Legacy property %d (cached %d) returned %ld, expected %ld\n",
                test->id, cached, V_I4(&value), test->number);
    if (V_VT(&value) == VT_BSTR)
        ok(test->string ? V_BSTR(&value) && !wcscmp(V_BSTR(&value), test->string) : !V_BSTR(&value),
                "Legacy property %d (cached %d) returned %S, expected %S\n", test->id, cached,
                V_BSTR(&value) ? V_BSTR(&value) : L"(null)", test->string ? test->string : L"(null)");
    VariantClear(&value);
}

static void test_legacy_scalar_properties(IUIAutomation *uia, HWND hwnd)
{
    static const struct legacy_property_case cases[] =
    {
        {UIA_LegacyIAccessibleChildIdPropertyId, VT_I4, 12},
        {UIA_LegacyIAccessibleNamePropertyId, VT_BSTR, 0, L"Explicit legacy name"},
        {UIA_LegacyIAccessibleValuePropertyId, VT_BSTR, 0, L"Explicit legacy value"},
        {UIA_LegacyIAccessibleDescriptionPropertyId, VT_BSTR, 0, L"Explicit legacy description"},
        {UIA_LegacyIAccessibleRolePropertyId, VT_I4, ROLE_SYSTEM_LINK},
        {UIA_LegacyIAccessibleStatePropertyId, VT_I4, STATE_SYSTEM_FOCUSED | STATE_SYSTEM_FOCUSABLE},
        {UIA_LegacyIAccessibleHelpPropertyId, VT_BSTR, 0, L"Explicit legacy help"},
        {UIA_LegacyIAccessibleKeyboardShortcutPropertyId, VT_BSTR, 0, L"Explicit legacy shortcut"},
        {UIA_LegacyIAccessibleDefaultActionPropertyId, VT_BSTR, 0, L"Explicit legacy action"},
    };
    static const struct legacy_property_case hosted[] =
    {
        {UIA_LegacyIAccessibleChildIdPropertyId, VT_I4, CHILDID_SELF},
        {UIA_LegacyIAccessibleNamePropertyId, VT_BSTR, 0, L"Root"},
        {UIA_LegacyIAccessibleValuePropertyId, VT_BSTR, 0, NULL},
        {UIA_LegacyIAccessibleDescriptionPropertyId, VT_BSTR, 0, NULL},
        {UIA_LegacyIAccessibleRolePropertyId, VT_I4, ROLE_SYSTEM_PUSHBUTTON},
        {UIA_LegacyIAccessibleHelpPropertyId, VT_BSTR, 0, NULL},
        {UIA_LegacyIAccessibleKeyboardShortcutPropertyId, VT_BSTR, 0, NULL},
        {UIA_LegacyIAccessibleDefaultActionPropertyId, VT_BSTR, 0, L"Press"},
    };
    static const struct legacy_property_case native_value = {UIA_LegacyIAccessibleValuePropertyId, VT_BSTR, 0, NULL};
    static const struct legacy_property_case native_cached_value = {UIA_LegacyIAccessibleValuePropertyId, VT_BSTR, 0, L""};
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request = NULL;
    unsigned int i;
    HWND button;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    Root.provide_structure = Root.support_legacy = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the element with legacy properties returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;
    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        hr = IUIAutomationCacheRequest_AddProperty(request, cases[i].id);
        ok(hr == S_OK, "Adding legacy property %d to the cache request returned %#lx\n", cases[i].id, hr);
        check_legacy_scalar(element, FALSE, &cases[i]);
    }

    hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
    ok(hr == S_OK && cached, "Caching the legacy properties returned %#lx, %p\n", hr, cached);
    Root.support_legacy = FALSE;
    if (cached)
    {
        for (i = 0; i < ARRAY_SIZE(cases); i++)
            check_legacy_scalar(cached, TRUE, &cases[i]);
        IUIAutomationElement_Release(cached);
        cached = NULL;
    }
    for (i = 0; i < ARRAY_SIZE(hosted); i++)
        check_legacy_scalar(element, FALSE, &hosted[i]);
    IUIAutomationElement_Release(element);
    element = NULL;

    ShowWindow(hwnd, SW_SHOW);
    button = CreateWindowW(L"Button", L"Legacy properties", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 90, 50, hwnd, NULL, GetModuleHandleW(NULL), NULL);
    ok(button != NULL, "Creating the native legacy property test button failed\n");
    if (button)
    {
        hr = IUIAutomation_ElementFromHandle(uia, button, &element);
        ok(hr == S_OK && element, "Getting the native legacy property test element returned %#lx, %p\n", hr, element);
        if (element)
        {
            check_legacy_scalar(element, FALSE, &native_value);
            hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
            ok(hr == S_OK && cached, "Caching the native legacy properties returned %#lx, %p\n", hr, cached);
            if (cached)
                check_legacy_scalar(cached, TRUE, &native_cached_value);
        }
        DestroyWindow(button);
    }
    ShowWindow(hwnd, SW_HIDE);

done:
    if (cached)
        IUIAutomationElement_Release(cached);
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (element)
        IUIAutomationElement_Release(element);
    Root.support_legacy = FALSE;
}

static void check_toggle_property(IUIAutomationElement *element, BOOL cached, VARTYPE type, LONG state)
{
    VARIANT value;
    HRESULT hr;

    VariantInit(&value);
    if (cached)
        hr = IUIAutomationElement_GetCachedPropertyValueEx(element, UIA_ToggleToggleStatePropertyId, TRUE, &value);
    else
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_ToggleToggleStatePropertyId, TRUE, &value);
    ok(hr == S_OK && V_VT(&value) == type, "Toggle state property (cached %d) returned %#lx, type %u\n",
            cached, hr, V_VT(&value));
    if (V_VT(&value) == VT_I4)
        ok(V_I4(&value) == state, "Toggle state property (cached %d) returned %ld, expected %ld\n",
                cached, V_I4(&value), state);
    VariantClear(&value);
}

static void test_provider_toggle(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT results[] = {S_OK, S_FALSE, E_NOTIMPL, E_ACCESSDENIED};
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationTogglePattern *pattern = NULL;
    enum ToggleState state;
    unsigned int i;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the element for Toggle returned %#lx, %p\n", hr, element);
    if (!element)
        return;

    check_toggle_property(element, FALSE, VT_UNKNOWN, 0);
    Root.support_toggle = TRUE;
    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_TogglePatternId,
            &IID_IUIAutomationTogglePattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting the provider Toggle pattern returned %#lx, %p\n", hr, pattern);
    if (pattern)
    {
        supplied_toggle_state = ToggleState_Indeterminate;
        for (i = 0; i < ARRAY_SIZE(results); i++)
        {
            HRESULT expected = SUCCEEDED(results[i]) ? S_OK : results[i];

            toggle_result = results[i];
            InterlockedExchange(&toggle_calls, 0);
            hr = IUIAutomationTogglePattern_Toggle(pattern);
            ok(hr == expected && toggle_calls == 1, "Toggle result %#lx returned %#lx with %ld calls\n",
                    results[i], hr, toggle_calls);
            state = ToggleState_Off;
            InterlockedExchange(&toggle_state_calls, 0);
            hr = IUIAutomationTogglePattern_get_CurrentToggleState(pattern, &state);
            ok(hr == S_OK && state == ToggleState_Indeterminate && toggle_state_calls == 1,
                    "Current Toggle result %#lx returned %#lx, state %d with %ld calls\n",
                    results[i], hr, state, toggle_state_calls);
            check_toggle_property(element, FALSE, SUCCEEDED(results[i]) ? VT_I4 : VT_UNKNOWN,
                    ToggleState_Indeterminate);
        }

        state = ToggleState_Indeterminate;
        hr = IUIAutomationTogglePattern_get_CachedToggleState(pattern, &state);
        ok(hr == E_INVALIDARG && state == ToggleState_Indeterminate,
                "Getting an uncached Toggle state returned %#lx, state %d\n", hr, state);
        IUIAutomationTogglePattern_Release(pattern);
    }

    toggle_result = S_FALSE;
    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (request)
    {
        hr = IUIAutomationCacheRequest_AddProperty(request, UIA_ToggleToggleStatePropertyId);
        ok(hr == S_OK, "Adding the Toggle state to the cache request returned %#lx\n", hr);
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        ok(hr == S_OK && cached, "Caching the Toggle state returned %#lx, %p\n", hr, cached);
        IUIAutomationCacheRequest_Release(request);
    }
    toggle_result = S_OK;
    supplied_toggle_state = ToggleState_Off;
    check_toggle_property(element, FALSE, VT_I4, ToggleState_Off);
    if (cached)
    {
        check_toggle_property(cached, TRUE, VT_I4, ToggleState_Indeterminate);
        IUIAutomationElement_Release(cached);
    }
    Root.support_toggle = FALSE;
    IUIAutomationElement_Release(element);
}

static void test_native_toggle(IUIAutomation *uia, HWND hwnd)
{
    static const struct
    {
        DWORD style;
        BOOL supported;
        unsigned int states;
    } cases[] =
    {
        {BS_PUSHBUTTON, FALSE, 0},
        {BS_CHECKBOX, TRUE, 1},
        {BS_AUTOCHECKBOX, TRUE, 2},
        {BS_CHECKBOX | BS_PUSHLIKE, TRUE, 1},
        {BS_3STATE, TRUE, 1},
        {BS_AUTO3STATE, TRUE, 3},
        {BS_RADIOBUTTON, FALSE, 0},
        {BS_AUTORADIOBUTTON, FALSE, 0},
        {BS_AUTOCHECKBOX | WS_DISABLED, TRUE, 1},
    };
    unsigned int i, j;

    ShowWindow(hwnd, SW_SHOW);
    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        const DWORD style = cases[i].style;
        const BOOL enabled = !(style & WS_DISABLED);
        const WORD id = 700 + i;
        const HRESULT expected = enabled ? S_OK : UIA_E_ELEMENTNOTENABLED;
        IUIAutomationTogglePattern *pattern = NULL;
        IUIAutomationElement *element = NULL;
        enum ToggleState state;
        VARIANT available;
        HWND button;
        HRESULT hr;

        button = CreateWindowW(L"Button", L"Toggle control", WS_CHILD | WS_VISIBLE | style,
                0, 0, 90, 50, hwnd, (HMENU)(ULONG_PTR)id, GetModuleHandleW(NULL), NULL);
        ok(button != NULL, "Creating Toggle button style %#lx failed\n", style);
        if (!button)
            continue;

        hr = IUIAutomation_ElementFromHandle(uia, button, &element);
        ok(hr == S_OK && element, "Getting the element for Toggle style %#lx returned %#lx, %p\n",
                style, hr, element);
        if (element)
        {
            VariantInit(&available);
            hr = IUIAutomationElement_GetCurrentPropertyValue(element, UIA_IsTogglePatternAvailablePropertyId,
                    &available);
            ok(hr == S_OK && V_VT(&available) == VT_BOOL &&
                    V_BOOL(&available) == (cases[i].supported ? VARIANT_TRUE : VARIANT_FALSE),
                    "Toggle availability for style %#lx returned %#lx, type %u\n", style, hr, V_VT(&available));
            VariantClear(&available);
            hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_TogglePatternId,
                    &IID_IUIAutomationTogglePattern, (void **)&pattern);
            ok(hr == S_OK && !!pattern == cases[i].supported, "Toggle pattern for style %#lx returned %#lx, %p\n",
                    style, hr, pattern);
        }
        if (pattern && cases[i].supported)
        {
            for (j = 0; j <= cases[i].states; j++)
            {
                LONG expected_state = (j + 1) % cases[i].states;

                clicked_count = clicked_id = 0;
                hr = IUIAutomationTogglePattern_Toggle(pattern);
                ok(hr == expected, "Toggling style %#lx returned %#lx, expected %#lx\n", style, hr, expected);
                wait_for_button_clicks(enabled);
                ok(clicked_count == enabled && (!clicked_count || clicked_id == id),
                        "Toggling style %#lx delivered %u clicks to button %u\n", style, clicked_count, clicked_id);

                state = ToggleState_Indeterminate;
                hr = IUIAutomationTogglePattern_get_CurrentToggleState(pattern, &state);
                ok(hr == S_OK && state == expected_state,
                        "Toggle state for style %#lx after %u actions returned %#lx, %d, expected %ld\n",
                        style, j + 1, hr, state, expected_state);
                check_toggle_property(element, FALSE, VT_I4, expected_state);
            }
        }
        if (pattern)
            IUIAutomationTogglePattern_Release(pattern);
        if (element)
            IUIAutomationElement_Release(element);
        DestroyWindow(button);
    }
    ShowWindow(hwnd, SW_HIDE);
}

static void check_cloned_integer(IUIAutomationElement *element, PROPERTYID id, HRESULT expected, LONG number)
{
    VARIANT value = {0};
    HRESULT hr = IUIAutomationElement_GetCachedPropertyValueEx(element, id, TRUE, &value);

    ok(hr == expected, "Getting property %d from the cloned cache returned %#lx, expected %#lx\n", id, hr, expected);
    if (SUCCEEDED(expected))
        ok(V_VT(&value) == VT_I4 && V_I4(&value) == number,
                "Property %d from the cloned cache returned type %u, value %ld\n", id, V_VT(&value), V_I4(&value));
    VariantClear(&value);
}

static void test_cache_request_clone(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationCacheRequest *request, *clone = NULL;
    IUIAutomationCondition *filter = NULL, *cloned_filter = NULL;
    IUIAutomationElement *element = NULL, *cached = NULL;
    enum AutomationElementMode mode;
    enum TreeScope scope;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    Root.provide_integers = Root.provide_structure = TRUE;
    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        return;

    hr = IUIAutomation_get_RawViewCondition(uia, &filter);
    ok(hr == S_OK && filter, "Getting the raw view condition returned %#lx, %p\n", hr, filter);
    if (!filter)
        goto done;
    hr = IUIAutomationCacheRequest_put_TreeFilter(request, filter);
    ok(hr == S_OK, "Setting the original filter returned %#lx\n", hr);
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_ControlTypePropertyId);
    ok(hr == S_OK, "Adding the original control type property returned %#lx\n", hr);
    hr = IUIAutomationCacheRequest_Clone(request, &clone);
    ok(hr == S_OK && clone, "Cloning the cache request returned %#lx, %p\n", hr, clone);
    if (!clone)
        goto done;

    hr = IUIAutomationCacheRequest_get_TreeScope(clone, &scope);
    ok(hr == S_OK && scope == TreeScope_Element, "Getting the cloned scope returned %#lx, %d\n", hr, scope);
    hr = IUIAutomationCacheRequest_get_AutomationElementMode(clone, &mode);
    ok(hr == S_OK && mode == AutomationElementMode_None, "Getting the cloned mode returned %#lx, %d\n", hr, mode);
    hr = IUIAutomationCacheRequest_get_TreeFilter(clone, &cloned_filter);
    ok(hr == S_OK && cloned_filter == filter, "Getting the cloned filter returned %#lx, %p\n", hr, cloned_filter);
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_CulturePropertyId);
    ok(hr == S_OK, "Adding culture to the original request returned %#lx\n", hr);
    hr = IUIAutomationCacheRequest_AddProperty(clone, UIA_OrientationPropertyId);
    ok(hr == S_OK, "Adding orientation to the clone returned %#lx\n", hr);

    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the element for the cloned cache returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
    ok(hr == S_OK && cached, "Building the original cache returned %#lx, %p\n", hr, cached);
    if (cached)
    {
        check_cloned_integer(cached, UIA_CulturePropertyId, S_OK, 0x411);
        check_cloned_integer(cached, UIA_OrientationPropertyId, E_INVALIDARG, 0);
        IUIAutomationElement_Release(cached);
        cached = NULL;
    }
    IUIAutomationCacheRequest_Release(request);
    request = NULL;
    hr = IUIAutomationElement_BuildUpdatedCache(element, clone, &cached);
    ok(hr == S_OK && cached, "Building the cloned cache returned %#lx, %p\n", hr, cached);
    if (cached)
    {
        check_cloned_integer(cached, UIA_ControlTypePropertyId, S_OK, UIA_ButtonControlTypeId);
        check_cloned_integer(cached, UIA_CulturePropertyId, E_INVALIDARG, 0);
        check_cloned_integer(cached, UIA_OrientationPropertyId, S_OK, OrientationType_Vertical);
        IUIAutomationElement_Release(cached);
    }

done:
    if (element)
        IUIAutomationElement_Release(element);
    if (clone)
        IUIAutomationCacheRequest_Release(clone);
    if (cloned_filter)
        IUIAutomationCondition_Release(cloned_filter);
    if (filter)
        IUIAutomationCondition_Release(filter);
    if (request)
        IUIAutomationCacheRequest_Release(request);
}

static void test_current_patterns_from_cache(IUIAutomation *uia, HWND hwnd)
{
    static const PROPERTYID ids[] =
    {
        UIA_LegacyIAccessibleChildIdPropertyId, UIA_LegacyIAccessibleNamePropertyId,
        UIA_LegacyIAccessibleValuePropertyId, UIA_LegacyIAccessibleRolePropertyId,
        UIA_LegacyIAccessibleStatePropertyId, UIA_ToggleToggleStatePropertyId,
    };
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUIAutomationLegacyIAccessiblePattern *legacy = NULL;
    IUIAutomationTogglePattern *toggle = NULL;
    IUIAutomationCacheRequest *request;
    enum ToggleState state;
    unsigned int i, scenario;
    DWORD number;
    int child;
    HRESULT hr;
    BSTR text;

    set_tree(hwnd, FALSE);
    Root.support_legacy = Root.support_toggle = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the element for cached pattern getters returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;
    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_Full);
    if (!request)
        goto done;

    for (i = 0; i < ARRAY_SIZE(ids); i++)
    {
        hr = IUIAutomationCacheRequest_AddProperty(request, ids[i]);
        ok(hr == S_OK, "Adding cached pattern property %d returned %#lx\n", ids[i], hr);
    }

    for (scenario = 0; scenario < 2; scenario++)
    {
        toggle_result = scenario ? E_ACCESSDENIED : S_OK;
        supplied_toggle_state = ToggleState_On;
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        ok(hr == S_OK && cached, "Building the property cache for current patterns returned %#lx, %p\n", hr, cached);
        if (!cached)
            continue;

        hr = IUIAutomationElement_GetCurrentPatternAs(cached, UIA_LegacyIAccessiblePatternId,
                &IID_IUIAutomationLegacyIAccessiblePattern, (void **)&legacy);
        ok(hr == S_OK && legacy, "Getting the current LegacyIAccessible pattern returned %#lx, %p\n", hr, legacy);
        hr = IUIAutomationElement_GetCurrentPatternAs(cached, UIA_TogglePatternId,
                &IID_IUIAutomationTogglePattern, (void **)&toggle);
        ok(hr == S_OK && toggle, "Getting the current Toggle pattern returned %#lx, %p\n", hr, toggle);
        IUIAutomationElement_Release(cached);
        cached = NULL;
        if (legacy)
        {
            child = -1;
            hr = IUIAutomationLegacyIAccessiblePattern_get_CachedChildId(legacy, &child);
            ok(hr == S_OK && child == 12, "Getting the cached Legacy child id returned %#lx, %d\n", hr, child);
            check_legacy_string(legacy, legacy->lpVtbl->get_CachedName, L"Explicit legacy name");
            check_legacy_string(legacy, legacy->lpVtbl->get_CachedValue, L"Explicit legacy value");
            number = 0;
            hr = IUIAutomationLegacyIAccessiblePattern_get_CachedRole(legacy, &number);
            ok(hr == S_OK && number == ROLE_SYSTEM_LINK, "Getting the cached Legacy role returned %#lx, %lu\n",
                    hr, number);
            hr = IUIAutomationLegacyIAccessiblePattern_get_CachedState(legacy, &number);
            ok(hr == S_OK && number == (STATE_SYSTEM_FOCUSED | STATE_SYSTEM_FOCUSABLE),
                    "Getting the cached Legacy state returned %#lx, %#lx\n", hr, number);
            text = NULL;
            hr = IUIAutomationLegacyIAccessiblePattern_get_CachedHelp(legacy, &text);
            ok(hr == E_INVALIDARG && !text, "Getting unrequested Legacy help returned %#lx, %p\n", hr, text);
            SysFreeString(text);
            IUIAutomationLegacyIAccessiblePattern_Release(legacy);
            legacy = NULL;
        }
        if (toggle)
        {
            supplied_toggle_state = ToggleState_Off;
            state = ToggleState_Indeterminate;
            hr = IUIAutomationTogglePattern_get_CachedToggleState(toggle, &state);
            ok(hr == S_OK && state == (scenario ? ToggleState_Indeterminate : ToggleState_On),
                    "Getting the cached Toggle state in case %u returned %#lx, %d\n", scenario, hr, state);
            IUIAutomationTogglePattern_Release(toggle);
            toggle = NULL;
        }
    }
    IUIAutomationCacheRequest_Release(request);

done:
    Root.support_legacy = Root.support_toggle = FALSE;
    toggle_result = S_OK;
    if (element)
        IUIAutomationElement_Release(element);
}

static void check_legacy_selection_array(IUIAutomationElementArray *selection, int expected)
{
    IUIAutomationElement *item = NULL;
    int count = -1;
    BSTR name = NULL;
    HRESULT hr;

    hr = IUIAutomationElementArray_get_Length(selection, &count);
    ok(hr == S_OK && count == expected, "Legacy selection contains %d elements, expected %d, status %#lx\n",
            count, expected, hr);
    if (expected && count > 0)
    {
        hr = IUIAutomationElementArray_GetElement(selection, 0, &item);
        ok(hr == S_OK && item, "Getting the cached selected element returned %#lx, %p\n", hr, item);
        if (item)
        {
            hr = IUIAutomationElement_get_CurrentName(item, &name);
            ok(hr == S_OK && name && !wcscmp(name, L"Child1"),
                    "Reading the selected element name returned %#lx, %S\n", hr, name ? name : L"(null)");
            SysFreeString(name);
            IUIAutomationElement_Release(item);
        }
    }
}

static void check_legacy_selection_property(IUIAutomationElement *element, BOOL cached, int count)
{
    IUIAutomationElementArray *selection = NULL;
    IUnknown *reserved = NULL;
    VARIANT value;
    HRESULT hr;

    VariantInit(&value);
    if (cached)
        hr = IUIAutomationElement_GetCachedPropertyValueEx(element, UIA_LegacyIAccessibleSelectionPropertyId, TRUE, &value);
    else
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_LegacyIAccessibleSelectionPropertyId, TRUE, &value);
    ok(hr == S_OK && V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value),
            "Getting the Legacy selection property (cached %d) returned %#lx, type %u\n", cached, hr, V_VT(&value));
    if (V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value))
    {
        if (count < 0)
        {
            hr = UiaGetReservedNotSupportedValue(&reserved);
            ok(hr == S_OK && V_UNKNOWN(&value) == reserved,
                    "The Legacy selection property (cached %d) returned %p, expected %p\n",
                    cached, V_UNKNOWN(&value), reserved);
        }
        else
        {
            hr = IUnknown_QueryInterface(V_UNKNOWN(&value), &IID_IUIAutomationElementArray, (void **)&selection);
            ok(hr == S_OK && selection, "The Legacy selection property (cached %d) did not expose an array, %#lx\n",
                    cached, hr);
            if (selection)
            {
                check_legacy_selection_array(selection, count);
                IUIAutomationElementArray_Release(selection);
            }
        }
    }
    VariantClear(&value);
}

static void test_legacy_selection_property(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request;
    IUIAutomationLegacyIAccessiblePattern *pattern;
    IUIAutomationElementArray *selection;
    unsigned int scenario;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the Legacy selection root returned %#lx, %p\n", hr, element);
    if (!element)
        return;

    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_Full);
    if (!request)
        goto done;
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_LegacyIAccessibleSelectionPropertyId);
    ok(hr == S_OK, "Adding the Legacy selection property to the cache returned %#lx\n", hr);

    for (scenario = 0; scenario < 3; scenario++)
    {
        int count = (int)scenario - 1;

        Root.support_legacy = scenario != 0;
        legacy_include_selection = count > 0;
        check_legacy_selection_property(element, FALSE, count);
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        ok(hr == S_OK && cached, "Caching the Legacy selection in case %u returned %#lx, %p\n", scenario, hr, cached);
        if (!cached)
            continue;
        legacy_include_selection = !legacy_include_selection;
        check_legacy_selection_property(cached, TRUE, count);
        pattern = NULL;
        hr = IUIAutomationElement_GetCurrentPatternAs(cached, UIA_LegacyIAccessiblePatternId,
                &IID_IUIAutomationLegacyIAccessiblePattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Getting the current Legacy pattern in case %u returned %#lx, %p\n",
                scenario, hr, pattern);
        IUIAutomationElement_Release(cached);
        cached = NULL;
        if (pattern)
        {
            selection = NULL;
            hr = IUIAutomationLegacyIAccessiblePattern_GetCachedSelection(pattern, &selection);
            ok(hr == S_OK && selection, "Getting the typed cached Legacy selection in case %u returned %#lx, %p\n",
                    scenario, hr, selection);
            if (selection)
            {
                check_legacy_selection_array(selection, count > 0 ? count : 0);
                IUIAutomationElementArray_Release(selection);
            }
            IUIAutomationLegacyIAccessiblePattern_Release(pattern);
        }
    }
    IUIAutomationCacheRequest_Release(request);

done:
    Root.support_legacy = FALSE;
    legacy_include_selection = FALSE;
    IUIAutomationElement_Release(element);
}

static void test_native_legacy_selection_property(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *element = NULL;
    HRESULT hr;
    HWND button;

    button = CreateWindowW(L"Button", L"Selection test", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            0, 0, 90, 25, hwnd, NULL, GetModuleHandleW(NULL), NULL);
    ok(button != NULL, "Creating the native Legacy selection test button failed\n");
    if (!button)
        return;

    hr = IUIAutomation_ElementFromHandle(uia, button, &element);
    ok(hr == S_OK && element, "Getting the native Legacy selection element returned %#lx, %p\n", hr, element);
    if (element)
    {
        check_legacy_selection_property(element, FALSE, 0);
        IUIAutomationElement_Release(element);
    }
    DestroyWindow(button);
}

static void test_hosted_legacy_toggle_state(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT results[] = {S_OK, S_FALSE, E_ACCESSDENIED};
    static const DWORD expected_states[] = {0, STATE_SYSTEM_CHECKED, STATE_SYSTEM_MIXED};
    const DWORD mask = STATE_SYSTEM_CHECKED | STATE_SYSTEM_MIXED;
    IUIAutomationLegacyIAccessiblePattern *pattern = NULL;
    IUIAutomationElement *element = NULL;
    unsigned int i, j;
    DWORD legacy_state;
    VARIANT value;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    Root.provide_structure = Root.support_toggle = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the hosted element for Toggle projection returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_LegacyIAccessiblePatternId,
            &IID_IUIAutomationLegacyIAccessiblePattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting the hosted Legacy pattern for Toggle projection returned %#lx, %p\n",
            hr, pattern);

    for (i = 0; i < ARRAY_SIZE(results); i++)
    for (j = 0; j < ARRAY_SIZE(expected_states); j++)
    {
        DWORD expected = SUCCEEDED(results[i]) ? expected_states[j] : 0;

        toggle_result = results[i];
        supplied_toggle_state = j;
        if (pattern)
        {
            legacy_state = 0;
            hr = IUIAutomationLegacyIAccessiblePattern_get_CurrentState(pattern, &legacy_state);
            ok(hr == S_OK && (legacy_state & mask) == expected,
                    "Hosted Legacy state for Toggle state %u, provider status %#lx returned %#lx, flags %#lx\n",
                    j, results[i], hr, legacy_state);
        }
        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_LegacyIAccessibleStatePropertyId,
                TRUE, &value);
        ok(hr == S_OK && V_VT(&value) == VT_I4 && (V_I4(&value) & mask) == expected,
                "Hosted Legacy state property for Toggle state %u, provider status %#lx returned %#lx, type %u\n",
                j, results[i], hr, V_VT(&value));
        VariantClear(&value);
    }

    if (pattern)
        IUIAutomationLegacyIAccessiblePattern_Release(pattern);
    IUIAutomationElement_Release(element);

done:
    Root.support_toggle = FALSE;
    toggle_result = S_OK;
}

static void check_cached_toggle(IUIAutomationElement *element, BOOL current, HRESULT expected,
        BOOL available, BOOL cached_state)
{
    IUIAutomationTogglePattern *pattern = NULL;
    IUnknown *unknown = NULL;
    enum ToggleState state;
    HRESULT hr;

    if (current)
        hr = IUIAutomationElement_GetCurrentPattern(element, UIA_TogglePatternId, &unknown);
    else
        hr = IUIAutomationElement_GetCachedPattern(element, UIA_TogglePatternId, &unknown);
    ok(hr == expected && !!unknown == available, "Toggle pattern (current %d) returned %#lx, %p, expected %#lx, %d\n",
            current, hr, unknown, expected, available);
    if (unknown)
        IUnknown_Release(unknown);

    if (current)
        hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_TogglePatternId,
                &IID_IUIAutomationTogglePattern, (void **)&pattern);
    else
        hr = IUIAutomationElement_GetCachedPatternAs(element, UIA_TogglePatternId,
                &IID_IUIAutomationTogglePattern, (void **)&pattern);
    ok(hr == expected && !!pattern == available, "Typed Toggle pattern (current %d) returned %#lx, %p, expected %#lx, %d\n",
            current, hr, pattern, expected, available);
    if (!pattern)
        return;

    state = ToggleState_Indeterminate;
    hr = IUIAutomationTogglePattern_get_CurrentToggleState(pattern, &state);
    ok(hr == S_OK && state == (Root.support_toggle ? ToggleState_Off : ToggleState_Indeterminate),
            "Current state of Toggle pattern returned %#lx, %d\n", hr, state);
    state = ToggleState_Indeterminate;
    hr = IUIAutomationTogglePattern_get_CachedToggleState(pattern, &state);
    ok(hr == (cached_state ? S_OK : E_INVALIDARG) &&
            state == (cached_state ? ToggleState_On : ToggleState_Indeterminate),
            "Cached state of Toggle pattern returned %#lx, %d (requested %d)\n", hr, state, cached_state);
    InterlockedExchange(&toggle_calls, 0);
    hr = IUIAutomationTogglePattern_Toggle(pattern);
    ok(hr == S_OK && toggle_calls == 1, "Action of Toggle pattern returned %#lx, calls %ld\n", hr, toggle_calls);
    IUIAutomationTogglePattern_Release(pattern);
}

static void test_cached_patterns(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request, *clone = NULL;
    unsigned int mode, supported, flags;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting root for cached pattern tests returned %#lx, %p\n", hr, element);
    if (!element)
        return;

    check_cached_toggle(element, FALSE, E_INVALIDARG, FALSE, FALSE);
    for (mode = AutomationElementMode_None; mode <= AutomationElementMode_Full; mode++)
    for (supported = 0; supported < 2; supported++)
    for (flags = 0; flags < 4; flags++)
    {
        const BOOL pattern_requested = !!(flags & 1), property_requested = !!(flags & 2);
        const BOOL can_get_current = mode == AutomationElementMode_Full || (pattern_requested && supported);
        const BOOL can_get_cached = pattern_requested && (supported || mode == AutomationElementMode_Full);

        request = create_cache_request(uia, TreeScope_Element, mode);
        if (!request)
            continue;

        Root.support_toggle = supported;
        supplied_toggle_state = ToggleState_On;
        toggle_result = S_OK;
        if (pattern_requested)
        {
            hr = IUIAutomationCacheRequest_AddPattern(request, -1);
            ok(hr == E_INVALIDARG, "Adding negative pattern ID returned %#lx\n", hr);
            hr = IUIAutomationCacheRequest_AddPattern(request, 10099);
            ok(hr == E_INVALIDARG, "Adding unknown pattern ID returned %#lx\n", hr);
            hr = IUIAutomationCacheRequest_AddPattern(request, UIA_TogglePatternId);
            ok(hr == S_OK, "Adding Toggle pattern returned %#lx\n", hr);
            hr = IUIAutomationCacheRequest_AddPattern(request, UIA_TogglePatternId);
            ok(hr == S_OK, "Adding Toggle pattern twice returned %#lx\n", hr);
        }
        if (property_requested)
        {
            hr = IUIAutomationCacheRequest_AddProperty(request, UIA_ToggleToggleStatePropertyId);
            ok(hr == S_OK, "Adding Toggle state property returned %#lx\n", hr);
        }

        clone = NULL;
        hr = IUIAutomationCacheRequest_Clone(request, &clone);
        ok(hr == S_OK && clone, "Cloning a pattern request returned %#lx, %p\n", hr, clone);
        if (clone)
        {
            hr = IUIAutomationCacheRequest_AddPattern(request, UIA_InvokePatternId);
            ok(hr == S_OK, "Adding Invoke to original request returned %#lx\n", hr);
            IUIAutomationCacheRequest_Release(request);
            request = clone;
        }
        cached = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        ok(hr == S_OK && cached, "Building pattern cache (mode %u, supported %u, flags %u) returned %#lx, %p\n",
                mode, supported, flags, hr, cached);
        IUIAutomationCacheRequest_Release(request);
        if (!cached)
            continue;

        supplied_toggle_state = ToggleState_Off;
        check_cached_toggle(cached, FALSE, can_get_cached ? S_OK :
                mode == AutomationElementMode_Full ? E_INVALIDARG : E_FAIL, pattern_requested && supported,
                property_requested);
        check_cached_toggle(cached, TRUE, can_get_current ? S_OK : E_FAIL, can_get_current && supported,
                property_requested);
        if (pattern_requested && supported)
        {
            Root.support_toggle = FALSE;
            check_cached_toggle(cached, FALSE, S_OK, TRUE, property_requested);
        }
        IUIAutomationElement_Release(cached);
    }
    Root.support_toggle = FALSE;
    IUIAutomationElement_Release(element);
}

static void test_pattern_cache_wire(HWND hwnd)
{
    PROPERTYID properties[] = {UIA_ToggleToggleStatePropertyId};
    PATTERNID patterns[] = {UIA_InvokePatternId, UIA_TogglePatternId};
    struct UiaCondition condition = {ConditionType_True};
    struct UiaCacheRequest request = {&condition, TreeScope_Element, properties, 1, patterns, 2};
    const VARTYPE handle_type = sizeof(void *) == 8 ? VT_I8 : VT_I4;
    BOOL (WINAPI *pattern_release)(HUIAPATTERNOBJECT);
    HUIANODE node = NULL, cached_node = NULL;
    unsigned int mode, supported;
    SAFEARRAY *cache;
    LONG idx[2], upper;
    VARIANT value;
    HRESULT hr;
    BSTR tree;

    pattern_release = (void *)GetProcAddress(GetModuleHandleW(L"uiautomationcore.dll"), "UiaPatternRelease");
    ok(!!pattern_release, "UiaPatternRelease was not exported\n");
    set_tree(hwnd, FALSE);
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Getting raw node for pattern cache returned %#lx, %p\n", hr, node);
    if (!node)
        return;

    for (mode = AutomationElementMode_None; mode <= AutomationElementMode_Full; mode++)
    for (supported = 0; supported < 2; supported++)
    {
        const BOOL expected_node = supported || mode == AutomationElementMode_Full;

        request.automationElementMode = mode;
        Root.support_toggle = supported;
        supplied_toggle_state = ToggleState_On;
        cache = NULL;
        tree = NULL;
        hr = UiaGetUpdatedCache(node, &request, NormalizeState_None, NULL, &cache, &tree);
        ok(hr == S_OK && cache && tree && !wcscmp(tree, L"P)"), "Updating raw cache returned %#lx, %p, %p\n",
                hr, cache, tree);
        SysFreeString(tree);
        if (!cache)
            continue;

        upper = -1;
        hr = SafeArrayGetUBound(cache, 2, &upper);
        ok(hr == S_OK && upper == 3, "Raw cache column bound returned %#lx, %ld\n", hr, upper);
        idx[0] = 0;
        for (idx[1] = 0; idx[1] <= upper && idx[1] < 4; idx[1]++)
        {
            static const VARTYPE unsupported[] = {VT_EMPTY, VT_UNKNOWN, VT_EMPTY, VT_EMPTY};
            VARTYPE expected_type = unsupported[idx[1]];

            if ((!idx[1] && expected_node) || (idx[1] == 3 && supported))
                expected_type = handle_type;
            else if (idx[1] == 1 && supported)
                expected_type = VT_I4;

            VariantInit(&value);
            hr = SafeArrayGetElement(cache, idx, &value);
            ok(hr == S_OK && V_VT(&value) == expected_type, "Raw cache column %ld returned %#lx, VT %u, expected %u\n",
                    idx[1], hr, V_VT(&value), expected_type);
            if (!idx[1] && V_VT(&value) == handle_type)
            {
                hr = UiaHUiaNodeFromVariant(&value, &cached_node);
                ok(hr == S_OK && UiaNodeRelease(cached_node), "Releasing cached node returned %#lx\n", hr);
            }
            else if (idx[1] == 1 && V_VT(&value) == VT_I4)
                ok(V_I4(&value) == ToggleState_On, "Raw cached Toggle state returned %ld\n", V_I4(&value));
            else if (idx[1] == 3 && V_VT(&value) == handle_type && pattern_release)
            {
                UINT_PTR token = handle_type == VT_I8 ? V_I8(&value) : (UINT32)V_I4(&value);

                ok(pattern_release((HUIAPATTERNOBJECT)token), "Releasing the cached Toggle handle failed\n");
            }
            VariantClear(&value);
        }
        SafeArrayDestroy(cache);
    }

    patterns[1] = 10099;
    cache = NULL;
    tree = NULL;
    hr = UiaGetUpdatedCache(node, &request, NormalizeState_None, NULL, &cache, &tree);
    ok(hr == E_INVALIDARG && !cache && !tree, "Caching an invalid pattern returned %#lx, %p, %p\n", hr, cache, tree);
    SafeArrayDestroy(cache);
    SysFreeString(tree);
    UiaNodeRelease(node);
    Root.support_toggle = FALSE;
}

static void test_native_pattern_actions(HWND hwnd)
{
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *pattern_from_variant)(VARIANT *, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *invoke)(HUIAPATTERNOBJECT), (WINAPI *toggle)(HUIAPATTERNOBJECT);
    HRESULT (WINAPI *do_default_action)(HUIAPATTERNOBJECT);
    HRESULT (WINAPI *get_accessible)(HUIAPATTERNOBJECT, IAccessible **);
    HRESULT (WINAPI *select)(HUIAPATTERNOBJECT, LONG), (WINAPI *set_value)(HUIAPATTERNOBJECT, LPCWSTR);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    static const HRESULT results[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL, UIA_E_ELEMENTNOTENABLED};
    PATTERNID patterns[] = {UIA_InvokePatternId, UIA_TogglePatternId};
    struct UiaCondition condition = {ConditionType_True};
    struct UiaCacheRequest request = {&condition, TreeScope_Element, NULL, 0, patterns, ARRAY_SIZE(patterns)};
    HUIAPATTERNOBJECT live[3] = {0}, cached[2] = {0}, pattern = NULL;
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HUIANODE node = NULL, cached_node = NULL;
    IAccessible *accessible = NULL;
    SAFEARRAY *cache = NULL;
    BSTR tree = NULL;
    unsigned int i;
    LONG index[] = {0, 0};
    VARIANT value;
    HRESULT hr;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    pattern_from_variant = (void *)GetProcAddress(module, "UiaHPatternObjectFromVariant");
    invoke = (void *)GetProcAddress(module, "InvokePattern_Invoke");
    toggle = (void *)GetProcAddress(module, "TogglePattern_Toggle");
    do_default_action = (void *)GetProcAddress(module, "LegacyIAccessiblePattern_DoDefaultAction");
    get_accessible = (void *)GetProcAddress(module, "LegacyIAccessiblePattern_GetIAccessible");
    select = (void *)GetProcAddress(module, "LegacyIAccessiblePattern_Select");
    set_value = (void *)GetProcAddress(module, "LegacyIAccessiblePattern_SetValue");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    ok(get_pattern && pattern_from_variant && invoke && toggle && do_default_action && get_accessible &&
            select && set_value && release_pattern, "Missing a native pattern export\n");
    if (!get_pattern || !pattern_from_variant || !invoke || !toggle || !do_default_action || !get_accessible ||
            !select || !set_value || !release_pattern)
        return;

    set_tree(hwnd, FALSE);
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Obtaining a native pattern source returned %#lx, %p\n", hr, node);
    if (!node)
        return;

    _SEH2_TRY
    {
        hr = get_pattern(node, UIA_InvokePatternId, &pattern);
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        hr = E_NOTIMPL;
    }
    _SEH2_END;
    ok(hr == S_OK && !pattern, "Looking up unsupported Invoke returned %#lx, %p\n", hr, pattern);
    if (hr == E_NOTIMPL)
        goto done;
    if (pattern)
        release_pattern(pattern);

    pattern = (HUIAPATTERNOBJECT)(UINT_PTR)1;
    hr = get_pattern(node, -1, &pattern);
    ok(hr == E_INVALIDARG && !pattern, "Looking up an unknown pattern returned %#lx, %p\n", hr, pattern);

    Root.support_invoke = Root.support_toggle = Root.support_legacy = TRUE;
    for (i = 0; i < ARRAY_SIZE(patterns); i++)
    {
        hr = get_pattern(node, patterns[i], &live[i]);
        ok(hr == S_OK && live[i], "Looking up pattern %d returned %#lx, %p\n", patterns[i], hr, live[i]);
    }
    hr = get_pattern(node, UIA_LegacyIAccessiblePatternId, &live[2]);
    ok(hr == S_OK && live[2], "Looking up LegacyIAccessible returned %#lx, %p\n", hr, live[2]);

    request.automationElementMode = AutomationElementMode_None;
    hr = UiaGetUpdatedCache(node, &request, NormalizeState_None, NULL, &cache, &tree);
    ok(hr == S_OK && cache, "Obtaining native cached patterns returned %#lx, %p\n", hr, cache);
    if (cache)
    {
        VariantInit(&value);
        if (SUCCEEDED(SafeArrayGetElement(cache, index, &value)) && V_VT(&value) != VT_EMPTY &&
                SUCCEEDED(UiaHUiaNodeFromVariant(&value, &cached_node)))
            UiaNodeRelease(cached_node);
        VariantClear(&value);

        for (i = 0; i < ARRAY_SIZE(patterns); i++)
        {
            index[1] = i + 1;
            VariantInit(&value);
            hr = SafeArrayGetElement(cache, index, &value);
            ok(hr == S_OK, "Reading the cached pattern %d returned %#lx\n", patterns[i], hr);
            if (SUCCEEDED(hr))
            {
                hr = pattern_from_variant(&value, &cached[i]);
                ok(hr == S_OK && cached[i], "Converting the cached pattern %d returned %#lx, %p\n",
                        patterns[i], hr, cached[i]);
            }
            VariantClear(&value);
        }
        SafeArrayDestroy(cache);
    }
    SysFreeString(tree);

    UiaNodeRelease(node);
    node = NULL;
    Root.support_invoke = Root.support_toggle = Root.support_legacy = FALSE;
    if (live[0] && live[1] && live[2] && cached[0] && cached[1])
    {
        for (i = 0; i < ARRAY_SIZE(results); i++)
        {
            invoke_result = toggle_result = legacy_action_result = results[i];
            invoke_calls = toggle_calls = legacy_default_calls = 0;
            legacy_select_flags = 0;
            legacy_set_value[0] = 0;

            hr = invoke(live[0]);
            ok(hr == results[i] && invoke_calls == 1, "Live Invoke returned %#lx, calls %ld\n", hr, invoke_calls);
            hr = invoke(cached[0]);
            ok(hr == results[i] && invoke_calls == 2, "Cached Invoke returned %#lx, calls %ld\n", hr, invoke_calls);
            hr = toggle(live[1]);
            ok(hr == results[i] && toggle_calls == 1, "Live Toggle returned %#lx, calls %ld\n", hr, toggle_calls);
            hr = toggle(cached[1]);
            ok(hr == results[i] && toggle_calls == 2, "Cached Toggle returned %#lx, calls %ld\n", hr, toggle_calls);
            hr = do_default_action(live[2]);
            ok(hr == results[i] && legacy_default_calls == 1, "Native default action returned %#lx, calls %u\n",
                    hr, legacy_default_calls);
            hr = select(live[2], SELFLAG_TAKEFOCUS);
            ok(hr == results[i] && legacy_select_flags == SELFLAG_TAKEFOCUS,
                    "Native select returned %#lx, flags %#lx\n", hr, legacy_select_flags);
            hr = set_value(live[2], L"native value");
            ok(hr == results[i] && !wcscmp(legacy_set_value, L"native value"),
                    "Native SetValue returned %#lx with value %s\n", hr, wine_dbgstr_w(legacy_set_value));
        }
        hr = get_accessible(live[2], &accessible);
        ok(hr == S_FALSE && !accessible, "Native GetIAccessible returned %#lx, %p\n", hr, accessible);
        if (accessible)
            IAccessible_Release(accessible);
        invoke_result = toggle_result = legacy_action_result = S_OK;
    }

    for (i = 0; i < ARRAY_SIZE(live); i++)
        if (live[i])
            ok(release_pattern(live[i]), "Release of live pattern %u failed\n", i);
    for (i = 0; i < ARRAY_SIZE(cached); i++)
        if (cached[i])
            ok(release_pattern(cached[i]), "Release of cached pattern %u failed\n", i);

done:
    if (node)
        UiaNodeRelease(node);
}

static void test_mixed_cached_patterns(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *element = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request;
    IUnknown *pattern;
    unsigned int mode, supported, requested;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    Root.support_toggle = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting root for mixed pattern cache returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    for (mode = AutomationElementMode_None; mode <= AutomationElementMode_Full; mode++)
    for (supported = 0; supported < 2; supported++)
    for (requested = 0; requested < 2; requested++)
    {
        request = create_cache_request(uia, TreeScope_Element, mode);
        if (!request)
            continue;

        Root.support_invoke = supported;
        hr = IUIAutomationCacheRequest_AddPattern(request, UIA_TogglePatternId);
        ok(hr == S_OK, "Adding the supported Toggle pattern returned %#lx\n", hr);
        if (requested)
        {
            hr = IUIAutomationCacheRequest_AddPattern(request, UIA_InvokePatternId);
            ok(hr == S_OK, "Adding Invoke to the mixed cache request returned %#lx\n", hr);
        }
        cached = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        ok(hr == S_OK && cached, "Building mixed pattern cache (mode %u) returned %#lx, %p\n", mode, hr, cached);
        IUIAutomationCacheRequest_Release(request);
        if (!cached)
            continue;

        pattern = NULL;
        hr = IUIAutomationElement_GetCachedPattern(cached, UIA_InvokePatternId, &pattern);
        ok(hr == (requested ? S_OK : E_INVALIDARG) && !!pattern == (requested && supported),
                "Mixed cache Invoke (mode %u, supported %u, requested %u) returned %#lx, %p\n",
                mode, supported, requested, hr, pattern);
        if (pattern)
            IUnknown_Release(pattern);

        pattern = NULL;
        hr = IUIAutomationElement_GetCurrentPattern(cached, UIA_InvokePatternId, &pattern);
        ok(hr == S_OK && !!pattern == supported,
                "Mixed cache current Invoke (mode %u, supported %u, requested %u) returned %#lx, %p\n",
                mode, supported, requested, hr, pattern);
        if (pattern)
            IUnknown_Release(pattern);

        pattern = NULL;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_TogglePatternId, &IID_IUIAutomationInvokePattern,
                (void **)&pattern);
        ok(hr == E_NOINTERFACE && !pattern, "Getting cached Toggle with the Invoke IID returned %#lx, %p\n", hr, pattern);
        if (pattern)
            IUnknown_Release(pattern);
        hr = IUIAutomationElement_GetCurrentPattern(cached, 10099, &pattern);
        ok(hr == E_INVALIDARG, "Getting an unknown current pattern returned %#lx\n", hr);
        IUIAutomationElement_Release(cached);
    }

    IUIAutomationElement_Release(element);

done:
    Root.support_toggle = Root.support_invoke = FALSE;
}

static HANDLE cached_pattern_event;
static HRESULT event_pattern_result;
static BOOL event_has_pattern;
static EVENTID cached_pattern_event_id;

static HRESULT WINAPI cache_event_qi(IUIAutomationEventHandler *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationEventHandler))
        return E_NOINTERFACE;
    *out = iface;
    IUIAutomationEventHandler_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI cache_event_addref(IUIAutomationEventHandler *iface)
{
    return 2;
}

static ULONG WINAPI cache_event_release(IUIAutomationEventHandler *iface)
{
    return 1;
}

static HRESULT WINAPI cache_event_invoke(IUIAutomationEventHandler *iface, IUIAutomationElement *element, EVENTID event)
{
    IUnknown *pattern = NULL;

    event_pattern_result = IUIAutomationElement_GetCachedPattern(element, UIA_TogglePatternId, &pattern);
    event_has_pattern = !!pattern;
    cached_pattern_event_id = event;
    if (pattern)
        IUnknown_Release(pattern);
    SetEvent(cached_pattern_event);
    return S_OK;
}

static IUIAutomationEventHandlerVtbl cache_event_vtbl =
{
    cache_event_qi, cache_event_addref, cache_event_release, cache_event_invoke
};
static IUIAutomationEventHandler cache_event_handler = {&cache_event_vtbl};

static DWORD wait_for_uia_test_event(HANDLE event, DWORD timeout)
{
    ULONGLONG deadline = GetTickCount64() + timeout;
    DWORD result;
    MSG msg;

    do
    {
        result = MsgWaitForMultipleObjects(1, &event, FALSE, 100, QS_ALLINPUT);
        if (result == WAIT_OBJECT_0 || result == WAIT_FAILED)
            return result;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    while (GetTickCount64() < deadline);
    return WAIT_TIMEOUT;
}

static void check_pattern_cache_child(IUIAutomationElement *element, unsigned int child)
{
    IUnknown *pattern = NULL;
    HRESULT hr;

    check_cached_name(element, child ? L"Child2" : L"Child1");
    hr = IUIAutomationElement_GetCachedPattern(element, UIA_TogglePatternId, &pattern);
    ok(hr == S_OK && !!pattern == !child, "Child %u cached Toggle returned %#lx, %p\n", child, hr, pattern);
    if (pattern)
        IUnknown_Release(pattern);
    pattern = NULL;
    hr = IUIAutomationElement_GetCachedPattern(element, UIA_InvokePatternId, &pattern);
    ok(hr == S_OK && !!pattern == !!child, "Child %u cached Invoke returned %#lx, %p\n", child, hr, pattern);
    if (pattern)
        IUnknown_Release(pattern);
}

static void test_pattern_cache_paths(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *root = NULL, *child = NULL;
    IUIAutomationElementArray *children = NULL;
    IUIAutomationCacheRequest *request;
    IUIAutomationCondition *condition = NULL;
    IUIAutomationTreeWalker *walker = NULL;
    HRESULT hr;
    int count, i;

    set_tree(hwnd, TRUE);
    Root.support_toggle = Child1.support_toggle = TRUE;
    Child2.support_invoke = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting root for pattern cache paths returned %#lx, %p\n", hr, root);
    if (!root)
        return;

    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_Full);
    if (!request)
        goto done;
    hr = IUIAutomationCacheRequest_AddPattern(request, UIA_TogglePatternId);
    ok(hr == S_OK, "Adding Toggle for cache paths returned %#lx\n", hr);
    hr = IUIAutomationCacheRequest_AddPattern(request, UIA_InvokePatternId);
    ok(hr == S_OK, "Adding Invoke for cache paths returned %#lx\n", hr);
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_NamePropertyId);
    ok(hr == S_OK, "Adding Name for cache paths returned %#lx\n", hr);

    hr = IUIAutomation_CreateTrueCondition(uia, &condition);
    ok(hr == S_OK && condition, "Getting the regular true condition returned %#lx, %p\n", hr, condition);
    if (condition)
    {
        hr = IUIAutomationElement_FindAllBuildCache(root, TreeScope_Children, condition, request, &children);
        ok(hr == S_OK && children, "Building a multirow pattern cache returned %#lx, %p\n", hr, children);
        if (children)
        {
            hr = IUIAutomationElementArray_get_Length(children, &count);
            ok(hr == S_OK && count == 2, "Getting the multirow cache length returned %#lx, %d\n", hr, count);
            for (i = 0; i < 2 && i < count; i++)
            {
                child = NULL;
                hr = IUIAutomationElementArray_GetElement(children, i, &child);
                ok(hr == S_OK && child, "Getting cached child %d returned %#lx, %p\n", i, hr, child);
                if (child)
                {
                    check_pattern_cache_child(child, i);
                    IUIAutomationElement_Release(child);
                }
            }
            IUIAutomationElementArray_Release(children);
        }

        hr = IUIAutomation_CreateTreeWalker(uia, condition, &walker);
        ok(hr == S_OK && walker, "Creating a pattern cache tree walker returned %#lx, %p\n", hr, walker);
        if (walker)
        {
            child = NULL;
            hr = IUIAutomationTreeWalker_GetFirstChildElementBuildCache(walker, root, request, &child);
            ok(hr == S_OK && child, "Navigating to a cached child returned %#lx, %p\n", hr, child);
            if (child)
            {
                check_pattern_cache_child(child, 0);
                IUIAutomationElement_Release(child);
            }
            IUIAutomationTreeWalker_Release(walker);
        }
        IUIAutomationCondition_Release(condition);
    }

    cached_pattern_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(cached_pattern_event != NULL, "Creating the cache event synchronization failed\n");
    if (cached_pattern_event)
    {
        hr = IUIAutomation_AddAutomationEventHandler(uia, UIA_Invoke_InvokedEventId, root, TreeScope_Element,
                request, &cache_event_handler);
        ok(hr == S_OK, "Registering the cached pattern event handler returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            DWORD wait;

            hr = UiaRaiseAutomationEvent(&Root.IRawElementProviderSimple_iface, UIA_Invoke_InvokedEventId);
            ok(hr == S_OK, "Raising the cached pattern event returned %#lx\n", hr);
            wait = wait_for_uia_test_event(cached_pattern_event, 5000);
            ok(wait == WAIT_OBJECT_0, "Waiting for the cached pattern event returned %#lx\n", wait);
            if (wait == WAIT_OBJECT_0)
                ok(cached_pattern_event_id == UIA_Invoke_InvokedEventId && event_pattern_result == S_OK && event_has_pattern,
                        "Cached pattern event returned %d, %#lx, %d\n",
                        cached_pattern_event_id, event_pattern_result, event_has_pattern);
            hr = IUIAutomation_RemoveAutomationEventHandler(uia, UIA_Invoke_InvokedEventId, root, &cache_event_handler);
            ok(hr == S_OK, "Removing the cached pattern event handler returned %#lx\n", hr);
        }

        CloseHandle(cached_pattern_event);
    }

    IUIAutomationCacheRequest_Release(request);

done:
    IUIAutomationElement_Release(root);
}

static void test_expand_collapse_provider(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT results[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL, E_OUTOFMEMORY, UIA_E_TIMEOUT,
            UIA_E_INVALIDOPERATION, UIA_E_ELEMENTNOTAVAILABLE};
    const PROPERTYID property = UIA_ExpandCollapseExpandCollapseStatePropertyId;
    IUIAutomationExpandCollapsePattern *pattern = NULL;
    IUIAutomationElement *element = NULL;
    enum ExpandCollapseState state;
    VARTYPE type;
    VARIANT value;
    unsigned int i;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    Root.support_expand_collapse = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the ExpandCollapse element returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    VariantInit(&value);
    hr = IUIAutomationElement_GetCurrentPropertyValue(element, UIA_IsExpandCollapsePatternAvailablePropertyId, &value);
    ok(hr == S_OK && V_VT(&value) == VT_BOOL && V_BOOL(&value) == VARIANT_TRUE,
            "Reading pattern availability returned %#lx, VT %u\n", hr, V_VT(&value));
    VariantClear(&value);

    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_ExpandCollapsePatternId,
            &IID_IUIAutomationExpandCollapsePattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting the current ExpandCollapse pattern returned %#lx, %p\n", hr, pattern);
    if (!pattern)
        goto done;

    for (i = 0; i < ARRAY_SIZE(results); i++)
    {
        const BOOL state_error = results[i] == UIA_E_INVALIDOPERATION || results[i] == UIA_E_ELEMENTNOTAVAILABLE;

        expand_collapse_action_result = expand_collapse_state_result = results[i];
        supplied_expand_collapse_state = ExpandCollapseState_Expanded;
        expand_calls = collapse_calls = expand_collapse_state_calls = 0;

        hr = IUIAutomationExpandCollapsePattern_Expand(pattern);
        ok(hr == (SUCCEEDED(results[i]) ? S_OK : results[i]) && expand_calls == 1,
                "Expand for %#lx returned %#lx, calls %ld\n", results[i], hr, expand_calls);
        hr = IUIAutomationExpandCollapsePattern_Collapse(pattern);
        ok(hr == (SUCCEEDED(results[i]) ? S_OK : results[i]) && collapse_calls == 1,
                "Collapse for %#lx returned %#lx, calls %ld\n", results[i], hr, collapse_calls);

        state = 1234;
        hr = IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pattern, &state);
        ok(expand_collapse_state_calls == 1, "Reading the current state made %ld calls\n", expand_collapse_state_calls);
        if (state_error)
            ok(hr == results[i] && state == 1234, "Current state error %#lx returned %#lx, %u\n", results[i], hr, state);
        else
            ok(hr == S_OK && state == (SUCCEEDED(results[i]) ? ExpandCollapseState_Expanded : ExpandCollapseState_LeafNode),
                    "Current state for %#lx returned %#lx, %u\n", results[i], hr, state);

        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, property, TRUE, &value);
        type = SUCCEEDED(results[i]) ? VT_I4 : state_error ? VT_EMPTY : VT_UNKNOWN;
        ok(hr == (state_error ? results[i] : S_OK) && V_VT(&value) == type,
                "Generic state for %#lx returned %#lx, VT %u\n", results[i], hr, V_VT(&value));
        if (V_VT(&value) == VT_I4)
            ok(V_I4(&value) == ExpandCollapseState_Expanded, "Unexpected generic state %ld\n", V_I4(&value));
        VariantClear(&value);
    }
    IUIAutomationExpandCollapsePattern_Release(pattern);

    Root.support_expand_collapse = FALSE;
    VariantInit(&value);
    hr = IUIAutomationElement_GetCurrentPropertyValue(element, property, &value);
    ok(hr == S_OK && V_VT(&value) == VT_I4 && V_I4(&value) == ExpandCollapseState_LeafNode,
            "Default ExpandCollapse state returned %#lx, VT %u\n", hr, V_VT(&value));
    VariantClear(&value);

done:
    if (element)
        IUIAutomationElement_Release(element);
    Root.support_expand_collapse = FALSE;
    expand_collapse_action_result = expand_collapse_state_result = S_OK;
}

static void test_expand_collapse_cache(IUIAutomation *uia, HWND hwnd)
{
    const PROPERTYID property = UIA_ExpandCollapseExpandCollapseStatePropertyId;
    IUIAutomationExpandCollapsePattern *pattern;
    IUIAutomationElement *element = NULL, *cached;
    IUIAutomationCacheRequest *request;
    enum ExpandCollapseState state;
    VARIANT value;
    unsigned int mode, state_requested;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    Root.support_expand_collapse = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the expand cache source returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    for (mode = AutomationElementMode_None; mode <= AutomationElementMode_Full; mode++)
    for (state_requested = 0; state_requested < 2; state_requested++)
    {
        request = create_cache_request(uia, TreeScope_Element, mode);
        if (!request)
            continue;
        hr = IUIAutomationCacheRequest_AddPattern(request, UIA_ExpandCollapsePatternId);
        ok(hr == S_OK, "Requesting ExpandCollapse returned %#lx\n", hr);
        if (state_requested)
        {
            hr = IUIAutomationCacheRequest_AddProperty(request, property);
            ok(hr == S_OK, "Requesting the ExpandCollapse state returned %#lx\n", hr);
        }

        supplied_expand_collapse_state = ExpandCollapseState_PartiallyExpanded;
        cached = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        ok(hr == S_OK && cached, "Building the ExpandCollapse cache returned %#lx, %p\n", hr, cached);
        if (!cached)
            continue;

        pattern = NULL;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_ExpandCollapsePatternId,
                &IID_IUIAutomationExpandCollapsePattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Getting cached ExpandCollapse returned %#lx, %p\n", hr, pattern);
        IUIAutomationElement_Release(cached);
        if (!pattern)
            continue;

        supplied_expand_collapse_state = ExpandCollapseState_LeafNode;
        state = 1234;
        hr = IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pattern, &state);
        ok(hr == S_OK && state == ExpandCollapseState_LeafNode, "Current state on a cached pattern returned %#lx, %u\n", hr, state);
        state = 1234;
        hr = IUIAutomationExpandCollapsePattern_get_CachedExpandCollapseState(pattern, &state);
        ok(hr == (state_requested ? S_OK : E_INVALIDARG) &&
                state == (state_requested ? ExpandCollapseState_PartiallyExpanded : 1234),
                "Cached state (mode %u, requested %u) returned %#lx, %u\n", mode, state_requested, hr, state);

        Root.support_expand_collapse = FALSE;
        state = 1234;
        hr = IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pattern, &state);
        ok(hr == S_OK && state == ExpandCollapseState_LeafNode, "State with no live pattern returned %#lx, %u\n", hr, state);
        expand_collapse_action_result = S_FALSE;
        expand_calls = 0;
        hr = IUIAutomationExpandCollapsePattern_Expand(pattern);
        ok(hr == S_OK && expand_calls == 1, "Action from cached ExpandCollapse returned %#lx, calls %ld\n", hr, expand_calls);
        IUIAutomationExpandCollapsePattern_Release(pattern);
        Root.support_expand_collapse = TRUE;
    }

    Root.support_expand_collapse = FALSE;
    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (request)
    {
        hr = IUIAutomationCacheRequest_AddProperty(request, property);
        ok(hr == S_OK, "Requesting default ExpandCollapse state returned %#lx\n", hr);
        cached = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        ok(hr == S_OK && cached, "Caching default ExpandCollapse state returned %#lx, %p\n", hr, cached);
        if (cached)
        {
            VariantInit(&value);
            hr = IUIAutomationElement_GetCachedPropertyValue(cached, property, &value);
            ok(hr == S_OK && V_VT(&value) == VT_I4 && V_I4(&value) == ExpandCollapseState_LeafNode,
                    "Cached default ExpandCollapse state returned %#lx, VT %u\n", hr, V_VT(&value));
            VariantClear(&value);
            IUIAutomationElement_Release(cached);
        }
    }
    IUIAutomationElement_Release(element);

done:
    Root.support_expand_collapse = FALSE;
    expand_collapse_action_result = S_OK;
}

static void test_combo_box_expand_collapse(IUIAutomation *uia, HWND hwnd)
{
    static const DWORD styles[] = {CBS_SIMPLE, CBS_DROPDOWN, CBS_DROPDOWNLIST};
    static const BOOL actions[] = {TRUE, TRUE, FALSE, FALSE};
    IUIAutomationExpandCollapsePattern *pattern;
    IUIAutomationElement *element;
    enum ExpandCollapseState state;
    unsigned int i, j;
    HWND combo;
    HRESULT hr;

    for (i = 0; i < ARRAY_SIZE(styles); i++)
    {
        combo = CreateWindowW(WC_COMBOBOXW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | styles[i],
                0, 0, 120, 120, hwnd, NULL, GetModuleHandleW(NULL), NULL);
        ok(!!combo, "Creating combo box style %#lx returned error %lu\n", styles[i], GetLastError());
        if (!combo)
            continue;
        SendMessageW(combo, CB_ADDSTRING, 0, (LPARAM)L"Item");

        element = NULL;
        hr = IUIAutomation_ElementFromHandle(uia, combo, &element);
        ok(hr == S_OK && element, "Getting the combo box style %#lx returned %#lx, %p\n", styles[i], hr, element);
        if (!element)
        {
            DestroyWindow(combo);
            continue;
        }

        pattern = NULL;
        hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_ExpandCollapsePatternId,
                &IID_IUIAutomationExpandCollapsePattern, (void **)&pattern);
        ok(hr == S_OK && !!pattern == (styles[i] != CBS_SIMPLE), "Getting the combo box pattern for style %#lx returned %#lx, %p\n",
                styles[i], hr, pattern);
        IUIAutomationElement_Release(element);
        if (pattern)
        {
            state = 1234;
            hr = IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pattern, &state);
            ok(hr == S_OK && state == ExpandCollapseState_Collapsed, "Initial combo box state returned %#lx, %u\n", hr, state);
            for (j = 0; j < ARRAY_SIZE(actions); j++)
            {
                hr = actions[j] ? IUIAutomationExpandCollapsePattern_Expand(pattern) :
                        IUIAutomationExpandCollapsePattern_Collapse(pattern);
                ok(hr == S_OK && !!SendMessageW(combo, CB_GETDROPPEDSTATE, 0, 0) == actions[j],
                        "Combo box action %u returned %#lx\n", j, hr);
                state = 1234;
                hr = IUIAutomationExpandCollapsePattern_get_CurrentExpandCollapseState(pattern, &state);
                ok(hr == S_OK && state == (actions[j] ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed),
                        "Combo box state after action %u returned %#lx, %u\n", j, hr, state);
            }
            EnableWindow(combo, FALSE);
            hr = IUIAutomationExpandCollapsePattern_Expand(pattern);
            ok(hr == UIA_E_ELEMENTNOTENABLED, "Expanding the disabled combo box returned %#lx\n", hr);
            hr = IUIAutomationExpandCollapsePattern_Collapse(pattern);
            ok(hr == UIA_E_ELEMENTNOTENABLED, "Collapsing the disabled combo box returned %#lx\n", hr);
            IUIAutomationExpandCollapsePattern_Release(pattern);
        }
        DestroyWindow(combo);
    }
}

static void test_range_value_provider(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT statuses[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL, UIA_E_ELEMENTNOTENABLED,
            UIA_E_INVALIDOPERATION, UIA_E_ELEMENTNOTAVAILABLE};
    IUIAutomationRangeValuePattern *pattern = NULL;
    IUIAutomationElement *element = NULL;
    BOOL read_only;
    VARIANT v;
    HRESULT hr;
    double value;
    unsigned int i;

    set_tree(hwnd, FALSE);
    Root.support_range_value = TRUE;
    range_value = 17.5;
    range_read_only = FALSE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the RangeValue element returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    hr = IUIAutomationElement_GetCurrentPropertyValue(element, UIA_IsRangeValuePatternAvailablePropertyId, &v);
    ok(hr == S_OK && V_VT(&v) == VT_BOOL && V_BOOL(&v) == VARIANT_TRUE,
            "RangeValue availability returned %#lx, VT %u\n", hr, V_VT(&v));
    VariantClear(&v);
    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_RangeValuePatternId,
            &IID_IUIAutomationRangeValuePattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting current RangeValue returned %#lx, %p\n", hr, pattern);
    if (!pattern)
        goto done;

    for (i = 0; i < ARRAY_SIZE(statuses); i++)
    {
        const BOOL property_error = statuses[i] == UIA_E_INVALIDOPERATION || statuses[i] == UIA_E_ELEMENTNOTAVAILABLE;

        range_set_result = statuses[i];
        range_read_result = S_OK;
        range_set_calls = 0;
        hr = IUIAutomationRangeValuePattern_SetValue(pattern, 123.25);
        ok(hr == (SUCCEEDED(statuses[i]) ? S_OK : statuses[i]) && range_set_calls == 1 && range_last_set == 123.25,
                "SetValue for %#lx returned %#lx, calls %u, value %.6f\n", statuses[i], hr, range_set_calls, range_last_set);

        range_set_result = S_OK;
        range_read_result = statuses[i];
        range_set_calls = 0;
        hr = IUIAutomationRangeValuePattern_SetValue(pattern, -37.5);
        ok(hr == (property_error ? statuses[i] : SUCCEEDED(statuses[i]) ? S_OK : UIA_E_INVALIDOPERATION) &&
                range_set_calls == SUCCEEDED(statuses[i]),
                "SetValue with read-only getter status %#lx returned %#lx, calls %u\n", statuses[i], hr, range_set_calls);

        value = 1234;
        hr = IUIAutomationRangeValuePattern_get_CurrentValue(pattern, &value);
        ok(hr == (property_error ? statuses[i] : S_OK) && value == (property_error ? 1234 :
                SUCCEEDED(statuses[i]) ? 17.5 : 0.0), "Current Value for %#lx returned %#lx, %.6f\n", statuses[i], hr, value);
        read_only = 456;
        hr = IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(pattern, &read_only);
        ok(hr == (property_error ? statuses[i] : S_OK) && read_only == (property_error ? 456 : FAILED(statuses[i])),
                "Current IsReadOnly for %#lx returned %#lx, %d\n", statuses[i], hr, read_only);

        hr = IUIAutomationElement_GetCurrentPropertyValue(element, UIA_RangeValueValuePropertyId, &v);
        ok(hr == (property_error ? statuses[i] : S_OK) && V_VT(&v) == (property_error ? VT_EMPTY : VT_R8) &&
                (property_error || V_R8(&v) == (SUCCEEDED(statuses[i]) ? 17.5 : 0.0)),
                "Generic Value for %#lx returned %#lx, VT %u\n", statuses[i], hr, V_VT(&v));
        VariantClear(&v);
    }

    range_read_result = range_set_result = S_OK;
    range_read_only = TRUE;
    range_set_calls = 0;
    hr = IUIAutomationRangeValuePattern_SetValue(pattern, 25.0);
    ok(hr == UIA_E_INVALIDOPERATION && !range_set_calls, "Setting a read-only value returned %#lx, calls %u\n", hr, range_set_calls);
    IUIAutomationRangeValuePattern_Release(pattern);

done:
    if (element)
        IUIAutomationElement_Release(element);
    Root.support_range_value = FALSE;
    range_read_result = range_set_result = S_OK;
}

static void check_range_value_cache(IUIAutomationRangeValuePattern *pattern, BOOL properties_requested)
{
    const struct
    {
        double expected;
        HRESULT (WINAPI *current)(IUIAutomationRangeValuePattern *, double *);
        HRESULT (WINAPI *cached)(IUIAutomationRangeValuePattern *, double *);
    } properties[] = {
        {16.25, pattern->lpVtbl->get_CurrentValue, pattern->lpVtbl->get_CachedValue},
        {100.5, pattern->lpVtbl->get_CurrentMaximum, pattern->lpVtbl->get_CachedMaximum},
        {-20.25, pattern->lpVtbl->get_CurrentMinimum, pattern->lpVtbl->get_CachedMinimum},
        {9.5, pattern->lpVtbl->get_CurrentLargeChange, pattern->lpVtbl->get_CachedLargeChange},
        {0.25, pattern->lpVtbl->get_CurrentSmallChange, pattern->lpVtbl->get_CachedSmallChange},
    };
    static const double live[] = {-6.25, 100.5, -20.25, 9.5, 0.25};
    unsigned int i;
    BOOL read_only;
    double value;
    HRESULT hr;

    for (i = 0; i < ARRAY_SIZE(properties); i++)
    {
        value = 1234;
        hr = properties[i].current(pattern, &value);
        ok(hr == S_OK && value == live[i], "Current range property %u returned %#lx, %.6f\n", i, hr, value);
        value = 1234;
        hr = properties[i].cached(pattern, &value);
        ok(hr == (properties_requested ? S_OK : E_INVALIDARG) && value == (properties_requested ? properties[i].expected : 1234),
                "Cached range property %u returned %#lx, %.6f\n", i, hr, value);
    }
    read_only = 456;
    hr = IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(pattern, &read_only);
    ok(hr == S_OK && read_only == FALSE, "Current RangeValue IsReadOnly returned %#lx, %d\n", hr, read_only);
    read_only = 456;
    hr = IUIAutomationRangeValuePattern_get_CachedIsReadOnly(pattern, &read_only);
    ok(hr == (properties_requested ? S_OK : E_INVALIDARG) && read_only == (properties_requested ? TRUE : 456),
            "Cached RangeValue IsReadOnly returned %#lx, %d\n", hr, read_only);
}

static void test_range_value_cache(IUIAutomation *uia, HWND hwnd)
{
    static const PROPERTYID properties[] = {UIA_RangeValueValuePropertyId, UIA_RangeValueIsReadOnlyPropertyId,
            UIA_RangeValueMaximumPropertyId, UIA_RangeValueMinimumPropertyId, UIA_RangeValueLargeChangePropertyId,
            UIA_RangeValueSmallChangePropertyId};
    IUIAutomationRangeValuePattern *pattern;
    IUIAutomationCacheRequest *request;
    IUIAutomationElement *element = NULL, *cached;
    unsigned int mode, requested, i;
    HRESULT hr;
    double value;

    set_tree(hwnd, FALSE);
    Root.support_range_value = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the range cache source returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    for (mode = AutomationElementMode_None; mode <= AutomationElementMode_Full; mode++)
    for (requested = 0; requested < 2; requested++)
    {
        request = create_cache_request(uia, TreeScope_Element, mode);
        if (!request)
            continue;
        hr = IUIAutomationCacheRequest_AddPattern(request, UIA_RangeValuePatternId);
        ok(hr == S_OK, "Requesting RangeValue returned %#lx\n", hr);
        if (requested)
        {
            for (i = 0; i < ARRAY_SIZE(properties); i++)
            {
                hr = IUIAutomationCacheRequest_AddProperty(request, properties[i]);
                ok(hr == S_OK, "Requesting range property %d returned %#lx\n", properties[i], hr);
            }
        }

        range_value = 16.25;
        range_read_only = TRUE;
        cached = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        ok(hr == S_OK && cached, "Building the range cache returned %#lx, %p\n", hr, cached);
        if (!cached)
            continue;

        pattern = NULL;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_RangeValuePatternId,
                &IID_IUIAutomationRangeValuePattern, (void **)&pattern);
        IUIAutomationElement_Release(cached);
        ok(hr == S_OK && pattern, "Getting cached RangeValue returned %#lx, %p\n", hr, pattern);
        if (!pattern)
            continue;

        range_value = -6.25;
        range_read_only = FALSE;
        check_range_value_cache(pattern, requested);

        Root.support_range_value = FALSE;
        range_set_calls = 0;
        hr = IUIAutomationRangeValuePattern_SetValue(pattern, 35);
        ok(hr == UIA_E_INVALIDOPERATION && !range_set_calls, "Setting a missing current RangeValue returned %#lx, calls %u\n",
                hr, range_set_calls);
        value = 1234;
        hr = IUIAutomationRangeValuePattern_get_CurrentValue(pattern, &value);
        ok(hr == S_OK && value == 0.0, "Default current Value returned %#lx, %.6f\n", hr, value);
        IUIAutomationRangeValuePattern_Release(pattern);
        Root.support_range_value = TRUE;
    }
    IUIAutomationElement_Release(element);

done:
    Root.support_range_value = FALSE;
}

static void test_native_range_value_controls(IUIAutomation *uia, HWND hwnd)
{
    static const WCHAR *classes[] = {TRACKBAR_CLASSW, PROGRESS_CLASSW, PROGRESS_CLASSW};
    static const DWORD styles[] = {TBS_HORZ, 0, PBS_MARQUEE};
    static const struct
    {
        double input;
        HRESULT status;
        LONG position;
        unsigned int messages;
    } positions[] = {
        {40.9, S_OK, 28, 1}, {40.5, S_OK, 28, 0}, {100.3, S_OK, 100, 1}, {101, E_INVALIDARG, 100, 0},
        {-0.9, S_OK, -20, 1}, {-1, E_INVALIDARG, -20, 0},
    };
    INITCOMMONCONTROLSEX controls = {sizeof(controls), ICC_BAR_CLASSES | ICC_PROGRESS_CLASS};
    IUIAutomationRangeValuePattern *pattern;
    BOOL (WINAPI *init_controls)(const INITCOMMONCONTROLSEX *);
    IUIAutomationElement *element;
    unsigned int i, j;
    HMODULE comctl;
    BOOL read_only;
    double value;
    HRESULT hr;
    HWND control;

    comctl = LoadLibraryW(L"comctl32.dll");
    ok(!!comctl, "Loading comctl32 returned error %lu\n", GetLastError());
    if (!comctl)
        return;
    init_controls = (void *)GetProcAddress(comctl, "InitCommonControlsEx");
    if (!init_controls || !init_controls(&controls))
    {
        ok(FALSE, "Initializing the range controls returned error %lu\n", GetLastError());
        FreeLibrary(comctl);
        return;
    }

    for (i = 0; i < ARRAY_SIZE(classes); i++)
    {
        const LONG progress_position = i == 1 ? 32 : 0;

        control = CreateWindowW(classes[i], L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | styles[i],
                0, 0, 120, 32, hwnd, NULL, GetModuleHandleW(NULL), NULL);
        ok(!!control, "Creating range control %u returned error %lu\n", i, GetLastError());
        if (!control)
            continue;
        if (!i)
        {
            watched_trackbar = control;
            SendMessageW(control, TBM_SETRANGEMIN, FALSE, -20);
            SendMessageW(control, TBM_SETRANGEMAX, FALSE, 100);
            SendMessageW(control, TBM_SETLINESIZE, 0, 3);
            SendMessageW(control, TBM_SETPOS, TRUE, 27);
        }
        else if (i == 1)
        {
            SendMessageW(control, PBM_SETRANGE32, -20, 100);
            SendMessageW(control, PBM_SETPOS, progress_position, 0);
        }

        element = NULL;
        pattern = NULL;
        hr = IUIAutomation_ElementFromHandle(uia, control, &element);
        ok(hr == S_OK && element, "Getting range control %u returned %#lx, %p\n", i, hr, element);
        if (element)
        {
            hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_RangeValuePatternId,
                    &IID_IUIAutomationRangeValuePattern, (void **)&pattern);
            ok(hr == S_OK && pattern, "Getting RangeValue from control %u returned %#lx, %p\n", i, hr, pattern);
            IUIAutomationElement_Release(element);
        }
        if (pattern)
        {
            read_only = FALSE;
            hr = IUIAutomationRangeValuePattern_get_CurrentIsReadOnly(pattern, &read_only);
            ok(hr == S_OK && read_only == !!i, "Control %u read-only returned %#lx, %d\n", i, hr, read_only);
            value = 1234;
            hr = IUIAutomationRangeValuePattern_get_CurrentValue(pattern, &value);
            ok(hr == S_OK && value == (i ? progress_position : 39.0), "Control %u value returned %#lx, %.6f\n", i, hr, value);
            hr = IUIAutomationRangeValuePattern_get_CurrentMinimum(pattern, &value);
            ok(hr == S_OK && value == (i == 1 ? -20.0 : 0.0), "Control %u minimum returned %#lx, %.6f\n", i, hr, value);
            hr = IUIAutomationRangeValuePattern_get_CurrentMaximum(pattern, &value);
            ok(hr == S_OK && value == 100.0, "Control %u maximum returned %#lx, %.6f\n", i, hr, value);
            hr = IUIAutomationRangeValuePattern_get_CurrentSmallChange(pattern, &value);
            ok(hr == S_OK && (i ? isnan(value) : value == 2.5), "Control %u small change returned %#lx, %.6f\n", i, hr, value);
            hr = IUIAutomationRangeValuePattern_get_CurrentLargeChange(pattern, &value);
            ok(hr == S_OK && (i ? isnan(value) : value == 0.0), "Control %u large change returned %#lx, %.6f\n", i, hr, value);

            if (!i)
            {
                for (j = 0; j < ARRAY_SIZE(positions); j++)
                {
                    LONG position;

                    trackbar_scroll_calls = trackbar_scroll_code = 0;
                    hr = IUIAutomationRangeValuePattern_SetValue(pattern, positions[j].input);
                    position = SendMessageW(control, TBM_GETPOS, 0, 0);
                    ok(hr == positions[j].status && position == positions[j].position &&
                            trackbar_scroll_calls == positions[j].messages &&
                            (!trackbar_scroll_calls || trackbar_scroll_code == TB_ENDTRACK),
                            "Trackbar case %u returned %#lx, position %ld, messages %u, code %u\n",
                            j, hr, position, trackbar_scroll_calls, trackbar_scroll_code);
                }
                EnableWindow(control, FALSE);
                hr = IUIAutomationRangeValuePattern_SetValue(pattern, 36.0);
                ok(hr == S_OK && SendMessageW(control, TBM_GETPOS, 0, 0) == 23,
                        "Setting the disabled trackbar returned %#lx\n", hr);
            }
            else
            {
                hr = IUIAutomationRangeValuePattern_SetValue(pattern, 36.0);
                ok(hr == UIA_E_INVALIDOPERATION && SendMessageW(control, PBM_GETPOS, 0, 0) == progress_position,
                        "Setting the progress control returned %#lx\n", hr);
            }
            IUIAutomationRangeValuePattern_Release(pattern);
        }
        watched_trackbar = NULL;
        DestroyWindow(control);
    }
    FreeLibrary(comctl);
}

static void test_native_expand_range_actions(HWND hwnd)
{
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *expand)(HUIAPATTERNOBJECT), (WINAPI *collapse)(HUIAPATTERNOBJECT);
    HRESULT (WINAPI *set_value)(HUIAPATTERNOBJECT, double);
    HRESULT (WINAPI *from_variant)(VARIANT *, HUIAPATTERNOBJECT *);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    static const HRESULT results[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL, UIA_E_INVALIDOPERATION,
            UIA_E_ELEMENTNOTENABLED, UIA_E_ELEMENTNOTAVAILABLE};
    PATTERNID patterns[] = {UIA_ExpandCollapsePatternId, UIA_RangeValuePatternId};
    struct UiaCondition condition = {ConditionType_True};
    struct UiaCacheRequest request = {&condition, TreeScope_Element, NULL, 0, patterns, ARRAY_SIZE(patterns)};
    HUIAPATTERNOBJECT live[2] = {0}, cached[2] = {0};
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HUIANODE node = NULL, cached_node = NULL;
    SAFEARRAY *cache = NULL;
    BSTR tree = NULL;
    LONG index[] = {0, 0};
    unsigned int i, source;
    VARIANT value;
    HRESULT hr;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    expand = (void *)GetProcAddress(module, "ExpandCollapsePattern_Expand");
    collapse = (void *)GetProcAddress(module, "ExpandCollapsePattern_Collapse");
    set_value = (void *)GetProcAddress(module, "RangeValuePattern_SetValue");
    from_variant = (void *)GetProcAddress(module, "UiaHPatternObjectFromVariant");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    ok(get_pattern && expand && collapse && set_value && from_variant && release_pattern, "Missing a native pattern action export\n");
    if (!get_pattern || !expand || !collapse || !set_value || !from_variant || !release_pattern)
        return;

    set_tree(hwnd, FALSE);
    Root.support_expand_collapse = Root.support_range_value = TRUE;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Getting the native action source returned %#lx, %p\n", hr, node);
    if (!node)
        goto done;
    for (i = 0; i < ARRAY_SIZE(patterns); i++)
    {
        hr = get_pattern(node, patterns[i], &live[i]);
        ok(hr == S_OK && live[i], "Getting live pattern %d returned %#lx, %p\n", patterns[i], hr, live[i]);
    }
    if (!live[0] || !live[1])
        goto done;

    expand_collapse_action_result = S_OK;
    _SEH2_TRY
    {
        hr = expand(live[0]);
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        hr = E_NOTIMPL;
    }
    _SEH2_END;
    ok(hr == S_OK, "Calling the native Expand action returned %#lx\n", hr);
    if (hr == E_NOTIMPL)
        goto done;

    request.automationElementMode = AutomationElementMode_None;
    hr = UiaGetUpdatedCache(node, &request, NormalizeState_None, NULL, &cache, &tree);
    ok(hr == S_OK && cache, "Getting the native action cache returned %#lx, %p\n", hr, cache);
    if (cache)
    {
        VariantInit(&value);
        if (SUCCEEDED(SafeArrayGetElement(cache, index, &value)) && V_VT(&value) != VT_EMPTY &&
                SUCCEEDED(UiaHUiaNodeFromVariant(&value, &cached_node)) && cached_node)
            UiaNodeRelease(cached_node);
        VariantClear(&value);

        for (i = 0; i < ARRAY_SIZE(patterns); i++)
        {
            index[1] = i + 1;
            VariantInit(&value);
            hr = SafeArrayGetElement(cache, index, &value);
            if (SUCCEEDED(hr))
                hr = from_variant(&value, &cached[i]);
            ok(hr == S_OK && cached[i], "Getting cached native pattern %d returned %#lx, %p\n", patterns[i], hr, cached[i]);
            VariantClear(&value);
        }
        SafeArrayDestroy(cache);
    }
    SysFreeString(tree);
    UiaNodeRelease(node);
    node = NULL;
    Root.support_expand_collapse = Root.support_range_value = FALSE;

    for (source = 0; source < 2; source++)
    {
        HUIAPATTERNOBJECT *handles = source ? cached : live;

        for (i = 0; i < ARRAY_SIZE(results); i++)
        {
            expand_collapse_action_result = range_read_result = range_set_result = results[i];
            range_read_only = TRUE;
            expand_calls = collapse_calls = range_set_calls = 0;
            range_last_set = 1234;
            if (handles[0])
            {
                hr = expand(handles[0]);
                ok(hr == results[i] && expand_calls == 1, "Native Expand (%u) for %#lx returned %#lx, calls %ld\n",
                        source, results[i], hr, expand_calls);
                hr = collapse(handles[0]);
                ok(hr == results[i] && collapse_calls == 1, "Native Collapse (%u) for %#lx returned %#lx, calls %ld\n",
                        source, results[i], hr, collapse_calls);
            }
            if (handles[1])
            {
                hr = set_value(handles[1], 223.625);
                ok(hr == results[i] && range_set_calls == 1 && range_last_set == 223.625,
                        "Native RangeValue (%u) for %#lx returned %#lx, calls %u, value %.6f\n",
                        source, results[i], hr, range_set_calls, range_last_set);
            }
        }
    }

done:
    if (node)
        UiaNodeRelease(node);
    for (i = 0; i < ARRAY_SIZE(live); i++)
    {
        if (live[i])
            ok(release_pattern(live[i]), "Releasing live pattern %u failed\n", i);
        if (cached[i])
            ok(release_pattern(cached[i]), "Releasing cached pattern %u failed\n", i);
    }
    Root.support_expand_collapse = Root.support_range_value = FALSE;
    expand_collapse_action_result = range_read_result = range_set_result = S_OK;
}

static void test_item_action_patterns(IUIAutomation *uia, HWND hwnd)
{
    static const PATTERNID patterns[] = {UIA_ScrollItemPatternId, UIA_VirtualizedItemPatternId};
    static const IID *iids[] = {&IID_IUIAutomationScrollItemPattern, &IID_IUIAutomationVirtualizedItemPattern};
    static const PROPERTYID availability[] = {UIA_IsScrollItemPatternAvailablePropertyId,
            UIA_IsVirtualizedItemPatternAvailablePropertyId};
    static const char *exports[] = {"ScrollItemPattern_ScrollIntoView", "VirtualizedItemPattern_Realize"};
    static const HRESULT results[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL, UIA_E_INVALIDOPERATION,
            UIA_E_ELEMENTNOTAVAILABLE, UIA_E_ELEMENTNOTENABLED};
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HRESULT (WINAPI *native_action)(HUIAPATTERNOBJECT);
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    IUIAutomationCacheRequest *request;
    IUIAutomationElement *element = NULL, *cached;
    IUnknown *objects[3], *missing;
    HUIAPATTERNOBJECT native;
    HUIANODE node;
    unsigned int i, j, source;
    VARIANT value;
    HRESULT hr;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the item action source returned %#lx, %p\n", hr, element);
    if (!element)
        return;

    for (i = 0; i < ARRAY_SIZE(patterns); i++)
    {
        memset(objects, 0, sizeof(objects));
        missing = NULL;
        Root.support_item_actions = FALSE;
        hr = IUIAutomationElement_GetCurrentPatternAs(element, patterns[i], iids[i], (void **)&missing);
        ok(hr == S_OK && !missing, "Getting unsupported pattern %d returned %#lx, %p\n", patterns[i], hr, missing);
        if (missing)
            IUnknown_Release(missing);

        Root.support_item_actions = TRUE;
        hr = IUIAutomationElement_GetCurrentPropertyValue(element, availability[i], &value);
        ok(hr == S_OK && V_VT(&value) == VT_BOOL && V_BOOL(&value) == VARIANT_TRUE,
                "Availability of pattern %d returned %#lx, VT %u\n", patterns[i], hr, V_VT(&value));
        VariantClear(&value);
        hr = IUIAutomationElement_GetCurrentPatternAs(element, patterns[i], iids[i], (void **)&objects[0]);
        ok(hr == S_OK && objects[0], "Getting current pattern %d returned %#lx, %p\n", patterns[i], hr, objects[0]);

        for (source = 1; source < ARRAY_SIZE(objects); source++)
        {
            request = create_cache_request(uia, TreeScope_Element,
                    source == 1 ? AutomationElementMode_None : AutomationElementMode_Full);
            if (!request)
                continue;
            hr = IUIAutomationCacheRequest_AddPattern(request, patterns[i]);
            ok(hr == S_OK, "Requesting item pattern %d returned %#lx\n", patterns[i], hr);
            cached = NULL;
            hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
            IUIAutomationCacheRequest_Release(request);
            ok(hr == S_OK && cached, "Caching item pattern %d returned %#lx, %p\n", patterns[i], hr, cached);
            if (!cached)
                continue;
            hr = IUIAutomationElement_GetCachedPatternAs(cached, patterns[i], iids[i], (void **)&objects[source]);
            IUIAutomationElement_Release(cached);
            ok(hr == S_OK && objects[source], "Getting cached item pattern %d returned %#lx, %p\n",
                    patterns[i], hr, objects[source]);
        }

        native_action = (void *)GetProcAddress(module, exports[i]);
        ok(get_pattern && native_action && release_pattern, "Missing native item pattern export %s\n", exports[i]);
        native = NULL;
        if (objects[0] && get_pattern && native_action && release_pattern)
        {
            node = NULL;
            hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
            ok(hr == S_OK && node, "Getting the native element for %d returned %#lx, %p\n", patterns[i], hr, node);
            if (node)
            {
                hr = get_pattern(node, patterns[i], &native);
                ok(hr == S_OK && native, "Getting native item pattern %d returned %#lx, %p\n", patterns[i], hr, native);
                UiaNodeRelease(node);
            }
        }
        Root.support_item_actions = FALSE;

        if (native)
        {
            item_action_result = S_OK;
            _SEH2_TRY
            {
                hr = native_action(native);
            }
            _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
            {
                hr = E_NOTIMPL;
            }
            _SEH2_END;
            ok(hr == S_OK, "Calling the native item action for %d returned %#lx\n", patterns[i], hr);
            if (hr == E_NOTIMPL)
            {
                release_pattern(native);
                native = NULL;
            }
        }

        for (j = 0; j < ARRAY_SIZE(results); j++)
        {
            item_action_result = results[j];
            for (source = 0; source < ARRAY_SIZE(objects); source++)
            {
                if (!objects[source])
                    continue;
                action_calls[i] = 0;
                hr = i ? IUIAutomationVirtualizedItemPattern_Realize((IUIAutomationVirtualizedItemPattern *)objects[source]) :
                        IUIAutomationScrollItemPattern_ScrollIntoView((IUIAutomationScrollItemPattern *)objects[source]);
                ok(hr == (!i && SUCCEEDED(results[j]) ? S_OK : results[j]) && action_calls[i] == 1,
                        "Item action %d source %u for %#lx returned %#lx, calls %u\n", patterns[i], source,
                        results[j], hr, action_calls[i]);
            }
            if (native)
            {
                action_calls[i] = 0;
                hr = native_action(native);
                ok(hr == results[j] && action_calls[i] == 1, "Native item action %d for %#lx returned %#lx, calls %u\n",
                        patterns[i], results[j], hr, action_calls[i]);
            }
        }
        if (native)
            ok(release_pattern(native), "Releasing native item pattern %d failed\n", patterns[i]);
        for (source = 0; source < ARRAY_SIZE(objects); source++)
            if (objects[source])
                IUnknown_Release(objects[source]);
    }
    IUIAutomationElement_Release(element);
}

static void test_grid_pattern(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT results[] = {S_OK, S_FALSE, E_INVALIDARG, E_ACCESSDENIED, E_NOTIMPL, UIA_E_INVALIDOPERATION,
            UIA_E_ELEMENTNOTAVAILABLE, UIA_E_ELEMENTNOTENABLED};
    static const int coords[][2] = {{0, 1}, {-1, 0}, {0, -1}, {7, 5}};
    const IID *iid = &IID_IUIAutomationGridPattern;
    IUIAutomationGridPattern *pattern = NULL, *cached_pattern;
    IUIAutomationElement *element = NULL, *item, *cached;
    IUIAutomationCacheRequest *request;
    unsigned int i, j, mode, requested;
    VARIANT value;
    int count;
    HRESULT hr;
    BSTR name;

    set_tree(hwnd, TRUE);
    Root.support_grid = TRUE;
    grid_rows = 3;
    grid_columns = 2;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the Grid element returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_GridPatternId, iid, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting the current Grid pattern returned %#lx, %p\n", hr, pattern);
    if (!pattern)
        goto done;

    grid_supply_item = TRUE;
    for (i = 0; i < ARRAY_SIZE(results); i++)
    {
        const BOOL count_error = results[i] == UIA_E_INVALIDOPERATION || results[i] == UIA_E_ELEMENTNOTAVAILABLE;
        const VARTYPE type = SUCCEEDED(results[i]) ? VT_I4 : count_error ? VT_EMPTY : VT_UNKNOWN;

        grid_item_status = grid_value_status = results[i];
        count = 1234;
        hr = IUIAutomationGridPattern_get_CurrentRowCount(pattern, &count);
        ok(hr == (count_error ? results[i] : S_OK) && count == (count_error ? 1234 : SUCCEEDED(results[i]) ? 3 : 0),
                "Grid RowCount for %#lx returned %#lx, %d\n", results[i], hr, count);
        count = 1234;
        hr = IUIAutomationGridPattern_get_CurrentColumnCount(pattern, &count);
        ok(hr == (count_error ? results[i] : S_OK) && count == (count_error ? 1234 : SUCCEEDED(results[i]) ? 2 : 0),
                "Grid ColumnCount for %#lx returned %#lx, %d\n", results[i], hr, count);

        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_GridRowCountPropertyId, TRUE, &value);
        ok(hr == (count_error ? results[i] : S_OK) && V_VT(&value) == type && (type != VT_I4 || V_I4(&value) == 3),
                "Generic Grid RowCount for %#lx returned %#lx, VT %u\n", results[i], hr, V_VT(&value));
        VariantClear(&value);

        for (j = 0; j < ARRAY_SIZE(coords); j++)
        {
            grid_item_calls = 0;
            item = NULL;
            hr = IUIAutomationGridPattern_GetItem(pattern, coords[j][0], coords[j][1], &item);
            ok(hr == (SUCCEEDED(results[i]) ? S_OK : results[i]) && !!item == SUCCEEDED(results[i]) &&
                    grid_item_calls == 1 && grid_seen_row == coords[j][0] && grid_seen_column == coords[j][1],
                    "GetItem case %u for %#lx returned %#lx, %p, calls %u, row %d, column %d\n",
                    j, results[i], hr, item, grid_item_calls, grid_seen_row, grid_seen_column);
            if (item)
            {
                name = NULL;
                hr = IUIAutomationElement_get_CurrentName(item, &name);
                ok(hr == S_OK && name && !wcscmp(name, L"Child1"), "Grid cell name returned %#lx, %s\n",
                        hr, wine_dbgstr_w(name));
                SysFreeString(name);
                IUIAutomationElement_Release(item);
            }
        }
    }
    grid_value_status = grid_item_status = S_OK;
    grid_supply_item = FALSE;
    item = NULL;
    hr = IUIAutomationGridPattern_GetItem(pattern, 0, 0, &item);
    ok(hr == S_OK && !item, "GetItem without a provider result returned %#lx, %p\n", hr, item);
    if (item)
        IUIAutomationElement_Release(item);
    IUIAutomationGridPattern_Release(pattern);

    for (mode = AutomationElementMode_None; mode <= AutomationElementMode_Full; mode++)
    for (requested = 0; requested < 2; requested++)
    {
        grid_rows = 3;
        grid_columns = 2;
        request = create_cache_request(uia, TreeScope_Element, mode);
        if (!request)
            continue;
        hr = IUIAutomationCacheRequest_AddPattern(request, UIA_GridPatternId);
        ok(hr == S_OK, "Requesting the Grid pattern returned %#lx\n", hr);
        if (requested)
        {
            hr = IUIAutomationCacheRequest_AddProperty(request, UIA_GridRowCountPropertyId);
            ok(hr == S_OK, "Requesting grid rows returned %#lx\n", hr);
            hr = IUIAutomationCacheRequest_AddProperty(request, UIA_GridColumnCountPropertyId);
            ok(hr == S_OK, "Requesting grid columns returned %#lx\n", hr);
        }
        cached = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        ok(hr == S_OK && cached, "Building the grid cache returned %#lx, %p\n", hr, cached);
        if (!cached)
            continue;
        cached_pattern = NULL;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_GridPatternId, iid, (void **)&cached_pattern);
        ok(hr == S_OK && cached_pattern, "Getting the cached Grid pattern returned %#lx, %p\n", hr, cached_pattern);
        IUIAutomationElement_Release(cached);
        if (!cached_pattern)
            continue;

        grid_rows = 5;
        grid_columns = 4;
        count = 1234;
        hr = IUIAutomationGridPattern_get_CurrentRowCount(cached_pattern, &count);
        ok(hr == S_OK && count == 5, "Grid current row count from cached pattern returned %#lx, %d\n", hr, count);
        count = 1234;
        hr = IUIAutomationGridPattern_get_CachedRowCount(cached_pattern, &count);
        ok(hr == (requested ? S_OK : E_INVALIDARG) && count == (requested ? 3 : 1234),
                "Grid cached row count returned %#lx, %d\n", hr, count);
        count = 1234;
        hr = IUIAutomationGridPattern_get_CachedColumnCount(cached_pattern, &count);
        ok(hr == (requested ? S_OK : E_INVALIDARG) && count == (requested ? 2 : 1234),
                "Grid cached column count returned %#lx, %d\n", hr, count);

        Root.support_grid = FALSE;
        count = 1234;
        hr = IUIAutomationGridPattern_get_CurrentRowCount(cached_pattern, &count);
        ok(hr == S_OK && !count, "Grid row count with no live pattern returned %#lx, %d\n", hr, count);
        grid_supply_item = TRUE;
        item = NULL;
        hr = IUIAutomationGridPattern_GetItem(cached_pattern, 0, 1, &item);
        ok(hr == S_OK && item, "GetItem from the cached pattern returned %#lx, %p\n", hr, item);
        if (item)
            IUIAutomationElement_Release(item);
        IUIAutomationGridPattern_Release(cached_pattern);
        Root.support_grid = TRUE;
    }

    Root.support_grid = FALSE;
    hr = IUIAutomationElement_GetCurrentPropertyValue(element, UIA_GridRowCountPropertyId, &value);
    ok(hr == S_OK && V_VT(&value) == VT_I4 && !V_I4(&value), "Default Grid RowCount returned %#lx, VT %u\n", hr, V_VT(&value));
    VariantClear(&value);

done:
    if (element)
        IUIAutomationElement_Release(element);
    Root.support_grid = FALSE;
    grid_value_status = grid_item_status = S_OK;
}

static void test_native_grid_item(HWND hwnd)
{
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *get_item)(HUIAPATTERNOBJECT, int, int, HUIANODE *);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HUIANODE node = NULL, cell = NULL;
    HUIAPATTERNOBJECT pattern = NULL;
    VARIANT name;
    HRESULT hr;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    get_item = (void *)GetProcAddress(module, "GridPattern_GetItem");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    ok(get_pattern && get_item && release_pattern, "Missing native grid pattern export\n");
    if (!get_pattern || !get_item || !release_pattern)
        return;

    set_tree(hwnd, TRUE);
    Root.support_grid = TRUE;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Getting the native Grid node returned %#lx, %p\n", hr, node);
    if (node)
    {
        hr = get_pattern(node, UIA_GridPatternId, &pattern);
        ok(hr == S_OK && pattern, "Getting the native Grid pattern returned %#lx, %p\n", hr, pattern);
        UiaNodeRelease(node);
    }
    Root.support_grid = FALSE;
    if (!pattern)
        return;

    grid_item_status = S_FALSE;
    grid_supply_item = TRUE;
    grid_item_calls = 0;
    _SEH2_TRY
    {
        hr = get_item(pattern, 0, 1, &cell);
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        hr = E_NOTIMPL;
    }
    _SEH2_END;
    ok(hr == S_OK && cell && grid_item_calls == 1, "Native GetItem returned %#lx, %p, calls %u\n", hr, cell, grid_item_calls);
    if (cell)
    {
        VariantInit(&name);
        hr = UiaGetPropertyValue(cell, UIA_NamePropertyId, &name);
        ok(hr == S_OK && V_VT(&name) == VT_BSTR && V_BSTR(&name) && !wcscmp(V_BSTR(&name), L"Child1"),
                "Native grid cell name returned %#lx, VT %u\n", hr, V_VT(&name));
        VariantClear(&name);
        UiaNodeRelease(cell);

        grid_item_status = UIA_E_ELEMENTNOTAVAILABLE;
        cell = NULL;
        hr = get_item(pattern, 0, 1, &cell);
        ok(hr == UIA_E_ELEMENTNOTAVAILABLE && !cell, "Native GetItem for an unavailable cell returned %#lx, %p\n", hr, cell);
        if (cell)
            UiaNodeRelease(cell);
    }
    ok(release_pattern(pattern), "Releasing the native Grid pattern failed\n");
    grid_item_status = S_OK;
}

static void check_grid_item_properties(IUIAutomationGridItemPattern *pattern, IUIAutomationElement *item)
{
    static const HRESULT results[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL, UIA_E_INVALIDOPERATION,
            UIA_E_ELEMENTNOTAVAILABLE};
    static const int values[] = {1, 2, 3, 4};
    static const int defaults[] = {0, 0, 1, 1};
    static const PROPERTYID props[] = {UIA_GridItemRowPropertyId, UIA_GridItemColumnPropertyId,
            UIA_GridItemRowSpanPropertyId, UIA_GridItemColumnSpanPropertyId};
    HRESULT (WINAPI *getters[])(IUIAutomationGridItemPattern *, int *) = {
        pattern->lpVtbl->get_CurrentRow, pattern->lpVtbl->get_CurrentColumn,
        pattern->lpVtbl->get_CurrentRowSpan, pattern->lpVtbl->get_CurrentColumnSpan};
    IUIAutomationElement *grid;
    unsigned int i, j;
    VARIANT value;
    BSTR name;
    int number, expected;
    HRESULT hr;

    for (i = 0; i < ARRAY_SIZE(results); i++)
    {
        const BOOL property_error = results[i] == UIA_E_INVALIDOPERATION || results[i] == UIA_E_ELEMENTNOTAVAILABLE;
        const HRESULT status = property_error ? results[i] : S_OK;

        grid_item_value_status = results[i];
        for (j = 0; j < ARRAY_SIZE(getters); j++)
        {
            expected = SUCCEEDED(results[i]) ? values[j] : defaults[j];
            number = 1234;
            hr = getters[j](pattern, &number);
            ok(hr == status && number == (property_error ? 1234 : expected),
                    "Grid item property %d for %#lx returned %#lx, %d\n", props[j], results[i], hr, number);
            hr = IUIAutomationElement_GetCurrentPropertyValue(item, props[j], &value);
            ok(hr == status && V_VT(&value) == (property_error ? VT_EMPTY : VT_I4) &&
                    (property_error || V_I4(&value) == expected),
                    "Generic grid item property %d for %#lx returned %#lx, VT %u\n", props[j], results[i], hr, V_VT(&value));
            VariantClear(&value);
        }

        grid = NULL;
        hr = IUIAutomationGridItemPattern_get_CurrentContainingGrid(pattern, &grid);
        ok(hr == status && !!grid == SUCCEEDED(results[i]), "Current containing grid for %#lx returned %#lx, %p\n",
                results[i], hr, grid);
        if (grid)
        {
            name = NULL;
            hr = IUIAutomationElement_get_CurrentName(grid, &name);
            ok(hr == S_OK && name && !wcscmp(name, L"Root"), "Containing grid name returned %#lx, %s\n", hr, wine_dbgstr_w(name));
            SysFreeString(name);
            IUIAutomationElement_Release(grid);
        }

        hr = IUIAutomationElement_GetCurrentPropertyValue(item, UIA_GridItemContainingGridPropertyId, &value);
        ok(hr == status && V_VT(&value) == (property_error ? VT_EMPTY : VT_UNKNOWN) &&
                (property_error || !!V_UNKNOWN(&value) == SUCCEEDED(results[i])),
                "Generic containing grid for %#lx returned %#lx, VT %u\n", results[i], hr, V_VT(&value));
        VariantClear(&value);
    }
    grid_item_value_status = S_OK;
}

static void test_grid_item_cache(IUIAutomation *uia, IUIAutomationElement *item)
{
    static const PROPERTYID properties[] = {UIA_GridItemRowPropertyId, UIA_GridItemColumnPropertyId,
            UIA_GridItemRowSpanPropertyId, UIA_GridItemColumnSpanPropertyId, UIA_GridItemContainingGridPropertyId};
    IUIAutomationCacheRequest *request;
    IUIAutomationGridItemPattern *pattern;
    IUIAutomationElement *cached, *grid;
    unsigned int mode, requested, i;
    HRESULT hr;
    int row, span;

    for (mode = AutomationElementMode_None; mode <= AutomationElementMode_Full; mode++)
    for (requested = 0; requested < 2; requested++)
    {
        request = create_cache_request(uia, TreeScope_Element, mode);
        if (!request)
            continue;
        hr = IUIAutomationCacheRequest_AddPattern(request, UIA_GridItemPatternId);
        ok(hr == S_OK, "Requesting the GridItem pattern returned %#lx\n", hr);
        if (requested)
        {
            for (i = 0; i < ARRAY_SIZE(properties); i++)
            {
                hr = IUIAutomationCacheRequest_AddProperty(request, properties[i]);
                ok(hr == S_OK, "Requesting grid item property %d returned %#lx\n", properties[i], hr);
            }
        }

        grid_position = 8;
        cached = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(item, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        ok(hr == S_OK && cached, "Building the GridItem cache returned %#lx, %p\n", hr, cached);
        if (!cached)
            continue;

        pattern = NULL;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_GridItemPatternId, &IID_IUIAutomationGridItemPattern,
                (void **)&pattern);
        ok(hr == S_OK && pattern, "Getting the cached GridItem pattern returned %#lx, %p\n", hr, pattern);
        IUIAutomationElement_Release(cached);
        if (!pattern)
            continue;

        grid_position = 9;
        row = 1234;
        hr = IUIAutomationGridItemPattern_get_CurrentRow(pattern, &row);
        ok(hr == S_OK && row == 9, "Current row on cached GridItem returned %#lx, %d\n", hr, row);
        row = 1234;
        hr = IUIAutomationGridItemPattern_get_CachedRow(pattern, &row);
        ok(hr == (requested ? S_OK : E_INVALIDARG) && row == (requested ? 8 : 1234),
                "Cached GridItem row returned %#lx, %d\n", hr, row);
        span = 1234;
        hr = IUIAutomationGridItemPattern_get_CachedColumnSpan(pattern, &span);
        ok(hr == (requested ? S_OK : E_INVALIDARG) && span == (requested ? 4 : 1234),
                "Cached GridItem column span returned %#lx, %d\n", hr, span);

        supply_containing_grid = FALSE;
        grid = NULL;
        hr = IUIAutomationGridItemPattern_get_CurrentContainingGrid(pattern, &grid);
        ok(hr == S_OK && !grid, "Missing current containing grid returned %#lx, %p\n", hr, grid);
        if (grid)
            IUIAutomationElement_Release(grid);
        grid = NULL;
        hr = IUIAutomationGridItemPattern_get_CachedContainingGrid(pattern, &grid);
        ok(hr == (requested ? S_OK : E_INVALIDARG) && !!grid == requested,
                "Cached containing grid returned %#lx, %p\n", hr, grid);
        if (grid)
            IUIAutomationElement_Release(grid);
        supply_containing_grid = TRUE;
        IUIAutomationGridItemPattern_Release(pattern);
    }
}

static void test_grid_item_pattern(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationGridItemPattern *pattern = NULL;
    IUIAutomationGridPattern *grid = NULL;
    IUIAutomationElement *root = NULL, *item = NULL;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    Root.support_grid = Child1.support_grid_item = TRUE;
    grid_supply_item = supply_containing_grid = TRUE;
    grid_position = 1;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting the containing grid returned %#lx, %p\n", hr, root);
    if (!root)
        goto done;

    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_GridPatternId, &IID_IUIAutomationGridPattern, (void **)&grid);
    ok(hr == S_OK && grid, "Getting the containing Grid pattern returned %#lx, %p\n", hr, grid);
    if (!grid)
        goto done;

    hr = IUIAutomationGridPattern_GetItem(grid, 0, 0, &item);
    ok(hr == S_OK && item, "Getting the GridItem element returned %#lx, %p\n", hr, item);
    if (!item)
        goto done;

    hr = IUIAutomationElement_GetCurrentPatternAs(item, UIA_GridItemPatternId, &IID_IUIAutomationGridItemPattern,
            (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting the current GridItem pattern returned %#lx, %p\n", hr, pattern);
    if (pattern)
    {
        check_grid_item_properties(pattern, item);
        IUIAutomationGridItemPattern_Release(pattern);
    }
    test_grid_item_cache(uia, item);

done:
    if (item)
        IUIAutomationElement_Release(item);
    if (grid)
        IUIAutomationGridPattern_Release(grid);
    if (root)
        IUIAutomationElement_Release(root);
    Root.support_grid = Child1.support_grid_item = FALSE;
}

static void check_table_headers(const char *context, unsigned int test, HRESULT hr,
        IUIAutomationElementArray *array, HRESULT expected_hr, int expected_count, BOOL columns)
{
    IUIAutomationElement *element;
    int i, count = -1;
    const WCHAR *expected_name;
    BSTR name;

    ok(hr == expected_hr, "Table %s case %u returned %#lx, expected %#lx.\n", context, test, hr, expected_hr);
    if (array)
    {
        hr = IUIAutomationElementArray_get_Length(array, &count);
        ok(hr == S_OK, "Table %s case %u length returned %#lx.\n", context, test, hr);
    }
    ok(count == expected_count, "Table %s case %u returned length %d, expected %d.\n",
            context, test, count, expected_count);
    for (i = 0; i < count && i < expected_count; i++)
    {
        element = NULL;
        hr = IUIAutomationElementArray_GetElement(array, i, &element);
        ok(hr == S_OK && element, "Table %s case %u element %d returned %#lx, %p.\n",
                context, test, i, hr, element);
        if (!element)
            continue;
        name = NULL;
        hr = IUIAutomationElement_get_CurrentName(element, &name);
        expected_name = (i == 0) == columns ? L"Child1" : L"Child2";
        ok(hr == S_OK && name && !wcscmp(name, expected_name),
                "Table %s case %u element %d returned %#lx and %s, expected %s.\n",
                context, test, i, hr, wine_dbgstr_w(name), wine_dbgstr_w(expected_name));
        SysFreeString(name);
        IUIAutomationElement_Release(element);
    }
    if (array)
        IUIAutomationElementArray_Release(array);
}

static void test_table_pattern(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT statuses[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL, UIA_E_ELEMENTNOTAVAILABLE,
            UIA_E_INVALIDOPERATION, S_OK, S_OK};
    static const PROPERTYID props[] = {UIA_TableRowHeadersPropertyId, UIA_TableColumnHeadersPropertyId,
            UIA_TableRowOrColumnMajorPropertyId};
    IUIAutomationElement *root = NULL, *item = NULL, *cached;
    IUIAutomationGridPattern *grid = NULL;
    IUIAutomationTablePattern *table = NULL, *snapshot;
    IUIAutomationTableItemPattern *cell = NULL;
    IUIAutomationElementArray *array;
    IUnknown *not_supported = NULL;
    IUIAutomationCacheRequest *request;
    enum RowOrColumnMajor major;
    VARIANT value;
    unsigned int i, j;
    int expected_count;
    HRESULT hr, expected_hr;
    enum RowOrColumnMajor expected_major;

    set_tree(hwnd, TRUE);
    Root.support_grid = Child1.support_grid_item = TRUE;
    grid_supply_item = show_table = show_table_item = TRUE;
    grid_item_status = grid_item_value_status = S_OK;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    if (!root)
        return;
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_TablePatternId, &IID_IUIAutomationTablePattern, (void **)&table);
    ok(hr == S_OK && table, "Table pattern returned %#lx, %p.\n", hr, table);
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_GridPatternId, &IID_IUIAutomationGridPattern, (void **)&grid);
    if (grid)
    {
        hr = IUIAutomationGridPattern_GetItem(grid, 0, 0, &item);
        IUIAutomationGridPattern_Release(grid);
    }
    if (item)
    {
        hr = IUIAutomationElement_GetCurrentPatternAs(item, UIA_TableItemPatternId, &IID_IUIAutomationTableItemPattern, (void **)&cell);
        ok(hr == S_OK && cell, "TableItem pattern returned %#lx, %p.\n", hr, cell);
    }

    hr = IUIAutomation_get_ReservedNotSupportedValue(uia, &not_supported);
    ok(hr == S_OK && not_supported, "Getting the reserved value returned %#lx, %p.\n", hr, not_supported);
    for (i = 0; i < ARRAY_SIZE(statuses); i++)
    {
        header_status = statuses[i];
        expected_hr = i == 4 || i == 5 ? statuses[i] : S_OK;
        expected_count = FAILED(expected_hr) ? -1 : i < 2 ? 2 : 0;
        expected_major = FAILED(expected_hr) ? 1234 : i == 2 || i == 3 ? RowOrColumnMajor_Indeterminate :
                RowOrColumnMajor_ColumnMajor;
        provide_headers = i != 6;
        header_count = i == 7 ? 0 : 2;
        table_major = (enum RowOrColumnMajor)1;
        if (table)
        {
            array = NULL;
            hr = IUIAutomationTablePattern_GetCurrentRowHeaders(table, &array);
            check_table_headers("rows", i, hr, array, expected_hr, expected_count, FALSE);
            array = NULL;
            hr = IUIAutomationTablePattern_GetCurrentColumnHeaders(table, &array);
            check_table_headers("columns", i, hr, array, expected_hr, expected_count, TRUE);
            major = 1234;
            hr = IUIAutomationTablePattern_get_CurrentRowOrColumnMajor(table, &major);
            ok(hr == expected_hr && major == expected_major,
                    "Table major case %u returned %#lx, %d, expected %#lx, %d.\n",
                    i, hr, major, expected_hr, expected_major);
            VariantInit(&value);
            hr = IUIAutomationElement_GetCurrentPropertyValueEx(root, UIA_TableRowHeadersPropertyId, TRUE, &value);
            if (i == 2 || i == 3)
                ok(hr == S_OK && V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value) == not_supported,
                        "Table generic current rows case %u returned %#lx, type %u.\n", i, hr, V_VT(&value));
            else
            {
                array = NULL;
                if (SUCCEEDED(hr) && V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value))
                    IUnknown_QueryInterface(V_UNKNOWN(&value), &IID_IUIAutomationElementArray, (void **)&array);
                check_table_headers("generic current rows", i, hr, array, expected_hr, expected_count, FALSE);
            }
            VariantClear(&value);
        }
        if (cell)
        {
            array = NULL;
            hr = IUIAutomationTableItemPattern_GetCurrentRowHeaderItems(cell, &array);
            check_table_headers("cell rows", i, hr, array, expected_hr, expected_count, FALSE);
            array = NULL;
            hr = IUIAutomationTableItemPattern_GetCurrentColumnHeaderItems(cell, &array);
            check_table_headers("cell columns", i, hr, array, expected_hr, expected_count, TRUE);
        }
    }

    header_status = S_OK;
    provide_headers = TRUE;
    header_count = 2;
    for (i = 0; i < 4; i++)
    {
        request = create_cache_request(uia, TreeScope_Element, i & 1 ? AutomationElementMode_None : AutomationElementMode_Full);
        if (!request)
            continue;
        IUIAutomationCacheRequest_AddPattern(request, UIA_TablePatternId);
        if (i & 2)
            for (j = 0; j < ARRAY_SIZE(props); j++)
                IUIAutomationCacheRequest_AddProperty(request, props[j]);
        table_major = (enum RowOrColumnMajor)1;
        header_count = 2;
        cached = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        if (!cached)
            continue;
        snapshot = NULL;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_TablePatternId, &IID_IUIAutomationTablePattern,
                (void **)&snapshot);
        IUIAutomationElement_Release(cached);
        ok(hr == S_OK && snapshot, "Table cached pattern case %u returned %#lx, %p.\n", i, hr, snapshot);
        if (!snapshot)
            continue;
        table_major = (enum RowOrColumnMajor)0;
        header_count = 1;
        array = NULL;
        hr = IUIAutomationTablePattern_GetCurrentRowHeaders(snapshot, &array);
        check_table_headers("cached live rows", i, hr, array, S_OK, 1, FALSE);
        array = NULL;
        hr = IUIAutomationTablePattern_GetCachedRowHeaders(snapshot, &array);
        check_table_headers("cached rows", i, hr, array, i & 2 ? S_OK : E_INVALIDARG, i & 2 ? 2 : -1, FALSE);
        major = 1234;
        hr = IUIAutomationTablePattern_get_CachedRowOrColumnMajor(snapshot, &major);
        expected_hr = i & 2 ? S_OK : E_INVALIDARG;
        expected_major = i & 2 ? RowOrColumnMajor_ColumnMajor : 1234;
        ok(hr == expected_hr && major == expected_major,
                "Table cached major case %u returned %#lx, %d, expected %#lx, %d.\n",
                i, hr, major, expected_hr, expected_major);
        IUIAutomationTablePattern_Release(snapshot);
    }
    if (not_supported)
        IUnknown_Release(not_supported);
    if (cell)
        IUIAutomationTableItemPattern_Release(cell);
    if (table)
        IUIAutomationTablePattern_Release(table);
    if (item)
        IUIAutomationElement_Release(item);
    IUIAutomationElement_Release(root);
    Root.support_grid = Child1.support_grid_item = show_table = show_table_item = FALSE;
}

static void test_table_item_cache(IUIAutomation *uia, HWND hwnd)
{
    static const PROPERTYID ids[] = {UIA_TableItemRowHeaderItemsPropertyId, UIA_TableItemColumnHeaderItemsPropertyId};
    IUIAutomationElement *root = NULL, *item = NULL, *cached;
    IUIAutomationGridPattern *grid = NULL;
    IUIAutomationTableItemPattern *pattern;
    IUIAutomationElementArray *array;
    IUIAutomationCacheRequest *request;
    unsigned int mode, headers, i;
    VARIANT value;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    Root.support_grid = Child1.support_grid_item = TRUE;
    grid_supply_item = show_table_item = TRUE;
    grid_item_status = grid_item_value_status = header_status = S_OK;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    if (!root)
        return;
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_GridPatternId, &IID_IUIAutomationGridPattern, (void **)&grid);
    if (grid)
    {
        hr = IUIAutomationGridPattern_GetItem(grid, 0, 0, &item);
        IUIAutomationGridPattern_Release(grid);
    }
    if (!item)
        goto done;

    for (mode = AutomationElementMode_None; mode <= AutomationElementMode_Full; mode++)
    for (headers = 0; headers < 4; headers++)
    {
        request = create_cache_request(uia, TreeScope_Element, mode);
        if (!request)
            continue;
        IUIAutomationCacheRequest_AddPattern(request, UIA_TableItemPatternId);
        if (headers)
            for (i = 0; i < ARRAY_SIZE(ids); i++)
                IUIAutomationCacheRequest_AddProperty(request, ids[i]);
        provide_headers = headers != 2;
        header_count = headers == 3 ? 0 : 2;
        cached = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(item, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        if (!cached)
            continue;
        pattern = NULL;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_TableItemPatternId, &IID_IUIAutomationTableItemPattern,
                (void **)&pattern);
        ok(hr == S_OK && pattern, "TableItem cached pattern mode %u case %u returned %#lx, %p.\n",
                mode, headers, hr, pattern);

        provide_headers = TRUE;
        header_count = 1;
        if (pattern)
        {
            array = NULL;
            hr = IUIAutomationTableItemPattern_GetCurrentRowHeaderItems(pattern, &array);
            check_table_headers("cell live rows", mode * 4 + headers, hr, array, S_OK, 1, FALSE);
            array = NULL;
            hr = IUIAutomationTableItemPattern_GetCachedRowHeaderItems(pattern, &array);
            check_table_headers("cell cached rows", mode * 4 + headers, hr, array,
                    headers ? S_OK : E_INVALIDARG, headers == 1 ? 2 : headers ? 0 : -1, FALSE);
            array = NULL;
            hr = IUIAutomationTableItemPattern_GetCachedColumnHeaderItems(pattern, &array);
            check_table_headers("cell cached columns", mode * 4 + headers, hr, array,
                    headers ? S_OK : E_INVALIDARG, headers == 1 ? 2 : headers ? 0 : -1, TRUE);
            IUIAutomationTableItemPattern_Release(pattern);
        }
        for (i = 0; i < ARRAY_SIZE(ids); i++)
        {
            VariantInit(&value);
            hr = IUIAutomationElement_GetCachedPropertyValueEx(cached, ids[i], TRUE, &value);
            array = NULL;
            if (SUCCEEDED(hr) && V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value))
                IUnknown_QueryInterface(V_UNKNOWN(&value), &IID_IUIAutomationElementArray, (void **)&array);
            check_table_headers(i ? "generic cached cell columns" : "generic cached cell rows",
                    mode * 4 + headers, hr, array, headers ? S_OK : E_INVALIDARG,
                    headers == 1 ? 2 : headers ? 0 : -1, !!i);
            VariantClear(&value);
        }
        IUIAutomationElement_Release(cached);
    }
    IUIAutomationElement_Release(item);

done:
    IUIAutomationElement_Release(root);
    Root.support_grid = Child1.support_grid_item = show_table_item = FALSE;
}

static IUIAutomationElement *check_find_container_item(IUIAutomationItemContainerPattern *pattern, unsigned int index,
        IUIAutomationElement *start, PROPERTYID property, VARIANT value, HRESULT provider_result, BOOL supply)
{
    static const struct
    {
        HRESULT hr;
        int child;
        int calls;
        IRawElementProviderSimple *start;
        PROPERTYID property;
        VARTYPE type;
        LONG value;
    } expected[] =
    {
        {S_OK, 1, 1, NULL, 0, VT_EMPTY, 0},
        {S_OK, 2, 1, &Child1.IRawElementProviderSimple_iface, 0, VT_EMPTY, 0},
        {S_OK, 2, 1, &Root.IRawElementProviderSimple_iface, 0, VT_EMPTY, 0},
        {S_OK, 0, 1, &Child1.IRawElementProviderSimple_iface, 0, VT_EMPTY, 0},
        {S_OK, 2, 1, &Child1.IRawElementProviderSimple_iface, 0, VT_EMPTY, 0},
        {E_ACCESSDENIED, 0, 1, &Child1.IRawElementProviderSimple_iface, 0, VT_EMPTY, 0},
        {UIA_E_ELEMENTNOTAVAILABLE, 0, 1, &Child1.IRawElementProviderSimple_iface, 0, VT_EMPTY, 0},
        {UIA_E_INVALIDOPERATION, 0, 1, &Child1.IRawElementProviderSimple_iface, 0, VT_EMPTY, 0},
        {S_OK, 1, 1, NULL, UIA_NamePropertyId, VT_BSTR, 1},
        {E_INVALIDARG, 0, 1, NULL, 60777, VT_BSTR, 1},
        {S_OK, 2, 1, &Child1.IRawElementProviderSimple_iface, 0, VT_BSTR, 1},
        {S_OK, 2, 1, &Child1.IRawElementProviderSimple_iface, UIA_SelectionItemIsSelectedPropertyId, VT_BOOL, VARIANT_TRUE},
        {S_OK, 1, 1, NULL, UIA_NamePropertyId, VT_I4, 42},
        {E_POINTER, 0, 0, NULL, -1, (VARTYPE)-1, -1},
        {S_OK, 2, 1, &Child1.IRawElementProviderSimple_iface, 0, VT_EMPTY, 0},
        {S_OK, 2, 1, &Child1.IRawElementProviderSimple_iface, 0, VT_EMPTY, 0},
    };
    IUIAutomationElement *sentinel = (IUIAutomationElement *)(ULONG_PTR)1, *found = sentinel;
    const WCHAR *expected_name = expected[index].child == 2 ? L"Child2" : L"Child1";
    LONG calls = item_container_calls;
    BSTR name = NULL;
    HRESULT hr;

    item_container_result = provider_result;
    item_container_supply = supply;
    item_seen_start = NULL;
    item_seen_property = -1;
    item_seen_type = -1;
    item_seen_number = -1;

    hr = IUIAutomationItemContainerPattern_FindItemByProperty(pattern, start, property, value, &found);
    if (found && found != sentinel && SUCCEEDED(hr))
        IUIAutomationElement_get_CurrentName(found, &name);
    ok(hr == expected[index].hr, "ItemContainer case %u returned %#lx, expected %#lx.\n",
            index, hr, expected[index].hr);
    if (expected[index].child)
        ok(found && found != sentinel && name && !wcscmp(name, expected_name),
                "ItemContainer case %u returned %p and %s, expected %s.\n", index,
                found, wine_dbgstr_w(name), wine_dbgstr_w(expected_name));
    else
        ok(!found, "ItemContainer case %u returned %p.\n", index, found);
    ok(item_container_calls - calls == expected[index].calls,
            "ItemContainer case %u called the provider %ld times.\n", index, item_container_calls - calls);
    ok(item_seen_start == expected[index].start, "ItemContainer case %u received start provider %p, expected %p.\n",
            index, item_seen_start, expected[index].start);
    ok(item_seen_property == expected[index].property && item_seen_type == expected[index].type &&
            item_seen_number == expected[index].value,
            "ItemContainer case %u received property %d, type %u and value %ld.\n",
            index, item_seen_property, item_seen_type, item_seen_number);
    SysFreeString(name);
    return SUCCEEDED(hr) && found != sentinel ? found : NULL;
}

static void test_item_container_pattern(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationItemContainerPattern *current = NULL, *cached_pattern = NULL;
    IUIAutomationElement *root = NULL, *first = NULL, *found, *cached = NULL, *cache_only = NULL;
    IUIAutomationCacheRequest *request;
    unsigned int mode;
    VARIANT value;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    show_item_container = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    if (!root)
        return;

    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_ItemContainerPatternId,
            &IID_IUIAutomationItemContainerPattern, (void **)&current);
    ok(hr == S_OK && current, "ItemContainer current pattern returned %#lx, %p.\n", hr, current);

    VariantInit(&value);
    if (current)
    {
        first = check_find_container_item(current, 0, NULL, 0, value, S_OK, TRUE);
        found = check_find_container_item(current, 1, first, 0, value, S_OK, TRUE);
        if (found)
            IUIAutomationElement_Release(found);
        found = check_find_container_item(current, 2, root, 0, value, S_OK, TRUE);
        if (found)
            IUIAutomationElement_Release(found);
        found = check_find_container_item(current, 3, first, 0, value, S_OK, FALSE);
        if (found)
            IUIAutomationElement_Release(found);
        found = check_find_container_item(current, 4, first, 0, value, S_FALSE, TRUE);
        if (found)
            IUIAutomationElement_Release(found);
        found = check_find_container_item(current, 5, first, 0, value, E_ACCESSDENIED, FALSE);
        if (found)
            IUIAutomationElement_Release(found);
        found = check_find_container_item(current, 6, first, 0, value, UIA_E_ELEMENTNOTAVAILABLE, FALSE);
        if (found)
            IUIAutomationElement_Release(found);
        found = check_find_container_item(current, 7, first, 0, value, UIA_E_INVALIDOPERATION, FALSE);
        if (found)
            IUIAutomationElement_Release(found);

        V_VT(&value) = VT_BSTR;
        V_BSTR(&value) = SysAllocString(L"Target");
        found = check_find_container_item(current, 8, NULL, UIA_NamePropertyId, value, S_OK, TRUE);
        if (found)
            IUIAutomationElement_Release(found);
        found = check_find_container_item(current, 9, NULL, 60777, value, E_INVALIDARG, FALSE);
        if (found)
            IUIAutomationElement_Release(found);
        found = check_find_container_item(current, 10, first, 0, value, S_OK, TRUE);
        if (found)
            IUIAutomationElement_Release(found);
        VariantClear(&value);

        V_VT(&value) = VT_BOOL;
        V_BOOL(&value) = VARIANT_TRUE;
        found = check_find_container_item(current, 11, first, UIA_SelectionItemIsSelectedPropertyId, value, S_OK, TRUE);
        if (found)
            IUIAutomationElement_Release(found);
        V_VT(&value) = VT_I4;
        V_I4(&value) = 42;
        found = check_find_container_item(current, 12, NULL, UIA_NamePropertyId, value, S_OK, TRUE);
        if (found)
            IUIAutomationElement_Release(found);
        VariantClear(&value);
        hr = IUIAutomationItemContainerPattern_FindItemByProperty(current, first, 0, value, NULL);
        ok(hr == E_POINTER, "ItemContainer null output returned %#lx.\n", hr);

        request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
        if (request)
        {
            if (first)
                IUIAutomationElement_BuildUpdatedCache(first, request, &cache_only);
            IUIAutomationCacheRequest_Release(request);
        }
        if (cache_only)
        {
            found = check_find_container_item(current, 13, cache_only, 0, value, S_OK, TRUE);
            if (found)
            IUIAutomationElement_Release(found);
        }
    }

    for (mode = AutomationElementMode_None; mode <= AutomationElementMode_Full; mode++)
    {
        request = create_cache_request(uia, TreeScope_Element, mode);
        if (!request)
            continue;
        IUIAutomationCacheRequest_AddPattern(request, UIA_ItemContainerPatternId);
        hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        if (!cached)
            continue;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_ItemContainerPatternId,
                &IID_IUIAutomationItemContainerPattern, (void **)&cached_pattern);
        ok(hr == S_OK && cached_pattern, "ItemContainer mode %u cached pattern returned %#lx, %p.\n",
                mode, hr, cached_pattern);
        IUIAutomationElement_Release(cached);
        if (cached_pattern)
        {
            found = check_find_container_item(cached_pattern, 14 + mode, first, 0, value, S_OK, TRUE);
            if (found)
            IUIAutomationElement_Release(found);
            IUIAutomationItemContainerPattern_Release(cached_pattern);
            cached_pattern = NULL;
        }
        cached = NULL;
    }

    if (cache_only)
        IUIAutomationElement_Release(cache_only);
    if (first)
        IUIAutomationElement_Release(first);
    if (current)
        IUIAutomationItemContainerPattern_Release(current);
    IUIAutomationElement_Release(root);
    show_item_container = FALSE;
}

static void test_native_item_container(HWND hwnd)
{
    static const HRESULT statuses[] = {S_OK, S_FALSE, E_ACCESSDENIED, UIA_E_ELEMENTNOTAVAILABLE,
            UIA_E_INVALIDOPERATION, S_OK, S_FALSE};
    static const HRESULT expected[] = {S_OK, S_OK, E_ACCESSDENIED, UIA_E_ELEMENTNOTAVAILABLE,
            UIA_E_INVALIDOPERATION, S_OK, S_OK};
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *find_item)(HUIAPATTERNOBJECT, HUIANODE, PROPERTYID, VARIANT, HUIANODE *);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HUIANODE root = NULL, first = NULL, found;
    HUIAPATTERNOBJECT pattern = NULL;
    BOOL unimplemented = FALSE;
    unsigned int i;
    VARIANT value, name;
    HRESULT hr;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    find_item = (void *)GetProcAddress(module, "ItemContainerPattern_FindItemByProperty");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    ok(get_pattern && find_item && release_pattern, "Missing native ItemContainer export.\n");
    if (!get_pattern || !find_item || !release_pattern)
        return;

    set_tree(hwnd, TRUE);
    show_item_container = TRUE;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &root);
    ok(hr == S_OK && root, "Getting an ItemContainer node returned %#lx, %p.\n", hr, root);
    if (FAILED(hr) || !root)
        goto finish;

    hr = get_pattern(root, UIA_ItemContainerPatternId, &pattern);
    ok(hr == S_OK && pattern, "Getting a native ItemContainer object returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        goto finish;

    item_container_supply = TRUE;
    item_container_result = S_OK;
    VariantInit(&value);
    _SEH2_TRY
    {
        hr = find_item(pattern, NULL, 0, value, &first);
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        unimplemented = TRUE;
    }
    _SEH2_END;
    ok(!unimplemented, "Native ItemContainer search is a stub.\n");
    if (unimplemented)
        goto finish;

    ok(hr == S_OK && first, "Getting the first native ItemContainer item returned %#lx, %p.\n", hr, first);
    if (!first)
        goto finish;

    V_VT(&value) = VT_BSTR;
    V_BSTR(&value) = SysAllocString(L"Target");
    for (i = 0; i < ARRAY_SIZE(statuses); i++)
    {
        item_container_result = statuses[i];
        item_container_supply = i < 5;
        found = NULL;
        hr = find_item(pattern, first, UIA_NamePropertyId, value, &found);
        VariantInit(&name);
        if (SUCCEEDED(hr) && found)
            UiaGetPropertyValue(found, UIA_NamePropertyId, &name);
        ok(hr == expected[i] && !!found == (i < 2),
                "Native ItemContainer case %u returned %#lx, %p, expected %#lx.\n", i, hr, found, expected[i]);
        if (found)
            ok(V_VT(&name) == VT_BSTR && V_BSTR(&name) && !wcscmp(V_BSTR(&name), L"Child2"),
                    "Native ItemContainer case %u returned the wrong item, type %u.\n", i, V_VT(&name));
        ok(item_seen_start == &Child1.IRawElementProviderSimple_iface && item_seen_property == UIA_NamePropertyId &&
                item_seen_type == VT_BSTR && item_seen_number == 1,
                "Native ItemContainer case %u received start %p, property %d, type %u and value %ld.\n",
                i, item_seen_start, item_seen_property, item_seen_type, item_seen_number);
        VariantClear(&name);
        if (found)
            UiaNodeRelease(found);
    }
    VariantClear(&value);

finish:
    if (first)
        UiaNodeRelease(first);
    if (pattern)
        release_pattern(pattern);
    if (root)
        UiaNodeRelease(root);
    show_item_container = FALSE;
}

static void check_views(const char *context, unsigned int index, HRESULT hr, SAFEARRAY *array,
        HRESULT expected_hr, LONG expected_lower, LONG expected_count)
{
    LONG lower = -1, upper = -1, first = -1, last = -1;
    VARTYPE type = VT_EMPTY;

    ok(hr == expected_hr, "MultipleView %s case %u returned %#lx, expected %#lx.\n", context, index, hr, expected_hr);
    ok(!!array == (expected_count >= 0), "MultipleView %s case %u returned array %p.\n", context, index, array);
    if (!array)
        return;

    hr = SafeArrayGetVartype(array, &type);
    ok(hr == S_OK && type == VT_I4, "MultipleView %s case %u array type %u, status %#lx.\n", context, index, type, hr);
    hr = SafeArrayGetLBound(array, 1, &lower);
    ok(hr == S_OK && lower == expected_lower, "MultipleView %s case %u lower bound %ld, status %#lx.\n",
            context, index, lower, hr);
    hr = SafeArrayGetUBound(array, 1, &upper);
    ok(hr == S_OK && upper == expected_lower + expected_count - 1,
            "MultipleView %s case %u upper bound %ld, status %#lx.\n", context, index, upper, hr);
    if (expected_count == 2)
    {
        hr = SafeArrayGetElement(array, &lower, &first);
        ok(hr == S_OK && first == 12, "MultipleView %s case %u first value %ld, status %#lx.\n",
                context, index, first, hr);
        hr = SafeArrayGetElement(array, &upper, &last);
        ok(hr == S_OK && last == 17, "MultipleView %s case %u last value %ld, status %#lx.\n",
                context, index, last, hr);
    }
}

static void test_multiple_view_pattern(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT statuses[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL, UIA_E_ELEMENTNOTAVAILABLE,
            UIA_E_INVALIDOPERATION, S_OK, S_OK};
    IUIAutomationMultipleViewPattern *pattern = NULL;
    IUIAutomationElement *element = NULL, *cached;
    IUIAutomationCacheRequest *request;
    static const int expected_views[] = {12, 12, 0, 0, 1234, 1234, 12, 12};
    static const VARTYPE expected_view_types[] = {VT_I4, VT_I4, VT_UNKNOWN, VT_UNKNOWN, VT_EMPTY, VT_EMPTY, VT_I4, VT_I4};
    static const LONG expected_lowers[] = {-2, -2, 0, 0, -1, -1, 0, -2};
    static const LONG expected_counts[] = {2, 2, 0, 0, -1, -1, 0, 0};
    SAFEARRAY *views;
    unsigned int i, mode, requested;
    HRESULT hr, expected_hr, action_hr;
    VARIANT value;
    BSTR name;
    int view;

    set_tree(hwnd, TRUE);
    show_multiple_view = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    if (!element)
        goto done;

    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_MultipleViewPatternId,
            &IID_IUIAutomationMultipleViewPattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Current MultipleView pattern returned %#lx, %p.\n", hr, pattern);
    if (pattern)
    {
        current_view = 12;
        for (i = 0; i < ARRAY_SIZE(statuses); i++)
        {
            view_status = statuses[i];
            expected_hr = i == 4 || i == 5 ? view_status : S_OK;
            action_hr = SUCCEEDED(view_status) ? S_OK : view_status;
            supply_views = supply_view_name = i != 6;
            supported_view_count = i == 7 ? 0 : 2;
            view = 1234;
            hr = IUIAutomationMultipleViewPattern_get_CurrentCurrentView(pattern, &view);
            ok(hr == expected_hr && view == expected_views[i],
                    "Current MultipleView case %u returned %#lx, %d.\n", i, hr, view);
            views = NULL;
            hr = IUIAutomationMultipleViewPattern_GetCurrentSupportedViews(pattern, &views);
            check_views("typed current", i, hr, views, expected_hr, expected_lowers[i], expected_counts[i]);
            SafeArrayDestroy(views);
            name = NULL;
            hr = IUIAutomationMultipleViewPattern_GetViewName(pattern, 29, &name);
            ok(hr == action_hr && seen_view == 29,
                    "MultipleView GetViewName case %u returned %#lx, view %d.\n", i, hr, seen_view);
            if (SUCCEEDED(view_status) && supply_view_name)
                ok(name && !wcscmp(name, L"Details"), "MultipleView case %u returned name %s.\n", i, wine_dbgstr_w(name));
            else
                ok(!name, "MultipleView case %u returned name %s.\n", i, wine_dbgstr_w(name));
            SysFreeString(name);
            hr = IUIAutomationMultipleViewPattern_SetCurrentView(pattern, 34);
            ok(hr == action_hr && seen_view == 34,
                    "MultipleView SetCurrentView case %u returned %#lx, view %d.\n", i, hr, seen_view);

            VariantInit(&value);
            hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_MultipleViewCurrentViewPropertyId,
                    TRUE, &value);
            ok(hr == expected_hr && V_VT(&value) == expected_view_types[i],
                    "Generic MultipleView case %u returned %#lx, type %u.\n", i, hr, V_VT(&value));
            if (V_VT(&value) == VT_I4)
                ok(V_I4(&value) == expected_views[i], "Generic MultipleView case %u value %ld.\n", i, V_I4(&value));
            VariantClear(&value);
            hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_MultipleViewSupportedViewsPropertyId,
                    TRUE, &value);
            ok(V_VT(&value) == (expected_view_types[i] == VT_I4 ? VT_I4 | VT_ARRAY : expected_view_types[i]),
                    "Generic MultipleView array case %u returned type %u.\n", i, V_VT(&value));
            check_views("generic current", i, hr, V_VT(&value) & VT_ARRAY ? V_ARRAY(&value) : NULL,
                    expected_hr, expected_lowers[i], i == 2 || i == 3 ? -1 : expected_counts[i]);
            VariantClear(&value);
        }
        IUIAutomationMultipleViewPattern_Release(pattern);
    }

    for (mode = AutomationElementMode_None; mode <= AutomationElementMode_Full; mode++)
    for (requested = 0; requested < 2; requested++)
    {
        request = create_cache_request(uia, TreeScope_Element, mode);
        if (!request)
            continue;
        IUIAutomationCacheRequest_AddPattern(request, UIA_MultipleViewPatternId);
        if (requested)
        {
            IUIAutomationCacheRequest_AddProperty(request, UIA_MultipleViewCurrentViewPropertyId);
            IUIAutomationCacheRequest_AddProperty(request, UIA_MultipleViewSupportedViewsPropertyId);
        }
        view_status = S_OK;
        supply_views = TRUE;
        supported_view_count = 2;
        current_view = 12;
        cached = NULL;
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        if (!cached)
            continue;
        pattern = NULL;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_MultipleViewPatternId,
                &IID_IUIAutomationMultipleViewPattern, (void **)&pattern);
        IUIAutomationElement_Release(cached);
        i = 2 * mode + requested;
        ok(hr == S_OK && pattern, "Cached MultipleView pattern case %u returned %#lx, %p.\n", i, hr, pattern);
        if (!pattern)
            continue;
        current_view = 31;
        view = 1234;
        hr = IUIAutomationMultipleViewPattern_get_CurrentCurrentView(pattern, &view);
        ok(hr == S_OK && view == 31, "Cached MultipleView live case %u returned %#lx, %d.\n", i, hr, view);
        view = 1234;
        hr = IUIAutomationMultipleViewPattern_get_CachedCurrentView(pattern, &view);
        ok(hr == (requested ? S_OK : E_INVALIDARG) && view == (requested ? 12 : 1234),
                "Cached MultipleView case %u returned %#lx, %d.\n", i, hr, view);
        views = NULL;
        hr = IUIAutomationMultipleViewPattern_GetCachedSupportedViews(pattern, &views);
        check_views("cached", i, hr, views, requested ? S_OK : E_INVALIDARG, -2, requested ? 2 : -1);
        SafeArrayDestroy(views);
        IUIAutomationMultipleViewPattern_Release(pattern);
    }
    IUIAutomationElement_Release(element);

done:
    show_multiple_view = FALSE;
}

static void test_native_multiple_view(HWND hwnd)
{
    static const HRESULT statuses[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL, UIA_E_ELEMENTNOTAVAILABLE,
            UIA_E_INVALIDOPERATION, S_OK};
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *get_name)(HUIAPATTERNOBJECT, int, BSTR *);
    HRESULT (WINAPI *set_view)(HUIAPATTERNOBJECT, int);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HUIANODE node = NULL;
    HUIAPATTERNOBJECT pattern = NULL;
    BOOL name_stub = FALSE, set_stub = FALSE;
    unsigned int i;
    BSTR name;
    HRESULT hr;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    get_name = (void *)GetProcAddress(module, "MultipleViewPattern_GetViewName");
    set_view = (void *)GetProcAddress(module, "MultipleViewPattern_SetCurrentView");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    ok(get_pattern && get_name && set_view && release_pattern, "Missing native MultipleView export.\n");
    if (!get_pattern || !get_name || !set_view || !release_pattern)
        return;

    set_tree(hwnd, TRUE);
    show_multiple_view = TRUE;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Getting a MultipleView node returned %#lx, %p.\n", hr, node);
    if (FAILED(hr) || !node)
        goto finish;
    hr = get_pattern(node, UIA_MultipleViewPatternId, &pattern);
    ok(hr == S_OK && pattern, "Getting a native MultipleView object returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        goto finish;

    for (i = 0; i < ARRAY_SIZE(statuses); i++)
    {
        view_status = statuses[i];
        supply_view_name = i < 2;
        seen_view = -1;
        name = NULL;
        _SEH2_TRY
        {
            hr = get_name(pattern, 29, &name);
        }
        _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
            name_stub = TRUE;
        }
        _SEH2_END;
        ok(!name_stub, "Native MultipleView GetViewName is a stub.\n");
        if (!name_stub)
        {
            ok(hr == statuses[i] && seen_view == 29,
                    "Native MultipleView GetViewName case %u returned %#lx, view %d.\n", i, hr, seen_view);
            ok(i < 2 ? name && !wcscmp(name, L"Details") : !name,
                    "Native MultipleView GetViewName case %u returned %ls.\n", i, name ? name : L"(null)");
        }
        SysFreeString(name);

        seen_view = -1;
        _SEH2_TRY
        {
            hr = set_view(pattern, 34);
        }
        _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
            set_stub = TRUE;
        }
        _SEH2_END;
        ok(!set_stub, "Native MultipleView SetCurrentView is a stub.\n");
        if (!set_stub)
            ok(hr == statuses[i] && seen_view == 34,
                    "Native MultipleView SetCurrentView case %u returned %#lx, view %d.\n", i, hr, seen_view);
        if (name_stub || set_stub)
            break;
    }

finish:
    if (pattern)
        release_pattern(pattern);
    if (node)
        UiaNodeRelease(node);
    show_multiple_view = FALSE;
}

static void test_dock_pattern(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT statuses[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL,
            UIA_E_ELEMENTNOTAVAILABLE, UIA_E_INVALIDOPERATION};
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *set_position)(HUIAPATTERNOBJECT, enum DockPosition);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    IUIAutomationElement *root = NULL, *cached = NULL;
    IUIAutomationDockPattern *dock = NULL;
    IUIAutomationCacheRequest *request;
    HUIANODE node = NULL;
    HUIAPATTERNOBJECT native = NULL;
    enum DockPosition position, expected;
    BOOL native_stub = FALSE;
    unsigned int i;
    HRESULT hr, expected_hr;
    IUnknown *not_supported;
    VARIANT value;

    set_tree(hwnd, TRUE);
    show_dock = TRUE;
    dock_status = S_OK;
    dock_position = DockPosition_Right;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting a Dock element returned %#lx, %p.\n", hr, root);
    if (FAILED(hr) || !root)
        goto done;
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_DockPatternId, &IID_IUIAutomationDockPattern,
            (void **)&dock);
    ok(hr == S_OK && dock, "Getting a current Dock pattern returned %#lx, %p.\n", hr, dock);
    if (!dock)
        goto done;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    set_position = (void *)GetProcAddress(module, "DockPattern_SetDockPosition");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    ok(get_pattern && set_position && release_pattern, "Missing native Dock export.\n");
    if (get_pattern && set_position && release_pattern &&
            SUCCEEDED(UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node)) && node)
        get_pattern(node, UIA_DockPatternId, &native);
    ok(!!native, "Getting a native Dock object failed.\n");
    UiaGetReservedNotSupportedValue(&not_supported);
    for (i = 0; i < ARRAY_SIZE(statuses); i++)
    {
        dock_status = statuses[i];
        expected_hr = i < 4 ? S_OK : dock_status;
        expected = i < 2 ? DockPosition_Right : i < 4 ? DockPosition_None : DockPosition_Fill;
        position = DockPosition_Fill;
        hr = IUIAutomationDockPattern_get_CurrentDockPosition(dock, &position);
        ok(hr == expected_hr && position == expected, "Dock current case %u returned %#lx, %d.\n", i, hr, position);
        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValue(root, UIA_DockDockPositionPropertyId, &value);
        ok(hr == expected_hr && (i < 4 ? V_VT(&value) == VT_I4 && V_I4(&value) == expected : V_VT(&value) == VT_EMPTY),
                "Dock generic case %u returned %#lx, type %u.\n", i, hr, V_VT(&value));
        VariantClear(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(root, UIA_DockDockPositionPropertyId, TRUE, &value);
        ok(hr == expected_hr && (i < 2 ? V_VT(&value) == VT_I4 && V_I4(&value) == expected :
                i < 4 ? V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value) == not_supported : V_VT(&value) == VT_EMPTY),
                "Dock explicit case %u returned %#lx, type %u.\n", i, hr, V_VT(&value));
        VariantClear(&value);

        seen_dock_position = DockPosition_None;
        hr = IUIAutomationDockPattern_SetDockPosition(dock, DockPosition_Bottom);
        ok(hr == (i < 2 ? S_OK : dock_status) && seen_dock_position == DockPosition_Bottom,
                "Dock SetDockPosition case %u returned %#lx, position %d.\n", i, hr, seen_dock_position);
        if (native && !native_stub)
        {
            seen_dock_position = DockPosition_None;
            _SEH2_TRY
            {
                hr = set_position(native, DockPosition_Left);
            }
            _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
            {
                native_stub = TRUE;
            }
            _SEH2_END;
            ok(!native_stub, "Native Dock SetDockPosition is a stub.\n");
            if (!native_stub)
                ok(hr == dock_status && seen_dock_position == DockPosition_Left,
                        "Native Dock case %u returned %#lx, position %d.\n", i, hr, seen_dock_position);
        }
    }
    hr = IUIAutomationDockPattern_get_CurrentDockPosition(dock, NULL);
    ok(hr == E_POINTER, "Dock null output returned %#lx.\n", hr);
    IUIAutomationDockPattern_Release(dock);

    for (i = 0; i < 4; i++)
    {
        dock_status = S_OK;
        dock_position = DockPosition_Left;
        request = create_cache_request(uia, TreeScope_Element,
                i < 2 ? AutomationElementMode_None : AutomationElementMode_Full);
        if (!request)
            continue;
        hr = IUIAutomationCacheRequest_AddPattern(request, UIA_DockPatternId);
        ok(hr == S_OK, "Adding a Dock pattern returned %#lx.\n", hr);
        if (i & 1)
        {
            hr = IUIAutomationCacheRequest_AddProperty(request, UIA_DockDockPositionPropertyId);
            ok(hr == S_OK, "Adding DockPosition returned %#lx.\n", hr);
        }
        hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        ok(hr == S_OK && cached, "Building a Dock cache returned %#lx, %p.\n", hr, cached);
        if (FAILED(hr) || !cached)
            continue;
        dock_position = DockPosition_Top;
        dock = NULL;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_DockPatternId, &IID_IUIAutomationDockPattern,
                (void **)&dock);
        ok(hr == S_OK && dock, "Getting a cached Dock pattern returned %#lx, %p.\n", hr, dock);
        if (dock)
        {
            position = DockPosition_Fill;
            hr = IUIAutomationDockPattern_get_CachedDockPosition(dock, &position);
            ok(hr == (i & 1 ? S_OK : E_INVALIDARG) && position == (i & 1 ? DockPosition_Left : DockPosition_Fill),
                    "Dock cached case %u returned %#lx, %d.\n", i, hr, position);
            position = DockPosition_Fill;
            hr = IUIAutomationDockPattern_get_CurrentDockPosition(dock, &position);
            ok(hr == S_OK && position == DockPosition_Top, "Dock cached live case %u returned %#lx, %d.\n",
                    i, hr, position);
            IUIAutomationDockPattern_Release(dock);
        }
        IUIAutomationElement_Release(cached);
        cached = NULL;
    }

done:
    if (native)
        release_pattern(native);
    if (node)
        UiaNodeRelease(node);
    if (root)
        IUIAutomationElement_Release(root);
    show_dock = FALSE;
}

static void check_transform_action(HRESULT hr, HRESULT expected_status, unsigned int operation, double x, double y)
{
    ok(hr == expected_status && transform_operation == operation && transform_first == x && transform_second == y,
            "Transform operation %u returned %#lx, got operation %u, arguments %.2f, %.2f.\n",
            operation, hr, transform_operation, transform_first, transform_second);
}

static void test_transform_pattern(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT statuses[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL,
            UIA_E_ELEMENTNOTAVAILABLE, UIA_E_INVALIDOPERATION};
    static const PROPERTYID properties[] = {UIA_TransformCanMovePropertyId, UIA_TransformCanResizePropertyId,
            UIA_TransformCanRotatePropertyId};
    typedef HRESULT (WINAPI *get_capability)(IUIAutomationTransformPattern *, BOOL *);
    get_capability current[3], cached_getter[3];
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *move)(HUIAPATTERNOBJECT, double, double);
    HRESULT (WINAPI *resize)(HUIAPATTERNOBJECT, double, double);
    HRESULT (WINAPI *rotate)(HUIAPATTERNOBJECT, double);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    IUIAutomationElement *root = NULL, *cached = NULL;
    IUIAutomationTransformPattern *transform = NULL;
    IUIAutomationCacheRequest *request;
    IUnknown *not_supported;
    HUIANODE node = NULL;
    HUIAPATTERNOBJECT native = NULL;
    HRESULT hr, expected_hr, action_hr;
    BOOL result, expected;
    unsigned int i, j;
    VARIANT value;

    set_tree(hwnd, TRUE);
    show_transform = TRUE;
    transform_status = S_OK;
    transform_capabilities[0] = TRUE;
    transform_capabilities[1] = FALSE;
    transform_capabilities[2] = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting a Transform element returned %#lx, %p.\n", hr, root);
    if (FAILED(hr) || !root)
        goto done;
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_TransformPatternId, &IID_IUIAutomationTransformPattern,
            (void **)&transform);
    ok(hr == S_OK && transform, "Getting a current Transform pattern returned %#lx, %p.\n", hr, transform);
    if (!transform)
        goto done;
    current[0] = transform->lpVtbl->get_CurrentCanMove;
    current[1] = transform->lpVtbl->get_CurrentCanResize;
    current[2] = transform->lpVtbl->get_CurrentCanRotate;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    move = (void *)GetProcAddress(module, "TransformPattern_Move");
    resize = (void *)GetProcAddress(module, "TransformPattern_Resize");
    rotate = (void *)GetProcAddress(module, "TransformPattern_Rotate");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    ok(get_pattern && move && resize && rotate && release_pattern, "Missing native Transform export.\n");
    if (get_pattern && move && resize && rotate && release_pattern &&
            SUCCEEDED(UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node)) && node)
        get_pattern(node, UIA_TransformPatternId, &native);
    ok(!!native, "Getting a native Transform object failed.\n");
    UiaGetReservedNotSupportedValue(&not_supported);
    for (i = 0; i < ARRAY_SIZE(statuses); i++)
    {
        winetest_push_context("Transform provider status %#lx", statuses[i]);
        transform_status = statuses[i];
        expected_hr = i < 4 ? S_OK : transform_status;
        action_hr = SUCCEEDED(transform_status) ? S_OK : transform_status;
        for (j = 0; j < ARRAY_SIZE(properties); j++)
        {
            expected = i < 2 && transform_capabilities[j];
            result = 77;
            hr = current[j](transform, &result);
            ok(hr == expected_hr && result == (i < 4 ? expected : 77),
                    "Current capability %u returned %#lx, value %d.\n", j, hr, result);
            VariantInit(&value);
            hr = IUIAutomationElement_GetCurrentPropertyValue(root, properties[j], &value);
            ok(hr == expected_hr && (i < 4 ? V_VT(&value) == VT_BOOL &&
                    V_BOOL(&value) == (expected ? VARIANT_TRUE : VARIANT_FALSE) : V_VT(&value) == VT_EMPTY),
                    "Generic capability %u returned %#lx, type %u.\n", j, hr, V_VT(&value));
            VariantClear(&value);
            hr = IUIAutomationElement_GetCurrentPropertyValueEx(root, properties[j], TRUE, &value);
            ok(hr == expected_hr && (i < 2 ? V_VT(&value) == VT_BOOL &&
                    V_BOOL(&value) == (expected ? VARIANT_TRUE : VARIANT_FALSE) :
                    i < 4 ? V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value) == not_supported : V_VT(&value) == VT_EMPTY),
                    "Explicit capability %u returned %#lx, type %u.\n", j, hr, V_VT(&value));
            VariantClear(&value);
        }

        transform_operation = 0;
        hr = IUIAutomationTransformPattern_Move(transform, -12.5, 93.25);
        check_transform_action(hr, action_hr, 1, -12.5, 93.25);
        transform_operation = 0;
        hr = IUIAutomationTransformPattern_Resize(transform, 43.75, 20.5);
        check_transform_action(hr, action_hr, 2, 43.75, 20.5);
        transform_operation = 0;
        hr = IUIAutomationTransformPattern_Rotate(transform, -13.75);
        check_transform_action(hr, action_hr, 3, -13.75, 0.0);
        if (native)
        {
            transform_operation = 0;
            hr = move(native, 15.25, -10.75);
            check_transform_action(hr, transform_status, 1, 15.25, -10.75);
            transform_operation = 0;
            hr = resize(native, 51.5, 70.25);
            check_transform_action(hr, transform_status, 2, 51.5, 70.25);
            transform_operation = 0;
            hr = rotate(native, 53.75);
            check_transform_action(hr, transform_status, 3, 53.75, 0.0);
        }
        winetest_pop_context();
    }
    hr = IUIAutomationTransformPattern_get_CurrentCanMove(transform, NULL);
    ok(hr == E_POINTER, "Null current capability returned %#lx.\n", hr);
    hr = IUIAutomationTransformPattern_get_CachedCanMove(transform, NULL);
    ok(hr == E_POINTER, "Null cached capability returned %#lx.\n", hr);
    IUIAutomationTransformPattern_Release(transform);
    transform = NULL;

    transform_status = S_OK;
    for (i = 0; i < 4; i++)
    {
        transform_capabilities[0] = TRUE;
        transform_capabilities[1] = FALSE;
        transform_capabilities[2] = TRUE;
        request = create_cache_request(uia, TreeScope_Element,
                i < 2 ? AutomationElementMode_None : AutomationElementMode_Full);
        if (!request)
            continue;
        hr = IUIAutomationCacheRequest_AddPattern(request, UIA_TransformPatternId);
        ok(hr == S_OK, "Adding a Transform pattern returned %#lx.\n", hr);
        if (i & 1)
            for (j = 0; j < ARRAY_SIZE(properties); j++)
            {
                hr = IUIAutomationCacheRequest_AddProperty(request, properties[j]);
                ok(hr == S_OK, "Adding capability %u returned %#lx.\n", j, hr);
            }
        hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        ok(hr == S_OK && cached, "Building a Transform cache returned %#lx, %p.\n", hr, cached);
        if (FAILED(hr) || !cached)
            continue;
        transform_capabilities[0] = FALSE;
        transform_capabilities[1] = TRUE;
        transform_capabilities[2] = FALSE;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_TransformPatternId, &IID_IUIAutomationTransformPattern,
                (void **)&transform);
        ok(hr == S_OK && transform, "Getting a cached Transform pattern returned %#lx, %p.\n", hr, transform);
        if (transform)
        {
            cached_getter[0] = transform->lpVtbl->get_CachedCanMove;
            cached_getter[1] = transform->lpVtbl->get_CachedCanResize;
            cached_getter[2] = transform->lpVtbl->get_CachedCanRotate;
            for (j = 0; j < ARRAY_SIZE(properties); j++)
            {
                result = 77;
                hr = cached_getter[j](transform, &result);
                ok(hr == (i & 1 ? S_OK : E_INVALIDARG) && result == (i & 1 ? j != 1 : 77),
                        "Cached capability %u, request %u returned %#lx, value %d.\n", j, i, hr, result);
            }
            result = 77;
            hr = IUIAutomationTransformPattern_get_CurrentCanResize(transform, &result);
            ok(hr == S_OK && result == TRUE, "Live capability on cached pattern returned %#lx, value %d.\n", hr, result);
            transform_operation = 0;
            hr = IUIAutomationTransformPattern_Rotate(transform, 88.5);
            check_transform_action(hr, S_OK, 3, 88.5, 0.0);
            IUIAutomationTransformPattern_Release(transform);
            transform = NULL;
        }
        IUIAutomationElement_Release(cached);
        cached = NULL;
    }

done:
    if (native)
        release_pattern(native);
    if (node)
        UiaNodeRelease(node);
    if (root)
        IUIAutomationElement_Release(root);
    show_transform = FALSE;
}

static const PROPERTYID window_pattern_properties[] =
{
    UIA_WindowCanMaximizePropertyId, UIA_WindowCanMinimizePropertyId,
    UIA_WindowIsModalPropertyId, UIA_WindowIsTopmostPropertyId,
    UIA_WindowWindowVisualStatePropertyId, UIA_WindowWindowInteractionStatePropertyId,
};

static HRESULT window_pattern_read(IUIAutomationWindowPattern *pattern, unsigned int property, BOOL cached, int *out)
{
    enum WindowInteractionState interaction = *out;
    enum WindowVisualState visual = *out;
    BOOL result = *out;
    HRESULT hr;

    switch (property)
    {
    case 0:
        hr = cached ? IUIAutomationWindowPattern_get_CachedCanMaximize(pattern, &result)
                    : IUIAutomationWindowPattern_get_CurrentCanMaximize(pattern, &result);
        break;
    case 1:
        hr = cached ? IUIAutomationWindowPattern_get_CachedCanMinimize(pattern, &result)
                    : IUIAutomationWindowPattern_get_CurrentCanMinimize(pattern, &result);
        break;
    case 2:
        hr = cached ? IUIAutomationWindowPattern_get_CachedIsModal(pattern, &result)
                    : IUIAutomationWindowPattern_get_CurrentIsModal(pattern, &result);
        break;
    case 3:
        hr = cached ? IUIAutomationWindowPattern_get_CachedIsTopmost(pattern, &result)
                    : IUIAutomationWindowPattern_get_CurrentIsTopmost(pattern, &result);
        break;
    case 4:
        hr = cached ? IUIAutomationWindowPattern_get_CachedWindowVisualState(pattern, &visual)
                    : IUIAutomationWindowPattern_get_CurrentWindowVisualState(pattern, &visual);
        result = visual;
        break;
    default:
        hr = cached ? IUIAutomationWindowPattern_get_CachedWindowInteractionState(pattern, &interaction)
                    : IUIAutomationWindowPattern_get_CurrentWindowInteractionState(pattern, &interaction);
        result = interaction;
        break;
    }
    *out = result;
    return hr;
}

static void test_native_value_selection(HWND hwnd)
{
    static const HRESULT statuses[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL,
            UIA_E_ELEMENTNOTAVAILABLE, UIA_E_INVALIDOPERATION};
    static const char *selection_names[] =
    {
        "SelectionItemPattern_Select", "SelectionItemPattern_AddToSelection", "SelectionItemPattern_RemoveFromSelection",
    };
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *set_value)(HUIAPATTERNOBJECT, LPCWSTR);
    HRESULT (WINAPI *selection[ARRAY_SIZE(selection_names)])(HUIAPATTERNOBJECT);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HUIANODE node = NULL, item = NULL;
    HUIAPATTERNOBJECT value_pattern = NULL, item_pattern = NULL;
    unsigned int i, j;
    BOOL stub;
    HRESULT hr;
    const WCHAR *text;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    set_value = (void *)GetProcAddress(module, "ValuePattern_SetValue");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    ok(get_pattern && set_value && release_pattern, "Native Value exports are missing.\n");
    if (!get_pattern || !set_value || !release_pattern)
        return;
    for (j = 0; j < ARRAY_SIZE(selection_names); j++)
    {
        selection[j] = (void *)GetProcAddress(module, selection_names[j]);
        ok(!!selection[j], "Native selection export %s is missing.\n", selection_names[j]);
        if (!selection[j])
            return;
    }
    set_tree(hwnd, TRUE);
    Root.support_value = TRUE;
    test_native_value = show_native_selection = TRUE;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Getting a native Value node returned %#lx, %p.\n", hr, node);
    if (!node)
        goto done;
    hr = UiaNodeFromProvider(&Child1.IRawElementProviderSimple_iface, &item);
    ok(hr == S_OK && item, "Getting a native selection node returned %#lx, %p.\n", hr, item);
    if (!item)
        goto done;
    hr = get_pattern(node, UIA_ValuePatternId, &value_pattern);
    ok(hr == S_OK && value_pattern, "Getting a native Value object returned %#lx, %p.\n", hr, value_pattern);
    if (!value_pattern)
        goto done;
    hr = get_pattern(item, UIA_SelectionItemPatternId, &item_pattern);
    ok(hr == S_OK && item_pattern, "Getting a native SelectionItem object returned %#lx, %p.\n", hr, item_pattern);
    if (!item_pattern)
        goto done;
    for (i = 0; i < ARRAY_SIZE(statuses); i++)
    {
        for (j = 0; j < 2; j++)
        {
            native_value_status = statuses[i];
            native_value_read_only = j;
            native_value_calls = native_value_read_only_calls = 0;
            lstrcpyW(native_value_text, L"Initial");
            text = i % 2 ? L"" : L"R\x00e9sum\x00e9";
            stub = FALSE;
            _SEH2_TRY
            {
                hr = set_value(value_pattern, text);
            }
            _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
            {
                stub = TRUE;
            }
            _SEH2_END;
            ok(!stub, "Native Value SetValue is a stub.\n");
            if (stub)
                break;
            ok(hr == native_value_status && native_value_calls == 1 && !native_value_read_only_calls &&
                    !wcscmp(native_value_text, text),
                    "Native SetValue case %u, read-only %u returned %#lx, setter calls %u, getter calls %u, text %ls.\n",
                    i, j, hr, native_value_calls, native_value_read_only_calls, native_value_text);
        }
        if (stub)
            break;
    }
    for (i = 0; i < ARRAY_SIZE(statuses); i++)
    {
        BOOL any_stub = FALSE;

        native_selection_status = statuses[i];
        native_selected = FALSE;
        for (j = 0; j < ARRAY_SIZE(selection_names); j++)
        {
            native_selection_operation = 0;
            stub = FALSE;
            _SEH2_TRY
            {
                hr = selection[j](item_pattern);
            }
            _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
            {
                stub = TRUE;
            }
            _SEH2_END;
            ok(!stub, "Native %s is a stub.\n", selection_names[j]);
            any_stub |= stub;
            if (!stub)
                ok(hr == native_selection_status && native_selection_operation == j + 1 &&
                        native_selected == (SUCCEEDED(native_selection_status) && j < 2),
                        "%s case %u returned %#lx, operation %u, selected %d.\n",
                        selection_names[j], i, hr, native_selection_operation, native_selected);
        }
        if (any_stub)
            break;
    }

done:
    if (item_pattern)
        release_pattern(item_pattern);
    if (value_pattern)
        release_pattern(value_pattern);
    if (item)
        UiaNodeRelease(item);
    if (node)
        UiaNodeRelease(node);
    Root.support_value = test_native_value = show_native_selection = FALSE;
}


static void test_native_text_pattern(HWND hwnd)
{
    static const enum SupportedTextSelection selections[] =
    {
        SupportedTextSelection_None, SupportedTextSelection_Single, SupportedTextSelection_Multiple,
    };
    static const int limits[] = {-1, 0, 3};
    static const WCHAR *expected[] = {L"Native text", L"", L"Nat"};
    const struct UiaPoint point = {9.5, -27.25};
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HRESULT (WINAPI *get_selection)(HUIAPATTERNOBJECT, enum SupportedTextSelection *);
    HRESULT (WINAPI *get_document)(HUIAPATTERNOBJECT, HUIATEXTRANGE *);
    HRESULT (WINAPI *range_from_point)(HUIAPATTERNOBJECT, struct UiaPoint, HUIATEXTRANGE *);
    HRESULT (WINAPI *get_text)(HUIATEXTRANGE, int, BSTR *);
    HRESULT (WINAPI *clone)(HUIATEXTRANGE, HUIATEXTRANGE *);
    BOOL (WINAPI *release_range)(HUIATEXTRANGE);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HUIANODE node = NULL;
    HUIAPATTERNOBJECT pattern = NULL;
    HUIATEXTRANGE range = NULL, copy = NULL, from_point = NULL;
    enum SupportedTextSelection selection;
    unsigned int i;
    BOOL stub = FALSE;
    HRESULT hr;
    BSTR text;

    get_selection = (void *)GetProcAddress(module, "TextPattern_get_SupportedTextSelection");
    get_document = (void *)GetProcAddress(module, "TextPattern_get_DocumentRange");
    range_from_point = (void *)GetProcAddress(module, "TextPattern_RangeFromPoint");
    get_text = (void *)GetProcAddress(module, "TextRange_GetText");
    clone = (void *)GetProcAddress(module, "TextRange_Clone");
    release_range = (void *)GetProcAddress(module, "UiaTextRangeRelease");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    ok(get_selection && get_document && range_from_point && get_text && clone && release_range &&
            release_pattern && get_pattern, "Native Text exports are missing.\n");
    if (!get_selection || !get_document || !range_from_point || !get_text || !clone || !release_range ||
            !release_pattern || !get_pattern)
        return;

    set_tree(hwnd, TRUE);
    show_native_text = TRUE;
    native_text_range_refs = 1;
    native_text_status = S_OK;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Native Text node returned %#lx, %p.\n", hr, node);
    if (!node)
        goto done;
    hr = get_pattern(node, UIA_TextPatternId, &pattern);
    ok(hr == S_OK && pattern, "Native Text pattern returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        goto done;
    _SEH2_TRY
    {
        selection = SupportedTextSelection_None;
        hr = get_selection(pattern, &selection);
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        stub = TRUE;
    }
    _SEH2_END;
    ok(!stub, "Native Text SupportedTextSelection is a stub.\n");
    if (stub)
        goto done;

    for (i = 0; i < ARRAY_SIZE(selections); ++i)
    {
        native_text_operation = 0;
        native_text_selection = selections[i];
        selection = (enum SupportedTextSelection)-1;
        hr = get_selection(pattern, &selection);
        ok(hr == S_OK && selection == selections[i] && native_text_operation == 1,
                "SupportedTextSelection case %u returned %#lx, %d, operation %u.\n",
                i, hr, selection, native_text_operation);
    }
    native_text_status = E_ACCESSDENIED;
    native_text_operation = 0;
    hr = get_selection(pattern, &selection);
    ok(hr == E_ACCESSDENIED && selection == SupportedTextSelection_None && native_text_operation == 1,
            "Failing SupportedTextSelection returned %#lx, %d, operation %u.\n",
            hr, selection, native_text_operation);

    native_text_operation = 0;
    hr = get_document(pattern, &range);
    ok(hr == E_ACCESSDENIED && !range && native_text_operation == 3,
            "Failing DocumentRange returned %#lx, %p, operation %u.\n", hr, range, native_text_operation);
    hr = range_from_point(pattern, point, &from_point);
    ok(hr == E_ACCESSDENIED && !from_point && native_text_operation == 2,
            "Failing RangeFromPoint returned %#lx, %p, operation %u.\n", hr, from_point, native_text_operation);

    native_text_status = S_OK;
    native_text_operation = 0;
    hr = get_document(pattern, &range);
    ok(hr == S_OK && range && native_text_operation == 3,
            "DocumentRange returned %#lx, %p, operation %u.\n", hr, range, native_text_operation);
    if (!range)
        goto done;

    native_text_operation = 0;
    hr = range_from_point(pattern, point, &from_point);
    ok(hr == S_OK && from_point && native_text_operation == 2
            && native_text_point.x == point.x && native_text_point.y == point.y,
            "RangeFromPoint returned %#lx, %p, operation %u, point %.2f, %.2f.\n",
            hr, from_point, native_text_operation, native_text_point.x, native_text_point.y);

    native_text_status = E_ACCESSDENIED;
    native_range_operation = 0;
    hr = clone(range, &copy);
    ok(hr == E_ACCESSDENIED && !copy && native_range_operation == 1,
            "Failing Clone returned %#lx, %p, operation %u.\n", hr, copy, native_range_operation);

    native_text_status = S_OK;
    native_range_operation = 0;
    hr = clone(range, &copy);
    ok(hr == S_OK && copy && native_range_operation == 1,
            "Clone returned %#lx, %p, operation %u.\n", hr, copy, native_range_operation);
    if (copy)
    {
        ok(release_range(range), "Releasing the document range failed.\n");
        range = NULL;
        for (i = 0; i < ARRAY_SIZE(limits); ++i)
        {
            native_range_operation = 0;
            text = NULL;
            hr = get_text(copy, limits[i], &text);
            ok(hr == S_OK && text && !wcscmp(text, expected[i]) &&
                    native_range_operation == 2 && native_text_limit == limits[i],
                    "GetText limit %d returned %#lx, %s, operation %u, limit %d.\n",
                    limits[i], hr, wine_dbgstr_w(text), native_range_operation, native_text_limit);
            SysFreeString(text);
        }
        text = NULL;
        native_text_status = E_ACCESSDENIED;
        native_range_operation = 0;
        hr = get_text(copy, -1, &text);
        ok(hr == E_ACCESSDENIED && !text && native_range_operation == 2,
                "Failing GetText returned %#lx, %p, operation %u.\n", hr, text, native_range_operation);
        SysFreeString(text);
        ok(release_range(copy), "Releasing the cloned range failed.\n");
    }
    if (from_point)
        ok(release_range(from_point), "Releasing the range from a point failed.\n");

done:
    if (range)
        release_range(range);
    if (pattern)
        release_pattern(pattern);
    if (node)
        UiaNodeRelease(node);
    trace("Range provider references after release %ld.\n", native_text_range_refs);
    ok(native_text_range_refs == 1, "Expected one range reference after release, got %ld.\n", native_text_range_refs);
    show_native_text = FALSE;
}

static void test_native_text_arrays(HWND hwnd)
{
    static const char *const names[] = {"TextPattern_GetSelection", "TextPattern_GetVisibleRanges"};
    static const WCHAR *const expected[][2] = {{L"Native text", L"Second text"}, {L"Second text", L"Native text"}};
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HRESULT (WINAPI *get_array)(HUIAPATTERNOBJECT, SAFEARRAY **);
    HRESULT (WINAPI *from_variant)(VARIANT *, HUIATEXTRANGE *);
    HRESULT (WINAPI *from_child)(HUIAPATTERNOBJECT, HUIANODE, HUIATEXTRANGE *);
    HRESULT (WINAPI *get_text)(HUIATEXTRANGE, int, BSTR *);
    BOOL (WINAPI *release_range)(HUIATEXTRANGE);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HUIANODE node = NULL, child = NULL;
    HUIAPATTERNOBJECT pattern = NULL;
    HUIATEXTRANGE handles[2], range;
    SAFEARRAY *array;
    LONG low, high, index;
    unsigned int i, j;
    VARTYPE type;
    VARIANT entry;
    BOOL stub = FALSE;
    BSTR text;
    HRESULT hr;

    from_variant = (void *)GetProcAddress(module, "UiaHTextRangeFromVariant");
    from_child = (void *)GetProcAddress(module, "TextPattern_RangeFromChild");
    get_text = (void *)GetProcAddress(module, "TextRange_GetText");
    release_range = (void *)GetProcAddress(module, "UiaTextRangeRelease");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    ok(from_variant && from_child && get_text && release_range && release_pattern && get_pattern,
            "Native Text array exports are missing.\n");
    if (!from_variant || !from_child || !get_text || !release_range || !release_pattern || !get_pattern)
        return;

    set_tree(hwnd, TRUE);
    show_native_text = TRUE;
    native_text_range_refs = 1;
    native_text_status = S_OK;
    native_text_empty_arrays = FALSE;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Native Text array node returned %#lx, %p.\n", hr, node);
    if (!node)
        goto done;
    hr = UiaNodeFromProvider(&Child1.IRawElementProviderSimple_iface, &child);
    ok(hr == S_OK && child, "Native Text child node returned %#lx, %p.\n", hr, child);
    if (!child)
        goto done;
    hr = get_pattern(node, UIA_TextPatternId, &pattern);
    ok(hr == S_OK && pattern, "Native Text array pattern returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        goto done;
    for (i = 0; i < ARRAY_SIZE(names); ++i)
    {
        get_array = (void *)GetProcAddress(module, names[i]);
        ok(!!get_array, "Missing native export %s.\n", names[i]);
        if (!get_array)
            continue;
        array = NULL;
        native_text_operation = 0;
        _SEH2_TRY
        {
            hr = get_array(pattern, &array);
        }
        _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
            stub = TRUE;
        }
        _SEH2_END;
        ok(!stub, "Native %s is a stub.\n", names[i]);
        if (stub)
            goto done;
        ok(hr == S_OK && array && native_text_operation == i + 4,
                "%s returned %#lx, %p, operation %u.\n", names[i], hr, array, native_text_operation);
        if (!array)
            continue;
        type = VT_EMPTY;
        hr = SafeArrayGetVartype(array, &type);
        ok(hr == S_OK && type == VT_VARIANT && SafeArrayGetDim(array) == 1,
                "%s returned a range array with status %#lx, type %#x and %u dimensions.\n",
                names[i], hr, type, SafeArrayGetDim(array));
        if (FAILED(hr) || type != VT_VARIANT || SafeArrayGetDim(array) != 1)
        {
            SafeArrayDestroy(array);
            continue;
        }
        SafeArrayGetLBound(array, 1, &low);
        SafeArrayGetUBound(array, 1, &high);
        ok(low == 0 && high == 1, "%s range bounds %ld to %ld.\n", names[i], low, high);
        if (high - low != 1)
        {
            SafeArrayDestroy(array);
            continue;
        }
        for (j = 0; j < ARRAY_SIZE(handles); ++j)
        {
            index = low + j;
            handles[j] = NULL;
            VariantInit(&entry);
            hr = SafeArrayGetElement(array, &index, &entry);
            if (SUCCEEDED(hr))
            {
                trace("%s range %u variant type %#x.\n", names[i], j, V_VT(&entry));
                hr = from_variant(&entry, &handles[j]);
            }
            ok(hr == S_OK && handles[j], "%s range %u returned %#lx, %p, variant %#x.\n",
                    names[i], j, hr, handles[j], V_VT(&entry));
            VariantClear(&entry);
        }
        SafeArrayDestroy(array);
        for (j = 0; j < ARRAY_SIZE(handles); ++j)
        {
            if (!handles[j])
                continue;
            text = NULL;
            hr = get_text(handles[j], -1, &text);
            ok(hr == S_OK && text && !wcscmp(text, expected[i][j]),
                    "%s range %u text returned %#lx, %s.\n", names[i], j, hr, wine_dbgstr_w(text));
            SysFreeString(text);
            ok(release_range(handles[j]), "Releasing %s range %u failed.\n", names[i], j);
        }
        native_text_empty_arrays = TRUE;
        array = NULL;
        hr = get_array(pattern, &array);
        ok(hr == S_OK && !array, "Empty %s returned %#lx, %p.\n", names[i], hr, array);
        SafeArrayDestroy(array);
        native_text_empty_arrays = FALSE;

        native_text_status = E_ACCESSDENIED;
        array = NULL;
        hr = get_array(pattern, &array);
        ok(hr == E_ACCESSDENIED && !array, "Failing %s returned %#lx, %p.\n", names[i], hr, array);
        SafeArrayDestroy(array);
        native_text_status = S_OK;
    }

    native_text_operation = 0;
    native_text_child_seen = FALSE;
    range = NULL;
    hr = from_child(pattern, child, &range);
    ok(hr == S_OK && range && native_text_operation == 6 && native_text_child_seen,
            "RangeFromChild returned %#lx, %p, operation %u, child %u.\n",
            hr, range, native_text_operation, native_text_child_seen);
    if (range)
    {
        text = NULL;
        hr = get_text(range, -1, &text);
        ok(hr == S_OK && text && !wcscmp(text, L"Second text"),
                "Child range text returned %#lx, %s.\n", hr, wine_dbgstr_w(text));
        SysFreeString(text);
        ok(release_range(range), "Releasing child range failed.\n");
    }

done:
    if (pattern)
        release_pattern(pattern);
    if (child)
        UiaNodeRelease(child);
    if (node)
        UiaNodeRelease(node);
    ok(native_text_range_refs == 1, "Expected one range reference after array test, got %ld.\n",
            native_text_range_refs);
    show_native_text = FALSE;
}

static void test_native_text_range_motion(HWND hwnd)
{
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HRESULT (WINAPI *get_document)(HUIAPATTERNOBJECT, HUIATEXTRANGE *);
    HRESULT (WINAPI *from_point)(HUIAPATTERNOBJECT, struct UiaPoint, HUIATEXTRANGE *);
    HRESULT (WINAPI *compare)(HUIATEXTRANGE, HUIATEXTRANGE, BOOL *);
    HRESULT (WINAPI *compare_endpoints)(HUIATEXTRANGE, enum TextPatternRangeEndpoint, HUIATEXTRANGE,
            enum TextPatternRangeEndpoint, int *);
    HRESULT (WINAPI *expand)(HUIATEXTRANGE, enum TextUnit);
    HRESULT (WINAPI *move)(HUIATEXTRANGE, enum TextUnit, int, int *);
    HRESULT (WINAPI *move_endpoint_by_unit)(HUIATEXTRANGE, enum TextPatternRangeEndpoint, enum TextUnit, int, int *);
    HRESULT (WINAPI *move_endpoint_by_range)(HUIATEXTRANGE, enum TextPatternRangeEndpoint, HUIATEXTRANGE,
            enum TextPatternRangeEndpoint);
    BOOL (WINAPI *release_range)(HUIATEXTRANGE);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HUIANODE node = NULL;
    HUIAPATTERNOBJECT pattern = NULL;
    HUIATEXTRANGE document = NULL, point_range = NULL;
    const struct UiaPoint point = {6.5, 21.75};
    static const HRESULT statuses[] = {S_OK, E_ACCESSDENIED};
    BOOL same, stub = FALSE;
    HRESULT hr, expected;
    int count;
    unsigned int i;

    get_document = (void *)GetProcAddress(module, "TextPattern_get_DocumentRange");
    from_point = (void *)GetProcAddress(module, "TextPattern_RangeFromPoint");
    compare = (void *)GetProcAddress(module, "TextRange_Compare");
    compare_endpoints = (void *)GetProcAddress(module, "TextRange_CompareEndpoints");
    expand = (void *)GetProcAddress(module, "TextRange_ExpandToEnclosingUnit");
    move = (void *)GetProcAddress(module, "TextRange_Move");
    move_endpoint_by_unit = (void *)GetProcAddress(module, "TextRange_MoveEndpointByUnit");
    move_endpoint_by_range = (void *)GetProcAddress(module, "TextRange_MoveEndpointByRange");
    release_range = (void *)GetProcAddress(module, "UiaTextRangeRelease");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    ok(get_document && from_point && compare && compare_endpoints && expand && move &&
            move_endpoint_by_unit && move_endpoint_by_range && release_range && release_pattern && get_pattern,
            "Native Text range movement exports are missing.\n");
    if (!get_document || !from_point || !compare || !compare_endpoints || !expand || !move ||
            !move_endpoint_by_unit || !move_endpoint_by_range || !release_range || !release_pattern || !get_pattern)
        return;

    set_tree(hwnd, TRUE);
    show_native_text = TRUE;
    native_text_range_refs = 1;
    native_text_status = S_OK;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Native range node returned %#lx, %p.\n", hr, node);
    if (!node)
        goto done;
    hr = get_pattern(node, UIA_TextPatternId, &pattern);
    ok(hr == S_OK && pattern, "Native range pattern returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        goto done;
    hr = get_document(pattern, &document);
    ok(hr == S_OK && document, "Native motion document range returned %#lx, %p.\n", hr, document);
    if (!document)
        goto done;
    hr = from_point(pattern, point, &point_range);
    ok(hr == S_OK && point_range, "Native motion point range returned %#lx, %p.\n", hr, point_range);
    if (!point_range)
        goto done;

    _SEH2_TRY
    {
        same = FALSE;
        hr = compare(document, document, &same);
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        stub = TRUE;
    }
    _SEH2_END;
    ok(!stub, "Native TextRange_Compare is a stub.\n");
    if (stub)
        goto done;
    ok(hr == S_OK && same && native_range_operation == 3 && native_range_other == &native_range_provider,
            "Comparing the document range with itself returned %#lx, %d, operation %u.\n",
            hr, same, native_range_operation);
    for (i = 0; i < ARRAY_SIZE(statuses); ++i)
    {
        expected = native_text_status = statuses[i];
        native_range_operation = 0;
        same = TRUE;
        hr = compare(document, point_range, &same);
        ok(hr == expected && !same && native_range_operation == 3 &&
                native_range_other == &native_range_second_provider,
                "Compare returned %#lx, %d, operation %u.\n", hr, same, native_range_operation);

        native_range_operation = 0;
        count = 99;
        hr = compare_endpoints(document, TextPatternRangeEndpoint_End, point_range, TextPatternRangeEndpoint_Start, &count);
        ok(hr == expected && count == (FAILED(expected) ? 0 : -9) && native_range_operation == 4 &&
                native_range_other == &native_range_second_provider && native_range_endpoint == TextPatternRangeEndpoint_End &&
                native_range_other_endpoint == TextPatternRangeEndpoint_Start,
                "CompareEndpoints returned %#lx, %d, operation %u.\n", hr, count, native_range_operation);

        native_range_operation = 0;
        hr = expand(document, TextUnit_Word);
        ok(hr == expected && native_range_operation == 5 && native_range_unit == TextUnit_Word,
                "ExpandToEnclosingUnit returned %#lx, operation %u.\n", hr, native_range_operation);

        native_range_operation = 0;
        count = 99;
        hr = move(document, TextUnit_Line, -7, &count);
        ok(hr == expected && count == (FAILED(expected) ? 0 : -2) && native_range_operation == 6 &&
                native_range_unit == TextUnit_Line && native_range_count == -7,
                "Move returned %#lx, %d, operation %u.\n", hr, count, native_range_operation);

        native_range_operation = 0;
        count = 99;
        hr = move_endpoint_by_unit(document, TextPatternRangeEndpoint_Start, TextUnit_Character, 8, &count);
        ok(hr == expected && count == (FAILED(expected) ? 0 : 3) && native_range_operation == 7 &&
                native_range_endpoint == TextPatternRangeEndpoint_Start && native_range_unit == TextUnit_Character &&
                native_range_count == 8,
                "MoveEndpointByUnit returned %#lx, %d, operation %u.\n", hr, count, native_range_operation);

        native_range_operation = 0;
        hr = move_endpoint_by_range(document, TextPatternRangeEndpoint_Start, point_range, TextPatternRangeEndpoint_End);
        ok(hr == expected && native_range_operation == 8 && native_range_other == &native_range_second_provider &&
                native_range_endpoint == TextPatternRangeEndpoint_Start &&
                native_range_other_endpoint == TextPatternRangeEndpoint_End,
                "MoveEndpointByRange returned %#lx, operation %u.\n", hr, native_range_operation);
    }
done:
    if (point_range)
        release_range(point_range);
    if (document)
        release_range(document);
    if (pattern)
        release_pattern(pattern);
    if (node)
        UiaNodeRelease(node);
    ok(native_text_range_refs == 1, "Expected one range reference after motion test, got %ld.\n", native_text_range_refs);
    show_native_text = FALSE;
}

static void test_native_text_inspection(HWND hwnd)
{
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HRESULT (WINAPI *get_document)(HUIAPATTERNOBJECT, HUIATEXTRANGE *);
    HRESULT (WINAPI *find_attribute)(HUIATEXTRANGE, TEXTATTRIBUTEID, VARIANT, BOOL, HUIATEXTRANGE *);
    HRESULT (WINAPI *find_text)(HUIATEXTRANGE, BSTR, BOOL, BOOL, HUIATEXTRANGE *);
    HRESULT (WINAPI *get_attribute)(HUIATEXTRANGE, TEXTATTRIBUTEID, VARIANT *);
    HRESULT (WINAPI *get_rectangles)(HUIATEXTRANGE, SAFEARRAY **);
    HRESULT (WINAPI *get_enclosing)(HUIATEXTRANGE, HUIANODE *);
    HRESULT (WINAPI *get_text)(HUIATEXTRANGE, int, BSTR *);
    BOOL (WINAPI *release_range)(HUIATEXTRANGE);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HUIANODE node = NULL, enclosing = NULL;
    HUIAPATTERNOBJECT pattern = NULL;
    HUIATEXTRANGE document = NULL, matched[2];
    SAFEARRAY *rectangles = NULL;
    BSTR needle = NULL, text;
    VARIANT value, result;
    VARTYPE type;
    static const HRESULT attribute_errors[] = {E_ACCESSDENIED, E_NOTIMPL, E_INVALIDARG, E_FAIL};
    IUnknown *not_supported = NULL;
    BOOL stub = FALSE;
    HRESULT hr;
    LONG lower, upper, index;
    unsigned int i;
    double position;

    get_document = (void *)GetProcAddress(module, "TextPattern_get_DocumentRange");
    find_attribute = (void *)GetProcAddress(module, "TextRange_FindAttribute");
    find_text = (void *)GetProcAddress(module, "TextRange_FindText");
    get_attribute = (void *)GetProcAddress(module, "TextRange_GetAttributeValue");
    get_rectangles = (void *)GetProcAddress(module, "TextRange_GetBoundingRectangles");
    get_enclosing = (void *)GetProcAddress(module, "TextRange_GetEnclosingElement");
    get_text = (void *)GetProcAddress(module, "TextRange_GetText");
    release_range = (void *)GetProcAddress(module, "UiaTextRangeRelease");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    ok(get_document && find_attribute && find_text && get_attribute && get_rectangles && get_enclosing &&
            get_text && release_range && release_pattern && get_pattern, "Native Text inspection exports are missing.\n");
    if (!get_document || !find_attribute || !find_text || !get_attribute || !get_rectangles || !get_enclosing ||
            !get_text || !release_range || !release_pattern || !get_pattern)
        return;

    set_tree(hwnd, TRUE);
    show_native_text = TRUE;
    native_text_range_refs = 1;
    native_text_status = S_OK;
    native_range_no_match = native_range_empty_attribute = FALSE;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Text inspection node returned %#lx, %p.\n", hr, node);
    if (!node)
        goto done;
    hr = get_pattern(node, UIA_TextPatternId, &pattern);
    ok(hr == S_OK && pattern, "Text inspection pattern returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        goto done;
    hr = get_document(pattern, &document);
    ok(hr == S_OK && document, "Text inspection document returned %#lx, %p.\n", hr, document);
    if (!document)
        goto done;

    VariantInit(&result);
    _SEH2_TRY
    {
        hr = get_attribute(document, UIA_FontNameAttributeId, &result);
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        stub = TRUE;
    }
    _SEH2_END;
    ok(!stub, "Native TextRange_GetAttributeValue is a stub.\n");
    if (stub)
        goto done;
    ok(hr == S_OK && V_VT(&result) == VT_BSTR && V_BSTR(&result) &&
            !wcscmp(V_BSTR(&result), L"Mock face") && native_range_operation == 11 && native_range_search_arguments,
            "GetAttributeValue returned %#lx, type %#x, operation %u.\n", hr, V_VT(&result), native_range_operation);
    VariantClear(&result);

    hr = get_rectangles(document, &rectangles);
    ok(hr == S_OK && rectangles && native_range_operation == 12,
            "GetBoundingRectangles returned %#lx, %p, operation %u.\n", hr, rectangles, native_range_operation);
    if (rectangles)
    {
        type = VT_EMPTY;
        hr = SafeArrayGetVartype(rectangles, &type);
        trace("Bounding rectangles array type %#x.\n", type);
        ok(hr == S_OK && type == VT_R8 && SafeArrayGetDim(rectangles) == 1,
                "Bounding rectangles array returned %#lx, type %#x, dimensions %u.\n",
                hr, type, SafeArrayGetDim(rectangles));
        if (type == VT_R8)
        {
            SafeArrayGetLBound(rectangles, 1, &lower);
            SafeArrayGetUBound(rectangles, 1, &upper);
            ok(lower == 0 && upper == ARRAY_SIZE(native_range_rectangle) - 1,
                    "Bounding rectangles bounds %ld to %ld.\n", lower, upper);
            if (lower == 0 && upper == ARRAY_SIZE(native_range_rectangle) - 1)
            {
                for (index = lower; index <= upper; ++index)
                {
                    position = 0;
                    hr = SafeArrayGetElement(rectangles, &index, &position);
                    ok(hr == S_OK && position == native_range_rectangle[index],
                            "Rectangle position %ld returned %#lx, %.2f.\n", index, hr, position);
                }
            }
        }
        SafeArrayDestroy(rectangles);
        rectangles = NULL;
    }

    hr = get_enclosing(document, &enclosing);
    ok(hr == S_OK && enclosing && native_range_operation == 13,
            "GetEnclosingElement returned %#lx, %p, operation %u.\n", hr, enclosing, native_range_operation);
    if (enclosing)
    {
        VariantInit(&result);
        hr = UiaGetPropertyValue(enclosing, UIA_NamePropertyId, &result);
        ok(hr == S_OK && V_VT(&result) == VT_BSTR && V_BSTR(&result) && !wcscmp(V_BSTR(&result), L"Child1"),
                "Enclosing element name returned %#lx, type %#x.\n", hr, V_VT(&result));
        VariantClear(&result);
        UiaNodeRelease(enclosing);
        enclosing = NULL;
    }

    needle = SysAllocString(L"N\x00e9" L"edle");
    ok(!!needle, "Could not allocate the search string.\n");
    if (!needle)
        goto done;
    VariantInit(&value);
    V_VT(&value) = VT_BOOL;
    V_BOOL(&value) = VARIANT_TRUE;
    matched[0] = matched[1] = NULL;
    hr = find_attribute(document, UIA_IsItalicAttributeId, value, FALSE, &matched[0]);
    ok(hr == S_OK && matched[0] && native_range_operation == 9 && native_range_search_arguments,
            "FindAttribute returned %#lx, %p, operation %u.\n", hr, matched[0], native_range_operation);
    hr = find_text(document, needle, TRUE, TRUE, &matched[1]);
    ok(hr == S_OK && matched[1] && native_range_operation == 10 && native_range_search_arguments,
            "FindText returned %#lx, %p, operation %u.\n", hr, matched[1], native_range_operation);
    for (i = 0; i < ARRAY_SIZE(matched); ++i)
    {
        if (!matched[i])
            continue;
        text = NULL;
        hr = get_text(matched[i], -1, &text);
        ok(hr == S_OK && text && !wcscmp(text, L"Second text"),
                "Matching range %u returned %#lx, %s.\n", i, hr, wine_dbgstr_w(text));
        SysFreeString(text);
        ok(release_range(matched[i]), "Releasing matching range %u failed.\n", i);
        matched[i] = NULL;
    }

    native_range_no_match = TRUE;
    hr = find_attribute(document, UIA_IsItalicAttributeId, value, FALSE, &matched[0]);
    ok(hr == S_OK && !matched[0], "Unmatched FindAttribute returned %#lx, %p.\n", hr, matched[0]);
    hr = find_text(document, needle, TRUE, TRUE, &matched[1]);
    ok(hr == S_OK && !matched[1], "Unmatched FindText returned %#lx, %p.\n", hr, matched[1]);
    native_range_no_match = FALSE;

    hr = UiaGetReservedNotSupportedValue(&not_supported);
    ok(hr == S_OK && not_supported, "Getting the not-supported marker returned %#lx, %p.\n", hr, not_supported);
    for (i = 0; i < ARRAY_SIZE(attribute_errors); ++i)
    {
        native_text_status = attribute_errors[i];
        hr = get_attribute(document, UIA_FontNameAttributeId, &result);
        ok(hr == S_OK && V_VT(&result) == VT_UNKNOWN && V_UNKNOWN(&result) == not_supported,
                "GetAttributeValue provider error %#lx returned %#lx, type %#x.\n",
                native_text_status, hr, V_VT(&result));
        VariantClear(&result);
    }
    native_text_status = S_OK;
    native_range_empty_attribute = TRUE;
    hr = get_attribute(document, UIA_FontNameAttributeId, &result);
    ok(hr == S_OK && V_VT(&result) == VT_UNKNOWN && V_UNKNOWN(&result) == not_supported,
            "Empty GetAttributeValue returned %#lx, type %#x.\n", hr, V_VT(&result));
    VariantClear(&result);
    native_range_empty_attribute = FALSE;

    native_text_status = E_ACCESSDENIED;
    hr = get_rectangles(document, &rectangles);
    ok(hr == E_ACCESSDENIED && !rectangles, "Failing GetBoundingRectangles returned %#lx, %p.\n", hr, rectangles);
    SafeArrayDestroy(rectangles);
    hr = get_enclosing(document, &enclosing);
    ok(hr == E_ACCESSDENIED && !enclosing, "Failing GetEnclosingElement returned %#lx, %p.\n", hr, enclosing);
    if (enclosing)
        UiaNodeRelease(enclosing);
    hr = find_attribute(document, UIA_IsItalicAttributeId, value, FALSE, &matched[0]);
    ok(hr == E_ACCESSDENIED && !matched[0], "Failing FindAttribute returned %#lx, %p.\n", hr, matched[0]);
    hr = find_text(document, needle, TRUE, TRUE, &matched[1]);
    ok(hr == E_ACCESSDENIED && !matched[1], "Failing FindText returned %#lx, %p.\n", hr, matched[1]);
    for (i = 0; i < ARRAY_SIZE(matched); ++i)
    {
        if (matched[i])
            release_range(matched[i]);
    }

done:
    if (not_supported)
        IUnknown_Release(not_supported);
    SysFreeString(needle);
    if (document)
        release_range(document);
    if (pattern)
        release_pattern(pattern);
    if (node)
        UiaNodeRelease(node);
    ok(native_text_range_refs == 1, "Expected one range reference after inspection, got %ld.\n",
            native_text_range_refs);
    show_native_text = FALSE;
}

static void test_native_text_actions(HWND hwnd)
{
    static const char *const names[] = {"TextRange_Select", "TextRange_AddToSelection", "TextRange_RemoveFromSelection"};
    static const WCHAR *const child_names[] = {L"Child1", L"Child2"};
    static const HRESULT statuses[] = {S_OK, E_ACCESSDENIED};
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HRESULT (WINAPI *get_document)(HUIAPATTERNOBJECT, HUIATEXTRANGE *);
    HRESULT (WINAPI *actions[ARRAY_SIZE(names)])(HUIATEXTRANGE);
    HRESULT (WINAPI *scroll)(HUIATEXTRANGE, BOOL);
    HRESULT (WINAPI *get_children)(HUIATEXTRANGE, SAFEARRAY **);
    BOOL (WINAPI *release_range)(HUIATEXTRANGE);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HUIANODE node = NULL, children[ARRAY_SIZE(child_names)];
    HUIAPATTERNOBJECT pattern = NULL;
    HUIATEXTRANGE document = NULL;
    SAFEARRAY *array = NULL;
    HRESULT hr;
    unsigned int i, j;
    VARIANT value;
    VARTYPE type;
    BOOL stub = FALSE;
    LONG lower, upper, index;

    get_document = (void *)GetProcAddress(module, "TextPattern_get_DocumentRange");
    scroll = (void *)GetProcAddress(module, "TextRange_ScrollIntoView");
    get_children = (void *)GetProcAddress(module, "TextRange_GetChildren");
    release_range = (void *)GetProcAddress(module, "UiaTextRangeRelease");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    ok(get_document && scroll && get_children && release_range && release_pattern && get_pattern,
            "Native Text action exports are missing.\n");
    if (!get_document || !scroll || !get_children || !release_range || !release_pattern || !get_pattern)
        return;
    for (i = 0; i < ARRAY_SIZE(actions); ++i)
    {
        actions[i] = (void *)GetProcAddress(module, names[i]);
        ok(!!actions[i], "Native %s export is missing.\n", names[i]);
        if (!actions[i])
            return;
    }

    set_tree(hwnd, TRUE);
    show_native_text = TRUE;
    native_text_range_refs = 1;
    native_text_status = S_OK;
    native_range_empty_children = FALSE;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Native Text action node returned %#lx, %p.\n", hr, node);
    if (!node)
        goto done;
    hr = get_pattern(node, UIA_TextPatternId, &pattern);
    ok(hr == S_OK && pattern, "Native Text action pattern returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        goto done;
    hr = get_document(pattern, &document);
    ok(hr == S_OK && document, "Native Text action document returned %#lx, %p.\n", hr, document);
    if (!document)
        goto done;

    _SEH2_TRY
    {
        hr = actions[0](document);
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        stub = TRUE;
    }
    _SEH2_END;
    ok(!stub, "Native TextRange_Select is a stub.\n");
    if (stub)
        goto done;

    for (i = 0; i < ARRAY_SIZE(statuses); ++i)
    {
        native_text_status = statuses[i];
        for (j = 0; j < ARRAY_SIZE(actions); ++j)
        {
            native_range_operation = 0;
            hr = actions[j](document);
            ok(hr == statuses[i] && native_range_operation == 14 + j,
                    "%s returned %#lx, operation %u.\n", names[j], hr, native_range_operation);
        }
        for (j = 0; j < 2; ++j)
        {
            native_range_operation = 0;
            hr = scroll(document, j);
            ok(hr == statuses[i] && native_range_operation == 17 && native_range_align_top == (BOOL)j,
                    "ScrollIntoView %u returned %#lx, operation %u, align %d.\n",
                    j, hr, native_range_operation, native_range_align_top);
        }
    }

    native_text_status = S_OK;
    native_range_operation = 0;
    hr = get_children(document, &array);
    ok(hr == S_OK && array && native_range_operation == 18,
            "GetChildren returned %#lx, %p, operation %u.\n", hr, array, native_range_operation);
    if (array)
    {
        type = VT_EMPTY;
        hr = SafeArrayGetVartype(array, &type);
        trace("Native Text children array type %#x.\n", type);
        ok(hr == S_OK && SafeArrayGetDim(array) == 1 && type == VT_UNKNOWN,
                "Child array returned %#lx, type %#x, dimensions %u.\n", hr, type, SafeArrayGetDim(array));
        SafeArrayGetLBound(array, 1, &lower);
        SafeArrayGetUBound(array, 1, &upper);
        ok(lower == 0 && upper == 1, "Child bounds %ld to %ld.\n", lower, upper);
        if (lower != 0 || upper != 1 || type != VT_UNKNOWN)
            goto done;
        for (i = 0; i < ARRAY_SIZE(children); ++i)
        {
            index = i;
            children[i] = NULL;
            VariantInit(&value);
            V_VT(&value) = VT_UNKNOWN;
            V_UNKNOWN(&value) = NULL;
            hr = SafeArrayGetElement(array, &index, &V_UNKNOWN(&value));
            if (SUCCEEDED(hr))
            {
                trace("Native Text child %u variant type %#x.\n", i, V_VT(&value));
                hr = UiaHUiaNodeFromVariant(&value, &children[i]);
            }
            ok(hr == S_OK && children[i], "Child element %u returned %#lx, %p.\n", i, hr, children[i]);
            VariantClear(&value);
        }
        SafeArrayDestroy(array);
        array = NULL;
        for (i = 0; i < ARRAY_SIZE(children); ++i)
        {
            if (!children[i])
                continue;
            VariantInit(&value);
            hr = UiaGetPropertyValue(children[i], UIA_NamePropertyId, &value);
            ok(hr == S_OK && V_VT(&value) == VT_BSTR && V_BSTR(&value) && !wcscmp(V_BSTR(&value), child_names[i]),
                    "Child %u name returned %#lx, type %#x.\n", i, hr, V_VT(&value));
            VariantClear(&value);
            UiaNodeRelease(children[i]);
        }
    }
    native_range_empty_children = TRUE;
    hr = get_children(document, &array);
    trace("Empty children returned %#lx, array present %u.\n", hr, !!array);
    ok(hr == S_OK && !array, "Empty GetChildren returned %#lx, %p.\n", hr, array);
    SafeArrayDestroy(array);
    array = NULL;

    native_range_empty_children = FALSE;
    native_text_status = E_ACCESSDENIED;
    hr = get_children(document, &array);
    ok(hr == E_ACCESSDENIED && !array, "Failing GetChildren returned %#lx, %p.\n", hr, array);

done:
    SafeArrayDestroy(array);
    if (document)
        release_range(document);
    if (pattern)
        release_pattern(pattern);
    if (node)
        UiaNodeRelease(node);
    ok(native_text_range_refs == 1, "Expected one range reference after actions, got %ld.\n", native_text_range_refs);
    show_native_text = FALSE;
}

static void test_native_synchronized_input(HWND hwnd)
{
    static const enum SynchronizedInputType types[] =
    {
        SynchronizedInputType_KeyUp, SynchronizedInputType_KeyDown,
        SynchronizedInputType_KeyUp | SynchronizedInputType_KeyDown,
        SynchronizedInputType_LeftMouseUp, SynchronizedInputType_RightMouseDown,
    };
    static const HRESULT statuses[] = {S_OK, S_FALSE, UIA_E_INVALIDOPERATION, E_ACCESSDENIED};
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *start)(HUIAPATTERNOBJECT, enum SynchronizedInputType);
    HRESULT (WINAPI *cancel)(HUIAPATTERNOBJECT);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HUIANODE node = NULL;
    HUIAPATTERNOBJECT pattern = NULL;
    HRESULT hr;
    unsigned int i, j;
    BOOL stub = FALSE;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    start = (void *)GetProcAddress(module, "SynchronizedInputPattern_StartListening");
    cancel = (void *)GetProcAddress(module, "SynchronizedInputPattern_Cancel");
    ok(!!start, "Native synchronized input StartListening export is missing.\n");
    ok(!!cancel, "Native synchronized input Cancel export is missing.\n");
    if (!get_pattern || !release_pattern || !start || !cancel)
        return;

    set_tree(hwnd, TRUE);
    show_synchronized_input = TRUE;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Getting a native synchronized input node returned %#lx, %p.\n", hr, node);
    if (!node)
        goto done;
    hr = get_pattern(node, UIA_SynchronizedInputPatternId, &pattern);
    ok(hr == S_OK && pattern, "Getting a native synchronized input pattern returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        goto done;

    _SEH2_TRY
    {
        hr = start(pattern, types[0]);
    }
    _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        stub = TRUE;
    }
    _SEH2_END;
    ok(!stub, "Native synchronized input StartListening is a stub.\n");
    if (stub)
        goto done;
    for (i = 0; i < ARRAY_SIZE(statuses); ++i)
    {
        synchronized_input_status = statuses[i];
        for (j = 0; j < ARRAY_SIZE(types); ++j)
        {
            synchronized_input_operation = 0;
            hr = start(pattern, types[j]);
            ok(hr == statuses[i] && synchronized_input_operation == 1 && synchronized_input_type == types[j],
               "StartListening type %#x returned %#lx, operation %u, type %#x.\n",
               types[j], hr, synchronized_input_operation, synchronized_input_type);
        }
        synchronized_input_operation = 0;
        hr = cancel(pattern);
        ok(hr == statuses[i] && synchronized_input_operation == 2,
           "Cancel returned %#lx and operation %u.\n", hr, synchronized_input_operation);
    }

done:
    if (pattern)
        release_pattern(pattern);
    if (node)
        UiaNodeRelease(node);
    show_synchronized_input = FALSE;
}

static void test_native_scroll_actions(HWND hwnd)
{
    static const HRESULT statuses[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL,
            UIA_E_ELEMENTNOTAVAILABLE, UIA_E_INVALIDOPERATION};
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *scroll)(HUIAPATTERNOBJECT, enum ScrollAmount, enum ScrollAmount);
    HRESULT (WINAPI *set_percent)(HUIAPATTERNOBJECT, double, double);
    HRESULT (WINAPI *from_variant)(VARIANT *, HUIAPATTERNOBJECT *);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    PATTERNID id = UIA_ScrollPatternId;
    struct UiaCondition condition = {ConditionType_True};
    struct UiaCacheRequest request = {&condition, TreeScope_Element, NULL, 0, &id, 1, AutomationElementMode_None};
    HUIANODE node = NULL;
    HUIAPATTERNOBJECT patterns[2] = {0};
    SAFEARRAY *cache = NULL;
    BSTR tree = NULL;
    LONG index[] = {0, 1};
    unsigned int i, source;
    BOOL scroll_stub = FALSE, percent_stub = FALSE;
    VARIANT value;
    HRESULT hr;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    scroll = (void *)GetProcAddress(module, "ScrollPattern_Scroll");
    set_percent = (void *)GetProcAddress(module, "ScrollPattern_SetScrollPercent");
    from_variant = (void *)GetProcAddress(module, "UiaHPatternObjectFromVariant");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    ok(get_pattern && scroll && set_percent && from_variant && release_pattern, "Missing native Scroll exports.\n");
    if (!get_pattern || !scroll || !set_percent || !from_variant || !release_pattern)
        return;

    set_tree(hwnd, TRUE);
    show_scroll_pattern = TRUE;
    hr = UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node);
    ok(hr == S_OK && node, "Getting a Scroll node returned %#lx, %p.\n", hr, node);
    if (FAILED(hr) || !node)
        goto done;
    hr = get_pattern(node, id, &patterns[0]);
    ok(hr == S_OK && patterns[0], "Getting a live Scroll object returned %#lx, %p.\n", hr, patterns[0]);
    if (!patterns[0])
        goto done;
    hr = UiaGetUpdatedCache(node, &request, NormalizeState_None, NULL, &cache, &tree);
    ok(hr == S_OK && cache, "Getting a native Scroll cache returned %#lx, %p.\n", hr, cache);
    if (cache)
    {
        VariantInit(&value);
        hr = SafeArrayGetElement(cache, index, &value);
        ok(hr == S_OK, "Reading the native Scroll cache returned %#lx.\n", hr);
        if (SUCCEEDED(hr))
        {
            hr = from_variant(&value, &patterns[1]);
            ok(hr == S_OK && patterns[1], "Getting a cached Scroll object returned %#lx, %p.\n", hr, patterns[1]);
        }
        VariantClear(&value);
    }

    for (source = 0; source < ARRAY_SIZE(patterns) && patterns[source]; source++)
    {
        winetest_push_context("Scroll object %u", source);
        for (i = 0; i < ARRAY_SIZE(statuses); i++)
        {
            scroll_status = statuses[i];
            scroll_operation = 0;
            _SEH2_TRY
            {
                hr = scroll(patterns[source], ScrollAmount_LargeDecrement, ScrollAmount_NoAmount);
            }
            _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
            {
                scroll_stub = TRUE;
            }
            _SEH2_END;
            ok(!scroll_stub, "Native Scroll is a stub.\n");
            if (!scroll_stub)
                ok(hr == scroll_status && scroll_operation == 1 && scroll_horizontal == ScrollAmount_LargeDecrement &&
                        scroll_vertical == ScrollAmount_NoAmount,
                        "Native Scroll returned %#lx, operation %u, arguments %g, %g.\n",
                        hr, scroll_operation, scroll_horizontal, scroll_vertical);

            scroll_operation = 0;
            _SEH2_TRY
            {
                hr = set_percent(patterns[source], -1.0, 62.125);
            }
            _SEH2_EXCEPT(_SEH2_GetExceptionCode() == 0x80000100 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
            {
                percent_stub = TRUE;
            }
            _SEH2_END;
            ok(!percent_stub, "Native SetScrollPercent is a stub.\n");
            if (!percent_stub)
                ok(hr == scroll_status && scroll_operation == 2 && scroll_horizontal == -1.0 && scroll_vertical == 62.125,
                        "Native SetScrollPercent returned %#lx, operation %u, arguments %g, %g.\n",
                        hr, scroll_operation, scroll_horizontal, scroll_vertical);
            if (scroll_stub || percent_stub)
                break;
        }
        winetest_pop_context();
        if (scroll_stub || percent_stub)
            break;
    }

done:
    for (i = 0; i < ARRAY_SIZE(patterns); i++)
        if (patterns[i])
            release_pattern(patterns[i]);
    if (cache)
        SafeArrayDestroy(cache);
    SysFreeString(tree);
    if (node)
        UiaNodeRelease(node);
    show_scroll_pattern = FALSE;
}

static void test_window_pattern(IUIAutomation *uia, HWND hwnd)
{
    static const HRESULT statuses[] = {S_OK, S_FALSE, E_ACCESSDENIED, E_NOTIMPL,
            UIA_E_ELEMENTNOTAVAILABLE, UIA_E_INVALIDOPERATION};
    static const int initial_values[] = {TRUE, FALSE, TRUE, FALSE, WindowVisualState_Maximized,
            WindowInteractionState_BlockedByModalWindow};
    static const int updated_values[] = {FALSE, FALSE, TRUE, FALSE, WindowVisualState_Minimized,
            WindowInteractionState_ReadyForUserInteraction};
    HRESULT (WINAPI *get_pattern)(HUIANODE, PATTERNID, HUIAPATTERNOBJECT *);
    HRESULT (WINAPI *set_state)(HUIAPATTERNOBJECT, enum WindowVisualState);
    HRESULT (WINAPI *close_window)(HUIAPATTERNOBJECT);
    HRESULT (WINAPI *wait_idle)(HUIAPATTERNOBJECT, int, BOOL *);
    BOOL (WINAPI *release_pattern)(HUIAPATTERNOBJECT);
    HMODULE module = GetModuleHandleW(L"uiautomationcore.dll");
    IUIAutomationElement *root = NULL, *cached = NULL;
    IUIAutomationWindowPattern *window = NULL;
    IUIAutomationCacheRequest *request;
    IUnknown *not_supported;
    HUIANODE node = NULL;
    HUIAPATTERNOBJECT native = NULL;
    unsigned int i, j;
    BOOL idle;
    int result, expected;
    HRESULT hr, expected_hr, action_hr;
    VARIANT value;

    set_tree(hwnd, TRUE);
    show_window_pattern = TRUE;
    window_pattern_status = S_OK;
    window_capabilities[0] = TRUE;
    window_capabilities[1] = FALSE;
    window_capabilities[2] = TRUE;
    window_capabilities[3] = FALSE;
    window_visual_state = WindowVisualState_Maximized;
    window_interaction_state = WindowInteractionState_BlockedByModalWindow;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting a Window element returned %#lx, %p.\n", hr, root);
    if (FAILED(hr) || !root)
        goto done;
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_WindowPatternId, &IID_IUIAutomationWindowPattern,
            (void **)&window);
    ok(hr == S_OK && window, "Getting a current Window pattern returned %#lx, %p.\n", hr, window);
    if (!window)
        goto done;

    get_pattern = (void *)GetProcAddress(module, "UiaGetPatternProvider");
    set_state = (void *)GetProcAddress(module, "WindowPattern_SetWindowVisualState");
    close_window = (void *)GetProcAddress(module, "WindowPattern_Close");
    wait_idle = (void *)GetProcAddress(module, "WindowPattern_WaitForInputIdle");
    release_pattern = (void *)GetProcAddress(module, "UiaPatternRelease");
    ok(get_pattern && set_state && close_window && wait_idle && release_pattern, "Missing native Window export.\n");
    if (get_pattern && set_state && close_window && wait_idle && release_pattern &&
            SUCCEEDED(UiaNodeFromProvider(&Root.IRawElementProviderSimple_iface, &node)) && node)
        get_pattern(node, UIA_WindowPatternId, &native);
    ok(!!native, "Getting a native Window object failed.\n");
    UiaGetReservedNotSupportedValue(&not_supported);
    for (i = 0; i < ARRAY_SIZE(statuses); i++)
    {
        winetest_push_context("Window provider status %#lx", statuses[i]);
        window_pattern_status = statuses[i];
        window_pattern_idle = !(i & 1);
        expected_hr = i < 4 ? S_OK : window_pattern_status;
        action_hr = SUCCEEDED(window_pattern_status) ? S_OK : window_pattern_status;
        for (j = 0; j < ARRAY_SIZE(window_pattern_properties); j++)
        {
            VARTYPE expected_type = j < 4 ? VT_BOOL : VT_I4;

            expected = i < 2 ? initial_values[j] : 0;
            result = 77;
            hr = window_pattern_read(window, j, FALSE, &result);
            ok(hr == expected_hr && result == (i < 4 ? expected : 77),
                    "Current property %u returned %#lx, value %d.\n", j, hr, result);
            VariantInit(&value);
            hr = IUIAutomationElement_GetCurrentPropertyValue(root, window_pattern_properties[j], &value);
            ok(hr == expected_hr && (i < 4 ? V_VT(&value) == expected_type &&
                    (j < 4 ? V_BOOL(&value) == (expected ? VARIANT_TRUE : VARIANT_FALSE)
                           : V_I4(&value) == expected) : V_VT(&value) == VT_EMPTY),
                    "Generic property %u returned %#lx, type %u.\n", j, hr, V_VT(&value));
            VariantClear(&value);
            hr = IUIAutomationElement_GetCurrentPropertyValueEx(root, window_pattern_properties[j], TRUE, &value);
            ok(hr == expected_hr && (i < 2 ? V_VT(&value) == expected_type &&
                    (j < 4 ? V_BOOL(&value) == (expected ? VARIANT_TRUE : VARIANT_FALSE)
                           : V_I4(&value) == expected) : i < 4 ? V_VT(&value) == VT_UNKNOWN &&
                    V_UNKNOWN(&value) == not_supported : V_VT(&value) == VT_EMPTY),
                    "Explicit property %u returned %#lx, type %u.\n", j, hr, V_VT(&value));
            VariantClear(&value);
        }

        window_pattern_operation = 0;
        hr = IUIAutomationWindowPattern_SetWindowVisualState(window, WindowVisualState_Minimized);
        ok(hr == action_hr && window_pattern_operation == 1 && window_pattern_argument == WindowVisualState_Minimized,
                "SetWindowVisualState returned %#lx, operation %u, argument %d.\n",
                hr, window_pattern_operation, window_pattern_argument);
        window_pattern_operation = 0;
        hr = IUIAutomationWindowPattern_Close(window);
        ok(hr == action_hr && window_pattern_operation == 2, "Close returned %#lx, operation %u.\n",
                hr, window_pattern_operation);
        idle = 77;
        window_pattern_operation = 0;
        hr = IUIAutomationWindowPattern_WaitForInputIdle(window, 125, &idle);
        ok(hr == action_hr && window_pattern_operation == 3 && window_pattern_argument == 125 && idle == (i == 0),
                "WaitForInputIdle returned %#lx, operation %u, timeout %d, idle %d.\n",
                hr, window_pattern_operation, window_pattern_argument, idle);
        if (native)
        {
            window_pattern_operation = 0;
            hr = set_state(native, WindowVisualState_Maximized);
            ok(hr == window_pattern_status && window_pattern_operation == 1 &&
                    window_pattern_argument == WindowVisualState_Maximized,
                    "Native SetWindowVisualState returned %#lx, operation %u, argument %d.\n",
                    hr, window_pattern_operation, window_pattern_argument);
            window_pattern_operation = 0;
            hr = close_window(native);
            ok(hr == window_pattern_status && window_pattern_operation == 2,
                    "Native Close returned %#lx, operation %u.\n", hr, window_pattern_operation);
            idle = 77;
            window_pattern_operation = 0;
            hr = wait_idle(native, 250, &idle);
            ok(hr == window_pattern_status && window_pattern_operation == 3 &&
                    window_pattern_argument == 250 && idle == (i == 0),
                    "Native WaitForInputIdle returned %#lx, operation %u, timeout %d, idle %d.\n",
                    hr, window_pattern_operation, window_pattern_argument, idle);
        }
        winetest_pop_context();
    }


    window_pattern_writes_idle = TRUE;
    window_pattern_idle = 42;
    window_pattern_status = E_ACCESSDENIED;
    idle = 77;
    hr = IUIAutomationWindowPattern_WaitForInputIdle(window, 125, &idle);
    ok(hr == E_ACCESSDENIED && idle == 42, "WaitForInputIdle output on failure returned %#lx, idle %d.\n", hr, idle);
    if (native)
    {
        idle = 77;
        hr = wait_idle(native, 250, &idle);
        ok(hr == E_ACCESSDENIED && idle == 42, "Native wait output on failure returned %#lx, idle %d.\n", hr, idle);
    }
    window_pattern_writes_idle = FALSE;
    window_pattern_status = S_FALSE;
    idle = 77;
    hr = IUIAutomationWindowPattern_WaitForInputIdle(window, 125, &idle);
    ok(hr == S_OK && idle == 42, "WaitForInputIdle output on success returned %#lx, idle %d.\n", hr, idle);
    if (native)
    {
        idle = 77;
        hr = wait_idle(native, 250, &idle);
        ok(hr == S_FALSE && idle == 42, "Native wait output on success returned %#lx, idle %d.\n", hr, idle);
    }

    window_pattern_status = S_OK;
    window_pattern_operation = 0;
    hr = IUIAutomationWindowPattern_WaitForInputIdle(window, 125, NULL);
    ok(hr == E_POINTER && !window_pattern_operation,
            "Null WaitForInputIdle returned %#lx, operation %u.\n", hr, window_pattern_operation);
    if (native)
    {
        window_pattern_operation = 0;
        hr = wait_idle(native, 250, NULL);
        ok(hr == E_INVALIDARG && !window_pattern_operation,
                "Null native WaitForInputIdle returned %#lx, operation %u.\n", hr, window_pattern_operation);
    }
    IUIAutomationWindowPattern_Release(window);
    window = NULL;
    for (i = 0; i < 4; i++)
    {
        window_capabilities[0] = TRUE;
        window_visual_state = WindowVisualState_Maximized;
        window_interaction_state = WindowInteractionState_BlockedByModalWindow;
        request = create_cache_request(uia, TreeScope_Element,
                i < 2 ? AutomationElementMode_None : AutomationElementMode_Full);
        if (!request)
            continue;
        hr = IUIAutomationCacheRequest_AddPattern(request, UIA_WindowPatternId);
        ok(hr == S_OK, "Adding a Window pattern returned %#lx.\n", hr);
        if (i & 1)
            for (j = 0; j < ARRAY_SIZE(window_pattern_properties); j++)
            {
                hr = IUIAutomationCacheRequest_AddProperty(request, window_pattern_properties[j]);
                ok(hr == S_OK, "Adding Window property %u returned %#lx.\n", j, hr);
            }
        hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
        IUIAutomationCacheRequest_Release(request);
        ok(hr == S_OK && cached, "Building a Window cache returned %#lx, %p.\n", hr, cached);
        if (FAILED(hr) || !cached)
            continue;
        window_capabilities[0] = FALSE;
        window_visual_state = WindowVisualState_Minimized;
        window_interaction_state = WindowInteractionState_ReadyForUserInteraction;
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_WindowPatternId, &IID_IUIAutomationWindowPattern,
                (void **)&window);
        ok(hr == S_OK && window, "Getting a cached Window pattern returned %#lx, %p.\n", hr, window);
        if (window)
        {
            for (j = 0; j < ARRAY_SIZE(window_pattern_properties); j++)
            {
                result = 77;
                hr = window_pattern_read(window, j, TRUE, &result);
                ok(hr == (i & 1 ? S_OK : E_INVALIDARG) && result == (i & 1 ? initial_values[j] : 77),
                        "Cached property %u, request %u returned %#lx, value %d.\n", j, i, hr, result);
                result = 77;
                hr = window_pattern_read(window, j, FALSE, &result);
                ok(hr == S_OK && result == updated_values[j],
                        "Live property %u, request %u returned %#lx, value %d.\n", j, i, hr, result);
            }
            window_pattern_operation = 0;
            hr = IUIAutomationWindowPattern_Close(window);
            ok(hr == S_OK && window_pattern_operation == 2, "Cached Close returned %#lx, operation %u.\n",
                    hr, window_pattern_operation);
            IUIAutomationWindowPattern_Release(window);
            window = NULL;
        }
        IUIAutomationElement_Release(cached);
        cached = NULL;
    }

done:
    if (native)
        release_pattern(native);
    if (node)
        UiaNodeRelease(node);
    if (root)
        IUIAutomationElement_Release(root);
    show_window_pattern = FALSE;
}

static unsigned int plain_window_close_messages;
static LRESULT WINAPI PlainWindowProc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_CLOSE)
    {
        plain_window_close_messages++;
        return 0;
    }
    return DefWindowProcW(hwnd, message, wparam, lparam);
}

static void drain_plain_window_messages(void)
{
    MSG message;

    while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
        DispatchMessageW(&message);
}

struct value_edit_thread
{
    HANDLE ready, stop;
    HWND edit;
};

static DWORD WINAPI value_edit_window_thread(void *arg)
{
    struct value_edit_thread *data = arg;
    MSG message;
    HRESULT hr;
    HWND parent;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(hr))
    {
        SetEvent(data->ready);
        return 1;
    }

    parent = CreateWindowExW(0, L"PlainUiaValueThread", L"parent", WS_OVERLAPPEDWINDOW,
            100, 100, 240, 140, NULL, NULL, GetModuleHandleW(NULL), NULL);
    if (parent)
        data->edit = CreateWindowW(L"Edit", L"remote initial", WS_CHILD | WS_VISIBLE | ES_MULTILINE,
                4, 4, 180, 80, parent, NULL, GetModuleHandleW(NULL), NULL);
    SetEvent(data->ready);

    while (MsgWaitForMultipleObjects(1, &data->stop, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1)
    {
        while (PeekMessageW(&message, NULL, 0, 0, PM_REMOVE))
            DispatchMessageW(&message);
    }

    if (parent)
        DestroyWindow(parent);
    CoUninitialize();
    return 0;
}

static void test_native_edit_value_other_thread(IUIAutomation *uia)
{
    struct value_edit_thread data = {0};
    IUIAutomationValuePattern *pattern = NULL;
    IUIAutomationElement *element = NULL;
    WNDCLASSW klass = {0};
    WCHAR window_text[64];
    HANDLE thread = NULL;
    BOOL read_only;
    BSTR text = NULL;
    HRESULT hr;
    DWORD wait;

    klass.lpfnWndProc = PlainWindowProc;
    klass.hInstance = GetModuleHandleW(NULL);
    klass.lpszClassName = L"PlainUiaValueThread";
    if (!RegisterClassW(&klass))
    {
        ok(0, "RegisterClassW failed with %lu.\n", GetLastError());
        return;
    }

    data.ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    data.stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(data.ready && data.stop, "Could not create cross-thread edit events\n");
    if (!data.ready || !data.stop)
        goto done;

    thread = CreateThread(NULL, 0, value_edit_window_thread, &data, 0, NULL);
    ok(thread != NULL, "Could not create the edit provider thread\n");
    if (!thread)
        goto done;

    wait = WaitForSingleObject(data.ready, 5000);
    ok(wait == WAIT_OBJECT_0, "Waiting for the edit provider returned %#lx\n", wait);
    ok(data.edit != NULL, "The edit provider did not create its control\n");
    if (!data.edit)
        goto done;

    hr = IUIAutomation_ElementFromHandle(uia, data.edit, &element);
    ok(hr == S_OK && element, "Getting the cross-thread edit element returned %#lx, %p\n", hr, element);
    if (!element)
        goto done;

    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_ValuePatternId,
            &IID_IUIAutomationValuePattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting the cross-thread edit Value pattern returned %#lx, %p\n", hr, pattern);
    if (!pattern)
        goto done;

    hr = IUIAutomationValuePattern_get_CurrentValue(pattern, &text);
    ok(hr == S_OK && text && !lstrcmpW(text, L"remote initial"),
            "Cross-thread edit CurrentValue returned %#lx, %s\n", hr, wine_dbgstr_w(text));
    SysFreeString(text);
    text = NULL;

    read_only = TRUE;
    hr = IUIAutomationValuePattern_get_CurrentIsReadOnly(pattern, &read_only);
    ok(hr == S_OK && !read_only, "Cross-thread edit IsReadOnly returned %#lx, %d\n", hr, read_only);

    hr = set_test_value(pattern, L"remote changed");
    ok(hr == S_OK, "Cross-thread edit SetValue returned %#lx\n", hr);
    memset(window_text, 0, sizeof(window_text));
    GetWindowTextW(data.edit, window_text, ARRAY_SIZE(window_text));
    ok(!lstrcmpW(window_text, L"remote changed"), "Cross-thread edit text after SetValue is %s\n",
            wine_dbgstr_w(window_text));

    hr = IUIAutomationValuePattern_get_CurrentValue(pattern, &text);
    ok(hr == S_OK && text && !lstrcmpW(text, L"remote changed"),
            "Updated cross-thread edit CurrentValue returned %#lx, %s\n", hr, wine_dbgstr_w(text));
    SysFreeString(text);
    text = NULL;

    {
        IUIAutomationValuePattern *cached_pattern = NULL;
        IUIAutomationCacheRequest *request;
        IUIAutomationElement *cached = NULL;

        request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
        ok(request != NULL, "Could not create the cross-thread value cache request\n");
        if (request)
        {
            hr = IUIAutomationCacheRequest_AddPattern(request, UIA_ValuePatternId);
            ok(hr == S_OK, "Requesting cross-thread Value returned %#lx\n", hr);
            hr = IUIAutomationCacheRequest_AddProperty(request, UIA_ValueValuePropertyId);
            ok(hr == S_OK, "Requesting cross-thread Value.Value returned %#lx\n", hr);
            hr = IUIAutomationCacheRequest_AddProperty(request, UIA_ValueIsReadOnlyPropertyId);
            ok(hr == S_OK, "Requesting cross-thread Value.IsReadOnly returned %#lx\n", hr);
            hr = IUIAutomationElement_BuildUpdatedCache(element, request, &cached);
            IUIAutomationCacheRequest_Release(request);
            ok(hr == S_OK && cached, "Building the cross-thread edit cache returned %#lx, %p\n", hr, cached);
        }
        if (cached)
        {
            hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_ValuePatternId,
                    &IID_IUIAutomationValuePattern, (void **)&cached_pattern);
            ok(hr == S_OK && cached_pattern, "Getting the cross-thread cached Value pattern returned %#lx, %p\n",
                    hr, cached_pattern);
            if (cached_pattern)
            {
                hr = IUIAutomationValuePattern_get_CachedValue(cached_pattern, &text);
                ok(hr == S_OK && text && !lstrcmpW(text, L"remote changed"),
                        "Cross-thread CachedValue returned %#lx, %s\n", hr, wine_dbgstr_w(text));
                SysFreeString(text);
                text = NULL;

                read_only = TRUE;
                hr = IUIAutomationValuePattern_get_CachedIsReadOnly(cached_pattern, &read_only);
                ok(hr == S_OK && !read_only, "Cross-thread CachedIsReadOnly returned %#lx, %d\n", hr, read_only);

                read_only = TRUE;
                hr = IUIAutomationValuePattern_get_CurrentIsReadOnly(cached_pattern, &read_only);
                ok(hr == S_OK && !read_only, "Cross-thread live IsReadOnly through the cached pattern returned %#lx, %d\n",
                        hr, read_only);
                IUIAutomationValuePattern_Release(cached_pattern);
            }
            IUIAutomationElement_Release(cached);
        }
    }

done:
    if (pattern)
        IUIAutomationValuePattern_Release(pattern);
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
    UnregisterClassW(klass.lpszClassName, klass.hInstance);
}

static void test_hwnd_window_pattern(IUIAutomation *uia, HWND fixture)
{
    static const struct
    {
        DWORD style, ex_style;
        BOOL owned, owner_disabled, available;
        int properties[6];
    }
    cases[] =
    {
        {WS_OVERLAPPEDWINDOW | WS_VISIBLE, 0, FALSE, FALSE, TRUE,
            {TRUE, TRUE, FALSE, FALSE, WindowVisualState_Normal, WindowInteractionState_ReadyForUserInteraction}},
        {WS_CAPTION | WS_SYSMENU | WS_VISIBLE, 0, FALSE, FALSE, TRUE,
            {FALSE, FALSE, FALSE, FALSE, WindowVisualState_Normal, WindowInteractionState_ReadyForUserInteraction}},
        {WS_POPUP | WS_VISIBLE, 0, FALSE, FALSE, FALSE},
        {WS_POPUP | WS_CAPTION | WS_VISIBLE, WS_EX_TOPMOST, FALSE, FALSE, TRUE,
            {FALSE, FALSE, FALSE, TRUE, WindowVisualState_Normal, WindowInteractionState_ReadyForUserInteraction}},
        {WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, 0, TRUE, TRUE, TRUE,
            {FALSE, FALSE, TRUE, FALSE, WindowVisualState_Normal, WindowInteractionState_ReadyForUserInteraction}},
        {WS_CHILD | WS_CAPTION | WS_SYSMENU | WS_VISIBLE, 0, TRUE, FALSE, FALSE},
        {WS_OVERLAPPEDWINDOW, WS_EX_TOPMOST, FALSE, FALSE, TRUE,
            {TRUE, TRUE, FALSE, TRUE, WindowVisualState_Normal, WindowInteractionState_ReadyForUserInteraction}},
        {WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_DISABLED | WS_VISIBLE, 0, FALSE, FALSE, TRUE,
            {FALSE, FALSE, FALSE, FALSE, WindowVisualState_Normal, WindowInteractionState_Running}},
    };
    WNDCLASSW klass = {0};
    HWND owner, child;
    IUIAutomationElement *element = NULL;
    IUIAutomationWindowPattern *window = NULL;
    BOOL idle;
    HRESULT hr;
    unsigned int i, j;
    int value;
    VARIANT available;

    klass.lpfnWndProc = PlainWindowProc;
    klass.hInstance = GetModuleHandleW(NULL);
    klass.lpszClassName = L"PlainUiaWindowTest";
    if (!RegisterClassW(&klass))
    {
        ok(0, "RegisterClassW failed with %lu.\n", GetLastError());
        return;
    }
    owner = CreateWindowExW(0, klass.lpszClassName, L"owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            80, 100, 320, 240, NULL, NULL, klass.hInstance, NULL);
    ok(!!owner, "Creating an owner window failed.\n");
    if (!owner)
        goto done;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        EnableWindow(owner, !cases[i].owner_disabled);
        child = CreateWindowExW(cases[i].ex_style, klass.lpszClassName, L"test", cases[i].style,
                300, 200, 280, 190, cases[i].owned ? owner : NULL, NULL, klass.hInstance, NULL);
        ok(!!child, "Creating a Window pattern fixture %u failed.\n", i);
        if (!child)
            continue;

        winetest_push_context("Window pattern fixture %u", i);
        hr = IUIAutomation_ElementFromHandle(uia, child, &element);
        ok(hr == S_OK && element, "ElementFromHandle returned %#lx, %p.\n", hr, element);
        if (element)
        {
            hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_WindowPatternId,
                    &IID_IUIAutomationWindowPattern, (void **)&window);
            ok(hr == S_OK && !!window == cases[i].available, "Current Window pattern returned %#lx, %p.\n", hr, window);
            VariantInit(&available);
            hr = IUIAutomationElement_GetCurrentPropertyValue(element, UIA_IsWindowPatternAvailablePropertyId, &available);
            ok(hr == S_OK && V_VT(&available) == VT_BOOL &&
                    V_BOOL(&available) == (cases[i].available ? VARIANT_TRUE : VARIANT_FALSE),
                    "Window pattern availability returned %#lx, type %u.\n", hr, V_VT(&available));
            VariantClear(&available);
        }

        if (window)
        {
            for (j = 0; j < ARRAY_SIZE(cases[i].properties); j++)
            {
                value = -1;
                hr = window_pattern_read(window, j, FALSE, &value);
                ok(hr == S_OK && value == cases[i].properties[j], "Window attribute %u returned %#lx, %d.\n",
                        j, hr, value);
            }

            if (!i)
            {
                idle = TRUE;
                hr = IUIAutomationWindowPattern_WaitForInputIdle(window, 50, &idle);
                ok(hr == E_NOTIMPL && !idle, "WaitForInputIdle returned %#lx, %d.\n", hr, idle);
                hr = IUIAutomationWindowPattern_SetWindowVisualState(window, WindowVisualState_Maximized);
                drain_plain_window_messages();
                ok(hr == S_OK && IsZoomed(child), "Maximizing the window returned %#lx.\n", hr);
                hr = IUIAutomationWindowPattern_SetWindowVisualState(window, WindowVisualState_Normal);
                drain_plain_window_messages();
                ok(hr == S_OK && !IsZoomed(child), "Restoring the window returned %#lx.\n", hr);
                plain_window_close_messages = 0;
                hr = IUIAutomationWindowPattern_Close(window);
                drain_plain_window_messages();
                ok(hr == S_OK && plain_window_close_messages == 1, "Close returned %#lx, %u messages.\n",
                        hr, plain_window_close_messages);
            }
            else if (i == 1 || (cases[i].style & WS_DISABLED))
            {
                hr = IUIAutomationWindowPattern_SetWindowVisualState(window, WindowVisualState_Maximized);
                ok(hr == UIA_E_INVALIDOPERATION && !IsZoomed(child), "Restricted maximize returned %#lx.\n", hr);
                hr = IUIAutomationWindowPattern_SetWindowVisualState(window, WindowVisualState_Minimized);
                ok(hr == UIA_E_INVALIDOPERATION && !IsIconic(child), "Restricted minimize returned %#lx.\n", hr);
            }
            IUIAutomationWindowPattern_Release(window);
            window = NULL;
        }

        if (element)
        {
            IUIAutomationElement_Release(element);
            element = NULL;
        }
        winetest_pop_context();
        DestroyWindow(child);
    }
    DestroyWindow(owner);

    set_tree(fixture, TRUE);
    refuse_test_nonclient_support = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, fixture, &element);
    ok(hr == S_OK && element, "ElementFromHandle for a provider with its own frame returned %#lx, %p.\n", hr, element);
    if (element)
    {
        hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_WindowPatternId, &IID_IUIAutomationWindowPattern,
                (void **)&window);
        ok(hr == S_OK && !window, "Window pattern with own frame returned %#lx, %p.\n", hr, window);
        if (window)
            IUIAutomationWindowPattern_Release(window);
        IUIAutomationElement_Release(element);
    }
    refuse_test_nonclient_support = FALSE;

done:
    UnregisterClassW(klass.lpszClassName, klass.hInstance);
}

static void test_hwnd_transform_pattern(IUIAutomation *uia)
{
    static const struct
    {
        DWORD style;
        BOOL child, available, movable, resizable;
    }
    cases[] =
    {
        {WS_OVERLAPPEDWINDOW | WS_VISIBLE, FALSE, TRUE, TRUE, TRUE},
        {WS_CAPTION | WS_SYSMENU | WS_VISIBLE, FALSE, TRUE, TRUE, FALSE},
        {WS_POPUP | WS_VISIBLE, FALSE, FALSE, FALSE, FALSE},
        {WS_POPUP | WS_VISIBLE | WS_THICKFRAME, FALSE, TRUE, FALSE, TRUE},
        {WS_CHILD | WS_VISIBLE | WS_CAPTION | WS_SYSMENU, TRUE, TRUE, TRUE, FALSE},
        {WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_DISABLED, FALSE, TRUE, FALSE, FALSE},
        {WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_MAXIMIZE, FALSE, TRUE, FALSE, FALSE},
        {WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_MINIMIZE, FALSE, TRUE, FALSE, FALSE},
    };
    WNDCLASSW klass = {0};
    HWND owner, child;
    IUIAutomationElement *element = NULL;
    IUIAutomationTransformPattern *transform = NULL;
    BOOL capability;
    POINT position;
    RECT rect, work;
    VARIANT available;
    HRESULT hr;
    unsigned int i;
    int width, height;

    klass.lpfnWndProc = PlainWindowProc;
    klass.hInstance = GetModuleHandleW(NULL);
    klass.lpszClassName = L"PlainUiaTransformTest";
    if (!RegisterClassW(&klass))
    {
        ok(0, "RegisterClassW failed with %lu.\n", GetLastError());
        return;
    }
    owner = CreateWindowExW(0, klass.lpszClassName, L"owner", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
            80, 100, 400, 330, NULL, NULL, klass.hInstance, NULL);
    ok(!!owner, "Creating an owner window failed.\n");
    if (!owner)
        goto done;

    for (i = 0; i < ARRAY_SIZE(cases); i++)
    {
        child = CreateWindowExW(0, klass.lpszClassName, L"test", cases[i].style,
                300, 200, 280, 190, cases[i].child ? owner : NULL, NULL, klass.hInstance, NULL);
        ok(!!child, "Creating a Transform fixture %u failed.\n", i);
        if (!child)
            continue;

        winetest_push_context("Transform fixture %u", i);
        hr = IUIAutomation_ElementFromHandle(uia, child, &element);
        ok(hr == S_OK && element, "ElementFromHandle returned %#lx, %p.\n", hr, element);
        if (element)
        {
            hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_TransformPatternId,
                    &IID_IUIAutomationTransformPattern, (void **)&transform);
            ok(hr == S_OK && !!transform == cases[i].available, "Current Transform pattern returned %#lx, %p.\n",
                    hr, transform);
            VariantInit(&available);
            hr = IUIAutomationElement_GetCurrentPropertyValue(element, UIA_IsTransformPatternAvailablePropertyId, &available);
            ok(hr == S_OK && V_VT(&available) == VT_BOOL &&
                    V_BOOL(&available) == (cases[i].available ? VARIANT_TRUE : VARIANT_FALSE),
                    "Transform pattern availability returned %#lx, type %u.\n", hr, V_VT(&available));
            VariantClear(&available);
        }

        if (transform)
        {
            hr = IUIAutomationTransformPattern_get_CurrentCanMove(transform, &capability);
            ok(hr == S_OK && capability == cases[i].movable, "CanMove returned %#lx, %d.\n", hr, capability);
            hr = IUIAutomationTransformPattern_get_CurrentCanResize(transform, &capability);
            ok(hr == S_OK && capability == cases[i].resizable, "CanResize returned %#lx, %d.\n", hr, capability);
            hr = IUIAutomationTransformPattern_get_CurrentCanRotate(transform, &capability);
            ok(hr == S_OK && !capability, "CanRotate returned %#lx, %d.\n", hr, capability);
            hr = IUIAutomationTransformPattern_Rotate(transform, 45.0);
            ok(hr == UIA_E_INVALIDOPERATION, "Rotate returned %#lx.\n", hr);

            if (!i)
            {
                hr = IUIAutomationTransformPattern_Move(transform, 330.25, 210.75);
                drain_plain_window_messages();
                GetWindowRect(child, &rect);
                ok(hr == S_OK && rect.left == 330 && rect.top == 210, "Move returned %#lx, position %ld, %ld.\n",
                        hr, rect.left, rect.top);
                hr = IUIAutomationTransformPattern_Resize(transform, 302.75, 220.25);
                drain_plain_window_messages();
                GetWindowRect(child, &rect);
                width = rect.right - rect.left;
                height = rect.bottom - rect.top;
                ok(hr == S_OK && width == 302 && height == 220, "Resize returned %#lx, size %d, %d.\n", hr, width, height);
                if (SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0))
                {
                    hr = IUIAutomationTransformPattern_Move(transform, work.left - 80.25, work.top + 310.75);
                    drain_plain_window_messages();
                    GetWindowRect(child, &rect);
                    ok(hr == S_OK && rect.left == work.left - 80 && rect.top == work.top + 310,
                            "Partly offscreen move returned %#lx, position %ld, %ld.\n", hr, rect.left, rect.top);
                    hr = IUIAutomationTransformPattern_Move(transform, work.right + 500.0, work.bottom + 500.0);
                    drain_plain_window_messages();
                    GetWindowRect(child, &rect);
                    ok(hr == S_OK && rect.left == work.right - width && rect.top == work.bottom - height,
                            "Offscreen move returned %#lx, position %ld, %ld.\n", hr, rect.left, rect.top);
                }
            }
            else if (cases[i].child)
            {
                position.x = 135;
                position.y = 160;
                ClientToScreen(owner, &position);
                hr = IUIAutomationTransformPattern_Move(transform, 135.25, 160.75);
                drain_plain_window_messages();
                GetWindowRect(child, &rect);
                ok(hr == S_OK && rect.left == position.x && rect.top == position.y,
                        "Child move returned %#lx, position %ld, %ld.\n", hr, rect.left, rect.top);
            }
            if (!cases[i].movable)
            {
                hr = IUIAutomationTransformPattern_Move(transform, 330.25, 210.75);
                ok(hr == UIA_E_INVALIDOPERATION, "Unavailable move returned %#lx.\n", hr);
            }
            if (!cases[i].resizable)
            {
                hr = IUIAutomationTransformPattern_Resize(transform, 302.75, 220.25);
                ok(hr == UIA_E_INVALIDOPERATION, "Unavailable resize returned %#lx.\n", hr);
            }
            IUIAutomationTransformPattern_Release(transform);
            transform = NULL;
        }

        if (element)
        {
            IUIAutomationElement_Release(element);
            element = NULL;
        }
        winetest_pop_context();
        DestroyWindow(child);
    }
    DestroyWindow(owner);

done:
    UnregisterClassW(klass.lpszClassName, klass.hInstance);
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
    test_property_getters(uia, hwnd);

    test_poll_supported(uia, hwnd);
    test_pattern_availability(uia, hwnd);
    test_rectangles(uia);
    test_value_pattern(uia, hwnd);
    test_native_edit_value(uia, hwnd);
    test_native_edit_value_other_thread(uia);
    test_provider_invoke(uia, hwnd);
    test_native_invoke(uia, hwnd);
    test_native_button_with_raw_provider(uia, hwnd);
    test_legacy_current_pattern(uia, hwnd);
    test_legacy_native_pattern(uia, hwnd);
    test_hosted_legacy(uia, hwnd);
    test_legacy_scalar_properties(uia, hwnd);
    test_provider_toggle(uia, hwnd);
    test_native_toggle(uia, hwnd);
    test_cache_request_clone(uia, hwnd);
    test_current_patterns_from_cache(uia, hwnd);
    test_legacy_selection_property(uia, hwnd);
    test_native_legacy_selection_property(uia, hwnd);
    test_hosted_legacy_toggle_state(uia, hwnd);
    test_cached_patterns(uia, hwnd);
    test_pattern_cache_wire(hwnd);
    test_native_pattern_actions(hwnd);
    test_mixed_cached_patterns(uia, hwnd);
    test_pattern_cache_paths(uia, hwnd);
    test_expand_collapse_provider(uia, hwnd);
    test_expand_collapse_cache(uia, hwnd);
    test_combo_box_expand_collapse(uia, hwnd);
    test_range_value_provider(uia, hwnd);
    test_range_value_cache(uia, hwnd);
    test_native_range_value_controls(uia, hwnd);
    test_native_expand_range_actions(hwnd);
    test_item_action_patterns(uia, hwnd);
    test_grid_pattern(uia, hwnd);
    test_native_grid_item(hwnd);
    test_grid_item_pattern(uia, hwnd);
    test_table_item_cache(uia, hwnd);
    test_table_pattern(uia, hwnd);
    test_item_container_pattern(uia, hwnd);
    test_native_item_container(hwnd);
    test_multiple_view_pattern(uia, hwnd);
    test_native_multiple_view(hwnd);
    test_native_value_selection(hwnd);
    test_native_scroll_actions(hwnd);
    test_native_synchronized_input(hwnd);
    test_native_text_pattern(hwnd);
    test_native_text_arrays(hwnd);
    test_native_text_range_motion(hwnd);
    test_native_text_inspection(hwnd);
    test_native_text_actions(hwnd);
    test_window_pattern(uia, hwnd);
    test_transform_pattern(uia, hwnd);
    test_hwnd_window_pattern(uia, hwnd);
    test_hwnd_transform_pattern(uia);

    test_dock_pattern(uia, hwnd);

    test_current_metadata(hwnd);
    test_metadata_other_thread(uia);
    test_context_menu(uia, hwnd);
    test_focus(uia, hwnd);

    DestroyWindow(hwnd);
    UnregisterClassW(L"CacheRequestTest", wc.hInstance);
    IUIAutomation_Release(uia);
    CoUninitialize();
}

typedef HRESULT (WINAPI *annotation_string_getter)(IUIAutomationAnnotationPattern *, BSTR *);

static void check_annotation_values(const char *label, IUIAutomationAnnotationPattern *pattern, BOOL cached,
        HRESULT expected_hr, int expected_type, const WCHAR *expected_name, const WCHAR *expected_author,
        const WCHAR *expected_date, const WCHAR *expected_target)
{
    static const char *const fields[] = {"type name", "author", "date and time"};
    const IUIAutomationAnnotationPatternVtbl *vtbl = pattern->lpVtbl;
    const WCHAR *expected_strings[] = {expected_name, expected_author, expected_date};
    const annotation_string_getter getters[] = {
        cached ? vtbl->get_CachedAnnotationTypeName : vtbl->get_CurrentAnnotationTypeName,
        cached ? vtbl->get_CachedAuthor : vtbl->get_CurrentAuthor,
        cached ? vtbl->get_CachedDateTime : vtbl->get_CurrentDateTime,
    };
    BSTR sentinel = (BSTR)(ULONG_PTR)1, value, name = NULL;
    IUIAutomationElement *target_sentinel = (IUIAutomationElement *)(ULONG_PTR)1, *target = target_sentinel;
    int type = -17;
    unsigned int i;
    HRESULT hr;

    hr = cached ? vtbl->get_CachedAnnotationTypeId(pattern, &type) : vtbl->get_CurrentAnnotationTypeId(pattern, &type);
    ok(hr == expected_hr && type == expected_type, "%s type returned %#lx, %d.\n", label, hr, type);
    for (i = 0; i < ARRAY_SIZE(getters); ++i)
    {
        value = sentinel;
        hr = getters[i](pattern, &value);
        ok(hr == expected_hr, "%s %s returned %#lx.\n", label, fields[i], hr);
        if (FAILED(expected_hr))
            ok(value == sentinel, "%s changed the %s output on failure.\n", label, fields[i]);
        else if (expected_strings[i])
            ok(value && value != sentinel && !lstrcmpW(value, expected_strings[i]),
                    "%s %s returned an unexpected string.\n", label, fields[i]);
        else
            ok(!value, "%s %s returned a non-null string.\n", label, fields[i]);
        if (value != sentinel)
            SysFreeString(value);
    }
    hr = cached ? vtbl->get_CachedTarget(pattern, &target) : vtbl->get_CurrentTarget(pattern, &target);
    ok(hr == expected_hr, "%s target returned %#lx.\n", label, hr);
    if (FAILED(expected_hr))
        ok(target == target_sentinel, "%s changed the target output on failure.\n", label);
    else if (!expected_target)
        ok(!target, "%s returned a non-null target.\n", label);
    else
    {
        ok(target && target != target_sentinel, "%s did not return a target.\n", label);
        if (target && target != target_sentinel)
        {
            hr = IUIAutomationElement_get_CurrentName(target, &name);
            ok(hr == S_OK && name && !lstrcmpW(name, expected_target), "%s target name returned %#lx, %s.\n",
                    label, hr, wine_dbgstr_w(name));
            SysFreeString(name);
        }
    }
    if (target && target != target_sentinel)
        IUIAutomationElement_Release(target);
}

START_TEST(AnnotationPattern)
{
    static const PROPERTYID properties[] = {
        UIA_AnnotationAnnotationTypeIdPropertyId, UIA_AnnotationAnnotationTypeNamePropertyId,
        UIA_AnnotationAuthorPropertyId, UIA_AnnotationDateTimePropertyId, UIA_AnnotationTargetPropertyId,
    };
    static const HRESULT errors[] = { S_FALSE, E_NOTIMPL, E_ACCESSDENIED, UIA_E_ELEMENTNOTAVAILABLE };
    static const char *const labels[] = { "S_FALSE", "unimplemented", "denied", "unavailable" };
    static const VARTYPE types[] = { VT_I4, VT_BSTR, VT_BSTR, VT_BSTR, VT_UNKNOWN };
    static const WCHAR type_name[] = L"Test annotation", date[] = L"2026-01-02T12:00:00Z";
    IUIAutomation *uia = NULL;
    IUIAutomationElement *root = NULL, *cached = NULL, *pattern_only = NULL;
    IUIAutomationAnnotationPattern *current_pattern = NULL, *cached_pattern = NULL, *partial_pattern = NULL;
    IUIAutomationCacheRequest *request = NULL;
    WNDCLASSW wc = {0};
    HWND hwnd = NULL;
    HRESULT hr;
    unsigned int i;
    VARIANT value;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK, "CoCreateInstance returned %#lx.\n", hr);
    if (!uia)
        goto done;
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"AnnotationPatternTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"AnnotationPattern", WS_POPUP, 40, 40, 120, 100, NULL, NULL,
            wc.hInstance, NULL);
    ok(!!hwnd, "Creating annotation window failed.\n");
    if (!hwnd)
        goto done;
    set_tree(hwnd, TRUE);
    show_annotation = TRUE;
    annotation_status = S_OK;
    annotation_type = AnnotationType_Comment;
    annotation_author = L"Original author";
    annotation_target = &Child1;

    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting annotation element returned %#lx, %p.\n", hr, root);
    if (!root)
        goto done;
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_AnnotationPatternId,
            &IID_IUIAutomationAnnotationPattern, (void **)&current_pattern);
    ok(hr == S_OK && current_pattern, "Getting current annotation returned %#lx, %p.\n", hr, current_pattern);
    for (i = 0; i < ARRAY_SIZE(properties); ++i)
    {
        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValue(root, properties[i], &value);
        ok(hr == S_OK && V_VT(&value) == types[i], "Annotation property %d returned %#lx, type %u.\n",
                properties[i], hr, V_VT(&value));
        VariantClear(&value);
    }
    if (current_pattern)
        check_annotation_values("initial", current_pattern, FALSE, S_OK, AnnotationType_Comment,
                type_name, L"Original author", date, L"Child1");

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating annotation cache request returned %#lx.\n", hr);
    if (!request)
        goto done;
    IUIAutomationCacheRequest_put_AutomationElementMode(request, AutomationElementMode_None);
    IUIAutomationCacheRequest_AddPattern(request, UIA_AnnotationPatternId);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &pattern_only);
    ok(hr == S_OK && pattern_only, "Annotation pattern-only cache returned %#lx, %p.\n", hr, pattern_only);
    if (pattern_only)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(pattern_only, UIA_AnnotationPatternId,
                &IID_IUIAutomationAnnotationPattern, (void **)&partial_pattern);
        ok(hr == S_OK && partial_pattern, "Annotation pattern-only lookup returned %#lx, %p.\n", hr, partial_pattern);
        if (partial_pattern)
            check_annotation_values("not requested", partial_pattern, TRUE, E_INVALIDARG, -17,
                    NULL, NULL, NULL, NULL);
    }
    for (i = 0; i < ARRAY_SIZE(properties); ++i)
        IUIAutomationCacheRequest_AddProperty(request, properties[i]);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
    ok(hr == S_OK && cached, "Annotation complete cache returned %#lx, %p.\n", hr, cached);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_AnnotationPatternId,
                &IID_IUIAutomationAnnotationPattern, (void **)&cached_pattern);
        ok(hr == S_OK && cached_pattern, "Annotation complete lookup returned %#lx, %p.\n", hr, cached_pattern);
    }

    annotation_type = AnnotationType_FormulaError;
    annotation_author = L"Updated author";
    annotation_target = &Child2;
    if (current_pattern)
        check_annotation_values("updated", current_pattern, FALSE, S_OK, AnnotationType_FormulaError,
                type_name, L"Updated author", date, L"Child2");
    if (cached_pattern)
    {
        check_annotation_values("cache snapshot", cached_pattern, TRUE, S_OK, AnnotationType_Comment,
                type_name, L"Original author", date, L"Child1");
        check_annotation_values("live read from cached pattern", cached_pattern, FALSE, S_OK,
                AnnotationType_FormulaError, type_name, L"Updated author", date, L"Child2");
    }

    annotation_author = NULL;
    annotation_target = NULL;
    if (current_pattern)
    {
        check_annotation_values("null values", current_pattern, FALSE, S_OK, AnnotationType_FormulaError,
                type_name, NULL, date, NULL);
        annotation_author = L"Updated author";
        annotation_target = &Child2;
        for (i = 0; i < ARRAY_SIZE(errors); ++i)
        {
            annotation_status = errors[i];
            if (errors[i] == S_FALSE)
                check_annotation_values(labels[i], current_pattern, FALSE, S_OK, AnnotationType_FormulaError,
                        type_name, L"Updated author", date, L"Child2");
            else if (errors[i] == UIA_E_ELEMENTNOTAVAILABLE)
                check_annotation_values(labels[i], current_pattern, FALSE, errors[i], -17,
                        NULL, NULL, NULL, NULL);
            else
                check_annotation_values(labels[i], current_pattern, FALSE, S_OK, AnnotationType_Unknown,
                        L"", L"", L"", NULL);
        }
        hr = IUIAutomationAnnotationPattern_get_CurrentAuthor(current_pattern, NULL);
        ok(hr == E_POINTER, "Annotation author with no output returned %#lx.\n", hr);
    }

done:
    show_annotation = FALSE;
    if (partial_pattern) IUIAutomationAnnotationPattern_Release(partial_pattern);
    if (cached_pattern) IUIAutomationAnnotationPattern_Release(cached_pattern);
    if (current_pattern) IUIAutomationAnnotationPattern_Release(current_pattern);
    if (pattern_only) IUIAutomationElement_Release(pattern_only);
    if (cached) IUIAutomationElement_Release(cached);
    if (root) IUIAutomationElement_Release(root);
    if (request) IUIAutomationCacheRequest_Release(request);
    if (hwnd) DestroyWindow(hwnd);
    if (wc.lpszClassName) UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (uia) IUIAutomation_Release(uia);
    CoUninitialize();
}

static const struct style_property
{
    const WCHAR *name, *value;
} style_properties_initial[] = {
    {L"weight", L"bold"}, {L"alignment", L"center"},
}, style_properties_updated[] = {
    {L"version", L"second"},
};

static void check_styles_values(IUIAutomationStylesPattern *pattern, BOOL cached, const char *label,
        HRESULT expected_hr, const int *expected_ints, const WCHAR *const *expected_strings)
{
    typedef HRESULT (WINAPI *styles_int_getter)(IUIAutomationStylesPattern *, int *);
    typedef HRESULT (WINAPI *styles_string_getter)(IUIAutomationStylesPattern *, BSTR *);
    const IUIAutomationStylesPatternVtbl *vtbl = pattern->lpVtbl;
    const styles_int_getter integers[] = {
        cached ? vtbl->get_CachedStyleId : vtbl->get_CurrentStyleId,
        cached ? vtbl->get_CachedFillColor : vtbl->get_CurrentFillColor,
        cached ? vtbl->get_CachedFillPatternColor : vtbl->get_CurrentFillPatternColor,
    };
    const styles_string_getter strings[] = {
        cached ? vtbl->get_CachedStyleName : vtbl->get_CurrentStyleName,
        cached ? vtbl->get_CachedFillPatternStyle : vtbl->get_CurrentFillPatternStyle,
        cached ? vtbl->get_CachedShape : vtbl->get_CurrentShape,
        cached ? vtbl->get_CachedExtendedProperties : vtbl->get_CurrentExtendedProperties,
    };
    BSTR sentinel = (BSTR)(ULONG_PTR)1, text;
    unsigned int i;
    HRESULT hr;
    int number;

    for (i = 0; i < ARRAY_SIZE(integers); ++i)
    {
        number = -17;
        hr = integers[i](pattern, &number);
        ok(hr == expected_hr && number == (expected_ints ? expected_ints[i] : -17),
                "%s integer %u returned %#lx, %d.\n", label, i, hr, number);
    }
    for (i = 0; i < ARRAY_SIZE(strings); ++i)
    {
        text = sentinel;
        hr = strings[i](pattern, &text);
        ok(hr == expected_hr, "%s string %u returned %#lx.\n", label, i, hr);
        if (FAILED(expected_hr))
            ok(text == sentinel, "%s string %u changed on failure.\n", label, i);
        else
            ok(text && text != sentinel && !lstrcmpW(text, expected_strings[i]),
                    "%s string %u returned an unexpected value.\n", label, i);
        if (text != sentinel)
            SysFreeString(text);
    }
}

static void check_styles_array(IUIAutomationStylesPattern *pattern, BOOL cached, const char *label,
        HRESULT expected_hr, const struct style_property *expected, int expected_count)
{
    struct ExtendedProperty *sentinel = (struct ExtendedProperty *)(ULONG_PTR)1, *properties = sentinel;
    int count = -17, i;
    HRESULT hr;

    hr = cached ? IUIAutomationStylesPattern_GetCachedExtendedPropertiesAsArray(pattern, &properties, &count)
            : IUIAutomationStylesPattern_GetCurrentExtendedPropertiesAsArray(pattern, &properties, &count);
    ok(hr == expected_hr, "%s extended properties returned %#lx.\n", label, hr);
    if (FAILED(expected_hr))
        ok(properties == sentinel && count == -17, "%s changed array outputs on failure.\n", label);
    else
    {
        ok(count == expected_count && properties != sentinel && !!properties == !!expected_count,
                "%s extended properties returned %p, count %d.\n", label, properties, count);
        if (SUCCEEDED(hr) && properties && properties != sentinel && count == expected_count)
            for (i = 0; i < count; ++i)
            {
                ok(properties[i].PropertyName && !lstrcmpW(properties[i].PropertyName, expected[i].name),
                        "%s property %d had an unexpected name.\n", label, i);
                ok(properties[i].PropertyValue && !lstrcmpW(properties[i].PropertyValue, expected[i].value),
                        "%s property %d had an unexpected value.\n", label, i);
            }
    }
    if (SUCCEEDED(hr) && properties && properties != sentinel)
    {
        for (i = 0; i < count; ++i)
        {
            SysFreeString(properties[i].PropertyName);
            SysFreeString(properties[i].PropertyValue);
        }
        CoTaskMemFree(properties);
    }
}

static void test_styles_extended_properties(IUIAutomationStylesPattern *pattern)
{
    static const struct
    {
        const WCHAR *text;
        HRESULT status;
        int count;
        struct style_property pairs[4];
    } tests[] = {
        {NULL, E_INVALIDARG, 0, {{NULL}}},
        {L"", S_OK, 0, {{NULL}}},
        {L"a=b;c=d", S_OK, 2, {{L"a", L"b"}, {L"c", L"d"}}},
        {L"a:b;c:d", S_OK, 1, {{L"a:b;c:d", L""}}},
        {L"a=b,c=d", S_OK, 1, {{L"a", L"b,c=d"}}},
        {L"a=b\nc=d", S_OK, 1, {{L"a", L"b\nc=d"}}},
        {L" one = two ; bad ; three = ; = four ; five=six=seven ", S_OK, 4,
                {{L" one ", L" two "}, {L" bad ; three ", L" "}, {L" ", L" four "}, {L" five", L"six=seven "}}},
        {L"a=x\\;y;b=z\\=w", S_OK, 2, {{L"a", L"x;y"}, {L"b", L"z=w"}}},
        {L"a=b;a=c", S_OK, 2, {{L"a", L"b"}, {L"a", L"c"}}},
        {L"a=b;", S_OK, 1, {{L"a", L"b"}}},
        {L";a=b;;", S_OK, 2, {{L";a", L"b"}, {L";", L""}}},
        {L"=", S_OK, 1, {{L"", L""}}},
        {L"a=;b=", S_OK, 2, {{L"a", L""}, {L"b", L""}}},
        {L"a\\=b=c\\q;d=x\\\\y;e=z\\", S_OK, 3, {{L"a=b", L"cq"}, {L"d", L"x\\y"}, {L"e", L"z"}}},
        {L"x\\;y", S_OK, 1, {{L"x;y", L""}}},
        {L"a=v;trailing", S_OK, 2, {{L"a", L"v"}, {L"trailing", L""}}},
    };
    BSTR text;
    HRESULT hr;
    unsigned int i;
    char label[32];

    for (i = 0; i < ARRAY_SIZE(tests); ++i)
    {
        styles_properties = tests[i].text;
        hr = IUIAutomationStylesPattern_get_CurrentExtendedProperties(pattern, &text);
        ok(hr == S_OK, "Reading extended string %u returned %#lx.\n", i, hr);
        if (SUCCEEDED(hr))
        {
            ok(tests[i].text ? text && !lstrcmpW(text, tests[i].text) : !text,
                    "Reading extended string %u returned an unexpected value.\n", i);
            SysFreeString(text);
        }
        sprintf(label, "extended properties %u", i);
        check_styles_array(pattern, FALSE, label, tests[i].status, tests[i].pairs, tests[i].count);
    }
}

static void test_styles_default_names(IUIAutomation *uia, IUIAutomationElement *root,
        IUIAutomationStylesPattern *pattern)
{
    static const struct
    {
        int id;
        const WCHAR *name;
    } cases[] = {
        {0, L""},
        {70000, L""},
        {70001, L"Heading 1"}, {70002, L"Heading 2"}, {70003, L"Heading 3"},
        {70004, L"Heading 4"}, {70005, L"Heading 5"}, {70006, L"Heading 6"},
        {70007, L"Heading 7"}, {70008, L"Heading 8"}, {70009, L"Heading 9"},
        {70010, L"Title"}, {70011, L"Subtitle"}, {70012, L"Normal"},
        {70013, L"Emphasis"}, {70014, L"Quote"},
        {70015, L"Bulleted List"}, {70016, L"Numbered List"},
        {70017, L""},
    };
    BOOL english = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_ENGLISH;
    IUIAutomationElement *cached = NULL;
    IUIAutomationCacheRequest *request;
    IUIAutomationStylesPattern *cached_pattern = NULL;
    BSTR name = NULL, cached_name = NULL;
    unsigned int i;
    HRESULT hr;
    VARIANT value;

    styles_name = NULL;
    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        styles_revision = cases[i].id - 70003;
        name = NULL;
        hr = IUIAutomationStylesPattern_get_CurrentStyleName(pattern, &name);
        ok(hr == S_OK && name, "Default style name for %d returned %#lx, %s.\n", cases[i].id, hr, wine_dbgstr_w(name));
        if (name)
        {
            ok(english ? !lstrcmpW(name, cases[i].name) : !!*name == !!*cases[i].name,
                    "Default style name for %d returned %s.\n", cases[i].id, wine_dbgstr_w(name));
            VariantInit(&value);
            hr = IUIAutomationElement_GetCurrentPropertyValue(root, UIA_StylesStyleNamePropertyId, &value);
            ok(hr == S_OK && V_VT(&value) == VT_BSTR && V_BSTR(&value) && !lstrcmpW(name, V_BSTR(&value)),
                    "Generic style name for %d returned %#lx, type %u.\n", cases[i].id, hr, V_VT(&value));
            VariantClear(&value);
        }
        SysFreeString(name);
    }

    styles_revision = 70012 - 70003;
    name = NULL;
    hr = IUIAutomationStylesPattern_get_CurrentStyleName(pattern, &name);
    ok(hr == S_OK && name && *name, "Default normal style name returned %#lx, %s.\n", hr, wine_dbgstr_w(name));
    request = NULL;
    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating default style cache returned %#lx.\n", hr);
    if (request)
    {
        IUIAutomationCacheRequest_put_AutomationElementMode(request, AutomationElementMode_None);
        IUIAutomationCacheRequest_AddPattern(request, UIA_StylesPatternId);
        IUIAutomationCacheRequest_AddProperty(request, UIA_StylesStyleNamePropertyId);
        hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
        ok(hr == S_OK && cached, "Building default style cache returned %#lx.\n", hr);
        if (cached)
        {
            hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_StylesPatternId,
                    &IID_IUIAutomationStylesPattern, (void **)&cached_pattern);
            ok(hr == S_OK && cached_pattern, "Looking up default style cache returned %#lx.\n", hr);
            if (cached_pattern)
            {
                styles_revision = 70010 - 70003;
                hr = IUIAutomationStylesPattern_get_CachedStyleName(cached_pattern, &cached_name);
                ok(hr == S_OK && cached_name && name && !lstrcmpW(cached_name, name),
                        "Cached default style name returned %#lx, %s.\n", hr, wine_dbgstr_w(cached_name));
                SysFreeString(cached_name);
                IUIAutomationStylesPattern_Release(cached_pattern);
            }
            IUIAutomationElement_Release(cached);
        }
        IUIAutomationCacheRequest_Release(request);
    }
    SysFreeString(name);
}

START_TEST(StylesPattern)
{
    static const PROPERTYID properties[] = {
        UIA_StylesStyleIdPropertyId, UIA_StylesStyleNamePropertyId, UIA_StylesFillColorPropertyId,
        UIA_StylesFillPatternStylePropertyId, UIA_StylesShapePropertyId,
        UIA_StylesFillPatternColorPropertyId, UIA_StylesExtendedPropertiesPropertyId,
    };
    static const VARTYPE property_types[] = {VT_I4, VT_BSTR, VT_I4, VT_BSTR, VT_BSTR, VT_I4, VT_BSTR};
    static const int original_numbers[] = {70003, 0x112233, 0x445566};
    static const int updated_numbers[] = {70004, 0x112234, 0x445567};
    static const int default_numbers[] = {0, 0, 0};
    static const WCHAR *const original_strings[] = {L"Custom", L"Diagonal", L"Rectangle", L"weight=bold;alignment=center"};
    static const WCHAR *const updated_strings[] = {L"Heading", L"Diagonal", L"Rectangle", L"version=second"};
    static const WCHAR *const default_strings[] = {L"", L"", L"", L""};
    static const HRESULT errors[] = {E_NOTIMPL, E_ACCESSDENIED, UIA_E_NOTSUPPORTED};
    IUIAutomation *uia = NULL;
    IUIAutomationElement *root = NULL, *cached = NULL, *partial = NULL;
    IUIAutomationStylesPattern *live = NULL, *snapshot = NULL, *missing = NULL;
    IUIAutomationCacheRequest *request = NULL;
    WNDCLASSW wc = {0};
    HWND hwnd = NULL;
    HRESULT hr;
    unsigned int i;
    VARIANT value;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "CoCreateInstance returned %#lx, %p.\n", hr, uia);
    if (!uia)
        goto done;
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"StylesPatternTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"StylesPattern", WS_POPUP, 40, 40, 120, 100, NULL, NULL,
            wc.hInstance, NULL);
    ok(!!hwnd, "Creating Styles window failed.\n");
    if (!hwnd)
        goto done;
    set_tree(hwnd, TRUE);
    show_styles = TRUE;
    styles_status = S_OK;
    styles_revision = 0;
    styles_name = original_strings[0];
    styles_properties = original_strings[3];

    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting Styles element returned %#lx, %p.\n", hr, root);
    if (!root)
        goto done;
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_StylesPatternId,
            &IID_IUIAutomationStylesPattern, (void **)&live);
    ok(hr == S_OK && live, "Getting current Styles pattern returned %#lx, %p.\n", hr, live);
    for (i = 0; i < ARRAY_SIZE(properties); ++i)
    {
        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValue(root, properties[i], &value);
        ok(hr == S_OK && V_VT(&value) == property_types[i], "Styles property %u returned %#lx, type %u.\n",
                i, hr, V_VT(&value));
        VariantClear(&value);
    }
    if (live)
    {
        check_styles_values(live, FALSE, "initial", S_OK, original_numbers, original_strings);
        check_styles_array(live, FALSE, "initial", S_OK, style_properties_initial, ARRAY_SIZE(style_properties_initial));
    }

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating Styles cache request returned %#lx, %p.\n", hr, request);
    if (!request)
        goto done;
    IUIAutomationCacheRequest_put_AutomationElementMode(request, AutomationElementMode_None);
    IUIAutomationCacheRequest_AddPattern(request, UIA_StylesPatternId);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &partial);
    ok(hr == S_OK && partial, "Building a pattern-only Styles cache returned %#lx, %p.\n", hr, partial);
    if (partial)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(partial, UIA_StylesPatternId,
                &IID_IUIAutomationStylesPattern, (void **)&missing);
        ok(hr == S_OK && missing, "Getting pattern-only Styles pattern returned %#lx, %p.\n", hr, missing);
        if (missing)
        {
            check_styles_values(missing, TRUE, "not requested", E_INVALIDARG, NULL, NULL);
            check_styles_array(missing, TRUE, "not requested", E_INVALIDARG, NULL, 0);
        }
    }
    for (i = 0; i < ARRAY_SIZE(properties); ++i)
        IUIAutomationCacheRequest_AddProperty(request, properties[i]);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
    ok(hr == S_OK && cached, "Building an updated Styles cache returned %#lx, %p.\n", hr, cached);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_StylesPatternId,
                &IID_IUIAutomationStylesPattern, (void **)&snapshot);
        ok(hr == S_OK && snapshot, "Getting a cached Styles pattern returned %#lx, %p.\n", hr, snapshot);
    }
    styles_revision = 1;
    styles_name = updated_strings[0];
    styles_properties = updated_strings[3];
    if (snapshot)
    {
        check_styles_values(snapshot, TRUE, "snapshot", S_OK, original_numbers, original_strings);
        check_styles_array(snapshot, TRUE, "snapshot", S_OK, style_properties_initial, ARRAY_SIZE(style_properties_initial));
        check_styles_values(snapshot, FALSE, "live via snapshot", S_OK, updated_numbers, updated_strings);
        check_styles_array(snapshot, FALSE, "live via snapshot", S_OK, style_properties_updated,
                ARRAY_SIZE(style_properties_updated));
    }
    if (live)
    {
        styles_status = S_FALSE;
        check_styles_values(live, FALSE, "S_FALSE", S_OK, updated_numbers, updated_strings);
        check_styles_array(live, FALSE, "S_FALSE", S_OK, style_properties_updated, ARRAY_SIZE(style_properties_updated));
        for (i = 0; i < ARRAY_SIZE(errors); ++i)
        {
            styles_status = errors[i];
            check_styles_values(live, FALSE, "unsupported provider value", S_OK, default_numbers, default_strings);
            check_styles_array(live, FALSE, "unsupported provider value", S_OK, NULL, 0);
        }
        styles_status = UIA_E_ELEMENTNOTAVAILABLE;
        check_styles_values(live, FALSE, "unavailable", styles_status, NULL, NULL);
        check_styles_array(live, FALSE, "unavailable", styles_status, NULL, 0);
        hr = IUIAutomationStylesPattern_get_CurrentFillColor(live, NULL);
        ok(hr == E_POINTER, "Getting fill color with no output returned %#lx.\n", hr);
        styles_status = S_OK;
        test_styles_extended_properties(live);
        test_styles_default_names(uia, root, live);
    }

done:
    show_styles = FALSE;
    if (missing) IUIAutomationStylesPattern_Release(missing);
    if (snapshot) IUIAutomationStylesPattern_Release(snapshot);
    if (live) IUIAutomationStylesPattern_Release(live);
    if (partial) IUIAutomationElement_Release(partial);
    if (cached) IUIAutomationElement_Release(cached);
    if (root) IUIAutomationElement_Release(root);
    if (request) IUIAutomationCacheRequest_Release(request);
    if (hwnd) DestroyWindow(hwnd);
    if (wc.lpszClassName) UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (uia) IUIAutomation_Release(uia);
    CoUninitialize();
}

typedef HRESULT (WINAPI *test_string_getter)(IUIAutomationElement9 *, BSTR *);

static void check_string(IUIAutomationElement9 *element, test_string_getter getter, const char *context,
        const char *name, HRESULT expected_status, const WCHAR *expected)
{
    BSTR sentinel = (BSTR)(ULONG_PTR)1, value = sentinel;
    HRESULT hr = getter(element, &value);

    ok(hr == expected_status, "%s %s returned %#lx, expected %#lx\n", context, name, hr, expected_status);
    if (FAILED(expected_status))
        ok(value == sentinel, "%s %s modified the output on failure\n", context, name);
    else
        ok(value != sentinel && value && !lstrcmpW(value, expected), "%s %s returned %s, expected %s\n",
                context, name, value == sentinel ? "(unset)" : wine_dbgstr_w(value), wine_dbgstr_w(expected));

    if (value != sentinel)
        SysFreeString(value);
}

static void test_string_properties(IUIAutomation *uia, HWND hwnd, BOOL explicit_values)
{
    IUIAutomationElement *element = NULL, *stored = NULL;
    IUIAutomationElement9 *live = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request = NULL;
    HRESULT hr;
    unsigned int i;

    set_tree(hwnd, FALSE);
    Root.provide_strings = explicit_values;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "ElementFromHandle returned %#lx %p\n", hr, element);
    if (!element)
        return;
    hr = IUIAutomationElement_QueryInterface(element, &IID_IUIAutomationElement9, (void **)&live);
    ok(hr == S_OK && live, "Live element v9 returned %#lx %p\n", hr, live);
    if (!live)
        goto done;

    {
        const struct
        {
            PROPERTYID id;
            const char *name;
            test_string_getter current, cached;
        }
        properties[] =
        {
#define STRING_PROPERTY(name) { UIA_##name##PropertyId, #name, live->lpVtbl->get_Current##name, live->lpVtbl->get_Cached##name }
        STRING_PROPERTY(AcceleratorKey),
        STRING_PROPERTY(AccessKey),
        STRING_PROPERTY(AutomationId),
        STRING_PROPERTY(ClassName),
        STRING_PROPERTY(HelpText),
        STRING_PROPERTY(ItemType),
        STRING_PROPERTY(FrameworkId),
        STRING_PROPERTY(ItemStatus),
        STRING_PROPERTY(FullDescription),
        STRING_PROPERTY(AriaRole),
        STRING_PROPERTY(AriaProperties),
        STRING_PROPERTY(LocalizedLandmarkType),
        STRING_PROPERTY(ProviderDescription),
#undef STRING_PROPERTY
        };

        request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
        if (!request)
            goto done;
        for (i = 0; i < ARRAY_SIZE(properties); i++)
        {
            hr = IUIAutomationCacheRequest_AddProperty(request, properties[i].id);
            ok(hr == S_OK, "AddProperty for %s returned %#lx\n", properties[i].name, hr);
        }
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &stored);
        ok(hr == S_OK && stored, "BuildUpdatedCache returned %#lx %p\n", hr, stored);
        if (stored)
        {
            hr = IUIAutomationElement_QueryInterface(stored, &IID_IUIAutomationElement9, (void **)&cached);
            ok(hr == S_OK && cached, "Cache-only element v9 returned %#lx %p\n", hr, cached);
        }

        for (i = 0; i < ARRAY_SIZE(properties); i++)
        {
            const WCHAR *expected = L"";
            VARIANT description;

            VariantInit(&description);
            if (properties[i].id == UIA_ProviderDescriptionPropertyId)
            {
                hr = IUIAutomationElement9_GetCurrentPropertyValue(live, properties[i].id, &description);
                ok(hr == S_OK && V_VT(&description) == VT_BSTR && SysStringLen(V_BSTR(&description)),
                        "Getting the provider description returned %#lx, type %u\n", hr, V_VT(&description));
                if (V_VT(&description) == VT_BSTR && V_BSTR(&description))
                    expected = V_BSTR(&description);
            }
            else if (explicit_values)
                expected = get_test_string(properties[i].id);
            else if (properties[i].id == UIA_ClassNamePropertyId)
                expected = L"StringPropertiesTest";
            else if (properties[i].id == UIA_FrameworkIdPropertyId)
                expected = L"Win32";

            check_string(live, properties[i].current, "current", properties[i].name, S_OK, expected);
            if (cached)
                check_string(cached, properties[i].cached, "cached", properties[i].name, S_OK, expected);
            VariantClear(&description);
            if (!explicit_values)
                continue;

            check_string(live, properties[i].cached, "without cache", properties[i].name, E_INVALIDARG, NULL);
            if (cached)
                check_string(cached, properties[i].current, "cache-only current", properties[i].name, E_FAIL, NULL);
            hr = properties[i].current(live, NULL);
            ok(hr == E_POINTER, "Current %s with null output returned %#lx\n", properties[i].name, hr);
            hr = properties[i].cached(cached ? cached : live, NULL);
            ok(hr == E_POINTER, "Cached %s with null output returned %#lx\n", properties[i].name, hr);
        }
    }

done:
    if (cached)
        IUIAutomationElement9_Release(cached);
    if (stored)
        IUIAutomationElement_Release(stored);
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (live)
        IUIAutomationElement9_Release(live);
    IUIAutomationElement_Release(element);
}

static void test_msaa_help_text(IUIAutomation *uia, HINSTANCE instance)
{
    IUIAutomationElement *live = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request = NULL;
    HWND hwnd;
    BSTR help = NULL;
    VARIANT value;
    HRESULT hr;

    hwnd = CreateWindowW(L"Static", L"MSAA HelpText", WS_POPUP | WS_VISIBLE, 50, 130, 180, 55,
                         NULL, NULL, instance, NULL);
    ok(hwnd != NULL, "CreateWindow failed\n");
    if (!hwnd)
        return;

    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &live);
    ok(hr == S_OK && live, "ElementFromHandle returned %#lx %p\n", hr, live);
    if (!live)
        goto done;

    VariantInit(&value);
    hr = IUIAutomationElement_GetCurrentPropertyValueEx(live, UIA_HelpTextPropertyId, TRUE, &value);
    ok(hr == S_OK && V_VT(&value) == VT_BSTR && !V_BSTR(&value),
            "Current MSAA HelpText returned %#lx, variant type %u\n", hr, V_VT(&value));
    VariantClear(&value);
    hr = IUIAutomationElement_get_CurrentHelpText(live, &help);
    ok(hr == S_OK && !help, "CurrentHelpText returned %#lx, %p\n", hr, help);
    SysFreeString(help);

    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_HelpTextPropertyId);
    ok(hr == S_OK, "AddProperty for HelpText returned %#lx\n", hr);
    hr = IUIAutomationElement_BuildUpdatedCache(live, request, &cached);
    ok(hr == S_OK && cached, "BuildUpdatedCache returned %#lx %p\n", hr, cached);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPropertyValueEx(cached, UIA_HelpTextPropertyId, TRUE, &value);
        ok(hr == S_OK && V_VT(&value) == VT_BSTR && V_BSTR(&value) && !SysStringLen(V_BSTR(&value)),
                "Cached MSAA HelpText returned %#lx, variant type %u\n", hr, V_VT(&value));
        VariantClear(&value);
        help = NULL;
        hr = IUIAutomationElement_get_CachedHelpText(cached, &help);
        ok(hr == S_OK && help && !SysStringLen(help), "CachedHelpText returned %#lx, %p\n", hr, help);
        SysFreeString(help);
    }

done:
    if (cached)
        IUIAutomationElement_Release(cached);
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (live)
        IUIAutomationElement_Release(live);
    DestroyWindow(hwnd);
}

typedef HRESULT (WINAPI *test_bool_getter)(IUIAutomationElement *, BOOL *);

static void check_boolean_property(IUIAutomationElement *element, test_bool_getter getter,
        HRESULT expected_hr, BOOL expected, const char *name, const char *context)
{
    BOOL value = 0x12345678;
    HRESULT hr = getter(element, &value);

    ok(hr == expected_hr, "%s %s returned %#lx, expected %#lx\n", context, name, hr, expected_hr);
    ok(value == expected, "%s %s returned %d, expected %d\n", context, name, value, expected);
}

static void test_boolean_properties(IUIAutomation *automation, HWND hwnd, unsigned int mode)
{
    IUIAutomationElement *live = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request;
    HRESULT hr;
    unsigned int i;
    BOOL expected;
    VARIANT value;

    set_tree(hwnd, FALSE);
    Root.boolean_mode = mode;
    hr = IUIAutomation_ElementFromHandle(automation, hwnd, &live);
    ok(hr == S_OK && live, "Getting the Boolean property provider returned %#lx\n", hr);
    if (!live)
        return;

    request = create_cache_request(automation, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;

    {
        const struct
        {
            PROPERTYID id;
            const char *name;
            test_bool_getter current, cached;
            BOOL has_stable_default, default_value;
        } properties[] =
        {
#define BOOLEAN_PROPERTY(name, stable, value) \
            { UIA_##name##PropertyId, #name, live->lpVtbl->get_Current##name, live->lpVtbl->get_Cached##name, stable, value }
            BOOLEAN_PROPERTY(HasKeyboardFocus, FALSE, FALSE),
            BOOLEAN_PROPERTY(IsKeyboardFocusable, FALSE, FALSE),
            BOOLEAN_PROPERTY(IsEnabled, FALSE, FALSE),
            BOOLEAN_PROPERTY(IsControlElement, TRUE, TRUE),
            BOOLEAN_PROPERTY(IsContentElement, TRUE, TRUE),
            BOOLEAN_PROPERTY(IsPassword, TRUE, FALSE),
            BOOLEAN_PROPERTY(IsOffscreen, FALSE, FALSE),
#undef BOOLEAN_PROPERTY
        };

        for (i = 0; i < ARRAYSIZE(properties); i++)
        {
            hr = IUIAutomationCacheRequest_AddProperty(request, properties[i].id);
            ok(hr == S_OK, "Adding %s to the cache returned %#lx\n", properties[i].name, hr);
        }

        hr = IUIAutomationElement_BuildUpdatedCache(live, request, &cached);
        ok(hr == S_OK && cached, "Building the Boolean cache returned %#lx\n", hr);
        if (!cached)
            goto done;

        for (i = 0; i < ARRAYSIZE(properties); i++)
        {
            if (!mode && !properties[i].has_stable_default)
                continue;
            expected = mode ? (mode == 1) : properties[i].default_value;
            check_boolean_property(live, properties[i].current, S_OK, expected, properties[i].name, "current");
            check_boolean_property(cached, properties[i].cached, S_OK, expected, properties[i].name, "cached");
            check_boolean_property(live, properties[i].cached, E_INVALIDARG, 0x12345678,
                    properties[i].name, "without a cache");
            check_boolean_property(cached, properties[i].current, E_FAIL, 0x12345678,
                    properties[i].name, "current from a cache-only element");
            hr = properties[i].current(live, NULL);
            ok(hr == E_POINTER, "Current %s with no output returned %#lx\n", properties[i].name, hr);
            hr = properties[i].cached(cached, NULL);
            ok(hr == E_POINTER, "Cached %s with no output returned %#lx\n", properties[i].name, hr);

            VariantInit(&value);
            hr = IUIAutomationElement_GetCurrentPropertyValue(live, properties[i].id, &value);
            ok(hr == S_OK && V_VT(&value) == VT_BOOL && V_BOOL(&value) == (expected ? VARIANT_TRUE : VARIANT_FALSE),
                    "Current variant for %s returned %#lx, type %u\n", properties[i].name, hr, V_VT(&value));
            VariantClear(&value);
            hr = IUIAutomationElement_GetCachedPropertyValue(cached, properties[i].id, &value);
            ok(hr == S_OK && V_VT(&value) == VT_BOOL && V_BOOL(&value) == (expected ? VARIANT_TRUE : VARIANT_FALSE),
                    "Cached variant for %s returned %#lx, type %u\n", properties[i].name, hr, V_VT(&value));
            VariantClear(&value);
        }
    }

done:
    if (cached)
        IUIAutomationElement_Release(cached);
    if (request)
        IUIAutomationCacheRequest_Release(request);
    IUIAutomationElement_Release(live);
}

static void test_hwnd_boolean_properties(IUIAutomation *automation, HWND hwnd)
{
    IUIAutomationElement *live = NULL, *snapshot = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request = NULL;
    static const PROPERTYID props[] = {UIA_HasKeyboardFocusPropertyId, UIA_IsEnabledPropertyId};
    static const struct
    {
        BOOL enabled;
        unsigned int mode;
        BOOL value;
    } cases[] =
    {
        {TRUE, 0, TRUE}, {TRUE, 2, FALSE}, {FALSE, 0, FALSE}, {FALSE, 1, TRUE},
    };
    HRESULT hr;
    unsigned int i, j;
    VARIANT variant;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(automation, hwnd, &live);
    ok(hr == S_OK && live, "Getting the window provider returned %#lx %p\n", hr, live);
    if (!live)
        return;
    request = create_cache_request(automation, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;

    for (i = 0; i < ARRAYSIZE(props); i++)
    {
        hr = IUIAutomationCacheRequest_AddProperty(request, props[i]);
        ok(hr == S_OK, "Adding property %d returned %#lx\n", props[i], hr);
    }

    SetActiveWindow(hwnd);
    for (i = 0; i < ARRAYSIZE(cases); i++)
    {
        winetest_push_context("window Boolean properties %u", i);
        EnableWindow(hwnd, cases[i].enabled);
        SetFocus(cases[i].enabled ? hwnd : NULL);
        ok(IsWindowEnabled(hwnd) == cases[i].enabled && (GetFocus() == hwnd) == cases[i].enabled,
                "Unexpected enabled or focused window state\n");
        Root.boolean_mode = cases[i].mode;

        hr = IUIAutomationElement_BuildUpdatedCache(live, request, &cached);
        ok(hr == S_OK && cached, "Building the cache returned %#lx %p\n", hr, cached);

        check_boolean_property(live, live->lpVtbl->get_CurrentHasKeyboardFocus, S_OK, cases[i].value,
                "HasKeyboardFocus", "current");
        check_boolean_property(live, live->lpVtbl->get_CurrentIsEnabled, S_OK, cases[i].value,
                "IsEnabled", "current");
        if (cached)
        {
            check_boolean_property(cached, cached->lpVtbl->get_CachedHasKeyboardFocus, S_OK, cases[i].value,
                    "HasKeyboardFocus", "cached");
            check_boolean_property(cached, cached->lpVtbl->get_CachedIsEnabled, S_OK, cases[i].value,
                    "IsEnabled", "cached");
        }

        for (j = 0; j < ARRAYSIZE(props); j++)
        {
            VariantInit(&variant);
            hr = IUIAutomationElement_GetCurrentPropertyValueEx(live, props[j], TRUE, &variant);
            ok(hr == S_OK && V_VT(&variant) == VT_BOOL &&
                    V_BOOL(&variant) == (cases[i].value ? VARIANT_TRUE : VARIANT_FALSE),
                    "Current property %d returned %#lx, type %u\n", props[j], hr, V_VT(&variant));
            VariantClear(&variant);
        }

        if (!i)
            snapshot = cached;
        else if (cached)
            IUIAutomationElement_Release(cached);
        cached = NULL;
        winetest_pop_context();
    }

    if (snapshot)
    {
        check_boolean_property(snapshot, snapshot->lpVtbl->get_CachedHasKeyboardFocus, S_OK, TRUE,
                "HasKeyboardFocus", "snapshot");
        check_boolean_property(snapshot, snapshot->lpVtbl->get_CachedIsEnabled, S_OK, TRUE,
                "IsEnabled", "snapshot");
        IUIAutomationElement_Release(snapshot);
    }

done:
    EnableWindow(hwnd, TRUE);
    Root.boolean_mode = 0;
    if (request)
        IUIAutomationCacheRequest_Release(request);
    IUIAutomationElement_Release(live);
}

static void test_integer_properties(IUIAutomation *automation, HWND hwnd)
{
    static const PROPERTYID props[] =
    {
        UIA_ProcessIdPropertyId, UIA_NativeWindowHandlePropertyId, UIA_CulturePropertyId, UIA_OrientationPropertyId,
    };
    IUIAutomationElement *live = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request;
    unsigned int i, mode;
    const DWORD pid = GetCurrentProcessId();
    VARIANT value;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(automation, hwnd, &live);
    ok(hr == S_OK && live, "Getting the integer property provider returned %#lx %p\n", hr, live);
    if (!live)
        return;
    request = create_cache_request(automation, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;

    for (i = 0; i < ARRAYSIZE(props); i++)
    {
        hr = IUIAutomationCacheRequest_AddProperty(request, props[i]);
        ok(hr == S_OK, "Adding integer property %d to the cache returned %#lx\n", props[i], hr);
    }

    for (mode = 0; mode < 2; mode++)
    {
        INT expected[] = {pid, HandleToUlong(hwnd), mode ? 0x0411 : 0,
                          mode ? OrientationType_Vertical : OrientationType_None};

        winetest_push_context("integer provider mode %u", mode);
        Root.provide_integers = mode != 0;
        hr = IUIAutomationElement_BuildUpdatedCache(live, request, &cached);
        ok(hr == S_OK && cached, "Building the integer cache returned %#lx %p\n", hr, cached);

#define CHECK_INTEGER_PROPERTY(name, type, want, failure_value) do { \
        type result = (type)(ULONG_PTR)0x12345678; \
        hr = IUIAutomationElement_get_Current##name(live, &result); \
        ok(hr == S_OK && result == (want), "Current " #name " returned %#lx and %p\n", hr, (void *)(ULONG_PTR)result); \
        hr = IUIAutomationElement_get_Current##name(live, NULL); \
        ok(hr == E_POINTER, "Current " #name " with null output returned %#lx\n", hr); \
        result = (type)(ULONG_PTR)0x12345678; \
        hr = IUIAutomationElement_get_Cached##name(live, &result); \
        ok(hr == E_INVALIDARG && result == (type)(ULONG_PTR)(failure_value), \
                "Uncached " #name " returned %#lx and %p\n", hr, (void *)(ULONG_PTR)result); \
        if (cached) \
        { \
            hr = IUIAutomationElement_get_Cached##name(cached, &result); \
            ok(hr == S_OK && result == (want), "Cached " #name " returned %#lx and %p\n", hr, (void *)(ULONG_PTR)result); \
            result = (type)(ULONG_PTR)0x12345678; \
            hr = IUIAutomationElement_get_Current##name(cached, &result); \
            ok(hr == E_FAIL && result == (type)(ULONG_PTR)(failure_value), \
                    "Cache-only " #name " returned %#lx and %p\n", hr, (void *)(ULONG_PTR)result); \
        } \
    } while (0)
        CHECK_INTEGER_PROPERTY(ProcessId, int, (INT)pid, 0x12345678);
        CHECK_INTEGER_PROPERTY(NativeWindowHandle, UIA_HWND, hwnd, 0);
        CHECK_INTEGER_PROPERTY(Culture, int, expected[2], 0x12345678);
        CHECK_INTEGER_PROPERTY(Orientation, enum OrientationType, (enum OrientationType)expected[3], 0x12345678);
#undef CHECK_INTEGER_PROPERTY

        for (i = 0; i < ARRAYSIZE(props); i++)
        {
            VariantInit(&value);
            hr = IUIAutomationElement_GetCurrentPropertyValue(live, props[i], &value);
            ok(hr == S_OK && V_VT(&value) == VT_I4 && V_I4(&value) == expected[i],
                    "Current integer type %d returned %#lx, type %u, value %ld\n", props[i], hr, V_VT(&value),
                    V_I4(&value));
            VariantClear(&value);
            if (cached)
            {
                hr = IUIAutomationElement_GetCachedPropertyValue(cached, props[i], &value);
                ok(hr == S_OK && V_VT(&value) == VT_I4 && V_I4(&value) == expected[i],
                        "Cached integer type %d returned %#lx, type %u, value %ld\n", props[i], hr, V_VT(&value),
                        V_I4(&value));
                VariantClear(&value);
            }
        }
        if (cached)
            IUIAutomationElement_Release(cached);
        cached = NULL;
        winetest_pop_context();
    }

done:
    Root.provide_integers = FALSE;
    if (request)
        IUIAutomationCacheRequest_Release(request);
    IUIAutomationElement_Release(live);
}

static void test_extended_boolean_properties(IUIAutomation *automation, HWND hwnd)
{
    typedef HRESULT (WINAPI *getter)(IUIAutomationElement9 *, BOOL *);
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationElement *element = NULL, *stored = NULL;
    IUIAutomationElement9 *live = NULL, *cached = NULL;
    BOOL expected, value;
    VARIANT variant;
    unsigned int i, mode;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(automation, hwnd, &element);
    ok(hr == S_OK && element, "Finding the element returned %#lx, %p\n", hr, element);
    if (!element)
        return;
    hr = IUIAutomationElement_QueryInterface(element, &IID_IUIAutomationElement9, (void **)&live);
    ok(hr == S_OK && live, "Querying element version 9 returned %#lx, %p\n", hr, live);
    if (!live)
        goto done;
    request = create_cache_request(automation, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;

    {
        const struct
        {
            PROPERTYID id;
            const char *name;
            getter current, cached;
        } props[] =
        {
#define PROPERTY_PAIR(name) {UIA_##name##PropertyId, #name, live->lpVtbl->get_Current##name, live->lpVtbl->get_Cached##name}
            PROPERTY_PAIR(IsRequiredForForm),
            PROPERTY_PAIR(IsDataValidForForm),
            PROPERTY_PAIR(OptimizeForVisualContent),
            PROPERTY_PAIR(IsPeripheral),
            PROPERTY_PAIR(IsDialog),
#undef PROPERTY_PAIR
        };

        for (i = 0; i < ARRAYSIZE(props); i++)
        {
            hr = IUIAutomationCacheRequest_AddProperty(request, props[i].id);
            ok(hr == S_OK, "Adding %s to the cache returned %#lx\n", props[i].name, hr);
        }
        for (mode = 0; mode < 3; mode++)
        {
            expected = mode == 1;
            Root.boolean_mode = mode;
            winetest_push_context("extended Boolean properties mode %u", mode);
            hr = IUIAutomationElement_BuildUpdatedCache(element, request, &stored);
            ok(hr == S_OK && stored, "Building the extended Boolean cache returned %#lx, %p\n", hr, stored);
            if (stored)
            {
                hr = IUIAutomationElement_QueryInterface(stored, &IID_IUIAutomationElement9, (void **)&cached);
                ok(hr == S_OK && cached, "Querying cache-only element version 9 returned %#lx, %p\n", hr, cached);
            }

            for (i = 0; i < ARRAYSIZE(props); i++)
            {
                value = 0x12345678;
                hr = props[i].current(live, &value);
                ok(hr == S_OK && value == expected, "Current %s returned %#lx, %d\n", props[i].name, hr, value);
                if (cached)
                {
                    value = 0x12345678;
                    hr = props[i].cached(cached, &value);
                    ok(hr == S_OK && value == expected, "Cached %s returned %#lx, %d\n", props[i].name, hr, value);
                }

                VariantInit(&variant);
                hr = IUIAutomationElement9_GetCurrentPropertyValue(live, props[i].id, &variant);
                ok(hr == S_OK && V_VT(&variant) == VT_BOOL &&
                        V_BOOL(&variant) == (expected ? VARIANT_TRUE : VARIANT_FALSE),
                        "Generic %s returned %#lx, type %u, value %d\n", props[i].name, hr, V_VT(&variant), V_BOOL(&variant));
                VariantClear(&variant);
            }
            if (cached)
                IUIAutomationElement9_Release(cached);
            if (stored)
                IUIAutomationElement_Release(stored);
            cached = NULL;
            stored = NULL;
            winetest_pop_context();
        }
    }

done:
    Root.boolean_mode = 0;
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (live)
        IUIAutomationElement9_Release(live);
    IUIAutomationElement_Release(element);
}

static void check_related_name(IUIAutomationElement *element, const WCHAR *expected)
{
    BSTR name = NULL;
    HRESULT hr;

    hr = IUIAutomationElement_get_CurrentName(element, &name);
    ok(hr == S_OK && name && !lstrcmpW(name, expected), "Getting the related name returned %#lx, %S\n", hr, name);
    SysFreeString(name);
}

static void check_label_relation(HRESULT hr, IUIAutomationElement *element, BOOL supplied)
{
    ok(hr == S_OK && element != (void *)0xdeadbeef && !!element == supplied,
            "Getting the label returned %#lx, %p\n", hr, element);
    if (element && element != (void *)0xdeadbeef)
        check_related_name(element, L"Child1");
}

static void check_relation_array(HRESULT hr, IUIAutomationElementArray *array, BOOL supplied)
{
    static const WCHAR *const names[] = {L"Child1", L"Child2"};
    IUIAutomationElement *element;
    int count = -1, i;

    ok(hr == S_OK && array && array != (void *)0xdeadbeef, "Getting the relation array returned %#lx, %p\n", hr, array);
    if (!array || array == (void *)0xdeadbeef)
        return;

    hr = IUIAutomationElementArray_get_Length(array, &count);
    ok(hr == S_OK && count == (supplied ? ARRAY_SIZE(names) : 0), "Getting the relation count returned %#lx, %d\n",
            hr, count);
    for (i = 0; i < count && i < ARRAY_SIZE(names); i++)
    {
        element = NULL;
        hr = IUIAutomationElementArray_GetElement(array, i, &element);
        ok(hr == S_OK && element, "Getting relation %d returned %#lx, %p\n", i, hr, element);
        if (element)
        {
            check_related_name(element, names[i]);
            IUIAutomationElement_Release(element);
        }
    }
}

static void check_relation_variant(IUIAutomationElement9 *element, PROPERTYID id, BOOL cached, BOOL supplied)
{
    IUnknown *reserved;
    VARIANT value;
    HRESULT hr;

    UiaGetReservedNotSupportedValue(&reserved);
    VariantInit(&value);
    if (cached)
        hr = IUIAutomationElement9_GetCachedPropertyValue(element, id, &value);
    else
        hr = IUIAutomationElement9_GetCurrentPropertyValue(element, id, &value);
    ok(hr == S_OK && V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value) != reserved &&
            !!V_UNKNOWN(&value) == (id != UIA_LabeledByPropertyId || supplied),
            "Getting property %d returned %#lx, type %u\n", id, hr, V_VT(&value));
    VariantClear(&value);

    if (cached)
        hr = IUIAutomationElement9_GetCachedPropertyValueEx(element, id, TRUE, &value);
    else
        hr = IUIAutomationElement9_GetCurrentPropertyValueEx(element, id, TRUE, &value);
    ok(hr == S_OK && V_VT(&value) == VT_UNKNOWN && (V_UNKNOWN(&value) == reserved) == !supplied,
            "Getting property %d without defaults returned %#lx, type %u\n", id, hr, V_VT(&value));
    VariantClear(&value);
}

static void test_relation_properties(IUIAutomation *automation, HWND hwnd)
{
    typedef HRESULT (WINAPI *array_getter)(IUIAutomationElement9 *, IUIAutomationElementArray **);
    IUIAutomationElement *element = NULL, *stored = NULL, *relation;
    IUIAutomationElementArray *array;
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationElement9 *live = NULL, *cached = NULL;
    unsigned int i, mode;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    hr = IUIAutomation_ElementFromHandle(automation, hwnd, &element);
    ok(hr == S_OK && element, "Getting the relation provider returned %#lx, %p\n", hr, element);
    if (!element)
        return;
    hr = IUIAutomationElement_QueryInterface(element, &IID_IUIAutomationElement9, (void **)&live);
    ok(hr == S_OK && live, "Querying UI Automation element 9 returned %#lx, %p\n", hr, live);
    if (!live)
        goto done;
    request = create_cache_request(automation, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;

    {
        const struct
        {
            PROPERTYID id;
            array_getter current, cached;
        } props[] =
        {
#define RELATION(name) { UIA_##name##PropertyId, live->lpVtbl->get_Current##name, live->lpVtbl->get_Cached##name }
            RELATION(ControllerFor), RELATION(DescribedBy), RELATION(FlowsTo), RELATION(FlowsFrom)
#undef RELATION
        };

        IUIAutomationCacheRequest_AddProperty(request, UIA_LabeledByPropertyId);
        for (i = 0; i < ARRAYSIZE(props); i++)
            IUIAutomationCacheRequest_AddProperty(request, props[i].id);

        for (mode = 0; mode < 2; mode++)
        {
            Root.provide_relations = mode != 0;
            winetest_push_context("relation provider %u", mode);
            hr = IUIAutomationElement_BuildUpdatedCache(element, request, &stored);
            ok(hr == S_OK && stored, "Building the relation cache returned %#lx, %p\n", hr, stored);
            if (!stored)
            {
                winetest_pop_context();
                continue;
            }
            hr = IUIAutomationElement_QueryInterface(stored, &IID_IUIAutomationElement9, (void **)&cached);
            ok(hr == S_OK && cached, "Querying the cached element 9 returned %#lx, %p\n", hr, cached);
            if (!cached)
            {
                IUIAutomationElement_Release(stored);
                stored = NULL;
                winetest_pop_context();
                continue;
            }

            relation = (void *)0xdeadbeef;
            hr = IUIAutomationElement9_get_CachedLabeledBy(live, &relation);
            ok(hr == E_INVALIDARG && relation == (void *)0xdeadbeef, "Getting an uncached label returned %#lx, %p\n", hr, relation);
            relation = (void *)0xdeadbeef;
            hr = IUIAutomationElement9_get_CurrentLabeledBy(cached, &relation);
            ok(hr == E_FAIL && relation == (void *)0xdeadbeef, "Getting a live label from the cache returned %#lx, %p\n", hr, relation);
            hr = IUIAutomationElement9_get_CurrentLabeledBy(live, NULL);
            ok(hr == E_POINTER, "Getting a label without an output returned %#lx\n", hr);
            relation = (void *)0xdeadbeef;
            hr = IUIAutomationElement9_get_CurrentLabeledBy(live, &relation);
            check_label_relation(hr, relation, mode);
            if (relation && relation != (void *)0xdeadbeef)
                IUIAutomationElement_Release(relation);

            relation = (void *)0xdeadbeef;
            hr = IUIAutomationElement9_get_CachedLabeledBy(cached, &relation);
            check_label_relation(hr, relation, mode);
            if (relation && relation != (void *)0xdeadbeef)
                IUIAutomationElement_Release(relation);

            check_relation_variant(live, UIA_LabeledByPropertyId, FALSE, mode);
            check_relation_variant(cached, UIA_LabeledByPropertyId, TRUE, mode);
            for (i = 0; i < ARRAYSIZE(props); i++)
            {
                array = (void *)0xdeadbeef;
                hr = props[i].cached(live, &array);
                ok(hr == E_INVALIDARG && array == (void *)0xdeadbeef, "Getting an uncached relation returned %#lx, %p\n", hr, array);
                array = (void *)0xdeadbeef;
                hr = props[i].current(cached, &array);
                ok(hr == E_FAIL && array == (void *)0xdeadbeef, "Getting a live relation from the cache returned %#lx, %p\n", hr, array);
                hr = props[i].current(live, NULL);
                ok(hr == E_POINTER, "Getting a relation without an output returned %#lx\n", hr);
                array = (void *)0xdeadbeef;
                hr = props[i].current(live, &array);
                check_relation_array(hr, array, mode);
                if (array && array != (void *)0xdeadbeef)
                    IUIAutomationElementArray_Release(array);
                array = (void *)0xdeadbeef;
                hr = props[i].cached(cached, &array);
                check_relation_array(hr, array, mode);
                if (array && array != (void *)0xdeadbeef)
                    IUIAutomationElementArray_Release(array);
                check_relation_variant(live, props[i].id, FALSE, mode);
                check_relation_variant(cached, props[i].id, TRUE, mode);
            }
            IUIAutomationElement9_Release(cached);
            IUIAutomationElement_Release(stored);
            cached = NULL;
            stored = NULL;
            winetest_pop_context();
        }
    }

done:
    Root.provide_relations = FALSE;
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (live)
        IUIAutomationElement9_Release(live);
    IUIAutomationElement_Release(element);
}

static HRESULT WINAPI current_live_setting(IUIAutomationElement9 *element, int *value)
{
    enum LiveSetting setting;
    HRESULT hr;

    if (!value)
        return IUIAutomationElement9_get_CurrentLiveSetting(element, NULL);
    setting = (enum LiveSetting)*value;
    hr = IUIAutomationElement9_get_CurrentLiveSetting(element, &setting);
    *value = setting;
    return hr;
}

static HRESULT WINAPI cached_live_setting(IUIAutomationElement9 *element, int *value)
{
    enum LiveSetting setting;
    HRESULT hr;

    if (!value)
        return IUIAutomationElement9_get_CachedLiveSetting(element, NULL);
    setting = (enum LiveSetting)*value;
    hr = IUIAutomationElement9_get_CachedLiveSetting(element, &setting);
    *value = setting;
    return hr;
}

static void test_structured_integers(IUIAutomation *uia, HWND hwnd)
{
    typedef HRESULT (WINAPI *integer_getter)(IUIAutomationElement9 *, int *);
    IUIAutomationElement *element = NULL, *snapshot = NULL;
    IUIAutomationElement9 *live = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUnknown *reserved;
    unsigned int i, mode;
    VARIANT generic;
    int value, expected;
    HRESULT hr;

    set_tree(hwnd, FALSE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the structured provider returned %#lx, %p\n", hr, element);
    if (!element)
        return;
    hr = IUIAutomationElement_QueryInterface(element, &IID_IUIAutomationElement9, (void **)&live);
    ok(hr == S_OK && live, "Getting element 9 returned %#lx, %p\n", hr, live);
    if (!live)
        goto done;
    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;
    UiaGetReservedNotSupportedValue(&reserved);

    {
        const struct
        {
            PROPERTYID id;
            int value, default_value;
            integer_getter current, cached;
        } props[] =
        {
#define INTEGER(name, value, default_value) \
            {UIA_##name##PropertyId, value, default_value, live->lpVtbl->get_Current##name, live->lpVtbl->get_Cached##name}
            {UIA_LiveSettingPropertyId, Assertive, Off, current_live_setting, cached_live_setting},
            INTEGER(PositionInSet, 3, 0), INTEGER(SizeOfSet, 6, 0), INTEGER(Level, 2, 0),
            INTEGER(LandmarkType, UIA_SearchLandmarkTypeId, 0), INTEGER(HeadingLevel, 80053, 80050)
#undef INTEGER
        };

        for (i = 0; i < ARRAYSIZE(props); i++)
        {
            hr = IUIAutomationCacheRequest_AddProperty(request, props[i].id);
            ok(hr == S_OK, "Caching property %d returned %#lx\n", props[i].id, hr);
        }
        for (mode = 0; mode < 2; mode++)
        {
            Root.provide_structure = mode != 0;
            hr = IUIAutomationElement_BuildUpdatedCache(element, request, &snapshot);
            ok(hr == S_OK && snapshot, "Building the structured cache returned %#lx, %p\n", hr, snapshot);
            if (!snapshot)
                continue;
            hr = IUIAutomationElement_QueryInterface(snapshot, &IID_IUIAutomationElement9, (void **)&cached);
            ok(hr == S_OK && cached, "Getting cached element 9 returned %#lx, %p\n", hr, cached);
            IUIAutomationElement_Release(snapshot);
            snapshot = NULL;
            if (!cached)
                continue;

            for (i = 0; i < ARRAYSIZE(props); i++)
            {
                winetest_push_context("integer property %d, provider mode %u", props[i].id, mode);
                expected = mode ? props[i].value : props[i].default_value;
                value = 0x12345678;
                hr = props[i].current(live, &value);
                ok(hr == S_OK && value == expected, "Getting the current integer returned %#lx, %d, expected %d\n",
                        hr, value, expected);
                value = 0x12345678;
                hr = props[i].cached(cached, &value);
                ok(hr == S_OK && value == expected, "Getting the cached integer returned %#lx, %d, expected %d\n",
                        hr, value, expected);
                VariantInit(&generic);
                hr = IUIAutomationElement9_GetCurrentPropertyValue(live, props[i].id, &generic);
                ok(hr == S_OK && V_VT(&generic) == VT_I4 && V_I4(&generic) == expected,
                        "Getting the generic integer returned %#lx, type %u, value %ld\n", hr, V_VT(&generic), V_I4(&generic));
                VariantClear(&generic);
                hr = IUIAutomationElement9_GetCachedPropertyValueEx(cached, props[i].id, TRUE, &generic);
                if (mode)
                    ok(hr == S_OK && V_VT(&generic) == VT_I4 && V_I4(&generic) == expected,
                            "Getting the cached variant returned %#lx, type %u, value %ld\n", hr, V_VT(&generic), V_I4(&generic));
                else
                    ok(hr == S_OK && V_VT(&generic) == VT_UNKNOWN && V_UNKNOWN(&generic) == reserved,
                            "Getting the cached variant without defaults returned %#lx, type %u\n", hr, V_VT(&generic));
                VariantClear(&generic);

                value = 0x12345678;
                hr = props[i].current(cached, &value);
                ok(hr == E_FAIL && value == 0x12345678, "Getting a live integer from the cache returned %#lx, %d\n", hr, value);
                value = 0x12345678;
                hr = props[i].cached(live, &value);
                ok(hr == E_INVALIDARG && value == 0x12345678, "Getting an uncached integer returned %#lx, %d\n", hr, value);
                hr = props[i].current(live, NULL);
                ok(hr == E_POINTER, "Getting an integer without an output returned %#lx\n", hr);
                winetest_pop_context();
            }
            IUIAutomationElement9_Release(cached);
            cached = NULL;
        }
    }

done:
    Root.provide_structure = FALSE;
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (live)
        IUIAutomationElement9_Release(live);
    IUIAutomationElement_Release(element);
}

static void check_annotation_types(SAFEARRAY *types, BOOL supplied)
{
    static const LONG ids[] = {AnnotationType_Comment, AnnotationType_SpellingError};
    LONG first = -1, last = -2, i, id;
    VARTYPE type = VT_EMPTY;
    HRESULT hr;

    hr = SafeArrayGetVartype(types, &type);
    ok(hr == S_OK && type == VT_I4, "Getting annotation type information returned %#lx, %u\n", hr, type);
    hr = SafeArrayGetLBound(types, 1, &first);
    ok(hr == S_OK && !first, "Getting the first annotation type returned %#lx, %ld\n", hr, first);
    hr = SafeArrayGetUBound(types, 1, &last);
    ok(hr == S_OK && last == (supplied ? (LONG)ARRAY_SIZE(ids) - 1 : -1),
            "Getting the last annotation type returned %#lx, %ld\n", hr, last);
    for (i = 0; SUCCEEDED(hr) && i <= last && i < ARRAY_SIZE(ids); i++)
    {
        id = -1;
        hr = SafeArrayGetElement(types, &i, &id);
        ok(hr == S_OK && id == ids[i], "Getting annotation type %ld returned %#lx, %ld\n", i, hr, id);
    }
}

static void test_annotation_properties(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *element = NULL, *snapshot = NULL;
    IUIAutomationElement9 *live = NULL, *cached = NULL, *target;
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationElementArray *objects;
    IUnknown *reserved;
    SAFEARRAY *types;
    unsigned int mode, cache;
    HRESULT hr;
    VARIANT generic;

    set_tree(hwnd, TRUE);
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
    ok(hr == S_OK && element, "Getting the annotation provider returned %#lx, %p\n", hr, element);
    if (!element)
        return;
    hr = IUIAutomationElement_QueryInterface(element, &IID_IUIAutomationElement9, (void **)&live);
    ok(hr == S_OK && live, "Getting annotation element 9 returned %#lx, %p\n", hr, live);
    if (!live)
        goto done;
    request = create_cache_request(uia, TreeScope_Element, AutomationElementMode_None);
    if (!request)
        goto done;
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_AnnotationTypesPropertyId);
    ok(hr == S_OK, "Adding annotation types returned %#lx\n", hr);
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_AnnotationObjectsPropertyId);
    ok(hr == S_OK, "Adding annotation objects returned %#lx\n", hr);
    UiaGetReservedNotSupportedValue(&reserved);

    hr = IUIAutomationElement9_get_CurrentAnnotationTypes(live, NULL);
    ok(hr == E_POINTER, "Getting annotation types without an output returned %#lx\n", hr);
    hr = IUIAutomationElement9_get_CurrentAnnotationObjects(live, NULL);
    ok(hr == E_POINTER, "Getting annotation objects without an output returned %#lx\n", hr);
    types = (void *)0xdeadbeef;
    hr = IUIAutomationElement9_get_CachedAnnotationTypes(live, &types);
    ok(hr == E_INVALIDARG && types == (void *)0xdeadbeef, "Getting uncached annotation types returned %#lx, %p\n", hr, types);
    objects = (void *)0xdeadbeef;
    hr = IUIAutomationElement9_get_CachedAnnotationObjects(live, &objects);
    ok(hr == E_INVALIDARG && objects == (void *)0xdeadbeef, "Getting uncached annotation objects returned %#lx, %p\n",
            hr, objects);

    for (mode = 0; mode < 2; mode++)
    {
        Root.provide_annotations = mode != 0;
        hr = IUIAutomationElement_BuildUpdatedCache(element, request, &snapshot);
        ok(hr == S_OK && snapshot, "Caching annotation properties returned %#lx, %p\n", hr, snapshot);
        if (!snapshot)
            continue;
        hr = IUIAutomationElement_QueryInterface(snapshot, &IID_IUIAutomationElement9, (void **)&cached);
        ok(hr == S_OK && cached, "Getting cached annotation element 9 returned %#lx, %p\n", hr, cached);
        IUIAutomationElement_Release(snapshot);
        snapshot = NULL;
        if (!cached)
            continue;
        for (cache = 0; cache < 2; cache++)
        {
            target = cache ? cached : live;
            winetest_push_context("annotations supplied %u cached %u", mode, cache);
            types = NULL;
            hr = cache ? IUIAutomationElement9_get_CachedAnnotationTypes(target, &types)
                       : IUIAutomationElement9_get_CurrentAnnotationTypes(target, &types);
            ok(hr == S_OK && types, "Getting annotation types returned %#lx, %p\n", hr, types);
            if (types)
            {
                check_annotation_types(types, mode);
                SafeArrayDestroy(types);
            }
            objects = NULL;
            hr = cache ? IUIAutomationElement9_get_CachedAnnotationObjects(target, &objects)
                       : IUIAutomationElement9_get_CurrentAnnotationObjects(target, &objects);
            check_relation_array(hr, objects, mode);
            if (objects)
                IUIAutomationElementArray_Release(objects);
            VariantInit(&generic);
            hr = cache ? IUIAutomationElement9_GetCachedPropertyValue(target, UIA_AnnotationTypesPropertyId, &generic)
                       : IUIAutomationElement9_GetCurrentPropertyValue(target, UIA_AnnotationTypesPropertyId, &generic);
            ok(hr == S_OK && V_VT(&generic) == (VT_I4 | VT_ARRAY) && V_ARRAY(&generic),
                    "Getting the annotation types variant returned %#lx, type %u\n", hr, V_VT(&generic));
            if (V_VT(&generic) == (VT_I4 | VT_ARRAY) && V_ARRAY(&generic))
                check_annotation_types(V_ARRAY(&generic), mode);
            VariantClear(&generic);
            hr = cache ? IUIAutomationElement9_GetCachedPropertyValueEx(target, UIA_AnnotationTypesPropertyId, TRUE, &generic)
                       : IUIAutomationElement9_GetCurrentPropertyValueEx(target, UIA_AnnotationTypesPropertyId, TRUE, &generic);
            if (mode)
                ok(hr == S_OK && V_VT(&generic) == (VT_I4 | VT_ARRAY),
                        "Getting explicit annotation types returned %#lx, type %u\n", hr, V_VT(&generic));
            else
                ok(hr == S_OK && V_VT(&generic) == VT_UNKNOWN && V_UNKNOWN(&generic) == reserved,
                        "Suppressing annotation type defaults returned %#lx, type %u\n", hr, V_VT(&generic));
            VariantClear(&generic);
            check_relation_variant(target, UIA_AnnotationObjectsPropertyId, cache, mode);
            winetest_pop_context();
        }
        IUIAutomationElement9_Release(cached);
        cached = NULL;
    }

done:
    Root.provide_annotations = FALSE;
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (live)
        IUIAutomationElement9_Release(live);
    IUIAutomationElement_Release(element);
}

static void check_localized_control_type(IUIAutomationElement *element, BOOL cached, const WCHAR *expected,
        BOOL check_english, IUnknown *unsupported)
{
    BSTR text = NULL;
    VARIANT value;
    HRESULT hr;

    if (cached)
        hr = IUIAutomationElement_get_CachedLocalizedControlType(element, &text);
    else
        hr = IUIAutomationElement_get_CurrentLocalizedControlType(element, &text);
    ok(hr == S_OK && text, "LocalizedControlType returned %#lx, %p\n", hr, text);
    if (text && (check_english || !expected))
        ok(!lstrcmpW(text, expected ? expected : L""), "Got localized type %s, expected %s\n",
                wine_dbgstr_w(text), wine_dbgstr_w(expected ? expected : L""));
    SysFreeString(text);

    VariantInit(&value);
    if (cached)
        hr = IUIAutomationElement_GetCachedPropertyValueEx(element, UIA_LocalizedControlTypePropertyId, TRUE, &value);
    else
        hr = IUIAutomationElement_GetCurrentPropertyValueEx(element, UIA_LocalizedControlTypePropertyId, TRUE, &value);
    if (expected)
    {
        ok(hr == S_OK && V_VT(&value) == VT_BSTR, "Localized control type property returned %#lx, type %u\n",
                hr, V_VT(&value));
        if (V_VT(&value) == VT_BSTR && check_english)
            ok(V_BSTR(&value) && !lstrcmpW(V_BSTR(&value), expected),
                    "Got localized property %s, expected %s\n", wine_dbgstr_w(V_BSTR(&value)), wine_dbgstr_w(expected));
    }
    else
        ok(hr == S_OK && V_VT(&value) == VT_UNKNOWN && V_UNKNOWN(&value) == unsupported,
                "Unavailable localized type returned %#lx, type %u\n", hr, V_VT(&value));
    VariantClear(&value);
}

static void test_localized_control_type_case(IUIAutomation *uia, HWND hwnd, IUIAutomationCacheRequest *request,
        const WCHAR *root_label, const WCHAR *child_label, BOOL check_english, IUnknown *unsupported)
{
    IUIAutomationElement *live = NULL, *snapshot = NULL, *child = NULL;
    IUIAutomationElementArray *children = NULL;
    HRESULT hr;

    hr = IUIAutomation_ElementFromHandle(uia, (UIA_HWND)hwnd, &live);
    ok(hr == S_OK && live, "ElementFromHandle returned %#lx, %p\n", hr, live);
    if (!live)
        return;
    check_localized_control_type(live, FALSE, root_label, check_english, unsupported);

    hr = IUIAutomationElement_BuildUpdatedCache(live, request, &snapshot);
    ok(hr == S_OK && snapshot, "BuildUpdatedCache returned %#lx, %p\n", hr, snapshot);
    if (snapshot)
    {
        check_localized_control_type(snapshot, TRUE, root_label, check_english, unsupported);
        hr = IUIAutomationElement_GetCachedChildren(snapshot, &children);
        ok(hr == S_OK && children, "GetCachedChildren returned %#lx, %p\n", hr, children);
        if (children)
        {
            hr = IUIAutomationElementArray_GetElement(children, 0, &child);
            ok(hr == S_OK && child, "Getting the windowless child returned %#lx, %p\n", hr, child);
            if (child)
            {
                check_localized_control_type(child, TRUE, child_label, check_english, unsupported);
                IUIAutomationElement_Release(child);
            }
            IUIAutomationElementArray_Release(children);
        }
        IUIAutomationElement_Release(snapshot);
    }
    IUIAutomationElement_Release(live);
}

static void test_localized_type_errors(IUIAutomation *uia, HWND hwnd, IUIAutomationCacheRequest *request)
{
    IUIAutomationElement *live = NULL, *snapshot = NULL;
    BSTR name = NULL;
    HRESULT hr;

    hr = IUIAutomation_ElementFromHandle(uia, (UIA_HWND)hwnd, &live);
    ok(hr == S_OK && live, "ElementFromHandle returned %#lx, %p\n", hr, live);
    if (!live)
        return;

    hr = IUIAutomationElement_get_CurrentLocalizedControlType(live, NULL);
    ok(hr == E_POINTER, "Null current property output returned %#lx\n", hr);
    hr = IUIAutomationElement_get_CachedLocalizedControlType(live, NULL);
    ok(hr == E_POINTER, "Null cached property output returned %#lx\n", hr);
    hr = IUIAutomationElement_get_CachedLocalizedControlType(live, &name);
    ok(hr == E_INVALIDARG, "Uncached localized type returned %#lx\n", hr);
    SysFreeString(name);
    name = NULL;

    hr = IUIAutomationElement_BuildUpdatedCache(live, request, &snapshot);
    ok(hr == S_OK && snapshot, "BuildUpdatedCache returned %#lx, %p\n", hr, snapshot);
    if (snapshot)
    {
        hr = IUIAutomationElement_get_CurrentLocalizedControlType(snapshot, &name);
        ok(hr == E_FAIL, "Current localized type on a cache-only node returned %#lx\n", hr);
        SysFreeString(name);
        IUIAutomationElement_Release(snapshot);
    }
    IUIAutomationElement_Release(live);
}

static void test_localized_control_types(IUIAutomation *uia, HWND hwnd)
{
    static const WCHAR *const english_names[] =
    {
        L"button",
        L"calendar",
        L"check box",
        L"combo box",
        L"edit",
        L"link",
        L"image",
        L"list item",
        L"list",
        L"menu",
        L"menu bar",
        L"menu item",
        L"progress bar",
        L"radio button",
        L"scroll bar",
        L"slider",
        L"spinner",
        L"status bar",
        L"tab",
        L"tab item",
        L"text",
        L"tool bar",
        L"tool tip",
        L"tree",
        L"tree item",
        L"custom",
        L"group",
        L"thumb",
        L"data grid",
        L"item",
        L"document",
        L"split button",
        L"window",
        L"pane",
        L"header",
        L"header item",
        L"table",
        L"title bar",
        L"separator",
        L"semantic zoom",
        L"app bar",
    };
    static const struct
    {
        int type;
        const WCHAR *provider_label;
    }
    edge_cases[] =
    {
        {0, NULL},
        {60000, NULL},
        {-1, NULL},
        {UIA_ButtonControlTypeId, L"fixture role"},
        {UIA_ButtonControlTypeId, L""},
        {UIA_CustomControlTypeId, L"custom widget"},
        {60000, L"unknown type label"},
        {0, L"missing type label"},
    };
    BOOL english = GetThreadUILanguage() == MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
    IUIAutomationCacheRequest *request;
    IUnknown *unsupported = NULL;
    HRESULT hr;
    unsigned int i;

    set_tree(hwnd, TRUE);
    request = create_cache_request(uia, TreeScope_Element | TreeScope_Children, AutomationElementMode_None);
    if (!request)
        return;
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_LocalizedControlTypePropertyId);
    ok(hr == S_OK, "AddProperty returned %#lx\n", hr);
    UiaGetReservedNotSupportedValue(&unsupported);

    localize_test_control = TRUE;
    for (i = 0; i < ARRAY_SIZE(english_names); i++)
    {
        localized_test_type = UIA_ButtonControlTypeId + i;
        winetest_push_context("localized type %d", localized_test_type);
        test_localized_control_type_case(uia, hwnd, request, english_names[i], english_names[i], english, unsupported);
        winetest_pop_context();
    }
    for (i = 0; i < ARRAY_SIZE(edge_cases); i++)
    {
        localized_test_type = edge_cases[i].type;
        localized_test_label = edge_cases[i].provider_label;
        winetest_push_context("localized type edge %u", i);
        test_localized_control_type_case(uia, hwnd, request, localized_test_label ? localized_test_label : L"pane",
                localized_test_label, english || !!localized_test_label, unsupported);
        winetest_pop_context();
    }

    test_localized_type_errors(uia, hwnd, request);
    localize_test_control = FALSE;
    localized_test_label = NULL;
    if (unsupported)
        IUnknown_Release(unsupported);
    IUIAutomationCacheRequest_Release(request);
}

static OLECHAR programmatic_sentinel;

static void test_programmatic_names(IUIAutomation *uia)
{
    static const struct
    {
        BOOL pattern;
        int identifier;
        const WCHAR *name;
    }
    names[] =
    {
        {FALSE, UIA_RuntimeIdPropertyId, L"RuntimeId"},
        {FALSE, UIA_NamePropertyId, L"Name"},
        {FALSE, UIA_LocalizedControlTypePropertyId, L"LocalizedControlType"},
        {FALSE, UIA_ValueValuePropertyId, L"ValuePattern.Value"},
        {FALSE, UIA_Selection2LastSelectedItemPropertyId, L"Selection2.LastSelectedItem"},
        {FALSE, UIA_IsDialogPropertyId, L"IsDialog"},
        {FALSE, 30175, L"IsStructuredMarkupPatternAvailable"},
        {FALSE, INT_MIN, NULL},
        {FALSE, 29999, NULL},
        {FALSE, 30176, NULL},
        {FALSE, INT_MAX, NULL},
        {TRUE, UIA_InvokePatternId, L"InvokePattern"},
        {TRUE, UIA_LegacyIAccessiblePatternId, L"LegacyIAccessiblePattern"},
        {TRUE, UIA_TextPattern2Id, L"TextPattern2"},
        {TRUE, UIA_TransformPattern2Id, L"TransformPattern2"},
        {TRUE, 10034, L"SelectionPattern2"},
        {TRUE, 10035, L"StructuredMarkupPattern"},
        {TRUE, INT_MIN, NULL},
        {TRUE, 9999, NULL},
        {TRUE, 10036, NULL},
        {TRUE, INT_MAX, NULL},
    };
    BSTR name, first = NULL, next = NULL;
    HRESULT hr;
    unsigned int i;

    for (i = 0; i < ARRAY_SIZE(names); i++)
    {
        winetest_push_context("%s %d", names[i].pattern ? "pattern" : "property", names[i].identifier);
        name = &programmatic_sentinel;
        if (names[i].pattern)
            hr = IUIAutomation_GetPatternProgrammaticName(uia, names[i].identifier, &name);
        else
            hr = IUIAutomation_GetPropertyProgrammaticName(uia, names[i].identifier, &name);
        if (names[i].name)
        {
            ok(hr == S_OK && name && name != &programmatic_sentinel, "Getting the name returned %#lx, %p\n", hr, name);
            if (name && name != &programmatic_sentinel)
                ok(!lstrcmpW(name, names[i].name), "Got %s, expected %s\n",
                        wine_dbgstr_w(name), wine_dbgstr_w(names[i].name));
        }
        else
            ok(hr == E_INVALIDARG && !name, "Getting an unknown name returned %#lx, %p\n", hr, name);
        if (name != &programmatic_sentinel)
            SysFreeString(name);
        winetest_pop_context();
    }

    hr = IUIAutomation_GetPropertyProgrammaticName(uia, UIA_NamePropertyId, NULL);
    ok(hr == E_POINTER, "Null property name output returned %#lx\n", hr);
    hr = IUIAutomation_GetPatternProgrammaticName(uia, UIA_InvokePatternId, NULL);
    ok(hr == E_POINTER, "Null pattern name output returned %#lx\n", hr);

    hr = IUIAutomation_GetPropertyProgrammaticName(uia, UIA_NamePropertyId, &first);
    ok(hr == S_OK && first, "Getting the first BSTR returned %#lx, %p\n", hr, first);
    hr = IUIAutomation_GetPropertyProgrammaticName(uia, UIA_NamePropertyId, &next);
    ok(hr == S_OK && next && first != next, "Getting another BSTR returned %#lx, %p\n", hr, next);
    if (next != first)
        SysFreeString(next);
    SysFreeString(first);
}

START_TEST(StringProperties)
{
    IUIAutomation *uia = NULL;
    WNDCLASSW wc = { 0 };
    HWND hwnd;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "CoCreateInstance returned %#lx %p\n", hr, uia);
    if (!uia)
        goto done;
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"StringPropertiesTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"Provider", WS_POPUP | WS_VISIBLE, 50, 50, 180, 55,
                         NULL, NULL, wc.hInstance, NULL);
    ok(hwnd != NULL, "CreateWindow failed\n");
    if (hwnd)
    {
        test_string_properties(uia, hwnd, TRUE);
        test_string_properties(uia, hwnd, FALSE);
        test_boolean_properties(uia, hwnd, 0);
        test_boolean_properties(uia, hwnd, 1);
        test_boolean_properties(uia, hwnd, 2);
        test_hwnd_boolean_properties(uia, hwnd);
        test_integer_properties(uia, hwnd);
        test_extended_boolean_properties(uia, hwnd);
        test_relation_properties(uia, hwnd);
        test_structured_integers(uia, hwnd);
        test_annotation_properties(uia, hwnd);
        test_localized_control_types(uia, hwnd);
        test_programmatic_names(uia);
        DestroyWindow(hwnd);
    }
    test_msaa_help_text(uia, wc.hInstance);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    IUIAutomation_Release(uia);

done:
    CoUninitialize();
}

static BOOL window_lookup_provider, window_lookup_last_error;

static LRESULT WINAPI WindowLookupProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    LRESULT result = 0;

    if (msg != WM_GETOBJECT || (LONG)lparam != UiaRootObjectId)
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    if (window_lookup_provider)
        result = UiaReturnRawElementProvider(hwnd, wparam, lparam, &Root.IRawElementProviderSimple_iface);
    if (window_lookup_last_error)
        SetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return result;
}

START_TEST(ProviderWindowLookup)
{
    static const struct
    {
        BOOL provider, last_error;
        const WCHAR *name;
    } cases[] = {
        {TRUE, FALSE, L"Root"},
        {TRUE, TRUE, L"Root"},
        {FALSE, FALSE, L"Lookup fixture"},
        {FALSE, TRUE, L"Lookup fixture"},
    };
    IUIAutomation *uia = NULL;
    IUIAutomationElement *element;
    WNDCLASSW wc = {0};
    HWND hwnd = NULL, destroyed;
    UIA_HWND native;
    unsigned int i;
    HRESULT hr;
    BSTR name;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation returned %#lx, %p.\n", hr, uia);
    if (!uia)
        goto done;
    wc.lpfnWndProc = WindowLookupProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"ProviderWindowLookupTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"Lookup fixture", WS_OVERLAPPEDWINDOW, 40, 40, 120, 100, NULL, NULL,
            wc.hInstance, NULL);
    ok(!!hwnd, "Creating the lookup window failed.\n");
    if (!hwnd)
        goto done;
    set_tree(hwnd, TRUE);

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        window_lookup_provider = cases[i].provider;
        window_lookup_last_error = cases[i].last_error;
        element = NULL;
        hr = IUIAutomation_ElementFromHandle(uia, hwnd, &element);
        ok(hr == S_OK && element, "Lookup case %u returned %#lx, %p.\n", i, hr, element);
        if (!element)
            continue;

        native = NULL;
        hr = IUIAutomationElement_get_CurrentNativeWindowHandle(element, &native);
        ok(hr == S_OK && native == hwnd, "Lookup case %u returned native window %#lx, %p.\n", i, hr, native);
        name = NULL;
        hr = IUIAutomationElement_get_CurrentName(element, &name);
        ok(hr == S_OK && name && !lstrcmpW(name, cases[i].name), "Lookup case %u returned name %#lx, %s.\n",
                i, hr, wine_dbgstr_w(name));
        SysFreeString(name);
        IUIAutomationElement_Release(element);
    }

    destroyed = hwnd;
    DestroyWindow(hwnd);
    hwnd = NULL;
    element = NULL;
    hr = IUIAutomation_ElementFromHandle(uia, destroyed, &element);
    ok(hr == UIA_E_ELEMENTNOTAVAILABLE && !element, "Looking up a destroyed window returned %#lx, %p.\n", hr, element);
    if (element)
        IUIAutomationElement_Release(element);

done:
    if (hwnd)
        DestroyWindow(hwnd);
    if (wc.lpszClassName)
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (uia)
        IUIAutomation_Release(uia);
    CoUninitialize();
}

static void check_spreadsheet_values(IUIAutomationSpreadsheetItemPattern *pattern, BOOL cached, const char *label,
        HRESULT expected_hr, const WCHAR *expected_formula, int revision, int count)
{
    static const WCHAR *const names[] = {L"Child1", L"Child2"};
    static const LONG ids[] = {AnnotationType_Comment, AnnotationType_FormulaError};
    IUIAutomationElementArray *object_sentinel = (IUIAutomationElementArray *)(ULONG_PTR)1;
    SAFEARRAY *type_sentinel = (SAFEARRAY *)(ULONG_PTR)1, *types = type_sentinel;
    BSTR string_sentinel = (BSTR)(ULONG_PTR)1, formula = string_sentinel, name;
    IUIAutomationElementArray *objects = object_sentinel;
    IUIAutomationElement *element, *retained = NULL;
    LONG lo = 0, hi = -1, i, type;
    VARTYPE vt = VT_EMPTY;
    int length;
    HRESULT hr;

    hr = cached ? IUIAutomationSpreadsheetItemPattern_get_CachedFormula(pattern, &formula)
            : IUIAutomationSpreadsheetItemPattern_get_CurrentFormula(pattern, &formula);
    ok(hr == expected_hr, "%s formula returned %#lx.\n", label, hr);
    if (FAILED(expected_hr))
        ok(formula == string_sentinel, "%s changed the formula output on error.\n", label);
    else if (expected_formula)
        ok(formula && formula != string_sentinel && !lstrcmpW(formula, expected_formula),
                "%s returned the wrong formula.\n", label);
    else
        ok(!formula, "%s returned a non-null formula.\n", label);
    if (formula != string_sentinel)
        SysFreeString(formula);

    hr = cached ? IUIAutomationSpreadsheetItemPattern_GetCachedAnnotationObjects(pattern, &objects)
            : IUIAutomationSpreadsheetItemPattern_GetCurrentAnnotationObjects(pattern, &objects);
    ok(hr == expected_hr, "%s annotation objects returned %#lx.\n", label, hr);
    if (FAILED(expected_hr))
        ok(objects == object_sentinel, "%s changed the objects output on error.\n", label);
    else
        ok(objects && objects != object_sentinel, "%s did not return an annotation object collection.\n", label);
    if (objects && objects != object_sentinel)
    {
        length = -1;
        hr = IUIAutomationElementArray_get_Length(objects, &length);
        ok(hr == S_OK && length == count, "%s annotation object count returned %#lx, %d.\n", label, hr, length);
        for (i = 0; SUCCEEDED(hr) && i < length && i < count; ++i)
        {
            element = NULL;
            hr = IUIAutomationElementArray_GetElement(objects, i, &element);
            ok(hr == S_OK && element, "%s annotation object %ld returned %#lx, %p.\n", label, i, hr, element);
            if (!element)
                continue;
            name = NULL;
            hr = IUIAutomationElement_get_CurrentName(element, &name);
            ok(hr == S_OK && name && !lstrcmpW(name, names[(i + revision) % ARRAY_SIZE(names)]),
                    "%s annotation object %ld name returned %#lx, %s.\n", label, i, hr, wine_dbgstr_w(name));
            SysFreeString(name);
            if (!i)
                retained = element;
            else
                IUIAutomationElement_Release(element);
        }
        IUIAutomationElementArray_Release(objects);
    }
    if (retained)
    {
        name = NULL;
        hr = IUIAutomationElement_get_CurrentName(retained, &name);
        ok(hr == S_OK && name && !lstrcmpW(name, names[revision]), "%s retained annotation returned %#lx, %s.\n",
                label, hr, wine_dbgstr_w(name));
        SysFreeString(name);
        IUIAutomationElement_Release(retained);
    }

    hr = cached ? IUIAutomationSpreadsheetItemPattern_GetCachedAnnotationTypes(pattern, &types)
            : IUIAutomationSpreadsheetItemPattern_GetCurrentAnnotationTypes(pattern, &types);
    ok(hr == expected_hr, "%s annotation types returned %#lx.\n", label, hr);
    if (FAILED(expected_hr))
        ok(types == type_sentinel, "%s changed the types output on error.\n", label);
    else
        ok(types && types != type_sentinel, "%s did not return an annotation type array.\n", label);
    if (types && types != type_sentinel)
    {
        hr = SafeArrayGetVartype(types, &vt);
        ok(hr == S_OK && vt == VT_I4, "%s annotation type array returned %#lx, variant type %u.\n", label, hr, vt);
        SafeArrayGetLBound(types, 1, &lo);
        SafeArrayGetUBound(types, 1, &hi);
        ok(SafeArrayGetDim(types) == 1 && lo == 0 && hi == count - 1,
                "%s annotation type array had bounds %ld to %ld.\n", label, lo, hi);
        for (i = 0; vt == VT_I4 && i <= hi && i < count; ++i)
        {
            type = -1;
            hr = SafeArrayGetElement(types, &i, &type);
            ok(hr == S_OK && type == ids[(i + revision) % ARRAY_SIZE(ids)],
                    "%s annotation type %ld returned %#lx, %ld.\n", label, i, hr, type);
        }
        SafeArrayDestroy(types);
    }
}

START_TEST(SpreadsheetItemPattern)
{
    static const PROPERTYID properties[] = {
        UIA_SpreadsheetItemFormulaPropertyId, UIA_SpreadsheetItemAnnotationObjectsPropertyId,
        UIA_SpreadsheetItemAnnotationTypesPropertyId,
    };
    static const VARTYPE types[] = {VT_BSTR, VT_UNKNOWN, VT_I4 | VT_ARRAY};
    IUIAutomation *uia = NULL;
    IUIAutomationElement *root = NULL, *cached = NULL, *partial = NULL;
    IUIAutomationSpreadsheetItemPattern *live = NULL, *snapshot = NULL, *missing = NULL;
    IUIAutomationCacheRequest *request = NULL;
    WNDCLASSW wc = {0};
    HWND hwnd = NULL;
    HRESULT hr;
    unsigned int i;
    VARIANT value;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation returned %#lx.\n", hr);
    if (!uia)
        goto done;
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"SpreadsheetItemTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"Spreadsheet item", WS_POPUP, 40, 40, 120, 100, NULL, NULL,
            wc.hInstance, NULL);
    ok(!!hwnd, "Creating a spreadsheet window failed.\n");
    if (!hwnd)
        goto done;
    set_tree(hwnd, TRUE);
    show_spreadsheet = TRUE;
    spreadsheet_status = S_OK;
    spreadsheet_revision = 0;
    spreadsheet_formula = L"=1+2";
    spreadsheet_array_count = 2;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting spreadsheet element returned %#lx.\n", hr);
    if (!root)
        goto done;
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_SpreadsheetItemPatternId,
            &IID_IUIAutomationSpreadsheetItemPattern, (void **)&live);
    ok(hr == S_OK && live, "Getting current SpreadsheetItem pattern returned %#lx, %p.\n", hr, live);
    for (i = 0; i < ARRAY_SIZE(properties); ++i)
    {
        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValue(root, properties[i], &value);
        ok(hr == S_OK && V_VT(&value) == types[i], "Generic spreadsheet property %u returned %#lx, type %u.\n",
                i, hr, V_VT(&value));
        VariantClear(&value);
    }
    if (live)
        check_spreadsheet_values(live, FALSE, "initial", S_OK, L"=1+2", 0, 2);

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating a spreadsheet cache returned %#lx.\n", hr);
    if (!request)
        goto done;
    IUIAutomationCacheRequest_put_AutomationElementMode(request, AutomationElementMode_None);
    IUIAutomationCacheRequest_AddPattern(request, UIA_SpreadsheetItemPatternId);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &partial);
    ok(hr == S_OK && partial, "Building a pattern-only spreadsheet cache returned %#lx.\n", hr);
    if (partial)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(partial, UIA_SpreadsheetItemPatternId,
                &IID_IUIAutomationSpreadsheetItemPattern, (void **)&missing);
        ok(hr == S_OK && missing, "Getting a pattern-only SpreadsheetItem pattern returned %#lx.\n", hr);
        if (missing)
            check_spreadsheet_values(missing, TRUE, "not requested", E_INVALIDARG, NULL, 0, 0);
    }
    for (i = 0; i < ARRAY_SIZE(properties); ++i)
        IUIAutomationCacheRequest_AddProperty(request, properties[i]);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
    ok(hr == S_OK && cached, "Building a complete spreadsheet cache returned %#lx.\n", hr);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_SpreadsheetItemPatternId,
                &IID_IUIAutomationSpreadsheetItemPattern, (void **)&snapshot);
        ok(hr == S_OK && snapshot, "Getting a cached SpreadsheetItem pattern returned %#lx.\n", hr);
    }
    spreadsheet_revision = 1;
    spreadsheet_formula = L"=4+8";
    spreadsheet_array_count = 1;
    if (snapshot)
    {
        check_spreadsheet_values(snapshot, TRUE, "snapshot", S_OK, L"=1+2", 0, 2);
        check_spreadsheet_values(snapshot, FALSE, "live via snapshot", S_OK, L"=4+8", 1, 1);
    }
    if (live)
    {
        spreadsheet_formula = NULL;
        spreadsheet_array_count = -1;
        check_spreadsheet_values(live, FALSE, "null", S_OK, NULL, 0, 0);
        spreadsheet_formula = L"";
        spreadsheet_array_count = 0;
        check_spreadsheet_values(live, FALSE, "empty", S_OK, L"", 0, 0);
        spreadsheet_formula = L"=9";
        spreadsheet_array_count = 2;
        spreadsheet_status = S_FALSE;
        check_spreadsheet_values(live, FALSE, "S_FALSE", S_OK, L"=9", 1, 2);
        spreadsheet_status = E_NOTIMPL;
        check_spreadsheet_values(live, FALSE, "unimplemented", S_OK, L"", 0, 0);
        spreadsheet_status = E_ACCESSDENIED;
        check_spreadsheet_values(live, FALSE, "denied", S_OK, L"", 0, 0);
        spreadsheet_status = UIA_E_ELEMENTNOTAVAILABLE;
        check_spreadsheet_values(live, FALSE, "unavailable", spreadsheet_status, NULL, 0, 0);
    }

done:
    show_spreadsheet = FALSE;
    if (missing) IUIAutomationSpreadsheetItemPattern_Release(missing);
    if (snapshot) IUIAutomationSpreadsheetItemPattern_Release(snapshot);
    if (live) IUIAutomationSpreadsheetItemPattern_Release(live);
    if (partial) IUIAutomationElement_Release(partial);
    if (cached) IUIAutomationElement_Release(cached);
    if (root) IUIAutomationElement_Release(root);
    if (request) IUIAutomationCacheRequest_Release(request);
    if (hwnd) DestroyWindow(hwnd);
    if (wc.lpszClassName) UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (uia) IUIAutomation_Release(uia);
    CoUninitialize();
}

static void check_named_item(IUIAutomationSpreadsheetPattern *pattern, const WCHAR *name, HRESULT expected_hr,
        const WCHAR *expected_element, const char *label)
{
    IUIAutomationElement *sentinel = (IUIAutomationElement *)(ULONG_PTR)1, *element = sentinel;
    IUIAutomationSpreadsheetItemPattern *item = NULL;
    BSTR key = SysAllocString(name), value = NULL;
    HRESULT hr;

    named_calls = 0;
    named_seen[0] = 0;
    named_seen_null = FALSE;
    hr = IUIAutomationSpreadsheetPattern_GetItemByName(pattern, key, &element);
    ok(hr == expected_hr, "%s lookup returned %#lx.\n", label, hr);
    ok(named_calls == 1 && (name ? !named_seen_null && !lstrcmpW(name, named_seen) : named_seen_null),
            "%s forwarded %u calls and name %s.\n", label, named_calls,
            wine_dbgstr_w(named_seen_null ? NULL : named_seen));
    SysFreeString(key);

    if (expected_element)
        ok(element && element != sentinel, "%s lookup returned no element.\n", label);
    else
        ok(!element, "%s lookup returned a non-null element.\n", label);
    if (!element || element == sentinel)
        return;

    hr = IUIAutomationElement_get_CurrentName(element, &value);
    ok(hr == S_OK && value && expected_element && !lstrcmpW(value, expected_element),
            "%s element name returned %#lx, %s.\n", label, hr, wine_dbgstr_w(value));
    SysFreeString(value);
    hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_SpreadsheetItemPatternId,
            &IID_IUIAutomationSpreadsheetItemPattern, (void **)&item);
    ok(hr == S_OK && item, "%s SpreadsheetItem pattern returned %#lx, %p.\n", label, hr, item);
    IUIAutomationElement_Release(element);
    if (item)
    {
        value = NULL;
        hr = IUIAutomationSpreadsheetItemPattern_get_CurrentFormula(item, &value);
        ok(hr == S_OK && value && !lstrcmpW(value, L"=3*5"),
                "%s cell formula returned %#lx, %s.\n", label, hr, wine_dbgstr_w(value));
        SysFreeString(value);
        IUIAutomationSpreadsheetItemPattern_Release(item);
    }
}

START_TEST(SpreadsheetNamedItem)
{
    static const struct
    {
        const char *label;
        const WCHAR *name, *element;
        HRESULT status, expected;
    } cases[] = {
        {"found", L"A1", L"Child1", S_OK, S_OK},
        {"named", L" Named Cell ", L"Child2", S_OK, S_OK},
        {"absent", L"missing", NULL, S_OK, S_OK},
        {"empty name", L"", NULL, S_OK, S_OK},
        {"null name", NULL, NULL, S_OK, S_OK},
        {"false found", L"A1", L"Child1", S_FALSE, S_OK},
        {"false absent", L"missing", NULL, S_FALSE, S_OK},
        {"denied", L"A1", NULL, E_ACCESSDENIED, E_ACCESSDENIED},
        {"unimplemented", L"A1", NULL, E_NOTIMPL, E_NOTIMPL},
        {"unavailable", L"A1", NULL, UIA_E_ELEMENTNOTAVAILABLE, UIA_E_ELEMENTNOTAVAILABLE},
        {"bad name", L"A1", NULL, E_INVALIDARG, E_INVALIDARG},
    };
    IUIAutomation *uia = NULL;
    IUIAutomationElement *root = NULL, *cached = NULL;
    IUIAutomationSpreadsheetPattern *live = NULL, *snapshot = NULL;
    IUIAutomationCacheRequest *request = NULL;
    WNDCLASSW wc = {0};
    HWND hwnd = NULL;
    HRESULT hr;
    unsigned int i;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation returned %#lx.\n", hr);
    if (!uia)
        goto done;
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"NamedSpreadsheetItemTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"Named spreadsheet", WS_POPUP, 40, 40, 120, 100, NULL, NULL,
            wc.hInstance, NULL);
    ok(!!hwnd, "Creating the named spreadsheet window failed.\n");
    if (!hwnd)
        goto done;
    set_tree(hwnd, TRUE);
    show_named_spreadsheet = show_spreadsheet = TRUE;
    spreadsheet_status = named_spreadsheet_status = S_OK;
    spreadsheet_formula = L"=3*5";
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting the spreadsheet element returned %#lx.\n", hr);
    if (!root)
        goto done;
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_SpreadsheetPatternId,
            &IID_IUIAutomationSpreadsheetPattern, (void **)&live);
    ok(hr == S_OK && live, "Getting the spreadsheet pattern returned %#lx.\n", hr);
    if (live)
        for (i = 0; i < ARRAY_SIZE(cases); ++i)
        {
            named_spreadsheet_status = cases[i].status;
            check_named_item(live, cases[i].name, cases[i].expected, cases[i].element, cases[i].label);
        }

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating the spreadsheet cache returned %#lx.\n", hr);
    if (!request)
        goto done;
    IUIAutomationCacheRequest_put_AutomationElementMode(request, AutomationElementMode_None);
    IUIAutomationCacheRequest_AddPattern(request, UIA_SpreadsheetPatternId);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
    ok(hr == S_OK && cached, "Building the spreadsheet cache returned %#lx.\n", hr);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_SpreadsheetPatternId,
                &IID_IUIAutomationSpreadsheetPattern, (void **)&snapshot);
        ok(hr == S_OK && snapshot, "Getting the cached spreadsheet pattern returned %#lx.\n", hr);
        named_spreadsheet_status = S_OK;
        if (snapshot)
            check_named_item(snapshot, L" Named Cell ", S_OK, L"Child2", "cached pattern");
    }

done:
    show_named_spreadsheet = show_spreadsheet = FALSE;
    if (snapshot) IUIAutomationSpreadsheetPattern_Release(snapshot);
    if (live) IUIAutomationSpreadsheetPattern_Release(live);
    if (cached) IUIAutomationElement_Release(cached);
    if (root) IUIAutomationElement_Release(root);
    if (request) IUIAutomationCacheRequest_Release(request);
    if (hwnd) DestroyWindow(hwnd);
    if (wc.lpszClassName) UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (uia) IUIAutomation_Release(uia);
    CoUninitialize();
}

static void check_dragdrop_effects(SAFEARRAY *array, const WCHAR *const *expected)
{
    BSTR value = NULL;
    LONG i, lower = -1, upper = -1;
    VARTYPE type = VT_EMPTY;
    HRESULT hr;

    ok(!!array, "Missing drop effects.\n");
    if (!array)
        return;
    SafeArrayGetVartype(array, &type);
    SafeArrayGetLBound(array, 1, &lower);
    SafeArrayGetUBound(array, 1, &upper);
    ok(type == VT_BSTR && lower == 0 && upper == 1, "Unexpected array type %u or bounds %ld to %ld.\n",
            type, lower, upper);
    for (i = 0; i < 2; ++i)
    {
        hr = SafeArrayGetElement(array, &i, &value);
        ok(hr == S_OK && value && !lstrcmpW(value, expected[i]), "Effect %ld returned %#lx and %s, expected %s.\n",
                i, hr, wine_dbgstr_w(value), wine_dbgstr_w(expected[i]));
        SysFreeString(value);
        value = NULL;
    }
    SafeArrayDestroy(array);
}

static void check_dragdrop_patterns(IUIAutomationElement *element, BOOL cached, unsigned int revision)
{
    IUIAutomationDragPattern *drag = NULL;
    IUIAutomationDropTargetPattern *target = NULL;
    IUIAutomationElementArray *items = NULL;
    IUIAutomationElement *item = NULL;
    SAFEARRAY *array = NULL;
    BSTR effect = NULL;
    BOOL grabbed = -1;
    int length = -1;
    HRESULT hr;

    if (cached)
        hr = IUIAutomationElement_GetCachedPatternAs(element, UIA_DragPatternId,
                &IID_IUIAutomationDragPattern, (void **)&drag);
    else
        hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_DragPatternId,
                &IID_IUIAutomationDragPattern, (void **)&drag);
    ok(hr == S_OK && drag, "Getting Drag pattern returned %#lx, %p.\n", hr, drag);
    if (drag)
    {
        hr = cached ? IUIAutomationDragPattern_get_CachedIsGrabbed(drag, &grabbed)
                    : IUIAutomationDragPattern_get_CurrentIsGrabbed(drag, &grabbed);
        ok(hr == S_OK && !!grabbed == !revision, "IsGrabbed returned %#lx, %d.\n", hr, grabbed);
        hr = cached ? IUIAutomationDragPattern_get_CachedDropEffect(drag, &effect)
                    : IUIAutomationDragPattern_get_CurrentDropEffect(drag, &effect);
        ok(hr == S_OK && effect && !lstrcmpW(effect, drag_effects[revision][0]),
                "DropEffect returned %#lx, %s.\n", hr, wine_dbgstr_w(effect));
        SysFreeString(effect);
        effect = NULL;
        hr = cached ? IUIAutomationDragPattern_get_CachedDropEffects(drag, &array)
                    : IUIAutomationDragPattern_get_CurrentDropEffects(drag, &array);
        ok(hr == S_OK, "DropEffects returned %#lx.\n", hr);
        check_dragdrop_effects(array, drag_effects[revision]);
        array = NULL;
        hr = cached ? IUIAutomationDragPattern_GetCachedGrabbedItems(drag, &items)
                    : IUIAutomationDragPattern_GetCurrentGrabbedItems(drag, &items);
        ok(hr == S_OK && items, "GrabbedItems returned %#lx, %p.\n", hr, items);
        if (items)
        {
            hr = IUIAutomationElementArray_get_Length(items, &length);
            ok(hr == S_OK && length == 2 - revision, "GrabbedItems length returned %#lx, %d.\n", hr, length);
            hr = IUIAutomationElementArray_GetElement(items, 0, &item);
            ok(hr == S_OK && item, "Getting a grabbed item returned %#lx, %p.\n", hr, item);
            if (item)
                IUIAutomationElement_Release(item);
            IUIAutomationElementArray_Release(items);
        }
        IUIAutomationDragPattern_Release(drag);
    }

    if (cached)
        hr = IUIAutomationElement_GetCachedPatternAs(element, UIA_DropTargetPatternId,
                &IID_IUIAutomationDropTargetPattern, (void **)&target);
    else
        hr = IUIAutomationElement_GetCurrentPatternAs(element, UIA_DropTargetPatternId,
                &IID_IUIAutomationDropTargetPattern, (void **)&target);
    ok(hr == S_OK && target, "Getting DropTarget pattern returned %#lx, %p.\n", hr, target);
    if (target)
    {
        hr = cached ? IUIAutomationDropTargetPattern_get_CachedDropTargetEffect(target, &effect)
                    : IUIAutomationDropTargetPattern_get_CurrentDropTargetEffect(target, &effect);
        ok(hr == S_OK && effect && !lstrcmpW(effect, target_effects[revision][0]),
                "DropTargetEffect returned %#lx, %s.\n", hr, wine_dbgstr_w(effect));
        SysFreeString(effect);
        hr = cached ? IUIAutomationDropTargetPattern_get_CachedDropTargetEffects(target, &array)
                    : IUIAutomationDropTargetPattern_get_CurrentDropTargetEffects(target, &array);
        ok(hr == S_OK, "DropTargetEffects returned %#lx.\n", hr);
        check_dragdrop_effects(array, target_effects[revision]);
        IUIAutomationDropTargetPattern_Release(target);
    }
}

START_TEST(DragDropPatterns)
{
    static const struct
    {
        PROPERTYID id;
        VARTYPE type;
    } properties[] = {
        {UIA_DragIsGrabbedPropertyId, VT_BOOL},
        {UIA_DragDropEffectPropertyId, VT_BSTR},
        {UIA_DragDropEffectsPropertyId, VT_BSTR | VT_ARRAY},
        {UIA_DragGrabbedItemsPropertyId, VT_UNKNOWN},
        {UIA_DropTargetDropTargetEffectPropertyId, VT_BSTR},
        {UIA_DropTargetDropTargetEffectsPropertyId, VT_BSTR | VT_ARRAY},
    };
    IUIAutomation *uia = NULL;
    IUIAutomationElement *root = NULL, *cached = NULL;
    IUIAutomationCacheRequest *request = NULL;
    WNDCLASSW wc = {0};
    HWND hwnd = NULL;
    unsigned int i;
    VARIANT value;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation returned %#lx.\n", hr);
    if (!uia)
        goto done;
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"DragDropPatternsTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"Drag and drop", WS_POPUP, 40, 40, 120, 100, NULL, NULL,
            wc.hInstance, NULL);
    ok(!!hwnd, "Creating a drag and drop window failed.\n");
    if (!hwnd)
        goto done;
    set_tree(hwnd, TRUE);
    show_dragdrop = TRUE;
    dragdrop_revision = 0;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting drag and drop element returned %#lx.\n", hr);
    if (!root)
        goto done;
    for (i = 0; i < ARRAY_SIZE(properties); ++i)
    {
        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValue(root, properties[i].id, &value);
        ok(hr == S_OK && V_VT(&value) == properties[i].type, "Property %d returned %#lx, type %u.\n",
                properties[i].id, hr, V_VT(&value));
        VariantClear(&value);
    }
    check_dragdrop_patterns(root, FALSE, 0);
    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating a drag and drop cache returned %#lx.\n", hr);
    if (!request)
        goto done;
    IUIAutomationCacheRequest_put_AutomationElementMode(request, AutomationElementMode_None);
    IUIAutomationCacheRequest_AddPattern(request, UIA_DragPatternId);
    IUIAutomationCacheRequest_AddPattern(request, UIA_DropTargetPatternId);
    for (i = 0; i < ARRAY_SIZE(properties); ++i)
        IUIAutomationCacheRequest_AddProperty(request, properties[i].id);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
    ok(hr == S_OK && cached, "Building drag and drop cache returned %#lx.\n", hr);
    dragdrop_revision = 1;
    check_dragdrop_patterns(root, FALSE, 1);
    if (cached)
        check_dragdrop_patterns(cached, TRUE, 0);

done:
    show_dragdrop = FALSE;
    if (cached)
        IUIAutomationElement_Release(cached);
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (root)
        IUIAutomationElement_Release(root);
    if (hwnd)
        DestroyWindow(hwnd);
    if (wc.lpszClassName)
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    if (uia)
        IUIAutomation_Release(uia);
    CoUninitialize();
}

static void check_text_child_range_motion(IUIAutomationTextRange *range, IUIAutomationTextRange *copy)
{
    int value = 0;
    HRESULT hr;

    hr = IUIAutomationTextRange_CompareEndpoints(range, TextPatternRangeEndpoint_End, copy,
            TextPatternRangeEndpoint_Start, &value);
    ok(hr == S_OK && value == -9 && native_range_other == &native_range_provider &&
            native_range_endpoint == TextPatternRangeEndpoint_End &&
            native_range_other_endpoint == TextPatternRangeEndpoint_Start,
            "CompareEndpoints returned %#lx, %d.\n", hr, value);
    hr = IUIAutomationTextRange_ExpandToEnclosingUnit(range, TextUnit_Word);
    ok(hr == S_OK && native_range_operation == 5 && native_range_unit == TextUnit_Word,
            "ExpandToEnclosingUnit returned %#lx, operation %u.\n", hr, native_range_operation);
    hr = IUIAutomationTextRange_Move(range, TextUnit_Line, -3, &value);
    ok(hr == S_OK && value == -2 && native_range_unit == TextUnit_Line && native_range_count == -3,
            "Move returned %#lx, %d.\n", hr, value);
    hr = IUIAutomationTextRange_MoveEndpointByUnit(range, TextPatternRangeEndpoint_End, TextUnit_Character, 4, &value);
    ok(hr == S_OK && value == 3 && native_range_endpoint == TextPatternRangeEndpoint_End &&
            native_range_unit == TextUnit_Character && native_range_count == 4,
            "MoveEndpointByUnit returned %#lx, %d.\n", hr, value);
    hr = IUIAutomationTextRange_MoveEndpointByRange(range, TextPatternRangeEndpoint_Start, copy,
            TextPatternRangeEndpoint_End);
    ok(hr == S_OK && native_range_operation == 8 && native_range_other == &native_range_provider &&
            native_range_endpoint == TextPatternRangeEndpoint_Start &&
            native_range_other_endpoint == TextPatternRangeEndpoint_End,
            "MoveEndpointByRange returned %#lx, operation %u.\n", hr, native_range_operation);
}

static void check_text_child_match(HRESULT hr, IUIAutomationTextRange *match)
{
    BSTR value = NULL;

    ok(hr == S_OK && match && native_range_search_arguments, "Finding text returned %#lx, %p.\n", hr, match);
    if (match)
    {
        hr = IUIAutomationTextRange_GetText(match, -1, &value);
        ok(hr == S_OK && value && !lstrcmpW(value, L"Second text"),
                "Matched text returned %#lx, %s.\n", hr, wine_dbgstr_w(value));
        SysFreeString(value);
        IUIAutomationTextRange_Release(match);
    }
}

static void check_text_child_range_inspection(IUIAutomationTextRange *range)
{
    IUIAutomationTextRange *match = NULL;
    SAFEARRAY *rectangles = NULL;
    BSTR needle;
    VARIANT value;
    LONG index;
    HRESULT hr;

    VariantInit(&value);
    hr = IUIAutomationTextRange_GetAttributeValue(range, UIA_FontNameAttributeId, &value);
    ok(hr == S_OK && V_VT(&value) == VT_BSTR && V_BSTR(&value) && !lstrcmpW(V_BSTR(&value), L"Mock face"),
            "Font attribute returned %#lx, type %u.\n", hr, V_VT(&value));
    VariantClear(&value);
    V_VT(&value) = VT_BOOL;
    V_BOOL(&value) = VARIANT_TRUE;
    hr = IUIAutomationTextRange_FindAttribute(range, UIA_IsItalicAttributeId, value, FALSE, &match);
    check_text_child_match(hr, match);
    needle = SysAllocString(L"N\x00e9" L"edle");
    ok(!!needle, "Allocating the search text failed.\n");
    if (needle)
    {
        match = NULL;
        hr = IUIAutomationTextRange_FindText(range, needle, TRUE, TRUE, &match);
        check_text_child_match(hr, match);
        SysFreeString(needle);
    }

    hr = IUIAutomationTextRange_GetBoundingRectangles(range, &rectangles);
    ok(hr == S_OK && rectangles, "Bounding rectangles returned %#lx, %p.\n", hr, rectangles);
    if (rectangles)
    {
        for (index = 0; index < (LONG)ARRAY_SIZE(native_range_rectangle); ++index)
        {
            double position = 0;

            hr = SafeArrayGetElement(rectangles, &index, &position);
            ok(hr == S_OK && position == native_range_rectangle[index],
                    "Rectangle position %ld returned %#lx, %.2f.\n", index, hr, position);
        }
        SafeArrayDestroy(rectangles);
    }
}

static void check_text_child_range_actions(IUIAutomationTextRange *range)
{
    IUIAutomationElementArray *children = NULL;
    IUIAutomationElement *child = NULL;
    int length = 0;
    BSTR name = NULL;
    HRESULT hr;

    hr = IUIAutomationTextRange_Select(range);
    ok(hr == S_OK && native_range_operation == 14, "Select returned %#lx, operation %u.\n", hr, native_range_operation);
    hr = IUIAutomationTextRange_AddToSelection(range);
    ok(hr == S_OK && native_range_operation == 15, "AddToSelection returned %#lx, operation %u.\n",
            hr, native_range_operation);
    hr = IUIAutomationTextRange_RemoveFromSelection(range);
    ok(hr == S_OK && native_range_operation == 16, "RemoveFromSelection returned %#lx, operation %u.\n",
            hr, native_range_operation);
    hr = IUIAutomationTextRange_ScrollIntoView(range, TRUE);
    ok(hr == S_OK && native_range_operation == 17 && native_range_align_top,
            "ScrollIntoView returned %#lx, operation %u.\n", hr, native_range_operation);

    hr = IUIAutomationTextRange_GetChildren(range, &children);
    ok(hr == S_OK && children, "Range children returned %#lx, %p.\n", hr, children);
    if (children)
    {
        hr = IUIAutomationElementArray_get_Length(children, &length);
        ok(hr == S_OK && length == 2, "Range children count returned %#lx, %d.\n", hr, length);
        hr = IUIAutomationElementArray_GetElement(children, 0, &child);
        ok(hr == S_OK && child, "First range child returned %#lx, %p.\n", hr, child);
        if (child)
        {
            hr = IUIAutomationElement_get_CurrentName(child, &name);
            ok(hr == S_OK && name && !lstrcmpW(name, L"Child1"),
                    "First range child name returned %#lx, %s.\n", hr, wine_dbgstr_w(name));
            SysFreeString(name);
            IUIAutomationElement_Release(child);
        }
        IUIAutomationElementArray_Release(children);
    }
}

static void check_text_child_range(IUIAutomationTextRange *range, BOOL check_actions)
{
    IUIAutomationTextRange *copy = NULL;
    IUIAutomationElement *enclosing = NULL;
    BOOL same = FALSE;
    BSTR value = NULL;
    HRESULT hr;

    hr = IUIAutomationTextRange_GetText(range, -1, &value);
    ok(hr == S_OK && value && !lstrcmpW(value, L"Native text"),
            "Text range returned %#lx, %s.\n", hr, wine_dbgstr_w(value));
    SysFreeString(value);
    value = NULL;
    hr = IUIAutomationTextRange_GetText(range, 6, &value);
    ok(hr == S_OK && value && !lstrcmpW(value, L"Native"),
            "Limited text range returned %#lx, %s.\n", hr, wine_dbgstr_w(value));
    SysFreeString(value);
    hr = IUIAutomationTextRange_Clone(range, &copy);
    ok(hr == S_OK && copy, "Cloning the text range returned %#lx, %p.\n", hr, copy);
    if (copy)
    {
        hr = IUIAutomationTextRange_Compare(copy, range, &same);
        ok(hr == S_OK && same, "Comparing the cloned range returned %#lx, %d.\n", hr, same);
        if (check_actions)
            check_text_child_range_motion(range, copy);
        IUIAutomationTextRange_Release(copy);
    }
    hr = IUIAutomationTextRange_GetEnclosingElement(range, &enclosing);
    ok(hr == S_OK && enclosing, "Getting the enclosing element returned %#lx, %p.\n", hr, enclosing);
    if (enclosing)
        IUIAutomationElement_Release(enclosing);

    if (check_actions)
    {
        check_text_child_range_inspection(range);
        check_text_child_range_actions(range);
    }
}

static void check_text_child_pattern(IUIAutomationTextChildPattern *pattern, BOOL check_actions)
{
    IUIAutomationElement *container = NULL;
    IUIAutomationTextRange *range = NULL;
    BSTR name = NULL;
    VARIANT available;
    HRESULT hr;

    hr = IUIAutomationTextChildPattern_get_TextContainer(pattern, &container);
    ok(hr == S_OK && container, "TextContainer returned %#lx, %p.\n", hr, container);
    if (container)
    {
        hr = IUIAutomationElement_get_CurrentName(container, &name);
        ok(hr == S_OK && name && !lstrcmpW(name, L"Root"), "Container name returned %#lx, %s.\n",
                hr, wine_dbgstr_w(name));
        SysFreeString(name);
        VariantInit(&available);
        hr = IUIAutomationElement_GetCurrentPropertyValue(container, UIA_IsTextPatternAvailablePropertyId, &available);
        ok(hr == S_OK && V_VT(&available) == VT_BOOL && V_BOOL(&available) == VARIANT_TRUE,
                "Container Text availability returned %#lx, type %u.\n", hr, V_VT(&available));
        VariantClear(&available);
        IUIAutomationElement_Release(container);
    }
    hr = IUIAutomationTextChildPattern_get_TextRange(pattern, &range);
    ok(hr == S_OK && range, "TextRange returned %#lx, %p.\n", hr, range);
    if (range)
    {
        check_text_child_range(range, check_actions);
        IUIAutomationTextRange_Release(range);
    }
}

static void test_text_child_cache(IUIAutomation *uia, IUIAutomationElement *child,
        enum AutomationElementMode mode)
{
    IUIAutomationTextChildPattern *pattern = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationElement *cached = NULL;
    HRESULT hr;

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating a text child cache returned %#lx, %p.\n", hr, request);
    if (!request)
        return;
    hr = IUIAutomationCacheRequest_put_AutomationElementMode(request, mode);
    ok(hr == S_OK, "Setting cache mode %d returned %#lx.\n", mode, hr);
    hr = IUIAutomationCacheRequest_AddPattern(request, UIA_TextChildPatternId);
    ok(hr == S_OK, "Adding a text child pattern returned %#lx.\n", hr);
    hr = IUIAutomationElement_BuildUpdatedCache(child, request, &cached);
    ok(hr == S_OK && cached, "Building a text child cache returned %#lx, %p.\n", hr, cached);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_TextChildPatternId,
                &IID_IUIAutomationTextChildPattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Cached TextChild mode %d returned %#lx, %p.\n", mode, hr, pattern);
        if (pattern)
        {
            check_text_child_pattern(pattern, FALSE);
            IUIAutomationTextChildPattern_Release(pattern);
        }
        IUIAutomationElement_Release(cached);
    }
    IUIAutomationCacheRequest_Release(request);
}

static void test_text_child_live(IUIAutomation *uia, IUIAutomationElement *child)
{
    IUIAutomationTextChildPattern *pattern = NULL;
    IUIAutomationElement *container = NULL;
    IUIAutomationTextRange *range = NULL;
    HRESULT hr;

    hr = IUIAutomationElement_GetCurrentPatternAs(child, UIA_TextChildPatternId,
            &IID_IUIAutomationTextChildPattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting TextChild returned %#lx, %p.\n", hr, pattern);
    if (pattern)
    {
        check_text_child_pattern(pattern, TRUE);

        text_child_status = E_ACCESSDENIED;
        hr = IUIAutomationTextChildPattern_get_TextContainer(pattern, &container);
        ok(hr == E_ACCESSDENIED && !container, "TextContainer provider failure returned %#lx, %p.\n", hr, container);
        if (container)
            IUIAutomationElement_Release(container);
        hr = IUIAutomationTextChildPattern_get_TextRange(pattern, &range);
        ok(hr == E_ACCESSDENIED && !range, "TextRange provider failure returned %#lx, %p.\n", hr, range);
        if (range)
            IUIAutomationTextRange_Release(range);

        text_child_status = S_FALSE;
        container = NULL;
        hr = IUIAutomationTextChildPattern_get_TextContainer(pattern, &container);
        ok(hr == S_OK && !container, "Empty TextContainer returned %#lx, %p.\n", hr, container);
        if (container)
            IUIAutomationElement_Release(container);
        range = NULL;
        hr = IUIAutomationTextChildPattern_get_TextRange(pattern, &range);
        ok(hr == S_OK && !range, "Empty TextRange returned %#lx, %p.\n", hr, range);
        if (range)
            IUIAutomationTextRange_Release(range);
        text_child_status = S_OK;
        IUIAutomationTextChildPattern_Release(pattern);
    }

    test_text_child_cache(uia, child, AutomationElementMode_Full);
    test_text_child_cache(uia, child, AutomationElementMode_None);
}

static void test_text_child_window(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *root = NULL, *child = NULL;
    IUIAutomationCondition *condition = NULL;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    show_native_text = show_text_child = TRUE;
    native_text_status = text_child_status = S_OK;
    native_text_range_refs = 1;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting the text root returned %#lx, %p.\n", hr, root);
    if (root)
    {
        hr = IUIAutomation_CreateTrueCondition(uia, &condition);
        ok(hr == S_OK && condition, "Creating a child condition returned %#lx, %p.\n", hr, condition);
        if (condition)
        {
            hr = IUIAutomationElement_FindFirst(root, TreeScope_Children, condition, &child);
            ok(hr == S_OK && child, "Getting the first text child returned %#lx, %p.\n", hr, child);
            if (child)
            {
                test_text_child_live(uia, child);
                IUIAutomationElement_Release(child);
            }
            IUIAutomationCondition_Release(condition);
        }
        IUIAutomationElement_Release(root);
    }
    ok(native_text_range_refs == 1, "Text range references after release: %ld.\n", native_text_range_refs);
    show_native_text = show_text_child = FALSE;
}

START_TEST(TextChildPattern)
{
    WNDCLASSW wc = {0};
    IUIAutomation *uia = NULL;
    HWND hwnd;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "Initializing COM returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation returned %#lx, %p.\n", hr, uia);
    if (uia)
    {
        wc.lpfnWndProc = TestWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"TextChildPatternTest";
        RegisterClassW(&wc);
        hwnd = CreateWindowW(wc.lpszClassName, L"Text child", WS_POPUP, 40, 40, 120, 100, NULL, NULL,
                wc.hInstance, NULL);
        ok(!!hwnd, "Creating a text provider window failed.\n");
        if (hwnd)
        {
            test_text_child_window(uia, hwnd);
            DestroyWindow(hwnd);
        }
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        IUIAutomation_Release(uia);
    }
    CoUninitialize();
}

static void check_com_text_pattern_range(HRESULT hr, IUIAutomationTextRange *range, const WCHAR *expected)
{
    BSTR value = NULL;

    ok(hr == S_OK && range, "Obtaining a text range returned %#lx, %p.\n", hr, range);
    if (range)
    {
        hr = IUIAutomationTextRange_GetText(range, -1, &value);
        ok(hr == S_OK && value && !lstrcmpW(value, expected), "Text range returned %#lx, %s, expected %s.\n",
                hr, wine_dbgstr_w(value), wine_dbgstr_w(expected));
        SysFreeString(value);
        IUIAutomationTextRange_Release(range);
    }
}

static void check_com_text_pattern_array(HRESULT hr, IUIAutomationTextRangeArray *ranges, BOOL visible)
{
    static const WCHAR *const expected[] = {L"Native text", L"Second text"};
    IUIAutomationTextRange *items[ARRAY_SIZE(expected)] = {NULL};
    HRESULT item_status[ARRAY_SIZE(expected)];
    IUIAutomationTextRange *invalid = NULL;
    int count = -1;
    unsigned int i;

    ok(hr == S_OK && ranges, "Obtaining text ranges returned %#lx, %p.\n", hr, ranges);
    if (!ranges)
        return;
    hr = IUIAutomationTextRangeArray_get_Length(ranges, &count);
    ok(hr == S_OK && count == (int)ARRAY_SIZE(expected), "Text range count returned %#lx, %d.\n", hr, count);
    for (i = 0; i < ARRAY_SIZE(expected); ++i)
        item_status[i] = IUIAutomationTextRangeArray_GetElement(ranges, i, &items[i]);
    hr = IUIAutomationTextRangeArray_GetElement(ranges, -1, &invalid);
    ok(hr == E_INVALIDARG && !invalid, "A negative text range index returned %#lx, %p.\n", hr, invalid);
    if (invalid)
        IUIAutomationTextRange_Release(invalid);
    invalid = NULL;
    hr = IUIAutomationTextRangeArray_GetElement(ranges, ARRAY_SIZE(expected), &invalid);
    ok(hr == E_INVALIDARG && !invalid, "A text range index past the end returned %#lx, %p.\n", hr, invalid);
    if (invalid)
        IUIAutomationTextRange_Release(invalid);
    IUIAutomationTextRangeArray_Release(ranges);
    for (i = 0; i < ARRAY_SIZE(expected); ++i)
        check_com_text_pattern_range(item_status[i], items[i], expected[visible ? ARRAY_SIZE(expected) - 1 - i : i]);
}

static void test_com_text_pattern_methods(IUIAutomationTextPattern *pattern, IUIAutomationElement *child)
{
    const POINT point = {6, 22};
    enum SupportedTextSelection supported = SupportedTextSelection_None;
    IUIAutomationTextRange *range = NULL;
    IUIAutomationTextRangeArray *ranges = NULL;
    HRESULT hr;

    hr = IUIAutomationTextPattern_get_SupportedTextSelection(pattern, &supported);
    ok(hr == S_OK && supported == SupportedTextSelection_Multiple,
            "Supported text selection returned %#lx, %d.\n", hr, supported);
    hr = IUIAutomationTextPattern_get_DocumentRange(pattern, &range);
    check_com_text_pattern_range(hr, range, L"Native text");
    range = NULL;
    hr = IUIAutomationTextPattern_RangeFromPoint(pattern, point, &range);
    ok(native_text_point.x == point.x && native_text_point.y == point.y,
            "The provider received point %.2f, %.2f.\n", native_text_point.x, native_text_point.y);
    check_com_text_pattern_range(hr, range, L"Second text");
    range = NULL;
    hr = IUIAutomationTextPattern_RangeFromChild(pattern, child, &range);
    ok(native_text_child_seen, "The provider did not receive the child element.\n");
    check_com_text_pattern_range(hr, range, L"Second text");

    hr = IUIAutomationTextPattern_GetSelection(pattern, &ranges);
    check_com_text_pattern_array(hr, ranges, FALSE);
    ranges = NULL;
    hr = IUIAutomationTextPattern_GetVisibleRanges(pattern, &ranges);
    check_com_text_pattern_array(hr, ranges, TRUE);

    native_text_empty_arrays = TRUE;
    ranges = NULL;
    hr = IUIAutomationTextPattern_GetSelection(pattern, &ranges);
    ok(hr == E_INVALIDARG && !ranges, "A missing provider selection array returned %#lx, %p.\n", hr, ranges);
    if (ranges)
        IUIAutomationTextRangeArray_Release(ranges);
    native_text_empty_arrays = FALSE;

    native_text_status = E_ACCESSDENIED;
    range = NULL;
    hr = IUIAutomationTextPattern_get_DocumentRange(pattern, &range);
    ok(hr == E_ACCESSDENIED && !range, "A failing document provider returned %#lx, %p.\n", hr, range);
    if (range)
        IUIAutomationTextRange_Release(range);
    ranges = NULL;
    hr = IUIAutomationTextPattern_GetVisibleRanges(pattern, &ranges);
    ok(hr == E_ACCESSDENIED && !ranges, "A failing visible range provider returned %#lx, %p.\n", hr, ranges);
    if (ranges)
        IUIAutomationTextRangeArray_Release(ranges);
    native_text_status = S_OK;
}

static void test_com_text_pattern_cache(IUIAutomation *uia, IUIAutomationElement *root, enum AutomationElementMode mode)
{
    IUIAutomationTextPattern *pattern = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationElement *cached = NULL;
    IUIAutomationTextRange *range = NULL;
    HRESULT hr;

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating a text pattern cache request returned %#lx, %p.\n", hr, request);
    if (!request)
        return;
    hr = IUIAutomationCacheRequest_put_AutomationElementMode(request, mode);
    ok(hr == S_OK, "Setting text pattern cache mode %d returned %#lx.\n", mode, hr);
    hr = IUIAutomationCacheRequest_AddPattern(request, UIA_TextPatternId);
    ok(hr == S_OK, "Adding a Text pattern returned %#lx.\n", hr);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
    ok(hr == S_OK && cached, "Building a text pattern cache returned %#lx, %p.\n", hr, cached);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_TextPatternId,
                &IID_IUIAutomationTextPattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Cached Text pattern in mode %d returned %#lx, %p.\n", mode, hr, pattern);
        if (pattern)
        {
            hr = IUIAutomationTextPattern_get_DocumentRange(pattern, &range);
            check_com_text_pattern_range(hr, range, L"Native text");
            IUIAutomationTextPattern_Release(pattern);
        }
        IUIAutomationElement_Release(cached);
    }
    IUIAutomationCacheRequest_Release(request);
}

static void test_com_text_pattern(IUIAutomation *uia, IUIAutomationElement *root)
{
    IUIAutomationElement *child = NULL;
    IUIAutomationCondition *condition = NULL;
    IUIAutomationTextPattern *pattern = NULL;
    HRESULT hr;

    hr = IUIAutomation_CreateTrueCondition(uia, &condition);
    ok(hr == S_OK && condition, "Creating a child condition returned %#lx, %p.\n", hr, condition);
    if (!condition)
        return;
    hr = IUIAutomationElement_FindFirst(root, TreeScope_Children, condition, &child);
    ok(hr == S_OK && child, "Finding the text pattern child returned %#lx, %p.\n", hr, child);
    IUIAutomationCondition_Release(condition);
    if (!child)
        return;

    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_TextPatternId,
            &IID_IUIAutomationTextPattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Obtaining a live Text pattern returned %#lx, %p.\n", hr, pattern);
    if (pattern)
    {
        test_com_text_pattern_methods(pattern, child);
        IUIAutomationTextPattern_Release(pattern);
    }
    IUIAutomationElement_Release(child);

    test_com_text_pattern_cache(uia, root, AutomationElementMode_Full);
    test_com_text_pattern_cache(uia, root, AutomationElementMode_None);
}

START_TEST(TextPatternNavigation)
{
    WNDCLASSW wc = {0};
    IUIAutomation *uia = NULL;
    IUIAutomationElement *root = NULL;
    HWND hwnd;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "Initializing COM returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation returned %#lx, %p.\n", hr, uia);
    if (uia)
    {
        wc.lpfnWndProc = TestWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"TextPatternNavigationTest";
        RegisterClassW(&wc);
        hwnd = CreateWindowW(wc.lpszClassName, L"Text pattern", WS_POPUP, 40, 40, 120, 100, NULL, NULL,
                wc.hInstance, NULL);
        ok(!!hwnd, "Creating the text pattern window failed.\n");
        if (hwnd)
        {
            set_tree(hwnd, TRUE);
            show_native_text = TRUE;
            native_text_status = S_OK;
            native_text_selection = SupportedTextSelection_Multiple;
            native_text_range_refs = 1;
            hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
            ok(hr == S_OK && root, "Getting the text pattern root returned %#lx, %p.\n", hr, root);
            if (root)
            {
                test_com_text_pattern(uia, root);
                IUIAutomationElement_Release(root);
            }
            ok(native_text_range_refs == 1, "Text range references after release: %ld.\n", native_text_range_refs);
            show_native_text = FALSE;
            DestroyWindow(hwnd);
        }
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        IUIAutomation_Release(uia);
    }
    CoUninitialize();
}

static void check_text_pattern2_methods(IUIAutomationTextPattern2 *pattern, IUIAutomationElement *annotation)
{
    IUIAutomationTextRange *range = NULL;
    BOOL active;
    HRESULT hr;
    int i;

    hr = IUIAutomationTextPattern2_get_DocumentRange(pattern, &range);
    check_com_text_pattern_range(hr, range, L"Native text");
    range = NULL;
    native_text_annotation_seen = FALSE;
    hr = IUIAutomationTextPattern2_RangeFromAnnotation(pattern, annotation, &range);
    ok(native_text_annotation_seen, "The provider did not receive the annotation element.\n");
    check_com_text_pattern_range(hr, range, L"Second text");

    for (i = 0; i < 2; ++i)
    {
        active = !i;
        native_caret_active = i;
        range = NULL;
        hr = IUIAutomationTextPattern2_GetCaretRange(pattern, &active, &range);
        ok(hr == S_OK && active == i, "Caret activity returned %#lx and %d, expected %d.\n", hr, active, i);
        check_com_text_pattern_range(hr, range, L"");
    }

    native_text_status = E_ACCESSDENIED;
    range = NULL;
    active = FALSE;
    hr = IUIAutomationTextPattern2_GetCaretRange(pattern, &active, &range);
    ok(hr == E_ACCESSDENIED && active && !range,
            "A failing caret provider returned %#lx, activity %d and range %p.\n", hr, active, range);
    if (range)
        IUIAutomationTextRange_Release(range);
    range = NULL;
    hr = IUIAutomationTextPattern2_RangeFromAnnotation(pattern, annotation, &range);
    ok(hr == E_ACCESSDENIED && !range, "A failing annotation provider returned %#lx and range %p.\n", hr, range);
    if (range)
        IUIAutomationTextRange_Release(range);
    native_text_status = S_OK;

    range = NULL;
    hr = IUIAutomationTextPattern2_RangeFromAnnotation(pattern, NULL, &range);
    ok(hr == E_POINTER && !range, "A null annotation returned %#lx and range %p.\n", hr, range);
    if (range)
        IUIAutomationTextRange_Release(range);
}

static void test_text_pattern2_cache(IUIAutomation *uia, IUIAutomationElement *document,
        enum AutomationElementMode mode)
{
    IUIAutomationTextPattern2 *pattern = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationElement *cached = NULL;
    IUIAutomationTextRange *range = NULL;
    BOOL active = FALSE;
    HRESULT hr;

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating a TextPattern2 request returned %#lx, %p.\n", hr, request);
    if (!request)
        return;
    hr = IUIAutomationCacheRequest_put_AutomationElementMode(request, mode);
    ok(hr == S_OK, "Setting TextPattern2 request mode %d returned %#lx.\n", mode, hr);
    hr = IUIAutomationCacheRequest_AddPattern(request, UIA_TextPattern2Id);
    ok(hr == S_OK, "Adding TextPattern2 to a request returned %#lx.\n", hr);
    hr = IUIAutomationElement_BuildUpdatedCache(document, request, &cached);
    ok(hr == S_OK && cached, "Building a TextPattern2 cache returned %#lx, %p.\n", hr, cached);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_TextPattern2Id,
                &IID_IUIAutomationTextPattern2, (void **)&pattern);
        ok(hr == S_OK && pattern, "Cached TextPattern2 in mode %d returned %#lx, %p.\n", mode, hr, pattern);
        if (pattern)
        {
            native_caret_active = TRUE;
            hr = IUIAutomationTextPattern2_GetCaretRange(pattern, &active, &range);
            ok(hr == S_OK && active, "Cached caret activity returned %#lx and %d.\n", hr, active);
            check_com_text_pattern_range(hr, range, L"");
            IUIAutomationTextPattern2_Release(pattern);
        }
        IUIAutomationElement_Release(cached);
    }
    IUIAutomationCacheRequest_Release(request);
}

static void test_text_pattern2(IUIAutomation *uia, IUIAutomationElement *document, IUIAutomationElement *annotation)
{
    IUIAutomationTextPattern2 *pattern = NULL, *alias = NULL;
    IUIAutomationTextPattern *base = NULL;
    IUIAutomationTextRange *range = NULL;
    HRESULT hr;

    hr = IUIAutomationElement_GetCurrentPatternAs(document, UIA_TextPattern2Id,
            &IID_IUIAutomationTextPattern2, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting live TextPattern2 returned %#lx, %p.\n", hr, pattern);
    if (pattern)
    {
        check_text_pattern2_methods(pattern, annotation);
        hr = IUIAutomationTextPattern2_QueryInterface(pattern, &IID_IUIAutomationTextPattern, (void **)&base);
        ok(hr == S_OK && base, "Querying the inherited Text pattern returned %#lx, %p.\n", hr, base);
        if (base)
        {
            hr = IUIAutomationTextPattern_get_DocumentRange(base, &range);
            check_com_text_pattern_range(hr, range, L"Native text");
            IUIAutomationTextPattern_Release(base);
        }
        IUIAutomationTextPattern2_Release(pattern);
    }

    hr = IUIAutomationElement_GetCurrentPatternAs(document, UIA_TextPatternId,
            &IID_IUIAutomationTextPattern2, (void **)&alias);
    ok(hr == E_NOINTERFACE && !alias, "TextPattern2 requested through Text returned %#lx, %p.\n", hr, alias);
    if (alias)
        IUIAutomationTextPattern2_Release(alias);

    test_text_pattern2_cache(uia, document, AutomationElementMode_Full);
    test_text_pattern2_cache(uia, document, AutomationElementMode_None);
}

static void test_text_pattern2_window(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationElement *root = NULL, *document = NULL, *annotation = NULL;
    IUIAutomationCondition *condition = NULL;
    IUIAutomationElementArray *children = NULL;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    show_native_text2 = TRUE;
    native_text_status = S_OK;
    native_text_range_refs = 1;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting the TextPattern2 fixture root returned %#lx, %p.\n", hr, root);
    if (root)
    {
        hr = IUIAutomation_CreateTrueCondition(uia, &condition);
        ok(hr == S_OK && condition, "Creating the TextPattern2 fixture condition returned %#lx, %p.\n", hr, condition);
        if (condition)
        {
            hr = IUIAutomationElement_FindAll(root, TreeScope_Children, condition, &children);
            ok(hr == S_OK && children, "Getting document and annotation elements returned %#lx, %p.\n", hr, children);
            if (children)
            {
                hr = IUIAutomationElementArray_GetElement(children, 0, &document);
                ok(hr == S_OK && document, "Getting the document element returned %#lx, %p.\n", hr, document);
                hr = IUIAutomationElementArray_GetElement(children, 1, &annotation);
                ok(hr == S_OK && annotation, "Getting the annotation element returned %#lx, %p.\n", hr, annotation);
                if (document && annotation)
                    test_text_pattern2(uia, document, annotation);
                if (annotation)
                    IUIAutomationElement_Release(annotation);
                if (document)
                    IUIAutomationElement_Release(document);
                IUIAutomationElementArray_Release(children);
            }
            IUIAutomationCondition_Release(condition);
        }
        IUIAutomationElement_Release(root);
    }
    ok(native_text_range_refs == 1, "Text range references after release: %ld.\n", native_text_range_refs);
    show_native_text2 = FALSE;
}

START_TEST(TextPatternCaret)
{
    WNDCLASSW wc = {0};
    IUIAutomation *uia = NULL;
    HWND hwnd;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "Initializing COM returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation returned %#lx, %p.\n", hr, uia);
    if (uia)
    {
        wc.lpfnWndProc = TestWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"TextPatternCaretTest";
        RegisterClassW(&wc);
        hwnd = CreateWindowW(wc.lpszClassName, L"Text carets", WS_POPUP, 40, 40, 120, 100, NULL, NULL,
                wc.hInstance, NULL);
        ok(!!hwnd, "Creating the TextPattern2 window failed.\n");
        if (hwnd)
        {
            test_text_pattern2_window(uia, hwnd);
            DestroyWindow(hwnd);
        }
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        IUIAutomation_Release(uia);
    }
    CoUninitialize();
}

static void check_remote_text_pattern(IUIAutomationElement *root)
{
    IUIAutomationTextPattern *pattern = NULL;
    IUIAutomationTextRange *range = NULL;
    HRESULT hr;

    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_TextPatternId,
            &IID_IUIAutomationTextPattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting Text from a separate process returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        return;
    hr = IUIAutomationTextPattern_get_DocumentRange(pattern, &range);
    check_com_text_pattern_range(hr, range, L"Native text");
    IUIAutomationTextPattern_Release(pattern);
}

static void check_remote_text_child(IUIAutomationElement *document)
{
    IUIAutomationTextChildPattern *pattern = NULL;
    HRESULT hr;

    hr = IUIAutomationElement_GetCurrentPatternAs(document, UIA_TextChildPatternId,
            &IID_IUIAutomationTextChildPattern, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting TextChild from a separate process returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        return;
    check_text_child_pattern(pattern, FALSE);
    IUIAutomationTextChildPattern_Release(pattern);
}

static void check_remote_text_pattern2(IUIAutomationElement *document, IUIAutomationElement *annotation)
{
    IUIAutomationTextPattern2 *pattern = NULL;
    IUIAutomationTextRange *range = NULL;
    BOOL active = FALSE;
    HRESULT hr;

    hr = IUIAutomationElement_GetCurrentPatternAs(document, UIA_TextPattern2Id,
            &IID_IUIAutomationTextPattern2, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting TextPattern2 from a separate process returned %#lx, %p.\n", hr, pattern);
    if (!pattern)
        return;
    hr = IUIAutomationTextPattern2_GetCaretRange(pattern, &active, &range);
    ok(hr == S_OK && active, "Getting caret activity from a separate process returned %#lx, %d.\n", hr, active);
    check_com_text_pattern_range(hr, range, L"");
    range = NULL;
    hr = IUIAutomationTextPattern2_RangeFromAnnotation(pattern, annotation, &range);
    check_com_text_pattern_range(hr, range, L"Second text");
    IUIAutomationTextPattern2_Release(pattern);
}

static void check_remote_text_children(IUIAutomation *uia, IUIAutomationElement *root)
{
    IUIAutomationCondition *condition = NULL;
    IUIAutomationElementArray *children = NULL;
    IUIAutomationElement *document = NULL, *annotation = NULL;
    HRESULT hr;

    hr = IUIAutomation_CreateTrueCondition(uia, &condition);
    ok(hr == S_OK && condition, "Creating the child condition returned %#lx, %p.\n", hr, condition);
    if (!condition)
        return;

    hr = IUIAutomationElement_FindAll(root, TreeScope_Children, condition, &children);
    ok(hr == S_OK && children, "Finding text children in a separate process returned %#lx, %p.\n", hr, children);
    IUIAutomationCondition_Release(condition);
    if (!children)
        return;

    hr = IUIAutomationElementArray_GetElement(children, 0, &document);
    ok(hr == S_OK && document, "Getting the remote document returned %#lx, %p.\n", hr, document);
    hr = IUIAutomationElementArray_GetElement(children, 1, &annotation);
    ok(hr == S_OK && annotation, "Getting the remote annotation returned %#lx, %p.\n", hr, annotation);
    if (document)
    {
        check_remote_text_child(document);
        if (annotation)
            check_remote_text_pattern2(document, annotation);
        IUIAutomationElement_Release(document);
    }
    if (annotation)
        IUIAutomationElement_Release(annotation);
    IUIAutomationElementArray_Release(children);
}

static void run_remote_text_client(HWND server)
{
    IUIAutomation *uia = NULL;
    IUIAutomationElement *root = NULL;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "Initializing COM in the client returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation in the client returned %#lx, %p.\n", hr, uia);
    if (uia)
    {
        hr = IUIAutomation_ElementFromHandle(uia, server, &root);
        ok(hr == S_OK && root, "Getting the remote root returned %#lx, %p.\n", hr, root);
        if (root)
        {
            check_remote_text_pattern(root);
            check_remote_text_children(uia, root);
            IUIAutomationElement_Release(root);
        }
        IUIAutomation_Release(uia);
    }
    CoUninitialize();
}

static void run_uia_test_client(HWND hwnd, const WCHAR *selector)
{
    STARTUPINFOW startup = {sizeof(startup)};
    PROCESS_INFORMATION process;
    WCHAR exe[MAX_PATH], command[MAX_PATH + 80];
    DWORD length, result, exit_code;
    ULONGLONG deadline;
    MSG msg;
    BOOL started;

    length = GetModuleFileNameW(NULL, exe, ARRAY_SIZE(exe));
    ok(length && length < ARRAY_SIZE(exe), "Getting the test path failed with %lu.\n", GetLastError());
    if (!length || length >= ARRAY_SIZE(exe))
        return;

    _snwprintf(command, ARRAY_SIZE(command), L"\"%ls\" %ls client %p", exe, selector, (void *)hwnd);
    started = CreateProcessW(NULL, command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &process);
    ok(started, "Starting the separate UI Automation client failed with %lu.\n", GetLastError());
    if (started)
    {
        CloseHandle(process.hThread);
        deadline = GetTickCount64() + 30000;
        do
        {
            result = MsgWaitForMultipleObjects(1, &process.hProcess, FALSE, 100, QS_ALLINPUT);
            if (result == WAIT_OBJECT_0 || result == WAIT_FAILED)
                break;
            while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
            {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        while (GetTickCount64() < deadline);
        ok(result == WAIT_OBJECT_0, "Waiting for the separate client returned %#lx.\n", result);
        if (result == WAIT_OBJECT_0)
        {
            exit_code = 0xffffffff;
            GetExitCodeProcess(process.hProcess, &exit_code);
            ok(!exit_code, "The separate UI Automation client exited with %#lx.\n", exit_code);
        }
        else
        {
            TerminateProcess(process.hProcess, 1);
            WaitForSingleObject(process.hProcess, 5000);
        }
        CloseHandle(process.hProcess);
    }
}

static void run_remote_text_server(HWND hwnd)
{
    set_tree(hwnd, TRUE);
    show_native_text = show_native_text2 = show_text_child = TRUE;
    native_text_status = text_child_status = S_OK;
    native_text_range_refs = 1;
    native_caret_active = TRUE;
    run_uia_test_client(hwnd, L"TextPatternsRemote");
    show_native_text = show_native_text2 = show_text_child = FALSE;
}

START_TEST(TextPatternsRemote)
{
    WNDCLASSW wc = {0};
    char **args;
    HWND hwnd;
    HRESULT hr;

    if (winetest_get_mainargs(&args) >= 4 && !strcmp(args[2], "client"))
    {
        run_remote_text_client((HWND)(UINT_PTR)strtoull(args[3], NULL, 16));
        return;
    }

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "Initializing COM in the provider returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    wc.lpfnWndProc = TestWndProc;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"TextPatternsRemoteTest";
    RegisterClassW(&wc);
    hwnd = CreateWindowW(wc.lpszClassName, L"Remote text", WS_POPUP | WS_VISIBLE, 40, 40, 120, 100, NULL, NULL,
            wc.hInstance, NULL);
    ok(!!hwnd, "Creating the provider window failed with %lu.\n", GetLastError());
    if (hwnd)
    {
        run_remote_text_server(hwnd);
        DestroyWindow(hwnd);
    }
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    CoUninitialize();
}

static void check_text_edit_ranges(IUIAutomationTextEditPattern *pattern)
{
    IUIAutomationTextRange *range = NULL;
    HRESULT hr;

    hr = IUIAutomationTextEditPattern_GetActiveComposition(pattern, &range);
    check_com_text_pattern_range(hr, range, L"Native text");
    range = NULL;
    hr = IUIAutomationTextEditPattern_GetConversionTarget(pattern, &range);
    check_com_text_pattern_range(hr, range, L"Second text");
}

static void test_text_edit_cache(IUIAutomation *uia, IUIAutomationElement *root, enum AutomationElementMode mode)
{
    IUIAutomationTextEditPattern *pattern = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationElement *cached = NULL;
    HRESULT hr;

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating a TextEdit request returned %#lx, %p.\n", hr, request);
    if (!request)
        return;
    hr = IUIAutomationCacheRequest_put_AutomationElementMode(request, mode);
    ok(hr == S_OK, "Setting TextEdit request mode %d returned %#lx.\n", mode, hr);
    hr = IUIAutomationCacheRequest_AddPattern(request, UIA_TextEditPatternId);
    ok(hr == S_OK, "Adding TextEdit to a request returned %#lx.\n", hr);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
    ok(hr == S_OK && cached, "Building a TextEdit cache returned %#lx, %p.\n", hr, cached);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_TextEditPatternId,
                &IID_IUIAutomationTextEditPattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Cached TextEdit in mode %d returned %#lx, %p.\n", mode, hr, pattern);
        if (pattern)
        {
            check_text_edit_ranges(pattern);
            IUIAutomationTextEditPattern_Release(pattern);
        }
        IUIAutomationElement_Release(cached);
    }
    IUIAutomationCacheRequest_Release(request);
}

static void check_text_edit_current(IUIAutomationTextEditPattern *pattern)
{
    static const HRESULT results[] = {S_OK, S_FALSE, E_ACCESSDENIED};
    IUIAutomationTextPattern *base = NULL;
    IUIAutomationTextPattern2 *text2 = NULL;
    IUnknown *from_edit = NULL, *from_base = NULL;
    IUIAutomationTextRange *range = NULL;
    unsigned int i;
    HRESULT hr;

    check_text_edit_ranges(pattern);
    hr = IUIAutomationTextEditPattern_QueryInterface(pattern, &IID_IUIAutomationTextPattern, (void **)&base);
    ok(hr == S_OK && base, "Querying the inherited Text pattern returned %#lx, %p.\n", hr, base);
    if (base)
    {
        hr = IUIAutomationTextPattern_get_DocumentRange(base, &range);
        check_com_text_pattern_range(hr, range, L"Native text");
        hr = IUIAutomationTextEditPattern_QueryInterface(pattern, &IID_IUnknown, (void **)&from_edit);
        ok(hr == S_OK && from_edit, "Querying TextEdit identity returned %#lx, %p.\n", hr, from_edit);
        hr = IUIAutomationTextPattern_QueryInterface(base, &IID_IUnknown, (void **)&from_base);
        ok(hr == S_OK && from_base == from_edit, "Querying Text identity returned %#lx, %p, expected %p.\n",
                hr, from_base, from_edit);
        if (from_base)
            IUnknown_Release(from_base);
        if (from_edit)
            IUnknown_Release(from_edit);
        IUIAutomationTextPattern_Release(base);
    }
    hr = IUIAutomationTextEditPattern_QueryInterface(pattern, &IID_IUIAutomationTextPattern2, (void **)&text2);
    ok(hr == E_NOINTERFACE && !text2, "Querying TextPattern2 from TextEdit returned %#lx, %p.\n", hr, text2);
    if (text2)
        IUIAutomationTextPattern2_Release(text2);

    text_edit_status = S_FALSE;
    check_text_edit_ranges(pattern);
    text_edit_has_ranges = FALSE;
    for (i = 0; i < ARRAY_SIZE(results); ++i)
    {
        HRESULT expected = SUCCEEDED(results[i]) ? S_OK : results[i];

        text_edit_status = results[i];
        range = NULL;
        hr = IUIAutomationTextEditPattern_GetActiveComposition(pattern, &range);
        ok(hr == expected && !range, "An empty composition returned %#lx, %p, expected %#lx.\n",
                hr, range, expected);
        if (range)
            IUIAutomationTextRange_Release(range);
        range = NULL;
        hr = IUIAutomationTextEditPattern_GetConversionTarget(pattern, &range);
        ok(hr == expected && !range, "An empty conversion target returned %#lx, %p, expected %#lx.\n",
                hr, range, expected);
        if (range)
            IUIAutomationTextRange_Release(range);
    }
    text_edit_status = S_OK;
    text_edit_has_ranges = TRUE;

    hr = IUIAutomationTextEditPattern_GetActiveComposition(pattern, NULL);
    ok(hr == E_POINTER, "A null composition output returned %#lx.\n", hr);
    hr = IUIAutomationTextEditPattern_GetConversionTarget(pattern, NULL);
    ok(hr == E_POINTER, "A null conversion output returned %#lx.\n", hr);
}

static void test_text_edit_window(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationTextEditPattern *pattern = NULL;
    IUIAutomationElement *root = NULL;
    HRESULT hr;
    VARIANT value;

    set_tree(hwnd, TRUE);
    show_text_edit = TRUE;
    text_edit_has_ranges = TRUE;
    text_edit_status = native_text_status = S_OK;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting the TextEdit fixture root returned %#lx, %p.\n", hr, root);
    if (root)
    {
        VariantInit(&value);
        hr = IUIAutomationElement_GetCurrentPropertyValue(root, UIA_IsTextEditPatternAvailablePropertyId, &value);
        ok(hr == S_OK && V_VT(&value) == VT_BOOL && V_BOOL(&value) == VARIANT_TRUE,
                "The TextEdit availability property returned %#lx, type %d.\n", hr, V_VT(&value));
        VariantClear(&value);
        hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_TextEditPatternId,
                &IID_IUIAutomationTextEditPattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Getting current TextEdit returned %#lx, %p.\n", hr, pattern);
        if (pattern)
        {
            check_text_edit_current(pattern);
            IUIAutomationTextEditPattern_Release(pattern);
        }
        test_text_edit_cache(uia, root, AutomationElementMode_Full);
        test_text_edit_cache(uia, root, AutomationElementMode_None);
        IUIAutomationElement_Release(root);
    }
    show_text_edit = FALSE;
}

START_TEST(TextEditPattern)
{
    WNDCLASSW wc = {0};
    IUIAutomation *uia = NULL;
    HWND hwnd;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "Initializing COM returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation returned %#lx, %p.\n", hr, uia);
    if (uia)
    {
        wc.lpfnWndProc = TestWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"TextEditPatternTest";
        RegisterClassW(&wc);
        hwnd = CreateWindowW(wc.lpszClassName, L"Text edit", WS_POPUP, 40, 40, 120, 100, NULL, NULL,
                wc.hInstance, NULL);
        ok(!!hwnd, "Creating the TextEdit window failed.\n");
        if (hwnd)
        {
            test_text_edit_window(uia, hwnd);
            DestroyWindow(hwnd);
        }
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        IUIAutomation_Release(uia);
    }
    CoUninitialize();
}

static void check_selection_container_items(HRESULT hr, IUIAutomationElementArray *items, int expected)
{
    static const WCHAR *const names[] = {L"Child1", L"Child2"};
    IUIAutomationElement *item = NULL;
    BSTR name = NULL;
    int count = -1, i;

    ok(hr == S_OK && items, "Getting the element selection returned %#lx, %p.\n", hr, items);
    if (!items)
        return;
    hr = IUIAutomationElementArray_get_Length(items, &count);
    ok(hr == S_OK && count == expected, "The selection length returned %#lx, %d, expected %d.\n",
            hr, count, expected);
    for (i = 0; i < expected && i < count; ++i)
    {
        hr = IUIAutomationElementArray_GetElement(items, i, &item);
        ok(hr == S_OK && item, "Getting selected item %d returned %#lx, %p.\n", i, hr, item);
        if (item)
        {
            hr = IUIAutomationElement_get_CurrentName(item, &name);
            ok(hr == S_OK && name && !lstrcmpW(name, names[i]), "Selected item %d returned %#lx, %s.\n",
                    i, hr, wine_dbgstr_w(name));
            SysFreeString(name);
            IUIAutomationElement_Release(item);
            item = NULL;
            name = NULL;
        }
    }
    IUIAutomationElementArray_Release(items);
}

static void check_selection_container_cache(IUIAutomation *uia, IUIAutomationElement *root,
        enum AutomationElementMode mode)
{
    IUIAutomationSelectionPattern *pattern = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationElement *cached = NULL;
    IUIAutomationElementArray *items = NULL;
    BOOL value = -1;
    HRESULT hr;

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating a selection cache request returned %#lx, %p.\n", hr, request);
    if (!request)
        return;
    hr = IUIAutomationCacheRequest_put_AutomationElementMode(request, mode);
    ok(hr == S_OK, "Setting selection cache mode %u returned %#lx.\n", mode, hr);
    hr = IUIAutomationCacheRequest_AddPattern(request, UIA_SelectionPatternId);
    ok(hr == S_OK, "Adding the Selection pattern returned %#lx.\n", hr);
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_SelectionSelectionPropertyId);
    ok(hr == S_OK, "Adding the selected items property returned %#lx.\n", hr);
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_SelectionCanSelectMultiplePropertyId);
    ok(hr == S_OK, "Adding the multiple selection property returned %#lx.\n", hr);
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_SelectionIsSelectionRequiredPropertyId);
    ok(hr == S_OK, "Adding the required-selection property returned %#lx.\n", hr);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
    ok(hr == S_OK && cached, "Building Selection cache mode %u returned %#lx, %p.\n", mode, hr, cached);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_SelectionPatternId,
                &IID_IUIAutomationSelectionPattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Getting cached Selection mode %u returned %#lx, %p.\n", mode, hr, pattern);
        if (pattern)
        {
            selection_multiple = FALSE;
            selection_required = TRUE;
            selection_empty = TRUE;
            hr = IUIAutomationSelectionPattern_GetCachedSelection(pattern, &items);
            check_selection_container_items(hr, items, 2);
            hr = IUIAutomationSelectionPattern_get_CachedCanSelectMultiple(pattern, &value);
            ok(hr == S_OK && value == TRUE, "Cached multiple-selection state returned %#lx, %d.\n", hr, value);
            hr = IUIAutomationSelectionPattern_get_CachedIsSelectionRequired(pattern, &value);
            ok(hr == S_OK && value == FALSE, "Cached required-selection state returned %#lx, %d.\n", hr, value);
            items = NULL;
            hr = IUIAutomationSelectionPattern_GetCurrentSelection(pattern, &items);
            check_selection_container_items(hr, items, 0);
            value = -1;
            hr = IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(pattern, &value);
            ok(hr == S_OK && value == FALSE, "Current multiple-selection state on cached mode %u returned %#lx, %d.\n",
                    mode, hr, value);
            hr = IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(pattern, &value);
            ok(hr == S_OK && value == TRUE, "Current required-selection state on cached mode %u returned %#lx, %d.\n",
                    mode, hr, value);
            selection_multiple = TRUE;
            selection_required = selection_empty = FALSE;
            IUIAutomationSelectionPattern_Release(pattern);
        }
        IUIAutomationElement_Release(cached);
    }
    IUIAutomationCacheRequest_Release(request);
}

static void check_selection2_item(HRESULT hr, IUIAutomationElement **result, const WCHAR *expected)
{
    IUIAutomationElement *item = *result;
    BSTR name = NULL;

    *result = NULL;
    ok(hr == S_OK && !!item == !!expected, "Getting a selected item returned %#lx, %p, expected %s.\n",
            hr, item, wine_dbgstr_w(expected));
    if (!item)
        return;
    hr = IUIAutomationElement_get_CurrentName(item, &name);
    ok(hr == S_OK && name && expected && !lstrcmpW(name, expected),
            "The selected item name returned %#lx, %s, expected %s.\n",
            hr, wine_dbgstr_w(name), wine_dbgstr_w(expected));
    SysFreeString(name);
    IUIAutomationElement_Release(item);
}

static const PROPERTYID selection2_items[] =
{
    UIA_Selection2FirstSelectedItemPropertyId,
    UIA_Selection2LastSelectedItemPropertyId,
    UIA_Selection2CurrentSelectedItemPropertyId,
};

static void check_selection2_properties(IUIAutomationElement *root, BOOL has_items)
{
    static const WCHAR *const names[] = {L"Child1", L"Child2", L"Child1"};
    VARIANT property;
    unsigned int i;
    HRESULT hr;

    hr = IUIAutomationElement_GetCurrentPropertyValue(root, UIA_IsSelectionPattern2AvailablePropertyId, &property);
    ok(hr == S_OK && V_VT(&property) == VT_BOOL && V_BOOL(&property) == VARIANT_TRUE,
            "The Selection2 availability property returned %#lx, type %u.\n", hr, V_VT(&property));
    VariantClear(&property);

    for (i = 0; i < ARRAY_SIZE(selection2_items); ++i)
    {
        IUIAutomationElement *item = NULL;

        hr = IUIAutomationElement_GetCurrentPropertyValue(root, selection2_items[i], &property);
        ok(hr == S_OK && V_VT(&property) == VT_UNKNOWN && !!V_UNKNOWN(&property) == has_items,
                "Selection2 property %d returned %#lx, type %u.\n", selection2_items[i], hr, V_VT(&property));
        if (SUCCEEDED(hr) && V_VT(&property) == VT_UNKNOWN && V_UNKNOWN(&property))
        {
            hr = IUnknown_QueryInterface(V_UNKNOWN(&property), &IID_IUIAutomationElement, (void **)&item);
            check_selection2_item(hr, &item, names[i]);
        }
        VariantClear(&property);
    }

    hr = IUIAutomationElement_GetCurrentPropertyValue(root, UIA_Selection2ItemCountPropertyId, &property);
    ok(hr == S_OK && V_VT(&property) == VT_I4 && V_I4(&property) == (has_items ? 2 : 0),
            "The Selection2 item count property returned %#lx, type %u.\n", hr, V_VT(&property));
    VariantClear(&property);
}

static void check_selection2_cache(IUIAutomation *uia, IUIAutomationElement *root, enum AutomationElementMode mode)
{
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationSelectionPattern2 *pattern = NULL;
    IUIAutomationElement *cached = NULL, *item = NULL;
    unsigned int i;
    int count = -1;
    HRESULT hr;

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating a Selection2 request returned %#lx, %p.\n", hr, request);
    if (!request)
        return;
    hr = IUIAutomationCacheRequest_put_AutomationElementMode(request, mode);
    ok(hr == S_OK, "Setting Selection2 cache mode %u returned %#lx.\n", mode, hr);
    hr = IUIAutomationCacheRequest_AddPattern(request, UIA_SelectionPattern2Id);
    ok(hr == S_OK, "Adding Selection2 to the request returned %#lx.\n", hr);
    for (i = 0; i < ARRAY_SIZE(selection2_items); ++i)
    {
        hr = IUIAutomationCacheRequest_AddProperty(request, selection2_items[i]);
        ok(hr == S_OK, "Adding Selection2 property %d returned %#lx.\n", selection2_items[i], hr);
    }
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_Selection2ItemCountPropertyId);
    ok(hr == S_OK, "Adding the Selection2 item count returned %#lx.\n", hr);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
    IUIAutomationCacheRequest_Release(request);
    ok(hr == S_OK && cached, "Building Selection2 cache mode %u returned %#lx, %p.\n", mode, hr, cached);
    if (!cached)
        return;
    hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_SelectionPattern2Id,
            &IID_IUIAutomationSelectionPattern2, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting cached Selection2 mode %u returned %#lx, %p.\n", mode, hr, pattern);
    if (pattern)
    {
        selection_empty = TRUE;
        hr = IUIAutomationSelectionPattern2_get_CachedFirstSelectedItem(pattern, &item);
        check_selection2_item(hr, &item, L"Child1");
        hr = IUIAutomationSelectionPattern2_get_CachedLastSelectedItem(pattern, &item);
        check_selection2_item(hr, &item, L"Child2");
        hr = IUIAutomationSelectionPattern2_get_CachedCurrentSelectedItem(pattern, &item);
        check_selection2_item(hr, &item, L"Child1");
        hr = IUIAutomationSelectionPattern2_get_CachedItemCount(pattern, &count);
        ok(hr == S_OK && count == 2, "Cached Selection2 mode %u returned %#lx, %d items.\n", mode, hr, count);
        hr = IUIAutomationSelectionPattern2_get_CurrentFirstSelectedItem(pattern, &item);
        check_selection2_item(hr, &item, NULL);
        hr = IUIAutomationSelectionPattern2_get_CurrentItemCount(pattern, &count);
        ok(hr == S_OK && count == 0, "Current Selection2 from cache mode %u returned %#lx, %d items.\n",
                mode, hr, count);
        selection_empty = FALSE;
        IUIAutomationSelectionPattern2_Release(pattern);
    }
    IUIAutomationElement_Release(cached);
}

static void test_selection2_window(IUIAutomation *uia, IUIAutomationElement *root,
        IUIAutomationSelectionPattern *base)
{
    IUIAutomationSelectionPattern2 *pattern = NULL;
    IUIAutomationSelectionPattern *inherited = NULL;
    IUIAutomationElement *item = NULL;
    IUIAutomationElementArray *items = NULL;
    int count = -1;
    HRESULT hr;

    check_selection2_properties(root, TRUE);
    if (base)
    {
        hr = IUIAutomationSelectionPattern_QueryInterface(base, &IID_IUIAutomationSelectionPattern2, (void **)&pattern);
        ok(hr == E_NOINTERFACE && !pattern, "Querying Selection for Selection2 returned %#lx, %p.\n", hr, pattern);
        if (pattern)
            IUIAutomationSelectionPattern2_Release(pattern);
        pattern = NULL;
    }
    hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_SelectionPattern2Id,
            &IID_IUIAutomationSelectionPattern2, (void **)&pattern);
    ok(hr == S_OK && pattern, "Getting current Selection2 returned %#lx, %p.\n", hr, pattern);
    if (pattern)
    {
        hr = IUIAutomationSelectionPattern2_QueryInterface(pattern, &IID_IUIAutomationSelectionPattern,
                (void **)&inherited);
        ok(hr == S_OK && inherited == (void *)pattern,
                "Querying Selection2 for Selection returned %#lx, %p.\n", hr, inherited);
        if (inherited)
        {
            hr = IUIAutomationSelectionPattern_GetCurrentSelection(inherited, &items);
            check_selection_container_items(hr, items, 2);
            IUIAutomationSelectionPattern_Release(inherited);
        }
        hr = IUIAutomationSelectionPattern2_get_CurrentFirstSelectedItem(pattern, &item);
        check_selection2_item(hr, &item, L"Child1");
        hr = IUIAutomationSelectionPattern2_get_CurrentLastSelectedItem(pattern, &item);
        check_selection2_item(hr, &item, L"Child2");
        hr = IUIAutomationSelectionPattern2_get_CurrentCurrentSelectedItem(pattern, &item);
        check_selection2_item(hr, &item, L"Child1");
        hr = IUIAutomationSelectionPattern2_get_CurrentItemCount(pattern, &count);
        ok(hr == S_OK && count == 2, "The current Selection2 count returned %#lx, %d.\n", hr, count);

        selection_status = S_FALSE;
        selection2_current_last = TRUE;
        hr = IUIAutomationSelectionPattern2_get_CurrentCurrentSelectedItem(pattern, &item);
        check_selection2_item(hr, &item, L"Child2");
        hr = IUIAutomationSelectionPattern2_get_CurrentItemCount(pattern, &count);
        ok(hr == S_OK && count == 2, "Selection2 count after S_FALSE returned %#lx, %d.\n", hr, count);
        selection2_current_last = FALSE;

        selection_status = E_ACCESSDENIED;
        hr = IUIAutomationSelectionPattern2_get_CurrentFirstSelectedItem(pattern, &item);
        check_selection2_item(hr, &item, NULL);
        hr = IUIAutomationSelectionPattern2_get_CurrentItemCount(pattern, &count);
        ok(hr == S_OK && count == 0, "A failing Selection2 count provider returned %#lx, %d.\n", hr, count);
        check_selection2_properties(root, FALSE);
        selection_status = S_OK;

        hr = IUIAutomationSelectionPattern2_get_CachedLastSelectedItem(pattern, &item);
        ok(hr == E_INVALIDARG && !item, "The last selected item without a cache returned %#lx, %p.\n", hr, item);
        if (item)
            IUIAutomationElement_Release(item);
        count = -1;
        hr = IUIAutomationSelectionPattern2_get_CachedItemCount(pattern, &count);
        ok(hr == E_INVALIDARG && count == -1, "The item count without a cache returned %#lx, %d.\n", hr, count);
        hr = IUIAutomationSelectionPattern2_get_CurrentFirstSelectedItem(pattern, NULL);
        ok(hr == E_POINTER, "A null Selection2 element output returned %#lx.\n", hr);
        hr = IUIAutomationSelectionPattern2_get_CachedItemCount(pattern, NULL);
        ok(hr == E_POINTER, "A null Selection2 count output returned %#lx.\n", hr);
        IUIAutomationSelectionPattern2_Release(pattern);
    }
    check_selection2_cache(uia, root, AutomationElementMode_Full);
    check_selection2_cache(uia, root, AutomationElementMode_None);
}

static void test_selection_container(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationSelectionPattern *pattern = NULL;
    IUIAutomationElement *root = NULL;
    IUIAutomationElementArray *items = NULL;
    VARIANT property;
    BOOL value;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    show_selection_container = show_selection2 = selection_multiple = TRUE;
    selection_required = selection_empty = FALSE;
    selection_status = S_OK;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting the selection container returned %#lx, %p.\n", hr, root);
    if (root)
    {
        VariantInit(&property);
        hr = IUIAutomationElement_GetCurrentPropertyValue(root, UIA_SelectionSelectionPropertyId, &property);
        ok(hr == S_OK && V_VT(&property) == VT_UNKNOWN && V_UNKNOWN(&property),
                "Getting the selected-items property returned %#lx, type %u.\n", hr, V_VT(&property));
        if (SUCCEEDED(hr) && V_VT(&property) == VT_UNKNOWN && V_UNKNOWN(&property))
        {
            hr = IUnknown_QueryInterface(V_UNKNOWN(&property), &IID_IUIAutomationElementArray, (void **)&items);
            check_selection_container_items(hr, items, 2);
            items = NULL;
        }
        VariantClear(&property);
        hr = IUIAutomationElement_GetCurrentPropertyValue(root, UIA_SelectionCanSelectMultiplePropertyId, &property);
        ok(hr == S_OK && V_VT(&property) == VT_BOOL && V_BOOL(&property) == VARIANT_TRUE,
                "Getting the multiple-selection property returned %#lx, type %u.\n", hr, V_VT(&property));
        VariantClear(&property);
        hr = IUIAutomationElement_GetCurrentPropertyValue(root, UIA_SelectionIsSelectionRequiredPropertyId, &property);
        ok(hr == S_OK && V_VT(&property) == VT_BOOL && V_BOOL(&property) == VARIANT_FALSE,
                "Getting the required-selection property returned %#lx, type %u.\n", hr, V_VT(&property));
        VariantClear(&property);
        hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_SelectionPatternId,
                &IID_IUIAutomationSelectionPattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Getting current Selection returned %#lx, %p.\n", hr, pattern);
        if (pattern)
        {
            hr = IUIAutomationSelectionPattern_GetCurrentSelection(pattern, &items);
            check_selection_container_items(hr, items, 2);
            hr = IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(pattern, &value);
            ok(hr == S_OK && value == TRUE, "Current multiple-selection state returned %#lx, %d.\n", hr, value);
            hr = IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(pattern, &value);
            ok(hr == S_OK && value == FALSE, "Current required-selection state returned %#lx, %d.\n", hr, value);
            items = NULL;
            hr = IUIAutomationSelectionPattern_GetCachedSelection(pattern, &items);
            ok(hr == E_INVALIDARG && !items, "Cached selection without a request returned %#lx, %p.\n", hr, items);
            if (items)
                IUIAutomationElementArray_Release(items);
            value = -1;
            hr = IUIAutomationSelectionPattern_get_CachedCanSelectMultiple(pattern, &value);
            ok(hr == E_INVALIDARG && value == -1,
                    "Cached multiple-selection state without a request returned %#lx, %d.\n", hr, value);

            selection_empty = TRUE;
            items = NULL;
            hr = IUIAutomationSelectionPattern_GetCurrentSelection(pattern, &items);
            check_selection_container_items(hr, items, 0);
            selection_status = E_ACCESSDENIED;
            items = NULL;
            hr = IUIAutomationSelectionPattern_GetCurrentSelection(pattern, &items);
            check_selection_container_items(hr, items, 0);
            value = -1;
            hr = IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(pattern, &value);
            ok(hr == S_OK && value == FALSE, "A failing multiple-selection provider returned %#lx, %d.\n", hr, value);
            value = -1;
            hr = IUIAutomationSelectionPattern_get_CurrentIsSelectionRequired(pattern, &value);
            ok(hr == S_OK && value == FALSE, "A failing required-selection provider returned %#lx, %d.\n", hr, value);
            selection_status = S_OK;
            selection_empty = FALSE;
            hr = IUIAutomationSelectionPattern_GetCurrentSelection(pattern, NULL);
            ok(hr == E_POINTER, "A null selection output returned %#lx.\n", hr);
            hr = IUIAutomationSelectionPattern_get_CurrentCanSelectMultiple(pattern, NULL);
            ok(hr == E_POINTER, "A null multiple-selection output returned %#lx.\n", hr);
        }
        check_selection_container_cache(uia, root, AutomationElementMode_Full);
        check_selection_container_cache(uia, root, AutomationElementMode_None);
        test_selection2_window(uia, root, pattern);
        if (pattern)
            IUIAutomationSelectionPattern_Release(pattern);
        IUIAutomationElement_Release(root);
    }
    show_selection_container = show_selection2 = FALSE;
}

START_TEST(SelectionContainer)
{
    WNDCLASSW wc = {0};
    IUIAutomation *uia = NULL;
    HWND hwnd;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "Initializing COM returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation returned %#lx, %p.\n", hr, uia);
    if (uia)
    {
        wc.lpfnWndProc = TestWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"SelectionContainerTest";
        RegisterClassW(&wc);
        hwnd = CreateWindowW(wc.lpszClassName, L"Selection container", WS_POPUP, 40, 40, 120, 100, NULL, NULL,
                wc.hInstance, NULL);
        ok(hwnd != NULL, "Creating the selection window failed.\n");
        if (hwnd)
        {
            test_selection_container(uia, hwnd);
            DestroyWindow(hwnd);
        }
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        IUIAutomation_Release(uia);
    }
    CoUninitialize();
}

static HANDLE text_edit_event;
static LONG text_edit_event_count;
static enum TextEditChangeType text_edit_event_type;

static HRESULT WINAPI text_edit_event_qi(IUIAutomationTextEditTextChangedEventHandler *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IUIAutomationTextEditTextChangedEventHandler))
        return E_NOINTERFACE;
    *out = iface;
    IUIAutomationTextEditTextChangedEventHandler_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI text_edit_event_addref(IUIAutomationTextEditTextChangedEventHandler *iface)
{
    return 2;
}

static ULONG WINAPI text_edit_event_release(IUIAutomationTextEditTextChangedEventHandler *iface)
{
    return 1;
}

static HRESULT WINAPI text_edit_event_invoke(IUIAutomationTextEditTextChangedEventHandler *iface,
        IUIAutomationElement *element, enum TextEditChangeType type, SAFEARRAY *data)
{
    const WCHAR *expected = type == TextEditChangeType_Composition ? L"abc" : L"";
    LONG lower = -1, upper = -1;
    VARTYPE vt = VT_EMPTY;
    BSTR value = NULL;
    HRESULT hr;

    ok(element != NULL, "The TextEdit event did not include its sender.\n");
    if (element)
        check_cached_name(element, L"Root");
    ok(data != NULL, "The TextEdit event did not include its payload.\n");
    if (data)
    {
        hr = SafeArrayGetVartype(data, &vt);
        ok(hr == S_OK && vt == VT_BSTR, "The event payload type returned %#lx, %u.\n", hr, vt);
        hr = SafeArrayGetLBound(data, 1, &lower);
        ok(hr == S_OK, "Getting the event payload lower bound returned %#lx.\n", hr);
        hr = SafeArrayGetUBound(data, 1, &upper);
        ok(hr == S_OK && upper == lower, "The event payload range returned %#lx, %ld through %ld.\n",
                hr, lower, upper);
        if (vt == VT_BSTR)
        {
            hr = SafeArrayGetElement(data, &lower, &value);
            ok(hr == S_OK && value && !lstrcmpW(value, expected),
                    "TextEdit event type %u returned %#lx, %s, expected %s.\n",
                    type, hr, wine_dbgstr_w(value), wine_dbgstr_w(expected));
            SysFreeString(value);
        }
    }
    text_edit_event_type = type;
    InterlockedIncrement(&text_edit_event_count);
    SetEvent(text_edit_event);
    return S_OK;
}

static IUIAutomationTextEditTextChangedEventHandlerVtbl text_edit_event_vtbl =
{
    text_edit_event_qi,
    text_edit_event_addref,
    text_edit_event_release,
    text_edit_event_invoke,
};

static IUIAutomationTextEditTextChangedEventHandler text_edit_event_handler = {&text_edit_event_vtbl};

static HRESULT raise_test_text_edit_event(enum TextEditChangeType type, const WCHAR *text)
{
    SAFEARRAY *data = SafeArrayCreateVector(VT_BSTR, 0, 1);
    BSTR value = SysAllocString(text);
    LONG index = 0;
    HRESULT hr = E_OUTOFMEMORY;

    if (data && value)
    {
        hr = SafeArrayPutElement(data, &index, value);
        if (SUCCEEDED(hr))
            hr = UiaRaiseTextEditTextChangedEvent(&Root.IRawElementProviderSimple_iface, type, data);
    }
    SysFreeString(value);
    SafeArrayDestroy(data);
    return hr;
}

static LRESULT WINAPI text_edit_event_wndproc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
    if (msg == WM_APP)
    {
        enum TextEditChangeType type = (enum TextEditChangeType)wparam;

        return raise_test_text_edit_event(type, type == TextEditChangeType_CompositionFinalized ? L"" : L"abc");
    }
    return TestWndProc(hwnd, msg, wparam, lparam);
}

static HRESULT request_text_edit_event(HWND hwnd, enum TextEditChangeType type)
{
    DWORD_PTR result;

    if (!SendMessageTimeoutW(hwnd, WM_APP, type, 0, SMTO_ABORTIFHUNG, 5000, &result))
        return E_FAIL;
    return (HRESULT)result;
}

static void test_text_edit_events(IUIAutomation3 *uia, HWND hwnd)
{
    IUIAutomationElement *root = NULL;
    IUIAutomationCacheRequest *request = NULL;
    DWORD wait;
    HRESULT hr, composition, finalized;

    hr = IUIAutomation3_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting the TextEdit event root returned %#lx, %p.\n", hr, root);
    if (!root)
        goto done;
    hr = IUIAutomation3_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating the TextEdit event cache returned %#lx, %p.\n", hr, request);
    if (!request)
        goto done;
    hr = IUIAutomationCacheRequest_AddProperty(request, UIA_NamePropertyId);
    ok(hr == S_OK, "Adding Name to the TextEdit event cache returned %#lx.\n", hr);
    text_edit_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    ok(text_edit_event != NULL, "Creating TextEdit event synchronization failed.\n");
    if (!text_edit_event)
        goto done;

    hr = request_text_edit_event(hwnd, TextEditChangeType_Composition);
    ok(hr == S_OK, "Raising a TextEdit event without a listener returned %#lx.\n", hr);
    composition = IUIAutomation3_AddTextEditTextChangedEventHandler(uia, root, TreeScope_Element,
            TextEditChangeType_Composition, request, &text_edit_event_handler);
    ok(composition == S_OK, "Registering a composition listener returned %#lx.\n", composition);
    finalized = IUIAutomation3_AddTextEditTextChangedEventHandler(uia, root, TreeScope_Element,
            TextEditChangeType_CompositionFinalized, request, &text_edit_event_handler);
    ok(finalized == S_OK, "Registering a composition-finalized listener returned %#lx.\n", finalized);
    if (SUCCEEDED(composition) && SUCCEEDED(finalized))
    {
        hr = request_text_edit_event(hwnd, TextEditChangeType_Composition);
        ok(hr == S_OK, "Raising a composition event returned %#lx.\n", hr);
        wait = wait_for_uia_test_event(text_edit_event, 5000);
        ok(wait == WAIT_OBJECT_0 && text_edit_event_type == TextEditChangeType_Composition,
                "The composition event wait returned %#lx, type %u.\n", wait, text_edit_event_type);
        hr = request_text_edit_event(hwnd, TextEditChangeType_CompositionFinalized);
        ok(hr == S_OK, "Raising a finalized composition event returned %#lx.\n", hr);
        wait = wait_for_uia_test_event(text_edit_event, 5000);
        ok(wait == WAIT_OBJECT_0 && text_edit_event_type == TextEditChangeType_CompositionFinalized,
                "The finalized composition event wait returned %#lx, type %u.\n", wait, text_edit_event_type);
        hr = request_text_edit_event(hwnd, TextEditChangeType_AutoCorrect);
        ok(hr == S_OK, "Raising a change without a matching listener returned %#lx.\n", hr);
        wait = wait_for_uia_test_event(text_edit_event, 500);
        ok(wait == WAIT_TIMEOUT && InterlockedCompareExchange(&text_edit_event_count, 0, 0) == 2,
                "An unregistered change returned %#lx and %ld events.\n", wait, text_edit_event_count);
    }
    if (SUCCEEDED(composition) || SUCCEEDED(finalized))
    {
        hr = IUIAutomation3_RemoveTextEditTextChangedEventHandler(uia, root, &text_edit_event_handler);
        ok(hr == S_OK, "Removing the TextEdit event handler returned %#lx.\n", hr);
        hr = request_text_edit_event(hwnd, TextEditChangeType_Composition);
        ok(hr == S_OK, "Raising a TextEdit event after removal returned %#lx.\n", hr);
        wait = wait_for_uia_test_event(text_edit_event, 500);
        ok(wait == WAIT_TIMEOUT, "Waiting for a removed listener returned %#lx.\n", wait);
    }

done:
    if (request)
        IUIAutomationCacheRequest_Release(request);
    if (root)
        IUIAutomationElement_Release(root);
}

START_TEST(TextEditEvents)
{
    WNDCLASSW wc = {0};
    IUIAutomation3 *uia = NULL;
    char **args;
    HWND hwnd;
    BOOL client;
    HRESULT hr;

    client = winetest_get_mainargs(&args) >= 4 && !strcmp(args[2], "client");
    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "Initializing COM returned %#lx.\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_CUIAutomation8, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation3, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation 3 returned %#lx, %p.\n", hr, uia);
    if (uia && client)
        test_text_edit_events(uia, (HWND)(UINT_PTR)strtoull(args[3], NULL, 16));
    else if (uia)
    {
        wc.lpfnWndProc = text_edit_event_wndproc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"TextEditEventsTest";
        RegisterClassW(&wc);
        hwnd = CreateWindowW(wc.lpszClassName, L"TextEdit events", WS_POPUP | WS_VISIBLE, 40, 40, 120, 100, NULL,
                NULL, wc.hInstance, NULL);
        ok(!!hwnd, "Creating the TextEdit event window failed.\n");
        if (hwnd)
        {
            set_tree(hwnd, FALSE);
            show_text_edit = TRUE;
            hr = UiaRaiseTextEditTextChangedEvent(NULL, TextEditChangeType_Composition, NULL);
            ok(hr == E_INVALIDARG, "Raising a TextEdit event without a provider returned %#lx.\n", hr);
            hr = UiaRaiseTextEditTextChangedEvent(&Root.IRawElementProviderSimple_iface,
                    TextEditChangeType_Composition, NULL);
            ok(hr == S_OK, "Raising a TextEdit event without data returned %#lx.\n", hr);
            hr = request_text_edit_event(hwnd, -1);
            ok(hr == E_INVALIDARG, "Raising an unknown TextEdit change type returned %#lx.\n", hr);
            test_text_edit_events(uia, hwnd);
            run_uia_test_client(hwnd, L"TextEditEvents");
            show_text_edit = FALSE;
            DestroyWindow(hwnd);
        }
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
    }
    if (uia)
        IUIAutomation3_Release(uia);
    CoUninitialize();
    if (text_edit_event)
        CloseHandle(text_edit_event);
}

static void check_typed_synchronized_input(IUIAutomationSynchronizedInputPattern *pattern)
{
    static const enum SynchronizedInputType types[] =
    {
        SynchronizedInputType_KeyUp, SynchronizedInputType_KeyDown,
        SynchronizedInputType_KeyUp | SynchronizedInputType_KeyDown,
        SynchronizedInputType_LeftMouseUp, SynchronizedInputType_RightMouseDown,
    };
    static const HRESULT results[] = {S_OK, S_FALSE, UIA_E_INVALIDOPERATION, E_ACCESSDENIED};
    HRESULT hr;
    unsigned int i, j;

    for (i = 0; i < ARRAY_SIZE(results); ++i)
    {
        synchronized_input_status = results[i];
        for (j = 0; j < ARRAY_SIZE(types); ++j)
        {
            synchronized_input_operation = 0;
            hr = IUIAutomationSynchronizedInputPattern_StartListening(pattern, types[j]);
            ok(hr == results[i] && synchronized_input_operation == 1 && synchronized_input_type == types[j],
               "StartListening type %#x returned %#lx, operation %u, type %#x, expected %#lx.\n",
               types[j], hr, synchronized_input_operation, synchronized_input_type, results[i]);
        }
        synchronized_input_operation = 0;
        hr = IUIAutomationSynchronizedInputPattern_Cancel(pattern);
        ok(hr == results[i] && synchronized_input_operation == 2,
           "Cancel returned %#lx and operation %u, expected %#lx.\n",
           hr, synchronized_input_operation, results[i]);
    }
    synchronized_input_status = S_OK;
}

static void test_typed_synchronized_input_cache(IUIAutomation *uia, IUIAutomationElement *root,
        enum AutomationElementMode mode)
{
    IUIAutomationSynchronizedInputPattern *pattern = NULL;
    IUIAutomationCacheRequest *request = NULL;
    IUIAutomationElement *cached = NULL;
    HRESULT hr;

    hr = IUIAutomation_CreateCacheRequest(uia, &request);
    ok(hr == S_OK && request, "Creating a synchronized input request returned %#lx, %p.\n", hr, request);
    if (!request)
        return;

    hr = IUIAutomationCacheRequest_put_AutomationElementMode(request, mode);
    ok(hr == S_OK, "Setting synchronized input cache mode returned %#lx.\n", hr);
    hr = IUIAutomationCacheRequest_AddPattern(request, UIA_SynchronizedInputPatternId);
    ok(hr == S_OK, "Adding the synchronized input pattern returned %#lx.\n", hr);
    hr = IUIAutomationElement_BuildUpdatedCache(root, request, &cached);
    ok(hr == S_OK && cached, "Building a synchronized input cache returned %#lx, %p.\n", hr, cached);
    if (cached)
    {
        hr = IUIAutomationElement_GetCachedPatternAs(cached, UIA_SynchronizedInputPatternId,
                &IID_IUIAutomationSynchronizedInputPattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Getting cached synchronized input in mode %d returned %#lx, %p.\n",
                mode, hr, pattern);
        if (pattern)
        {
            synchronized_input_operation = 0;
            hr = IUIAutomationSynchronizedInputPattern_StartListening(pattern, SynchronizedInputType_KeyDown);
            ok(hr == S_OK && synchronized_input_operation == 1 && synchronized_input_type == SynchronizedInputType_KeyDown,
                    "Starting cached synchronized input in mode %d returned %#lx, operation %u and type %#x.\n",
                    mode, hr, synchronized_input_operation, synchronized_input_type);
            IUIAutomationSynchronizedInputPattern_Release(pattern);
        }
        IUIAutomationElement_Release(cached);
    }
    IUIAutomationCacheRequest_Release(request);
}

static void test_typed_synchronized_input(IUIAutomation *uia, HWND hwnd)
{
    IUIAutomationSynchronizedInputPattern *pattern = NULL;
    IUIAutomationElement *root = NULL;
    HRESULT hr;

    set_tree(hwnd, TRUE);
    show_synchronized_input = TRUE;
    hr = IUIAutomation_ElementFromHandle(uia, hwnd, &root);
    ok(hr == S_OK && root, "Getting the synchronized input root returned %#lx, %p.\n", hr, root);
    if (root)
    {
        hr = IUIAutomationElement_GetCurrentPatternAs(root, UIA_SynchronizedInputPatternId,
                &IID_IUIAutomationSynchronizedInputPattern, (void **)&pattern);
        ok(hr == S_OK && pattern, "Getting current synchronized input returned %#lx, %p.\n", hr, pattern);
        if (pattern)
        {
            check_typed_synchronized_input(pattern);
            IUIAutomationSynchronizedInputPattern_Release(pattern);
        }
        test_typed_synchronized_input_cache(uia, root, AutomationElementMode_Full);
        test_typed_synchronized_input_cache(uia, root, AutomationElementMode_None);
        IUIAutomationElement_Release(root);
    }
    show_synchronized_input = FALSE;
}

START_TEST(SynchronizedInputPattern)
{
    WNDCLASSW wc = {0};
    IUIAutomation *uia = NULL;
    HWND window;
    HRESULT hr;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(SUCCEEDED(hr), "Initializing COM returned %#lx.\n", hr);
    if (FAILED(hr))
        return;

    hr = CoCreateInstance(&CLSID_CUIAutomation, NULL, CLSCTX_INPROC_SERVER, &IID_IUIAutomation, (void **)&uia);
    ok(hr == S_OK && uia, "Creating UI Automation returned %#lx, %p.\n", hr, uia);
    if (uia)
    {
        wc.lpfnWndProc = TestWndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.lpszClassName = L"TypedSynchronizedInputTest";
        RegisterClassW(&wc);
        window = CreateWindowW(wc.lpszClassName, L"Synchronized Input", WS_POPUP, 40, 40, 120, 100,
                NULL, NULL, wc.hInstance, NULL);
        ok(!!window, "Creating the synchronized input window failed.\n");
        if (window)
        {
            test_typed_synchronized_input(uia, window);
            DestroyWindow(window);
        }
        UnregisterClassW(wc.lpszClassName, wc.hInstance);
        IUIAutomation_Release(uia);
    }

    CoUninitialize();
}
