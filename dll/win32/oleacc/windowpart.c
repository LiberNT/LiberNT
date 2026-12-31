/*
 * System-provided MSAA objects for the non-client parts of a window.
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

#include <stdio.h>
#include <stdlib.h>

#include "oleacc_private.h"
#include "resource.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oleacc);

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
    LONG object_id;
    ULONG enum_pos;
} WindowPart;

static inline WindowPart *impl_from_WindowPart(IAccessible *iface)
{
    return CONTAINING_RECORD(iface, WindowPart, IAccessible_iface);
}

static BOOL windowpart_titlebar_visible(HWND hwnd)
{
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);

    return IsWindowVisible(hwnd) && !(style & WS_CHILD) && (style & WS_CAPTION) == WS_CAPTION;
}

static BOOL windowpart_visible(HWND hwnd, LONG object_id)
{
    LONG style;

    if (!IsWindowVisible(hwnd))
        return FALSE;

    style = GetWindowLongW(hwnd, GWL_STYLE);
    switch (object_id)
    {
    case OBJID_SYSMENU:
        return windowpart_titlebar_visible(hwnd) && (style & WS_SYSMENU) != 0;
    case OBJID_TITLEBAR:
        return windowpart_titlebar_visible(hwnd);
    case OBJID_MENU:
        return !(style & WS_CHILD) && GetMenu(hwnd) != NULL;
    case OBJID_VSCROLL:
        return (style & WS_VSCROLL) != 0;
    case OBJID_HSCROLL:
        return (style & WS_HSCROLL) != 0;
    case OBJID_SIZEGRIP:
        return FALSE;
    default:
        return FALSE;
    }
}

static LONG windowpart_child_count(HWND hwnd, LONG object_id)
{
    HMENU menu;
    int count;

    switch (object_id)
    {
    case OBJID_SYSMENU:
        return windowpart_visible(hwnd, object_id) ? 1 : 0;
    case OBJID_TITLEBAR:
        return CCHILDREN_TITLEBAR;
    case OBJID_VSCROLL:
    case OBJID_HSCROLL:
        return CCHILDREN_SCROLLBAR;
    case OBJID_MENU:
        if (!windowpart_visible(hwnd, object_id))
            return 0;
        menu = GetMenu(hwnd);
        count = menu ? GetMenuItemCount(menu) : 0;
        return count > 0 ? count : 0;
    default:
        return 0;
    }
}

static HRESULT windowpart_string(UINT id, BSTR *out)
{
    return acc_load_string(id, out);
}

static UINT windowpart_self_name_id(HWND hwnd, LONG object_id)
{
    switch (object_id)
    {
    case OBJID_SYSMENU: return IDS_NC_SYSTEM;
    case OBJID_MENU: return IDS_NC_APPLICATION;
    case OBJID_VSCROLL: return IDS_NC_VERTICAL;
    case OBJID_HSCROLL: return IDS_NC_HORIZONTAL;
    case OBJID_SIZEGRIP:
        return windowpart_visible(hwnd, object_id) ? IDS_NC_SIZE_BOX : 0;
    default:
        return 0;
    }
}

static UINT windowpart_child_name_id(WindowPart *This, LONG child)
{
    BOOL vertical = This->object_id == OBJID_VSCROLL;

    if (This->object_id == OBJID_SYSMENU && child == 1)
        return IDS_NC_SYSTEM;
    if (This->object_id == OBJID_SYSMENU && child == 1)
        return PostMessageW(This->hwnd, WM_SYSCOMMAND, SC_KEYMENU, ' ') ? S_OK : E_FAIL;

    if (This->object_id == OBJID_TITLEBAR)
    {
        switch (child)
        {
        case 1: return IDS_NC_IME;
        case 2: return IDS_NC_MINIMIZE;
        case 3: return IsZoomed(This->hwnd) ? IDS_NC_RESTORE : IDS_NC_MAXIMIZE;
        case 4: return IDS_NC_CONTEXT_HELP;
        case 5: return IDS_NC_CLOSE;
        }
    }
    else if (This->object_id == OBJID_VSCROLL || This->object_id == OBJID_HSCROLL)
    {
        switch (child)
        {
        case 1: return vertical ? IDS_NC_LINE_UP : IDS_NC_COLUMN_LEFT;
        case 2: return vertical ? IDS_NC_PAGE_UP : IDS_NC_PAGE_LEFT;
        case 3: return IDS_NC_POSITION;
        case 4: return vertical ? IDS_NC_PAGE_DOWN : IDS_NC_PAGE_RIGHT;
        case 5: return vertical ? IDS_NC_LINE_DOWN : IDS_NC_COLUMN_RIGHT;
        }
    }

    return 0;
}

static int windowpart_scroll_bar_type(LONG object_id)
{
    return object_id == OBJID_VSCROLL ? SB_VERT : SB_HORZ;
}

static HRESULT windowpart_scroll_value(HWND hwnd, LONG object_id, BSTR *out)
{
    SCROLLINFO info = { sizeof(info) };
    WCHAR text[16];
    int range, position = 0;
    int value = 0;

    *out = NULL;
    info.fMask = SIF_RANGE | SIF_PAGE | SIF_POS;
    if (GetScrollInfo(hwnd, windowpart_scroll_bar_type(object_id), &info))
    {
        range = info.nMax - info.nMin + 1 - max((int)info.nPage, 1);
        if (range > 0)
        {
            position = info.nPos - info.nMin;
            position = max(position, 0);
            position = min(position, range);
            value = (position * 100) / range;
        }
        else
            value = 0;
    }

    swprintf(text, ARRAY_SIZE(text), L"%d", value);
    *out = SysAllocString(text);
    return *out ? S_OK : E_OUTOFMEMORY;
}

static HRESULT windowpart_window_text(HWND hwnd, BSTR *out)
{
    int len, copied;
    WCHAR *buffer;

    *out = NULL;
    len = (int)SendMessageW(hwnd, WM_GETTEXTLENGTH, 0, 0);
    if (len < 0)
        return E_FAIL;
    if (!(buffer = HeapAlloc(GetProcessHeap(), 0, (len + 1) * sizeof(*buffer))))
        return E_OUTOFMEMORY;

    copied = (int)SendMessageW(hwnd, WM_GETTEXT, len + 1, (LPARAM)buffer);
    if (copied < 0)
        copied = 0;
    if (copied > len)
        copied = len;
    buffer[copied] = 0;

    *out = SysAllocStringLen(buffer, copied);
    HeapFree(GetProcessHeap(), 0, buffer);
    return *out ? S_OK : E_OUTOFMEMORY;
}

static DWORD windowpart_state(WindowPart *This, LONG child)
{
    DWORD state;

    if (This->object_id == OBJID_TITLEBAR)
    {
        TITLEBARINFO info = { sizeof(info) };

        if (GetTitleBarInfo(This->hwnd, &info) && child <= CCHILDREN_TITLEBAR)
        {
            state = info.rgstate[child];
            if (info.rgstate[0] & STATE_SYSTEM_INVISIBLE)
                state |= STATE_SYSTEM_INVISIBLE;
            if (!IsWindowVisible(This->hwnd))
                state |= STATE_SYSTEM_INVISIBLE;
            if (state & STATE_SYSTEM_INVISIBLE)
                state &= ~STATE_SYSTEM_FOCUSABLE;
            return state;
        }
        return STATE_SYSTEM_INVISIBLE;
    }

    if (This->object_id == OBJID_VSCROLL || This->object_id == OBJID_HSCROLL)
    {
        SCROLLBARINFO info = { sizeof(info) };

        if (GetScrollBarInfo(This->hwnd, This->object_id, &info) && child <= CCHILDREN_SCROLLBAR)
        {
            state = info.rgstate[child];
            if (info.rgstate[0] & STATE_SYSTEM_INVISIBLE)
                state |= STATE_SYSTEM_INVISIBLE;
            if (!IsWindowVisible(This->hwnd))
                state |= STATE_SYSTEM_INVISIBLE;
            return state;
        }
        return STATE_SYSTEM_INVISIBLE;
    }

    if (This->object_id == OBJID_SIZEGRIP)
        return windowpart_visible(This->hwnd, This->object_id) ? 0 : STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE;

    if (!windowpart_visible(This->hwnd, This->object_id))
        return STATE_SYSTEM_INVISIBLE;
    state = STATE_SYSTEM_FOCUSABLE;
    if (This->object_id == OBJID_SYSMENU && child == 1)
        state |= STATE_SYSTEM_HASPOPUP;
    return state;
}

static BOOL windowpart_get_titlebar_rect(HWND hwnd, LONG child, RECT *rect)
{
    TITLEBARINFOEX info = { sizeof(info) };

    if (!SendMessageW(hwnd, WM_GETTITLEBARINFOEX, 0, (LPARAM)&info))
        return FALSE;
    if (child > CCHILDREN_TITLEBAR)
        return FALSE;
    *rect = info.rgrect[child];
    if (!child)
        *rect = info.rcTitleBar;
    return TRUE;
}

static BOOL windowpart_get_rect(WindowPart *This, LONG child, RECT *rect)
{
    SCROLLBARINFO scroll_info = { sizeof(scroll_info) };

    SetRectEmpty(rect);
    if (!windowpart_visible(This->hwnd, This->object_id))
        return TRUE;

    if (This->object_id == OBJID_TITLEBAR)
        return windowpart_get_titlebar_rect(This->hwnd, child, rect);

    if ((This->object_id == OBJID_VSCROLL || This->object_id == OBJID_HSCROLL) &&
            GetScrollBarInfo(This->hwnd, This->object_id, &scroll_info))
    {
        if (!child)
            *rect = scroll_info.rcScrollBar;
        return TRUE;
    }

    return TRUE;
}

static HRESULT windowpart_child_id(VARIANT *variant, LONG *child)
{
    *child = convert_child_id(variant);
    return *child < 0 ? E_INVALIDARG : S_OK;
}

static HRESULT windowpart_check_child(WindowPart *This, VARIANT *variant, LONG *child)
{
    HRESULT hr = windowpart_child_id(variant, child);

    if (FAILED(hr))
        return hr;
    if (*child != CHILDID_SELF && (*child < 1 || *child > windowpart_child_count(This->hwnd, This->object_id)))
        return E_INVALIDARG;
    return S_OK;
}

static HRESULT WINAPI WindowPart_QueryInterface(IAccessible *iface, REFIID riid, void **ppv)
{
    WindowPart *This = impl_from_WindowPart(iface);

    TRACE("(%p)->(%s %p)\n", This, debugstr_guid(riid), ppv);

    if (IsEqualIID(riid, &IID_IAccessible) || IsEqualIID(riid, &IID_IDispatch) ||
            IsEqualIID(riid, &IID_IUnknown))
        *ppv = iface;
    else if (IsEqualIID(riid, &IID_IOleWindow))
        *ppv = &This->IOleWindow_iface;
    else if (IsEqualIID(riid, &IID_IEnumVARIANT))
        *ppv = &This->IEnumVARIANT_iface;
    else if (IsEqualIID(riid, &IID_IServiceProvider))
        *ppv = &This->IServiceProvider_iface;
#ifdef __LIBERNT__
    else if (IsEqualIID(riid, &IID_IAccIdentity))
        *ppv = &This->IAccIdentity_iface;
#endif
    else
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    IAccessible_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI WindowPart_AddRef(IAccessible *iface)
{
    WindowPart *This = impl_from_WindowPart(iface);
    return InterlockedIncrement(&This->ref);
}

static ULONG WINAPI WindowPart_Release(IAccessible *iface)
{
    WindowPart *This = impl_from_WindowPart(iface);
    ULONG ref = InterlockedDecrement(&This->ref);

    if (!ref)
        free(This);
    return ref;
}

static HRESULT WINAPI WindowPart_GetTypeInfoCount(IAccessible *iface, UINT *pctinfo)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI WindowPart_GetTypeInfo(IAccessible *iface, UINT iTInfo, LCID lcid,
        ITypeInfo **ppTInfo)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI WindowPart_GetIDsOfNames(IAccessible *iface, REFIID riid,
        LPOLESTR *rgszNames, UINT cNames, LCID lcid, DISPID *rgDispId)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI WindowPart_Invoke(IAccessible *iface, DISPID dispIdMember, REFIID riid,
        LCID lcid, WORD wFlags, DISPPARAMS *pDispParams, VARIANT *pVarResult,
        EXCEPINFO *pExcepInfo, UINT *puArgErr)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI WindowPart_get_accParent(IAccessible *iface, IDispatch **ppdispParent)
{
    WindowPart *This = impl_from_WindowPart(iface);
    HRESULT hr;

    TRACE("(%p)->(%p)\n", This, ppdispParent);

    if (!ppdispParent)
        return E_INVALIDARG;
    *ppdispParent = NULL;
    hr = create_window_object(This->hwnd, &IID_IDispatch, (void **)ppdispParent);
    return FAILED(hr) ? hr : S_OK;
}

static HRESULT WINAPI WindowPart_get_accChildCount(IAccessible *iface, LONG *pcountChildren)
{
    WindowPart *This = impl_from_WindowPart(iface);

    TRACE("(%p)->(%p)\n", This, pcountChildren);

    if (!pcountChildren)
        return E_INVALIDARG;
    *pcountChildren = windowpart_child_count(This->hwnd, This->object_id);
    return S_OK;
}

static HRESULT WINAPI WindowPart_get_accChild(IAccessible *iface, VARIANT varChildID,
        IDispatch **ppdispChild)
{
    WindowPart *This = impl_from_WindowPart(iface);
    LONG child;
    HRESULT hr;

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varChildID), ppdispChild);

    if (!ppdispChild)
        return E_INVALIDARG;
    *ppdispChild = NULL;
    hr = windowpart_check_child(This, &varChildID, &child);
    if (FAILED(hr) || child == CHILDID_SELF)
        return FAILED(hr) ? hr : E_INVALIDARG;
    return S_FALSE;
}

static HRESULT WINAPI WindowPart_get_accName(IAccessible *iface, VARIANT varID, BSTR *pszName)
{
    WindowPart *This = impl_from_WindowPart(iface);
    LONG child;
    HRESULT hr;
    UINT id = 0;

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pszName);

    if (!pszName)
        return E_INVALIDARG;
    *pszName = NULL;
    hr = windowpart_check_child(This, &varID, &child);
    if (FAILED(hr))
        return hr;

    if (child == CHILDID_SELF)
        id = windowpart_self_name_id(This->hwnd, This->object_id);
    else
        id = windowpart_child_name_id(This, child);
    return id ? windowpart_string(id, pszName) : S_OK;
}

static HRESULT WINAPI WindowPart_get_accValue(IAccessible *iface, VARIANT varID, BSTR *pszValue)
{
    WindowPart *This = impl_from_WindowPart(iface);
    LONG child;
    HRESULT hr;

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pszValue);

    if (!pszValue)
        return E_INVALIDARG;
    *pszValue = NULL;
    hr = windowpart_check_child(This, &varID, &child);
    if (FAILED(hr))
        return hr;
    if (child != CHILDID_SELF)
        return This->object_id == OBJID_TITLEBAR ? S_FALSE : DISP_E_MEMBERNOTFOUND;

    if (This->object_id == OBJID_TITLEBAR)
        return windowpart_window_text(This->hwnd, pszValue);
    if (This->object_id == OBJID_VSCROLL || This->object_id == OBJID_HSCROLL)
        return windowpart_scroll_value(This->hwnd, This->object_id, pszValue);
    return S_OK;
}

static HRESULT WINAPI WindowPart_get_accDescription(IAccessible *iface, VARIANT varID,
        BSTR *pszDescription)
{
    if (!pszDescription)
        return E_INVALIDARG;
    *pszDescription = NULL;
    return S_OK;
}

static HRESULT WINAPI WindowPart_get_accRole(IAccessible *iface, VARIANT varID, VARIANT *pvarRole)
{
    WindowPart *This = impl_from_WindowPart(iface);
    LONG child;
    HRESULT hr;

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pvarRole);

    if (!pvarRole)
        return E_INVALIDARG;
    hr = windowpart_check_child(This, &varID, &child);
    if (FAILED(hr))
    {
        V_VT(pvarRole) = VT_EMPTY;
        return hr;
    }

    V_VT(pvarRole) = VT_I4;
    if (child != CHILDID_SELF)
    {
        if (This->object_id == OBJID_TITLEBAR || This->object_id == OBJID_VSCROLL ||
                This->object_id == OBJID_HSCROLL)
            V_I4(pvarRole) = child == 3 && This->object_id != OBJID_TITLEBAR ?
                    ROLE_SYSTEM_INDICATOR : ROLE_SYSTEM_PUSHBUTTON;
        else
            V_I4(pvarRole) = ROLE_SYSTEM_MENUITEM;
    }
    else if (This->object_id == OBJID_TITLEBAR)
        V_I4(pvarRole) = ROLE_SYSTEM_TITLEBAR;
    else if (This->object_id == OBJID_SYSMENU || This->object_id == OBJID_MENU)
        V_I4(pvarRole) = ROLE_SYSTEM_MENUBAR;
    else if (This->object_id == OBJID_VSCROLL || This->object_id == OBJID_HSCROLL)
        V_I4(pvarRole) = ROLE_SYSTEM_SCROLLBAR;
    else
        V_I4(pvarRole) = ROLE_SYSTEM_GRIP;
    return S_OK;
}

static HRESULT WINAPI WindowPart_get_accState(IAccessible *iface, VARIANT varID, VARIANT *pvarState)
{
    WindowPart *This = impl_from_WindowPart(iface);
    LONG child;
    HRESULT hr;

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pvarState);

    if (!pvarState)
        return E_INVALIDARG;
    hr = windowpart_check_child(This, &varID, &child);
    if (FAILED(hr))
    {
        V_VT(pvarState) = VT_EMPTY;
        return hr;
    }

    V_VT(pvarState) = VT_I4;
    V_I4(pvarState) = windowpart_state(This, child == CHILDID_SELF ? 0 : child);
    return S_OK;
}

static HRESULT WINAPI WindowPart_get_accHelp(IAccessible *iface, VARIANT varID, BSTR *pszHelp)
{
    if (!pszHelp)
        return E_INVALIDARG;
    *pszHelp = NULL;
    return S_OK;
}

static HRESULT WINAPI WindowPart_get_accHelpTopic(IAccessible *iface, BSTR *pszHelpFile,
        VARIANT varID, LONG *pidTopic)
{
    if (!pszHelpFile || !pidTopic)
        return E_INVALIDARG;
    *pszHelpFile = NULL;
    *pidTopic = 0;
    return S_OK;
}

static HRESULT WINAPI WindowPart_get_accKeyboardShortcut(IAccessible *iface, VARIANT varID,
        BSTR *pszKeyboardShortcut)
{
    WindowPart *This = impl_from_WindowPart(iface);
    LONG child;
    HRESULT hr;

    if (!pszKeyboardShortcut)
        return E_INVALIDARG;
    *pszKeyboardShortcut = NULL;
    hr = windowpart_check_child(This, &varID, &child);
    if (FAILED(hr) || child != CHILDID_SELF)
        return FAILED(hr) ? hr : S_OK;

    if (This->object_id == OBJID_SYSMENU)
        *pszKeyboardShortcut = SysAllocString(L"Alt+Space");
    else if (This->object_id == OBJID_MENU)
        *pszKeyboardShortcut = SysAllocString(L"Alt");
    return S_OK;
}

static HRESULT WINAPI WindowPart_get_accFocus(IAccessible *iface, VARIANT *pvarID)
{
    if (!pvarID)
        return E_INVALIDARG;
    V_VT(pvarID) = VT_EMPTY;
    return S_OK;
}

static HRESULT WINAPI WindowPart_get_accSelection(IAccessible *iface, VARIANT *pvarID)
{
    if (!pvarID)
        return E_INVALIDARG;
    V_VT(pvarID) = VT_EMPTY;
    return S_OK;
}

static HRESULT WINAPI WindowPart_get_accDefaultAction(IAccessible *iface, VARIANT varID,
        BSTR *pszDefaultAction)
{
    WindowPart *This = impl_from_WindowPart(iface);
    LONG child;
    HRESULT hr;

    if (!pszDefaultAction)
        return E_INVALIDARG;
    *pszDefaultAction = NULL;
    hr = windowpart_check_child(This, &varID, &child);
    if (FAILED(hr))
        return hr;
    if (child == CHILDID_SELF)
        return This->object_id == OBJID_SIZEGRIP ? S_FALSE : DISP_E_MEMBERNOTFOUND;

    if (This->object_id == OBJID_SYSMENU && child == 1)
        return acc_load_string(IDS_ACTION_OPEN, pszDefaultAction);
    if ((This->object_id == OBJID_TITLEBAR && child >= 2) ||
            ((This->object_id == OBJID_VSCROLL || This->object_id == OBJID_HSCROLL) && child != 3))
        return acc_load_string(IDS_ACTION_PRESS, pszDefaultAction);
    return DISP_E_MEMBERNOTFOUND;
}

static HRESULT WINAPI WindowPart_accSelect(IAccessible *iface, LONG flagsSelect, VARIANT varID)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI WindowPart_accLocation(IAccessible *iface, LONG *pxLeft, LONG *pyTop,
        LONG *pcxWidth, LONG *pcyHeight, VARIANT varID)
{
    WindowPart *This = impl_from_WindowPart(iface);
    RECT rect;
    LONG child;
    HRESULT hr;

    if (!pxLeft || !pyTop || !pcxWidth || !pcyHeight)
        return E_INVALIDARG;
    hr = windowpart_check_child(This, &varID, &child);
    if (FAILED(hr))
        return hr;

    windowpart_get_rect(This, child == CHILDID_SELF ? 0 : child, &rect);
    *pxLeft = rect.left;
    *pyTop = rect.top;
    *pcxWidth = rect.right - rect.left;
    *pcyHeight = rect.bottom - rect.top;
    return S_OK;
}

static HRESULT windowpart_sibling_object(WindowPart *This, LONG object_id, VARIANT *out)
{
    IDispatch *disp = NULL;
    HRESULT hr;

    if (object_id < 1 || object_id > 7)
    {
        V_VT(out) = VT_EMPTY;
        return S_OK;
    }

    hr = CreateStdAccessibleObject(This->hwnd, -object_id, &IID_IDispatch, (void **)&disp);
    if (FAILED(hr) || !disp)
    {
        V_VT(out) = VT_EMPTY;
        return FAILED(hr) ? hr : S_OK;
    }

    V_VT(out) = VT_DISPATCH;
    V_DISPATCH(out) = disp;
    return S_OK;
}

static HRESULT WINAPI WindowPart_accNavigate(IAccessible *iface, LONG navDir, VARIANT varStart,
        VARIANT *pvarEnd)
{
    WindowPart *This = impl_from_WindowPart(iface);
    LONG child, count;
    HRESULT hr;

    if (!pvarEnd)
        return E_INVALIDARG;
    V_VT(pvarEnd) = VT_EMPTY;
    hr = windowpart_child_id(&varStart, &child);
    if (FAILED(hr))
        return hr;
    count = windowpart_child_count(This->hwnd, This->object_id);

    if (child == CHILDID_SELF)
    {
        if (navDir == NAVDIR_FIRSTCHILD || navDir == NAVDIR_LASTCHILD)
        {
            if (!count)
                return S_OK;
            V_VT(pvarEnd) = VT_I4;
            V_I4(pvarEnd) = navDir == NAVDIR_FIRSTCHILD ? 1 : count;
            return S_OK;
        }
        if (navDir == NAVDIR_NEXT || navDir == NAVDIR_PREVIOUS)
        {
            LONG index = -This->object_id;
            return windowpart_sibling_object(This,
                    index + (navDir == NAVDIR_NEXT ? 1 : -1), pvarEnd);
        }
    }
    else if (navDir == NAVDIR_NEXT || navDir == NAVDIR_PREVIOUS)
    {
        child += navDir == NAVDIR_NEXT ? 1 : -1;
        if (child >= 1 && child <= count)
        {
            V_VT(pvarEnd) = VT_I4;
            V_I4(pvarEnd) = child;
        }
        return S_OK;
    }
    else if (navDir == NAVDIR_UP)
    {
        IDispatch *parent = NULL;

        hr = IAccessible_get_accParent(iface, &parent);
        if (SUCCEEDED(hr) && parent)
        {
            V_VT(pvarEnd) = VT_DISPATCH;
            V_DISPATCH(pvarEnd) = parent;
        }
        return hr;
    }

    return S_OK;
}

static HRESULT WINAPI WindowPart_accHitTest(IAccessible *iface, LONG x, LONG y, VARIANT *pvarHit)
{
    WindowPart *This = impl_from_WindowPart(iface);
    RECT rect;
    POINT point = { x, y };
    LONG child;

    if (!pvarHit)
        return E_INVALIDARG;
    V_VT(pvarHit) = VT_EMPTY;

    for (child = windowpart_child_count(This->hwnd, This->object_id); child >= 1; child--)
    {
        windowpart_get_rect(This, child, &rect);
        if (!IsRectEmpty(&rect) && PtInRect(&rect, point))
        {
            V_VT(pvarHit) = VT_I4;
            V_I4(pvarHit) = child;
            return S_OK;
        }
    }

    windowpart_get_rect(This, 0, &rect);
    if (!IsRectEmpty(&rect) && PtInRect(&rect, point))
    {
        V_VT(pvarHit) = VT_I4;
        V_I4(pvarHit) = CHILDID_SELF;
    }
    return S_OK;
}

static HRESULT WINAPI WindowPart_accDoDefaultAction(IAccessible *iface, VARIANT varID)
{
    WindowPart *This = impl_from_WindowPart(iface);
    LONG child;
    HRESULT hr;
    WPARAM command = 0;

    hr = windowpart_check_child(This, &varID, &child);
    if (FAILED(hr) || child == CHILDID_SELF)
        return FAILED(hr) ? hr : E_INVALIDARG;

    if (This->object_id == OBJID_TITLEBAR)
    {
        switch (child)
        {
        case 2: command = SC_MINIMIZE; break;
        case 3: command = IsZoomed(This->hwnd) ? SC_RESTORE : SC_MAXIMIZE; break;
        case 4: command = SC_CONTEXTHELP; break;
        case 5: command = SC_CLOSE; break;
        default: return E_NOTIMPL;
        }
        return PostMessageW(This->hwnd, WM_SYSCOMMAND, command, 0) ? S_OK : E_FAIL;
    }

    if (This->object_id == OBJID_VSCROLL || This->object_id == OBJID_HSCROLL)
    {
        BOOL vertical = This->object_id == OBJID_VSCROLL;

        switch (child)
        {
        case 1: command = vertical ? SB_LINEUP : SB_LINELEFT; break;
        case 2: command = vertical ? SB_PAGEUP : SB_PAGELEFT; break;
        case 4: command = vertical ? SB_PAGEDOWN : SB_PAGERIGHT; break;
        case 5: command = vertical ? SB_LINEDOWN : SB_LINERIGHT; break;
        default: return E_NOTIMPL;
        }
        return PostMessageW(This->hwnd, vertical ? WM_VSCROLL : WM_HSCROLL, command, 0) ? S_OK : E_FAIL;
    }

    return E_NOTIMPL;
}

static HRESULT WINAPI WindowPart_put_accName(IAccessible *iface, VARIANT varID, BSTR pszName)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI WindowPart_put_accValue(IAccessible *iface, VARIANT varID, BSTR pszValue)
{
    return E_NOTIMPL;
}

static const IAccessibleVtbl WindowPartVtbl = {
    WindowPart_QueryInterface,
    WindowPart_AddRef,
    WindowPart_Release,
    WindowPart_GetTypeInfoCount,
    WindowPart_GetTypeInfo,
    WindowPart_GetIDsOfNames,
    WindowPart_Invoke,
    WindowPart_get_accParent,
    WindowPart_get_accChildCount,
    WindowPart_get_accChild,
    WindowPart_get_accName,
    WindowPart_get_accValue,
    WindowPart_get_accDescription,
    WindowPart_get_accRole,
    WindowPart_get_accState,
    WindowPart_get_accHelp,
    WindowPart_get_accHelpTopic,
    WindowPart_get_accKeyboardShortcut,
    WindowPart_get_accFocus,
    WindowPart_get_accSelection,
    WindowPart_get_accDefaultAction,
    WindowPart_accSelect,
    WindowPart_accLocation,
    WindowPart_accNavigate,
    WindowPart_accHitTest,
    WindowPart_accDoDefaultAction,
    WindowPart_put_accName,
    WindowPart_put_accValue
};

static inline WindowPart *impl_from_WindowPart_OleWindow(IOleWindow *iface)
{
    return CONTAINING_RECORD(iface, WindowPart, IOleWindow_iface);
}

static HRESULT WINAPI WindowPart_OleWindow_QueryInterface(IOleWindow *iface, REFIID riid, void **ppv)
{
    WindowPart *This = impl_from_WindowPart_OleWindow(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI WindowPart_OleWindow_AddRef(IOleWindow *iface)
{
    WindowPart *This = impl_from_WindowPart_OleWindow(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI WindowPart_OleWindow_Release(IOleWindow *iface)
{
    WindowPart *This = impl_from_WindowPart_OleWindow(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI WindowPart_OleWindow_GetWindow(IOleWindow *iface, HWND *hwnd)
{
    WindowPart *This = impl_from_WindowPart_OleWindow(iface);

    if (!hwnd)
        return E_INVALIDARG;
    *hwnd = This->hwnd;
    return S_OK;
}

static HRESULT WINAPI WindowPart_OleWindow_ContextSensitiveHelp(IOleWindow *iface, BOOL fEnterMode)
{
    return E_NOTIMPL;
}

static const IOleWindowVtbl WindowPartOleWindowVtbl = {
    WindowPart_OleWindow_QueryInterface,
    WindowPart_OleWindow_AddRef,
    WindowPart_OleWindow_Release,
    WindowPart_OleWindow_GetWindow,
    WindowPart_OleWindow_ContextSensitiveHelp
};

static inline WindowPart *impl_from_WindowPart_EnumVARIANT(IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, WindowPart, IEnumVARIANT_iface);
}

static HRESULT WINAPI WindowPart_EnumVARIANT_QueryInterface(IEnumVARIANT *iface, REFIID riid, void **ppv)
{
    WindowPart *This = impl_from_WindowPart_EnumVARIANT(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI WindowPart_EnumVARIANT_AddRef(IEnumVARIANT *iface)
{
    WindowPart *This = impl_from_WindowPart_EnumVARIANT(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI WindowPart_EnumVARIANT_Release(IEnumVARIANT *iface)
{
    WindowPart *This = impl_from_WindowPart_EnumVARIANT(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI WindowPart_EnumVARIANT_Next(IEnumVARIANT *iface, ULONG celt, VARIANT *rgVar,
        ULONG *pCeltFetched)
{
    WindowPart *This = impl_from_WindowPart_EnumVARIANT(iface);
    LONG count = windowpart_child_count(This->hwnd, This->object_id);
    ULONG fetched = 0;

    if (!rgVar)
        return E_INVALIDARG;
    while (fetched < celt && This->enum_pos < (ULONG)count)
    {
        VariantInit(&rgVar[fetched]);
        V_VT(&rgVar[fetched]) = VT_I4;
        V_I4(&rgVar[fetched]) = (LONG)++This->enum_pos;
        fetched++;
    }
    if (pCeltFetched)
        *pCeltFetched = fetched;
    return fetched == celt ? S_OK : S_FALSE;
}

static HRESULT WINAPI WindowPart_EnumVARIANT_Skip(IEnumVARIANT *iface, ULONG celt)
{
    WindowPart *This = impl_from_WindowPart_EnumVARIANT(iface);
    LONG count = windowpart_child_count(This->hwnd, This->object_id);

    if (This->enum_pos + celt > (ULONG)count)
    {
        This->enum_pos = count;
        return S_FALSE;
    }
    This->enum_pos += celt;
    return S_OK;
}

static HRESULT WINAPI WindowPart_EnumVARIANT_Reset(IEnumVARIANT *iface)
{
    WindowPart *This = impl_from_WindowPart_EnumVARIANT(iface);

    This->enum_pos = 0;
    return S_OK;
}

static HRESULT WINAPI WindowPart_EnumVARIANT_Clone(IEnumVARIANT *iface, IEnumVARIANT **ppEnum)
{
    WindowPart *This = impl_from_WindowPart_EnumVARIANT(iface);
    WindowPart *clone;
    HRESULT hr;

    if (!ppEnum)
        return E_INVALIDARG;
    *ppEnum = NULL;
    hr = create_windowpart_object(This->hwnd, This->object_id, &IID_IEnumVARIANT, (void **)ppEnum);
    if (FAILED(hr) || !*ppEnum)
        return FAILED(hr) ? hr : E_FAIL;
    clone = impl_from_WindowPart_EnumVARIANT(*ppEnum);
    clone->enum_pos = This->enum_pos;
    return S_OK;
}

static const IEnumVARIANTVtbl WindowPartEnumVARIANTVtbl = {
    WindowPart_EnumVARIANT_QueryInterface,
    WindowPart_EnumVARIANT_AddRef,
    WindowPart_EnumVARIANT_Release,
    WindowPart_EnumVARIANT_Next,
    WindowPart_EnumVARIANT_Skip,
    WindowPart_EnumVARIANT_Reset,
    WindowPart_EnumVARIANT_Clone
};

static inline WindowPart *impl_from_WindowPart_ServiceProvider(IServiceProvider *iface)
{
    return CONTAINING_RECORD(iface, WindowPart, IServiceProvider_iface);
}

static HRESULT WINAPI WindowPart_ServiceProvider_QueryInterface(IServiceProvider *iface,
        REFIID riid, void **ppv)
{
    WindowPart *This = impl_from_WindowPart_ServiceProvider(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI WindowPart_ServiceProvider_AddRef(IServiceProvider *iface)
{
    WindowPart *This = impl_from_WindowPart_ServiceProvider(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI WindowPart_ServiceProvider_Release(IServiceProvider *iface)
{
    WindowPart *This = impl_from_WindowPart_ServiceProvider(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI WindowPart_ServiceProvider_QueryService(IServiceProvider *iface,
        REFGUID guid_service, REFIID riid, void **ppv)
{
    WindowPart *This = impl_from_WindowPart_ServiceProvider(iface);

    *ppv = NULL;
    if (IsEqualIID(guid_service, &IIS_IsOleaccProxy))
        return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
    return E_INVALIDARG;
}

static const IServiceProviderVtbl WindowPartServiceProviderVtbl = {
    WindowPart_ServiceProvider_QueryInterface,
    WindowPart_ServiceProvider_AddRef,
    WindowPart_ServiceProvider_Release,
    WindowPart_ServiceProvider_QueryService
};

#ifdef __LIBERNT__
static inline WindowPart *impl_from_WindowPart_AccIdentity(IAccIdentity *iface)
{
    return CONTAINING_RECORD(iface, WindowPart, IAccIdentity_iface);
}

static HRESULT WINAPI WindowPart_AccIdentity_QueryInterface(IAccIdentity *iface, REFIID riid, void **ppv)
{
    WindowPart *This = impl_from_WindowPart_AccIdentity(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI WindowPart_AccIdentity_AddRef(IAccIdentity *iface)
{
    WindowPart *This = impl_from_WindowPart_AccIdentity(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI WindowPart_AccIdentity_Release(IAccIdentity *iface)
{
    WindowPart *This = impl_from_WindowPart_AccIdentity(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI WindowPart_AccIdentity_GetIdentityString(IAccIdentity *iface, DWORD child_id,
        BYTE **str, DWORD *len)
{
    WindowPart *This = impl_from_WindowPart_AccIdentity(iface);

    return acc_compose_hwnd_identity(This->hwnd, This->object_id, child_id, str, len);
}

static const IAccIdentityVtbl WindowPartAccIdentityVtbl = {
    WindowPart_AccIdentity_QueryInterface,
    WindowPart_AccIdentity_AddRef,
    WindowPart_AccIdentity_Release,
    WindowPart_AccIdentity_GetIdentityString
};
#endif

HRESULT create_windowpart_object(HWND hwnd, LONG object_id, const IID *iid, void **obj)
{
    WindowPart *part;
    HRESULT hr;

    if (!obj)
        return E_INVALIDARG;
    *obj = NULL;
    if (!IsWindow(hwnd))
        return E_FAIL;

    switch (object_id)
    {
    case OBJID_SYSMENU:
    case OBJID_TITLEBAR:
    case OBJID_MENU:
    case OBJID_VSCROLL:
    case OBJID_HSCROLL:
    case OBJID_SIZEGRIP:
        break;
    default:
        return E_INVALIDARG;
    }

    if (!(part = calloc(1, sizeof(*part))))
        return E_OUTOFMEMORY;

    part->IAccessible_iface.lpVtbl = &WindowPartVtbl;
    part->IOleWindow_iface.lpVtbl = &WindowPartOleWindowVtbl;
    part->IEnumVARIANT_iface.lpVtbl = &WindowPartEnumVARIANTVtbl;
    part->IServiceProvider_iface.lpVtbl = &WindowPartServiceProviderVtbl;
#ifdef __LIBERNT__
    part->IAccIdentity_iface.lpVtbl = &WindowPartAccIdentityVtbl;
#endif
    part->ref = 1;
    part->hwnd = hwnd;
    part->object_id = object_id;

    hr = IAccessible_QueryInterface(&part->IAccessible_iface, iid, obj);
    IAccessible_Release(&part->IAccessible_iface);
    return hr;
}
