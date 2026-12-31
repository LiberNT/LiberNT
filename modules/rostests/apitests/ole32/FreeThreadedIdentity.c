/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that a free-threaded object has one identity for all apartments that marshal it
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>
#include <roapi.h>
#include <stdio.h>

#define GUARD_MS 20000
#define OBJREF_MAX 256
#define PROXY_COUNT 8
#define FLAGS_FREE_THREADED 0x280

static const CLSID TestClass = { 0x0c6b1a53, 0x7d5e, 0x4d0b, { 0x9a, 0x35, 0x61, 0x2f, 0x8c, 0x4e, 0x17, 0xb2 } };

/* TaskbarList, registered with the threading model Apartment */
static const CLSID ApartmentClass = { 0x56fdf344, 0xfd6d, 0x11d0, { 0x95, 0x8a, 0x00, 0x60, 0x97, 0xc9, 0xa0, 0x90 } };

typedef struct _STANDARD_OBJREF
{
    DWORD Signature;
    DWORD Type;
    IID Iid;
    DWORD Flags;
    DWORD PublicRefs;
    UINT64 Oxid;
    UINT64 Oid;
} STANDARD_OBJREF;

typedef struct _REFERENCE
{
    DWORD Size;
    union
    {
        BYTE Bytes[OBJREF_MAX];
        STANDARD_OBJREF Standard;
    } Data;
} REFERENCE;

typedef enum _COMMAND
{
    UnmarshalCommand,
    CallCommand,
    ReleaseCommand,
    MarshalOwnCommand,
    MarshalFreeCommand,
} COMMAND;

typedef struct _SHARED
{
    COMMAND Command;
    UINT Slot;
    HRESULT Result;
    UINT64 Pointer;
    REFERENCE Reference;
} SHARED;

typedef struct _TEST_OBJECT
{
    IPersist IPersist_iface;
    IExternalConnection IExternalConnection_iface;
    IUnknown *Marshaler;
    LONG Refs;
    BOOL HasConnection;
    void (*OnQueryConnection)(void);
    void (*OnLastConnection)(void);
} TEST_OBJECT;

typedef enum _ACTION
{
    MarshalAction,
    UnmarshalAction,
    DisconnectAction,
    LockAction,
    UnlockAction,
    UseHeldAction,
    QueryHeldAction,
    ReleaseHeldAction,
    RegisterClassAction,
    RevokeClassAction,
    WatchLeaveAction,
    LeaveAction,
} ACTION;

typedef struct _APARTMENT
{
    DWORD Model;
    DWORD ThreadId;
    HANDLE Thread, Go, Done;
    ACTION Action;
    HRESULT Result;
    TEST_OBJECT *Object;
    REFERENCE *Reference;
    IPersist *Pointer, *Held;
    DWORD Cookie;
    APARTMENT_SHUTDOWN_REGISTRATION_COOKIE Watch;
} APARTMENT;

static SHARED *Shared;
static HANDLE Command, Answered, OtherProcess, Leaving, Entered;
static void (*InCall)(void);
static DWORD CallThread;
static APTTYPE CallType;
static APTTYPEQUALIFIER CallQualifier;

static HRESULT Object_QueryInterface(TEST_OBJECT *Object, REFIID Iid, void **Out)
{
    void (*Callback)(void) = Object->OnQueryConnection;

    *Out = NULL;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IPersist) || IsEqualIID(Iid, &IID_IPersistFile))
        *Out = &Object->IPersist_iface;
    else if (Object->Marshaler && IsEqualIID(Iid, &IID_IMarshal))
        return IUnknown_QueryInterface(Object->Marshaler, Iid, Out);
    else if (Object->HasConnection && IsEqualIID(Iid, &IID_IExternalConnection))
    {
        *Out = &Object->IExternalConnection_iface;
        Object->OnQueryConnection = NULL;
        if (Callback)
            Callback();
    }
    else
        return E_NOINTERFACE;
    InterlockedIncrement(&Object->Refs);
    return S_OK;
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
    return InterlockedDecrement(&CONTAINING_RECORD(This, TEST_OBJECT, IPersist_iface)->Refs);
}

static HRESULT STDMETHODCALLTYPE Persist_GetClassID(IPersist *This, CLSID *Class)
{
    void (*Callback)(void) = InCall;

    *Class = TestClass;
    CallThread = GetCurrentThreadId();
    CoGetApartmentType(&CallType, &CallQualifier);
    InCall = NULL;
    if (Callback)
        Callback();
    return S_OK;
}

static IPersistVtbl PersistVtbl = { Persist_QueryInterface, Persist_AddRef, Persist_Release, Persist_GetClassID };

static HRESULT STDMETHODCALLTYPE Connection_QueryInterface(IExternalConnection *This, REFIID Iid, void **Out)
{
    return Object_QueryInterface(CONTAINING_RECORD(This, TEST_OBJECT, IExternalConnection_iface), Iid, Out);
}

static ULONG STDMETHODCALLTYPE Connection_AddRef(IExternalConnection *This)
{
    return InterlockedIncrement(&CONTAINING_RECORD(This, TEST_OBJECT, IExternalConnection_iface)->Refs);
}

static ULONG STDMETHODCALLTYPE Connection_Release(IExternalConnection *This)
{
    return InterlockedDecrement(&CONTAINING_RECORD(This, TEST_OBJECT, IExternalConnection_iface)->Refs);
}

static DWORD STDMETHODCALLTYPE Connection_AddConnection(IExternalConnection *This, DWORD Type, DWORD Reserved)
{
    return 1;
}

static DWORD STDMETHODCALLTYPE Connection_ReleaseConnection(IExternalConnection *This, DWORD Type, DWORD Reserved,
                                                            BOOL LastReleaseCloses)
{
    TEST_OBJECT *Object = CONTAINING_RECORD(This, TEST_OBJECT, IExternalConnection_iface);
    void (*Callback)(void) = Object->OnLastConnection;

    Object->OnLastConnection = NULL;
    if (Callback)
        Callback();
    return 0;
}

static IExternalConnectionVtbl ConnectionVtbl =
{
    Connection_QueryInterface,
    Connection_AddRef,
    Connection_Release,
    Connection_AddConnection,
    Connection_ReleaseConnection
};

static void InitObject(TEST_OBJECT *Object, BOOL FreeThreaded, BOOL HasConnection)
{
    ZeroMemory(Object, sizeof(*Object));
    Object->IPersist_iface.lpVtbl = &PersistVtbl;
    Object->IExternalConnection_iface.lpVtbl = &ConnectionVtbl;
    Object->Refs = 1;
    Object->HasConnection = HasConnection;
    if (FreeThreaded)
        ok_hex(CoCreateFreeThreadedMarshaler((IUnknown *)&Object->IPersist_iface, &Object->Marshaler), S_OK);
}

static HRESULT MarshalObject(TEST_OBJECT *Object, REFERENCE *Reference, DWORD Flags)
{
    LARGE_INTEGER Zero = { { 0 } };
    IStream *Stream;
    HRESULT hr;

    ZeroMemory(Reference, sizeof(*Reference));
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    if (FAILED(hr))
        return hr;
    hr = CoMarshalInterface(Stream, &IID_IPersist, (IUnknown *)&Object->IPersist_iface, MSHCTX_LOCAL, NULL, Flags);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    IStream_Read(Stream, Reference->Data.Bytes, OBJREF_MAX, &Reference->Size);
    IStream_Release(Stream);
    return hr;
}

static HRESULT UnmarshalObject(const REFERENCE *Reference, IPersist **Out)
{
    LARGE_INTEGER Zero = { { 0 } };
    IStream *Stream;
    HRESULT hr;

    *Out = NULL;
    hr = CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    if (FAILED(hr))
        return hr;
    IStream_Write(Stream, Reference->Data.Bytes, Reference->Size, NULL);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    hr = CoUnmarshalInterface(Stream, &IID_IPersist, (void **)Out);
    IStream_Release(Stream);
    return hr;
}

static HRESULT CallObject(IPersist *Pointer)
{
    CLSID Class;

    return Pointer ? IPersist_GetClassID(Pointer, &Class) : E_POINTER;
}

static HRESULT QueryObject(IPersist *Pointer)
{
    IUnknown *Other;
    HRESULT hr = IPersist_QueryInterface(Pointer, &IID_IPersistFile, (void **)&Other);

    if (hr == S_OK)
        IUnknown_Release(Other);
    return hr;
}

static HRESULT STDMETHODCALLTYPE Shutdown_QueryInterface(IApartmentShutdown *This, REFIID Iid, void **Out)
{
    *Out = This;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Shutdown_AddRef(IApartmentShutdown *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE Shutdown_Release(IApartmentShutdown *This)
{
    return 1;
}

static void STDMETHODCALLTYPE Shutdown_OnUninitialize(IApartmentShutdown *This, UINT64 Identifier)
{
    SetEvent(Leaving);
}

static IApartmentShutdownVtbl ShutdownVtbl = { Shutdown_QueryInterface, Shutdown_AddRef, Shutdown_Release, Shutdown_OnUninitialize };
static IApartmentShutdown Shutdown = { &ShutdownVtbl };

static HRESULT WatchLeave(APARTMENT *Apartment)
{
    HRESULT (WINAPI *Register)(IApartmentShutdown *, UINT64 *, APARTMENT_SHUTDOWN_REGISTRATION_COOKIE *);
    UINT64 Identifier;

    Register = (void *)GetProcAddress(GetModuleHandleW(L"combase"), "RoRegisterForApartmentShutdown");
    return Register(&Shutdown, &Identifier, &Apartment->Watch);
}

static HRESULT PerformAction(APARTMENT *Apartment)
{
    IUnknown *Object = Apartment->Object ? (IUnknown *)&Apartment->Object->IPersist_iface : NULL;

    switch (Apartment->Action)
    {
        case MarshalAction:
            return MarshalObject(Apartment->Object, Apartment->Reference, MSHLFLAGS_NORMAL);
        case UnmarshalAction:
            return UnmarshalObject(Apartment->Reference, &Apartment->Pointer);
        case DisconnectAction:
            return CoDisconnectObject(Object, 0);
        case LockAction:
            return CoLockObjectExternal(Object, TRUE, TRUE);
        case UnlockAction:
            return CoLockObjectExternal(Object, FALSE, TRUE);
        case UseHeldAction:
            return CallObject(Apartment->Held);
        case QueryHeldAction:
            return QueryObject(Apartment->Held);
        case ReleaseHeldAction:
            return Apartment->Held ? IPersist_Release(Apartment->Held) : S_OK;
        case RegisterClassAction:
            return CoRegisterClassObject(&TestClass, Object, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &Apartment->Cookie);
        case RevokeClassAction:
            return CoRevokeClassObject(Apartment->Cookie);
        case WatchLeaveAction:
            return WatchLeave(Apartment);
        case LeaveAction:
            CoUninitialize();
            return S_OK;
    }
    return E_UNEXPECTED;
}

static DWORD WINAPI ApartmentThread(PVOID Parameter)
{
    APARTMENT *Apartment = Parameter;
    BOOL Pump = Apartment->Model == COINIT_APARTMENTTHREADED;
    BOOL Leave;
    MSG Message;

    Apartment->Result = CoInitializeEx(NULL, Apartment->Model);
    SetEvent(Apartment->Done);
    for (;;)
    {
        if (MsgWaitForMultipleObjects(1, &Apartment->Go, FALSE, INFINITE, Pump ? QS_ALLINPUT : 0) != WAIT_OBJECT_0)
        {
            while (PeekMessageW(&Message, NULL, 0, 0, PM_REMOVE))
                DispatchMessageW(&Message);
            continue;
        }
        Leave = Apartment->Action == LeaveAction;
        Apartment->Result = PerformAction(Apartment);
        SetEvent(Apartment->Done);
        if (Leave)
            return 0;
    }
}

static void EnterApartment(APARTMENT *Apartment, DWORD Model)
{
    ZeroMemory(Apartment, sizeof(*Apartment));
    Apartment->Model = Model;
    Apartment->Go = CreateEventW(NULL, FALSE, FALSE, NULL);
    Apartment->Done = CreateEventW(NULL, FALSE, FALSE, NULL);
    Apartment->Thread = CreateThread(NULL, 0, ApartmentThread, Apartment, 0, &Apartment->ThreadId);
    ok_long(WaitForSingleObject(Apartment->Done, GUARD_MS), WAIT_OBJECT_0);
    ok_hex(Apartment->Result, S_OK);
}

static void Begin(APARTMENT *Apartment, ACTION Action, TEST_OBJECT *Object, REFERENCE *Reference)
{
    Apartment->Action = Action;
    Apartment->Object = Object;
    Apartment->Reference = Reference;
    SetEvent(Apartment->Go);
}

static HRESULT Perform(APARTMENT *Apartment, ACTION Action, TEST_OBJECT *Object, REFERENCE *Reference)
{
    Begin(Apartment, Action, Object, Reference);
    ok_long(WaitForSingleObject(Apartment->Done, GUARD_MS), WAIT_OBJECT_0);
    return Apartment->Result;
}

static void CloseApartment(APARTMENT *Apartment)
{
    ok_long(WaitForSingleObject(Apartment->Thread, GUARD_MS), WAIT_OBJECT_0);
    CloseHandle(Apartment->Thread);
    CloseHandle(Apartment->Go);
    CloseHandle(Apartment->Done);
}

static void LeaveApartment(APARTMENT *Apartment)
{
    ok_hex(Perform(Apartment, LeaveAction, NULL, NULL), S_OK);
    CloseApartment(Apartment);
}

static void RunClient(void)
{
    static TEST_OBJECT Own = { { &PersistVtbl }, { &ConnectionVtbl }, NULL, 1 }, Free;
    IPersist *Proxies[PROXY_COUNT] = { NULL };
    HANDLE Handles[2] = { Command, OtherProcess };

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    InitObject(&Free, TRUE, FALSE);
    while (WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, INFINITE) == WAIT_OBJECT_0)
    {
        IPersist **Proxy = &Proxies[Shared->Slot];

        switch (Shared->Command)
        {
            case UnmarshalCommand:
                Shared->Result = UnmarshalObject(&Shared->Reference, Proxy);
                Shared->Pointer = (ULONG_PTR)*Proxy;
                break;
            case CallCommand:
                Shared->Result = CallObject(*Proxy);
                break;
            case ReleaseCommand:
                Shared->Result = S_OK;
                if (*Proxy)
                    IPersist_Release(*Proxy);
                *Proxy = NULL;
                break;
            case MarshalOwnCommand:
                Shared->Result = MarshalObject(&Own, &Shared->Reference, MSHLFLAGS_TABLESTRONG);
                break;
            case MarshalFreeCommand:
                Shared->Result = MarshalObject(&Free, &Shared->Reference, MSHLFLAGS_NORMAL);
                break;
        }
        SetEvent(Answered);
    }
    CoUninitialize();
}

static void TellClient(COMMAND What, UINT Slot)
{
    Shared->Command = What;
    Shared->Slot = Slot;
    SetEvent(Command);
}

static HRESULT ClientAnswer(void)
{
    HANDLE Handles[2] = { Answered, OtherProcess };

    ok_long(WaitForMultipleObjects(ARRAYSIZE(Handles), Handles, FALSE, GUARD_MS), WAIT_OBJECT_0);
    return Shared->Result;
}

static HRESULT AskClient(COMMAND What, UINT Slot)
{
    TellClient(What, Slot);
    return ClientAnswer();
}

static UINT64 GiveToClient(UINT Slot, const REFERENCE *Reference)
{
    Shared->Reference = *Reference;
    ok_hex(AskClient(UnmarshalCommand, Slot), S_OK);
    return Shared->Pointer;
}

static BOOL IsThreadOf(const APARTMENT *Apartments, UINT Count, DWORD ThreadId)
{
    UINT i;

    for (i = 0; i < Count; i++)
        if (Apartments[i].ThreadId == ThreadId)
            return TRUE;
    return FALSE;
}

static void TestIdentity(void)
{
    static const DWORD Models[] = { COINIT_APARTMENTTHREADED, COINIT_APARTMENTTHREADED, COINIT_MULTITHREADED };
    APARTMENT Apartments[ARRAYSIZE(Models)];
    REFERENCE References[ARRAYSIZE(Models)], Again;
    TEST_OBJECT Free, Plain;
    UINT64 First, Pointer;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Models); i++)
        EnterApartment(&Apartments[i], Models[i]);
    InitObject(&Free, TRUE, FALSE);
    InitObject(&Plain, FALSE, FALSE);

    First = 0;
    for (i = 0; i < ARRAYSIZE(Models); i++)
    {
        winetest_push_context("Free-threaded, apartment %u", i);
        ok_hex(Perform(&Apartments[i], MarshalAction, &Free, &References[i]), S_OK);
        ok_hex(References[i].Data.Standard.Flags, FLAGS_FREE_THREADED);
        ok(References[i].Data.Standard.Oxid == References[0].Data.Standard.Oxid, "Another OXID\n");
        ok(References[i].Data.Standard.Oid == References[0].Data.Standard.Oid, "Another OID\n");
        Pointer = GiveToClient(i, &References[i]);
        if (!i)
            First = Pointer;
        ok(Pointer == First, "The client sees another object\n");
        ok_hex(AskClient(CallCommand, i), S_OK);
        ok(!IsThreadOf(Apartments, ARRAYSIZE(Apartments), CallThread), "Called on the thread of an apartment\n");
        ok_long(CallType, APTTYPE_NA);
        ok_long(CallQualifier, APTTYPEQUALIFIER_NA_ON_MTA);
        winetest_pop_context();
    }

    ok_hex(Perform(&Apartments[1], MarshalAction, &Free, &Again), S_OK);
    for (i = 0; i < ARRAYSIZE(Models); i += 2)
    {
        winetest_push_context("Back in apartment %u", i);
        if (i)
            ok_hex(Perform(&Apartments[1], MarshalAction, &Free, &Again), S_OK);
        ok_hex(Perform(&Apartments[i], UnmarshalAction, NULL, &Again), S_OK);
        ok(Apartments[i].Pointer == &Free.IPersist_iface, "Got a proxy\n");
        winetest_pop_context();
    }

    for (i = 0; i < ARRAYSIZE(Models); i++)
        AskClient(ReleaseCommand, i);

    for (i = 0; i < ARRAYSIZE(Models); i++)
    {
        winetest_push_context("Plain, apartment %u", i);
        ok_hex(Perform(&Apartments[i], MarshalAction, &Plain, &References[i]), S_OK);
        ok_hex(References[i].Data.Standard.Flags, 0);
        ok(!i || References[i].Data.Standard.Oxid != References[i - 1].Data.Standard.Oxid, "The same OXID\n");
        Pointer = GiveToClient(i, &References[i]);
        ok(!i || Pointer != First, "The client sees the same object\n");
        First = Pointer;
        ok_hex(AskClient(CallCommand, i), S_OK);
        if (Models[i] == COINIT_APARTMENTTHREADED)
            ok_long(CallThread, Apartments[i].ThreadId);
        else
            ok_long(CallType, APTTYPE_MTA);
        winetest_pop_context();
    }
    for (i = 0; i < ARRAYSIZE(Models); i++)
        AskClient(ReleaseCommand, i);

    for (i = 0; i < ARRAYSIZE(Models); i++)
        LeaveApartment(&Apartments[i]);
    ok_long(Plain.Refs, 1);
}

static struct
{
    REFERENCE Reference;
    IPersist *Held, *Foreign;
    TEST_OBJECT *Object;
    HRESULT Unmarshal, Call, InitSta, InitMta, ForeignCall, NextCall, Class, Disconnect, Marshal;
} Nested;

static void NestedFirst(void)
{
    Nested.Unmarshal = UnmarshalObject(&Nested.Reference, &Nested.Held);
    Nested.Call = CallObject(Nested.Held);
    Nested.InitSta = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Nested.InitMta = CoInitializeEx(NULL, COINIT_MULTITHREADED);
}

static void NestedForeign(void)
{
    IUnknown *Factory;

    Nested.ForeignCall = CallObject(Nested.Foreign);
    Nested.NextCall = CallObject(Nested.Held);
    Nested.Class = CoGetClassObject(&TestClass, CLSCTX_INPROC_SERVER, NULL, &IID_IUnknown, (void **)&Factory);
    if (Nested.Class == S_OK)
        IUnknown_Release(Factory);
}

static void NestedRelease(void)
{
    IPersist_Release(Nested.Held);
}

static void TestProxiesInCall(void)
{
    static const DWORD Models[] = { COINIT_APARTMENTTHREADED, COINIT_MULTITHREADED };
    APARTMENT Apartments[ARRAYSIZE(Models)];
    REFERENCE Reference;
    TEST_OBJECT Free, Factory;
    UINT i;

    for (i = 0; i < ARRAYSIZE(Models); i++)
        EnterApartment(&Apartments[i], Models[i]);
    InitObject(&Free, TRUE, FALSE);
    InitObject(&Factory, TRUE, FALSE);
    ok_hex(Perform(&Apartments[0], MarshalAction, &Free, &Reference), S_OK);
    GiveToClient(0, &Reference);

    ZeroMemory(&Nested, sizeof(Nested));
    ok_hex(AskClient(MarshalOwnCommand, 0), S_OK);
    Nested.Reference = Shared->Reference;
    InCall = NestedFirst;
    ok_hex(AskClient(CallCommand, 0), S_OK);
    ok_hex(Nested.Unmarshal, S_OK);
    ok_hex(Nested.Call, S_OK);
    ok_hex(Nested.InitSta, RPC_E_CHANGED_MODE);
    ok_hex(Nested.InitMta, RPC_E_CHANGED_MODE);

    for (i = 0; i < ARRAYSIZE(Models); i++)
    {
        winetest_push_context("Apartment %u", i);
        Apartments[i].Held = Nested.Held;
        ok_hex(Perform(&Apartments[i], UseHeldAction, NULL, NULL), RPC_E_WRONG_THREAD);
        ok_hex(Perform(&Apartments[i], UnmarshalAction, NULL, &Nested.Reference), S_OK);
        Apartments[i].Held = Apartments[i].Pointer;
        ok_hex(Perform(&Apartments[i], UseHeldAction, NULL, NULL), S_OK);
        ok_hex(Perform(&Apartments[i], RegisterClassAction, &Factory, NULL), S_OK);
        Nested.Foreign = Apartments[i].Pointer;
        InCall = NestedForeign;
        ok_hex(AskClient(CallCommand, 0), S_OK);
        ok_hex(Nested.ForeignCall, RPC_E_WRONG_THREAD);
        ok_hex(Nested.NextCall, S_OK);
        ok_hex(Nested.Class, REGDB_E_CLASSNOTREG);
        ok_hex(Perform(&Apartments[i], RevokeClassAction, NULL, NULL), S_OK);
        Perform(&Apartments[i], ReleaseHeldAction, NULL, NULL);
        winetest_pop_context();
    }

    InCall = NestedRelease;
    ok_hex(AskClient(CallCommand, 0), S_OK);
    ok_hex(Perform(&Apartments[1], RegisterClassAction, &Free, NULL), S_OK);
    ok_hex(Perform(&Apartments[1], RevokeClassAction, NULL, NULL), S_OK);
    ok_hex(AskClient(CallCommand, 0), RPC_E_DISCONNECTED);
    AskClient(ReleaseCommand, 0);
    ok_long(Free.Refs, 1);
    ok_long(Factory.Refs, 1);
    for (i = 0; i < ARRAYSIZE(Models); i++)
        LeaveApartment(&Apartments[i]);
}

static void TestApartmentEnds(void)
{
    APARTMENT Sta, Mta;
    REFERENCE FromSta, FromMta;
    TEST_OBJECT Free;
    UINT64 Pointer;

    EnterApartment(&Sta, COINIT_APARTMENTTHREADED);
    EnterApartment(&Mta, COINIT_MULTITHREADED);
    InitObject(&Free, TRUE, FALSE);

    ok_hex(Perform(&Sta, MarshalAction, &Free, &FromSta), S_OK);
    Pointer = GiveToClient(0, &FromSta);
    LeaveApartment(&Sta);
    ok_hex(AskClient(CallCommand, 0), S_OK);
    ok_hex(Perform(&Mta, MarshalAction, &Free, &FromMta), S_OK);
    ok(FromMta.Data.Standard.Oid == FromSta.Data.Standard.Oid, "Another OID\n");
    ok(GiveToClient(1, &FromMta) == Pointer, "The client sees another object\n");
    LeaveApartment(&Mta);
    ok_long(Free.Refs, 1);
    ok(FAILED(AskClient(CallCommand, 0)), "The object still takes calls\n");
    AskClient(ReleaseCommand, 0);
    AskClient(ReleaseCommand, 1);

    EnterApartment(&Sta, COINIT_APARTMENTTHREADED);
    ok_hex(Perform(&Sta, MarshalAction, &Free, &FromSta), S_OK);
    GiveToClient(0, &FromSta);
    ok_hex(AskClient(CallCommand, 0), S_OK);
    ok_long(CallType, APTTYPE_NA);
    AskClient(ReleaseCommand, 0);
    ok_long(Free.Refs, 1);
    LeaveApartment(&Sta);
}

static void NestedDisconnect(void)
{
    Nested.Disconnect = CoDisconnectObject((IUnknown *)&Nested.Object->IPersist_iface, 0);
    Nested.Marshal = MarshalObject(Nested.Object, &Nested.Reference, MSHLFLAGS_NORMAL);
}

static void NestedMarshal(void)
{
    Nested.Marshal = MarshalObject(Nested.Object, &Nested.Reference, MSHLFLAGS_NORMAL);
}

static void TestDisconnect(BOOL FreeThreaded)
{
    APARTMENT Apartments[2];
    REFERENCE References[2], Again;
    TEST_OBJECT Object;
    UINT i;

    winetest_push_context(FreeThreaded ? "Free-threaded" : "Plain");
    EnterApartment(&Apartments[0], FreeThreaded ? COINIT_APARTMENTTHREADED : COINIT_MULTITHREADED);
    EnterApartment(&Apartments[1], COINIT_MULTITHREADED);
    for (i = 0; i < ARRAYSIZE(Apartments); i++)
    {
        winetest_push_context("Disconnected by apartment %u", i);
        InitObject(&Object, FreeThreaded, FALSE);
        ok_hex(Perform(&Apartments[0], MarshalAction, &Object, &References[0]), S_OK);
        ok_hex(Perform(&Apartments[1], MarshalAction, &Object, &References[1]), S_OK);
        GiveToClient(0, &References[0]);
        GiveToClient(1, &References[1]);
        ok_hex(Perform(&Apartments[i], DisconnectAction, &Object, NULL), S_OK);
        ok_long(Object.Refs, 1);
        ok_hex(AskClient(CallCommand, 0), RPC_E_DISCONNECTED);
        ok_hex(AskClient(CallCommand, 1), RPC_E_DISCONNECTED);
        ok_hex(Perform(&Apartments[i], DisconnectAction, &Object, NULL), S_OK);
        ok_hex(Perform(&Apartments[i], MarshalAction, &Object, &Again), S_OK);
        ok(Again.Data.Standard.Oid != References[0].Data.Standard.Oid, "The same OID\n");
        GiveToClient(2, &Again);
        ok_hex(AskClient(CallCommand, 2), S_OK);

        ZeroMemory(&Nested, sizeof(Nested));
        Nested.Object = &Object;
        InCall = NestedDisconnect;
        ok_hex(AskClient(CallCommand, 2), S_OK);
        ok_hex(Nested.Disconnect, S_OK);
        ok_hex(Nested.Marshal, S_OK);
        ok(Nested.Reference.Data.Standard.Oid != Again.Data.Standard.Oid, "The same OID\n");
        GiveToClient(3, &Nested.Reference);
        ok_hex(AskClient(CallCommand, 2), RPC_E_DISCONNECTED);
        ok_hex(AskClient(CallCommand, 3), S_OK);
        AskClient(ReleaseCommand, 0);
        AskClient(ReleaseCommand, 1);
        AskClient(ReleaseCommand, 2);
        AskClient(ReleaseCommand, 3);
        ok_long(Object.Refs, 1);
        winetest_pop_context();
    }
    LeaveApartment(&Apartments[0]);
    LeaveApartment(&Apartments[1]);
    winetest_pop_context();
}

static void TestLock(void)
{
    APARTMENT Sta, Mta;
    REFERENCE Reference, Again;
    TEST_OBJECT Free;

    EnterApartment(&Sta, COINIT_APARTMENTTHREADED);
    EnterApartment(&Mta, COINIT_MULTITHREADED);
    InitObject(&Free, TRUE, FALSE);
    ok_hex(Perform(&Sta, LockAction, &Free, NULL), S_OK);
    ok(Free.Refs > 1, "The lock holds no reference\n");
    ok_hex(Perform(&Mta, MarshalAction, &Free, &Reference), S_OK);
    GiveToClient(0, &Reference);
    AskClient(ReleaseCommand, 0);
    ok(Free.Refs > 1, "The lock is gone\n");
    ok_hex(Perform(&Sta, MarshalAction, &Free, &Again), S_OK);
    ok(Again.Data.Standard.Oid == Reference.Data.Standard.Oid, "Another OID\n");
    GiveToClient(0, &Again);
    AskClient(ReleaseCommand, 0);
    ok_hex(Perform(&Mta, UnlockAction, &Free, NULL), S_OK);
    ok_long(Free.Refs, 1);
    LeaveApartment(&Sta);
    LeaveApartment(&Mta);
}

/* A second marshal runs at the point where the first one has not published the identity yet */
static void TestMarshalDuringMarshal(BOOL FreeThreaded)
{
    REFERENCE Outer;
    APARTMENT Mta;
    TEST_OBJECT Object;
    UINT64 Pointer;

    winetest_push_context(FreeThreaded ? "Free-threaded" : "Plain");
    EnterApartment(&Mta, COINIT_MULTITHREADED);
    InitObject(&Object, FreeThreaded, TRUE);
    ZeroMemory(&Nested, sizeof(Nested));
    Nested.Object = &Object;
    Nested.Marshal = E_PENDING;
    Object.OnQueryConnection = NestedMarshal;
    ok_hex(Perform(&Mta, MarshalAction, &Object, &Outer), S_OK);
    ok_hex(Nested.Marshal, S_OK);
    ok(Nested.Reference.Data.Standard.Oid == Outer.Data.Standard.Oid, "Two OIDs for one object\n");
    Pointer = GiveToClient(0, &Outer);
    ok(GiveToClient(1, &Nested.Reference) == Pointer, "The client sees two objects\n");
    ok_hex(AskClient(CallCommand, 1), S_OK);
    AskClient(ReleaseCommand, 0);
    AskClient(ReleaseCommand, 1);
    ok_long(Object.Refs, 1);
    LeaveApartment(&Mta);
    winetest_pop_context();
}

/* The object is marshaled again while the release of its last external reference is under way */
static void TestMarshalDuringLastRelease(BOOL FreeThreaded)
{
    REFERENCE Reference;
    APARTMENT Mta;
    TEST_OBJECT Object;

    winetest_push_context(FreeThreaded ? "Free-threaded" : "Plain");
    EnterApartment(&Mta, COINIT_MULTITHREADED);
    InitObject(&Object, FreeThreaded, TRUE);
    ok_hex(Perform(&Mta, MarshalAction, &Object, &Reference), S_OK);
    GiveToClient(0, &Reference);
    ZeroMemory(&Nested, sizeof(Nested));
    Nested.Object = &Object;
    Nested.Marshal = E_PENDING;
    Object.OnLastConnection = NestedMarshal;
    AskClient(ReleaseCommand, 0);
    ok_hex(Nested.Marshal, S_OK);
    GiveToClient(1, &Nested.Reference);
    ok_hex(AskClient(CallCommand, 1), S_OK);
    AskClient(ReleaseCommand, 1);
    ok_long(Object.Refs, 1);
    LeaveApartment(&Mta);
    winetest_pop_context();
}

static APARTMENT *Other;

static void NestedQuery(void)
{
    Nested.Disconnect = CoDisconnectObject((IUnknown *)&Nested.Object->IPersist_iface, 0);
    Nested.Call = Perform(Other, QueryHeldAction, NULL, NULL);
}

/* A call keeps the object busy while it is disconnected and another client asks for an interface */
static void TestQueryAfterDisconnect(void)
{
    APARTMENT Stas[2], Mta;
    REFERENCE References[2];
    TEST_OBJECT Object;
    UINT i;

    EnterApartment(&Mta, COINIT_MULTITHREADED);
    InitObject(&Object, FALSE, FALSE);
    for (i = 0; i < ARRAYSIZE(Stas); i++)
    {
        EnterApartment(&Stas[i], COINIT_APARTMENTTHREADED);
        ok_hex(Perform(&Mta, MarshalAction, &Object, &References[i]), S_OK);
        ok_hex(Perform(&Stas[i], UnmarshalAction, NULL, &References[i]), S_OK);
        Stas[i].Held = Stas[i].Pointer;
    }
    ZeroMemory(&Nested, sizeof(Nested));
    Nested.Object = &Object;
    Other = &Stas[1];
    InCall = NestedQuery;
    ok_hex(Perform(&Stas[0], UseHeldAction, NULL, NULL), S_OK);
    ok_hex(Nested.Disconnect, S_OK);
    ok_hex(Nested.Call, CO_E_OBJNOTCONNECTED);
    ok_long(Object.Refs, 1);
    for (i = 0; i < ARRAYSIZE(Stas); i++)
    {
        Perform(&Stas[i], ReleaseHeldAction, NULL, NULL);
        LeaveApartment(&Stas[i]);
    }
    LeaveApartment(&Mta);
}

static void NestedCreate(void)
{
    IUnknown *Hosted;

    Nested.Call = CoCreateInstance(&ApartmentClass, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&Hosted);
    if (Nested.Call == S_OK)
        IUnknown_Release(Hosted);
}

/* The thread that COM starts for objects of another threading model does not keep COM in use */
static void TestHostedObject(void)
{
    REFERENCE Reference;
    TEST_OBJECT Free;
    APARTMENT Sta;

    EnterApartment(&Sta, COINIT_APARTMENTTHREADED);
    InitObject(&Free, TRUE, FALSE);
    ok_hex(Perform(&Sta, MarshalAction, &Free, &Reference), S_OK);
    GiveToClient(0, &Reference);
    ZeroMemory(&Nested, sizeof(Nested));
    InCall = NestedCreate;
    ok_hex(AskClient(CallCommand, 0), S_OK);
    ok_hex(Nested.Call, S_OK);
    LeaveApartment(&Sta);
    ok_long(Free.Refs, 1);
    ok(FAILED(AskClient(CallCommand, 0)), "The object still takes calls\n");
    AskClient(ReleaseCommand, 0);
}

static void NestedOtherLeaves(void)
{
    Nested.Unmarshal = UnmarshalObject(&Nested.Reference, &Nested.Held);
    Nested.Call = CallObject(Nested.Held);
    SetEvent(Entered);
    Nested.Disconnect = WaitForSingleObject(Leaving, GUARD_MS);
    Perform(Other, LeaveAction, NULL, NULL);
    Nested.NextCall = CallObject(Nested.Held);
    if (Nested.Held)
        IPersist_Release(Nested.Held);
}

/* A call still runs in the closed multithreaded apartment when the last other one ends */
static void TestProxyWhileLeaving(void)
{
    REFERENCE Reference;
    APARTMENT Sta, Mta;
    TEST_OBJECT Plain;

    EnterApartment(&Sta, COINIT_APARTMENTTHREADED);
    EnterApartment(&Mta, COINIT_MULTITHREADED);
    InitObject(&Plain, FALSE, FALSE);
    ok_hex(Perform(&Mta, MarshalAction, &Plain, &Reference), S_OK);
    ok_hex(Perform(&Mta, WatchLeaveAction, NULL, NULL), S_OK);
    GiveToClient(0, &Reference);
    ZeroMemory(&Nested, sizeof(Nested));
    ok_hex(AskClient(MarshalFreeCommand, 0), S_OK);
    Nested.Reference = Shared->Reference;
    Other = &Sta;
    InCall = NestedOtherLeaves;
    TellClient(CallCommand, 0);
    ok_long(WaitForSingleObject(Entered, GUARD_MS), WAIT_OBJECT_0);
    LeaveApartment(&Mta);
    ClientAnswer();
    CloseApartment(&Sta);
    ok_hex(Nested.Unmarshal, S_OK);
    ok_hex(Nested.Call, S_OK);
    ok_long(Nested.Disconnect, WAIT_OBJECT_0);
    ok_hex(Nested.NextCall, S_OK);
    ok_long(Plain.Refs, 1);
    AskClient(ReleaseCommand, 0);
}

/* A client keeps the proxy of an object whose server left COM and entered it again with another object */
static void TestIdentityAfterRestart(void)
{
    REFERENCE First, Second;
    TEST_OBJECT Old, New;
    APARTMENT Sta;
    UINT64 Pointer;

    InitObject(&Old, TRUE, FALSE);
    InitObject(&New, TRUE, FALSE);

    EnterApartment(&Sta, COINIT_APARTMENTTHREADED);
    ok_hex(Perform(&Sta, MarshalAction, &Old, &First), S_OK);
    Pointer = GiveToClient(0, &First);
    ok_hex(AskClient(CallCommand, 0), S_OK);
    LeaveApartment(&Sta);

    EnterApartment(&Sta, COINIT_APARTMENTTHREADED);
    ok_hex(Perform(&Sta, MarshalAction, &New, &Second), S_OK);
    trace("Old OXID %I64x OID %I64x, new OXID %I64x OID %I64x\n",
          First.Data.Standard.Oxid, First.Data.Standard.Oid, Second.Data.Standard.Oxid, Second.Data.Standard.Oid);
    ok(Second.Data.Standard.Oid != First.Data.Standard.Oid, "Two objects with the same OID\n");
    ok(GiveToClient(1, &Second) != Pointer, "The client got the proxy of the old object\n");
    ok_hex(AskClient(CallCommand, 1), S_OK);
    ok(FAILED(AskClient(CallCommand, 0)), "The old object still takes calls\n");
    AskClient(ReleaseCommand, 0);
    AskClient(ReleaseCommand, 1);
    ok_long(Old.Refs, 1);
    ok_long(New.Refs, 1);
    LeaveApartment(&Sta);
}

START_TEST(FreeThreadedIdentity)
{
    WCHAR Name[64], Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Section;
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    BOOL Client = Count >= 3;
    DWORD Id = Client ? strtoul(Arguments[2], NULL, 10) : GetCurrentProcessId();

    swprintf(Name, ARRAYSIZE(Name), L"FreeThreadedIdentity_%lu_section", Id);
    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(SHARED), Name);
    Shared = MapViewOfFile(Section, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    swprintf(Name, ARRAYSIZE(Name), L"FreeThreadedIdentity_%lu_command", Id);
    Command = CreateEventW(NULL, FALSE, FALSE, Name);
    swprintf(Name, ARRAYSIZE(Name), L"FreeThreadedIdentity_%lu_answered", Id);
    Answered = CreateEventW(NULL, FALSE, FALSE, Name);
    ok(Shared && Command && Answered, "Could not create the shared objects\n");
    if (!Shared || !Command || !Answered)
        return;

    if (Client)
    {
        OtherProcess = OpenProcess(SYNCHRONIZE, FALSE, Id);
        ok(OtherProcess != NULL, "OpenProcess failed with %lu\n", GetLastError());
        if (OtherProcess)
            RunClient();
        return;
    }

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" FreeThreadedIdentity %lu", Path, Id);
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
        return;
    }
    OtherProcess = Process.hProcess;
    Leaving = CreateEventW(NULL, FALSE, FALSE, NULL);
    Entered = CreateEventW(NULL, FALSE, FALSE, NULL);

    TestIdentity();
    TestProxiesInCall();
    TestApartmentEnds();
    TestDisconnect(TRUE);
    TestDisconnect(FALSE);
    TestLock();
    TestMarshalDuringMarshal(TRUE);
    TestMarshalDuringMarshal(FALSE);
    TestMarshalDuringLastRelease(TRUE);
    TestMarshalDuringLastRelease(FALSE);
    TestQueryAfterDisconnect();
    TestProxyWhileLeaving();
    TestHostedObject();
    TestIdentityAfterRestart();

    CloseHandle(Process.hThread);
    TerminateProcess(Process.hProcess, 0);
    WaitForSingleObject(Process.hProcess, GUARD_MS);
    CloseHandle(Process.hProcess);
}
