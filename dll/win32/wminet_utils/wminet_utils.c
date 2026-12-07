/*
 * PROJECT:     LiberNT WMI .NET Utilities
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Helpers that System.Management calls to use WMI
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#define COBJMACROS
#define CONST_VTABLE
#include <assert.h>
#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <objbase.h>
#include <oleauto.h>
#include <initguid.h>
#include <wbemcli.h>
#include <wine/debug.h>

WINE_DEFAULT_DEBUG_CHANNEL(wminet_utils);

typedef struct IWmiEventSource IWmiEventSource;

typedef struct IWmiEventSourceVtbl
{
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(IWmiEventSource *This, REFIID Iid, void **Object);
    ULONG (STDMETHODCALLTYPE *AddRef)(IWmiEventSource *This);
    ULONG (STDMETHODCALLTYPE *Release)(IWmiEventSource *This);
    HRESULT (STDMETHODCALLTYPE *Indicate)(IWmiEventSource *This, IWbemClassObject *Object);
    HRESULT (STDMETHODCALLTYPE *SetStatus)(IWmiEventSource *This, LONG Flags, HRESULT Result, BSTR Param,
                                           IWbemClassObject *ObjParam);
} IWmiEventSourceVtbl;

struct IWmiEventSource
{
    const IWmiEventSourceVtbl *lpVtbl;
};

static const IID IID_IWmiEventSource = { 0x87a5ad68, 0xa38a, 0x43ef, { 0xac, 0xa9, 0xef, 0xe9, 0x10, 0xe5, 0xd2, 0x4c } };

static LONG AllowManagedObjectQI;

typedef enum _WRAPPER_KIND
{
    WrapperServices,
    WrapperEnum,
    WrapperCallResult,
    WrapperErrorInfo,
} WRAPPER_KIND;

typedef struct _WRAPPER
{
    IUnknown IUnknown_iface;
    LONG Ref;
    WRAPPER_KIND Kind;
    IUnknown *Object;
} WRAPPER;

typedef struct _TEAROFF
{
    union
    {
        IUnknown IUnknown_iface;
        IWbemServices IWbemServices_iface;
        IEnumWbemClassObject IEnumWbemClassObject_iface;
        IWbemCallResult IWbemCallResult_iface;
        IClientSecurity IClientSecurity_iface;
        IErrorInfo IErrorInfo_iface;
    };
    LONG Ref;
    WRAPPER *Wrapper;
    IUnknown *Target;
} TEAROFF;

static const IWbemServicesVtbl ServicesTearoffVtbl;
static const IEnumWbemClassObjectVtbl EnumTearoffVtbl;
static const IWbemCallResultVtbl CallResultTearoffVtbl;
static const IClientSecurityVtbl SecurityTearoffVtbl;
static const IErrorInfoVtbl ErrorInfoTearoffVtbl;

static BOOL
IsManagedObjectQIAllowed(void)
{
    return InterlockedCompareExchange(&AllowManagedObjectQI, 0, 0) != 0;
}

static const IID *
PrimaryIid(WRAPPER_KIND Kind)
{
    switch (Kind)
    {
        case WrapperServices:
            return &IID_IWbemServices;
        case WrapperEnum:
            return &IID_IEnumWbemClassObject;
        case WrapperCallResult:
            return &IID_IWbemCallResult;
        case WrapperErrorInfo:
            return &IID_IErrorInfo;
    }
    assert(FALSE);
    return &IID_NULL;
}

static const void *
TearoffVtbl(REFIID Iid)
{
    if (IsEqualIID(Iid, &IID_IWbemServices))
        return &ServicesTearoffVtbl;
    if (IsEqualIID(Iid, &IID_IEnumWbemClassObject))
        return &EnumTearoffVtbl;
    if (IsEqualIID(Iid, &IID_IWbemCallResult))
        return &CallResultTearoffVtbl;
    if (IsEqualIID(Iid, &IID_IClientSecurity))
        return &SecurityTearoffVtbl;
    if (IsEqualIID(Iid, &IID_IErrorInfo))
        return &ErrorInfoTearoffVtbl;
    return NULL;
}

static BOOL
IsWrappedIid(WRAPPER_KIND Kind, REFIID Iid)
{
    if (IsEqualIID(Iid, PrimaryIid(Kind)))
        return TRUE;
    return Kind != WrapperErrorInfo && IsEqualIID(Iid, &IID_IClientSecurity);
}

static void
WrapperAddRef(WRAPPER *Wrapper)
{
    LONG Ref = InterlockedIncrement(&Wrapper->Ref);

    assert(Ref > 1);
    (void)Ref;
}

static ULONG
WrapperRelease(WRAPPER *Wrapper)
{
    LONG Ref = InterlockedDecrement(&Wrapper->Ref);

    assert(Ref >= 0);
    if (!Ref)
    {
        assert(Wrapper->Object);
        IUnknown_Release(Wrapper->Object);
        HeapFree(GetProcessHeap(), 0, Wrapper);
    }
    return Ref;
}

static HRESULT
CreateTearoff(WRAPPER *Wrapper, REFIID Iid, IUnknown *Target, TEAROFF **Result)
{
    const void *Vtbl = TearoffVtbl(Iid);
    TEAROFF *Tearoff;

    assert(Vtbl && Target && IsWrappedIid(Wrapper->Kind, Iid));
    Tearoff = HeapAlloc(GetProcessHeap(), 0, sizeof(*Tearoff));
    if (!Tearoff)
        return E_OUTOFMEMORY;
    Tearoff->IUnknown_iface.lpVtbl = Vtbl;
    Tearoff->Ref = 1;
    Tearoff->Wrapper = Wrapper;
    Tearoff->Target = Target;
    WrapperAddRef(Wrapper);
    *Result = Tearoff;
    return S_OK;
}

static HRESULT
WrapperQueryInterface(WRAPPER *Wrapper, REFIID Iid, void **Object)
{
    TEAROFF *Tearoff;
    IUnknown *Target;
    HRESULT hr;

    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (IsEqualIID(Iid, &IID_IUnknown))
    {
        WrapperAddRef(Wrapper);
        *Object = &Wrapper->IUnknown_iface;
        return S_OK;
    }
    if (!IsWrappedIid(Wrapper->Kind, Iid))
    {
        TRACE("%s is not forwarded\n", debugstr_guid(Iid));
        return E_NOINTERFACE;
    }
    hr = IUnknown_QueryInterface(Wrapper->Object, Iid, (void **)&Target);
    if (FAILED(hr))
        return hr;
    if (!Target)
        return E_NOINTERFACE;
    hr = CreateTearoff(Wrapper, Iid, Target, &Tearoff);
    if (FAILED(hr))
    {
        IUnknown_Release(Target);
        return hr;
    }
    *Object = &Tearoff->IUnknown_iface;
    return S_OK;
}

static inline WRAPPER *
impl_from_IUnknown(IUnknown *iface)
{
    return CONTAINING_RECORD(iface, WRAPPER, IUnknown_iface);
}

static HRESULT STDMETHODCALLTYPE
Wrapper_QueryInterface(IUnknown *iface, REFIID Iid, void **Object)
{
    return WrapperQueryInterface(impl_from_IUnknown(iface), Iid, Object);
}

static ULONG STDMETHODCALLTYPE
Wrapper_AddRef(IUnknown *iface)
{
    WRAPPER *Wrapper = impl_from_IUnknown(iface);
    LONG Ref = InterlockedIncrement(&Wrapper->Ref);

    assert(Ref > 1);
    return Ref;
}

static ULONG STDMETHODCALLTYPE
Wrapper_Release(IUnknown *iface)
{
    return WrapperRelease(impl_from_IUnknown(iface));
}

static const IUnknownVtbl WrapperVtbl =
{
    Wrapper_QueryInterface,
    Wrapper_AddRef,
    Wrapper_Release,
};

static HRESULT
WrapObject(WRAPPER_KIND Kind, IUnknown *Object, void **Result)
{
    TEAROFF *Tearoff;
    WRAPPER *Wrapper;
    HRESULT hr;

    assert(Object && Result);
    *Result = NULL;
    Wrapper = HeapAlloc(GetProcessHeap(), 0, sizeof(*Wrapper));
    if (!Wrapper)
    {
        IUnknown_Release(Object);
        return E_OUTOFMEMORY;
    }
    Wrapper->IUnknown_iface.lpVtbl = &WrapperVtbl;
    Wrapper->Ref = 1;
    Wrapper->Kind = Kind;
    Wrapper->Object = Object;

    IUnknown_AddRef(Object);
    hr = CreateTearoff(Wrapper, PrimaryIid(Kind), Object, &Tearoff);
    if (FAILED(hr))
    {
        IUnknown_Release(Object);
        WrapperRelease(Wrapper);
        return hr;
    }
    WrapperRelease(Wrapper);
    assert(Wrapper->Ref == 1);
    *Result = &Tearoff->IUnknown_iface;
    return S_OK;
}

static HRESULT
TearoffQueryInterface(TEAROFF *Tearoff, REFIID Iid, void **Object)
{
    return WrapperQueryInterface(Tearoff->Wrapper, Iid, Object);
}

static ULONG
TearoffAddRef(TEAROFF *Tearoff)
{
    LONG Ref = InterlockedIncrement(&Tearoff->Ref);

    assert(Ref > 1);
    return Ref;
}

static ULONG
TearoffRelease(TEAROFF *Tearoff)
{
    LONG Ref = InterlockedDecrement(&Tearoff->Ref);

    assert(Ref >= 0);
    if (!Ref)
    {
        IUnknown_Release(Tearoff->Target);
        WrapperRelease(Tearoff->Wrapper);
        HeapFree(GetProcessHeap(), 0, Tearoff);
    }
    return Ref;
}

#define TEAROFF_UNKNOWN(Iface, Prefix) \
    static inline TEAROFF *impl_from_##Iface(Iface *iface) \
    { return CONTAINING_RECORD(iface, TEAROFF, Iface##_iface); } \
    static inline Iface *target_of_##Iface(Iface *iface) \
    { return (Iface *)impl_from_##Iface(iface)->Target; } \
    static HRESULT STDMETHODCALLTYPE Prefix##_QueryInterface(Iface *iface, REFIID Iid, void **Object) \
    { return TearoffQueryInterface(impl_from_##Iface(iface), Iid, Object); } \
    static ULONG STDMETHODCALLTYPE Prefix##_AddRef(Iface *iface) \
    { return TearoffAddRef(impl_from_##Iface(iface)); } \
    static ULONG STDMETHODCALLTYPE Prefix##_Release(Iface *iface) \
    { return TearoffRelease(impl_from_##Iface(iface)); }

TEAROFF_UNKNOWN(IWbemServices, ServicesTearoff)
TEAROFF_UNKNOWN(IEnumWbemClassObject, EnumTearoff)
TEAROFF_UNKNOWN(IWbemCallResult, CallResultTearoff)
TEAROFF_UNKNOWN(IClientSecurity, SecurityTearoff)
TEAROFF_UNKNOWN(IErrorInfo, ErrorInfoTearoff)

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_OpenNamespace(IWbemServices *iface, const BSTR Namespace, LONG Flags, IWbemContext *Context,
                              IWbemServices **WorkingNamespace, IWbemCallResult **Result)
{
    return IWbemServices_OpenNamespace(target_of_IWbemServices(iface), Namespace, Flags, Context, WorkingNamespace,
                                       Result);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_CancelAsyncCall(IWbemServices *iface, IWbemObjectSink *Sink)
{
    return IWbemServices_CancelAsyncCall(target_of_IWbemServices(iface), Sink);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_QueryObjectSink(IWbemServices *iface, LONG Flags, IWbemObjectSink **ResponseHandler)
{
    return IWbemServices_QueryObjectSink(target_of_IWbemServices(iface), Flags, ResponseHandler);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_GetObject(IWbemServices *iface, const BSTR ObjectPath, LONG Flags, IWbemContext *Context,
                          IWbemClassObject **Object, IWbemCallResult **CallResult)
{
    return IWbemServices_GetObject(target_of_IWbemServices(iface), ObjectPath, Flags, Context, Object, CallResult);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_GetObjectAsync(IWbemServices *iface, const BSTR ObjectPath, LONG Flags, IWbemContext *Context,
                               IWbemObjectSink *ResponseHandler)
{
    return IWbemServices_GetObjectAsync(target_of_IWbemServices(iface), ObjectPath, Flags, Context, ResponseHandler);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_PutClass(IWbemServices *iface, IWbemClassObject *Object, LONG Flags, IWbemContext *Context,
                         IWbemCallResult **CallResult)
{
    return IWbemServices_PutClass(target_of_IWbemServices(iface), Object, Flags, Context, CallResult);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_PutClassAsync(IWbemServices *iface, IWbemClassObject *Object, LONG Flags, IWbemContext *Context,
                              IWbemObjectSink *ResponseHandler)
{
    return IWbemServices_PutClassAsync(target_of_IWbemServices(iface), Object, Flags, Context, ResponseHandler);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_DeleteClass(IWbemServices *iface, const BSTR Class, LONG Flags, IWbemContext *Context,
                            IWbemCallResult **CallResult)
{
    return IWbemServices_DeleteClass(target_of_IWbemServices(iface), Class, Flags, Context, CallResult);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_DeleteClassAsync(IWbemServices *iface, const BSTR Class, LONG Flags, IWbemContext *Context,
                                 IWbemObjectSink *ResponseHandler)
{
    return IWbemServices_DeleteClassAsync(target_of_IWbemServices(iface), Class, Flags, Context, ResponseHandler);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_CreateClassEnum(IWbemServices *iface, const BSTR Superclass, LONG Flags, IWbemContext *Context,
                                IEnumWbemClassObject **Enum)
{
    return IWbemServices_CreateClassEnum(target_of_IWbemServices(iface), Superclass, Flags, Context, Enum);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_CreateClassEnumAsync(IWbemServices *iface, const BSTR Superclass, LONG Flags, IWbemContext *Context,
                                     IWbemObjectSink *ResponseHandler)
{
    return IWbemServices_CreateClassEnumAsync(target_of_IWbemServices(iface), Superclass, Flags, Context,
                                              ResponseHandler);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_PutInstance(IWbemServices *iface, IWbemClassObject *Instance, LONG Flags, IWbemContext *Context,
                            IWbemCallResult **CallResult)
{
    return IWbemServices_PutInstance(target_of_IWbemServices(iface), Instance, Flags, Context, CallResult);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_PutInstanceAsync(IWbemServices *iface, IWbemClassObject *Instance, LONG Flags,
                                 IWbemContext *Context, IWbemObjectSink *ResponseHandler)
{
    return IWbemServices_PutInstanceAsync(target_of_IWbemServices(iface), Instance, Flags, Context, ResponseHandler);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_DeleteInstance(IWbemServices *iface, const BSTR ObjectPath, LONG Flags, IWbemContext *Context,
                               IWbemCallResult **CallResult)
{
    return IWbemServices_DeleteInstance(target_of_IWbemServices(iface), ObjectPath, Flags, Context, CallResult);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_DeleteInstanceAsync(IWbemServices *iface, const BSTR ObjectPath, LONG Flags, IWbemContext *Context,
                                    IWbemObjectSink *ResponseHandler)
{
    return IWbemServices_DeleteInstanceAsync(target_of_IWbemServices(iface), ObjectPath, Flags, Context,
                                             ResponseHandler);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_CreateInstanceEnum(IWbemServices *iface, const BSTR Filter, LONG Flags, IWbemContext *Context,
                                   IEnumWbemClassObject **Enum)
{
    return IWbemServices_CreateInstanceEnum(target_of_IWbemServices(iface), Filter, Flags, Context, Enum);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_CreateInstanceEnumAsync(IWbemServices *iface, const BSTR Filter, LONG Flags, IWbemContext *Context,
                                        IWbemObjectSink *ResponseHandler)
{
    return IWbemServices_CreateInstanceEnumAsync(target_of_IWbemServices(iface), Filter, Flags, Context,
                                                 ResponseHandler);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_ExecQuery(IWbemServices *iface, const BSTR QueryLanguage, const BSTR Query, LONG Flags,
                          IWbemContext *Context, IEnumWbemClassObject **Enum)
{
    return IWbemServices_ExecQuery(target_of_IWbemServices(iface), QueryLanguage, Query, Flags, Context, Enum);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_ExecQueryAsync(IWbemServices *iface, const BSTR QueryLanguage, const BSTR Query, LONG Flags,
                               IWbemContext *Context, IWbemObjectSink *ResponseHandler)
{
    return IWbemServices_ExecQueryAsync(target_of_IWbemServices(iface), QueryLanguage, Query, Flags, Context,
                                        ResponseHandler);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_ExecNotificationQuery(IWbemServices *iface, const BSTR QueryLanguage, const BSTR Query, LONG Flags,
                                      IWbemContext *Context, IEnumWbemClassObject **Enum)
{
    return IWbemServices_ExecNotificationQuery(target_of_IWbemServices(iface), QueryLanguage, Query, Flags, Context,
                                               Enum);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_ExecNotificationQueryAsync(IWbemServices *iface, const BSTR QueryLanguage, const BSTR Query,
                                           LONG Flags, IWbemContext *Context, IWbemObjectSink *ResponseHandler)
{
    return IWbemServices_ExecNotificationQueryAsync(target_of_IWbemServices(iface), QueryLanguage, Query, Flags,
                                                    Context, ResponseHandler);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_ExecMethod(IWbemServices *iface, const BSTR ObjectPath, const BSTR MethodName, LONG Flags,
                           IWbemContext *Context, IWbemClassObject *InParams, IWbemClassObject **OutParams,
                           IWbemCallResult **CallResult)
{
    return IWbemServices_ExecMethod(target_of_IWbemServices(iface), ObjectPath, MethodName, Flags, Context, InParams,
                                    OutParams, CallResult);
}

static HRESULT STDMETHODCALLTYPE
ServicesTearoff_ExecMethodAsync(IWbemServices *iface, const BSTR ObjectPath, const BSTR MethodName, LONG Flags,
                                IWbemContext *Context, IWbemClassObject *InParams, IWbemObjectSink *ResponseHandler)
{
    return IWbemServices_ExecMethodAsync(target_of_IWbemServices(iface), ObjectPath, MethodName, Flags, Context,
                                         InParams, ResponseHandler);
}

static const IWbemServicesVtbl ServicesTearoffVtbl =
{
    ServicesTearoff_QueryInterface,
    ServicesTearoff_AddRef,
    ServicesTearoff_Release,
    ServicesTearoff_OpenNamespace,
    ServicesTearoff_CancelAsyncCall,
    ServicesTearoff_QueryObjectSink,
    ServicesTearoff_GetObject,
    ServicesTearoff_GetObjectAsync,
    ServicesTearoff_PutClass,
    ServicesTearoff_PutClassAsync,
    ServicesTearoff_DeleteClass,
    ServicesTearoff_DeleteClassAsync,
    ServicesTearoff_CreateClassEnum,
    ServicesTearoff_CreateClassEnumAsync,
    ServicesTearoff_PutInstance,
    ServicesTearoff_PutInstanceAsync,
    ServicesTearoff_DeleteInstance,
    ServicesTearoff_DeleteInstanceAsync,
    ServicesTearoff_CreateInstanceEnum,
    ServicesTearoff_CreateInstanceEnumAsync,
    ServicesTearoff_ExecQuery,
    ServicesTearoff_ExecQueryAsync,
    ServicesTearoff_ExecNotificationQuery,
    ServicesTearoff_ExecNotificationQueryAsync,
    ServicesTearoff_ExecMethod,
    ServicesTearoff_ExecMethodAsync,
};

static HRESULT STDMETHODCALLTYPE
EnumTearoff_Reset(IEnumWbemClassObject *iface)
{
    return IEnumWbemClassObject_Reset(target_of_IEnumWbemClassObject(iface));
}

static HRESULT STDMETHODCALLTYPE
EnumTearoff_Next(IEnumWbemClassObject *iface, LONG Timeout, ULONG Count, IWbemClassObject **Objects, ULONG *Returned)
{
    return IEnumWbemClassObject_Next(target_of_IEnumWbemClassObject(iface), Timeout, Count, Objects, Returned);
}

static HRESULT STDMETHODCALLTYPE
EnumTearoff_NextAsync(IEnumWbemClassObject *iface, ULONG Count, IWbemObjectSink *Sink)
{
    return IEnumWbemClassObject_NextAsync(target_of_IEnumWbemClassObject(iface), Count, Sink);
}

static HRESULT STDMETHODCALLTYPE
EnumTearoff_Clone(IEnumWbemClassObject *iface, IEnumWbemClassObject **Copy)
{
    return IEnumWbemClassObject_Clone(target_of_IEnumWbemClassObject(iface), Copy);
}

static HRESULT STDMETHODCALLTYPE
EnumTearoff_Skip(IEnumWbemClassObject *iface, LONG Timeout, ULONG Count)
{
    return IEnumWbemClassObject_Skip(target_of_IEnumWbemClassObject(iface), Timeout, Count);
}

static const IEnumWbemClassObjectVtbl EnumTearoffVtbl =
{
    EnumTearoff_QueryInterface,
    EnumTearoff_AddRef,
    EnumTearoff_Release,
    EnumTearoff_Reset,
    EnumTearoff_Next,
    EnumTearoff_NextAsync,
    EnumTearoff_Clone,
    EnumTearoff_Skip,
};

static HRESULT STDMETHODCALLTYPE
CallResultTearoff_GetResultObject(IWbemCallResult *iface, LONG Timeout, IWbemClassObject **ResultObject)
{
    return IWbemCallResult_GetResultObject(target_of_IWbemCallResult(iface), Timeout, ResultObject);
}

static HRESULT STDMETHODCALLTYPE
CallResultTearoff_GetResultString(IWbemCallResult *iface, LONG Timeout, BSTR *ResultString)
{
    return IWbemCallResult_GetResultString(target_of_IWbemCallResult(iface), Timeout, ResultString);
}

static HRESULT STDMETHODCALLTYPE
CallResultTearoff_GetResultServices(IWbemCallResult *iface, LONG Timeout, IWbemServices **Services)
{
    return IWbemCallResult_GetResultServices(target_of_IWbemCallResult(iface), Timeout, Services);
}

static HRESULT STDMETHODCALLTYPE
CallResultTearoff_GetCallStatus(IWbemCallResult *iface, LONG Timeout, LONG *Status)
{
    return IWbemCallResult_GetCallStatus(target_of_IWbemCallResult(iface), Timeout, Status);
}

static const IWbemCallResultVtbl CallResultTearoffVtbl =
{
    CallResultTearoff_QueryInterface,
    CallResultTearoff_AddRef,
    CallResultTearoff_Release,
    CallResultTearoff_GetResultObject,
    CallResultTearoff_GetResultString,
    CallResultTearoff_GetResultServices,
    CallResultTearoff_GetCallStatus,
};

static HRESULT STDMETHODCALLTYPE
SecurityTearoff_QueryBlanket(IClientSecurity *iface, IUnknown *Proxy, DWORD *AuthnSvc, DWORD *AuthzSvc,
                             OLECHAR **ServerPrincName, DWORD *AuthnLevel, DWORD *ImpLevel, void **AuthInfo,
                             DWORD *Capabilities)
{
    return IClientSecurity_QueryBlanket(target_of_IClientSecurity(iface), Proxy, AuthnSvc, AuthzSvc, ServerPrincName,
                                        AuthnLevel, ImpLevel, AuthInfo, Capabilities);
}

static HRESULT STDMETHODCALLTYPE
SecurityTearoff_SetBlanket(IClientSecurity *iface, IUnknown *Proxy, DWORD AuthnSvc, DWORD AuthzSvc,
                           OLECHAR *ServerPrincName, DWORD AuthnLevel, DWORD ImpLevel, void *AuthInfo,
                           DWORD Capabilities)
{
    return IClientSecurity_SetBlanket(target_of_IClientSecurity(iface), Proxy, AuthnSvc, AuthzSvc, ServerPrincName,
                                      AuthnLevel, ImpLevel, AuthInfo, Capabilities);
}

static HRESULT STDMETHODCALLTYPE
SecurityTearoff_CopyProxy(IClientSecurity *iface, IUnknown *Proxy, IUnknown **Copy)
{
    return IClientSecurity_CopyProxy(target_of_IClientSecurity(iface), Proxy, Copy);
}

static const IClientSecurityVtbl SecurityTearoffVtbl =
{
    SecurityTearoff_QueryInterface,
    SecurityTearoff_AddRef,
    SecurityTearoff_Release,
    SecurityTearoff_QueryBlanket,
    SecurityTearoff_SetBlanket,
    SecurityTearoff_CopyProxy,
};

static HRESULT STDMETHODCALLTYPE
ErrorInfoTearoff_GetGUID(IErrorInfo *iface, GUID *Guid)
{
    return IErrorInfo_GetGUID(target_of_IErrorInfo(iface), Guid);
}

static HRESULT STDMETHODCALLTYPE
ErrorInfoTearoff_GetSource(IErrorInfo *iface, BSTR *Source)
{
    return IErrorInfo_GetSource(target_of_IErrorInfo(iface), Source);
}

static HRESULT STDMETHODCALLTYPE
ErrorInfoTearoff_GetDescription(IErrorInfo *iface, BSTR *Description)
{
    return IErrorInfo_GetDescription(target_of_IErrorInfo(iface), Description);
}

static HRESULT STDMETHODCALLTYPE
ErrorInfoTearoff_GetHelpFile(IErrorInfo *iface, BSTR *HelpFile)
{
    return IErrorInfo_GetHelpFile(target_of_IErrorInfo(iface), HelpFile);
}

static HRESULT STDMETHODCALLTYPE
ErrorInfoTearoff_GetHelpContext(IErrorInfo *iface, DWORD *HelpContext)
{
    return IErrorInfo_GetHelpContext(target_of_IErrorInfo(iface), HelpContext);
}

static const IErrorInfoVtbl ErrorInfoTearoffVtbl =
{
    ErrorInfoTearoff_QueryInterface,
    ErrorInfoTearoff_AddRef,
    ErrorInfoTearoff_Release,
    ErrorInfoTearoff_GetGUID,
    ErrorInfoTearoff_GetSource,
    ErrorInfoTearoff_GetDescription,
    ErrorInfoTearoff_GetHelpFile,
    ErrorInfoTearoff_GetHelpContext,
};

static HRESULT
BlessProxy(IUnknown *Proxy, BSTR User, BSTR Password, BSTR Authority, LONG ImpLevel, LONG AuthnLevel)
{
    static const WCHAR NtlmPrefix[] = L"ntlmdomain:";
    static const WCHAR KerberosPrefix[] = L"kerberos:";
    COAUTHIDENTITY Identity;
    OLECHAR *Principal = COLE_DEFAULT_PRINCIPAL;
    WCHAR *AuthorityDomain = NULL, *UserDomain = NULL, *UserName = NULL;
    const WCHAR *Backslash;
    DWORD QueriedSvc = 0, QueriedAuthz = 0, QueriedLevel = 0;
    DWORD AuthnSvc, AuthzSvc, Level, Capabilities;
    BOOL HasUser, HasAuthority, QueryOk = FALSE;
    IUnknown *Unknown;
    HRESULT hr;
    SIZE_T Length;

    if (!Proxy)
        return E_INVALIDARG;

    HasUser = User && User[0];
    HasAuthority = Authority && Authority[0];
    if (HasAuthority)
    {
        if (!_wcsnicmp(Authority, NtlmPrefix, ARRAYSIZE(NtlmPrefix) - 1))
        {
            AuthorityDomain = Authority + ARRAYSIZE(NtlmPrefix) - 1;
            if (!AuthorityDomain[0])
                AuthorityDomain = NULL;
        }
        else if (!_wcsnicmp(Authority, KerberosPrefix, ARRAYSIZE(KerberosPrefix) - 1))
        {
            Principal = Authority + ARRAYSIZE(KerberosPrefix) - 1;
        }
        else
        {
            return E_INVALIDARG;
        }
    }

    if (HasUser)
    {
        Backslash = wcschr(User, L'\\');
        if (Backslash)
        {
            if (AuthorityDomain || (HasAuthority && Principal == COLE_DEFAULT_PRINCIPAL))
                return E_INVALIDARG;
            Length = Backslash - User;
            UserDomain = HeapAlloc(GetProcessHeap(), 0, (Length + 1) * sizeof(WCHAR));
            if (!UserDomain)
                return E_OUTOFMEMORY;
            memcpy(UserDomain, User, Length * sizeof(WCHAR));
            UserDomain[Length] = UNICODE_NULL;
            UserName = Backslash[1] ? (WCHAR *)Backslash + 1 : NULL;
        }
        else
        {
            UserDomain = AuthorityDomain;
            UserName = User;
        }
    }

    if ((!HasUser && !HasAuthority) || AuthnLevel == -1)
        QueryOk = SUCCEEDED(CoQueryProxyBlanket(Proxy, &QueriedSvc, &QueriedAuthz, NULL, &QueriedLevel, NULL, NULL,
                                                NULL));

    if (HasUser || HasAuthority)
    {
        AuthnSvc = RPC_C_AUTHN_GSS_NEGOTIATE;
        AuthzSvc = RPC_C_AUTHZ_NONE;
    }
    else if (QueryOk)
    {
        AuthnSvc = QueriedSvc;
        AuthzSvc = QueriedAuthz;
    }
    else
    {
        AuthnSvc = RPC_C_AUTHN_DEFAULT;
        AuthzSvc = RPC_C_AUTHZ_NONE;
    }
    if (AuthnLevel == -1)
        Level = QueryOk ? QueriedLevel : RPC_C_AUTHN_LEVEL_CONNECT;
    else
        Level = AuthnLevel;
    Capabilities = HasUser ? EOAC_NONE : EOAC_STATIC_CLOAKING;

    if (HasUser)
    {
        Identity.User = (USHORT *)UserName;
        Identity.UserLength = UserName ? (ULONG)wcslen(UserName) : 0;
        Identity.Domain = (USHORT *)UserDomain;
        Identity.DomainLength = UserDomain ? (ULONG)wcslen(UserDomain) : 0;
        Identity.Password = (USHORT *)Password;
        Identity.PasswordLength = Password ? (ULONG)wcslen(Password) : 0;
        Identity.Flags = SEC_WINNT_AUTH_IDENTITY_UNICODE;
    }

    hr = IUnknown_QueryInterface(Proxy, &IID_IUnknown, (void **)&Unknown);
    if (SUCCEEDED(hr))
    {
        hr = CoSetProxyBlanket(Proxy, AuthnSvc, AuthzSvc, Principal, Level, ImpLevel, HasUser ? &Identity : NULL,
                               Capabilities);
        if (SUCCEEDED(hr) && HasUser)
            hr = CoSetProxyBlanket(Unknown, AuthnSvc, AuthzSvc, Principal, Level, ImpLevel, &Identity, Capabilities);
        IUnknown_Release(Unknown);
    }

    if (UserDomain != AuthorityDomain)
        HeapFree(GetProcessHeap(), 0, UserDomain);
    if (FAILED(hr))
        TRACE("returning %#lx\n", hr);
    return hr;
}

static HRESULT
ReturnBlessed(WRAPPER_KIND Kind, IUnknown *Object, BSTR User, BSTR Password, BSTR Authority, LONG ImpLevel,
              LONG AuthnLevel, void **Result)
{
    HRESULT hr;

    assert(Object && Result);
    *Result = NULL;
    hr = BlessProxy(Object, User, Password, Authority, ImpLevel, AuthnLevel);
    if (FAILED(hr))
    {
        IUnknown_Release(Object);
        return hr;
    }
    if (IsManagedObjectQIAllowed())
    {
        *Result = Object;
        return S_OK;
    }
    return WrapObject(Kind, Object, Result);
}

HRESULT WINAPI
ResetSecurity(HANDLE Token)
{
    BOOL Success = SetThreadToken(NULL, Token);

    if (Token)
        CloseHandle(Token);
    return Success ? S_OK : E_FAIL;
}

static BOOL
EnableAllPrivileges(HANDLE Token)
{
    TOKEN_PRIVILEGES *Privileges;
    DWORD Size = 0, i, Count = 0;
    BOOL Success = FALSE;

    GetTokenInformation(Token, TokenPrivileges, NULL, 0, &Size);
    if (!Size)
        return FALSE;
    Privileges = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Privileges)
        return FALSE;
    if (GetTokenInformation(Token, TokenPrivileges, Privileges, Size, &Size))
    {
        for (i = 0; i < Privileges->PrivilegeCount; i++)
        {
            if (Privileges->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED)
                continue;
            Privileges->Privileges[Count].Luid = Privileges->Privileges[i].Luid;
            Privileges->Privileges[Count].Attributes = SE_PRIVILEGE_ENABLED;
            Count++;
        }
        Privileges->PrivilegeCount = Count;
        Success = Count && AdjustTokenPrivileges(Token, FALSE, Privileges, 0, NULL, NULL) &&
                  GetLastError() == ERROR_SUCCESS;
    }
    HeapFree(GetProcessHeap(), 0, Privileges);
    return Success;
}

static BOOL
ImpersonateWithAllPrivileges(HANDLE Source)
{
    HANDLE Token;
    BOOL Success;

    if (!DuplicateTokenEx(Source, TOKEN_QUERY | TOKEN_IMPERSONATE | TOKEN_ADJUST_PRIVILEGES, NULL,
                          SecurityImpersonation, TokenImpersonation, &Token))
        return FALSE;
    Success = EnableAllPrivileges(Token) && SetThreadToken(NULL, Token);
    CloseHandle(Token);
    return Success;
}

HRESULT WINAPI
SetSecurity(BOOL *NeedReset, HANDLE *ResetToken)
{
    HANDLE Current = NULL, Source = NULL;
    BOOL Success;

    *NeedReset = FALSE;
    *ResetToken = NULL;

    if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_IMPERSONATE, TRUE, &Current))
        Source = Current;
    else if (GetLastError() != ERROR_NO_TOKEN ||
             !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &Source))
        return E_FAIL;

    assert(Source);
    Success = ImpersonateWithAllPrivileges(Source);
    if (Success && Current)
    {
        *NeedReset = TRUE;
        *ResetToken = Current;
        return S_OK;
    }
    CloseHandle(Source);
    return Success ? S_OK : E_FAIL;
}

HRESULT WINAPI
BlessIWbemServices(IWbemServices *Services, BSTR User, BSTR Password, BSTR Authority, LONG ImpLevel, LONG AuthnLevel)
{
    return BlessProxy((IUnknown *)Services, User, Password, Authority, ImpLevel, AuthnLevel);
}

HRESULT WINAPI
BlessIWbemServicesObject(IUnknown *Object, BSTR User, BSTR Password, BSTR Authority, LONG ImpLevel, LONG AuthnLevel)
{
    return BlessProxy(Object, User, Password, Authority, ImpLevel, AuthnLevel);
}

HRESULT WINAPI
GetPropertyHandle(int Slot, IWbemObjectAccess *Object, LPCWSTR Property, CIMTYPE *Type, LONG *Handle)
{
    return IWbemObjectAccess_GetPropertyHandle(Object, Property, Type, Handle);
}

HRESULT WINAPI
WritePropertyValue(int Slot, IWbemObjectAccess *Object, LONG Handle, LONG NumBytes, const byte *Data)
{
    return IWbemObjectAccess_WritePropertyValue(Object, Handle, NumBytes, Data);
}

HRESULT WINAPI
WmiNet_Clone(int Slot, IWbemClassObject *Object, IWbemClassObject **Copy)
{
    return IWbemClassObject_Clone(Object, Copy);
}

void WINAPI
VerifyClientKey(void)
{
}

HRESULT WINAPI
GetQualifierSet(int Slot, IWbemClassObject *Object, IWbemQualifierSet **QualSet)
{
    return IWbemClassObject_GetQualifierSet(Object, QualSet);
}

HRESULT WINAPI
WmiNet_Get(int Slot, IWbemClassObject *Object, LPCWSTR Name, LONG Flags, VARIANT *Value, CIMTYPE *Type, LONG *Flavor)
{
    return IWbemClassObject_Get(Object, Name, Flags, Value, Type, Flavor);
}

HRESULT WINAPI
WmiNet_Put(int Slot, IWbemClassObject *Object, LPCWSTR Name, LONG Flags, VARIANT *Value, CIMTYPE Type)
{
    return IWbemClassObject_Put(Object, Name, Flags, Value, Type);
}

HRESULT WINAPI
WmiNet_Delete(int Slot, IWbemClassObject *Object, LPCWSTR Name)
{
    return IWbemClassObject_Delete(Object, Name);
}

HRESULT WINAPI
GetNames(int Slot, IWbemClassObject *Object, LPCWSTR QualifierName, LONG Flags, VARIANT *QualifierValue,
         SAFEARRAY **Names)
{
    return IWbemClassObject_GetNames(Object, QualifierName, Flags, QualifierValue, Names);
}

HRESULT WINAPI
BeginEnumeration(int Slot, IWbemClassObject *Object, LONG Flags)
{
    return IWbemClassObject_BeginEnumeration(Object, Flags);
}

HRESULT WINAPI
WmiNet_Next(int Slot, IWbemClassObject *Object, LONG Flags, BSTR *Name, VARIANT *Value, CIMTYPE *Type, LONG *Flavor)
{
    return IWbemClassObject_Next(Object, Flags, Name, Value, Type, Flavor);
}

HRESULT WINAPI
EndEnumeration(int Slot, IWbemClassObject *Object)
{
    return IWbemClassObject_EndEnumeration(Object);
}

HRESULT WINAPI
GetPropertyQualifierSet(int Slot, IWbemClassObject *Object, LPCWSTR Property, IWbemQualifierSet **QualSet)
{
    return IWbemClassObject_GetPropertyQualifierSet(Object, Property, QualSet);
}

HRESULT WINAPI
GetObjectText(int Slot, IWbemClassObject *Object, LONG Flags, BSTR *Text)
{
    return IWbemClassObject_GetObjectText(Object, Flags, Text);
}

HRESULT WINAPI
SpawnDerivedClass(int Slot, IWbemClassObject *Object, LONG Flags, IWbemClassObject **NewClass)
{
    return IWbemClassObject_SpawnDerivedClass(Object, Flags, NewClass);
}

HRESULT WINAPI
SpawnInstance(int Slot, IWbemClassObject *Object, LONG Flags, IWbemClassObject **NewInstance)
{
    return IWbemClassObject_SpawnInstance(Object, Flags, NewInstance);
}

HRESULT WINAPI
CompareTo(int Slot, IWbemClassObject *Object, LONG Flags, IWbemClassObject *CompareTo)
{
    return IWbemClassObject_CompareTo(Object, Flags, CompareTo);
}

HRESULT WINAPI
GetPropertyOrigin(int Slot, IWbemClassObject *Object, LPCWSTR Name, BSTR *ClassName)
{
    return IWbemClassObject_GetPropertyOrigin(Object, Name, ClassName);
}

HRESULT WINAPI
InheritsFrom(int Slot, IWbemClassObject *Object, LPCWSTR Ancestor)
{
    return IWbemClassObject_InheritsFrom(Object, Ancestor);
}

HRESULT WINAPI
GetMethod(int Slot, IWbemClassObject *Object, LPCWSTR Name, LONG Flags, IWbemClassObject **InSignature,
          IWbemClassObject **OutSignature)
{
    return IWbemClassObject_GetMethod(Object, Name, Flags, InSignature, OutSignature);
}

HRESULT WINAPI
PutMethod(int Slot, IWbemClassObject *Object, LPCWSTR Name, LONG Flags, IWbemClassObject *InSignature,
          IWbemClassObject *OutSignature)
{
    return IWbemClassObject_PutMethod(Object, Name, Flags, InSignature, OutSignature);
}

HRESULT WINAPI
DeleteMethod(int Slot, IWbemClassObject *Object, LPCWSTR Name)
{
    return IWbemClassObject_DeleteMethod(Object, Name);
}

HRESULT WINAPI
BeginMethodEnumeration(int Slot, IWbemClassObject *Object, LONG Flags)
{
    return IWbemClassObject_BeginMethodEnumeration(Object, Flags);
}

HRESULT WINAPI
NextMethod(int Slot, IWbemClassObject *Object, LONG Flags, BSTR *Name, IWbemClassObject **InSignature,
           IWbemClassObject **OutSignature)
{
    return IWbemClassObject_NextMethod(Object, Flags, Name, InSignature, OutSignature);
}

HRESULT WINAPI
EndMethodEnumeration(int Slot, IWbemClassObject *Object)
{
    return IWbemClassObject_EndMethodEnumeration(Object);
}

HRESULT WINAPI
GetMethodQualifierSet(int Slot, IWbemClassObject *Object, LPCWSTR Method, IWbemQualifierSet **QualSet)
{
    return IWbemClassObject_GetMethodQualifierSet(Object, Method, QualSet);
}

HRESULT WINAPI
GetMethodOrigin(int Slot, IWbemClassObject *Object, LPCWSTR MethodName, BSTR *ClassName)
{
    return IWbemClassObject_GetMethodOrigin(Object, MethodName, ClassName);
}

HRESULT WINAPI
QualifierSet_Get(int Slot, IWbemQualifierSet *QualSet, LPCWSTR Name, LONG Flags, VARIANT *Value, LONG *Flavor)
{
    return IWbemQualifierSet_Get(QualSet, Name, Flags, Value, Flavor);
}

HRESULT WINAPI
QualifierSet_Put(int Slot, IWbemQualifierSet *QualSet, LPCWSTR Name, VARIANT *Value, LONG Flavor)
{
    return IWbemQualifierSet_Put(QualSet, Name, Value, Flavor);
}

HRESULT WINAPI
QualifierSet_Delete(int Slot, IWbemQualifierSet *QualSet, LPCWSTR Name)
{
    return IWbemQualifierSet_Delete(QualSet, Name);
}

HRESULT WINAPI
QualifierSet_GetNames(int Slot, IWbemQualifierSet *QualSet, LONG Flags, SAFEARRAY **Names)
{
    return IWbemQualifierSet_GetNames(QualSet, Flags, Names);
}

HRESULT WINAPI
QualifierSet_BeginEnumeration(int Slot, IWbemQualifierSet *QualSet, LONG Flags)
{
    return IWbemQualifierSet_BeginEnumeration(QualSet, Flags);
}

HRESULT WINAPI
QualifierSet_Next(int Slot, IWbemQualifierSet *QualSet, LONG Flags, BSTR *Name, VARIANT *Value, LONG *Flavor)
{
    return IWbemQualifierSet_Next(QualSet, Flags, Name, Value, Flavor);
}

HRESULT WINAPI
QualifierSet_EndEnumeration(int Slot, IWbemQualifierSet *QualSet)
{
    return IWbemQualifierSet_EndEnumeration(QualSet);
}

HRESULT WINAPI
GetCurrentApartmentType(int Slot, IComThreadingInfo *Info, APTTYPE *Type)
{
    return IComThreadingInfo_GetCurrentApartmentType(Info, Type);
}

typedef struct _EVENT_SINK
{
    IWbemObjectSink IWbemObjectSink_iface;
    LONG Ref;
    IWmiEventSource *Source;
} EVENT_SINK;

static inline EVENT_SINK *
impl_from_IWbemObjectSink(IWbemObjectSink *iface)
{
    return CONTAINING_RECORD(iface, EVENT_SINK, IWbemObjectSink_iface);
}

static HRESULT STDMETHODCALLTYPE
EventSink_QueryInterface(IWbemObjectSink *iface, REFIID Iid, void **Object)
{
    if (!Object)
        return E_POINTER;
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IWbemObjectSink))
    {
        IWbemObjectSink_AddRef(iface);
        *Object = iface;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
EventSink_AddRef(IWbemObjectSink *iface)
{
    LONG Ref = InterlockedIncrement(&impl_from_IWbemObjectSink(iface)->Ref);

    assert(Ref > 1);
    return Ref;
}

static ULONG STDMETHODCALLTYPE
EventSink_Release(IWbemObjectSink *iface)
{
    EVENT_SINK *Sink = impl_from_IWbemObjectSink(iface);
    LONG Ref = InterlockedDecrement(&Sink->Ref);

    assert(Ref >= 0);
    if (!Ref)
    {
        Sink->Source->lpVtbl->Release(Sink->Source);
        HeapFree(GetProcessHeap(), 0, Sink);
    }
    return Ref;
}

static HRESULT STDMETHODCALLTYPE
EventSink_Indicate(IWbemObjectSink *iface, LONG Count, IWbemClassObject **Objects)
{
    EVENT_SINK *Sink = impl_from_IWbemObjectSink(iface);
    HRESULT hr = S_OK;
    LONG i;

    for (i = 0; i < Count; i++)
    {
        hr = Sink->Source->lpVtbl->Indicate(Sink->Source, Objects[i]);
        if (FAILED(hr))
            break;
    }
    return hr;
}

static HRESULT STDMETHODCALLTYPE
EventSink_SetStatus(IWbemObjectSink *iface, LONG Flags, HRESULT Result, BSTR Param, IWbemClassObject *ObjParam)
{
    EVENT_SINK *Sink = impl_from_IWbemObjectSink(iface);

    return Sink->Source->lpVtbl->SetStatus(Sink->Source, Flags, Result, Param, ObjParam);
}

static const IWbemObjectSinkVtbl EventSinkVtbl =
{
    EventSink_QueryInterface,
    EventSink_AddRef,
    EventSink_Release,
    EventSink_Indicate,
    EventSink_SetStatus,
};

HRESULT WINAPI
GetDemultiplexedStub(IUnknown *Object, BOOL IsLocal, IUnknown **Stub)
{
    IUnsecuredApartment *Apartment;
    IWmiEventSource *Source;
    EVENT_SINK *Sink;
    HRESULT hr;

    hr = IUnknown_QueryInterface(Object, &IID_IWmiEventSource, (void **)&Source);
    if (FAILED(hr))
        return hr;
    Sink = HeapAlloc(GetProcessHeap(), 0, sizeof(*Sink));
    if (!Sink)
    {
        Source->lpVtbl->Release(Source);
        return E_OUTOFMEMORY;
    }
    Sink->IWbemObjectSink_iface.lpVtbl = &EventSinkVtbl;
    Sink->Ref = 1;
    Sink->Source = Source;

    if (IsLocal)
    {
        *Stub = (IUnknown *)&Sink->IWbemObjectSink_iface;
        return S_OK;
    }

    hr = CoCreateInstance(&CLSID_UnsecuredApartment, NULL, CLSCTX_LOCAL_SERVER, &IID_IUnsecuredApartment,
                          (void **)&Apartment);
    if (SUCCEEDED(hr))
    {
        hr = IUnsecuredApartment_CreateObjectStub(Apartment, (IUnknown *)&Sink->IWbemObjectSink_iface, Stub);
        IUnsecuredApartment_Release(Apartment);
    }
    else
    {
        WARN("no unsecured apartment, hr %#lx\n", hr);
    }
    IWbemObjectSink_Release(&Sink->IWbemObjectSink_iface);
    return hr;
}

HRESULT WINAPI
CreateInstanceEnumWmi(BSTR Filter, LONG Flags, IWbemContext *Context, IEnumWbemClassObject **Enum, LONG AuthnLevel,
                      LONG ImpLevel, IWbemServices *Services, BSTR User, BSTR Password, BSTR Authority)
{
    IEnumWbemClassObject *Result = NULL;
    HRESULT hr, hrBless;

    *Enum = NULL;
    hr = IWbemServices_CreateInstanceEnum(Services, Filter, Flags, Context, &Result);
    if (FAILED(hr) || !Result)
        return hr;
    hrBless = ReturnBlessed(WrapperEnum, (IUnknown *)Result, User, Password, Authority, ImpLevel, AuthnLevel,
                            (void **)Enum);
    return hrBless;
}

HRESULT WINAPI
CreateClassEnumWmi(BSTR Superclass, LONG Flags, IWbemContext *Context, IEnumWbemClassObject **Enum, LONG AuthnLevel,
                   LONG ImpLevel, IWbemServices *Services, BSTR User, BSTR Password, BSTR Authority)
{
    IEnumWbemClassObject *Result = NULL;
    HRESULT hr, hrBless;

    *Enum = NULL;
    hr = IWbemServices_CreateClassEnum(Services, Superclass, Flags, Context, &Result);
    if (FAILED(hr) || !Result)
        return hr;
    hrBless = ReturnBlessed(WrapperEnum, (IUnknown *)Result, User, Password, Authority, ImpLevel, AuthnLevel,
                            (void **)Enum);
    return hrBless;
}

HRESULT WINAPI
ExecQueryWmi(BSTR QueryLanguage, BSTR Query, LONG Flags, IWbemContext *Context, IEnumWbemClassObject **Enum,
             LONG AuthnLevel, LONG ImpLevel, IWbemServices *Services, BSTR User, BSTR Password, BSTR Authority)
{
    IEnumWbemClassObject *Result = NULL;
    HRESULT hr, hrBless;

    *Enum = NULL;
    hr = IWbemServices_ExecQuery(Services, QueryLanguage, Query, Flags, Context, &Result);
    if (FAILED(hr) || !Result)
        return hr;
    hrBless = ReturnBlessed(WrapperEnum, (IUnknown *)Result, User, Password, Authority, ImpLevel, AuthnLevel,
                            (void **)Enum);
    return hrBless;
}

HRESULT WINAPI
ExecNotificationQueryWmi(BSTR QueryLanguage, BSTR Query, LONG Flags, IWbemContext *Context,
                         IEnumWbemClassObject **Enum, LONG AuthnLevel, LONG ImpLevel, IWbemServices *Services,
                         BSTR User, BSTR Password, BSTR Authority)
{
    IEnumWbemClassObject *Result = NULL;
    HRESULT hr, hrBless;

    *Enum = NULL;
    hr = IWbemServices_ExecNotificationQuery(Services, QueryLanguage, Query, Flags, Context, &Result);
    if (FAILED(hr) || !Result)
        return hr;
    hrBless = ReturnBlessed(WrapperEnum, (IUnknown *)Result, User, Password, Authority, ImpLevel, AuthnLevel,
                            (void **)Enum);
    return hrBless;
}

HRESULT WINAPI
PutInstanceWmi(IWbemClassObject *Instance, LONG Flags, IWbemContext *Context, IWbemCallResult **CallResult,
               LONG AuthnLevel, LONG ImpLevel, IWbemServices *Services, BSTR User, BSTR Password, BSTR Authority)
{
    IWbemCallResult *Result = NULL;
    HRESULT hr, hrBless;

    if (CallResult)
        *CallResult = NULL;
    hr = IWbemServices_PutInstance(Services, Instance, Flags, Context, CallResult ? &Result : NULL);
    if (FAILED(hr) || !Result)
        return hr;
    hrBless = ReturnBlessed(WrapperCallResult, (IUnknown *)Result, User, Password, Authority, ImpLevel, AuthnLevel,
                            (void **)CallResult);
    return hrBless;
}

HRESULT WINAPI
PutClassWmi(IWbemClassObject *Object, LONG Flags, IWbemContext *Context, IWbemCallResult **CallResult,
            LONG AuthnLevel, LONG ImpLevel, IWbemServices *Services, BSTR User, BSTR Password, BSTR Authority)
{
    IWbemCallResult *Result = NULL;
    HRESULT hr, hrBless;

    if (CallResult)
        *CallResult = NULL;
    hr = IWbemServices_PutClass(Services, Object, Flags, Context, CallResult ? &Result : NULL);
    if (FAILED(hr) || !Result)
        return hr;
    hrBless = ReturnBlessed(WrapperCallResult, (IUnknown *)Result, User, Password, Authority, ImpLevel, AuthnLevel,
                            (void **)CallResult);
    return hrBless;
}

HRESULT WINAPI
CloneEnumWbemClassObject(IEnumWbemClassObject **Enum, LONG AuthnLevel, LONG ImpLevel, IEnumWbemClassObject *Current,
                         BSTR User, BSTR Password, BSTR Authority)
{
    IEnumWbemClassObject *Result = NULL;
    HRESULT hr, hrBless;

    *Enum = NULL;
    hr = IEnumWbemClassObject_Clone(Current, &Result);
    if (FAILED(hr) || !Result)
        return hr;
    hrBless = ReturnBlessed(WrapperEnum, (IUnknown *)Result, User, Password, Authority, ImpLevel, AuthnLevel,
                            (void **)Enum);
    return hrBless;
}

HRESULT WINAPI
ConnectServerWmi(BSTR NetworkResource, BSTR User, BSTR Password, BSTR Locale, LONG SecurityFlags, BSTR Authority,
                 IWbemContext *Context, IWbemServices **Namespace, LONG ImpLevel, LONG AuthnLevel)
{
    IWbemServices *Services = NULL;
    IWbemLocator *Locator;
    HRESULT hr, hrBless;

    *Namespace = NULL;
    hr = CoCreateInstance(&CLSID_WbemLocator, NULL, CLSCTX_INPROC_SERVER, &IID_IWbemLocator, (void **)&Locator);
    if (FAILED(hr))
        return hr;
    hr = IWbemLocator_ConnectServer(Locator, NetworkResource, User, Password, Locale, SecurityFlags, Authority, Context,
                                    &Services);
    IWbemLocator_Release(Locator);
    if (FAILED(hr) || !Services)
        return hr;
    hrBless = ReturnBlessed(WrapperServices, (IUnknown *)Services, User, Password, Authority, ImpLevel, AuthnLevel,
                            (void **)Namespace);
    return hrBless;
}

IErrorInfo * WINAPI
WmiNet_GetErrorInfo(void)
{
    IErrorInfo *Info = NULL;
    void *Wrapped;

    if (GetErrorInfo(0, &Info) != S_OK || !Info)
        return (IErrorInfo *)(LONG_PTR)-1;
    if (IsManagedObjectQIAllowed())
        return Info;
    if (FAILED(WrapObject(WrapperErrorInfo, (IUnknown *)Info, &Wrapped)))
        return (IErrorInfo *)(LONG_PTR)-1;
    return Wrapped;
}

HRESULT WINAPI
WmiNet_Initialize(BOOL AllowIManagementObjectQI)
{
    InterlockedExchange(&AllowManagedObjectQI, AllowIManagementObjectQI ? 1 : 0);
    return S_OK;
}

BOOL WINAPI
DllMain(HINSTANCE Instance, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(Instance);
    return TRUE;
}
