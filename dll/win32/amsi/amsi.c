/*
 * PROJECT:     LiberNT amsi.dll
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Antimalware Scan Interface
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#define COBJMACROS
#define CONST_VTABLE
#include <windows.h>
#include <objbase.h>
#include <userenv.h>
#include <initguid.h>
#include <amsi.h>

#define CONTEXT_SIGNATURE 'ISMA'
#define MAX_APP_NAME_LENGTH 32766
#define MAX_PATH_LENGTH 32767
#define GUID_STRING_LENGTH 39

#define FEATURE_SIGNING_CHECK_OFF 0x1
#define FEATURE_SIGNING_CHECK_ON 0x2

typedef HRESULT (WINAPI *DLL_GET_CLASS_OBJECT)(REFCLSID, REFIID, LPVOID *);

typedef struct _PROVIDER_LIST
{
    IUnknown **Items;
    ULONG Count;
} PROVIDER_LIST;

typedef struct _ANTIMALWARE
{
    IAntimalware2 IAntimalware2_iface;
    LONG References;
    PROVIDER_LIST ScanProviders;
    PROVIDER_LIST NotifyProviders;
} ANTIMALWARE;

typedef struct _CONTENT_STREAM
{
    IAmsiStream IAmsiStream_iface;
    LONG References;
    LPCWSTR AppName;
    LPCWSTR ContentName;
    PVOID Content;
    ULONGLONG ContentSize;
    HAMSISESSION Session;
} CONTENT_STREAM;

typedef struct _AMSI_CONTEXT
{
    ULONG Signature;
    LPWSTR AppName;
    IAntimalware2 *Antimalware;
} AMSI_CONTEXT;

static LONG ModuleReferences;
static LONG LastSession;

static VOID
FreeProviders(
    _Inout_ PROVIDER_LIST *List)
{
    ULONG i;

    for (i = 0; i < List->Count; i++)
        IUnknown_Release(List->Items[i]);
    HeapFree(GetProcessHeap(), 0, List->Items);
}

static HRESULT
AddProvider(
    _Inout_ PROVIDER_LIST *List,
    _In_ IUnknown *Provider)
{
    SIZE_T Size = (List->Count + 1) * sizeof(*List->Items);
    IUnknown **Items;

    if (List->Items)
        Items = HeapReAlloc(GetProcessHeap(), 0, List->Items, Size);
    else
        Items = HeapAlloc(GetProcessHeap(), 0, Size);
    if (!Items)
        return E_OUTOFMEMORY;

    List->Items = Items;
    List->Items[List->Count++] = Provider;
    return S_OK;
}

static HRESULT
CreateProvider(
    _In_ LPCWSTR ClassName,
    _In_ REFIID InterfaceId,
    _Out_writes_(2 * MAX_PATH_LENGTH) LPWSTR Value,
    _Out_ IUnknown **Provider)
{
    WCHAR KeyName[sizeof("SOFTWARE\\Classes\\CLSID\\") + GUID_STRING_LENGTH + sizeof("\\InprocServer32")];
    DWORD Size = MAX_PATH_LENGTH * sizeof(WCHAR);
    DLL_GET_CLASS_OBJECT GetClassObject;
    IClassFactory *Factory = NULL;
    HMODULE Module;
    HRESULT Result;
    CLSID ClassId;
    LPWSTR Path = Value + MAX_PATH_LENGTH;
    SIZE_T Length;
    LONG Error;

    *Provider = NULL;
    Result = IIDFromString(ClassName, &ClassId);
    if (FAILED(Result))
        return Result;

    lstrcpyW(KeyName, L"SOFTWARE\\Classes\\CLSID\\");
    lstrcatW(KeyName, ClassName);
    lstrcatW(KeyName, L"\\InprocServer32");
    Error = RegGetValueW(HKEY_LOCAL_MACHINE, KeyName, NULL, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, NULL, Value, &Size);
    if (Error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Error);

    if (!ExpandEnvironmentStringsForUserW(NULL, Value, Path, MAX_PATH_LENGTH))
        return HRESULT_FROM_WIN32(GetLastError());
    while (*Path == L' ')
        Path++;
    Length = lstrlenW(Path);
    if (Length > 1 && Path[0] == L'"' && Path[Length - 1] == L'"')
    {
        Path[Length - 1] = UNICODE_NULL;
        Path++;
    }

    Module = LoadLibraryW(Path);
    if (!Module)
        return HRESULT_FROM_WIN32(GetLastError());

    GetClassObject = (DLL_GET_CLASS_OBJECT)GetProcAddress(Module, "DllGetClassObject");
    if (!GetClassObject)
        return HRESULT_FROM_WIN32(GetLastError());

    Result = GetClassObject(&ClassId, &IID_IClassFactory, (LPVOID *)&Factory);
    if (FAILED(Result) || !Factory)
        return FAILED(Result) ? Result : E_FAIL;

    Result = IClassFactory_CreateInstance(Factory, NULL, InterfaceId, (LPVOID *)Provider);
    IClassFactory_Release(Factory);
    return Result;
}

static HRESULT
LoadProviders(
    _In_ LPCWSTR KeyName,
    _In_ REFIID InterfaceId,
    _Inout_ PROVIDER_LIST *List)
{
    WCHAR ClassName[GUID_STRING_LENGTH];
    HRESULT Result = S_OK;
    IUnknown *Provider;
    DWORD Index, Length;
    LPWSTR Value;
    LONG Error;
    HKEY Key;

    Error = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KeyName, 0, KEY_READ, &Key);
    if (Error != ERROR_SUCCESS)
        return HRESULT_FROM_WIN32(Error);

    Value = HeapAlloc(GetProcessHeap(), 0, 2 * MAX_PATH_LENGTH * sizeof(WCHAR));
    if (!Value)
        Result = E_OUTOFMEMORY;

    for (Index = 0; SUCCEEDED(Result); Index++)
    {
        Length = _countof(ClassName);
        Error = RegEnumKeyExW(Key, Index, ClassName, &Length, NULL, NULL, NULL, NULL);
        if (Error == ERROR_MORE_DATA)
            continue;
        if (Error != ERROR_SUCCESS)
        {
            Result = HRESULT_FROM_WIN32(Error);
            break;
        }

        if (FAILED(CreateProvider(ClassName, InterfaceId, Value, &Provider)) || !Provider)
            continue;
        Result = AddProvider(List, Provider);
        if (FAILED(Result))
            IUnknown_Release(Provider);
    }

    HeapFree(GetProcessHeap(), 0, Value);
    RegCloseKey(Key);
    return Result;
}

static BOOL
IsSigningRequired(VOID)
{
    DWORD Features = 0, Size = sizeof(Features);

    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\AMSI", L"FeatureBits", RRF_RT_REG_DWORD, NULL, &Features, &Size) != ERROR_SUCCESS)
        return FALSE;
    return (Features & (FEATURE_SIGNING_CHECK_ON | FEATURE_SIGNING_CHECK_OFF)) == FEATURE_SIGNING_CHECK_ON;
}

static BOOL
UpdateResult(
    _In_ HRESULT Status,
    _In_ AMSI_RESULT Result,
    _Inout_ AMSI_RESULT *Highest,
    _Inout_ BOOL *Found)
{
    if (Status != S_OK || (LONG)Result < 0 || (*Found && Result < *Highest))
        return FALSE;
    *Highest = Result;
    *Found = TRUE;
    return TRUE;
}

static inline ANTIMALWARE *
AntimalwareFromInterface(
    _In_ IAntimalware2 *Interface)
{
    return CONTAINING_RECORD(Interface, ANTIMALWARE, IAntimalware2_iface);
}

static HRESULT
STDMETHODCALLTYPE
Antimalware_QueryInterface(
    _In_ IAntimalware2 *Interface,
    _In_ REFIID InterfaceId,
    _Out_ void **Object)
{
    if (!Object)
        return E_POINTER;
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) &&
        !IsEqualIID(InterfaceId, &IID_IAntimalware) &&
        !IsEqualIID(InterfaceId, &IID_IAntimalware2))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }

    *Object = Interface;
    IAntimalware2_AddRef(Interface);
    return S_OK;
}

static ULONG
STDMETHODCALLTYPE
Antimalware_AddRef(
    _In_ IAntimalware2 *Interface)
{
    return InterlockedIncrement(&AntimalwareFromInterface(Interface)->References);
}

static ULONG
STDMETHODCALLTYPE
Antimalware_Release(
    _In_ IAntimalware2 *Interface)
{
    ANTIMALWARE *This = AntimalwareFromInterface(Interface);
    ULONG References = InterlockedDecrement(&This->References);

    if (!References)
    {
        FreeProviders(&This->ScanProviders);
        FreeProviders(&This->NotifyProviders);
        HeapFree(GetProcessHeap(), 0, This);
        InterlockedDecrement(&ModuleReferences);
    }
    return References;
}

static HRESULT
STDMETHODCALLTYPE
Antimalware_Scan(
    _In_ IAntimalware2 *Interface,
    _In_ IAmsiStream *Stream,
    _Out_ AMSI_RESULT *Result,
    _Out_opt_ IAntimalwareProvider **Provider)
{
    ANTIMALWARE *This = AntimalwareFromInterface(Interface);
    BOOL IsScanList = This->ScanProviders.Count != 0;
    PROVIDER_LIST *List = IsScanList ? &This->ScanProviders : &This->NotifyProviders;
    IAntimalwareProvider *Current, *Best = NULL;
    AMSI_RESULT CurrentResult;
    HRESULT Status = S_OK;
    BOOL Found = FALSE;
    ULONG i;

    if (!Result)
        return E_INVALIDARG;
    *Result = AMSI_RESULT_NOT_DETECTED;
    if (Provider)
        *Provider = NULL;
    if (!Stream)
        return E_INVALIDARG;

    for (i = 0; i < List->Count && !AmsiResultIsMalware(*Result); i++)
    {
        Current = (IAntimalwareProvider *)List->Items[i];
        CurrentResult = AMSI_RESULT_CLEAN;
        Status = IAntimalwareProvider_Scan(Current, Stream, &CurrentResult);
        if (UpdateResult(Status, CurrentResult, Result, &Found))
            Best = Current;
    }

    if (Best && Provider && IsScanList)
    {
        IAntimalwareProvider_AddRef(Best);
        *Provider = Best;
    }
    return Found ? S_OK : Status;
}

static void
STDMETHODCALLTYPE
Antimalware_CloseSession(
    _In_ IAntimalware2 *Interface,
    _In_ ULONGLONG Session)
{
    ANTIMALWARE *This = AntimalwareFromInterface(Interface);
    ULONG i;

    for (i = 0; i < This->ScanProviders.Count; i++)
        IAntimalwareProvider_CloseSession((IAntimalwareProvider *)This->ScanProviders.Items[i], Session);
}

static HRESULT
STDMETHODCALLTYPE
Antimalware_Notify(
    _In_ IAntimalware2 *Interface,
    _In_ void *Buffer,
    _In_ ULONG Length,
    _In_ LPCWSTR ContentName,
    _In_ LPCWSTR AppName,
    _Out_ AMSI_RESULT *Result)
{
    ANTIMALWARE *This = AntimalwareFromInterface(Interface);
    AMSI_RESULT CurrentResult;
    HRESULT Status = S_OK;
    BOOL Found = FALSE;
    ULONG i;

    if (!Result)
        return E_INVALIDARG;
    *Result = AMSI_RESULT_NOT_DETECTED;

    for (i = 0; i < This->NotifyProviders.Count && !AmsiResultIsMalware(*Result); i++)
    {
        CurrentResult = AMSI_RESULT_CLEAN;
        Status = IAntimalwareProvider2_Notify((IAntimalwareProvider2 *)This->NotifyProviders.Items[i],
                                              Buffer,
                                              Length,
                                              ContentName,
                                              AppName,
                                              &CurrentResult);
        UpdateResult(Status, CurrentResult, Result, &Found);
    }
    return Found ? S_OK : Status;
}

static const IAntimalware2Vtbl AntimalwareVtbl =
{
    Antimalware_QueryInterface,
    Antimalware_AddRef,
    Antimalware_Release,
    Antimalware_Scan,
    Antimalware_CloseSession,
    Antimalware_Notify
};

static HRESULT
CreateAntimalware(
    _Out_ IAntimalware2 **Antimalware)
{
    HRESULT Result, NotifyResult;
    ANTIMALWARE *This;

    *Antimalware = NULL;
    /* TODO: check the provider signatures; until then, no provider loads when they are required */
    if (IsSigningRequired())
        return HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS);

    This = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*This));
    if (!This)
        return E_OUTOFMEMORY;
    This->IAntimalware2_iface.lpVtbl = &AntimalwareVtbl;
    This->References = 1;
    InterlockedIncrement(&ModuleReferences);

    Result = LoadProviders(L"SOFTWARE\\Microsoft\\AMSI\\Providers", &IID_IAntimalwareProvider, &This->ScanProviders);
    if (Result != E_OUTOFMEMORY)
    {
        NotifyResult = LoadProviders(L"SOFTWARE\\Microsoft\\AMSI\\Providers2", &IID_IAntimalwareProvider2, &This->NotifyProviders);
        if (NotifyResult == E_OUTOFMEMORY)
            Result = NotifyResult;
    }
    if (Result == E_OUTOFMEMORY || (!This->ScanProviders.Count && !This->NotifyProviders.Count))
    {
        IAntimalware2_Release(&This->IAntimalware2_iface);
        return Result;
    }

    *Antimalware = &This->IAntimalware2_iface;
    return S_OK;
}

static inline CONTENT_STREAM *
StreamFromInterface(
    _In_ IAmsiStream *Interface)
{
    return CONTAINING_RECORD(Interface, CONTENT_STREAM, IAmsiStream_iface);
}

static HRESULT
STDMETHODCALLTYPE
Stream_QueryInterface(
    _In_ IAmsiStream *Interface,
    _In_ REFIID InterfaceId,
    _Out_ void **Object)
{
    if (!Object)
        return E_POINTER;
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) && !IsEqualIID(InterfaceId, &IID_IAmsiStream))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }

    *Object = Interface;
    IAmsiStream_AddRef(Interface);
    return S_OK;
}

static ULONG
STDMETHODCALLTYPE
Stream_AddRef(
    _In_ IAmsiStream *Interface)
{
    return InterlockedIncrement(&StreamFromInterface(Interface)->References);
}

static ULONG
STDMETHODCALLTYPE
Stream_Release(
    _In_ IAmsiStream *Interface)
{
    CONTENT_STREAM *This = StreamFromInterface(Interface);
    ULONG References = InterlockedDecrement(&This->References);

    if (!References)
    {
        HeapFree(GetProcessHeap(), 0, This);
        InterlockedDecrement(&ModuleReferences);
    }
    return References;
}

static HRESULT
CopyString(
    _In_opt_ LPCWSTR String,
    _In_ ULONG Size,
    _Out_writes_bytes_to_opt_(Size, *Returned) unsigned char *Data,
    _Out_ ULONG *Returned)
{
    SIZE_T Needed;

    if (!Data && Size)
        return E_INVALIDARG;
    if (!String)
        return HRESULT_FROM_WIN32(ERROR_NOT_FOUND);
    Needed = ((SIZE_T)lstrlenW(String) + 1) * sizeof(WCHAR);
    if (Needed > MAXDWORD)
        return E_INVALIDARG;
    *Returned = (ULONG)Needed;
    if (Size < Needed)
        return HRESULT_FROM_WIN32(ERROR_INSUFFICIENT_BUFFER);
    CopyMemory(Data, String, Needed);
    return S_OK;
}

static HRESULT
CopyValue(
    _In_reads_bytes_(Needed) const void *Value,
    _In_ ULONG Needed,
    _In_ ULONG Size,
    _Out_writes_bytes_to_opt_(Size, *Returned) unsigned char *Data,
    _Out_ ULONG *Returned)
{
    if (!Data || Size != Needed)
        return E_INVALIDARG;
    CopyMemory(Data, Value, Needed);
    *Returned = Needed;
    return S_OK;
}

static HRESULT
STDMETHODCALLTYPE
Stream_GetAttribute(
    _In_ IAmsiStream *Interface,
    _In_ AMSI_ATTRIBUTE Attribute,
    _In_ ULONG Size,
    _Out_ unsigned char *Data,
    _Out_ ULONG *Returned)
{
    CONTENT_STREAM *This = StreamFromInterface(Interface);

    if (!Returned)
        return E_INVALIDARG;
    *Returned = 0;

    switch (Attribute)
    {
        case AMSI_ATTRIBUTE_APP_NAME:
            return CopyString(This->AppName, Size, Data, Returned);

        case AMSI_ATTRIBUTE_CONTENT_NAME:
            return CopyString(This->ContentName, Size, Data, Returned);

        case AMSI_ATTRIBUTE_CONTENT_SIZE:
            return CopyValue(&This->ContentSize, sizeof(This->ContentSize), Size, Data, Returned);

        case AMSI_ATTRIBUTE_CONTENT_ADDRESS:
            return CopyValue(&This->Content, sizeof(This->Content), Size, Data, Returned);

        case AMSI_ATTRIBUTE_SESSION:
            return CopyValue(&This->Session, sizeof(This->Session), Size, Data, Returned);

        default:
            return E_NOTIMPL;
    }
}

static HRESULT
STDMETHODCALLTYPE
Stream_Read(
    _In_ IAmsiStream *Interface,
    _In_ ULONGLONG Position,
    _In_ ULONG Size,
    _Out_ unsigned char *Buffer,
    _Out_ ULONG *Read)
{
    return E_NOTIMPL;
}

static const IAmsiStreamVtbl StreamVtbl =
{
    Stream_QueryInterface,
    Stream_AddRef,
    Stream_Release,
    Stream_GetAttribute,
    Stream_Read
};

static HRESULT
STDMETHODCALLTYPE
Factory_QueryInterface(
    _In_ IClassFactory *Interface,
    _In_ REFIID InterfaceId,
    _Out_ void **Object)
{
    if (!Object)
        return E_POINTER;
    if (!IsEqualIID(InterfaceId, &IID_IUnknown) && !IsEqualIID(InterfaceId, &IID_IClassFactory))
    {
        *Object = NULL;
        return E_NOINTERFACE;
    }

    *Object = Interface;
    IClassFactory_AddRef(Interface);
    return S_OK;
}

static ULONG
STDMETHODCALLTYPE
Factory_AddRef(
    _In_ IClassFactory *Interface)
{
    return 2;
}

static ULONG
STDMETHODCALLTYPE
Factory_Release(
    _In_ IClassFactory *Interface)
{
    return 1;
}

static HRESULT
STDMETHODCALLTYPE
Factory_CreateInstance(
    _In_ IClassFactory *Interface,
    _In_opt_ IUnknown *Outer,
    _In_ REFIID InterfaceId,
    _Out_ void **Object)
{
    IAntimalware2 *Antimalware;
    HRESULT Result;

    if (!Object)
        return E_POINTER;
    *Object = NULL;

    Result = CreateAntimalware(&Antimalware);
    if (FAILED(Result))
        return Result;
    Result = IAntimalware2_QueryInterface(Antimalware, InterfaceId, Object);
    IAntimalware2_Release(Antimalware);
    return Result;
}

static HRESULT
STDMETHODCALLTYPE
Factory_LockServer(
    _In_ IClassFactory *Interface,
    _In_ BOOL Lock)
{
    if (Lock)
        InterlockedIncrement(&ModuleReferences);
    else
        InterlockedDecrement(&ModuleReferences);
    return S_OK;
}

static const IClassFactoryVtbl FactoryVtbl =
{
    Factory_QueryInterface,
    Factory_AddRef,
    Factory_Release,
    Factory_CreateInstance,
    Factory_LockServer
};

static IClassFactory Factory = { &FactoryVtbl };

static AMSI_CONTEXT *
ContextFromHandle(
    _In_ HAMSICONTEXT Handle)
{
    AMSI_CONTEXT *Context = (AMSI_CONTEXT *)Handle;

    return Context && Context->Signature == CONTEXT_SIGNATURE ? Context : NULL;
}

HRESULT
WINAPI
AmsiInitialize(
    _In_ LPCWSTR appName,
    _Out_ HAMSICONTEXT *amsiContext)
{
    AMSI_CONTEXT *Context;
    HRESULT Result;
    SIZE_T Length;

    if (!appName || !amsiContext)
        return E_INVALIDARG;
    Length = lstrlenW(appName);
    if (!Length || Length > MAX_APP_NAME_LENGTH)
        return E_INVALIDARG;

    Context = HeapAlloc(GetProcessHeap(), 0, sizeof(*Context) + (Length + 1) * sizeof(WCHAR));
    if (!Context)
        return E_OUTOFMEMORY;

    Result = CreateAntimalware(&Context->Antimalware);
    if (FAILED(Result))
    {
        HeapFree(GetProcessHeap(), 0, Context);
        return Result;
    }

    Context->Signature = CONTEXT_SIGNATURE;
    Context->AppName = (LPWSTR)(Context + 1);
    lstrcpyW(Context->AppName, appName);
    *amsiContext = (HAMSICONTEXT)Context;
    return S_OK;
}

void
WINAPI
AmsiUninitialize(
    _In_ HAMSICONTEXT amsiContext)
{
    AMSI_CONTEXT *Context = ContextFromHandle(amsiContext);

    if (!Context)
        return;
    Context->Signature = 0;
    IAntimalware2_Release(Context->Antimalware);
    HeapFree(GetProcessHeap(), 0, Context);
}

HRESULT
WINAPI
AmsiOpenSession(
    _In_ HAMSICONTEXT amsiContext,
    _Out_ HAMSISESSION *amsiSession)
{
    LONG Session;

    if (!ContextFromHandle(amsiContext) || !amsiSession)
        return E_INVALIDARG;

    do
    {
        Session = InterlockedIncrement(&LastSession);
    } while (!Session);
    *amsiSession = (HAMSISESSION)ULongToPtr(Session);
    return S_OK;
}

void
WINAPI
AmsiCloseSession(
    _In_ HAMSICONTEXT amsiContext,
    _In_ HAMSISESSION amsiSession)
{
    AMSI_CONTEXT *Context = ContextFromHandle(amsiContext);

    if (Context)
        IAntimalware2_CloseSession(Context->Antimalware, (ULONG_PTR)amsiSession);
}

HRESULT
WINAPI
AmsiScanBuffer(
    _In_ HAMSICONTEXT amsiContext,
    _In_reads_bytes_(length) PVOID buffer,
    _In_ ULONG length,
    _In_opt_ LPCWSTR contentName,
    _In_opt_ HAMSISESSION amsiSession,
    _Out_ AMSI_RESULT *result)
{
    AMSI_CONTEXT *Context = ContextFromHandle(amsiContext);
    CONTENT_STREAM *Stream;
    HRESULT Status;

    if (!Context || !buffer || !length || !result)
        return E_INVALIDARG;

    Stream = HeapAlloc(GetProcessHeap(), 0, sizeof(*Stream));
    if (!Stream)
        return E_OUTOFMEMORY;
    InterlockedIncrement(&ModuleReferences);
    Stream->IAmsiStream_iface.lpVtbl = &StreamVtbl;
    Stream->References = 1;
    Stream->AppName = Context->AppName;
    Stream->ContentName = contentName;
    Stream->Content = buffer;
    Stream->ContentSize = length;
    Stream->Session = amsiSession;

    Status = IAntimalware2_Scan(Context->Antimalware, &Stream->IAmsiStream_iface, result, NULL);
    IAmsiStream_Release(&Stream->IAmsiStream_iface);
    return Status;
}

HRESULT
WINAPI
AmsiScanString(
    _In_ HAMSICONTEXT amsiContext,
    _In_ LPCWSTR string,
    _In_opt_ LPCWSTR contentName,
    _In_opt_ HAMSISESSION amsiSession,
    _Out_ AMSI_RESULT *result)
{
    SIZE_T Size;

    if (!string)
        return E_INVALIDARG;
    Size = (SIZE_T)lstrlenW(string) * sizeof(WCHAR);
    if (Size > MAXDWORD)
        return E_INVALIDARG;
    return AmsiScanBuffer(amsiContext, (PVOID)string, (ULONG)Size, contentName, amsiSession, result);
}

HRESULT
WINAPI
AmsiNotifyOperation(
    _In_ HAMSICONTEXT amsiContext,
    _In_reads_bytes_(length) PVOID buffer,
    _In_ ULONG length,
    _In_opt_ LPCWSTR contentName,
    _Out_ AMSI_RESULT *result)
{
    AMSI_CONTEXT *Context = ContextFromHandle(amsiContext);

    if (!Context || !buffer || !length || !result)
        return E_INVALIDARG;
    return IAntimalware2_Notify(Context->Antimalware, buffer, length, contentName, Context->AppName, result);
}

HRESULT
WINAPI
DllCanUnloadNow(VOID)
{
    return ModuleReferences ? S_FALSE : S_OK;
}

HRESULT
WINAPI
DllGetClassObject(
    _In_ REFCLSID ClassId,
    _In_ REFIID InterfaceId,
    _Out_ LPVOID *Object)
{
    if (!Object)
        return E_POINTER;
    *Object = NULL;
    if (!IsEqualCLSID(ClassId, &CLSID_CAntimalware))
        return CLASS_E_CLASSNOTAVAILABLE;
    return IClassFactory_QueryInterface(&Factory, InterfaceId, Object);
}

HRESULT
WINAPI
DllRegisterServer(VOID)
{
    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
}

HRESULT
WINAPI
DllUnregisterServer(VOID)
{
    return HRESULT_FROM_WIN32(ERROR_NOT_SUPPORTED);
}

BOOL
WINAPI
DllMain(
    _In_ HINSTANCE Instance,
    _In_ DWORD Reason,
    _In_opt_ LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(Instance);
        LastSession = GetTickCount();
    }
    return TRUE;
}
