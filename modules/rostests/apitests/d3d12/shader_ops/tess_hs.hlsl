struct control { float4 position : POSITION; };
struct factors { float edges[4] : SV_TessFactor; float inside[2] : SV_InsideTessFactor; };

factors patch(InputPatch<control, 4> points)
{
    factors f;
    f.edges[0] = 3.0f;
    f.edges[1] = 4.0f;
    f.edges[2] = 5.0f;
    f.edges[3] = 6.0f;
    f.inside[0] = 1.0f + points[0].position.w;
    f.inside[1] = 6.0f + points[3].position.w;
    return f;
}

[domain("quad")]
[partitioning("integer")]
[outputtopology("triangle_cw")]
[outputcontrolpoints(4)]
[patchconstantfunc("patch")]
control main(InputPatch<control, 4> points, uint id : SV_OutputControlPointID)
{
    return points[id];
}
