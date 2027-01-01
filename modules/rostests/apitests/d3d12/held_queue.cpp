/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A command queue takes work from one thread while its first wait is still closed
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "d3d12_apitest.h"

#define HELD_CALLS 1000

START_TEST(held_queue)
{
    static const char *const Names[] = {"signals", "command lists", "waits"};

    for (UINT Kind = 0; Kind < ARRAYSIZE(Names); ++Kind)
    {
        ID3D12Device *Device = NULL;
        ID3D12CommandQueue *Queue = NULL;
        ID3D12CommandAllocator *Allocator = NULL;
        ID3D12GraphicsCommandList *List = NULL;
        ID3D12Fence *Gate = NULL, *Count = NULL, *Done = NULL;
        D3D12_COMMAND_QUEUE_DESC Desc = {};
        HRESULT hr, Last;
        UINT Taken = 0;

        hr = D3D12CreateDevice(NULL, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&Device));
        ok(hr == S_OK, "%s: D3D12CreateDevice returned 0x%08lx\n", Names[Kind], hr);
        if (FAILED(hr))
            return;
        hr = Device->CreateCommandQueue(&Desc, IID_PPV_ARGS(&Queue));
        ok(hr == S_OK, "CreateCommandQueue returned 0x%08lx\n", hr);
        hr = Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&Allocator));
        ok(hr == S_OK, "CreateCommandAllocator returned 0x%08lx\n", hr);
        hr = Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, Allocator, NULL, IID_PPV_ARGS(&List));
        ok(hr == S_OK, "CreateCommandList returned 0x%08lx\n", hr);
        hr = List->Close();
        ok(hr == S_OK, "Close returned 0x%08lx\n", hr);
        hr = Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&Gate));
        ok(hr == S_OK, "CreateFence returned 0x%08lx\n", hr);
        hr = Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&Count));
        ok(hr == S_OK, "CreateFence returned 0x%08lx\n", hr);
        hr = Device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&Done));
        ok(hr == S_OK, "CreateFence returned 0x%08lx\n", hr);

        hr = Queue->Wait(Gate, 1);
        ok(hr == S_OK, "%s: the first wait returned 0x%08lx\n", Names[Kind], hr);
        while (SUCCEEDED(hr) && Taken < HELD_CALLS)
        {
            if (Kind == 0)
                hr = Queue->Signal(Count, Taken + 1);
            else if (Kind == 1)
            {
                ID3D12CommandList *Lists[] = {List};

                Queue->ExecuteCommandLists(1, Lists);
                hr = Device->GetDeviceRemovedReason();
            }
            else
                hr = Queue->Wait(Gate, 1);
            if (SUCCEEDED(hr))
                ++Taken;
        }
        ok(Taken == HELD_CALLS, "%s: the queue took %u of %u, then 0x%08lx\n", Names[Kind], Taken, HELD_CALLS, hr);
        Last = Queue->Signal(Done, 1);
        ok(Last == S_OK, "%s: the last signal returned 0x%08lx\n", Names[Kind], Last);
        ok(Count->GetCompletedValue() == 0, "%s: a signal passed the closed wait\n", Names[Kind]);
        ok(Done->GetCompletedValue() == 0, "%s: the last signal passed the closed wait\n", Names[Kind]);

        hr = Gate->Signal(1);
        ok(hr == S_OK, "%s: opening the wait returned 0x%08lx\n", Names[Kind], hr);
        if (SUCCEEDED(Last))
        {
            hr = Done->SetEventOnCompletion(1, NULL);
            ok(hr == S_OK, "%s: waiting for the queue returned 0x%08lx\n", Names[Kind], hr);
            ok(Done->GetCompletedValue() == 1, "%s: the last signal wrote %I64u\n", Names[Kind], Done->GetCompletedValue());
            ok(Count->GetCompletedValue() == (Kind == 0 ? HELD_CALLS : 0), "%s: the counter is %I64u\n", Names[Kind], Count->GetCompletedValue());
        }
        else
        {
            skip("%s: the queue refused the last signal\n", Names[Kind]);
        }
        hr = Device->GetDeviceRemovedReason();
        ok(hr == S_OK, "%s: the device was removed: 0x%08lx\n", Names[Kind], hr);

        Done->Release();
        Count->Release();
        Gate->Release();
        List->Release();
        Allocator->Release();
        Queue->Release();
        Device->Release();
    }
}
