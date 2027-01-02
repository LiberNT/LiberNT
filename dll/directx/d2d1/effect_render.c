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
#define D2D_EFFECT_OP_TILE          6

#define D2D_EFFECT_MATRIX_PREMULTIPLIED     0x1
#define D2D_EFFECT_MATRIX_CLAMP             0x2

#define D2D_EFFECT_MAX_DEPTH        64
#define D2D_EFFECT_MAX_EXTENT       16384.0f

struct d2d_effect_pass_cb
{
    float origin[2];
    UINT op;
    UINT mode;
    float input[2][4][4];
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

/* Maps a point (x, y) to (dot(x, p), dot(y, p)) / dot(w, p), where p is (x, y, 1). */
struct d2d_effect_projection
{
    float x[3];
    float y[3];
    float w[3];
};

struct d2d_effect_input
{
    struct d2d_bitmap *bitmap;
    D2D1_RECT_F rect;
    struct d2d_effect_projection projection;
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
    "    float4 in0_x, in0_y, in0_w, in0_rect;\n"
    "    float4 in1_x, in1_y, in1_w, in1_rect;\n"
    "    float4 value;\n"
    "    float4 rect;\n"
    "    float4 matrix_rows[5];\n"
    "};\n"
    "Texture2D t0 : register(t0);\n"
    "Texture2D t1 : register(t1);\n"
    "SamplerState s0 : register(s0);\n"
    "SamplerState s1 : register(s1);\n"
    "\n"
    "float4 sample_input(Texture2D t, SamplerState s, float4 x, float4 y, float4 w, float4 r, float2 p)\n"
    "{\n"
    "    float3 h = float3(p, 1.0f);\n"
    "    float d = dot(w.xyz, h);\n"
    "    float2 q;\n"
    "\n"
    "    if (!(d > 0.0f))\n"
    "        return float4(0.0f, 0.0f, 0.0f, 0.0f);\n"
    "    q = float2(dot(x.xyz, h), dot(y.xyz, h)) / d;\n"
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
    "        case 12: return float4(s.rgb * (1.0f - d.rgb) + d.rgb * (1.0f - s.a), d.a);\n"
    "        default: return s + d * (1.0f - s.a);\n"
    "    }\n"
    "}\n"
    "\n"
    "float4 main(float4 position : SV_POSITION) : SV_TARGET\n"
    "{\n"
    "    float2 p = origin + position.xy;\n"
    "    if (op == 6)\n"
    "        p = rect.xy + frac((p - rect.xy) / rect.zw) * rect.zw;\n"
    "    float4 c = sample_input(t0, s0, in0_x, in0_y, in0_w, in0_rect, p);\n"
    "    float4 r;\n"
    "\n"
    "    switch (op)\n"
    "    {\n"
    "        case 1:\n"
    "            return c * value.x;\n"
    "        case 2:\n"
    "            return inside(p, rect) ? c : float4(0.0f, 0.0f, 0.0f, 0.0f);\n"
    "        case 3:\n"
    "            return composite(c, sample_input(t1, s1, in1_x, in1_y, in1_w, in1_rect, p), p);\n"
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

static const struct d2d_effect_projection d2d_effect_identity =
        {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};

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

/* Bounds the projection of the part of src that is in front of the viewer. */
static BOOL d2d_effect_rect_project(D2D1_RECT_F *dst, const struct d2d_effect_projection *projection,
        const D2D1_RECT_F *src)
{
    static const float near_w = 1.0e-4f;
    const float corners[4][2] =
    {
        {src->left, src->top}, {src->right, src->top}, {src->right, src->bottom}, {src->left, src->bottom},
    };
    float points[4][3], x, y, w, t;
    unsigned int i, j;
    D2D1_POINT_2F point;
    BOOL found = FALSE;

    for (i = 0; i < ARRAY_SIZE(points); ++i)
    {
        x = corners[i][0];
        y = corners[i][1];
        points[i][0] = projection->x[0] * x + projection->x[1] * y + projection->x[2];
        points[i][1] = projection->y[0] * x + projection->y[1] * y + projection->y[2];
        points[i][2] = projection->w[0] * x + projection->w[1] * y + projection->w[2];
    }
    for (i = 0; i < ARRAY_SIZE(points); ++i)
    {
        j = (i + 1) % ARRAY_SIZE(points);
        if (points[i][2] >= near_w)
        {
            d2d_point_set(&point, points[i][0] / points[i][2], points[i][1] / points[i][2]);
            if (!found)
                d2d_rect_set(dst, point.x, point.y, point.x, point.y);
            else
                d2d_rect_expand(dst, &point);
            found = TRUE;
        }
        if ((points[i][2] >= near_w) != (points[j][2] >= near_w))
        {
            t = (near_w - points[i][2]) / (points[j][2] - points[i][2]);
            x = points[i][0] + t * (points[j][0] - points[i][0]);
            y = points[i][1] + t * (points[j][1] - points[i][1]);
            w = near_w;
            d2d_point_set(&point, x / w, y / w);
            if (!found)
                d2d_rect_set(dst, point.x, point.y, point.x, point.y);
            else
                d2d_rect_expand(dst, &point);
            found = TRUE;
        }
    }
    if (!found)
        d2d_rect_set(dst, 0.0f, 0.0f, 0.0f, 0.0f);
    return found;
}

static BOOL d2d_effect_projection_invert(struct d2d_effect_projection *out, const struct d2d_effect_projection *m)
{
    const double a = m->x[0], b = m->x[1], c = m->x[2], d = m->y[0], e = m->y[1], f = m->y[2];
    const double g = m->w[0], h = m->w[1], i = m->w[2];
    const double det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);

    if (det == 0.0 || !isfinite(det) || !isfinite(1.0 / det))
        return FALSE;
    out->x[0] = (float)((e * i - f * h) / det);
    out->x[1] = (float)((c * h - b * i) / det);
    out->x[2] = (float)((b * f - c * e) / det);
    out->y[0] = (float)((f * g - d * i) / det);
    out->y[1] = (float)((a * i - c * g) / det);
    out->y[2] = (float)((c * d - a * f) / det);
    out->w[0] = (float)((d * h - e * g) / det);
    out->w[1] = (float)((b * g - a * h) / det);
    out->w[2] = (float)((a * e - b * d) / det);
    return TRUE;
}

static void d2d_effect_rect_snap(D2D1_RECT_F *rect)
{
    rect->left = floorf(rect->left);
    rect->top = floorf(rect->top);
    rect->right = ceilf(rect->right);
    rect->bottom = ceilf(rect->bottom);
}

static void d2d_effect_rect_cut(D2D1_RECT_F *region)
{
    if (region->right - region->left > D2D_EFFECT_MAX_EXTENT || region->bottom - region->top > D2D_EFFECT_MAX_EXTENT)
    {
        /* FIXME: regions larger than a texture are cut to its maximum size */
        FIXME("Region %s is cut to the maximum texture size.\n", debug_d2d_rect_f(region));
        region->right = min(region->right, region->left + D2D_EFFECT_MAX_EXTENT);
        region->bottom = min(region->bottom, region->top + D2D_EFFECT_MAX_EXTENT);
    }
}

static HRESULT d2d_effect_get(struct d2d_effect *effect, UINT32 index, D2D1_PROPERTY_TYPE type, void *value,
        UINT32 size)
{
    return ID2D1Effect_GetValue(&effect->ID2D1Effect_iface, index, type, value, size);
}

static BOOL d2d_effect_is_transform(const CLSID *id)
{
    return IsEqualGUID(id, &CLSID_D2D12DAffineTransform) || IsEqualGUID(id, &CLSID_D2D13DTransform);
}

static HRESULT d2d_effect_get_projection(struct d2d_effect *effect, const CLSID *id,
        struct d2d_effect_projection *projection)
{
    D2D1_MATRIX_3X2_F affine;
    D2D1_MATRIX_4X4_F matrix;
    HRESULT hr;

    if (IsEqualGUID(id, &CLSID_D2D12DAffineTransform))
    {
        if (FAILED(hr = d2d_effect_get(effect, D2D1_2DAFFINETRANSFORM_PROP_TRANSFORM_MATRIX,
                D2D1_PROPERTY_TYPE_MATRIX_3X2, &affine, sizeof(affine))))
            return hr;
        *projection = (struct d2d_effect_projection){{affine._11, affine._21, affine._31},
                {affine._12, affine._22, affine._32}, {0.0f, 0.0f, 1.0f}};
        return S_OK;
    }

    if (FAILED(hr = d2d_effect_get(effect, D2D1_3DTRANSFORM_PROP_TRANSFORM_MATRIX,
            D2D1_PROPERTY_TYPE_MATRIX_4X4, &matrix, sizeof(matrix))))
        return hr;
    *projection = (struct d2d_effect_projection){{matrix._11, matrix._21, matrix._41},
            {matrix._12, matrix._22, matrix._42}, {matrix._14, matrix._24, matrix._44}};
    return S_OK;
}

static void d2d_effect_vector_to_rect(D2D1_RECT_F *rect, const D2D1_VECTOR_4F *value)
{
    d2d_rect_set(rect, min(value->x, value->z), min(value->y, value->w), max(value->x, value->z), max(value->y, value->w));
}

/* The translation that moves the input rectangle of an atlas effect to the origin. An unbounded side does not move. */
static HRESULT d2d_effect_get_atlas(struct d2d_effect *effect, D2D1_RECT_F *rect, D2D1_POINT_2F *offset)
{
    D2D1_VECTOR_4F value;
    D2D1_RECT_F padding;
    HRESULT hr;

    if (FAILED(hr = d2d_effect_get(effect, D2D1_ATLAS_PROP_INPUT_PADDING_RECT, D2D1_PROPERTY_TYPE_VECTOR4, &value,
            sizeof(value))))
        return hr;
    d2d_effect_vector_to_rect(&padding, &value);
    if (FAILED(hr = d2d_effect_get(effect, D2D1_ATLAS_PROP_INPUT_RECT, D2D1_PROPERTY_TYPE_VECTOR4, &value,
            sizeof(value))))
        return hr;
    d2d_effect_vector_to_rect(rect, &value);
    /* TODO: content of a generated input between the input rectangle and the padding rectangle is refused too */
    if (!d2d_effect_rect_is_empty(rect) && (rect->left < padding.left || rect->top < padding.top
            || rect->right > padding.right || rect->bottom > padding.bottom))
        return E_INVALIDARG;
    d2d_point_set(offset, rect->left <= -(float)INT_MAX ? 0.0f : -rect->left,
            rect->top <= -(float)INT_MAX ? 0.0f : -rect->top);
    return S_OK;
}

static void d2d_effect_rect_offset(D2D1_RECT_F *rect, float x, float y)
{
    rect->left += x;
    rect->top += y;
    rect->right += x;
    rect->bottom += y;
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

/* The blend transform that makes the whole graph of a custom effect. Input i of the effect is input i of the transform. */
static ID2D1BlendTransform *d2d_effect_get_blend_transform(struct d2d_effect *effect)
{
    struct d2d_transform_node *node = effect->graph->output;
    ID2D1BlendTransform *blend;
    unsigned int i;

    if (!node || node->input_count != effect->graph->input_count || effect->input_count != effect->graph->input_count)
        return NULL;
    for (i = 0; i < effect->graph->input_count; ++i)
    {
        if (effect->graph->inputs[i].node != node || effect->graph->inputs[i].index != i)
            return NULL;
    }
    if (FAILED(ID2D1TransformNode_QueryInterface(node->object, &IID_ID2D1BlendTransform, (void **)&blend)))
        return NULL;
    return blend;
}

static HRESULT d2d_effect_union_input_bounds(struct d2d_device_context *context, struct d2d_effect *effect,
        D2D1_RECT_F *bounds, unsigned int depth)
{
    D2D1_RECT_F input;
    unsigned int i;
    HRESULT hr;

    d2d_rect_set(bounds, 0.0f, 0.0f, 0.0f, 0.0f);
    for (i = 0; i < effect->input_count; ++i)
    {
        if (FAILED(hr = d2d_effect_input_bounds(context, effect, i, &input, depth)))
            return hr;
        d2d_effect_rect_union(bounds, &input);
    }
    return S_OK;
}

static HRESULT d2d_effect_bounds(struct d2d_device_context *context, struct d2d_effect *effect,
        D2D1_RECT_F *bounds, unsigned int depth)
{
    struct d2d_effect_projection projection;
    D2D1_POINT_2F offset;
    D2D1_VECTOR_4F crop;
    ID2D1BlendTransform *blend;
    D2D1_RECT_F input;
    HRESULT hr;
    CLSID id;

    if (depth > D2D_EFFECT_MAX_DEPTH)
        return D2DERR_CYCLIC_GRAPH;
    if (FAILED(hr = d2d_effect_get(effect, D2D1_PROPERTY_CLSID, D2D1_PROPERTY_TYPE_CLSID, &id, sizeof(id))))
        return hr;

    if (IsEqualGUID(&id, &CLSID_D2D1Flood) || IsEqualGUID(&id, &CLSID_D2D1Tile))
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
    if (IsEqualGUID(&id, &CLSID_D2D1Atlas))
    {
        if (FAILED(hr = d2d_effect_get_atlas(effect, bounds, &offset)))
            return hr;
        if (d2d_effect_rect_is_empty(bounds))
            d2d_rect_set(bounds, 0.0f, 0.0f, 0.0f, 0.0f);
        else
            d2d_effect_rect_offset(bounds, offset.x, offset.y);
        return S_OK;
    }
    if (IsEqualGUID(&id, &CLSID_D2D1Composite))
        return d2d_effect_union_input_bounds(context, effect, bounds, depth);
    if (d2d_effect_is_transform(&id))
    {
        if (FAILED(hr = d2d_effect_input_bounds(context, effect, 0, &input, depth)))
            return hr;
        if (FAILED(hr = d2d_effect_get_projection(effect, &id, &projection)))
            return hr;
        if (d2d_effect_rect_is_infinite(&input) || d2d_effect_rect_is_empty(&input))
        {
            *bounds = input;
            return S_OK;
        }
        /* The output covers the pixels whose centers fall in the transformed sampling footprint of the input. */
        /* TODO: INFO_NEEDED: the footprint for the nearest neighbor and other interpolation modes and the hard border */
        d2d_rect_set(&input, input.left - 0.5f, input.top - 0.5f, input.right + 0.5f, input.bottom + 0.5f);
        if (!d2d_effect_rect_project(bounds, &projection, &input))
            return S_OK;
        d2d_rect_set(bounds, floorf(bounds->left + 0.5f), floorf(bounds->top + 0.5f),
                ceilf(bounds->right - 0.5f), ceilf(bounds->bottom - 0.5f));
        return S_OK;
    }
    if (IsEqualGUID(&id, &CLSID_D2D1Opacity) || IsEqualGUID(&id, &CLSID_D2D1ColorMatrix)
            || IsEqualGUID(&id, &CLSID_D2D1Grayscale))
    {
        return d2d_effect_input_bounds(context, effect, 0, bounds, depth);
    }

    if ((blend = d2d_effect_get_blend_transform(effect)))
    {
        ID2D1BlendTransform_Release(blend);
        return d2d_effect_union_input_bounds(context, effect, bounds, depth);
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
    input->projection = d2d_effect_identity;
    input->linear = FALSE;
}

static void d2d_effect_cb_set_input(struct d2d_effect_pass_cb *cb, unsigned int index,
        const struct d2d_effect_input *input)
{
    float *rect = cb->input[index][3];

    memcpy(cb->input[index][0], input->projection.x, sizeof(input->projection.x));
    memcpy(cb->input[index][1], input->projection.y, sizeof(input->projection.y));
    memcpy(cb->input[index][2], input->projection.w, sizeof(input->projection.w));
    rect[0] = input->rect.left;
    rect[1] = input->rect.top;
    rect[2] = max(input->rect.right - input->rect.left, 1.0f);
    rect[3] = max(input->rect.bottom - input->rect.top, 1.0f);
}

/* Draws one full-target pass of the effect pixel shader into target, which covers region in image space. */
static HRESULT d2d_effect_pass_blend(struct d2d_device_context *context, struct d2d_bitmap *target,
        const D2D1_RECT_F *region, struct d2d_effect_pass_cb *cb, const struct d2d_effect_input *inputs,
        unsigned int input_count, ID3D11BlendState *blend_state, const float *blend_factor)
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
    d2d_device_context_state_in(context, d3d_context);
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
    ID3D11DeviceContext1_OMSetBlendState(d3d_context, blend_state, blend_factor, D3D11_DEFAULT_SAMPLE_MASK);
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

static HRESULT d2d_effect_pass(struct d2d_device_context *context, struct d2d_bitmap *target,
        const D2D1_RECT_F *region, struct d2d_effect_pass_cb *cb, const struct d2d_effect_input *inputs,
        unsigned int input_count)
{
    return d2d_effect_pass_blend(context, target, region, cb, inputs, input_count, NULL, NULL);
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

static HRESULT d2d_effect_render_transform(struct d2d_device_context *context, struct d2d_effect *effect,
        const CLSID *id, const D2D1_RECT_F *region, struct d2d_bitmap *target, unsigned int depth)
{
    struct d2d_effect_projection projection, inverse;
    struct d2d_effect_input input;
    struct d2d_effect_pass_cb cb;
    D2D1_RECT_F source, bounds;
    struct d2d_bitmap *bitmap = NULL;
    UINT32 interpolation, border;
    HRESULT hr;

    C_ASSERT(D2D1_2DAFFINETRANSFORM_PROP_INTERPOLATION_MODE == (int)D2D1_3DTRANSFORM_PROP_INTERPOLATION_MODE);
    C_ASSERT(D2D1_2DAFFINETRANSFORM_PROP_BORDER_MODE == (int)D2D1_3DTRANSFORM_PROP_BORDER_MODE);
    C_ASSERT(D2D1_2DAFFINETRANSFORM_INTERPOLATION_MODE_LINEAR == (int)D2D1_3DTRANSFORM_INTERPOLATION_MODE_LINEAR);

    if (FAILED(hr = d2d_effect_get_projection(effect, id, &projection)))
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
    if (!d2d_effect_projection_invert(&inverse, &projection)
            || !d2d_effect_rect_project(&source, &inverse, region))
        return d2d_effect_pass(context, target, region, &cb, NULL, 0);

    source.left -= 1.0f;
    source.top -= 1.0f;
    source.right += 1.0f;
    source.bottom += 1.0f;
    if (FAILED(hr = d2d_effect_input_bounds(context, effect, 0, &bounds, depth)))
        return hr;
    d2d_rect_intersect(&source, &bounds);
    d2d_effect_rect_snap(&source);
    d2d_effect_rect_cut(&source);
    if (!d2d_effect_rect_is_empty(&source)
            && FAILED(hr = d2d_effect_render_input(context, effect, 0, &source, &bitmap, depth)))
        return hr;

    d2d_effect_input_init(&input, bitmap, &source);
    input.projection = inverse;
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

static HRESULT d2d_effect_render_atlas(struct d2d_device_context *context, struct d2d_effect *effect,
        const D2D1_RECT_F *region, struct d2d_bitmap *target, unsigned int depth)
{
    D2D1_RECT_F source = *region, rect;
    struct d2d_bitmap *bitmap = NULL;
    struct d2d_effect_input input;
    struct d2d_effect_pass_cb cb;
    D2D1_POINT_2F offset;
    HRESULT hr;

    if (FAILED(hr = d2d_effect_get_atlas(effect, &rect, &offset)))
        return hr;
    d2d_effect_rect_offset(&source, -offset.x, -offset.y);
    d2d_rect_intersect(&source, &rect);
    d2d_effect_rect_snap(&source);
    if (!d2d_effect_rect_is_empty(&source)
            && FAILED(hr = d2d_effect_render_input(context, effect, 0, &source, &bitmap, depth)))
        return hr;

    memset(&cb, 0, sizeof(cb));
    cb.op = D2D_EFFECT_OP_CROP;
    d2d_effect_rect_offset(&rect, offset.x, offset.y);
    memcpy(cb.rect, &rect, sizeof(cb.rect));
    d2d_effect_rect_offset(&source, offset.x, offset.y);
    d2d_effect_input_init(&input, bitmap, &source);
    hr = d2d_effect_pass(context, target, region, &cb, &input, bitmap ? 1 : 0);
    if (bitmap)
        ID2D1Bitmap1_Release(&bitmap->ID2D1Bitmap1_iface);
    return hr;
}

static HRESULT d2d_effect_render_tile(struct d2d_device_context *context, struct d2d_effect *effect,
        const D2D1_RECT_F *region, struct d2d_bitmap *target, unsigned int depth)
{
    struct d2d_bitmap *bitmap = NULL;
    struct d2d_effect_input input;
    struct d2d_effect_pass_cb cb;
    D2D1_VECTOR_4F value;
    D2D1_RECT_F source;
    HRESULT hr;

    if (FAILED(hr = d2d_effect_get(effect, D2D1_TILE_PROP_RECT, D2D1_PROPERTY_TYPE_VECTOR4, &value, sizeof(value))))
        return hr;
    memset(&cb, 0, sizeof(cb));
    d2d_rect_set(&source, value.x, value.y, value.z, value.w);
    if (d2d_effect_rect_is_empty(&source))
        /* TODO: INFO_NEEDED: the outcome of an empty tile rectangle; it draws nothing for now */
        return d2d_effect_pass(context, target, region, &cb, NULL, 0);

    cb.op = D2D_EFFECT_OP_TILE;
    cb.rect[0] = value.x;
    cb.rect[1] = value.y;
    cb.rect[2] = value.z - value.x;
    cb.rect[3] = value.w - value.y;
    d2d_effect_rect_snap(&source);
    d2d_effect_rect_cut(&source);
    if (FAILED(hr = d2d_effect_render_input(context, effect, 0, &source, &bitmap, depth)))
        return hr;
    d2d_effect_input_init(&input, bitmap, &source);
    hr = d2d_effect_pass(context, target, region, &cb, &input, bitmap ? 1 : 0);
    if (bitmap)
        ID2D1Bitmap1_Release(&bitmap->ID2D1Bitmap1_iface);
    return hr;
}

/* Copies the first input to the target and draws each next one over it with the blend description. */
static HRESULT d2d_effect_render_blend(struct d2d_device_context *context, struct d2d_effect *effect,
        ID2D1BlendTransform *blend, const D2D1_RECT_F *region, struct d2d_bitmap *target, unsigned int depth)
{
    ID3D11BlendState *blend_state;
    D2D1_BLEND_DESCRIPTION desc;
    struct d2d_effect_input input;
    struct d2d_effect_pass_cb cb;
    D3D11_BLEND_DESC blend_desc;
    struct d2d_bitmap *bitmap;
    unsigned int i;
    HRESULT hr;

    C_ASSERT(D2D1_BLEND_ZERO == (int)D3D11_BLEND_ZERO);
    C_ASSERT(D2D1_BLEND_SRC_ALPHA_SAT == (int)D3D11_BLEND_SRC_ALPHA_SAT);
    C_ASSERT(D2D1_BLEND_BLEND_FACTOR == (int)D3D11_BLEND_BLEND_FACTOR);
    C_ASSERT(D2D1_BLEND_INV_BLEND_FACTOR == (int)D3D11_BLEND_INV_BLEND_FACTOR);
    C_ASSERT(D2D1_BLEND_OPERATION_ADD == (int)D3D11_BLEND_OP_ADD);
    C_ASSERT(D2D1_BLEND_OPERATION_MAX == (int)D3D11_BLEND_OP_MAX);

    ID2D1BlendTransform_GetDescription(blend, &desc);
    memset(&blend_desc, 0, sizeof(blend_desc));
    blend_desc.RenderTarget[0].BlendEnable = TRUE;
    blend_desc.RenderTarget[0].SrcBlend = (D3D11_BLEND)desc.sourceBlend;
    blend_desc.RenderTarget[0].DestBlend = (D3D11_BLEND)desc.destinationBlend;
    blend_desc.RenderTarget[0].BlendOp = (D3D11_BLEND_OP)desc.blendOperation;
    blend_desc.RenderTarget[0].SrcBlendAlpha = (D3D11_BLEND)desc.sourceBlendAlpha;
    blend_desc.RenderTarget[0].DestBlendAlpha = (D3D11_BLEND)desc.destinationBlendAlpha;
    blend_desc.RenderTarget[0].BlendOpAlpha = (D3D11_BLEND_OP)desc.blendOperationAlpha;
    blend_desc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (FAILED(hr = ID3D11Device1_CreateBlendState(context->d3d_device, &blend_desc, &blend_state)))
    {
        WARN("Failed to create the blend state of a blend transform, hr %#lx.\n", hr);
        return hr;
    }

    for (i = 0; i < effect->input_count && SUCCEEDED(hr); ++i)
    {
        if (FAILED(hr = d2d_effect_render_input(context, effect, i, region, &bitmap, depth)))
            break;
        memset(&cb, 0, sizeof(cb));
        cb.op = D2D_EFFECT_OP_COPY;
        d2d_effect_input_init(&input, bitmap, region);
        hr = d2d_effect_pass_blend(context, target, region, &cb, &input, bitmap ? 1 : 0,
                i ? blend_state : NULL, desc.blendFactor);
        if (bitmap)
            ID2D1Bitmap1_Release(&bitmap->ID2D1Bitmap1_iface);
    }
    ID3D11BlendState_Release(blend_state);
    return hr;
}

static HRESULT d2d_effect_render_effect(struct d2d_device_context *context, struct d2d_effect *effect,
        const D2D1_RECT_F *region, struct d2d_bitmap *target, unsigned int depth)
{
    D2D1_MATRIX_5X4_F matrix;
    struct d2d_effect_pass_cb cb;
    ID2D1BlendTransform *blend;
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
    if (IsEqualGUID(&id, &CLSID_D2D1Atlas))
        return d2d_effect_render_atlas(context, effect, region, target, depth);
    if (IsEqualGUID(&id, &CLSID_D2D1Tile))
        return d2d_effect_render_tile(context, effect, region, target, depth);
    if (d2d_effect_is_transform(&id))
        return d2d_effect_render_transform(context, effect, &id, region, target, depth);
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

    if ((blend = d2d_effect_get_blend_transform(effect)))
    {
        hr = d2d_effect_render_blend(context, effect, blend, region, target, depth);
        ID2D1BlendTransform_Release(blend);
        return hr;
    }

    /* TODO: render the other built-in effects and the other transform graphs of custom effects */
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
    d2d_effect_rect_cut(region);
    return d2d_effect_render_image(context, image, region, bitmap, 0);
}
