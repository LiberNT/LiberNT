/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the per-class MSAA implementations of standard controls
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#define COBJMACROS

#include <apitest.h>
#include <ole2.h>
#include <oleacc.h>
#include <commctrl.h>

static VARIANT self_child(void)
{
    VARIANT v;

    V_VT(&v) = VT_I4;
    V_I4(&v) = CHILDID_SELF;
    return v;
}

static VARIANT index_child(LONG index)
{
    VARIANT v;

    V_VT(&v) = VT_I4;
    V_I4(&v) = index;
    return v;
}

static IAccessible *acc_from_window(HWND hwnd)
{
    IAccessible *acc = NULL;
    HRESULT hr;

    hr = AccessibleObjectFromWindow(hwnd, OBJID_CLIENT, &IID_IAccessible, (void **)&acc);
    ok(hr == S_OK, "AccessibleObjectFromWindow returned 0x%lx\n", hr);
    ok(acc != NULL, "no IAccessible for %p\n", hwnd);
    return acc;
}

static DWORD role_of(IAccessible *acc, VARIANT child)
{
    VARIANT out;

    VariantInit(&out);
    if (IAccessible_get_accRole(acc, child, &out) != S_OK || V_VT(&out) != VT_I4)
        return 0;
    return V_I4(&out);
}

static DWORD state_of(IAccessible *acc, VARIANT child)
{
    VARIANT out;

    VariantInit(&out);
    if (IAccessible_get_accState(acc, child, &out) != S_OK || V_VT(&out) != VT_I4)
        return 0;
    return V_I4(&out);
}

static void expect_name(IAccessible *acc, VARIANT child, const WCHAR *expected, const char *what)
{
    BSTR name = NULL;
    HRESULT hr;

    hr = IAccessible_get_accName(acc, child, &name);
    if (expected)
    {
        ok(hr == S_OK && name != NULL, "%s: get_accName returned 0x%lx, name %p\n", what, hr, name);
        if (name)
        {
            ok(!wcscmp(name, expected), "%s: name '%ls', expected '%ls'\n", what, name, expected);
            SysFreeString(name);
        }
    }
    else
    {
        if (name)
            SysFreeString(name);
    }
}

static HWND make_parent(void)
{
    static const WCHAR cls[] = L"ControlAccTestClass";
    WNDCLASSW wc = { 0 };

    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = cls;
    RegisterClassW(&wc);
    return CreateWindowExW(0, cls, L"ControlAccTest", WS_OVERLAPPEDWINDOW,
            0, 0, 400, 300, NULL, NULL, wc.hInstance, NULL);
}

static void test_button(HWND parent)
{
    HWND btn = CreateWindowExW(0, L"BUTTON", L"Click Me",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            10, 10, 100, 30, parent, NULL, NULL, NULL);
    IAccessible *acc;
    LONG count = -1;
    VARIANT self = self_child();

    ok(btn != NULL, "button creation failed\n");
    if (!btn)
        return;
    acc = acc_from_window(btn);
    if (!acc)
        return;

    ok(role_of(acc, self) == ROLE_SYSTEM_PUSHBUTTON,
            "button role 0x%lx, expected ROLE_SYSTEM_PUSHBUTTON\n", role_of(acc, self));
    expect_name(acc, self, L"Click Me", "button");
    ok(IAccessible_get_accChildCount(acc, &count) == S_OK && count == 0,
            "button child count %ld\n", count);
    ok(!(state_of(acc, self) & STATE_SYSTEM_UNAVAILABLE),
            "enabled button marked unavailable, state 0x%lx\n", state_of(acc, self));
    IAccessible_Release(acc);

    /* a disabled button must report STATE_SYSTEM_UNAVAILABLE */
    btn = CreateWindowExW(0, L"BUTTON", L"Disabled",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON | WS_DISABLED,
            10, 50, 100, 30, parent, NULL, NULL, NULL);
    acc = acc_from_window(btn);
    if (acc)
    {
        ok(state_of(acc, self) & STATE_SYSTEM_UNAVAILABLE,
                "disabled button not unavailable, state 0x%lx\n", state_of(acc, self));
        IAccessible_Release(acc);
    }
}

static void test_listbox(HWND parent)
{
    HWND lb = CreateWindowExW(0, L"LISTBOX", NULL,
            WS_CHILD | WS_VISIBLE | LBS_NOTIFY,
            10, 10, 120, 100, parent, NULL, NULL, NULL);
    IAccessible *acc;
    LONG count = -1, i;
    VARIANT self = self_child();
    static const WCHAR *items[] = { L"Alpha", L"Beta", L"Gamma" };
    WCHAR what[32];

    ok(lb != NULL, "listbox creation failed\n");
    if (!lb)
        return;
    for (i = 0; i < 3; i++)
        SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)items[i]);
    SendMessageW(lb, LB_SETCURSEL, 1, 0);

    acc = acc_from_window(lb);
    if (!acc)
        return;

    ok(role_of(acc, self) == ROLE_SYSTEM_LIST,
            "listbox role 0x%lx, expected ROLE_SYSTEM_LIST\n", role_of(acc, self));
    ok(IAccessible_get_accChildCount(acc, &count) == S_OK && count == 3,
            "listbox child count %ld, expected 3\n", count);

    for (i = 0; i < 3; i++)
    {
        VARIANT child = index_child(i + 1);

        wsprintfW(what, L"listbox item %ld", i + 1);
        ok(role_of(acc, child) == ROLE_SYSTEM_LISTITEM,
                "item %ld role 0x%lx, expected ROLE_SYSTEM_LISTITEM\n", i + 1, role_of(acc, child));
        expect_name(acc, child, items[i], "listbox item");
    }

    /* the selected item must carry STATE_SYSTEM_SELECTED, the others must not */
    ok(state_of(acc, index_child(2)) & STATE_SYSTEM_SELECTED,
            "selected item 2 lacks STATE_SYSTEM_SELECTED, state 0x%lx\n", state_of(acc, index_child(2)));
    ok(!(state_of(acc, index_child(1)) & STATE_SYSTEM_SELECTED),
            "unselected item 1 has STATE_SYSTEM_SELECTED, state 0x%lx\n", state_of(acc, index_child(1)));
    IAccessible_Release(acc);
}

static void test_combobox(HWND parent)
{
    HWND cb = CreateWindowExW(0, L"COMBOBOX", NULL,
            WS_CHILD | WS_VISIBLE | CBS_DROPDOWN,
            10, 10, 120, 100, parent, NULL, NULL, NULL);
    IAccessible *acc;
    VARIANT self = self_child();

    ok(cb != NULL, "combobox creation failed\n");
    if (!cb)
        return;
    acc = acc_from_window(cb);
    if (!acc)
        return;
    ok(role_of(acc, self) == ROLE_SYSTEM_COMBOBOX,
            "combobox role 0x%lx, expected ROLE_SYSTEM_COMBOBOX\n", role_of(acc, self));
    IAccessible_Release(acc);
}

static void test_treeview(HWND parent)
{
    HWND tv = CreateWindowExW(0, WC_TREEVIEWW, NULL,
            WS_CHILD | WS_VISIBLE | TVS_HASLINES,
            10, 10, 150, 120, parent, NULL, NULL, NULL);
    IAccessible *acc;
    LONG count = -1;
    VARIANT self = self_child();
    TVINSERTSTRUCTW ins = { 0 };
    HTREEITEM root;

    ok(tv != NULL, "treeview creation failed\n");
    if (!tv)
        return;
    ins.hParent = NULL;
    ins.hInsertAfter = TVI_ROOT;
    ins.item.mask = TVIF_TEXT;
    ins.item.pszText = (LPWSTR)L"RootNode";
    root = (HTREEITEM)SendMessageW(tv, TVM_INSERTITEMW, 0, (LPARAM)&ins);
    ok(root != NULL, "treeview insert failed\n");
    ins.hParent = root;
    ins.hInsertAfter = TVI_LAST;
    ins.item.pszText = (LPWSTR)L"ChildNode";
    SendMessageW(tv, TVM_INSERTITEMW, 0, (LPARAM)&ins);

    acc = acc_from_window(tv);
    if (!acc)
        return;
    ok(role_of(acc, self) == ROLE_SYSTEM_OUTLINE,
            "treeview role 0x%lx, expected ROLE_SYSTEM_OUTLINE\n", role_of(acc, self));
    /* Windows 11 exposes the flattened item count here: with one root and one
     * child inserted, the count is exactly 2 (verified black-box on Windows 11) */
    ok(IAccessible_get_accChildCount(acc, &count) == S_OK && count == 2,
            "treeview child count %ld, expected exactly 2\n", count);
    IAccessible_Release(acc);
}

static void test_static_text(HWND parent)
{
    HWND st = CreateWindowExW(0, L"STATIC", L"LabelText",
            WS_CHILD | WS_VISIBLE,
            10, 10, 100, 20, parent, NULL, NULL, NULL);
    IAccessible *acc;
    VARIANT self = self_child();

    ok(st != NULL, "static creation failed\n");
    if (!st)
        return;
    acc = acc_from_window(st);
    if (!acc)
        return;
    ok(role_of(acc, self) == ROLE_SYSTEM_STATICTEXT,
            "static role 0x%lx, expected ROLE_SYSTEM_STATICTEXT\n", role_of(acc, self));
    IAccessible_Release(acc);
}


static void probe_treeview_ids(HWND parent)
{
    HWND tv = CreateWindowExW(0, WC_TREEVIEWW, NULL,
            WS_CHILD | WS_VISIBLE | TVS_HASLINES,
            10, 10, 150, 120, parent, NULL, NULL, NULL);
    IAccessible *acc;
    LONG count = -1, i;
    VARIANT self = self_child();
    TVINSERTSTRUCTW ins = { 0 };
    HTREEITEM root, childnode;
    VARIANT kids[16];
    LONG got = 0;

    if (!tv)
        return;
    ins.hParent = NULL;
    ins.hInsertAfter = TVI_ROOT;
    ins.item.mask = TVIF_TEXT;
    ins.item.pszText = (LPWSTR)L"RootNode";
    root = (HTREEITEM)SendMessageW(tv, TVM_INSERTITEMW, 0, (LPARAM)&ins);
    ins.hParent = root;
    ins.hInsertAfter = TVI_LAST;
    ins.item.pszText = (LPWSTR)L"ChildNode";
    childnode = (HTREEITEM)SendMessageW(tv, TVM_INSERTITEMW, 0, (LPARAM)&ins);
    (void)childnode;

    ShowWindow(parent, SW_SHOW);
    UpdateWindow(parent);
    ShowWindow(tv, SW_SHOW);
    UpdateWindow(tv);

    acc = acc_from_window(tv);
    if (!acc)
        return;

    printf("TVPROBE role_self=0x%lx\n", role_of(acc, self));
    if (IAccessible_get_accChildCount(acc, &count) == S_OK)
        printf("TVPROBE childcount=%ld\n", count);

    /* what ids does AccessibleChildren hand out? */
    for (i = 0; i < 16; i++)
        VariantInit(&kids[i]);
    if (count > 0)
    {
        HRESULT hr = AccessibleChildren(acc, 0, count < 16 ? count : 16, kids, &got);
        printf("TVPROBE accchildren_hr=0x%lx got=%ld\n", hr, got);
        for (i = 0; i < got && i < 16; i++)
            printf("TVPROBE child[%ld] vt=%d val=%ld\n", i, V_VT(&kids[i]),
                    V_VT(&kids[i]) == VT_I4 ? V_I4(&kids[i]) : -1);
    }

    /* query the control's own accessibility ids and test MSAA resolution with them */
    {
        UINT accid_root = (UINT)SendMessageW(tv, TVM_MAPHTREEITEMTOACCID, (WPARAM)root, 0);
        UINT accid_child = (UINT)SendMessageW(tv, TVM_MAPHTREEITEMTOACCID, (WPARAM)childnode, 0);
        HTREEITEM back = (HTREEITEM)SendMessageW(tv, TVM_MAPACCIDTOHTREEITEM, accid_root, 0);

        printf("TVPROBE accid_root=%u accid_child=%u map_back=%p root=%p\n",
                accid_root, accid_child, back, root);
        if (accid_root)
        {
            VARIANT child = index_child((LONG)accid_root);
            VARIANT out;
            BSTR name = NULL;
            HRESULT hrr, hrn;

            VariantInit(&out);
            hrr = IAccessible_get_accRole(acc, child, &out);
            hrn = IAccessible_get_accName(acc, child, &name);
            printf("TVPROBE accid_root_msaa role_hr=0x%lx role=0x%lx name_hr=0x%lx name=%ls\n",
                    hrr, (hrr == S_OK && V_VT(&out) == VT_I4) ? V_I4(&out) : 0xdead,
                    hrn, name ? name : L"(null)");
            if (name)
                SysFreeString(name);
        }
        if (accid_child)
        {
            VARIANT child = index_child((LONG)accid_child);
            VARIANT out;
            BSTR name = NULL;
            HRESULT hrr, hrn;

            VariantInit(&out);
            hrr = IAccessible_get_accRole(acc, child, &out);
            hrn = IAccessible_get_accName(acc, child, &name);
            printf("TVPROBE accid_child_msaa role_hr=0x%lx role=0x%lx name_hr=0x%lx name=%ls\n",
                    hrr, (hrr == S_OK && V_VT(&out) == VT_I4) ? V_I4(&out) : 0xdead,
                    hrn, name ? name : L"(null)");
            if (name)
                SysFreeString(name);
        }
    }

    /* probe direct child ids 1..8 for validity, role and name */
    for (i = 1; i <= 8; i++)
    {
        VARIANT child = index_child(i);
        VARIANT out;
        BSTR name = NULL;
        HRESULT hrr, hrn;

        VariantInit(&out);
        hrr = IAccessible_get_accRole(acc, child, &out);
        hrn = IAccessible_get_accName(acc, child, &name);
        printf("TVPROBE id=%ld role_hr=0x%lx role=0x%lx name_hr=0x%lx name=%ls\n",
                i, hrr, (hrr == S_OK && V_VT(&out) == VT_I4) ? V_I4(&out) : 0xdead,
                hrn, name ? name : L"(null)");
        if (name)
            SysFreeString(name);
    }
    IAccessible_Release(acc);
    DestroyWindow(tv);
}

START_TEST(TVProbe)
{
    HWND parent;

    OleInitialize(NULL);
    parent = make_parent();
    if (!parent)
        return;
    probe_treeview_ids(parent);
    DestroyWindow(parent);
    OleUninitialize();
}

START_TEST(ControlAcc)
{
    HWND parent;

    OleInitialize(NULL);
    parent = make_parent();
    ok(parent != NULL, "parent window creation failed\n");
    if (!parent)
        return;

    test_button(parent);
    test_listbox(parent);
    test_combobox(parent);
    test_treeview(parent);
    test_static_text(parent);

    DestroyWindow(parent);
    OleUninitialize();
}
