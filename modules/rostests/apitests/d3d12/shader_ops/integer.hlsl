ByteAddressBuffer input : register(t0);
RWByteAddressBuffer output : register(u0);

[numthreads(1, 1, 1)]
void main()
{
    uint4 a = input.Load4(0);
    uint2 b = input.Load2(16);

    output.Store(0, (a.x & 0xff00ffff) | ((a.y & 0xff) << 16));
    output.Store4(16, msad4(a.z, b, uint4(a.w, 1, 2, 0xffffffff)));
}
