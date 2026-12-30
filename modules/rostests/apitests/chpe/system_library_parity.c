/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Checks that an x64 process loads and calls system libraries that also have native users
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <initguid.h>
#include <windows.h>
#include <activation.h>
#include <roapi.h>
#include <winstring.h>
#include <stdio.h>

/* dispatcherqueue.h compiles as C++ only */
struct DispatcherQueueOptions
{
    DWORD dwSize;
    enum { DQTYPE_THREAD_DEDICATED = 1, DQTYPE_THREAD_CURRENT = 2 } threadType;
    enum { DQTAT_COM_NONE = 0, DQTAT_COM_ASTA = 1, DQTAT_COM_STA = 2 } apartmentType;
};

typedef HRESULT (WINAPI *PDLL_GET_ACTIVATION_FACTORY)(HSTRING Class, IActivationFactory **Factory);
typedef HRESULT (WINAPI *PCREATE_DISPATCHER_QUEUE_CONTROLLER)(struct DispatcherQueueOptions Options, IUnknown **Controller);

static LONG Checks, Failures;

#define ok(Condition, ...) \
    do { Checks++; if (!(Condition)) { Failures++; printf("line %d: Test failed: ", __LINE__); printf(__VA_ARGS__); fflush(stdout); } } while (0)

static HMODULE Load(PCWSTR Name, PCSTR Export, FARPROC *Routine)
{
    HMODULE Module;

    *Routine = NULL;
    SetLastError(0);
    Module = LoadLibraryExW(Name, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ok(Module != NULL, "%ls does not load, error %lu\n", Name, GetLastError());
    if (Module)
    {
        *Routine = GetProcAddress(Module, Export);
        ok(*Routine != NULL, "%ls has no %s\n", Name, Export);
    }
    return Module;
}

static void TestFactory(PCWSTR Library, PCWSTR ClassName)
{
    PDLL_GET_ACTIVATION_FACTORY GetFactory;
    IActivationFactory *Factory = NULL;
    HSTRING Class = NULL;
    FARPROC Routine;
    HRESULT Result;

    if (!Load(Library, "DllGetActivationFactory", &Routine) || !Routine)
        return;
    GetFactory = (PDLL_GET_ACTIVATION_FACTORY)Routine;

    ok(WindowsCreateString(ClassName, lstrlenW(ClassName), &Class) == S_OK, "no string\n");
    Result = GetFactory(Class, &Factory);
    ok(Result == S_OK && Factory, "%ls: the factory call gave %#lx\n", ClassName, Result);
    if (Factory)
        Factory->lpVtbl->Release(Factory);
    WindowsDeleteString(Class);
}

static void TestDispatcherQueue(void)
{
    struct DispatcherQueueOptions Options = { sizeof(Options), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE };
    PCREATE_DISPATCHER_QUEUE_CONTROLLER Create;
    IUnknown *Controller = NULL;
    FARPROC Routine;
    HRESULT Result;

    if (!Load(L"CoreMessaging.dll", "CreateDispatcherQueueController", &Routine) || !Routine)
        return;
    Create = (PCREATE_DISPATCHER_QUEUE_CONTROLLER)Routine;

    Result = Create(Options, &Controller);
    ok(Result == S_OK && Controller, "the dispatcher queue gave %#lx\n", Result);
    if (Controller)
        Controller->lpVtbl->Release(Controller);
}

int main(void)
{
    FARPROC Routine;
    HRESULT Result = RoInitialize(RO_INIT_MULTITHREADED);

    ok(SUCCEEDED(Result), "RoInitialize gave %#lx\n", Result);
    TestDispatcherQueue();
    Load(L"Microsoft.Internal.FrameworkUdk.System.dll", "GetFunctionTableById", &Routine);
    TestFactory(L"Windows.Security.Authentication.OnlineId.dll", L"Windows.Security.Authentication.OnlineId.OnlineIdSystemAuthenticator");
    TestFactory(L"Windows.ApplicationModel.dll", L"Windows.ApplicationModel.Package");
    TestFactory(L"Windows.System.Profile.SystemId.dll", L"Windows.System.Profile.SystemIdentification");
    if (SUCCEEDED(Result))
        RoUninitialize();

    printf("system_library_parity: %ld tests executed (0 marked as todo, %ld failures), 0 skipped.\n", Checks, Failures);
    return Failures != 0;
}
