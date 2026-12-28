/*
 *
 * Copyright 2009 Austin English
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

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "objbase.h"
#include "wbemcli.h"
#include "wbemprov.h"
#include "rpcproxy.h"

#include "wbemprox_private.h"
#ifdef __LIBERNT__
#include "wmirepo.h"
#endif
#include "wine/debug.h"

WINE_DEFAULT_DEBUG_CHANNEL(wbemprox);

struct list *table_list[WBEMPROX_NAMESPACE_LAST];

typedef HRESULT (*fnCreateInstance)( LPVOID *ppObj, REFIID riid );

typedef struct
{
    IClassFactory IClassFactory_iface;
    fnCreateInstance pfnCreateInstance;
} wbemprox_cf;

static inline wbemprox_cf *impl_from_IClassFactory( IClassFactory *iface )
{
    return CONTAINING_RECORD(iface, wbemprox_cf, IClassFactory_iface);
}

static HRESULT WINAPI wbemprox_cf_QueryInterface( IClassFactory *iface, REFIID riid, LPVOID *ppobj )
{
    if (IsEqualGUID(riid, &IID_IUnknown) ||
        IsEqualGUID(riid, &IID_IClassFactory))
    {
        IClassFactory_AddRef( iface );
        *ppobj = iface;
        return S_OK;
    }
    FIXME("interface %s not implemented\n", debugstr_guid(riid));
    return E_NOINTERFACE;
}

static ULONG WINAPI wbemprox_cf_AddRef( IClassFactory *iface )
{
    return 2;
}

static ULONG WINAPI wbemprox_cf_Release( IClassFactory *iface )
{
    return 1;
}

static HRESULT WINAPI wbemprox_cf_CreateInstance( IClassFactory *iface, LPUNKNOWN pOuter,
                                                  REFIID riid, LPVOID *ppobj )
{
    wbemprox_cf *This = impl_from_IClassFactory( iface );

    TRACE("%p %s %p\n", pOuter, debugstr_guid(riid), ppobj);

    *ppobj = NULL;

    if (pOuter)
        return CLASS_E_NOAGGREGATION;

    return This->pfnCreateInstance( ppobj, riid );
}

static HRESULT WINAPI wbemprox_cf_LockServer( IClassFactory *iface, BOOL dolock )
{
    FIXME("(%p)->(%d)\n", iface, dolock);
    return S_OK;
}

static const struct IClassFactoryVtbl wbemprox_cf_vtbl =
{
    wbemprox_cf_QueryInterface,
    wbemprox_cf_AddRef,
    wbemprox_cf_Release,
    wbemprox_cf_CreateInstance,
    wbemprox_cf_LockServer
};

static wbemprox_cf wbem_locator_cf = { { &wbemprox_cf_vtbl }, WbemLocator_create };
static wbemprox_cf wbem_context_cf = { { &wbemprox_cf_vtbl }, WbemContext_create };
static wbemprox_cf wbem_refresher_cf = { { &wbemprox_cf_vtbl }, WbemRefresher_create };
#ifdef __LIBERNT__
static wbemprox_cf wbem_decoupled_registrar_cf = { { &wbemprox_cf_vtbl }, WmiDecoupledRegistrarCreate };
static wbemprox_cf wbem_decoupled_event_provider_cf = { { &wbemprox_cf_vtbl }, WmiDecoupledEventProviderCreate };
static wbemprox_cf wbem_object_proxy_cf = { { &wbemprox_cf_vtbl }, WmiObjectProxyCreate };

static const CLSID proxy_classes[] =
{
    { 0x71285c44, 0x1dc0, 0x11d2, { 0xb5, 0xfb, 0x00, 0x10, 0x4b, 0x70, 0x3e, 0xfd } },
    { 0xd68af00a, 0x29cb, 0x43fa, { 0x85, 0x04, 0xce, 0x99, 0xa9, 0x96, 0xd9, 0xea } },
    { 0x1b1cad8c, 0x2dab, 0x11d2, { 0xb6, 0x04, 0x00, 0x10, 0x4b, 0x70, 0x3e, 0xfd } },
    { 0x7c857801, 0x7381, 0x11cf, { 0x88, 0x4d, 0x00, 0xaa, 0x00, 0x4b, 0x2e, 0x24 } }
};

HRESULT WINAPI WbemproxProxy_DllGetClassObject( REFCLSID, REFIID, void ** );

static BOOL is_proxy_class( REFCLSID clsid )
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(proxy_classes); i++)
        if (IsEqualGUID( clsid, &proxy_classes[i] )) return TRUE;
    return FALSE;
}
#endif

BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID lpvReserved)
{

    switch (fdwReason)
    {
    case DLL_PROCESS_ATTACH:
        DisableThreadLibraryCalls(hinstDLL);
        init_table_list();
        break;
    case DLL_PROCESS_DETACH:
        if (lpvReserved) break;
        free_dynamic_tables();
        break;
    }

    return TRUE;
}

HRESULT WINAPI DllGetClassObject( REFCLSID rclsid, REFIID iid, LPVOID *ppv )
{
    IClassFactory *cf = NULL;

    TRACE("%s %s %p\n", debugstr_guid(rclsid), debugstr_guid(iid), ppv);

    if (IsEqualGUID( rclsid, &CLSID_WbemLocator ) ||
        IsEqualGUID( rclsid, &CLSID_WbemAdministrativeLocator ))
    {
       cf = &wbem_locator_cf.IClassFactory_iface;
    }
    else if (IsEqualGUID( rclsid, &CLSID_WbemContext ))
    {
       cf = &wbem_context_cf.IClassFactory_iface;
    }
    else if (IsEqualGUID( rclsid, &CLSID_WbemRefresher ))
    {
       cf = &wbem_refresher_cf.IClassFactory_iface;
    }
#ifdef __LIBERNT__
    else if (IsEqualGUID( rclsid, &CLSID_WbemDecoupledRegistrar ))
    {
       cf = &wbem_decoupled_registrar_cf.IClassFactory_iface;
    }
    else if (IsEqualGUID( rclsid, &CLSID_WbemDecoupledBasicEventProvider ))
    {
       cf = &wbem_decoupled_event_provider_cf.IClassFactory_iface;
    }
    else if (IsEqualGUID( rclsid, &CLSID_WmiObjectProxy ))
    {
       cf = &wbem_object_proxy_cf.IClassFactory_iface;
    }
    else if (is_proxy_class( rclsid ))
    {
        return WbemproxProxy_DllGetClassObject( &IID_IWbemObjectSink, iid, ppv );
    }
#endif
    if (!cf) return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface( cf, iid, ppv );
}
