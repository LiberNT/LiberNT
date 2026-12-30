/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that evicting a heap nobody uses does not wait for work that is queued for other memory
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"

/* Only a failing run waits this long; it lets a blocked call finish. */
#define GUARD_MS 2000
#define HEAP_SIZE (8 * 1024 * 1024)
#define ROUNDS 4

struct Guard
{
    ID3D12Fence *Hold;
    UINT64 Value;
    HANDLE Done;
};

static DWORD WINAPI GuardThread(void *Parameter)
{
    Guard *State = static_cast<Guard *>(Parameter);

    if (WaitForSingleObject(State->Done, GUARD_MS) == WAIT_TIMEOUT) State->Hold->Signal(State->Value);
    return 0;
}

static ID3D12Resource *CreateBuffer(ID3D12Device *Device, ID3D12Heap *Heap, D3D12_HEAP_TYPE Type, D3D12_RESOURCE_STATES State)
{
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, HEAP_SIZE, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 },
                                       D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE };
    const D3D12_HEAP_PROPERTIES Properties = { Type };
    ID3D12Resource *Buffer = NULL;
    HRESULT Hr;

    Hr = Heap ? Device->CreatePlacedResource(Heap, 0, &Desc, State, NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&Buffer))
              : Device->CreateCommittedResource(&Properties, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource),
                                                reinterpret_cast<void **>(&Buffer));
    ok(Hr == S_OK, "buffer: %#lx\n", Hr);
    return Buffer;
}

START_TEST(evict_queued)
{
    const D3D12_HEAP_DESC HeapDesc = { HEAP_SIZE, { D3D12_HEAP_TYPE_DEFAULT }, 0, D3D12_HEAP_FLAG_ALLOW_ONLY_BUFFERS };
    ID3D12Resource *Source = NULL, *Used = NULL, *Unused = NULL, *Back = NULL;
    const D3D12_RANGE None = { 0, 0 }, All = { 0, HEAP_SIZE };
    struct d3d12_test_context Context;
    ID3D12CommandList *List;
    ID3D12Heap *Heap = NULL;
    UINT Wrong = 0;
    Guard State = {};
    BYTE *Data;
    HRESULT Hr;

    if (!d3d12_test_init(&Context))
    {
        skip("No D3D12 device\n");
        return;
    }
    State.Done = CreateEventW(NULL, TRUE, FALSE, NULL);
    Hr = Context.device->CreateFence(0, D3D12_FENCE_FLAG_NONE, __uuidof(ID3D12Fence), reinterpret_cast<void **>(&State.Hold));
    ok(Hr == S_OK, "fence: %#lx\n", Hr);
    Hr = Context.device->CreateHeap(&HeapDesc, __uuidof(ID3D12Heap), reinterpret_cast<void **>(&Heap));
    ok(Hr == S_OK, "heap: %#lx\n", Hr);
    Source = CreateBuffer(Context.device, NULL, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    Used = CreateBuffer(Context.device, NULL, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
    Back = CreateBuffer(Context.device, NULL, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    if (Heap) Unused = CreateBuffer(Context.device, Heap, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!State.Hold || !Heap || !Source || !Used || !Back || !Unused) return;
    Hr = Source->Map(0, &None, reinterpret_cast<void **>(&Data));
    ok(Hr == S_OK, "map: %#lx\n", Hr);
    if (FAILED(Hr)) return;
    memset(Data, 0x5a, HEAP_SIZE);
    Source->Unmap(0, NULL);

    /* The unused buffer gets a content that has to survive. */
    Context.list->CopyResource(Unused, Source);
    ok(d3d12_test_execute(&Context, Context.list, D3D12_TEST_WAIT), "filling the buffer failed\n");

    for (UINT Round = 1; Round <= ROUNDS; ++Round)
    {
        HANDLE Thread;

        State.Value = Round;
        ResetEvent(State.Done);
        Thread = CreateThread(NULL, 0, GuardThread, &State, 0, NULL);
        ok(Thread != NULL, "guard thread: %lu\n", GetLastError());
        if (!Thread) return;
        Hr = Context.allocator->Reset();
        ok(Hr == S_OK, "allocator: %#lx\n", Hr);
        Hr = Context.list->Reset(Context.allocator, NULL);
        ok(Hr == S_OK, "list: %#lx\n", Hr);
        Context.list->CopyResource(Used, Source);
        Hr = Context.list->Close();
        ok(Hr == S_OK, "close: %#lx\n", Hr);
        Hr = Context.queue->Wait(State.Hold, Round);
        ok(Hr == S_OK, "holding the queue: %#lx\n", Hr);
        List = Context.list;
        Context.queue->ExecuteCommandLists(1, &List);
        if (State.Hold->GetCompletedValue() < Round)
        {
            ID3D12Pageable *Page = Heap;

            Hr = Context.device->Evict(1, &Page);
            ok(Hr == S_OK, "Evict: %#lx\n", Hr);
            ok(State.Hold->GetCompletedValue() < Round, "round %u: Evict waited for the queued work\n", Round);
            Hr = Context.device->MakeResident(1, &Page);
            ok(Hr == S_OK, "MakeResident: %#lx\n", Hr);
            ok(State.Hold->GetCompletedValue() < Round, "round %u: MakeResident waited for the queued work\n", Round);
        }
        else skip("round %u: the work was not held\n", Round);
        SetEvent(State.Done);
        WaitForSingleObject(Thread, INFINITE);
        CloseHandle(Thread);
        State.Hold->Signal(Round);
        ok(d3d12_test_wait_queue(Context.device, Context.queue, D3D12_TEST_WAIT), "round %u: the queued work never ended\n", Round);
    }

    Hr = Context.allocator->Reset();
    if (SUCCEEDED(Hr)) Hr = Context.list->Reset(Context.allocator, NULL);
    ok(Hr == S_OK, "list: %#lx\n", Hr);
    d3d12_test_transition(Context.list, Unused, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Context.list->CopyResource(Back, Unused);
    ok(d3d12_test_execute(&Context, Context.list, D3D12_TEST_WAIT), "reading the buffer failed\n");
    Hr = Back->Map(0, &All, reinterpret_cast<void **>(&Data));
    ok(Hr == S_OK, "map: %#lx\n", Hr);
    if (SUCCEEDED(Hr))
    {
        for (UINT Index = 0; Index < HEAP_SIZE; ++Index) Wrong += Data[Index] != 0x5a;
        Back->Unmap(0, &None);
    }
    ok(!Wrong, "%u bytes were lost by the eviction\n", Wrong);
    Hr = Context.device->GetDeviceRemovedReason();
    ok(Hr == S_OK, "device removed: %#lx\n", Hr);
    Unused->Release();
    Back->Release();
    Used->Release();
    Source->Release();
    Heap->Release();
    State.Hold->Release();
    CloseHandle(State.Done);
    d3d12_test_destroy(&Context);
}
