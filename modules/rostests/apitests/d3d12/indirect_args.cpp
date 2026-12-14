/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests what the commands of an argument buffer do
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

#define RECORDS 256u
#define RECORD_SIZE 16u
#define OUTPUT_SIZE (RECORDS * RECORD_SIZE)
#define INPUT_SIZE 8192u
#define ARGUMENTS_SIZE 4096u
#define COMMANDS 6u

#define VERTICES_AT 0u
#define VERTEX_COUNT 256u
#define SHORT_INDICES_AT 1024u
#define LONG_INDICES_AT 1536u
#define INDEX_COUNT 64u
#define CONSTANTS_AT 2048u
#define RAW_AT 4096u

enum
{
    ARG_VERTICES = 1,
    ARG_INDICES = 2,
    ARG_CONSTANTS = 4,
    ARG_CBV = 8,
    ARG_SRV = 16,
    ARG_ALL = 31,
};

enum
{
    ROOT_CBV,
    ROOT_SRV,
    ROOT_CONSTANTS,
    ROOT_UAV,
    ROOT_COUNT,
};

enum
{
    RUN_DIRECT,
    RUN_BUNDLE,
    RUN_SKIPPED,
    RUN_PREDICATED,
};

struct INDIRECT_CASE
{
    UINT Kind, Arguments, Mixed, Padding, Offset, MaxCount, Run;
    INT Count;
    UINT CountOffset;
};

struct BINDINGS
{
    UINT VertexOffset, VertexSize, VertexStride;
    UINT IndexOffset, IndexSize, IndexBytes;
    UINT Constants[4];
    UINT Cbv, Srv;
};

struct INDIRECT_TEST
{
    struct d3d12_test_context Context;
    ID3D12RootSignature *Root;
    ID3D12PipelineState *Draw, *Dispatch;
    ID3D12Resource *Input, *Arguments, *Zero, *Output, *Filled, *Readback;
    ID3D12CommandAllocator *BundleAllocator;
};

typedef UINT RECORD[4];

static const char DrawShader[] =
    "cbuffer K : register(b0) { uint4 k; };\n"
    "cbuffer C : register(b1) { uint c; };\n"
    "ByteAddressBuffer r : register(t0);\n"
    "struct O { float4 p : SV_Position; uint4 v : V; };\n"
    "O main(uint a : A, uint v : SV_VertexID, uint i : SV_InstanceID)\n"
    "{ O o; o.p = 0; o.v = uint4(a, v * 65536 + i, dot(k, uint4(1, 3, 5, 7)), c * 65536 + r.Load(0)); return o; }\n";

static const char DispatchShader[] =
    "cbuffer K : register(b0) { uint4 k; };\n"
    "cbuffer C : register(b1) { uint c; };\n"
    "ByteAddressBuffer r : register(t0);\n"
    "RWByteAddressBuffer u : register(u0);\n"
    "[numthreads(1, 1, 1)] void main(uint3 g : SV_GroupID)\n"
    "{ uint at = k.y * 16; u.InterlockedAdd(at, 1); u.InterlockedAdd(at + 4, g.x + g.y * 256 + g.z * 65536);\n"
    "  u.InterlockedMax(at + 8, dot(k, uint4(1, 3, 5, 7))); u.InterlockedMax(at + 12, c * 65536 + r.Load(0)); }\n";

static UINT ShortIndex(UINT Index)
{
    return Index * 3 % INDEX_COUNT;
}

static UINT LongIndex(UINT Index)
{
    return (Index * 7 + 2) % INDEX_COUNT;
}

static UINT VertexAt(const BINDINGS *State, UINT Index)
{
    const UINT64 Address = (UINT64)Index * State->VertexStride;

    return Address + sizeof(UINT) <= State->VertexSize ? 5000 + (State->VertexOffset + (UINT)Address) / (UINT)sizeof(UINT) : 0;
}

static UINT IndexAt(const BINDINGS *State, UINT Position)
{
    if (((UINT64)Position + 1) * State->IndexBytes > State->IndexSize)
        return 0;
    return State->IndexBytes == 2 ? ShortIndex((State->IndexOffset - SHORT_INDICES_AT) / 2 + Position) : LongIndex((State->IndexOffset - LONG_INDICES_AT) / 4 + Position);
}

static void SetDefaults(BINDINGS *State)
{
    static const BINDINGS Defaults = { VERTICES_AT, VERTEX_COUNT * sizeof(UINT), sizeof(UINT), SHORT_INDICES_AT, INDEX_COUNT * sizeof(USHORT), sizeof(USHORT), { 11, 200, 33, 44 }, 0, 0 };

    *State = Defaults;
}

/* The bindings that command Number of the argument buffer asks for. */
static void CommandBindings(const INDIRECT_CASE *Case, UINT Number, BINDINGS *State)
{
    if (Case->Arguments & ARG_VERTICES)
    {
        State->VertexOffset = VERTICES_AT + 16 * Number;
        State->VertexStride = 4 + 4 * (Number % 3);
        State->VertexSize = Number == 4 ? 12 : 400;
    }
    if (Case->Arguments & ARG_INDICES)
    {
        State->IndexBytes = Number % 2 ? 4 : 2;
        State->IndexOffset = (Number % 2 ? LONG_INDICES_AT : SHORT_INDICES_AT) + 4 * Number;
        State->IndexSize = Number == 3 ? 8 : 64;
    }
    if (Case->Arguments & ARG_CONSTANTS)
    {
        State->Constants[1] = Number;
        State->Constants[2] = 700 + Number;
    }
    if (Case->Arguments & ARG_CBV)
        State->Cbv = 1 + Number;
    if (Case->Arguments & ARG_SRV)
        State->Srv = 10 + Number;
}

static void ResetBindings(const INDIRECT_CASE *Case, BINDINGS *State)
{
    if (Case->Arguments & ARG_VERTICES)
        State->VertexSize = 0;
    if (Case->Arguments & ARG_INDICES)
        State->IndexSize = 0;
    if (Case->Arguments & ARG_CONSTANTS)
        State->Constants[1] = State->Constants[2] = 0;
}

static void DrawArguments(UINT Number, D3D12_DRAW_INDEXED_ARGUMENTS *Draw)
{
    Draw->IndexCountPerInstance = Number == 2 ? 0 : 2 + Number % 4;
    Draw->InstanceCount = Number == 5 ? 0 : 1 + Number % 3;
    Draw->StartIndexLocation = Number * 2;
    Draw->BaseVertexLocation = Number == 3 ? -2 : (INT)Number;
    Draw->StartInstanceLocation = Number * 9;
}

static UINT ModelDraw(RECORD *Records, UINT Written, const BINDINGS *State, BOOL Indexed, const D3D12_DRAW_INDEXED_ARGUMENTS *Draw)
{
    for (UINT Instance = 0; Instance < Draw->InstanceCount; Instance++)
    {
        for (UINT Vertex = 0; Vertex < Draw->IndexCountPerInstance; Vertex++, Written++)
        {
            const UINT Index = Indexed ? IndexAt(State, Draw->StartIndexLocation + Vertex) : Vertex;

            Records[Written][0] = VertexAt(State, Indexed ? Index + Draw->BaseVertexLocation : Draw->StartIndexLocation + Vertex);
            Records[Written][1] = Index * 65536 + Instance;
            Records[Written][2] = State->Constants[0] + State->Constants[1] * 3 + State->Constants[2] * 5 + State->Constants[3] * 7;
            Records[Written][3] = (100 + State->Cbv) * 65536 + 900 + State->Srv;
        }
    }
    return Written;
}

static void Model(const INDIRECT_CASE *Case, RECORD *Records)
{
    const BOOL Refused = Case->Run == RUN_BUNDLE && Case->Arguments;
    const UINT Count = Case->Run == RUN_SKIPPED || Refused ? 0 : Case->Count < 0 ? Case->MaxCount : min((UINT)Case->Count, Case->MaxCount);
    const D3D12_DRAW_INDEXED_ARGUMENTS After = { 3, 1, 1, 2, 0 };
    BINDINGS State;
    UINT Written = 0;

    SetDefaults(&State);
    for (UINT Number = 0; Number < Count; Number++)
    {
        D3D12_DRAW_INDEXED_ARGUMENTS Draw;

        CommandBindings(Case, Number, &State);
        DrawArguments(Number, &Draw);
        if (Case->Kind != D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH)
        {
            Written = ModelDraw(Records, Written, &State, Case->Kind == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED, &Draw);
            continue;
        }
        for (UINT X = 0; X < Draw.IndexCountPerInstance; X++)
            for (UINT Y = 0; Y < Draw.InstanceCount; Y++)
                for (UINT Z = 0; Z < 1 + Number % 2; Z++)
                {
                    Records[Number][0]++;
                    Records[Number][1] += X + Y * 256 + Z * 65536;
                    Records[Number][2] = State.Constants[0] + State.Constants[1] * 3 + State.Constants[2] * 5 + State.Constants[3] * 7;
                    Records[Number][3] = (100 + State.Cbv) * 65536 + 900 + State.Srv;
                }
    }
    if (Case->Kind == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH || Case->Arguments & (ARG_CBV | ARG_SRV))
        return;
    if (!Refused)
        ResetBindings(Case, &State);
    ModelDraw(Records, Written, &State, TRUE, &After);
}

static UINT BuildSignature(const INDIRECT_CASE *Case, D3D12_INDIRECT_ARGUMENT_DESC *Descs, UINT *Order)
{
    static const UINT Orders[][5] = { { ARG_VERTICES, ARG_INDICES, ARG_CBV, ARG_SRV, ARG_CONSTANTS }, { ARG_CBV, ARG_INDICES, ARG_SRV, ARG_CONSTANTS, ARG_VERTICES } };
    UINT Count = 0;

    for (UINT Step = 0; Step < 5; Step++)
    {
        const UINT Argument = Orders[Case->Mixed][Step];
        D3D12_INDIRECT_ARGUMENT_DESC *Desc = &Descs[Count];

        if (!(Case->Arguments & Argument))
            continue;
        Order[Count++] = Argument;
        switch (Argument)
        {
            case ARG_VERTICES:
                Desc->Type = D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW;
                Desc->VertexBuffer.Slot = 3;
                break;
            case ARG_INDICES:
                Desc->Type = D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW;
                break;
            case ARG_CONSTANTS:
                Desc->Type = D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT;
                Desc->Constant.RootParameterIndex = ROOT_CONSTANTS;
                Desc->Constant.DestOffsetIn32BitValues = 1;
                Desc->Constant.Num32BitValuesToSet = 2;
                break;
            case ARG_CBV:
                Desc->Type = D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT_BUFFER_VIEW;
                Desc->ConstantBufferView.RootParameterIndex = ROOT_CBV;
                break;
            default:
                Desc->Type = D3D12_INDIRECT_ARGUMENT_TYPE_SHADER_RESOURCE_VIEW;
                Desc->ShaderResourceView.RootParameterIndex = ROOT_SRV;
                break;
        }
    }
    Descs[Count].Type = (D3D12_INDIRECT_ARGUMENT_TYPE)Case->Kind;
    return Count;
}

static UINT AppendAddress(UINT *Data, D3D12_GPU_VIRTUAL_ADDRESS Address)
{
    memcpy(Data, &Address, sizeof(Address));
    return 2;
}

/* Returns how many 32-bit values the command takes. */
static UINT BuildCommand(const INDIRECT_CASE *Case, UINT Number, const UINT *Order, UINT Count, D3D12_GPU_VIRTUAL_ADDRESS Input, UINT *Data)
{
    D3D12_DRAW_INDEXED_ARGUMENTS Draw;
    BINDINGS State;
    UINT At = 0;

    SetDefaults(&State);
    CommandBindings(Case, Number, &State);
    for (UINT Argument = 0; Argument < Count; Argument++)
    {
        switch (Order[Argument])
        {
            case ARG_VERTICES:
                At += AppendAddress(Data + At, Input + State.VertexOffset);
                Data[At++] = State.VertexSize;
                Data[At++] = State.VertexStride;
                break;
            case ARG_INDICES:
                At += AppendAddress(Data + At, Input + State.IndexOffset);
                Data[At++] = State.IndexSize;
                Data[At++] = State.IndexBytes == 2 ? DXGI_FORMAT_R16_UINT : DXGI_FORMAT_R32_UINT;
                break;
            case ARG_CONSTANTS:
                Data[At++] = State.Constants[1];
                Data[At++] = State.Constants[2];
                break;
            case ARG_CBV:
                At += AppendAddress(Data + At, Input + CONSTANTS_AT + 256 * State.Cbv);
                break;
            default:
                At += AppendAddress(Data + At, Input + RAW_AT + 4 * State.Srv);
                break;
        }
    }
    DrawArguments(Number, &Draw);
    Data[At++] = Draw.IndexCountPerInstance;
    Data[At++] = Draw.InstanceCount;
    if (Case->Kind == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH)
        Data[At++] = 1 + Number % 2;
    else
    {
        Data[At++] = Draw.StartIndexLocation;
        if (Case->Kind == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED)
            Data[At++] = Draw.BaseVertexLocation;
        Data[At++] = Draw.StartInstanceLocation;
    }
    return At;
}

static ID3D12Resource *CreateBuffer(INDIRECT_TEST *Test, D3D12_HEAP_TYPE Type, UINT Size, D3D12_RESOURCE_STATES State, D3D12_RESOURCE_FLAGS Flags)
{
    const D3D12_HEAP_PROPERTIES Heap = { Type };
    const D3D12_RESOURCE_DESC Desc = { D3D12_RESOURCE_DIMENSION_BUFFER, 0, Size, 1, 1, 1, DXGI_FORMAT_UNKNOWN, { 1, 0 }, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, Flags };
    ID3D12Resource *Buffer = NULL;
    const HRESULT hr = Test->Context.device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), (void **)&Buffer);

    ok(hr == S_OK, "buffer: %#lx\n", hr);
    return Buffer;
}

static void SetPipeline(INDIRECT_TEST *Test, const INDIRECT_CASE *Case, ID3D12GraphicsCommandList *List)
{
    if (Case->Kind == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH)
    {
        List->SetPipelineState(Test->Dispatch);
        return;
    }
    List->SetPipelineState(Test->Draw);
    List->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_POINTLIST);
}

static void SetState(INDIRECT_TEST *Test, const INDIRECT_CASE *Case, ID3D12GraphicsCommandList *List)
{
    const D3D12_GPU_VIRTUAL_ADDRESS Input = Test->Input->GetGPUVirtualAddress();
    BINDINGS State;

    SetDefaults(&State);
    if (Case->Kind == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH)
    {
        List->SetComputeRootSignature(Test->Root);
        List->SetComputeRoot32BitConstants(ROOT_CONSTANTS, 4, State.Constants, 0);
        List->SetComputeRootConstantBufferView(ROOT_CBV, Input + CONSTANTS_AT);
        List->SetComputeRootShaderResourceView(ROOT_SRV, Input + RAW_AT);
        List->SetComputeRootUnorderedAccessView(ROOT_UAV, Test->Output->GetGPUVirtualAddress());
    }
    else
    {
        const D3D12_VERTEX_BUFFER_VIEW Vertices = { Input + State.VertexOffset, State.VertexSize, State.VertexStride };
        const D3D12_INDEX_BUFFER_VIEW Indices = { Input + State.IndexOffset, State.IndexSize, DXGI_FORMAT_R16_UINT };
        const D3D12_STREAM_OUTPUT_BUFFER_VIEW Output = { Test->Output->GetGPUVirtualAddress(), OUTPUT_SIZE, Test->Filled->GetGPUVirtualAddress() };

        List->SetGraphicsRootSignature(Test->Root);
        List->SetGraphicsRoot32BitConstants(ROOT_CONSTANTS, 4, State.Constants, 0);
        List->SetGraphicsRootConstantBufferView(ROOT_CBV, Input + CONSTANTS_AT);
        List->SetGraphicsRootShaderResourceView(ROOT_SRV, Input + RAW_AT);
        List->IASetVertexBuffers(3, 1, &Vertices);
        List->IASetIndexBuffer(&Indices);
        List->SOSetTargets(0, 1, &Output);
    }
    SetPipeline(Test, Case, List);
}

static void Check(INDIRECT_TEST *Test, const INDIRECT_CASE *Case, UINT Number)
{
    const BOOL Compute = Case->Kind == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH;
    const HRESULT Expected = Case->Kind == D3D12_INDIRECT_ARGUMENT_TYPE_DRAW && Case->Arguments & ARG_INDICES ? E_INVALIDARG : S_OK;
    const D3D12_RESOURCE_STATES Written = Compute ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS : D3D12_RESOURCE_STATE_STREAM_OUT;
    const D3D12_GPU_VIRTUAL_ADDRESS Input = Test->Input->GetGPUVirtualAddress();
    ID3D12GraphicsCommandList *List = Test->Context.list, *Bundle = NULL;
    D3D12_INDIRECT_ARGUMENT_DESC Descs[6] = {};
    D3D12_COMMAND_SIGNATURE_DESC Desc = {};
    ID3D12CommandSignature *Signature = NULL;
    static RECORD Wanted[RECORDS];
    UINT Order[5], Count, Size, Wrong = 0, Bad = 0, Command[32];
    UINT *Data;
    RECORD *Records;
    HRESULT hr;

    Count = BuildSignature(Case, Descs, Order);
    Size = BuildCommand(Case, 0, Order, Count, Input, Command);
    Desc.ByteStride = (Size + Case->Padding) * sizeof(UINT);
    Desc.NumArgumentDescs = Count + 1;
    Desc.pArgumentDescs = Descs;
    hr = Test->Context.device->CreateCommandSignature(&Desc, Case->Arguments & (ARG_CONSTANTS | ARG_CBV | ARG_SRV) ? Test->Root : NULL, __uuidof(ID3D12CommandSignature),
                                                      (void **)&Signature);
    ok(hr == Expected, "case %u, kind %u, arguments %#x: signature %#lx\n", Number, Case->Kind, Case->Arguments, hr);
    if (FAILED(hr))
        return;
    hr = Test->Arguments->Map(0, NULL, (void **)&Data);
    ok(hr == S_OK, "case %u: map %#lx\n", Number, hr);
    if (SUCCEEDED(hr))
    {
        memset(Data, 0x21, ARGUMENTS_SIZE);
        for (UINT Index = 0; Index < COMMANDS; Index++)
            BuildCommand(Case, Index, Order, Count, Input, Data + Case->Offset / sizeof(UINT) + Index * (Size + Case->Padding));
        if (Case->Count >= 0)
            Data[(ARGUMENTS_SIZE - 64 + Case->CountOffset) / sizeof(UINT)] = Case->Count;
        Data[ARGUMENTS_SIZE / sizeof(UINT) - 4] = Case->Run == RUN_PREDICATED;
        Data[ARGUMENTS_SIZE / sizeof(UINT) - 3] = 0;
        Test->Arguments->Unmap(0, NULL);
    }
    d3d12_test_transition(List, Test->Filled, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_COPY_DEST);
    List->CopyBufferRegion(Test->Filled, 0, Test->Zero, 0, sizeof(UINT64));
    List->CopyBufferRegion(Test->Output, 0, Test->Zero, 0, OUTPUT_SIZE);
    d3d12_test_transition(List, Test->Output, D3D12_RESOURCE_STATE_COPY_DEST, Written);
    d3d12_test_transition(List, Test->Filled, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_STREAM_OUT);
    SetState(Test, Case, List);
    if (Case->Run == RUN_SKIPPED || Case->Run == RUN_PREDICATED)
        List->SetPredication(Test->Arguments, ARGUMENTS_SIZE - 16, D3D12_PREDICATION_OP_EQUAL_ZERO);
    if (Case->Run == RUN_BUNDLE)
    {
        hr = Test->Context.device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_BUNDLE, Test->BundleAllocator, NULL, __uuidof(ID3D12GraphicsCommandList), (void **)&Bundle);
        ok(hr == S_OK, "case %u: bundle %#lx\n", Number, hr);
        if (SUCCEEDED(hr))
        {
            if (Compute)
                Bundle->SetComputeRootSignature(Test->Root);
            else
                Bundle->SetGraphicsRootSignature(Test->Root);
            SetPipeline(Test, Case, Bundle);
            Bundle->ExecuteIndirect(Signature, Case->MaxCount, Test->Arguments, Case->Offset, NULL, 0);
            hr = Bundle->Close();
            ok(hr == (Case->Arguments ? E_INVALIDARG : S_OK), "case %u, arguments %#x: close the bundle %#lx\n", Number, Case->Arguments, hr);
            if (SUCCEEDED(hr))
                List->ExecuteBundle(Bundle);
            SetPipeline(Test, Case, List);
        }
    }
    else
    {
        List->ExecuteIndirect(Signature, Case->MaxCount, Test->Arguments, Case->Offset, Case->Count < 0 ? NULL : Test->Arguments,
                              Case->Count < 0 ? 0 : ARGUMENTS_SIZE - 64 + Case->CountOffset);
    }
    List->SetPredication(NULL, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
    if (!Compute && !(Case->Arguments & (ARG_CBV | ARG_SRV)))
        List->DrawIndexedInstanced(3, 1, 1, 2, 0);
    d3d12_test_transition(List, Test->Output, Written, D3D12_RESOURCE_STATE_COPY_SOURCE);
    List->CopyBufferRegion(Test->Readback, 0, Test->Output, 0, OUTPUT_SIZE);
    if (d3d12_test_execute(&Test->Context, List, D3D12_TEST_WAIT))
    {
        hr = Test->Readback->Map(0, NULL, (void **)&Records);
        ok(hr == S_OK, "case %u: map %#lx\n", Number, hr);
        if (SUCCEEDED(hr))
        {
            memset(Wanted, 0, sizeof(Wanted));
            Model(Case, Wanted);
            for (UINT Index = 0; Index < RECORDS; Index++)
                if (memcmp(Records[Index], Wanted[Index], RECORD_SIZE) && !Wrong++)
                    Bad = Index;
            ok(!Wrong, "case %u, kind %u, arguments %#x, mixed %u, padding %u, offset %u, %u commands, run %u, count %d at %u: %u wrong, %u: %u %#x %u %#x, expected %u %#x %u %#x\n",
               Number, Case->Kind, Case->Arguments, Case->Mixed, Case->Padding, Case->Offset, Case->MaxCount, Case->Run, Case->Count, Case->CountOffset, Wrong, Bad,
               Records[Bad][0], Records[Bad][1], Records[Bad][2], Records[Bad][3], Wanted[Bad][0], Wanted[Bad][1], Wanted[Bad][2], Wanted[Bad][3]);
            Test->Readback->Unmap(0, NULL);
        }
    }
    if (Bundle)
        Bundle->Release();
    hr = Test->BundleAllocator->Reset();
    ok(hr == S_OK, "case %u: bundle allocator %#lx\n", Number, hr);
    hr = Test->Context.allocator->Reset();
    ok(hr == S_OK, "case %u: allocator %#lx\n", Number, hr);
    hr = List->Reset(Test->Context.allocator, NULL);
    ok(hr == S_OK, "case %u: list %#lx\n", Number, hr);
    Signature->Release();
}

static ID3DBlob *Compile(const char *Source, const char *Profile)
{
    ID3DBlob *Code = NULL;
    const HRESULT hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, "main", Profile, 0, 0, &Code, NULL);

    ok(hr == S_OK, "%s: %#lx\n", Profile, hr);
    return Code;
}

static void CreatePipelines(INDIRECT_TEST *Test)
{
    static const D3D12_INPUT_ELEMENT_DESC Element = { "A", 0, DXGI_FORMAT_R32_UINT, 3, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 };
    static const D3D12_SO_DECLARATION_ENTRY Entry = { 0, "V", 0, 0, 4, 0 };
    static const UINT Stride = RECORD_SIZE;
    ID3DBlob *Vertex = Compile(DrawShader, "vs_5_0"), *Compute = Compile(DispatchShader, "cs_5_0");
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
    D3D12_COMPUTE_PIPELINE_STATE_DESC ComputeDesc = {};
    HRESULT hr;

    if (Vertex)
    {
        Desc.pRootSignature = Test->Root;
        Desc.VS = { Vertex->GetBufferPointer(), Vertex->GetBufferSize() };
        Desc.StreamOutput = { &Entry, 1, &Stride, 1, D3D12_SO_NO_RASTERIZED_STREAM };
        Desc.InputLayout = { &Element, 1 };
        Desc.SampleMask = ~0u;
        Desc.SampleDesc.Count = 1;
        Desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
        Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        hr = Test->Context.device->CreateGraphicsPipelineState(&Desc, __uuidof(ID3D12PipelineState), (void **)&Test->Draw);
        ok(hr == S_OK, "draw pipeline: %#lx\n", hr);
        Vertex->Release();
    }
    if (Compute)
    {
        ComputeDesc.pRootSignature = Test->Root;
        ComputeDesc.CS = { Compute->GetBufferPointer(), Compute->GetBufferSize() };
        hr = Test->Context.device->CreateComputePipelineState(&ComputeDesc, __uuidof(ID3D12PipelineState), (void **)&Test->Dispatch);
        ok(hr == S_OK, "dispatch pipeline: %#lx\n", hr);
        Compute->Release();
    }
}

static BOOL Init(INDIRECT_TEST *Test)
{
    D3D12_ROOT_PARAMETER Parameters[ROOT_COUNT] = {};
    const D3D12_ROOT_SIGNATURE_DESC Desc = { ARRAYSIZE(Parameters), Parameters, 0, NULL,
                                             D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT | D3D12_ROOT_SIGNATURE_FLAG_ALLOW_STREAM_OUTPUT };
    ID3DBlob *Blob = NULL;
    BYTE *Data;
    HRESULT hr;

    if (!d3d12_test_init(&Test->Context))
        return FALSE;
    Parameters[ROOT_CONSTANTS].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    Parameters[ROOT_CONSTANTS].Constants.Num32BitValues = 4;
    Parameters[ROOT_CBV].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
    Parameters[ROOT_CBV].Descriptor.ShaderRegister = 1;
    Parameters[ROOT_SRV].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
    Parameters[ROOT_UAV].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    hr = D3D12SerializeRootSignature(&Desc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL);
    ok(hr == S_OK, "root signature blob: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    hr = Test->Context.device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&Test->Root);
    ok(hr == S_OK, "root signature: %#lx\n", hr);
    Blob->Release();
    if (FAILED(hr))
        return FALSE;
    CreatePipelines(Test);
    Test->Input = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, INPUT_SIZE, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    Test->Arguments = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, ARGUMENTS_SIZE, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    Test->Zero = CreateBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, OUTPUT_SIZE, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    Test->Output = CreateBuffer(Test, D3D12_HEAP_TYPE_DEFAULT, OUTPUT_SIZE, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    Test->Filled = CreateBuffer(Test, D3D12_HEAP_TYPE_DEFAULT, 256, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_NONE);
    Test->Readback = CreateBuffer(Test, D3D12_HEAP_TYPE_READBACK, OUTPUT_SIZE, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    hr = Test->Context.device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_BUNDLE, __uuidof(ID3D12CommandAllocator), (void **)&Test->BundleAllocator);
    ok(hr == S_OK, "bundle allocator: %#lx\n", hr);
    if (!Test->Draw || !Test->Dispatch || !Test->Input || !Test->Arguments || !Test->Zero || !Test->Output || !Test->Filled || !Test->Readback || !Test->BundleAllocator)
        return FALSE;
    hr = Test->Input->Map(0, NULL, (void **)&Data);
    ok(hr == S_OK, "map: %#lx\n", hr);
    if (FAILED(hr))
        return FALSE;
    memset(Data, 0, INPUT_SIZE);
    for (UINT Index = 0; Index < VERTEX_COUNT; Index++)
        ((UINT *)(Data + VERTICES_AT))[Index] = 5000 + Index;
    for (UINT Index = 0; Index < INDEX_COUNT; Index++)
    {
        ((USHORT *)(Data + SHORT_INDICES_AT))[Index] = (USHORT)ShortIndex(Index);
        ((UINT *)(Data + LONG_INDICES_AT))[Index] = LongIndex(Index);
        ((UINT *)(Data + RAW_AT))[Index] = 900 + Index;
    }
    for (UINT Index = 0; Index < (RAW_AT - CONSTANTS_AT) / 256; Index++)
        *(UINT *)(Data + CONSTANTS_AT + Index * 256) = 100 + Index;
    Test->Input->Unmap(0, NULL);
    return TRUE;
}

START_TEST(indirect_args)
{
    static const UINT Kinds[] = { D3D12_INDIRECT_ARGUMENT_TYPE_DRAW, D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED, D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH };
    static const struct
    {
        UINT Padding, Offset, MaxCount, Run;
        INT Count;
        UINT CountOffset;
    } Shapes[] =
    {
        { 0, 0, COMMANDS, RUN_DIRECT, -1, 0 }, { 0, 4, 1, RUN_DIRECT, -1, 0 }, { 1, 20, COMMANDS, RUN_DIRECT, -1, 0 }, { 9, 0, 4, RUN_DIRECT, 2, 0 }, { 0, 8, 4, RUN_DIRECT, 0, 4 },
        { 2, 0, 4, RUN_DIRECT, 100, 12 }, { 0, 0, 5, RUN_DIRECT, 0x7fffffff, 4 }, { 0, 12, 0, RUN_DIRECT, -1, 0 }, { 3, 4, COMMANDS, RUN_BUNDLE, -1, 0 },
        { 0, 0, 4, RUN_SKIPPED, -1, 0 }, { 0, 0, 4, RUN_PREDICATED, 3, 8 },
    };
    INDIRECT_TEST Test = {};
    BOOL Quirks;
    UINT Number = 0;

    if (Init(&Test))
    {
        Quirks = !is_reactos() && d3d12_test_is_software(Test.Context.device);
        for (UINT Kind = 0; Kind < ARRAYSIZE(Kinds); Kind++)
        {
            for (UINT Arguments = 0; Arguments <= ARG_ALL; Arguments++)
            {
                /* The dispatches tell their results apart by a constant. */
                if (Kinds[Kind] == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH && (Arguments & (ARG_VERTICES | ARG_INDICES) || !(Arguments & ARG_CONSTANTS)))
                    continue;
                /* Windows' software adapter ignores the root views of a dispatch. */
                if (Kinds[Kind] == D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH && Arguments & (ARG_CBV | ARG_SRV) && Quirks)
                    continue;
                for (UINT Shape = 0; Shape < ARRAYSIZE(Shapes); Shape++)
                {
                    const INDIRECT_CASE Case = { Kinds[Kind], Arguments, (Shape + Arguments) % 2, Shapes[Shape].Padding, Shapes[Shape].Offset, Shapes[Shape].MaxCount,
                                                 Shapes[Shape].Run, Shapes[Shape].Count, Shapes[Shape].CountOffset };

                    Check(&Test, &Case, Number++);
                }
            }
        }
        ok(Test.Context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Context.device->GetDeviceRemovedReason());
    }
    if (Test.BundleAllocator)
        Test.BundleAllocator->Release();
    if (Test.Readback)
        Test.Readback->Release();
    if (Test.Filled)
        Test.Filled->Release();
    if (Test.Output)
        Test.Output->Release();
    if (Test.Zero)
        Test.Zero->Release();
    if (Test.Arguments)
        Test.Arguments->Release();
    if (Test.Input)
        Test.Input->Release();
    if (Test.Dispatch)
        Test.Dispatch->Release();
    if (Test.Draw)
        Test.Draw->Release();
    if (Test.Root)
        Test.Root->Release();
    d3d12_test_destroy(&Test.Context);
}
