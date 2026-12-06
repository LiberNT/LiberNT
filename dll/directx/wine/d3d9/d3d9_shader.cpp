/*
 * PROJECT:     LiberNT Direct3D 9
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     SM1/SM2/SM3 bytecode to HLSL/SM4 translator and FFP shader generator
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#include "d3d9_private.h"
#include <stdarg.h>

/* ============================================================================
 * Growable String Builder
 * ============================================================================ */

struct StrBuf
{
    char *buf = NULL;
    size_t len = 0;
    size_t cap = 0;

    ~StrBuf() { free(buf); }
    bool Reserve(size_t need)
    {
        if (need <= cap) return true;
        size_t nc = cap ? cap * 2 : 1024;
        while (nc < need) nc *= 2;
        char *p = (char *)realloc(buf, nc);
        if (!p) return false;
        buf = p;
        cap = nc;
        return true;
    }
    void Append(const char *s)
    {
        size_t n = strlen(s);
        if (!Reserve(len + n + 1)) return;
        memcpy(buf + len, s, n + 1);
        len += n;
    }
    void Appendf(const char *fmt, ...)
    {
        char tmp[1024];
        va_list ap;
        va_start(ap, fmt);
        int n = vsnprintf(tmp, sizeof(tmp), fmt, ap);
        va_end(ap);
        if (n <= 0) return;
        size_t sn = (size_t)n;
        if (sn >= sizeof(tmp)) sn = sizeof(tmp) - 1;
        if (!Reserve(len + sn + 1)) return;
        memcpy(buf + len, tmp, sn);
        len += sn;
        buf[len] = '\0';
    }
};

HRESULT D3D9CompileHLSL(const char *hlsl, size_t len, const char *entry, const char *target, ID3DBlob **blob)
{
    if (!hlsl || !entry || !target || !blob)
        return E_INVALIDARG;
    *blob = NULL;
    ID3DBlob *err = NULL;
    HRESULT hr = D3DCompile(hlsl, len, "d3d9_translated", NULL, NULL, entry, target,
                            D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, blob, &err);
    if (FAILED(hr) && err)
        OutputDebugStringA((const char *)err->GetBufferPointer());
    SafeRelease(err);
    return hr;
}

/* ============================================================================
 * Shared HLSL Helpers (Alpha Test, Clip Planes, Depth Texture Replication)
 * ============================================================================ */

static const char g_PSCommonHeader[] =
"cbuffer PSConstF : register(b0) { float4 c[224]; };\n"
"cbuffer PSMisc : register(b1) {\n"
"    float4 alphaTest;\n"     /* x=enable, y=func(1..8), z=ref(0..1), w=unused */
"    float4 tfactor;\n"
"    float4 fogColor;\n"      /* rgb=color, w=fogEnable */
"    uint4 depthTexMask;\n"   /* x=bitmask of depth/INTZ textures in slots 0..15 */
"    int4 ci[16];\n"
"    uint4 cb[4];\n"
"};\n"
"Texture2D tex2d_0 : register(t0); Texture2D tex2d_1 : register(t1);\n"
"Texture2D tex2d_2 : register(t2); Texture2D tex2d_3 : register(t3);\n"
"Texture2D tex2d_4 : register(t4); Texture2D tex2d_5 : register(t5);\n"
"Texture2D tex2d_6 : register(t6); Texture2D tex2d_7 : register(t7);\n"
"Texture2D tex2d_8 : register(t8); Texture2D tex2d_9 : register(t9);\n"
"Texture2D tex2d_10 : register(t10); Texture2D tex2d_11 : register(t11);\n"
"Texture2D tex2d_12 : register(t12); Texture2D tex2d_13 : register(t13);\n"
"Texture2D tex2d_14 : register(t14); Texture2D tex2d_15 : register(t15);\n"
"TextureCube texCube_0 : register(t16); TextureCube texCube_1 : register(t17);\n"
"TextureCube texCube_2 : register(t18); TextureCube texCube_3 : register(t19);\n"
"TextureCube texCube_4 : register(t20); TextureCube texCube_5 : register(t21);\n"
"TextureCube texCube_6 : register(t22); TextureCube texCube_7 : register(t23);\n"
"Texture3D tex3d_0 : register(t24); Texture3D tex3d_1 : register(t25);\n"
"Texture3D tex3d_2 : register(t26); Texture3D tex3d_3 : register(t27);\n"
"SamplerState smp_0 : register(s0); SamplerState smp_1 : register(s1);\n"
"SamplerState smp_2 : register(s2); SamplerState smp_3 : register(s3);\n"
"SamplerState smp_4 : register(s4); SamplerState smp_5 : register(s5);\n"
"SamplerState smp_6 : register(s6); SamplerState smp_7 : register(s7);\n"
"SamplerState smp_8 : register(s8); SamplerState smp_9 : register(s9);\n"
"SamplerState smp_10 : register(s10); SamplerState smp_11 : register(s11);\n"
"SamplerState smp_12 : register(s12); SamplerState smp_13 : register(s13);\n"
"SamplerState smp_14 : register(s14); SamplerState smp_15 : register(s15);\n"
"void ApplyAlphaTest(float a) {\n"
"    if (alphaTest.x > 0.5) {\n"
"        int f = (int)(alphaTest.y + 0.5);\n"
"        int ai = (int)floor(saturate(a) * 255.0 + 0.5);\n"
"        int ri = (int)(alphaTest.z + 0.5);\n"
"        bool ok = true;\n"
"        if (f == 1) ok = false;\n"
"        else if (f == 2) ok = (ai < ri);\n"
"        else if (f == 3) ok = (ai == ri);\n"
"        else if (f == 4) ok = (ai <= ri);\n"
"        else if (f == 5) ok = (ai > ri);\n"
"        else if (f == 6) ok = (ai != ri);\n"
"        else if (f == 7) ok = (ai >= ri);\n"
"        if (!ok) discard;\n"
"    }\n"
"}\n"
"float4 ApplyDepthRep(uint idx, float4 v) {\n"
"    return ((depthTexMask.x & (1u << idx)) != 0u) ? v.xxxx : v;\n"
"}\n";

static const char g_VSCommonHeader[] =
"cbuffer VSConstF : register(b0) { float4 c[256]; };\n"
"cbuffer VSMisc : register(b1) {\n"
"    float4 clipPlanes[6];\n"
"    float4 vpParams;\n"      /* x=1/w, y=1/h, z=vpX, w=vpY */
"    float4 miscFlags;\n"     /* x=clipMask, y=halfPixel, z=fogStart, w=fogEnd */
"    int4 ci[16];\n"
"    uint4 cb[4];\n"
"};\n"
"Texture2D vtex2d_0 : register(t0); Texture2D vtex2d_1 : register(t1);\n"
"Texture2D vtex2d_2 : register(t2); Texture2D vtex2d_3 : register(t3);\n"
"SamplerState vsmp_0 : register(s0); SamplerState vsmp_1 : register(s1);\n"
"SamplerState vsmp_2 : register(s2); SamplerState vsmp_3 : register(s3);\n";

/* ============================================================================
 * D3D9 Bytecode Token Decoder (SM1 / SM2 / SM3 -> HLSL -> SM4 DXBC)
 * ============================================================================ */

static inline UINT RegType(DWORD tok)
{
    return ((tok & D3DSP_REGTYPE_MASK) >> D3DSP_REGTYPE_SHIFT) |
           ((tok & D3DSP_REGTYPE_MASK2) >> D3DSP_REGTYPE_SHIFT2);
}

static inline UINT RegNum(DWORD tok)
{
    return tok & D3DSP_REGNUM_MASK;
}

static const char *UsageSemanticName(UINT usage)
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

static void FormatWriteMask(DWORD dst_tok, char out[8])
{
    DWORD m = dst_tok & D3DSP_WRITEMASK_ALL;
    int p = 0;
    if (m == 0 || m == D3DSP_WRITEMASK_ALL)
    {
        strcpy(out, "xyzw");
        return;
    }
    if (m & D3DSP_WRITEMASK_0) out[p++] = 'x';
    if (m & D3DSP_WRITEMASK_1) out[p++] = 'y';
    if (m & D3DSP_WRITEMASK_2) out[p++] = 'z';
    if (m & D3DSP_WRITEMASK_3) out[p++] = 'w';
    out[p] = '\0';
}

static void FormatSwizzle(DWORD src_tok, char out[8])
{
    static const char ch[4] = {'x', 'y', 'z', 'w'};
    DWORD sw = (src_tok & D3DVS_SWIZZLE_MASK) >> D3DVS_SWIZZLE_SHIFT;
    out[0] = ch[(sw >> 0) & 3];
    out[1] = ch[(sw >> 2) & 3];
    out[2] = ch[(sw >> 4) & 3];
    out[3] = ch[(sw >> 6) & 3];
    out[4] = '\0';
}

struct ShaderDecl
{
    UINT reg_type;
    UINT reg_num;
    UINT usage;
    UINT usage_idx;
    UINT tex_type;
    bool valid;
};

struct DefConstF
{
    UINT reg;
    float v[4];
};
struct DefConstI
{
    UINT reg;
    int v[4];
};
struct DefConstB
{
    UINT reg;
    BOOL v;
};

static UINT CountInstructionTokens(const DWORD *tokens, UINT pos, UINT count, UINT major)
{
    DWORD op_tok = tokens[pos];
    UINT op = op_tok & D3DSI_OPCODE_MASK;
    if (op == D3DSIO_COMMENT)
        return 1 + ((op_tok & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT);
    if (op == D3DSIO_END)
        return 1;
    if (major >= 2)
    {
        UINT len = (op_tok & D3DSI_INSTLENGTH_MASK) >> D3DSI_INSTLENGTH_SHIFT;
        return 1 + len;
    }
    /* SM1 fallback lengths */
    switch (op)
    {
        case D3DSIO_NOP: case D3DSIO_ELSE: case D3DSIO_ENDIF: case D3DSIO_ENDLOOP: case D3DSIO_ENDREP:
            return 1;
        case D3DSIO_TEXKILL: case D3DSIO_TEXCOORD: case D3DSIO_TEX:
            return 2;
        case D3DSIO_MOV: case D3DSIO_RCP: case D3DSIO_RSQ: case D3DSIO_EXP: case D3DSIO_EXPP:
        case D3DSIO_LOG: case D3DSIO_LOGP: case D3DSIO_FRC: case D3DSIO_LIT: case D3DSIO_MOVA:
        case D3DSIO_NRM: case D3DSIO_ABS: case D3DSIO_DCL:
            return 3;
        case D3DSIO_ADD: case D3DSIO_SUB: case D3DSIO_MUL: case D3DSIO_DP3: case D3DSIO_DP4:
        case D3DSIO_MIN: case D3DSIO_MAX: case D3DSIO_SLT: case D3DSIO_SGE: case D3DSIO_DST:
        case D3DSIO_M4x4: case D3DSIO_M4x3: case D3DSIO_M3x4: case D3DSIO_M3x3: case D3DSIO_M3x2:
        case D3DSIO_POW: case D3DSIO_CRS: case D3DSIO_TEXM3x2PAD:
        case D3DSIO_TEXM3x2TEX: case D3DSIO_TEXM3x3PAD: case D3DSIO_TEXM3x3TEX:
            return 4;
        case D3DSIO_MAD: case D3DSIO_LRP: case D3DSIO_CMP: case D3DSIO_CND: case D3DSIO_DP2ADD:
        case D3DSIO_SINCOS:
            return 5;
        case D3DSIO_DEF:
            return 6;
        default:
            /* Scan until next opcode (bit 31 == 0) */
            {
                UINT n = 1;
                while (pos + n < count && (tokens[pos + n] & 0x80000000u))
                    n++;
                return n;
            }
    }
}

static bool HasRelativeAddr(DWORD tok, UINT major)
{
    return major >= 2 && (tok & D3DSHADER_ADDRMODE_RELATIVE) != 0;
}

static bool DecodeFloatConstReg(UINT rt, UINT rn, UINT *out_idx)
{
    switch (rt)
    {
        case D3DSPR_CONST:  *out_idx = rn; return true;
        case D3DSPR_CONST2: *out_idx = rn + 2048u; return true;
        case D3DSPR_CONST3: *out_idx = rn + 4096u; return true;
        case D3DSPR_CONST4: *out_idx = rn + 6144u; return true;
        default: return false;
    }
}

static bool FindDefConstF(const SimpleVec<DefConstF> &defs_f, UINT idx)
{
    for (size_t i = 0; i < defs_f.count; ++i)
    {
        if (defs_f[i].reg == idx)
            return true;
    }
    return false;
}

static void FormatConstRegAccess(bool is_ps, UINT idx, const SimpleVec<DefConstF> &defs_f, char out[64])
{
    UINT max_c = is_ps ? 224u : 256u;
    if (FindDefConstF(defs_f, idx))
        _snprintf(out, 63, "dc%u", idx);
    else if (idx < max_c)
        _snprintf(out, 63, "c[%u]", idx);
    else
        strcpy(out, "float4(0,0,0,0)");
}

static void FormatSrcReg(bool is_ps, UINT major, DWORD tok, DWORD rel_tok, bool has_rel,
                         const SimpleVec<DefConstF> &defs_f, char out[128])
{
    UINT rt = RegType(tok);
    UINT rn = RegNum(tok);
    char base[64];
    char rel[32] = "";
    if (has_rel)
    {
        UINT rrt = RegType(rel_tok);
        char rsw[8];
        FormatSwizzle(rel_tok, rsw);
        if (rrt == D3DSPR_LOOP)
            strcpy(rel, " + aL");
        else
            _snprintf(rel, sizeof(rel) - 1, " + a0.%c", rsw[0]);
    }

    switch (rt)
    {
        case D3DSPR_TEMP:
            _snprintf(base, sizeof(base) - 1, "r%u", rn);
            break;
        case D3DSPR_INPUT:
            _snprintf(base, sizeof(base) - 1, "v%u", rn);
            break;
        case D3DSPR_CONST:
        case D3DSPR_CONST2:
        case D3DSPR_CONST3:
        case D3DSPR_CONST4:
        {
            UINT cidx = 0;
            UINT max_c = is_ps ? 224u : 256u;
            if (DecodeFloatConstReg(rt, rn, &cidx))
            {
                if (has_rel)
                    _snprintf(base, sizeof(base) - 1, "c[clamp((int)(%u%s), 0, %u)]", cidx, rel, max_c - 1u);
                else
                    FormatConstRegAccess(is_ps, cidx, defs_f, base);
            }
            else
            {
                strcpy(base, "float4(0,0,0,0)");
            }
            break;
        }
        case D3DSPR_CONSTINT:
            _snprintf(base, sizeof(base) - 1, "float4(ci[%u])", rn < 16u ? rn : 0u);
            break;
        case D3DSPR_TEXTURE: /* Also D3DSPR_ADDR (a0) in VS */
            if (is_ps)
                _snprintf(base, sizeof(base) - 1, "t%u", rn < 8u ? rn : 0u);
            else
                strcpy(base, "float4(a0)");
            break;
        case D3DSPR_LOOP:
            strcpy(base, "float4(aL, aL, aL, aL)");
            break;
        case D3DSPR_MISCTYPE:
            if (rn == D3DSMO_POSITION) strcpy(base, "vPos");
            else strcpy(base, "vFace");
            break;
        case D3DSPR_SAMPLER:
            _snprintf(base, sizeof(base) - 1, "%u", rn < 16u ? rn : 0u);
            break;
        default:
            strcpy(base, "float4(0,0,0,1)");
            break;
    }

    char sw[8];
    FormatSwizzle(tok, sw);
    char expr[96];
    if (rt == D3DSPR_SAMPLER)
        strcpy(expr, base);
    else
        _snprintf(expr, sizeof(expr) - 1, "(%s).%s", base, sw);

    DWORD mod = tok & D3DSP_SRCMOD_MASK;
    switch (mod)
    {
        case D3DSPSM_NEG:     _snprintf(out, 127, "(-(%s))", expr); break;
        case D3DSPSM_BIAS:    _snprintf(out, 127, "((%s) - 0.5)", expr); break;
        case D3DSPSM_BIASNEG: _snprintf(out, 127, "(-((%s) - 0.5))", expr); break;
        case D3DSPSM_SIGN:    _snprintf(out, 127, "((%s) * 2.0 - 1.0)", expr); break;
        case D3DSPSM_SIGNNEG: _snprintf(out, 127, "(-((%s) * 2.0 - 1.0))", expr); break;
        case D3DSPSM_COMP:    _snprintf(out, 127, "(1.0 - (%s))", expr); break;
        case D3DSPSM_X2:      _snprintf(out, 127, "((%s) * 2.0)", expr); break;
        case D3DSPSM_X2NEG:   _snprintf(out, 127, "(-((%s) * 2.0))", expr); break;
        case D3DSPSM_DZ:      _snprintf(out, 127, "((%s) / ((%s).z != 0.0 ? (%s).z : 1.0))", expr, base, base); break;
        case D3DSPSM_DW:      _snprintf(out, 127, "((%s) / ((%s).w != 0.0 ? (%s).w : 1.0))", expr, base, base); break;
        case D3DSPSM_ABS:     _snprintf(out, 127, "abs(%s)", expr); break;
        case D3DSPSM_ABSNEG:  _snprintf(out, 127, "(-abs(%s))", expr); break;
        case D3DSPSM_NOT:     _snprintf(out, 127, "(1.0 - (%s))", expr); break;
        default:              strncpy(out, expr, 127); out[127] = '\0'; break;
    }
    (void)major;
}

static void FormatDstReg(bool is_ps, UINT major, DWORD tok, char name[32])
{
    UINT rt = RegType(tok);
    UINT rn = RegNum(tok);
    switch (rt)
    {
        case D3DSPR_TEMP:       _snprintf(name, 31, "r%u", rn < 32u ? rn : 0u); break;
        case D3DSPR_ADDR:       strcpy(name, is_ps ? "t0" : "a0"); break;
        case D3DSPR_RASTOUT:
            if (rn == D3DSRO_POSITION) strcpy(name, "oPos");
            else if (rn == D3DSRO_FOG) strcpy(name, "oFog");
            else strcpy(name, "oPts");
            break;
        case D3DSPR_ATTROUT:    _snprintf(name, 31, "oD%u", rn < 2u ? rn : 0u); break;
        case D3DSPR_OUTPUT:     /* Also D3DSPR_TEXCRDOUT in VS 1/2 */
            if (!is_ps && major < 3)
                _snprintf(name, 31, "oT%u", rn < 8u ? rn : 0u);
            else
                _snprintf(name, 31, "o%u", rn < 12u ? rn : 0u);
            break;
        case D3DSPR_COLOROUT:   _snprintf(name, 31, "oC%u", rn < 4u ? rn : 0u); break;
        case D3DSPR_DEPTHOUT:   strcpy(name, "oDepth"); break;
        default:                strcpy(name, "r0"); break;
    }
}

static void EmitAssign(StrBuf &sb, bool is_ps, UINT major, DWORD dst_tok, const char *rhs_vec4)
{
    char dst[32], mask[8];
    FormatDstReg(is_ps, major, dst_tok, dst);
    FormatWriteMask(dst_tok, mask);
    bool sat = (dst_tok & D3DSPDM_SATURATE) != 0;
    DWORD shift = (dst_tok & D3DSP_DSTSHIFT_MASK) >> D3DSP_DSTSHIFT_SHIFT;

    char scaled[512];
    if (shift == 1) _snprintf(scaled, sizeof(scaled) - 1, "((%s) * 2.0)", rhs_vec4);
    else if (shift == 2) _snprintf(scaled, sizeof(scaled) - 1, "((%s) * 4.0)", rhs_vec4);
    else if (shift == 3) _snprintf(scaled, sizeof(scaled) - 1, "((%s) * 8.0)", rhs_vec4);
    else if (shift == 15) _snprintf(scaled, sizeof(scaled) - 1, "((%s) * 0.5)", rhs_vec4);
    else if (shift == 14) _snprintf(scaled, sizeof(scaled) - 1, "((%s) * 0.25)", rhs_vec4);
    else strncpy(scaled, rhs_vec4, sizeof(scaled) - 1);
    scaled[sizeof(scaled) - 1] = '\0';

    if (strcmp(dst, "a0") == 0)
    {
        sb.Appendf("    a0.%s = (int4)(round(%s)).%s;\n", mask, scaled, mask);
    }
    else if (strcmp(dst, "oDepth") == 0)
    {
        sb.Appendf("    oDepth = (%s).x;\n", scaled);
    }
    else if (sat)
    {
        sb.Appendf("    %s.%s = saturate((%s).%s);\n", dst, mask, scaled, mask);
    }
    else
    {
        sb.Appendf("    %s.%s = (%s).%s;\n", dst, mask, scaled, mask);
    }
}

static HRESULT TranslateShaderCommon(const DWORD *tokens, UINT token_count, bool is_ps,
                                     StrBuf &hlsl, UINT *out_sampler_mask, bool *out_uses_pos_t)
{
    if (!tokens || token_count < 2)
        return D3DERR_INVALIDCALL;
    DWORD ver = tokens[0];
    UINT major = D3DSHADER_VERSION_MAJOR(ver);
    bool tok_is_ps = ((ver & 0xFFFF0000u) == 0xFFFF0000u);
    if (tok_is_ps != is_ps)
        return D3DERR_INVALIDCALL;

    ShaderDecl in_decls[16] = {};
    ShaderDecl out_decls[12] = {};
    UINT sampler_type[16] = {}; /* 0=2D, 1=Cube, 2=Volume */
    UINT sampler_mask = 0;
    SimpleVec<DefConstF> defs_f;
    SimpleVec<DefConstI> defs_i;
    SimpleVec<DefConstB> defs_b;
    bool uses_depth_out = false;
    bool uses_vface = false;
    UINT max_color_out = 1;
    bool uses_pos_t = false;

    /* Pass 1: Collect declarations, def constants, sampler types, and outputs. */
    UINT pos = 1;
    while (pos < token_count)
    {
        DWORD op_tok = tokens[pos];
        UINT op = op_tok & D3DSI_OPCODE_MASK;
        if (op == D3DSIO_END)
            break;
        UINT step = CountInstructionTokens(tokens, pos, token_count, major);
        if (pos + step > token_count)
            break;

        if (op == D3DSIO_DCL && step >= 3)
        {
            DWORD dcl_tok = tokens[pos + 1];
            DWORD reg_tok = tokens[pos + 2];
            UINT rt = RegType(reg_tok);
            UINT rn = RegNum(reg_tok);
            if (rt == D3DSPR_SAMPLER && rn < 16)
            {
                DWORD tt = dcl_tok & D3DSP_TEXTURETYPE_MASK;
                if (tt == D3DSTT_CUBE) sampler_type[rn] = 1;
                else if (tt == D3DSTT_VOLUME) sampler_type[rn] = 2;
                else sampler_type[rn] = 0;
                sampler_mask |= (1u << rn);
            }
            else if (rt == D3DSPR_INPUT && rn < 16)
            {
                in_decls[rn].valid = true;
                in_decls[rn].reg_type = rt;
                in_decls[rn].reg_num = rn;
                in_decls[rn].usage = (dcl_tok & D3DSP_DCL_USAGE_MASK) >> D3DSP_DCL_USAGE_SHIFT;
                in_decls[rn].usage_idx = (dcl_tok & D3DSP_DCL_USAGEINDEX_MASK) >> D3DSP_DCL_USAGEINDEX_SHIFT;
                if (in_decls[rn].usage == D3DDECLUSAGE_POSITIONT)
                    uses_pos_t = true;
            }
            else if (rt == D3DSPR_OUTPUT && rn < 12)
            {
                out_decls[rn].valid = true;
                out_decls[rn].reg_type = rt;
                out_decls[rn].reg_num = rn;
                out_decls[rn].usage = (dcl_tok & D3DSP_DCL_USAGE_MASK) >> D3DSP_DCL_USAGE_SHIFT;
                out_decls[rn].usage_idx = (dcl_tok & D3DSP_DCL_USAGEINDEX_MASK) >> D3DSP_DCL_USAGEINDEX_SHIFT;
            }
            else if (rt == D3DSPR_MISCTYPE)
            {
                if (rn != D3DSMO_POSITION) uses_vface = true;
            }
        }
        else if (op == D3DSIO_DEF && step >= 6)
        {
            UINT cidx = 0;
            if (DecodeFloatConstReg(RegType(tokens[pos + 1]), RegNum(tokens[pos + 1]), &cidx))
            {
                bool updated = false;
                for (size_t di = 0; di < defs_f.count; ++di)
                {
                    if (defs_f[di].reg == cidx)
                    {
                        memcpy(defs_f[di].v, &tokens[pos + 2], 16);
                        updated = true;
                        break;
                    }
                }
                if (!updated)
                {
                    DefConstF d = {};
                    d.reg = cidx;
                    memcpy(d.v, &tokens[pos + 2], 16);
                    defs_f.Push(d);
                }
            }
        }
        else if (op == D3DSIO_DEFI && step >= 6)
        {
            DefConstI d = {};
            d.reg = RegNum(tokens[pos + 1]);
            memcpy(d.v, &tokens[pos + 2], 16);
            defs_i.Push(d);
        }
        else if (op == D3DSIO_DEFB && step >= 3)
        {
            DefConstB d = {};
            d.reg = RegNum(tokens[pos + 1]);
            d.v = tokens[pos + 2] ? TRUE : FALSE;
            defs_b.Push(d);
        }
        else if (op != D3DSIO_COMMENT && step >= 2)
        {
            UINT dst_rt = RegType(tokens[pos + 1]);
            UINT dst_rn = RegNum(tokens[pos + 1]);
            if (dst_rt == D3DSPR_DEPTHOUT) uses_depth_out = true;
            if (dst_rt == D3DSPR_COLOROUT && dst_rn + 1 > max_color_out && dst_rn < 4)
                max_color_out = dst_rn + 1;
        }
        pos += step;
    }

    if (out_sampler_mask) *out_sampler_mask = sampler_mask;
    if (out_uses_pos_t) *out_uses_pos_t = uses_pos_t;

    /* Emit header & structs */
    hlsl.Append(is_ps ? g_PSCommonHeader : g_VSCommonHeader);

    if (!is_ps)
    {
        hlsl.Append("struct VSIn {\n");
        bool any_in = false;
        for (UINT i = 0; i < 16; ++i)
        {
            if (in_decls[i].valid)
            {
                hlsl.Appendf("    float4 v%u : %s%u;\n", i, UsageSemanticName(in_decls[i].usage), in_decls[i].usage_idx);
                any_in = true;
            }
        }
        if (!any_in)
            hlsl.Append("    float4 v0 : POSITION0;\n");
        hlsl.Append("};\n");

        hlsl.Append("struct VSOut {\n"
                    "    float4 pos : SV_Position;\n"
                    "    float4 col0 : COLOR0;\n"
                    "    float4 col1 : COLOR1;\n"
                    "    float4 tc0 : TEXCOORD0;\n"
                    "    float4 tc1 : TEXCOORD1;\n"
                    "    float4 tc2 : TEXCOORD2;\n"
                    "    float4 tc3 : TEXCOORD3;\n"
                    "    float4 tc4 : TEXCOORD4;\n"
                    "    float4 tc5 : TEXCOORD5;\n"
                    "    float4 tc6 : TEXCOORD6;\n"
                    "    float4 tc7 : TEXCOORD7;\n"
                    "    float4 clip0 : SV_ClipDistance0;\n"
                    "    float2 clip1 : SV_ClipDistance1;\n"
                    "};\n"
                    "VSOut main(VSIn inp) {\n");
    }
    else
    {
        hlsl.Append("struct PSIn {\n"
                    "    float4 pos : SV_Position;\n"
                    "    float4 col0 : COLOR0;\n"
                    "    float4 col1 : COLOR1;\n"
                    "    float4 tc0 : TEXCOORD0;\n"
                    "    float4 tc1 : TEXCOORD1;\n"
                    "    float4 tc2 : TEXCOORD2;\n"
                    "    float4 tc3 : TEXCOORD3;\n"
                    "    float4 tc4 : TEXCOORD4;\n"
                    "    float4 tc5 : TEXCOORD5;\n"
                    "    float4 tc6 : TEXCOORD6;\n"
                    "    float4 tc7 : TEXCOORD7;\n");
        if (uses_vface)
            hlsl.Append("    bool isFront : SV_IsFrontFace;\n");
        hlsl.Append("};\nstruct PSOut {\n");
        for (UINT i = 0; i < max_color_out; ++i)
            hlsl.Appendf("    float4 c%u : SV_Target%u;\n", i, i);
        if (uses_depth_out)
            hlsl.Append("    float depth : SV_Depth;\n");
        hlsl.Append("};\nPSOut main(PSIn inp) {\n");
    }

    /* Declare inline def constants */
    for (size_t i = 0; i < defs_f.count; ++i)
    {
        hlsl.Appendf("    const float4 dc%u = float4(%.9g, %.9g, %.9g, %.9g);\n",
                     defs_f[i].reg, defs_f[i].v[0], defs_f[i].v[1], defs_f[i].v[2], defs_f[i].v[3]);
    }

    /* Declare temps & registers */
    for (UINT i = 0; i < 32; ++i)
        hlsl.Appendf("    float4 r%u = float4(0,0,0,0);\n", i);
    hlsl.Append("    int4 a0 = int4(0,0,0,0);\n    int aL = 0;\n");

    if (!is_ps)
    {
        for (UINT i = 0; i < 16; ++i)
        {
            if (in_decls[i].valid)
                hlsl.Appendf("    float4 v%u = inp.v%u;\n", i, i);
            else
                hlsl.Appendf("    float4 v%u = float4(0,0,0,1);\n", i);
        }
        hlsl.Append("    float4 oPos = float4(0,0,0,1);\n"
                    "    float4 oD0 = float4(1,1,1,1), oD1 = float4(0,0,0,0);\n"
                    "    float4 oFog = float4(1,1,1,1), oPts = float4(1,1,1,1);\n");
        for (UINT i = 0; i < 8; ++i)
            hlsl.Appendf("    float4 oT%u = float4(0,0,0,0);\n", i);
        for (UINT i = 0; i < 12; ++i)
            hlsl.Appendf("    float4 o%u = float4(0,0,0,0);\n", i);
    }
    else
    {
        hlsl.Append("    float4 vPos = inp.pos;\n");
        if (uses_vface)
            hlsl.Append("    float4 vFace = inp.isFront ? float4(1,1,1,1) : float4(-1,-1,-1,-1);\n");
        else
            hlsl.Append("    float4 vFace = float4(1,1,1,1);\n");
        if (major < 3)
        {
            hlsl.Append("    float4 v0 = inp.col0, v1 = inp.col1;\n");
            for (UINT i = 0; i < 8; ++i)
                hlsl.Appendf("    float4 t%u = inp.tc%u;\n", i, i);
        }
        else
        {
            for (UINT i = 0; i < 12; ++i)
            {
                if (in_decls[i].valid)
                {
                    if (in_decls[i].usage == D3DDECLUSAGE_COLOR && in_decls[i].usage_idx == 0)
                        hlsl.Appendf("    float4 v%u = inp.col0;\n", i);
                    else if (in_decls[i].usage == D3DDECLUSAGE_COLOR && in_decls[i].usage_idx == 1)
                        hlsl.Appendf("    float4 v%u = inp.col1;\n", i);
                    else if (in_decls[i].usage == D3DDECLUSAGE_TEXCOORD && in_decls[i].usage_idx < 8)
                        hlsl.Appendf("    float4 v%u = inp.tc%u;\n", i, in_decls[i].usage_idx);
                    else
                        hlsl.Appendf("    float4 v%u = float4(0,0,0,1);\n", i);
                }
                else
                {
                    hlsl.Appendf("    float4 v%u = float4(0,0,0,1);\n", i);
                }
            }
        }
        for (UINT i = 0; i < 4; ++i)
            hlsl.Appendf("    float4 oC%u = float4(0,0,0,1);\n", i);
        hlsl.Append("    float oDepth = 0.0;\n");
    }

    /* Pass 2: Translate instructions */
    pos = 1;
    UINT loop_depth = 0;
    while (pos < token_count)
    {
        DWORD op_tok = tokens[pos];
        UINT op = op_tok & D3DSI_OPCODE_MASK;
        if (op == D3DSIO_END)
            break;
        UINT step = CountInstructionTokens(tokens, pos, token_count, major);
        if (pos + step > token_count)
            break;

        if (op == D3DSIO_COMMENT || op == D3DSIO_DCL || op == D3DSIO_DEF ||
            op == D3DSIO_DEFI || op == D3DSIO_DEFB || op == D3DSIO_NOP || op == D3DSIO_PHASE)
        {
            pos += step;
            continue;
        }

        /* Unpack destination and source tokens (handling optional relative-address tokens) */
        UINT idx = pos + 1;
        DWORD dst_tok = 0;
        bool has_dst = !(op == D3DSIO_IF || op == D3DSIO_IFC || op == D3DSIO_ELSE || op == D3DSIO_ENDIF ||
                         op == D3DSIO_REP || op == D3DSIO_ENDREP || op == D3DSIO_LOOP || op == D3DSIO_ENDLOOP ||
                         op == D3DSIO_BREAK || op == D3DSIO_BREAKC || op == D3DSIO_TEXKILL || op == D3DSIO_RET);
        if (has_dst && idx < pos + step)
        {
            dst_tok = tokens[idx++];
            if (HasRelativeAddr(dst_tok, major) && idx < pos + step)
                idx++;
        }

        char s[4][128] = {{0}};
        DWORD stok[4] = {};
        UINT nsrc = 0;
        while (idx < pos + step && nsrc < 4)
        {
            DWORD t = tokens[idx++];
            DWORD rt = 0;
            bool hr = false;
            if (HasRelativeAddr(t, major) && idx < pos + step)
            {
                rt = tokens[idx++];
                hr = true;
            }
            stok[nsrc] = t;
            FormatSrcReg(is_ps, major, t, rt, hr, defs_f, s[nsrc]);
            nsrc++;
        }

        char rhs[512];
        switch (op)
        {
            case D3DSIO_MOV:
            case D3DSIO_MOVA:
                EmitAssign(hlsl, is_ps, major, dst_tok, s[0]);
                break;
            case D3DSIO_ADD:
                _snprintf(rhs, sizeof(rhs) - 1, "(%s + %s)", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_SUB:
                _snprintf(rhs, sizeof(rhs) - 1, "(%s - %s)", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_MUL:
                _snprintf(rhs, sizeof(rhs) - 1, "(%s * %s)", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_MAD:
                _snprintf(rhs, sizeof(rhs) - 1, "(%s * %s + %s)", s[0], s[1], s[2]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_DP3:
                _snprintf(rhs, sizeof(rhs) - 1, "dot((%s).xyz, (%s).xyz).xxxx", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_DP4:
                _snprintf(rhs, sizeof(rhs) - 1, "dot(%s, %s).xxxx", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_DP2ADD:
                _snprintf(rhs, sizeof(rhs) - 1, "(dot((%s).xy, (%s).xy) + (%s).x).xxxx", s[0], s[1], s[2]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_MIN:
                _snprintf(rhs, sizeof(rhs) - 1, "min(%s, %s)", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_MAX:
                _snprintf(rhs, sizeof(rhs) - 1, "max(%s, %s)", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_SLT:
                _snprintf(rhs, sizeof(rhs) - 1, "float4((%s) < (%s))", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_SGE:
                _snprintf(rhs, sizeof(rhs) - 1, "float4((%s) >= (%s))", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_RCP:
                _snprintf(rhs, sizeof(rhs) - 1, "(1.0 / ((%s).x != 0.0 ? (%s).x : 1e-20)).xxxx", s[0], s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_RSQ:
                _snprintf(rhs, sizeof(rhs) - 1, "rsqrt(max(abs((%s).x), 1e-20)).xxxx", s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_EXP:
            case D3DSIO_EXPP:
                _snprintf(rhs, sizeof(rhs) - 1, "exp2((%s).x).xxxx", s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_LOG:
            case D3DSIO_LOGP:
                _snprintf(rhs, sizeof(rhs) - 1, "log2(max(abs((%s).x), 1e-20)).xxxx", s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_POW:
                _snprintf(rhs, sizeof(rhs) - 1, "pow(max(abs((%s).x), 1e-20), (%s).x).xxxx", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_FRC:
                _snprintf(rhs, sizeof(rhs) - 1, "frac(%s)", s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_ABS:
                _snprintf(rhs, sizeof(rhs) - 1, "abs(%s)", s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_NRM:
                _snprintf(rhs, sizeof(rhs) - 1, "float4(normalize((%s).xyz), 0.0)", s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_CRS:
                _snprintf(rhs, sizeof(rhs) - 1, "float4(cross((%s).xyz, (%s).xyz), 0.0)", s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_LRP:
                _snprintf(rhs, sizeof(rhs) - 1, "lerp(%s, %s, %s)", s[2], s[1], s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_CMP:
                _snprintf(rhs, sizeof(rhs) - 1, "((%s) >= 0.0 ? (%s) : (%s))", s[0], s[1], s[2]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_CND:
                _snprintf(rhs, sizeof(rhs) - 1, "((%s) > 0.5 ? (%s) : (%s))", s[0], s[1], s[2]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_SINCOS:
                _snprintf(rhs, sizeof(rhs) - 1, "float4(cos((%s).x), sin((%s).x), 0.0, 0.0)", s[0], s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_LIT:
                _snprintf(rhs, sizeof(rhs) - 1, "lit((%s).x, (%s).y, clamp((%s).w, -128.0, 128.0))", s[0], s[0], s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_DST:
                _snprintf(rhs, sizeof(rhs) - 1, "float4(1.0, (%s).y * (%s).y, (%s).z, (%s).w)", s[0], s[1], s[0], s[1]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_DSX:
                _snprintf(rhs, sizeof(rhs) - 1, "ddx(%s)", s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_DSY:
                _snprintf(rhs, sizeof(rhs) - 1, "ddy(%s)", s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            case D3DSIO_M4x4:
            case D3DSIO_M4x3:
            case D3DSIO_M3x4:
            case D3DSIO_M3x3:
            case D3DSIO_M3x2:
            {
                UINT base_c = 0;
                bool valid_base = DecodeFloatConstReg(RegType(stok[1]), RegNum(stok[1]), &base_c);
                UINT rows = (op == D3DSIO_M4x4 || op == D3DSIO_M3x4) ? 4u : (op == D3DSIO_M3x2 ? 2u : 3u);
                bool d3 = (op == D3DSIO_M3x4 || op == D3DSIO_M3x3 || op == D3DSIO_M3x2);
                char mrow[4][64];
                char r0[96] = "0.0", r1[96] = "0.0", r2[96] = "0.0", r3[96] = "1.0";
                for (UINT ri = 0; ri < rows; ++ri)
                {
                    if (valid_base)
                        FormatConstRegAccess(is_ps, base_c + ri, defs_f, mrow[ri]);
                    else
                        strcpy(mrow[ri], "float4(0,0,0,0)");
                }
                const char *f = d3 ? "dot((%s).xyz, (%s).xyz)" : "dot(%s, %s)";
                _snprintf(r0, sizeof(r0) - 1, f, s[0], mrow[0]);
                _snprintf(r1, sizeof(r1) - 1, f, s[0], mrow[1]);
                if (rows >= 3) _snprintf(r2, sizeof(r2) - 1, f, s[0], mrow[2]);
                if (rows >= 4) _snprintf(r3, sizeof(r3) - 1, f, s[0], mrow[3]);
                _snprintf(rhs, sizeof(rhs) - 1, "float4(%s, %s, %s, %s)", r0, r1, r2, r3);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            }
            case D3DSIO_TEX: /* D3DSIO_TEXLD */
            {
                if (major < 2 && is_ps)
                {
                    UINT rn = RegNum(dst_tok);
                    UINT si = rn < 16u ? rn : 0u;
                    _snprintf(rhs, sizeof(rhs) - 1, "ApplyDepthRep(%u, tex2d_%u.Sample(smp_%u, t%u.xy))", si, si, si, rn < 8u ? rn : 0u);
                    EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                }
                else
                {
                    UINT smp_idx = RegNum(stok[1]);
                    if (smp_idx >= 16) smp_idx = 0;
                    UINT spec = (op_tok & D3DSI_TEXLD_PROJECT) ? 1u : ((op_tok & D3DSI_TEXLD_BIAS) ? 2u : 0u);
                    if (!is_ps)
                    {
                        _snprintf(rhs, sizeof(rhs) - 1, "vtex2d_%u.SampleLevel(vsmp_%u, (%s).xy, (%s).w)",
                                  smp_idx & 3u, smp_idx & 3u, s[0], s[0]);
                    }
                    else if (sampler_type[smp_idx] == 1)
                    {
                        _snprintf(rhs, sizeof(rhs) - 1, "texCube_%u.Sample(smp_%u, (%s).xyz)", smp_idx & 7u, smp_idx, s[0]);
                    }
                    else if (sampler_type[smp_idx] == 2)
                    {
                        _snprintf(rhs, sizeof(rhs) - 1, "tex3d_%u.Sample(smp_%u, (%s).xyz)", smp_idx & 3u, smp_idx, s[0]);
                    }
                    else if (spec == 1)
                    {
                        _snprintf(rhs, sizeof(rhs) - 1, "ApplyDepthRep(%u, tex2d_%u.Sample(smp_%u, (%s).xy / ((%s).w != 0.0 ? (%s).w : 1.0)))",
                                  smp_idx, smp_idx, smp_idx, s[0], s[0], s[0]);
                    }
                    else if (spec == 2)
                    {
                        _snprintf(rhs, sizeof(rhs) - 1, "ApplyDepthRep(%u, tex2d_%u.SampleBias(smp_%u, (%s).xy, (%s).w))",
                                  smp_idx, smp_idx, smp_idx, s[0], s[0]);
                    }
                    else
                    {
                        _snprintf(rhs, sizeof(rhs) - 1, "ApplyDepthRep(%u, tex2d_%u.Sample(smp_%u, (%s).xy))",
                                  smp_idx, smp_idx, smp_idx, s[0]);
                    }
                    EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                }
                break;
            }
            case D3DSIO_TEXLDL:
            {
                UINT smp_idx = RegNum(stok[1]);
                UINT si = smp_idx < 16u ? smp_idx : 0u;
                if (!is_ps)
                    _snprintf(rhs, sizeof(rhs) - 1, "vtex2d_%u.SampleLevel(vsmp_%u, (%s).xy, (%s).w)", smp_idx & 3u, smp_idx & 3u, s[0], s[0]);
                else
                    _snprintf(rhs, sizeof(rhs) - 1, "ApplyDepthRep(%u, tex2d_%u.SampleLevel(smp_%u, (%s).xy, (%s).w))", si, si, si, s[0], s[0]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            }
            case D3DSIO_TEXLDD:
            {
                UINT smp_idx = RegNum(stok[1]);
                UINT si = smp_idx < 16u ? smp_idx : 0u;
                _snprintf(rhs, sizeof(rhs) - 1, "ApplyDepthRep(%u, tex2d_%u.SampleGrad(smp_%u, (%s).xy, (%s).xy, (%s).xy))",
                          si, si, si, s[0], s[2], s[3]);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            }
            case D3DSIO_TEXKILL:
                hlsl.Appendf("    clip((%s).xyz);\n", s[0]);
                break;
            case D3DSIO_TEXCOORD:
            {
                UINT rn = RegNum(dst_tok);
                _snprintf(rhs, sizeof(rhs) - 1, "t%u", rn < 8u ? rn : 0u);
                EmitAssign(hlsl, is_ps, major, dst_tok, rhs);
                break;
            }
            case D3DSIO_IF:
            {
                UINT bi = RegNum(stok[0]) & 15u;
                hlsl.Appendf("    if ((cb[%u][%u]) != 0u) {\n", bi / 4, bi % 4);
                break;
            }
            case D3DSIO_IFC:
            {
                static const char *cmp_ops[8] = {"==", ">", "==", ">=", "<", "!=", "<=", "=="};
                UINT cc = (op_tok & D3DSHADER_COMPARISON_MASK) >> D3DSHADER_COMPARISON_SHIFT;
                hlsl.Appendf("    if ((%s).x %s (%s).x) {\n", s[0], cmp_ops[cc & 7u], s[1]);
                break;
            }
            case D3DSIO_ELSE:
                hlsl.Append("    } else {\n");
                break;
            case D3DSIO_ENDIF:
                hlsl.Append("    }\n");
                break;
            case D3DSIO_REP:
            {
                UINT ri = RegNum(stok[0]) & 15u;
                hlsl.Appendf("    for (int _rep%u = 0; _rep%u < ci[%u].x; ++_rep%u) {\n", loop_depth, loop_depth, ri, loop_depth);
                loop_depth++;
                break;
            }
            case D3DSIO_ENDREP:
                if (loop_depth > 0) loop_depth--;
                hlsl.Append("    }\n");
                break;
            case D3DSIO_LOOP:
            {
                UINT ri = RegNum(stok[1]) & 15u;
                hlsl.Appendf("    for (int _lp%u = 0, aL = ci[%u].y; _lp%u < ci[%u].x; ++_lp%u, aL += ci[%u].z) {\n",
                             loop_depth, ri, loop_depth, ri, loop_depth, ri);
                loop_depth++;
                break;
            }
            case D3DSIO_ENDLOOP:
                if (loop_depth > 0) loop_depth--;
                hlsl.Append("    }\n");
                break;
            case D3DSIO_BREAK:
                hlsl.Append("    break;\n");
                break;
            case D3DSIO_BREAKC:
            {
                static const char *cmp_ops[8] = {"==", ">", "==", ">=", "<", "!=", "<=", "=="};
                UINT cc = (op_tok & D3DSHADER_COMPARISON_MASK) >> D3DSHADER_COMPARISON_SHIFT;
                hlsl.Appendf("    if ((%s).x %s (%s).x) break;\n", s[0], cmp_ops[cc & 7u], s[1]);
                break;
            }
            default:
                break;
        }
        pos += step;
    }

    /* Emit epilogue */
    if (!is_ps)
    {
        hlsl.Append("    VSOut o;\n"
                    "    o.col0 = float4(1,1,1,1); o.col1 = float4(0,0,0,0);\n"
                    "    o.tc0 = 0; o.tc1 = 0; o.tc2 = 0; o.tc3 = 0;\n"
                    "    o.tc4 = 0; o.tc5 = 0; o.tc6 = 0; o.tc7 = 0;\n");
        if (major < 3)
        {
            hlsl.Append("    float4 clipPos = oPos;\n"
                        "    o.col0 = saturate(oD0);\n"
                        "    o.col1 = saturate(oD1);\n"
                        "    o.tc0 = oT0; o.tc1 = oT1; o.tc2 = oT2; o.tc3 = oT3;\n"
                        "    o.tc4 = oT4; o.tc5 = oT5; o.tc6 = oT6; o.tc7 = oT7;\n");
        }
        else
        {
            hlsl.Append("    float4 clipPos = float4(0,0,0,1);\n");
            for (UINT i = 0; i < 12; ++i)
            {
                if (!out_decls[i].valid) continue;
                if (out_decls[i].usage == D3DDECLUSAGE_POSITION)
                    hlsl.Appendf("    clipPos = o%u;\n", i);
                else if (out_decls[i].usage == D3DDECLUSAGE_COLOR && out_decls[i].usage_idx == 0)
                    hlsl.Appendf("    o.col0 = o%u;\n", i);
                else if (out_decls[i].usage == D3DDECLUSAGE_COLOR && out_decls[i].usage_idx == 1)
                    hlsl.Appendf("    o.col1 = o%u;\n", i);
                else if (out_decls[i].usage == D3DDECLUSAGE_TEXCOORD && out_decls[i].usage_idx < 8)
                    hlsl.Appendf("    o.tc%u = o%u;\n", out_decls[i].usage_idx, i);
            }
        }
        /* D3D9 programmable VS user clip planes are evaluated in clip space. */
        hlsl.Append("    uint cm = (uint)(miscFlags.x + 0.5);\n"
                    "    o.clip0.x = ((cm & 1u) != 0u)  ? dot(clipPos, clipPlanes[0]) : 1.0;\n"
                    "    o.clip0.y = ((cm & 2u) != 0u)  ? dot(clipPos, clipPlanes[1]) : 1.0;\n"
                    "    o.clip0.z = ((cm & 4u) != 0u)  ? dot(clipPos, clipPlanes[2]) : 1.0;\n"
                    "    o.clip0.w = ((cm & 8u) != 0u)  ? dot(clipPos, clipPlanes[3]) : 1.0;\n"
                    "    o.clip1.x = ((cm & 16u) != 0u) ? dot(clipPos, clipPlanes[4]) : 1.0;\n"
                    "    o.clip1.y = ((cm & 32u) != 0u) ? dot(clipPos, clipPlanes[5]) : 1.0;\n"
                    "    o.pos = clipPos;\n"
                    "    return o;\n}\n");
    }
    else
    {
        if (major < 2)
            hlsl.Append("    oC0 = r0;\n");
        hlsl.Append("    ApplyAlphaTest(oC0.a);\n"
                    "    PSOut o;\n");
        for (UINT i = 0; i < max_color_out; ++i)
            hlsl.Appendf("    o.c%u = oC%u;\n", i, i);
        if (uses_depth_out)
            hlsl.Append("    o.depth = oDepth;\n");
        hlsl.Append("    return o;\n}\n");
    }
    return D3D_OK;
}

HRESULT D3D9TranslateVertexShader(const DWORD *tokens, UINT token_count,
                                  ID3D11Device *d3d11, ID3D11VertexShader **out_vs,
                                  ID3DBlob **out_bytecode, bool *out_uses_pos_t)
{
    StrBuf hlsl;
    HRESULT hr = TranslateShaderCommon(tokens, token_count, false, hlsl, NULL, out_uses_pos_t);
    if (FAILED(hr))
        return hr;
    ID3DBlob *blob = NULL;
    hr = D3D9CompileHLSL(hlsl.buf, hlsl.len, "main", "vs_4_0", &blob);
    if (FAILED(hr) || !blob)
        return D3DERR_INVALIDCALL;
    hr = d3d11->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), NULL, out_vs);
    if (FAILED(hr))
    {
        blob->Release();
        return D3DERR_INVALIDCALL;
    }
    *out_bytecode = blob;
    return D3D_OK;
}

HRESULT D3D9TranslatePixelShader(const DWORD *tokens, UINT token_count,
                                 ID3D11Device *d3d11, ID3D11PixelShader **out_ps,
                                 UINT *out_sampler_mask)
{
    StrBuf hlsl;
    HRESULT hr = TranslateShaderCommon(tokens, token_count, true, hlsl, out_sampler_mask, NULL);
    if (FAILED(hr))
        return hr;
    ID3DBlob *blob = NULL;
    hr = D3D9CompileHLSL(hlsl.buf, hlsl.len, "main", "ps_4_0", &blob);
    if (FAILED(hr) || !blob)
        return D3DERR_INVALIDCALL;
    hr = d3d11->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), NULL, out_ps);
    blob->Release();
    return SUCCEEDED(hr) ? D3D_OK : D3DERR_INVALIDCALL;
}

/* ============================================================================
 * Fixed-Function Pipeline (FFP) HLSL Generator
 * ============================================================================ */

HRESULT D3D9CompileFFPVS(const D3D9FFPVSKey &key, ID3D11Device *d3d11, ID3D11VertexShader **out_vs, ID3DBlob **out_blob)
{
    StrBuf sb;
    sb.Append(g_VSCommonHeader);
    sb.Append("struct FFPLight {\n"
              "    float4 posType;\n"
              "    float4 dirRange;\n"
              "    float4 diffuse;\n"
              "    float4 ambient;\n"
              "    float4 specular;\n"
              "    float4 atten;\n"
              "};\n"
              "cbuffer FFPVS : register(b2) {\n"
              "    row_major float4x4 world;\n"
              "    row_major float4x4 view;\n"
              "    row_major float4x4 proj;\n"
              "    row_major float4x4 wvp;\n"
              "    row_major float4x4 worldInvT;\n"
              "    float4 matDiffuse;\n"
              "    float4 matAmbient;\n"
              "    float4 matSpecular;\n"
              "    float4 matEmissive;\n"
              "    float4 globalAmbient;\n"
              "    FFPLight lights[8];\n"
              "};\n"
              "struct VSIn {\n");
    if (key.has_pos_rhw)
        sb.Append("    float4 pos : POSITIONT0;\n");
    else
        sb.Append("    float4 pos : POSITION0;\n");
    if (key.has_normal)
        sb.Append("    float3 norm : NORMAL0;\n");
    if (key.has_diffuse)
        sb.Append("    float4 col0 : COLOR0;\n");
    if (key.has_specular)
        sb.Append("    float4 col1 : COLOR1;\n");
    for (UINT i = 0; i < key.tex_count && i < 8; ++i)
        sb.Appendf("    float4 tc%u : TEXCOORD%u;\n", i, i);
    sb.Append("};\n"
              "struct VSOut {\n"
              "    float4 pos : SV_Position;\n"
              "    float4 col0 : COLOR0;\n"
              "    float4 col1 : COLOR1;\n"
              "    float4 tc0 : TEXCOORD0;\n"
              "    float4 tc1 : TEXCOORD1;\n"
              "    float4 tc2 : TEXCOORD2;\n"
              "    float4 tc3 : TEXCOORD3;\n"
              "    float4 tc4 : TEXCOORD4;\n"
              "    float4 tc5 : TEXCOORD5;\n"
              "    float4 tc6 : TEXCOORD6;\n"
              "    float4 tc7 : TEXCOORD7;\n"
              "    float4 clip0 : SV_ClipDistance0;\n"
              "    float2 clip1 : SV_ClipDistance1;\n"
              "};\n"
              "VSOut main(VSIn inp) {\n"
              "    VSOut o;\n"
              "    o.tc0 = 0; o.tc1 = 0; o.tc2 = 0; o.tc3 = 0;\n"
              "    o.tc4 = 0; o.tc5 = 0; o.tc6 = 0; o.tc7 = 0;\n"
              "    float4 worldPos = float4(inp.pos.xyz, 1.0);\n");

    if (key.has_pos_rhw)
    {
        sb.Append("    float xNdc = ((inp.pos.x + 0.5 - vpParams.z) * vpParams.x) * 2.0 - 1.0;\n"
                  "    float yNdc = 1.0 - ((inp.pos.y + 0.5 - vpParams.w) * vpParams.y) * 2.0;\n"
                  "    float invW = (inp.pos.w != 0.0) ? inp.pos.w : 1.0;\n"
                  "    o.pos = float4(xNdc / invW, yNdc / invW, inp.pos.z / invW, 1.0 / invW);\n");
    }
    else
    {
        sb.Append("    worldPos = mul(float4(inp.pos.xyz, 1.0), world);\n"
                  "    o.pos = mul(float4(inp.pos.xyz, 1.0), wvp);\n");
    }

    if (key.lighting && !key.has_pos_rhw)
    {
        sb.Append("    float3 N = ");
        if (key.has_normal)
            sb.Append("normalize(mul(inp.norm, (float3x3)worldInvT));\n");
        else
            sb.Append("float3(0.0, 0.0, 1.0);\n");
        sb.Append("    float4 diffMat = ");
        if (key.has_diffuse && key.color_vertex)
            sb.Append("inp.col0;\n");
        else
            sb.Append("matDiffuse;\n");
        sb.Append("    float3 acc = matEmissive.rgb + matAmbient.rgb * globalAmbient.rgb;\n");
        for (UINT i = 0; i < 8; ++i)
        {
            if (!(key.light_mask & (1u << i)))
                continue;
            sb.Appendf("    {\n"
                       "        FFPLight L = lights[%u];\n"
                       "        float3 ldir;\n"
                       "        float att = 1.0;\n"
                       "        if (L.posType.w < 2.5) {\n"
                       "            float3 toL = L.posType.xyz - worldPos.xyz;\n"
                       "            float dist = length(toL);\n"
                       "            ldir = (dist > 1e-5) ? (toL / dist) : float3(0,0,1);\n"
                       "            att = 1.0 / max(L.atten.x + L.atten.y * dist + L.atten.z * dist * dist, 1e-5);\n"
                       "            if (dist > L.dirRange.w && L.dirRange.w > 0.0) att = 0.0;\n"
                       "        } else {\n"
                       "            ldir = normalize(-L.dirRange.xyz);\n"
                       "        }\n"
                       "        float ndl = max(dot(N, ldir), 0.0);\n"
                       "        acc += att * (matAmbient.rgb * L.ambient.rgb + diffMat.rgb * L.diffuse.rgb * ndl);\n"
                       "    }\n", i);
        }
        sb.Append("    o.col0 = saturate(float4(acc, diffMat.a));\n");
        sb.Append(key.has_specular ? "    o.col1 = inp.col1;\n" : "    o.col1 = float4(0,0,0,0);\n");
    }
    else
    {
        sb.Append(key.has_diffuse ? "    o.col0 = inp.col0;\n" : "    o.col0 = float4(1,1,1,1);\n");
        sb.Append(key.has_specular ? "    o.col1 = inp.col1;\n" : "    o.col1 = float4(0,0,0,0);\n");
    }

    for (UINT i = 0; i < key.tex_count && i < 8; ++i)
        sb.Appendf("    o.tc%u = inp.tc%u;\n", i, i);

    sb.Append("    uint cm = (uint)(miscFlags.x + 0.5);\n");
    const char *clip_vec = key.has_pos_rhw ? "o.pos" : "worldPos";
    sb.Appendf("    o.clip0.x = ((cm & 1u) != 0u)  ? dot(%s, clipPlanes[0]) : 1.0;\n"
               "    o.clip0.y = ((cm & 2u) != 0u)  ? dot(%s, clipPlanes[1]) : 1.0;\n"
               "    o.clip0.z = ((cm & 4u) != 0u)  ? dot(%s, clipPlanes[2]) : 1.0;\n"
               "    o.clip0.w = ((cm & 8u) != 0u)  ? dot(%s, clipPlanes[3]) : 1.0;\n"
               "    o.clip1.x = ((cm & 16u) != 0u) ? dot(%s, clipPlanes[4]) : 1.0;\n"
               "    o.clip1.y = ((cm & 32u) != 0u) ? dot(%s, clipPlanes[5]) : 1.0;\n"
               "    return o;\n}\n",
               clip_vec, clip_vec, clip_vec, clip_vec, clip_vec, clip_vec);

    ID3DBlob *blob = NULL;
    HRESULT hr = D3D9CompileHLSL(sb.buf, sb.len, "main", "vs_4_0", &blob);
    if (FAILED(hr) || !blob)
        return E_FAIL;
    hr = d3d11->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), NULL, out_vs);
    if (FAILED(hr))
    {
        blob->Release();
        return hr;
    }
    *out_blob = blob;
    return D3D_OK;
}

static void FormatFFPArg(uint8_t arg, bool is_alpha, char out[64])
{
    uint8_t sel = arg & D3DTA_SELECTMASK;
    const char *base = "cur";
    switch (sel)
    {
        case D3DTA_DIFFUSE:  base = "inp.col0"; break;
        case D3DTA_CURRENT:  base = "cur"; break;
        case D3DTA_TEXTURE:  base = "texCol"; break;
        case D3DTA_TFACTOR:  base = "tfactor"; break;
        case D3DTA_SPECULAR: base = "inp.col1"; break;
        case D3DTA_TEMP:     base = "tmpReg"; break;
        default:             base = "cur"; break;
    }
    char expr[48];
    if (is_alpha)
        _snprintf(expr, sizeof(expr) - 1, "(%s).a", base);
    else if (arg & D3DTA_ALPHAREPLICATE)
        _snprintf(expr, sizeof(expr) - 1, "(%s).aaa", base);
    else
        _snprintf(expr, sizeof(expr) - 1, "(%s).rgb", base);

    if (arg & D3DTA_COMPLEMENT)
        _snprintf(out, 63, "(1.0 - %s)", expr);
    else
        strncpy(out, expr, 63);
    out[63] = '\0';
}

HRESULT D3D9CompileFFPPS(const D3D9FFPPSKey &key, ID3D11Device *d3d11, ID3D11PixelShader **out_ps)
{
    StrBuf sb;
    sb.Append(g_PSCommonHeader);
    sb.Append("struct PSIn {\n"
              "    float4 pos : SV_Position;\n"
              "    float4 col0 : COLOR0;\n"
              "    float4 col1 : COLOR1;\n"
              "    float4 tc0 : TEXCOORD0;\n"
              "    float4 tc1 : TEXCOORD1;\n"
              "    float4 tc2 : TEXCOORD2;\n"
              "    float4 tc3 : TEXCOORD3;\n"
              "    float4 tc4 : TEXCOORD4;\n"
              "    float4 tc5 : TEXCOORD5;\n"
              "    float4 tc6 : TEXCOORD6;\n"
              "    float4 tc7 : TEXCOORD7;\n"
              "};\n"
              "float4 main(PSIn inp) : SV_Target {\n"
              "    float4 cur = inp.col0;\n"
              "    float4 tmpReg = float4(0,0,0,0);\n"
              "    float4 tcs[8] = { inp.tc0, inp.tc1, inp.tc2, inp.tc3, inp.tc4, inp.tc5, inp.tc6, inp.tc7 };\n");

    for (UINT s = 0; s < key.stage_count && s < D3D9_MAX_TSS; ++s)
    {
        const auto &st = key.stage[s];
        if (st.color_op == D3DTOP_DISABLE)
            break;
        sb.Append("    {\n");
        if (key.tex_bound_mask & (1u << s))
        {
            UINT tci = st.tex_coord_idx & 7u;
            if (st.is_cube)
                sb.Appendf("        float4 texCol = texCube_%u.Sample(smp_%u, tcs[%u].xyz);\n", s & 7u, s, tci);
            else if (st.is_vol)
                sb.Appendf("        float4 texCol = tex3d_%u.Sample(smp_%u, tcs[%u].xyz);\n", s & 3u, s, tci);
            else
                sb.Appendf("        float4 texCol = ApplyDepthRep(%u, tex2d_%u.Sample(smp_%u, tcs[%u].xy));\n", s, s, s, tci);
        }
        else
        {
            sb.Append("        float4 texCol = float4(1,1,1,1);\n");
        }

        bool has_tex = (key.tex_bound_mask & (1u << s)) != 0;
        char a1[64], a2[64], a0[64];
        FormatFFPArg(st.color_arg1, false, a1);
        FormatFFPArg(st.color_arg2, false, a2);
        FormatFFPArg(st.color_arg0, false, a0);
        if (!has_tex && st.color_op == D3DTOP_SELECTARG1 && (st.color_arg1 & D3DTA_SELECTMASK) == D3DTA_TEXTURE)
            sb.Append("        float3 resRGB = cur.rgb;\n");
        else if (!has_tex && st.color_op == D3DTOP_SELECTARG2 && (st.color_arg2 & D3DTA_SELECTMASK) == D3DTA_TEXTURE)
            sb.Append("        float3 resRGB = cur.rgb;\n");
        else
        switch (st.color_op)
        {
            case D3DTOP_SELECTARG1:       sb.Appendf("        float3 resRGB = %s;\n", a1); break;
            case D3DTOP_SELECTARG2:       sb.Appendf("        float3 resRGB = %s;\n", a2); break;
            case D3DTOP_MODULATE:         sb.Appendf("        float3 resRGB = %s * %s;\n", a1, a2); break;
            case D3DTOP_MODULATE2X:       sb.Appendf("        float3 resRGB = saturate(%s * %s * 2.0);\n", a1, a2); break;
            case D3DTOP_MODULATE4X:       sb.Appendf("        float3 resRGB = saturate(%s * %s * 4.0);\n", a1, a2); break;
            case D3DTOP_ADD:              sb.Appendf("        float3 resRGB = saturate(%s + %s);\n", a1, a2); break;
            case D3DTOP_ADDSIGNED:        sb.Appendf("        float3 resRGB = saturate(%s + %s - 0.5);\n", a1, a2); break;
            case D3DTOP_ADDSIGNED2X:      sb.Appendf("        float3 resRGB = saturate((%s + %s - 0.5) * 2.0);\n", a1, a2); break;
            case D3DTOP_SUBTRACT:         sb.Appendf("        float3 resRGB = saturate(%s - %s);\n", a1, a2); break;
            case D3DTOP_ADDSMOOTH:        sb.Appendf("        float3 resRGB = saturate(%s + %s - %s * %s);\n", a1, a2, a1, a2); break;
            case D3DTOP_BLENDDIFFUSEALPHA:sb.Appendf("        float3 resRGB = lerp(%s, %s, inp.col0.a);\n", a2, a1); break;
            case D3DTOP_BLENDTEXTUREALPHA:sb.Appendf("        float3 resRGB = lerp(%s, %s, texCol.a);\n", a2, a1); break;
            case D3DTOP_BLENDFACTORALPHA: sb.Appendf("        float3 resRGB = lerp(%s, %s, tfactor.a);\n", a2, a1); break;
            case D3DTOP_BLENDCURRENTALPHA:sb.Appendf("        float3 resRGB = lerp(%s, %s, cur.a);\n", a2, a1); break;
            case D3DTOP_MULTIPLYADD:      sb.Appendf("        float3 resRGB = saturate(%s + %s * %s);\n", a0, a1, a2); break;
            case D3DTOP_LERP:             sb.Appendf("        float3 resRGB = lerp(%s, %s, %s);\n", a2, a1, a0); break;
            default:                      sb.Appendf("        float3 resRGB = %s * %s;\n", a1, a2); break;
        }

        FormatFFPArg(st.alpha_arg1, true, a1);
        FormatFFPArg(st.alpha_arg2, true, a2);
        FormatFFPArg(st.alpha_arg0, true, a0);
        if (!has_tex && st.alpha_op == D3DTOP_SELECTARG1 && (st.alpha_arg1 & D3DTA_SELECTMASK) == D3DTA_TEXTURE)
            sb.Append("        float resA = cur.a;\n");
        else if (!has_tex && st.alpha_op == D3DTOP_SELECTARG2 && (st.alpha_arg2 & D3DTA_SELECTMASK) == D3DTA_TEXTURE)
            sb.Append("        float resA = cur.a;\n");
        else
        switch (st.alpha_op)
        {
            case D3DTOP_DISABLE:          sb.Append("        float resA = cur.a;\n"); break;
            case D3DTOP_SELECTARG1:       sb.Appendf("        float resA = %s;\n", a1); break;
            case D3DTOP_SELECTARG2:       sb.Appendf("        float resA = %s;\n", a2); break;
            case D3DTOP_MODULATE:         sb.Appendf("        float resA = %s * %s;\n", a1, a2); break;
            case D3DTOP_MODULATE2X:       sb.Appendf("        float resA = saturate(%s * %s * 2.0);\n", a1, a2); break;
            case D3DTOP_MODULATE4X:       sb.Appendf("        float resA = saturate(%s * %s * 4.0);\n", a1, a2); break;
            case D3DTOP_ADD:              sb.Appendf("        float resA = saturate(%s + %s);\n", a1, a2); break;
            case D3DTOP_ADDSIGNED:        sb.Appendf("        float resA = saturate(%s + %s - 0.5);\n", a1, a2); break;
            case D3DTOP_SUBTRACT:         sb.Appendf("        float resA = saturate(%s - %s);\n", a1, a2); break;
            case D3DTOP_BLENDDIFFUSEALPHA:sb.Appendf("        float resA = lerp(%s, %s, inp.col0.a);\n", a2, a1); break;
            case D3DTOP_BLENDTEXTUREALPHA:sb.Appendf("        float resA = lerp(%s, %s, texCol.a);\n", a2, a1); break;
            case D3DTOP_BLENDFACTORALPHA: sb.Appendf("        float resA = lerp(%s, %s, tfactor.a);\n", a2, a1); break;
            case D3DTOP_BLENDCURRENTALPHA:sb.Appendf("        float resA = lerp(%s, %s, cur.a);\n", a2, a1); break;
            default:                      sb.Appendf("        float resA = %s;\n", a1); break;
        }
        sb.Append("        cur = float4(resRGB, resA);\n    }\n");
    }

    sb.Append("    ApplyAlphaTest(cur.a);\n"
              "    return cur;\n}\n");

    ID3DBlob *blob = NULL;
    HRESULT hr = D3D9CompileHLSL(sb.buf, sb.len, "main", "ps_4_0", &blob);
    if (FAILED(hr) || !blob)
        return E_FAIL;
    hr = d3d11->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), NULL, out_ps);
    blob->Release();
    return hr;
}

/* ============================================================================
 * D3D9VertexShader & D3D9PixelShader COM wrappers
 * ============================================================================ */

static UINT MeasureShaderTokens(const DWORD *func)
{
    if (!func) return 0;
    UINT major = D3DSHADER_VERSION_MAJOR(func[0]);
    UINT pos = 1;
    while (pos < 65536)
    {
        if ((func[pos] & D3DSI_OPCODE_MASK) == D3DSIO_END)
            return pos + 1;
        UINT step = CountInstructionTokens(func, pos, 65536, major);
        if (step == 0) break;
        pos += step;
    }
    return 0;
}

D3D9VertexShader::D3D9VertexShader(D3D9Device *dev, const DWORD *func)
    : m_ref(1), m_device(dev), m_vs(NULL), m_bytecode(NULL), m_uses_pos_t(false)
{
    if (m_device) m_device->AddRef();
    UINT n = MeasureShaderTokens(func);
    if (n > 0 && m_tokens.Resize(n))
        memcpy(m_tokens.data, func, n * sizeof(DWORD));
}

D3D9VertexShader::~D3D9VertexShader()
{
    SafeRelease(m_vs);
    SafeRelease(m_bytecode);
    if (m_device) m_device->Release();
}

HRESULT D3D9VertexShader::Compile()
{
    if (m_tokens.count < 2)
        return D3DERR_INVALIDCALL;
    return D3D9TranslateVertexShader(m_tokens.data, (UINT)m_tokens.count, m_device->m_d3d11,
                                     &m_vs, &m_bytecode, &m_uses_pos_t);
}

HRESULT STDMETHODCALLTYPE D3D9VertexShader::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DVertexShader9))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9VertexShader::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9VertexShader::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
HRESULT STDMETHODCALLTYPE D3D9VertexShader::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9VertexShader::GetFunction(void *pData, UINT *pSizeOfData)
{
    if (!pSizeOfData) return D3DERR_INVALIDCALL;
    UINT bytes = (UINT)(m_tokens.count * sizeof(DWORD));
    if (!pData) { *pSizeOfData = bytes; return D3D_OK; }
    if (*pSizeOfData < bytes) { *pSizeOfData = bytes; return D3DERR_INVALIDCALL; }
    memcpy(pData, m_tokens.data, bytes);
    *pSizeOfData = bytes;
    return D3D_OK;
}

D3D9PixelShader::D3D9PixelShader(D3D9Device *dev, const DWORD *func)
    : m_ref(1), m_device(dev), m_ps(NULL), m_sampler_mask(0)
{
    if (m_device) m_device->AddRef();
    UINT n = MeasureShaderTokens(func);
    if (n > 0 && m_tokens.Resize(n))
        memcpy(m_tokens.data, func, n * sizeof(DWORD));
}

D3D9PixelShader::~D3D9PixelShader()
{
    SafeRelease(m_ps);
    if (m_device) m_device->Release();
}

HRESULT D3D9PixelShader::Compile()
{
    if (m_tokens.count < 2)
        return D3DERR_INVALIDCALL;
    return D3D9TranslatePixelShader(m_tokens.data, (UINT)m_tokens.count, m_device->m_d3d11,
                                    &m_ps, &m_sampler_mask);
}

HRESULT STDMETHODCALLTYPE D3D9PixelShader::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3DPixelShader9))
    {
        *ppv = this; AddRef(); return S_OK;
    }
    *ppv = NULL; return E_NOINTERFACE;
}
ULONG STDMETHODCALLTYPE D3D9PixelShader::AddRef() { return InterlockedIncrement(&m_ref); }
ULONG STDMETHODCALLTYPE D3D9PixelShader::Release() { ULONG r = InterlockedDecrement(&m_ref); if (r == 0) delete this; return r; }
HRESULT STDMETHODCALLTYPE D3D9PixelShader::GetDevice(IDirect3DDevice9 **pp) { if (!pp) return D3DERR_INVALIDCALL; *pp = m_device; m_device->AddRef(); return D3D_OK; }
HRESULT STDMETHODCALLTYPE D3D9PixelShader::GetFunction(void *pData, UINT *pSizeOfData)
{
    if (!pSizeOfData) return D3DERR_INVALIDCALL;
    UINT bytes = (UINT)(m_tokens.count * sizeof(DWORD));
    if (!pData) { *pSizeOfData = bytes; return D3D_OK; }
    if (*pSizeOfData < bytes) { *pSizeOfData = bytes; return D3DERR_INVALIDCALL; }
    memcpy(pData, m_tokens.data, bytes);
    *pSizeOfData = bytes;
    return D3D_OK;
}
