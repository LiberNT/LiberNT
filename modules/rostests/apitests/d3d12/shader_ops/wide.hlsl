ByteAddressBuffer input : register(t0);
RWByteAddressBuffer output : register(u0);

/* Built five times: the opcode of the division is replaced by imul, umul, uaddc and usubb,
 * which also return two results and which the compiler does not generate. */
[numthreads(1, 1, 1)]
void main()
{
    uint4 a = input.Load4(0);

    output.Store4(0, uint4(a.xy / a.zw, a.xy % a.zw));
}
