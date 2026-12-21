/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ADO parameter configuration
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <ole2.h>
#include <ocidl.h>

#define ADO_E_INVALID_ARGUMENT ((HRESULT)0x800a0bb9)

static const CLSID CLSID_Command = {0x00000507, 0, 0x10, {0x80, 0, 0, 0xaa, 0, 0x6d, 0x2e, 0xa4}};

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
CreateParameter(IDispatch *Command, LONG Direction, LONG Type, VARIANT *Result, HRESULT Expected)
{
    VARIANT Args[5] = {0};

    V_VT(&Args[1]) = VT_I4;
    V_VT(&Args[2]) = VT_I4;
    V_I4(&Args[2]) = Direction;
    V_VT(&Args[3]) = VT_I4;
    V_I4(&Args[3]) = Type;
    V_VT(&Args[4]) = VT_BSTR;
    V_BSTR(&Args[4]) = SysAllocString(L"Amount");
    VariantInit(Result);
    Invoke(Command, L"CreateParameter", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), Result, Expected);
    if (SUCCEEDED(Expected))
        ok(V_VT(Result) == VT_DISPATCH && V_DISPATCH(Result), "CreateParameter returned type %u\n", V_VT(Result));
    VariantClear(&Args[4]);
}

static void
CheckByte(IDispatch *Parameter, PWSTR Name, BYTE Expected)
{
    VARIANT Result;
    VariantInit(&Result);
    Invoke(Parameter, Name, DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    ok(V_VT(&Result) == VT_UI1, "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Result));
    if (V_VT(&Result) == VT_UI1)
        ok(V_UI1(&Result) == Expected, "%s is %u, expected %u\n", wine_dbgstr_w(Name), V_UI1(&Result), Expected);
    VariantClear(&Result);
}

static void
TestByte(IDispatch *Parameter, PWSTR Name)
{
    static const BYTE Values[] = {1, 38, 39, 255, 0};
    VARIANT Arg = {0};
    UINT i;

    CheckByte(Parameter, Name, 0);
    V_VT(&Arg) = VT_UI1;
    for (i = 0; i < ARRAY_SIZE(Values); ++i)
    {
        V_UI1(&Arg) = Values[i];
        Invoke(Parameter, Name, DISPATCH_PROPERTYPUT, &Arg, 1, NULL, S_OK);
        CheckByte(Parameter, Name, Values[i]);
    }
}

static void
CheckLong(IDispatch *Parameter, PWSTR Name, LONG Expected)
{
    VARIANT Result;
    VariantInit(&Result);
    Invoke(Parameter, Name, DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    ok(V_VT(&Result) == VT_I4, "%s has type %u\n", wine_dbgstr_w(Name), V_VT(&Result));
    if (V_VT(&Result) == VT_I4)
        ok(V_I4(&Result) == Expected, "%s is %ld, expected %ld\n", wine_dbgstr_w(Name), V_I4(&Result), Expected);
    VariantClear(&Result);
}

static void
SetLong(IDispatch *Parameter, PWSTR Name, LONG Value, HRESULT Expected)
{
    VARIANT Arg = {0};
    V_VT(&Arg) = VT_I4;
    V_I4(&Arg) = Value;
    Invoke(Parameter, Name, DISPATCH_PROPERTYPUT, &Arg, 1, NULL, Expected);
}

static void
TestAttributes(IDispatch *Parameter)
{
    static const LONG Flags[] = {0, 0x10, 0x40, 0x50, 0x80, 0x90, 0xc0, 0xd0};
    static const LONG InvalidFlags[] = {1, 0x100, -1};
    UINT i;

    CheckLong(Parameter, L"Attributes", 0);
    for (i = 0; i < ARRAY_SIZE(Flags); ++i)
    {
        SetLong(Parameter, L"Attributes", Flags[i], S_OK);
        CheckLong(Parameter, L"Attributes", Flags[i]);
    }
    for (i = 0; i < ARRAY_SIZE(InvalidFlags); ++i)
    {
        SetLong(Parameter, L"Attributes", InvalidFlags[i], ADO_E_INVALID_ARGUMENT);
        CheckLong(Parameter, L"Attributes", 0xd0);
    }
}

static void
TestDirection(IDispatch *Command, IDispatch *Parameter)
{
    static const LONG InvalidDirections[] = {0, 5, -1};
    VARIANT Created;
    LONG Direction;
    UINT i;

    CheckLong(Parameter, L"Direction", 1);
    for (Direction = 1; Direction <= 4; ++Direction)
    {
        SetLong(Parameter, L"Direction", Direction, S_OK);
        CheckLong(Parameter, L"Direction", Direction);
        CreateParameter(Command, Direction, 3, &Created, S_OK);
        if (V_VT(&Created) == VT_DISPATCH && V_DISPATCH(&Created))
            CheckLong(V_DISPATCH(&Created), L"Direction", Direction);
        VariantClear(&Created);
    }
    for (i = 0; i < ARRAY_SIZE(InvalidDirections); ++i)
    {
        SetLong(Parameter, L"Direction", InvalidDirections[i], ADO_E_INVALID_ARGUMENT);
        CheckLong(Parameter, L"Direction", 4);
        CreateParameter(Command, InvalidDirections[i], 3, &Created, ADO_E_INVALID_ARGUMENT);
        VariantClear(&Created);
    }
}

static void
TestType(IDispatch *Command, IDispatch *Parameter)
{
    static const LONG Types[] = {
        16, 2, 3, 20, 17, 18, 19, 21, 4, 5, 6, 14, 131, 11, 10, 132, 12, 9, 13, 72,
        7, 133, 134, 135, 8, 129, 200, 201, 130, 202, 203, 128, 204, 205, 136, 64, 138, 139,
        0x2003, 0x2081,
    };
    static const LONG InvalidTypes[] = {0x2000, 10000, -1};
    VARIANT Created;
    UINT i;

    CheckLong(Parameter, L"Type", 131);
    for (i = 0; i < ARRAY_SIZE(Types); ++i)
    {
        SetLong(Parameter, L"Type", Types[i], S_OK);
        CheckLong(Parameter, L"Type", Types[i]);
    }
    SetLong(Parameter, L"Type", 0, ADO_E_INVALID_ARGUMENT);
    CheckLong(Parameter, L"Type", 0x2081);
    CreateParameter(Command, 1, 0, &Created, S_OK);
    if (V_VT(&Created) == VT_DISPATCH && V_DISPATCH(&Created))
        CheckLong(V_DISPATCH(&Created), L"Type", 0);
    VariantClear(&Created);
    for (i = 0; i < ARRAY_SIZE(InvalidTypes); ++i)
    {
        SetLong(Parameter, L"Type", InvalidTypes[i], ADO_E_INVALID_ARGUMENT);
        CheckLong(Parameter, L"Type", 0x2081);
        CreateParameter(Command, 1, InvalidTypes[i], &Created, ADO_E_INVALID_ARGUMENT);
        VariantClear(&Created);
    }
}

START_TEST(Parameters)
{
    VARIANT Parameter;
    IDispatch *Command;
    HRESULT hr;

    hr = CoInitialize(NULL);
    ok(SUCCEEDED(hr), "CoInitialize returned %#lx\n", hr);
    if (FAILED(hr))
        return;
    hr = CoCreateInstance(&CLSID_Command, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Command);
    ok(hr == S_OK, "Command activation returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CreateParameter(Command, 1, 131, &Parameter, S_OK);
        if (V_VT(&Parameter) == VT_DISPATCH && V_DISPATCH(&Parameter))
        {
            TestByte(V_DISPATCH(&Parameter), L"Precision");
            TestByte(V_DISPATCH(&Parameter), L"NumericScale");
            TestAttributes(V_DISPATCH(&Parameter));
            TestDirection(Command, V_DISPATCH(&Parameter));
            TestType(Command, V_DISPATCH(&Parameter));
        }
        VariantClear(&Parameter);
        IDispatch_Release(Command);
    }
    CoUninitialize();
}
