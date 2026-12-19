/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO connection activation and initial state
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <ocidl.h>

static const CLSID CLSID_Connection = {0x00000514, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};
static const IID IID_Connection15 = {0x00000515, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};
static const IID IID__Connection = {0x00000550, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};

static void
CheckLong(IDispatch *Connection, PWSTR Name, LONG Expected)
{
    DISPPARAMS Params = {0};
    DISPID Id;
    VARIANT Value;
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Connection, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return;

    VariantInit(&Value);
    hr = IDispatch_Invoke(Connection, Id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &Params, &Value, NULL, NULL);
    ok(hr == S_OK, "Reading %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    ok(V_VT(&Value) == VT_I4, "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Value));
    if (V_VT(&Value) == VT_I4)
        ok(V_I4(&Value) == Expected, "%s is %ld, expected %ld\n", wine_dbgstr_w(Name), V_I4(&Value), Expected);
    VariantClear(&Value);
}

START_TEST(Connection)
{
    static const IID *Interfaces[] = {&IID__Connection, &IID_Connection15, &IID_IConnectionPointContainer};
    IDispatch *Connection = NULL;
    HRESULT hr;
    UINT i;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Connection);
    ok(hr == S_OK && Connection != NULL, "ADODB.Connection activation returned %#lx, %p\n", hr, Connection);
    if (SUCCEEDED(hr) && Connection)
    {
        for (i = 0; i < ARRAYSIZE(Interfaces); i++)
        {
            IUnknown *Object = NULL;
            hr = IDispatch_QueryInterface(Connection, Interfaces[i], (void **)&Object);
            ok(hr == S_OK && Object, "QueryInterface(%s) returned %#lx, %p\n", wine_dbgstr_guid(Interfaces[i]), hr, Object);
            if (SUCCEEDED(hr) && Object)
                IUnknown_Release(Object);
        }
        CheckLong(Connection, L"State", 0);
        CheckLong(Connection, L"ConnectionTimeout", 15);
        CheckLong(Connection, L"CommandTimeout", 30);
        CheckLong(Connection, L"CursorLocation", 2);
        IDispatch_Release(Connection);
    }
    CoUninitialize();
}
