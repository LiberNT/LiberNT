/*
 * PROJECT:     LiberNT COM Surrogate
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Hosts the objects of one DLL server for another process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <objbase.h>

#define PROCESS_ID_SWITCH L"/PROCESSID:"
#define PROCESS_ID_SWITCH_LENGTH (ARRAYSIZE(PROCESS_ID_SWITCH) - 1)

typedef struct
{
    ISurrogate ISurrogate_iface;
    HANDLE Unused;
    DWORD Cookie;
} SURROGATE;

static HRESULT WINAPI
Surrogate_QueryInterface(ISurrogate *Interface, REFIID Id, void **Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (!IsEqualIID(Id, &IID_IUnknown) && !IsEqualIID(Id, &IID_ISurrogate))
        return E_NOINTERFACE;
    *Object = Interface;
    return S_OK;
}

static ULONG WINAPI
Surrogate_AddRef(ISurrogate *Interface)
{
    return 2;
}

static ULONG WINAPI
Surrogate_Release(ISurrogate *Interface)
{
    return 1;
}

static HRESULT WINAPI
Surrogate_LoadDllServer(ISurrogate *Interface, REFCLSID Class)
{
    SURROGATE *Surrogate = CONTAINING_RECORD(Interface, SURROGATE, ISurrogate_iface);
    IUnknown *Factory;
    HRESULT hr;

    hr = CoGetClassObject(Class, CLSCTX_INPROC_SERVER, NULL, &IID_IUnknown, (void **)&Factory);
    if (FAILED(hr))
        return hr;
    hr = CoRegisterClassObject(Class, Factory, CLSCTX_LOCAL_SERVER, REGCLS_SURROGATE, &Surrogate->Cookie);
    IUnknown_Release(Factory);
    return hr;
}

/* COM calls this on the thread that gave back the last reference, the main thread does the rest */
static HRESULT WINAPI
Surrogate_FreeSurrogate(ISurrogate *Interface)
{
    SURROGATE *Surrogate = CONTAINING_RECORD(Interface, SURROGATE, ISurrogate_iface);

    return SetEvent(Surrogate->Unused) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

static const ISurrogateVtbl SurrogateVtbl =
{
    Surrogate_QueryInterface,
    Surrogate_AddRef,
    Surrogate_Release,
    Surrogate_LoadDllServer,
    Surrogate_FreeSurrogate
};

static HRESULT
Serve(REFCLSID Class)
{
    SURROGATE Surrogate = {{&SurrogateVtbl}};
    HRESULT hr;

    Surrogate.Unused = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!Surrogate.Unused)
        return HRESULT_FROM_WIN32(GetLastError());
    hr = CoRegisterSurrogate(&Surrogate.ISurrogate_iface);
    if (SUCCEEDED(hr))
        hr = ISurrogate_LoadDllServer(&Surrogate.ISurrogate_iface, Class);
    if (SUCCEEDED(hr))
    {
        /* TODO: end when the client died without giving its references back */
        WaitForSingleObject(Surrogate.Unused, INFINITE);
        CoRevokeClassObject(Surrogate.Cookie);
    }
    return hr;
}

int WINAPI
wWinMain(HINSTANCE Instance, HINSTANCE Previous, LPWSTR CommandLine, int Show)
{
    CLSID Class;
    HRESULT hr;

    if (_wcsnicmp(CommandLine, PROCESS_ID_SWITCH, PROCESS_ID_SWITCH_LENGTH) ||
        FAILED(CLSIDFromString(CommandLine + PROCESS_ID_SWITCH_LENGTH, &Class)))
        return ERROR_INVALID_PARAMETER;

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(hr))
        return hr;
    hr = Serve(&Class);
    /* The apartment ends with the process: no call may still use the event when it is closed */
    CoUninitialize();
    return hr;
}
