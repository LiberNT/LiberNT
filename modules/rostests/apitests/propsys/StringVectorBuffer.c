/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for PropVariantToStringVector(Alloc) and VariantToBuffer
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <objbase.h>
#include <propvarutil.h>

typedef HRESULT (WINAPI *TO_VECTOR_ALLOC)(REFPROPVARIANT, PWSTR **, ULONG *);
typedef HRESULT (WINAPI *TO_VECTOR)(REFPROPVARIANT, PWSTR *, ULONG, ULONG *);
typedef HRESULT (WINAPI *TO_BUFFER)(const VARIANT *, void *, UINT);

static TO_VECTOR_ALLOC pToVectorAlloc;
static TO_VECTOR pToVector;
static TO_BUFFER pToBuffer;

static
VOID
CheckVector(
    _In_ PCSTR What,
    _In_ PROPVARIANT *Value,
    _In_ HRESULT AllocResult,
    _In_ HRESULT FixedResult,
    _In_ ULONG Count,
    _In_reads_opt_(Count) PCWSTR *Expected)
{
    PWSTR *Array = (PWSTR *)(ULONG_PTR)0x5555, Fixed[3] = { (PWSTR)1, (PWSTR)1, (PWSTR)1 };
    ULONG Elems = 0x5555, Index;
    HRESULT hr;

    hr = pToVectorAlloc(Value, &Array, &Elems);
    ok(hr == AllocResult, "%s: alloc %lx\n", What, hr);
    if (SUCCEEDED(hr))
    {
        ok(Array != NULL && Elems == Count, "%s: alloc %p %lu\n", What, Array, Elems);
        for (Index = 0; Array && Index < Elems && Index < Count; Index++)
        {
            ok(!wcscmp(Array[Index], Expected[Index]), "%s: alloc %lu [%ls]\n", What, Index, Array[Index]);
            CoTaskMemFree(Array[Index]);
        }
        CoTaskMemFree(Array);
    }
    else
    {
        ok(Array == NULL && Elems == 0, "%s: alloc %p %lu\n", What, Array, Elems);
    }

    Elems = 0x5555;
    hr = pToVector(Value, Fixed, RTL_NUMBER_OF(Fixed), &Elems);
    ok(hr == FixedResult, "%s: fixed %lx\n", What, hr);
    ok(Elems == (SUCCEEDED(hr) ? Count : 0), "%s: fixed %lu\n", What, Elems);
    for (Index = 0; Index < RTL_NUMBER_OF(Fixed); Index++)
    {
        if (SUCCEEDED(hr) && Index < Count)
        {
            ok(Fixed[Index] && !wcscmp(Fixed[Index], Expected[Index]), "%s: fixed %lu\n", What, Index);
            CoTaskMemFree(Fixed[Index]);
        }
        else
        {
            ok(Fixed[Index] == NULL, "%s: fixed slot %lu %p\n", What, Index, Fixed[Index]);
        }
    }
}

static
VOID
CheckBuffer(
    _In_ PCSTR What,
    _In_ VARIANT *Value,
    _In_ UINT Size,
    _In_ HRESULT Expected,
    _In_ ULONG Copied)
{
    BYTE Buffer[8];
    ULONG Index;
    HRESULT hr;

    memset(Buffer, 0xcc, sizeof(Buffer));
    hr = pToBuffer(Value, Buffer, Size);
    ok(hr == Expected, "%s, %u bytes: %lx\n", What, Size, hr);
    for (Index = 0; Index < sizeof(Buffer); Index++)
        ok(Buffer[Index] == (Index < Copied ? Index + 1 : 0xcc), "%s, %u bytes: byte %lu %02x\n", What, Size, Index,
           Buffer[Index]);
}

START_TEST(StringVectorBuffer)
{
    static PCWSTR Pair[] = { L"a", L"bc" }, Three[] = { L"1", L"2", L"3" }, Four[] = { L"1", L"2", L"3", L"4" };
    static PCWSTR X[] = { L"x" }, Bstrs[] = { L"b1", L"b2" }, Bs[] = { L"bs" };
    HMODULE Propsys = LoadLibraryW(L"propsys.dll");
    LONG Ints[2] = { 1, -2 };
    LPSTR AnsiStrings[2] = { "x", "yz" };
    BSTR BstrValues[2];
    PROPVARIANT Value;
    SAFEARRAYBOUND Bound = { 4, 0 }, Bounds[2] = { { 2, 0 }, { 2, 0 } }, Shifted = { 4, 1 };
    SAFEARRAY *Array;
    VARIANT Var;
    BYTE *Data;

    pToVectorAlloc = (TO_VECTOR_ALLOC)GetProcAddress(Propsys, "PropVariantToStringVectorAlloc");
    pToVector = (TO_VECTOR)GetProcAddress(Propsys, "PropVariantToStringVector");
    pToBuffer = (TO_BUFFER)GetProcAddress(Propsys, "VariantToBuffer");
    ok(pToVectorAlloc && pToVector && pToBuffer, "missing exports\n");
    if (!pToVectorAlloc || !pToVector || !pToBuffer)
        return;
    CoInitialize(NULL);

    PropVariantInit(&Value);
    Value.vt = VT_VECTOR | VT_LPWSTR;
    Value.calpwstr.cElems = 2;
    Value.calpwstr.pElems = (LPWSTR *)Pair;
    CheckVector("string vector", &Value, S_OK, S_OK, 2, Pair);
    Value.calpwstr.cElems = 0;
    CheckVector("empty vector", &Value, S_OK, S_OK, 0, NULL);
    Value.calpwstr.cElems = 3;
    Value.calpwstr.pElems = (LPWSTR *)Three;
    CheckVector("three strings", &Value, S_OK, S_OK, 3, Three);
    Value.calpwstr.cElems = 4;
    Value.calpwstr.pElems = (LPWSTR *)Four;
    CheckVector("four strings", &Value, S_OK, TYPE_E_BUFFERTOOSMALL, 4, Four);
    PropVariantInit(&Value);
    Value.vt = VT_LPWSTR;
    Value.pwszVal = (LPWSTR)L"x";
    CheckVector("string", &Value, S_OK, E_INVALIDARG, 1, X);
    PropVariantInit(&Value);
    Value.vt = VT_BSTR;
    Value.bstrVal = SysAllocString(L"bs");
    CheckVector("BSTR", &Value, S_OK, E_INVALIDARG, 1, Bs);
    SysFreeString(Value.bstrVal);
    BstrValues[0] = SysAllocString(L"b1");
    BstrValues[1] = SysAllocString(L"b2");
    PropVariantInit(&Value);
    Value.vt = VT_VECTOR | VT_BSTR;
    Value.cabstr.cElems = 2;
    Value.cabstr.pElems = BstrValues;
    CheckVector("BSTR vector", &Value, S_OK, S_OK, 2, Bstrs);
    SysFreeString(BstrValues[0]);
    SysFreeString(BstrValues[1]);
    PropVariantInit(&Value);
    Value.vt = VT_LPSTR;
    Value.pszVal = (LPSTR)"an";
    CheckVector("ANSI string", &Value, E_INVALIDARG, E_INVALIDARG, 0, NULL);
    PropVariantInit(&Value);
    Value.vt = VT_VECTOR | VT_LPSTR;
    Value.calpstr.cElems = 2;
    Value.calpstr.pElems = AnsiStrings;
    CheckVector("ANSI vector", &Value, E_INVALIDARG, E_INVALIDARG, 0, NULL);
    PropVariantInit(&Value);
    CheckVector("empty", &Value, E_INVALIDARG, E_INVALIDARG, 0, NULL);
    Value.vt = VT_NULL;
    CheckVector("null", &Value, E_INVALIDARG, E_INVALIDARG, 0, NULL);
    Value.vt = VT_I4;
    Value.lVal = 5;
    CheckVector("integer", &Value, E_INVALIDARG, E_INVALIDARG, 0, NULL);
    PropVariantInit(&Value);
    Value.vt = VT_VECTOR | VT_I4;
    Value.cal.cElems = 2;
    Value.cal.pElems = Ints;
    CheckVector("integer vector", &Value, E_INVALIDARG, E_INVALIDARG, 0, NULL);
    PropVariantInit(&Value);
    Value.vt = VT_BOOL;
    Value.boolVal = VARIANT_TRUE;
    CheckVector("boolean", &Value, E_INVALIDARG, E_INVALIDARG, 0, NULL);

    Array = SafeArrayCreate(VT_UI1, 1, &Bound);
    SafeArrayAccessData(Array, (void **)&Data);
    Data[0] = 1;
    Data[1] = 2;
    Data[2] = 3;
    Data[3] = 4;
    SafeArrayUnaccessData(Array);
    VariantInit(&Var);
    V_VT(&Var) = VT_ARRAY | VT_UI1;
    V_ARRAY(&Var) = Array;
    CheckBuffer("bytes", &Var, 4, S_OK, 4);
    CheckBuffer("bytes", &Var, 3, S_OK, 3);
    CheckBuffer("bytes", &Var, 5, E_FAIL, 0);
    CheckBuffer("bytes", &Var, 0, S_OK, 0);
    V_VT(&Var) = VT_ARRAY | VT_UI1 | VT_BYREF;
    V_ARRAYREF(&Var) = &Array;
    CheckBuffer("bytes by reference", &Var, 4, E_INVALIDARG, 0);
    SafeArrayDestroy(Array);

    Array = SafeArrayCreate(VT_I1, 1, &Bound);
    V_VT(&Var) = VT_ARRAY | VT_I1;
    V_ARRAY(&Var) = Array;
    CheckBuffer("signed bytes", &Var, 4, E_INVALIDARG, 0);
    SafeArrayDestroy(Array);
    Array = SafeArrayCreate(VT_UI1, 2, Bounds);
    V_VT(&Var) = VT_ARRAY | VT_UI1;
    V_ARRAY(&Var) = Array;
    CheckBuffer("two dimensions", &Var, 4, TYPE_E_TYPEMISMATCH, 0);
    SafeArrayDestroy(Array);
    Array = SafeArrayCreate(VT_UI1, 1, &Shifted);
    SafeArrayAccessData(Array, (void **)&Data);
    memcpy(Data, "\x01\x02\x03\x04", 4);
    SafeArrayUnaccessData(Array);
    V_ARRAY(&Var) = Array;
    CheckBuffer("lower bound 1", &Var, 4, S_OK, 4);
    SafeArrayDestroy(Array);
    VariantInit(&Var);
    V_VT(&Var) = VT_I4;
    V_I4(&Var) = 0x01020304;
    CheckBuffer("integer", &Var, 4, E_INVALIDARG, 0);
    VariantInit(&Var);
    CheckBuffer("empty", &Var, 4, E_INVALIDARG, 0);
    CoUninitialize();
}
