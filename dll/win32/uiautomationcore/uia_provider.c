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

#include <assert.h>
#include <math.h>
#include <limits.h>

#include "uia_private.h"
#include "ocidl.h"
#include "commctrl.h"
#include "corerror.h"
#include "resource.h"

#include "wine/debug.h"
#include "initguid.h"
#include "wine/iaccessible2.h"

WINE_DEFAULT_DEBUG_CHANNEL(uiautomation);

#define UIA_DEFAULT_MSG_TIMEOUT 10000

DEFINE_GUID(SID_AccFromDAWrapper, 0x33f139ee, 0xe509, 0x47f7, 0xbf,0x39, 0x83,0x76,0x44,0xf7,0x45,0x76);

static HRESULT uia_send_message_timeout(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT timeout, LRESULT *lres);

/* Returns S_OK if flag is set, S_FALSE if it is not. */
static HRESULT msaa_check_acc_state_hres(IAccessible *acc, VARIANT cid, ULONG flag)
{
    HRESULT hr;
    VARIANT v;

    VariantInit(&v);
    hr = IAccessible_get_accState(acc, cid, &v);
    if (SUCCEEDED(hr))
        hr = ((V_VT(&v) == VT_I4) && (V_I4(&v) & flag)) ? S_OK : S_FALSE;

    return hr;
}

static BOOL msaa_check_acc_state(IAccessible *acc, VARIANT cid, ULONG flag)
{
    return msaa_check_acc_state_hres(acc, cid, flag) == S_OK;
}

static HRESULT msaa_acc_get_service(IAccessible *acc, REFGUID sid, REFIID riid, void **service)
{
    IServiceProvider *sp;
    HRESULT hr;

    *service = NULL;
    hr = IAccessible_QueryInterface(acc, &IID_IServiceProvider, (void **)&sp);
    if (FAILED(hr))
        return hr;

    hr = IServiceProvider_QueryService(sp, sid, riid, (void **)service);
    IServiceProvider_Release(sp);
    return hr;
}

static IAccessible2 *msaa_acc_get_ia2(IAccessible *acc)
{
    IAccessible2 *ia2 = NULL;
    HRESULT hr;

    hr = msaa_acc_get_service(acc, &IID_IAccessible2, &IID_IAccessible2, (void **)&ia2);
    if (SUCCEEDED(hr) && ia2)
        return ia2;

    hr = IAccessible_QueryInterface(acc, &IID_IAccessible2, (void **)&ia2);
    if (SUCCEEDED(hr) && ia2)
        return ia2;

    return NULL;
}

static IAccessible *msaa_acc_da_unwrap(IAccessible *acc)
{
    IAccessible *acc2;
    HRESULT hr;

    hr = msaa_acc_get_service(acc, &SID_AccFromDAWrapper, &IID_IAccessible, (void **)&acc2);
    if (SUCCEEDED(hr) && acc2)
        return acc2;

    IAccessible_AddRef(acc);
    return acc;
}

static BOOL msaa_acc_is_oleacc_proxy(IAccessible *acc)
{
    IUnknown *unk;
    HRESULT hr;

    hr = msaa_acc_get_service(acc, &IIS_IsOleaccProxy, &IID_IUnknown, (void **)&unk);
    if (SUCCEEDED(hr) && unk)
    {
        IUnknown_Release(unk);
        return TRUE;
    }

    return FALSE;
}

/*
 * Compare role, state, child count, and location properties of the two
 * IAccessibles. If all four are successfully retrieved and are equal, this is
 * considered a match.
 */
static HRESULT msaa_acc_prop_match(IAccessible *acc, IAccessible *acc2)
{
    BOOL role_match, state_match, child_count_match, location_match;
    LONG child_count[2], left[2], top[2], width[2], height[2];
    VARIANT cid, v, v2;
    HRESULT hr, hr2;

    role_match = state_match = child_count_match = location_match = FALSE;
    variant_init_i4(&cid, CHILDID_SELF);
    hr = IAccessible_get_accRole(acc, cid, &v);
    if (SUCCEEDED(hr) && (V_VT(&v) == VT_I4))
    {
        VariantInit(&v2);
        hr = IAccessible_get_accRole(acc2, cid, &v2);
        if (SUCCEEDED(hr) && (V_VT(&v2) == VT_I4))
        {
            if (V_I4(&v) != V_I4(&v2))
                return E_FAIL;

            role_match = TRUE;
        }
    }

    VariantInit(&v);
    hr = IAccessible_get_accState(acc, cid, &v);
    if (SUCCEEDED(hr) && (V_VT(&v) == VT_I4))
    {
        VariantInit(&v2);
        hr = IAccessible_get_accState(acc2, cid, &v2);
        if (SUCCEEDED(hr) && (V_VT(&v2) == VT_I4))
        {
            if (V_I4(&v) != V_I4(&v2))
                return E_FAIL;

            state_match = TRUE;
        }
    }

    hr = IAccessible_get_accChildCount(acc, &child_count[0]);
    hr2 = IAccessible_get_accChildCount(acc2, &child_count[1]);
    if (SUCCEEDED(hr) && SUCCEEDED(hr2))
    {
        if (child_count[0] != child_count[1])
            return E_FAIL;

        child_count_match = TRUE;
    }

    hr = IAccessible_accLocation(acc, &left[0], &top[0], &width[0], &height[0], cid);
    if (SUCCEEDED(hr))
    {
        hr = IAccessible_accLocation(acc2, &left[1], &top[1], &width[1], &height[1], cid);
        if (SUCCEEDED(hr))
        {
            if ((left[0] != left[1]) || (top[0] != top[1]) || (width[0] != width[1]) ||
                    (height[0] != height[1]))
                return E_FAIL;

            location_match = TRUE;
        }
    }

    if (role_match && state_match && child_count_match && location_match)
        return S_OK;

    return S_FALSE;
}

static BOOL msaa_acc_iface_cmp(IAccessible *acc, IAccessible *acc2)
{
    IUnknown *unk, *unk2;
    BOOL matched;

    acc = msaa_acc_da_unwrap(acc);
    acc2 = msaa_acc_da_unwrap(acc2);
    IAccessible_QueryInterface(acc, &IID_IUnknown, (void**)&unk);
    IAccessible_QueryInterface(acc2, &IID_IUnknown, (void**)&unk2);
    matched = (unk == unk2);

    IAccessible_Release(acc);
    IUnknown_Release(unk);
    IAccessible_Release(acc2);
    IUnknown_Release(unk2);

    return matched;
}

static BOOL msaa_acc_compare(IAccessible *acc, IAccessible *acc2)
{
    IAccessible2 *ia2[2] = { NULL, NULL };
    IUnknown *unk, *unk2;
    BOOL matched = FALSE;
    LONG unique_id[2];
    BSTR name[2];
    VARIANT cid;
    HRESULT hr;
#ifdef __LIBERNT__
    /* Properties are read through the objects as given, so that a Dynamic Annotation wrapper serves them. */
    IAccessible *prop_acc[2] = { acc, acc2 };
#endif

    acc = msaa_acc_da_unwrap(acc);
    acc2 = msaa_acc_da_unwrap(acc2);
    IAccessible_QueryInterface(acc, &IID_IUnknown, (void**)&unk);
    IAccessible_QueryInterface(acc2, &IID_IUnknown, (void**)&unk2);
    if (unk == unk2)
    {
        matched = TRUE;
        goto exit;
    }

    ia2[0] = msaa_acc_get_ia2(acc);
    ia2[1] = msaa_acc_get_ia2(acc2);
    if (!ia2[0] != !ia2[1])
        goto exit;
    if (ia2[0])
    {
        hr = IAccessible2_get_uniqueID(ia2[0], &unique_id[0]);
        if (SUCCEEDED(hr))
        {
            hr = IAccessible2_get_uniqueID(ia2[1], &unique_id[1]);
            if (SUCCEEDED(hr))
            {
                if (unique_id[0] == unique_id[1])
                    matched = TRUE;

                goto exit;
            }
        }
    }

#ifdef __LIBERNT__
    hr = msaa_acc_prop_match(prop_acc[0], prop_acc[1]);
#else
    hr = msaa_acc_prop_match(acc, acc2);
#endif
    if (FAILED(hr))
        goto exit;
    if (hr == S_OK)
        matched = TRUE;

    variant_init_i4(&cid, CHILDID_SELF);
#ifdef __LIBERNT__
    hr = IAccessible_get_accName(prop_acc[0], cid, &name[0]);
#else
    hr = IAccessible_get_accName(acc, cid, &name[0]);
#endif
    if (SUCCEEDED(hr))
    {
#ifdef __LIBERNT__
        hr = IAccessible_get_accName(prop_acc[1], cid, &name[1]);
#else
        hr = IAccessible_get_accName(acc2, cid, &name[1]);
#endif
        if (SUCCEEDED(hr))
        {
            if (!name[0] && !name[1])
                matched = TRUE;
            else if (!name[0] || !name[1])
                matched = FALSE;
            else
            {
                if (!wcscmp(name[0], name[1]))
                    matched = TRUE;
                else
                    matched = FALSE;
            }

            SysFreeString(name[1]);
        }

        SysFreeString(name[0]);
    }

exit:
    IUnknown_Release(unk);
    IUnknown_Release(unk2);
    IAccessible_Release(acc);
    IAccessible_Release(acc2);
    if (ia2[0])
        IAccessible2_Release(ia2[0]);
    if (ia2[1])
        IAccessible2_Release(ia2[1]);

    return matched;
}

static HRESULT msaa_acc_get_parent(IAccessible *acc, IAccessible **parent)
{
    IDispatch *disp = NULL;
    HRESULT hr;

    *parent = NULL;
    hr = IAccessible_get_accParent(acc, &disp);
    if (FAILED(hr) || !disp)
        return hr;

    hr = IDispatch_QueryInterface(disp, &IID_IAccessible, (void**)parent);
    IDispatch_Release(disp);
    return hr;
}

#define DIR_FORWARD 0
#define DIR_REVERSE 1
static BOOL msaa_acc_is_exposed_to_uia(IAccessible *acc, VARIANT cid)
{
    VARIANT state, role;

    VariantInit(&state);
    if (SUCCEEDED(IAccessible_get_accState(acc, cid, &state)) && V_VT(&state) == VT_I4 &&
            (V_I4(&state) & STATE_SYSTEM_INVISIBLE) && !(V_I4(&state) & STATE_SYSTEM_OFFSCREEN))
        return FALSE;

    VariantInit(&role);
    if (SUCCEEDED(IAccessible_get_accRole(acc, cid, &role)) && V_VT(&role) == VT_I4 &&
            V_I4(&role) == ROLE_SYSTEM_WINDOW)
        return FALSE;
    return TRUE;
}

static HRESULT msaa_acc_get_next_child(IAccessible *acc, LONG start_pos, LONG direction,
        IAccessible **child, LONG *child_id, LONG *child_pos, BOOL check_visible)
{
    LONG child_count, cur_pos;
    IDispatch *disp;
    VARIANT cid;
    HRESULT hr;

    *child = NULL;
    *child_id = 0;
    cur_pos = start_pos;
    while (1)
    {
        hr = IAccessible_get_accChildCount(acc, &child_count);
        if (FAILED(hr) || (cur_pos > child_count))
            break;

        variant_init_i4(&cid, cur_pos);
        hr = IAccessible_get_accChild(acc, cid, &disp);
        if (FAILED(hr))
            break;

        if (hr == S_FALSE)
        {
            if (!check_visible || msaa_acc_is_exposed_to_uia(acc, cid))
            {
                *child = acc;
                *child_id = *child_pos = cur_pos;
                IAccessible_AddRef(acc);
                return S_OK;
            }
        }
        else
        {
            IAccessible *acc_child = NULL;

            hr = IDispatch_QueryInterface(disp, &IID_IAccessible, (void **)&acc_child);
            IDispatch_Release(disp);
            if (FAILED(hr))
                break;

            variant_init_i4(&cid, CHILDID_SELF);
            if (!check_visible || msaa_acc_is_exposed_to_uia(acc_child, cid))
            {
                *child = acc_child;
                *child_id = CHILDID_SELF;
                *child_pos = cur_pos;
                return S_OK;
            }

            IAccessible_Release(acc_child);
        }

        if (direction == DIR_FORWARD)
            cur_pos++;
        else
            cur_pos--;

        if ((cur_pos > child_count) || (cur_pos <= 0))
            break;
    }

    return hr;
}

static HRESULT msaa_acc_get_child_pos(IAccessible *acc, IAccessible **out_parent,
        LONG *out_child_pos)
{
    LONG child_count, child_id, child_pos, match_pos;
    IAccessible *child, *parent, *match, **children;
    HRESULT hr;
    int i;

    *out_parent = NULL;
    *out_child_pos = 0;
    hr = msaa_acc_get_parent(acc, &parent);
    if (FAILED(hr) || !parent)
        return hr;

    hr = IAccessible_get_accChildCount(parent, &child_count);
    if (FAILED(hr) || !child_count)
    {
        IAccessible_Release(parent);
        return hr;
    }

    children = calloc(child_count, sizeof(*children));
    if (!children)
        return E_OUTOFMEMORY;

    match = NULL;
    for (i = 0; i < child_count; i++)
    {
        hr = msaa_acc_get_next_child(parent, i + 1, DIR_FORWARD, &child, &child_id, &child_pos, FALSE);
        if (FAILED(hr) || !child)
            goto exit;

        if (child != parent)
            children[i] = child;
        else
            IAccessible_Release(child);
    }

    for (i = 0; i < child_count; i++)
    {
        if (!children[i])
            continue;

        if (msaa_acc_compare(acc, children[i]))
        {
            if (!match)
            {
                match = children[i];
                match_pos = i + 1;
            }
            /* Can't have more than one IAccessible match. */
            else
            {
                match = NULL;
                match_pos = 0;
                break;
            }
        }
    }

exit:
    if (match)
    {
        *out_parent = parent;
        *out_child_pos = match_pos;
    }
    else
        IAccessible_Release(parent);

    for (i = 0; i < child_count; i++)
    {
        if (children[i])
            IAccessible_Release(children[i]);
    }

    free(children);

    return hr;
}

static LONG msaa_role_to_uia_control_type(LONG role)
{
    switch (role)
    {
    case ROLE_SYSTEM_TITLEBAR:           return UIA_TitleBarControlTypeId;
    case ROLE_SYSTEM_MENUBAR:            return UIA_MenuBarControlTypeId;
    case ROLE_SYSTEM_SCROLLBAR:          return UIA_ScrollBarControlTypeId;
    case ROLE_SYSTEM_INDICATOR:
    case ROLE_SYSTEM_GRIP:               return UIA_ThumbControlTypeId;
    case ROLE_SYSTEM_APPLICATION:
    case ROLE_SYSTEM_WINDOW:             return UIA_WindowControlTypeId;
    case ROLE_SYSTEM_MENUPOPUP:          return UIA_MenuControlTypeId;
    case ROLE_SYSTEM_TOOLTIP:            return UIA_ToolTipControlTypeId;
    case ROLE_SYSTEM_DOCUMENT:           return UIA_DocumentControlTypeId;
    case ROLE_SYSTEM_PANE:               return UIA_PaneControlTypeId;
    case ROLE_SYSTEM_GROUPING:           return UIA_GroupControlTypeId;
    case ROLE_SYSTEM_SEPARATOR:          return UIA_SeparatorControlTypeId;
    case ROLE_SYSTEM_TOOLBAR:            return UIA_ToolBarControlTypeId;
    case ROLE_SYSTEM_STATUSBAR:          return UIA_StatusBarControlTypeId;
    case ROLE_SYSTEM_TABLE:              return UIA_TableControlTypeId;
    case ROLE_SYSTEM_COLUMNHEADER:
    case ROLE_SYSTEM_ROWHEADER:          return UIA_HeaderItemControlTypeId;
    case ROLE_SYSTEM_CELL:               return UIA_DataItemControlTypeId;
    case ROLE_SYSTEM_LINK:               return UIA_HyperlinkControlTypeId;
    case ROLE_SYSTEM_LIST:               return UIA_ListControlTypeId;
    case ROLE_SYSTEM_LISTITEM:           return UIA_ListItemControlTypeId;
    case ROLE_SYSTEM_OUTLINE:            return UIA_TreeControlTypeId;
    case ROLE_SYSTEM_OUTLINEITEM:        return UIA_TreeItemControlTypeId;
    case ROLE_SYSTEM_PAGETAB:            return UIA_TabItemControlTypeId;
    case ROLE_SYSTEM_GRAPHIC:            return UIA_ImageControlTypeId;
    case ROLE_SYSTEM_STATICTEXT:         return UIA_TextControlTypeId;
    case ROLE_SYSTEM_TEXT:               return UIA_EditControlTypeId;
    case ROLE_SYSTEM_CLOCK:
    case ROLE_SYSTEM_BUTTONDROPDOWNGRID:
    case ROLE_SYSTEM_PUSHBUTTON:         return UIA_ButtonControlTypeId;
    case ROLE_SYSTEM_CHECKBUTTON:        return UIA_CheckBoxControlTypeId;
    case ROLE_SYSTEM_RADIOBUTTON:        return UIA_RadioButtonControlTypeId;
    case ROLE_SYSTEM_COMBOBOX:           return UIA_ComboBoxControlTypeId;
    case ROLE_SYSTEM_PROGRESSBAR:        return UIA_ProgressBarControlTypeId;
    case ROLE_SYSTEM_SLIDER:             return UIA_SliderControlTypeId;
    case ROLE_SYSTEM_SPINBUTTON:         return UIA_SpinnerControlTypeId;
    case ROLE_SYSTEM_BUTTONMENU:
    case ROLE_SYSTEM_MENUITEM:           return UIA_MenuItemControlTypeId;
    case ROLE_SYSTEM_PAGETABLIST:        return UIA_TabControlTypeId;
    case ROLE_SYSTEM_BUTTONDROPDOWN:
    case ROLE_SYSTEM_SPLITBUTTON:        return UIA_SplitButtonControlTypeId;
    case ROLE_SYSTEM_SOUND:
    case ROLE_SYSTEM_CURSOR:
    case ROLE_SYSTEM_CARET:
    case ROLE_SYSTEM_ALERT:
    case ROLE_SYSTEM_CLIENT:
    case ROLE_SYSTEM_CHART:
    case ROLE_SYSTEM_DIALOG:
    case ROLE_SYSTEM_BORDER:
    case ROLE_SYSTEM_COLUMN:
    case ROLE_SYSTEM_ROW:
    case ROLE_SYSTEM_HELPBALLOON:
    case ROLE_SYSTEM_CHARACTER:
    case ROLE_SYSTEM_PROPERTYPAGE:
    case ROLE_SYSTEM_DROPLIST:
    case ROLE_SYSTEM_DIAL:
    case ROLE_SYSTEM_HOTKEYFIELD:
    case ROLE_SYSTEM_DIAGRAM:
    case ROLE_SYSTEM_ANIMATION:
    case ROLE_SYSTEM_EQUATION:
    case ROLE_SYSTEM_WHITESPACE:
    case ROLE_SYSTEM_IPADDRESS:
    case ROLE_SYSTEM_OUTLINEBUTTON:
        WARN("No UIA control type mapping for MSAA role %ld\n", role);
        break;

    default:
        FIXME("UIA control type mapping unimplemented for MSAA role %ld\n", role);
        break;
    }

    return 0;
}

/*
 * UiaProviderFromIAccessible IRawElementProviderSimple interface.
 */
enum msaa_default_control
{
    MSAA_CONTROL_NONE,
    MSAA_CONTROL_BUTTON,
    MSAA_CONTROL_STATIC,
    MSAA_CONTROL_EDIT,
};

enum msaa_range_value_kind
{
    MSAA_RANGE_VALUE_TRACKBAR,
    MSAA_RANGE_VALUE_PROGRESS,
    MSAA_RANGE_VALUE_SCROLLBAR,
    MSAA_RANGE_VALUE_NONCLIENT_SCROLLBAR,
};

enum msaa_selection_container_kind
{
    MSAA_SELECTION_CONTAINER_NONE,
    MSAA_SELECTION_CONTAINER_LISTBOX,
    MSAA_SELECTION_CONTAINER_TAB,
    MSAA_SELECTION_CONTAINER_LISTVIEW,
    MSAA_SELECTION_CONTAINER_COMBOBOX,
};

enum msaa_synthetic_element_kind
{
    MSAA_SYNTHETIC_NONE,
    MSAA_SYNTHETIC_LISTVIEW_SUBITEM,
    MSAA_SYNTHETIC_TREEVIEW_ITEM,
};

static BOOL msaa_hwnd_is_class(HWND hwnd, const WCHAR *class_name);

struct msaa_provider {
    IRawElementProviderSimple IRawElementProviderSimple_iface;
    IRawElementProviderFragment IRawElementProviderFragment_iface;
    IRawElementProviderFragmentRoot IRawElementProviderFragmentRoot_iface;
    ILegacyIAccessibleProvider ILegacyIAccessibleProvider_iface;
    IInvokeProvider IInvokeProvider_iface;
    IToggleProvider IToggleProvider_iface;
    IExpandCollapseProvider IExpandCollapseProvider_iface;
    IRangeValueProvider IRangeValueProvider_iface;
    IValueProvider IValueProvider_iface;
    ISelectionProvider ISelectionProvider_iface;
    ISelectionItemProvider ISelectionItemProvider_iface;
    IScrollItemProvider IScrollItemProvider_iface;
    IProxyProviderWinEventHandler IProxyProviderWinEventHandler_iface;
#ifdef __LIBERNT__
    IAccIdentity IAccIdentity_iface;
#endif
    LONG refcount;

    IAccessible *acc;
    IAccessible2 *ia2;
    VARIANT cid;
    HWND hwnd;
    LONG control_type;
    enum msaa_default_control default_control;
    BOOL range_value_read_only;
    enum msaa_range_value_kind range_value_kind;
    BOOL value_combobox;
    BOOL selection_multiple;
    BOOL selection_required;
    enum msaa_selection_container_kind selection_container_kind;

    BOOL root_acc_check_ran;
    BOOL is_root_acc;

    IAccessible *parent;
    INT child_pos;
    enum msaa_synthetic_element_kind synthetic_kind;
    LONG synthetic_item;
    LONG synthetic_subitem;
    HTREEITEM synthetic_tree_item;
#ifdef __LIBERNT__
    LONG object_id;
#endif
};

static inline struct msaa_provider *impl_from_msaa_provider(IRawElementProviderSimple *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IRawElementProviderSimple_iface);
}

#define UIA_LISTVIEW_TEXT_CHARS 2000

struct uia_remote_memory
{
    HANDLE process;
    void *address;
    SIZE_T size;
};

static HRESULT uia_win32_error_hresult(void)
{
    DWORD error = GetLastError();

    return error ? HRESULT_FROM_WIN32(error) : E_FAIL;
}

static void uia_remote_memory_close(struct uia_remote_memory *memory)
{
    if (memory->address)
        VirtualFreeEx(memory->process, memory->address, 0, MEM_RELEASE);
    if (memory->process)
        CloseHandle(memory->process);
    memset(memory, 0, sizeof(*memory));
}

static HRESULT uia_remote_memory_open(HWND hwnd, SIZE_T size, struct uia_remote_memory *memory)
{
    DWORD process_id;

    memset(memory, 0, sizeof(*memory));
    if (!size || !GetWindowThreadProcessId(hwnd, &process_id))
        return E_INVALIDARG;
    memory->process = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE,
            FALSE, process_id);
    if (!memory->process)
        return uia_win32_error_hresult();
    memory->address = VirtualAllocEx(memory->process, NULL, size, MEM_COMMIT | MEM_RESERVE,
            PAGE_READWRITE);
    if (!memory->address)
    {
        HRESULT hr = uia_win32_error_hresult();

        uia_remote_memory_close(memory);
        return hr;
    }
    memory->size = size;
    return S_OK;
}

static HRESULT uia_remote_memory_write(struct uia_remote_memory *memory, const void *data, SIZE_T size)
{
    SIZE_T written;

    if (size > memory->size)
        return E_INVALIDARG;
    if (!WriteProcessMemory(memory->process, memory->address, data, size, &written) || written != size)
        return uia_win32_error_hresult();
    return S_OK;
}

static HRESULT uia_remote_memory_read_at(struct uia_remote_memory *memory, SIZE_T offset,
        void *data, SIZE_T size)
{
    SIZE_T bytes_read;

    if (offset > memory->size || size > memory->size - offset)
        return E_INVALIDARG;
    if (!ReadProcessMemory(memory->process, (BYTE *)memory->address + offset, data, size, &bytes_read) ||
            bytes_read != size)
        return uia_win32_error_hresult();
    return S_OK;
}

static HRESULT uia_send_struct_message(HWND hwnd, UINT message, WPARAM wparam, void *data,
        SIZE_T size, BOOL read_back, LRESULT *result)
{
    struct uia_remote_memory memory;
    DWORD process_id;
    HRESULT hr;

    if (!GetWindowThreadProcessId(hwnd, &process_id))
        return uia_win32_error_hresult();
    if (process_id == GetCurrentProcessId())
        return uia_send_message_timeout(hwnd, message, wparam, (LPARAM)data,
                UIA_DEFAULT_MSG_TIMEOUT, result);

    hr = uia_remote_memory_open(hwnd, size, &memory);
    if (FAILED(hr))
        return hr;
    hr = uia_remote_memory_write(&memory, data, size);
    if (SUCCEEDED(hr))
        hr = uia_send_message_timeout(hwnd, message, wparam, (LPARAM)memory.address,
                UIA_DEFAULT_MSG_TIMEOUT, result);
    if (SUCCEEDED(hr) && read_back)
        hr = uia_remote_memory_read_at(&memory, 0, data, size);
    uia_remote_memory_close(&memory);
    return hr;
}

static HRESULT uia_send_text_in_struct_message(HWND hwnd, UINT message, WPARAM wparam, void *data,
        SIZE_T struct_size, SIZE_T text_pointer_offset, WCHAR *text, SIZE_T chars, LRESULT *result)
{
    struct uia_remote_memory memory;
    DWORD process_id;
    SIZE_T total = struct_size + chars * sizeof(*text);
    BYTE *local;
    void *text_pointer;
    HRESULT hr;

    if (text_pointer_offset + sizeof(void *) > struct_size)
        return E_INVALIDARG;
    if (!GetWindowThreadProcessId(hwnd, &process_id))
        return uia_win32_error_hresult();
    if (!(local = calloc(1, total)))
        return E_OUTOFMEMORY;
    memcpy(local, data, struct_size);

    if (process_id == GetCurrentProcessId())
    {
        text_pointer = local + struct_size;
        memcpy(local + text_pointer_offset, &text_pointer, sizeof(text_pointer));
        hr = uia_send_message_timeout(hwnd, message, wparam, (LPARAM)local,
                UIA_DEFAULT_MSG_TIMEOUT, result);
        if (SUCCEEDED(hr))
        {
            memcpy(text, local + struct_size, chars * sizeof(*text));
            memcpy(data, local, struct_size);
        }
        free(local);
        return hr;
    }

    hr = uia_remote_memory_open(hwnd, total, &memory);
    if (SUCCEEDED(hr))
    {
        text_pointer = (BYTE *)memory.address + struct_size;
        memcpy(local + text_pointer_offset, &text_pointer, sizeof(text_pointer));
        hr = uia_remote_memory_write(&memory, local, total);
    }
    if (SUCCEEDED(hr))
        hr = uia_send_message_timeout(hwnd, message, wparam, (LPARAM)memory.address,
                UIA_DEFAULT_MSG_TIMEOUT, result);
    if (SUCCEEDED(hr))
        hr = uia_remote_memory_read_at(&memory, struct_size, text, chars * sizeof(*text));
    if (SUCCEEDED(hr))
        hr = uia_remote_memory_read_at(&memory, 0, data, struct_size);
    uia_remote_memory_close(&memory);
    free(local);
    return hr;
}

static BOOL msaa_listview_is_detail_mode(HWND hwnd)
{
    LRESULT view = 0;
    DWORD style;

    if (FAILED(uia_send_message_timeout(hwnd, LVM_GETVIEW, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &view)))
        view = 0;
    if (view == LV_VIEW_TILE)
        return FALSE;
    style = GetWindowLongW(hwnd, GWL_STYLE);
    return (style & LVS_TYPEMASK) == LVS_REPORT || view == LV_VIEW_DETAILS;
}

static HRESULT msaa_listview_get_header(HWND hwnd, HWND *header)
{
    LRESULT result;

    HRESULT hr = uia_send_message_timeout(hwnd, LVM_GETHEADER, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &result);

    if (FAILED(hr))
        return hr;
    *header = (HWND)result;
    return S_OK;
}

static LONG msaa_listview_subitem_count(HWND hwnd)
{
    LRESULT count = 0;
    HWND header = NULL;

    if (!msaa_listview_is_detail_mode(hwnd) || FAILED(msaa_listview_get_header(hwnd, &header)) || !header)
        return 0;
    if (FAILED(uia_send_message_timeout(header, HDM_GETITEMCOUNT, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &count)) || count < 0)
        return 0;
    return (LONG)count;
}

static BOOL msaa_is_listview_item(struct msaa_provider *provider)
{
    return provider->synthetic_kind == MSAA_SYNTHETIC_NONE && provider->hwnd &&
            msaa_hwnd_is_class(provider->hwnd, WC_LISTVIEWW) &&
            V_VT(&provider->cid) == VT_I4 && V_I4(&provider->cid) > 0;
}

static HRESULT msaa_listview_get_item_text(HWND hwnd, LONG item, LONG subitem, BSTR *out)
{
    WCHAR text[UIA_LISTVIEW_TEXT_CHARS];
    LRESULT result = 0;
    LVITEMW lvitem;
    HRESULT hr;

    *out = NULL;
    memset(&lvitem, 0, sizeof(lvitem));
    memset(text, 0, sizeof(text));
    lvitem.mask = LVIF_TEXT;
    lvitem.iSubItem = subitem;
    lvitem.pszText = text;
    lvitem.cchTextMax = ARRAY_SIZE(text);
    hr = uia_send_text_in_struct_message(hwnd, LVM_GETITEMTEXTW, item, &lvitem, sizeof(lvitem),
            offsetof(LVITEMW, pszText), text, ARRAY_SIZE(text), &result);
    if (FAILED(hr))
        return hr;

    *out = SysAllocString(text);
    return *out ? S_OK : E_OUTOFMEMORY;
}

static HRESULT msaa_listview_get_subitem_rect_raw(HWND hwnd, LONG item, LONG subitem, int lvir, RECT *rect)
{
    LRESULT result = 0;
    HRESULT hr;

    memset(rect, 0, sizeof(*rect));
    rect->left = lvir;
    rect->top = subitem;
    hr = uia_send_struct_message(hwnd, LVM_GETSUBITEMRECT, item, rect, sizeof(*rect), TRUE, &result);
    if (FAILED(hr))
        return hr;
    if (!result)
        return E_FAIL;
    MapWindowPoints(hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}

static HRESULT msaa_listview_get_subitem_rect(struct msaa_provider *provider, RECT *rect)
{
    HWND hwnd = provider->hwnd;
    LONG item = provider->synthetic_item;
    LONG subitem = provider->synthetic_subitem;
    LRESULT ex_style = 0, view = 0;
    HRESULT hr;

    hr = msaa_listview_get_subitem_rect_raw(hwnd, item, subitem,
            subitem == 0 ? LVIR_SELECTBOUNDS : LVIR_BOUNDS, rect);
    if (FAILED(hr))
        return hr;

    if (subitem != 0 || msaa_listview_subitem_count(hwnd) <= 1)
        return S_OK;
    if (FAILED(uia_send_message_timeout(hwnd, LVM_GETEXTENDEDLISTVIEWSTYLE, 0, 0,
            UIA_DEFAULT_MSG_TIMEOUT, &ex_style)))
        return S_OK;
    if (!(ex_style & LVS_EX_FULLROWSELECT) || (ex_style & LVS_EX_JUSTIFYCOLUMNS))
        return S_OK;
    if (SUCCEEDED(uia_send_message_timeout(hwnd, LVM_GETVIEW, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &view)) &&
            view == LV_VIEW_ICON)
        return S_OK;

    {
        RECT next_rect;

        if (FAILED(msaa_listview_get_subitem_rect_raw(hwnd, item, 1, LVIR_BOUNDS, &next_rect)))
            return S_OK;
        if (GetWindowLongW(hwnd, GWL_EXSTYLE) & WS_EX_LAYOUTRTL)
            rect->left = next_rect.right;
        else
            rect->right = next_rect.left;
    }
    return S_OK;
}

static void msaa_clear_pattern_interfaces(struct msaa_provider *provider)
{
    provider->IInvokeProvider_iface.lpVtbl = NULL;
    provider->IToggleProvider_iface.lpVtbl = NULL;
    provider->IExpandCollapseProvider_iface.lpVtbl = NULL;
    provider->IRangeValueProvider_iface.lpVtbl = NULL;
    provider->IValueProvider_iface.lpVtbl = NULL;
    provider->ISelectionProvider_iface.lpVtbl = NULL;
    provider->ISelectionItemProvider_iface.lpVtbl = NULL;
    provider->IScrollItemProvider_iface.lpVtbl = NULL;
}

static HRESULT msaa_create_listview_item_provider(struct msaa_provider *provider, LONG child_id,
        IRawElementProviderFragment **out)
{
    IRawElementProviderSimple *elprov = NULL;
    HRESULT hr;

    *out = NULL;
    hr = create_msaa_provider(provider->acc, child_id, provider->hwnd, FALSE, FALSE, &elprov);
    if (FAILED(hr))
        return hr;
    {
        struct msaa_provider *item_provider = impl_from_msaa_provider(elprov);

        item_provider->parent = provider->acc;
        IAccessible_AddRef(provider->acc);
        item_provider->child_pos = child_id;
        *out = &item_provider->IRawElementProviderFragment_iface;
    }
    return S_OK;
}

static HRESULT msaa_create_listview_subitem_provider(struct msaa_provider *provider, LONG subitem,
        IRawElementProviderFragment **out)
{
    IRawElementProviderSimple *elprov = NULL;
    HRESULT hr;

    *out = NULL;
    if (V_VT(&provider->cid) != VT_I4 || V_I4(&provider->cid) <= 0)
        return E_INVALIDARG;
    hr = create_msaa_provider(provider->acc, V_I4(&provider->cid), provider->hwnd, FALSE, FALSE, &elprov);
    if (FAILED(hr))
        return hr;
    {
        struct msaa_provider *subitem_provider = impl_from_msaa_provider(elprov);

        msaa_clear_pattern_interfaces(subitem_provider);
        subitem_provider->synthetic_kind = MSAA_SYNTHETIC_LISTVIEW_SUBITEM;
        subitem_provider->synthetic_item = V_I4(&provider->cid) - 1;
        subitem_provider->synthetic_subitem = subitem;
        subitem_provider->control_type = UIA_TextControlTypeId;
        subitem_provider->child_pos = subitem + 1;
        *out = &subitem_provider->IRawElementProviderFragment_iface;
    }
    return S_OK;
}

static BOOL msaa_is_treeview_root(struct msaa_provider *provider)
{
    return provider->synthetic_kind == MSAA_SYNTHETIC_NONE && provider->hwnd &&
            msaa_hwnd_is_class(provider->hwnd, WC_TREEVIEWW) &&
            V_VT(&provider->cid) == VT_I4 && V_I4(&provider->cid) == CHILDID_SELF;
}

static HRESULT msaa_treeview_get_next_item(HWND hwnd, UINT which, HTREEITEM item, HTREEITEM *out)
{
    LRESULT result = 0;
    HRESULT hr;

    hr = uia_send_message_timeout(hwnd, TVM_GETNEXTITEM, which, (LPARAM)item,
            UIA_DEFAULT_MSG_TIMEOUT, &result);
    if (FAILED(hr))
        return hr;
    *out = (HTREEITEM)result;
    return S_OK;
}

static HRESULT msaa_treeview_get_item(HWND hwnd, HTREEITEM item_handle, UINT mask, TVITEMW *item)
{
    LRESULT result = 0;
    HRESULT hr;

    memset(item, 0, sizeof(*item));
    item->mask = mask;
    item->hItem = item_handle;
    hr = uia_send_struct_message(hwnd, TVM_GETITEMW, 0, item, sizeof(*item), TRUE, &result);
    if (FAILED(hr))
        return hr;
    return result ? S_OK : E_FAIL;
}

static HRESULT msaa_treeview_get_item_rect(HWND hwnd, HTREEITEM item_handle, RECT *rect)
{
    LRESULT result = 0;
    HRESULT hr;

    memset(rect, 0, sizeof(*rect));
    memcpy(rect, &item_handle, sizeof(item_handle));
    hr = uia_send_struct_message(hwnd, TVM_GETITEMRECT, TRUE, rect, sizeof(*rect), TRUE, &result);
    if (FAILED(hr))
        return hr;
    if (!result)
    {
        memset(rect, 0, sizeof(*rect));
        return S_OK;
    }
    MapWindowPoints(hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}

static HRESULT msaa_treeview_get_item_state(HWND hwnd, HTREEITEM item_handle, UINT mask, LONG *state)
{
    LRESULT result = 0;
    HRESULT hr;

    hr = uia_send_message_timeout(hwnd, TVM_GETITEMSTATE, (WPARAM)item_handle, mask,
            UIA_DEFAULT_MSG_TIMEOUT, &result);
    if (FAILED(hr))
        return hr;
    *state = (LONG)result;
    return S_OK;
}

static HRESULT msaa_treeview_get_expand_state(HWND hwnd, HTREEITEM item_handle,
        enum ExpandCollapseState *state)
{
    LONG item_state = 0;
    TVITEMW item;
    HRESULT hr;

    hr = msaa_treeview_get_item(hwnd, item_handle, TVIF_CHILDREN, &item);
    if (FAILED(hr))
        return hr;
    hr = msaa_treeview_get_item_state(hwnd, item_handle, TVIS_EXPANDED, &item_state);
    if (FAILED(hr))
        return hr;
    if (item_state & TVIS_EXPANDED)
        *state = ExpandCollapseState_Expanded;
    else if (item.cChildren > 0)
        *state = ExpandCollapseState_Collapsed;
    else
        *state = ExpandCollapseState_LeafNode;
    return S_OK;
}

static HRESULT msaa_treeview_expand_item(HWND hwnd, HTREEITEM item_handle, BOOL expand)
{
    enum ExpandCollapseState state;
    LRESULT result = 0;
    HRESULT hr;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (!IsWindowEnabled(hwnd))
        return UIA_E_ELEMENTNOTENABLED;
    hr = msaa_treeview_get_expand_state(hwnd, item_handle, &state);
    if (FAILED(hr))
        return hr;
    if (state == ExpandCollapseState_LeafNode)
        return UIA_E_INVALIDOPERATION;
    if ((expand && state == ExpandCollapseState_Expanded) ||
            (!expand && state == ExpandCollapseState_Collapsed))
        return S_OK;
    hr = uia_send_message_timeout(hwnd, TVM_EXPAND, expand ? TVE_EXPAND : TVE_COLLAPSE,
            (LPARAM)item_handle, UIA_DEFAULT_MSG_TIMEOUT, &result);
    if (FAILED(hr))
        return hr;
    return result ? S_OK : UIA_E_INVALIDOPERATION;
}

static BOOL msaa_check_root_acc(struct msaa_provider *msaa_prov)
{
    IAccessible *acc;
    HRESULT hr;

    if (msaa_prov->root_acc_check_ran)
        return msaa_prov->is_root_acc;

    msaa_prov->root_acc_check_ran = TRUE;
    if (V_I4(&msaa_prov->cid) != CHILDID_SELF || msaa_prov->parent)
        return FALSE;

    hr = AccessibleObjectFromWindow(msaa_prov->hwnd, OBJID_CLIENT, &IID_IAccessible, (void **)&acc);
    if (FAILED(hr))
        return FALSE;

    if (msaa_acc_compare(msaa_prov->acc, acc))
        msaa_prov->is_root_acc = TRUE;

    IAccessible_Release(acc);
    return msaa_prov->is_root_acc;
}

HRESULT WINAPI msaa_provider_QueryInterface(IRawElementProviderSimple *iface, REFIID riid, void **ppv)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_provider(iface);

    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IRawElementProviderSimple) || IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else if (IsEqualIID(riid, &IID_IRawElementProviderFragment))
        *ppv = &msaa_prov->IRawElementProviderFragment_iface;
    else if (IsEqualIID(riid, &IID_IRawElementProviderFragmentRoot))
        *ppv = &msaa_prov->IRawElementProviderFragmentRoot_iface;
    else if (IsEqualIID(riid, &IID_IInvokeProvider) && msaa_prov->IInvokeProvider_iface.lpVtbl)
        *ppv = &msaa_prov->IInvokeProvider_iface;
    else if (IsEqualIID(riid, &IID_IToggleProvider) && msaa_prov->IToggleProvider_iface.lpVtbl)
        *ppv = &msaa_prov->IToggleProvider_iface;
    else if (IsEqualIID(riid, &IID_IExpandCollapseProvider) && msaa_prov->IExpandCollapseProvider_iface.lpVtbl)
        *ppv = &msaa_prov->IExpandCollapseProvider_iface;
    else if (IsEqualIID(riid, &IID_IRangeValueProvider) && msaa_prov->IRangeValueProvider_iface.lpVtbl)
        *ppv = &msaa_prov->IRangeValueProvider_iface;
    else if (IsEqualIID(riid, &IID_IValueProvider) && msaa_prov->IValueProvider_iface.lpVtbl)
        *ppv = &msaa_prov->IValueProvider_iface;
    else if (IsEqualIID(riid, &IID_ISelectionProvider) && msaa_prov->ISelectionProvider_iface.lpVtbl)
        *ppv = &msaa_prov->ISelectionProvider_iface;
    else if (IsEqualIID(riid, &IID_ISelectionItemProvider) && msaa_prov->ISelectionItemProvider_iface.lpVtbl)
        *ppv = &msaa_prov->ISelectionItemProvider_iface;
    else if (IsEqualIID(riid, &IID_IScrollItemProvider) && msaa_prov->IScrollItemProvider_iface.lpVtbl)
        *ppv = &msaa_prov->IScrollItemProvider_iface;
    else if (IsEqualIID(riid, &IID_ILegacyIAccessibleProvider))
        *ppv = &msaa_prov->ILegacyIAccessibleProvider_iface;
    else if (IsEqualIID(riid, &IID_IProxyProviderWinEventHandler))
        *ppv = &msaa_prov->IProxyProviderWinEventHandler_iface;
#ifdef __LIBERNT__
    else if (IsEqualIID(riid, &IID_IAccIdentity))
        *ppv = &msaa_prov->IAccIdentity_iface;
#endif
    else
        return E_NOINTERFACE;

    IRawElementProviderSimple_AddRef(iface);
    return S_OK;
}

ULONG WINAPI msaa_provider_AddRef(IRawElementProviderSimple *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_provider(iface);
    ULONG refcount = InterlockedIncrement(&msaa_prov->refcount);

    TRACE("%p, refcount %ld\n", iface, refcount);

    return refcount;
}

ULONG WINAPI msaa_provider_Release(IRawElementProviderSimple *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_provider(iface);
    ULONG refcount = InterlockedDecrement(&msaa_prov->refcount);

    TRACE("%p, refcount %ld\n", iface, refcount);

    if (!refcount)
    {
        IAccessible_Release(msaa_prov->acc);
        if (msaa_prov->parent)
            IAccessible_Release(msaa_prov->parent);
        if (msaa_prov->ia2)
            IAccessible2_Release(msaa_prov->ia2);
        free(msaa_prov);
    }

    return refcount;
}

HRESULT WINAPI msaa_provider_get_ProviderOptions(IRawElementProviderSimple *iface,
        enum ProviderOptions *ret_val)
{
    TRACE("%p, %p\n", iface, ret_val);
    *ret_val = ProviderOptions_ServerSideProvider | ProviderOptions_UseComThreading;
    return S_OK;
}

static struct msaa_provider *impl_from_hwnd_invoke_provider(IInvokeProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IInvokeProvider_iface);
}

static HRESULT WINAPI hwnd_invoke_provider_QueryInterface(IInvokeProvider *iface, REFIID riid, void **out)
{
    struct msaa_provider *provider = impl_from_hwnd_invoke_provider(iface);

    return msaa_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, out);
}

static ULONG WINAPI hwnd_invoke_provider_AddRef(IInvokeProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_invoke_provider(iface);

    return msaa_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI hwnd_invoke_provider_Release(IInvokeProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_invoke_provider(iface);

    return msaa_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static void focus_native_window(HWND hwnd, DWORD target_thread)
{
    DWORD current_thread = GetCurrentThreadId();
    MSG message;

    if (current_thread == target_thread)
    {
        SetFocus(hwnd);
        return;
    }

    PeekMessageW(&message, NULL, 0, 0, PM_NOREMOVE);
    if (AttachThreadInput(current_thread, target_thread, TRUE))
    {
        SetFocus(hwnd);
        AttachThreadInput(current_thread, target_thread, FALSE);
    }
}

struct hwnd_invoke_request
{
    HWND hwnd;
    HMODULE module;
};

static void CALLBACK invoke_hwnd_button(PTP_CALLBACK_INSTANCE instance, void *context)
{
    struct hwnd_invoke_request *request = context;
    HWND hwnd = request->hwnd;
    DWORD target_thread = GetWindowThreadProcessId(hwnd, NULL);
    GUITHREADINFO gui_info = {sizeof(gui_info)};

    FreeLibraryWhenCallbackReturns(instance, request->module);
    free(request);
    if (!target_thread || !IsWindowEnabled(hwnd))
        return;

    if (!GetGUIThreadInfo(target_thread, &gui_info) || gui_info.hwndFocus != hwnd)
    {
        CallbackMayRunLong(instance);
        focus_native_window(hwnd, target_thread);
    }

    if (IsWindowEnabled(hwnd))
        PostMessageW(hwnd, BM_CLICK, 0, 0);
}

static HRESULT queue_hwnd_button_click(HWND hwnd)
{
    struct hwnd_invoke_request *request;
    HRESULT hr;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (!IsWindowEnabled(hwnd))
        return UIA_E_ELEMENTNOTENABLED;

    if (!(request = malloc(sizeof(*request))))
        return E_OUTOFMEMORY;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (const WCHAR *)&huia_module, &request->module))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        free(request);
        return hr;
    }
    request->hwnd = hwnd;
    if (!TrySubmitThreadpoolCallback(invoke_hwnd_button, request, NULL))
    {
        hr = HRESULT_FROM_WIN32(GetLastError());
        FreeLibrary(request->module);
        free(request);
        return hr;
    }

    return S_OK;
}

static HRESULT WINAPI hwnd_invoke_provider_Invoke(IInvokeProvider *iface)
{
    return queue_hwnd_button_click(impl_from_hwnd_invoke_provider(iface)->hwnd);
}

static const IInvokeProviderVtbl hwnd_invoke_provider_vtbl =
{
    hwnd_invoke_provider_QueryInterface,
    hwnd_invoke_provider_AddRef,
    hwnd_invoke_provider_Release,
    hwnd_invoke_provider_Invoke,
};


#ifdef __LIBERNT__
static struct msaa_provider *impl_from_msaa_invoke_provider(IInvokeProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IInvokeProvider_iface);
}

static HRESULT WINAPI msaa_invoke_provider_QueryInterface(IInvokeProvider *iface, REFIID riid, void **out)
{
    struct msaa_provider *provider = impl_from_msaa_invoke_provider(iface);

    return msaa_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, out);
}

static ULONG WINAPI msaa_invoke_provider_AddRef(IInvokeProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_invoke_provider(iface);

    return msaa_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI msaa_invoke_provider_Release(IInvokeProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_invoke_provider(iface);

    return msaa_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI msaa_invoke_provider_Invoke(IInvokeProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_invoke_provider(iface);

    if (provider->hwnd && IsWindow(provider->hwnd))
    {
        if (!IsWindowEnabled(provider->hwnd))
            return UIA_E_ELEMENTNOTENABLED;
        SetFocus(provider->hwnd);
    }
    return IAccessible_accDoDefaultAction(provider->acc, provider->cid);
}

static const IInvokeProviderVtbl msaa_invoke_provider_vtbl =
{
    msaa_invoke_provider_QueryInterface,
    msaa_invoke_provider_AddRef,
    msaa_invoke_provider_Release,
    msaa_invoke_provider_Invoke,
};
#endif

#ifdef __LIBERNT__
static struct msaa_provider *impl_from_msaa_scroll_item_provider(IScrollItemProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IScrollItemProvider_iface);
}

static HRESULT WINAPI msaa_scroll_item_provider_QueryInterface(IScrollItemProvider *iface, REFIID riid, void **out)
{
    struct msaa_provider *provider = impl_from_msaa_scroll_item_provider(iface);

    return msaa_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, out);
}

static ULONG WINAPI msaa_scroll_item_provider_AddRef(IScrollItemProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_scroll_item_provider(iface);

    return msaa_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI msaa_scroll_item_provider_Release(IScrollItemProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_scroll_item_provider(iface);

    return msaa_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI msaa_scroll_item_provider_ScrollIntoView(IScrollItemProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_scroll_item_provider(iface);
    LONG index;

    if (!provider->hwnd || !IsWindow(provider->hwnd) || V_VT(&provider->cid) != VT_I4 || V_I4(&provider->cid) <= 0)
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (provider->synthetic_kind == MSAA_SYNTHETIC_TREEVIEW_ITEM)
    {
        LRESULT result;

        HRESULT hr = uia_send_message_timeout(provider->hwnd, TVM_ENSUREVISIBLE, 0,
                (LPARAM)provider->synthetic_tree_item, UIA_DEFAULT_MSG_TIMEOUT, &result);

        return FAILED(hr) ? hr : S_OK;
    }
    index = V_I4(&provider->cid) - 1;
    if (msaa_hwnd_is_class(provider->hwnd, WC_LISTBOXW))
    {
        RECT item, client;
        LONG top_index = -1;

        if (SendMessageW(provider->hwnd, LB_GETITEMRECT, index, (LPARAM)&item) == LB_ERR ||
                !GetClientRect(provider->hwnd, &client))
            return UIA_E_ELEMENTNOTAVAILABLE;
        if (item.top < client.top)
            top_index = index;
        else if (item.bottom > client.bottom)
        {
            LONG item_height = max(item.bottom - item.top, 1);
            LONG visible = max((client.bottom - client.top) / item_height, 1);

            top_index = max(index - visible + 1, 0);
        }
        if (top_index >= 0)
            SendMessageW(provider->hwnd, LB_SETTOPINDEX, top_index, 0);
        return S_OK;
    }
    if (msaa_hwnd_is_class(provider->hwnd, WC_LISTVIEWW))
    {
        SendMessageW(provider->hwnd, LVM_ENSUREVISIBLE, index, FALSE);
        return S_OK;
    }
    return S_OK;
}

static const IScrollItemProviderVtbl msaa_scroll_item_provider_vtbl =
{
    msaa_scroll_item_provider_QueryInterface,
    msaa_scroll_item_provider_AddRef,
    msaa_scroll_item_provider_Release,
    msaa_scroll_item_provider_ScrollIntoView,
};
#endif

#ifdef __LIBERNT__
static struct msaa_provider *impl_from_msaa_value_provider(IValueProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IValueProvider_iface);
}

static HRESULT WINAPI msaa_value_provider_QueryInterface(IValueProvider *iface, REFIID riid, void **out)
{
    struct msaa_provider *provider = impl_from_msaa_value_provider(iface);

    return msaa_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, out);
}

static ULONG WINAPI msaa_value_provider_AddRef(IValueProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_value_provider(iface);

    return msaa_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI msaa_value_provider_Release(IValueProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_value_provider(iface);

    return msaa_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI msaa_value_provider_SetValue(IValueProvider *iface, LPCWSTR value)
{
    struct msaa_provider *provider = impl_from_msaa_value_provider(iface);
    BSTR msaa_value;
    HRESULT hr;

    if (provider->hwnd && !IsWindowEnabled(provider->hwnd))
        return UIA_E_ELEMENTNOTENABLED;
    msaa_value = SysAllocString(value);
    if (value && !msaa_value)
        return E_OUTOFMEMORY;
    hr = IAccessible_put_accValue(provider->acc, provider->cid, msaa_value);
    SysFreeString(msaa_value);
    return hr;
}

static HRESULT WINAPI msaa_value_provider_get_Value(IValueProvider *iface, BSTR *out)
{
    struct msaa_provider *provider = impl_from_msaa_value_provider(iface);
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
    hr = IAccessible_get_accValue(provider->acc, provider->cid, out);
    if (hr == S_FALSE && !*out)
    {
        *out = SysAllocString(L"");
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    return hr;
}

static HRESULT WINAPI msaa_value_provider_get_IsReadOnly(IValueProvider *iface, BOOL *out)
{
    struct msaa_provider *provider = impl_from_msaa_value_provider(iface);
    VARIANT state;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = FALSE;
    VariantInit(&state);
    hr = IAccessible_get_accState(provider->acc, provider->cid, &state);
    if (SUCCEEDED(hr) && V_VT(&state) == VT_I4)
        *out = !!(V_I4(&state) & STATE_SYSTEM_READONLY);
    VariantClear(&state);
    return hr;
}

static const IValueProviderVtbl msaa_value_provider_vtbl =
{
    msaa_value_provider_QueryInterface,
    msaa_value_provider_AddRef,
    msaa_value_provider_Release,
    msaa_value_provider_SetValue,
    msaa_value_provider_get_Value,
    msaa_value_provider_get_IsReadOnly,
};
#endif

static DWORD msaa_button_check_state(HWND hwnd);

static struct msaa_provider *impl_from_hwnd_toggle_provider(IToggleProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IToggleProvider_iface);
}

static HRESULT WINAPI hwnd_toggle_provider_QueryInterface(IToggleProvider *iface, REFIID riid, void **out)
{
    struct msaa_provider *provider = impl_from_hwnd_toggle_provider(iface);

    return msaa_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, out);
}

static ULONG WINAPI hwnd_toggle_provider_AddRef(IToggleProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_toggle_provider(iface);

    return msaa_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI hwnd_toggle_provider_Release(IToggleProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_toggle_provider(iface);

    return msaa_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI hwnd_toggle_provider_Toggle(IToggleProvider *iface)
{
    return queue_hwnd_button_click(impl_from_hwnd_toggle_provider(iface)->hwnd);
}

static HRESULT WINAPI hwnd_toggle_provider_get_ToggleState(IToggleProvider *iface, enum ToggleState *out)
{
    struct msaa_provider *provider = impl_from_hwnd_toggle_provider(iface);

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;

    switch (msaa_button_check_state(provider->hwnd))
    {
    case BST_CHECKED:
        *out = ToggleState_On;
        break;
    case BST_INDETERMINATE:
        *out = ToggleState_Indeterminate;
        break;
    default:
        *out = ToggleState_Off;
        break;
    }
    return S_OK;
}

static const IToggleProviderVtbl hwnd_toggle_provider_vtbl =
{
    hwnd_toggle_provider_QueryInterface,
    hwnd_toggle_provider_AddRef,
    hwnd_toggle_provider_Release,
    hwnd_toggle_provider_Toggle,
    hwnd_toggle_provider_get_ToggleState,
};

static struct msaa_provider *impl_from_hwnd_expand_collapse_provider(IExpandCollapseProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IExpandCollapseProvider_iface);
}

static HRESULT WINAPI hwnd_expand_collapse_provider_QueryInterface(IExpandCollapseProvider *iface,
        REFIID riid, void **out)
{
    struct msaa_provider *provider = impl_from_hwnd_expand_collapse_provider(iface);

    return msaa_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, out);
}

static ULONG WINAPI hwnd_expand_collapse_provider_AddRef(IExpandCollapseProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_expand_collapse_provider(iface);

    return msaa_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI hwnd_expand_collapse_provider_Release(IExpandCollapseProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_expand_collapse_provider(iface);

    return msaa_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static BOOL msaa_nonclient_system_menu_expanded(void)
{
    GUITHREADINFO info = { sizeof(info) };
    HWND menu;

    if (!GetGUIThreadInfo(0, &info) || !(info.flags & GUI_SYSTEMMENUMODE))
        return FALSE;
    menu = FindWindowExW(NULL, NULL, L"#32768", NULL);
    return menu && IsWindowVisible(menu);
}

static BOOL msaa_provider_is_system_menu_item(struct msaa_provider *provider)
{
    return provider->object_id == OBJID_SYSMENU && V_VT(&provider->cid) == VT_I4 &&
            V_I4(&provider->cid) == 1;
}

static HRESULT hwnd_combo_show_dropdown(HWND hwnd, BOOL expand)
{
    LRESULT result;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (!IsWindowEnabled(hwnd))
        return UIA_E_ELEMENTNOTENABLED;

    return uia_send_message_timeout(hwnd, CB_SHOWDROPDOWN, expand, 0, UIA_DEFAULT_MSG_TIMEOUT, &result);
}

static HRESULT WINAPI hwnd_expand_collapse_provider_Expand(IExpandCollapseProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_expand_collapse_provider(iface);

    if (provider->synthetic_kind == MSAA_SYNTHETIC_TREEVIEW_ITEM)
        return msaa_treeview_expand_item(provider->hwnd, provider->synthetic_tree_item, TRUE);
    if (msaa_provider_is_system_menu_item(provider))
        return PostMessageW(provider->hwnd, WM_SYSCOMMAND, SC_KEYMENU, ' ') ? S_OK : E_FAIL;
    return hwnd_combo_show_dropdown(provider->hwnd, TRUE);
}

static HRESULT WINAPI hwnd_expand_collapse_provider_Collapse(IExpandCollapseProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_expand_collapse_provider(iface);

    if (provider->synthetic_kind == MSAA_SYNTHETIC_TREEVIEW_ITEM)
        return msaa_treeview_expand_item(provider->hwnd, provider->synthetic_tree_item, FALSE);
    if (msaa_provider_is_system_menu_item(provider))
    {
        keybd_event(VK_MENU, 0, 0, 0);
        keybd_event(VK_MENU, 0, KEYEVENTF_KEYUP, 0);
        return S_OK;
    }
    return hwnd_combo_show_dropdown(provider->hwnd, FALSE);
}

static HRESULT WINAPI hwnd_expand_collapse_provider_get_ExpandCollapseState(IExpandCollapseProvider *iface,
        enum ExpandCollapseState *out)
{
    struct msaa_provider *provider = impl_from_hwnd_expand_collapse_provider(iface);
    HWND hwnd = provider->hwnd;
    LRESULT expanded;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (provider->synthetic_kind == MSAA_SYNTHETIC_TREEVIEW_ITEM)
        return msaa_treeview_get_expand_state(hwnd, provider->synthetic_tree_item, out);
    if (msaa_provider_is_system_menu_item(provider))
    {
        *out = msaa_nonclient_system_menu_expanded() ? ExpandCollapseState_Expanded :
                ExpandCollapseState_Collapsed;
        return S_OK;
    }

    hr = uia_send_message_timeout(hwnd, CB_GETDROPPEDSTATE, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &expanded);
    if (SUCCEEDED(hr))
        *out = expanded ? ExpandCollapseState_Expanded : ExpandCollapseState_Collapsed;
    return hr;
}

static const IExpandCollapseProviderVtbl hwnd_expand_collapse_provider_vtbl =
{
    hwnd_expand_collapse_provider_QueryInterface,
    hwnd_expand_collapse_provider_AddRef,
    hwnd_expand_collapse_provider_Release,
    hwnd_expand_collapse_provider_Expand,
    hwnd_expand_collapse_provider_Collapse,
    hwnd_expand_collapse_provider_get_ExpandCollapseState,
};

static HRESULT msaa_treeview_get_acc_id(HWND hwnd, HTREEITEM item_handle, LONG *acc_id)
{
    LRESULT result = 0;
    HRESULT hr;

    hr = uia_send_message_timeout(hwnd, TVM_MAPHTREEITEMTOACCID, (WPARAM)item_handle, 0,
            UIA_DEFAULT_MSG_TIMEOUT, &result);
    if (FAILED(hr))
        return hr;
    if (!result)
        return E_FAIL;
    *acc_id = (LONG)result;
    return S_OK;
}

static HRESULT msaa_create_treeview_item_provider(struct msaa_provider *provider, HTREEITEM item_handle,
        IRawElementProviderFragment **out)
{
    IRawElementProviderSimple *elprov = NULL;
    LONG acc_id;
    HRESULT hr;

    *out = NULL;
    hr = msaa_treeview_get_acc_id(provider->hwnd, item_handle, &acc_id);
    if (FAILED(hr))
        return hr;
    hr = create_msaa_provider(provider->acc, acc_id, provider->hwnd, FALSE, FALSE, &elprov);
    if (FAILED(hr))
        return hr;
    {
        struct msaa_provider *item_provider = impl_from_msaa_provider(elprov);

        item_provider->synthetic_kind = MSAA_SYNTHETIC_TREEVIEW_ITEM;
        item_provider->synthetic_tree_item = item_handle;
        item_provider->control_type = UIA_TreeItemControlTypeId;
        item_provider->IExpandCollapseProvider_iface.lpVtbl = &hwnd_expand_collapse_provider_vtbl;
        *out = &item_provider->IRawElementProviderFragment_iface;
    }
    return S_OK;
}

static HRESULT msaa_create_treeview_root_provider(struct msaa_provider *provider,
        IRawElementProviderFragment **out)
{
    IRawElementProviderSimple *elprov = NULL;
    HRESULT hr;

    *out = NULL;
    hr = create_default_msaa_provider(provider->hwnd, &elprov);
    if (FAILED(hr))
        return hr;
    *out = &impl_from_msaa_provider(elprov)->IRawElementProviderFragment_iface;
    return S_OK;
}

static struct msaa_provider *impl_from_hwnd_range_value_provider(IRangeValueProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IRangeValueProvider_iface);
}

static HRESULT WINAPI hwnd_range_value_provider_QueryInterface(IRangeValueProvider *iface, REFIID riid, void **out)
{
    struct msaa_provider *provider = impl_from_hwnd_range_value_provider(iface);

    return msaa_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, out);
}

static ULONG WINAPI hwnd_range_value_provider_AddRef(IRangeValueProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_range_value_provider(iface);

    return msaa_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI hwnd_range_value_provider_Release(IRangeValueProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_range_value_provider(iface);

    return msaa_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT hwnd_trackbar_get_bounds(HWND hwnd, LONG *minimum, LONGLONG *span)
{
    LRESULT low, high;
    HRESULT hr;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    hr = uia_send_message_timeout(hwnd, TBM_GETRANGEMIN, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &low);
    if (FAILED(hr))
        return hr;
    hr = uia_send_message_timeout(hwnd, TBM_GETRANGEMAX, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &high);
    if (SUCCEEDED(hr))
    {
        *minimum = low;
        *span = (LONGLONG)(LONG)high - (LONG)low;
    }
    return hr;
}

static BOOL hwnd_scrollbar_get_info_bar(HWND hwnd, int bar, SCROLLINFO *info)
{
    memset(info, 0, sizeof(*info));
    info->cbSize = sizeof(*info);
    info->fMask = SIF_ALL;
    return GetScrollInfo(hwnd, bar, info);
}

static BOOL hwnd_scrollbar_get_info(HWND hwnd, SCROLLINFO *info)
{
    return hwnd_scrollbar_get_info_bar(hwnd, SB_CTL, info);
}

static int msaa_range_scrollbar_bar(const struct msaa_provider *provider)
{
    if (provider->range_value_kind != MSAA_RANGE_VALUE_NONCLIENT_SCROLLBAR)
        return SB_CTL;
    return provider->object_id == OBJID_HSCROLL ? SB_HORZ : SB_VERT;
}

static BOOL msaa_range_scrollbar_get_info(struct msaa_provider *provider, SCROLLINFO *info)
{
    return hwnd_scrollbar_get_info_bar(provider->hwnd, msaa_range_scrollbar_bar(provider), info);
}

static LONG hwnd_scrollbar_maximum(const SCROLLINFO *info)
{
    return info->nMax - info->nPage + (info->nPage > 0 ? 1 : 0);
}

static BOOL hwnd_scrollbar_has_thumb(HWND hwnd)
{
    SCROLLBARINFO bar_info;
    DWORD style;
    LONG length, arrow;

    memset(&bar_info, 0, sizeof(bar_info));
    bar_info.cbSize = sizeof(bar_info);
    if (!GetScrollBarInfo(hwnd, OBJID_CLIENT, &bar_info))
        return TRUE;

    style = GetWindowLongW(hwnd, GWL_STYLE);
    if (style & SBS_VERT)
    {
        length = bar_info.rcScrollBar.bottom - bar_info.rcScrollBar.top;
        arrow = GetSystemMetrics(SM_CYVSCROLL);
    }
    else
    {
        length = bar_info.rcScrollBar.right - bar_info.rcScrollBar.left;
        arrow = GetSystemMetrics(SM_CXHSCROLL);
    }
    return length >= 5 * arrow / 2;
}

static BOOL hwnd_scrollbar_scrollable(HWND hwnd)
{
    SCROLLINFO info;

    if (!IsWindowEnabled(hwnd) || !hwnd_scrollbar_get_info(hwnd, &info))
        return FALSE;
    return info.nMax != info.nMin && info.nPage != info.nMax - info.nMin + 1;
}

static HRESULT hwnd_range_value_get_bounds(struct msaa_provider *provider, LONG *minimum, LONGLONG *span)
{
    if (provider->range_value_kind == MSAA_RANGE_VALUE_SCROLLBAR ||
            provider->range_value_kind == MSAA_RANGE_VALUE_NONCLIENT_SCROLLBAR)
    {
        SCROLLINFO info;
        LONG maximum;

        if (!msaa_range_scrollbar_get_info(provider, &info))
            return E_FAIL;
        maximum = hwnd_scrollbar_maximum(&info);
        *minimum = info.nMin;
        *span = (LONGLONG)maximum - info.nMin;
        return S_OK;
    }

    return hwnd_trackbar_get_bounds(provider->hwnd, minimum, span);
}

static HRESULT hwnd_range_value_get_position(struct msaa_provider *provider, LRESULT *position)
{
    if (provider->range_value_kind == MSAA_RANGE_VALUE_SCROLLBAR ||
            provider->range_value_kind == MSAA_RANGE_VALUE_NONCLIENT_SCROLLBAR)
    {
        SCROLLINFO info;

        if (!msaa_range_scrollbar_get_info(provider, &info))
            return E_FAIL;
        *position = info.nPos;
        return S_OK;
    }

    return uia_send_message_timeout(provider->hwnd,
            provider->range_value_kind == MSAA_RANGE_VALUE_PROGRESS ? PBM_GETPOS : TBM_GETPOS,
            0, 0, UIA_DEFAULT_MSG_TIMEOUT, position);
}

static HRESULT WINAPI hwnd_range_value_provider_SetValue(IRangeValueProvider *iface, double value)
{
    struct msaa_provider *provider = impl_from_hwnd_range_value_provider(iface);
    HWND hwnd = provider->hwnd, parent;
    LRESULT current, ignored;
    LONG minimum, position;
    LONGLONG span;
    HRESULT hr;
    UINT message;

    if (provider->range_value_read_only)
        return UIA_E_INVALIDOPERATION;
    if (!(value > -1.0 && value < 101.0))
        return E_INVALIDARG;

    hr = hwnd_range_value_get_bounds(provider, &minimum, &span);
    if (FAILED(hr))
        return hr;
    position = minimum + span * (LONG)value / 100;
    hr = hwnd_range_value_get_position(provider, &current);
    if (FAILED(hr) || (LONG)current == position)
        return hr;

    if (provider->range_value_kind == MSAA_RANGE_VALUE_SCROLLBAR)
    {
        SetScrollPos(hwnd, SB_CTL, position, TRUE);
        return S_OK;
    }
    if (provider->range_value_kind == MSAA_RANGE_VALUE_NONCLIENT_SCROLLBAR)
    {
        UINT message = msaa_range_scrollbar_bar(provider) == SB_VERT ? WM_VSCROLL : WM_HSCROLL;

        hr = uia_send_message_timeout(hwnd, message, MAKELONG(SB_THUMBPOSITION, position),
                0, UIA_DEFAULT_MSG_TIMEOUT, &ignored);
        if (FAILED(hr))
            return hr;
        return uia_send_message_timeout(hwnd, message, MAKELONG(SB_THUMBTRACK, position),
                0, UIA_DEFAULT_MSG_TIMEOUT, &ignored);
    }

    hr = uia_send_message_timeout(hwnd, TBM_SETPOS, TRUE, position, UIA_DEFAULT_MSG_TIMEOUT, &ignored);
    if (FAILED(hr) || !(parent = GetParent(hwnd)))
        return hr;

    message = GetWindowLongW(hwnd, GWL_STYLE) & TBS_VERT ? WM_VSCROLL : WM_HSCROLL;
    return uia_send_message_timeout(parent, message, TB_ENDTRACK, (LPARAM)hwnd, UIA_DEFAULT_MSG_TIMEOUT, &ignored);
}

static HRESULT WINAPI hwnd_range_value_provider_get_Value(IRangeValueProvider *iface, double *out)
{
    struct msaa_provider *provider = impl_from_hwnd_range_value_provider(iface);
    LONG minimum;
    LONGLONG span;
    HRESULT hr;
    LRESULT pos;

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;

    hr = hwnd_range_value_get_position(provider, &pos);
    if (FAILED(hr))
        return hr;
    if (provider->range_value_kind == MSAA_RANGE_VALUE_PROGRESS)
    {
        *out = (LONG)pos;
        return S_OK;
    }

    hr = hwnd_range_value_get_bounds(provider, &minimum, &span);
    if (FAILED(hr))
        return hr;
    *out = span > 0 ? ((LONGLONG)(LONG)pos - minimum) * 100 / span : 0;
    return S_OK;
}

static HRESULT WINAPI hwnd_range_value_provider_get_IsReadOnly(IRangeValueProvider *iface, BOOL *out)
{
    struct msaa_provider *provider = impl_from_hwnd_range_value_provider(iface);

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (provider->range_value_kind == MSAA_RANGE_VALUE_SCROLLBAR)
        *out = !IsWindowEnabled(provider->hwnd) || !hwnd_scrollbar_has_thumb(provider->hwnd);
    else if (provider->range_value_kind == MSAA_RANGE_VALUE_NONCLIENT_SCROLLBAR)
        *out = !IsWindowEnabled(provider->hwnd);
    else
        *out = provider->range_value_read_only;
    return S_OK;
}

static HRESULT hwnd_range_value_get_limit(IRangeValueProvider *iface, BOOL minimum, double *out)
{
    struct msaa_provider *provider = impl_from_hwnd_range_value_provider(iface);
    LRESULT limit;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (provider->range_value_kind != MSAA_RANGE_VALUE_PROGRESS)
    {
        *out = minimum ? 0.0 : 100.0;
        return S_OK;
    }

    hr = uia_send_message_timeout(provider->hwnd, PBM_GETRANGE, minimum, 0, UIA_DEFAULT_MSG_TIMEOUT, &limit);
    if (SUCCEEDED(hr))
        *out = (LONG)limit;
    return hr;
}

static HRESULT WINAPI hwnd_range_value_provider_get_Maximum(IRangeValueProvider *iface, double *out)
{
    return hwnd_range_value_get_limit(iface, FALSE, out);
}

static HRESULT WINAPI hwnd_range_value_provider_get_Minimum(IRangeValueProvider *iface, double *out)
{
    return hwnd_range_value_get_limit(iface, TRUE, out);
}

static HRESULT WINAPI hwnd_range_value_provider_get_LargeChange(IRangeValueProvider *iface, double *out)
{
    struct msaa_provider *provider = impl_from_hwnd_range_value_provider(iface);

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    *out = provider->range_value_kind == MSAA_RANGE_VALUE_PROGRESS ? NAN : 0.0;
    return S_OK;
}

static HRESULT WINAPI hwnd_range_value_provider_get_SmallChange(IRangeValueProvider *iface, double *out)
{
    struct msaa_provider *provider = impl_from_hwnd_range_value_provider(iface);
    HWND hwnd = provider->hwnd;
    LONGLONG span, steps;
    LRESULT line;
    LONG minimum;
    HRESULT hr;

    if (!out)
        return E_POINTER;
    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (provider->range_value_kind == MSAA_RANGE_VALUE_PROGRESS)
    {
        *out = NAN;
        return S_OK;
    }
    if (provider->range_value_kind == MSAA_RANGE_VALUE_SCROLLBAR ||
            provider->range_value_kind == MSAA_RANGE_VALUE_NONCLIENT_SCROLLBAR)
    {
        *out = 1.0;
        return S_OK;
    }

    hr = hwnd_range_value_get_bounds(provider, &minimum, &span);
    if (FAILED(hr))
        return hr;
    hr = uia_send_message_timeout(hwnd, TBM_GETLINESIZE, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &line);
    if (SUCCEEDED(hr))
    {
        steps = (LONG)line > 0 ? span / (LONG)line : 0;
        *out = steps > 0 ? 100.0 / steps : 100.0;
    }
    return hr;
}

static const IRangeValueProviderVtbl hwnd_range_value_provider_vtbl =
{
    hwnd_range_value_provider_QueryInterface,
    hwnd_range_value_provider_AddRef,
    hwnd_range_value_provider_Release,
    hwnd_range_value_provider_SetValue,
    hwnd_range_value_provider_get_Value,
    hwnd_range_value_provider_get_IsReadOnly,
    hwnd_range_value_provider_get_Maximum,
    hwnd_range_value_provider_get_Minimum,
    hwnd_range_value_provider_get_LargeChange,
    hwnd_range_value_provider_get_SmallChange,
};

static struct msaa_provider *impl_from_hwnd_value_provider(IValueProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IValueProvider_iface);
}

static HRESULT WINAPI hwnd_value_provider_QueryInterface(IValueProvider *iface, REFIID riid, void **out)
{
    struct msaa_provider *provider = impl_from_hwnd_value_provider(iface);

    return msaa_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, out);
}

static ULONG WINAPI hwnd_value_provider_AddRef(IValueProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_value_provider(iface);

    return msaa_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI hwnd_value_provider_Release(IValueProvider *iface)
{
    struct msaa_provider *provider = impl_from_hwnd_value_provider(iface);

    return msaa_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT hwnd_edit_get_text(struct msaa_provider *provider, HWND hwnd, BSTR *out)
{
    WCHAR *buf;
    LRESULT len;
    HRESULT hr;

    *out = NULL;
    if (!IsWindow(hwnd))
        return S_OK;
    if (!provider->value_combobox && (GetWindowLongW(hwnd, GWL_STYLE) & ES_PASSWORD))
    {
        *out = SysAllocString(L"");
        return *out ? S_OK : E_OUTOFMEMORY;
    }

    hr = uia_send_message_timeout(hwnd, WM_GETTEXTLENGTH, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &len);
    if (FAILED(hr))
        return hr;
    if (len < 0 || len > (LRESULT)(ULONG_MAX / sizeof(*buf) - 1))
        return E_FAIL;
    if (!(buf = calloc(len + 1, sizeof(*buf))))
        return E_OUTOFMEMORY;

    hr = uia_send_message_timeout(hwnd, WM_GETTEXT, len + 1, (LPARAM)buf, UIA_DEFAULT_MSG_TIMEOUT, &len);
    if (SUCCEEDED(hr))
    {
        *out = SysAllocString(buf);
        if (!*out)
            hr = E_OUTOFMEMORY;
    }
    free(buf);
    return hr;
}

static HRESULT WINAPI hwnd_value_provider_SetValue(IValueProvider *iface, LPCWSTR value)
{
    struct msaa_provider *provider = impl_from_hwnd_value_provider(iface);
    HWND hwnd = provider->hwnd;
    LRESULT result;
    HRESULT hr;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTENABLED;
    if (!IsWindowEnabled(hwnd))
        return UIA_E_ELEMENTNOTENABLED;
    if (provider->value_combobox)
    {
        DWORD style = GetWindowLongW(hwnd, GWL_STYLE);
        HWND parent;

        if ((style & CBS_DROPDOWNLIST) == CBS_DROPDOWNLIST)
        {
            LRESULT index;

            hr = uia_send_message_timeout(hwnd, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)(value ? value : L""),
                    UIA_DEFAULT_MSG_TIMEOUT, &index);
            if (FAILED(hr))
                return hr;
            return index == CB_ERR ? UIA_E_INVALIDOPERATION : S_OK;
        }
        hr = uia_send_message_timeout(hwnd, WM_SETTEXT, 0, (LPARAM)(value ? value : L""),
                UIA_DEFAULT_MSG_TIMEOUT, &result);
        if (FAILED(hr) || !result)
            return FAILED(hr) ? hr : E_FAIL;
        if ((parent = GetParent(hwnd)))
        {
            UINT id = GetWindowLongW(hwnd, GWLP_ID);
            return uia_send_message_timeout(parent, WM_COMMAND, MAKELONG(id, CBN_EDITUPDATE),
                    (LPARAM)hwnd, UIA_DEFAULT_MSG_TIMEOUT, &result);
        }
        return S_OK;
    }
    if (GetWindowLongW(hwnd, GWL_STYLE) & ES_READONLY)
        return UIA_E_INVALIDOPERATION;

    hr = uia_send_message_timeout(hwnd, WM_SETTEXT, 0, (LPARAM)(value ? value : L""),
            UIA_DEFAULT_MSG_TIMEOUT, &result);
    if (SUCCEEDED(hr) && !result)
        hr = E_FAIL;
    return hr;
}

static HRESULT WINAPI hwnd_value_provider_get_Value(IValueProvider *iface, BSTR *out)
{
    struct msaa_provider *provider = impl_from_hwnd_value_provider(iface);

    if (!out)
        return E_POINTER;
    return hwnd_edit_get_text(provider, provider->hwnd, out);
}

static HRESULT WINAPI hwnd_value_provider_get_IsReadOnly(IValueProvider *iface, BOOL *out)
{
    struct msaa_provider *provider = impl_from_hwnd_value_provider(iface);

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
    {
        *out = FALSE;
        return S_OK;
    }
    if (provider->value_combobox)
        *out = FALSE;
    else
        *out = !!(GetWindowLongW(provider->hwnd, GWL_STYLE) & ES_READONLY);
    return S_OK;
}

static const IValueProviderVtbl hwnd_value_provider_vtbl =
{
    hwnd_value_provider_QueryInterface,
    hwnd_value_provider_AddRef,
    hwnd_value_provider_Release,
    hwnd_value_provider_SetValue,
    hwnd_value_provider_get_Value,
    hwnd_value_provider_get_IsReadOnly,
};

HRESULT WINAPI msaa_provider_GetPatternProvider(IRawElementProviderSimple *iface,
        PATTERNID pattern_id, IUnknown **ret_val)
{
    struct msaa_provider *provider = impl_from_msaa_provider(iface);

    TRACE("%p, %d, %p\n", iface, pattern_id, ret_val);

    *ret_val = NULL;
    switch (pattern_id)
    {
    case UIA_InvokePatternId:
        if (provider->IInvokeProvider_iface.lpVtbl)
            return IRawElementProviderSimple_QueryInterface(iface, &IID_IUnknown, (void **)ret_val);
        break;

    case UIA_TogglePatternId:
        if (provider->IToggleProvider_iface.lpVtbl)
            return IRawElementProviderSimple_QueryInterface(iface, &IID_IUnknown, (void **)ret_val);
        break;

    case UIA_ExpandCollapsePatternId:
        if (provider->IExpandCollapseProvider_iface.lpVtbl)
            return IRawElementProviderSimple_QueryInterface(iface, &IID_IUnknown, (void **)ret_val);
        break;

    case UIA_RangeValuePatternId:
        if (provider->IRangeValueProvider_iface.lpVtbl)
            return IRawElementProviderSimple_QueryInterface(iface, &IID_IUnknown, (void **)ret_val);
        break;

    case UIA_ValuePatternId:
        if (provider->IValueProvider_iface.lpVtbl)
            return IRawElementProviderSimple_QueryInterface(iface, &IID_IUnknown, (void **)ret_val);
        break;

    case UIA_SelectionPatternId:
        if (provider->ISelectionProvider_iface.lpVtbl)
            return IRawElementProviderSimple_QueryInterface(iface, &IID_IUnknown, (void **)ret_val);
        break;

    case UIA_SelectionItemPatternId:
        if (provider->ISelectionItemProvider_iface.lpVtbl)
            return IRawElementProviderSimple_QueryInterface(iface, &IID_IUnknown, (void **)ret_val);
        break;

    case UIA_ScrollItemPatternId:
        if (provider->IScrollItemProvider_iface.lpVtbl)
            return IRawElementProviderSimple_QueryInterface(iface, &IID_IUnknown, (void **)ret_val);
        break;

    case UIA_LegacyIAccessiblePatternId:
        return IRawElementProviderSimple_QueryInterface(iface, &IID_IUnknown, (void **)ret_val);

    default:
        FIXME("Unimplemented patternId %d\n", pattern_id);
        break;
    }

    return S_OK;
}

HRESULT WINAPI msaa_provider_GetPropertyValue(IRawElementProviderSimple *iface,
        PROPERTYID prop_id, VARIANT *ret_val)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_provider(iface);
    HRESULT hr;
    VARIANT v;

    TRACE("%p, %d, %p\n", iface, prop_id, ret_val);

    VariantInit(ret_val);
    VariantInit(&v);
    switch (prop_id)
    {
    case UIA_ProviderDescriptionPropertyId:
        V_VT(ret_val) = VT_BSTR;
        V_BSTR(ret_val) = SysAllocString(L"Wine: MSAA Proxy");
        break;

    case UIA_ControlTypePropertyId:
        if (!msaa_prov->control_type)
        {
            hr = IAccessible_get_accRole(msaa_prov->acc, msaa_prov->cid, &v);
            if (SUCCEEDED(hr) && (V_VT(&v) == VT_I4))
            {
                msaa_prov->control_type = msaa_role_to_uia_control_type(V_I4(&v));
#ifdef __LIBERNT__
                if (V_I4(&v) == ROLE_SYSTEM_COLUMNHEADER)
                {
                    VARIANT self_id, self_role;

                    VariantInit(&self_role);
                    variant_init_i4(&self_id, CHILDID_SELF);
                    hr = IAccessible_get_accRole(msaa_prov->acc, self_id, &self_role);
                    if (SUCCEEDED(hr) && V_VT(&self_role) == VT_I4 &&
                            V_I4(&self_role) == ROLE_SYSTEM_ROW)
                        msaa_prov->control_type = UIA_HeaderControlTypeId;
                    VariantClear(&self_role);
                }
#endif
            }
        }

        if (msaa_prov->control_type)
            variant_init_i4(ret_val, msaa_prov->control_type);

        break;

    case UIA_HasKeyboardFocusPropertyId:
        hr = msaa_check_acc_state_hres(msaa_prov->acc, msaa_prov->cid, STATE_SYSTEM_FOCUSED);
        if (FAILED(hr))
            return hr;

        variant_init_bool(ret_val, hr == S_OK);
        break;

    case UIA_IsKeyboardFocusablePropertyId:
        hr = msaa_check_acc_state_hres(msaa_prov->acc, msaa_prov->cid, STATE_SYSTEM_FOCUSABLE);
        if (FAILED(hr))
            return hr;

        variant_init_bool(ret_val, hr == S_OK);
        break;

    case UIA_IsEnabledPropertyId:
        hr = msaa_check_acc_state_hres(msaa_prov->acc, msaa_prov->cid, STATE_SYSTEM_UNAVAILABLE);
        if (FAILED(hr))
            return hr;

        variant_init_bool(ret_val, hr == S_FALSE);
        break;

    case UIA_IsPasswordPropertyId:
        hr = msaa_check_acc_state_hres(msaa_prov->acc, msaa_prov->cid, STATE_SYSTEM_PROTECTED);
        if (FAILED(hr))
            return hr;

        variant_init_bool(ret_val, hr == S_OK);
        break;

#ifdef __LIBERNT__
    case UIA_AutomationIdPropertyId:
        if ((msaa_prov->object_id == OBJID_VSCROLL || msaa_prov->object_id == OBJID_HSCROLL) &&
                msaa_prov->hwnd)
        {
            static const WCHAR *scrollbar_ids[] = {
                NULL, L"UpButton", L"UpPageButton", L"ScrollbarThumb", L"DownPageButton", L"DownButton"
            };
            const WCHAR *automation_id = NULL;

            if (V_I4(&msaa_prov->cid) == CHILDID_SELF)
                automation_id = msaa_prov->object_id == OBJID_VSCROLL ?
                        L"NonClientVerticalScrollBar" : L"NonClientHorizontalScrollBar";
            else if (V_I4(&msaa_prov->cid) >= 1 && V_I4(&msaa_prov->cid) <= 5)
                automation_id = scrollbar_ids[V_I4(&msaa_prov->cid)];
            if (automation_id)
            {
                V_VT(ret_val) = VT_BSTR;
                V_BSTR(ret_val) = SysAllocString(automation_id);
                if (!V_BSTR(ret_val))
                    return E_OUTOFMEMORY;
            }
        }
        else if (msaa_prov->object_id == OBJID_SYSMENU && V_I4(&msaa_prov->cid) == CHILDID_SELF)
        {
            V_VT(ret_val) = VT_BSTR;
            V_BSTR(ret_val) = SysAllocString(L"MenuBar");
            if (!V_BSTR(ret_val))
                return E_OUTOFMEMORY;
        }
        else if (V_I4(&msaa_prov->cid) == 2 && msaa_prov->hwnd &&
                msaa_hwnd_is_class(msaa_prov->hwnd, L"ComboBox"))
        {
            V_VT(ret_val) = VT_BSTR;
            V_BSTR(ret_val) = SysAllocString(L"DropDown");
            if (!V_BSTR(ret_val))
                return E_OUTOFMEMORY;
        }
        else if ((V_I4(&msaa_prov->cid) == 1 || V_I4(&msaa_prov->cid) == 2) && msaa_prov->hwnd &&
                msaa_hwnd_is_class(msaa_prov->hwnd, UPDOWN_CLASSW))
        {
            V_VT(ret_val) = VT_BSTR;
            V_BSTR(ret_val) = SysAllocString(V_I4(&msaa_prov->cid) == 1 ? L"MoreButton" : L"LessButton");
            if (!V_BSTR(ret_val))
                return E_OUTOFMEMORY;
        }
        else if (msaa_prov->hwnd && msaa_hwnd_is_class(msaa_prov->hwnd, WC_SCROLLBARW) &&
                V_I4(&msaa_prov->cid) >= 1 && V_I4(&msaa_prov->cid) <= 5)
        {
            static const WCHAR *scrollbar_ids[] = {
                NULL, L"UpButton", L"UpPageButton", L"ScrollbarThumb", L"DownPageButton", L"DownButton"
            };

            V_VT(ret_val) = VT_BSTR;
            V_BSTR(ret_val) = SysAllocString(scrollbar_ids[V_I4(&msaa_prov->cid)]);
            if (!V_BSTR(ret_val))
                return E_OUTOFMEMORY;
        }
        else if (msaa_prov->hwnd && msaa_hwnd_is_class(msaa_prov->hwnd, WC_HEADERW))
        {
            WCHAR automation_id[32];

            if (V_I4(&msaa_prov->cid) == CHILDID_SELF)
                lstrcpyW(automation_id, L"Header");
            else if (V_I4(&msaa_prov->cid) > 0)
                swprintf(automation_id, ARRAY_SIZE(automation_id), L"HeaderItem %ld", V_I4(&msaa_prov->cid) - 1);
            else
                break;
            V_VT(ret_val) = VT_BSTR;
            V_BSTR(ret_val) = SysAllocString(automation_id);
            if (!V_BSTR(ret_val))
                return E_OUTOFMEMORY;
        }
        break;
#endif

    case UIA_NamePropertyId:
    {
        BSTR name = NULL;

        if (msaa_prov->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM)
            hr = msaa_listview_get_item_text(msaa_prov->hwnd, msaa_prov->synthetic_item,
                    msaa_prov->synthetic_subitem, &name);
        else
            hr = IAccessible_get_accName(msaa_prov->acc, msaa_prov->cid, &name);
#ifdef __LIBERNT__
        if (SUCCEEDED(hr) && !name)
        {
            name = SysAllocString(L"");
            if (!name)
                return E_OUTOFMEMORY;
        }
#endif
        if (SUCCEEDED(hr) && name)
        {
            V_VT(ret_val) = VT_BSTR;
            V_BSTR(ret_val) = name;
        }
        break;
    }

#ifdef __LIBERNT__
    case UIA_HelpTextPropertyId:
    {
        BSTR help = NULL;

        hr = IAccessible_get_accHelp(msaa_prov->acc, msaa_prov->cid, &help);
        if (hr != S_OK)
        {
            SysFreeString(help);
            help = NULL;
        }
        V_VT(ret_val) = VT_BSTR;
        V_BSTR(ret_val) = help;
        break;
    }
#endif

    case UIA_IsOffscreenPropertyId:
    {
        RECT rect[2] = { 0 };
        RECT intersect_rect;
        LONG width, height;

        variant_init_bool(ret_val, FALSE);
        if (msaa_prov->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM)
        {
            hr = msaa_listview_get_subitem_rect(msaa_prov, &rect[0]);
            if (FAILED(hr))
                break;
        }
        else
        {
            if (msaa_check_acc_state(msaa_prov->acc, msaa_prov->cid, STATE_SYSTEM_OFFSCREEN))
            {
                variant_init_bool(ret_val, TRUE);
                break;
            }

            hr = IAccessible_accLocation(msaa_prov->acc, &rect[0].left, &rect[0].top, &width, &height,
                    msaa_prov->cid);
            if (FAILED(hr))
                break;

            rect[0].right = rect[0].left + width;
            rect[0].bottom = rect[0].top + height;
        }
        SetLastError(NOERROR);
        if (!GetClientRect(msaa_prov->hwnd, &rect[1]))
        {
            if (GetLastError() == ERROR_INVALID_WINDOW_HANDLE)
                variant_init_bool(ret_val, TRUE);
            break;
        }

        SetLastError(NOERROR);
        if (!MapWindowPoints(msaa_prov->hwnd, NULL, (POINT *)&rect[1], 2) && GetLastError())
        {
            if (GetLastError() == ERROR_INVALID_WINDOW_HANDLE)
                variant_init_bool(ret_val, TRUE);
            break;
        }

        variant_init_bool(ret_val, !IntersectRect(&intersect_rect, &rect[0], &rect[1]));
        break;
    }

    default:
        FIXME("Unimplemented propertyId %d\n", prop_id);
        break;
    }

    return S_OK;
}

HRESULT WINAPI msaa_provider_get_HostRawElementProvider(IRawElementProviderSimple *iface,
        IRawElementProviderSimple **ret_val)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_provider(iface);

    TRACE("%p, %p\n", iface, ret_val);

    *ret_val = NULL;
    if (msaa_check_root_acc(msaa_prov))
        return UiaHostProviderFromHwnd(msaa_prov->hwnd, ret_val);

    return S_OK;
}

static const IRawElementProviderSimpleVtbl msaa_provider_vtbl = {
    msaa_provider_QueryInterface,
    msaa_provider_AddRef,
    msaa_provider_Release,
    msaa_provider_get_ProviderOptions,
    msaa_provider_GetPatternProvider,
    msaa_provider_GetPropertyValue,
    msaa_provider_get_HostRawElementProvider,
};

#ifdef __LIBERNT__
struct nonclient_element_ref
{
    LONG object_id;
    LONG child_id;
};

static BOOL nonclient_object_supported(LONG object_id)
{
    switch (object_id)
    {
    case OBJID_SYSMENU:
    case OBJID_TITLEBAR:
    case OBJID_MENU:
    case OBJID_VSCROLL:
    case OBJID_HSCROLL:
    case OBJID_SIZEGRIP:
        return TRUE;
    default:
        return FALSE;
    }
}

static BOOL nonclient_titlebar_visible(HWND hwnd)
{
    TITLEBARINFO info = { sizeof(info) };
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE);

    return !(style & WS_CHILD) && (style & WS_CAPTION) == WS_CAPTION &&
            GetTitleBarInfo(hwnd, &info) && !(info.rgstate[0] & STATE_SYSTEM_INVISIBLE);
}

static BOOL nonclient_menu_visible(HWND hwnd)
{
    MENUBARINFO info = { sizeof(info) };

    if (GetWindowLongW(hwnd, GWL_STYLE) & WS_CHILD)
        return FALSE;
    if (!GetMenu(hwnd))
        return FALSE;
    if (GetMenuBarInfo(hwnd, OBJID_MENU, 0, &info) &&
            (info.rcBar.left == info.rcBar.right || info.rcBar.top == info.rcBar.bottom))
        return FALSE;
    return TRUE;
}

static BOOL nonclient_part_visible(HWND hwnd, LONG object_id)
{
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE);

    switch (object_id)
    {
    case OBJID_HSCROLL:
        return !!(style & WS_HSCROLL);
    case OBJID_VSCROLL:
        return !!(style & WS_VSCROLL);
    case OBJID_TITLEBAR:
        return nonclient_titlebar_visible(hwnd);
    case OBJID_MENU:
        return nonclient_menu_visible(hwnd);
    case OBJID_SIZEGRIP:
        return FALSE;
    default:
        return FALSE;
    }
}

static HRESULT create_nonclient_msaa_provider(HWND hwnd, LONG object_id, LONG child_id,
        IRawElementProviderSimple **out)
{
    IAccessible *acc = NULL;
    HRESULT hr;

    *out = NULL;
    hr = AccessibleObjectFromWindow(hwnd, object_id, &IID_IAccessible, (void **)&acc);
    if (FAILED(hr) || !acc)
        return FAILED(hr) ? hr : E_FAIL;

    hr = create_msaa_provider(acc, child_id, hwnd, FALSE, FALSE, out);
    if (SUCCEEDED(hr))
    {
        struct msaa_provider *provider = impl_from_msaa_provider(*out);

        provider->object_id = object_id;
        if (object_id == OBJID_TITLEBAR && child_id == CHILDID_SELF)
            provider->IValueProvider_iface.lpVtbl = &msaa_value_provider_vtbl;
        if (object_id == OBJID_SYSMENU && child_id == 1)
            provider->IExpandCollapseProvider_iface.lpVtbl = &hwnd_expand_collapse_provider_vtbl;
        if ((object_id == OBJID_VSCROLL || object_id == OBJID_HSCROLL) && child_id == CHILDID_SELF)
        {
            provider->IRangeValueProvider_iface.lpVtbl = &hwnd_range_value_provider_vtbl;
            provider->range_value_kind = MSAA_RANGE_VALUE_NONCLIENT_SCROLLBAR;
        }
    }
    IAccessible_Release(acc);
    return hr;
}

static HRESULT nonclient_provider_from_ref(HWND hwnd, const struct nonclient_element_ref *ref,
        IRawElementProviderFragment **out)
{
    IRawElementProviderSimple *elprov = NULL;
    HRESULT hr;

    *out = NULL;
    hr = create_nonclient_msaa_provider(hwnd, ref->object_id, ref->child_id, &elprov);
    if (FAILED(hr) || !elprov)
        return FAILED(hr) ? hr : E_FAIL;
    hr = IRawElementProviderSimple_QueryInterface(elprov, &IID_IRawElementProviderFragment, (void **)out);
    IRawElementProviderSimple_Release(elprov);
    return hr;
}

static const LONG nonclient_root_order[] = {
    OBJID_SIZEGRIP,
    OBJID_HSCROLL,
    OBJID_VSCROLL,
    OBJID_TITLEBAR,
    OBJID_MENU,
};

static BOOL nonclient_root_order_index(LONG object_id, int *index)
{
    int i;

    for (i = 0; i < ARRAY_SIZE(nonclient_root_order); i++)
    {
        if (nonclient_root_order[i] == object_id)
        {
            *index = i;
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL nonclient_root_child(HWND hwnd, int start, int direction, LONG *object_id)
{
    int i;

    for (i = start; i >= 0 && i < ARRAY_SIZE(nonclient_root_order); i += direction)
    {
        if (nonclient_part_visible(hwnd, nonclient_root_order[i]))
        {
            *object_id = nonclient_root_order[i];
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL nonclient_scrollbar_has_thumb(HWND hwnd, LONG object_id)
{
    int bar = object_id == OBJID_VSCROLL ? SB_VERT : SB_HORZ;
    SCROLLINFO info = { sizeof(info) };

    info.fMask = SIF_RANGE | SIF_PAGE;
    if (!GetScrollInfo(hwnd, bar, &info))
        return FALSE;
    return info.nMax != info.nMin && info.nPage != (UINT)(info.nMax - info.nMin + 1);
}

static BOOL nonclient_scroll_child_exposed(HWND hwnd, LONG object_id, LONG child_id)
{
    if (child_id == 1 || child_id == 5)
        return TRUE;
    if (child_id >= 2 && child_id <= 4)
        return nonclient_scrollbar_has_thumb(hwnd, object_id);
    return FALSE;
}

static BOOL nonclient_scroll_child_next(HWND hwnd, LONG object_id, LONG start, int direction,
        LONG *child_id)
{
    LONG child;

    for (child = start; child >= 1 && child <= CCHILDREN_SCROLLBAR; child += direction)
    {
        if (nonclient_scroll_child_exposed(hwnd, object_id, child))
        {
            *child_id = child;
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL nonclient_sysmenu_visible(HWND hwnd)
{
    return nonclient_titlebar_visible(hwnd) && (GetWindowLongW(hwnd, GWL_STYLE) & WS_SYSMENU);
}

static BOOL nonclient_titlebar_button_visible(HWND hwnd, LONG child_id)
{
    TITLEBARINFO info = { sizeof(info) };

    if (child_id < 2 || child_id > CCHILDREN_TITLEBAR)
        return FALSE;
    return GetTitleBarInfo(hwnd, &info) && !(info.rgstate[child_id] & STATE_SYSTEM_INVISIBLE);
}

static LONG nonclient_titlebar_child_index(const struct nonclient_element_ref *ref)
{
    if (ref->object_id == OBJID_SYSMENU && ref->child_id == CHILDID_SELF)
        return 0;
    if (ref->object_id == OBJID_TITLEBAR && ref->child_id >= 2)
        return ref->child_id;
    return -1;
}

static BOOL nonclient_titlebar_child_at(HWND hwnd, LONG index, struct nonclient_element_ref *ref)
{
    if (index == 0)
    {
        if (!nonclient_sysmenu_visible(hwnd))
            return FALSE;
        ref->object_id = OBJID_SYSMENU;
        ref->child_id = CHILDID_SELF;
        return TRUE;
    }
    if (!nonclient_titlebar_button_visible(hwnd, index))
        return FALSE;
    ref->object_id = OBJID_TITLEBAR;
    ref->child_id = index;
    return TRUE;
}

static BOOL nonclient_titlebar_child_next(HWND hwnd, LONG start, int direction,
        struct nonclient_element_ref *ref)
{
    LONG index;

    for (index = start; index >= 0 && index <= CCHILDREN_TITLEBAR; index += direction)
    {
        if (index != 1 && nonclient_titlebar_child_at(hwnd, index, ref))
            return TRUE;
    }
    return FALSE;
}

static BOOL nonclient_simple_child_next(IAccessible *acc, LONG start, int direction, LONG *child_id)
{
    LONG count, child;
    VARIANT cid;

    if (FAILED(IAccessible_get_accChildCount(acc, &count)))
        return FALSE;
    for (child = start; child >= 1 && child <= count; child += direction)
    {
        variant_init_i4(&cid, child);
        if (msaa_acc_is_exposed_to_uia(acc, cid))
        {
            *child_id = child;
            return TRUE;
        }
    }
    return FALSE;
}

static BOOL nonclient_root_sibling_ref(HWND hwnd, const struct nonclient_element_ref *self,
        int direction, struct nonclient_element_ref *out)
{
    int index, start;
    LONG object_id;

    if (!nonclient_root_order_index(self->object_id, &index))
        return FALSE;
    start = index + direction;
    if (!nonclient_root_child(hwnd, start, direction, &object_id))
        return FALSE;
    out->object_id = object_id;
    out->child_id = CHILDID_SELF;
    return TRUE;
}

static BOOL msaa_nonclient_navigate(struct msaa_provider *provider, enum NavigateDirection direction,
        IRawElementProviderFragment **ret_val, HRESULT *hres)
{
    struct nonclient_element_ref self, target;
    LONG child_id;
    int direction_step;

    *hres = S_OK;
    if (!provider->hwnd || !nonclient_object_supported(provider->object_id) ||
            V_I4(&provider->cid) < CHILDID_SELF)
        return FALSE;

    self.object_id = provider->object_id;
    self.child_id = V_I4(&provider->cid);
    target.object_id = 0;
    target.child_id = 0;

    switch (direction)
    {
    case NavigateDirection_Parent:
        if (self.child_id != CHILDID_SELF)
        {
            target.object_id = self.object_id;
            target.child_id = CHILDID_SELF;
        }
        else if (self.object_id == OBJID_SYSMENU)
        {
            target.object_id = OBJID_TITLEBAR;
            target.child_id = CHILDID_SELF;
        }
        else
        {
            IRawElementProviderSimple *elprov = NULL;
            HRESULT hr = create_default_msaa_provider(provider->hwnd, &elprov);

            if (FAILED(hr) || !elprov)
            {
                *hres = FAILED(hr) ? hr : E_FAIL;
                return TRUE;
            }
            *hres = IRawElementProviderSimple_QueryInterface(elprov, &IID_IRawElementProviderFragment,
                    (void **)ret_val);
            IRawElementProviderSimple_Release(elprov);
            return TRUE;
        }
        break;

    case NavigateDirection_FirstChild:
    case NavigateDirection_LastChild:
        if (self.child_id != CHILDID_SELF)
            return TRUE;
        direction_step = direction == NavigateDirection_FirstChild ? 1 : -1;
        if (self.object_id == OBJID_VSCROLL || self.object_id == OBJID_HSCROLL)
        {
            LONG start = direction == NavigateDirection_FirstChild ? 1 : CCHILDREN_SCROLLBAR;

            if (!nonclient_scroll_child_next(provider->hwnd, self.object_id, start, direction_step, &child_id))
                return TRUE;
            target.object_id = self.object_id;
            target.child_id = child_id;
        }
        else if (self.object_id == OBJID_TITLEBAR)
        {
            LONG start = direction == NavigateDirection_FirstChild ? 0 : CCHILDREN_TITLEBAR;

            if (!nonclient_titlebar_child_next(provider->hwnd, start, direction_step, &target))
                return TRUE;
        }
        else if (self.object_id == OBJID_MENU || self.object_id == OBJID_SYSMENU)
        {
            LONG count = 0;
            LONG start;

            if (FAILED(IAccessible_get_accChildCount(provider->acc, &count)) || !count)
                return TRUE;
            start = direction == NavigateDirection_FirstChild ? 1 : count;
            if (!nonclient_simple_child_next(provider->acc, start, direction_step, &child_id))
                return TRUE;
            target.object_id = self.object_id;
            target.child_id = child_id;
        }
        else
            return TRUE;
        break;

    case NavigateDirection_NextSibling:
    case NavigateDirection_PreviousSibling:
        direction_step = direction == NavigateDirection_NextSibling ? 1 : -1;
        if (self.object_id == OBJID_SYSMENU && self.child_id == CHILDID_SELF)
        {
            LONG index = nonclient_titlebar_child_index(&self);

            if (!nonclient_titlebar_child_next(provider->hwnd, index + direction_step, direction_step, &target))
                return TRUE;
        }
        else if (self.object_id == OBJID_TITLEBAR && self.child_id != CHILDID_SELF)
        {
            LONG index = nonclient_titlebar_child_index(&self);

            if (!nonclient_titlebar_child_next(provider->hwnd, index + direction_step, direction_step, &target))
                return TRUE;
        }
        else if ((self.object_id == OBJID_VSCROLL || self.object_id == OBJID_HSCROLL) &&
                self.child_id != CHILDID_SELF)
        {
            if (!nonclient_scroll_child_next(provider->hwnd, self.object_id,
                    self.child_id + direction_step, direction_step, &child_id))
                return TRUE;
            target.object_id = self.object_id;
            target.child_id = child_id;
        }
        else if ((self.object_id == OBJID_MENU || self.object_id == OBJID_SYSMENU) &&
                self.child_id != CHILDID_SELF)
        {
            if (!nonclient_simple_child_next(provider->acc, self.child_id + direction_step,
                    direction_step, &child_id))
                return TRUE;
            target.object_id = self.object_id;
            target.child_id = child_id;
        }
        else if (self.child_id == CHILDID_SELF && self.object_id != OBJID_SYSMENU)
        {
            if (!nonclient_root_sibling_ref(provider->hwnd, &self, direction_step, &target))
                return TRUE;
        }
        else
            return TRUE;
        break;

    default:
        return FALSE;
    }

    if (!target.object_id)
        return TRUE;
    *hres = nonclient_provider_from_ref(provider->hwnd, &target, ret_val);
    return TRUE;
}
#endif

/*
 * IRawElementProviderFragment interface for UiaProviderFromIAccessible
 * providers.
 */
static inline struct msaa_provider *impl_from_msaa_fragment(IRawElementProviderFragment *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IRawElementProviderFragment_iface);
}

static HRESULT WINAPI msaa_fragment_QueryInterface(IRawElementProviderFragment *iface, REFIID riid,
        void **ppv)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_fragment(iface);
    return IRawElementProviderSimple_QueryInterface(&msaa_prov->IRawElementProviderSimple_iface, riid, ppv);
}

static ULONG WINAPI msaa_fragment_AddRef(IRawElementProviderFragment *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_fragment(iface);
    return IRawElementProviderSimple_AddRef(&msaa_prov->IRawElementProviderSimple_iface);
}

static ULONG WINAPI msaa_fragment_Release(IRawElementProviderFragment *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_fragment(iface);
    return IRawElementProviderSimple_Release(&msaa_prov->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI msaa_fragment_Navigate(IRawElementProviderFragment *iface,
        enum NavigateDirection direction, IRawElementProviderFragment **ret_val)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_fragment(iface);
    LONG child_count, child_id, child_pos;
    IRawElementProviderSimple *elprov;
    IAccessible *acc;
    HRESULT hr;

    TRACE("%p, %d, %p\n", iface, direction, ret_val);

    *ret_val = NULL;
    if (msaa_prov->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM)
    {
        LONG subitem_count, subitem;

        switch (direction)
        {
        case NavigateDirection_Parent:
            return msaa_create_listview_item_provider(msaa_prov, V_I4(&msaa_prov->cid), ret_val);

        case NavigateDirection_NextSibling:
        case NavigateDirection_PreviousSibling:
            subitem_count = msaa_listview_subitem_count(msaa_prov->hwnd);
            subitem = msaa_prov->synthetic_subitem +
                    (direction == NavigateDirection_NextSibling ? 1 : -1);
            if (subitem < 0 || subitem >= subitem_count)
                return S_OK;
            return msaa_create_listview_subitem_provider(msaa_prov, subitem, ret_val);

        case NavigateDirection_FirstChild:
        case NavigateDirection_LastChild:
            return S_OK;

        default:
            FIXME("Invalid NavigateDirection %d\n", direction);
            return E_INVALIDARG;
        }
    }

    if (msaa_prov->synthetic_kind == MSAA_SYNTHETIC_TREEVIEW_ITEM)
    {
        HTREEITEM item = NULL;

        switch (direction)
        {
        case NavigateDirection_Parent:
            hr = msaa_treeview_get_next_item(msaa_prov->hwnd, TVGN_PARENT,
                    msaa_prov->synthetic_tree_item, &item);
            if (FAILED(hr))
                return hr;
            if (item)
                return msaa_create_treeview_item_provider(msaa_prov, item, ret_val);
            return msaa_create_treeview_root_provider(msaa_prov, ret_val);

        case NavigateDirection_FirstChild:
        case NavigateDirection_LastChild:
        {
            enum ExpandCollapseState state;

            hr = msaa_treeview_get_expand_state(msaa_prov->hwnd, msaa_prov->synthetic_tree_item, &state);
            if (FAILED(hr))
                return hr;
            if (state != ExpandCollapseState_Expanded)
                return S_OK;
            hr = msaa_treeview_get_next_item(msaa_prov->hwnd, TVGN_CHILD,
                    msaa_prov->synthetic_tree_item, &item);
            if (FAILED(hr))
                return hr;
            if (!item)
                return S_OK;
            if (direction == NavigateDirection_LastChild)
            {
                HTREEITEM next = NULL;

                while (SUCCEEDED(msaa_treeview_get_next_item(msaa_prov->hwnd, TVGN_NEXT, item, &next)) && next)
                    item = next;
            }
            return msaa_create_treeview_item_provider(msaa_prov, item, ret_val);
        }

        case NavigateDirection_NextSibling:
        case NavigateDirection_PreviousSibling:
            hr = msaa_treeview_get_next_item(msaa_prov->hwnd,
                    direction == NavigateDirection_NextSibling ? TVGN_NEXT : TVGN_PREVIOUS,
                    msaa_prov->synthetic_tree_item, &item);
            if (FAILED(hr))
                return hr;
            if (!item)
                return S_OK;
            return msaa_create_treeview_item_provider(msaa_prov, item, ret_val);

        default:
            FIXME("Invalid NavigateDirection %d\n", direction);
            return E_INVALIDARG;
        }
    }

    if ((direction == NavigateDirection_FirstChild || direction == NavigateDirection_LastChild) &&
            msaa_is_treeview_root(msaa_prov))
    {
        HTREEITEM item = NULL;

        hr = msaa_treeview_get_next_item(msaa_prov->hwnd, TVGN_ROOT, NULL, &item);
        if (FAILED(hr))
            return hr;
        if (!item)
            return S_OK;
        if (direction == NavigateDirection_LastChild)
        {
            HTREEITEM next = NULL;

            while (SUCCEEDED(msaa_treeview_get_next_item(msaa_prov->hwnd, TVGN_NEXT, item, &next)) && next)
                item = next;
        }
        return msaa_create_treeview_item_provider(msaa_prov, item, ret_val);
    }

    if ((direction == NavigateDirection_FirstChild || direction == NavigateDirection_LastChild) &&
            msaa_is_listview_item(msaa_prov))
    {
        LONG subitem_count = msaa_listview_subitem_count(msaa_prov->hwnd);

        if (subitem_count <= 0)
            return S_OK;
        return msaa_create_listview_subitem_provider(msaa_prov,
                direction == NavigateDirection_FirstChild ? 0 : subitem_count - 1, ret_val);
    }

#ifdef __LIBERNT__
    if (msaa_nonclient_navigate(msaa_prov, direction, ret_val, &hr))
        return hr;
#endif
    switch (direction)
    {
    case NavigateDirection_Parent:
        if (msaa_check_root_acc(msaa_prov))
            break;

        if (V_I4(&msaa_prov->cid) == CHILDID_SELF)
        {
            hr = msaa_acc_get_parent(msaa_prov->acc, &acc);
            if (FAILED(hr) || !acc)
                break;
        }
        else
            acc = msaa_prov->acc;

        hr = create_msaa_provider(acc, CHILDID_SELF, NULL, FALSE, FALSE, &elprov);
        if (SUCCEEDED(hr))
        {
            struct msaa_provider *prov = impl_from_msaa_provider(elprov);
            *ret_val = &prov->IRawElementProviderFragment_iface;
        }

        if (acc != msaa_prov->acc)
            IAccessible_Release(acc);

        break;

    case NavigateDirection_FirstChild:
    case NavigateDirection_LastChild:
        if (V_I4(&msaa_prov->cid) != CHILDID_SELF)
            break;

        hr = IAccessible_get_accChildCount(msaa_prov->acc, &child_count);
        if (FAILED(hr) || !child_count)
            break;

        if (direction == NavigateDirection_FirstChild)
            hr = msaa_acc_get_next_child(msaa_prov->acc, 1, DIR_FORWARD, &acc, &child_id,
                    &child_pos, TRUE);
        else
            hr = msaa_acc_get_next_child(msaa_prov->acc, child_count, DIR_REVERSE, &acc, &child_id,
                    &child_pos, TRUE);

        if (FAILED(hr) || !acc)
            break;

        hr = create_msaa_provider(acc, child_id, NULL, FALSE, FALSE, &elprov);
        if (SUCCEEDED(hr))
        {
            struct msaa_provider *prov = impl_from_msaa_provider(elprov);

            *ret_val = &prov->IRawElementProviderFragment_iface;
            prov->parent = msaa_prov->acc;
            IAccessible_AddRef(msaa_prov->acc);
            if (acc != msaa_prov->acc)
                prov->child_pos = child_pos;
            else
                prov->child_pos = child_id;
        }
        IAccessible_Release(acc);

        break;

    case NavigateDirection_NextSibling:
    case NavigateDirection_PreviousSibling:
        if (msaa_check_root_acc(msaa_prov))
            break;

        if (!msaa_prov->parent)
        {
            if (V_I4(&msaa_prov->cid) != CHILDID_SELF)
            {
                msaa_prov->parent = msaa_prov->acc;
                IAccessible_AddRef(msaa_prov->acc);
                msaa_prov->child_pos = V_I4(&msaa_prov->cid);
            }
            else
            {
                hr = msaa_acc_get_child_pos(msaa_prov->acc, &acc, &child_pos);
                if (FAILED(hr) || !acc)
                    break;
                msaa_prov->parent = acc;
                msaa_prov->child_pos = child_pos;
            }
        }

        if (direction == NavigateDirection_NextSibling)
            hr = msaa_acc_get_next_child(msaa_prov->parent, msaa_prov->child_pos + 1, DIR_FORWARD,
                    &acc, &child_id, &child_pos, TRUE);
        else
            hr = msaa_acc_get_next_child(msaa_prov->parent, msaa_prov->child_pos - 1, DIR_REVERSE,
                    &acc, &child_id, &child_pos, TRUE);

        if (FAILED(hr) || !acc)
            break;

        hr = create_msaa_provider(acc, child_id, NULL, FALSE, FALSE, &elprov);
        if (SUCCEEDED(hr))
        {
            struct msaa_provider *prov = impl_from_msaa_provider(elprov);

            *ret_val = &prov->IRawElementProviderFragment_iface;
            prov->parent = msaa_prov->parent;
            IAccessible_AddRef(msaa_prov->parent);
            if (acc != msaa_prov->acc)
                prov->child_pos = child_pos;
            else
                prov->child_pos = child_id;
        }
        IAccessible_Release(acc);

        break;

    default:
        FIXME("Invalid NavigateDirection %d\n", direction);
        return E_INVALIDARG;
    }

    return S_OK;
}

static HRESULT WINAPI msaa_fragment_GetRuntimeId(IRawElementProviderFragment *iface,
        SAFEARRAY **ret_val)
{
    FIXME("%p, %p: stub!\n", iface, ret_val);
    *ret_val = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI msaa_fragment_get_BoundingRectangle(IRawElementProviderFragment *iface,
        struct UiaRect *ret_val)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_fragment(iface);
    LONG left, top, width, height;
    HRESULT hr;

    TRACE("%p, %p\n", iface, ret_val);

    memset(ret_val, 0, sizeof(*ret_val));

    /*
     * If this IAccessible is at the root of its HWND, the BaseHwnd provider
     * will supply the bounding rectangle.
     */
    if (msaa_check_root_acc(msaa_prov))
        return S_OK;

    if (msaa_prov->synthetic_kind == MSAA_SYNTHETIC_TREEVIEW_ITEM)
    {
        RECT rect;

        hr = msaa_treeview_get_item_rect(msaa_prov->hwnd, msaa_prov->synthetic_tree_item, &rect);
        if (FAILED(hr))
            return hr;
        ret_val->left = rect.left;
        ret_val->top = rect.top;
        ret_val->width = rect.right - rect.left;
        ret_val->height = rect.bottom - rect.top;
        return S_OK;
    }

    if (msaa_prov->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM)
    {
        RECT rect;

        hr = msaa_listview_get_subitem_rect(msaa_prov, &rect);
        if (FAILED(hr))
            return hr;
        ret_val->left = rect.left;
        ret_val->top = rect.top;
        ret_val->width = rect.right - rect.left;
        ret_val->height = rect.bottom - rect.top;
        return S_OK;
    }

    if (msaa_check_acc_state(msaa_prov->acc, msaa_prov->cid, STATE_SYSTEM_OFFSCREEN))
        return S_OK;

    hr = IAccessible_accLocation(msaa_prov->acc, &left, &top, &width, &height, msaa_prov->cid);
    if (FAILED(hr))
        return hr;

    ret_val->left = left;
    ret_val->top = top;
    ret_val->width = width;
    ret_val->height = height;

    return S_OK;
}

static HRESULT WINAPI msaa_fragment_GetEmbeddedFragmentRoots(IRawElementProviderFragment *iface,
        SAFEARRAY **ret_val)
{
    TRACE("%p, %p\n", iface, ret_val);
    *ret_val = NULL;
    return S_OK;
}

static HRESULT WINAPI msaa_fragment_SetFocus(IRawElementProviderFragment *iface)
{
    FIXME("%p: stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI msaa_fragment_get_FragmentRoot(IRawElementProviderFragment *iface,
        IRawElementProviderFragmentRoot **ret_val)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_fragment(iface);
    IRawElementProviderSimple *elprov;
    IAccessible *acc;
    HRESULT hr;

    TRACE("%p, %p\n", iface, ret_val);

    *ret_val = NULL;
    hr = AccessibleObjectFromWindow(msaa_prov->hwnd, OBJID_CLIENT, &IID_IAccessible, (void **)&acc);
    if (FAILED(hr) || !acc)
        return hr;

    hr = create_msaa_provider(acc, CHILDID_SELF, msaa_prov->hwnd, TRUE, TRUE, &elprov);
    IAccessible_Release(acc);
    if (FAILED(hr))
        return hr;

    hr = IRawElementProviderSimple_QueryInterface(elprov, &IID_IRawElementProviderFragmentRoot, (void **)ret_val);
    IRawElementProviderSimple_Release(elprov);

    return hr;
}

static const IRawElementProviderFragmentVtbl msaa_fragment_vtbl = {
    msaa_fragment_QueryInterface,
    msaa_fragment_AddRef,
    msaa_fragment_Release,
    msaa_fragment_Navigate,
    msaa_fragment_GetRuntimeId,
    msaa_fragment_get_BoundingRectangle,
    msaa_fragment_GetEmbeddedFragmentRoots,
    msaa_fragment_SetFocus,
    msaa_fragment_get_FragmentRoot,
};

/*
 * IRawElementProviderFragmentRoot interface for UiaProviderFromIAccessible
 * providers.
 */
static inline struct msaa_provider *impl_from_msaa_fragment_root(IRawElementProviderFragmentRoot *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IRawElementProviderFragmentRoot_iface);
}

static HRESULT WINAPI msaa_fragment_root_QueryInterface(IRawElementProviderFragmentRoot *iface, REFIID riid,
        void **ppv)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_fragment_root(iface);
    return IRawElementProviderSimple_QueryInterface(&msaa_prov->IRawElementProviderSimple_iface, riid, ppv);
}

static ULONG WINAPI msaa_fragment_root_AddRef(IRawElementProviderFragmentRoot *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_fragment_root(iface);
    return IRawElementProviderSimple_AddRef(&msaa_prov->IRawElementProviderSimple_iface);
}

static ULONG WINAPI msaa_fragment_root_Release(IRawElementProviderFragmentRoot *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_fragment_root(iface);
    return IRawElementProviderSimple_Release(&msaa_prov->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI msaa_fragment_root_ElementProviderFromPoint(IRawElementProviderFragmentRoot *iface,
        double x, double y, IRawElementProviderFragment **ret_val)
{
    FIXME("%p, %f, %f, %p: stub!\n", iface, x, y, ret_val);
    *ret_val = NULL;
    return E_NOTIMPL;
}

static HRESULT msaa_acc_get_focus(struct msaa_provider *prov, struct msaa_provider **out_prov)
{
    IRawElementProviderSimple *elprov;
    IAccessible *focus_acc = NULL;
    INT focus_cid = CHILDID_SELF;
    HWND hwnd = NULL;
    HRESULT hr;
    VARIANT v;

    *out_prov = NULL;

    if (V_I4(&prov->cid) != CHILDID_SELF)
        return S_OK;

    VariantInit(&v);
    hr = IAccessible_get_accFocus(prov->acc, &v);
    if (FAILED(hr) || (V_VT(&v) != VT_I4 && V_VT(&v) != VT_DISPATCH))
    {
        VariantClear(&v);
        return hr;
    }

    if (V_VT(&v) == VT_I4)
    {
        IDispatch *disp = NULL;

        if (V_I4(&v) == CHILDID_SELF)
            return S_OK;

        hr = IAccessible_get_accChild(prov->acc, v, &disp);
        if (FAILED(hr))
            return hr;

        if (hr == S_FALSE)
        {
            hwnd = prov->hwnd;
            focus_acc = prov->acc;
            IAccessible_AddRef(focus_acc);
            focus_cid = V_I4(&v);
        }
        else if (disp)
        {
            V_VT(&v) = VT_DISPATCH;
            V_DISPATCH(&v) = disp;
        }
        else
            return E_FAIL;
    }

    if (V_VT(&v) == VT_DISPATCH)
    {
        hr = IDispatch_QueryInterface(V_DISPATCH(&v), &IID_IAccessible, (void **)&focus_acc);
        VariantClear(&v);
        if (FAILED(hr))
            return hr;

        hr = WindowFromAccessibleObject(focus_acc, &hwnd);
        if (FAILED(hr) || !hwnd)
        {
            IAccessible_Release(focus_acc);
            return hr;
        }
    }

    hr = create_msaa_provider(focus_acc, focus_cid, hwnd, FALSE, FALSE, &elprov);
    IAccessible_Release(focus_acc);
    if (SUCCEEDED(hr))
        *out_prov = impl_from_msaa_provider(elprov);

    return hr;
}

static HRESULT WINAPI msaa_fragment_root_GetFocus(IRawElementProviderFragmentRoot *iface,
        IRawElementProviderFragment **ret_val)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_fragment_root(iface);
    struct msaa_provider *prov, *prov2;
    IRawElementProviderSimple *elprov;
    HRESULT hr;

    TRACE("%p, %p\n", iface, ret_val);

    *ret_val = NULL;
    if (V_I4(&msaa_prov->cid) != CHILDID_SELF)
        return S_OK;

    hr = create_msaa_provider(msaa_prov->acc, CHILDID_SELF, msaa_prov->hwnd, FALSE, FALSE, &elprov);
    if (FAILED(hr))
        return hr;

    prov = impl_from_msaa_provider(elprov);
    while (SUCCEEDED(msaa_acc_get_focus(prov, &prov2)))
    {
        if (!prov2 || (msaa_check_acc_state_hres(prov2->acc, prov2->cid, STATE_SYSTEM_INVISIBLE) != S_FALSE) ||
                ((V_I4(&prov2->cid) == CHILDID_SELF) && msaa_acc_iface_cmp(prov->acc, prov2->acc)))
        {
            if (prov2)
                IRawElementProviderSimple_Release(&prov2->IRawElementProviderSimple_iface);

            if (msaa_acc_iface_cmp(prov->acc, msaa_prov->acc) && V_I4(&prov->cid) == CHILDID_SELF)
            {
                IRawElementProviderSimple_Release(&prov->IRawElementProviderSimple_iface);
                return S_OK;
            }
            break;
        }

        IRawElementProviderSimple_Release(&prov->IRawElementProviderSimple_iface);
        prov = prov2;
    }

    hr = IRawElementProviderSimple_QueryInterface(&prov->IRawElementProviderSimple_iface, &IID_IRawElementProviderFragment, (void **)ret_val);
    IRawElementProviderSimple_Release(&prov->IRawElementProviderSimple_iface);
    return hr;
}

static const IRawElementProviderFragmentRootVtbl msaa_fragment_root_vtbl = {
    msaa_fragment_root_QueryInterface,
    msaa_fragment_root_AddRef,
    msaa_fragment_root_Release,
    msaa_fragment_root_ElementProviderFromPoint,
    msaa_fragment_root_GetFocus,
};
#ifdef __LIBERNT__
BOOL is_msaa_provider(IRawElementProviderSimple *provider)
{
    return provider->lpVtbl == &msaa_provider_vtbl;
}

BOOL is_msaa_fragment_root(IRawElementProviderFragmentRoot *root)
{
    return root->lpVtbl == &msaa_fragment_root_vtbl;
}
#endif


/*
 * ILegacyIAccessibleProvider interface for UiaProviderFromIAccessible
 * providers.
 */
static inline struct msaa_provider *impl_from_msaa_acc_provider(ILegacyIAccessibleProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, ILegacyIAccessibleProvider_iface);
}

static HRESULT WINAPI msaa_acc_provider_QueryInterface(ILegacyIAccessibleProvider *iface, REFIID riid, void **ppv)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_acc_provider(iface);
    return IRawElementProviderSimple_QueryInterface(&msaa_prov->IRawElementProviderSimple_iface, riid, ppv);
}

static ULONG WINAPI msaa_acc_provider_AddRef(ILegacyIAccessibleProvider *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_acc_provider(iface);
    return IRawElementProviderSimple_AddRef(&msaa_prov->IRawElementProviderSimple_iface);
}

static ULONG WINAPI msaa_acc_provider_Release(ILegacyIAccessibleProvider *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_acc_provider(iface);
    return IRawElementProviderSimple_Release(&msaa_prov->IRawElementProviderSimple_iface);
}

static DWORD msaa_button_role(DWORD style)
{
    switch (style)
    {
    case BS_CHECKBOX:
    case BS_AUTOCHECKBOX:
    case BS_3STATE:
    case BS_AUTO3STATE:
        return ROLE_SYSTEM_CHECKBUTTON;
    case BS_RADIOBUTTON:
    case BS_AUTORADIOBUTTON:
        return ROLE_SYSTEM_RADIOBUTTON;
    case BS_GROUPBOX:
        return ROLE_SYSTEM_GROUPING;
    case BS_SPLITBUTTON:
    case BS_DEFSPLITBUTTON:
        return ROLE_SYSTEM_SPLITBUTTON;
    default:
        return ROLE_SYSTEM_PUSHBUTTON;
    }
}

static DWORD msaa_button_check_state(HWND hwnd)
{
    LRESULT state;

    if (FAILED(uia_send_message_timeout(hwnd, BM_GETCHECK, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &state)))
        return BST_UNCHECKED;
    return state;
}

static HRESULT WINAPI msaa_acc_provider_Select(ILegacyIAccessibleProvider *iface, LONG select_flags)
{
    struct msaa_provider *provider = impl_from_msaa_acc_provider(iface);

    HRESULT hr;

    hr = IAccessible_accSelect(provider->acc, select_flags, provider->cid);
    if (hr != E_NOTIMPL || provider->default_control == MSAA_CONTROL_NONE)
        return hr;

    if (select_flags == SELFLAG_TAKEFOCUS)
    {
        if (provider->default_control != MSAA_CONTROL_STATIC && IsWindowEnabled(provider->hwnd))
            focus_native_window(provider->hwnd, GetWindowThreadProcessId(provider->hwnd, NULL));
        return S_OK;
    }

    if (select_flags == SELFLAG_TAKESELECTION && provider->default_control == MSAA_CONTROL_BUTTON &&
            msaa_button_role(GetWindowLongW(provider->hwnd, GWL_STYLE) & BS_TYPEMASK) == ROLE_SYSTEM_RADIOBUTTON)
    {
        if (msaa_button_check_state(provider->hwnd) != BST_CHECKED && provider->IInvokeProvider_iface.lpVtbl)
            return IInvokeProvider_Invoke(&provider->IInvokeProvider_iface);
        return S_OK;
    }

    return DISP_E_MEMBERNOTFOUND;
}

static HRESULT WINAPI msaa_acc_provider_DoDefaultAction(ILegacyIAccessibleProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_acc_provider(iface);
    HRESULT hr;

    hr = IAccessible_accDoDefaultAction(provider->acc, provider->cid);
    if (hr == E_NOINTERFACE && provider->default_control == MSAA_CONTROL_BUTTON)
    {
        if ((GetWindowLongW(provider->hwnd, GWL_STYLE) & BS_TYPEMASK) == BS_GROUPBOX)
            return COR_E_INVALIDOPERATION;
        if (!IsWindowEnabled(provider->hwnd))
            return UIA_E_ELEMENTNOTENABLED;
    }
    if (hr != E_NOTIMPL || provider->default_control == MSAA_CONTROL_NONE)
        return hr;
    if (!IsWindowEnabled(provider->hwnd))
        return UIA_E_ELEMENTNOTENABLED;
    if (provider->IInvokeProvider_iface.lpVtbl)
        return IInvokeProvider_Invoke(&provider->IInvokeProvider_iface);
    return provider->default_control == MSAA_CONTROL_BUTTON ? COR_E_INVALIDOPERATION : S_OK;
}

static HRESULT WINAPI msaa_acc_provider_SetValue(ILegacyIAccessibleProvider *iface, LPCWSTR val)
{
    struct msaa_provider *provider = impl_from_msaa_acc_provider(iface);
    BSTR value;
    HRESULT hr;

    if (provider->default_control != MSAA_CONTROL_NONE && !IsWindowEnabled(provider->hwnd))
        return UIA_E_ELEMENTNOTENABLED;

    value = SysAllocString(val);
    if (val && !value)
        return E_OUTOFMEMORY;

    hr = IAccessible_put_accValue(provider->acc, provider->cid, value);
    SysFreeString(value);
    return hr == S_FALSE && provider->default_control != MSAA_CONTROL_NONE ? S_OK : hr;
}

static HRESULT WINAPI msaa_acc_provider_GetIAccessible(ILegacyIAccessibleProvider *iface,
        IAccessible **out_acc)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_acc_provider(iface);

    TRACE("%p, %p\n", iface, out_acc);

    *out_acc = NULL;
    if (msaa_acc_is_oleacc_proxy(msaa_prov->acc))
        return S_OK;

    return IAccessible_QueryInterface(msaa_prov->acc, &IID_IAccessible, (void **)out_acc);
}

static HRESULT WINAPI msaa_acc_provider_get_ChildId(ILegacyIAccessibleProvider *iface, int *out_cid)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_acc_provider(iface);

    TRACE("%p, %p\n", iface, out_cid);
    *out_cid = V_I4(&msaa_prov->cid);
    if ((msaa_prov->object_id == OBJID_SYSMENU || msaa_prov->object_id == OBJID_MENU) && *out_cid > 0)
        *out_cid = 0;
    if (msaa_prov->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM ||
            msaa_prov->synthetic_kind == MSAA_SYNTHETIC_TREEVIEW_ITEM || msaa_is_listview_item(msaa_prov))
        *out_cid = 0;

    return S_OK;
}

#ifdef __LIBERNT__
static HRESULT msaa_legacy_string_result(HRESULT hr, BSTR *out)
{
    if (hr == S_OK)
        return hr;
    if (hr != S_FALSE && hr != E_NOTIMPL && hr != DISP_E_MEMBERNOTFOUND && hr != E_FAIL && hr != E_INVALIDARG)
        return hr;

    SysFreeString(*out);
    *out = SysAllocString(L"");
    return *out ? S_OK : E_OUTOFMEMORY;
}
#endif

#define LEGACY_MSAA_STRING(name) \
    static HRESULT WINAPI msaa_acc_provider_get_##name(ILegacyIAccessibleProvider *iface, BSTR *out) \
    { \
        struct msaa_provider *provider = impl_from_msaa_acc_provider(iface); \
        HRESULT hr; \
        *out = NULL; \
        if (provider->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM) \
        { \
            *out = SysAllocString(L""); \
            return *out ? S_OK : E_OUTOFMEMORY; \
        } \
        hr = IAccessible_get_acc##name(provider->acc, provider->cid, out); \
        return msaa_legacy_string_result(hr, out); \
    }

static HRESULT WINAPI msaa_acc_provider_get_Name(ILegacyIAccessibleProvider *iface, BSTR *out)
{
    struct msaa_provider *provider = impl_from_msaa_acc_provider(iface);
    HRESULT hr;

    *out = NULL;
    if (provider->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM)
        return msaa_listview_get_item_text(provider->hwnd, provider->synthetic_item,
                provider->synthetic_subitem, out);
    hr = IAccessible_get_accName(provider->acc, provider->cid, out);
    return msaa_legacy_string_result(hr, out);
}

static HRESULT WINAPI msaa_acc_provider_get_Value(ILegacyIAccessibleProvider *iface, BSTR *out)
{
    struct msaa_provider *provider = impl_from_msaa_acc_provider(iface);
    HRESULT hr;

    *out = NULL;
    if (provider->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM ||
            provider->synthetic_kind == MSAA_SYNTHETIC_TREEVIEW_ITEM)
    {
        *out = SysAllocString(L"");
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    hr = IAccessible_get_accValue(provider->acc, provider->cid, out);
    if (hr == S_FALSE && !*out && provider->default_control == MSAA_CONTROL_BUTTON)
        return S_OK;
    if (hr == E_ACCESSDENIED)
    {
        SysFreeString(*out);
        *out = SysAllocString(L"");
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    return msaa_legacy_string_result(hr, out);
}

LEGACY_MSAA_STRING(Description)
LEGACY_MSAA_STRING(Help)
LEGACY_MSAA_STRING(KeyboardShortcut)

#undef LEGACY_MSAA_STRING

static HRESULT uia_load_legacy_action(unsigned int id, BSTR *out)
{
    const WCHAR *action = NULL;
    HMODULE module;
    int length;

    *out = NULL;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            (const WCHAR *)&huia_module, &module))
        return HRESULT_FROM_WIN32(GetLastError());
    length = LoadStringW(module, id, (WCHAR *)&action, 0);
    if (!length)
        return E_FAIL;
    *out = SysAllocStringLen(action, length);
    return *out ? S_OK : E_OUTOFMEMORY;
}

static HRESULT WINAPI msaa_acc_provider_get_DefaultAction(ILegacyIAccessibleProvider *iface, BSTR *out)
{
    struct msaa_provider *provider = impl_from_msaa_acc_provider(iface);
    DWORD style;
    unsigned int id;
    HRESULT hr;

    *out = NULL;
    if (provider->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM)
    {
        *out = SysAllocString(L"");
        return *out ? S_OK : E_OUTOFMEMORY;
    }
    hr = IAccessible_get_accDefaultAction(provider->acc, provider->cid, out);
    if (provider->default_control == MSAA_CONTROL_BUTTON && !*out &&
            (hr == DISP_E_MEMBERNOTFOUND || (hr == S_FALSE && !IsWindowEnabled(provider->hwnd))))
        return S_OK;
    if (hr != S_FALSE || *out || provider->default_control != MSAA_CONTROL_BUTTON ||
            !IsWindowEnabled(provider->hwnd))
        return msaa_legacy_string_result(hr, out);

    style = GetWindowLongW(provider->hwnd, GWL_STYLE) & BS_TYPEMASK;
    switch (style)
    {
    case BS_GROUPBOX:
        return S_OK;
    case BS_CHECKBOX:
    case BS_AUTOCHECKBOX:
        id = msaa_button_check_state(provider->hwnd) == BST_CHECKED ? IDS_UIA_UNCHECK : IDS_UIA_CHECK;
        break;
    case BS_RADIOBUTTON:
    case BS_AUTORADIOBUTTON:
        id = IDS_UIA_CHECK;
        break;
    case BS_3STATE:
    case BS_AUTO3STATE:
        id = msaa_button_check_state(provider->hwnd) == BST_UNCHECKED ? IDS_UIA_CHECK : IDS_UIA_TOGGLE;
        break;
    default:
        id = IDS_UIA_PRESS;
        break;
    }
    return uia_load_legacy_action(id, out);
}

static HRESULT WINAPI msaa_acc_provider_get_Role(ILegacyIAccessibleProvider *iface, DWORD *out_role)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_acc_provider(iface);
    HRESULT hr;
    VARIANT v;

    TRACE("%p, %p\n", iface, out_role);

    if (msaa_prov->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM)
    {
        *out_role = ROLE_SYSTEM_STATICTEXT;
        return S_OK;
    }
    if (msaa_prov->default_control == MSAA_CONTROL_BUTTON)
    {
        *out_role = msaa_button_role(GetWindowLongW(msaa_prov->hwnd, GWL_STYLE) & BS_TYPEMASK);
        return S_OK;
    }
    if (msaa_prov->default_control == MSAA_CONTROL_STATIC)
    {
        *out_role = ROLE_SYSTEM_STATICTEXT;
        return S_OK;
    }
    *out_role = 0;
    VariantInit(&v);
    hr = IAccessible_get_accRole(msaa_prov->acc, msaa_prov->cid, &v);
    if (SUCCEEDED(hr) && V_VT(&v) == VT_I4)
        *out_role = V_I4(&v);
    VariantClear(&v);

    return S_OK;
}

static HRESULT WINAPI msaa_acc_provider_get_State(ILegacyIAccessibleProvider *iface, DWORD *out_state)
{
    struct msaa_provider *provider = impl_from_msaa_acc_provider(iface);
    VARIANT state;
    HRESULT hr;

    *out_state = 0;
    if (provider->synthetic_kind == MSAA_SYNTHETIC_LISTVIEW_SUBITEM)
    {
        DWORD style = GetWindowLongW(provider->hwnd, GWL_STYLE);

        *out_state = STATE_SYSTEM_FOCUSABLE;
        if (style & WS_DISABLED)
            *out_state |= STATE_SYSTEM_UNAVAILABLE;
        if (!(style & WS_VISIBLE))
            *out_state |= STATE_SYSTEM_INVISIBLE;
        return S_OK;
    }
    VariantInit(&state);
    hr = IAccessible_get_accState(provider->acc, provider->cid, &state);
    if (SUCCEEDED(hr) && V_VT(&state) == VT_I4)
        *out_state = V_I4(&state);
    VariantClear(&state);
    if (SUCCEEDED(hr) && provider->default_control == MSAA_CONTROL_BUTTON)
    {
        DWORD style = GetWindowLongW(provider->hwnd, GWL_STYLE) & BS_TYPEMASK;
        DWORD role = msaa_button_role(style);

        *out_state |= STATE_SYSTEM_FOCUSABLE;
        if (style == BS_DEFPUSHBUTTON || style == BS_DEFCOMMANDLINK)
            *out_state |= STATE_SYSTEM_DEFAULT;
        if (role == ROLE_SYSTEM_SPLITBUTTON)
            *out_state |= STATE_SYSTEM_HASPOPUP;
        if (role == ROLE_SYSTEM_CHECKBUTTON || role == ROLE_SYSTEM_RADIOBUTTON)
        {
            DWORD check = msaa_button_check_state(provider->hwnd);

            if (check == BST_CHECKED)
                *out_state |= STATE_SYSTEM_CHECKED;
            else if (check == BST_INDETERMINATE)
                *out_state |= STATE_SYSTEM_MIXED;
        }
    }
    else if (SUCCEEDED(hr) && provider->default_control == MSAA_CONTROL_STATIC)
        *out_state = (*out_state & ~STATE_SYSTEM_FOCUSABLE) | STATE_SYSTEM_READONLY;
    return hr;
}

static HRESULT legacy_selection_provider(struct msaa_provider *provider, const VARIANT *value,
        IRawElementProviderSimple **out)
{
    VARIANT child;
    IDispatch *dispatch = NULL;
    IAccessible *acc;
    HRESULT hr;

    *out = NULL;
    if (V_VT(value) == VT_I4)
    {
        child = *value;
        hr = IAccessible_get_accChild(provider->acc, child, &dispatch);
        if (FAILED(hr))
            return hr;
        if (!dispatch)
            return create_msaa_provider(provider->acc, V_I4(&child), provider->hwnd, FALSE, FALSE, out);
    }
    else if (V_VT(value) == VT_DISPATCH && V_DISPATCH(value))
    {
        dispatch = V_DISPATCH(value);
        IDispatch_AddRef(dispatch);
    }
    else
        return E_INVALIDARG;

    hr = IDispatch_QueryInterface(dispatch, &IID_IAccessible, (void **)&acc);
    IDispatch_Release(dispatch);
    if (FAILED(hr))
        return hr;
    hr = create_msaa_provider(acc, CHILDID_SELF, NULL, FALSE, FALSE, out);
    IAccessible_Release(acc);
    return hr;
}

static HRESULT WINAPI msaa_acc_provider_GetSelection(ILegacyIAccessibleProvider *iface,
        SAFEARRAY **out_selected)
{
    struct msaa_provider *provider = impl_from_msaa_acc_provider(iface);
    IRawElementProviderSimple **selected = NULL;
    SIZE_T count = 0, capacity = 0, i;
    IEnumVARIANT *enumerator = NULL;
    VARIANT selection, value;
    SAFEARRAY *array = NULL;
    HRESULT hr;
    LONG index;

    *out_selected = NULL;
    VariantInit(&selection);
    hr = IAccessible_get_accSelection(provider->acc, &selection);
    if (hr == E_NOTIMPL && msaa_acc_is_oleacc_proxy(provider->acc))
        hr = S_OK;
    if (FAILED(hr))
        goto done;
    if (V_VT(&selection) == VT_UNKNOWN && V_UNKNOWN(&selection))
    {
        hr = IUnknown_QueryInterface(V_UNKNOWN(&selection), &IID_IEnumVARIANT, (void **)&enumerator);
        if (FAILED(hr))
            goto done;
    }

    VariantInit(&value);
    hr = enumerator ? IEnumVARIANT_Next(enumerator, 1, &value, NULL) : VariantCopy(&value, &selection);
    while (hr == S_OK && V_VT(&value) != VT_EMPTY && V_VT(&value) != VT_NULL)
    {
        if (!uia_array_reserve((void **)&selected, &capacity, count + 1, sizeof(*selected)))
        {
            hr = E_OUTOFMEMORY;
            break;
        }
        hr = legacy_selection_provider(provider, &value, &selected[count]);
        if (FAILED(hr))
            break;
        count++;
        VariantClear(&value);
        if (!enumerator)
            break;
        hr = IEnumVARIANT_Next(enumerator, 1, &value, NULL);
    }
    VariantClear(&value);
    if (FAILED(hr))
        goto done;

    if (count > LONG_MAX || !(array = SafeArrayCreateVectorEx(VT_UNKNOWN, 0, count,
            (void *)&IID_IRawElementProviderSimple)))
    {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    for (i = 0; i < count; i++)
    {
        index = i;
        hr = SafeArrayPutElement(array, &index, selected[i]);
        if (FAILED(hr))
            goto done;
    }
    *out_selected = array;
    array = NULL;
    hr = S_OK;

done:
    SafeArrayDestroy(array);
    for (i = 0; i < count; i++)
        IRawElementProviderSimple_Release(selected[i]);
    free(selected);
    if (enumerator)
        IEnumVARIANT_Release(enumerator);
    VariantClear(&selection);
    return hr;
}

static const ILegacyIAccessibleProviderVtbl msaa_acc_provider_vtbl = {
    msaa_acc_provider_QueryInterface,
    msaa_acc_provider_AddRef,
    msaa_acc_provider_Release,
    msaa_acc_provider_Select,
    msaa_acc_provider_DoDefaultAction,
    msaa_acc_provider_SetValue,
    msaa_acc_provider_GetIAccessible,
    msaa_acc_provider_get_ChildId,
    msaa_acc_provider_get_Name,
    msaa_acc_provider_get_Value,
    msaa_acc_provider_get_Description,
    msaa_acc_provider_get_Role,
    msaa_acc_provider_get_State,
    msaa_acc_provider_get_Help,
    msaa_acc_provider_get_KeyboardShortcut,
    msaa_acc_provider_GetSelection,
    msaa_acc_provider_get_DefaultAction,
};

static BOOL msaa_hwnd_is_class(HWND hwnd, const WCHAR *class_name)
{
    WCHAR name[64];

    return hwnd && RealGetWindowClassW(hwnd, name, ARRAY_SIZE(name)) && !lstrcmpiW(name, class_name);
}

static BOOL msaa_selection_item_index(struct msaa_provider *provider, LONG *index)
{
    if (V_VT(&provider->cid) != VT_I4 || V_I4(&provider->cid) <= 0)
        return FALSE;
    *index = V_I4(&provider->cid) - 1;
    return TRUE;
}

static HRESULT msaa_send_message_long(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam, LONG *result)
{
    LRESULT value;
    HRESULT hr = uia_send_message_timeout(hwnd, message, wparam, lparam, UIA_DEFAULT_MSG_TIMEOUT, &value);

    if (SUCCEEDED(hr))
        *result = (LONG)value;
    return hr;
}

static HRESULT listbox_selection_item_select(struct msaa_provider *provider, BOOL add, BOOL remove)
{
    HWND hwnd = provider->hwnd;
    BOOL multiple, selected = FALSE;
    DWORD style;
    LONG index, result;
    HRESULT hr;

    if (!hwnd || !IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (!IsWindowEnabled(hwnd))
        return UIA_E_ELEMENTNOTENABLED;
    if (!msaa_selection_item_index(provider, &index))
        return E_INVALIDARG;

    style = GetWindowLongW(hwnd, GWL_STYLE);
    multiple = !!(style & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL));
    hr = msaa_send_message_long(hwnd, LB_GETSEL, index, 0, &result);
    if (FAILED(hr))
        return hr;
    selected = result > 0;

    if (remove)
    {
        if (!selected)
            return S_OK;
        if (!multiple)
            return UIA_E_INVALIDOPERATION;
        hr = msaa_send_message_long(hwnd, LB_SETSEL, FALSE, index, &result);
        if (FAILED(hr))
            return hr;
        return result == LB_ERR ? UIA_E_INVALIDOPERATION : S_OK;
    }

    if (add)
    {
        LONG current;

        if (selected)
            return S_OK;
        if (!multiple)
        {
            hr = msaa_send_message_long(hwnd, LB_GETCURSEL, 0, 0, &current);
            if (FAILED(hr))
                return hr;
            if (current >= 0)
                return UIA_E_INVALIDOPERATION;
        }
    }
    else
    {
        if (multiple)
        {
            LONG count;

            hr = msaa_send_message_long(hwnd, LB_GETSELCOUNT, 0, 0, &count);
            if (FAILED(hr))
                return hr;
            if (count > (selected ? 1 : 0))
            {
                hr = msaa_send_message_long(hwnd, LB_SETSEL, FALSE, -1, &result);
                if (FAILED(hr) || result == LB_ERR)
                    return FAILED(hr) ? hr : UIA_E_INVALIDOPERATION;
            }
            else if (selected)
                return S_OK;
        }
        else if (selected)
            return S_OK;
    }

    if (multiple)
        hr = msaa_send_message_long(hwnd, LB_SETSEL, TRUE, index, &result);
    else
        hr = msaa_send_message_long(hwnd, LB_SETCURSEL, index, 0, &result);
    if (FAILED(hr) || result == LB_ERR)
        return FAILED(hr) ? hr : UIA_E_INVALIDOPERATION;
    return S_OK;
}

static HRESULT combobox_selection_item_select(struct msaa_provider *provider, BOOL add, BOOL remove)
{
    HWND hwnd = provider->hwnd;
    LONG index, current, result;
    HRESULT hr;

    if (!hwnd || !IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (!IsWindowEnabled(hwnd))
        return UIA_E_ELEMENTNOTENABLED;
    if (!msaa_selection_item_index(provider, &index))
        return E_INVALIDARG;
    hr = msaa_send_message_long(hwnd, CB_GETCURSEL, 0, 0, &current);
    if (FAILED(hr))
        return hr;

    if (remove)
    {
        if (current != index)
            return S_OK;
        return UIA_E_INVALIDOPERATION;
    }
    if (current == index)
        return S_OK;
    if (add && current >= 0)
        return UIA_E_INVALIDOPERATION;

    hr = msaa_send_message_long(hwnd, CB_SETCURSEL, index, 0, &result);
    if (FAILED(hr) || result == CB_ERR)
        return FAILED(hr) ? hr : UIA_E_INVALIDOPERATION;
    return S_OK;
}

static HRESULT tab_selection_item_select(struct msaa_provider *provider, BOOL add, BOOL remove)
{
    HWND hwnd = provider->hwnd;
    LONG index, current, result;
    DWORD style;
    HRESULT hr;

    if (!hwnd || !IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (!IsWindowEnabled(hwnd))
        return UIA_E_ELEMENTNOTENABLED;
    if (!msaa_selection_item_index(provider, &index))
        return E_INVALIDARG;
    style = GetWindowLongW(hwnd, GWL_STYLE);
    hr = msaa_send_message_long(hwnd, TCM_GETCURSEL, 0, 0, &current);
    if (FAILED(hr))
        return hr;

    if (remove)
    {
        if (current != index)
            return S_OK;
        if (!(style & TCS_BUTTONS))
            return UIA_E_INVALIDOPERATION;
        hr = msaa_send_message_long(hwnd, TCM_DESELECTALL, 0, 0, &result);
        return hr;
    }
    if (add)
        return UIA_E_INVALIDOPERATION;
    if (current == index)
        return S_OK;

    hr = msaa_send_message_long(hwnd, TCM_SETCURSEL, index, 0, &result);
    return hr;
}

/*
 * ISelectionItemProvider interface for MSAA-backed selectable elements.
 */
static inline struct msaa_provider *impl_from_msaa_selection_item_provider(ISelectionItemProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, ISelectionItemProvider_iface);
}

static HRESULT WINAPI msaa_selection_item_provider_QueryInterface(ISelectionItemProvider *iface, REFIID riid, void **out)
{
    struct msaa_provider *provider = impl_from_msaa_selection_item_provider(iface);
    return msaa_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, out);
}

static ULONG WINAPI msaa_selection_item_provider_AddRef(ISelectionItemProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_selection_item_provider(iface);
    return msaa_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI msaa_selection_item_provider_Release(ISelectionItemProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_selection_item_provider(iface);
    return msaa_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI msaa_selection_item_provider_Select(ISelectionItemProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_selection_item_provider(iface);

    if (msaa_hwnd_is_class(provider->hwnd, L"ListBox"))
        return listbox_selection_item_select(provider, FALSE, FALSE);
    if (msaa_hwnd_is_class(provider->hwnd, L"ComboBox"))
        return combobox_selection_item_select(provider, FALSE, FALSE);
    if (msaa_hwnd_is_class(provider->hwnd, L"SysTabControl32"))
        return tab_selection_item_select(provider, FALSE, FALSE);
    return msaa_acc_provider_Select(&provider->ILegacyIAccessibleProvider_iface,
            SELFLAG_TAKESELECTION | SELFLAG_TAKEFOCUS);
}

static HRESULT WINAPI msaa_selection_item_provider_AddToSelection(ISelectionItemProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_selection_item_provider(iface);

    if (msaa_hwnd_is_class(provider->hwnd, L"ListBox"))
        return listbox_selection_item_select(provider, TRUE, FALSE);
    if (msaa_hwnd_is_class(provider->hwnd, L"ComboBox"))
        return combobox_selection_item_select(provider, TRUE, FALSE);
    if (msaa_hwnd_is_class(provider->hwnd, L"SysTabControl32"))
        return tab_selection_item_select(provider, TRUE, FALSE);
    return msaa_acc_provider_Select(&provider->ILegacyIAccessibleProvider_iface,
            SELFLAG_ADDSELECTION | SELFLAG_TAKEFOCUS);
}

static HRESULT WINAPI msaa_selection_item_provider_RemoveFromSelection(ISelectionItemProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_selection_item_provider(iface);

    if (msaa_hwnd_is_class(provider->hwnd, L"ListBox"))
        return listbox_selection_item_select(provider, FALSE, TRUE);
    if (msaa_hwnd_is_class(provider->hwnd, L"ComboBox"))
        return combobox_selection_item_select(provider, FALSE, TRUE);
    if (msaa_hwnd_is_class(provider->hwnd, L"SysTabControl32"))
        return tab_selection_item_select(provider, FALSE, TRUE);
    return msaa_acc_provider_Select(&provider->ILegacyIAccessibleProvider_iface, SELFLAG_REMOVESELECTION);
}

static HRESULT WINAPI msaa_selection_item_provider_get_IsSelected(ISelectionItemProvider *iface, BOOL *out)
{
    struct msaa_provider *provider = impl_from_msaa_selection_item_provider(iface);
    HRESULT hr;

    if (!out)
        return E_POINTER;
#ifdef __LIBERNT__
    if (provider->default_control == MSAA_CONTROL_BUTTON && provider->hwnd &&
            msaa_button_role(GetWindowLongW(provider->hwnd, GWL_STYLE) & BS_TYPEMASK) == ROLE_SYSTEM_RADIOBUTTON)
    {
        hr = msaa_check_acc_state_hres(provider->acc, provider->cid, STATE_SYSTEM_CHECKED);
        if (FAILED(hr))
            return hr;
        *out = hr == S_OK;
        return S_OK;
    }
#endif
    hr = msaa_check_acc_state_hres(provider->acc, provider->cid, STATE_SYSTEM_SELECTED);
    if (FAILED(hr))
        return hr;
    *out = hr == S_OK;
    return S_OK;
}

HRESULT create_default_msaa_provider(HWND hwnd, IRawElementProviderSimple **provider);

static HRESULT WINAPI msaa_selection_item_provider_get_SelectionContainer(ISelectionItemProvider *iface,
        IRawElementProviderSimple **out)
{
    struct msaa_provider *provider = impl_from_msaa_selection_item_provider(iface);
    HRESULT hr;

    if (!out)
        return E_POINTER;
    *out = NULL;
#ifdef __LIBERNT__
    if (provider->default_control == MSAA_CONTROL_BUTTON && provider->hwnd &&
            msaa_button_role(GetWindowLongW(provider->hwnd, GWL_STYLE) & BS_TYPEMASK) == ROLE_SYSTEM_RADIOBUTTON)
        return S_OK;
#endif
    if (provider->hwnd)
    {
        hr = create_default_msaa_provider(provider->hwnd, out);
        if (SUCCEEDED(hr) && *out)
            return hr;
    }
    return create_msaa_provider(provider->parent ? provider->parent : provider->acc,
            CHILDID_SELF, provider->hwnd, FALSE, FALSE, out);
}

static const ISelectionItemProviderVtbl msaa_selection_item_provider_vtbl =
{
    msaa_selection_item_provider_QueryInterface,
    msaa_selection_item_provider_AddRef,
    msaa_selection_item_provider_Release,
    msaa_selection_item_provider_Select,
    msaa_selection_item_provider_AddToSelection,
    msaa_selection_item_provider_RemoveFromSelection,
    msaa_selection_item_provider_get_IsSelected,
    msaa_selection_item_provider_get_SelectionContainer,
};

/*
 * ISelectionProvider interface for MSAA-backed selection containers.
 */
static inline struct msaa_provider *impl_from_msaa_selection_provider(ISelectionProvider *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, ISelectionProvider_iface);
}

static HRESULT WINAPI msaa_selection_provider_QueryInterface(ISelectionProvider *iface, REFIID riid, void **out)
{
    struct msaa_provider *provider = impl_from_msaa_selection_provider(iface);
    return msaa_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, out);
}

static ULONG WINAPI msaa_selection_provider_AddRef(ISelectionProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_selection_provider(iface);
    return msaa_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI msaa_selection_provider_Release(ISelectionProvider *iface)
{
    struct msaa_provider *provider = impl_from_msaa_selection_provider(iface);
    return msaa_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI msaa_selection_provider_GetSelection(ISelectionProvider *iface, SAFEARRAY **out)
{
    struct msaa_provider *provider = impl_from_msaa_selection_provider(iface);
    return msaa_acc_provider_GetSelection(&provider->ILegacyIAccessibleProvider_iface, out);
}

static HRESULT WINAPI msaa_selection_provider_get_CanSelectMultiple(ISelectionProvider *iface, BOOL *out)
{
    struct msaa_provider *provider = impl_from_msaa_selection_provider(iface);

    if (!out)
        return E_POINTER;
    *out = provider->selection_multiple;
    return S_OK;
}

static HRESULT WINAPI msaa_selection_provider_get_IsSelectionRequired(ISelectionProvider *iface, BOOL *out)
{
    struct msaa_provider *provider = impl_from_msaa_selection_provider(iface);
    DWORD style;

    if (!out)
        return E_POINTER;
    switch (provider->selection_container_kind)
    {
    case MSAA_SELECTION_CONTAINER_LISTBOX:
        if (provider->selection_multiple)
        {
            *out = FALSE;
            return S_OK;
        }
        if (!IsWindow(provider->hwnd))
            return UIA_E_ELEMENTNOTAVAILABLE;
        {
            LRESULT selected;
            HRESULT hr = uia_send_message_timeout(provider->hwnd, LB_GETCURSEL, 0, 0,
                    UIA_DEFAULT_MSG_TIMEOUT, &selected);
            if (FAILED(hr))
                return hr;
            *out = selected >= 0;
        }
        return S_OK;
    case MSAA_SELECTION_CONTAINER_TAB:
        if (!IsWindow(provider->hwnd))
            return UIA_E_ELEMENTNOTAVAILABLE;
        style = GetWindowLongW(provider->hwnd, GWL_STYLE);
        *out = !(style & TCS_BUTTONS);
        return S_OK;
    case MSAA_SELECTION_CONTAINER_LISTVIEW:
        *out = FALSE;
        return S_OK;
    case MSAA_SELECTION_CONTAINER_COMBOBOX:
        if (!IsWindow(provider->hwnd))
            return UIA_E_ELEMENTNOTAVAILABLE;
        {
            LRESULT selected;
            HRESULT hr = uia_send_message_timeout(provider->hwnd, CB_GETCURSEL, 0, 0,
                    UIA_DEFAULT_MSG_TIMEOUT, &selected);
            if (FAILED(hr))
                return hr;
            *out = selected >= 0;
        }
        return S_OK;
    default:
        *out = provider->selection_required;
        return S_OK;
    }
}

static const ISelectionProviderVtbl msaa_selection_provider_vtbl =
{
    msaa_selection_provider_QueryInterface,
    msaa_selection_provider_AddRef,
    msaa_selection_provider_Release,
    msaa_selection_provider_GetSelection,
    msaa_selection_provider_get_CanSelectMultiple,
    msaa_selection_provider_get_IsSelectionRequired,
};

static void msaa_init_selection_item_pattern(struct msaa_provider *provider)
{
    VARIANT role;
    HRESULT hr;

    if (provider->ISelectionItemProvider_iface.lpVtbl)
        return;
    VariantInit(&role);
    hr = IAccessible_get_accRole(provider->acc, provider->cid, &role);
    if (FAILED(hr) || V_VT(&role) != VT_I4)
        return;

    switch (V_I4(&role))
    {
    case ROLE_SYSTEM_LISTITEM:
    case ROLE_SYSTEM_OUTLINEITEM:
    case ROLE_SYSTEM_PAGETAB:
    case ROLE_SYSTEM_RADIOBUTTON:
        provider->ISelectionItemProvider_iface.lpVtbl = &msaa_selection_item_provider_vtbl;
        break;
    }
    VariantClear(&role);
}


#ifdef __LIBERNT__
static void msaa_init_scroll_item_pattern(struct msaa_provider *provider)
{
    VARIANT role;
    HRESULT hr;

    if (provider->IScrollItemProvider_iface.lpVtbl)
        return;
    VariantInit(&role);
    hr = IAccessible_get_accRole(provider->acc, provider->cid, &role);
    if (SUCCEEDED(hr) && V_VT(&role) == VT_I4 &&
            (V_I4(&role) == ROLE_SYSTEM_LISTITEM || V_I4(&role) == ROLE_SYSTEM_OUTLINEITEM))
        provider->IScrollItemProvider_iface.lpVtbl = &msaa_scroll_item_provider_vtbl;
    VariantClear(&role);
}

static void msaa_init_msaa_value_pattern(struct msaa_provider *provider)
{
    VARIANT role;
    HRESULT hr;

    if (provider->IValueProvider_iface.lpVtbl)
        return;
    VariantInit(&role);
    hr = IAccessible_get_accRole(provider->acc, provider->cid, &role);
    if (SUCCEEDED(hr) && V_VT(&role) == VT_I4 && V_I4(&role) == ROLE_SYSTEM_LINK)
        provider->IValueProvider_iface.lpVtbl = &msaa_value_provider_vtbl;
    VariantClear(&role);
}

static void msaa_init_invoke_pattern(struct msaa_provider *provider)
{
    LONG control_type = 0;
    VARIANT role;
    BOOL supported = FALSE;
    HRESULT hr;

    if (provider->IInvokeProvider_iface.lpVtbl)
        return;
    VariantInit(&role);
    hr = IAccessible_get_accRole(provider->acc, provider->cid, &role);
    if (SUCCEEDED(hr) && V_VT(&role) == VT_I4)
        control_type = msaa_role_to_uia_control_type(V_I4(&role));
    VariantClear(&role);

    switch (control_type)
    {
    case UIA_ButtonControlTypeId:
    case UIA_HyperlinkControlTypeId:
    case UIA_MenuItemControlTypeId:
    case UIA_SplitButtonControlTypeId:
        supported = TRUE;
        break;
    }

    if (!supported && control_type != UIA_TreeItemControlTypeId && control_type != UIA_TabItemControlTypeId)
    {
        BSTR default_action = NULL;

        hr = IAccessible_get_accDefaultAction(provider->acc, provider->cid, &default_action);
        if (SUCCEEDED(hr) && default_action && default_action[0])
            supported = TRUE;
        SysFreeString(default_action);
    }

    if (supported)
        provider->IInvokeProvider_iface.lpVtbl = &msaa_invoke_provider_vtbl;
}
#endif

IUnknown *uia_query_provider_pattern(IRawElementProviderSimple *provider, PATTERNID id)
{
    const struct uia_pattern_info *info = uia_pattern_info_from_id(id);
    IUnknown *pattern = NULL, *typed = NULL;
    HRESULT hr;

    if (!info)
        return NULL;

    hr = IRawElementProviderSimple_GetPatternProvider(provider, id, &pattern);
    if (SUCCEEDED(hr) && pattern)
    {
        hr = IUnknown_QueryInterface(pattern, info->pattern_iid, (void **)&typed);
        if (FAILED(hr))
        {
            typed = NULL;
            WARN("Failed to get pattern interface from object\n");
        }
    }
    if (pattern)
        IUnknown_Release(pattern);
    return typed;
}

struct hosted_legacy_provider
{
    ILegacyIAccessibleProvider ILegacyIAccessibleProvider_iface;
    LONG ref;
    IRawElementProviderSimple *raw_provider;
    HWND host;
    BOOL is_root;
};

static struct hosted_legacy_provider *impl_from_hosted_legacy(ILegacyIAccessibleProvider *iface)
{
    return CONTAINING_RECORD(iface, struct hosted_legacy_provider, ILegacyIAccessibleProvider_iface);
}

static HRESULT WINAPI hosted_legacy_QueryInterface(ILegacyIAccessibleProvider *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_ILegacyIAccessibleProvider))
        return E_NOINTERFACE;

    *out = iface;
    ILegacyIAccessibleProvider_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI hosted_legacy_AddRef(ILegacyIAccessibleProvider *iface)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);

    return InterlockedIncrement(&provider->ref);
}

static ULONG WINAPI hosted_legacy_Release(ILegacyIAccessibleProvider *iface)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);
    ULONG ref = InterlockedDecrement(&provider->ref);

    if (!ref)
    {
        IRawElementProviderSimple_Release(provider->raw_provider);
        free(provider);
    }

    return ref;
}

static void hosted_legacy_get_property(struct hosted_legacy_provider *provider, PROPERTYID prop, VARIANT *out)
{
    VariantInit(out);
    if (FAILED(IRawElementProviderSimple_GetPropertyValue(provider->raw_provider, prop, out)))
        VariantClear(out);
}

static BOOL hosted_legacy_get_boolean(struct hosted_legacy_provider *provider, PROPERTYID prop, BOOL fallback)
{
    VARIANT value;

    hosted_legacy_get_property(provider, prop, &value);
    if (V_VT(&value) == VT_BOOL)
        fallback = V_BOOL(&value) != VARIANT_FALSE;
    VariantClear(&value);
    return fallback;
}

static CONTROLTYPEID hosted_legacy_control_type(struct hosted_legacy_provider *provider)
{
    CONTROLTYPEID type = UIA_CustomControlTypeId;
    VARIANT value;

    hosted_legacy_get_property(provider, UIA_ControlTypePropertyId, &value);
    if (V_VT(&value) == VT_I4)
        type = V_I4(&value);
    VariantClear(&value);
    return type;
}

static HRESULT WINAPI hosted_legacy_GetIAccessible(ILegacyIAccessibleProvider *iface, IAccessible **out)
{
    *out = NULL;
    return S_OK;
}

static HRESULT WINAPI hosted_legacy_get_ChildId(ILegacyIAccessibleProvider *iface, int *out)
{
    *out = CHILDID_SELF;
    return S_OK;
}

static HRESULT hosted_legacy_read_string(ILegacyIAccessibleProvider *iface, PROPERTYID prop, BSTR *out)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);
    VARIANT value;

    *out = NULL;
    hosted_legacy_get_property(provider, prop, &value);
    if (V_VT(&value) == VT_BSTR)
        *out = V_BSTR(&value);
    else
        VariantClear(&value);
    return S_OK;
}

static HRESULT WINAPI hosted_legacy_get_Name(ILegacyIAccessibleProvider *iface, BSTR *out)
{
    return hosted_legacy_read_string(iface, UIA_NamePropertyId, out);
}

static HRESULT WINAPI hosted_legacy_get_Value(ILegacyIAccessibleProvider *iface, BSTR *out)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);
    IValueProvider *value;
    HRESULT hr = S_OK;

    *out = NULL;
    if (hosted_legacy_get_boolean(provider, UIA_IsPasswordPropertyId, FALSE))
    {
        *out = SysAllocString(L"");
        return *out ? S_OK : E_OUTOFMEMORY;
    }

    value = (IValueProvider *)uia_query_provider_pattern(provider->raw_provider, UIA_ValuePatternId);
    if (value)
    {
        hr = IValueProvider_get_Value(value, out);
        IValueProvider_Release(value);
    }
    return hr;
}

static HRESULT WINAPI hosted_legacy_get_Description(ILegacyIAccessibleProvider *iface, BSTR *out)
{
    *out = NULL;
    return S_OK;
}

static HRESULT WINAPI hosted_legacy_get_Help(ILegacyIAccessibleProvider *iface, BSTR *out)
{
    return hosted_legacy_read_string(iface, UIA_HelpTextPropertyId, out);
}

static HRESULT WINAPI hosted_legacy_get_KeyboardShortcut(ILegacyIAccessibleProvider *iface, BSTR *out)
{
    return hosted_legacy_read_string(iface, UIA_AccessKeyPropertyId, out);
}

static HRESULT WINAPI hosted_legacy_get_Role(ILegacyIAccessibleProvider *iface, DWORD *out)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);
    static const DWORD roles[] =
    {
        ROLE_SYSTEM_PUSHBUTTON, ROLE_SYSTEM_CLIENT, ROLE_SYSTEM_CHECKBUTTON, ROLE_SYSTEM_COMBOBOX,
        ROLE_SYSTEM_TEXT, ROLE_SYSTEM_LINK, ROLE_SYSTEM_GRAPHIC, ROLE_SYSTEM_LISTITEM, ROLE_SYSTEM_LIST,
        ROLE_SYSTEM_MENUPOPUP, ROLE_SYSTEM_MENUBAR, ROLE_SYSTEM_MENUITEM, ROLE_SYSTEM_PROGRESSBAR,
        ROLE_SYSTEM_RADIOBUTTON, ROLE_SYSTEM_SCROLLBAR, ROLE_SYSTEM_SLIDER, ROLE_SYSTEM_SPINBUTTON,
        ROLE_SYSTEM_STATUSBAR, ROLE_SYSTEM_PAGETABLIST, ROLE_SYSTEM_PAGETAB, ROLE_SYSTEM_STATICTEXT,
        ROLE_SYSTEM_TOOLBAR, ROLE_SYSTEM_TOOLTIP, ROLE_SYSTEM_OUTLINE, ROLE_SYSTEM_OUTLINEITEM,
        ROLE_SYSTEM_CLIENT, ROLE_SYSTEM_GROUPING, ROLE_SYSTEM_INDICATOR, ROLE_SYSTEM_LIST,
        ROLE_SYSTEM_LISTITEM, ROLE_SYSTEM_DOCUMENT, ROLE_SYSTEM_SPLITBUTTON, ROLE_SYSTEM_WINDOW,
        ROLE_SYSTEM_PANE, ROLE_SYSTEM_LIST, ROLE_SYSTEM_COLUMNHEADER, ROLE_SYSTEM_TABLE,
        ROLE_SYSTEM_TITLEBAR, ROLE_SYSTEM_SEPARATOR, ROLE_SYSTEM_CLIENT, ROLE_SYSTEM_CLIENT,
    };
    CONTROLTYPEID type = hosted_legacy_control_type(provider);

    *out = ROLE_SYSTEM_CLIENT;
    if (type >= UIA_ButtonControlTypeId && (unsigned int)(type - UIA_ButtonControlTypeId) < ARRAY_SIZE(roles))
        *out = roles[type - UIA_ButtonControlTypeId];
    return S_OK;
}

static HRESULT WINAPI hosted_legacy_get_State(ILegacyIAccessibleProvider *iface, DWORD *out)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);
    BOOL enabled, focused = FALSE;
    IToggleProvider *toggle;
    enum ToggleState state = ToggleState_Off;
    GUITHREADINFO gui = {sizeof(gui)};

    *out = 0;
    if (provider->is_root)
    {
        if (!IsWindowVisible(provider->host))
            *out |= STATE_SYSTEM_INVISIBLE;
        if (GetGUIThreadInfo(GetWindowThreadProcessId(provider->host, NULL), &gui))
            focused = gui.hwndFocus == provider->host;
    }
    enabled = !provider->is_root || IsWindowEnabled(provider->host);
    if (!hosted_legacy_get_boolean(provider, UIA_IsEnabledPropertyId, enabled))
        *out |= STATE_SYSTEM_UNAVAILABLE;
    if (hosted_legacy_get_boolean(provider, UIA_IsKeyboardFocusablePropertyId, provider->is_root))
        *out |= STATE_SYSTEM_FOCUSABLE;
    if (hosted_legacy_get_boolean(provider, UIA_HasKeyboardFocusPropertyId, focused))
        *out |= STATE_SYSTEM_FOCUSED;
    if (hosted_legacy_get_boolean(provider, UIA_IsOffscreenPropertyId, FALSE))
        *out |= STATE_SYSTEM_OFFSCREEN;
    if (hosted_legacy_get_boolean(provider, UIA_IsPasswordPropertyId, FALSE))
        *out |= STATE_SYSTEM_PROTECTED;
    toggle = (IToggleProvider *)uia_query_provider_pattern(provider->raw_provider, UIA_TogglePatternId);
    if (toggle)
    {
        if (SUCCEEDED(IToggleProvider_get_ToggleState(toggle, &state)))
        {
            if (state == ToggleState_On)
                *out |= STATE_SYSTEM_CHECKED;
            else if (state == ToggleState_Indeterminate)
                *out |= STATE_SYSTEM_MIXED;
        }
        IToggleProvider_Release(toggle);
    }
    return S_OK;
}

static HRESULT WINAPI hosted_legacy_GetSelection(ILegacyIAccessibleProvider *iface, SAFEARRAY **out)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);
    ISelectionProvider *selection = (ISelectionProvider *)uia_query_provider_pattern(provider->raw_provider, UIA_SelectionPatternId);
    HRESULT hr = S_OK;

    *out = NULL;
    if (selection)
    {
        hr = ISelectionProvider_GetSelection(selection, out);
        ISelectionProvider_Release(selection);
    }
    return hr;
}

static HRESULT WINAPI hosted_legacy_Select(ILegacyIAccessibleProvider *iface, LONG flags)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);
    ISelectionItemProvider *item;
    HRESULT hr;

    flags &= ~SELFLAG_TAKEFOCUS;
    if (!flags)
        return S_OK;

    item = (ISelectionItemProvider *)uia_query_provider_pattern(provider->raw_provider, UIA_SelectionItemPatternId);
    if (!item)
        return DISP_E_MEMBERNOTFOUND;

    switch (flags)
    {
    case SELFLAG_TAKESELECTION:
        hr = ISelectionItemProvider_Select(item);
        break;
    case SELFLAG_ADDSELECTION:
        hr = ISelectionItemProvider_AddToSelection(item);
        break;
    case SELFLAG_REMOVESELECTION:
        hr = ISelectionItemProvider_RemoveFromSelection(item);
        break;
    default:
        hr = DISP_E_MEMBERNOTFOUND;
        break;
    }
    ISelectionItemProvider_Release(item);
    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI hosted_legacy_DoDefaultAction(ILegacyIAccessibleProvider *iface)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);
    IInvokeProvider *invoke;

    invoke = (IInvokeProvider *)uia_query_provider_pattern(provider->raw_provider, UIA_InvokePatternId);
    if (invoke)
    {
        IInvokeProvider_Invoke(invoke);
        IInvokeProvider_Release(invoke);
    }
    return S_OK;
}

static HRESULT WINAPI hosted_legacy_SetValue(ILegacyIAccessibleProvider *iface, LPCWSTR value)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);
    IValueProvider *value_provider;
    HRESULT hr;

    value_provider = (IValueProvider *)uia_query_provider_pattern(provider->raw_provider, UIA_ValuePatternId);
    if (!value_provider)
        return E_NOTIMPL;

    hr = IValueProvider_SetValue(value_provider, value);
    IValueProvider_Release(value_provider);
    return SUCCEEDED(hr) ? S_OK : hr;
}

static HRESULT WINAPI hosted_legacy_get_DefaultAction(ILegacyIAccessibleProvider *iface, BSTR *out)
{
    struct hosted_legacy_provider *provider = impl_from_hosted_legacy(iface);
    unsigned int id;

    *out = NULL;
    switch (hosted_legacy_control_type(provider))
    {
    case UIA_ButtonControlTypeId:
        id = IDS_UIA_PRESS;
        break;
    case UIA_CheckBoxControlTypeId:
    case UIA_RadioButtonControlTypeId:
        id = IDS_UIA_CHECK;
        break;
    case UIA_HyperlinkControlTypeId:
        id = IDS_UIA_JUMP;
        break;
    case UIA_ListItemControlTypeId:
    case UIA_DataItemControlTypeId:
        id = IDS_UIA_DOUBLE_CLICK;
        break;
    case UIA_MenuItemControlTypeId:
        id = IDS_UIA_EXECUTE;
        break;
    case UIA_TabItemControlTypeId:
        id = IDS_UIA_SWITCH;
        break;
    case UIA_HeaderItemControlTypeId:
        id = IDS_UIA_CLICK;
        break;
    default:
        return S_OK;
    }
    return uia_load_legacy_action(id, out);
}

static const ILegacyIAccessibleProviderVtbl hosted_legacy_vtbl =
{
    hosted_legacy_QueryInterface,
    hosted_legacy_AddRef,
    hosted_legacy_Release,
    hosted_legacy_Select,
    hosted_legacy_DoDefaultAction,
    hosted_legacy_SetValue,
    hosted_legacy_GetIAccessible,
    hosted_legacy_get_ChildId,
    hosted_legacy_get_Name,
    hosted_legacy_get_Value,
    hosted_legacy_get_Description,
    hosted_legacy_get_Role,
    hosted_legacy_get_State,
    hosted_legacy_get_Help,
    hosted_legacy_get_KeyboardShortcut,
    hosted_legacy_GetSelection,
    hosted_legacy_get_DefaultAction,
};

HRESULT create_hosted_legacy_provider(IRawElementProviderSimple *raw_provider, HWND host, BOOL is_root, IUnknown **out)
{
    struct hosted_legacy_provider *provider;

    if (!(provider = calloc(1, sizeof(*provider))))
        return E_OUTOFMEMORY;

    provider->ILegacyIAccessibleProvider_iface.lpVtbl = &hosted_legacy_vtbl;
    provider->ref = 1;
    provider->raw_provider = raw_provider;
    provider->host = host;
    provider->is_root = is_root;
    IRawElementProviderSimple_AddRef(raw_provider);
    *out = (IUnknown *)provider;
    return S_OK;
}

/*
 * IProxyProviderWinEventHandler interface for UiaProviderFromIAccessible
 * providers.
 */
static inline struct msaa_provider *impl_from_msaa_winevent_handler(IProxyProviderWinEventHandler *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IProxyProviderWinEventHandler_iface);
}

static HRESULT WINAPI msaa_winevent_handler_QueryInterface(IProxyProviderWinEventHandler *iface, REFIID riid,
        void **ppv)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_winevent_handler(iface);
    return IRawElementProviderSimple_QueryInterface(&msaa_prov->IRawElementProviderSimple_iface, riid, ppv);
}

static ULONG WINAPI msaa_winevent_handler_AddRef(IProxyProviderWinEventHandler *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_winevent_handler(iface);
    return IRawElementProviderSimple_AddRef(&msaa_prov->IRawElementProviderSimple_iface);
}

static ULONG WINAPI msaa_winevent_handler_Release(IProxyProviderWinEventHandler *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_winevent_handler(iface);
    return IRawElementProviderSimple_Release(&msaa_prov->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI msaa_winevent_handler_RespondToWinEvent(IProxyProviderWinEventHandler *iface, DWORD event_id,
        HWND hwnd, LONG objid, LONG cid, IProxyProviderWinEventSink *event_sink)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_winevent_handler(iface);
    HRESULT hr;

    TRACE("%p, %ld, %p, %ld, %ld, %p\n", iface, event_id, hwnd, objid, cid, event_sink);

    switch (event_id)
    {
    case EVENT_SYSTEM_ALERT:
        hr = IProxyProviderWinEventSink_AddAutomationEvent(event_sink, &msaa_prov->IRawElementProviderSimple_iface,
                UIA_SystemAlertEventId);
        if (FAILED(hr))
            WARN("AddAutomationEvent failed with hr %#lx\n", hr);
        break;

#ifdef __LIBERNT__
    case EVENT_OBJECT_NAMECHANGE:
    {
        VARIANT v;

        hr = IRawElementProviderSimple_GetPropertyValue(&msaa_prov->IRawElementProviderSimple_iface,
                UIA_NamePropertyId, &v);
        if (FAILED(hr))
            return hr;

        hr = IProxyProviderWinEventSink_AddAutomationPropertyChangedEvent(event_sink,
                &msaa_prov->IRawElementProviderSimple_iface, UIA_NamePropertyId, v);
        VariantClear(&v);
        if (FAILED(hr))
            WARN("AddAutomationPropertyChangedEvent failed with hr %#lx\n", hr);
        break;
    }

    case EVENT_OBJECT_REORDER:
    {
        IAccessible *acc = NULL;

        /* FIXME: the children of a child element named by the event are not invalidated */
        hr = AccessibleObjectFromWindow(hwnd, objid, &IID_IAccessible, (void **)&acc);
        if (FAILED(hr))
            return hr;
        if (!acc)
            return E_FAIL;
        IAccessible_Release(acc);

        hr = IProxyProviderWinEventSink_AddStructureChangedEvent(event_sink,
                &msaa_prov->IRawElementProviderSimple_iface, StructureChangeType_ChildrenInvalidated, NULL);
        if (FAILED(hr))
            WARN("AddStructureChangedEvent failed with hr %#lx\n", hr);
        break;
    }

#else
    case EVENT_OBJECT_REORDER:
    case EVENT_OBJECT_NAMECHANGE:
#endif
    case EVENT_OBJECT_SELECTION:
    case EVENT_OBJECT_VALUECHANGE:
    case EVENT_OBJECT_HELPCHANGE:
    case EVENT_OBJECT_INVOKED:
        FIXME("WinEvent %ld currently unimplemented\n", event_id);
        return E_NOTIMPL;

    default:
        break;
    }

    return S_OK;
}

static const IProxyProviderWinEventHandlerVtbl msaa_winevent_handler_vtbl = {
    msaa_winevent_handler_QueryInterface,
    msaa_winevent_handler_AddRef,
    msaa_winevent_handler_Release,
    msaa_winevent_handler_RespondToWinEvent,
};

#ifdef __LIBERNT__
static inline struct msaa_provider *impl_from_msaa_identity(IAccIdentity *iface)
{
    return CONTAINING_RECORD(iface, struct msaa_provider, IAccIdentity_iface);
}

static HRESULT WINAPI msaa_identity_QueryInterface(IAccIdentity *iface, REFIID riid, void **ppv)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_identity(iface);
    return IRawElementProviderSimple_QueryInterface(&msaa_prov->IRawElementProviderSimple_iface, riid, ppv);
}

static ULONG WINAPI msaa_identity_AddRef(IAccIdentity *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_identity(iface);
    return IRawElementProviderSimple_AddRef(&msaa_prov->IRawElementProviderSimple_iface);
}

static ULONG WINAPI msaa_identity_Release(IAccIdentity *iface)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_identity(iface);
    return IRawElementProviderSimple_Release(&msaa_prov->IRawElementProviderSimple_iface);
}

/* The identity of the proxy is the identity of the IAccessible it wraps, for its own child ID. */
static HRESULT WINAPI msaa_identity_GetIdentityString(IAccIdentity *iface, DWORD child_id, BYTE **str, DWORD *len)
{
    struct msaa_provider *msaa_prov = impl_from_msaa_identity(iface);
    IAccIdentity *identity = NULL;
    HRESULT hr;

    TRACE("%p, %lu, %p, %p\n", iface, child_id, str, len);

    *str = NULL;
    *len = 0;
    hr = IAccessible_QueryInterface(msaa_prov->acc, &IID_IAccIdentity, (void **)&identity);
    if (hr != S_OK || !identity)
        return S_OK;

    hr = IAccIdentity_GetIdentityString(identity, V_I4(&msaa_prov->cid), str, len);
    IAccIdentity_Release(identity);
    if (FAILED(hr))
    {
        WARN("GetIdentityString failed with hr %#lx\n", hr);
        *str = NULL;
        *len = 0;
    }

    return S_OK;
}

static const IAccIdentityVtbl msaa_identity_vtbl = {
    msaa_identity_QueryInterface,
    msaa_identity_AddRef,
    msaa_identity_Release,
    msaa_identity_GetIdentityString,
};

HRESULT uia_get_provider_identity(IRawElementProviderSimple *elprov, BYTE **identity, DWORD *identity_len)
{
    IAccIdentity *acc_identity = NULL;
    HRESULT hr;

    *identity = NULL;
    *identity_len = 0;
    hr = IRawElementProviderSimple_QueryInterface(elprov, &IID_IAccIdentity, (void **)&acc_identity);
    if (FAILED(hr) || !acc_identity)
        return S_OK;

    hr = IAccIdentity_GetIdentityString(acc_identity, CHILDID_SELF, identity, identity_len);
    IAccIdentity_Release(acc_identity);
    if (FAILED(hr))
        return hr;

    if (!*identity_len)
    {
        CoTaskMemFree(*identity);
        *identity = NULL;
    }

    return S_OK;
}

/*
 * Annotation provider: the provider placed in front of the main provider when
 * that one has an IAccIdentity, serving the properties annotated for that identity.
 */
struct annotation_provider {
    IRawElementProviderSimple IRawElementProviderSimple_iface;
    LONG refcount;

    BYTE *identity;
    DWORD identity_len;
};

static inline struct annotation_provider *impl_from_annotation_provider(IRawElementProviderSimple *iface)
{
    return CONTAINING_RECORD(iface, struct annotation_provider, IRawElementProviderSimple_iface);
}

static HRESULT WINAPI annotation_provider_QueryInterface(IRawElementProviderSimple *iface, REFIID riid, void **ppv)
{
    *ppv = NULL;
    if (!IsEqualIID(riid, &IID_IRawElementProviderSimple) && !IsEqualIID(riid, &IID_IUnknown))
        return E_NOINTERFACE;

    *ppv = iface;
    IRawElementProviderSimple_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI annotation_provider_AddRef(IRawElementProviderSimple *iface)
{
    struct annotation_provider *prov = impl_from_annotation_provider(iface);
    ULONG refcount = InterlockedIncrement(&prov->refcount);

    TRACE("%p, refcount %ld\n", iface, refcount);
    assert(refcount > 1);
    return refcount;
}

static ULONG WINAPI annotation_provider_Release(IRawElementProviderSimple *iface)
{
    struct annotation_provider *prov = impl_from_annotation_provider(iface);
    ULONG refcount = InterlockedDecrement(&prov->refcount);

    TRACE("%p, refcount %ld\n", iface, refcount);
    assert(refcount != (ULONG)-1);
    if (!refcount)
    {
        CoTaskMemFree(prov->identity);
        free(prov);
    }

    return refcount;
}

static HRESULT WINAPI annotation_provider_get_ProviderOptions(IRawElementProviderSimple *iface,
        enum ProviderOptions *ret_val)
{
    TRACE("%p, %p\n", iface, ret_val);
    *ret_val = ProviderOptions_ClientSideProvider;
    return S_OK;
}

static HRESULT WINAPI annotation_provider_GetPatternProvider(IRawElementProviderSimple *iface,
        PATTERNID pattern_id, IUnknown **ret_val)
{
    TRACE("%p, %d, %p\n", iface, pattern_id, ret_val);
    *ret_val = NULL;
    return S_OK;
}

static HRESULT WINAPI annotation_provider_GetPropertyValue(IRawElementProviderSimple *iface,
        PROPERTYID prop_id, VARIANT *ret_val)
{
    TRACE("%p, %d, %p\n", iface, prop_id, ret_val);

    VariantInit(ret_val);
    if (prop_id == UIA_ProviderDescriptionPropertyId)
    {
        V_BSTR(ret_val) = SysAllocString(L"Microsoft: Annotation Proxy");
        if (!V_BSTR(ret_val))
            return E_OUTOFMEMORY;
        V_VT(ret_val) = VT_BSTR;
        return S_OK;
    }

    /* FIXME: the values annotated for the identity are not looked up, every property is left to the other providers */
    return S_OK;
}

static HRESULT WINAPI annotation_provider_get_HostRawElementProvider(IRawElementProviderSimple *iface,
        IRawElementProviderSimple **ret_val)
{
    TRACE("%p, %p\n", iface, ret_val);
    *ret_val = NULL;
    return S_OK;
}

static const IRawElementProviderSimpleVtbl annotation_provider_vtbl = {
    annotation_provider_QueryInterface,
    annotation_provider_AddRef,
    annotation_provider_Release,
    annotation_provider_get_ProviderOptions,
    annotation_provider_GetPatternProvider,
    annotation_provider_GetPropertyValue,
    annotation_provider_get_HostRawElementProvider,
};

HRESULT create_annotation_provider(BYTE *identity, DWORD identity_len, IRawElementProviderSimple **elprov)
{
    struct annotation_provider *prov;

    assert(identity);
    assert(identity_len);
    *elprov = NULL;
    if (!(prov = calloc(1, sizeof(*prov))))
        return E_OUTOFMEMORY;

    prov->IRawElementProviderSimple_iface.lpVtbl = &annotation_provider_vtbl;
    prov->refcount = 1;
    prov->identity = identity;
    prov->identity_len = identity_len;

    *elprov = &prov->IRawElementProviderSimple_iface;
    return S_OK;
}

#endif
HRESULT create_msaa_provider(IAccessible *acc, LONG child_id, HWND hwnd, BOOL root_acc_known,
        BOOL is_root_acc, IRawElementProviderSimple **elprov)
{
    struct msaa_provider *msaa_prov = calloc(1, sizeof(*msaa_prov));

    if (!msaa_prov)
        return E_OUTOFMEMORY;

    msaa_prov->IRawElementProviderSimple_iface.lpVtbl = &msaa_provider_vtbl;
    msaa_prov->IRawElementProviderFragment_iface.lpVtbl = &msaa_fragment_vtbl;
    msaa_prov->IRawElementProviderFragmentRoot_iface.lpVtbl = &msaa_fragment_root_vtbl;
    msaa_prov->ILegacyIAccessibleProvider_iface.lpVtbl = &msaa_acc_provider_vtbl;
    msaa_prov->IProxyProviderWinEventHandler_iface.lpVtbl = &msaa_winevent_handler_vtbl;
#ifdef __LIBERNT__
    msaa_prov->IAccIdentity_iface.lpVtbl = &msaa_identity_vtbl;
#endif
    msaa_prov->refcount = 1;
#ifdef __LIBERNT__
    msaa_prov->object_id = OBJID_CLIENT;
#endif
    variant_init_i4(&msaa_prov->cid, child_id);
    msaa_prov->acc = acc;
    IAccessible_AddRef(acc);
    msaa_prov->ia2 = msaa_acc_get_ia2(acc);

    if (!hwnd)
    {
        HRESULT hr;

        hr = WindowFromAccessibleObject(acc, &msaa_prov->hwnd);
        if (FAILED(hr))
            WARN("WindowFromAccessibleObject failed with hr %#lx\n", hr);
    }
    else
        msaa_prov->hwnd = hwnd;

    if (root_acc_known)
    {
        msaa_prov->root_acc_check_ran = TRUE;
        msaa_prov->is_root_acc = is_root_acc;
    }

    msaa_init_selection_item_pattern(msaa_prov);
#ifdef __LIBERNT__
    msaa_init_invoke_pattern(msaa_prov);
    msaa_init_scroll_item_pattern(msaa_prov);
    msaa_init_msaa_value_pattern(msaa_prov);
    if (child_id == 1 && msaa_prov->hwnd && msaa_hwnd_is_class(msaa_prov->hwnd, L"ComboBox") &&
            (GetWindowLongW(msaa_prov->hwnd, GWL_STYLE) & CBS_DROPDOWNLIST) == CBS_DROPDOWNLIST)
    {
        msaa_prov->IValueProvider_iface.lpVtbl = &hwnd_value_provider_vtbl;
        msaa_prov->value_combobox = TRUE;
    }
#endif
    *elprov = &msaa_prov->IRawElementProviderSimple_iface;

    return S_OK;
}

HRESULT create_default_msaa_provider(HWND hwnd, IRawElementProviderSimple **provider)
{
    WCHAR name[32];
    IAccessible *acc = NULL;
    HRESULT hr;

    *provider = NULL;
    hr = AccessibleObjectFromWindow(hwnd, OBJID_CLIENT, &IID_IAccessible, (void **)&acc);
    if (FAILED(hr) || !acc)
        return hr;

    hr = create_msaa_provider(acc, CHILDID_SELF, hwnd, TRUE, TRUE, provider);
    if (SUCCEEDED(hr) && RealGetWindowClassW(hwnd, name, ARRAY_SIZE(name)) && msaa_acc_is_oleacc_proxy(acc))
    {
        struct msaa_provider *msaa = impl_from_msaa_provider(*provider);

        if (!lstrcmpiW(name, L"Button"))
        {
            DWORD style = GetWindowLongW(hwnd, GWL_STYLE) & BS_TYPEMASK;

            msaa->default_control = MSAA_CONTROL_BUTTON;
            if (style != BS_GROUPBOX)
                msaa->IInvokeProvider_iface.lpVtbl = &hwnd_invoke_provider_vtbl;
            if (style == BS_CHECKBOX || style == BS_AUTOCHECKBOX || style == BS_3STATE || style == BS_AUTO3STATE)
                msaa->IToggleProvider_iface.lpVtbl = &hwnd_toggle_provider_vtbl;
        }
        else if (!lstrcmpiW(name, L"Static") && (GetWindowLongW(hwnd, GWL_STYLE) & SS_TYPEMASK) == SS_LEFT)
            msaa->default_control = MSAA_CONTROL_STATIC;
        else if (!lstrcmpiW(name, L"Edit"))
        {
            msaa->default_control = MSAA_CONTROL_EDIT;
            msaa->IValueProvider_iface.lpVtbl = &hwnd_value_provider_vtbl;
        }
        else if (!lstrcmpiW(name, L"RICHEDIT") || !lstrcmpiW(name, L"RichEdit20A") ||
                !lstrcmpiW(name, L"RichEdit20W"))
        {
            msaa->default_control = MSAA_CONTROL_EDIT;
            msaa->IValueProvider_iface.lpVtbl = &msaa_value_provider_vtbl;
        }
        else if (!lstrcmpiW(name, L"ListBox"))
        {
            msaa->ISelectionProvider_iface.lpVtbl = &msaa_selection_provider_vtbl;
            msaa->selection_container_kind = MSAA_SELECTION_CONTAINER_LISTBOX;
        }
        else if (!lstrcmpiW(name, L"SysTabControl32"))
        {
            msaa->ISelectionProvider_iface.lpVtbl = &msaa_selection_provider_vtbl;
            msaa->selection_required = TRUE;
            msaa->selection_container_kind = MSAA_SELECTION_CONTAINER_TAB;
        }
        else if (!lstrcmpiW(name, L"SysListView32"))
        {
            DWORD style = GetWindowLongW(hwnd, GWL_STYLE);

            msaa->ISelectionProvider_iface.lpVtbl = &msaa_selection_provider_vtbl;
            msaa->selection_multiple = !(style & LVS_SINGLESEL);
            msaa->selection_container_kind = MSAA_SELECTION_CONTAINER_LISTVIEW;
        }
        else if (!lstrcmpiW(name, WC_TREEVIEWW))
            msaa->ISelectionProvider_iface.lpVtbl = &msaa_selection_provider_vtbl;
        else if (!lstrcmpiW(name, WC_HEADERW))
            msaa->control_type = UIA_HeaderControlTypeId;
        else if (!lstrcmpiW(name, L"ComboBox"))
        {
            DWORD style = GetWindowLongW(hwnd, GWL_STYLE) & CBS_DROPDOWNLIST;

            if (style == CBS_DROPDOWN || style == CBS_DROPDOWNLIST)
                msaa->IExpandCollapseProvider_iface.lpVtbl = &hwnd_expand_collapse_provider_vtbl;
            msaa->IValueProvider_iface.lpVtbl = &hwnd_value_provider_vtbl;
            msaa->value_combobox = TRUE;
        }
        else if (!lstrcmpiW(name, WC_SCROLLBARW) && hwnd_scrollbar_scrollable(hwnd) && hwnd_scrollbar_has_thumb(hwnd))
        {
            msaa->IRangeValueProvider_iface.lpVtbl = &hwnd_range_value_provider_vtbl;
            msaa->range_value_kind = MSAA_RANGE_VALUE_SCROLLBAR;
        }
        else if (!lstrcmpiW(name, TRACKBAR_CLASSW))
        {
            msaa->IRangeValueProvider_iface.lpVtbl = &hwnd_range_value_provider_vtbl;
            msaa->range_value_kind = MSAA_RANGE_VALUE_TRACKBAR;
        }
        else if (!lstrcmpiW(name, PROGRESS_CLASSW))
        {
            msaa->IRangeValueProvider_iface.lpVtbl = &hwnd_range_value_provider_vtbl;
            msaa->range_value_read_only = TRUE;
            msaa->range_value_kind = MSAA_RANGE_VALUE_PROGRESS;
        }
    }
    IAccessible_Release(acc);
    return hr;
}

/***********************************************************************
 *          UiaProviderFromIAccessible (uiautomationcore.@)
 */
HRESULT WINAPI UiaProviderFromIAccessible(IAccessible *acc, LONG child_id, DWORD flags,
        IRawElementProviderSimple **elprov)
{
    HWND hwnd = NULL;
    HRESULT hr;

    TRACE("(%p, %ld, %#lx, %p)\n", acc, child_id, flags, elprov);

    if (elprov)
        *elprov = NULL;

    if (!elprov)
        return E_POINTER;
    if (!acc)
        return E_INVALIDARG;

    if (flags != UIA_PFIA_DEFAULT)
    {
        FIXME("unsupported flags %#lx\n", flags);
        return E_NOTIMPL;
    }

    if (msaa_acc_is_oleacc_proxy(acc))
    {
        WARN("Cannot wrap an oleacc proxy IAccessible!\n");
        return E_INVALIDARG;
    }

    hr = WindowFromAccessibleObject(acc, &hwnd);
    if (FAILED(hr))
       return hr;
    if (!hwnd)
        return E_FAIL;

    return create_msaa_provider(acc, child_id, hwnd, FALSE, FALSE, elprov);
}

HRESULT uia_get_hr_for_last_error(void)
{
    DWORD last_err = GetLastError();

    switch (last_err)
    {
    case ERROR_INVALID_WINDOW_HANDLE:
        return UIA_E_ELEMENTNOTAVAILABLE;

    case ERROR_TIMEOUT:
        return UIA_E_TIMEOUT;

    default:
        return E_FAIL;
    }
}

static HRESULT uia_send_message_timeout(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, UINT timeout, LRESULT *lres)
{
    *lres = 0;
    if (!SendMessageTimeoutW(hwnd, msg, wparam, lparam, SMTO_NORMAL, timeout, (PDWORD_PTR)lres))
        return uia_get_hr_for_last_error();

    return S_OK;
}

static HRESULT get_uia_control_type_for_hwnd(HWND hwnd, int *control_type)
{
    LONG_PTR style, ex_style;

    *control_type = 0;
    if ((ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE)) & WS_EX_APPWINDOW)
    {
        *control_type = UIA_WindowControlTypeId;
        return S_OK;
    }

    SetLastError(NO_ERROR);
    if (!(style = GetWindowLongPtrW(hwnd, GWL_STYLE)) && (GetLastError() != NO_ERROR))
        return uia_get_hr_for_last_error();

    /*
     * Non-caption HWNDs that are popups or tool windows aren't considered full
     * windows, only panes.
     */
    if (((style & WS_CAPTION) != WS_CAPTION) && ((ex_style & WS_EX_TOOLWINDOW) || (style & WS_POPUP)))
    {
        *control_type = UIA_PaneControlTypeId;
        return S_OK;
    }

    /* Non top-level HWNDs are considered panes as well. */
    if (!uia_is_top_level_hwnd(hwnd))
        *control_type = UIA_PaneControlTypeId;
    else
        *control_type = UIA_WindowControlTypeId;

    return S_OK;
}

/*
 * Default ProviderType_BaseHwnd IRawElementProviderSimple interface.
 */
struct base_hwnd_provider {
    IRawElementProviderSimple IRawElementProviderSimple_iface;
    IRawElementProviderFragment IRawElementProviderFragment_iface;
    LONG refcount;

    HWND hwnd;
};

static inline struct base_hwnd_provider *impl_from_base_hwnd_provider(IRawElementProviderSimple *iface)
{
    return CONTAINING_RECORD(iface, struct base_hwnd_provider, IRawElementProviderSimple_iface);
}

static HRESULT WINAPI base_hwnd_provider_QueryInterface(IRawElementProviderSimple *iface, REFIID riid, void **ppv)
{
    struct base_hwnd_provider *base_hwnd_prov = impl_from_base_hwnd_provider(iface);

    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IRawElementProviderSimple) || IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else if (IsEqualIID(riid, &IID_IRawElementProviderFragment))
        *ppv = &base_hwnd_prov->IRawElementProviderFragment_iface;
    else
        return E_NOINTERFACE;

    IRawElementProviderSimple_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI base_hwnd_provider_AddRef(IRawElementProviderSimple *iface)
{
    struct base_hwnd_provider *base_hwnd_prov = impl_from_base_hwnd_provider(iface);
    ULONG refcount = InterlockedIncrement(&base_hwnd_prov->refcount);

    TRACE("%p, refcount %ld\n", iface, refcount);

    return refcount;
}

static ULONG WINAPI base_hwnd_provider_Release(IRawElementProviderSimple *iface)
{
    struct base_hwnd_provider *base_hwnd_prov = impl_from_base_hwnd_provider(iface);
    ULONG refcount = InterlockedDecrement(&base_hwnd_prov->refcount);

    TRACE("%p, refcount %ld\n", iface, refcount);

    if (!refcount)
        free(base_hwnd_prov);

    return refcount;
}

static HRESULT WINAPI base_hwnd_provider_get_ProviderOptions(IRawElementProviderSimple *iface,
        enum ProviderOptions *ret_val)
{
    TRACE("%p, %p\n", iface, ret_val);
    *ret_val = ProviderOptions_ClientSideProvider;
    return S_OK;
}

static HRESULT WINAPI base_hwnd_provider_GetPatternProvider(IRawElementProviderSimple *iface,
        PATTERNID pattern_id, IUnknown **ret_val)
{
    FIXME("%p, %d, %p: stub\n", iface, pattern_id, ret_val);
    *ret_val = NULL;
    return E_NOTIMPL;
}

#ifdef __LIBERNT__
struct ipaddress_field_enum
{
    HWND parent;
    HWND target;
    ULONG index;
    LONG field;
};

static BOOL CALLBACK ipaddress_field_enum_proc(HWND hwnd, LPARAM lparam)
{
    struct ipaddress_field_enum *data = (struct ipaddress_field_enum *)lparam;

    if (GetAncestor(hwnd, GA_PARENT) != data->parent || !msaa_hwnd_is_class(hwnd, WC_EDITW))
        return TRUE;

    if (hwnd == data->target)
    {
        if (data->index < 4)
            data->field = 3 - (LONG)data->index;
        return FALSE;
    }

    data->index++;
    return TRUE;
}

static BOOL uia_ipaddress_field_index(HWND hwnd, ULONG *field)
{
    struct ipaddress_field_enum data;
    HWND parent;

    if (!msaa_hwnd_is_class(hwnd, WC_EDITW))
        return FALSE;

    parent = GetAncestor(hwnd, GA_PARENT);
    if (!msaa_hwnd_is_class(parent, WC_IPADDRESSW))
        return FALSE;

    data.parent = parent;
    data.target = hwnd;
    data.index = 0;
    data.field = -1;
    EnumChildWindows(parent, ipaddress_field_enum_proc, (LPARAM)&data);
    if (data.field < 0)
        return FALSE;

    *field = data.field;
    return TRUE;
}
#endif

static HRESULT WINAPI base_hwnd_provider_GetPropertyValue(IRawElementProviderSimple *iface,
        PROPERTYID prop_id, VARIANT *ret_val)
{
    struct base_hwnd_provider *base_hwnd_prov = impl_from_base_hwnd_provider(iface);
    HRESULT hr = S_OK;

    TRACE("%p, %d, %p\n", iface, prop_id, ret_val);

    VariantInit(ret_val);
    if (!IsWindow(base_hwnd_prov->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;

    switch (prop_id)
    {
    case UIA_ProviderDescriptionPropertyId:
        V_VT(ret_val) = VT_BSTR;
        V_BSTR(ret_val) = SysAllocString(L"Wine: HWND Proxy");
        break;

#ifdef __LIBERNT__
    case UIA_HasKeyboardFocusPropertyId:
    {
        DWORD thread_id = GetWindowThreadProcessId(base_hwnd_prov->hwnd, NULL);
        GUITHREADINFO info = {sizeof(info)};

        variant_init_bool(ret_val, thread_id && GetGUIThreadInfo(thread_id, &info) &&
                info.hwndFocus == base_hwnd_prov->hwnd);
        break;
    }

    case UIA_IsEnabledPropertyId:
        variant_init_bool(ret_val, IsWindowEnabled(base_hwnd_prov->hwnd));
        break;
#endif

    case UIA_NativeWindowHandlePropertyId:
        V_VT(ret_val) = VT_I4;
        V_I4(ret_val) = HandleToUlong(base_hwnd_prov->hwnd);
        break;

    case UIA_AutomationIdPropertyId:
    {
        WCHAR automation_id[32];
        LONG id;
#ifdef __LIBERNT__
        ULONG field;
#endif

#ifdef __LIBERNT__
        if (uia_ipaddress_field_index(base_hwnd_prov->hwnd, &field))
        {
            swprintf(automation_id, ARRAY_SIZE(automation_id), L"Field%lu", field);
            V_BSTR(ret_val) = SysAllocString(automation_id);
        }
        else
#endif
        {
            id = (LONG)GetWindowLongPtrW(base_hwnd_prov->hwnd, GWLP_ID);
            if (id)
            {
                wsprintfW(automation_id, L"%ld", id);
                V_BSTR(ret_val) = SysAllocString(automation_id);
            }
            else
                V_BSTR(ret_val) = SysAllocString(L"");
        }
        if (!V_BSTR(ret_val))
            return E_OUTOFMEMORY;
        V_VT(ret_val) = VT_BSTR;
        break;
    }

    case UIA_ProcessIdPropertyId:
    {
        DWORD pid;

        if (!GetWindowThreadProcessId(base_hwnd_prov->hwnd, &pid))
            return UIA_E_ELEMENTNOTAVAILABLE;

        V_VT(ret_val) = VT_I4;
        V_I4(ret_val) = pid;
        break;
    }

#ifdef __LIBERNT__
    case UIA_FrameworkIdPropertyId:
        V_BSTR(ret_val) = SysAllocString(L"Win32");
        if (!V_BSTR(ret_val))
            return E_OUTOFMEMORY;
        V_VT(ret_val) = VT_BSTR;
        break;
#endif

    case UIA_ClassNamePropertyId:
    {
        WCHAR buf[256] = { 0 };

        if (!GetClassNameW(base_hwnd_prov->hwnd, buf, ARRAY_SIZE(buf)))
            hr = uia_get_hr_for_last_error();
        else
        {
            V_VT(ret_val) = VT_BSTR;
            V_BSTR(ret_val) = SysAllocString(buf);
        }
        break;
    }

    case UIA_NamePropertyId:
    {
        LRESULT lres;

        V_VT(ret_val) = VT_BSTR;
        V_BSTR(ret_val) = SysAllocString(L"");
        hr = uia_send_message_timeout(base_hwnd_prov->hwnd, WM_GETTEXTLENGTH, 0, 0, UIA_DEFAULT_MSG_TIMEOUT, &lres);
        if (FAILED(hr) || !lres)
            break;

        if (!SysReAllocStringLen(&V_BSTR(ret_val), NULL, lres))
        {
            hr = E_OUTOFMEMORY;
            break;
        }

        hr = uia_send_message_timeout(base_hwnd_prov->hwnd, WM_GETTEXT, SysStringLen(V_BSTR(ret_val)) + 1,
                (LPARAM)V_BSTR(ret_val), UIA_DEFAULT_MSG_TIMEOUT, &lres);
        break;
    }

    case UIA_ControlTypePropertyId:
    {
        int control_type;

        hr = get_uia_control_type_for_hwnd(base_hwnd_prov->hwnd, &control_type);
        if (SUCCEEDED(hr))
        {
            V_VT(ret_val) = VT_I4;
            V_I4(ret_val) = control_type;
        }
        break;
    }

    default:
        break;
    }

    if (FAILED(hr))
        VariantClear(ret_val);

    return hr;
}

static HRESULT WINAPI base_hwnd_provider_get_HostRawElementProvider(IRawElementProviderSimple *iface,
        IRawElementProviderSimple **ret_val)
{
    TRACE("%p, %p\n", iface, ret_val);
    *ret_val = NULL;
    return S_OK;
}

static const IRawElementProviderSimpleVtbl base_hwnd_provider_vtbl = {
    base_hwnd_provider_QueryInterface,
    base_hwnd_provider_AddRef,
    base_hwnd_provider_Release,
    base_hwnd_provider_get_ProviderOptions,
    base_hwnd_provider_GetPatternProvider,
    base_hwnd_provider_GetPropertyValue,
    base_hwnd_provider_get_HostRawElementProvider,
};

/*
 * IRawElementProviderFragment interface for default ProviderType_BaseHwnd
 * providers.
 */
static inline struct base_hwnd_provider *impl_from_base_hwnd_fragment(IRawElementProviderFragment *iface)
{
    return CONTAINING_RECORD(iface, struct base_hwnd_provider, IRawElementProviderFragment_iface);
}

static HRESULT WINAPI base_hwnd_fragment_QueryInterface(IRawElementProviderFragment *iface, REFIID riid,
        void **ppv)
{
    struct base_hwnd_provider *base_hwnd_prov = impl_from_base_hwnd_fragment(iface);
    return IRawElementProviderSimple_QueryInterface(&base_hwnd_prov->IRawElementProviderSimple_iface, riid, ppv);
}

static ULONG WINAPI base_hwnd_fragment_AddRef(IRawElementProviderFragment *iface)
{
    struct base_hwnd_provider *base_hwnd_prov = impl_from_base_hwnd_fragment(iface);
    return IRawElementProviderSimple_AddRef(&base_hwnd_prov->IRawElementProviderSimple_iface);
}

static ULONG WINAPI base_hwnd_fragment_Release(IRawElementProviderFragment *iface)
{
    struct base_hwnd_provider *base_hwnd_prov = impl_from_base_hwnd_fragment(iface);
    return IRawElementProviderSimple_Release(&base_hwnd_prov->IRawElementProviderSimple_iface);
}

#ifdef __LIBERNT__
static HWND base_hwnd_get_uia_parent(HWND hwnd)
{
    HWND owner;

    if (uia_is_top_level_hwnd(hwnd) && (owner = GetWindow(hwnd, GW_OWNER)))
        return owner;

    return GetAncestor(hwnd, GA_PARENT);
}

#define UIA_MAX_HWND_CHILDREN 4096

struct base_hwnd_children
{
    HWND parent;
    HWND *hwnds;
    ULONG count;
    ULONG capacity;
    HRESULT hr;
};

static BOOL CALLBACK base_hwnd_collect_proc(HWND hwnd, LPARAM lparam)
{
    struct base_hwnd_children *children = (struct base_hwnd_children *)lparam;
    HWND *tmp;

    if (base_hwnd_get_uia_parent(hwnd) != children->parent || !uia_hwnd_is_visible(hwnd))
        return TRUE;

    if (children->count == UIA_MAX_HWND_CHILDREN)
        return FALSE;

    if (children->count == children->capacity)
    {
        ULONG new_capacity = children->capacity ? children->capacity * 2 : 8;

        tmp = realloc(children->hwnds, new_capacity * sizeof(*tmp));
        if (!tmp)
        {
            children->hr = E_OUTOFMEMORY;
            return FALSE;
        }
        children->hwnds = tmp;
        children->capacity = new_capacity;
    }

    children->hwnds[children->count++] = hwnd;
    return TRUE;
}

static HRESULT base_hwnd_collect_uia_children(HWND parent, HWND **ret_children, ULONG *ret_count)
{
    struct base_hwnd_children children = { parent };

    *ret_children = NULL;
    *ret_count = 0;

    /* Visible owned popups come first, then visible child windows, each in z-order. */
    EnumWindows(base_hwnd_collect_proc, (LPARAM)&children);
    if (SUCCEEDED(children.hr) && parent != GetDesktopWindow())
        EnumChildWindows(parent, base_hwnd_collect_proc, (LPARAM)&children);

    if (FAILED(children.hr))
    {
        free(children.hwnds);
        return children.hr;
    }

    *ret_children = children.hwnds;
    *ret_count = children.count;
    return S_OK;
}

static HRESULT base_hwnd_get_navigation_target(HWND hwnd, enum NavigateDirection direction, HWND *ret_hwnd)
{
    HWND *children = NULL, parent;
    ULONG count = 0, i;
    HRESULT hr;

    *ret_hwnd = NULL;

    if (direction == NavigateDirection_FirstChild || direction == NavigateDirection_LastChild)
    {
        hr = base_hwnd_collect_uia_children(hwnd, &children, &count);
        if (FAILED(hr))
            return hr;

        if (count)
            *ret_hwnd = (direction == NavigateDirection_FirstChild) ? children[0] : children[count - 1];

        free(children);
        return S_OK;
    }

    parent = base_hwnd_get_uia_parent(hwnd);
    if (!parent)
        return S_OK;

    hr = base_hwnd_collect_uia_children(parent, &children, &count);
    if (FAILED(hr))
        return hr;

    for (i = 0; i < count && children[i] != hwnd; i++)
        ;

    if (i < count)
    {
        if (direction == NavigateDirection_NextSibling && i + 1 < count)
            *ret_hwnd = children[i + 1];
        else if (direction == NavigateDirection_PreviousSibling && i > 0)
            *ret_hwnd = children[i - 1];
    }

    free(children);
    return S_OK;
}
#endif

static HRESULT WINAPI base_hwnd_fragment_Navigate(IRawElementProviderFragment *iface,
        enum NavigateDirection direction, IRawElementProviderFragment **ret_val)
{
    struct base_hwnd_provider *base_hwnd_prov = impl_from_base_hwnd_fragment(iface);
    IRawElementProviderSimple *elprov = NULL;
    HRESULT hr = S_OK;

    TRACE("%p, %d, %p\n", iface, direction, ret_val);

    *ret_val = NULL;

    switch (direction)
    {
    case NavigateDirection_Parent:
    {
        HWND parent, owner;

        /*
         * Top level owned windows have their owner window as a parent instead
         * of the desktop window.
         */
        if (uia_is_top_level_hwnd(base_hwnd_prov->hwnd) && (owner = GetWindow(base_hwnd_prov->hwnd, GW_OWNER)))
            parent = owner;
        else
            parent = GetAncestor(base_hwnd_prov->hwnd, GA_PARENT);

        if (parent)
            hr = create_base_hwnd_provider(parent, &elprov);
        break;
    }

    case NavigateDirection_FirstChild:
    case NavigateDirection_LastChild:
    case NavigateDirection_PreviousSibling:
    case NavigateDirection_NextSibling:
#ifdef __LIBERNT__
    {
        HWND target = NULL;

        hr = base_hwnd_get_navigation_target(base_hwnd_prov->hwnd, direction, &target);
        if (FAILED(hr))
            return hr;

        if (target && (!IsWindow(target) || !uia_hwnd_is_visible(target)))
            target = NULL;

        if (target)
            hr = create_base_hwnd_provider(target, &elprov);
        break;
    }
#else
        FIXME("Unimplemented NavigateDirection %d\n", direction);
        return E_NOTIMPL;
#endif

    default:
        FIXME("Invalid NavigateDirection %d\n", direction);
        return E_INVALIDARG;
    }

    if (elprov)
    {
        hr = IRawElementProviderSimple_QueryInterface(elprov, &IID_IRawElementProviderFragment, (void **)ret_val);
        IRawElementProviderSimple_Release(elprov);
    }

    return hr;
}

static HRESULT WINAPI base_hwnd_fragment_GetRuntimeId(IRawElementProviderFragment *iface,
        SAFEARRAY **ret_val)
{
    FIXME("%p, %p: stub!\n", iface, ret_val);
    *ret_val = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI base_hwnd_fragment_get_BoundingRectangle(IRawElementProviderFragment *iface,
        struct UiaRect *ret_val)
{
    struct base_hwnd_provider *base_hwnd_prov = impl_from_base_hwnd_fragment(iface);
    RECT rect = { 0 };

    TRACE("%p, %p\n", iface, ret_val);

    memset(ret_val, 0, sizeof(*ret_val));

    /* Top level minimized window - Return empty rect. */
    if (uia_is_top_level_hwnd(base_hwnd_prov->hwnd) && IsIconic(base_hwnd_prov->hwnd))
        return S_OK;

    if (!GetWindowRect(base_hwnd_prov->hwnd, &rect))
        return uia_get_hr_for_last_error();

    ret_val->left = rect.left;
    ret_val->top = rect.top;
    ret_val->width = (rect.right - rect.left);
    ret_val->height = (rect.bottom - rect.top);

    return S_OK;
}

static HRESULT WINAPI base_hwnd_fragment_GetEmbeddedFragmentRoots(IRawElementProviderFragment *iface,
        SAFEARRAY **ret_val)
{
    FIXME("%p, %p: stub!\n", iface, ret_val);
    *ret_val = NULL;
    return S_OK;
}

static HRESULT WINAPI base_hwnd_fragment_SetFocus(IRawElementProviderFragment *iface)
{
    FIXME("%p: stub!\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI base_hwnd_fragment_get_FragmentRoot(IRawElementProviderFragment *iface,
        IRawElementProviderFragmentRoot **ret_val)
{
    FIXME("%p, %p: stub!\n", iface, ret_val);
    *ret_val = NULL;
    return S_OK;
}

static const IRawElementProviderFragmentVtbl base_hwnd_fragment_vtbl = {
    base_hwnd_fragment_QueryInterface,
    base_hwnd_fragment_AddRef,
    base_hwnd_fragment_Release,
    base_hwnd_fragment_Navigate,
    base_hwnd_fragment_GetRuntimeId,
    base_hwnd_fragment_get_BoundingRectangle,
    base_hwnd_fragment_GetEmbeddedFragmentRoots,
    base_hwnd_fragment_SetFocus,
    base_hwnd_fragment_get_FragmentRoot,
};

HRESULT create_base_hwnd_provider(HWND hwnd, IRawElementProviderSimple **elprov)
{
    struct base_hwnd_provider *base_hwnd_prov;

    *elprov = NULL;

    if (!hwnd)
        return E_INVALIDARG;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;

    if (!(base_hwnd_prov = calloc(1, sizeof(*base_hwnd_prov))))
        return E_OUTOFMEMORY;

    base_hwnd_prov->IRawElementProviderSimple_iface.lpVtbl = &base_hwnd_provider_vtbl;
    base_hwnd_prov->IRawElementProviderFragment_iface.lpVtbl = &base_hwnd_fragment_vtbl;
    base_hwnd_prov->refcount = 1;
    base_hwnd_prov->hwnd = hwnd;
    *elprov = &base_hwnd_prov->IRawElementProviderSimple_iface;

    return S_OK;
}

#ifdef __LIBERNT__
/*
 * Default ProviderType_NonClientArea IRawElementProviderSimple interface.
 */
struct nonclient_provider {
    IRawElementProviderSimple IRawElementProviderSimple_iface;
    IRawElementProviderFragment IRawElementProviderFragment_iface;
    IWindowProvider IWindowProvider_iface;
    ITransformProvider ITransformProvider_iface;
    IScrollProvider IScrollProvider_iface;
    LONG refcount;

    HWND hwnd;
};

static inline struct nonclient_provider *impl_from_nonclient_provider(IRawElementProviderSimple *iface)
{
    return CONTAINING_RECORD(iface, struct nonclient_provider, IRawElementProviderSimple_iface);
}

static HRESULT WINAPI nonclient_provider_QueryInterface(IRawElementProviderSimple *iface, REFIID riid, void **ppv)
{
    struct nonclient_provider *provider = impl_from_nonclient_provider(iface);

    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IRawElementProviderSimple) || IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else if (IsEqualIID(riid, &IID_IRawElementProviderFragment))
        *ppv = &provider->IRawElementProviderFragment_iface;
    else if (IsEqualIID(riid, &IID_IWindowProvider))
        *ppv = &provider->IWindowProvider_iface;
    else if (IsEqualIID(riid, &IID_ITransformProvider))
        *ppv = &provider->ITransformProvider_iface;
    else if (IsEqualIID(riid, &IID_IScrollProvider))
        *ppv = &provider->IScrollProvider_iface;
    else
        return E_NOINTERFACE;

    IRawElementProviderSimple_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI nonclient_provider_AddRef(IRawElementProviderSimple *iface)
{
    struct nonclient_provider *nc_prov = impl_from_nonclient_provider(iface);
    ULONG refcount = InterlockedIncrement(&nc_prov->refcount);

    TRACE("%p, refcount %ld\n", iface, refcount);
    return refcount;
}

static ULONG WINAPI nonclient_provider_Release(IRawElementProviderSimple *iface)
{
    struct nonclient_provider *nc_prov = impl_from_nonclient_provider(iface);
    ULONG refcount = InterlockedDecrement(&nc_prov->refcount);

    TRACE("%p, refcount %ld\n", iface, refcount);
    if (!refcount)
        free(nc_prov);

    return refcount;
}

static HRESULT WINAPI nonclient_provider_get_ProviderOptions(IRawElementProviderSimple *iface,
        enum ProviderOptions *ret_val)
{
    TRACE("%p, %p\n", iface, ret_val);
    *ret_val = ProviderOptions_ClientSideProvider | ProviderOptions_NonClientAreaProvider;
    return S_OK;
}

static struct nonclient_provider *impl_from_IWindowProvider(IWindowProvider *iface)
{
    return CONTAINING_RECORD(iface, struct nonclient_provider, IWindowProvider_iface);
}

static HRESULT WINAPI nonclient_window_QueryInterface(IWindowProvider *iface, REFIID iid, void **out)
{
    struct nonclient_provider *provider = impl_from_IWindowProvider(iface);

    return IRawElementProviderSimple_QueryInterface(&provider->IRawElementProviderSimple_iface, iid, out);
}

static ULONG WINAPI nonclient_window_AddRef(IWindowProvider *iface)
{
    struct nonclient_provider *provider = impl_from_IWindowProvider(iface);

    return IRawElementProviderSimple_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI nonclient_window_Release(IWindowProvider *iface)
{
    struct nonclient_provider *provider = impl_from_IWindowProvider(iface);

    return IRawElementProviderSimple_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI nonclient_window_SetVisualState(IWindowProvider *iface, enum WindowVisualState state)
{
    HWND hwnd = impl_from_IWindowProvider(iface)->hwnd;
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE);

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (style & WS_DISABLED)
        return UIA_E_INVALIDOPERATION;

    switch (state)
    {
    case WindowVisualState_Normal:
        ShowWindowAsync(hwnd, SW_RESTORE);
        break;
    case WindowVisualState_Maximized:
        if (!(style & WS_MAXIMIZEBOX))
            return UIA_E_INVALIDOPERATION;
        if (!PostMessageW(hwnd, WM_SYSCOMMAND, SC_MAXIMIZE, 0))
            return HRESULT_FROM_WIN32(GetLastError());
        break;
    case WindowVisualState_Minimized:
        if (!(style & WS_MINIMIZEBOX))
            return UIA_E_INVALIDOPERATION;
        if (!PostMessageW(hwnd, WM_SYSCOMMAND, SC_MINIMIZE, 0))
            return HRESULT_FROM_WIN32(GetLastError());
        break;
    default:
        break;
    }
    return S_OK;
}

static HRESULT WINAPI nonclient_window_Close(IWindowProvider *iface)
{
    HWND hwnd = impl_from_IWindowProvider(iface)->hwnd;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    return PostMessageW(hwnd, WM_SYSCOMMAND, SC_CLOSE, 0) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

static HRESULT WINAPI nonclient_window_WaitForInputIdle(IWindowProvider *iface, int milliseconds, BOOL *out)
{
    HWND hwnd = impl_from_IWindowProvider(iface)->hwnd;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    *out = FALSE;
    return E_NOTIMPL;
}

static HRESULT nonclient_window_get_style(IWindowProvider *iface, int index, DWORD mask, BOOL *out)
{
    HWND hwnd = impl_from_IWindowProvider(iface)->hwnd;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    *out = (GetWindowLongW(hwnd, index) & mask) != 0;
    return S_OK;
}

static HRESULT WINAPI nonclient_window_get_CanMaximize(IWindowProvider *iface, BOOL *out)
{
    return nonclient_window_get_style(iface, GWL_STYLE, WS_MAXIMIZEBOX, out);
}

static HRESULT WINAPI nonclient_window_get_CanMinimize(IWindowProvider *iface, BOOL *out)
{
    return nonclient_window_get_style(iface, GWL_STYLE, WS_MINIMIZEBOX, out);
}

static HRESULT WINAPI nonclient_window_get_IsModal(IWindowProvider *iface, BOOL *out)
{
    HWND hwnd = impl_from_IWindowProvider(iface)->hwnd;
    HWND owner;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    owner = GetWindow(hwnd, GW_OWNER);
    *out = owner && !IsWindowEnabled(owner);
    return S_OK;
}

static HRESULT WINAPI nonclient_window_get_WindowVisualState(IWindowProvider *iface, enum WindowVisualState *out)
{
    HWND hwnd = impl_from_IWindowProvider(iface)->hwnd;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if (IsIconic(hwnd))
        *out = WindowVisualState_Minimized;
    else if (IsZoomed(hwnd))
        *out = WindowVisualState_Maximized;
    else
        *out = WindowVisualState_Normal;
    return S_OK;
}

static HRESULT WINAPI nonclient_window_get_WindowInteractionState(IWindowProvider *iface,
        enum WindowInteractionState *out)
{
    HWND hwnd = impl_from_IWindowProvider(iface)->hwnd;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    *out = IsWindowEnabled(hwnd) ? WindowInteractionState_ReadyForUserInteraction : WindowInteractionState_Running;
    return S_OK;
}

static HRESULT WINAPI nonclient_window_get_IsTopmost(IWindowProvider *iface, BOOL *out)
{
    return nonclient_window_get_style(iface, GWL_EXSTYLE, WS_EX_TOPMOST, out);
}

static IWindowProviderVtbl nonclient_window_vtbl =
{
    nonclient_window_QueryInterface,
    nonclient_window_AddRef,
    nonclient_window_Release,
    nonclient_window_SetVisualState,
    nonclient_window_Close,
    nonclient_window_WaitForInputIdle,
    nonclient_window_get_CanMaximize,
    nonclient_window_get_CanMinimize,
    nonclient_window_get_IsModal,
    nonclient_window_get_WindowVisualState,
    nonclient_window_get_WindowInteractionState,
    nonclient_window_get_IsTopmost,
};

static struct nonclient_provider *impl_from_ITransformProvider(ITransformProvider *iface)
{
    return CONTAINING_RECORD(iface, struct nonclient_provider, ITransformProvider_iface);
}

static HRESULT WINAPI nonclient_transform_QueryInterface(ITransformProvider *iface, REFIID iid, void **out)
{
    struct nonclient_provider *provider = impl_from_ITransformProvider(iface);

    return IRawElementProviderSimple_QueryInterface(&provider->IRawElementProviderSimple_iface, iid, out);
}

static ULONG WINAPI nonclient_transform_AddRef(ITransformProvider *iface)
{
    struct nonclient_provider *provider = impl_from_ITransformProvider(iface);

    return IRawElementProviderSimple_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI nonclient_transform_Release(ITransformProvider *iface)
{
    struct nonclient_provider *provider = impl_from_ITransformProvider(iface);

    return IRawElementProviderSimple_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT nonclient_transform_get_capability(ITransformProvider *iface, DWORD required, BOOL *out)
{
    HWND hwnd = impl_from_ITransformProvider(iface)->hwnd;
    DWORD style;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    style = GetWindowLongW(hwnd, GWL_STYLE);
    *out = (style & required) == required && !(style & (WS_DISABLED | WS_MINIMIZE | WS_MAXIMIZE));
    return S_OK;
}

static HRESULT WINAPI nonclient_transform_get_CanMove(ITransformProvider *iface, BOOL *out)
{
    return nonclient_transform_get_capability(iface, WS_CAPTION, out);
}

static HRESULT WINAPI nonclient_transform_get_CanResize(ITransformProvider *iface, BOOL *out)
{
    return nonclient_transform_get_capability(iface, WS_THICKFRAME, out);
}

static HRESULT WINAPI nonclient_transform_get_CanRotate(ITransformProvider *iface, BOOL *out)
{
    if (!IsWindow(impl_from_ITransformProvider(iface)->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    *out = FALSE;
    return S_OK;
}

static BOOL nonclient_transform_position_in_range(double first, double second)
{
    return first >= INT_MIN && first <= INT_MAX && second >= INT_MIN && second <= INT_MAX;
}

static void nonclient_transform_clamp_position(HWND hwnd, int width, int height, POINT *position)
{
    const DWORD style = GetWindowLongW(hwnd, GWL_STYLE);
    RECT moved = {position->x, position->y, min((LONGLONG)position->x + width, LONG_MAX),
            min((LONGLONG)position->y + height, LONG_MAX)};
    RECT area, intersection;
    MONITORINFO monitor = { sizeof(monitor) };
    HMONITOR handle;

    if (style & WS_CHILD)
    {
        if (!GetClientRect(GetAncestor(hwnd, GA_PARENT), &area))
            return;
    }
    else
    {
        handle = MonitorFromRect(&moved, MONITOR_DEFAULTTOPRIMARY);
        if (!GetMonitorInfoW(handle, &monitor))
            return;
        area = monitor.rcWork;
    }

    if (IntersectRect(&intersection, &moved, &area))
        return;

    position->x = max(area.left, min(position->x, area.right - width));
    position->y = max(area.top, min(position->y, area.bottom - height));
}

static HRESULT WINAPI nonclient_transform_Move(ITransformProvider *iface, double x, double y)
{
    HWND hwnd = impl_from_ITransformProvider(iface)->hwnd;
    POINT position;
    RECT rect;
    HRESULT hr;
    BOOL can_move;

    hr = nonclient_transform_get_CanMove(iface, &can_move);
    if (FAILED(hr))
        return hr;
    if (!can_move)
        return UIA_E_INVALIDOPERATION;
    if (!nonclient_transform_position_in_range(x, y))
        return E_INVALIDARG;
    if (!GetWindowRect(hwnd, &rect))
        return HRESULT_FROM_WIN32(GetLastError());

    position.x = x;
    position.y = y;
    nonclient_transform_clamp_position(hwnd, rect.right - rect.left, rect.bottom - rect.top, &position);
    if (!SetWindowPos(hwnd, NULL, position.x, position.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE))
        return HRESULT_FROM_WIN32(GetLastError());
    return S_OK;
}

static HRESULT WINAPI nonclient_transform_Resize(ITransformProvider *iface, double width, double height)
{
    HWND hwnd = impl_from_ITransformProvider(iface)->hwnd;
    HRESULT hr;
    BOOL can_resize;

    hr = nonclient_transform_get_CanResize(iface, &can_resize);
    if (FAILED(hr))
        return hr;
    if (!can_resize)
        return UIA_E_INVALIDOPERATION;
    if (!nonclient_transform_position_in_range(width, height))
        return E_INVALIDARG;
    if (!SetWindowPos(hwnd, NULL, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE))
        return HRESULT_FROM_WIN32(GetLastError());
    return S_OK;
}

static HRESULT WINAPI nonclient_transform_Rotate(ITransformProvider *iface, double degrees)
{
    if (!IsWindow(impl_from_ITransformProvider(iface)->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    return UIA_E_INVALIDOPERATION;
}

static ITransformProviderVtbl nonclient_transform_vtbl =
{
    nonclient_transform_QueryInterface,
    nonclient_transform_AddRef,
    nonclient_transform_Release,
    nonclient_transform_Move,
    nonclient_transform_Resize,
    nonclient_transform_Rotate,
    nonclient_transform_get_CanMove,
    nonclient_transform_get_CanResize,
    nonclient_transform_get_CanRotate,
};

#ifdef __LIBERNT__
static BOOL nonclient_class_is_scrollable_text_control(HWND hwnd)
{
    WCHAR class_name[64];

    if (!RealGetWindowClassW(hwnd, class_name, ARRAY_SIZE(class_name)))
        return FALSE;
    if (!lstrcmpiW(class_name, L"Edit"))
        return TRUE;
    if (!lstrcmpiW(class_name, L"RICHEDIT") || !lstrcmpiW(class_name, L"RichEdit20A") ||
            !lstrcmpiW(class_name, L"RichEdit20W"))
        return TRUE;
    return FALSE;
}

static BOOL nonclient_has_scrollable_style(HWND hwnd)
{
    DWORD style = GetWindowLongW(hwnd, GWL_STYLE);

    if (nonclient_class_is_scrollable_text_control(hwnd))
        return !!(style & ES_MULTILINE);
    return !!(style & (WS_HSCROLL | WS_VSCROLL));
}

static BOOL nonclient_scroll_scrollable(HWND hwnd, int bar)
{
    LONG object_id = bar == SB_VERT ? OBJID_VSCROLL : OBJID_HSCROLL;
    SCROLLBARINFO bar_info = { sizeof(bar_info) };
    SCROLLINFO info = { sizeof(info) };
    DWORD style;

    if (!IsWindow(hwnd))
        return FALSE;
    style = GetWindowLongW(hwnd, GWL_STYLE);
    if ((bar == SB_VERT && !(style & WS_VSCROLL)) || (bar == SB_HORZ && !(style & WS_HSCROLL)))
        return FALSE;
    if (!IsWindowEnabled(hwnd))
        return FALSE;
    if (!GetScrollBarInfo(hwnd, object_id, &bar_info) ||
            (bar_info.rgstate[0] & STATE_SYSTEM_UNAVAILABLE))
        return FALSE;

    info.fMask = SIF_ALL;
    if (!GetScrollInfo(hwnd, bar, &info))
        return FALSE;
    return info.nMax != info.nMin && info.nPage != (UINT)(info.nMax - info.nMin + 1);
}

static HRESULT nonclient_scroll_get_percent(HWND hwnd, int bar, double *out)
{
    SCROLLINFO info = { sizeof(info) };
    int delta;

    *out = 0.0;
    if (!nonclient_scroll_scrollable(hwnd, bar))
        return S_OK;

    info.fMask = SIF_ALL;
    if (!GetScrollInfo(hwnd, bar, &info) || info.nMax == info.nMin ||
            info.nPage == (UINT)(info.nMax - info.nMin + 1))
        return S_OK;

    delta = info.nPage > 0 ? (int)info.nPage - 1 : 0;
    if (nonclient_class_is_scrollable_text_control(hwnd))
    {
        WCHAR class_name[64];

        if (RealGetWindowClassW(hwnd, class_name, ARRAY_SIZE(class_name)) &&
                (!lstrcmpiW(class_name, L"RICHEDIT") || !lstrcmpiW(class_name, L"RichEdit20A") ||
                !lstrcmpiW(class_name, L"RichEdit20W")))
            delta = info.nPage > 0 ? (int)info.nPage : 0;
    }

    if ((info.nMax - delta) == info.nMin)
        return S_OK;
    *out = 100.0 * (info.nPos - info.nMin) / ((info.nMax - delta) - info.nMin);
    return S_OK;
}

static HRESULT nonclient_scroll_get_view_size(HWND hwnd, int bar, double *out)
{
    SCROLLINFO info = { sizeof(info) };
    UINT page;

    *out = 100.0;
    if (!nonclient_scroll_scrollable(hwnd, bar))
        return S_OK;

    info.fMask = SIF_RANGE | SIF_PAGE;
    if (!GetScrollInfo(hwnd, bar, &info) || info.nMax == info.nMin)
        return S_OK;
    page = info.nPage ? info.nPage : 1;
    *out = 100.0 * page / (info.nMax + 1 - info.nMin);
    return S_OK;
}

static struct nonclient_provider *impl_from_IScrollProvider(IScrollProvider *iface)
{
    return CONTAINING_RECORD(iface, struct nonclient_provider, IScrollProvider_iface);
}

static HRESULT WINAPI nonclient_scroll_QueryInterface(IScrollProvider *iface, REFIID iid, void **out)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);

    return nonclient_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, iid, out);
}

static ULONG WINAPI nonclient_scroll_AddRef(IScrollProvider *iface)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);

    return nonclient_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI nonclient_scroll_Release(IScrollProvider *iface)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);

    return nonclient_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT nonclient_scroll_message(HWND hwnd, int bar, int action, int pos, BOOL *changed)
{
    LRESULT result;
    HRESULT hr;

    *changed = FALSE;
    hr = uia_send_message_timeout(hwnd, bar == SB_VERT ? WM_VSCROLL : WM_HSCROLL,
            MAKELONG(action, pos), 0, UIA_DEFAULT_MSG_TIMEOUT, &result);
    if (FAILED(hr))
        return hr;
    *changed = result == 0;
    return S_OK;
}

static BOOL nonclient_scroll_amount(HWND hwnd, enum ScrollAmount amount, int bar, BOOL *changed)
{
    int action;

    if (amount == ScrollAmount_NoAmount)
    {
        *changed = TRUE;
        return TRUE;
    }
    if (!nonclient_scroll_scrollable(hwnd, bar))
        return FALSE;

    if (bar == SB_HORZ)
    {
        switch (amount)
        {
        case ScrollAmount_SmallDecrement: action = SB_LINELEFT; break;
        case ScrollAmount_LargeDecrement: action = SB_PAGELEFT; break;
        case ScrollAmount_SmallIncrement: action = SB_LINERIGHT; break;
        case ScrollAmount_LargeIncrement: action = SB_PAGERIGHT; break;
        default: return FALSE;
        }
    }
    else
    {
        switch (amount)
        {
        case ScrollAmount_SmallDecrement: action = SB_LINEUP; break;
        case ScrollAmount_LargeDecrement: action = SB_PAGEUP; break;
        case ScrollAmount_SmallIncrement: action = SB_LINEDOWN; break;
        case ScrollAmount_LargeIncrement: action = SB_PAGEDOWN; break;
        default: return FALSE;
        }
    }

    if (FAILED(nonclient_scroll_message(hwnd, bar, action, 0, changed)))
        return FALSE;
    return TRUE;
}

static HRESULT WINAPI nonclient_scroll_Scroll(IScrollProvider *iface,
        enum ScrollAmount horizontal_amount, enum ScrollAmount vertical_amount)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);
    BOOL horizontal_changed = FALSE, vertical_changed = FALSE;
    BOOL horizontal_ok, vertical_ok;

    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    horizontal_ok = nonclient_scroll_amount(provider->hwnd, horizontal_amount, SB_HORZ, &horizontal_changed);
    vertical_ok = nonclient_scroll_amount(provider->hwnd, vertical_amount, SB_VERT, &vertical_changed);
    return horizontal_ok && vertical_ok ? S_OK : UIA_E_INVALIDOPERATION;
}

static BOOL nonclient_scroll_set_percent_one(HWND hwnd, double percent, int bar)
{
    SCROLLINFO info = { sizeof(info) };
    int delta, position;

    if (percent == -1.0)
        return TRUE;
    if (!nonclient_scroll_scrollable(hwnd, bar))
        return FALSE;
    if (percent < 0.0 || percent > 100.0)
        return FALSE;

    info.fMask = SIF_ALL;
    if (!GetScrollInfo(hwnd, bar, &info) || info.nMax == info.nMin ||
            info.nPage == (UINT)(info.nMax - info.nMin + 1))
        return FALSE;

    delta = info.nPage > 0 ? (int)info.nPage - 1 : 0;
    position = (int)((((info.nMax - delta) - info.nMin) * percent) / 100.0 + info.nMin + 0.5);
    if (position == info.nPos)
        return TRUE;

    {
        BOOL changed;
        if (FAILED(nonclient_scroll_message(hwnd, bar, SB_THUMBPOSITION, position, &changed)))
            return FALSE;
        return changed;
    }
}

static HRESULT WINAPI nonclient_scroll_SetScrollPercent(IScrollProvider *iface,
        double horizontal_percent, double vertical_percent)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);
    BOOL horizontal_ok, vertical_ok;

    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    if ((horizontal_percent != -1.0 && (horizontal_percent < 0.0 || horizontal_percent > 100.0)) ||
            (vertical_percent != -1.0 && (vertical_percent < 0.0 || vertical_percent > 100.0)))
        return E_INVALIDARG;

    horizontal_ok = nonclient_scroll_set_percent_one(provider->hwnd, horizontal_percent, SB_HORZ);
    vertical_ok = nonclient_scroll_set_percent_one(provider->hwnd, vertical_percent, SB_VERT);
    return horizontal_ok && vertical_ok ? S_OK : UIA_E_INVALIDOPERATION;
}

static HRESULT WINAPI nonclient_scroll_get_HorizontalScrollPercent(IScrollProvider *iface, double *out)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    return nonclient_scroll_get_percent(provider->hwnd, SB_HORZ, out);
}

static HRESULT WINAPI nonclient_scroll_get_VerticalScrollPercent(IScrollProvider *iface, double *out)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    return nonclient_scroll_get_percent(provider->hwnd, SB_VERT, out);
}

static HRESULT WINAPI nonclient_scroll_get_HorizontalViewSize(IScrollProvider *iface, double *out)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    return nonclient_scroll_get_view_size(provider->hwnd, SB_HORZ, out);
}

static HRESULT WINAPI nonclient_scroll_get_VerticalViewSize(IScrollProvider *iface, double *out)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    return nonclient_scroll_get_view_size(provider->hwnd, SB_VERT, out);
}

static HRESULT WINAPI nonclient_scroll_get_HorizontallyScrollable(IScrollProvider *iface, BOOL *out)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    *out = nonclient_scroll_scrollable(provider->hwnd, SB_HORZ);
    return S_OK;
}

static HRESULT WINAPI nonclient_scroll_get_VerticallyScrollable(IScrollProvider *iface, BOOL *out)
{
    struct nonclient_provider *provider = impl_from_IScrollProvider(iface);

    if (!out)
        return E_POINTER;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;
    *out = nonclient_scroll_scrollable(provider->hwnd, SB_VERT);
    return S_OK;
}

static const IScrollProviderVtbl nonclient_scroll_vtbl =
{
    nonclient_scroll_QueryInterface,
    nonclient_scroll_AddRef,
    nonclient_scroll_Release,
    nonclient_scroll_Scroll,
    nonclient_scroll_SetScrollPercent,
    nonclient_scroll_get_HorizontalScrollPercent,
    nonclient_scroll_get_VerticalScrollPercent,
    nonclient_scroll_get_HorizontalViewSize,
    nonclient_scroll_get_VerticalViewSize,
    nonclient_scroll_get_HorizontallyScrollable,
    nonclient_scroll_get_VerticallyScrollable,
};
#endif

static inline struct nonclient_provider *impl_from_nonclient_fragment(IRawElementProviderFragment *iface)
{
    return CONTAINING_RECORD(iface, struct nonclient_provider, IRawElementProviderFragment_iface);
}

static HRESULT WINAPI nonclient_fragment_QueryInterface(IRawElementProviderFragment *iface,
        REFIID riid, void **ppv)
{
    struct nonclient_provider *provider = impl_from_nonclient_fragment(iface);

    return nonclient_provider_QueryInterface(&provider->IRawElementProviderSimple_iface, riid, ppv);
}

static ULONG WINAPI nonclient_fragment_AddRef(IRawElementProviderFragment *iface)
{
    struct nonclient_provider *provider = impl_from_nonclient_fragment(iface);

    return nonclient_provider_AddRef(&provider->IRawElementProviderSimple_iface);
}

static ULONG WINAPI nonclient_fragment_Release(IRawElementProviderFragment *iface)
{
    struct nonclient_provider *provider = impl_from_nonclient_fragment(iface);

    return nonclient_provider_Release(&provider->IRawElementProviderSimple_iface);
}

static HRESULT WINAPI nonclient_fragment_Navigate(IRawElementProviderFragment *iface,
        enum NavigateDirection direction, IRawElementProviderFragment **ret_val)
{
    struct nonclient_provider *provider = impl_from_nonclient_fragment(iface);
    struct nonclient_element_ref ref;
    LONG object_id;
    int start, step;

    TRACE("%p, %d, %p\n", iface, direction, ret_val);

    *ret_val = NULL;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;

    switch (direction)
    {
    case NavigateDirection_FirstChild:
    case NavigateDirection_LastChild:
        step = direction == NavigateDirection_FirstChild ? 1 : -1;
        start = direction == NavigateDirection_FirstChild ? 0 : ARRAY_SIZE(nonclient_root_order) - 1;
        if (!nonclient_root_child(provider->hwnd, start, step, &object_id))
            return S_OK;
        ref.object_id = object_id;
        ref.child_id = CHILDID_SELF;
        return nonclient_provider_from_ref(provider->hwnd, &ref, ret_val);

    case NavigateDirection_Parent:
    case NavigateDirection_NextSibling:
    case NavigateDirection_PreviousSibling:
        return S_OK;

    default:
        return E_INVALIDARG;
    }
}

static HRESULT WINAPI nonclient_fragment_GetRuntimeId(IRawElementProviderFragment *iface,
        SAFEARRAY **ret_val)
{
    *ret_val = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI nonclient_fragment_get_BoundingRectangle(IRawElementProviderFragment *iface,
        struct UiaRect *ret_val)
{
    memset(ret_val, 0, sizeof(*ret_val));
    return S_OK;
}

static HRESULT WINAPI nonclient_fragment_GetEmbeddedFragmentRoots(IRawElementProviderFragment *iface,
        SAFEARRAY **ret_val)
{
    *ret_val = NULL;
    return S_OK;
}

static HRESULT WINAPI nonclient_fragment_SetFocus(IRawElementProviderFragment *iface)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI nonclient_fragment_get_FragmentRoot(IRawElementProviderFragment *iface,
        IRawElementProviderFragmentRoot **ret_val)
{
    *ret_val = NULL;
    return S_OK;
}

static const IRawElementProviderFragmentVtbl nonclient_fragment_vtbl =
{
    nonclient_fragment_QueryInterface,
    nonclient_fragment_AddRef,
    nonclient_fragment_Release,
    nonclient_fragment_Navigate,
    nonclient_fragment_GetRuntimeId,
    nonclient_fragment_get_BoundingRectangle,
    nonclient_fragment_GetEmbeddedFragmentRoots,
    nonclient_fragment_SetFocus,
    nonclient_fragment_get_FragmentRoot,
};

static HRESULT WINAPI nonclient_provider_GetPatternProvider(IRawElementProviderSimple *iface,
        PATTERNID pattern_id, IUnknown **ret_val)
{
    struct nonclient_provider *provider = impl_from_nonclient_provider(iface);
    DWORD style;

    TRACE("%p, %d, %p\n", iface, pattern_id, ret_val);

    *ret_val = NULL;
    if (pattern_id != UIA_WindowPatternId && pattern_id != UIA_TransformPatternId &&
            pattern_id != UIA_ScrollPatternId)
        return S_OK;
    if (!IsWindow(provider->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;

    style = GetWindowLongW(provider->hwnd, GWL_STYLE);
    if (pattern_id == UIA_WindowPatternId && (style & (WS_CAPTION | WS_CHILD)) == WS_CAPTION)
        *ret_val = (IUnknown *)&provider->IWindowProvider_iface;
    else if (pattern_id == UIA_TransformPatternId && ((style & WS_CAPTION) == WS_CAPTION || (style & WS_THICKFRAME)))
        *ret_val = (IUnknown *)&provider->ITransformProvider_iface;
    else if (pattern_id == UIA_ScrollPatternId && nonclient_has_scrollable_style(provider->hwnd))
        *ret_val = (IUnknown *)&provider->IScrollProvider_iface;
    if (*ret_val)
        IUnknown_AddRef(*ret_val);
    return S_OK;
}

static HRESULT WINAPI nonclient_provider_GetPropertyValue(IRawElementProviderSimple *iface,
        PROPERTYID prop_id, VARIANT *ret_val)
{
    struct nonclient_provider *nc_prov = impl_from_nonclient_provider(iface);

    TRACE("%p, %d, %p\n", iface, prop_id, ret_val);

    VariantInit(ret_val);
    if (!IsWindow(nc_prov->hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;

    /* TODO: title bar, menu bar and scroll bar elements of the non-client area */
    if (prop_id == UIA_ProviderDescriptionPropertyId)
    {
        V_VT(ret_val) = VT_BSTR;
        V_BSTR(ret_val) = SysAllocString(L"Wine: Non-Client Proxy");
        if (!V_BSTR(ret_val))
        {
            V_VT(ret_val) = VT_EMPTY;
            return E_OUTOFMEMORY;
        }
    }

    return S_OK;
}

static HRESULT WINAPI nonclient_provider_get_HostRawElementProvider(IRawElementProviderSimple *iface,
        IRawElementProviderSimple **ret_val)
{
    TRACE("%p, %p\n", iface, ret_val);
    *ret_val = NULL;
    return S_OK;
}

static const IRawElementProviderSimpleVtbl nonclient_provider_vtbl = {
    nonclient_provider_QueryInterface,
    nonclient_provider_AddRef,
    nonclient_provider_Release,
    nonclient_provider_get_ProviderOptions,
    nonclient_provider_GetPatternProvider,
    nonclient_provider_GetPropertyValue,
    nonclient_provider_get_HostRawElementProvider,
};

HRESULT create_nonclient_provider(HWND hwnd, IRawElementProviderSimple **elprov)
{
    struct nonclient_provider *nc_prov;

    *elprov = NULL;

    if (!hwnd)
        return E_INVALIDARG;

    if (!IsWindow(hwnd))
        return UIA_E_ELEMENTNOTAVAILABLE;

    if (!(nc_prov = calloc(1, sizeof(*nc_prov))))
        return E_OUTOFMEMORY;

    nc_prov->IRawElementProviderSimple_iface.lpVtbl = &nonclient_provider_vtbl;
    nc_prov->IRawElementProviderFragment_iface.lpVtbl = &nonclient_fragment_vtbl;
    nc_prov->IWindowProvider_iface.lpVtbl = &nonclient_window_vtbl;
    nc_prov->ITransformProvider_iface.lpVtbl = &nonclient_transform_vtbl;
    nc_prov->IScrollProvider_iface.lpVtbl = &nonclient_scroll_vtbl;
    nc_prov->refcount = 1;
    nc_prov->hwnd = hwnd;
    *elprov = &nc_prov->IRawElementProviderSimple_iface;

    return S_OK;
}

#endif
/*
 * UI Automation provider thread functions.
 */
struct uia_provider_thread
{
    struct rb_tree node_map;
    struct list nodes_list;
    HANDLE hthread;
    HWND hwnd;
    LONG ref;
};

static struct uia_provider_thread provider_thread;
static CRITICAL_SECTION provider_thread_cs;
static CRITICAL_SECTION_DEBUG provider_thread_cs_debug =
{
    0, 0, &provider_thread_cs,
    { &provider_thread_cs_debug.ProcessLocksList, &provider_thread_cs_debug.ProcessLocksList },
      0, 0, { (DWORD_PTR)(__FILE__ ": provider_thread_cs") }
};
static CRITICAL_SECTION provider_thread_cs = { &provider_thread_cs_debug, -1, 0, 0, 0, 0 };

struct uia_provider_thread_map_entry
{
    struct rb_entry entry;

    SAFEARRAY *runtime_id;
    struct list nodes_list;
};

static int uia_runtime_id_compare(const void *key, const struct rb_entry *entry)
{
    struct uia_provider_thread_map_entry *prov_entry = RB_ENTRY_VALUE(entry, struct uia_provider_thread_map_entry, entry);
    return uia_compare_safearrays(prov_entry->runtime_id, (SAFEARRAY *)key, UIAutomationType_IntArray);
}

void uia_provider_thread_remove_node(HUIANODE node)
{
    struct uia_node *node_data = impl_from_IWineUiaNode((IWineUiaNode *)node);

    TRACE("Removing node %p\n", node);

    EnterCriticalSection(&provider_thread_cs);

    list_remove(&node_data->prov_thread_list_entry);
    list_init(&node_data->prov_thread_list_entry);
    if (!list_empty(&node_data->node_map_list_entry))
    {
        list_remove(&node_data->node_map_list_entry);
        list_init(&node_data->node_map_list_entry);
        if (list_empty(&node_data->map->nodes_list))
        {
            rb_remove(&provider_thread.node_map, &node_data->map->entry);
            SafeArrayDestroy(node_data->map->runtime_id);
            free(node_data->map);
        }
        node_data->map = NULL;
    }

    LeaveCriticalSection(&provider_thread_cs);
}

static void uia_provider_thread_disconnect_node(SAFEARRAY *sa)
{
    struct rb_entry *rb_entry;

    EnterCriticalSection(&provider_thread_cs);

    /* Provider thread hasn't been started, no nodes to disconnect. */
    if (!provider_thread.ref)
        goto exit;

    rb_entry = rb_get(&provider_thread.node_map, sa);
    if (rb_entry)
    {
        struct uia_provider_thread_map_entry *prov_map;
        struct list *cursor, *cursor2;
        struct uia_node *node_data;

        prov_map = RB_ENTRY_VALUE(rb_entry, struct uia_provider_thread_map_entry, entry);
        LIST_FOR_EACH_SAFE(cursor, cursor2, &prov_map->nodes_list)
        {
            node_data = LIST_ENTRY(cursor, struct uia_node, node_map_list_entry);

            list_remove(cursor);
            list_remove(&node_data->prov_thread_list_entry);
            list_init(&node_data->prov_thread_list_entry);
            list_init(&node_data->node_map_list_entry);
            node_data->map = NULL;

            IWineUiaNode_disconnect(&node_data->IWineUiaNode_iface);
        }

        rb_remove(&provider_thread.node_map, &prov_map->entry);
        SafeArrayDestroy(prov_map->runtime_id);
        free(prov_map);
    }

exit:
    LeaveCriticalSection(&provider_thread_cs);
}

static HRESULT uia_provider_thread_add_node(HUIANODE node, SAFEARRAY *rt_id)
{
    struct uia_node *node_data = impl_from_IWineUiaNode((IWineUiaNode *)node);
    int prov_type = get_node_provider_type_at_idx(node_data, 0);
    struct uia_provider *prov_data;
    HRESULT hr = S_OK;

    prov_data = impl_from_IWineUiaProvider(node_data->prov[prov_type]);
    node_data->nested_node = prov_data->return_nested_node = prov_data->refuse_hwnd_node_providers = TRUE;

    TRACE("Adding node %p\n", node);

    EnterCriticalSection(&provider_thread_cs);
    list_add_tail(&provider_thread.nodes_list, &node_data->prov_thread_list_entry);

    /* If we have a runtime ID, create an entry in the rb tree. */
    if (rt_id)
    {
        struct uia_provider_thread_map_entry *prov_map;
        struct rb_entry *rb_entry;

        if ((rb_entry = rb_get(&provider_thread.node_map, rt_id)))
            prov_map = RB_ENTRY_VALUE(rb_entry, struct uia_provider_thread_map_entry, entry);
        else
        {
            prov_map = calloc(1, sizeof(*prov_map));
            if (!prov_map)
            {
                hr = E_OUTOFMEMORY;
                goto exit;
            }

            hr = SafeArrayCopy(rt_id, &prov_map->runtime_id);
            if (FAILED(hr))
            {
                free(prov_map);
                goto exit;
            }
            list_init(&prov_map->nodes_list);
            rb_put(&provider_thread.node_map, prov_map->runtime_id, &prov_map->entry);
        }

        list_add_tail(&prov_map->nodes_list, &node_data->node_map_list_entry);
        node_data->map = prov_map;
    }

exit:
    LeaveCriticalSection(&provider_thread_cs);

    return hr;
}

#define WM_GET_OBJECT_UIA_NODE (WM_USER + 1)
#define WM_UIA_PROVIDER_THREAD_STOP (WM_USER + 2)
#define WM_UIA_SERVER_THREAD_REGISTER_NODE (WM_USER + 3)

static INIT_ONCE server_thread_once = INIT_ONCE_STATIC_INIT;
static HWND server_thread_hwnd;

struct uia_server_thread_start
{
    HANDLE ready_event;
    HWND hwnd;
};

static LRESULT CALLBACK uia_server_thread_msg_proc(HWND hwnd, UINT msg, WPARAM wparam,
        LPARAM lparam)
{
    if (msg == WM_UIA_SERVER_THREAD_REGISTER_NODE)
        return uia_node_register_server_providers((HUIANODE)lparam);

    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static DWORD WINAPI uia_server_thread_proc(void *arg)
{
    struct uia_server_thread_start *start = arg;
    HRESULT hr;
    HWND hwnd;
    MSG msg;

    hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (FAILED(hr))
    {
        WARN("CoInitializeEx failed with hr %#lx\n", hr);
        FreeLibraryAndExitThread(huia_module, 1);
    }

    hwnd = CreateWindowW(L"Message", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    if (!hwnd)
    {
        WARN("CreateWindow failed: %ld\n", GetLastError());
        CoUninitialize();
        FreeLibraryAndExitThread(huia_module, 1);
    }

    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)uia_server_thread_msg_proc);
    start->hwnd = hwnd;
    SetEvent(start->ready_event);
    while (GetMessageW(&msg, NULL, 0, 0))
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    DestroyWindow(hwnd);
    CoUninitialize();
    FreeLibraryAndExitThread(huia_module, 0);
}

static BOOL CALLBACK uia_start_server_thread(INIT_ONCE *once, void *param, void **ctx)
{
    struct uia_server_thread_start start = { 0 };
    HANDLE events[2];
    HMODULE hmodule;
    HANDLE hthread;
    DWORD wait_obj;

    start.ready_event = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!start.ready_event)
        return FALSE;

    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (const WCHAR *)uia_start_server_thread, &hmodule);
    hthread = CreateThread(NULL, 0, uia_server_thread_proc, &start, 0, NULL);
    if (!hthread)
    {
        FreeLibrary(hmodule);
        CloseHandle(start.ready_event);
        return FALSE;
    }

    events[0] = start.ready_event;
    events[1] = hthread;
    wait_obj = WaitForMultipleObjects(2, events, FALSE, INFINITE);
    CloseHandle(start.ready_event);
    CloseHandle(hthread);
    if (wait_obj != WAIT_OBJECT_0)
    {
        WARN("Failed to start the provider call thread\n");
        return FALSE;
    }

    assert(start.hwnd);
    server_thread_hwnd = start.hwnd;
    return TRUE;
}

static HRESULT uia_register_server_node(HUIANODE node)
{
    if (!InitOnceExecuteOnce(&server_thread_once, uia_start_server_thread, NULL, NULL))
        return E_FAIL;

    assert(server_thread_hwnd);
    return (HRESULT)SendMessageW(server_thread_hwnd, WM_UIA_SERVER_THREAD_REGISTER_NODE, 0, (LPARAM)node);
}

static LRESULT CALLBACK uia_provider_thread_msg_proc(HWND hwnd, UINT msg, WPARAM wparam,
        LPARAM lparam)
{
    switch (msg)
    {
    case WM_GET_OBJECT_UIA_NODE:
    {
        SAFEARRAY *rt_id = (SAFEARRAY *)wparam;
        HUIANODE node = (HUIANODE)lparam;
        LRESULT lr;
        HRESULT hr;

        hr = uia_register_server_node(node);
        if (FAILED(hr))
        {
            WARN("Failed to register the providers of node %p with hr %#lx\n", node, hr);
            return 0;
        }

        if (FAILED(uia_provider_thread_add_node(node, rt_id)))
        {
            WARN("Failed to add node %p to provider thread list.\n", node);
            return 0;
        }

        /*
         * LresultFromObject returns an index into the global atom string table,
         * which has a valid range of 0xc000-0xffff.
         */
        lr = LresultFromObject(&IID_IWineUiaNode, 0, (IUnknown *)node);
        if ((lr > 0xffff) || (lr < 0xc000))
        {
            WARN("Got invalid lresult %Ix\n", lr);
            lr = 0;
        }

        return lr;
    }

    default:
        break;
    }

    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

static DWORD WINAPI uia_provider_thread_proc(void *arg)
{
    HANDLE initialized_event = arg;
    HWND hwnd;
    MSG msg;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hwnd = CreateWindowW(L"Message", NULL, 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    if (!hwnd)
    {
        WARN("CreateWindow failed: %ld\n", GetLastError());
        CoUninitialize();
        FreeLibraryAndExitThread(huia_module, 1);
    }

    SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)uia_provider_thread_msg_proc);
    provider_thread.hwnd = hwnd;

    /* Initialization complete, thread can now process window messages. */
    SetEvent(initialized_event);
    TRACE("Provider thread started.\n");
    while (GetMessageW(&msg, NULL, 0, 0))
    {
        if (msg.message == WM_UIA_PROVIDER_THREAD_STOP)
            break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    TRACE("Shutting down UI Automation provider thread.\n");

    DestroyWindow(hwnd);
    CoUninitialize();
    FreeLibraryAndExitThread(huia_module, 0);
}

static BOOL uia_start_provider_thread(void)
{
    BOOL started = TRUE;

    EnterCriticalSection(&provider_thread_cs);
    if (++provider_thread.ref == 1)
    {
        HANDLE ready_event;
        HANDLE events[2];
        HMODULE hmodule;
        DWORD wait_obj;

        /* Increment DLL reference count. */
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                (const WCHAR *)uia_start_provider_thread, &hmodule);

        list_init(&provider_thread.nodes_list);
        rb_init(&provider_thread.node_map, uia_runtime_id_compare);
        events[0] = ready_event = CreateEventW(NULL, FALSE, FALSE, NULL);
        if (!(provider_thread.hthread = CreateThread(NULL, 0, uia_provider_thread_proc,
                ready_event, 0, NULL)))
        {
            FreeLibrary(hmodule);
            started = FALSE;
            goto exit;
        }

        events[1] = provider_thread.hthread;
        wait_obj = WaitForMultipleObjects(2, events, FALSE, INFINITE);
        if (wait_obj != WAIT_OBJECT_0)
        {
            CloseHandle(provider_thread.hthread);
            started = FALSE;
        }

exit:
        CloseHandle(ready_event);
        if (!started)
        {
            WARN("Failed to start provider thread\n");
            memset(&provider_thread, 0, sizeof(provider_thread));
        }
    }

    LeaveCriticalSection(&provider_thread_cs);
    return started;
}

void uia_stop_provider_thread(void)
{
    EnterCriticalSection(&provider_thread_cs);
    if (!--provider_thread.ref)
    {
        PostMessageW(provider_thread.hwnd, WM_UIA_PROVIDER_THREAD_STOP, 0, 0);
        CloseHandle(provider_thread.hthread);
        if (!list_empty(&provider_thread.nodes_list))
            ERR("Provider thread shutdown with nodes still in the list\n");
        memset(&provider_thread, 0, sizeof(provider_thread));
    }
    LeaveCriticalSection(&provider_thread_cs);
}

/*
 * Pass our IWineUiaNode interface to the provider thread for marshaling. UI
 * Automation has to work regardless of whether or not COM is initialized on
 * the thread calling UiaReturnRawElementProvider.
 */
LRESULT uia_lresult_from_node(HUIANODE huianode)
{
    SAFEARRAY *rt_id;
    LRESULT lr = 0;
    HRESULT hr;

    hr = UiaGetRuntimeId(huianode, &rt_id);
    if (SUCCEEDED(hr) && uia_start_provider_thread())
        lr = SendMessageW(provider_thread.hwnd, WM_GET_OBJECT_UIA_NODE, (WPARAM)rt_id, (LPARAM)huianode);

    if (FAILED(hr))
        WARN("UiaGetRuntimeId failed with hr %#lx\n", hr);

    /*
     * LresultFromObject increases refcnt by 1. If LresultFromObject
     * failed or wasn't called, this is expected to release the node.
     */
    UiaNodeRelease(huianode);
    SafeArrayDestroy(rt_id);
    return lr;
}

/***********************************************************************
 *          UiaReturnRawElementProvider (uiautomationcore.@)
 */
LRESULT WINAPI UiaReturnRawElementProvider(HWND hwnd, WPARAM wparam,
        LPARAM lparam, IRawElementProviderSimple *elprov)
{
    HUIANODE node;
    HRESULT hr;

    TRACE("(%p, %Ix, %#Ix, %p)\n", hwnd, wparam, lparam, elprov);

    if (!wparam && !lparam && !elprov)
    {
        FIXME("UIA-to-MSAA bridge not implemented, no provider map to free.\n");
        return 0;
    }

    if (lparam != UiaRootObjectId)
    {
        FIXME("Unsupported object id %Id, ignoring.\n", lparam);
        return 0;
    }

    hr = create_uia_node_from_elprov(elprov, &node, FALSE, 0);
    if (FAILED(hr))
    {
        WARN("Failed to create HUIANODE with hr %#lx\n", hr);
        return 0;
    }

    return uia_lresult_from_node(node);
}

/***********************************************************************
 *          UiaDisconnectProvider (uiautomationcore.@)
 */
HRESULT WINAPI UiaDisconnectProvider(IRawElementProviderSimple *elprov)
{
    SAFEARRAY *sa;
    HUIANODE node;
    HRESULT hr;

    TRACE("(%p)\n", elprov);

    hr = create_uia_node_from_elprov(elprov, &node, FALSE, 0);
    if (FAILED(hr))
        return hr;

    hr = UiaGetRuntimeId(node, &sa);
    UiaNodeRelease(node);
    if (FAILED(hr))
        return hr;

    if (!sa)
        return E_INVALIDARG;

    uia_provider_thread_disconnect_node(sa);

    SafeArrayDestroy(sa);

    return S_OK;
}

HRESULT WINAPI UiaDisconnectAllProviders(void)
{
    FIXME("stub\n");

    return S_OK;
}
