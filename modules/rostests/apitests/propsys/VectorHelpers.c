/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for the PROPVARIANT vector and VARIANT array helpers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdio.h>
#include <objbase.h>
#include <oleauto.h>
#include <shlobj.h>
#include <shtypes.h>
#include <propvarutil.h>

/* Each line is what Windows 11 produced for the same calls and formatting */
static const char *const Golden[] =
{
    "PV i4vec empty 80070057 n 0 77 77 77 77",
    "PV i4alloc empty 80070057 n 0 null 0",
    "PV i4small empty 80070057 n 0",
    "PV i2vec empty 80070057 n 0 77 77",
    "PV boolvec empty 80070057 n 0 77 77",
    "PV dblvec empty 80070057 n 0 77 77",
    "PV ftvec empty 80070057 n 0 77777777.77777777",
    "PV u8vec empty 80070057 n 0 77",
    "PV i4vec veci4 0 n 3 1 -2 3 77",
    "PV i4alloc veci4 0 n 3 set 1",
    "PV i4small veci4 80028016 n 0",
    "PV i2vec veci4 80070057 n 0 77 77",
    "PV boolvec veci4 80070057 n 0 77 77",
    "PV dblvec veci4 80070057 n 0 77 77",
    "PV ftvec veci4 80070057 n 0 77777777.77777777",
    "PV u8vec veci4 80070057 n 0 77",
    "PV i4vec i4 80070057 n 0 77 77 77 77",
    "PV i4alloc i4 80070057 n 0 null 0",
    "PV i4small i4 80070057 n 0",
    "PV i2vec i4 80070057 n 0 77 77",
    "PV boolvec i4 80070057 n 0 77 77",
    "PV dblvec i4 80070057 n 0 77 77",
    "PV ftvec i4 80070057 n 0 77777777.77777777",
    "PV u8vec i4 80070057 n 0 77",
    "PV i4vec veci2 80070057 n 0 77 77 77 77",
    "PV i4alloc veci2 80070057 n 0 null 0",
    "PV i4small veci2 80070057 n 0",
    "PV i2vec veci2 0 n 2 7 -8",
    "PV boolvec veci2 80070057 n 0 77 77",
    "PV dblvec veci2 80070057 n 0 77 77",
    "PV ftvec veci2 80070057 n 0 77777777.77777777",
    "PV u8vec veci2 80070057 n 0 77",
    "PV i4vec veclpwstr 80070057 n 0 77 77 77 77",
    "PV i4alloc veclpwstr 80070057 n 0 null 0",
    "PV i4small veclpwstr 80070057 n 0",
    "PV i2vec veclpwstr 80070057 n 0 77 77",
    "PV boolvec veclpwstr 80070057 n 0 77 77",
    "PV dblvec veclpwstr 80070057 n 0 77 77",
    "PV ftvec veclpwstr 80070057 n 0 77777777.77777777",
    "PV u8vec veclpwstr 80070057 n 0 77",
    "PV i4vec vecbool 80070057 n 0 77 77 77 77",
    "PV i4alloc vecbool 80070057 n 0 null 0",
    "PV i4small vecbool 80070057 n 0",
    "PV i2vec vecbool 80070057 n 0 77 77",
    "PV boolvec vecbool 0 n 2 1 0",
    "PV dblvec vecbool 80070057 n 0 77 77",
    "PV ftvec vecbool 80070057 n 0 77777777.77777777",
    "PV u8vec vecbool 80070057 n 0 77",
    "PV i4vec vecr8 80070057 n 0 77 77 77 77",
    "PV i4alloc vecr8 80070057 n 0 null 0",
    "PV i4small vecr8 80070057 n 0",
    "PV i2vec vecr8 80070057 n 0 77 77",
    "PV boolvec vecr8 80070057 n 0 77 77",
    "PV dblvec vecr8 0 n 2 1.5 -2.25",
    "PV ftvec vecr8 80070057 n 0 77777777.77777777",
    "PV u8vec vecr8 80070057 n 0 77",
    "PV i4vec vecft 80070057 n 0 77 77 77 77",
    "PV i4alloc vecft 80070057 n 0 null 0",
    "PV i4small vecft 80070057 n 0",
    "PV i2vec vecft 80070057 n 0 77 77",
    "PV boolvec vecft 80070057 n 0 77 77",
    "PV dblvec vecft 80070057 n 0 77 77",
    "PV ftvec vecft 0 n 2 2.1",
    "PV u8vec vecft 80070057 n 0 77",
    "PV i4vec lpwstr 80070057 n 0 77 77 77 77",
    "PV i4alloc lpwstr 80070057 n 0 null 0",
    "PV i4small lpwstr 80070057 n 0",
    "PV i2vec lpwstr 80070057 n 0 77 77",
    "PV boolvec lpwstr 80070057 n 0 77 77",
    "PV dblvec lpwstr 80070057 n 0 77 77",
    "PV ftvec lpwstr 80070057 n 0 77777777.77777777",
    "PV u8vec lpwstr 80070057 n 0 77",
    "IV bool 0 vt 100b n 3 -1",
    "IV double 0 vt 1005 n 2 0.5",
    "IV filetime 0 vt 1040 n 1 9",
    "IV i2 0 vt 1002 n 2 -1",
    "IV i4 0 vt 1003 n 2 -3",
    "IV i8 0 vt 1014 n 1 -5",
    "IV u2 0 vt 1012 n 1 6",
    "IV u4 0 vt 1013 n 2 7",
    "IV u8 0 vt 1015 n 1 9",
    "IV i4 zero 0 vt 1003 n 0 0",
    "IV i4 null zero 0 vt 1003 n 0 0",
    "IV bool values -1 0 -1",
    "IV filetime value 8.9",
    "VA count empty 0",
    "VA i4arr empty 80070057 n 0 77 77 77",
    "VA i4alloc empty 80070057 n 0 null",
    "VA i4small empty 80070057 n 0",
    "VA boolarr empty 80070057 n 0 77 77",
    "VA strarr empty 80070057 n 0 [-] [-]",
    "VA stralloc empty 80070057 n 0",
    "VA elem empty 0 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA elem empty 1 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA elem empty 2 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA count arri4 3",
    "VA i4arr arri4 0 n 3 10 20 30",
    "VA i4alloc arri4 0 n 3 set",
    "VA i4small arri4 80028016 n 0",
    "VA boolarr arri4 80070057 n 0 77 77",
    "VA strarr arri4 80070057 n 0 [-] [-]",
    "VA stralloc arri4 80070057 n 0",
    "VA elem arri4 0 i4 0 10 b 80070057 77 s 80070057 [-]",
    "VA elem arri4 1 i4 0 20 b 80070057 77 s 80070057 [-]",
    "VA elem arri4 2 i4 0 30 b 80070057 77 s 80070057 [-]",
    "VA count i4 1",
    "VA i4arr i4 80070057 n 0 77 77 77",
    "VA i4alloc i4 80070057 n 0 null",
    "VA i4small i4 80070057 n 0",
    "VA boolarr i4 80070057 n 0 77 77",
    "VA strarr i4 80070057 n 0 [-] [-]",
    "VA stralloc i4 80070057 n 0",
    "VA elem i4 0 i4 0 4 b 80070057 77 s 80070057 [-]",
    "VA elem i4 1 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA elem i4 2 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA count arrbstr 2",
    "VA i4arr arrbstr 80070057 n 0 77 77 77",
    "VA i4alloc arrbstr 80070057 n 0 null",
    "VA i4small arrbstr 80070057 n 0",
    "VA boolarr arrbstr 80070057 n 0 77 77",
    "VA strarr arrbstr 0 n 2 [21] [b]",
    "VA stralloc arrbstr 0 n 2",
    "VA elem arrbstr 0 i4 80070057 0 b 80070057 77 s 0 [21]",
    "VA elem arrbstr 1 i4 80070057 0 b 80070057 77 s 0 [b]",
    "VA elem arrbstr 2 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA count arrbool 2",
    "VA i4arr arrbool 80070057 n 0 77 77 77",
    "VA i4alloc arrbool 80070057 n 0 null",
    "VA i4small arrbool 80070057 n 0",
    "VA boolarr arrbool 0 n 2 1 0",
    "VA strarr arrbool 80070057 n 0 [-] [-]",
    "VA stralloc arrbool 80070057 n 0",
    "VA elem arrbool 0 i4 80070057 0 b 0 1 s 80070057 [-]",
    "VA elem arrbool 1 i4 80070057 0 b 0 0 s 80070057 [-]",
    "VA elem arrbool 2 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA count arri4byref 0",
    "VA i4arr arri4byref 80070057 n 0 77 77 77",
    "VA i4alloc arri4byref 80070057 n 0 null",
    "VA i4small arri4byref 80070057 n 0",
    "VA boolarr arri4byref 80070057 n 0 77 77",
    "VA strarr arri4byref 80070057 n 0 [-] [-]",
    "VA stralloc arri4byref 80070057 n 0",
    "VA elem arri4byref 0 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA elem arri4byref 1 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA elem arri4byref 2 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA count null 0",
    "VA i4arr null 80070057 n 0 77 77 77",
    "VA i4alloc null 80070057 n 0 null",
    "VA i4small null 80070057 n 0",
    "VA boolarr null 80070057 n 0 77 77",
    "VA strarr null 80070057 n 0 [-] [-]",
    "VA stralloc null 80070057 n 0",
    "VA elem null 0 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA elem null 1 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "VA elem null 2 i4 80070057 0 b 80070057 77 s 80070057 [-]",
    "CV filetime utc 0 1d00000.110fea00",
    "CV filetime i4 80070057 77777777.77777777",
    "CV dos 0 456e 5d4e",
    "CV dos empty 80070057 0 0",
    "CV stralloc i4 0 [-9]",
    "CV stralloc empty 0 []",
    "CV strret 0 type 0 [ret]",
    "CV strret i4 0 type 0 [3]",
    "CV vstrret 0 type 0 [vret]",
    "CV fromstrret cstr 0 vt 1f [cstr]",
    "CV fromstrret wstr 0 vt 1f [wstr]",
    "CV vfromstrret 0 vt 8 [vcstr]",
    "CV resource missing 0 vt 1f",
    "CV resource 0 vt 1f same 1",
    "CL propvariants 0 0",
    "CL variants 0 0",
};

static ULONG GoldenIndex;

static VOID Check(PCSTR Format, ...)
{
    char Line[1024];
    va_list Args;

    va_start(Args, Format);
    vsnprintf(Line, sizeof(Line), Format, Args);
    va_end(Args);
    ok(GoldenIndex < ARRAYSIZE(Golden) && !strcmp(Line, Golden[GoldenIndex]), "line %lu: %s\n", GoldenIndex, Line);
    GoldenIndex++;
}

#define NPV 9
static PROPVARIANT Pv[NPV];
static const char *PvNames[NPV] = { "empty", "veci4", "i4", "veci2", "veclpwstr", "vecbool", "vecr8", "vecft", "lpwstr" };

static VOID MakeValues(VOID)
{
    static LONG I4[3] = { 1, -2, 3 };
    static SHORT I2[2] = { 7, -8 };
    static LPWSTR Strings[2] = { (LPWSTR)L"11", (LPWSTR)L"x" };
    static VARIANT_BOOL Bools[2] = { VARIANT_TRUE, VARIANT_FALSE };
    static double R8[2] = { 1.5, -2.25 };
    static FILETIME Ft[2] = { { 1, 2 }, { 3, 4 } };
    int i;

    for (i = 0; i < NPV; i++)
        PropVariantInit(&Pv[i]);
    Pv[1].vt = VT_VECTOR | VT_I4; Pv[1].cal.cElems = 3; Pv[1].cal.pElems = I4;
    Pv[2].vt = VT_I4; Pv[2].lVal = 5;
    Pv[3].vt = VT_VECTOR | VT_I2; Pv[3].cai.cElems = 2; Pv[3].cai.pElems = I2;
    Pv[4].vt = VT_VECTOR | VT_LPWSTR; Pv[4].calpwstr.cElems = 2; Pv[4].calpwstr.pElems = Strings;
    Pv[5].vt = VT_VECTOR | VT_BOOL; Pv[5].cabool.cElems = 2; Pv[5].cabool.pElems = Bools;
    Pv[6].vt = VT_VECTOR | VT_R8; Pv[6].cadbl.cElems = 2; Pv[6].cadbl.pElems = R8;
    Pv[7].vt = VT_VECTOR | VT_FILETIME; Pv[7].cafiletime.cElems = 2; Pv[7].cafiletime.pElems = Ft;
    Pv[8].vt = VT_LPWSTR; Pv[8].pwszVal = (LPWSTR)L"12";
}

static VOID TestPropVariantVectors(VOID)
{
    int i;

    for (i = 0; i < NPV; i++)
    {
        LONG I4[4] = { 77, 77, 77, 77 }, *I4Alloc = NULL;
        SHORT I2[4] = { 77, 77, 77, 77 };
        BOOL B[4] = { 77, 77, 77, 77 };
        double D[4] = { 77, 77, 77, 77 };
        FILETIME F[4];
        ULONGLONG U8[4] = { 77, 77, 77, 77 };
        ULONG Count = 77, AllocCount = 77, Small = 77;
        HRESULT h1, h2, h3, h4, h5, h6, h7, h8;

        memset(F, 0x77, sizeof(F));
        h1 = PropVariantToInt32Vector(&Pv[i], I4, 4, &Count);
        Check("PV i4vec %s %lx n %lu %ld %ld %ld %ld", PvNames[i], h1, Count, I4[0], I4[1], I4[2], I4[3]);
        h2 = PropVariantToInt32VectorAlloc(&Pv[i], &I4Alloc, &AllocCount);
        Check("PV i4alloc %s %lx n %lu %s %ld", PvNames[i], h2, AllocCount, I4Alloc ? "set" : "null",
              I4Alloc && AllocCount ? I4Alloc[0] : 0);
        CoTaskMemFree(I4Alloc);
        h3 = PropVariantToInt32Vector(&Pv[i], I4, 1, &Small);
        Check("PV i4small %s %lx n %lu", PvNames[i], h3, Small);
        Count = 77;
        h4 = PropVariantToInt16Vector(&Pv[i], I2, 4, &Count);
        Check("PV i2vec %s %lx n %lu %d %d", PvNames[i], h4, Count, I2[0], I2[1]);
        Count = 77;
        h5 = PropVariantToBooleanVector(&Pv[i], B, 4, &Count);
        Check("PV boolvec %s %lx n %lu %d %d", PvNames[i], h5, Count, B[0], B[1]);
        Count = 77;
        h6 = PropVariantToDoubleVector(&Pv[i], D, 4, &Count);
        Check("PV dblvec %s %lx n %lu %g %g", PvNames[i], h6, Count, D[0], D[1]);
        Count = 77;
        h7 = PropVariantToFileTimeVector(&Pv[i], F, 4, &Count);
        Check("PV ftvec %s %lx n %lu %lx.%lx", PvNames[i], h7, Count, F[0].dwHighDateTime, F[0].dwLowDateTime);
        Count = 77;
        h8 = PropVariantToUInt64Vector(&Pv[i], U8, 4, &Count);
        Check("PV u8vec %s %lx n %lu %I64u", PvNames[i], h8, Count, U8[0]);
    }
}

static VOID TestInitVectors(VOID)
{
    static const BOOL B[3] = { TRUE, FALSE, 5 };
    static const double D[2] = { 0.5, 3 };
    static const FILETIME F[1] = { { 9, 8 } };
    static const SHORT I2[2] = { -1, 2 };
    static const LONG I4[2] = { -3, 4 };
    static const LONGLONG I8[1] = { -5 };
    static const USHORT U2[1] = { 6 };
    static const ULONG U4[2] = { 7, 8 };
    static const ULONGLONG U8[1] = { 9 };
    PROPVARIANT Value;
    HRESULT hr;

#define INIT_CASE(Tag, Call, Field, Fmt, Cast) INIT_CASE_MEMBER(Tag, Call, Field, Fmt, Cast, )
#define INIT_CASE_MEMBER(Tag, Call, Field, Fmt, Cast, Member) \
    PropVariantInit(&Value); Value.vt = 0x77; hr = Call; \
    Check("IV %s %lx vt %x n %lu " Fmt, Tag, hr, Value.vt, SUCCEEDED(hr) ? Value.Field.cElems : 0, \
          SUCCEEDED(hr) && Value.Field.cElems ? Cast Value.Field.pElems[0]Member : 0); \
    if (SUCCEEDED(hr)) PropVariantClear(&Value);
    INIT_CASE("bool", InitPropVariantFromBooleanVector(B, 3, &Value), cabool, "%d", (int))
    INIT_CASE("double", InitPropVariantFromDoubleVector(D, 2, &Value), cadbl, "%g", (double))
    INIT_CASE_MEMBER("filetime", InitPropVariantFromFileTimeVector(F, 1, &Value), cafiletime, "%lx", (ULONG), .dwLowDateTime)
    INIT_CASE("i2", InitPropVariantFromInt16Vector(I2, 2, &Value), cai, "%d", (int))
    INIT_CASE("i4", InitPropVariantFromInt32Vector(I4, 2, &Value), cal, "%ld", (LONG))
    INIT_CASE_MEMBER("i8", InitPropVariantFromInt64Vector(I8, 1, &Value), cah, "%I64d", (LONGLONG), .QuadPart)
    INIT_CASE("u2", InitPropVariantFromUInt16Vector(U2, 1, &Value), caui, "%u", (unsigned))
    INIT_CASE("u4", InitPropVariantFromUInt32Vector(U4, 2, &Value), caul, "%lu", (ULONG))
    INIT_CASE_MEMBER("u8", InitPropVariantFromUInt64Vector(U8, 1, &Value), cauh, "%I64u", (ULONGLONG), .QuadPart)
    INIT_CASE("i4 zero", InitPropVariantFromInt32Vector(I4, 0, &Value), cal, "%ld", (LONG))
    INIT_CASE("i4 null zero", InitPropVariantFromInt32Vector(NULL, 0, &Value), cal, "%ld", (LONG))
    PropVariantInit(&Value);
    hr = InitPropVariantFromBooleanVector(B, 3, &Value);
    if (SUCCEEDED(hr))
    {
        Check("IV bool values %d %d %d", Value.cabool.pElems[0], Value.cabool.pElems[1], Value.cabool.pElems[2]);
        PropVariantClear(&Value);
    }
    PropVariantInit(&Value);
    hr = InitPropVariantFromFileTimeVector(F, 1, &Value);
    if (SUCCEEDED(hr))
    {
        Check("IV filetime value %lx.%lx", Value.cafiletime.pElems[0].dwHighDateTime, Value.cafiletime.pElems[0].dwLowDateTime);
        PropVariantClear(&Value);
    }
}

#define NV 7
static VARIANT Va[NV];
static const char *VaNames[NV] = { "empty", "arri4", "i4", "arrbstr", "arrbool", "arri4byref", "null" };

static VOID MakeVariants(VOID)
{
    SAFEARRAY *Array;
    LONG Index, Number;
    VARIANT_BOOL Bool;
    BSTR Text;
    int i;

    for (i = 0; i < NV; i++)
        VariantInit(&Va[i]);
    Array = SafeArrayCreateVector(VT_I4, 0, 3);
    for (Index = 0; Index < 3; Index++)
    {
        Number = 10 * (Index + 1);
        SafeArrayPutElement(Array, &Index, &Number);
    }
    V_VT(&Va[1]) = VT_ARRAY | VT_I4; V_ARRAY(&Va[1]) = Array;
    V_VT(&Va[2]) = VT_I4; V_I4(&Va[2]) = 4;
    Array = SafeArrayCreateVector(VT_BSTR, 0, 2);
    for (Index = 0; Index < 2; Index++)
    {
        Text = SysAllocString(Index ? L"b" : L"21");
        SafeArrayPutElement(Array, &Index, Text);
        SysFreeString(Text);
    }
    V_VT(&Va[3]) = VT_ARRAY | VT_BSTR; V_ARRAY(&Va[3]) = Array;
    Array = SafeArrayCreateVector(VT_BOOL, 0, 2);
    for (Index = 0; Index < 2; Index++)
    {
        Bool = Index ? VARIANT_FALSE : VARIANT_TRUE;
        SafeArrayPutElement(Array, &Index, &Bool);
    }
    V_VT(&Va[4]) = VT_ARRAY | VT_BOOL; V_ARRAY(&Va[4]) = Array;
    V_VT(&Va[5]) = VT_ARRAY | VT_I4 | VT_BYREF; V_ARRAYREF(&Va[5]) = &V_ARRAY(&Va[1]);
    V_VT(&Va[6]) = VT_NULL;
}

static VOID TestVariants(VOID)
{
    int i, k;

    for (i = 0; i < NV; i++)
    {
        LONG I4[4] = { 77, 77, 77, 77 }, *I4Alloc = NULL, Elem = 77;
        BOOL B[4] = { 77, 77, 77, 77 }, BoolElem = 77;
        PWSTR Strings[4] = { NULL }, *StringAlloc = NULL, StringElem = NULL;
        ULONG Count = 77, AllocCount = 77, Small = 77;
        HRESULT hr, hr2, hr3;

        Check("VA count %s %lu", VaNames[i], VariantGetElementCount(&Va[i]));
        hr = VariantToInt32Array(&Va[i], I4, 4, &Count);
        Check("VA i4arr %s %lx n %lu %ld %ld %ld", VaNames[i], hr, Count, I4[0], I4[1], I4[2]);
        hr = VariantToInt32ArrayAlloc(&Va[i], &I4Alloc, &AllocCount);
        Check("VA i4alloc %s %lx n %lu %s", VaNames[i], hr, AllocCount, I4Alloc ? "set" : "null");
        CoTaskMemFree(I4Alloc);
        hr = VariantToInt32Array(&Va[i], I4, 1, &Small);
        Check("VA i4small %s %lx n %lu", VaNames[i], hr, Small);
        Count = 77;
        hr = VariantToBooleanArray(&Va[i], B, 4, &Count);
        Check("VA boolarr %s %lx n %lu %d %d", VaNames[i], hr, Count, B[0], B[1]);
        Count = 77;
        hr = VariantToStringArray(&Va[i], Strings, 4, &Count);
        Check("VA strarr %s %lx n %lu [%ls] [%ls]", VaNames[i], hr, Count, Strings[0] ? Strings[0] : L"-",
              Strings[1] ? Strings[1] : L"-");
        for (k = 0; k < 4; k++)
            CoTaskMemFree(Strings[k]);
        AllocCount = 77;
        hr = VariantToStringArrayAlloc(&Va[i], &StringAlloc, &AllocCount);
        Check("VA stralloc %s %lx n %lu", VaNames[i], hr, AllocCount);
        if (SUCCEEDED(hr))
        {
            for (k = 0; k < (int)AllocCount; k++)
                CoTaskMemFree(StringAlloc[k]);
            CoTaskMemFree(StringAlloc);
        }
        for (k = 0; k < 3; k++)
        {
            Elem = 77;
            BoolElem = 77;
            StringElem = NULL;
            hr = VariantGetInt32Elem(&Va[i], k, &Elem);
            hr2 = VariantGetBooleanElem(&Va[i], k, &BoolElem);
            hr3 = VariantGetStringElem(&Va[i], k, &StringElem);
            Check("VA elem %s %d i4 %lx %ld b %lx %d s %lx [%ls]", VaNames[i], k, hr, Elem, hr2, BoolElem, hr3,
                  StringElem ? StringElem : L"-");
            CoTaskMemFree(StringElem);
        }
    }
}

static VOID TestConversions(VOID)
{
    VARIANT Variant;
    PROPVARIANT Value;
    STRRET Ret;
    FILETIME Ft;
    WORD Date, Time;
    PWSTR Text;
    HRESULT hr;
    WCHAR Buffer[64];

    VariantInit(&Variant);
    V_VT(&Variant) = VT_DATE;
    V_DATE(&Variant) = 41957.487824074073;
    memset(&Ft, 0x77, sizeof(Ft));
    hr = VariantToFileTime(&Variant, PSTF_UTC, &Ft);
    Check("CV filetime utc %lx %lx.%lx", hr, Ft.dwHighDateTime, Ft.dwLowDateTime);
    V_VT(&Variant) = VT_I4;
    V_I4(&Variant) = 5;
    memset(&Ft, 0x77, sizeof(Ft));
    hr = VariantToFileTime(&Variant, PSTF_UTC, &Ft);
    Check("CV filetime i4 %lx %lx.%lx", hr, Ft.dwHighDateTime, Ft.dwLowDateTime);
    V_VT(&Variant) = VT_DATE;
    V_DATE(&Variant) = 41957.487824074073;
    Date = Time = 0x7777;
    hr = VariantToDosDateTime(&Variant, &Date, &Time);
    Check("CV dos %lx %x %x", hr, Date, Time);
    V_VT(&Variant) = VT_EMPTY;
    Date = Time = 0x7777;
    hr = VariantToDosDateTime(&Variant, &Date, &Time);
    Check("CV dos empty %lx %x %x", hr, Date, Time);

    V_VT(&Variant) = VT_I4;
    V_I4(&Variant) = -9;
    Text = NULL;
    hr = VariantToStringAlloc(&Variant, &Text);
    Check("CV stralloc i4 %lx [%ls]", hr, Text ? Text : L"-");
    CoTaskMemFree(Text);
    V_VT(&Variant) = VT_EMPTY;
    Text = NULL;
    hr = VariantToStringAlloc(&Variant, &Text);
    Check("CV stralloc empty %lx [%ls]", hr, Text ? Text : L"-");
    CoTaskMemFree(Text);

    PropVariantInit(&Value);
    Value.vt = VT_LPWSTR;
    Value.pwszVal = (LPWSTR)L"ret";
    memset(&Ret, 0x77, sizeof(Ret));
    hr = PropVariantToStrRet(&Value, &Ret);
    Check("CV strret %lx type %u [%ls]", hr, Ret.uType, Ret.uType == STRRET_WSTR ? Ret.pOleStr : L"-");
    if (hr == S_OK && Ret.uType == STRRET_WSTR)
        CoTaskMemFree(Ret.pOleStr);
    Value.vt = VT_I4;
    Value.lVal = 3;
    hr = PropVariantToStrRet(&Value, &Ret);
    Check("CV strret i4 %lx type %u [%ls]", hr, Ret.uType, Ret.uType == STRRET_WSTR ? Ret.pOleStr : L"-");
    if (hr == S_OK && Ret.uType == STRRET_WSTR)
        CoTaskMemFree(Ret.pOleStr);
    V_VT(&Variant) = VT_BSTR;
    V_BSTR(&Variant) = SysAllocString(L"vret");
    hr = VariantToStrRet(&Variant, &Ret);
    Check("CV vstrret %lx type %u [%ls]", hr, Ret.uType, Ret.uType == STRRET_WSTR ? Ret.pOleStr : L"-");
    if (hr == S_OK && Ret.uType == STRRET_WSTR)
        CoTaskMemFree(Ret.pOleStr);
    VariantClear(&Variant);

    Ret.uType = STRRET_CSTR;
    strcpy(Ret.cStr, "cstr");
    PropVariantInit(&Value);
    hr = InitPropVariantFromStrRet(&Ret, NULL, &Value);
    Check("CV fromstrret cstr %lx vt %x [%ls]", hr, Value.vt, Value.vt == VT_LPWSTR ? Value.pwszVal : L"-");
    PropVariantClear(&Value);
    Ret.uType = STRRET_WSTR;
    Ret.pOleStr = CoTaskMemAlloc(sizeof(L"wstr"));
    memcpy(Ret.pOleStr, L"wstr", sizeof(L"wstr"));
    hr = InitPropVariantFromStrRet(&Ret, NULL, &Value);
    Check("CV fromstrret wstr %lx vt %x [%ls]", hr, Value.vt, Value.vt == VT_LPWSTR ? Value.pwszVal : L"-");
    PropVariantClear(&Value);
    Ret.uType = STRRET_CSTR;
    strcpy(Ret.cStr, "vcstr");
    VariantInit(&Variant);
    hr = InitVariantFromStrRet(&Ret, NULL, &Variant);
    Check("CV vfromstrret %lx vt %x [%ls]", hr, V_VT(&Variant), V_VT(&Variant) == VT_BSTR ? V_BSTR(&Variant) : L"-");
    VariantClear(&Variant);

    PropVariantInit(&Value);
    hr = InitPropVariantFromResource(GetModuleHandleW(L"kernel32.dll"), 0x7fff, &Value);
    Check("CV resource missing %lx vt %x", hr, Value.vt);
    LoadStringW(GetModuleHandleW(L"user32.dll"), 800, Buffer, ARRAYSIZE(Buffer));
    hr = InitPropVariantFromResource(GetModuleHandleW(L"user32.dll"), 800, &Value);
    Check("CV resource %lx vt %x same %d", hr, Value.vt, Value.vt == VT_LPWSTR && !wcscmp(Value.pwszVal, Buffer));
    PropVariantClear(&Value);
}

static VOID TestClear(VOID)
{
    PROPVARIANT Values[2];
    VARIANT Variants[2];

    PropVariantInit(&Values[0]);
    Values[0].vt = VT_LPWSTR;
    Values[0].pwszVal = CoTaskMemAlloc(4);
    Values[1].vt = VT_I4;
    Values[1].lVal = 3;
    ClearPropVariantArray(Values, 2);
    Check("CL propvariants %x %x", Values[0].vt, Values[1].vt);
    VariantInit(&Variants[0]);
    V_VT(&Variants[0]) = VT_BSTR;
    V_BSTR(&Variants[0]) = SysAllocString(L"z");
    V_VT(&Variants[1]) = VT_I4;
    ClearVariantArray(Variants, 2);
    Check("CL variants %x %x", V_VT(&Variants[0]), V_VT(&Variants[1]));
}

START_TEST(VectorHelpers)
{
    CoInitialize(NULL);
    MakeValues();
    MakeVariants();
    TestPropVariantVectors();
    TestInitVectors();
    TestVariants();
    TestConversions();
    TestClear();
    ok(GoldenIndex == ARRAYSIZE(Golden), "%lu of %u lines\n", GoldenIndex, (UINT)ARRAYSIZE(Golden));
    CoUninitialize();
}
