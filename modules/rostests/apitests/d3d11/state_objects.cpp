/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tests which state descriptions Direct3D 11 takes and what they read back as
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <math.h>
#include <float.h>
#include <d3d11_2.h>

C_ASSERT(sizeof(D3D11_MIP_LOD_BIAS_MAX) == sizeof(float));
static_assert(D3D11_MIP_LOD_BIAS_MAX == 15.99f && D3D11_MIP_LOD_BIAS_MIN == -16.0f, "sampler bias range");
static_assert(D3D11_FLOAT_TO_SRGB_SCALE_1 == 12.92f && D3D11_FLOAT_TO_SRGB_SCALE_2 == 1.055f && D3D11_FLOAT_TO_SRGB_OFFSET == 0.055f && D3D11_FLOAT_TO_SRGB_THRESHOLD == 0.0031308f &&
              D3D11_FLOAT_TO_SRGB_EXPONENT_DENOMINATOR == 2.4f, "conversion to sRGB");
static_assert(D3D11_MULTISAMPLE_ANTIALIAS_LINE_WIDTH == 1.4f && D3D11_MAX_POSITION_VALUE == 3.402823466e+34f, "rasterizer limits");

#define FIELD(Type, Name) { FIELD_OFFSET(Type, Name), sizeof(((Type *)0)->Name), #Name }

struct STATE_FIELD
{
    UINT Offset, Size;
    const char *Name;
};

static D3D_FEATURE_LEVEL Level;
static BOOL Reduction;
static const UINT NotANumber = 0x7fc00000, Infinity = 0x7f800000;

static UINT Bits(float Value)
{
    UINT Result;

    memcpy(&Result, &Value, sizeof(Result));
    return Result;
}

static BOOL Between(UINT Value, UINT First, UINT Last)
{
    return Value >= First && Value <= Last;
}

static BOOL BlendFactor(UINT Factor, BOOL Alpha)
{
    if (Alpha && (Factor == D3D11_BLEND_SRC_COLOR || Factor == D3D11_BLEND_INV_SRC_COLOR || Factor == D3D11_BLEND_DEST_COLOR || Factor == D3D11_BLEND_INV_DEST_COLOR ||
                  Factor == D3D11_BLEND_SRC1_COLOR || Factor == D3D11_BLEND_INV_SRC1_COLOR))
        return FALSE;
    return Between(Factor, D3D11_BLEND_ZERO, D3D11_BLEND_SRC_ALPHA_SAT) || Between(Factor, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_INV_SRC1_ALPHA);
}

static BOOL DualSource(UINT Factor)
{
    return Between(Factor, D3D11_BLEND_SRC1_COLOR, D3D11_BLEND_INV_SRC1_ALPHA);
}

static BOOL Unit(float Value)
{
    return !(Value < 0) && !(Value > 1);
}

static BOOL WantedLevel9(const D3D11_SAMPLER_DESC *Desc)
{
    const BOOL Border = Desc->AddressU == D3D11_TEXTURE_ADDRESS_BORDER || Desc->AddressV == D3D11_TEXTURE_ADDRESS_BORDER || Desc->AddressW == D3D11_TEXTURE_ADDRESS_BORDER;
    const BOOL Once = Desc->AddressU == D3D11_TEXTURE_ADDRESS_MIRROR_ONCE || Desc->AddressV == D3D11_TEXTURE_ADDRESS_MIRROR_ONCE || Desc->AddressW == D3D11_TEXTURE_ADDRESS_MIRROR_ONCE;
    const BOOL Compare = (Desc->Filter & 0x180) == 0x80;

    if (Compare && ((Desc->Filter & 0x40) || Desc->ComparisonFunc != D3D11_COMPARISON_LESS_EQUAL))
        return FALSE;
    if ((Level < D3D_FEATURE_LEVEL_9_3 && Border && !Compare) || (Level < D3D_FEATURE_LEVEL_9_2 && Once))
        return FALSE;
    if (Border && (!Unit(Desc->BorderColor[0]) || !Unit(Desc->BorderColor[1]) || !Unit(Desc->BorderColor[2]) || !Unit(Desc->BorderColor[3])))
        return FALSE;
    if ((Desc->Filter & 0x40) && Level < D3D_FEATURE_LEVEL_9_2 && Desc->MaxAnisotropy > 2)
        return FALSE;
    return Desc->MaxLOD == D3D11_FLOAT32_MAX && fabsf(Desc->MinLOD) < 65536 && floorf(Desc->MinLOD) == Desc->MinLOD;
}

static BOOL Wanted(D3D11_SAMPLER_DESC *Desc)
{
    const UINT Filter = Desc->Filter;

    if ((Filter & ~0x1d5u) || ((Filter & 0x40) && (Filter & 0x15) != 0x15) || (!Reduction && (Filter & 0x100)))
        return FALSE;
    if (!Between(Desc->AddressU, 1, 5) || !Between(Desc->AddressV, 1, 5) || !Between(Desc->AddressW, 1, 5))
        return FALSE;
    if (!(Desc->MipLODBias >= D3D11_MIP_LOD_BIAS_MIN && Desc->MipLODBias <= D3D11_MIP_LOD_BIAS_MAX))
        return FALSE;
    if (Desc->MaxAnisotropy > D3D11_MAX_MAXANISOTROPY || _isnan(Desc->MinLOD) || _isnan(Desc->MaxLOD))
        return FALSE;
    if ((Filter & 0x180) == 0x80 && !Between(Desc->ComparisonFunc, 1, 8))
        return FALSE;
    if (Level < D3D_FEATURE_LEVEL_10_0 && !WantedLevel9(Desc))
        return FALSE;
    if (!(Filter & 0x40))
        Desc->MaxAnisotropy = 0;
    if ((Filter & 0x180) != 0x80)
        Desc->ComparisonFunc = D3D11_COMPARISON_NEVER;
    if (Desc->AddressU != D3D11_TEXTURE_ADDRESS_BORDER && Desc->AddressV != D3D11_TEXTURE_ADDRESS_BORDER && Desc->AddressW != D3D11_TEXTURE_ADDRESS_BORDER)
        memset(Desc->BorderColor, 0, sizeof(Desc->BorderColor));
    return TRUE;
}

static BOOL WantedLevel9(const D3D11_BLEND_DESC *Desc)
{
    const UINT Count = Desc->IndependentBlendEnable ? D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT : 1;

    if (Desc->AlphaToCoverageEnable)
        return FALSE;
    for (UINT Slot = 0; Slot < Count; Slot++)
    {
        const D3D11_RENDER_TARGET_BLEND_DESC *Target = &Desc->RenderTarget[Slot];

        if (Slot < 4 && !Target->BlendEnable != !Desc->RenderTarget[0].BlendEnable)
            return FALSE;
        /* The mask of the first target is free. */
        if (Between(Slot, 2, 3) && Level < D3D_FEATURE_LEVEL_9_3 && Target->RenderTargetWriteMask != Desc->RenderTarget[1].RenderTargetWriteMask)
            return FALSE;
        if (Target->BlendEnable && (Target->DestBlend == D3D11_BLEND_SRC_ALPHA_SAT || Target->DestBlendAlpha == D3D11_BLEND_SRC_ALPHA_SAT || DualSource(Target->SrcBlend) ||
                                    DualSource(Target->DestBlend)))
            return FALSE;
    }
    return TRUE;
}

static BOOL EqualFunctions(const D3D11_BLEND_DESC *Desc)
{
    const D3D11_RENDER_TARGET_BLEND_DESC *First = NULL;

    for (UINT Slot = 0; Desc->IndependentBlendEnable && Slot < ARRAYSIZE(Desc->RenderTarget); Slot++)
    {
        const D3D11_RENDER_TARGET_BLEND_DESC *Target = &Desc->RenderTarget[Slot];

        if (!Target->BlendEnable)
            continue;
        if (First && memcmp(&First->SrcBlend, &Target->SrcBlend, FIELD_OFFSET(D3D11_RENDER_TARGET_BLEND_DESC, RenderTargetWriteMask) - FIELD_OFFSET(D3D11_RENDER_TARGET_BLEND_DESC, SrcBlend)))
            return FALSE;
        First = Target;
    }
    return TRUE;
}

static BOOL Wanted(D3D11_BLEND_DESC *Desc)
{
    if ((Level < D3D_FEATURE_LEVEL_10_0 && !WantedLevel9(Desc)) || (Level < D3D_FEATURE_LEVEL_10_1 && !EqualFunctions(Desc)))
        return FALSE;
    Desc->AlphaToCoverageEnable = !!Desc->AlphaToCoverageEnable;
    Desc->IndependentBlendEnable = !!Desc->IndependentBlendEnable;
    for (UINT Slot = 0; Slot < D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT; Slot++)
    {
        D3D11_RENDER_TARGET_BLEND_DESC *Target = &Desc->RenderTarget[Slot];

        if (!Desc->IndependentBlendEnable && Slot)
        {
            *Target = Desc->RenderTarget[0];
            continue;
        }
        if (Target->RenderTargetWriteMask > D3D11_COLOR_WRITE_ENABLE_ALL)
            return FALSE;
        if (Target->BlendEnable)
        {
            if (!BlendFactor(Target->SrcBlend, FALSE) || !BlendFactor(Target->DestBlend, FALSE) || !BlendFactor(Target->SrcBlendAlpha, TRUE) || !BlendFactor(Target->DestBlendAlpha, TRUE) ||
                !Between(Target->BlendOp, 1, 5) || !Between(Target->BlendOpAlpha, 1, 5))
                return FALSE;
            /* Two sources serve one target, which then takes no minimum and no maximum. */
            if (DualSource(Target->SrcBlend) || DualSource(Target->DestBlend) || DualSource(Target->SrcBlendAlpha) || DualSource(Target->DestBlendAlpha))
            {
                if (Slot || ((DualSource(Target->SrcBlend) || DualSource(Target->DestBlend)) && Target->BlendOp >= D3D11_BLEND_OP_MIN) ||
                    ((DualSource(Target->SrcBlendAlpha) || DualSource(Target->DestBlendAlpha)) && Target->BlendOpAlpha >= D3D11_BLEND_OP_MIN))
                    return FALSE;
                for (UINT Other = 1; Desc->IndependentBlendEnable && Other < ARRAYSIZE(Desc->RenderTarget); Other++)
                    if (Desc->RenderTarget[Other].BlendEnable)
                        return FALSE;
            }
            Target->BlendEnable = TRUE;
            continue;
        }
        Target->SrcBlend = Target->SrcBlendAlpha = D3D11_BLEND_ONE;
        Target->DestBlend = Target->DestBlendAlpha = D3D11_BLEND_ZERO;
        Target->BlendOp = Target->BlendOpAlpha = D3D11_BLEND_OP_ADD;
    }
    return TRUE;
}

static BOOL WantedFace(D3D11_DEPTH_STENCILOP_DESC *Face, BOOL Enable)
{
    if (Enable)
        return Between(Face->StencilFailOp, 1, 8) && Between(Face->StencilDepthFailOp, 1, 8) && Between(Face->StencilPassOp, 1, 8) && Between(Face->StencilFunc, 1, 8);
    Face->StencilFailOp = Face->StencilDepthFailOp = Face->StencilPassOp = D3D11_STENCIL_OP_KEEP;
    Face->StencilFunc = D3D11_COMPARISON_ALWAYS;
    return TRUE;
}

static BOOL Wanted(D3D11_DEPTH_STENCIL_DESC *Desc)
{
    Desc->DepthEnable = !!Desc->DepthEnable;
    Desc->StencilEnable = !!Desc->StencilEnable;
    if ((UINT)Desc->DepthWriteMask > 1)
        return FALSE;
    if (Desc->DepthEnable)
    {
        if (!Between(Desc->DepthFunc, 1, 8))
            return FALSE;
    }
    else
    {
        Desc->DepthFunc = D3D11_COMPARISON_LESS;
        Desc->DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    }
    if (!WantedFace(&Desc->FrontFace, Desc->StencilEnable) || !WantedFace(&Desc->BackFace, Desc->StencilEnable))
        return FALSE;
    if (!Desc->DepthEnable)
        Desc->FrontFace.StencilDepthFailOp = Desc->BackFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
    if (!Desc->StencilEnable)
    {
        Desc->StencilReadMask = D3D11_DEFAULT_STENCIL_READ_MASK;
        Desc->StencilWriteMask = D3D11_DEFAULT_STENCIL_WRITE_MASK;
    }
    return TRUE;
}

static BOOL Wanted(D3D11_RASTERIZER_DESC *Desc)
{
    if (!Between(Desc->FillMode, 2, 3) || !Between(Desc->CullMode, 1, 3) || _isnan(Desc->DepthBiasClamp) || _isnan(Desc->SlopeScaledDepthBias))
        return FALSE;
    if (Level < D3D_FEATURE_LEVEL_10_0 && (Desc->DepthBiasClamp != 0 || !Desc->DepthClipEnable))
        return FALSE;
    Desc->FrontCounterClockwise = !!Desc->FrontCounterClockwise;
    Desc->DepthClipEnable = !!Desc->DepthClipEnable;
    Desc->ScissorEnable = !!Desc->ScissorEnable;
    Desc->MultisampleEnable = !!Desc->MultisampleEnable;
    Desc->AntialiasedLineEnable = !!Desc->AntialiasedLineEnable;
    return TRUE;
}

static HRESULT Create(ID3D11Device *Device, const D3D11_SAMPLER_DESC *Desc, ID3D11SamplerState **State)
{
    return Device->CreateSamplerState(Desc, State);
}

static HRESULT Create(ID3D11Device *Device, const D3D11_BLEND_DESC *Desc, ID3D11BlendState **State)
{
    return Device->CreateBlendState(Desc, State);
}

static HRESULT Create(ID3D11Device *Device, const D3D11_DEPTH_STENCIL_DESC *Desc, ID3D11DepthStencilState **State)
{
    return Device->CreateDepthStencilState(Desc, State);
}

static HRESULT Create(ID3D11Device *Device, const D3D11_RASTERIZER_DESC *Desc, ID3D11RasterizerState **State)
{
    return Device->CreateRasterizerState(Desc, State);
}

template <typename DESC> static HRESULT RefusedWith(const DESC *Desc)
{
    return E_INVALIDARG;
}

template <> HRESULT RefusedWith(const D3D11_RASTERIZER_DESC *Desc)
{
    if (!Between(Desc->FillMode, 2, 3) || !Between(Desc->CullMode, 1, 3) || _isnan(Desc->DepthBiasClamp) || _isnan(Desc->SlopeScaledDepthBias))
        return E_INVALIDARG;
    return E_OUTOFMEMORY;
}

template <typename STATE, typename DESC>
static void Check(ID3D11Device *Device, const DESC *Desc, const STATE_FIELD *Fields, UINT Count, const char *Name, UINT Base, const STATE_FIELD *Field, UINT Value)
{
    STATE *State = (STATE *)(ULONG_PTR)0xdeadbeef;
    DESC Expected = *Desc, Read;
    const BOOL Valid = Wanted(&Expected);
    const HRESULT Refused = Valid ? S_OK : RefusedWith(&Expected);
    const HRESULT Short = Create(Device, Desc, (STATE **)NULL), Full = Create(Device, Desc, &State);

    ok(Short == (Valid ? S_FALSE : Refused), "level %#x, %s %u, %s = %#x: check returned %#lx\n", Level, Name, Base, Field->Name, Value, Short);
    ok(Full == Refused, "level %#x, %s %u, %s = %#x: %#lx\n", Level, Name, Base, Field->Name, Value, Full);
    if (FAILED(Full))
    {
        ok(!State, "level %#x, %s %u, %s = %#x: state %p\n", Level, Name, Base, Field->Name, Value, State);
        return;
    }
    memset(&Read, 0xcc, sizeof(Read));
    State->GetDesc(&Read);
    for (UINT Index = 0; Valid && Index < Count; Index++)
    {
        UINT Is = 0, Should = 0;

        memcpy(&Is, (BYTE *)&Read + Fields[Index].Offset, Fields[Index].Size);
        memcpy(&Should, (BYTE *)&Expected + Fields[Index].Offset, Fields[Index].Size);
        ok(Is == Should, "level %#x, %s %u, %s = %#x: %s reads %#x, expected %#x\n", Level, Name, Base, Field->Name, Value, Fields[Index].Name, Is, Should);
    }
    State->Release();
}

template <typename STATE, typename DESC>
static void Sweep(ID3D11Device *Device, const DESC *Base, const STATE_FIELD *Fields, UINT Count, const char *Name, UINT Number)
{
    const UINT Values[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 0x14, 0x15, 0x40, 0x54, 0x55, 0x56, 0x80, 0x94, 0x95, 0xd4, 0xd5, 0xff, 0x100, 0x115, 0x155, 0x180,
                            0x195, 0x1d5, 0x200, 0x215, 0x1015, ~0u, NotANumber, NotANumber | 0x80000000, Infinity, Infinity | 0x80000000, Bits(-16), Bits(-16.01f), Bits(15.99f), Bits(16), Bits(1.5f),
                            Bits(-0.0f), Bits(1e30f), Bits(0.5f), Bits(1), Bits(2), Bits(-1), Bits(FLT_MAX), 0x00000400, 0x80000000 };

    for (UINT Field = 0; Field < Count; Field++)
    {
        for (UINT Index = 0; Index < ARRAYSIZE(Values); Index++)
        {
            DESC Desc = *Base;

            if (Fields[Field].Size == 1 && Values[Index] > 0xff)
                continue;
            memcpy((BYTE *)&Desc + Fields[Field].Offset, &Values[Index], Fields[Field].Size);
            Check<STATE>(Device, &Desc, Fields, Count, Name, Number, &Fields[Field], Values[Index]);
        }
    }
}

static void TestSamplers(ID3D11Device *Device)
{
    static const STATE_FIELD Fields[] = {
        FIELD(D3D11_SAMPLER_DESC, Filter), FIELD(D3D11_SAMPLER_DESC, AddressU), FIELD(D3D11_SAMPLER_DESC, AddressV), FIELD(D3D11_SAMPLER_DESC, AddressW), FIELD(D3D11_SAMPLER_DESC, MipLODBias),
        FIELD(D3D11_SAMPLER_DESC, MaxAnisotropy), FIELD(D3D11_SAMPLER_DESC, ComparisonFunc), FIELD(D3D11_SAMPLER_DESC, BorderColor[0]), FIELD(D3D11_SAMPLER_DESC, BorderColor[3]),
        FIELD(D3D11_SAMPLER_DESC, MinLOD), FIELD(D3D11_SAMPLER_DESC, MaxLOD),
    };
    static const UINT Filters[] = { 0x15, 0x55, 0x80, 0xd5 };

    for (UINT Number = 0; Number < ARRAYSIZE(Filters) * 2; Number++)
    {
        const D3D11_TEXTURE_ADDRESS_MODE Address = Number & 1 ? D3D11_TEXTURE_ADDRESS_BORDER : D3D11_TEXTURE_ADDRESS_CLAMP;
        const D3D11_SAMPLER_DESC Desc = { (D3D11_FILTER)Filters[Number / 2], D3D11_TEXTURE_ADDRESS_WRAP, Address, D3D11_TEXTURE_ADDRESS_MIRROR, 0.5f, 4, D3D11_COMPARISON_GREATER, { 1, 2, 3, 4 }, 1, 2 };

        Sweep<ID3D11SamplerState>(Device, &Desc, Fields, ARRAYSIZE(Fields), "sampler", Number);
    }
    for (UINT Number = 8; Number < 8 + ARRAYSIZE(Filters) * 2; Number++)
    {
        const D3D11_TEXTURE_ADDRESS_MODE Address = Number & 1 ? D3D11_TEXTURE_ADDRESS_BORDER : D3D11_TEXTURE_ADDRESS_WRAP;
        const D3D11_SAMPLER_DESC Desc = { (D3D11_FILTER)Filters[Number / 2 - 4], D3D11_TEXTURE_ADDRESS_WRAP, Address, D3D11_TEXTURE_ADDRESS_CLAMP, 0, 1, D3D11_COMPARISON_LESS_EQUAL, { 1, 0.5f, 0, 1 }, 0,
                                          D3D11_FLOAT32_MAX };

        Sweep<ID3D11SamplerState>(Device, &Desc, Fields, ARRAYSIZE(Fields), "sampler", Number);
    }
}

static void TestEvenBlend(ID3D11Device *Device, const STATE_FIELD *Fields, UINT Count)
{
    for (UINT Number = 12; Number < 16; Number++)
    {
        D3D11_BLEND_DESC Desc = {};

        Desc.IndependentBlendEnable = Number & 1;
        for (UINT Slot = 0; Slot < ARRAYSIZE(Desc.RenderTarget); Slot++)
            Desc.RenderTarget[Slot] = { (BOOL)(Number >> 1 & 1), D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 0xf };
        Sweep<ID3D11BlendState>(Device, &Desc, Fields, Count, "blend", Number);
    }
}

static void TestBlend(ID3D11Device *Device)
{
#define TARGET(Slot) \
    FIELD(D3D11_BLEND_DESC, RenderTarget[Slot].BlendEnable), FIELD(D3D11_BLEND_DESC, RenderTarget[Slot].SrcBlend), FIELD(D3D11_BLEND_DESC, RenderTarget[Slot].DestBlend), \
    FIELD(D3D11_BLEND_DESC, RenderTarget[Slot].BlendOp), FIELD(D3D11_BLEND_DESC, RenderTarget[Slot].SrcBlendAlpha), FIELD(D3D11_BLEND_DESC, RenderTarget[Slot].DestBlendAlpha), \
    FIELD(D3D11_BLEND_DESC, RenderTarget[Slot].BlendOpAlpha), FIELD(D3D11_BLEND_DESC, RenderTarget[Slot].RenderTargetWriteMask)
    static const STATE_FIELD Fields[] = { FIELD(D3D11_BLEND_DESC, AlphaToCoverageEnable), FIELD(D3D11_BLEND_DESC, IndependentBlendEnable), TARGET(0), TARGET(3), TARGET(4) };
#undef TARGET

    for (UINT Number = 0; Number < 4; Number++)
    {
        D3D11_BLEND_DESC Desc = {};

        Desc.IndependentBlendEnable = Number >> 1;
        for (UINT Slot = 0; Slot < ARRAYSIZE(Desc.RenderTarget); Slot++)
            Desc.RenderTarget[Slot] = { (BOOL)(Number & 1), D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_COLOR, D3D11_BLEND_OP_MAX, D3D11_BLEND_DEST_ALPHA, D3D11_BLEND_BLEND_FACTOR, D3D11_BLEND_OP_SUBTRACT,
                                        (UINT8)(Slot + 1) };
        Sweep<ID3D11BlendState>(Device, &Desc, Fields, ARRAYSIZE(Fields), "blend", Number);
    }
    for (UINT Number = 4; Number < 12; Number++)
    {
        D3D11_BLEND_DESC Desc = {};

        Desc.IndependentBlendEnable = Number & 1;
        Desc.RenderTarget[0] = { TRUE, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC1_COLOR, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC1_ALPHA, D3D11_BLEND_OP_REV_SUBTRACT, 0xf };
        Desc.RenderTarget[3] = Desc.RenderTarget[4] = { FALSE, D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, D3D11_BLEND_ONE, D3D11_BLEND_ZERO, D3D11_BLEND_OP_ADD, 0xf };
        if (Number & 2)
            Desc.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
        if (Number & 4)
            Desc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        Sweep<ID3D11BlendState>(Device, &Desc, Fields, ARRAYSIZE(Fields), "blend", Number);
    }
    TestEvenBlend(Device, Fields, ARRAYSIZE(Fields));
}

static void TestDepthStencil(ID3D11Device *Device)
{
#define FACE(Name) \
    FIELD(D3D11_DEPTH_STENCIL_DESC, Name.StencilFailOp), FIELD(D3D11_DEPTH_STENCIL_DESC, Name.StencilDepthFailOp), FIELD(D3D11_DEPTH_STENCIL_DESC, Name.StencilPassOp), \
    FIELD(D3D11_DEPTH_STENCIL_DESC, Name.StencilFunc)
    static const STATE_FIELD Fields[] = { FIELD(D3D11_DEPTH_STENCIL_DESC, DepthEnable), FIELD(D3D11_DEPTH_STENCIL_DESC, DepthWriteMask), FIELD(D3D11_DEPTH_STENCIL_DESC, DepthFunc),
                                          FIELD(D3D11_DEPTH_STENCIL_DESC, StencilEnable), FIELD(D3D11_DEPTH_STENCIL_DESC, StencilReadMask), FIELD(D3D11_DEPTH_STENCIL_DESC, StencilWriteMask), FACE(FrontFace),
                                          FACE(BackFace) };
#undef FACE

    for (UINT Number = 0; Number < 4; Number++)
    {
        const D3D11_DEPTH_STENCIL_DESC Desc = { (BOOL)(Number & 1), D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_GREATER, (BOOL)(Number >> 1), 0x12, 0x34,
                                                { D3D11_STENCIL_OP_ZERO, D3D11_STENCIL_OP_INCR, D3D11_STENCIL_OP_INVERT, D3D11_COMPARISON_EQUAL },
                                                { D3D11_STENCIL_OP_DECR, D3D11_STENCIL_OP_REPLACE, D3D11_STENCIL_OP_INCR_SAT, D3D11_COMPARISON_NOT_EQUAL } };

        Sweep<ID3D11DepthStencilState>(Device, &Desc, Fields, ARRAYSIZE(Fields), "depth stencil", Number);
    }
}

static void TestRasterizer(ID3D11Device *Device)
{
    static const STATE_FIELD Fields[] = {
        FIELD(D3D11_RASTERIZER_DESC, FillMode), FIELD(D3D11_RASTERIZER_DESC, CullMode), FIELD(D3D11_RASTERIZER_DESC, FrontCounterClockwise), FIELD(D3D11_RASTERIZER_DESC, DepthBias),
        FIELD(D3D11_RASTERIZER_DESC, DepthBiasClamp), FIELD(D3D11_RASTERIZER_DESC, SlopeScaledDepthBias), FIELD(D3D11_RASTERIZER_DESC, DepthClipEnable), FIELD(D3D11_RASTERIZER_DESC, ScissorEnable),
        FIELD(D3D11_RASTERIZER_DESC, MultisampleEnable), FIELD(D3D11_RASTERIZER_DESC, AntialiasedLineEnable),
    };

    for (UINT Number = 0; Number < 2; Number++)
    {
        const D3D11_RASTERIZER_DESC Desc = { Number ? D3D11_FILL_SOLID : D3D11_FILL_WIREFRAME, D3D11_CULL_FRONT, TRUE, 3, Number ? 0 : 0.5f, 0.25f, (BOOL)Number, TRUE, (BOOL)Number, !Number };

        Sweep<ID3D11RasterizerState>(Device, &Desc, Fields, ARRAYSIZE(Fields), "rasterizer", Number);
    }
}

static void TestLevel(D3D_FEATURE_LEVEL Wish)
{
    D3D11_FEATURE_DATA_D3D11_OPTIONS1 Options = {};
    ID3D11DeviceContext *Context = NULL;
    ID3D11Device *Device = NULL;
    HRESULT hr;

    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &Wish, 1, D3D11_SDK_VERSION, &Device, &Level, &Context);
    if (FAILED(hr))
        hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_WARP, NULL, 0, &Wish, 1, D3D11_SDK_VERSION, &Device, &Level, &Context);
    if (FAILED(hr))
    {
        skip("no Direct3D 11 device of level %#x, %#lx\n", Wish, hr);
        return;
    }
    hr = Device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS1, &Options, sizeof(Options));
    ok(hr == S_OK, "level %#x: options %#lx\n", Level, hr);
    Reduction = SUCCEEDED(hr) && Options.MinMaxFiltering;
    TestSamplers(Device);
    TestBlend(Device);
    TestDepthStencil(Device);
    TestRasterizer(Device);
    ok(Device->GetDeviceRemovedReason() == S_OK, "level %#x: removed %#lx\n", Level, Device->GetDeviceRemovedReason());
    Context->Release();
    Device->Release();
}

START_TEST(state_objects)
{
    static const D3D_FEATURE_LEVEL Levels[] = { D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0,
                                                D3D_FEATURE_LEVEL_9_3, D3D_FEATURE_LEVEL_9_2, D3D_FEATURE_LEVEL_9_1 };

    for (UINT Index = 0; Index < ARRAYSIZE(Levels); Index++)
        TestLevel(Levels[Index]);
}
