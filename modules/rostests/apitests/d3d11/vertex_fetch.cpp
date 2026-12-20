/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests the vertex data that Direct3D 11 hands to shaders
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include "../d3d12/vertex_fetch.h"
#include "software_adapter.h"

struct FETCH_TEST
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3DBlob *Code[2];
    ID3D11VertexShader *Vertex[2];
    ID3D11GeometryShader *Stream[2];
    ID3D11Buffer *Output, *Readback;
    BYTE *Data;
};

static void Check(FETCH_TEST *Test, const FETCH_CASE *Case, UINT Number)
{
    const D3D11_INPUT_ELEMENT_DESC Element = { "A", 0, (DXGI_FORMAT)Case->Format, 3, Case->Offset, Case->Rate == FETCH_PER_VERTEX ? D3D11_INPUT_PER_VERTEX_DATA : D3D11_INPUT_PER_INSTANCE_DATA,
                                               Case->Rate == FETCH_PER_VERTEX ? 0 : Case->Rate };
    const D3D11_BUFFER_DESC Desc = { Case->ViewOffset + Case->ViewSize, D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER };
    const D3D11_SUBRESOURCE_DATA Data = { Test->Data };
    const UINT Integer = FetchInteger(Case->Format), Zero = 0;
    ID3D11DeviceContext *Context = Test->Context;
    ID3D11InputLayout *Layout = NULL;
    ID3D11Buffer *Buffer = NULL, *None = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    UINT Support = 0;
    HRESULT hr;

    Test->Device->CheckFormatSupport((DXGI_FORMAT)Case->Format, &Support);
    if (!(Support & D3D11_FORMAT_SUPPORT_IA_VERTEX_BUFFER) || FetchCrashes(Case->Format))
        return;
    hr = Test->Device->CreateInputLayout(&Element, 1, Test->Code[Integer]->GetBufferPointer(), Test->Code[Integer]->GetBufferSize(), &Layout);
    ok(hr == S_OK, "case %u: layout %#lx\n", Number, hr);
    hr = Test->Device->CreateBuffer(&Desc, &Data, &Buffer);
    ok(hr == S_OK, "case %u: buffer %#lx\n", Number, hr);
    if (Layout && Buffer)
    {
        Context->IASetInputLayout(Layout);
        Context->IASetVertexBuffers(3, 1, &Buffer, &Case->Stride, &Case->ViewOffset);
        Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        Context->VSSetShader(Test->Vertex[Integer], NULL, 0);
        Context->GSSetShader(Test->Stream[Integer], NULL, 0);
        Context->SOSetTargets(1, &Test->Output, &Zero);
        Context->DrawInstanced(Case->Vertices, Case->Instances, Case->FirstVertex, Case->FirstInstance);
        Context->SOSetTargets(1, &None, &Zero);
        Context->CopyResource(Test->Readback, Test->Output);
        hr = Context->Map(Test->Readback, 0, D3D11_MAP_READ, 0, &Map);
        ok(hr == S_OK, "case %u: map %#lx\n", Number, hr);
        if (SUCCEEDED(hr))
        {
            FetchCheck(Case, Number, Test->Data, (const FETCH_VALUE *)Map.pData);
            Context->Unmap(Test->Readback, 0);
        }
    }
    if (Buffer)
        Buffer->Release();
    if (Layout)
        Layout->Release();
}

static BOOL Init(FETCH_TEST *Test)
{
    static const D3D11_SO_DECLARATION_ENTRY Entry = { 0, "V", 0, 0, 4, 0 };
    static const D3D_SHADER_MACRO Macros[] = { { "INTEGER", "1" }, {} };
    const UINT Stride = sizeof(FETCH_VALUE);
    D3D11_BUFFER_DESC Desc = { FETCH_MAX * sizeof(FETCH_VALUE), D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT };
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, NULL, 0, D3D11_SDK_VERSION, &Test->Device, NULL, &Test->Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device, %#lx\n", hr);
        return FALSE;
    }
    for (UINT Index = 0; Index < 2; Index++)
    {
        hr = D3DCompile(FetchShader, sizeof(FetchShader) - 1, NULL, Index ? Macros : NULL, NULL, "main", "vs_4_0", 0, 0, &Test->Code[Index], NULL);
        ok(hr == S_OK, "shader: %#lx\n", hr);
        if (FAILED(hr))
            return FALSE;
        hr = Test->Device->CreateVertexShader(Test->Code[Index]->GetBufferPointer(), Test->Code[Index]->GetBufferSize(), NULL, &Test->Vertex[Index]);
        ok(hr == S_OK, "vertex shader: %#lx\n", hr);
        hr = Test->Device->CreateGeometryShaderWithStreamOutput(Test->Code[Index]->GetBufferPointer(), Test->Code[Index]->GetBufferSize(), &Entry, 1, &Stride, 1,
                                                                D3D11_SO_NO_RASTERIZED_STREAM, NULL, &Test->Stream[Index]);
        ok(hr == S_OK, "stream output: %#lx\n", hr);
    }
    hr = Test->Device->CreateBuffer(&Desc, NULL, &Test->Output);
    ok(hr == S_OK, "output: %#lx\n", hr);
    Desc.BindFlags = 0;
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = Test->Device->CreateBuffer(&Desc, NULL, &Test->Readback);
    ok(hr == S_OK, "readback: %#lx\n", hr);
    Test->Data = (BYTE *)malloc(FETCH_DATA_SIZE);
    if (Test->Data)
        FetchFill(Test->Data);
    return Test->Data && Test->Output && Test->Readback && Test->Vertex[0] && Test->Vertex[1] && Test->Stream[0] && Test->Stream[1];
}

START_TEST(vertex_fetch)
{
    FETCH_TEST Test = {};
    FETCH_CASE Case;

    if (Init(&Test))
    {
        if (IsSoftwareDevice(Test.Device))
        {
            for (UINT Number = 0; FetchNext(Number, &Case); Number++)
                Check(&Test, &Case, Number);
        }
        else
        {
            skip("fetches outside the buffer are undefined on hardware\n");
        }
        ok(Test.Device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Device->GetDeviceRemovedReason());
    }
    free(Test.Data);
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.Output)
        Test.Output->Release();
    for (UINT Index = 0; Index < 2; Index++)
    {
        if (Test.Stream[Index])
            Test.Stream[Index]->Release();
        if (Test.Vertex[Index])
            Test.Vertex[Index]->Release();
        if (Test.Code[Index])
            Test.Code[Index]->Release();
    }
    if (Test.Context)
        Test.Context->Release();
    if (Test.Device)
        Test.Device->Release();
}
