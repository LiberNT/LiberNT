/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     CreateRootSignature checks the root signature container and its contents
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

#define MAX_BLOB 512

struct root_blob
{
    BYTE data[MAX_BLOB];
    SIZE_T size;
};

static UINT ReadValue(const BYTE *data, SIZE_T offset)
{
    UINT value;

    memcpy(&value, data + offset, sizeof(value));
    return value;
}

static void WriteValue(BYTE *data, SIZE_T offset, UINT value)
{
    memcpy(data + offset, &value, sizeof(value));
}

/* Offset of the RTS0 part data inside the container */
static SIZE_T PartData(const struct root_blob *blob)
{
    return ReadValue(blob->data, 32) + 8;
}

/* Offset of root parameter i's entry inside the container */
static SIZE_T Parameter(const struct root_blob *blob, UINT i)
{
    SIZE_T part = PartData(blob);

    return part + ReadValue(blob->data, part + 8) + i * 12;
}

/* Offset of the payload of root parameter i inside the container */
static SIZE_T Payload(const struct root_blob *blob, UINT i)
{
    return PartData(blob) + ReadValue(blob->data, Parameter(blob, i) + 8);
}

/* Offset of range j of the table in root parameter 0 */
static SIZE_T Range(const struct root_blob *blob, UINT j)
{
    return PartData(blob) + ReadValue(blob->data, Payload(blob, 0) + 4) + j * 24;
}

static BOOL Serialize(struct root_blob *blob)
{
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc = {};
    D3D12_ROOT_PARAMETER1 parameters[3] = {};
    D3D12_DESCRIPTOR_RANGE1 ranges[2] = {};
    ID3DBlob *serialized = NULL;
    HRESULT hr;

    ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
    ranges[0].NumDescriptors = 2;
    ranges[0].BaseShaderRegister = 2;
    ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    ranges[1].NumDescriptors = 8;
    ranges[1].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[0].DescriptorTable.NumDescriptorRanges = 2;
    parameters[0].DescriptorTable.pDescriptorRanges = ranges;
    parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[2].Constants.Num32BitValues = 8;
    desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    desc.Desc_1_1.NumParameters = 3;
    desc.Desc_1_1.pParameters = parameters;
    hr = D3D12SerializeVersionedRootSignature(&desc, &serialized, NULL);
    ok(hr == S_OK, "D3D12SerializeVersionedRootSignature: %#lx\n", hr);
    if (FAILED(hr)) return FALSE;
    blob->size = serialized->GetBufferSize();
    ok(blob->size <= MAX_BLOB, "blob size %u\n", static_cast<UINT>(blob->size));
    if (blob->size <= MAX_BLOB) memcpy(blob->data, serialized->GetBufferPointer(), blob->size);
    serialized->Release();
    return blob->size <= MAX_BLOB;
}

static HRESULT Create(ID3D12Device *device, const struct root_blob *blob, ID3D12RootSignature **signature)
{
    *signature = NULL;
    return device->CreateRootSignature(0, blob->data, blob->size, __uuidof(ID3D12RootSignature),
            reinterpret_cast<void **>(signature));
}

static void TestContainer(ID3D12Device *device, const struct root_blob *base)
{
    ID3D12VersionedRootSignatureDeserializer *deserializer;
    ID3D12RootSignature *first, *second;
    struct root_blob blob;
    HRESULT hr;

    hr = Create(device, base, &first);
    ok(hr == S_OK, "CreateRootSignature: %#lx\n", hr);
    if (FAILED(hr)) return;

    blob = *base;
    WriteValue(blob.data, 4, ReadValue(blob.data, 4) ^ 0x5a5a5a5a);
    hr = Create(device, &blob, &second);
    ok(hr == S_OK, "wrong checksum: %#lx\n", hr);
    ok(second == first, "wrong checksum: %p, expected %p\n", second, first);
    if (second) second->Release();
    deserializer = NULL;
    hr = D3D12CreateVersionedRootSignatureDeserializer(blob.data, blob.size,
            __uuidof(ID3D12VersionedRootSignatureDeserializer), reinterpret_cast<void **>(&deserializer));
    ok(hr == S_OK, "deserializer with a wrong checksum: %#lx\n", hr);
    if (deserializer) deserializer->Release();

    hr = device->CreateRootSignature(0, base->data, base->size, __uuidof(ID3D12RootSignature), NULL);
    ok(hr == S_FALSE, "without an output: %#lx\n", hr);
    second = NULL;
    hr = device->CreateRootSignature(1, base->data, base->size, __uuidof(ID3D12RootSignature),
            reinterpret_cast<void **>(&second));
    ok(hr == S_OK && second == first, "node mask 1: %#lx, %p\n", hr, second);
    if (second) second->Release();
    second = NULL;
    hr = device->CreateRootSignature(2, base->data, base->size, __uuidof(ID3D12RootSignature),
            reinterpret_cast<void **>(&second));
    ok(hr == E_INVALIDARG, "node mask 2: %#lx\n", hr);
    if (second) second->Release();
    hr = device->CreateRootSignature(0, NULL, 0, __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&second));
    ok(hr == E_FAIL, "no blob: %#lx\n", hr);

    blob = *base;
    blob.size -= 4;
    hr = Create(device, &blob, &second);
    ok(hr == E_INVALIDARG, "short blob: %#lx\n", hr);
    blob.size += 8;
    hr = Create(device, &blob, &second);
    ok(hr == E_INVALIDARG, "long blob: %#lx\n", hr);
    blob = *base;
    blob.data[1] = 'Y';
    hr = Create(device, &blob, &second);
    ok(hr == E_FAIL, "wrong magic: %#lx\n", hr);
    blob = *base;
    blob.data[ReadValue(blob.data, 32) + 3] = '1';
    hr = Create(device, &blob, &second);
    ok(hr == E_FAIL, "no root signature part: %#lx\n", hr);

    first->Release();
}

static void TestLocal(ID3D12Device *device, const struct root_blob *base)
{
    static const struct
    {
        const char *name;
        UINT flags;
        UINT visibility;
        UINT constants;
        HRESULT expected;
    }
    tests[] =
    {
        { "local", 0, D3D12_SHADER_VISIBILITY_ALL, 8, S_OK },
        { "local, vertex table", 0, D3D12_SHADER_VISIBILITY_VERTEX, 8, E_FAIL },
        { "local without vertex access", D3D12_ROOT_SIGNATURE_FLAG_DENY_VERTEX_SHADER_ROOT_ACCESS,
          D3D12_SHADER_VISIBILITY_ALL, 8, E_FAIL },
        { "local with indexed heaps", D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED,
          D3D12_SHADER_VISIBILITY_ALL, 8, E_FAIL },
        { "local, more than a global signature holds", 0, D3D12_SHADER_VISIBILITY_ALL, D3D12_MAX_ROOT_COST + 1, S_OK },
    };
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 options = {};
    ID3D12RootSignature *signature;
    struct root_blob blob;
    HRESULT hr, expected;

    device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options, sizeof(options));
    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        blob = *base;
        WriteValue(blob.data, PartData(&blob) + 20, tests[i].flags | D3D12_ROOT_SIGNATURE_FLAG_LOCAL_ROOT_SIGNATURE);
        WriteValue(blob.data, Parameter(&blob, 0) + 4, tests[i].visibility);
        WriteValue(blob.data, Payload(&blob, 2) + 8, tests[i].constants);
        expected = options.RaytracingTier == D3D12_RAYTRACING_TIER_NOT_SUPPORTED ? E_FAIL : tests[i].expected;
        hr = Create(device, &blob, &signature);
        ok(hr == expected, "%s: CreateRootSignature returned %#lx, expected %#lx\n", tests[i].name, hr, expected);
        if (signature) signature->Release();
    }
}

static BOOL MeshShaders(ID3D12Device *device)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS7 options = {};

    return SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS7, &options, sizeof(options)))
            && options.MeshShaderTier != D3D12_MESH_SHADER_TIER_NOT_SUPPORTED;
}

static void TestContents(ID3D12Device *device, const struct root_blob *base)
{
    enum field
    {
        VERSION, ROOT_FLAGS, TABLE_VISIBILITY, UAV_TYPE, RANGE_TYPE, RANGE_COUNT, RANGE_BASE, RANGE_FLAGS,
        UAV_FLAGS, CONSTANT_COUNT,
    };
    static const struct
    {
        const char *name;
        enum field field;
        UINT value;
        HRESULT expected;
    }
    tests[] =
    {
        { "version 5", VERSION, 5, E_INVALIDARG },
        { "parameter type 5", UAV_TYPE, 5, E_INVALIDARG },
        { "input layout flag", ROOT_FLAGS, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT, S_OK },
        { "directly indexed heaps", ROOT_FLAGS,
          static_cast<UINT>(D3D12_ROOT_SIGNATURE_FLAG_CBV_SRV_UAV_HEAP_DIRECTLY_INDEXED)
          | D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED, S_OK },
        { "local root signature, pixel table", ROOT_FLAGS, D3D12_ROOT_SIGNATURE_FLAG_LOCAL_ROOT_SIGNATURE, E_FAIL },
        { "root flag bit 16", ROOT_FLAGS, 0x10000, E_FAIL },
        { "root flag bit 30", ROOT_FLAGS, 0x40000000, E_FAIL },
        { "root flag bit 31", ROOT_FLAGS, 0x80000000, S_OK },
        { "vertex visibility", TABLE_VISIBILITY, D3D12_SHADER_VISIBILITY_VERTEX, S_OK },
        { "visibility 8", TABLE_VISIBILITY, 8, E_FAIL },
        { "range type 4", RANGE_TYPE, 4, E_FAIL },
        { "empty range", RANGE_COUNT, 0, E_FAIL },
        { "range over the constants", RANGE_BASE, 0, E_FAIL },
        { "static data range", RANGE_FLAGS, D3D12_DESCRIPTOR_RANGE_FLAG_DATA_STATIC, S_OK },
        { "bounds checked range", RANGE_FLAGS, D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_STATIC_KEEPING_BUFFER_BOUNDS_CHECKS,
          S_OK },
        { "range flag bit 17", RANGE_FLAGS, 0x20000, E_FAIL },
        { "volatile root descriptor", UAV_FLAGS, D3D12_ROOT_DESCRIPTOR_FLAG_DATA_VOLATILE, S_OK },
        { "root descriptor flag bit 16", UAV_FLAGS, 0x10000, E_FAIL },
        { "full root arguments", CONSTANT_COUNT, D3D12_MAX_ROOT_COST - 3, S_OK },
        { "too many root arguments", CONSTANT_COUNT, D3D12_MAX_ROOT_COST - 2, E_INVALIDARG },
    };
    ID3D12RootSignature *signature;
    struct root_blob blob;
    SIZE_T offset;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(tests); ++i)
    {
        blob = *base;
        switch (tests[i].field)
        {
            case VERSION: offset = PartData(&blob); break;
            case ROOT_FLAGS: offset = PartData(&blob) + 20; break;
            case TABLE_VISIBILITY: offset = Parameter(&blob, 0) + 4; break;
            case UAV_TYPE: offset = Parameter(&blob, 1); break;
            case RANGE_TYPE: offset = Range(&blob, 1); break;
            case RANGE_COUNT: offset = Range(&blob, 1) + 4; break;
            case RANGE_BASE: offset = Range(&blob, 0) + 8; break;
            case RANGE_FLAGS: offset = Range(&blob, 1) + 16; break;
            case UAV_FLAGS: offset = Payload(&blob, 1) + 8; break;
            default: offset = Payload(&blob, 2) + 8; break;
        }
        WriteValue(blob.data, offset, tests[i].value);
        hr = Create(device, &blob, &signature);
        ok(hr == tests[i].expected, "%s: CreateRootSignature returned %#lx\n", tests[i].name, hr);
        ok((signature != NULL) == SUCCEEDED(hr), "%s: signature %p\n", tests[i].name, signature);
        if (signature) signature->Release();
    }

    blob = *base;
    WriteValue(blob.data, Parameter(&blob, 0) + 4, D3D12_SHADER_VISIBILITY_MESH);
    hr = Create(device, &blob, &signature);
    ok(hr == (MeshShaders(device) ? S_OK : E_FAIL), "mesh visibility: %#lx\n", hr);
    if (signature) signature->Release();
}

START_TEST(rootblob)
{
    struct root_blob base;
    ID3D12Device *device;
    HRESULT hr;

    if (!Serialize(&base)) return;
    if (!(device = d3d12_test_create_device())) return;
    TestContainer(device, &base);
    TestContents(device, &base);
    TestLocal(device, &base);
    hr = device->GetDeviceRemovedReason();
    ok(hr == S_OK, "removed reason %#lx\n", hr);
    device->Release();
}
