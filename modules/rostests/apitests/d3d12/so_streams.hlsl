/* One of PLACE_A to PLACE_D is SV_Position, the stream that the rasterizer can take. The others are P. */
struct A
{
    float4 p : PLACE_A;
    uint2 a : A;
};

struct B
{
    uint3 b : B;
    float4 p : PLACE_B;
    uint s : SV_RenderTargetArrayIndex;
};

struct C
{
    float4 c[2] : C;
    float d : SV_ClipDistance;
    float4 p : PLACE_C;
};

struct D
{
    uint4 d : D;
    uint4 e : E;
    float4 p : PLACE_D;
    uint n : SV_PrimitiveID;
};

struct W
{
    uint4 w[32] : W;
};

uint vs(uint i : SV_VertexID) : I
{
    return i;
}

float4 place(uint i, uint row)
{
    return float4((i + 0.5) / 4 - 1, 1 - (row + 0.5) / 4, 0.5, 1);
}

[maxvertexcount(8)]
void gs(point uint i[1] : I, uint n : SV_PrimitiveID, inout PointStream<A> ta, inout PointStream<B> tb, inout PointStream<C> tc, inout PointStream<D> td)
{
    uint v = i[0];
    A a;
    B b;
    C c;
    D d;

    [loop] for (uint k = 0; k <= v % 3; k++)
    {
        a.p = place(v, k);
        a.a = uint2(v * 10 + k, 1000 + v);
        ta.Append(a);
        if (v & 1 && k == 1)
        {
            b.b = uint3(2000 + v, 2100 + v, 2200 + v);
            b.p = place(v, 3);
            b.s = v >> 2;
            tb.Append(b);
        }
    }
    if (v % 4 != 2)
    {
        c.c[0] = float4(v, v + 0.25, v + 0.5, v + 0.75);
        c.c[1] = float4(100 + v, 200 + v, 300 + v, 400 + v);
        c.d = v == 3 ? -1.0 : 1.0 + v;
        c.p = place(v, 4);
        tc.Append(c);
        c.c[1] = float4(500 + v, 600 + v, 700 + v, 800 + v);
        c.c[0] = float4(v + 10, v + 10.25, v + 10.5, v + 10.75);
        c.d = v == 4 ? -2.0 : 2.0 + v;
        c.p = place(v, 5);
        tc.Append(c);
    }
    d.d = uint4(3000, 3100, 3200, 3300) + v;
    d.e = uint4(3400, 3500, 3600, 3700) + v;
    d.p = place(v, 6);
    d.n = n * 3 + 50;
    td.Append(d);
}

[instance(3)]
[maxvertexcount(2)]
void gsinstances(point uint i[1] : I, uint t : SV_GSInstanceID, inout PointStream<A> ta, inout PointStream<D> td)
{
    A a;
    D d;

    d.d = uint4(i[0], t, 1, 2);
    d.e = uint4(i[0] * 100 + t, 3, 4, 5);
    d.p = place(i[0], t + 3);
    d.n = i[0] + t;
    if (t != 1)
        td.Append(d);
    a.p = place(i[0], t);
    a.a = uint2(i[0], t);
    if (i[0] != 2)
        ta.Append(a);
}

[maxvertexcount(2)]
void gswide(point uint i[1] : I, inout PointStream<W> ta, inout PointStream<W> tb)
{
    W a, b;

    [unroll] for (uint k = 0; k < 32; k++)
    {
        a.w[k] = uint4(0, 1, 2, 3) + k * 4 + i[0] * 1000;
        b.w[k] = uint4(0, 1, 2, 3) + k * 4 + i[0] * 1000 + 500;
    }
    tb.Append(b);
    ta.Append(a);
}

uint4 psa(A i) : SV_Target
{
    return uint4(i.a, i.p.xy);
}

uint4 psb(B i) : SV_Target
{
    return uint4(i.b, i.s);
}

uint4 psc(C i) : SV_Target
{
    return uint4(i.c[0].w * 4, i.c[1].xy, i.d);
}

uint4 psd(D i) : SV_Target
{
    return uint4(i.d.zw, i.e.x, i.n);
}

/* Declares the first register of the first stream and gets that of whichever stream is drawn. */
uint4 psraw(nointerpolation float4 p : P) : SV_Target
{
    return asuint(p);
}

/* The first stream of the geometry shaders, without one. */
A vsplain(uint i : SV_VertexID)
{
    A a;

    a.p = place(i, 0);
    a.a = uint2(i, 1000 + i);
    return a;
}

/* The same stream for shader model 4.0. */
[maxvertexcount(1)]
void gsplain(point A i[1], inout PointStream<A> ta)
{
    ta.Append(i[0]);
}
