/*
 * PROJECT:     LiberNT Windows.Management.Deployment
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Deployment operations and their results
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>

#include "private.h"
#include "objbase.h"
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(appx);

struct deployment_result
{
    IDeploymentResult IDeploymentResult_iface;
    IDeploymentResult2 IDeploymentResult2_iface;
    LONG ref;
    HSTRING error_text;
    GUID activity_id;
    HRESULT error;
};

static inline struct deployment_result *impl_from_IDeploymentResult( IDeploymentResult *iface )
{
    return CONTAINING_RECORD( iface, struct deployment_result, IDeploymentResult_iface );
}

static HRESULT WINAPI result_QueryInterface( IDeploymentResult *iface, REFIID iid, void **out )
{
    struct deployment_result *impl = impl_from_IDeploymentResult( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) ||
        IsEqualGUID( iid, &IID_IDeploymentResult ))
    {
        *out = iface;
        IDeploymentResult_AddRef( iface );
        return S_OK;
    }

    if (IsEqualGUID( iid, &IID_IDeploymentResult2 ))
    {
        *out = &impl->IDeploymentResult2_iface;
        IDeploymentResult_AddRef( iface );
        return S_OK;
    }

    FIXME( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI result_AddRef( IDeploymentResult *iface )
{
    struct deployment_result *impl = impl_from_IDeploymentResult( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );

    assert( ref > 1 );
    return ref;
}

static ULONG WINAPI result_Release( IDeploymentResult *iface )
{
    struct deployment_result *impl = impl_from_IDeploymentResult( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    assert( ref != ~0u );
    if (!ref)
    {
        WindowsDeleteString( impl->error_text );
        free( impl );
    }
    return ref;
}

static HRESULT WINAPI result_GetIids( IDeploymentResult *iface, ULONG *iid_count, IID **iids )
{
    FIXME( "iface %p, iid_count %p, iids %p stub!\n", iface, iid_count, iids );
    return E_NOTIMPL;
}

static HRESULT WINAPI result_GetRuntimeClassName( IDeploymentResult *iface, HSTRING *class_name )
{
    const WCHAR *name = RuntimeClass_Windows_Management_Deployment_DeploymentResult;

    TRACE( "iface %p, class_name %p.\n", iface, class_name );
    return WindowsCreateString( name, wcslen( name ), class_name );
}

static HRESULT WINAPI result_GetTrustLevel( IDeploymentResult *iface, TrustLevel *trust_level )
{
    TRACE( "iface %p, trust_level %p.\n", iface, trust_level );
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI result_get_ErrorText( IDeploymentResult *iface, HSTRING *value )
{
    struct deployment_result *impl = impl_from_IDeploymentResult( iface );

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    return WindowsDuplicateString( impl->error_text, value );
}

static HRESULT WINAPI result_get_ActivityId( IDeploymentResult *iface, GUID *value )
{
    struct deployment_result *impl = impl_from_IDeploymentResult( iface );

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    *value = impl->activity_id;
    return S_OK;
}

static HRESULT WINAPI result_get_ExtendedErrorCode( IDeploymentResult *iface, HRESULT *value )
{
    struct deployment_result *impl = impl_from_IDeploymentResult( iface );

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    *value = impl->error;
    return S_OK;
}

static const struct IDeploymentResultVtbl result_vtbl =
{
    result_QueryInterface,
    result_AddRef,
    result_Release,
    /* IInspectable methods */
    result_GetIids,
    result_GetRuntimeClassName,
    result_GetTrustLevel,
    /* IDeploymentResult methods */
    result_get_ErrorText,
    result_get_ActivityId,
    result_get_ExtendedErrorCode,
};

static inline struct deployment_result *impl_from_IDeploymentResult2( IDeploymentResult2 *iface )
{
    return CONTAINING_RECORD( iface, struct deployment_result, IDeploymentResult2_iface );
}

static HRESULT WINAPI result2_QueryInterface( IDeploymentResult2 *iface, REFIID iid, void **out )
{
    return IDeploymentResult_QueryInterface( &impl_from_IDeploymentResult2( iface )->IDeploymentResult_iface, iid, out );
}

static ULONG WINAPI result2_AddRef( IDeploymentResult2 *iface )
{
    return IDeploymentResult_AddRef( &impl_from_IDeploymentResult2( iface )->IDeploymentResult_iface );
}

static ULONG WINAPI result2_Release( IDeploymentResult2 *iface )
{
    return IDeploymentResult_Release( &impl_from_IDeploymentResult2( iface )->IDeploymentResult_iface );
}

static HRESULT WINAPI result2_GetIids( IDeploymentResult2 *iface, ULONG *iid_count, IID **iids )
{
    return IDeploymentResult_GetIids( &impl_from_IDeploymentResult2( iface )->IDeploymentResult_iface, iid_count, iids );
}

static HRESULT WINAPI result2_GetRuntimeClassName( IDeploymentResult2 *iface, HSTRING *class_name )
{
    return IDeploymentResult_GetRuntimeClassName( &impl_from_IDeploymentResult2( iface )->IDeploymentResult_iface, class_name );
}

static HRESULT WINAPI result2_GetTrustLevel( IDeploymentResult2 *iface, TrustLevel *trust_level )
{
    return IDeploymentResult_GetTrustLevel( &impl_from_IDeploymentResult2( iface )->IDeploymentResult_iface, trust_level );
}

static HRESULT WINAPI result2_get_IsRegistered( IDeploymentResult2 *iface, boolean *value )
{
    struct deployment_result *impl = impl_from_IDeploymentResult2( iface );

    TRACE( "iface %p, value %p.\n", iface, value );

    if (!value) return E_POINTER;
    /* Windows 11 reports a successful removal as registered too */
    *value = SUCCEEDED(impl->error);
    return S_OK;
}

static const struct IDeploymentResult2Vtbl result2_vtbl =
{
    result2_QueryInterface,
    result2_AddRef,
    result2_Release,
    /* IInspectable methods */
    result2_GetIids,
    result2_GetRuntimeClassName,
    result2_GetTrustLevel,
    /* IDeploymentResult2 methods */
    result2_get_IsRegistered,
};

/* TODO: the system message table has no text for the package deployment errors */
static HRESULT create_error_text( HRESULT error, HSTRING *out )
{
    WCHAR *text = NULL, code[16];
    DWORD length;
    HRESULT hr;

    length = FormatMessageW( FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                             NULL, error, 0, (WCHAR *)&text, 0, NULL );
    if (length) hr = WindowsCreateString( text, length, out );
    else
    {
        swprintf( code, ARRAY_SIZE(code), L"0x%08lX", error );
        hr = WindowsCreateString( code, wcslen( code ), out );
    }
    LocalFree( text );
    return hr;
}

static HRESULT deployment_result_create( HRESULT error, const WCHAR *text, IDeploymentResult **out )
{
    struct deployment_result *impl;
    HRESULT hr = S_OK;

    if (!(impl = calloc( 1, sizeof(*impl) ))) return E_OUTOFMEMORY;
    impl->IDeploymentResult_iface.lpVtbl = &result_vtbl;
    impl->IDeploymentResult2_iface.lpVtbl = &result2_vtbl;
    impl->ref = 1;
    impl->error = error;
    CoCreateGuid( &impl->activity_id );

    if (FAILED(error))
    {
        if (text && *text) hr = WindowsCreateString( text, wcslen( text ), &impl->error_text );
        else hr = create_error_text( error, &impl->error_text );
    }
    if (FAILED(hr))
    {
        free( impl );
        return hr;
    }

    *out = &impl->IDeploymentResult_iface;
    return S_OK;
}

struct deployment_operation
{
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress IAsyncOperation_iface;
    IAsyncInfo IAsyncInfo_iface;
    LONG ref;
    SRWLOCK lock;
    UINT32 id;
    BOOL handler_set;
    BOOL closed;
    IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress *completed;
    IAsyncOperationProgressHandler_DeploymentResult_DeploymentProgress *progress;
    /* Set together, once, when the status leaves Started */
    AsyncStatus status;
    IDeploymentResult *result;
    HRESULT error;
};

static LONG deployment_operation_next_id;

static inline struct deployment_operation *impl_from_IAsyncOperation( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface )
{
    return CONTAINING_RECORD( iface, struct deployment_operation, IAsyncOperation_iface );
}

static HRESULT WINAPI operation_QueryInterface( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface,
                                                REFIID iid, void **out )
{
    struct deployment_operation *impl = impl_from_IAsyncOperation( iface );

    TRACE( "iface %p, iid %s, out %p.\n", iface, debugstr_guid( iid ), out );

    if (IsEqualGUID( iid, &IID_IUnknown ) ||
        IsEqualGUID( iid, &IID_IInspectable ) ||
        IsEqualGUID( iid, &IID_IAgileObject ) ||
        IsEqualGUID( iid, &IID_IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress ))
    {
        *out = &impl->IAsyncOperation_iface;
        IInspectable_AddRef( *out );
        return S_OK;
    }

    if (IsEqualGUID( iid, &IID_IAsyncInfo ))
    {
        *out = &impl->IAsyncInfo_iface;
        IInspectable_AddRef( *out );
        return S_OK;
    }

    FIXME( "%s not implemented, returning E_NOINTERFACE.\n", debugstr_guid( iid ) );
    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI operation_AddRef( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface )
{
    struct deployment_operation *impl = impl_from_IAsyncOperation( iface );
    ULONG ref = InterlockedIncrement( &impl->ref );

    assert( ref > 1 );
    return ref;
}

static ULONG WINAPI operation_Release( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface )
{
    struct deployment_operation *impl = impl_from_IAsyncOperation( iface );
    ULONG ref = InterlockedDecrement( &impl->ref );

    assert( ref != ~0u );
    if (!ref)
    {
        if (impl->completed)
            IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress_Release( impl->completed );
        if (impl->progress)
            IAsyncOperationProgressHandler_DeploymentResult_DeploymentProgress_Release( impl->progress );
        if (impl->result) IDeploymentResult_Release( impl->result );
        free( impl );
    }
    return ref;
}

static HRESULT WINAPI operation_GetIids( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface,
                                         ULONG *iid_count, IID **iids )
{
    FIXME( "iface %p, iid_count %p, iids %p stub!\n", iface, iid_count, iids );
    return E_NOTIMPL;
}

static HRESULT WINAPI operation_GetRuntimeClassName( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface,
                                                     HSTRING *class_name )
{
    FIXME( "iface %p, class_name %p stub!\n", iface, class_name );
    return E_NOTIMPL;
}

static HRESULT WINAPI operation_GetTrustLevel( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface,
                                               TrustLevel *trust_level )
{
    TRACE( "iface %p, trust_level %p.\n", iface, trust_level );
    *trust_level = BaseTrust;
    return S_OK;
}

static HRESULT WINAPI operation_put_Progress( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface,
                                              IAsyncOperationProgressHandler_DeploymentResult_DeploymentProgress *handler )
{
    struct deployment_operation *impl = impl_from_IAsyncOperation( iface );
    IAsyncOperationProgressHandler_DeploymentResult_DeploymentProgress *old;

    TRACE( "iface %p, handler %p.\n", iface, handler );

    AcquireSRWLockExclusive( &impl->lock );
    if (impl->closed)
    {
        ReleaseSRWLockExclusive( &impl->lock );
        return E_ILLEGAL_METHOD_CALL;
    }
    if (handler) IAsyncOperationProgressHandler_DeploymentResult_DeploymentProgress_AddRef( handler );
    old = impl->progress;
    impl->progress = handler;
    ReleaseSRWLockExclusive( &impl->lock );
    if (old) IAsyncOperationProgressHandler_DeploymentResult_DeploymentProgress_Release( old );
    return S_OK;
}

static HRESULT WINAPI operation_get_Progress( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface,
                                              IAsyncOperationProgressHandler_DeploymentResult_DeploymentProgress **handler )
{
    struct deployment_operation *impl = impl_from_IAsyncOperation( iface );

    TRACE( "iface %p, handler %p.\n", iface, handler );

    if (!handler) return E_POINTER;
    AcquireSRWLockShared( &impl->lock );
    if ((*handler = impl->progress))
        IAsyncOperationProgressHandler_DeploymentResult_DeploymentProgress_AddRef( *handler );
    ReleaseSRWLockShared( &impl->lock );
    return S_OK;
}

static HRESULT WINAPI operation_put_Completed( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface,
                                               IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress *handler )
{
    struct deployment_operation *impl = impl_from_IAsyncOperation( iface );
    AsyncStatus status;

    TRACE( "iface %p, handler %p.\n", iface, handler );

    AcquireSRWLockExclusive( &impl->lock );
    if (impl->closed)
    {
        ReleaseSRWLockExclusive( &impl->lock );
        return E_ILLEGAL_METHOD_CALL;
    }
    if (impl->handler_set)
    {
        ReleaseSRWLockExclusive( &impl->lock );
        return E_ILLEGAL_DELEGATE_ASSIGNMENT;
    }
    impl->handler_set = TRUE;
    if (handler) IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress_AddRef( handler );
    assert( !impl->completed );
    impl->completed = handler;
    status = impl->status;
    ReleaseSRWLockExclusive( &impl->lock );

    /* A handler set while the operation runs is called by operation_complete */
    if (handler && status != Started)
        IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress_Invoke( handler, iface, status );
    return S_OK;
}

static HRESULT WINAPI operation_get_Completed( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface,
                                               IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress **handler )
{
    struct deployment_operation *impl = impl_from_IAsyncOperation( iface );

    TRACE( "iface %p, handler %p.\n", iface, handler );

    if (!handler) return E_POINTER;
    AcquireSRWLockShared( &impl->lock );
    if ((*handler = impl->completed))
        IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress_AddRef( *handler );
    ReleaseSRWLockShared( &impl->lock );
    return S_OK;
}

static HRESULT WINAPI operation_GetResults( IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress *iface,
                                            IDeploymentResult **results )
{
    struct deployment_operation *impl = impl_from_IAsyncOperation( iface );
    HRESULT hr = S_OK;

    TRACE( "iface %p, results %p.\n", iface, results );

    if (!results) return E_POINTER;
    *results = NULL;
    AcquireSRWLockShared( &impl->lock );
    if (impl->closed || impl->status == Started) hr = E_ILLEGAL_METHOD_CALL;
    else if (!impl->result) hr = impl->error;
    else IDeploymentResult_AddRef( (*results = impl->result) );
    ReleaseSRWLockShared( &impl->lock );
    assert( SUCCEEDED(hr) == (*results != NULL) );
    return hr;
}

static const struct IAsyncOperationWithProgress_DeploymentResult_DeploymentProgressVtbl operation_vtbl =
{
    operation_QueryInterface,
    operation_AddRef,
    operation_Release,
    /* IInspectable methods */
    operation_GetIids,
    operation_GetRuntimeClassName,
    operation_GetTrustLevel,
    /* IAsyncOperationWithProgress<DeploymentResult, DeploymentProgress> methods */
    operation_put_Progress,
    operation_get_Progress,
    operation_put_Completed,
    operation_get_Completed,
    operation_GetResults,
};

DEFINE_IINSPECTABLE( operation_info, IAsyncInfo, struct deployment_operation, IAsyncOperation_iface )

static HRESULT WINAPI operation_info_get_Id( IAsyncInfo *iface, UINT32 *id )
{
    struct deployment_operation *impl = impl_from_IAsyncInfo( iface );

    TRACE( "iface %p, id %p.\n", iface, id );

    if (!id) return E_POINTER;
    *id = impl->id;
    return S_OK;
}

static HRESULT WINAPI operation_info_get_Status( IAsyncInfo *iface, AsyncStatus *status )
{
    struct deployment_operation *impl = impl_from_IAsyncInfo( iface );
    HRESULT hr = S_OK;

    TRACE( "iface %p, status %p.\n", iface, status );

    if (!status) return E_POINTER;
    AcquireSRWLockShared( &impl->lock );
    if (impl->closed) hr = E_ILLEGAL_METHOD_CALL;
    else *status = impl->status;
    ReleaseSRWLockShared( &impl->lock );
    return hr;
}

static HRESULT WINAPI operation_info_get_ErrorCode( IAsyncInfo *iface, HRESULT *error_code )
{
    struct deployment_operation *impl = impl_from_IAsyncInfo( iface );
    HRESULT hr = S_OK;

    TRACE( "iface %p, error_code %p.\n", iface, error_code );

    if (!error_code) return E_POINTER;
    AcquireSRWLockShared( &impl->lock );
    if (impl->closed) hr = E_ILLEGAL_METHOD_CALL;
    else *error_code = impl->error;
    ReleaseSRWLockShared( &impl->lock );
    return hr;
}

static HRESULT WINAPI operation_info_Cancel( IAsyncInfo *iface )
{
    struct deployment_operation *impl = impl_from_IAsyncInfo( iface );
    BOOL closed;

    TRACE( "iface %p.\n", iface );

    /* TODO: cancel a running deployment; it runs to its end */
    AcquireSRWLockShared( &impl->lock );
    closed = impl->closed;
    ReleaseSRWLockShared( &impl->lock );
    return closed ? E_ILLEGAL_METHOD_CALL : S_OK;
}

static HRESULT WINAPI operation_info_Close( IAsyncInfo *iface )
{
    struct deployment_operation *impl = impl_from_IAsyncInfo( iface );
    HRESULT hr = S_OK;

    TRACE( "iface %p.\n", iface );

    AcquireSRWLockExclusive( &impl->lock );
    if (impl->status == Started) hr = E_ILLEGAL_STATE_CHANGE;
    else impl->closed = TRUE;
    ReleaseSRWLockExclusive( &impl->lock );
    return hr;
}

static const struct IAsyncInfoVtbl operation_info_vtbl =
{
    operation_info_QueryInterface,
    operation_info_AddRef,
    operation_info_Release,
    /* IInspectable methods */
    operation_info_GetIids,
    operation_info_GetRuntimeClassName,
    operation_info_GetTrustLevel,
    /* IAsyncInfo methods */
    operation_info_get_Id,
    operation_info_get_Status,
    operation_info_get_ErrorCode,
    operation_info_Cancel,
    operation_info_Close,
};

static struct deployment_operation *operation_create(void)
{
    struct deployment_operation *impl;

    if (!(impl = calloc( 1, sizeof(*impl) ))) return NULL;
    impl->IAsyncOperation_iface.lpVtbl = &operation_vtbl;
    impl->IAsyncInfo_iface.lpVtbl = &operation_info_vtbl;
    impl->ref = 1;
    impl->id = InterlockedIncrement( &deployment_operation_next_id );
    impl->status = Started;
    InitializeSRWLock( &impl->lock );
    return impl;
}

static void operation_complete( struct deployment_operation *impl, HRESULT error, HRESULT detail, const WCHAR *text )
{
    IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress *handler;
    IDeploymentResult *result = NULL;
    AsyncStatus status;
    HRESULT hr;

    if (FAILED(hr = deployment_result_create( detail, text, &result )) && SUCCEEDED(error)) error = hr;
    status = FAILED(error) ? Error : Completed;

    AcquireSRWLockExclusive( &impl->lock );
    assert( impl->status == Started );
    assert( !impl->closed );
    assert( !impl->result );
    impl->result = result;
    impl->error = error;
    impl->status = status;
    if ((handler = impl->completed))
        IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress_AddRef( handler );
    ReleaseSRWLockExclusive( &impl->lock );

    if (handler)
    {
        IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress_Invoke( handler, &impl->IAsyncOperation_iface, status );
        IAsyncOperationWithProgressCompletedHandler_DeploymentResult_DeploymentProgress_Release( handler );
    }
}

HRESULT deployment_operation_create_failed( HRESULT error, HRESULT detail, IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress **out )
{
    struct deployment_operation *impl;

    assert( FAILED(error) );
    assert( FAILED(detail) );
    if (!(impl = operation_create())) return E_OUTOFMEMORY;
    operation_complete( impl, error, detail, NULL );
    *out = &impl->IAsyncOperation_iface;
    return S_OK;
}

struct deployment_request
{
    struct deployment_operation *operation;
    enum deployment_action action;
    DWORD options;
    HANDLE token;
    WCHAR target[1];
};

static void request_free( struct deployment_request *request )
{
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_Release( &request->operation->IAsyncOperation_iface );
    if (request->token) CloseHandle( request->token );
    free( request );
}

static void CALLBACK request_callback( TP_CALLBACK_INSTANCE *instance, void *context )
{
    struct deployment_request *request = context;
    HRESULT error, detail;
    WCHAR *text = NULL;

    if (request->token && !SetThreadToken( NULL, request->token ))
        error = detail = HRESULT_FROM_WIN32( GetLastError() );
    else
    {
        error = deployment_service_call( request->action, request->target, request->options, &detail, &text );
        if (request->token) RevertToSelf();
    }
    operation_complete( request->operation, error, detail, text );
    midl_user_free( text );
    request_free( request );
}

/* The deployment runs on a pool thread for the user the calling thread acts as */
HRESULT deployment_operation_start( enum deployment_action action, const WCHAR *target, DWORD options,
                                    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress **out )
{
    struct deployment_request *request;
    TP_CALLBACK_ENVIRON environment;
    SIZE_T length = wcslen( target );
    HMODULE module;
    HRESULT hr;

    if (!(request = calloc( 1, offsetof( struct deployment_request, target[length + 1] ) ))) return E_OUTOFMEMORY;
    if (!(request->operation = operation_create()))
    {
        free( request );
        return E_OUTOFMEMORY;
    }
    request->action = action;
    request->options = options;
    memcpy( request->target, target, (length + 1) * sizeof(WCHAR) );

    if (!OpenThreadToken( GetCurrentThread(), TOKEN_QUERY | TOKEN_IMPERSONATE, TRUE, &request->token ))
    {
        request->token = NULL;
        if (GetLastError() != ERROR_NO_TOKEN)
        {
            hr = HRESULT_FROM_WIN32( GetLastError() );
            request_free( request );
            return hr;
        }
    }
    if (!GetModuleHandleExW( GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                             (const WCHAR *)request_callback, &module ))
    {
        hr = HRESULT_FROM_WIN32( GetLastError() );
        request_free( request );
        return hr;
    }

    memset( &environment, 0, sizeof(environment) );
    environment.Version = 1;
    environment.RaceDll = module;
    environment.u.s.LongFunction = 1;
    *out = &request->operation->IAsyncOperation_iface;
    IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_AddRef( *out );
    if (!TrySubmitThreadpoolCallback( request_callback, request, &environment ))
    {
        hr = HRESULT_FROM_WIN32( GetLastError() );
        IAsyncOperationWithProgress_DeploymentResult_DeploymentProgress_Release( *out );
        *out = NULL;
        request_free( request );
        return hr;
    }
    return S_OK;
}
