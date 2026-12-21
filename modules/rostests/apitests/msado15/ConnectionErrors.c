/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO Connection error collection
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>

#define ADO_E_ITEM_NOT_FOUND ((HRESULT)0x800a0cc1)
#define ADO_E_OBJECT_CLOSED ((HRESULT)0x800a0e78)
#define ADO_E_PROVIDER_NOT_FOUND ((HRESULT)0x800a0e7a)

static const CLSID CLSID_Connection = {0x00000514, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};

static HRESULT
Invoke(IDispatch *Object, PWSTR Name, WORD Flags, VARIANT *Args, UINT Count, VARIANT *Value, HRESULT Expected)
{
    DISPPARAMS Params = {Args, NULL, Count, 0};
    EXCEPINFO Excep = {0};
    DISPID Id;
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Object, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return hr;

    hr = IDispatch_Invoke(Object, Id, &IID_NULL, LOCALE_USER_DEFAULT, Flags, &Params, Value, &Excep, NULL);
    ok(hr == (FAILED(Expected) ? DISP_E_EXCEPTION : Expected), "%s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(Expected) && hr == DISP_E_EXCEPTION)
    {
        if (Excep.pfnDeferredFillIn)
            Excep.pfnDeferredFillIn(&Excep);
        ok(Excep.scode == Expected, "%s reported %#lx, expected %#lx\n",
           wine_dbgstr_w(Name), Excep.scode, Expected);
    }
    SysFreeString(Excep.bstrSource);
    SysFreeString(Excep.bstrDescription);
    SysFreeString(Excep.bstrHelpFile);
    return hr;
}

static IDispatch *
NewConnection(void)
{
    IDispatch *Connection = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_Connection, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Connection);

    ok(hr == S_OK, "Connection activation returned %#lx\n", hr);
    return Connection;
}

static IDispatch *
ReadErrors(IDispatch *Connection)
{
    VARIANT Value;
    HRESULT hr;

    VariantInit(&Value);
    hr = Invoke(Connection, L"Errors", DISPATCH_PROPERTYGET, NULL, 0, &Value, S_OK);
    if (SUCCEEDED(hr))
    {
        ok(V_VT(&Value) == VT_DISPATCH && V_DISPATCH(&Value), "Errors returned type %u\n", V_VT(&Value));
        if (V_VT(&Value) == VT_DISPATCH)
            return V_DISPATCH(&Value);
    }
    VariantClear(&Value);
    return NULL;
}

static void
CheckCount(IDispatch *Errors, LONG Expected)
{
    VARIANT Value;

    VariantInit(&Value);
    Invoke(Errors, L"Count", DISPATCH_PROPERTYGET, NULL, 0, &Value, S_OK);
    ok(V_VT(&Value) == VT_I4, "Count returned type %u\n", V_VT(&Value));
    if (V_VT(&Value) == VT_I4)
        ok(V_I4(&Value) == Expected, "Count is %ld, expected %ld\n", V_I4(&Value), Expected);
    VariantClear(&Value);
}

static void
CheckMissingItem(IDispatch *Errors, VARIANT Key)
{
    VARIANT Value;

    VariantInit(&Value);
    Invoke(Errors, L"Item", DISPATCH_PROPERTYGET, &Key, 1, &Value, ADO_E_ITEM_NOT_FOUND);
    VariantClear(&Value);
}

static void TestEmptyEnumerator(IDispatch *Errors);

static void
TestEmptyErrors(void)
{
    IDispatch *Connection = NewConnection(), *Errors, *Again;
    IUnknown *FirstIdentity = NULL, *SecondIdentity = NULL;
    VARIANT Index = {0};
    HRESULT hr;

    if (!Connection)
        return;

    Errors = ReadErrors(Connection);
    Again = ReadErrors(Connection);
    if (Errors && Again)
    {
        hr = IDispatch_QueryInterface(Errors, &IID_IUnknown, (void **)&FirstIdentity);
        ok(hr == S_OK, "First Errors IUnknown returned %#lx\n", hr);
        hr = IDispatch_QueryInterface(Again, &IID_IUnknown, (void **)&SecondIdentity);
        ok(hr == S_OK, "Second Errors IUnknown returned %#lx\n", hr);
        ok(FirstIdentity && FirstIdentity == SecondIdentity, "The collection identity changed\n");
    }
    if (FirstIdentity)
        IUnknown_Release(FirstIdentity);
    if (SecondIdentity)
        IUnknown_Release(SecondIdentity);
    if (Again)
        IDispatch_Release(Again);
    if (!Errors)
    {
        IDispatch_Release(Connection);
        return;
    }

    CheckCount(Errors, 0);
    CheckMissingItem(Errors, Index);
    V_VT(&Index) = VT_I4;
    V_I4(&Index) = 0;
    CheckMissingItem(Errors, Index);
    V_I4(&Index) = -1;
    CheckMissingItem(Errors, Index);
    V_VT(&Index) = VT_BSTR;
    V_BSTR(&Index) = SysAllocString(L"0");
    ok(V_BSTR(&Index) != NULL, "Allocating the string index failed\n");
    if (V_BSTR(&Index))
        CheckMissingItem(Errors, Index);
    VariantClear(&Index);

    Invoke(Errors, L"Refresh", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Errors, L"Clear", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Connection, L"Close", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    IDispatch_Release(Connection);

    CheckCount(Errors, 0);
    Invoke(Errors, L"Clear", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    TestEmptyEnumerator(Errors);
    IDispatch_Release(Errors);
}

static void
TestEmptyEnumerator(IDispatch *Errors)
{
    DISPPARAMS Params = {0};
    IEnumVARIANT *Enumerator = NULL, *Clone = NULL;
    VARIANT Object, Value;
    ULONG Fetched = 99;
    HRESULT hr;

    VariantInit(&Object);
    hr = IDispatch_Invoke(Errors, DISPID_NEWENUM, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD | DISPATCH_PROPERTYGET,
                          &Params, &Object, NULL, NULL);
    ok(hr == S_OK, "Requesting the enumerator returned %#lx\n", hr);
    ok(V_VT(&Object) == VT_UNKNOWN && V_UNKNOWN(&Object), "_NewEnum returned type %u\n", V_VT(&Object));
    if (SUCCEEDED(hr) && V_VT(&Object) == VT_UNKNOWN && V_UNKNOWN(&Object))
    {
        hr = IUnknown_QueryInterface(V_UNKNOWN(&Object), &IID_IEnumVARIANT, (void **)&Enumerator);
        ok(hr == S_OK, "Enumerator QueryInterface returned %#lx\n", hr);
    }
    VariantClear(&Object);
    if (!Enumerator)
        return;

    VariantInit(&Value);
    hr = IEnumVARIANT_Next(Enumerator, 1, &Value, &Fetched);
    ok(hr == S_FALSE && Fetched == 0, "Next returned %#lx and %lu items\n", hr, Fetched);
    VariantClear(&Value);
    hr = IEnumVARIANT_Skip(Enumerator, 1);
    ok(hr == S_FALSE, "Skip returned %#lx\n", hr);
    hr = IEnumVARIANT_Reset(Enumerator);
    ok(hr == S_OK, "Reset returned %#lx\n", hr);
    hr = IEnumVARIANT_Clone(Enumerator, &Clone);
    ok(hr == S_OK && Clone, "Clone returned %#lx and %p\n", hr, Clone);
    IEnumVARIANT_Release(Enumerator);
    if (Clone)
    {
        Fetched = 99;
        hr = IEnumVARIANT_Next(Clone, 1, &Value, &Fetched);
        ok(hr == S_FALSE && Fetched == 0, "Clone Next returned %#lx and %lu items\n", hr, Fetched);
        VariantClear(&Value);
        IEnumVARIANT_Release(Clone);
    }
}

static void
TestMissingProvider(void)
{
    IDispatch *Connection = NewConnection(), *Errors;
    VARIANT Source, State;

    if (!Connection)
        return;

    VariantInit(&Source);
    V_VT(&Source) = VT_BSTR;
    V_BSTR(&Source) = SysAllocString(L"Provider=LiberNT_Probe_No_Provider;");
    ok(V_BSTR(&Source) != NULL, "Allocating the provider name failed\n");
    if (V_BSTR(&Source))
        Invoke(Connection, L"Open", DISPATCH_METHOD, &Source, 1, NULL, ADO_E_PROVIDER_NOT_FOUND);
    VariantClear(&Source);

    VariantInit(&State);
    Invoke(Connection, L"State", DISPATCH_PROPERTYGET, NULL, 0, &State, S_OK);
    ok(V_VT(&State) == VT_I4 && V_I4(&State) == 0, "The failed open did not leave the connection closed\n");
    VariantClear(&State);
    Errors = ReadErrors(Connection);
    if (Errors)
    {
        CheckCount(Errors, 0);
        IDispatch_Release(Errors);
    }
    IDispatch_Release(Connection);
}

static void
TestClosedTransactions(void)
{
    IDispatch *Connection = NewConnection(), *Errors;

    if (!Connection)
        return;
    Errors = ReadErrors(Connection);
    Invoke(Connection, L"BeginTrans", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    Invoke(Connection, L"CommitTrans", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    Invoke(Connection, L"RollbackTrans", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    if (Errors)
    {
        CheckCount(Errors, 0);
        IDispatch_Release(Errors);
    }
    IDispatch_Release(Connection);
}

static void
TestIdleCancel(void)
{
    IDispatch *Connection = NewConnection(), *Errors;

    if (!Connection)
        return;
    Invoke(Connection, L"Cancel", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Connection, L"Cancel", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Errors = ReadErrors(Connection);
    if (Errors)
    {
        CheckCount(Errors, 0);
        IDispatch_Release(Errors);
    }
    IDispatch_Release(Connection);
}

START_TEST(ConnectionErrors)
{
    HRESULT hr = CoInitialize(NULL);

    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    TestEmptyErrors();
    TestMissingProvider();
    TestClosedTransactions();
    TestIdleCancel();
    CoUninitialize();
}
