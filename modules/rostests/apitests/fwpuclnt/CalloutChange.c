/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Test WFP callout lookup and callout change notifications
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winsock2.h>
#include <rpc.h>
#include <fwpmu.h>
#include <pseh/pseh2.h>

typedef DWORD (WINAPI *GET_BY_KEY)(HANDLE, const GUID *, FWPM_CALLOUT0 **);
typedef DWORD (WINAPI *GET_BY_ID)(HANDLE, UINT32, FWPM_CALLOUT0 **);
typedef DWORD (WINAPI *SUBSCRIBE)(HANDLE, const FWPM_CALLOUT_SUBSCRIPTION0 *, FWPM_CALLOUT_CHANGE_CALLBACK0, void *, HANDLE *);
typedef DWORD (WINAPI *UNSUBSCRIBE)(HANDLE, HANDLE);

typedef struct _LISTENER
{
    HANDLE Arrived;
    LONG Count;
    FWPM_CALLOUT_CHANGE0 Changes[16];
} LISTENER, *PLISTENER;

static const GUID LayerConnect = { 0xc38d57d1, 0x05a7, 0x4c33, { 0x90, 0x4f, 0x7f, 0xbc, 0xee, 0xe6, 0x0e, 0x82 } };
static const GUID LayerStream = { 0x3b89653c, 0xc170, 0x49e4, { 0xb1, 0xcd, 0xe0, 0xee, 0xee, 0xe1, 0x9a, 0x3e } };
static const GUID KeyA = { 0x1d1b3a52, 0x9f0e, 0x4a3f, { 0x9c, 0x11, 0x5a, 0x57, 0x2f, 0x0e, 0x41, 0x01 } };
static const GUID KeyB = { 0x1d1b3a52, 0x9f0e, 0x4a3f, { 0x9c, 0x11, 0x5a, 0x57, 0x2f, 0x0e, 0x41, 0x02 } };
static const GUID KeyEnd = { 0x1d1b3a52, 0x9f0e, 0x4a3f, { 0x9c, 0x11, 0x5a, 0x57, 0x2f, 0x0e, 0x41, 0x03 } };
static GUID ProviderKey = { 0x1d1b3a52, 0x9f0e, 0x4a3f, { 0x9c, 0x11, 0x5a, 0x57, 0x2f, 0x0e, 0x41, 0x04 } };

#define CheckError(Value, Expected) CheckError_(__LINE__, Value, Expected)

static
VOID
CheckError_(
    _In_ INT Line,
    _In_ DWORD Error,
    _In_ DWORD Expected)
{
    ok_(__FILE__, Line)(Error == Expected, "Got 0x%08lx, expected 0x%08lx\n", Error, Expected);
}

static
void
WINAPI
CalloutChanged(
    _In_ void *Context,
    _In_ const FWPM_CALLOUT_CHANGE0 *Change)
{
    PLISTENER Listener = Context;
    LONG Index = InterlockedIncrement(&Listener->Count) - 1;

    if (Index < (LONG)_countof(Listener->Changes))
        Listener->Changes[Index] = *Change;
    ReleaseSemaphore(Listener->Arrived, 1, NULL);
}

static
DWORD
AddCallout(
    _In_ HANDLE Engine,
    _In_ const GUID *Key,
    _In_ const GUID *Layer,
    _In_opt_ GUID *Provider,
    _Out_opt_ UINT32 *Id)
{
    FWPM_CALLOUT0 Callout = { 0 };

    Callout.calloutKey = *Key;
    Callout.applicableLayer = *Layer;
    Callout.displayData.name = L"Callout";
    Callout.providerKey = Provider;
    return FwpmCalloutAdd0(Engine, &Callout, NULL, Id);
}

static
VOID
WaitForChanges(
    _In_ PLISTENER Listener,
    _In_ LONG Count,
    _In_ PCSTR Text)
{
    LONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        if (WaitForSingleObject(Listener->Arrived, 10000) != WAIT_OBJECT_0)
            break;
    }
    ok(Index == Count, "%s: %ld of %ld changes arrived\n", Text, Index, Count);
}

static
VOID
CheckChange(
    _In_ const LISTENER *Listener,
    _In_ LONG Index,
    _In_ FWPM_CHANGE_TYPE Type,
    _In_ const GUID *Key,
    _In_ UINT32 Id,
    _In_ PCSTR Text)
{
    const FWPM_CALLOUT_CHANGE0 *Change = &Listener->Changes[Index];

    ok(Change->changeType == Type, "%s: change %ld has type %d, expected %d\n", Text, Index, Change->changeType, Type);
    ok(IsEqualGUID(&Change->calloutKey, Key), "%s: change %ld has key %s\n", Text, Index, wine_dbgstr_guid(&Change->calloutKey));
    ok(Change->calloutId == Id, "%s: change %ld has id %u, expected %u\n", Text, Index, Change->calloutId, Id);
}

static
VOID
TestLookup(
    _In_ HANDLE Engine,
    _In_ HANDLE Reader,
    _In_ GET_BY_KEY GetByKey,
    _In_ GET_BY_ID GetById)
{
    BYTE Data[] = { 3, 1, 4 };
    FWPM_CALLOUT0 Callout = { 0 }, *Copy;
    UINT32 Id = 0;
    DWORD Error;
    ULONG Index;

    Copy = NULL;
    CheckError(GetByKey(Engine, &KeyA, &Copy), FWP_E_CALLOUT_NOT_FOUND);
    CheckError(GetByKey(Engine, NULL, &Copy), FWP_E_NULL_POINTER);
    CheckError(GetById(Engine, 0x7FFFFFF0, &Copy), FWP_E_CALLOUT_NOT_FOUND);

    Callout.calloutKey = KeyA;
    Callout.applicableLayer = LayerConnect;
    Callout.providerKey = &ProviderKey;
    Callout.providerData.size = sizeof(Data);
    Callout.providerData.data = Data;
    CheckError(FwpmCalloutAdd0(Engine, &Callout, NULL, &Id), FWP_E_NULL_DISPLAY_NAME);
    Callout.displayData.name = L"Callout name";
    Callout.displayData.description = L"Callout description";
    Error = FwpmCalloutAdd0(Engine, &Callout, NULL, &Id);
    CheckError(Error, ERROR_SUCCESS);
    if (Error)
        return;
    Data[0] = 9;

    for (Index = 0; Index < 2; Index++)
    {
        Copy = NULL;
        Error = Index ? GetById(Reader, Id, &Copy) : GetByKey(Reader, &KeyA, &Copy);
        ok(Error == ERROR_SUCCESS && Copy != NULL, "%lu: lookup returned %lx\n", Index, Error);
        if (Error || !Copy)
            continue;
        ok(IsEqualGUID(&Copy->calloutKey, &KeyA), "%lu: key\n", Index);
        ok(Copy->calloutId == Id, "%lu: id %u, expected %u\n", Index, Copy->calloutId, Id);
        ok(IsEqualGUID(&Copy->applicableLayer, &LayerConnect), "%lu: layer\n", Index);
        ok(Copy->flags == 0, "%lu: flags %x\n", Index, Copy->flags);
        ok(Copy->displayData.name && !lstrcmpW(Copy->displayData.name, L"Callout name"), "%lu: name\n", Index);
        ok(Copy->displayData.description && !lstrcmpW(Copy->displayData.description, L"Callout description"),
           "%lu: description\n", Index);
        ok(Copy->providerKey && IsEqualGUID(Copy->providerKey, &ProviderKey), "%lu: provider\n", Index);
        ok(Copy->providerData.size == sizeof(Data) && Copy->providerData.data && Copy->providerData.data[0] == 3 &&
           Copy->providerData.data[2] == 4, "%lu: provider data\n", Index);
        FwpmFreeMemory0((void **)&Copy);
        ok(Copy == NULL, "%lu: not freed\n", Index);
    }
    CheckError(FwpmCalloutDeleteByKey0(Engine, &KeyA), ERROR_SUCCESS);
    CheckError(GetByKey(Reader, &KeyA, &Copy), FWP_E_CALLOUT_NOT_FOUND);
}

static
VOID
TestChanges(
    _In_ HANDLE Engine,
    _In_ HANDLE Reader,
    _In_ SUBSCRIBE Subscribe,
    _In_ UNSUBSCRIBE Unsubscribe)
{
    LISTENER All = { 0 }, Deletes = { 0 }, Layer = { 0 }, Provider = { 0 };
    FWPM_CALLOUT_ENUM_TEMPLATE0 LayerTemplate = { 0 }, ProviderTemplate = { 0 };
    FWPM_CALLOUT_SUBSCRIPTION0 Subscription = { 0 };
    HANDLE AllHandle = NULL, DeletesHandle = NULL, LayerHandle = NULL, ProviderHandle = NULL, Handle = NULL, Dynamic;
    FWPM_SESSION0 Session = { 0 };
    UINT32 IdA = 0, IdB = 0, IdC = 0, IdEnd = 0;
    LONG Count;

    All.Arrived = CreateSemaphoreW(NULL, 0, 100, NULL);
    Deletes.Arrived = CreateSemaphoreW(NULL, 0, 100, NULL);
    Layer.Arrived = CreateSemaphoreW(NULL, 0, 100, NULL);
    Provider.Arrived = CreateSemaphoreW(NULL, 0, 100, NULL);

    Subscription.flags = FWPM_SUBSCRIPTION_FLAG_NOTIFY_ON_ADD | FWPM_SUBSCRIPTION_FLAG_NOTIFY_ON_DELETE;
    CheckError(Subscribe(Reader, NULL, CalloutChanged, &All, &Handle), FWP_E_NULL_POINTER);
    CheckError(Subscribe(Reader, &Subscription, NULL, &All, &Handle), FWP_E_NULL_POINTER);
    CheckError(Subscribe(Reader, &Subscription, CalloutChanged, &All, NULL), FWP_E_NULL_POINTER);
    Subscription.flags = 0x80;
    CheckError(Subscribe(Reader, &Subscription, CalloutChanged, &All, &Handle), FWP_E_INVALID_FLAGS);

    Subscription.flags = FWPM_SUBSCRIPTION_FLAG_NOTIFY_ON_ADD | FWPM_SUBSCRIPTION_FLAG_NOTIFY_ON_DELETE;
    CheckError(Subscribe(Reader, &Subscription, CalloutChanged, &All, &AllHandle), ERROR_SUCCESS);
    ok(AllHandle != NULL, "No handle\n");
    LayerTemplate.layerKey = LayerStream;
    Subscription.enumTemplate = &LayerTemplate;
    CheckError(Subscribe(Reader, &Subscription, CalloutChanged, &Layer, &LayerHandle), ERROR_SUCCESS);
    ProviderTemplate.providerKey = &ProviderKey;
    ProviderTemplate.layerKey = LayerConnect;
    Subscription.enumTemplate = &ProviderTemplate;
    CheckError(Subscribe(Reader, &Subscription, CalloutChanged, &Provider, &ProviderHandle), ERROR_SUCCESS);
    Subscription.enumTemplate = NULL;
    Subscription.flags = FWPM_SUBSCRIPTION_FLAG_NOTIFY_ON_DELETE;
    CheckError(Subscribe(Reader, &Subscription, CalloutChanged, &Deletes, &DeletesHandle), ERROR_SUCCESS);
    if (!AllHandle || !LayerHandle || !ProviderHandle || !DeletesHandle)
        goto cleanup;

    CheckError(AddCallout(Engine, &KeyA, &LayerConnect, NULL, &IdA), ERROR_SUCCESS);
    CheckError(AddCallout(Engine, &KeyB, &LayerConnect, &ProviderKey, &IdB), ERROR_SUCCESS);
    CheckError(FwpmCalloutDeleteByKey0(Engine, &KeyA), ERROR_SUCCESS);
    CheckError(FwpmCalloutDeleteById0(Engine, IdB), ERROR_SUCCESS);
    WaitForChanges(&All, 4, "plain");
    CheckChange(&All, 0, FWPM_CHANGE_ADD, &KeyA, IdA, "plain");
    CheckChange(&All, 1, FWPM_CHANGE_ADD, &KeyB, IdB, "plain");
    CheckChange(&All, 2, FWPM_CHANGE_DELETE, &KeyA, IdA, "plain");
    CheckChange(&All, 3, FWPM_CHANGE_DELETE, &KeyB, IdB, "plain");
    WaitForChanges(&Provider, 2, "provider");
    CheckChange(&Provider, 0, FWPM_CHANGE_ADD, &KeyB, IdB, "provider");
    CheckChange(&Provider, 1, FWPM_CHANGE_DELETE, &KeyB, IdB, "provider");
    WaitForChanges(&Deletes, 2, "deletes");
    CheckChange(&Deletes, 0, FWPM_CHANGE_DELETE, &KeyA, IdA, "deletes");
    CheckChange(&Deletes, 1, FWPM_CHANGE_DELETE, &KeyB, IdB, "deletes");

    CheckError(FwpmTransactionBegin0(Engine, 0), ERROR_SUCCESS);
    CheckError(AddCallout(Engine, &KeyA, &LayerConnect, NULL, NULL), ERROR_SUCCESS);
    CheckError(FwpmTransactionAbort0(Engine), ERROR_SUCCESS);
    CheckError(FwpmTransactionBegin0(Engine, 0), ERROR_SUCCESS);
    CheckError(AddCallout(Engine, &KeyA, &LayerConnect, NULL, NULL), ERROR_SUCCESS);
    CheckError(FwpmCalloutDeleteByKey0(Engine, &KeyA), ERROR_SUCCESS);
    CheckError(FwpmTransactionCommit0(Engine), ERROR_SUCCESS);
    CheckError(FwpmTransactionBegin0(Engine, 0), ERROR_SUCCESS);
    CheckError(AddCallout(Engine, &KeyB, &LayerConnect, NULL, &IdB), ERROR_SUCCESS);
    CheckError(FwpmTransactionCommit0(Engine), ERROR_SUCCESS);
    WaitForChanges(&All, 1, "transaction");
    CheckChange(&All, 4, FWPM_CHANGE_ADD, &KeyB, IdB, "transaction");
    CheckError(FwpmCalloutDeleteByKey0(Engine, &KeyB), ERROR_SUCCESS);
    WaitForChanges(&All, 1, "after transaction");
    CheckChange(&All, 5, FWPM_CHANGE_DELETE, &KeyB, IdB, "after transaction");

    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    CheckError(FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Dynamic), ERROR_SUCCESS);
    CheckError(AddCallout(Dynamic, &KeyA, &LayerConnect, NULL, &IdC), ERROR_SUCCESS);
    CheckError(FwpmEngineClose0(Dynamic), ERROR_SUCCESS);
    WaitForChanges(&All, 2, "session end");
    CheckChange(&All, 6, FWPM_CHANGE_ADD, &KeyA, IdC, "session end");
    CheckChange(&All, 7, FWPM_CHANGE_DELETE, &KeyA, IdC, "session end");

    CheckError(AddCallout(Engine, &KeyEnd, &LayerStream, &ProviderKey, &IdEnd), ERROR_SUCCESS);
    WaitForChanges(&Layer, 1, "layer");
    CheckChange(&Layer, 0, FWPM_CHANGE_ADD, &KeyEnd, IdEnd, "layer");
    WaitForChanges(&All, 1, "end");
    CheckChange(&All, 8, FWPM_CHANGE_ADD, &KeyEnd, IdEnd, "end");

    CheckError(Unsubscribe(Reader, AllHandle), ERROR_SUCCESS);
    AllHandle = NULL;
    Count = All.Count;
    CheckError(FwpmCalloutDeleteByKey0(Engine, &KeyEnd), ERROR_SUCCESS);
    WaitForChanges(&Layer, 1, "layer end");
    CheckChange(&Layer, 1, FWPM_CHANGE_DELETE, &KeyEnd, IdEnd, "layer end");
    WaitForChanges(&Deletes, 3, "deletes end");
    CheckChange(&Deletes, 4, FWPM_CHANGE_DELETE, &KeyEnd, IdEnd, "deletes end");
    ok(All.Count == Count, "%ld changes after the end of the subscription\n", All.Count - Count);
    ok(Provider.Count == 2, "%ld changes for the provider\n", Provider.Count);

cleanup:
    if (AllHandle)
        CheckError(Unsubscribe(Reader, AllHandle), ERROR_SUCCESS);
    if (LayerHandle)
        CheckError(Unsubscribe(Reader, LayerHandle), ERROR_SUCCESS);
    if (ProviderHandle)
        CheckError(Unsubscribe(Reader, ProviderHandle), ERROR_SUCCESS);
    if (DeletesHandle)
        CheckError(Unsubscribe(Reader, DeletesHandle), ERROR_SUCCESS);
    CloseHandle(All.Arrived);
    CloseHandle(Deletes.Arrived);
    CloseHandle(Layer.Arrived);
    CloseHandle(Provider.Arrived);
}

START_TEST(CalloutChange)
{
    HMODULE Client = GetModuleHandleW(L"fwpuclnt.dll");
    GET_BY_KEY GetByKey = (GET_BY_KEY)GetProcAddress(Client, "FwpmCalloutGetByKey0");
    GET_BY_ID GetById = (GET_BY_ID)GetProcAddress(Client, "FwpmCalloutGetById0");
    SUBSCRIBE Subscribe = (SUBSCRIBE)GetProcAddress(Client, "FwpmCalloutSubscribeChanges0");
    UNSUBSCRIBE Unsubscribe = (UNSUBSCRIBE)GetProcAddress(Client, "FwpmCalloutUnsubscribeChanges0");
    FWPM_SESSION0 Session = { 0 };
    FWPM_PROVIDER0 Provider = { 0 };
    HANDLE Engine, Reader;
    DWORD Exception = 0;

    ok(GetByKey && GetById && Subscribe && Unsubscribe, "missing functions\n");
    if (!GetByKey || !GetById || !Subscribe || !Unsubscribe)
        return;
    Session.flags = FWPM_SESSION_FLAG_DYNAMIC;
    CheckError(FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, &Session, &Engine), ERROR_SUCCESS);
    CheckError(FwpmEngineOpen0(NULL, RPC_C_AUTHN_WINNT, NULL, NULL, &Reader), ERROR_SUCCESS);
    if (!Engine || !Reader)
        return;
    Provider.providerKey = ProviderKey;
    Provider.displayData.name = L"Callout provider";
    CheckError(FwpmProviderAdd0(Engine, &Provider, NULL), ERROR_SUCCESS);

    _SEH2_TRY
    {
        TestLookup(Engine, Reader, GetByKey, GetById);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Exception = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(Exception == 0, "lookup raised %lx\n", Exception);

    Exception = 0;
    _SEH2_TRY
    {
        TestChanges(Engine, Reader, Subscribe, Unsubscribe);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Exception = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    ok(Exception == 0, "subscription raised %lx\n", Exception);

    CheckError(FwpmEngineClose0(Engine), ERROR_SUCCESS);
    CheckError(FwpmEngineClose0(Reader), ERROR_SUCCESS);
}
