/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for the Antimalware Scan Interface
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <apitest.h>
#include <stdlib.h>
#include <objbase.h>
#include <initguid.h>
#include <amsi.h>

#define PROVIDER_COUNT 3
#define GUID_STRING_LENGTH 39
#define UNTOUCHED_RESULT ((AMSI_RESULT)0x5a5a5a)
#define UNTOUCHED_POINTER ((PVOID)0x77)
#define WAIT_LIMIT 30000

#define AMSI_KEY L"SOFTWARE\\Microsoft\\AMSI"
#define SCAN_KEY L"SOFTWARE\\Microsoft\\AMSI\\Providers"
#define NOTIFY_KEY L"SOFTWARE\\Microsoft\\AMSI\\Providers2"
#define CLASS_KEY L"SOFTWARE\\Classes\\CLSID"

#define IN_SCAN_LIST 1
#define IN_NOTIFY_LIST 2
#define IN_BOTH_LISTS 3

typedef HRESULT (WINAPI *CLASS_OBJECT_HANDLER)(REFCLSID, REFIID, LPVOID *);
typedef VOID (WINAPI *SET_CLASS_OBJECT_HANDLER)(CLASS_OBJECT_HANDLER);

static HRESULT (WINAPI *pAmsiInitialize)(LPCWSTR, HAMSICONTEXT *);
static void (WINAPI *pAmsiUninitialize)(HAMSICONTEXT);
static HRESULT (WINAPI *pAmsiOpenSession)(HAMSICONTEXT, HAMSISESSION *);
static void (WINAPI *pAmsiCloseSession)(HAMSICONTEXT, HAMSISESSION);
static HRESULT (WINAPI *pAmsiScanBuffer)(HAMSICONTEXT, PVOID, ULONG, LPCWSTR, HAMSISESSION, AMSI_RESULT *);
static HRESULT (WINAPI *pAmsiScanString)(HAMSICONTEXT, LPCWSTR, LPCWSTR, HAMSISESSION, AMSI_RESULT *);
static HRESULT (WINAPI *pAmsiNotifyOperation)(HAMSICONTEXT, PVOID, ULONG, LPCWSTR, AMSI_RESULT *);
static HRESULT (WINAPI *pDllGetClassObject)(REFCLSID, REFIID, LPVOID *);
static HRESULT (WINAPI *pDllCanUnloadNow)(void);
static HRESULT (WINAPI *pDllRegisterServer)(void);
static HRESULT (WINAPI *pDllUnregisterServer)(void);

typedef struct _TEST_PROVIDER
{
    IAntimalwareProvider2 IAntimalwareProvider2_iface;
    IClassFactory IClassFactory_iface;
    LONG References;
    WCHAR ClassName[GUID_STRING_LENGTH];
    CLSID ClassId;
    HRESULT CreateStatus;
    HRESULT Status;
    AMSI_RESULT Result;
    LONG Scans;
    LONG Notifications;
    LONG ClosedSessions;
    ULONGLONG LastClosedSession;
    IAmsiStream *LastStream;
    AMSI_RESULT LastInitialResult;
} TEST_PROVIDER;

static TEST_PROVIDER Providers[PROVIDER_COUNT];
static WCHAR ProviderPath[MAX_PATH];
static ULONG OtherScanProviders, OtherNotifyProviders;
static void (*OnScan)(IAmsiStream *Stream);
static WCHAR AppName[] = L"amsi_apitest";
static WCHAR ContentName[] = L"content";
static char Content[] = "some neutral text";

static TEST_PROVIDER *ProviderFromInterface(IAntimalwareProvider2 *Interface)
{
    return CONTAINING_RECORD(Interface, TEST_PROVIDER, IAntimalwareProvider2_iface);
}

static HRESULT STDMETHODCALLTYPE Provider_QueryInterface(IAntimalwareProvider2 *Interface, REFIID InterfaceId, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) &&
        !IsEqualIID(InterfaceId, &IID_IAntimalwareProvider) &&
        !IsEqualIID(InterfaceId, &IID_IAntimalwareProvider2))
        return E_NOINTERFACE;
    *Object = Interface;
    IAntimalwareProvider2_AddRef(Interface);
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Provider_AddRef(IAntimalwareProvider2 *Interface)
{
    return InterlockedIncrement(&ProviderFromInterface(Interface)->References);
}

static ULONG STDMETHODCALLTYPE Provider_Release(IAntimalwareProvider2 *Interface)
{
    return InterlockedDecrement(&ProviderFromInterface(Interface)->References);
}

static HRESULT STDMETHODCALLTYPE Provider_Scan(IAntimalwareProvider2 *Interface, IAmsiStream *Stream, AMSI_RESULT *Result)
{
    TEST_PROVIDER *Provider = ProviderFromInterface(Interface);

    InterlockedIncrement(&Provider->Scans);
    Provider->LastStream = Stream;
    Provider->LastInitialResult = *Result;
    if (OnScan)
        OnScan(Stream);
    *Result = Provider->Result;
    return Provider->Status;
}

static void STDMETHODCALLTYPE Provider_CloseSession(IAntimalwareProvider2 *Interface, ULONGLONG Session)
{
    TEST_PROVIDER *Provider = ProviderFromInterface(Interface);

    Provider->ClosedSessions++;
    Provider->LastClosedSession = Session;
}

static HRESULT STDMETHODCALLTYPE Provider_DisplayName(IAntimalwareProvider2 *Interface, LPWSTR *Name)
{
    *Name = NULL;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE Provider_Notify(IAntimalwareProvider2 *Interface, void *Buffer, ULONG Length, LPCWSTR Name, LPCWSTR Application, AMSI_RESULT *Result)
{
    TEST_PROVIDER *Provider = ProviderFromInterface(Interface);

    InterlockedIncrement(&Provider->Notifications);
    ok(Buffer == Content, "got buffer %p\n", Buffer);
    ok(Length == sizeof(Content), "got length %lu\n", Length);
    ok(Name == ContentName || !Name, "got name %p\n", Name);
    ok(Application && !wcscmp(Application, AppName), "got application %s\n", wine_dbgstr_w(Application));
    Provider->LastInitialResult = *Result;
    *Result = Provider->Result;
    return Provider->Status;
}

static const IAntimalwareProvider2Vtbl ProviderVtbl =
{
    Provider_QueryInterface,
    Provider_AddRef,
    Provider_Release,
    Provider_Scan,
    Provider_CloseSession,
    Provider_DisplayName,
    Provider_Notify
};

static HRESULT STDMETHODCALLTYPE Factory_QueryInterface(IClassFactory *Interface, REFIID InterfaceId, void **Object)
{
    *Object = NULL;
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) && !IsEqualIID(InterfaceId, &IID_IClassFactory))
        return E_NOINTERFACE;
    *Object = Interface;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Factory_AddRef(IClassFactory *Interface)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE Factory_Release(IClassFactory *Interface)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE Factory_CreateInstance(IClassFactory *Interface, IUnknown *Outer, REFIID InterfaceId, void **Object)
{
    TEST_PROVIDER *Provider = CONTAINING_RECORD(Interface, TEST_PROVIDER, IClassFactory_iface);

    *Object = NULL;
    if (FAILED(Provider->CreateStatus))
        return Provider->CreateStatus;
    return Provider_QueryInterface(&Provider->IAntimalwareProvider2_iface, InterfaceId, Object);
}

static HRESULT STDMETHODCALLTYPE Factory_LockServer(IClassFactory *Interface, BOOL Lock)
{
    return S_OK;
}

static const IClassFactoryVtbl FactoryVtbl =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_CreateInstance,
    Factory_LockServer
};

static HRESULT WINAPI GetTestClassObject(REFCLSID ClassId, REFIID InterfaceId, LPVOID *Object)
{
    ULONG i;

    for (i = 0; i < PROVIDER_COUNT; i++)
    {
        if (IsEqualCLSID(ClassId, &Providers[i].ClassId))
            return Factory_QueryInterface(&Providers[i].IClassFactory_iface, InterfaceId, Object);
    }
    return CLASS_E_CLASSNOTAVAILABLE;
}

static void ResetProviders(void)
{
    ULONG i;

    for (i = 0; i < PROVIDER_COUNT; i++)
    {
        Providers[i].CreateStatus = S_OK;
        Providers[i].Status = S_OK;
        Providers[i].Result = AMSI_RESULT_NOT_DETECTED;
        Providers[i].Scans = 0;
        Providers[i].Notifications = 0;
        Providers[i].ClosedSessions = 0;
        Providers[i].LastClosedSession = ~0ULL;
        Providers[i].LastStream = NULL;
        Providers[i].LastInitialResult = UNTOUCHED_RESULT;
    }
    OnScan = NULL;
}

static int __cdecl CompareProviders(const void *First, const void *Second)
{
    return _wcsicmp(((const TEST_PROVIDER *)First)->ClassName, ((const TEST_PROVIDER *)Second)->ClassName);
}

static BOOL RenewProviders(void)
{
    HRESULT Status;
    ULONG i;

    for (i = 0; i < PROVIDER_COUNT; i++)
    {
        Providers[i].IAntimalwareProvider2_iface.lpVtbl = &ProviderVtbl;
        Providers[i].IClassFactory_iface.lpVtbl = &FactoryVtbl;
        Providers[i].References = 0;
        Status = CoCreateGuid(&Providers[i].ClassId);
        ok(Status == S_OK, "CoCreateGuid returned 0x%08lx\n", Status);
        if (Status != S_OK)
            return FALSE;
        StringFromGUID2(&Providers[i].ClassId, Providers[i].ClassName, GUID_STRING_LENGTH);
    }
    qsort(Providers, PROVIDER_COUNT, sizeof(Providers[0]), CompareProviders);
    ResetProviders();
    return TRUE;
}

static LONG CreateOwnKey(LPCWSTR Parent, LPCWSTR Name, HKEY *Key)
{
    DWORD Disposition;
    HKEY ParentKey;
    LONG Error;

    *Key = NULL;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Parent, 0, KEY_CREATE_SUB_KEY, &ParentKey);
    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegCreateKeyExW(ParentKey, Name, 0, NULL, 0, KEY_ALL_ACCESS, NULL, Key, &Disposition);
    RegCloseKey(ParentKey);
    if (Error == ERROR_SUCCESS && Disposition != REG_CREATED_NEW_KEY)
    {
        RegCloseKey(*Key);
        *Key = NULL;
        Error = ERROR_ALREADY_EXISTS;
    }
    return Error;
}

static BOOL AddOwnKey(LPCWSTR Parent, LPCWSTR Name)
{
    HKEY Key;
    LONG Error = CreateOwnKey(Parent, Name, &Key);

    ok(Error == ERROR_SUCCESS, "cannot create %s in %s, error %ld\n", wine_dbgstr_w(Name), wine_dbgstr_w(Parent), Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    RegCloseKey(Key);
    return TRUE;
}

static void RemoveOwnKey(LPCWSTR Parent, LPCWSTR Name)
{
    HKEY ParentKey;
    LONG Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, Parent, 0, KEY_ALL_ACCESS, &ParentKey);

    if (Error == ERROR_SUCCESS)
    {
        Error = RegDeleteTreeW(ParentKey, Name);
        RegCloseKey(ParentKey);
    }
    ok(Error == ERROR_SUCCESS, "cannot delete %s in %s, error %ld\n", wine_dbgstr_w(Name), wine_dbgstr_w(Parent), Error);
}

static BOOL AddClass(TEST_PROVIDER *Provider, LPCWSTR Path, DWORD Type)
{
    HKEY Key, ServerKey;
    LONG Error = CreateOwnKey(CLASS_KEY, Provider->ClassName, &Key);

    ok(Error == ERROR_SUCCESS, "cannot create the class, error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    Error = RegCreateKeyExW(Key, L"InprocServer32", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &ServerKey, NULL);
    if (Error == ERROR_SUCCESS)
    {
        Error = RegSetValueExW(ServerKey, NULL, 0, Type, (const BYTE *)Path, (wcslen(Path) + 1) * sizeof(WCHAR));
        RegCloseKey(ServerKey);
    }
    RegCloseKey(Key);
    ok(Error == ERROR_SUCCESS, "cannot fill the class, error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        RemoveOwnKey(CLASS_KEY, Provider->ClassName);
    return Error == ERROR_SUCCESS;
}

static void RemoveProvider(TEST_PROVIDER *Provider, ULONG Lists)
{
    if (Lists & IN_NOTIFY_LIST)
        RemoveOwnKey(NOTIFY_KEY, Provider->ClassName);
    if (Lists & IN_SCAN_LIST)
        RemoveOwnKey(SCAN_KEY, Provider->ClassName);
    RemoveOwnKey(CLASS_KEY, Provider->ClassName);
}

static BOOL AddProvider(TEST_PROVIDER *Provider, ULONG Lists, LPCWSTR Path)
{
    if (!AddClass(Provider, Path, REG_SZ))
        return FALSE;
    if ((Lists & IN_SCAN_LIST) && !AddOwnKey(SCAN_KEY, Provider->ClassName))
    {
        RemoveProvider(Provider, 0);
        return FALSE;
    }
    if ((Lists & IN_NOTIFY_LIST) && !AddOwnKey(NOTIFY_KEY, Provider->ClassName))
    {
        RemoveProvider(Provider, Lists & IN_SCAN_LIST);
        return FALSE;
    }
    return TRUE;
}

static BOOL AddProviders(const ULONG *Lists)
{
    ULONG i;

    for (i = 0; i < PROVIDER_COUNT; i++)
    {
        if (!Lists[i] || AddProvider(&Providers[i], Lists[i], ProviderPath))
            continue;
        while (i--)
        {
            if (Lists[i])
                RemoveProvider(&Providers[i], Lists[i]);
        }
        return FALSE;
    }
    return TRUE;
}

static void RemoveProviders(const ULONG *Lists)
{
    ULONG i;

    for (i = 0; i < PROVIDER_COUNT; i++)
    {
        if (Lists[i])
            RemoveProvider(&Providers[i], Lists[i]);
        ok(Providers[i].References == 0, "provider %lu has %ld references left\n", i, Providers[i].References);
    }
}

static HAMSICONTEXT OpenContext(void)
{
    HAMSICONTEXT Context = NULL;
    HRESULT Result = pAmsiInitialize(AppName, &Context);

    ok(Result == S_OK, "AmsiInitialize returned 0x%08lx\n", Result);
    ok((Result == S_OK) == (Context != NULL), "got context %p\n", Context);
    return Result == S_OK ? Context : NULL;
}

static void TestExports(HMODULE Module)
{
    static const struct
    {
        const char *Name;
        WORD Ordinal;
    } Exports[] =
    {
        { "AmsiCloseSession", 1 },
        { "AmsiInitialize", 2 },
        { "AmsiNotifyOperation", 3 },
        { "AmsiOpenSession", 4 },
        { "AmsiScanBuffer", 5 },
        { "AmsiScanString", 6 },
        { "AmsiUninitialize", 10 },
        { "DllCanUnloadNow", 11 },
        { "DllGetClassObject", 12 },
        { "DllRegisterServer", 13 },
        { "DllUnregisterServer", 14 },
    };
    ULONG i;

    for (i = 0; i < _countof(Exports); i++)
    {
        FARPROC Procedure = GetProcAddress(Module, Exports[i].Name);

        ok(Procedure != NULL, "%s is missing\n", Exports[i].Name);
        ok(Procedure == GetProcAddress(Module, MAKEINTRESOURCEA(Exports[i].Ordinal)), "%s is not ordinal %u\n", Exports[i].Name, Exports[i].Ordinal);
    }
}

static void TestInvalidInitialize(void)
{
    static WCHAR LongName[32768];
    HAMSICONTEXT Context;
    HRESULT Result;
    ULONG i;

    for (i = 0; i < 32767; i++)
        LongName[i] = L'a';

    Context = UNTOUCHED_POINTER;
    Result = pAmsiInitialize(NULL, &Context);
    ok(Result == E_INVALIDARG, "no name: 0x%08lx\n", Result);
    ok(Context == UNTOUCHED_POINTER, "no name: context %p\n", Context);

    Result = pAmsiInitialize(AppName, NULL);
    ok(Result == E_INVALIDARG, "no context: 0x%08lx\n", Result);

    Result = pAmsiInitialize(L"", &Context);
    ok(Result == E_INVALIDARG, "empty name: 0x%08lx\n", Result);
    ok(Context == UNTOUCHED_POINTER, "empty name: context %p\n", Context);

    Result = pAmsiInitialize(LongName, &Context);
    ok(Result == E_INVALIDARG, "long name: 0x%08lx\n", Result);
    ok(Context == UNTOUCHED_POINTER, "long name: context %p\n", Context);

    pAmsiUninitialize(NULL);
}

static void TestNoProvider(void)
{
    HAMSICONTEXT Context = UNTOUCHED_POINTER;
    IAntimalware *Antimalware = UNTOUCHED_POINTER;
    HRESULT Result;

    if (OtherScanProviders || OtherNotifyProviders)
    {
        skip("Another provider is registered\n");
        return;
    }

    Result = pAmsiInitialize(AppName, &Context);
    ok(Result == HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS), "AmsiInitialize returned 0x%08lx\n", Result);
    ok(Context == UNTOUCHED_POINTER, "got context %p\n", Context);
    if (Result == S_OK)
        pAmsiUninitialize(Context);

    Result = CoCreateInstance(&CLSID_CAntimalware, NULL, CLSCTX_INPROC_SERVER, &IID_IAntimalware, (void **)&Antimalware);
    ok(Result == HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS), "CoCreateInstance returned 0x%08lx\n", Result);
    ok(Antimalware == NULL, "got object %p\n", Antimalware);
    if (Result == S_OK)
        IAntimalware_Release(Antimalware);
}

static void TestArguments(void)
{
    static const ULONG Lists[PROVIDER_COUNT] = { IN_BOTH_LISTS };
    static WCHAR LongestName[32767];
    static ULONG_PTR Empty[32];
    HAMSICONTEXT Context;
    HAMSISESSION Session;
    AMSI_RESULT Result;
    HRESULT Status;
    ULONG i;
    struct
    {
        const char *Name;
        BOOL PassContext;
        PVOID Buffer;
        ULONG Length;
        LPCWSTR ContentName;
        BOOL PassResult;
        HRESULT Expected;
    } Tests[] =
    {
        { "no context",                FALSE, Content, sizeof(Content), ContentName, TRUE,  E_INVALIDARG },
        { "no buffer and no length",   TRUE,  NULL,    0,               ContentName, TRUE,  E_INVALIDARG },
        { "no buffer",                 TRUE,  NULL,    sizeof(Content), ContentName, TRUE,  E_INVALIDARG },
        { "no length",                 TRUE,  Content, 0,               ContentName, TRUE,  E_INVALIDARG },
        { "no result",                 TRUE,  Content, sizeof(Content), ContentName, FALSE, E_INVALIDARG },
        { "no content name",           TRUE,  Content, sizeof(Content), NULL,        TRUE,  S_OK },
        { "everything",                TRUE,  Content, sizeof(Content), ContentName, TRUE,  S_OK },
    };

    if (!RenewProviders() || !AddProviders(Lists))
        return;

    for (i = 0; i < _countof(LongestName) - 1; i++)
        LongestName[i] = L'a';
    Context = NULL;
    Status = pAmsiInitialize(LongestName, &Context);
    ok(Status == S_OK, "longest name: 0x%08lx\n", Status);
    if (Status == S_OK)
        pAmsiUninitialize(Context);

    Context = OpenContext();
    if (!Context)
    {
        RemoveProviders(Lists);
        return;
    }

    for (i = 0; i < _countof(Tests); i++)
    {
        LONG Calls = Tests[i].Expected == S_OK;

        ResetProviders();
        Result = UNTOUCHED_RESULT;
        Providers[0].Result = AMSI_RESULT_DETECTED;
        Status = pAmsiScanBuffer(Tests[i].PassContext ? Context : NULL, Tests[i].Buffer, Tests[i].Length, Tests[i].ContentName, NULL, Tests[i].PassResult ? &Result : NULL);
        ok(Status == Tests[i].Expected, "scan, %s: 0x%08lx\n", Tests[i].Name, Status);
        ok(Result == (Calls ? AMSI_RESULT_DETECTED : UNTOUCHED_RESULT), "scan, %s: result 0x%x\n", Tests[i].Name, Result);
        ok(Providers[0].Scans == Calls, "scan, %s: %ld calls\n", Tests[i].Name, Providers[0].Scans);

        Result = UNTOUCHED_RESULT;
        Providers[0].LastInitialResult = UNTOUCHED_RESULT;
        if (Calls && !Tests[i].ContentName && OtherNotifyProviders)
        {
            skip("Another provider can refuse a missing content name\n");
            continue;
        }
        Status = pAmsiNotifyOperation(Tests[i].PassContext ? Context : NULL, Tests[i].Buffer, Tests[i].Length, Tests[i].ContentName, Tests[i].PassResult ? &Result : NULL);
        ok(Status == Tests[i].Expected, "notify, %s: 0x%08lx\n", Tests[i].Name, Status);
        ok(Result == (Calls ? AMSI_RESULT_DETECTED : UNTOUCHED_RESULT), "notify, %s: result 0x%x\n", Tests[i].Name, Result);
        ok(Providers[0].Notifications == Calls, "notify, %s: %ld calls\n", Tests[i].Name, Providers[0].Notifications);
    }

    ResetProviders();
    Result = UNTOUCHED_RESULT;
    Status = pAmsiScanString(Context, NULL, ContentName, NULL, &Result);
    ok(Status == E_INVALIDARG, "no string: 0x%08lx\n", Status);
    Status = pAmsiScanString(Context, L"", ContentName, NULL, &Result);
    ok(Status == E_INVALIDARG, "empty string: 0x%08lx\n", Status);
    Status = pAmsiScanString(NULL, L"text", ContentName, NULL, &Result);
    ok(Status == E_INVALIDARG, "string without context: 0x%08lx\n", Status);
    Status = pAmsiScanString(Context, L"text", ContentName, NULL, NULL);
    ok(Status == E_INVALIDARG, "string without result: 0x%08lx\n", Status);
    Status = pAmsiScanBuffer((HAMSICONTEXT)Empty, Content, sizeof(Content), ContentName, NULL, &Result);
    ok(Status == E_INVALIDARG, "empty context: 0x%08lx\n", Status);
    Status = pAmsiOpenSession((HAMSICONTEXT)Empty, &Session);
    ok(Status == E_INVALIDARG, "session, empty context: 0x%08lx\n", Status);
    ok(Result == UNTOUCHED_RESULT, "result is 0x%x\n", Result);
    ok(Providers[0].Scans == 0, "%ld calls\n", Providers[0].Scans);

    Session = UNTOUCHED_POINTER;
    Status = pAmsiOpenSession(NULL, &Session);
    ok(Status == E_INVALIDARG, "session without context: 0x%08lx\n", Status);
    ok(Session == UNTOUCHED_POINTER, "got session %p\n", Session);
    Status = pAmsiOpenSession(Context, NULL);
    ok(Status == E_INVALIDARG, "no session: 0x%08lx\n", Status);

    pAmsiUninitialize(Context);
    RemoveProviders(Lists);
}

static void TestSessions(void)
{
    static const ULONG Lists[PROVIDER_COUNT] = { IN_BOTH_LISTS, IN_SCAN_LIST, IN_NOTIFY_LIST };
    HAMSICONTEXT Context, OtherContext;
    HAMSISESSION Sessions[3] = { NULL };
    HRESULT Status;
    ULONG i;

    if (!RenewProviders() || !AddProviders(Lists))
        return;
    Context = OpenContext();
    OtherContext = OpenContext();
    if (Context && OtherContext)
    {
        for (i = 0; i < _countof(Sessions); i++)
        {
            Status = pAmsiOpenSession(i == 2 ? OtherContext : Context, &Sessions[i]);
            ok(Status == S_OK, "session %lu: 0x%08lx\n", i, Status);
            ok(Sessions[i] != NULL, "session %lu is null\n", i);
        }
        ok(Sessions[0] != Sessions[1], "both sessions are %p\n", Sessions[0]);

        pAmsiCloseSession(Context, Sessions[0]);
        for (i = 0; i < 2; i++)
        {
            ok(Providers[i].ClosedSessions == 1, "provider %lu: %ld sessions closed\n", i, Providers[i].ClosedSessions);
            ok(Providers[i].LastClosedSession == (ULONG_PTR)Sessions[0], "provider %lu: session 0x%I64x closed\n", i, Providers[i].LastClosedSession);
        }
        ok(Providers[2].ClosedSessions == 0, "%ld sessions closed\n", Providers[2].ClosedSessions);

        pAmsiCloseSession(Context, NULL);
        ok(Providers[0].ClosedSessions == 2, "%ld sessions closed\n", Providers[0].ClosedSessions);
        ok(Providers[0].LastClosedSession == 0, "session 0x%I64x closed\n", Providers[0].LastClosedSession);
    }
    if (Context)
        pAmsiUninitialize(Context);
    ok(Providers[0].ClosedSessions <= 2, "%ld sessions closed\n", Providers[0].ClosedSessions);
    if (OtherContext)
        pAmsiUninitialize(OtherContext);
    RemoveProviders(Lists);
}

static HAMSISESSION ExpectedSession;
static LPCWSTR ExpectedName;
static const void *ExpectedAddress;
static ULONG ExpectedSize;

static void CheckString(IAmsiStream *Stream, AMSI_ATTRIBUTE Attribute, LPCWSTR Expected)
{
    ULONG Needed = (wcslen(Expected) + 1) * sizeof(WCHAR), Returned = 0x55;
    WCHAR Buffer[64];
    HRESULT Status;

    Status = IAmsiStream_GetAttribute(Stream, Attribute, 0, NULL, &Returned);
    ok(Status == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "attribute %d: 0x%08lx\n", Attribute, Status);
    ok(Returned == Needed, "attribute %d: size %lu\n", Attribute, Returned);

    Buffer[0] = 0x5a5a;
    Returned = 0x55;
    Status = IAmsiStream_GetAttribute(Stream, Attribute, Needed - 1, (unsigned char *)Buffer, &Returned);
    ok(Status == HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER), "attribute %d, small buffer: 0x%08lx\n", Attribute, Status);
    ok(Returned == Needed, "attribute %d, small buffer: size %lu\n", Attribute, Returned);
    ok(Buffer[0] == 0x5a5a, "attribute %d, small buffer: 0x%x written\n", Attribute, Buffer[0]);

    Status = IAmsiStream_GetAttribute(Stream, Attribute, sizeof(Buffer), (unsigned char *)Buffer, &Returned);
    ok(Status == S_OK, "attribute %d, large buffer: 0x%08lx\n", Attribute, Status);
    ok(Returned == Needed, "attribute %d, large buffer: size %lu\n", Attribute, Returned);
    if (Status == S_OK)
        ok(!wcscmp(Buffer, Expected), "attribute %d is %s\n", Attribute, wine_dbgstr_w(Buffer));

    Status = IAmsiStream_GetAttribute(Stream, Attribute, Needed, NULL, &Returned);
    ok(Status == E_INVALIDARG, "attribute %d, no buffer: 0x%08lx\n", Attribute, Status);
    ok(Returned == 0, "attribute %d, no buffer: size %lu\n", Attribute, Returned);
}

static void CheckValue(IAmsiStream *Stream, AMSI_ATTRIBUTE Attribute, const void *Expected, ULONG Needed)
{
    unsigned char Buffer[16];
    HRESULT Status;
    ULONG Returned, Size;

    for (Size = 0; Size <= sizeof(Buffer); Size++)
    {
        HRESULT ExpectedStatus = Size == Needed ? S_OK : E_INVALIDARG;

        memset(Buffer, 0x5a, sizeof(Buffer));
        Returned = 0x55;
        Status = IAmsiStream_GetAttribute(Stream, Attribute, Size, Buffer, &Returned);
        ok(Status == ExpectedStatus, "attribute %d, size %lu: 0x%08lx\n", Attribute, Size, Status);
        ok(Returned == (Size == Needed ? Needed : 0), "attribute %d, size %lu: %lu returned\n", Attribute, Size, Returned);
        if (Size == Needed)
            ok(!memcmp(Buffer, Expected, Needed), "attribute %d has a wrong value\n", Attribute);
        else
            ok(Buffer[0] == 0x5a, "attribute %d, size %lu: 0x%x written\n", Attribute, Size, Buffer[0]);
    }

    Returned = 0x55;
    Status = IAmsiStream_GetAttribute(Stream, Attribute, Needed, NULL, &Returned);
    ok(Status == E_INVALIDARG, "attribute %d, no buffer: 0x%08lx\n", Attribute, Status);
    ok(Returned == 0, "attribute %d, no buffer: %lu returned\n", Attribute, Returned);
}

static void CheckStream(IAmsiStream *Stream)
{
    static const AMSI_ATTRIBUTE Unsupported[] =
    {
        -1,
        AMSI_ATTRIBUTE_REDIRECT_CHAIN_SIZE,
        AMSI_ATTRIBUTE_REDIRECT_CHAIN_ADDRESS,
        AMSI_ATTRIBUTE_ALL_SIZE,
        AMSI_ATTRIBUTE_ALL_ADDRESS,
        AMSI_ATTRIBUTE_QUIET,
        10
    };
    ULONGLONG Size = ExpectedSize;
    unsigned char Buffer[16];
    IUnknown *Object;
    HRESULT Status;
    ULONG Returned, i;

    Status = IAmsiStream_QueryInterface(Stream, &IID_IAmsiStream, (void **)&Object);
    ok(Status == S_OK, "QueryInterface returned 0x%08lx\n", Status);
    if (Status == S_OK)
        IUnknown_Release(Object);
    Status = IAmsiStream_QueryInterface(Stream, &IID_IStream, (void **)&Object);
    ok(Status == E_NOINTERFACE, "QueryInterface returned 0x%08lx\n", Status);

    CheckString(Stream, AMSI_ATTRIBUTE_APP_NAME, AppName);
    if (ExpectedName)
    {
        CheckString(Stream, AMSI_ATTRIBUTE_CONTENT_NAME, ExpectedName);
    }
    else
    {
        Returned = 0x55;
        Status = IAmsiStream_GetAttribute(Stream, AMSI_ATTRIBUTE_CONTENT_NAME, sizeof(Buffer), Buffer, &Returned);
        ok(Status == HRESULT_FROM_WIN32(ERROR_NOT_FOUND), "missing name: 0x%08lx\n", Status);
        ok(Returned == 0, "missing name: size %lu\n", Returned);
    }
    CheckValue(Stream, AMSI_ATTRIBUTE_CONTENT_SIZE, &Size, sizeof(Size));
    CheckValue(Stream, AMSI_ATTRIBUTE_CONTENT_ADDRESS, &ExpectedAddress, sizeof(ExpectedAddress));
    CheckValue(Stream, AMSI_ATTRIBUTE_SESSION, &ExpectedSession, sizeof(ExpectedSession));

    for (i = 0; i < _countof(Unsupported); i++)
    {
        Returned = 0x55;
        Status = IAmsiStream_GetAttribute(Stream, Unsupported[i], sizeof(Buffer), Buffer, &Returned);
        ok(Status == E_NOTIMPL, "attribute %d: 0x%08lx\n", Unsupported[i], Status);
        ok(Returned == 0, "attribute %d: size %lu\n", Unsupported[i], Returned);
    }
    Status = IAmsiStream_GetAttribute(Stream, AMSI_ATTRIBUTE_CONTENT_SIZE, sizeof(Size), Buffer, NULL);
    ok(Status == E_INVALIDARG, "no returned size: 0x%08lx\n", Status);

    Returned = 0x55;
    Status = IAmsiStream_Read(Stream, 0, 4, Buffer, &Returned);
    ok(Status == E_NOTIMPL, "Read returned 0x%08lx\n", Status);
    ok(Returned == 0x55, "Read returned %lu bytes\n", Returned);
}

static void TestStream(void)
{
    static const ULONG Lists[PROVIDER_COUNT] = { IN_SCAN_LIST };
    static const WCHAR String[] = L"some neutral string";
    HAMSICONTEXT Context;
    AMSI_RESULT Result;
    HRESULT Status;

    if (!RenewProviders() || !AddProviders(Lists))
        return;
    Context = OpenContext();
    if (Context)
    {
        OnScan = CheckStream;
        ExpectedAddress = Content;
        ExpectedSize = sizeof(Content);
        ExpectedName = NULL;
        ExpectedSession = NULL;
        Status = pAmsiScanBuffer(Context, Content, sizeof(Content), NULL, NULL, &Result);
        ok(Status == S_OK, "AmsiScanBuffer returned 0x%08lx\n", Status);

        ExpectedName = ContentName;
        Status = pAmsiOpenSession(Context, &ExpectedSession);
        ok(Status == S_OK, "AmsiOpenSession returned 0x%08lx\n", Status);
        Status = pAmsiScanBuffer(Context, Content, sizeof(Content), ContentName, ExpectedSession, &Result);
        ok(Status == S_OK, "AmsiScanBuffer returned 0x%08lx\n", Status);

        ExpectedAddress = String;
        ExpectedSize = sizeof(String) - sizeof(WCHAR);
        ExpectedName = L"";
        Status = pAmsiScanString(Context, String, L"", ExpectedSession, &Result);
        ok(Status == S_OK, "AmsiScanString returned 0x%08lx\n", Status);
        ok(Providers[0].Scans == 3, "%ld calls\n", Providers[0].Scans);
        ok(Providers[0].LastInitialResult == AMSI_RESULT_CLEAN, "initial result is 0x%x\n", Providers[0].LastInitialResult);
        pAmsiUninitialize(Context);
    }
    RemoveProviders(Lists);
}

static void TestResults(void)
{
    static const ULONG Lists[PROVIDER_COUNT] = { IN_BOTH_LISTS, IN_BOTH_LISTS, IN_BOTH_LISTS };
    static const struct
    {
        struct
        {
            HRESULT Status;
            LONG Result;
        } Provider[PROVIDER_COUNT];
        HRESULT Status;
        LONG Result;
        ULONG Calls;
        BOOL Alone;
    } Tests[] =
    {
        { { { S_OK, 1 },            { S_OK, 1 },             { S_OK, 1 } },            S_OK,          1,      3, FALSE },
        { { { S_OK, 1 },            { S_OK, 5 },             { S_OK, 3 } },            S_OK,          5,      3, FALSE },
        { { { S_OK, 0x4000 },       { S_OK, 1 },             { S_OK, 1 } },            S_OK,          0x4000, 3, FALSE },
        { { { S_OK, 0x7fff },       { S_OK, 1 },             { S_OK, 1 } },            S_OK,          0x7fff, 3, FALSE },
        { { { S_OK, 1 },            { S_OK, 0x8000 },        { S_OK, 1 } },            S_OK,          0x8000, 2, FALSE },
        { { { S_OK, 0x9000 },       { S_OK, 0x8000 },        { S_OK, 1 } },            S_OK,          0x9000, 1, FALSE },
        { { { S_OK, 1 },            { S_OK, 0x4000 },        { S_OK, 0x8000 } },       S_OK,          0x8000, 3, FALSE },
        { { { E_FAIL, 1 },          { S_OK, 0x8000 },        { S_OK, 1 } },            S_OK,          0x8000, 2, FALSE },
        { { { S_OK, 5 },            { S_OK, 1 },             { E_FAIL, 0x8000 } },     S_OK,          5,      3, FALSE },
        { { { S_FALSE, 0x8000 },    { S_OK, 5 },             { S_OK, 1 } },            S_OK,          5,      3, FALSE },
        { { { S_OK, -1 },           { S_OK, 1 },             { S_OK, -5 } },           S_OK,          1,      3, FALSE },
        { { { S_OK, 0 },            { S_OK, 0 },             { S_OK, 0 } },            S_OK,          0,      3, TRUE },
        { { { S_OK, 0 },            { S_OK, 1 },             { S_OK, 0 } },            S_OK,          1,      3, TRUE },
        { { { E_FAIL, 0x8000 },     { E_OUTOFMEMORY, 1 },    { E_ACCESSDENIED, 0 } },  E_ACCESSDENIED, 1,     3, TRUE },
        { { { E_FAIL, 0 },          { E_FAIL, 0 },           { S_FALSE, 0x8000 } },    S_FALSE,       1,      3, TRUE },
        { { { S_OK, -1 },           { E_FAIL, 1 },           { S_OK, -1 } },           S_OK,          1,      3, TRUE },
        { { { S_OK, -1 },           { S_OK, -1 },            { E_FAIL, 1 } },          E_FAIL,        1,      3, TRUE },
    };
    HAMSICONTEXT Context;
    AMSI_RESULT Result;
    HRESULT Status;
    ULONG i, j;

    if (!RenewProviders() || !AddProviders(Lists))
        return;
    Context = OpenContext();
    if (!Context)
    {
        RemoveProviders(Lists);
        return;
    }

    for (i = 0; i < _countof(Tests); i++)
    {
        if (Tests[i].Alone && (OtherScanProviders || OtherNotifyProviders))
        {
            skip("Case %lu: another provider is registered\n", i);
            continue;
        }

        ResetProviders();
        for (j = 0; j < PROVIDER_COUNT; j++)
        {
            Providers[j].Status = Tests[i].Provider[j].Status;
            Providers[j].Result = (AMSI_RESULT)Tests[i].Provider[j].Result;
        }

        Result = UNTOUCHED_RESULT;
        Status = pAmsiScanBuffer(Context, Content, sizeof(Content), ContentName, NULL, &Result);
        ok(Status == Tests[i].Status, "scan %lu: 0x%08lx\n", i, Status);
        ok((LONG)Result == Tests[i].Result, "scan %lu: result 0x%x\n", i, Result);

        Result = UNTOUCHED_RESULT;
        Status = pAmsiNotifyOperation(Context, Content, sizeof(Content), ContentName, &Result);
        ok(Status == Tests[i].Status, "notify %lu: 0x%08lx\n", i, Status);
        ok((LONG)Result == Tests[i].Result, "notify %lu: result 0x%x\n", i, Result);

        for (j = 0; j < PROVIDER_COUNT; j++)
        {
            ok(Providers[j].Scans == (j < Tests[i].Calls), "scan %lu: provider %lu called %ld times\n", i, j, Providers[j].Scans);
            ok(Providers[j].Notifications == (j < Tests[i].Calls), "notify %lu: provider %lu called %ld times\n", i, j, Providers[j].Notifications);
        }
    }

    pAmsiUninitialize(Context);
    RemoveProviders(Lists);
}

static void TestLists(void)
{
    static const ULONG Mixed[PROVIDER_COUNT] = { IN_NOTIFY_LIST, IN_SCAN_LIST };
    static const ULONG NotifyOnly[PROVIDER_COUNT] = { IN_NOTIFY_LIST };
    static const ULONG ScanOnly[PROVIDER_COUNT] = { IN_SCAN_LIST };
    HAMSICONTEXT Context;
    AMSI_RESULT Result;
    HRESULT Status;
    BOOL Renewed;

    Renewed = RenewProviders();
    Providers[0].Result = Providers[1].Result = AMSI_RESULT_DETECTED;
    if (Renewed && AddProviders(Mixed))
    {
        Context = OpenContext();
        if (Context)
        {
            Status = pAmsiScanBuffer(Context, Content, sizeof(Content), ContentName, NULL, &Result);
            ok(Status == S_OK && Result == AMSI_RESULT_DETECTED, "scan: 0x%08lx, result 0x%x\n", Status, Result);
            ok(Providers[0].Scans == 0 && Providers[1].Scans == 1, "scan: %ld and %ld calls\n", Providers[0].Scans, Providers[1].Scans);
            Status = pAmsiNotifyOperation(Context, Content, sizeof(Content), ContentName, &Result);
            ok(Status == S_OK && Result == AMSI_RESULT_DETECTED, "notify: 0x%08lx, result 0x%x\n", Status, Result);
            ok(Providers[0].Notifications == 1 && Providers[1].Notifications == 0, "notify: %ld and %ld calls\n", Providers[0].Notifications, Providers[1].Notifications);
            pAmsiUninitialize(Context);
        }
        RemoveProviders(Mixed);
    }

    if (OtherScanProviders || OtherNotifyProviders)
    {
        skip("Another provider is registered\n");
        return;
    }

    Renewed = RenewProviders();
    Providers[0].Result = AMSI_RESULT_DETECTED;
    if (Renewed && AddProviders(NotifyOnly))
    {
        Context = OpenContext();
        if (Context)
        {
            Status = pAmsiScanBuffer(Context, Content, sizeof(Content), ContentName, NULL, &Result);
            ok(Status == S_OK && Result == AMSI_RESULT_DETECTED, "scan: 0x%08lx, result 0x%x\n", Status, Result);
            ok(Providers[0].Scans == 1, "scan: %ld calls\n", Providers[0].Scans);
            pAmsiCloseSession(Context, (HAMSISESSION)1);
            ok(Providers[0].ClosedSessions == 0, "%ld sessions closed\n", Providers[0].ClosedSessions);
            pAmsiUninitialize(Context);
        }
        RemoveProviders(NotifyOnly);
    }

    Renewed = RenewProviders();
    Providers[0].Result = AMSI_RESULT_DETECTED;
    if (Renewed && AddProviders(ScanOnly))
    {
        Context = OpenContext();
        if (Context)
        {
            Result = UNTOUCHED_RESULT;
            Status = pAmsiNotifyOperation(Context, Content, sizeof(Content), ContentName, &Result);
            ok(Status == S_OK && Result == AMSI_RESULT_NOT_DETECTED, "notify: 0x%08lx, result 0x%x\n", Status, Result);
            ok(Providers[0].Notifications == 0, "notify: %ld calls\n", Providers[0].Notifications);
            pAmsiUninitialize(Context);
        }
        RemoveProviders(ScanOnly);
    }
}

static void TestBrokenProviders(void)
{
    WCHAR InvalidName[40] = { 0 };
    HAMSICONTEXT Context;
    AMSI_RESULT Result;
    BOOL HasInvalid, HasMissing, HasFailing = FALSE, HasWorking = FALSE;
    HRESULT Status;

    if (!RenewProviders())
        return;
    Providers[1].CreateStatus = E_OUTOFMEMORY;
    Providers[2].Result = AMSI_RESULT_DETECTED;
    _snwprintf(InvalidName, _countof(InvalidName) - 1, L"not a class %lu", GetCurrentProcessId());

    HasInvalid = AddOwnKey(SCAN_KEY, InvalidName);
    HasMissing = HasInvalid && AddProvider(&Providers[0], IN_BOTH_LISTS, L"C:\\amsi_apitest_missing\\missing.dll");
    HasFailing = HasMissing && AddProvider(&Providers[1], IN_BOTH_LISTS, ProviderPath);
    if (HasFailing)
    {
        if (OtherScanProviders || OtherNotifyProviders)
        {
            skip("Another provider is registered\n");
        }
        else
        {
            Context = UNTOUCHED_POINTER;
            Status = pAmsiInitialize(AppName, &Context);
            ok(Status == HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS), "AmsiInitialize returned 0x%08lx\n", Status);
            ok(Context == UNTOUCHED_POINTER, "got context %p\n", Context);
            if (Status == S_OK)
                pAmsiUninitialize(Context);
        }
        HasWorking = AddProvider(&Providers[2], IN_BOTH_LISTS, ProviderPath);
    }
    if (HasWorking)
    {
        Context = OpenContext();
        if (Context)
        {
            Status = pAmsiScanBuffer(Context, Content, sizeof(Content), ContentName, NULL, &Result);
            ok(Status == S_OK && Result == AMSI_RESULT_DETECTED, "scan: 0x%08lx, result 0x%x\n", Status, Result);
            ok(Providers[0].Scans == 0 && Providers[1].Scans == 0 && Providers[2].Scans == 1, "%ld, %ld and %ld calls\n", Providers[0].Scans, Providers[1].Scans, Providers[2].Scans);
            pAmsiUninitialize(Context);
        }
        RemoveProvider(&Providers[2], IN_BOTH_LISTS);
    }
    if (HasFailing)
        RemoveProvider(&Providers[1], IN_BOTH_LISTS);
    if (HasMissing)
        RemoveProvider(&Providers[0], IN_BOTH_LISTS);
    if (HasInvalid)
        RemoveOwnKey(SCAN_KEY, InvalidName);
}

static void TestPaths(void)
{
    static const struct
    {
        const char *Name;
        LPCWSTR Format;
        DWORD Type;
        BOOL IsLoaded;
    } Tests[] =
    {
        { "quoted path", L"\"%s%s\"", REG_SZ, TRUE },
        { "path after a space", L" %s%s", REG_SZ, TRUE },
        { "system variable", L"%%SystemDrive%%%.0s%s", REG_SZ, TRUE },
        { "expandable system variable", L"%%SystemDrive%%%.0s%s", REG_EXPAND_SZ, TRUE },
        { "quoted system variable", L"\"%%SystemDrive%%%.0s%s\"", REG_EXPAND_SZ, TRUE },
        { "variable of this process", L"%%AMSI_APITEST_DRIVE%%%.0s%s", REG_SZ, FALSE },
        { "expandable variable of this process", L"%%AMSI_APITEST_DRIVE%%%.0s%s", REG_EXPAND_SZ, FALSE },
    };
    WCHAR Drive[3] = { 0 }, SystemDrive[3], Path[MAX_PATH + 32] = { 0 };
    HAMSICONTEXT Context;
    AMSI_RESULT Result;
    HRESULT Status;
    ULONG i;

    Drive[0] = ProviderPath[0];
    Drive[1] = ProviderPath[1];
    if (GetEnvironmentVariableW(L"SystemDrive", SystemDrive, _countof(SystemDrive)) != 2 || _wcsicmp(Drive, SystemDrive))
    {
        skip("The test is not on the system drive\n");
        return;
    }
    ok(SetEnvironmentVariableW(L"AMSI_APITEST_DRIVE", Drive), "cannot set the variable, error %lu\n", GetLastError());

    for (i = 0; i < _countof(Tests); i++)
    {
        if (!RenewProviders())
            break;
        _snwprintf(Path, _countof(Path) - 1, Tests[i].Format, Drive, ProviderPath + 2);
        if (!AddClass(&Providers[0], Path, Tests[i].Type))
            continue;
        if (AddOwnKey(SCAN_KEY, Providers[0].ClassName))
        {
            Providers[0].Result = AMSI_RESULT_DETECTED;
            Context = NULL;
            Result = AMSI_RESULT_NOT_DETECTED;
            Status = pAmsiInitialize(AppName, &Context);
            if (Tests[i].IsLoaded || (!OtherScanProviders && !OtherNotifyProviders))
                ok(Status == (Tests[i].IsLoaded ? S_OK : HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS)), "%s: 0x%08lx\n", Tests[i].Name, Status);
            if (Status == S_OK)
            {
                Status = pAmsiScanBuffer(Context, Content, sizeof(Content), ContentName, NULL, &Result);
                ok(Status == S_OK, "%s: 0x%08lx\n", Tests[i].Name, Status);
                pAmsiUninitialize(Context);
            }
            ok((Result == AMSI_RESULT_DETECTED) == Tests[i].IsLoaded, "%s: result 0x%x\n", Tests[i].Name, Result);
            ok(Providers[0].Scans == Tests[i].IsLoaded, "%s: %ld calls\n", Tests[i].Name, Providers[0].Scans);
            RemoveOwnKey(SCAN_KEY, Providers[0].ClassName);
        }
        RemoveOwnKey(CLASS_KEY, Providers[0].ClassName);
    }
    SetEnvironmentVariableW(L"AMSI_APITEST_DRIVE", NULL);
}

static void TestRequiredSignature(void)
{
    static const ULONG Lists[PROVIDER_COUNT] = { IN_BOTH_LISTS };
    HAMSICONTEXT Context = UNTOUCHED_POINTER;
    DWORD Value = 2;
    HRESULT Status;
    LONG Error;
    HKEY Key;

    if (OtherScanProviders || OtherNotifyProviders)
    {
        skip("Another provider is registered\n");
        return;
    }
    if (!RenewProviders())
        return;
    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, AMSI_KEY, 0, KEY_QUERY_VALUE | KEY_SET_VALUE, &Key);
    ok(Error == ERROR_SUCCESS, "cannot open the settings, error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return;
    if (RegQueryValueExW(Key, L"FeatureBits", NULL, NULL, NULL, NULL) != ERROR_FILE_NOT_FOUND)
    {
        skip("The signature setting is already present\n");
    }
    else if (AddProviders(Lists))
    {
        Error = RegSetValueExW(Key, L"FeatureBits", 0, REG_DWORD, (const BYTE *)&Value, sizeof(Value));
        ok(Error == ERROR_SUCCESS, "cannot write the setting, error %ld\n", Error);
        if (Error == ERROR_SUCCESS)
        {
            Status = pAmsiInitialize(AppName, &Context);
            ok(Status == HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS), "AmsiInitialize returned 0x%08lx\n", Status);
            ok(Context == UNTOUCHED_POINTER, "got context %p\n", Context);
            if (Status == S_OK)
                pAmsiUninitialize(Context);
            Error = RegDeleteValueW(Key, L"FeatureBits");
            ok(Error == ERROR_SUCCESS, "cannot delete the setting, error %ld\n", Error);
        }
        RemoveProviders(Lists);
    }
    RegCloseKey(Key);
}

static HRESULT STDMETHODCALLTYPE OwnStream_QueryInterface(IAmsiStream *Interface, REFIID InterfaceId, void **Object)
{
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE OwnStream_AddRef(IAmsiStream *Interface)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE OwnStream_Release(IAmsiStream *Interface)
{
    return 1;
}

static HRESULT STDMETHODCALLTYPE OwnStream_GetAttribute(IAmsiStream *Interface, AMSI_ATTRIBUTE Attribute, ULONG Size, unsigned char *Data, ULONG *Returned)
{
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE OwnStream_Read(IAmsiStream *Interface, ULONGLONG Position, ULONG Size, unsigned char *Buffer, ULONG *Read)
{
    return E_NOTIMPL;
}

static const IAmsiStreamVtbl OwnStreamVtbl =
{
    OwnStream_QueryInterface,
    OwnStream_AddRef,
    OwnStream_Release,
    OwnStream_GetAttribute,
    OwnStream_Read
};

static void TestClass(void)
{
    static const ULONG Lists[PROVIDER_COUNT] = { IN_BOTH_LISTS, IN_BOTH_LISTS, IN_BOTH_LISTS };
    IAmsiStream Stream = { &OwnStreamVtbl };
    IAntimalwareProvider *Provider;
    IAntimalware2 *Antimalware = NULL;
    IClassFactory *Factory = NULL;
    AMSI_RESULT Result;
    IUnknown *Object;
    HRESULT Status;

    ok(pDllCanUnloadNow() == S_OK, "the DLL is in use\n");
    ok(pDllRegisterServer() == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED), "DllRegisterServer returned 0x%08lx\n", pDllRegisterServer());
    ok(pDllUnregisterServer() == HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED), "DllUnregisterServer returned 0x%08lx\n", pDllUnregisterServer());
    Object = UNTOUCHED_POINTER;
    Status = pDllGetClassObject(&IID_IStream, &IID_IClassFactory, (void **)&Object);
    ok(Status == CLASS_E_CLASSNOTAVAILABLE && !Object, "wrong class: 0x%08lx, %p\n", Status, Object);
    Object = UNTOUCHED_POINTER;
    Status = pDllGetClassObject(&CLSID_CAntimalware, &IID_IStream, (void **)&Object);
    ok(Status == E_NOINTERFACE && !Object, "wrong interface: 0x%08lx, %p\n", Status, Object);

    if (!RenewProviders() || !AddProviders(Lists))
        return;

    Status = pDllGetClassObject(&CLSID_CAntimalware, &IID_IClassFactory, (void **)&Factory);
    ok(Status == S_OK, "DllGetClassObject returned 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        Object = UNTOUCHED_POINTER;
        Status = IClassFactory_CreateInstance(Factory, NULL, &IID_IStream, (void **)&Object);
        ok(Status == E_NOINTERFACE && !Object, "wrong instance: 0x%08lx, %p\n", Status, Object);
        IClassFactory_Release(Factory);
    }

    Status = CoCreateInstance(&CLSID_CAntimalware, NULL, CLSCTX_INPROC_SERVER, &IID_IAntimalware2, (void **)&Antimalware);
    ok(Status == S_OK, "CoCreateInstance returned 0x%08lx\n", Status);
    if (Status != S_OK)
    {
        RemoveProviders(Lists);
        return;
    }
    ok(pDllCanUnloadNow() == S_FALSE, "the DLL is not in use\n");

    Status = IAntimalware2_QueryInterface(Antimalware, &IID_IAntimalware, (void **)&Object);
    ok(Status == S_OK, "IAntimalware: 0x%08lx\n", Status);
    if (Status == S_OK)
        IUnknown_Release(Object);
    Status = IAntimalware2_QueryInterface(Antimalware, &IID_IAntimalwareProvider, (void **)&Object);
    ok(Status == E_NOINTERFACE, "IAntimalwareProvider: 0x%08lx\n", Status);

    Providers[1].Result = Providers[2].Result = 5;
    Provider = UNTOUCHED_POINTER;
    Status = IAntimalware2_Scan(Antimalware, &Stream, &Result, &Provider);
    ok(Status == S_OK && Result == 5, "scan: 0x%08lx, result 0x%x\n", Status, Result);
    ok(Provider == (IAntimalwareProvider *)&Providers[2].IAntimalwareProvider2_iface, "got provider %p\n", Provider);
    ok(Providers[2].LastStream == &Stream, "got stream %p\n", Providers[2].LastStream);
    if (Provider == (IAntimalwareProvider *)&Providers[2].IAntimalwareProvider2_iface)
        IAntimalwareProvider_Release(Provider);

    Providers[0].Result = AMSI_RESULT_DETECTED;
    Status = IAntimalware2_Scan(Antimalware, &Stream, &Result, NULL);
    ok(Status == S_OK && Result == AMSI_RESULT_DETECTED, "scan without provider: 0x%08lx, result 0x%x\n", Status, Result);
    Status = IAntimalware2_Scan(Antimalware, &Stream, NULL, NULL);
    ok(Status == E_INVALIDARG, "scan without result: 0x%08lx\n", Status);
    Status = IAntimalware2_Notify(Antimalware, Content, sizeof(Content), ContentName, AppName, NULL);
    ok(Status == E_INVALIDARG, "notify without result: 0x%08lx\n", Status);
    Status = IAntimalware2_Notify(Antimalware, Content, sizeof(Content), ContentName, AppName, &Result);
    ok(Status == S_OK && Result == AMSI_RESULT_DETECTED, "notify: 0x%08lx, result 0x%x\n", Status, Result);
    IAntimalware2_CloseSession(Antimalware, 0x123456789ULL);
    ok(Providers[1].LastClosedSession == 0x123456789ULL, "session 0x%I64x closed\n", Providers[1].LastClosedSession);

    if (!OtherScanProviders && !OtherNotifyProviders)
    {
        Providers[0].Status = Providers[1].Status = Providers[2].Status = E_FAIL;
        Provider = UNTOUCHED_POINTER;
        Status = IAntimalware2_Scan(Antimalware, &Stream, &Result, &Provider);
        ok(Status == E_FAIL && Result == AMSI_RESULT_NOT_DETECTED && !Provider, "failures: 0x%08lx, result 0x%x, provider %p\n", Status, Result, Provider);
    }
    else
    {
        skip("Another provider is registered\n");
    }

    IAntimalware2_Release(Antimalware);
    ok(pDllCanUnloadNow() == S_OK, "the DLL is still in use\n");
    RemoveProviders(Lists);
}

static HANDLE ScanEntered[2];
static LONG ScansStarted;

static void MeetOtherScan(IAmsiStream *Stream)
{
    LONG Index = InterlockedIncrement(&ScansStarted) - 1;

    SetEvent(ScanEntered[Index & 1]);
    ok(WaitForSingleObject(ScanEntered[!(Index & 1)], WAIT_LIMIT) == WAIT_OBJECT_0, "scan %ld did not meet the other one\n", Index);
}

static DWORD WINAPI ScanThread(LPVOID Parameter)
{
    AMSI_RESULT Result = UNTOUCHED_RESULT;

    if (pAmsiScanBuffer((HAMSICONTEXT)Parameter, Content, sizeof(Content), ContentName, NULL, &Result) != S_OK)
        return UNTOUCHED_RESULT;
    return Result;
}

static void TestConcurrentScans(void)
{
    static const ULONG Lists[PROVIDER_COUNT] = { IN_SCAN_LIST };
    HAMSICONTEXT Context;
    AMSI_RESULT Result = UNTOUCHED_RESULT;
    HRESULT Status;
    HANDLE Thread;
    DWORD ExitCode, Wait;

    if (!RenewProviders())
        return;
    Providers[0].Result = AMSI_RESULT_DETECTED;
    ScansStarted = 0;
    ScanEntered[0] = CreateEventW(NULL, TRUE, FALSE, NULL);
    ScanEntered[1] = CreateEventW(NULL, TRUE, FALSE, NULL);
    ok(ScanEntered[0] && ScanEntered[1], "cannot create the events, error %lu\n", GetLastError());
    if (ScanEntered[0] && ScanEntered[1] && AddProviders(Lists))
    {
        Context = OpenContext();
        if (Context)
        {
            OnScan = MeetOtherScan;
            Thread = CreateThread(NULL, 0, ScanThread, Context, 0, NULL);
            ok(Thread != NULL, "cannot create the thread, error %lu\n", GetLastError());
            if (Thread)
            {
                Status = pAmsiScanBuffer(Context, Content, sizeof(Content), ContentName, NULL, &Result);
                ok(Status == S_OK && Result == AMSI_RESULT_DETECTED, "scan: 0x%08lx, result 0x%x\n", Status, Result);
                Wait = WaitForSingleObject(Thread, 2 * WAIT_LIMIT);
                ok(Wait == WAIT_OBJECT_0, "waiting returned %lu\n", Wait);
                if (Wait != WAIT_OBJECT_0)
                {
                    RemoveProvider(&Providers[0], IN_SCAN_LIST);
                    return;
                }
                ExitCode = 0;
                ok(GetExitCodeThread(Thread, &ExitCode) && ExitCode == AMSI_RESULT_DETECTED, "the other scan returned 0x%lx\n", ExitCode);
                CloseHandle(Thread);
            }
            pAmsiUninitialize(Context);
        }
        RemoveProviders(Lists);
    }
    if (ScanEntered[0])
        CloseHandle(ScanEntered[0]);
    if (ScanEntered[1])
        CloseHandle(ScanEntered[1]);
}

static BOOL IsAdministrator(void)
{
    BYTE Sid[SECURITY_MAX_SID_SIZE];
    DWORD Size = sizeof(Sid);
    BOOL IsMember = FALSE;
    BOOL Result = CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, Sid, &Size) && CheckTokenMembership(NULL, Sid, &IsMember);

    ok(Result, "cannot check the rights, error %lu\n", GetLastError());
    return Result && IsMember;
}

static LONG OpenProviderList(LPCWSTR KeyName, ULONG *Count)
{
    HKEY Key;
    LONG Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_READ | KEY_CREATE_SUB_KEY, &Key);

    if (Error != ERROR_SUCCESS)
        return Error;
    Error = RegQueryInfoKeyW(Key, NULL, NULL, NULL, Count, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    RegCloseKey(Key);
    return Error;
}

static BOOL PrepareProviders(HMODULE *Module)
{
    SET_CLASS_OBJECT_HANDLER SetClassObjectHandler;
    WCHAR *Separator;
    DWORD Length;
    LONG Error;

    if (!IsAdministrator())
    {
        skip("Registering a provider needs administrator rights\n");
        return FALSE;
    }

    Error = OpenProviderList(SCAN_KEY, &OtherScanProviders);
    if (Error == ERROR_SUCCESS)
        Error = OpenProviderList(NOTIFY_KEY, &OtherNotifyProviders);
    ok(Error == ERROR_SUCCESS, "cannot open the provider lists, error %ld\n", Error);
    if (Error != ERROR_SUCCESS)
        return FALSE;
    trace("%lu other scan providers, %lu other notify providers\n", OtherScanProviders, OtherNotifyProviders);

    Length = GetModuleFileNameW(NULL, ProviderPath, _countof(ProviderPath));
    Separator = Length && Length < _countof(ProviderPath) ? wcsrchr(ProviderPath, L'\\') : NULL;
    ok(Separator && Separator + 1 - ProviderPath + _countof(L"amsi_provider.dll") <= _countof(ProviderPath), "the test path does not fit\n");
    if (!Separator || Separator + 1 - ProviderPath + _countof(L"amsi_provider.dll") > _countof(ProviderPath))
        return FALSE;
    wcscpy(Separator + 1, L"amsi_provider.dll");

    *Module = LoadLibraryW(ProviderPath);
    ok(*Module != NULL, "cannot load %s, error %lu\n", wine_dbgstr_w(ProviderPath), GetLastError());
    if (!*Module)
        return FALSE;
    SetClassObjectHandler = (SET_CLASS_OBJECT_HANDLER)GetProcAddress(*Module, "SetClassObjectHandler");
    ok(SetClassObjectHandler != NULL, "SetClassObjectHandler is missing\n");
    if (!SetClassObjectHandler)
    {
        FreeLibrary(*Module);
        *Module = NULL;
        return FALSE;
    }
    SetClassObjectHandler(GetTestClassObject);
    return TRUE;
}

START_TEST(amsi)
{
    HMODULE Module, ProviderModule = NULL;
    HRESULT Status;

    Module = LoadLibraryW(L"amsi.dll");
    ok(Module != NULL, "amsi.dll did not load, error %lu\n", GetLastError());
    if (!Module)
        return;

    pAmsiInitialize = (void *)GetProcAddress(Module, "AmsiInitialize");
    pAmsiUninitialize = (void *)GetProcAddress(Module, "AmsiUninitialize");
    pAmsiOpenSession = (void *)GetProcAddress(Module, "AmsiOpenSession");
    pAmsiCloseSession = (void *)GetProcAddress(Module, "AmsiCloseSession");
    pAmsiScanBuffer = (void *)GetProcAddress(Module, "AmsiScanBuffer");
    pAmsiScanString = (void *)GetProcAddress(Module, "AmsiScanString");
    pAmsiNotifyOperation = (void *)GetProcAddress(Module, "AmsiNotifyOperation");
    pDllGetClassObject = (void *)GetProcAddress(Module, "DllGetClassObject");
    pDllCanUnloadNow = (void *)GetProcAddress(Module, "DllCanUnloadNow");
    pDllRegisterServer = (void *)GetProcAddress(Module, "DllRegisterServer");
    pDllUnregisterServer = (void *)GetProcAddress(Module, "DllUnregisterServer");
    TestExports(Module);
    if (!pAmsiInitialize || !pAmsiUninitialize || !pAmsiOpenSession || !pAmsiCloseSession || !pAmsiScanBuffer || !pAmsiScanString ||
        !pAmsiNotifyOperation || !pDllGetClassObject || !pDllCanUnloadNow || !pDllRegisterServer || !pDllUnregisterServer)
    {
        FreeLibrary(Module);
        return;
    }

    TestInvalidInitialize();
    Status = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok(Status == S_OK, "CoInitializeEx returned 0x%08lx\n", Status);
    if (Status == S_OK)
    {
        if (PrepareProviders(&ProviderModule))
        {
            TestNoProvider();
            TestArguments();
            TestSessions();
            TestStream();
            TestResults();
            TestLists();
            TestBrokenProviders();
            TestPaths();
            TestRequiredSignature();
            TestClass();
            TestConcurrentScans();
        }
        CoUninitialize();
    }
    if (ProviderModule)
        FreeLibrary(ProviderModule);
    FreeLibrary(Module);
}
