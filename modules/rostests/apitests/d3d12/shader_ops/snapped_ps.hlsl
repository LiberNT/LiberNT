float4 main(float4 position : SV_Position, float2 pixel : PIXEL) : SV_Target
{
    float2 snapped = EvaluateAttributeSnapped(pixel, int2(4, -8));
    float2 wrapped = EvaluateAttributeSnapped(pixel, int2(-3, 7));
    return float4(snapped * 16.0f, wrapped * 16.0f) / 255.0f;
}
