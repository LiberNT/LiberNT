/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stream output of the vertex and the domain stage without a geometry shader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#define COBJMACROS
#include <windows.h>
#include <math.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wine/test.h>

#define MAX_VERTICES 64

struct vertex
{
    float position[4];
    float tag[2];
};

static const char shader_source[] =
    "cbuffer factors : register(b0) { float4 edges; float2 inside; float2 unused; };\n"
    "struct point_t { float4 position : SV_Position; float2 tag : TAG; };\n"
    "struct constants { float e[4] : SV_TessFactor; float i[2] : SV_InsideTessFactor; };\n"
    "struct lines { float e[2] : SV_TessFactor; };\n"
    "point_t vs(uint id : SV_VertexID)\n"
    "{\n"
    "    point_t o;\n"
    "    o.position = float4((id & 1) ? 1 : -1, (id & 2) ? -1 : 1, 0, 1);\n"
    "    o.tag = float2(id, 7);\n"
    "    return o;\n"
    "}\n"
    "constants patch()\n"
    "{\n"
    "    constants c;\n"
    "    c.e[0] = edges.x; c.e[1] = edges.y; c.e[2] = edges.z; c.e[3] = edges.w;\n"
    "    c.i[0] = inside.x; c.i[1] = inside.y;\n"
    "    return c;\n"
    "}\n"
    "lines line_patch() { lines c; c.e[0] = edges.x; c.e[1] = edges.y; return c; }\n"
    "[domain(\"quad\")] [partitioning(\"integer\")] [outputtopology(\"triangle_cw\")]\n"
    "[outputcontrolpoints(4)] [patchconstantfunc(\"patch\")]\n"
    "point_t hs(InputPatch<point_t, 4> p, uint id : SV_OutputControlPointID) { return p[id]; }\n"
    "[domain(\"isoline\")] [partitioning(\"integer\")] [outputtopology(\"line\")]\n"
    "[outputcontrolpoints(4)] [patchconstantfunc(\"line_patch\")]\n"
    "point_t hs_line(InputPatch<point_t, 4> p, uint id : SV_OutputControlPointID) { return p[id]; }\n"
    "point_t place(float2 uv, float4 a, float4 b, float4 c, float4 d)\n"
    "{\n"
    "    point_t o;\n"
    "    o.position = lerp(lerp(a, b, uv.x), lerp(c, d, uv.x), uv.y);\n"
    "    o.tag = uv;\n"
    "    return o;\n"
    "}\n"
    "[domain(\"quad\")]\n"
    "point_t ds(constants c, float2 uv : SV_DomainLocation, const OutputPatch<point_t, 4> p)\n"
    "{ return place(uv, p[0].position, p[1].position, p[2].position, p[3].position); }\n"
    "[domain(\"isoline\")]\n"
    "point_t ds_line(lines c, float2 uv : SV_DomainLocation, const OutputPatch<point_t, 4> p)\n"
    "{ return place(uv, p[0].position, p[1].position, p[2].position, p[3].position); }\n"
    "float4 ps() : SV_Target { return float4(0, 1, 0, 1); }\n";

static ID3D11Device *device;
static ID3D11DeviceContext *context;
static ID3D11Buffer *output, *output_copy;
static D3D_DRIVER_TYPE driver_type;

static ID3DBlob *compile(const char *entry, const char *profile)
{
    ID3DBlob *code = NULL, *errors = NULL;
    HRESULT hr = D3DCompile(shader_source, sizeof(shader_source) - 1, NULL, NULL, NULL, entry, profile, 0, 0, &code, &errors);

    ok(hr == S_OK, "%s: D3DCompile: %#lx %s\n", entry, hr, errors ? (char *)ID3D10Blob_GetBufferPointer(errors) : "");
    if (errors)
        ID3D10Blob_Release(errors);
    return code;
}

static ID3D11GeometryShader *create_capture(ID3DBlob *code, UINT rasterized)
{
    static const D3D11_SO_DECLARATION_ENTRY entries[] =
    {
        { 0, "SV_Position", 0, 0, 4, 0 },
        { 0, "TAG", 0, 0, 2, 0 },
    };
    static const UINT stride = sizeof(struct vertex);
    ID3D11GeometryShader *shader = NULL;
    HRESULT hr;

    hr = ID3D11Device_CreateGeometryShaderWithStreamOutput(device, ID3D10Blob_GetBufferPointer(code),
            ID3D10Blob_GetBufferSize(code), entries, ARRAYSIZE(entries), &stride, 1, rasterized, NULL, &shader);
    ok(hr == S_OK, "CreateGeometryShaderWithStreamOutput: %#lx\n", hr);
    return shader;
}

static UINT draw_captured(const char *name, ID3D11GeometryShader *capture, UINT corners, UINT primitives, struct vertex *vertices)
{
    D3D11_QUERY_DATA_SO_STATISTICS statistics = {0};
    D3D11_QUERY_DESC query_desc = { D3D11_QUERY_SO_STATISTICS, 0 };
    ID3D11Buffer *none = NULL;
    D3D11_MAPPED_SUBRESOURCE map;
    ID3D11Query *query;
    UINT offset = 0;
    HRESULT hr;

    hr = ID3D11Device_CreateQuery(device, &query_desc, &query);
    ok(hr == S_OK, "%s: CreateQuery: %#lx\n", name, hr);
    if (FAILED(hr))
        return 0;

    ID3D11DeviceContext_GSSetShader(context, capture, NULL, 0);
    ID3D11DeviceContext_SOSetTargets(context, 1, &output, &offset);
    ID3D11DeviceContext_Begin(context, (ID3D11Asynchronous *)query);
    ID3D11DeviceContext_Draw(context, 4, 0);
    ID3D11DeviceContext_End(context, (ID3D11Asynchronous *)query);
    ID3D11DeviceContext_SOSetTargets(context, 1, &none, &offset);
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)output_copy, (ID3D11Resource *)output);

    memset(vertices, 0, MAX_VERTICES * sizeof(*vertices));
    hr = ID3D11DeviceContext_Map(context, (ID3D11Resource *)output_copy, 0, D3D11_MAP_READ, 0, &map);
    ok(hr == S_OK, "%s: Map: %#lx\n", name, hr);
    if (SUCCEEDED(hr))
    {
        memcpy(vertices, map.pData, MAX_VERTICES * sizeof(*vertices));
        ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)output_copy, 0);
    }
    while ((hr = ID3D11DeviceContext_GetData(context, (ID3D11Asynchronous *)query, &statistics, sizeof(statistics), 0)) == S_FALSE)
        SwitchToThread();
    ok(hr == S_OK, "%s: GetData: %#lx\n", name, hr);
    ok(statistics.NumPrimitivesWritten == primitives, "%s: %I64u primitives written, expected %u\n", name,
            statistics.NumPrimitivesWritten, primitives);
    ok(statistics.PrimitivesStorageNeeded == primitives, "driver type %u, %s: %I64u primitives needed, expected %u\n", driver_type, name,
            statistics.PrimitivesStorageNeeded, primitives);
    ID3D11Query_Release(query);
    return min((UINT)statistics.NumPrimitivesWritten * corners, MAX_VERTICES);
}

static void check_tessellated(const char *name, const struct vertex *vertices, UINT count)
{
    UINT i;

    for (i = 0; i < count; ++i)
    {
        const struct vertex *v = &vertices[i];

        ok(fabs(v->position[0] - (v->tag[0] * 2 - 1)) < 0.001 && fabs(v->position[1] - (1 - v->tag[1] * 2)) < 0.001
                && v->position[2] == 0.0f && v->position[3] == 1.0f,
                "%s: vertex %u at %f,%f,%f,%f for %f,%f\n", name, i, v->position[0], v->position[1], v->position[2],
                v->position[3], v->tag[0], v->tag[1]);
    }
}

static float covered_area(const struct vertex *v, UINT count)
{
    float area = 0.0f;
    UINT i;

    for (i = 0; i + 2 < count; i += 3)
        area += ((v[i + 1].position[0] - v[i].position[0]) * (v[i + 2].position[1] - v[i].position[1])
                - (v[i + 2].position[0] - v[i].position[0]) * (v[i + 1].position[1] - v[i].position[1])) / 2.0f;
    return area;
}

static void set_factors(ID3D11Buffer *constants, float edge0, float edge1, float edge2, float edge3, float inside0, float inside1)
{
    float data[8] = { edge0, edge1, edge2, edge3, inside0, inside1 };

    ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource *)constants, 0, NULL, data, 0, 0);
}

static DWORD read_target(ID3D11Texture2D *target)
{
    D3D11_MAPPED_SUBRESOURCE map;
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D *copy;
    DWORD value = 0;

    ID3D11Texture2D_GetDesc(target, &desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(ID3D11Device_CreateTexture2D(device, &desc, NULL, &copy)))
        return 0;
    ID3D11DeviceContext_CopyResource(context, (ID3D11Resource *)copy, (ID3D11Resource *)target);
    if (SUCCEEDED(ID3D11DeviceContext_Map(context, (ID3D11Resource *)copy, 0, D3D11_MAP_READ, 0, &map)))
    {
        value = *(DWORD *)((char *)map.pData + 8 * map.RowPitch + 8 * sizeof(DWORD));
        ID3D11DeviceContext_Unmap(context, (ID3D11Resource *)copy, 0);
    }
    ID3D11Texture2D_Release(copy);
    return value;
}

static void run(D3D_DRIVER_TYPE type)
{
    static const char *const names[] = { "vs", "hs", "hs_line", "ds", "ds_line", "ps" };
    static const char *const profiles[] = { "vs_5_0", "hs_5_0", "hs_5_0", "ds_5_0", "ds_5_0", "ps_5_0" };
    static const D3D_FEATURE_LEVEL wanted = D3D_FEATURE_LEVEL_11_0;
    static const D3D11_VIEWPORT viewport = { 0, 0, 16, 16, 0, 1 };
    static const float black[4] = { 0 };
    D3D11_TEXTURE2D_DESC target_desc = { 16, 16, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT,
            D3D11_BIND_RENDER_TARGET, 0, 0 };
    D3D11_RASTERIZER_DESC raster_desc = { D3D11_FILL_SOLID, D3D11_CULL_NONE };
    D3D11_BUFFER_DESC desc = { MAX_VERTICES * sizeof(struct vertex), D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT };
    ID3D11GeometryShader *capture_vs = NULL, *capture_ds = NULL, *capture_line = NULL, *capture_both = NULL;
    ID3D11HullShader *hs = NULL, *hs_line = NULL;
    ID3D11DomainShader *ds = NULL, *ds_line = NULL;
    ID3D11RasterizerState *raster = NULL;
    ID3D11RenderTargetView *view = NULL;
    struct vertex vertices[MAX_VERTICES];
    ID3D11Buffer *constants = NULL;
    ID3D11Texture2D *target = NULL;
    ID3D11VertexShader *vs = NULL;
    ID3D11PixelShader *ps = NULL;
    ID3DBlob *code[6] = {0};
    DWORD color;
    HRESULT hr;
    UINT i, n, first_line;

    driver_type = type;
    hr = D3D11CreateDevice(NULL, type, NULL, 0, &wanted, 1, D3D11_SDK_VERSION, &device, NULL, &context);
    if (FAILED(hr))
    {
        skip("no device of type %u: %#lx\n", type, hr);
        return;
    }
    for (i = 0; i < ARRAYSIZE(names); ++i)
        code[i] = compile(names[i], profiles[i]);

#define CREATE(method, index, out) \
    hr = ID3D11Device_##method(device, ID3D10Blob_GetBufferPointer(code[index]), ID3D10Blob_GetBufferSize(code[index]), NULL, out); \
    ok(hr == S_OK, #method " %s: %#lx\n", names[index], hr);

    CREATE(CreateVertexShader, 0, &vs);
    CREATE(CreateHullShader, 1, &hs);
    CREATE(CreateHullShader, 2, &hs_line);
    CREATE(CreateDomainShader, 3, &ds);
    CREATE(CreateDomainShader, 4, &ds_line);
    CREATE(CreatePixelShader, 5, &ps);
#undef CREATE
    capture_vs = create_capture(code[0], D3D11_SO_NO_RASTERIZED_STREAM);
    capture_ds = create_capture(code[3], D3D11_SO_NO_RASTERIZED_STREAM);
    capture_line = create_capture(code[4], D3D11_SO_NO_RASTERIZED_STREAM);
    capture_both = create_capture(code[3], 0);

    hr = ID3D11Device_CreateBuffer(device, &desc, NULL, &output);
    ok(hr == S_OK, "CreateBuffer: %#lx\n", hr);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    hr = ID3D11Device_CreateBuffer(device, &desc, NULL, &output_copy);
    ok(hr == S_OK, "CreateBuffer: %#lx\n", hr);
    desc.ByteWidth = 32;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    desc.CPUAccessFlags = 0;
    hr = ID3D11Device_CreateBuffer(device, &desc, NULL, &constants);
    ok(hr == S_OK, "CreateBuffer: %#lx\n", hr);
    hr = ID3D11Device_CreateTexture2D(device, &target_desc, NULL, &target);
    ok(hr == S_OK, "CreateTexture2D: %#lx\n", hr);
    hr = ID3D11Device_CreateRenderTargetView(device, (ID3D11Resource *)target, NULL, &view);
    ok(hr == S_OK, "CreateRenderTargetView: %#lx\n", hr);
    raster_desc.DepthClipEnable = TRUE;
    hr = ID3D11Device_CreateRasterizerState(device, &raster_desc, &raster);
    ok(hr == S_OK, "CreateRasterizerState: %#lx\n", hr);

    ID3D11DeviceContext_RSSetState(context, raster);
    ID3D11DeviceContext_RSSetViewports(context, 1, &viewport);
    ID3D11DeviceContext_HSSetConstantBuffers(context, 0, 1, &constants);
    ID3D11DeviceContext_VSSetShader(context, vs, NULL, 0);

    ID3D11DeviceContext_IASetPrimitiveTopology(context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    n = draw_captured("vertex stage", capture_vs, 3, 2, vertices);
    for (i = 0; i < n; ++i)
        ok(vertices[i].tag[1] == 7.0f, "vertex stage: vertex %u has tag %f\n", i, vertices[i].tag[1]);

    ID3D11DeviceContext_IASetPrimitiveTopology(context, D3D11_PRIMITIVE_TOPOLOGY_4_CONTROL_POINT_PATCHLIST);
    ID3D11DeviceContext_HSSetShader(context, hs, NULL, 0);
    ID3D11DeviceContext_DSSetShader(context, ds, NULL, 0);
    set_factors(constants, 1, 1, 1, 1, 1, 1);
    n = draw_captured("one quad", capture_ds, 3, 2, vertices);
    check_tessellated("one quad", vertices, n);
    ok(fabs(covered_area(vertices, n) + 4.0f) < 0.001f, "one quad: area %f\n", covered_area(vertices, n));

    set_factors(constants, 2, 2, 2, 2, 2, 2);
    n = draw_captured("four quads", capture_ds, 3, 8, vertices);
    check_tessellated("four quads", vertices, n);
    ok(fabs(covered_area(vertices, n) + 4.0f) < 0.001f, "four quads: area %f\n", covered_area(vertices, n));

    set_factors(constants, 0, 2, 2, 2, 2, 2);
    draw_captured("culled patch", capture_ds, 3, 0, vertices);

    ID3D11DeviceContext_HSSetShader(context, hs_line, NULL, 0);
    ID3D11DeviceContext_DSSetShader(context, ds_line, NULL, 0);
    set_factors(constants, 2, 3, 0, 0, 0, 0);
    n = draw_captured("isolines", capture_line, 2, 6, vertices);
    check_tessellated("isolines", vertices, n);
    for (i = 0, first_line = 0; i + 1 < n; i += 2)
    {
        ok(vertices[i].tag[1] == vertices[i + 1].tag[1], "isolines: segment %u joins lines %f and %f\n", i / 2,
                vertices[i].tag[1], vertices[i + 1].tag[1]);
        ok(vertices[i].tag[1] == 0.0f || vertices[i].tag[1] == 0.5f, "isolines: segment %u on line %f\n", i / 2,
                vertices[i].tag[1]);
        first_line += vertices[i].tag[1] == 0.0f;
    }
    ok(first_line == 3, "isolines: %u segments on the first line\n", first_line);

    /* Capture and rasterization of the same draw, then a draw without capture. */
    ID3D11DeviceContext_HSSetShader(context, hs, NULL, 0);
    ID3D11DeviceContext_DSSetShader(context, ds, NULL, 0);
    ID3D11DeviceContext_PSSetShader(context, ps, NULL, 0);
    ID3D11DeviceContext_OMSetRenderTargets(context, 1, &view, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(context, view, black);
    set_factors(constants, 1, 1, 1, 1, 1, 1);
    draw_captured("capture and draw", capture_both, 3, 2, vertices);
    color = read_target(target);
    ok(color == 0xff00ff00, "capture and draw: pixel %08lx\n", color);

    ID3D11DeviceContext_ClearRenderTargetView(context, view, black);
    draw_captured("capture only", capture_ds, 3, 2, vertices);
    color = read_target(target);
    ok(color == 0, "capture only: pixel %08lx\n", color);

    ID3D11DeviceContext_ClearRenderTargetView(context, view, black);
    draw_captured("no capture", NULL, 3, 0, vertices);
    color = read_target(target);
    ok(color == 0xff00ff00, "no capture: pixel %08lx\n", color);

    ID3D11DeviceContext_HSSetShader(context, NULL, NULL, 0);
    ID3D11DeviceContext_DSSetShader(context, NULL, NULL, 0);
    ID3D11DeviceContext_IASetPrimitiveTopology(context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_ClearRenderTargetView(context, view, black);
    n = draw_captured("vertex stage again", capture_vs, 3, 2, vertices);
    for (i = 0; i < n; ++i)
        ok(vertices[i].tag[1] == 7.0f, "vertex stage again: vertex %u has tag %f\n", i, vertices[i].tag[1]);
    color = read_target(target);
    ok(color == 0, "vertex stage again: pixel %08lx\n", color);

    ID3D11DeviceContext_ClearState(context);
    ID3D11RasterizerState_Release(raster);
    ID3D11RenderTargetView_Release(view);
    ID3D11Texture2D_Release(target);
    ID3D11Buffer_Release(constants);
    ID3D11Buffer_Release(output_copy);
    ID3D11Buffer_Release(output);
    ID3D11GeometryShader_Release(capture_both);
    ID3D11GeometryShader_Release(capture_line);
    ID3D11GeometryShader_Release(capture_ds);
    ID3D11GeometryShader_Release(capture_vs);
    ID3D11PixelShader_Release(ps);
    ID3D11DomainShader_Release(ds_line);
    ID3D11DomainShader_Release(ds);
    ID3D11HullShader_Release(hs_line);
    ID3D11HullShader_Release(hs);
    ID3D11VertexShader_Release(vs);
    for (i = 0; i < ARRAYSIZE(code); ++i)
        ID3D10Blob_Release(code[i]);
    ID3D11DeviceContext_Release(context);
    ok(ID3D11Device_Release(device) == 0, "the device is still referenced\n");
}

START_TEST(so_stages)
{
    run(D3D_DRIVER_TYPE_WARP);
    run(D3D_DRIVER_TYPE_HARDWARE);
}
