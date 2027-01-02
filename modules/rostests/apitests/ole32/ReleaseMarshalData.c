/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that marshal data can be released twice and does not outlive its COM session
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <stdio.h>

#define GUARD_MS 20000

typedef struct _TEST_OBJECT
{
    IPersist IPersist_iface;
    IUnknown *Marshaler;
    LONG Refs;
} TEST_OBJECT;

typedef struct _CALL
{
    IStream *Stream;
    HRESULT Unmarshal, Call;
} CALL;

static HRESULT STDMETHODCALLTYPE Persist_QueryInterface(IPersist *This, REFIID Iid, void **Out)
{
    TEST_OBJECT *Object = CONTAINING_RECORD(This, TEST_OBJECT, IPersist_iface);

    *Out = NULL;
    if (Object->Marshaler && IsEqualIID(Iid, &IID_IMarshal))
        return IUnknown_QueryInterface(Object->Marshaler, Iid, Out);
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IPersist))
        return E_NOINTERFACE;
    *Out = This;
    InterlockedIncrement(&Object->Refs);
    return S_OK;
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
    *Class = IID_IPersist;
    return S_OK;
}

static IPersistVtbl PersistVtbl = { Persist_QueryInterface, Persist_AddRef, Persist_Release, Persist_GetClassID };

static DWORD WINAPI CallThread(PVOID Parameter)
{
    CALL *Call = Parameter;
    IPersist *Pointer;
    CLSID Class;

    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    Call->Unmarshal = CoUnmarshalInterface(Call->Stream, &IID_IPersist, (void **)&Pointer);
    if (Call->Unmarshal == S_OK)
    {
        Call->Call = IPersist_GetClassID(Pointer, &Class);
        IPersist_Release(Pointer);
    }
    CoUninitialize();
    return 0;
}

static void ReleaseTwice(BOOL FreeThreaded)
{
    TEST_OBJECT Object = { { &PersistVtbl }, NULL, 1 };
    IUnknown *Unknown = (IUnknown *)&Object.IPersist_iface;
    CALL Call = { NULL, E_PENDING, E_PENDING };
    LARGE_INTEGER Zero = { { 0 } };
    IStream *Stream;
    HANDLE Thread;
    HRESULT hr;
    UINT i;

    ok_hex(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
    if (FreeThreaded)
        ok_hex(CoCreateFreeThreadedMarshaler(Unknown, &Object.Marshaler), S_OK);
    CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    CreateStreamOnHGlobal(NULL, TRUE, &Call.Stream);

    ok_hex(CoLockObjectExternal(Unknown, TRUE, FALSE), S_OK);
    ok_hex(CoMarshalInterface(Stream, &IID_IPersist, Unknown, MSHCTX_LOCAL, NULL, MSHLFLAGS_TABLEWEAK), S_OK);
    for (i = 1; i <= 2; i++)
    {
        IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
        hr = CoReleaseMarshalData(Stream);
        ok(hr == S_OK, "Release %u gave 0x%08lx\n", i, hr);
    }

    ok_hex(CoMarshalInterface(Call.Stream, &IID_IPersist, Unknown, MSHCTX_LOCAL, NULL, MSHLFLAGS_NORMAL), S_OK);
    IStream_Seek(Call.Stream, Zero, STREAM_SEEK_SET, NULL);
    Thread = CreateThread(NULL, 0, CallThread, &Call, 0, NULL);
    ok_long(WaitForSingleObject(Thread, GUARD_MS), WAIT_OBJECT_0);
    CloseHandle(Thread);
    ok_hex(Call.Unmarshal, S_OK);
    ok_hex(Call.Call, S_OK);

    ok_hex(CoLockObjectExternal(Unknown, FALSE, FALSE), S_OK);
    ok_long(Object.Refs, 1);
    IStream_Release(Stream);
    IStream_Release(Call.Stream);
    CoUninitialize();
}

static UINT64 GetOid(IStream *Stream)
{
    const LARGE_INTEGER Offset = { { 40 } }, Zero = { { 0 } };
    UINT64 Oid = 0;

    IStream_Seek(Stream, Offset, STREAM_SEEK_SET, NULL);
    IStream_Read(Stream, &Oid, sizeof(Oid), NULL);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    return Oid;
}

/* The data of an object must not lead to another object after its thread left COM and entered it again */
static void UseStaleData(BOOL FreeThreaded)
{
    TEST_OBJECT Objects[2] = { { { &PersistVtbl }, NULL, 1 }, { { &PersistVtbl }, NULL, 1 } };
    const LARGE_INTEGER Zero = { { 0 } };
    IStream *Streams[2];
    IPersist *Pointer;
    HRESULT hr;
    LONG Refs;
    UINT i;

    for (i = 0; i < 2; i++)
    {
        IUnknown *Unknown = (IUnknown *)&Objects[i].IPersist_iface;

        ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
        if (FreeThreaded)
            ok_hex(CoCreateFreeThreadedMarshaler(Unknown, &Objects[i].Marshaler), S_OK);
        CreateStreamOnHGlobal(NULL, TRUE, &Streams[i]);
        ok_hex(CoMarshalInterface(Streams[i], &IID_IPersist, Unknown, MSHCTX_LOCAL, NULL, MSHLFLAGS_NORMAL), S_OK);
        if (!i)
            CoUninitialize();
    }
    ok(GetOid(Streams[0]) != GetOid(Streams[1]), "Two objects with the same OID\n");

    Refs = Objects[1].Refs;
    Pointer = NULL;
    hr = CoUnmarshalInterface(Streams[0], &IID_IPersist, (void **)&Pointer);
    trace("Unmarshal stale data: 0x%08lx\n", hr);
    ok(FAILED(hr) && !Pointer, "Stale data gave 0x%08lx, %p\n", hr, Pointer);
    IStream_Seek(Streams[0], Zero, STREAM_SEEK_SET, NULL);
    hr = CoReleaseMarshalData(Streams[0]);
    trace("Release stale data: 0x%08lx\n", hr);
    ok_long(Objects[1].Refs, Refs);

    ok_hex(CoUnmarshalInterface(Streams[1], &IID_IPersist, (void **)&Pointer), S_OK);
    ok(Pointer == &Objects[1].IPersist_iface, "Got %p\n", Pointer);
    if (Pointer)
        IPersist_Release(Pointer);
    CoUninitialize();
    for (i = 0; i < 2; i++)
    {
        ok_long(Objects[i].Refs, 1);
        IStream_Release(Streams[i]);
    }
}

static void UseDisconnectedData(BOOL FreeThreaded)
{
    TEST_OBJECT Object = { { &PersistVtbl }, NULL, 1 };
    IUnknown *Unknown = (IUnknown *)&Object.IPersist_iface;
    const LARGE_INTEGER Zero = { { 0 } };
    IPersist *Pointer = NULL;
    IStream *Stream;
    HRESULT hr;

    ok_hex(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED), S_OK);
    if (FreeThreaded)
        ok_hex(CoCreateFreeThreadedMarshaler(Unknown, &Object.Marshaler), S_OK);
    CreateStreamOnHGlobal(NULL, TRUE, &Stream);
    ok_hex(CoMarshalInterface(Stream, &IID_IPersist, Unknown, MSHCTX_LOCAL, NULL, MSHLFLAGS_NORMAL), S_OK);
    ok_hex(CoDisconnectObject(Unknown, 0), S_OK);
    ok_long(Object.Refs, 1);
    IStream_Seek(Stream, Zero, STREAM_SEEK_SET, NULL);
    hr = CoUnmarshalInterface(Stream, &IID_IPersist, (void **)&Pointer);
    trace("Unmarshal disconnected data: 0x%08lx\n", hr);
    ok(FAILED(hr) && !Pointer, "Disconnected data gave 0x%08lx, %p\n", hr, Pointer);
    IStream_Release(Stream);
    CoUninitialize();
    ok_long(Object.Refs, 1);
}

static const struct
{
    const char *Name;
    void (*Run)(BOOL FreeThreaded);
} Cases[] =
{
    { "Two releases", ReleaseTwice },
    { "Stale data", UseStaleData },
    { "Disconnected data", UseDisconnectedData },
};

static void RunChild(UINT Case, BOOL FreeThreaded)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    PROCESS_INFORMATION Process;
    DWORD Wait, Code = 0;

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" ReleaseMarshalData %u %d", Path, Case, FreeThreaded);
    fflush(stdout);
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &Startup, &Process))
    {
        ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
        return;
    }
    Wait = WaitForSingleObject(Process.hProcess, 3 * GUARD_MS);
    if (Wait != WAIT_OBJECT_0)
        TerminateProcess(Process.hProcess, ERROR_TIMEOUT);
    WaitForSingleObject(Process.hProcess, GUARD_MS);
    GetExitCodeProcess(Process.hProcess, &Code);
    ok(Wait == WAIT_OBJECT_0 && !Code, "%s, %s: the process ended with 0x%08lx, wait %lu\n",
       Cases[Case].Name, FreeThreaded ? "Free-threaded" : "Plain", Code, Wait);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
}

START_TEST(ReleaseMarshalData)
{
    char **Arguments;
    UINT Case;

    if (winetest_get_mainargs(&Arguments) >= 4)
    {
        SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
        Case = strtoul(Arguments[2], NULL, 10);
        if (Case < ARRAYSIZE(Cases))
            Cases[Case].Run(atoi(Arguments[3]));
        return;
    }
    for (Case = 0; Case < ARRAYSIZE(Cases); Case++)
    {
        RunChild(Case, FALSE);
        RunChild(Case, TRUE);
    }
}
