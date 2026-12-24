/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests that Direct3D 9 takes and correctly runs the shaders compiled for shader model 2
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <apitest.h>
#include <d3d9.h>
#include <d3dcompiler.h>

#define TARGET_SIZE 8

typedef struct
{
    PCSTR Name;
    DWORD Version;
} PROFILE;

static const PROFILE PixelProfiles[] =
{
    { "ps_3_0", 0xffff0300 },
    { "ps_2_0", 0xffff0200 },
    { "ps_2_a", 0xffff0201 },
    { "ps_2_b", 0xffff0201 },
};

static const PROFILE VertexProfiles[] =
{
    { "vs_3_0", 0xfffe0300 },
    { "vs_1_1", 0xfffe0101 },
    { "vs_2_0", 0xfffe0200 },
    { "vs_2_a", 0xfffe0201 },
};

static const PROFILE SoftwareProfiles[] =
{
    { "ps_2_sw", 0xffff02ff },
    { "ps_3_sw", 0xffff03ff },
    { "vs_2_sw", 0xfffe02ff },
    { "vs_3_sw", 0xfffe03ff },
};

static const char Common[] =
    "float4 a : register(c0); float4 b : register(c1); float4 c : register(c2); float4 d : register(c3);\n"
    "sampler2D s : register(s0); sampler2D t : register(s1);\n";

static PCSTR const Bodies[] =
{
    "float4 o = a; o.gb = o.ra; o.ra = float2(0.25, 0.5); return o;",
    "return a.wzyx;",
    "return a.yxwz;",
    "return a.zwxy;",
    "return a.xxyy;",
    "return a.yzxw;",
    "return a.zxyw;",
    "return float4(a.yx, b.wz);",
    "return float4(a.w, b.x, c.y, d.z);",
    "return a.yxwz * b.wxzy + c.zzxy;",
    "return a * b + c;",
    "return a * b + c * d;",
    "return a + b + c + d;",
    "return lerp(a, b, c.wzyx);",
    "return float4(dot(a, b), dot(a.zyx, b.xyz), dot(a.yx, b.xy), dot(a.wz, c.yx)) * 0.25;",
    "return -a.wxyz + 1;",
    "return saturate(a.yyzw * 2 - b.wzyx);",
    "return abs(a - b).yxzw;",
    "return max(a, b.yxwz) - min(c, d.wzxy);",
    "return float4(rcp_(a.x), rcp_(b.y), rcp_(c.z), rcp_(d.w)) * 0.125;",
    "return float4(sqrt(a.y), rsqrt(b.z + 1), exp2(-c.w), log2(d.x + 1));",
    "return float4(frac(a.yx * 3), frac(b.wz * 5));",
    "return a.x > b.x ? a.yxwz : b.wzyx;",
    "return (a.wzyx < b.xyzw) ? c : d;",
    "return step(a.yxwz, b) * 0.5;",
    "return float4(sin(a.y), cos(a.z), sin(b.x), 1) * 0.5;",
    "return float4(normalize(a.zxy), 1);",
    "return float4(cross(a.xyz, b.zyx), 1) + 0.25;",
    "return float4(pow(a.y, 2.5), pow(b.zy, 1.5), 1);",
    "return k.wzyx;",
    "return k.bgra * a.yxwz;",
    "return k * k.zwxy + a.xxyy;",
    "return float4(q.yx, r.yx);",
    "return float4(q.x, r.y, q.y, r.x) * a.zzxy;",
    "return float4(1, 2, 3, 4) * a.w * 0.25 + float4(4, 3, 2, 1) * a.x * 0.125;",
    "float4 o = 0; o.w = a.x; o.xz = b.yw; o.y = dot(c.wy, d.xz); return o;",
    "float2 u = a.yx; u += b.wz; u = u.yx * u; return float4(u, u.yx);",
    "float3x3 m = float3x3(a.xyz, b.yzw, c.zyx); return float4(mul(m, d.xyz), 1) * 0.5;",
    "float3x3 m = float3x3(a.xyz, b.yzw, c.zyx); return float4(mul(d.wzy, m), 1) * 0.5;",
    "return fmod(a.wzyx * 4, 0.75);",
    "return clamp(a.yxwz * 2, b.x, c.w);",
    "return smoothstep(0, 1, a.wyxz);",
};

static PCSTR const TextureBodies[] =
{
    "return tex2D(s, q);",
    "return tex2D(s, q).bgra;",
    "return tex2D(s, q.yx);",
    "return tex2D(s, q).wzyx * a.yxwz;",
    "return tex2D(s, tex2D(t, q).yx);",
    "return tex2D(s, q * 0.5 + r.yx * 0.25);",
    "return tex2D(s, q) * tex2D(t, r) + k;",
    "return float4(tex2D(s, q).r, tex2D(t, q).g, tex2D(s, r).b, 1);",
    "return tex2D(s, float2(a.y, b.x));",
    "return tex2D(s, a.xy);",
    "return tex2D(s, a.wz);",
    "return tex2Dproj(s, float4(q, 1, 2));",
    "return tex2Dproj(s, float4(q.yx, a.x, b.x + 1));",
    "return tex2Dbias(s, float4(q.yx, 0, 0));",
    "clip(q.x - 0.1); return tex2D(s, q).grba;",
    "clip(float3(q.y, a.x, k.z)); return tex2D(s, q).ggrr;",
};

static D3DCOLOR Texels[4][4] =
{
    { 0xff102030, 0xe0405060, 0xc0708090, 0xa0a0b0c0 },
    { 0x80d0e0f0, 0x60f0c090, 0x40603010, 0x2090c0f0 },
    { 0xf0ff0010, 0xd000ff20, 0xb03000ff, 0x90ffff40 },
    { 0x7000ffff, 0x50ff50ff, 0x30808080, 0x10ffffff },
};

typedef struct
{
    float x, y, z, w;
    float Colour[4];
    float u0, v0, u1, v1;
} VERTEX;

static IDirect3DDevice9 *Device;
static IDirect3DSurface9 *Target, *Copy;

static ID3DBlob *Compile(PCSTR Body, BOOL Pixel, PCSTR Profile)
{
    static const char Helpers[] = "float rcp_(float x) { return 1 / x; }\n";
    ID3DBlob *Code = NULL, *Messages = NULL;
    CHAR Source[2048];
    HRESULT hr;

    if (Pixel)
        snprintf(Source, sizeof(Source), "%s%sfloat4 main(float4 k : COLOR0, float2 q : TEXCOORD0, float2 r : TEXCOORD1) : COLOR\n{ %s }",
                 Common, Helpers, Body);
    else
        snprintf(Source, sizeof(Source), "%s%sfloat4 body(float4 p, float4 k, float2 q, float2 r)\n{ %s }\n"
                 "void main(float4 p : POSITION, float4 k : COLOR0, float2 q : TEXCOORD0, float2 r : TEXCOORD1, "
                 "out float4 pos : POSITION, out float4 o : COLOR0)\n{ pos = p; o = body(p, k, q, r); }",
                 Common, Helpers, Body);

    hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, "main", Profile, 0, 0, &Code, &Messages);
    ok(hr == S_OK, "%s, %s: D3DCompile returned %#lx %s\n", Profile, Body, hr, Messages ? (PCSTR)ID3D10Blob_GetBufferPointer(Messages) : "");
    if (Messages)
        ID3D10Blob_Release(Messages);
    return SUCCEEDED(hr) ? Code : NULL;
}

static void CheckVersion(ID3DBlob *Code, const PROFILE *Profile, PCSTR Body)
{
    const DWORD *Tokens = ID3D10Blob_GetBufferPointer(Code);

    ok(Tokens[0] == Profile->Version, "%s, %s: version %#lx, expected %#lx\n", Profile->Name, Body, Tokens[0], Profile->Version);
    ok((Tokens[1] & 0xffff) == 0xfffe && Tokens[2] == MAKEFOURCC('C', 'T', 'A', 'B'), "%s, %s: no constant table\n", Profile->Name, Body);
    if (Tokens[2] == MAKEFOURCC('C', 'T', 'A', 'B'))
        ok(Tokens[5] == Profile->Version, "%s, %s: constant table version %#lx, expected %#lx\n", Profile->Name, Body, Tokens[5], Profile->Version);
}

static D3DCOLOR Draw(void)
{
    static const VERTEX Vertices[] =
    {
        { -1.0f, 1.0f, 0.5f, 1.0f, { 0.2f, 0.4f, 0.6f, 0.8f }, 0.375f, 0.625f, 0.875f, 0.125f },
        { 1.0f, 1.0f, 0.5f, 1.0f, { 0.2f, 0.4f, 0.6f, 0.8f }, 0.375f, 0.625f, 0.875f, 0.125f },
        { -1.0f, -1.0f, 0.5f, 1.0f, { 0.2f, 0.4f, 0.6f, 0.8f }, 0.375f, 0.625f, 0.875f, 0.125f },
        { 1.0f, -1.0f, 0.5f, 1.0f, { 0.2f, 0.4f, 0.6f, 0.8f }, 0.375f, 0.625f, 0.875f, 0.125f },
    };
    D3DLOCKED_RECT Locked;
    D3DCOLOR Colour = 0;
    HRESULT hr;

    IDirect3DDevice9_Clear(Device, 0, NULL, D3DCLEAR_TARGET, 0x01020304, 0.0f, 0);
    IDirect3DDevice9_BeginScene(Device);
    hr = IDirect3DDevice9_DrawPrimitiveUP(Device, D3DPT_TRIANGLESTRIP, 2, Vertices, sizeof(VERTEX));
    ok(hr == S_OK, "DrawPrimitiveUP returned %#lx\n", hr);
    IDirect3DDevice9_EndScene(Device);
    hr = IDirect3DDevice9_GetRenderTargetData(Device, Target, Copy);
    ok(hr == S_OK, "GetRenderTargetData returned %#lx\n", hr);
    hr = IDirect3DSurface9_LockRect(Copy, &Locked, NULL, D3DLOCK_READONLY);
    ok(hr == S_OK, "LockRect returned %#lx\n", hr);
    if (SUCCEEDED(hr))
    {
        Colour = *(const D3DCOLOR *)((const BYTE *)Locked.pBits + (TARGET_SIZE / 2) * Locked.Pitch + (TARGET_SIZE / 2) * sizeof(D3DCOLOR));
        IDirect3DSurface9_UnlockRect(Copy);
    }
    return Colour;
}

static BOOL SameColour(D3DCOLOR First, D3DCOLOR Second)
{
    int Shift;

    for (Shift = 0; Shift < 32; Shift += 8)
    {
        if (abs((int)((First >> Shift) & 0xff) - (int)((Second >> Shift) & 0xff)) > 2)
            return FALSE;
    }
    return TRUE;
}

static void TestBody(PCSTR Body, BOOL Pixel, IUnknown *const *Others)
{
    const PROFILE *Profiles = Pixel ? PixelProfiles : VertexProfiles;
    D3DCOLOR Reference = 0, Colour;
    IDirect3DVertexShader9 *Vertex;
    IDirect3DPixelShader9 *Fragment;
    IUnknown *Other;
    ID3DBlob *Code;
    HRESULT hr;
    UINT i;

    for (i = 0; i < ARRAYSIZE(PixelProfiles); i++)
    {
        Code = Compile(Body, Pixel, Profiles[i].Name);
        if (!Code)
            continue;
        CheckVersion(Code, &Profiles[i], Body);
        Vertex = NULL;
        Fragment = NULL;
        if (Pixel)
            hr = IDirect3DDevice9_CreatePixelShader(Device, ID3D10Blob_GetBufferPointer(Code), &Fragment);
        else
            hr = IDirect3DDevice9_CreateVertexShader(Device, ID3D10Blob_GetBufferPointer(Code), &Vertex);
        ok(hr == S_OK, "%s, %s: creating the shader returned %#lx\n", Profiles[i].Name, Body, hr);
        if (SUCCEEDED(hr))
        {
            Other = Others[i ? 1 : 0];
            IDirect3DDevice9_SetVertexShader(Device, Pixel ? (IDirect3DVertexShader9 *)Other : Vertex);
            IDirect3DDevice9_SetPixelShader(Device, Pixel ? Fragment : (IDirect3DPixelShader9 *)Other);
            Colour = Draw();
            if (!i)
                Reference = Colour;
            ok(SameColour(Colour, Reference), "%s, %s: colour %#lx, %s draws %#lx\n", Profiles[i].Name, Body, Colour, Profiles[0].Name, Reference);
            IDirect3DDevice9_SetVertexShader(Device, NULL);
            IDirect3DDevice9_SetPixelShader(Device, NULL);
            if (Fragment)
                IDirect3DPixelShader9_Release(Fragment);
            if (Vertex)
                IDirect3DVertexShader9_Release(Vertex);
        }
        ID3D10Blob_Release(Code);
    }
}

static BOOL CreateDevice(HWND hWnd, IDirect3D9 *D3d)
{
    static const float Constants[4][4] =
    {
        { 0.3f, 0.7f, 0.45f, 0.9f }, { 0.55f, 0.15f, 0.8f, 0.35f }, { 0.65f, 0.25f, 0.5f, 0.75f }, { 0.1f, 0.85f, 0.4f, 0.6f },
    };
    D3DPRESENT_PARAMETERS Parameters = { 0 };
    IDirect3DTexture9 *Texture;
    D3DLOCKED_RECT Locked;
    HRESULT hr;
    UINT i, j;

    Parameters.Windowed = TRUE;
    Parameters.SwapEffect = D3DSWAPEFFECT_DISCARD;
    Parameters.hDeviceWindow = hWnd;
    hr = IDirect3D9_CreateDevice(D3d, D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, hWnd, D3DCREATE_HARDWARE_VERTEXPROCESSING, &Parameters, &Device);
    if (FAILED(hr))
    {
        skip("no device: %#lx\n", hr);
        return FALSE;
    }
    hr = IDirect3DDevice9_CreateRenderTarget(Device, TARGET_SIZE, TARGET_SIZE, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &Target, NULL);
    ok(hr == S_OK, "CreateRenderTarget returned %#lx\n", hr);
    hr = IDirect3DDevice9_CreateOffscreenPlainSurface(Device, TARGET_SIZE, TARGET_SIZE, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &Copy, NULL);
    ok(hr == S_OK, "CreateOffscreenPlainSurface returned %#lx\n", hr);
    if (!Target || !Copy)
        return FALSE;
    IDirect3DDevice9_SetRenderTarget(Device, 0, Target);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_ZENABLE, FALSE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_CULLMODE, D3DCULL_NONE);
    IDirect3DDevice9_SetRenderState(Device, D3DRS_LIGHTING, FALSE);
    IDirect3DDevice9_SetVertexShaderConstantF(Device, 0, Constants[0], 4);
    IDirect3DDevice9_SetPixelShaderConstantF(Device, 0, Constants[0], 4);
    for (i = 0; i < 2; i++)
    {
        hr = IDirect3DDevice9_CreateTexture(Device, 4, 4, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &Texture, NULL);
        ok(hr == S_OK, "CreateTexture returned %#lx\n", hr);
        if (FAILED(hr))
            return FALSE;
        hr = IDirect3DTexture9_LockRect(Texture, 0, &Locked, NULL, 0);
        ok(hr == S_OK, "LockRect returned %#lx\n", hr);
        for (j = 0; SUCCEEDED(hr) && j < 4; j++)
            memcpy((BYTE *)Locked.pBits + j * Locked.Pitch, Texels[i ? 3 - j : j], sizeof(Texels[0]));
        IDirect3DTexture9_UnlockRect(Texture, 0);
        IDirect3DDevice9_SetTexture(Device, i, (IDirect3DBaseTexture9 *)Texture);
        IDirect3DTexture9_Release(Texture);
    }
    return TRUE;
}

START_TEST(ShaderModel2)
{
    static const D3DVERTEXELEMENT9 Elements[] =
    {
        { 0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
        { 0, 16, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0 },
        { 0, 32, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
        { 0, 40, D3DDECLTYPE_FLOAT2, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1 },
        D3DDECL_END()
    };
    static const char PassVertex[] =
        "void main(inout float4 p : POSITION, inout float4 k : COLOR0, inout float2 q : TEXCOORD0, inout float2 r : TEXCOORD1) { }";
    static const char PassPixel[] = "float4 main(float4 k : COLOR0) : COLOR { return k; }";
    IDirect3DVertexDeclaration9 *Declaration = NULL;
    static const PCSTR VertexTargets[] = { "vs_3_0", "vs_2_0" }, PixelTargets[] = { "ps_3_0", "ps_2_0" };
    IDirect3DVertexShader9 *Vertex[2] = { NULL };
    IDirect3DPixelShader9 *Pixel[2] = { NULL };
    ID3DBlob *Code;
    IDirect3D9 *D3d;
    HWND hWnd;
    UINT i;

    for (i = 0; i < ARRAYSIZE(SoftwareProfiles); i++)
    {
        Code = Compile(Bodies[0], SoftwareProfiles[i].Name[0] == 'p', SoftwareProfiles[i].Name);
        if (!Code)
            continue;
        CheckVersion(Code, &SoftwareProfiles[i], Bodies[0]);
        ID3D10Blob_Release(Code);
    }

    hWnd = CreateWindowExA(0, "static", NULL, WS_POPUP, 0, 0, 64, 64, NULL, NULL, NULL, NULL);
    D3d = Direct3DCreate9(D3D_SDK_VERSION);
    ok(D3d != NULL, "no Direct3D 9\n");
    if (D3d && CreateDevice(hWnd, D3d))
    {
        IDirect3DDevice9_CreateVertexDeclaration(Device, Elements, &Declaration);
        IDirect3DDevice9_SetVertexDeclaration(Device, Declaration);
        for (i = 0; i < ARRAYSIZE(Vertex); i++)
        {
            if (SUCCEEDED(D3DCompile(PassVertex, sizeof(PassVertex) - 1, NULL, NULL, NULL, "main", VertexTargets[i], 0, 0, &Code, NULL)))
            {
                IDirect3DDevice9_CreateVertexShader(Device, ID3D10Blob_GetBufferPointer(Code), &Vertex[i]);
                ID3D10Blob_Release(Code);
            }
            if (SUCCEEDED(D3DCompile(PassPixel, sizeof(PassPixel) - 1, NULL, NULL, NULL, "main", PixelTargets[i], 0, 0, &Code, NULL)))
            {
                IDirect3DDevice9_CreatePixelShader(Device, ID3D10Blob_GetBufferPointer(Code), &Pixel[i]);
                ID3D10Blob_Release(Code);
            }
        }
        ok(Vertex[0] && Vertex[1] && Pixel[0] && Pixel[1] && Declaration, "no shaders to draw with\n");
        if (Vertex[0] && Vertex[1] && Pixel[0] && Pixel[1] && Declaration)
        {
            for (i = 0; i < ARRAYSIZE(Bodies); i++)
            {
                TestBody(Bodies[i], TRUE, (IUnknown *const *)Vertex);
                TestBody(Bodies[i], FALSE, (IUnknown *const *)Pixel);
            }
            for (i = 0; i < ARRAYSIZE(TextureBodies); i++)
                TestBody(TextureBodies[i], TRUE, (IUnknown *const *)Vertex);
        }
        for (i = 0; i < ARRAYSIZE(Vertex); i++)
        {
            if (Vertex[i])
                IDirect3DVertexShader9_Release(Vertex[i]);
            if (Pixel[i])
                IDirect3DPixelShader9_Release(Pixel[i]);
        }
        if (Declaration)
            IDirect3DVertexDeclaration9_Release(Declaration);
    }
    if (Copy)
        IDirect3DSurface9_Release(Copy);
    if (Target)
        IDirect3DSurface9_Release(Target);
    if (Device)
        IDirect3DDevice9_Release(Device);
    if (D3d)
        IDirect3D9_Release(D3d);
    DestroyWindow(hWnd);
}
