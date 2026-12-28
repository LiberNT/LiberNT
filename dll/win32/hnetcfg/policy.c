/*
 * Copyright 2009 Hans Leidekker for CodeWeavers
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
#include <stdio.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "winuser.h"
#include "ole2.h"
#include "netfw.h"
#include "netlistmgr.h"

#include "wine/debug.h"
#include "hnetcfg_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(hnetcfg);

typedef struct fw_policy
{
    INetFwPolicy INetFwPolicy_iface;
    LONG refs;
} fw_policy;

static inline fw_policy *impl_from_INetFwPolicy( INetFwPolicy *iface )
{
    return CONTAINING_RECORD(iface, fw_policy, INetFwPolicy_iface);
}

typedef struct fw_policy2
{
    INetFwPolicy2 INetFwPolicy2_iface;
    INetFwRules   *fw_policy2_rules;
    LONG refs;
} fw_policy2;

static inline fw_policy2 *impl_from_INetFwPolicy2( INetFwPolicy2 *iface )
{
    return CONTAINING_RECORD(iface, fw_policy2, INetFwPolicy2_iface);
}

static ULONG WINAPI fw_policy_AddRef(
    INetFwPolicy *iface )
{
    fw_policy *fw_policy = impl_from_INetFwPolicy( iface );
    return InterlockedIncrement( &fw_policy->refs );
}

static ULONG WINAPI fw_policy_Release(
    INetFwPolicy *iface )
{
    fw_policy *fw_policy = impl_from_INetFwPolicy( iface );
    LONG refs = InterlockedDecrement( &fw_policy->refs );
    if (!refs)
    {
        TRACE("destroying %p\n", fw_policy);
        free( fw_policy );
    }
    return refs;
}

static HRESULT WINAPI fw_policy_QueryInterface(
    INetFwPolicy *iface,
    REFIID riid,
    void **ppvObject )
{
    fw_policy *This = impl_from_INetFwPolicy( iface );

    TRACE("%p %s %p\n", This, debugstr_guid( riid ), ppvObject );

    if ( IsEqualGUID( riid, &IID_INetFwPolicy ) ||
         IsEqualGUID( riid, &IID_IDispatch ) ||
         IsEqualGUID( riid, &IID_IUnknown ) )
    {
        *ppvObject = iface;
    }
    else
    {
        FIXME("interface %s not implemented\n", debugstr_guid(riid));
        return E_NOINTERFACE;
    }
    INetFwPolicy_AddRef( iface );
    return S_OK;
}

static HRESULT WINAPI fw_policy_GetTypeInfoCount(
    INetFwPolicy *iface,
    UINT *pctinfo )
{
    fw_policy *This = impl_from_INetFwPolicy( iface );

    TRACE("%p %p\n", This, pctinfo);
    *pctinfo = 1;
    return S_OK;
}

static HRESULT WINAPI fw_policy_GetTypeInfo(
    INetFwPolicy *iface,
    UINT iTInfo,
    LCID lcid,
    ITypeInfo **ppTInfo )
{
    fw_policy *This = impl_from_INetFwPolicy( iface );

    TRACE("%p %u %lu %p\n", This, iTInfo, lcid, ppTInfo);
    return get_typeinfo( INetFwPolicy_tid, ppTInfo );
}

static HRESULT WINAPI fw_policy_GetIDsOfNames(
    INetFwPolicy *iface,
    REFIID riid,
    LPOLESTR *rgszNames,
    UINT cNames,
    LCID lcid,
    DISPID *rgDispId )
{
    fw_policy *This = impl_from_INetFwPolicy( iface );
    ITypeInfo *typeinfo;
    HRESULT hr;

    TRACE("%p %s %p %u %lu %p\n", This, debugstr_guid(riid), rgszNames, cNames, lcid, rgDispId);

    hr = get_typeinfo( INetFwPolicy_tid, &typeinfo );
    if (SUCCEEDED(hr))
    {
        hr = ITypeInfo_GetIDsOfNames( typeinfo, rgszNames, cNames, rgDispId );
        ITypeInfo_Release( typeinfo );
    }
    return hr;
}

static HRESULT WINAPI fw_policy_Invoke(
    INetFwPolicy *iface,
    DISPID dispIdMember,
    REFIID riid,
    LCID lcid,
    WORD wFlags,
    DISPPARAMS *pDispParams,
    VARIANT *pVarResult,
    EXCEPINFO *pExcepInfo,
    UINT *puArgErr )
{
    fw_policy *This = impl_from_INetFwPolicy( iface );
    ITypeInfo *typeinfo;
    HRESULT hr;

    TRACE("%p %ld %s %ld %d %p %p %p %p\n", This, dispIdMember, debugstr_guid(riid),
          lcid, wFlags, pDispParams, pVarResult, pExcepInfo, puArgErr);

    hr = get_typeinfo( INetFwPolicy_tid, &typeinfo );
    if (SUCCEEDED(hr))
    {
        hr = ITypeInfo_Invoke( typeinfo, &This->INetFwPolicy_iface, dispIdMember,
                               wFlags, pDispParams, pVarResult, pExcepInfo, puArgErr );
        ITypeInfo_Release( typeinfo );
    }
    return hr;
}

static HRESULT WINAPI fw_policy_get_CurrentProfile(
    INetFwPolicy *iface,
    INetFwProfile **profile )
{
    fw_policy *This = impl_from_INetFwPolicy( iface );

    TRACE("%p, %p\n", This, profile);
    return NetFwProfile_create( NULL, (void **)profile );
}

static HRESULT WINAPI fw_policy_GetProfileByType(
    INetFwPolicy *iface,
    NET_FW_PROFILE_TYPE profileType,
    INetFwProfile **profile )
{
    fw_policy *This = impl_from_INetFwPolicy( iface );

    FIXME("%p, %u, %p\n", This, profileType, profile);
    return E_NOTIMPL;
}

static const struct INetFwPolicyVtbl fw_policy_vtbl =
{
    fw_policy_QueryInterface,
    fw_policy_AddRef,
    fw_policy_Release,
    fw_policy_GetTypeInfoCount,
    fw_policy_GetTypeInfo,
    fw_policy_GetIDsOfNames,
    fw_policy_Invoke,
    fw_policy_get_CurrentProfile,
    fw_policy_GetProfileByType
};

HRESULT NetFwPolicy_create( IUnknown *pUnkOuter, LPVOID *ppObj )
{
    fw_policy *fp;

    TRACE("(%p,%p)\n", pUnkOuter, ppObj);

    fp = malloc( sizeof(*fp) );
    if (!fp) return E_OUTOFMEMORY;

    fp->INetFwPolicy_iface.lpVtbl = &fw_policy_vtbl;
    fp->refs = 1;

    *ppObj = &fp->INetFwPolicy_iface;

    TRACE("returning iface %p\n", *ppObj);
    return S_OK;
}

static HRESULT WINAPI fwpolicy2_QueryInterface(INetFwPolicy2 *iface, REFIID riid, void **out)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );

    TRACE("%p %s %p\n", This, debugstr_guid( riid ), out );

    if ( IsEqualGUID( riid, &IID_INetFwPolicy2 ) ||
         IsEqualGUID( riid, &IID_IDispatch ) ||
         IsEqualGUID( riid, &IID_IUnknown ) )
    {
        *out = iface;
    }
    else if( IsEqualGUID( riid, &IID_INetFwRules ) )
    {
        TRACE("INetFwRules not supported\n");
        return E_NOINTERFACE;
    }
    else
    {
        FIXME("interface %s not implemented\n", debugstr_guid(riid));
        return E_NOINTERFACE;
    }
    INetFwPolicy2_AddRef( iface );
    return S_OK;
}

static ULONG WINAPI fwpolicy2_AddRef(INetFwPolicy2 *iface)
{
    fw_policy2 *fw_policy = impl_from_INetFwPolicy2( iface );
    return InterlockedIncrement( &fw_policy->refs );
}

static ULONG WINAPI fwpolicy2_Release(INetFwPolicy2 *iface)
{
    fw_policy2 *fw_policy = impl_from_INetFwPolicy2( iface );
    LONG refs = InterlockedDecrement( &fw_policy->refs );
    if (!refs)
    {
        INetFwRules_Release(fw_policy->fw_policy2_rules);
        TRACE("destroying %p\n", fw_policy);
        free( fw_policy );
    }
    return refs;
}

static HRESULT WINAPI fwpolicy2_GetTypeInfoCount(INetFwPolicy2 *iface, UINT *pctinfo)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );

    TRACE("%p %p\n", This, pctinfo);
    *pctinfo = 1;
    return S_OK;
}

static HRESULT WINAPI fwpolicy2_GetTypeInfo(INetFwPolicy2 *iface, UINT iTInfo, LCID lcid, ITypeInfo **info)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );

    TRACE("%p %u %lu %p\n", This, iTInfo, lcid, info);
    return get_typeinfo( INetFwPolicy2_tid, info );
}

static HRESULT WINAPI fwpolicy2_GetIDsOfNames(INetFwPolicy2 *iface, REFIID riid, LPOLESTR *rgszNames,
                        UINT cNames, LCID lcid, DISPID *rgDispId)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );
    ITypeInfo *typeinfo;
    HRESULT hr;

    TRACE("%p %s %p %u %lu %p\n", This, debugstr_guid(riid), rgszNames, cNames, lcid, rgDispId);

    hr = get_typeinfo( INetFwPolicy2_tid, &typeinfo );
    if (SUCCEEDED(hr))
    {
        hr = ITypeInfo_GetIDsOfNames( typeinfo, rgszNames, cNames, rgDispId );
        ITypeInfo_Release( typeinfo );
    }
    return hr;
}

static HRESULT WINAPI fwpolicy2_Invoke(INetFwPolicy2 *iface, DISPID dispIdMember, REFIID riid, LCID lcid,
                WORD wFlags, DISPPARAMS *pDispParams, VARIANT *pVarResult, EXCEPINFO *pExcepInfo, UINT *puArgErr)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );
    ITypeInfo *typeinfo;
    HRESULT hr;

    TRACE("%p %ld %s %ld %d %p %p %p %p\n", This, dispIdMember, debugstr_guid(riid),
          lcid, wFlags, pDispParams, pVarResult, pExcepInfo, puArgErr);

    hr = get_typeinfo( INetFwPolicy2_tid, &typeinfo );
    if (SUCCEEDED(hr))
    {
        hr = ITypeInfo_Invoke( typeinfo, &This->INetFwPolicy2_iface, dispIdMember,
                               wFlags, pDispParams, pVarResult, pExcepInfo, puArgErr );
        ITypeInfo_Release( typeinfo );
    }
    return hr;
}

/* The profiles of the connected networks. A system without a network is in the public one. */
static LONG get_current_profiles(void)
{
    INetworkListManager *manager;
    NLM_NETWORK_CATEGORY category;
    IEnumNetworks *networks;
    INetwork *network;
    LONG profiles = 0;

    if (FAILED(CoCreateInstance( &CLSID_NetworkListManager, NULL, CLSCTX_ALL, &IID_INetworkListManager, (void **)&manager )))
        return NET_FW_PROFILE2_PUBLIC;
    if (INetworkListManager_GetNetworks( manager, NLM_ENUM_NETWORK_CONNECTED, &networks ) == S_OK)
    {
        while (IEnumNetworks_Next( networks, 1, &network, NULL ) == S_OK)
        {
            if (FAILED(INetwork_GetCategory( network, &category )) || category == NLM_NETWORK_CATEGORY_PUBLIC)
                profiles |= NET_FW_PROFILE2_PUBLIC;
            else if (category == NLM_NETWORK_CATEGORY_PRIVATE)
                profiles |= NET_FW_PROFILE2_PRIVATE;
            else
                profiles |= NET_FW_PROFILE2_DOMAIN;
            INetwork_Release( network );
        }
        IEnumNetworks_Release( networks );
    }
    INetworkListManager_Release( manager );
    return profiles ? profiles : NET_FW_PROFILE2_PUBLIC;
}

static HRESULT WINAPI fwpolicy2_get_CurrentProfileTypes(INetFwPolicy2 *iface, LONG *profile)
{
    TRACE("%p %p\n", iface, profile);

    if (!profile) return E_POINTER;
    *profile = get_current_profiles();
    return S_OK;
}

static HRESULT WINAPI fwpolicy2_get_FirewallEnabled(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, VARIANT_BOOL *enabled)
{
    DWORD value;
    HRESULT hr;

    TRACE("%p %d %p\n", iface, profileType, enabled);

    if (!enabled) return E_POINTER;
    hr = GetProfileSetting( profileType, L"EnableFirewall", TRUE, &value );
    if (SUCCEEDED(hr)) *enabled = value ? VARIANT_TRUE : VARIANT_FALSE;
    return hr;
}

static HRESULT WINAPI fwpolicy2_put_FirewallEnabled(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, VARIANT_BOOL enabled)
{
    TRACE("%p %d %d\n", iface, profileType, enabled);

    return PutProfileSetting( profileType, L"EnableFirewall", enabled != VARIANT_FALSE );
}

static HRESULT WINAPI fwpolicy2_get_ExcludedInterfaces(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, VARIANT *interfaces)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );

    FIXME("%p %d %p\n", This, profileType, interfaces);
    return E_NOTIMPL;
}

static HRESULT WINAPI fwpolicy2_put_ExcludedInterfaces(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, VARIANT interfaces)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );
    FIXME("%p %d\n", This, profileType);
    return E_NOTIMPL;
}

static HRESULT WINAPI fwpolicy2_get_BlockAllInboundTraffic(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, VARIANT_BOOL *block)
{
    DWORD value;
    HRESULT hr;

    TRACE("%p %d %p\n", iface, profileType, block);

    if (!block) return E_POINTER;
    hr = GetProfileSetting( profileType, L"DoNotAllowExceptions", FALSE, &value );
    if (SUCCEEDED(hr)) *block = value ? VARIANT_TRUE : VARIANT_FALSE;
    return hr;
}

static HRESULT WINAPI fwpolicy2_put_BlockAllInboundTraffic(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, VARIANT_BOOL block)
{
    TRACE("%p %d %d\n", iface, profileType, block);

    return PutProfileSetting( profileType, L"DoNotAllowExceptions", block != VARIANT_FALSE );
}

static HRESULT WINAPI fwpolicy2_get_NotificationsDisabled(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, VARIANT_BOOL *disabled)
{
    DWORD value;
    HRESULT hr;

    TRACE("%p %d %p\n", iface, profileType, disabled);

    if (!disabled) return E_POINTER;
    hr = GetProfileSetting( profileType, L"DisableNotifications", FALSE, &value );
    if (SUCCEEDED(hr)) *disabled = value ? VARIANT_TRUE : VARIANT_FALSE;
    return hr;
}

static HRESULT WINAPI fwpolicy2_put_NotificationsDisabled(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, VARIANT_BOOL disabled)
{
    TRACE("%p %d %d\n", iface, profileType, disabled);

    return PutProfileSetting( profileType, L"DisableNotifications", disabled != VARIANT_FALSE );
}

static HRESULT WINAPI fwpolicy2_get_UnicastResponsesToMulticastBroadcastDisabled(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, VARIANT_BOOL *disabled)
{
    DWORD value;
    HRESULT hr;

    TRACE("%p %d %p\n", iface, profileType, disabled);

    if (!disabled) return E_POINTER;
    hr = GetProfileSetting( profileType, L"DisableUnicastResponsesToMulticastBroadcast", FALSE, &value );
    if (SUCCEEDED(hr)) *disabled = value ? VARIANT_TRUE : VARIANT_FALSE;
    return hr;
}

static HRESULT WINAPI fwpolicy2_put_UnicastResponsesToMulticastBroadcastDisabled(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, VARIANT_BOOL disabled)
{
    TRACE("%p %d %d\n", iface, profileType, disabled);

    return PutProfileSetting( profileType, L"DisableUnicastResponsesToMulticastBroadcast", disabled != VARIANT_FALSE );
}

static HRESULT WINAPI fwpolicy2_get_Rules(INetFwPolicy2 *iface, INetFwRules **rules)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );

    TRACE("%p %p\n", This, rules);

    if(!rules)
        return E_POINTER;

    *rules = This->fw_policy2_rules;
    INetFwRules_AddRef(This->fw_policy2_rules);

    return S_OK;
}

#ifdef __LIBERNT__
typedef struct fw_service_restriction
{
    INetFwServiceRestriction INetFwServiceRestriction_iface;
    INetFwRules *rules;
    LONG refs;
} fw_service_restriction;

static inline fw_service_restriction *impl_from_INetFwServiceRestriction( INetFwServiceRestriction *iface )
{
    return CONTAINING_RECORD(iface, fw_service_restriction, INetFwServiceRestriction_iface);
}

static HRESULT WINAPI fw_service_restriction_QueryInterface( INetFwServiceRestriction *iface, REFIID riid, void **object )
{
    fw_service_restriction *This = impl_from_INetFwServiceRestriction( iface );

    TRACE("%p %s %p\n", This, debugstr_guid( riid ), object );

    if ( IsEqualGUID( riid, &IID_INetFwServiceRestriction ) ||
         IsEqualGUID( riid, &IID_IDispatch ) ||
         IsEqualGUID( riid, &IID_IUnknown ) )
    {
        *object = iface;
        INetFwServiceRestriction_AddRef( iface );
        return S_OK;
    }

    FIXME("interface %s not implemented\n", debugstr_guid(riid));
    *object = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI fw_service_restriction_AddRef( INetFwServiceRestriction *iface )
{
    fw_service_restriction *This = impl_from_INetFwServiceRestriction( iface );
    return InterlockedIncrement( &This->refs );
}

static ULONG WINAPI fw_service_restriction_Release( INetFwServiceRestriction *iface )
{
    fw_service_restriction *This = impl_from_INetFwServiceRestriction( iface );
    LONG refs = InterlockedDecrement( &This->refs );

    if (!refs)
    {
        TRACE("destroying %p\n", This);
        INetFwRules_Release( This->rules );
        free( This );
    }
    return refs;
}

static HRESULT WINAPI fw_service_restriction_GetTypeInfoCount( INetFwServiceRestriction *iface, UINT *pctinfo )
{
    fw_service_restriction *This = impl_from_INetFwServiceRestriction( iface );

    FIXME("%p %p\n", This, pctinfo);
    return E_NOTIMPL;
}

static HRESULT WINAPI fw_service_restriction_GetTypeInfo( INetFwServiceRestriction *iface, UINT iTInfo, LCID lcid,
                                                          ITypeInfo **ppTInfo )
{
    fw_service_restriction *This = impl_from_INetFwServiceRestriction( iface );

    FIXME("%p %u %lu %p\n", This, iTInfo, lcid, ppTInfo);
    return E_NOTIMPL;
}

static HRESULT WINAPI fw_service_restriction_GetIDsOfNames( INetFwServiceRestriction *iface, REFIID riid,
                                                            LPOLESTR *rgszNames, UINT cNames, LCID lcid,
                                                            DISPID *rgDispId )
{
    fw_service_restriction *This = impl_from_INetFwServiceRestriction( iface );

    FIXME("%p %s %p %u %lu %p\n", This, debugstr_guid(riid), rgszNames, cNames, lcid, rgDispId);
    return E_NOTIMPL;
}

static HRESULT WINAPI fw_service_restriction_Invoke( INetFwServiceRestriction *iface, DISPID dispIdMember,
                                                     REFIID riid, LCID lcid, WORD wFlags,
                                                     DISPPARAMS *pDispParams, VARIANT *pVarResult,
                                                     EXCEPINFO *pExcepInfo, UINT *puArgErr )
{
    fw_service_restriction *This = impl_from_INetFwServiceRestriction( iface );

    FIXME("%p %ld %s %ld %d %p %p %p %p\n", This, dispIdMember, debugstr_guid(riid),
          lcid, wFlags, pDispParams, pVarResult, pExcepInfo, puArgErr);
    return E_NOTIMPL;
}

static HRESULT WINAPI fw_service_restriction_RestrictService( INetFwServiceRestriction *iface, BSTR serviceName,
                                                              BSTR appName, VARIANT_BOOL restrictService,
                                                              VARIANT_BOOL serviceSidRestricted )
{
    fw_service_restriction *This = impl_from_INetFwServiceRestriction( iface );

    FIXME("%p %s %s %d %d\n", This, debugstr_w(serviceName), debugstr_w(appName), restrictService,
          serviceSidRestricted);
    return E_NOTIMPL;
}

static HRESULT WINAPI fw_service_restriction_ServiceRestricted( INetFwServiceRestriction *iface, BSTR serviceName,
                                                                BSTR appName, VARIANT_BOOL *serviceRestricted )
{
    fw_service_restriction *This = impl_from_INetFwServiceRestriction( iface );

    FIXME("%p %s %s %p\n", This, debugstr_w(serviceName), debugstr_w(appName), serviceRestricted);
    return E_NOTIMPL;
}

static HRESULT WINAPI fw_service_restriction_get_Rules( INetFwServiceRestriction *iface, INetFwRules **rules )
{
    fw_service_restriction *This = impl_from_INetFwServiceRestriction( iface );

    TRACE("%p %p\n", This, rules);

    if (!rules)
        return E_POINTER;

    *rules = This->rules;
    INetFwRules_AddRef( This->rules );
    return S_OK;
}

static const struct INetFwServiceRestrictionVtbl fw_service_restriction_vtbl =
{
    fw_service_restriction_QueryInterface,
    fw_service_restriction_AddRef,
    fw_service_restriction_Release,
    fw_service_restriction_GetTypeInfoCount,
    fw_service_restriction_GetTypeInfo,
    fw_service_restriction_GetIDsOfNames,
    fw_service_restriction_Invoke,
    fw_service_restriction_RestrictService,
    fw_service_restriction_ServiceRestricted,
    fw_service_restriction_get_Rules
};
#endif

static HRESULT WINAPI fwpolicy2_get_ServiceRestriction(INetFwPolicy2 *iface, INetFwServiceRestriction **ServiceRestriction)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );
#ifdef __LIBERNT__
    fw_service_restriction *restriction;

    TRACE("%p %p\n", This, ServiceRestriction);

    if (!ServiceRestriction)
        return E_POINTER;

    if (!(restriction = malloc( sizeof(*restriction) )))
        return E_OUTOFMEMORY;

    if (FAILED(NetFwRules_create( ServiceRulesKey, &restriction->rules )))
    {
        free( restriction );
        return E_OUTOFMEMORY;
    }

    restriction->INetFwServiceRestriction_iface.lpVtbl = &fw_service_restriction_vtbl;
    restriction->refs = 1;
    *ServiceRestriction = &restriction->INetFwServiceRestriction_iface;
    return S_OK;
#else

    FIXME("%p %p\n", This, ServiceRestriction);
    return E_NOTIMPL;
#endif
}

static HRESULT WINAPI fwpolicy2_EnableRuleGroup(INetFwPolicy2 *iface, LONG bitmask, BSTR group, VARIANT_BOOL enable)
{
    TRACE("%p %ld %s %d\n", iface, bitmask, debugstr_w(group), enable);

    return EnableRuleGroup( bitmask, group, enable );
}

static HRESULT WINAPI fwpolicy2_IsRuleGroupEnabled(INetFwPolicy2 *iface, LONG bitmask, BSTR group, VARIANT_BOOL *enabled)
{
    TRACE("%p %ld %s %p\n", iface, bitmask, debugstr_w(group), enabled);

    return QueryRuleGroup( bitmask, group, enabled );
}

static HRESULT WINAPI fwpolicy2_RestoreLocalFirewallDefaults(INetFwPolicy2 *iface)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );

    FIXME("%p\n", This);
    return E_NOTIMPL;
}

static HRESULT WINAPI fwpolicy2_get_DefaultInboundAction(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, NET_FW_ACTION *action)
{
    DWORD value;
    HRESULT hr;

    TRACE("%p %d %p\n", iface, profileType, action);

    if (!action) return E_POINTER;
    /* FIXME: the default is to block, the firewall service allows what no rule names */
    hr = GetProfileSetting( profileType, L"DefaultInboundAction", FALSE, &value );
    if (SUCCEEDED(hr)) *action = value ? NET_FW_ACTION_BLOCK : NET_FW_ACTION_ALLOW;
    return hr;
}

static HRESULT WINAPI fwpolicy2_put_DefaultInboundAction(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, NET_FW_ACTION action)
{
    TRACE("%p %d %d\n", iface, profileType, action);

    if (action != NET_FW_ACTION_BLOCK && action != NET_FW_ACTION_ALLOW) return E_INVALIDARG;
    return PutProfileSetting( profileType, L"DefaultInboundAction", action == NET_FW_ACTION_BLOCK );
}

static HRESULT WINAPI fwpolicy2_get_DefaultOutboundAction(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, NET_FW_ACTION *action)
{
    DWORD value;
    HRESULT hr;

    TRACE("%p %d %p\n", iface, profileType, action);

    if (!action) return E_POINTER;
    hr = GetProfileSetting( profileType, L"DefaultOutboundAction", FALSE, &value );
    if (SUCCEEDED(hr)) *action = value ? NET_FW_ACTION_BLOCK : NET_FW_ACTION_ALLOW;
    return hr;
}

static HRESULT WINAPI fwpolicy2_put_DefaultOutboundAction(INetFwPolicy2 *iface, NET_FW_PROFILE_TYPE2 profileType, NET_FW_ACTION action)
{
    TRACE("%p %d %d\n", iface, profileType, action);

    if (action != NET_FW_ACTION_BLOCK && action != NET_FW_ACTION_ALLOW) return E_INVALIDARG;
    return PutProfileSetting( profileType, L"DefaultOutboundAction", action == NET_FW_ACTION_BLOCK );
}

static HRESULT WINAPI fwpolicy2_get_IsRuleGroupCurrentlyEnabled(INetFwPolicy2 *iface, BSTR group, VARIANT_BOOL *enabled)
{
    TRACE("%p %s %p\n", iface, debugstr_w(group), enabled);

    return QueryRuleGroup( get_current_profiles(), group, enabled );
}

static HRESULT WINAPI fwpolicy2_get_LocalPolicyModifyState(INetFwPolicy2 *iface, NET_FW_MODIFY_STATE *modifyState)
{
    fw_policy2 *This = impl_from_INetFwPolicy2( iface );

#ifdef __LIBERNT__
    TRACE("%p %p\n", This, modifyState);

    if (!modifyState)
        return E_POINTER;
    /* TODO: a group policy or blocked inbound traffic can keep local changes from working */
    *modifyState = NET_FW_MODIFY_STATE_OK;
    return S_OK;
#else
    FIXME("%p %p\n", This, modifyState);
    return E_NOTIMPL;
#endif
}

static const struct INetFwPolicy2Vtbl fw_policy2_vtbl =
{
    fwpolicy2_QueryInterface,
    fwpolicy2_AddRef,
    fwpolicy2_Release,
    fwpolicy2_GetTypeInfoCount,
    fwpolicy2_GetTypeInfo,
    fwpolicy2_GetIDsOfNames,
    fwpolicy2_Invoke,
    fwpolicy2_get_CurrentProfileTypes,
    fwpolicy2_get_FirewallEnabled,
    fwpolicy2_put_FirewallEnabled,
    fwpolicy2_get_ExcludedInterfaces,
    fwpolicy2_put_ExcludedInterfaces,
    fwpolicy2_get_BlockAllInboundTraffic,
    fwpolicy2_put_BlockAllInboundTraffic,
    fwpolicy2_get_NotificationsDisabled,
    fwpolicy2_put_NotificationsDisabled,
    fwpolicy2_get_UnicastResponsesToMulticastBroadcastDisabled,
    fwpolicy2_put_UnicastResponsesToMulticastBroadcastDisabled,
    fwpolicy2_get_Rules,
    fwpolicy2_get_ServiceRestriction,
    fwpolicy2_EnableRuleGroup,
    fwpolicy2_IsRuleGroupEnabled,
    fwpolicy2_RestoreLocalFirewallDefaults,
    fwpolicy2_get_DefaultInboundAction,
    fwpolicy2_put_DefaultInboundAction,
    fwpolicy2_get_DefaultOutboundAction,
    fwpolicy2_put_DefaultOutboundAction,
    fwpolicy2_get_IsRuleGroupCurrentlyEnabled,
    fwpolicy2_get_LocalPolicyModifyState
};

HRESULT NetFwPolicy2_create( IUnknown *outer, void **obj )
{
    fw_policy2 *fp;

    TRACE("(%p,%p)\n", outer, obj);

    fp = malloc( sizeof(*fp) );
    if (!fp) return E_OUTOFMEMORY;

    fp->INetFwPolicy2_iface.lpVtbl = &fw_policy2_vtbl;
    fp->refs = 1;

    *obj = &fp->INetFwPolicy2_iface;

    if (FAILED(NetFwRules_create( FirewallRulesKey, &fp->fw_policy2_rules )))
    {
        free( fp );
        return E_OUTOFMEMORY;
    }

    TRACE("returning iface %p\n", *obj);
    return S_OK;
}
