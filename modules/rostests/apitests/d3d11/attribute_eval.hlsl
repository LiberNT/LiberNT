cbuffer C : register(b0) { float Slope; };

struct V
{
    float4 p : SV_Position;
    float4 c : C;
    RATE float2 t : T;
    noperspective float2 n : N;
    float2 q : Q;
};

struct O
{
    float4 a : SV_Target0;
    float4 b : SV_Target1;
    float4 c : SV_Target2;
    float4 d : SV_Target3;
};

V vs(uint i : SV_VertexID)
{
    float2 u = float2(i & 1, i >> 1), v = u * 16;
    float w = 1 + Slope * u.x;
    V o;

    o.p = float4(u.x * 2 - 1, 1 - u.y * 2, 0.5, 1) * w;
    o.c = float4(v.x, 100 + v.y, 200 + v.x + v.y, 300 + v.x - v.y) * w;
    o.t = float2(400 + v.x, 500 + v.y) * w;
    o.n = float2(600 + v.y, 700 + v.x);
    o.q = float2(800 + v.x, 900 + v.y) * w;
    return o;
}

O ps(V i)
{
    uint n = GetRenderTargetSampleCount();
    O o;

    o.a = float4(EvaluateAttributeSnapped(i.c.g, int2(3, -5)), EvaluateAttributeSnapped(i.c.b, int2(-8, 7)),
                 EvaluateAttributeSnapped(i.n.y, int2(-7, 6)), EvaluateAttributeSnapped(i.q.x, int2(7, -8)));
    o.b = EvaluateAttributeSnapped(i.c, (int2)i.p.xy - 8).wzyx;
    o.c = EvaluateAttributeAtSample(i.c, ((uint)i.p.x + (uint)i.p.y) % n).zwxy;
    o.d = float4(EvaluateAttributeAtSample(i.t.y, 0), EvaluateAttributeCentroid(i.c.b), EvaluateAttributeCentroid(i.n.x), i.q.y);
    return o;
}

O info(float4 p : SV_Position)
{
    uint n = GetRenderTargetSampleCount(), at = ((uint)p.x + (uint)p.y) % n;
    O o;

    o.a = float4(n, GetRenderTargetSamplePosition(0), 0);
    o.b = float4(GetRenderTargetSamplePosition(at), GetRenderTargetSamplePosition(n));
    o.c = 0;
    o.d = 0;
    return o;
}
