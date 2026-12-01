/*
 * Copyright 2001, Ove Kåven, TransGaming Technologies Inc.
 * Copyright 2002 Greg Turner
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */

#include <stdio.h>
#include <stdarg.h>
#include <limits.h>
#include <assert.h>
#define COBJMACROS
#include "windef.h"
#include "winbase.h"
#include "winnt.h"
#include "winsvc.h"
#include "irot.h"
#include "epm.h"
#include "irpcss.h"
#ifdef __REACTOS__
#include <objbase.h>
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#endif

#include "wine/debug.h"
#include "wine/list.h"

WINE_DEFAULT_DEBUG_CHANNEL(ole);

static WCHAR rpcssW[] = L"RpcSs";
static HANDLE exit_event;
static SERVICE_STATUS_HANDLE service_handle;

struct registered_class
{
    struct list entry;
    GUID clsid;
    unsigned int cookie;
    PMInterfacePointer object;
    unsigned int single_use : 1;
#ifdef __REACTOS__
    HANDLE process;
    DWORD session;
    BOOL any_session;
#endif
};

static CRITICAL_SECTION registered_classes_cs = { NULL, -1, 0, 0, 0, 0 };
static struct list registered_classes = LIST_INIT(registered_classes);

#ifdef __REACTOS__
static void scm_prune_dead_classes(void);
static BOOL scm_class_spans_sessions(handle_t h, const GUID *clsid, ULONG pid);
DWORD irot_client_session(handle_t h);

struct scm_exit_wait
{
    HANDLE process;
    HANDLE wait;
};

static VOID CALLBACK scm_registrant_exited(PVOID context, BOOLEAN timed_out)
{
    struct scm_exit_wait *exit_wait = context;

    assert(!timed_out);
    EnterCriticalSection(&registered_classes_cs);
    assert(exit_wait->wait != NULL);
    scm_prune_dead_classes();
    UnregisterWait(exit_wait->wait);
    LeaveCriticalSection(&registered_classes_cs);
    CloseHandle(exit_wait->process);
    free(exit_wait);
}

static void scm_watch_registrant(HANDLE process)
{
    struct scm_exit_wait *exit_wait;

    if (!process || !(exit_wait = calloc(1, sizeof(*exit_wait))))
        return;
    if (!DuplicateHandle(GetCurrentProcess(), process, GetCurrentProcess(), &exit_wait->process,
                         SYNCHRONIZE, FALSE, 0))
    {
        free(exit_wait);
        return;
    }
    if (!RegisterWaitForSingleObject(&exit_wait->wait, exit_wait->process, scm_registrant_exited,
                                     exit_wait, INFINITE, WT_EXECUTEONLYONCE))
    {
        CloseHandle(exit_wait->process);
        free(exit_wait);
    }
}
#endif

HRESULT __cdecl irpcss_server_register(handle_t h, const GUID *clsid, unsigned int flags,
        PMInterfacePointer object, unsigned int *cookie)
{
    struct registered_class *entry;
    static LONG next_cookie;

    if (!(entry = calloc(1, sizeof(*entry))))
        return E_OUTOFMEMORY;

    entry->clsid = *clsid;
    entry->single_use = !(flags & (REGCLS_MULTIPLEUSE | REGCLS_MULTI_SEPARATE));
    if (!(entry->object = malloc(FIELD_OFFSET(MInterfacePointer, abData[object->ulCntData]))))
    {
        free(entry);
        return E_OUTOFMEMORY;
    }
    entry->object->ulCntData = object->ulCntData;
    memcpy(&entry->object->abData, object->abData, object->ulCntData);
    *cookie = entry->cookie = InterlockedIncrement(&next_cookie);
#ifdef __REACTOS__
    entry->session = irot_client_session(h);
    {
        ULONG pid;

        if (I_RpcBindingInqLocalClientPID(h, &pid) == RPC_S_OK)
        {
            entry->any_session = scm_class_spans_sessions(h, clsid, pid);
            /* RpcSs runs as Network Service, so open the server process with its own token */
            if (RpcImpersonateClient(h) == RPC_S_OK)
            {
                entry->process = OpenProcess(SYNCHRONIZE, FALSE, pid);
                RpcRevertToSelf();
            }
        }
    }
#endif

    EnterCriticalSection(&registered_classes_cs);
#ifdef __REACTOS__
    scm_prune_dead_classes();
    scm_watch_registrant(entry->process);
#endif
    list_add_tail(&registered_classes, &entry->entry);
    LeaveCriticalSection(&registered_classes_cs);

    return S_OK;
}

static void scm_revoke_class(struct registered_class *_class)
{
    list_remove(&_class->entry);
#ifdef __REACTOS__
    if (_class->process) CloseHandle(_class->process);
#endif
    free(_class->object);
    free(_class);
}

#ifdef __REACTOS__
static void scm_prune_dead_classes(void)
{
    struct registered_class *cur, *next;

    LIST_FOR_EACH_ENTRY_SAFE(cur, next, &registered_classes, struct registered_class, entry)
    {
        if (cur->process && WaitForSingleObject(cur->process, 0) == WAIT_OBJECT_0)
            scm_revoke_class(cur);
    }
}
#endif

HRESULT __cdecl irpcss_server_revoke(handle_t h, unsigned int cookie)
{
    struct registered_class *cur;

    EnterCriticalSection(&registered_classes_cs);

    LIST_FOR_EACH_ENTRY(cur, &registered_classes, struct registered_class, entry)
    {
        if (cur->cookie == cookie)
        {
            scm_revoke_class(cur);
            break;
        }
    }

    LeaveCriticalSection(&registered_classes_cs);

    return S_OK;
}

HRESULT __cdecl irpcss_get_class_object(handle_t h, const GUID *clsid,
        PMInterfacePointer *object)
{
    struct registered_class *cur;
#ifdef __REACTOS__
    DWORD session = irot_client_session(h);
#endif

    *object = NULL;

    EnterCriticalSection(&registered_classes_cs);

#ifdef __REACTOS__
    scm_prune_dead_classes();
#endif

    LIST_FOR_EACH_ENTRY(cur, &registered_classes, struct registered_class, entry)
    {
#ifdef __REACTOS__
        if (!cur->any_session && (session == ~0u || cur->session != session)) continue;
#endif
        if (!memcmp(clsid, &cur->clsid, sizeof(*clsid)))
        {
            *object = MIDL_user_allocate(FIELD_OFFSET(MInterfacePointer, abData[cur->object->ulCntData]));
            if (*object)
            {
                (*object)->ulCntData = cur->object->ulCntData;
                memcpy((*object)->abData, cur->object->abData, cur->object->ulCntData);
            }

            if (cur->single_use)
                scm_revoke_class(cur);

            break;
        }
    }

    LeaveCriticalSection(&registered_classes_cs);

    return *object ? S_OK : E_NOINTERFACE;
}

HRESULT __cdecl irpcss_get_thread_seq_id(handle_t h, DWORD *id)
{
    static LONG thread_seq_id;
    *id = InterlockedIncrement(&thread_seq_id);
    return S_OK;
}

#ifdef __REACTOS__
static HKEY open_appid_key(const GUID *clsid, REGSAM view)
{
    WCHAR appid[39], path[MAX_PATH];
    DWORD type, size = sizeof(appid);
    HKEY key, result = NULL;

    swprintf(path, ARRAY_SIZE(path),
             L"Software\\Classes\\CLSID\\{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
             clsid->Data1, clsid->Data2, clsid->Data3, clsid->Data4[0], clsid->Data4[1], clsid->Data4[2],
             clsid->Data4[3], clsid->Data4[4], clsid->Data4[5], clsid->Data4[6], clsid->Data4[7]);
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ | view, &key))
        return NULL;
    if (!RegQueryValueExW(key, L"AppID", NULL, &type, (BYTE *)appid, &size) && type == REG_SZ)
    {
        appid[ARRAY_SIZE(appid) - 1] = 0;
        swprintf(path, ARRAY_SIZE(path), L"Software\\Classes\\AppID\\%s", appid);
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path, 0, KEY_READ | view, &result))
            result = NULL;
    }
    RegCloseKey(key);
    return result;
}

static BOOL scm_query_appid_string(HKEY key, const WCHAR *name, WCHAR *value, DWORD count)
{
    DWORD type, size = (count - 1) * sizeof(WCHAR);

    if (RegQueryValueExW(key, name, NULL, &type, (BYTE *)value, &size) || type != REG_SZ || !size)
        return FALSE;
    value[size / sizeof(WCHAR)] = 0;
    return value[0] != 0;
}

static BOOL scm_is_service_process(const WCHAR *service, ULONG pid)
{
    SERVICE_STATUS_PROCESS status;
    SC_HANDLE manager, handle;
    DWORD size;
    BOOL match = FALSE;

    if (!(manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT)))
        return FALSE;
    if ((handle = OpenServiceW(manager, service, SERVICE_QUERY_STATUS)))
    {
        match = QueryServiceStatusEx(handle, SC_STATUS_PROCESS_INFO, (BYTE *)&status, sizeof(status), &size) &&
                status.dwProcessId && status.dwProcessId == pid;
        CloseServiceHandle(handle);
    }
    CloseServiceHandle(manager);
    return match;
}

static BOOL scm_client_is_account(handle_t h, const WCHAR *account)
{
    union
    {
        SID sid;
        BYTE buffer[SECURITY_MAX_SID_SIZE];
    } sid;
    union
    {
        TOKEN_USER user;
        BYTE buffer[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE];
    } user;
    WCHAR domain[256];
    DWORD sid_size = sizeof(sid), domain_size = ARRAY_SIZE(domain), length;
    SID_NAME_USE use;
    HANDLE token;
    BOOL match = FALSE;

    if (!LookupAccountNameW(NULL, account, &sid.sid, &sid_size, domain, &domain_size, &use))
        return FALSE;
    if (RpcImpersonateClient(h) != RPC_S_OK)
        return FALSE;
    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token))
    {
        match = GetTokenInformation(token, TokenUser, &user, sizeof(user), &length) &&
                EqualSid(user.user.User.Sid, &sid.sid);
        CloseHandle(token);
    }
    RpcRevertToSelf();
    return match;
}

static BOOL scm_class_spans_sessions(handle_t h, const GUID *clsid, ULONG pid)
{
    static const REGSAM views[] = { 0, KEY_WOW64_32KEY };
    WCHAR value[257];
    BOOL service = FALSE, spans = FALSE;
    HKEY key;
    DWORD i;

    for (i = 0; i < ARRAY_SIZE(views) && !spans; i++)
    {
        if (!(key = open_appid_key(clsid, views[i])))
            continue;
        if (scm_query_appid_string(key, L"LocalService", value, ARRAY_SIZE(value)))
        {
            service = TRUE;
            spans = scm_is_service_process(value, pid);
        }
        RegCloseKey(key);
    }
    for (i = 0; i < ARRAY_SIZE(views) && !service && !spans; i++)
    {
        if (!(key = open_appid_key(clsid, views[i])))
            continue;
        if (scm_query_appid_string(key, L"RunAs", value, ARRAY_SIZE(value)) && _wcsicmp(value, L"Interactive User"))
            spans = scm_client_is_account(h, value);
        RegCloseKey(key);
    }
    return spans;
}

HRESULT __cdecl irpcss_start_local_service(handle_t h, const GUID *clsid)
{
    static const REGSAM views[] = { 0, KEY_WOW64_32KEY };
    WCHAR service[257], *params = NULL;
    SC_HANDLE manager, handle;
    DWORD type, size, error = ERROR_SUCCESS, i;
    HKEY key = NULL;

    for (i = 0; i < ARRAY_SIZE(views) && !key; i++)
    {
        if (!(key = open_appid_key(clsid, views[i])))
            continue;
        size = sizeof(service) - sizeof(WCHAR);
        if (RegQueryValueExW(key, L"LocalService", NULL, &type, (BYTE *)service, &size) || type != REG_SZ)
        {
            RegCloseKey(key);
            key = NULL;
        }
    }
    if (!key)
        return REGDB_E_CLASSNOTREG;
    service[size / sizeof(WCHAR)] = 0;

    if (!RegQueryValueExW(key, L"ServiceParameters", NULL, &type, NULL, &size) && type == REG_SZ && size &&
        (params = calloc(1, size + sizeof(WCHAR))))
    {
        if (RegQueryValueExW(key, L"ServiceParameters", NULL, &type, (BYTE *)params, &size) || !params[0])
        {
            free(params);
            params = NULL;
        }
    }
    RegCloseKey(key);

    TRACE("starting service %s for %s\n", debugstr_w(service), debugstr_guid(clsid));

    if ((manager = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT)))
    {
        if ((handle = OpenServiceW(manager, service, SERVICE_START)))
        {
            if (!StartServiceW(handle, params ? 1 : 0, params ? (const WCHAR **)&params : NULL))
                error = GetLastError();
            CloseServiceHandle(handle);
        }
        else
        {
            error = GetLastError();
        }
        CloseServiceHandle(manager);
    }
    else
    {
        error = GetLastError();
    }
    free(params);

    if (error == ERROR_SERVICE_ALREADY_RUNNING)
        error = ERROR_SUCCESS;
    if (error)
        WARN("service %s for %s failed to start, error %lu\n", debugstr_w(service), debugstr_guid(clsid), error);
    return HRESULT_FROM_WIN32(error);
}
#endif

static RPC_STATUS RPCSS_Initialize(void)
{
    static unsigned short irot_protseq[] = IROT_PROTSEQ;
    static unsigned short irot_endpoint[] = IROT_ENDPOINT;
    static unsigned short epm_protseq[] = L"ncacn_np";
    static unsigned short epm_endpoint[] = L"\\pipe\\epmapper";
    static unsigned short epm_protseq_lrpc[] = L"ncalrpc";
    static unsigned short epm_endpoint_lrpc[] = L"epmapper";
    static unsigned short irpcss_protseq[] = IRPCSS_PROTSEQ;
    static unsigned short irpcss_endpoint[] = IRPCSS_ENDPOINT;
    static const struct protseq_map
    {
        unsigned short *protseq;
        unsigned short *endpoint;
    } protseqs[] =
    {
        { epm_protseq, epm_endpoint },
        { epm_protseq_lrpc, epm_endpoint_lrpc },
        { irot_protseq, irot_endpoint },
        { irpcss_protseq, irpcss_endpoint },
    };
    RPC_IF_HANDLE ifspecs[] =
    {
        epm_v3_0_s_ifspec,
        Irot_v0_2_s_ifspec,
        Irpcss_v0_0_s_ifspec,
    };
    RPC_STATUS status;
    int i, j;

    WINE_TRACE("\n");

    for (i = 0, j = 0; i < ARRAY_SIZE(ifspecs); ++i, j = i)
    {
        status = RpcServerRegisterIf(ifspecs[i], NULL, NULL);
        if (status != RPC_S_OK)
            goto fail;
    }

    for (i = 0; i < ARRAY_SIZE(protseqs); ++i)
    {
        status = RpcServerUseProtseqEpW(protseqs[i].protseq, RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
                protseqs[i].endpoint, NULL);
        if (status != RPC_S_OK)
            goto fail;
    }

    status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
    if (status != RPC_S_OK)
        goto fail;

    return RPC_S_OK;

fail:
    for (i = 0; i < j; ++i)
        RpcServerUnregisterIf(ifspecs[i], NULL, FALSE);

    return status;
}

static DWORD WINAPI service_handler( DWORD ctrl, DWORD event_type, LPVOID event_data, LPVOID context )
{
    SERVICE_STATUS status;

    status.dwServiceType             = SERVICE_WIN32;
#ifdef __REACTOS__
    status.dwControlsAccepted        = 0;
#else
    status.dwControlsAccepted        = SERVICE_ACCEPT_STOP;
#endif
    status.dwWin32ExitCode           = 0;
    status.dwServiceSpecificExitCode = 0;
    status.dwCheckPoint              = 0;
    status.dwWaitHint                = 0;

    switch (ctrl)
    {
    case SERVICE_CONTROL_STOP:
    case SERVICE_CONTROL_SHUTDOWN:
        TRACE( "shutting down\n" );
        RpcMgmtStopServerListening( NULL );
        RpcServerUnregisterIf( epm_v3_0_s_ifspec, NULL, TRUE );
        RpcServerUnregisterIf( Irot_v0_2_s_ifspec, NULL, TRUE );
        status.dwCurrentState = SERVICE_STOP_PENDING;
        status.dwControlsAccepted = 0;
        SetServiceStatus( service_handle, &status );
        SetEvent( exit_event );
        return NO_ERROR;
    default:
        FIXME( "got service ctrl %lx\n", ctrl );
        status.dwCurrentState = SERVICE_RUNNING;
        SetServiceStatus( service_handle, &status );
        return NO_ERROR;
    }
}

#ifdef __REACTOS__
extern VOID DoRpcSsSetupConfiguration(VOID);
#endif

static void WINAPI ServiceMain( DWORD argc, LPWSTR *argv )
{
    SERVICE_STATUS status;
    RPC_STATUS ret;

    TRACE( "starting service\n" );

    if ((ret = RPCSS_Initialize()))
    {
        WARN("Failed to initialize rpc interfaces, status %ld.\n", ret);
        return;
    }

    exit_event = CreateEventW( NULL, TRUE, FALSE, NULL );

    service_handle = RegisterServiceCtrlHandlerExW( rpcssW, service_handler, NULL );
    if (!service_handle) return;

    status.dwServiceType             = SERVICE_WIN32;
    status.dwCurrentState            = SERVICE_RUNNING;
#ifdef __REACTOS__
    status.dwControlsAccepted        = 0;
#else
    status.dwControlsAccepted        = SERVICE_ACCEPT_STOP;
#endif
    status.dwWin32ExitCode           = 0;
    status.dwServiceSpecificExitCode = 0;
    status.dwCheckPoint              = 0;
#ifdef __REACTOS__
    status.dwWaitHint                = 0;
#else
    status.dwWaitHint                = 10000;
#endif
    SetServiceStatus( service_handle, &status );

#ifdef __REACTOS__
    DoRpcSsSetupConfiguration();
#endif

    WaitForSingleObject( exit_event, INFINITE );

    status.dwCurrentState     = SERVICE_STOPPED;
    status.dwControlsAccepted = 0;
    SetServiceStatus( service_handle, &status );
    TRACE( "service stopped\n" );
}

int __cdecl wmain( int argc, WCHAR *argv[] )
{
    static const SERVICE_TABLE_ENTRYW service_table[] =
    {
        { rpcssW, ServiceMain },
        { NULL, NULL }
    };

    StartServiceCtrlDispatcherW( service_table );
    return 0;
}
