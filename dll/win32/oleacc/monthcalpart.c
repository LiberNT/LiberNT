/*
 * MSAA objects for the parts of a month calendar control.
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

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>

#include "oleacc_private.h"
#include "resource.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oleacc);

#define MONTHCALPART_CALENDAR 0
#define MONTHCALPART_BODY     1
#define MONTHCALPART_ROW      2

#define MONTHCAL_ROW_COUNT    7
#define MONTHCAL_COLUMN_COUNT 7

typedef struct {
    IAccessible IAccessible_iface;
    IOleWindow IOleWindow_iface;
    IEnumVARIANT IEnumVARIANT_iface;
    IServiceProvider IServiceProvider_iface;
    IAccIdentity IAccIdentity_iface;

    LONG ref;
    HWND hwnd;
    int part;
    int calendar;
    int row;
    ULONG enum_pos;
} MonthCalPart;

static inline MonthCalPart *impl_from_MonthCalPart(IAccessible *iface)
{
    return CONTAINING_RECORD(iface, MonthCalPart, IAccessible_iface);
}

LONG monthcalpart_calendar_count(HWND hwnd)
{
    LRESULT count = SendMessageW(hwnd, MCM_GETCALENDARCOUNT, 0, 0);

    if (count < 1)
        count = 1;
    if (count > 12)
        count = 12;
    return (LONG)count;
}

HRESULT monthcalpart_grid_info(HWND hwnd, DWORD part, int calendar, int row, int col,
        DWORD flags, WCHAR *name, SIZE_T chars, MCGRIDINFO *info)
{
    LRESULT result = 0;
    HRESULT hr;

    memset(info, 0, sizeof(*info));
    info->cbSize = sizeof(*info);
    info->dwPart = part;
    info->dwFlags = flags;
    info->iCalendar = calendar;
    info->iRow = row;
    info->iCol = col;
    if (name)
    {
        memset(name, 0, chars * sizeof(*name));
        info->pszName = name;
        info->cchName = chars;
        hr = send_text_in_struct_message(hwnd, MCM_GETCALENDARGRIDINFO, 0, info, sizeof(*info),
                offsetof(MCGRIDINFO, pszName), name, chars, &result);
    }
    else
    {
        hr = send_struct_message(hwnd, MCM_GETCALENDARGRIDINFO, 0, info, sizeof(*info), TRUE, &result);
    }
    if (FAILED(hr))
        return hr;
    return result ? S_OK : E_FAIL;
}

static HRESULT monthcalpart_empty_string(BSTR *out)
{
    *out = SysAllocString(L"");
    return *out ? S_OK : E_OUTOFMEMORY;
}

static int monthcalpart_api_row(const MonthCalPart *This)
{
    return This->row - 1;
}

static LONG monthcalpart_child_count(const MonthCalPart *This)
{
    switch (This->part)
    {
    case MONTHCALPART_CALENDAR:
        return 2;
    case MONTHCALPART_BODY:
        return MONTHCAL_ROW_COUNT;
    case MONTHCALPART_ROW:
        return MONTHCAL_COLUMN_COUNT;
    default:
        return 0;
    }
}

static HRESULT monthcalpart_create_child(const MonthCalPart *This, LONG child, IDispatch **out)
{
    *out = NULL;
    if (This->part == MONTHCALPART_CALENDAR && child == 2)
        return create_monthcalpart_object(This->hwnd, MONTHCALPART_BODY, This->calendar, 0,
                &IID_IDispatch, (void **)out);
    if (This->part == MONTHCALPART_BODY)
        return create_monthcalpart_object(This->hwnd, MONTHCALPART_ROW, This->calendar, child - 1,
                &IID_IDispatch, (void **)out);
    return S_FALSE;
}

static HRESULT monthcalpart_child_id(VARIANT *variant, LONG *child)
{
    *child = convert_child_id(variant);
    return *child < 0 ? E_INVALIDARG : S_OK;
}

static HRESULT monthcalpart_check_child(MonthCalPart *This, VARIANT *variant, LONG *child)
{
    HRESULT hr = monthcalpart_child_id(variant, child);

    if (FAILED(hr))
        return hr;
    if (*child != CHILDID_SELF && (*child < 1 || *child > monthcalpart_child_count(This)))
        return E_INVALIDARG;
    return S_OK;
}

static HRESULT monthcalpart_grid_rect(HWND hwnd, DWORD part, int calendar, int row, int col,
        RECT *rect)
{
    MCGRIDINFO info;
    HRESULT hr;

    hr = monthcalpart_grid_info(hwnd, part, calendar, row, col, MCGIF_RECT, NULL, 0, &info);
    if (FAILED(hr))
        return hr;
    *rect = info.rc;
    MapWindowPoints(hwnd, NULL, (POINT *)rect, 2);
    return S_OK;
}

static HRESULT monthcalpart_get_rect(MonthCalPart *This, LONG child, RECT *rect)
{
    int api_row = monthcalpart_api_row(This);

    SetRectEmpty(rect);
    if (child == CHILDID_SELF)
    {
        switch (This->part)
        {
        case MONTHCALPART_CALENDAR:
            return monthcalpart_grid_rect(This->hwnd, MCGIP_CALENDAR, This->calendar, 0, 0, rect);
        case MONTHCALPART_BODY:
            return monthcalpart_grid_rect(This->hwnd, MCGIP_CALENDARBODY, This->calendar, 0, 0, rect);
        case MONTHCALPART_ROW:
            return monthcalpart_grid_rect(This->hwnd, MCGIP_CALENDARROW, This->calendar, api_row, 0, rect);
        default:
            return E_FAIL;
        }
    }

    if (This->part == MONTHCALPART_CALENDAR && child == 1)
        return monthcalpart_grid_rect(This->hwnd, MCGIP_CALENDARHEADER, This->calendar, 0, 0, rect);
    if (This->part == MONTHCALPART_ROW)
        return monthcalpart_grid_rect(This->hwnd, MCGIP_CALENDARCELL, This->calendar, api_row,
                child - 1, rect);
    return E_INVALIDARG;
}

static HRESULT monthcalpart_grid_name(HWND hwnd, DWORD part, int calendar, int row, int col,
        BSTR *out)
{
    WCHAR text[256];
    MCGRIDINFO info;
    HRESULT hr;

    hr = monthcalpart_grid_info(hwnd, part, calendar, row, col, MCGIF_NAME, text,
            ARRAY_SIZE(text), &info);
    if (FAILED(hr))
        return hr;
    *out = SysAllocString(text);
    return *out ? S_OK : E_OUTOFMEMORY;
}

static DWORD monthcalpart_base_state(HWND hwnd)
{
    LONG style = GetWindowLongW(hwnd, GWL_STYLE);
    DWORD state = 0;

    if (style & WS_DISABLED)
        state |= STATE_SYSTEM_UNAVAILABLE;
    if (!(style & WS_VISIBLE))
        state |= STATE_SYSTEM_INVISIBLE;
    return state;
}

static BOOL monthcalpart_click_child(MonthCalPart *This, LONG child)
{
    if (This->part == MONTHCALPART_CALENDAR)
        return child == 1;
    if (This->part == MONTHCALPART_ROW)
        return This->row != 0 && child >= 1 && child <= MONTHCAL_COLUMN_COUNT;
    return FALSE;
}

static HRESULT monthcalpart_get_cell_info(MonthCalPart *This, LONG child, MCGRIDINFO *info)
{
    return monthcalpart_grid_info(This->hwnd, MCGIP_CALENDARCELL, This->calendar,
            monthcalpart_api_row(This), child - 1, 0, NULL, 0, info);
}

static HRESULT WINAPI MonthCalPart_QueryInterface(IAccessible *iface, REFIID riid, void **ppv)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);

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
    else if (IsEqualIID(riid, &IID_IAccIdentity))
        *ppv = &This->IAccIdentity_iface;
    else
    {
        *ppv = NULL;
        return E_NOINTERFACE;
    }

    IAccessible_AddRef(iface);
    return S_OK;
}

static ULONG WINAPI MonthCalPart_AddRef(IAccessible *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    return InterlockedIncrement(&This->ref);
}

static ULONG WINAPI MonthCalPart_Release(IAccessible *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    ULONG ref = InterlockedDecrement(&This->ref);

    if (!ref)
        free(This);
    return ref;
}

static HRESULT WINAPI MonthCalPart_GetTypeInfoCount(IAccessible *iface, UINT *pctinfo)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI MonthCalPart_GetTypeInfo(IAccessible *iface, UINT iTInfo, LCID lcid,
        ITypeInfo **ppTInfo)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI MonthCalPart_GetIDsOfNames(IAccessible *iface, REFIID riid,
        LPOLESTR *rgszNames, UINT cNames, LCID lcid, DISPID *rgDispId)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI MonthCalPart_Invoke(IAccessible *iface, DISPID dispIdMember, REFIID riid,
        LCID lcid, WORD wFlags, DISPPARAMS *pDispParams, VARIANT *pVarResult,
        EXCEPINFO *pExcepInfo, UINT *puArgErr)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI MonthCalPart_get_accParent(IAccessible *iface, IDispatch **ppdispParent)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    HRESULT hr = E_FAIL;

    if (!ppdispParent)
        return E_INVALIDARG;
    *ppdispParent = NULL;

    if (This->part == MONTHCALPART_CALENDAR)
        hr = create_client_object(This->hwnd, &IID_IDispatch, (void **)ppdispParent);
    else if (This->part == MONTHCALPART_BODY)
        hr = create_monthcalpart_object(This->hwnd, MONTHCALPART_CALENDAR, This->calendar, 0,
                &IID_IDispatch, (void **)ppdispParent);
    else if (This->part == MONTHCALPART_ROW)
        hr = create_monthcalpart_object(This->hwnd, MONTHCALPART_BODY, This->calendar, 0,
                &IID_IDispatch, (void **)ppdispParent);
    return hr;
}

static HRESULT WINAPI MonthCalPart_get_accChildCount(IAccessible *iface, LONG *pcountChildren)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);

    if (!pcountChildren)
        return E_INVALIDARG;
    *pcountChildren = monthcalpart_child_count(This);
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_get_accChild(IAccessible *iface, VARIANT varChildID,
        IDispatch **ppdispChild)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    LONG child;
    HRESULT hr;

    if (!ppdispChild)
        return E_INVALIDARG;
    *ppdispChild = NULL;
    hr = monthcalpart_check_child(This, &varChildID, &child);
    if (FAILED(hr) || child == CHILDID_SELF)
        return FAILED(hr) ? hr : E_INVALIDARG;
    return monthcalpart_create_child(This, child, ppdispChild);
}

static HRESULT WINAPI MonthCalPart_get_accName(IAccessible *iface, VARIANT varID, BSTR *pszName)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    LONG child;
    HRESULT hr;

    if (!pszName)
        return E_INVALIDARG;
    *pszName = NULL;
    hr = monthcalpart_check_child(This, &varID, &child);
    if (FAILED(hr))
        return hr;

    if (child == CHILDID_SELF)
    {
        if (This->part == MONTHCALPART_CALENDAR)
            return monthcalpart_grid_name(This->hwnd, MCGIP_CALENDAR, This->calendar, 0, 0, pszName);
        return monthcalpart_empty_string(pszName);
    }

    if (This->part == MONTHCALPART_CALENDAR && child == 1)
        return monthcalpart_grid_name(This->hwnd, MCGIP_CALENDARHEADER, This->calendar, 0, 0, pszName);
    if (This->part == MONTHCALPART_ROW)
        return monthcalpart_grid_name(This->hwnd, MCGIP_CALENDARCELL, This->calendar,
                monthcalpart_api_row(This), child - 1, pszName);
    return monthcalpart_empty_string(pszName);
}

static HRESULT WINAPI MonthCalPart_get_accValue(IAccessible *iface, VARIANT varID, BSTR *pszValue)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    LONG child;
    HRESULT hr;

    if (!pszValue)
        return E_INVALIDARG;
    *pszValue = NULL;
    hr = monthcalpart_check_child(This, &varID, &child);
    if (FAILED(hr))
        return hr;
    if (child != CHILDID_SELF)
        return DISP_E_MEMBERNOTFOUND;
    return monthcalpart_empty_string(pszValue);
}

static HRESULT WINAPI MonthCalPart_get_accDescription(IAccessible *iface, VARIANT varID,
        BSTR *pszDescription)
{
    if (!pszDescription)
        return E_INVALIDARG;
    *pszDescription = NULL;
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_get_accRole(IAccessible *iface, VARIANT varID, VARIANT *pvarRole)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    LONG child;
    HRESULT hr;

    if (!pvarRole)
        return E_INVALIDARG;
    hr = monthcalpart_check_child(This, &varID, &child);
    if (FAILED(hr))
    {
        V_VT(pvarRole) = VT_EMPTY;
        return hr;
    }

    V_VT(pvarRole) = VT_I4;
    if (child == CHILDID_SELF)
    {
        if (This->part == MONTHCALPART_CALENDAR)
            V_I4(pvarRole) = ROLE_SYSTEM_CLIENT;
        else if (This->part == MONTHCALPART_BODY)
            V_I4(pvarRole) = ROLE_SYSTEM_TABLE;
        else
            V_I4(pvarRole) = ROLE_SYSTEM_ROW;
    }
    else if (This->part == MONTHCALPART_CALENDAR)
        V_I4(pvarRole) = ROLE_SYSTEM_PUSHBUTTON;
    else if (This->part == MONTHCALPART_ROW)
        V_I4(pvarRole) = This->row == 0 ? ROLE_SYSTEM_COLUMNHEADER : ROLE_SYSTEM_CELL;
    else
        V_I4(pvarRole) = ROLE_SYSTEM_ROW;
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_get_accState(IAccessible *iface, VARIANT varID, VARIANT *pvarState)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    LONG child;
    HRESULT hr;

    if (!pvarState)
        return E_INVALIDARG;
    hr = monthcalpart_check_child(This, &varID, &child);
    if (FAILED(hr))
    {
        V_VT(pvarState) = VT_EMPTY;
        return hr;
    }

    V_VT(pvarState) = VT_I4;
    V_I4(pvarState) = monthcalpart_base_state(This->hwnd);
    if (child == CHILDID_SELF)
    {
        if (This->part == MONTHCALPART_CALENDAR)
            V_I4(pvarState) |= STATE_SYSTEM_SELECTABLE | STATE_SYSTEM_FOCUSABLE;
        else if (This->part == MONTHCALPART_BODY)
            V_I4(pvarState) |= STATE_SYSTEM_DEFAULT;
    }
    else if (This->part == MONTHCALPART_ROW && This->row != 0)
    {
        MCGRIDINFO info;

        V_I4(pvarState) |= STATE_SYSTEM_SELECTABLE;
        hr = monthcalpart_get_cell_info(This, child, &info);
        if (FAILED(hr))
            return hr;
        if (info.bSelected)
            V_I4(pvarState) |= STATE_SYSTEM_SELECTED;
    }
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_get_accHelp(IAccessible *iface, VARIANT varID, BSTR *pszHelp)
{
    if (!pszHelp)
        return E_INVALIDARG;
    *pszHelp = NULL;
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_get_accHelpTopic(IAccessible *iface, BSTR *pszHelpFile,
        VARIANT varID, LONG *pidTopic)
{
    if (!pszHelpFile || !pidTopic)
        return E_INVALIDARG;
    *pszHelpFile = NULL;
    *pidTopic = 0;
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_get_accKeyboardShortcut(IAccessible *iface, VARIANT varID,
        BSTR *pszKeyboardShortcut)
{
    if (!pszKeyboardShortcut)
        return E_INVALIDARG;
    *pszKeyboardShortcut = NULL;
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_get_accFocus(IAccessible *iface, VARIANT *pvarID)
{
    if (!pvarID)
        return E_INVALIDARG;
    V_VT(pvarID) = VT_EMPTY;
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_get_accSelection(IAccessible *iface, VARIANT *pvarID)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);

    if (!pvarID)
        return E_INVALIDARG;
    if (This->part != MONTHCALPART_BODY)
        return DISP_E_MEMBERNOTFOUND;
    V_VT(pvarID) = VT_EMPTY;
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_get_accDefaultAction(IAccessible *iface, VARIANT varID,
        BSTR *pszDefaultAction)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    LONG child;
    HRESULT hr;

    if (!pszDefaultAction)
        return E_INVALIDARG;
    *pszDefaultAction = NULL;
    hr = monthcalpart_check_child(This, &varID, &child);
    if (FAILED(hr))
        return hr;
    if (child != CHILDID_SELF && monthcalpart_click_child(This, child))
        return acc_load_string(IDS_ACTION_CLICK, pszDefaultAction);
    return monthcalpart_empty_string(pszDefaultAction);
}

static HRESULT WINAPI MonthCalPart_accSelect(IAccessible *iface, LONG flagsSelect, VARIANT varID)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI MonthCalPart_accLocation(IAccessible *iface, LONG *pxLeft, LONG *pyTop,
        LONG *pcxWidth, LONG *pcyHeight, VARIANT varID)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    RECT rect;
    LONG child;
    HRESULT hr;

    if (!pxLeft || !pyTop || !pcxWidth || !pcyHeight)
        return E_INVALIDARG;
    hr = monthcalpart_check_child(This, &varID, &child);
    if (FAILED(hr))
        return hr;
    hr = monthcalpart_get_rect(This, child, &rect);
    if (FAILED(hr))
        return hr;
    *pxLeft = rect.left;
    *pyTop = rect.top;
    *pcxWidth = rect.right - rect.left;
    *pcyHeight = rect.bottom - rect.top;
    return S_OK;
}

static HRESULT monthcalpart_child_variant(MonthCalPart *This, LONG child, VARIANT *out)
{
    IDispatch *disp = NULL;
    HRESULT hr;

    VariantInit(out);
    if (child < 1 || child > monthcalpart_child_count(This))
        return S_OK;
    hr = monthcalpart_create_child(This, child, &disp);
    if (FAILED(hr))
        return hr;
    if (disp)
    {
        V_VT(out) = VT_DISPATCH;
        V_DISPATCH(out) = disp;
    }
    else
    {
        V_VT(out) = VT_I4;
        V_I4(out) = child;
    }
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_accNavigate(IAccessible *iface, LONG navDir, VARIANT varStart,
        VARIANT *pvarEnd)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    LONG child, count;
    HRESULT hr;

    if (!pvarEnd)
        return E_INVALIDARG;
    V_VT(pvarEnd) = VT_EMPTY;
    hr = monthcalpart_child_id(&varStart, &child);
    if (FAILED(hr))
        return hr;
    count = monthcalpart_child_count(This);

    if (child == CHILDID_SELF)
    {
        if (navDir == NAVDIR_FIRSTCHILD || navDir == NAVDIR_LASTCHILD)
            return monthcalpart_child_variant(This, navDir == NAVDIR_FIRSTCHILD ? 1 : count, pvarEnd);
        if (navDir == NAVDIR_UP)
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

    if (navDir == NAVDIR_NEXT || navDir == NAVDIR_PREVIOUS)
    {
        child += navDir == NAVDIR_NEXT ? 1 : -1;
        return monthcalpart_child_variant(This, child, pvarEnd);
    }
    if (navDir == NAVDIR_UP)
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

static HRESULT WINAPI MonthCalPart_accHitTest(IAccessible *iface, LONG x, LONG y, VARIANT *pvarHit)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    POINT point = {x, y};
    RECT rect;
    LONG child;
    HRESULT hr;

    if (!pvarHit)
        return E_INVALIDARG;
    V_VT(pvarHit) = VT_EMPTY;

    for (child = monthcalpart_child_count(This); child >= 1; child--)
    {
        if (FAILED(monthcalpart_get_rect(This, child, &rect)))
            continue;
        if (!IsRectEmpty(&rect) && PtInRect(&rect, point))
            return monthcalpart_child_variant(This, child, pvarHit);
    }

    hr = monthcalpart_get_rect(This, CHILDID_SELF, &rect);
    if (SUCCEEDED(hr) && !IsRectEmpty(&rect) && PtInRect(&rect, point))
    {
        V_VT(pvarHit) = VT_I4;
        V_I4(pvarHit) = CHILDID_SELF;
    }
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_accDoDefaultAction(IAccessible *iface, VARIANT varID)
{
    MonthCalPart *This = impl_from_MonthCalPart(iface);
    POINT point;
    RECT rect;
    LONG child;
    HRESULT hr;

    hr = monthcalpart_check_child(This, &varID, &child);
    if (FAILED(hr) || child == CHILDID_SELF || !monthcalpart_click_child(This, child))
        return FAILED(hr) ? hr : E_NOINTERFACE;
    if (!IsWindowEnabled(This->hwnd))
        return E_NOINTERFACE;
    hr = monthcalpart_get_rect(This, child, &rect);
    if (FAILED(hr))
        return hr;
    if (rect.right <= rect.left || rect.bottom <= rect.top)
        return E_NOINTERFACE;

    point.x = (rect.left + rect.right) / 2;
    point.y = (rect.top + rect.bottom) / 2;
    if (!ScreenToClient(This->hwnd, &point))
        return win32_error_hresult();
    if (!PostMessageW(This->hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(point.x, point.y)) ||
            !PostMessageW(This->hwnd, WM_LBUTTONUP, 0, MAKELPARAM(point.x, point.y)))
        return win32_error_hresult();
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_put_accName(IAccessible *iface, VARIANT varID, BSTR pszName)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI MonthCalPart_put_accValue(IAccessible *iface, VARIANT varID, BSTR pszValue)
{
    return E_NOTIMPL;
}

static const IAccessibleVtbl MonthCalPartVtbl = {
    MonthCalPart_QueryInterface,
    MonthCalPart_AddRef,
    MonthCalPart_Release,
    MonthCalPart_GetTypeInfoCount,
    MonthCalPart_GetTypeInfo,
    MonthCalPart_GetIDsOfNames,
    MonthCalPart_Invoke,
    MonthCalPart_get_accParent,
    MonthCalPart_get_accChildCount,
    MonthCalPart_get_accChild,
    MonthCalPart_get_accName,
    MonthCalPart_get_accValue,
    MonthCalPart_get_accDescription,
    MonthCalPart_get_accRole,
    MonthCalPart_get_accState,
    MonthCalPart_get_accHelp,
    MonthCalPart_get_accHelpTopic,
    MonthCalPart_get_accKeyboardShortcut,
    MonthCalPart_get_accFocus,
    MonthCalPart_get_accSelection,
    MonthCalPart_get_accDefaultAction,
    MonthCalPart_accSelect,
    MonthCalPart_accLocation,
    MonthCalPart_accNavigate,
    MonthCalPart_accHitTest,
    MonthCalPart_accDoDefaultAction,
    MonthCalPart_put_accName,
    MonthCalPart_put_accValue
};

static inline MonthCalPart *impl_from_MonthCalPart_OleWindow(IOleWindow *iface)
{
    return CONTAINING_RECORD(iface, MonthCalPart, IOleWindow_iface);
}

static HRESULT WINAPI MonthCalPart_OleWindow_QueryInterface(IOleWindow *iface, REFIID riid, void **ppv)
{
    MonthCalPart *This = impl_from_MonthCalPart_OleWindow(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI MonthCalPart_OleWindow_AddRef(IOleWindow *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart_OleWindow(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI MonthCalPart_OleWindow_Release(IOleWindow *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart_OleWindow(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI MonthCalPart_OleWindow_GetWindow(IOleWindow *iface, HWND *hwnd)
{
    MonthCalPart *This = impl_from_MonthCalPart_OleWindow(iface);

    if (!hwnd)
        return E_INVALIDARG;
    *hwnd = This->hwnd;
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_OleWindow_ContextSensitiveHelp(IOleWindow *iface, BOOL fEnterMode)
{
    return E_NOTIMPL;
}

static const IOleWindowVtbl MonthCalPartOleWindowVtbl = {
    MonthCalPart_OleWindow_QueryInterface,
    MonthCalPart_OleWindow_AddRef,
    MonthCalPart_OleWindow_Release,
    MonthCalPart_OleWindow_GetWindow,
    MonthCalPart_OleWindow_ContextSensitiveHelp
};

static inline MonthCalPart *impl_from_MonthCalPart_EnumVARIANT(IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, MonthCalPart, IEnumVARIANT_iface);
}

static HRESULT WINAPI MonthCalPart_EnumVARIANT_QueryInterface(IEnumVARIANT *iface, REFIID riid, void **ppv)
{
    MonthCalPart *This = impl_from_MonthCalPart_EnumVARIANT(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI MonthCalPart_EnumVARIANT_AddRef(IEnumVARIANT *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart_EnumVARIANT(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI MonthCalPart_EnumVARIANT_Release(IEnumVARIANT *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart_EnumVARIANT(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI MonthCalPart_EnumVARIANT_Next(IEnumVARIANT *iface, ULONG celt, VARIANT *rgVar,
        ULONG *pCeltFetched)
{
    MonthCalPart *This = impl_from_MonthCalPart_EnumVARIANT(iface);
    ULONG fetched = 0;

    if (!rgVar)
        return E_INVALIDARG;
    while (fetched < celt && This->enum_pos < (ULONG)monthcalpart_child_count(This))
    {
        HRESULT hr;

        VariantInit(&rgVar[fetched]);
        hr = monthcalpart_child_variant(This, (LONG)++This->enum_pos, &rgVar[fetched]);
        if (FAILED(hr))
            return hr;
        fetched++;
    }
    if (pCeltFetched)
        *pCeltFetched = fetched;
    return fetched == celt ? S_OK : S_FALSE;
}

static HRESULT WINAPI MonthCalPart_EnumVARIANT_Skip(IEnumVARIANT *iface, ULONG celt)
{
    MonthCalPart *This = impl_from_MonthCalPart_EnumVARIANT(iface);
    LONG count = monthcalpart_child_count(This);

    if (This->enum_pos + celt > (ULONG)count)
    {
        This->enum_pos = count;
        return S_FALSE;
    }
    This->enum_pos += celt;
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_EnumVARIANT_Reset(IEnumVARIANT *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart_EnumVARIANT(iface);

    This->enum_pos = 0;
    return S_OK;
}

static HRESULT WINAPI MonthCalPart_EnumVARIANT_Clone(IEnumVARIANT *iface, IEnumVARIANT **ppEnum)
{
    MonthCalPart *This = impl_from_MonthCalPart_EnumVARIANT(iface);
    MonthCalPart *clone;
    HRESULT hr;

    if (!ppEnum)
        return E_INVALIDARG;
    *ppEnum = NULL;
    hr = create_monthcalpart_object(This->hwnd, This->part, This->calendar, This->row,
            &IID_IEnumVARIANT, (void **)ppEnum);
    if (FAILED(hr) || !*ppEnum)
        return FAILED(hr) ? hr : E_FAIL;
    clone = impl_from_MonthCalPart_EnumVARIANT(*ppEnum);
    clone->enum_pos = This->enum_pos;
    return S_OK;
}

static const IEnumVARIANTVtbl MonthCalPartEnumVARIANTVtbl = {
    MonthCalPart_EnumVARIANT_QueryInterface,
    MonthCalPart_EnumVARIANT_AddRef,
    MonthCalPart_EnumVARIANT_Release,
    MonthCalPart_EnumVARIANT_Next,
    MonthCalPart_EnumVARIANT_Skip,
    MonthCalPart_EnumVARIANT_Reset,
    MonthCalPart_EnumVARIANT_Clone
};

static inline MonthCalPart *impl_from_MonthCalPart_ServiceProvider(IServiceProvider *iface)
{
    return CONTAINING_RECORD(iface, MonthCalPart, IServiceProvider_iface);
}

static HRESULT WINAPI MonthCalPart_ServiceProvider_QueryInterface(IServiceProvider *iface,
        REFIID riid, void **ppv)
{
    MonthCalPart *This = impl_from_MonthCalPart_ServiceProvider(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI MonthCalPart_ServiceProvider_AddRef(IServiceProvider *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart_ServiceProvider(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI MonthCalPart_ServiceProvider_Release(IServiceProvider *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart_ServiceProvider(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI MonthCalPart_ServiceProvider_QueryService(IServiceProvider *iface,
        REFGUID guid_service, REFIID riid, void **ppv)
{
    MonthCalPart *This = impl_from_MonthCalPart_ServiceProvider(iface);

    *ppv = NULL;
    if (IsEqualIID(guid_service, &IIS_IsOleaccProxy))
        return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
    return E_INVALIDARG;
}

static const IServiceProviderVtbl MonthCalPartServiceProviderVtbl = {
    MonthCalPart_ServiceProvider_QueryInterface,
    MonthCalPart_ServiceProvider_AddRef,
    MonthCalPart_ServiceProvider_Release,
    MonthCalPart_ServiceProvider_QueryService
};

static inline MonthCalPart *impl_from_MonthCalPart_AccIdentity(IAccIdentity *iface)
{
    return CONTAINING_RECORD(iface, MonthCalPart, IAccIdentity_iface);
}

static HRESULT WINAPI MonthCalPart_AccIdentity_QueryInterface(IAccIdentity *iface, REFIID riid, void **ppv)
{
    MonthCalPart *This = impl_from_MonthCalPart_AccIdentity(iface);
    return IAccessible_QueryInterface(&This->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI MonthCalPart_AccIdentity_AddRef(IAccIdentity *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart_AccIdentity(iface);
    return IAccessible_AddRef(&This->IAccessible_iface);
}

static ULONG WINAPI MonthCalPart_AccIdentity_Release(IAccIdentity *iface)
{
    MonthCalPart *This = impl_from_MonthCalPart_AccIdentity(iface);
    return IAccessible_Release(&This->IAccessible_iface);
}

static HRESULT WINAPI MonthCalPart_AccIdentity_GetIdentityString(IAccIdentity *iface, DWORD child_id,
        BYTE **str, DWORD *len)
{
    MonthCalPart *This = impl_from_MonthCalPart_AccIdentity(iface);
    DWORD key = 0x4d000000 |
            ((DWORD)(This->part + 1) & 0x3) << 24 |
            ((DWORD)This->calendar & 0xf) << 20 |
            ((DWORD)This->row & 0xf) << 16 |
            (child_id & 0xffff);

    return acc_compose_hwnd_identity(This->hwnd, OBJID_CLIENT, key, str, len);
}

static const IAccIdentityVtbl MonthCalPartAccIdentityVtbl = {
    MonthCalPart_AccIdentity_QueryInterface,
    MonthCalPart_AccIdentity_AddRef,
    MonthCalPart_AccIdentity_Release,
    MonthCalPart_AccIdentity_GetIdentityString
};

HRESULT create_monthcalpart_object(HWND hwnd, int part, int calendar, int row, const IID *iid, void **obj)
{
    MonthCalPart *part_obj;
    HRESULT hr;

    if (!obj)
        return E_INVALIDARG;
    *obj = NULL;
    if (!IsWindow(hwnd) || part < MONTHCALPART_CALENDAR || part > MONTHCALPART_ROW ||
            calendar < 0 || calendar >= 12 || row < 0 || row >= MONTHCAL_ROW_COUNT)
        return E_FAIL;

    part_obj = calloc(1, sizeof(*part_obj));
    if (!part_obj)
        return E_OUTOFMEMORY;
    part_obj->IAccessible_iface.lpVtbl = &MonthCalPartVtbl;
    part_obj->IOleWindow_iface.lpVtbl = &MonthCalPartOleWindowVtbl;
    part_obj->IEnumVARIANT_iface.lpVtbl = &MonthCalPartEnumVARIANTVtbl;
    part_obj->IServiceProvider_iface.lpVtbl = &MonthCalPartServiceProviderVtbl;
    part_obj->IAccIdentity_iface.lpVtbl = &MonthCalPartAccIdentityVtbl;
    part_obj->ref = 1;
    part_obj->hwnd = hwnd;
    part_obj->part = part;
    part_obj->calendar = calendar;
    part_obj->row = row;

    hr = IAccessible_QueryInterface(&part_obj->IAccessible_iface, iid, obj);
    IAccessible_Release(&part_obj->IAccessible_iface);
    return hr;
}
