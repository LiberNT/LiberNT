/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Root signature serialization refuses empty ranges, unknown visibilities and overlapping registers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "d3d12_apitest.h"

struct serial_desc
{
    D3D12_DESCRIPTOR_RANGE ranges[3];
    D3D12_ROOT_PARAMETER parameters[3];
    D3D12_STATIC_SAMPLER_DESC samplers[2];
    D3D12_ROOT_SIGNATURE_DESC desc;
};

static const struct
{
    const char *name;
    HRESULT expected;
    BOOL no_error_10;
}
serial_tests[] =
{
    { "base", S_OK },
    { "empty range", E_INVALIDARG },
    { "empty table", S_OK },
    { "amplification visibility", S_OK },
    { "mesh visibility", S_OK },
    { "visibility 8", E_INVALIDARG },
    { "visibility 42", E_INVALIDARG },
    { "sampler visibility 42", E_INVALIDARG },
    { "sampler table over static sampler", E_INVALIDARG },
    { "sampler table, other stage", S_OK },
    { "sampler table, other space", S_OK },
    { "two static samplers on one register", E_INVALIDARG },
    { "root SRV inside a table range", E_INVALIDARG },
    { "root SRV, other stage", S_OK },
    { "root CBV on the constants register", E_INVALIDARG },
    { "root UAV on an SRV register", S_OK },
    { "overlapping ranges in one table", E_INVALIDARG },
    { "unbounded range over a root SRV", E_INVALIDARG },
    { "range past the last register", E_INVALIDARG },
    { "unknown range type", E_INVALIDARG },
    { "unknown parameter type", E_INVALIDARG, TRUE },
    { "no constants", S_OK },
    { "range over a table of all stages", E_INVALIDARG },
    { "reserved register space", S_OK },
    { "adjacent ranges", S_OK },
    { "unbounded range before an appended one", E_INVALIDARG },
    { "last register", S_OK },
    { "descriptor offsets shared across types", S_OK },
    { "descriptor offsets shared by one type", S_OK },
    { "static sampler mesh visibility", S_OK },
    { "unbounded range, root SRV in another space", S_OK },
    { "unbounded range before an explicit offset", S_OK },
};

static void BuildCase(UINT index, struct serial_desc *s)
{
    memset(s, 0, sizeof(*s));
    s->ranges[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    s->ranges[0].NumDescriptors = 2;
    s->ranges[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    s->parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    s->parameters[0].DescriptorTable.NumDescriptorRanges = 1;
    s->parameters[0].DescriptorTable.pDescriptorRanges = &s->ranges[0];
    s->parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    s->parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    s->parameters[1].Constants.ShaderRegister = 1;
    s->parameters[1].Constants.Num32BitValues = 4;
    s->parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    s->samplers[0].Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    s->samplers[0].AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    s->samplers[0].AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    s->samplers[0].AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    s->samplers[0].MaxLOD = D3D12_FLOAT32_MAX;
    s->samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    s->samplers[1] = s->samplers[0];
    s->samplers[1].ShaderRegister = 1;
    s->desc.NumParameters = 2;
    s->desc.pParameters = s->parameters;
    s->desc.NumStaticSamplers = 1;
    s->desc.pStaticSamplers = s->samplers;
    s->desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    s->ranges[1].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;
    s->ranges[1].NumDescriptors = 1;
    s->parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    s->parameters[2].DescriptorTable.NumDescriptorRanges = 1;
    s->parameters[2].DescriptorTable.pDescriptorRanges = &s->ranges[1];
    switch (index)
    {
        case 1: s->ranges[0].NumDescriptors = 0; break;
        case 2: s->parameters[0].DescriptorTable.NumDescriptorRanges = 0; break;
        case 3: s->parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_AMPLIFICATION; break;
        case 4: s->parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_MESH; break;
        case 5: s->parameters[0].ShaderVisibility = static_cast<D3D12_SHADER_VISIBILITY>(8); break;
        case 6: s->parameters[0].ShaderVisibility = static_cast<D3D12_SHADER_VISIBILITY>(42); break;
        case 7: s->samplers[0].ShaderVisibility = static_cast<D3D12_SHADER_VISIBILITY>(42); break;
        case 8: case 9: case 10:
            s->ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
            if (index == 9) s->parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
            if (index == 10) s->ranges[1].RegisterSpace = 1;
            s->desc.NumParameters = 3;
            break;
        case 11:
            s->samplers[1].ShaderRegister = 0;
            s->desc.NumStaticSamplers = 2;
            break;
        case 12: case 13:
            s->parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            s->parameters[2].Descriptor.ShaderRegister = 1;
            s->parameters[2].ShaderVisibility = index == 12 ? D3D12_SHADER_VISIBILITY_PIXEL : D3D12_SHADER_VISIBILITY_VERTEX;
            s->desc.NumParameters = 3;
            break;
        case 14:
            s->parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            s->parameters[2].Descriptor.ShaderRegister = 1;
            s->desc.NumParameters = 3;
            break;
        case 15:
            s->parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
            s->parameters[2].Descriptor.ShaderRegister = 0;
            s->desc.NumParameters = 3;
            break;
        case 16:
            s->ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            s->ranges[1].BaseShaderRegister = 1;
            s->parameters[0].DescriptorTable.NumDescriptorRanges = 2;
            break;
        case 17:
            s->ranges[0].NumDescriptors = UINT_MAX;
            s->parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            s->parameters[2].Descriptor.ShaderRegister = 100;
            s->desc.NumParameters = 3;
            break;
        case 18: s->ranges[0].BaseShaderRegister = UINT_MAX; break;
        case 19: s->ranges[0].RangeType = static_cast<D3D12_DESCRIPTOR_RANGE_TYPE>(4); break;
        case 20: s->parameters[1].ParameterType = static_cast<D3D12_ROOT_PARAMETER_TYPE>(5); break;
        case 21: s->parameters[1].Constants.Num32BitValues = 0; break;
        case 22:
            s->ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            s->ranges[1].BaseShaderRegister = 1;
            s->desc.NumParameters = 3;
            break;
        case 23: s->ranges[0].RegisterSpace = 0xfffffff0; break;
        case 24:
            s->ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            s->ranges[1].BaseShaderRegister = 2;
            s->parameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            s->desc.NumParameters = 3;
            break;
        case 25: case 31:
            s->ranges[0].NumDescriptors = UINT_MAX;
            if (index == 31) s->ranges[1].OffsetInDescriptorsFromTableStart = 10;
            s->ranges[1].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            s->ranges[1].RegisterSpace = 1;
            s->parameters[0].DescriptorTable.NumDescriptorRanges = 2;
            break;
        case 26:
            s->ranges[0].BaseShaderRegister = UINT_MAX;
            s->ranges[0].NumDescriptors = 1;
            break;
        case 27: case 28:
            s->ranges[0].OffsetInDescriptorsFromTableStart = 0;
            s->ranges[1].RangeType = index == 27 ? D3D12_DESCRIPTOR_RANGE_TYPE_CBV : D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            s->ranges[1].BaseShaderRegister = 5;
            s->ranges[1].OffsetInDescriptorsFromTableStart = 1;
            s->parameters[0].DescriptorTable.NumDescriptorRanges = 2;
            break;
        case 29: s->samplers[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_MESH; break;
        case 30:
            s->ranges[0].NumDescriptors = UINT_MAX;
            s->parameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
            s->parameters[2].Descriptor.ShaderRegister = 100;
            s->parameters[2].Descriptor.RegisterSpace = 1;
            s->desc.NumParameters = 3;
            break;
    }
}

static HRESULT Serialize10(const struct serial_desc *s, BOOL *has_error, BOOL *has_blob)
{
    ID3DBlob *blob = NULL, *error = NULL;
    HRESULT hr;

    hr = D3D12SerializeRootSignature(&s->desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error);
    *has_error = error != NULL;
    *has_blob = blob != NULL;
    if (error) error->Release();
    if (blob) blob->Release();
    return hr;
}

static HRESULT Serialize11(const struct serial_desc *s, BOOL *has_error, BOOL *has_blob)
{
    D3D12_VERSIONED_ROOT_SIGNATURE_DESC desc = {};
    D3D12_DESCRIPTOR_RANGE1 ranges[3] = {};
    D3D12_ROOT_PARAMETER1 parameters[3] = {};
    ID3DBlob *blob = NULL, *error = NULL;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(ranges); ++i)
    {
        ranges[i].RangeType = s->ranges[i].RangeType;
        ranges[i].NumDescriptors = s->ranges[i].NumDescriptors;
        ranges[i].BaseShaderRegister = s->ranges[i].BaseShaderRegister;
        ranges[i].RegisterSpace = s->ranges[i].RegisterSpace;
        ranges[i].OffsetInDescriptorsFromTableStart = s->ranges[i].OffsetInDescriptorsFromTableStart;
    }
    for (UINT i = 0; i < ARRAYSIZE(parameters); ++i)
    {
        parameters[i].ParameterType = s->parameters[i].ParameterType;
        parameters[i].ShaderVisibility = s->parameters[i].ShaderVisibility;
        if (s->parameters[i].ParameterType == D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE)
        {
            parameters[i].DescriptorTable.NumDescriptorRanges = s->parameters[i].DescriptorTable.NumDescriptorRanges;
            parameters[i].DescriptorTable.pDescriptorRanges = &ranges[s->parameters[i].DescriptorTable.pDescriptorRanges
                    - s->ranges];
        }
        else if (s->parameters[i].ParameterType == D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS)
            parameters[i].Constants = s->parameters[i].Constants;
        else
        {
            parameters[i].Descriptor.ShaderRegister = s->parameters[i].Descriptor.ShaderRegister;
            parameters[i].Descriptor.RegisterSpace = s->parameters[i].Descriptor.RegisterSpace;
        }
    }
    desc.Version = D3D_ROOT_SIGNATURE_VERSION_1_1;
    desc.Desc_1_1.NumParameters = s->desc.NumParameters;
    desc.Desc_1_1.pParameters = parameters;
    desc.Desc_1_1.NumStaticSamplers = s->desc.NumStaticSamplers;
    desc.Desc_1_1.pStaticSamplers = s->samplers;
    desc.Desc_1_1.Flags = s->desc.Flags;
    hr = D3D12SerializeVersionedRootSignature(&desc, &blob, &error);
    *has_error = error != NULL;
    *has_blob = blob != NULL;
    if (error) error->Release();
    if (blob) blob->Release();
    return hr;
}

START_TEST(rsserial)
{
    struct serial_desc s;
    BOOL has_error, has_blob;
    HRESULT hr;

    for (UINT i = 0; i < ARRAYSIZE(serial_tests); ++i)
    {
        BuildCase(i, &s);
        hr = Serialize10(&s, &has_error, &has_blob);
        ok(hr == serial_tests[i].expected, "%s, version 1.0: %#lx\n", serial_tests[i].name, hr);
        ok(has_error == (FAILED(hr) && !serial_tests[i].no_error_10), "%s, version 1.0: error blob %d\n",
                serial_tests[i].name, has_error);
        ok(has_blob == SUCCEEDED(hr), "%s, version 1.0: blob %d\n", serial_tests[i].name, has_blob);
        hr = Serialize11(&s, &has_error, &has_blob);
        ok(hr == serial_tests[i].expected, "%s, version 1.1: %#lx\n", serial_tests[i].name, hr);
        ok(has_error == FAILED(hr), "%s, version 1.1: error blob %d\n", serial_tests[i].name, has_error);
        ok(has_blob == SUCCEEDED(hr), "%s, version 1.1: blob %d\n", serial_tests[i].name, has_blob);
    }
}
