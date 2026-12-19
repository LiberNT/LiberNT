ByteAddressBuffer input : register(t0);
RWByteAddressBuffer output : register(u0);

groupshared double values[8];
groupshared double total;

double at(uint offset)
{
    uint2 bits = input.Load2(offset);

    return asdouble(bits.x, bits.y);
}

void put(uint offset, double value)
{
    uint low, high;

    asuint(value, low, high);
    output.Store2(offset, uint2(low, high));
}

[numthreads(8, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    double local[4];

    values[index] = at(index * 8);
    if (index == 5) total = at(64);
    GroupMemoryBarrierWithGroupSync();
    for (uint i = 0; i < 4; ++i) local[i] = values[(index + i) & 7];
    local[index & 3] = total;
    put(index * 16, values[7 - index] + values[7 - index]);
    put(index * 16 + 8, local[(index * 3 + 1) & 3]);
}
