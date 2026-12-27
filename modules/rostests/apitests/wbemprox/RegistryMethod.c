/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the methods of the WMI registry class StdRegProv
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

#define NO_VALUE 0xdeadbeef

static const WCHAR TestKey[] = L"Software\\LiberNTRegistryMethod";
static const WCHAR MissingKey[] = L"Software\\LiberNTRegistryMethodMissing";
static IWbemServices *Services;

static
IWbemClassObject *
CreateArguments(const WCHAR *Method, const WCHAR *Key, const WCHAR *Name)
{
    IWbemClassObject *Class = NULL, *Signature = NULL, *Arguments = NULL;
    HRESULT hr = WmiGetObject(Services, L"StdRegProv", &Class);

    if (FAILED(hr))
        return NULL;
    hr = IWbemClassObject_GetMethod(Class, Method, 0, &Signature, NULL);
    ok(hr == S_OK, "%ls: GetMethod returned 0x%08lx\n", Method, hr);
    if (Signature)
    {
        IWbemClassObject_SpawnInstance(Signature, 0, &Arguments);
        IWbemClassObject_Release(Signature);
    }
    IWbemClassObject_Release(Class);
    if (Arguments)
    {
        WmiPutLong(Arguments, L"hDefKey", (LONG)(LONG_PTR)HKEY_CURRENT_USER);
        if (Key)
            WmiPutString(Arguments, L"sSubKeyName", Key);
        if (Name)
            WmiPutString(Arguments, L"sValueName", Name);
    }
    return Arguments;
}

static
HRESULT
Execute(const WCHAR *Method, IWbemClassObject *Arguments, IWbemClassObject **Result)
{
    BSTR Path = SysAllocString(L"StdRegProv"), Name = SysAllocString(Method);
    HRESULT hr;

    *Result = NULL;
    hr = IWbemServices_ExecMethod(Services, Path, Name, 0, NULL, Arguments, Result, NULL);
    SysFreeString(Path);
    SysFreeString(Name);
    return hr;
}

static
IWbemClassObject *
Call(const WCHAR *Method, IWbemClassObject *Arguments, LONG Expected)
{
    IWbemClassObject *Result;
    CIMTYPE Type = 0;
    VARIANT Value;
    HRESULT hr;

    if (!Arguments)
        return NULL;
    hr = Execute(Method, Arguments, &Result);
    IWbemClassObject_Release(Arguments);
    ok(hr == S_OK, "%ls: ExecMethod returned 0x%08lx\n", Method, hr);
    if (!Result)
        return NULL;
    VariantInit(&Value);
    hr = WmiGet(Result, L"ReturnValue", &Value, &Type, NULL);
    ok(hr == S_OK, "%ls: Get returned 0x%08lx\n", Method, hr);
    ok(Type == CIM_UINT32, "%ls: ReturnValue has type %ld\n", Method, Type);
    ok(V_VT(&Value) == VT_I4 && V_I4(&Value) == Expected, "%ls: ReturnValue %ld, expected %ld\n", Method,
       V_VT(&Value) == VT_I4 ? V_I4(&Value) : -1, Expected);
    VariantClear(&Value);
    return Result;
}

static
void
CallOnly(const WCHAR *Method, IWbemClassObject *Arguments, LONG Expected)
{
    IWbemClassObject *Result = Call(Method, Arguments, Expected);

    if (Result)
        IWbemClassObject_Release(Result);
}

static
void
Describe(const VARIANT *Value, WCHAR *Text, ULONG Size)
{
    LONG Lower = 0, Upper = -1, Index;
    WCHAR Part[64];

    if (V_VT(Value) == VT_NULL)
        swprintf(Text, Size, L"null");
    else if (V_VT(Value) == VT_BSTR)
        swprintf(Text, Size, L"'%ls'", V_BSTR(Value));
    else if (V_VT(Value) == VT_I4)
        swprintf(Text, Size, L"%ld", V_I4(Value));
    else if (V_VT(Value) == VT_BOOL)
        swprintf(Text, Size, V_BOOL(Value) ? L"true" : L"false");
    else if (V_VT(Value) & VT_ARRAY)
    {
        SafeArrayGetLBound(V_ARRAY(Value), 1, &Lower);
        SafeArrayGetUBound(V_ARRAY(Value), 1, &Upper);
        swprintf(Text, Size, L"[%ld]", Upper - Lower + 1);
        for (Index = Lower; Index <= Upper; Index++)
        {
            if (V_VT(Value) == (VT_ARRAY | VT_BSTR))
            {
                BSTR Item = NULL;

                SafeArrayGetElement(V_ARRAY(Value), &Index, &Item);
                swprintf(Part, ARRAYSIZE(Part), L" '%ls'", Item);
                SysFreeString(Item);
            }
            else if (V_VT(Value) == (VT_ARRAY | VT_UI1))
            {
                BYTE Item = 0;

                SafeArrayGetElement(V_ARRAY(Value), &Index, &Item);
                swprintf(Part, ARRAYSIZE(Part), L" %02x", Item);
            }
            else
            {
                LONG Item = 0;

                SafeArrayGetElement(V_ARRAY(Value), &Index, &Item);
                swprintf(Part, ARRAYSIZE(Part), L" %ld", Item);
            }
            if (wcslen(Text) + wcslen(Part) < Size)
                wcscat(Text, Part);
        }
    }
    else
        swprintf(Text, Size, L"variant type %u", V_VT(Value));
}

static
void
CheckOutput(const WCHAR *Method, const WCHAR *Input, IWbemClassObject *Result, const WCHAR *Name, CIMTYPE Type,
            const WCHAR *Expected)
{
    WCHAR Text[256] = L"";
    CIMTYPE Actual = 0;
    VARIANT Value;
    HRESULT hr;

    if (!Result)
        return;
    VariantInit(&Value);
    hr = WmiGet(Result, Name, &Value, &Actual, NULL);
    ok(hr == S_OK, "%ls %ls: Get %ls returned 0x%08lx\n", Method, Input, Name, hr);
    if (FAILED(hr))
        return;
    ok(Actual == Type, "%ls %ls: %ls has type 0x%lx, expected 0x%lx\n", Method, Input, Name, Actual, Type);
    Describe(&Value, Text, ARRAYSIZE(Text));
    ok(!wcscmp(Text, Expected), "%ls %ls: %ls is %ls, expected %ls\n", Method, Input, Name, Text, Expected);
    VariantClear(&Value);
}

static
void
TestGet(void)
{
    static const struct
    {
        const WCHAR *Method;
        const WCHAR *Output;
        CIMTYPE Type;
        LONG Missing;
    } Methods[] =
    {
        { L"GetDWORDValue", L"uValue", CIM_UINT32, 1 },
        { L"GetQWORDValue", L"uValue", CIM_UINT64, 1 },
        { L"GetStringValue", L"sValue", CIM_STRING, 1 },
        { L"GetExpandedStringValue", L"sValue", CIM_STRING, 1 },
        { L"GetMultiStringValue", L"sValue", CIM_STRING | CIM_FLAG_ARRAY, 2 },
        { L"GetBinaryValue", L"uValue", CIM_UINT8 | CIM_FLAG_ARRAY, 1 },
    };
    static const struct
    {
        const WCHAR *Name;
        const WCHAR *Expected[ARRAYSIZE(Methods)];
    } Values[] =
    {
        { L"dword", { L"-1985229329" } },
        { L"qword", { NULL, L"'9920249030613615975'" } },
        { L"string", { NULL, NULL, L"'text'", L"'text'" } },
        { L"empty string", { NULL, NULL, L"''", L"''" } },
        { L"expand", { NULL, NULL, L"'<expanded>'", L"'<expanded>'" } },
        { L"multi", { NULL, NULL, NULL, NULL, L"[2] 'a' 'bc'" } },
        { L"empty multi", { NULL, NULL, NULL, NULL, L"null" } },
        { L"binary", { NULL, NULL, NULL, NULL, NULL, L"[3] 01 02 ff" } },
        { L"empty binary", { NULL, NULL, NULL, NULL, NULL, L"[0]" } },
        { L"none", { NULL } },
    };
    IWbemClassObject *Result;
    WCHAR Expanded[MAX_PATH], Quoted[MAX_PATH + 2];
    ULONG i, j;
    HRESULT hr;

    GetEnvironmentVariableW(L"SystemRoot", Expanded, ARRAYSIZE(Expanded));
    swprintf(Quoted, ARRAYSIZE(Quoted), L"'%ls\\x'", Expanded);
    for (i = 0; i < ARRAYSIZE(Methods); i++)
    {
        const WCHAR *Method = Methods[i].Method, *Output = Methods[i].Output;
        CIMTYPE Type = Methods[i].Type;
        IWbemClassObject *Arguments;

        for (j = 0; j < ARRAYSIZE(Values); j++)
        {
            const WCHAR *Expected = Values[j].Expected[i];

            Result = Call(Method, CreateArguments(Method, TestKey, Values[j].Name),
                          Expected ? 0 : WBEM_E_TYPE_MISMATCH);
            if (Expected && !wcscmp(Expected, L"'<expanded>'"))
                Expected = Quoted;
            CheckOutput(Method, Values[j].Name, Result, Output, Type, Expected ? Expected : L"null");
            if (Result)
                IWbemClassObject_Release(Result);
        }
        Result = Call(Method, CreateArguments(Method, TestKey, L"missing"), Methods[i].Missing);
        CheckOutput(Method, L"missing", Result, Output, Type, L"null");
        if (Result)
            IWbemClassObject_Release(Result);
        CallOnly(Method, CreateArguments(Method, TestKey, NULL), Methods[i].Missing);
        Result = Call(Method, CreateArguments(Method, MissingKey, L"dword"), ERROR_FILE_NOT_FOUND);
        CheckOutput(Method, L"missing key", Result, Output, Type, L"null");
        if (Result)
            IWbemClassObject_Release(Result);
        if ((Arguments = CreateArguments(Method, TestKey, L"dword")))
            WmiPutLong(Arguments, L"hDefKey", 0x1234);
        CallOnly(Method, Arguments, ERROR_INVALID_HANDLE);
        if ((Arguments = CreateArguments(Method, NULL, L"dword")))
        {
            hr = Execute(Method, Arguments, &Result);
            ok(hr == WBEM_E_INVALID_PARAMETER, "%ls: no key returned 0x%08lx\n", Method, hr);
            ok(Result == NULL, "%ls: no key returned an object\n", Method);
            if (Result)
                IWbemClassObject_Release(Result);
            IWbemClassObject_Release(Arguments);
        }
    }
}

static
void
Set(HKEY Key, const WCHAR *Method, const WCHAR *Input, VARIANT *Value, DWORD Type, const void *Expected, DWORD Size)
{
    IWbemClassObject *Arguments;
    DWORD ActualType = NO_VALUE, ActualSize;
    BYTE Data[64];
    LONG Error;
    HRESULT hr;

    if ((Arguments = CreateArguments(Method, MissingKey, L"set")))
        IWbemClassObject_Put(Arguments, Input, 0, Value, 0);
    CallOnly(Method, Arguments, ERROR_FILE_NOT_FOUND);
    if ((Arguments = CreateArguments(Method, TestKey, L"set")))
    {
        hr = IWbemClassObject_Put(Arguments, Input, 0, Value, 0);
        ok(hr == S_OK, "%ls: Put returned 0x%08lx\n", Method, hr);
    }
    CallOnly(Method, Arguments, ERROR_SUCCESS);
    ActualSize = sizeof(Data);
    Error = RegQueryValueExW(Key, L"set", NULL, &ActualType, Data, &ActualSize);
    ok(Error == ERROR_SUCCESS, "%ls: RegQueryValueExW returned %ld\n", Method, Error);
    ok(ActualType == Type, "%ls: value type %lu, expected %lu\n", Method, ActualType, Type);
    ok(Error || (ActualSize == Size && !memcmp(Data, Expected, Size)), "%ls: wrong data, size %lu, expected %lu\n",
       Method, ActualSize, Size);
    CallOnly(L"DeleteValue", CreateArguments(L"DeleteValue", TestKey, L"set"), ERROR_SUCCESS);
    Error = RegQueryValueExW(Key, L"set", NULL, NULL, NULL, NULL);
    ok(Error == ERROR_FILE_NOT_FOUND, "%ls: the value is still there: %ld\n", Method, Error);
    CallOnly(L"DeleteValue", CreateArguments(L"DeleteValue", TestKey, L"set"), ERROR_FILE_NOT_FOUND);
    RegDeleteValueW(Key, L"set");
}

static
void
TestSet(HKEY Key)
{
    static const WCHAR Multi[] = L"one\0two\0", Empty[] = L"";
    static const BYTE Binary[] = { 2, 0xff };
    static const ULONGLONG Quad = 99999999999;
    static const DWORD Dword = 7;
    BSTR Items[2] = { SysAllocString(L"one"), SysAllocString(L"two") };
    VARIANT Value;
    LONG i;

    V_VT(&Value) = VT_I4;
    V_I4(&Value) = Dword;
    Set(Key, L"SetDWORDValue", L"uValue", &Value, REG_DWORD, &Dword, sizeof(Dword));
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(L"99999999999");
    Set(Key, L"SetQWORDValue", L"uValue", &Value, REG_QWORD, &Quad, sizeof(Quad));
    VariantClear(&Value);
    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = SysAllocString(L"%X%");
    Set(Key, L"SetStringValue", L"sValue", &Value, REG_SZ, L"%X%", 4 * sizeof(WCHAR));
    Set(Key, L"SetExpandedStringValue", L"sValue", &Value, REG_EXPAND_SZ, L"%X%", 4 * sizeof(WCHAR));
    VariantClear(&Value);
    V_VT(&Value) = VT_ARRAY | VT_BSTR;
    V_ARRAY(&Value) = SafeArrayCreateVector(VT_BSTR, 0, 2);
    for (i = 0; i < 2; i++)
    {
        SafeArrayPutElement(V_ARRAY(&Value), &i, Items[i]);
        SysFreeString(Items[i]);
    }
    Set(Key, L"SetMultiStringValue", L"sValue", &Value, REG_MULTI_SZ, Multi, sizeof(Multi));
    VariantClear(&Value);
    V_VT(&Value) = VT_ARRAY | VT_BSTR;
    V_ARRAY(&Value) = SafeArrayCreateVector(VT_BSTR, 0, 0);
    Set(Key, L"SetMultiStringValue", L"sValue", &Value, REG_MULTI_SZ, Empty, sizeof(Empty));
    VariantClear(&Value);
    V_VT(&Value) = VT_ARRAY | VT_UI1;
    V_ARRAY(&Value) = SafeArrayCreateVector(VT_UI1, 0, sizeof(Binary));
    for (i = 0; i < (LONG)sizeof(Binary); i++)
        SafeArrayPutElement(V_ARRAY(&Value), &i, (void *)&Binary[i]);
    Set(Key, L"SetBinaryValue", L"uValue", &Value, REG_BINARY, Binary, sizeof(Binary));
    VariantClear(&Value);
}

static
void
CheckAccess(const WCHAR *Key, LONG Required, LONG Expected, const WCHAR *Granted)
{
    IWbemClassObject *Arguments = CreateArguments(L"CheckAccess", Key, NULL), *Result;

    if (Arguments && Required)
        WmiPutLong(Arguments, L"uRequired", Required);
    Result = Call(L"CheckAccess", Arguments, Expected);
    CheckOutput(L"CheckAccess", Key, Result, L"bGranted", CIM_BOOLEAN, Granted);
    if (Result)
        IWbemClassObject_Release(Result);
}

static
void
TestKeys(void)
{
    static const WCHAR SubKey[] = L"Software\\LiberNTRegistryMethod\\one\\two";
    static const WCHAR Parent[] = L"Software\\LiberNTRegistryMethod\\one";
    static const WCHAR *const Methods[] = { L"CreateKey", L"DeleteKey", L"EnumKey", L"EnumValues", L"CheckAccess" };
    IWbemClassObject *Arguments, *Result;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Methods); i++)
    {
        if ((Arguments = CreateArguments(Methods[i], SubKey, NULL)))
            WmiPutLong(Arguments, L"hDefKey", 0x1234);
        CallOnly(Methods[i], Arguments, ERROR_INVALID_HANDLE);
    }
    CallOnly(L"CreateKey", CreateArguments(L"CreateKey", SubKey, NULL), ERROR_SUCCESS);
    CallOnly(L"CreateKey", CreateArguments(L"CreateKey", SubKey, NULL), ERROR_SUCCESS);
    Result = Call(L"EnumKey", CreateArguments(L"EnumKey", Parent, NULL), ERROR_SUCCESS);
    CheckOutput(L"EnumKey", Parent, Result, L"sNames", CIM_STRING | CIM_FLAG_ARRAY, L"[1] 'two'");
    if (Result)
        IWbemClassObject_Release(Result);
    Result = Call(L"EnumKey", CreateArguments(L"EnumKey", SubKey, NULL), ERROR_SUCCESS);
    CheckOutput(L"EnumKey", SubKey, Result, L"sNames", CIM_STRING | CIM_FLAG_ARRAY, L"null");
    if (Result)
        IWbemClassObject_Release(Result);
    Result = Call(L"EnumValues", CreateArguments(L"EnumValues", SubKey, NULL), ERROR_SUCCESS);
    CheckOutput(L"EnumValues", SubKey, Result, L"sNames", CIM_STRING | CIM_FLAG_ARRAY, L"null");
    CheckOutput(L"EnumValues", SubKey, Result, L"Types", CIM_SINT32 | CIM_FLAG_ARRAY, L"null");
    if (Result)
        IWbemClassObject_Release(Result);
    CallOnly(L"DeleteKey", CreateArguments(L"DeleteKey", Parent, NULL), ERROR_ACCESS_DENIED);
    CallOnly(L"DeleteKey", CreateArguments(L"DeleteKey", SubKey, NULL), ERROR_SUCCESS);
    CallOnly(L"DeleteKey", CreateArguments(L"DeleteKey", SubKey, NULL), ERROR_FILE_NOT_FOUND);
    CallOnly(L"DeleteKey", CreateArguments(L"DeleteKey", Parent, NULL), ERROR_SUCCESS);
    CallOnly(L"EnumKey", CreateArguments(L"EnumKey", MissingKey, NULL), ERROR_FILE_NOT_FOUND);
    CallOnly(L"EnumValues", CreateArguments(L"EnumValues", MissingKey, NULL), ERROR_FILE_NOT_FOUND);

    CheckAccess(TestKey, KEY_QUERY_VALUE, ERROR_SUCCESS, L"true");
    CheckAccess(TestKey, KEY_ALL_ACCESS, ERROR_SUCCESS, L"true");
    CheckAccess(TestKey, 0, ERROR_SUCCESS, L"true");
    CheckAccess(MissingKey, KEY_QUERY_VALUE, ERROR_FILE_NOT_FOUND, L"false");
}

START_TEST(RegistryMethod)
{
    static const WCHAR Multi[] = L"a\0bc\0", Expand[] = L"%SystemRoot%\\x";
    static const BYTE Binary[] = { 1, 2, 0xff };
    static const DWORD Dword = 0x89abcdef;
    static const ULONGLONG Quad = 0x89abcdef01234567;
    HKEY Key;
    LONG Error;
    HRESULT hr;

    hr = WmiInitialize();
    ok(SUCCEEDED(hr), "WmiInitialize returned 0x%08lx\n", hr);
    Services = WmiConnect(L"root\\default", &hr);
    ok(Services != NULL, "ConnectServer returned 0x%08lx\n", hr);
    if (!Services)
        return;
    Error = RegCreateKeyW(HKEY_CURRENT_USER, TestKey, &Key);
    ok(Error == ERROR_SUCCESS, "RegCreateKeyW returned %ld\n", Error);
    RegSetValueExW(Key, L"dword", 0, REG_DWORD, (const BYTE *)&Dword, sizeof(Dword));
    RegSetValueExW(Key, L"qword", 0, REG_QWORD, (const BYTE *)&Quad, sizeof(Quad));
    RegSetValueExW(Key, L"string", 0, REG_SZ, (const BYTE *)L"text", 5 * sizeof(WCHAR));
    RegSetValueExW(Key, L"empty string", 0, REG_SZ, NULL, 0);
    RegSetValueExW(Key, L"expand", 0, REG_EXPAND_SZ, (const BYTE *)Expand, sizeof(Expand));
    RegSetValueExW(Key, L"multi", 0, REG_MULTI_SZ, (const BYTE *)Multi, sizeof(Multi));
    RegSetValueExW(Key, L"empty multi", 0, REG_MULTI_SZ, NULL, 0);
    RegSetValueExW(Key, L"binary", 0, REG_BINARY, Binary, sizeof(Binary));
    RegSetValueExW(Key, L"empty binary", 0, REG_BINARY, NULL, 0);
    RegSetValueExW(Key, L"none", 0, REG_NONE, Binary, sizeof(Binary));

    TestGet();
    TestSet(Key);
    TestKeys();

    RegCloseKey(Key);
    RegDeleteKeyW(HKEY_CURRENT_USER, TestKey);
    IWbemServices_Release(Services);
}
