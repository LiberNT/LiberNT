/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which outputs of one shader stage the next stage may be linked to
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d12_apitest.h"
#include <d3dcompiler.h>

#define P "float4 p : SV_Position; "
#define VS(Out) "struct O { " Out " }; O main(uint i : SV_VertexID) { O o = (O)0; return o; }"
#define PS(In, Read) "struct I { " In " }; float4 main(I i) : SV_Target { return " Read "; }"
#define GSFROM(Input, In, Read, Out) "struct I { " In " }; struct O { " Out " }; [maxvertexcount(3)]" \
    "void main(" Input ", inout TriangleStream<O> s) { O o = (O)0; if (" Read " < 5) s.Append(o); }"
#define GS(In, Read, Out) GSFROM("triangle I v[3]", In, Read, Out)
#define GS2(First, Second) "struct I { " P " }; struct A { " First " }; struct B { " Second " }; [maxvertexcount(3)]" \
    "void main(point I v[1], inout PointStream<A> s, inout PointStream<B> t)" \
    "{ A a = (A)0; B b = (B)0; if (v[0].p.x < 5) { s.Append(a); t.Append(b); } }"
#define HS(In, Read, Out, Count, Patch, Domain, Edges, Insides) "struct I { " In " }; struct O { " Out " };" \
    "struct C { float t[" Edges "] : SV_TessFactor; float n" Insides " : SV_InsideTessFactor; " Patch " };" \
    "C hc(InputPatch<I, 3> v) { C c = (C)0; return c; }" \
    "[domain(\"" Domain "\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(" Count ")]" \
    "[patchconstantfunc(\"hc\")] O main(InputPatch<I, 3> v, uint i : SV_OutputControlPointID)" \
    "{ O o = (O)0; if (" Read " < 5) o.h = 1; return o; }"
#define DS(In, Read, Out, Count, Patch, Domain, Edges, Insides, Where) "struct I { " In " }; struct O { " Out " };" \
    "struct C { float t[" Edges "] : SV_TessFactor; float n" Insides " : SV_InsideTessFactor; " Patch " };" \
    "[domain(\"" Domain "\")] O main(C c, " Where " w : SV_DomainLocation, const OutputPatch<I, " Count "> v)" \
    "{ O o = (O)0; if (" Read " < 5) o.p = 1; return o; }"
#define HS3(In, Read, Out, Patch) HS(In, Read, Out, "3", Patch, "tri", "3", "")
#define DS3(In, Read, Patch) DS(In, Read, P, "3", Patch, "tri", "3", "", "float3")
#define GREEN "float4 main() : SV_Target { return 1; }"
#define H "float4 h : H; "

static const struct
{
    const char *Name, *Vertex, *Hull, *Domain, *Geometry, *Pixel;
    D3D12_PRIMITIVE_TOPOLOGY_TYPE Topology;
    BOOL Depth;
    BOOL Linked;
} Cases[] =
{
    { "same",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "pixel stage without position",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS("float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "position last",
      VS("float4 a : A; " P), NULL, NULL, NULL, PS("float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "fewer inputs",
      VS(P "float4 a : A; float4 b : B;"), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "first input left out",
      VS(P "float4 a : A; float4 b : B;"), NULL, NULL, NULL, PS(P "float4 b : B;", "i.b"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "other order",
      VS(P "float4 a : A; float4 b : B;"), NULL, NULL, NULL, PS(P "float4 b : B; float4 a : A;", "i.a + i.b"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "missing output",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A; float4 b : B;", "i.a + i.b"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "missing output, not read",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A; float4 b : B;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "no outputs at all",
      VS(P), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "no outputs at all, not read",
      VS(P), NULL, NULL, NULL, PS(P "float4 a : A;", "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "wider input",
      VS(P "float2 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "wider input, read in part",
      VS(P "float2 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a.xyxy"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "narrower input",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "float2 a : A;", "i.a.xyxy"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "float to uint",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "nointerpolation uint4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "float to uint, not read",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "nointerpolation uint4 a : A;", "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "uint to int",
      VS(P "nointerpolation uint4 a : A;"), NULL, NULL, NULL, PS(P "nointerpolation int4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "int to uint",
      VS(P "nointerpolation int4 a : A;"), NULL, NULL, NULL, PS(P "nointerpolation uint4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "int to float",
      VS(P "nointerpolation int4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "other index",
      VS(P "float4 a : A0;"), NULL, NULL, NULL, PS(P "float4 a : A1;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "other case",
      VS(P "float4 a : Abc;"), NULL, NULL, NULL, PS(P "float4 a : aBC;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "array to elements",
      VS(P "float4 a[2] : A;"), NULL, NULL, NULL, PS(P "float4 a : A0; float4 b : A1;", "i.a + i.b"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "elements to array",
      VS(P "float4 a : A0; float4 b : A1;"), NULL, NULL, NULL, PS(P "float4 a[2] : A;", "i.a[0] + i.a[1]"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "two in a register",
      VS(P "float2 a : A; float2 b : B;"), NULL, NULL, NULL, PS(P "float2 a : A; float2 b : B;", "i.a.xyxy + i.b.xyxy"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "second half of a register alone",
      VS(P "float2 a : A; float2 b : B;"), NULL, NULL, NULL, PS(P "float2 b : B;", "i.b.xyxy"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "first half of a register alone",
      VS(P "float2 a : A; float2 b : B;"), NULL, NULL, NULL, PS(P "float2 a : A;", "i.a.xyxy"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "halves swapped",
      VS(P "float2 a : A; float2 b : B;"), NULL, NULL, NULL, PS(P "float2 b : B; float2 a : A;", "i.a.xyxy + i.b.xyxy"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "constant to linear",
      VS(P "nointerpolation float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "linear to constant",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "nointerpolation float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "position read without output",
      VS("float4 a : A;"), NULL, NULL, NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "position read without output, after an input",
      VS("float4 a : A;"), NULL, NULL, NULL, PS("float4 a : A; " P, "i.p + i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "position never written",
      VS("float4 a : A;"), NULL, NULL, NULL, PS("float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "position declared, not read",
      VS("float4 a : A;"), NULL, NULL, NULL, PS("float4 a : A; " P, "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "position from another register",
      VS("float4 a : A; " P), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a + i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "position register in the way",
      VS("float4 a : A; " P), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "only position from another register",
      VS("float4 a : A; " P), NULL, NULL, NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "primitive id",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A; uint n : SV_PrimitiveID;", "i.a + i.n"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "primitive id in the register of an output",
      VS(P "float4 a : A; float4 b : B;"), NULL, NULL, NULL, PS(P "float4 a : A; uint n : SV_PrimitiveID;", "i.a + i.n"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "primitive id before an input",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "uint n : SV_PrimitiveID; float4 a : A;", "i.a + i.n"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "front face",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A; bool f : SV_IsFrontFace;", "i.f ? i.a : 0"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "sample index",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A; uint s : SV_SampleIndex;", "i.a + i.s"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "layer without output",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A; uint l : SV_RenderTargetArrayIndex;", "i.a + i.l"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "viewport without output",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A; uint l : SV_ViewportArrayIndex;", "i.a + i.l"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "clip distance",
      VS(P "float4 c : SV_ClipDistance; float4 a : A;"), NULL, NULL, NULL, PS(P "float4 c : SV_ClipDistance; float4 a : A;", "i.a + i.c"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "clip distance left out",
      VS(P "float4 c : SV_ClipDistance; float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "clip distance last, left out",
      VS(P "float4 a : A; float4 c : SV_ClipDistance;"), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "clip distance without output",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A; float4 c : SV_ClipDistance;", "i.a + i.c"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "clip distance, wider",
      VS(P "float2 c : SV_ClipDistance;"), NULL, NULL, NULL, PS(P "float4 c : SV_ClipDistance;", "i.c"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "cull distance read as clip distance",
      VS(P "float4 c : SV_CullDistance;"), NULL, NULL, NULL, PS(P "float4 c : SV_ClipDistance;", "i.c"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "clip distance read as plain input",
      VS(P "float4 c : SV_ClipDistance;"), NULL, NULL, NULL, PS(P "float4 c : C;", "i.c"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "min precision input",
      VS(P "float4 a : A;"), NULL, NULL, NULL, PS(P "min16float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "min precision output",
      VS(P "min16float4 a : A;"), NULL, NULL, NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "min precision both",
      VS(P "min16float4 a : A;"), NULL, NULL, NULL, PS(P "min16float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "geometry",
      VS("float4 a : A;"), NULL, NULL, GS("float4 a : A;", "v[0].a.x", P "float4 b : B;"), PS(P "float4 b : B;", "i.b"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "geometry, all inputs",
      VS(P "float4 a : A;"), NULL, NULL, GS(P "float4 a : A;", "v[0].a.x + v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "geometry without position",
      VS(P "float4 a : A;"), NULL, NULL, GS("float4 a : A;", "v[0].a.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry, missing output",
      VS(P), NULL, NULL, GS(P "float4 a : A;", "v[0].a.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry, missing output not read",
      VS(P), NULL, NULL, GS(P "float4 a : A;", "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry, other type",
      VS(P "float4 a : A;"), NULL, NULL, GS(P "uint4 a : A;", "v[0].a.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry, wider input",
      VS(P "float2 a : A;"), NULL, NULL, GS(P "float4 a : A;", "v[0].a.w", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry, narrower input",
      VS(P "float4 a : A;"), NULL, NULL, GS(P "float2 a : A;", "v[0].a.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "geometry, position read without output",
      VS("float4 a : A;"), NULL, NULL, GS(P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "pixel reads past the geometry stage",
      VS(P "float4 a : A;"), NULL, NULL, GS(P, "v[0].p.x", P), PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry layer",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P "uint l : SV_RenderTargetArrayIndex;"), PS(P "uint l : SV_RenderTargetArrayIndex;", "i.l"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "geometry layer, read further on",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P "uint l : SV_RenderTargetArrayIndex; float4 a : A;"), PS(P "float4 a : A; uint l : SV_RenderTargetArrayIndex;", "i.l + i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry layer, not written",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P), PS(P "uint l : SV_RenderTargetArrayIndex;", "i.l"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry viewport, not written",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P), PS(P "uint l : SV_ViewportArrayIndex;", "i.l"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry primitive id",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P "uint n : SV_PrimitiveID;"), PS(P "uint n : SV_PrimitiveID;", "i.n"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "geometry primitive id, not written",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P), PS(P "uint n : SV_PrimitiveID;", "i.n"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry primitive id, other register",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P "float4 a : A; uint n : SV_PrimitiveID;"), PS(P "uint n : SV_PrimitiveID;", "i.n"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "tessellation",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, TRUE },
    { "hull, missing output",
      VS("float4 a : A;"), HS3("float4 a : A; float4 b : B;", "v[i].b.x", H, ""), DS3(H, "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "hull, missing output not read",
      VS("float4 a : A;"), HS3("float4 a : A; float4 b : B;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "hull, other type",
      VS("float4 a : A;"), HS3("uint4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, fewer inputs",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H "float4 k : K;", ""), DS3(H, "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, missing output",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H "float4 k : K;", "v[0].k.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, other type",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3("uint4 h : H;", "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, patch data",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, "float4 q : Q;"), DS3(H, "c.q.x", "float4 q : Q;"), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, TRUE },
    { "domain, patch data left out",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, "float4 q : Q;"), DS3(H, "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, patch data missing",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "c.q.x", "float4 q : Q;"), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, patch data missing, not read",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", "float4 q : Q;"), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, patch data of another type",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, "float4 q : Q;"), DS3(H, "c.q.x", "uint4 q : Q;"), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, four points of three",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS(H, "v[0].h.x", P, "4", "", "tri", "3", "", "float3"), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, three points of four",
      VS("float4 a : A;"), HS("float4 a : A;", "v[0].a.x", H, "4", "", "tri", "3", ""), DS3(H, "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, quad of tri",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS(H, "v[0].h.x", P, "3", "", "quad", "4", "[2]", "float2"), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "hull without domain",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), NULL, NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain without hull",
      VS("float4 a : A;"), NULL, DS3(H, "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "pixel reads past the domain stage",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), NULL, PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "tessellation and geometry",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), GS(P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, TRUE },
    { "geometry reads past the domain stage",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), GS(P "float4 a : A;", "v[0].a.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "no pixel stage",
      VS(P "float4 a : A;"), NULL, NULL, NULL, NULL, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "pixel stage without inputs",
      VS("float4 a : A;"), NULL, NULL, NULL, GREEN, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "no pixel stage and no position",
      VS("float4 a : A;"), NULL, NULL, NULL, NULL, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "domain, narrower input",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3("float2 h : H;", "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, narrower patch data",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, "float4 q : Q;"), DS3(H, "c.q.x", "float2 q : Q;"), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, wider patch data",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, "float2 q : Q;"), DS3(H, "c.q.x", "float4 q : Q;"), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain, two outputs swapped",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H "float4 k : K;", ""), DS3("float4 k : K; " H, "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "domain without points",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), "struct C { float t[3] : SV_TessFactor; float n : SV_InsideTessFactor; }; [domain(\"tri\")] float4 main(C c, float3 w : SV_DomainLocation) : SV_Position { return w.xyzz; }", NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "hull, fewer inputs",
      VS("float4 a : A; float4 b : B;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, TRUE },
    { "tessellation and primitive id",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), NULL, PS(P "uint n : SV_PrimitiveID;", "i.p + i.n"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, TRUE },
    { "geometry, triangles of points",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT, FALSE, FALSE },
    { "geometry, triangles of lines",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE, FALSE, FALSE },
    { "geometry, lines of triangles",
      VS(P), NULL, NULL, GSFROM("line I v[2]", P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry, lines of lines",
      VS(P), NULL, NULL, GSFROM("line I v[2]", P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE, FALSE, TRUE },
    { "geometry, line neighbours of lines",
      VS(P), NULL, NULL, GSFROM("lineadj I v[4]", P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_LINE, FALSE, TRUE },
    { "geometry, triangle neighbours of triangles",
      VS(P), NULL, NULL, GSFROM("triangleadj I v[6]", P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "geometry, points of points",
      VS(P), NULL, NULL, GSFROM("point I v[1]", P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT, FALSE, TRUE },
    { "geometry, points of patches",
      VS(P), NULL, NULL, GSFROM("point I v[1]", P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "geometry, patches of three",
      VS(P), NULL, NULL, "struct I { " P " }; [maxvertexcount(3)] void main(InputPatch<I, 3> v, inout TriangleStream<I> s) { s.Append(v[0]); }", PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "geometry, patches of three from triangles",
      VS(P), NULL, NULL, "struct I { " P " }; [maxvertexcount(3)] void main(InputPatch<I, 3> v, inout TriangleStream<I> s) { s.Append(v[0]); }", PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, FALSE },
    { "geometry, points of tessellated triangles",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), GSFROM("point I v[1]", P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "geometry, lines of tessellated triangles",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), GSFROM("line I v[2]", P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "first stream",
      VS(P), NULL, NULL, GS2(P "float4 a : A;", "float4 b : B;"), PS(P "float4 a : A;", "i.a"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT, FALSE, TRUE },
    { "second stream is not rasterized",
      VS(P), NULL, NULL, GS2(P "float4 a : A;", P "float4 b : B;"), PS(P "float4 b : B;", "i.b"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT, FALSE, FALSE },
    { "patches without tessellation",
      VS(P), NULL, NULL, NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "patches, vertices alone",
      VS(P), NULL, NULL, NULL, NULL, D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, TRUE },
    { "patches, vertices alone without a position",
      VS("float4 a : A;"), NULL, NULL, NULL, NULL, D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, TRUE },
    { "patches, vertices and depth",
      VS(P), NULL, NULL, NULL, NULL, D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, TRUE, FALSE },
    { "patches, pixel shader without inputs",
      VS(P), NULL, NULL, NULL, "float4 main() : SV_Target { return 1; }", D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "patches of points, no pixel shader",
      VS(P), NULL, NULL, GSFROM("point I v[1]", P, "v[0].p.x", P), NULL, D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "patches of three, no pixel shader",
      VS(P), NULL, NULL, "struct I { " P " }; [maxvertexcount(3)] void main(InputPatch<I, 3> v, inout TriangleStream<I> s) { s.Append(v[0]); }", NULL, D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, TRUE },
    { "hull shader alone",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), NULL, NULL, NULL, D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "geometry and front face",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P), PS(P "bool f : SV_IsFrontFace;", "i.f ? i.p : 0"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "geometry and sample index",
      VS(P), NULL, NULL, GS(P, "v[0].p.x", P), PS(P "uint n : SV_SampleIndex;", "i.p + i.n"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "tessellation and front face",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), NULL, PS(P "bool f : SV_IsFrontFace;", "i.f ? i.p : 0"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, TRUE },
    { "geometry, neighbours of tessellated triangles",
      VS("float4 a : A;"), HS3("float4 a : A;", "v[i].a.x", H, ""), DS3(H, "v[0].h.x", ""), GSFROM("triangleadj I v[6]", P, "v[0].p.x", P), PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, FALSE },
    { "hull and primitive id",
      VS("float4 a : A;"), "struct I { float4 a : A; }; struct O { " H " }; struct C { float t[3] : SV_TessFactor; float n : SV_InsideTessFactor; }; C hc(InputPatch<I, 3> v) { C c = (C)0; return c; } [domain(\"tri\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")] [outputcontrolpoints(3)] [patchconstantfunc(\"hc\")] O main(InputPatch<I, 3> v, uint i : SV_OutputControlPointID, uint n : SV_PrimitiveID) { O o; o.h = v[i].a + n; return o; }", "struct I { " H " }; struct C { float t[3] : SV_TessFactor; float n : SV_InsideTessFactor; }; [domain(\"tri\")] float4 main(C c, uint n : SV_PrimitiveID, float3 w : SV_DomainLocation, const OutputPatch<I, 3> v) : SV_Position { return v[0].h * n + w.xyzz; }", NULL, PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_PATCH, FALSE, TRUE },
    { "geometry and system inputs",
      VS(P), NULL, NULL, "struct I { " P " }; [instance(2)] [maxvertexcount(3)] void main(triangle I v[3], uint n : SV_PrimitiveID, uint m : SV_GSInstanceID, inout TriangleStream<I> s) { I o = v[0]; o.p.x += n + m; s.Append(o); }", PS(P, "i.p"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "pixel coverage",
      VS(P), NULL, NULL, NULL, PS(P "uint c : SV_Coverage;", "i.p + i.c"), D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, FALSE, TRUE },
    { "depth without position",
      VS("float4 a : A;"), NULL, NULL, NULL, NULL, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, TRUE, FALSE },
    { "depth",
      VS(P), NULL, NULL, NULL, NULL, D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE, TRUE, TRUE },
};

#define Z "float4 z : Z; "
#define Q "float4 q : Q; "
#define A "float4 a : A; "
#define NO_STREAM D3D12_SO_NO_RASTERIZED_STREAM
static const char StreamVertex[] = VS(P);

/* Pipelines that capture Z of the first stream and draw one of two streams. */
static const struct
{
    const char *Name, *Geometry, *Pixel;
    UINT Rasterized;
    BOOL Depth, Linked;
} StreamCases[] =
{
    { "draw the first", GS2(Z P A, Z Q A), PS(Z P A, "i.a"), 0, FALSE, TRUE },
    { "draw the second, equal streams", GS2(Z Q A, Z P A), PS(Z P A, "i.a"), 1, FALSE, FALSE },
    { "draw the second, position in both", GS2(Z P A, Z P A), PS(Z P A, "i.a"), 1, FALSE, TRUE },
    { "draw the second, pixel reads the first", GS2(Z P A, Z P Q), PS(Z P A, "i.a"), 1, FALSE, TRUE },
    { "draw the second, pixel reads the second", GS2(Z P A, Z P Q), PS(Z P Q, "i.q"), 1, FALSE, FALSE },
    { "draw the second, pixel reads nothing", GS2(Z A, Z P Q), "float4 main() : SV_Target { return 1; }", 1, FALSE, TRUE },
    { "draw the second, position only in the first", GS2(Z P, Z Q), "float4 main() : SV_Target { return 1; }", 1, FALSE, TRUE },
    { "draw the first, position only in the second", GS2(Z Q, Z P), "float4 main() : SV_Target { return 1; }", 0, FALSE, TRUE },
    { "draw the second, no position", GS2(Z Q, Z A), "float4 main() : SV_Target { return 1; }", 1, FALSE, FALSE },
    { "draw nothing, pixel reads the first", GS2(Z P A, Z P Q), PS(Z P A, "i.a"), NO_STREAM, FALSE, TRUE },
    { "draw nothing, pixel reads the second", GS2(Z P A, Z P Q), PS(Z P Q, "i.q"), NO_STREAM, FALSE, TRUE },
    { "draw nothing, no position", GS2(Z A, Z Q), "float4 main() : SV_Target { return 1; }", NO_STREAM, FALSE, TRUE },
    { "depth of the second", GS2(Z A, Z P Q), NULL, 1, TRUE, TRUE },
    { "depth of the second, position only in the first", GS2(Z P A, Z Q), NULL, 1, TRUE, TRUE },
    { "depth of the second, no position", GS2(Z A, Z Q), NULL, 1, TRUE, FALSE },
    { "depth of nothing", GS2(Z A, Z Q), NULL, NO_STREAM, TRUE, TRUE },
    { "draw a third", GS2(Z P A, Z P A), PS(Z P A, "i.a"), 2, FALSE, FALSE },
    { "draw a third, no pixel shader", GS2(Z P A, Z P A), NULL, 2, FALSE, FALSE },
    { "draw the second of one", GS(P, "v[0].p.x", Z P), PS(Z P, "i.z"), 1, FALSE, FALSE },
};

static void Compile(const char *Name, const char *Source, const char *Target, ID3DBlob **Code)
{
    ID3DBlob *Messages = NULL;
    HRESULT Hr;

    if (!Source)
        return;
    Hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, "main", Target, 0, 0, Code, &Messages);
    ok(Hr == S_OK, "%s, %s: %#lx %s\n", Name, Target, Hr, Messages ? (char *)Messages->GetBufferPointer() : "");
    if (Messages)
        Messages->Release();
}

static D3D12_SHADER_BYTECODE Bytecode(ID3DBlob *Code)
{
    const D3D12_SHADER_BYTECODE Result = { Code ? Code->GetBufferPointer() : NULL, Code ? Code->GetBufferSize() : 0 };
    return Result;
}

static void CheckCase(ID3D12Device *Device, ID3D12RootSignature *Root, UINT Index)
{
    const char *const Name = Cases[Index].Name;
    const char *const Sources[5] = { Cases[Index].Vertex, Cases[Index].Hull, Cases[Index].Domain, Cases[Index].Geometry, Cases[Index].Pixel };
    static const char *const Targets[5] = { "vs_5_0", "hs_5_0", "ds_5_0", "gs_5_0", "ps_5_0" };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
    ID3D12PipelineState *State = NULL;
    ID3DBlob *Code[5] = {};
    HRESULT Hr;

    for (UINT Stage = 0; Stage < 5; Stage++)
        Compile(Name, Sources[Stage], Targets[Stage], &Code[Stage]);
    Desc.pRootSignature = Root;
    Desc.VS = Bytecode(Code[0]);
    Desc.HS = Bytecode(Code[1]);
    Desc.DS = Bytecode(Code[2]);
    Desc.GS = Bytecode(Code[3]);
    Desc.PS = Bytecode(Code[4]);
    Desc.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    Desc.SampleMask = ~0u;
    Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    Desc.RasterizerState.DepthClipEnable = TRUE;
    Desc.PrimitiveTopologyType = Cases[Index].Topology;
    Desc.NumRenderTargets = 1;
    Desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    if (Cases[Index].Depth)
    {
        Desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        Desc.DepthStencilState.DepthEnable = TRUE;
        Desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        Desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    }
    Hr = Device->CreateGraphicsPipelineState(&Desc, __uuidof(ID3D12PipelineState), (void **)&State);
    ok(Hr == (Cases[Index].Linked ? S_OK : E_INVALIDARG), "%s: %#lx\n", Name, Hr);
    if (State)
        State->Release();
    for (UINT Stage = 0; Stage < 5; Stage++)
        if (Code[Stage])
            Code[Stage]->Release();
}

static void CheckStreamCase(ID3D12Device *Device, ID3D12RootSignature *Root, UINT Index)
{
    static const D3D12_SO_DECLARATION_ENTRY Entry = { 0, "Z", 0, 0, 4, 0 };
    static const UINT Stride = 16;
    const char *const Name = StreamCases[Index].Name;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC Desc = {};
    ID3DBlob *Vertex = NULL, *Geometry = NULL, *Pixel = NULL;
    ID3D12PipelineState *State = NULL;
    HRESULT Hr;

    Compile(Name, StreamVertex, "vs_5_0", &Vertex);
    Compile(Name, StreamCases[Index].Geometry, "gs_5_0", &Geometry);
    Compile(Name, StreamCases[Index].Pixel, "ps_5_0", &Pixel);
    Desc.pRootSignature = Root;
    Desc.VS = Bytecode(Vertex);
    Desc.GS = Bytecode(Geometry);
    Desc.PS = Bytecode(Pixel);
    Desc.StreamOutput = { &Entry, 1, &Stride, 1, StreamCases[Index].Rasterized };
    Desc.SampleMask = ~0u;
    Desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    Desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    Desc.PrimitiveTopologyType = strstr(StreamCases[Index].Geometry, "triangle I") ? D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE
                                                                                : D3D12_PRIMITIVE_TOPOLOGY_TYPE_POINT;
    Desc.SampleDesc.Count = 1;
    if (Pixel)
    {
        Desc.NumRenderTargets = 1;
        Desc.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
    }
    if (StreamCases[Index].Depth)
    {
        Desc.DSVFormat = DXGI_FORMAT_D32_FLOAT;
        Desc.DepthStencilState.DepthEnable = TRUE;
        Desc.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        Desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
    }
    Hr = Device->CreateGraphicsPipelineState(&Desc, __uuidof(ID3D12PipelineState), (void **)&State);
    ok(Hr == (StreamCases[Index].Linked ? S_OK : E_INVALIDARG), "%s: %#lx\n", Name, Hr);
    if (State)
        State->Release();
    if (Pixel)
        Pixel->Release();
    if (Geometry)
        Geometry->Release();
    if (Vertex)
        Vertex->Release();
}

START_TEST(stage_linkage)
{
    D3D12_ROOT_SIGNATURE_DESC Desc = { 0, NULL, 0, NULL, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_STREAM_OUTPUT };
    ID3D12RootSignature *Root = NULL;
    ID3D12Device *Device;
    ID3DBlob *Blob = NULL;
    HRESULT Hr;

    Device = d3d12_test_create_device();
    if (!Device)
    {
        skip("no Direct3D 12 device\n");
        return;
    }
    Hr = D3D12SerializeRootSignature(&Desc, D3D_ROOT_SIGNATURE_VERSION_1_0, &Blob, NULL);
    ok(Hr == S_OK, "root signature: %#lx\n", Hr);
    Hr = Device->CreateRootSignature(0, Blob->GetBufferPointer(), Blob->GetBufferSize(), __uuidof(ID3D12RootSignature), (void **)&Root);
    ok(Hr == S_OK, "root signature: %#lx\n", Hr);
    Blob->Release();
    for (UINT Index = 0; Root && Index < ARRAYSIZE(Cases); Index++)
        CheckCase(Device, Root, Index);
    for (UINT Index = 0; Root && Index < ARRAYSIZE(StreamCases); Index++)
        CheckStreamCase(Device, Root, Index);
    if (Root)
        Root->Release();
    Device->Release();
}
