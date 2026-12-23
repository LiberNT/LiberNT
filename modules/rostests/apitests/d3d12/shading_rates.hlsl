/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shading rates of variable rate shading tier 2 (dxc -T vs_6_4 / ms_6_5 / ps_6_4)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

cbuffer Constants : register(b0)
{
    uint Rate;
};

struct Vertex
{
    float4 Position : SV_Position;
    nointerpolation uint Rate : SV_ShadingRate;
};

[RootSignature("RootFlags(0), RootConstants(num32BitConstants = 1, b0)")]
Vertex RateVs(uint Index : SV_VertexID)
{
    Vertex Output;

    Output.Position = float4(float((Index << 1) & 2) * 2 - 1, 1 - float(Index & 2) * 2, 0, 1);
    Output.Rate = Rate;
    return Output;
}

struct MeshVertex
{
    float4 Position : SV_Position;
};

struct MeshPrimitive
{
    uint Rate : SV_ShadingRate;
    bool Culled : SV_CullPrimitive;
};

[RootSignature("RootFlags(0), RootConstants(num32BitConstants = 1, b0)")]
[outputtopology("triangle")]
[numthreads(1, 1, 1)]
void RateMs(out vertices MeshVertex Vertices[3], out indices uint3 Triangles[2], out primitives MeshPrimitive Primitives[2])
{
    SetMeshOutputCounts(3, 2);
    for (uint Index = 0; Index < 3; ++Index)
        Vertices[Index].Position = float4(float((Index << 1) & 2) * 2 - 1, 1 - float(Index & 2) * 2, 0, 1);
    Triangles[0] = uint3(0, 1, 2);
    Triangles[1] = uint3(0, 1, 2);
    Primitives[0].Rate = Rate;
    Primitives[0].Culled = false;
    Primitives[1].Rate = 0;
    Primitives[1].Culled = true;
}

uint RatePs(float4 Position : SV_Position, uint Rate : SV_ShadingRate) : SV_Target
{
    return Rate | uint(Position.x * 2) << 8 | uint(Position.y * 2) << 20;
}
