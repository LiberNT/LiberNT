/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests a class that is revoked while CoRegisterClassObject still registers it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <initguid.h>
#include <objbase.h>
#include <servprov.h>
#include <stdio.h>

#define GUARD_MS 60000

static const CLSID TestClass = { 0x5d0a7c31, 0x94be, 0x4f17, { 0xa6, 0x0d, 0x3b, 0x71, 0xe2, 0x58, 0xc9, 0x04 } };
static const CLSID FactoryClass = { 0x5d0a7c32, 0x94be, 0x4f17, { 0xa6, 0x0d, 0x3b, 0x71, 0xe2, 0x58, 0xc9, 0x04 } };

static IPSFactoryBuffer *RealFactory;
static BOOL Armed, Called;
static DWORD Cookie, CookieInCall, ThreadInCall;
static HRESULT RevokeInCall = E_PENDING;
static LONG Refs = 1;

static HRESULT STDMETHODCALLTYPE Factory_QueryInterface(IUnknown *This, REFIID Iid, void **Out)
{
    if (IsEqualIID(Iid, &IID_IPSFactoryBuffer))
    {
        if (Armed)
        {
            Armed = FALSE;
            Called = TRUE;
            CookieInCall = Cookie;
            ThreadInCall = GetCurrentThreadId();
            RevokeInCall = CoRevokeClassObject(Cookie);
        }
        return IPSFactoryBuffer_QueryInterface(RealFactory, Iid, Out);
    }
    *Out = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown))
        return E_NOINTERFACE;
    *Out = This;
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Factory_AddRef(IUnknown *This)
{
    return 2;
}

static ULONG STDMETHODCALLTYPE Factory_Release(IUnknown *This)
{
    return 1;
}

static IUnknownVtbl FactoryVtbl = { Factory_QueryInterface, Factory_AddRef, Factory_Release };
static IUnknown Factory = { &FactoryVtbl };

static HRESULT STDMETHODCALLTYPE Object_QueryInterface(IUnknown *This, REFIID Iid, void **Out)
{
    *Out = NULL;
    if (!IsEqualIID(Iid, &IID_IUnknown))
        return E_NOINTERFACE;
    *Out = This;
    InterlockedIncrement(&Refs);
    return S_OK;
}

static ULONG STDMETHODCALLTYPE Object_AddRef(IUnknown *This)
{
    return InterlockedIncrement(&Refs);
}

static ULONG STDMETHODCALLTYPE Object_Release(IUnknown *This)
{
    return InterlockedDecrement(&Refs);
}

static IUnknownVtbl ObjectVtbl = { Object_QueryInterface, Object_AddRef, Object_Release };
static IUnknown Object = { &ObjectVtbl };

static void RunClient(void)
{
    IUnknown *Unknown = NULL;
    HRESULT hr;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoGetClassObject(&TestClass, CLSCTX_LOCAL_SERVER, NULL, &IID_IUnknown, (void **)&Unknown);
    if (Unknown)
        IUnknown_Release(Unknown);
    CoUninitialize();
    ExitProcess(hr);
}

static DWORD RunProcess(const WCHAR *Argument)
{
    STARTUPINFOW Startup = { sizeof(Startup) };
    WCHAR Path[MAX_PATH], CommandLine[MAX_PATH + 64];
    PROCESS_INFORMATION Process;
    DWORD Code = E_PENDING;

    fflush(stdout);
    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(CommandLine, ARRAYSIZE(CommandLine), L"\"%ls\" RevokeDuringRegister %ls", Path, Argument);
    if (!CreateProcessW(NULL, CommandLine, NULL, NULL, FALSE, 0, NULL, NULL, &Startup, &Process))
        return HRESULT_FROM_WIN32(GetLastError());
    ok_long(WaitForSingleObject(Process.hProcess, GUARD_MS), WAIT_OBJECT_0);
    GetExitCodeProcess(Process.hProcess, &Code);
    CloseHandle(Process.hThread);
    CloseHandle(Process.hProcess);
    return Code;
}

static void TestRevoke(void)
{
    CLSID RealClass;
    DWORD FactoryCookie;
    HRESULT hr;

    ok_hex(CoInitializeEx(NULL, COINIT_MULTITHREADED), S_OK);
    ok_hex(CoGetPSClsid(&IID_IServiceProvider, &RealClass), S_OK);
    hr = CoGetClassObject(&RealClass, CLSCTX_INPROC_SERVER, NULL, &IID_IPSFactoryBuffer, (void **)&RealFactory);
    ok_hex(hr, S_OK);
    if (hr != S_OK)
        return;
    ok_hex(CoRegisterClassObject(&FactoryClass, &Factory, CLSCTX_INPROC_SERVER, REGCLS_MULTIPLEUSE, &FactoryCookie), S_OK);
    ok_hex(CoRegisterPSClsid(&IID_IServiceProvider, &FactoryClass), S_OK);

    Armed = TRUE;
    hr = CoRegisterClassObject(&TestClass, &Object, CLSCTX_LOCAL_SERVER, REGCLS_MULTIPLEUSE, &Cookie);
    Armed = FALSE;
    trace("Called %d, on the registering thread %d, cookie %lx, revoke 0x%08lx, register 0x%08lx, cookie %lx, %ld references\n",
          Called, ThreadInCall == GetCurrentThreadId(), CookieInCall, RevokeInCall, hr, Cookie, Refs);
    if (!Called || RevokeInCall != S_OK)
    {
        skip("The class cannot be revoked during its registration this way\n");
        CoRevokeClassObject(Cookie);
        return;
    }
    hr = RunProcess(L"client");
    trace("Another process gets 0x%08lx\n", hr);
    ok_hex(hr, REGDB_E_CLASSNOTREG);
    ok_long(Refs, 1);
    ok(FAILED(CoRevokeClassObject(Cookie)), "The class was revoked twice\n");
    CoRevokeClassObject(FactoryCookie);
    IPSFactoryBuffer_Release(RealFactory);
    CoUninitialize();
}

/* With the page heap a use of the freed registration ends the process */
START_TEST(RevokeDuringRegister)
{
    static const DWORD GlobalFlag = 0x02000000, PageHeapFlags = 3;
    WCHAR Path[MAX_PATH], KeyName[MAX_PATH + 100];
    char **Arguments;
    LSTATUS Status;
    HKEY Key;

    if (winetest_get_mainargs(&Arguments) >= 3)
    {
        SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);
        if (!strcmp(Arguments[2], "client"))
            RunClient();
        TestRevoke();
        return;
    }

    GetModuleFileNameW(NULL, Path, ARRAYSIZE(Path));
    swprintf(KeyName, ARRAYSIZE(KeyName), L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion\\Image File Execution Options\\%ls",
             wcsrchr(Path, L'\\') + 1);
    Status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &Key, NULL);
    if (Status != ERROR_SUCCESS)
    {
        skip("The page heap needs administrator rights, error %lu\n", Status);
        return;
    }
    ok_long(RegSetValueExW(Key, L"GlobalFlag", 0, REG_DWORD, (const BYTE *)&GlobalFlag, sizeof(GlobalFlag)), ERROR_SUCCESS);
    ok_long(RegSetValueExW(Key, L"PageHeapFlags", 0, REG_DWORD, (const BYTE *)&PageHeapFlags, sizeof(PageHeapFlags)), ERROR_SUCCESS);
    ok_hex(RunProcess(L"revoke"), 0);
    RegDeleteValueW(Key, L"GlobalFlag");
    RegDeleteValueW(Key, L"PageHeapFlags");
    RegCloseKey(Key);
    /* Fails when the key holds other values */
    RegDeleteKeyW(HKEY_LOCAL_MACHINE, KeyName);
}
