/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the list of the WMI classes and the qualifiers of their members
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "wmitest.h"

static const WCHAR *const KnownClasses[] =
{
    L"Win32_Process", L"Win32_Service", L"Win32_OperatingSystem", L"Win32_ComputerSystem", L"Win32_LogicalDisk",
    L"Win32_BIOS", L"__Event", L"__InstanceCreationEvent"
};

typedef struct _TEST_SINK
{
    IWbemObjectSink IWbemObjectSink_iface;
    LONG Objects;
    LONG Process;
    LONG Finished;
    HRESULT Status;
    HANDLE Done;
} TEST_SINK;

static HRESULT WINAPI
Sink_QueryInterface(IWbemObjectSink *Iface, REFIID Iid, void **Result)
{
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IWbemObjectSink))
    {
        *Result = Iface;
        return S_OK;
    }
    *Result = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI
Sink_AddRef(IWbemObjectSink *Iface)
{
    return 2;
}

static ULONG WINAPI
Sink_Release(IWbemObjectSink *Iface)
{
    return 1;
}

static HRESULT WINAPI
Sink_Indicate(IWbemObjectSink *Iface, LONG Count, IWbemClassObject **Objects)
{
    TEST_SINK *Sink = CONTAINING_RECORD(Iface, TEST_SINK, IWbemObjectSink_iface);
    WCHAR Name[128];
    LONG i;

    for (i = 0; i < Count; i++)
    {
        InterlockedIncrement(&Sink->Objects);
        if (WmiGetString(Objects[i], L"__CLASS", Name, ARRAYSIZE(Name)) && !wcscmp(Name, L"Win32_Process"))
            InterlockedIncrement(&Sink->Process);
    }
    return S_OK;
}

static HRESULT WINAPI
Sink_SetStatus(IWbemObjectSink *Iface, LONG Flags, HRESULT Result, BSTR Parameter, IWbemClassObject *Object)
{
    TEST_SINK *Sink = CONTAINING_RECORD(Iface, TEST_SINK, IWbemObjectSink_iface);

    if (Flags == WBEM_STATUS_COMPLETE)
    {
        Sink->Status = Result;
        InterlockedIncrement(&Sink->Finished);
        SetEvent(Sink->Done);
    }
    return S_OK;
}

static IWbemObjectSinkVtbl SinkVtbl =
{
    Sink_QueryInterface, Sink_AddRef, Sink_Release, Sink_Indicate, Sink_SetStatus
};

static
LONG
CountClass(IWbemServices *Services, const WCHAR *Superclass, LONG Flags, const WCHAR *Name, LONG *Total)
{
    BSTR Super = Superclass ? SysAllocString(Superclass) : NULL;
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Class;
    LONG Found = 0, NotClasses = 0;
    WCHAR Text[128];
    ULONG Count;
    HRESULT hr;

    *Total = 0;
    hr = IWbemServices_CreateClassEnum(Services, Super, Flags | WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_FORWARD_ONLY,
                                       NULL, &Enum);
    SysFreeString(Super);
    ok(hr == S_OK, "%ls flags %lx: CreateClassEnum returned 0x%08lx\n", Superclass ? Superclass : L"-", Flags, hr);
    if (FAILED(hr))
        return 0;
    while ((hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Class, &Count)) == S_OK)
    {
        ++*Total;
        if (WmiGetLong(Class, L"__GENUS", 0) != WBEM_GENUS_CLASS)
            NotClasses++;
        if (WmiGetString(Class, L"__CLASS", Text, ARRAYSIZE(Text)) && !wcscmp(Text, Name))
            Found++;
        IWbemClassObject_Release(Class);
    }
    ok(hr == WBEM_S_FALSE, "%ls: the last Next returned 0x%08lx\n", Superclass ? Superclass : L"-", hr);
    ok(NotClasses == 0, "%ls: %ld objects are not classes\n", Superclass ? Superclass : L"-", NotClasses);
    IEnumWbemClassObject_Release(Enum);
    return Found;
}

static
void
CheckQualifier(IWbemClassObject *Class, const WCHAR *Property, const WCHAR *Name, const WCHAR *Expected)
{
    IWbemQualifierSet *Set = NULL;
    VARIANT Value;
    LONG Flavor = 0;
    BOOL Seen = FALSE;
    BSTR Found;
    HRESULT hr;

    hr = IWbemClassObject_GetPropertyQualifierSet(Class, Property, &Set);
    ok(hr == S_OK, "%ls: GetPropertyQualifierSet returned 0x%08lx\n", Property, hr);
    if (!Set)
        return;
    VariantInit(&Value);
    hr = IWbemQualifierSet_Get(Set, Name, 0, &Value, &Flavor);
    ok(hr == (Expected ? S_OK : WBEM_E_NOT_FOUND), "%ls %ls: Get returned 0x%08lx\n", Property, Name, hr);
    if (Expected && SUCCEEDED(hr))
    {
        if (V_VT(&Value) == VT_BOOL)
            ok(!wcscmp(Expected, V_BOOL(&Value) ? L"true" : L"false"), "%ls %ls: value %d\n", Property, Name,
               V_BOOL(&Value));
        else
            ok(V_VT(&Value) == VT_BSTR && !wcscmp(Expected, V_BSTR(&Value)), "%ls %ls: type %u value %ls\n", Property,
               Name, V_VT(&Value), V_VT(&Value) == VT_BSTR ? V_BSTR(&Value) : L"-");
    }
    VariantClear(&Value);
    hr = IWbemQualifierSet_BeginEnumeration(Set, 0);
    ok(hr == S_OK, "%ls: BeginEnumeration returned 0x%08lx\n", Property, hr);
    while (SUCCEEDED(hr) && (hr = IWbemQualifierSet_Next(Set, 0, &Found, NULL, NULL)) == S_OK)
    {
        if (!_wcsicmp(Found, Name))
            Seen = TRUE;
        SysFreeString(Found);
    }
    ok(hr == WBEM_S_NO_MORE_DATA, "%ls: the last Next returned 0x%08lx\n", Property, hr);
    ok(Seen == (Expected != NULL), "%ls: %ls listed %d\n", Property, Name, Seen);
    IWbemQualifierSet_EndEnumeration(Set);
    IWbemQualifierSet_Release(Set);
}

static
void
CheckParameters(IWbemClassObject *Class)
{
    static const struct
    {
        const WCHAR *Method;
        const WCHAR *Parameter;
        BOOL In;
        LONG Id;
    } Tests[] =
    {
        { L"Create", L"CommandLine", TRUE, 0 },
        { L"Create", L"CurrentDirectory", TRUE, 1 },
        { L"GetOwner", L"User", FALSE, 0 },
        { L"GetOwner", L"Domain", FALSE, 1 },
        { L"GetOwnerSid", L"Sid", FALSE, 0 },
        { L"Terminate", L"Reason", TRUE, 0 }
    };
    IWbemClassObject *In, *Out, *Signature;
    IWbemQualifierSet *Set;
    VARIANT Value;
    HRESULT hr;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        In = NULL;
        Out = NULL;
        hr = IWbemClassObject_GetMethod(Class, Tests[i].Method, 0, &In, &Out);
        ok(hr == S_OK, "%ls: GetMethod returned 0x%08lx\n", Tests[i].Method, hr);
        Signature = Tests[i].In ? In : Out;
        ok(Signature != NULL, "%ls: no signature\n", Tests[i].Method);
        if (Signature)
        {
            CheckQualifier(Signature, Tests[i].Parameter, L"In", Tests[i].In ? L"true" : NULL);
            CheckQualifier(Signature, Tests[i].Parameter, L"Out", Tests[i].In ? NULL : L"true");
            hr = IWbemClassObject_GetPropertyQualifierSet(Signature, Tests[i].Parameter, &Set);
            if (SUCCEEDED(hr))
            {
                VariantInit(&Value);
                hr = IWbemQualifierSet_Get(Set, L"ID", 0, &Value, NULL);
                ok(hr == S_OK && V_VT(&Value) == VT_I4 && V_I4(&Value) == Tests[i].Id,
                   "%ls %ls: ID 0x%08lx type %u value %ld\n", Tests[i].Method, Tests[i].Parameter, hr, V_VT(&Value),
                   V_I4(&Value));
                VariantClear(&Value);
                IWbemQualifierSet_Release(Set);
            }
        }
        if (In)
            IWbemClassObject_Release(In);
        if (Out)
            IWbemClassObject_Release(Out);
    }
}

static
void
CheckProcessClass(IWbemClassObject *Class)
{
    static const WCHAR *const Methods[] = { L"Create", L"Terminate", L"GetOwner", L"GetOwnerSid" };
    BOOL Seen[ARRAYSIZE(Methods)] = { FALSE };
    IWbemClassObject *Copy = NULL;
    BSTR Name;
    HRESULT hr;
    ULONG i;

    CheckQualifier(Class, L"Handle", L"key", L"true");
    CheckQualifier(Class, L"Handle", L"read", L"true");
    CheckQualifier(Class, L"Name", L"key", NULL);
    CheckQualifier(Class, L"Name", L"read", L"true");
    CheckQualifier(Class, L"Handle", L"CIMTYPE", L"string");
    CheckQualifier(Class, L"ProcessId", L"CIMTYPE", L"uint32");
    CheckQualifier(Class, L"CreationDate", L"CIMTYPE", L"datetime");
    CheckQualifier(Class, L"WorkingSetSize", L"CIMTYPE", L"uint64");

    hr = IWbemClassObject_BeginMethodEnumeration(Class, 0);
    ok(hr == S_OK, "BeginMethodEnumeration returned 0x%08lx\n", hr);
    while (SUCCEEDED(hr) && (hr = IWbemClassObject_NextMethod(Class, 0, &Name, NULL, NULL)) == S_OK)
    {
        for (i = 0; i < ARRAYSIZE(Methods); i++)
            if (!wcscmp(Name, Methods[i]))
                Seen[i] = TRUE;
        SysFreeString(Name);
    }
    ok(hr == WBEM_S_NO_MORE_DATA, "the last NextMethod returned 0x%08lx\n", hr);
    IWbemClassObject_EndMethodEnumeration(Class);
    for (i = 0; i < ARRAYSIZE(Methods); i++)
        ok(Seen[i], "the method %ls is not listed\n", Methods[i]);

    hr = IWbemClassObject_InheritsFrom(Class, L"Win32_Process");
    ok(hr == S_OK, "InheritsFrom Win32_Process returned 0x%08lx\n", hr);
    hr = IWbemClassObject_InheritsFrom(Class, L"Win32_Service");
    ok(hr == WBEM_S_FALSE, "InheritsFrom Win32_Service returned 0x%08lx\n", hr);
    hr = IWbemClassObject_Clone(Class, &Copy);
    ok(hr == S_OK, "Clone returned 0x%08lx\n", hr);
    if (Copy)
    {
        WmiCheckString(Copy, L"__CLASS", L"Win32_Process");
        CheckQualifier(Copy, L"Handle", L"key", L"true");
        IWbemClassObject_Release(Copy);
    }
}

START_TEST(ClassEnum)
{
    TEST_SINK Sink = { { &SinkVtbl } };
    IEnumWbemClassObject *Enum = NULL;
    IWbemClassObject *Class = NULL;
    IWbemServices *Services;
    BSTR Missing = SysAllocString(L"LiberNT_NoSuchClass");
    LONG Total, All, Found;
    ULONG Count, i;
    HRESULT hr;

    hr = WmiInitialize();
    ok(SUCCEEDED(hr), "WmiInitialize returned 0x%08lx\n", hr);
    Services = WmiConnect(L"root\\cimv2", &hr);
    ok(Services != NULL, "ConnectServer returned 0x%08lx\n", hr);
    if (!Services)
        return;
    for (i = 0; i < ARRAYSIZE(KnownClasses); i++)
    {
        Found = CountClass(Services, NULL, WBEM_FLAG_DEEP, KnownClasses[i], &All);
        ok(Found == 1, "%ls is listed %ld times among %ld classes\n", KnownClasses[i], Found, All);
    }
    Found = CountClass(Services, L"", WBEM_FLAG_DEEP, L"Win32_Process", &Total);
    ok(Found == 1 && Total == All, "empty name: %ld times, %ld classes, expected %ld\n", Found, Total, All);
    Found = CountClass(Services, L"Win32_Process", WBEM_FLAG_DEEP, L"Win32_Process", &Total);
    ok(Found == 0 && Total == 0, "Win32_Process: %ld times, %ld classes\n", Found, Total);
    Found = CountClass(Services, L"__Event", WBEM_FLAG_DEEP, L"__InstanceCreationEvent", &Total);
    ok(Found == 1, "__Event, deep: %ld times, %ld classes\n", Found, Total);
    Found = CountClass(Services, L"__Event", WBEM_FLAG_SHALLOW, L"__InstanceCreationEvent", &Total);
    ok(Found == 0, "__Event, shallow: %ld times, %ld classes\n", Found, Total);

    hr = IWbemServices_CreateClassEnum(Services, Missing, WBEM_FLAG_DEEP, NULL, &Enum);
    ok(hr == WBEM_E_INVALID_CLASS, "missing class: CreateClassEnum returned 0x%08lx\n", hr);
    ok(Enum == NULL, "missing class: enumerator %p\n", Enum);
    if (Enum)
    {
        hr = IEnumWbemClassObject_Next(Enum, WBEM_INFINITE, 1, &Class, &Count);
        ok(hr == WBEM_E_INVALID_CLASS, "missing class: Next returned 0x%08lx\n", hr);
        IEnumWbemClassObject_Release(Enum);
    }
    SysFreeString(Missing);

    hr = WmiGetObject(Services, L"Win32_Process", &Class);
    ok(hr == S_OK, "GetObject returned 0x%08lx\n", hr);
    if (Class)
    {
        CheckProcessClass(Class);
        CheckParameters(Class);
        IWbemClassObject_Release(Class);
    }

    Sink.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    hr = IWbemServices_CreateClassEnumAsync(Services, NULL, WBEM_FLAG_DEEP, NULL, &Sink.IWbemObjectSink_iface);
    ok(hr == S_OK, "CreateClassEnumAsync returned 0x%08lx\n", hr);
    if (SUCCEEDED(hr))
    {
        WaitForSingleObject(Sink.Done, INFINITE);
        ok(Sink.Status == S_OK, "asynchronous status 0x%08lx\n", Sink.Status);
        ok(Sink.Process == 1, "asynchronous: Win32_Process %ld times\n", Sink.Process);
        ok(Sink.Objects == All, "asynchronous: %ld classes, expected %ld\n", Sink.Objects, All);
        ok(Sink.Finished == 1, "asynchronous: finished %ld times\n", Sink.Finished);
    }
    CloseHandle(Sink.Done);
    IWbemServices_Release(Services);
}
