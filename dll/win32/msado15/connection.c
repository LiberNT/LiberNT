/*
 * Copyright 2019 Hans Leidekker for CodeWeavers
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

#include <stdarg.h>
#include "windef.h"
#include "winbase.h"
#define COBJMACROS
#define DBINITCONSTANTS
#include "initguid.h"
#include "ocidl.h"
#include "objbase.h"
#include "oledberr.h"
#include "msdasc.h"
#include "olectl.h"
#include "msado15_backcompat.h"

#include "wine/debug.h"
#ifdef __LIBERNT__
#include "wine/list.h"
#endif

#include "msado15_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(msado15);

struct connection;

#ifdef __LIBERNT__
struct connection_sink
{
    IUnknown *iface;
    BOOL dispatch;
};
#endif

struct connection_point
{
    IConnectionPoint   IConnectionPoint_iface;
    struct connection *conn;
    const IID         *riid;
#ifdef __LIBERNT__
    struct connection_sink *sinks;
#else
    IUnknown          **sinks;
#endif
    ULONG              sinks_size;
};

struct connection
{
    _Connection               Connection_iface;
    ISupportErrorInfo         ISupportErrorInfo_iface;
    IConnectionPointContainer IConnectionPointContainer_iface;
    ADOConnectionConstruction15 ADOConnectionConstruction15_iface;
    LONG                      refs;
    ObjectStateEnum           state;
    LONG                      timeout;
    LONG                      conn_timeout;
    WCHAR                    *datasource;
    WCHAR                    *provider;
    ConnectModeEnum           mode;
    CursorLocationEnum        location;
#ifdef __LIBERNT__
    IsolationLevelEnum        isolation;
    LONG                      attributes;
    ULONG                     transaction_level;
    Errors                    *errors;
    struct list               commands;
#endif
    IUnknown                 *session;
    BOOL                      dso_initialized;
    IDBInitialize            *dso;
    struct connection_point   cp_connev;
};

static inline struct connection *impl_from_Connection( _Connection *iface )
{
    return CONTAINING_RECORD( iface, struct connection, Connection_iface );
}

static inline struct connection *impl_from_ISupportErrorInfo( ISupportErrorInfo *iface )
{
    return CONTAINING_RECORD( iface, struct connection, ISupportErrorInfo_iface );
}

static inline struct connection *impl_from_IConnectionPointContainer( IConnectionPointContainer *iface )
{
    return CONTAINING_RECORD( iface, struct connection, IConnectionPointContainer_iface );
}

static inline struct connection *impl_from_ADOConnectionConstruction15( ADOConnectionConstruction15 *iface )
{
    return CONTAINING_RECORD( iface, struct connection, ADOConnectionConstruction15_iface );
}

static inline struct connection_point *impl_from_IConnectionPoint( IConnectionPoint *iface )
{
    return CONTAINING_RECORD( iface, struct connection_point, IConnectionPoint_iface );
}

static ULONG WINAPI connection_AddRef( _Connection *iface )
{
    struct connection *connection = impl_from_Connection( iface );
    return InterlockedIncrement( &connection->refs );
}

#ifdef __LIBERNT__
enum { adXactCommitRetaining = 0x20000, adXactAbortRetaining = 0x40000 };

static HRESULT connection_get_transaction( struct connection *connection, ITransactionLocal **transaction )
{
    HRESULT hr;

    if (connection->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    if (!connection->session) return MAKE_ADO_HRESULT( adErrFeatureNotAvailable );

    hr = IUnknown_QueryInterface( connection->session, &IID_ITransactionLocal, (void **)transaction );
    if (hr == E_NOINTERFACE) return MAKE_ADO_HRESULT( adErrFeatureNotAvailable );
    return hr;
}

static void connection_disconnect( struct connection *connection )
{
    ITransactionLocal *transaction;

    if (connection->transaction_level && SUCCEEDED(connection_get_transaction( connection, &transaction )))
    {
        while (connection->transaction_level &&
               SUCCEEDED(ITransactionLocal_Abort( transaction, NULL, FALSE, FALSE )))
            --connection->transaction_level;
        ITransactionLocal_Release( transaction );
    }
    connection->transaction_level = 0;
    connection->state = adStateClosed;
    while (!list_empty( &connection->commands ))
        command_disconnect( list_head( &connection->commands ) );
    if (connection->session)
    {
        IUnknown_Release( connection->session );
        connection->session = NULL;
    }
    if (connection->dso)
    {
        if (connection->dso_initialized)
            IDBInitialize_Uninitialize( connection->dso );
        IDBInitialize_Release( connection->dso );
        connection->dso = NULL;
    }
}

static HRESULT notify_disconnect( struct connection *connection )
{
    enum { DISPID_CONNECTION_DISCONNECT = 8 };
    static const IID null_iid;
    struct connection_point *point = &connection->cp_connev;
    _Connection *iface = &connection->Connection_iface;
    HRESULT hr = S_OK;
    ULONG i;

    _Connection_AddRef( iface );
    for (i = 0; i < point->sinks_size && SUCCEEDED(hr); ++i)
    {
        struct connection_sink sink = point->sinks[i];

        if (!sink.iface) continue;
        IUnknown_AddRef( sink.iface );
        if (sink.dispatch)
        {
            LONG status = adStatusOK;
            VARIANT args[2] = {0};
            DISPPARAMS params = {args, NULL, ARRAY_SIZE(args), 0};

            V_VT(&args[0]) = VT_UNKNOWN;
            V_UNKNOWN(&args[0]) = (IUnknown *)iface;
            V_VT(&args[1]) = VT_I4 | VT_BYREF;
            V_I4REF(&args[1]) = &status;
            hr = IDispatch_Invoke( (IDispatch *)sink.iface, DISPID_CONNECTION_DISCONNECT, &null_iid,
                                   LOCALE_SYSTEM_DEFAULT, DISPATCH_METHOD, &params, NULL, NULL, NULL );
        }
        else
        {
            EventStatusEnum status = adStatusOK;
            hr = ConnectionEventsVt_Disconnect( (ConnectionEventsVt *)sink.iface, &status, iface );
        }
        IUnknown_Release( sink.iface );
    }
    _Connection_Release( iface );
    return FAILED(hr) ? hr : S_OK;
}
#endif

static ULONG WINAPI connection_Release( _Connection *iface )
{
    struct connection *connection = impl_from_Connection( iface );
    LONG refs = InterlockedDecrement( &connection->refs );
    ULONG i;
    if (!refs)
    {
        TRACE( "destroying %p\n", connection );
        for (i = 0; i < connection->cp_connev.sinks_size; ++i)
        {
#ifdef __LIBERNT__
            if (connection->cp_connev.sinks[i].iface)
                IUnknown_Release( connection->cp_connev.sinks[i].iface );
#else
            if (connection->cp_connev.sinks[i])
                IUnknown_Release( connection->cp_connev.sinks[i] );
#endif
        }
#ifdef __LIBERNT__
        connection_disconnect( connection );
        if (connection->errors) Errors_Release( connection->errors );
#else
        _Connection_Close( iface );
#endif
        free( connection->cp_connev.sinks );
        free( connection->provider );
        free( connection->datasource );
        free( connection );
    }
    return refs;
}

static HRESULT WINAPI connection_QueryInterface( _Connection *iface, REFIID riid, void **obj )
{
    struct connection *connection = impl_from_Connection( iface );
    TRACE( "%p, %s, %p\n", connection, debugstr_guid(riid), obj );

    *obj = NULL;

    if (IsEqualGUID( riid, &IID__Connection ) ||
        IsEqualGUID( riid, &IID_Connection15) ||
        IsEqualGUID( riid, &IID__ADO) ||
        IsEqualGUID( riid, &IID_IDispatch ) ||
        IsEqualGUID( riid, &IID_IUnknown ))
    {
        *obj = iface;
    }
    else if(IsEqualGUID( riid, &IID_ISupportErrorInfo ))
    {
        *obj = &connection->ISupportErrorInfo_iface;
    }
    else if (IsEqualGUID( riid, &IID_IConnectionPointContainer ))
    {
        *obj = &connection->IConnectionPointContainer_iface;
    }
    else if (IsEqualGUID( riid, &IID_ADOConnectionConstruction15 ))
    {
        *obj = &connection->ADOConnectionConstruction15_iface;
    }
    else if (IsEqualGUID( riid, &IID_IRunnableObject ))
    {
        TRACE("IID_IRunnableObject not supported returning NULL\n");
        return E_NOINTERFACE;
    }
    else
    {
        FIXME( "interface %s not implemented\n", debugstr_guid(riid) );
        return E_NOINTERFACE;
    }
    connection_AddRef( iface );
    return S_OK;
}

static HRESULT WINAPI connection_GetTypeInfoCount( _Connection *iface, UINT *count )
{
    struct connection *connection = impl_from_Connection( iface );
    TRACE( "%p, %p\n", connection, count );
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI connection_GetTypeInfo( _Connection *iface, UINT index, LCID lcid, ITypeInfo **info )
{
    struct connection *connection = impl_from_Connection( iface );
    TRACE( "%p, %u, %lu, %p\n", connection, index, lcid, info );
    return get_typeinfo(Connection_tid, info);
}

static HRESULT WINAPI connection_GetIDsOfNames( _Connection *iface, REFIID riid, LPOLESTR *names, UINT count,
                                                LCID lcid, DISPID *dispid )
{
    struct connection *connection = impl_from_Connection( iface );
    HRESULT hr;
    ITypeInfo *typeinfo;

    TRACE( "%p, %s, %p, %u, %lu, %p\n", connection, debugstr_guid(riid), names, count, lcid, dispid );

    hr = get_typeinfo(Connection_tid, &typeinfo);
    if(SUCCEEDED(hr))
    {
        hr = ITypeInfo_GetIDsOfNames(typeinfo, names, count, dispid);
        ITypeInfo_Release(typeinfo);
    }

    return hr;
}

static HRESULT WINAPI connection_Invoke( _Connection *iface, DISPID member, REFIID riid, LCID lcid, WORD flags,
                                         DISPPARAMS *params, VARIANT *result, EXCEPINFO *excep_info, UINT *arg_err )
{
    struct connection *connection = impl_from_Connection( iface );
    HRESULT hr;
    ITypeInfo *typeinfo;

    TRACE( "%p, %ld, %s, %ld, %d, %p, %p, %p, %p\n", connection, member, debugstr_guid(riid), lcid, flags,
           params, result, excep_info, arg_err );

    hr = get_typeinfo(Connection_tid, &typeinfo);
    if(SUCCEEDED(hr))
    {
        hr = ITypeInfo_Invoke(typeinfo, &connection->Connection_iface, member, flags, params,
                               result, excep_info, arg_err);
        ITypeInfo_Release(typeinfo);
    }

    return hr;
}

static HRESULT WINAPI connection_get_Properties( _Connection *iface, Properties **obj )
{
    FIXME( "%p, %p\n", iface, obj );
    return E_NOTIMPL;
}

static HRESULT WINAPI connection_get_ConnectionString( _Connection *iface, BSTR *str )
{
    struct connection *connection = impl_from_Connection( iface );
    BSTR source = NULL;

    TRACE( "%p, %p\n", connection, str );

    if (connection->datasource && !(source = SysAllocString( connection->datasource ))) return E_OUTOFMEMORY;
    *str = source;
    return S_OK;
}

static HRESULT WINAPI connection_put_ConnectionString( _Connection *iface, BSTR str )
{
    struct connection *connection = impl_from_Connection( iface );
    WCHAR *source = NULL;

    TRACE( "%p, %s\n", connection, debugstr_w( str && !wcsstr( str, L"Password" ) ? L"<hidden>" : str ) );

    if (str && !(source = wcsdup( str ))) return E_OUTOFMEMORY;
    free( connection->datasource );
    connection->datasource = source;
    return S_OK;
}

static HRESULT WINAPI connection_get_CommandTimeout( _Connection *iface, LONG *timeout )
{
    struct connection *connection = impl_from_Connection( iface );
    TRACE( "%p, %p\n", connection, timeout );
    *timeout = connection->timeout;
    return S_OK;
}

static HRESULT WINAPI connection_put_CommandTimeout( _Connection *iface, LONG timeout )
{
    struct connection *connection = impl_from_Connection( iface );
    TRACE( "%p, %ld\n", connection, timeout );
#ifdef __LIBERNT__
    if (timeout < 0) return MAKE_ADO_HRESULT( adErrInvalidArgument );
#endif
    connection->timeout = timeout;
    return S_OK;
}

static HRESULT WINAPI connection_get_ConnectionTimeout( _Connection *iface, LONG *timeout )
{
    struct connection *connection = impl_from_Connection( iface );
    TRACE( "%p, %p\n", connection, timeout );
    *timeout = connection->conn_timeout;
    return S_OK;
}

static HRESULT WINAPI connection_put_ConnectionTimeout( _Connection *iface, LONG timeout )
{
    struct connection *connection = impl_from_Connection( iface );
    TRACE( "%p, %ld\n", connection, timeout );
#ifdef __LIBERNT__
    if (connection->state != adStateClosed) return MAKE_ADO_HRESULT( adErrObjectOpen );
    if (timeout < 0) return MAKE_ADO_HRESULT( adErrInvalidArgument );
#endif
    connection->conn_timeout = timeout;
    return S_OK;
}

static HRESULT WINAPI connection_get_Version( _Connection *iface, BSTR *str )
{
    struct connection *connection = impl_from_Connection( iface );
    TRACE( "%p, %p\n", connection, str );
    *str = SysAllocString( L"2.8" );
    return S_OK;
}

static HRESULT WINAPI connection_Close( _Connection *iface )
{
    struct connection *connection = impl_from_Connection( iface );

    TRACE( "%p\n", connection );

    if (connection->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
#ifdef __LIBERNT__
    if (connection->transaction_level) return MAKE_ADO_HRESULT( adErrInTransaction );
    connection_disconnect( connection );
    return notify_disconnect( connection );
#else
    if (connection->session)
    {
        IUnknown_Release( connection->session );
        connection->session = NULL;
    }
    if (connection->dso)
    {
        if (connection->dso_initialized)
            IDBInitialize_Uninitialize( connection->dso );
        IDBInitialize_Release( connection->dso );
        connection->dso = NULL;
    }
    connection->state = adStateClosed;
    return S_OK;
#endif
}

#ifdef __LIBERNT__
static HRESULT connection_ensure_errors( struct connection *connection )
{
    if (connection->errors) return S_OK;
    return Errors_create( &connection->errors );
}

static HRESULT connection_capture_error( struct connection *connection, HRESULT result, BOOL synthesize )
{
    IErrorInfo *info = NULL;

    if (GetErrorInfo( 0, &info ) != S_OK && (!synthesize || SUCCEEDED(result))) return result;
    if (SUCCEEDED(connection_ensure_errors( connection )))
    {
        HRESULT reported = Errors_record( connection->errors, result, info );
        if (FAILED(result)) result = reported;
    }
    if (info)
    {
        SetErrorInfo( 0, info );
        IErrorInfo_Release( info );
    }
    return result;
}

static HRESULT connection_execute_without_records( struct connection *connection, BSTR command,
        VARIANT *affected, LONG options )
{
    static const IID null_iid;
    const LONG async_options = adAsyncExecute | adAsyncFetch | adAsyncFetchNonBlocking;
    const LONG command_types = adCmdText | adCmdStoredProc | adCmdUnknown;
    LONG command_type = options & command_types;
    ICommandProperties *properties = NULL;
    ICommandText *text = NULL;
    ICommand *provider = NULL;
    IUnknown *session = connection->session, *rowset = NULL;
    IDBCreateCommand *factory = NULL;
    DBROWCOUNT rows = -1;
    DBPROP prop = {0};
    DBPROPSET set = {&prop, 1, DBPROPSET_ROWSET};
    HRESULT hr;

    if (connection->errors) Errors_Clear( connection->errors );
    SetErrorInfo( 0, NULL );
    if ((options & ~(command_types | async_options | adExecuteNoRecords)) ||
            (command_type && (command_type & (command_type - 1))))
        return MAKE_ADO_HRESULT( adErrInvalidArgument );
    if (!session) return MAKE_ADO_HRESULT( adErrFeatureNotAvailable );

    IUnknown_AddRef( session );
    hr = IUnknown_QueryInterface( session, &IID_IDBCreateCommand, (void **)&factory );
    if (FAILED(hr)) goto report;

    hr = IDBCreateCommand_CreateCommand( factory, NULL, &IID_ICommand, (IUnknown **)&provider );
    if (FAILED(hr)) goto report;
    if (!provider)
    {
        hr = E_UNEXPECTED;
        goto report;
    }
    hr = ICommand_QueryInterface( provider, &IID_ICommandProperties, (void **)&properties );
    if (FAILED(hr)) goto report;
    prop.dwPropertyID = DBPROP_COMMANDTIMEOUT;
    prop.dwOptions = DBPROPOPTIONS_OPTIONAL;
    prop.colid = DB_NULLID;
    V_VT(&prop.vValue) = VT_I4;
    V_I4(&prop.vValue) = 30;
    hr = ICommandProperties_SetProperties( properties, 1, &set );
    if (FAILED(hr)) goto report;
    prop.dwStatus = 0;
    V_I4(&prop.vValue) = connection->timeout;
    hr = ICommandProperties_SetProperties( properties, 1, &set );
    if (FAILED(hr)) goto report;
    if (options & async_options)
    {
        hr = MAKE_ADO_HRESULT( (options & (adAsyncFetch | adAsyncFetchNonBlocking)) ?
                               adErrInvalidArgument : adErrFeatureNotAvailable );
        goto release;
    }

    hr = ICommand_QueryInterface( provider, &IID_ICommandText, (void **)&text );
    if (FAILED(hr)) goto report;
    hr = ICommandText_SetCommandText( text, &DBGUID_DEFAULT, SysStringLen(command) ? command : NULL );
    if (FAILED(hr)) goto report;
    if (connection->state == adStateClosed || connection->session != session)
    {
        hr = MAKE_ADO_HRESULT( adErrObjectClosed );
        goto release;
    }
    hr = ICommand_Execute( provider, NULL, &null_iid, NULL, &rows, &rowset );

report:
    hr = connection_capture_error( connection, hr, TRUE );
release:
    if (rowset) IUnknown_Release( rowset );
    if (text) ICommandText_Release( text );
    if (properties) ICommandProperties_Release( properties );
    if (provider) ICommand_Release( provider );
    if (factory) IDBCreateCommand_Release( factory );
    IUnknown_Release( session );
    if (FAILED(hr)) return hr;
    if (affected)
    {
        V_VT(affected) = VT_I4;
        V_I4(affected) = (LONG)rows;
    }
    return S_OK;
}
#endif

static HRESULT WINAPI connection_Execute( _Connection *iface, BSTR command, VARIANT *records_affected,
                                          LONG options, _Recordset **record_set )
{
    struct connection *connection = impl_from_Connection( iface );
    HRESULT hr;
    _Recordset *recordset;
    VARIANT source, active;
    IDispatch *dispatch;

    FIXME( "%p, %s, %p, 0x%08lx, %p Semi-stub\n", iface, debugstr_w(command), records_affected, options, record_set );

    if (connection->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
#ifdef __LIBERNT__
    if (options != adOptionUnspecified && (options & adExecuteNoRecords))
    {
        if (record_set) *record_set = NULL;
        return connection_execute_without_records( connection, command, records_affected, options );
    }
#endif

    hr = Recordset_create( (void**)&recordset);
    if (FAILED(hr))
    {
        return hr;
    }

    _Recordset_put_CursorLocation(recordset, connection->location);

    V_VT(&source) = VT_BSTR;
    V_BSTR(&source) = command;

    hr = _Connection_QueryInterface(&connection->Connection_iface, &IID_IDispatch, (void**)&dispatch);
    if (FAILED(hr))
    {
        _Recordset_Release(recordset);
        return hr;
    }

    V_VT(&active) = VT_DISPATCH;
    V_DISPATCH(&active) = dispatch;

#ifdef __LIBERNT__
    SetErrorInfo( 0, NULL );
#endif
    hr = _Recordset_Open(recordset, source, active, adOpenDynamic, adLockPessimistic, 0);
#ifdef __LIBERNT__
    if (FAILED(hr)) hr = connection_capture_error( connection, hr, FALSE );
#endif
    VariantClear(&active);
    if (FAILED(hr))
    {
        _Recordset_Release(recordset);
        return hr;
    }

    if (records_affected)
    {
        ADO_LONGPTR count;
        _Recordset_get_RecordCount(recordset, &count);
        V_VT(records_affected) = VT_I4;
        V_I4(records_affected) = count;
    }

    *record_set = recordset;

    return hr;
}

#ifdef __LIBERNT__
static HRESULT WINAPI connection_BeginTrans( _Connection *iface, LONG *transaction_level )
{
    struct connection *connection = impl_from_Connection( iface );
    ITransactionLocal *transaction;
    ULONG level = 0;
    HRESULT hr;

    if (!transaction_level) return E_POINTER;
    *transaction_level = 0;
    hr = connection_get_transaction( connection, &transaction );
    if (FAILED(hr)) return hr;

    SetErrorInfo( 0, NULL );
    hr = ITransactionLocal_StartTransaction( transaction, connection->isolation, 0, NULL, &level );
    if (SUCCEEDED(hr))
    {
        *transaction_level = level;
        connection->transaction_level = level;
    }
    else hr = connection_capture_error( connection, hr, FALSE );
    ITransactionLocal_Release( transaction );
    return hr;
}

static HRESULT connection_finish_transaction( struct connection *connection, BOOL commit )
{
    ITransactionLocal *transaction;
    BOOL retaining;
    HRESULT hr = connection_get_transaction( connection, &transaction );

    if (FAILED(hr)) return hr;

    SetErrorInfo( 0, NULL );
    if (commit)
    {
        retaining = !!(connection->attributes & adXactCommitRetaining);
        hr = ITransactionLocal_Commit( transaction, retaining, 0, 0 );
    }
    else
    {
        retaining = !!(connection->attributes & adXactAbortRetaining);
        hr = ITransactionLocal_Abort( transaction, NULL, retaining, FALSE );
    }

    if (FAILED(hr)) hr = connection_capture_error( connection, hr, FALSE );
    else if (!retaining && connection->transaction_level) --connection->transaction_level;
    ITransactionLocal_Release( transaction );
    return hr;
}

static HRESULT WINAPI connection_CommitTrans( _Connection *iface )
{
    return connection_finish_transaction( impl_from_Connection(iface), TRUE );
}

static HRESULT WINAPI connection_RollbackTrans( _Connection *iface )
{
    return connection_finish_transaction( impl_from_Connection(iface), FALSE );
}
#else
static HRESULT WINAPI connection_BeginTrans( _Connection *iface, LONG *transaction_level )
{
    FIXME( "%p, %p\n", iface, transaction_level );
    return E_NOTIMPL;
}

static HRESULT WINAPI connection_CommitTrans( _Connection *iface )
{
    FIXME( "%p\n", iface );
    return E_NOTIMPL;
}

static HRESULT WINAPI connection_RollbackTrans( _Connection *iface )
{
    FIXME( "%p\n", iface );
    return E_NOTIMPL;
}
#endif

static HRESULT WINAPI connection_Open( _Connection *iface, BSTR connect_str, BSTR userid, BSTR password,
                                       LONG options )
{
    struct connection *connection = impl_from_Connection( iface );
    IDBCreateSession *create_session;
    BOOL dso_initialized = FALSE;
    IDataInitialize *datainit;
    IDBInitialize *dso = NULL;
    IUnknown *session = NULL;
    HRESULT hr;

    TRACE( "%p, %s, %s, %p, %08lx\n", iface, debugstr_w(connect_str), debugstr_w(userid), password, options );

    /* TODO - Update username/password if required. */
    if ((userid && *userid) || (password && *password))
        FIXME("Username/password parameters currently not supported\n");

    if (connection->state == adStateOpen) return MAKE_ADO_HRESULT( adErrObjectOpen );
    if (!connect_str) return E_FAIL;

#ifdef __LIBERNT__
    hr = CoCreateInstance( &CLSID_MSDAINITIALIZE, NULL, CLSCTX_INPROC_SERVER, &IID_IDataInitialize,
                           (void **)&datainit );
    if (hr == REGDB_E_CLASSNOTREG) return MAKE_ADO_HRESULT( adErrProviderNotFound );
    if (hr != S_OK) return hr;
#else
    if ((hr = CoCreateInstance( &CLSID_MSDAINITIALIZE, NULL, CLSCTX_INPROC_SERVER, &IID_IDataInitialize,
                                (void **)&datainit )) != S_OK) return hr;
#endif
    hr = IDataInitialize_GetDataSource( datainit, NULL, CLSCTX_INPROC_SERVER, connect_str,
                                        &IID_IDBInitialize, (IUnknown **)&dso);
    IDataInitialize_Release( datainit );
#ifdef __LIBERNT__
    if (hr == REGDB_E_CLASSNOTREG || hr == CO_E_CLASSSTRING) hr = MAKE_ADO_HRESULT( adErrProviderNotFound );
#endif
    if (hr != S_OK) goto done;

    if ((hr = IDBInitialize_Initialize( dso )) != S_OK) goto done;
    dso_initialized = TRUE;

    hr = IDBInitialize_QueryInterface( dso, &IID_IDBCreateSession, (void **)&create_session );
    if (hr == S_OK)
    {
        hr = IDBCreateSession_CreateSession( create_session, NULL, &IID_IUnknown, &session );
        IDBCreateSession_Release( create_session );
    }
    if (hr != S_OK) goto done;

    hr = ADOConnectionConstruction15_WrapDSOandSession(
            &connection->ADOConnectionConstruction15_iface, (IUnknown *)dso, session );
    if (SUCCEEDED(hr))
    {
        connection->dso_initialized = TRUE;
        dso_initialized = FALSE;
        hr = S_OK;
    }
done:
    if (session) IUnknown_Release( session );
    if (dso_initialized) IDBInitialize_Uninitialize( dso );
    if (dso) IDBInitialize_Release( dso );

    TRACE("ret 0x%08lx\n", hr);
    return hr;
}

static HRESULT WINAPI connection_get_Errors( _Connection *iface, Errors **obj )
{
#ifdef __LIBERNT__
    struct connection *connection = impl_from_Connection( iface );
    HRESULT hr;

    TRACE( "%p, %p\n", iface, obj );

    if (!obj) return E_POINTER;
    *obj = NULL;
    hr = connection_ensure_errors( connection );
    if (FAILED(hr)) return hr;

    *obj = connection->errors;
    Errors_AddRef( *obj );
    return S_OK;
#else
    FIXME( "%p, %p\n", iface, obj );
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI connection_get_DefaultDatabase( _Connection *iface, BSTR *str )
{
#ifdef __LIBERNT__
    struct connection *connection = impl_from_Connection( iface );

    if (connection->state == adStateClosed)
    {
        if (str) *str = NULL;
        return MAKE_ADO_HRESULT( adErrObjectClosed );
    }
#endif
    FIXME( "%p, %p\n", iface, str );
    return E_NOTIMPL;
}

static HRESULT WINAPI connection_put_DefaultDatabase( _Connection *iface, BSTR str )
{
#ifdef __LIBERNT__
    struct connection *connection = impl_from_Connection( iface );

    if (connection->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
#endif
    FIXME( "%p, %s\n", iface, debugstr_w(str) );
    return E_NOTIMPL;
}

#ifdef __LIBERNT__
static HRESULT WINAPI connection_get_IsolationLevel( _Connection *iface, IsolationLevelEnum *level )
{
    struct connection *connection = impl_from_Connection( iface );

    if (!level) return E_POINTER;
    *level = connection->isolation;
    return S_OK;
}

static HRESULT WINAPI connection_put_IsolationLevel( _Connection *iface, IsolationLevelEnum level )
{
    struct connection *connection = impl_from_Connection( iface );

    switch (level)
    {
    case adXactUnspecified:
    case adXactChaos:
    case adXactReadUncommitted:
    case adXactReadCommitted:
    case adXactRepeatableRead:
    case adXactSerializable:
        connection->isolation = level;
        return S_OK;
    default:
        return MAKE_ADO_HRESULT( adErrInvalidArgument );
    }
}

static HRESULT WINAPI connection_get_Attributes( _Connection *iface, LONG *attr )
{
    struct connection *connection = impl_from_Connection( iface );

    if (!attr) return E_POINTER;
    *attr = connection->attributes;
    return S_OK;
}

static HRESULT WINAPI connection_put_Attributes( _Connection *iface, LONG attr )
{
    struct connection *connection = impl_from_Connection( iface );

    connection->attributes = attr & (adXactCommitRetaining | adXactAbortRetaining);
    return S_OK;
}
#else
static HRESULT WINAPI connection_get_IsolationLevel( _Connection *iface, IsolationLevelEnum *level )
{
    FIXME( "%p, %p\n", iface, level );
    return E_NOTIMPL;
}

static HRESULT WINAPI connection_put_IsolationLevel( _Connection *iface, IsolationLevelEnum level )
{
    FIXME( "%p, %d\n", iface, level );
    return E_NOTIMPL;
}

static HRESULT WINAPI connection_get_Attributes( _Connection *iface, LONG *attr )
{
    FIXME( "%p, %p\n", iface, attr );
    return E_NOTIMPL;
}

static HRESULT WINAPI connection_put_Attributes( _Connection *iface, LONG attr )
{
    FIXME( "%p, %ld\n", iface, attr );
    return E_NOTIMPL;
}
#endif

static HRESULT WINAPI connection_get_CursorLocation( _Connection *iface, CursorLocationEnum *cursor_loc )
{
    struct connection *connection = impl_from_Connection( iface );

    TRACE( "%p, %p\n", iface, cursor_loc );

    *cursor_loc = connection->location;
    return S_OK;
}

static HRESULT WINAPI connection_put_CursorLocation( _Connection *iface, CursorLocationEnum cursor_loc )
{
    struct connection *connection = impl_from_Connection( iface );

    TRACE( "%p, %u\n", iface, cursor_loc );

#ifdef __LIBERNT__
    if (cursor_loc < adUseNone || cursor_loc > adUseClient)
        return MAKE_ADO_HRESULT( adErrInvalidArgument );
#endif
    connection->location = cursor_loc;
    return S_OK;
}

static HRESULT WINAPI connection_get_Mode( _Connection *iface, ConnectModeEnum *mode )
{
    struct connection *connection = impl_from_Connection( iface );

    TRACE( "%p, %p\n", iface, mode );

    *mode = connection->mode;
    return S_OK;
}

static HRESULT WINAPI connection_put_Mode( _Connection *iface, ConnectModeEnum mode )
{
    struct connection *connection = impl_from_Connection( iface );

    TRACE( "%p, %u\n", iface, mode );

#ifdef __LIBERNT__
    if (connection->state != adStateClosed) return MAKE_ADO_HRESULT( adErrObjectOpen );
    if (mode & ~(adModeReadWrite | adModeShareExclusive | adModeShareDenyNone))
        return MAKE_ADO_HRESULT( adErrIllegalOperation );
#endif
    connection->mode = mode;
    return S_OK;
}

static HRESULT WINAPI connection_get_Provider( _Connection *iface, BSTR *str )
{
    struct connection *connection = impl_from_Connection( iface );
    BSTR provider = NULL;

    TRACE( "%p, %p\n", iface, str );

    if (connection->provider && !(provider = SysAllocString( connection->provider ))) return E_OUTOFMEMORY;
    *str = provider;
    return S_OK;
}

static HRESULT WINAPI connection_put_Provider( _Connection *iface, BSTR str )
{
    struct connection *connection = impl_from_Connection( iface );
    WCHAR *provider = NULL;

    TRACE( "%p, %s\n", iface, debugstr_w(str) );

    if (!str) return MAKE_ADO_HRESULT(adErrInvalidArgument);
#ifdef __LIBERNT__
    if (!*str) return MAKE_ADO_HRESULT( adErrInvalidArgument );
#endif

    if (!(provider = wcsdup( str ))) return E_OUTOFMEMORY;
    free( connection->provider );
    connection->provider = provider;
    return S_OK;
}

static HRESULT WINAPI connection_get_State( _Connection *iface, LONG *state )
{
    struct connection *connection = impl_from_Connection( iface );
    TRACE( "%p, %p\n", connection, state );
    *state = connection->state;
    return S_OK;
}

#ifdef __LIBERNT__
static const GUID schema_cubes = {0xc8b522d8, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};
static const GUID schema_dimensions = {0xc8b522d9, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};
static const GUID schema_hierarchies = {0xc8b522da, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};
static const GUID schema_levels = {0xc8b522db, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};
static const GUID schema_measures = {0xc8b522dc, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};
static const GUID schema_properties = {0xc8b522dd, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};
static const GUID schema_members = {0xc8b522de, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};
static const GUID schema_trustees = {0xc8b522ef, 0x5cf3, 0x11ce, {0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d}};
static const GUID schema_functions = {0xa07ccd07, 0x8148, 0x11d0, {0x87, 0xbb, 0, 0xc0, 0x4f, 0xc3, 0x39, 0x42}};
static const GUID schema_actions = {0xa07ccd08, 0x8148, 0x11d0, {0x87, 0xbb, 0, 0xc0, 0x4f, 0xc3, 0x39, 0x42}};
static const GUID schema_commands = {0xa07ccd09, 0x8148, 0x11d0, {0x87, 0xbb, 0, 0xc0, 0x4f, 0xc3, 0x39, 0x42}};
static const GUID schema_sets = {0xa07ccd0b, 0x8148, 0x11d0, {0x87, 0xbb, 0, 0xc0, 0x4f, 0xc3, 0x39, 0x42}};

static HRESULT connection_schema_guid(SchemaEnum schema, VARIANT schema_id, GUID *guid)
{
    static const GUID *const schemas[] =
    {
        [adSchemaAsserts] = &DBSCHEMA_ASSERTIONS,
        [adSchemaCatalogs] = &DBSCHEMA_CATALOGS,
        [adSchemaCharacterSets] = &DBSCHEMA_CHARACTER_SETS,
        [adSchemaCollations] = &DBSCHEMA_COLLATIONS,
        [adSchemaColumns] = &DBSCHEMA_COLUMNS,
        [adSchemaCheckConstraints] = &DBSCHEMA_CHECK_CONSTRAINTS,
        [adSchemaConstraintColumnUsage] = &DBSCHEMA_CONSTRAINT_COLUMN_USAGE,
        [adSchemaConstraintTableUsage] = &DBSCHEMA_CONSTRAINT_TABLE_USAGE,
        [adSchemaKeyColumnUsage] = &DBSCHEMA_KEY_COLUMN_USAGE,
        [adSchemaReferentialConstraints] = &DBSCHEMA_REFERENTIAL_CONSTRAINTS,
        [adSchemaTableConstraints] = &DBSCHEMA_TABLE_CONSTRAINTS,
        [adSchemaColumnsDomainUsage] = &DBSCHEMA_COLUMN_DOMAIN_USAGE,
        [adSchemaIndexes] = &DBSCHEMA_INDEXES,
        [adSchemaColumnPrivileges] = &DBSCHEMA_COLUMN_PRIVILEGES,
        [adSchemaTablePrivileges] = &DBSCHEMA_TABLE_PRIVILEGES,
        [adSchemaUsagePrivileges] = &DBSCHEMA_USAGE_PRIVILEGES,
        [adSchemaProcedures] = &DBSCHEMA_PROCEDURES,
        [adSchemaSchemata] = &DBSCHEMA_SCHEMATA,
        [adSchemaSQLLanguages] = &DBSCHEMA_SQL_LANGUAGES,
        [adSchemaStatistics] = &DBSCHEMA_STATISTICS,
        [adSchemaTables] = &DBSCHEMA_TABLES,
        [adSchemaTranslations] = &DBSCHEMA_TRANSLATIONS,
        [adSchemaProviderTypes] = &DBSCHEMA_PROVIDER_TYPES,
        [adSchemaViews] = &DBSCHEMA_VIEWS,
        [adSchemaViewColumnUsage] = &DBSCHEMA_VIEW_COLUMN_USAGE,
        [adSchemaViewTableUsage] = &DBSCHEMA_VIEW_TABLE_USAGE,
        [adSchemaProcedureParameters] = &DBSCHEMA_PROCEDURE_PARAMETERS,
        [adSchemaForeignKeys] = &DBSCHEMA_FOREIGN_KEYS,
        [adSchemaPrimaryKeys] = &DBSCHEMA_PRIMARY_KEYS,
        [adSchemaProcedureColumns] = &DBSCHEMA_PROCEDURE_COLUMNS,
        [adSchemaCubes] = &schema_cubes,
        [adSchemaDimensions] = &schema_dimensions,
        [adSchemaHierarchies] = &schema_hierarchies,
        [adSchemaLevels] = &schema_levels,
        [adSchemaMeasures] = &schema_measures,
        [adSchemaProperties] = &schema_properties,
        [adSchemaMembers] = &schema_members,
        [adSchemaTrustees] = &schema_trustees,
        [adSchemaFunctions] = &schema_functions,
        [adSchemaActions] = &schema_actions,
        [adSchemaCommands] = &schema_commands,
        [adSchemaSets] = &schema_sets,
    };

    if (schema == adSchemaProviderSpecific)
    {
        if (V_VT(&schema_id) != VT_BSTR || SysStringLen(V_BSTR(&schema_id)) != 38 ||
            FAILED(IIDFromString(V_BSTR(&schema_id), guid)))
            return MAKE_ADO_HRESULT(adErrInvalidArgument);
        return S_OK;
    }

    if (V_VT(&schema_id) != VT_ERROR || V_ERROR(&schema_id) != DISP_E_PARAMNOTFOUND ||
        schema < adSchemaAsserts || schema > adSchemaSets)
        return MAKE_ADO_HRESULT(adErrInvalidArgument);

    if (!schemas[schema]) return E_NOTIMPL;
    *guid = *schemas[schema];
    return S_OK;
}

static HRESULT connection_get_schema_rowset(struct connection *connection, SchemaEnum schema,
                                            VARIANT restrictions, VARIANT schema_id, IUnknown **rowset)
{
    IDBSchemaRowset *schema_rowset;
    VARIANT *values = NULL;
    SAFEARRAY *array = NULL;
    ULONG count = 0;
    GUID guid;
    HRESULT hr;

    if (connection->errors) Errors_Clear(connection->errors);
    if (connection->state == adStateClosed) return MAKE_ADO_HRESULT(adErrObjectClosed);

    hr = connection_schema_guid(schema, schema_id, &guid);
    if (FAILED(hr)) return hr;

    if (V_VT(&restrictions) == (VT_ARRAY | VT_VARIANT))
    {
        array = V_ARRAY(&restrictions);
        if (!array || SafeArrayGetDim(array) != 1) return MAKE_ADO_HRESULT(adErrInvalidArgument);
        count = array->rgsabound[0].cElements;
    }
    else if (V_VT(&restrictions) != VT_ERROR || V_ERROR(&restrictions) != DISP_E_PARAMNOTFOUND)
    {
        count = 1;
        values = &restrictions;
    }

    hr = IUnknown_QueryInterface(connection->session, &IID_IDBSchemaRowset, (void **)&schema_rowset);
    if (FAILED(hr)) return MAKE_ADO_HRESULT(adErrFeatureNotAvailable);

    if (array && count)
    {
        hr = SafeArrayAccessData(array, (void **)&values);
        if (FAILED(hr))
        {
            IDBSchemaRowset_Release(schema_rowset);
            return hr;
        }
    }

    SetErrorInfo(0, NULL);
    hr = IDBSchemaRowset_GetRowset(schema_rowset, NULL, &guid, count, values, &IID_IUnknown, 0, NULL, rowset);
    if (FAILED(hr)) hr = connection_capture_error(connection, hr, FALSE);
    if (array && count) SafeArrayUnaccessData(array);
    IDBSchemaRowset_Release(schema_rowset);
    return hr;
}
#endif

static HRESULT WINAPI connection_OpenSchema( _Connection *iface, SchemaEnum schema, VARIANT restrictions,
                                             VARIANT schema_id, _Recordset **record_set )
{
    struct connection *connection = impl_from_Connection( iface );
    ADORecordsetConstruction *construct;
#ifdef __LIBERNT__
    _Recordset *recordset;
    VARIANT conn;
    IUnknown *rowset;
#else
    IDBSchemaRowset *schema_rowset;
    _Recordset *recordset;
    VARIANT *restr, conn;
    ULONG restr_count;
    IUnknown *rowset;
    const GUID *guid;
#endif
    HRESULT hr;

    TRACE( "%p, %d, %s, %s, %p\n", iface, schema, debugstr_variant(&restrictions),
           debugstr_variant(&schema_id), record_set );

#ifdef __LIBERNT__
    if (!record_set) return E_POINTER;
    *record_set = NULL;
    rowset = NULL;
    hr = connection_get_schema_rowset(connection, schema, restrictions, schema_id, &rowset);
    if (FAILED(hr)) return hr;
    if (!rowset) return E_UNEXPECTED;
#else
    if (connection->state == adStateClosed) return MAKE_ADO_HRESULT( adErrObjectClosed );
    if (V_VT(&schema_id) != VT_ERROR || V_ERROR(&schema_id) != DISP_E_PARAMNOTFOUND)
    {
        FIXME( "schema_id = %s\n", debugstr_variant(&schema_id) );
        return E_NOTIMPL;
    }

    if (V_VT(&restrictions) == (VT_VARIANT | VT_ARRAY))
    {
        SAFEARRAY *arr = V_ARRAY(&restrictions);
        LONG ubound, lbound;

        if (SafeArrayGetDim( arr ) != 1) return MAKE_ADO_HRESULT( adErrInvalidArgument );
        if (FAILED((hr = SafeArrayGetUBound( arr, 1, &ubound )))) return hr;
        if (FAILED((hr = SafeArrayGetLBound( arr, 1, &lbound )))) return hr;
        if (FAILED((hr = SafeArrayAccessData( arr, (void **)&restr )))) return hr;
        restr_count = ubound - lbound + 1;
    }
    else if (V_VT(&restrictions) != VT_ERROR || V_ERROR(&restrictions) != DISP_E_PARAMNOTFOUND)
    {
        FIXME( "restrictions = %s\n", debugstr_variant(&restrictions) );
        return E_NOTIMPL;
    }
    else
    {
        restr_count = 0;
        restr = NULL;
    }

    hr = IUnknown_QueryInterface( connection->session, &IID_IDBSchemaRowset, (void**)&schema_rowset );
    if (FAILED(hr))
    {
        if (restr) SafeArrayUnaccessData( V_ARRAY(&restrictions) );
        return MAKE_ADO_HRESULT( adErrFeatureNotAvailable );
    }

    switch(schema)
    {
    case adSchemaTables:
        if (restr_count > CRESTRICTIONS_DBSCHEMA_TABLES)
            hr = MAKE_ADO_HRESULT( adErrFeatureNotAvailable );
        guid = &DBSCHEMA_TABLES;
        break;
    default:
        FIXME( "unsupported schema: %d\n", schema );
        hr = E_NOTIMPL;
        break;
    }

    if (SUCCEEDED(hr))
    {
        hr = IDBSchemaRowset_GetRowset( schema_rowset, NULL, guid,
                    restr_count, restr, &IID_IRowset, 0, NULL, &rowset );
    }
    if (restr) SafeArrayUnaccessData( V_ARRAY(&restrictions) );
    IDBSchemaRowset_Release( schema_rowset );
    if (FAILED(hr)) return hr;
#endif

    hr = Recordset_create( (void **)&recordset );
    if (FAILED(hr))
    {
        IUnknown_Release( rowset );
        return hr;
    }

    V_VT(&conn) = VT_DISPATCH;
    V_DISPATCH(&conn) = (IDispatch *)iface;
    hr = _Recordset_put_ActiveConnection( recordset, conn );

    if (SUCCEEDED(hr))
        hr = _Recordset_QueryInterface( recordset, &IID_ADORecordsetConstruction, (void**)&construct );
    if (SUCCEEDED(hr))
    {
        hr = ADORecordsetConstruction_put_Rowset( construct, rowset );
        ADORecordsetConstruction_Release( construct );
    }
    IUnknown_Release( rowset );
#ifdef __LIBERNT__
    if (FAILED(hr)) _Recordset_Release(recordset);
#endif
    if (FAILED(hr)) return hr;

    *record_set = recordset;
    return S_OK;
}

static HRESULT WINAPI connection_Cancel( _Connection *iface )
{
#ifdef __LIBERNT__
    struct connection *connection = impl_from_Connection( iface );

    TRACE( "%p\n", iface );

    if (connection->state == adStateClosed || connection->state == adStateOpen) return S_OK;
#endif
    FIXME( "%p\n", iface );
    return E_NOTIMPL;
}

static const struct _ConnectionVtbl connection_vtbl =
{
    connection_QueryInterface,
    connection_AddRef,
    connection_Release,
    connection_GetTypeInfoCount,
    connection_GetTypeInfo,
    connection_GetIDsOfNames,
    connection_Invoke,
    connection_get_Properties,
    connection_get_ConnectionString,
    connection_put_ConnectionString,
    connection_get_CommandTimeout,
    connection_put_CommandTimeout,
    connection_get_ConnectionTimeout,
    connection_put_ConnectionTimeout,
    connection_get_Version,
    connection_Close,
    connection_Execute,
    connection_BeginTrans,
    connection_CommitTrans,
    connection_RollbackTrans,
    connection_Open,
    connection_get_Errors,
    connection_get_DefaultDatabase,
    connection_put_DefaultDatabase,
    connection_get_IsolationLevel,
    connection_put_IsolationLevel,
    connection_get_Attributes,
    connection_put_Attributes,
    connection_get_CursorLocation,
    connection_put_CursorLocation,
    connection_get_Mode,
    connection_put_Mode,
    connection_get_Provider,
    connection_put_Provider,
    connection_get_State,
    connection_OpenSchema,
    connection_Cancel
};

static HRESULT WINAPI supporterror_QueryInterface( ISupportErrorInfo *iface, REFIID riid, void **obj )
{
    struct connection *connection = impl_from_ISupportErrorInfo( iface );
    return connection_QueryInterface( &connection->Connection_iface, riid, obj );
}

static ULONG WINAPI supporterror_AddRef( ISupportErrorInfo *iface )
{
    struct connection *connection = impl_from_ISupportErrorInfo( iface );
    return connection_AddRef( &connection->Connection_iface );
}

static ULONG WINAPI supporterror_Release( ISupportErrorInfo *iface )
{
    struct connection *connection = impl_from_ISupportErrorInfo( iface );
    return connection_Release( &connection->Connection_iface );
}

static HRESULT WINAPI supporterror_InterfaceSupportsErrorInfo( ISupportErrorInfo *iface, REFIID riid )
{
    struct connection *connection = impl_from_ISupportErrorInfo( iface );
    FIXME( "%p, %s\n", connection, debugstr_guid(riid) );
    return S_FALSE;
}

static const struct ISupportErrorInfoVtbl support_error_vtbl =
{
    supporterror_QueryInterface,
    supporterror_AddRef,
    supporterror_Release,
    supporterror_InterfaceSupportsErrorInfo
};

static HRESULT WINAPI connpointcontainer_QueryInterface( IConnectionPointContainer *iface,
        REFIID riid, void **obj )
{
    struct connection *connection = impl_from_IConnectionPointContainer( iface );
    return connection_QueryInterface( &connection->Connection_iface, riid, obj );
}

static ULONG WINAPI connpointcontainer_AddRef( IConnectionPointContainer *iface )
{
    struct connection *connection = impl_from_IConnectionPointContainer( iface );
    return connection_AddRef( &connection->Connection_iface );
}

static ULONG WINAPI connpointcontainer_Release( IConnectionPointContainer *iface )
{
    struct connection *connection = impl_from_IConnectionPointContainer( iface );
    return connection_Release( &connection->Connection_iface );
}

static HRESULT WINAPI connpointcontainer_EnumConnectionPoints( IConnectionPointContainer *iface,
        IEnumConnectionPoints **points )
{
    struct connection *connection = impl_from_IConnectionPointContainer( iface );
    FIXME( "%p, %p\n", connection, points );
    return E_NOTIMPL;
}

static HRESULT WINAPI connpointcontainer_FindConnectionPoint( IConnectionPointContainer *iface,
        REFIID riid, IConnectionPoint **point )
{
    struct connection *connection = impl_from_IConnectionPointContainer( iface );

    TRACE( "%p, %s %p\n", connection, debugstr_guid( riid ), point );

    if (!point) return E_POINTER;

    if (IsEqualIID( riid, connection->cp_connev.riid ))
    {
        *point = &connection->cp_connev.IConnectionPoint_iface;
        IConnectionPoint_AddRef( *point );
        return S_OK;
    }

    FIXME( "unsupported connection point %s\n", debugstr_guid( riid ) );
    return CONNECT_E_NOCONNECTION;
}

static const struct IConnectionPointContainerVtbl connpointcontainer_vtbl =
{
    connpointcontainer_QueryInterface,
    connpointcontainer_AddRef,
    connpointcontainer_Release,
    connpointcontainer_EnumConnectionPoints,
    connpointcontainer_FindConnectionPoint
};

static HRESULT WINAPI connpoint_QueryInterface( IConnectionPoint *iface, REFIID riid, void **obj )
{
    struct connection_point *connpoint = impl_from_IConnectionPoint( iface );

    if (IsEqualGUID( &IID_IUnknown, riid ) || IsEqualGUID( &IID_IConnectionPoint, riid ))
    {
        *obj = &connpoint->IConnectionPoint_iface;
    }
    else
    {
        FIXME( "interface %s not implemented\n", debugstr_guid( riid ) );
        return E_NOINTERFACE;
    }

    connection_AddRef( &connpoint->conn->Connection_iface );
    return S_OK;
}

static ULONG WINAPI connpoint_AddRef( IConnectionPoint *iface )
{
    struct connection_point *connpoint = impl_from_IConnectionPoint( iface );
    return IConnectionPointContainer_AddRef( &connpoint->conn->IConnectionPointContainer_iface );
}

static ULONG WINAPI connpoint_Release( IConnectionPoint *iface )
{
    struct connection_point *connpoint = impl_from_IConnectionPoint( iface );
    return IConnectionPointContainer_Release( &connpoint->conn->IConnectionPointContainer_iface );
}

static HRESULT WINAPI connpoint_GetConnectionInterface( IConnectionPoint *iface, IID *iid )
{
    struct connection_point *connpoint = impl_from_IConnectionPoint( iface );
#ifdef __LIBERNT__
    if (!iid) return E_POINTER;
    *iid = *connpoint->riid;
    return S_OK;
#else
    FIXME( "%p, %p\n", connpoint, iid );
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI connpoint_GetConnectionPointContainer( IConnectionPoint *iface,
        IConnectionPointContainer **container )
{
    struct connection_point *connpoint = impl_from_IConnectionPoint( iface );
#ifdef __LIBERNT__
    if (!container) return E_POINTER;
    *container = &connpoint->conn->IConnectionPointContainer_iface;
    IConnectionPointContainer_AddRef( *container );
    return S_OK;
#else
    FIXME( "%p, %p\n", connpoint, container );
    return E_NOTIMPL;
#endif
}

#ifdef __LIBERNT__
static HRESULT WINAPI connpoint_Advise( IConnectionPoint *iface, IUnknown *unk_sink, DWORD *cookie )
{
    struct connection_point *point = impl_from_IConnectionPoint( iface );
    struct connection_sink sink = {0};
    ULONG index;
    SIZE_T size;
    HRESULT hr;

    TRACE( "%p, %p, %p\n", iface, unk_sink, cookie );

    if (!unk_sink || !cookie) return E_FAIL;
    *cookie = 0;
    hr = IUnknown_QueryInterface( unk_sink, &IID_ConnectionEventsVt, (void **)&sink.iface );
    if (FAILED(hr))
    {
        hr = IUnknown_QueryInterface( unk_sink, &DIID_ConnectionEvents, (void **)&sink.iface );
        if (FAILED(hr)) return E_FAIL;
        sink.dispatch = TRUE;
    }

    for (index = 0; index < point->sinks_size; ++index)
        if (!point->sinks[index].iface) break;
    if (index == point->sinks_size)
    {
        struct connection_sink *sinks = NULL;

        size = point->sinks_size ? (SIZE_T)point->sinks_size * 2 : 1;
        if (size > point->sinks_size && size <= MAXDWORD && size <= SIZE_MAX / sizeof(*sinks))
            sinks = realloc( point->sinks, size * sizeof(*sinks) );
        if (!sinks)
        {
            IUnknown_Release( sink.iface );
            return E_OUTOFMEMORY;
        }
        memset( sinks + index, 0, (size - index) * sizeof(*sinks) );
        point->sinks = sinks;
        point->sinks_size = size;
    }
    point->sinks[index] = sink;
    *cookie = index + 1;
    return S_OK;
}

static HRESULT WINAPI connpoint_Unadvise( IConnectionPoint *iface, DWORD cookie )
{
    struct connection_point *point = impl_from_IConnectionPoint( iface );
    IUnknown *sink;

    TRACE( "%p, %lu\n", iface, cookie );
    if (!cookie || cookie > point->sinks_size) return E_FAIL;
    sink = point->sinks[cookie - 1].iface;
    if (!sink) return E_FAIL;

    point->sinks[cookie - 1].iface = NULL;
    IUnknown_Release( sink );
    return S_OK;
}
#else
static HRESULT WINAPI connpoint_Advise( IConnectionPoint *iface, IUnknown *unk_sink,
        DWORD *cookie )
{
    struct connection_point *connpoint = impl_from_IConnectionPoint( iface );
    IUnknown *sink, **tmp;
    ULONG new_size;
    HRESULT hr;
    DWORD i;

    TRACE( "%p, %p, %p\n", iface, unk_sink, cookie );

    if (!unk_sink || !cookie) return E_FAIL;

    if (FAILED(hr = IUnknown_QueryInterface( unk_sink, &IID_ConnectionEventsVt, (void**)&sink )))
    {
        *cookie = 0;
        return E_FAIL;
    }

    if (connpoint->sinks)
    {
        for (i = 0; i < connpoint->sinks_size; ++i)
        {
            if (!connpoint->sinks[i])
                break;
        }

        if (i == connpoint->sinks_size)
        {
            new_size = connpoint->sinks_size * 2;
            if (!(tmp = realloc( connpoint->sinks, new_size * sizeof(*connpoint->sinks) )))
                return E_OUTOFMEMORY;
            memset( tmp + connpoint->sinks_size, 0, (new_size - connpoint->sinks_size) * sizeof(*connpoint->sinks) );
            connpoint->sinks = tmp;
            connpoint->sinks_size = new_size;
        }
    }
    else
    {
        if (!(connpoint->sinks = calloc( 1, sizeof(*connpoint->sinks) ))) return E_OUTOFMEMORY;
        connpoint->sinks_size = 1;
        i = 0;
    }

    connpoint->sinks[i] = sink;
    *cookie = i + 1;
    return S_OK;
}

static HRESULT WINAPI connpoint_Unadvise( IConnectionPoint *iface, DWORD cookie )
{
    struct connection_point *connpoint = impl_from_IConnectionPoint( iface );
    TRACE( "%p, %lu\n", connpoint, cookie );

    if (!cookie || cookie > connpoint->sinks_size || !connpoint->sinks || !connpoint->sinks[cookie - 1])
        return E_FAIL;

    IUnknown_Release( connpoint->sinks[cookie - 1] );
    connpoint->sinks[cookie - 1] = NULL;
    return S_OK;
}
#endif

static HRESULT WINAPI connpoint_EnumConnections( IConnectionPoint *iface,
        IEnumConnections **points )
{
    struct connection_point *connpoint = impl_from_IConnectionPoint( iface );
    FIXME( "%p, %p\n", connpoint, points );
    return E_NOTIMPL;
}

static const IConnectionPointVtbl connpoint_vtbl =
{
    connpoint_QueryInterface,
    connpoint_AddRef,
    connpoint_Release,
    connpoint_GetConnectionInterface,
    connpoint_GetConnectionPointContainer,
    connpoint_Advise,
    connpoint_Unadvise,
    connpoint_EnumConnections
};

static HRESULT WINAPI adoconstruct_QueryInterface(ADOConnectionConstruction15 *iface, REFIID riid, void **obj)
{
    struct connection *connection = impl_from_ADOConnectionConstruction15( iface );
    return _Connection_QueryInterface( &connection->Connection_iface, riid, obj );
}

static ULONG WINAPI adoconstruct_AddRef(ADOConnectionConstruction15 *iface)
{
    struct connection *connection = impl_from_ADOConnectionConstruction15( iface );
    return _Connection_AddRef( &connection->Connection_iface );
}

static ULONG WINAPI adoconstruct_Release(ADOConnectionConstruction15 *iface)
{
    struct connection *connection = impl_from_ADOConnectionConstruction15( iface );
    return _Connection_Release( &connection->Connection_iface );
}

static HRESULT WINAPI adoconstruct_get_DSO(ADOConnectionConstruction15 *iface, IUnknown **dso)
{
    struct connection *connection = impl_from_ADOConnectionConstruction15( iface );
    TRACE("%p, %p\n", connection, dso);

    *dso = NULL;
    if (connection->dso)
        IDBInitialize_QueryInterface( connection->dso, &IID_IUnknown, (void**)dso );

    return S_OK;
}

static HRESULT WINAPI adoconstruct_get_Session(ADOConnectionConstruction15 *iface, IUnknown **session)
{
    struct connection *connection = impl_from_ADOConnectionConstruction15( iface );
    TRACE("%p, %p\n", connection, session);

    *session = connection->session;
    if (*session)
        IUnknown_AddRef(*session);
    return S_OK;
}

static HRESULT WINAPI adoconstruct_WrapDSOandSession(ADOConnectionConstruction15 *iface, IUnknown *dso,
        IUnknown *session)
{
    struct connection *connection = impl_from_ADOConnectionConstruction15( iface );
    IDBInitialize *dbinit;
    IDBProperties *props;
    DBPROPSET propset;
    BOOL err = FALSE;
    DBPROP prop[2];
    HRESULT hr;

    TRACE("%p, %p, %p\n", connection, dso, session);

    if (dso)
    {
        if (connection->dso) return E_ACCESSDENIED;

        hr = IUnknown_QueryInterface( dso, &IID_IDBProperties, (void **)&props );
        if (FAILED(hr)) return hr;
        propset.guidPropertySet = DBPROPSET_DBINIT;
        propset.cProperties = ARRAY_SIZE(prop);
        propset.rgProperties = prop;
        memset(prop, 0, sizeof(prop));
        prop[0].dwPropertyID = DBPROP_INIT_TIMEOUT;
        prop[0].dwOptions = DBPROPOPTIONS_OPTIONAL;
        V_VT(&prop[0].vValue) = VT_I4;
        V_I4(&prop[0].vValue) = connection->conn_timeout;
        prop[1].dwPropertyID = DBPROP_INIT_OLEDBSERVICES;
        prop[1].dwOptions = DBPROPOPTIONS_REQUIRED;
        V_VT(&prop[1].vValue) = VT_I4;
        V_I4(&prop[1].vValue) = DBPROPVAL_OS_ENABLEALL;
        if (connection->location != adUseClient)
            V_I4(&prop[1].vValue) &= ~DBPROPVAL_OS_CLIENTCURSOR;
        hr = IDBProperties_SetProperties( props, 1, &propset );
        if (hr == DB_E_ERRORSOCCURRED || hr == DB_S_ERRORSOCCURRED)
        {
            DBPROPIDSET propidset;
            DBPROPSET *propset;
            DBPROPID id[1];
            ULONG count;

            err = TRUE;

            propidset.rgPropertyIDs = id;
            propidset.cPropertyIDs = ARRAY_SIZE(id);
            propidset.guidPropertySet = DBPROPSET_DBINIT;
            id[0] = DBPROP_INIT_TIMEOUT;
            hr = IDBProperties_GetProperties( props, 1, &propidset, &count, &propset );
            if (SUCCEEDED(hr))
            {
                connection->conn_timeout = V_I4( &propset[0].rgProperties[0].vValue );
                CoTaskMemFree( propset[0].rgProperties );
                CoTaskMemFree( propset );
            }
        }
        else if (FAILED(hr))
        {
            IDBProperties_Release( props );
            return hr;
        }
        IDBProperties_Release( props );

        hr = IUnknown_QueryInterface( dso, &IID_IDBInitialize, (void **)&dbinit );
        if (FAILED(hr)) return hr;

        connection->dso = dbinit;
    }

    if (session)
    {
        if (connection->session)
            IUnknown_Release(connection->session);
        connection->session = session;
        IUnknown_AddRef( session );
    }

    connection->state = adStateOpen;
    return err ? DB_S_ERRORSOCCURRED : S_OK;
}

struct ADOConnectionConstruction15Vtbl ado_construct_vtbl =
{
    adoconstruct_QueryInterface,
    adoconstruct_AddRef,
    adoconstruct_Release,
    adoconstruct_get_DSO,
    adoconstruct_get_Session,
    adoconstruct_WrapDSOandSession
};

HRESULT Connection_create( void **obj )
{
    struct connection *connection;

    if (!(connection = calloc( 1, sizeof(*connection) ))) return E_OUTOFMEMORY;
    connection->Connection_iface.lpVtbl = &connection_vtbl;
    connection->ISupportErrorInfo_iface.lpVtbl = &support_error_vtbl;
    connection->IConnectionPointContainer_iface.lpVtbl = &connpointcontainer_vtbl;
    connection->ADOConnectionConstruction15_iface.lpVtbl = &ado_construct_vtbl;
    connection->refs = 1;
    connection->state = adStateClosed;
    connection->timeout = 30;
    connection->conn_timeout = 15;
    connection->datasource = NULL;
    if (!(connection->provider = wcsdup( L"MSDASQL" )))
    {
        free( connection );
        return E_OUTOFMEMORY;
    }
    connection->mode = adModeUnknown;
    connection->location = adUseServer;
#ifdef __LIBERNT__
    connection->isolation = adXactReadCommitted;
    list_init(&connection->commands);
#endif
    connection->session = NULL;
    connection->dso = NULL;

    connection->cp_connev.conn = connection;
    connection->cp_connev.riid = &DIID_ConnectionEvents;
    connection->cp_connev.IConnectionPoint_iface.lpVtbl = &connpoint_vtbl;
    connection->cp_connev.sinks = NULL;
    connection->cp_connev.sinks_size = 0;

    *obj = &connection->Connection_iface;
    TRACE( "returning iface %p\n", *obj );
    return S_OK;
}

#ifdef __LIBERNT__
void connection_add_command( _Connection *iface, struct list *entry )
{
    if (iface->lpVtbl == &connection_vtbl)
        list_add_tail(&impl_from_Connection(iface)->commands, entry);
}
#endif
