/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Tests for canonical property values and the PROPVARIANT conversions they use
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <propsys.h>
#include <propvarutil.h>
#include <propkey.h>
#include <strsafe.h>

typedef HRESULT (WINAPI *COERCE)(const PROPERTYKEY *, PROPVARIANT *);

#define TRUNCATED INPLACE_S_TRUNCATED
#define MISMATCH TYPE_E_TYPEMISMATCH
#define OVERFLOW DISP_E_OVERFLOW
#define ARITH HRESULT_FROM_WIN32(ERROR_ARITHMETIC_OVERFLOW)

enum
{
    V_EMPTY, V_I4_5, V_S12, V_SEMPTY, V_SAB, V_SABC, V_B7, V_VXE, V_UI4_3, V_R8_275,
    V_VXY, V_VEY, V_VEE, V_VSP, V_V0, V_STAB, V_VNUM, V_S12SP, V_R8_25, V_R8_M1,
    V_I4_M3, V_UI8BIG, V_STRUE, V_S0, V_SYES, V_SDATE, V_SSPACES, V_VSPX, V_VUI4, V_R8_M04,
    V_S12T, V_S12L, V_SSEMI, V_SSEMISP, V_SDBL, V_SLONE, V_SCOMMA, V_SLEADX, V_V1E, V_UI4_0,
    V_I4_0, V_UI4_1, V_UI8_0, V_BOOL_0, V_UI2_0, V_UI2_5, V_UI2_2, V_UI4_100, V_UI4_99, V_UI4_12,
    V_UI4_1000, V_SISO, V_VNUMSP, V_R8_35, V_R8_1E30, V_R8_BIG, V_S15, V_SM5, V_SHEX, V_SSLASH,
    V_SUS, V_S12ABC, V_SPLUS7, V_COUNT
};

static PROPVARIANT Values[V_COUNT];

static VOID MakeString(UINT Index, PCWSTR Text)
{
    PROPVARIANT *Value = &Values[Index];

    Value->vt = VT_LPWSTR;
    Value->pwszVal = CoTaskMemAlloc((wcslen(Text) + 1) * sizeof(WCHAR));
    wcscpy(Value->pwszVal, Text);
}

static VOID MakeVector(UINT Index, ULONG Count, PCWSTR Texts)
{
    PROPVARIANT *Value = &Values[Index];
    ULONG Item;

    Value->vt = VT_VECTOR | VT_LPWSTR;
    Value->calpwstr.cElems = Count;
    Value->calpwstr.pElems = Count ? CoTaskMemAlloc(Count * sizeof(LPWSTR)) : NULL;
    for (Item = 0; Item < Count; Texts += wcslen(Texts) + 1, Item++)
    {
        Value->calpwstr.pElems[Item] = CoTaskMemAlloc((wcslen(Texts) + 1) * sizeof(WCHAR));
        wcscpy(Value->calpwstr.pElems[Item], Texts);
    }
}

static VOID MakeNumber(UINT Index, VARTYPE Type, ULONGLONG Number)
{
    Values[Index].vt = Type;
    Values[Index].uhVal.QuadPart = Number;
}

static VOID MakeDouble(UINT Index, double Number)
{
    Values[Index].vt = VT_R8;
    Values[Index].dblVal = Number;
}

static VOID CreateValues(VOID)
{
    static ULONG Numbers[] = { 4, 9 };

    MakeNumber(V_I4_5, VT_I4, 5);
    MakeString(V_S12, L"12");
    MakeString(V_SEMPTY, L"");
    MakeString(V_SAB, L"  ab  ");
    MakeString(V_SABC, L"abc");
    Values[V_B7].vt = VT_BSTR;
    Values[V_B7].bstrVal = SysAllocString(L"7");
    MakeVector(V_VXE, 2, L"x\0");
    MakeNumber(V_UI4_3, VT_UI4, 3);
    MakeDouble(V_R8_275, 2.75);
    MakeVector(V_VXY, 2, L"x\0y\0");
    MakeVector(V_VEY, 2, L"\0y\0");
    MakeVector(V_VEE, 2, L"\0\0");
    MakeVector(V_VSP, 3, L" a \0b\0 \0");
    MakeVector(V_V0, 0, L"");
    MakeString(V_STAB, L"\t\r\nq\t");
    MakeVector(V_VNUM, 2, L"7\0" L"8\0");
    MakeString(V_S12SP, L"  12 ");
    MakeDouble(V_R8_25, 2.5);
    MakeDouble(V_R8_M1, -1.0);
    MakeNumber(V_I4_M3, VT_I4, (ULONG)-3);
    MakeNumber(V_UI8BIG, VT_UI8, 0x100000000ULL);
    MakeString(V_STRUE, L"true");
    MakeString(V_S0, L"0");
    MakeString(V_SYES, L"yes");
    MakeString(V_SDATE, L"2020/01/02");
    MakeString(V_SSPACES, L"   ");
    MakeVector(V_VSPX, 1, L" x \0");
    Values[V_VUI4].vt = VT_VECTOR | VT_UI4;
    Values[V_VUI4].caul.cElems = 2;
    Values[V_VUI4].caul.pElems = CoTaskMemAlloc(sizeof(Numbers));
    memcpy(Values[V_VUI4].caul.pElems, Numbers, sizeof(Numbers));
    MakeDouble(V_R8_M04, -0.4);
    MakeString(V_S12T, L"12 ");
    MakeString(V_S12L, L" 12");
    MakeString(V_SSEMI, L"a; b");
    MakeString(V_SSEMISP, L" a ;b ");
    MakeString(V_SDBL, L"a;;b");
    MakeString(V_SLONE, L";");
    MakeString(V_SCOMMA, L"a,b");
    MakeString(V_SLEADX, L" x");
    MakeVector(V_V1E, 1, L"\0");
    MakeNumber(V_UI4_0, VT_UI4, 0);
    MakeNumber(V_I4_0, VT_I4, 0);
    MakeNumber(V_UI4_1, VT_UI4, 1);
    MakeNumber(V_UI8_0, VT_UI8, 0);
    MakeNumber(V_BOOL_0, VT_BOOL, VARIANT_FALSE);
    MakeNumber(V_UI2_0, VT_UI2, 0);
    MakeNumber(V_UI2_5, VT_UI2, 5);
    MakeNumber(V_UI2_2, VT_UI2, 2);
    MakeNumber(V_UI4_100, VT_UI4, 100);
    MakeNumber(V_UI4_99, VT_UI4, 99);
    MakeNumber(V_UI4_12, VT_UI4, 12);
    MakeNumber(V_UI4_1000, VT_UI4, 1000);
    MakeString(V_SISO, L"2020-01-02T03:04:05Z");
    MakeVector(V_VNUMSP, 2, L"7\0 8\0");
    MakeDouble(V_R8_35, 3.5);
    MakeDouble(V_R8_1E30, 1e30);
    MakeDouble(V_R8_BIG, 4294967295.6);
    MakeString(V_S15, L"1.5");
    MakeString(V_SM5, L"-5");
    MakeString(V_SHEX, L"0x10");
    MakeString(V_SSLASH, L"2020/01/02 03:04:05");
    MakeString(V_SUS, L"01/02/2020");
    MakeString(V_S12ABC, L"12abc");
    MakeString(V_SPLUS7, L"+7");
}

static VOID Format(const PROPVARIANT *Value, PWSTR Text, SIZE_T Size)
{
    ULONG Item;

    StringCchPrintfW(Text, Size, L"%x:", Value->vt);
    switch (Value->vt)
    {
    case VT_LPWSTR:
        StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"[%s]", Value->pwszVal);
        break;
    case VT_BSTR:
        StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"[%s]", Value->bstrVal);
        break;
    case VT_VECTOR | VT_LPWSTR:
        for (Item = 0; Item < Value->calpwstr.cElems; Item++)
            StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"%s[%s]", Item ? L" " : L"",
                             Value->calpwstr.pElems[Item]);
        break;
    case VT_VECTOR | VT_UI4:
    case VT_VECTOR | VT_I4:
        for (Item = 0; Item < Value->caul.cElems; Item++)
            StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"%s%ld", Item ? L" " : L"",
                             (LONG)Value->caul.pElems[Item]);
        break;
    case VT_I2: case VT_BOOL:
        StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"%d", Value->iVal);
        break;
    case VT_UI1:
        StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"%u", Value->bVal);
        break;
    case VT_UI2:
        StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"%u", Value->uiVal);
        break;
    case VT_I4:
        StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"%ld", Value->lVal);
        break;
    case VT_UI4:
        StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"%lu", Value->ulVal);
        break;
    case VT_I8: case VT_UI8:
        StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"%I64u", Value->uhVal.QuadPart);
        break;
    case VT_R8:
        StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"%g", Value->dblVal);
        break;
    case VT_FILETIME:
        StringCchPrintfW(Text + wcslen(Text), Size - wcslen(Text), L"%08lx%08lx", Value->filetime.dwHighDateTime,
                         Value->filetime.dwLowDateTime);
        break;
    }
}

enum { K_TITLE, K_SIZE, K_KEYWORDS, K_RATING, K_DATE, K_SHARED, K_PRIORITY, K_WIDTH, K_DURATION };

static const PROPERTYKEY *Keys[] =
{
    &PKEY_Title, &PKEY_Size, &PKEY_Keywords, &PKEY_Rating, &PKEY_DateModified, &PKEY_IsShared, &PKEY_Priority,
    &PKEY_Image_HorizontalSize, &PKEY_Media_Duration
};

static const struct
{
    UINT Key;
    UINT Value;
    HRESULT Result;
    PCWSTR Text;
} CoerceTests[] =
{
    { K_TITLE, V_EMPTY, S_OK, L"0:" }, { K_TITLE, V_I4_5, S_OK, L"1f:[5]" }, { K_TITLE, V_S12, S_OK, L"1f:[12]" },
    { K_TITLE, V_SEMPTY, S_OK, L"0:" }, { K_TITLE, V_SAB, TRUNCATED, L"1f:[ab]" },
    { K_TITLE, V_SABC, S_OK, L"1f:[abc]" }, { K_TITLE, V_B7, S_OK, L"1f:[7]" }, { K_TITLE, V_VXE, TRUNCATED, L"1f:[x]" },
    { K_TITLE, V_UI4_3, S_OK, L"1f:[3]" }, { K_TITLE, V_R8_275, S_OK, L"1f:[2.75]" },
    { K_TITLE, V_VXY, S_OK, L"1f:[x; y]" }, { K_TITLE, V_VEY, TRUNCATED, L"1f:[y]" }, { K_TITLE, V_VEE, TRUNCATED, L"0:" },
    { K_TITLE, V_VSP, TRUNCATED, L"1f:[a; b]" }, { K_TITLE, V_V0, S_OK, L"0:" }, { K_TITLE, V_STAB, TRUNCATED, L"1f:[q]" },
    { K_TITLE, V_SSPACES, TRUNCATED, L"0:" }, { K_TITLE, V_VSPX, TRUNCATED, L"1f:[x]" }, { K_TITLE, V_VUI4, MISMATCH, L"0:" },
    { K_TITLE, V_SSEMI, S_OK, L"1f:[a; b]" }, { K_TITLE, V_SSEMISP, TRUNCATED, L"1f:[a ;b]" },
    { K_TITLE, V_SDBL, S_OK, L"1f:[a;;b]" }, { K_TITLE, V_SLONE, S_OK, L"1f:[;]" }, { K_TITLE, V_SCOMMA, S_OK, L"1f:[a,b]" },
    { K_TITLE, V_SLEADX, TRUNCATED, L"1f:[x]" }, { K_TITLE, V_V1E, TRUNCATED, L"0:" },
    { K_SIZE, V_EMPTY, S_OK, L"0:" }, { K_SIZE, V_I4_5, S_OK, L"15:5" }, { K_SIZE, V_S12, S_OK, L"15:12" },
    { K_SIZE, V_SEMPTY, S_OK, L"0:" }, { K_SIZE, V_SAB, MISMATCH, L"0:" }, { K_SIZE, V_SABC, MISMATCH, L"0:" },
    { K_SIZE, V_B7, S_OK, L"15:7" }, { K_SIZE, V_VXE, MISMATCH, L"0:" }, { K_SIZE, V_UI4_3, S_OK, L"15:3" },
    { K_SIZE, V_R8_275, S_OK, L"15:3" }, { K_SIZE, V_S12SP, MISMATCH, L"0:" }, { K_SIZE, V_VNUM, MISMATCH, L"0:" },
    { K_SIZE, V_R8_25, S_OK, L"15:2" }, { K_SIZE, V_R8_M1, MISMATCH, L"0:" }, { K_SIZE, V_S12T, MISMATCH, L"0:" },
    { K_SIZE, V_S12L, S_OK, L"15:12" }, { K_SIZE, V_UI8_0, S_OK, L"15:0" }, { K_SIZE, V_I4_0, S_OK, L"15:0" },
    { K_KEYWORDS, V_EMPTY, S_OK, L"0:" }, { K_KEYWORDS, V_I4_5, S_OK, L"101f:[5]" },
    { K_KEYWORDS, V_S12, S_OK, L"101f:[12]" }, { K_KEYWORDS, V_SEMPTY, S_OK, L"0:" },
    { K_KEYWORDS, V_SAB, S_OK, L"101f:[ab]" }, { K_KEYWORDS, V_SABC, S_OK, L"101f:[abc]" },
    { K_KEYWORDS, V_B7, S_OK, L"101f:[7]" }, { K_KEYWORDS, V_VXE, TRUNCATED, L"101f:[x]" },
    { K_KEYWORDS, V_UI4_3, S_OK, L"101f:[3]" }, { K_KEYWORDS, V_R8_275, S_OK, L"101f:[2.75]" },
    { K_KEYWORDS, V_VXY, S_OK, L"101f:[x] [y]" }, { K_KEYWORDS, V_VEY, TRUNCATED, L"101f:[y]" },
    { K_KEYWORDS, V_VEE, TRUNCATED, L"0:" }, { K_KEYWORDS, V_VSP, TRUNCATED, L"101f:[a] [b]" },
    { K_KEYWORDS, V_V0, S_OK, L"0:" }, { K_KEYWORDS, V_S12SP, S_OK, L"101f:[12]" },
    { K_KEYWORDS, V_VNUM, S_OK, L"101f:[7] [8]" }, { K_KEYWORDS, V_VSPX, TRUNCATED, L"101f:[x]" },
    { K_KEYWORDS, V_SSPACES, TRUNCATED, L"0:" }, { K_KEYWORDS, V_VNUMSP, TRUNCATED, L"101f:[7] [8]" },
    { K_KEYWORDS, V_VUI4, S_OK, L"101f:[4] [9]" }, { K_KEYWORDS, V_SSEMI, S_OK, L"101f:[a] [b]" },
    { K_KEYWORDS, V_SSEMISP, S_OK, L"101f:[a] [b]" }, { K_KEYWORDS, V_SDBL, S_OK, L"101f:[a] [b]" },
    { K_KEYWORDS, V_SLONE, TRUNCATED, L"0:" }, { K_KEYWORDS, V_SCOMMA, S_OK, L"101f:[a,b]" },
    { K_KEYWORDS, V_SLEADX, S_OK, L"101f:[x]" }, { K_KEYWORDS, V_V1E, TRUNCATED, L"0:" },
    { K_RATING, V_EMPTY, S_OK, L"0:" }, { K_RATING, V_I4_5, S_OK, L"13:5" }, { K_RATING, V_S12, S_OK, L"13:12" },
    { K_RATING, V_SEMPTY, S_OK, L"0:" }, { K_RATING, V_SAB, MISMATCH, L"0:" }, { K_RATING, V_SABC, MISMATCH, L"0:" },
    { K_RATING, V_B7, S_OK, L"13:7" }, { K_RATING, V_VXE, MISMATCH, L"0:" }, { K_RATING, V_UI4_3, S_OK, L"13:3" },
    { K_RATING, V_R8_275, S_OK, L"13:3" }, { K_RATING, V_I4_M3, MISMATCH, L"0:" }, { K_RATING, V_UI8BIG, MISMATCH, L"0:" },
    { K_RATING, V_R8_M04, TRUNCATED, L"0:" }, { K_RATING, V_UI4_0, TRUNCATED, L"0:" },
    { K_RATING, V_I4_0, TRUNCATED, L"0:" }, { K_RATING, V_UI4_1, S_OK, L"13:1" }, { K_RATING, V_UI2_0, TRUNCATED, L"0:" },
    { K_RATING, V_UI4_100, TRUNCATED, L"0:" }, { K_RATING, V_UI4_99, S_OK, L"13:99" },
    { K_RATING, V_UI4_12, S_OK, L"13:12" }, { K_RATING, V_UI4_1000, TRUNCATED, L"0:" },
    { K_DATE, V_EMPTY, S_OK, L"0:" }, { K_DATE, V_I4_5, MISMATCH, L"0:" }, { K_DATE, V_S12, MISMATCH, L"0:" },
    { K_DATE, V_SEMPTY, S_OK, L"0:" }, { K_DATE, V_SAB, MISMATCH, L"0:" }, { K_DATE, V_SABC, MISMATCH, L"0:" },
    { K_DATE, V_B7, MISMATCH, L"0:" }, { K_DATE, V_VXE, MISMATCH, L"0:" }, { K_DATE, V_UI4_3, MISMATCH, L"0:" },
    { K_DATE, V_R8_275, MISMATCH, L"0:" }, { K_DATE, V_SDATE, MISMATCH, L"0:" }, { K_DATE, V_UI8BIG, MISMATCH, L"0:" },
    { K_SHARED, V_EMPTY, S_OK, L"0:" }, { K_SHARED, V_I4_5, S_OK, L"b:-1" }, { K_SHARED, V_S12, S_OK, L"b:-1" },
    { K_SHARED, V_SEMPTY, S_OK, L"0:" }, { K_SHARED, V_SAB, MISMATCH, L"0:" }, { K_SHARED, V_SABC, MISMATCH, L"0:" },
    { K_SHARED, V_B7, S_OK, L"b:-1" }, { K_SHARED, V_VXE, MISMATCH, L"0:" }, { K_SHARED, V_UI4_3, S_OK, L"b:-1" },
    { K_SHARED, V_R8_275, S_OK, L"b:-1" }, { K_SHARED, V_STRUE, S_OK, L"b:-1" }, { K_SHARED, V_S0, S_OK, L"b:0" },
    { K_SHARED, V_SYES, MISMATCH, L"0:" }, { K_SHARED, V_BOOL_0, S_OK, L"b:0" }, { K_SHARED, V_I4_0, S_OK, L"b:0" },
    { K_PRIORITY, V_UI2_0, S_OK, L"12:0" }, { K_PRIORITY, V_I4_0, S_OK, L"12:0" },
    { K_PRIORITY, V_UI2_5, TRUNCATED, L"0:" }, { K_PRIORITY, V_UI2_2, S_OK, L"12:2" },
    { K_WIDTH, V_UI4_0, S_OK, L"13:0" }, { K_DURATION, V_UI8_0, S_OK, L"15:0" },
};

static const struct
{
    UINT Value;
    VARTYPE Type;
    HRESULT Result;
    PCWSTR Text;
} ChangeTests[] =
{
    { V_R8_275, VT_UI8, S_OK, L"15:3" }, { V_R8_25, VT_UI8, S_OK, L"15:2" }, { V_R8_M1, VT_UI8, OVERFLOW, L"0:" },
    { V_R8_275, VT_UI4, S_OK, L"13:3" }, { V_SEMPTY, VT_UI8, MISMATCH, L"0:" }, { V_S12SP, VT_UI8, MISMATCH, L"0:" },
    { V_SABC, VT_UI8, MISMATCH, L"0:" }, { V_VXY, VT_UI8, MISMATCH, L"0:" }, { V_VNUM, VT_UI8, MISMATCH, L"0:" },
    { V_VNUM, VT_LPWSTR, MISMATCH, L"0:" }, { V_VXY, VT_LPWSTR, MISMATCH, L"0:" }, { V_I4_5, VT_BOOL, S_OK, L"b:-1" },
    { V_SABC, VT_BOOL, DISP_E_TYPEMISMATCH, L"0:" }, { V_STRUE, VT_BOOL, S_OK, L"b:-1" }, { V_S0, VT_BOOL, S_OK, L"b:0" },
    { V_SYES, VT_BOOL, DISP_E_TYPEMISMATCH, L"0:" }, { V_SEMPTY, VT_BOOL, DISP_E_TYPEMISMATCH, L"0:" },
    { V_I4_5, VT_FILETIME, MISMATCH, L"0:" }, { V_S12, VT_FILETIME, MISMATCH, L"0:" },
    { V_SDATE, VT_FILETIME, MISMATCH, L"0:" }, { V_I4_5, VT_VECTOR | VT_LPWSTR, S_OK, L"101f:[5]" },
    { V_S12, VT_VECTOR | VT_LPWSTR, S_OK, L"101f:[12]" }, { V_I4_M3, VT_UI4, ARITH, L"0:" },
    { V_UI8BIG, VT_UI4, ARITH, L"0:" }, { V_R8_35, VT_I4, S_OK, L"3:4" }, { V_R8_M04, VT_UI4, S_OK, L"13:0" },
    { V_R8_1E30, VT_I8, OVERFLOW, L"0:" }, { V_R8_BIG, VT_UI4, OVERFLOW, L"0:" }, { V_R8_275, VT_I2, S_OK, L"2:3" },
    { V_R8_275, VT_UI1, S_OK, L"11:3" }, { V_S15, VT_I4, MISMATCH, L"0:" }, { V_SM5, VT_UI4, MISMATCH, L"0:" },
    { V_SHEX, VT_UI4, S_OK, L"13:16" }, { V_SISO, VT_FILETIME, S_OK, L"40:01d5c1194ac40080" },
    { V_SSLASH, VT_FILETIME, MISMATCH, L"0:" }, { V_SUS, VT_FILETIME, MISMATCH, L"0:" },
    { V_R8_275, VT_FILETIME, MISMATCH, L"0:" }, { V_I4_5, VT_VECTOR | VT_UI4, S_OK, L"1013:5" },
    { V_I4_5, VT_VECTOR | VT_I4, S_OK, L"1003:5" }, { V_S12T, VT_VECTOR | VT_UI4, MISMATCH, L"0:" },
    { V_VNUM, VT_VECTOR | VT_UI4, S_OK, L"1013:7 8" }, { V_VNUMSP, VT_VECTOR | VT_UI4, S_OK, L"1013:7 8" },
    { V_VUI4, VT_VECTOR | VT_LPWSTR, S_OK, L"101f:[4] [9]" }, { V_VUI4, VT_UI4, MISMATCH, L"0:" },
    { V_VUI4, VT_VECTOR | VT_I4, S_OK, L"1003:4 9" }, { V_EMPTY, VT_VECTOR | VT_LPWSTR, S_OK, L"101f:" },
    { V_EMPTY, VT_LPWSTR, S_OK, L"1f:[]" }, { V_EMPTY, VT_UI4, S_OK, L"13:0" }, { V_EMPTY, VT_FILETIME, MISMATCH, L"0:" },
    { V_SSEMI, VT_VECTOR | VT_LPWSTR, S_OK, L"101f:[a; b]" }, { V_SSEMISP, VT_VECTOR | VT_LPWSTR, S_OK, L"101f:[ a ;b ]" },
    { V_SSPACES, VT_VECTOR | VT_LPWSTR, S_OK, L"101f:[   ]" }, { V_SEMPTY, VT_VECTOR | VT_LPWSTR, S_OK, L"101f:[]" },
    { V_SDBL, VT_VECTOR | VT_LPWSTR, S_OK, L"101f:[a;;b]" }, { V_SLONE, VT_VECTOR | VT_LPWSTR, S_OK, L"101f:[;]" },
};

static const struct
{
    UINT Value;
    HRESULT Int32Result;
    LONG Int32;
    HRESULT UInt64Result;
    ULONGLONG UInt64;
    HRESULT DoubleResult;
    double Double;
} GetterTests[] =
{
    { V_S12L, S_OK, 12, S_OK, 12, S_OK, 12 },
    { V_S12T, MISMATCH, 0, MISMATCH, 0, MISMATCH, 0 },
    { V_S12ABC, MISMATCH, 0, MISMATCH, 0, MISMATCH, 0 },
    { V_SHEX, S_OK, 16, S_OK, 16, S_OK, 16 },
    { V_SM5, S_OK, -5, MISMATCH, 0, S_OK, -5 },
    { V_S15, MISMATCH, 0, MISMATCH, 0, S_OK, 1.5 },
    { V_SPLUS7, S_OK, 7, S_OK, 7, S_OK, 7 },
    { V_R8_275, S_OK, 3, S_OK, 3, S_OK, 2.75 },
    { V_R8_35, S_OK, 4, S_OK, 4, S_OK, 3.5 },
    { V_R8_M04, S_OK, 0, S_OK, 0, S_OK, -0.4 },
    { V_R8_M1, S_OK, -1, OVERFLOW, 0, S_OK, -1 },
    { V_R8_1E30, OVERFLOW, 0, OVERFLOW, 0, S_OK, 1e30 },
    { V_R8_BIG, OVERFLOW, 0, S_OK, 4294967296ULL, S_OK, 4294967295.6 },
};

static VOID TestCoerce(COERCE Coerce)
{
    static const PROPERTYKEY Unknown = { { 0x12345678, 1, 2, { 3 } }, 99 };
    WCHAR Text[128], Before[128], Other[128];
    IPropertyDescription *Description;
    PROPVARIANT Value, Copy;
    HRESULT hr, hr2;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(CoerceTests); Index++)
    {
        PropVariantCopy(&Value, &Values[CoerceTests[Index].Value]);
        hr = Coerce(Keys[CoerceTests[Index].Key], &Value);
        Format(&Value, Text, ARRAYSIZE(Text));
        ok(hr == CoerceTests[Index].Result && !wcscmp(Text, CoerceTests[Index].Text),
           "coerce %u: %lx %ls, expected %lx %ls\n", Index, hr, Text, CoerceTests[Index].Result, CoerceTests[Index].Text);
        PropVariantClear(&Value);

        hr = PSGetPropertyDescription(Keys[CoerceTests[Index].Key], &IID_IPropertyDescription, (void **)&Description);
        ok(hr == S_OK, "description %u: %lx\n", Index, hr);
        if (FAILED(hr))
            continue;
        PropVariantCopy(&Copy, &Values[CoerceTests[Index].Value]);
        hr2 = IPropertyDescription_CoerceToCanonicalValue(Description, &Copy);
        Format(&Copy, Other, ARRAYSIZE(Other));
        ok(hr2 == CoerceTests[Index].Result && !wcscmp(Other, CoerceTests[Index].Text),
           "description coerce %u: %lx %ls\n", Index, hr2, Other);
        PropVariantClear(&Copy);
        IPropertyDescription_Release(Description);
    }

    for (Index = 0; Index < V_COUNT; Index++)
    {
        PropVariantCopy(&Value, &Values[Index]);
        Format(&Value, Before, ARRAYSIZE(Before));
        hr = Coerce(&Unknown, &Value);
        Format(&Value, Text, ARRAYSIZE(Text));
        ok(hr == S_FALSE && !wcscmp(Text, Before), "unknown key %u: %lx %ls\n", Index, hr, Text);
        PropVariantClear(&Value);
    }
}

static VOID TestChangeType(VOID)
{
    PROPVARIANT Value;
    WCHAR Text[128];
    HRESULT hr;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(ChangeTests); Index++)
    {
        PropVariantInit(&Value);
        hr = PropVariantChangeType(&Value, &Values[ChangeTests[Index].Value], 0, ChangeTests[Index].Type);
        Format(&Value, Text, ARRAYSIZE(Text));
        ok(hr == ChangeTests[Index].Result && !wcscmp(Text, ChangeTests[Index].Text),
           "change %u: %lx %ls, expected %lx %ls\n", Index, hr, Text, ChangeTests[Index].Result, ChangeTests[Index].Text);
        PropVariantClear(&Value);
    }
}

static VOID TestGetters(VOID)
{
    ULONGLONG UInt64;
    LONGLONG Int64;
    USHORT UInt16;
    double Double;
    SHORT Int16;
    ULONG UInt32;
    LONG Int32;
    HRESULT hr;
    UINT Index;

    for (Index = 0; Index < ARRAYSIZE(GetterTests); Index++)
    {
        const PROPVARIANT *Value = &Values[GetterTests[Index].Value];

        Int32 = 77;
        hr = PropVariantToInt32(Value, &Int32);
        ok(hr == GetterTests[Index].Int32Result && Int32 == GetterTests[Index].Int32, "Int32 %u: %lx %ld\n", Index, hr,
           Int32);
        UInt64 = 77;
        hr = PropVariantToUInt64(Value, &UInt64);
        ok(hr == GetterTests[Index].UInt64Result && UInt64 == GetterTests[Index].UInt64, "UInt64 %u: %lx %I64u\n",
           Index, hr, UInt64);
        Double = 77;
        hr = PropVariantToDouble(Value, &Double);
        ok(hr == GetterTests[Index].DoubleResult && Double == GetterTests[Index].Double, "Double %u: %lx %g\n", Index,
           hr, Double);
    }

    Int16 = 77;
    hr = PropVariantToInt16(&Values[V_S12ABC], &Int16);
    ok(hr == MISMATCH && Int16 == 0, "Int16: %lx %d\n", hr, Int16);
    UInt16 = 77;
    hr = PropVariantToUInt16(&Values[V_R8_1E30], &UInt16);
    ok(hr == OVERFLOW && UInt16 == 0, "UInt16: %lx %u\n", hr, UInt16);
    UInt32 = 77;
    hr = PropVariantToUInt32(&Values[V_SM5], &UInt32);
    ok(hr == MISMATCH && UInt32 == 0, "UInt32: %lx %lu\n", hr, UInt32);
    Int64 = 77;
    hr = PropVariantToInt64(&Values[V_R8_1E30], &Int64);
    ok(hr == OVERFLOW && Int64 == 0, "Int64: %lx %I64d\n", hr, Int64);
}

START_TEST(CanonicalValue)
{
    COERCE Coerce = (COERCE)GetProcAddress(GetModuleHandleW(L"propsys.dll"), "PSCoerceToCanonicalValue");
    UINT Index;

    ok(Coerce != NULL, "PSCoerceToCanonicalValue is missing\n");
    CoInitialize(NULL);
    CreateValues();
    if (Coerce)
        TestCoerce(Coerce);
    TestChangeType();
    TestGetters();
    for (Index = 0; Index < V_COUNT; Index++)
        PropVariantClear(&Values[Index]);
    CoUninitialize();
}
