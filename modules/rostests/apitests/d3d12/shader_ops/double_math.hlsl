ByteAddressBuffer input : register(t0);
RWByteAddressBuffer output : register(u0);

groupshared double shared_values[4];

double at(uint offset)
{
    uint2 bits = input.Load2(offset);

    return asdouble(bits.x, bits.y);
}

void put(uint index, double value)
{
    uint low, high;

    asuint(value, low, high);
    output.Store2(index * 8, uint2(low, high));
}

[numthreads(1, 1, 1)]
void main()
{
    double a = at(0), b = at(8), c = at(16);
    int whole = input.Load(24);
    uint count = input.Load(28);
    float single = asfloat(input.Load(32));
    uint pick = input.Load(36);
    float tiny = asfloat(input.Load(40)), small = asfloat(input.Load(44));
#ifdef __hlsl_dx_compiler
    double local[3];
#endif
    double2 pair;
    double sum = 0.0L;

    put(0, a + b);
    put(1, a - b);
    put(2, a * b);
    put(3, a / c);
    put(4, rcp(c));
    put(5, fma(a, b, c));
    put(6, min(a, b));
    put(7, max(a, b));
    put(8, abs(b));
    put(9, -a);
    put(10, (double)whole);
    put(11, (double)count);
    put(12, (double)single);
    put(13, pick ? a : b);
    put(14, 0.1L);
#ifdef __hlsl_dx_compiler
    local[0] = a;
    local[1] = b;
    local[2] = c;
    local[pick] += 1.0L;
    put(15, local[(pick + 1) % 3]);
    put(16, local[pick]);
#else
    put(15, pick ? c : b);
    put(16, (pick ? b : a) + 1.0L);
#endif
    pair = double2(a, b) * c;
    put(17, pair.y);
    put(18, pair.x);
    shared_values[pick] = b;
    shared_values[pick + 1] = shared_values[pick] + a;
    GroupMemoryBarrierWithGroupSync();
    put(19, shared_values[pick + 1]);
    for (uint i = 0; i < count % 8; ++i) sum += a;
    put(20, sum);
    output.Store4(168, uint4(a < b, a >= b, a == at(0), a != b));
    output.Store4(184, uint4(asuint((float)a), (uint)(int)b, (uint)abs(b), b < 0.0L));
    output.Store4(200, uint4(asuint(tiny * 4.0f), asuint(small * 0.5f), tiny > 0.0f, asuint(small - tiny)));
    put(27, (double)tiny);
}
