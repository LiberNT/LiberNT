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
#define ADO_E_ITEM_NOT_FOUND ((HRESULT)0x800a0cc1)
#define ADO_E_INVALID_PARAM_INFO ((HRESULT)0x800a0e7c)
#define ADO_E_OBJECT_IN_COLLECTION ((HRESULT)0x800a0d27)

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
CreateNamedParameter(IDispatch *Command, PCWSTR Name, LONG Direction, LONG Type, LONG Size,
                     VARIANT *Result, HRESULT Expected)
{
    VARIANT Args[5] = {0};

    V_VT(&Args[1]) = VT_I4;
    V_I4(&Args[1]) = Size;
    V_VT(&Args[2]) = VT_I4;
    V_I4(&Args[2]) = Direction;
    V_VT(&Args[3]) = VT_I4;
    V_I4(&Args[3]) = Type;
    V_VT(&Args[4]) = VT_BSTR;
    V_BSTR(&Args[4]) = SysAllocString(Name);
    VariantInit(Result);
    Invoke(Command, L"CreateParameter", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), Result, Expected);
    if (SUCCEEDED(Expected))
        ok(V_VT(Result) == VT_DISPATCH && V_DISPATCH(Result), "CreateParameter returned type %u\n", V_VT(Result));
    VariantClear(&Args[4]);
}

static void
CreateParameter(IDispatch *Command, LONG Direction, LONG Type, VARIANT *Result, HRESULT Expected)
{
    CreateNamedParameter(Command, L"Amount", Direction, Type, 0, Result, Expected);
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

static void
CheckName(IDispatch *Parameter, PCWSTR Name)
{
    VARIANT Value;
    VariantInit(&Value);
    Invoke(Parameter, L"Name", DISPATCH_PROPERTYGET, NULL, 0, &Value, S_OK);
    ok(V_VT(&Value) == VT_BSTR, "Name has type %u\n", V_VT(&Value));
    if (V_VT(&Value) == VT_BSTR)
        ok(V_BSTR(&Value) && !lstrcmpW(V_BSTR(&Value), Name), "Name is %s, expected %s\n",
           wine_dbgstr_w(V_BSTR(&Value)), wine_dbgstr_w(Name));
    VariantClear(&Value);
}

static void
CheckItem(IDispatch *Collection, VARIANT *Index, PCWSTR Name)
{
    VARIANT Item;
    VariantInit(&Item);
    Invoke(Collection, L"Item", DISPATCH_PROPERTYGET, Index, 1, &Item, Name ? S_OK : ADO_E_ITEM_NOT_FOUND);
    if (Name)
    {
        ok(V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item), "Item has type %u\n", V_VT(&Item));
        if (V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item))
            CheckName(V_DISPATCH(&Item), Name);
    }
    VariantClear(&Item);
}

static void
TestOrdinals(IDispatch *Collection)
{
    static const struct { DOUBLE Value; PCWSTR Name; } Fractions[] = {
        {-0.6, NULL}, {-0.1, L"Alpha"}, {0.5, L"Alpha"}, {0.6, L"Beta"}, {1.5, L"alpha"}, {2.9, NULL},
    };
    VARIANT Index = {0};
    UINT i;

    V_VT(&Index) = VT_I1;
    V_I1(&Index) = 1;
    CheckItem(Collection, &Index, L"Beta");
    V_VT(&Index) = VT_I2;
    V_I2(&Index) = 1;
    CheckItem(Collection, &Index, L"Beta");
    V_VT(&Index) = VT_I4;
    V_I4(&Index) = 0;
    CheckItem(Collection, &Index, L"Alpha");
    V_I4(&Index) = 2;
    CheckItem(Collection, &Index, L"alpha");
    V_I4(&Index) = -1;
    CheckItem(Collection, &Index, NULL);
    V_VT(&Index) = VT_I8;
    V_I8(&Index) = 1;
    CheckItem(Collection, &Index, sizeof(LONG_PTR) == sizeof(LONGLONG) ? L"Beta" : NULL);
    V_VT(&Index) = VT_R4;
    V_R4(&Index) = 1.0f;
    CheckItem(Collection, &Index, L"Beta");
    V_VT(&Index) = VT_R8;
    for (i = 0; i < ARRAY_SIZE(Fractions); ++i)
    {
        V_R8(&Index) = Fractions[i].Value;
        CheckItem(Collection, &Index, Fractions[i].Name);
    }
    V_VT(&Index) = VT_UI4;
    V_UI4(&Index) = 1;
    CheckItem(Collection, &Index, NULL);
    V_VT(&Index) = VT_EMPTY;
    CheckItem(Collection, &Index, NULL);
}

static void
CheckNamedItem(IDispatch *Collection, PCWSTR IndexName, PCWSTR Expected)
{
    VARIANT Index = {0};
    V_VT(&Index) = VT_BSTR;
    V_BSTR(&Index) = SysAllocString(IndexName);
    CheckItem(Collection, &Index, Expected);
    VariantClear(&Index);
}

static void
TestDelete(IDispatch *Collection)
{
    VARIANT Index = {0};

    V_VT(&Index) = VT_BSTR;
    V_BSTR(&Index) = SysAllocString(L"ALPHA");
    Invoke(Collection, L"Delete", DISPATCH_METHOD, &Index, 1, NULL, S_OK);
    CheckLong(Collection, L"Count", 2);
    CheckNamedItem(Collection, L"alpha", L"Alpha");
    Invoke(Collection, L"Delete", DISPATCH_METHOD, &Index, 1, NULL, S_OK);
    CheckNamedItem(Collection, L"alpha", NULL);
    Invoke(Collection, L"Delete", DISPATCH_METHOD, &Index, 1, NULL, ADO_E_ITEM_NOT_FOUND);
    VariantClear(&Index);

    V_VT(&Index) = VT_I2;
    V_I2(&Index) = 0;
    CheckItem(Collection, &Index, L"Beta");
    Invoke(Collection, L"Delete", DISPATCH_METHOD, &Index, 1, NULL, S_OK);
    CheckLong(Collection, L"Count", 0);
}

static void
TestAppend(IDispatch *Command, IDispatch *Collection)
{
    static const struct { LONG Type, Size; HRESULT Status; } Cases[] = {
        {0, 0, ADO_E_INVALID_PARAM_INFO}, {3, 0, S_OK}, {8, 0, S_OK},
        {128, 0, ADO_E_INVALID_PARAM_INFO}, {129, 0, ADO_E_INVALID_PARAM_INFO},
        {130, 0, ADO_E_INVALID_PARAM_INFO}, {202, 0, ADO_E_INVALID_PARAM_INFO},
        {202, -1, S_OK}, {201, -2, S_OK}, {204, 8, S_OK}, {0x2003, 0, S_OK},
    };
    VARIANT Parameter;
    LONG Count = 0;
    UINT i;

    for (i = 0; i < ARRAY_SIZE(Cases); ++i)
    {
        CreateNamedParameter(Command, L"Extra", 1, Cases[i].Type, Cases[i].Size, &Parameter, S_OK);
        if (V_VT(&Parameter) == VT_DISPATCH && V_DISPATCH(&Parameter))
        {
            Invoke(Collection, L"Append", DISPATCH_METHOD, &Parameter, 1, NULL, Cases[i].Status);
            if (SUCCEEDED(Cases[i].Status))
                Invoke(Collection, L"Append", DISPATCH_METHOD, &Parameter, 1, NULL, ADO_E_OBJECT_IN_COLLECTION);
        }
        if (SUCCEEDED(Cases[i].Status))
            ++Count;
        CheckLong(Collection, L"Count", Count);
        VariantClear(&Parameter);
    }
}

static void
TestCollection(IDispatch *Command)
{
    static const PCWSTR Names[] = {L"Alpha", L"Beta", L"alpha"};
    IDispatch *Collection;
    VARIANT Result, Parameter;
    UINT i;

    VariantInit(&Result);
    Invoke(Command, L"Parameters", DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    ok(V_VT(&Result) == VT_DISPATCH && V_DISPATCH(&Result), "Parameters has type %u\n", V_VT(&Result));
    if (V_VT(&Result) == VT_DISPATCH && V_DISPATCH(&Result))
    {
        Collection = V_DISPATCH(&Result);
        for (i = 0; i < ARRAY_SIZE(Names); ++i)
        {
            CreateNamedParameter(Command, Names[i], 1, 3, 0, &Parameter, S_OK);
            if (V_VT(&Parameter) == VT_DISPATCH && V_DISPATCH(&Parameter))
                Invoke(Collection, L"Append", DISPATCH_METHOD, &Parameter, 1, NULL, S_OK);
            VariantClear(&Parameter);
        }
        CheckLong(Collection, L"Count", ARRAY_SIZE(Names));
        Invoke(Collection, L"Refresh", DISPATCH_METHOD, NULL, 0, NULL, S_OK);
        CheckLong(Collection, L"Count", ARRAY_SIZE(Names));
        TestOrdinals(Collection);
        CheckNamedItem(Collection, L"beta", L"Beta");
        CheckNamedItem(Collection, L"ALPHA", L"alpha");
        CheckNamedItem(Collection, L"0", NULL);
        CheckNamedItem(Collection, L"missing", NULL);
        TestDelete(Collection);
        TestAppend(Command, Collection);
    }
    VariantClear(&Result);
}

static IEnumVARIANT *
GetEnumerator(IDispatch *Collection)
{
    IEnumVARIANT *Enumerator = NULL;
    VARIANT Result = {0};
    DISPPARAMS Params = {0};
    HRESULT hr;

    hr = IDispatch_Invoke(Collection, DISPID_NEWENUM, &IID_NULL, LOCALE_USER_DEFAULT,
                         DISPATCH_METHOD | DISPATCH_PROPERTYGET, &Params, &Result, NULL, NULL);
    ok(hr == S_OK, "_NewEnum returned %#lx\n", hr);
    ok(V_VT(&Result) == VT_UNKNOWN && V_UNKNOWN(&Result),
       "_NewEnum returned type %u\n", V_VT(&Result));
    if (V_VT(&Result) == VT_UNKNOWN && V_UNKNOWN(&Result))
    {
        hr = IUnknown_QueryInterface(V_UNKNOWN(&Result), &IID_IEnumVARIANT, (void **)&Enumerator);
        ok(hr == S_OK, "Enumerator query returned %#lx\n", hr);
    }
    VariantClear(&Result);
    return Enumerator;
}

static void
AppendNamedParameter(IDispatch *Command, IDispatch *Collection, PCWSTR Name)
{
    VARIANT Parameter;

    CreateNamedParameter(Command, Name, 1, 3, 0, &Parameter, S_OK);
    if (V_VT(&Parameter) == VT_DISPATCH && V_DISPATCH(&Parameter))
        Invoke(Collection, L"Append", DISPATCH_METHOD, &Parameter, 1, NULL, S_OK);
    VariantClear(&Parameter);
}

static void
CheckEnumeration(IEnumVARIANT *Enumerator, ULONG Requested, ULONG Expected, const PCWSTR *Names)
{
    VARIANT Items[3] = {{0}};
    ULONG Count = 0, i;
    HRESULT hr;

    hr = IEnumVARIANT_Next(Enumerator, Requested, Items, &Count);
    ok(hr == (Requested == Expected ? S_OK : S_FALSE), "Next returned %#lx\n", hr);
    ok(Count == Expected, "Next fetched %lu, expected %lu\n", Count, Expected);
    for (i = 0; i < min(Count, Expected); ++i)
    {
        ok(V_VT(&Items[i]) == VT_DISPATCH && V_DISPATCH(&Items[i]),
           "Enumerated item %lu has type %u\n", i, V_VT(&Items[i]));
        if (V_VT(&Items[i]) == VT_DISPATCH && V_DISPATCH(&Items[i]))
            CheckName(V_DISPATCH(&Items[i]), Names[i]);
    }
    for (i = 0; i < ARRAY_SIZE(Items); ++i)
        VariantClear(&Items[i]);
}

static void
TestEnumeration(void)
{
    static const PCWSTR InitialNames[] = {L"alpha", L"beta", L"gamma"};
    static const PCWSTR UpdatedNames[] = {L"alpha", L"gamma", L"delta"};
    IEnumVARIANT *Enumerator = NULL, *Clone = NULL;
    IDispatch *Command, *Collection;
    VARIANT Result = {0}, Index = {0};
    HRESULT hr;
    UINT i;

    hr = CoCreateInstance(&CLSID_Command, NULL, CLSCTX_INPROC_SERVER, &IID_IDispatch, (void **)&Command);
    ok(hr == S_OK, "Command activation returned %#lx\n", hr);
    if (FAILED(hr))
        return;

    Invoke(Command, L"Parameters", DISPATCH_PROPERTYGET, NULL, 0, &Result, S_OK);
    if (V_VT(&Result) != VT_DISPATCH || !V_DISPATCH(&Result))
    {
        ok(0, "Parameters returned type %u\n", V_VT(&Result));
        VariantClear(&Result);
        IDispatch_Release(Command);
        return;
    }
    Collection = V_DISPATCH(&Result);
    Enumerator = GetEnumerator(Collection);
    if (Enumerator)
    {
        CheckEnumeration(Enumerator, 1, 0, NULL);
        for (i = 0; i < ARRAY_SIZE(InitialNames); ++i)
            AppendNamedParameter(Command, Collection, InitialNames[i]);
        CheckEnumeration(Enumerator, 3, 3, InitialNames);
        hr = IEnumVARIANT_Reset(Enumerator);
        ok(hr == S_OK, "Reset returned %#lx\n", hr);
        CheckEnumeration(Enumerator, 1, 1, InitialNames);
        hr = IEnumVARIANT_Clone(Enumerator, &Clone);
        ok(hr == S_OK && Clone, "Clone returned %#lx, %p\n", hr, Clone);

        V_VT(&Index) = VT_I4;
        V_I4(&Index) = 1;
        Invoke(Collection, L"Delete", DISPATCH_METHOD, &Index, 1, NULL, S_OK);
        AppendNamedParameter(Command, Collection, UpdatedNames[2]);
        CheckEnumeration(Enumerator, 3, 2, UpdatedNames + 1);
        hr = IEnumVARIANT_Reset(Enumerator);
        ok(hr == S_OK, "Reset returned %#lx\n", hr);
    }
    VariantClear(&Result);
    IDispatch_Release(Command);

    if (Clone)
    {
        CheckEnumeration(Clone, 3, 2, UpdatedNames + 1);
        IEnumVARIANT_Release(Clone);
    }
    if (Enumerator)
    {
        hr = IEnumVARIANT_Skip(Enumerator, 1);
        ok(hr == S_OK, "Skip returned %#lx\n", hr);
        CheckEnumeration(Enumerator, 3, 2, UpdatedNames + 1);
        hr = IEnumVARIANT_Skip(Enumerator, 1);
        ok(hr == S_FALSE, "Skip at the end returned %#lx\n", hr);
        IEnumVARIANT_Release(Enumerator);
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
        TestCollection(Command);
        IDispatch_Release(Command);
    }
    TestEnumeration();
    CoUninitialize();
}
