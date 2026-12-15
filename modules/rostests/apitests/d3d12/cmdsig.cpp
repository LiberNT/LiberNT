/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CreateCommandSignature checks the argument list, stride, root signature and node
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

#define VB D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW
#define IB D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW
#define CONSTANT D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT
#define CBV D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW
#define SRV D3D12_INDIRECT_ARGUMENT_TYPE_SHADER_RESOURCE_VIEW
#define UAV D3D12_INDIRECT_ARGUMENT_TYPE_UNORDERED_ACCESS_VIEW
#define DRAW D3D12_INDIRECT_ARGUMENT_TYPE_DRAW
#define INDEXED D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED
#define DISPATCH D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH
#define MESH D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_MESH

struct argument
{
    UINT type;
    UINT first;
    UINT offset;
    UINT count;
};

static ID3D12RootSignature *CreateRoot(ID3D12Device *device)
{
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc = {};
    D3D12_ROOT_PARAMETER1 parameters[5] = {};
    D3D12_DESCRIPTOR_RANGE1 range = {};
    ID3D12RootSignature *root = NULL;
    ID3DBlob *blob = NULL;
    HRESULT hr;

    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants.Num32BitValues = 8;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    range.NumDescriptors = 2;
    range.BaseShaderRegister = 4;
    parameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[3].DescriptorTable.NumDescriptorRanges = 1;
    parameters[3].DescriptorTable.pDescriptorRanges = &range;
    parameters[4].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    parameters[4].Descriptor.ShaderRegister = 1;
    desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    desc.Desc_1_1.NumParameters = 5;
    desc.Desc_1_1.pParameters = parameters;
    hr = D3D12SerializeVersionedRootSignature(&desc, &blob, NULL);
    ok(hr == S_OK, "D3D12SerializeVersionedRootSignature: %#lx\n", hr);
    if (FAILED(hr)) return NULL;
    hr = device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), __uuidof(ID3D12RootSignature),
            reinterpret_cast<void **>(&root));
    ok(hr == S_OK, "CreateRootSignature: %#lx\n", hr);
    blob->Release();
    return root;
}

static BOOL IncrementingConstants(ID3D12Device *device)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS21 options = {};

    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS21, &options, sizeof(options)))
            && options.ExecuteIndirectTier >= D3D12_EXECUTE_INDIRECT_TIER_1_1;
}

static HRESULT Check(ID3D12Device *device, ID3D12RootSignature *root, const struct argument *arguments, UINT count,
        UINT stride, UINT node_mask, const char *name, HRESULT expected)
{
    D3D12_INDIRECT_ARGUMENT_DESC descs[4] = {};
    D3D12_COMMAND_SIGNATURE_DESC desc = {};
    ID3D12CommandSignature *signature;
    HRESULT hr;

    for (UINT i = 0; i < count; ++i)
    {
        descs[i].Type = static_cast<D3D12_INDIRECT_ARGUMENT_TYPE>(arguments[i].type);
        switch (arguments[i].type)
        {
            case VB:
                descs[i].VertexBuffer.Slot = arguments[i].first;
                break;
            case CONSTANT: case D3D12_INDIRECT_ARGUMENT_TYPE_INCREMENTING_CONSTANT:
                descs[i].Constant.RootParameterIndex = arguments[i].first;
                descs[i].Constant.DestOffsetIn32BitValues = arguments[i].offset;
                descs[i].Constant.Num32BitValuesToSet = arguments[i].count;
                break;
            case CBV: case SRV: case UAV:
                descs[i].ShaderResourceView.RootParameterIndex = arguments[i].first;
                break;
            default:
                break;
        }
    }
    desc.ByteStride = stride;
    desc.NumArgumentDescs = count;
    desc.pArgumentDescs = descs;
    desc.NodeMask = node_mask;
    hr = device->CreateCommandSignature(&desc, root, __uuidof(ID3D12CommandSignature), NULL);
    ok(hr == (SUCCEEDED(expected) ? E_UNEXPECTED : expected), "%s without an output: %#lx\n", name, hr);
    signature = NULL;
    ULONG references = root ? (root->AddRef(), root->Release()) : 0;
    hr = device->CreateCommandSignature(&desc, root, __uuidof(ID3D12CommandSignature),
            reinterpret_cast<void **>(&signature));
    ok(hr == expected, "%s: %#lx\n", name, hr);
    ok((signature != NULL) == SUCCEEDED(hr), "%s: signature %p\n", name, signature);
    if (signature && root)
    {
        ULONG held = (root->AddRef(), root->Release());

        ok(held == references + 1, "%s: root signature references %lu, expected %lu\n", name, held, references + 1);
    }
    if (signature) signature->Release();
    if (root)
    {
        ULONG left = (root->AddRef(), root->Release());

        ok(left == references, "%s: root signature references %lu after release, expected %lu\n", name, left,
                references);
    }
    return hr;
}

START_TEST(cmdsig)
{
    static const struct argument draw[] = { { DRAW } };
    static const struct argument indexed[] = { { INDEXED } };
    static const struct argument dispatch[] = { { DISPATCH } };
    static const struct argument mesh[] = { { MESH } };
    static const struct argument vb_only[] = { { VB, 0 } };
    static const struct argument two_vb[] = { { VB, 0 }, { VB, 5 }, { DRAW } };
    static const struct argument vb_twice[] = { { VB, 3 }, { VB, 3 }, { DRAW } };
    static const struct argument vb_slot_32[] = { { VB, 32 }, { DRAW } };
    static const struct argument vb_dispatch[] = { { VB, 1 }, { DISPATCH } };
    static const struct argument ib[] = { { IB }, { INDEXED } };
    static const struct argument ib_draw[] = { { IB }, { DRAW } };
    static const struct argument ib_twice[] = { { IB }, { IB }, { INDEXED } };
    static const struct argument draw_vb[] = { { DRAW }, { VB, 0 } };
    static const struct argument two_draws[] = { { DRAW }, { INDEXED } };
    static const struct argument constants[] = { { CONSTANT, 0, 0, 8 }, { DRAW } };
    static const struct argument no_constants[] = { { CONSTANT, 0, 0, 0 }, { DRAW } };
    static const struct argument constants_past[] = { { CONSTANT, 0, 6, 3 }, { DRAW } };
    static const struct argument constants_split[] = { { CONSTANT, 0, 0, 3 }, { CONSTANT, 0, 3, 5 }, { DRAW } };
    static const struct argument constants_overlap[] = { { CONSTANT, 0, 0, 4 }, { CONSTANT, 0, 3, 2 }, { DRAW } };
    static const struct argument constants_backward[] = { { CONSTANT, 0, 4, 4 }, { CONSTANT, 0, 0, 4 }, { DRAW } };
    static const struct argument constants_srv[] = { { CONSTANT, 1, 0, 1 }, { DRAW } };
    static const struct argument views[] = { { SRV, 1 }, { UAV, 2 }, { CBV, 4 }, { DISPATCH } };
    static const struct argument cbv_on_srv[] = { { CBV, 1 }, { DISPATCH } };
    static const struct argument srv_on_table[] = { { SRV, 3 }, { DISPATCH } };
    static const struct argument view_past[] = { { UAV, 9 }, { DISPATCH } };
    static const struct argument views_backward[] = { { UAV, 2 }, { SRV, 1 }, { DISPATCH } };
    static const struct argument unknown[] = { { 13 }, { DRAW } };
    static const struct argument incrementing[] = { { D3D12_INDIRECT_ARGUMENT_TYPE_INCREMENTING_CONSTANT, 0, 2 },
                                                    { DRAW } };
    D3D12_FEATURE_DATA_D3D12_OPTIONS7 options7 = {};
    ID3D12RootSignature *root;
    ID3D12Device *device;
    HRESULT hr;

    if (!(device = d3d12_test_create_device())) return;
    if (!(root = CreateRoot(device)))
    {
        device->Release();
        return;
    }

    Check(device, NULL, draw, 1, 16, 0, "draw", S_OK);
    Check(device, NULL, draw, 1, 20, 0, "padded draw", S_OK);
    Check(device, NULL, draw, 1, 14, 0, "unaligned stride", E_INVALIDARG);
    Check(device, NULL, draw, 1, 12, 0, "short stride", E_INVALIDARG);
    Check(device, NULL, draw, 1, 0, 0, "no stride", E_INVALIDARG);
    Check(device, NULL, indexed, 1, 20, 0, "indexed draw", S_OK);
    Check(device, NULL, indexed, 1, 16, 0, "short indexed draw", E_INVALIDARG);
    Check(device, NULL, dispatch, 1, 12, 0, "dispatch", S_OK);
    device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &options7, sizeof(options7));
    if (options7.MeshShaderTier != D3D12_MESH_SHADER_TIER_NOT_SUPPORTED)
        Check(device, NULL, mesh, 1, 12, 0, "mesh dispatch", S_OK);
    else
        skip("No mesh shaders.\n");
    Check(device, root, draw, 1, 16, 0, "draw with an unused root signature", E_INVALIDARG);
    Check(device, NULL, draw, 1, 16, 1, "node 1", S_OK);
    Check(device, NULL, draw, 1, 16, 2, "node 2", E_INVALIDARG);
    Check(device, NULL, draw, 0, 16, 0, "no arguments", E_INVALIDARG);
    Check(device, NULL, vb_only, 1, 16, 0, "vertex buffer only", E_INVALIDARG);
    Check(device, NULL, two_vb, 3, 48, 0, "two vertex buffers", S_OK);
    Check(device, NULL, vb_twice, 3, 48, 0, "same vertex buffer twice", E_INVALIDARG);
    Check(device, NULL, vb_slot_32, 2, 32, 0, "vertex buffer slot 32", E_INVALIDARG);
    Check(device, NULL, vb_dispatch, 2, 28, 0, "vertex buffer for a dispatch", E_INVALIDARG);
    Check(device, NULL, ib, 2, 36, 0, "index buffer", S_OK);
    Check(device, NULL, ib_draw, 2, 32, 0, "index buffer for a draw", E_INVALIDARG);
    Check(device, NULL, ib_twice, 3, 52, 0, "index buffer twice", E_INVALIDARG);
    Check(device, NULL, draw_vb, 2, 32, 0, "draw before a vertex buffer", E_INVALIDARG);
    Check(device, NULL, two_draws, 2, 36, 0, "two draws", E_INVALIDARG);
    Check(device, root, constants, 2, 48, 0, "constants", S_OK);
    Check(device, root, constants, 2, 44, 0, "constants with a short stride", E_INVALIDARG);
    Check(device, NULL, constants, 2, 48, 0, "constants without a root signature", E_INVALIDARG);
    Check(device, root, no_constants, 2, 16, 0, "no constants", E_INVALIDARG);
    Check(device, root, constants_past, 2, 28, 0, "constants past the parameter", E_INVALIDARG);
    Check(device, root, constants_split, 3, 48, 0, "split constants", S_OK);
    Check(device, root, constants_overlap, 3, 40, 0, "overlapping constants", E_INVALIDARG);
    Check(device, root, constants_backward, 3, 48, 0, "constants backward", E_INVALIDARG);
    Check(device, root, constants_srv, 2, 20, 0, "constants on a root view", E_INVALIDARG);
    Check(device, root, views, 4, 36, 0, "root views", S_OK);
    Check(device, root, cbv_on_srv, 2, 20, 0, "constant buffer on a shader resource", E_INVALIDARG);
    Check(device, root, srv_on_table, 2, 20, 0, "shader resource on a table", E_INVALIDARG);
    Check(device, root, view_past, 2, 20, 0, "view past the parameters", E_INVALIDARG);
    Check(device, root, views_backward, 3, 28, 0, "views backward", E_INVALIDARG);
    Check(device, NULL, unknown, 2, 32, 0, "unknown type", E_INVALIDARG);
    if (IncrementingConstants(device))
        skip("Incrementing constants are supported.\n");
    else
        Check(device, root, incrementing, 2, 20, 0, "incrementing constant", E_INVALIDARG);

    root->Release();
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
