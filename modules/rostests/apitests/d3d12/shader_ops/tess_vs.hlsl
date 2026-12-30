float4 main(uint id : SV_VertexID) : POSITION
{
    return float4((id & 1) ? 1.0f : -1.0f, (id & 2) ? -1.0f : 1.0f, 0.0f, 1.0f);
}
