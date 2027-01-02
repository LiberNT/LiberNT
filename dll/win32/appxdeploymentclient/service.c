/*
 * PROJECT:     LiberNT Windows.Management.Deployment
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Calls to the package deployment service
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>

#include "private.h"
#include "winsvc.h"
#include "appxsvc_c.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(appx);

#define START_TIMEOUT 30000

void __RPC_FAR * __RPC_USER midl_user_allocate( SIZE_T size )
{
    return HeapAlloc( GetProcessHeap(), 0, size );
}

void __RPC_USER midl_user_free( void __RPC_FAR *ptr )
{
    HeapFree( GetProcessHeap(), 0, ptr );
}

static DWORD start_service(void)
{
    SERVICE_STATUS_PROCESS status;
    SC_HANDLE manager, service;
    DWORD error = ERROR_SUCCESS, size;
    ULONGLONG start;

    if (!(manager = OpenSCManagerW( NULL, NULL, SC_MANAGER_CONNECT ))) return GetLastError();
    if (!(service = OpenServiceW( manager, L"AppXSvc", SERVICE_START | SERVICE_QUERY_STATUS )))
    {
        error = GetLastError();
        CloseServiceHandle( manager );
        return error;
    }

    if (!StartServiceW( service, 0, NULL ) && (error = GetLastError()) == ERROR_SERVICE_ALREADY_RUNNING)
        error = ERROR_SUCCESS;
    start = GetTickCount64();
    while (!error)
    {
        if (!QueryServiceStatusEx( service, SC_STATUS_PROCESS_INFO, (BYTE *)&status, sizeof(status), &size ))
            error = GetLastError();
        else if (status.dwCurrentState == SERVICE_RUNNING)
            break;
        else if (status.dwCurrentState != SERVICE_START_PENDING)
            error = status.dwWin32ExitCode ? status.dwWin32ExitCode : ERROR_SERVICE_NOT_ACTIVE;
        else if (GetTickCount64() - start > START_TIMEOUT)
            error = ERROR_SERVICE_REQUEST_TIMEOUT;
        else
            Sleep( 20 );
    }

    CloseServiceHandle( service );
    CloseServiceHandle( manager );
    return error;
}

static RPC_STATUS bind_service( handle_t *binding )
{
    RPC_SECURITY_QOS qos = { RPC_C_SECURITY_QOS_VERSION, RPC_C_QOS_CAPABILITIES_DEFAULT, RPC_C_QOS_IDENTITY_STATIC,
                             RPC_C_IMP_LEVEL_IMPERSONATE };
    RPC_WSTR string;
    RPC_STATUS status;

    *binding = NULL;
    status = RpcStringBindingComposeW( NULL, (RPC_WSTR)L"ncalrpc", NULL, (RPC_WSTR)L"AppXSvc", NULL, &string );
    if (status != RPC_S_OK) return status;
    status = RpcBindingFromStringBindingW( string, binding );
    RpcStringFreeW( &string );
    if (status != RPC_S_OK) return status;
    /* Without this the service gets a token that has lost the disabled privileges, and starts programs with it */
    status = RpcBindingSetAuthInfoExW( *binding, NULL, RPC_C_AUTHN_LEVEL_NONE, RPC_C_AUTHN_NONE, NULL, RPC_C_AUTHZ_NONE, &qos );
    if (status != RPC_S_OK) RpcBindingFree( binding );
    return status;
}

/* The service acts for the user the connection was made as. RPC keeps idle connections for the next call on the same
 * endpoint, so calls take turns and each closes its connection: none can go out as the user of another thread. */
static SRWLOCK call_lock = SRWLOCK_INIT;

static BOOL is_low_integrity(void)
{
    ULONGLONG buffer[(sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE) / sizeof(ULONGLONG) + 1];
    DWORD size;
    PSID sid;

    if (!GetTokenInformation( GetCurrentThreadEffectiveToken(), TokenIntegrityLevel, buffer, sizeof(buffer), &size )) return FALSE;
    sid = ((TOKEN_MANDATORY_LABEL *)buffer)->Label.Sid;
    return *GetSidSubAuthority( sid, *GetSidSubAuthorityCount( sid ) - 1 ) < SECURITY_MANDATORY_MEDIUM_RID;
}

/* For twinui.appcore.dll, which has to take turns with the other calls of the process */
HRESULT WINAPI LntActivateApplication( const WCHAR *id, const WCHAR *arguments, DWORD *pid )
{
    WCHAR directory[MAX_PATH];
    handle_t binding;
    HRESULT hr = E_FAIL;
    DWORD error, length;

    *pid = 0;
    /* RPC does not let such a caller connect, but gives another error */
    if (is_low_integrity()) return E_ACCESSDENIED;
    length = GetCurrentDirectoryW( ARRAY_SIZE(directory), directory );
    if (!length || length >= ARRAY_SIZE(directory)) directory[0] = 0;
    AcquireSRWLockExclusive( &call_lock );
    if (!(error = start_service()) && !(error = bind_service( &binding )))
    {
        RpcTryExcept
        {
            hr = AppxRpcLaunch( binding, id, arguments, directory, pid );
        }
        RpcExcept(EXCEPTION_EXECUTE_HANDLER)
        {
            error = RpcExceptionCode();
        }
        RpcEndExcept
        RpcBindingFree( &binding );
    }
    ReleaseSRWLockExclusive( &call_lock );

    if (error)
    {
        ERR( "The deployment service cannot be reached, error %lu.\n", error );
        return HRESULT_FROM_WIN32( error );
    }
    return hr;
}

/* For kernel32.dll: a token to start the program of an application with, for the user the thread acts as */
/* TODO: a caller of low integrity, which Windows 11 serves too */
HRESULT WINAPI LntOpenApplicationToken( const WCHAR *family, const WCHAR *id, const WCHAR *program, HANDLE *token )
{
    handle_t binding;
    HRESULT hr = E_FAIL;
    DWORD error, handle = 0;
    FILETIME created, exited, kernel, user;

    *token = NULL;
    if (is_low_integrity()) return E_ACCESSDENIED;
    /* The service controller holds a lock while it starts a program, and would wait for itself in start_service */
    if (GetModuleHandleW( L"services.exe" )) return E_ACCESSDENIED;
    if (!GetProcessTimes( GetCurrentProcess(), &created, &exited, &kernel, &user )) return HRESULT_FROM_WIN32( GetLastError() );
    AcquireSRWLockExclusive( &call_lock );
    if (!(error = start_service()) && !(error = bind_service( &binding )))
    {
        RpcTryExcept
        {
            hr = AppxRpcOpenToken( binding, family, id, program, (hyper)created.dwHighDateTime << 32 | created.dwLowDateTime, &handle );
        }
        RpcExcept(EXCEPTION_EXECUTE_HANDLER)
        {
            error = RpcExceptionCode();
        }
        RpcEndExcept
        RpcBindingFree( &binding );
    }
    ReleaseSRWLockExclusive( &call_lock );

    if (error)
    {
        ERR( "The deployment service cannot be reached, error %lu.\n", error );
        return HRESULT_FROM_WIN32( error );
    }
    if (SUCCEEDED(hr)) *token = ULongToHandle( handle );
    return hr;
}

HRESULT deployment_service_call( enum deployment_action action, const WCHAR *target, DWORD options,
                                 HRESULT *detail, WCHAR **text )
{
    LONG code = E_FAIL, extended = E_FAIL;
    WCHAR *message = NULL;
    handle_t binding;
    DWORD error;

    *text = NULL;
    AcquireSRWLockExclusive( &call_lock );
    if (!(error = start_service()) && !(error = bind_service( &binding )))
    {
        RpcTryExcept
        {
            if (action == DEPLOYMENT_ADD)
                code = AppxRpcAdd( binding, target, options, &extended, &message );
            else if (action == DEPLOYMENT_REGISTER)
                code = AppxRpcRegister( binding, target, options, &extended, &message );
            else
                code = AppxRpcRemove( binding, target, options, &extended, &message );
        }
        RpcExcept(EXCEPTION_EXECUTE_HANDLER)
        {
            error = RpcExceptionCode();
        }
        RpcEndExcept
        RpcBindingFree( &binding );
    }
    ReleaseSRWLockExclusive( &call_lock );

    if (error)
    {
        ERR( "The deployment service cannot be reached, error %lu.\n", error );
        return *detail = HRESULT_FROM_WIN32( error );
    }
    assert( FAILED(code) == FAILED(extended) );
    *detail = extended;
    *text = message;
    return code;
}
