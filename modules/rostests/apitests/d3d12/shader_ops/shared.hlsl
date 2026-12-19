RWByteAddressBuffer output : register(u0);

groupshared uint values[16];
groupshared uint2 pairs[8];

[numthreads(8, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    uint old;

    values[index] = index;
    values[index + 8] = 100 + index;
    pairs[index] = uint2(index * 3, index * 5);
    GroupMemoryBarrierWithGroupSync();
    InterlockedCompareExchange(values[index + 8], 100 + index, 200 + index, old);
    output.Store(index * 4, old);
    InterlockedAdd(values[index], 1000u);
    GroupMemoryBarrierWithGroupSync();
    InterlockedMax(values[3], 5000u);
    GroupMemoryBarrierWithGroupSync();
    output.Store(32 + index * 4, values[index]);
    output.Store(64 + index * 4, values[index + 8]);
    output.Store(96 + index * 4, pairs[7 - index].x + (pairs[7 - index].y << 16));
}
