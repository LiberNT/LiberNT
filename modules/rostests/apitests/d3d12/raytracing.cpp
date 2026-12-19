/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Acceleration structures, rays traced by a compute shader and by a raytracing pipeline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include "raytracing.h"
#include <math.h>

#define GRID 8u
#define RECORD_SIZE 64u
#define INSTANCE_COUNT 2u
#define TRIANGLE_COUNT 2u

struct RAY_HIT
{
    UINT Kind;
    UINT Instance;
    UINT Primitive;
    FLOAT Distance;
};

struct RAY_INSTANCE
{
    UINT Id;
    FLOAT OffsetX;
    FLOAT OffsetZ;
    UINT Tag;
};

struct RAY_TEST
{
    struct d3d12_test_context Context;
    ID3D12Device5 *Device;
    ID3D12GraphicsCommandList4 *List;
    ID3D12Resource *Upload;
    ID3D12Resource *Scratch;
    ID3D12Resource *Bottom;
    ID3D12Resource *Top;
    ID3D12Resource *Hits;
    ID3D12Resource *Readback;
    ID3D12RootSignature *Signature;
    ID3D12PipelineState *Inline;
    UINT64 TopSize;
    UINT Tier;
};

struct RAY_UPLOAD
{
    FLOAT Vertices[TRIANGLE_COUNT * 3][3];
    BYTE Padding[256 - sizeof(FLOAT) * TRIANGLE_COUNT * 9];
    D3D12_RAYTRACING_INSTANCE_DESC Instances[INSTANCE_COUNT];
    BYTE InstancePadding[256 - sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * INSTANCE_COUNT];
    BYTE Records[8][RECORD_SIZE];
    D3D12_DISPATCH_RAYS_DESC Rays;
};

C_ASSERT(FIELD_OFFSET(RAY_UPLOAD, Instances) == 256);
C_ASSERT(FIELD_OFFSET(RAY_UPLOAD, Records) == 512);

static const FLOAT Triangles[TRIANGLE_COUNT * 3][3] =
{
    { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.06f, 0.0f }, { 1.06f, 0.0f, 0.0f },
    { 1.2f, 1.2f, 0.0f }, { 1.2f, 0.45f, 0.0f }, { 0.45f, 1.2f, 0.0f },
};

static const RAY_INSTANCE Instances[INSTANCE_COUNT] = { { 7, 0.0f, 0.0f, 11 }, { 9, -0.5f, 2.0f, 22 } };

static BOOL PointInside(UINT Triangle, FLOAT X, FLOAT Y)
{
    const FLOAT (*Corner)[3] = &Triangles[Triangle * 3];
    UINT Positive = 0;

    for (UINT i = 0; i < 3; ++i)
    {
        const FLOAT *A = Corner[i], *B = Corner[(i + 1) % 3];

        if ((B[0] - A[0]) * (Y - A[1]) - (B[1] - A[1]) * (X - A[0]) > 0.0f)
            ++Positive;
    }
    return !Positive || Positive == 3;
}

static void PredictHit(UINT X, UINT Y, BOOL SkipSecond, RAY_HIT *Hit, UINT *Tag)
{
    const FLOAT PointX = (X + 0.5f) / GRID, PointY = (Y + 0.5f) / GRID;

    ZeroMemory(Hit, sizeof(*Hit));
    *Tag = 0;
    for (UINT i = 0; i < INSTANCE_COUNT; ++i)
    {
        for (UINT Triangle = 0; Triangle < (SkipSecond ? 1 : TRIANGLE_COUNT); ++Triangle)
        {
            if (!PointInside(Triangle, PointX - Instances[i].OffsetX, PointY))
                continue;
            Hit->Kind = 1;
            Hit->Instance = Instances[i].Id;
            Hit->Primitive = Triangle;
            Hit->Distance = 1.0f + Instances[i].OffsetZ;
            *Tag = Instances[i].Tag;
            return;
        }
    }
}

static ID3D12Resource *CreateBuffer(ID3D12Device *Device, UINT64 Size, D3D12_HEAP_TYPE Type, D3D12_RESOURCE_FLAGS Flags, D3D12_RESOURCE_STATES State)
{
    D3D12_HEAP_PROPERTIES Heap = {};
    D3D12_RESOURCE_DESC Desc = {};
    ID3D12Resource *Resource = NULL;
    HRESULT Hr;

    Heap.Type = Type;
    Desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    Desc.Width = Size;
    Desc.Height = 1;
    Desc.DepthOrArraySize = 1;
    Desc.MipLevels = 1;
    Desc.SampleDesc.Count = 1;
    Desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    Desc.Flags = Flags;
    Hr = Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, State, NULL, __uuidof(ID3D12Resource), reinterpret_cast<void **>(&Resource));
    ok(Hr == S_OK, "buffer of %I64u bytes: %#lx\n", Size, Hr);
    return Resource;
}

static void AccessBarrier(ID3D12GraphicsCommandList *List, ID3D12Resource *Resource)
{
    D3D12_RESOURCE_BARRIER Barrier = {};

    Barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    Barrier.UAV.pResource = Resource;
    List->ResourceBarrier(1, &Barrier);
}

static BOOL BuildScene(RAY_TEST *Test)
{
    const D3D12_RESOURCE_STATES StructureState = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    const D3D12_RESOURCE_FLAGS Access = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO BottomInfo = {}, TopInfo = {};
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC Build = {};
    D3D12_RAYTRACING_GEOMETRY_DESC Geometry = {};
    D3D12_GPU_VIRTUAL_ADDRESS Upload;
    RAY_UPLOAD *Data = NULL;

    Test->Upload = CreateBuffer(Test->Device, sizeof(RAY_UPLOAD), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
    if (!Test->Upload || FAILED(Test->Upload->Map(0, NULL, reinterpret_cast<void **>(&Data))))
        return FALSE;
    Upload = Test->Upload->GetGPUVirtualAddress();
    CopyMemory(Data->Vertices, Triangles, sizeof(Triangles));
    Geometry.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES;
    Geometry.Triangles.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT;
    Geometry.Triangles.VertexCount = TRIANGLE_COUNT * 3;
    Geometry.Triangles.VertexBuffer.StartAddress = Upload;
    Geometry.Triangles.VertexBuffer.StrideInBytes = sizeof(Triangles[0]);
    Build.Inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_COMPACTION;
    Build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    Build.Inputs.NumDescs = 1;
    Build.Inputs.pGeometryDescs = &Geometry;
    Test->Device->GetRaytracingAccelerationStructurePrebuildInfo(&Build.Inputs, &BottomInfo);
    ok(BottomInfo.ResultDataMaxSizeInBytes && BottomInfo.ScratchDataSizeInBytes, "bottom level: %I64u bytes, scratch %I64u\n",
       BottomInfo.ResultDataMaxSizeInBytes, BottomInfo.ScratchDataSizeInBytes);
    Build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    Build.Inputs.NumDescs = INSTANCE_COUNT;
    Build.Inputs.InstanceDescs = Upload + FIELD_OFFSET(RAY_UPLOAD, Instances);
    Test->Device->GetRaytracingAccelerationStructurePrebuildInfo(&Build.Inputs, &TopInfo);
    ok(TopInfo.ResultDataMaxSizeInBytes && TopInfo.ScratchDataSizeInBytes, "top level: %I64u bytes, scratch %I64u\n",
       TopInfo.ResultDataMaxSizeInBytes, TopInfo.ScratchDataSizeInBytes);
    if (!BottomInfo.ResultDataMaxSizeInBytes || !TopInfo.ResultDataMaxSizeInBytes)
        return FALSE;
    Test->TopSize = TopInfo.ResultDataMaxSizeInBytes;
    Test->Bottom = CreateBuffer(Test->Device, BottomInfo.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, Access, StructureState);
    Test->Top = CreateBuffer(Test->Device, TopInfo.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, Access, StructureState);
    Test->Scratch = CreateBuffer(Test->Device, max(BottomInfo.ScratchDataSizeInBytes, TopInfo.ScratchDataSizeInBytes), D3D12_HEAP_TYPE_DEFAULT, Access,
                                 D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    Test->Hits = CreateBuffer(Test->Device, GRID * GRID * sizeof(RAY_HIT), D3D12_HEAP_TYPE_DEFAULT, Access, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    Test->Readback = CreateBuffer(Test->Device, GRID * GRID * sizeof(RAY_HIT), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!Test->Bottom || !Test->Top || !Test->Scratch || !Test->Hits || !Test->Readback)
        return FALSE;
    for (UINT i = 0; i < INSTANCE_COUNT; ++i)
    {
        D3D12_RAYTRACING_INSTANCE_DESC *Instance = &Data->Instances[i];

        ZeroMemory(Instance, sizeof(*Instance));
        Instance->Transform[0][0] = Instance->Transform[1][1] = Instance->Transform[2][2] = 1.0f;
        Instance->Transform[0][3] = Instances[i].OffsetX;
        Instance->Transform[2][3] = Instances[i].OffsetZ;
        Instance->InstanceID = Instances[i].Id;
        Instance->InstanceMask = 0xff;
        Instance->InstanceContributionToHitGroupIndex = i;
        Instance->AccelerationStructure = Test->Bottom->GetGPUVirtualAddress();
    }
    Test->Upload->Unmap(0, NULL);

    Test->Context.allocator->Reset();
    Test->List->Reset(Test->Context.allocator, NULL);
    Build.ScratchAccelerationStructureData = Test->Scratch->GetGPUVirtualAddress();
    Build.DestAccelerationStructureData = Test->Bottom->GetGPUVirtualAddress();
    Build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
    Build.Inputs.NumDescs = 1;
    Build.Inputs.pGeometryDescs = &Geometry;
    Test->List->BuildRaytracingAccelerationStructure(&Build, 0, NULL);
    AccessBarrier(Test->List, NULL);
    Build.DestAccelerationStructureData = Test->Top->GetGPUVirtualAddress();
    Build.Inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
    Build.Inputs.NumDescs = INSTANCE_COUNT;
    Build.Inputs.InstanceDescs = Upload + FIELD_OFFSET(RAY_UPLOAD, Instances);
    Test->List->BuildRaytracingAccelerationStructure(&Build, 0, NULL);
    AccessBarrier(Test->List, NULL);
    return d3d12_test_execute(&Test->Context, Test->List, D3D12_TEST_WAIT);
}

static void CheckHits(RAY_TEST *Test, BOOL Pipeline, const char *What)
{
    const RAY_HIT *Data = NULL;
    UINT Wrong = 0;
    HRESULT Hr;

    AccessBarrier(Test->List, Test->Hits);
    d3d12_test_transition(Test->List, Test->Hits, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    Test->List->CopyResource(Test->Readback, Test->Hits);
    d3d12_test_transition(Test->List, Test->Hits, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    ok(d3d12_test_execute(&Test->Context, Test->List, D3D12_TEST_WAIT), "%s: the rays did not complete\n", What);
    Hr = Test->Readback->Map(0, NULL, reinterpret_cast<void **>(const_cast<RAY_HIT **>(&Data)));
    ok(Hr == S_OK, "%s: Map %#lx\n", What, Hr);
    if (FAILED(Hr))
        return;
    for (UINT i = 0; i < GRID * GRID; ++i)
    {
        RAY_HIT Expected;
        UINT Tag;

        PredictHit(i % GRID, i / GRID, Pipeline, &Expected, &Tag);
        if (Pipeline)
            Expected.Kind = 1000 + (Expected.Kind ? Tag : 100);
        if (Data[i].Kind == Expected.Kind && Data[i].Instance == Expected.Instance && Data[i].Primitive == Expected.Primitive
            && fabsf(Data[i].Distance - Expected.Distance) < 0.001f)
            continue;
        if (!Wrong++)
            trace("%s: ray %u: kind %u, instance %u, primitive %u, distance %.3f, expected %u, %u, %u, %.3f\n", What, i, Data[i].Kind, Data[i].Instance,
                  Data[i].Primitive, Data[i].Distance, Expected.Kind, Expected.Instance, Expected.Primitive, Expected.Distance);
    }
    ok(!Wrong, "%s: %u wrong rays\n", What, Wrong);
    Test->Readback->Unmap(0, NULL);
}

static void TraceInline(RAY_TEST *Test, ID3D12Resource *Top, const char *What)
{
    Test->Context.allocator->Reset();
    Test->List->Reset(Test->Context.allocator, Test->Inline);
    Test->List->SetComputeRootSignature(Test->Signature);
    Test->List->SetComputeRootShaderResourceView(0, Top->GetGPUVirtualAddress());
    Test->List->SetComputeRootUnorderedAccessView(1, Test->Hits->GetGPUVirtualAddress());
    Test->List->Dispatch(1, 1, 1);
    CheckHits(Test, FALSE, What);
}

static ID3D12PipelineState *CreateInlinePipeline(RAY_TEST *Test, ID3D12RootSignature *Signature, HRESULT Expected, const char *What)
{
    D3D12_COMPUTE_PIPELINE_STATE_DESC Desc = {};
    ID3D12PipelineState *Pipeline = NULL;
    HRESULT Hr;

    Desc.pRootSignature = Signature;
    Desc.CS.pShaderBytecode = inline_rays_code;
    Desc.CS.BytecodeLength = sizeof(inline_rays_code);
    Hr = Test->Device->CreateComputePipelineState(&Desc, __uuidof(ID3D12PipelineState), reinterpret_cast<void **>(&Pipeline));
    ok(Hr == Expected, "%s: %#lx, expected %#lx\n", What, Hr, Expected);
    return Pipeline;
}

static BOOL ReadBuffer(RAY_TEST *Test, ID3D12Resource *Source, void *Data, SIZE_T Size, const char *What)
{
    const void *Mapped = NULL;
    BOOL Done;

    Test->List->CopyBufferRegion(Test->Readback, 0, Source, 0, Size);
    Done = d3d12_test_execute(&Test->Context, Test->List, D3D12_TEST_WAIT);
    ok(Done, "%s: the copy did not complete\n", What);
    if (!Done || FAILED(Test->Readback->Map(0, NULL, const_cast<void **>(&Mapped))))
        return FALSE;
    CopyMemory(Data, Mapped, Size);
    Test->Readback->Unmap(0, NULL);
    return TRUE;
}

struct RAY_SIZES
{
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE_DESC Compacted[2];
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_SERIALIZATION_DESC Serialized;
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_CURRENT_SIZE_DESC Current;
};

static void TestCopies(RAY_TEST *Test)
{
    const D3D12_RESOURCE_STATES StructureState = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    const D3D12_RESOURCE_FLAGS Access = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
    const D3D12_GPU_VIRTUAL_ADDRESS Sources[] = { Test->Top->GetGPUVirtualAddress(), Test->Bottom->GetGPUVirtualAddress() };
    ID3D12Resource *Info = CreateBuffer(Test->Device, sizeof(RAY_SIZES), D3D12_HEAP_TYPE_DEFAULT, Access, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    ID3D12Resource *Clone = CreateBuffer(Test->Device, Test->TopSize, D3D12_HEAP_TYPE_DEFAULT, Access, StructureState);
    ID3D12Resource *Compact = NULL, *Serialized = NULL, *Restored = NULL;
    D3D12_SERIALIZED_RAYTRACING_ACCELERATION_STRUCTURE_HEADER Header = {};
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_DESC Wanted = {};
    D3D12_DRIVER_MATCHING_IDENTIFIER_STATUS Status;
    RAY_SIZES Sizes = {};

    if (!Info || !Clone)
        return;
    Test->Context.allocator->Reset();
    Test->List->Reset(Test->Context.allocator, NULL);
    Wanted.DestBuffer = Info->GetGPUVirtualAddress();
    Wanted.InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_COMPACTED_SIZE;
    Test->List->EmitRaytracingAccelerationStructurePostbuildInfo(&Wanted, _countof(Sources), Sources);
    Wanted.DestBuffer = Info->GetGPUVirtualAddress() + FIELD_OFFSET(RAY_SIZES, Serialized);
    Wanted.InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_SERIALIZATION;
    Test->List->EmitRaytracingAccelerationStructurePostbuildInfo(&Wanted, 1, Sources);
    Wanted.DestBuffer = Info->GetGPUVirtualAddress() + FIELD_OFFSET(RAY_SIZES, Current);
    Wanted.InfoType = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_POSTBUILD_INFO_CURRENT_SIZE;
    Test->List->EmitRaytracingAccelerationStructurePostbuildInfo(&Wanted, 1, Sources);
    Test->List->CopyRaytracingAccelerationStructure(Clone->GetGPUVirtualAddress(), Sources[0], D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_CLONE);
    AccessBarrier(Test->List, NULL);
    d3d12_test_transition(Test->List, Info, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    if (ReadBuffer(Test, Info, &Sizes, sizeof(Sizes), "sizes"))
    {
        ok(Sizes.Compacted[0].CompactedSizeInBytes && Sizes.Compacted[0].CompactedSizeInBytes <= Test->TopSize, "compacted top: %I64u of %I64u\n",
           Sizes.Compacted[0].CompactedSizeInBytes, Test->TopSize);
        ok(Sizes.Compacted[1].CompactedSizeInBytes != 0, "compacted bottom: 0\n");
        ok(Sizes.Current.CurrentSizeInBytes && Sizes.Current.CurrentSizeInBytes <= Test->TopSize, "current top: %I64u of %I64u\n",
           Sizes.Current.CurrentSizeInBytes, Test->TopSize);
        ok(Sizes.Serialized.SerializedSizeInBytes > sizeof(Header), "serialized top: %I64u\n", Sizes.Serialized.SerializedSizeInBytes);
        ok(Sizes.Serialized.NumBottomLevelAccelerationStructurePointers == INSTANCE_COUNT, "%I64u bottom level pointers\n",
           Sizes.Serialized.NumBottomLevelAccelerationStructurePointers);
        TraceInline(Test, Clone, "clone");
    }
    if (Sizes.Compacted[0].CompactedSizeInBytes && Sizes.Serialized.SerializedSizeInBytes > sizeof(Header))
    {
        Compact = CreateBuffer(Test->Device, Sizes.Compacted[0].CompactedSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, Access, StructureState);
        Serialized = CreateBuffer(Test->Device, Sizes.Serialized.SerializedSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, Access, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    }
    if (Compact && Serialized)
    {
        Test->Context.allocator->Reset();
        Test->List->Reset(Test->Context.allocator, NULL);
        Test->List->CopyRaytracingAccelerationStructure(Compact->GetGPUVirtualAddress(), Sources[0], D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_COMPACT);
        Test->List->CopyRaytracingAccelerationStructure(Serialized->GetGPUVirtualAddress(), Sources[0], D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_SERIALIZE);
        AccessBarrier(Test->List, NULL);
        d3d12_test_transition(Test->List, Serialized, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        if (ReadBuffer(Test, Serialized, &Header, sizeof(Header), "header"))
        {
            ok(Header.SerializedSizeInBytesIncludingHeader == Sizes.Serialized.SerializedSizeInBytes, "header: %I64u bytes, expected %I64u\n",
               Header.SerializedSizeInBytesIncludingHeader, Sizes.Serialized.SerializedSizeInBytes);
            ok(Header.DeserializedSizeInBytes != 0, "header: nothing to restore\n");
            ok(Header.NumBottomLevelAccelerationStructurePointersAfterHeader == INSTANCE_COUNT, "header: %I64u pointers\n",
               Header.NumBottomLevelAccelerationStructurePointersAfterHeader);
            Status = Test->Device->CheckDriverMatchingIdentifier(D3D12_SERIALIZED_DATA_RAYTRACING_ACCELERATION_STRUCTURE, &Header.DriverMatchingIdentifier);
            ok(Status == D3D12_DRIVER_MATCHING_IDENTIFIER_COMPATIBLE_WITH_DEVICE, "own identifier: %d\n", Status);
            TraceInline(Test, Compact, "compact");
        }
    }
    if (Header.DeserializedSizeInBytes)
        Restored = CreateBuffer(Test->Device, Header.DeserializedSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, Access, StructureState);
    if (Restored)
    {
        Test->Context.allocator->Reset();
        Test->List->Reset(Test->Context.allocator, NULL);
        d3d12_test_transition(Test->List, Serialized, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        Test->List->CopyRaytracingAccelerationStructure(Restored->GetGPUVirtualAddress(), Serialized->GetGPUVirtualAddress(),
                                                        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_COPY_MODE_DESERIALIZE);
        AccessBarrier(Test->List, NULL);
        ok(d3d12_test_execute(&Test->Context, Test->List, D3D12_TEST_WAIT), "the structure was not restored\n");
        TraceInline(Test, Restored, "restored");
    }
    IUnknown *const Objects[] = { Info, Clone, Compact, Serialized, Restored };
    for (UINT i = 0; i < _countof(Objects); ++i)
        if (Objects[i])
            Objects[i]->Release();
}

static void TestView(RAY_TEST *Test)
{
    D3D12_SHADER_RESOURCE_VIEW_DESC View = {};
    D3D12_DESCRIPTOR_HEAP_DESC HeapDesc = {};
    D3D12_ROOT_SIGNATURE_DESC Desc = {};
    D3D12_DESCRIPTOR_RANGE Range = {};
    D3D12_ROOT_PARAMETER Parameters[2] = {};
    ID3D12PipelineState *Pipeline = NULL;
    ID3D12RootSignature *Signature = NULL;
    ID3D12DescriptorHeap *Heap = NULL;
    ID3DBlob *Blob = NULL;
    HRESULT Hr;

    Range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    Range.NumDescriptors = 1;
    Parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    Parameters[0].DescriptorTable.NumDescriptorRanges = 1;
    Parameters[0].DescriptorTable.pDescriptorRanges = &Range;
    Parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV;
    Desc.NumParameters = _countof(Parameters);
    Desc.pParameters = Parameters;
    Hr = D3D12SerializeRootSignature(&Desc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL);
    ok(Hr == S_OK, "table signature blob: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    Hr = Test->Device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&Signature));
    ok(Hr == S_OK, "table signature: %#lx\n", Hr);
    Blob->Release();
    HeapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    HeapDesc.NumDescriptors = 1;
    HeapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    Hr = Test->Device->CreateDescriptorHeap(&HeapDesc, __uuidof(ID3D12DescriptorHeap), reinterpret_cast<void **>(&Heap));
    ok(Hr == S_OK, "descriptor heap: %#lx\n", Hr);
    if (Signature && Heap && (Pipeline = CreateInlinePipeline(Test, Signature, S_OK, "pipeline with a table")))
    {
        View.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE;
        View.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        View.RaytracingAccelerationStructure.Location = Test->Top->GetGPUVirtualAddress();
        Test->Device->CreateShaderResourceView(NULL, &View, Heap->GetCPUDescriptorHandleForHeapStart());
        Test->Context.allocator->Reset();
        Test->List->Reset(Test->Context.allocator, Pipeline);
        Test->List->SetDescriptorHeaps(1, &Heap);
        Test->List->SetComputeRootSignature(Signature);
        Test->List->SetComputeRootDescriptorTable(0, Heap->GetGPUDescriptorHandleForHeapStart());
        Test->List->SetComputeRootUnorderedAccessView(1, Test->Hits->GetGPUVirtualAddress());
        Test->List->Dispatch(1, 1, 1);
        CheckHits(Test, FALSE, "view");
        Pipeline->Release();
    }
    if (Heap)
        Heap->Release();
    if (Signature)
        Signature->Release();
}

static void TestIndirect(RAY_TEST *Test, ID3D12StateObject *Object)
{
    D3D12_INDIRECT_ARGUMENT_DESC Argument = { D3D12_INDIRECT_ARGUMENT_TYPE_DISPATCH_RAYS };
    D3D12_COMMAND_SIGNATURE_DESC Desc = { sizeof(D3D12_DISPATCH_RAYS_DESC), 1, &Argument };
    const HRESULT Expected = Test->Tier >= D3D12_RAYTRACING_TIER_1_1 ? S_OK : E_INVALIDARG;
    ID3D12CommandSignature *Commands = NULL, *Short = NULL;
    HRESULT Hr;

    Hr = Test->Device->CreateCommandSignature(&Desc, NULL, __uuidof(ID3D12CommandSignature), reinterpret_cast<void **>(&Commands));
    ok(Hr == Expected, "command signature: %#lx, expected %#lx\n", Hr, Expected);
    Desc.ByteStride -= sizeof(UINT);
    Hr = Test->Device->CreateCommandSignature(&Desc, NULL, __uuidof(ID3D12CommandSignature), reinterpret_cast<void **>(&Short));
    ok(Hr == E_INVALIDARG, "short stride: %#lx\n", Hr);
    if (Short)
        Short->Release();
    if (!Commands)
        return;
    Test->Context.allocator->Reset();
    Test->List->Reset(Test->Context.allocator, NULL);
    Test->List->SetComputeRootSignature(Test->Signature);
    Test->List->SetComputeRootShaderResourceView(0, Test->Top->GetGPUVirtualAddress());
    Test->List->SetComputeRootUnorderedAccessView(1, Test->Hits->GetGPUVirtualAddress());
    Test->List->SetPipelineState1(Object);
    Test->List->ExecuteIndirect(Commands, 1, Test->Upload, FIELD_OFFSET(RAY_UPLOAD, Rays), NULL, 0);
    CheckHits(Test, TRUE, "indirect");
    Commands->Release();
}

static void TestBundle(RAY_TEST *Test, ID3D12StateObject *Object, const D3D12_DISPATCH_RAYS_DESC *Rays)
{
    ID3D12CommandAllocator *Allocator = NULL;
    ID3D12GraphicsCommandList4 *Bundle = NULL;
    HRESULT Hr;

    Hr = Test->Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_BUNDLE, __uuidof(ID3D12CommandAllocator), reinterpret_cast<void **>(&Allocator));
    ok(Hr == S_OK, "bundle allocator: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    Hr = Test->Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_BUNDLE, Allocator, NULL, __uuidof(ID3D12GraphicsCommandList4), reinterpret_cast<void **>(&Bundle));
    ok(Hr == S_OK, "bundle: %#lx\n", Hr);
    if (Bundle)
    {
        Bundle->SetComputeRootSignature(Test->Signature);
        Bundle->SetPipelineState1(Object);
        Bundle->DispatchRays(Rays);
        Hr = Bundle->Close();
        ok(Hr == S_OK, "bundle: Close %#lx\n", Hr);
        Test->Context.allocator->Reset();
        Test->List->Reset(Test->Context.allocator, NULL);
        Test->List->SetComputeRootSignature(Test->Signature);
        Test->List->SetComputeRootShaderResourceView(0, Test->Top->GetGPUVirtualAddress());
        Test->List->SetComputeRootUnorderedAccessView(1, Test->Hits->GetGPUVirtualAddress());
        if (SUCCEEDED(Hr))
            Test->List->ExecuteBundle(Bundle);
        CheckHits(Test, TRUE, "bundle");
        Bundle->Release();
    }
    Allocator->Release();
}

static void CheckStructureBuffer(RAY_TEST *Test, D3D12_HEAP_TYPE Type, D3D12_RESOURCE_FLAGS Flags, const char *What)
{
    D3D12_HEAP_PROPERTIES Heap = {};
    D3D12_RESOURCE_DESC Desc = Test->Top->GetDesc();
    ID3D12Resource *Resource = NULL;
    HRESULT Hr;

    Heap.Type = Type;
    Desc.Flags = Flags;
    Hr = Test->Device->CreateCommittedResource(&Heap, D3D12_HEAP_FLAG_NONE, &Desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, NULL,
                                               __uuidof(ID3D12Resource), reinterpret_cast<void **>(&Resource));
    ok(Hr == E_INVALIDARG, "%s: %#lx\n", What, Hr);
    if (Resource)
        Resource->Release();
}

static void CheckTransition(RAY_TEST *Test, ID3D12Resource *Resource, D3D12_RESOURCE_STATES Before, D3D12_RESOURCE_STATES After, const char *What)
{
    ID3D12CommandAllocator *Allocator = NULL;
    ID3D12GraphicsCommandList *List = NULL;
    HRESULT Hr;

    Hr = Test->Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, __uuidof(ID3D12CommandAllocator), reinterpret_cast<void **>(&Allocator));
    ok(Hr == S_OK, "%s: allocator %#lx\n", What, Hr);
    if (FAILED(Hr))
        return;
    Hr = Test->Device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, Allocator, NULL, __uuidof(ID3D12GraphicsCommandList), reinterpret_cast<void **>(&List));
    ok(Hr == S_OK, "%s: list %#lx\n", What, Hr);
    if (List)
    {
        d3d12_test_transition(List, Resource, Before, After);
        Hr = List->Close();
        ok(Hr == E_INVALIDARG, "%s: Close %#lx\n", What, Hr);
        List->Release();
    }
    Allocator->Release();
}

static void TestRefusals(RAY_TEST *Test, ID3D12RootSignature *LocalSignature)
{
    const D3D12_RESOURCE_STATES StructureState = D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE;
    ID3D12PipelineState *Pipeline = CreateInlinePipeline(Test, LocalSignature, E_INVALIDARG, "pipeline with a local signature");

    if (Pipeline)
        Pipeline->Release();
    CheckStructureBuffer(Test, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_NONE, "structure without unordered access");
    CheckStructureBuffer(Test, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, "structure in an upload heap");
    CheckTransition(Test, Test->Top, StructureState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, "structure to unordered access");
    CheckTransition(Test, Test->Hits, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, StructureState, "unordered access to structure");
    CheckTransition(Test, Test->Hits, StructureState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, "another buffer back");
}

static ID3D12RootSignature *CreateLocalSignature(ID3D12Device *Device)
{
    D3D12_ROOT_SIGNATURE_DESC Desc = {};
    ID3D12RootSignature *Signature = NULL;
    D3D12_ROOT_PARAMETER Parameter = {};
    ID3DBlob *Blob = NULL;
    HRESULT Hr;

    Parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    Parameter.Constants.RegisterSpace = 1;
    Parameter.Constants.Num32BitValues = 1;
    Desc.NumParameters = 1;
    Desc.pParameters = &Parameter;
    Desc.Flags = D3D12_ROOT_SIGNATURE_FLAG_LOCAL_ROOT_SIGNATURE;
    Hr = D3D12SerializeRootSignature(&Desc, D3D_ROOT_SIGNATURE_VERSION_1, &Blob, NULL);
    ok(Hr == S_OK, "local signature blob: %#lx\n", Hr);
    if (FAILED(Hr))
        return NULL;
    Hr = Device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&Signature));
    ok(Hr == S_OK, "local signature: %#lx\n", Hr);
    Blob->Release();
    return Signature;
}

static void TestPipeline(RAY_TEST *Test)
{
    static const WCHAR HitGroup[] = L"HitGroup";
    static const WCHAR *const Names[] = { L"RayGen", L"Miss", HitGroup, HitGroup, L"Callable" };
    const D3D12_GPU_VIRTUAL_ADDRESS Records = Test->Upload->GetGPUVirtualAddress() + FIELD_OFFSET(RAY_UPLOAD, Records);
    ID3D12RootSignature *LocalSignature = CreateLocalSignature(Test->Device);
    D3D12_SUBOBJECT_TO_EXPORTS_ASSOCIATION Association = {};
    D3D12_STATE_OBJECT_DESC Desc = { D3D12_STATE_OBJECT_TYPE_RAYTRACING_PIPELINE };
    D3D12_RAYTRACING_PIPELINE_CONFIG PipelineConfig = { 1 };
    D3D12_RAYTRACING_SHADER_CONFIG ShaderConfig = { 16, 8 };
    ID3D12StateObjectProperties *Properties = NULL;
    D3D12_GLOBAL_ROOT_SIGNATURE Global = { Test->Signature };
    D3D12_LOCAL_ROOT_SIGNATURE Local = { LocalSignature };
    D3D12_DXIL_LIBRARY_DESC Library = {};
    const WCHAR *Export = HitGroup;
    D3D12_HIT_GROUP_DESC Group = {};
    D3D12_DISPATCH_RAYS_DESC Rays = {};
    ID3D12StateObject *Object = NULL;
    RAY_UPLOAD *Data = NULL;
    BOOL Identified = TRUE;
    UINT64 StackSize;
    HRESULT Hr;

    if (!LocalSignature)
        return;
    Library.DXILLibrary.pShaderBytecode = ray_library_code;
    Library.DXILLibrary.BytecodeLength = sizeof(ray_library_code);
    Group.HitGroupExport = HitGroup;
    Group.Type = D3D12_HIT_GROUP_TYPE_TRIANGLES;
    Group.AnyHitShaderImport = L"AnyHit";
    Group.ClosestHitShaderImport = L"ClosestHit";
    Association.NumExports = 1;
    Association.pExports = &Export;

    D3D12_STATE_SUBOBJECT Subobjects[] =
    {
        { D3D12_STATE_SUBOBJECT_TYPE_DXIL_LIBRARY, &Library },
        { D3D12_STATE_SUBOBJECT_TYPE_HIT_GROUP, &Group },
        { D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_SHADER_CONFIG, &ShaderConfig },
        { D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG, &PipelineConfig },
        { D3D12_STATE_SUBOBJECT_TYPE_GLOBAL_ROOT_SIGNATURE, &Global },
        { D3D12_STATE_SUBOBJECT_TYPE_LOCAL_ROOT_SIGNATURE, &Local },
        { D3D12_STATE_SUBOBJECT_TYPE_SUBOBJECT_TO_EXPORTS_ASSOCIATION, &Association },
    };

    Association.pSubobjectToAssociate = &Subobjects[5];
    Desc.NumSubobjects = _countof(Subobjects);
    Desc.pSubobjects = Subobjects;
    Hr = Test->Device->CreateStateObject(&Desc, __uuidof(ID3D12StateObject), reinterpret_cast<void **>(&Object));
    ok(Hr == S_OK, "state object: %#lx\n", Hr);
    if (Object)
        Object->QueryInterface(__uuidof(ID3D12StateObjectProperties), reinterpret_cast<void **>(&Properties));
    if (!Properties || FAILED(Test->Upload->Map(0, NULL, reinterpret_cast<void **>(&Data))))
    {
        ok(!Object, "no properties\n");
        if (Object)
            Object->Release();
        LocalSignature->Release();
        return;
    }
    for (UINT i = 0; i < _countof(Names); ++i)
    {
        const void *Identifier = Properties->GetShaderIdentifier(Names[i]);

        ok(Identifier != NULL, "%S: no identifier\n", Names[i]);
        ZeroMemory(Data->Records[i], RECORD_SIZE);
        if (Identifier)
            CopyMemory(Data->Records[i], Identifier, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES);
        else
            Identified = FALSE;
    }
    *reinterpret_cast<UINT *>(&Data->Records[2][D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES]) = Instances[0].Tag;
    *reinterpret_cast<UINT *>(&Data->Records[3][D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES]) = Instances[1].Tag;
    ok(!Properties->GetShaderIdentifier(L"Nothing"), "identifier of a missing export\n");
    ok(!Properties->GetShaderIdentifier(L"ClosestHit"), "identifier of a hit shader\n");
    ok(Properties->GetShaderStackSize(L"RayGen") != 0xffffffff, "RayGen: no stack size\n");
    ok(Properties->GetShaderStackSize(L"HitGroup::closesthit") != 0xffffffff, "closest hit: no stack size\n");
    ok(Properties->GetShaderStackSize(L"Nothing") == 0xffffffff, "stack size of a missing export\n");
    StackSize = Properties->GetPipelineStackSize();
    Properties->SetPipelineStackSize(StackSize + 256);
    ok(Properties->GetPipelineStackSize() == StackSize + 256, "stack size %I64u after setting %I64u\n", Properties->GetPipelineStackSize(), StackSize + 256);
    if (Identified)
    {
        Rays.RayGenerationShaderRecord.StartAddress = Records;
        Rays.RayGenerationShaderRecord.SizeInBytes = RECORD_SIZE;
        Rays.MissShaderTable.StartAddress = Records + RECORD_SIZE;
        Rays.MissShaderTable.SizeInBytes = RECORD_SIZE;
        Rays.MissShaderTable.StrideInBytes = RECORD_SIZE;
        Rays.HitGroupTable.StartAddress = Records + 2 * RECORD_SIZE;
        Rays.HitGroupTable.SizeInBytes = 2 * RECORD_SIZE;
        Rays.HitGroupTable.StrideInBytes = RECORD_SIZE;
        Rays.CallableShaderTable.StartAddress = Records + 4 * RECORD_SIZE;
        Rays.CallableShaderTable.SizeInBytes = RECORD_SIZE;
        Rays.CallableShaderTable.StrideInBytes = RECORD_SIZE;
        Rays.Width = GRID;
        Rays.Height = GRID;
        Rays.Depth = 1;
        Data->Rays = Rays;
        Test->Context.allocator->Reset();
        Test->List->Reset(Test->Context.allocator, NULL);
        Test->List->SetComputeRootSignature(Test->Signature);
        Test->List->SetComputeRootShaderResourceView(0, Test->Top->GetGPUVirtualAddress());
        Test->List->SetComputeRootUnorderedAccessView(1, Test->Hits->GetGPUVirtualAddress());
        Test->List->SetPipelineState1(Object);
        Test->List->DispatchRays(&Rays);
        CheckHits(Test, TRUE, "pipeline");
        TestIndirect(Test, Object);
        TestBundle(Test, Object, &Rays);
    }
    Test->Upload->Unmap(0, NULL);
    TestRefusals(Test, LocalSignature);
    Properties->Release();
    Object->Release();
    LocalSignature->Release();
}

static void RunRaytracing(void *)
{
    D3D12_FEATURE_DATA_D3D12_OPTIONS5 Options = {};
    RAY_TEST Test = {};
    HRESULT Hr;

    if (!d3d12_test_init(&Test.Context))
        return;
    ok(d3d12_test_execute(&Test.Context, Test.Context.list, D3D12_TEST_WAIT), "the empty list did not complete\n");
    Test.Context.device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &Options, sizeof(Options));
    trace("raytracing tier %u\n", Options.RaytracingTier);
    if (Options.RaytracingTier == D3D12_RAYTRACING_TIER_NOT_SUPPORTED)
    {
        skip("no raytracing\n");
        d3d12_test_destroy(&Test.Context);
        return;
    }
    Test.Context.device->QueryInterface(__uuidof(ID3D12Device5), reinterpret_cast<void **>(&Test.Device));
    Test.Context.list->QueryInterface(__uuidof(ID3D12GraphicsCommandList4), reinterpret_cast<void **>(&Test.List));
    Hr = Test.Context.device->CreateRootSignature(0, inline_rays_code, sizeof(inline_rays_code), __uuidof(ID3D12RootSignature), reinterpret_cast<void **>(&Test.Signature));
    ok(Hr == S_OK, "root signature: %#lx\n", Hr);
    ok(Test.Device && Test.List, "raytracing interfaces missing\n");
    if (Test.Device && Test.List && Test.Signature && BuildScene(&Test))
    {
        Test.Tier = Options.RaytracingTier;
        if (Options.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1
            && (Test.Inline = CreateInlinePipeline(&Test, Test.Signature, S_OK, "inline pipeline")))
        {
            TraceInline(&Test, Test.Top, "inline");
            TestCopies(&Test);
            TestView(&Test);
        }
        TestPipeline(&Test);
    }
    ok(Test.Context.device->GetDeviceRemovedReason() == S_OK, "removed: %#lx\n", Test.Context.device->GetDeviceRemovedReason());
    IUnknown *const Objects[] = { Test.Inline, Test.Readback, Test.Hits, Test.Top, Test.Bottom, Test.Scratch, Test.Upload, Test.Signature, Test.List, Test.Device };
    for (UINT i = 0; i < _countof(Objects); ++i)
        if (Objects[i])
            Objects[i]->Release();
    d3d12_test_destroy(&Test.Context);
}

START_TEST(raytracing)
{
    d3d12_test_bounded("raytracing", RunRaytracing, NULL, D3D12_TEST_BUDGET);
}
