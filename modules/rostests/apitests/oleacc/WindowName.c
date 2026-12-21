/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the name of the window object of a child window
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <oleacc.h>

static void TestName(HWND hwnd, LONG ObjectId, const WCHAR *Expected)
{
    IAccessible *Accessible = NULL;
    VARIANT Child;
    BSTR Name;
    HRESULT hr;

    hr = AccessibleObjectFromWindow(hwnd, ObjectId, &IID_IAccessible, (void **)&Accessible);
    ok(hr == S_OK, "AccessibleObjectFromWindow(%ld) returned 0x%08lx\n", ObjectId, hr);
    if (FAILED(hr))
        return;

    V_VT(&Child) = VT_I4;
    V_I4(&Child) = CHILDID_SELF;
    Name = (BSTR)(ULONG_PTR)0xdeadbeef;
    hr = IAccessible_get_accName(Accessible, Child, &Name);
    if (Expected)
    {
        ok(hr == S_OK, "object %ld: get_accName returned 0x%08lx\n", ObjectId, hr);
        if (hr == S_OK)
        {
            ok(Name && !wcscmp(Name, Expected), "object %ld: name '%S', expected '%S'\n", ObjectId,
               Name ? Name : L"(null)", Expected);
            SysFreeString(Name);
        }
    }
    else
    {
        ok(hr == S_FALSE, "object %ld: get_accName returned 0x%08lx\n", ObjectId, hr);
        ok(Name == NULL, "object %ld: name %p\n", ObjectId, Name);
    }

    V_I4(&Child) = 1;
    Name = (BSTR)(ULONG_PTR)0xdeadbeef;
    hr = IAccessible_get_accName(Accessible, Child, &Name);
    ok(hr == E_INVALIDARG, "object %ld: get_accName(1) returned 0x%08lx\n", ObjectId, hr);
    ok(Name == NULL, "object %ld: name of child 1 %p\n", ObjectId, Name);

    IAccessible_Release(Accessible);
}

START_TEST(WindowName)
{
    HWND Parent, Button, Doubled, Empty;

    CoInitialize(NULL);
    Parent = CreateWindowExW(0, L"STATIC", L"Parent", WS_OVERLAPPEDWINDOW, 0, 0, 300, 200, NULL, NULL, NULL, NULL);
    ok(Parent != NULL, "CreateWindowExW failed with %lu\n", GetLastError());
    if (!Parent)
        return;
    Button = CreateWindowExW(0, L"BUTTON", L"&OK", WS_CHILD | WS_VISIBLE, 0, 0, 80, 20, Parent, NULL, NULL, NULL);
    Doubled = CreateWindowExW(0, L"BUTTON", L"A&&B &C", WS_CHILD | WS_VISIBLE, 0, 30, 80, 20, Parent, NULL, NULL,
                              NULL);
    Empty = CreateWindowExW(0, L"BUTTON", L"", WS_CHILD | WS_VISIBLE, 0, 60, 80, 20, Parent, NULL, NULL, NULL);
    ok(Button && Doubled && Empty, "CreateWindowExW failed with %lu\n", GetLastError());

    TestName(Button, OBJID_WINDOW, L"OK");
    TestName(Button, OBJID_CLIENT, L"OK");
    TestName(Doubled, OBJID_WINDOW, L"A&B &C");
    TestName(Doubled, OBJID_CLIENT, L"A&B &C");
    TestName(Empty, OBJID_WINDOW, NULL);
    TestName(Empty, OBJID_CLIENT, NULL);

    DestroyWindow(Parent);
    CoUninitialize();
}
