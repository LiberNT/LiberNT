/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for PSCreateSimplePropertyChange and PSCreatePropertyChangeArray
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <propsys.h>
#include <propvarutil.h>

typedef HRESULT (WINAPI *CREATE_CHANGE)(PKA_FLAGS, const PROPERTYKEY *, const PROPVARIANT *, REFIID, void **);
typedef HRESULT (WINAPI *CREATE_ARRAY)(const PROPERTYKEY *, const PKA_FLAGS *, const PROPVARIANT *, UINT, REFIID,
                                       void **);

static CREATE_CHANGE pCreateChange;
static CREATE_ARRAY pCreateArray;
static const PROPERTYKEY Key1 = { { 0x11111111, 0, 0, { 0 } }, 2 };
static const PROPERTYKEY Key2 = { { 0x22222222, 0, 0, { 0 } }, 3 };
static const PROPERTYKEY Key3 = { { 0x33333333, 0, 0, { 0 } }, 4 };

static
BOOL
Matches(
    _In_ const PROPVARIANT *Value,
    _In_ VARTYPE Type,
    _In_ PCWSTR Strings,
    _In_reads_opt_(Count) const LONG *Ints,
    _In_ ULONG Count)
{
    ULONG Index;

    if (Value->vt != Type)
        return FALSE;
    switch (Type)
    {
    case VT_EMPTY:
        return TRUE;
    case VT_LPWSTR:
        return !wcscmp(Value->pwszVal, Strings);
    case VT_VECTOR | VT_LPWSTR:
        if (Value->calpwstr.cElems != Count)
            return FALSE;
        for (Index = 0; Index < Count; Strings += wcslen(Strings) + 1, Index++)
            if (wcscmp(Value->calpwstr.pElems[Index], Strings))
                return FALSE;
        return TRUE;
    case VT_VECTOR | VT_I4:
        return Value->cal.cElems == Count && !memcmp(Value->cal.pElems, Ints, Count * sizeof(LONG));
    default:
        return FALSE;
    }
}

static
VOID
CheckApply(
    _In_ PCSTR What,
    _In_ PKA_FLAGS Flags,
    _In_ const PROPVARIANT *Change,
    _In_ const PROPVARIANT *Input,
    _In_ HRESULT Expected,
    _In_ VARTYPE Type,
    _In_ PCWSTR Strings,
    _In_reads_opt_(Count) const LONG *Ints,
    _In_ ULONG Count)
{
    IPropertyChange *Object;
    PROPVARIANT Output;
    HRESULT hr;

    hr = pCreateChange(Flags, &Key1, Change, &IID_IPropertyChange, (void **)&Object);
    ok(hr == S_OK, "%s: create %lx\n", What, hr);
    if (FAILED(hr))
        return;
    PropVariantInit(&Output);
    hr = IPropertyChange_ApplyToPropVariant(Object, Input, &Output);
    ok(hr == Expected, "%s: %lx\n", What, hr);
    if (SUCCEEDED(hr))
    {
        ok(Matches(&Output, Type, Strings, Ints, Count), "%s: vt %x\n", What, Output.vt);
        PropVariantClear(&Output);
    }
    IPropertyChange_Release(Object);
}

static
VOID
CheckKeys(
    _In_ PCSTR What,
    _In_ IPropertyChangeArray *Array,
    _In_reads_(Count) const ULONG *Expected,
    _In_ UINT Count)
{
    IPropertyChange *Change;
    PROPERTYKEY Key;
    UINT Index, Actual = 0;

    ok(IPropertyChangeArray_GetCount(Array, &Actual) == S_OK && Actual == Count, "%s: %u changes\n", What, Actual);
    for (Index = 0; Index < Count && Index < Actual; Index++)
    {
        ok(IPropertyChangeArray_GetAt(Array, Index, &IID_IPropertyChange, (void **)&Change) == S_OK, "%s: %u\n", What,
           Index);
        IPropertyChange_GetPropertyKey(Change, &Key);
        ok(Key.fmtid.Data1 == Expected[Index], "%s: %u is %08lx\n", What, Index, Key.fmtid.Data1);
        IPropertyChange_Release(Change);
    }
}

static
VOID
TestChange(VOID)
{
    static const LONG Ones[] = { 1, 2, 1 }, Twos[] = { 2, 1 }, Five[] = { 5 }, OneFive[] = { 1, 5 };
    LPWSTR AB[2] = { (LPWSTR)L"a", (LPWSTR)L"b" }, C[1] = { (LPWSTR)L"c" };
    LONG IntValues[3] = { 1, 2, 1 };
    PROPVARIANT StrC, StrD, StrA, StrUpper, VecAB, VecC, Int1, Int5, VecInts, Empty;
    IPropertyChange *Change;
    IUnknown *Unknown;
    PROPERTYKEY Key;
    HRESULT hr;

    PropVariantInit(&StrC); StrC.vt = VT_LPWSTR; StrC.pwszVal = (LPWSTR)L"c";
    PropVariantInit(&StrD); StrD.vt = VT_LPWSTR; StrD.pwszVal = (LPWSTR)L"d";
    PropVariantInit(&StrA); StrA.vt = VT_LPWSTR; StrA.pwszVal = (LPWSTR)L"a";
    PropVariantInit(&StrUpper); StrUpper.vt = VT_LPWSTR; StrUpper.pwszVal = (LPWSTR)L"A";
    PropVariantInit(&VecAB); VecAB.vt = VT_VECTOR | VT_LPWSTR; VecAB.calpwstr.cElems = 2; VecAB.calpwstr.pElems = AB;
    PropVariantInit(&VecC); VecC.vt = VT_VECTOR | VT_LPWSTR; VecC.calpwstr.cElems = 1; VecC.calpwstr.pElems = C;
    PropVariantInit(&Int1); Int1.vt = VT_I4; Int1.lVal = 1;
    PropVariantInit(&Int5); Int5.vt = VT_I4; Int5.lVal = 5;
    PropVariantInit(&VecInts); VecInts.vt = VT_VECTOR | VT_I4; VecInts.cal.cElems = 3; VecInts.cal.pElems = IntValues;
    PropVariantInit(&Empty);

    hr = pCreateChange(PKA_SET, &Key1, &StrC, &IID_IPropertyChange, (void **)&Change);
    ok(hr == S_OK, "create: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IPropertyChange_GetPropertyKey(Change, &Key) == S_OK && IsEqualPropertyKey(Key, Key1), "key\n");
        ok(IPropertyChange_SetPropertyKey(Change, &Key2) == S_OK, "set key\n");
        ok(IPropertyChange_GetPropertyKey(Change, &Key) == S_OK && IsEqualPropertyKey(Key, Key2), "new key\n");
        hr = IPropertyChange_QueryInterface(Change, &IID_IObjectWithPropertyKey, (void **)&Unknown);
        ok(hr == S_OK, "IObjectWithPropertyKey: %lx\n", hr);
        if (SUCCEEDED(hr))
            IUnknown_Release(Unknown);
        hr = IPropertyChange_QueryInterface(Change, &IID_IPropertyChangeArray, (void **)&Unknown);
        ok(hr == E_NOINTERFACE, "IPropertyChangeArray: %lx\n", hr);
        ok(IPropertyChange_Release(Change) == 0, "references left\n");
    }
    Unknown = (IUnknown *)(ULONG_PTR)0x5555;
    hr = pCreateChange(PKA_SET, &Key1, &StrC, &IID_IPropertyChangeArray, (void **)&Unknown);
    ok(hr == E_NOINTERFACE && Unknown == NULL, "wrong interface: %lx %p\n", hr, Unknown);
    hr = pCreateChange((PKA_FLAGS)7, &Key1, &StrC, &IID_IPropertyChange, (void **)&Change);
    ok(hr == S_OK, "unknown flags: %lx\n", hr);
    if (SUCCEEDED(hr))
        IPropertyChange_Release(Change);

    CheckApply("set over a vector", PKA_SET, &StrC, &VecAB, S_OK, VT_LPWSTR, L"c", NULL, 0);
    CheckApply("set over nothing", PKA_SET, &StrC, &Empty, S_OK, VT_LPWSTR, L"c", NULL, 0);
    CheckApply("set a vector", PKA_SET, &VecAB, &StrC, S_OK, VT_VECTOR | VT_LPWSTR, L"a\0b", NULL, 2);
    CheckApply("append to a vector", PKA_APPEND, &StrC, &VecAB, S_OK, VT_VECTOR | VT_LPWSTR, L"a\0b\0c", NULL, 3);
    CheckApply("append a vector", PKA_APPEND, &VecC, &VecAB, STG_E_INVALIDPARAMETER, VT_EMPTY, NULL, NULL, 0);
    CheckApply("append to nothing", PKA_APPEND, &StrC, &Empty, S_OK, VT_VECTOR | VT_LPWSTR, L"c", NULL, 1);
    CheckApply("append the same string", PKA_APPEND, &StrC, &StrC, S_OK, VT_LPWSTR, L"c", NULL, 0);
    CheckApply("append to a string", PKA_APPEND, &StrD, &StrC, S_OK, VT_VECTOR | VT_LPWSTR, L"c\0d", NULL, 2);
    CheckApply("append another case", PKA_APPEND, &StrUpper, &VecAB, S_OK, VT_VECTOR | VT_LPWSTR, L"a\0b\0A", NULL, 3);
    CheckApply("append nothing", PKA_APPEND, &Empty, &VecAB, S_OK, VT_VECTOR | VT_LPWSTR, L"a\0b", NULL, 2);
    CheckApply("append another type", PKA_APPEND, &Int1, &VecAB, STG_E_INVALIDPARAMETER, VT_EMPTY, NULL, NULL, 0);
    CheckApply("append a present number", PKA_APPEND, &Int1, &VecInts, S_OK, VT_VECTOR | VT_I4, NULL, Ones, 3);
    CheckApply("append a number to nothing", PKA_APPEND, &Int5, &Empty, S_OK, VT_VECTOR | VT_I4, NULL, Five, 1);
    CheckApply("append a number to a number", PKA_APPEND, &Int5, &Int1, S_OK, VT_VECTOR | VT_I4, NULL, OneFive, 2);
    CheckApply("delete from a vector", PKA_DELETE, &StrA, &VecAB, S_OK, VT_VECTOR | VT_LPWSTR, L"b", NULL, 1);
    CheckApply("delete a missing string", PKA_DELETE, &StrC, &VecAB, S_OK, VT_VECTOR | VT_LPWSTR, L"a\0b", NULL, 2);
    CheckApply("delete another case", PKA_DELETE, &StrUpper, &VecAB, S_OK, VT_VECTOR | VT_LPWSTR, L"a\0b", NULL, 2);
    CheckApply("delete a vector", PKA_DELETE, &VecC, &VecAB, S_OK, VT_VECTOR | VT_LPWSTR, L"a\0b", NULL, 2);
    CheckApply("delete the string", PKA_DELETE, &StrA, &StrA, S_OK, VT_EMPTY, NULL, NULL, 0);
    CheckApply("delete another string", PKA_DELETE, &StrD, &StrC, S_OK, VT_LPWSTR, L"c", NULL, 0);
    CheckApply("delete from nothing", PKA_DELETE, &StrD, &Empty, S_OK, VT_EMPTY, NULL, NULL, 0);
    CheckApply("delete the first number", PKA_DELETE, &Int1, &VecInts, S_OK, VT_VECTOR | VT_I4, NULL, Twos, 2);
    CheckApply("unknown flags", (PKA_FLAGS)7, &StrD, &VecAB, E_INVALIDARG, VT_EMPTY, NULL, NULL, 0);
}

static
VOID
TestArray(VOID)
{
    static const ULONG Initial[] = { 0x11111111, 0x22222222 };
    static const ULONG AfterInserts[] = { 0x33333333, 0x11111111, 0x22222222, 0x33333333, 0x33333333 };
    static const ULONG AfterRemove[] = { 0x11111111, 0x22222222, 0x33333333, 0x33333333 };
    PROPERTYKEY Keys[2] = { Key1, Key2 };
    PKA_FLAGS Flags[2] = { PKA_SET, PKA_APPEND };
    PROPVARIANT Values[2];
    IPropertyChangeArray *Array;
    IPropertyChange *Change, *Got;
    IUnknown *Unknown;
    UINT Count;
    HRESULT hr;

    PropVariantInit(&Values[0]);
    Values[0].vt = VT_LPWSTR;
    Values[0].pwszVal = (LPWSTR)L"c";
    PropVariantInit(&Values[1]);
    Values[1].vt = VT_I4;
    Values[1].lVal = 1;

    hr = pCreateArray(Keys, Flags, Values, 2, &IID_IPropertyChangeArray, (void **)&Array);
    ok(hr == S_OK, "create: %lx\n", hr);
    if (FAILED(hr))
        return;
    CheckKeys("created", Array, Initial, 2);
    Got = (IPropertyChange *)(ULONG_PTR)0x5555;
    hr = IPropertyChangeArray_GetAt(Array, 2, &IID_IPropertyChange, (void **)&Got);
    ok(hr == E_FAIL && Got == NULL, "past the end: %lx %p\n", hr, Got);
    ok(IPropertyChangeArray_IsKeyInArray(Array, &Key2) == S_OK, "key 2 missing\n");
    ok(IPropertyChangeArray_IsKeyInArray(Array, &Key3) == S_FALSE, "key 3 present\n");

    pCreateChange(PKA_SET, &Key3, &Values[1], &IID_IPropertyChange, (void **)&Change);
    ok(IPropertyChangeArray_InsertAt(Array, 0, Change) == S_OK, "insert at the start\n");
    ok(IPropertyChangeArray_GetAt(Array, 0, &IID_IPropertyChange, (void **)&Got) == S_OK && Got == Change,
       "inserted change %p\n", Got);
    IPropertyChange_Release(Got);
    ok(IPropertyChangeArray_InsertAt(Array, 10, Change) == S_OK, "insert past the end\n");
    ok(IPropertyChangeArray_Append(Array, Change) == S_OK, "append\n");
    IPropertyChange_Release(Change);
    CheckKeys("inserted", Array, AfterInserts, 5);

    pCreateChange(PKA_DELETE, &Key1, &Values[1], &IID_IPropertyChange, (void **)&Change);
    ok(IPropertyChangeArray_AppendOrReplace(Array, Change) == S_OK, "replace key 1\n");
    ok(IPropertyChangeArray_GetAt(Array, 1, &IID_IPropertyChange, (void **)&Got) == S_OK && Got == Change,
       "replaced change %p\n", Got);
    IPropertyChange_Release(Got);
    IPropertyChange_Release(Change);
    pCreateChange(PKA_SET, &Key3, &Values[0], &IID_IPropertyChange, (void **)&Change);
    ok(IPropertyChangeArray_AppendOrReplace(Array, Change) == S_OK, "replace key 3\n");
    ok(IPropertyChangeArray_GetAt(Array, 0, &IID_IPropertyChange, (void **)&Got) == S_OK && Got == Change,
       "first key 3 change %p\n", Got);
    IPropertyChange_Release(Got);
    ok(IPropertyChangeArray_GetAt(Array, 3, &IID_IPropertyChange, (void **)&Got) == S_OK && Got != Change,
       "second key 3 change replaced\n");
    IPropertyChange_Release(Got);
    IPropertyChange_Release(Change);
    CheckKeys("replaced", Array, AfterInserts, 5);

    ok(IPropertyChangeArray_RemoveAt(Array, 0) == S_OK, "remove\n");
    ok(IPropertyChangeArray_RemoveAt(Array, 10) == E_FAIL, "remove past the end\n");
    CheckKeys("removed", Array, AfterRemove, 4);
    hr = IPropertyChangeArray_QueryInterface(Array, &IID_IPropertyChange, (void **)&Unknown);
    ok(hr == E_NOINTERFACE, "IPropertyChange: %lx\n", hr);
    ok(IPropertyChangeArray_Release(Array) == 0, "references left\n");

    hr = pCreateArray(NULL, NULL, NULL, 0, &IID_IPropertyChangeArray, (void **)&Array);
    ok(hr == S_OK, "empty: %lx\n", hr);
    if (SUCCEEDED(hr))
    {
        ok(IPropertyChangeArray_GetCount(Array, &Count) == S_OK && Count == 0, "empty: %u\n", Count);
        IPropertyChangeArray_Release(Array);
    }
    ok(pCreateArray(Keys, NULL, Values, 2, &IID_IPropertyChangeArray, (void **)&Array) == E_INVALIDARG, "no flags\n");
    ok(pCreateArray(Keys, Flags, NULL, 2, &IID_IPropertyChangeArray, (void **)&Array) == E_INVALIDARG, "no values\n");
    ok(pCreateArray(NULL, Flags, Values, 2, &IID_IPropertyChangeArray, (void **)&Array) == E_INVALIDARG, "no keys\n");
}

START_TEST(PropertyChange)
{
    HMODULE Propsys = LoadLibraryW(L"propsys.dll");

    pCreateChange = (CREATE_CHANGE)GetProcAddress(Propsys, "PSCreateSimplePropertyChange");
    pCreateArray = (CREATE_ARRAY)GetProcAddress(Propsys, "PSCreatePropertyChangeArray");
    ok(pCreateChange && pCreateArray, "missing exports\n");
    if (!pCreateChange || !pCreateArray)
        return;
    CoInitialize(NULL);
    TestChange();
    TestArray();
    CoUninitialize();
}
