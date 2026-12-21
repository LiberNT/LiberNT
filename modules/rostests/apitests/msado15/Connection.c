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
#include <limits.h>

#define ADO_E_INVALID_ARGUMENT ((HRESULT)0x800a0bb9)
#define ADO_E_ILLEGAL_OPERATION ((HRESULT)0x800a0c93)
#define ADO_E_OBJECT_CLOSED ((HRESULT)0x800a0e78)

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
CheckPropertyResult(PWSTR Name, HRESULT Actual, HRESULT Expected, EXCEPINFO *Exception)
{
    HRESULT ExpectedInvoke = FAILED(Expected) ? DISP_E_EXCEPTION : Expected;

    ok(Actual == ExpectedInvoke, "Accessing %s returned %#lx, expected %#lx\n",
       wine_dbgstr_w(Name), Actual, ExpectedInvoke);
    if (Actual == DISP_E_EXCEPTION && FAILED(Expected))
    {
        if (Exception->pfnDeferredFillIn)
            Exception->pfnDeferredFillIn(Exception);
        ok(Exception->scode == Expected, "%s reported %#lx, expected %#lx\n",
           wine_dbgstr_w(Name), Exception->scode, Expected);
    }
    SysFreeString(Exception->bstrSource);
    SysFreeString(Exception->bstrDescription);
    SysFreeString(Exception->bstrHelpFile);
}

static void
SetProperty(IDispatch *Connection, PWSTR Name, VARIANT *Arg, HRESULT Expected)
{
    DISPID Id, Put = DISPID_PROPERTYPUT;
    EXCEPINFO Exception = {0};
    DISPPARAMS Params = {Arg, &Put, 1, 1};
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Connection, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return;

    hr = IDispatch_Invoke(Connection, Id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYPUT, &Params, NULL, &Exception, NULL);
    CheckPropertyResult(Name, hr, Expected, &Exception);
}

static void
SetLong(IDispatch *Connection, PWSTR Name, LONG Value, HRESULT Expected)
{
    VARIANT Arg;

    VariantInit(&Arg);
    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = Value;
    SetProperty(Connection, Name, &Arg, Expected);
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
        SetLong(Connection, L"IsolationLevel", InvalidLevels[i], ADO_E_INVALID_ARGUMENT);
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

static void
CheckTimeouts(IDispatch *Connection)
{
    static PWSTR Properties[] = {L"CommandTimeout", L"ConnectionTimeout"};
    UINT i;

    for (i = 0; i < ARRAYSIZE(Properties); ++i)
    {
        PWSTR Property = Properties[i];

        SetLong(Connection, Property, 0, S_OK);
        CheckLong(Connection, Property, 0);
        SetLong(Connection, Property, 7, S_OK);
        CheckLong(Connection, Property, 7);
        SetLong(Connection, Property, -1, ADO_E_INVALID_ARGUMENT);
        CheckLong(Connection, Property, 7);
        SetLong(Connection, Property, LONG_MAX, S_OK);
        CheckLong(Connection, Property, LONG_MAX);
        SetLong(Connection, Property, LONG_MIN, ADO_E_INVALID_ARGUMENT);
        CheckLong(Connection, Property, LONG_MAX);
    }
}

static void
CheckCursorLocation(IDispatch *Connection)
{
    UINT i;
    static const LONG Invalid[] = {0, 4, -1, 16};

    CheckLong(Connection, L"CursorLocation", 2);
    for (i = 1; i <= 3; ++i)
    {
        SetLong(Connection, L"CursorLocation", i, S_OK);
        CheckLong(Connection, L"CursorLocation", i);
    }
    for (i = 0; i < ARRAYSIZE(Invalid); ++i)
    {
        SetLong(Connection, L"CursorLocation", Invalid[i], ADO_E_INVALID_ARGUMENT);
        CheckLong(Connection, L"CursorLocation", 3);
    }
}

static void
CheckMode(IDispatch *Connection)
{
    static const LONG Invalid[] = {32, 64, 128, -1, 0x400000, 0x400001, 0x10000000};
    UINT i;

    CheckLong(Connection, L"Mode", 0);
    for (i = 0; i <= 31; ++i)
    {
        SetLong(Connection, L"Mode", i, S_OK);
        CheckLong(Connection, L"Mode", i);
    }
    for (i = 0; i < ARRAYSIZE(Invalid); ++i)
    {
        SetLong(Connection, L"Mode", Invalid[i], ADO_E_ILLEGAL_OPERATION);
        CheckLong(Connection, L"Mode", 31);
    }
}

static void
CheckString(IDispatch *Connection, PWSTR Name, PCWSTR ExpectedText, HRESULT Expected)
{
    DISPPARAMS Params = {0};
    EXCEPINFO Exception = {0};
    DISPID Id;
    VARIANT Value;
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Connection, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return;

    VariantInit(&Value);
    hr = IDispatch_Invoke(Connection, Id, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_PROPERTYGET, &Params, &Value, &Exception, NULL);
    CheckPropertyResult(Name, hr, Expected, &Exception);
    if (SUCCEEDED(hr) && ExpectedText)
    {
        ok(V_VT(&Value) == VT_BSTR, "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Value));
        if (V_VT(&Value) == VT_BSTR)
            ok(V_BSTR(&Value) && !wcscmp(V_BSTR(&Value), ExpectedText), "%s is %s, expected %s\n",
               wine_dbgstr_w(Name), wine_dbgstr_w(V_BSTR(&Value)), wine_dbgstr_w(ExpectedText));
    }
    VariantClear(&Value);
}

static void
SetString(IDispatch *Connection, PWSTR Name, PCWSTR Text, HRESULT Expected)
{
    VARIANT Value;

    VariantInit(&Value);
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(Text);
    if (Text && !V_BSTR(&Value))
    {
        ok(0, "Cannot allocate test string\n");
        return;
    }
    SetProperty(Connection, Name, &Value, Expected);
    VariantClear(&Value);
}

static void
CheckProvider(IDispatch *Connection)
{
    CheckString(Connection, L"Provider", L"MSDASQL", S_OK);
    SetString(Connection, L"Provider", L"MSDASQL.1", S_OK);
    CheckString(Connection, L"Provider", L"MSDASQL.1", S_OK);
    SetString(Connection, L"Provider", L"", ADO_E_INVALID_ARGUMENT);
    CheckString(Connection, L"Provider", L"MSDASQL.1", S_OK);
    SetString(Connection, L"Provider", NULL, ADO_E_INVALID_ARGUMENT);
    CheckString(Connection, L"Provider", L"MSDASQL.1", S_OK);
}

static void
CheckDefaultDatabase(IDispatch *Connection)
{
    CheckString(Connection, L"DefaultDatabase", NULL, ADO_E_OBJECT_CLOSED);
    SetString(Connection, L"DefaultDatabase", L"LaneA", ADO_E_OBJECT_CLOSED);
    SetString(Connection, L"DefaultDatabase", L"", ADO_E_OBJECT_CLOSED);
    SetString(Connection, L"DefaultDatabase", NULL, ADO_E_OBJECT_CLOSED);
    CheckString(Connection, L"DefaultDatabase", NULL, ADO_E_OBJECT_CLOSED);
}

START_TEST(ConnectionConfiguration)
{
    IDispatch *Connection = NULL, *Other = NULL;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Connection);
    ok(hr == S_OK && Connection, "Creating a connection returned %#lx\n", hr);
    if (Connection)
    {
        CheckTimeouts(Connection);
        CheckDefaultDatabase(Connection);
        CheckProvider(Connection);
        CheckMode(Connection);
        CheckCursorLocation(Connection);
        IDispatch_Release(Connection);
    }

    hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Other);
    ok(hr == S_OK && Other, "Creating another connection returned %#lx\n", hr);
    if (Other)
    {
        CheckLong(Other, L"CommandTimeout", 30);
        CheckLong(Other, L"ConnectionTimeout", 15);
        CheckLong(Other, L"CursorLocation", 2);
        CheckLong(Other, L"Mode", 0);
        CheckString(Other, L"Provider", L"MSDASQL", S_OK);
        IDispatch_Release(Other);
    }
    CoUninitialize();
}
