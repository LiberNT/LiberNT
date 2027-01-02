/*
 * Copyright 2014 Piotr Caban for CodeWeavers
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

#define COBJMACROS

#include <assert.h>
#include "oleacc_private.h"
#include "resource.h"
#include "commctrl.h"
#include <richedit.h>
#include <libernt/undocuser.h>

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oleacc);

typedef struct win_class_vtbl win_class_vtbl;
typedef struct {
    IAccessible IAccessible_iface;
    IOleWindow IOleWindow_iface;
    IEnumVARIANT IEnumVARIANT_iface;
    IServiceProvider IServiceProvider_iface;
#ifdef __LIBERNT__
    IAccIdentity IAccIdentity_iface;
#endif

    LONG ref;

    HWND hwnd;
    HWND enum_pos;
    LONG enum_simple_pos;
    BOOL split_child_enumerated;
    INT role;

    const win_class_vtbl *vtbl;
} Client;

struct win_class_vtbl {
    INT role;
    void (*init)(Client*);
    HRESULT (*get_state)(Client*, VARIANT, VARIANT*);
    HRESULT (*get_name)(Client*, VARIANT, BSTR*);
    HRESULT (*get_kbd_shortcut)(Client*, VARIANT, BSTR*);
    HRESULT (*get_value)(Client*, VARIANT, BSTR*);
    HRESULT (*put_value)(Client*, VARIANT, BSTR);
    INT (*get_role)(Client *, VARIANT);
    HRESULT (*get_default_action)(Client *, VARIANT, BSTR *);
    HRESULT (*do_default_action)(Client *, VARIANT);
    HRESULT (*get_child_count)(Client *, LONG *);
    HRESULT (*get_child)(Client *, LONG, IDispatch **);
    HRESULT (*get_acc_selection)(Client *, VARIANT *);
    HRESULT (*acc_select)(Client *, LONG, LONG);
    HRESULT (*get_location)(Client *, LONG, RECT *);
};

#define SPLIT_BUTTON_DROPDOWN_ID 1

static const win_class_vtbl button_proxy_vtbl;

static HRESULT create_client_accessible(HWND, const win_class_vtbl *, const IID *, void **);

static BOOL client_has_split_child(const Client *client)
{
    LONG style;

    if (client->vtbl != &button_proxy_vtbl)
        return FALSE;

    style = GetWindowLongW(client->hwnd, GWL_STYLE) & BS_TYPEMASK;
    return style == BS_SPLITBUTTON || style == BS_DEFSPLITBUTTON;
}

static BOOL client_is_split_child(const Client *client, const VARIANT *id)
{
    return V_VT(id) == VT_I4 && V_I4(id) == SPLIT_BUTTON_DROPDOWN_ID && client_has_split_child(client);
}

static BOOL client_get_split_info(const Client *client, BUTTON_SPLITINFO *info)
{
    DWORD process_id;

    return GetWindowThreadProcessId(client->hwnd, &process_id) && process_id == GetCurrentProcessId() &&
            SendMessageW(client->hwnd, BCM_GETSPLITINFO, 0, (LPARAM)info);
}

HRESULT win32_error_hresult(void)
{
    DWORD error = GetLastError();
    return error ? HRESULT_FROM_WIN32(error) : E_FAIL;
}

struct remote_memory
{
    HANDLE process;
    void *address;
    SIZE_T size;
};

static void remote_memory_close(struct remote_memory *memory)
{
    if (memory->address)
        VirtualFreeEx(memory->process, memory->address, 0, MEM_RELEASE);
    if (memory->process)
        CloseHandle(memory->process);
    memset(memory, 0, sizeof(*memory));
}

static HRESULT remote_memory_open(HWND hwnd, SIZE_T size, struct remote_memory *memory)
{
    DWORD process_id;

    memset(memory, 0, sizeof(*memory));
    if (!size || !GetWindowThreadProcessId(hwnd, &process_id))
        return E_INVALIDARG;
    memory->process = OpenProcess(PROCESS_VM_OPERATION | PROCESS_VM_READ | PROCESS_VM_WRITE,
            FALSE, process_id);
    if (!memory->process)
        return win32_error_hresult();
    memory->address = VirtualAllocEx(memory->process, NULL, size, MEM_COMMIT | MEM_RESERVE,
            PAGE_READWRITE);
    if (!memory->address)
    {
        HRESULT hr = HRESULT_FROM_WIN32(GetLastError());
        remote_memory_close(memory);
        return hr;
    }
    memory->size = size;
    return S_OK;
}

static HRESULT remote_memory_write(struct remote_memory *memory, const void *data, SIZE_T size)
{
    SIZE_T written;

    if (size > memory->size)
        return E_INVALIDARG;
    if (!WriteProcessMemory(memory->process, memory->address, data, size, &written) || written != size)
        return win32_error_hresult();
    return S_OK;
}

static HRESULT remote_memory_read_at(struct remote_memory *memory, SIZE_T offset,
        void *data, SIZE_T size)
{
    SIZE_T read;

    if (offset > memory->size || size > memory->size - offset)
        return E_INVALIDARG;
    if (!ReadProcessMemory(memory->process, (BYTE *)memory->address + offset, data, size, &read) ||
            read != size)
        return win32_error_hresult();
    return S_OK;
}

static HRESULT remote_memory_send(struct remote_memory *memory, HWND hwnd, UINT message,
        WPARAM wparam, LRESULT *result)
{
    DWORD_PTR send_result = 0;

    if (!SendMessageTimeoutW(hwnd, message, wparam, (LPARAM)memory->address,
            SMTO_ABORTIFHUNG, 5000, &send_result))
        return win32_error_hresult();
    *result = (LRESULT)send_result;
    return S_OK;
}

HRESULT send_struct_message(HWND hwnd, UINT message, WPARAM wparam, void *data,
        SIZE_T size, BOOL read_back, LRESULT *result)
{
    struct remote_memory memory;
    DWORD process_id;
    HRESULT hr;

    if ((GetWindowThreadProcessId(hwnd, &process_id) && process_id == GetCurrentProcessId()) ||
            message == LB_GETSELITEMS)
    {
        DWORD_PTR send_result = 0;

        if (!SendMessageTimeoutW(hwnd, message, wparam, (LPARAM)data,
                SMTO_ABORTIFHUNG, 5000, &send_result))
            return win32_error_hresult();
        *result = (LRESULT)send_result;
        return S_OK;
    }

    hr = remote_memory_open(hwnd, size, &memory);
    if (FAILED(hr))
        return hr;
    hr = remote_memory_write(&memory, data, size);
    if (SUCCEEDED(hr))
        hr = remote_memory_send(&memory, hwnd, message, wparam, result);
    if (SUCCEEDED(hr) && read_back)
        hr = remote_memory_read_at(&memory, 0, data, size);
    remote_memory_close(&memory);
    return hr;
}

HRESULT send_text_in_struct_message(HWND hwnd, UINT message, WPARAM wparam, void *data,
        SIZE_T struct_size, SIZE_T text_pointer_offset, WCHAR *text, SIZE_T chars, LRESULT *result)
{
    struct remote_memory memory;
    BYTE *local;
    HRESULT hr;
    SIZE_T total = struct_size + chars * sizeof(*text);
    void *remote_text;

    if (text_pointer_offset + sizeof(void *) > struct_size)
        return E_INVALIDARG;
    local = calloc(1, total);
    if (!local)
        return E_OUTOFMEMORY;
    memcpy(local, data, struct_size);
    hr = remote_memory_open(hwnd, total, &memory);
    if (SUCCEEDED(hr))
    {
        remote_text = (BYTE *)memory.address + struct_size;
        memcpy(local + text_pointer_offset, &remote_text, sizeof(remote_text));
        hr = remote_memory_write(&memory, local, total);
    }
    if (SUCCEEDED(hr))
        hr = remote_memory_send(&memory, hwnd, message, wparam, result);
    if (SUCCEEDED(hr))
        hr = remote_memory_read_at(&memory, struct_size, text, chars * sizeof(*text));
    if (SUCCEEDED(hr))
        hr = remote_memory_read_at(&memory, 0, data, struct_size);
    remote_memory_close(&memory);
    free(local);
    return hr;
}

static BOOL client_get_split_child_rect(const Client *client, RECT *rect)
{
    BUTTON_SPLITINFO info = {BCSIF_SIZE};
    HWND hwnd = client->hwnd;

    if (!client_get_split_info(client, &info) || info.size.cx <= 0 || !GetClientRect(hwnd, rect))
        return FALSE;

    MapWindowPoints(hwnd, NULL, (POINT *)rect, 2);
    rect->left = rect->right - min(info.size.cx, rect->right - rect->left);
    return TRUE;
}

static HRESULT win_get_name(HWND hwnd, BSTR *name)
{
    WCHAR buf[1024];
    UINT i, len;

    len = SendMessageW(hwnd, WM_GETTEXT, ARRAY_SIZE(buf), (LPARAM)buf);
    if(!len)
        return S_FALSE;

    for(i=0; i<len; i++) {
        if(buf[i] == '&') {
            len--;
            memmove(buf+i, buf+i+1, (len-i)*sizeof(WCHAR));
            break;
        }
    }

    *name = SysAllocStringLen(buf, len);
    return *name ? S_OK : E_OUTOFMEMORY;
}

#ifdef __LIBERNT__
static HRESULT win_get_value(HWND hwnd, BSTR *value)
{
    WCHAR buf[1024];
    UINT len;

    len = SendMessageW(hwnd, WM_GETTEXT, ARRAY_SIZE(buf), (LPARAM)buf);
    if (!len)
        return S_FALSE;
    *value = SysAllocStringLen(buf, len);
    return *value ? S_OK : E_OUTOFMEMORY;
}
#endif

static HRESULT win_get_kbd_shortcut(HWND hwnd, BSTR *shortcut)
{
    WCHAR buf[1024];
    UINT i, len;

    len = SendMessageW(hwnd, WM_GETTEXT, ARRAY_SIZE(buf), (LPARAM)buf);
    if(!len)
        return S_FALSE;

    for(i=0; i<len; i++) {
        if(buf[i] == '&')
            break;
    }
    if(i+1 >= len)
        return S_FALSE;

    *shortcut = SysAllocString(L"Alt+!");
    if(!*shortcut)
        return E_OUTOFMEMORY;
    (*shortcut)[4] = buf[i+1];
    return S_OK;
}

static inline Client* impl_from_Client(IAccessible *iface)
{
    return CONTAINING_RECORD(iface, Client, IAccessible_iface);
}

static HRESULT WINAPI Client_QueryInterface(IAccessible *iface, REFIID riid, void **ppv)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_guid(riid), ppv);

    if(IsEqualIID(riid, &IID_IAccessible) ||
            IsEqualIID(riid, &IID_IDispatch) ||
            IsEqualIID(riid, &IID_IUnknown)) {
        *ppv = iface;
    }else if(IsEqualIID(riid, &IID_IOleWindow)) {
        *ppv = &This->IOleWindow_iface;
    }else if(IsEqualIID(riid, &IID_IEnumVARIANT)) {
        *ppv = &This->IEnumVARIANT_iface;
    }else if(IsEqualIID(riid, &IID_IServiceProvider)) {
        *ppv = &This->IServiceProvider_iface;
#ifdef __LIBERNT__
    }else if(IsEqualIID(riid, &IID_IAccIdentity)) {
        *ppv = &This->IAccIdentity_iface;
#endif
    }else {
        WARN("no interface: %s\n", debugstr_guid(riid));
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    IAccessible_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI Client_AddRef(IAccessible *iface)
{
    Client *This = impl_from_Client(iface);
    ULONG ref = InterlockedIncrement(&This->ref);

    TRACE("(%p) ref = %lu\n", This, ref);
    return ref;
}

static ULONG WINAPI Client_Release(IAccessible *iface)
{
    Client *This = impl_from_Client(iface);
    ULONG ref = InterlockedDecrement(&This->ref);

    TRACE("(%p) ref = %lu\n", This, ref);

    if(!ref)
        free(This);
    return ref;
}

static HRESULT WINAPI Client_GetTypeInfoCount(IAccessible *iface, UINT *pctinfo)
{
    Client *This = impl_from_Client(iface);
    FIXME("(%p)->(%p)\n", This, pctinfo);
    return E_NOTIMPL;
}

static HRESULT WINAPI Client_GetTypeInfo(IAccessible *iface,
        UINT iTInfo, LCID lcid, ITypeInfo **ppTInfo)
{
    Client *This = impl_from_Client(iface);
    FIXME("(%p)->(%u %lx %p)\n", This, iTInfo, lcid, ppTInfo);
    return E_NOTIMPL;
}

static HRESULT WINAPI Client_GetIDsOfNames(IAccessible *iface, REFIID riid,
        LPOLESTR *rgszNames, UINT cNames, LCID lcid, DISPID *rgDispId)
{
    Client *This = impl_from_Client(iface);
    FIXME("(%p)->(%s %p %u %lx %p)\n", This, debugstr_guid(riid),
            rgszNames, cNames, lcid, rgDispId);
    return E_NOTIMPL;
}

static HRESULT WINAPI Client_Invoke(IAccessible *iface, DISPID dispIdMember,
        REFIID riid, LCID lcid, WORD wFlags, DISPPARAMS *pDispParams,
        VARIANT *pVarResult, EXCEPINFO *pExcepInfo, UINT *puArgErr)
{
    Client *This = impl_from_Client(iface);
    FIXME("(%p)->(%lx %s %lx %x %p %p %p %p)\n", This, dispIdMember, debugstr_guid(riid),
            lcid, wFlags, pDispParams, pVarResult, pExcepInfo, puArgErr);
    return E_NOTIMPL;
}

static HRESULT WINAPI Client_get_accParent(IAccessible *iface, IDispatch **ppdispParent)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%p)\n", This, ppdispParent);

    return AccessibleObjectFromWindow(This->hwnd, OBJID_WINDOW,
            &IID_IDispatch, (void**)ppdispParent);
}

static HRESULT WINAPI Client_get_accChildCount(IAccessible *iface, LONG *pcountChildren)
{
    Client *This = impl_from_Client(iface);
    HWND cur;

    TRACE("(%p)->(%p)\n", This, pcountChildren);

    if (client_has_split_child(This))
    {
        *pcountChildren = 1;
        return S_OK;
    }
    if (This->vtbl && This->vtbl->get_child_count)
        return This->vtbl->get_child_count(This, pcountChildren);

    *pcountChildren = 0;
    for(cur = GetWindow(This->hwnd, GW_CHILD); cur; cur = GetWindow(cur, GW_HWNDNEXT))
        (*pcountChildren)++;

    return S_OK;
}

static HRESULT WINAPI Client_get_accChild(IAccessible *iface,
        VARIANT varChildID, IDispatch **ppdispChild)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varChildID), ppdispChild);

    *ppdispChild = NULL;
    if (client_is_split_child(This, &varChildID))
        return S_FALSE;
    if (This->vtbl && This->vtbl->get_child)
    {
        LONG child_id = convert_child_id(&varChildID);

        if (child_id != CHILDID_SELF)
            return This->vtbl->get_child(This, child_id, ppdispChild);
    }
    return E_INVALIDARG;
}

static HRESULT WINAPI Client_get_accName(IAccessible *iface, VARIANT id, BSTR *name)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&id), name);

    *name = NULL;
    if (client_is_split_child(This, &id))
        return S_FALSE;
    if(This->vtbl && This->vtbl->get_name)
        return This->vtbl->get_name(This, id, name);

    if(convert_child_id(&id) != CHILDID_SELF || !IsWindow(This->hwnd))
        return E_INVALIDARG;

    return win_get_name(This->hwnd, name);
}

static HRESULT WINAPI Client_get_accValue(IAccessible *iface, VARIANT id, BSTR *value)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&id), value);

    *value = NULL;
    if (client_is_split_child(This, &id))
        return S_FALSE;
    if(This->vtbl && This->vtbl->get_value)
        return This->vtbl->get_value(This, id, value);

    if(convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT WINAPI Client_get_accDescription(IAccessible *iface,
        VARIANT varID, BSTR *pszDescription)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pszDescription);

    *pszDescription = NULL;
    if (client_is_split_child(This, &varID))
        return S_FALSE;
    if(convert_child_id(&varID) != CHILDID_SELF)
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT WINAPI Client_get_accRole(IAccessible *iface, VARIANT varID, VARIANT *pvarRole)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pvarRole);

    if (client_is_split_child(This, &varID))
    {
        V_VT(pvarRole) = VT_I4;
        V_I4(pvarRole) = ROLE_SYSTEM_BUTTONDROPDOWN;
        return S_OK;
    }

    if(convert_child_id(&varID) != CHILDID_SELF) {
        if (!This->vtbl || !This->vtbl->get_role || !This->vtbl->get_child)
        {
            V_VT(pvarRole) = VT_EMPTY;
            return E_INVALIDARG;
        }
        else
        {
            IDispatch *dispatch = NULL;
            HRESULT child_hr = This->vtbl->get_child(This, convert_child_id(&varID), &dispatch);

            if (dispatch)
                IDispatch_Release(dispatch);
            if (FAILED(child_hr))
            {
                V_VT(pvarRole) = VT_EMPTY;
                return child_hr;
            }
        }
    }

    V_VT(pvarRole) = VT_I4;
    V_I4(pvarRole) = This->vtbl && This->vtbl->get_role ? This->vtbl->get_role(This, varID) : This->role;
    return S_OK;
}

static HRESULT client_get_state(Client *client, VARIANT id, VARIANT *state)
{
    GUITHREADINFO info;
    LONG style;

    if(convert_child_id(&id) != CHILDID_SELF) {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = 0;

    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if(style & WS_DISABLED)
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    else if(IsWindow(client->hwnd))
        V_I4(state) |= STATE_SYSTEM_FOCUSABLE;

    info.cbSize = sizeof(info);
    if(GetGUIThreadInfo(0, &info) && info.hwndFocus == client->hwnd)
        V_I4(state) |= STATE_SYSTEM_FOCUSED;
    if(!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT WINAPI Client_get_accState(IAccessible *iface, VARIANT id, VARIANT *state)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&id), state);

    if (client_is_split_child(This, &id))
    {
        V_VT(state) = VT_I4;
        V_I4(state) = 0;
        return S_OK;
    }

    if(This->vtbl && This->vtbl->get_state)
        return This->vtbl->get_state(This, id, state);
    return client_get_state(This, id, state);
}

static HRESULT WINAPI Client_get_accHelp(IAccessible *iface, VARIANT varID, BSTR *pszHelp)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pszHelp);

    *pszHelp = NULL;
    if (client_is_split_child(This, &varID))
        return S_FALSE;
    if(convert_child_id(&varID) != CHILDID_SELF)
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT WINAPI Client_get_accHelpTopic(IAccessible *iface,
        BSTR *pszHelpFile, VARIANT varID, LONG *pidTopic)
{
    Client *This = impl_from_Client(iface);
    FIXME("(%p)->(%p %s %p)\n", This, pszHelpFile, debugstr_variant(&varID), pidTopic);
    return E_NOTIMPL;
}

static HRESULT WINAPI Client_get_accKeyboardShortcut(IAccessible *iface,
        VARIANT id, BSTR *shortcut)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&id), shortcut);

    *shortcut = NULL;
    if (client_is_split_child(This, &id))
        return S_FALSE;
    if(This->vtbl && This->vtbl->get_kbd_shortcut)
        return This->vtbl->get_kbd_shortcut(This, id, shortcut);

    if(convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;

    return win_get_kbd_shortcut(This->hwnd, shortcut);
}

static HRESULT WINAPI Client_get_accFocus(IAccessible *iface, VARIANT *focus)
{
    Client *This = impl_from_Client(iface);
    GUITHREADINFO info;

    TRACE("(%p)->(%p)\n", This, focus);

    V_VT(focus) = VT_EMPTY;
    info.cbSize = sizeof(info);
    if(GetGUIThreadInfo(0, &info) && info.hwndFocus) {
        if(info.hwndFocus == This->hwnd) {
            V_VT(focus) = VT_I4;
            V_I4(focus) = CHILDID_SELF;
        }
        else if(IsChild(This->hwnd, info.hwndFocus)) {
            IDispatch *disp;
            HRESULT hr;

            hr = AccessibleObjectFromWindow(info.hwndFocus, OBJID_WINDOW,
                    &IID_IDispatch, (void**)&disp);
            if(FAILED(hr))
                return hr;
            if(!disp)
                return E_FAIL;

            V_VT(focus) = VT_DISPATCH;
            V_DISPATCH(focus) = disp;
        }
    }

    return S_OK;
}

static HRESULT WINAPI Client_get_accSelection(IAccessible *iface, VARIANT *pvarID)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%p)\n", This, pvarID);

    if (This->vtbl && This->vtbl->get_acc_selection)
        return This->vtbl->get_acc_selection(This, pvarID);
    V_VT(pvarID) = VT_EMPTY;
    return S_OK;
}

static HRESULT WINAPI Client_get_accDefaultAction(IAccessible *iface,
        VARIANT varID, BSTR *pszDefaultAction)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pszDefaultAction);

    *pszDefaultAction = NULL;
#ifdef __LIBERNT__
    if (client_is_split_child(This, &varID))
        return acc_load_string(IDS_ACTION_OPEN, pszDefaultAction);
#endif
    if (This->vtbl && This->vtbl->get_default_action)
        return This->vtbl->get_default_action(This, varID, pszDefaultAction);
    if(convert_child_id(&varID) != CHILDID_SELF)
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT WINAPI Client_accSelect(IAccessible *iface, LONG flagsSelect, VARIANT varID)
{
    Client *This = impl_from_Client(iface);
    LONG child_id;

    TRACE("(%p)->(%lx %s)\n", This, flagsSelect, debugstr_variant(&varID));

    child_id = convert_child_id(&varID);
    if (This->vtbl && This->vtbl->acc_select && child_id != CHILDID_SELF)
        return This->vtbl->acc_select(This, child_id, flagsSelect);
    return E_NOTIMPL;
}

static HRESULT WINAPI Client_accLocation(IAccessible *iface, LONG *pxLeft,
        LONG *pyTop, LONG *pcxWidth, LONG *pcyHeight, VARIANT varID)
{
    Client *This = impl_from_Client(iface);
    RECT rect;
    POINT pt;

    TRACE("(%p)->(%p %p %p %p %s)\n", This, pxLeft, pyTop,
            pcxWidth, pcyHeight, debugstr_variant(&varID));

    *pxLeft = *pyTop = *pcxWidth = *pcyHeight = 0;
    if (client_is_split_child(This, &varID))
    {
        if (!client_get_split_child_rect(This, &rect))
            return E_FAIL;
        *pxLeft = rect.left;
        *pyTop = rect.top;
        *pcxWidth = rect.right - rect.left;
        *pcyHeight = rect.bottom - rect.top;
        return S_OK;
    }
    if (This->vtbl && This->vtbl->get_location)
    {
        LONG child_id = convert_child_id(&varID);
        HRESULT hr = This->vtbl->get_location(This, child_id, &rect);

        if (SUCCEEDED(hr))
        {
            *pxLeft = rect.left;
            *pyTop = rect.top;
            *pcxWidth = rect.right - rect.left;
            *pcyHeight = rect.bottom - rect.top;
            return S_OK;
        }
        if (child_id != CHILDID_SELF || hr != E_INVALIDARG)
            return hr;
    }
    if(convert_child_id(&varID) != CHILDID_SELF)
        return E_INVALIDARG;

    if(!GetClientRect(This->hwnd, &rect))
        return S_OK;

    pt.x = rect.left;
    pt.y = rect.top;
    MapWindowPoints(This->hwnd, NULL, &pt, 1);
    *pxLeft = pt.x;
    *pyTop = pt.y;

    pt.x = rect.right;
    pt.y = rect.bottom;
    MapWindowPoints(This->hwnd, NULL, &pt, 1);
    *pcxWidth = pt.x - *pxLeft;
    *pcyHeight = pt.y - *pyTop;
    return S_OK;
}

static HRESULT WINAPI Client_accNavigate(IAccessible *iface,
        LONG navDir, VARIANT varStart, VARIANT *pvarEnd)
{
    Client *This = impl_from_Client(iface);
    if (client_has_split_child(This) && (navDir == NAVDIR_FIRSTCHILD || navDir == NAVDIR_LASTCHILD))
    {
        V_VT(pvarEnd) = VT_EMPTY;
        return convert_child_id(&varStart) == CHILDID_SELF ? S_FALSE : E_INVALIDARG;
    }

    FIXME("(%p)->(%ld %s %p)\n", This, navDir, debugstr_variant(&varStart), pvarEnd);
    return E_NOTIMPL;
}

static HRESULT WINAPI Client_accHitTest(IAccessible *iface,
        LONG xLeft, LONG yTop, VARIANT *pvarID)
{
    Client *This = impl_from_Client(iface);
    HWND child;
    RECT rect;
    POINT pt;

    TRACE("(%p)->(%ld %ld %p)\n", This, xLeft, yTop, pvarID);

    V_VT(pvarID) = VT_I4;
    V_I4(pvarID) = 0;

    pt.x = xLeft;
    pt.y = yTop;
    if(!IsWindowVisible(This->hwnd))
        return S_OK;
    if (client_has_split_child(This) && client_get_split_child_rect(This, &rect) && PtInRect(&rect, pt))
    {
        V_I4(pvarID) = SPLIT_BUTTON_DROPDOWN_ID;
        return S_OK;
    }
    if(!ScreenToClient(This->hwnd, &pt))
        return S_OK;

    child = ChildWindowFromPointEx(This->hwnd, pt, CWP_SKIPINVISIBLE);
    if(!child || child==This->hwnd)
        return S_OK;

    V_VT(pvarID) = VT_DISPATCH;
    return AccessibleObjectFromWindow(child, OBJID_WINDOW,
            &IID_IDispatch, (void**)&V_DISPATCH(pvarID));
}

static HRESULT WINAPI Client_accDoDefaultAction(IAccessible *iface, VARIANT varID)
{
    Client *This = impl_from_Client(iface);

#ifdef __LIBERNT__
    if (client_is_split_child(This, &varID))
    {
        BUTTON_SPLITINFO info = {BCSIF_STYLE};

        if (!client_get_split_info(This, &info))
            return E_FAIL;
        if ((info.uSplitStyle & BCSS_NOSPLIT) || PostMessageW(This->hwnd, WM_KEYDOWN, VK_DOWN, 1))
            return S_OK;
        return win32_error_hresult();
    }
#endif
    if (This->vtbl && This->vtbl->do_default_action)
    {
        TRACE("(%p)->(%s)\n", This, debugstr_variant(&varID));
        return This->vtbl->do_default_action(This, varID);
    }

    FIXME("(%p)->(%s)\n", This, debugstr_variant(&varID));
    return E_NOTIMPL;
}

static HRESULT WINAPI Client_put_accName(IAccessible *iface, VARIANT varID, BSTR pszName)
{
    Client *This = impl_from_Client(iface);
    FIXME("(%p)->(%s %s)\n", This, debugstr_variant(&varID), debugstr_w(pszName));
    return E_NOTIMPL;
}

static HRESULT WINAPI Client_put_accValue(IAccessible *iface, VARIANT id, BSTR value)
{
    Client *This = impl_from_Client(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&id), value);

    if(This->vtbl && This->vtbl->put_value)
        return This->vtbl->put_value(This, id, value);

    if(convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;
    return S_FALSE;
}

static const IAccessibleVtbl ClientVtbl = {
    Client_QueryInterface,
    Client_AddRef,
    Client_Release,
    Client_GetTypeInfoCount,
    Client_GetTypeInfo,
    Client_GetIDsOfNames,
    Client_Invoke,
    Client_get_accParent,
    Client_get_accChildCount,
    Client_get_accChild,
    Client_get_accName,
    Client_get_accValue,
    Client_get_accDescription,
    Client_get_accRole,
    Client_get_accState,
    Client_get_accHelp,
    Client_get_accHelpTopic,
    Client_get_accKeyboardShortcut,
    Client_get_accFocus,
    Client_get_accSelection,
    Client_get_accDefaultAction,
    Client_accSelect,
    Client_accLocation,
    Client_accNavigate,
    Client_accHitTest,
    Client_accDoDefaultAction,
    Client_put_accName,
    Client_put_accValue
};

static inline Client* impl_from_Client_OleWindow(IOleWindow *iface)
{
    return CONTAINING_RECORD(iface, Client, IOleWindow_iface);
}

static HRESULT WINAPI Client_OleWindow_QueryInterface(IOleWindow *iface, REFIID riid, void **ppv)
{
    Client *This = impl_from_Client_OleWindow(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI Client_OleWindow_AddRef(IOleWindow *iface)
{
    Client *This = impl_from_Client_OleWindow(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI Client_OleWindow_Release(IOleWindow *iface)
{
    Client *This = impl_from_Client_OleWindow(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI Client_OleWindow_GetWindow(IOleWindow *iface, HWND *phwnd)
{
    Client *This = impl_from_Client_OleWindow(iface);

    TRACE("(%p)->(%p)\n", This, phwnd);

    *phwnd = This->hwnd;
    return S_OK;
}

static HRESULT WINAPI Client_OleWindow_ContextSensitiveHelp(IOleWindow *iface, BOOL fEnterMode)
{
    Client *This = impl_from_Client_OleWindow(iface);
    FIXME("(%p)->(%x)\n", This, fEnterMode);
    return E_NOTIMPL;
}

static const IOleWindowVtbl ClientOleWindowVtbl = {
    Client_OleWindow_QueryInterface,
    Client_OleWindow_AddRef,
    Client_OleWindow_Release,
    Client_OleWindow_GetWindow,
    Client_OleWindow_ContextSensitiveHelp
};

static inline Client* impl_from_Client_EnumVARIANT(IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, Client, IEnumVARIANT_iface);
}

static HRESULT WINAPI Client_EnumVARIANT_QueryInterface(IEnumVARIANT *iface, REFIID riid, void **ppv)
{
    Client *This = impl_from_Client_EnumVARIANT(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI Client_EnumVARIANT_AddRef(IEnumVARIANT *iface)
{
    Client *This = impl_from_Client_EnumVARIANT(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI Client_EnumVARIANT_Release(IEnumVARIANT *iface)
{
    Client *This = impl_from_Client_EnumVARIANT(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI Client_EnumVARIANT_Next(IEnumVARIANT *iface,
        ULONG celt, VARIANT *rgVar, ULONG *pCeltFetched)
{
    Client *This = impl_from_Client_EnumVARIANT(iface);
    HWND cur = This->enum_pos, next;
    ULONG fetched = 0;
    HRESULT hr;

    TRACE("(%p)->(%lu %p %p)\n", This, celt, rgVar, pCeltFetched);

    if(!celt) {
        if(pCeltFetched)
            *pCeltFetched = 0;
        return S_OK;
    }

    if (client_has_split_child(This))
    {
        if (pCeltFetched)
            *pCeltFetched = 0;
        if (This->split_child_enumerated)
            return S_FALSE;
        if (!rgVar)
            return E_POINTER;
        V_VT(rgVar) = VT_I4;
        V_I4(rgVar) = SPLIT_BUTTON_DROPDOWN_ID;
        This->split_child_enumerated = TRUE;
        if (pCeltFetched)
            *pCeltFetched = 1;
        return S_OK;
    }

    if (This->vtbl && This->vtbl->get_child_count)
    {
        LONG count = 0;

        if (FAILED(This->vtbl->get_child_count(This, &count)))
        {
            if (pCeltFetched)
                *pCeltFetched = 0;
            return E_FAIL;
        }
        while (This->enum_simple_pos < count && fetched < celt)
        {
            LONG child_id = ++This->enum_simple_pos;
            IDispatch *dispatch = NULL;
            HRESULT child_hr = This->vtbl->get_child ? This->vtbl->get_child(This, child_id, &dispatch) : S_FALSE;

            if (child_hr == S_FALSE || !dispatch)
            {
                V_VT(rgVar + fetched) = VT_I4;
                V_I4(rgVar + fetched) = child_id;
            }
            else if (SUCCEEDED(child_hr))
            {
                V_VT(rgVar + fetched) = VT_DISPATCH;
                V_DISPATCH(rgVar + fetched) = dispatch;
            }
            else
                continue;
            fetched++;
        }
        if (pCeltFetched)
            *pCeltFetched = fetched;
        return celt == fetched ? S_OK : S_FALSE;
    }

    if(!This->enum_pos)
        next = GetWindow(This->hwnd, GW_CHILD);
    else
        next = GetWindow(This->enum_pos, GW_HWNDNEXT);

    while(next) {
        cur = next;

        V_VT(rgVar+fetched) = VT_DISPATCH;
        hr = AccessibleObjectFromWindow(cur, OBJID_WINDOW,
                &IID_IDispatch, (void**)&V_DISPATCH(rgVar+fetched));
        if(FAILED(hr)) {
            V_VT(rgVar+fetched) = VT_EMPTY;
            while(fetched > 0) {
                VariantClear(rgVar+fetched-1);
                fetched--;
            }
            if(pCeltFetched)
                *pCeltFetched = 0;
            return hr;
        }
        fetched++;
        if(fetched == celt)
            break;

        next = GetWindow(cur, GW_HWNDNEXT);
    }

    This->enum_pos = cur;
    if(pCeltFetched)
        *pCeltFetched = fetched;
    return celt == fetched ? S_OK : S_FALSE;
}

static HRESULT WINAPI Client_EnumVARIANT_Skip(IEnumVARIANT *iface, ULONG celt)
{
    Client *This = impl_from_Client_EnumVARIANT(iface);
    HWND next;

    TRACE("(%p)->(%lu)\n", This, celt);

    if (client_has_split_child(This))
    {
        BOOL available = !This->split_child_enumerated;

        if (!celt)
            return S_OK;
        This->split_child_enumerated = TRUE;
        return available && celt == 1 ? S_OK : S_FALSE;
    }

    if (This->vtbl && This->vtbl->get_child_count)
    {
        LONG count = 0;

        if (FAILED(This->vtbl->get_child_count(This, &count)))
            return E_FAIL;
        if (This->enum_simple_pos + (LONG)celt > count)
        {
            This->enum_simple_pos = count;
            return S_FALSE;
        }
        This->enum_simple_pos += celt;
        return S_OK;
    }

    while(celt) {
        if(!This->enum_pos)
            next = GetWindow(This->hwnd, GW_CHILD);
        else
            next = GetWindow(This->enum_pos, GW_HWNDNEXT);
        if(!next)
            return S_FALSE;

        This->enum_pos = next;
        celt--;
    }

    return S_OK;
}

static HRESULT WINAPI Client_EnumVARIANT_Reset(IEnumVARIANT *iface)
{
    Client *This = impl_from_Client_EnumVARIANT(iface);

    TRACE("(%p)\n", This);

    This->enum_pos = 0;
    This->enum_simple_pos = 0;
    This->split_child_enumerated = FALSE;
    return S_OK;
}

static HRESULT WINAPI Client_EnumVARIANT_Clone(IEnumVARIANT *iface, IEnumVARIANT **ppEnum)
{
    Client *This = impl_from_Client_EnumVARIANT(iface);
    HRESULT hr;

    TRACE("(%p)->(%p)\n", This, ppEnum);

    if (!client_has_split_child(This))
        return E_NOTIMPL;
    if (!ppEnum)
        return E_POINTER;

    *ppEnum = NULL;
    hr = create_client_accessible(This->hwnd, This->vtbl, &IID_IEnumVARIANT, (void **)ppEnum);
    if (SUCCEEDED(hr))
    {
        impl_from_Client_EnumVARIANT(*ppEnum)->split_child_enumerated = This->split_child_enumerated;
        impl_from_Client_EnumVARIANT(*ppEnum)->enum_simple_pos = This->enum_simple_pos;
    }
    return hr;
}

static const IEnumVARIANTVtbl ClientEnumVARIANTVtbl = {
    Client_EnumVARIANT_QueryInterface,
    Client_EnumVARIANT_AddRef,
    Client_EnumVARIANT_Release,
    Client_EnumVARIANT_Next,
    Client_EnumVARIANT_Skip,
    Client_EnumVARIANT_Reset,
    Client_EnumVARIANT_Clone
};

static inline Client* impl_from_Client_ServiceProvider(IServiceProvider *iface)
{
    return CONTAINING_RECORD(iface, Client, IServiceProvider_iface);
}

static HRESULT WINAPI Client_ServiceProvider_QueryInterface(IServiceProvider *iface, REFIID riid, void **ppv)
{
    Client *This = impl_from_Client_ServiceProvider(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI Client_ServiceProvider_AddRef(IServiceProvider *iface)
{
    Client *This = impl_from_Client_ServiceProvider(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI Client_ServiceProvider_Release(IServiceProvider *iface)
{
    Client *This = impl_from_Client_ServiceProvider(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI Client_ServiceProvider_QueryService(IServiceProvider *iface, REFGUID guid_service,
        REFIID riid, void **ppv)
{
    Client *This = impl_from_Client_ServiceProvider(iface);

    TRACE("(%p)->(%s %s %p)\n", This, debugstr_guid(guid_service), debugstr_guid(riid), ppv);

    *ppv = NULL;
    if (IsEqualIID(guid_service, &IIS_IsOleaccProxy))
        return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);

    return E_INVALIDARG;
}

static const IServiceProviderVtbl ClientServiceProviderVtbl = {
    Client_ServiceProvider_QueryInterface,
    Client_ServiceProvider_AddRef,
    Client_ServiceProvider_Release,
    Client_ServiceProvider_QueryService
};

static void edit_init(Client *client)
{
    client->role = ROLE_SYSTEM_TEXT;
}

static HRESULT edit_get_state(Client *client, VARIANT id, VARIANT *state)
{
    HRESULT hres;
    LONG style;

    hres = client_get_state(client, id, state);
    if(FAILED(hres))
        return hres;

    assert(V_VT(state) == VT_I4);

    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if(style & ES_READONLY)
        V_I4(state) |= STATE_SYSTEM_READONLY;
    if(style & ES_PASSWORD)
        V_I4(state) |= STATE_SYSTEM_PROTECTED;
    return S_OK;
}

#ifdef __LIBERNT__
static BOOL window_is_text_label(HWND hwnd)
{
    WCHAR class_name[64];
    LONG style;

    if (!RealGetWindowClassW(hwnd, class_name, ARRAY_SIZE(class_name)))
        return FALSE;
    style = GetWindowLongW(hwnd, GWL_STYLE);
    if (!wcsicmp(class_name, WC_LINK))
        return TRUE;
    if (!wcsicmp(class_name, WC_BUTTONW))
        return (style & BS_TYPEMASK) == BS_GROUPBOX;
    if (wcsicmp(class_name, WC_STATICW))
        return FALSE;

    switch (style & SS_TYPEMASK)
    {
    case SS_LEFT:
    case SS_CENTER:
    case SS_RIGHT:
    case SS_SIMPLE:
    case SS_LEFTNOWORDWRAP:
        return TRUE;
    default:
        return FALSE;
    }
}

static HWND control_find_label(HWND hwnd, BOOL visible, unsigned int depth)
{
    HWND cur;

    for (cur = GetWindow(hwnd, GW_HWNDPREV); cur; cur = GetWindow(cur, GW_HWNDPREV))
    {
        LONG style = GetWindowLongW(cur, GWL_STYLE);

        if ((style & (WS_GROUP | WS_TABSTOP)) == (WS_GROUP | WS_TABSTOP))
            break;
        if (!window_is_text_label(cur))
            continue;
        if (!visible || (style & WS_VISIBLE))
            return cur;
    }

    if (depth < 8)
    {
        HWND parent = GetAncestor(hwnd, GA_PARENT);

        if (parent && parent != GetDesktopWindow())
            return control_find_label(parent, visible, depth + 1);
    }
    return NULL;
}

static HRESULT control_label_get_window_name(HWND hwnd, BSTR *name)
{
    HWND label;

    if (!IsWindow(hwnd))
        return E_INVALIDARG;
    label = control_find_label(hwnd, FALSE, 0);
    if (!label)
        return S_FALSE;
    return win_get_name(label, name);
}

static HRESULT control_label_get_name(Client *client, VARIANT id, BSTR *name)
{
    if (convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;
    return control_label_get_window_name(client->hwnd, name);
}
#endif

/*
 * Edit control objects have their name property defined by the first static
 * text control preceding them in the order of window creation. If one is not
 * found, the edit has no name property. In the case of the keyboard shortcut
 * property, the first preceding visible static text control is used.
 */
static HWND edit_find_label(HWND hwnd, BOOL visible)
{
#ifdef __LIBERNT__
    return control_find_label(hwnd, visible, 0);
#else
    HWND cur;

    for(cur = hwnd; cur; cur = GetWindow(cur, GW_HWNDPREV)) {
        WCHAR class_name[64];

        if(!RealGetWindowClassW(cur, class_name, ARRAY_SIZE(class_name)))
            continue;

        if(!wcsicmp(class_name, WC_STATICW)) {
            if(visible && !(GetWindowLongW(cur, GWL_STYLE) & WS_VISIBLE))
                continue;
            else
                break;
        }
    }

    return cur;
#endif
}

static HRESULT edit_get_name(Client *client, VARIANT id, BSTR *name)
{
    HWND label;

    if(convert_child_id(&id) != CHILDID_SELF || !IsWindow(client->hwnd))
        return E_INVALIDARG;

    label = edit_find_label(client->hwnd, FALSE);
    if(!label)
        return S_FALSE;

    return win_get_name(label, name);
}

static HRESULT edit_get_kbd_shortcut(Client *client, VARIANT id, BSTR *shortcut)
{
    HWND label;

    if(convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;

    label = edit_find_label(client->hwnd, TRUE);
    if(!label)
        return S_FALSE;

    return win_get_kbd_shortcut(label, shortcut);
}

static HRESULT edit_get_value(Client *client, VARIANT id, BSTR *value_out)
{
    WCHAR *buf;
    UINT len;

    if(convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;

    if (!IsWindow(client->hwnd))
        return HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE);

    if(GetWindowLongW(client->hwnd, GWL_STYLE) & ES_PASSWORD)
        return E_ACCESSDENIED;

    len = SendMessageW(client->hwnd, WM_GETTEXTLENGTH, 0, 0);
    buf = calloc(len + 1, sizeof(*buf));
    if(!buf)
        return E_OUTOFMEMORY;

    SendMessageW(client->hwnd, WM_GETTEXT, len + 1, (LPARAM)buf);
    *value_out = SysAllocString(buf);
    free(buf);
    return S_OK;
}

static HRESULT edit_put_value(Client *client, VARIANT id, BSTR value)
{
    if(convert_child_id(&id) != CHILDID_SELF || !IsWindow(client->hwnd))
        return E_INVALIDARG;

    SendMessageW(client->hwnd, WM_SETTEXT, 0, (LPARAM)value);
    return S_OK;
}

static const win_class_vtbl edit_vtbl = {
    0,
    edit_init,
    edit_get_state,
    edit_get_name,
    edit_get_kbd_shortcut,
    edit_get_value,
    edit_put_value,
};

#ifdef __LIBERNT__
struct child_id_enum {
    IEnumVARIANT IEnumVARIANT_iface;
    LONG ref;
    LONG *ids;
    ULONG count;
    ULONG pos;
};

static inline struct child_id_enum *impl_from_child_id_enum(IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, struct child_id_enum, IEnumVARIANT_iface);
}

static HRESULT WINAPI child_id_enum_QueryInterface(IEnumVARIANT *iface, REFIID riid, void **out)
{
    if (!out)
        return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(riid, &IID_IUnknown) && !IsEqualIID(riid, &IID_IEnumVARIANT))
        return E_NOINTERFACE;
    *out = iface;
    IEnumVARIANT_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI child_id_enum_AddRef(IEnumVARIANT *iface)
{
    struct child_id_enum *enumerator = impl_from_child_id_enum(iface);
    return InterlockedIncrement(&enumerator->ref);
}

static ULONG WINAPI child_id_enum_Release(IEnumVARIANT *iface)
{
    struct child_id_enum *enumerator = impl_from_child_id_enum(iface);
    ULONG ref = InterlockedDecrement(&enumerator->ref);

    if (!ref)
    {
        free(enumerator->ids);
        free(enumerator);
    }
    return ref;
}

static HRESULT WINAPI child_id_enum_Next(IEnumVARIANT *iface, ULONG celt, VARIANT *out, ULONG *fetched)
{
    struct child_id_enum *enumerator = impl_from_child_id_enum(iface);
    ULONG count = 0;

    if (!out)
        return E_POINTER;
    while (count < celt && enumerator->pos < enumerator->count)
    {
        V_VT(out + count) = VT_I4;
        V_I4(out + count) = enumerator->ids[enumerator->pos++];
        count++;
    }
    if (fetched)
        *fetched = count;
    return count == celt ? S_OK : S_FALSE;
}

static HRESULT WINAPI child_id_enum_Skip(IEnumVARIANT *iface, ULONG celt)
{
    struct child_id_enum *enumerator = impl_from_child_id_enum(iface);

    if (celt > enumerator->count - enumerator->pos)
    {
        enumerator->pos = enumerator->count;
        return S_FALSE;
    }
    enumerator->pos += celt;
    return S_OK;
}

static HRESULT WINAPI child_id_enum_Reset(IEnumVARIANT *iface)
{
    impl_from_child_id_enum(iface)->pos = 0;
    return S_OK;
}

static HRESULT create_child_id_enum(const LONG *ids, ULONG count, IEnumVARIANT **out);

static HRESULT WINAPI child_id_enum_Clone(IEnumVARIANT *iface, IEnumVARIANT **out)
{
    struct child_id_enum *enumerator = impl_from_child_id_enum(iface);
    HRESULT hr = create_child_id_enum(enumerator->ids, enumerator->count, out);

    if (SUCCEEDED(hr))
        impl_from_child_id_enum(*out)->pos = enumerator->pos;
    return hr;
}

static const IEnumVARIANTVtbl child_id_enum_vtbl =
{
    child_id_enum_QueryInterface,
    child_id_enum_AddRef,
    child_id_enum_Release,
    child_id_enum_Next,
    child_id_enum_Skip,
    child_id_enum_Reset,
    child_id_enum_Clone,
};

static HRESULT create_child_id_enum(const LONG *ids, ULONG count, IEnumVARIANT **out)
{
    struct child_id_enum *enumerator;

    if (!out)
        return E_POINTER;
    *out = NULL;
    enumerator = calloc(1, sizeof(*enumerator));
    if (!enumerator)
        return E_OUTOFMEMORY;
    if (count)
    {
        enumerator->ids = malloc(count * sizeof(*ids));
        if (!enumerator->ids)
        {
            free(enumerator);
            return E_OUTOFMEMORY;
        }
        memcpy(enumerator->ids, ids, count * sizeof(*ids));
    }
    enumerator->IEnumVARIANT_iface.lpVtbl = &child_id_enum_vtbl;
    enumerator->ref = 1;
    enumerator->count = count;
    *out = &enumerator->IEnumVARIANT_iface;
    return S_OK;
}

static LONG listbox_item_count(Client *client)
{
    LRESULT count = SendMessageW(client->hwnd, LB_GETCOUNT, 0, 0);

    return count == LB_ERR ? 0 : (LONG)count;
}

static BOOL listbox_valid_child(Client *client, LONG child_id)
{
    return child_id > 0 && child_id <= listbox_item_count(client);
}

static HRESULT listbox_get_child_count(Client *client, LONG *count)
{
    *count = listbox_item_count(client);
    return S_OK;
}

static HRESULT listbox_get_child(Client *client, LONG child_id, IDispatch **child)
{
    *child = NULL;
    if (!listbox_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT listbox_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);
    LRESULT length;
    WCHAR *text;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
    {
        HWND combo = (HWND)SendMessageW(client->hwnd, LBCB_GETCOMBOBOX, 0, 0);

        if (combo)
            return control_label_get_window_name(combo, name);
        return control_label_get_name(client, id, name);
    }
    if (!listbox_valid_child(client, child_id))
        return E_INVALIDARG;

    length = SendMessageW(client->hwnd, LB_GETTEXTLEN, child_id - 1, 0);
    if (length == LB_ERR)
        return S_FALSE;
    text = calloc(length + 1, sizeof(*text));
    if (!text)
        return E_OUTOFMEMORY;
    if (SendMessageW(client->hwnd, LB_GETTEXT, child_id - 1, (LPARAM)text) == LB_ERR)
        length = 0;
    *name = SysAllocStringLen(text, length);
    hr = *name ? S_OK : E_OUTOFMEMORY;
    free(text);
    return hr;
}

static HRESULT listbox_get_value(Client *client, VARIANT id, BSTR *value)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && !listbox_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static INT listbox_get_role(Client *client, VARIANT id)
{
    return convert_child_id(&id) == CHILDID_SELF ? ROLE_SYSTEM_LIST : ROLE_SYSTEM_LISTITEM;
}

static HRESULT listbox_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    LONG style, index = child_id - 1;
    LRESULT selected;
    GUITHREADINFO info;

    if (child_id == CHILDID_SELF)
        return client_get_state(client, id, state);
    if (!listbox_valid_child(client, child_id))
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = 0;
    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if (style & WS_DISABLED)
    {
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    }
    else
    {
        V_I4(state) |= STATE_SYSTEM_SELECTABLE | STATE_SYSTEM_FOCUSABLE;
        if (style & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL))
        {
            V_I4(state) |= STATE_SYSTEM_MULTISELECTABLE;
            selected = SendMessageW(client->hwnd, LB_GETSEL, index, 0);
        }
        else
            selected = SendMessageW(client->hwnd, LB_GETCURSEL, 0, 0) == index;
        if (selected != LB_ERR && selected)
            V_I4(state) |= STATE_SYSTEM_SELECTED;

        info.cbSize = sizeof(info);
        if (GetGUIThreadInfo(0, &info) && info.hwndFocus == client->hwnd &&
                SendMessageW(client->hwnd, LB_GETCARETINDEX, 0, 0) == index)
            V_I4(state) |= STATE_SYSTEM_FOCUSED;
    }
    if (!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT listbox_get_location(Client *client, LONG child_id, RECT *rect)
{
    if (!listbox_valid_child(client, child_id))
        return E_INVALIDARG;
    if (SendMessageW(client->hwnd, LB_GETITEMRECT, child_id - 1, (LPARAM)rect) == LB_ERR)
        return E_FAIL;
    MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}


static HRESULT listbox_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
        return DISP_E_MEMBERNOTFOUND;
    if (!listbox_valid_child(client, child_id))
        return E_INVALIDARG;
    return acc_load_string(IDS_ACTION_DOUBLE_CLICK, action);
}

static HRESULT listbox_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    POINT point;
    RECT rect;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
        return DISP_E_MEMBERNOTFOUND;
    hr = listbox_get_location(client, child_id, &rect);
    if (FAILED(hr))
        return hr;

    point.x = (rect.left + rect.right) / 2;
    point.y = (rect.top + rect.bottom) / 2;
    if (!ScreenToClient(client->hwnd, &point))
        return E_FAIL;
    if (!PostMessageW(client->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
            !PostMessageW(client->hwnd, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)) ||
            !PostMessageW(client->hwnd, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
            !PostMessageW(client->hwnd, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)))
        return HRESULT_FROM_WIN32(GetLastError());
    return S_OK;
}

static HRESULT listbox_get_acc_selection(Client *client, VARIANT *selection)
{
    LONG style = GetWindowLongW(client->hwnd, GWL_STYLE);
    LONG count;

    V_VT(selection) = VT_EMPTY;
    if (!(style & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL)))
    {
        LRESULT current = SendMessageW(client->hwnd, LB_GETCURSEL, 0, 0);

        if (current == LB_ERR)
            return S_OK;
        V_VT(selection) = VT_I4;
        V_I4(selection) = (LONG)current + 1;
        return S_OK;
    }

    count = (LONG)SendMessageW(client->hwnd, LB_GETSELCOUNT, 0, 0);
    if (count == LB_ERR || count <= 0)
        return S_OK;
    if (count == 1)
    {
        LONG item = 0;

        {
            LRESULT result = 0;

            if (FAILED(send_struct_message(client->hwnd, LB_GETSELITEMS, 1, &item,
                    sizeof(item), TRUE, &result)) || result != 1)
                return E_FAIL;
        }
        V_VT(selection) = VT_I4;
        V_I4(selection) = item + 1;
        return S_OK;
    }
    else
    {
        LONG selected_count = count;
        LONG *selected = calloc(selected_count, sizeof(*selected));
        IEnumVARIANT *enumerator = NULL;
        HRESULT hr;
        LONG i;

        if (!selected)
            return E_OUTOFMEMORY;
        {
            LRESULT result = 0;

            hr = send_struct_message(client->hwnd, LB_GETSELITEMS, selected_count, selected,
                    selected_count * sizeof(*selected), TRUE, &result);
            if (FAILED(hr) || result != selected_count)
            {
                free(selected);
                return FAILED(hr) ? hr : E_FAIL;
            }
        }
        for (i = 0; i < selected_count; i++)
            selected[i]++;
        hr = create_child_id_enum(selected, selected_count, &enumerator);
        free(selected);
        if (FAILED(hr))
            return hr;
        V_VT(selection) = VT_UNKNOWN;
        V_UNKNOWN(selection) = (IUnknown *)enumerator;
        return S_OK;
    }
}

static HRESULT listbox_acc_select(Client *client, LONG child_id, LONG flags)
{
    LONG style = GetWindowLongW(client->hwnd, GWL_STYLE);
    BOOL multiple = !!(style & (LBS_MULTIPLESEL | LBS_EXTENDEDSEL));
    LONG index = child_id - 1;

    if (!listbox_valid_child(client, child_id))
        return E_INVALIDARG;
    if (flags & ~(SELFLAG_TAKEFOCUS | SELFLAG_TAKESELECTION | SELFLAG_ADDSELECTION | SELFLAG_REMOVESELECTION))
        return E_INVALIDARG;

    if (flags & SELFLAG_TAKESELECTION)
    {
        if (multiple)
        {
            LONG count = listbox_item_count(client);
            LONG i;

            for (i = 0; i < count; i++)
                SendMessageW(client->hwnd, LB_SETSEL, FALSE, i);
            SendMessageW(client->hwnd, LB_SETSEL, TRUE, index);
        }
        else
            SendMessageW(client->hwnd, LB_SETCURSEL, index, 0);
    }
    if ((flags & SELFLAG_ADDSELECTION) && multiple)
        SendMessageW(client->hwnd, LB_SETSEL, TRUE, index);
    if (flags & SELFLAG_REMOVESELECTION)
    {
        if (multiple)
            SendMessageW(client->hwnd, LB_SETSEL, FALSE, index);
        else if (SendMessageW(client->hwnd, LB_GETCURSEL, 0, 0) == index)
            SendMessageW(client->hwnd, LB_SETCURSEL, -1, 0);
    }
    if (flags & SELFLAG_TAKEFOCUS)
        SetFocus(client->hwnd);
    return S_OK;
}

enum combobox_child_id
{
    COMBOBOX_CHILD_EDIT_OR_TEXT = 1,
    COMBOBOX_CHILD_DROPDOWN = 2,
    COMBOBOX_CHILD_LIST = 3,
    COMBOBOX_CHILD_COUNT = 3,
};

static BOOL combobox_get_info(Client *client, COMBOBOXINFO *info)
{
    memset(info, 0, sizeof(*info));
    info->cbSize = sizeof(*info);
    return GetComboBoxInfo(client->hwnd, info);
}

static BOOL combobox_is_dropdown_list(Client *client)
{
    return (GetWindowLongW(client->hwnd, GWL_STYLE) & CBS_DROPDOWNLIST) == CBS_DROPDOWNLIST;
}

static HRESULT combobox_get_child_count(Client *client, LONG *count)
{
    *count = COMBOBOX_CHILD_COUNT;
    return S_OK;
}

static HRESULT combobox_get_child(Client *client, LONG child_id, IDispatch **child)
{
    COMBOBOXINFO info;
    HWND target = NULL;

    *child = NULL;
    if (child_id < COMBOBOX_CHILD_EDIT_OR_TEXT || child_id > COMBOBOX_CHILD_COUNT)
        return E_INVALIDARG;
    if (!combobox_get_info(client, &info))
        return win32_error_hresult();

    if (child_id == COMBOBOX_CHILD_EDIT_OR_TEXT)
    {
        if (!combobox_is_dropdown_list(client))
            target = info.hwndItem;
    }
    else if (child_id == COMBOBOX_CHILD_LIST)
        target = info.hwndList;

    if (!target)
        return S_FALSE;
    return AccessibleObjectFromWindow(target, OBJID_WINDOW, &IID_IDispatch, (void **)child);
}

static HRESULT combobox_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF || child_id == COMBOBOX_CHILD_EDIT_OR_TEXT)
        return control_label_get_window_name(client->hwnd, name);
    if (child_id == COMBOBOX_CHILD_DROPDOWN)
        return acc_load_string(IDS_ACTION_OPEN, name);
    if (child_id == COMBOBOX_CHILD_LIST)
        return S_FALSE;
    return E_INVALIDARG;
}

static INT combobox_get_role(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
        return ROLE_SYSTEM_COMBOBOX;
    if (child_id == COMBOBOX_CHILD_EDIT_OR_TEXT)
        return combobox_is_dropdown_list(client) ? ROLE_SYSTEM_STATICTEXT : ROLE_SYSTEM_TEXT;
    if (child_id == COMBOBOX_CHILD_DROPDOWN)
        return ROLE_SYSTEM_PUSHBUTTON;
    if (child_id == COMBOBOX_CHILD_LIST)
        return ROLE_SYSTEM_LIST;
    return ROLE_SYSTEM_CLIENT;
}

static HRESULT combobox_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    HRESULT hr;

    if (child_id == CHILDID_SELF)
    {
        hr = client_get_state(client, id, state);
        if (FAILED(hr))
            return hr;
        if (SendMessageW(client->hwnd, CB_GETDROPPEDSTATE, 0, 0))
            V_I4(state) |= STATE_SYSTEM_EXPANDED;
        else
            V_I4(state) |= STATE_SYSTEM_COLLAPSED;
        return S_OK;
    }

    if (child_id < COMBOBOX_CHILD_EDIT_OR_TEXT || child_id > COMBOBOX_CHILD_COUNT)
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = 0;
    if (GetWindowLongW(client->hwnd, GWL_STYLE) & WS_DISABLED)
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    else if (child_id == COMBOBOX_CHILD_EDIT_OR_TEXT)
        V_I4(state) |= STATE_SYSTEM_FOCUSABLE;
    if (!(GetWindowLongW(client->hwnd, GWL_STYLE) & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT combobox_get_window_text(HWND hwnd, BSTR *value)
{
    LRESULT length = SendMessageW(hwnd, WM_GETTEXTLENGTH, 0, 0);
    WCHAR *text;

    text = calloc(length + 1, sizeof(*text));
    if (!text)
        return E_OUTOFMEMORY;
    SendMessageW(hwnd, WM_GETTEXT, length + 1, (LPARAM)text);
    *value = SysAllocStringLen(text, length);
    free(text);
    return *value ? S_OK : E_OUTOFMEMORY;
}

static HRESULT combobox_get_value(Client *client, VARIANT id, BSTR *value)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF || child_id == COMBOBOX_CHILD_EDIT_OR_TEXT)
        return combobox_get_window_text(client->hwnd, value);
    if (child_id == COMBOBOX_CHILD_DROPDOWN)
        return DISP_E_MEMBERNOTFOUND;
    return E_INVALIDARG;
}

static HRESULT combobox_put_value(Client *client, VARIANT id, BSTR value)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && child_id != COMBOBOX_CHILD_EDIT_OR_TEXT)
        return E_INVALIDARG;
    if (combobox_is_dropdown_list(client))
    {
        LRESULT index = SendMessageW(client->hwnd, CB_SELECTSTRING, (WPARAM)-1, (LPARAM)value);

        return index == CB_ERR ? DISP_E_MEMBERNOTFOUND : S_OK;
    }
    SendMessageW(client->hwnd, WM_SETTEXT, 0, (LPARAM)value);
    return S_OK;
}

static HRESULT combobox_get_location(Client *client, LONG child_id, RECT *rect)
{
    COMBOBOXINFO info;

    if (child_id != COMBOBOX_CHILD_EDIT_OR_TEXT && child_id != COMBOBOX_CHILD_DROPDOWN)
        return E_INVALIDARG;
    if (!combobox_get_info(client, &info))
        return win32_error_hresult();

    if (child_id == COMBOBOX_CHILD_EDIT_OR_TEXT)
        *rect = info.rcItem;
    else
    {
        *rect = info.rcButton;
        MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    }
    return S_OK;
}

static HRESULT combobox_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == COMBOBOX_CHILD_DROPDOWN)
        return acc_load_string(IDS_ACTION_OPEN, action);
    return child_id == CHILDID_SELF || child_id == COMBOBOX_CHILD_EDIT_OR_TEXT ?
            DISP_E_MEMBERNOTFOUND : E_INVALIDARG;
}

static HRESULT combobox_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != COMBOBOX_CHILD_DROPDOWN)
        return child_id == CHILDID_SELF || child_id == COMBOBOX_CHILD_EDIT_OR_TEXT ?
                E_NOINTERFACE : E_INVALIDARG;
    if (!IsWindowEnabled(client->hwnd))
        return E_NOINTERFACE;
    SendMessageW(client->hwnd, CB_SHOWDROPDOWN, TRUE, 0);
    return S_OK;
}

static const win_class_vtbl combobox_vtbl =
{
    .get_state = combobox_get_state,
    .get_name = combobox_get_name,
    .get_role = combobox_get_role,
    .get_value = combobox_get_value,
    .put_value = combobox_put_value,
    .get_child_count = combobox_get_child_count,
    .get_child = combobox_get_child,
    .get_location = combobox_get_location,
    .get_default_action = combobox_get_default_action,
    .do_default_action = combobox_do_default_action,
};

static LONG tab_item_count(Client *client)
{
    LRESULT count = SendMessageW(client->hwnd, TCM_GETITEMCOUNT, 0, 0);

    return count < 0 ? 0 : (LONG)count;
}

static BOOL tab_valid_child(Client *client, LONG child_id)
{
    return child_id > 0 && child_id <= tab_item_count(client);
}

static HRESULT tab_get_child_count(Client *client, LONG *count)
{
    *count = tab_item_count(client);
    return S_OK;
}

static HRESULT tab_get_child(Client *client, LONG child_id, IDispatch **child)
{
    *child = NULL;
    if (!tab_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT tab_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);
    WCHAR text[256];
    TCITEMW item;

    if (child_id == CHILDID_SELF)
        return win_get_name(client->hwnd, name);
    if (!tab_valid_child(client, child_id))
        return E_INVALIDARG;

    memset(&item, 0, sizeof(item));
    item.mask = TCIF_TEXT;
    item.pszText = text;
    item.cchTextMax = ARRAY_SIZE(text);
    text[0] = 0;
    {
        LRESULT result = 0;

        if (FAILED(send_text_in_struct_message(client->hwnd, TCM_GETITEMW, child_id - 1,
                &item, sizeof(item), offsetof(TCITEMW, pszText), text, ARRAY_SIZE(text), &result)) ||
                !result || !text[0])
            return S_FALSE;
    }
    *name = SysAllocString(text);
    return *name ? S_OK : E_OUTOFMEMORY;
}

static INT tab_get_role(Client *client, VARIANT id)
{
    return convert_child_id(&id) == CHILDID_SELF ? ROLE_SYSTEM_PAGETABLIST : ROLE_SYSTEM_PAGETAB;
}

static HRESULT tab_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    LONG style, index = child_id - 1;
    GUITHREADINFO info;

    if (child_id == CHILDID_SELF)
        return client_get_state(client, id, state);
    if (!tab_valid_child(client, child_id))
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = 0;
    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if (style & WS_DISABLED)
    {
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    }
    else
    {
        V_I4(state) |= STATE_SYSTEM_SELECTABLE | STATE_SYSTEM_FOCUSABLE;
        if (SendMessageW(client->hwnd, TCM_GETCURSEL, 0, 0) == index)
            V_I4(state) |= STATE_SYSTEM_SELECTED;
        info.cbSize = sizeof(info);
        if (GetGUIThreadInfo(0, &info) && info.hwndFocus == client->hwnd &&
                SendMessageW(client->hwnd, TCM_GETCURSEL, 0, 0) == index)
            V_I4(state) |= STATE_SYSTEM_FOCUSED;
    }
    if (!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT tab_get_value(Client *client, VARIANT id, BSTR *value)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && !tab_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT tab_get_location(Client *client, LONG child_id, RECT *rect)
{
    if (!tab_valid_child(client, child_id))
        return E_INVALIDARG;
    {
        LRESULT result = 0;

        if (FAILED(send_struct_message(client->hwnd, TCM_GETITEMRECT, child_id - 1, rect,
                sizeof(*rect), TRUE, &result)) || !result)
            return E_FAIL;
    }
    MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}

static HRESULT tab_get_acc_selection(Client *client, VARIANT *selection)
{
    LRESULT current = SendMessageW(client->hwnd, TCM_GETCURSEL, 0, 0);

    V_VT(selection) = VT_EMPTY;
    if (current >= 0)
    {
        V_VT(selection) = VT_I4;
        V_I4(selection) = (LONG)current + 1;
    }
    return S_OK;
}

static HRESULT tab_acc_select(Client *client, LONG child_id, LONG flags)
{
    if (!tab_valid_child(client, child_id))
        return E_INVALIDARG;
    if (flags & ~(SELFLAG_TAKEFOCUS | SELFLAG_TAKESELECTION))
        return E_INVALIDARG;
    if (flags & SELFLAG_TAKESELECTION)
        SendMessageW(client->hwnd, TCM_SETCURSEL, child_id - 1, 0);
    if (flags & SELFLAG_TAKEFOCUS)
        SetFocus(client->hwnd);
    return S_OK;
}

static HRESULT tab_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
        return S_FALSE;
    if (!tab_valid_child(client, child_id))
        return E_INVALIDARG;
    return acc_load_string(IDS_ACTION_TOGGLE, action);
}

static HRESULT tab_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    POINT point;
    RECT rect;
    HRESULT hr;

    if (!tab_valid_child(client, child_id))
        return child_id == CHILDID_SELF ? E_NOINTERFACE : E_INVALIDARG;
    if (!IsWindowEnabled(client->hwnd))
        return E_NOINTERFACE;
    hr = tab_get_location(client, child_id, &rect);
    if (FAILED(hr))
        return hr;

    point.x = (rect.left + rect.right) / 2;
    point.y = (rect.top + rect.bottom) / 2;
    if (!ScreenToClient(client->hwnd, &point))
        return win32_error_hresult();
    if (!PostMessageW(client->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
            !PostMessageW(client->hwnd, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)))
        return win32_error_hresult();
    return S_OK;
}

static const win_class_vtbl listbox_vtbl =
{
    .get_state = listbox_get_state,
    .get_name = listbox_get_name,
    .get_role = listbox_get_role,
    .get_child_count = listbox_get_child_count,
    .get_child = listbox_get_child,
    .get_value = listbox_get_value,
    .get_acc_selection = listbox_get_acc_selection,
    .acc_select = listbox_acc_select,
    .get_location = listbox_get_location,
    .get_default_action = listbox_get_default_action,
    .do_default_action = listbox_do_default_action,
};

static LONG listview_item_count(Client *client)
{
    LRESULT count = SendMessageW(client->hwnd, LVM_GETITEMCOUNT, 0, 0);

    return count < 0 ? 0 : (LONG)count;
}

static BOOL listview_valid_child(Client *client, LONG child_id)
{
    return child_id > 0 && child_id <= listview_item_count(client);
}

static HWND listview_header(Client *client)
{
    return (HWND)SendMessageW(client->hwnd, LVM_GETHEADER, 0, 0);
}

static HRESULT listview_get_child_count(Client *client, LONG *count)
{
    *count = listview_item_count(client);
    if (listview_header(client))
        (*count)++;
    return S_OK;
}

static HRESULT listview_get_child(Client *client, LONG child_id, IDispatch **child)
{
    LONG item_count = listview_item_count(client);
    HWND header;

    *child = NULL;
    if (child_id > 0 && child_id <= item_count)
        return S_FALSE;

    header = listview_header(client);
    if (header && child_id == item_count + 1)
        return AccessibleObjectFromWindow(header, OBJID_WINDOW, &IID_IDispatch, (void **)child);
    return E_INVALIDARG;
}

static HRESULT listview_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);
    WCHAR text[260];
    LVITEMW item;

    if (child_id == CHILDID_SELF)
        return control_label_get_name(client, id, name);
    if (!listview_valid_child(client, child_id))
        return E_INVALIDARG;

    memset(&item, 0, sizeof(item));
    item.iSubItem = 0;
    item.pszText = text;
    item.cchTextMax = ARRAY_SIZE(text);
    text[0] = 0;
    {
        LRESULT result = 0;

        if (FAILED(send_text_in_struct_message(client->hwnd, LVM_GETITEMTEXTW, child_id - 1,
                &item, sizeof(item), offsetof(LVITEMW, pszText), text, ARRAY_SIZE(text), &result)) || !text[0])
            return S_FALSE;
    }
    *name = SysAllocString(text);
    return *name ? S_OK : E_OUTOFMEMORY;
}

static HRESULT listview_get_value(Client *client, VARIANT id, BSTR *value)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && !listview_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static INT listview_get_role(Client *client, VARIANT id)
{
    return convert_child_id(&id) == CHILDID_SELF ? ROLE_SYSTEM_LIST : ROLE_SYSTEM_LISTITEM;
}

static HRESULT listview_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    LONG style, index = child_id - 1;
    UINT item_state;

    if (child_id == CHILDID_SELF)
        return client_get_state(client, id, state);
    if (!listview_valid_child(client, child_id))
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = 0;
    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if (style & WS_DISABLED)
    {
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    }
    else
    {
        V_I4(state) |= STATE_SYSTEM_SELECTABLE | STATE_SYSTEM_FOCUSABLE;
        item_state = (UINT)SendMessageW(client->hwnd, LVM_GETITEMSTATE, index,
                LVIS_SELECTED | LVIS_FOCUSED);
        if (item_state & LVIS_SELECTED)
            V_I4(state) |= STATE_SYSTEM_SELECTED;
        if (item_state & LVIS_FOCUSED)
            V_I4(state) |= STATE_SYSTEM_FOCUSED;
    }
    if (!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT listview_get_location(Client *client, LONG child_id, RECT *rect)
{
    memset(rect, 0, sizeof(*rect));
    if (!listview_valid_child(client, child_id))
        return E_INVALIDARG;
    rect->left = LVIR_BOUNDS;
    {
        LRESULT result = 0;

        if (FAILED(send_struct_message(client->hwnd, LVM_GETITEMRECT, child_id - 1, rect,
                sizeof(*rect), TRUE, &result)) || !result)
            return E_FAIL;
    }
    MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}

static HRESULT listview_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (!listview_valid_child(client, child_id))
        return child_id == CHILDID_SELF ? DISP_E_MEMBERNOTFOUND : E_INVALIDARG;
    return acc_load_string(IDS_ACTION_DOUBLE_CLICK, action);
}

static HRESULT listview_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    POINT point;
    RECT rect;
    HRESULT hr;

    if (!listview_valid_child(client, child_id))
        return child_id == CHILDID_SELF ? E_NOINTERFACE : E_INVALIDARG;
    if (!IsWindowEnabled(client->hwnd))
        return E_NOINTERFACE;
    hr = listview_get_location(client, child_id, &rect);
    if (FAILED(hr))
        return hr;

    point.x = (rect.left + rect.right) / 2;
    point.y = (rect.top + rect.bottom) / 2;
    if (!ScreenToClient(client->hwnd, &point))
        return win32_error_hresult();
    if (!PostMessageW(client->hwnd, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(point.x, point.y)))
        return win32_error_hresult();
    return S_OK;
}

static HRESULT listview_get_acc_selection(Client *client, VARIANT *selection)
{
    LONG capacity = 0, count = 0, *selected = NULL;
    LONG index = -1;
    HRESULT hr = S_OK;

    V_VT(selection) = VT_EMPTY;
    for (;;)
    {
        index = (LONG)SendMessageW(client->hwnd, LVM_GETNEXTITEM, index, LVNI_SELECTED);
        if (index < 0)
            break;
        if (count == capacity)
        {
            LONG new_capacity = capacity ? capacity * 2 : 8;
            LONG *grown = realloc(selected, new_capacity * sizeof(*selected));

            if (!grown)
            {
                free(selected);
                return E_OUTOFMEMORY;
            }
            selected = grown;
            capacity = new_capacity;
        }
        selected[count++] = index + 1;
    }

    if (!count)
    {
        free(selected);
        return S_OK;
    }
    if (count == 1)
    {
        V_VT(selection) = VT_I4;
        V_I4(selection) = selected[0];
    }
    else
    {
        IEnumVARIANT *enumerator = NULL;

        hr = create_child_id_enum(selected, count, &enumerator);
        if (SUCCEEDED(hr))
        {
            V_VT(selection) = VT_UNKNOWN;
            V_UNKNOWN(selection) = (IUnknown *)enumerator;
        }
    }
    free(selected);
    return hr;
}

static HRESULT listview_set_item_state(Client *client, LONG index, UINT state, UINT mask)
{
    LVITEMW item;

    memset(&item, 0, sizeof(item));
    item.state = state;
    item.stateMask = mask;
    {
        LRESULT result = 0;

        if (FAILED(send_struct_message(client->hwnd, LVM_SETITEMSTATE, index, &item,
                sizeof(item), FALSE, &result)) || !result)
            return E_FAIL;
        return S_OK;
    }
}

static HRESULT listview_acc_select(Client *client, LONG child_id, LONG flags)
{
    LONG index = child_id - 1;

    if (!listview_valid_child(client, child_id))
        return E_INVALIDARG;
    if (flags & ~(SELFLAG_TAKEFOCUS | SELFLAG_TAKESELECTION | SELFLAG_ADDSELECTION | SELFLAG_REMOVESELECTION))
        return E_INVALIDARG;

    if (flags & SELFLAG_TAKESELECTION)
    {
        LONG selected = -1;

        while ((selected = (LONG)SendMessageW(client->hwnd, LVM_GETNEXTITEM, selected, LVNI_SELECTED)) >= 0)
            listview_set_item_state(client, selected, 0, LVIS_SELECTED);
        if (FAILED(listview_set_item_state(client, index, LVIS_SELECTED | LVIS_FOCUSED,
                LVIS_SELECTED | LVIS_FOCUSED)))
            return E_FAIL;
    }
    if (flags & SELFLAG_ADDSELECTION)
    {
        if (FAILED(listview_set_item_state(client, index, LVIS_SELECTED, LVIS_SELECTED)))
            return E_FAIL;
    }
    if (flags & SELFLAG_REMOVESELECTION)
    {
        if (FAILED(listview_set_item_state(client, index, 0, LVIS_SELECTED)))
            return E_FAIL;
    }
    if (flags & SELFLAG_TAKEFOCUS)
    {
        listview_set_item_state(client, index, LVIS_FOCUSED, LVIS_FOCUSED);
        SetFocus(client->hwnd);
    }
    return S_OK;
}

static const win_class_vtbl tab_vtbl =
{
    .get_state = tab_get_state,
    .get_name = tab_get_name,
    .get_role = tab_get_role,
    .get_child_count = tab_get_child_count,
    .get_child = tab_get_child,
    .get_value = tab_get_value,
    .get_acc_selection = tab_get_acc_selection,
    .acc_select = tab_acc_select,
    .get_location = tab_get_location,
    .get_default_action = tab_get_default_action,
    .do_default_action = tab_do_default_action,
};

static const win_class_vtbl listview_vtbl =
{
    .get_state = listview_get_state,
    .get_name = listview_get_name,
    .get_role = listview_get_role,
    .get_child_count = listview_get_child_count,
    .get_child = listview_get_child,
    .get_value = listview_get_value,
    .get_acc_selection = listview_get_acc_selection,
    .acc_select = listview_acc_select,
    .get_location = listview_get_location,
    .get_default_action = listview_get_default_action,
    .do_default_action = listview_do_default_action,
};

#endif

static INT button_proxy_role(Client *client, VARIANT id)
{
    switch (GetWindowLongW(client->hwnd, GWL_STYLE) & BS_TYPEMASK)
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

static INT static_proxy_role(Client *client, VARIANT id)
{
    switch (GetWindowLongW(client->hwnd, GWL_STYLE) & SS_TYPEMASK)
    {
    case SS_LEFT:
    case SS_CENTER:
    case SS_RIGHT:
    case SS_SIMPLE:
    case SS_LEFTNOWORDWRAP:
        return ROLE_SYSTEM_STATICTEXT;

    default:
        return ROLE_SYSTEM_GRAPHIC;
    }
}

static HRESULT button_proxy_state(Client *client, VARIANT id, VARIANT *state)
{
    HRESULT hr = client_get_state(client, id, state);
    LONG style;
    LRESULT button_state;

    if (FAILED(hr) || !IsWindow(client->hwnd))
        return hr;

    style = GetWindowLongW(client->hwnd, GWL_STYLE) & BS_TYPEMASK;
    button_state = SendMessageW(client->hwnd, BM_GETSTATE, 0, 0);
    V_I4(state) |= STATE_SYSTEM_FOCUSABLE;
    if (button_state & BST_PUSHED)
        V_I4(state) |= STATE_SYSTEM_PRESSED;
    if (button_state & BST_CHECKED)
        V_I4(state) |= STATE_SYSTEM_CHECKED;
    if (button_state & BST_INDETERMINATE)
        V_I4(state) |= STATE_SYSTEM_MIXED;
    if (style == BS_DEFPUSHBUTTON || style == BS_DEFCOMMANDLINK)
        V_I4(state) |= STATE_SYSTEM_DEFAULT;
    if (style == BS_SPLITBUTTON || style == BS_DEFSPLITBUTTON)
        V_I4(state) |= STATE_SYSTEM_HASPOPUP;
    return S_OK;
}

static HRESULT static_proxy_state(Client *client, VARIANT id, VARIANT *state)
{
    HRESULT hr = client_get_state(client, id, state);

    if (SUCCEEDED(hr) && IsWindow(client->hwnd))
        V_I4(state) = STATE_SYSTEM_READONLY | (V_I4(state) & STATE_SYSTEM_INVISIBLE);
    return hr;
}

#ifdef __LIBERNT__
static HRESULT button_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG style = GetWindowLongW(client->hwnd, GWL_STYLE) & BS_TYPEMASK;
    UINT resource = IDS_ACTION_PRESS;
    LRESULT checked;

    if (convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;
    if (client->hwnd && !IsWindowEnabled(client->hwnd) && style != BS_SPLITBUTTON && style != BS_DEFSPLITBUTTON)
        return S_FALSE;

    switch (style)
    {
    case BS_GROUPBOX:
        return DISP_E_MEMBERNOTFOUND;

    case BS_RADIOBUTTON:
    case BS_AUTORADIOBUTTON:
        resource = IDS_ACTION_CHECK;
        break;

    case BS_CHECKBOX:
    case BS_AUTOCHECKBOX:
        checked = SendMessageW(client->hwnd, BM_GETCHECK, 0, 0);
        resource = checked == BST_CHECKED ? IDS_ACTION_UNCHECK : IDS_ACTION_CHECK;
        break;

    case BS_3STATE:
    case BS_AUTO3STATE:
        checked = SendMessageW(client->hwnd, BM_GETCHECK, 0, 0);
        if (checked == BST_CHECKED)
            resource = IDS_ACTION_TOGGLE;
        else if (checked == BST_INDETERMINATE)
            resource = IDS_ACTION_UNCHECK;
        else
            resource = IDS_ACTION_CHECK;
        break;
    }

    return acc_load_string(resource, action);
}

static HRESULT button_do_default_action(Client *client, VARIANT id)
{
    LONG style = GetWindowLongW(client->hwnd, GWL_STYLE) & BS_TYPEMASK;

    if (convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;
    if (!client->hwnd)
        return S_OK;
    if (style == BS_GROUPBOX)
        return E_NOINTERFACE;
    if (!IsWindowEnabled(client->hwnd))
        return style == BS_SPLITBUTTON || style == BS_DEFSPLITBUTTON ? S_OK : E_NOINTERFACE;

    if (PostMessageW(client->hwnd, BM_CLICK, 0, 0))
        return S_OK;
    return win32_error_hresult();
}

static HRESULT static_do_default_action(Client *client, VARIANT id)
{
    return convert_child_id(&id) == CHILDID_SELF ? E_NOINTERFACE : E_INVALIDARG;
}
#endif

static const win_class_vtbl button_proxy_vtbl =
{
    .get_state = button_proxy_state,
    .get_role = button_proxy_role,
#ifdef __LIBERNT__
    .get_default_action = button_get_default_action,
    .do_default_action = button_do_default_action,
#endif
};

static const win_class_vtbl static_proxy_vtbl =
{
    .get_state = static_proxy_state,
    .get_role = static_proxy_role,
#ifdef __LIBERNT__
    .do_default_action = static_do_default_action,
#endif
};

#ifdef __LIBERNT__
static BOOL scrollbar_valid_child(Client *client, LONG child_id)
{
    return child_id > 0 && child_id <= CCHILDREN_SCROLLBAR;
}

static BOOL scrollbar_get_bar_info(Client *client, SCROLLBARINFO *info)
{
    memset(info, 0, sizeof(*info));
    info->cbSize = sizeof(*info);
    return GetScrollBarInfo(client->hwnd, OBJID_CLIENT, info);
}

static HRESULT scrollbar_get_child_count(Client *client, LONG *count)
{
    *count = CCHILDREN_SCROLLBAR;
    return S_OK;
}

static HRESULT scrollbar_get_child(Client *client, LONG child_id, IDispatch **child)
{
    *child = NULL;
    if (!scrollbar_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT scrollbar_get_name(Client *client, VARIANT id, BSTR *name)
{
    static const UINT horizontal_names[CCHILDREN_SCROLLBAR + 1] = {
        0, IDS_NC_COLUMN_LEFT, IDS_NC_PAGE_LEFT, IDS_NC_POSITION,
        IDS_NC_PAGE_RIGHT, IDS_NC_COLUMN_RIGHT
    };
    static const UINT vertical_names[CCHILDREN_SCROLLBAR + 1] = {
        0, IDS_NC_LINE_UP, IDS_NC_PAGE_UP, IDS_NC_POSITION,
        IDS_NC_PAGE_DOWN, IDS_NC_LINE_DOWN
    };
    LONG child_id = convert_child_id(&id);
    BOOL vertical;

    if (child_id == CHILDID_SELF)
        return control_label_get_name(client, id, name);
    if (!scrollbar_valid_child(client, child_id))
        return E_INVALIDARG;

    vertical = (GetWindowLongW(client->hwnd, GWL_STYLE) & SBS_VERT) != 0;
    return acc_load_string(vertical ? vertical_names[child_id] : horizontal_names[child_id], name);
}

static INT scrollbar_get_role(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
        return ROLE_SYSTEM_SCROLLBAR;
    return child_id == 3 ? ROLE_SYSTEM_INDICATOR : ROLE_SYSTEM_PUSHBUTTON;
}

static HRESULT scrollbar_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    SCROLLBARINFO info;

    if (child_id == CHILDID_SELF)
        return client_get_state(client, id, state);
    if (!scrollbar_valid_child(client, child_id))
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }
    if (!scrollbar_get_bar_info(client, &info))
        return win32_error_hresult();

    V_VT(state) = VT_I4;
    V_I4(state) = info.rgstate[child_id];
    if (!IsWindowVisible(client->hwnd))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    if (V_I4(state) & STATE_SYSTEM_INVISIBLE)
        V_I4(state) &= ~STATE_SYSTEM_FOCUSABLE;
    return S_OK;
}

static HRESULT scrollbar_get_value(Client *client, VARIANT id, BSTR *value)
{
    SCROLLINFO info;
    WCHAR text[16];
    LONGLONG span;
    LONG maximum, percent = 0;

    if (convert_child_id(&id) != CHILDID_SELF)
        return DISP_E_MEMBERNOTFOUND;

    memset(&info, 0, sizeof(info));
    info.cbSize = sizeof(info);
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    if (!SendMessageW(client->hwnd, SBM_GETSCROLLINFO, 0, (LPARAM)&info))
        return E_FAIL;

    maximum = info.nMax - max((LONG)info.nPage - 1, 0);
    span = (LONGLONG)maximum - info.nMin;
    if (span > 0)
        percent = (LONG)(((LONGLONG)info.nPos - info.nMin) * 100 / span);
    swprintf(text, ARRAY_SIZE(text), L"%ld", percent);
    *value = SysAllocString(text);
    return *value ? S_OK : E_OUTOFMEMORY;
}

static void scrollbar_part_rect(const SCROLLBARINFO *info, LONG child_id, BOOL vertical, RECT *rect)
{
    LONG line = max(info->dxyLineButton, 0);

    *rect = info->rcScrollBar;
    if (vertical)
    {
        LONG first = rect->top + line;
        LONG last = rect->bottom - line;
        LONG thumb_top = max(first, min(info->xyThumbTop, last));
        LONG thumb_bottom = max(thumb_top, min(info->xyThumbBottom, last));

        switch (child_id)
        {
        case 1: rect->bottom = first; break;
        case 2: rect->top = first; rect->bottom = thumb_top; break;
        case 3: rect->top = thumb_top; rect->bottom = thumb_bottom; break;
        case 4: rect->top = thumb_bottom; rect->bottom = last; break;
        case 5: rect->top = last; break;
        }
    }
    else
    {
        LONG first = rect->left + line;
        LONG last = rect->right - line;
        LONG thumb_top = max(first, min(info->xyThumbTop, last));
        LONG thumb_bottom = max(thumb_top, min(info->xyThumbBottom, last));

        switch (child_id)
        {
        case 1: rect->right = first; break;
        case 2: rect->left = first; rect->right = thumb_top; break;
        case 3: rect->left = thumb_top; rect->right = thumb_bottom; break;
        case 4: rect->left = thumb_bottom; rect->right = last; break;
        case 5: rect->left = last; break;
        }
    }
}

static HRESULT scrollbar_get_location(Client *client, LONG child_id, RECT *rect)
{
    SCROLLBARINFO info;

    if (!scrollbar_valid_child(client, child_id))
        return E_INVALIDARG;
    if (!scrollbar_get_bar_info(client, &info))
        return win32_error_hresult();
    scrollbar_part_rect(&info, child_id, (GetWindowLongW(client->hwnd, GWL_STYLE) & SBS_VERT) != 0, rect);
    return S_OK;
}

static HRESULT scrollbar_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (!scrollbar_valid_child(client, child_id))
        return child_id == CHILDID_SELF ? DISP_E_MEMBERNOTFOUND : E_INVALIDARG;
    if (child_id == 3)
        return DISP_E_MEMBERNOTFOUND;
    return acc_load_string(IDS_ACTION_PRESS, action);
}

static HRESULT scrollbar_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    SCROLLBARINFO info;
    RECT rect;

    if (!scrollbar_valid_child(client, child_id))
        return child_id == CHILDID_SELF ? E_NOINTERFACE : E_INVALIDARG;
    if (child_id == 3)
        return E_NOINTERFACE;
    if (!IsWindowEnabled(client->hwnd))
        return E_NOINTERFACE;
    if (!scrollbar_get_bar_info(client, &info))
        return win32_error_hresult();
    scrollbar_part_rect(&info, child_id, (GetWindowLongW(client->hwnd, GWL_STYLE) & SBS_VERT) != 0, &rect);
    if (rect.right <= rect.left || rect.bottom <= rect.top)
        return E_NOINTERFACE;

    {
        POINT point = {(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2};
        LPARAM coordinates;

        if (!ScreenToClient(client->hwnd, &point))
            return win32_error_hresult();
        coordinates = MAKELPARAM(point.x, point.y);
        if (!PostMessageW(client->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, coordinates))
            return win32_error_hresult();
        if (!PostMessageW(client->hwnd, WM_LBUTTONUP, 0, coordinates))
            return win32_error_hresult();
    }
    return S_OK;
}
#endif

static const win_class_vtbl scrollbar_vtbl = {
    .role = ROLE_SYSTEM_SCROLLBAR,
#ifdef __LIBERNT__
    .get_child_count = scrollbar_get_child_count,
    .get_child = scrollbar_get_child,
    .get_name = scrollbar_get_name,
    .get_role = scrollbar_get_role,
    .get_state = scrollbar_get_state,
    .get_value = scrollbar_get_value,
    .get_location = scrollbar_get_location,
    .get_default_action = scrollbar_get_default_action,
    .do_default_action = scrollbar_do_default_action,
#endif
};
#ifdef __LIBERNT__
#define TRACKBAR_CHILD_BEFORE 1
#define TRACKBAR_CHILD_THUMB 2
#define TRACKBAR_CHILD_AFTER 3

static BOOL trackbar_valid_child(LONG child_id)
{
    return child_id >= TRACKBAR_CHILD_BEFORE && child_id <= TRACKBAR_CHILD_AFTER;
}

static HRESULT trackbar_get_child_count(Client *client, LONG *count)
{
    *count = 3;
    return S_OK;
}

static HRESULT trackbar_get_child(Client *client, LONG child_id, IDispatch **child)
{
    *child = NULL;
    if (!trackbar_valid_child(child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static BOOL trackbar_is_vertical(Client *client)
{
    return (GetWindowLongW(client->hwnd, GWL_STYLE) & TBS_VERT) != 0;
}

static HRESULT trackbar_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);
    BOOL vertical;
    UINT resource;

    if (child_id == CHILDID_SELF)
        return control_label_get_name(client, id, name);
    if (!trackbar_valid_child(child_id))
        return E_INVALIDARG;

    vertical = trackbar_is_vertical(client);
    if (child_id == TRACKBAR_CHILD_THUMB)
        resource = IDS_NC_POSITION;
    else if (child_id == TRACKBAR_CHILD_BEFORE)
        resource = vertical ? IDS_NC_PAGE_UP : IDS_NC_PAGE_LEFT;
    else
        resource = vertical ? IDS_NC_PAGE_DOWN : IDS_NC_PAGE_RIGHT;
    return acc_load_string(resource, name);
}

static INT trackbar_get_role(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
        return ROLE_SYSTEM_SLIDER;
    return child_id == TRACKBAR_CHILD_THUMB ? ROLE_SYSTEM_INDICATOR : ROLE_SYSTEM_PUSHBUTTON;
}

static HRESULT trackbar_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    LONG style;

    if (child_id == CHILDID_SELF)
        return client_get_state(client, id, state);
    if (!trackbar_valid_child(child_id))
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = 0;
    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if (style & WS_DISABLED)
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    if (!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT trackbar_get_value(Client *client, VARIANT id, BSTR *value)
{
    WCHAR text[16];
    LRESULT pos, minimum, maximum;
    LONGLONG percent = 0, span;

    if (convert_child_id(&id) != CHILDID_SELF)
        return DISP_E_MEMBERNOTFOUND;

    pos = SendMessageW(client->hwnd, TBM_GETPOS, 0, 0);
    minimum = SendMessageW(client->hwnd, TBM_GETRANGEMIN, 0, 0);
    maximum = SendMessageW(client->hwnd, TBM_GETRANGEMAX, 0, 0);
    span = (LONGLONG)maximum - minimum;
    if (span > 0)
        percent = ((LONGLONG)pos - minimum) * 100 / span;
    if (GetWindowLongW(client->hwnd, GWL_STYLE) & TBS_REVERSED)
        percent = 100 - percent;
    swprintf(text, ARRAY_SIZE(text), L"%d", (int)percent);
    *value = SysAllocString(text);
    return *value ? S_OK : E_OUTOFMEMORY;
}

static HRESULT trackbar_get_part_rects(Client *client, RECT *channel, RECT *thumb)
{
    LRESULT result;
    HRESULT hr;

    memset(channel, 0, sizeof(*channel));
    memset(thumb, 0, sizeof(*thumb));
    hr = send_struct_message(client->hwnd, TBM_GETCHANNELRECT, 0, channel, sizeof(*channel), TRUE, &result);
    if (FAILED(hr))
        return hr;
    hr = send_struct_message(client->hwnd, TBM_GETTHUMBRECT, 0, thumb, sizeof(*thumb), TRUE, &result);
    if (FAILED(hr))
        return hr;
    MapWindowPoints(client->hwnd, NULL, (POINT *)channel, 2);
    MapWindowPoints(client->hwnd, NULL, (POINT *)thumb, 2);
    return S_OK;
}

static HRESULT trackbar_get_location(Client *client, LONG child_id, RECT *rect)
{
    RECT channel, thumb;
    HRESULT hr;

    if (!trackbar_valid_child(child_id))
        return E_INVALIDARG;
    hr = trackbar_get_part_rects(client, &channel, &thumb);
    if (FAILED(hr))
        return hr;
    if (child_id == TRACKBAR_CHILD_THUMB)
    {
        *rect = thumb;
        return S_OK;
    }

    *rect = channel;
    if (trackbar_is_vertical(client))
    {
        if (child_id == TRACKBAR_CHILD_BEFORE)
            rect->bottom = min(rect->bottom, thumb.top);
        else
            rect->top = max(rect->top, thumb.bottom);
    }
    else
    {
        if (child_id == TRACKBAR_CHILD_BEFORE)
            rect->right = min(rect->right, thumb.left);
        else
            rect->left = max(rect->left, thumb.right);
    }
    return S_OK;
}

static HRESULT trackbar_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
        return S_FALSE;
    if (!trackbar_valid_child(child_id))
        return E_INVALIDARG;
    if (child_id == TRACKBAR_CHILD_THUMB)
        return S_FALSE;
    return acc_load_string(IDS_ACTION_PRESS, action);
}

static HRESULT trackbar_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    POINT point;
    RECT rect;
    HRESULT hr;

    if (!trackbar_valid_child(child_id))
        return child_id == CHILDID_SELF ? E_NOINTERFACE : E_INVALIDARG;
    if (child_id == TRACKBAR_CHILD_THUMB || !IsWindowEnabled(client->hwnd))
        return E_NOINTERFACE;
    hr = trackbar_get_location(client, child_id, &rect);
    if (FAILED(hr))
        return hr;
    if (rect.right <= rect.left || rect.bottom <= rect.top)
        return E_NOINTERFACE;

    point.x = (rect.left + rect.right) / 2;
    point.y = (rect.top + rect.bottom) / 2;
    if (!ScreenToClient(client->hwnd, &point))
        return win32_error_hresult();
    if (!PostMessageW(client->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
            !PostMessageW(client->hwnd, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)))
        return win32_error_hresult();
    return S_OK;
}
#endif

#ifdef __LIBERNT__
#define UPDOWN_CHILD_MORE 1
#define UPDOWN_CHILD_LESS 2

static BOOL updown_valid_child(LONG child_id)
{
    return child_id == UPDOWN_CHILD_MORE || child_id == UPDOWN_CHILD_LESS;
}

static HRESULT updown_get_child_count(Client *client, LONG *count)
{
    *count = 2;
    return S_OK;
}

static HRESULT updown_get_child(Client *client, LONG child_id, IDispatch **child)
{
    *child = NULL;
    if (!updown_valid_child(child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT updown_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
        return win_get_name(client->hwnd, name);
    if (!updown_valid_child(child_id))
        return E_INVALIDARG;
    return acc_load_string(child_id == UPDOWN_CHILD_MORE ? IDS_UPDOWN_MORE : IDS_UPDOWN_LESS, name);
}

static INT updown_get_role(Client *client, VARIANT id)
{
    return convert_child_id(&id) == CHILDID_SELF ? ROLE_SYSTEM_SPINBUTTON : ROLE_SYSTEM_PUSHBUTTON;
}

static HRESULT updown_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    LONG style;

    if (child_id != CHILDID_SELF && !updown_valid_child(child_id))
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = 0;
    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if (style & WS_DISABLED)
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    if (!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT updown_get_value(Client *client, VARIANT id, BSTR *value)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && !updown_valid_child(child_id))
        return E_INVALIDARG;
    return DISP_E_MEMBERNOTFOUND;
}

static HRESULT updown_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && !updown_valid_child(child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT updown_get_location(Client *client, LONG child_id, RECT *rect)
{
    LONG width, height;

    if (!updown_valid_child(child_id))
        return E_INVALIDARG;
    if (!GetClientRect(client->hwnd, rect))
        return E_FAIL;
    MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    width = rect->right - rect->left;
    height = rect->bottom - rect->top;
    if (GetWindowLongW(client->hwnd, GWL_STYLE) & UDS_HORZ)
    {
        if (child_id == UPDOWN_CHILD_MORE)
            rect->left += width / 2;
        else
            rect->right -= width / 2;
    }
    else
    {
        if (child_id == UPDOWN_CHILD_MORE)
            rect->bottom -= height / 2;
        else
            rect->top += height / 2;
    }
    return S_OK;
}
#endif

#ifdef __LIBERNT__
static LONG statusbar_part_count(Client *client)
{
    LRESULT count = SendMessageW(client->hwnd, SB_GETPARTS, 0, 0);

    return count < 0 ? 0 : (LONG)count;
}

static BOOL statusbar_valid_child(Client *client, LONG child_id)
{
    return child_id > 0 && child_id <= statusbar_part_count(client);
}

static HRESULT statusbar_get_child_count(Client *client, LONG *count)
{
    *count = statusbar_part_count(client);
    return S_OK;
}

static HRESULT statusbar_get_child(Client *client, LONG child_id, IDispatch **child)
{
    *child = NULL;
    if (!statusbar_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT statusbar_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);
    WCHAR text[260];
    LRESULT result = 0;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
        return S_FALSE;
    if (!statusbar_valid_child(client, child_id))
        return E_INVALIDARG;

    memset(text, 0, sizeof(text));
    hr = send_struct_message(client->hwnd, SB_GETTEXTW, child_id - 1, text, sizeof(text), TRUE, &result);
    if (FAILED(hr))
        return hr;
    text[ARRAY_SIZE(text) - 1] = 0;
    if (!text[0])
        return S_FALSE;
    *name = SysAllocString(text);
    return *name ? S_OK : E_OUTOFMEMORY;
}

static INT statusbar_get_role(Client *client, VARIANT id)
{
    return convert_child_id(&id) == CHILDID_SELF ? ROLE_SYSTEM_STATUSBAR : ROLE_SYSTEM_STATICTEXT;
}

static HRESULT statusbar_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    LONG style;

    if (child_id == CHILDID_SELF)
        return client_get_state(client, id, state);
    if (!statusbar_valid_child(client, child_id))
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = 0;
    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if (style & WS_DISABLED)
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    if (!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT statusbar_get_value(Client *client, VARIANT id, BSTR *value)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && !statusbar_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT statusbar_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && !statusbar_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT statusbar_get_location(Client *client, LONG child_id, RECT *rect)
{
    LRESULT result = 0;

    if (!statusbar_valid_child(client, child_id))
        return E_INVALIDARG;
    memset(rect, 0, sizeof(*rect));
    if (FAILED(send_struct_message(client->hwnd, SB_GETRECT, child_id - 1, rect,
            sizeof(*rect), TRUE, &result)) || !result)
        return E_FAIL;
    MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}
#endif

static const win_class_vtbl statusbar_vtbl = {
    .role = ROLE_SYSTEM_STATUSBAR,
#ifdef __LIBERNT__
    .get_child_count = statusbar_get_child_count,
    .get_child = statusbar_get_child,
    .get_name = statusbar_get_name,
    .get_role = statusbar_get_role,
    .get_state = statusbar_get_state,
    .get_value = statusbar_get_value,
    .get_default_action = statusbar_get_default_action,
    .get_location = statusbar_get_location,
#endif
};
#ifdef __LIBERNT__
static LONG toolbar_button_count(Client *client)
{
    LRESULT count = SendMessageW(client->hwnd, TB_BUTTONCOUNT, 0, 0);

    return count < 0 ? 0 : (LONG)count;
}

static BOOL toolbar_valid_child(Client *client, LONG child_id)
{
    return child_id > 0 && child_id <= toolbar_button_count(client);
}

static HRESULT toolbar_get_button(Client *client, LONG child_id, TBBUTTON *button)
{
    LRESULT result = 0;
    HRESULT hr;

    if (!toolbar_valid_child(client, child_id))
        return E_INVALIDARG;
    memset(button, 0, sizeof(*button));
    hr = send_struct_message(client->hwnd, TB_GETBUTTON, child_id - 1, button,
            sizeof(*button), TRUE, &result);
    if (FAILED(hr))
        return hr;
    return result ? S_OK : E_FAIL;
}

static HRESULT toolbar_get_child_count(Client *client, LONG *count)
{
    *count = toolbar_button_count(client);
    return S_OK;
}

static HRESULT toolbar_get_child(Client *client, LONG child_id, IDispatch **child)
{
    *child = NULL;
    if (!toolbar_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT toolbar_get_button_text(Client *client, int command, BSTR *name)
{
    DWORD_PTR length_result = 0;
    WCHAR *text;
    LRESULT result = 0;
    SIZE_T chars;
    HRESULT hr;
    UINT i, len;

    *name = NULL;
    if (!SendMessageTimeoutW(client->hwnd, TB_GETBUTTONTEXTW, command, 0,
            SMTO_ABORTIFHUNG, 5000, &length_result))
        return win32_error_hresult();
    if ((LRESULT)length_result == -1)
        return E_FAIL;
    if (!length_result)
        return S_FALSE;

    chars = (SIZE_T)length_result + 1;
    text = calloc(chars, sizeof(*text));
    if (!text)
        return E_OUTOFMEMORY;
    hr = send_struct_message(client->hwnd, TB_GETBUTTONTEXTW, command, text,
            chars * sizeof(*text), TRUE, &result);
    if (SUCCEEDED(hr) && result != -1 && result)
    {
        text[chars - 1] = 0;
        len = lstrlenW(text);
        for (i = 0; i < len; i++)
        {
            if (text[i] == '&')
            {
                len--;
                memmove(text + i, text + i + 1, (len - i) * sizeof(*text));
                break;
            }
        }
        *name = SysAllocStringLen(text, len);
        if (!*name)
            hr = E_OUTOFMEMORY;
    }
    else if (SUCCEEDED(hr))
        hr = result == -1 ? E_FAIL : S_FALSE;
    free(text);
    return hr;
}

static HRESULT toolbar_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);
    TBBUTTON button;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
        return win_get_name(client->hwnd, name);
    hr = toolbar_get_button(client, child_id, &button);
    if (FAILED(hr))
        return hr;
    return toolbar_get_button_text(client, button.idCommand, name);
}

static INT toolbar_get_role(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    TBBUTTON button;

    if (child_id == CHILDID_SELF)
        return ROLE_SYSTEM_TOOLBAR;
    if (FAILED(toolbar_get_button(client, child_id, &button)))
        return ROLE_SYSTEM_PUSHBUTTON;
    return button.fsStyle & BTNS_SEP ? ROLE_SYSTEM_SEPARATOR : ROLE_SYSTEM_PUSHBUTTON;
}

static HRESULT toolbar_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    TBBUTTON button;
    LONG style;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
        return client_get_state(client, id, state);
    hr = toolbar_get_button(client, child_id, &button);
    if (FAILED(hr))
    {
        V_VT(state) = VT_EMPTY;
        return hr;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = 0;
    if (!(button.fsState & TBSTATE_ENABLED))
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    if (button.fsState & TBSTATE_HIDDEN)
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if (style & WS_DISABLED)
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    if (!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT toolbar_get_value(Client *client, VARIANT id, BSTR *value)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && !toolbar_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT toolbar_get_location(Client *client, LONG child_id, RECT *rect)
{
    TBBUTTON button;
    LRESULT result = 0;
    HRESULT hr;

    hr = toolbar_get_button(client, child_id, &button);
    if (FAILED(hr))
        return hr;
    memset(rect, 0, sizeof(*rect));
    hr = send_struct_message(client->hwnd, TB_GETRECT, button.idCommand, rect,
            sizeof(*rect), TRUE, &result);
    if (FAILED(hr))
        return hr;
    if (!result)
        return E_FAIL;
    MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}

static HRESULT toolbar_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);
    TBBUTTON button;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
        return S_FALSE;
    hr = toolbar_get_button(client, child_id, &button);
    if (FAILED(hr))
        return hr;
    if (button.fsStyle & BTNS_SEP)
        return DISP_E_MEMBERNOTFOUND;
    return acc_load_string(button.fsStyle & BTNS_DROPDOWN ? IDS_ACTION_OPEN : IDS_ACTION_PRESS, action);
}

static HRESULT toolbar_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    TBBUTTON button;
    POINT point;
    RECT rect;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
        return E_NOINTERFACE;
    hr = toolbar_get_button(client, child_id, &button);
    if (FAILED(hr))
        return hr;
    if ((button.fsStyle & BTNS_SEP) || !(button.fsState & TBSTATE_ENABLED) ||
            !IsWindowEnabled(client->hwnd))
        return E_NOINTERFACE;
    hr = toolbar_get_location(client, child_id, &rect);
    if (FAILED(hr))
        return hr;

    point.x = (rect.left + rect.right) / 2;
    point.y = (rect.top + rect.bottom) / 2;
    if (!ScreenToClient(client->hwnd, &point))
        return win32_error_hresult();
    if (!PostMessageW(client->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
            !PostMessageW(client->hwnd, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)))
        return win32_error_hresult();
    return S_OK;
}
#endif

static const win_class_vtbl toolbar_vtbl = {
    .role = ROLE_SYSTEM_TOOLBAR,
#ifdef __LIBERNT__
    .get_child_count = toolbar_get_child_count,
    .get_child = toolbar_get_child,
    .get_name = toolbar_get_name,
    .get_role = toolbar_get_role,
    .get_state = toolbar_get_state,
    .get_value = toolbar_get_value,
    .get_location = toolbar_get_location,
    .get_default_action = toolbar_get_default_action,
    .do_default_action = toolbar_do_default_action,
#endif
};
#ifdef __LIBERNT__
static HRESULT progress_get_value(Client *client, VARIANT id, BSTR *value)
{
    WCHAR text[16];
    LRESULT pos, minimum, maximum;
    LONGLONG percent = 0, span;

    if (convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;
    pos = SendMessageW(client->hwnd, PBM_GETPOS, 0, 0);
    minimum = SendMessageW(client->hwnd, PBM_GETRANGE, TRUE, 0);
    maximum = SendMessageW(client->hwnd, PBM_GETRANGE, FALSE, 0);
    span = (LONGLONG)maximum - minimum;
    if (span > 0)
        percent = ((LONGLONG)pos - minimum) * 100 / span;
    percent = min(max(percent, 0), 100);
    swprintf(text, ARRAY_SIZE(text), L"%d%%", (int)percent);
    *value = SysAllocString(text);
    return *value ? S_OK : E_OUTOFMEMORY;
}

static HRESULT progress_get_state(Client *client, VARIANT id, VARIANT *state)
{
    HRESULT hr = client_get_state(client, id, state);

    if (SUCCEEDED(hr) && V_VT(state) == VT_I4)
        V_I4(state) |= STATE_SYSTEM_READONLY;
    return hr;
}
#endif

static const win_class_vtbl progress_vtbl = {
    .role = ROLE_SYSTEM_PROGRESSBAR,
    .get_name = control_label_get_name,
#ifdef __LIBERNT__
    .get_state = progress_get_state,
    .get_value = progress_get_value,
#endif
};
#ifdef __LIBERNT__
static void hotkey_append_text(WCHAR *text, SIZE_T chars, const WCHAR *suffix)
{
    static const WCHAR separator[] = L" + ";
    SIZE_T length = lstrlenW(text);
    SIZE_T suffix_length = lstrlenW(suffix);
    SIZE_T separator_length = length ? ARRAY_SIZE(separator) - 1 : 0;

    if (!suffix_length || length + separator_length + suffix_length + 1 > chars)
        return;
    if (separator_length)
        lstrcatW(text, separator);
    lstrcatW(text, suffix);
}

static void hotkey_append_key_name(WCHAR *text, SIZE_T chars, UINT key, LPARAM key_flags)
{
    WCHAR name[64];
    LONG scan;

    scan = (LONG)MapVirtualKeyW(key, 0);
    if (!scan)
        return;
    memset(name, 0, sizeof(name));
    if (!GetKeyNameTextW((scan << 16) | key_flags, name, ARRAY_SIZE(name)))
        return;
    hotkey_append_text(text, chars, name);
}

static HRESULT hotkey_get_value(Client *client, VARIANT id, BSTR *value)
{
    WCHAR text[256];
    LRESULT hotkey;
    UINT key, modifiers;

    if (convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;
    hotkey = SendMessageW(client->hwnd, HKM_GETHOTKEY, 0, 0);
    key = LOBYTE(LOWORD(hotkey));
    modifiers = HIBYTE(LOWORD(hotkey));
    if (!key)
        return acc_load_string(IDS_HOTKEY_NONE, value);

    text[0] = 0;
    if (modifiers & HOTKEYF_CONTROL)
        hotkey_append_key_name(text, ARRAY_SIZE(text), VK_CONTROL, 0);
    if (modifiers & HOTKEYF_SHIFT)
        hotkey_append_key_name(text, ARRAY_SIZE(text), VK_SHIFT, 0);
    if (modifiers & HOTKEYF_ALT)
        hotkey_append_key_name(text, ARRAY_SIZE(text), VK_MENU, 0);
    hotkey_append_key_name(text, ARRAY_SIZE(text), key, modifiers & HOTKEYF_EXT ? 0x01000000 : 0);
    if (!text[0])
        return S_FALSE;
    *value = SysAllocString(text);
    return *value ? S_OK : E_OUTOFMEMORY;
}
#endif

static const win_class_vtbl hotkey_vtbl = {
    .role = ROLE_SYSTEM_HOTKEYFIELD,
    .get_name = control_label_get_name,
#ifdef __LIBERNT__
    .get_value = hotkey_get_value,
#endif
};

#ifdef __LIBERNT__
static LONG header_item_count(Client *client)
{
    LRESULT count = SendMessageW(client->hwnd, HDM_GETITEMCOUNT, 0, 0);

    return count < 0 ? 0 : (LONG)count;
}

static BOOL header_valid_child(Client *client, LONG child_id)
{
    return child_id > 0 && child_id <= header_item_count(client);
}

static HRESULT header_get_child_count(Client *client, LONG *count)
{
    *count = header_item_count(client);
    return S_OK;
}

static HRESULT header_get_child(Client *client, LONG child_id, IDispatch **child)
{
    *child = NULL;
    if (!header_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT header_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);
    WCHAR text[260];
    HDITEMW item;

    if (child_id == CHILDID_SELF)
        return acc_load_string(IDS_CONTROL_HEADER, name);
    if (!header_valid_child(client, child_id))
        return E_INVALIDARG;

    memset(&item, 0, sizeof(item));
    item.mask = HDI_TEXT;
    item.pszText = text;
    item.cchTextMax = ARRAY_SIZE(text);
    text[0] = 0;
    {
        LRESULT result = 0;

        if (FAILED(send_text_in_struct_message(client->hwnd, HDM_GETITEMW, child_id - 1,
                &item, sizeof(item), offsetof(HDITEMW, pszText), text, ARRAY_SIZE(text), &result)) || !result)
            return E_FAIL;
    }
    if (!text[0])
        return S_FALSE;
    *name = SysAllocString(text);
    return *name ? S_OK : E_OUTOFMEMORY;
}

static INT header_get_role(Client *client, VARIANT id)
{
    return convert_child_id(&id) == CHILDID_SELF ? ROLE_SYSTEM_LIST : ROLE_SYSTEM_COLUMNHEADER;
}

static HRESULT header_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    LONG style;

    if (child_id != CHILDID_SELF && !header_valid_child(client, child_id))
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = STATE_SYSTEM_READONLY | STATE_SYSTEM_FOCUSABLE | STATE_SYSTEM_SELECTABLE;
    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if (style & WS_DISABLED)
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    if (!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT header_get_value(Client *client, VARIANT id, BSTR *value)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && !header_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT header_get_location(Client *client, LONG child_id, RECT *rect)
{
    LRESULT result = 0;

    if (!header_valid_child(client, child_id))
        return E_INVALIDARG;
    memset(rect, 0, sizeof(*rect));
    if (FAILED(send_struct_message(client->hwnd, HDM_GETITEMRECT, child_id - 1, rect,
            sizeof(*rect), TRUE, &result)) || !result)
        return E_FAIL;
    MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}

static BOOL header_is_listview_header(Client *client)
{
    WCHAR class_name[64];
    HWND parent = GetParent(client->hwnd);

    return parent && RealGetWindowClassW(parent, class_name, ARRAY_SIZE(class_name)) &&
            !lstrcmpiW(class_name, WC_LISTVIEWW);
}

static HRESULT header_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
        return S_FALSE;
    if (!header_valid_child(client, child_id))
        return E_INVALIDARG;
    if (!header_is_listview_header(client))
        return DISP_E_MEMBERNOTFOUND;
    return acc_load_string(IDS_ACTION_CLICK, action);
}

static HRESULT header_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    POINT point;
    RECT rect;
    HRESULT hr;

    if (!header_valid_child(client, child_id))
        return child_id == CHILDID_SELF ? E_NOINTERFACE : E_INVALIDARG;
    if (!header_is_listview_header(client) || !IsWindowEnabled(client->hwnd))
        return E_NOINTERFACE;
    hr = header_get_location(client, child_id, &rect);
    if (FAILED(hr))
        return hr;

    point.x = (rect.left + rect.right) / 2;
    point.y = (rect.top + rect.bottom) / 2;
    if (!ScreenToClient(client->hwnd, &point))
        return win32_error_hresult();
    if (!PostMessageW(client->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
            !PostMessageW(client->hwnd, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)))
        return win32_error_hresult();
    return S_OK;
}
#endif

static const win_class_vtbl header_vtbl = {
    .role = ROLE_SYSTEM_LIST,
#ifdef __LIBERNT__
    .get_child_count = header_get_child_count,
    .get_child = header_get_child,
    .get_name = header_get_name,
    .get_role = header_get_role,
    .get_state = header_get_state,
    .get_value = header_get_value,
    .get_location = header_get_location,
    .get_default_action = header_get_default_action,
    .do_default_action = header_do_default_action,
#endif
};
static const win_class_vtbl trackbar_vtbl = {
    .role = ROLE_SYSTEM_SLIDER,
    .get_name = trackbar_get_name,
    .get_child_count = trackbar_get_child_count,
    .get_child = trackbar_get_child,
    .get_role = trackbar_get_role,
    .get_state = trackbar_get_state,
    .get_value = trackbar_get_value,
    .get_location = trackbar_get_location,
    .get_default_action = trackbar_get_default_action,
    .do_default_action = trackbar_do_default_action,
};
static const win_class_vtbl updown_vtbl = {
    .role = ROLE_SYSTEM_SPINBUTTON,
    .get_child_count = updown_get_child_count,
    .get_child = updown_get_child,
    .get_name = updown_get_name,
    .get_role = updown_get_role,
    .get_state = updown_get_state,
    .get_location = updown_get_location,
    .get_value = updown_get_value,
    .get_default_action = updown_get_default_action,
};
#ifdef __LIBERNT__
#define TREEVIEW_TEXT_CHARS 2000

static HTREEITEM treeview_item_from_child_id(Client *client, LONG child_id)
{
    if (child_id <= 0)
        return NULL;
    return (HTREEITEM)SendMessageW(client->hwnd, TVM_MAPACCIDTOHTREEITEM, child_id, 0);
}

static BOOL treeview_valid_child(Client *client, LONG child_id)
{
    return treeview_item_from_child_id(client, child_id) != NULL;
}

static HRESULT treeview_get_child_count(Client *client, LONG *count)
{
    LRESULT value = SendMessageW(client->hwnd, TVM_GETCOUNT, 0, 0);

    *count = value < 0 ? 0 : (LONG)value;
    return S_OK;
}

static HRESULT treeview_get_child(Client *client, LONG child_id, IDispatch **child)
{
    *child = NULL;
    if (!treeview_valid_child(client, child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT treeview_get_item(Client *client, HTREEITEM item_handle, UINT mask, TVITEMW *item)
{
    LRESULT result = 0;
    HRESULT hr;

    memset(item, 0, sizeof(*item));
    item->mask = mask;
    item->hItem = item_handle;
    hr = send_struct_message(client->hwnd, TVM_GETITEMW, 0, item, sizeof(*item), TRUE, &result);
    if (FAILED(hr))
        return hr;
    return result ? S_OK : E_FAIL;
}

static HRESULT treeview_get_item_text(Client *client, HTREEITEM item_handle, BSTR *text)
{
    WCHAR buffer[TREEVIEW_TEXT_CHARS];
    LRESULT result = 0;
    TVITEMW item;
    HRESULT hr;

    memset(&item, 0, sizeof(item));
    memset(buffer, 0, sizeof(buffer));
    item.mask = TVIF_TEXT;
    item.hItem = item_handle;
    item.pszText = buffer;
    item.cchTextMax = ARRAY_SIZE(buffer);
    hr = send_text_in_struct_message(client->hwnd, TVM_GETITEMW, 0, &item, sizeof(item),
            offsetof(TVITEMW, pszText), buffer, ARRAY_SIZE(buffer), &result);
    if (FAILED(hr))
        return hr;
    if (!result)
        return E_FAIL;

    *text = SysAllocString(buffer);
    return *text ? S_OK : E_OUTOFMEMORY;
}

static HRESULT treeview_get_item_rect(Client *client, HTREEITEM item_handle, RECT *rect, BOOL *visible)
{
    LRESULT result = 0;
    HRESULT hr;

    memset(rect, 0, sizeof(*rect));
    memcpy(rect, &item_handle, sizeof(item_handle));
    hr = send_struct_message(client->hwnd, TVM_GETITEMRECT, TRUE, rect, sizeof(*rect), TRUE, &result);
    if (FAILED(hr))
        return hr;
    *visible = result != 0;
    if (!*visible)
    {
        memset(rect, 0, sizeof(*rect));
        return S_OK;
    }
    MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}

static HRESULT treeview_get_item_depth(Client *client, HTREEITEM item_handle, LONG *depth)
{
    LONG level = 0;

    while (level < 256)
    {
        item_handle = (HTREEITEM)SendMessageW(client->hwnd, TVM_GETNEXTITEM, TVGN_PARENT,
                (LPARAM)item_handle);
        if (!item_handle)
        {
            *depth = level;
            return S_OK;
        }
        level++;
    }
    return E_FAIL;
}

static HRESULT treeview_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);
    HTREEITEM item_handle;

    if (child_id == CHILDID_SELF)
        return control_label_get_name(client, id, name);
    item_handle = treeview_item_from_child_id(client, child_id);
    if (!item_handle)
        return E_INVALIDARG;
    return treeview_get_item_text(client, item_handle, name);
}

static INT treeview_get_role(Client *client, VARIANT id)
{
    return convert_child_id(&id) == CHILDID_SELF ? ROLE_SYSTEM_OUTLINE : ROLE_SYSTEM_OUTLINEITEM;
}

static HRESULT treeview_get_value(Client *client, VARIANT id, BSTR *value)
{
    WCHAR text[16];
    LONG child_id = convert_child_id(&id), depth;
    HTREEITEM item_handle;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
        return DISP_E_MEMBERNOTFOUND;
    item_handle = treeview_item_from_child_id(client, child_id);
    if (!item_handle)
        return E_INVALIDARG;
    hr = treeview_get_item_depth(client, item_handle, &depth);
    if (FAILED(hr))
        return hr;
    swprintf(text, ARRAY_SIZE(text), L"%ld", depth);
    *value = SysAllocString(text);
    return *value ? S_OK : E_OUTOFMEMORY;
}

static HRESULT treeview_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    HTREEITEM item_handle;
    LRESULT item_state;
    TVITEMW item;
    DWORD style;
    RECT rect;
    BOOL visible = FALSE;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
        return client_get_state(client, id, state);
    item_handle = treeview_item_from_child_id(client, child_id);
    if (!item_handle)
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = STATE_SYSTEM_FOCUSABLE | STATE_SYSTEM_SELECTABLE;
    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if (style & WS_DISABLED)
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    if (!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;

    item_state = SendMessageW(client->hwnd, TVM_GETITEMSTATE, (WPARAM)item_handle,
            TVIS_SELECTED | TVIS_EXPANDED);
    if (item_state & TVIS_SELECTED)
    {
        V_I4(state) |= STATE_SYSTEM_SELECTED;
        if (GetFocus() == client->hwnd)
            V_I4(state) |= STATE_SYSTEM_FOCUSED;
    }
    if (item_state & TVIS_EXPANDED)
        V_I4(state) |= STATE_SYSTEM_EXPANDED;
    else if (SUCCEEDED(treeview_get_item(client, item_handle, TVIF_CHILDREN, &item)) && item.cChildren > 0)
        V_I4(state) |= STATE_SYSTEM_COLLAPSED;

    hr = treeview_get_item_rect(client, item_handle, &rect, &visible);
    if (SUCCEEDED(hr) && !visible)
        V_I4(state) |= STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN;
    return S_OK;
}

static HRESULT treeview_get_location(Client *client, LONG child_id, RECT *rect)
{
    HTREEITEM item_handle = treeview_item_from_child_id(client, child_id);
    BOOL visible = FALSE;

    if (!item_handle)
        return E_INVALIDARG;
    return treeview_get_item_rect(client, item_handle, rect, &visible);
}

static HRESULT treeview_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);
    HTREEITEM item_handle;
    LRESULT item_state;
    TVITEMW item;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
    {
        *action = SysAllocString(L"");
        return *action ? S_OK : E_OUTOFMEMORY;
    }
    item_handle = treeview_item_from_child_id(client, child_id);
    if (!item_handle)
        return E_INVALIDARG;
    hr = treeview_get_item(client, item_handle, TVIF_CHILDREN, &item);
    if (FAILED(hr))
        return hr;
    if (item.cChildren <= 0)
        return DISP_E_MEMBERNOTFOUND;

    item_state = SendMessageW(client->hwnd, TVM_GETITEMSTATE, (WPARAM)item_handle, TVIS_EXPANDED);
    return acc_load_string(item_state & TVIS_EXPANDED ? IDS_ACTION_COLLAPSE : IDS_ACTION_EXPAND, action);
}

static HRESULT treeview_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    HTREEITEM item_handle;
    LRESULT item_state, result;
    TVITEMW item;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
        return E_NOINTERFACE;
    item_handle = treeview_item_from_child_id(client, child_id);
    if (!item_handle)
        return E_INVALIDARG;
    if (!IsWindowEnabled(client->hwnd))
        return E_NOINTERFACE;
    hr = treeview_get_item(client, item_handle, TVIF_CHILDREN, &item);
    if (FAILED(hr))
        return hr;
    if (item.cChildren <= 0)
        return E_NOINTERFACE;

    item_state = SendMessageW(client->hwnd, TVM_GETITEMSTATE, (WPARAM)item_handle, TVIS_EXPANDED);
    result = SendMessageW(client->hwnd, TVM_EXPAND, item_state & TVIS_EXPANDED ? TVE_COLLAPSE : TVE_EXPAND,
            (LPARAM)item_handle);
    return result ? S_OK : E_FAIL;
}

static HRESULT treeview_get_acc_selection(Client *client, VARIANT *selection)
{
    HTREEITEM selected = (HTREEITEM)SendMessageW(client->hwnd, TVM_GETNEXTITEM, TVGN_CARET, 0);
    LRESULT child_id;

    VariantInit(selection);
    if (!selected)
        return S_OK;
    child_id = SendMessageW(client->hwnd, TVM_MAPHTREEITEMTOACCID, (WPARAM)selected, 0);
    if (!child_id)
        return S_OK;
    V_VT(selection) = VT_I4;
    V_I4(selection) = child_id;
    return S_OK;
}

static HRESULT treeview_acc_select(Client *client, LONG child_id, LONG flags)
{
    HTREEITEM item_handle = treeview_item_from_child_id(client, child_id);
    LRESULT result;

    if (!item_handle)
        return E_INVALIDARG;
    if (flags & SELFLAG_REMOVESELECTION)
        return E_INVALIDARG;
    if (!(flags & (SELFLAG_TAKESELECTION | SELFLAG_ADDSELECTION)))
        return S_OK;
    result = SendMessageW(client->hwnd, TVM_SELECTITEM, TVGN_CARET, (LPARAM)item_handle);
    return result ? S_OK : E_FAIL;
}
#endif

static const win_class_vtbl treeview_vtbl = {
    .role = ROLE_SYSTEM_OUTLINE,
#ifndef __LIBERNT__
    .get_name = control_label_get_name,
#endif
#ifdef __LIBERNT__
    .get_name = treeview_get_name,
    .get_child_count = treeview_get_child_count,
    .get_child = treeview_get_child,
    .get_role = treeview_get_role,
    .get_state = treeview_get_state,
    .get_value = treeview_get_value,
    .get_location = treeview_get_location,
    .get_default_action = treeview_get_default_action,
    .do_default_action = treeview_do_default_action,
    .get_acc_selection = treeview_get_acc_selection,
    .acc_select = treeview_acc_select,
#endif
};
#ifdef __LIBERNT__
#define MONTHCAL_CHILD_NEXT 1
#define MONTHCAL_CHILD_PREV 2
#define MONTHCAL_CHILD_TODAY 3

static BOOL monthcal_has_today(Client *client)
{
    return !(GetWindowLongW(client->hwnd, GWL_STYLE) & MCS_NOTODAY);
}

static LONG monthcal_first_calendar_child(Client *client)
{
    return monthcal_has_today(client) ? MONTHCAL_CHILD_TODAY + 1 : MONTHCAL_CHILD_TODAY;
}

static LONG monthcal_child_count_value(Client *client)
{
    return monthcal_first_calendar_child(client) - 1 + monthcalpart_calendar_count(client->hwnd);
}

static BOOL monthcal_valid_child(Client *client, LONG child_id)
{
    return child_id >= MONTHCAL_CHILD_NEXT && child_id <= monthcal_child_count_value(client);
}

static BOOL monthcal_is_simple_child(Client *client, LONG child_id)
{
    return child_id >= MONTHCAL_CHILD_NEXT && child_id < monthcal_first_calendar_child(client);
}

static HRESULT monthcal_empty_string(BSTR *out)
{
    *out = SysAllocString(L"");
    return *out ? S_OK : E_OUTOFMEMORY;
}

static HRESULT monthcal_get_child_count(Client *client, LONG *count)
{
    *count = monthcal_child_count_value(client);
    return S_OK;
}

static HRESULT monthcal_get_child(Client *client, LONG child_id, IDispatch **child)
{
    LONG first_calendar = monthcal_first_calendar_child(client);

    *child = NULL;
    if (!monthcal_valid_child(client, child_id))
        return E_INVALIDARG;
    if (monthcal_is_simple_child(client, child_id))
        return S_FALSE;
    return create_monthcalpart_object(client->hwnd, 0, child_id - first_calendar, 0,
            &IID_IDispatch, (void **)child);
}

static HRESULT monthcal_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
    {
        HWND label = GetWindow(client->hwnd, GW_HWNDPREV);

        if (label && window_is_text_label(label))
            return win_get_name(label, name);
        return acc_load_string(IDS_MONTHCAL_CONTROL, name);
    }
    if (!monthcal_valid_child(client, child_id) || !monthcal_is_simple_child(client, child_id))
        return E_INVALIDARG;
    if (child_id == MONTHCAL_CHILD_NEXT)
        return acc_load_string(IDS_MONTHCAL_NEXT, name);
    if (child_id == MONTHCAL_CHILD_PREV)
        return acc_load_string(IDS_MONTHCAL_PREV, name);
    return acc_load_string(IDS_MONTHCAL_TODAY, name);
}

static INT monthcal_get_role(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF && monthcal_is_simple_child(client, child_id))
        return ROLE_SYSTEM_PUSHBUTTON;
    return ROLE_SYSTEM_CLIENT;
}

static HRESULT monthcal_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    LONG style;

    if (child_id != CHILDID_SELF &&
            (!monthcal_valid_child(client, child_id) || !monthcal_is_simple_child(client, child_id)))
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    V_VT(state) = VT_I4;
    V_I4(state) = 0;
    style = GetWindowLongW(client->hwnd, GWL_STYLE);
    if (style & WS_DISABLED)
        V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
    if (!(style & WS_VISIBLE))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT monthcal_get_value(Client *client, VARIANT id, BSTR *value)
{
    LONG child_id = convert_child_id(&id);

    if (child_id != CHILDID_SELF)
    {
        if (!monthcal_valid_child(client, child_id) || !monthcal_is_simple_child(client, child_id))
            return E_INVALIDARG;
        return DISP_E_MEMBERNOTFOUND;
    }
    return monthcal_empty_string(value);
}

static HRESULT monthcal_get_part_rect(Client *client, DWORD part, RECT *rect)
{
    MCGRIDINFO info;
    HRESULT hr;

    hr = monthcalpart_grid_info(client->hwnd, part, 0, 0, 0, MCGIF_RECT, NULL, 0, &info);
    if (FAILED(hr))
        return hr;
    *rect = info.rc;
    MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}

static HRESULT monthcal_get_location(Client *client, LONG child_id, RECT *rect)
{
    if (child_id == CHILDID_SELF)
        return monthcal_get_part_rect(client, MCGIP_CALENDARCONTROL, rect);
    if (!monthcal_valid_child(client, child_id) || !monthcal_is_simple_child(client, child_id))
        return E_INVALIDARG;
    if (child_id == MONTHCAL_CHILD_NEXT)
        return monthcal_get_part_rect(client, MCGIP_NEXT, rect);
    if (child_id == MONTHCAL_CHILD_PREV)
        return monthcal_get_part_rect(client, MCGIP_PREV, rect);
    return monthcal_get_part_rect(client, MCGIP_FOOTER, rect);
}

static HRESULT monthcal_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
        return monthcal_empty_string(action);
    if (!monthcal_valid_child(client, child_id) || !monthcal_is_simple_child(client, child_id))
        return E_INVALIDARG;
    return acc_load_string(IDS_ACTION_CLICK, action);
}

static HRESULT monthcal_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    POINT point;
    RECT rect;
    HRESULT hr;

    if (!monthcal_valid_child(client, child_id) || !monthcal_is_simple_child(client, child_id))
        return E_INVALIDARG;
    if (!IsWindowEnabled(client->hwnd))
        return E_NOINTERFACE;
    hr = monthcal_get_location(client, child_id, &rect);
    if (FAILED(hr))
        return hr;
    if (rect.right <= rect.left || rect.bottom <= rect.top)
        return E_NOINTERFACE;

    point.x = (rect.left + rect.right) / 2;
    point.y = (rect.top + rect.bottom) / 2;
    if (!ScreenToClient(client->hwnd, &point))
        return win32_error_hresult();
    if (!PostMessageW(client->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
            !PostMessageW(client->hwnd, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)))
        return win32_error_hresult();
    return S_OK;
}

static HRESULT monthcal_get_acc_selection(Client *client, VARIANT *selection)
{
    VariantInit(selection);
    return S_OK;
}

static const win_class_vtbl monthcal_vtbl = {
    .role = ROLE_SYSTEM_CLIENT,
    .get_child_count = monthcal_get_child_count,
    .get_child = monthcal_get_child,
    .get_name = monthcal_get_name,
    .get_role = monthcal_get_role,
    .get_state = monthcal_get_state,
    .get_value = monthcal_get_value,
    .get_location = monthcal_get_location,
    .get_default_action = monthcal_get_default_action,
    .do_default_action = monthcal_do_default_action,
    .get_acc_selection = monthcal_get_acc_selection,
};
#endif

#ifdef __LIBERNT__
#define DATETIME_CHECKBOX_CHILD_ID 1
#define DATETIME_BUTTON_CHILD_ID 2

static BOOL datetime_valid_child(LONG child_id)
{
    return child_id == DATETIME_CHECKBOX_CHILD_ID || child_id == DATETIME_BUTTON_CHILD_ID;
}

static HRESULT datetime_get_info(Client *client, DATETIMEPICKERINFO *info)
{
    LRESULT result = 0;

    memset(info, 0, sizeof(*info));
    info->cbSize = sizeof(*info);
    if (FAILED(send_struct_message(client->hwnd, DTM_GETDATETIMEPICKERINFO, 0, info,
            sizeof(*info), TRUE, &result)))
        return E_FAIL;
    return S_OK;
}

static HRESULT datetime_get_child_count(Client *client, LONG *count)
{
    *count = 2;
    return S_OK;
}

static HRESULT datetime_get_child(Client *client, LONG child_id, IDispatch **child)
{
    *child = NULL;
    if (!datetime_valid_child(child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static HRESULT datetime_get_name(Client *client, VARIANT id, BSTR *name)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == CHILDID_SELF)
        return control_label_get_name(client, id, name);
    if (!datetime_valid_child(child_id))
        return E_INVALIDARG;
    return S_FALSE;
}

static INT datetime_get_role(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == DATETIME_CHECKBOX_CHILD_ID)
        return ROLE_SYSTEM_CHECKBUTTON;
    if (child_id == DATETIME_BUTTON_CHILD_ID)
        return ROLE_SYSTEM_PUSHBUTTON;
    return ROLE_SYSTEM_DROPLIST;
}

static HRESULT datetime_get_state(Client *client, VARIANT id, VARIANT *state)
{
    LONG child_id = convert_child_id(&id);
    DATETIMEPICKERINFO info;
    HRESULT hr;

    if (child_id == CHILDID_SELF)
    {
        V_VT(state) = VT_I4;
        V_I4(state) = 0;
        if (GetWindowLongW(client->hwnd, GWL_STYLE) & WS_DISABLED)
            V_I4(state) |= STATE_SYSTEM_UNAVAILABLE;
        if (!(GetWindowLongW(client->hwnd, GWL_STYLE) & WS_VISIBLE))
            V_I4(state) |= STATE_SYSTEM_INVISIBLE;
        return S_OK;
    }
    if (!datetime_valid_child(child_id))
    {
        V_VT(state) = VT_EMPTY;
        return E_INVALIDARG;
    }

    hr = datetime_get_info(client, &info);
    if (FAILED(hr))
        return hr;
    V_VT(state) = VT_I4;
    V_I4(state) = child_id == DATETIME_CHECKBOX_CHILD_ID ? info.stateCheck : info.stateButton;
    return S_OK;
}

static HRESULT datetime_get_location(Client *client, LONG child_id, RECT *rect)
{
    DATETIMEPICKERINFO info;
    HRESULT hr;

    if (!datetime_valid_child(child_id))
        return E_INVALIDARG;
    hr = datetime_get_info(client, &info);
    if (FAILED(hr))
        return hr;
    *rect = child_id == DATETIME_CHECKBOX_CHILD_ID ? info.rcCheck : info.rcButton;
    MapWindowPoints(client->hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}

static HRESULT datetime_get_default_action(Client *client, VARIANT id, BSTR *action)
{
    LONG child_id = convert_child_id(&id);

    if (child_id == DATETIME_BUTTON_CHILD_ID)
        return acc_load_string(IDS_ACTION_OPEN, action);
    if (datetime_valid_child(child_id) || child_id == CHILDID_SELF)
        return S_FALSE;
    return E_INVALIDARG;
}

static HRESULT datetime_do_default_action(Client *client, VARIANT id)
{
    LONG child_id = convert_child_id(&id);
    POINT point;
    RECT rect;
    HRESULT hr;

    if (child_id != DATETIME_BUTTON_CHILD_ID)
        return datetime_valid_child(child_id) || child_id == CHILDID_SELF ? E_NOINTERFACE : E_INVALIDARG;
    if (!IsWindowEnabled(client->hwnd))
        return E_NOINTERFACE;
    hr = datetime_get_location(client, child_id, &rect);
    if (FAILED(hr))
        return hr;
    point.x = (rect.left + rect.right) / 2;
    point.y = (rect.top + rect.bottom) / 2;
    if (!ScreenToClient(client->hwnd, &point))
        return win32_error_hresult();
    if (!PostMessageW(client->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
            !PostMessageW(client->hwnd, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)))
        return win32_error_hresult();
    return S_OK;
}

static HRESULT datetime_get_value(Client *client, VARIANT id, BSTR *value)
{
    if (convert_child_id(&id) != CHILDID_SELF)
        return datetime_valid_child(convert_child_id(&id)) ? S_FALSE : E_INVALIDARG;
    return win_get_value(client->hwnd, value);
}

static HRESULT ipaddress_get_value(Client *client, VARIANT id, BSTR *value)
{
    WCHAR text[16];
    DWORD address = 0;
    LRESULT result = 0;
    HRESULT hr;

    if (convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;
    hr = send_struct_message(client->hwnd, IPM_GETADDRESS, 0, &address, sizeof(address), TRUE, &result);
    if (FAILED(hr))
        return hr;
    if (!result)
        return S_FALSE;
    swprintf(text, ARRAY_SIZE(text), L"%u.%u.%u.%u",
            FIRST_IPADDRESS(address), SECOND_IPADDRESS(address),
            THIRD_IPADDRESS(address), FOURTH_IPADDRESS(address));
    *value = SysAllocString(text);
    return *value ? S_OK : E_OUTOFMEMORY;
}

static HRESULT richedit_get_value(Client *client, VARIANT id, BSTR *value)
{
    DWORD mode;
    WCHAR *buf, *out;
    UINT len, got, i, outlen = 0;

    if (convert_child_id(&id) != CHILDID_SELF)
        return E_INVALIDARG;
    if (!IsWindow(client->hwnd))
        return HRESULT_FROM_WIN32(ERROR_INVALID_WINDOW_HANDLE);
    if (GetWindowLongW(client->hwnd, GWL_STYLE) & ES_PASSWORD)
        return E_ACCESSDENIED;

    len = SendMessageW(client->hwnd, WM_GETTEXTLENGTH, 0, 0);
    buf = calloc(len + 2, sizeof(*buf));
    if (!buf)
        return E_OUTOFMEMORY;
    got = SendMessageW(client->hwnd, WM_GETTEXT, len + 1, (LPARAM)buf);
    out = buf;
    for (i = 0; i < got; i++)
    {
        if (buf[i] == '\r' && i + 1 < got && buf[i + 1] == '\n')
        {
            out[outlen++] = '\r';
            i++;
        }
        else
            out[outlen++] = buf[i];
    }
    mode = SendMessageW(client->hwnd, EM_GETTEXTMODE, 0, 0);
    if (outlen && (mode & TM_RICHTEXT))
        out[outlen++] = '\r';
    out[outlen] = 0;
    *value = SysAllocStringLen(out, outlen);
    free(buf);
    return *value ? S_OK : E_OUTOFMEMORY;
}
#endif

static const win_class_vtbl datetime_vtbl = {
    .role = ROLE_SYSTEM_DROPLIST,
#ifdef __LIBERNT__
    .get_child_count = datetime_get_child_count,
    .get_child = datetime_get_child,
    .get_name = datetime_get_name,
    .get_role = datetime_get_role,
    .get_state = datetime_get_state,
    .get_location = datetime_get_location,
    .get_default_action = datetime_get_default_action,
    .do_default_action = datetime_do_default_action,
    .get_value = datetime_get_value,
#else
    .get_name = control_label_get_name,
#endif
};

static const win_class_vtbl ipaddress_vtbl = {
    .role = ROLE_SYSTEM_IPADDRESS,
    .get_name = control_label_get_name,
#ifdef __LIBERNT__
    .get_value = ipaddress_get_value,
#endif
};
static const win_class_vtbl richedit_vtbl = {
    .role = ROLE_SYSTEM_TEXT,
    .get_state = edit_get_state,
    .get_name = control_label_get_name,
    .get_value = richedit_get_value,
    .put_value = edit_put_value,
};

static const struct win_class_data classes[] = {
#ifdef __LIBERNT__
    {WC_LISTBOXW,           0x10000, FALSE, &listbox_vtbl},
#else
    {WC_LISTBOXW,           0x10000, TRUE},
#endif
    {L"#32768",             0x10001, TRUE}, /* menu */
    {WC_BUTTONW,            0x10002, FALSE, &button_proxy_vtbl},
    {WC_STATICW,            0x10003, FALSE, &static_proxy_vtbl},
    {WC_EDITW,              0x10004, FALSE, &edit_vtbl},
#ifdef __LIBERNT__
    {WC_COMBOBOXW,          0x10005, FALSE, &combobox_vtbl},
    {L"ComboLBox",           0, FALSE, &listbox_vtbl},
#else
    {WC_COMBOBOXW,          0x10005, TRUE},
#endif
    {L"#32770",             0x10006, TRUE}, /* dialog */
    {L"#32771",             0x10007, TRUE}, /* winswitcher */
    {L"MDIClient",          0x10008, TRUE},
    {L"#32769",             0x10009, TRUE}, /* desktop */
    {WC_SCROLLBARW,         0x1000a, FALSE, &scrollbar_vtbl},
    {STATUSCLASSNAMEW,      0x1000b, FALSE, &statusbar_vtbl},
    {TOOLBARCLASSNAMEW,     0x1000c, FALSE, &toolbar_vtbl},
    {PROGRESS_CLASSW,       0x1000d, FALSE, &progress_vtbl},
    {ANIMATE_CLASSW,        0x1000e, TRUE},
#ifdef __LIBERNT__
    {WC_TABCONTROLW,        0x1000f, FALSE, &tab_vtbl},
#else
    {WC_TABCONTROLW,        0x1000f, TRUE},
#endif
    {HOTKEY_CLASSW,         0x10010, FALSE, &hotkey_vtbl},
    {WC_HEADERW,            0x10011, FALSE, &header_vtbl},
    {TRACKBAR_CLASSW,       0x10012, FALSE, &trackbar_vtbl},
#ifdef __LIBERNT__
    {WC_LISTVIEWW,          0x10013, FALSE, &listview_vtbl},
#else
    {WC_LISTVIEWW,          0x10013, TRUE},
#endif
    {UPDOWN_CLASSW,         0x10016, FALSE, &updown_vtbl},
    {TOOLTIPS_CLASSW,       0x10018, TRUE},
    {WC_TREEVIEWW,          0x10019, FALSE, &treeview_vtbl},
    {DATETIMEPICK_CLASSW,   0, FALSE, &datetime_vtbl},
    {WC_IPADDRESSW,         0, FALSE, &ipaddress_vtbl},
    {L"RICHEDIT",           0x1001c, FALSE, &richedit_vtbl},
    {L"RichEdit20A",        0, FALSE, &richedit_vtbl},
    {L"RichEdit20W",        0, FALSE, &richedit_vtbl},
    {NULL}
};

#ifdef __LIBERNT__
static inline Client* impl_from_Client_AccIdentity(IAccIdentity *iface)
{
    return CONTAINING_RECORD(iface, Client, IAccIdentity_iface);
}

static HRESULT WINAPI ClientAccIdentity_QueryInterface(IAccIdentity *iface, REFIID riid, void **ppv)
{
    Client *This = impl_from_Client_AccIdentity(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI ClientAccIdentity_AddRef(IAccIdentity *iface)
{
    Client *This = impl_from_Client_AccIdentity(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI ClientAccIdentity_Release(IAccIdentity *iface)
{
    Client *This = impl_from_Client_AccIdentity(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI ClientAccIdentity_GetIdentityString(IAccIdentity *iface, DWORD child_id, BYTE **str, DWORD *len)
{
    Client *This = impl_from_Client_AccIdentity(iface);

    TRACE("(%p)->(%lu %p %p)\n", This, child_id, str, len);
    return acc_compose_hwnd_identity(This->hwnd, OBJID_CLIENT, child_id, str, len);
}

static const IAccIdentityVtbl ClientAccIdentityVtbl = {
    ClientAccIdentity_QueryInterface,
    ClientAccIdentity_AddRef,
    ClientAccIdentity_Release,
    ClientAccIdentity_GetIdentityString
};

#endif
static HRESULT create_client_accessible(HWND hwnd, const win_class_vtbl *vtbl, const IID *iid, void **obj)
{
    Client *client;
    HRESULT hres;

    client = calloc(1, sizeof(Client));
    if (!client)
        return E_OUTOFMEMORY;

    client->IAccessible_iface.lpVtbl = &ClientVtbl;
    client->IOleWindow_iface.lpVtbl = &ClientOleWindowVtbl;
    client->IEnumVARIANT_iface.lpVtbl = &ClientEnumVARIANTVtbl;
    client->IServiceProvider_iface.lpVtbl = &ClientServiceProviderVtbl;
#ifdef __LIBERNT__
    client->IAccIdentity_iface.lpVtbl = &ClientAccIdentityVtbl;
#endif
    client->ref = 1;
    client->hwnd = hwnd;
    client->enum_pos = 0;
    client->role = ROLE_SYSTEM_CLIENT;

    client->vtbl = vtbl;
    if(client->vtbl && client->vtbl->role)
        client->role = client->vtbl->role;
    if(client->vtbl && client->vtbl->init)
        client->vtbl->init(client);

    hres = IAccessible_QueryInterface(&client->IAccessible_iface, iid, obj);
    IAccessible_Release(&client->IAccessible_iface);
    return hres;
}

HRESULT create_client_object(HWND hwnd, const IID *iid, void **obj)
{
    const struct win_class_data *data;
    const win_class_vtbl *vtbl;

    if (!IsWindow(hwnd))
        return E_FAIL;

    data = find_class_data(hwnd, classes);
    vtbl = data ? data->vtbl : NULL;
#ifdef __LIBERNT__
    if (!vtbl)
    {
        WCHAR class_name[64];

        if (RealGetWindowClassW(hwnd, class_name, ARRAY_SIZE(class_name)) &&
                !wcsicmp(class_name, MONTHCAL_CLASSW))
            vtbl = &monthcal_vtbl;
    }
#endif
    return create_client_accessible(hwnd, vtbl, iid, obj);
}

HRESULT create_client_proxy(HWND hwnd, const WCHAR *name, const IID *iid, void **obj)
{
    if (!wcsicmp(name, WC_EDITW))
        return create_client_accessible(hwnd, &edit_vtbl, iid, obj);
    if (!wcsicmp(name, WC_BUTTONW))
        return create_client_accessible(hwnd, &button_proxy_vtbl, iid, obj);
    if (!wcsicmp(name, WC_STATICW))
        return create_client_accessible(hwnd, &static_proxy_vtbl, iid, obj);
    return E_FAIL;
}
