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

#include "oleacc_private.h"
#include "commctrl.h"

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
    ULONG enum_pos;
} Window;

static inline Window* impl_from_Window(IAccessible *iface)
{
    return CONTAINING_RECORD(iface, Window, IAccessible_iface);
}

static HRESULT WINAPI Window_QueryInterface(IAccessible *iface, REFIID riid, void **ppv)
{
    Window *This = impl_from_Window(iface);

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

static ULONG WINAPI Window_AddRef(IAccessible *iface)
{
    Window *This = impl_from_Window(iface);
    ULONG ref = InterlockedIncrement(&This->ref);

    TRACE("(%p) ref = %lu\n", This, ref);
    return ref;
}

static ULONG WINAPI Window_Release(IAccessible *iface)
{
    Window *This = impl_from_Window(iface);
    ULONG ref = InterlockedDecrement(&This->ref);

    TRACE("(%p) ref = %lu\n", This, ref);

    if(!ref)
        free(This);
    return ref;
}

static HRESULT WINAPI Window_GetTypeInfoCount(IAccessible *iface, UINT *pctinfo)
{
    Window *This = impl_from_Window(iface);
    FIXME("(%p)->(%p)\n", This, pctinfo);
    return E_NOTIMPL;
}

static HRESULT WINAPI Window_GetTypeInfo(IAccessible *iface,
        UINT iTInfo, LCID lcid, ITypeInfo **ppTInfo)
{
    Window *This = impl_from_Window(iface);
    FIXME("(%p)->(%u %lx %p)\n", This, iTInfo, lcid, ppTInfo);
    return E_NOTIMPL;
}

static HRESULT WINAPI Window_GetIDsOfNames(IAccessible *iface, REFIID riid,
        LPOLESTR *rgszNames, UINT cNames, LCID lcid, DISPID *rgDispId)
{
    Window *This = impl_from_Window(iface);
    FIXME("(%p)->(%s %p %u %lx %p)\n", This, debugstr_guid(riid),
            rgszNames, cNames, lcid, rgDispId);
    return E_NOTIMPL;
}

static HRESULT WINAPI Window_Invoke(IAccessible *iface, DISPID dispIdMember,
        REFIID riid, LCID lcid, WORD wFlags, DISPPARAMS *pDispParams,
        VARIANT *pVarResult, EXCEPINFO *pExcepInfo, UINT *puArgErr)
{
    Window *This = impl_from_Window(iface);
    FIXME("(%p)->(%lx %s %lx %x %p %p %p %p)\n", This, dispIdMember, debugstr_guid(riid),
            lcid, wFlags, pDispParams, pVarResult, pExcepInfo, puArgErr);
    return E_NOTIMPL;
}

static LONG window_convert_child_id(VARIANT *variant)
{
    return convert_child_id(variant);
}

static BOOL window_is_combolbox_dropdown(HWND hwnd)
{
    WCHAR class_name[64];

    if (!RealGetWindowClassW(hwnd, class_name, ARRAY_SIZE(class_name)) ||
            wcsicmp(class_name, L"ComboLBox"))
        return FALSE;
    return GetAncestor(hwnd, GA_PARENT) == GetDesktopWindow();
}

static HRESULT window_get_part(HWND hwnd, LONG index, IAccessible **acc)
{
    if (index < 1 || index > 7)
        return E_INVALIDARG;
    if (-index == OBJID_CLIENT)
        return AccessibleObjectFromWindow(hwnd, OBJID_CLIENT, &IID_IAccessible, (void **)acc);
    return CreateStdAccessibleObject(hwnd, -index, &IID_IAccessible, (void **)acc);
}

static HRESULT window_get_part_variant(Window *This, LONG index, VARIANT *out)
{
    IAccessible *acc = NULL;
    HRESULT hr;

    V_VT(out) = VT_EMPTY;
    hr = window_get_part(This->hwnd, index, &acc);
    if (FAILED(hr) || !acc)
        return FAILED(hr) ? hr : S_OK;

    V_VT(out) = VT_DISPATCH;
    V_DISPATCH(out) = (IDispatch *)acc;
    return S_OK;
}

static HRESULT WINAPI Window_get_accParent(IAccessible *iface, IDispatch **ppdispParent)
{
    Window *This = impl_from_Window(iface);
    HWND parent;

    TRACE("(%p)->(%p)\n", This, ppdispParent);

    if (!ppdispParent)
        return E_INVALIDARG;
    *ppdispParent = NULL;
    parent = GetAncestor(This->hwnd, GA_PARENT);
    if (!parent || parent == This->hwnd)
        return S_OK;
    return create_window_object(parent, &IID_IDispatch, (void **)ppdispParent);
}

static HRESULT WINAPI Window_get_accChildCount(IAccessible *iface, LONG *pcountChildren)
{
    Window *This = impl_from_Window(iface);

    TRACE("(%p)->(%p)\n", This, pcountChildren);

    if (!pcountChildren)
        return E_INVALIDARG;
    *pcountChildren = 7;
    return S_OK;
}

static HRESULT WINAPI Window_get_accChild(IAccessible *iface,
        VARIANT varChildID, IDispatch **ppdispChild)
{
    Window *This = impl_from_Window(iface);
    LONG child;

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varChildID), ppdispChild);

    if (!ppdispChild)
        return E_INVALIDARG;
    *ppdispChild = NULL;
    child = window_convert_child_id(&varChildID);
    if (child < 1 || child > 7)
        return E_INVALIDARG;
    if (-child == OBJID_CLIENT)
        return AccessibleObjectFromWindow(This->hwnd, OBJID_CLIENT, &IID_IDispatch, (void **)ppdispChild);
    return CreateStdAccessibleObject(This->hwnd, -child, &IID_IDispatch, (void **)ppdispChild);
}

static HRESULT WINAPI Window_get_accName(IAccessible *iface, VARIANT varID, BSTR *pszName)
{
    Window *This = impl_from_Window(iface);
    IAccessible *acc = NULL;
    VARIANT self = { 0 };
    LONG child;
    HRESULT hr;

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pszName);

    if (!pszName)
        return E_INVALIDARG;
    *pszName = NULL;
    child = window_convert_child_id(&varID);
    if (child == CHILDID_SELF)
        child = 4;
    if (child < 1 || child > 7)
        return E_INVALIDARG;

    hr = window_get_part(This->hwnd, child, &acc);
    if (FAILED(hr) || !acc)
        return FAILED(hr) ? hr : E_FAIL;
    V_VT(&self) = VT_I4;
    V_I4(&self) = CHILDID_SELF;
    hr = IAccessible_get_accName(acc, self, pszName);
    IAccessible_Release(acc);
    return hr;
}

static HRESULT WINAPI Window_get_accValue(IAccessible *iface, VARIANT varID, BSTR *pszValue)
{
    Window *This = impl_from_Window(iface);
    IAccessible *acc = NULL;
    VARIANT self = { 0 };
    LONG child;
    HRESULT hr;

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pszValue);

    if (!pszValue)
        return E_INVALIDARG;
    *pszValue = NULL;
    child = window_convert_child_id(&varID);
    if (child == CHILDID_SELF)
        return S_OK;
    if (child < 1 || child > 7)
        return E_INVALIDARG;

    hr = window_get_part(This->hwnd, child, &acc);
    if (FAILED(hr) || !acc)
        return FAILED(hr) ? hr : E_FAIL;
    V_VT(&self) = VT_I4;
    V_I4(&self) = CHILDID_SELF;
    hr = IAccessible_get_accValue(acc, self, pszValue);
    IAccessible_Release(acc);
    return hr;
}

static HRESULT WINAPI Window_get_accDescription(IAccessible *iface,
        VARIANT varID, BSTR *pszDescription)
{
    if (!pszDescription)
        return E_INVALIDARG;
    *pszDescription = NULL;
    return S_OK;
}

static HRESULT WINAPI Window_get_accRole(IAccessible *iface, VARIANT varID, VARIANT *pvarRole)
{
    Window *This = impl_from_Window(iface);
    IAccessible *acc = NULL;
    VARIANT self = { 0 };
    LONG child;
    HRESULT hr;

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pvarRole);

    if (!pvarRole)
        return E_INVALIDARG;
    child = window_convert_child_id(&varID);
    if (child == CHILDID_SELF)
    {
        V_VT(pvarRole) = VT_I4;
        V_I4(pvarRole) = ROLE_SYSTEM_WINDOW;
        return S_OK;
    }
    if (child < 1 || child > 7)
    {
        V_VT(pvarRole) = VT_EMPTY;
        return E_INVALIDARG;
    }

    hr = window_get_part(This->hwnd, child, &acc);
    if (FAILED(hr) || !acc)
    {
        V_VT(pvarRole) = VT_EMPTY;
        return FAILED(hr) ? hr : E_FAIL;
    }
    V_VT(&self) = VT_I4;
    V_I4(&self) = CHILDID_SELF;
    hr = IAccessible_get_accRole(acc, self, pvarRole);
    IAccessible_Release(acc);
    return hr;
}

static HRESULT WINAPI Window_get_accState(IAccessible *iface, VARIANT varID, VARIANT *pvarState)
{
    Window *This = impl_from_Window(iface);
    IAccessible *acc = NULL;
    VARIANT self = { 0 };
    LONG child;
    HRESULT hr;
    DWORD state;
    LONG_PTR style;

    TRACE("(%p)->(%s %p)\n", This, debugstr_variant(&varID), pvarState);

    if (!pvarState)
        return E_INVALIDARG;
    child = window_convert_child_id(&varID);
    if (child == CHILDID_SELF)
    {
        state = STATE_SYSTEM_FOCUSABLE;
        style = GetWindowLongPtrW(This->hwnd, GWL_STYLE);
        if (!IsWindowVisible(This->hwnd))
            state |= STATE_SYSTEM_INVISIBLE;
        if (!IsWindowEnabled(This->hwnd))
            state |= STATE_SYSTEM_UNAVAILABLE;
        if (style & WS_THICKFRAME)
            state |= STATE_SYSTEM_SIZEABLE;
        if ((style & WS_CAPTION) == WS_CAPTION)
            state |= STATE_SYSTEM_MOVEABLE;
        if (GetFocus() == This->hwnd)
            state |= STATE_SYSTEM_FOCUSED;
        if (window_is_combolbox_dropdown(This->hwnd))
            state |= STATE_SYSTEM_FLOATING;
        V_VT(pvarState) = VT_I4;
        V_I4(pvarState) = state;
        return S_OK;
    }
    if (child < 1 || child > 7)
    {
        V_VT(pvarState) = VT_EMPTY;
        return E_INVALIDARG;
    }

    hr = window_get_part(This->hwnd, child, &acc);
    if (FAILED(hr) || !acc)
    {
        V_VT(pvarState) = VT_EMPTY;
        return FAILED(hr) ? hr : E_FAIL;
    }
    V_VT(&self) = VT_I4;
    V_I4(&self) = CHILDID_SELF;
    hr = IAccessible_get_accState(acc, self, pvarState);
    IAccessible_Release(acc);
    return hr;
}

static HRESULT WINAPI Window_get_accHelp(IAccessible *iface, VARIANT varID, BSTR *pszHelp)
{
    if (!pszHelp)
        return E_INVALIDARG;
    *pszHelp = NULL;
    return S_OK;
}

static HRESULT WINAPI Window_get_accHelpTopic(IAccessible *iface,
        BSTR *pszHelpFile, VARIANT varID, LONG *pidTopic)
{
    if (!pszHelpFile || !pidTopic)
        return E_INVALIDARG;
    *pszHelpFile = NULL;
    *pidTopic = 0;
    return S_OK;
}

static HRESULT WINAPI Window_get_accKeyboardShortcut(IAccessible *iface,
        VARIANT varID, BSTR *pszKeyboardShortcut)
{
    if (!pszKeyboardShortcut)
        return E_INVALIDARG;
    *pszKeyboardShortcut = NULL;
    return S_OK;
}

static HRESULT WINAPI Window_get_accFocus(IAccessible *iface, VARIANT *pvarID)
{
    if (!pvarID)
        return E_INVALIDARG;
    V_VT(pvarID) = VT_EMPTY;
    return S_OK;
}

static HRESULT WINAPI Window_get_accSelection(IAccessible *iface, VARIANT *pvarID)
{
    if (!pvarID)
        return E_INVALIDARG;
    V_VT(pvarID) = VT_EMPTY;
    return S_OK;
}

static HRESULT WINAPI Window_get_accDefaultAction(IAccessible *iface,
        VARIANT varID, BSTR *pszDefaultAction)
{
    Window *This = impl_from_Window(iface);
    IAccessible *acc = NULL;
    VARIANT self = { 0 };
    LONG child;
    HRESULT hr;

    if (!pszDefaultAction)
        return E_INVALIDARG;
    *pszDefaultAction = NULL;
    child = window_convert_child_id(&varID);
    if (child == CHILDID_SELF)
        return S_OK;
    if (child < 1 || child > 7)
        return E_INVALIDARG;
    hr = window_get_part(This->hwnd, child, &acc);
    if (FAILED(hr) || !acc)
        return FAILED(hr) ? hr : E_FAIL;
    V_VT(&self) = VT_I4;
    V_I4(&self) = CHILDID_SELF;
    hr = IAccessible_get_accDefaultAction(acc, self, pszDefaultAction);
    IAccessible_Release(acc);
    return hr;
}

static HRESULT WINAPI Window_accSelect(IAccessible *iface, LONG flagsSelect, VARIANT varID)
{
    Window *This = impl_from_Window(iface);
    FIXME("(%p)->(%lx %s)\n", This, flagsSelect, debugstr_variant(&varID));
    return E_NOTIMPL;
}

static HRESULT WINAPI Window_accLocation(IAccessible *iface, LONG *pxLeft,
        LONG *pyTop, LONG *pcxWidth, LONG *pcyHeight, VARIANT varID)
{
    Window *This = impl_from_Window(iface);
    IAccessible *acc = NULL;
    VARIANT self = { 0 };
    RECT rect;
    LONG child;
    HRESULT hr;

    TRACE("(%p)->(%p %p %p %p %s)\n", This, pxLeft, pyTop,
            pcxWidth, pcyHeight, debugstr_variant(&varID));

    if (!pxLeft || !pyTop || !pcxWidth || !pcyHeight)
        return E_INVALIDARG;
    child = window_convert_child_id(&varID);
    if (child == CHILDID_SELF)
    {
        if (!GetWindowRect(This->hwnd, &rect))
            return E_FAIL;
        *pxLeft = rect.left;
        *pyTop = rect.top;
        *pcxWidth = rect.right - rect.left;
        *pcyHeight = rect.bottom - rect.top;
        return S_OK;
    }
    if (child < 1 || child > 7)
        return E_INVALIDARG;

    hr = window_get_part(This->hwnd, child, &acc);
    if (FAILED(hr) || !acc)
        return FAILED(hr) ? hr : E_FAIL;
    V_VT(&self) = VT_I4;
    V_I4(&self) = CHILDID_SELF;
    hr = IAccessible_accLocation(acc, pxLeft, pyTop, pcxWidth, pcyHeight, self);
    IAccessible_Release(acc);
    return hr;
}

static HRESULT WINAPI Window_accNavigate(IAccessible *iface,
        LONG navDir, VARIANT varStart, VARIANT *pvarEnd)
{
    Window *This = impl_from_Window(iface);
    LONG child;

    if (!pvarEnd)
        return E_INVALIDARG;
    V_VT(pvarEnd) = VT_EMPTY;
    child = window_convert_child_id(&varStart);
    if (child < 0)
        return E_INVALIDARG;

    if (navDir == NAVDIR_UP)
    {
        IDispatch *parent = NULL;
        HRESULT hr = IAccessible_get_accParent(iface, &parent);
        if (SUCCEEDED(hr) && parent)
        {
            V_VT(pvarEnd) = VT_DISPATCH;
            V_DISPATCH(pvarEnd) = parent;
        }
        return hr;
    }

    if (child == CHILDID_SELF && (navDir == NAVDIR_FIRSTCHILD || navDir == NAVDIR_LASTCHILD))
        return window_get_part_variant(This, navDir == NAVDIR_FIRSTCHILD ? 1 : 7, pvarEnd);

    if ((navDir == NAVDIR_NEXT || navDir == NAVDIR_PREVIOUS) && child >= 1 && child <= 7)
    {
        child += navDir == NAVDIR_NEXT ? 1 : -1;
        return window_get_part_variant(This, child, pvarEnd);
    }

    return S_OK;
}

static HRESULT WINAPI Window_accHitTest(IAccessible *iface, LONG x, LONG y, VARIANT *v)
{
    Window *This = impl_from_Window(iface);
    IDispatch *disp;
    POINT pt;
    HRESULT hr;
    RECT rect;

    TRACE("(%p)->(%ld %ld %p)\n", This, x, y, v);

    V_VT(v) = VT_EMPTY;
    if (!GetClientRect(This->hwnd, &rect))
        return E_FAIL;
    if (!ClientToScreen(This->hwnd, (POINT*)&rect) ||
            !ClientToScreen(This->hwnd, &((POINT*)&rect)[1]))
        return E_FAIL;
    pt.x = x;
    pt.y = y;
    if (PtInRect(&rect, pt))
    {
        hr = AccessibleObjectFromWindow(This->hwnd, OBJID_CLIENT, &IID_IDispatch, (void**)&disp);
        if (FAILED(hr))
            return hr;
        if (!disp)
            return E_FAIL;

        V_VT(v) = VT_DISPATCH;
        V_DISPATCH(v) = disp;
        return S_OK;
    }

    FIXME("non-client area not handled yet\n");
    return E_NOTIMPL;
}

static HRESULT WINAPI Window_accDoDefaultAction(IAccessible *iface, VARIANT varID)
{
    Window *This = impl_from_Window(iface);
    IAccessible *acc = NULL;
    VARIANT self = { 0 };
    LONG child;
    HRESULT hr;

    child = window_convert_child_id(&varID);
    if (child == CHILDID_SELF)
        return E_NOTIMPL;
    if (child < 1 || child > 7)
        return E_INVALIDARG;
    hr = window_get_part(This->hwnd, child, &acc);
    if (FAILED(hr) || !acc)
        return FAILED(hr) ? hr : E_FAIL;
    V_VT(&self) = VT_I4;
    V_I4(&self) = CHILDID_SELF;
    hr = IAccessible_accDoDefaultAction(acc, self);
    IAccessible_Release(acc);
    return hr;
}

static HRESULT WINAPI Window_put_accName(IAccessible *iface, VARIANT varID, BSTR pszName)
{
    Window *This = impl_from_Window(iface);
    FIXME("(%p)->(%s %s)\n", This, debugstr_variant(&varID), debugstr_w(pszName));
    return E_NOTIMPL;
}

static HRESULT WINAPI Window_put_accValue(IAccessible *iface, VARIANT varID, BSTR pszValue)
{
    Window *This = impl_from_Window(iface);
    FIXME("(%p)->(%s %s)\n", This, debugstr_variant(&varID), debugstr_w(pszValue));
    return E_NOTIMPL;
}

static const IAccessibleVtbl WindowVtbl = {
    Window_QueryInterface,
    Window_AddRef,
    Window_Release,
    Window_GetTypeInfoCount,
    Window_GetTypeInfo,
    Window_GetIDsOfNames,
    Window_Invoke,
    Window_get_accParent,
    Window_get_accChildCount,
    Window_get_accChild,
    Window_get_accName,
    Window_get_accValue,
    Window_get_accDescription,
    Window_get_accRole,
    Window_get_accState,
    Window_get_accHelp,
    Window_get_accHelpTopic,
    Window_get_accKeyboardShortcut,
    Window_get_accFocus,
    Window_get_accSelection,
    Window_get_accDefaultAction,
    Window_accSelect,
    Window_accLocation,
    Window_accNavigate,
    Window_accHitTest,
    Window_accDoDefaultAction,
    Window_put_accName,
    Window_put_accValue
};

static inline Window* impl_from_Window_OleWindow(IOleWindow *iface)
{
    return CONTAINING_RECORD(iface, Window, IOleWindow_iface);
}

static HRESULT WINAPI Window_OleWindow_QueryInterface(IOleWindow *iface, REFIID riid, void **ppv)
{
    Window *This = impl_from_Window_OleWindow(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI Window_OleWindow_AddRef(IOleWindow *iface)
{
    Window *This = impl_from_Window_OleWindow(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI Window_OleWindow_Release(IOleWindow *iface)
{
    Window *This = impl_from_Window_OleWindow(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI Window_OleWindow_GetWindow(IOleWindow *iface, HWND *hwnd)
{
    Window *This = impl_from_Window_OleWindow(iface);

    TRACE("(%p)->(%p)\n", This, hwnd);

    *hwnd = This->hwnd;
    return S_OK;
}

static HRESULT WINAPI Window_OleWindow_ContextSensitiveHelp(IOleWindow *iface, BOOL fEnterMode)
{
    Window *This = impl_from_Window_OleWindow(iface);
    FIXME("(%p)->(%x)\n", This, fEnterMode);
    return E_NOTIMPL;
}

static const IOleWindowVtbl WindowOleWindowVtbl = {
    Window_OleWindow_QueryInterface,
    Window_OleWindow_AddRef,
    Window_OleWindow_Release,
    Window_OleWindow_GetWindow,
    Window_OleWindow_ContextSensitiveHelp
};

static inline Window* impl_from_Window_EnumVARIANT(IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, Window, IEnumVARIANT_iface);
}

static HRESULT WINAPI Window_EnumVARIANT_QueryInterface(IEnumVARIANT *iface, REFIID riid, void **ppv)
{
    Window *This = impl_from_Window_EnumVARIANT(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI Window_EnumVARIANT_AddRef(IEnumVARIANT *iface)
{
    Window *This = impl_from_Window_EnumVARIANT(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI Window_EnumVARIANT_Release(IEnumVARIANT *iface)
{
    Window *This = impl_from_Window_EnumVARIANT(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI Window_EnumVARIANT_Next(IEnumVARIANT *iface,
        ULONG celt, VARIANT *rgVar, ULONG *pCeltFetched)
{
    Window *This = impl_from_Window_EnumVARIANT(iface);
    ULONG fetched = 0;
    HRESULT hr;

    if (!rgVar)
        return E_INVALIDARG;
    while (fetched < celt && This->enum_pos < 7)
    {
        VariantInit(&rgVar[fetched]);
        hr = window_get_part_variant(This, This->enum_pos + 1, &rgVar[fetched]);
        if (FAILED(hr))
            return hr;
        This->enum_pos++;
        fetched++;
    }
    if (pCeltFetched)
        *pCeltFetched = fetched;
    return fetched == celt ? S_OK : S_FALSE;
}

static HRESULT WINAPI Window_EnumVARIANT_Skip(IEnumVARIANT *iface, ULONG celt)
{
    Window *This = impl_from_Window_EnumVARIANT(iface);

    if (This->enum_pos + celt > 7)
    {
        This->enum_pos = 7;
        return S_FALSE;
    }
    This->enum_pos += celt;
    return S_OK;
}

static HRESULT WINAPI Window_EnumVARIANT_Reset(IEnumVARIANT *iface)
{
    Window *This = impl_from_Window_EnumVARIANT(iface);

    This->enum_pos = 0;
    return S_OK;
}

static HRESULT WINAPI Window_EnumVARIANT_Clone(IEnumVARIANT *iface, IEnumVARIANT **ppEnum)
{
    Window *This = impl_from_Window_EnumVARIANT(iface);
    Window *clone;
    HRESULT hr;

    if (!ppEnum)
        return E_INVALIDARG;
    *ppEnum = NULL;
    hr = create_window_object(This->hwnd, &IID_IEnumVARIANT, (void **)ppEnum);
    if (FAILED(hr) || !*ppEnum)
        return FAILED(hr) ? hr : E_FAIL;
    clone = impl_from_Window_EnumVARIANT(*ppEnum);
    clone->enum_pos = This->enum_pos;
    return S_OK;
}

static const IEnumVARIANTVtbl WindowEnumVARIANTVtbl = {
    Window_EnumVARIANT_QueryInterface,
    Window_EnumVARIANT_AddRef,
    Window_EnumVARIANT_Release,
    Window_EnumVARIANT_Next,
    Window_EnumVARIANT_Skip,
    Window_EnumVARIANT_Reset,
    Window_EnumVARIANT_Clone
};

static inline Window* impl_from_Window_ServiceProvider(IServiceProvider *iface)
{
    return CONTAINING_RECORD(iface, Window, IServiceProvider_iface);
}

static HRESULT WINAPI Window_ServiceProvider_QueryInterface(IServiceProvider *iface, REFIID riid, void **ppv)
{
    Window *This = impl_from_Window_ServiceProvider(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI Window_ServiceProvider_AddRef(IServiceProvider *iface)
{
    Window *This = impl_from_Window_ServiceProvider(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI Window_ServiceProvider_Release(IServiceProvider *iface)
{
    Window *This = impl_from_Window_ServiceProvider(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI Window_ServiceProvider_QueryService(IServiceProvider *iface, REFGUID guid_service,
        REFIID riid, void **ppv)
{
    Window *This = impl_from_Window_ServiceProvider(iface);

    TRACE("(%p)->(%s %s %p)\n", This, debugstr_guid(guid_service), debugstr_guid(riid), ppv);

    *ppv = NULL;
    if (IsEqualIID(guid_service, &IIS_IsOleaccProxy))
        return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);

    return E_INVALIDARG;
}

static const IServiceProviderVtbl WindowServiceProviderVtbl = {
    Window_ServiceProvider_QueryInterface,
    Window_ServiceProvider_AddRef,
    Window_ServiceProvider_Release,
    Window_ServiceProvider_QueryService
};

static const struct win_class_data classes[] = {
    {WC_LISTBOXW,           0x10000, TRUE},
    {L"#32768",             0x10001, TRUE}, /* menu */
    {NULL}
};

#ifdef __LIBERNT__
static inline Window* impl_from_Window_AccIdentity(IAccIdentity *iface)
{
    return CONTAINING_RECORD(iface, Window, IAccIdentity_iface);
}

static HRESULT WINAPI WindowAccIdentity_QueryInterface(IAccIdentity *iface, REFIID riid, void **ppv)
{
    Window *This = impl_from_Window_AccIdentity(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI WindowAccIdentity_AddRef(IAccIdentity *iface)
{
    Window *This = impl_from_Window_AccIdentity(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI WindowAccIdentity_Release(IAccIdentity *iface)
{
    Window *This = impl_from_Window_AccIdentity(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI WindowAccIdentity_GetIdentityString(IAccIdentity *iface, DWORD child_id, BYTE **str, DWORD *len)
{
    Window *This = impl_from_Window_AccIdentity(iface);

    TRACE("(%p)->(%lu %p %p)\n", This, child_id, str, len);
    return acc_compose_hwnd_identity(This->hwnd, OBJID_WINDOW, child_id, str, len);
}

static const IAccIdentityVtbl WindowAccIdentityVtbl = {
    WindowAccIdentity_QueryInterface,
    WindowAccIdentity_AddRef,
    WindowAccIdentity_Release,
    WindowAccIdentity_GetIdentityString
};

#endif
HRESULT create_window_object(HWND hwnd, const IID *iid, void **obj)
{
    Window *window;
    HRESULT hres;

    if(!IsWindow(hwnd))
        return E_FAIL;

    window = calloc(1, sizeof(Window));
    if(!window)
        return E_OUTOFMEMORY;

    find_class_data(hwnd, classes);

    window->IAccessible_iface.lpVtbl = &WindowVtbl;
    window->IOleWindow_iface.lpVtbl = &WindowOleWindowVtbl;
    window->IEnumVARIANT_iface.lpVtbl = &WindowEnumVARIANTVtbl;
    window->IServiceProvider_iface.lpVtbl = &WindowServiceProviderVtbl;
#ifdef __LIBERNT__
    window->IAccIdentity_iface.lpVtbl = &WindowAccIdentityVtbl;
#endif
    window->ref = 1;
    window->hwnd = hwnd;

    hres = IAccessible_QueryInterface(&window->IAccessible_iface, iid, obj);
    IAccessible_Release(&window->IAccessible_iface);
    return hres;
}
