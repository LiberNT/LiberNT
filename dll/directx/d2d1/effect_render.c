/*
 * PROJECT:     LiberNT Direct2D
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Renders the output of Direct2D built-in effects into intermediate targets
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "device_private.h"
#include <d3dcompiler.h>
#include <limits.h>

WINE_DEFAULT_DEBUG_CHANNEL(d2d);

#define D2D_EFFECT_OP_COPY          0
#define D2D_EFFECT_OP_OPACITY       1
#define D2D_EFFECT_OP_CROP          2
#define D2D_EFFECT_OP_COMPOSITE     3
#define D2D_EFFECT_OP_COLOR_MATRIX  4
#define D2D_EFFECT_OP_GRAYSCALE     5

#define D2D_EFFECT_MATRIX_PREMULTIPLIED     0x1
#define D2D_EFFECT_MATRIX_CLAMP             0x2

#define D2D_EFFECT_MAX_DEPTH        64
#define D2D_EFFECT_MAX_EXTENT       16384.0f

struct d2d_effect_pass_cb
{
    float origin[2];
    UINT op;
    UINT mode;
    float input[2][3][4];
    float value[4];
    float rect[4];
    float matrix[5][4];
};

C_ASSERT(sizeof(struct d2d_effect_pass_cb) % 16 == 0);

struct d2d_effect_renderer
{
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
    ID3D11Buffer *cb;
    ID3D11SamplerState *point;
    ID3D11SamplerState *linear;
};

struct d2d_effect_input
{
    struct d2d_bitmap *bitmap;
    D2D1_RECT_F rect;
    D2D1_MATRIX_3X2_F transform;
    BOOL linear;
};

static const char d2d_effect_vs_code[] =
    "float4 main(uint id : SV_VertexID) : SV_POSITION\n"
    "{\n"
    "    float2 t = float2((id << 1) & 2, id & 2);\n"
    "    return float4(t * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);\n"
    "}\n";

static const char d2d_effect_ps_code[] =
    "cbuffer pass_cb : register(b0)\n"
    "{\n"
    "    float2 origin;\n"
    "    uint op;\n"
    "    uint mode;\n"
    "    float4 in0_x, in0_y, in0_rect;\n"
    "    float4 in1_x, in1_y, in1_rect;\n"
    "    float4 value;\n"
    "    float4 rect;\n"
    "    float4 matrix_rows[5];\n"
    "};\n"
    "Texture2D t0 : register(t0);\n"
    "Texture2D t1 : register(t1);\n"
    "SamplerState s0 : register(s0);\n"
    "SamplerState s1 : register(s1);\n"
    "\n"
    "float4 sample_input(Texture2D t, SamplerState s, float4 x, float4 y, float4 r, float2 p)\n"
    "{\n"
    "    float2 q = float2(dot(x.xyz, float3(p, 1.0f)), dot(y.xyz, float3(p, 1.0f)));\n"
    "    return t.SampleLevel(s, (q - r.xy) / r.zw, 0.0f);\n"
    "}\n"
    "\n"
    "bool inside(float2 p, float4 r)\n"
    "{\n"
    "    return p.x >= r.x && p.y >= r.y && p.x < r.z && p.y < r.w;\n"
    "}\n"
    "\n"
    "float4 composite(float4 d, float4 s, float2 p)\n"
    "{\n"
    "    switch (mode)\n"
    "    {\n"
    "        case 1: return s * (1.0f - d.a) + d;\n"
    "        case 2: return s * d.a;\n"
    "        case 3: return d * s.a;\n"
    "        case 4: return s * (1.0f - d.a);\n"
    "        case 5: return d * (1.0f - s.a);\n"
    "        case 6: return float4(s.rgb * d.a + d.rgb * (1.0f - s.a), d.a);\n"
    "        case 7: return float4(s.rgb * (1.0f - d.a) + d.rgb * s.a, s.a);\n"
    "        case 8: return s * (1.0f - d.a) + d * (1.0f - s.a);\n"
    "        case 9: return saturate(s + d);\n"
    "        case 10: return s;\n"
    "        case 11: return inside(p, rect) ? s : d;\n"
    "        default: return s + d * (1.0f - s.a);\n"
    "    }\n"
    "}\n"
    "\n"
    "float4 main(float4 position : SV_POSITION) : SV_TARGET\n"
    "{\n"
    "    float2 p = origin + position.xy;\n"
    "    float4 c = sample_input(t0, s0, in0_x, in0_y, in0_rect, p);\n"
    "    float4 r;\n"
    "\n"
    "    switch (op)\n"
    "    {\n"
    "        case 1:\n"
    "            return c * value.x;\n"
    "        case 2:\n"
    "            return inside(p, rect) ? c : float4(0.0f, 0.0f, 0.0f, 0.0f);\n"
    "        case 3:\n"
    "            return composite(c, sample_input(t1, s1, in1_x, in1_y, in1_rect, p), p);\n"
    "        case 4:\n"
    "            if (mode & 1)\n"
    "                c.rgb = c.a > 0.0f ? c.rgb / c.a : float3(0.0f, 0.0f, 0.0f);\n"
    "            r = c.r * matrix_rows[0] + c.g * matrix_rows[1] + c.b * matrix_rows[2]\n"
    "                    + c.a * matrix_rows[3] + matrix_rows[4];\n"
    "            if (mode & 2)\n"
    "                r = saturate(r);\n"
    "            if (mode & 1)\n"
    "                r.rgb *= saturate(r.a);\n"
    "            return r;\n"
    "        case 5:\n"
    "            return float4(dot(c.rgb, float3(0.299f, 0.587f, 0.114f)).xxx, c.a);\n"
    "        default:\n"
    "            return c;\n"
    "    }\n"
    "}\n";

static const D2D1_MATRIX_3X2_F d2d_effect_identity = {{{1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f}}};

static void d2d_effect_rect_set_infinite(D2D1_RECT_F *rect)
{
    d2d_rect_set(rect, -(float)INT_MAX, -(float)INT_MAX, (float)INT_MAX, (float)INT_MAX);
}

static BOOL d2d_effect_rect_is_empty(const D2D1_RECT_F *rect)
{
    return !(rect->left < rect->right && rect->top < rect->bottom);
}

static BOOL d2d_effect_rect_is_infinite(const D2D1_RECT_F *rect)
{
    return rect->left <= -(float)INT_MAX || rect->top <= -(float)INT_MAX
            || rect->right >= (float)INT_MAX || rect->bottom >= (float)INT_MAX;
}

static void d2d_effect_rect_union(D2D1_RECT_F *dst, const D2D1_RECT_F *src)
{
    if (d2d_effect_rect_is_empty(src))
        return;
    if (d2d_effect_rect_is_empty(dst))
    {
        *dst = *src;
        return;
    }
    dst->left = min(dst->left, src->left);
    dst->top = min(dst->top, src->top);
    dst->right = max(dst->right, src->right);
    dst->bottom = max(dst->bottom, src->bottom);
}

static void d2d_effect_rect_transform(D2D1_RECT_F *dst, const D2D1_MATRIX_3X2_F *matrix, const D2D1_RECT_F *src)
{
    D2D1_POINT_2F point;

    d2d_point_transform(&point, matrix, src->left, src->top);
    d2d_rect_set(dst, point.x, point.y, point.x, point.y);
    d2d_point_transform(&point, matrix, src->right, src->top);
    d2d_rect_expand(dst, &point);
    d2d_point_transform(&point, matrix, src->left, src->bottom);
    d2d_rect_expand(dst, &point);
    d2d_point_transform(&point, matrix, src->right, src->bottom);
    d2d_rect_expand(dst, &point);
}

static void d2d_effect_rect_snap(D2D1_RECT_F *rect)
{
    rect->left = floorf(rect->left);
    rect->top = floorf(rect->top);
    rect->right = ceilf(rect->right);
    rect->bottom = ceilf(rect->bottom);
}

static HRESULT d2d_effect_get(struct d2d_effect *effect, UINT32 index, D2D1_PROPERTY_TYPE type, void *value,
        UINT32 size)
{
    return ID2D1Effect_GetValue(&effect->ID2D1Effect_iface, index, type, value, size);
}

static ID2D1Image *d2d_effect_input_image(struct d2d_effect *effect, unsigned int index)
{
    return index < effect->input_count ? effect->inputs[index] : NULL;
}

static HRESULT d2d_effect_image_bounds(struct d2d_device_context *context, ID2D1Image *image,
        D2D1_RECT_F *bounds, unsigned int depth);

static HRESULT d2d_effect_input_bounds(struct d2d_device_context *context, struct d2d_effect *effect,
        unsigned int index, D2D1_RECT_F *bounds, unsigned int depth)
{
    ID2D1Image *input = d2d_effect_input_image(effect, index);

    if (!input)
    {
        /* TODO: INFO_NEEDED: the outcome of drawing an effect whose input is not set; it draws nothing for now */
        d2d_rect_set(bounds, 0.0f, 0.0f, 0.0f, 0.0f);
        return S_OK;
    }
    return d2d_effect_image_bounds(context, input, bounds, depth + 1);
}

static HRESULT d2d_effect_bounds(struct d2d_device_context *context, struct d2d_effect *effect,
        D2D1_RECT_F *bounds, unsigned int depth)
{
    D2D1_VECTOR_4F crop;
    D2D1_MATRIX_3X2_F matrix;
    D2D1_RECT_F input;
    unsigned int i;
    HRESULT hr;
    CLSID id;

    if (depth > D2D_EFFECT_MAX_DEPTH)
        return D2DERR_CYCLIC_GRAPH;
    if (FAILED(hr = d2d_effect_get(effect, D2D1_PROPERTY_CLSID, D2D1_PROPERTY_TYPE_CLSID, &id, sizeof(id))))
        return hr;

    if (IsEqualGUID(&id, &CLSID_D2D1Flood))
    {
        d2d_effect_rect_set_infinite(bounds);
        return S_OK;
    }
    if (IsEqualGUID(&id, &CLSID_D2D1Crop))
    {
        if (FAILED(hr = d2d_effect_input_bounds(context, effect, 0, bounds, depth)))
            return hr;
        if (FAILED(hr = d2d_effect_get(effect, D2D1_CROP_PROP_RECT, D2D1_PROPERTY_TYPE_VECTOR4, &crop, sizeof(crop))))
            return hr;
        d2d_rect_set(&input, crop.x, crop.y, crop.z, crop.w);
        d2d_rect_intersect(bounds, &input);
        if (d2d_effect_rect_is_empty(bounds))
            d2d_rect_set(bounds, 0.0f, 0.0f, 0.0f, 0.0f);
        return S_OK;
    }
    if (IsEqualGUID(&id, &CLSID_D2D1Composite))
    {
        d2d_rect_set(bounds, 0.0f, 0.0f, 0.0f, 0.0f);
        for (i = 0; i < effect->input_count; ++i)
        {
            if (FAILED(hr = d2d_effect_input_bounds(context, effect, i, &input, depth)))
                return hr;
            d2d_effect_rect_union(bounds, &input);
        }
        return S_OK;
    }
    if (IsEqualGUID(&id, &CLSID_D2D12DAffineTransform))
    {
        if (FAILED(hr = d2d_effect_input_bounds(context, effect, 0, &input, depth)))
            return hr;
        if (FAILED(hr = d2d_effect_get(effect, D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX,
                D2D1_PROPERTY_TYPE_MATRIX_3X2, &matrix, sizeof(matrix))))
            return hr;
        if (d2d_effect_rect_is_infinite(&input) || d2d_effect_rect_is_empty(&input))
        {
            *bounds = input;
            return S_OK;
        }
        /* The output covers the pixels whose centers fall in the transformed sampling footprint of the input. */
        /* TODO: INFO_NEEDED: the footprint for the nearest neighbor and other interpolation modes and the hard border */
        d2d_rect_set(&input, input.left - 0.5f, input.top - 0.5f, input.right + 0.5f, input.bottom + 0.5f);
        d2d_effect_rect_transform(bounds, &matrix, &input);
        d2d_rect_set(bounds, floorf(bounds->left + 0.5f), floorf(bounds->top + 0.5f),
                ceilf(bounds->right - 0.5f), ceilf(bounds->bottom - 0.5f));
        return S_OK;
    }
    if (IsEqualGUID(&id, &CLSID_D2D1Opacity) || IsEqualGUID(&id, &CLSID_D2D1ColorMatrix)
            || IsEqualGUID(&id, &CLSID_D2D1Grayscale))
    {
        return d2d_effect_input_bounds(context, effect, 0, bounds, depth);
    }

    /* TODO: the bounds of the other built-in and custom effects; they draw nothing for now */
    FIXME("Bounds of effect %s are not implemented.\n", debugstr_guid(&id));
    d2d_rect_set(bounds, 0.0f, 0.0f, 0.0f, 0.0f);
    return S_OK;
}

static HRESULT d2d_effect_image_bounds(struct d2d_device_context *context, ID2D1Image *image,
        D2D1_RECT_F *bounds, unsigned int depth)
{
    struct d2d_effect *effect;
    ID2D1Bitmap *bitmap;
    D2D1_SIZE_F size;

    if (SUCCEEDED(ID2D1Image_QueryInterface(image, &IID_ID2D1Bitmap, (void **)&bitmap)))
    {
        size = ID2D1Bitmap_GetSize(bitmap);
        d2d_rect_set(bounds, 0.0f, 0.0f, size.width, size.height);
        ID2D1Bitmap_Release(bitmap);
        return S_OK;
    }
    if ((effect = d2d_effect_from_image(image)))
        return d2d_effect_bounds(context, effect, bounds, depth);

    /* TODO: command lists and other images as effect inputs */
    FIXME("Bounds of image %p are not implemented.\n", image);
    d2d_rect_set(bounds, 0.0f, 0.0f, 0.0f, 0.0f);
    return S_OK;
}

HRESULT d2d_effect_image_get_bounds(struct d2d_device_context *context, ID2D1Image *image, D2D1_RECT_F *bounds)
{
    return d2d_effect_image_bounds(context, image, bounds, 0);
}

static HRESULT d2d_effect_renderer_create(struct d2d_device_context *context, struct d2d_effect_renderer **out)
{
    D3D11_SAMPLER_DESC sampler_desc;
    struct d2d_effect_renderer *renderer;
    D3D11_BUFFER_DESC cb_desc;
    ID3D10Blob *code = NULL;
    HRESULT hr;

    if (!(renderer = calloc(1, sizeof(*renderer))))
        return E_OUTOFMEMORY;

    hr = D3DCompile(d2d_effect_vs_code, sizeof(d2d_effect_vs_code) - 1, "effect_vs", NULL, NULL,
            "main", "vs_4_0", 0, 0, &code, NULL);
    if (SUCCEEDED(hr))
    {
        hr = ID3D11Device1_CreateVertexShader(context->d3d_device, ID3D10Blob_GetBufferPointer(code),
                ID3D10Blob_GetBufferSize(code), NULL, &renderer->vs);
        ID3D10Blob_Release(code);
        code = NULL;
    }
    if (SUCCEEDED(hr))
        hr = D3DCompile(d2d_effect_ps_code, sizeof(d2d_effect_ps_code) - 1, "effect_ps", NULL, NULL,
                "main", "ps_4_0", 0, 0, &code, NULL);
    if (SUCCEEDED(hr))
    {
        hr = ID3D11Device1_CreatePixelShader(context->d3d_device, ID3D10Blob_GetBufferPointer(code),
                ID3D10Blob_GetBufferSize(code), NULL, &renderer->ps);
        ID3D10Blob_Release(code);
    }
    if (SUCCEEDED(hr))
    {
        memset(&cb_desc, 0, sizeof(cb_desc));
        cb_desc.ByteWidth = sizeof(struct d2d_effect_pass_cb);
        cb_desc.Usage = D3D11_USAGE_DEFAULT;
        cb_desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        hr = ID3D11Device1_CreateBuffer(context->d3d_device, &cb_desc, NULL, &renderer->cb);
    }
    if (SUCCEEDED(hr))
    {
        memset(&sampler_desc, 0, sizeof(sampler_desc));
        sampler_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        sampler_desc.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
        sampler_desc.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
        sampler_desc.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
        sampler_desc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sampler_desc.MaxLOD = D3D11_FLOAT32_MAX;
        hr = ID3D11Device1_CreateSamplerState(context->d3d_device, &sampler_desc, &renderer->point);
        if (SUCCEEDED(hr))
        {
            sampler_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
            hr = ID3D11Device1_CreateSamplerState(context->d3d_device, &sampler_desc, &renderer->linear);
        }
    }

    if (FAILED(hr))
    {
        WARN("Failed to create the effect renderer, hr %#lx.\n", hr);
        context->effect_renderer = renderer;
        d2d_effect_renderer_release(context);
        return hr;
    }
    *out = renderer;
    return S_OK;
}

void d2d_effect_renderer_release(struct d2d_device_context *context)
{
    struct d2d_effect_renderer *renderer = context->effect_renderer;

    if (!renderer)
        return;
    if (renderer->linear)
        ID3D11SamplerState_Release(renderer->linear);
    if (renderer->point)
        ID3D11SamplerState_Release(renderer->point);
    if (renderer->cb)
        ID3D11Buffer_Release(renderer->cb);
    if (renderer->ps)
        ID3D11PixelShader_Release(renderer->ps);
    if (renderer->vs)
        ID3D11VertexShader_Release(renderer->vs);
    free(renderer);
    context->effect_renderer = NULL;
}

static HRESULT d2d_effect_create_intermediate(struct d2d_device_context *context, const D2D1_RECT_F *region,
        struct d2d_bitmap **bitmap)
{
    D2D1_BITMAP_PROPERTIES1 desc;
    D2D1_SIZE_U size;

    assert(!d2d_effect_rect_is_empty(region));
    size.width = (UINT32)(region->right - region->left);
    size.height = (UINT32)(region->bottom - region->top);
    /* TODO: intermediates follow the context's buffer precision; they are 8 bits per channel for now */
    desc.pixelFormat.format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.pixelFormat.alphaMode = D2D1_ALPHA_MODE_PREMULTIPLIED;
    desc.dpiX = 96.0f;
    desc.dpiY = 96.0f;
    desc.bitmapOptions = D2D1_BITMAP_OPTIONS_TARGET;
    desc.colorContext = NULL;
    return d2d_bitmap_create(context, size, NULL, 0, &desc, bitmap);
}

static void d2d_effect_input_init(struct d2d_effect_input *input, struct d2d_bitmap *bitmap,
        const D2D1_RECT_F *rect)
{
    input->bitmap = bitmap;
    input->rect = *rect;
    input->transform = d2d_effect_identity;
    input->linear = FALSE;
}

static void d2d_effect_cb_set_input(struct d2d_effect_pass_cb *cb, unsigned int index,
        const struct d2d_effect_input *input)
{
    float *x = cb->input[index][0], *y = cb->input[index][1], *rect = cb->input[index][2];

    x[0] = input->transform._11;
    x[1] = input->transform._21;
    x[2] = input->transform._31;
    x[3] = 0.0f;
    y[0] = input->transform._12;
    y[1] = input->transform._22;
    y[2] = input->transform._32;
    y[3] = 0.0f;
    rect[0] = input->rect.left;
    rect[1] = input->rect.top;
    rect[2] = max(input->rect.right - input->rect.left, 1.0f);
    rect[3] = max(input->rect.bottom - input->rect.top, 1.0f);
}

/* Draws one full-target pass of the effect pixel shader into target, which covers region in image space. */
static HRESULT d2d_effect_pass(struct d2d_device_context *context, struct d2d_bitmap *target,
        const D2D1_RECT_F *region, struct d2d_effect_pass_cb *cb, const struct d2d_effect_input *inputs,
        unsigned int input_count)
{
    ID3D11ShaderResourceView *views[2] = {NULL, NULL}, *unbind[2] = {NULL, NULL};
    ID3D11SamplerState *samplers[2];
    struct d2d_effect_renderer *renderer;
    ID3D11DeviceContext1 *d3d_context;
    D3D11_VIEWPORT viewport;
    unsigned int i;
    HRESULT hr;

    assert(input_count <= ARRAY_SIZE(views));
    if (!(renderer = context->effect_renderer))
    {
        if (FAILED(hr = d2d_effect_renderer_create(context, &renderer)))
            return hr;
        context->effect_renderer = renderer;
    }

    cb->origin[0] = region->left;
    cb->origin[1] = region->top;
    samplers[0] = samplers[1] = renderer->point;
    for (i = 0; i < input_count; ++i)
    {
        d2d_effect_cb_set_input(cb, i, &inputs[i]);
        views[i] = inputs[i].bitmap ? inputs[i].bitmap->srv : NULL;
        samplers[i] = inputs[i].linear ? renderer->linear : renderer->point;
    }

    viewport.TopLeftX = 0.0f;
    viewport.TopLeftY = 0.0f;
    viewport.Width = (float)target->pixel_size.width;
    viewport.Height = (float)target->pixel_size.height;
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;

    if (context->cs)
        EnterCriticalSection(context->cs);
    ID3D11Device1_GetImmediateContext1(context->d3d_device, &d3d_context);
    if (!context->state_in)
    {
        ID3D11DeviceContext1_SwapDeviceContextState(d3d_context, context->d3d_state, &context->prev_state);
        context->state_in = TRUE;
    }
    ID3D11DeviceContext1_UpdateSubresource(d3d_context, (ID3D11Resource *)renderer->cb, 0, NULL, cb, 0, 0);
    ID3D11DeviceContext1_IASetPrimitiveTopology(d3d_context, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ID3D11DeviceContext1_IASetInputLayout(d3d_context, NULL);
    ID3D11DeviceContext1_VSSetShader(d3d_context, renderer->vs, NULL, 0);
    ID3D11DeviceContext1_PSSetShader(d3d_context, renderer->ps, NULL, 0);
    ID3D11DeviceContext1_PSSetConstantBuffers(d3d_context, 0, 1, &renderer->cb);
    /* An input still bound as a render target would be bound as a null view: switch the target first. */
    ID3D11DeviceContext1_OMSetRenderTargets(d3d_context, 1, &target->rtv, NULL);
    ID3D11DeviceContext1_PSSetShaderResources(d3d_context, 0, ARRAY_SIZE(views), views);
    ID3D11DeviceContext1_PSSetSamplers(d3d_context, 0, ARRAY_SIZE(samplers), samplers);
    ID3D11DeviceContext1_RSSetState(d3d_context, NULL);
    ID3D11DeviceContext1_RSSetViewports(d3d_context, 1, &viewport);
    ID3D11DeviceContext1_OMSetBlendState(d3d_context, NULL, NULL, D3D11_DEFAULT_SAMPLE_MASK);
    ID3D11DeviceContext1_Draw(d3d_context, 3, 0);
    ID3D11DeviceContext1_PSSetShaderResources(d3d_context, 0, ARRAY_SIZE(unbind), unbind);
    ID3D11DeviceContext1_OMSetRenderTargets(d3d_context, 0, NULL, NULL);
    ID3D11DeviceContext1_Release(d3d_context);
    /* The draw path caches bound state: make its next draw bind everything again. */
    memset(&context->sh, 0, sizeof(context->sh));
    if (context->cs)
        LeaveCriticalSection(context->cs);
    return S_OK;
}

static HRESULT d2d_effect_render_image(struct d2d_device_context *context, ID2D1Image *image,
        const D2D1_RECT_F *region, struct d2d_bitmap **out, unsigned int depth);

static HRESULT d2d_effect_render_input(struct d2d_device_context *context, struct d2d_effect *effect,
        unsigned int index, const D2D1_RECT_F *region, struct d2d_bitmap **out, unsigned int depth)
{
    ID2D1Image *input = d2d_effect_input_image(effect, index);

    *out = NULL;
    if (!input)
        return S_OK;
    return d2d_effect_render_image(context, input, region, out, depth + 1);
}

static HRESULT d2d_effect_render_flood(struct d2d_device_context *context, struct d2d_effect *effect,
        struct d2d_bitmap *target)
{
    ID3D11DeviceContext1 *d3d_context;
    D2D1_VECTOR_4F color;
    float clear[4];
    HRESULT hr;

    if (FAILED(hr = d2d_effect_get(effect, D2D1_FLOOD_PROP_COLOR, D2D1_PROPERTY_TYPE_VECTOR4, &color,
            sizeof(color))))
        return hr;
    clear[0] = color.x * color.w;
    clear[1] = color.y * color.w;
    clear[2] = color.z * color.w;
    clear[3] = color.w;
    if (context->cs)
        EnterCriticalSection(context->cs);
    ID3D11Device1_GetImmediateContext1(context->d3d_device, &d3d_context);
    ID3D11DeviceContext1_ClearRenderTargetView(d3d_context, target->rtv, clear);
    ID3D11DeviceContext1_Release(d3d_context);
    if (context->cs)
        LeaveCriticalSection(context->cs);
    return S_OK;
}

static HRESULT d2d_effect_render_composite(struct d2d_device_context *context, struct d2d_effect *effect,
        const D2D1_RECT_F *region, struct d2d_bitmap *target, unsigned int depth)
{
    struct d2d_bitmap *destination = NULL, *source = NULL, *result;
    struct d2d_effect_input inputs[2];
    struct d2d_effect_pass_cb cb;
    D2D1_RECT_F source_bounds;
    UINT32 mode;
    unsigned int i;
    HRESULT hr;

    if (FAILED(hr = d2d_effect_get(effect, D2D1_COMPOSITE_PROP_MODE, D2D1_PROPERTY_TYPE_ENUM, &mode, sizeof(mode))))
        return hr;
    if (mode == D2D1_COMPOSITE_MODE_MASK_INVERT)
    {
        /* FIXME: the mask invert composite mode is drawn as source over */
        FIXME("Composite mode %#x is not implemented.\n", mode);
        mode = D2D1_COMPOSITE_MODE_SOURCE_OVER;
    }

    if (FAILED(hr = d2d_effect_render_input(context, effect, 0, region, &destination, depth)))
        return hr;
    for (i = 1; i < effect->input_count && SUCCEEDED(hr); ++i)
    {
        if (FAILED(hr = d2d_effect_render_input(context, effect, i, region, &source, depth)))
            break;
        if (FAILED(hr = d2d_effect_input_bounds(context, effect, i, &source_bounds, depth)))
            break;
        if (i + 1 == effect->input_count)
        {
            ID2D1Bitmap1_AddRef(&target->ID2D1Bitmap1_iface);
            result = target;
        }
        else if (FAILED(hr = d2d_effect_create_intermediate(context, region, &result)))
        {
            break;
        }
        memset(&cb, 0, sizeof(cb));
        cb.op = D2D_EFFECT_OP_COMPOSITE;
        cb.mode = mode;
        cb.rect[0] = source_bounds.left;
        cb.rect[1] = source_bounds.top;
        cb.rect[2] = source_bounds.right;
        cb.rect[3] = source_bounds.bottom;
        d2d_effect_input_init(&inputs[0], destination, region);
        d2d_effect_input_init(&inputs[1], source, region);
        hr = d2d_effect_pass(context, result, region, &cb, inputs, 2);
        if (destination)
            ID2D1Bitmap1_Release(&destination->ID2D1Bitmap1_iface);
        if (source)
            ID2D1Bitmap1_Release(&source->ID2D1Bitmap1_iface);
        destination = result;
        source = NULL;
    }
    if (source)
        ID2D1Bitmap1_Release(&source->ID2D1Bitmap1_iface);
    if (SUCCEEDED(hr) && effect->input_count < 2)
    {
        memset(&cb, 0, sizeof(cb));
        cb.op = D2D_EFFECT_OP_COPY;
        d2d_effect_input_init(&inputs[0], destination, region);
        hr = d2d_effect_pass(context, target, region, &cb, inputs, 1);
    }
    if (destination)
        ID2D1Bitmap1_Release(&destination->ID2D1Bitmap1_iface);
    return hr;
}

static HRESULT d2d_effect_render_affine(struct d2d_device_context *context, struct d2d_effect *effect,
        const D2D1_RECT_F *region, struct d2d_bitmap *target, unsigned int depth)
{
    D2D1_MATRIX_3X2_F matrix, inverse;
    struct d2d_effect_input input;
    struct d2d_effect_pass_cb cb;
    D2D1_RECT_F source, bounds;
    struct d2d_bitmap *bitmap = NULL;
    UINT32 interpolation, border;
    HRESULT hr;

    if (FAILED(hr = d2d_effect_get(effect, D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX,
            D2D1_PROPERTY_TYPE_MATRIX_3X2, &matrix, sizeof(matrix))))
        return hr;
    if (FAILED(hr = d2d_effect_get(effect, D2D1_2DAFFINETRANSFORM_PROP_INTERPOLATION_MODE,
            D2D1_PROPERTY_TYPE_ENUM, &interpolation, sizeof(interpolation))))
        return hr;
    if (FAILED(hr = d2d_effect_get(effect, D2D1_2DAFFINETRANSFORM_PROP_BORDER_MODE,
            D2D1_PROPERTY_TYPE_ENUM, &border, sizeof(border))))
        return hr;
    if (border == D2D1_BORDER_MODE_HARD)
        /* FIXME: the hard border mode samples transparent black outside the input like the soft one */
        FIXME("Hard border mode is not implemented.\n");
    if (interpolation != D2D1_2DAFFINETRANSFORM_INTERPOLATION_MODE_NEAREST_NEIGHBOR
            && interpolation != D2D1_2DAFFINETRANSFORM_INTERPOLATION_MODE_LINEAR)
        /* FIXME: cubic, multi-sample, anisotropic and high quality cubic interpolation are drawn as linear */
        FIXME("Interpolation mode %#x is drawn as linear.\n", interpolation);

    memset(&cb, 0, sizeof(cb));
    cb.op = D2D_EFFECT_OP_COPY;
    if (!d2d_matrix_invert(&inverse, &matrix))
        return d2d_effect_pass(context, target, region, &cb, NULL, 0);

    d2d_effect_rect_transform(&source, &inverse, region);
    source.left -= 1.0f;
    source.top -= 1.0f;
    source.right += 1.0f;
    source.bottom += 1.0f;
    if (FAILED(hr = d2d_effect_input_bounds(context, effect, 0, &bounds, depth)))
        return hr;
    d2d_rect_intersect(&source, &bounds);
    d2d_effect_rect_snap(&source);
    if (!d2d_effect_rect_is_empty(&source)
            && FAILED(hr = d2d_effect_render_input(context, effect, 0, &source, &bitmap, depth)))
        return hr;

    d2d_effect_input_init(&input, bitmap, &source);
    input.transform = inverse;
    input.linear = interpolation != D2D1_2DAFFINETRANSFORM_INTERPOLATION_MODE_NEAREST_NEIGHBOR;
    hr = d2d_effect_pass(context, target, region, &cb, &input, bitmap ? 1 : 0);
    if (bitmap)
        ID2D1Bitmap1_Release(&bitmap->ID2D1Bitmap1_iface);
    return hr;
}

static HRESULT d2d_effect_render_unary(struct d2d_device_context *context, struct d2d_effect *effect,
        const D2D1_RECT_F *region, struct d2d_bitmap *target, struct d2d_effect_pass_cb *cb, unsigned int depth)
{
    struct d2d_effect_input input;
    struct d2d_bitmap *bitmap;
    HRESULT hr;

    if (FAILED(hr = d2d_effect_render_input(context, effect, 0, region, &bitmap, depth)))
        return hr;
    d2d_effect_input_init(&input, bitmap, region);
    hr = d2d_effect_pass(context, target, region, cb, &input, bitmap ? 1 : 0);
    if (bitmap)
        ID2D1Bitmap1_Release(&bitmap->ID2D1Bitmap1_iface);
    return hr;
}

static HRESULT d2d_effect_render_effect(struct d2d_device_context *context, struct d2d_effect *effect,
        const D2D1_RECT_F *region, struct d2d_bitmap *target, unsigned int depth)
{
    D2D1_MATRIX_5X4_F matrix;
    struct d2d_effect_pass_cb cb;
    D2D1_VECTOR_4F crop;
    UINT32 alpha_mode;
    BOOL clamp;
    float opacity;
    HRESULT hr;
    CLSID id;

    if (depth > D2D_EFFECT_MAX_DEPTH)
        return D2DERR_CYCLIC_GRAPH;
    if (FAILED(hr = d2d_effect_get(effect, D2D1_PROPERTY_CLSID, D2D1_PROPERTY_TYPE_CLSID, &id, sizeof(id))))
        return hr;

    memset(&cb, 0, sizeof(cb));
    if (IsEqualGUID(&id, &CLSID_D2D1Flood))
        return d2d_effect_render_flood(context, effect, target);
    if (IsEqualGUID(&id, &CLSID_D2D1Composite))
        return d2d_effect_render_composite(context, effect, region, target, depth);
    if (IsEqualGUID(&id, &CLSID_D2D12DAffineTransform))
        return d2d_effect_render_affine(context, effect, region, target, depth);
    if (IsEqualGUID(&id, &CLSID_D2D1Crop))
    {
        if (FAILED(hr = d2d_effect_get(effect, D2D1_CROP_PROP_RECT, D2D1_PROPERTY_TYPE_VECTOR4, &crop,
                sizeof(crop))))
            return hr;
        /* FIXME: the soft border mode does not blend the edges of a fractional crop rectangle */
        cb.op = D2D_EFFECT_OP_CROP;
        cb.rect[0] = crop.x;
        cb.rect[1] = crop.y;
        cb.rect[2] = crop.z;
        cb.rect[3] = crop.w;
        return d2d_effect_render_unary(context, effect, region, target, &cb, depth);
    }
    if (IsEqualGUID(&id, &CLSID_D2D1Opacity))
    {
        if (FAILED(hr = d2d_effect_get(effect, D2D1_OPACITY_PROP_OPACITY, D2D1_PROPERTY_TYPE_FLOAT, &opacity,
                sizeof(opacity))))
            return hr;
        cb.op = D2D_EFFECT_OP_OPACITY;
        cb.value[0] = opacity;
        return d2d_effect_render_unary(context, effect, region, target, &cb, depth);
    }
    if (IsEqualGUID(&id, &CLSID_D2D1ColorMatrix))
    {
        if (FAILED(hr = d2d_effect_get(effect, D2D1_COLORMATRIX_PROP_COLOR_MATRIX, D2D1_PROPERTY_TYPE_MATRIX_5X4,
                &matrix, sizeof(matrix))))
            return hr;
        if (FAILED(hr = d2d_effect_get(effect, D2D1_COLORMATRIX_PROP_ALPHA_MODE, D2D1_PROPERTY_TYPE_ENUM,
                &alpha_mode, sizeof(alpha_mode))))
            return hr;
        if (FAILED(hr = d2d_effect_get(effect, D2D1_COLORMATRIX_PROP_CLAMP_OUTPUT, D2D1_PROPERTY_TYPE_BOOL,
                &clamp, sizeof(clamp))))
            return hr;
        cb.op = D2D_EFFECT_OP_COLOR_MATRIX;
        if (alpha_mode == D2D1_COLORMATRIX_ALPHA_MODE_PREMULTIPLIED)
            cb.mode |= D2D_EFFECT_MATRIX_PREMULTIPLIED;
        if (clamp)
            cb.mode |= D2D_EFFECT_MATRIX_CLAMP;
        C_ASSERT(sizeof(cb.matrix) == sizeof(matrix));
        memcpy(cb.matrix, &matrix, sizeof(cb.matrix));
        return d2d_effect_render_unary(context, effect, region, target, &cb, depth);
    }
    if (IsEqualGUID(&id, &CLSID_D2D1Grayscale))
    {
        cb.op = D2D_EFFECT_OP_GRAYSCALE;
        return d2d_effect_render_unary(context, effect, region, target, &cb, depth);
    }

    /* TODO: render the other built-in effects and the transform graphs of custom effects */
    FIXME("Rendering effect %s is not implemented.\n", debugstr_guid(&id));
    cb.op = D2D_EFFECT_OP_COPY;
    return d2d_effect_pass(context, target, region, &cb, NULL, 0);
}

static HRESULT d2d_effect_render_bitmap(struct d2d_device_context *context, ID2D1Bitmap *bitmap,
        const D2D1_RECT_F *region, struct d2d_bitmap *target)
{
    struct d2d_bitmap *source = unsafe_impl_from_ID2D1Bitmap(bitmap);
    struct d2d_effect_input input;
    struct d2d_effect_pass_cb cb;
    D2D1_RECT_F rect;
    D2D1_SIZE_F size;

    if (!source->srv)
        return D2DERR_BITMAP_CANNOT_DRAW;
    size = ID2D1Bitmap_GetSize(bitmap);
    d2d_rect_set(&rect, 0.0f, 0.0f, size.width, size.height);
    memset(&cb, 0, sizeof(cb));
    cb.op = D2D_EFFECT_OP_COPY;
    d2d_effect_input_init(&input, source, &rect);
    return d2d_effect_pass(context, target, region, &cb, &input, 1);
}

static HRESULT d2d_effect_render_image(struct d2d_device_context *context, ID2D1Image *image,
        const D2D1_RECT_F *region, struct d2d_bitmap **out, unsigned int depth)
{
    struct d2d_bitmap *target;
    struct d2d_effect *effect;
    ID2D1Bitmap *bitmap;
    HRESULT hr;

    *out = NULL;
    if (d2d_effect_rect_is_empty(region))
        return S_OK;
    if (FAILED(hr = d2d_effect_create_intermediate(context, region, &target)))
        return hr;

    if (SUCCEEDED(ID2D1Image_QueryInterface(image, &IID_ID2D1Bitmap, (void **)&bitmap)))
    {
        hr = d2d_effect_render_bitmap(context, bitmap, region, target);
        ID2D1Bitmap_Release(bitmap);
    }
    else if ((effect = d2d_effect_from_image(image)))
    {
        hr = d2d_effect_render_effect(context, effect, region, target, depth);
    }
    else
    {
        /* TODO: command lists and other images as effect inputs */
        FIXME("Rendering image %p is not implemented.\n", image);
        hr = S_OK;
    }

    if (FAILED(hr))
    {
        ID2D1Bitmap1_Release(&target->ID2D1Bitmap1_iface);
        return hr;
    }
    *out = target;
    return S_OK;
}

HRESULT d2d_effect_image_render(struct d2d_device_context *context, ID2D1Image *image, D2D1_RECT_F *region,
        struct d2d_bitmap **bitmap)
{
    d2d_effect_rect_snap(region);
    if (region->right - region->left > D2D_EFFECT_MAX_EXTENT || region->bottom - region->top > D2D_EFFECT_MAX_EXTENT)
    {
        /* FIXME: regions larger than a texture are cut to its maximum size */
        FIXME("Region %s is cut to the maximum texture size.\n", debug_d2d_rect_f(region));
        region->right = min(region->right, region->left + D2D_EFFECT_MAX_EXTENT);
        region->bottom = min(region->bottom, region->top + D2D_EFFECT_MAX_EXTENT);
    }
    return d2d_effect_render_image(context, image, region, bitmap, 0);
}
