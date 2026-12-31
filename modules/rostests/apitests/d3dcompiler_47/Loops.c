/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which loops stay loops in compiled shaders and how strict maths is marked
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define COBJMACROS
#include <apitest.h>
#include <stdio.h>
#include <string.h>
#include <initguid.h>
#include <d3d11.h>
#include <d3dcompiler.h>

#define TAG_SHEX 0x58454853
#define TAG_SHDR 0x52444853
#define OP_CUSTOMDATA 0x35
#define OP_ADD 0x00
#define OP_LOOP 0x30
#define OP_LT 0x31
#define OP_MAX 0x34
#define OP_MUL 0x38
#define OP_DCL_GLOBAL_FLAGS 0x6a
#define REFACTORING_ALLOWED (1u << 11)
#define PRECISE_MASK (0xfu << 19)
#define PRECISE_SHIFT 19
#define WRITE_MASK_SHIFT 4
#define MATHS 4
#define VALUES 16

typedef struct _CODE_FACTS
{
    UINT Loops;
    UINT Multiplications;
    UINT PreciseMultiplications;
    UINT Components[MATHS][2];
    BOOL StrayPrecise;
    BOOL Refactoring;
} CODE_FACTS;

static const char ComputeSource[] =
    "RWByteAddressBuffer o : register(u0);\n"
    "ByteAddressBuffer s : register(t0);\n"
    "Texture2D t : register(t1);\n"
    "Texture2D ta[4] : register(t4);\n"
    "cbuffer c : register(b0) { uint k; float f; float4 v; uint4 arr[4]; };\n"
    "groupshared uint gs[16];\n"
    "[numthreads(16, 1, 1)]\n"
    "void main(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    uint a = id.x; float g = f; float4 w = v;\n"
    "    ATTRIBUTE for (uint i = 0; i < 4; ++i) { BODY }\n"
    "    o.Store(id.x * 4, a + (uint)(g + w.x));\n"
    "}\n";

static const char ArraySource[] =
    "RWByteAddressBuffer o : register(u0);\n"
    "ByteAddressBuffer s : register(t0);\n"
    "Texture2D ta[8] : register(t4);\n"
    "cbuffer c : register(b0) { uint k; };\n"
    "[numthreads(16, 1, 1)]\n"
    "void main(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    uint a = id.x; uint r[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };\n"
    "    ATTRIBUTE for (uint i = 0; i < COUNT; ++i) { BODY }\n"
    "    o.Store(id.x * 4, a + r[1] * 3 + r[k & 7]);\n"
    "}\n";

typedef struct _LOOP_TEST
{
    const char *Body;
    UINT Loops;
} LOOP_TEST;

static const LOOP_TEST LoopTests[] =
{
    { "a ^= a << 3;", 0 },
    { "a += k * i;", 0 },
    { "a += arr[i].x;", 0 },
    { "g = g * f + 1;", 0 },
    { "g = rsqrt(g) + i;", 0 },
    { "w = normalize(w) * f;", 0 },
    { "a |= (a == i) << i;", 0 },
    { "if (i == 1) continue; a ^= a << 2;", 0 },
    { "if (i >= 1) break; a += s.Load(a & 63);", 0 },
    { "[unroll] for (uint j = 0; j < 2; ++j) a ^= a << (j + 1);", 0 },
    { "g += ta[i].Load(int3(0, 0, 0)).x;", 0 },
    { "g += t.Load(int3(0, 0, 0), int2(i, 0)).x;", 0 },
    { "a += s.Load(i * 4);", 1 },
    { "g += t.Load(int3(i, 0, 0)).x;", 1 },
    { "o.Store(i * 4 + 64, a);", 1 },
    { "o.InterlockedAdd(64, a);", 1 },
    { "InterlockedAdd(gs[i], 1, a);", 1 },
    { "if (a == i) a += k;", 1 },
    { "a = a == i ? k : a;", 1 },
    { "if (a == k + i) break; a += 5;", 1 },
    { "if (i == 2) a += s.Load(4); a ^= a << 1;", 1 },
    { "a /= (k + i);", 1 },
    { "a = countbits(a) + i;", 1 },
    { "a = firstbithigh(a);", 1 },
    { "g = sqrt(g) + i;", 1 },
    { "g = log2(g);", 1 },
    { "g = cos(g);", 1 },
    { "for (uint j = 0; j < 3; ++j) a ^= a << j;", 1 },
    { "for (uint j = 0; j < 3; ++j) a += s.Load(j * 4 + i * 4);", 2 },
};

/* An array in a variable is a reason to unroll only when that makes every index constant */
static const LOOP_TEST ArrayTests[] =
{
    { "r[i] += s.Load(i * 4);", 0 },
    { "a += r[i] * s.Load(i * 4);", 0 },
    { "switch (s.Load(i * 4)) { case 0: r[i] = 1; break; case 1: r[i + 1] = 2; break; }", 0 },
    { "a += r[s.Load(i * 4) & 7];", 1 },
    { "r[s.Load(i * 4) & 7] += i;", 1 },
    { "a += r[(i + k) & 7];", 1 },
    { "r[i] += s.Load(i * 4); a += r[s.Load(i * 4) & 7];", 1 },
    { "if (i == 0) a += r[s.Load(i * 4) & 7]; else r[i] += s.Load(i * 4);", 1 },
    { "if (i == 3) { a += r[s.Load(i * 4) & 7]; break; } r[i] += 1;", 1 },
    { "switch (s.Load(i * 4)) { case 0: r[i] = 1; break; case 1: r[a & 7] = 2; break; }", 1 },
    { "for (uint j = 0; j < 4; ++j) r[j] += s.Load(i * 4 + j * 4);", 1 },
    { "for (uint j = 0; j < 4; ++j) r[i] += s.Load(j * 4);", 2 },
    { "for (uint j = 0; j < k; ++j) r[i] += s.Load(j * 4);", 2 },
    { "for (uint j = 0; j < k; ++j) r[j & 7] += s.Load(i * 4);", 2 },
    { "a += (uint)ta[i].Load(int3(0, 0, 0)).x; a += r[s.Load(i * 4) & 7];", 0 },
};

static const char StrictSource[] =
    "RWByteAddressBuffer o : register(u0);\n"
    "cbuffer c : register(b0) { float f; };\n"
    "[numthreads(1, 1, 1)]\n"
    "void main(uint3 id : SV_DispatchThreadID)\n"
    "{\n"
    "    QUALIFIER float g = f * id.x;\n"
    "    o.Store(0, asuint(g));\n"
    "}\n";

static const char PixelSource[] =
    "float f;\n"
    "RESOURCE\n"
    "float4 main(float4 p : TEXCOORD0) : SV_Target { return p * f VALUE; }\n";

static const UINT MathsOpcodes[MATHS] = { OP_ADD, OP_MUL, OP_MAX, OP_LT };
static const char * const MathsNames[MATHS] = { "add", "mul", "max", "lt" };

static const char PreciseGlobals[] =
    "float f, g, h; float4 v; int n, k; float4x4 m; Texture2D t; SamplerState s;\n";

#define MAIN(Body) "float4 main(float4 p : TEXCOORD0) : SV_Target { " Body " }"

/* RefactoringInModel41 is FALSE when a precise variable gets a computed value,
 * even when nothing uses it. Components has for each operation of MathsOpcodes
 * how many components it writes and how many of them are precise. */
static const struct
{
    const char *Name, *Source;
    BOOL RefactoringInModel41;
    UINT Components[MATHS][2];
} PreciseTests[] =
{
    { "none", MAIN("float x = p.x * f; float y = p.y * g; return float4(x, y, 0, 1);"),
      TRUE, { { 0, 0 }, { 2, 0 }, { 0, 0 }, { 0, 0 } } },
    { "mixed", MAIN("precise float x = p.x * f; float y = p.y * g; return float4(x, y, 0, 1);"),
      FALSE, { { 0, 0 }, { 2, 1 }, { 0, 0 }, { 0, 0 } } },
    { "reader", MAIN("precise float x = p.x * f; float y = x * g; return float4(x, y, 0, 1);"),
      FALSE, { { 0, 0 }, { 2, 1 }, { 0, 0 }, { 0, 0 } } },
    { "max reader", MAIN("precise float u = p.x + f; float x = max(u, p.y * g); return float4(x, 0, 0, 1);"),
      FALSE, { { 1, 1 }, { 1, 0 }, { 1, 0 }, { 0, 0 } } },
    { "unused", MAIN("precise float u = 1; float x = p.x * f; float y = p.y * g; return float4(x, y, 0, 1);"),
      TRUE, { { 0, 0 }, { 2, 0 }, { 0, 0 }, { 0, 0 } } },
    { "unused calc", MAIN("precise float u = p.x * f; float x = p.x * f; float y = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 0 }, { 0, 0 }, { 0, 0 } } },
    { "chain", MAIN("float a = p.x * f; precise float x = a + g; float y = max(p.y, h); return float4(x, y, 0, 1);"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } } },
    { "assign later", MAIN("precise float x; x = p.x * f; float y = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "compound", MAIN("precise float x = p.x; x *= f; float y = p.y; y += g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "overwritten", MAIN("float a = p.x * f; float y = a; a = p.y + g; precise float x = a; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 1 }, { 1, 0 }, { 0, 0 }, { 0, 0 } } },
    { "reassign", MAIN("precise float x = p.x * f; float y = x; x = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "reused", MAIN("float a; [branch] if (p.x > f) a = p.x * f; else a = p.y; precise float x = a; [branch] if (p.y > g) a = max(a, g); else a = a + h; return float4(x, a, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 1, 0 }, { 2, 1 } } },
    { "swizzle write", MAIN("precise float2 x; x.yx = float2(p.x * f, p.y + g); return float4(x, max(p.zw, h));"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 2, 0 }, { 0, 0 } } },
    { "component write", MAIN("precise float4 w = 0; w.x = p.x * f; float y = p.y + g; return float4(w.x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "vector part", MAIN("float4 w; w.x = p.x * f; w.y = p.y + g; w.zw = max(p.zw, h); precise float2 x = w.xz; return float4(x, w.yw);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 2, 1 }, { 0, 0 } } },
    { "call", "float fn(float a) { return a * f; } "
      MAIN("precise float x = fn(p.x); float y = fn(p.y); return float4(x, y, 0, 1);"),
      FALSE, { { 0, 0 }, { 2, 1 }, { 0, 0 }, { 0, 0 } } },
    { "call inside", "float fn(float a) { precise float q = a * f; return q; } "
      MAIN("float x = fn(p.x); float y = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "call return", "precise float fn(float a) { return a * f; } "
      MAIN("float x = fn(p.x); float y = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "call out", "void fn(float a, out precise float r) { r = a * f; } "
      MAIN("float x; fn(p.x, x); float y = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "call inout", "void fn(inout float r) { r = r * f; } "
      MAIN("precise float x = p.x; fn(x); float y = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "param assign", "float fn(precise float a) { a = a * f; return a; } "
      MAIN("float x = fn(p.x); float y = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "param reader", "float fn(precise float a) { return max(a, g); } "
      MAIN("float x = fn(p.x * f); return float4(x, 0, 0, 1);"),
      FALSE, { { 0, 0 }, { 1, 1 }, { 1, 0 }, { 0, 0 } } },
    { "param inout", "void fn(inout precise float a) { a = a * f; } "
      MAIN("float x = p.x + g; fn(x); float y = max(p.y, g); return float4(x, y, 0, 1);"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } } },
    { "branch", MAIN("precise float x; [branch] if (p.z * h > 0) x = p.x + f; else x = max(p.x, g); return float4(x, 0, 0, 1);"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 1, 1 }, { 1, 1 } } },
    { "branch both", MAIN("precise float x = p.x; float y = p.y; [branch] if (p.y > 0) { x = p.x * f; y = p.y + g; } return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 1, 1 } } },
    { "other branch", MAIN("precise float x = p.x * f; float y; [branch] if (p.y + g > 0) y = max(p.y, h); else y = p.z; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 1, 0 }, { 1, 0 } } },
    { "nested if", MAIN("precise float x = p.x; [branch] if (p.y * g > 0) { [branch] if (p.z + h > 0) x = max(p.x, f); } return float4(x, 0, 0, 1);"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 1, 1 }, { 2, 2 } } },
    { "flatten", MAIN("precise float x; [flatten] if (p.z * h > 0) x = p.x + f; else x = max(p.x, g); return float4(x, 0, 0, 1);"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 1, 1 }, { 1, 1 } } },
    { "switch", MAIN("precise float x; [branch] switch (n + k) { case 0: x = p.x * f; break; case 1: x = max(p.x, g); break; default: x = p.x; break; } float y = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 1, 1 }, { 0, 0 } } },
    { "loop", MAIN("precise float x = 0; float y = 0; [loop] for (int i = 0; i < n; ++i) { x += p.x * f; y = max(y, p.y) - g; } return float4(x, y, 0, 1);"),
      FALSE, { { 2, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } } },
    { "loop carried", MAIN("float a = p.x, b = p.y; [loop] for (int i = 0; i < n; ++i) { a = a * f; b = b + g; } precise float x = a; return float4(x, b, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "loop swap", MAIN("float a = p.x, b = p.y; [loop] for (int i = 0; i < n; ++i) { float q = a; a = b * f; b = q + g; } precise float x = a; return float4(x, 0, 0, 1);"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "loop break", MAIN("precise float x = p.x; [loop] for (int i = 0; i < n; ++i) { x = max(x, f); if (p.y * g > i) break; } return float4(x, 0, 0, 1);"),
      FALSE, { { 0, 0 }, { 1, 1 }, { 1, 1 }, { 1, 1 } } },
    { "loop continue", MAIN("precise float x = p.x; [loop] for (int i = 0; i < n; ++i) { if (p.y * g > i) continue; x = max(x, f); } return float4(x, 0, 0, 1);"),
      FALSE, { { 0, 0 }, { 1, 1 }, { 1, 1 }, { 1, 1 } } },
    { "loop other", MAIN("precise float x = p.x * f; float y = p.y; [loop] for (int i = 0; i < n; ++i) y = y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "loop reused", MAIN("float a = p.x; [loop] for (int i = 0; i < n; ++i) a = a * f; precise float x = a; [loop] for (int j = 0; j < k; ++j) a = a + g; return float4(x, a, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "nested loop", MAIN("precise float x = p.x; float y = p.y; [loop] for (int i = 0; i < n; ++i) { [loop] for (int j = 0; j < k; ++j) y = y + g; x = x * f; } return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "unroll", MAIN("precise float x = 0; float y = 0; [unroll] for (int i = 0; i < 2; ++i) { x += p[i] * f; y = max(y, p[i]); } return float4(x, y, 0, 1);"),
      FALSE, { { 1, 1 }, { 2, 2 }, { 2, 0 }, { 0, 0 } } },
    { "member", "struct S { precise float a; float b; }; "
      MAIN("S q; q.a = p.x * f; q.b = p.y + g; return float4(q.a, q.b, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "struct", "struct S { float a; float b; }; "
      MAIN("precise S q; q.a = p.x * f; q.b = p.y + g; float z = max(p.z, h); return float4(q.a, q.b, z, 1);"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } } },
    { "struct copy", "struct S { float a; float b; }; "
      MAIN("S q; q.a = p.x * f; q.b = p.y + g; S r = q; precise float x = r.a; return float4(x, r.b, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "struct init", "struct S { precise float a; float b; }; "
      MAIN("S q = { p.x * f, p.y + g }; return float4(q.a, q.b, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "nested member", "struct I { precise float a; float b; }; struct S { I i; float c; }; "
      MAIN("S q; q.i.a = p.x * f; q.i.b = p.y + g; q.c = max(p.z, h); return float4(q.i.a, q.i.b, q.c, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 1, 0 }, { 0, 0 } } },
    { "array", MAIN("float a[4] = { p.x * f, p.y + g, 1, 2 }; precise float x = a[0]; return float4(x, a[1], 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "array dynamic", MAIN("float a[4] = { p.x, p.y, 1, 2 }; a[n] = p.x * f; a[k] = p.y + g; precise float x = a[1]; return float4(x, max(a[2], h), 0, 1);"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } } },
    { "array member", "struct S { precise float a; float b; }; "
      MAIN("S q[2]; q[0].a = p.x * f; q[0].b = p.y + g; q[1] = q[0]; return float4(q[1].a, q[1].b, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "array precise", MAIN("precise float a[2] = { p.x * f, p.y + g }; float b[2] = { max(p.z, h), 1 }; return float4(a[0], a[1], b[0], b[1]);"),
      FALSE, { { 1, 1 }, { 1, 1 }, { 1, 0 }, { 0, 0 } } },
    { "static", "static precise float x; " MAIN("x = p.x * f; float y = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "entry return", "precise float4 main(float4 p : TEXCOORD0) : SV_Target { return p * f; }",
      FALSE, { { 0, 0 }, { 4, 4 }, { 0, 0 }, { 0, 0 } } },
    { "entry out", "void main(float4 p : TEXCOORD0, out precise float4 a : SV_Target0, out float4 b : SV_Target1) { a = p * f; b = p + g; }",
      FALSE, { { 4, 0 }, { 4, 4 }, { 0, 0 }, { 0, 0 } } },
    { "entry member", "struct O { precise float4 a : SV_Target0; float4 b : SV_Target1; }; O main(float4 p : TEXCOORD0) { O o; o.a = p * f; o.b = p + g; return o; }",
      FALSE, { { 4, 0 }, { 4, 4 }, { 0, 0 }, { 0, 0 } } },
    { "entry struct", "struct O { float4 a : SV_Target0; float4 b : SV_Target1; }; precise O main(float4 p : TEXCOORD0) { O o; o.a = p * f; o.b = p + g; return o; }",
      FALSE, { { 4, 4 }, { 4, 4 }, { 0, 0 }, { 0, 0 } } },
    { "entry in", "float4 main(precise float4 p : TEXCOORD0) : SV_Target { return p * f; }",
      FALSE, { { 0, 0 }, { 4, 0 }, { 0, 0 }, { 0, 0 } } },
    { "lerp", MAIN("precise float x = lerp(p.x, f, p.z); float y = max(p.y, g); return float4(x, y, 0, 1);"),
      FALSE, { { 2, 2 }, { 1, 1 }, { 1, 0 }, { 0, 0 } } },
    { "normalize", MAIN("precise float3 x = normalize(p.xyz); float y = p.y + g; return float4(x, y);"),
      FALSE, { { 1, 0 }, { 3, 3 }, { 0, 0 }, { 0, 0 } } },
    { "sample", MAIN("precise float x = t.Sample(s, p.xy * f).x; return float4(x, 0, 0, 1);"),
      FALSE, { { 0, 0 }, { 2, 2 }, { 0, 0 }, { 0, 0 } } },
    { "derivative", MAIN("precise float x = ddx(p.x * f); return float4(x, p.y + g, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "cast", MAIN("precise int x = (int)(p.x * f); float y = p.y + g; return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
    { "matrix var", MAIN("float4x4 q = m * f; precise float x = q[1][2]; return float4(x, q[0][0], 0, 1);"),
      FALSE, { { 0, 0 }, { 2, 1 }, { 0, 0 }, { 0, 0 } } },
    { "clip", MAIN("precise float x = p.x * f; clip(p.y + g); return float4(x, 0, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 1, 0 } } },
    { "saturate", MAIN("precise float x = saturate(p.x * f); float y = saturate(p.y + g); return float4(x, y, 0, 1);"),
      FALSE, { { 1, 0 }, { 1, 1 }, { 0, 0 }, { 0, 0 } } },
};

static ID3D10Blob *Compile(
const char *Source, const D3D_SHADER_MACRO *Macros, const char *Profile, UINT Flags)
{
    ID3D10Blob *Code = NULL, *Errors = NULL;
    HRESULT Hr;

    Hr = D3DCompile(Source, strlen(Source), NULL, Macros, NULL, "main", Profile, Flags, 0, &Code, &Errors);
    ok(Hr == S_OK, "%s, %s: D3DCompile: %#lx %s\n", Macros[0].Definition, Profile, Hr,
       Errors ? (char *)ID3D10Blob_GetBufferPointer(Errors) : "");
    if (Errors)
        ID3D10Blob_Release(Errors);
    return Hr == S_OK ? Code : NULL;
}

static UINT CountBits(UINT Mask)
{
    UINT Count = 0;

    for (; Mask; Mask &= Mask - 1)
        Count++;
    return Count;
}

static void ReadCode(ID3D10Blob *Code, CODE_FACTS *Facts)
{
    const UINT *Data = ID3D10Blob_GetBufferPointer(Code);
    UINT Chunk, Position, End, Length, i;

    memset(Facts, 0, sizeof(*Facts));
    for (Chunk = 0; Chunk < Data[7]; Chunk++)
    {
        const UINT *Part = Data + Data[8 + Chunk] / sizeof(UINT);

        if (Part[0] != TAG_SHEX && Part[0] != TAG_SHDR)
            continue;
        End = 2 + Part[3];
        for (Position = 4; Position < End; Position += Length)
        {
            UINT Token = Part[Position];

            Length = (Token & 0x7ff) == OP_CUSTOMDATA ? Part[Position + 1] : (Token >> 24) & 0x7f;
            ok(Length != 0, "an instruction has no length\n");
            if (Length == 0)
                return;
            for (i = 0; i < MATHS; i++)
            {
                UINT Operand = Position + 1, Written, Precise = (Token & PRECISE_MASK) >> PRECISE_SHIFT;

                if ((Token & 0x7ff) != MathsOpcodes[i])
                    continue;
                while (Part[Operand - 1] & 0x80000000)
                    Operand++;
                Written = (Part[Operand] >> WRITE_MASK_SHIFT) & 0xf;
                Facts->Components[i][0] += CountBits(Written);
                Facts->Components[i][1] += CountBits(Precise & Written);
                if (Precise & ~Written)
                    Facts->StrayPrecise = TRUE;
            }
            switch (Token & 0x7ff)
            {
                case OP_LOOP:
                    Facts->Loops++;
                    break;
                case OP_MUL:
                    Facts->Multiplications++;
                    if (Token & PRECISE_MASK)
                        Facts->PreciseMultiplications++;
                    break;
                case OP_DCL_GLOBAL_FLAGS:
                    Facts->Refactoring = (Token & REFACTORING_ALLOWED) != 0;
                    break;
            }
        }
    }
}

static void CountLoops(const char *Source, const LOOP_TEST *Tests, UINT Count)
{
    D3D_SHADER_MACRO Macros[] = { { "BODY" }, { "ATTRIBUTE", "" }, { "COUNT", "4" }, { NULL } };
    ID3D10Blob *Code;
    CODE_FACTS Facts;
    UINT i;

    for (i = 0; i < Count; i++)
    {
        Macros[0].Definition = Tests[i].Body;
        Code = Compile(Source, Macros, "cs_5_0", 0);
        if (Code == NULL)
            continue;
        ReadCode(Code, &Facts);
        ok(Facts.Loops == Tests[i].Loops, "%s: %u loops, expected %u\n", Tests[i].Body, Facts.Loops, Tests[i].Loops);
        ID3D10Blob_Release(Code);
    }
}

static void TestLoops(void)
{
    D3D_SHADER_MACRO Macros[] = { { "BODY" }, { "ATTRIBUTE", "" }, { "COUNT" }, { NULL } };
    ID3D10Blob *Code;
    CODE_FACTS Facts;
    UINT i;

    CountLoops(ComputeSource, LoopTests, ARRAYSIZE(LoopTests));
    CountLoops(ArraySource, ArrayTests, ARRAYSIZE(ArrayTests));

    Macros[0].Definition = "a += r[s.Load(i * 4) & 7];";
    for (i = 1; i <= 2; i++)
    {
        Macros[2].Definition = i == 1 ? "1" : "2";
        Code = Compile(ArraySource, Macros, "cs_5_0", 0);
        if (Code == NULL)
            continue;
        ReadCode(Code, &Facts);
        ok(Facts.Loops == i - 1, "%u iterations: %u loops\n", i, Facts.Loops);
        ID3D10Blob_Release(Code);
    }

    Macros[0].Definition = "a += s.Load(i * 4);";
    Macros[1].Definition = "[unroll]";
    Code = Compile(ComputeSource, Macros, "cs_5_0", 0);
    if (Code)
    {
        ReadCode(Code, &Facts);
        ok(Facts.Loops == 0, "[unroll]: %u loops\n", Facts.Loops);
        ID3D10Blob_Release(Code);
    }
    Macros[1].Definition = "";
    Code = Compile(ComputeSource, Macros, "cs_5_0", D3DCOMPILE_AVOID_FLOW_CONTROL);
    if (Code)
    {
        ReadCode(Code, &Facts);
        ok(Facts.Loops == 0, "D3DCOMPILE_AVOID_FLOW_CONTROL: %u loops\n", Facts.Loops);
        ID3D10Blob_Release(Code);
    }
    Macros[0].Definition = "g += ta[i].Load(int3(0, 0, 0)).x;";
    Code = Compile(ComputeSource, Macros, "cs_5_1", 0);
    if (Code)
    {
        ReadCode(Code, &Facts);
        ok(Facts.Loops == 1, "an array of textures in shader model 5.1: %u loops\n", Facts.Loops);
        ID3D10Blob_Release(Code);
    }
}

static void TestStrictness(void)
{
    static const char * const Profiles[] = { "cs_4_0", "cs_4_1", "cs_5_0", "cs_5_1" };
    static const struct
    {
        const char *Qualifier;
        UINT Flags;
        BOOL Precise;
    } Tests[] =
    {
        { "", 0, FALSE },
        { "precise", 0, TRUE },
        { "", D3DCOMPILE_IEEE_STRICTNESS, TRUE },
    };
    static const struct
    {
        const char *Profile, *Resource, *Value;
        UINT Flags;
        BOOL Refactoring;
    } PixelTests[] =
    {
        { "ps_4_0", "", "", 0, FALSE },
        { "ps_4_0", "ByteAddressBuffer b;", "+ b.Load(0)", 0, TRUE },
        { "ps_4_0", "ByteAddressBuffer b;", "+ b.Load(0)", D3DCOMPILE_IEEE_STRICTNESS, FALSE },
        { "ps_4_1", "", "", 0, TRUE },
        { "ps_4_1", "", "", D3DCOMPILE_IEEE_STRICTNESS, FALSE },
        { "ps_5_0", "", "", D3DCOMPILE_IEEE_STRICTNESS, TRUE },
    };
    D3D_SHADER_MACRO PixelMacros[] = { { "RESOURCE" }, { "VALUE" }, { NULL } };
    D3D_SHADER_MACRO Macros[] = { { "QUALIFIER" }, { NULL } };
    ID3D10Blob *Code;
    CODE_FACTS Facts;
    UINT i, j;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        for (j = 0; j < ARRAYSIZE(Profiles); j++)
        {
            BOOL Precise = Tests[i].Precise && Profiles[j][3] == '5';

            Macros[0].Definition = Tests[i].Qualifier;
            Code = Compile(StrictSource, Macros, Profiles[j], Tests[i].Flags);
            if (Code == NULL)
                continue;
            ReadCode(Code, &Facts);
            ok(Facts.Refactoring == (Profiles[j][3] == '5' || !Tests[i].Precise), "%s \"%s\" flags %#x: the driver may simplify the maths: %d\n",
               Profiles[j], Tests[i].Qualifier, Tests[i].Flags, Facts.Refactoring);
            ok(Facts.Multiplications == 1, "%s \"%s\" flags %#x: %u multiplications\n",
               Profiles[j], Tests[i].Qualifier, Tests[i].Flags, Facts.Multiplications);
            ok(Facts.PreciseMultiplications == (Precise ? 1 : 0), "%s \"%s\" flags %#x: %u precise multiplications\n",
               Profiles[j], Tests[i].Qualifier, Tests[i].Flags, Facts.PreciseMultiplications);
            ID3D10Blob_Release(Code);
        }
    }

    for (i = 0; i < ARRAYSIZE(PixelTests); i++)
    {
        PixelMacros[0].Definition = PixelTests[i].Resource;
        PixelMacros[1].Definition = PixelTests[i].Value;
        Code = Compile(PixelSource, PixelMacros, PixelTests[i].Profile, PixelTests[i].Flags);
        if (Code == NULL)
            continue;
        ReadCode(Code, &Facts);
        ok(Facts.Refactoring == PixelTests[i].Refactoring, "%s \"%s\" flags %#x: the driver may simplify the maths: %d\n",
           PixelTests[i].Profile, PixelTests[i].Resource, PixelTests[i].Flags, Facts.Refactoring);
        ID3D10Blob_Release(Code);
    }
}

static void TestPrecise(void)
{
    D3D_SHADER_MACRO Macros[] = { { "NAME" }, { NULL } };
    char Source[2048];
    ID3D10Blob *Code;
    CODE_FACTS Facts;
    UINT i, j;

    for (i = 0; i < ARRAYSIZE(PreciseTests); i++)
    {
        Macros[0].Definition = PreciseTests[i].Name;
        strcpy(Source, PreciseGlobals);
        strcat(Source, PreciseTests[i].Source);

        Code = Compile(Source, Macros, "ps_5_0", 0);
        if (Code == NULL)
            continue;
        ReadCode(Code, &Facts);
        for (j = 0; j < MATHS; j++)
        {
            const UINT *Expected = PreciseTests[i].Components[j];

            ok(Facts.Components[j][0] == Expected[0] && Facts.Components[j][1] == Expected[1],
               "%s: %s writes %u components, %u of them precise, expected %u and %u\n", PreciseTests[i].Name,
               MathsNames[j], Facts.Components[j][0], Facts.Components[j][1], Expected[0], Expected[1]);
        }
        ok(!Facts.StrayPrecise, "%s: a component that is not written is precise\n", PreciseTests[i].Name);
        ok(Facts.Refactoring, "%s: the driver may not simplify the maths\n", PreciseTests[i].Name);
        ID3D10Blob_Release(Code);

        Code = Compile(Source, Macros, "ps_4_1", 0);
        if (Code == NULL)
            continue;
        ReadCode(Code, &Facts);
        ok(Facts.Refactoring == PreciseTests[i].RefactoringInModel41, "%s: the driver may simplify the maths in shader model 4.1: %d\n",
           PreciseTests[i].Name, Facts.Refactoring);
        for (j = 0; j < MATHS; j++)
            ok(Facts.Components[j][1] == 0, "%s: %s is precise in shader model 4.1\n", PreciseTests[i].Name, MathsNames[j]);
        ID3D10Blob_Release(Code);

        Code = Compile(Source, Macros, "ps_5_0", D3DCOMPILE_IEEE_STRICTNESS);
        if (Code == NULL)
            continue;
        ReadCode(Code, &Facts);
        for (j = 0; j < MATHS; j++)
            ok(MathsOpcodes[j] == OP_LT || Facts.Components[j][0] == Facts.Components[j][1], "%s: %s writes %u components, %u of them precise with D3DCOMPILE_IEEE_STRICTNESS\n",
               PreciseTests[i].Name, MathsNames[j], Facts.Components[j][0], Facts.Components[j][1]);
        ok(!Facts.StrayPrecise, "%s: a component that is not written is precise with D3DCOMPILE_IEEE_STRICTNESS\n", PreciseTests[i].Name);
        ID3D10Blob_Release(Code);
    }
}

static BOOL Run(ID3D11Device
 *Device, ID3D11DeviceContext *Context, ID3D10Blob *Code, UINT Results[2 * VALUES])
{
    D3D11_BUFFER_DESC Desc = { 2 * VALUES * sizeof(UINT), D3D11_USAGE_DEFAULT, D3D11_BIND_UNORDERED_ACCESS, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
    D3D11_BUFFER_DESC ReadDesc = { 2 * VALUES * sizeof(UINT), D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ };
    D3D11_UNORDERED_ACCESS_VIEW_DESC ViewDesc = { DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER };
    D3D11_SHADER_RESOURCE_VIEW_DESC InputDesc = { DXGI_FORMAT_R32_TYPELESS, D3D11_SRV_DIMENSION_BUFFEREX };
    float Constants[24] = { 0 };
    D3D11_BUFFER_DESC ConstantDesc = { sizeof(Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    UINT Input[VALUES], Zero[2 * VALUES] = { 0 }, i;
    D3D11_BUFFER_DESC SourceDesc = { sizeof(Input), D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS };
    D3D11_SUBRESOURCE_DATA Data = { Zero }, InputData = { Input }, ConstantData = { Constants };
    ID3D11Buffer *Buffer = NULL, *ReadBuffer = NULL, *Source = NULL, *ConstantBuffer = NULL;
    ID3D11UnorderedAccessView *View = NULL;
    ID3D11ShaderResourceView *SourceView = NULL;
    ID3D11ComputeShader *Shader = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    BOOL Done = FALSE;
    HRESULT Hr;

    for (i = 0; i < VALUES; i++)
        Input[i] = i * 7 + 1;
    ((UINT *)Constants)[0] = 3;
    Constants[1] = 1.0f;
    ViewDesc.Buffer.NumElements = 2 * VALUES;
    ViewDesc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
    InputDesc.BufferEx.NumElements = VALUES;
    InputDesc.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;

    Hr = ID3D11Device_CreateComputeShader(Device, ID3D10Blob_GetBufferPointer(Code), ID3D10Blob_GetBufferSize(Code), NULL, &Shader);
    ok(Hr == S_OK, "CreateComputeShader: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &Desc, &Data, &Buffer);
    ok(Hr == S_OK, "CreateBuffer: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &ReadDesc, NULL, &ReadBuffer);
    ok(Hr == S_OK, "CreateBuffer for reading: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &SourceDesc, &InputData, &Source);
    ok(Hr == S_OK, "CreateBuffer for the input: %#lx\n", Hr);
    Hr = ID3D11Device_CreateBuffer(Device, &ConstantDesc, &ConstantData, &ConstantBuffer);
    ok(Hr == S_OK, "CreateBuffer for the constants: %#lx\n", Hr);
    if (Buffer && Source)
    {
        Hr = ID3D11Device_CreateUnorderedAccessView(Device, (ID3D11Resource *)Buffer, &ViewDesc, &View);
        ok(Hr == S_OK, "CreateUnorderedAccessView: %#lx\n", Hr);
        Hr = ID3D11Device_CreateShaderResourceView(Device, (ID3D11Resource *)Source, &InputDesc, &SourceView);
        ok(Hr == S_OK, "CreateShaderResourceView: %#lx\n", Hr);
    }
    if (Shader && ReadBuffer && ConstantBuffer && View && SourceView)
    {
        ID3D11DeviceContext_CSSetShader(Context, Shader, NULL, 0);
        ID3D11DeviceContext_CSSetConstantBuffers(Context, 0, 1, &ConstantBuffer);
        ID3D11DeviceContext_CSSetShaderResources(Context, 0, 1, &SourceView);
        ID3D11DeviceContext_CSSetUnorderedAccessViews(Context, 0, 1, &View, NULL);
        ID3D11DeviceContext_Dispatch(Context, 1, 1, 1);
        ID3D11DeviceContext_CopyResource(Context, (ID3D11Resource *)ReadBuffer, (ID3D11Resource *)Buffer);
        Hr = ID3D11DeviceContext_Map(Context, (ID3D11Resource *)ReadBuffer, 0, D3D11_MAP_READ, 0, &Map);
        ok(Hr == S_OK, "Map: %#lx\n", Hr);
        if (Hr == S_OK)
        {
            memcpy(Results, Map.pData, 2 * VALUES * sizeof(UINT));
            ID3D11DeviceContext_Unmap(Context, (ID3D11Resource *)ReadBuffer, 0);
            Done = TRUE;
        }
        ID3D11DeviceContext_ClearState(Context);
    }
    if (SourceView)
        ID3D11ShaderResourceView_Release(SourceView);
    if (View)
        ID3D11UnorderedAccessView_Release(View);
    if (ConstantBuffer)
        ID3D11Buffer_Release(ConstantBuffer);
    if (Source)
        ID3D11Buffer_Release(Source);
    if (ReadBuffer)
        ID3D11Buffer_Release(ReadBuffer);
    if (Buffer)
        ID3D11Buffer_Release(Buffer);
    if (Shader)
        ID3D11ComputeShader_Release(Shader);
    return Done;
}

static void TestResults(void)
{
    static const struct
    {
        const char *Source;
        const char *Body;
        UINT First, Last;
    } Tests[] =
    {
        { ComputeSource, "a += s.Load(i * 4);", 47, 62 },
        { ComputeSource, "if (a == k + i) break; a += 5;", 21, 36 },
        { ComputeSource, "for (uint j = 0; j < 3; ++j) a += s.Load(j * 4 + i * 4);", 223, 238 },
        { ComputeSource, "if (i == 2) continue; a += s.Load(i * 4);", 32, 47 },
        { ArraySource, "r[i] += s.Load(i * 4); a += r[s.Load(i * 4) & 7];", 67, 82 },
        { ArraySource, "r[(s.Load(i * 4) + a) & 7] += i + 1;", 9, 21 },
        { ArraySource, "for (uint j = 0; j < 4; ++j) r[i] += s.Load(j * 4) + r[(a + j) & 7];", 1934, 1557 },
    };
    D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    D3D_SHADER_MACRO Macros[] = { { "BODY" }, { "ATTRIBUTE" }, { "COUNT", "4" }, { NULL } };
    ID3D11DeviceContext *Context;
    ID3D11Device *Device;
    ID3D10Blob *Code;
    UINT Results[2][2 * VALUES], i, j;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    if (FAILED(Hr))
        Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Device, NULL, &Context);
    ok(Hr == S_OK, "D3D11CreateDevice: %#lx\n", Hr);
    if (Hr != S_OK)
        return;

    for (i = 0; i < ARRAYSIZE(Tests); i++)
    {
        BOOL Done = TRUE;

        Macros[0].Definition = Tests[i].Body;
        for (j = 0; j < 2; j++)
        {
            Macros[1].Definition = j ? "[unroll]" : "";
            Code = Compile(Tests[i].Source, Macros, "cs_5_0", 0);
            if (Code == NULL)
            {
                Done = FALSE;
                continue;
            }
            Done &= Run(Device, Context, Code, Results[j]);
            ID3D10Blob_Release(Code);
        }
        if (!Done)
            continue;
        ok(memcmp(Results[0], Results[1], sizeof(Results[0])) == 0, "%s: the loop and the unrolled code differ\n", Tests[i].Body);
        ok(Results[0][0] == Tests[i].First, "%s: thread 0 got %u, expected %u\n", Tests[i].Body, Results[0][0], Tests[i].First);
        ok(Results[0][VALUES - 1] == Tests[i].Last, "%s: thread 15 got %u, expected %u\n", Tests[i].Body, Results[0][VALUES - 1], Tests[i].Last);
    }
    ID3D11DeviceContext_Release(Context);
    ID3D11Device_Release(Device);
}

START_TEST(Loops)
{
    TestLoops();
    TestStrictness();
    TestPrecise();
    TestResults();
}
