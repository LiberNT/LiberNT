/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Disconnected ADO Recordset configuration
 * COPYRIGHT:   Copyright 2026 Li Pi <lpi@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <ocidl.h>

#define ADO_E_INVALID_ARGUMENT ((HRESULT)0x800a0bb9)
#define ADO_E_OBJECT_CLOSED ((HRESULT)0x800a0e78)
#define ADO_E_OBJECT_OPEN ((HRESULT)0x800a0e79)
#define ADO_E_NO_CURRENT_RECORD ((HRESULT)0x800a0bcd)

static const CLSID CLSID_Recordset = {0x00000535, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};

static HRESULT
Invoke(IDispatch *Object, PWSTR Name, WORD Flags, VARIANT *Args, UINT Count, VARIANT *Result, HRESULT Expected)
{
    DISPID Id, Put = DISPID_PROPERTYPUT;
    DISPPARAMS Params = {Args, NULL, Count, 0};
    EXCEPINFO Exception = {0};
    HRESULT hr;

    hr = IDispatch_GetIDsOfNames(Object, &IID_NULL, &Name, 1, LOCALE_USER_DEFAULT, &Id);
    ok(hr == S_OK, "Lookup of %s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (FAILED(hr))
        return hr;
    if (Flags == DISPATCH_PROPERTYPUT)
    {
        Params.cNamedArgs = 1;
        Params.rgdispidNamedArgs = &Put;
    }
    hr = IDispatch_Invoke(Object, Id, &IID_NULL, LOCALE_USER_DEFAULT, Flags, &Params, Result, &Exception, NULL);
    ok(hr == (FAILED(Expected) ? DISP_E_EXCEPTION : Expected), "%s returned %#lx\n", wine_dbgstr_w(Name), hr);
    if (hr == DISP_E_EXCEPTION && FAILED(Expected))
    {
        if (Exception.pfnDeferredFillIn)
            Exception.pfnDeferredFillIn(&Exception);
        ok(Exception.scode == Expected, "%s reported %#lx, expected %#lx\n",
           wine_dbgstr_w(Name), Exception.scode, Expected);
    }
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
    return hr;
}

static void
CheckLong(IDispatch *Object, PWSTR Name, LONG Expected)
{
    VARIANT Result;
    VariantInit(&Result);
    Invoke(Object, Name, DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    ok(V_VT(&Result) == VT_I4 || V_VT(&Result) == VT_I8, "%s returned type %u\n", wine_dbgstr_w(Name), V_VT(&Result));
    if (V_VT(&Result) == VT_I4)
        ok(V_I4(&Result) == Expected, "%s is %ld, expected %ld\n", wine_dbgstr_w(Name), V_I4(&Result), Expected);
    else if (V_VT(&Result) == VT_I8)
        ok(V_I8(&Result) == Expected, "%s is %I64d, expected %ld\n", wine_dbgstr_w(Name), V_I8(&Result), Expected);
    VariantClear(&Result);
}

static void
PutLong(IDispatch *Object, PWSTR Name, LONG Value, HRESULT Expected)
{
    VARIANT Arg = {0};
    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = Value;
    Invoke(Object, Name, DISPATCH_PROPERTYPUT, &Arg, 1, NULL, Expected);
}

static IDispatch *
NewRecordset(void)
{
    IDispatch *Recordset = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_Recordset, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Recordset);
    ok(hr == S_OK, "Recordset activation returned %#lx\n", hr);
    return Recordset;
}

static BOOL
OpenRecordset(IDispatch *Recordset)
{
    VARIANT Fields, Args[3] = {0};
    HRESULT hr;

    VariantInit(&Fields);
    Invoke(Recordset, L"Fields", DISPATCH_PROPERTYGET, NULL, 0, &Fields, S_OK);
    ok(V_VT(&Fields) == VT_DISPATCH && V_DISPATCH(&Fields), "Fields returned type %u\n", V_VT(&Fields));
    if (V_VT(&Fields) != VT_DISPATCH || !V_DISPATCH(&Fields))
    {
        VariantClear(&Fields);
        return FALSE;
    }
    V_VT(&Args[2]) = VT_BSTR;
    V_BSTR(&Args[2]) = SysAllocString(L"OrderId");
    ok(V_BSTR(&Args[2]) != NULL, "Allocating the field name failed\n");
    if (!V_BSTR(&Args[2]))
    {
        VariantClear(&Fields);
        return FALSE;
    }
    V_VT(&Args[1]) = VT_I4;
    V_I4(&Args[1]) = 3;
    V_VT(&Args[0]) = VT_I4;
    V_I4(&Args[0]) = sizeof(LONG);
    hr = Invoke(V_DISPATCH(&Fields), L"Append", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, S_OK);
    VariantClear(&Args[2]);
    VariantClear(&Fields);
    if (FAILED(hr))
        return FALSE;
    return SUCCEEDED(Invoke(Recordset, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK));
}

static void
TestCursorType(void)
{
    IDispatch *Recordset = NewRecordset();
    if (!Recordset)
        return;
    CheckLong(Recordset, L"CursorType", 0);
    PutLong(Recordset, L"CursorType", -1, ADO_E_INVALID_ARGUMENT);
    PutLong(Recordset, L"CursorType", 4, ADO_E_INVALID_ARGUMENT);
    CheckLong(Recordset, L"CursorType", 0);
    PutLong(Recordset, L"CursorType", 3, S_OK);
    CheckLong(Recordset, L"CursorType", 3);
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    if (OpenRecordset(Recordset))
    {
        CheckLong(Recordset, L"CursorType", 3);
        PutLong(Recordset, L"CursorType", 0, ADO_E_OBJECT_OPEN);
        CheckLong(Recordset, L"CursorType", 3);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"CursorType", 3);
    }
    IDispatch_Release(Recordset);
}

static void
TestMaxRecords(void)
{
    IDispatch *Recordset = NewRecordset();
    if (!Recordset)
        return;
    CheckLong(Recordset, L"MaxRecords", 0);
    PutLong(Recordset, L"MaxRecords", 4, S_OK);
    PutLong(Recordset, L"MaxRecords", -1, ADO_E_INVALID_ARGUMENT);
    CheckLong(Recordset, L"MaxRecords", 4);
    PutLong(Recordset, L"MaxRecords", 0, S_OK);
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    if (OpenRecordset(Recordset))
    {
        PutLong(Recordset, L"MaxRecords", 6, ADO_E_OBJECT_OPEN);
        CheckLong(Recordset, L"MaxRecords", 0);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        PutLong(Recordset, L"MaxRecords", 6, S_OK);
        CheckLong(Recordset, L"MaxRecords", 6);
    }
    IDispatch_Release(Recordset);
}

static void
CheckPropertyError(IDispatch *Object, PWSTR Name, HRESULT Expected)
{
    VARIANT Result;
    VariantInit(&Result);
    Invoke(Object, Name, DISPATCH_PROPERTYGET, NULL, 0, &Result, Expected);
    VariantClear(&Result);
}

static void
TestPageSize(void)
{
    IDispatch *Recordset = NewRecordset();
    if (!Recordset)
        return;
    CheckLong(Recordset, L"PageSize", 10);
    PutLong(Recordset, L"PageSize", 2, S_OK);
    PutLong(Recordset, L"PageSize", 0, ADO_E_INVALID_ARGUMENT);
    PutLong(Recordset, L"PageSize", -1, ADO_E_INVALID_ARGUMENT);
    CheckLong(Recordset, L"PageSize", 2);
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    if (OpenRecordset(Recordset))
    {
        CheckLong(Recordset, L"PageSize", 2);
        PutLong(Recordset, L"PageSize", 3, S_OK);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"PageSize", 3);
    }
    IDispatch_Release(Recordset);
}

static void
TestPageCount(void)
{
    IDispatch *Recordset = NewRecordset();
    LONG Index;
    if (!Recordset)
        return;
    CheckPropertyError(Recordset, L"PageCount", ADO_E_OBJECT_CLOSED);
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"LockType", 3, S_OK);
    PutLong(Recordset, L"PageSize", 2, S_OK);
    if (OpenRecordset(Recordset))
    {
        CheckLong(Recordset, L"PageCount", 0);
        for (Index = 1; Index <= 5; Index++)
            Invoke(Recordset, L"AddNew", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"RecordCount", 5);
        CheckLong(Recordset, L"PageCount", 3);
        PutLong(Recordset, L"PageSize", 3, S_OK);
        CheckLong(Recordset, L"PageCount", 2);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckPropertyError(Recordset, L"PageCount", ADO_E_OBJECT_CLOSED);
    }
    IDispatch_Release(Recordset);
}

static void
AddRow(IDispatch *Recordset, LONG Value)
{
    VARIANT Args[2] = {0};
    V_VT(&Args[1]) = VT_BSTR;
    V_BSTR(&Args[1]) = SysAllocString(L"OrderId");
    ok(V_BSTR(&Args[1]) != NULL, "Allocating the field name failed\n");
    if (!V_BSTR(&Args[1]))
        return;
    V_VT(&Args[0]) = VT_I4;
    V_I4(&Args[0]) = Value;
    Invoke(Recordset, L"AddNew", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, S_OK);
    VariantClear(&Args[1]);
}

static void
TestAddRows(void)
{
    IDispatch *Recordset = NewRecordset();
    if (!Recordset)
        return;
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"LockType", 3, S_OK);
    if (OpenRecordset(Recordset))
    {
        AddRow(Recordset, 101);
        CheckLong(Recordset, L"RecordCount", 1);
        AddRow(Recordset, 102);
        Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"RecordCount", 2);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }
    IDispatch_Release(Recordset);
}

static void
CheckCollectedValue(IDispatch *Recordset, VARIANT *Field, LONG Expected, HRESULT Status)
{
    VARIANT Value;
    VariantInit(&Value);
    Invoke(Recordset, L"Collect", DISPATCH_PROPERTYGET, Field, 1, &Value, Status);
    if (SUCCEEDED(Status))
    {
        ok(V_VT(&Value) == VT_I4, "Collect returned type %u\n", V_VT(&Value));
        if (V_VT(&Value) == VT_I4)
            ok(V_I4(&Value) == Expected, "Collect returned %ld, expected %ld\n", V_I4(&Value), Expected);
    }
    VariantClear(&Value);
}

static void
TestCollect(void)
{
    VARIANT Args[2] = {0}, Ordinal = {0};
    IDispatch *Recordset = NewRecordset();

    if (!Recordset)
        return;
    V_VT(&Args[1]) = VT_BSTR;
    V_BSTR(&Args[1]) = SysAllocString(L"OrderId");
    ok(V_BSTR(&Args[1]) != NULL, "Allocating the field name failed\n");
    if (V_BSTR(&Args[1]))
    {
        CheckCollectedValue(Recordset, &Args[1], 0, ADO_E_OBJECT_CLOSED);
        PutLong(Recordset, L"CursorLocation", 3, S_OK);
        PutLong(Recordset, L"LockType", 3, S_OK);
        if (OpenRecordset(Recordset))
        {
            CheckCollectedValue(Recordset, &Args[1], 0, ADO_E_NO_CURRENT_RECORD);
            AddRow(Recordset, 101);
            AddRow(Recordset, 102);
            Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
            CheckCollectedValue(Recordset, &Args[1], 101, S_OK);
            V_VT(&Ordinal) = VT_I4;
            V_I4(&Ordinal) = 0;
            CheckCollectedValue(Recordset, &Ordinal, 101, S_OK);
            V_VT(&Args[0]) = VT_I4;
            V_I4(&Args[0]) = 201;
            Invoke(Recordset, L"Collect", DISPATCH_PROPERTYPUT, Args, ARRAY_SIZE(Args), NULL, S_OK);
            Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
            Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
            CheckCollectedValue(Recordset, &Args[1], 102, S_OK);
            Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
            CheckCollectedValue(Recordset, &Args[1], 201, S_OK);
            Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        }
    }
    VariantClear(&Args[1]);
    IDispatch_Release(Recordset);
}

static IDispatch *
OpenNavigationRecordset(void)
{
    IDispatch *Recordset = NewRecordset();

    if (!Recordset)
        return NULL;
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"LockType", 3, S_OK);
    PutLong(Recordset, L"CacheSize", 3, S_OK);
    if (OpenRecordset(Recordset))
        return Recordset;
    IDispatch_Release(Recordset);
    return NULL;
}

static void
PopulateNavigationRecordset(IDispatch *Recordset)
{
    LONG Index;
    for (Index = 1; Index <= 5; ++Index)
        AddRow(Recordset, 100 + Index);
    Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
}

static void
TestAbsolutePosition(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();

    if (!Recordset)
        return;
    CheckLong(Recordset, L"AbsolutePosition", -1);
    PopulateNavigationRecordset(Recordset);
    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 1);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 2);
    Invoke(Recordset, L"MoveLast", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 5);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", -3);
    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", -2);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckPropertyError(Recordset, L"AbsolutePosition", ADO_E_OBJECT_CLOSED);
    IDispatch_Release(Recordset);
}

static void
TestSeekPosition(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();
    VARIANT Field = {0};

    if (!Recordset)
        return;
    V_VT(&Field) = VT_I4;
    PutLong(Recordset, L"AbsolutePosition", 0, ADO_E_INVALID_ARGUMENT);
    PutLong(Recordset, L"AbsolutePosition", 1, ADO_E_NO_CURRENT_RECORD);
    CheckLong(Recordset, L"AbsolutePosition", -1);
    PopulateNavigationRecordset(Recordset);

    PutLong(Recordset, L"AbsolutePosition", 3, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 3);
    CheckCollectedValue(Recordset, &Field, 103, S_OK);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 4);
    CheckCollectedValue(Recordset, &Field, 104, S_OK);

    PutLong(Recordset, L"AbsolutePosition", -2, ADO_E_INVALID_ARGUMENT);
    CheckLong(Recordset, L"AbsolutePosition", 4);
    PutLong(Recordset, L"AbsolutePosition", 6, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", -3);
    CheckCollectedValue(Recordset, &Field, 0, ADO_E_NO_CURRENT_RECORD);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 105, S_OK);

    PutLong(Recordset, L"AbsolutePosition", 1, S_OK);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", -2);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 101, S_OK);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    PutLong(Recordset, L"AbsolutePosition", 1, ADO_E_OBJECT_CLOSED);
    IDispatch_Release(Recordset);
}

static void
TestAbsolutePage(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();
    VARIANT Field = {0};

    if (!Recordset)
        return;
    V_VT(&Field) = VT_I4;
    PutLong(Recordset, L"PageSize", 2, S_OK);
    CheckLong(Recordset, L"AbsolutePage", -1);
    PutLong(Recordset, L"AbsolutePage", 1, ADO_E_NO_CURRENT_RECORD);
    PopulateNavigationRecordset(Recordset);

    PutLong(Recordset, L"AbsolutePage", 2, S_OK);
    CheckLong(Recordset, L"AbsolutePage", 2);
    CheckLong(Recordset, L"AbsolutePosition", 3);
    CheckCollectedValue(Recordset, &Field, 103, S_OK);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePage", 2);
    CheckCollectedValue(Recordset, &Field, 104, S_OK);
    PutLong(Recordset, L"AbsolutePage", 0, ADO_E_INVALID_ARGUMENT);
    CheckLong(Recordset, L"AbsolutePosition", 4);

    PutLong(Recordset, L"AbsolutePage", 3, S_OK);
    CheckLong(Recordset, L"AbsolutePage", 3);
    CheckCollectedValue(Recordset, &Field, 105, S_OK);
    PutLong(Recordset, L"PageSize", 3, S_OK);
    CheckLong(Recordset, L"AbsolutePage", 2);
    PutLong(Recordset, L"AbsolutePage", 3, S_OK);
    CheckLong(Recordset, L"AbsolutePage", -3);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 105, S_OK);
    CheckLong(Recordset, L"AbsolutePage", 2);

    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePage", -2);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckPropertyError(Recordset, L"AbsolutePage", ADO_E_OBJECT_CLOSED);
    PutLong(Recordset, L"AbsolutePage", 1, ADO_E_OBJECT_CLOSED);
    IDispatch_Release(Recordset);
}

static void
TestRecordStatus(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();

    if (!Recordset)
        return;
    CheckPropertyError(Recordset, L"Status", ADO_E_NO_CURRENT_RECORD);
    Invoke(Recordset, L"AddNew", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"Status", 0);
    Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"Status", 0);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckPropertyError(Recordset, L"Status", ADO_E_NO_CURRENT_RECORD);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckPropertyError(Recordset, L"Status", ADO_E_OBJECT_CLOSED);
    IDispatch_Release(Recordset);
}

static void
TestEditMode(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();
    VARIANT Field = {0}, Result;

    if (!Recordset)
        return;
    V_VT(&Field) = VT_I4;
    Invoke(Recordset, L"AddNew", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"EditMode", 2);
    VariantInit(&Result);
    Invoke(Recordset, L"Collect", DISPATCH_PROPERTYGET, &Field, 1, &Result, S_OK);
    ok(V_VT(&Result) == VT_EMPTY, "Collect returned type %u for an unset field\n", V_VT(&Result));
    VariantClear(&Result);
    Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"EditMode", 0);
    AddRow(Recordset, 101);
    CheckLong(Recordset, L"EditMode", 0);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    IDispatch_Release(Recordset);
}

START_TEST(RecordsetConfiguration)
{
    HRESULT hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    TestCursorType();
    TestMaxRecords();
    TestPageSize();
    TestPageCount();
    TestAddRows();
    TestCollect();
    TestAbsolutePosition();
    TestSeekPosition();
    TestAbsolutePage();
    TestRecordStatus();
    TestEditMode();
    CoUninitialize();
}
