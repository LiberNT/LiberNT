/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO connection activation and properties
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

static void
SetLong(IDispatch *Connection, PWSTR Name, LONG Value, HRESULT Expected)
{
    DISPID Id, Put = DISPID_PROPERTYPUT;
    EXCEPINFO Exception = {0};
    VARIANT Arg;
    DISPPARAMS Params = {&Arg, &Put, 1, 1};
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Connection, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return;

    VariantInit(&Arg);
    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = Value;
    hr = IDispatch_Invoke(Connection, Id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYPUT, &Params, NULL, &Exception, NULL);
    ok(hr == Expected, "Setting %s to %ld returned %#lx, expected %#lx\n", wine_dbgstr_w(Name), Value, hr, Expected);
    if (Expected == DISP_E_EXCEPTION)
    {
        if (Exception.pfnDeferredFillIn)
            Exception.pfnDeferredFillIn(&Exception);
        ok(Exception.scode == (HRESULT)0x800a0bb9, "Expected adErrInvalidArgument, got %#lx\n", Exception.scode);
    }
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
}

START_TEST(TransactionProperties)
{
    /* IsolationLevelEnum and XactAttributeEnum from the Windows SDK msado15_Backcompat.idl. */
    static const LONG Levels[] = {-1, 16, 256, 4096, 65536, 1048576};
    static const LONG InvalidLevels[] = {0, 1, 4097, 2097152};
    static const struct
    {
        LONG Input, Expected;
    } Attributes[] = {
        {0x20000, 0x20000}, {0x40000, 0x40000}, {0x60000, 0x60000},
        {0x10000, 0}, {0x20002, 0x20000}, {-1, 0x60000}, {0, 0}
    };
    IDispatch *Connection = NULL, *Other = NULL;
    HRESULT hr;
    UINT i;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Connection);
    ok(hr == S_OK && Connection, "Creating a connection returned %#lx\n", hr);
    if (!Connection)
        goto cleanup;

    CheckLong(Connection, L"IsolationLevel", 4096);
    CheckLong(Connection, L"Attributes", 0);
    for (i = 0; i < ARRAYSIZE(Levels); i++)
    {
        SetLong(Connection, L"IsolationLevel", Levels[i], S_OK);
        CheckLong(Connection, L"IsolationLevel", Levels[i]);
    }
    for (i = 0; i < ARRAYSIZE(InvalidLevels); i++)
    {
        SetLong(Connection, L"IsolationLevel", InvalidLevels[i], DISP_E_EXCEPTION);
        CheckLong(Connection, L"IsolationLevel", 1048576);
    }
    for (i = 0; i < ARRAYSIZE(Attributes); i++)
    {
        SetLong(Connection, L"Attributes", Attributes[i].Input, S_OK);
        CheckLong(Connection, L"Attributes", Attributes[i].Expected);
    }
    CheckLong(Connection, L"IsolationLevel", 1048576);
    SetLong(Connection, L"CursorLocation", 3, S_OK);
    SetLong(Connection, L"Attributes", 0x40000, S_OK);
    SetLong(Connection, L"IsolationLevel", 256, S_OK);
    CheckLong(Connection, L"Attributes", 0x40000);
    CheckLong(Connection, L"IsolationLevel", 256);
    CheckLong(Connection, L"State", 0);

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Other);
    ok(hr == S_OK && Other, "Creating a second connection returned %#lx\n", hr);
    if (Other)
    {
        CheckLong(Other, L"IsolationLevel", 4096);
        CheckLong(Other, L"Attributes", 0);
        IDispatch_Release(Other);
    }
    IDispatch_Release(Connection);

cleanup:
    CoUninitialize();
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
