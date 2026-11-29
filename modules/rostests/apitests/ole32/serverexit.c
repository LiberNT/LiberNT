/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Tests that a local server killed with its classes registered does not stay referenced
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#define COBJMACROS
#include <wine/test.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <stdio.h>

static const CLSID CLSID_TestServerExit = { 0x8e2b47d1, 0x3f60, 0x4c2e, { 0xa1, 0x7d, 0x52, 0x0c, 0x9b, 0x64, 0x13, 0xe7 } };

static HRESULT WINAPI Factory_QueryInterface(IClassFactory *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IClassFactory))
    {
        *ppv = iface;
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Factory_AddRef(IClassFactory *iface)
{
    return 2;
}

static ULONG WINAPI Factory_Release(IClassFactory *iface)
{
    return 1;
}

static HRESULT WINAPI Factory_CreateInstance(IClassFactory *iface, IUnknown *outer, REFIID riid, void **ppv)
{
    *ppv = NULL;
    return E_NOTIMPL;
}

static HRESULT WINAPI Factory_LockServer(IClassFactory *iface, BOOL lock)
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

static void RunServer(const char *EventString)
{
    HANDLE Event;
    DWORD Cookie;
    HRESULT hr;

    if (sscanf(EventString, "%p", &Event) != 1)
        return;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoRegisterClassObject(&CLSID_TestServerExit, (IUnknown *)&Factory, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &Cookie);
    ok(hr == S_OK, "CoRegisterClassObject failed, hr %#lx\n", hr);
    SetEvent(Event);
    Sleep(INFINITE);
}

static BOOL IsProcessReferenced(DWORD ProcessId, const FILETIME *CreationTime)
{
    FILETIME Creation, Exit, Kernel, User;
    HANDLE Process;
    BOOL Same = FALSE;

    Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
    if (!Process)
        return FALSE;
    if (GetProcessTimes(Process, &Creation, &Exit, &Kernel, &User))
        Same = CompareFileTime(&Creation, CreationTime) == 0;
    CloseHandle(Process);
    return Same;
}

START_TEST(serverexit)
{
    SECURITY_ATTRIBUTES Attributes = { sizeof(Attributes), NULL, TRUE };
    STARTUPINFOA StartupInfo = { sizeof(StartupInfo) };
    PROCESS_INFORMATION ProcessInfo;
    FILETIME Creation, Exit, Kernel, User;
    char CommandLine[MAX_PATH + 64];
    HANDLE Event;
    DWORD Waited;
    BOOL Referenced = TRUE;
    char **Argv;
    int Argc;

    Argc = winetest_get_mainargs(&Argv);
    if (Argc >= 4 && !strcmp(Argv[2], "server"))
    {
        RunServer(Argv[3]);
        return;
    }

    Event = CreateEventA(&Attributes, FALSE, FALSE, NULL);
    ok(Event != NULL, "CreateEventA failed with error %lu\n", GetLastError());
    snprintf(CommandLine, sizeof(CommandLine), "\"%s\" serverexit server %p", Argv[0], Event);
    if (!CreateProcessA(NULL, CommandLine, NULL, NULL, TRUE, 0, NULL, NULL, &StartupInfo, &ProcessInfo))
    {
        skip("CreateProcessA failed with error %lu\n", GetLastError());
        CloseHandle(Event);
        return;
    }
    ok(WaitForSingleObject(Event, 10000) == WAIT_OBJECT_0, "The server did not register its class\n");

    TerminateProcess(ProcessInfo.hProcess, 1);
    ok(WaitForSingleObject(ProcessInfo.hProcess, 10000) == WAIT_OBJECT_0, "The server did not end\n");
    ok(GetProcessTimes(ProcessInfo.hProcess, &Creation, &Exit, &Kernel, &User), "GetProcessTimes failed with error %lu\n", GetLastError());
    CloseHandle(ProcessInfo.hThread);
    CloseHandle(ProcessInfo.hProcess);
    CloseHandle(Event);

    for (Waited = 0; Waited < 5000; Waited += 100)
    {
        Referenced = IsProcessReferenced(ProcessInfo.dwProcessId, &Creation);
        if (!Referenced)
            break;
        Sleep(100);
    }
    trace("server %lu referenced=%d after %lu ms\n", ProcessInfo.dwProcessId, Referenced, Waited);
    ok(!Referenced, "The ended server is still referenced after %lu ms\n", Waited);
}
