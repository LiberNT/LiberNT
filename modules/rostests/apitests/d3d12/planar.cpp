/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests for textures that keep luma and chroma in two planes
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

#define WIDTH 34u
#define HEIGHT 18u
#define LAYERS 2u
#define PARTS (2 * LAYERS)

static const char shader_source[] =
    "Texture2DArray<uint4> parts[4] : register(t0);\n"
    "RWByteAddressBuffer results : register(u0);\n"
    "[numthreads(1, 1, 1)] void cs()\n"
    "{\n"
    "    [unroll] for (uint i = 0; i < 4; ++i)\n"
    "    {\n"
    "        uint3 size;\n"
    "        results.Store4(i * 32, parts[i].Load(i < 2 ? int4(33, 17, 0, 0) : int4(16, 8, 0, 0)));\n"
    "        parts[i].GetDimensions(size.x, size.y, size.z);\n"
    "        results.Store4(i * 32 + 16, uint4(size, 0));\n"
    "    }\n"
    "}\n";

struct planar_case
{
    const char *name;
    DXGI_FORMAT format, luma, chroma, luma_target, chroma_target;
    UINT bytes;
};

static const struct planar_case cases[] =
{
    { "NV12", DXGI_FORMAT_NV12, DXGI_FORMAT_R8_UINT, DXGI_FORMAT_R8G8_UINT, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8G8_UNORM, 1 },
    { "P010", DXGI_FORMAT_P010, DXGI_FORMAT_R16_UINT, DXGI_FORMAT_R16G16_UINT, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16G16_UNORM, 2 },
    { "P016", DXGI_FORMAT_P016, DXGI_FORMAT_R16_UINT, DXGI_FORMAT_R16G16_UINT, DXGI_FORMAT_R16_UNORM, DXGI_FORMAT_R16G16_UNORM, 2 },
};

struct planar_test
{
    struct d3d12_test_context context;
    ID3D12RootSignature *root;
    ID3D12PipelineState *pipeline;
    ID3D12DescriptorHeap *visible, *hidden, *targets;
    ID3D12Resource *results, *readback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layouts[PARTS];
    UINT64 total;
};

/* The low bits stay clear, the ten bit format does not keep them */
static UINT Texel(const struct planar_case *test, UINT part, UINT x, UINT y, UINT channel)
{
    const UINT value = (part * 61 + y * 13 + x * 3 + channel * 101 + 7) & 0xff;

    return test->bytes == 1 ? value : value << 8;
}

static ID3D12Resource *CreateBuffer(struct planar_test *t, D3D12_HEAP_TYPE type, UINT64 size, D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap = { type };
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *buffer = NULL;
    HRESULT hr;

    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (type == D3D12_HEAP_TYPE_DEFAULT) desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
        __uuidof(ID3D12Resource), reinterpret_cast<void **>(&buffer));
    ok(hr == S_OK, "buffer in heap %u: %#lx\n", type, hr);
    return buffer;
}

static ID3D12DescriptorHeap *CreateHeap(struct planar_test *t, D3D12_DESCRIPTOR_HEAP_TYPE type, BOOL visible)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc = { type, 4, visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE
        : D3D12_DESCRIPTOR_HEAP_FLAG_NONE };
    ID3D12DescriptorHeap *heap = NULL;
    HRESULT hr = t->context.device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&heap));

    ok(hr == S_OK, "descriptor heap %u: %#lx\n", type, hr);
    return heap;
}

static BOOL Init(struct planar_test *t)
{
    D3D12_DESCRIPTOR_RANGE range = { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, PARTS };
    D3D12_ROOT_PARAMETER parameters[2] = {};
    D3D12_ROOT_SIGNATURE_DESC root = { RTL_NUMBER_OF(parameters), parameters };
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
    ID3DBlob *blob = NULL;
    HRESULT hr;

    if (!d3d12_test_init(&t->context)) return FALSE;
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable.NumDescriptorRanges = 1;
    parameters[0].DescriptorTable.pDescriptorRanges = &range;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    hr = D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    hr = t->context.device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
        __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&t->root));
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    blob->Release();
    if (FAILED(hr)) return FALSE;
    hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, NULL, NULL, "cs", "cs_5_0", 0, 0, &blob, NULL);
    ok(hr == S_OK, "shader: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    desc.pRootSignature = t->root;
    desc.CS.pShaderBytecode = blob->GetBufferPointer();
    desc.CS.BytecodeLength = blob->GetBufferSize();
    hr = t->context.device->CreateComputePipelineState(&desc, __uuidof(ID3D12PipelineState),
        reinterpret_cast<void **>(&t->pipeline));
    ok(hr == S_OK, "pipeline: %#lx\n", hr);
    blob->Release();
    t->visible = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, TRUE);
    t->hidden = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, FALSE);
    t->targets = CreateHeap(t, D3D12_DESCRIPTOR_HEAP_TYPE_RTV, FALSE);
    t->results = CreateBuffer(t, D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    t->readback = CreateBuffer(t, D3D12_HEAP_TYPE_READBACK, 65536, D3D12_RESOURCE_STATE_COPY_DEST);
    return t->pipeline && t->visible && t->hidden && t->targets && t->results && t->readback;
}

static D3D12_CPU_DESCRIPTOR_HANDLE CpuHandle(struct planar_test *t, ID3D12DescriptorHeap *heap, UINT index)
{
    D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();

    handle.ptr += index * t->context.device->GetDescriptorHandleIncrementSize(heap->GetDesc().Type);
    return handle;
}

static D3D12_GPU_DESCRIPTOR_HANDLE GpuHandle(struct planar_test *t, UINT index)
{
    D3D12_GPU_DESCRIPTOR_HANDLE handle = t->visible->GetGPUDescriptorHandleForHeapStart();

    handle.ptr += index * t->context.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return handle;
}

static void CopyParts(struct planar_test *t, ID3D12Resource *texture, ID3D12Resource *buffer, BOOL upload)
{
    for (UINT part = 0; part < PARTS; ++part)
    {
        D3D12_TEXTURE_COPY_LOCATION image = {}, linear = {};

        image.pResource = texture;
        image.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        image.SubresourceIndex = part;
        linear.pResource = buffer;
        linear.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        linear.PlacedFootprint = t->layouts[part];
        t->context.list->CopyTextureRegion(upload ? &image : &linear, 0, 0, 0, upload ? &linear : &image, NULL);
    }
}

static BOOL Execute(struct planar_test *t, const char *name)
{
    const BOOL done = d3d12_test_execute(&t->context, t->context.list, D3D12_TEST_WAIT);
    HRESULT hr;

    ok(done, "%s: the list did not complete\n", name);
    if (!done) return FALSE;
    ok((hr = t->context.allocator->Reset()) == S_OK, "%s: allocator Reset %#lx\n", name, hr);
    ok((hr = t->context.list->Reset(t->context.allocator, NULL)) == S_OK, "%s: list Reset %#lx\n", name, hr);
    return SUCCEEDED(hr);
}

/* The cleared rectangle of one part holds the clear value, everything else the uploaded texels */
static void CheckParts(struct planar_test *t, const struct planar_case *test, const char *step, UINT cleared, const D3D12_RECT *rect,
    const UINT *values)
{
    const BYTE *data = NULL;
    HRESULT hr = t->readback->Map(0, NULL, reinterpret_cast<void **>(const_cast<BYTE **>(&data)));

    ok(hr == S_OK, "%s %s: Map %#lx\n", test->name, step, hr);
    for (UINT part = 0; SUCCEEDED(hr) && part < PARTS; ++part)
    {
        const D3D12_SUBRESOURCE_FOOTPRINT *layout = &t->layouts[part].Footprint;
        const UINT channels = part < LAYERS ? 1 : 2;
        UINT wrong = 0;

        for (UINT y = 0; y < layout->Height; ++y)
            for (UINT x = 0; x < layout->Width * channels; ++x)
            {
                const BYTE *at = data + t->layouts[part].Offset + y * layout->RowPitch + x * test->bytes;
                const LONG column = x / channels, row = y;
                const BOOL inside = part == cleared && column >= rect->left && column < rect->right && row >= rect->top && row < rect->bottom;
                const UINT expected = inside ? values[x % channels] : Texel(test, part, x / channels, y, x % channels);
                const UINT got = test->bytes == 1 ? at[0] : at[0] | at[1] << 8;

                if (got != expected && !wrong++)
                    trace("%s %s: part %u, %u,%u channel %u is %#x, expected %#x\n", test->name, step, part, x / channels, y,
                        x % channels, got, expected);
            }
        ok(!wrong, "%s %s: %u texels of part %u are wrong\n", test->name, step, wrong, part);
    }
    if (SUCCEEDED(hr)) t->readback->Unmap(0, NULL);
}

static void TestReads(struct planar_test *t, const struct planar_case *test, ID3D12Resource *texture)
{
    const UINT size[4] = { WIDTH, HEIGHT, 1, 0 };
    ID3D12GraphicsCommandList *list = t->context.list;
    const UINT *data = NULL;
    HRESULT hr;

    /* Software and hardware adapters of Windows 11 read the wrong texels when one view spans several layers */
    for (UINT part = 0; part < PARTS; ++part)
    {
        const UINT plane = part / LAYERS;
        D3D12_SHADER_RESOURCE_VIEW_DESC desc = {};

        desc.Format = plane ? test->chroma : test->luma;
        desc.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
        desc.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        desc.Texture2DArray.MipLevels = 1;
        desc.Texture2DArray.FirstArraySlice = part % LAYERS;
        desc.Texture2DArray.ArraySize = 1;
        desc.Texture2DArray.PlaneSlice = plane;
        t->context.device->CreateShaderResourceView(texture, &desc, CpuHandle(t, t->visible, part));
    }
    d3d12_test_transition(list, texture, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    list->SetDescriptorHeaps(1, &t->visible);
    list->SetComputeRootSignature(t->root);
    list->SetPipelineState(t->pipeline);
    list->SetComputeRootDescriptorTable(0, GpuHandle(t, 0));
    list->SetComputeRootUnorderedAccessView(1, t->results->GetGPUVirtualAddress());
    list->Dispatch(1, 1, 1);
    d3d12_test_transition(list, t->results, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(t->readback, 0, t->results, 0, 128);
    d3d12_test_transition(list, t->results, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    d3d12_test_transition(list, texture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!Execute(t, test->name)) return;
    hr = t->readback->Map(0, NULL, reinterpret_cast<void **>(const_cast<UINT **>(&data)));
    ok(hr == S_OK, "%s reads: Map %#lx\n", test->name, hr);
    for (UINT part = 0; SUCCEEDED(hr) && part < PARTS; ++part)
    {
        const UINT plane = part / LAYERS, *got = data + 8 * part;
        const UINT x = plane ? 16 : 33, y = plane ? 8 : 17;
        const UINT expected[4] = { Texel(test, part, x, y, 0), plane ? Texel(test, part, x, y, 1) : 0, 0, 1 };

        ok(!memcmp(got, expected, sizeof(expected)), "%s part %u: read %#x %#x %#x %#x, expected %#x %#x %#x %#x\n",
            test->name, part, got[0], got[1], got[2], got[3], expected[0], expected[1], expected[2], expected[3]);
        /* Windows 11 adapters disagree about the size of a chroma view */
        ok(plane || !memcmp(got + 4, size, sizeof(size)), "%s part %u: size %ux%u with %u layers\n", test->name, part,
            got[4], got[5], got[6]);
    }
    if (SUCCEEDED(hr)) t->readback->Unmap(0, NULL);
}

static void TestWrites(struct planar_test *t, const struct planar_case *test, ID3D12Resource *texture, ID3D12Resource *upload, BOOL target)
{
    static const D3D12_RECT rect = { 3, 2, 14, 7 };
    const D3D12_RESOURCE_STATES state = target ? D3D12_RESOURCE_STATE_RENDER_TARGET : D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    const UINT whole = test->bytes == 1 ? 0xff : 0xffff;
    ID3D12GraphicsCommandList *list = t->context.list;

    for (UINT part = 0; part < PARTS; ++part)
    {
        const UINT plane = part / LAYERS, layer = part % LAYERS;
        const FLOAT color[4] = { 1, 0, 0, 0 };
        const UINT integers[4] = { 0x40, 0x80 }, floats[2] = { whole, 0 };

        CopyParts(t, texture, upload, TRUE);
        d3d12_test_transition(list, texture, D3D12_RESOURCE_STATE_COPY_DEST, state);
        if (target)
        {
            D3D12_RENDER_TARGET_VIEW_DESC desc = {};

            desc.Format = plane ? test->chroma_target : test->luma_target;
            desc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray.FirstArraySlice = layer;
            desc.Texture2DArray.ArraySize = 1;
            desc.Texture2DArray.PlaneSlice = plane;
            t->context.device->CreateRenderTargetView(texture, &desc, CpuHandle(t, t->targets, 0));
            list->ClearRenderTargetView(CpuHandle(t, t->targets, 0), color, 1, &rect);
        }
        else
        {
            D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {};

            desc.Format = plane ? test->chroma : test->luma;
            desc.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY;
            desc.Texture2DArray.FirstArraySlice = layer;
            desc.Texture2DArray.ArraySize = 1;
            desc.Texture2DArray.PlaneSlice = plane;
            t->context.device->CreateUnorderedAccessView(texture, NULL, &desc, CpuHandle(t, t->visible, 0));
            t->context.device->CreateUnorderedAccessView(texture, NULL, &desc, CpuHandle(t, t->hidden, 0));
            list->SetDescriptorHeaps(1, &t->visible);
            list->ClearUnorderedAccessViewUint(GpuHandle(t, 0), CpuHandle(t, t->hidden, 0), texture, integers, 1, &rect);
        }
        d3d12_test_transition(list, texture, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
        CopyParts(t, texture, t->readback, FALSE);
        d3d12_test_transition(list, texture, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        if (!Execute(t, test->name)) return;
        CheckParts(t, test, target ? "target" : "unordered access", part, &rect, target ? floats : integers);
    }
}

static ID3D12Resource *CreateUpload(struct planar_test *t, const struct planar_case *test)
{
    ID3D12Resource *upload = CreateBuffer(t, D3D12_HEAP_TYPE_UPLOAD, t->total, D3D12_RESOURCE_STATE_GENERIC_READ);
    BYTE *data = NULL;
    HRESULT hr;

    if (!upload) return NULL;
    hr = upload->Map(0, NULL, reinterpret_cast<void **>(&data));
    ok(hr == S_OK, "%s: upload Map %#lx\n", test->name, hr);
    for (UINT part = 0; SUCCEEDED(hr) && part < PARTS; ++part)
    {
        const D3D12_SUBRESOURCE_FOOTPRINT *layout = &t->layouts[part].Footprint;
        const UINT channels = part < LAYERS ? 1 : 2;

        for (UINT y = 0; y < layout->Height; ++y)
            for (UINT x = 0; x < layout->Width * channels; ++x)
            {
                const UINT value = Texel(test, part, x / channels, y, x % channels);

                memcpy(data + t->layouts[part].Offset + y * layout->RowPitch + x * test->bytes, &value, test->bytes);
            }
    }
    if (SUCCEEDED(hr)) upload->Unmap(0, NULL);
    return upload;
}

static void TestFormat(struct planar_test *t, const struct planar_case *test)
{
    D3D12_FEATURE_DATA_FORMAT_SUPPORT support = { test->format };
    D3D12_HEAP_PROPERTIES heap = { D3D12_HEAP_TYPE_DEFAULT };
    ID3D12Resource *textures[2] = {}, *upload = NULL;
    D3D12_RESOURCE_ALLOCATION_INFO info;
    D3D12_RESOURCE_DESC desc = {};
    BOOL target, access;
    HRESULT hr;

    hr = t->context.device->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support));
    if (FAILED(hr) || !(support.Support1 & D3D12_FORMAT_SUPPORT1_TEXTURE2D))
    {
        skip("%s textures are not supported\n", test->name);
        return;
    }
    target = !!(support.Support1 & D3D12_FORMAT_SUPPORT1_RENDER_TARGET);
    access = !!(support.Support1 & D3D12_FORMAT_SUPPORT1_TYPED_UNORDERED_ACCESS_VIEW);
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = WIDTH;
    desc.Height = HEIGHT;
    desc.DepthOrArraySize = LAYERS;
    desc.MipLevels = 1;
    desc.Format = test->format;
    desc.SampleDesc.Count = 1;
    if (target) desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    if (access) desc.Flags |= D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    info = t->context.device->GetResourceAllocationInfo(0, 1, &desc);
    ok(info.SizeInBytes != ~0ull && info.SizeInBytes >= WIDTH * HEIGHT * LAYERS * test->bytes * 3 / 2
        && !(info.SizeInBytes % D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT)
        && info.Alignment == D3D12_DEFAULT_RESOURCE_PLACEMENT_ALIGNMENT, "%s: %#I64x bytes aligned to %#I64x\n", test->name,
        info.SizeInBytes, info.Alignment);
    t->context.device->GetCopyableFootprints(&desc, 0, PARTS, 0, t->layouts, NULL, NULL, &t->total);
    for (UINT i = 0; i < RTL_NUMBER_OF(textures); ++i)
    {
        hr = t->context.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&textures[i]));
        ok(hr == S_OK, "%s: CreateCommittedResource %#lx\n", test->name, hr);
    }
    upload = CreateUpload(t, test);
    if (textures[0] && textures[1] && upload)
    {
        static const D3D12_RECT none = {};

        CopyParts(t, textures[0], upload, TRUE);
        d3d12_test_transition(t->context.list, textures[0], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
        t->context.list->CopyResource(textures[1], textures[0]);
        d3d12_test_transition(t->context.list, textures[0], D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
        d3d12_test_transition(t->context.list, textures[1], D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_COPY_SOURCE);
        CopyParts(t, textures[1], t->readback, FALSE);
        if (Execute(t, test->name))
        {
            CheckParts(t, test, "copy", PARTS, &none, NULL);
            TestReads(t, test, textures[0]);
            if (target) TestWrites(t, test, textures[0], upload, TRUE);
            else skip("%s is not a render target\n", test->name);
            if (access) TestWrites(t, test, textures[0], upload, FALSE);
            else skip("%s has no unordered access\n", test->name);
        }
    }
    if (upload) upload->Release();
    for (UINT i = 0; i < RTL_NUMBER_OF(textures); ++i)
        if (textures[i]) textures[i]->Release();
}

static void RunPlanar(void *)
{
    struct planar_test t = {};

    if (Init(&t))
    {
        for (UINT i = 0; i < RTL_NUMBER_OF(cases); ++i)
            if (SUCCEEDED(t.context.device->GetDeviceRemovedReason())) TestFormat(&t, &cases[i]);
        ok(t.context.device->GetDeviceRemovedReason() == S_OK, "the device was removed\n");
    }
    if (t.readback) t.readback->Release();
    if (t.results) t.results->Release();
    if (t.targets) t.targets->Release();
    if (t.hidden) t.hidden->Release();
    if (t.visible) t.visible->Release();
    if (t.pipeline) t.pipeline->Release();
    if (t.root) t.root->Release();
    if (t.context.device) d3d12_test_destroy(&t.context);
}

START_TEST(planar)
{
    d3d12_test_bounded("planar textures", RunPlanar, NULL, D3D12_TEST_BUDGET);
}
