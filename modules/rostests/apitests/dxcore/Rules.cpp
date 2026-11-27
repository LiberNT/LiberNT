/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     DXCore adapter set state, adapter list sort and event notification registration rules
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <stdint.h>
#include <initguid.h>
#include <dxgi.h>
#include <dxcore.h>

static void TestSetState(IDXCoreAdapter *adapter)
{
    DXCoreAdapterMemoryBudgetNodeSegmentGroup input = { 0, DXCoreSegmentGroup::Local };
    UINT64 reservation = 0;
    UINT mode = 0;
    HRESULT hr;
    UINT state;

    ok(adapter->IsSetStateSupported(DXCoreAdapterState::AdapterMemoryBudget), "memory budget is not settable\n");
    for (state = 0; state <= 13; state++)
    {
        if (state == 1)
            continue;
        hr = adapter->SetState((DXCoreAdapterState)state, 0, NULL, sizeof(reservation), &reservation);
        ok(hr == DXGI_ERROR_INVALID_CALL, "set state %u: %#lx\n", state, hr);
    }
    hr = adapter->SetState((DXCoreAdapterState)11, 0, NULL, sizeof(mode), &mode);
    ok(hr == DXGI_ERROR_INVALID_CALL, "set hybrid mode: %#lx\n", hr);
    hr = adapter->SetState(DXCoreAdapterState::AdapterMemoryBudget, sizeof(input), NULL, sizeof(reservation),
                           &reservation);
    ok(hr == E_POINTER, "reservation without an input: %#lx\n", hr);
    hr = adapter->SetState(DXCoreAdapterState::AdapterMemoryBudget, 4, &input, sizeof(reservation), &reservation);
    ok(hr == E_INVALIDARG, "reservation with a short input: %#lx\n", hr);
    hr = adapter->SetState(DXCoreAdapterState::AdapterMemoryBudget, sizeof(input), &input, sizeof(reservation), NULL);
    ok(hr == E_POINTER, "reservation without data: %#lx\n", hr);
    hr = adapter->SetState(DXCoreAdapterState::AdapterMemoryBudget, sizeof(input), &input, 4, &reservation);
    ok(hr == E_INVALIDARG, "reservation with short data: %#lx\n", hr);
    input.segmentGroup = (DXCoreSegmentGroup)2;
    hr = adapter->SetState(DXCoreAdapterState::AdapterMemoryBudget, sizeof(input), &input, sizeof(reservation),
                           &reservation);
    ok(hr == E_INVALIDARG, "reservation for segment group 2: %#lx\n", hr);
}

static void TestSort(IDXCoreAdapterList *list)
{
    static const DXCoreAdapterPreference unknown[] = { (DXCoreAdapterPreference)7, DXCoreAdapterPreference::HighPerformance };
    static const DXCoreAdapterPreference hardware = DXCoreAdapterPreference::Hardware;
    HRESULT hr;

    hr = list->Sort(0, &hardware);
    ok(hr == E_INVALIDARG, "sort without preferences: %#lx\n", hr);
    hr = list->Sort(1, NULL);
    ok(hr == E_INVALIDARG, "sort with a NULL array: %#lx\n", hr);
    hr = list->Sort(1, unknown);
    ok(hr == S_OK, "sort by an unknown preference: %#lx\n", hr);
    hr = list->Sort(2, unknown);
    ok(hr == S_OK, "sort by an unknown and a known preference: %#lx\n", hr);
    ok(!list->IsAdapterPreferenceSupported((DXCoreAdapterPreference)7), "preference 7 is supported\n");
}

static LONG callbacks;
static HANDLE called;

static void STDMETHODCALLTYPE Callback(DXCoreNotificationType type, IUnknown *object, void *context)
{
    if (InterlockedIncrement(&callbacks) == 2 && called)
        SetEvent(called);
}

class Stranger : public IUnknown
{
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **out) override
    {
        *out = NULL;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 2; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
};

static void TestNotifications(IDXCoreAdapterFactory *factory, IDXCoreAdapterList *list, IDXCoreAdapter *adapter)
{
    Stranger stranger;
    uint32_t first = 0, cookie, taken[3] = {};
    HRESULT hr;
    UINT type;

    hr = factory->RegisterEventNotification(list, DXCoreNotificationType::AdapterListStale, Callback, NULL, &first);
    ok(hr == S_OK && first, "list stale on a list: %#lx, cookie %u\n", hr, first);
    for (type = 1; type <= 3; type++)
    {
        cookie = 0xdead;
        hr = factory->RegisterEventNotification(list, (DXCoreNotificationType)type, Callback, NULL, &cookie);
        ok(hr == E_INVALIDARG && !cookie, "type %u on a list: %#lx, cookie %u\n", type, hr, cookie);
    }
    cookie = 0xdead;
    hr = factory->RegisterEventNotification(list, (DXCoreNotificationType)4, Callback, NULL, &cookie);
    ok(hr == DXGI_ERROR_INVALID_CALL && !cookie, "type 4: %#lx, cookie %u\n", hr, cookie);
    cookie = 0xdead;
    hr = factory->RegisterEventNotification(adapter, DXCoreNotificationType::AdapterListStale, Callback, NULL, &cookie);
    ok(hr == E_INVALIDARG && !cookie, "list stale on an adapter: %#lx, cookie %u\n", hr, cookie);
    callbacks = 0;
    called = CreateEventW(NULL, TRUE, FALSE, NULL);
    for (type = 1; type <= 3; type++)
    {
        hr = factory->RegisterEventNotification(adapter, (DXCoreNotificationType)type, Callback, NULL, &taken[type - 1]);
        ok(hr == S_OK, "type %u on an adapter: %#lx\n", type, hr);
    }
    ok(WaitForSingleObject(called, 2000) == WAIT_OBJECT_0, "budget and teardown watchers were called %ld times\n",
       callbacks);
    ok(taken[0] == first + 5 && taken[1] == first + 6 && taken[2] == first + 7,
       "cookies %u %u %u after %u\n", taken[0], taken[1], taken[2], first);

    hr = factory->RegisterEventNotification(list, DXCoreNotificationType::AdapterListStale, Callback, NULL, NULL);
    ok(hr == E_POINTER, "no cookie: %#lx\n", hr);
    cookie = 0xdead;
    hr = factory->RegisterEventNotification(list, DXCoreNotificationType::AdapterListStale, NULL, NULL, &cookie);
    ok(hr == E_POINTER && !cookie, "no callback: %#lx, cookie %u\n", hr, cookie);
    cookie = 0xdead;
    hr = factory->RegisterEventNotification(NULL, DXCoreNotificationType::AdapterListStale, Callback, NULL, &cookie);
    ok(hr == E_INVALIDARG && !cookie, "no object: %#lx, cookie %u\n", hr, cookie);
    cookie = 0xdead;
    hr = factory->RegisterEventNotification(&stranger, DXCoreNotificationType::AdapterListStale, Callback, NULL, &cookie);
    ok(hr == E_INVALIDARG && !cookie, "foreign object: %#lx, cookie %u\n", hr, cookie);
    cookie = 0xdead;
    hr = factory->RegisterEventNotification(list, (DXCoreNotificationType)9, Callback, NULL, &cookie);
    ok(hr == DXGI_ERROR_INVALID_CALL && !cookie, "type 9: %#lx, cookie %u\n", hr, cookie);

    ok(factory->UnregisterEventNotification(first) == S_OK, "unregister %u failed\n", first);
    for (type = 0; type < 3; type++)
        ok(factory->UnregisterEventNotification(taken[type]) == S_OK, "unregister %u failed\n", taken[type]);
    for (cookie = first; cookie <= first + 8; cookie++)
        ok(factory->UnregisterEventNotification(cookie) == E_INVALIDARG, "cookie %u is still registered\n", cookie);
    ok(callbacks == 2, "%ld callbacks after unregistering\n", callbacks);
    CloseHandle(called);
    called = NULL;
}

START_TEST(Rules)
{
    IDXCoreAdapterFactory *factory = NULL;
    IDXCoreAdapterList *list = NULL;
    IDXCoreAdapter *adapter = NULL;
    HRESULT hr;

    hr = DXCoreCreateAdapterFactory(IID_IDXCoreAdapterFactory, (void **)&factory);
    ok(hr == S_OK, "DXCoreCreateAdapterFactory returned %#lx\n", hr);
    if (!factory) return;
    hr = factory->CreateAdapterList(1, &DXCORE_ADAPTER_ATTRIBUTE_D3D11_GRAPHICS, IID_IDXCoreAdapterList,
                                    (void **)&list);
    ok(hr == S_OK, "CreateAdapterList returned %#lx\n", hr);
    if (list && list->GetAdapterCount())
        list->GetAdapter(0, IID_IDXCoreAdapter, (void **)&adapter);
    ok(adapter != NULL, "no D3D11 adapter\n");
    if (adapter)
    {
        TestSetState(adapter);
        TestSort(list);
        TestNotifications(factory, list, adapter);
        adapter->Release();
    }
    if (list) list->Release();
    factory->Release();
}
