/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which apartments may use the proxy of a free-threaded object
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>
#include <stdio.h>

#define GUARD_MS 10000
#define OBJREF_MAX 256
#define STD_FLAGS_OFFSET (2 * sizeof(DWORD) + sizeof(IID))
#define FLAG_ANY_APARTMENT 0x200
#define FLAGS_FREE_THREADED 0x280
#define KEEP_FLAGS 0xffffffff

DEFINE_GUID(IID_TestAgileObject, 0x94ea2b94, 0xe9cc, 0x49e0, 0xc0, 0xff, 0xee, 0x64, 0xca, 0x8f, 0x5b, 0x90);
static const CLSID TestClass = { 0x5d0c1f0e, 0x92b7, 0x4b6c, { 0x8e, 0x21, 0x4a, 0x7d, 0x10, 0x3b, 0x66, 0x5f } };

typedef enum _SLOT
{
    PlainSlot,
    PlainMarkedSlot,
    PlainHalfMarkedSlot,
    FreeSlot,
    FreeUnmarkedSlot,
    FreeStaSlot,
    FactorySlot,
    FactoryHeldSlot,
    FactoryReleasedSlot,
    FactoryWinRtSlot,
    FactoryThreadExitSlot,
    FactoryMtaUsageSlot,
    SlotCount
} SLOT;

typedef struct _SHARED
{
    DWORD Size[SlotCount];
    BYTE Data[SlotCount][OBJREF_MAX];
} SHARED;

typedef struct _TEST_OBJECT
{
    IPersist IPersist_iface;
    IClassFactory IClassFactory_iface;
    IUnknown *Marshaler;
    LONG Refs;
    BOOL SignalsLastRelease;
} TEST_OBJECT;

static SHARED *Shared;
static HANDLE Ready, Quit, Released;

static HRESULT Object_QueryInterface(TEST_OBJECT *Object, REFIID Iid, void **Out)
{
    *Out = NULL;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IPersist))
        *Out = &Object->IPersist_iface;
    else if (IsEqualIID(Iid, &IID_IClassFactory))
        *Out = &Object->IClassFactory_iface;
    else if (Object->Marshaler && IsEqualIID(Iid, &IID_IMarshal))
        return IUnknown_QueryInterface(Object->Marshaler, Iid, Out);
    else
        return E_NOINTERFACE;
    InterlockedIncrement(&Object->Refs);
    return S_OK;
}

static ULONG Object_Release(TEST_OBJECT *Object)
{
    ULONG Refs = InterlockedDecrement(&Object->Refs);

    if (!Refs && Object->SignalsLastRelease)
        SetEvent(Released);
    return Refs;
}

static HRESULT STDMETHODCALLTYPE Persist_QueryInterface(IPersist *This, REFIID Iid, void **Out)
{
    return Object_QueryInterface(CONTAINING_RECORD(This, TEST_OBJECT, IPersist_iface), Iid, Out);
}

static ULONG STDMETHODCALLTYPE Persist_AddRef(IPersist *This)
{
    return InterlockedIncrement(&CONTAINING_RECORD(This, TEST_OBJECT, IPersist_iface)->Refs);
}

static ULONG STDMETHODCALLTYPE Persist_Release(IPersist *This)
{
    return Object_Release(CONTAINING_RECORD(This, TEST_OBJECT, IPersist_iface));
}

static HRESULT STDMETHODCALLTYPE Persist_GetClassID(IPersist *This, CLSID *Class)
{
    *Class = TestClass;
    return S_OK;
}

static IPersistVtbl PersistVtbl = { Persist_QueryInterface, Persist_AddRef, Persist_Release, Persist_GetClassID };

static HRESULT STDMETHODCALLTYPE Factory_QueryInterface(IClassFactory *This, REFIID Iid, void **Out)
{
    return Object_QueryInterface(CONTAINING_RECORD(This, TEST_OBJECT, IClassFactory_iface), Iid, Out);
}

static ULONG STDMETHODCALLTYPE Factory_AddRef(IClassFactory *This)
{
    return InterlockedIncrement(&CONTAINING_RECORD(This, TEST_OBJECT, IClassFactory_iface)->Refs);
}

static ULONG STDMETHODCALLTYPE Factory_Release(IClassFactory *This)
{
    return Object_Release(CONTAINING_RECORD(This, TEST_OBJECT, IClassFactory_iface));
}

static HRESULT STDMETHODCALLTYPE Factory_CreateInstance(IClassFactory *This, IUnknown *Outer, REFIID Iid, void **Out);

static HRESULT STDMETHODCALLTYPE Factory_LockServer(IClassFactory *This, BOOL Lock)
{
    return S_OK;
}

static IClassFactoryVtbl FactoryVtbl =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_CreateInstance,
    Factory_LockServer
};

static TEST_OBJECT PlainObject = { { &PersistVtbl }, { &FactoryVtbl }, NULL, 1, FALSE };
static TEST_OBJECT FreeObject = { { &PersistVtbl }, { &FactoryVtbl }, NULL, 1, FALSE };
static TEST_OBJECT CreatedObject = { { &PersistVtbl }, { &FactoryVtbl }, NULL, 0, TRUE };

static HRESULT STDMETHODCALLTYPE Factory_CreateInstance(IClassFactory *This, IUnknown *Outer, REFIID Iid, void **Out)
{
    return Object_QueryInterface(&CreatedObject, Iid, Out);
}

static void MarshalToSlot(SLOT Slot, TEST_OBJECT *Object, REFIID Iid)
{
    IStream *Stream;
    HGLOBAL Global;
    STATSTG Stat;
    HRESULT hr;

    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok_hex(hr, S_OK);
    hr = CoMarshalInterface(Stream, Iid, (IUnknown *)&Object->IPersist_iface, MSHCTX_LOCAL, NULL, MSHLFLAGS_NORMAL);
    ok_hex(hr, S_OK);
    IStream_Stat(Stream, &Stat, STATFLAG_NONAME);
    GetHGlobalFromStream(Stream, &Global);
    ok(Stat.cbSize.LowPart <= OBJREF_MAX, "The object reference takes %lu bytes\n", Stat.cbSize.LowPart);
    Shared->Size[Slot] = min(Stat.cbSize.LowPart, OBJREF_MAX);
    CopyMemory(Shared->Data[Slot], GlobalLock(Global), Shared->Size[Slot]);
    GlobalUnlock(Global);
    IStream_Release(Stream);
}

static void RunServer(void)
{
    ok_hex(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
    ok_hex(CoCreateFreeThreadedMarshaler((IUnknown *)&FreeObject.IPersist_iface, &FreeObject.Marshaler), S_OK);
    ok_hex(CoCreateFreeThreadedMarshaler((IUnknown *)&CreatedObject.IPersist_iface, &CreatedObject.Marshaler), S_OK);
    MarshalToSlot(PlainSlot, &PlainObject, &IID_IPersist);
    MarshalToSlot(PlainMarkedSlot, &PlainObject, &IID_IPersist);
    MarshalToSlot(PlainHalfMarkedSlot, &PlainObject, &IID_IPersist);
    MarshalToSlot(FreeSlot, &FreeObject, &IID_IPersist);
    MarshalToSlot(FreeUnmarkedSlot, &FreeObject, &IID_IPersist);
    MarshalToSlot(FreeStaSlot, &FreeObject, &IID_IPersist);
    MarshalToSlot(FactorySlot, &PlainObject, &IID_IClassFactory);
    MarshalToSlot(FactoryHeldSlot, &PlainObject, &IID_IClassFactory);
    MarshalToSlot(FactoryReleasedSlot, &PlainObject, &IID_IClassFactory);
    MarshalToSlot(FactoryWinRtSlot, &PlainObject, &IID_IClassFactory);
    MarshalToSlot(FactoryThreadExitSlot, &PlainObject, &IID_IClassFactory);
    MarshalToSlot(FactoryMtaUsageSlot, &PlainObject, &IID_IClassFactory);
    SetEvent(Ready);
    WaitForSingleObject(Quit, INFINITE);
}

static DWORD StandardFlags(SLOT Slot)
{
    return *(DWORD UNALIGNED *)(Shared->Data[Slot] + STD_FLAGS_OFFSET);
}

static HRESULT UnmarshalSlot(SLOT Slot, DWORD Flags, REFIID Iid, void **Out)
{
    LARGE_INTEGER Zero = { { 0 } };
    IStream *Stream;
    HRESULT hr;

    *Out = NULL;
    if (Flags != KEEP_FLAGS)
        *(DWORD UNALIGNED *)(Shared->Data[Slot] + STD_FLAGS_OFFSET) = Flags;
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    if (FAILED(hr))
        return hr;
    IStream_Write(Stream, Shared->Data[Slot], Shared->Size[Slot], NULL);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    hr = CoUnmarshalInterface(Stream, Iid, Out);
    IStream_Release(Stream);
    return hr;
}

typedef struct _PROXY_CASE
{
    SLOT Slot;
    DWORD Flags;
    BOOL AnyApartment;
    IPersist *Proxy;
} PROXY_CASE;

static PROXY_CASE Cases[] =
{
    { PlainSlot, KEEP_FLAGS, FALSE },
    { PlainMarkedSlot, FLAG_ANY_APARTMENT, TRUE },
    { PlainHalfMarkedSlot, FLAGS_FREE_THREADED & ~FLAG_ANY_APARTMENT, FALSE },
    { FreeSlot, KEEP_FLAGS, TRUE },
    { FreeUnmarkedSlot, 0, FALSE },
};
#define FREE_CASE 3

static IPersist *Returned, *StaProxy;
static IStream *InterThread;
static HANDLE Unmarshaled, LeaveMta, LeftMta;

static void CheckDisconnected(const char *Where, IPersist *Object, HRESULT Query, HRESULT Call)
{
    IUnknown *Unknown;
    CLSID Class;

    winetest_push_context("%s", Where);
    Unknown = (IUnknown *)0xdeadbeef;
    ok_hex(IPersist_QueryInterface(Object, &IID_IPersist, (void **)&Unknown), Query);
    ok(Unknown == NULL, "Got %p\n", Unknown);
    ok_hex(IPersist_QueryInterface(Object, &IID_IStream, (void **)&Unknown), Query);
    ok_hex(IPersist_GetClassID(Object, &Class), Call);
    winetest_pop_context();
}

static void UseProxy(const char *Where, IPersist *Proxy, BOOL Allowed)
{
    HRESULT Refused = Allowed ? S_OK : RPC_E_WRONG_THREAD, hr;
    IUnknown *Unknown;
    CLSID Class;

    winetest_push_context("%s", Where);

    Unknown = (IUnknown *)0xdeadbeef;
    hr = IPersist_QueryInterface(Proxy, &IID_IPersist, (void **)&Unknown);
    ok_hex(hr, Refused);
    if (hr == S_OK)
    {
        ok(Unknown == (IUnknown *)Proxy, "Got %p, expected %p\n", Unknown, Proxy);
        IUnknown_Release(Unknown);
    }
    else
    {
        ok(Unknown == NULL, "Got %p\n", Unknown);
    }

    hr = IPersist_QueryInterface(Proxy, &IID_IStream, (void **)&Unknown);
    ok_hex(hr, Allowed ? E_NOINTERFACE : RPC_E_WRONG_THREAD);
    ok(Unknown == NULL, "Got %p\n", Unknown);

    hr = IPersist_QueryInterface(Proxy, &IID_IClassFactory, (void **)&Unknown);
    ok_hex(hr, Refused);
    if (hr == S_OK)
        IUnknown_Release(Unknown);

    ZeroMemory(&Class, sizeof(Class));
    hr = IPersist_GetClassID(Proxy, &Class);
    ok_hex(hr, Refused);
    if (hr == S_OK)
        ok(IsEqualCLSID(&Class, &TestClass), "Wrong class returned\n");

    winetest_pop_context();
}

static DWORD WINAPI MtaThread(PVOID Parameter)
{
    IClassFactory *Factory;
    IUnknown *Agile;
    HRESULT hr;
    UINT i;

    ok_hex(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        winetest_push_context("Case %u", i);
        hr = UnmarshalSlot(Cases[i].Slot, Cases[i].Flags, &IID_IPersist, (void **)&Cases[i].Proxy);
        ok_hex(hr, S_OK);
        if (hr == S_OK)
        {
            UseProxy("Owner", Cases[i].Proxy, TRUE);
            hr = IPersist_QueryInterface(Cases[i].Proxy, &IID_TestAgileObject, (void **)&Agile);
            ok_hex(hr, Cases[i].AnyApartment ? S_OK : E_NOINTERFACE);
            if (hr == S_OK)
                IUnknown_Release(Agile);
        }
        winetest_pop_context();
    }

    hr = UnmarshalSlot(FactorySlot, KEEP_FLAGS, &IID_IClassFactory, (void **)&Factory);
    ok_hex(hr, S_OK);
    if (hr == S_OK)
    {
        ok_hex(IClassFactory_CreateInstance(Factory, NULL, &IID_IPersist, (void **)&Returned), S_OK);
        IClassFactory_Release(Factory);
    }

    if (Cases[FREE_CASE].Proxy)
        ok_hex(CoMarshalInterThreadInterfaceInStream(&IID_IPersist, (IUnknown *)Cases[FREE_CASE].Proxy, &InterThread), S_OK);
    SetEvent(Unmarshaled);
    ok_long(WaitForSingleObject(LeaveMta, GUARD_MS), WAIT_OBJECT_0);
    CoUninitialize();
    SetEvent(LeftMta);
    return 0;
}

static DWORD WINAPI PlainThread(PVOID Parameter)
{
    if (Cases[FREE_CASE].Proxy)
        UseProxy("Thread in the implicit MTA", Cases[FREE_CASE].Proxy, TRUE);
    return 0;
}

static DWORD WINAPI OtherStaThread(PVOID Parameter)
{
    ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    if (StaProxy)
        UseProxy("Second STA", StaProxy, TRUE);
    CoUninitialize();
    return 0;
}

static void RunThread(LPTHREAD_START_ROUTINE Routine)
{
    HANDLE Thread = CreateThread(NULL, 0, Routine, NULL, 0, NULL);
    DWORD Index;

    ok_hex(CoWaitForMultipleHandles(0, GUARD_MS, 1, &Thread, &Index), S_OK);
    CloseHandle(Thread);
}

static void RunClient(void)
{
    IPersist *Proxy = NULL;
    HANDLE Mta;
    HRESULT hr;
    UINT i;

    ok_hex(StandardFlags(PlainSlot), 0);
    ok_hex(StandardFlags(FreeSlot), FLAGS_FREE_THREADED);

    Unmarshaled = CreateEventW(NULL, TRUE, FALSE, NULL);
    LeaveMta = CreateEventW(NULL, TRUE, FALSE, NULL);
    LeftMta = CreateEventW(NULL, TRUE, FALSE, NULL);

    ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    Mta = CreateThread(NULL, 0, MtaThread, NULL, 0, NULL);
    ok_long(WaitForSingleObject(Unmarshaled, GUARD_MS), WAIT_OBJECT_0);

    for (i = 0; i < ARRAYSIZE(Cases); i++)
    {
        if (!Cases[i].Proxy)
            continue;
        winetest_push_context("Case %u", i);
        UseProxy("STA", Cases[i].Proxy, Cases[i].AnyApartment);
        winetest_pop_context();
    }

    ok(Returned != NULL, "No object was returned\n");
    if (Returned)
        UseProxy("Returned object in the STA", Returned, TRUE);

    if (InterThread)
    {
        hr = CoGetInterfaceAndReleaseStream(InterThread, &IID_IPersist, (void **)&Proxy);
        ok_hex(hr, S_OK);
        ok(Proxy == Cases[FREE_CASE].Proxy, "Got %p, expected %p\n", Proxy, Cases[FREE_CASE].Proxy);
        if (hr == S_OK)
            IPersist_Release(Proxy);
    }

    RunThread(PlainThread);

    ok_hex(UnmarshalSlot(FreeStaSlot, KEEP_FLAGS, &IID_IPersist, (void **)&StaProxy), S_OK);
    RunThread(OtherStaThread);

    SetEvent(LeaveMta);
    ok_long(WaitForSingleObject(LeftMta, GUARD_MS), WAIT_OBJECT_0);
    ok_long(WaitForSingleObject(Mta, GUARD_MS), WAIT_OBJECT_0);
    CloseHandle(Mta);

    if (Cases[0].Proxy)
        CheckDisconnected("Plain object after the MTA ended", Cases[0].Proxy, RPC_E_WRONG_THREAD, CO_E_OBJNOTCONNECTED);
    if (Cases[FREE_CASE].Proxy)
        UseProxy("STA after the MTA ended", Cases[FREE_CASE].Proxy, TRUE);
    if (Returned)
    {
        UseProxy("Returned object after the MTA ended", Returned, TRUE);
        ok_long(WaitForSingleObject(Released, 0), WAIT_TIMEOUT);
        IPersist_Release(Returned);
        ok_long(WaitForSingleObject(Released, GUARD_MS), WAIT_OBJECT_0);
    }
    if (StaProxy)
        IPersist_Release(StaProxy);
    CoUninitialize();

    CloseHandle(LeftMta);
    CloseHandle(LeaveMta);
    CloseHandle(Unmarshaled);
}

static IPersist *Plain;

static IPersist *CreateThroughSlot(SLOT Slot)
{
    IClassFactory *Factory = NULL;
    IPersist *Object = NULL;

    ResetEvent(Released);
    ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    ok_hex(UnmarshalSlot(Slot, KEEP_FLAGS, &IID_IClassFactory, (void **)&Factory), S_OK);
    if (!Factory)
    {
        CoUninitialize();
        return NULL;
    }
    ok_hex(IClassFactory_CreateInstance(Factory, NULL, &IID_IPersist, (void **)&Object), S_OK);
    if (!Plain)
        ok_hex(IClassFactory_QueryInterface(Factory, &IID_IPersist, (void **)&Plain), S_OK);
    IClassFactory_Release(Factory);
    CoUninitialize();
    return Object;
}

static void TestLastUninitialize(void)
{
    IPersist *Object = CreateThroughSlot(FactoryHeldSlot), *Second;

    ok_long(WaitForSingleObject(Released, GUARD_MS), WAIT_OBJECT_0);
    if (!Object)
        return;
    CheckDisconnected("No apartment", Object, CO_E_OBJNOTCONNECTED, CO_E_OBJNOTCONNECTED);
    CheckDisconnected("Plain, no apartment", Plain, RPC_E_WRONG_THREAD, CO_E_OBJNOTCONNECTED);
    ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    CheckDisconnected("New apartment", Object, CO_E_OBJNOTCONNECTED, CO_E_OBJNOTCONNECTED);
    CheckDisconnected("Plain, new apartment", Plain, CO_E_OBJNOTCONNECTED, CO_E_OBJNOTCONNECTED);
    ok_long(IPersist_Release(Plain), 0);
    ok_long(IPersist_Release(Object), 0);
    CoUninitialize();

    Second = CreateThroughSlot(FactoryReleasedSlot);
    ok_long(WaitForSingleObject(Released, GUARD_MS), WAIT_OBJECT_0);
    if (Second)
        ok_long(IPersist_Release(Second), 0);
}

/* The thread keeps the MTA alive besides its own apartment from here on */
static void UseWinRt(void)
{
    HRESULT (WINAPI *pWindowsCreateString)(PCWSTR, UINT32, HANDLE *);
    HRESULT (WINAPI *pWindowsDeleteString)(HANDLE);
    HRESULT (WINAPI *pRoGetActivationFactory)(HANDLE, REFIID, void **);
    HMODULE Combase = GetModuleHandleW(L"combase");
    IUnknown *Factory = NULL;
    HANDLE Name = NULL;

    pWindowsCreateString = (void *)GetProcAddress(Combase, "WindowsCreateString");
    pWindowsDeleteString = (void *)GetProcAddress(Combase, "WindowsDeleteString");
    pRoGetActivationFactory = (void *)GetProcAddress(Combase, "RoGetActivationFactory");
    if (!pWindowsCreateString || !pWindowsDeleteString || !pRoGetActivationFactory)
    {
        skip("No Windows Runtime functions\n");
        return;
    }
    ok_hex(pWindowsCreateString(L"LiberNT.No.Such.Class", 21, &Name), S_OK);
    ok(FAILED(pRoGetActivationFactory(Name, &IID_IUnknown, (void **)&Factory)), "The class exists\n");
    ok_hex(pWindowsDeleteString(Name), S_OK);
}

static DWORD WINAPI LastUserThread(PVOID Parameter)
{
    SLOT Slot = *(SLOT *)Parameter;
    CO_MTA_USAGE_COOKIE Cookie = NULL;
    IClassFactory *Factory = NULL;
    IPersist *Object = NULL;

    if (Slot == FactoryMtaUsageSlot)
    {
        ok_hex(CoIncrementMTAUsage(&Cookie), S_OK);
    }
    else
    {
        ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
        UseWinRt();
    }
    ok_hex(UnmarshalSlot(Slot, KEEP_FLAGS, &IID_IClassFactory, (void **)&Factory), S_OK);
    if (Factory)
    {
        ok_hex(IClassFactory_CreateInstance(Factory, NULL, &IID_IPersist, (void **)&Object), S_OK);
        ok(Object != NULL, "No object\n");
        IClassFactory_Release(Factory);
    }
    /* The object stays referenced on purpose */
    if (Slot == FactoryWinRtSlot)
        CoUninitialize();
    else if (Slot == FactoryMtaUsageSlot)
        ok_hex(CoDecrementMTAUsage(Cookie), S_OK);
    return 0;
}

/* The last use of COM in the process is one of the MTA, by a thread that is not in it */
static void TestLastUser(SLOT Slot)
{
    HANDLE Thread;

    ResetEvent(Released);
    Thread = CreateThread(NULL, 0, LastUserThread, &Slot, 0, NULL);
    ok_long(WaitForSingleObject(Thread, GUARD_MS), WAIT_OBJECT_0);
    CloseHandle(Thread);
    ok(WaitForSingleObject(Released, 5000) == WAIT_OBJECT_0, "Slot %d: the server object is still referenced\n", Slot);
}

START_TEST(FreeThreadedProxy)
{
    WCHAR Name[64], Path[MAX_PATH], Command[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Section, Handles[2];
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    BOOL Server = Count >= 3;
    DWORD Id = Server ? strtoul(Arguments[2], NULL, 10) : GetCurrentProcessId();

    swprintf(Name, ARRAYSIZE(Name), L"FreeThreadedProxy_%lu_section", Id);
    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(SHARED), Name);
    Shared = MapViewOfFile(Section, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    swprintf(Name, ARRAYSIZE(Name), L"FreeThreadedProxy_%lu_ready", Id);
    Ready = CreateEventW(NULL, TRUE, FALSE, Name);
    swprintf(Name, ARRAYSIZE(Name), L"FreeThreadedProxy_%lu_quit", Id);
    Quit = CreateEventW(NULL, TRUE, FALSE, Name);
    swprintf(Name, ARRAYSIZE(Name), L"FreeThreadedProxy_%lu_released", Id);
    Released = CreateEventW(NULL, TRUE, FALSE, Name);
    ok(Shared && Ready && Quit && Released, "Could not create the shared objects\n");
    if (!Shared || !Ready || !Quit || !Released)
        return;

    if (Server)
    {
        RunServer();
        return;
    }

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(Command, ARRAYSIZE(Command), L"\"%ls\" FreeThreadedProxy %lu", Path, Id);
    if (!CreateProcessW(NULL, Command, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
        return;
    }
    Handles[0] = Ready;
    Handles[1] = Process.hProcess;
    ok_long(WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, GUARD_MS), WAIT_OBJECT_0);
    if (WaitForSingleObject(Ready, 0) == WAIT_OBJECT_0)
    {
        RunClient();
        TestLastUninitialize();
        TestLastUser(FactoryWinRtSlot);
        TestLastUser(FactoryThreadExitSlot);
        TestLastUser(FactoryMtaUsageSlot);
    }
    SetEvent(Quit);
    winetest_wait_child_process(Process.hProcess);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}
