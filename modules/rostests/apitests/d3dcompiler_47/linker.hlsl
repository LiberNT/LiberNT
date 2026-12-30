/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Source of linker_libraries.h: lib_5_0 with FIVE=1, lib_4_0, lib_4_0_level_9_3 with LEVEL9=1, vs_4_0 with VERTEX=1
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#if VERTEX
cbuffer V : register(b0) { float4 c; float4 t; float s; int n; uint u; }
struct O { float4 p : SV_Position; float4 c : COLOR0; float4 t : TEXCOORD0; float s : FACTOR; nointerpolation int n : INDEX2; nointerpolation uint u : UIDX; };
O main(uint id : SV_VertexID) { O o; o.p = float4(id == 1 ? 3 : -1, id == 2 ? 3 : -1, 0, 1); o.c = c; o.t = t; o.s = s; o.n = n; o.u = u; return o; }
#elif LEVEL9
Texture2D T0 : register(t0);
SamplerState S0 : register(s0);
cbuffer CB : register(b0) { float4 c0; }
export float4 Mul(float4 a, float4 b) { return a * b; }
export float4 Smp(float2 uv) { return T0.Sample(S0, uv); }
export float4 Cst(float4 a) { return a * c0; }
#else
Texture2D T0 : register(t0);
Texture2D T3 : register(t3);
SamplerState S0 : register(s0);
SamplerState S2 : register(s2);
cbuffer CB : register(b1) { float4 c0; float4 c1[4]; float k; }
#if FIVE
StructuredBuffer<float4> B1 : register(t1);
RWBuffer<float4> U2 : register(u2);
#endif
export float4 Mul(float4 a, float4 b) { return a * b; }
export float4 Smp(float2 uv) { return T0.Sample(S0, uv) * 0.5 + T3.Sample(S2, uv.yx) * 0.25; }
export float4 Texel(int2 p) { return T3.Load(int3(p, 0)); }
export float4 Cst(float4 a, int i) { return a * c0 * 0.25 + c1[i] * 0.25 + k; }
export float4 Early(float4 a, float q)
{
    [branch] if (q > 0.5) { return a.wzyx; }
    [loop] for (int i = 0; i < 8; i++) { a = a * a * 0.5 + q * 0.5; [branch] if (a.x > 0.3) return a; }
    return a * 0.5;
}
export void Two(float4 a, out float4 x, out float2 y) { x = a.yxwz; y = a.xy * 0.5; }
export float InOut(inout float3 a, float b) { a = a * 0.5 + b * 0.5; return a.x * b; }
export float4 Tbl(float4 a, uint i)
{
    static const float4 t[4] = { { 1, -0.5, 0.25, 0.75 }, { 0.5, 0.125, -1, 0.25 }, { -0.25, 1, 0.5, 0.5 }, { 0.75, 0.5, 1, -0.125 } };
    return a * t[i];
}
export float4 Idx(float4 a, uint i) { float4 v[4] = { a, a * 0.5, -a, a * a }; v[i].x = 0.75; return v[i ^ 1]; }
export float4 Sc(float a, float b, float2 c) { return float4(a, b, c); }
export float Dot(float3 a, float3 b) { return dot(a, b) / 3; }
export float4 Slope(float4 a) { clip(a.w + 2); return a + ddx(a); }
export float4x4 Build(float4 a) { return float4x4(a, a.yzwx * 0.5, a.zwxy * 0.25, -a); }
export row_major float4x4 BuildRows(float4 a) { return float4x4(a, a.yzwx * 0.5, a.zwxy * 0.25, -a); }
export float4 Apply(float4x4 m, float4 v) { return mul(m, v) * 0.25; }
export float4 Row(float4x4 m, uint i) { return m[i]; }
export float4 RowMajor(row_major float4x4 m, float4 v) { return mul(m, v) * 0.25; }
export int4 Shift(int4 a, int b) { return (a << b) + 1; }
export float4 ToFloat(int4 a) { return a * 0.0625; }
#if FIVE
export float4 Fetch(uint i) { return B1[i]; }
export float4 Store(float4 a, uint i) { U2[i] = a; return a; }
#endif
#endif
