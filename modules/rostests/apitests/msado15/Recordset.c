/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Disconnected ADO Recordset configuration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <ocidl.h>

#define ADO_E_INVALID_ARGUMENT ((HRESULT)0x800a0bb9)
#define ADO_E_OBJECT_CLOSED ((HRESULT)0x800a0e78)
#define ADO_E_OBJECT_OPEN ((HRESULT)0x800a0e79)
#define ADO_E_NO_CURRENT_RECORD ((HRESULT)0x800a0bcd)
#define ADO_E_ILLEGAL_OPERATION ((HRESULT)0x800a0c93)
#define ADO_E_DATA_CONVERSION ((HRESULT)0x800a0d5d)
#define OLEDB_E_BAD_BOOKMARK ((HRESULT)0x80040e0e)
#define OLEDB_E_ERRORS_OCCURRED ((HRESULT)0x80040e21)
#define OLEDB_E_DELETED_ROW ((HRESULT)0x80040e23)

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
    BOOL IsRecordsetCount = !wcscmp(Name, L"AbsolutePosition") || !wcscmp(Name, L"AbsolutePage") ||
                           !wcscmp(Name, L"MaxRecords") || !wcscmp(Name, L"RecordCount") ||
                           !wcscmp(Name, L"PageCount");
    VARIANT Result;
    VariantInit(&Result);
    Invoke(Object, Name, DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    ok(V_VT(&Result) == VT_I4 || (!IsRecordsetCount && V_VT(&Result) == VT_I8),
       "%s returned type %u\n", wine_dbgstr_w(Name), V_VT(&Result));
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

static HRESULT
AppendInteger(IDispatch *Fields, PCWSTR Name)
{
    VARIANT Args[3] = {0};
    HRESULT hr;

    V_VT(&Args[2]) = VT_BSTR;
    V_BSTR(&Args[2]) = SysAllocString(Name);
    ok(V_BSTR(&Args[2]) != NULL, "Allocating the field name failed\n");
    if (!V_BSTR(&Args[2]))
        return E_OUTOFMEMORY;

    V_VT(&Args[1]) = VT_I4;
    V_I4(&Args[1]) = 3;
    V_VT(&Args[0]) = VT_I4;
    V_I4(&Args[0]) = sizeof(LONG);
    hr = Invoke(Fields, L"Append", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, S_OK);
    VariantClear(&Args[2]);
    return hr;
}

static BOOL
AppendRecordsetFields(IDispatch *Recordset, const PCWSTR *AdditionalFields, UINT Count)
{
    VARIANT Fields;
    HRESULT hr;
    UINT Index;

    VariantInit(&Fields);
    Invoke(Recordset, L"Fields", DISPATCH_PROPERTYGET, NULL, 0, &Fields, S_OK);
    ok(V_VT(&Fields) == VT_DISPATCH && V_DISPATCH(&Fields), "Fields returned type %u\n", V_VT(&Fields));
    if (V_VT(&Fields) != VT_DISPATCH || !V_DISPATCH(&Fields))
    {
        VariantClear(&Fields);
        return FALSE;
    }
    hr = AppendInteger(V_DISPATCH(&Fields), L"OrderId");
    for (Index = 0; SUCCEEDED(hr) && Index < Count; ++Index)
        hr = AppendInteger(V_DISPATCH(&Fields), AdditionalFields[Index]);
    VariantClear(&Fields);
    return SUCCEEDED(hr);
}

static BOOL
OpenRecordset(IDispatch *Recordset, const PCWSTR *AdditionalFields, UINT Count)
{
    return AppendRecordsetFields(Recordset, AdditionalFields, Count) &&
           SUCCEEDED(Invoke(Recordset, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK));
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
    if (OpenRecordset(Recordset, NULL, 0))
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
TestOpenCursorType(void)
{
    IDispatch *Recordset = NewRecordset();
    VARIANT Args[3] = {0};

    if (!Recordset)
        return;

    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"CursorType", 3, S_OK);
    if (AppendRecordsetFields(Recordset, NULL, 0))
    {
        V_VT(&Args[2]) = VT_ERROR;
        V_ERROR(&Args[2]) = DISP_E_PARAMNOTFOUND;
        V_VT(&Args[1]) = VT_ERROR;
        V_ERROR(&Args[1]) = DISP_E_PARAMNOTFOUND;
        V_VT(&Args[0]) = VT_I4;
        V_I4(&Args[0]) = 4;
        Invoke(Recordset, L"Open", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, ADO_E_INVALID_ARGUMENT);
        CheckLong(Recordset, L"State", 0);
        CheckLong(Recordset, L"CursorType", 3);

        V_I4(&Args[0]) = 3;
        if (SUCCEEDED(Invoke(Recordset, L"Open", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, S_OK)))
        {
            CheckLong(Recordset, L"State", 1);
            Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        }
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
    if (OpenRecordset(Recordset, NULL, 0))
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
    if (OpenRecordset(Recordset, NULL, 0))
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
    if (OpenRecordset(Recordset, NULL, 0))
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
    if (OpenRecordset(Recordset, NULL, 0))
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
        if (OpenRecordset(Recordset, NULL, 0))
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
    if (OpenRecordset(Recordset, NULL, 0))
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

static void
CheckRows(IDispatch *Recordset, VARIANT *Args, UINT ArgCount, LONG Columns, LONG Rows, const LONG *Expected)
{
    VARIANT Result, Value;
    SAFEARRAY *Array;
    LONG Lower, Upper, Index[2];
    HRESULT hr;
    UINT Dim;

    VariantInit(&Result);
    Invoke(Recordset, L"GetRows", DISPATCH_METHOD, Args, ArgCount, &Result, S_OK);
    ok(V_VT(&Result) == (VT_ARRAY | VT_VARIANT), "GetRows returned type %u\n", V_VT(&Result));
    Array = V_VT(&Result) == (VT_ARRAY | VT_VARIANT) ? V_ARRAY(&Result) : NULL;
    ok(Array && SafeArrayGetDim(Array) == 2, "GetRows must return a two-dimensional array\n");
    if (Array && SafeArrayGetDim(Array) == 2)
    {
        for (Dim = 1; Dim <= 2; ++Dim)
        {
            Lower = Upper = -1;
            hr = SafeArrayGetLBound(Array, Dim, &Lower);
            ok(hr == S_OK && Lower == 0, "Dimension %u lower bound returned %#lx and %ld\n", Dim, hr, Lower);
            hr = SafeArrayGetUBound(Array, Dim, &Upper);
            ok(hr == S_OK && Upper == (Dim == 1 ? Columns : Rows) - 1,
               "Dimension %u upper bound returned %#lx and %ld\n", Dim, hr, Upper);
        }
        for (Index[1] = 0; Index[1] < Rows; ++Index[1])
        {
            for (Index[0] = 0; Index[0] < Columns; ++Index[0])
            {
                VariantInit(&Value);
                hr = SafeArrayGetElement(Array, Index, &Value);
                ok(hr == S_OK && V_VT(&Value) == VT_I4, "Element (%ld, %ld) returned %#lx and type %u\n",
                   Index[0], Index[1], hr, V_VT(&Value));
                if (SUCCEEDED(hr) && V_VT(&Value) == VT_I4)
                    ok(V_I4(&Value) == Expected[Index[1] * Columns + Index[0]],
                       "Element (%ld, %ld) is %ld\n", Index[0], Index[1], V_I4(&Value));
                VariantClear(&Value);
            }
        }
    }
    VariantClear(&Result);
}

static void
TestGetRows(void)
{
    static const LONG FirstRows[] = {101, 201, 102, 202};
    static const LONG LastRow[] = {120};
    static const PCWSTR AdditionalFields[] = {L"Amount"};
    IDispatch *Recordset = NewRecordset();
    VARIANT Args[3] = {0}, Column = {0};
    SAFEARRAY *Selection;
    LONG Index, Remaining[36];

    if (!Recordset)
        return;
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"LockType", 3, S_OK);
    PutLong(Recordset, L"CacheSize", 3, S_OK);
    if (!OpenRecordset(Recordset, AdditionalFields, ARRAY_SIZE(AdditionalFields)))
    {
        IDispatch_Release(Recordset);
        return;
    }

    V_VT(&Args[2]) = VT_I4;
    V_I4(&Args[2]) = -1;
    Invoke(Recordset, L"GetRows", DISPATCH_METHOD, &Args[2], 1, NULL, ADO_E_NO_CURRENT_RECORD);
    V_VT(&Args[0]) = VT_I4;
    V_VT(&Args[1]) = VT_I4;
    V_I4(&Args[1]) = 1;
    for (Index = 1; Index <= 20; ++Index)
    {
        AddRow(Recordset, 100 + Index);
        V_I4(&Args[0]) = 200 + Index;
        Invoke(Recordset, L"Collect", DISPATCH_PROPERTYPUT, Args, 2, NULL, S_OK);
        Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }

    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    V_I4(&Args[2]) = 0;
    Invoke(Recordset, L"GetRows", DISPATCH_METHOD, &Args[2], 1, NULL, ADO_E_ILLEGAL_OPERATION);
    CheckLong(Recordset, L"AbsolutePosition", 1);
    V_I4(&Args[2]) = 2;
    CheckRows(Recordset, &Args[2], 1, 2, 2, FirstRows);
    CheckLong(Recordset, L"AbsolutePosition", 3);

    Selection = SafeArrayCreateVector(VT_VARIANT, 0, 2);
    ok(Selection != NULL, "Allocating the field selection failed\n");
    if (Selection)
    {
        V_VT(&Column) = VT_I4;
        Index = 0;
        V_I4(&Column) = 1;
        ok(SafeArrayPutElement(Selection, &Index, &Column) == S_OK, "Cannot select the Amount field\n");
        Index = 1;
        V_I4(&Column) = 0;
        ok(SafeArrayPutElement(Selection, &Index, &Column) == S_OK, "Cannot select the OrderId field\n");
        V_VT(&Args[0]) = VT_ARRAY | VT_VARIANT;
        V_ARRAY(&Args[0]) = Selection;
        V_VT(&Args[1]) = VT_ERROR;
        V_ERROR(&Args[1]) = DISP_E_PARAMNOTFOUND;
        V_I4(&Args[2]) = 36;
        for (Index = 0; Index < 18; ++Index)
        {
            Remaining[2 * (SIZE_T)Index] = 203 + Index;
            Remaining[2 * (SIZE_T)Index + 1] = 103 + Index;
        }
        CheckRows(Recordset, Args, 3, 2, 18, Remaining);
        VariantClear(&Args[0]);
        CheckLong(Recordset, L"AbsolutePosition", -3);
        Invoke(Recordset, L"GetRows", DISPATCH_METHOD, &Args[2], 1, NULL, ADO_E_NO_CURRENT_RECORD);
    }

    V_VT(&Args[0]) = VT_BSTR;
    V_BSTR(&Args[0]) = SysAllocString(L"OrderId");
    ok(V_BSTR(&Args[0]) != NULL, "Allocating the field name failed\n");
    if (V_BSTR(&Args[0]))
    {
        V_VT(&Args[1]) = VT_I4;
        V_I4(&Args[1]) = 2;
        V_I4(&Args[2]) = 1;
        CheckRows(Recordset, Args, 3, 1, 1, LastRow);
        CheckLong(Recordset, L"AbsolutePosition", -3);
    }
    VariantClear(&Args[0]);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"GetRows", DISPATCH_METHOD, &Args[2], 1, NULL, ADO_E_OBJECT_CLOSED);
    IDispatch_Release(Recordset);
}

static void
TestEmptyMoves(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();

    if (!Recordset)
        return;
    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_NO_CURRENT_RECORD);
    CheckLong(Recordset, L"AbsolutePosition", -1);
    Invoke(Recordset, L"MoveLast", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_NO_CURRENT_RECORD);
    CheckLong(Recordset, L"AbsolutePosition", -1);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    IDispatch_Release(Recordset);
}

static void
TestFieldOrder(void)
{
    static const PCWSTR AdditionalFields[] = {L"Amount", L"Quantity"};
    IDispatch *Recordset = NewRecordset();
    VARIANT Args[2] = {0};

    if (!Recordset)
        return;
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"LockType", 3, S_OK);
    if (OpenRecordset(Recordset, AdditionalFields, ARRAY_SIZE(AdditionalFields)))
    {
        AddRow(Recordset, 101);
        V_VT(&Args[0]) = VT_I4;
        V_VT(&Args[1]) = VT_I4;
        V_I4(&Args[0]) = 201;
        V_I4(&Args[1]) = 1;
        Invoke(Recordset, L"Collect", DISPATCH_PROPERTYPUT, Args, 2, NULL, S_OK);
        V_I4(&Args[0]) = 301;
        V_I4(&Args[1]) = 2;
        Invoke(Recordset, L"Collect", DISPATCH_PROPERTYPUT, Args, 2, NULL, S_OK);
        Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        V_I4(&Args[1]) = 0;
        CheckCollectedValue(Recordset, &Args[1], 101, S_OK);
        V_I4(&Args[1]) = 1;
        CheckCollectedValue(Recordset, &Args[1], 201, S_OK);
        V_I4(&Args[1]) = 2;
        CheckCollectedValue(Recordset, &Args[1], 301, S_OK);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }
    IDispatch_Release(Recordset);
}

static void
TestMoveAfterAddNew(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();
    VARIANT Field = {0};

    if (!Recordset)
        return;
    V_VT(&Field) = VT_I4;
    PopulateNavigationRecordset(Recordset);
    CheckCollectedValue(Recordset, &Field, 105, S_OK);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 104, S_OK);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 105, S_OK);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", -3);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    IDispatch_Release(Recordset);
}

static void
MoveBy(IDispatch *Recordset, LONG Count, const VARIANT *Start, HRESULT Expected)
{
    VARIANT Args[2] = {0};
    UINT Index = 0;

    if (Start)
        Args[Index++] = *Start;
    V_VT(&Args[Index]) = VT_I4;
    V_I4(&Args[Index]) = Count;
    Invoke(Recordset, L"Move", DISPATCH_METHOD, Args, Index + 1, NULL, Expected);
}

static void
TestRelativeMove(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();
    VARIANT Start = {0}, Bookmark, Field = {0};

    if (!Recordset)
        return;
    V_VT(&Field) = VT_I4;
    MoveBy(Recordset, 0, NULL, ADO_E_NO_CURRENT_RECORD);
    PopulateNavigationRecordset(Recordset);
    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    MoveBy(Recordset, 2, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 103, S_OK);
    MoveBy(Recordset, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 3);
    MoveBy(Recordset, -9, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", -2);
    MoveBy(Recordset, -1, NULL, ADO_E_NO_CURRENT_RECORD);
    MoveBy(Recordset, 1, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 101, S_OK);
    MoveBy(Recordset, 9, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", -3);
    MoveBy(Recordset, 0, NULL, ADO_E_NO_CURRENT_RECORD);
    MoveBy(Recordset, 1, NULL, ADO_E_NO_CURRENT_RECORD);
    MoveBy(Recordset, -1, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 105, S_OK);

    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    MoveBy(Recordset, -1, NULL, S_OK);
    MoveBy(Recordset, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", -1);
    MoveBy(Recordset, -1, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 105, S_OK);

    V_VT(&Start) = VT_I4;
    V_I4(&Start) = 1;
    MoveBy(Recordset, 0, &Start, S_OK);
    CheckCollectedValue(Recordset, &Field, 101, S_OK);
    MoveBy(Recordset, 3, &Start, S_OK);
    CheckCollectedValue(Recordset, &Field, 104, S_OK);
    V_I4(&Start) = 2;
    MoveBy(Recordset, -1, &Start, S_OK);
    CheckCollectedValue(Recordset, &Field, 104, S_OK);

    VariantInit(&Bookmark);
    if (SUCCEEDED(Invoke(Recordset, L"Bookmark", DISPATCH_PROPERTYGET, NULL, 0, &Bookmark, S_OK)))
    {
        Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        MoveBy(Recordset, -1, &Bookmark, S_OK);
        CheckCollectedValue(Recordset, &Field, 103, S_OK);
    }
    VariantClear(&Bookmark);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    MoveBy(Recordset, 1, NULL, ADO_E_OBJECT_CLOSED);
    IDispatch_Release(Recordset);
}

static void
TestMoveWithinCache(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();
    VARIANT Field = {0};

    if (!Recordset)
        return;
    V_VT(&Field) = VT_I4;
    PopulateNavigationRecordset(Recordset);
    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 102, S_OK);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 101, S_OK);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 102, S_OK);

    Invoke(Recordset, L"MoveLast", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 104, S_OK);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 105, S_OK);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 104, S_OK);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    IDispatch_Release(Recordset);
}

static void
CheckGetString(IDispatch *Recordset, VARIANT *Args, UINT Count, PCWSTR Expected)
{
    VARIANT Result;

    VariantInit(&Result);
    Invoke(Recordset, L"GetString", DISPATCH_METHOD, Args, Count, &Result, S_OK);
    ok(V_VT(&Result) == VT_BSTR, "GetString returned type %u\n", V_VT(&Result));
    if (V_VT(&Result) == VT_BSTR)
        ok(V_BSTR(&Result) && !wcscmp(V_BSTR(&Result), Expected),
           "GetString returned %s, expected %s\n", wine_dbgstr_w(V_BSTR(&Result)), wine_dbgstr_w(Expected));
    VariantClear(&Result);
}

static void
TestGetString(void)
{
    static const PCWSTR AdditionalFields[] = {L"Amount"};
    IDispatch *Recordset = NewRecordset();
    VARIANT Args[5] = {0}, Amount[2] = {0};
    LONG Index;

    if (!Recordset)
        return;
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"LockType", 3, S_OK);
    if (!OpenRecordset(Recordset, AdditionalFields, ARRAY_SIZE(AdditionalFields)))
    {
        IDispatch_Release(Recordset);
        return;
    }
    Invoke(Recordset, L"GetString", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_NO_CURRENT_RECORD);

    V_VT(&Amount[0]) = VT_I4;
    V_VT(&Amount[1]) = VT_I4;
    V_I4(&Amount[1]) = 1;
    for (Index = 1; Index <= 3; ++Index)
    {
        AddRow(Recordset, 100 + Index);
        V_I4(&Amount[0]) = 200 + Index;
        Invoke(Recordset, L"Collect", DISPATCH_PROPERTYPUT, Amount, ARRAY_SIZE(Amount), NULL, S_OK);
        Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }

    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckGetString(Recordset, NULL, 0, L"101\t201\r102\t202\r103\t203\r");
    CheckLong(Recordset, L"AbsolutePosition", -3);
    Invoke(Recordset, L"GetString", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_NO_CURRENT_RECORD);

    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    V_VT(&Args[4]) = VT_I4;
    V_I4(&Args[4]) = 0;
    V_VT(&Args[3]) = VT_I4;
    V_I4(&Args[3]) = 1;
    Invoke(Recordset, L"GetString", DISPATCH_METHOD, &Args[3], 2, NULL, ADO_E_INVALID_ARGUMENT);
    V_I4(&Args[4]) = 2;
    V_I4(&Args[3]) = 0;
    Invoke(Recordset, L"GetString", DISPATCH_METHOD, &Args[3], 2, NULL, ADO_E_ILLEGAL_OPERATION);
    CheckLong(Recordset, L"AbsolutePosition", 1);

    V_I4(&Args[3]) = 2;
    CheckGetString(Recordset, &Args[3], 2, L"101\t201\r102\t202\r");
    CheckLong(Recordset, L"AbsolutePosition", 3);
    V_VT(&Args[0]) = VT_BSTR;
    V_BSTR(&Args[0]) = SysAllocString(L"empty");
    V_VT(&Args[1]) = VT_BSTR;
    V_BSTR(&Args[1]) = SysAllocString(L";");
    V_VT(&Args[2]) = VT_BSTR;
    V_BSTR(&Args[2]) = SysAllocString(L"|");
    ok(V_BSTR(&Args[0]) && V_BSTR(&Args[1]) && V_BSTR(&Args[2]), "Allocating GetString arguments failed\n");
    if (V_BSTR(&Args[0]) && V_BSTR(&Args[1]) && V_BSTR(&Args[2]))
    {
        V_I4(&Args[3]) = 5;
        CheckGetString(Recordset, Args, ARRAY_SIZE(Args), L"103|203;");
        CheckLong(Recordset, L"AbsolutePosition", -3);
    }
    VariantClear(&Args[0]);
    VariantClear(&Args[1]);
    VariantClear(&Args[2]);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"GetString", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    IDispatch_Release(Recordset);
}

static void
TestCancelAddNew(void)
{
    IDispatch *Recordset = NewRecordset();
    VARIANT Field = {0};

    if (!Recordset)
        return;
    V_VT(&Field) = VT_I4;
    Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"LockType", 3, S_OK);
    if (OpenRecordset(Recordset, NULL, 0))
    {
        Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_NO_CURRENT_RECORD);
        Invoke(Recordset, L"AddNew", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"RecordCount", 1);
        CheckLong(Recordset, L"EditMode", 2);
        Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"RecordCount", 0);
        CheckLong(Recordset, L"AbsolutePosition", -1);
        CheckPropertyError(Recordset, L"EditMode", ADO_E_NO_CURRENT_RECORD);
        CheckCollectedValue(Recordset, &Field, 0, ADO_E_NO_CURRENT_RECORD);

        AddRow(Recordset, 101);
        AddRow(Recordset, 102);
        AddRow(Recordset, 103);
        Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        Invoke(Recordset, L"AddNew", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"RecordCount", 4);
        CheckLong(Recordset, L"EditMode", 2);
        Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"RecordCount", 3);
        CheckLong(Recordset, L"AbsolutePosition", 1);
        CheckLong(Recordset, L"EditMode", 0);
        CheckCollectedValue(Recordset, &Field, 101, S_OK);
        Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckCollectedValue(Recordset, &Field, 102, S_OK);

        Invoke(Recordset, L"AddNew", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"RecordCount", 4);
        CheckLong(Recordset, L"AbsolutePosition", 4);
        CheckLong(Recordset, L"EditMode", 0);

        Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        Invoke(Recordset, L"AddNew", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"RecordCount", 4);
        CheckLong(Recordset, L"AbsolutePosition", -1);
        CheckCollectedValue(Recordset, &Field, 0, ADO_E_NO_CURRENT_RECORD);
        Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckCollectedValue(Recordset, &Field, 101, S_OK);
        Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        Invoke(Recordset, L"AddNew", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"RecordCount", 4);
        CheckLong(Recordset, L"AbsolutePosition", -1);
        CheckCollectedValue(Recordset, &Field, 0, ADO_E_NO_CURRENT_RECORD);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }
    IDispatch_Release(Recordset);
}

static void
CheckBookmarkComparison(IDispatch *Recordset, VARIANT Left, VARIANT Right, LONG Expected, HRESULT Status)
{
    VARIANT Args[2], Result;

    Args[0] = Right;
    Args[1] = Left;
    VariantInit(&Result);
    Invoke(Recordset, L"CompareBookmarks", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), &Result, Status);
    if (SUCCEEDED(Status))
    {
        ok(V_VT(&Result) == VT_I4, "CompareBookmarks returned type %u\n", V_VT(&Result));
        if (V_VT(&Result) == VT_I4)
            ok(V_I4(&Result) == Expected, "CompareBookmarks returned %ld, expected %ld\n",
               V_I4(&Result), Expected);
    }
    VariantClear(&Result);
}

static void
TestCompareBookmarks(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();
    VARIANT First = {0}, Last = {0}, Value = {0}, Field = {0};

    if (!Recordset)
        return;

    AddRow(Recordset, 101);
    Invoke(Recordset, L"Bookmark", DISPATCH_PROPERTYGET, NULL, 0, &First, S_OK);
    AddRow(Recordset, 102);
    Invoke(Recordset, L"Bookmark", DISPATCH_PROPERTYGET, NULL, 0, &Last, S_OK);
    CheckBookmarkComparison(Recordset, First, Last, 0, S_OK);
    CheckBookmarkComparison(Recordset, Last, First, 2, S_OK);
    CheckBookmarkComparison(Recordset, First, First, 1, S_OK);
    CheckBookmarkComparison(Recordset, Value, First, 0, ADO_E_DATA_CONVERSION);
    V_VT(&Value) = VT_R8;
    V_R8(&Value) = 800;
    CheckBookmarkComparison(Recordset, First, Value, 0, OLEDB_E_BAD_BOOKMARK);
    V_R8(&Value) = 1.5;
    CheckBookmarkComparison(Recordset, First, Value, 1, S_OK);
    V_VT(&Field) = VT_I4;
    CheckCollectedValue(Recordset, &Field, 102, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 2);
    VariantClear(&First);
    VariantClear(&Last);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    IDispatch_Release(Recordset);
}

static void
TestMarshalOptions(void)
{
    IDispatch *Recordset = NewRecordset();

    if (!Recordset)
        return;

    CheckLong(Recordset, L"MarshalOptions", 0);
    PutLong(Recordset, L"MarshalOptions", 1, ADO_E_OBJECT_CLOSED);
    PutLong(Recordset, L"MarshalOptions", -1, ADO_E_OBJECT_CLOSED);
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    if (OpenRecordset(Recordset, NULL, 0))
    {
        CheckLong(Recordset, L"MarshalOptions", 0);
        PutLong(Recordset, L"MarshalOptions", -1, ADO_E_INVALID_ARGUMENT);
        PutLong(Recordset, L"MarshalOptions", 1, S_OK);
        CheckLong(Recordset, L"MarshalOptions", 1);
        PutLong(Recordset, L"MarshalOptions", 2, ADO_E_INVALID_ARGUMENT);
        CheckLong(Recordset, L"MarshalOptions", 1);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"MarshalOptions", 1);
    }
    IDispatch_Release(Recordset);
}

static void
CheckBoolean(IDispatch *Recordset, PWSTR Name, VARIANT_BOOL Expected)
{
    VARIANT Result;

    VariantInit(&Result);
    Invoke(Recordset, Name, DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    ok(V_VT(&Result) == VT_BOOL, "%s returned type %u\n", wine_dbgstr_w(Name), V_VT(&Result));
    if (V_VT(&Result) == VT_BOOL)
        ok(V_BOOL(&Result) == Expected, "%s returned %d, expected %d\n",
           wine_dbgstr_w(Name), V_BOOL(&Result), Expected);
    VariantClear(&Result);
}

static void
TestStayInSync(void)
{
    IDispatch *Recordset = NewRecordset();

    if (!Recordset)
        return;

    CheckBoolean(Recordset, L"StayInSync", VARIANT_TRUE);
    PutLong(Recordset, L"StayInSync", 0, S_OK);
    CheckBoolean(Recordset, L"StayInSync", VARIANT_FALSE);
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    if (OpenRecordset(Recordset, NULL, 0))
    {
        CheckBoolean(Recordset, L"StayInSync", VARIANT_FALSE);
        PutLong(Recordset, L"StayInSync", -1, S_OK);
        CheckBoolean(Recordset, L"StayInSync", VARIANT_TRUE);
        PutLong(Recordset, L"StayInSync", 0, S_OK);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckBoolean(Recordset, L"StayInSync", VARIANT_FALSE);
    }
    IDispatch_Release(Recordset);
}

static void
CheckDataMember(IDispatch *Recordset, PCWSTR Expected)
{
    VARIANT Result;
    UINT Length = (UINT)wcslen(Expected);

    VariantInit(&Result);
    Invoke(Recordset, L"DataMember", DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    ok(V_VT(&Result) == VT_BSTR, "DataMember returned type %u\n", V_VT(&Result));
    if (V_VT(&Result) == VT_BSTR)
    {
        ok(SysStringLen(V_BSTR(&Result)) == Length &&
           (!Length || !memcmp(V_BSTR(&Result), Expected, Length * sizeof(WCHAR))),
           "DataMember returned %s, expected %s\n", wine_dbgstr_w(V_BSTR(&Result)), wine_dbgstr_w(Expected));
    }
    VariantClear(&Result);
}

static void
TestDataMember(void)
{
    IDispatch *Recordset = NewRecordset();
    VARIANT Name = {0};

    if (!Recordset)
        return;
    CheckDataMember(Recordset, L"");
    V_VT(&Name) = VT_BSTR;
    V_BSTR(&Name) = SysAllocString(L"Orders");
    ok(V_BSTR(&Name) != NULL, "Allocating a member name failed\n");
    if (V_BSTR(&Name))
    {
        Invoke(Recordset, L"DataMember", DISPATCH_PROPERTYPUT, &Name, 1, NULL, S_OK);
        VariantClear(&Name);
        CheckDataMember(Recordset, L"Orders");
        PutLong(Recordset, L"CursorLocation", 3, S_OK);
        if (OpenRecordset(Recordset, NULL, 0))
        {
            V_VT(&Name) = VT_BSTR;
            Invoke(Recordset, L"DataMember", DISPATCH_PROPERTYPUT, &Name, 1, NULL, ADO_E_OBJECT_OPEN);
            CheckDataMember(Recordset, L"Orders");
            Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
            CheckDataMember(Recordset, L"Orders");
        }
        V_VT(&Name) = VT_BSTR;
        V_BSTR(&Name) = SysAllocString(L"");
        ok(V_BSTR(&Name) != NULL, "Allocating an empty member name failed\n");
        if (V_BSTR(&Name))
        {
            Invoke(Recordset, L"DataMember", DISPATCH_PROPERTYPUT, &Name, 1, NULL, S_OK);
            CheckDataMember(Recordset, L"");
        }
    }
    VariantClear(&Name);
    IDispatch_Release(Recordset);
}

static void
PutCollectedLong(IDispatch *Recordset, LONG Field, LONG Value)
{
    VARIANT Args[2] = {0};

    V_VT(&Args[0]) = V_VT(&Args[1]) = VT_I4;
    V_I4(&Args[0]) = Value;
    V_I4(&Args[1]) = Field;
    Invoke(Recordset, L"Collect", DISPATCH_PROPERTYPUT, Args, ARRAY_SIZE(Args), NULL, S_OK);
}

static void
TestCancelEdit(void)
{
    static const PCWSTR AdditionalFields[] = {L"Amount"};
    IDispatch *Recordset = NewRecordset();
    VARIANT First = {0}, Second = {0};

    if (!Recordset)
        return;
    V_VT(&First) = V_VT(&Second) = VT_I4;
    V_I4(&Second) = 1;
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"LockType", 3, S_OK);
    if (OpenRecordset(Recordset, AdditionalFields, ARRAY_SIZE(AdditionalFields)))
    {
        AddRow(Recordset, 101);
        PutCollectedLong(Recordset, 1, 201);
        Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        AddRow(Recordset, 102);
        Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);

        PutCollectedLong(Recordset, 0, 111);
        PutCollectedLong(Recordset, 1, 211);
        PutCollectedLong(Recordset, 0, 112);
        CheckLong(Recordset, L"EditMode", 1);
        CheckCollectedValue(Recordset, &First, 112, S_OK);
        CheckCollectedValue(Recordset, &Second, 211, S_OK);

        Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Recordset, L"EditMode", 0);
        CheckLong(Recordset, L"AbsolutePosition", 1);
        CheckCollectedValue(Recordset, &First, 101, S_OK);
        CheckCollectedValue(Recordset, &Second, 201, S_OK);

        PutCollectedLong(Recordset, 0, 113);
        Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckCollectedValue(Recordset, &First, 113, S_OK);

        PutCollectedLong(Recordset, 1, 212);
        Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckCollectedValue(Recordset, &First, 102, S_OK);
        Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckCollectedValue(Recordset, &Second, 212, S_OK);
        CheckLong(Recordset, L"EditMode", 0);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }
    IDispatch_Release(Recordset);
}

static HRESULT
AppendNullableField(IDispatch *Fields, PCWSTR Name, LONG Type, LONG Size)
{
    VARIANT Args[4] = {0};
    HRESULT hr;

    V_VT(&Args[3]) = VT_BSTR;
    V_BSTR(&Args[3]) = SysAllocString(Name);
    ok(V_BSTR(&Args[3]) != NULL, "Allocating a field name failed\n");
    if (!V_BSTR(&Args[3]))
        return E_OUTOFMEMORY;

    V_VT(&Args[0]) = V_VT(&Args[1]) = V_VT(&Args[2]) = VT_I4;
    V_I4(&Args[0]) = 32;
    V_I4(&Args[1]) = Size;
    V_I4(&Args[2]) = Type;
    hr = Invoke(Fields, L"Append", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), NULL, S_OK);
    VariantClear(&Args[3]);
    return hr;
}

static void
TestFieldDefinedSize(void)
{
    static const LONG Sizes[] = {128, MAXLONG};
    static const PCWSTR Names[] = {L"Description", L"Notes"};
    IDispatch *Recordset = NewRecordset();
    VARIANT Fields = {0}, Field = {0}, Index = {0};
    UINT i;

    if (!Recordset) return;
    Invoke(Recordset, L"Fields", DISPATCH_PROPERTYGET, NULL, 0, &Fields, S_OK);
    if (V_VT(&Fields) == VT_DISPATCH && V_DISPATCH(&Fields))
    {
        V_VT(&Index) = VT_I4;
        for (i = 0; i < ARRAY_SIZE(Sizes); ++i)
        {
            if (FAILED(AppendNullableField(V_DISPATCH(&Fields), Names[i], 200, Sizes[i]))) break;
            V_I4(&Index) = i;
            Invoke(V_DISPATCH(&Fields), L"Item", DISPATCH_PROPERTYGET, &Index, 1, &Field, S_OK);
            if (V_VT(&Field) == VT_DISPATCH && V_DISPATCH(&Field))
            {
                VARIANT Value = {0};

                Invoke(V_DISPATCH(&Field), L"DefinedSize", DISPATCH_PROPERTYGET, NULL, 0, &Value, S_OK);
                ok(V_VT(&Value) == VT_I4 && V_I4(&Value) == Sizes[i],
                   "DefinedSize returned type %u and value %ld, expected %ld\n", V_VT(&Value), V_I4(&Value), Sizes[i]);
                VariantClear(&Value);
            }
            VariantClear(&Field);
        }
    }
    VariantClear(&Fields);
    IDispatch_Release(Recordset);
}

static void
PutCollectedVariant(IDispatch *Recordset, LONG Column, VARIANT Value, HRESULT Status)
{
    VARIANT Args[2] = {0};

    Args[0] = Value;
    V_VT(&Args[1]) = VT_I4;
    V_I4(&Args[1]) = Column;
    Invoke(Recordset, L"Collect", DISPATCH_PROPERTYPUT, Args, ARRAY_SIZE(Args), NULL, Status);
}

static void
CheckCollectedVariant(IDispatch *Recordset, LONG Column, VARIANT *Expected)
{
    VARIANT Field = {0}, Actual;
    HRESULT Comparison;

    V_VT(&Field) = VT_I4;
    V_I4(&Field) = Column;
    VariantInit(&Actual);
    Invoke(Recordset, L"Collect", DISPATCH_PROPERTYGET, &Field, 1, &Actual, S_OK);
    ok(V_VT(&Actual) == V_VT(Expected), "Field %ld returned type %u, expected %u\n",
       Column, V_VT(&Actual), V_VT(Expected));
    if (V_VT(&Actual) == V_VT(Expected) && V_VT(&Actual) != VT_NULL)
    {
        Comparison = VarCmp(&Actual, Expected, LOCALE_USER_DEFAULT, 0);
        ok(Comparison == VARCMP_EQ, "Field %ld comparison returned %#lx\n", Column, Comparison);
    }
    VariantClear(&Actual);
}

static void
TestNullableFields(void)
{
    static const struct
    {
        PCWSTR Name;
        LONG Type;
        LONG Size;
    } Columns[] = {{L"Units", 2, 2}, {L"Rate", 5, 8}, {L"Available", 11, 2}, {L"Label", 8, 32}, {L"Booked", 7, 8}};
    IDispatch *Recordset = NewRecordset();
    VARIANT Fields, Null = {0}, Invalid = {0}, Values[ARRAY_SIZE(Columns)] = {0};
    HRESULT hr = E_FAIL;
    UINT Index;

    if (!Recordset)
        return;
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"LockType", 3, S_OK);
    VariantInit(&Fields);
    Invoke(Recordset, L"Fields", DISPATCH_PROPERTYGET, NULL, 0, &Fields, S_OK);
    if (V_VT(&Fields) == VT_DISPATCH && V_DISPATCH(&Fields))
    {
        hr = S_OK;
        for (Index = 0; SUCCEEDED(hr) && Index < ARRAY_SIZE(Columns); ++Index)
            hr = AppendNullableField(V_DISPATCH(&Fields), Columns[Index].Name, Columns[Index].Type, Columns[Index].Size);
    }
    VariantClear(&Fields);

    if (SUCCEEDED(hr) && SUCCEEDED(Invoke(Recordset, L"Open", DISPATCH_METHOD, NULL, 0, NULL, S_OK)))
    {
        Invoke(Recordset, L"AddNew", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        V_VT(&Null) = VT_NULL;
        for (Index = 0; Index < ARRAY_SIZE(Columns); ++Index)
            CheckCollectedVariant(Recordset, Index, &Null);

        V_VT(&Values[0]) = VT_I2;
        V_I2(&Values[0]) = -17;
        V_VT(&Values[1]) = VT_R8;
        V_R8(&Values[1]) = 2.25;
        V_VT(&Values[2]) = VT_BOOL;
        V_BOOL(&Values[2]) = VARIANT_TRUE;
        V_VT(&Values[3]) = VT_BSTR;
        V_BSTR(&Values[3]) = SysAllocString(L"Order \x00e9\x6f22");
        ok(V_BSTR(&Values[3]) != NULL, "Allocating the label failed\n");
        V_VT(&Values[4]) = VT_DATE;
        V_DATE(&Values[4]) = 45100.25;
        for (Index = 0; Index < ARRAY_SIZE(Columns); ++Index)
            PutCollectedVariant(Recordset, Index, Values[Index], S_OK);
        Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        for (Index = 0; Index < ARRAY_SIZE(Columns); ++Index)
            CheckCollectedVariant(Recordset, Index, &Values[Index]);

        V_VT(&Invalid) = VT_I4;
        V_I4(&Invalid) = 40000;
        PutCollectedVariant(Recordset, 0, Invalid, OLEDB_E_ERRORS_OCCURRED);
        CheckCollectedVariant(Recordset, 0, &Values[0]);
        CheckLong(Recordset, L"EditMode", 0);

        PutCollectedVariant(Recordset, 3, Null, S_OK);
        CheckCollectedVariant(Recordset, 3, &Null);
        CheckLong(Recordset, L"EditMode", 1);
        Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckCollectedVariant(Recordset, 3, &Values[3]);
        for (Index = 0; Index < ARRAY_SIZE(Columns); ++Index)
        {
            PutCollectedVariant(Recordset, Index, Null, S_OK);
            CheckCollectedVariant(Recordset, Index, &Null);
        }
        Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        for (Index = 0; Index < ARRAY_SIZE(Columns); ++Index)
            CheckCollectedVariant(Recordset, Index, &Null);
        VariantClear(&Values[3]);
        Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    }
    IDispatch_Release(Recordset);
}

static void
TestNonNullableField(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();
    VARIANT Null = {0}, Field = {0};

    if (!Recordset)
        return;
    V_VT(&Null) = VT_NULL;
    V_VT(&Field) = VT_I4;
    AddRow(Recordset, 101);
    PutCollectedVariant(Recordset, 0, Null, OLEDB_E_ERRORS_OCCURRED);
    CheckCollectedValue(Recordset, &Field, 101, S_OK);
    CheckLong(Recordset, L"EditMode", 0);
    Invoke(Recordset, L"Close", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    IDispatch_Release(Recordset);
}

static void
TestDeleteCurrentRow(void)
{
    IDispatch *Recordset = NewRecordset();
    VARIANT Bookmark = {0}, Result = {0}, Arg = {0};
    VARIANT Field = {0};

    if (!Recordset)
        return;

    Invoke(Recordset, L"Delete", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_OBJECT_CLOSED);
    PutLong(Recordset, L"CursorLocation", 3, S_OK);
    PutLong(Recordset, L"LockType", 3, S_OK);
    PutLong(Recordset, L"CacheSize", 3, S_OK);
    if (!OpenRecordset(Recordset, NULL, 0))
        goto done;

    Invoke(Recordset, L"Delete", DISPATCH_METHOD, NULL, 0, NULL, ADO_E_NO_CURRENT_RECORD);
    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = 2;
    Invoke(Recordset, L"Delete", DISPATCH_METHOD, &Arg, 1, NULL, ADO_E_ILLEGAL_OPERATION);
    V_I4(&Arg) = -1;
    Invoke(Recordset, L"Delete", DISPATCH_METHOD, &Arg, 1, NULL, ADO_E_INVALID_ARGUMENT);

    AddRow(Recordset, 101);
    AddRow(Recordset, 102);
    AddRow(Recordset, 103);
    Invoke(Recordset, L"MoveFirst", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"Bookmark", DISPATCH_PROPERTYGET, NULL, 0, &Bookmark, S_OK);
    V_I4(&Arg) = 111;
    PutCollectedVariant(Recordset, 0, Arg, S_OK);
    Invoke(Recordset, L"Delete", DISPATCH_METHOD, NULL, 0, NULL, S_OK);

    CheckLong(Recordset, L"RecordCount", 2);
    CheckLong(Recordset, L"Status", 0x40000);
    CheckLong(Recordset, L"EditMode", 0);
    CheckBoolean(Recordset, L"BOF", VARIANT_FALSE);
    CheckBoolean(Recordset, L"EOF", VARIANT_FALSE);
    Invoke(Recordset, L"AbsolutePosition", DISPATCH_PROPERTYGET, NULL, 0, &Result, OLEDB_E_DELETED_ROW);
    VariantClear(&Result);
    Invoke(Recordset, L"Bookmark", DISPATCH_PROPERTYGET, NULL, 0, &Result, OLEDB_E_DELETED_ROW);
    VariantClear(&Result);
    V_VT(&Field) = VT_I4;
    V_I4(&Field) = 0;
    CheckCollectedValue(Recordset, &Field, 0, OLEDB_E_DELETED_ROW);
    Invoke(Recordset, L"Delete", DISPATCH_METHOD, NULL, 0, NULL, OLEDB_E_DELETED_ROW);
    Invoke(Recordset, L"Update", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"Status", 0x40000);
    Invoke(Recordset, L"AddNew", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 3);
    Invoke(Recordset, L"CancelUpdate", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"RecordCount", 2);
    CheckBoolean(Recordset, L"BOF", VARIANT_TRUE);
    CheckBoolean(Recordset, L"EOF", VARIANT_TRUE);

    if (V_VT(&Bookmark) != VT_EMPTY)
        Invoke(Recordset, L"Bookmark", DISPATCH_PROPERTYPUT, &Bookmark, 1, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 1);
    CheckCollectedValue(Recordset, &Field, 102, S_OK);
    Invoke(Recordset, L"MoveLast", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 2);
    CheckCollectedValue(Recordset, &Field, 103, S_OK);

    Invoke(Recordset, L"Delete", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckBoolean(Recordset, L"EOF", VARIANT_TRUE);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 102, S_OK);
    Invoke(Recordset, L"Delete", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"RecordCount", 0);
    Invoke(Recordset, L"MoveNext", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", -3);

    AddRow(Recordset, 104);
    CheckLong(Recordset, L"RecordCount", 1);
    CheckCollectedValue(Recordset, &Field, 104, S_OK);

done:
    VariantClear(&Bookmark);
    IDispatch_Release(Recordset);
}

static void
TestDeleteAndAppend(void)
{
    IDispatch *Recordset = OpenNavigationRecordset();
    VARIANT Field = {0}, Live = {0}, Deleted = {0};
    LONG Row;

    if (!Recordset) return;
    V_VT(&Field) = VT_I4;
    for (Row = 101; Row <= 108; ++Row)
        AddRow(Recordset, Row);
    Invoke(Recordset, L"Bookmark", DISPATCH_PROPERTYGET, NULL, 0, &Live, S_OK);
    PutLong(Recordset, L"AbsolutePosition", 4, S_OK);
    CheckCollectedValue(Recordset, &Field, 104, S_OK);
    Invoke(Recordset, L"Bookmark", DISPATCH_PROPERTYGET, NULL, 0, &Deleted, S_OK);
    Invoke(Recordset, L"Delete", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 102, S_OK);

    AddRow(Recordset, 109);
    CheckLong(Recordset, L"RecordCount", 8);
    Invoke(Recordset, L"Bookmark", DISPATCH_PROPERTYPUT, &Live, 1, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 7);
    CheckCollectedValue(Recordset, &Field, 108, S_OK);
    Invoke(Recordset, L"Bookmark", DISPATCH_PROPERTYPUT, &Deleted, 1, NULL, S_OK);
    CheckLong(Recordset, L"AbsolutePosition", 4);
    CheckCollectedValue(Recordset, &Field, 105, S_OK);
    Invoke(Recordset, L"MoveLast", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 109, S_OK);
    Invoke(Recordset, L"Delete", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    Invoke(Recordset, L"MovePrevious", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
    CheckCollectedValue(Recordset, &Field, 108, S_OK);
    VariantClear(&Deleted);
    VariantClear(&Live);
    IDispatch_Release(Recordset);
}

START_TEST(RecordsetConfiguration)
{
    HRESULT hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    TestCursorType();
    TestOpenCursorType();
    TestMaxRecords();
    TestPageSize();
    TestPageCount();
    TestAddRows();
    TestCollect();
    TestAbsolutePosition();
    TestSeekPosition();
    TestAbsolutePage();
    TestRecordStatus();
    TestDeleteCurrentRow();
    TestDeleteAndAppend();
    TestEditMode();
    TestGetRows();
    TestEmptyMoves();
    TestFieldOrder();
    TestFieldDefinedSize();
    TestMoveAfterAddNew();
    TestRelativeMove();
    TestMoveWithinCache();
    TestGetString();
    TestCancelAddNew();
    TestCompareBookmarks();
    TestMarshalOptions();
    TestStayInSync();
    TestDataMember();
    TestCancelEdit();
    TestNullableFields();
    TestNonNullableField();
    CoUninitialize();
}
