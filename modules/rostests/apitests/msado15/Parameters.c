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
#define ADO_E_ILLEGAL_OPERATION ((HRESULT)0x800a0c93)
#define ADO_E_DATA_CONVERSION ((HRESULT)0x800a0d5d)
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
CreateParameterValue(IDispatch *Command, PCWSTR Name, LONG Direction, LONG Type, LONG Size,
                     VARIANT Value, VARIANT *Result, HRESULT Expected)
{
    VARIANT Args[5] = {0};

    Args[0] = Value;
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
CreateNamedParameter(IDispatch *Command, PCWSTR Name, LONG Direction, LONG Type, LONG Size,
                     VARIANT *Result, HRESULT Expected)
{
    VARIANT value = {0};

    CreateParameterValue(Command, Name, Direction, Type, Size, value, Result, Expected);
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

static void
WriteChunkString(IDispatch *Parameter, PWSTR Method, WORD Flags, const WCHAR *Text, UINT Length, HRESULT Expected)
{
    VARIANT arg = {0};

    V_VT(&arg) = VT_BSTR;
    V_BSTR(&arg) = SysAllocStringLen(Text, Length);
    ok(V_BSTR(&arg) != NULL, "Allocating the string chunk failed\n");
    if (V_BSTR(&arg)) Invoke(Parameter, Method, Flags, &arg, 1, NULL, Expected);
    VariantClear(&arg);
}

static void
CheckChunkString(IDispatch *Parameter, const WCHAR *Expected, UINT Length)
{
    VARIANT value = {0};

    Invoke(Parameter, L"Value", DISPATCH_PROPERTYGET, NULL, 0, &value, S_OK);
    ok(V_VT(&value) == VT_BSTR && SysStringLen(V_BSTR(&value)) == Length &&
       !memcmp(V_BSTR(&value), Expected, Length * sizeof(WCHAR)),
       "Value returned type %u and unexpected string data\n", V_VT(&value));
    VariantClear(&value);
}

static void
AppendChunkBytes(IDispatch *Parameter, LONG Lower, const BYTE *Bytes, ULONG Count, HRESULT Expected)
{
    VARIANT arg = {0};
    void *data;
    HRESULT hr;

    V_VT(&arg) = VT_ARRAY | VT_UI1;
    V_ARRAY(&arg) = SafeArrayCreateVector(VT_UI1, Lower, Count);
    ok(V_ARRAY(&arg) != NULL, "Allocating the byte chunk failed\n");
    if (V_ARRAY(&arg))
    {
        hr = SafeArrayAccessData(V_ARRAY(&arg), &data);
        ok(hr == S_OK, "Accessing the byte chunk returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            if (Count) memcpy(data, Bytes, Count);
            SafeArrayUnaccessData(V_ARRAY(&arg));
            Invoke(Parameter, L"AppendChunk", DISPATCH_METHOD, &arg, 1, NULL, Expected);
        }
    }
    VariantClear(&arg);
}

static void
CheckChunkBytes(IDispatch *Parameter, LONG Lower, const BYTE *Expected, ULONG Count)
{
    VARIANT value = {0};
    LONG first = 0, last = 0, end = Lower + Count - 1;
    void *data;
    HRESULT hr;

    Invoke(Parameter, L"Value", DISPATCH_PROPERTYGET, NULL, 0, &value, S_OK);
    ok(V_VT(&value) == (VT_ARRAY | VT_UI1) && V_ARRAY(&value), "Value returned type %u\n", V_VT(&value));
    if (V_VT(&value) == (VT_ARRAY | VT_UI1) && V_ARRAY(&value))
    {
        SAFEARRAY *array = V_ARRAY(&value);

        ok(SafeArrayGetDim(array) == 1, "Expected a one-dimensional byte array\n");
        SafeArrayGetLBound(array, 1, &first);
        SafeArrayGetUBound(array, 1, &last);
        ok(first == Lower && last == end, "Value array bounds are %ld through %ld\n", first, last);
        hr = SafeArrayAccessData(array, &data);
        ok(hr == S_OK, "Accessing the returned value failed with %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            if (first == Lower && last == end)
                ok(!memcmp(data, Expected, Count), "Unexpected bytes in the parameter value\n");
            SafeArrayUnaccessData(array);
        }
    }
    VariantClear(&value);
}

static void
TestTextChunks(IDispatch *Command)
{
    static const LONG types[] = {8, 129, 130, 200, 201, 202, 203};
    static const WCHAR embedded[] = {L'b', 0, L'c'};
    static const WCHAR text[] = {L'o', L'l', L'd', L'a', L'b', 0, L'c', L'Z'};
    static const BYTE last[] = {'Z'};
    VARIANT parameter, arg = {0};
    UINT i;

    for (i = 0; i < ARRAY_SIZE(types); ++i)
    {
        winetest_push_context("text parameter type %ld", types[i]);
        CreateNamedParameter(Command, L"Payload", 1, types[i], 32, &parameter, S_OK);
        if (V_VT(&parameter) == VT_DISPATCH && V_DISPATCH(&parameter))
        {
            IDispatch *object = V_DISPATCH(&parameter);

            WriteChunkString(object, L"Value", DISPATCH_PROPERTYPUT, L"old", 3, S_OK);
            WriteChunkString(object, L"AppendChunk", DISPATCH_METHOD, L"a", 1, S_OK);
            CheckChunkString(object, L"olda", 4);
            WriteChunkString(object, L"AppendChunk", DISPATCH_METHOD, embedded, ARRAY_SIZE(embedded), S_OK);
            AppendChunkBytes(object, -2, last, ARRAY_SIZE(last), S_OK);
            CheckChunkString(object, text, ARRAY_SIZE(text));
            WriteChunkString(object, L"AppendChunk", DISPATCH_METHOD, L"", 0, ADO_E_INVALID_ARGUMENT);
            V_VT(&arg) = VT_NULL;
            Invoke(object, L"AppendChunk", DISPATCH_METHOD, &arg, 1, NULL, ADO_E_INVALID_ARGUMENT);
            CheckChunkString(object, text, ARRAY_SIZE(text));
        }
        VariantClear(&parameter);
        winetest_pop_context();
    }
    CreateNamedParameter(Command, L"Payload", 1, 203, 0, &parameter, S_OK);
    if (V_VT(&parameter) == VT_DISPATCH && V_DISPATCH(&parameter))
    {
        IDispatch *object = V_DISPATCH(&parameter);

        SetLong(object, L"Value", 17, S_OK);
        WriteChunkString(object, L"AppendChunk", DISPATCH_METHOD, L"x", 1, S_OK);
        CheckChunkString(object, L"17x", 3);
    }
    VariantClear(&parameter);
}

static void
TestBinaryChunks(IDispatch *Command)
{
    static const LONG types[] = {128, 204, 205};
    static const BYTE first[] = {0, 0x7f}, second[] = {0xff, 0x22};
    static const BYTE combined[] = {'A', 0, 0, 0x7f, 0xff, 0x22, 'Z', 0};
    static const BYTE from_array[] = {0xff, 0x22, 0, 0x7f};
    VARIANT parameter, arg = {0};
    UINT i;

    for (i = 0; i < ARRAY_SIZE(types); ++i)
    {
        winetest_push_context("binary parameter type %ld", types[i]);
        CreateNamedParameter(Command, L"Payload", 1, types[i], 2, &parameter, S_OK);
        if (V_VT(&parameter) == VT_DISPATCH && V_DISPATCH(&parameter))
        {
            IDispatch *object = V_DISPATCH(&parameter);

            WriteChunkString(object, L"AppendChunk", DISPATCH_METHOD, L"A", 1, S_OK);
            AppendChunkBytes(object, 5, first, ARRAY_SIZE(first), S_OK);
            AppendChunkBytes(object, -3, second, ARRAY_SIZE(second), S_OK);
            WriteChunkString(object, L"AppendChunk", DISPATCH_METHOD, L"Z", 1, S_OK);
            CheckChunkBytes(object, 0, combined, ARRAY_SIZE(combined));
            AppendChunkBytes(object, 0, NULL, 0, ADO_E_INVALID_ARGUMENT);
            V_VT(&arg) = VT_I4;
            V_I4(&arg) = 81;
            Invoke(object, L"AppendChunk", DISPATCH_METHOD, &arg, 1, NULL, ADO_E_INVALID_ARGUMENT);
            CheckChunkBytes(object, 0, combined, ARRAY_SIZE(combined));
            V_VT(&arg) = VT_NULL;
            Invoke(object, L"Value", DISPATCH_PROPERTYPUT, &arg, 1, NULL, S_OK);
            AppendChunkBytes(object, -3, second, ARRAY_SIZE(second), S_OK);
            CheckChunkBytes(object, -3, second, ARRAY_SIZE(second));
            AppendChunkBytes(object, 5, first, ARRAY_SIZE(first), S_OK);
            CheckChunkBytes(object, 0, from_array, ARRAY_SIZE(from_array));
        }
        VariantClear(&parameter);
        winetest_pop_context();
    }
    CreateParameter(Command, 1, 3, &parameter, S_OK);
    if (V_VT(&parameter) == VT_DISPATCH && V_DISPATCH(&parameter))
        WriteChunkString(V_DISPATCH(&parameter), L"AppendChunk", DISPATCH_METHOD, L"data", 4, ADO_E_ILLEGAL_OPERATION);
    VariantClear(&parameter);
}

static void
CheckChunkMatrix(IDispatch *Parameter, LONG SecondLower, LONG SecondUpper, const BYTE *Expected, UINT Length)
{
    VARIANT value = {0};
    LONG first_lower = 0, first_upper = 0, second_lower = 0, second_upper = 0;
    HRESULT hr;
    void *data;

    Invoke(Parameter, L"Value", DISPATCH_PROPERTYGET, NULL, 0, &value, S_OK);
    ok(V_VT(&value) == (VT_ARRAY | VT_UI1) && V_ARRAY(&value), "Value returned type %u\n", V_VT(&value));
    if (V_VT(&value) == (VT_ARRAY | VT_UI1) && V_ARRAY(&value))
    {
        SAFEARRAY *array = V_ARRAY(&value);

        ok(SafeArrayGetDim(array) == 2, "Multidimensional chunk has %u dimensions\n", SafeArrayGetDim(array));
        if (SafeArrayGetDim(array) == 2)
        {
            SafeArrayGetLBound(array, 1, &first_lower);
            SafeArrayGetUBound(array, 1, &first_upper);
            SafeArrayGetLBound(array, 2, &second_lower);
            SafeArrayGetUBound(array, 2, &second_upper);
            ok(first_lower == 3 && first_upper == 4 && second_lower == SecondLower && second_upper == SecondUpper,
               "Chunk bounds are %ld through %ld, %ld through %ld\n", first_lower, first_upper,
               second_lower, second_upper);
            hr = SafeArrayAccessData(array, &data);
            ok(hr == S_OK, "Accessing the multidimensional value returned %#lx\n", hr);
            if (SUCCEEDED(hr))
            {
                if (first_lower == 3 && first_upper == 4 && second_lower == SecondLower && second_upper == SecondUpper)
                    ok(!memcmp(data, Expected, Length), "Unexpected bytes in the multidimensional value\n");
                SafeArrayUnaccessData(array);
            }
        }
    }
    VariantClear(&value);
}

static void
CheckChunkArgumentShapes(IDispatch *Command, IDispatch *object)
{
    static const BYTE matrix[] = {'a', 0, 'b', 0, 'c', 0};
    static const BYTE suffix[] = {'X', 'Y'};
    static const BYTE combined[] = {'a', 0, 'b', 'X', 'Y', 0, 0, 0, 0, 0};
    SAFEARRAYBOUND bounds[] = {{2, 3}, {3, -2}};
    VARIANT binary, arg = {0}, source = {0};
    SAFEARRAY *array;
    BSTR text;
    void *data;
    HRESULT hr;

    text = SysAllocString(L"u");
    ok(text != NULL, "Allocating the referenced string failed\n");
    if (!text) return;
    V_VT(&arg) = VT_BSTR | VT_BYREF;
    V_BSTRREF(&arg) = &text;
    Invoke(object, L"AppendChunk", DISPATCH_METHOD, &arg, 1, NULL, S_OK);
    V_VT(&source) = VT_BSTR;
    V_BSTR(&source) = text;
    V_VT(&arg) = VT_VARIANT | VT_BYREF;
    V_VARIANTREF(&arg) = &source;
    Invoke(object, L"AppendChunk", DISPATCH_METHOD, &arg, 1, NULL, S_OK);
    VariantClear(&source);
    CheckChunkString(object, L"uu", 2);

    array = SafeArrayCreate(VT_UI1, ARRAY_SIZE(bounds), bounds);
    ok(array != NULL, "Allocating the multidimensional chunk failed\n");
    if (array)
    {
        hr = SafeArrayAccessData(array, &data);
        ok(hr == S_OK, "Accessing the multidimensional chunk returned %#lx\n", hr);
        if (SUCCEEDED(hr))
        {
            memcpy(data, matrix, sizeof(matrix));
            SafeArrayUnaccessData(array);
            V_VT(&arg) = VT_ARRAY | VT_UI1 | VT_BYREF;
            V_ARRAYREF(&arg) = &array;
            Invoke(object, L"AppendChunk", DISPATCH_METHOD, &arg, 1, NULL, S_OK);
            CheckChunkString(object, L"uuab", 4);
            CreateNamedParameter(Command, L"Payload", 1, 205, 0, &binary, S_OK);
            if (V_VT(&binary) == VT_DISPATCH && V_DISPATCH(&binary))
            {
                IDispatch *bytes = V_DISPATCH(&binary);

                Invoke(bytes, L"AppendChunk", DISPATCH_METHOD, &arg, 1, NULL, S_OK);
                AppendChunkBytes(bytes, 4, suffix, ARRAY_SIZE(suffix), S_OK);
                CheckChunkMatrix(bytes, 0, 4, combined, ARRAY_SIZE(combined));
            }
            VariantClear(&binary);

            CreateNamedParameter(Command, L"Payload", 1, 205, 3, &binary, S_OK);
            if (V_VT(&binary) == VT_DISPATCH && V_DISPATCH(&binary))
            {
                IDispatch *bytes = V_DISPATCH(&binary);

                V_VT(&arg) = VT_ARRAY | VT_UI1;
                V_ARRAY(&arg) = array;
                Invoke(bytes, L"Value", DISPATCH_PROPERTYPUT, &arg, 1, NULL, S_OK);
                CheckChunkMatrix(bytes, -2, 0, matrix, ARRAY_SIZE(matrix));
                SetLong(bytes, L"Size", 2, S_OK);
                Invoke(bytes, L"Value", DISPATCH_PROPERTYPUT, &arg, 1, NULL, ADO_E_DATA_CONVERSION);
                CheckChunkMatrix(bytes, -2, 0, matrix, ARRAY_SIZE(matrix));
            }
            VariantClear(&binary);
        }
        SafeArrayDestroy(array);
    }
}

static void
TestChunkArgumentShapes(IDispatch *Command)
{
    VARIANT parameter;

    CreateNamedParameter(Command, L"Payload", 1, 203, 0, &parameter, S_OK);
    if (V_VT(&parameter) == VT_DISPATCH && V_DISPATCH(&parameter))
        CheckChunkArgumentShapes(Command, V_DISPATCH(&parameter));
    VariantClear(&parameter);
}

static void
CheckTypedNumber(IDispatch *Parameter, VARTYPE Type, LONG Expected)
{
    VARIANT value = {0}, number = {0};
    HRESULT hr;

    Invoke(Parameter, L"Value", DISPATCH_PROPERTYGET, NULL, 0, &value, S_OK);
    ok(V_VT(&value) == Type, "Expected value type %u, got %u\n", Type, V_VT(&value));
    hr = VariantChangeType(&number, &value, 0, VT_I4);
    ok(hr == S_OK && V_I4(&number) == Expected, "Expected value %ld, got %#lx and %ld\n",
       Expected, hr, V_I4(&number));
    VariantClear(&number);
    VariantClear(&value);
}

static void
CheckValueType(IDispatch *Parameter, VARTYPE Type)
{
    VARIANT value = {0};

    Invoke(Parameter, L"Value", DISPATCH_PROPERTYGET, NULL, 0, &value, S_OK);
    ok(V_VT(&value) == Type, "Expected value type %u, got %u\n", Type, V_VT(&value));
    VariantClear(&value);
}

static void
TestTypedNumbers(IDispatch *Command)
{
    static const struct { LONG type; VARTYPE variant_type; LONG value; } cases[] =
    {
        {2, VT_I2, 17}, {3, VT_I4, 17}, {4, VT_R4, 17}, {5, VT_R8, 17}, {6, VT_CY, 17},
        {7, VT_DATE, 17}, {11, VT_BOOL, -1}, {14, VT_DECIMAL, 17}, {16, VT_I2, 17}, {17, VT_I2, 17},
        {18, VT_I4, 17}, {19, VT_R8, 17}, {20, sizeof(INT_PTR) == sizeof(LONGLONG) ? VT_I8 : VT_DECIMAL, 17},
        {21, VT_DECIMAL, 17}, {64, VT_DATE, 17}, {131, VT_DECIMAL, 17},
        {133, VT_DATE, 17}, {134, VT_DATE, 17}, {135, VT_DATE, 17}, {139, VT_DECIMAL, 17}
    };
    VARIANT parameter, arg = {0};
    UINT i;

    for (i = 0; i < ARRAY_SIZE(cases); ++i)
    {
        winetest_push_context("parameter data type %ld", cases[i].type);
        CreateNamedParameter(Command, L"Value", 1, cases[i].type, 0, &parameter, S_OK);
        if (V_VT(&parameter) == VT_DISPATCH && V_DISPATCH(&parameter))
        {
            IDispatch *object = V_DISPATCH(&parameter);

            SetLong(object, L"Value", 17, S_OK);
            CheckTypedNumber(object, cases[i].variant_type, cases[i].value);
            WriteChunkString(object, L"Value", DISPATCH_PROPERTYPUT, L"text", 4, ADO_E_DATA_CONVERSION);
            CheckTypedNumber(object, cases[i].variant_type, cases[i].value);
            if (cases[i].variant_type == VT_I2)
            {
                SetLong(object, L"Value", 32768, DISP_E_OVERFLOW);
                CheckTypedNumber(object, VT_I2, 17);
            }
            V_VT(&arg) = VT_NULL;
            Invoke(object, L"Value", DISPATCH_PROPERTYPUT, &arg, 1, NULL, S_OK);
            CheckValueType(object, VT_NULL);
            V_VT(&arg) = VT_EMPTY;
            Invoke(object, L"Value", DISPATCH_PROPERTYPUT, &arg, 1, NULL, S_OK);
            CheckValueType(object, VT_EMPTY);
        }
        VariantClear(&parameter);
        winetest_pop_context();
    }
}

static void
TestTypedTextAndBytes(IDispatch *Command)
{
    static const BYTE bytes[] = {'t', 0, 'e', 0, 'x', 0, 't', 0};
    VARIANT parameter;
    IDispatch *object;

    CreateNamedParameter(Command, L"Value", 1, 203, 2, &parameter, S_OK);
    if (V_VT(&parameter) == VT_DISPATCH && V_DISPATCH(&parameter))
    {
        object = V_DISPATCH(&parameter);
        SetLong(object, L"Value", 17, S_OK);
        CheckChunkString(object, L"17", 2);
        WriteChunkString(object, L"Value", DISPATCH_PROPERTYPUT, L"text", 4, ADO_E_DATA_CONVERSION);
        CheckChunkString(object, L"text", 4);
    }
    VariantClear(&parameter);

    CreateNamedParameter(Command, L"Value", 1, 205, 2, &parameter, S_OK);
    if (V_VT(&parameter) == VT_DISPATCH && V_DISPATCH(&parameter))
    {
        object = V_DISPATCH(&parameter);
        WriteChunkString(object, L"Value", DISPATCH_PROPERTYPUT, L"text", 4, ADO_E_DATA_CONVERSION);
        CheckChunkBytes(object, 0, bytes, ARRAY_SIZE(bytes));
        SetLong(object, L"Value", 17, ADO_E_DATA_CONVERSION);
        CheckChunkBytes(object, 0, bytes, ARRAY_SIZE(bytes));
    }
    VariantClear(&parameter);

    CreateParameter(Command, 1, 136, &parameter, S_OK);
    if (V_VT(&parameter) == VT_DISPATCH && V_DISPATCH(&parameter))
    {
        object = V_DISPATCH(&parameter);
        SetLong(object, L"Value", 17, DISP_E_BADVARTYPE);
        CheckValueType(object, VT_EMPTY);
    }
    VariantClear(&parameter);
}

static void
CheckParameterName(IDispatch *Parameter, const WCHAR *Expected, UINT Length)
{
    VARIANT Value = {0};
    BSTR Name;

    Invoke(Parameter, L"Name", DISPATCH_PROPERTYGET, NULL, 0, &Value, S_OK);
    ok(V_VT(&Value) == VT_BSTR, "Name returned type %u\n", V_VT(&Value));
    if (V_VT(&Value) == VT_BSTR)
    {
        Name = V_BSTR(&Value);
        ok(!!Name == !!Expected && SysStringLen(Name) == Length,
           "Name returned null=%d and length %u, expected null=%d and length %u\n",
           !Name, SysStringLen(Name), !Expected, Length);
        if (Name && Expected && SysStringLen(Name) == Length)
            ok(!memcmp(Name, Expected, Length * sizeof(WCHAR)), "Name returned unexpected characters\n");
    }
    VariantClear(&Value);
}

static void
CheckNamedParameterSize(IDispatch *Command, DISPID CreateId, DISPID NameId,
                        VARIANT *Args, UINT Count, UINT ExpectedIndex)
{
    DISPPARAMS Params = {Args, &NameId, Count, 1};
    VARIANT Parameter = {0};
    EXCEPINFO Exception = {0};
    UINT Index = ~0u;
    HRESULT hr;

    hr = IDispatch_Invoke(Command, CreateId, &IID_NULL, LOCALE_USER_DEFAULT, DISPATCH_METHOD,
                          &Params, &Parameter, &Exception, &Index);
    ok(hr == DISP_E_OVERFLOW, "CreateParameter with a named argument returned %#lx\n", hr);
    ok(Index == ExpectedIndex, "CreateParameter reported argument %u, expected %u\n", Index, ExpectedIndex);
    ok(V_VT(&Parameter) == VT_EMPTY, "CreateParameter returned variant type %u\n", V_VT(&Parameter));
    VariantClear(&Parameter);
    SysFreeString(Exception.bstrSource);
    SysFreeString(Exception.bstrDescription);
    SysFreeString(Exception.bstrHelpFile);
}

static void
CheckParameterCreationSize(IDispatch *Command, BSTR Name, BSTR OversizedString)
{
    static const LONG Limits[] = {-MAXLONG - 1, MAXLONG};
    PWSTR Names[] = {L"CreateParameter", L"Size", L"Value"};
    DISPID Ids[ARRAY_SIZE(Names)];
    LONGLONG Oversized = (LONGLONG)MAXLONG + 1;
    VARIANT Args[5] = {0}, Sizes[5] = {0}, Parameter = {0};
    UINT i;
    HRESULT hr;

    V_VT(&Args[2]) = V_VT(&Args[3]) = VT_I4;
    V_I4(&Args[2]) = 1;
    V_I4(&Args[3]) = 3;
    V_VT(&Args[4]) = VT_BSTR;
    V_BSTR(&Args[4]) = Name;
    V_VT(&Sizes[0]) = V_VT(&Sizes[1]) = VT_I8;
    V_I8(&Sizes[0]) = Oversized;
    V_I8(&Sizes[1]) = -Oversized - 1;
    V_VT(&Sizes[2]) = VT_I8 | VT_BYREF;
    V_I8REF(&Sizes[2]) = &Oversized;
    V_VT(&Sizes[3]) = VT_R8;
    V_R8(&Sizes[3]) = (double)Oversized;
    V_VT(&Sizes[4]) = VT_BSTR;
    V_BSTR(&Sizes[4]) = OversizedString;

    for (i = 0; i < ARRAY_SIZE(Sizes); ++i)
    {
        Args[1] = Sizes[i];
        Invoke(Command, L"CreateParameter", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), &Parameter, DISP_E_OVERFLOW);
        ok(V_VT(&Parameter) == VT_EMPTY, "Oversized Size %u returned result type %u\n", i, V_VT(&Parameter));
        VariantClear(&Parameter);
    }

    for (i = 0; i < ARRAY_SIZE(Limits); ++i)
    {
        V_VT(&Args[1]) = VT_I8;
        V_I8(&Args[1]) = Limits[i];
        Invoke(Command, L"CreateParameter", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), &Parameter, S_OK);
        ok(V_VT(&Parameter) == VT_DISPATCH && V_DISPATCH(&Parameter),
           "Size %ld returned result type %u\n", Limits[i], V_VT(&Parameter));
        if (V_VT(&Parameter) == VT_DISPATCH && V_DISPATCH(&Parameter))
            CheckLong(V_DISPATCH(&Parameter), L"Size", Limits[i]);
        VariantClear(&Parameter);
    }

    V_I8(&Args[1]) = MAXLONG;
    V_VT(&Args[0]) = VT_I8;
    V_I8(&Args[0]) = Oversized;
    Invoke(Command, L"CreateParameter", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), &Parameter, DISP_E_OVERFLOW);
    ok(V_VT(&Parameter) == VT_DISPATCH && !V_DISPATCH(&Parameter),
       "Oversized Value returned result type %u\n", V_VT(&Parameter));
    VariantClear(&Parameter);
    Args[1] = Sizes[0];
    Invoke(Command, L"CreateParameter", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), &Parameter, DISP_E_OVERFLOW);
    ok(V_VT(&Parameter) == VT_EMPTY, "Oversized Size and Value returned result type %u\n", V_VT(&Parameter));
    VariantClear(&Parameter);
    VariantInit(&Args[0]);

    hr = IDispatch_GetIDsOfNames(Command, &IID_NULL, Names, ARRAY_SIZE(Names), LOCALE_USER_DEFAULT, Ids);
    ok(hr == S_OK, "CreateParameter argument lookup returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        CheckNamedParameterSize(Command, Ids[0], Ids[1], Args + 1, 1, 0);
        CheckNamedParameterSize(Command, Ids[0], Ids[2], Args, ARRAY_SIZE(Args), 1);
        Args[0] = Sizes[0];
        VariantInit(&Args[1]);
        CheckNamedParameterSize(Command, Ids[0], Ids[1], Args, ARRAY_SIZE(Args), 0);
    }

    Args[1] = Sizes[0];
    VariantInit(&Args[0]);
    V_VT(&Args[3]) = VT_BSTR;
    V_BSTR(&Args[3]) = SysAllocString(L"text");
    ok(V_BSTR(&Args[3]) != NULL, "Allocating the invalid Type argument failed\n");
    if (V_BSTR(&Args[3]))
    {
        Invoke(Command, L"CreateParameter", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), &Parameter, DISP_E_TYPEMISMATCH);
        ok(V_VT(&Parameter) == VT_EMPTY, "Invalid Type and oversized Size returned type %u\n", V_VT(&Parameter));
        VariantClear(&Parameter);
    }
    VariantClear(&Args[3]);
}

static void
TestParameterCreationSize(IDispatch *Command)
{
    BSTR Name = SysAllocString(L"Amount"), OversizedString = SysAllocString(L"2147483648");

    ok(Name && OversizedString, "Allocating CreateParameter arguments failed\n");
    if (Name && OversizedString)
        CheckParameterCreationSize(Command, Name, OversizedString);
    SysFreeString(OversizedString);
    SysFreeString(Name);
}

static void
TestParameterMetadata(IDispatch *Command)
{
    static const WCHAR Initial[] = {L'A', 0, L'B'};
    static const WCHAR Renamed[] = {L'C', 0, L'D'};
    static const LONG Sizes[] = {1, -1, -2, MAXLONG};
    VARIANT Args[5] = {0}, Parameter = {0}, Collection = {0}, Item = {0}, Arg = {0};
    IDispatch *Object;
    BSTR NullName = NULL;
    UINT i;

    V_VT(&Args[1]) = V_VT(&Args[2]) = V_VT(&Args[3]) = VT_I4;
    V_I4(&Args[1]) = -2;
    V_I4(&Args[2]) = 1;
    V_I4(&Args[3]) = 3;
    V_VT(&Args[4]) = VT_BSTR;
    V_BSTR(&Args[4]) = SysAllocStringLen(Initial, ARRAY_SIZE(Initial));
    ok(V_BSTR(&Args[4]) != NULL, "Allocating the parameter name failed\n");
    if (!V_BSTR(&Args[4])) return;
    Invoke(Command, L"CreateParameter", DISPATCH_METHOD, Args, ARRAY_SIZE(Args), &Parameter, S_OK);
    VariantClear(&Args[4]);
    ok(V_VT(&Parameter) == VT_DISPATCH && V_DISPATCH(&Parameter),
       "CreateParameter returned type %u\n", V_VT(&Parameter));
    if (V_VT(&Parameter) == VT_DISPATCH && V_DISPATCH(&Parameter))
    {
        Object = V_DISPATCH(&Parameter);
        CheckParameterName(Object, Initial, ARRAY_SIZE(Initial));
        V_VT(&Arg) = VT_BSTR;
        V_BSTR(&Arg) = NULL;
        Invoke(Object, L"Name", DISPATCH_PROPERTYPUT, &Arg, 1, NULL, S_OK);
        CheckParameterName(Object, NULL, 0);
        WriteChunkString(Object, L"Name", DISPATCH_PROPERTYPUT, L"", 0, S_OK);
        CheckParameterName(Object, L"", 0);
        V_VT(&Arg) = VT_BSTR | VT_BYREF;
        V_BSTRREF(&Arg) = &NullName;
        Invoke(Object, L"Name", DISPATCH_PROPERTYPUT, &Arg, 1, NULL, S_OK);
        CheckParameterName(Object, NULL, 0);
        WriteChunkString(Object, L"Name", DISPATCH_PROPERTYPUT, Renamed, ARRAY_SIZE(Renamed), S_OK);
        CheckParameterName(Object, Renamed, ARRAY_SIZE(Renamed));
        Invoke(Command, L"Parameters", DISPATCH_PROPERTYGET, NULL, 0, &Collection, S_OK);
        if (V_VT(&Collection) == VT_DISPATCH && V_DISPATCH(&Collection))
        {
            IDispatch *Items = V_DISPATCH(&Collection);

            Invoke(Items, L"Append", DISPATCH_METHOD, &Parameter, 1, NULL, S_OK);
            CheckNamedItem(Items, L"C", NULL);
            V_VT(&Arg) = VT_BSTR;
            V_BSTR(&Arg) = SysAllocStringLen(Renamed, ARRAY_SIZE(Renamed));
            ok(V_BSTR(&Arg) != NULL, "Allocating the lookup name failed\n");
            if (V_BSTR(&Arg))
            {
                Invoke(Items, L"Item", DISPATCH_PROPERTYGET, &Arg, 1, &Item, S_OK);
                ok(V_VT(&Item) == VT_DISPATCH && V_DISPATCH(&Item) == Object,
                   "Item returned type %u or a different parameter\n", V_VT(&Item));
                VariantClear(&Item);
            }
            VariantClear(&Arg);
        }
        VariantClear(&Collection);

        CheckLong(Object, L"Size", -2);
        for (i = 0; i < ARRAY_SIZE(Sizes); ++i)
        {
            SetLong(Object, L"Size", Sizes[i], S_OK);
            CheckLong(Object, L"Size", Sizes[i]);
        }
        V_VT(&Arg) = VT_I8;
        V_I8(&Arg) = 0x100000013LL;
        Invoke(Object, L"Size", DISPATCH_PROPERTYPUT, &Arg, 1, NULL, DISP_E_OVERFLOW);
        CheckLong(Object, L"Size", MAXLONG);
    }
    VariantClear(&Parameter);
}

static void
TestTypedCreation(IDispatch *Command)
{
    VARIANT parameter, source = {0};

    V_VT(&source) = VT_BSTR;
    V_BSTR(&source) = SysAllocString(L"123");
    ok(V_BSTR(&source) != NULL, "Allocating the parameter source failed\n");
    if (V_BSTR(&source))
    {
        CreateParameterValue(Command, L"Value", 1, 3, 0, source, &parameter, S_OK);
        if (V_VT(&parameter) == VT_DISPATCH && V_DISPATCH(&parameter))
            CheckTypedNumber(V_DISPATCH(&parameter), VT_I4, 123);
        VariantClear(&parameter);
        VariantClear(&source);
    }

    V_VT(&source) = VT_BSTR;
    V_BSTR(&source) = SysAllocString(L"text");
    ok(V_BSTR(&source) != NULL, "Allocating the parameter source failed\n");
    if (V_BSTR(&source))
    {
        CreateParameterValue(Command, L"Value", 1, 3, 0, source, &parameter, ADO_E_DATA_CONVERSION);
        ok(V_VT(&parameter) == VT_DISPATCH && !V_DISPATCH(&parameter),
           "Invalid value returned type %u or a parameter pointer\n", V_VT(&parameter));
        VariantClear(&parameter);
        CreateParameterValue(Command, L"Value", 1, 203, 2, source, &parameter, ADO_E_DATA_CONVERSION);
        ok(V_VT(&parameter) == VT_DISPATCH && !V_DISPATCH(&parameter),
           "Oversized value returned type %u or a parameter pointer\n", V_VT(&parameter));
        VariantClear(&parameter);
        VariantClear(&source);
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
        TestTextChunks(Command);
        TestBinaryChunks(Command);
        TestChunkArgumentShapes(Command);
        TestTypedNumbers(Command);
        TestTypedTextAndBytes(Command);
        TestTypedCreation(Command);
        TestParameterCreationSize(Command);
        TestParameterMetadata(Command);
        IDispatch_Release(Command);
    }
    TestEnumeration();
    CoUninitialize();
}
