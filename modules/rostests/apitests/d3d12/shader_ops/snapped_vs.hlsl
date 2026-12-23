struct output { float4 position : SV_Position; float2 pixel : PIXEL; };

output main(uint id : SV_VertexID)
{
    float2 uv = float2((id << 1) & 2, id & 2);
    output o;
    o.position = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    o.pixel = uv * 32.0f;
    return o;
}
