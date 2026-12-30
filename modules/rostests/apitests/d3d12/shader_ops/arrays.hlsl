struct block { uint4 value; };

ConstantBuffer<block> blocks[3] : register(b1);
Buffer<uint> inputs[3] : register(t1);
RWBuffer<uint> outputs[3] : register(u1);
cbuffer root : register(b0) { uint index; };

[numthreads(1, 1, 1)]
void main()
{
    outputs[index][0] = blocks[index].value.y + inputs[index][1];
}
