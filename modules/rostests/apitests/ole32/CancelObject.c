/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test CoSetCancelObject, CoGetCancelObject, CoCancelCall and CoTestCancel
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <objbase.h>
#include <objidl.h>

typedef struct _TEST_CANCEL
{
    ICancelMethodCalls ICancelMethodCalls_iface;
    LONG Ref;
    LONG CancelCalls;
    ULONG LastTimeout;
    BOOL Canceled;
    BOOL SupportsCancel;
} TEST_CANCEL;

static TEST_CANCEL *
impl_from(ICancelMethodCalls *iface)
{
    return CONTAINING_RECORD(iface, TEST_CANCEL, ICancelMethodCalls_iface);
}

static HRESULT WINAPI
Cancel_QueryInterface(ICancelMethodCalls *iface, REFIID riid, void **ppv)
{
    if (IsEqualIID(riid, &IID_IUnknown) || (IsEqualIID(riid, &IID_ICancelMethodCalls) && impl_from(iface)->SupportsCancel))
    {
        *ppv = iface;
        ICancelMethodCalls_AddRef(iface);
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

static ULONG WINAPI Cancel_AddRef(ICancelMethodCalls *iface) { return InterlockedIncrement(&impl_from(iface)->Ref); }
static ULONG WINAPI Cancel_Release(ICancelMethodCalls *iface) { return InterlockedDecrement(&impl_from(iface)->Ref); }

static HRESULT WINAPI
Cancel_Cancel(ICancelMethodCalls *iface, ULONG Timeout)
{
    TEST_CANCEL *This = impl_from(iface);

    This->CancelCalls++;
    This->LastTimeout = Timeout;
    This->Canceled = TRUE;
    return S_OK;
}

static HRESULT WINAPI
Cancel_TestCancel(ICancelMethodCalls *iface)
{
    return impl_from(iface)->Canceled ? RPC_E_CALL_CANCELED : S_OK;
}

static ICancelMethodCallsVtbl CancelVtbl = { Cancel_QueryInterface, Cancel_AddRef, Cancel_Release, Cancel_Cancel, Cancel_TestCancel };

static void
InitCancel(TEST_CANCEL *Cancel, BOOL SupportsCancel)
{
    ZeroMemory(Cancel, sizeof(*Cancel));
    Cancel->ICancelMethodCalls_iface.lpVtbl = &CancelVtbl;
    Cancel->Ref = 1;
    Cancel->SupportsCancel = SupportsCancel;
}

static DWORD MainThreadId;
static TEST_CANCEL *SharedCancel;

static DWORD WINAPI
OtherThread(PVOID Param)
{
    ICancelMethodCalls *Found = NULL;
    HRESULT hr;

    hr = CoGetCancelObject(MainThreadId, &IID_ICancelMethodCalls, (void **)&Found);
    ok(hr == S_OK && Found == &SharedCancel->ICancelMethodCalls_iface, "other thread: CoGetCancelObject 0x%lx %p\n", hr, Found);
    if (Found)
        ICancelMethodCalls_Release(Found);
    hr = CoCancelCall(MainThreadId, 7);
    ok(hr == S_OK, "other thread: CoCancelCall returned 0x%lx\n", hr);
    Found = (ICancelMethodCalls *)0xdeadbeef;
    hr = CoGetCancelObject(0, &IID_ICancelMethodCalls, (void **)&Found);
    ok(hr == RPC_E_NO_CONTEXT && Found == (ICancelMethodCalls *)0xdeadbeef, "other thread: its own cancel object: 0x%lx %p\n", hr, Found);
    return 0;
}

START_TEST(CancelObject)
{
    TEST_CANCEL First, Second, NoCancel;
    ICancelMethodCalls *Found;
    HANDLE Thread;
    HRESULT hr, NoObject;

    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    MainThreadId = GetCurrentThreadId();
    InitCancel(&First, TRUE);
    InitCancel(&Second, TRUE);
    InitCancel(&NoCancel, FALSE);

    Found = (ICancelMethodCalls *)0xdeadbeef;
    NoObject = CoGetCancelObject(0, &IID_ICancelMethodCalls, (void **)&Found);
    ok(NoObject == RPC_E_NO_CONTEXT, "no cancel object: CoGetCancelObject 0x%lx\n", NoObject);
    ok(Found == (ICancelMethodCalls *)0xdeadbeef, "no cancel object: %p\n", Found);
    hr = CoTestCancel();
    ok(hr == RPC_E_CALL_COMPLETE, "no cancel object: CoTestCancel 0x%lx\n", hr);
    hr = CoCancelCall(MainThreadId, 0);
    ok(hr == NoObject, "no cancel object: CoCancelCall 0x%lx\n", hr);

    ok(CoSetCancelObject((IUnknown *)&First.ICancelMethodCalls_iface) == S_OK, "CoSetCancelObject failed\n");
    ok(First.Ref == 2, "ref %ld after CoSetCancelObject\n", First.Ref);
    Found = NULL;
    hr = CoGetCancelObject(MainThreadId, &IID_ICancelMethodCalls, (void **)&Found);
    ok(hr == S_OK && Found == &First.ICancelMethodCalls_iface, "CoGetCancelObject(thread): 0x%lx %p\n", hr, Found);
    if (Found)
        ICancelMethodCalls_Release(Found);
    hr = CoGetCancelObject(0, &IID_ICancelMethodCalls, (void **)&Found);
    ok(hr == S_OK && Found == &First.ICancelMethodCalls_iface, "CoGetCancelObject(0): 0x%lx %p\n", hr, Found);
    if (Found)
        ICancelMethodCalls_Release(Found);
    ok(First.Ref == 2, "ref %ld after the lookups\n", First.Ref);

    ok(CoTestCancel() == RPC_E_CALL_COMPLETE, "CoTestCancel outside a call before cancelling\n");
    hr = CoCancelCall(MainThreadId, 5);
    ok(hr == S_OK, "CoCancelCall returned 0x%lx\n", hr);
    ok(First.CancelCalls == 1 && First.LastTimeout == 5, "Cancel called %ld times, timeout %lu\n", First.CancelCalls, First.LastTimeout);
    ok(CoTestCancel() == RPC_E_CALL_COMPLETE, "CoTestCancel outside a call after cancelling\n");

    First.Canceled = FALSE;
    SharedCancel = &First;
    Thread = CreateThread(NULL, 0, OtherThread, NULL, 0, NULL);
    WaitForSingleObject(Thread, INFINITE);
    CloseHandle(Thread);
    ok(First.CancelCalls == 2 && First.LastTimeout == 7, "cross-thread Cancel: %ld calls, timeout %lu\n", First.CancelCalls, First.LastTimeout);

    ok(CoSetCancelObject((IUnknown *)&Second.ICancelMethodCalls_iface) == S_OK, "setting a second cancel object failed\n");
    hr = CoGetCancelObject(0, &IID_ICancelMethodCalls, (void **)&Found);
    ok(hr == S_OK && Found == &Second.ICancelMethodCalls_iface, "stacked object: 0x%lx %p\n", hr, Found);
    if (Found)
        ICancelMethodCalls_Release(Found);
    ok(CoSetCancelObject(NULL) == S_OK, "popping the second object failed\n");
    ok(Second.Ref == 1, "second object ref %ld after popping\n", Second.Ref);
    hr = CoGetCancelObject(0, &IID_ICancelMethodCalls, (void **)&Found);
    ok(hr == S_OK && Found == &First.ICancelMethodCalls_iface, "after popping: 0x%lx %p\n", hr, Found);
    if (Found)
        ICancelMethodCalls_Release(Found);
    ok(CoSetCancelObject(NULL) == S_OK, "popping the first object failed\n");
    ok(First.Ref == 1, "first object ref %ld after popping\n", First.Ref);
    hr = CoGetCancelObject(0, &IID_ICancelMethodCalls, (void **)&Found);
    ok(hr == NoObject, "after popping everything: 0x%lx\n", hr);

    hr = CoSetCancelObject((IUnknown *)&NoCancel.ICancelMethodCalls_iface);
    ok(FAILED(hr), "setting an object without ICancelMethodCalls succeeded\n");
    trace("CoSetCancelObject without ICancelMethodCalls: 0x%lx\n", hr);
    hr = CoCancelCall(MainThreadId, 0);
    ok(hr == RPC_E_NO_CONTEXT, "cancel object without ICancelMethodCalls: CoCancelCall 0x%lx\n", hr);
    hr = CoTestCancel();
    ok(hr == RPC_E_CALL_COMPLETE, "cancel object without ICancelMethodCalls: CoTestCancel 0x%lx\n", hr);
    ok(NoCancel.Ref == 1, "object without ICancelMethodCalls: ref %ld\n", NoCancel.Ref);

    CoUninitialize();
}
