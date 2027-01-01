/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Tests for the conversion of null objects
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winnls.h>
#include <ole2.h>
#include <oleauto.h>
#include <stdio.h>

static const PCSTR Expected[] =
{
    "9 to 0 flags 0: 00000000 0",
    "9 to 1 flags 0: 00000000 1",
    "9 to 2 flags 0: 80020005 0",
    "9 to 3 flags 0: 80020005 0",
    "9 to 4 flags 0: 80020005 0",
    "9 to 5 flags 0: 80020005 0",
    "9 to 6 flags 0: 80020005 0",
    "9 to 7 flags 0: 80020005 0",
    "9 to 8 flags 0: 80020005 0",
    "9 to 9 flags 0: 00000000 9",
    "9 to 10 flags 0: 80020005 0",
    "9 to 11 flags 0: 80020005 0",
    "9 to 12 flags 0: 80020005 0",
    "9 to 13 flags 0: 00000000 13",
    "9 to 14 flags 0: 80020005 0",
    "9 to 15 flags 0: 80020008 0",
    "9 to 16 flags 0: 80020005 0",
    "9 to 17 flags 0: 80020005 0",
    "9 to 18 flags 0: 80020005 0",
    "9 to 19 flags 0: 80020005 0",
    "9 to 20 flags 0: 80020005 0",
    "9 to 21 flags 0: 80020005 0",
    "9 to 22 flags 0: 80020005 0",
    "9 to 23 flags 0: 80020005 0",
    "9 to 0 flags 1: 00000000 0",
    "9 to 1 flags 1: 00000000 1",
    "9 to 2 flags 1: 80020005 0",
    "9 to 3 flags 1: 80020005 0",
    "9 to 4 flags 1: 80020005 0",
    "9 to 5 flags 1: 80020005 0",
    "9 to 6 flags 1: 80020005 0",
    "9 to 7 flags 1: 80020005 0",
    "9 to 8 flags 1: 80020005 0",
    "9 to 9 flags 1: 00000000 9",
    "9 to 10 flags 1: 80020005 0",
    "9 to 11 flags 1: 80020005 0",
    "9 to 12 flags 1: 80020005 0",
    "9 to 13 flags 1: 00000000 13",
    "9 to 14 flags 1: 80020005 0",
    "9 to 15 flags 1: 80020008 0",
    "9 to 16 flags 1: 80020005 0",
    "9 to 17 flags 1: 80020005 0",
    "9 to 18 flags 1: 80020005 0",
    "9 to 19 flags 1: 80020005 0",
    "9 to 20 flags 1: 80020005 0",
    "9 to 21 flags 1: 80020005 0",
    "9 to 22 flags 1: 80020005 0",
    "9 to 23 flags 1: 80020005 0",
    "9 to 0 flags 2: 00000000 0",
    "9 to 1 flags 2: 00000000 1",
    "9 to 2 flags 2: 80020005 0",
    "9 to 3 flags 2: 80020005 0",
    "9 to 4 flags 2: 80020005 0",
    "9 to 5 flags 2: 80020005 0",
    "9 to 6 flags 2: 80020005 0",
    "9 to 7 flags 2: 80020005 0",
    "9 to 8 flags 2: 80020005 0",
    "9 to 9 flags 2: 00000000 9",
    "9 to 10 flags 2: 80020005 0",
    "9 to 11 flags 2: 80020005 0",
    "9 to 12 flags 2: 80020005 0",
    "9 to 13 flags 2: 00000000 13",
    "9 to 14 flags 2: 80020005 0",
    "9 to 15 flags 2: 80020008 0",
    "9 to 16 flags 2: 80020005 0",
    "9 to 17 flags 2: 80020005 0",
    "9 to 18 flags 2: 80020005 0",
    "9 to 19 flags 2: 80020005 0",
    "9 to 20 flags 2: 80020005 0",
    "9 to 21 flags 2: 80020005 0",
    "9 to 22 flags 2: 80020005 0",
    "9 to 23 flags 2: 80020005 0",
    "9 by reference to 8: 80020005 0",
    "13 to 0 flags 0: 00000000 0",
    "13 to 1 flags 0: 00000000 1",
    "13 to 2 flags 0: 80020005 0",
    "13 to 3 flags 0: 80020005 0",
    "13 to 4 flags 0: 80020005 0",
    "13 to 5 flags 0: 80020005 0",
    "13 to 6 flags 0: 80020005 0",
    "13 to 7 flags 0: 80020005 0",
    "13 to 8 flags 0: 80020005 0",
    "13 to 9 flags 0: 00000000 9",
    "13 to 10 flags 0: 80020005 0",
    "13 to 11 flags 0: 80020005 0",
    "13 to 12 flags 0: 80020005 0",
    "13 to 13 flags 0: 00000000 13",
    "13 to 14 flags 0: 80020005 0",
    "13 to 15 flags 0: 80020008 0",
    "13 to 16 flags 0: 80020005 0",
    "13 to 17 flags 0: 80020005 0",
    "13 to 18 flags 0: 80020005 0",
    "13 to 19 flags 0: 80020005 0",
    "13 to 20 flags 0: 80020005 0",
    "13 to 21 flags 0: 80020005 0",
    "13 to 22 flags 0: 80020005 0",
    "13 to 23 flags 0: 80020005 0",
    "13 to 0 flags 1: 00000000 0",
    "13 to 1 flags 1: 00000000 1",
    "13 to 2 flags 1: 80020005 0",
    "13 to 3 flags 1: 80020005 0",
    "13 to 4 flags 1: 80020005 0",
    "13 to 5 flags 1: 80020005 0",
    "13 to 6 flags 1: 80020005 0",
    "13 to 7 flags 1: 80020005 0",
    "13 to 8 flags 1: 80020005 0",
    "13 to 9 flags 1: 00000000 9",
    "13 to 10 flags 1: 80020005 0",
    "13 to 11 flags 1: 80020005 0",
    "13 to 12 flags 1: 80020005 0",
    "13 to 13 flags 1: 00000000 13",
    "13 to 14 flags 1: 80020005 0",
    "13 to 15 flags 1: 80020008 0",
    "13 to 16 flags 1: 80020005 0",
    "13 to 17 flags 1: 80020005 0",
    "13 to 18 flags 1: 80020005 0",
    "13 to 19 flags 1: 80020005 0",
    "13 to 20 flags 1: 80020005 0",
    "13 to 21 flags 1: 80020005 0",
    "13 to 22 flags 1: 80020005 0",
    "13 to 23 flags 1: 80020005 0",
    "13 to 0 flags 2: 00000000 0",
    "13 to 1 flags 2: 00000000 1",
    "13 to 2 flags 2: 80020005 0",
    "13 to 3 flags 2: 80020005 0",
    "13 to 4 flags 2: 80020005 0",
    "13 to 5 flags 2: 80020005 0",
    "13 to 6 flags 2: 80020005 0",
    "13 to 7 flags 2: 80020005 0",
    "13 to 8 flags 2: 80020005 0",
    "13 to 9 flags 2: 00000000 9",
    "13 to 10 flags 2: 80020005 0",
    "13 to 11 flags 2: 80020005 0",
    "13 to 12 flags 2: 80020005 0",
    "13 to 13 flags 2: 00000000 13",
    "13 to 14 flags 2: 80020005 0",
    "13 to 15 flags 2: 80020008 0",
    "13 to 16 flags 2: 80020005 0",
    "13 to 17 flags 2: 80020005 0",
    "13 to 18 flags 2: 80020005 0",
    "13 to 19 flags 2: 80020005 0",
    "13 to 20 flags 2: 80020005 0",
    "13 to 21 flags 2: 80020005 0",
    "13 to 22 flags 2: 80020005 0",
    "13 to 23 flags 2: 80020005 0",
    "13 by reference to 8: 80020005 0",
    "VarI1FromDisp: 80020005",
    "VarI2FromDisp: 80020005",
    "VarI4FromDisp: 80020005",
    "VarI8FromDisp: 80020005",
    "VarUI1FromDisp: 80020005",
    "VarUI2FromDisp: 80020005",
    "VarUI4FromDisp: 80020005",
    "VarUI8FromDisp: 80020005",
    "VarR4FromDisp: 80020005",
    "VarR8FromDisp: 80020005",
    "VarDateFromDisp: 80020005",
    "VarBoolFromDisp: 80020005",
    "VarCyFromDisp: 80020005",
    "VarDecFromDisp: 80020005",
    "VarBstrFromDisp: 80020005",
    "object to 0 flags 0: 00000000 0 calls 0 references 1",
    "object to 1 flags 0: 00000000 1 calls 0 references 1",
    "object to 3 flags 0: 00000000 3 calls 1 references 1",
    "object to 8 flags 0: 00000000 8 calls 1 references 1",
    "object to 10 flags 0: 80020005 0 calls 0 references 1",
    "object to 12 flags 0: 80020005 0 calls 0 references 1",
    "object to 13 flags 0: 00000000 13 calls 0 references 2",
    "object to 0 flags 1: 00000000 0 calls 0 references 1",
    "object to 1 flags 1: 00000000 1 calls 0 references 1",
    "object to 3 flags 1: 80020005 0 calls 0 references 1",
    "object to 8 flags 1: 80020005 0 calls 0 references 1",
    "object to 10 flags 1: 80020005 0 calls 0 references 1",
    "object to 12 flags 1: 80020005 0 calls 0 references 1",
    "object to 13 flags 1: 00000000 13 calls 0 references 2",
};

static ULONG Line;

static void Check(PCSTR Format, ...)
{
    CHAR Text[256];
    va_list Args;

    va_start(Args, Format);
    _vsnprintf(Text, sizeof(Text) - 1, Format, Args);
    va_end(Args);
    Text[sizeof(Text) - 1] = 0;
    if (Line < _countof(Expected))
        ok(!strcmp(Text, Expected[Line]), "%lu: got '%s', expected '%s'\n", Line, Text, Expected[Line]);
    else
        ok(FALSE, "%lu: got '%s'\n", Line, Text);
    Line++;
}

static LONG References;
static ULONG Calls;

static HRESULT STDMETHODCALLTYPE Object_QueryInterface(IDispatch *This, REFIID Type, void **Object)
{
    if (!IsEqualGUID(Type, &IID_IUnknown) && !IsEqualGUID(Type, &IID_IDispatch))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }
    InterlockedIncrement(&References);
    *Object = This;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Object_AddRef(IDispatch *This)
{
    return InterlockedIncrement(&References);
}

static ULONG STDMETHODCALLTYPE Object_Release(IDispatch *This)
{
    return InterlockedDecrement(&References);
}

static HRESULT STDMETHODCALLTYPE Object_GetTypeInfoCount(IDispatch *This, UINT *Count)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Object_GetTypeInfo(IDispatch *This, UINT Index, LCID Locale, ITypeInfo **Info)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Object_GetIDsOfNames(IDispatch *This, REFIID Type, LPOLESTR *Names, UINT Count, LCID Locale, DISPID *Ids)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Object_Invoke(IDispatch *This, DISPID Id, REFIID Type, LCID Locale, WORD Flags,
                                               DISPPARAMS *Params, VARIANT *Value, EXCEPINFO *Exception, UINT *Argument)
{
    Calls++;
    V_VT(Value) = VT_I4;
    V_I4(Value) = 5;
    return S_OK;
}

static IDispatchVtbl ObjectVtbl =
{
    Object_QueryInterface, Object_AddRef, Object_Release, Object_GetTypeInfoCount, Object_GetTypeInfo, Object_GetIDsOfNames, Object_Invoke
};

static void TestObject(void)
{
    static const VARTYPE Types[] = { VT_EMPTY, VT_NULL, VT_I4, VT_BSTR, VT_ERROR, VT_VARIANT, VT_UNKNOWN };
    static const USHORT Flags[] = { 0, VARIANT_NOVALUEPROP };
    IDispatch Object = { &ObjectVtbl };
    VARIANT Source, Target;
    HRESULT Result;
    ULONG i, j;

    for (i = 0; i < _countof(Flags); i++)
    {
        for (j = 0; j < _countof(Types); j++)
        {
            References = 1;
            Calls = 0;
            V_VT(&Source) = VT_DISPATCH;
            V_DISPATCH(&Source) = &Object;
            VariantInit(&Target);
            Result = VariantChangeType(&Target, &Source, Flags[i], Types[j]);
            Check("object to %u flags %x: %08lx %u calls %lu references %ld", Types[j], Flags[i], Result, V_VT(&Target), Calls, References);
            VariantClear(&Target);
            ok(References == 1, "%ld references\n", References);
        }
    }
}

START_TEST(NullObject)
{
    static const VARTYPE Sources[] = { VT_DISPATCH, VT_UNKNOWN };
    static const USHORT Flags[] = { 0, VARIANT_NOVALUEPROP, VARIANT_ALPHABOOL };
    BYTE Buffer[32];
    VARIANT Source, Target;
    IDispatch *Null = NULL;
    HRESULT Result;
    ULONG i, j;
    VARTYPE Type;

    for (i = 0; i < _countof(Sources); i++)
    {
        for (j = 0; j < _countof(Flags); j++)
        {
            for (Type = VT_EMPTY; Type <= VT_UINT; Type++)
            {
                VariantInit(&Source);
                V_VT(&Source) = Sources[i];
                V_DISPATCH(&Source) = NULL;
                VariantInit(&Target);
                Result = VariantChangeType(&Target, &Source, Flags[j], Type);
                Check("%u to %u flags %x: %08lx %u", Sources[i], Type, Flags[j], Result, V_VT(&Target));
                VariantClear(&Target);
            }
        }
        VariantInit(&Source);
        V_VT(&Source) = Sources[i] | VT_BYREF;
        V_DISPATCHREF(&Source) = &Null;
        VariantInit(&Target);
        Result = VariantChangeType(&Target, &Source, 0, VT_BSTR);
        Check("%u by reference to 8: %08lx %u", Sources[i], Result, V_VT(&Target));
        VariantClear(&Target);
    }
#define TEST(Function) Check(#Function ": %08lx", Function(NULL, LOCALE_USER_DEFAULT, (void *)Buffer))
    TEST(VarI1FromDisp);
    TEST(VarI2FromDisp);
    TEST(VarI4FromDisp);
    TEST(VarI8FromDisp);
    TEST(VarUI1FromDisp);
    TEST(VarUI2FromDisp);
    TEST(VarUI4FromDisp);
    TEST(VarUI8FromDisp);
    TEST(VarR4FromDisp);
    TEST(VarR8FromDisp);
    TEST(VarDateFromDisp);
    TEST(VarBoolFromDisp);
    TEST(VarCyFromDisp);
    TEST(VarDecFromDisp);
    Check("VarBstrFromDisp: %08lx", VarBstrFromDisp(NULL, LOCALE_USER_DEFAULT, 0, (BSTR *)Buffer));
    TestObject();
    ok(Line == _countof(Expected), "%lu lines, %u expected\n", Line, (unsigned)_countof(Expected));
}
