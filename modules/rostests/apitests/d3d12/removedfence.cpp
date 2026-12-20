/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Fences of a removed device report every value as reached
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "d3d12_apitest.h"

START_TEST(removedfence)
{
    ID3D12Device *device = d3d12_test_create_device();
    ID3D12Device5 *device5 = NULL;
    ID3D12Fence *fence = NULL;
    ID3D12Fence *other = NULL;
    ID3D12Fence *late = NULL;
    ID3D12Device1 *device1 = NULL;
    HANDLE event;
    HRESULT hr;
    BOOL finished, signalled;

    if (!device)
    {
        skip("no D3D12 device\n");
        return;
    }
    hr = device->QueryInterface(__uuidof(ID3D12Device5), reinterpret_cast<void **>(&device5));
    if (FAILED(hr))
    {
        skip("no ID3D12Device5: %#lx\n", hr);
        device->Release();
        return;
    }
    hr = device->CreateFence(5, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void **>(&fence));
    ok(hr == S_OK, "CreateFence: %#lx\n", hr);
    hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void **>(&other));
    ok(hr == S_OK, "CreateFence for the second fence: %#lx\n", hr);
    if (fence && other)
    {
        ok(fence->GetCompletedValue() == 5, "completed value before removal %I64u\n", fence->GetCompletedValue());

        device5->RemoveDevice();
        hr = device->GetDeviceRemovedReason();
        ok(hr == DXGI_ERROR_DEVICE_REMOVED, "removed reason %#lx\n", hr);
        finished = fence->GetCompletedValue() == ~(UINT64)0;
        ok(finished, "completed value after removal %#I64x\n", fence->GetCompletedValue());

        event = CreateEventW(NULL, FALSE, FALSE, NULL);
        ok(event != NULL, "CreateEvent failed: %lu\n", GetLastError());
        if (event)
        {
            hr = fence->SetEventOnCompletion(10, event);
            ok(hr == S_OK, "SetEventOnCompletion after removal: %#lx\n", hr);
            signalled = WaitForSingleObject(event, 0) == WAIT_OBJECT_0;
            ok(signalled, "the event of a removed device's fence was not set\n");
            if (!signalled)
                finished = FALSE;

            hr = other->SetEventOnCompletion(~(UINT64)0, event);
            ok(hr == S_OK, "SetEventOnCompletion for the largest value after removal: %#lx\n", hr);
            ok(WaitForSingleObject(event, 0) == WAIT_OBJECT_0, "the event for the largest fence value was not set after removal\n");

            if (SUCCEEDED(device->QueryInterface(__uuidof(ID3D12Device1), reinterpret_cast<void **>(&device1))))
            {
                ID3D12Fence *fences[2] = { fence, other };
                UINT64 values[2] = { 100, 200 };

                hr = device1->SetEventOnMultipleFenceCompletion(fences, values, 2, D3D12_MULTIPLE_FENCE_WAIT_FLAG_ALL, event);
                ok(hr == S_OK, "SetEventOnMultipleFenceCompletion after removal: %#lx\n", hr);
                ok(WaitForSingleObject(event, 0) == WAIT_OBJECT_0, "the event for several fences was not set after removal\n");
                device1->Release();
            }
            CloseHandle(event);
        }

        if (finished)
        {
            hr = fence->SetEventOnCompletion(10, NULL);
            ok(hr == S_OK, "SetEventOnCompletion without an event after removal: %#lx\n", hr);
        }
        else
        {
            ok(0, "the fence of a removed device still has pending work, not waiting on it without an event\n");
        }

        hr = fence->Signal(20);
        ok(hr == S_OK, "Signal after removal: %#lx\n", hr);
        ok(fence->GetCompletedValue() == ~(UINT64)0, "completed value after a signal on a removed device %#I64x\n", fence->GetCompletedValue());
        ok(other->GetCompletedValue() == ~(UINT64)0, "completed value of a second fence after removal %#I64x\n", other->GetCompletedValue());

        hr = device->CreateFence(3, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void **>(&late));
        ok(hr == DXGI_ERROR_DEVICE_REMOVED, "CreateFence after removal: %#lx\n", hr);
        if (late)
            late->Release();
    }
    if (other)
        other->Release();
    if (fence)
        fence->Release();
    device5->Release();
    device->Release();
}
