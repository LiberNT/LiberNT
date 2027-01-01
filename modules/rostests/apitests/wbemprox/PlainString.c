/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test WMI values whose string has no length in front
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

typedef enum _TARGET
{
    ClassProperty,
    InstanceProperty,
    ClassQualifier,
    PropertyQualifier,
    ContextValue,
    TargetCount
} TARGET;

static const char *const TargetNames[TargetCount] =
{
    "class property", "instance property", "class qualifier", "property qualifier", "context value"
};

static IWbemClassObject *Class, *Instance;
static IWbemQualifierSet *ClassQualifiers, *PropertyQualifiers;
static IWbemContext *Context;

static HRESULT Put(TARGET Target, VARIANT *Value)
{
    switch (Target)
    {
        case ClassProperty:
            return IWbemClassObject_Put(Class, L"CommandLine", 0, Value, 0);
        case InstanceProperty:
            return IWbemClassObject_Put(Instance, L"CommandLine", 0, Value, 0);
        case ClassQualifier:
            return IWbemQualifierSet_Put(ClassQualifiers, L"PlainText", Value, 0);
        case PropertyQualifier:
            return IWbemQualifierSet_Put(PropertyQualifiers, L"PlainText", Value, 0);
        default:
            return IWbemContext_SetValue(Context, L"PlainText", 0, Value);
    }
}

static HRESULT Get(TARGET Target, VARIANT *Value)
{
    switch (Target)
    {
        case ClassProperty:
            return IWbemClassObject_Get(Class, L"CommandLine", 0, Value, NULL, NULL);
        case InstanceProperty:
            return IWbemClassObject_Get(Instance, L"CommandLine", 0, Value, NULL, NULL);
        case ClassQualifier:
            return IWbemQualifierSet_Get(ClassQualifiers, L"PlainText", 0, Value, NULL);
        case PropertyQualifier:
            return IWbemQualifierSet_Get(PropertyQualifiers, L"PlainText", 0, Value, NULL);
        default:
            return IWbemContext_GetValue(Context, L"PlainText", 0, Value);
    }
}

static void Check(TARGET Target, BSTR Text, ULONG Length, const WCHAR *Expected, ULONG Count)
{
    VARIANT Value;
    HRESULT hr;

    V_VT(&Value) = VT_BSTR;
    V_BSTR(&Value) = Text;
    hr = Put(Target, &Value);
    ok(hr == S_OK, "%s, length %lu: Put 0x%08lx\n", TargetNames[Target], Length, hr);

    VariantInit(&Value);
    hr = Get(Target, &Value);
    ok(hr == S_OK, "%s, length %lu: Get 0x%08lx\n", TargetNames[Target], Length, hr);
    ok(V_VT(&Value) == VT_BSTR, "%s, length %lu: type %u\n", TargetNames[Target], Length, V_VT(&Value));
    if (hr == S_OK && V_VT(&Value) == VT_BSTR)
        ok(V_BSTR(&Value) && SysStringLen(V_BSTR(&Value)) == Count &&
           !memcmp(V_BSTR(&Value), Expected, Count * sizeof(WCHAR)), "%s, length %lu: %s with length %u\n",
           TargetNames[Target], Length, wine_dbgstr_w(V_BSTR(&Value)), SysStringLen(V_BSTR(&Value)));
    VariantClear(&Value);
}

static void TestTarget(TARGET Target)
{
    static const ULONG Lengths[] = { 0, 4, 6, 20 };
    struct
    {
        ULONG Unused;
        ULONG Length;
        WCHAR Text[16];
    } Plain;
    BSTR Text;
    ULONG i;

    for (i = 0; i < _countof(Lengths); i++)
    {
        memset(&Plain, 0, sizeof(Plain));
        Plain.Length = Lengths[i];
        wcscpy(Plain.Text, L"C:\\");
        Check(Target, Plain.Text, Lengths[i], Plain.Text,
              Target == ContextValue ? Lengths[i] / sizeof(WCHAR) : wcslen(Plain.Text));
    }

    Text = SysAllocStringLen(L"ab\0cd", 5);
    ok(Text != NULL, "no memory\n");
    Check(Target, Text, 10, L"ab\0cd", Target == ContextValue ? 5 : 2);
    SysFreeString(Text);
}

START_TEST(PlainString)
{
    IWbemClassObject *Process = NULL;
    IWbemServices *Services;
    HRESULT hr;
    TARGET Target;

    hr = WmiInitialize();
    ok(hr == S_OK, "WmiInitialize 0x%08lx\n", hr);
    Services = WmiConnect(L"root\\cimv2", &hr);
    ok(Services != NULL, "WmiConnect 0x%08lx\n", hr);
    if (!Services)
        return;

    hr = WmiGetObject(Services, L"Win32_Process", &Process);
    ok(hr == S_OK, "GetObject 0x%08lx\n", hr);
    if (hr == S_OK)
        hr = IWbemClassObject_GetMethod(Process, L"Create", 0, &Class, NULL);
    ok(hr == S_OK, "GetMethod 0x%08lx\n", hr);
    if (hr == S_OK)
        hr = IWbemClassObject_SpawnInstance(Class, 0, &Instance);
    ok(hr == S_OK, "SpawnInstance 0x%08lx\n", hr);
    if (hr == S_OK)
        hr = IWbemClassObject_GetQualifierSet(Class, &ClassQualifiers);
    ok(hr == S_OK, "GetQualifierSet 0x%08lx\n", hr);
    if (hr == S_OK)
        hr = IWbemClassObject_GetPropertyQualifierSet(Class, L"CommandLine", &PropertyQualifiers);
    ok(hr == S_OK, "GetPropertyQualifierSet 0x%08lx\n", hr);
    if (hr == S_OK)
        hr = CoCreateInstance(&CLSID_WbemContext, NULL, CLSCTX_INPROC_SERVER, &IID_IWbemContext, (void **)&Context);
    ok(hr == S_OK, "CoCreateInstance 0x%08lx\n", hr);

    for (Target = 0; Target < TargetCount && hr == S_OK; Target++)
        TestTarget(Target);

    if (Context)
        IWbemContext_Release(Context);
    if (PropertyQualifiers)
        IWbemQualifierSet_Release(PropertyQualifiers);
    if (ClassQualifiers)
        IWbemQualifierSet_Release(ClassQualifiers);
    if (Instance)
        IWbemClassObject_Release(Instance);
    if (Class)
        IWbemClassObject_Release(Class);
    if (Process)
        IWbemClassObject_Release(Process);
    IWbemServices_Release(Services);
}
