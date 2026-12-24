/*
 * Copyright 2018 Nikolay Sivov for CodeWeavers
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA 02110-1301, USA
 */


#include "effect_private.h"

WINE_DEFAULT_DEBUG_CHANNEL(d2d);

#define AFFINETRANSFORM_INTERPOLATION_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Nearest neighbor' index='0'/>" \
    L"<Field name='Linear' index='1'/>" \
    L"<Field name='Cubic' index='2'/>" \
    L"<Field name='Multi sample linear' index='3'/>" \
    L"<Field name='Anisotropic' index='4'/>" \
    L"<Field name='High quality cubic' index='5'/>" \
    L"</Fields>"

#define BORDER_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Soft' index='0'/>" \
    L"<Field name='Hard' index='1'/>" \
    L"</Fields>"

#define PERSPECTIVETRANSFORM_INTERPOLATION_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Nearest neighbor' index='0'/>" \
    L"<Field name='Linear' index='1'/>" \
    L"<Field name='Cubic' index='2'/>" \
    L"<Field name='Multi sample linear' index='3'/>" \
    L"<Field name='Anisotropic' index='4'/>" \
    L"</Fields>"

#define COMPOSITE_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Source over' index='0'/>" \
    L"<Field name='Destination over' index='1'/>" \
    L"<Field name='Source in' index='2'/>" \
    L"<Field name='Destination in' index='3'/>" \
    L"<Field name='Source out' index='4'/>" \
    L"<Field name='Destination out' index='5'/>" \
    L"<Field name='Source atop' index='6'/>" \
    L"<Field name='Destination atop' index='7'/>" \
    L"<Field name='Xor' index='8'/>" \
    L"<Field name='Plus' index='9'/>" \
    L"<Field name='Source copy' index='10'/>" \
    L"<Field name='Bounded source copy' index='11'/>" \
    L"<Field name='Mask invert' index='12'/>" \
    L"</Fields>"

#define SHADOW_OPTIMIZATION_FIELDS \
    L"<Fields>" \
    L"<Field name='Speed' index='0'/>" \
    L"<Field name='Balanced' index='1'/>" \
    L"<Field name='Quality' index='2'/>" \
    L"</Fields>"

#define COLORMATRIX_ALPHA_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Premultiplied' index='1'/>" \
    L"<Field name='Straight' index='2'/>" \
    L"</Fields>"

#define GAUSSIANBLUR_OPTIMIZATION_FIELDS \
    L"<Fields>" \
    L"<Field name='Speed' index='0'/>" \
    L"<Field name='Balanced' index='1'/>" \
    L"<Field name='Quality' index='2'/>" \
    L"</Fields>"

#define POINTSPECULAR_SCALE_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Nearest neighbor' index='0'/>" \
    L"<Field name='Linear' index='1'/>" \
    L"<Field name='Cubic' index='2'/>" \
    L"<Field name='Multi sample linear' index='3'/>" \
    L"<Field name='Anisotropic' index='4'/>" \
    L"<Field name='High quality cubic' index='5'/>" \
    L"</Fields>"

#define BLEND_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Multiply' index='0'/>" \
    L"<Field name='Screen' index='1'/>" \
    L"<Field name='Darken' index='2'/>" \
    L"<Field name='Lighten' index='3'/>" \
    L"<Field name='Dissolve' index='4'/>" \
    L"<Field name='Color burn' index='5'/>" \
    L"<Field name='Linear burn' index='6'/>" \
    L"<Field name='Darker color' index='7'/>" \
    L"<Field name='Lighter color' index='8'/>" \
    L"<Field name='Color dodge' index='9'/>" \
    L"<Field name='Linear dodge' index='10'/>" \
    L"<Field name='Overlay' index='11'/>" \
    L"<Field name='Soft light' index='12'/>" \
    L"<Field name='Hard light' index='13'/>" \
    L"<Field name='Vivid light' index='14'/>" \
    L"<Field name='Linear light' index='15'/>" \
    L"<Field name='Pin light' index='16'/>" \
    L"<Field name='Hard mix' index='17'/>" \
    L"<Field name='Difference' index='18'/>" \
    L"<Field name='Exclusion' index='19'/>" \
    L"<Field name='Hue' index='20'/>" \
    L"<Field name='Saturation' index='21'/>" \
    L"<Field name='Color' index='22'/>" \
    L"<Field name='Luminosity' index='23'/>" \
    L"<Field name='Subtract' index='24'/>" \
    L"<Field name='Division' index='25'/>" \
    L"</Fields>"

#define DIRECTIONALBLUR_OPTIMIZATION_FIELDS \
    L"<Fields>" \
    L"<Field name='Speed' index='0'/>" \
    L"<Field name='Balanced' index='1'/>" \
    L"<Field name='Quality' index='2'/>" \
    L"</Fields>"

#define CHANNEL_SELECTOR_FIELDS \
    L"<Fields>" \
    L"<Field name='R' index='0'/>" \
    L"<Field name='G' index='1'/>" \
    L"<Field name='B' index='2'/>" \
    L"<Field name='A' index='3'/>" \
    L"</Fields>"

#define COLORMANAGEMENT_RENDERING_INTENT_FIELDS \
    L"<Fields>" \
    L"<Field name='Perceptual' index='0'/>" \
    L"<Field name='Relative colorimetric' index='1'/>" \
    L"<Field name='Saturation' index='2'/>" \
    L"<Field name='Absolute colorimetric' index='3'/>" \
    L"</Fields>"

#define COLORMANAGEMENT_ALPHA_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Premultiplied' index='1'/>" \
    L"<Field name='Straight' index='2'/>" \
    L"</Fields>"

#define COLORMANAGEMENT_QUALITY_FIELDS \
    L"<Fields>" \
    L"<Field name='Proof' index='0'/>" \
    L"<Field name='Normal' index='1'/>" \
    L"<Field name='Best' index='2'/>" \
    L"</Fields>"

#define CONVOLVEMATRIX_SCALE_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Nearest neighbor' index='0'/>" \
    L"<Field name='Linear' index='1'/>" \
    L"<Field name='Cubic' index='2'/>" \
    L"<Field name='Multi sample linear' index='3'/>" \
    L"<Field name='Anisotropic' index='4'/>" \
    L"<Field name='High quality cubic' index='5'/>" \
    L"</Fields>"

#define SCALE_INTERPOLATION_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Nearest neighbor' index='0'/>" \
    L"<Field name='Linear' index='1'/>" \
    L"<Field name='Cubic' index='2'/>" \
    L"<Field name='Multi sample linear' index='3'/>" \
    L"<Field name='Anisotropic' index='4'/>" \
    L"<Field name='High quality cubic' index='5'/>" \
    L"</Fields>"

#define BITMAPSOURCE_INTERPOLATION_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Nearest neighbor' index='0'/>" \
    L"<Field name='Linear' index='1'/>" \
    L"<Field name='Cubic' index='2'/>" \
    L"<Field name='Fant' index='6'/>" \
    L"<Field name='Mipmap linear' index='7'/>" \
    L"</Fields>"

#define BITMAPSOURCE_ALPHA_MODE_FIELDS \
    L"<Fields>" \
    L"<Field name='Premultiplied' index='1'/>" \
    L"<Field name='Straight' index='2'/>" \
    L"</Fields>"

#define BITMAPSOURCE_ORIENTATION_FIELDS \
    L"<Fields>" \
    L"<Field name='Default' index='1'/>" \
    L"<Field name='Flip horizontal' index='2'/>" \
    L"<Field name='Rotate clockwise180' index='3'/>" \
    L"<Field name='Rotate clockwise180 flip horizontal' index='4'/>" \
    L"<Field name='Rotate clockwise270 flip horizontal' index='5'/>" \
    L"<Field name='Rotate clockwise90' index='6'/>" \
    L"<Field name='Rotate clockwise90 flip horizontal' index='7'/>" \
    L"<Field name='Rotate clockwise270' index='8'/>" \
    L"</Fields>"

static inline struct d2d_effect_impl *impl_from_ID2D1EffectImpl(ID2D1EffectImpl *iface)
{
    return CONTAINING_RECORD(iface, struct d2d_effect_impl, ID2D1EffectImpl_iface);
}

static HRESULT STDMETHODCALLTYPE d2d_effect_impl_QueryInterface(ID2D1EffectImpl *iface,
        REFIID iid, void **out)
{
    TRACE("iface %p, iid %s, out %p.\n", iface, debugstr_guid(iid), out);

    if (IsEqualGUID(iid, &IID_ID2D1EffectImpl)
            || IsEqualGUID(iid, &IID_IUnknown))
    {
        ID2D1EffectImpl_AddRef(iface);
        *out = iface;
        return S_OK;
    }

    *out = NULL;
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE d2d_effect_impl_AddRef(ID2D1EffectImpl *iface)
{
    struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl(iface);
    return InterlockedIncrement(&effect->refcount);
}

static ULONG STDMETHODCALLTYPE d2d_effect_impl_Release(ID2D1EffectImpl *iface)
{
    struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl(iface);
    LONG refcount = InterlockedDecrement(&effect->refcount);

    if (!refcount)
    {
        if (effect->destroy)
            effect->destroy(effect);
        free(effect);
    }

    return refcount;
}

static HRESULT STDMETHODCALLTYPE d2d_effect_impl_Initialize(ID2D1EffectImpl *iface,
        ID2D1EffectContext *context, ID2D1TransformGraph *graph)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_effect_impl_PrepareForRender(ID2D1EffectImpl *iface, D2D1_CHANGE_TYPE type)
{
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE d2d_effect_impl_SetGraph(ID2D1EffectImpl *iface, ID2D1TransformGraph *graph)
{
    return S_OK;
}

static const ID2D1EffectImplVtbl d2d_effect_impl_vtbl =
{
    d2d_effect_impl_QueryInterface,
    d2d_effect_impl_AddRef,
    d2d_effect_impl_Release,
    d2d_effect_impl_Initialize,
    d2d_effect_impl_PrepareForRender,
    d2d_effect_impl_SetGraph,
};

static HRESULT d2d_effect_create_impl(IUnknown **effect_impl, const void *props,
        size_t props_size)
{
    struct d2d_effect_impl *object;

    if (!(object = calloc(1, sizeof(*object) + props_size)))
        return E_OUTOFMEMORY;

    object->ID2D1EffectImpl_iface.lpVtbl = &d2d_effect_impl_vtbl;
    object->refcount = 1;
    if (props_size) memcpy(object + 1, props, props_size);

    *effect_impl = (IUnknown *)&object->ID2D1EffectImpl_iface;

    return S_OK;
}

static UINT32 effect_property_type_size(D2D1_PROPERTY_TYPE prop_type)
{
    static const UINT32 sizes[D2D1_PROPERTY_TYPE_MATRIX_5X4 + 1] =
    {
        [D2D1_PROPERTY_TYPE_BOOL]       = sizeof(BOOL),
        [D2D1_PROPERTY_TYPE_UINT32]     = sizeof(UINT32),
        [D2D1_PROPERTY_TYPE_INT32]      = sizeof(INT32),
        [D2D1_PROPERTY_TYPE_FLOAT]      = sizeof(float),
        [D2D1_PROPERTY_TYPE_VECTOR2]    = sizeof(D2D_VECTOR_2F),
        [D2D1_PROPERTY_TYPE_VECTOR3]    = sizeof(D2D_VECTOR_3F),
        [D2D1_PROPERTY_TYPE_VECTOR4]    = sizeof(D2D_VECTOR_4F),
        [D2D1_PROPERTY_TYPE_ENUM]       = sizeof(UINT32),
        [D2D1_PROPERTY_TYPE_MATRIX_3X2] = sizeof(D2D_MATRIX_3X2_F),
        [D2D1_PROPERTY_TYPE_MATRIX_4X3] = sizeof(D2D_MATRIX_4X3_F),
        [D2D1_PROPERTY_TYPE_MATRIX_4X4] = sizeof(D2D_MATRIX_4X4_F),
        [D2D1_PROPERTY_TYPE_MATRIX_5X4] = sizeof(D2D_MATRIX_5X4_F),
    };

    if (prop_type >= ARRAY_SIZE(sizes))
        return 0;

    return sizes[prop_type];
}

static HRESULT effect_impl_prop_get_helper(const void *prop_data, D2D1_PROPERTY_TYPE prop_type,
        BYTE *data, UINT32 data_size, UINT32 *actual_size)
{
    UINT32 size = effect_property_type_size(prop_type);

    if (actual_size)
        *actual_size = size;

    if (data && data_size)
    {
        if (data_size < size)
            return E_NOT_SUFFICIENT_BUFFER;
        memcpy(data, prop_data, size);
    }

    return S_OK;
}

static HRESULT effect_impl_prop_set_helper(void *prop_data, D2D1_PROPERTY_TYPE prop_type,
        const BYTE *data, UINT32 data_size)
{
    if (data_size != effect_property_type_size(prop_type))
        return E_INVALIDARG;

    memcpy(prop_data, data, data_size);
    return S_OK;
}

#define EFFECT_PROPERTY_SET(name, prop, type) \
    static HRESULT __stdcall name##_##prop##_set(IUnknown *iface, const BYTE *data, UINT32 data_size) \
    { \
        struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)iface); \
        struct name##_properties *props = (struct name##_properties *)(effect + 1); \
        return effect_impl_prop_set_helper(&props->prop, D2D1_PROPERTY_TYPE_##type, data, data_size); \
    } \

#define EFFECT_PROPERTY_GET(name, prop, type) \
    static HRESULT __stdcall name##_##prop##_get(const IUnknown *iface, BYTE *data, \
            UINT32 data_size, UINT32 *actual_size) \
    { \
        struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)iface); \
        struct name##_properties *props = (struct name##_properties *)(effect + 1); \
        return effect_impl_prop_get_helper(&props->prop, D2D1_PROPERTY_TYPE_##type, data, data_size, actual_size); \
    } \

#define EFFECT_PROPERTY_RW(name, prop, type) \
    EFFECT_PROPERTY_SET(name, prop, type) \
    EFFECT_PROPERTY_GET(name, prop, type)

#define BINDING_RW(name, prop) name##_##prop##_set, name##_##prop##_get

static const WCHAR _2d_affine_transform_description[] =
L"<?xml version='1.0'?>                                                      \
  <Effect>                                                                   \
    <Property name='DisplayName' type='string' value='2D Affine Transform'/> \
    <Property name='Author'      type='string' value='The Wine Project'/>    \
    <Property name='Category'    type='string' value='Stub'/>                \
    <Property name='Description' type='string' value='2D Affine Transform'/> \
    <Inputs>                                                                 \
      <Input name='Source'/>                                                 \
    </Inputs>                                                                \
    <Property name='InterpolationMode' type='enum'>" AFFINETRANSFORM_INTERPOLATION_MODE_FIELDS L"</Property> \
    <Property name='BorderMode' type='enum'>" BORDER_MODE_FIELDS L"</Property> \
    <Property name='TransformMatrix' type='matrix3x2' />                     \
    <Property name='Sharpness' type='float' />                               \
  </Effect>";

struct _2d_affine_transform_properties
{
    D2D1_2DAFFINETRANSFORM_INTERPOLATION_MODE interpolation_mode;
    D2D1_BORDER_MODE border_mode;
    D2D1_MATRIX_3X2_F transform_matrix;
    float sharpness;
};

EFFECT_PROPERTY_RW(_2d_affine_transform, interpolation_mode, ENUM)
EFFECT_PROPERTY_RW(_2d_affine_transform, border_mode, ENUM)
EFFECT_PROPERTY_RW(_2d_affine_transform, transform_matrix, MATRIX_3X2)
EFFECT_PROPERTY_RW(_2d_affine_transform, sharpness, FLOAT)

static const D2D1_PROPERTY_BINDING _2d_affine_transform_bindings[] =
{
    { L"InterpolationMode", BINDING_RW(_2d_affine_transform, interpolation_mode) },
    { L"BorderMode", BINDING_RW(_2d_affine_transform, border_mode) },
    { L"TransformMatrix", BINDING_RW(_2d_affine_transform, transform_matrix) },
    { L"Sharpness", BINDING_RW(_2d_affine_transform, sharpness) },
};

static HRESULT __stdcall _2d_affine_transform_factory(IUnknown **effect)
{
    static const struct _2d_affine_transform_properties properties =
    {
        .interpolation_mode = D2D1_2DAFFINETRANSFORM_INTERPOLATION_MODE_LINEAR,
        .border_mode = D2D1_BORDER_MODE_SOFT,
        .transform_matrix = { ._11 = 1.0f, ._22 = 1.0f },
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR _3d_perspective_transform_description[] =
L"<?xml version='1.0'?>                                                           \
  <Effect>                                                                        \
    <Property name='DisplayName' type='string' value='3D Perspective Transform'/> \
    <Property name='Author'      type='string' value='The Wine Project'/>         \
    <Property name='Category'    type='string' value='Stub'/>                     \
    <Property name='Description' type='string' value='3D Perspective Transform'/> \
    <Inputs>                                                                      \
      <Input name='Source'/>                                                      \
    </Inputs>                                                                     \
    <Property name='InterpolationMode' type='enum'>" PERSPECTIVETRANSFORM_INTERPOLATION_MODE_FIELDS L"</Property> \
    <Property name='BorderMode' type='enum'>" BORDER_MODE_FIELDS L"</Property> \
    <Property name='Depth' type='float' />                                        \
    <Property name='PerspectiveOrigin' type='vector2' />                          \
    <Property name='LocalOffset' type='vector3' />                                \
    <Property name='GlobalOffset' type='vector3' />                               \
    <Property name='RotationOrigin' type='vector3' />                             \
    <Property name='Rotation' type='vector3' />                                   \
  </Effect>";

struct _3d_perspective_transform_properties
{
    D2D1_3DPERSPECTIVETRANSFORM_INTERPOLATION_MODE interpolation_mode;
    D2D1_BORDER_MODE border_mode;
    float depth;
    D2D1_VECTOR_2F perspective_origin;
    D2D1_VECTOR_3F local_offset;
    D2D1_VECTOR_3F global_offset;
    D2D1_VECTOR_3F rotation_origin;
    D2D1_VECTOR_3F rotation;
};

EFFECT_PROPERTY_RW(_3d_perspective_transform, interpolation_mode, ENUM)
EFFECT_PROPERTY_RW(_3d_perspective_transform, border_mode, ENUM)
EFFECT_PROPERTY_RW(_3d_perspective_transform, depth, FLOAT)
EFFECT_PROPERTY_RW(_3d_perspective_transform, perspective_origin, VECTOR2)
EFFECT_PROPERTY_RW(_3d_perspective_transform, local_offset, VECTOR3)
EFFECT_PROPERTY_RW(_3d_perspective_transform, global_offset, VECTOR3)
EFFECT_PROPERTY_RW(_3d_perspective_transform, rotation_origin, VECTOR3)
EFFECT_PROPERTY_RW(_3d_perspective_transform, rotation, VECTOR3)

static const D2D1_PROPERTY_BINDING _3d_perspective_transform_bindings[] =
{
    { L"InterpolationMode", BINDING_RW(_3d_perspective_transform, interpolation_mode) },
    { L"BorderMode", BINDING_RW(_3d_perspective_transform, border_mode) },
    { L"Depth", BINDING_RW(_3d_perspective_transform, depth) },
    { L"PerspectiveOrigin", BINDING_RW(_3d_perspective_transform, perspective_origin) },
    { L"LocalOffset", BINDING_RW(_3d_perspective_transform, local_offset) },
    { L"GlobalOffset", BINDING_RW(_3d_perspective_transform, global_offset) },
    { L"RotationOrigin", BINDING_RW(_3d_perspective_transform, rotation_origin) },
    { L"Rotation", BINDING_RW(_3d_perspective_transform, rotation) },
};

static HRESULT __stdcall _3d_perspective_transform_factory(IUnknown **effect)
{
    static const struct _3d_perspective_transform_properties properties =
    {
        .interpolation_mode = D2D1_3DPERSPECTIVETRANSFORM_INTERPOLATION_MODE_LINEAR,
        .border_mode = D2D1_BORDER_MODE_SOFT,
        .depth = 1000.0f,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR composite_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Composite'/>        \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Composite'/>        \
    <Inputs minimum='1' maximum='0xffffffff' >                            \
      <Input name='Source1'/>                                             \
      <Input name='Source2'/>                                             \
    </Inputs>                                                             \
    <Property name='Mode' type='enum'>" COMPOSITE_MODE_FIELDS L"</Property> \
  </Effect>";

struct composite_properties
{
    D2D1_COMPOSITE_MODE mode;
};

EFFECT_PROPERTY_RW(composite, mode, ENUM)

static const D2D1_PROPERTY_BINDING composite_bindings[] =
{
    { L"Mode", BINDING_RW(composite, mode) },
};

static HRESULT __stdcall composite_factory(IUnknown **effect)
{
    static const struct composite_properties properties =
    {
        .mode = D2D1_COMPOSITE_MODE_SOURCE_OVER,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR crop_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Crop'/>             \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Crop'/>             \
    <Inputs >                                                             \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='Rect' type='vector4' />                               \
    <Property name='BorderMode' type='enum'>" BORDER_MODE_FIELDS L"</Property> \
  </Effect>";

struct crop_properties
{
    D2D1_VECTOR_4F rect;
    D2D1_BORDER_MODE border_mode;
};

EFFECT_PROPERTY_RW(crop, rect, VECTOR4)
EFFECT_PROPERTY_RW(crop, border_mode, ENUM)

static const D2D1_PROPERTY_BINDING crop_bindings[] =
{
    { L"Rect", BINDING_RW(crop, rect) },
    { L"BorderMode", BINDING_RW(crop, border_mode) },
};

static HRESULT __stdcall crop_factory(IUnknown **effect)
{
    static const struct crop_properties properties =
    {
        .rect = { -INFINITY, -INFINITY, INFINITY, INFINITY },
        .border_mode = D2D1_BORDER_MODE_SOFT,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR shadow_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Shadow'/>           \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Shadow'/>           \
    <Inputs >                                                             \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='BlurStandardDeviation' type='float' />                \
    <Property name='Color' type='vector4' />                              \
    <Property name='Optimization' type='enum'>" SHADOW_OPTIMIZATION_FIELDS L"</Property> \
  </Effect>";

struct shadow_properties
{
    float blur_standard_deviation;
    D2D_VECTOR_4F color;
    D2D1_SHADOW_OPTIMIZATION optimization;
};

EFFECT_PROPERTY_RW(shadow, blur_standard_deviation, FLOAT)
EFFECT_PROPERTY_RW(shadow, color, VECTOR4)
EFFECT_PROPERTY_RW(shadow, optimization, ENUM)

static const D2D1_PROPERTY_BINDING shadow_bindings[] =
{
    { L"BlurStandardDeviation", BINDING_RW(shadow, blur_standard_deviation) },
    { L"Color", BINDING_RW(shadow, color) },
    { L"Optimization", BINDING_RW(shadow, optimization) },
};

static HRESULT __stdcall shadow_factory(IUnknown **effect)
{
    static const struct shadow_properties properties =
    {
        .blur_standard_deviation = 3.0f,
        .color = { 0.0f, 0.0f, 0.0f, 1.0f },
        .optimization = D2D1_SHADOW_OPTIMIZATION_BALANCED,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR grayscale_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Grayscale'/>        \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Grayscale'/>        \
    <Inputs >                                                             \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
  </Effect>";

static HRESULT __stdcall grayscale_factory(IUnknown **effect)
{
    return d2d_effect_create_impl(effect, NULL, 0);
}

static const WCHAR color_matrix_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Color Matrix'/>     \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Color Matrix'/>     \
    <Inputs >                                                             \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='ColorMatrix' type='matrix5x4' />                      \
    <Property name='AlphaMode' type='enum'>" COLORMATRIX_ALPHA_MODE_FIELDS L"</Property> \
    <Property name='ClampOutput' type='bool' />                           \
  </Effect>";

struct color_matrix_properties
{
    D2D1_MATRIX_5X4_F color_matrix;
    D2D1_COLORMATRIX_ALPHA_MODE alpha_mode;
    BOOL clamp_output;
};

EFFECT_PROPERTY_RW(color_matrix, color_matrix, MATRIX_5X4)
EFFECT_PROPERTY_RW(color_matrix, alpha_mode, ENUM)
EFFECT_PROPERTY_RW(color_matrix, clamp_output, BOOL)

static const D2D1_PROPERTY_BINDING color_matrix_bindings[] =
{
    { L"ColorMatrix", BINDING_RW(color_matrix, color_matrix) },
    { L"AlphaMode", BINDING_RW(color_matrix, alpha_mode) },
    { L"ClampOutput", BINDING_RW(color_matrix, clamp_output) },
};

static HRESULT __stdcall color_matrix_factory(IUnknown **effect)
{
    static const struct color_matrix_properties properties =
    {
        .color_matrix = { ._11 = 1.0f, ._22 = 1.0f, ._33 = 1.0f, ._44 = 1.0f },
        .alpha_mode = D2D1_COLORMATRIX_ALPHA_MODE_PREMULTIPLIED,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR flood_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Flood'/>            \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Flood'/>            \
    <Inputs minimum='0' maximum='0' >                                     \
    </Inputs>                                                             \
    <Property name='Color' type='vector4' />                              \
  </Effect>";

struct flood_properties
{
    D2D_VECTOR_4F color;
};

EFFECT_PROPERTY_RW(flood, color, VECTOR4)

static const D2D1_PROPERTY_BINDING flood_bindings[] =
{
    { L"Color", BINDING_RW(flood, color) },
};

static HRESULT __stdcall flood_factory(IUnknown **effect)
{
    static const struct flood_properties properties =
    {
        .color = {0.0f, 0.0f, 0.0f, 1.0f},
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR gaussian_blur_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Gaussian Blur'/>    \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Gaussian Blur'/>    \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='StandardDeviation' type='float' />                    \
    <Property name='Optimization' type='enum'>" GAUSSIANBLUR_OPTIMIZATION_FIELDS L"</Property> \
    <Property name='BorderMode' type='enum'>" BORDER_MODE_FIELDS L"</Property> \
  </Effect>";

struct gaussian_blur_properties
{
    float standard_deviation;
    D2D1_GAUSSIANBLUR_OPTIMIZATION optimization;
    D2D1_BORDER_MODE border_mode;
};

EFFECT_PROPERTY_RW(gaussian_blur, standard_deviation, FLOAT)
EFFECT_PROPERTY_RW(gaussian_blur, optimization, ENUM)
EFFECT_PROPERTY_RW(gaussian_blur, border_mode, ENUM)

static const D2D1_PROPERTY_BINDING gaussian_blur_bindings[] =
{
    { L"StandardDeviation", BINDING_RW(gaussian_blur, standard_deviation) },
    { L"Optimization", BINDING_RW(gaussian_blur, optimization) },
    { L"BorderMode", BINDING_RW(gaussian_blur, border_mode) },
};

static HRESULT __stdcall gaussian_blur_factory(IUnknown **effect)
{
    static const struct gaussian_blur_properties properties =
    {
        .standard_deviation = 3.0f,
        .optimization = D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED,
        .border_mode = D2D1_BORDER_MODE_SOFT,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR point_specular_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Point Specular'/>   \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Point Specular'/>   \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='LightPosition' type='vector3' />                      \
    <Property name='SpecularExponent' type='float' />                     \
    <Property name='SpecularConstant' type='float' />                     \
    <Property name='SurfaceScale' type='float' />                         \
    <Property name='Color' type='vector3' />                              \
    <Property name='KernelUnitLength' type='vector2' />                   \
    <Property name='ScaleMode' type='enum'>" POINTSPECULAR_SCALE_MODE_FIELDS L"</Property> \
  </Effect>";

struct point_specular_properties
{
    D2D_VECTOR_3F light_position;
    float specular_exponent;
    float specular_constant;
    float surface_scale;
    D2D_VECTOR_3F color;
    D2D_VECTOR_2F kernel_unit_length;
    D2D1_POINTSPECULAR_SCALE_MODE scale_mode;
};

EFFECT_PROPERTY_RW(point_specular, light_position, VECTOR3)
EFFECT_PROPERTY_RW(point_specular, specular_exponent, FLOAT)
EFFECT_PROPERTY_RW(point_specular, specular_constant, FLOAT)
EFFECT_PROPERTY_RW(point_specular, surface_scale, FLOAT)
EFFECT_PROPERTY_RW(point_specular, color, VECTOR3)
EFFECT_PROPERTY_RW(point_specular, kernel_unit_length, VECTOR2)
EFFECT_PROPERTY_RW(point_specular, scale_mode, ENUM)

static const D2D1_PROPERTY_BINDING point_specular_bindings[] =
{
    { L"LightPosition", BINDING_RW(point_specular, light_position) },
    { L"SpecularExponent", BINDING_RW(point_specular, specular_exponent) },
    { L"SpecularConstant", BINDING_RW(point_specular, specular_constant) },
    { L"SurfaceScale", BINDING_RW(point_specular, surface_scale) },
    { L"Color", BINDING_RW(point_specular, color) },
    { L"KernelUnitLength", BINDING_RW(point_specular, kernel_unit_length) },
    { L"ScaleMode", BINDING_RW(point_specular, scale_mode) },
};

static HRESULT __stdcall point_specular_factory(IUnknown **effect)
{
    static const struct point_specular_properties properties =
    {
        .specular_exponent = 1.0f,
        .specular_constant = 1.0f,
        .surface_scale = 1.0f,
        .color = { 1.0f, 1.0f, 1.0f },
        .kernel_unit_length = { 1.0f, 1.0f },
        .scale_mode = D2D1_POINTSPECULAR_SCALE_MODE_LINEAR,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR arithmetic_composite_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Arithmetic Composite'/> \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Arithmetic Composite'/> \
    <Inputs minimum='2' maximum='2' >                                     \
      <Input name='Source1'/>                                             \
      <Input name='Source2'/>                                             \
    </Inputs>                                                             \
    <Property name='Coefficients' type='vector4' />                       \
    <Property name='ClampOutput' type='bool' />                           \
  </Effect>";

struct arithmetic_composite_properties
{
    D2D_VECTOR_4F coefficients;
    BOOL clamp_output;
};

EFFECT_PROPERTY_RW(arithmetic_composite, coefficients, VECTOR4)
EFFECT_PROPERTY_RW(arithmetic_composite, clamp_output, BOOL)

static const D2D1_PROPERTY_BINDING arithmetic_composite_bindings[] =
{
    { L"Coefficients", BINDING_RW(arithmetic_composite, coefficients) },
    { L"ClampOutput", BINDING_RW(arithmetic_composite, clamp_output) },
};

static HRESULT __stdcall arithmetic_composite_factory(IUnknown **effect)
{
    static const struct arithmetic_composite_properties properties =
    {
        .coefficients = { 1.0f, 0.0f, 0.0f, 0.0f },
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR blend_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Blend'/>            \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Blend'/>            \
    <Inputs minimum='2' maximum='2' >                                     \
      <Input name='Source1'/>                                             \
      <Input name='Source2'/>                                             \
    </Inputs>                                                             \
    <Property name='Mode' type='enum'>" BLEND_MODE_FIELDS L"</Property> \
  </Effect>";

struct blend_properties
{
    D2D1_BLEND_MODE mode;
};

EFFECT_PROPERTY_RW(blend, mode, ENUM)

static const D2D1_PROPERTY_BINDING blend_bindings[] =
{
    { L"Mode", BINDING_RW(blend, mode) },
};

static HRESULT __stdcall blend_factory(IUnknown **effect)
{
    static const struct blend_properties properties = {};
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR brightness_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Brightness'/>       \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Brightness'/>       \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='WhitePoint' type='vector2' />                         \
    <Property name='BlackPoint' type='vector2' />                         \
  </Effect>";

struct brightness_properties
{
    D2D_VECTOR_2F white_point;
    D2D_VECTOR_2F black_point;
};

EFFECT_PROPERTY_RW(brightness, white_point, VECTOR2)
EFFECT_PROPERTY_RW(brightness, black_point, VECTOR2)

static const D2D1_PROPERTY_BINDING brightness_bindings[] =
{
    { L"WhitePoint", BINDING_RW(brightness, white_point) },
    { L"BlackPoint", BINDING_RW(brightness, black_point) },
};

static HRESULT __stdcall brightness_factory(IUnknown **effect)
{
    static const struct brightness_properties properties =
    {
        .white_point = { 1.0f, 1.0f },
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR directional_blur_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Directional Blur'/> \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Directional Blur'/> \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='StandardDeviation' type='float' />                    \
    <Property name='Angle' type='float' />                                \
    <Property name='Optimization' type='enum'>" DIRECTIONALBLUR_OPTIMIZATION_FIELDS L"</Property> \
    <Property name='BorderMode' type='enum'>" BORDER_MODE_FIELDS L"</Property> \
  </Effect>";

struct directional_blur_properties
{
    float standard_deviation;
    float angle;
    D2D1_DIRECTIONALBLUR_OPTIMIZATION optimization;
    D2D1_BORDER_MODE border_mode;
};

EFFECT_PROPERTY_RW(directional_blur, standard_deviation, FLOAT)
EFFECT_PROPERTY_RW(directional_blur, angle, FLOAT)
EFFECT_PROPERTY_RW(directional_blur, optimization, ENUM)
EFFECT_PROPERTY_RW(directional_blur, border_mode, ENUM)

static const D2D1_PROPERTY_BINDING directional_blur_bindings[] =
{
    { L"StandardDeviation", BINDING_RW(directional_blur, standard_deviation) },
    { L"Angle", BINDING_RW(directional_blur, angle) },
    { L"Optimization", BINDING_RW(directional_blur, optimization) },
    { L"BorderMode", BINDING_RW(directional_blur, border_mode) },
};

static HRESULT __stdcall directional_blur_factory(IUnknown **effect)
{
    static const struct directional_blur_properties properties =
    {
        .standard_deviation = 3.0f,
        .optimization = D2D1_DIRECTIONALBLUR_OPTIMIZATION_BALANCED,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR hue_rotation_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Hue Rotation'/>     \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Hue Rotation'/>     \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='Angle' type='float' />                                \
  </Effect>";

struct hue_rotation_properties
{
    float angle;
};

EFFECT_PROPERTY_RW(hue_rotation, angle, FLOAT)

static const D2D1_PROPERTY_BINDING hue_rotation_bindings[] =
{
    { L"Angle", BINDING_RW(hue_rotation, angle) },
};

static HRESULT __stdcall hue_rotation_factory(IUnknown **effect)
{
    static const struct hue_rotation_properties properties = {};
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR saturation_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Saturation'/>       \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Saturation'/>       \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='Saturation' type='float' />                           \
  </Effect>";

struct saturation_properties
{
    float saturation;
};

EFFECT_PROPERTY_RW(saturation, saturation, FLOAT)

static const D2D1_PROPERTY_BINDING saturation_bindings[] =
{
    { L"Saturation", BINDING_RW(saturation, saturation) },
};

static HRESULT __stdcall saturation_factory(IUnknown **effect)
{
    static const struct saturation_properties properties =
    {
        .saturation = 0.5f,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR histogram_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Histogram'/>        \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Histogram'/>        \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='NumBins' type='uint32' />                             \
    <Property name='ChannelSelect' type='enum'>" CHANNEL_SELECTOR_FIELDS L"</Property> \
    <Property name='HistogramOutput' type='blob' />                       \
  </Effect>";

struct histogram_properties
{
    UINT32 num_bins;
    D2D1_CHANNEL_SELECTOR channel_select;
};

EFFECT_PROPERTY_RW(histogram, num_bins, UINT32)
EFFECT_PROPERTY_RW(histogram, channel_select, ENUM)

static HRESULT __stdcall histogram_histogram_output_get(const IUnknown *iface, BYTE *data,
        UINT32 data_size, UINT32 *actual_size)
{
    struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)iface);
    const struct histogram_properties *props = (const struct histogram_properties *)(effect + 1);
    UINT32 size;

    if (props->num_bins > UINT32_MAX / sizeof(float))
        return E_INVALIDARG;
    size = props->num_bins * sizeof(float);
    if (actual_size)
        *actual_size = size;
    if (!data || !data_size)
        return S_OK;
    if (data_size < size)
        return E_NOT_SUFFICIENT_BUFFER;

    /* FIXME: the histogram of the drawn input is not computed; every bin reads as zero */
    memset(data, 0, size);
    return S_OK;
}

static const D2D1_PROPERTY_BINDING histogram_bindings[] =
{
    { L"NumBins", BINDING_RW(histogram, num_bins) },
    { L"ChannelSelect", BINDING_RW(histogram, channel_select) },
    { L"HistogramOutput", NULL, histogram_histogram_output_get },
};

static HRESULT __stdcall histogram_factory(IUnknown **effect)
{
    static const struct histogram_properties properties =
    {
        .num_bins = 256,
        .channel_select = D2D1_CHANNEL_SELECTOR_R,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static HRESULT effect_impl_interface_set_helper(IUnknown **slot, const BYTE *data, UINT32 data_size)
{
    IUnknown *value;

    if (data_size != sizeof(value))
        return E_INVALIDARG;
    memcpy(&value, data, sizeof(value));
    if (value)
        IUnknown_AddRef(value);
    if (*slot)
        IUnknown_Release(*slot);
    *slot = value;
    return S_OK;
}

static HRESULT effect_impl_interface_get_helper(IUnknown *value, BYTE *data, UINT32 data_size, UINT32 *actual_size)
{
    if (actual_size)
        *actual_size = sizeof(value);
    if (!data || !data_size)
        return S_OK;
    if (data_size < sizeof(value))
        return E_NOT_SUFFICIENT_BUFFER;
    if (value)
        IUnknown_AddRef(value);
    memcpy(data, &value, sizeof(value));
    return S_OK;
}

static const WCHAR color_management_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Color Management'/> \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Color Management'/> \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='SourceContext' type='colorcontext' />                 \
    <Property name='SourceIntent' type='enum'>" COLORMANAGEMENT_RENDERING_INTENT_FIELDS L"</Property> \
    <Property name='DestinationContext' type='colorcontext' />            \
    <Property name='DestinationIntent' type='enum'>" COLORMANAGEMENT_RENDERING_INTENT_FIELDS L"</Property> \
    <Property name='AlphaMode' type='enum'>" COLORMANAGEMENT_ALPHA_MODE_FIELDS L"</Property> \
    <Property name='Quality' type='enum'>" COLORMANAGEMENT_QUALITY_FIELDS L"</Property> \
  </Effect>";

struct color_management_properties
{
    IUnknown *source_context;
    D2D1_COLORMANAGEMENT_RENDERING_INTENT source_intent;
    IUnknown *destination_context;
    D2D1_COLORMANAGEMENT_RENDERING_INTENT destination_intent;
    D2D1_COLORMANAGEMENT_ALPHA_MODE alpha_mode;
    D2D1_COLORMANAGEMENT_QUALITY quality;
};

#define COLOR_MANAGEMENT_CONTEXT_PROPERTY(prop) \
    static HRESULT __stdcall color_management_##prop##_set(IUnknown *iface, const BYTE *data, UINT32 data_size) \
    { \
        struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)iface); \
        struct color_management_properties *props = (struct color_management_properties *)(effect + 1); \
        return effect_impl_interface_set_helper(&props->prop, data, data_size); \
    } \
    static HRESULT __stdcall color_management_##prop##_get(const IUnknown *iface, BYTE *data, \
            UINT32 data_size, UINT32 *actual_size) \
    { \
        struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)iface); \
        struct color_management_properties *props = (struct color_management_properties *)(effect + 1); \
        return effect_impl_interface_get_helper(props->prop, data, data_size, actual_size); \
    }

COLOR_MANAGEMENT_CONTEXT_PROPERTY(source_context)
COLOR_MANAGEMENT_CONTEXT_PROPERTY(destination_context)
EFFECT_PROPERTY_RW(color_management, source_intent, ENUM)
EFFECT_PROPERTY_RW(color_management, destination_intent, ENUM)
EFFECT_PROPERTY_RW(color_management, alpha_mode, ENUM)
EFFECT_PROPERTY_RW(color_management, quality, ENUM)

static const D2D1_PROPERTY_BINDING color_management_bindings[] =
{
    { L"SourceContext", BINDING_RW(color_management, source_context) },
    { L"SourceIntent", BINDING_RW(color_management, source_intent) },
    { L"DestinationContext", BINDING_RW(color_management, destination_context) },
    { L"DestinationIntent", BINDING_RW(color_management, destination_intent) },
    { L"AlphaMode", BINDING_RW(color_management, alpha_mode) },
    { L"Quality", BINDING_RW(color_management, quality) },
};

static void color_management_destroy(struct d2d_effect_impl *effect)
{
    struct color_management_properties *props = (struct color_management_properties *)(effect + 1);

    if (props->source_context)
        IUnknown_Release(props->source_context);
    if (props->destination_context)
        IUnknown_Release(props->destination_context);
}

static HRESULT __stdcall color_management_factory(IUnknown **effect)
{
    static const struct color_management_properties properties =
    {
        .source_intent = D2D1_COLORMANAGEMENT_RENDERING_INTENT_PERCEPTUAL,
        .destination_intent = D2D1_COLORMANAGEMENT_RENDERING_INTENT_PERCEPTUAL,
        .alpha_mode = D2D1_COLORMANAGEMENT_ALPHA_MODE_PREMULTIPLIED,
        .quality = D2D1_COLORMANAGEMENT_QUALITY_NORMAL,
    };
    HRESULT hr = d2d_effect_create_impl(effect, &properties, sizeof(properties));

    if (SUCCEEDED(hr))
        impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)*effect)->destroy = color_management_destroy;
    return hr;
}

static const WCHAR convolve_matrix_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Convolve Matrix'/>  \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Convolve Matrix'/>  \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='KernelUnitLength' type='float' />                     \
    <Property name='ScaleMode' type='enum'>" CONVOLVEMATRIX_SCALE_MODE_FIELDS L"</Property> \
    <Property name='KernelSizeX' type='uint32' />                         \
    <Property name='KernelSizeY' type='uint32' />                         \
    <Property name='KernelMatrix' type='blob' />                          \
    <Property name='Divisor' type='float' />                              \
    <Property name='Bias' type='float' />                                 \
    <Property name='KernelOffset' type='vector2' />                       \
    <Property name='PreserveAlpha' type='bool' />                         \
    <Property name='BorderMode' type='enum'>" BORDER_MODE_FIELDS L"</Property> \
    <Property name='ClampOutput' type='bool' />                           \
  </Effect>";

struct convolve_matrix_properties
{
    float kernel_unit_length;
    D2D1_CONVOLVEMATRIX_SCALE_MODE scale_mode;
    UINT32 kernel_size_x;
    UINT32 kernel_size_y;
    BYTE *kernel_matrix;
    UINT32 kernel_matrix_size;
    float divisor;
    float bias;
    D2D_VECTOR_2F kernel_offset;
    BOOL preserve_alpha;
    D2D1_BORDER_MODE border_mode;
    BOOL clamp_output;
};

EFFECT_PROPERTY_RW(convolve_matrix, kernel_unit_length, FLOAT)
EFFECT_PROPERTY_RW(convolve_matrix, scale_mode, ENUM)
EFFECT_PROPERTY_RW(convolve_matrix, kernel_size_x, UINT32)
EFFECT_PROPERTY_RW(convolve_matrix, kernel_size_y, UINT32)
EFFECT_PROPERTY_RW(convolve_matrix, divisor, FLOAT)
EFFECT_PROPERTY_RW(convolve_matrix, bias, FLOAT)
EFFECT_PROPERTY_RW(convolve_matrix, kernel_offset, VECTOR2)
EFFECT_PROPERTY_RW(convolve_matrix, preserve_alpha, BOOL)
EFFECT_PROPERTY_RW(convolve_matrix, border_mode, ENUM)
EFFECT_PROPERTY_RW(convolve_matrix, clamp_output, BOOL)

static HRESULT convolve_matrix_store_kernel(struct convolve_matrix_properties *props, const BYTE *data,
        UINT32 data_size)
{
    BYTE *kernel = NULL;

    if (data_size && !(kernel = malloc(data_size)))
        return E_OUTOFMEMORY;
    if (data_size)
        memcpy(kernel, data, data_size);
    free(props->kernel_matrix);
    props->kernel_matrix = kernel;
    props->kernel_matrix_size = data_size;
    assert(!props->kernel_matrix == !props->kernel_matrix_size);
    return S_OK;
}

static HRESULT __stdcall convolve_matrix_kernel_matrix_set(IUnknown *iface, const BYTE *data, UINT32 data_size)
{
    struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)iface);
    struct convolve_matrix_properties *props = (struct convolve_matrix_properties *)(effect + 1);

    if (data_size && !data)
        return E_INVALIDARG;
    /* TODO: INFO_NEEDED whether the kernel size must match KernelSizeX * KernelSizeY floats */
    return convolve_matrix_store_kernel(props, data, data_size);
}

static HRESULT __stdcall convolve_matrix_kernel_matrix_get(const IUnknown *iface, BYTE *data,
        UINT32 data_size, UINT32 *actual_size)
{
    struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)iface);
    const struct convolve_matrix_properties *props = (const struct convolve_matrix_properties *)(effect + 1);

    if (actual_size)
        *actual_size = props->kernel_matrix_size;
    if (!data || !data_size)
        return S_OK;
    if (data_size < props->kernel_matrix_size)
        return E_NOT_SUFFICIENT_BUFFER;
    if (props->kernel_matrix_size)
        memcpy(data, props->kernel_matrix, props->kernel_matrix_size);
    return S_OK;
}

static const D2D1_PROPERTY_BINDING convolve_matrix_bindings[] =
{
    { L"KernelUnitLength", BINDING_RW(convolve_matrix, kernel_unit_length) },
    { L"ScaleMode", BINDING_RW(convolve_matrix, scale_mode) },
    { L"KernelSizeX", BINDING_RW(convolve_matrix, kernel_size_x) },
    { L"KernelSizeY", BINDING_RW(convolve_matrix, kernel_size_y) },
    { L"KernelMatrix", BINDING_RW(convolve_matrix, kernel_matrix) },
    { L"Divisor", BINDING_RW(convolve_matrix, divisor) },
    { L"Bias", BINDING_RW(convolve_matrix, bias) },
    { L"KernelOffset", BINDING_RW(convolve_matrix, kernel_offset) },
    { L"PreserveAlpha", BINDING_RW(convolve_matrix, preserve_alpha) },
    { L"BorderMode", BINDING_RW(convolve_matrix, border_mode) },
    { L"ClampOutput", BINDING_RW(convolve_matrix, clamp_output) },
};

static void convolve_matrix_destroy(struct d2d_effect_impl *effect)
{
    struct convolve_matrix_properties *props = (struct convolve_matrix_properties *)(effect + 1);

    free(props->kernel_matrix);
}

static HRESULT __stdcall convolve_matrix_factory(IUnknown **effect)
{
    static const float identity[] = { 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    static const struct convolve_matrix_properties properties =
    {
        .kernel_unit_length = 1.0f,
        .scale_mode = D2D1_CONVOLVEMATRIX_SCALE_MODE_LINEAR,
        .kernel_size_x = 3,
        .kernel_size_y = 3,
        .divisor = 1.0f,
        .bias = 0.0f,
        .kernel_offset = { 0.0f, 0.0f },
        .preserve_alpha = FALSE,
        .border_mode = D2D1_BORDER_MODE_SOFT,
        .clamp_output = FALSE,
    };
    struct d2d_effect_impl *impl;
    HRESULT hr;

    if (FAILED(hr = d2d_effect_create_impl(effect, &properties, sizeof(properties))))
        return hr;
    impl = impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)*effect);
    impl->destroy = convolve_matrix_destroy;
    if (FAILED(hr = convolve_matrix_store_kernel((struct convolve_matrix_properties *)(impl + 1),
            (const BYTE *)identity, sizeof(identity))))
    {
        IUnknown_Release(*effect);
        *effect = NULL;
    }
    return hr;
}

static const WCHAR opacity_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Opacity'/>          \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Opacity'/>          \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='Opacity' type='float' />                              \
  </Effect>";

struct opacity_properties
{
    float opacity;
};

EFFECT_PROPERTY_RW(opacity, opacity, FLOAT)

static const D2D1_PROPERTY_BINDING opacity_bindings[] =
{
    { L"Opacity", BINDING_RW(opacity, opacity) },
};

static HRESULT __stdcall opacity_factory(IUnknown **effect)
{
    static const struct opacity_properties properties =
    {
        .opacity = 1.0f,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

/* FIXME: the emboss property names come from D2D1_EMBOSS_PROP; the documentation gives no display names */
static const WCHAR emboss_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Emboss'/>           \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Emboss'/>           \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='Height' type='float' />                               \
    <Property name='Direction' type='float' />                            \
  </Effect>";

struct emboss_properties
{
    float height;
    float direction;
};

EFFECT_PROPERTY_RW(emboss, height, FLOAT)
EFFECT_PROPERTY_RW(emboss, direction, FLOAT)

static const D2D1_PROPERTY_BINDING emboss_bindings[] =
{
    { L"Height", BINDING_RW(emboss, height) },
    { L"Direction", BINDING_RW(emboss, direction) },
};

static HRESULT __stdcall emboss_factory(IUnknown **effect)
{
    static const struct emboss_properties properties =
    {
        .height = 1.0f,
        .direction = 0.0f,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

/* FIXME: the contrast property names come from D2D1_CONTRAST_PROP; the documentation gives no display names */
static const WCHAR contrast_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Contrast'/>         \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Contrast'/>         \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='Contrast' type='float' />                             \
    <Property name='ClampInput' type='bool' />                            \
  </Effect>";

struct contrast_properties
{
    float contrast;
    BOOL clamp_input;
};

EFFECT_PROPERTY_RW(contrast, contrast, FLOAT)
EFFECT_PROPERTY_RW(contrast, clamp_input, BOOL)

static const D2D1_PROPERTY_BINDING contrast_bindings[] =
{
    { L"Contrast", BINDING_RW(contrast, contrast) },
    { L"ClampInput", BINDING_RW(contrast, clamp_input) },
};

static HRESULT __stdcall contrast_factory(IUnknown **effect)
{
    static const struct contrast_properties properties =
    {
        .contrast = 0.0f,
        .clamp_input = FALSE,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR alpha_mask_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Alpha Mask'/>       \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Alpha Mask'/>       \
    <Inputs>                                                              \
      <Input name='Destination'/>                                         \
      <Input name='Mask'/>                                                \
    </Inputs>                                                             \
  </Effect>";

static HRESULT __stdcall alpha_mask_factory(IUnknown **effect)
{
    return d2d_effect_create_impl(effect, NULL, 0);
}

static const WCHAR premultiply_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Premultiply'/>      \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Premultiply'/>      \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
  </Effect>";

static HRESULT __stdcall premultiply_factory(IUnknown **effect)
{
    return d2d_effect_create_impl(effect, NULL, 0);
}

static const WCHAR unpremultiply_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Unpremultiply'/>    \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Unpremultiply'/>    \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
  </Effect>";

static HRESULT __stdcall unpremultiply_factory(IUnknown **effect)
{
    return d2d_effect_create_impl(effect, NULL, 0);
}

static const WCHAR white_level_adjustment_description[] =
L"<?xml version='1.0'?>                                                         \
  <Effect>                                                                      \
    <Property name='DisplayName' type='string' value='White Level Adjustment'/> \
    <Property name='Author'      type='string' value='The Wine Project'/>       \
    <Property name='Category'    type='string' value='Stub'/>                   \
    <Property name='Description' type='string' value='White Level Adjustment'/> \
    <Inputs>                                                                    \
      <Input name='Source'/>                                                    \
    </Inputs>                                                                   \
    <Property name='InputWhiteLevel' type='float' />                            \
    <Property name='OutputWhiteLevel' type='float' />                           \
  </Effect>";

struct white_level_adjustment_properties
{
    float input_white_level;
    float output_white_level;
};

EFFECT_PROPERTY_RW(white_level_adjustment, input_white_level, FLOAT)
EFFECT_PROPERTY_RW(white_level_adjustment, output_white_level, FLOAT)

static const D2D1_PROPERTY_BINDING white_level_adjustment_bindings[] =
{
    { L"InputWhiteLevel", BINDING_RW(white_level_adjustment, input_white_level) },
    { L"OutputWhiteLevel", BINDING_RW(white_level_adjustment, output_white_level) },
};

static HRESULT __stdcall white_level_adjustment_factory(IUnknown **effect)
{
    /* FIXME: INFO_NEEDED the default white levels; both use the scene-referred SDR white level */
    static const struct white_level_adjustment_properties properties =
    {
        .input_white_level = D2D1_SCENE_REFERRED_SDR_WHITE_LEVEL,
        .output_white_level = D2D1_SCENE_REFERRED_SDR_WHITE_LEVEL,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR scale_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Scale'/>            \
    <Property name='Author'      type='string' value='The Wine Project'/> \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Scale'/>            \
    <Inputs>                                                              \
      <Input name='Source'/>                                              \
    </Inputs>                                                             \
    <Property name='Scale' type='vector2' />                              \
    <Property name='CenterPoint' type='vector2' />                        \
    <Property name='InterpolationMode' type='enum'>" SCALE_INTERPOLATION_MODE_FIELDS L"</Property> \
    <Property name='BorderMode' type='enum'>" BORDER_MODE_FIELDS L"</Property> \
    <Property name='Sharpness' type='float' />                            \
  </Effect>";

struct scale_properties
{
    D2D_VECTOR_2F scale;
    D2D_VECTOR_2F center_point;
    D2D1_BORDER_MODE border_mode;
    float sharpness;
    D2D1_SCALE_INTERPOLATION_MODE interpolation_mode;
};

EFFECT_PROPERTY_RW(scale, scale, VECTOR2)
EFFECT_PROPERTY_RW(scale, center_point, VECTOR2)
EFFECT_PROPERTY_RW(scale, border_mode, ENUM)
EFFECT_PROPERTY_RW(scale, sharpness, FLOAT)
EFFECT_PROPERTY_RW(scale, interpolation_mode, ENUM)

static const D2D1_PROPERTY_BINDING scale_bindings[] =
{
    { L"Scale", BINDING_RW(scale, scale) },
    { L"CenterPoint", BINDING_RW(scale, center_point) },
    { L"BorderMode", BINDING_RW(scale, border_mode) },
    { L"Sharpness", BINDING_RW(scale, sharpness) },
    { L"InterpolationMode", BINDING_RW(scale, interpolation_mode) },
};

static HRESULT __stdcall scale_factory(IUnknown **effect)
{
    static const struct scale_properties properties =
    {
        .scale = { 1.0f, 1.0f },
        .border_mode = D2D1_BORDER_MODE_SOFT,
        .interpolation_mode = D2D1_SCALE_INTERPOLATION_MODE_LINEAR,
    };
    return d2d_effect_create_impl(effect, &properties, sizeof(properties));
}

static const WCHAR bitmap_source_description[] =
L"<?xml version='1.0'?>                                                   \
  <Effect>                                                                \
    <Property name='DisplayName' type='string' value='Bitmap Source'/>    \
    <Property name='Author'      type='string' value='LiberNT'/>          \
    <Property name='Category'    type='string' value='Stub'/>             \
    <Property name='Description' type='string' value='Bitmap Source'/>    \
    <Inputs minimum='0' maximum='0' >                                     \
    </Inputs>                                                             \
    <Property name='WicBitmapSource' type='iunknown' />                   \
    <Property name='Scale' type='vector2' />                              \
    <Property name='InterpolationMode' type='enum'>" BITMAPSOURCE_INTERPOLATION_MODE_FIELDS L"</Property> \
    <Property name='EnableDPICorrection' type='bool' />                   \
    <Property name='AlphaMode' type='enum'>" BITMAPSOURCE_ALPHA_MODE_FIELDS L"</Property> \
    <Property name='Orientation' type='enum'>" BITMAPSOURCE_ORIENTATION_FIELDS L"</Property> \
  </Effect>";

struct bitmap_source_properties
{
    IUnknown *wic_bitmap_source;
    D2D_VECTOR_2F scale;
    D2D1_BITMAPSOURCE_INTERPOLATION_MODE interpolation_mode;
    BOOL enable_dpi_correction;
    D2D1_BITMAPSOURCE_ALPHA_MODE alpha_mode;
    D2D1_BITMAPSOURCE_ORIENTATION orientation;
};

static HRESULT __stdcall bitmap_source_wic_bitmap_source_set(IUnknown *iface, const BYTE *data, UINT32 data_size)
{
    struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)iface);
    struct bitmap_source_properties *props = (struct bitmap_source_properties *)(effect + 1);
    IUnknown *source;

    if (data_size != sizeof(source))
        return E_INVALIDARG;
    memcpy(&source, data, sizeof(source));
    if (source)
        IUnknown_AddRef(source);
    if (props->wic_bitmap_source)
        IUnknown_Release(props->wic_bitmap_source);
    props->wic_bitmap_source = source;
    return S_OK;
}

static HRESULT __stdcall bitmap_source_wic_bitmap_source_get(const IUnknown *iface, BYTE *data,
        UINT32 data_size, UINT32 *actual_size)
{
    struct d2d_effect_impl *effect = impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)iface);
    struct bitmap_source_properties *props = (struct bitmap_source_properties *)(effect + 1);

    if (actual_size)
        *actual_size = sizeof(props->wic_bitmap_source);
    if (!data || !data_size)
        return S_OK;
    if (data_size < sizeof(props->wic_bitmap_source))
        return E_NOT_SUFFICIENT_BUFFER;
    /* TODO: INFO_NEEDED whether reading this property adds a reference to the source */
    if (props->wic_bitmap_source)
        IUnknown_AddRef(props->wic_bitmap_source);
    memcpy(data, &props->wic_bitmap_source, sizeof(props->wic_bitmap_source));
    return S_OK;
}

EFFECT_PROPERTY_RW(bitmap_source, scale, VECTOR2)
EFFECT_PROPERTY_RW(bitmap_source, interpolation_mode, ENUM)
EFFECT_PROPERTY_RW(bitmap_source, enable_dpi_correction, BOOL)
EFFECT_PROPERTY_RW(bitmap_source, alpha_mode, ENUM)
EFFECT_PROPERTY_RW(bitmap_source, orientation, ENUM)

static const D2D1_PROPERTY_BINDING bitmap_source_bindings[] =
{
    { L"WicBitmapSource", BINDING_RW(bitmap_source, wic_bitmap_source) },
    { L"Scale", BINDING_RW(bitmap_source, scale) },
    { L"InterpolationMode", BINDING_RW(bitmap_source, interpolation_mode) },
    { L"EnableDPICorrection", BINDING_RW(bitmap_source, enable_dpi_correction) },
    { L"AlphaMode", BINDING_RW(bitmap_source, alpha_mode) },
    { L"Orientation", BINDING_RW(bitmap_source, orientation) },
};

static void bitmap_source_destroy(struct d2d_effect_impl *effect)
{
    struct bitmap_source_properties *props = (struct bitmap_source_properties *)(effect + 1);

    if (props->wic_bitmap_source)
        IUnknown_Release(props->wic_bitmap_source);
}

static HRESULT __stdcall bitmap_source_factory(IUnknown **effect)
{
    static const struct bitmap_source_properties properties =
    {
        .scale = { 1.0f, 1.0f },
        .interpolation_mode = D2D1_BITMAPSOURCE_INTERPOLATION_MODE_LINEAR,
        .alpha_mode = D2D1_BITMAPSOURCE_ALPHA_MODE_PREMULTIPLIED,
        .orientation = D2D1_BITMAPSOURCE_ORIENTATION_DEFAULT,
    };
    HRESULT hr = d2d_effect_create_impl(effect, &properties, sizeof(properties));

    if (SUCCEEDED(hr))
        impl_from_ID2D1EffectImpl((ID2D1EffectImpl *)*effect)->destroy = bitmap_source_destroy;
    return hr;
}

void d2d_effects_init_builtins(struct d2d_factory *factory)
{
    static const struct builtin_description
    {
        const CLSID *clsid;
        const WCHAR *description;
        PD2D1_EFFECT_FACTORY factory;
        const D2D1_PROPERTY_BINDING *bindings;
        UINT32 binding_count;
    }
    builtin_effects[] =
    {
#define X(name) name##_description, name##_factory
#define X2(name) name##_description, name##_factory, name##_bindings, ARRAY_SIZE(name##_bindings)
        { &CLSID_D2D12DAffineTransform, X2(_2d_affine_transform) },
        { &CLSID_D2D13DPerspectiveTransform, X2(_3d_perspective_transform) },
        { &CLSID_D2D1Composite, X2(composite) },
        { &CLSID_D2D1Crop, X2(crop) },
        { &CLSID_D2D1Shadow, X2(shadow) },
        { &CLSID_D2D1Grayscale, X(grayscale) },
        { &CLSID_D2D1ColorMatrix, X2(color_matrix) },
        { &CLSID_D2D1Flood, X2(flood) },
        { &CLSID_D2D1GaussianBlur, X2(gaussian_blur) },
        { &CLSID_D2D1PointSpecular, X2(point_specular) },
        { &CLSID_D2D1ArithmeticComposite, X2(arithmetic_composite) },
        { &CLSID_D2D1Blend, X2(blend) },
        { &CLSID_D2D1Brightness, X2(brightness) },
        { &CLSID_D2D1DirectionalBlur, X2(directional_blur) },
        { &CLSID_D2D1HueRotation, X2(hue_rotation) },
        { &CLSID_D2D1Saturation, X2(saturation) },
        { &CLSID_D2D1Scale, X2(scale) },
        { &CLSID_D2D1Histogram, X2(histogram) },
        { &CLSID_D2D1ColorManagement, X2(color_management) },
        { &CLSID_D2D1ConvolveMatrix, X2(convolve_matrix) },
        { &CLSID_D2D1Opacity, X2(opacity) },
        { &CLSID_D2D1Emboss, X2(emboss) },
        { &CLSID_D2D1Contrast, X2(contrast) },
        { &CLSID_D2D1AlphaMask, X(alpha_mask) },
        { &CLSID_D2D1Premultiply, X(premultiply) },
        { &CLSID_D2D1UnPremultiply, X(unpremultiply) },
        { &CLSID_D2D1WhiteLevelAdjustment, X2(white_level_adjustment) },
        { &CLSID_D2D1BitmapSource, X2(bitmap_source) },
#undef X2
#undef X
    };
    unsigned int i;
    HRESULT hr;

    for (i = 0; i < ARRAY_SIZE(builtin_effects); ++i)
    {
        const struct builtin_description *desc = &builtin_effects[i];

        if (FAILED(hr = d2d_factory_register_builtin_effect(factory, desc->clsid, desc->description,
                desc->bindings, desc->binding_count, desc->factory)))
        {
            WARN("Failed to register the effect %s, hr %#lx.\n", wine_dbgstr_guid(desc->clsid), hr);
        }
    }
}

/* Same syntax is used for value and default values. */
