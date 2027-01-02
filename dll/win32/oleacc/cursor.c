/*
 * PROJECT:     LiberNT Active Accessibility
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Accessible object of the mouse cursor
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS

#include <assert.h>
#include <stdlib.h>

#include "oleacc_private.h"
#include "resource.h"

#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(oleacc);

struct cursor_object
{
    IAccessible IAccessible_iface;
    IAccIdentity IAccIdentity_iface;
    LONG ref;
    HWND caret_window;
};

static const struct
{
    ULONG_PTR id;
    UINT name;
} cursor_names[] =
{
    { (ULONG_PTR)IDC_ARROW, IDS_CURSOR_NORMAL },
    { (ULONG_PTR)IDC_IBEAM, IDS_CURSOR_EDIT },
    { (ULONG_PTR)IDC_WAIT, IDS_CURSOR_WAIT },
    { (ULONG_PTR)IDC_CROSS, IDS_CURSOR_GRAPHIC },
    { (ULONG_PTR)IDC_UPARROW, IDS_CURSOR_UP },
    { (ULONG_PTR)IDC_SIZENWSE, IDS_CURSOR_NWSE_SIZE },
    { (ULONG_PTR)IDC_SIZENESW, IDS_CURSOR_NESW_SIZE },
    { (ULONG_PTR)IDC_SIZEWE, IDS_CURSOR_HORIZONTAL_SIZE },
    { (ULONG_PTR)IDC_SIZENS, IDS_CURSOR_VERTICAL_SIZE },
    { (ULONG_PTR)IDC_SIZEALL, IDS_CURSOR_MOVE },
    { (ULONG_PTR)IDC_NO, IDS_CURSOR_FORBIDDEN },
    { (ULONG_PTR)IDC_APPSTARTING, IDS_CURSOR_APP_START },
    { (ULONG_PTR)IDC_HELP, IDS_CURSOR_HELP },
    { 32631, IDS_CURSOR_PEN }, /* The pen cursor has no IDC_ name in the public headers. */
};

static inline struct cursor_object *impl_from_IAccessible(IAccessible *iface)
{
    return CONTAINING_RECORD(iface, struct cursor_object, IAccessible_iface);
}

static inline struct cursor_object *impl_from_IAccIdentity(IAccIdentity *iface)
{
    return CONTAINING_RECORD(iface, struct cursor_object, IAccIdentity_iface);
}

/* The cursor object has no children: only the object itself is a valid child ID. */
static BOOL cursor_valid_child(VARIANT *child_id)
{
    if (V_VT(child_id) == (VT_BYREF | VT_VARIANT))
        return cursor_valid_child(V_VARIANTREF(child_id));
    if (V_VT(child_id) == VT_EMPTY)
        return TRUE;
    if (V_VT(child_id) == VT_ERROR)
        return V_ERROR(child_id) == DISP_E_PARAMNOTFOUND;
    return V_VT(child_id) == VT_I4 && V_I4(child_id) == CHILDID_SELF;
}

static void cursor_get_info(CURSORINFO *info)
{
    memset(info, 0, sizeof(*info));
    info->cbSize = sizeof(*info);
    if (!GetCursorInfo(info))
        memset(info, 0, sizeof(*info));
}

static BOOL caret_get_info(HWND hwnd, GUITHREADINFO *info)
{
    DWORD thread = GetWindowThreadProcessId(hwnd, NULL);

    info->cbSize = sizeof(*info);
    return thread && GetGUIThreadInfo(thread, info) && info->hwndCaret == hwnd;
}

static BOOL caret_get_bounds(HWND hwnd, RECT *bounds)
{
    GUITHREADINFO info;

    if (!caret_get_info(hwnd, &info))
        return FALSE;

    SetLastError(ERROR_SUCCESS);
    if (!MapWindowPoints(hwnd, NULL, (POINT *)&info.rcCaret, 2) && GetLastError())
        return FALSE;

    *bounds = info.rcCaret;
    return TRUE;
}

static HRESULT WINAPI cursor_QueryInterface(IAccessible *iface, REFIID riid, void **ppv)
{
    struct cursor_object *cursor = impl_from_IAccessible(iface);

    TRACE("%p, %s, %p\n", iface, debugstr_guid(riid), ppv);

    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDispatch) || IsEqualIID(riid, &IID_IAccessible))
        *ppv = &cursor->IAccessible_iface;
    else if (IsEqualIID(riid, &IID_IAccIdentity))
        *ppv = &cursor->IAccIdentity_iface;
    else
    {
        /* TODO: IEnumVARIANT, IOleWindow and IServiceProvider of the standard objects */
        return E_NOINTERFACE;
    }

    IUnknown_AddRef((IUnknown *)*ppv);
    return S_OK;
}

static ULONG WINAPI cursor_AddRef(IAccessible *iface)
{
    struct cursor_object *cursor = impl_from_IAccessible(iface);
    ULONG ref = InterlockedIncrement(&cursor->ref);

    TRACE("%p, refcount %lu\n", cursor, ref);
    assert(ref > 1);
    return ref;
}

static ULONG WINAPI cursor_Release(IAccessible *iface)
{
    struct cursor_object *cursor = impl_from_IAccessible(iface);
    ULONG ref = InterlockedDecrement(&cursor->ref);

    TRACE("%p, refcount %lu\n", cursor, ref);
    assert(ref != (ULONG)-1);
    if (!ref)
        free(cursor);
    return ref;
}

static HRESULT WINAPI cursor_GetTypeInfoCount(IAccessible *iface, UINT *count)
{
    /* TODO: IDispatch of the standard objects */
    FIXME("%p, %p\n", iface, count);
    return E_NOTIMPL;
}

static HRESULT WINAPI cursor_GetTypeInfo(IAccessible *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    FIXME("%p, %u, %#lx, %p\n", iface, index, lcid, info);
    return E_NOTIMPL;
}

static HRESULT WINAPI cursor_GetIDsOfNames(IAccessible *iface, REFIID riid, LPOLESTR *names, UINT count,
        LCID lcid, DISPID *dispids)
{
    FIXME("%p, %s, %p, %u, %#lx, %p\n", iface, debugstr_guid(riid), names, count, lcid, dispids);
    return E_NOTIMPL;
}

static HRESULT WINAPI cursor_Invoke(IAccessible *iface, DISPID dispid, REFIID riid, LCID lcid, WORD flags,
        DISPPARAMS *params, VARIANT *result, EXCEPINFO *excep_info, UINT *arg_err)
{
    FIXME("%p, %ld, %s, %#lx, %#x, %p, %p, %p, %p\n", iface, dispid, debugstr_guid(riid), lcid, flags, params,
            result, excep_info, arg_err);
    return E_NOTIMPL;
}

static HRESULT WINAPI cursor_get_accParent(IAccessible *iface, IDispatch **parent)
{
    struct cursor_object *cursor = impl_from_IAccessible(iface);

    TRACE("%p, %p\n", iface, parent);

    *parent = NULL;
    if (cursor->caret_window && IsWindow(cursor->caret_window))
        return create_window_object(cursor->caret_window, &IID_IDispatch, (void **)parent);

    return S_FALSE;
}

static HRESULT WINAPI cursor_get_accChildCount(IAccessible *iface, LONG *count)
{
    TRACE("%p, %p\n", iface, count);

    *count = 0;
    return S_OK;
}

static HRESULT WINAPI cursor_get_accChild(IAccessible *iface, VARIANT child_id, IDispatch **child)
{
    TRACE("%p, %s, %p\n", iface, debugstr_variant(&child_id), child);

    *child = NULL;
    return E_INVALIDARG;
}

static HRESULT WINAPI cursor_get_accName(IAccessible *iface, VARIANT child_id, BSTR *name)
{
    struct cursor_object *cursor = impl_from_IAccessible(iface);
    CURSORINFO info;
    UINT id = IDS_CURSOR_UNKNOWN;
    unsigned int i;

    TRACE("%p, %s, %p\n", iface, debugstr_variant(&child_id), name);

    *name = NULL;
    if (!cursor_valid_child(&child_id))
        return E_INVALIDARG;

    if (cursor->caret_window)
        return acc_load_string(IDS_CURSOR_EDIT, name);

    cursor_get_info(&info);
    for (i = 0; i < ARRAY_SIZE(cursor_names); i++)
    {
        if (info.hCursor && info.hCursor == LoadCursorW(NULL, MAKEINTRESOURCEW(cursor_names[i].id)))
        {
            id = cursor_names[i].name;
            break;
        }
    }

    return acc_load_string(id, name);
}

static HRESULT cursor_no_string(VARIANT *child_id, BSTR *out)
{
    *out = NULL;
    return cursor_valid_child(child_id) ? S_FALSE : E_INVALIDARG;
}

static HRESULT WINAPI cursor_get_accValue(IAccessible *iface, VARIANT child_id, BSTR *value)
{
    TRACE("%p, %s, %p\n", iface, debugstr_variant(&child_id), value);
    return cursor_no_string(&child_id, value);
}

static HRESULT WINAPI cursor_get_accDescription(IAccessible *iface, VARIANT child_id, BSTR *description)
{
    TRACE("%p, %s, %p\n", iface, debugstr_variant(&child_id), description);
    return cursor_no_string(&child_id, description);
}

static HRESULT WINAPI cursor_get_accRole(IAccessible *iface, VARIANT child_id, VARIANT *role)
{
    struct cursor_object *cursor = impl_from_IAccessible(iface);

    TRACE("%p, %s, %p\n", iface, debugstr_variant(&child_id), role);

    V_VT(role) = VT_EMPTY;
    if (!cursor_valid_child(&child_id))
        return E_INVALIDARG;

    V_VT(role) = VT_I4;
    V_I4(role) = cursor->caret_window ? ROLE_SYSTEM_CARET : ROLE_SYSTEM_CURSOR;
    return S_OK;
}

static HRESULT WINAPI cursor_get_accState(IAccessible *iface, VARIANT child_id, VARIANT *state)
{
    struct cursor_object *cursor = impl_from_IAccessible(iface);
    CURSORINFO info;

    TRACE("%p, %s, %p\n", iface, debugstr_variant(&child_id), state);

    V_VT(state) = VT_EMPTY;
    if (!cursor_valid_child(&child_id))
        return E_INVALIDARG;

    if (cursor->caret_window)
    {
        GUITHREADINFO gui;
        BOOL available = caret_get_info(cursor->caret_window, &gui);

        V_VT(state) = VT_I4;
        V_I4(state) = available && (gui.flags & GUI_CARETBLINKING) ? 0 : STATE_SYSTEM_INVISIBLE;
        return available ? S_OK : S_FALSE;
    }

    cursor_get_info(&info);
    V_VT(state) = VT_I4;
    V_I4(state) = STATE_SYSTEM_FLOATING;
    if (!(info.flags & CURSOR_SHOWING))
        V_I4(state) |= STATE_SYSTEM_INVISIBLE;
    return S_OK;
}

static HRESULT WINAPI cursor_get_accHelp(IAccessible *iface, VARIANT child_id, BSTR *help)
{
    TRACE("%p, %s, %p\n", iface, debugstr_variant(&child_id), help);
    return cursor_no_string(&child_id, help);
}

static HRESULT WINAPI cursor_get_accHelpTopic(IAccessible *iface, BSTR *help_file, VARIANT child_id,
        LONG *topic_id)
{
    TRACE("%p, %p, %s, %p\n", iface, help_file, debugstr_variant(&child_id), topic_id);

    *topic_id = 0;
    return cursor_no_string(&child_id, help_file);
}

static HRESULT WINAPI cursor_get_accKeyboardShortcut(IAccessible *iface, VARIANT child_id, BSTR *shortcut)
{
    TRACE("%p, %s, %p\n", iface, debugstr_variant(&child_id), shortcut);
    return cursor_no_string(&child_id, shortcut);
}

static HRESULT WINAPI cursor_get_accFocus(IAccessible *iface, VARIANT *focus)
{
    TRACE("%p, %p\n", iface, focus);

    V_VT(focus) = VT_EMPTY;
    return S_FALSE;
}

static HRESULT WINAPI cursor_get_accSelection(IAccessible *iface, VARIANT *selection)
{
    TRACE("%p, %p\n", iface, selection);

    V_VT(selection) = VT_EMPTY;
    return S_FALSE;
}

static HRESULT WINAPI cursor_get_accDefaultAction(IAccessible *iface, VARIANT child_id, BSTR *action)
{
    TRACE("%p, %s, %p\n", iface, debugstr_variant(&child_id), action);
    return cursor_no_string(&child_id, action);
}

static HRESULT WINAPI cursor_accSelect(IAccessible *iface, LONG flags, VARIANT child_id)
{
    /* TODO: selection of the standard objects */
    FIXME("%p, %#lx, %s\n", iface, flags, debugstr_variant(&child_id));
    return E_NOTIMPL;
}

static HRESULT WINAPI cursor_accLocation(IAccessible *iface, LONG *left, LONG *top, LONG *width, LONG *height,
        VARIANT child_id)
{
    struct cursor_object *cursor = impl_from_IAccessible(iface);
    CURSORINFO info;

    TRACE("%p, %p, %p, %p, %p, %s\n", iface, left, top, width, height, debugstr_variant(&child_id));

    *left = *top = *width = *height = 0;
    if (!cursor_valid_child(&child_id))
        return E_INVALIDARG;

    if (cursor->caret_window)
    {
        RECT bounds;

        if (!caret_get_bounds(cursor->caret_window, &bounds))
            return S_FALSE;

        *left = bounds.left;
        *top = bounds.top;
        *width = bounds.right - bounds.left;
        *height = bounds.bottom - bounds.top;
        return S_OK;
    }

    cursor_get_info(&info);
    *left = info.ptScreenPos.x;
    *top = info.ptScreenPos.y;
    *width = 1;
    *height = 1;
    return S_OK;
}

static HRESULT WINAPI cursor_accNavigate(IAccessible *iface, LONG dir, VARIANT start, VARIANT *end)
{
    /* TODO: navigation of the standard objects */
    FIXME("%p, %ld, %s, %p\n", iface, dir, debugstr_variant(&start), end);
    V_VT(end) = VT_EMPTY;
    return E_NOTIMPL;
}

static HRESULT WINAPI cursor_accHitTest(IAccessible *iface, LONG left, LONG top, VARIANT *child_id)
{
    struct cursor_object *cursor = impl_from_IAccessible(iface);

    TRACE("%p, %ld, %ld, %p\n", iface, left, top, child_id);

    V_VT(child_id) = VT_EMPTY;
    if (cursor->caret_window)
    {
        RECT bounds;
        POINT point = {left, top};

        if (!caret_get_bounds(cursor->caret_window, &bounds) || !PtInRect(&bounds, point))
            return S_FALSE;
    }
    else
    {
        CURSORINFO info;

        cursor_get_info(&info);
        if (left != info.ptScreenPos.x || top != info.ptScreenPos.y)
            return S_FALSE;
    }

    V_VT(child_id) = VT_I4;
    V_I4(child_id) = CHILDID_SELF;
    return S_OK;
}

static HRESULT WINAPI cursor_accDoDefaultAction(IAccessible *iface, VARIANT child_id)
{
    TRACE("%p, %s\n", iface, debugstr_variant(&child_id));
    return cursor_valid_child(&child_id) ? S_FALSE : E_INVALIDARG;
}

static HRESULT WINAPI cursor_put_accName(IAccessible *iface, VARIANT child_id, BSTR name)
{
    TRACE("%p, %s, %s\n", iface, debugstr_variant(&child_id), debugstr_w(name));
    return cursor_valid_child(&child_id) ? S_FALSE : E_INVALIDARG;
}

static HRESULT WINAPI cursor_put_accValue(IAccessible *iface, VARIANT child_id, BSTR value)
{
    TRACE("%p, %s, %s\n", iface, debugstr_variant(&child_id), debugstr_w(value));
    return cursor_valid_child(&child_id) ? S_FALSE : E_INVALIDARG;
}

static const IAccessibleVtbl cursor_vtbl =
{
    cursor_QueryInterface,
    cursor_AddRef,
    cursor_Release,
    cursor_GetTypeInfoCount,
    cursor_GetTypeInfo,
    cursor_GetIDsOfNames,
    cursor_Invoke,
    cursor_get_accParent,
    cursor_get_accChildCount,
    cursor_get_accChild,
    cursor_get_accName,
    cursor_get_accValue,
    cursor_get_accDescription,
    cursor_get_accRole,
    cursor_get_accState,
    cursor_get_accHelp,
    cursor_get_accHelpTopic,
    cursor_get_accKeyboardShortcut,
    cursor_get_accFocus,
    cursor_get_accSelection,
    cursor_get_accDefaultAction,
    cursor_accSelect,
    cursor_accLocation,
    cursor_accNavigate,
    cursor_accHitTest,
    cursor_accDoDefaultAction,
    cursor_put_accName,
    cursor_put_accValue,
};

static HRESULT WINAPI cursor_identity_QueryInterface(IAccIdentity *iface, REFIID riid, void **ppv)
{
    return cursor_QueryInterface(&impl_from_IAccIdentity(iface)->IAccessible_iface, riid, ppv);
}

static ULONG WINAPI cursor_identity_AddRef(IAccIdentity *iface)
{
    return cursor_AddRef(&impl_from_IAccIdentity(iface)->IAccessible_iface);
}

static ULONG WINAPI cursor_identity_Release(IAccIdentity *iface)
{
    return cursor_Release(&impl_from_IAccIdentity(iface)->IAccessible_iface);
}

static HRESULT WINAPI cursor_identity_GetIdentityString(IAccIdentity *iface, DWORD child_id, BYTE **str,
        DWORD *len)
{
    struct cursor_object *cursor = impl_from_IAccIdentity(iface);

    TRACE("%p, %lu, %p, %p\n", iface, child_id, str, len);

    return acc_compose_hwnd_identity(cursor->caret_window, cursor->caret_window ? OBJID_CARET : OBJID_CURSOR,
                                     child_id, str, len);
}

static const IAccIdentityVtbl cursor_identity_vtbl =
{
    cursor_identity_QueryInterface,
    cursor_identity_AddRef,
    cursor_identity_Release,
    cursor_identity_GetIdentityString,
};

static HRESULT create_cursor_or_caret_object(HWND caret_window, const IID *riid, void **obj)
{
    struct cursor_object *cursor;
    HRESULT hr;

    assert(obj);
    *obj = NULL;
    if (!(cursor = calloc(1, sizeof(*cursor))))
        return E_OUTOFMEMORY;

    cursor->IAccessible_iface.lpVtbl = &cursor_vtbl;
    cursor->IAccIdentity_iface.lpVtbl = &cursor_identity_vtbl;
    cursor->ref = 1;
    cursor->caret_window = caret_window;

    hr = IAccessible_QueryInterface(&cursor->IAccessible_iface, riid, obj);
    IAccessible_Release(&cursor->IAccessible_iface);
    return hr;
}

HRESULT create_cursor_object(const IID *riid, void **obj)
{
    return create_cursor_or_caret_object(NULL, riid, obj);
}

HRESULT create_caret_object(HWND hwnd, const IID *riid, void **obj)
{
    if (!IsWindow(hwnd))
        return E_FAIL;

    return create_cursor_or_caret_object(hwnd, riid, obj);
}
