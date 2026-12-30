/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which vertices the indexed draws of Direct3D 11 reach
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "../d3d12/index_fetch.h"
#include "software_adapter.h"

struct INDEX_TEST
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11VertexShader *Vertex;
    ID3D11GeometryShader *Stream;
    ID3D11InputLayout *Layout;
    ID3D11Buffer *Vertices, *Output, *Readback;
};

static void Check(INDEX_TEST *Test, const INDEX_CASE *Case, UINT Number)
{
    const DXGI_FORMAT Format = Case->Bytes == 4 ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
    const D3D11_BUFFER_DESC Desc = { Case->ViewOffset + max(Case->ViewSize, 1u), D3D11_USAGE_IMMUTABLE, D3D11_BIND_INDEX_BUFFER };
    const UINT Zero = 0, Stride = sizeof(UINT);
    static const INDEX_VALUE Empty[INDEX_MAX] = {};
    BYTE Indices[INDEX_DATA_SIZE];
    const D3D11_SUBRESOURCE_DATA Data = { Indices };
    ID3D11DeviceContext *Context = Test->Context;
    ID3D11Buffer *Buffer = NULL, *None = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    HRESULT hr;

    IndexFill(Indices, Case->Bytes, Case->Cuts);
    hr = Test->Device->CreateBuffer(&Desc, &Data, &Buffer);
    ok(hr == S_OK, "case %u: buffer %#lx\n", Number, hr);
    if (FAILED(hr))
        return;
    Context->UpdateSubresource(Test->Output, 0, NULL, Empty, 0, 0);
    Context->IASetInputLayout(Test->Layout);
    Context->IASetVertexBuffers(0, 1, &Test->Vertices, &Stride, &Zero);
    Context->IASetIndexBuffer(Case->Unbound ? NULL : Buffer, Format, Case->ViewOffset);
    Context->IASetPrimitiveTopology((D3D11_PRIMITIVE_TOPOLOGY)Case->Topology);
    Context->VSSetShader(Test->Vertex, NULL, 0);
    Context->GSSetShader(Test->Stream, NULL, 0);
    Context->SOSetTargets(1, &Test->Output, &Zero);
    if (Case->Instances == 1)
        Context->DrawIndexed(Case->Count, Case->First, Case->Base);
    else
        Context->DrawIndexedInstanced(Case->Count, Case->Instances, Case->First, Case->Base, 5);
    Context->SOSetTargets(1, &None, &Zero);
    Context->CopyResource(Test->Readback, Test->Output);
    hr = Context->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map);
    ok(hr == S_OK, "case %u: map %#lx\n", Number, hr);
    if (SUCCEEDED(hr))
    {
        IndexCheck(Case, Number, Indices, (const INDEX_VALUE *)Map.pData);
        Context->Unmap(Test->Readback, 0);
    }
    Buffer->Release();
}

static BOOL Init(INDEX_TEST *Test)
{
    static const D3D11_SO_DECLARATION_ENTRY Entry = { 0, "V", 0, 0, 4, 0 };
    static const D3D11_INPUT_ELEMENT_DESC Element = { "A", 0, DXGI_FORMAT_R32_UINT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 };
    const UINT Stride = sizeof(INDEX_VALUE);
    D3D11_BUFFER_DESC Desc = { INDEX_MAX * sizeof(INDEX_VALUE), D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT };
    UINT Vertices[INDEX_VERTICES];
    const D3D11_SUBRESOURCE_DATA Data = { Vertices };
    ID3DBlob *Code = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    IndexHardware = !IsSoftwareDevice(Test->Device);
    hr = D3DCompile(IndexShader, sizeof(IndexShader) - 1, NULL, NULL, NULL, "main", "vs_4_0", 0, 0, &Code, NULL);
    ok(hr == S_OK, "shader: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Device->CreateVertexShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Test->Vertex);
    ok(hr == S_OK, "vertex shader: %#lx\n", hr);
    hr = Test->Device->CreateGeometryShaderWithStreamOutput(Code->GetBufferPointer(), Code->GetBufferSize(), &Entry, 1, &Stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, NULL, &Test->Stream);
    ok(hr == S_OK, "stream output: %#lx\n", hr);
    hr = Test->Device->CreateInputLayout(&Element, 1, Code->GetBufferPointer(), Code->GetBufferSize(), &Test->Layout);
    ok(hr == S_OK, "layout: %#lx\n", hr);
    Code->Release();
    hr = Test->Device->CreateBuffer(&Desc, NULL, &Test->Output);
    ok(hr == S_OK, "output: %#lx\n", hr);
    Desc.BindFlags = 0;
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = Test->Device->CreateBuffer(&Desc, NULL, &Test->Readback);
    ok(hr == S_OK, "readback: %#lx\n", hr);
    for (UINT Index = 0; Index < INDEX_VERTICES; Index++)
        Vertices[Index] = INDEX_FIRST_VALUE + Index;
    Desc = { sizeof(Vertices), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER };
    hr = Test->Device->CreateBuffer(&Desc, &Data, &Test->Vertices);
    ok(hr == S_OK, "vertices: %#lx\n", hr);
    return Test->Vertex && Test->Stream && Test->Layout && Test->Output && Test->Readback && Test->Vertices;
}

START_TEST(index_fetch)
{
    INDEX_TEST Test = {};
    INDEX_CASE Case;

    if (Init(&Test))
    {
        for (UINT Number = 0; IndexNext(Number, &Case); Number++)
            Check(&Test, &Case, Number);
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    if (Test.Vertices)
        Test.Vertices->Release();
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.Output)
        Test.Output->Release();
    if (Test.Layout)
        Test.Layout->Release();
    if (Test.Stream)
        Test.Stream->Release();
    if (Test.Vertex)
        Test.Vertex->Release();
    if (Test.Context)
        Test.Context->Release();
    if (Test.Device)
        Test.Device->Release();
}
