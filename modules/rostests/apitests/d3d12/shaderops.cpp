/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Results of shader operations that the runtime converts between bytecode formats
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include "shader_ops.h"

#define OPS_BUFFER_SIZE 1024u
#define OPS_ARRAY_SIZE 3u

struct ops_context
{
    struct d3d12_test_context base;
    ID3D12RootSignature *root_signature;
    ID3D12DescriptorHeap *heap;
    ID3D12Resource *input;
    ID3D12Resource *output;
    ID3D12Resource *readback;
};

static ID3D12Resource *CreateOpsBuffer(ID3D12Device *device, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags,
        D3D12_RESOURCE_STATES state)
{
    D3D12_HEAP_PROPERTIES heap = {};
    D3D12_RESOURCE_DESC desc = {};
    ID3D12Resource *resource = NULL;
    HRESULT hr;

    heap.Type = type;
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = OPS_BUFFER_SIZE;
    desc.Height = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags = flags;
    hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, NULL,
            __uuidof(ID3D12Resource), reinterpret_cast<void **>(&resource));
    ok(hr == S_OK, "buffer of heap type %u: %#lx\n", type, hr);
    return resource;
}

static ID3D12RootSignature *CreateOpsRootSignature(ID3D12Device *device)
{
    static const D3D12_DESCRIPTOR_RANGE ranges[] =
    {
        { D3D12_DESCRIPTOR_RANGE_TYPE_CBV, OPS_ARRAY_SIZE, 1, 0, 0 },
        { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, OPS_ARRAY_SIZE, 1, 0, OPS_ARRAY_SIZE },
        { D3D12_DESCRIPTOR_RANGE_TYPE_UAV, OPS_ARRAY_SIZE, 1, 0, 2 * OPS_ARRAY_SIZE },
    };
    D3D12_ROOT_PARAMETER parameters[4] = {};
    D3D12_ROOT_SIGNATURE_DESC desc = {};
    ID3D12RootSignature *root_signature = NULL;
    ID3DBlob *blob = NULL;
    HRESULT hr;

    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[2].Constants.Num32BitValues = 1;
    parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[3].DescriptorTable.NumDescriptorRanges = ARRAYSIZE(ranges);
    parameters[3].DescriptorTable.pDescriptorRanges = ranges;
    desc.NumParameters = ARRAYSIZE(parameters);
    desc.pParameters = parameters;
    hr = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &blob, NULL);
    ok(hr == S_OK, "D3D12SerializeRootSignature: %#lx\n", hr);
    if (FAILED(hr)) return NULL;
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(),
            __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&root_signature));
    ok(hr == S_OK, "CreateRootSignature: %#lx\n", hr);
    blob->Release();
    return root_signature;
}

static void DestroyOps(struct ops_context *ops)
{
    ok(ops->base.device->GetDeviceRemovedReason() == S_OK, "device removed reason %#lx\n",
            ops->base.device->GetDeviceRemovedReason());
    if (ops->readback) ops->readback->Release();
    if (ops->output) ops->output->Release();
    if (ops->input) ops->input->Release();
    if (ops->heap) ops->heap->Release();
    if (ops->root_signature) ops->root_signature->Release();
    d3d12_test_destroy(&ops->base);
}

static BOOL InitOps(struct ops_context *ops)
{
    D3D12_DESCRIPTOR_HEAP_DESC desc = {};
    ID3D12Device *device;

    ZeroMemory(ops, sizeof(*ops));
    if (!d3d12_test_init(&ops->base)) return FALSE;
    device = ops->base.device;
    desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    desc.NumDescriptors = 3 * OPS_ARRAY_SIZE;
    desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    device->CreateDescriptorHeap(&desc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&ops->heap));
    ops->root_signature = CreateOpsRootSignature(device);
    ops->input = CreateOpsBuffer(device, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE,
            D3D12_RESOURCE_STATE_GENERIC_READ);
    ops->output = CreateOpsBuffer(device, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
            D3D12_RESOURCE_STATE_COPY_DEST);
    ops->readback = CreateOpsBuffer(device, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE,
            D3D12_RESOURCE_STATE_COPY_DEST);
    if (ops->heap && ops->root_signature && ops->input && ops->output && ops->readback) return TRUE;
    ok(FALSE, "test objects could not be created\n");
    DestroyOps(ops);
    return FALSE;
}

static BOOL WriteInput(struct ops_context *ops, const void *data, SIZE_T size)
{
    void *map = NULL;
    HRESULT hr;

    hr = ops->input->Map(0, NULL, &map);
    ok(hr == S_OK, "Map input: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    ZeroMemory(map, OPS_BUFFER_SIZE);
    CopyMemory(map, data, size);
    ops->input->Unmap(0, NULL);
    return TRUE;
}

static void DispatchOps(const char *name, const DWORD *code, SIZE_T code_size, const void *input, SIZE_T input_size,
        UINT dispatches, const DWORD *expected, UINT expected_count, const DWORD *accepted = NULL)
{
    D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {};
    ID3D12GraphicsCommandList *list;
    ID3D12PipelineState *pipeline = NULL;
    D3D12_RANGE range = { 0, OPS_BUFFER_SIZE };
    struct ops_context ops;
    DWORD *data = NULL;
    UINT increment;
    HRESULT hr;

    if (!InitOps(&ops)) return;
    list = ops.base.list;
    desc.pRootSignature = ops.root_signature;
    desc.CS.pShaderBytecode = code;
    desc.CS.BytecodeLength = code_size;
    hr = ops.base.device->CreateComputePipelineState(&desc, __uuidof(ID3D12PipelineState),
            reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s: CreateComputePipelineState: %#lx\n", name, hr);
    if (FAILED(hr) || !WriteInput(&ops, input, input_size))
    {
        if (pipeline) pipeline->Release();
        DestroyOps(&ops);
        return;
    }

    increment = ops.base.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    for (UINT i = 0; i < OPS_ARRAY_SIZE; ++i)
    {
        D3D12_CPU_DESCRIPTOR_HANDLE start = ops.heap->GetCPUDescriptorHandleForHeapStart(), handle;
        D3D12_UNORDERED_ACCESS_VIEW_DESC uav = {};
        D3D12_SHADER_RESOURCE_VIEW_DESC srv = {};
        D3D12_CONSTANT_BUFFER_VIEW_DESC cbv;

        cbv.BufferLocation = ops.input->GetGPUVirtualAddress() + i * 256;
        cbv.SizeInBytes = 256;
        handle.ptr = start.ptr + i * increment;
        ops.base.device->CreateConstantBufferView(&cbv, handle);
        srv.Format = DXGI_FORMAT_R32_UINT;
        srv.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Buffer.FirstElement = i * 64 + 4;
        srv.Buffer.NumElements = 4;
        handle.ptr = start.ptr + (OPS_ARRAY_SIZE + i) * increment;
        ops.base.device->CreateShaderResourceView(ops.input, &srv, handle);
        uav.Format = DXGI_FORMAT_R32_UINT;
        uav.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
        uav.Buffer.FirstElement = i;
        uav.Buffer.NumElements = 1;
        handle.ptr = start.ptr + (2 * OPS_ARRAY_SIZE + i) * increment;
        ops.base.device->CreateUnorderedAccessView(ops.output, NULL, &uav, handle);
    }

    list->CopyBufferRegion(ops.output, 0, ops.input, OPS_BUFFER_SIZE - 256, 256);
    d3d12_test_transition(list, ops.output, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->SetDescriptorHeaps(1, &ops.heap);
    list->SetComputeRootSignature(ops.root_signature);
    list->SetPipelineState(pipeline);
    list->SetComputeRootShaderResourceView(0, ops.input->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(1, ops.output->GetGPUVirtualAddress());
    list->SetComputeRootDescriptorTable(3, ops.heap->GetGPUDescriptorHandleForHeapStart());
    for (UINT i = 0; i < dispatches; ++i)
    {
        list->SetComputeRoot32BitConstant(2, i, 0);
        list->Dispatch(1, 1, 1);
    }
    d3d12_test_transition(list, ops.output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(ops.readback, 0, ops.output, 0, OPS_BUFFER_SIZE);
    if (d3d12_test_execute(&ops.base, list, D3D12_TEST_WAIT))
    {
        hr = ops.readback->Map(0, &range, reinterpret_cast<void **>(&data));
        ok(hr == S_OK, "%s: Map readback: %#lx\n", name, hr);
        if (SUCCEEDED(hr))
        {
            for (UINT i = 0; i < expected_count; ++i)
                ok(data[i] == expected[i] || (accepted && data[i] == accepted[i]), "%s: value %u: got %#lx, expected %#lx\n", name, i, data[i], expected[i]);
            ops.readback->Unmap(0, NULL);
        }
    }
    else
    {
        ok(FALSE, "%s: the dispatch did not complete\n", name);
    }
    pipeline->Release();
    DestroyOps(&ops);
}

static void RunWide(void *)
{
    static const DWORD inputs[][4] =
    {
        { 0xfffffffe, 0x80000005, 0x00000007, 0x00000000 },
        { 0x00000007, 0x00000000, 0xfffffffe, 0x80000005 },
        { 0xffffffff, 0x12345678, 0xffffffff, 0x9abcdef0 },
    };
    static const struct
    {
        const char *name;
        const DWORD *code;
        SIZE_T size;
    }
    shaders[] =
    {
        { "udiv", wide_udiv_code, sizeof(wide_udiv_code) },
        { "imul", wide_imul_code, sizeof(wide_imul_code) },
        { "umul", wide_umul_code, sizeof(wide_umul_code) },
        { "uaddc", wide_uaddc_code, sizeof(wide_uaddc_code) },
        { "usubb", wide_usubb_code, sizeof(wide_usubb_code) },
    };

    for (UINT i = 0; i < ARRAYSIZE(shaders); ++i)
    {
        for (UINT j = 0; j < ARRAYSIZE(inputs); ++j)
        {
            DWORD expected[4];

            for (UINT k = 0; k < 2; ++k)
            {
                DWORD a = inputs[j][k], b = inputs[j][k + 2];
                UINT64 wide;

                switch (i)
                {
                    case 0:
                        expected[k] = b ? a / b : ~0u;
                        expected[k + 2] = b ? a % b : ~0u;
                        break;
                    case 1:
                    case 2:
                        wide = i == 1 ? static_cast<UINT64>(static_cast<INT64>(static_cast<INT>(a)) * static_cast<INT>(b))
                                : static_cast<UINT64>(a) * b;
                        expected[k] = static_cast<DWORD>(wide >> 32);
                        expected[k + 2] = static_cast<DWORD>(wide);
                        break;
                    case 3:
                        expected[k] = a + b;
                        expected[k + 2] = a + b < a;
                        break;
                    default:
                        expected[k] = a - b;
                        expected[k + 2] = a < b;
                        break;
                }
            }
            DispatchOps(shaders[i].name, shaders[i].code, shaders[i].size, inputs[j], sizeof(inputs[j]), 1,
                    expected, ARRAYSIZE(expected));
        }
    }
}

static void RunInteger(void *)
{
    static const DWORD input[6] = { 0x12345678, 0xabcdef9a, 0x40008001, 0x00000100, 0x10ff7f03, 0x0a0b0c0d };
    BYTE source[8], reference[4];
    DWORD expected[8] = {};
    DWORD sums[4] = { input[3], 1, 2, 0xffffffff };

    CopyMemory(source, &input[4], sizeof(source));
    CopyMemory(reference, &input[2], sizeof(reference));
    expected[0] = 0x129a5678;
    for (UINT i = 0; i < 4; ++i)
    {
        for (UINT j = 0; j < 4; ++j)
            if (reference[j])
                sums[i] += reference[j] > source[i + j] ? reference[j] - source[i + j] : source[i + j] - reference[j];
        expected[4 + i] = sums[i];
    }
    DispatchOps("integer", integer_code, sizeof(integer_code), input, sizeof(input), 1, expected, ARRAYSIZE(expected));
}

static void RunShared(void *)
{
    DWORD expected[32], unused = 0;

    for (UINT i = 0; i < 8; ++i)
    {
        expected[i] = 100 + i;
        expected[8 + i] = i == 3 ? 5000 : 1000 + i;
        expected[16 + i] = 200 + i;
        expected[24 + i] = (7 - i) * 3 + (((7 - i) * 5) << 16);
    }
    DispatchOps("shared", shared_code, sizeof(shared_code), &unused, sizeof(unused), 1, expected, ARRAYSIZE(expected));
}

static void RunDoubles(void *)
{
    static const double input[2] = { 3000000000.0, -12345.9 };
    D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
    ID3D12Device *device = d3d12_test_create_device();
    float single = 3000000000.0f;
    DWORD expected[3];

    if (!device)
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
    device->Release();
    if (!options.DoublePrecisionFloatShaderOps)
    {
        skip("double precision is not supported\n");
        return;
    }
    CopyMemory(&expected[0], &single, sizeof(single));
    expected[1] = static_cast<DWORD>(-12345);
    expected[2] = 3000000000u;
    DispatchOps("doubles", doubles_code, sizeof(doubles_code), input, sizeof(input), 1, expected, ARRAYSIZE(expected));
}

static void RunSharedDoubles(void *)
{
    D3D12_FEATURE_DATA_SHADER_MODEL model = { D3D_SHADER_MODEL_6_0 };
    D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
    ID3D12Device *device = d3d12_test_create_device();
    double input[9], values[16];
    DWORD expected[32];
    HRESULT hr;

    if (!device)
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
    hr = device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model));
    device->Release();
    if (!options.DoublePrecisionFloatShaderOps || FAILED(hr) || model.HighestShaderModel < D3D_SHADER_MODEL_6_0)
    {
        skip("double precision in shader model 6.0 is not supported\n");
        return;
    }
    for (UINT i = 0; i < ARRAYSIZE(input); ++i) input[i] = (i + 1) * 1234567.0 + i / 1024.0;
    input[2] = 4.9406564584124654e-324;
    for (UINT i = 0; i < 8; ++i)
    {
        const UINT local = (i * 3 + 1) & 3;

        values[i * 2] = input[7 - i] + input[7 - i];
        values[i * 2 + 1] = local == (i & 3) ? input[8] : input[(i + local) & 7];
    }
    C_ASSERT(sizeof(expected) == sizeof(values));
    CopyMemory(expected, values, sizeof(expected));
    DispatchOps("shared doubles", shared_doubles_code, sizeof(shared_doubles_code), input, sizeof(input), 1, expected,
            ARRAYSIZE(expected));
}

static void RunDoubleMath(void *)
{
    static const struct
    {
        double a, b, c;
        INT whole;
        UINT count;
        float single;
        UINT pick;
        DWORD tiny, small_normal;
    }
    inputs[] =
    {
        { 1234567.5, -98765.25, 0.125, -7, 5, 0.1f, 1, 0x00400000, 0x00800000 },
        { 1.0 + 1.0 / (1 << 30), 1.0 + 1.0 / (1 << 30), -1.0, 0x7fffffff, 0xfffffffb, -2.5f, 0, 0x00400000, 0x00800000 },
        { 4.9406564584124654e-324, -3.0, 4.0, 0, 7, 1.0e30f, 1, 0x00400000, 0x00800000 },
        { 1.0e300, -2.0e9, 3.0, -0x7fffffff, 0x80000002, 0.0f, 0, 0x00400000, 0x00800000 },
    };
    static const DWORD singles[ARRAYSIZE(inputs)] = { 0x4996b43c, 0x3f800000, 0x00000000, 0x7f800000 };
    static const struct
    {
        const char *name;
        const DWORD *code;
        SIZE_T size;
        D3D_SHADER_MODEL model;
    }
    shaders[] =
    {
        { "double math 5.0", double_math_50_code, sizeof(double_math_50_code), D3D_SHADER_MODEL_5_1 },
        { "double math 6.0", double_math_60_code, sizeof(double_math_60_code), D3D_SHADER_MODEL_6_0 },
    };
    D3D12_FEATURE_DATA_SHADER_MODEL model = { D3D_SHADER_MODEL_6_0 };
    D3D12_FEATURE_DATA_D3D12_OPTIONS options = {};
    ID3D12Device *device = d3d12_test_create_device();

    if (!device)
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model))))
        model.HighestShaderModel = D3D_SHADER_MODEL_5_1;
    device->Release();
    if (!options.DoublePrecisionFloatShaderOps)
    {
        skip("double precision is not supported\n");
        return;
    }
    for (UINT i = 0; i < ARRAYSIZE(shaders); ++i)
    {
        if (shaders[i].model > model.HighestShaderModel)
        {
            skip("%s is not supported\n", shaders[i].name);
            continue;
        }
        for (UINT j = 0; j < ARRAYSIZE(inputs); ++j)
        {
            const double a = inputs[j].a, b = inputs[j].b, c = inputs[j].c;
            const double local[3] = { a, b, c };
            const UINT pick = inputs[j].pick, next = (pick + 1) % 3;
            double values[21] = {};
            DWORD expected[56] = {}, accepted[56];

            values[0] = a + b;
            values[1] = a - b;
            values[2] = a * b;
            values[3] = a / c;
            values[4] = 1.0 / c;
            values[5] = j == 1 ? 2.0 / (1 << 30) + 1.0 / (1 << 30) / (1 << 30) : a * b + c;
            values[6] = min(a, b);
            values[7] = max(a, b);
            values[8] = b < 0.0 ? -b : b;
            values[9] = -a;
            values[10] = inputs[j].whole;
            values[11] = inputs[j].count;
            values[12] = inputs[j].single;
            values[13] = pick ? a : b;
            values[14] = 0.1;
            values[15] = local[next];
            values[16] = local[pick] + 1.0;
            values[17] = b * c;
            values[18] = a * c;
            values[19] = b + a;
            for (UINT k = 0; k < (inputs[j].count & 7); ++k) values[20] += a;
            CopyMemory(expected, values, sizeof(values));
            expected[42] = a < b;
            expected[43] = a >= b;
            expected[44] = TRUE;
            expected[45] = a != b;
            expected[46] = singles[j];
            expected[47] = static_cast<DWORD>(static_cast<INT>(b));
            expected[48] = static_cast<DWORD>(values[8]);
            expected[49] = b < 0.0;
            expected[53] = inputs[j].small_normal;
            CopyMemory(accepted, expected, sizeof(accepted));
            accepted[55] = 0x38000000;
            DispatchOps(shaders[i].name, shaders[i].code, shaders[i].size, &inputs[j], sizeof(inputs[j]), 1, expected,
                    ARRAYSIZE(expected), accepted);
        }
    }
}

static void RunArrays(void *)
{
    DWORD input[OPS_ARRAY_SIZE * 64] = {}, expected[OPS_ARRAY_SIZE];

    for (UINT i = 0; i < OPS_ARRAY_SIZE; ++i)
    {
        input[i * 64 + 1] = 0x1000 * (i + 1);
        input[i * 64 + 5] = 0x10 * (i + 1);
        expected[i] = 0x1010 * (i + 1);
    }
    DispatchOps("arrays", arrays_code, sizeof(arrays_code), input, sizeof(input), OPS_ARRAY_SIZE, expected,
            ARRAYSIZE(expected));
}

static void DrawOps(const char *name, const D3D12_GRAPHICS_PIPELINE_STATE_DESC *shaders, D3D_PRIMITIVE_TOPOLOGY topology,
        UINT vertices, const DWORD *expected)
{
    static const UINT points[3] = { 1, 4, 30 };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = *shaders;
    ID3D12PipelineState *pipeline = NULL;
    struct d3d12_test_context context;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv;
    ID3D12Resource *target;
    DWORD texel;
    HRESULT hr;

    if (!d3d12_test_init(&context)) return;
    desc.pRootSignature = context.root_signature;
    desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = ~0u;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.NumRenderTargets = 1;
    desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    hr = context.device->CreateGraphicsPipelineState(&desc, __uuidof(ID3D12PipelineState),
            reinterpret_cast<void **>(&pipeline));
    ok(hr == S_OK, "%s: CreateGraphicsPipelineState: %#lx\n", name, hr);
    target = d3d12_test_create_target(context.device, DXGI_FORMAT_R8G8B8A8_UNORM);
    if (pipeline && target)
    {
        static const FLOAT black[4] = {};

        rtv = d3d12_test_rtv(&context, 0);
        context.device->CreateRenderTargetView(target, NULL, rtv);
        d3d12_test_bind_target(&context, context.list, 1, &rtv);
        context.list->ClearRenderTargetView(rtv, black, 0, NULL);
        context.list->SetPipelineState(pipeline);
        context.list->IASetPrimitiveTopology(topology);
        context.list->DrawInstanced(vertices, 1, 0, 0);
        ok(d3d12_test_execute(&context, context.list, D3D12_TEST_WAIT), "%s: the draw did not complete\n", name);
        for (UINT i = 0; i < ARRAYSIZE(points); ++i)
        {
            if (!expected[i]) continue;
            texel = 0;
            ok(d3d12_test_read_texel(&context, target, D3D12_RESOURCE_STATE_RENDER_TARGET, points[i], points[i], &texel),
                    "%s: readback at %u failed\n", name, points[i]);
            ok(texel == expected[i], "%s: pixel %u: got %08lx, expected %08lx\n", name, points[i], texel, expected[i]);
        }
    }
    ok(context.device->GetDeviceRemovedReason() == S_OK, "%s: device removed reason %#lx\n", name,
            context.device->GetDeviceRemovedReason());
    if (target) target->Release();
    if (pipeline) pipeline->Release();
    d3d12_test_destroy(&context);
}

static void RunTessellation(void *)
{
    static const DWORD expected[3] = { 0xff00ff00, 0xff00ff00, 0xff00ff00 };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};

    desc.VS.pShaderBytecode = tess_vs_code;
    desc.VS.BytecodeLength = sizeof(tess_vs_code);
    desc.HS.pShaderBytecode = tess_hs_code;
    desc.HS.BytecodeLength = sizeof(tess_hs_code);
    desc.DS.pShaderBytecode = tess_ds_code;
    desc.DS.BytecodeLength = sizeof(tess_ds_code);
    desc.PS.pShaderBytecode = ps_green_code;
    desc.PS.BytecodeLength = ps_green_code_size;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH;
    DrawOps("tessellation", &desc, D3D_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST, 4, expected);
}

static void RunSnapped(void *)
{
    static const DWORD expected[3] = { 0, 0x4f45404c, 0 };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc = {};

    desc.VS.pShaderBytecode = snapped_vs_code;
    desc.VS.BytecodeLength = sizeof(snapped_vs_code);
    desc.PS.pShaderBytecode = snapped_ps_code;
    desc.PS.BytecodeLength = sizeof(snapped_ps_code);
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    DrawOps("snapped", &desc, D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST, 3, expected);
}

START_TEST(shaderops)
{
    d3d12_test_bounded("two results", RunWide, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("integer", RunInteger, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("shared memory", RunShared, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("doubles", RunDoubles, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("shared doubles", RunSharedDoubles, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("double math", RunDoubleMath, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("descriptor arrays", RunArrays, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("tessellation", RunTessellation, NULL, D3D12_TEST_BUDGET);
    d3d12_test_bounded("snapped interpolation", RunSnapped, NULL, D3D12_TEST_BUDGET);
}
