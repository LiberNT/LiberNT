/*
 * Copyright 2019 Alistair Leslie-Hughes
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
#include "objbase.h"
#include "msdasc.h"
#include "msado15_backcompat.h"

#include "wine/debug.h"
#include "wine/list.h"

#include "msado15_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(msado15);

struct param_item
{
    struct list entry;

    IDispatch *param;
};

struct command
{
    _Command         Command_iface;
    ADOCommandConstruction ADOCommandConstruction_iface;
    Parameters       Parameters_iface;
    LONG             ref;
    CommandTypeEnum  type;
    LONG             timeout;
    VARIANT_BOOL     prepared;
    VARIANT_BOOL     named_parameters;
    BSTR             text;
#ifdef __LIBERNT__
    BSTR             dialect;
    GUID             dialect_id;
    BSTR             name;
    IUnknown        *stream;
    ICommand        *provider_command;
    BOOL             provider_text_current;
    struct list     connection_entry;
#endif
    _Connection     *connection;

    struct list parameters;
};

struct parameter
{
    _Parameter Parameter_iface;
    LONG ref;

    BSTR name;
    DataTypeEnum datatype;
    ParameterDirectionEnum direction;
    ADO_LONGPTR size;
    VARIANT value;
};

static inline struct parameter *impl_from_Parameter( _Parameter *iface )
{
    return CONTAINING_RECORD( iface, struct parameter, Parameter_iface );
}

static inline struct command *impl_from_Command( _Command *iface )
{
    return CONTAINING_RECORD( iface, struct command, Command_iface );
}

static inline struct command *impl_from_ADOCommandConstruction( ADOCommandConstruction *iface )
{
    return CONTAINING_RECORD( iface, struct command, ADOCommandConstruction_iface );
}

static inline struct command *impl_from_Parameters( Parameters *iface )
{
    return CONTAINING_RECORD( iface, struct command, Parameters_iface );
}

static HRESULT WINAPI parameters_QueryInterface(Parameters *iface, REFIID riid, void **obj)
{
    TRACE( "%p, %s, %p\n", iface, debugstr_guid(riid), obj );

    *obj = NULL;

    if (IsEqualIID(riid, &IID_IUnknown)    ||
        IsEqualIID(riid, &IID_IDispatch)   ||
        IsEqualIID(riid, &IID__Collection) ||
        IsEqualIID(riid, &IID__DynaCollection)  ||
        IsEqualIID(riid, &IID_Parameters))
    {
        *obj = iface;
    }
    else
    {
        FIXME( "interface %s not implemented\n", debugstr_guid(riid) );
        return E_NOINTERFACE;
    }

    Parameters_AddRef( iface );
    return S_OK;
}

static ULONG WINAPI parameters_AddRef(Parameters *iface)
{
    struct command *command = impl_from_Parameters( iface );
    return _Command_AddRef(&command->Command_iface);
}

static ULONG WINAPI parameters_Release(Parameters *iface)
{
    struct command *command = impl_from_Parameters( iface );
    return _Command_Release(&command->Command_iface);
}

static HRESULT WINAPI parameters_GetTypeInfoCount(Parameters *iface, UINT *count)
{
    struct command *command = impl_from_Parameters( iface );
    TRACE( "%p, %p\n", command, count );
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI parameters_GetTypeInfo(Parameters *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    struct command *command = impl_from_Parameters( iface );
    TRACE( "%p, %u, %lu, %p\n", command, index, lcid, info );
    return get_typeinfo(Parameters_tid, info);
}

static HRESULT WINAPI parameters_GetIDsOfNames(Parameters *iface, REFIID riid, LPOLESTR *names, UINT count,
                                                LCID lcid, DISPID *dispid)
{
    struct command *command = impl_from_Parameters( iface );
    HRESULT hr;
    ITypeInfo *typeinfo;

    TRACE( "%p, %s, %p, %u, %lu, %p\n", command, debugstr_guid(riid), names, count, lcid, dispid );

    hr = get_typeinfo(Parameters_tid, &typeinfo);
    if(SUCCEEDED(hr))
    {
        hr = ITypeInfo_GetIDsOfNames(typeinfo, names, count, dispid);
        ITypeInfo_Release(typeinfo);
    }

    return hr;
}

static HRESULT WINAPI parameters_Invoke(Parameters *iface, DISPID member, REFIID riid, LCID lcid, WORD flags,
    DISPPARAMS *params, VARIANT *result, EXCEPINFO *excep_info, UINT *arg_err)
{
    struct command *command = impl_from_Parameters( iface );
    HRESULT hr;
    ITypeInfo *typeinfo;

    TRACE( "%p, %ld, %s, %ld, %d, %p, %p, %p, %p\n", command, member, debugstr_guid(riid), lcid, flags, params,
           result, excep_info, arg_err );

    hr = get_typeinfo(Parameters_tid, &typeinfo);
    if(SUCCEEDED(hr))
    {
        hr = ITypeInfo_Invoke(typeinfo, &command->Parameters_iface, member, flags, params,
                               result, excep_info, arg_err);
        ITypeInfo_Release(typeinfo);
    }

    return hr;
}

static HRESULT WINAPI parameters_get_Count(Parameters *iface, LONG *count)
{
    struct command *command = impl_from_Parameters( iface );
    TRACE( "%p, %p\n", iface, count);
    *count = list_count(&command->parameters);
    return S_OK;
}

static HRESULT WINAPI parameters__NewEnum(Parameters *iface, IUnknown **object)
{
    FIXME( "%p, %p\n", iface, object);
    return E_NOTIMPL;
}

static HRESULT WINAPI parameters_Refresh(Parameters *iface)
{
    FIXME( "%p\n", iface);
    return E_NOTIMPL;
}

static HRESULT WINAPI parameters_Append(Parameters *iface, IDispatch *object)
{
    struct command *command = impl_from_Parameters( iface );
    struct param_item *param;

    TRACE( "%p, %p\n", iface, object);

    if (!(param = calloc(1, sizeof(*param))))
        return E_OUTOFMEMORY;
    param->param = object;
    IDispatch_AddRef(object);

    list_add_tail(&command->parameters, &param->entry);
    return S_OK;
}

static HRESULT WINAPI parameters_Delete(Parameters *iface, VARIANT index)
{
    struct command *command = impl_from_Parameters( iface );
    struct param_item *para;
    int cnt = 0;

    TRACE( "%p, %s\n", iface, debugstr_variant(&index));

    if (V_VT(&index) != VT_I4)
    {
        FIXME("Unsupported index type %d\n", V_VT(&index));
        return E_NOTIMPL;
    }

    LIST_FOR_EACH_ENTRY(para, &command->parameters, struct param_item, entry)
    {
        if(cnt == V_I4(&index))
        {
            list_remove(&para->entry);
            if (para->param)
                IDispatch_Release(para->param);
            free(para);
            return S_OK;
        }
        cnt++;
    }

    return MAKE_ADO_HRESULT(adErrItemNotFound);
}

static HRESULT WINAPI parameters_get_Item(Parameters *iface, VARIANT index, _Parameter **object)
{
    FIXME( "%p, %s, %p\n", iface, debugstr_variant(&index), object);
    return E_NOTIMPL;
}

static const struct ParametersVtbl parameters_vtbl =
{
    parameters_QueryInterface,
    parameters_AddRef,
    parameters_Release,
    parameters_GetTypeInfoCount,
    parameters_GetTypeInfo,
    parameters_GetIDsOfNames,
    parameters_Invoke,
    parameters_get_Count,
    parameters__NewEnum,
    parameters_Refresh,
    parameters_Append,
    parameters_Delete,
    parameters_get_Item
};

static HRESULT WINAPI command_QueryInterface( _Command *iface, REFIID riid, void **obj )
{
    struct command *command = impl_from_Command( iface );
    TRACE( "%p, %s, %p\n", iface, debugstr_guid(riid), obj );

    *obj = NULL;

    if (IsEqualIID(riid, &IID_IUnknown)   ||
        IsEqualIID(riid, &IID_IDispatch)  ||
        IsEqualIID(riid, &IID__ADO)       ||
        IsEqualIID(riid, &IID_Command15)  ||
        IsEqualIID(riid, &IID_Command25)  ||
        IsEqualIID(riid, &IID__Command))
    {
        *obj = iface;
    }
    else if (IsEqualIID(riid, &IID_ADOCommandConstruction))
    {
        *obj = &command->ADOCommandConstruction_iface;
    }
    else
    {
        FIXME( "interface %s not implemented\n", debugstr_guid(riid) );
        return E_NOINTERFACE;
    }

    _Command_AddRef( iface );
    return S_OK;
}

static ULONG WINAPI command_AddRef( _Command *iface )
{
    struct command *command = impl_from_Command( iface );
    return InterlockedIncrement( &command->ref );
}

#ifdef __LIBERNT__
static void command_bind_provider( struct command *command, _Connection *connection, ICommand *provider )
{
    _Connection *previous_connection = command->connection;
    ICommand *previous_provider = command->provider_command;

    list_remove(&command->connection_entry);
    list_init(&command->connection_entry);
    command->connection = connection;
    command->provider_command = provider;
    command->provider_text_current = FALSE;
    if (connection) connection_add_command(connection, &command->connection_entry);
    if (previous_provider) ICommand_Release(previous_provider);
    if (previous_connection) _Connection_Release(previous_connection);
}

void command_disconnect( struct list *entry )
{
    struct command *command = LIST_ENTRY(entry, struct command, connection_entry);
    command_bind_provider(command, NULL, NULL);
}
#endif

static ULONG WINAPI command_Release( _Command *iface )
{
    struct command *command = impl_from_Command( iface );
    LONG ref = InterlockedDecrement( &command->ref );
    if (!ref)
    {
        struct param_item *para, *para2;
        TRACE( "destroying %p\n", command );

        LIST_FOR_EACH_ENTRY_SAFE(para, para2, &command->parameters, struct param_item, entry)
        {
            list_remove(&para->entry);
            if (para->param)
                IDispatch_Release(para->param);
            free(para);
        }

#ifdef __LIBERNT__
        command_bind_provider(command, NULL, NULL);
        SysFreeString(command->dialect);
        SysFreeString(command->name);
        if (command->stream) IUnknown_Release(command->stream);
        SysFreeString(command->text);
#else
        if (command->connection) _Connection_Release(command->connection);
        free( command->text );
#endif
        free( command );
    }
    return ref;
}

static HRESULT WINAPI command_GetTypeInfoCount( _Command *iface, UINT *count )
{
    struct command *command = impl_from_Command( iface );
    TRACE( "%p, %p\n", command, count );
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI command_GetTypeInfo( _Command *iface, UINT index, LCID lcid, ITypeInfo **info )
{
    struct command *command = impl_from_Command( iface );
    TRACE( "%p, %u, %lu, %p\n", command, index, lcid, info );
    return get_typeinfo(Command_tid, info);
}

static HRESULT WINAPI command_GetIDsOfNames( _Command *iface, REFIID riid, LPOLESTR *names, UINT count,
                                             LCID lcid, DISPID *dispid )
{
    struct command *command = impl_from_Command( iface );
    HRESULT hr;
    ITypeInfo *typeinfo;

    TRACE( "%p, %s, %p, %u, %lu, %p\n", command, debugstr_guid(riid), names, count, lcid, dispid );

    hr = get_typeinfo(Command_tid, &typeinfo);
    if(SUCCEEDED(hr))
    {
        hr = ITypeInfo_GetIDsOfNames(typeinfo, names, count, dispid);
        ITypeInfo_Release(typeinfo);
    }

    return hr;
}

static HRESULT WINAPI command_Invoke( _Command *iface, DISPID member, REFIID riid, LCID lcid, WORD flags,
                                      DISPPARAMS *params, VARIANT *result, EXCEPINFO *excep_info, UINT *arg_err )
{
    struct command *command = impl_from_Command( iface );
    HRESULT hr;
    ITypeInfo *typeinfo;

    TRACE( "%p, %ld, %s, %ld, %d, %p, %p, %p, %p\n", command, member, debugstr_guid(riid), lcid, flags, params,
           result, excep_info, arg_err );

    hr = get_typeinfo(Command_tid, &typeinfo);
    if(SUCCEEDED(hr))
    {
        hr = ITypeInfo_Invoke(typeinfo, &command->Command_iface, member, flags, params,
                               result, excep_info, arg_err);
        ITypeInfo_Release(typeinfo);
    }

    return hr;
}

static HRESULT WINAPI command_get_Properties( _Command *iface, Properties **props )
{
    FIXME( "%p, %p\n", iface, props );
    return E_NOTIMPL;
}

static HRESULT WINAPI command_get_ActiveConnection( _Command *iface, _Connection **connection )
{
    struct command *command = impl_from_Command( iface );
    TRACE( "%p, %p\n", iface, connection );

    *connection = command->connection;
    if (command->connection) _Connection_AddRef(command->connection);
    return S_OK;
}

#ifdef __LIBERNT__
static void command_forward_timeout( ICommand *provider, LONG timeout )
{
    ICommandProperties *properties;
    DBPROP property = {0};
    DBPROPSET set = {&property, 1, DBPROPSET_ROWSET};

    ICommand_AddRef(provider);
    if (SUCCEEDED(ICommand_QueryInterface(provider, &IID_ICommandProperties, (void **)&properties)))
    {
        property.dwPropertyID = DBPROP_COMMANDTIMEOUT;
        property.dwOptions = DBPROPOPTIONS_OPTIONAL;
        property.colid = DB_NULLID;
        V_VT(&property.vValue) = VT_I4;
        V_I4(&property.vValue) = timeout;
        ICommandProperties_SetProperties(properties, 1, &set);
        ICommandProperties_Release(properties);
    }
    ICommand_Release(provider);
}

static HRESULT command_create_provider( _Connection *connection, ICommand **provider )
{
    ADOConnectionConstruction15 *construct;
    IDBCreateCommand *factory;
    IUnknown *session, *provider_command = NULL;
    HRESULT hr;

    hr = _Connection_QueryInterface( connection, &IID_ADOConnectionConstruction15, (void **)&construct );
    if (FAILED(hr)) return MAKE_ADO_HRESULT( adErrFeatureNotAvailable );

    hr = ADOConnectionConstruction15_get_Session( construct, &session );
    ADOConnectionConstruction15_Release( construct );
    if (FAILED(hr)) return hr;
    if (!session) return MAKE_ADO_HRESULT( adErrFeatureNotAvailable );

    hr = IUnknown_QueryInterface( session, &IID_IDBCreateCommand, (void **)&factory );
    IUnknown_Release( session );
    if (FAILED(hr)) return MAKE_ADO_HRESULT( adErrFeatureNotAvailable );

    hr = IDBCreateCommand_CreateCommand( factory, NULL, &IID_ICommand, &provider_command );
    IDBCreateCommand_Release( factory );
    if (FAILED(hr))
    {
        if (provider_command) IUnknown_Release(provider_command);
        return hr;
    }
    if (!provider_command) return E_UNEXPECTED;
    *provider = (ICommand *)provider_command;
    return hr;
}
#endif

static HRESULT WINAPI command_putref_ActiveConnection( _Command *iface, _Connection *connection )
{
    struct command *command = impl_from_Command( iface );
#ifdef __LIBERNT__
    ICommand *provider = NULL;
    HRESULT hr = S_OK;
#endif

    TRACE( "%p, %p\n", iface, connection );

#ifdef __LIBERNT__
    if (connection)
    {
        LONG state;

        hr = _Connection_get_State(connection, &state);
        if (FAILED(hr)) return hr;
        if (!(state & adStateOpen)) return MAKE_ADO_HRESULT(adErrInvalidConnection);
        hr = command_create_provider( connection, &provider );
        if (FAILED(hr)) connection = NULL;
        else
        {
            HRESULT state_hr;

            command_forward_timeout(provider, command->timeout);
            state_hr = _Connection_get_State(connection, &state);
            if (FAILED(state_hr) || !(state & adStateOpen))
            {
                ICommand_Release(provider);
                return FAILED(state_hr) ? state_hr : MAKE_ADO_HRESULT(adErrInvalidConnection);
            }
            _Connection_AddRef(connection);
        }
    }
    command_bind_provider(command, connection, provider);
    return hr;
#else
    if (command->connection) _Connection_Release(command->connection);
    command->connection = connection;
    if (command->connection) _Connection_AddRef(command->connection);
    return S_OK;
#endif
}

static HRESULT WINAPI command_put_ActiveConnection( _Command *iface, VARIANT connection )
{
#ifdef __LIBERNT__
    _Connection *object;
    HRESULT hr;

    TRACE("%p, %s\n", iface, debugstr_variant(&connection));
    switch (V_VT(&connection))
    {
    case VT_BSTR:
        if (!SysStringLen(V_BSTR(&connection))) return E_FAIL;
        hr = Connection_create((void **)&object);
        if (FAILED(hr)) return hr;
        hr = _Connection_Open(object, V_BSTR(&connection), NULL, NULL, adConnectUnspecified);
        if (hr == REGDB_E_CLASSNOTREG || hr == CO_E_CLASSSTRING)
            hr = MAKE_ADO_HRESULT(adErrProviderNotFound);
        break;
    case VT_DISPATCH:
    case VT_UNKNOWN:
        if (!V_UNKNOWN(&connection)) return command_putref_ActiveConnection(iface, NULL);
        hr = IUnknown_QueryInterface(V_UNKNOWN(&connection), &IID__Connection, (void **)&object);
        if (hr == E_NOINTERFACE) return MAKE_ADO_HRESULT(adErrInvalidArgument);
        if (FAILED(hr)) return hr;
        break;
    default:
        return MAKE_ADO_HRESULT(adErrInvalidArgument);
    }

    if (SUCCEEDED(hr)) hr = command_putref_ActiveConnection(iface, object);
    _Connection_Release(object);
    return hr;
#else
    FIXME( "%p, %s\n", iface, debugstr_variant(&connection) );
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI command_get_CommandText( _Command *iface, BSTR *text )
{
    struct command *command = impl_from_Command( iface );
    BSTR cmd_text = NULL;

    TRACE( "%p, %p\n", command, text );

#ifdef __LIBERNT__
    if (command->text)
    {
        cmd_text = SysAllocStringLen(command->text, SysStringLen(command->text));
        if (!cmd_text) return E_OUTOFMEMORY;
    }
#else
    if (command->text && !(cmd_text = SysAllocString( command->text ))) return E_OUTOFMEMORY;
#endif
    *text = cmd_text;
    return S_OK;
}

static HRESULT WINAPI command_put_CommandText( _Command *iface, BSTR text )
{
    struct command *command = impl_from_Command( iface );
#ifdef __LIBERNT__
    BSTR source = NULL;
#else
    WCHAR *source = NULL;
#endif

    TRACE( "%p, %s\n", command, debugstr_w( text ) );

#ifdef __LIBERNT__
    if (text)
    {
        source = SysAllocStringLen(text, SysStringLen(text));
        if (!source) return E_OUTOFMEMORY;
    }
    SysFreeString(command->text);
    command->text = source;
    command->provider_text_current = FALSE;
    if (command->stream)
    {
        IUnknown *stream = command->stream;
        command->stream = NULL;
        IUnknown_Release(stream);
    }
#else
    if (text && !(source = wcsdup( text ))) return E_OUTOFMEMORY;
    free( command->text );
    command->text = source;
#endif
    return S_OK;
}

static HRESULT WINAPI command_get_CommandTimeout( _Command *iface, LONG *timeout )
{
    struct command *command = impl_from_Command( iface );
    TRACE( "%p, %p\n", iface, timeout );

    *timeout = command->timeout;
    return S_OK;
}

static HRESULT WINAPI command_put_CommandTimeout( _Command *iface, LONG timeout )
{
    struct command *command = impl_from_Command( iface );
    TRACE( "%p, %ld\n", iface, timeout );

    if (timeout < 0) return MAKE_ADO_HRESULT( adErrInvalidArgument );
    command->timeout = timeout;
#ifdef __LIBERNT__
    if (command->provider_command) command_forward_timeout(command->provider_command, timeout);
#endif
    return S_OK;
}

static HRESULT WINAPI command_get_Prepared( _Command *iface, VARIANT_BOOL *prepared )
{
    struct command *command = impl_from_Command( iface );
    TRACE( "%p, %p\n", iface, prepared );

    *prepared = command->prepared;
    return S_OK;
}

static HRESULT WINAPI command_put_Prepared( _Command *iface, VARIANT_BOOL prepared )
{
    struct command *command = impl_from_Command( iface );
    TRACE( "%p, %d\n", iface, prepared );

    command->prepared = prepared ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

#ifdef __LIBERNT__
static BOOL is_valid_command_type(CommandTypeEnum type)
{
    switch (type)
    {
    case adCmdUnknown:
    case adCmdText:
    case adCmdTable:
    case adCmdStoredProc:
        return TRUE;
    default:
        return FALSE;
    }
}

static HRESULT command_update_provider_text( struct command *command, ICommand *provider )
{
    GUID dialect = command->dialect_id;
    ICommandText *command_text;
    BSTR text = NULL;
    HRESULT hr;

    if (command->provider_text_current) return S_OK;
    if (SysStringLen(command->text))
    {
        text = SysAllocStringLen(command->text, SysStringLen(command->text));
        if (!text) return E_OUTOFMEMORY;
    }

    command->provider_text_current = TRUE;
    hr = ICommand_QueryInterface(provider, &IID_ICommandText, (void **)&command_text);
    if (SUCCEEDED(hr))
    {
        hr = ICommandText_SetCommandText(command_text, &dialect, text);
        ICommandText_Release(command_text);
    }
    SysFreeString(text);
    if (FAILED(hr) && command->provider_command == provider) command->provider_text_current = FALSE;
    return hr;
}

static HRESULT command_execute_without_records( struct command *command, VARIANT *affected )
{
    static const IID null_iid;
    ICommand *provider = command->provider_command;
    IUnknown *rowset = NULL;
    DBROWCOUNT rows = -1;
    HRESULT hr;

    if (!provider) return MAKE_ADO_HRESULT(adErrInvalidConnection);
    ICommand_AddRef(provider);
    hr = command_update_provider_text(command, provider);
    if (SUCCEEDED(hr))
    {
        if (command->provider_command == provider)
            hr = ICommand_Execute(provider, NULL, &null_iid, NULL, &rows, &rowset);
        else
            hr = MAKE_ADO_HRESULT(adErrInvalidConnection);
    }
    if (rowset) IUnknown_Release(rowset);
    ICommand_Release(provider);
    if (FAILED(hr)) return hr;
    if (affected)
    {
        V_VT(affected) = VT_I4;
        V_I4(affected) = (LONG)rows;
    }
    return S_OK;
}
#endif

static HRESULT WINAPI command_Execute( _Command *iface, VARIANT *affected, VARIANT *parameters,
                                       LONG options, _Recordset **recordset )
{
#ifdef __LIBERNT__
    const LONG command_mask = adCmdText | adCmdTable | adCmdStoredProc | adCmdUnknown;
    const LONG mode_mask = adExecuteNoRecords | adExecuteStream | adExecuteRecord;
    const LONG async_mask = adAsyncExecute | adAsyncFetch | adAsyncFetchNonBlocking;
    const LONG option_mask = command_mask | mode_mask | async_mask;
    struct command *command = impl_from_Command(iface);
    LONG state;
    HRESULT hr;

    if (recordset) *recordset = NULL;
    if (options != adOptionUnspecified)
    {
        LONG type = options & command_mask;
        LONG mode = options & mode_mask;

        if ((options & ~option_mask) || (type && !is_valid_command_type(type)) ||
            (mode && mode != adExecuteNoRecords && mode != adExecuteStream && mode != adExecuteRecord))
            return MAKE_ADO_HRESULT(adErrInvalidArgument);
        if (mode == adExecuteStream) return MAKE_ADO_HRESULT(adErrFeatureNotAvailable);
    }

    if (!command->connection) return MAKE_ADO_HRESULT(adErrInvalidConnection);
    hr = _Connection_get_State(command->connection, &state);
    if (FAILED(hr)) return hr;
    if (!(state & adStateOpen)) return MAKE_ADO_HRESULT(adErrInvalidConnection);
    if (options != adOptionUnspecified && (options & mode_mask) == adExecuteNoRecords && !(options & async_mask) &&
            !command->stream && !command->prepared && list_empty(&command->parameters) &&
            (!parameters || V_VT(parameters) == VT_EMPTY ||
             (V_VT(parameters) == VT_ERROR && V_ERROR(parameters) == DISP_E_PARAMNOTFOUND)))
    {
        LONG type = options & command_mask;

        if (!type) type = command->type;
        if (type == adCmdText || type == adCmdUnknown) return command_execute_without_records(command, affected);
    }
#endif
    FIXME( "%p, %p, %p, %ld, %p\n", iface, affected, parameters, options, recordset );
    return E_NOTIMPL;
}

static HRESULT WINAPI parameter_QueryInterface(_Parameter *iface, REFIID riid, void **obj)
{
    TRACE( "%p, %s, %p\n", iface, debugstr_guid(riid), obj );

    *obj = NULL;

    if (IsEqualIID(riid, &IID_IUnknown)   ||
        IsEqualIID(riid, &IID_IDispatch)  ||
        IsEqualIID(riid, &IID__Parameter))
    {
        *obj = iface;
    }
    else
    {
        FIXME( "interface %s not implemented\n", debugstr_guid(riid) );
        return E_NOINTERFACE;
    }

    _Parameter_AddRef( iface );
    return S_OK;
}

static ULONG WINAPI parameter_AddRef(_Parameter *iface)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    return InterlockedIncrement( &parameter->ref );
}

static ULONG WINAPI parameter_Release(_Parameter *iface)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    LONG ref = InterlockedDecrement( &parameter->ref );
    if (!ref)
    {
        SysFreeString(parameter->name);
        VariantClear(&parameter->value);

        free( parameter );
    }

    return ref;
}

static HRESULT WINAPI parameter_GetTypeInfoCount(_Parameter *iface, UINT *count)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE( "%p, %p\n", parameter, count );
    *count = 1;
    return S_OK;
}

static HRESULT WINAPI parameter_GetTypeInfo(_Parameter *iface, UINT index, LCID lcid, ITypeInfo **info)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE( "%p, %u, %lu, %p\n", parameter, index, lcid, info );
    return get_typeinfo(Parameter_tid, info);
}

static HRESULT WINAPI parameter_GetIDsOfNames(_Parameter *iface, REFIID riid, LPOLESTR *names, UINT count,
                                                LCID lcid, DISPID *dispid)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    HRESULT hr;
    ITypeInfo *typeinfo;

    TRACE( "%p, %s, %p, %u, %lu, %p\n", parameter, debugstr_guid(riid), names, count, lcid, dispid );

    hr = get_typeinfo(Parameter_tid, &typeinfo);
    if(SUCCEEDED(hr))
    {
        hr = ITypeInfo_GetIDsOfNames(typeinfo, names, count, dispid);
        ITypeInfo_Release(typeinfo);
    }

    return hr;
}

static HRESULT WINAPI parameter_Invoke(_Parameter *iface, DISPID member, REFIID riid, LCID lcid, WORD flags,
                                        DISPPARAMS *params, VARIANT *result, EXCEPINFO *excep_info, UINT *arg_err)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    HRESULT hr;
    ITypeInfo *typeinfo;

    TRACE( "%p, %ld, %s, %ld, %d, %p, %p, %p, %p\n", parameter, member, debugstr_guid(riid), lcid, flags, params,
           result, excep_info, arg_err );

    hr = get_typeinfo(Parameter_tid, &typeinfo);
    if(SUCCEEDED(hr))
    {
        hr = ITypeInfo_Invoke(typeinfo, &parameter->Parameter_iface, member, flags, params,
                               result, excep_info, arg_err);
        ITypeInfo_Release(typeinfo);
    }

    return hr;
}

static HRESULT WINAPI parameter_get_Properties(_Parameter *iface, Properties **object)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    FIXME("%p, %p\n", parameter, object);
    return E_NOTIMPL;
}

static HRESULT WINAPI parameter_get_Name(_Parameter *iface, BSTR *str)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %p\n", parameter, str);
    *str = SysAllocString(parameter->name);
    return S_OK;
}

static HRESULT WINAPI parameter_put_Name(_Parameter *iface, BSTR str)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %s\n", parameter, debugstr_w(str));

    SysFreeString(parameter->name);
    parameter->name = SysAllocString(str);
    return S_OK;
}

static HRESULT WINAPI parameter_get_Value(_Parameter *iface, VARIANT *val)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %p\n", parameter, val);

    return VariantCopy(val, &parameter->value);
}

static HRESULT WINAPI parameter_put_Value(_Parameter *iface, VARIANT val)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %s\n", parameter, debugstr_variant(&val));

    VariantClear(&parameter->value);
    return VariantCopy(&parameter->value, &val);
}

static HRESULT WINAPI parameter_get_Type(_Parameter *iface, DataTypeEnum *data_type)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %p\n", parameter, data_type);
    *data_type = parameter->datatype;
    return S_OK;
}

static HRESULT WINAPI parameter_put_Type(_Parameter *iface, DataTypeEnum data_type)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %d\n", parameter, data_type);
    parameter->datatype = data_type;
    return S_OK;
}

static HRESULT WINAPI parameter_put_Direction(_Parameter *iface, ParameterDirectionEnum direction)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %d\n", parameter, direction);
    parameter->direction = direction;
    return S_OK;
}

static HRESULT WINAPI parameter_get_Direction(_Parameter *iface, ParameterDirectionEnum *direction)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %p\n", parameter, direction);
    *direction = parameter->direction;
    return S_OK;
}

static HRESULT WINAPI parameter_put_Precision(_Parameter *iface, unsigned char precision)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    FIXME("%p, %d\n", parameter, precision);
    return E_NOTIMPL;
}

static HRESULT WINAPI parameter_get_Precision(_Parameter *iface, unsigned char *precision)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    FIXME("%p, %p\n", parameter, precision);
    return E_NOTIMPL;
}

static HRESULT WINAPI parameter_put_NumericScale(_Parameter *iface, unsigned char scale)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    FIXME("%p, %d\n", parameter, scale);
    return E_NOTIMPL;
}

static HRESULT WINAPI parameter_get_NumericScale(_Parameter *iface, unsigned char *scale)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    FIXME("%p, %p\n", parameter, scale);
    return E_NOTIMPL;
}

static HRESULT WINAPI parameter_put_Size(_Parameter *iface, ADO_LONGPTR size)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %Id\n", parameter, size);
    parameter->size = size;
    return S_OK;
}

static HRESULT WINAPI parameter_get_Size(_Parameter *iface, ADO_LONGPTR *size)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %p\n", parameter, size);
    *size = parameter->size;
    return S_OK;
}

static HRESULT WINAPI parameter_AppendChunk(_Parameter *iface, VARIANT val)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    FIXME("%p, %s\n", parameter, debugstr_variant(&val));
    return E_NOTIMPL;
}

static HRESULT WINAPI parameter_get_Attributes(_Parameter *iface, LONG *attrs)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    FIXME("%p, %p\n", parameter, attrs);
    return E_NOTIMPL;
}

static HRESULT WINAPI parameter_put_Attributes(_Parameter *iface, LONG attrs)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    FIXME("%p, %ld\n", parameter, attrs);
    return E_NOTIMPL;
}

static const _ParameterVtbl parameter_vtbl =
{
    parameter_QueryInterface,
    parameter_AddRef,
    parameter_Release,
    parameter_GetTypeInfoCount,
    parameter_GetTypeInfo,
    parameter_GetIDsOfNames,
    parameter_Invoke,
    parameter_get_Properties,
    parameter_get_Name,
    parameter_put_Name,
    parameter_get_Value,
    parameter_put_Value,
    parameter_get_Type,
    parameter_put_Type,
    parameter_put_Direction,
    parameter_get_Direction,
    parameter_put_Precision,
    parameter_get_Precision,
    parameter_put_NumericScale,
    parameter_get_NumericScale,
    parameter_put_Size,
    parameter_get_Size,
    parameter_AppendChunk,
    parameter_get_Attributes,
    parameter_put_Attributes
};

static HRESULT WINAPI command_CreateParameter( _Command *iface, BSTR name, DataTypeEnum type,
                                               ParameterDirectionEnum direction, ADO_LONGPTR size, VARIANT value,
                                               _Parameter **obj )
{
    struct parameter *parameter;
    TRACE( "%p, %s, %d, %d, %Id, %s, %p\n", iface, debugstr_w(name), type, direction, size,
                    debugstr_variant(&value), obj );

    if (!(parameter = malloc( sizeof(*parameter) ))) return E_OUTOFMEMORY;
    parameter->Parameter_iface.lpVtbl = &parameter_vtbl;
    parameter->ref = 1;
    parameter->name = SysAllocString(name);
    parameter->datatype = type;
    parameter->direction = direction;
    parameter->size = size;
    VariantInit(&parameter->value);
    VariantCopy(&parameter->value, &value);

    *obj = &parameter->Parameter_iface;
    TRACE( "returning iface %p\n", *obj );
    return S_OK;
}

static HRESULT WINAPI command_get_Parameters( _Command *iface, Parameters **parameters )
{
    struct command *command = impl_from_Command( iface );

    TRACE( "%p, %p\n", iface, parameters );

    if (!parameters)
        return E_INVALIDARG;

    *parameters = &command->Parameters_iface;
    Parameters_AddRef(*parameters);

    return S_OK;
}

static HRESULT WINAPI command_put_CommandType( _Command *iface, CommandTypeEnum type )
{
    struct command *command = impl_from_Command( iface );

    TRACE( "%p, %d\n", iface, type );

#ifdef __LIBERNT__
    if (!is_valid_command_type(type)) return MAKE_ADO_HRESULT(adErrInvalidArgument);
    command->type = type;
    return S_OK;
#else
    switch (type)
    {
    case adCmdUnspecified:
    case adCmdUnknown:
    case adCmdText:
    case adCmdTable:
    case adCmdStoredProc:
    case adCmdFile:
    case adCmdTableDirect:
        command->type = type;
        return S_OK;
    }

    return MAKE_ADO_HRESULT( adErrInvalidArgument );
#endif
}

static HRESULT WINAPI command_get_CommandType( _Command *iface, CommandTypeEnum *type )
{
    struct command *command = impl_from_Command( iface );

    TRACE( "%p, %p\n", iface, type );

    *type = command->type;
    return S_OK;
}

static HRESULT WINAPI command_get_Name(_Command *iface, BSTR *name)
{
#ifdef __LIBERNT__
    struct command *command = impl_from_Command(iface);

    TRACE("%p, %p\n", command, name);
    if (!name) return E_POINTER;
    *name = NULL;
    if (command->name)
    {
        *name = SysAllocStringLen(command->name, SysStringLen(command->name));
        if (!*name) return E_OUTOFMEMORY;
    }
    return S_OK;
#else
    FIXME( "%p, %p\n", iface, name );
    return E_NOTIMPL;
#endif
}

#ifdef __LIBERNT__
static HRESULT validate_command_name(BSTR name, UINT length)
{
    static const WCHAR *const dispatch_names[] =
    {
        L"QueryInterface", L"AddRef", L"Release", L"GetTypeInfoCount", L"GetTypeInfo", L"GetIDsOfNames", L"Invoke"
    };
    ITypeInfo *typeinfo;
    DISPID id;
    HRESULT hr;
    UINT i;

    if (!length) return MAKE_ADO_HRESULT(adErrInvalidArgument);
    for (i = 0; i < length; ++i)
    {
        WCHAR ch = name[i];

        if (ch >= 0x80 || ch == '_' || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
            (i && ch >= '0' && ch <= '9'))
            continue;
        return MAKE_ADO_HRESULT(adErrInvalidArgument);
    }

    for (i = 0; i < ARRAY_SIZE(dispatch_names); ++i)
        if (CompareStringOrdinal(name, -1, dispatch_names[i], -1, TRUE) == CSTR_EQUAL)
            return MAKE_ADO_HRESULT(adErrInvalidArgument);

    hr = get_typeinfo(Connection_tid, &typeinfo);
    if (FAILED(hr)) return hr;
    hr = ITypeInfo_GetIDsOfNames(typeinfo, &name, 1, &id);
    ITypeInfo_Release(typeinfo);
    if (SUCCEEDED(hr)) return MAKE_ADO_HRESULT(adErrInvalidArgument);
    return hr == DISP_E_UNKNOWNNAME || hr == TYPE_E_ELEMENTNOTFOUND ? S_OK : hr;
}
#endif

static HRESULT WINAPI command_put_Name( _Command *iface, BSTR name )
{
#ifdef __LIBERNT__
    struct command *command = impl_from_Command(iface);
    UINT length = SysStringLen(name);
    BSTR copy;
    HRESULT hr;

    TRACE("%p, %s\n", command, debugstr_w(name));
    hr = validate_command_name(name, length);
    if (FAILED(hr)) return hr;
    copy = SysAllocStringLen(name, length);
    if (!copy) return E_OUTOFMEMORY;
    SysFreeString(command->name);
    command->name = copy;
    return S_OK;
#else
    FIXME( "%p, %s\n", iface, debugstr_w(name) );
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI command_get_State( _Command *iface, LONG *state )
{
    TRACE( "%p, %p\n", iface, state );

    *state = adStateClosed;
    return S_OK;
}

static HRESULT WINAPI command_Cancel( _Command *iface )
{
    TRACE( "%p\n", iface );

    return S_OK;
}

static HRESULT WINAPI command_putref_CommandStream( _Command *iface, IUnknown *stream )
{
#ifdef __LIBERNT__
    struct command *command = impl_from_Command(iface);
    IUnknown *previous = command->stream;

    TRACE("%p, %p\n", command, stream);
    if (stream) IUnknown_AddRef(stream);
    command->stream = stream;
    SysFreeString(command->text);
    command->text = NULL;
    command->provider_text_current = FALSE;
    if (previous) IUnknown_Release(previous);
    return S_OK;
#else
    FIXME( "%p, %p\n", iface, stream );
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI command_get_CommandStream( _Command *iface, VARIANT *stream )
{
#ifdef __LIBERNT__
    struct command *command = impl_from_Command(iface);

    TRACE("%p, %p\n", command, stream);
    if (!stream) return E_POINTER;
    V_VT(stream) = VT_UNKNOWN;
    V_UNKNOWN(stream) = command->stream;
    if (command->stream) IUnknown_AddRef(command->stream);
    return S_OK;
#else
    FIXME( "%p, %p\n", iface, stream );
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI command_put_Dialect( _Command *iface, BSTR dialect )
{
#ifdef __LIBERNT__
    enum { guid_length = 38 };
    struct command *command = impl_from_Command(iface);
    WCHAR guid_text[guid_length + 1];
    GUID guid;
    BSTR copy;
    UINT length = SysStringLen(dialect);

    TRACE("%p, %s\n", command, debugstr_w(dialect));
    if (length < guid_length || dialect[0] != '{' || dialect[guid_length - 1] != '}')
        return MAKE_ADO_HRESULT(adErrInvalidArgument);
    memcpy(guid_text, dialect, guid_length * sizeof(WCHAR));
    guid_text[guid_length] = 0;
    if (FAILED(IIDFromString(guid_text, &guid)))
        return MAKE_ADO_HRESULT(adErrInvalidArgument);

    copy = SysAllocStringLen(dialect, length);
    if (!copy) return E_OUTOFMEMORY;
    SysFreeString(command->dialect);
    command->dialect = copy;
    command->dialect_id = guid;
    command->provider_text_current = FALSE;
    return S_OK;
#else
    FIXME( "%p, %s\n", iface, debugstr_w(dialect) );
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI command_get_Dialect( _Command *iface, BSTR *dialect )
{
#ifdef __LIBERNT__
    static const WCHAR default_dialect[] = L"{C8B521FB-5CF3-11CE-ADE5-00AA0044773D}";
    struct command *command = impl_from_Command(iface);

    TRACE("%p, %p\n", command, dialect);
    if (!dialect) return E_POINTER;
    *dialect = command->dialect ? SysAllocStringLen(command->dialect, SysStringLen(command->dialect))
                               : SysAllocString(default_dialect);
    return *dialect ? S_OK : E_OUTOFMEMORY;
#else
    FIXME( "%p, %p\n", iface, dialect );
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI command_put_NamedParameters( _Command *iface, VARIANT_BOOL parameters )
{
    struct command *command = impl_from_Command( iface );
    TRACE( "%p, %d\n", iface, parameters );

    command->named_parameters = parameters ? VARIANT_TRUE : VARIANT_FALSE;
    return S_OK;
}

static HRESULT WINAPI command_get_NamedParameters( _Command *iface, VARIANT_BOOL *parameters )
{
    struct command *command = impl_from_Command( iface );
    TRACE( "%p, %p\n", iface, parameters );

    *parameters = command->named_parameters;
    return S_OK;
}

static const struct _CommandVtbl command_vtbl =
{
    command_QueryInterface,
    command_AddRef,
    command_Release,
    command_GetTypeInfoCount,
    command_GetTypeInfo,
    command_GetIDsOfNames,
    command_Invoke,
    command_get_Properties,
    command_get_ActiveConnection,
    command_putref_ActiveConnection,
    command_put_ActiveConnection,
    command_get_CommandText,
    command_put_CommandText,
    command_get_CommandTimeout,
    command_put_CommandTimeout,
    command_get_Prepared,
    command_put_Prepared,
    command_Execute,
    command_CreateParameter,
    command_get_Parameters,
    command_put_CommandType,
    command_get_CommandType,
    command_get_Name,
    command_put_Name,
    command_get_State,
    command_Cancel,
    command_putref_CommandStream,
    command_get_CommandStream,
    command_put_Dialect,
    command_get_Dialect,
    command_put_NamedParameters,
    command_get_NamedParameters
};

static HRESULT WINAPI construction_QueryInterface(ADOCommandConstruction *iface, REFIID riid, void **obj)
{
    TRACE( "%p, %s, %p\n", iface, debugstr_guid(riid), obj );

    *obj = NULL;

    if (IsEqualIID(riid, &IID_IUnknown)    ||
        IsEqualIID(riid, &IID_ADOCommandConstruction))
    {
        *obj = iface;
    }
    else
    {
        FIXME( "interface %s not implemented\n", debugstr_guid(riid) );
        return E_NOINTERFACE;
    }

    ADOCommandConstruction_AddRef( iface );
    return S_OK;
}

static ULONG WINAPI construction_AddRef(ADOCommandConstruction *iface)
{
    struct command *command = impl_from_ADOCommandConstruction( iface );
    return _Command_AddRef(&command->Command_iface);
}

static ULONG WINAPI construction_Release(ADOCommandConstruction *iface)
{
    struct command *command = impl_from_ADOCommandConstruction( iface );
    return _Command_Release(&command->Command_iface);
}

static HRESULT WINAPI construction_get_OLEDBCommand(ADOCommandConstruction *iface, IUnknown **command)
{
    FIXME("%p, %p\n", iface, command);
    return E_NOTIMPL;
}

static HRESULT WINAPI construction_put_OLEDBCommand(ADOCommandConstruction *iface, IUnknown *command)
{
    FIXME("%p, %p\n", iface, command);
    return E_NOTIMPL;
}

static ADOCommandConstructionVtbl construct_vtbl =
{
    construction_QueryInterface,
    construction_AddRef,
    construction_Release,
    construction_get_OLEDBCommand,
    construction_put_OLEDBCommand
};

HRESULT Command_create( void **obj )
{
    struct command *command;

    if (!(command = malloc( sizeof(*command) ))) return E_OUTOFMEMORY;
    command->Command_iface.lpVtbl = &command_vtbl;
    command->ADOCommandConstruction_iface.lpVtbl = &construct_vtbl;
    command->Parameters_iface.lpVtbl = &parameters_vtbl;
    command->type = adCmdUnknown;
    command->timeout = 30;
    command->prepared = VARIANT_FALSE;
    command->named_parameters = VARIANT_FALSE;
    command->text = NULL;
#ifdef __LIBERNT__
    command->dialect = NULL;
    command->dialect_id = DBGUID_DEFAULT;
    command->name = NULL;
    command->stream = NULL;
    command->provider_command = NULL;
    command->provider_text_current = FALSE;
    list_init(&command->connection_entry);
#endif
    command->connection = NULL;
    list_init(&command->parameters);
    command->ref = 1;

    *obj = &command->Command_iface;
    TRACE( "returning iface %p\n", *obj );
    return S_OK;
}
