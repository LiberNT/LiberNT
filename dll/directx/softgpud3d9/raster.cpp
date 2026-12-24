/*
 * PROJECT:     LiberNT software Direct3D 9 user-mode driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Rasterization of transformed primitives and the fixed function pixel pipeline
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sgd9.hpp"

#include <math.h>

/* Vertex positions snap to 1/256 of a pixel before the edge tests, which then run in exact integers */
static constexpr LONGLONG SgSubpixel = 256;

static
FLOAT
SgMaxf(
    _In_ FLOAT A,
    _In_ FLOAT B)
{
    return A > B ? A : B;
}

static
FLOAT
SgMinf(
    _In_ FLOAT A,
    _In_ FLOAT B)
{
    return A < B ? A : B;
}

static
FLOAT
SgStateFloat(
    _In_ DWORD Value)
{
    FLOAT Float;

    CopyMemory(&Float, &Value, sizeof(Float));
    return Float;
}

static
FLOAT
SgVertexW(
    _In_ const SgVertex* Vertex)
{
    return Vertex->Rhw != 0.0f ? 1.0f / Vertex->Rhw : 1.0f;
}

static
FLOAT
SgSaturate(
    _In_ FLOAT Value)
{
    return Value < 0.0f ? 0.0f : (Value > 1.0f ? 1.0f : Value);
}

static
VOID
SgColorFromArgb(
    _In_ DWORD Argb,
    _Out_writes_(4) FLOAT* Color)
{
    Color[0] = ((Argb >> 16) & 0xFF) / 255.0f;
    Color[1] = ((Argb >> 8) & 0xFF) / 255.0f;
    Color[2] = (Argb & 0xFF) / 255.0f;
    Color[3] = ((Argb >> 24) & 0xFF) / 255.0f;
}

static
BOOLEAN
SgClipRect(
    _In_ const SgDevice* Device,
    _Out_ RECT* Clip)
{
    const SgResource* Target = Device->RenderTargets[0];
    UINT Sub = Device->RenderTargetSubresource[0];
    RECT Bounds;
    RECT Viewport;

    if (Target == nullptr || Sub >= Target->Count)
        return FALSE;
    SetRect(&Bounds, 0, 0, Target->Subresources[Sub].Width, Target->Subresources[Sub].Height);
    SetRect(&Viewport, Device->Viewport.X, Device->Viewport.Y, Device->Viewport.X + Device->Viewport.Width,
            Device->Viewport.Y + Device->Viewport.Height);
    if (!IntersectRect(Clip, &Bounds, &Viewport))
        return FALSE;
    if (Device->RenderStates[D3DRS_SCISSORTESTENABLE] != 0 && !IntersectRect(Clip, Clip, &Device->Scissor))
        return FALSE;
    return TRUE;
}

static
VOID
SgStageArgument(
    _In_ const SgDevice* Device,
    _In_ UINT Stage,
    _In_ DWORD Argument,
    _In_reads_(4) const FLOAT* Diffuse,
    _In_reads_(4) const FLOAT* Specular,
    _In_reads_(4) const FLOAT* Current,
    _In_reads_(4) const FLOAT* Texture,
    _In_reads_(4) const FLOAT* Temp,
    _Out_writes_(4) FLOAT* Out)
{
    switch (Argument & D3DTA_SELECTMASK)
    {
    case D3DTA_DIFFUSE:
        CopyMemory(Out, Diffuse, 4 * sizeof(FLOAT));
        break;
    case D3DTA_CURRENT:
        CopyMemory(Out, Current, 4 * sizeof(FLOAT));
        break;
    case D3DTA_TEXTURE:
        CopyMemory(Out, Texture, 4 * sizeof(FLOAT));
        break;
    case D3DTA_TFACTOR:
        SgColorFromArgb(Device->RenderStates[D3DRS_TEXTUREFACTOR], Out);
        break;
    case D3DTA_SPECULAR:
        CopyMemory(Out, Specular, 4 * sizeof(FLOAT));
        break;
    case D3DTA_TEMP:
        CopyMemory(Out, Temp, 4 * sizeof(FLOAT));
        break;
    case D3DTA_CONSTANT:
        SgColorFromArgb(Device->StageStates[Stage][D3DDDITSS_CONSTANT], Out);
        break;
    default:
        Out[0] = Out[1] = Out[2] = Out[3] = 0.0f;
        break;
    }
    if ((Argument & D3DTA_COMPLEMENT) != 0)
    {
        for (UINT Channel = 0; Channel < 4; Channel++)
            Out[Channel] = 1.0f - Out[Channel];
    }
    if ((Argument & D3DTA_ALPHAREPLICATE) != 0)
        Out[0] = Out[1] = Out[2] = Out[3];
}

static
FLOAT
SgStageOp(
    _In_ DWORD Op,
    _In_ UINT Channel,
    _In_reads_(4) const FLOAT* Arg1,
    _In_reads_(4) const FLOAT* Arg2,
    _In_reads_(4) const FLOAT* Arg0,
    _In_reads_(4) const FLOAT* Diffuse,
    _In_reads_(4) const FLOAT* Texture,
    _In_reads_(4) const FLOAT* Current,
    _In_ FLOAT Factor)
{
    FLOAT A = Arg1[Channel];
    FLOAT B = Arg2[Channel];

    switch (Op)
    {
    case D3DTOP_SELECTARG1:
        return A;
    case D3DTOP_SELECTARG2:
        return B;
    case D3DTOP_MODULATE:
        return A * B;
    case D3DTOP_MODULATE2X:
        return SgSaturate(2.0f * A * B);
    case D3DTOP_MODULATE4X:
        return SgSaturate(4.0f * A * B);
    case D3DTOP_ADD:
        return SgSaturate(A + B);
    case D3DTOP_ADDSIGNED:
        return SgSaturate(A + B - 0.5f);
    case D3DTOP_ADDSIGNED2X:
        return SgSaturate(2.0f * (A + B - 0.5f));
    case D3DTOP_SUBTRACT:
        return SgSaturate(A - B);
    case D3DTOP_ADDSMOOTH:
        return SgSaturate(A + B - A * B);
    case D3DTOP_BLENDDIFFUSEALPHA:
        return A * Diffuse[3] + B * (1.0f - Diffuse[3]);
    case D3DTOP_BLENDTEXTUREALPHA:
        return A * Texture[3] + B * (1.0f - Texture[3]);
    case D3DTOP_BLENDFACTORALPHA:
        return A * Factor + B * (1.0f - Factor);
    case D3DTOP_BLENDTEXTUREALPHAPM:
        return SgSaturate(A + B * (1.0f - Texture[3]));
    case D3DTOP_BLENDCURRENTALPHA:
        return A * Current[3] + B * (1.0f - Current[3]);
    case D3DTOP_MODULATEALPHA_ADDCOLOR:
        return Channel == 3 ? A * B : SgSaturate(A + Arg1[3] * B);
    case D3DTOP_MODULATECOLOR_ADDALPHA:
        return Channel == 3 ? A * B : SgSaturate(A * B + Arg1[3]);
    case D3DTOP_MODULATEINVALPHA_ADDCOLOR:
        return Channel == 3 ? A * B : SgSaturate((1.0f - Arg1[3]) * B + A);
    case D3DTOP_MODULATEINVCOLOR_ADDALPHA:
        return Channel == 3 ? A * B : SgSaturate((1.0f - A) * B + Arg1[3]);
    case D3DTOP_DOTPRODUCT3:
    {
        FLOAT Dot = 4.0f * ((Arg1[0] - 0.5f) * (Arg2[0] - 0.5f) + (Arg1[1] - 0.5f) * (Arg2[1] - 0.5f) +
                            (Arg1[2] - 0.5f) * (Arg2[2] - 0.5f));
        return SgSaturate(Dot);
    }
    case D3DTOP_MULTIPLYADD:
        return SgSaturate(Arg0[Channel] + A * B);
    case D3DTOP_LERP:
        return Arg0[Channel] * A + (1.0f - Arg0[Channel]) * B;
    default:
        return A;
    }
}

static VOID
SgSampleFiltered(const SgDevice* Device, const SgFragment* Fragment, UINT Stage, UINT Set,
                 const FLOAT* Coords, FLOAT* Texture)
{
    FLOAT Width, Height, Rho, Lod;
    Width = static_cast<FLOAT>(Device->Textures[Stage]->Subresources[0].Width);
    Height = static_cast<FLOAT>(Device->Textures[Stage]->Subresources[0].Height);
    Rho = SgMaxf(sqrtf(Fragment->TexDx[Set][0] * Width * Fragment->TexDx[Set][0] * Width +
                      Fragment->TexDx[Set][1] * Height * Fragment->TexDx[Set][1] * Height),
                sqrtf(Fragment->TexDy[Set][0] * Width * Fragment->TexDy[Set][0] * Width +
                      Fragment->TexDy[Set][1] * Height * Fragment->TexDy[Set][1] * Height));
    Lod = Rho > 0.0f ? log2f(Rho) : -1000.0f;
    SgSampleTexture(Device, Stage, Coords, Lod, Texture);
}

VOID
SgSampleStage(const SgDevice* Device, const SgFragment* Fragment, UINT Stage, const FLOAT* Coords, FLOAT* Color)
{
    if (!Device->Textures[Stage] || !Device->Textures[Stage]->Count)
    {
        Color[0] = Color[1] = Color[2] = Color[3] = 1.0f;
        return;
    }
    SgSampleFiltered(Device, Fragment, Stage, Stage, Coords, Color);
}

static constexpr DWORD SgPassThroughOp = 0xFFFFFFFF;

static
BOOLEAN
SgReadsMissingTexture(
    _In_ DWORD Op,
    _In_ DWORD Arg1,
    _In_ DWORD Arg2,
    _In_ DWORD Arg0)
{
    if (Op == D3DTOP_DISABLE || Op == 0)
        return FALSE;
    if ((Arg1 & D3DTA_SELECTMASK) == D3DTA_TEXTURE && Op != D3DTOP_SELECTARG2)
        return TRUE;
    if ((Arg2 & D3DTA_SELECTMASK) == D3DTA_TEXTURE && Op != D3DTOP_SELECTARG1)
        return TRUE;
    return (Arg0 & D3DTA_SELECTMASK) == D3DTA_TEXTURE && (Op == D3DTOP_MULTIPLYADD || Op == D3DTOP_LERP);
}

static
VOID
SgRunStages(
    _In_ const SgDevice* Device,
    _In_ const SgFragment* Fragment,
    _Out_writes_(4) FLOAT* Result)
{
    FLOAT Current[4];
    FLOAT Temp[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    FLOAT Factor = ((Device->RenderStates[D3DRS_TEXTUREFACTOR] >> 24) & 0xFF) / 255.0f;

    FLOAT Bump[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    DWORD BumpOp = 0;
    UINT BumpStage = 0;

    CopyMemory(Current, Fragment->Diffuse, sizeof(Current));
    for (UINT Stage = 0; Stage < SgMaxTextureStages; Stage++)
    {
        const DWORD* State = Device->StageStates[Stage];
        DWORD ColorOp = State[D3DDDITSS_COLOROP];
        DWORD AlphaOp = State[D3DDDITSS_ALPHAOP];
        FLOAT Texture[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
        FLOAT Arg[3][4];
        FLOAT Out[4];
        UINT Set;

        if (ColorOp == D3DTOP_DISABLE || ColorOp == 0)
            break;
        if (Device->Textures[Stage] == nullptr)
        {
            if (SgReadsMissingTexture(ColorOp, State[D3DDDITSS_COLORARG1], State[D3DDDITSS_COLORARG2],
                                      State[D3DDDITSS_COLORARG0]))
                ColorOp = SgPassThroughOp;
            if (SgReadsMissingTexture(AlphaOp, State[D3DDDITSS_ALPHAARG1], State[D3DDDITSS_ALPHAARG2],
                                      State[D3DDDITSS_ALPHAARG0]))
                AlphaOp = SgPassThroughOp;
        }

        Set = State[D3DDDITSS_TEXCOORDINDEX] & 0xFFFF;
        if (Device->Textures[Stage] != nullptr && Set < SgMaxTexCoords)
        {
            FLOAT Coords[4];
            DWORD Transform = State[D3DDDITSS_TEXTURETRANSFORMFLAGS];
            /* A projected lookup divides by w whatever count the flags give */
            CopyMemory(Coords, Fragment->Tex[Set], sizeof(Coords));
            if ((Transform & D3DTTFF_PROJECTED) != 0 && Coords[3] != 0.0f)
            {
                for (UINT Channel = 0; Channel < 3; Channel++)
                    Coords[Channel] /= Coords[3];
            }
            if (BumpOp != 0)
            {
                const DWORD* Matrix = Device->StageStates[BumpStage];

                Coords[0] += SgStateFloat(Matrix[D3DDDITSS_BUMPENVMAT00]) * Bump[0] +
                             SgStateFloat(Matrix[D3DDDITSS_BUMPENVMAT10]) * Bump[1];
                Coords[1] += SgStateFloat(Matrix[D3DDDITSS_BUMPENVMAT01]) * Bump[0] +
                             SgStateFloat(Matrix[D3DDDITSS_BUMPENVMAT11]) * Bump[1];
            }
            SgSampleFiltered(Device, Fragment, Stage, Set, Coords, Texture);
            if (BumpOp == D3DTOP_BUMPENVMAPLUMINANCE)
            {
                const DWORD* Matrix = Device->StageStates[BumpStage];
                FLOAT Luminance = SgSaturate(Bump[2] * SgStateFloat(Matrix[D3DDDITSS_BUMPENVLSCALE]) +
                                             SgStateFloat(Matrix[D3DDDITSS_BUMPENVLOFFSET]));

                for (UINT Channel = 0; Channel < 4; Channel++)
                    Texture[Channel] *= Luminance;
            }
        }
        BumpOp = 0;
        if (ColorOp == D3DTOP_BUMPENVMAP || ColorOp == D3DTOP_BUMPENVMAPLUMINANCE)
        {
            /* The stage only offsets the next stage's lookup; the colour passes through */
            CopyMemory(Bump, Texture, sizeof(Bump));
            BumpOp = ColorOp;
            BumpStage = Stage;
            continue;
        }

        SgStageArgument(Device, Stage, State[D3DDDITSS_COLORARG1], Fragment->Diffuse, Fragment->Specular, Current,
                        Texture, Temp, Arg[1]);
        SgStageArgument(Device, Stage, State[D3DDDITSS_COLORARG2], Fragment->Diffuse, Fragment->Specular, Current,
                        Texture, Temp, Arg[2]);
        SgStageArgument(Device, Stage, State[D3DDDITSS_COLORARG0], Fragment->Diffuse, Fragment->Specular, Current,
                        Texture, Temp, Arg[0]);
        for (UINT Channel = 0; Channel < 3; Channel++)
        {
            Out[Channel] = ColorOp == SgPassThroughOp ? Current[Channel] :
                           SgStageOp(ColorOp, Channel, Arg[1], Arg[2], Arg[0], Fragment->Diffuse, Texture, Current,
                                     Factor);
        }
        if (ColorOp == D3DTOP_DOTPRODUCT3)
        {
            Out[3] = Out[0];
        }
        else if (AlphaOp == D3DTOP_DISABLE || AlphaOp == 0 || AlphaOp == SgPassThroughOp)
        {
            Out[3] = Current[3];
        }
        else
        {
            SgStageArgument(Device, Stage, State[D3DDDITSS_ALPHAARG1], Fragment->Diffuse, Fragment->Specular, Current,
                            Texture, Temp, Arg[1]);
            SgStageArgument(Device, Stage, State[D3DDDITSS_ALPHAARG2], Fragment->Diffuse, Fragment->Specular, Current,
                            Texture, Temp, Arg[2]);
            SgStageArgument(Device, Stage, State[D3DDDITSS_ALPHAARG0], Fragment->Diffuse, Fragment->Specular, Current,
                            Texture, Temp, Arg[0]);
            Out[3] = SgStageOp(AlphaOp, 3, Arg[1], Arg[2], Arg[0], Fragment->Diffuse, Texture, Current, Factor);
        }

        if (State[D3DDDITSS_RESULTARG] == D3DTA_TEMP)
            CopyMemory(Temp, Out, sizeof(Out));
        else
            CopyMemory(Current, Out, sizeof(Out));
    }
    CopyMemory(Result, Current, sizeof(Current));
}

static
BOOLEAN
SgCompare(
    _In_ DWORD Function,
    _In_ UINT Value,
    _In_ UINT Reference)
{
    switch (Function)
    {
    case D3DCMP_NEVER:
        return FALSE;
    case D3DCMP_LESS:
        return Value < Reference;
    case D3DCMP_EQUAL:
        return Value == Reference;
    case D3DCMP_LESSEQUAL:
        return Value <= Reference;
    case D3DCMP_GREATER:
        return Value > Reference;
    case D3DCMP_NOTEQUAL:
        return Value != Reference;
    case D3DCMP_GREATEREQUAL:
        return Value >= Reference;
    default:
        return TRUE;
    }
}

static
BOOLEAN
SgCompareFloat(
    _In_ DWORD Function,
    _In_ FLOAT Value,
    _In_ FLOAT Reference)
{
    switch (Function)
    {
    case D3DCMP_NEVER:
        return FALSE;
    case D3DCMP_LESS:
        return Value < Reference;
    case D3DCMP_EQUAL:
        return Value == Reference;
    case D3DCMP_LESSEQUAL:
        return Value <= Reference;
    case D3DCMP_GREATER:
        return Value > Reference;
    case D3DCMP_NOTEQUAL:
        return Value != Reference;
    case D3DCMP_GREATEREQUAL:
        return Value >= Reference;
    default:
        return TRUE;
    }
}

struct SgDepthLayout
{
    UINT DepthBits;
    UINT DepthShift;
    UINT StencilBits;
    UINT Bytes;
    BOOLEAN Float;
};

static
BOOLEAN
SgDepthLayoutOf(
    _In_ D3DDDIFORMAT Format,
    _Out_ SgDepthLayout* Layout)
{
    ZeroMemory(Layout, sizeof(*Layout));
    switch (Format)
    {
    case D3DDDIFMT_D16:
    case D3DDDIFMT_D16_LOCKABLE:
        Layout->DepthBits = 16;
        Layout->Bytes = 2;
        return TRUE;
    case D3DDDIFMT_D15S1:
        Layout->DepthBits = 15;
        Layout->DepthShift = 1;
        Layout->StencilBits = 1;
        Layout->Bytes = 2;
        return TRUE;
    case D3DDDIFMT_D24S8:
        Layout->DepthBits = 24;
        Layout->DepthShift = 8;
        Layout->StencilBits = 8;
        Layout->Bytes = 4;
        return TRUE;
    case D3DDDIFMT_D24X8:
        Layout->DepthBits = 24;
        Layout->DepthShift = 8;
        Layout->Bytes = 4;
        return TRUE;
    case D3DDDIFMT_D24X4S4:
        Layout->DepthBits = 24;
        Layout->DepthShift = 8;
        Layout->StencilBits = 4;
        Layout->Bytes = 4;
        return TRUE;
    case D3DDDIFMT_D32:
        Layout->DepthBits = 32;
        Layout->Bytes = 4;
        return TRUE;
    case D3DDDIFMT_D32F_LOCKABLE:
        Layout->DepthBits = 32;
        Layout->Bytes = 4;
        Layout->Float = TRUE;
        return TRUE;
    default:
        return FALSE;
    }
}

static
UINT
SgStencilOp(
    _In_ DWORD Op,
    _In_ UINT Value,
    _In_ UINT Reference,
    _In_ UINT Max)
{
    switch (Op)
    {
    case D3DSTENCILOP_ZERO:
        return 0;
    case D3DSTENCILOP_REPLACE:
        return Reference & Max;
    case D3DSTENCILOP_INCRSAT:
        return Value < Max ? Value + 1 : Max;
    case D3DSTENCILOP_DECRSAT:
        return Value > 0 ? Value - 1 : 0;
    case D3DSTENCILOP_INVERT:
        return ~Value & Max;
    case D3DSTENCILOP_INCR:
        return (Value + 1) & Max;
    case D3DSTENCILOP_DECR:
        return (Value - 1) & Max;
    default:
        return Value;
    }
}

static
BOOLEAN
SgDepthStencil(
    _In_ const SgDevice* Device,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ FLOAT Z,
    _In_ BOOLEAN Front)
{
    const SgResource* Buffer = Device->DepthStencil;
    const DWORD* RS = Device->RenderStates;
    BOOLEAN DepthOn = RS[D3DRS_ZENABLE] != D3DZB_FALSE;
    BOOLEAN StencilOn = RS[D3DRS_STENCILENABLE] != 0;
    BOOLEAN TwoSided = RS[D3DRS_TWOSIDEDSTENCILMODE] != 0 && !Front;
    SgDepthLayout Layout;
    BYTE* Pixel;
    UINT Stored = 0;
    UINT StoredDepth;
    UINT StencilMax;
    UINT Stencil = 0;
    UINT NewStencil;
    BOOLEAN StencilPass = TRUE;
    BOOLEAN DepthPass = TRUE;
    FLOAT Clamped = SgSaturate(Z);

    if (Buffer == nullptr || (!DepthOn && !StencilOn) || !SgDepthLayoutOf(Buffer->Format, &Layout))
        return TRUE;
    Pixel = SgPixel(Buffer, 0, X, Y);
    if (Pixel == nullptr)
        return TRUE;

    CopyMemory(&Stored, Pixel, Layout.Bytes);
    StencilMax = Layout.StencilBits != 0 ? (1U << Layout.StencilBits) - 1 : 0;
    Stencil = Stored & StencilMax;
    StoredDepth = Layout.DepthBits == 32 ? Stored : (Stored >> Layout.DepthShift) & ((1U << Layout.DepthBits) - 1);

    if (StencilOn && Layout.StencilBits != 0)
    {
        UINT Mask = RS[D3DRS_STENCILMASK];
        DWORD Function = TwoSided ? RS[D3DRS_CCW_STENCILFUNC] : RS[D3DRS_STENCILFUNC];

        StencilPass = SgCompare(Function, RS[D3DRS_STENCILREF] & Mask & StencilMax, Stencil & Mask);
    }
    if (StencilPass && DepthOn)
    {
        if (Layout.Float)
        {
            FLOAT Old;

            CopyMemory(&Old, &Stored, sizeof(Old));
            DepthPass = SgCompareFloat(RS[D3DRS_ZFUNC], Clamped, Old);
        }
        else
        {
            UINT Max = Layout.DepthBits == 32 ? 0xFFFFFFFF : (1U << Layout.DepthBits) - 1;

            DepthPass = SgCompare(RS[D3DRS_ZFUNC], SgDepthToInteger(Clamped, Max), StoredDepth);
        }
    }

    if (StencilOn && Layout.StencilBits != 0)
    {
        DWORD Op;
        UINT WriteMask = RS[D3DRS_STENCILWRITEMASK] & StencilMax;

        if (!StencilPass)
            Op = TwoSided ? RS[D3DRS_CCW_STENCILFAIL] : RS[D3DRS_STENCILFAIL];
        else if (!DepthPass)
            Op = TwoSided ? RS[D3DRS_CCW_STENCILZFAIL] : RS[D3DRS_STENCILZFAIL];
        else
            Op = TwoSided ? RS[D3DRS_CCW_STENCILPASS] : RS[D3DRS_STENCILPASS];
        NewStencil = SgStencilOp(Op, Stencil, RS[D3DRS_STENCILREF], StencilMax);
        NewStencil = (Stencil & ~WriteMask) | (NewStencil & WriteMask);
        if (NewStencil != Stencil)
        {
            Stored = (Stored & ~StencilMax) | NewStencil;
            CopyMemory(Pixel, &Stored, Layout.Bytes);
        }
    }

    if (StencilPass && DepthPass && DepthOn && RS[D3DRS_ZWRITEENABLE] != 0)
    {
        SgPackDepth(Buffer->Format, TRUE, Clamped, FALSE, 0, Pixel);
    }
    return StencilPass && DepthPass;
}

static
FLOAT
SgBlendFactor(
    _In_ DWORD Blend,
    _In_ UINT Channel,
    _In_reads_(4) const FLOAT* Source,
    _In_reads_(4) const FLOAT* Dest,
    _In_reads_(4) const FLOAT* Constant)
{
    switch (Blend)
    {
    case D3DBLEND_ZERO:
        return 0.0f;
    case D3DBLEND_ONE:
        return 1.0f;
    case D3DBLEND_SRCCOLOR:
        return Source[Channel];
    case D3DBLEND_INVSRCCOLOR:
        return 1.0f - Source[Channel];
    case D3DBLEND_SRCALPHA:
    case D3DBLEND_BOTHSRCALPHA:
        return Source[3];
    case D3DBLEND_INVSRCALPHA:
    case D3DBLEND_BOTHINVSRCALPHA:
        return 1.0f - Source[3];
    case D3DBLEND_DESTALPHA:
        return Dest[3];
    case D3DBLEND_INVDESTALPHA:
        return 1.0f - Dest[3];
    case D3DBLEND_DESTCOLOR:
        return Dest[Channel];
    case D3DBLEND_INVDESTCOLOR:
        return 1.0f - Dest[Channel];
    case D3DBLEND_SRCALPHASAT:
        return Channel == 3 ? 1.0f : SgMinf(Source[3], 1.0f - Dest[3]);
    case D3DBLEND_BLENDFACTOR:
        return Constant[Channel];
    case D3DBLEND_INVBLENDFACTOR:
        return 1.0f - Constant[Channel];
    default:
        return 1.0f;
    }
}

static
FLOAT
SgBlendOp(
    _In_ DWORD Op,
    _In_ FLOAT Source,
    _In_ FLOAT Dest)
{
    switch (Op)
    {
    case D3DBLENDOP_SUBTRACT:
        return Source - Dest;
    case D3DBLENDOP_REVSUBTRACT:
        return Dest - Source;
    case D3DBLENDOP_MIN:
        return SgMinf(Source, Dest);
    case D3DBLENDOP_MAX:
        return SgMaxf(Source, Dest);
    default:
        return Source + Dest;
    }
}

static
VOID
SgShadePixel(
    _In_ SgDevice* Device,
    _In_ LONG X,
    _In_ LONG Y,
    _In_ const SgFragment* Fragment)
{
    const DWORD* RS = Device->RenderStates;
    const SgResource* Target = Device->RenderTargets[0];
    UINT Sub = Device->RenderTargetSubresource[0];
    FLOAT Color[4];
    BYTE* Pixel;
    BYTE Packed[16];
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;
    DWORD WriteMask = RS[D3DRS_COLORWRITEENABLE];
    FLOAT Depth = Fragment->Z + SgStateFloat(RS[D3DRS_DEPTHBIAS]);

    if (Fragment->ClipZ && (Fragment->NdcZ < 0.0f || Fragment->NdcZ > 1.0f))
        return;
    for (UINT Plane = 0; Plane < SgMaxClipPlanes; ++Plane)
    {
        if ((Fragment->ClipMask & (1u << Plane)) != 0 && Fragment->ClipDistance[Plane] < 0.0f)
            return;
    }
    if (Device->PixelProgram != nullptr)
    {
        if (!SgRunPixelShader(Device, Fragment, Color, &Depth))
            return;
    }
    else
        SgRunStages(Device, Fragment, Color);

    if (Device->PixelProgram == nullptr && RS[D3DRS_SPECULARENABLE] != 0)
    {
        for (UINT Channel = 0; Channel < 3; Channel++)
            Color[Channel] = SgSaturate(Color[Channel] + Fragment->Specular[Channel]);
    }

    if (RS[D3DRS_FOGENABLE] != 0)
    {
        FLOAT Fog[4];
        FLOAT Factor;
        /* Table fog reads eye W unless the projection is orthogonal, which the runtime tells by a W range of 1 */
        BOOLEAN WFog = !(Device->WNear == 1.0f && Device->WFar == 1.0f);
        FLOAT Depth = WFog ? Fragment->W : Fragment->Z + SgStateFloat(RS[D3DRS_DEPTHBIAS]);
        FLOAT Density = SgStateFloat(RS[D3DRS_FOGDENSITY]);
        FLOAT Start = SgStateFloat(RS[D3DRS_FOGSTART]);
        FLOAT End = SgStateFloat(RS[D3DRS_FOGEND]);

        switch (RS[D3DRS_FOGTABLEMODE])
        {
        case D3DFOG_LINEAR:
            Factor = End != Start ? (End - Depth) / (End - Start) : Depth < End ? 1.0f : 0.0f;
            break;
        case D3DFOG_EXP:
            Factor = expf(-Density * Depth);
            break;
        case D3DFOG_EXP2:
            Factor = expf(-(Density * Depth) * (Density * Depth));
            break;
        default:
            Factor = Fragment->Specular[3];
            break;
        }
        Factor = SgSaturate(Factor);
        SgColorFromArgb(RS[D3DRS_FOGCOLOR], Fog);
        for (UINT Channel = 0; Channel < 3; Channel++)
            Color[Channel] = Factor * Color[Channel] + (1.0f - Factor) * Fog[Channel];
    }

    if (RS[D3DRS_ALPHATESTENABLE] != 0 &&
        !SgCompare(RS[D3DRS_ALPHAFUNC], static_cast<UINT>(floorf(SgSaturate(Color[3]) * 255.0f + 0.5f)),
                   RS[D3DRS_ALPHAREF] & 0xFF))
    {
        return;
    }

    if (!SgDepthStencil(Device, X, Y, Depth, Fragment->Front))
        return;
    if (Target == nullptr || WriteMask == 0)
        return;
    if (RS[D3DRS_SRGBWRITEENABLE] != 0 && SgSrgbTarget(Target->Format))
    {
        for (UINT Channel = 0; Channel < 3; Channel++)
            Color[Channel] = SgLinearToSrgb(Color[Channel]);
    }
    Pixel = SgPixel(Target, Sub, X, Y);
    if (Pixel == nullptr)
        return;

    if (RS[D3DRS_ALPHABLENDENABLE] != 0 || (WriteMask & 0xF) != 0xF)
    {
        FLOAT Dest[4];
        FLOAT Constant[4];
        BOOLEAN Separate = RS[D3DRS_SEPARATEALPHABLENDENABLE] != 0;

        if (!SgUnpackTarget(Target->Format, Pixel, Dest))
            Dest[0] = Dest[1] = Dest[2] = Dest[3] = 0.0f;
        if (RS[D3DRS_ALPHABLENDENABLE] != 0)
        {
            DWORD SourceBlend = RS[D3DRS_SRCBLEND];
            DWORD DestBlend = RS[D3DRS_DESTBLEND];
            FLOAT Source[4];

            /* The BOTH modes set the destination factor from the source alpha too */
            if (SourceBlend == D3DBLEND_BOTHSRCALPHA)
                DestBlend = D3DBLEND_INVSRCALPHA;
            else if (SourceBlend == D3DBLEND_BOTHINVSRCALPHA)
                DestBlend = D3DBLEND_SRCALPHA;
            SgColorFromArgb(RS[D3DRS_BLENDFACTOR], Constant);
            for (UINT Channel = 0; Channel < 4; Channel++)
                Source[Channel] = SgSaturate(Color[Channel]);
            for (UINT Channel = 0; Channel < 4; Channel++)
            {
                DWORD SrcFactor = (Channel == 3 && Separate) ? RS[D3DRS_SRCBLENDALPHA] : SourceBlend;
                DWORD DstFactor = (Channel == 3 && Separate) ? RS[D3DRS_DESTBLENDALPHA] : DestBlend;
                DWORD Op = (Channel == 3 && Separate) ? RS[D3DRS_BLENDOPALPHA] : RS[D3DRS_BLENDOP];

                Color[Channel] = SgBlendOp(Op, Source[Channel] * SgBlendFactor(SrcFactor, Channel, Source, Dest, Constant),
                                           Dest[Channel] * SgBlendFactor(DstFactor, Channel, Source, Dest, Constant));
            }
        }
        for (UINT Channel = 0; Channel < 4; Channel++)
        {
            static const DWORD Bits[4] = { D3DCOLORWRITEENABLE_RED, D3DCOLORWRITEENABLE_GREEN,
                                           D3DCOLORWRITEENABLE_BLUE, D3DCOLORWRITEENABLE_ALPHA };

            if ((WriteMask & Bits[Channel]) == 0)
                Color[Channel] = Dest[Channel];
        }
    }

    for (UINT Channel = 0; Channel < 4; Channel++)
        Color[Channel] = SgSaturate(Color[Channel]);
    if (!SgPackTarget(Target->Format, Color, Packed))
        return;
    SgFormatLayout(Target->Format, &BlockWidth, &BlockHeight, &BlockBytes);
    CopyMemory(Pixel, Packed, BlockBytes);
}

static
LONGLONG
SgMin3(
    _In_ LONGLONG A,
    _In_ LONGLONG B,
    _In_ LONGLONG C)
{
    LONGLONG Low = A < B ? A : B;

    return Low < C ? Low : C;
}

static
LONGLONG
SgMax3(
    _In_ LONGLONG A,
    _In_ LONGLONG B,
    _In_ LONGLONG C)
{
    LONGLONG High = A > B ? A : B;

    return High > C ? High : C;
}

static
LONGLONG
SgFloorDiv(
    _In_ LONGLONG Value,
    _In_ LONGLONG Divisor)
{
    LONGLONG Quotient = Value / Divisor;

    return (Value % Divisor != 0 && Value < 0) ? Quotient - 1 : Quotient;
}

static
LONGLONG
SgCeilDiv(
    _In_ LONGLONG Value,
    _In_ LONGLONG Divisor)
{
    return -SgFloorDiv(-Value, Divisor);
}

struct SgFixedPoint
{
    LONGLONG X;
    LONGLONG Y;
};

static
SgFixedPoint
SgSnap(
    _In_ const SgVertex* Vertex)
{
    SgFixedPoint Point;

    Point.X = llround(static_cast<DOUBLE>(Vertex->X) * SgSubpixel);
    Point.Y = llround(static_cast<DOUBLE>(Vertex->Y) * SgSubpixel);
    return Point;
}

static
BOOLEAN
SgIsTopLeft(
    _In_ const SgFixedPoint& From,
    _In_ const SgFixedPoint& To)
{
    LONGLONG Dx = To.X - From.X;
    LONGLONG Dy = To.Y - From.Y;

    return Dy < 0 || (Dy == 0 && Dx > 0);
}

static
LONGLONG
SgEdge(
    _In_ const SgFixedPoint& From,
    _In_ const SgFixedPoint& To,
    _In_ LONGLONG X,
    _In_ LONGLONG Y)
{
    return (To.X - From.X) * (Y - From.Y) - (To.Y - From.Y) * (X - From.X);
}

static
VOID
SgPerspective(
    _In_reads_(3) const DOUBLE* Screen,
    _In_reads_(3) const SgVertex* const* V,
    _Out_writes_(3) DOUBLE* Weights)
{
    DOUBLE Sum = 0.0;

    for (UINT Index = 0; Index < 3; Index++)
    {
        Weights[Index] = Screen[Index] * V[Index]->Rhw;
        Sum += Weights[Index];
    }
    for (UINT Index = 0; Index < 3; Index++)
        Weights[Index] = Sum != 0.0 ? Weights[Index] / Sum : Screen[Index];
}

VOID
SgDrawTriangle(
    _In_ SgDevice* Device,
    _In_ const SgVertex* A,
    _In_ const SgVertex* B,
    _In_ const SgVertex* C)
{
    const SgVertex* V[3] = { A, B, C };
    SgFixedPoint P[3];
    LONGLONG Area;
    BOOLEAN Front;
    BOOLEAN Flat = Device->RenderStates[D3DRS_SHADEMODE] == D3DSHADE_FLAT;
    DWORD Cull = Device->RenderStates[D3DRS_CULLMODE];
    BOOLEAN TopLeft[3];
    RECT Clip;
    LONG MinX;
    LONG MinY;
    LONG MaxX;
    LONG MaxY;

    if (!SgClipRect(Device, &Clip))
        return;
    for (UINT Index = 0; Index < 3; Index++)
        P[Index] = SgSnap(V[Index]);
    Area = SgEdge(P[0], P[1], P[2].X, P[2].Y);
    if (Area == 0)
        return;

    /* A positive area is clockwise on screen, which D3DCULL_CW removes */
    if ((Cull == D3DCULL_CW && Area > 0) || (Cull == D3DCULL_CCW && Area < 0))
        return;
    Front = Area > 0;

    if (Area < 0)
    {
        const SgVertex* Swap = V[1];
        SgFixedPoint SwapPoint = P[1];

        V[1] = V[2];
        V[2] = Swap;
        P[1] = P[2];
        P[2] = SwapPoint;
        Area = -Area;
    }
    TopLeft[0] = SgIsTopLeft(P[1], P[2]);
    TopLeft[1] = SgIsTopLeft(P[2], P[0]);
    TopLeft[2] = SgIsTopLeft(P[0], P[1]);

    MinX = static_cast<LONG>(SgCeilDiv(SgMin3(P[0].X, P[1].X, P[2].X), SgSubpixel));
    MinY = static_cast<LONG>(SgCeilDiv(SgMin3(P[0].Y, P[1].Y, P[2].Y), SgSubpixel));
    MaxX = static_cast<LONG>(SgFloorDiv(SgMax3(P[0].X, P[1].X, P[2].X), SgSubpixel));
    MaxY = static_cast<LONG>(SgFloorDiv(SgMax3(P[0].Y, P[1].Y, P[2].Y), SgSubpixel));
    if (MinX < Clip.left)
        MinX = Clip.left;
    if (MinY < Clip.top)
        MinY = Clip.top;
    if (MaxX > Clip.right - 1)
        MaxX = Clip.right - 1;
    if (MaxY > Clip.bottom - 1)
        MaxY = Clip.bottom - 1;

    for (LONG Y = MinY; Y <= MaxY; Y++)
    {
        for (LONG X = MinX; X <= MaxX; X++)
        {
            LONGLONG Px = static_cast<LONGLONG>(X) * SgSubpixel;
            LONGLONG Py = static_cast<LONGLONG>(Y) * SgSubpixel;
            LONGLONG E[3] = { SgEdge(P[1], P[2], Px, Py), SgEdge(P[2], P[0], Px, Py), SgEdge(P[0], P[1], Px, Py) };
            DOUBLE Screen[3];
            DOUBLE ScreenDx[3];
            DOUBLE ScreenDy[3];
            DOUBLE W[3];
            DOUBLE Wx[3];
            DOUBLE Wy[3];
            SgFragment Fragment;
            BOOLEAN Inside = TRUE;

            for (UINT Edge = 0; Edge < 3; Edge++)
            {
                if (E[Edge] < 0 || (E[Edge] == 0 && !TopLeft[Edge]))
                    Inside = FALSE;
            }
            if (!Inside)
                continue;

            for (UINT Index = 0; Index < 3; Index++)
            {
                const SgFixedPoint& From = P[(Index + 1) % 3];
                const SgFixedPoint& To = P[(Index + 2) % 3];

                Screen[Index] = static_cast<DOUBLE>(E[Index]) / Area;
                ScreenDx[Index] = Screen[Index] - static_cast<DOUBLE>((To.Y - From.Y) * SgSubpixel) / Area;
                ScreenDy[Index] = Screen[Index] + static_cast<DOUBLE>((To.X - From.X) * SgSubpixel) / Area;
            }
            SgPerspective(Screen, V, W);
            SgPerspective(ScreenDx, V, Wx);
            SgPerspective(ScreenDy, V, Wy);

            Fragment.Front = Front;
            Fragment.Z = static_cast<FLOAT>(Screen[0] * V[0]->Z + Screen[1] * V[1]->Z + Screen[2] * V[2]->Z);
            Fragment.W = static_cast<FLOAT>(Screen[0] * SgVertexW(V[0]) + Screen[1] * SgVertexW(V[1]) +
                                            Screen[2] * SgVertexW(V[2]));
            Fragment.NdcZ = static_cast<FLOAT>(Screen[0] * V[0]->NdcZ + Screen[1] * V[1]->NdcZ + Screen[2] * V[2]->NdcZ);
            Fragment.ClipZ = V[0]->ClipZ;
            Fragment.ClipMask = V[0]->ClipMask;
            for (UINT Plane = 0; Plane < SgMaxClipPlanes; ++Plane)
            {
                Fragment.ClipDistance[Plane] = static_cast<FLOAT>(Screen[0] * V[0]->ClipDistance[Plane] +
                                                                  Screen[1] * V[1]->ClipDistance[Plane] +
                                                                  Screen[2] * V[2]->ClipDistance[Plane]);
            }
            for (UINT Channel = 0; Channel < 4; Channel++)
            {
                if (Flat)
                {
                    Fragment.Diffuse[Channel] = A->Diffuse[Channel];
                    Fragment.Specular[Channel] = A->Specular[Channel];
                }
                else
                {
                    Fragment.Diffuse[Channel] = static_cast<FLOAT>(W[0] * V[0]->Diffuse[Channel] +
                                                                   W[1] * V[1]->Diffuse[Channel] +
                                                                   W[2] * V[2]->Diffuse[Channel]);
                    Fragment.Specular[Channel] = static_cast<FLOAT>(W[0] * V[0]->Specular[Channel] +
                                                                    W[1] * V[1]->Specular[Channel] +
                                                                    W[2] * V[2]->Specular[Channel]);
                }
            }
            /* Vertex fog lives in the specular alpha and is interpolated even when shading is flat */
            if (Flat)
            {
                Fragment.Specular[3] = static_cast<FLOAT>(W[0] * V[0]->Specular[3] + W[1] * V[1]->Specular[3] +
                                                          W[2] * V[2]->Specular[3]);
            }
            for (UINT Set = 0; Set < SgMaxTexCoords; Set++)
            {
                for (UINT Channel = 0; Channel < 4; Channel++)
                {
                    DOUBLE Here = W[0] * V[0]->Tex[Set][Channel] + W[1] * V[1]->Tex[Set][Channel] +
                                  W[2] * V[2]->Tex[Set][Channel];

                    Fragment.Tex[Set][Channel] = static_cast<FLOAT>(Here);
                    Fragment.TexDx[Set][Channel] = static_cast<FLOAT>(Wx[0] * V[0]->Tex[Set][Channel] +
                                                                      Wx[1] * V[1]->Tex[Set][Channel] +
                                                                      Wx[2] * V[2]->Tex[Set][Channel] - Here);
                    Fragment.TexDy[Set][Channel] = static_cast<FLOAT>(Wy[0] * V[0]->Tex[Set][Channel] +
                                                                      Wy[1] * V[1]->Tex[Set][Channel] +
                                                                      Wy[2] * V[2]->Tex[Set][Channel] - Here);
                }
            }
            SgShadePixel(Device, X, Y, &Fragment);
        }
    }
}

static
VOID
SgLerpFragment(
    _In_ const SgVertex* A,
    _In_ const SgVertex* B,
    _In_ FLOAT T,
    _In_ BOOLEAN Flat,
    _Out_ SgFragment* Fragment)
{
    ZeroMemory(Fragment, sizeof(*Fragment));
    Fragment->Front = TRUE;
    Fragment->Z = A->Z + (B->Z - A->Z) * T;
    Fragment->W = SgVertexW(A) + (SgVertexW(B) - SgVertexW(A)) * T;
    Fragment->NdcZ = A->NdcZ + (B->NdcZ - A->NdcZ) * T;
    Fragment->ClipZ = A->ClipZ;
    Fragment->ClipMask = A->ClipMask;
    for (UINT Plane = 0; Plane < SgMaxClipPlanes; ++Plane)
        Fragment->ClipDistance[Plane] = A->ClipDistance[Plane] + (B->ClipDistance[Plane] - A->ClipDistance[Plane]) * T;
    for (UINT Channel = 0; Channel < 4; Channel++)
    {
        Fragment->Diffuse[Channel] = Flat ? A->Diffuse[Channel] : A->Diffuse[Channel] + (B->Diffuse[Channel] - A->Diffuse[Channel]) * T;
        Fragment->Specular[Channel] = Flat ? A->Specular[Channel] : A->Specular[Channel] + (B->Specular[Channel] - A->Specular[Channel]) * T;
    }
    for (UINT Set = 0; Set < SgMaxTexCoords; Set++)
    {
        for (UINT Channel = 0; Channel < 4; Channel++)
            Fragment->Tex[Set][Channel] = A->Tex[Set][Channel] + (B->Tex[Set][Channel] - A->Tex[Set][Channel]) * T;
    }
}

VOID
SgDrawLine(
    _In_ SgDevice* Device,
    _In_ const SgVertex* A,
    _In_ const SgVertex* B)
{
    BOOLEAN Flat = Device->RenderStates[D3DRS_SHADEMODE] == D3DSHADE_FLAT;
    BOOLEAN Last = Device->RenderStates[D3DRS_LASTPIXEL] != 0;
    FLOAT Dx = B->X - A->X;
    FLOAT Dy = B->Y - A->Y;
    BOOLEAN AlongX = fabsf(Dx) >= fabsf(Dy);
    FLOAT Start = AlongX ? A->X : A->Y;
    FLOAT End = AlongX ? B->X : B->Y;
    FLOAT Length = End - Start;
    LONG Step = Length >= 0.0f ? 1 : -1;
    LONG First;
    LONG Stop;
    RECT Clip;

    if (!SgClipRect(Device, &Clip) || Length == 0.0f)
        return;
    First = Step > 0 ? static_cast<LONG>(ceilf(Start)) : static_cast<LONG>(floorf(Start));
    Stop = Step > 0 ? static_cast<LONG>(ceilf(End)) : static_cast<LONG>(floorf(End));
    if (Last)
        Stop += Step;

    for (LONG Major = First; Major != Stop; Major += Step)
    {
        FLOAT T = (static_cast<FLOAT>(Major) - Start) / Length;
        LONG X;
        LONG Y;
        POINT Point;
        SgFragment Fragment;

        if (T < 0.0f || T > 1.0f)
            continue;
        if (AlongX)
        {
            X = Major;
            /* The bottom diamond tip belongs to the row above a half-pixel tie. */
            Y = static_cast<LONG>(ceilf(A->Y + Dy * T - 0.5f));
        }
        else
        {
            Y = Major;
            X = static_cast<LONG>(floorf(A->X + Dx * T + 0.5f));
        }
        Point.x = X;
        Point.y = Y;
        if (!PtInRect(&Clip, Point))
            continue;
        SgLerpFragment(A, B, T, Flat, &Fragment);
        SgShadePixel(Device, X, Y, &Fragment);
    }
}

VOID
SgDrawPoint(
    _In_ SgDevice* Device,
    _In_ const SgVertex* A)
{
    SgFragment Fragment;
    POINT Point;
    RECT Clip;

    if (!SgClipRect(Device, &Clip))
        return;
    Point.x = static_cast<LONG>(floorf(A->X + 0.5f));
    Point.y = static_cast<LONG>(floorf(A->Y + 0.5f));
    if (!PtInRect(&Clip, Point))
        return;
    SgLerpFragment(A, A, 0.0f, TRUE, &Fragment);
    SgShadePixel(Device, Point.x, Point.y, &Fragment);
}
