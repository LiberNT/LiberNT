struct control { float4 position : POSITION; };
struct factors { float edges[4] : SV_TessFactor; float inside[2] : SV_InsideTessFactor; };

[domain("quad")]
float4 main(factors f, float2 uv : SV_DomainLocation, const OutputPatch<control, 4> points) : SV_Position
{
    bool intact = f.edges[0] == 3.0f && f.edges[1] == 4.0f && f.edges[2] == 5.0f && f.edges[3] == 6.0f
            && f.inside[0] == 2.0f && f.inside[1] == 7.0f;

    if (!intact) return float4(0.0f, 0.0f, 0.0f, 1.0f);
    return lerp(lerp(points[0].position, points[1].position, uv.x), lerp(points[2].position, points[3].position, uv.x), uv.y);
}
