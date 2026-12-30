/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Unordered access view clears of every view dimension, predicated clears and concurrent first clears
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

enum clear_kind
{
    KIND_BUFFER,
    KIND_1D,
    KIND_1D_ARRAY,
    KIND_2D,
    KIND_2D_ARRAY,
    KIND_3D,
};

struct clear_target
{
    ID3D12Resource *resource;
    D3D12_RESOURCE_STATES state;
    BOOL integer;
};

static const char *KindName(UINT kind)
{
    static const char *const names[] = { "buffer", "1d", "1d array", "2d", "2d array", "3d" };
    return names[kind];
}

static BOOL CreateTarget(ID3D12Device *device, UINT kind, BOOL integer, struct clear_target *target)
{
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    D3D12_RESOURCE_DESC desc = {};
    HRESULT hr;

    desc.Format = integer ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R32_FLOAT;
    desc.SampleDesc.Count = 1;
    desc.MipLevels = 1;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    target->state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    target->integer = integer;
    switch (kind)
    {
        case KIND_BUFFER:
            desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            desc.Format = DXGI_FORMAT_UNKNOWN;
            desc.Width = 64 * sizeof(DWORD);
            desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            target->state = D3D12_RESOURCE_STATE_COMMON;
            break;
        case KIND_1D:
        case KIND_1D_ARRAY:
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE1D;
            desc.Width = 16;
            desc.DepthOrArraySize = kind == KIND_1D_ARRAY ? 2 : 1;
            break;
        case KIND_2D:
        case KIND_2D_ARRAY:
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width = 8;
            desc.Height = 8;
            desc.DepthOrArraySize = kind == KIND_2D_ARRAY ? 2 : 1;
            break;
        default:
            desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE3D;
            desc.Width = 4;
            desc.Height = 4;
            desc.DepthOrArraySize = 4;
            break;
    }
    target->resource = NULL;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, target->state, NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&target->resource));
    ok(hr == S_OK, "%s %s target: %#lx\n", KindName(kind), integer ? "uint" : "float", hr);
    return SUCCEEDED(hr);
}

static void FillView(UINT kind, BOOL integer, D3D12_UNORDERED_ACCESS_VIEW_DESC *view)
{
    memset(view, 0, sizeof(*view));
    view->Format = integer ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R32_FLOAT;
    switch (kind)
    {
        case KIND_BUFFER:
            view->ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
            view->Buffer.NumElements = 64;
            break;
        case KIND_1D:
            view->ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1D;
            break;
        case KIND_1D_ARRAY:
            view->ViewDimension = D3D12_UAV_DIMENSION_TEXTURE1DARRAY;
            view->Texture1DArray.ArraySize = 2;
            break;
        case KIND_2D:
            view->ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
            break;
        case KIND_2D_ARRAY:
            view->ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            view->Texture2DArray.ArraySize = 2;
            break;
        default:
            view->ViewDimension = D3D12_UAV_DIMENSION_TEXTURE3D;
            view->Texture3D.WSize = 4;
            break;
    }
}

static ID3D12DescriptorHeap *CreateViewHeap(ID3D12Device *device, BOOL visible, UINT count)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc = {};
    ID3D12DescriptorHeap *heap = NULL;
    HRESULT hr;

    desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    desc.NumDescriptors = count;
    desc.Flags = visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    hr = device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));
    ok(hr == S_OK, "CreateDescriptorHeap(visible %d): %#lx\n", visible, hr);
    return heap;
}

static void RecordClear(ID3D12Device *device, ID3D12GraphicsCommandList *list, ID3D12DescriptorHeap *cpu_heap,
        ID3D12DescriptorHeap *gpu_heap, UINT slot, UINT kind, struct clear_target *target, DWORD value)
{
    UINT increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = cpu_heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_CPU_DESCRIPTOR_HANDLE visible = gpu_heap->GetCPUDescriptorHandleForHeapStart();
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = gpu_heap->GetGPUDescriptorHandleForHeapStart();
    D3D12_UNORDERED_ACCESS_VIEW_DESC view;
    D3D12_RESOURCE_BARRIER barrier = {};
    UINT values[4] = { value, value, value, value };
    FLOAT floats[4];

    cpu.ptr += slot * increment;
    visible.ptr += slot * increment;
    gpu.ptr += slot * increment;
    FillView(kind, target->integer, &view);
    device->CreateUnorderedAccessView(target->resource, NULL, &view, cpu);
    device->CreateUnorderedAccessView(target->resource, NULL, &view, visible);
    list->SetDescriptorHeaps(1, &gpu_heap);
    if (target->integer)
    {
        list->ClearUnorderedAccessViewUint(gpu, cpu, target->resource, values, 0, NULL);
    }
    else
    {
        memcpy(&floats[0], &value, sizeof(value));
        floats[1] = floats[2] = floats[3] = floats[0];
        list->ClearUnorderedAccessViewFloat(gpu, cpu, target->resource, floats, 0, NULL);
    }
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = target->resource;
    list->ResourceBarrier(1, &barrier);
    target->state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
}

/* Copies every subresource to a readback buffer and returns the first element that differs from the value. */
static void CheckContents(struct d3d12_test_context *context, struct clear_target *target, DWORD value,
        const char *name)
{
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layouts[4];
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_READBACK };
    D3D12_RESOURCE_DESC desc = target->resource->GetDesc(), buffer = {};
    UINT rows[4], subresources, wrong = 0, first_wrong = 0;
    ID3D12Resource *readback = NULL;
    UINT64 row_sizes[4], total = 0;
    BYTE *data = NULL;
    HRESULT hr;

    subresources = desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE3D ? 1 : desc.DepthOrArraySize;
    context->device->GetCopyableFootprints(&desc, 0, subresources, 0, layouts, rows, row_sizes, &total);
    buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width = total;
    buffer.Height = 1;
    buffer.DepthOrArraySize = 1;
    buffer.MipLevels = 1;
    buffer.SampleDesc.Count = 1;
    buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = context->device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
            NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&readback));
    ok(hr == S_OK, "%s: readback buffer %#lx\n", name, hr);
    if (FAILED(hr))
        return;
    d3d12_test_transition(context->list, target->resource, target->state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    target->state = D3D12_RESOURCE_STATE_COPY_SOURCE;
    if (desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER)
    {
        context->list->CopyBufferRegion(readback, 0, target->resource, 0, desc.Width);
    }
    else
    {
        for (UINT i = 0; i < subresources; ++i)
        {
            D3D12_TEXTURE_COPY_LOCATION dst = {}, src = {};

            dst.pResource = readback;
            dst.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dst.PlacedFootprint = layouts[i];
            src.pResource = target->resource;
            src.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            src.SubresourceIndex = i;
            context->list->CopyTextureRegion(&dst, 0, 0, 0, &src, NULL);
        }
    }
    ok(d3d12_test_execute(context, context->list, D3D12_TEST_WAIT), "%s: copy did not complete\n", name);
    context->allocator->Reset();
    context->list->Reset(context->allocator, NULL);
    hr = readback->Map(0, NULL, reinterpret_cast<void **>(&data));
    ok(hr == S_OK, "%s: Map %#lx\n", name, hr);
    if (SUCCEEDED(hr))
    {
        for (UINT i = 0; i < subresources; ++i)
        {
            for (UINT z = 0; z < layouts[i].Footprint.Depth; ++z)
            {
                for (UINT y = 0; y < rows[i]; ++y)
                {
                    const DWORD *row = reinterpret_cast<const DWORD *>(data + layouts[i].Offset
                            + (z * rows[i] + y) * layouts[i].Footprint.RowPitch);

                    for (UINT x = 0; x < row_sizes[i] / sizeof(DWORD); ++x)
                    {
                        if (row[x] != value && !wrong++)
                            first_wrong = row[x];
                    }
                }
            }
        }
        ok(!wrong, "%s: %u elements differ from %#lx, first %#x\n", name, wrong, value, first_wrong);
        readback->Unmap(0, NULL);
    }
    readback->Release();
}

static void TestEveryDimension(void)
{
    struct d3d12_test_context context;
    ID3D12DescriptorHeap *cpu_heap, *gpu_heap;
    struct clear_target target;
    char name[64];

    if (!d3d12_test_init(&context))
        return;
    cpu_heap = CreateViewHeap(context.device, FALSE, 12);
    gpu_heap = CreateViewHeap(context.device, TRUE, 12);
    for (UINT kind = KIND_BUFFER; cpu_heap && gpu_heap && kind <= KIND_3D; ++kind)
    {
        for (UINT integer = 0; integer < 2; ++integer)
        {
            DWORD value = integer ? 0x1234u + kind : 0x3f000000u + (kind << 16);

            sprintf(name, "%s %s clear", KindName(kind), integer ? "uint" : "float");
            if (!CreateTarget(context.device, kind, integer, &target))
                continue;
            RecordClear(context.device, context.list, cpu_heap, gpu_heap, kind * 2 + integer, kind, &target, value);
            CheckContents(&context, &target, value, name);
            target.resource->Release();
        }
    }
    ok(context.device->GetDeviceRemovedReason() == S_OK, "every dimension: removed reason %#lx\n",
            context.device->GetDeviceRemovedReason());
    if (gpu_heap) gpu_heap->Release();
    if (cpu_heap) cpu_heap->Release();
    d3d12_test_destroy(&context);
}

static ID3D12Resource *CreatePredicate(ID3D12Device *device, UINT64 value)
{
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_UPLOAD };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *buffer = NULL;
    void *data;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = 256;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_GENERIC_READ, NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&buffer));
    ok(hr == S_OK, "predicate buffer: %#lx\n", hr);
    if (FAILED(hr))
        return NULL;
    hr = buffer->Map(0, NULL, &data);
    ok(hr == S_OK, "predicate Map: %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        memcpy(data, &value, sizeof(value));
        buffer->Unmap(0, NULL);
    }
    return buffer;
}

static void TestPredicatedClears(void)
{
    static const struct
    {
        UINT64 predicate;
        D3D12_PREDICATION_OP op;
        BOOL skipped;
    }
    tests[] =
    {
        { 0, D3D12_PREDICATION_OP_EQUAL_ZERO, TRUE },
        { 0, D3D12_PREDICATION_OP_NOT_EQUAL_ZERO, FALSE },
        { 5, D3D12_PREDICATION_OP_EQUAL_ZERO, FALSE },
        { 5, D3D12_PREDICATION_OP_NOT_EQUAL_ZERO, TRUE },
    };
    struct d3d12_test_context context;
    ID3D12DescriptorHeap *cpu_heap, *gpu_heap;
    struct clear_target target;
    ID3D12Resource *predicate;
    char name[64];

    if (!d3d12_test_init(&context))
        return;
    cpu_heap = CreateViewHeap(context.device, FALSE, 2);
    gpu_heap = CreateViewHeap(context.device, TRUE, 2);
    for (UINT i = 0; cpu_heap && gpu_heap && i < ARRAYSIZE(tests); ++i)
    {
        if (!(predicate = CreatePredicate(context.device, tests[i].predicate)))
            break;
        if (CreateTarget(context.device, KIND_2D, TRUE, &target))
        {
            RecordClear(context.device, context.list, cpu_heap, gpu_heap, 0, KIND_2D, &target, 0x11u);
            context.list->SetPredication(predicate, 0, tests[i].op);
            RecordClear(context.device, context.list, cpu_heap, gpu_heap, 1, KIND_2D, &target, 0x22u);
            context.list->SetPredication(NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
            sprintf(name, "predicate %u op %u", (UINT)tests[i].predicate, tests[i].op);
            CheckContents(&context, &target, tests[i].skipped ? 0x11u : 0x22u, name);
            target.resource->Release();
        }
        predicate->Release();
    }
    ok(context.device->GetDeviceRemovedReason() == S_OK, "predicated clears: removed reason %#lx\n",
            context.device->GetDeviceRemovedReason());
    if (gpu_heap) gpu_heap->Release();
    if (cpu_heap) cpu_heap->Release();
    d3d12_test_destroy(&context);
}

struct record_job
{
    ID3D12Device *device;
    ID3D12CommandAllocator *allocator;
    ID3D12GraphicsCommandList *list;
    ID3D12DescriptorHeap *cpu_heap;
    ID3D12DescriptorHeap *gpu_heap;
    struct clear_target target;
    HANDLE start;
    DWORD value;
};

static DWORD WINAPI RecordJob(void *argument)
{
    struct record_job *job = static_cast<struct record_job *>(argument);

    WaitForSingleObject(job->start, D3D12_TEST_WAIT);
    RecordClear(job->device, job->list, job->cpu_heap, job->gpu_heap, 0, KIND_2D, &job->target, job->value);
    return 0;
}

static void TestConcurrentFirstClears(void)
{
    struct d3d12_test_context context;
    struct record_job jobs[2] = {};
    HANDLE threads[2] = {}, start;
    BOOL ready = TRUE;
    HRESULT hr;

    if (!d3d12_test_init(&context))
        return;
    start = CreateEventA(NULL, TRUE, FALSE, NULL);
    for (UINT i = 0; i < ARRAYSIZE(jobs); ++i)
    {
        jobs[i].device = context.device;
        jobs[i].start = start;
        jobs[i].value = 0x100u + i;
        hr = context.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator),
                reinterpret_cast<void **>(&jobs[i].allocator));
        ok(hr == S_OK, "job %u allocator: %#lx\n", i, hr);
        if (SUCCEEDED(hr))
        {
            hr = context.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, jobs[i].allocator, NULL,
                    __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&jobs[i].list));
            ok(hr == S_OK, "job %u list: %#lx\n", i, hr);
        }
        jobs[i].cpu_heap = CreateViewHeap(context.device, FALSE, 1);
        jobs[i].gpu_heap = CreateViewHeap(context.device, TRUE, 1);
        if (!jobs[i].list || !jobs[i].cpu_heap || !jobs[i].gpu_heap || !CreateTarget(context.device, KIND_2D, TRUE,
                &jobs[i].target))
            ready = FALSE;
    }
    for (UINT i = 0; ready && i < ARRAYSIZE(jobs); ++i)
        threads[i] = CreateThread(NULL, 0, RecordJob, &jobs[i], 0, NULL);
    SetEvent(start);
    for (UINT i = 0; i < ARRAYSIZE(jobs); ++i)
    {
        if (!threads[i])
            continue;
        ok(WaitForSingleObject(threads[i], D3D12_TEST_WAIT) == WAIT_OBJECT_0, "job %u did not finish\n", i);
        CloseHandle(threads[i]);
    }
    for (UINT i = 0; ready && i < ARRAYSIZE(jobs); ++i)
    {
        char name[32];

        ok(d3d12_test_execute(&context, jobs[i].list, D3D12_TEST_WAIT), "job %u clear did not complete\n", i);
        sprintf(name, "concurrent clear %u", i);
        CheckContents(&context, &jobs[i].target, jobs[i].value, name);
    }
    for (UINT i = 0; i < ARRAYSIZE(jobs); ++i)
    {
        if (jobs[i].target.resource) jobs[i].target.resource->Release();
        if (jobs[i].gpu_heap) jobs[i].gpu_heap->Release();
        if (jobs[i].cpu_heap) jobs[i].cpu_heap->Release();
        if (jobs[i].list) jobs[i].list->Release();
        if (jobs[i].allocator) jobs[i].allocator->Release();
    }
    CloseHandle(start);
    ok(context.device->GetDeviceRemovedReason() == S_OK, "concurrent clears: removed reason %#lx\n",
            context.device->GetDeviceRemovedReason());
    d3d12_test_destroy(&context);
}

static void RunUavClear(void *)
{
    TestEveryDimension();
    TestPredicatedClears();
    TestConcurrentFirstClears();
}

START_TEST(uavclear)
{
    d3d12_test_bounded("uavclear", RunUavClear, NULL, D3D12_TEST_BUDGET);
}
