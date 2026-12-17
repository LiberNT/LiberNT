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
    HANDLE event;
    HRESULT hr;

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
    if (fence)
    {
        ok(fence->GetCompletedValue() == 5, "completed value before removal %I64u\n", fence->GetCompletedValue());

        device5->RemoveDevice();
        hr = device->GetDeviceRemovedReason();
        ok(hr == DXGI_ERROR_DEVICE_REMOVED, "removed reason %#lx\n", hr);
        ok(fence->GetCompletedValue() == ~(UINT64)0, "completed value after removal %#I64x\n", fence->GetCompletedValue());

        event = CreateEventW(NULL, FALSE, FALSE, NULL);
        ok(event != NULL, "CreateEvent failed: %lu\n", GetLastError());
        if (event)
        {
            hr = fence->SetEventOnCompletion(10, event);
            trace("SetEventOnCompletion after removal: %#lx\n", hr);
            ok(WaitForSingleObject(event, 0) == WAIT_OBJECT_0, "the event of a removed device's fence was not set\n");
            CloseHandle(event);
        }
        fence->Release();
    }
    device5->Release();
    device->Release();
}
