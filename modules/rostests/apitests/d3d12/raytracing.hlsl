/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rays traced inline (dxc -T cs_6_5 -E InlineCs) and by a pipeline (dxc -T lib_6_3 -D LIBRARY, with -D SUBOBJECTS for
 *              a library that describes its own pipeline)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define GRID 8

struct Hit
{
    uint Kind;
    uint Instance;
    uint Primitive;
    float Distance;
};

RaytracingAccelerationStructure Scene : register(t0);
RWStructuredBuffer<Hit> Hits : register(u0);

RayDesc MakeRay(uint2 Cell)
{
    RayDesc Ray;

    Ray.Origin = float3((float2(Cell) + 0.5) / GRID, -1);
    Ray.Direction = float3(0, 0, 1);
    Ray.TMin = 0;
    Ray.TMax = 100;
    return Ray;
}

#ifndef LIBRARY

[RootSignature("RootFlags(0), SRV(t0), UAV(u0)")]
[numthreads(GRID, GRID, 1)]
void InlineCs(uint2 Cell : SV_DispatchThreadID)
{
    RayQuery<RAY_FLAG_FORCE_OPAQUE> Query;
    Hit Result = (Hit)0;

    Query.TraceRayInline(Scene, RAY_FLAG_NONE, 0xff, MakeRay(Cell));
    while (Query.Proceed())
        ;
    if (Query.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        Result.Kind = 1;
        Result.Instance = Query.CommittedInstanceID();
        Result.Primitive = Query.CommittedPrimitiveIndex();
        Result.Distance = Query.CommittedRayT();
    }
    Hits[Cell.y * GRID + Cell.x] = Result;
}

#else

#ifdef SUBOBJECTS
GlobalRootSignature Global = { "SRV(t0), UAV(u0)" };
LocalRootSignature Local = { "RootConstants(num32BitConstants=1, b0, space=1)" };
SubobjectToExportsAssociation LocalToGroup = { "Local", "HitGroup" };
TriangleHitGroup HitGroup = { "AnyHit", "ClosestHit" };
RaytracingShaderConfig ShaderConfig = { 16, 8 };
RaytracingPipelineConfig PipelineConfig = { 1 };
#endif

cbuffer Record : register(b0, space1)
{
    uint Tag;
};

struct Payload
{
    Hit Result;
};

struct Parameter
{
    uint Value;
};

[shader("raygeneration")]
void RayGen()
{
    const uint2 Cell = DispatchRaysIndex().xy;
    Parameter Argument;
    Payload Data;

    Data.Result = (Hit)0;
    TraceRay(Scene, RAY_FLAG_NONE, 0xff, 0, 1, 0, MakeRay(Cell), Data);
    Argument.Value = Data.Result.Kind;
    CallShader(0, Argument);
    Data.Result.Kind = Argument.Value;
    Hits[Cell.y * DispatchRaysDimensions().x + Cell.x] = Data.Result;
}

[shader("miss")]
void Miss(inout Payload Data)
{
    Data.Result.Kind = 100;
}

[shader("closesthit")]
void ClosestHit(inout Payload Data, BuiltInTriangleIntersectionAttributes Attributes)
{
    Data.Result.Kind = Tag;
    Data.Result.Instance = InstanceID();
    Data.Result.Primitive = PrimitiveIndex();
    Data.Result.Distance = RayTCurrent();
}

[shader("anyhit")]
void AnyHit(inout Payload Data, BuiltInTriangleIntersectionAttributes Attributes)
{
    if (PrimitiveIndex() == 1)
        IgnoreHit();
}

[shader("callable")]
void Callable(inout Parameter Argument)
{
    Argument.Value += 1000;
}

#endif
