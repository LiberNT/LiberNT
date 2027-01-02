/*
 * Copyright 2012 Hans Leidekker for CodeWeavers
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

#define COBJMACROS

#include <stdarg.h>

#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "wbemcli.h"

#include "wine/debug.h"
#include "wbemprox_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(wbemprox);

struct client_security
{
    IClientSecurity IClientSecurity_iface;
};

static inline struct client_security *impl_from_IClientSecurity( IClientSecurity *iface )
{
    return CONTAINING_RECORD( iface, struct client_security, IClientSecurity_iface );
}

static HRESULT WINAPI client_security_QueryInterface(
    IClientSecurity *iface,
    REFIID riid,
    void **ppvObject )
{
    struct client_security *cs = impl_from_IClientSecurity( iface );

    TRACE("%p %s %p\n", cs, debugstr_guid( riid ), ppvObject );

    if ( IsEqualGUID( riid, &IID_IClientSecurity ) ||
         IsEqualGUID( riid, &IID_IUnknown ) )
    {
        *ppvObject = &cs->IClientSecurity_iface;
    }
    else
    {
        FIXME("interface %s not implemented\n", debugstr_guid(riid));
        return E_NOINTERFACE;
    }
    IClientSecurity_AddRef( iface );
    return S_OK;
}

static ULONG WINAPI client_security_AddRef(
    IClientSecurity *iface )
{
    TRACE("%p\n", iface);
    return 2;
}

static ULONG WINAPI client_security_Release(
    IClientSecurity *iface )
{
    TRACE("%p\n", iface);
    return 1;
}

static HRESULT WINAPI client_security_QueryBlanket(
    IClientSecurity *iface,
    IUnknown *pProxy,
    DWORD *pAuthnSvc,
    DWORD *pAuthzSvc,
    OLECHAR **pServerPrincName,
    DWORD *pAuthnLevel,
    DWORD *pImpLevel,
    void **pAuthInfo,
    DWORD *pCapabilities )
{
    static LONG warned;

    if (!InterlockedCompareExchange( &warned, 1, 0 ))
        FIXME("semi-stub.\n");
    else
        TRACE("semi-stub.\n");

    if (pAuthnSvc)
        *pAuthnSvc = RPC_C_AUTHN_NONE;
    if (pAuthzSvc)
        *pAuthzSvc = RPC_C_AUTHZ_NONE;
    if (pServerPrincName)
        *pServerPrincName = NULL;
    if (pAuthnLevel)
        *pAuthnLevel = RPC_C_AUTHN_LEVEL_NONE;
    if (pImpLevel)
        *pImpLevel = RPC_C_IMP_LEVEL_DEFAULT;
    if (pAuthInfo)
        *pAuthInfo = NULL;
    if (pCapabilities)
        *pCapabilities = 0;

    return WBEM_NO_ERROR;
}

static HRESULT WINAPI client_security_SetBlanket(
    IClientSecurity *iface,
    IUnknown *pProxy,
    DWORD AuthnSvc,
    DWORD AuthzSvc,
    OLECHAR *pServerPrincName,
    DWORD AuthnLevel,
    DWORD ImpLevel,
    void *pAuthInfo,
    DWORD Capabilities )
{
    static LONG warned;
    const OLECHAR *princname = (pServerPrincName == COLE_DEFAULT_PRINCIPAL) ?
                               L"<COLE_DEFAULT_PRINCIPAL>" : pServerPrincName;

    if (!InterlockedCompareExchange( &warned, 1, 0 ))
        FIXME( "%p, %p, %lu, %lu, %s, %lu, %lu, %p, %#lx\n", iface, pProxy, AuthnSvc, AuthzSvc,
               debugstr_w(princname), AuthnLevel, ImpLevel, pAuthInfo, Capabilities );
    else
        TRACE( "%p, %p, %lu, %lu, %s, %lu, %lu, %p, %#lx\n", iface, pProxy, AuthnSvc, AuthzSvc,
               debugstr_w(princname), AuthnLevel, ImpLevel, pAuthInfo, Capabilities );
    return WBEM_NO_ERROR;
}

static HRESULT WINAPI client_security_CopyProxy(
    IClientSecurity *iface,
    IUnknown *pProxy,
    IUnknown **ppCopy )
{
    FIXME("\n");
    return WBEM_E_FAILED;
}

static const IClientSecurityVtbl client_security_vtbl =
{
    client_security_QueryInterface,
    client_security_AddRef,
    client_security_Release,
    client_security_QueryBlanket,
    client_security_SetBlanket,
    client_security_CopyProxy
};

IClientSecurity client_security = { &client_security_vtbl };

struct async_header
{
    IWbemObjectSink *sink;
    void (*proc)( struct async_header * );
    HANDLE cancel;
    HANDLE wait;
};

struct async_query
{
    struct async_header hdr;
    enum wbm_namespace ns;
    WCHAR *str;
#ifdef __LIBERNT__
    BOOL is_wql;
#endif
};

static void free_async( struct async_header *async )
{
    if (async->sink) IWbemObjectSink_Release( async->sink );
    CloseHandle( async->cancel );
    CloseHandle( async->wait );
    free( async );
}

static BOOL init_async( struct async_header *async, IWbemObjectSink *sink,
                        void (*proc)(struct async_header *) )
{
    if (!(async->wait = CreateEventW( NULL, FALSE, FALSE, NULL ))) return FALSE;
    if (!(async->cancel = CreateEventW( NULL, FALSE, FALSE, NULL )))
    {
        CloseHandle( async->wait );
        return FALSE;
    }
    async->proc = proc;
    async->sink = sink;
    IWbemObjectSink_AddRef( sink );
    return TRUE;
}

static DWORD CALLBACK async_proc( LPVOID param )
{
    struct async_header *async = param;
    HANDLE wait = async->wait;

    async->proc( async );

    WaitForSingleObject( async->cancel, INFINITE );
    SetEvent( wait );
    return ERROR_SUCCESS;
}

static HRESULT queue_async( struct async_header *async )
{
    if (QueueUserWorkItem( async_proc, async, WT_EXECUTELONGFUNCTION )) return S_OK;
    return HRESULT_FROM_WIN32( GetLastError() );
}

#ifdef __LIBERNT__
#include "wmirepo.h"

const WCHAR *wbemprox_namespace_name( enum wbm_namespace ns )
{
    switch (ns)
    {
    case WBEMPROX_NAMESPACE_CIMV2: return L"cimv2";
    case WBEMPROX_NAMESPACE_MS_WINDOWS_STORAGE: return L"Microsoft\\Windows\\Storage";
    case WBEMPROX_NAMESPACE_STANDARDCIMV2: return L"StandardCimv2";
    case WBEMPROX_NAMESPACE_WMI: return L"wmi";
    default: return L"";
    }
}

static BOOL wbemprox_repository_object( enum wbm_namespace ns, const WCHAR *operation, const WCHAR *path,
                                        IWbemClassObject *object, LONG flags, IWbemClassObject **result, HRESULT *hr )
{
    BOOL handled;

    *hr = WmiBuiltinNamespaceHook( wbemprox_namespace_name( ns ), operation, path, object, flags, result, &handled );
    return handled;
}
#endif

struct wbem_services
{
    IWbemServices IWbemServices_iface;
#ifdef __LIBERNT__
    IClientSecurity IClientSecurity_iface;
#endif
    LONG refs;
    CRITICAL_SECTION cs;
    enum wbm_namespace ns;
    struct async_header *async;
#ifdef __LIBERNT__
    WMI_WATCH **watches;
    UINT watch_count;
#endif
    IWbemContext *context;
};

static inline struct wbem_services *impl_from_IWbemServices( IWbemServices *iface )
{
    return CONTAINING_RECORD( iface, struct wbem_services, IWbemServices_iface );
}

static ULONG WINAPI wbem_services_AddRef(
    IWbemServices *iface )
{
    struct wbem_services *ws = impl_from_IWbemServices( iface );
    return InterlockedIncrement( &ws->refs );
}

static ULONG WINAPI wbem_services_Release(
    IWbemServices *iface )
{
    struct wbem_services *ws = impl_from_IWbemServices( iface );
    LONG refs = InterlockedDecrement( &ws->refs );
    if (!refs)
    {
        TRACE("destroying %p\n", ws);

        EnterCriticalSection( &ws->cs );
        if (ws->async) SetEvent( ws->async->cancel );
        LeaveCriticalSection( &ws->cs );
        if (ws->async)
        {
            WaitForSingleObject( ws->async->wait, INFINITE );
            free_async( ws->async );
        }
#ifdef __LIBERNT__
        while (ws->watch_count) WmiWatchClose( ws->watches[--ws->watch_count] );
        free( ws->watches );
#endif
        ws->cs.DebugInfo->Spare[0] = 0;
        DeleteCriticalSection( &ws->cs );
        if (ws->context)
            IWbemContext_Release( ws->context );
        free( ws );
    }
    return refs;
}

static HRESULT WINAPI wbem_services_QueryInterface(
    IWbemServices *iface,
    REFIID riid,
    void **ppvObject )
{
    struct wbem_services *ws = impl_from_IWbemServices( iface );

    TRACE("%p %s %p\n", ws, debugstr_guid( riid ), ppvObject );

    if ( IsEqualGUID( riid, &IID_IWbemServices ) ||
         IsEqualGUID( riid, &IID_IUnknown ) )
    {
        *ppvObject = &ws->IWbemServices_iface;
    }
    else if ( IsEqualGUID( riid, &IID_IClientSecurity ) )
    {
#ifdef __LIBERNT__
        *ppvObject = &ws->IClientSecurity_iface;
#else
        *ppvObject = &client_security;
        return S_OK;
#endif
    }
    else
    {
        FIXME("interface %s not implemented\n", debugstr_guid(riid));
        return E_NOINTERFACE;
    }
    IWbemServices_AddRef( iface );
    return S_OK;
}

#ifdef __LIBERNT__
static inline struct wbem_services *services_from_IClientSecurity( IClientSecurity *iface )
{
    return CONTAINING_RECORD( iface, struct wbem_services, IClientSecurity_iface );
}

static HRESULT WINAPI services_security_QueryInterface(
    IClientSecurity *iface,
    REFIID riid,
    void **ppvObject )
{
    struct wbem_services *ws = services_from_IClientSecurity( iface );
    return IWbemServices_QueryInterface( &ws->IWbemServices_iface, riid, ppvObject );
}

static ULONG WINAPI services_security_AddRef(
    IClientSecurity *iface )
{
    struct wbem_services *ws = services_from_IClientSecurity( iface );
    return IWbemServices_AddRef( &ws->IWbemServices_iface );
}

static ULONG WINAPI services_security_Release(
    IClientSecurity *iface )
{
    struct wbem_services *ws = services_from_IClientSecurity( iface );
    return IWbemServices_Release( &ws->IWbemServices_iface );
}

static const IClientSecurityVtbl services_security_vtbl =
{
    services_security_QueryInterface,
    services_security_AddRef,
    services_security_Release,
    client_security_QueryBlanket,
    client_security_SetBlanket,
    client_security_CopyProxy
};
#endif

static HRESULT WINAPI wbem_services_OpenNamespace(
    IWbemServices *iface,
    const BSTR strNamespace,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemServices **ppWorkingNamespace,
    IWbemCallResult **ppResult )
{
    struct wbem_services *ws = impl_from_IWbemServices( iface );

    TRACE( "%p, %s, %#lx, %p, %p, %p\n", iface, debugstr_w(strNamespace), lFlags,
           pCtx, ppWorkingNamespace, ppResult );

#ifdef __LIBERNT__
    if (ws->ns != WBEMPROX_NAMESPACE_LAST && strNamespace)
    {
        const WCHAR *parent = wbemprox_namespace_name( ws->ns );
        WCHAR *child;
        HRESULT hr;
        size_t len = wcslen( parent ) + wcslen( strNamespace ) + 2;

        if (!(child = malloc( len * sizeof(WCHAR) ))) return E_OUTOFMEMORY;
        swprintf( child, len, L"%s\\%s", parent, strNamespace );
        hr = WbemServices_create( child, NULL, (void **)ppWorkingNamespace );
        free( child );
        return hr;
    }
#endif
    if (ws->ns != WBEMPROX_NAMESPACE_LAST || !strNamespace)
        return WBEM_E_INVALID_NAMESPACE;

    return WbemServices_create( strNamespace, NULL, (void **)ppWorkingNamespace );
}

static HRESULT WINAPI wbem_services_CancelAsyncCall(
    IWbemServices *iface,
    IWbemObjectSink *pSink )
{
    struct wbem_services *services = impl_from_IWbemServices( iface );
    struct async_header *async;

    TRACE("%p, %p\n", iface, pSink);

    if (!pSink) return WBEM_E_INVALID_PARAMETER;

    EnterCriticalSection( &services->cs );

#ifdef __LIBERNT__
    {
        WMI_WATCH *watch = NULL;
        UINT i;

        for (i = 0; i < services->watch_count && !watch; i++)
        {
            if (!WmiWatchReportsTo( services->watches[i], pSink )) continue;
            watch = services->watches[i];
            services->watches[i] = services->watches[--services->watch_count];
        }
        if (watch)
        {
            LeaveCriticalSection( &services->cs );
            WmiWatchClose( watch );
            return S_OK;
        }
    }
#endif
    if (!(async = services->async))
    {
        LeaveCriticalSection( &services->cs );
        return WBEM_E_INVALID_PARAMETER;
    }
    services->async = NULL;
    SetEvent( async->cancel );

    LeaveCriticalSection( &services->cs );

    WaitForSingleObject( async->wait, INFINITE );
    free_async( async );
    return S_OK;
}

static HRESULT WINAPI wbem_services_QueryObjectSink(
    IWbemServices *iface,
    LONG lFlags,
    IWbemObjectSink **ppResponseHandler )
{
    FIXME("\n");
    return WBEM_E_FAILED;
}

void free_path( struct path *path )
{
    if (!path) return;
    free( path->class );
    free( path->filter );
    free( path );
}

#ifdef __LIBERNT__
static HRESULT convert_path_filter( struct path *path )
{
    const WCHAR *p = path->filter, *end = path->filter + path->filter_len;
    WCHAR *ret, *q;

    if (!(ret = malloc( (2 * path->filter_len + 1) * sizeof(WCHAR) ))) return E_OUTOFMEMORY;
    for (q = ret; p < end; p++)
    {
        if (*p == '\'')
        {
            *q++ = '\"';
            for (p++; p < end && *p != '\''; p++)
            {
                if (*p == '\\' || *p == '\"') *q++ = '\\';
                *q++ = *p;
            }
            *q++ = '\"';
            if (p >= end) break;
        }
        else if (*p == '\"')
        {
            *q++ = *p;
            for (p++; p < end && *p != '\"'; p++)
            {
                if (*p == '\\' && p + 1 < end) *q++ = *p++;
                *q++ = *p;
            }
            if (p >= end) break;
            *q++ = *p;
        }
        else *q++ = *p;
    }
    *q = 0;

    free( path->filter );
    path->filter = ret;
    path->filter_len = q - ret;
    return S_OK;
}
#endif

HRESULT parse_path( const WCHAR *str, struct path **ret )
{
    struct path *path;
    const WCHAR *p = str, *q;
    UINT len;

    if (!(path = calloc( 1, sizeof(*path) ))) return E_OUTOFMEMORY;

    if (*p == '\\')
    {
        static const WCHAR cimv2W[] = L"ROOT\\CIMV2";
        WCHAR server[MAX_COMPUTERNAME_LENGTH+1];
        DWORD server_len = ARRAY_SIZE(server);

        p++;
        if (*p != '\\')
        {
            free( path );
            return WBEM_E_INVALID_OBJECT_PATH;
        }
        p++;

        q = p;
        while (*p && *p != '\\') p++;
        if (!*p)
        {
            free( path );
            return WBEM_E_INVALID_OBJECT_PATH;
        }

        len = p - q;
        if (!GetComputerNameW( server, &server_len ) || server_len != len || wcsnicmp( q, server, server_len ))
        {
            free( path );
            return WBEM_E_NOT_SUPPORTED;
        }

        q = ++p;
        while (*p && *p != ':') p++;
        if (!*p)
        {
            free( path );
            return WBEM_E_INVALID_OBJECT_PATH;
        }

        len = p - q;
        if (len != ARRAY_SIZE(cimv2W) - 1 || wcsnicmp( q, cimv2W, ARRAY_SIZE(cimv2W) - 1 ))
        {
            free( path );
            return WBEM_E_INVALID_NAMESPACE;
        }
        p++;
    }

    q = p;
    while (*p && *p != '.' && *p != '=') p++;

    len = p - q;
    if (!(path->class = malloc( (len + 1) * sizeof(WCHAR) )))
    {
        free( path );
        return E_OUTOFMEMORY;
    }
    memcpy( path->class, q, len * sizeof(WCHAR) );
    path->class[len] = 0;
    path->class_len = len;

    if (p[0] == '.' && p[1])
    {
        q = ++p;
        while (*q) q++;

        len = q - p;
        if (!(path->filter = malloc( (len + 1) * sizeof(WCHAR) )))
        {
            free_path( path );
            return E_OUTOFMEMORY;
        }
        memcpy( path->filter, p, len * sizeof(WCHAR) );
        path->filter[len] = 0;
        path->filter_len = len;
    }
#ifdef __LIBERNT__
    else if (p[0] == '=' && p[1] == '@' && !p[2])
    {
        if (!WmiIsSingleton( path->class ))
        {
            free_path( path );
            return WBEM_E_INVALID_OBJECT_PATH;
        }
        path->singleton = TRUE;
    }
#endif
    else if (p[0] == '=' && p[1])
    {
        WCHAR *key;
        UINT len_key;

        while (*q) q++;
        len = q - p;

        if (!(key = get_first_key_property( WBEMPROX_NAMESPACE_CIMV2, path->class )))
        {
            free_path( path );
            return WBEM_E_INVALID_OBJECT_PATH;
        }
        len_key = wcslen( key );

        if (!(path->filter = malloc( (len + len_key + 1) * sizeof(WCHAR) )))
        {
            free( key );
            free_path( path );
            return E_OUTOFMEMORY;
        }
        wcscpy( path->filter, key );
        memcpy( path->filter + len_key, p, len * sizeof(WCHAR) );
        path->filter_len = len + len_key;
        path->filter[path->filter_len] = 0;
        free( key );
    }
    else if (p[0])
    {
        free_path( path );
        return WBEM_E_INVALID_OBJECT_PATH;
    }

#ifdef __LIBERNT__
    if (path->filter && convert_path_filter( path ) != S_OK)
    {
        free_path( path );
        return E_OUTOFMEMORY;
    }
#endif
    *ret = path;
    return S_OK;
}

WCHAR *query_from_path( const struct path *path )
{
    static const WCHAR selectW[] = L"SELECT * FROM %s WHERE %s";
    static const WCHAR select_allW[] = L"SELECT * FROM ";
    WCHAR *query;
    UINT len;

    if (path->filter)
    {
#ifdef __LIBERNT__
        WCHAR *filter, *out;
        const WCHAR *in;
        BOOL quoted = FALSE;

        if (!(filter = malloc( (path->filter_len * 5 + 1) * sizeof(WCHAR) ))) return NULL;
        for (in = path->filter, out = filter; *in; in++)
        {
            if (*in == '\\' && quoted && in[1])
            {
                *out++ = *in++;
                *out++ = *in;
                continue;
            }
            if (*in == '"') quoted = !quoted;
            if (*in == ',' && !quoted)
            {
                lstrcpyW( out, L" AND " );
                out += 5;
                continue;
            }
            *out++ = *in;
        }
        *out = 0;
        len = path->class_len + lstrlenW( filter ) + ARRAY_SIZE(selectW);
        if (!(query = malloc( len * sizeof(WCHAR) )))
        {
            free( filter );
            return NULL;
        }
        swprintf( query, len, selectW, path->class, filter );
        free( filter );
#else
        len = path->class_len + path->filter_len + ARRAY_SIZE(selectW);
        if (!(query = malloc( len * sizeof(WCHAR) ))) return NULL;
        swprintf( query, len, selectW, path->class, path->filter );
#endif
    }
    else
    {
        len = path->class_len + ARRAY_SIZE(select_allW);
        if (!(query = malloc( len * sizeof(WCHAR) ))) return NULL;
        lstrcpyW( query, select_allW );
        lstrcatW( query, path->class );
    }
    return query;
}

static HRESULT create_instance_enum( enum wbm_namespace ns, const struct path *path, IEnumWbemClassObject **iter )
{
    WCHAR *query;
    HRESULT hr;

    if (!(query = query_from_path( path ))) return E_OUTOFMEMORY;
    hr = exec_query( ns, query, iter );
    free( query );
    return hr;
}

HRESULT get_object( enum wbm_namespace ns, const WCHAR *object_path, IWbemClassObject **obj )
{
    IEnumWbemClassObject *iter;
    struct path *path;
    ULONG count;
    HRESULT hr;

    hr = parse_path( object_path, &path );
    if (hr != S_OK) return hr;

#ifdef __LIBERNT__
    if (!path->filter && !path->singleton)
    {
        hr = WmiGetBuiltinClass( ns, path->class, obj );
        if (hr != WBEM_E_NOT_FOUND || wcsncmp( path->class, L"__", 2 ))
        {
            free_path( path );
            return hr;
        }
    }
#endif
    hr = create_instance_enum( ns, path, &iter );
    if (hr != S_OK)
    {
        free_path( path );
#ifdef __LIBERNT__
        if (hr == WBEM_E_INVALID_QUERY) hr = WBEM_E_INVALID_PARAMETER;
#endif
        return hr;
    }
#ifdef __LIBERNT__
    if (!path->filter && !path->singleton)
    {
        hr = create_class_definition( ns, path->class, iter, obj );
        IEnumWbemClassObject_Release( iter );
        free_path( path );
        return hr;
    }
#endif
    hr = IEnumWbemClassObject_Next( iter, WBEM_INFINITE, 1, obj, &count );
    if (hr == WBEM_S_FALSE)
    {
        hr = WBEM_E_NOT_FOUND;
        *obj = NULL;
    }
    IEnumWbemClassObject_Release( iter );
    free_path( path );
    return hr;
}

static HRESULT WINAPI wbem_services_GetObject(
    IWbemServices *iface,
    const BSTR strObjectPath,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemClassObject **ppObject,
    IWbemCallResult **ppCallResult )
{
    static LONG warned_flags;
    struct wbem_services *services = impl_from_IWbemServices( iface );

    TRACE( "%p, %s, %#lx, %p, %p, %p\n", iface, debugstr_w(strObjectPath), lFlags,
           pCtx, ppObject, ppCallResult );

    if (lFlags && !InterlockedCompareExchange( &warned_flags, 1, 0 ))
        FIXME( "unsupported flags %#lx\n", lFlags );
    else if (lFlags) TRACE( "repeated unsupported flags %#lx\n", lFlags );

#ifdef __LIBERNT__
    {
        IWbemClassObject *object = NULL;
        HRESULT hr;

        if (!strObjectPath || !strObjectPath[0])
        {
            hr = WmiObjectCreateClass( &object );
            if (ppObject) *ppObject = object;
            else if (object) IWbemClassObject_Release( object );
            return hr;
        }
        if (wbemprox_repository_object( services->ns, L"GetObject", strObjectPath, NULL, lFlags, &object, &hr ))
        {
            if (ppObject) *ppObject = object;
            else if (object) IWbemClassObject_Release( object );
            return hr;
        }
    }
    if (ppObject && WmiRepoSystemClass( wbemprox_namespace_name( services->ns ), strObjectPath, ppObject ) == S_OK)
        return S_OK;
#else
    if (!strObjectPath || !strObjectPath[0])
        return create_class_object( services->ns, NULL, NULL, 0, NULL, ppObject );

#endif
    return get_object( services->ns, strObjectPath, ppObject );
}

static HRESULT WINAPI wbem_services_GetObjectAsync(
    IWbemServices *iface,
    const BSTR strObjectPath,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemObjectSink *pResponseHandler )
{
    FIXME("\n");
    return WBEM_E_FAILED;
}

static HRESULT WINAPI wbem_services_PutClass(
    IWbemServices *iface,
    IWbemClassObject *pObject,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemCallResult **ppCallResult )
{
#ifdef __LIBERNT__
    struct wbem_services *services = impl_from_IWbemServices( iface );
    HRESULT hr;

    if (ppCallResult) *ppCallResult = NULL;
    if (wbemprox_repository_object( services->ns, L"PutClass", NULL, pObject, lFlags, NULL, &hr )) return hr;
#endif
    FIXME("\n");
    return WBEM_E_FAILED;
}

static HRESULT WINAPI wbem_services_PutClassAsync(
    IWbemServices *iface,
    IWbemClassObject *pObject,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemObjectSink *pResponseHandler )
{
    FIXME("\n");
    return WBEM_E_FAILED;
}

static HRESULT WINAPI wbem_services_DeleteClass(
    IWbemServices *iface,
    const BSTR strClass,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemCallResult **ppCallResult )
{
#ifdef __LIBERNT__
    struct wbem_services *services = impl_from_IWbemServices( iface );
    HRESULT hr;

    if (ppCallResult) *ppCallResult = NULL;
    if (wbemprox_repository_object( services->ns, L"DeleteClass", strClass, NULL, lFlags, NULL, &hr )) return hr;
#endif
    FIXME("\n");
    return WBEM_E_FAILED;
}

static HRESULT WINAPI wbem_services_DeleteClassAsync(
    IWbemServices *iface,
    const BSTR strClass,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemObjectSink *pResponseHandler )
{
    FIXME("\n");
    return WBEM_E_FAILED;
}

static HRESULT WINAPI wbem_services_CreateClassEnum(
    IWbemServices *iface,
    const BSTR strSuperclass,
    LONG lFlags,
    IWbemContext *pCtx,
    IEnumWbemClassObject **ppEnum )
{
#ifdef __LIBERNT__
    struct wbem_services *services = impl_from_IWbemServices( iface );
    IWbemClassObject **classes;
    ULONG count;
    HRESULT hr;

    TRACE( "%p, %s, %#lx, %p, %p\n", iface, debugstr_w(strSuperclass), lFlags, pCtx, ppEnum );

    if (!ppEnum) return WBEM_E_INVALID_PARAMETER;
    *ppEnum = NULL;
    hr = WmiListClasses( services->ns, strSuperclass, lFlags, &count, &classes );
    if (FAILED( hr )) return hr;
    return WmiEnumCreate( count, classes, ppEnum );
#else
    FIXME("\n");
    return WBEM_E_FAILED;
#endif
}

static HRESULT WINAPI wbem_services_CreateClassEnumAsync(
    IWbemServices *iface,
    const BSTR strSuperclass,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemObjectSink *pResponseHandler )
{
#ifdef __LIBERNT__
    struct wbem_services *services = impl_from_IWbemServices( iface );
    IWbemClassObject **classes = NULL;
    ULONG count = 0;
    HRESULT hr;

    TRACE( "%p, %s, %#lx, %p, %p\n", iface, debugstr_w(strSuperclass), lFlags, pCtx, pResponseHandler );

    if (!pResponseHandler) return WBEM_E_INVALID_PARAMETER;
    hr = WmiListClasses( services->ns, strSuperclass, lFlags, &count, &classes );
    hr = WmiDeliver( pResponseHandler, hr, count, classes );
    WmiFreeObjects( count, classes );
    return hr;
#else
    FIXME("\n");
    return WBEM_E_FAILED;
#endif
}

static HRESULT WINAPI wbem_services_PutInstance(
    IWbemServices *iface,
    IWbemClassObject *pInst,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemCallResult **ppCallResult )
{
#ifdef __LIBERNT__
    struct wbem_services *services = impl_from_IWbemServices( iface );
    HRESULT hr;

    if (ppCallResult) *ppCallResult = NULL;
    if (wbemprox_repository_object( services->ns, L"PutInstance", NULL, pInst, lFlags, NULL, &hr )) return hr;
#endif
    FIXME("\n");
    return WBEM_E_FAILED;
}

static HRESULT WINAPI wbem_services_PutInstanceAsync(
    IWbemServices *iface,
    IWbemClassObject *pInst,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemObjectSink *pResponseHandler )
{
    FIXME("\n");
    return WBEM_E_FAILED;
}

static HRESULT WINAPI wbem_services_DeleteInstance(
    IWbemServices *iface,
    const BSTR strObjectPath,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemCallResult **ppCallResult )
{
#ifdef __LIBERNT__
    struct wbem_services *services = impl_from_IWbemServices( iface );
    HRESULT hr;

    if (ppCallResult) *ppCallResult = NULL;
    if (wbemprox_repository_object( services->ns, L"DeleteInstance", strObjectPath, NULL, lFlags, NULL, &hr ))
        return hr;
#endif
    FIXME("\n");
    return WBEM_E_FAILED;
}

static HRESULT WINAPI wbem_services_DeleteInstanceAsync(
    IWbemServices *iface,
    const BSTR strObjectPath,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemObjectSink *pResponseHandler )
{
    FIXME("\n");
    return WBEM_E_FAILED;
}

static HRESULT WINAPI wbem_services_CreateInstanceEnum(
    IWbemServices *iface,
    const BSTR strClass,
    LONG lFlags,
    IWbemContext *pCtx,
    IEnumWbemClassObject **ppEnum )
{
    static LONG warned_flags;
    struct wbem_services *services = impl_from_IWbemServices( iface );
#ifdef __LIBERNT__
    struct table base;
#endif
    struct path *path;
    HRESULT hr;

    TRACE( "%p, %s, %#lx, %p, %p\n", iface, debugstr_w(strClass), lFlags, pCtx, ppEnum );

    if (lFlags && !InterlockedCompareExchange( &warned_flags, 1, 0 ))
        FIXME( "unsupported flags %#lx\n", lFlags );
    else if (lFlags) TRACE( "repeated unsupported flags %#lx\n", lFlags );

#ifdef __LIBERNT__
    {
        BOOL handled;

        hr = WmiBuiltinNamespaceEnum( wbemprox_namespace_name( services->ns ), L"CreateInstanceEnum", strClass, lFlags,
                                      ppEnum, &handled );
        if (handled) return hr;
    }
#endif
    hr = parse_path( strClass, &path );
    if (hr != S_OK) return hr;

#ifdef __LIBERNT__
    if (lFlags & WBEM_FLAG_SHALLOW && WmiGetAbstractClass( services->ns, path->class, &base ))
        hr = WmiCreateEmptyEnum( services->ns, base.name, ppEnum );
    else
#endif
    hr = create_instance_enum( services->ns, path, ppEnum );
    free_path( path );
    return hr;
}

static HRESULT WINAPI wbem_services_CreateInstanceEnumAsync(
    IWbemServices *iface,
    const BSTR strFilter,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemObjectSink *pResponseHandler )
{
    FIXME("\n");
    return WBEM_E_FAILED;
}

static HRESULT WINAPI wbem_services_ExecQuery(
    IWbemServices *iface,
    const BSTR strQueryLanguage,
    const BSTR strQuery,
    LONG lFlags,
    IWbemContext *pCtx,
    IEnumWbemClassObject **ppEnum )
{
    struct wbem_services *services = impl_from_IWbemServices( iface );

    TRACE( "%p, %s, %s, %#lx, %p, %p\n", iface, debugstr_w(strQueryLanguage),
           debugstr_w(strQuery), lFlags, pCtx, ppEnum );

    if (!strQueryLanguage || !strQuery || !strQuery[0]) return WBEM_E_INVALID_PARAMETER;
    if (wcsicmp( strQueryLanguage, L"WQL" )) return WBEM_E_INVALID_QUERY_TYPE;
#ifdef __LIBERNT__
#ifdef __LIBERNT__
    {
        BOOL handled;
        HRESULT hr = WmiBuiltinNamespaceEnum( wbemprox_namespace_name( services->ns ), L"ExecQuery", strQuery, lFlags,
                                              ppEnum, &handled );
        if (handled) return hr;
        hr = exec_query( services->ns, strQuery, ppEnum );
        return hr == S_OK && !(lFlags & WBEM_FLAG_RETURN_IMMEDIATELY) ? WmiCheckQuery( ppEnum ) : hr;
    }
#else
    return exec_query( services->ns, strQuery, ppEnum );
#endif
#else
#ifdef __LIBERNT__
    {
        BOOL handled;
        HRESULT hr = WmiBuiltinNamespaceEnum( wbemprox_namespace_name( services->ns ), L"ExecQuery", strQuery, lFlags,
                                              ppEnum, &handled );
        if (handled) return hr;
    }
#endif
    return exec_query( services->ns, strQuery, ppEnum );
#endif
}

#ifdef __LIBERNT__
static HRESULT exec_namespace_query( enum wbm_namespace ns, const WCHAR *query, IEnumWbemClassObject **result )
{
    BOOL handled;
    HRESULT hr;

    hr = WmiBuiltinNamespaceEnum( wbemprox_namespace_name( ns ), L"ExecQuery", query, 0, result, &handled );
    return handled ? hr : exec_query( ns, query, result );
}
#endif

static void async_exec_query( struct async_header *hdr )
{
    struct async_query *query = (struct async_query *)hdr;
    IEnumWbemClassObject *result;
    IWbemClassObject *obj;
    ULONG count;
    HRESULT hr;

#ifdef __LIBERNT__
    hr = query->is_wql ? exec_namespace_query( query->ns, query->str, &result ) : WBEM_E_INVALID_QUERY_TYPE;
#else
    hr = exec_query( query->ns, query->str, &result );
#endif
    if (hr == S_OK)
    {
        for (;;)
        {
#ifdef __LIBERNT__
            hr = IEnumWbemClassObject_Next( result, WBEM_INFINITE, 1, &obj, &count );
            if (hr != S_OK) break;
#else
            IEnumWbemClassObject_Next( result, WBEM_INFINITE, 1, &obj, &count );
            if (!count) break;
#endif
            IWbemObjectSink_Indicate( query->hdr.sink, 1, &obj );
            IWbemClassObject_Release( obj );
        }
        IEnumWbemClassObject_Release( result );
#ifdef __LIBERNT__
        if (hr == WBEM_S_FALSE) hr = S_OK;
#endif
    }
    IWbemObjectSink_SetStatus( query->hdr.sink, WBEM_STATUS_COMPLETE, hr, NULL, NULL );
    free( query->str );
}

static HRESULT WINAPI wbem_services_ExecQueryAsync(
    IWbemServices *iface,
    const BSTR strQueryLanguage,
    const BSTR strQuery,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemObjectSink *pResponseHandler )
{
    struct wbem_services *services = impl_from_IWbemServices( iface );
    IWbemObjectSink *sink;
    HRESULT hr = E_OUTOFMEMORY;
    struct async_header *async;
    struct async_query *query;

    TRACE( "%p, %s, %s, %#lx, %p, %p\n", iface, debugstr_w(strQueryLanguage), debugstr_w(strQuery),
           lFlags, pCtx, pResponseHandler );

    if (!pResponseHandler) return WBEM_E_INVALID_PARAMETER;
#ifdef __LIBERNT__
    if (!strQueryLanguage || !strQuery || !strQuery[0]) return WBEM_E_INVALID_PARAMETER;
#endif

    hr = IWbemObjectSink_QueryInterface( pResponseHandler, &IID_IWbemObjectSink, (void **)&sink );
    if (FAILED(hr)) return hr;

    EnterCriticalSection( &services->cs );

    if (services->async)
    {
        FIXME("handle more than one pending async\n");
        hr = WBEM_E_FAILED;
        goto done;
    }
    if (!(query = calloc( 1, sizeof(*query) ))) goto done;
    query->ns = services->ns;
#ifdef __LIBERNT__
    query->is_wql = !wcsicmp( strQueryLanguage, L"WQL" );
#endif
    async = (struct async_header *)query;

    if (!(init_async( async, sink, async_exec_query )))
    {
        free_async( async );
        goto done;
    }
    if (!(query->str = wcsdup( strQuery )))
    {
        free_async( async );
        goto done;
    }
    hr = queue_async( async );
    if (hr == S_OK) services->async = async;
    else
    {
        free( query->str );
        free_async( async );
    }

done:
    LeaveCriticalSection( &services->cs );
    IWbemObjectSink_Release( sink );
    return hr;
}

#ifdef __LIBERNT__
static HRESULT watch_enumerate( ULONG_PTR context, const WCHAR *class, IEnumWbemClassObject **result )
{
    enum wbm_namespace ns = (enum wbm_namespace)context;
    UINT len = wcslen( class ) + ARRAY_SIZE(L"SELECT * FROM ");
    WCHAR *query;
    HRESULT hr;

    if (!(query = malloc( len * sizeof(WCHAR) ))) return E_OUTOFMEMORY;
    swprintf( query, len, L"SELECT * FROM %s", class );
    hr = exec_namespace_query( ns, query, result );
    free( query );
    return hr;
}

static HRESULT add_watch( struct wbem_services *services, const WCHAR *query, IWbemObjectSink *sink )
{
    WMI_WATCH *watch, **watches;
    HRESULT hr;

    hr = WmiWatchCreate( wbemprox_namespace_name( services->ns ), query, watch_enumerate, services->ns, sink, &watch );
    if (hr != S_OK) return hr;

    EnterCriticalSection( &services->cs );
    if ((watches = realloc( services->watches, (services->watch_count + 1) * sizeof(*watches) )))
    {
        services->watches = watches;
        services->watches[services->watch_count++] = watch;
    }
    LeaveCriticalSection( &services->cs );
    if (watches) return S_OK;
    WmiWatchClose( watch );
    return E_OUTOFMEMORY;
}
#endif

static HRESULT WINAPI wbem_services_ExecNotificationQuery(
    IWbemServices *iface,
    const BSTR strQueryLanguage,
    const BSTR strQuery,
    LONG lFlags,
    IWbemContext *pCtx,
    IEnumWbemClassObject **ppEnum )
{
#ifdef __LIBERNT__
#ifdef __LIBERNT__
    struct wbem_services *services = impl_from_IWbemServices( iface );
    HRESULT hr;

    TRACE( "%p, %s, %s, %#lx, %p, %p\n", iface, debugstr_w(strQueryLanguage), debugstr_w(strQuery),
           lFlags, pCtx, ppEnum );

    if (!ppEnum) return WBEM_E_INVALID_PARAMETER;
    if (FAILED(hr = WmiCheckEventQuery( iface, strQueryLanguage, strQuery ))) return hr;
    return WmiEventEnumCreate( wbemprox_namespace_name( services->ns ), strQuery, watch_enumerate, services->ns,
                               ppEnum );
#else
    FIXME("\n");
    return WBEM_E_FAILED;
#endif
#else
#ifdef __LIBERNT__
    struct wbem_services *services = impl_from_IWbemServices( iface );
    HRESULT hr;

    TRACE( "%p, %s, %s, %#lx, %p, %p\n", iface, debugstr_w(strQueryLanguage), debugstr_w(strQuery),
           lFlags, pCtx, ppEnum );

    if (!strQueryLanguage || !strQuery || !strQuery[0] || !ppEnum) return WBEM_E_INVALID_PARAMETER;
    if (wcsicmp( strQueryLanguage, L"WQL" )) return WBEM_E_INVALID_QUERY_TYPE;
    if (FAILED(hr = WmiCheckInstanceEventQuery( strQuery ))) return hr;
    if (hr == S_OK)
        return WmiEventEnumCreate( wbemprox_namespace_name( services->ns ), strQuery, watch_enumerate, services->ns,
                                   ppEnum );
    /* TODO: extrinsic, class and namespace events */
#endif
    FIXME("\n");
    return WBEM_E_FAILED;
#endif
}

static HRESULT WINAPI wbem_services_ExecNotificationQueryAsync(
    IWbemServices *iface,
    const BSTR strQueryLanguage,
    const BSTR strQuery,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemObjectSink *pResponseHandler )
{
    struct wbem_services *services = impl_from_IWbemServices( iface );
#ifdef __LIBERNT__
    HRESULT hr;
#else
    IWbemObjectSink *sink;
    HRESULT hr = E_OUTOFMEMORY;
    struct async_header *async;
    struct async_query *query;
#endif

    TRACE( "%p, %s, %s, %#lx, %p, %p\n", iface, debugstr_w(strQueryLanguage), debugstr_w(strQuery),
           lFlags, pCtx, pResponseHandler );

    if (!pResponseHandler) return WBEM_E_INVALID_PARAMETER;
#ifdef __LIBERNT__
    if (FAILED(hr = WmiCheckEventQuery( iface, strQueryLanguage, strQuery ))) return hr;
    return add_watch( services, strQuery, pResponseHandler );
#else
#ifdef __LIBERNT__
    if (strQuery && WmiCheckInstanceEventQuery( strQuery ) == S_OK) return add_watch( services, strQuery, pResponseHandler );
#endif

    hr = IWbemObjectSink_QueryInterface( pResponseHandler, &IID_IWbemObjectSink, (void **)&sink );
    if (FAILED(hr)) return hr;

    EnterCriticalSection( &services->cs );

    if (services->async)
    {
        FIXME("handle more than one pending async\n");
        hr = WBEM_E_FAILED;
        goto done;
    }
    if (!(query = calloc( 1, sizeof(*query) ))) goto done;
    async = (struct async_header *)query;

    if (!(init_async( async, sink, async_exec_query )))
    {
        free_async( async );
        goto done;
    }
    if (!(query->str = wcsdup( strQuery )))
    {
        free_async( async );
        goto done;
    }
    hr = queue_async( async );
    if (hr == S_OK) services->async = async;
    else
    {
        free( query->str );
        free_async( async );
    }

done:
    LeaveCriticalSection( &services->cs );
    IWbemObjectSink_Release( sink );
    return hr;
#endif
}

static HRESULT WINAPI wbem_services_ExecMethod(
    IWbemServices *iface,
    const BSTR strObjectPath,
    const BSTR strMethodName,
    LONG lFlags,
    IWbemContext *context,
    IWbemClassObject *pInParams,
    IWbemClassObject **ppOutParams,
    IWbemCallResult **ppCallResult )
{
    struct wbem_services *services = impl_from_IWbemServices( iface );
    IEnumWbemClassObject *result = NULL;
    IWbemClassObject *obj = NULL;
    struct query *query = NULL;
    struct path *path;
    WCHAR *str;
    class_method *func;
    struct table *table;
    HRESULT hr;

    TRACE( "%p, %s, %s, %#lx, %p, %p, %p, %p\n", iface, debugstr_w(strObjectPath),
           debugstr_w(strMethodName), lFlags, context, pInParams, ppOutParams, ppCallResult );

    if (lFlags) FIXME( "flags %#lx not supported\n", lFlags );

    if ((hr = parse_path( strObjectPath, &path )) != S_OK) return hr;
    if (!(str = query_from_path( path )))
    {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    if (!(query = create_query( services->ns )))
    {
        hr = E_OUTOFMEMORY;
        goto done;
    }
    hr = parse_query( services->ns, str, &query->view, &query->mem );
    if (hr != S_OK) goto done;

    hr = execute_view( query->view );
    if (hr != S_OK) goto done;

    hr = EnumWbemClassObject_create( query, (void **)&result );
    if (hr != S_OK) goto done;

    table = get_view_table( query->view, 0 );
    hr = create_class_object( services->ns, table->name, result, 0, NULL, &obj );
    if (hr != S_OK) goto done;

#ifdef __LIBERNT__
    hr = WmiCheckMethodTarget( table->name, strMethodName, path->filter || path->singleton, query->view->result_count );
    if (hr != S_OK) goto done;

#endif
    hr = get_method( table, strMethodName, &func );
    if (hr != S_OK) goto done;

    hr = func( obj, context ? context : services->context, pInParams, ppOutParams );
#ifdef __LIBERNT__
    if (hr == S_OK && ppOutParams) hr = WmiCompleteMethodResult( services->ns, table->name, strMethodName, ppOutParams );
#endif

done:
    if (result) IEnumWbemClassObject_Release( result );
    if (obj) IWbemClassObject_Release( obj );
    free_query( query );
    free_path( path );
    free( str );
    return hr;
}

static HRESULT WINAPI wbem_services_ExecMethodAsync(
    IWbemServices *iface,
    const BSTR strObjectPath,
    const BSTR strMethodName,
    LONG lFlags,
    IWbemContext *pCtx,
    IWbemClassObject *pInParams,
    IWbemObjectSink *pResponseHandler )
{
    FIXME("\n");
    return WBEM_E_FAILED;
}

static const IWbemServicesVtbl wbem_services_vtbl =
{
    wbem_services_QueryInterface,
    wbem_services_AddRef,
    wbem_services_Release,
    wbem_services_OpenNamespace,
    wbem_services_CancelAsyncCall,
    wbem_services_QueryObjectSink,
    wbem_services_GetObject,
    wbem_services_GetObjectAsync,
    wbem_services_PutClass,
    wbem_services_PutClassAsync,
    wbem_services_DeleteClass,
    wbem_services_DeleteClassAsync,
    wbem_services_CreateClassEnum,
    wbem_services_CreateClassEnumAsync,
    wbem_services_PutInstance,
    wbem_services_PutInstanceAsync,
    wbem_services_DeleteInstance,
    wbem_services_DeleteInstanceAsync,
    wbem_services_CreateInstanceEnum,
    wbem_services_CreateInstanceEnumAsync,
    wbem_services_ExecQuery,
    wbem_services_ExecQueryAsync,
    wbem_services_ExecNotificationQuery,
    wbem_services_ExecNotificationQueryAsync,
    wbem_services_ExecMethod,
    wbem_services_ExecMethodAsync
};

HRESULT WbemServices_create( const WCHAR *namespace, IWbemContext *context, LPVOID *ppObj )
{
    struct wbem_services *ws;
    enum wbm_namespace ns;

    TRACE("namespace %s, context %p, ppObj %p.\n", debugstr_w(namespace), context, ppObj);

    if (!namespace)
        ns = WBEMPROX_NAMESPACE_LAST;
    else if ((ns = get_namespace_from_string( namespace )) == WBEMPROX_NAMESPACE_LAST)
#ifdef __LIBERNT__
        return WmiRepoServicesCreate( namespace, (IWbemServices **)ppObj );
#else
        return WBEM_E_INVALID_NAMESPACE;
#endif

    if (!(ws = calloc( 1, sizeof(*ws) ))) return E_OUTOFMEMORY;

    ws->IWbemServices_iface.lpVtbl = &wbem_services_vtbl;
#ifdef __LIBERNT__
    ws->IClientSecurity_iface.lpVtbl = &services_security_vtbl;
#endif
    ws->refs      = 1;
    ws->ns        = ns;
    InitializeCriticalSectionEx( &ws->cs, 0, RTL_CRITICAL_SECTION_FLAG_FORCE_DEBUG_INFO );
    ws->cs.DebugInfo->Spare[0] = (DWORD_PTR)(__FILE__ ": wbemprox_services.cs");
    if (context)
        IWbemContext_Clone( context, &ws->context );

    *ppObj = &ws->IWbemServices_iface;

    TRACE("returning iface %p\n", *ppObj);
    return S_OK;
}

struct wbem_context_value
{
    struct list entry;
    WCHAR *name;
    VARIANT value;
};

struct wbem_context
{
    IWbemContext IWbemContext_iface;
    LONG refs;
    struct list values;
#ifdef __LIBERNT__
    struct list *cursor;
    BOOL enumerating;
#endif
};

static void wbem_context_delete_values(struct wbem_context *context)
{
    struct wbem_context_value *value, *next;

    LIST_FOR_EACH_ENTRY_SAFE(value, next, &context->values, struct wbem_context_value, entry)
    {
        list_remove( &value->entry );
        VariantClear( &value->value );
        free( value->name );
        free( value );
    }
}

static struct wbem_context *impl_from_IWbemContext( IWbemContext *iface )
{
    return CONTAINING_RECORD( iface, struct wbem_context, IWbemContext_iface );
}

static HRESULT WINAPI wbem_context_QueryInterface(
    IWbemContext *iface,
    REFIID riid,
    void **obj)
{
    TRACE("%p, %s, %p\n", iface, debugstr_guid( riid ), obj );

    if ( IsEqualGUID( riid, &IID_IWbemContext ) ||
         IsEqualGUID( riid, &IID_IUnknown ) )
    {
        *obj = iface;
    }
    else
    {
        FIXME("interface %s not implemented\n", debugstr_guid(riid));
        return E_NOINTERFACE;
    }

    IWbemContext_AddRef( iface );
    return S_OK;
}

static ULONG WINAPI wbem_context_AddRef(
    IWbemContext *iface )
{
    struct wbem_context *context = impl_from_IWbemContext( iface );
    return InterlockedIncrement( &context->refs );
}

static ULONG WINAPI wbem_context_Release(
    IWbemContext *iface )
{
    struct wbem_context *context = impl_from_IWbemContext( iface );
    LONG refs = InterlockedDecrement( &context->refs );

    if (!refs)
    {
        TRACE("destroying %p\n", context);
        wbem_context_delete_values( context );
        free( context );
    }
    return refs;
}

static HRESULT WINAPI wbem_context_Clone(
    IWbemContext *iface,
    IWbemContext **newcopy )
{
    struct wbem_context *context = impl_from_IWbemContext( iface );
    struct wbem_context_value *value;
    IWbemContext *cloned_context = NULL;
    HRESULT hr;

    TRACE("%p, %p\n", iface, newcopy);

    if (SUCCEEDED(hr = WbemContext_create( (void **)&cloned_context, &IID_IWbemContext )))
    {
        LIST_FOR_EACH_ENTRY( value, &context->values, struct wbem_context_value, entry )
        {
            if (FAILED(hr = IWbemContext_SetValue( cloned_context, value->name, 0, &value->value ))) break;
        }
    }

    if (SUCCEEDED(hr))
    {
        *newcopy = cloned_context;
    }
    else
    {
        *newcopy = NULL;
        if (cloned_context) IWbemContext_Release( cloned_context );
    }

    return hr;
}

static HRESULT WINAPI wbem_context_GetNames(
    IWbemContext *iface,
    LONG flags,
    SAFEARRAY **names )
{
    FIXME( "%p, %#lx, %p\n", iface, flags, names );

    return E_NOTIMPL;
}

#ifdef __LIBERNT__
static HRESULT WINAPI wbem_context_BeginEnumeration(
    IWbemContext *iface,
    LONG flags )
{
    struct wbem_context *context = impl_from_IWbemContext( iface );

    TRACE( "%p, %#lx\n", iface, flags );

    if (flags) return WBEM_E_INVALID_PARAMETER;
    context->cursor = list_head( &context->values );
    context->enumerating = TRUE;
    return S_OK;
}

static HRESULT WINAPI wbem_context_Next(
    IWbemContext *iface,
    LONG flags,
    BSTR *name,
    VARIANT *value )
{
    struct wbem_context *context = impl_from_IWbemContext( iface );
    struct wbem_context_value *entry;
    HRESULT hr;

    TRACE( "%p, %#lx, %p, %p\n", iface, flags, name, value );

    if (!context->enumerating) return WBEM_E_UNEXPECTED;
    if (!context->cursor) return WBEM_S_NO_MORE_DATA;

    entry = LIST_ENTRY( context->cursor, struct wbem_context_value, entry );
    if (value)
    {
        VariantInit( value );
        if (FAILED(hr = VariantCopy( value, &entry->value ))) return hr;
    }
    if (name && !(*name = SysAllocString( entry->name )))
    {
        if (value) VariantClear( value );
        return E_OUTOFMEMORY;
    }
    context->cursor = list_next( &context->values, context->cursor );
    return S_OK;
}

static HRESULT WINAPI wbem_context_EndEnumeration(
    IWbemContext *iface )
{
    struct wbem_context *context = impl_from_IWbemContext( iface );

    TRACE( "%p\n", iface );

    context->enumerating = FALSE;
    context->cursor = NULL;
    return S_OK;
}
#else
static HRESULT WINAPI wbem_context_BeginEnumeration(
    IWbemContext *iface,
    LONG flags )
{
    FIXME( "%p, %#lx\n", iface, flags );

    return E_NOTIMPL;
}

static HRESULT WINAPI wbem_context_Next(
    IWbemContext *iface,
    LONG flags,
    BSTR *name,
    VARIANT *value )
{
    FIXME( "%p, %#lx, %p, %p\n", iface, flags, name, value );

    return E_NOTIMPL;
}

static HRESULT WINAPI wbem_context_EndEnumeration(
    IWbemContext *iface )
{
    FIXME("%p\n", iface);

    return E_NOTIMPL;
}
#endif

static struct wbem_context_value *wbem_context_get_value( struct wbem_context *context, const WCHAR *name )
{
    struct wbem_context_value *value;

    LIST_FOR_EACH_ENTRY( value, &context->values, struct wbem_context_value, entry )
    {
        if (!lstrcmpiW( value->name, name )) return value;
    }

    return NULL;
}

static HRESULT WINAPI wbem_context_SetValue(
    IWbemContext *iface,
    LPCWSTR name,
    LONG flags,
    VARIANT *var )
{
    struct wbem_context *context = impl_from_IWbemContext( iface );
    struct wbem_context_value *value;
    HRESULT hr;

    TRACE( "%p, %s, %#lx, %s\n", iface, debugstr_w(name), flags, debugstr_variant(var) );

    if (!name || !var)
        return WBEM_E_INVALID_PARAMETER;

    if ((value = wbem_context_get_value( context, name )))
    {
        VariantClear( &value->value );
        hr = VariantCopy( &value->value, var );
    }
    else
    {
        if (!(value = calloc( 1, sizeof(*value) ))) return E_OUTOFMEMORY;
        if (!(value->name = wcsdup( name )))
        {
            free( value );
            return E_OUTOFMEMORY;
        }
        if (FAILED(hr = VariantCopy( &value->value, var )))
        {
            free( value->name );
            free( value );
            return hr;
        }

        list_add_tail( &context->values, &value->entry );
    }

    return hr;
}

static HRESULT WINAPI wbem_context_GetValue(
    IWbemContext *iface,
    LPCWSTR name,
    LONG flags,
    VARIANT *var )
{
    struct wbem_context *context = impl_from_IWbemContext( iface );
    struct wbem_context_value *value;

    TRACE( "%p, %s, %#lx, %p\n", iface, debugstr_w(name), flags, var );

    if (!name || !var)
        return WBEM_E_INVALID_PARAMETER;

    if (!(value = wbem_context_get_value( context, name )))
        return WBEM_E_NOT_FOUND;

    V_VT(var) = VT_EMPTY;
    return VariantCopy( var, &value->value );
}

static HRESULT WINAPI wbem_context_DeleteValue(
    IWbemContext *iface,
    LPCWSTR name,
    LONG flags )
{
    FIXME( "%p, %s, %#lx\n", iface, debugstr_w(name), flags );

    return E_NOTIMPL;
}

static HRESULT WINAPI wbem_context_DeleteAll(
    IWbemContext *iface )
{
#ifdef __LIBERNT__
    struct wbem_context *context = impl_from_IWbemContext( iface );

    TRACE( "%p\n", iface );

    wbem_context_delete_values( context );
    context->cursor = NULL;
    return S_OK;
#else
    FIXME("%p\n", iface);

    return E_NOTIMPL;
#endif
}

static const IWbemContextVtbl wbem_context_vtbl =
{
    wbem_context_QueryInterface,
    wbem_context_AddRef,
    wbem_context_Release,
    wbem_context_Clone,
    wbem_context_GetNames,
    wbem_context_BeginEnumeration,
    wbem_context_Next,
    wbem_context_EndEnumeration,
    wbem_context_SetValue,
    wbem_context_GetValue,
    wbem_context_DeleteValue,
    wbem_context_DeleteAll,
};

HRESULT WbemContext_create( void **obj, REFIID riid )
{
    struct wbem_context *context;

    TRACE("(%p)\n", obj);

    if ( !IsEqualGUID( riid, &IID_IWbemContext ) &&
         !IsEqualGUID( riid, &IID_IUnknown ) )
        return E_NOINTERFACE;

    if (!(context = malloc( sizeof(*context) ))) return E_OUTOFMEMORY;

    context->IWbemContext_iface.lpVtbl = &wbem_context_vtbl;
    context->refs = 1;
    list_init(&context->values);
#ifdef __LIBERNT__
    context->cursor = NULL;
    context->enumerating = FALSE;
#endif

    *obj = &context->IWbemContext_iface;

    TRACE("returning iface %p\n", *obj);
    return S_OK;
}
