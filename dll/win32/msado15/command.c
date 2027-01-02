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
#ifdef __LIBERNT__
#include "oledb.h"
#include <limits.h>
#endif
#include "msdasc.h"
#include "msado15_backcompat.h"

#include "wine/debug.h"
#include "wine/list.h"

#include "msado15_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(msado15);

struct param_item
{
    struct list entry;

#ifdef __LIBERNT__
    _Parameter *param;
#else
    IDispatch *param;
#endif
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
#ifdef __LIBERNT__
    BYTE precision;
    BYTE scale;
    LONG attributes;
#endif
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

#ifdef __LIBERNT__
struct parameters_enum
{
    IEnumVARIANT iface;
    LONG refs;
    Parameters *collection;
    ULONG position;
};

static struct parameters_enum *impl_from_parameters_enum(IEnumVARIANT *iface)
{
    return CONTAINING_RECORD(iface, struct parameters_enum, iface);
}

static HRESULT create_parameters_enum(Parameters *collection, ULONG position, IEnumVARIANT **out);

static HRESULT WINAPI parameters_enum_QueryInterface(IEnumVARIANT *iface, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IEnumVARIANT))
        return E_NOINTERFACE;

    IEnumVARIANT_AddRef(iface);
    *out = iface;
    return S_OK;
}

static ULONG WINAPI parameters_enum_AddRef(IEnumVARIANT *iface)
{
    return InterlockedIncrement(&impl_from_parameters_enum(iface)->refs);
}

static ULONG WINAPI parameters_enum_Release(IEnumVARIANT *iface)
{
    struct parameters_enum *enumerator = impl_from_parameters_enum(iface);
    LONG refs = InterlockedDecrement(&enumerator->refs);

    if (!refs)
    {
        Parameters_Release(enumerator->collection);
        free(enumerator);
    }
    return refs;
}

static struct list *parameters_enum_entry(const struct list *entries, ULONG position)
{
    struct list *entry = list_head(entries);
    ULONG i;

    for (i = 0; entry && i < position; ++i)
        entry = list_next(entries, entry);
    return entry;
}

static HRESULT WINAPI parameters_enum_Next(IEnumVARIANT *iface, ULONG requested, VARIANT *values, ULONG *fetched)
{
    struct parameters_enum *enumerator = impl_from_parameters_enum(iface);
    const struct list *entries = &impl_from_Parameters(enumerator->collection)->parameters;
    struct list *entry;
    ULONG count = 0;

    if (fetched) *fetched = 0;
    if (!requested) return S_OK;
    if (!values || (requested != 1 && !fetched)) return E_POINTER;

    for (entry = parameters_enum_entry(entries, enumerator->position); entry && count < requested;
         entry = list_next(entries, entry))
    {
        _Parameter *parameter = LIST_ENTRY(entry, struct param_item, entry)->param;

        _Parameter_AddRef(parameter);
        VariantInit(&values[count]);
        V_VT(&values[count]) = VT_DISPATCH;
        V_DISPATCH(&values[count]) = (IDispatch *)parameter;
        ++count;
    }
    enumerator->position += count;
    if (fetched) *fetched = count;
    return count == requested ? S_OK : S_FALSE;
}

static HRESULT WINAPI parameters_enum_Skip(IEnumVARIANT *iface, ULONG requested)
{
    struct parameters_enum *enumerator = impl_from_parameters_enum(iface);
    const struct list *entries = &impl_from_Parameters(enumerator->collection)->parameters;
    struct list *entry;
    ULONG count = 0;

    if (!requested) return S_OK;
    for (entry = parameters_enum_entry(entries, enumerator->position); entry && count < requested;
         entry = list_next(entries, entry))
        ++count;

    enumerator->position += count;
    return count == requested ? S_OK : S_FALSE;
}

static HRESULT WINAPI parameters_enum_Reset(IEnumVARIANT *iface)
{
    impl_from_parameters_enum(iface)->position = 0;
    return S_OK;
}

static HRESULT WINAPI parameters_enum_Clone(IEnumVARIANT *iface, IEnumVARIANT **out)
{
    struct parameters_enum *enumerator = impl_from_parameters_enum(iface);

    return create_parameters_enum(enumerator->collection, enumerator->position, out);
}

static const IEnumVARIANTVtbl parameters_enum_vtbl =
{
    parameters_enum_QueryInterface,
    parameters_enum_AddRef,
    parameters_enum_Release,
    parameters_enum_Next,
    parameters_enum_Skip,
    parameters_enum_Reset,
    parameters_enum_Clone
};

static HRESULT create_parameters_enum(Parameters *collection, ULONG position, IEnumVARIANT **out)
{
    struct parameters_enum *enumerator;

    if (!out) return E_POINTER;
    *out = NULL;

    enumerator = malloc(sizeof(*enumerator));
    if (!enumerator) return E_OUTOFMEMORY;

    enumerator->iface.lpVtbl = &parameters_enum_vtbl;
    enumerator->refs = 1;
    enumerator->collection = collection;
    enumerator->position = position;
    Parameters_AddRef(collection);
    *out = &enumerator->iface;
    return S_OK;
}

static HRESULT WINAPI parameters__NewEnum(Parameters *iface, IUnknown **object)
{
    IEnumVARIANT *enumerator;
    HRESULT hr;

    if (!object) return E_POINTER;
    *object = NULL;
    hr = create_parameters_enum(iface, 0, &enumerator);
    if (SUCCEEDED(hr)) *object = (IUnknown *)enumerator;
    return hr;
}

static HRESULT WINAPI parameters_Refresh(Parameters *iface)
{
    struct command *command = impl_from_Parameters(iface);

    TRACE("%p\n", iface);
    if (command->connection)
        return E_NOTIMPL;
    return S_OK;
}

static HRESULT validate_parameter_for_append(_Parameter *parameter)
{
    ADO_LONGPTR size;
    DataTypeEnum type;
    HRESULT hr;

    hr = _Parameter_get_Type(parameter, &type);
    if (FAILED(hr))
        return hr;

    switch (type)
    {
    case adEmpty:
        return MAKE_ADO_HRESULT(adErrInvalidParamInfo);
    case adBinary:
    case adChar:
    case adWChar:
    case adVarChar:
    case adLongVarChar:
    case adVarWChar:
    case adLongVarWChar:
    case adVarBinary:
    case adLongVarBinary:
        hr = _Parameter_get_Size(parameter, &size);
        if (SUCCEEDED(hr) && !size)
            return MAKE_ADO_HRESULT(adErrInvalidParamInfo);
        return hr;
    default:
        return S_OK;
    }
}

static HRESULT WINAPI parameters_Append(Parameters *iface, IDispatch *object)
{
    struct command *command = impl_from_Parameters(iface);
    struct param_item *item;
    _Parameter *parameter;
    HRESULT hr;

    TRACE("%p, %p\n", iface, object);
    if (!object)
        return MAKE_ADO_HRESULT(adErrInvalidArgument);

    hr = IDispatch_QueryInterface(object, &IID__Parameter, (void **)&parameter);
    if (FAILED(hr))
        return hr;

    LIST_FOR_EACH_ENTRY(item, &command->parameters, struct param_item, entry)
    {
        if (item->param == parameter)
        {
            _Parameter_Release(parameter);
            return MAKE_ADO_HRESULT(adErrObjectInCollection);
        }
    }

    hr = validate_parameter_for_append(parameter);
    if (SUCCEEDED(hr))
    {
        item = malloc(sizeof(*item));
        if (item)
        {
            item->param = parameter;
            list_add_tail(&command->parameters, &item->entry);
            return S_OK;
        }
        hr = E_OUTOFMEMORY;
    }
    _Parameter_Release(parameter);
    return hr;
}

static struct param_item *parameters_find_ordinal(struct command *command, VARIANT *index)
{
    struct param_item *item;
    VARIANT converted;
    LONG ordinal;

    if (V_VT(index) == VT_I8 && sizeof(LONG_PTR) < sizeof(LONGLONG))
        return NULL;

    switch (V_VT(index))
    {
    case VT_I1:
    case VT_I2:
    case VT_I4:
    case VT_I8:
    case VT_R4:
    case VT_R8:
        VariantInit(&converted);
        if (FAILED(VariantChangeType(&converted, index, 0, VT_I4)))
            return NULL;
        ordinal = V_I4(&converted);
        break;
    default:
        return NULL;
    }

    if (ordinal < 0)
        return NULL;
    LIST_FOR_EACH_ENTRY(item, &command->parameters, struct param_item, entry)
    {
        if (!ordinal--)
            return item;
    }
    return NULL;
}

static struct param_item *parameters_find_item(struct command *command, VARIANT *index)
{
    struct param_item *item;
    BSTR wanted;

    if (V_VT(index) != VT_BSTR)
        return parameters_find_ordinal(command, index);

    wanted = V_BSTR(index);

    LIST_FOR_EACH_ENTRY_REV(item, &command->parameters, struct param_item, entry)
    {
        BSTR name = NULL;
        BOOL match = FALSE;

        if (SUCCEEDED(_Parameter_get_Name(item->param, &name)))
            match = CompareStringOrdinal(name ? name : L"", SysStringLen(name),
                                         wanted ? wanted : L"", SysStringLen(wanted), TRUE) == CSTR_EQUAL;
        SysFreeString(name);
        if (match)
            return item;
    }
    return NULL;
}

static HRESULT WINAPI parameters_Delete(Parameters *iface, VARIANT index)
{
    struct command *command = impl_from_Parameters(iface);
    struct param_item *item;

    TRACE("%p, %s\n", iface, debugstr_variant(&index));
    item = parameters_find_item(command, &index);
    if (!item)
        return MAKE_ADO_HRESULT(adErrItemNotFound);

    list_remove(&item->entry);
    _Parameter_Release(item->param);
    free(item);
    return S_OK;
}

static HRESULT WINAPI parameters_get_Item(Parameters *iface, VARIANT index, _Parameter **object)
{
    struct command *command = impl_from_Parameters(iface);
    struct param_item *item;

    TRACE("%p, %s, %p\n", iface, debugstr_variant(&index), object);
    if (!object)
        return E_POINTER;
    *object = NULL;

    item = parameters_find_item(command, &index);
    if (!item)
        return MAKE_ADO_HRESULT(adErrItemNotFound);

    *object = item->param;
    _Parameter_AddRef(*object);
    return S_OK;
}

#else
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

#endif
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
#ifdef __LIBERNT__
            _Parameter_Release(para->param);
#else
            if (para->param)
                IDispatch_Release(para->param);
#endif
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

#ifdef __LIBERNT__
enum { DISPID_COMMAND_CREATE_PARAMETER = 0x6003000a, CREATE_PARAMETER_ARG_COUNT = 5 };
static const VARTYPE create_parameter_arg_types[] = {VT_BSTR, VT_I4, VT_I4, VT_I4};

static HRESULT normalize_create_parameter_args(const DISPPARAMS *params, VARIANT *args, VARIANT *converted,
                                               EXCEPINFO *excep_info, UINT *arg_err)
{
    UINT indices[CREATE_PARAMETER_ARG_COUNT], i, next, named = 0;
    HRESULT hr;

    if (!params || !params->cArgs || params->cArgs > CREATE_PARAMETER_ARG_COUNT || !params->rgvarg ||
        params->cNamedArgs > params->cArgs || (params->cNamedArgs && !params->rgdispidNamedArgs))
        return S_FALSE;

    for (i = 0; i < params->cNamedArgs; ++i)
    {
        DISPID id = params->rgdispidNamedArgs[i];

        if ((UINT)id >= CREATE_PARAMETER_ARG_COUNT || (named & (1u << id)))
            return S_FALSE;
        indices[id] = i;
        named |= 1u << id;
    }
    memcpy(args, params->rgvarg, params->cArgs * sizeof(*args));
    next = params->cArgs;
    for (i = 0; i < ARRAY_SIZE(create_parameter_arg_types); ++i)
    {
        VARIANT *arg;
        UINT index;

        if (named & (1u << i))
            index = indices[i];
        else if (next > params->cNamedArgs)
            index = --next;
        else
            continue;

        arg = &args[index];
        if (V_VT(arg) == create_parameter_arg_types[i] || (V_VT(arg) == VT_ERROR && V_ERROR(arg) == DISP_E_PARAMNOTFOUND))
            continue;
        hr = VariantChangeType(&converted[i], arg, 0, create_parameter_arg_types[i]);
        if (FAILED(hr))
        {
            if (params->cNamedArgs)
            {
                if (arg_err) *arg_err = index;
            }
            else
            {
                if (excep_info)
                {
                    memset(excep_info, 0, sizeof(*excep_info));
                    excep_info->scode = hr;
                }
                hr = DISP_E_EXCEPTION;
            }
            return hr;
        }
        *arg = converted[i];
    }
    return S_OK;
}

static HRESULT invoke_create_parameter(ITypeInfo *typeinfo, _Command *iface, WORD flags, DISPPARAMS *params,
                                       VARIANT *result, EXCEPINFO *excep_info, UINT *arg_err)
{
    VARIANT args[CREATE_PARAMETER_ARG_COUNT], converted[ARRAY_SIZE(create_parameter_arg_types)] = {0};
    DISPPARAMS normalized;
    HRESULT hr;
    UINT i;

    hr = normalize_create_parameter_args(params, args, converted, excep_info, arg_err);
    if (SUCCEEDED(hr))
    {
        if (hr == S_OK)
        {
            normalized = *params;
            normalized.rgvarg = args;
            params = &normalized;
        }
        hr = ITypeInfo_Invoke(typeinfo, iface, DISPID_COMMAND_CREATE_PARAMETER, flags, params,
                              result, excep_info, arg_err);
        if (hr == DISP_E_EXCEPTION && result && V_VT(result) == VT_EMPTY)
        {
            V_VT(result) = VT_DISPATCH;
            V_DISPATCH(result) = NULL;
        }
    }
    for (i = 0; i < ARRAY_SIZE(converted); ++i)
        VariantClear(&converted[i]);
    return hr;
}
#endif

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
#ifdef __LIBERNT__
        if (member == DISPID_COMMAND_CREATE_PARAMETER && (flags & DISPATCH_METHOD))
            hr = invoke_create_parameter(typeinfo, iface, flags, params, result, excep_info, arg_err);
        else
#endif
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
#ifdef __LIBERNT__
    enum { DISPID_PARAMETER_NAME = 0x60030000, DISPID_PARAMETER_SIZE = 0x6003000c };
#endif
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

#ifdef __LIBERNT__
    if (member == DISPID_PARAMETER_NAME && SUCCEEDED(hr))
    {
        if ((flags & DISPATCH_PROPERTYPUT) && params && params->cArgs == 1)
        {
            const VARIANT *name = params->rgvarg;

            if ((V_VT(name) == VT_BSTR && !V_BSTR(name)) ||
                (V_VT(name) == (VT_BSTR | VT_BYREF) && V_BSTRREF(name) && !*V_BSTRREF(name)))
            {
                SysFreeString(parameter->name);
                parameter->name = NULL;
            }
        }
        if ((flags & DISPATCH_PROPERTYGET) && result && V_VT(result) == VT_BSTR && !parameter->name)
        {
            SysFreeString(V_BSTR(result));
            V_BSTR(result) = NULL;
        }
    }
    if (member == DISPID_PARAMETER_SIZE)
    {
        if (SUCCEEDED(hr) && (flags & DISPATCH_PROPERTYGET) && result && V_VT(result) == VT_I8 &&
                (LONG)V_I8(result) == V_I8(result))
            return VariantChangeType(result, result, 0, VT_I4);
        if (hr == DISP_E_OVERFLOW && (flags & DISPATCH_PROPERTYPUT))
        {
            if (excep_info) *excep_info = (EXCEPINFO){ .scode = hr };
            return DISP_E_EXCEPTION;
        }
    }
#endif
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
#ifdef __LIBERNT__
    *str = parameter->name ? SysAllocStringLen(parameter->name, SysStringLen(parameter->name)) : NULL;
    if (parameter->name && !*str) return E_OUTOFMEMORY;
#else
    *str = SysAllocString(parameter->name);
#endif
    return S_OK;
}

static HRESULT WINAPI parameter_put_Name(_Parameter *iface, BSTR str)
{
    struct parameter *parameter = impl_from_Parameter( iface );
#ifdef __LIBERNT__
    BSTR copy;
#endif
    TRACE("%p, %s\n", parameter, debugstr_w(str));

#ifdef __LIBERNT__
    copy = str ? SysAllocStringLen(str, SysStringLen(str)) : NULL;
    if (str && !copy) return E_OUTOFMEMORY;
    SysFreeString(parameter->name);
    parameter->name = copy;
#else
    SysFreeString(parameter->name);
    parameter->name = SysAllocString(str);
#endif
    return S_OK;
}

static HRESULT WINAPI parameter_get_Value(_Parameter *iface, VARIANT *val)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %p\n", parameter, val);

    return VariantCopy(val, &parameter->value);
}

#ifdef __LIBERNT__
static HRESULT parameter_set_value(struct parameter *parameter, const VARIANT *source);
#endif

static HRESULT WINAPI parameter_put_Value(_Parameter *iface, VARIANT val)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %s\n", parameter, debugstr_variant(&val));

#ifdef __LIBERNT__
    return parameter_set_value(parameter, &val);
#else
    VariantClear(&parameter->value);
    return VariantCopy(&parameter->value, &val);
#endif
}

static HRESULT WINAPI parameter_get_Type(_Parameter *iface, DataTypeEnum *data_type)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %p\n", parameter, data_type);
    *data_type = parameter->datatype;
    return S_OK;
}

#ifdef __LIBERNT__
static BOOL valid_parameter_type(DataTypeEnum type)
{
    switch (type & ~adArray)
    {
    case adTinyInt:
    case adSmallInt:
    case adInteger:
    case adBigInt:
    case adUnsignedTinyInt:
    case adUnsignedSmallInt:
    case adUnsignedInt:
    case adUnsignedBigInt:
    case adSingle:
    case adDouble:
    case adCurrency:
    case adDecimal:
    case adNumeric:
    case adBoolean:
    case adError:
    case adUserDefined:
    case adVariant:
    case adIDispatch:
    case adIUnknown:
    case adGUID:
    case adDate:
    case adDBDate:
    case adDBTime:
    case adDBTimeStamp:
    case adBSTR:
    case adChar:
    case adVarChar:
    case adLongVarChar:
    case adWChar:
    case adVarWChar:
    case adLongVarWChar:
    case adBinary:
    case adVarBinary:
    case adLongVarBinary:
    case adChapter:
    case adFileTime:
    case adPropVariant:
    case adVarNumeric:
        return TRUE;
    default:
        return FALSE;
    }
}

#endif
static HRESULT WINAPI parameter_put_Type(_Parameter *iface, DataTypeEnum data_type)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %d\n", parameter, data_type);
#ifdef __LIBERNT__
    if (!valid_parameter_type(data_type))
        return MAKE_ADO_HRESULT(adErrInvalidArgument);
#endif
    parameter->datatype = data_type;
    return S_OK;
}

#ifdef __LIBERNT__
static BOOL valid_parameter_direction(ParameterDirectionEnum direction)
{
    return direction >= adParamInput && direction <= adParamReturnValue;
}

#endif
static HRESULT WINAPI parameter_put_Direction(_Parameter *iface, ParameterDirectionEnum direction)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %d\n", parameter, direction);
#ifdef __LIBERNT__
    if (!valid_parameter_direction(direction))
        return MAKE_ADO_HRESULT(adErrInvalidArgument);
#endif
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
#ifdef __LIBERNT__
    TRACE("%p, %u\n", parameter, precision);

    parameter->precision = precision;
    return S_OK;
#else
    FIXME("%p, %d\n", parameter, precision);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI parameter_get_Precision(_Parameter *iface, unsigned char *precision)
{
    struct parameter *parameter = impl_from_Parameter( iface );
#ifdef __LIBERNT__
    TRACE("%p, %p\n", parameter, precision);

    *precision = parameter->precision;
    return S_OK;
#else
    FIXME("%p, %p\n", parameter, precision);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI parameter_put_NumericScale(_Parameter *iface, unsigned char scale)
{
    struct parameter *parameter = impl_from_Parameter( iface );
#ifdef __LIBERNT__
    TRACE("%p, %u\n", parameter, scale);

    parameter->scale = scale;
    return S_OK;
#else
    FIXME("%p, %d\n", parameter, scale);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI parameter_get_NumericScale(_Parameter *iface, unsigned char *scale)
{
    struct parameter *parameter = impl_from_Parameter( iface );
#ifdef __LIBERNT__
    TRACE("%p, %p\n", parameter, scale);

    *scale = parameter->scale;
    return S_OK;
#else
    FIXME("%p, %p\n", parameter, scale);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI parameter_put_Size(_Parameter *iface, ADO_LONGPTR size)
{
    struct parameter *parameter = impl_from_Parameter( iface );
    TRACE("%p, %Id\n", parameter, size);
#ifdef __LIBERNT__
    if ((LONG)size != size) return DISP_E_OVERFLOW;
#endif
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

#ifdef __LIBERNT__
struct parameter_chunk
{
    const void *data;
    UINT size;
    SAFEARRAY *array;
};

static HRESULT parameter_chunk_view(const VARIANT *value, struct parameter_chunk *chunk)
{
    if (V_VT(value) == VT_BSTR)
    {
        chunk->data = V_BSTR(value);
        chunk->size = SysStringByteLen(V_BSTR(value));
    }
    else if (V_VT(value) == (VT_ARRAY | VT_UI1))
    {
        SAFEARRAY *array = V_ARRAY(value);
        void *data;
        HRESULT hr;
        UINT i;

        if (!array || !SafeArrayGetDim(array) || SafeArrayGetElemsize(array) != sizeof(BYTE))
            return MAKE_ADO_HRESULT(adErrInvalidArgument);
        for (i = 0; i < array->cDims; ++i)
            if (!array->rgsabound[i].cElements) return S_OK;
        hr = SafeArrayAccessData(array, &data);
        if (FAILED(hr)) return hr;
        chunk->array = array;
        chunk->data = data;
        chunk->size = array->rgsabound[0].cElements;
    }
    else
        return MAKE_ADO_HRESULT(adErrInvalidArgument);
    return S_OK;
}

static HRESULT parameter_join_chunks(const struct parameter_chunk *prefix, const struct parameter_chunk *suffix,
                                     BOOL binary, VARIANT *value)
{
    ULONGLONG offset = prefix->size, size = suffix->size;
    BOOL keep_array_shape = binary && prefix->array && prefix->array->cDims > 1;
    void *data;
    HRESULT hr;

    if (binary && !prefix->size && suffix->array)
    {
        hr = SafeArrayCopy(suffix->array, &V_ARRAY(value));
        if (SUCCEEDED(hr)) V_VT(value) = VT_ARRAY | VT_UI1;
        return hr;
    }
    if (!binary)
    {
        offset += offset % sizeof(WCHAR);
        size += size % sizeof(WCHAR);
    }
    if (offset + size > UINT_MAX) return E_OUTOFMEMORY;

    if (binary)
    {
        if (keep_array_shape)
        {
            SAFEARRAYBOUND bound = {offset + size, 0};
            ULONG elements = bound.cElements;
            UINT i;

            for (i = 1; i < prefix->array->cDims; ++i)
            {
                ULONG width = prefix->array->rgsabound[i].cElements;

                if (!width || elements > UINT_MAX / width) return E_OUTOFMEMORY;
                elements *= width;
            }
            hr = SafeArrayCopy(prefix->array, &V_ARRAY(value));
            if (FAILED(hr)) return hr;
            V_VT(value) = VT_ARRAY | VT_UI1;
            hr = SafeArrayRedim(V_ARRAY(value), &bound);
            if (FAILED(hr)) return hr;
        }
        else
        {
            V_ARRAY(value) = SafeArrayCreateVector(VT_UI1, 0, offset + size);
            if (!V_ARRAY(value)) return E_OUTOFMEMORY;
            V_VT(value) = VT_ARRAY | VT_UI1;
        }
        hr = SafeArrayAccessData(V_ARRAY(value), &data);
        if (FAILED(hr)) return hr;
    }
    else
    {
        V_BSTR(value) = SysAllocStringByteLen(NULL, offset + size);
        if (!V_BSTR(value)) return E_OUTOFMEMORY;
        V_VT(value) = VT_BSTR;
        data = V_BSTR(value);
    }

    if (prefix->size && !keep_array_shape) memcpy(data, prefix->data, prefix->size);
    if (prefix->size < offset) ((BYTE *)data)[prefix->size] = 0;
    if (suffix->size) memcpy((BYTE *)data + offset, suffix->data, suffix->size);
    if (suffix->size < size) ((BYTE *)data)[offset + suffix->size] = 0;
    if (binary) SafeArrayUnaccessData(V_ARRAY(value));
    return S_OK;
}

static VARTYPE parameter_value_type(DataTypeEnum type)
{
    static const VARTYPE types[] =
    {
        [adTinyInt] = VT_I2, [adUnsignedTinyInt] = VT_I2, [adSmallInt] = VT_I2,
        [adUnsignedSmallInt] = VT_I4, [adInteger] = VT_I4,
        [adBigInt] = sizeof(ADO_LONGPTR) == sizeof(LONGLONG) ? VT_I8 : VT_DECIMAL,
        [adSingle] = VT_R4, [adDouble] = VT_R8, [adUnsignedInt] = VT_R8,
        [adCurrency] = VT_CY, [adDecimal] = VT_DECIMAL, [adNumeric] = VT_DECIMAL,
        [adUnsignedBigInt] = VT_DECIMAL, [adVarNumeric] = VT_DECIMAL,
        [adBoolean] = VT_BOOL, [adError] = VT_ERROR, [adIDispatch] = VT_DISPATCH, [adIUnknown] = VT_UNKNOWN,
        [adDate] = VT_DATE, [adDBDate] = VT_DATE, [adDBTime] = VT_DATE,
        [adDBTimeStamp] = VT_DATE, [adFileTime] = VT_DATE,
        [adBSTR] = VT_BSTR, [adGUID] = VT_BSTR,
        [adChar] = VT_BSTR, [adVarChar] = VT_BSTR, [adLongVarChar] = VT_BSTR,
        [adWChar] = VT_BSTR, [adVarWChar] = VT_BSTR, [adLongVarWChar] = VT_BSTR,
        [adBinary] = VT_ARRAY | VT_UI1, [adVarBinary] = VT_ARRAY | VT_UI1, [adLongVarBinary] = VT_ARRAY | VT_UI1,
        [adChapter] = VT_ILLEGAL, [adPropVariant] = VT_ILLEGAL
    };

    if ((unsigned int)type >= ARRAY_SIZE(types) || !types[type]) return VT_VARIANT;
    return types[type];
}

static UINT parameter_value_length(DataTypeEnum type, const VARIANT *value)
{
    switch (type)
    {
    case adChar:
    case adVarChar:
    case adLongVarChar:
    case adWChar:
    case adVarWChar:
    case adLongVarWChar:
        return V_VT(value) == VT_BSTR ? SysStringLen(V_BSTR(value)) : 0;
    case adBinary:
    case adVarBinary:
    case adLongVarBinary:
        return V_VT(value) == (VT_ARRAY | VT_UI1) && V_ARRAY(value) && V_ARRAY(value)->cDims ?
               V_ARRAY(value)->rgsabound[0].cElements : 0;
    default:
        return 0;
    }
}

static HRESULT parameter_convert_value(VARTYPE type, const VARIANT *source, VARIANT *input, VARIANT *value)
{
    struct parameter_chunk prefix = {0}, suffix = {0};
    HRESULT hr;

    if (V_ISBYREF(source))
    {
        hr = VariantCopyInd(input, source);
        if (FAILED(hr)) return hr;
        source = input;
    }
    if (V_VT(source) == VT_EMPTY || V_VT(source) == VT_NULL || type == VT_VARIANT || V_VT(source) == type)
        return VariantCopy(value, source);
    if (type == (VT_ARRAY | VT_UI1) && V_VT(source) == VT_BSTR)
    {
        hr = parameter_chunk_view(source, &suffix);
        if (FAILED(hr)) return hr;
        return parameter_join_chunks(&prefix, &suffix, TRUE, value);
    }
    if (type == (VT_ARRAY | VT_UI1)) return DISP_E_TYPEMISMATCH;
    if (type == VT_ILLEGAL) return DISP_E_BADVARTYPE;
    return VariantChangeType(value, source, VARIANT_NOVALUEPROP, type);
}

static HRESULT parameter_set_value(struct parameter *parameter, const VARIANT *source)
{
    VARIANT input = {0}, value = {0};
    HRESULT hr;

    hr = parameter_convert_value(parameter_value_type(parameter->datatype), source, &input, &value);
    VariantClear(&input);
    if (SUCCEEDED(hr)) hr = VariantClear(&parameter->value);
    if (FAILED(hr))
    {
        VariantClear(&value);
        return hr == DISP_E_TYPEMISMATCH ? MAKE_ADO_HRESULT(adErrDataConversion) : hr;
    }
    parameter->value = value;
    if (parameter->size > 0 && parameter_value_length(parameter->datatype, &value) > parameter->size)
        return MAKE_ADO_HRESULT(adErrDataConversion);
    return S_OK;
}
#endif

#ifdef __LIBERNT__
static HRESULT parameter_build_chunk(struct parameter *parameter, const VARIANT *source, struct parameter_chunk *prefix,
                                     struct parameter_chunk *suffix, VARIANT *converted, VARIANT *value)
{
    VARIANT *previous = &parameter->value;
    BOOL binary;
    HRESULT hr;

    if (V_VT(source) != VT_BSTR && V_VT(source) != (VT_ARRAY | VT_UI1))
        return MAKE_ADO_HRESULT(adErrInvalidArgument);
    switch (parameter->datatype)
    {
    case adBinary:
    case adVarBinary:
    case adLongVarBinary:
        binary = TRUE;
        break;
    case adBSTR:
    case adChar:
    case adWChar:
    case adVarChar:
    case adLongVarChar:
    case adVarWChar:
    case adLongVarWChar:
        binary = FALSE;
        break;
    default:
        return MAKE_ADO_HRESULT(adErrIllegalOperation);
    }

    hr = parameter_chunk_view(source, suffix);
    if (FAILED(hr)) return hr;
    if (!suffix->size) return MAKE_ADO_HRESULT(adErrInvalidArgument);
    if (V_VT(previous) != VT_EMPTY && V_VT(previous) != VT_NULL)
    {
        if (!binary && V_VT(previous) != VT_BSTR && V_VT(previous) != (VT_ARRAY | VT_UI1))
        {
            hr = VariantChangeType(converted, previous, VARIANT_NOVALUEPROP, VT_BSTR);
            if (FAILED(hr)) return hr;
            previous = converted;
        }
        hr = parameter_chunk_view(previous, prefix);
        if (FAILED(hr)) return hr;
    }
    return parameter_join_chunks(prefix, suffix, binary, value);
}
#endif

static HRESULT WINAPI parameter_AppendChunk(_Parameter *iface, VARIANT val)
{
    struct parameter *parameter = impl_from_Parameter( iface );
#ifdef __LIBERNT__
    struct parameter_chunk prefix = {0}, suffix = {0};
    VARIANT input = {0}, converted = {0}, value = {0};
    const VARIANT *source = &val;
    HRESULT hr = S_OK;

    TRACE("%p, %s\n", parameter, debugstr_variant(&val));
    if (V_ISBYREF(&val))
    {
        hr = VariantCopyInd(&input, &val);
        source = &input;
    }
    if (SUCCEEDED(hr)) hr = parameter_build_chunk(parameter, source, &prefix, &suffix, &converted, &value);

    if (prefix.array) SafeArrayUnaccessData(prefix.array);
    if (suffix.array) SafeArrayUnaccessData(suffix.array);
    VariantClear(&input);
    VariantClear(&converted);
    if (SUCCEEDED(hr)) hr = VariantClear(&parameter->value);
    if (SUCCEEDED(hr)) parameter->value = value;
    else VariantClear(&value);
    return hr;
#else
    FIXME("%p, %s\n", parameter, debugstr_variant(&val));
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI parameter_get_Attributes(_Parameter *iface, LONG *attrs)
{
    struct parameter *parameter = impl_from_Parameter( iface );
#ifdef __LIBERNT__
    TRACE("%p, %p\n", parameter, attrs);

    *attrs = parameter->attributes;
    return S_OK;
#else
    FIXME("%p, %p\n", parameter, attrs);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI parameter_put_Attributes(_Parameter *iface, LONG attrs)
{
#ifdef __LIBERNT__
    const LONG allowed = DBPARAMFLAGS_ISSIGNED | DBPARAMFLAGS_ISNULLABLE | DBPARAMFLAGS_ISLONG;
#endif
    struct parameter *parameter = impl_from_Parameter( iface );
#ifdef __LIBERNT__
    TRACE("%p, %ld\n", parameter, attrs);

    if (attrs & ~allowed)
        return MAKE_ADO_HRESULT(adErrInvalidArgument);
    parameter->attributes = attrs;
    return S_OK;
#else
    FIXME("%p, %ld\n", parameter, attrs);
    return E_NOTIMPL;
#endif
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
#ifdef __LIBERNT__
    HRESULT hr;
#endif
    TRACE( "%p, %s, %d, %d, %Id, %s, %p\n", iface, debugstr_w(name), type, direction, size,
                    debugstr_variant(&value), obj );

#ifdef __LIBERNT__
    if (!obj) return E_POINTER;
    *obj = NULL;
    if (!valid_parameter_direction(direction) ||
        (type != adEmpty && !valid_parameter_type(type)))
        return MAKE_ADO_HRESULT(adErrInvalidArgument);

#endif
    if (!(parameter = malloc( sizeof(*parameter) ))) return E_OUTOFMEMORY;
    parameter->Parameter_iface.lpVtbl = &parameter_vtbl;
    parameter->ref = 1;
#ifdef __LIBERNT__
    parameter->name = name ? SysAllocStringLen(name, SysStringLen(name)) : NULL;
#else
    parameter->name = SysAllocString(name);
#endif
    parameter->datatype = type;
    parameter->direction = direction;
#ifdef __LIBERNT__
    parameter->precision = 0;
    parameter->scale = 0;
    parameter->attributes = 0;
#endif
    parameter->size = size;
    VariantInit(&parameter->value);
#ifdef __LIBERNT__
    hr = name && !parameter->name ? E_OUTOFMEMORY : parameter_set_value(parameter, &value);
    if (FAILED(hr))
    {
        _Parameter_Release(&parameter->Parameter_iface);
        return hr;
    }
#else
    VariantCopy(&parameter->value, &value);
#endif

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
