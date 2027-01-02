/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How many servers a client starts when others register or take the class at the worst moment
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdarg.h>
#define COBJMACROS
#include <windef.h>
#include <winbase.h>
#include <winternl.h>

static TEB Teb;
#undef NtCurrentTeb
#define NtCurrentTeb() (&Teb)
#include "dll/win32/combase/rpc.c"
#include <hostwine.h>

/* What another process does right after the given look of the client found no class */
enum event { NOTHING, REGISTERS, REGISTERS_AND_TAKEN, TAKES_ONLY_ONE };

struct script
{
    const char *name;
    enum event event;
    int event_look;
    BOOL launcher;          /* the client gets the launch mutex */
    BOOL process_ends;      /* the process that it starts ends at once */
    int register_looks;     /* a started server registers the class this many looks later */
    DWORD late;             /* the clock jumps by this at the event */
    HRESULT hr;
    int servers;
};

static const struct script *Script;
static struct tlsdata TlsData;
static int Looks, Servers, RegisterLook;
static BOOL Registered, Taken;
static DWORD Clock;
static int Handles, Mutex, TakenEvent, Event, Process, Thread, Binding;

DWORD WINAPI GetTickCount(void) { return Clock; }
HANDLE WINAPI CreateMutexExW(SECURITY_ATTRIBUTES *security, LPCWSTR name, DWORD flags, DWORD access) { ++Handles; return &Mutex; }
HANDLE WINAPI CreateEventExW(SECURITY_ATTRIBUTES *security, LPCWSTR name, DWORD flags, DWORD access) { ++Handles; return &TakenEvent; }
HANDLE WINAPI CreateEventW(SECURITY_ATTRIBUTES *security, BOOL manual, BOOL initial, LPCWSTR name) { ++Handles; return &Event; }
BOOL WINAPI CloseHandle(HANDLE handle) { --Handles; return TRUE; }
BOOL WINAPI SetEvent(HANDLE handle) { assert(handle == &TakenEvent); Taken = TRUE; return TRUE; }
BOOL WINAPI ResetEvent(HANDLE handle) { assert(handle == &TakenEvent); Taken = FALSE; return TRUE; }
BOOL WINAPI ReleaseMutex(HANDLE handle) { assert(handle == &Mutex && Script->launcher); return TRUE; }
INT WINAPI StringFromGUID2(REFGUID guid, LPOLESTR str, INT count) { str[0] = 0; return 1; }

DWORD WINAPI WaitForSingleObject(HANDLE handle, DWORD timeout)
{
    BOOL result = Taken;

    assert(!timeout);
    if (handle == &Mutex) return Script->launcher ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    assert(handle == &TakenEvent);
    Taken = FALSE;
    return result ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
}

HRESULT WINAPI CoWaitForMultipleHandles(DWORD flags, DWORD timeout, ULONG count, HANDLE *handles, DWORD *index)
{
    Clock += timeout;
    *index = 0;
    return *handles == &Process && Script->process_ends ? S_OK : RPC_S_CALLPENDING;
}

RPC_STATUS WINAPI RpcStringBindingComposeW(RPC_WSTR uuid, RPC_WSTR protseq, RPC_WSTR address, RPC_WSTR endpoint, RPC_WSTR options, RPC_WSTR *binding) { return RPC_S_OK; }
RPC_STATUS WINAPI RpcBindingFromStringBindingW(RPC_WSTR string, RPC_BINDING_HANDLE *handle) { *handle = &Binding; return RPC_S_OK; }
RPC_STATUS WINAPI RpcStringFreeW(RPC_WSTR *string) { return RPC_S_OK; }
RPC_STATUS WINAPI RpcBindingFree(RPC_BINDING_HANDLE *handle) { *handle = NULL; return RPC_S_OK; }

HRESULT __cdecl irpcss_get_class_object(handle_t handle, const GUID *clsid, PMInterfacePointer *object)
{
    static MInterfacePointer objref;

    if (++Looks == Script->event_look)
    {
        Clock += Script->late;
        Registered = Script->event == REGISTERS || Script->event == REGISTERS_AND_TAKEN;
        Taken = Script->event == REGISTERS_AND_TAKEN || Script->event == TAKES_ONLY_ONE;
        if (Script->event != NOTHING) RegisterLook = 0;
        return E_FAIL;
    }
    if (RegisterLook && Looks >= RegisterLook)
    {
        RegisterLook = 0;
        Registered = TRUE;
    }
    if (Registered)
    {
        *object = &objref;
        return S_OK;
    }
    return E_FAIL;
}

/* The class has no service, its server is a program */
HRESULT __cdecl ComLaunchStartService(handle_t handle, const GUID *clsid) { return REGDB_E_CLASSNOTREG; }
HRESULT open_key_for_clsid(REFCLSID clsid, const WCHAR *keyname, REGSAM access, HKEY *key) { *key = (HKEY)&Binding; return S_OK; }
LONG WINAPI RegCloseKey(HKEY key) { return ERROR_SUCCESS; }
LPWSTR WINAPI lstrcatW(LPWSTR str, LPCWSTR add) { return wcscat(str, add); }

LONG WINAPI RegQueryValueExW(HKEY key, LPCWSTR name, LPDWORD reserved, LPDWORD type, LPBYTE data, LPDWORD size)
{
    memcpy(data, L"server.exe", sizeof(L"server.exe"));
    return ERROR_SUCCESS;
}

BOOL WINAPI CreateProcessW(LPCWSTR name, LPWSTR command, SECURITY_ATTRIBUTES *process, SECURITY_ATTRIBUTES *thread, BOOL inherit,
                           DWORD flags, LPVOID environment, LPCWSTR directory, STARTUPINFOW *startup, PROCESS_INFORMATION *info)
{
    ++Servers;
    Handles += 2;
    info->hProcess = &Process;
    info->hThread = &Thread;
    RegisterLook = Script->register_looks ? Looks + Script->register_looks : 0;
    return TRUE;
}

int main(void)
{
    /* The first look of a launcher is before it gets the mutex, the second one after that */
    static const struct script scripts[] =
    {
        { "server registers", NOTHING, 0, TRUE, FALSE, 3, 0, S_OK, 1 },
        { "server never registers", NOTHING, 0, TRUE, FALSE, 0, 0, E_NOINTERFACE, 1 },
        { "registered before the launch", REGISTERS, 1, TRUE, FALSE, 3, 0, S_OK, 0 },
        { "server registers after a look, and a waiting client gets the class too", REGISTERS_AND_TAKEN, 3, TRUE, FALSE, 0, 0, S_OK, 1 },
        { "a waiting client takes the only registration", TAKES_ONLY_ONE, 3, TRUE, FALSE, 3, 0, S_OK, 2 },
        { "process ends, nothing registers", NOTHING, 0, TRUE, TRUE, 0, 0, E_NOINTERFACE, 1 },
        { "process ends, another one registers after a look", REGISTERS_AND_TAKEN, 3, TRUE, TRUE, 0, 0, S_OK, 1 },
        { "process ends, a waiting client takes the only registration", TAKES_ONLY_ONE, 3, TRUE, TRUE, 1, 0, S_OK, 2 },
        { "launcher is slow, and the class comes after the last look", REGISTERS, 2, FALSE, FALSE, 0, 30000, S_OK, 0 },
        { "launcher is blocked", NOTHING, 2, FALSE, FALSE, 3, 30000, S_OK, 1 },
    };
    static const CLSID clsid;
    unsigned int i;

    Teb.ReservedForOle = &TlsData;
    for (i = 0; i < sizeof(scripts) / sizeof(scripts[0]); i++)
    {
        struct server_launch launch;
        PMInterfacePointer objref = NULL;
        HRESULT hr;

        Script = &scripts[i];
        Looks = Servers = RegisterLook = Handles = 0;
        Registered = Taken = FALSE;
        Clock = 0;
        hr = open_server_launch(&clsid, &launch);
        assert(hr == S_OK);

        hr = get_local_server(&clsid, &launch, &objref);
        HOST_CHECK_MSG(hr == Script->hr, "%s: result %#x", Script->name, (unsigned int)hr);
        HOST_CHECK_MSG(Servers == Script->servers, "%s: %d servers started, not %d", Script->name, Servers, Script->servers);
        HOST_CHECK_MSG(SUCCEEDED(hr) == !!objref, "%s: object %p", Script->name, objref);
        HOST_CHECK_MSG(Taken == (SUCCEEDED(hr) && !Script->launcher), "%s: taken event %d", Script->name, Taken);
        close_server_launch(&launch);
        HOST_CHECK_MSG(!Handles && !TlsData.launches, "%s: %d handles left", Script->name, Handles);
    }

    return HOST_CHECK_DONE();
}
