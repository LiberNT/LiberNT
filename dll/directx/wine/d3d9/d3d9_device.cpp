/*
 * PROJECT:     LiberNT Direct3D 9
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IDirect3DDevice9 / IDirect3DDevice9Ex implementation over D3D11
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#include "d3d9_private.h"

/* ============================================================================
 * Helpers & Constants
 * ============================================================================ */

static const char g_UtilShaders[] =
"cbuffer UtilCB : register(b0) { float4 rectUV; float4 color; };\n"
"struct VSOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
"VSOut UtilVS(uint id : SV_VertexID) {\n"
"    VSOut o;\n"
"    float2 corner = float2((id & 1u) ? 1.0 : 0.0, (id & 2u) ? 1.0 : 0.0);\n"
"    o.pos = float4(corner.x * 2.0 - 1.0, 1.0 - corner.y * 2.0, color.w, 1.0);\n"
"    o.uv = lerp(rectUV.xy, rectUV.zw, corner);\n"
"    return o;\n"
"}\n"
"Texture2D srcTex : register(t0);\n"
"SamplerState srcSmp : register(s0);\n"
"float4 UtilBlitPS(VSOut i) : SV_Target { return srcTex.Sample(srcSmp, i.uv); }\n"
"float4 UtilSolidPS(VSOut i) : SV_Target { return float4(color.rgb, 1.0); }\n";

struct VSMiscCB
{
    float clipPlanes[6][4];
    float vpParams[4];
    float miscFlags[4];
    int ci[16][4];
    UINT cb[4][4];
};

struct PSMiscCB
{
    float alphaTest[4];
    float tfactor[4];
    float fogColor[4];
    UINT depthTexMask[4];
    int ci[16][4];
    UINT cb[4][4];
};

struct FFPLightGPU
{
    float posType[4];
    float dirRange[4];
    float diffuse[4];
    float ambient[4];
    float specular[4];
    float atten[4];
};

struct FFPVSCB
{
    float world[16];
    float view[16];
    float proj[16];
    float wvp[16];
    float worldInvT[16];
    float matDiffuse[4];
    float matAmbient[4];
    float matSpecular[4];
    float matEmissive[4];
    float globalAmbient[4];
    FFPLightGPU lights[8];
};

static void MatIdentity(D3DMATRIX &m)
{
    memset(&m, 0, sizeof(m));
    m._11 = m._22 = m._33 = m._44 = 1.0f;
}

static void MatMul(const float a[16], const float b[16], float out[16])
{
    float r[16];
    for (int i = 0; i < 4; ++i)
    {
        for (int j = 0; j < 4; ++j)
        {
            float s = 0.0f;
            for (int k = 0; k < 4; ++k)
                s += a[i * 4 + k] * b[k * 4 + j];
            r[i * 4 + j] = s;
        }
    }
    memcpy(out, r, sizeof(r));
}

static inline float BitsToFloat(DWORD d)
{
    float f;
    memcpy(&f, &d, sizeof(f));
    return f;
}

static inline void UnpackD3DColor(D3DCOLOR c, float out[4])
{
    out[0] = ((c >> 16) & 0xFFu) / 255.0f;
    out[1] = ((c >> 8) & 0xFFu) / 255.0f;
    out[2] = (c & 0xFFu) / 255.0f;
    out[3] = ((c >> 24) & 0xFFu) / 255.0f;
}

static D3D11_BLEND MapBlend(DWORD b, bool is_alpha)
{
    switch (b)
    {
        case D3DBLEND_ZERO:            return D3D11_BLEND_ZERO;
        case D3DBLEND_ONE:             return D3D11_BLEND_ONE;
        case D3DBLEND_SRCCOLOR:        return is_alpha ? D3D11_BLEND_SRC_ALPHA : D3D11_BLEND_SRC_COLOR;
        case D3DBLEND_INVSRCCOLOR:     return is_alpha ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC_COLOR;
        case D3DBLEND_SRCALPHA:        return D3D11_BLEND_SRC_ALPHA;
        case D3DBLEND_INVSRCALPHA:     return D3D11_BLEND_INV_SRC_ALPHA;
        case D3DBLEND_DESTALPHA:       return D3D11_BLEND_DEST_ALPHA;
        case D3DBLEND_INVDESTALPHA:    return D3D11_BLEND_INV_DEST_ALPHA;
        case D3DBLEND_DESTCOLOR:       return is_alpha ? D3D11_BLEND_DEST_ALPHA : D3D11_BLEND_DEST_COLOR;
        case D3DBLEND_INVDESTCOLOR:    return is_alpha ? D3D11_BLEND_INV_DEST_ALPHA : D3D11_BLEND_INV_DEST_COLOR;
        case D3DBLEND_SRCALPHASAT:     return D3D11_BLEND_SRC_ALPHA_SAT;
        case D3DBLEND_BLENDFACTOR:     return D3D11_BLEND_BLEND_FACTOR;
        case D3DBLEND_INVBLENDFACTOR:  return D3D11_BLEND_INV_BLEND_FACTOR;
        default:                       return D3D11_BLEND_ONE;
    }
}

static D3D11_BLEND_OP MapBlendOp(DWORD op)
{
    switch (op)
    {
        case D3DBLENDOP_ADD:         return D3D11_BLEND_OP_ADD;
        case D3DBLENDOP_SUBTRACT:    return D3D11_BLEND_OP_SUBTRACT;
        case D3DBLENDOP_REVSUBTRACT: return D3D11_BLEND_OP_REV_SUBTRACT;
        case D3DBLENDOP_MIN:         return D3D11_BLEND_OP_MIN;
        case D3DBLENDOP_MAX:         return D3D11_BLEND_OP_MAX;
        default:                     return D3D11_BLEND_OP_ADD;
    }
}

static D3D11_COMPARISON_FUNC MapCmp(DWORD c)
{
    switch (c)
    {
        case D3DCMP_NEVER:        return D3D11_COMPARISON_NEVER;
        case D3DCMP_LESS:         return D3D11_COMPARISON_LESS;
        case D3DCMP_EQUAL:        return D3D11_COMPARISON_EQUAL;
        case D3DCMP_LESSEQUAL:    return D3D11_COMPARISON_LESS_EQUAL;
        case D3DCMP_GREATER:      return D3D11_COMPARISON_GREATER;
        case D3DCMP_NOTEQUAL:     return D3D11_COMPARISON_NOT_EQUAL;
        case D3DCMP_GREATEREQUAL: return D3D11_COMPARISON_GREATER_EQUAL;
        case D3DCMP_ALWAYS:       return D3D11_COMPARISON_ALWAYS;
        default:                  return D3D11_COMPARISON_LESS_EQUAL;
    }
}

static D3D11_STENCIL_OP MapStencilOp(DWORD op)
{
    switch (op)
    {
        case D3DSTENCILOP_KEEP:    return D3D11_STENCIL_OP_KEEP;
        case D3DSTENCILOP_ZERO:    return D3D11_STENCIL_OP_ZERO;
        case D3DSTENCILOP_REPLACE: return D3D11_STENCIL_OP_REPLACE;
        case D3DSTENCILOP_INCRSAT: return D3D11_STENCIL_OP_INCR_SAT;
        case D3DSTENCILOP_DECRSAT: return D3D11_STENCIL_OP_DECR_SAT;
        case D3DSTENCILOP_INVERT:  return D3D11_STENCIL_OP_INVERT;
        case D3DSTENCILOP_INCR:    return D3D11_STENCIL_OP_INCR;
        case D3DSTENCILOP_DECR:    return D3D11_STENCIL_OP_DECR;
        default:                   return D3D11_STENCIL_OP_KEEP;
    }
}

static D3D11_TEXTURE_ADDRESS_MODE MapAddr(DWORD a)
{
    switch (a)
    {
        case D3DTADDRESS_WRAP:       return D3D11_TEXTURE_ADDRESS_WRAP;
        case D3DTADDRESS_MIRROR:     return D3D11_TEXTURE_ADDRESS_MIRROR;
        case D3DTADDRESS_CLAMP:      return D3D11_TEXTURE_ADDRESS_CLAMP;
        case D3DTADDRESS_BORDER:     return D3D11_TEXTURE_ADDRESS_BORDER;
        case D3DTADDRESS_MIRRORONCE: return D3D11_TEXTURE_ADDRESS_MIRROR_ONCE;
        default:                     return D3D11_TEXTURE_ADDRESS_WRAP;
    }
}

static const char *UsageSemantic(BYTE usage)
{
    switch (usage)
    {
        case D3DDECLUSAGE_POSITION:     return "POSITION";
        case D3DDECLUSAGE_BLENDWEIGHT:  return "BLENDWEIGHT";
        case D3DDECLUSAGE_BLENDINDICES: return "BLENDINDICES";
        case D3DDECLUSAGE_NORMAL:       return "NORMAL";
        case D3DDECLUSAGE_PSIZE:        return "PSIZE";
        case D3DDECLUSAGE_TEXCOORD:     return "TEXCOORD";
        case D3DDECLUSAGE_TANGENT:      return "TANGENT";
        case D3DDECLUSAGE_BINORMAL:     return "BINORMAL";
        case D3DDECLUSAGE_TESSFACTOR:   return "TESSFACTOR";
        case D3DDECLUSAGE_POSITIONT:    return "POSITIONT";
        case D3DDECLUSAGE_COLOR:        return "COLOR";
        case D3DDECLUSAGE_FOG:          return "FOG";
        case D3DDECLUSAGE_DEPTH:        return "DEPTH";
        case D3DDECLUSAGE_SAMPLE:       return "SAMPLE";
        default:                        return "TEXCOORD";
    }
}

/* ============================================================================
 * D3D9DeviceState
 * ============================================================================ */

void D3D9DeviceState::InitDefaults(UINT width, UINT height)
{
    ReleaseRefs();
    memset(this, 0, sizeof(*this));

    rs[D3DRS_ZENABLE] = D3DZB_TRUE;
    rs[D3DRS_FILLMODE] = D3DFILL_SOLID;
    rs[D3DRS_SHADEMODE] = D3DSHADE_GOURAUD;
    rs[D3DRS_ZWRITEENABLE] = TRUE;
    rs[D3DRS_ALPHATESTENABLE] = FALSE;
    rs[D3DRS_LASTPIXEL] = TRUE;
    rs[D3DRS_SRCBLEND] = D3DBLEND_ONE;
    rs[D3DRS_DESTBLEND] = D3DBLEND_ZERO;
    rs[D3DRS_CULLMODE] = D3DCULL_CCW;
    rs[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
    rs[D3DRS_ALPHAREF] = 0;
    rs[D3DRS_ALPHAFUNC] = D3DCMP_ALWAYS;
    rs[D3DRS_DITHERENABLE] = FALSE;
    rs[D3DRS_ALPHABLENDENABLE] = FALSE;
    rs[D3DRS_FOGENABLE] = FALSE;
    rs[D3DRS_SPECULARENABLE] = FALSE;
    rs[D3DRS_FOGCOLOR] = 0;
    rs[D3DRS_FOGTABLEMODE] = D3DFOG_NONE;
    rs[D3DRS_STENCILENABLE] = FALSE;
    rs[D3DRS_STENCILFAIL] = D3DSTENCILOP_KEEP;
    rs[D3DRS_STENCILZFAIL] = D3DSTENCILOP_KEEP;
    rs[D3DRS_STENCILPASS] = D3DSTENCILOP_KEEP;
    rs[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
    rs[D3DRS_STENCILREF] = 0;
    rs[D3DRS_STENCILMASK] = 0xFFFFFFFFu;
    rs[D3DRS_STENCILWRITEMASK] = 0xFFFFFFFFu;
    rs[D3DRS_TEXTUREFACTOR] = 0xFFFFFFFFu;
    rs[D3DRS_CLIPPING] = TRUE;
    rs[D3DRS_LIGHTING] = TRUE;
    rs[D3DRS_AMBIENT] = 0;
    rs[D3DRS_COLORVERTEX] = TRUE;
    rs[D3DRS_LOCALVIEWER] = TRUE;
    rs[D3DRS_DIFFUSEMATERIALSOURCE] = D3DMCS_COLOR1;
    rs[D3DRS_SPECULARMATERIALSOURCE] = D3DMCS_COLOR2;
    rs[D3DRS_AMBIENTMATERIALSOURCE] = D3DMCS_MATERIAL;
    rs[D3DRS_EMISSIVEMATERIALSOURCE] = D3DMCS_MATERIAL;
    rs[D3DRS_CLIPPLANEENABLE] = 0;
    rs[D3DRS_COLORWRITEENABLE] = 0xFu;
    rs[D3DRS_COLORWRITEENABLE1] = 0xFu;
    rs[D3DRS_COLORWRITEENABLE2] = 0xFu;
    rs[D3DRS_COLORWRITEENABLE3] = 0xFu;
    rs[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
    rs[D3DRS_SCISSORTESTENABLE] = FALSE;
    rs[D3DRS_SEPARATEALPHABLENDENABLE] = FALSE;
    rs[D3DRS_SRCBLENDALPHA] = D3DBLEND_ONE;
    rs[D3DRS_DESTBLENDALPHA] = D3DBLEND_ZERO;
    rs[D3DRS_BLENDOPALPHA] = D3DBLENDOP_ADD;
    rs[D3DRS_BLENDFACTOR] = 0xFFFFFFFFu;
    rs[D3DRS_CCW_STENCILFAIL] = D3DSTENCILOP_KEEP;
    rs[D3DRS_CCW_STENCILZFAIL] = D3DSTENCILOP_KEEP;
    rs[D3DRS_CCW_STENCILPASS] = D3DSTENCILOP_KEEP;
    rs[D3DRS_CCW_STENCILFUNC] = D3DCMP_ALWAYS;

    for (UINT s = 0; s < D3D9_MAX_TSS; ++s)
    {
        tss[s][D3DTSS_COLOROP] = (s == 0) ? D3DTOP_MODULATE : D3DTOP_DISABLE;
        tss[s][D3DTSS_COLORARG1] = D3DTA_TEXTURE;
        tss[s][D3DTSS_COLORARG2] = D3DTA_CURRENT;
        tss[s][D3DTSS_ALPHAOP] = (s == 0) ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
        tss[s][D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
        tss[s][D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
        tss[s][D3DTSS_TEXCOORDINDEX] = s;
        tss[s][D3DTSS_COLORARG0] = D3DTA_CURRENT;
        tss[s][D3DTSS_ALPHAARG0] = D3DTA_CURRENT;
        tss[s][D3DTSS_RESULTARG] = D3DTA_CURRENT;
        MatIdentity(tex_mat[s]);
    }
    for (UINT s = 0; s < D3D9_MAX_TEXTURES; ++s)
    {
        samp[s][D3DSAMP_ADDRESSU] = D3DTADDRESS_WRAP;
        samp[s][D3DSAMP_ADDRESSV] = D3DTADDRESS_WRAP;
        samp[s][D3DSAMP_ADDRESSW] = D3DTADDRESS_WRAP;
        samp[s][D3DSAMP_MAGFILTER] = D3DTEXF_POINT;
        samp[s][D3DSAMP_MINFILTER] = D3DTEXF_POINT;
        samp[s][D3DSAMP_MIPFILTER] = D3DTEXF_NONE;
        samp[s][D3DSAMP_MAXANISOTROPY] = 1;
    }
    for (UINT i = 0; i < 4; ++i)
        MatIdentity(world[i]);
    MatIdentity(view);
    MatIdentity(proj);
    material.Diffuse.r = material.Diffuse.g = material.Diffuse.b = material.Diffuse.a = 1.0f;
    viewport.X = 0;
    viewport.Y = 0;
    viewport.Width = width;
    viewport.Height = height;
    viewport.MinZ = 0.0f;
    viewport.MaxZ = 1.0f;
    scissor.left = 0;
    scissor.top = 0;
    scissor.right = (LONG)width;
    scissor.bottom = (LONG)height;
}

void D3D9DeviceState::ReleaseRefs()
{
    for (UINT i = 0; i < D3D9_MAX_TEXTURES; ++i) SafeRelease(textures[i]);
    for (UINT i = 0; i < D3D9_MAX_STREAMS; ++i) SafeRelease(streams[i].vb);
    SafeRelease(ib);
    SafeRelease(vdecl);
    SafeRelease(vs);
    SafeRelease(ps);
}

/* ============================================================================
 * D3D9Device Construction / Initialization / Cleanup
 * ============================================================================ */

D3D9Device::D3D9Device(D3D9Instance *d3d9, UINT adapter_idx, D3DDEVTYPE dev_type, HWND focus_hwnd, DWORD flags, BOOL is_ex)
    : m_ref(1), m_d3d9(d3d9), m_adapter_idx(adapter_idx), m_dev_type(dev_type),
      m_focus_hwnd(focus_hwnd), m_behavior_flags(flags), m_is_ex(is_ex),
      m_d3d11(NULL), m_ctx(NULL), m_implicit_swapchain(NULL), m_auto_ds(NULL), m_ds(NULL),
      m_recording_sb(NULL), m_in_scene(FALSE), m_show_cursor(FALSE), m_gpu_priority(0), m_max_frame_latency(3),
      m_ring_vb(NULL), m_ring_vb_size(0), m_ring_vb_pos(0), m_ring_ib(NULL), m_ring_ib_size(0), m_ring_ib_pos(0),
      m_cb_vs_f(NULL), m_cb_ps_f(NULL), m_cb_vs_misc(NULL), m_cb_ps_misc(NULL), m_cb_ffp_vs(NULL),
      m_util_vs(NULL), m_util_ps_blit(NULL), m_util_ps_solid(NULL), m_util_cb(NULL),
      m_util_samp_point(NULL), m_util_samp_linear(NULL), m_util_rast(NULL), m_util_blend_off(NULL), m_util_ds_off(NULL),
      m_dummy_tex2d(NULL), m_dummy_srv2d(NULL)
{
    InitializeCriticalSection(&m_cs);
    memset(m_rt, 0, sizeof(m_rt));
    memset(&m_state, 0, sizeof(m_state));
    for (UINT i = 0; i < 256; ++i)
        m_gamma_ramp.red[i] = m_gamma_ramp.green[i] = m_gamma_ramp.blue[i] = (WORD)(i * 257);
    if (m_d3d9) m_d3d9->AddRef();
}

D3D9Device::~D3D9Device()
{
    if (m_ctx) m_ctx->ClearState();
    m_state.ReleaseRefs();
    SafeRelease(m_recording_sb);
    for (UINT i = 0; i < D3D9_MAX_RT; ++i)
    {
        if (m_rt[i] && (!m_implicit_swapchain || m_rt[i] != m_implicit_swapchain->m_backbuffer))
            m_rt[i]->ReleaseIntRef();
        m_rt[i] = NULL;
    }
    if (m_ds && m_ds != m_auto_ds)
        m_ds->ReleaseIntRef();
    m_ds = NULL;
    delete m_auto_ds;
    delete m_implicit_swapchain;

    for (size_t i = 0; i < m_blend_cache.count; ++i) SafeRelease(m_blend_cache[i].obj);
    for (size_t i = 0; i < m_ds_cache.count; ++i) SafeRelease(m_ds_cache[i].obj);
    for (size_t i = 0; i < m_rast_cache.count; ++i) SafeRelease(m_rast_cache[i].obj);
    for (size_t i = 0; i < m_samp_cache.count; ++i) SafeRelease(m_samp_cache[i].obj);
    for (size_t i = 0; i < m_il_cache.count; ++i) SafeRelease(m_il_cache[i].obj);
    for (size_t i = 0; i < m_ffp_vs_cache.count; ++i) { SafeRelease(m_ffp_vs_cache[i].vs); SafeRelease(m_ffp_vs_cache[i].blob); }
    for (size_t i = 0; i < m_ffp_ps_cache.count; ++i) SafeRelease(m_ffp_ps_cache[i].ps);

    SafeRelease(m_ring_vb);
    SafeRelease(m_ring_ib);
    SafeRelease(m_cb_vs_f);
    SafeRelease(m_cb_ps_f);
    SafeRelease(m_cb_vs_misc);
    SafeRelease(m_cb_ps_misc);
    SafeRelease(m_cb_ffp_vs);
    SafeRelease(m_util_vs);
    SafeRelease(m_util_ps_blit);
    SafeRelease(m_util_ps_solid);
    SafeRelease(m_util_cb);
    SafeRelease(m_util_samp_point);
    SafeRelease(m_util_samp_linear);
    SafeRelease(m_util_rast);
    SafeRelease(m_util_blend_off);
    SafeRelease(m_util_ds_off);
    SafeRelease(m_dummy_srv2d);
    SafeRelease(m_dummy_tex2d);
    SafeRelease(m_ctx);
    SafeRelease(m_d3d11);
    SafeRelease(m_d3d9);
    DeleteCriticalSection(&m_cs);
}

HRESULT D3D9Device::InitUtilPipelines()
{
    auto makeCB = [&](UINT sz, ID3D11Buffer **out) -> HRESULT
    {
        D3D11_BUFFER_DESC bd = {};
        bd.ByteWidth = (sz + 15u) & ~15u;
        bd.Usage = D3D11_USAGE_DEFAULT;
        bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        return m_d3d11->CreateBuffer(&bd, NULL, out);
    };
    if (FAILED(makeCB(sizeof(m_state.vs_const_f), &m_cb_vs_f)) ||
        FAILED(makeCB(sizeof(m_state.ps_const_f), &m_cb_ps_f)) ||
        FAILED(makeCB(sizeof(VSMiscCB), &m_cb_vs_misc)) ||
        FAILED(makeCB(sizeof(PSMiscCB), &m_cb_ps_misc)) ||
        FAILED(makeCB(sizeof(FFPVSCB), &m_cb_ffp_vs)) ||
        FAILED(makeCB(32, &m_util_cb)))
        return E_OUTOFMEMORY;

    ID3DBlob *vsb = NULL, *psb1 = NULL, *psb2 = NULL;
    if (SUCCEEDED(D3D9CompileHLSL(g_UtilShaders, sizeof(g_UtilShaders) - 1, "UtilVS", "vs_4_0", &vsb)) && vsb)
    {
        m_d3d11->CreateVertexShader(vsb->GetBufferPointer(), vsb->GetBufferSize(), NULL, &m_util_vs);
        vsb->Release();
    }
    if (SUCCEEDED(D3D9CompileHLSL(g_UtilShaders, sizeof(g_UtilShaders) - 1, "UtilBlitPS", "ps_4_0", &psb1)) && psb1)
    {
        m_d3d11->CreatePixelShader(psb1->GetBufferPointer(), psb1->GetBufferSize(), NULL, &m_util_ps_blit);
        psb1->Release();
    }
    if (SUCCEEDED(D3D9CompileHLSL(g_UtilShaders, sizeof(g_UtilShaders) - 1, "UtilSolidPS", "ps_4_0", &psb2)) && psb2)
    {
        m_d3d11->CreatePixelShader(psb2->GetBufferPointer(), psb2->GetBufferSize(), NULL, &m_util_ps_solid);
        psb2->Release();
    }

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    m_d3d11->CreateSamplerState(&sd, &m_util_samp_point);
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    m_d3d11->CreateSamplerState(&sd, &m_util_samp_linear);

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    rd.ScissorEnable = TRUE;
    m_d3d11->CreateRasterizerState(&rd, &m_util_rast);

    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    m_d3d11->CreateBlendState(&bd, &m_util_blend_off);

    D3D11_DEPTH_STENCIL_DESC dsd = {};
    m_d3d11->CreateDepthStencilState(&dsd, &m_util_ds_off);

    /* 1x1 white dummy texture for unbound sampler slots */
    DWORD white = 0xFFFFFFFFu;
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = 1; td.Height = 1; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM; td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_IMMUTABLE; td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA init = {&white, 4, 0};
    if (SUCCEEDED(m_d3d11->CreateTexture2D(&td, &init, &m_dummy_tex2d)) && m_dummy_tex2d)
        m_d3d11->CreateShaderResourceView(m_dummy_tex2d, NULL, &m_dummy_srv2d);

    return D3D_OK;
}

HRESULT D3D9Device::Initialize(D3DPRESENT_PARAMETERS *pp)
{
    static const D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 };
    IDXGIAdapter1 *adapter = (m_adapter_idx < m_d3d9->m_adapters.count) ? m_d3d9->m_adapters[m_adapter_idx] : NULL;
    D3D_DRIVER_TYPE drv = adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
    if (m_dev_type == D3DDEVTYPE_REF || m_dev_type == D3DDEVTYPE_NULLREF)
    {
        adapter = NULL;
        drv = D3D_DRIVER_TYPE_WARP;
    }

    HRESULT hr = D3D11CreateDevice(adapter, drv, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                   levels, ARRAYSIZE(levels), D3D11_SDK_VERSION,
                                   &m_d3d11, NULL, &m_ctx);
    if (FAILED(hr) || !m_d3d11 || !m_ctx)
        return D3DERR_NOTAVAILABLE;

    if (FAILED(InitUtilPipelines()))
        return E_OUTOFMEMORY;

    m_implicit_swapchain = new (std::nothrow) D3D9SwapChain(this, *pp);
    if (!m_implicit_swapchain)
        return E_OUTOFMEMORY;
    hr = m_implicit_swapchain->Initialize(m_d3d9->m_factory);
    if (FAILED(hr))
        return hr;
    *pp = m_implicit_swapchain->m_pp;

    m_rt[0] = m_implicit_swapchain->m_backbuffer;

    if (pp->EnableAutoDepthStencil)
    {
        D3DFORMAT ds_fmt = pp->AutoDepthStencilFormat ? pp->AutoDepthStencilFormat : D3DFMT_D24S8;
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = pp->BackBufferWidth;
        td.Height = pp->BackBufferHeight;
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = D3D9FormatToDXGI(ds_fmt, true);
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        ID3D11Texture2D *ds_tex = NULL;
        if (SUCCEEDED(m_d3d11->CreateTexture2D(&td, NULL, &ds_tex)) && ds_tex)
        {
            D3DSURFACE_DESC sd = {};
            sd.Format = ds_fmt;
            sd.Type = D3DRTYPE_SURFACE;
            sd.Usage = D3DUSAGE_DEPTHSTENCIL;
            sd.Pool = D3DPOOL_DEFAULT;
            sd.Width = pp->BackBufferWidth;
            sd.Height = pp->BackBufferHeight;
            m_auto_ds = new (std::nothrow) D3D9Surface(this, (IDirect3DSwapChain9 *)m_implicit_swapchain, sd, ds_tex, 0, 0, TRUE);
            ds_tex->Release();
            m_ds = m_auto_ds;
        }
    }

    m_state.InitDefaults(pp->BackBufferWidth, pp->BackBufferHeight);
    m_state.rs[D3DRS_ZENABLE] = pp->EnableAutoDepthStencil ? D3DZB_TRUE : D3DZB_FALSE;
    BindRenderTargets();
    return D3D_OK;
}

/* ============================================================================
 * D3D11 Pipeline State Caches & Draw Preparation
 * ============================================================================ */

void D3D9Device::BindRenderTargets()
{
    ID3D11RenderTargetView *rtvs[D3D9_MAX_RT] = {};
    UINT count = 0;
    for (UINT i = 0; i < D3D9_MAX_RT; ++i)
    {
        if (m_rt[i])
        {
            rtvs[i] = m_rt[i]->GetRTV();
            if (rtvs[i])
            {
                UnbindSRVIfBoundAsRT(m_rt[i]->m_tex);
                count = i + 1;
            }
        }
    }
    ID3D11DepthStencilView *dsv = m_ds ? m_ds->GetDSV() : NULL;
    if (dsv)
        UnbindSRVIfBoundAsRT(m_ds->m_tex);
    m_ctx->OMSetRenderTargets(count, rtvs, dsv);
}

void D3D9Device::UnbindSRVIfBoundAsRT(ID3D11Resource *res)
{
    if (!res) return;
    ID3D11ShaderResourceView *nulls[16] = {};
    m_ctx->PSSetShaderResources(0, 16, nulls);
}

ID3D11BlendState *D3D9Device::GetBlendState()
{
    D3D11_BLEND_DESC d = {};
    d.IndependentBlendEnable = TRUE;
    for (UINT i = 0; i < D3D9_MAX_RT; ++i)
    {
        auto &rt = d.RenderTarget[i];
        rt.BlendEnable = m_state.rs[D3DRS_ALPHABLENDENABLE] ? TRUE : FALSE;
        rt.SrcBlend = MapBlend(m_state.rs[D3DRS_SRCBLEND], false);
        rt.DestBlend = MapBlend(m_state.rs[D3DRS_DESTBLEND], false);
        rt.BlendOp = MapBlendOp(m_state.rs[D3DRS_BLENDOP]);
        if (m_state.rs[D3DRS_SEPARATEALPHABLENDENABLE])
        {
            rt.SrcBlendAlpha = MapBlend(m_state.rs[D3DRS_SRCBLENDALPHA], true);
            rt.DestBlendAlpha = MapBlend(m_state.rs[D3DRS_DESTBLENDALPHA], true);
            rt.BlendOpAlpha = MapBlendOp(m_state.rs[D3DRS_BLENDOPALPHA]);
        }
        else
        {
            rt.SrcBlendAlpha = MapBlend(m_state.rs[D3DRS_SRCBLEND], true);
            rt.DestBlendAlpha = MapBlend(m_state.rs[D3DRS_DESTBLEND], true);
            rt.BlendOpAlpha = rt.BlendOp;
        }
        DWORD cw = (i == 0) ? m_state.rs[D3DRS_COLORWRITEENABLE] :
                   (i == 1) ? m_state.rs[D3DRS_COLORWRITEENABLE1] :
                   (i == 2) ? m_state.rs[D3DRS_COLORWRITEENABLE2] : m_state.rs[D3DRS_COLORWRITEENABLE3];
        rt.RenderTargetWriteMask = (UINT8)(cw & 0xFu);
    }
    for (size_t i = 0; i < m_blend_cache.count; ++i)
        if (memcmp(&m_blend_cache[i].desc, &d, sizeof(d)) == 0)
            return m_blend_cache[i].obj;
    ID3D11BlendState *obj = NULL;
    if (SUCCEEDED(m_d3d11->CreateBlendState(&d, &obj)) && obj)
        m_blend_cache.Push({d, obj});
    return obj;
}

ID3D11DepthStencilState *D3D9Device::GetDepthStencilState()
{
    D3D11_DEPTH_STENCIL_DESC d = {};
    d.DepthEnable = (m_state.rs[D3DRS_ZENABLE] != D3DZB_FALSE && m_ds != NULL) ? TRUE : FALSE;
    d.DepthWriteMask = m_state.rs[D3DRS_ZWRITEENABLE] ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO;
    d.DepthFunc = MapCmp(m_state.rs[D3DRS_ZFUNC]);
    d.StencilEnable = m_state.rs[D3DRS_STENCILENABLE] ? TRUE : FALSE;
    d.StencilReadMask = (UINT8)(m_state.rs[D3DRS_STENCILMASK] & 0xFFu);
    d.StencilWriteMask = (UINT8)(m_state.rs[D3DRS_STENCILWRITEMASK] & 0xFFu);
    d.FrontFace.StencilFailOp = MapStencilOp(m_state.rs[D3DRS_STENCILFAIL]);
    d.FrontFace.StencilDepthFailOp = MapStencilOp(m_state.rs[D3DRS_STENCILZFAIL]);
    d.FrontFace.StencilPassOp = MapStencilOp(m_state.rs[D3DRS_STENCILPASS]);
    d.FrontFace.StencilFunc = MapCmp(m_state.rs[D3DRS_STENCILFUNC]);
    if (m_state.rs[D3DRS_TWOSIDEDSTENCILMODE])
    {
        d.BackFace.StencilFailOp = MapStencilOp(m_state.rs[D3DRS_CCW_STENCILFAIL]);
        d.BackFace.StencilDepthFailOp = MapStencilOp(m_state.rs[D3DRS_CCW_STENCILZFAIL]);
        d.BackFace.StencilPassOp = MapStencilOp(m_state.rs[D3DRS_CCW_STENCILPASS]);
        d.BackFace.StencilFunc = MapCmp(m_state.rs[D3DRS_CCW_STENCILFUNC]);
    }
    else
    {
        d.BackFace = d.FrontFace;
    }
    for (size_t i = 0; i < m_ds_cache.count; ++i)
        if (memcmp(&m_ds_cache[i].desc, &d, sizeof(d)) == 0)
            return m_ds_cache[i].obj;
    ID3D11DepthStencilState *obj = NULL;
    if (SUCCEEDED(m_d3d11->CreateDepthStencilState(&d, &obj)) && obj)
        m_ds_cache.Push({d, obj});
    return obj;
}

ID3D11RasterizerState *D3D9Device::GetRasterizerState()
{
    D3D11_RASTERIZER_DESC d = {};
    d.FillMode = (m_state.rs[D3DRS_FILLMODE] == D3DFILL_WIREFRAME) ? D3D11_FILL_WIREFRAME : D3D11_FILL_SOLID;
    if (m_state.rs[D3DRS_CULLMODE] == D3DCULL_NONE) d.CullMode = D3D11_CULL_NONE;
    else if (m_state.rs[D3DRS_CULLMODE] == D3DCULL_CW) d.CullMode = D3D11_CULL_FRONT;
    else d.CullMode = D3D11_CULL_BACK;
    d.FrontCounterClockwise = FALSE;
    d.DepthClipEnable = TRUE;
    d.ScissorEnable = m_state.rs[D3DRS_SCISSORTESTENABLE] ? TRUE : FALSE;
    d.SlopeScaledDepthBias = BitsToFloat(m_state.rs[D3DRS_SLOPESCALEDEPTHBIAS]);
    d.DepthBias = (INT)(BitsToFloat(m_state.rs[D3DRS_DEPTHBIAS]) * 16777216.0f);
    for (size_t i = 0; i < m_rast_cache.count; ++i)
        if (memcmp(&m_rast_cache[i].desc, &d, sizeof(d)) == 0)
            return m_rast_cache[i].obj;
    ID3D11RasterizerState *obj = NULL;
    if (SUCCEEDED(m_d3d11->CreateRasterizerState(&d, &obj)) && obj)
        m_rast_cache.Push({d, obj});
    return obj;
}

ID3D11SamplerState *D3D9Device::GetSamplerState(UINT slot)
{
    D3D11_SAMPLER_DESC d = {};
    DWORD minf = m_state.samp[slot][D3DSAMP_MINFILTER];
    DWORD magf = m_state.samp[slot][D3DSAMP_MAGFILTER];
    DWORD mipf = m_state.samp[slot][D3DSAMP_MIPFILTER];
    if (minf == D3DTEXF_ANISOTROPIC || magf == D3DTEXF_ANISOTROPIC)
    {
        d.Filter = D3D11_FILTER_ANISOTROPIC;
        d.MaxAnisotropy = m_state.samp[slot][D3DSAMP_MAXANISOTROPY];
        if (d.MaxAnisotropy < 1) d.MaxAnisotropy = 1;
        if (d.MaxAnisotropy > 16) d.MaxAnisotropy = 16;
    }
    else
    {
        bool minL = (minf >= D3DTEXF_LINEAR);
        bool magL = (magf >= D3DTEXF_LINEAR);
        bool mipL = (mipf >= D3DTEXF_LINEAR);
        if (!minL && !magL && !mipL) d.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
        else if (!minL && !magL && mipL) d.Filter = D3D11_FILTER_MIN_MAG_POINT_MIP_LINEAR;
        else if (!minL && magL && !mipL) d.Filter = D3D11_FILTER_MIN_POINT_MAG_LINEAR_MIP_POINT;
        else if (!minL && magL && mipL) d.Filter = D3D11_FILTER_MIN_POINT_MAG_MIP_LINEAR;
        else if (minL && !magL && !mipL) d.Filter = D3D11_FILTER_MIN_LINEAR_MAG_MIP_POINT;
        else if (minL && !magL && mipL) d.Filter = D3D11_FILTER_MIN_LINEAR_MAG_POINT_MIP_LINEAR;
        else if (minL && magL && !mipL) d.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        else d.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    }
    d.AddressU = MapAddr(m_state.samp[slot][D3DSAMP_ADDRESSU]);
    d.AddressV = MapAddr(m_state.samp[slot][D3DSAMP_ADDRESSV]);
    d.AddressW = MapAddr(m_state.samp[slot][D3DSAMP_ADDRESSW]);
    d.MipLODBias = BitsToFloat(m_state.samp[slot][D3DSAMP_MIPMAPLODBIAS]);
    d.ComparisonFunc = D3D11_COMPARISON_NEVER;
    UnpackD3DColor(m_state.samp[slot][D3DSAMP_BORDERCOLOR], d.BorderColor);
    d.MinLOD = (float)m_state.samp[slot][D3DSAMP_MAXMIPLEVEL];
    d.MaxLOD = (mipf == D3DTEXF_NONE) ? d.MinLOD : D3D11_FLOAT32_MAX;

    for (size_t i = 0; i < m_samp_cache.count; ++i)
        if (memcmp(&m_samp_cache[i].desc, &d, sizeof(d)) == 0)
            return m_samp_cache[i].obj;
    ID3D11SamplerState *obj = NULL;
    if (SUCCEEDED(m_d3d11->CreateSamplerState(&d, &obj)) && obj)
        m_samp_cache.Push({d, obj});
    return obj;
}

ID3D11InputLayout *D3D9Device::GetInputLayout(const D3DVERTEXELEMENT9 *elems, UINT elem_count, ID3DBlob *vs_blob)
{
    if (!elems || elem_count == 0 || !vs_blob)
        return NULL;
    uint64_t h = (uint64_t)(uintptr_t)vs_blob ^ 0x9e3779b97f4a7c15ULL;
    for (UINT i = 0; i < elem_count; ++i)
    {
        uint64_t v = ((uint64_t)elems[i].Stream << 48) | ((uint64_t)elems[i].Offset << 32) |
                     ((uint64_t)elems[i].Type << 24) | ((uint64_t)elems[i].Usage << 8) | elems[i].UsageIndex;
        h = (h * 1099511628211ULL) ^ v;
    }
    for (size_t i = 0; i < m_il_cache.count; ++i)
        if (m_il_cache[i].hash == h)
            return m_il_cache[i].obj;

    D3D11_INPUT_ELEMENT_DESC descs[32];
    UINT n = 0;
    for (UINT i = 0; i < elem_count && n < 32; ++i)
    {
        if (elems[i].Stream == 0xFF || elems[i].Type == D3DDECLTYPE_UNUSED)
            break;
        descs[n].SemanticName = UsageSemantic(elems[i].Usage);
        descs[n].SemanticIndex = elems[i].UsageIndex;
        descs[n].Format = D3D9DeclTypeToDXGI(elems[i].Type);
        descs[n].InputSlot = elems[i].Stream;
        descs[n].AlignedByteOffset = elems[i].Offset;
        bool instanced = (elems[i].Stream < D3D9_MAX_STREAMS) && ((m_state.streams[elems[i].Stream].freq & D3DSTREAMSOURCE_INSTANCEDATA) != 0);
        descs[n].InputSlotClass = instanced ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA;
        descs[n].InstanceDataStepRate = instanced ? 1 : 0;
        n++;
    }
    ID3D11InputLayout *il = NULL;
    if (n > 0 && SUCCEEDED(m_d3d11->CreateInputLayout(descs, n, vs_blob->GetBufferPointer(), vs_blob->GetBufferSize(), &il)) && il)
        m_il_cache.Push({h, il});
    return il;
}

static UINT CalcVertexCount(D3DPRIMITIVETYPE pt, UINT prim_count)
{
    switch (pt)
    {
        case D3DPT_POINTLIST:     return prim_count;
        case D3DPT_LINELIST:      return prim_count * 2;
        case D3DPT_LINESTRIP:     return prim_count + 1;
        case D3DPT_TRIANGLELIST:  return prim_count * 3;
        case D3DPT_TRIANGLESTRIP: return prim_count + 2;
        case D3DPT_TRIANGLEFAN:   return prim_count + 2;
        default:                  return 0;
    }
}

static D3D11_PRIMITIVE_TOPOLOGY MapTopology(D3DPRIMITIVETYPE pt)
{
    switch (pt)
    {
        case D3DPT_POINTLIST:     return D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;
        case D3DPT_LINELIST:      return D3D11_PRIMITIVE_TOPOLOGY_LINELIST;
        case D3DPT_LINESTRIP:     return D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP;
        case D3DPT_TRIANGLELIST:  return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        case D3DPT_TRIANGLESTRIP: return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP;
        case D3DPT_TRIANGLEFAN:   return D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
        default:                  return D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    }
}

bool D3D9Device::PrepareDraw(bool is_up, const void *up_vb, UINT up_vb_bytes, UINT up_stride,
                             const void *up_ib, UINT up_ib_bytes, D3DFORMAT up_ib_fmt,
                             D3DPRIMITIVETYPE prim_type, UINT prim_count,
                             UINT *out_count, UINT *out_vb_offset, UINT *out_ib_offset,
                             ID3D11Buffer **out_ib_buf, DXGI_FORMAT *out_ib_dxgi)
{
    if (prim_count == 0)
        return false;
    UINT vcount = CalcVertexCount(prim_type, prim_count);
    if (vcount == 0)
        return false;
    *out_count = vcount;
    *out_vb_offset = 0;
    *out_ib_offset = 0;
    *out_ib_buf = NULL;
    *out_ib_dxgi = DXGI_FORMAT_R16_UINT;

    /* 1. Determine vertex elements */
    D3DVERTEXELEMENT9 elems[32];
    UINT elem_count = 0;
    if (m_state.vdecl && m_state.vdecl->m_elements.count > 0)
    {
        for (size_t i = 0; i < m_state.vdecl->m_elements.count && elem_count < 31; ++i)
        {
            if (m_state.vdecl->m_elements[i].Stream == 0xFF) break;
            elems[elem_count++] = m_state.vdecl->m_elements[i];
        }
    }
    else if (m_state.fvf != 0)
    {
        elem_count = D3D9FVFToElements(m_state.fvf, elems);
    }
    if (elem_count == 0)
        return false;

    /* 2. Select/Compile VS and PS */
    ID3D11VertexShader *d11_vs = NULL;
    ID3DBlob *vs_blob = NULL;
    if (m_state.vs)
    {
        d11_vs = m_state.vs->m_vs;
        vs_blob = m_state.vs->m_bytecode;
    }
    else
    {
        D3D9FFPVSKey key = {};
        for (UINT i = 0; i < elem_count; ++i)
        {
            if (elems[i].Usage == D3DDECLUSAGE_POSITIONT) key.has_pos_rhw = 1;
            else if (elems[i].Usage == D3DDECLUSAGE_NORMAL) key.has_normal = 1;
            else if (elems[i].Usage == D3DDECLUSAGE_COLOR && elems[i].UsageIndex == 0) key.has_diffuse = 1;
            else if (elems[i].Usage == D3DDECLUSAGE_COLOR && elems[i].UsageIndex == 1) key.has_specular = 1;
            else if (elems[i].Usage == D3DDECLUSAGE_TEXCOORD && elems[i].UsageIndex < 8)
            {
                if (elems[i].UsageIndex + 1 > key.tex_count)
                    key.tex_count = elems[i].UsageIndex + 1;
            }
        }
        key.lighting = m_state.rs[D3DRS_LIGHTING] ? 1 : 0;
        key.color_vertex = m_state.rs[D3DRS_COLORVERTEX] ? 1 : 0;
        for (UINT l = 0; l < D3D9_MAX_LIGHTS; ++l)
            if (m_state.lights[l].enabled) key.light_mask |= (uint8_t)(1u << l);

        for (size_t i = 0; i < m_ffp_vs_cache.count; ++i)
        {
            if (m_ffp_vs_cache[i].key == key)
            {
                d11_vs = m_ffp_vs_cache[i].vs;
                vs_blob = m_ffp_vs_cache[i].blob;
                break;
            }
        }
        if (!d11_vs)
        {
            if (SUCCEEDED(D3D9CompileFFPVS(key, m_d3d11, &d11_vs, &vs_blob)) && d11_vs && vs_blob)
                m_ffp_vs_cache.Push({key, d11_vs, vs_blob});
        }
    }

    ID3D11PixelShader *d11_ps = NULL;
    if (m_state.ps)
    {
        d11_ps = m_state.ps->m_ps;
    }
    else
    {
        D3D9FFPPSKey key = {};
        for (UINT s = 0; s < D3D9_MAX_TSS; ++s)
        {
            if (m_state.tss[s][D3DTSS_COLOROP] == D3DTOP_DISABLE)
                break;
            key.stage_count = (uint8_t)(s + 1);
            key.stage[s].color_op = (uint8_t)m_state.tss[s][D3DTSS_COLOROP];
            key.stage[s].color_arg1 = (uint8_t)m_state.tss[s][D3DTSS_COLORARG1];
            key.stage[s].color_arg2 = (uint8_t)m_state.tss[s][D3DTSS_COLORARG2];
            key.stage[s].color_arg0 = (uint8_t)m_state.tss[s][D3DTSS_COLORARG0];
            key.stage[s].alpha_op = (uint8_t)m_state.tss[s][D3DTSS_ALPHAOP];
            key.stage[s].alpha_arg1 = (uint8_t)m_state.tss[s][D3DTSS_ALPHAARG1];
            key.stage[s].alpha_arg2 = (uint8_t)m_state.tss[s][D3DTSS_ALPHAARG2];
            key.stage[s].alpha_arg0 = (uint8_t)m_state.tss[s][D3DTSS_ALPHAARG0];
            key.stage[s].tex_coord_idx = (uint8_t)(m_state.tss[s][D3DTSS_TEXCOORDINDEX] & 7u);
            if (m_state.textures[s])
            {
                key.tex_bound_mask |= (uint8_t)(1u << s);
                D3DRESOURCETYPE rt = m_state.textures[s]->GetType();
                if (rt == D3DRTYPE_CUBETEXTURE) key.stage[s].is_cube = 1;
                else if (rt == D3DRTYPE_VOLUMETEXTURE) key.stage[s].is_vol = 1;
            }
        }
        for (size_t i = 0; i < m_ffp_ps_cache.count; ++i)
        {
            if (m_ffp_ps_cache[i].key == key)
            {
                d11_ps = m_ffp_ps_cache[i].ps;
                break;
            }
        }
        if (!d11_ps)
        {
            if (SUCCEEDED(D3D9CompileFFPPS(key, m_d3d11, &d11_ps)) && d11_ps)
                m_ffp_ps_cache.Push({key, d11_ps});
        }
    }

    if (!d11_vs || !vs_blob || !d11_ps)
        return false;

    ID3D11InputLayout *il = GetInputLayout(elems, elem_count, vs_blob);
    if (!il)
        return false;

    /* 3. Upload constants */
    VSMiscCB vs_misc = {};
    memcpy(vs_misc.clipPlanes, m_state.clip_planes, sizeof(vs_misc.clipPlanes));
    vs_misc.vpParams[0] = m_state.viewport.Width ? (1.0f / (float)m_state.viewport.Width) : 1.0f;
    vs_misc.vpParams[1] = m_state.viewport.Height ? (1.0f / (float)m_state.viewport.Height) : 1.0f;
    vs_misc.vpParams[2] = (float)m_state.viewport.X;
    vs_misc.vpParams[3] = (float)m_state.viewport.Y;
    vs_misc.miscFlags[0] = (float)(m_state.rs[D3DRS_CLIPPLANEENABLE] & 0x3Fu);
    memcpy(vs_misc.ci, m_state.vs_const_i, sizeof(vs_misc.ci));
    for (UINT i = 0; i < 16; ++i) vs_misc.cb[i / 4][i % 4] = m_state.vs_const_b[i] ? 1u : 0u;

    m_ctx->UpdateSubresource(m_cb_vs_f, 0, NULL, m_state.vs_const_f, 0, 0);
    m_ctx->UpdateSubresource(m_cb_vs_misc, 0, NULL, &vs_misc, 0, 0);

    if (!m_state.vs)
    {
        FFPVSCB ffp = {};
        float wv[16];
        memcpy(ffp.world, &m_state.world[0], 64);
        memcpy(ffp.view, &m_state.view, 64);
        memcpy(ffp.proj, &m_state.proj, 64);
        MatMul(ffp.world, ffp.view, wv);
        MatMul(wv, ffp.proj, ffp.wvp);
        memcpy(ffp.worldInvT, ffp.world, 64);
        memcpy(ffp.matDiffuse, &m_state.material.Diffuse, 16);
        memcpy(ffp.matAmbient, &m_state.material.Ambient, 16);
        memcpy(ffp.matSpecular, &m_state.material.Specular, 16);
        memcpy(ffp.matEmissive, &m_state.material.Emissive, 16);
        UnpackD3DColor(m_state.rs[D3DRS_AMBIENT], ffp.globalAmbient);
        ffp.globalAmbient[3] = m_state.material.Power;
        for (UINT l = 0; l < D3D9_MAX_LIGHTS; ++l)
        {
            const D3DLIGHT9 &L = m_state.lights[l].light;
            ffp.lights[l].posType[0] = L.Position.x;
            ffp.lights[l].posType[1] = L.Position.y;
            ffp.lights[l].posType[2] = L.Position.z;
            ffp.lights[l].posType[3] = (float)L.Type;
            ffp.lights[l].dirRange[0] = L.Direction.x;
            ffp.lights[l].dirRange[1] = L.Direction.y;
            ffp.lights[l].dirRange[2] = L.Direction.z;
            ffp.lights[l].dirRange[3] = L.Range;
            memcpy(ffp.lights[l].diffuse, &L.Diffuse, 16);
            memcpy(ffp.lights[l].ambient, &L.Ambient, 16);
            memcpy(ffp.lights[l].specular, &L.Specular, 16);
            ffp.lights[l].atten[0] = L.Attenuation0;
            ffp.lights[l].atten[1] = L.Attenuation1;
            ffp.lights[l].atten[2] = L.Attenuation2;
        }
        m_ctx->UpdateSubresource(m_cb_ffp_vs, 0, NULL, &ffp, 0, 0);
    }

    /* 4. Bind render targets first, then collect textures & depthTexMask */
    BindRenderTargets();

    ID3D11ShaderResourceView *ps_srvs_2d[16];
    ID3D11ShaderResourceView *ps_srvs_cube[8] = {};
    ID3D11ShaderResourceView *ps_srvs_3d[4] = {};
    ID3D11SamplerState *ps_smps[16];
    UINT depth_mask = 0;

    for (UINT s = 0; s < 16; ++s)
    {
        ps_srvs_2d[s] = m_dummy_srv2d;
        ps_smps[s] = GetSamplerState(s);
        IDirect3DBaseTexture9 *bt = m_state.textures[s];
        if (!bt) continue;
        D3DRESOURCETYPE rt = bt->GetType();
        if (rt == D3DRTYPE_TEXTURE)
        {
            D3D9Texture *t = (D3D9Texture *)bt;
            ID3D11ShaderResourceView *srv = t->GetSRV();
            if (srv) ps_srvs_2d[s] = srv;
            if (D3D9FormatIsDepthStencil(t->m_format))
                depth_mask |= (1u << s);
        }
        else if (rt == D3DRTYPE_CUBETEXTURE && s < 8)
        {
            ps_srvs_cube[s] = ((D3D9CubeTexture *)bt)->GetSRV();
        }
        else if (rt == D3DRTYPE_VOLUMETEXTURE && s < 4)
        {
            ps_srvs_3d[s] = ((D3D9VolumeTexture *)bt)->GetSRV();
        }
    }

    PSMiscCB ps_misc = {};
    ps_misc.alphaTest[0] = m_state.rs[D3DRS_ALPHATESTENABLE] ? 1.0f : 0.0f;
    ps_misc.alphaTest[1] = (float)m_state.rs[D3DRS_ALPHAFUNC];
    ps_misc.alphaTest[2] = (float)(m_state.rs[D3DRS_ALPHAREF] & 0xFFu);
    UnpackD3DColor(m_state.rs[D3DRS_TEXTUREFACTOR], ps_misc.tfactor);
    UnpackD3DColor(m_state.rs[D3DRS_FOGCOLOR], ps_misc.fogColor);
    ps_misc.fogColor[3] = m_state.rs[D3DRS_FOGENABLE] ? 1.0f : 0.0f;
    ps_misc.depthTexMask[0] = depth_mask;
    memcpy(ps_misc.ci, m_state.ps_const_i, sizeof(ps_misc.ci));
    for (UINT i = 0; i < 16; ++i) ps_misc.cb[i / 4][i % 4] = m_state.ps_const_b[i] ? 1u : 0u;

    m_ctx->UpdateSubresource(m_cb_ps_f, 0, NULL, m_state.ps_const_f, 0, 0);
    m_ctx->UpdateSubresource(m_cb_ps_misc, 0, NULL, &ps_misc, 0, 0);

    ID3D11Buffer *vs_cbs[3] = { m_cb_vs_f, m_cb_vs_misc, m_cb_ffp_vs };
    ID3D11Buffer *ps_cbs[2] = { m_cb_ps_f, m_cb_ps_misc };
    m_ctx->VSSetConstantBuffers(0, 3, vs_cbs);
    m_ctx->PSSetConstantBuffers(0, 2, ps_cbs);
    m_ctx->VSSetShader(d11_vs, NULL, 0);
    m_ctx->PSSetShader(d11_ps, NULL, 0);
    m_ctx->PSSetShaderResources(0, 16, ps_srvs_2d);
    m_ctx->PSSetShaderResources(16, 8, ps_srvs_cube);
    m_ctx->PSSetShaderResources(24, 4, ps_srvs_3d);
    m_ctx->PSSetSamplers(0, 16, ps_smps);

    /* Vertex texture samplers (D3DVERTEXTEXTURESAMPLER0..3 -> slots 16..19) */
    ID3D11ShaderResourceView *vs_srvs[4];
    ID3D11SamplerState *vs_smps[4];
    for (UINT s = 0; s < 4; ++s)
    {
        vs_srvs[s] = m_dummy_srv2d;
        vs_smps[s] = GetSamplerState(16 + s);
        if (m_state.textures[16 + s] && m_state.textures[16 + s]->GetType() == D3DRTYPE_TEXTURE)
        {
            ID3D11ShaderResourceView *srv = ((D3D9Texture *)m_state.textures[16 + s])->GetSRV();
            if (srv) vs_srvs[s] = srv;
        }
    }
    m_ctx->VSSetShaderResources(0, 4, vs_srvs);
    m_ctx->VSSetSamplers(0, 4, vs_smps);

    /* 5. Pipeline states, viewport, scissor */
    float bf[4];
    UnpackD3DColor(m_state.rs[D3DRS_BLENDFACTOR], bf);
    m_ctx->OMSetBlendState(GetBlendState(), bf, 0xFFFFFFFFu);
    m_ctx->OMSetDepthStencilState(GetDepthStencilState(), m_state.rs[D3DRS_STENCILREF] & 0xFFu);
    m_ctx->RSSetState(GetRasterizerState());

    D3D11_VIEWPORT vp = {
        (float)m_state.viewport.X, (float)m_state.viewport.Y,
        (float)m_state.viewport.Width, (float)m_state.viewport.Height,
        m_state.viewport.MinZ, m_state.viewport.MaxZ
    };
    m_ctx->RSSetViewports(1, &vp);
    if (m_state.rs[D3DRS_SCISSORTESTENABLE])
        m_ctx->RSSetScissorRects(1, &m_state.scissor);

    m_ctx->IASetInputLayout(il);
    m_ctx->IASetPrimitiveTopology(MapTopology(prim_type));

    /* 6. Vertex buffers (ring buffer for UP, stream sources otherwise) */
    if (is_up)
    {
        if (!up_vb || up_vb_bytes == 0)
            return false;
        if (!m_ring_vb || m_ring_vb_size < up_vb_bytes)
        {
            SafeRelease(m_ring_vb);
            m_ring_vb_size = (up_vb_bytes < 262144u) ? 262144u : (up_vb_bytes * 2u);
            D3D11_BUFFER_DESC bd = {};
            bd.ByteWidth = m_ring_vb_size;
            bd.Usage = D3D11_USAGE_DYNAMIC;
            bd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
            bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(m_d3d11->CreateBuffer(&bd, NULL, &m_ring_vb)))
                return false;
            m_ring_vb_pos = 0;
        }
        D3D11_MAP map_type = D3D11_MAP_WRITE_NO_OVERWRITE;
        if (m_ring_vb_pos + up_vb_bytes > m_ring_vb_size)
        {
            m_ring_vb_pos = 0;
            map_type = D3D11_MAP_WRITE_DISCARD;
        }
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(m_ctx->Map(m_ring_vb, 0, map_type, 0, &mapped)))
            return false;
        memcpy((BYTE *)mapped.pData + m_ring_vb_pos, up_vb, up_vb_bytes);
        m_ctx->Unmap(m_ring_vb, 0);
        UINT off = m_ring_vb_pos;
        m_ring_vb_pos = (m_ring_vb_pos + up_vb_bytes + 15u) & ~15u;
        m_ctx->IASetVertexBuffers(0, 1, &m_ring_vb, &up_stride, &off);
    }
    else
    {
        ID3D11Buffer *vbs[D3D9_MAX_STREAMS] = {};
        UINT strides[D3D9_MAX_STREAMS] = {};
        UINT offsets[D3D9_MAX_STREAMS] = {};
        UINT max_stream = 0;
        for (UINT i = 0; i < D3D9_MAX_STREAMS; ++i)
        {
            if (m_state.streams[i].vb)
            {
                vbs[i] = m_state.streams[i].vb->GetBuffer();
                strides[i] = m_state.streams[i].stride;
                offsets[i] = m_state.streams[i].offset;
                max_stream = i + 1;
            }
        }
        if (max_stream == 0)
            return false;
        m_ctx->IASetVertexBuffers(0, max_stream, vbs, strides, offsets);
    }

    /* 7. Optional UP index buffer upload */
    if (up_ib && up_ib_bytes > 0)
    {
        if (!m_ring_ib || m_ring_ib_size < up_ib_bytes)
        {
            SafeRelease(m_ring_ib);
            m_ring_ib_size = (up_ib_bytes < 131072u) ? 131072u : (up_ib_bytes * 2u);
            D3D11_BUFFER_DESC bd = {};
            bd.ByteWidth = m_ring_ib_size;
            bd.Usage = D3D11_USAGE_DYNAMIC;
            bd.BindFlags = D3D11_BIND_INDEX_BUFFER;
            bd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (FAILED(m_d3d11->CreateBuffer(&bd, NULL, &m_ring_ib)))
                return false;
            m_ring_ib_pos = 0;
        }
        D3D11_MAP map_type = D3D11_MAP_WRITE_NO_OVERWRITE;
        if (m_ring_ib_pos + up_ib_bytes > m_ring_ib_size)
        {
            m_ring_ib_pos = 0;
            map_type = D3D11_MAP_WRITE_DISCARD;
        }
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(m_ctx->Map(m_ring_ib, 0, map_type, 0, &mapped)))
            return false;
        memcpy((BYTE *)mapped.pData + m_ring_ib_pos, up_ib, up_ib_bytes);
        m_ctx->Unmap(m_ring_ib, 0);
        *out_ib_buf = m_ring_ib;
        *out_ib_offset = m_ring_ib_pos;
        *out_ib_dxgi = (up_ib_fmt == D3DFMT_INDEX32) ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
        m_ring_ib_pos = (m_ring_ib_pos + up_ib_bytes + 15u) & ~15u;
    }

    /* Mark active RTs/DS as GPU-dirty */
    for (UINT i = 0; i < D3D9_MAX_RT; ++i)
        if (m_rt[i]) m_rt[i]->m_gpu_dirty = TRUE;
    if (m_ds) m_ds->m_gpu_dirty = TRUE;
    return true;
}

HRESULT D3D9Device::BlitSurfaceToSurface(D3D9Surface *src, const RECT *src_rc, D3D9Surface *dst, const RECT *dst_rc, D3DTEXTUREFILTERTYPE filter)
{
    if (!src || !dst) return D3DERR_INVALIDCALL;
    if (src->m_cpu_dirty) src->UploadSysMemToGPU();

    RECT sr = src_rc ? *src_rc : RECT{0, 0, (LONG)src->m_desc.Width, (LONG)src->m_desc.Height};
    RECT dr = dst_rc ? *dst_rc : RECT{0, 0, (LONG)dst->m_desc.Width, (LONG)dst->m_desc.Height};

    /* Fast path: same format & size, GPU-to-GPU CopySubresourceRegion */
    if (src->m_tex && dst->m_tex && src->m_desc.Format == dst->m_desc.Format &&
        (sr.right - sr.left) == (dr.right - dr.left) && (sr.bottom - sr.top) == (dr.bottom - dr.top))
    {
        D3D11_BOX box = {(UINT)sr.left, (UINT)sr.top, 0, (UINT)sr.right, (UINT)sr.bottom, 1};
        m_ctx->CopySubresourceRegion(dst->m_tex, dst->m_subresource, (UINT)dr.left, (UINT)dr.top, 0,
                                     src->m_tex, src->m_subresource, &box);
        dst->m_gpu_dirty = TRUE;
        dst->m_cpu_dirty = FALSE;
        return D3D_OK;
    }

    ID3D11ShaderResourceView *srv = src->GetSRV();
    ID3D11RenderTargetView *rtv = dst->GetRTV();
    if (srv && rtv && m_util_vs && m_util_ps_blit)
    {
        float cb_data[8] = {
            (float)sr.left / (float)src->m_desc.Width,
            (float)sr.top / (float)src->m_desc.Height,
            (float)sr.right / (float)src->m_desc.Width,
            (float)sr.bottom / (float)src->m_desc.Height,
            1.0f, 1.0f, 1.0f, 0.0f
        };
        m_ctx->UpdateSubresource(m_util_cb, 0, NULL, cb_data, 0, 0);
        ID3D11ShaderResourceView *null_srvs[16] = {};
        m_ctx->PSSetShaderResources(0, 16, null_srvs);
        m_ctx->OMSetRenderTargets(1, &rtv, NULL);
        m_ctx->OMSetBlendState(m_util_blend_off, NULL, 0xFFFFFFFFu);
        m_ctx->OMSetDepthStencilState(m_util_ds_off, 0);
        m_ctx->RSSetState(m_util_rast);
        D3D11_VIEWPORT vp = {(float)dr.left, (float)dr.top, (float)(dr.right - dr.left), (float)(dr.bottom - dr.top), 0.0f, 1.0f};
        m_ctx->RSSetViewports(1, &vp);
        m_ctx->RSSetScissorRects(1, &dr);
        m_ctx->IASetInputLayout(NULL);
        m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        m_ctx->VSSetShader(m_util_vs, NULL, 0);
        m_ctx->VSSetConstantBuffers(0, 1, &m_util_cb);
        m_ctx->PSSetShader(m_util_ps_blit, NULL, 0);
        m_ctx->PSSetConstantBuffers(0, 1, &m_util_cb);
        m_ctx->PSSetShaderResources(0, 1, &srv);
        ID3D11SamplerState *smp = (filter == D3DTEXF_LINEAR) ? m_util_samp_linear : m_util_samp_point;
        m_ctx->PSSetSamplers(0, 1, &smp);
        m_ctx->Draw(4, 0);
        m_ctx->PSSetShaderResources(0, 1, null_srvs);
        dst->m_gpu_dirty = TRUE;
        dst->m_cpu_dirty = FALSE;
        return D3D_OK;
    }

    /* CPU fallback copy */
    D3DLOCKED_RECT lr_src = {}, lr_dst = {};
    if (SUCCEEDED(src->LockRect(&lr_src, &sr, D3DLOCK_READONLY)))
    {
        if (SUCCEEDED(dst->LockRect(&lr_dst, &dr, 0)))
        {
            UINT w = (UINT)(sr.right - sr.left);
            UINT h = (UINT)(sr.bottom - sr.top);
            UINT dw = (UINT)(dr.right - dr.left);
            UINT dh = (UINT)(dr.bottom - dr.top);
            UINT cw = w < dw ? w : dw;
            UINT ch = h < dh ? h : dh;
            UINT row_bytes = D3D9CalcRowPitch(src->m_desc.Format, cw);
            if (src->m_desc.Format == dst->m_desc.Format)
            {
                UINT rows = D3D9FormatIsBlockCompressed(src->m_desc.Format) ? ((ch + 3) / 4) : ch;
                for (UINT y = 0; y < rows; ++y)
                    memcpy((BYTE *)lr_dst.pBits + (size_t)y * lr_dst.Pitch, (const BYTE *)lr_src.pBits + (size_t)y * lr_src.Pitch, row_bytes);
            }
            dst->UnlockRect();
        }
        src->UnlockRect();
        return D3D_OK;
    }
    return D3DERR_INVALIDCALL;
}

HRESULT D3D9Device::FillSurfaceColor(D3D9Surface *dst, const RECT *dst_rc, D3DCOLOR color)
{
    if (!dst) return D3DERR_INVALIDCALL;
    RECT dr = dst_rc ? *dst_rc : RECT{0, 0, (LONG)dst->m_desc.Width, (LONG)dst->m_desc.Height};
    ID3D11RenderTargetView *rtv = dst->GetRTV();
    float rgba[4];
    UnpackD3DColor(color, rgba);

    if (rtv && dr.left == 0 && dr.top == 0 && dr.right == (LONG)dst->m_desc.Width && dr.bottom == (LONG)dst->m_desc.Height)
    {
        m_ctx->ClearRenderTargetView(rtv, rgba);
        dst->m_gpu_dirty = TRUE;
        dst->m_cpu_dirty = FALSE;
        return D3D_OK;
    }
    if (rtv && m_util_vs && m_util_ps_solid)
    {
        float cb_data[8] = {0, 0, 1, 1, rgba[0], rgba[1], rgba[2], 0.0f};
        m_ctx->UpdateSubresource(m_util_cb, 0, NULL, cb_data, 0, 0);
        m_ctx->OMSetRenderTargets(1, &rtv, NULL);
        m_ctx->OMSetBlendState(m_util_blend_off, NULL, 0xFFFFFFFFu);
        m_ctx->OMSetDepthStencilState(m_util_ds_off, 0);
        m_ctx->RSSetState(m_util_rast);
        D3D11_VIEWPORT vp = {(float)dr.left, (float)dr.top, (float)(dr.right - dr.left), (float)(dr.bottom - dr.top), 0.0f, 1.0f};
        m_ctx->RSSetViewports(1, &vp);
        m_ctx->RSSetScissorRects(1, &dr);
        m_ctx->IASetInputLayout(NULL);
        m_ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        m_ctx->VSSetShader(m_util_vs, NULL, 0);
        m_ctx->VSSetConstantBuffers(0, 1, &m_util_cb);
        m_ctx->PSSetShader(m_util_ps_solid, NULL, 0);
        m_ctx->PSSetConstantBuffers(0, 1, &m_util_cb);
        m_ctx->Draw(4, 0);
        dst->m_gpu_dirty = TRUE;
        dst->m_cpu_dirty = FALSE;
        return D3D_OK;
    }
    return D3D_OK;
}

/* ============================================================================
 * IUnknown & Core IDirect3DDevice9 Methods
 * ============================================================================ */

HRESULT STDMETHODCALLTYPE D3D9Device::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DDevice9))
    {
        *ppv = (IDirect3DDevice9 *)this; AddRef(); return S_OK;
    }
    if (m_is_ex && IsEqualGUID(riid, IID_IDirect3DDevice9Ex))
    {
        *ppv = (IDirect3DDevice9Ex *)this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9Device::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9Device::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }

HRESULT STDMETHODCALLTYPE D3D9Device::TestCooperativeLevel() { return D3D_OK; }
UINT STDMETHODCALLTYPE D3D9Device::GetAvailableTextureMem() { return 512u * 1024u * 1024u; }
HRESULT STDMETHODCALLTYPE D3D9Device::EvictManagedResources() { return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::GetDirect3D(IDirect3D9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_d3d9; m_d3d9->AddRef(); return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::GetDeviceCaps(D3DCAPS9 *pCaps) { return m_d3d9->GetDeviceCaps(m_adapter_idx, m_dev_type, pCaps); }
HRESULT STDMETHODCALLTYPE D3D9Device::GetDisplayMode(UINT iSC, D3DDISPLAYMODE *pMode) { return (iSC == 0) ? m_d3d9->GetAdapterDisplayMode(m_adapter_idx, pMode) : D3DERR_INVALIDCALL; }
HRESULT STDMETHODCALLTYPE D3D9Device::GetCreationParameters(D3DDEVICE_CREATION_PARAMETERS *p)
{
    if (!p) return D3DERR_INVALIDCALL;
    p->AdapterOrdinal = m_adapter_idx;
    p->DeviceType = m_dev_type;
    p->hFocusWindow = m_focus_hwnd;
    p->BehaviorFlags = m_behavior_flags;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::SetCursorProperties(UINT, UINT, IDirect3DSurface9 *) { return D3D_OK; }
void STDMETHODCALLTYPE D3D9Device::SetCursorPosition(int, int, DWORD) {}
BOOL STDMETHODCALLTYPE D3D9Device::ShowCursor(BOOL bShow) { D3D9DeviceLock lock(this); BOOL prev = m_show_cursor; m_show_cursor = bShow; return prev; }

HRESULT STDMETHODCALLTYPE D3D9Device::CreateAdditionalSwapChain(D3DPRESENT_PARAMETERS *pp, IDirect3DSwapChain9 **out)
{
    D3D9DeviceLock lock(this);
    if (!pp || !out) return D3DERR_INVALIDCALL;
    *out = NULL;
    D3D9SwapChain *sc = new (std::nothrow) D3D9SwapChain(this, *pp);
    if (!sc) return E_OUTOFMEMORY;
    HRESULT hr = sc->Initialize(m_d3d9->m_factory);
    if (FAILED(hr)) { delete sc; return hr; }
    AddRef(); /* Additional swapchain holds external ref on device */
    *pp = sc->m_pp;
    *out = sc;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetSwapChain(UINT iSC, IDirect3DSwapChain9 **out)
{
    D3D9DeviceLock lock(this);
    if (iSC != 0 || !out || !m_implicit_swapchain) return D3DERR_INVALIDCALL;
    *out = m_implicit_swapchain;
    m_implicit_swapchain->AddRef();
    return D3D_OK;
}
UINT STDMETHODCALLTYPE D3D9Device::GetNumberOfSwapChains() { return 1; }

HRESULT STDMETHODCALLTYPE D3D9Device::Reset(D3DPRESENT_PARAMETERS *pp)
{
    D3D9DeviceLock lock(this);
    if (!pp || !m_implicit_swapchain) return D3DERR_INVALIDCALL;
    for (UINT i = 0; i < D3D9_MAX_RT; ++i)
    {
        if (m_rt[i] && m_rt[i] != m_implicit_swapchain->m_backbuffer)
            m_rt[i]->Release();
        m_rt[i] = NULL;
    }
    if (m_ds && m_ds != m_auto_ds) m_ds->Release();
    m_ds = NULL;
    delete m_auto_ds;
    m_auto_ds = NULL;
    m_ctx->OMSetRenderTargets(0, NULL, NULL);

    HRESULT hr = m_implicit_swapchain->Resize(*pp);
    if (SUCCEEDED(hr))
    {
        *pp = m_implicit_swapchain->m_pp;
        m_rt[0] = m_implicit_swapchain->m_backbuffer;
        if (pp->EnableAutoDepthStencil)
        {
            D3DFORMAT ds_fmt = pp->AutoDepthStencilFormat ? pp->AutoDepthStencilFormat : D3DFMT_D24S8;
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = pp->BackBufferWidth; td.Height = pp->BackBufferHeight;
            td.MipLevels = 1; td.ArraySize = 1;
            td.Format = D3D9FormatToDXGI(ds_fmt, true);
            td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT; td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
            ID3D11Texture2D *ds_tex = NULL;
            if (SUCCEEDED(m_d3d11->CreateTexture2D(&td, NULL, &ds_tex)) && ds_tex)
            {
                D3DSURFACE_DESC sd = {};
                sd.Format = ds_fmt; sd.Type = D3DRTYPE_SURFACE; sd.Usage = D3DUSAGE_DEPTHSTENCIL;
                sd.Pool = D3DPOOL_DEFAULT; sd.Width = pp->BackBufferWidth; sd.Height = pp->BackBufferHeight;
                m_auto_ds = new (std::nothrow) D3D9Surface(this, (IDirect3DSwapChain9 *)m_implicit_swapchain, sd, ds_tex, 0, 0, TRUE);
                ds_tex->Release();
                m_ds = m_auto_ds;
            }
        }
        m_state.InitDefaults(pp->BackBufferWidth, pp->BackBufferHeight);
        m_state.rs[D3DRS_ZENABLE] = pp->EnableAutoDepthStencil ? D3DZB_TRUE : D3DZB_FALSE;
        BindRenderTargets();
    }
    return hr;
}

HRESULT STDMETHODCALLTYPE D3D9Device::Present(const RECT *s, const RECT *d, HWND h, const RGNDATA *rg)
{
    D3D9DeviceLock lock(this);
    return m_implicit_swapchain ? m_implicit_swapchain->Present(s, d, h, rg, 0) : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetBackBuffer(UINT iSC, UINT iBB, D3DBACKBUFFER_TYPE Type, IDirect3DSurface9 **pp)
{
    D3D9DeviceLock lock(this);
    return (iSC == 0 && m_implicit_swapchain) ? m_implicit_swapchain->GetBackBuffer(iBB, Type, pp) : D3DERR_INVALIDCALL;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetRasterStatus(UINT iSC, D3DRASTER_STATUS *p)
{
    D3D9DeviceLock lock(this);
    return (iSC == 0 && m_implicit_swapchain) ? m_implicit_swapchain->GetRasterStatus(p) : D3DERR_INVALIDCALL;
}
HRESULT STDMETHODCALLTYPE D3D9Device::SetDialogBoxMode(BOOL) { return D3D_OK; }
void STDMETHODCALLTYPE D3D9Device::SetGammaRamp(UINT, DWORD, const D3DGAMMARAMP *p) { D3D9DeviceLock lock(this); if (p) m_gamma_ramp = *p; }
void STDMETHODCALLTYPE D3D9Device::GetGammaRamp(UINT, D3DGAMMARAMP *p) { D3D9DeviceLock lock(this); if (p) *p = m_gamma_ramp; }

/* Resource creation */
HRESULT STDMETHODCALLTYPE D3D9Device::CreateTexture(UINT w, UINT h, UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool, IDirect3DTexture9 **pp, HANDLE *sh)
{
    D3D9DeviceLock lock(this);
    if (!pp || !w || !h) return D3DERR_INVALIDCALL;
    *pp = NULL;
    D3D9Texture *t = new (std::nothrow) D3D9Texture(this, w, h, levels, usage, fmt, pool);
    if (!t) return E_OUTOFMEMORY;
    HRESULT hr = t->Initialize(sh);
    if (FAILED(hr)) { t->Release(); return hr; }
    *pp = t;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateVolumeTexture(UINT w, UINT h, UINT d, UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool, IDirect3DVolumeTexture9 **pp, HANDLE *)
{
    D3D9DeviceLock lock(this);
    if (!pp || !w || !h || !d) return D3DERR_INVALIDCALL;
    *pp = NULL;
    D3D9VolumeTexture *t = new (std::nothrow) D3D9VolumeTexture(this, w, h, d, levels, usage, fmt, pool);
    if (!t) return E_OUTOFMEMORY;
    HRESULT hr = t->Initialize();
    if (FAILED(hr)) { t->Release(); return hr; }
    *pp = t;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateCubeTexture(UINT edge, UINT levels, DWORD usage, D3DFORMAT fmt, D3DPOOL pool, IDirect3DCubeTexture9 **pp, HANDLE *sh)
{
    D3D9DeviceLock lock(this);
    if (!pp || !edge) return D3DERR_INVALIDCALL;
    *pp = NULL;
    D3D9CubeTexture *t = new (std::nothrow) D3D9CubeTexture(this, edge, levels, usage, fmt, pool);
    if (!t) return E_OUTOFMEMORY;
    HRESULT hr = t->Initialize(sh);
    if (FAILED(hr)) { t->Release(); return hr; }
    *pp = t;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateVertexBuffer(UINT len, DWORD usage, DWORD fvf, D3DPOOL pool, IDirect3DVertexBuffer9 **pp, HANDLE *)
{
    D3D9DeviceLock lock(this);
    if (!pp || !len) return D3DERR_INVALIDCALL;
    *pp = NULL;
    D3D9VertexBuffer *vb = new (std::nothrow) D3D9VertexBuffer(this, len, usage, fvf, pool);
    if (!vb) return E_OUTOFMEMORY;
    HRESULT hr = vb->Initialize();
    if (FAILED(hr)) { vb->Release(); return hr; }
    *pp = vb;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateIndexBuffer(UINT len, DWORD usage, D3DFORMAT fmt, D3DPOOL pool, IDirect3DIndexBuffer9 **pp, HANDLE *)
{
    D3D9DeviceLock lock(this);
    if (!pp || !len) return D3DERR_INVALIDCALL;
    *pp = NULL;
    D3D9IndexBuffer *ib = new (std::nothrow) D3D9IndexBuffer(this, len, usage, fmt, pool);
    if (!ib) return E_OUTOFMEMORY;
    HRESULT hr = ib->Initialize();
    if (FAILED(hr)) { ib->Release(); return hr; }
    *pp = ib;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateRenderTarget(UINT w, UINT h, D3DFORMAT fmt, D3DMULTISAMPLE_TYPE ms, DWORD msq, BOOL lockable, IDirect3DSurface9 **pp, HANDLE *sh)
{
    return CreateRenderTargetEx(w, h, fmt, ms, msq, lockable, pp, sh, 0);
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateRenderTargetEx(UINT w, UINT h, D3DFORMAT fmt, D3DMULTISAMPLE_TYPE ms, DWORD msq, BOOL, IDirect3DSurface9 **pp, HANDLE *sh, DWORD usage)
{
    D3D9DeviceLock lock(this);
    if (!pp || !w || !h) return D3DERR_INVALIDCALL;
    *pp = NULL;
    ID3D11Texture2D *tex = NULL;
    if (fmt != D3DFMT_NULL)
    {
        DXGI_FORMAT df = D3D9FormatToDXGI(fmt);
        if (df == DXGI_FORMAT_UNKNOWN) return D3DERR_INVALIDCALL;
        if (sh && *sh)
        {
            if (FAILED(m_d3d11->OpenSharedResource(*sh, IID_ID3D11Texture2D, (void **)&tex)))
                return D3DERR_INVALIDCALL;
        }
        else
        {
            D3D11_TEXTURE2D_DESC td = {};
            td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
            td.Format = df; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
            td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
            if (sh) td.MiscFlags = D3D11_RESOURCE_MISC_SHARED;
            if (FAILED(m_d3d11->CreateTexture2D(&td, NULL, &tex)))
                return D3DERR_OUTOFVIDEOMEMORY;
            if (sh)
            {
                IDXGIResource *res = NULL;
                if (SUCCEEDED(tex->QueryInterface(IID_IDXGIResource, (void **)&res)) && res)
                {
                    res->GetSharedHandle(sh);
                    res->Release();
                }
            }
        }
    }
    D3DSURFACE_DESC sd = {};
    sd.Format = fmt; sd.Type = D3DRTYPE_SURFACE; sd.Usage = D3DUSAGE_RENDERTARGET | usage;
    sd.Pool = D3DPOOL_DEFAULT; sd.MultiSampleType = ms; sd.MultiSampleQuality = msq;
    sd.Width = w; sd.Height = h;
    D3D9Surface *surf = new (std::nothrow) D3D9Surface(this, NULL, sd, tex, 0, 0, TRUE);
    SafeRelease(tex);
    if (!surf) return E_OUTOFMEMORY;
    *pp = surf;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateDepthStencilSurface(UINT w, UINT h, D3DFORMAT fmt, D3DMULTISAMPLE_TYPE ms, DWORD msq, BOOL discard, IDirect3DSurface9 **pp, HANDLE *sh)
{
    return CreateDepthStencilSurfaceEx(w, h, fmt, ms, msq, discard, pp, sh, 0);
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateDepthStencilSurfaceEx(UINT w, UINT h, D3DFORMAT fmt, D3DMULTISAMPLE_TYPE ms, DWORD msq, BOOL, IDirect3DSurface9 **pp, HANDLE *, DWORD usage)
{
    D3D9DeviceLock lock(this);
    if (!pp || !w || !h || !D3D9FormatIsDepthStencil(fmt)) return D3DERR_INVALIDCALL;
    *pp = NULL;
    DXGI_FORMAT df = D3D9FormatToDXGI(fmt, true);
    D3D11_TEXTURE2D_DESC td = {};
    td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
    td.Format = df; td.SampleDesc.Count = 1; td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ID3D11Texture2D *tex = NULL;
    if (FAILED(m_d3d11->CreateTexture2D(&td, NULL, &tex)))
        return D3DERR_OUTOFVIDEOMEMORY;
    D3DSURFACE_DESC sd = {};
    sd.Format = fmt; sd.Type = D3DRTYPE_SURFACE; sd.Usage = D3DUSAGE_DEPTHSTENCIL | usage;
    sd.Pool = D3DPOOL_DEFAULT; sd.MultiSampleType = ms; sd.MultiSampleQuality = msq;
    sd.Width = w; sd.Height = h;
    D3D9Surface *surf = new (std::nothrow) D3D9Surface(this, NULL, sd, tex, 0, 0, TRUE);
    tex->Release();
    if (!surf) return E_OUTOFMEMORY;
    *pp = surf;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateOffscreenPlainSurface(UINT w, UINT h, D3DFORMAT fmt, D3DPOOL pool, IDirect3DSurface9 **pp, HANDLE *sh)
{
    return CreateOffscreenPlainSurfaceEx(w, h, fmt, pool, pp, sh, 0);
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateOffscreenPlainSurfaceEx(UINT w, UINT h, D3DFORMAT fmt, D3DPOOL pool, IDirect3DSurface9 **pp, HANDLE *, DWORD usage)
{
    D3D9DeviceLock lock(this);
    if (!pp || !w || !h || D3D9FormatToDXGI(fmt) == DXGI_FORMAT_UNKNOWN) return D3DERR_INVALIDCALL;
    *pp = NULL;
    ID3D11Texture2D *tex = NULL;
    if (pool == D3DPOOL_DEFAULT)
    {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = w; td.Height = h; td.MipLevels = 1; td.ArraySize = 1;
        td.Format = D3D9FormatToDXGI(fmt); td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (!D3D9FormatIsBlockCompressed(fmt) && !D3D9FormatNeedsCPUConvert(fmt))
            td.BindFlags |= D3D11_BIND_RENDER_TARGET;
        m_d3d11->CreateTexture2D(&td, NULL, &tex);
    }
    D3DSURFACE_DESC sd = {};
    sd.Format = fmt; sd.Type = D3DRTYPE_SURFACE; sd.Usage = usage;
    sd.Pool = pool; sd.Width = w; sd.Height = h;
    D3D9Surface *surf = new (std::nothrow) D3D9Surface(this, NULL, sd, tex, 0, 0, TRUE);
    SafeRelease(tex);
    if (!surf) return E_OUTOFMEMORY;
    *pp = surf;
    return D3D_OK;
}

/* Surface transfer operations */
HRESULT STDMETHODCALLTYPE D3D9Device::UpdateSurface(IDirect3DSurface9 *pSrc, const RECT *pSrcRect, IDirect3DSurface9 *pDst, const POINT *pDstPt)
{
    D3D9DeviceLock lock(this);
    if (!pSrc || !pDst) return D3DERR_INVALIDCALL;
    D3D9Surface *s = (D3D9Surface *)pSrc;
    D3D9Surface *d = (D3D9Surface *)pDst;
    RECT sr = pSrcRect ? *pSrcRect : RECT{0, 0, (LONG)s->m_desc.Width, (LONG)s->m_desc.Height};
    POINT dp = pDstPt ? *pDstPt : POINT{0, 0};
    RECT dr = {dp.x, dp.y, dp.x + (sr.right - sr.left), dp.y + (sr.bottom - sr.top)};
    return BlitSurfaceToSurface(s, &sr, d, &dr, D3DTEXF_POINT);
}

HRESULT STDMETHODCALLTYPE D3D9Device::UpdateTexture(IDirect3DBaseTexture9 *pSrc, IDirect3DBaseTexture9 *pDst)
{
    D3D9DeviceLock lock(this);
    if (!pSrc || !pDst || pSrc->GetType() != pDst->GetType()) return D3DERR_INVALIDCALL;
    if (pSrc->GetType() == D3DRTYPE_TEXTURE)
    {
        D3D9Texture *s = (D3D9Texture *)pSrc;
        D3D9Texture *d = (D3D9Texture *)pDst;
        UINT n = s->m_levels < d->m_levels ? s->m_levels : d->m_levels;
        for (UINT i = 0; i < n; ++i)
            BlitSurfaceToSurface(s->m_surfaces[i], NULL, d->m_surfaces[i], NULL, D3DTEXF_POINT);
        return D3D_OK;
    }
    if (pSrc->GetType() == D3DRTYPE_CUBETEXTURE)
    {
        D3D9CubeTexture *s = (D3D9CubeTexture *)pSrc;
        D3D9CubeTexture *d = (D3D9CubeTexture *)pDst;
        UINT n = s->m_levels < d->m_levels ? s->m_levels : d->m_levels;
        for (UINT f = 0; f < 6; ++f)
            for (UINT i = 0; i < n; ++i)
                BlitSurfaceToSurface(s->m_surfaces[f * s->m_levels + i], NULL, d->m_surfaces[f * d->m_levels + i], NULL, D3DTEXF_POINT);
        return D3D_OK;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetRenderTargetData(IDirect3DSurface9 *pRT, IDirect3DSurface9 *pDst)
{
    D3D9DeviceLock lock(this);
    if (!pRT || !pDst) return D3DERR_INVALIDCALL;
    D3D9Surface *rt = (D3D9Surface *)pRT;
    D3D9Surface *dst = (D3D9Surface *)pDst;
    if (rt->m_desc.Width != dst->m_desc.Width || rt->m_desc.Height != dst->m_desc.Height || rt->m_desc.Format != dst->m_desc.Format)
        return D3DERR_INVALIDCALL;
    if (dst->m_desc.Pool != D3DPOOL_SYSTEMMEM)
        return D3DERR_INVALIDCALL;
    rt->DownloadGPUToSysMem();
    if (!rt->m_sysmem || !dst->EnsureSysMem())
        return D3DERR_INVALIDCALL;
    UINT rows = D3D9FormatIsBlockCompressed(rt->m_desc.Format) ? ((rt->m_desc.Height + 3) / 4) : rt->m_desc.Height;
    UINT copy_bytes = rt->m_sysmem_pitch < dst->m_sysmem_pitch ? rt->m_sysmem_pitch : dst->m_sysmem_pitch;
    for (UINT y = 0; y < rows; ++y)
        memcpy(dst->m_sysmem + (size_t)y * dst->m_sysmem_pitch, rt->m_sysmem + (size_t)y * rt->m_sysmem_pitch, copy_bytes);
    dst->m_cpu_dirty = FALSE;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetFrontBufferData(UINT iSC, IDirect3DSurface9 *pDst)
{
    D3D9DeviceLock lock(this);
    return (iSC == 0 && m_implicit_swapchain) ? m_implicit_swapchain->GetFrontBufferData(pDst) : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D9Device::StretchRect(IDirect3DSurface9 *pSrc, const RECT *pSR, IDirect3DSurface9 *pDst, const RECT *pDR, D3DTEXTUREFILTERTYPE f)
{
    D3D9DeviceLock lock(this);
    if (!pSrc || !pDst) return D3DERR_INVALIDCALL;
    D3D9Surface *src = (D3D9Surface *)pSrc;
    D3D9Surface *dst = (D3D9Surface *)pDst;
    bool src_ds = D3D9FormatIsDepthStencil(src->m_desc.Format);
    bool dst_ds = D3D9FormatIsDepthStencil(dst->m_desc.Format);
    if (src_ds != dst_ds) return D3DERR_INVALIDCALL;
    if (src_ds && (pSR || pDR)) return D3DERR_INVALIDCALL;
    if (!dst_ds && !(dst->m_desc.Usage & D3DUSAGE_RENDERTARGET) && dst->m_container != NULL)
        return D3DERR_INVALIDCALL;
    return BlitSurfaceToSurface(src, pSR, dst, pDR, f);
}

HRESULT STDMETHODCALLTYPE D3D9Device::ColorFill(IDirect3DSurface9 *pSurf, const RECT *pRect, D3DCOLOR col)
{
    D3D9DeviceLock lock(this);
    return FillSurfaceColor((D3D9Surface *)pSurf, pRect, col);
}

/* Render targets & Depth stencil */
HRESULT STDMETHODCALLTYPE D3D9Device::SetRenderTarget(DWORD idx, IDirect3DSurface9 *pRT)
{
    D3D9DeviceLock lock(this);
    if (idx >= D3D9_MAX_RT) return D3DERR_INVALIDCALL;
    if (idx == 0 && !pRT) return D3DERR_INVALIDCALL;
    D3D9Surface *ns = (D3D9Surface *)pRT;
    if (ns && m_rt[idx] == ns) return D3D_OK;
    if (ns && (!m_implicit_swapchain || ns != m_implicit_swapchain->m_backbuffer))
        ns->AddIntRef();
    if (m_rt[idx] && (!m_implicit_swapchain || m_rt[idx] != m_implicit_swapchain->m_backbuffer))
        m_rt[idx]->ReleaseIntRef();
    m_rt[idx] = ns;
    if (idx == 0 && ns)
    {
        m_state.viewport.X = 0; m_state.viewport.Y = 0;
        m_state.viewport.Width = ns->m_desc.Width; m_state.viewport.Height = ns->m_desc.Height;
        m_state.viewport.MinZ = 0.0f; m_state.viewport.MaxZ = 1.0f;
        m_state.scissor.left = 0; m_state.scissor.top = 0;
        m_state.scissor.right = (LONG)ns->m_desc.Width; m_state.scissor.bottom = (LONG)ns->m_desc.Height;
    }
    BindRenderTargets();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetRenderTarget(DWORD idx, IDirect3DSurface9 **pp)
{
    D3D9DeviceLock lock(this);
    if (idx >= D3D9_MAX_RT || !pp) return D3DERR_INVALIDCALL;
    if (!m_rt[idx]) { *pp = NULL; return D3DERR_NOTFOUND; }
    *pp = m_rt[idx];
    m_rt[idx]->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetDepthStencilSurface(IDirect3DSurface9 *pDS)
{
    D3D9DeviceLock lock(this);
    D3D9Surface *ns = (D3D9Surface *)pDS;
    if (ns == m_ds) return D3D_OK;
    if (ns && ns != m_auto_ds) ns->AddIntRef();
    if (m_ds && m_ds != m_auto_ds) m_ds->ReleaseIntRef();
    m_ds = ns;
    BindRenderTargets();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetDepthStencilSurface(IDirect3DSurface9 **pp)
{
    D3D9DeviceLock lock(this);
    if (!pp) return D3DERR_INVALIDCALL;
    if (!m_ds) { *pp = NULL; return D3DERR_NOTFOUND; }
    *pp = m_ds;
    m_ds->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::BeginScene()
{
    D3D9DeviceLock lock(this);
    if (m_in_scene) return D3DERR_INVALIDCALL;
    m_in_scene = TRUE;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::EndScene()
{
    D3D9DeviceLock lock(this);
    if (!m_in_scene) return D3DERR_INVALIDCALL;
    m_in_scene = FALSE;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::Clear(DWORD Count, const D3DRECT *pRects, DWORD Flags, D3DCOLOR Color, float Z, DWORD Stencil)
{
    D3D9DeviceLock lock(this);
    if (Count > 0 && !pRects) return D3DERR_INVALIDCALL;
    if ((Flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) && !m_ds)
        return D3DERR_INVALIDCALL;
    float rgba[4];
    UnpackD3DColor(Color, rgba);

    bool full = (Count == 0 && !m_state.rs[D3DRS_SCISSORTESTENABLE]);
    if (full && m_rt[0] &&
        (m_state.viewport.X != 0 || m_state.viewport.Y != 0 ||
         m_state.viewport.Width != m_rt[0]->m_desc.Width || m_state.viewport.Height != m_rt[0]->m_desc.Height))
    {
        full = false;
    }

    if (full)
    {
        if (Flags & D3DCLEAR_TARGET)
        {
            for (UINT i = 0; i < D3D9_MAX_RT; ++i)
            {
                if (m_rt[i] && m_rt[i]->GetRTV())
                {
                    m_ctx->ClearRenderTargetView(m_rt[i]->GetRTV(), rgba);
                    m_rt[i]->m_gpu_dirty = TRUE;
                    m_rt[i]->m_cpu_dirty = FALSE;
                }
            }
        }
        if ((Flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) && m_ds && m_ds->GetDSV())
        {
            UINT cf = 0;
            if (Flags & D3DCLEAR_ZBUFFER) cf |= D3D11_CLEAR_DEPTH;
            if (Flags & D3DCLEAR_STENCIL) cf |= D3D11_CLEAR_STENCIL;
            m_ctx->ClearDepthStencilView(m_ds->GetDSV(), cf, Z, (UINT8)(Stencil & 0xFFu));
            m_ds->m_gpu_dirty = TRUE;
        }
    }
    else
    {
        /* Sub-rectangle / viewport / scissor clear */
        RECT vp_rc = {
            (LONG)m_state.viewport.X, (LONG)m_state.viewport.Y,
            (LONG)(m_state.viewport.X + m_state.viewport.Width),
            (LONG)(m_state.viewport.Y + m_state.viewport.Height)
        };
        if (m_state.rs[D3DRS_SCISSORTESTENABLE])
            IntersectRect(&vp_rc, &vp_rc, &m_state.scissor);

        UINT rect_count = Count ? Count : 1;
        for (UINT r = 0; r < rect_count; ++r)
        {
            RECT rc = vp_rc;
            if (Count)
            {
                RECT cr = {pRects[r].x1, pRects[r].y1, pRects[r].x2, pRects[r].y2};
                if (!IntersectRect(&rc, &rc, &cr))
                    continue;
            }
            if ((Flags & D3DCLEAR_TARGET) && m_rt[0])
                FillSurfaceColor(m_rt[0], &rc, Color);
            if ((Flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) && m_ds && m_ds->GetDSV())
            {
                UINT cf = 0;
                if (Flags & D3DCLEAR_ZBUFFER) cf |= D3D11_CLEAR_DEPTH;
                if (Flags & D3DCLEAR_STENCIL) cf |= D3D11_CLEAR_STENCIL;
                m_ctx->ClearDepthStencilView(m_ds->GetDSV(), cf, Z, (UINT8)(Stencil & 0xFFu));
                m_ds->m_gpu_dirty = TRUE;
            }
        }
    }
    return D3D_OK;
}

/* Transforms, Viewport, Material, Lights, ClipPlanes */
HRESULT STDMETHODCALLTYPE D3D9Device::SetTransform(D3DTRANSFORMSTATETYPE State, const D3DMATRIX *pMatrix)
{
    D3D9DeviceLock lock(this);
    if (!pMatrix) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_transforms = true;
    if (State == D3DTS_VIEW) st.view = *pMatrix;
    else if (State == D3DTS_PROJECTION) st.proj = *pMatrix;
    else if (State >= D3DTS_WORLD && State <= D3DTS_WORLD3) st.world[State - D3DTS_WORLD] = *pMatrix;
    else if (State >= D3DTS_TEXTURE0 && State <= D3DTS_TEXTURE7) st.tex_mat[State - D3DTS_TEXTURE0] = *pMatrix;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetTransform(D3DTRANSFORMSTATETYPE State, D3DMATRIX *pMatrix)
{
    D3D9DeviceLock lock(this);
    if (!pMatrix) return D3DERR_INVALIDCALL;
    if (State == D3DTS_VIEW) *pMatrix = m_state.view;
    else if (State == D3DTS_PROJECTION) *pMatrix = m_state.proj;
    else if (State >= D3DTS_WORLD && State <= D3DTS_WORLD3) *pMatrix = m_state.world[State - D3DTS_WORLD];
    else if (State >= D3DTS_TEXTURE0 && State <= D3DTS_TEXTURE7) *pMatrix = m_state.tex_mat[State - D3DTS_TEXTURE0];
    else MatIdentity(*pMatrix);
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::MultiplyTransform(D3DTRANSFORMSTATETYPE State, const D3DMATRIX *pMatrix)
{
    D3D9DeviceLock lock(this);
    if (!pMatrix) return D3DERR_INVALIDCALL;
    D3DMATRIX cur, res;
    GetTransform(State, &cur);
    MatMul((const float *)pMatrix, (const float *)&cur, (float *)&res);
    return SetTransform(State, &res);
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetViewport(const D3DVIEWPORT9 *vp)
{
    D3D9DeviceLock lock(this);
    if (!vp) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_viewport = true;
    st.viewport = *vp;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetViewport(D3DVIEWPORT9 *vp) { D3D9DeviceLock lock(this); if (!vp) return D3DERR_INVALIDCALL; *vp = m_state.viewport; return D3D_OK; }

HRESULT STDMETHODCALLTYPE D3D9Device::SetMaterial(const D3DMATERIAL9 *m)
{
    D3D9DeviceLock lock(this);
    if (!m) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_material = true;
    st.material = *m;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetMaterial(D3DMATERIAL9 *m) { D3D9DeviceLock lock(this); if (!m) return D3DERR_INVALIDCALL; *m = m_state.material; return D3D_OK; }

HRESULT STDMETHODCALLTYPE D3D9Device::SetLight(DWORD idx, const D3DLIGHT9 *l)
{
    D3D9DeviceLock lock(this);
    if (!l || idx >= D3D9_MAX_LIGHTS) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_lights = true;
    st.lights[idx].light = *l;
    st.lights[idx].set = TRUE;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetLight(DWORD idx, D3DLIGHT9 *l)
{
    D3D9DeviceLock lock(this);
    if (!l || idx >= D3D9_MAX_LIGHTS || !m_state.lights[idx].set) return D3DERR_INVALIDCALL;
    *l = m_state.lights[idx].light;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::LightEnable(DWORD idx, BOOL en)
{
    D3D9DeviceLock lock(this);
    if (idx >= D3D9_MAX_LIGHTS) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_lights = true;
    st.lights[idx].enabled = en ? TRUE : FALSE;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetLightEnable(DWORD idx, BOOL *en)
{
    D3D9DeviceLock lock(this);
    if (!en || idx >= D3D9_MAX_LIGHTS) return D3DERR_INVALIDCALL;
    *en = m_state.lights[idx].enabled;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetClipPlane(DWORD idx, const float *p)
{
    D3D9DeviceLock lock(this);
    if (!p || idx >= D3D9_MAX_CLIP_PLANES) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_clip_planes = true;
    memcpy(st.clip_planes[idx], p, 16);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetClipPlane(DWORD idx, float *p)
{
    D3D9DeviceLock lock(this);
    if (!p || idx >= D3D9_MAX_CLIP_PLANES) return D3DERR_INVALIDCALL;
    memcpy(p, m_state.clip_planes[idx], 16);
    return D3D_OK;
}

/* Render / TSS / Sampler States */
HRESULT STDMETHODCALLTYPE D3D9Device::SetRenderState(D3DRENDERSTATETYPE s, DWORD v)
{
    D3D9DeviceLock lock(this);
    if ((UINT)s >= D3D9_MAX_RS) return D3D_OK;
    if (m_recording_sb)
    {
        m_recording_sb->m_rs_mask[s] = true;
        m_recording_sb->m_state.rs[s] = v;
        return D3D_OK;
    }
    m_state.rs[s] = v;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetRenderState(D3DRENDERSTATETYPE s, DWORD *v)
{
    D3D9DeviceLock lock(this);
    if (!v || (UINT)s >= D3D9_MAX_RS) return D3DERR_INVALIDCALL;
    *v = m_state.rs[s];
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreateStateBlock(D3DSTATEBLOCKTYPE Type, IDirect3DStateBlock9 **pp)
{
    D3D9DeviceLock lock(this);
    if (!pp || m_recording_sb) return D3DERR_INVALIDCALL;
    if (Type != D3DSBT_ALL && Type != D3DSBT_PIXELSTATE && Type != D3DSBT_VERTEXSTATE)
        return D3DERR_INVALIDCALL;
    D3D9StateBlock *sb = new (std::nothrow) D3D9StateBlock(this, Type, false);
    if (!sb) return E_OUTOFMEMORY;
    *pp = sb;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::BeginStateBlock()
{
    D3D9DeviceLock lock(this);
    if (m_recording_sb) return D3DERR_INVALIDCALL;
    m_recording_sb = new (std::nothrow) D3D9StateBlock(this, D3DSBT_ALL, true);
    return m_recording_sb ? D3D_OK : E_OUTOFMEMORY;
}

HRESULT STDMETHODCALLTYPE D3D9Device::EndStateBlock(IDirect3DStateBlock9 **pp)
{
    D3D9DeviceLock lock(this);
    if (!pp || !m_recording_sb) return D3DERR_INVALIDCALL;
    *pp = m_recording_sb;
    m_recording_sb = NULL;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetClipStatus(const D3DCLIPSTATUS9 *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::GetClipStatus(D3DCLIPSTATUS9 *p) { if (p) memset(p, 0, sizeof(*p)); return D3D_OK; }

HRESULT STDMETHODCALLTYPE D3D9Device::GetTexture(DWORD Stage, IDirect3DBaseTexture9 **pp)
{
    D3D9DeviceLock lock(this);
    int slot = D3D9SamplerToSlot(Stage);
    if (!pp || slot < 0) return D3DERR_INVALIDCALL;
    *pp = m_state.textures[slot];
    if (*pp) (*pp)->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetTexture(DWORD Stage, IDirect3DBaseTexture9 *pTex)
{
    D3D9DeviceLock lock(this);
    int slot = D3D9SamplerToSlot(Stage);
    if (slot < 0) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_tex_mask[slot] = true;
    if (pTex) pTex->AddRef();
    SafeRelease(st.textures[slot]);
    st.textures[slot] = pTex;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD *v)
{
    D3D9DeviceLock lock(this);
    if (!v || Stage >= D3D9_MAX_TSS || (UINT)Type >= D3D9_MAX_TSS_STATES) return D3DERR_INVALIDCALL;
    *v = m_state.tss[Stage][Type];
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetTextureStageState(DWORD Stage, D3DTEXTURESTAGESTATETYPE Type, DWORD v)
{
    D3D9DeviceLock lock(this);
    if (Stage >= D3D9_MAX_TSS || (UINT)Type >= D3D9_MAX_TSS_STATES) return D3DERR_INVALIDCALL;
    if (m_recording_sb)
    {
        m_recording_sb->m_tss_mask[Stage][Type] = true;
        m_recording_sb->m_state.tss[Stage][Type] = v;
        return D3D_OK;
    }
    m_state.tss[Stage][Type] = v;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD *v)
{
    D3D9DeviceLock lock(this);
    int slot = D3D9SamplerToSlot(Sampler);
    if (!v || slot < 0 || (UINT)Type >= D3D9_MAX_SAMP_STATES) return D3DERR_INVALIDCALL;
    *v = m_state.samp[slot][Type];
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetSamplerState(DWORD Sampler, D3DSAMPLERSTATETYPE Type, DWORD v)
{
    D3D9DeviceLock lock(this);
    int slot = D3D9SamplerToSlot(Sampler);
    if (slot < 0 || (UINT)Type >= D3D9_MAX_SAMP_STATES) return D3DERR_INVALIDCALL;
    if (m_recording_sb)
    {
        m_recording_sb->m_samp_mask[slot][Type] = true;
        m_recording_sb->m_state.samp[slot][Type] = v;
        return D3D_OK;
    }
    m_state.samp[slot][Type] = v;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::ValidateDevice(DWORD *pNumPasses) { if (pNumPasses) *pNumPasses = 1; return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::SetPaletteEntries(UINT, const PALETTEENTRY *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::GetPaletteEntries(UINT, PALETTEENTRY *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::SetCurrentTexturePalette(UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::GetCurrentTexturePalette(UINT *p) { if (p) *p = 0; return D3D_OK; }

HRESULT STDMETHODCALLTYPE D3D9Device::SetScissorRect(const RECT *pRect)
{
    D3D9DeviceLock lock(this);
    if (!pRect) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_scissor = true;
    st.scissor = *pRect;
    st.has_scissor = TRUE;
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetScissorRect(RECT *pRect) { D3D9DeviceLock lock(this); if (!pRect) return D3DERR_INVALIDCALL; *pRect = m_state.scissor; return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::SetSoftwareVertexProcessing(BOOL) { return D3D_OK; }
BOOL STDMETHODCALLTYPE D3D9Device::GetSoftwareVertexProcessing() { return (m_behavior_flags & D3DCREATE_SOFTWARE_VERTEXPROCESSING) != 0; }
HRESULT STDMETHODCALLTYPE D3D9Device::SetNPatchMode(float n) { D3D9DeviceLock lock(this); m_state.npatch_mode = n; return D3D_OK; }
float STDMETHODCALLTYPE D3D9Device::GetNPatchMode() { D3D9DeviceLock lock(this); return m_state.npatch_mode; }

/* Drawing */
HRESULT STDMETHODCALLTYPE D3D9Device::DrawPrimitive(D3DPRIMITIVETYPE pt, UINT StartVertex, UINT PrimitiveCount)
{
    D3D9DeviceLock lock(this);
    if (PrimitiveCount == 0) return D3DERR_INVALIDCALL;
    UINT count = 0, vb_off = 0, ib_off = 0;
    ID3D11Buffer *ib_buf = NULL;
    DXGI_FORMAT ib_fmt = DXGI_FORMAT_R16_UINT;

    if (pt == D3DPT_TRIANGLEFAN)
    {
        SimpleVec<UINT32> fan;
        fan.Reserve(PrimitiveCount * 3);
        for (UINT i = 0; i < PrimitiveCount; ++i)
        {
            fan.Push(StartVertex);
            fan.Push(StartVertex + i + 1);
            fan.Push(StartVertex + i + 2);
        }
        bool ok = PrepareDraw(false, NULL, 0, 0, fan.data, (UINT)(fan.count * 4), D3DFMT_INDEX32,
                              pt, PrimitiveCount, &count, &vb_off, &ib_off, &ib_buf, &ib_fmt);
        if (ok && ib_buf)
        {
            m_ctx->IASetIndexBuffer(ib_buf, ib_fmt, ib_off);
            m_ctx->DrawIndexed((UINT)fan.count, 0, 0);
        }
        return ok ? D3D_OK : D3DERR_INVALIDCALL;
    }

    bool ok = PrepareDraw(false, NULL, 0, 0, NULL, 0, D3DFMT_UNKNOWN,
                          pt, PrimitiveCount, &count, &vb_off, &ib_off, &ib_buf, &ib_fmt);
    if (ok)
        m_ctx->Draw(count, StartVertex);
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D9Device::DrawIndexedPrimitive(D3DPRIMITIVETYPE pt, INT BaseVertexIndex, UINT, UINT, UINT startIndex, UINT primCount)
{
    D3D9DeviceLock lock(this);
    if (primCount == 0 || !m_state.ib) return D3DERR_INVALIDCALL;
    UINT count = 0, vb_off = 0, ib_off = 0;
    ID3D11Buffer *ib_buf = NULL;
    DXGI_FORMAT ib_fmt = DXGI_FORMAT_R16_UINT;

    if (pt == D3DPT_TRIANGLEFAN)
    {
        SimpleVec<UINT32> fan;
        fan.Reserve(primCount * 3);
        bool is32 = (m_state.ib->m_desc.Format == D3DFMT_INDEX32);
        auto getIdx = [&](UINT i) -> UINT32 {
            return is32 ? ((const UINT32 *)m_state.ib->m_sysmem)[i] : (UINT32)((const WORD *)m_state.ib->m_sysmem)[i];
        };
        for (UINT i = 0; i < primCount; ++i)
        {
            fan.Push(getIdx(startIndex));
            fan.Push(getIdx(startIndex + i + 1));
            fan.Push(getIdx(startIndex + i + 2));
        }
        bool ok = PrepareDraw(false, NULL, 0, 0, fan.data, (UINT)(fan.count * 4), D3DFMT_INDEX32,
                              pt, primCount, &count, &vb_off, &ib_off, &ib_buf, &ib_fmt);
        if (ok && ib_buf)
        {
            m_ctx->IASetIndexBuffer(ib_buf, ib_fmt, ib_off);
            m_ctx->DrawIndexed((UINT)fan.count, 0, BaseVertexIndex);
        }
        return ok ? D3D_OK : D3DERR_INVALIDCALL;
    }

    bool ok = PrepareDraw(false, NULL, 0, 0, NULL, 0, D3DFMT_UNKNOWN,
                          pt, primCount, &count, &vb_off, &ib_off, &ib_buf, &ib_fmt);
    if (ok)
    {
        DXGI_FORMAT fmt = (m_state.ib->m_desc.Format == D3DFMT_INDEX32) ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
        m_ctx->IASetIndexBuffer(m_state.ib->GetBuffer(), fmt, 0);
        m_ctx->DrawIndexed(count, startIndex, BaseVertexIndex);
    }
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D9Device::DrawPrimitiveUP(D3DPRIMITIVETYPE pt, UINT PrimitiveCount, const void *pData, UINT Stride)
{
    D3D9DeviceLock lock(this);
    if (PrimitiveCount == 0 || !pData || Stride == 0) return D3DERR_INVALIDCALL;
    UINT vcount = CalcVertexCount(pt, PrimitiveCount);
    UINT count = 0, vb_off = 0, ib_off = 0;
    ID3D11Buffer *ib_buf = NULL;
    DXGI_FORMAT ib_fmt = DXGI_FORMAT_R16_UINT;

    SafeRelease(m_state.streams[0].vb);
    m_state.streams[0].offset = 0;
    m_state.streams[0].stride = 0;

    if (pt == D3DPT_TRIANGLEFAN)
    {
        SimpleVec<UINT32> fan;
        fan.Reserve(PrimitiveCount * 3);
        for (UINT i = 0; i < PrimitiveCount; ++i)
        {
            fan.Push(0);
            fan.Push(i + 1);
            fan.Push(i + 2);
        }
        bool ok = PrepareDraw(true, pData, vcount * Stride, Stride, fan.data, (UINT)(fan.count * 4), D3DFMT_INDEX32,
                              pt, PrimitiveCount, &count, &vb_off, &ib_off, &ib_buf, &ib_fmt);
        if (ok && ib_buf)
        {
            m_ctx->IASetIndexBuffer(ib_buf, ib_fmt, ib_off);
            m_ctx->DrawIndexed((UINT)fan.count, 0, 0);
        }
        return ok ? D3D_OK : D3DERR_INVALIDCALL;
    }

    bool ok = PrepareDraw(true, pData, vcount * Stride, Stride, NULL, 0, D3DFMT_UNKNOWN,
                          pt, PrimitiveCount, &count, &vb_off, &ib_off, &ib_buf, &ib_fmt);
    if (ok)
        m_ctx->Draw(count, 0);
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D9Device::DrawIndexedPrimitiveUP(D3DPRIMITIVETYPE pt, UINT MinVertexIndex, UINT NumVertices,
                                                             UINT PrimitiveCount, const void *pIndexData, D3DFORMAT IndexFormat,
                                                             const void *pVertexData, UINT Stride)
{
    D3D9DeviceLock lock(this);
    if (PrimitiveCount == 0 || !pIndexData || !pVertexData || Stride == 0 ||
        (IndexFormat != D3DFMT_INDEX16 && IndexFormat != D3DFMT_INDEX32))
        return D3DERR_INVALIDCALL;
    UINT icount = CalcVertexCount(pt, PrimitiveCount);
    UINT vb_bytes = (MinVertexIndex + NumVertices) * Stride;
    UINT count = 0, vb_off = 0, ib_off = 0;
    ID3D11Buffer *ib_buf = NULL;
    DXGI_FORMAT ib_fmt = DXGI_FORMAT_R16_UINT;

    SafeRelease(m_state.streams[0].vb);
    SafeRelease(m_state.ib);

    if (pt == D3DPT_TRIANGLEFAN)
    {
        SimpleVec<UINT32> fan;
        fan.Reserve(PrimitiveCount * 3);
        bool is32 = (IndexFormat == D3DFMT_INDEX32);
        auto getIdx = [&](UINT i) -> UINT32 {
            return is32 ? ((const UINT32 *)pIndexData)[i] : (UINT32)((const WORD *)pIndexData)[i];
        };
        for (UINT i = 0; i < PrimitiveCount; ++i)
        {
            fan.Push(getIdx(0));
            fan.Push(getIdx(i + 1));
            fan.Push(getIdx(i + 2));
        }
        bool ok = PrepareDraw(true, pVertexData, vb_bytes, Stride, fan.data, (UINT)(fan.count * 4), D3DFMT_INDEX32,
                              pt, PrimitiveCount, &count, &vb_off, &ib_off, &ib_buf, &ib_fmt);
        if (ok && ib_buf)
        {
            m_ctx->IASetIndexBuffer(ib_buf, ib_fmt, ib_off);
            m_ctx->DrawIndexed((UINT)fan.count, 0, 0);
        }
        return ok ? D3D_OK : D3DERR_INVALIDCALL;
    }

    UINT ib_bytes = icount * (IndexFormat == D3DFMT_INDEX32 ? 4u : 2u);
    bool ok = PrepareDraw(true, pVertexData, vb_bytes, Stride, pIndexData, ib_bytes, IndexFormat,
                          pt, PrimitiveCount, &count, &vb_off, &ib_off, &ib_buf, &ib_fmt);
    if (ok && ib_buf)
    {
        m_ctx->IASetIndexBuffer(ib_buf, ib_fmt, ib_off);
        m_ctx->DrawIndexed(count, 0, 0);
    }
    return ok ? D3D_OK : D3DERR_INVALIDCALL;
}

HRESULT STDMETHODCALLTYPE D3D9Device::ProcessVertices(UINT, UINT, UINT, IDirect3DVertexBuffer9 *, IDirect3DVertexDeclaration9 *, DWORD)
{
    return D3DERR_INVALIDCALL;
}

/* Vertex Declarations, FVF, Streams, Indices */
HRESULT STDMETHODCALLTYPE D3D9Device::CreateVertexDeclaration(const D3DVERTEXELEMENT9 *elems, IDirect3DVertexDeclaration9 **pp)
{
    D3D9DeviceLock lock(this);
    if (!elems || !pp) return D3DERR_INVALIDCALL;
    D3D9VertexDeclaration *vd = new (std::nothrow) D3D9VertexDeclaration(this, elems);
    if (!vd) return E_OUTOFMEMORY;
    *pp = vd;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetVertexDeclaration(IDirect3DVertexDeclaration9 *pDecl)
{
    D3D9DeviceLock lock(this);
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) { m_recording_sb->m_has_vdecl = true; m_recording_sb->m_has_fvf = true; }
    if (pDecl) pDecl->AddRef();
    SafeRelease(st.vdecl);
    st.vdecl = (D3D9VertexDeclaration *)pDecl;
    st.fvf = 0;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetVertexDeclaration(IDirect3DVertexDeclaration9 **pp)
{
    D3D9DeviceLock lock(this);
    if (!pp) return D3DERR_INVALIDCALL;
    *pp = m_state.vdecl;
    if (*pp) (*pp)->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetFVF(DWORD FVF)
{
    D3D9DeviceLock lock(this);
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) { m_recording_sb->m_has_fvf = true; m_recording_sb->m_has_vdecl = true; }
    SafeRelease(st.vdecl);
    st.fvf = FVF;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetFVF(DWORD *pFVF)
{
    D3D9DeviceLock lock(this);
    if (!pFVF) return D3DERR_INVALIDCALL;
    *pFVF = m_state.fvf;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetStreamSource(UINT num, IDirect3DVertexBuffer9 *vb, UINT off, UINT stride)
{
    D3D9DeviceLock lock(this);
    if (num >= D3D9_MAX_STREAMS) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_stream_mask[num] = true;
    if (vb) vb->AddRef();
    SafeRelease(st.streams[num].vb);
    st.streams[num].vb = (D3D9VertexBuffer *)vb;
    st.streams[num].offset = off;
    st.streams[num].stride = stride;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetStreamSource(UINT num, IDirect3DVertexBuffer9 **vb, UINT *off, UINT *stride)
{
    D3D9DeviceLock lock(this);
    if (num >= D3D9_MAX_STREAMS || !vb) return D3DERR_INVALIDCALL;
    *vb = m_state.streams[num].vb;
    if (*vb) (*vb)->AddRef();
    if (off) *off = m_state.streams[num].offset;
    if (stride) *stride = m_state.streams[num].stride;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetStreamSourceFreq(UINT num, UINT setting)
{
    D3D9DeviceLock lock(this);
    if (num >= D3D9_MAX_STREAMS) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_stream_mask[num] = true;
    st.streams[num].freq = setting;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetStreamSourceFreq(UINT num, UINT *setting)
{
    D3D9DeviceLock lock(this);
    if (num >= D3D9_MAX_STREAMS || !setting) return D3DERR_INVALIDCALL;
    *setting = m_state.streams[num].freq ? m_state.streams[num].freq : 1;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetIndices(IDirect3DIndexBuffer9 *ib)
{
    D3D9DeviceLock lock(this);
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_ib = true;
    if (ib) ib->AddRef();
    SafeRelease(st.ib);
    st.ib = (D3D9IndexBuffer *)ib;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetIndices(IDirect3DIndexBuffer9 **ib)
{
    D3D9DeviceLock lock(this);
    if (!ib) return D3DERR_INVALIDCALL;
    *ib = m_state.ib;
    if (*ib) (*ib)->AddRef();
    return D3D_OK;
}

/* Shaders & Constants */
HRESULT STDMETHODCALLTYPE D3D9Device::CreateVertexShader(const DWORD *pFunc, IDirect3DVertexShader9 **pp)
{
    D3D9DeviceLock lock(this);
    if (!pFunc || !pp) return D3DERR_INVALIDCALL;
    *pp = NULL;
    D3D9VertexShader *vs = new (std::nothrow) D3D9VertexShader(this, pFunc);
    if (!vs) return E_OUTOFMEMORY;
    HRESULT hr = vs->Compile();
    if (FAILED(hr)) { vs->Release(); return hr; }
    *pp = vs;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetVertexShader(IDirect3DVertexShader9 *pVS)
{
    D3D9DeviceLock lock(this);
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_vs = true;
    if (pVS) pVS->AddRef();
    SafeRelease(st.vs);
    st.vs = (D3D9VertexShader *)pVS;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetVertexShader(IDirect3DVertexShader9 **pp)
{
    D3D9DeviceLock lock(this);
    if (!pp) return D3DERR_INVALIDCALL;
    *pp = m_state.vs;
    if (*pp) (*pp)->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetVertexShaderConstantF(UINT start, const float *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_VS_CONSTF || start + count > D3D9_MAX_VS_CONSTF) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_vs_const_f = true;
    memcpy(st.vs_const_f + start * 4, data, count * 16);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetVertexShaderConstantF(UINT start, float *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_VS_CONSTF || start + count > D3D9_MAX_VS_CONSTF) return D3DERR_INVALIDCALL;
    memcpy(data, m_state.vs_const_f + start * 4, count * 16);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::SetVertexShaderConstantI(UINT start, const int *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_CONSTI || start + count > D3D9_MAX_CONSTI) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_vs_const_i = true;
    memcpy(st.vs_const_i + start * 4, data, count * 16);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetVertexShaderConstantI(UINT start, int *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_CONSTI || start + count > D3D9_MAX_CONSTI) return D3DERR_INVALIDCALL;
    memcpy(data, m_state.vs_const_i + start * 4, count * 16);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::SetVertexShaderConstantB(UINT start, const BOOL *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_CONSTB || start + count > D3D9_MAX_CONSTB) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_vs_const_b = true;
    memcpy(st.vs_const_b + start, data, count * sizeof(BOOL));
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetVertexShaderConstantB(UINT start, BOOL *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_CONSTB || start + count > D3D9_MAX_CONSTB) return D3DERR_INVALIDCALL;
    memcpy(data, m_state.vs_const_b + start, count * sizeof(BOOL));
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::CreatePixelShader(const DWORD *pFunc, IDirect3DPixelShader9 **pp)
{
    D3D9DeviceLock lock(this);
    if (!pFunc || !pp) return D3DERR_INVALIDCALL;
    *pp = NULL;
    D3D9PixelShader *ps = new (std::nothrow) D3D9PixelShader(this, pFunc);
    if (!ps) return E_OUTOFMEMORY;
    HRESULT hr = ps->Compile();
    if (FAILED(hr)) { ps->Release(); return hr; }
    *pp = ps;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetPixelShader(IDirect3DPixelShader9 *pPS)
{
    D3D9DeviceLock lock(this);
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_ps = true;
    if (pPS) pPS->AddRef();
    SafeRelease(st.ps);
    st.ps = (D3D9PixelShader *)pPS;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::GetPixelShader(IDirect3DPixelShader9 **pp)
{
    D3D9DeviceLock lock(this);
    if (!pp) return D3DERR_INVALIDCALL;
    *pp = m_state.ps;
    if (*pp) (*pp)->AddRef();
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::SetPixelShaderConstantF(UINT start, const float *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_PS_CONSTF || start + count > D3D9_MAX_PS_CONSTF) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_ps_const_f = true;
    memcpy(st.ps_const_f + start * 4, data, count * 16);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetPixelShaderConstantF(UINT start, float *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_PS_CONSTF || start + count > D3D9_MAX_PS_CONSTF) return D3DERR_INVALIDCALL;
    memcpy(data, m_state.ps_const_f + start * 4, count * 16);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::SetPixelShaderConstantI(UINT start, const int *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_CONSTI || start + count > D3D9_MAX_CONSTI) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_ps_const_i = true;
    memcpy(st.ps_const_i + start * 4, data, count * 16);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetPixelShaderConstantI(UINT start, int *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_CONSTI || start + count > D3D9_MAX_CONSTI) return D3DERR_INVALIDCALL;
    memcpy(data, m_state.ps_const_i + start * 4, count * 16);
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::SetPixelShaderConstantB(UINT start, const BOOL *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_CONSTB || start + count > D3D9_MAX_CONSTB) return D3DERR_INVALIDCALL;
    D3D9DeviceState &st = m_recording_sb ? m_recording_sb->m_state : m_state;
    if (m_recording_sb) m_recording_sb->m_has_ps_const_b = true;
    memcpy(st.ps_const_b + start, data, count * sizeof(BOOL));
    return D3D_OK;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetPixelShaderConstantB(UINT start, BOOL *data, UINT count)
{
    D3D9DeviceLock lock(this);
    if (!data || start >= D3D9_MAX_CONSTB || start + count > D3D9_MAX_CONSTB) return D3DERR_INVALIDCALL;
    memcpy(data, m_state.ps_const_b + start, count * sizeof(BOOL));
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Device::DrawRectPatch(UINT, const float *, const D3DRECTPATCH_INFO *) { return D3DERR_INVALIDCALL; }
HRESULT STDMETHODCALLTYPE D3D9Device::DrawTriPatch(UINT, const float *, const D3DTRIPATCH_INFO *) { return D3DERR_INVALIDCALL; }
HRESULT STDMETHODCALLTYPE D3D9Device::DeletePatch(UINT) { return D3D_OK; }

HRESULT STDMETHODCALLTYPE D3D9Device::CreateQuery(D3DQUERYTYPE Type, IDirect3DQuery9 **pp)
{
    D3D9DeviceLock lock(this);
    if (!pp)
    {
        switch (Type)
        {
            case D3DQUERYTYPE_EVENT: case D3DQUERYTYPE_OCCLUSION: case D3DQUERYTYPE_TIMESTAMP:
            case D3DQUERYTYPE_TIMESTAMPDISJOINT: case D3DQUERYTYPE_TIMESTAMPFREQ: case D3DQUERYTYPE_VCACHE:
                return D3D_OK;
            default:
                return D3DERR_NOTAVAILABLE;
        }
    }
    *pp = NULL;
    D3D9Query *q = new (std::nothrow) D3D9Query(this, Type);
    if (!q) return E_OUTOFMEMORY;
    HRESULT hr = q->Initialize();
    if (FAILED(hr)) { q->Release(); return hr; }
    *pp = q;
    return D3D_OK;
}

/* IDirect3DDevice9Ex */
HRESULT STDMETHODCALLTYPE D3D9Device::SetConvolutionMonoKernel(UINT, UINT, float *, float *) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::ComposeRects(IDirect3DSurface9 *, IDirect3DSurface9 *, IDirect3DVertexBuffer9 *, UINT, IDirect3DVertexBuffer9 *, D3DCOMPOSERECTSOP, int, int) { return D3DERR_INVALIDCALL; }
HRESULT STDMETHODCALLTYPE D3D9Device::PresentEx(const RECT *s, const RECT *d, HWND h, const RGNDATA *rg, DWORD f)
{
    D3D9DeviceLock lock(this);
    return m_implicit_swapchain ? m_implicit_swapchain->Present(s, d, h, rg, f) : D3DERR_INVALIDCALL;
}
HRESULT STDMETHODCALLTYPE D3D9Device::GetGPUThreadPriority(INT *p) { D3D9DeviceLock lock(this); if (!p) return D3DERR_INVALIDCALL; *p = m_gpu_priority; return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::SetGPUThreadPriority(INT p) { D3D9DeviceLock lock(this); if (p < -7 || p > 7) return D3DERR_INVALIDCALL; m_gpu_priority = p; return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::WaitForVBlank(UINT) { return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::CheckResourceResidency(IDirect3DResource9 **, UINT32) { return S_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::SetMaximumFrameLatency(UINT m) { D3D9DeviceLock lock(this); m_max_frame_latency = m ? m : 3; return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::GetMaximumFrameLatency(UINT *m) { D3D9DeviceLock lock(this); if (!m) return D3DERR_INVALIDCALL; *m = m_max_frame_latency; return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::CheckDeviceState(HWND) { return S_OK; }
HRESULT STDMETHODCALLTYPE D3D9Device::ResetEx(D3DPRESENT_PARAMETERS *pp, D3DDISPLAYMODEEX *) { return Reset(pp); }
HRESULT STDMETHODCALLTYPE D3D9Device::GetDisplayModeEx(UINT iSC, D3DDISPLAYMODEEX *m, D3DDISPLAYROTATION *r)
{
    D3D9DeviceLock lock(this);
    return (iSC == 0 && m_implicit_swapchain) ? m_implicit_swapchain->GetDisplayModeEx(m, r) : D3DERR_INVALIDCALL;
}
