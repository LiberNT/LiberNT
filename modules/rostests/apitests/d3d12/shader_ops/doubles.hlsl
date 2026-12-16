ByteAddressBuffer input : register(t0);
RWByteAddressBuffer output : register(u0);

[numthreads(1, 1, 1)]
void main()
{
    uint4 bits = input.Load4(0);
    double a = asdouble(bits.x, bits.y), b = asdouble(bits.z, bits.w);

    output.Store(0, asuint((float)a));
    output.Store(4, (uint)(int)b);
    output.Store(8, (uint)a);
}
