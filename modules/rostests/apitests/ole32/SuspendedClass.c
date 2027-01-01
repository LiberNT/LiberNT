/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that other processes only see the class objects a server has not suspended
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <stdio.h>

#define GUARD_MS 30000
#define NOTHING_TO_RESUME HRESULT_FROM_WIN32(RPC_X_INVALID_BOUND)

/*
 * One letter is one step of the server, in the order of the string:
 * n registers the class, s registers it suspended, u does so for a single use, l registers it for the own process
 * R resumes, S suspends, P releases the last server process reference, V revokes
 * c asks for the class from another process, i asks for it inside the server
 */
static const struct
{
    const char *Steps;
    HRESULT Results[8];
} Tests[] =
{
#define NONE REGDB_E_CLASSNOTREG
    { "scRcRc", { S_OK, NONE, S_OK, S_OK, NOTHING_TO_RESUME, S_OK } },
    { "scRcScRc", { S_OK, NONE, S_OK, S_OK, S_OK, NONE, NOTHING_TO_RESUME, NONE } },
    { "ncScRc", { S_OK, S_OK, S_OK, NONE, NOTHING_TO_RESUME, NONE } },
    { "ncPcRc", { S_OK, S_OK, S_OK, NONE, NOTHING_TO_RESUME, NONE } },
    { "scSRc", { S_OK, NONE, S_OK, S_OK, S_OK } },
    { "sPcRc", { S_OK, S_OK, NONE, S_OK, NONE } },
    { "nPnc", { S_OK, S_OK, S_OK, NONE } },
    { "Pnc", { S_OK, S_OK, NONE } },
    { "ucRcc", { S_OK, NONE, S_OK, S_OK, NONE } },
    { "sVRc", { S_OK, S_OK, NOTHING_TO_RESUME, NONE } },
    { "nScVnc", { S_OK, S_OK, NONE, S_OK, S_OK, S_OK } },
    { "nScVscRc", { S_OK, S_OK, NONE, S_OK, S_OK, NONE, S_OK, S_OK } },
    { "R", { S_OK } },
    { "nRc", { S_OK, NOTHING_TO_RESUME, S_OK } },
    { "SncRc", { S_OK, S_OK, S_OK, NOTHING_TO_RESUME, S_OK } },
    { "siRi", { S_OK, NONE, S_OK, S_OK } },
    { "niSiRi", { S_OK, S_OK, S_OK, NONE, NOTHING_TO_RESUME, S_OK } },
    { "nPiRi", { S_OK, S_OK, NONE, NOTHING_TO_RESUME, S_OK } },
    { "lSiRi", { S_OK, S_OK, S_OK, NOTHING_TO_RESUME, S_OK } },
#undef NONE
};

typedef struct _SHARED
{
    char Step;
    HRESULT Result;
} SHARED;

static const CLSID TestClass = { 0x7b1c3a52, 0x0d4e, 0x4f19, { 0xa3, 0x6b, 0x91, 0x5e, 0x28, 0xc4, 0x70, 0x1d } };
static HANDLE Command, Done;
static SHARED *Shared;

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *This, REFIID Iid, void **Out)
{
    *Out = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown) && !IsEqualIID(Iid, &IID_IClassFactory))
        return E_NOINTERFACE;
    *Out = This;
    return S_OK;
}

static ULONG WINAPI Factory_AddRef(IClassFactory *This)
{
    return 2;
}

static ULONG WINAPI Factory_Release(IClassFactory *This)
{
    return 1;
}

static HRESULT WINAPI Factory_CreateInstance(IClassFactory *This, IUnknown *Outer, REFIID Iid, void **Out)
{
    *Out = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *This, BOOL Lock)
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
static IClassFactory Factory = { &FactoryVtbl };

static HRESULT Register(DWORD Context, DWORD Flags, DWORD *Cookie)
{
    return CoRegisterClassObject(&TestClass, (IUnknown *)&Factory, Context, Flags, Cookie);
}

static HRESULT GetClass(DWORD Context)
{
    IUnknown *Object = NULL;
    HRESULT Result = CoGetClassObject(&TestClass, Context, NULL, &IID_IUnknown, (void **)&Object);

    ok((Object != NULL) == SUCCEEDED(Result), "Got object %p with %08lx\n", Object, Result);
    if (Object)
        IUnknown_Release(Object);
    return Result;
}

static HRESULT RunStep(char Step, DWORD *Cookie)
{
    switch (Step)
    {
        case 'n':
            return Register(CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, Cookie);
        case 's':
            return Register(CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE | REGCLS_SUSPENDED, Cookie);
        case 'u':
            return Register(CLSCTX_LOCAL_SERVER, REGCLS_SINGLEUSE | REGCLS_SUSPENDED, Cookie);
        case 'l':
            return Register(CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, Cookie);
        case 'R':
            return CoResumeClassObjects();
        case 'S':
            return CoSuspendClassObjects();
        case 'P':
            CoAddRefServerProcess();
            return CoReleaseServerProcess();
        case 'V':
            return CoRevokeClassObject(*Cookie);
        case 'i':
            return GetClass(CLSCTX_INPROC_SERVER);
    }
    return E_UNEXPECTED;
}

static void RunServer(void)
{
    DWORD Cookie = 0;

    ok_hex(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
    while (WaitForSingleObject(Command, GUARD_MS) == WAIT_OBJECT_0 && Shared->Step)
    {
        Shared->Result = RunStep(Shared->Step, &Cookie);
        SetEvent(Done);
    }
    CoUninitialize();
}

static void RunClient(const char *Steps, const HRESULT *Results)
{
    HRESULT Result;
    ULONG i;

    for (i = 0; Steps[i]; i++)
    {
        if (Steps[i] == 'c')
        {
            Result = GetClass(CLSCTX_LOCAL_SERVER);
        }
        else
        {
            Shared->Step = Steps[i];
            SetEvent(Command);
            ok(WaitForSingleObject(Done, GUARD_MS) == WAIT_OBJECT_0, "%s, step %lu did not finish\n", Steps, i);
            Result = Shared->Result;
        }
        ok(Result == Results[i], "%s, step %lu (%c): got %08lx, expected %08lx\n", Steps, i, Steps[i], Result, Results[i]);
    }
    Shared->Step = 0;
    SetEvent(Command);
}

START_TEST(SuspendedClass)
{
    WCHAR Name[64], Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    STARTUPINFOW Startup = { sizeof(Startup) };
    PROCESS_INFORMATION Process;
    HANDLE Section;
    ULONG i;
    char **Arguments;
    int Count = winetest_get_mainargs(&Arguments);
    BOOL Server = Count >= 3;
    DWORD Id = Server ? strtoul(Arguments[2], NULL, 10) : GetCurrentProcessId();

    swprintf(Name, ARRAYSIZE(Name), L"SuspendedClass_%lu_section", Id);
    Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(*Shared), Name);
    Shared = MapViewOfFile(Section, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    swprintf(Name, ARRAYSIZE(Name), L"SuspendedClass_%lu_command", Id);
    Command = CreateEventW(NULL, FALSE, FALSE, Name);
    swprintf(Name, ARRAYSIZE(Name), L"SuspendedClass_%lu_done", Id);
    Done = CreateEventW(NULL, FALSE, FALSE, Name);
    ok(Shared && Command && Done, "Could not create the shared objects\n");
    if (!Shared || !Command || !Done)
        return;

    if (Server)
    {
        RunServer();
        return;
    }

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" SuspendedClass %lu", Path, Id);
    ok_hex(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        {
            ok(FALSE, "CreateProcessW failed with %lu\n", GetLastError());
            break;
        }
        RunClient(Tests[i].Steps, Tests[i].Results);
        winetest_wait_child_process(Process.hProcess);
        CloseHandle(Process.hThread);
        CloseHandle(Process.hProcess);
    }
    CoUninitialize();
}
