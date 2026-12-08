/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the accessible object of the mouse cursor
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS

#include <apitest.h>
#include <ole2.h>
#include <oleacc.h>
#include <servprov.h>
#include <initguid.h>

DEFINE_GUID(SID_AccFromDAWrapper, 0x33f139ee, 0xe509, 0x47f7, 0xbf,0x39, 0x83,0x76,0x44,0xf7,0x45,0x76);

static VARIANT child_variant(LONG child_id)
{
    VARIANT v;

    V_VT(&v) = VT_I4;
    V_I4(&v) = child_id;
    return v;
}

static const WCHAR *cursor_name(HCURSOR cursor)
{
    static const struct
    {
        ULONG_PTR id;
        const WCHAR *name;
    }
    names[] =
    {
        { (ULONG_PTR)IDC_ARROW, L"Normal" },
        { (ULONG_PTR)IDC_IBEAM, L"Edit" },
        { (ULONG_PTR)IDC_WAIT, L"Wait" },
        { (ULONG_PTR)IDC_CROSS, L"Graphic" },
        { (ULONG_PTR)IDC_UPARROW, L"Up" },
        { (ULONG_PTR)IDC_SIZENWSE, L"NWSE size" },
        { (ULONG_PTR)IDC_SIZENESW, L"NESW size" },
        { (ULONG_PTR)IDC_SIZEWE, L"Horizontal size" },
        { (ULONG_PTR)IDC_SIZENS, L"Vertical size" },
        { (ULONG_PTR)IDC_SIZEALL, L"Move" },
        { (ULONG_PTR)IDC_NO, L"Forbidden" },
        { (ULONG_PTR)IDC_APPSTARTING, L"App start" },
        { (ULONG_PTR)IDC_HELP, L"Help" },
    };
    ULONG i;

    for (i = 0; i < ARRAYSIZE(names); i++)
    {
        if (LoadCursorW(NULL, MAKEINTRESOURCEW(names[i].id)) == cursor)
            return names[i].name;
    }

    return NULL;
}

static void test_cursor_identity(IAccessible *acc)
{
    IAccIdentity *identity = NULL;
    DWORD len = 0;
    BYTE *str = NULL;
    HRESULT hr;

    hr = IAccessible_QueryInterface(acc, &IID_IAccIdentity, (void **)&identity);
    ok(hr == S_OK, "QueryInterface(IAccIdentity) returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IAccIdentity_GetIdentityString(identity, CHILDID_SELF, &str, &len);
    ok(hr == S_OK, "GetIdentityString returned %#lx\n", hr);
    ok(len == 4 * sizeof(DWORD), "len = %lu\n", len);
    if (hr == S_OK && len == 4 * sizeof(DWORD))
    {
        const DWORD *key = (const DWORD *)str;

        ok(key[0] == 0x80000001, "key[0] = %#lx\n", key[0]);
        ok(key[1] == 0, "key[1] = %#lx\n", key[1]);
        ok(key[2] == (DWORD)OBJID_CURSOR, "key[2] = %#lx\n", key[2]);
        ok(key[3] == CHILDID_SELF, "key[3] = %#lx\n", key[3]);
    }
    CoTaskMemFree(str);
    IAccIdentity_Release(identity);
}

static void test_cursor_wrapper(IAccessible *acc)
{
    IServiceProvider *sp = NULL;
    IUnknown *unk = NULL;
    HRESULT hr;

    hr = IAccessible_QueryInterface(acc, &IID_IServiceProvider, (void **)&sp);
    ok(hr == S_OK, "QueryInterface(IServiceProvider) returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = IServiceProvider_QueryService(sp, &SID_AccFromDAWrapper, &IID_IUnknown, (void **)&unk);
    ok(hr == S_OK, "QueryService(SID_AccFromDAWrapper) returned %#lx\n", hr);
    ok(unk != NULL, "unk = NULL\n");
    if (unk)
        IUnknown_Release(unk);
    IServiceProvider_Release(sp);
}

static void test_cursor_props(IAccessible *acc)
{
    LONG left = -1, top = -1, width = -1, height = -1, count = -1;
    CURSORINFO info = { sizeof(info) };
    IDispatch *parent = (IDispatch *)0xdeadbeef;
    const WCHAR *expected_name;
    BSTR name = NULL;
    VARIANT v;
    HRESULT hr;

    VariantInit(&v);
    hr = IAccessible_get_accRole(acc, child_variant(CHILDID_SELF), &v);
    ok(hr == S_OK, "get_accRole returned %#lx\n", hr);
    ok(V_VT(&v) == VT_I4, "V_VT = %d\n", V_VT(&v));
    ok(V_I4(&v) == ROLE_SYSTEM_CURSOR, "role = %ld\n", V_I4(&v));

    VariantInit(&v);
    hr = IAccessible_get_accRole(acc, child_variant(1), &v);
    ok(hr == E_INVALIDARG, "get_accRole(1) returned %#lx\n", hr);
    ok(V_VT(&v) == VT_EMPTY, "V_VT = %d\n", V_VT(&v));

    ok(GetCursorInfo(&info), "GetCursorInfo failed\n");
    VariantInit(&v);
    hr = IAccessible_get_accState(acc, child_variant(CHILDID_SELF), &v);
    ok(hr == S_OK, "get_accState returned %#lx\n", hr);
    ok(V_VT(&v) == VT_I4, "V_VT = %d\n", V_VT(&v));
    ok(V_I4(&v) == (STATE_SYSTEM_FLOATING | ((info.flags & CURSOR_SHOWING) ? 0 : STATE_SYSTEM_INVISIBLE)),
       "state = %#lx, cursor flags %#lx\n", V_I4(&v), info.flags);

    hr = IAccessible_accLocation(acc, &left, &top, &width, &height, child_variant(CHILDID_SELF));
    ok(hr == S_OK, "accLocation returned %#lx\n", hr);
    ok(left == info.ptScreenPos.x && top == info.ptScreenPos.y, "location %ld,%ld, cursor %ld,%ld\n",
       left, top, info.ptScreenPos.x, info.ptScreenPos.y);
    ok(width == 1 && height == 1, "size %ldx%ld\n", width, height);

    hr = IAccessible_get_accChildCount(acc, &count);
    ok(hr == S_OK, "get_accChildCount returned %#lx\n", hr);
    ok(count == 0, "count = %ld\n", count);

    hr = IAccessible_get_accParent(acc, &parent);
    ok(hr == S_FALSE, "get_accParent returned %#lx\n", hr);
    ok(parent == NULL, "parent = %p\n", parent);
    if (SUCCEEDED(hr) && parent)
        IDispatch_Release(parent);

    hr = IAccessible_get_accName(acc, child_variant(CHILDID_SELF), &name);
    ok(hr == S_OK, "get_accName returned %#lx\n", hr);
    expected_name = cursor_name(info.hCursor);
    if (expected_name)
        ok(name && !wcscmp(name, expected_name), "name = %s, expected %s\n", wine_dbgstr_w(name),
           wine_dbgstr_w(expected_name));
    else
        ok(name != NULL, "name = NULL for cursor %p\n", info.hCursor);
    SysFreeString(name);

    VariantInit(&v);
    hr = IAccessible_accHitTest(acc, info.ptScreenPos.x, info.ptScreenPos.y, &v);
    ok(hr == S_OK, "accHitTest returned %#lx\n", hr);
    ok(V_VT(&v) == VT_I4 && V_I4(&v) == CHILDID_SELF, "V_VT = %d\n", V_VT(&v));

    VariantInit(&v);
    hr = IAccessible_accHitTest(acc, info.ptScreenPos.x + 1, info.ptScreenPos.y, &v);
    ok(hr == S_FALSE, "accHitTest returned %#lx\n", hr);
    ok(V_VT(&v) == VT_EMPTY, "V_VT = %d\n", V_VT(&v));
}

START_TEST(CursorObject)
{
    IAccessible *acc = NULL;
    IUnknown *unk = NULL;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);

    hr = CreateStdAccessibleObject(NULL, OBJID_CLIENT, &IID_IUnknown, (void **)&unk);
    ok(hr == E_FAIL, "CreateStdAccessibleObject(NULL, OBJID_CLIENT) returned %#lx\n", hr);
    ok(unk == NULL, "unk = %p\n", unk);

    hr = AccessibleObjectFromWindow(NULL, OBJID_CURSOR, &IID_IAccessible, (void **)&acc);
    ok(hr == S_OK, "AccessibleObjectFromWindow(NULL, OBJID_CURSOR) returned %#lx\n", hr);
    if (acc)
    {
        test_cursor_wrapper(acc);
        test_cursor_identity(acc);
        test_cursor_props(acc);
        IAccessible_Release(acc);
    }

    CoUninitialize();
}
