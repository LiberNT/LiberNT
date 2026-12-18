struct block { float4 value; };

Texture2D<float> images[6] : register(t0);
Texture2DMS<float> samples[2] : register(t6);
ByteAddressBuffer raw[3] : register(t8);
RWByteAddressBuffer result : register(u0);
RWTexture2D<float> grids[3] : register(u1);
RWByteAddressBuffer sums[3] : register(u4);
ConstantBuffer<block> blocks[3] : register(b0);
SamplerState filters[4] : register(s0);
SamplerComparisonState compare : register(s4);

#define at(i) NonUniformResourceIndex(i)

[numthreads(64, 1, 1)]
void compute(uint t : SV_DispatchThreadID)
{
    uint image = t % 6, buffer = t % 3, next = (t + 1) % 64, base = t * 80, width, height, size, columns, rows;
    float2 uv = (float2(t & 3, (t >> 2) & 3) + 0.75) / 4;
    float slope = t & 1 ? 0.5 : 0.25;

    result.Store4(base, asuint(float4(images[at(image)].SampleLevel(filters[1], uv, 0), images[at(image)].SampleLevel(filters[2], uv + 0.5, 0),
                                      images[2].SampleLevel(filters[at(t / 16)], uv + 0.5, 0), images[at(image)].SampleLevel(filters[at(t / 6 % 4)], uv + 0.5, 1))));
    result.Store4(base + 16, asuint(images[at(image)].Gather(filters[0], uv)));
    result.Store4(base + 32, asuint(float4(images[at(image)].Load(int3(t & 3, (t >> 2) & 3, 0)), images[at(image)].Load(int3(t & 1, 0, 1), int2(0, 1)),
                                           images[at(image)].SampleGrad(filters[1], uv, float2(slope, 0), float2(0, slope)),
                                           images[at(image)].SampleLevel(filters[1], uv, 0, int2(1, -1)))));
    raw[at(buffer)].GetDimensions(size);
    result.Store4(base + 48, asuint(float4(samples[at(t & 1)].Load(int2(1, 1), t & 3), size, blocks[at(buffer)].value.y, asfloat(raw[at(buffer)].Load(t % 8 * 4)))));
    grids[at(buffer)][uint2(t % 8, t / 8)] = t + 0.5;
    sums[at(buffer)].InterlockedAdd(0, t);
    AllMemoryBarrierWithGroupSync();
    images[at(image)].GetDimensions(width, height);
    grids[at(buffer)].GetDimensions(columns, rows);
    result.Store4(base + 64, asuint(float4(grids[at(next % 3)][uint2(next % 8, next / 8)], sums[at(buffer)].Load(0), width + height * 100 + rows * 10000,
                                           images[at(image)].SampleCmpLevelZero(compare, uv, 100.0 * image + 8))));
}

float4 vertex(uint i : SV_VertexID) : SV_Position
{
    return float4(i == 1 ? 3 : -1, i == 2 ? -3 : 1, 0, 1);
}

float4 pixel(float4 p : SV_Position) : SV_Target
{
    uint image = (uint)p.x % 6;
    float2 uv = p.xy / 4;

    return float4(images[at(image)].Sample(filters[at((uint)p.y % 4)], uv), images[at(image)].SampleBias(filters[3], uv, 1),
                  images[at(image)].SampleCmp(compare, uv, 100.0 * image + 8), images[at(image)].CalculateLevelOfDetail(filters[3], uv));
}
