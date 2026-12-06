/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the wminet_utils.dll exports that System.Management calls
 * COPYRIGHT:   Copyright 2026 Anton Gerber <cagerber@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <oleauto.h>
#include <wbemcli.h>
#include <sspi.h>
#include <strsafe.h>

#define FAKE_HR(Slot) MAKE_HRESULT(SEVERITY_SUCCESS, FACILITY_ITF, 0x7700 + (Slot))

typedef HRESULT (WINAPI *PRESET_SECURITY)(HANDLE);
typedef HRESULT (WINAPI *PSET_SECURITY)(BOOL *, HANDLE *);
typedef HRESULT (WINAPI *PBLESS)(IUnknown *, BSTR, BSTR, BSTR, LONG, LONG);
typedef HRESULT (WINAPI *PGET_PROPERTY_HANDLE)(int, void *, LPCWSTR, CIMTYPE *, LONG *);
typedef HRESULT (WINAPI *PWRITE_PROPERTY_VALUE)(int, void *, LONG, LONG, LPCWSTR);
typedef HRESULT (WINAPI *POUT_PTR)(int, void *, void **);
typedef HRESULT (WINAPI *PGET)(int, void *, LPCWSTR, LONG, VARIANT *, CIMTYPE *, LONG *);
typedef HRESULT (WINAPI *PPUT)(int, void *, LPCWSTR, LONG, VARIANT *, CIMTYPE);
typedef HRESULT (WINAPI *PNAME)(int, void *, LPCWSTR);
typedef HRESULT (WINAPI *PGET_NAMES)(int, void *, LPCWSTR, LONG, VARIANT *, SAFEARRAY **);
typedef HRESULT (WINAPI *PFLAGS)(int, void *, LONG);
typedef HRESULT (WINAPI *PNEXT)(int, void *, LONG, BSTR *, VARIANT *, CIMTYPE *, LONG *);
typedef HRESULT (WINAPI *PNO_ARGS)(int, void *);
typedef HRESULT (WINAPI *PNAME_OUT_PTR)(int, void *, LPCWSTR, void **);
typedef HRESULT (WINAPI *PFLAGS_OUT_BSTR)(int, void *, LONG, BSTR *);
typedef HRESULT (WINAPI *PFLAGS_OUT_PTR)(int, void *, LONG, void **);
typedef HRESULT (WINAPI *PFLAGS_PTR)(int, void *, LONG, void *);
typedef HRESULT (WINAPI *PNAME_OUT_BSTR)(int, void *, LPCWSTR, BSTR *);
typedef HRESULT (WINAPI *PGET_METHOD)(int, void *, LPCWSTR, LONG, void **, void **);
typedef HRESULT (WINAPI *PPUT_METHOD)(int, void *, LPCWSTR, LONG, void *, void *);
typedef HRESULT (WINAPI *PNEXT_METHOD)(int, void *, LONG, BSTR *, void **, void **);
typedef HRESULT (WINAPI *PQUALIFIER_GET)(int, void *, LPCWSTR, LONG, VARIANT *, LONG *);
typedef HRESULT (WINAPI *PQUALIFIER_PUT)(int, void *, LPCWSTR, VARIANT *, LONG);
typedef HRESULT (WINAPI *PQUALIFIER_GET_NAMES)(int, void *, LONG, SAFEARRAY **);
typedef HRESULT (WINAPI *PQUALIFIER_NEXT)(int, void *, LONG, BSTR *, VARIANT *, LONG *);
typedef HRESULT (WINAPI *PGET_APARTMENT_TYPE)(int, void *, APTTYPE *);
typedef void (WINAPI *PVERIFY_CLIENT_KEY)(void);
typedef HRESULT (WINAPI *PGET_DEMULTIPLEXED_STUB)(IUnknown *, BOOL, IUnknown **);
typedef HRESULT (WINAPI *PENUM_WMI)(BSTR, LONG, IWbemContext *, IEnumWbemClassObject **, LONG, LONG,
                                    IWbemServices *, BSTR, BSTR, BSTR);
typedef HRESULT (WINAPI *PQUERY_WMI)(BSTR, BSTR, LONG, IWbemContext *, IEnumWbemClassObject **, LONG, LONG,
                                     IWbemServices *, BSTR, BSTR, BSTR);
typedef HRESULT (WINAPI *PPUT_WMI)(IWbemClassObject *, LONG, IWbemContext *, IWbemCallResult **, LONG, LONG,
                                   IWbemServices *, BSTR, BSTR, BSTR);
typedef HRESULT (WINAPI *PCLONE_ENUM)(IEnumWbemClassObject **, LONG, LONG, IEnumWbemClassObject *, BSTR, BSTR, BSTR);
typedef HRESULT (WINAPI *PCONNECT_SERVER)(BSTR, BSTR, BSTR, BSTR, LONG, BSTR, IWbemContext *, IWbemServices **,
                                          LONG, LONG);
typedef IErrorInfo *(WINAPI *PGET_ERROR_INFO)(void);
typedef HRESULT (WINAPI *PINITIALIZE)(BOOL);

static const char *ExportNames[] =
{
    "ResetSecurity", "SetSecurity", "BlessIWbemServices", "BlessIWbemServicesObject", "GetPropertyHandle",
    "WritePropertyValue", "Clone", "VerifyClientKey", "GetQualifierSet", "Get", "Put", "Delete", "GetNames",
    "BeginEnumeration", "Next", "EndEnumeration", "GetPropertyQualifierSet", "GetObjectText",
    "SpawnDerivedClass", "SpawnInstance", "CompareTo", "GetPropertyOrigin", "InheritsFrom", "GetMethod",
    "PutMethod", "DeleteMethod", "BeginMethodEnumeration", "NextMethod", "EndMethodEnumeration",
    "GetMethodQualifierSet", "GetMethodOrigin", "QualifierSet_Get", "QualifierSet_Put", "QualifierSet_Delete",
    "QualifierSet_GetNames", "QualifierSet_BeginEnumeration", "QualifierSet_Next", "QualifierSet_EndEnumeration",
    "GetCurrentApartmentType", "GetDemultiplexedStub", "CreateInstanceEnumWmi", "CreateClassEnumWmi",
    "ExecQueryWmi", "ExecNotificationQueryWmi", "PutInstanceWmi", "PutClassWmi", "CloneEnumWbemClassObject",
    "ConnectServerWmi", "GetErrorInfo", "Initialize",
};

static HMODULE Module;
static DWORD MainThread;
static char Log[4096];
static ULONG_PTR Args[8];

typedef struct _FAKE
{
    union
    {
        IUnknown Unknown;
        IWbemObjectAccess Access;
        IWbemQualifierSet Qualifiers;
        IWbemServices Services;
        IEnumWbemClassObject Enum;
        IComThreadingInfo Threading;
    };
    IClientSecurity Security;
    IUnknown Inner;
    const IID *Iid;
    LONG Ref;
    BOOL HasSecurity;
    BOOL QueryBlanketOk;
    char Tag;
} FAKE;

static FAKE Object, OutObject, Qualifiers, Services, Enum, Threading, Sink, CallResult;

static void
LogEvent(const char *Format, ...)
{
    size_t Used = strlen(Log);
    va_list Va;

    if (Used)
        StringCchCatA(Log, ARRAYSIZE(Log), " ");
    Used = strlen(Log);
    va_start(Va, Format);
    StringCchVPrintfA(Log + Used, ARRAYSIZE(Log) - Used, Format, Va);
    va_end(Va);
}

static void
ResetLog(void)
{
    Log[0] = 0;
    memset(Args, 0xcc, sizeof(Args));
}

static const char *
IidName(REFIID Iid)
{
    static char Buffer[64];

    if (IsEqualIID(Iid, &IID_IUnknown))
        return "IUnknown";
    if (IsEqualIID(Iid, &IID_IClientSecurity))
        return "IClientSecurity";
    if (IsEqualIID(Iid, &IID_IWbemServices))
        return "IWbemServices";
    if (IsEqualIID(Iid, &IID_IEnumWbemClassObject))
        return "IEnumWbemClassObject";
    if (IsEqualIID(Iid, &IID_IWbemClassObject))
        return "IWbemClassObject";
    if (IsEqualIID(Iid, &IID_IMarshal))
        return "IMarshal";
    if (IsEqualIID(Iid, &IID_IMultiQI))
        return "IMultiQI";
    if (IsEqualIID(Iid, &IID_IAgileObject))
        return "IAgileObject";
    if (IsEqualIID(Iid, &IID_IProxyManager))
        return "IProxyManager";
    if (IsEqualIID(Iid, &IID_IErrorInfo))
        return "IErrorInfo";
    if (IsEqualIID(Iid, &IID_IWbemCallResult))
        return "IWbemCallResult";
    if (IsEqualIID(Iid, &IID_IWbemObjectAccess))
        return "IWbemObjectAccess";
    StringCchPrintfA(Buffer, ARRAYSIZE(Buffer), "%s", wine_dbgstr_guid(Iid));
    return Buffer;
}

static HRESULT
FakeQueryInterface(FAKE *Fake, REFIID Iid, void **Object)
{
    LogEvent("%c:QI(%s)", Fake->Tag, IidName(Iid));
    if (Fake->Iid && IsEqualIID(Iid, &IID_IUnknown))
    {
        *Object = &Fake->Inner;
        InterlockedIncrement(&Fake->Ref);
        return S_OK;
    }
    if (IsEqualIID(Iid, &IID_IUnknown) || (Fake->Iid && IsEqualIID(Iid, Fake->Iid)))
    {
        *Object = &Fake->Unknown;
        InterlockedIncrement(&Fake->Ref);
        return S_OK;
    }
    if (Fake->HasSecurity && IsEqualIID(Iid, &IID_IClientSecurity))
    {
        *Object = &Fake->Security;
        InterlockedIncrement(&Fake->Ref);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

#define FAKE_UNKNOWN(Iface) \
    static HRESULT STDMETHODCALLTYPE Fake##Iface##_QueryInterface(Iface *This, REFIID Iid, void **Object) \
    { return FakeQueryInterface(CONTAINING_RECORD(This, FAKE, Unknown), Iid, Object); } \
    static ULONG STDMETHODCALLTYPE Fake##Iface##_AddRef(Iface *This) \
    { return InterlockedIncrement(&CONTAINING_RECORD(This, FAKE, Unknown)->Ref); } \
    static ULONG STDMETHODCALLTYPE Fake##Iface##_Release(Iface *This) \
    { return InterlockedDecrement(&CONTAINING_RECORD(This, FAKE, Unknown)->Ref); }

FAKE_UNKNOWN(IUnknown)

static HRESULT STDMETHODCALLTYPE
Inner_QueryInterface(IUnknown *This, REFIID Iid, void **Object)
{
    return FakeQueryInterface(CONTAINING_RECORD(This, FAKE, Inner), Iid, Object);
}

static ULONG STDMETHODCALLTYPE
Inner_AddRef(IUnknown *This)
{
    return InterlockedIncrement(&CONTAINING_RECORD(This, FAKE, Inner)->Ref);
}

static ULONG STDMETHODCALLTYPE
Inner_Release(IUnknown *This)
{
    return InterlockedDecrement(&CONTAINING_RECORD(This, FAKE, Inner)->Ref);
}

static IUnknownVtbl InnerVtbl =
{
    Inner_QueryInterface,
    Inner_AddRef,
    Inner_Release,
};
FAKE_UNKNOWN(IWbemObjectAccess)
FAKE_UNKNOWN(IWbemQualifierSet)
FAKE_UNKNOWN(IWbemServices)
FAKE_UNKNOWN(IEnumWbemClassObject)
FAKE_UNKNOWN(IComThreadingInfo)

#define FAKE_OF(This) CONTAINING_RECORD(This, FAKE, Unknown)
#define RECORD(This, Name) LogEvent("%c:" Name, FAKE_OF(This)->Tag)

static HRESULT STDMETHODCALLTYPE
Obj_GetQualifierSet(IWbemObjectAccess *This, IWbemQualifierSet **QualSet)
{
    RECORD(This, "GetQualifierSet");
    Args[0] = (ULONG_PTR)QualSet;
    *QualSet = &Qualifiers.Qualifiers;
    return FAKE_HR(3);
}

static HRESULT STDMETHODCALLTYPE
Obj_Get(IWbemObjectAccess *This, LPCWSTR Name, LONG Flags, VARIANT *Value, CIMTYPE *Type, LONG *Flavor)
{
    RECORD(This, "Get");
    Args[0] = (ULONG_PTR)Name;
    Args[1] = Flags;
    Args[2] = (ULONG_PTR)Value;
    Args[3] = (ULONG_PTR)Type;
    Args[4] = (ULONG_PTR)Flavor;
    return FAKE_HR(4);
}

static HRESULT STDMETHODCALLTYPE
Obj_Put(IWbemObjectAccess *This, LPCWSTR Name, LONG Flags, VARIANT *Value, CIMTYPE Type)
{
    RECORD(This, "Put");
    Args[0] = (ULONG_PTR)Name;
    Args[1] = Flags;
    Args[2] = (ULONG_PTR)Value;
    Args[3] = Type;
    return FAKE_HR(5);
}

static HRESULT STDMETHODCALLTYPE
Obj_Delete(IWbemObjectAccess *This, LPCWSTR Name)
{
    RECORD(This, "Delete");
    Args[0] = (ULONG_PTR)Name;
    return FAKE_HR(6);
}

static HRESULT STDMETHODCALLTYPE
Obj_GetNames(IWbemObjectAccess *This, LPCWSTR QualifierName, LONG Flags, VARIANT *QualifierValue, SAFEARRAY **Names)
{
    RECORD(This, "GetNames");
    Args[0] = (ULONG_PTR)QualifierName;
    Args[1] = Flags;
    Args[2] = (ULONG_PTR)QualifierValue;
    Args[3] = (ULONG_PTR)Names;
    return FAKE_HR(7);
}

static HRESULT STDMETHODCALLTYPE
Obj_BeginEnumeration(IWbemObjectAccess *This, LONG Flags)
{
    RECORD(This, "BeginEnumeration");
    Args[0] = Flags;
    return FAKE_HR(8);
}

static HRESULT STDMETHODCALLTYPE
Obj_Next(IWbemObjectAccess *This, LONG Flags, BSTR *Name, VARIANT *Value, CIMTYPE *Type, LONG *Flavor)
{
    RECORD(This, "Next");
    Args[0] = Flags;
    Args[1] = (ULONG_PTR)Name;
    Args[2] = (ULONG_PTR)Value;
    Args[3] = (ULONG_PTR)Type;
    Args[4] = (ULONG_PTR)Flavor;
    return FAKE_HR(9);
}

static HRESULT STDMETHODCALLTYPE
Obj_EndEnumeration(IWbemObjectAccess *This)
{
    RECORD(This, "EndEnumeration");
    return FAKE_HR(10);
}

static HRESULT STDMETHODCALLTYPE
Obj_GetPropertyQualifierSet(IWbemObjectAccess *This, LPCWSTR Property, IWbemQualifierSet **QualSet)
{
    RECORD(This, "GetPropertyQualifierSet");
    Args[0] = (ULONG_PTR)Property;
    Args[1] = (ULONG_PTR)QualSet;
    *QualSet = &Qualifiers.Qualifiers;
    return FAKE_HR(11);
}

static HRESULT STDMETHODCALLTYPE
Obj_Clone(IWbemObjectAccess *This, IWbemClassObject **Copy)
{
    RECORD(This, "Clone");
    Args[0] = (ULONG_PTR)Copy;
    *Copy = (IWbemClassObject *)&OutObject.Access;
    return FAKE_HR(12);
}

static HRESULT STDMETHODCALLTYPE
Obj_GetObjectText(IWbemObjectAccess *This, LONG Flags, BSTR *Text)
{
    RECORD(This, "GetObjectText");
    Args[0] = Flags;
    Args[1] = (ULONG_PTR)Text;
    return FAKE_HR(13);
}

static HRESULT STDMETHODCALLTYPE
Obj_SpawnDerivedClass(IWbemObjectAccess *This, LONG Flags, IWbemClassObject **NewClass)
{
    RECORD(This, "SpawnDerivedClass");
    Args[0] = Flags;
    Args[1] = (ULONG_PTR)NewClass;
    *NewClass = (IWbemClassObject *)&OutObject.Access;
    return FAKE_HR(14);
}

static HRESULT STDMETHODCALLTYPE
Obj_SpawnInstance(IWbemObjectAccess *This, LONG Flags, IWbemClassObject **NewInstance)
{
    RECORD(This, "SpawnInstance");
    Args[0] = Flags;
    Args[1] = (ULONG_PTR)NewInstance;
    *NewInstance = (IWbemClassObject *)&OutObject.Access;
    return FAKE_HR(15);
}

static HRESULT STDMETHODCALLTYPE
Obj_CompareTo(IWbemObjectAccess *This, LONG Flags, IWbemClassObject *CompareTo)
{
    RECORD(This, "CompareTo");
    Args[0] = Flags;
    Args[1] = (ULONG_PTR)CompareTo;
    return FAKE_HR(16);
}

static HRESULT STDMETHODCALLTYPE
Obj_GetPropertyOrigin(IWbemObjectAccess *This, LPCWSTR Name, BSTR *ClassName)
{
    RECORD(This, "GetPropertyOrigin");
    Args[0] = (ULONG_PTR)Name;
    Args[1] = (ULONG_PTR)ClassName;
    return FAKE_HR(17);
}

static HRESULT STDMETHODCALLTYPE
Obj_InheritsFrom(IWbemObjectAccess *This, LPCWSTR Ancestor)
{
    RECORD(This, "InheritsFrom");
    Args[0] = (ULONG_PTR)Ancestor;
    return FAKE_HR(18);
}

static HRESULT STDMETHODCALLTYPE
Obj_GetMethod(IWbemObjectAccess *This, LPCWSTR Name, LONG Flags, IWbemClassObject **In, IWbemClassObject **Out)
{
    RECORD(This, "GetMethod");
    Args[0] = (ULONG_PTR)Name;
    Args[1] = Flags;
    Args[2] = (ULONG_PTR)In;
    Args[3] = (ULONG_PTR)Out;
    return FAKE_HR(19);
}

static HRESULT STDMETHODCALLTYPE
Obj_PutMethod(IWbemObjectAccess *This, LPCWSTR Name, LONG Flags, IWbemClassObject *In, IWbemClassObject *Out)
{
    RECORD(This, "PutMethod");
    Args[0] = (ULONG_PTR)Name;
    Args[1] = Flags;
    Args[2] = (ULONG_PTR)In;
    Args[3] = (ULONG_PTR)Out;
    return FAKE_HR(20);
}

static HRESULT STDMETHODCALLTYPE
Obj_DeleteMethod(IWbemObjectAccess *This, LPCWSTR Name)
{
    RECORD(This, "DeleteMethod");
    Args[0] = (ULONG_PTR)Name;
    return FAKE_HR(21);
}

static HRESULT STDMETHODCALLTYPE
Obj_BeginMethodEnumeration(IWbemObjectAccess *This, LONG Flags)
{
    RECORD(This, "BeginMethodEnumeration");
    Args[0] = Flags;
    return FAKE_HR(22);
}

static HRESULT STDMETHODCALLTYPE
Obj_NextMethod(IWbemObjectAccess *This, LONG Flags, BSTR *Name, IWbemClassObject **In, IWbemClassObject **Out)
{
    RECORD(This, "NextMethod");
    Args[0] = Flags;
    Args[1] = (ULONG_PTR)Name;
    Args[2] = (ULONG_PTR)In;
    Args[3] = (ULONG_PTR)Out;
    return FAKE_HR(23);
}

static HRESULT STDMETHODCALLTYPE
Obj_EndMethodEnumeration(IWbemObjectAccess *This)
{
    RECORD(This, "EndMethodEnumeration");
    return FAKE_HR(24);
}

static HRESULT STDMETHODCALLTYPE
Obj_GetMethodQualifierSet(IWbemObjectAccess *This, LPCWSTR Method, IWbemQualifierSet **QualSet)
{
    RECORD(This, "GetMethodQualifierSet");
    Args[0] = (ULONG_PTR)Method;
    Args[1] = (ULONG_PTR)QualSet;
    return FAKE_HR(25);
}

static HRESULT STDMETHODCALLTYPE
Obj_GetMethodOrigin(IWbemObjectAccess *This, LPCWSTR MethodName, BSTR *ClassName)
{
    RECORD(This, "GetMethodOrigin");
    Args[0] = (ULONG_PTR)MethodName;
    Args[1] = (ULONG_PTR)ClassName;
    return FAKE_HR(26);
}

static HRESULT STDMETHODCALLTYPE
Obj_GetPropertyHandle(IWbemObjectAccess *This, LPCWSTR Name, CIMTYPE *Type, LONG *Handle)
{
    RECORD(This, "GetPropertyHandle");
    Args[0] = (ULONG_PTR)Name;
    Args[1] = (ULONG_PTR)Type;
    Args[2] = (ULONG_PTR)Handle;
    return FAKE_HR(27);
}

static HRESULT STDMETHODCALLTYPE
Obj_WritePropertyValue(IWbemObjectAccess *This, LONG Handle, LONG NumBytes, const byte *Data)
{
    RECORD(This, "WritePropertyValue");
    Args[0] = Handle;
    Args[1] = NumBytes;
    Args[2] = (ULONG_PTR)Data;
    return FAKE_HR(28);
}

static const IWbemObjectAccessVtbl ObjectVtbl =
{
    FakeIWbemObjectAccess_QueryInterface,
    FakeIWbemObjectAccess_AddRef,
    FakeIWbemObjectAccess_Release,
    Obj_GetQualifierSet,
    Obj_Get,
    Obj_Put,
    Obj_Delete,
    Obj_GetNames,
    Obj_BeginEnumeration,
    Obj_Next,
    Obj_EndEnumeration,
    Obj_GetPropertyQualifierSet,
    Obj_Clone,
    Obj_GetObjectText,
    Obj_SpawnDerivedClass,
    Obj_SpawnInstance,
    Obj_CompareTo,
    Obj_GetPropertyOrigin,
    Obj_InheritsFrom,
    Obj_GetMethod,
    Obj_PutMethod,
    Obj_DeleteMethod,
    Obj_BeginMethodEnumeration,
    Obj_NextMethod,
    Obj_EndMethodEnumeration,
    Obj_GetMethodQualifierSet,
    Obj_GetMethodOrigin,
    Obj_GetPropertyHandle,
    Obj_WritePropertyValue,
};

static HRESULT STDMETHODCALLTYPE
Qual_Get(IWbemQualifierSet *This, LPCWSTR Name, LONG Flags, VARIANT *Value, LONG *Flavor)
{
    RECORD(This, "Get");
    Args[0] = (ULONG_PTR)Name;
    Args[1] = Flags;
    Args[2] = (ULONG_PTR)Value;
    Args[3] = (ULONG_PTR)Flavor;
    return FAKE_HR(3);
}

static HRESULT STDMETHODCALLTYPE
Qual_Put(IWbemQualifierSet *This, LPCWSTR Name, VARIANT *Value, LONG Flavor)
{
    RECORD(This, "Put");
    Args[0] = (ULONG_PTR)Name;
    Args[1] = (ULONG_PTR)Value;
    Args[2] = Flavor;
    return FAKE_HR(4);
}

static HRESULT STDMETHODCALLTYPE
Qual_Delete(IWbemQualifierSet *This, LPCWSTR Name)
{
    RECORD(This, "Delete");
    Args[0] = (ULONG_PTR)Name;
    return FAKE_HR(5);
}

static HRESULT STDMETHODCALLTYPE
Qual_GetNames(IWbemQualifierSet *This, LONG Flags, SAFEARRAY **Names)
{
    RECORD(This, "GetNames");
    Args[0] = Flags;
    Args[1] = (ULONG_PTR)Names;
    return FAKE_HR(6);
}

static HRESULT STDMETHODCALLTYPE
Qual_BeginEnumeration(IWbemQualifierSet *This, LONG Flags)
{
    RECORD(This, "BeginEnumeration");
    Args[0] = Flags;
    return FAKE_HR(7);
}

static HRESULT STDMETHODCALLTYPE
Qual_Next(IWbemQualifierSet *This, LONG Flags, BSTR *Name, VARIANT *Value, LONG *Flavor)
{
    RECORD(This, "Next");
    Args[0] = Flags;
    Args[1] = (ULONG_PTR)Name;
    Args[2] = (ULONG_PTR)Value;
    Args[3] = (ULONG_PTR)Flavor;
    return FAKE_HR(8);
}

static HRESULT STDMETHODCALLTYPE
Qual_EndEnumeration(IWbemQualifierSet *This)
{
    RECORD(This, "EndEnumeration");
    return FAKE_HR(9);
}

static const IWbemQualifierSetVtbl QualifiersVtbl =
{
    FakeIWbemQualifierSet_QueryInterface,
    FakeIWbemQualifierSet_AddRef,
    FakeIWbemQualifierSet_Release,
    Qual_Get,
    Qual_Put,
    Qual_Delete,
    Qual_GetNames,
    Qual_BeginEnumeration,
    Qual_Next,
    Qual_EndEnumeration,
};

static HRESULT STDMETHODCALLTYPE
Thr_GetCurrentApartmentType(IComThreadingInfo *This, APTTYPE *Type)
{
    RECORD(This, "GetCurrentApartmentType");
    Args[0] = (ULONG_PTR)Type;
    *Type = APTTYPE_NA;
    return FAKE_HR(3);
}

static const IComThreadingInfoVtbl ThreadingVtbl =
{
    FakeIComThreadingInfo_QueryInterface,
    FakeIComThreadingInfo_AddRef,
    FakeIComThreadingInfo_Release,
    Thr_GetCurrentApartmentType,
};

static HRESULT ServicesResult = S_OK;

static HRESULT
ReturnEnum(IEnumWbemClassObject **Enumerator)
{
    if (FAILED(ServicesResult))
        return ServicesResult;
    InterlockedIncrement(&Enum.Ref);
    *Enumerator = &Enum.Enum;
    return ServicesResult;
}

static HRESULT
ReturnCallResult(IWbemCallResult **Result)
{
    if (Result)
    {
        if (SUCCEEDED(ServicesResult))
        {
            InterlockedIncrement(&CallResult.Ref);
            *Result = (IWbemCallResult *)&CallResult.Unknown;
        }
    }
    return ServicesResult;
}

static HRESULT STDMETHODCALLTYPE
Svc_PutClass(IWbemServices *This, IWbemClassObject *Object, LONG Flags, IWbemContext *Context, IWbemCallResult **Result)
{
    RECORD(This, "PutClass");
    Args[0] = (ULONG_PTR)Object;
    Args[1] = Flags;
    Args[2] = (ULONG_PTR)Context;
    Args[3] = (ULONG_PTR)Result;
    return ReturnCallResult(Result);
}

static HRESULT STDMETHODCALLTYPE
Svc_CreateClassEnum(IWbemServices *This, const BSTR Superclass, LONG Flags, IWbemContext *Context,
                    IEnumWbemClassObject **Enumerator)
{
    RECORD(This, "CreateClassEnum");
    Args[0] = (ULONG_PTR)Superclass;
    Args[1] = Flags;
    Args[2] = (ULONG_PTR)Context;
    return ReturnEnum(Enumerator);
}

static HRESULT STDMETHODCALLTYPE
Svc_PutInstance(IWbemServices *This, IWbemClassObject *Instance, LONG Flags, IWbemContext *Context,
                IWbemCallResult **Result)
{
    RECORD(This, "PutInstance");
    Args[0] = (ULONG_PTR)Instance;
    Args[1] = Flags;
    Args[2] = (ULONG_PTR)Context;
    Args[3] = (ULONG_PTR)Result;
    return ReturnCallResult(Result);
}

static HRESULT STDMETHODCALLTYPE
Svc_CreateInstanceEnum(IWbemServices *This, const BSTR Filter, LONG Flags, IWbemContext *Context,
                       IEnumWbemClassObject **Enumerator)
{
    RECORD(This, "CreateInstanceEnum");
    Args[0] = (ULONG_PTR)Filter;
    Args[1] = Flags;
    Args[2] = (ULONG_PTR)Context;
    return ReturnEnum(Enumerator);
}

static HRESULT STDMETHODCALLTYPE
Svc_ExecQuery(IWbemServices *This, const BSTR Language, const BSTR Query, LONG Flags, IWbemContext *Context,
              IEnumWbemClassObject **Enumerator)
{
    RECORD(This, "ExecQuery");
    Args[0] = (ULONG_PTR)Language;
    Args[1] = (ULONG_PTR)Query;
    Args[2] = Flags;
    Args[3] = (ULONG_PTR)Context;
    return ReturnEnum(Enumerator);
}

static HRESULT STDMETHODCALLTYPE
Svc_ExecNotificationQuery(IWbemServices *This, const BSTR Language, const BSTR Query, LONG Flags,
                          IWbemContext *Context, IEnumWbemClassObject **Enumerator)
{
    RECORD(This, "ExecNotificationQuery");
    Args[0] = (ULONG_PTR)Language;
    Args[1] = (ULONG_PTR)Query;
    Args[2] = Flags;
    Args[3] = (ULONG_PTR)Context;
    return ReturnEnum(Enumerator);
}

static IWbemServicesVtbl ServicesVtbl;

static HRESULT STDMETHODCALLTYPE
Enum_Reset(IEnumWbemClassObject *This)
{
    RECORD(This, "Reset");
    return FAKE_HR(3);
}

static HRESULT STDMETHODCALLTYPE
Enum_Next(IEnumWbemClassObject *This, LONG Timeout, ULONG Count, IWbemClassObject **Objects, ULONG *Returned)
{
    LogEvent("E:Next(%ld,%lu,%d,%d) tid %d", Timeout, Count, Objects != NULL, Returned != NULL,
             GetCurrentThreadId() == MainThread);
    if (Count && Objects)
    {
        InterlockedIncrement(&OutObject.Ref);
        Objects[0] = (IWbemClassObject *)&OutObject.Access;
    }
    if (Returned)
        *Returned = Count ? 1 : 0;
    return FAKE_HR(4);
}

static HRESULT STDMETHODCALLTYPE
Enum_NextAsync(IEnumWbemClassObject *This, ULONG Count, IWbemObjectSink *Sink)
{
    RECORD(This, "NextAsync");
    return FAKE_HR(5);
}

static HRESULT STDMETHODCALLTYPE
Enum_Skip(IEnumWbemClassObject *This, LONG Timeout, ULONG Count)
{
    LogEvent("E:Skip(%ld,%lu)", Timeout, Count);
    return FAKE_HR(7);
}

static HRESULT STDMETHODCALLTYPE
Enum_Clone(IEnumWbemClassObject *This, IEnumWbemClassObject **Copy)
{
    RECORD(This, "Clone");
    return ReturnEnum(Copy);
}

static IEnumWbemClassObjectVtbl EnumVtbl;

static char Principal[64];

static HRESULT STDMETHODCALLTYPE
Sec_QueryInterface(IClientSecurity *This, REFIID Iid, void **Object)
{
    return FakeQueryInterface(CONTAINING_RECORD(This, FAKE, Security), Iid, Object);
}

static ULONG STDMETHODCALLTYPE
Sec_AddRef(IClientSecurity *This)
{
    return InterlockedIncrement(&CONTAINING_RECORD(This, FAKE, Security)->Ref);
}

static ULONG STDMETHODCALLTYPE
Sec_Release(IClientSecurity *This)
{
    return InterlockedDecrement(&CONTAINING_RECORD(This, FAKE, Security)->Ref);
}

static HRESULT STDMETHODCALLTYPE
Sec_QueryBlanket(IClientSecurity *This, IUnknown *Proxy, DWORD *AuthnSvc, DWORD *AuthzSvc, OLECHAR **PrincName,
                 DWORD *AuthnLevel, DWORD *ImpLevel, void **AuthInfo, DWORD *Capabilities)
{
    FAKE *Fake = CONTAINING_RECORD(This, FAKE, Security);

    LogEvent("%c:QueryBlanket(%s)", Fake->Tag,
             Proxy == &Fake->Unknown ? "iface" : Proxy == &Fake->Inner ? "unk" : "other");
    if (!Fake->QueryBlanketOk)
        return E_NOTIMPL;
    if (AuthnSvc)
        *AuthnSvc = RPC_C_AUTHN_GSS_KERBEROS;
    if (AuthzSvc)
        *AuthzSvc = RPC_C_AUTHZ_NAME;
    if (PrincName)
    {
        *PrincName = CoTaskMemAlloc(sizeof(L"qprinc"));
        if (*PrincName)
            memcpy(*PrincName, L"qprinc", sizeof(L"qprinc"));
    }
    if (AuthnLevel)
        *AuthnLevel = RPC_C_AUTHN_LEVEL_PKT;
    if (ImpLevel)
        *ImpLevel = RPC_C_IMP_LEVEL_IDENTIFY;
    if (AuthInfo)
        *AuthInfo = NULL;
    if (Capabilities)
        *Capabilities = EOAC_STATIC_CLOAKING;
    return S_OK;
}

static void
FormatAuthString(char *Buffer, size_t Size, const WCHAR *String, ULONG Length)
{
    if (!String)
        StringCchCopyA(Buffer, Size, "null");
    else
        StringCchPrintfA(Buffer, Size, "'%.*ls'", (int)Length, String);
}

static HRESULT STDMETHODCALLTYPE
Sec_SetBlanket(IClientSecurity *This, IUnknown *Proxy, DWORD AuthnSvc, DWORD AuthzSvc, OLECHAR *PrincName,
               DWORD AuthnLevel, DWORD ImpLevel, void *AuthInfo, DWORD Capabilities)
{
    FAKE *Fake = CONTAINING_RECORD(This, FAKE, Security);
    char Auth[256], User[64], Domain[64], Password[64];

    if (PrincName == COLE_DEFAULT_PRINCIPAL)
        StringCchCopyA(Principal, ARRAYSIZE(Principal), "default");
    else if (!PrincName)
        StringCchCopyA(Principal, ARRAYSIZE(Principal), "null");
    else
        StringCchPrintfA(Principal, ARRAYSIZE(Principal), "'%ls'", PrincName);

    if (!AuthInfo)
    {
        StringCchCopyA(Auth, ARRAYSIZE(Auth), "null");
    }
    else if (AuthInfo == COLE_DEFAULT_AUTHINFO)
    {
        StringCchCopyA(Auth, ARRAYSIZE(Auth), "default");
    }
    else if (*(ULONG *)AuthInfo == SEC_WINNT_AUTH_IDENTITY_VERSION)
    {
        SEC_WINNT_AUTH_IDENTITY_EXW *Ex = AuthInfo;

        FormatAuthString(User, ARRAYSIZE(User), Ex->User, Ex->UserLength);
        FormatAuthString(Domain, ARRAYSIZE(Domain), Ex->Domain, Ex->DomainLength);
        FormatAuthString(Password, ARRAYSIZE(Password), Ex->Password, Ex->PasswordLength);
        StringCchPrintfA(Auth, ARRAYSIZE(Auth), "ex{%s,%s,%s,%#lx,%ls}", User, Domain, Password, Ex->Flags,
                         Ex->PackageList ? Ex->PackageList : L"null");
    }
    else
    {
        COAUTHIDENTITY *Identity = AuthInfo;

        FormatAuthString(User, ARRAYSIZE(User), Identity->User, Identity->UserLength);
        FormatAuthString(Domain, ARRAYSIZE(Domain), Identity->Domain, Identity->DomainLength);
        FormatAuthString(Password, ARRAYSIZE(Password), Identity->Password, Identity->PasswordLength);
        StringCchPrintfA(Auth, ARRAYSIZE(Auth), "{%s,%s,%s,%#lx}", User, Domain, Password, Identity->Flags);
    }

    LogEvent("%c:SetBlanket(%s,%ld,%ld,%s,%ld,%ld,%s,%#lx)", Fake->Tag,
             Proxy == &Fake->Unknown ? "iface" : Proxy == &Fake->Inner ? "unk" : "other",
             (LONG)AuthnSvc, (LONG)AuthzSvc, Principal, (LONG)AuthnLevel, (LONG)ImpLevel, Auth, Capabilities);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Sec_CopyProxy(IClientSecurity *This, IUnknown *Proxy, IUnknown **Copy)
{
    FAKE *Fake = CONTAINING_RECORD(This, FAKE, Security);

    LogEvent("%c:CopyProxy", Fake->Tag);
    return E_NOTIMPL;
}

static IClientSecurityVtbl SecurityVtbl =
{
    Sec_QueryInterface,
    Sec_AddRef,
    Sec_Release,
    Sec_QueryBlanket,
    Sec_SetBlanket,
    Sec_CopyProxy,
};

static const IUnknownVtbl UnknownVtbl =
{
    FakeIUnknown_QueryInterface,
    FakeIUnknown_AddRef,
    FakeIUnknown_Release,
};

static void
InitFake(FAKE *Fake, const void *Vtbl, const IID *Iid, char Tag, BOOL HasSecurity)
{
    memset(Fake, 0, sizeof(*Fake));
    Fake->Unknown.lpVtbl = (void *)Vtbl;
    Fake->Security.lpVtbl = &SecurityVtbl;
    Fake->Inner.lpVtbl = &InnerVtbl;
    Fake->Iid = Iid;
    Fake->Ref = 1;
    Fake->HasSecurity = HasSecurity;
    Fake->Tag = Tag;
}

static void
InitFakes(BOOL HasSecurity)
{
    ServicesVtbl.QueryInterface = FakeIWbemServices_QueryInterface;
    ServicesVtbl.AddRef = FakeIWbemServices_AddRef;
    ServicesVtbl.Release = FakeIWbemServices_Release;
    ServicesVtbl.PutClass = Svc_PutClass;
    ServicesVtbl.CreateClassEnum = Svc_CreateClassEnum;
    ServicesVtbl.PutInstance = Svc_PutInstance;
    ServicesVtbl.CreateInstanceEnum = Svc_CreateInstanceEnum;
    ServicesVtbl.ExecQuery = Svc_ExecQuery;
    ServicesVtbl.ExecNotificationQuery = Svc_ExecNotificationQuery;
    EnumVtbl.QueryInterface = FakeIEnumWbemClassObject_QueryInterface;
    EnumVtbl.AddRef = FakeIEnumWbemClassObject_AddRef;
    EnumVtbl.Release = FakeIEnumWbemClassObject_Release;
    EnumVtbl.Clone = Enum_Clone;
    EnumVtbl.Reset = Enum_Reset;
    EnumVtbl.Next = Enum_Next;
    EnumVtbl.NextAsync = Enum_NextAsync;
    EnumVtbl.Skip = Enum_Skip;

    InitFake(&Object, &ObjectVtbl, &IID_IWbemObjectAccess, 'O', FALSE);
    InitFake(&OutObject, &ObjectVtbl, &IID_IWbemObjectAccess, 'X', FALSE);
    InitFake(&Qualifiers, &QualifiersVtbl, &IID_IWbemQualifierSet, 'Q', FALSE);
    InitFake(&Threading, &ThreadingVtbl, &IID_IComThreadingInfo, 'T', FALSE);
    InitFake(&Services, &ServicesVtbl, &IID_IWbemServices, 'S', HasSecurity);
    InitFake(&Enum, &EnumVtbl, &IID_IEnumWbemClassObject, 'E', HasSecurity);
    InitFake(&Sink, &UnknownVtbl, NULL, 'K', HasSecurity);
    InitFake(&CallResult, &UnknownVtbl, &IID_IWbemCallResult, 'C', HasSecurity);
    ServicesResult = S_OK;
    ResetLog();
}

#define GET(Type, Name) ((Type)GetProcAddress(Module, Name))

#define ok_log(Expected) ok_log_(__LINE__, Expected)
static void
ok_log_(int Line, const char *Expected)
{
    ok_(__FILE__, Line)(!strcmp(Log, Expected), "log is \"%s\", expected \"%s\"\n", Log, Expected);
}

static BOOL
LoadWmiNetUtils(void)
{
    static const PCWSTR Values[] = { L"InstallRootArm64", L"InstallRoot" };
    WCHAR Path[MAX_PATH];
    DWORD Size;
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Values) && !Module; i++)
    {
        Size = sizeof(Path);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\.NETFramework", Values[i], RRF_RT_REG_SZ,
                         NULL, Path, &Size) != ERROR_SUCCESS)
            continue;
        if (FAILED(StringCchCatW(Path, ARRAYSIZE(Path), L"\\v4.0.30319\\wminet_utils.dll")))
            continue;
        Module = LoadLibraryW(Path);
    }
    return Module != NULL;
}

static void
TestExports(void)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(ExportNames); i++)
        ok(GetProcAddress(Module, ExportNames[i]) != NULL, "%s is not exported\n", ExportNames[i]);
}

static void
TestClassObject(void)
{
    VARIANT Value;
    CIMTYPE Type;
    LONG Flavor, Handle;
    SAFEARRAY *Names;
    BSTR Name;
    void *Out, *Out2;
    HRESULT hr;
    static const WCHAR Prop[] = L"Prop";

    InitFakes(FALSE);
    Out = NULL;
    hr = GET(POUT_PTR, "GetQualifierSet")(3, &Object.Access, &Out);
    ok_hex(hr, FAKE_HR(3));
    ok_log("O:GetQualifierSet");
    ok(Args[0] == (ULONG_PTR)&Out, "GetQualifierSet got %p\n", (void *)Args[0]);
    ok(Out == &Qualifiers.Qualifiers, "GetQualifierSet returned %p\n", Out);
    ok_long(Qualifiers.Ref, 1);
    ok_long(Object.Ref, 1);

    ResetLog();
    hr = GET(PGET, "Get")(4, &Object.Access, Prop, 0x11, &Value, &Type, &Flavor);
    ok_hex(hr, FAKE_HR(4));
    ok_log("O:Get");
    ok(Args[0] == (ULONG_PTR)Prop && Args[1] == 0x11 && Args[2] == (ULONG_PTR)&Value &&
       Args[3] == (ULONG_PTR)&Type && Args[4] == (ULONG_PTR)&Flavor, "Get arguments differ\n");

    ResetLog();
    hr = GET(PPUT, "Put")(5, &Object.Access, Prop, 0x12, &Value, CIM_STRING);
    ok_hex(hr, FAKE_HR(5));
    ok_log("O:Put");
    ok(Args[0] == (ULONG_PTR)Prop && Args[1] == 0x12 && Args[2] == (ULONG_PTR)&Value && Args[3] == CIM_STRING,
       "Put arguments differ\n");

    ResetLog();
    hr = GET(PNAME, "Delete")(6, &Object.Access, Prop);
    ok_hex(hr, FAKE_HR(6));
    ok_log("O:Delete");
    ok(Args[0] == (ULONG_PTR)Prop, "Delete arguments differ\n");

    ResetLog();
    hr = GET(PGET_NAMES, "GetNames")(7, &Object.Access, Prop, 0x13, &Value, &Names);
    ok_hex(hr, FAKE_HR(7));
    ok_log("O:GetNames");
    ok(Args[0] == (ULONG_PTR)Prop && Args[1] == 0x13 && Args[2] == (ULONG_PTR)&Value &&
       Args[3] == (ULONG_PTR)&Names, "GetNames arguments differ\n");

    ResetLog();
    hr = GET(PFLAGS, "BeginEnumeration")(8, &Object.Access, 0x14);
    ok_hex(hr, FAKE_HR(8));
    ok_log("O:BeginEnumeration");
    ok(Args[0] == 0x14, "BeginEnumeration arguments differ\n");

    ResetLog();
    hr = GET(PNEXT, "Next")(9, &Object.Access, 0x15, &Name, &Value, &Type, &Flavor);
    ok_hex(hr, FAKE_HR(9));
    ok_log("O:Next");
    ok(Args[0] == 0x15 && Args[1] == (ULONG_PTR)&Name && Args[2] == (ULONG_PTR)&Value &&
       Args[3] == (ULONG_PTR)&Type && Args[4] == (ULONG_PTR)&Flavor, "Next arguments differ\n");

    ResetLog();
    hr = GET(PNO_ARGS, "EndEnumeration")(10, &Object.Access);
    ok_hex(hr, FAKE_HR(10));
    ok_log("O:EndEnumeration");

    ResetLog();
    hr = GET(PNAME_OUT_PTR, "GetPropertyQualifierSet")(11, &Object.Access, Prop, &Out);
    ok_hex(hr, FAKE_HR(11));
    ok_log("O:GetPropertyQualifierSet");
    ok(Args[0] == (ULONG_PTR)Prop && Args[1] == (ULONG_PTR)&Out, "GetPropertyQualifierSet arguments differ\n");

    ResetLog();
    Out = NULL;
    hr = GET(POUT_PTR, "Clone")(12, &Object.Access, &Out);
    ok_hex(hr, FAKE_HR(12));
    ok_log("O:Clone");
    ok(Args[0] == (ULONG_PTR)&Out && Out == &OutObject.Access, "Clone arguments differ\n");
    ok_long(OutObject.Ref, 1);

    ResetLog();
    hr = GET(PFLAGS_OUT_BSTR, "GetObjectText")(13, &Object.Access, 0x16, &Name);
    ok_hex(hr, FAKE_HR(13));
    ok_log("O:GetObjectText");
    ok(Args[0] == 0x16 && Args[1] == (ULONG_PTR)&Name, "GetObjectText arguments differ\n");

    ResetLog();
    hr = GET(PFLAGS_OUT_PTR, "SpawnDerivedClass")(14, &Object.Access, 0x17, &Out);
    ok_hex(hr, FAKE_HR(14));
    ok_log("O:SpawnDerivedClass");
    ok(Args[0] == 0x17 && Args[1] == (ULONG_PTR)&Out, "SpawnDerivedClass arguments differ\n");

    ResetLog();
    hr = GET(PFLAGS_OUT_PTR, "SpawnInstance")(15, &Object.Access, 0x18, &Out);
    ok_hex(hr, FAKE_HR(15));
    ok_log("O:SpawnInstance");
    ok(Args[0] == 0x18 && Args[1] == (ULONG_PTR)&Out, "SpawnInstance arguments differ\n");

    ResetLog();
    hr = GET(PFLAGS_PTR, "CompareTo")(16, &Object.Access, 0x19, &OutObject.Access);
    ok_hex(hr, FAKE_HR(16));
    ok_log("O:CompareTo");
    ok(Args[0] == 0x19 && Args[1] == (ULONG_PTR)&OutObject.Access, "CompareTo arguments differ\n");
    ok_long(OutObject.Ref, 1);

    ResetLog();
    hr = GET(PNAME_OUT_BSTR, "GetPropertyOrigin")(17, &Object.Access, Prop, &Name);
    ok_hex(hr, FAKE_HR(17));
    ok_log("O:GetPropertyOrigin");
    ok(Args[0] == (ULONG_PTR)Prop && Args[1] == (ULONG_PTR)&Name, "GetPropertyOrigin arguments differ\n");

    ResetLog();
    hr = GET(PNAME, "InheritsFrom")(18, &Object.Access, Prop);
    ok_hex(hr, FAKE_HR(18));
    ok_log("O:InheritsFrom");
    ok(Args[0] == (ULONG_PTR)Prop, "InheritsFrom arguments differ\n");

    ResetLog();
    hr = GET(PGET_METHOD, "GetMethod")(19, &Object.Access, Prop, 0x1a, &Out, &Out2);
    ok_hex(hr, FAKE_HR(19));
    ok_log("O:GetMethod");
    ok(Args[0] == (ULONG_PTR)Prop && Args[1] == 0x1a && Args[2] == (ULONG_PTR)&Out && Args[3] == (ULONG_PTR)&Out2,
       "GetMethod arguments differ\n");

    ResetLog();
    hr = GET(PPUT_METHOD, "PutMethod")(20, &Object.Access, Prop, 0x1b, &OutObject.Access, NULL);
    ok_hex(hr, FAKE_HR(20));
    ok_log("O:PutMethod");
    ok(Args[0] == (ULONG_PTR)Prop && Args[1] == 0x1b && Args[2] == (ULONG_PTR)&OutObject.Access && Args[3] == 0,
       "PutMethod arguments differ\n");

    ResetLog();
    hr = GET(PNAME, "DeleteMethod")(21, &Object.Access, Prop);
    ok_hex(hr, FAKE_HR(21));
    ok_log("O:DeleteMethod");

    ResetLog();
    hr = GET(PFLAGS, "BeginMethodEnumeration")(22, &Object.Access, 0x1c);
    ok_hex(hr, FAKE_HR(22));
    ok_log("O:BeginMethodEnumeration");
    ok(Args[0] == 0x1c, "BeginMethodEnumeration arguments differ\n");

    ResetLog();
    hr = GET(PNEXT_METHOD, "NextMethod")(23, &Object.Access, 0x1d, &Name, &Out, &Out2);
    ok_hex(hr, FAKE_HR(23));
    ok_log("O:NextMethod");
    ok(Args[0] == 0x1d && Args[1] == (ULONG_PTR)&Name && Args[2] == (ULONG_PTR)&Out && Args[3] == (ULONG_PTR)&Out2,
       "NextMethod arguments differ\n");

    ResetLog();
    hr = GET(PNO_ARGS, "EndMethodEnumeration")(24, &Object.Access);
    ok_hex(hr, FAKE_HR(24));
    ok_log("O:EndMethodEnumeration");

    ResetLog();
    hr = GET(PNAME_OUT_PTR, "GetMethodQualifierSet")(25, &Object.Access, Prop, &Out);
    ok_hex(hr, FAKE_HR(25));
    ok_log("O:GetMethodQualifierSet");

    ResetLog();
    hr = GET(PNAME_OUT_BSTR, "GetMethodOrigin")(26, &Object.Access, Prop, &Name);
    ok_hex(hr, FAKE_HR(26));
    ok_log("O:GetMethodOrigin");

    ResetLog();
    hr = GET(PGET_PROPERTY_HANDLE, "GetPropertyHandle")(27, &Object.Access, Prop, &Type, &Handle);
    ok_hex(hr, FAKE_HR(27));
    ok_log("O:GetPropertyHandle");
    ok(Args[0] == (ULONG_PTR)Prop && Args[1] == (ULONG_PTR)&Type && Args[2] == (ULONG_PTR)&Handle,
       "GetPropertyHandle arguments differ\n");

    ResetLog();
    hr = GET(PWRITE_PROPERTY_VALUE, "WritePropertyValue")(28, &Object.Access, 0x1e, 10, Prop);
    ok_hex(hr, FAKE_HR(28));
    ok_log("O:WritePropertyValue");
    ok(Args[0] == 0x1e && Args[1] == 10 && Args[2] == (ULONG_PTR)Prop, "WritePropertyValue arguments differ\n");

    ok_long(Object.Ref, 1);
}

static void
TestSlotSelection(void)
{
    HRESULT hr;

    InitFakes(FALSE);
    hr = GET(PNO_ARGS, "EndEnumeration")(24, &Object.Access);
    ok_hex(hr, FAKE_HR(10));
    ok_log("O:EndEnumeration");

    ResetLog();
    hr = GET(PFLAGS, "BeginEnumeration")(22, &Object.Access, 0x21);
    ok_hex(hr, FAKE_HR(8));
    ok_log("O:BeginEnumeration");

    ResetLog();
    hr = GET(PNAME, "Delete")(18, &Object.Access, L"x");
    ok_hex(hr, FAKE_HR(6));
    ok_log("O:Delete");

    ResetLog();
    hr = GET(PNO_ARGS, "EndMethodEnumeration")(10, &Object.Access);
    ok_hex(hr, FAKE_HR(24));
    ok_log("O:EndMethodEnumeration");

    ResetLog();
    hr = GET(PNO_ARGS, "QualifierSet_EndEnumeration")(0, &Qualifiers.Qualifiers);
    ok_hex(hr, FAKE_HR(9));
    ok_log("Q:EndEnumeration");
}

static void
TestQualifierSet(void)
{
    VARIANT Value;
    LONG Flavor;
    SAFEARRAY *Names;
    BSTR Name;
    HRESULT hr;
    static const WCHAR Qual[] = L"Qual";

    InitFakes(FALSE);
    hr = GET(PQUALIFIER_GET, "QualifierSet_Get")(3, &Qualifiers.Qualifiers, Qual, 0x31, &Value, &Flavor);
    ok_hex(hr, FAKE_HR(3));
    ok_log("Q:Get");
    ok(Args[0] == (ULONG_PTR)Qual && Args[1] == 0x31 && Args[2] == (ULONG_PTR)&Value && Args[3] == (ULONG_PTR)&Flavor,
       "QualifierSet_Get arguments differ\n");

    ResetLog();
    hr = GET(PQUALIFIER_PUT, "QualifierSet_Put")(4, &Qualifiers.Qualifiers, Qual, &Value, 0x32);
    ok_hex(hr, FAKE_HR(4));
    ok_log("Q:Put");
    ok(Args[0] == (ULONG_PTR)Qual && Args[1] == (ULONG_PTR)&Value && Args[2] == 0x32,
       "QualifierSet_Put arguments differ\n");

    ResetLog();
    hr = GET(PNAME, "QualifierSet_Delete")(5, &Qualifiers.Qualifiers, Qual);
    ok_hex(hr, FAKE_HR(5));
    ok_log("Q:Delete");

    ResetLog();
    hr = GET(PQUALIFIER_GET_NAMES, "QualifierSet_GetNames")(6, &Qualifiers.Qualifiers, 0x33, &Names);
    ok_hex(hr, FAKE_HR(6));
    ok_log("Q:GetNames");
    ok(Args[0] == 0x33 && Args[1] == (ULONG_PTR)&Names, "QualifierSet_GetNames arguments differ\n");

    ResetLog();
    hr = GET(PFLAGS, "QualifierSet_BeginEnumeration")(7, &Qualifiers.Qualifiers, 0x34);
    ok_hex(hr, FAKE_HR(7));
    ok_log("Q:BeginEnumeration");

    ResetLog();
    hr = GET(PQUALIFIER_NEXT, "QualifierSet_Next")(8, &Qualifiers.Qualifiers, 0x35, &Name, &Value, &Flavor);
    ok_hex(hr, FAKE_HR(8));
    ok_log("Q:Next");
    ok(Args[0] == 0x35 && Args[1] == (ULONG_PTR)&Name && Args[2] == (ULONG_PTR)&Value && Args[3] == (ULONG_PTR)&Flavor,
       "QualifierSet_Next arguments differ\n");

    ResetLog();
    hr = GET(PNO_ARGS, "QualifierSet_EndEnumeration")(9, &Qualifiers.Qualifiers);
    ok_hex(hr, FAKE_HR(9));
    ok_log("Q:EndEnumeration");
    ok_long(Qualifiers.Ref, 1);
}

static void
TestApartmentType(void)
{
    IComThreadingInfo *Info;
    APTTYPE Type;
    HRESULT hr;

    InitFakes(FALSE);
    Type = APTTYPE_CURRENT;
    hr = GET(PGET_APARTMENT_TYPE, "GetCurrentApartmentType")(3, &Threading.Threading, &Type);
    ok_hex(hr, FAKE_HR(3));
    ok_log("T:GetCurrentApartmentType");
    ok(Args[0] == (ULONG_PTR)&Type && Type == APTTYPE_NA, "type %d\n", Type);

    hr = CoGetObjectContext(&IID_IComThreadingInfo, (void **)&Info);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    Type = APTTYPE_CURRENT;
    hr = GET(PGET_APARTMENT_TYPE, "GetCurrentApartmentType")(3, Info, &Type);
    ok_hex(hr, S_OK);
    ok(Type == APTTYPE_MTA, "type %d\n", Type);
    IComThreadingInfo_Release(Info);
}

static void
TestErrorInfo(void)
{
    PGET_ERROR_INFO GetErrorInfoExport = GET(PGET_ERROR_INFO, "GetErrorInfo");
    ICreateErrorInfo *Create;
    IErrorInfo *Info, *Result, *Left;
    IUnknown *Unknown, *Unknown2, *InfoUnknown;
    BSTR String;
    GUID Guid;
    DWORD Context;
    HRESULT hr;

    SetErrorInfo(0, NULL);
    Result = GetErrorInfoExport();
    ok(Result == (IErrorInfo *)(LONG_PTR)-1, "GetErrorInfo returned %p\n", Result);

    hr = CreateErrorInfo(&Create);
    ok_hex(hr, S_OK);
    if (FAILED(hr))
        return;
    ICreateErrorInfo_SetDescription(Create, (LPOLESTR)L"desc");
    ICreateErrorInfo_SetSource(Create, (LPOLESTR)L"src");
    ICreateErrorInfo_SetGUID(Create, &IID_IWbemServices);
    ICreateErrorInfo_SetHelpFile(Create, (LPOLESTR)L"help");
    ICreateErrorInfo_SetHelpContext(Create, 42);
    hr = ICreateErrorInfo_QueryInterface(Create, &IID_IErrorInfo, (void **)&Info);
    ok_hex(hr, S_OK);
    ICreateErrorInfo_Release(Create);
    if (FAILED(hr))
        return;
    hr = SetErrorInfo(0, Info);
    ok_hex(hr, S_OK);
    Result = GetErrorInfoExport();
    ok(Result && Result != (IErrorInfo *)(LONG_PTR)-1 && Result != Info, "GetErrorInfo returned %p, info %p\n",
       Result, Info);
    Left = (IErrorInfo *)0xdeadbeef;
    hr = GetErrorInfo(0, &Left);
    ok_hex(hr, S_FALSE);
    ok(Left == NULL, "error info %p is still set\n", Left);
    if (!Result || Result == (IErrorInfo *)(LONG_PTR)-1)
    {
        IErrorInfo_Release(Info);
        return;
    }

    Unknown = Unknown2 = InfoUnknown = NULL;
    ok_hex(IErrorInfo_QueryInterface(Result, &IID_IUnknown, (void **)&Unknown), S_OK);
    ok_hex(IErrorInfo_QueryInterface(Result, &IID_IUnknown, (void **)&Unknown2), S_OK);
    ok_hex(IErrorInfo_QueryInterface(Info, &IID_IUnknown, (void **)&InfoUnknown), S_OK);
    ok(Unknown && Unknown == Unknown2 && Unknown != InfoUnknown, "identity %p %p, info %p\n", Unknown, Unknown2,
       InfoUnknown);
    if (Unknown)
        IUnknown_Release(Unknown);
    if (Unknown2)
        IUnknown_Release(Unknown2);
    if (InfoUnknown)
        IUnknown_Release(InfoUnknown);
    Unknown = (IUnknown *)0xdeadbeef;
    ok_hex(IErrorInfo_QueryInterface(Result, &IID_IWbemClassObject, (void **)&Unknown), E_NOINTERFACE);

    String = NULL;
    ok_hex(IErrorInfo_GetDescription(Result, &String), S_OK);
    ok(String && !wcscmp(String, L"desc"), "description %s\n", wine_dbgstr_w(String));
    SysFreeString(String);
    String = NULL;
    ok_hex(IErrorInfo_GetSource(Result, &String), S_OK);
    ok(String && !wcscmp(String, L"src"), "source %s\n", wine_dbgstr_w(String));
    SysFreeString(String);
    String = NULL;
    ok_hex(IErrorInfo_GetHelpFile(Result, &String), S_OK);
    ok(String && !wcscmp(String, L"help"), "help file %s\n", wine_dbgstr_w(String));
    SysFreeString(String);
    memset(&Guid, 0, sizeof(Guid));
    ok_hex(IErrorInfo_GetGUID(Result, &Guid), S_OK);
    ok(IsEqualGUID(&Guid, &IID_IWbemServices), "guid %s\n", wine_dbgstr_guid(&Guid));
    Context = 0;
    ok_hex(IErrorInfo_GetHelpContext(Result, &Context), S_OK);
    ok_long(Context, 42);
    ok_long(IErrorInfo_Release(Result), 0);
    ok_long(IErrorInfo_Release(Info), 0);
}

typedef struct _FAKE_ERROR
{
    IErrorInfo IErrorInfo_iface;
    LONG Ref;
} FAKE_ERROR;

static FAKE_ERROR FakeError;

static HRESULT STDMETHODCALLTYPE
Err_QueryInterface(IErrorInfo *This, REFIID Iid, void **Object)
{
    LogEvent("R:QI(%s)", IidName(Iid));
    if (IsEqualIID(Iid, &IID_IUnknown) || IsEqualIID(Iid, &IID_IErrorInfo))
    {
        *Object = This;
        InterlockedIncrement(&FakeError.Ref);
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
Err_AddRef(IErrorInfo *This)
{
    LogEvent("R:AddRef");
    return InterlockedIncrement(&FakeError.Ref);
}

static ULONG STDMETHODCALLTYPE
Err_Release(IErrorInfo *This)
{
    LogEvent("R:Release");
    return InterlockedDecrement(&FakeError.Ref);
}

static HRESULT STDMETHODCALLTYPE
Err_GetGUID(IErrorInfo *This, GUID *Guid)
{
    LogEvent("R:GetGUID");
    *Guid = IID_IWbemServices;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Err_GetSource(IErrorInfo *This, BSTR *Source)
{
    LogEvent("R:GetSource");
    *Source = SysAllocString(L"fsrc");
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Err_GetDescription(IErrorInfo *This, BSTR *Description)
{
    LogEvent("R:GetDescription");
    *Description = SysAllocString(L"fdesc");
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Err_GetHelpFile(IErrorInfo *This, BSTR *HelpFile)
{
    LogEvent("R:GetHelpFile");
    *HelpFile = SysAllocString(L"fhelp");
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE
Err_GetHelpContext(IErrorInfo *This, DWORD *Context)
{
    LogEvent("R:GetHelpContext");
    *Context = 7;
    return S_OK;
}

static IErrorInfoVtbl FakeErrorVtbl =
{
    Err_QueryInterface,
    Err_AddRef,
    Err_Release,
    Err_GetGUID,
    Err_GetSource,
    Err_GetDescription,
    Err_GetHelpFile,
    Err_GetHelpContext,
};

static const GUID IID_IManagedObject = { 0xc3fcc19e, 0xa970, 0x11d2, { 0x8b, 0x5a, 0x00, 0xa0, 0xc9, 0xb7, 0xc9, 0xc4 } };

#define ok_qi(Unknown, Iid, Expected, ExpectedLog) ok_qi_(__LINE__, (IUnknown *)(Unknown), Iid, Expected, ExpectedLog)
static void
ok_qi_(int Line, IUnknown *Unknown, REFIID Iid, HRESULT Expected, const char *ExpectedLog)
{
    IUnknown *Result = (IUnknown *)0xdeadbeef;
    HRESULT hr;

    ResetLog();
    hr = IUnknown_QueryInterface(Unknown, Iid, (void **)&Result);
    ok_(__FILE__, Line)(hr == Expected, "QI %s returned %#lx, expected %#lx\n", IidName(Iid), hr, Expected);
    if (SUCCEEDED(hr))
        IUnknown_Release(Result);
    else
        ok_(__FILE__, Line)(Result == NULL, "QI %s returned %p\n", IidName(Iid), Result);
    ok_log_(Line, ExpectedLog);
}

static void
TestErrorInfoFake(void)
{
    PGET_ERROR_INFO GetErrorInfoExport = GET(PGET_ERROR_INFO, "GetErrorInfo");
    PINITIALIZE Initialize = GET(PINITIALIZE, "Initialize");
    IErrorInfo *Result;
    BSTR String = NULL;

    FakeError.IErrorInfo_iface.lpVtbl = &FakeErrorVtbl;
    FakeError.Ref = 1;
    ok_hex(SetErrorInfo(0, &FakeError.IErrorInfo_iface), S_OK);
    Result = GetErrorInfoExport();
    ok(Result && Result != (IErrorInfo *)(LONG_PTR)-1 && Result != &FakeError.IErrorInfo_iface,
       "GetErrorInfo returned %p\n", Result);
    ok_long(FakeError.Ref, 3);
    if (!Result || Result == (IErrorInfo *)(LONG_PTR)-1 || Result == &FakeError.IErrorInfo_iface)
        return;
    ok_qi(Result, &IID_IUnknown, S_OK, "");
    ok_qi(Result, &IID_IMultiQI, E_NOINTERFACE, "");
    ok_qi(Result, &IID_IClientSecurity, E_NOINTERFACE, "");
    ok_qi(Result, &IID_IMarshal, E_NOINTERFACE, "");
    ok_qi(Result, &IID_IManagedObject, E_NOINTERFACE, "");
    ResetLog();
    ok_hex(IErrorInfo_GetDescription(Result, &String), S_OK);
    ok(String && !wcscmp(String, L"fdesc"), "description %s\n", wine_dbgstr_w(String));
    ok_log("R:GetDescription");
    SysFreeString(String);
    ResetLog();
    ok_long(IErrorInfo_Release(Result), 0);
    ok_log("R:Release R:Release");
    ok_long(FakeError.Ref, 1);

    ok_hex(Initialize(TRUE), S_OK);
    FakeError.Ref = 1;
    ok_hex(SetErrorInfo(0, &FakeError.IErrorInfo_iface), S_OK);
    Result = GetErrorInfoExport();
    ok(Result == &FakeError.IErrorInfo_iface, "GetErrorInfo returned %p\n", Result);
    ok_long(FakeError.Ref, 2);
    if (Result == &FakeError.IErrorInfo_iface)
        IErrorInfo_Release(Result);
    ok_long(FakeError.Ref, 1);
    ok_hex(Initialize(FALSE), S_OK);
}

static void
TestInitialize(void)
{
    ok_hex(GET(PINITIALIZE, "Initialize")(FALSE), S_OK);
    ok_hex(GET(PINITIALIZE, "Initialize")(TRUE), S_OK);
    ok_hex(GET(PINITIALIZE, "Initialize")(FALSE), S_OK);
}

static void
TestVerifyClientKey(void)
{
    GET(PVERIFY_CLIENT_KEY, "VerifyClientKey")();
}


typedef struct _BLESS_CASE
{
    PCWSTR User;
    PCWSTR Password;
    PCWSTR Authority;
    LONG ImpLevel;
    LONG AuthnLevel;
} BLESS_CASE;

static const BLESS_CASE BlessCases[] =
{
    { NULL, NULL, NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"", NULL, L"", RPC_C_IMP_LEVEL_IMPERSONATE, -1 },
    { NULL, NULL, NULL, RPC_C_IMP_LEVEL_DEFAULT, RPC_C_AUTHN_LEVEL_DEFAULT },
    { NULL, L"pw", NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { NULL, NULL, L"ntlmdomain:AUTH", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { NULL, NULL, L"kerberos:host/srv", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"DOM\\usr", L"pw", NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"DOM\\usr", NULL, NULL, RPC_C_IMP_LEVEL_IMPERSONATE, -1 },
    { L"usr", L"pw", NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"usr@dom.example", L"pw", NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"usr", L"pw", L"ntlmdomain:AUTH", RPC_C_IMP_LEVEL_DELEGATE, RPC_C_AUTHN_LEVEL_CONNECT },
    { L"DOM\\usr", L"pw", L"ntlmdomain:AUTH", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"usr", L"pw", L"kerberos:host/srv", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"usr", L"pw", L"bogus:x", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"", L"pw", L"", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"DOM\\usr", L"pw", L"kerberos:host/srv", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"usr", L"pw", L"ntlmdomain:", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"usr", L"pw", L"kerberos:", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"usr", L"pw", L"NTLMDOMAIN:AUTH", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"usr", L"pw", L"Kerberos:host/srv", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { NULL, NULL, L"bogus:x", RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { NULL, NULL, L"ntlmdomain:AUTH", RPC_C_IMP_LEVEL_IMPERSONATE, -1 },
    { L"\\usr", L"pw", NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"DOM\\", L"pw", NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"A\\B\\usr", L"pw", NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { L"usr", L"", NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY },
    { NULL, NULL, NULL, -1, -1 },
    { NULL, NULL, NULL, RPC_C_IMP_LEVEL_IMPERSONATE, 7 },
    { L"usr", L"pw", L"ntlmdomain:AUTH", RPC_C_IMP_LEVEL_IMPERSONATE, -1 },
};

typedef struct _EXPECTED
{
    HRESULT Result;
    const char *Log;
} EXPECTED;

static const EXPECTED BlessExpected[3][ARRAYSIZE(BlessCases)] =
{
    {
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,-1,0,default,2,3,null,0x20)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,-1,0,default,0,0,null,0x20)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,null,0x20)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,'host/srv',6,3,null,0x20)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr','DOM','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr','DOM','pw',0x2},0)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,2,3,{'usr','DOM',null,0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,2,3,{'usr','DOM',null,0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr',null,'pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr@dom.example',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr@dom.example',null,'pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,2,4,{'usr','AUTH','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,2,4,{'usr','AUTH','pw',0x2},0)" },
        { 0x80070057, "" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,'host/srv',6,3,{'usr',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,'host/srv',6,3,{'usr',null,'pw',0x2},0)" },
        { 0x80070057, "" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,'host/srv',6,3,{'usr','DOM','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,'host/srv',6,3,{'usr','DOM','pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr',null,'pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,'',6,3,{'usr',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,'',6,3,{'usr',null,'pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr','AUTH','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr','AUTH','pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,'host/srv',6,3,{'usr',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,'host/srv',6,3,{'usr',null,'pw',0x2},0)" },
        { 0x80070057, "" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,2,3,null,0x20)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr','','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr','','pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{null,'DOM','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{null,'DOM','pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'B\\usr','A','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'B\\usr','A','pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr',null,'',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr',null,'',0x2},0)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,-1,0,default,2,-1,null,0x20)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,-1,0,default,7,3,null,0x20)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,2,3,{'usr','AUTH','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,2,3,{'usr','AUTH','pw',0x2},0)" },
    },
    {
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,16,1,default,6,3,null,0x20)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,16,1,default,4,3,null,0x20)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,16,1,default,0,0,null,0x20)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,16,1,default,6,3,null,0x20)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,null,0x20)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,'host/srv',6,3,null,0x20)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr','DOM','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr','DOM','pw',0x2},0)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,4,3,{'usr','DOM',null,0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,4,3,{'usr','DOM',null,0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr',null,'pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr@dom.example',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr@dom.example',null,'pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,2,4,{'usr','AUTH','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,2,4,{'usr','AUTH','pw',0x2},0)" },
        { 0x80070057, "" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,'host/srv',6,3,{'usr',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,'host/srv',6,3,{'usr',null,'pw',0x2},0)" },
        { 0x80070057, "" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,16,1,default,6,3,null,0x20)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,'host/srv',6,3,{'usr','DOM','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,'host/srv',6,3,{'usr','DOM','pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr',null,'pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,'',6,3,{'usr',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,'',6,3,{'usr',null,'pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr','AUTH','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr','AUTH','pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,'host/srv',6,3,{'usr',null,'pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,'host/srv',6,3,{'usr',null,'pw',0x2},0)" },
        { 0x80070057, "" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,4,3,null,0x20)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr','','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr','','pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{null,'DOM','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{null,'DOM','pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'B\\usr','A','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'B\\usr','A','pw',0x2},0)" },
        { S_OK, "S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,6,3,{'usr',null,'',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,6,3,{'usr',null,'',0x2},0)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,16,1,default,4,-1,null,0x20)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,16,1,default,7,3,null,0x20)" },
        { S_OK, "S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) S:SetBlanket(iface,9,0,default,4,3,{'usr','AUTH','pw',0x2},0) S:QI(IClientSecurity) S:SetBlanket(unk,9,0,default,4,3,{'usr','AUTH','pw',0x2},0)" },
    },
    {
        { 0x80004002, "S:QI(IClientSecurity) S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IClientSecurity) S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IClientSecurity) S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IClientSecurity) S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IClientSecurity) S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80070057, "" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80070057, "" },
        { 0x80004002, "S:QI(IClientSecurity) S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80070057, "" },
        { 0x80004002, "S:QI(IClientSecurity) S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IClientSecurity) S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IClientSecurity) S:QI(IUnknown) S:QI(IClientSecurity)" },
        { 0x80004002, "S:QI(IClientSecurity) S:QI(IUnknown) S:QI(IClientSecurity)" },
    },
};
static const EXPECTED WrapperExpected[7][8] =
{
    {
        { S_OK, "S:ExecQuery E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:ExecNotificationQuery E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:CreateInstanceEnum E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:CreateClassEnum E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:PutInstance C:QI(IClientSecurity) C:QueryBlanket(iface) C:QI(IUnknown) C:QI(IClientSecurity) C:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:PutInstance" },
        { S_OK, "S:PutClass C:QI(IClientSecurity) C:QueryBlanket(iface) C:QI(IUnknown) C:QI(IClientSecurity) C:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "E:Clone E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
    },
    {
        { S_OK, "S:ExecQuery E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,16,1,default,6,3,null,0x20)" },
        { S_OK, "S:ExecNotificationQuery E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,16,1,default,6,3,null,0x20)" },
        { S_OK, "S:CreateInstanceEnum E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,16,1,default,6,3,null,0x20)" },
        { S_OK, "S:CreateClassEnum E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,16,1,default,6,3,null,0x20)" },
        { S_OK, "S:PutInstance C:QI(IClientSecurity) C:QueryBlanket(iface) C:QI(IUnknown) C:QI(IClientSecurity) C:SetBlanket(iface,16,1,default,6,3,null,0x20)" },
        { S_OK, "S:PutInstance" },
        { S_OK, "S:PutClass C:QI(IClientSecurity) C:QueryBlanket(iface) C:QI(IUnknown) C:QI(IClientSecurity) C:SetBlanket(iface,16,1,default,6,3,null,0x20)" },
        { S_OK, "E:Clone E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,16,1,default,6,3,null,0x20)" },
    },
    {
        { S_OK, "S:ExecQuery E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,9,0,default,6,3,{'usr','DOM','pw',0x2},0) E:QI(IClientSecurity) E:SetBlanket(unk,9,0,default,6,3,{'usr','DOM','pw',0x2},0)" },
        { S_OK, "S:ExecNotificationQuery E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,9,0,default,6,3,{'usr','DOM','pw',0x2},0) E:QI(IClientSecurity) E:SetBlanket(unk,9,0,default,6,3,{'usr','DOM','pw',0x2},0)" },
        { S_OK, "S:CreateInstanceEnum E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,9,0,default,6,3,{'usr','DOM','pw',0x2},0) E:QI(IClientSecurity) E:SetBlanket(unk,9,0,default,6,3,{'usr','DOM','pw',0x2},0)" },
        { S_OK, "S:CreateClassEnum E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,9,0,default,6,3,{'usr','DOM','pw',0x2},0) E:QI(IClientSecurity) E:SetBlanket(unk,9,0,default,6,3,{'usr','DOM','pw',0x2},0)" },
        { S_OK, "S:PutInstance C:QI(IUnknown) C:QI(IClientSecurity) C:SetBlanket(iface,9,0,default,6,3,{'usr','DOM','pw',0x2},0) C:QI(IClientSecurity) C:SetBlanket(unk,9,0,default,6,3,{'usr','DOM','pw',0x2},0)" },
        { S_OK, "S:PutInstance" },
        { S_OK, "S:PutClass C:QI(IUnknown) C:QI(IClientSecurity) C:SetBlanket(iface,9,0,default,6,3,{'usr','DOM','pw',0x2},0) C:QI(IClientSecurity) C:SetBlanket(unk,9,0,default,6,3,{'usr','DOM','pw',0x2},0)" },
        { S_OK, "E:Clone E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,9,0,default,6,3,{'usr','DOM','pw',0x2},0) E:QI(IClientSecurity) E:SetBlanket(unk,9,0,default,6,3,{'usr','DOM','pw',0x2},0)" },
    },
    {
        { 0x80004002, "S:ExecQuery E:QI(IClientSecurity) E:QI(IUnknown) E:QI(IClientSecurity)" },
        { 0x80004002, "S:ExecNotificationQuery E:QI(IClientSecurity) E:QI(IUnknown) E:QI(IClientSecurity)" },
        { 0x80004002, "S:CreateInstanceEnum E:QI(IClientSecurity) E:QI(IUnknown) E:QI(IClientSecurity)" },
        { 0x80004002, "S:CreateClassEnum E:QI(IClientSecurity) E:QI(IUnknown) E:QI(IClientSecurity)" },
        { 0x80004002, "S:PutInstance C:QI(IClientSecurity) C:QI(IUnknown) C:QI(IClientSecurity)" },
        { S_OK, "S:PutInstance" },
        { 0x80004002, "S:PutClass C:QI(IClientSecurity) C:QI(IUnknown) C:QI(IClientSecurity)" },
        { 0x80004002, "E:Clone E:QI(IClientSecurity) E:QI(IUnknown) E:QI(IClientSecurity)" },
    },
    {
        { 0x80004002, "S:ExecQuery E:QI(IUnknown) E:QI(IClientSecurity)" },
        { 0x80004002, "S:ExecNotificationQuery E:QI(IUnknown) E:QI(IClientSecurity)" },
        { 0x80004002, "S:CreateInstanceEnum E:QI(IUnknown) E:QI(IClientSecurity)" },
        { 0x80004002, "S:CreateClassEnum E:QI(IUnknown) E:QI(IClientSecurity)" },
        { 0x80004002, "S:PutInstance C:QI(IUnknown) C:QI(IClientSecurity)" },
        { S_OK, "S:PutInstance" },
        { 0x80004002, "S:PutClass C:QI(IUnknown) C:QI(IClientSecurity)" },
        { 0x80004002, "E:Clone E:QI(IUnknown) E:QI(IClientSecurity)" },
    },
    {
        { 0x80041003, "S:ExecQuery" },
        { 0x80041003, "S:ExecNotificationQuery" },
        { 0x80041003, "S:CreateInstanceEnum" },
        { 0x80041003, "S:CreateClassEnum" },
        { 0x80041003, "S:PutInstance" },
        { S_OK, NULL },
        { 0x80041003, "S:PutClass" },
        { 0x80041003, "E:Clone" },
    },
    {
        { S_OK, "S:ExecQuery E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:ExecNotificationQuery E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:CreateInstanceEnum E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:CreateClassEnum E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "S:PutInstance C:QI(IClientSecurity) C:QueryBlanket(iface) C:QI(IUnknown) C:QI(IClientSecurity) C:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { 0x00000001, "S:PutInstance" },
        { S_OK, "S:PutClass C:QI(IClientSecurity) C:QueryBlanket(iface) C:QI(IUnknown) C:QI(IClientSecurity) C:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
        { S_OK, "E:Clone E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) E:SetBlanket(iface,-1,0,default,6,3,null,0x20)" },
    },
};

static BSTR
AllocOptional(PCWSTR String)
{
    return String ? SysAllocString(String) : NULL;
}

static void
TestBless(void)
{
    PBLESS Bless = GET(PBLESS, "BlessIWbemServices");
    PBLESS BlessObject = GET(PBLESS, "BlessIWbemServicesObject");
    BSTR User, Password, Authority;
    HRESULT hr;
    ULONG i, Mode;

    for (Mode = 0; Mode < 3; Mode++)
    {
        for (i = 0; i < ARRAYSIZE(BlessCases); i++)
        {
            User = AllocOptional(BlessCases[i].User);
            Password = AllocOptional(BlessCases[i].Password);
            Authority = AllocOptional(BlessCases[i].Authority);
            InitFakes(Mode != 2);
            Services.QueryBlanketOk = (Mode == 1);
            hr = Bless(&Services.Unknown, User, Password, Authority, BlessCases[i].ImpLevel, BlessCases[i].AuthnLevel);
            ok(hr == BlessExpected[Mode][i].Result, "mode %lu case %lu: returned %#lx, expected %#lx\n", Mode, i, hr,
               BlessExpected[Mode][i].Result);
            ok(!strcmp(Log, BlessExpected[Mode][i].Log), "mode %lu case %lu: log is \"%s\", expected \"%s\"\n", Mode, i,
               Log, BlessExpected[Mode][i].Log);
            ok(Services.Ref == 1, "mode %lu case %lu: ref %ld\n", Mode, i, Services.Ref);
            SysFreeString(User);
            SysFreeString(Password);
            SysFreeString(Authority);
        }
    }

    InitFakes(TRUE);
    hr = BlessObject(&Sink.Unknown, NULL, NULL, NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY);
    ok_hex(hr, S_OK);
    ok_log("K:QI(IClientSecurity) K:QueryBlanket(iface) K:QI(IUnknown) K:QI(IClientSecurity) "
           "K:SetBlanket(iface,-1,0,default,6,3,null,0x20)");
    ok_long(Sink.Ref, 1);

    InitFakes(TRUE);
    hr = BlessObject(&Services.Unknown, NULL, NULL, NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY);
    ok_hex(hr, S_OK);
    ok_log("S:QI(IClientSecurity) S:QueryBlanket(iface) S:QI(IUnknown) S:QI(IClientSecurity) "
           "S:SetBlanket(iface,-1,0,default,6,3,null,0x20)");

    ResetLog();
    ok_hex(Bless(NULL, NULL, NULL, NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY), E_INVALIDARG);
    ok_hex(BlessObject(NULL, NULL, NULL, NULL, RPC_C_IMP_LEVEL_IMPERSONATE, RPC_C_AUTHN_LEVEL_PKT_PRIVACY),
           E_INVALIDARG);
    ok_log("");
}

static void
CheckEnumResult(int Line, const char *What, ULONG Mode, HRESULT hr, const EXPECTED *Expected,
                IEnumWbemClassObject *Enumerator)
{
    ok_(__FILE__, Line)(hr == Expected->Result, "mode %lu %s: returned %#lx, expected %#lx\n", Mode, What, hr,
                        Expected->Result);
    ok_(__FILE__, Line)(!strcmp(Log, Expected->Log), "mode %lu %s: log is \"%s\", expected \"%s\"\n", Mode, What,
                        Log, Expected->Log);
    if (SUCCEEDED(hr))
    {
        ok_(__FILE__, Line)(Enumerator && Enumerator != &Enum.Enum, "mode %lu %s: enumerator %p\n", Mode, What,
                            Enumerator);
        if (Enumerator)
            ok_(__FILE__, Line)(IEnumWbemClassObject_Release(Enumerator) == 0, "mode %lu %s: wrapper still referenced\n",
                                Mode, What);
    }
    else
    {
        ok_(__FILE__, Line)(Enumerator == NULL, "mode %lu %s: enumerator %p\n", Mode, What, Enumerator);
    }
    ok_(__FILE__, Line)(Enum.Ref == 1, "mode %lu %s: enumerator ref %ld\n", Mode, What, Enum.Ref);
    ok_(__FILE__, Line)(Services.Ref == 1, "mode %lu %s: services ref %ld\n", Mode, What, Services.Ref);
}

static void
CheckCallResult(int Line, const char *What, ULONG Mode, HRESULT hr, const EXPECTED *Expected,
                BOOL Wanted, IWbemCallResult *Result)
{
    ok_(__FILE__, Line)(hr == Expected->Result, "mode %lu %s: returned %#lx, expected %#lx\n", Mode, What, hr,
                        Expected->Result);
    ok_(__FILE__, Line)(!strcmp(Log, Expected->Log), "mode %lu %s: log is \"%s\", expected \"%s\"\n", Mode, What,
                        Log, Expected->Log);
    if (SUCCEEDED(hr) && Wanted)
    {
        ok_(__FILE__, Line)(Result && Result != (IWbemCallResult *)&CallResult.Unknown, "mode %lu %s: result %p\n",
                            Mode, What, Result);
        if (Result)
            ok_(__FILE__, Line)(IWbemCallResult_Release(Result) == 0, "mode %lu %s: wrapper still referenced\n",
                                Mode, What);
    }
    else
    {
        ok_(__FILE__, Line)(Result == NULL, "mode %lu %s: result %p\n", Mode, What, Result);
    }
    ok_(__FILE__, Line)(CallResult.Ref == 1, "mode %lu %s: call result ref %ld\n", Mode, What, CallResult.Ref);
    ok_(__FILE__, Line)(Object.Ref == 1, "mode %lu %s: object ref %ld\n", Mode, What, Object.Ref);
}

typedef struct _WRAPPER_MODE
{
    BOOL HasSecurity;
    BOOL QueryOk;
    HRESULT Result;
    BOOL WithUser;
} WRAPPER_MODE;

static const WRAPPER_MODE WrapperModes[] =
{
    { TRUE, FALSE, S_OK, FALSE },
    { TRUE, TRUE, S_OK, FALSE },
    { TRUE, FALSE, S_OK, TRUE },
    { FALSE, FALSE, S_OK, FALSE },
    { FALSE, FALSE, S_OK, TRUE },
    { TRUE, FALSE, WBEM_E_ACCESS_DENIED, FALSE },
    { TRUE, FALSE, WBEM_S_FALSE, FALSE },
};

static void
TestServicesWrappersMode(ULONG Mode)
{
    const WRAPPER_MODE *Wrapper = &WrapperModes[Mode];
    const EXPECTED *Expected = WrapperExpected[Mode];
    BSTR Language = SysAllocString(L"WQL");
    BSTR Query = SysAllocString(L"select * from X");
    BSTR User = Wrapper->WithUser ? SysAllocString(L"DOM\\usr") : NULL;
    BSTR Password = Wrapper->WithUser ? SysAllocString(L"pw") : NULL;
    IEnumWbemClassObject *Enumerator;
    IWbemCallResult *Result;
    HRESULT hr;

#define PREPARE() do { InitFakes(Wrapper->HasSecurity); Services.QueryBlanketOk = Wrapper->QueryOk; \
                       Enum.QueryBlanketOk = Wrapper->QueryOk; CallResult.QueryBlanketOk = Wrapper->QueryOk; \
                       ServicesResult = Wrapper->Result; Enumerator = NULL; Result = NULL; } while (0)

    PREPARE();
    hr = GET(PQUERY_WMI, "ExecQueryWmi")(Language, Query, 0x30, NULL, &Enumerator, RPC_C_AUTHN_LEVEL_PKT_PRIVACY,
                                          RPC_C_IMP_LEVEL_IMPERSONATE, &Services.Services, User, Password, NULL);
    ok(Args[0] == (ULONG_PTR)Language && Args[1] == (ULONG_PTR)Query && Args[2] == 0x30 && Args[3] == 0,
       "mode %lu: ExecQuery arguments differ\n", Mode);
    CheckEnumResult(__LINE__, "ExecQueryWmi", Mode, hr, &Expected[0], Enumerator);

    PREPARE();
    hr = GET(PQUERY_WMI, "ExecNotificationQueryWmi")(Language, Query, 0x30, NULL, &Enumerator,
                                                      RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE,
                                                      &Services.Services, User, Password, NULL);
    ok(Args[0] == (ULONG_PTR)Language && Args[1] == (ULONG_PTR)Query && Args[2] == 0x30 && Args[3] == 0,
       "mode %lu: ExecNotificationQuery arguments differ\n", Mode);
    CheckEnumResult(__LINE__, "ExecNotificationQueryWmi", Mode, hr, &Expected[1], Enumerator);

    PREPARE();
    hr = GET(PENUM_WMI, "CreateInstanceEnumWmi")(Query, 0x30, NULL, &Enumerator, RPC_C_AUTHN_LEVEL_PKT_PRIVACY,
                                                  RPC_C_IMP_LEVEL_IMPERSONATE, &Services.Services, User, Password,
                                                  NULL);
    ok(Args[0] == (ULONG_PTR)Query && Args[1] == 0x30 && Args[2] == 0, "mode %lu: CreateInstanceEnum arguments differ\n",
       Mode);
    CheckEnumResult(__LINE__, "CreateInstanceEnumWmi", Mode, hr, &Expected[2], Enumerator);

    PREPARE();
    hr = GET(PENUM_WMI, "CreateClassEnumWmi")(Query, 0x30, NULL, &Enumerator, RPC_C_AUTHN_LEVEL_PKT_PRIVACY,
                                               RPC_C_IMP_LEVEL_IMPERSONATE, &Services.Services, User, Password, NULL);
    ok(Args[0] == (ULONG_PTR)Query && Args[1] == 0x30 && Args[2] == 0, "mode %lu: CreateClassEnum arguments differ\n",
       Mode);
    CheckEnumResult(__LINE__, "CreateClassEnumWmi", Mode, hr, &Expected[3], Enumerator);

    PREPARE();
    hr = GET(PPUT_WMI, "PutInstanceWmi")((IWbemClassObject *)&Object.Access, 0x30, NULL, &Result,
                                          RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE,
                                          &Services.Services, User, Password, NULL);
    ok(Args[0] == (ULONG_PTR)&Object.Access && Args[1] == 0x30 && Args[2] == 0 && Args[3] != 0,
       "mode %lu: PutInstance arguments differ\n", Mode);
    CheckCallResult(__LINE__, "PutInstanceWmi", Mode, hr, &Expected[4], TRUE, Result);

    if (Expected[5].Log)
    {
        PREPARE();
        hr = GET(PPUT_WMI, "PutInstanceWmi")((IWbemClassObject *)&Object.Access, 0x30, NULL, NULL,
                                              RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE,
                                              &Services.Services, User, Password, NULL);
        ok(Args[3] == 0, "mode %lu: PutInstance got a call result pointer\n", Mode);
        CheckCallResult(__LINE__, "PutInstanceWmi without result", Mode, hr, &Expected[5], FALSE, NULL);
    }

    PREPARE();
    hr = GET(PPUT_WMI, "PutClassWmi")((IWbemClassObject *)&Object.Access, 0x30, NULL, &Result,
                                       RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE,
                                       &Services.Services, User, Password, NULL);
    CheckCallResult(__LINE__, "PutClassWmi", Mode, hr, &Expected[6], TRUE, Result);

    PREPARE();
    hr = GET(PCLONE_ENUM, "CloneEnumWbemClassObject")(&Enumerator, RPC_C_AUTHN_LEVEL_PKT_PRIVACY,
                                                       RPC_C_IMP_LEVEL_IMPERSONATE, &Enum.Enum, User, Password, NULL);
    CheckEnumResult(__LINE__, "CloneEnumWbemClassObject", Mode, hr, &Expected[7], Enumerator);
#undef PREPARE

    SysFreeString(Language);
    SysFreeString(Query);
    SysFreeString(User);
    SysFreeString(Password);
}

static IEnumWbemClassObject *
QueryFakeEnum(void)
{
    BSTR Language = SysAllocString(L"WQL");
    BSTR Query = SysAllocString(L"select * from X");
    IEnumWbemClassObject *Enumerator = NULL;
    HRESULT hr;

    InitFakes(TRUE);
    hr = GET(PQUERY_WMI, "ExecQueryWmi")(Language, Query, 0x30, NULL, &Enumerator, RPC_C_AUTHN_LEVEL_PKT_PRIVACY,
                                          RPC_C_IMP_LEVEL_IMPERSONATE, &Services.Services, NULL, NULL, NULL);
    ok_hex(hr, S_OK);
    SysFreeString(Language);
    SysFreeString(Query);
    return SUCCEEDED(hr) ? Enumerator : NULL;
}

static void
TestEnumWrapperIdentity(void)
{
    IEnumWbemClassObject *Enumerator, *Tear = NULL, *Tear2 = NULL;
    IUnknown *Id = NULL, *Id2 = NULL, *Id3 = NULL;
    IClientSecurity *Security = NULL;
    HRESULT hr;

    Enumerator = QueryFakeEnum();
    if (!Enumerator)
        return;
    ok(Enumerator != &Enum.Enum, "enumerator is not wrapped\n");
    ok_hex(IEnumWbemClassObject_QueryInterface(Enumerator, &IID_IUnknown, (void **)&Id), S_OK);
    ok_hex(IEnumWbemClassObject_QueryInterface(Enumerator, &IID_IUnknown, (void **)&Id2), S_OK);
    ok(Id && Id == Id2 && Id != (IUnknown *)Enumerator && Id != &Enum.Unknown && Id != &Enum.Inner,
       "identity %p %p, enumerator %p\n", Id, Id2, Enumerator);
    ResetLog();
    hr = IEnumWbemClassObject_QueryInterface(Enumerator, &IID_IEnumWbemClassObject, (void **)&Tear);
    ok_hex(hr, S_OK);
    ok_log("E:QI(IEnumWbemClassObject)");
    ok(Tear && Tear != Enumerator && Tear != &Enum.Enum, "interface %p, enumerator %p\n", Tear, Enumerator);
    if (Tear)
    {
        ok_hex(IEnumWbemClassObject_QueryInterface(Tear, &IID_IUnknown, (void **)&Id3), S_OK);
        ok(Id3 == Id, "identity %p, expected %p\n", Id3, Id);
        ok_long(IEnumWbemClassObject_AddRef(Tear), 2);
        ok_long(IEnumWbemClassObject_Release(Tear), 1);
    }

    ResetLog();
    hr = IEnumWbemClassObject_QueryInterface(Enumerator, &IID_IClientSecurity, (void **)&Security);
    ok_hex(hr, S_OK);
    ok_log("E:QI(IClientSecurity)");
    ok(Security && Security != &Enum.Security, "security %p\n", Security);
    if (Security)
    {
        ResetLog();
        hr = IClientSecurity_SetBlanket(Security, (IUnknown *)Enumerator, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL,
                                        RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
        ok_hex(hr, S_OK);
        ok_log("E:SetBlanket(other,10,0,null,6,3,null,0)");
        ResetLog();
        hr = IClientSecurity_SetBlanket(Security, (IUnknown *)&Enum.Enum, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, NULL,
                                        RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE, NULL, EOAC_NONE);
        ok_hex(hr, S_OK);
        ok_log("E:SetBlanket(iface,10,0,null,6,3,null,0)");
        ResetLog();
        hr = IClientSecurity_QueryBlanket(Security, (IUnknown *)Enumerator, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
        ok_hex(hr, E_NOTIMPL);
        ok_log("E:QueryBlanket(other)");
        ok_qi(Security, &IID_IEnumWbemClassObject, S_OK, "E:QI(IEnumWbemClassObject)");
        ok_long(IClientSecurity_AddRef(Security), 2);
        ok_long(IClientSecurity_Release(Security), 1);
        IClientSecurity_Release(Security);
    }
    ok_long(IEnumWbemClassObject_AddRef(Enumerator), 2);
    ok_long(IEnumWbemClassObject_Release(Enumerator), 1);

    if (Id)
        IUnknown_Release(Id);
    if (Id2)
        IUnknown_Release(Id2);
    if (Id3)
        IUnknown_Release(Id3);
    if (Tear2)
        IEnumWbemClassObject_Release(Tear2);
    if (Tear)
        IEnumWbemClassObject_Release(Tear);
    IEnumWbemClassObject_Release(Enumerator);
}

static void
TestEnumWrapper(void)
{
    IEnumWbemClassObject *Enumerator, *Copy;
    IWbemClassObject *Objects[2];
    ULONG Returned;
    HRESULT hr;

    Enumerator = QueryFakeEnum();
    if (!Enumerator)
        return;
    ok_qi(Enumerator, &IID_IUnknown, S_OK, "");
    ok_qi(Enumerator, &IID_IEnumWbemClassObject, S_OK, "E:QI(IEnumWbemClassObject)");
    ok_qi(Enumerator, &IID_IClientSecurity, S_OK, "E:QI(IClientSecurity)");
    ok_qi(Enumerator, &IID_IMultiQI, E_NOINTERFACE, "");
    ok_qi(Enumerator, &IID_IMarshal, E_NOINTERFACE, "");
    ok_qi(Enumerator, &IID_IAgileObject, E_NOINTERFACE, "");
    ok_qi(Enumerator, &IID_IProxyManager, E_NOINTERFACE, "");
    ok_qi(Enumerator, &IID_IWbemServices, E_NOINTERFACE, "");
    ok_qi(Enumerator, &IID_IManagedObject, E_NOINTERFACE, "");

    ResetLog();
    hr = CoQueryProxyBlanket((IUnknown *)Enumerator, NULL, NULL, NULL, NULL, NULL, NULL, NULL);
    ok_hex(hr, E_NOTIMPL);
    ok_log("E:QI(IClientSecurity) E:QueryBlanket(other)");

    ResetLog();
    ok_hex(IEnumWbemClassObject_Reset(Enumerator), FAKE_HR(3));
    ok_log("E:Reset");

    ResetLog();
    Objects[0] = Objects[1] = NULL;
    Returned = 0xdead;
    hr = IEnumWbemClassObject_Next(Enumerator, 1000, 1, Objects, &Returned);
    ok_hex(hr, FAKE_HR(4));
    ok_log("E:Next(1000,1,1,1) tid 1");
    ok(Objects[0] == (IWbemClassObject *)&OutObject.Access, "object %p\n", Objects[0]);
    ok_long(Returned, 1);
    ok_long(OutObject.Ref, 2);
    if (Objects[0])
        IWbemClassObject_Release(Objects[0]);

    ResetLog();
    Copy = NULL;
    hr = IEnumWbemClassObject_Clone(Enumerator, &Copy);
    ok_hex(hr, S_OK);
    ok_log("E:Clone");
    ok(Copy == &Enum.Enum, "clone %p\n", Copy);
    if (Copy)
        IEnumWbemClassObject_Release(Copy);

    ResetLog();
    ok_long(IEnumWbemClassObject_Release(Enumerator), 0);
    ok_log("");
    ok_long(Enum.Ref, 1);
}

static void
TestCallResultWrapper(void)
{
    IWbemCallResult *Result = NULL;
    HRESULT hr;

    InitFakes(TRUE);
    hr = GET(PPUT_WMI, "PutInstanceWmi")((IWbemClassObject *)&Object.Access, 0x30, NULL, &Result,
                                          RPC_C_AUTHN_LEVEL_PKT_PRIVACY, RPC_C_IMP_LEVEL_IMPERSONATE,
                                          &Services.Services, NULL, NULL, NULL);
    ok_hex(hr, S_OK);
    ok(Result && Result != (IWbemCallResult *)&CallResult.Unknown, "call result %p\n", Result);
    if (!Result)
        return;
    ok_qi(Result, &IID_IUnknown, S_OK, "");
    ok_qi(Result, &IID_IWbemCallResult, S_OK, "C:QI(IWbemCallResult)");
    ok_qi(Result, &IID_IMultiQI, E_NOINTERFACE, "");
    ResetLog();
    ok_long(IWbemCallResult_Release(Result), 0);
    ok_log("");
    ok_long(CallResult.Ref, 1);
}

static void
TestAllowManagedObjectQI(void)
{
    PINITIALIZE Initialize = GET(PINITIALIZE, "Initialize");
    IEnumWbemClassObject *Enumerator;

    ok_hex(Initialize(TRUE), S_OK);
    Enumerator = QueryFakeEnum();
    ok(Enumerator == &Enum.Enum, "enumerator %p, expected %p\n", Enumerator, &Enum.Enum);
    ok_log("S:ExecQuery E:QI(IClientSecurity) E:QueryBlanket(iface) E:QI(IUnknown) E:QI(IClientSecurity) "
           "E:SetBlanket(iface,-1,0,default,6,3,null,0x20)");
    if (Enumerator)
        IEnumWbemClassObject_Release(Enumerator);
    ok_long(Enum.Ref, 1);

    ok_hex(Initialize(FALSE), S_OK);
    Enumerator = QueryFakeEnum();
    ok(Enumerator && Enumerator != &Enum.Enum, "enumerator %p\n", Enumerator);
    if (!Enumerator)
        return;
    Enum.Iid = &IID_IManagedObject;
    ok_qi(Enumerator, &IID_IManagedObject, E_NOINTERFACE, "");
    Enum.Iid = &IID_IEnumWbemClassObject;
    IEnumWbemClassObject_Release(Enumerator);
    ok_long(Enum.Ref, 1);
}

static void
TestServicesWrappers(void)
{
    ULONG i;

    TestEnumWrapper();
    TestEnumWrapperIdentity();
    TestCallResultWrapper();
    TestAllowManagedObjectQI();
    for (i = 0; i < ARRAYSIZE(WrapperModes); i++)
        TestServicesWrappersMode(i);
}

static void
TestConnectServer(void)
{
    static const PCWSTR Paths[] = { L"root\\cimv2", L"\\\\.\\root\\cimv2" };
    static const LONG Levels[] = { -1, RPC_C_AUTHN_LEVEL_PKT_PRIVACY };
    BSTR Path, Language, Query;
    IWbemServices *Namespace;
    IEnumWbemClassObject *Enumerator;
    IWbemClassObject *Instance;
    HMODULE Owner;
    ULONG Returned;
    HRESULT hr;
    ULONG i, j;

    Language = SysAllocString(L"WQL");
    Query = SysAllocString(L"select * from Win32_OperatingSystem");
    for (i = 0; i < ARRAYSIZE(Paths); i++)
    {
        for (j = 0; j < ARRAYSIZE(Levels); j++)
        {
            Path = SysAllocString(Paths[i]);
            Namespace = NULL;
            hr = GET(PCONNECT_SERVER, "ConnectServerWmi")(Path, NULL, NULL, NULL, 0, NULL, NULL, &Namespace,
                                                           RPC_C_IMP_LEVEL_IMPERSONATE, Levels[j]);
            ok(hr == S_OK, "%ls %ld: ConnectServerWmi returned %#lx\n", Paths[i], Levels[j], hr);
            SysFreeString(Path);
            if (FAILED(hr) || !Namespace)
                continue;

            Owner = NULL;
            GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCWSTR)Namespace->lpVtbl->ExecQuery, &Owner);
            ok(Owner == Module, "%ls %ld: namespace methods are in %p, not in wminet_utils %p\n", Paths[i], Levels[j],
               Owner, Module);
            ok_qi(Namespace, &IID_IWbemServices, S_OK, "");
            ok_qi(Namespace, &IID_IClientSecurity, S_OK, "");
            ok_qi(Namespace, &IID_IMultiQI, E_NOINTERFACE, "");
            ok_qi(Namespace, &IID_IProxyManager, E_NOINTERFACE, "");
            ok_qi(Namespace, &IID_IMarshal, E_NOINTERFACE, "");
            ok_qi(Namespace, &IID_IManagedObject, E_NOINTERFACE, "");

            Enumerator = NULL;
            hr = GET(PQUERY_WMI, "ExecQueryWmi")(Language, Query, WBEM_FLAG_RETURN_IMMEDIATELY | WBEM_FLAG_FORWARD_ONLY,
                                                  NULL, &Enumerator, Levels[j], RPC_C_IMP_LEVEL_IMPERSONATE, Namespace,
                                                  NULL, NULL, NULL);
            ok(hr == S_OK, "%ls %ld: ExecQueryWmi returned %#lx\n", Paths[i], Levels[j], hr);
            if (SUCCEEDED(hr) && Enumerator)
            {
                Instance = NULL;
                Returned = 0;
                hr = IEnumWbemClassObject_Next(Enumerator, WBEM_INFINITE, 1, &Instance, &Returned);
                ok(hr == S_OK, "%ls %ld: Next returned %#lx\n", Paths[i], Levels[j], hr);
                ok(Returned == 1, "%ls %ld: Next returned %lu objects\n", Paths[i], Levels[j], Returned);
                if (Instance)
                    IWbemClassObject_Release(Instance);
                IEnumWbemClassObject_Release(Enumerator);
            }
            ok(IWbemServices_Release(Namespace) == 0, "%ls %ld: namespace still referenced\n", Paths[i], Levels[j]);
        }
    }
    SysFreeString(Language);
    SysFreeString(Query);
}

static BOOL
GetPrivilegeCounts(ULONG *Total, ULONG *Enabled)
{
    TOKEN_PRIVILEGES *Privileges;
    HANDLE Token;
    DWORD Size = 0;
    BOOL Result = FALSE;
    ULONG i;

    *Total = *Enabled = 0;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token) &&
        !OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &Token))
        return FALSE;
    GetTokenInformation(Token, TokenPrivileges, NULL, 0, &Size);
    Privileges = HeapAlloc(GetProcessHeap(), 0, Size);
    if (Privileges && GetTokenInformation(Token, TokenPrivileges, Privileges, Size, &Size))
    {
        *Total = Privileges->PrivilegeCount;
        for (i = 0; i < Privileges->PrivilegeCount; i++)
            if (Privileges->Privileges[i].Attributes & SE_PRIVILEGE_ENABLED)
                (*Enabled)++;
        Result = TRUE;
    }
    HeapFree(GetProcessHeap(), 0, Privileges);
    CloseHandle(Token);
    return Result;
}

static BOOL
HasThreadToken(void)
{
    HANDLE Token;

    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &Token))
        return FALSE;
    CloseHandle(Token);
    return TRUE;
}

static BOOL
ImpersonateRestricted(DWORD Flags, PCSTR DeletedPrivilege, BOOL SetAll, BOOL EnableAll)
{
    HANDLE Process, Restricted, Impersonation, Thread;
    LUID_AND_ATTRIBUTES Delete;
    BYTE Buffer[2048];
    TOKEN_PRIVILEGES *Privileges = (TOKEN_PRIVILEGES *)Buffer;
    DWORD Size, i;
    BOOL Result = FALSE;

    if (DeletedPrivilege && !LookupPrivilegeValueA(NULL, DeletedPrivilege, &Delete.Luid))
        return FALSE;
    Delete.Attributes = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ALL_ACCESS, &Process))
        return FALSE;
    if (CreateRestrictedToken(Process, Flags, 0, NULL, DeletedPrivilege ? 1 : 0, DeletedPrivilege ? &Delete : NULL, 0,
                              NULL, &Restricted))
    {
        if (DuplicateToken(Restricted, SecurityImpersonation, &Impersonation))
        {
            Result = SetThreadToken(NULL, Impersonation);
            CloseHandle(Impersonation);
        }
        CloseHandle(Restricted);
    }
    CloseHandle(Process);
    if (Result && SetAll && OpenThreadToken(GetCurrentThread(), TOKEN_ALL_ACCESS, TRUE, &Thread))
    {
        if (GetTokenInformation(Thread, TokenPrivileges, Buffer, sizeof(Buffer), &Size))
        {
            for (i = 0; i < Privileges->PrivilegeCount; i++)
                Privileges->Privileges[i].Attributes = EnableAll ? SE_PRIVILEGE_ENABLED : 0;
            Result = AdjustTokenPrivileges(Thread, FALSE, Privileges, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS;
        }
        else
        {
            Result = FALSE;
        }
        CloseHandle(Thread);
    }
    return Result;
}

static void
TestSecurityFailure(const char *What, DWORD Flags, PCSTR DeletedPrivilege, BOOL SetAll, BOOL EnableAll)
{
    PSET_SECURITY SetSecurity = GET(PSET_SECURITY, "SetSecurity");
    ULONG Total, Enabled, Total2, Enabled2;
    BOOL NeedReset = FALSE;
    HANDLE Handle = NULL;

    if (!ImpersonateRestricted(Flags, DeletedPrivilege, SetAll, EnableAll))
    {
        skip("%s: could not impersonate, error %lu\n", What, GetLastError());
        RevertToSelf();
        return;
    }
    GetPrivilegeCounts(&Total, &Enabled);
    ok(SetSecurity(&NeedReset, &Handle) == E_FAIL, "%s: SetSecurity succeeded\n", What);
    ok(!NeedReset && !Handle, "%s: need reset %d, handle %p\n", What, NeedReset, Handle);
    GetPrivilegeCounts(&Total2, &Enabled2);
    ok(HasThreadToken() && Total2 == Total && Enabled2 == Enabled, "%s: privileges %lu/%lu became %lu/%lu\n", What,
       Enabled, Total, Enabled2, Total2);
    RevertToSelf();
}

static void
TestSecurity(void)
{
    PSET_SECURITY SetSecurity = GET(PSET_SECURITY, "SetSecurity");
    PRESET_SECURITY ResetSecurity = GET(PRESET_SECURITY, "ResetSecurity");
    ULONG Total, Enabled, Total2, Enabled2, ProcessTotal, ProcessEnabled;
    BOOL NeedReset;
    HANDLE Handle;
    DWORD Flags;

    RevertToSelf();
    ok(!HasThreadToken(), "thread is impersonating\n");
    ok(GetPrivilegeCounts(&ProcessTotal, &ProcessEnabled), "no process privileges\n");

    NeedReset = 0x55;
    Handle = (HANDLE)0x1234;
    ok_hex(SetSecurity(&NeedReset, &Handle), S_OK);
    ok(NeedReset == FALSE, "need reset %d\n", NeedReset);
    ok(Handle == NULL, "handle %p\n", Handle);
    ok(HasThreadToken(), "no thread token\n");
    GetPrivilegeCounts(&Total, &Enabled);
    ok(Total == ProcessTotal && Enabled == Total, "privileges %lu/%lu, process has %lu\n", Enabled, Total,
       ProcessTotal);
    ok_hex(ResetSecurity(Handle), S_OK);
    ok(!HasThreadToken(), "thread token is still set\n");
    GetPrivilegeCounts(&Total, &Enabled);
    ok(Total == ProcessTotal && Enabled == ProcessEnabled, "process privileges %lu/%lu became %lu/%lu\n",
       ProcessEnabled, ProcessTotal, Enabled, Total);

    ok(ImpersonateSelf(SecurityImpersonation), "ImpersonateSelf failed %lu\n", GetLastError());
    GetPrivilegeCounts(&Total2, &Enabled2);
    NeedReset = FALSE;
    Handle = NULL;
    ok_hex(SetSecurity(&NeedReset, &Handle), S_OK);
    ok(NeedReset == TRUE, "need reset %d\n", NeedReset);
    ok(Handle && GetHandleInformation(Handle, &Flags), "handle %p\n", Handle);
    GetPrivilegeCounts(&Total, &Enabled);
    ok(Total == Total2 && Enabled == Total, "privileges %lu/%lu\n", Enabled, Total);
    ok_hex(ResetSecurity(Handle), S_OK);
    ok(HasThreadToken(), "impersonation token was removed\n");
    GetPrivilegeCounts(&Total, &Enabled);
    ok(Total == Total2 && Enabled == Enabled2, "privileges %lu/%lu, expected %lu/%lu\n", Enabled, Total, Enabled2,
       Total2);
    RevertToSelf();

    if (ImpersonateRestricted(0, "SeShutdownPrivilege", FALSE, FALSE))
    {
        GetPrivilegeCounts(&Total2, &Enabled2);
        NeedReset = FALSE;
        Handle = NULL;
        ok_hex(SetSecurity(&NeedReset, &Handle), S_OK);
        ok(NeedReset == TRUE && Handle != NULL, "need reset %d, handle %p\n", NeedReset, Handle);
        GetPrivilegeCounts(&Total, &Enabled);
        ok(Total == Total2 && Total == ProcessTotal - 1 && Enabled == Total, "privileges %lu/%lu, process has %lu\n",
           Enabled, Total, ProcessTotal);
        ok_hex(ResetSecurity(Handle), S_OK);
        GetPrivilegeCounts(&Total, &Enabled);
        ok(Total == Total2 && Enabled == Enabled2, "privileges %lu/%lu, expected %lu/%lu\n", Enabled, Total,
           Enabled2, Total2);
    }
    else
    {
        skip("could not impersonate without SeShutdownPrivilege, error %lu\n", GetLastError());
    }
    RevertToSelf();

    TestSecurityFailure("only change notify", DISABLE_MAX_PRIVILEGE, NULL, FALSE, FALSE);
    TestSecurityFailure("all enabled", 0, NULL, TRUE, TRUE);

    if (ImpersonateRestricted(0, NULL, TRUE, TRUE))
    {
        TOKEN_PRIVILEGES Disable;
        HANDLE Thread;

        Disable.PrivilegeCount = 1;
        Disable.Privileges[0].Attributes = 0;
        ok(LookupPrivilegeValueA(NULL, "SeChangeNotifyPrivilege", &Disable.Privileges[0].Luid), "no privilege\n");
        ok(OpenThreadToken(GetCurrentThread(), TOKEN_ADJUST_PRIVILEGES, TRUE, &Thread), "no thread token\n");
        ok(AdjustTokenPrivileges(Thread, FALSE, &Disable, 0, NULL, NULL) && GetLastError() == ERROR_SUCCESS,
           "AdjustTokenPrivileges failed %lu\n", GetLastError());
        CloseHandle(Thread);
        GetPrivilegeCounts(&Total2, &Enabled2);
        ok(Enabled2 == Total2 - 1, "privileges %lu/%lu\n", Enabled2, Total2);
        NeedReset = FALSE;
        Handle = NULL;
        ok_hex(SetSecurity(&NeedReset, &Handle), S_OK);
        ok(NeedReset == TRUE && Handle != NULL, "need reset %d, handle %p\n", NeedReset, Handle);
        GetPrivilegeCounts(&Total, &Enabled);
        ok(Total == Total2 && Enabled == Total, "privileges %lu/%lu\n", Enabled, Total);
        ok_hex(ResetSecurity(Handle), S_OK);
        GetPrivilegeCounts(&Total, &Enabled);
        ok(Total == Total2 && Enabled == Enabled2, "privileges %lu/%lu, expected %lu/%lu\n", Enabled, Total,
           Enabled2, Total2);
    }
    else
    {
        skip("could not impersonate with every privilege enabled, error %lu\n", GetLastError());
    }
    RevertToSelf();

    ok_hex(ResetSecurity(NULL), S_OK);
    ok(!HasThreadToken(), "thread token is still set\n");
}

typedef struct _SOURCE
{
    IUnknown Unknown;
    LONG Ref;
    DWORD Thread;
} SOURCE;

static const GUID IID_IWmiEventSource = { 0x87a5ad68, 0xa38a, 0x43ef, { 0xac, 0xa9, 0xef, 0xe9, 0x10, 0xe5, 0xd2, 0x4c } };
static SOURCE Source;

static HRESULT STDMETHODCALLTYPE
Source_QueryInterface(IUnknown *This, REFIID Iid, void **Object)
{
    LogEvent("W:QI(%s)", IidName(Iid));
    if (IsEqualGUID(Iid, &IID_IUnknown) || IsEqualGUID(Iid, &IID_IWmiEventSource))
    {
        InterlockedIncrement(&Source.Ref);
        *Object = This;
        return S_OK;
    }
    *Object = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE
Source_AddRef(IUnknown *This)
{
    return InterlockedIncrement(&Source.Ref);
}

static ULONG STDMETHODCALLTYPE
Source_Release(IUnknown *This)
{
    return InterlockedDecrement(&Source.Ref);
}

static HRESULT IndicateResults[4];
static ULONG IndicateCount;

static HRESULT STDMETHODCALLTYPE
Source_Indicate(IUnknown *This, IWbemClassObject *Indicated)
{
    if (IndicateResults[0])
    {
        LogEvent("W:Indicate#%lu", IndicateCount);
        return IndicateResults[IndicateCount++];
    }
    LogEvent("W:Indicate(%s) tid %d", Indicated == (IWbemClassObject *)&OutObject.Access ? "out" :
             Indicated == (IWbemClassObject *)&Object.Access ? "obj" : "other", GetCurrentThreadId() == MainThread);
    return FAKE_HR(3);
}

static HRESULT STDMETHODCALLTYPE
Source_SetStatus(IUnknown *This, LONG Flags, HRESULT Result, BSTR Param, IWbemClassObject *ObjParam)
{
    LogEvent("W:SetStatus(%ld,%#lx,%ls,%s)", Flags, Result, Param ? Param : L"null",
             ObjParam == (IWbemClassObject *)&OutObject.Access ? "out" : ObjParam ? "other" : "null");
    return FAKE_HR(4);
}

static const void *SourceVtbl[] =
{
    Source_QueryInterface, Source_AddRef, Source_Release, Source_Indicate, Source_SetStatus
};


static void
TestLocalStub(void)
{
    PGET_DEMULTIPLEXED_STUB GetStub = GET(PGET_DEMULTIPLEXED_STUB, "GetDemultiplexedStub");
    IWbemClassObject *Objects[2];
    IWbemObjectSink *ObjectSink = NULL;
    IUnknown *Stub = NULL, *Id = NULL;
    BSTR Param;
    HRESULT hr;

    InitFakes(FALSE);
    Source.Unknown.lpVtbl = (IUnknownVtbl *)SourceVtbl;
    Source.Ref = 1;
    IndicateResults[0] = 0;
    hr = GetStub(&Source.Unknown, TRUE, &Stub);
    ok_hex(hr, S_OK);
    ok_log("W:QI({87a5ad68-a38a-43ef-aca9-efe910e5d24c})");
    ok(Stub && Stub != &Source.Unknown, "stub %p\n", Stub);
    ok_long(Source.Ref, 2);
    if (FAILED(hr) || !Stub)
        return;

    ok_hex(IUnknown_QueryInterface(Stub, &IID_IUnknown, (void **)&Id), S_OK);
    ok(Id == Stub, "identity %p, stub %p\n", Id, Stub);
    if (Id)
        IUnknown_Release(Id);
    ok_hex(IUnknown_QueryInterface(Stub, &IID_IWbemObjectSink, (void **)&ObjectSink), S_OK);
    ok(ObjectSink == (IWbemObjectSink *)Stub, "sink %p, stub %p\n", ObjectSink, Stub);
    ok_qi(Stub, &IID_IWmiEventSource, E_NOINTERFACE, "");
    ok_qi(Stub, &IID_IMarshal, E_NOINTERFACE, "");
    ok_qi(Stub, &IID_IClientSecurity, E_NOINTERFACE, "");
    if (!ObjectSink)
    {
        IUnknown_Release(Stub);
        return;
    }

    Objects[0] = (IWbemClassObject *)&OutObject.Access;
    Objects[1] = (IWbemClassObject *)&Object.Access;
    ResetLog();
    ok_hex(IWbemObjectSink_Indicate(ObjectSink, 2, Objects), FAKE_HR(3));
    ok_log("W:Indicate(out) tid 1 W:Indicate(obj) tid 1");
    ok_long(Object.Ref, 1);
    ok_long(OutObject.Ref, 1);

    IndicateResults[0] = FAKE_HR(3);
    IndicateResults[1] = FAKE_HR(13);
    IndicateCount = 0;
    ResetLog();
    ok_hex(IWbemObjectSink_Indicate(ObjectSink, 2, Objects), FAKE_HR(13));
    ok_log("W:Indicate#0 W:Indicate#1");

    IndicateResults[0] = E_ABORT;
    IndicateCount = 0;
    ResetLog();
    ok_hex(IWbemObjectSink_Indicate(ObjectSink, 2, Objects), E_ABORT);
    ok_log("W:Indicate#0");

    IndicateResults[0] = FAKE_HR(3);
    IndicateResults[1] = E_ABORT;
    IndicateCount = 0;
    ResetLog();
    ok_hex(IWbemObjectSink_Indicate(ObjectSink, 2, Objects), E_ABORT);
    ok_log("W:Indicate#0 W:Indicate#1");
    IndicateResults[0] = 0;

    ResetLog();
    ok_hex(IWbemObjectSink_Indicate(ObjectSink, 0, NULL), S_OK);
    ok_log("");

    Param = SysAllocString(L"par");
    ResetLog();
    ok_hex(IWbemObjectSink_SetStatus(ObjectSink, WBEM_STATUS_COMPLETE, WBEM_E_FAILED, Param,
                                     (IWbemClassObject *)&OutObject.Access), FAKE_HR(4));
    ok_log("W:SetStatus(0,0x80041001,par,out)");
    ResetLog();
    ok_hex(IWbemObjectSink_SetStatus(ObjectSink, WBEM_STATUS_PROGRESS, S_OK, NULL, NULL), FAKE_HR(4));
    ok_log("W:SetStatus(2,0,null,null)");
    SysFreeString(Param);
    ok_long(OutObject.Ref, 1);

    IWbemObjectSink_Release(ObjectSink);
    ResetLog();
    ok_long(IUnknown_Release(Stub), 0);
    ok_log("");
    ok_long(Source.Ref, 1);
}

static void
TestRemoteStub(void)
{
    PGET_DEMULTIPLEXED_STUB GetStub = GET(PGET_DEMULTIPLEXED_STUB, "GetDemultiplexedStub");
    IWbemObjectSink *ObjectSink = NULL;
    IUnknown *Stub = NULL, *Id = NULL;
    HRESULT hr;

    InitFakes(FALSE);
    Source.Unknown.lpVtbl = (IUnknownVtbl *)SourceVtbl;
    Source.Ref = 1;
    IndicateResults[0] = 0;
    hr = GetStub(&Source.Unknown, FALSE, &Stub);
    todo_ros ok_hex(hr, S_OK);
    if (FAILED(hr) || !Stub)
    {
        ok_long(Source.Ref, 1);
        return;
    }
    ok_hex(IUnknown_QueryInterface(Stub, &IID_IUnknown, (void **)&Id), S_OK);
    ok(Id && Id != Stub, "identity %p, stub %p\n", Id, Stub);
    if (Id)
        IUnknown_Release(Id);
    ok_hex(IUnknown_QueryInterface(Stub, &IID_IWbemObjectSink, (void **)&ObjectSink), S_OK);
    ok(ObjectSink == (IWbemObjectSink *)Stub, "sink %p, stub %p\n", ObjectSink, Stub);
    ok_qi(Stub, &IID_IMarshal, S_OK, "");
    ok_qi(Stub, &IID_IWmiEventSource, E_NOINTERFACE, "");
    if (ObjectSink)
    {
        ResetLog();
        ok_hex(IWbemObjectSink_SetStatus(ObjectSink, WBEM_STATUS_PROGRESS, S_OK, NULL, NULL), FAKE_HR(4));
        ok_log("W:SetStatus(2,0,null,null)");
        IWbemObjectSink_Release(ObjectSink);
    }
    ok_long(IUnknown_Release(Stub), 0);
    ok_long(Source.Ref, 1);
}

static void
TestDemultiplexedStub(void)
{
    PGET_DEMULTIPLEXED_STUB GetStub = GET(PGET_DEMULTIPLEXED_STUB, "GetDemultiplexedStub");
    IUnknown *Stub;
    BOOL Local;

    for (Local = FALSE; Local <= TRUE; Local++)
    {
        InitFakes(FALSE);
        Stub = (IUnknown *)0xdeadbeef;
        ok_hex(GetStub(&Sink.Unknown, Local, &Stub), E_NOINTERFACE);
        ok_log("K:QI({87a5ad68-a38a-43ef-aca9-efe910e5d24c})");
        ok(Stub == (IUnknown *)0xdeadbeef, "stub %p\n", Stub);
        ok_long(Sink.Ref, 1);
    }
    TestLocalStub();
    TestRemoteStub();
}

START_TEST(wminet_utils)
{
    HRESULT hr;

    winetest_mute_threshold = 10000;
    MainThread = GetCurrentThreadId();
    if (!LoadWmiNetUtils())
    {
        ok(FALSE, "wminet_utils.dll could not be loaded, error %lu\n", GetLastError());
        return;
    }

    hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    ok_hex(hr, S_OK);

    TestExports();
    TestClassObject();
    TestSlotSelection();
    TestQualifierSet();
    TestApartmentType();
    TestErrorInfo();
    TestErrorInfoFake();
    TestInitialize();
    TestVerifyClientKey();
    TestBless();
    TestServicesWrappers();
    TestConnectServer();
    TestSecurity();
    TestDemultiplexedStub();

    CoUninitialize();
    FreeLibrary(Module);
}
