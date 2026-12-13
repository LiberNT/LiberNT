/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests clip and cull distances in every arrangement, from every stage that can write them
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>
#include "../d3d12/clip_cull.h"

#define DROP(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)
struct CHECK
{
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11Buffer *Buffer;
    ID3D11Texture2D *Textures[2], *Staging;
    ID3D11RenderTargetView *Targets[2];
    ID3D11InputLayout *Input;
    FLOAT Images[2][SIZE * SIZE][4];
};

static ID3DBlob *Compile(const char *Source, const char *Entry, const char *Profile, const char *Name)
{
    ID3DBlob *Code = NULL, *Errors = NULL;
    const HRESULT Hr = D3DCompile(Source, strlen(Source), NULL, NULL, NULL, Entry, Profile, 0, 0, &Code, &Errors);

    ok(Hr == S_OK, "%s: compile %s: %#lx %s\n", Name, Entry, Hr, Errors ? (const char *)Errors->GetBufferPointer() : "");
    DROP(Errors);
    return Code;
}

static BOOL ReadBack(CHECK &Check)
{
    for (UINT Target = 0; Target < 2; Target++)
    {
        D3D11_MAPPED_SUBRESOURCE Map = {};

        Check.Context->CopyResource(Check.Staging, Check.Textures[Target]);
        const HRESULT Hr = Check.Context->Map(Check.Staging, 0, D3D11_MAP_READ, 0, &Map);
        ok(Hr == S_OK, "map: %#lx\n", Hr);
        if (FAILED(Hr))
            return FALSE;
        for (UINT Y = 0; Y < SIZE; Y++)
            memcpy(Check.Images[Target][Y * SIZE], (const BYTE *)Map.pData + Y * Map.RowPitch, SIZE * 16);
        Check.Context->Unmap(Check.Staging, 0);
    }
    return TRUE;
}

static BOOL Draw(CHECK &Check, UINT Layout, PATH Path, USE Use, D3D11_PRIMITIVE_TOPOLOGY Topology, UINT Count, const char *Name)
{
    static char Source[8192];
    static const FLOAT Untouched[4] = { UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED };
    static const D3D11_INPUT_ELEMENT_DESC Elements[] =
    {
        { "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "A", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0 },
        { "B", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0 },
    };
    ID3DBlob *VertexCode, *PixelCode, *GeometryCode = NULL, *HullCode = NULL, *DomainCode = NULL;
    ID3D11VertexShader *Vertex = NULL;
    ID3D11PixelShader *Pixel = NULL;
    ID3D11GeometryShader *Geometry = NULL;
    ID3D11HullShader *Hull = NULL;
    ID3D11DomainShader *Domain = NULL;
    HRESULT Hr;
    BOOL Done = FALSE;

    MakeSource(Layout, Use, Source);
    VertexCode = Compile(Source, Path == PathVertex ? "vs" : "through", "vs_5_0", Name);
    PixelCode = Compile(Source, "ps", "ps_5_0", Name);
    if (VertexCode)
    {
        Hr = Check.Device->CreateVertexShader(VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(), NULL, &Vertex);
        ok(Hr == S_OK, "%s: vertex shader: %#lx\n", Name, Hr);
        if (!Check.Input)
        {
            Hr = Check.Device->CreateInputLayout(Elements, ARRAYSIZE(Elements), VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(), &Check.Input);
            ok(Hr == S_OK, "%s: input layout: %#lx\n", Name, Hr);
        }
    }
    if (PixelCode)
    {
        Hr = Check.Device->CreatePixelShader(PixelCode->GetBufferPointer(), PixelCode->GetBufferSize(), NULL, &Pixel);
        ok(Hr == S_OK, "%s: pixel shader: %#lx\n", Name, Hr);
    }
    if (Path == PathGeometry && (GeometryCode = Compile(Source, "gs", "gs_5_0", Name)))
    {
        Hr = Check.Device->CreateGeometryShader(GeometryCode->GetBufferPointer(), GeometryCode->GetBufferSize(), NULL, &Geometry);
        ok(Hr == S_OK, "%s: geometry shader: %#lx\n", Name, Hr);
    }
    if (Path == PathDomain && (HullCode = Compile(Source, "hs", "hs_5_0", Name)) && (DomainCode = Compile(Source, "ds", "ds_5_0", Name)))
    {
        Hr = Check.Device->CreateHullShader(HullCode->GetBufferPointer(), HullCode->GetBufferSize(), NULL, &Hull);
        ok(Hr == S_OK, "%s: hull shader: %#lx\n", Name, Hr);
        Hr = Check.Device->CreateDomainShader(DomainCode->GetBufferPointer(), DomainCode->GetBufferSize(), NULL, &Domain);
        ok(Hr == S_OK, "%s: domain shader: %#lx\n", Name, Hr);
    }
    if (Vertex && Pixel && Check.Input && (Path != PathGeometry || Geometry) && (Path != PathDomain || (Hull && Domain)))
    {
        Check.Context->IASetInputLayout(Check.Input);
        Check.Context->IASetPrimitiveTopology(Path == PathDomain ? D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST : Topology);
        Check.Context->VSSetShader(Vertex, NULL, 0);
        Check.Context->GSSetShader(Geometry, NULL, 0);
        Check.Context->HSSetShader(Hull, NULL, 0);
        Check.Context->DSSetShader(Domain, NULL, 0);
        Check.Context->PSSetShader(Pixel, NULL, 0);
        Check.Context->UpdateSubresource(Check.Buffer, 0, NULL, Corners, 0, 0);
        Check.Context->ClearRenderTargetView(Check.Targets[0], Untouched);
        Check.Context->ClearRenderTargetView(Check.Targets[1], Untouched);
        Check.Context->Draw(Count, 0);
        Done = ReadBack(Check);
    }
    DROP(Domain);
    DROP(Hull);
    DROP(Geometry);
    DROP(Pixel);
    DROP(Vertex);
    DROP(DomainCode);
    DROP(HullCode);
    DROP(GeometryCode);
    DROP(PixelCode);
    DROP(VertexCode);
    return Done;
}

/* One shape per tile with constant distances, so that it is there or it is not. */
static void CheckWhole(CHECK &Check, UINT Count)
{
    static const ULONG NotANumber = 0x7FC00000;
    static const struct
    {
        FLOAT Clip[3], Cull[3];
        BOOL NanClip, NanCull;
        UCHAR Drawn[3];
    } Cases[] =
    {
        { { 1, 1, 1 }, { 1, 1, 1 }, FALSE, FALSE, { 1, 1, 1 } },
        { { -1, -1, -1 }, { 1, 1, 1 }, FALSE, FALSE, { 0, 0, 0 } },
        { { 1, 1, 1 }, { -1, -1, -1 }, FALSE, FALSE, { 0, 0, 0 } },
        { { 0, 0, 0 }, { 0, 0, 0 }, FALSE, FALSE, { 1, 1, 1 } },
        { { -0.0f, -0.0f, -0.0f }, { -0.0f, -0.0f, -0.0f }, FALSE, FALSE, { 1, 1, 1 } },
        { { 1, 1, 1 }, { -1, 1, -1 }, FALSE, FALSE, { 0, 1, 1 } },
        { { 1, 1, 1 }, { -1, -1, 1 }, FALSE, FALSE, { 0, 0, 1 } },
        { { 1, 1, 1 }, { 1, 1, 1 }, FALSE, TRUE, { 0, 0, 0 } },
        { { 1, 1, 1 }, { 1, 1, 1 }, TRUE, FALSE, { 0, 0, 0 } },
    };
    const UINT Layout = 5;
    char Name[64];

    sprintf(Name, "whole shapes of %u corners", Count);
    memset(Corners, 0, sizeof(Corners));
    for (UINT Case = 0; Case < ARRAYSIZE(Cases); Case++)
        for (UINT Corner = 0; Corner < Count; Corner++)
        {
            CORNER &Out = Corners[Case * Count + Corner];

            Out.Position[0] = (FLOAT)((Case % TILES * TILE + (Corner == 1 ? 12.5 : 2.5)) / (SIZE / 2) - 1);
            Out.Position[1] = (FLOAT)(1 - (Case / TILES * TILE + (Corner == 2 ? 12.5 : 2.5)) / (SIZE / 2));
            Out.Position[3] = 1;
            Out.Distances[0] = Cases[Case].Clip[Corner];
            Out.Distances[1] = Cases[Case].Cull[Corner];
            if (Cases[Case].NanClip)
                memcpy(&Out.Distances[0], &NotANumber, sizeof(NotANumber));
            if (Cases[Case].NanCull)
                memcpy(&Out.Distances[1], &NotANumber, sizeof(NotANumber));
        }
    if (!Draw(Check, Layout, PathVertex, UseNone,
              Count == 1 ? D3D11_PRIMITIVE_TOPOLOGY_POINTLIST : Count == 2 ? D3D11_PRIMITIVE_TOPOLOGY_LINELIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST,
              Count * ARRAYSIZE(Cases), Name))
        return;
    for (UINT Case = 0; Case < ARRAYSIZE(Cases); Case++)
    {
        UINT Lit = 0;

        for (UINT Y = 0; Y < TILE; Y++)
            for (UINT X = 0; X < TILE; X++)
                Lit += Check.Images[0][(Case / TILES * TILE + Y) * SIZE + Case % TILES * TILE + X][0] != UNTOUCHED;
        ok((Lit != 0) == Cases[Case].Drawn[Count - 1], "%s, case %u: %u pixels\n", Name, Case, Lit);
    }
}

/* Stream output finds the distances by their name and index. */
static void CheckStream(CHECK &Check, UINT Layout)
{
    static const char *const Kinds[] = { "SV_ClipDistance", "SV_CullDistance", "SV_ClipDistance", "SV_CullDistance" };
    static char Source[8192];
    const UINT Counts[] = { Layouts[Layout].Clips0, Layouts[Layout].Culls0, Layouts[Layout].Clips1, Layouts[Layout].Culls1 };
    const UINT Stride = CountOf(Layout) * sizeof(FLOAT), Offset = 0;
    D3D11_BUFFER_DESC Desc = { sizeof(Corners), D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT };
    D3D11_SO_DECLARATION_ENTRY Entries[4];
    ID3D11Buffer *Target = NULL, *Staging = NULL, *None = NULL;
    ID3D11VertexShader *Vertex = NULL;
    ID3D11GeometryShader *Stream = NULL;
    D3D11_MAPPED_SUBRESOURCE Map;
    ID3DBlob *Code;
    UINT Count = 0, Wrong = 0;
    char Name[64];
    HRESULT Hr;

    sprintf(Name, "stream output, clip %u+%u, cull %u+%u", Counts[0], Counts[2], Counts[1], Counts[3]);
    for (UINT Kind = 0; Kind < ARRAYSIZE(Counts); Kind++)
        if (Counts[Kind])
            Entries[Count++] = { 0, Kinds[Kind], Kind / 2, 0, (BYTE)Counts[Kind], 0 };
    MakeSource(Layout, UseNone, Source);
    Code = Compile(Source, "vs", "vs_5_0", Name);
    if (!Code)
        return;
    Hr = Check.Device->CreateVertexShader(Code->GetBufferPointer(), Code->GetBufferSize(), NULL, &Vertex);
    ok(Hr == S_OK, "%s: vertex shader: %#lx\n", Name, Hr);
    Hr = Check.Device->CreateGeometryShaderWithStreamOutput(Code->GetBufferPointer(), Code->GetBufferSize(), Entries, Count, &Stride, 1,
                                                            D3D11_SO_NO_RASTERIZED_STREAM, NULL, &Stream);
    ok(Hr == S_OK, "%s: geometry shader: %#lx\n", Name, Hr);
    Hr = Check.Device->CreateBuffer(&Desc, NULL, &Target);
    ok(Hr == S_OK, "%s: buffer: %#lx\n", Name, Hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Check.Device->CreateBuffer(&Desc, NULL, &Staging);
    ok(Hr == S_OK, "%s: staging: %#lx\n", Name, Hr);
    if (Vertex && Stream && Target && Staging)
    {
        Check.Context->IASetInputLayout(Check.Input);
        Check.Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        Check.Context->VSSetShader(Vertex, NULL, 0);
        Check.Context->HSSetShader(NULL, NULL, 0);
        Check.Context->DSSetShader(NULL, NULL, 0);
        Check.Context->GSSetShader(Stream, NULL, 0);
        Check.Context->PSSetShader(NULL, NULL, 0);
        Check.Context->UpdateSubresource(Check.Buffer, 0, NULL, Corners, 0, 0);
        Check.Context->SOSetTargets(1, &Target, &Offset);
        Check.Context->Draw(SHAPES * 3, 0);
        Check.Context->SOSetTargets(1, &None, &Offset);
        Check.Context->CopyResource(Staging, Target);
        Hr = Check.Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map);
        ok(Hr == S_OK, "%s: map: %#lx\n", Name, Hr);
        if (SUCCEEDED(Hr))
        {
            for (UINT Corner = 0; Corner < SHAPES * 3; Corner++)
                Wrong += memcmp((const BYTE *)Map.pData + Corner * Stride, Corners[Corner].Distances, Stride) != 0;
            ok(!Wrong, "%s: %u of %u vertices are wrong\n", Name, Wrong, SHAPES * 3);
            Check.Context->Unmap(Staging, 0);
        }
    }
    DROP(Staging);
    DROP(Target);
    DROP(Stream);
    DROP(Vertex);
    DROP(Code);
}

/* The value of three corners in the middle of a pixel. */
static double Interpolate(const char *Mode, const double Values[3], UINT X, UINT Y)
{
    static const double Depths[3] = { 1, 2, 4 };
    const double Right = (X + 0.5) / (2 * SIZE), Down = (Y + 0.5) / (2 * SIZE);
    const double Weights[3] = { 1 - Right - Down, Right, Down };
    double Sum = 0, Whole = 0;

    if (!strcmp(Mode, "nointerpolation"))
        return Values[0];
    for (UINT Corner = 0; Corner < 3; Corner++)
    {
        const double Weight = !strcmp(Mode, "noperspective") ? Weights[Corner] : Weights[Corner] / Depths[Corner];

        Sum += Weight * Values[Corner];
        Whole += Weight;
    }
    return Sum / Whole;
}

/* The distances are always linear, whatever the mode of the input after them is. */
static void CheckModes(CHECK &Check)
{
    static const char *const Modes[] = { "linear", "noperspective", "nointerpolation" };
    static const double First[3] = { 1, 9, 3 }, Second[3] = { 6, 2, 12 }, Last[3] = { 4, 7, 1 };
    static const FLOAT Untouched[4] = { UNTOUCHED, UNTOUCHED, UNTOUCHED, UNTOUCHED };
    static const char Source[] =
        "struct V { float4 p : SV_Position; linear float a : KIND0; linear float b : KIND1; MODE float c : C; };\n"
        "V vs(uint i : SV_VertexID)\n"
        "{\n"
        "    static const float2 places[3] = { { -1, 1 }, { 3, 1 }, { -1, -3 } };\n"
        "    static const float3 values[3] = { { 1, 6, 4 }, { 9, 2, 7 }, { 3, 12, 1 } };\n"
        "    const float w = 1u << i;\n"
        "    V v;\n"
        "    v.p = float4(places[i] * w, 0, w);\n"
        "    v.a = values[i].x;\n"
        "    v.b = values[i].y;\n"
        "    v.c = values[i].z;\n"
        "    return v;\n"
        "}\n"
        "float4 ps(V v) : SV_Target { return float4(v.a, v.b, v.c, 1); }\n";

    for (UINT Case = 0; Case < 2 * ARRAYSIZE(Modes); Case++)
    {
        const char *const Mode = Modes[Case / 2];
        const char *const Kind = Case % 2 ? "SV_CullDistance" : "SV_ClipDistance";
        char Names[2][20], Name[128];
        ID3DBlob *VertexCode = NULL, *PixelCode = NULL;
        ID3D11VertexShader *Vertex = NULL;
        ID3D11PixelShader *Pixel = NULL;
        UINT Wrong = 0, Worst = 0;
        double Distance = 0, Wanted = 0;
        HRESULT Hr;

        sprintf(Names[0], "%s0", Kind);
        sprintf(Names[1], "%s1", Kind);
        sprintf(Name, "%s, then a %s input", Kind, Mode);
        const D3D_SHADER_MACRO Macros[] = { { "MODE", Mode }, { "KIND0", Names[0] }, { "KIND1", Names[1] }, { NULL, NULL } };
        Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, Macros, NULL, "vs", "vs_5_0", 0, 0, &VertexCode, NULL);
        ok(Hr == S_OK, "%s: compile vs: %#lx\n", Name, Hr);
        Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, Macros, NULL, "ps", "ps_5_0", 0, 0, &PixelCode, NULL);
        ok(Hr == S_OK, "%s: compile ps: %#lx\n", Name, Hr);
        if (VertexCode && PixelCode)
        {
            Hr = Check.Device->CreateVertexShader(VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(), NULL, &Vertex);
            ok(Hr == S_OK, "%s: vertex shader: %#lx\n", Name, Hr);
            Hr = Check.Device->CreatePixelShader(PixelCode->GetBufferPointer(), PixelCode->GetBufferSize(), NULL, &Pixel);
            ok(Hr == S_OK, "%s: pixel shader: %#lx\n", Name, Hr);
        }
        if (Vertex && Pixel)
        {
            Check.Context->IASetInputLayout(NULL);
            Check.Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            Check.Context->VSSetShader(Vertex, NULL, 0);
            Check.Context->GSSetShader(NULL, NULL, 0);
            Check.Context->HSSetShader(NULL, NULL, 0);
            Check.Context->DSSetShader(NULL, NULL, 0);
            Check.Context->PSSetShader(Pixel, NULL, 0);
            Check.Context->ClearRenderTargetView(Check.Targets[0], Untouched);
            Check.Context->Draw(3, 0);
            if (ReadBack(Check))
            {
                for (UINT i = 0; i < SIZE * SIZE; i++)
                {
                    const double Expected[3] = { Interpolate("linear", First, i % SIZE, i / SIZE), Interpolate("linear", Second, i % SIZE, i / SIZE),
                                                 Interpolate(Mode, Last, i % SIZE, i / SIZE) };

                    for (UINT Value = 0; Value < 3; Value++)
                    {
                        const double Error = fabs(Check.Images[0][i][Value] - Expected[Value]);

                        if (Error <= ALLOWED)
                            continue;
                        if (!Wrong++ || Error > Distance)
                        {
                            Distance = Error;
                            Wanted = Expected[Value];
                            Worst = i * 3 + Value;
                        }
                    }
                }
                ok(!Wrong, "%s: %u values are wrong, value %u of pixel %u,%u is %f, expected %f\n", Name, Wrong, Worst % 3, Worst / 3 % SIZE,
                   Worst / 3 / SIZE, Check.Images[0][Worst / 3][Worst % 3], Wanted);
            }
        }
        DROP(Pixel);
        DROP(Vertex);
        DROP(PixelCode);
        DROP(VertexCode);
    }
}

/* A distance is evaluated at the same place of the pixel as an ordinary input with the same qualifier. */
static void CheckPlaces(CHECK &Check)
{
    static const char *const Modes[] = { "linear", "centroid", "sample" };
    static const FLOAT Black[4] = {};
    static const char Source[] =
        "struct V { float4 p : SV_Position; FIRST float a : KIND0; SECOND float b : KIND1; FIRST float c : C; SECOND float d : D; };\n"
        "V vs(uint i : SV_VertexID)\n"
        "{\n"
        "    static const float4 corners[3] = { { -0.97, 0.91, 1, 1 }, { 0.83, 0.42, 1, 80 }, { -0.36, -0.94, 1, 25 } };\n"
        "    V v;\n"
        "    v.p = float4(corners[i].xy, 0, 1);\n"
        "    v.a = v.c = corners[i].w;\n"
        "    v.b = v.d = 90 - corners[i].w;\n"
        "    return v;\n"
        "}\n"
        "float4 ps(V v) : SV_Target { return float4(v.a * v.a + v.b * v.b * 3, v.c * v.c + v.d * v.d * 3, 0, 1); }\n";
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R32G32_FLOAT, { 4, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
    ID3D11Texture2D *Sampled = NULL, *Resolved = NULL, *Staging = NULL;
    ID3D11RenderTargetView *Target = NULL;
    HRESULT Hr;

    Hr = Check.Device->CreateTexture2D(&Desc, NULL, &Sampled);
    ok(Hr == S_OK, "multisampled target: %#lx\n", Hr);
    Desc.SampleDesc.Count = 1;
    Hr = Check.Device->CreateTexture2D(&Desc, NULL, &Resolved);
    ok(Hr == S_OK, "resolved target: %#lx\n", Hr);
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Check.Device->CreateTexture2D(&Desc, NULL, &Staging);
    ok(Hr == S_OK, "staging: %#lx\n", Hr);
    if (Sampled)
    {
        Hr = Check.Device->CreateRenderTargetView(Sampled, NULL, &Target);
        ok(Hr == S_OK, "multisampled view: %#lx\n", Hr);
    }
    for (UINT Case = 0; Target && Resolved && Staging && Case < 2 * ARRAYSIZE(Modes) * ARRAYSIZE(Modes); Case++)
    {
        const BOOL Cull = Case % 2;
        const D3D_SHADER_MACRO Macros[] =
        {
            { "FIRST", Modes[Case / 2 % ARRAYSIZE(Modes)] }, { "SECOND", Modes[Case / 2 / ARRAYSIZE(Modes)] },
            { "KIND0", Cull ? "SV_CullDistance0" : "SV_ClipDistance0" }, { "KIND1", Cull ? "SV_CullDistance1" : "SV_ClipDistance1" }, { NULL, NULL }
        };
        ID3DBlob *VertexCode = NULL, *PixelCode = NULL;
        ID3D11VertexShader *Vertex = NULL;
        ID3D11PixelShader *Pixel = NULL;
        D3D11_MAPPED_SUBRESOURCE Map;
        UINT Wrong = 0, Lit = 0;
        char Name[64];

        sprintf(Name, "%s and %s %s distance", Macros[0].Definition, Macros[1].Definition, Cull ? "cull" : "clip");
        Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, Macros, NULL, "vs", "vs_5_0", 0, 0, &VertexCode, NULL);
        ok(Hr == S_OK, "%s: compile vs: %#lx\n", Name, Hr);
        Hr = D3DCompile(Source, sizeof(Source) - 1, NULL, Macros, NULL, "ps", "ps_5_0", 0, 0, &PixelCode, NULL);
        ok(Hr == S_OK, "%s: compile ps: %#lx\n", Name, Hr);
        if (VertexCode && PixelCode)
        {
            Hr = Check.Device->CreateVertexShader(VertexCode->GetBufferPointer(), VertexCode->GetBufferSize(), NULL, &Vertex);
            ok(Hr == S_OK, "%s: vertex shader: %#lx\n", Name, Hr);
            Hr = Check.Device->CreatePixelShader(PixelCode->GetBufferPointer(), PixelCode->GetBufferSize(), NULL, &Pixel);
            ok(Hr == S_OK, "%s: pixel shader: %#lx\n", Name, Hr);
        }
        if (Vertex && Pixel)
        {
            Check.Context->VSSetShader(Vertex, NULL, 0);
            Check.Context->PSSetShader(Pixel, NULL, 0);
            Check.Context->OMSetRenderTargets(1, &Target, NULL);
            Check.Context->ClearRenderTargetView(Target, Black);
            Check.Context->Draw(3, 0);
            Check.Context->ResolveSubresource(Resolved, 0, Sampled, 0, DXGI_FORMAT_R32G32_FLOAT);
            Check.Context->CopyResource(Staging, Resolved);
            Hr = Check.Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Map);
            ok(Hr == S_OK, "%s: map: %#lx\n", Name, Hr);
            if (SUCCEEDED(Hr))
            {
                for (UINT i = 0; i < SIZE * SIZE; i++)
                {
                    const FLOAT *const Texel = (const FLOAT *)((const BYTE *)Map.pData + i / SIZE * Map.RowPitch) + i % SIZE * 2;

                    Lit += Texel[1] != 0;
                    Wrong += !(fabsf(Texel[0] - Texel[1]) <= Texel[1] * ALLOWED);
                }
                ok(Lit && !Wrong, "%s: %u of %u pixels differ from ordinary inputs\n", Name, Wrong, Lit);
                Check.Context->Unmap(Staging, 0);
            }
        }
        DROP(Pixel);
        DROP(Vertex);
        DROP(PixelCode);
        DROP(VertexCode);
    }
    DROP(Target);
    DROP(Staging);
    DROP(Resolved);
    DROP(Sampled);
}

START_TEST(clip_cull)
{
    static const D3D_FEATURE_LEVEL Level = D3D_FEATURE_LEVEL_11_0;
    static CHECK Check;
    const FLOAT (*const Images[2])[4] = { Check.Images[0], Check.Images[1] };
    const D3D11_BUFFER_DESC BufferDesc = { sizeof(Corners), D3D11_USAGE_DEFAULT, D3D11_BIND_VERTEX_BUFFER };
    const D3D11_VIEWPORT Viewport = { 0, 0, SIZE, SIZE, 0, 1 };
    const UINT Stride = sizeof(CORNER), Offset = 0;
    D3D11_TEXTURE2D_DESC Desc = { SIZE, SIZE, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET };
    D3D11_RASTERIZER_DESC RasterDesc = { D3D11_FILL_SOLID, D3D11_CULL_NONE };
    ID3D11RasterizerState *Raster = NULL;
    HRESULT Hr;

    Hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Level, 1, D3D11_SDK_VERSION, &Check.Device, NULL, &Check.Context);
    ok(Hr == S_OK, "device: %#lx\n", Hr);
    if (FAILED(Hr))
        return;
    RasterDesc.DepthClipEnable = TRUE;
    Hr = Check.Device->CreateRasterizerState(&RasterDesc, &Raster);
    ok(Hr == S_OK, "rasterizer state: %#lx\n", Hr);
    Hr = Check.Device->CreateBuffer(&BufferDesc, NULL, &Check.Buffer);
    ok(Hr == S_OK, "buffer: %#lx\n", Hr);
    for (UINT Target = 0; Target < 2; Target++)
    {
        Hr = Check.Device->CreateTexture2D(&Desc, NULL, &Check.Textures[Target]);
        ok(Hr == S_OK, "target: %#lx\n", Hr);
        if (FAILED(Hr))
            continue;
        Hr = Check.Device->CreateRenderTargetView(Check.Textures[Target], NULL, &Check.Targets[Target]);
        ok(Hr == S_OK, "target view: %#lx\n", Hr);
    }
    Desc.Usage = D3D11_USAGE_STAGING;
    Desc.BindFlags = 0;
    Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Hr = Check.Device->CreateTexture2D(&Desc, NULL, &Check.Staging);
    ok(Hr == S_OK, "staging: %#lx\n", Hr);
    if (Raster && Check.Buffer && Check.Targets[0] && Check.Targets[1] && Check.Staging)
    {
        Check.Context->RSSetState(Raster);
        Check.Context->RSSetViewports(1, &Viewport);
        Check.Context->OMSetRenderTargets(2, Check.Targets, NULL);
        Check.Context->IASetVertexBuffers(0, 1, &Check.Buffer, &Stride, &Offset);
        MakeTriangles();
        if (Draw(Check, ARRAYSIZE(Layouts), PathVertex, UseNone, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, SHAPES * 3, "uncut"))
        {
            memcpy(Whole, Check.Images[0], sizeof(Whole));
            for (UINT Layout = 0; Layout < ARRAYSIZE(Layouts); Layout++)
                for (UINT Path = 0; Path < PathCount; Path++)
                    for (UINT Use = 0; Use < UseCount; Use++)
                    {
                        char Name[128];

                        sprintf(Name, "clip %u+%u, cull %u+%u, written by the %s shader, pixel shader reads %s", Layouts[Layout].Clips0, Layouts[Layout].Clips1,
                                Layouts[Layout].Culls0, Layouts[Layout].Culls1, PathNames[Path], UseNames[Use]);
                        if (Draw(Check, Layout, (PATH)Path, (USE)Use, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, SHAPES * 3, Name))
                            CheckTriangles(Images, Layout, (USE)Use, Name);
                    }
            for (UINT Layout = 0; Layout < ARRAYSIZE(Layouts); Layout++)
                CheckStream(Check, Layout);
            for (UINT Count = 1; Count <= 3; Count++)
                CheckWhole(Check, Count);
            CheckModes(Check);
            CheckPlaces(Check);
        }
    }
    DROP(Check.Input);
    DROP(Check.Staging);
    for (UINT Target = 0; Target < 2; Target++)
    {
        DROP(Check.Targets[Target]);
        DROP(Check.Textures[Target]);
    }
    DROP(Check.Buffer);
    DROP(Raster);
    DROP(Check.Context);
    DROP(Check.Device);
}
