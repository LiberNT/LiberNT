/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test for CoRegisterActivationFilter
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#define USE_COM_CONTEXT_DEF
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>

DEFINE_GUID(CLSID_First, 0x6d1f5b0a, 0x3c52, 0x4a0e, 0x9b, 0x11, 0x20, 0x4f, 0x7a, 0x90, 0x5c, 0x01);
DEFINE_GUID(CLSID_Second, 0x6d1f5b0a, 0x3c52, 0x4a0e, 0x9b, 0x11, 0x20, 0x4f, 0x7a, 0x90, 0x5c, 0x02);
DEFINE_GUID(CLSID_Missing, 0x6d1f5b0a, 0x3c52, 0x4a0e, 0x9b, 0x11, 0x20, 0x4f, 0x7a, 0x90, 0x5c, 0x03);
DEFINE_GUID(CLSID_Emulated, 0x6d1f5b0a, 0x3c52, 0x4a0e, 0x9b, 0x11, 0x20, 0x4f, 0x7a, 0x90, 0x5c, 0x04);

#define EMULATED_KEY L"CLSID\\{6D1F5B0A-3C52-4A0E-9B11-204F7A905C04}"

typedef HRESULT (WINAPI *PCO_REGISTER_ACTIVATION_FILTER)(IActivationFilter *Filter);

enum { PASS, REPLACE, REPLACE_TWICE, REPLACE_EMULATED, NEST };

static PCO_REGISTER_ACTIVATION_FILTER Register;
static IActivationFilter Filter, OtherFilter;
static IClassFactory FirstFactory, SecondFactory;
static LONG References = 1, Queries;
static ULONG Calls, Mode;
static HRESULT FilterResult;
static DWORD LastType;
static CLSID Seen[4];
static BOOL ZeroReplacement;
static const CLSID NoClass;

static HRESULT WINAPI Filter_QueryInterface(IActivationFilter *This, REFIID Iid, void **Object)
{
    Queries++;
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Filter_AddRef(IActivationFilter *This)
{
    return InterlockedIncrement(&References);
}

static ULONG WINAPI Filter_Release(IActivationFilter *This)
{
    return InterlockedDecrement(&References);
}

static HRESULT WINAPI Filter_HandleActivation(IActivationFilter *This, DWORD Type, REFCLSID Class, CLSID *Replacement)
{
    IUnknown *Unknown = NULL;
    MULTI_QI Query = { &IID_IUnknown };
    HRESULT Result;

    ok(This == &Filter, "a filter that was refused was called\n");
    if (Calls < RTL_NUMBER_OF(Seen))
        Seen[Calls] = *Class;
    Calls++;
    LastType = Type;
    ZeroReplacement = ZeroReplacement && IsEqualGUID(Replacement, &NoClass);

    switch (Mode)
    {
        case REPLACE:
            *Replacement = CLSID_Second;
            break;

        case REPLACE_TWICE:
            if (IsEqualGUID(Class, &CLSID_First))
                *Replacement = CLSID_Missing;
            else if (IsEqualGUID(Class, &CLSID_Missing))
                *Replacement = CLSID_Second;
            break;

        case REPLACE_EMULATED:
            if (IsEqualGUID(Class, &CLSID_Second))
                *Replacement = CLSID_Emulated;
            break;

        case NEST:
            Result = CoCreateInstance(&CLSID_Second, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Unknown);
            ok(Result == CO_E_NOT_SUPPORTED, "CoCreateInstance gave %#lx\n", Result);
            Result = CoGetClassObject(&CLSID_Second, CLSCTX_INPROC_SERVER, NULL, &IID_IUnknown, (void **)&Unknown);
            ok(Result == CO_E_NOT_SUPPORTED, "CoGetClassObject gave %#lx\n", Result);
            Result = CoCreateInstanceEx(&CLSID_Second, NULL, CLSCTX_INPROC_SERVER, NULL, 1, &Query);
            ok(Result == CO_E_NOT_SUPPORTED, "CoCreateInstanceEx gave %#lx\n", Result);
            break;
    }
    return FilterResult;
}

static IActivationFilterVtbl FilterVtbl = { Filter_QueryInterface, Filter_AddRef, Filter_Release, Filter_HandleActivation };
static IActivationFilter Filter = { &FilterVtbl }, OtherFilter = { &FilterVtbl };

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *This, REFIID Iid, void **Object)
{
    *Object = IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IClassFactory) ? This : NULL;
    return *Object ? S_OK : E_NOINTERFACE;
}

static ULONG WINAPI Factory_AddRef(IClassFactory *This)
{
    return 2;
}

static ULONG WINAPI Factory_Release(IClassFactory *This)
{
    return 1;
}

static HRESULT WINAPI Factory_CreateInstance(IClassFactory *This, IUnknown *Outer, REFIID Iid, void **Object)
{
    *Object = This;
    return S_OK;
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *This, BOOL Lock)
{
    return S_OK;
}

static IClassFactoryVtbl FactoryVtbl = { Factory_QueryInterface, Factory_AddRef, Factory_Release, Factory_CreateInstance, Factory_LockServer };
static IClassFactory FirstFactory = { &FactoryVtbl }, SecondFactory = { &FactoryVtbl };

static void ActivateAs_(int Line, REFCLSID Class, REFCLSID Filtered, DWORD Context, HRESULT Expected, IClassFactory *Factory, ULONG ExpectedCalls)
{
    MULTI_QI Query = { &IID_IUnknown };
    IUnknown *Object;
    HRESULT Result;
    ULONG i;

    for (i = 0; i < 3; i++)
    {
        Calls = 0;
        LastType = ~0u;
        ZeroReplacement = TRUE;
        ZeroMemory(Seen, sizeof(Seen));
        Object = NULL;
        if (i == 0)
            Result = CoCreateInstance(Class, NULL, Context, &IID_IUnknown, (void **)&Object);
        else if (i == 1)
            Result = CoGetClassObject(Class, Context, NULL, &IID_IUnknown, (void **)&Object);
        else
            Result = CoCreateInstanceEx(Class, NULL, Context, NULL, 1, &Query), Object = Query.pItf;
        ok_(__FILE__, Line)(Result == Expected, "%lu: the activation gave %#lx, not %#lx\n", i, Result, Expected);
        ok_(__FILE__, Line)(Object == (IUnknown *)Factory, "%lu: the object is %p, not %p\n", i, Object, Factory);
        ok_(__FILE__, Line)(Calls == ExpectedCalls, "%lu: %lu calls, not %lu\n", i, Calls, ExpectedCalls);
        if (ExpectedCalls)
        {
            ok_(__FILE__, Line)(IsEqualGUID(&Seen[0], Filtered), "%lu: the filter got %s\n", i, wine_dbgstr_guid(&Seen[0]));
            ok_(__FILE__, Line)(LastType == ACTIVATIONTYPE_UNCATEGORIZED, "%lu: the type is %lu\n", i, LastType);
            ok_(__FILE__, Line)(ZeroReplacement, "%lu: the replacement was not zero\n", i);
        }
    }
}
#define Activate(Class, ...) ActivateAs_(__LINE__, Class, Class, __VA_ARGS__)

static DWORD WINAPI BareThread(PVOID Context)
{
    IUnknown *Object = NULL;
    HRESULT Result;

    Calls = 0;
    Result = CoCreateInstance(&CLSID_First, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Object);
    ok(Result == CO_E_NOTINITIALIZED, "an uninitialized thread got %#lx\n", Result);
    ok(Calls == 0, "an uninitialized thread made %lu calls\n", Calls);
    return 0;
}

static void TestTreatAs(void)
{
    static const WCHAR First[] = L"{6D1F5B0A-3C52-4A0E-9B11-204F7A905C01}";
    IUnknown *Object;
    HRESULT Result;
    HKEY Key;
    LONG Error;

    Error = RegCreateKeyExW(HKEY_CLASSES_ROOT, EMULATED_KEY L"\\TreatAs", 0, NULL, 0, KEY_WRITE, NULL, &Key, NULL);
    if (Error)
    {
        skip("The key cannot be created, error %ld\n", Error);
        return;
    }
    RegSetValueExW(Key, NULL, 0, REG_SZ, (const BYTE *)First, sizeof(First));
    RegCloseKey(Key);

    ActivateAs_(__LINE__, &CLSID_Emulated, &CLSID_First, CLSCTX_INPROC_SERVER, S_OK, &FirstFactory, 1);

    Mode = REPLACE_EMULATED;
    Calls = 0;
    ZeroMemory(Seen, sizeof(Seen));
    Object = NULL;
    Result = CoGetClassObject(&CLSID_Second, CLSCTX_INPROC_SERVER, NULL, &IID_IUnknown, (void **)&Object);
    ok(Result == S_OK, "the emulated replacement gave %#lx\n", Result);
    ok(Object == (IUnknown *)&FirstFactory, "the emulated replacement gave %p\n", Object);
    ok(Calls == 2, "the emulated replacement made %lu calls\n", Calls);
    ok(IsEqualGUID(&Seen[1], &CLSID_First), "the filter got %s\n", wine_dbgstr_guid(&Seen[1]));
    Mode = PASS;

    RegDeleteKeyW(HKEY_CLASSES_ROOT, EMULATED_KEY L"\\TreatAs");
    RegDeleteKeyW(HKEY_CLASSES_ROOT, EMULATED_KEY);
}

START_TEST(ActivationFilter)
{
    DWORD FirstCookie, SecondCookie;
    HANDLE Thread;
    HRESULT Result;

    Register = (PCO_REGISTER_ACTIVATION_FILTER)GetProcAddress(LoadLibraryW(L"combase.dll"), "CoRegisterActivationFilter");
    if (!Register)
    {
        skip("CoRegisterActivationFilter is missing\n");
        return;
    }

    Result = Register(NULL);
    ok(Result == E_INVALIDARG, "no filter gave %#lx\n", Result);
    Result = Register(&Filter);
    ok(Result == S_OK, "the first filter gave %#lx\n", Result);
    Result = Register(&OtherFilter);
    ok(Result == CO_E_NOT_SUPPORTED, "another filter gave %#lx\n", Result);
    Result = Register(&Filter);
    ok(Result == S_OK, "the same filter gave %#lx\n", Result);
    Result = Register(NULL);
    ok(Result == E_INVALIDARG, "no filter gave %#lx after the first one\n", Result);

    Thread = CreateThread(NULL, 0, BareThread, NULL, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);

    Result = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    ok(Result == S_OK, "CoInitializeEx gave %#lx\n", Result);
    CoRegisterClassObject(&CLSID_First, (IUnknown *)&FirstFactory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &FirstCookie);
    CoRegisterClassObject(&CLSID_Second, (IUnknown *)&SecondFactory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &SecondCookie);

    Activate(&CLSID_First, CLSCTX_INPROC_SERVER, S_OK, &FirstFactory, 1);
    Activate(&CLSID_Missing, CLSCTX_INPROC_SERVER, REGDB_E_CLASSNOTREG, NULL, 1);
    TestTreatAs();

    Mode = REPLACE;
    Activate(&CLSID_First, CLSCTX_INPROC_SERVER, S_OK, &SecondFactory, 2);
    ok(IsEqualGUID(&Seen[1], &CLSID_Second), "the second call got %s\n", wine_dbgstr_guid(&Seen[1]));
    Activate(&CLSID_Second, CLSCTX_INPROC_SERVER, S_OK, &SecondFactory, 1);
    Activate(&CLSID_Missing, CLSCTX_INPROC_SERVER, S_OK, &SecondFactory, 2);
    FilterResult = S_FALSE;
    Activate(&CLSID_First, CLSCTX_INPROC_SERVER, S_OK, &SecondFactory, 2);
    FilterResult = E_FAIL;
    Activate(&CLSID_First, CLSCTX_INPROC_SERVER, E_ACCESSDENIED, NULL, 1);

    Mode = PASS;
    Activate(&CLSID_First, CLSCTX_INPROC_SERVER, E_ACCESSDENIED, NULL, 1);
    Activate(&CLSID_Missing, CLSCTX_INPROC_SERVER, E_ACCESSDENIED, NULL, 1);
    FilterResult = S_OK;

    Mode = REPLACE_TWICE;
    Activate(&CLSID_First, CLSCTX_INPROC_SERVER, S_OK, &SecondFactory, 3);
    Mode = NEST;
    Activate(&CLSID_First, CLSCTX_INPROC_SERVER, S_OK, &FirstFactory, 1);
    Mode = PASS;
    Activate(&CLSID_First, CLSCTX_INPROC_SERVER, S_OK, &FirstFactory, 1);

    Calls = 0;
    Result = CoCreateInstance(&CLSID_First, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, NULL);
    ok(FAILED(Result) && Calls == 0, "no result pointer gave %#lx after %lu calls\n", Result, Calls);

    CoRevokeClassObject(FirstCookie);
    CoRevokeClassObject(SecondCookie);
    CoUninitialize();

    Result = Register(&OtherFilter);
    ok(Result == CO_E_NOT_SUPPORTED, "another filter gave %#lx after CoUninitialize\n", Result);
    ok(References == 1, "the filter has %ld references\n", References);
    ok(Queries == 0, "the filter was queried %ld times\n", Queries);
}
