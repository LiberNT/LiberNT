/*
 * PROJECT:     LiberNT ReactX Direct3D 8
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Conversions between the Direct3D 8 API and the Direct3D 9 core
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "d3d8.hpp"

#include <stddef.h>

extern const GUID D8WrapperGuid = { 0x6b5c4a1e, 0x2f3d, 0x4e8b, { 0x9a, 0x71, 0x3c, 0x5d, 0x0e, 0x8f, 0x42, 0xb6 } };
extern const GUID D8AnchorGuid = { 0x6b5c4a1f, 0x2f3d, 0x4e8b, { 0x9a, 0x71, 0x3c, 0x5d, 0x0e, 0x8f, 0x42, 0xb6 } };
extern const GUID D8DormantGuid = { 0x6b5c4a20, 0x2f3d, 0x4e8b, { 0x9a, 0x71, 0x3c, 0x5d, 0x0e, 0x8f, 0x42, 0xb6 } };

static_assert(offsetof(D3DCAPS8, MaxPixelShaderValue) == offsetof(d3d9::D3DCAPS9, PixelShader1xMaxValue),
              "D3DCAPS8 is the leading part of D3DCAPS9");
static_assert(sizeof(D3DVIEWPORT8) == sizeof(d3d9::D3DVIEWPORT9), "viewports have one layout");
static_assert(sizeof(D3DMATERIAL8) == sizeof(d3d9::D3DMATERIAL9), "materials have one layout");
static_assert(sizeof(D3DLIGHT8) == sizeof(d3d9::D3DLIGHT9), "lights have one layout");
static_assert(sizeof(D3DCLIPSTATUS8) == sizeof(d3d9::D3DCLIPSTATUS9), "clip status has one layout");
static_assert(sizeof(D3DRECTPATCH_INFO) == sizeof(d3d9::D3DRECTPATCH_INFO), "patch infos have one layout");
static_assert(sizeof(D3DTRIPATCH_INFO) == sizeof(d3d9::D3DTRIPATCH_INFO), "patch infos have one layout");

static constexpr DWORD D8Caps2Known = D3DCAPS2_NO2DDURING3DSCENE | D3DCAPS2_FULLSCREENGAMMA |
                                      D3DCAPS2_CANRENDERWINDOWED | D3DCAPS2_CANCALIBRATEGAMMA |
                                      D3DCAPS2_RESERVED | D3DCAPS2_CANMANAGERESOURCE |
                                      D3DCAPS2_DYNAMICTEXTURES;
static constexpr DWORD D8Caps3Known = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD;
static constexpr DWORD D8PrimitiveMiscKnown = 0x00001FFF;
static constexpr DWORD D8BlendCapsKnown = 0x00001FFF;
static constexpr DWORD D8LineCapsKnown = 0x0000001F;
static constexpr DWORD D8StencilCapsKnown = 0x000000FF;
static constexpr DWORD D8VertexProcessingKnown = 0x000000FF;
static constexpr DWORD D8Raster9Only = 0x0F000000;
static constexpr DWORD D8RasterDepthBias9 = 0x04000000;
static constexpr DWORD D8FilterQuad9 = 0x00001800 | 0x18000000;

VOID
D8CapsFrom9(
    _In_ const d3d9::D3DCAPS9* Caps9,
    _Out_ D3DCAPS8* Caps)
{
    CopyMemory(Caps, Caps9, sizeof(*Caps));

    Caps->Caps2 = (Caps->Caps2 & D8Caps2Known) | D3DCAPS2_CANRENDERWINDOWED;
    Caps->Caps3 &= D8Caps3Known;
    Caps->PrimitiveMiscCaps &= D8PrimitiveMiscKnown;
    if ((Caps9->RasterCaps & D8RasterDepthBias9) != 0)
        Caps->RasterCaps |= D3DPRASTERCAPS_ZBIAS;
    Caps->RasterCaps &= ~D8Raster9Only;
    Caps->SrcBlendCaps &= D8BlendCapsKnown;
    Caps->DestBlendCaps &= D8BlendCapsKnown;
    Caps->LineCaps &= D8LineCapsKnown;
    Caps->StencilCaps &= D8StencilCapsKnown;
    Caps->VertexProcessingCaps &= D8VertexProcessingKnown;
    Caps->TextureFilterCaps &= ~D8FilterQuad9;
    Caps->CubeTextureFilterCaps &= ~D8FilterQuad9;
    Caps->VolumeTextureFilterCaps &= ~D8FilterQuad9;

    if (Caps->VertexShaderVersion > D3DVS_VERSION(1, 1))
        Caps->VertexShaderVersion = D3DVS_VERSION(1, 1);
    if (Caps->PixelShaderVersion > D3DPS_VERSION(1, 4))
        Caps->PixelShaderVersion = D3DPS_VERSION(1, 4);
    if (Caps->MaxVertexShaderConst > 256)
        Caps->MaxVertexShaderConst = 256;
}

HRESULT
D8PresentParametersTo9(
    _Inout_ D3DPRESENT_PARAMETERS* Parameters,
    _Out_ d3d9::D3DPRESENT_PARAMETERS* Parameters9)
{
    ZeroMemory(Parameters9, sizeof(*Parameters9));

    if (Parameters->SwapEffect < D3DSWAPEFFECT_DISCARD || Parameters->SwapEffect > D3DSWAPEFFECT_COPY_VSYNC)
        return D3DERR_INVALIDCALL;
    if (Parameters->BackBufferCount == 0)
        Parameters->BackBufferCount = 1;

    Parameters9->BackBufferWidth = Parameters->BackBufferWidth;
    Parameters9->BackBufferHeight = Parameters->BackBufferHeight;
    Parameters9->BackBufferFormat = static_cast<d3d9::D3DFORMAT>(Parameters->BackBufferFormat);
    Parameters9->BackBufferCount = Parameters->BackBufferCount;
    Parameters9->MultiSampleType = static_cast<d3d9::D3DMULTISAMPLE_TYPE>(Parameters->MultiSampleType);
    Parameters9->MultiSampleQuality = 0;
    Parameters9->hDeviceWindow = Parameters->hDeviceWindow;
    Parameters9->Windowed = Parameters->Windowed;
    Parameters9->EnableAutoDepthStencil = Parameters->EnableAutoDepthStencil;
    Parameters9->AutoDepthStencilFormat = static_cast<d3d9::D3DFORMAT>(Parameters->AutoDepthStencilFormat);
    Parameters9->Flags = Parameters->Flags;
    if (Parameters->MultiSampleType != D3DMULTISAMPLE_NONE)
        Parameters9->Flags &= ~D3DPRESENTFLAG_LOCKABLE_BACKBUFFER;

    if (Parameters->SwapEffect == D3DSWAPEFFECT_COPY_VSYNC)
        Parameters9->SwapEffect = d3d9::D3DSWAPEFFECT_COPY;
    else
        Parameters9->SwapEffect = static_cast<d3d9::D3DSWAPEFFECT>(Parameters->SwapEffect);

    if (Parameters->Windowed)
    {
        Parameters9->FullScreen_RefreshRateInHz = 0;
        /* A Direct3D 8 windowed swap chain waits for nothing unless it asked for COPY_VSYNC */
        Parameters9->PresentationInterval = Parameters->SwapEffect == D3DSWAPEFFECT_COPY_VSYNC ?
                                            D3DPRESENT_INTERVAL_ONE : D3DPRESENT_INTERVAL_IMMEDIATE;
    }
    else
    {
        Parameters9->FullScreen_RefreshRateInHz = Parameters->FullScreen_RefreshRateInHz;
        Parameters9->PresentationInterval = Parameters->FullScreen_PresentationInterval;
    }
    return D3D_OK;
}

BOOLEAN
D8FormatBlock(
    _In_ D3DFORMAT Format,
    _Out_ UINT* BlockWidth,
    _Out_ UINT* BlockHeight,
    _Out_ UINT* BlockBytes)
{
    *BlockWidth = 1;
    *BlockHeight = 1;
    switch (static_cast<DWORD>(Format))
    {
    case D3DFMT_DXT1:
        *BlockWidth = 4;
        *BlockHeight = 4;
        *BlockBytes = 8;
        return TRUE;
    case D3DFMT_DXT2:
    case D3DFMT_DXT3:
    case D3DFMT_DXT4:
    case D3DFMT_DXT5:
        *BlockWidth = 4;
        *BlockHeight = 4;
        *BlockBytes = 16;
        return TRUE;
    case D3DFMT_A8R8G8B8:
    case D3DFMT_X8R8G8B8:
    case D3DFMT_A2B10G10R10:
    case d3d9::D3DFMT_A8B8G8R8:
    case d3d9::D3DFMT_X8B8G8R8:
    case D3DFMT_G16R16:
    case D3DFMT_X8L8V8U8:
    case D3DFMT_Q8W8V8U8:
    case D3DFMT_V16U16:
    case D3DFMT_W11V11U10:
    case D3DFMT_A2W10V10U10:
    case D3DFMT_D32:
    case D3DFMT_D24S8:
    case D3DFMT_D24X8:
    case D3DFMT_D24X4S4:
    case D3DFMT_INDEX32:
        *BlockBytes = 4;
        return TRUE;
    case D3DFMT_R8G8B8:
        *BlockBytes = 3;
        return TRUE;
    case D3DFMT_R5G6B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A1R5G5B5:
    case D3DFMT_A4R4G4B4:
    case D3DFMT_A8R3G3B2:
    case D3DFMT_X4R4G4B4:
    case D3DFMT_A8P8:
    case D3DFMT_A8L8:
    case D3DFMT_V8U8:
    case D3DFMT_L6V5U5:
    case D3DFMT_D16_LOCKABLE:
    case D3DFMT_D15S1:
    case D3DFMT_D16:
    case D3DFMT_INDEX16:
    case D3DFMT_UYVY:
    case D3DFMT_YUY2:
        *BlockBytes = 2;
        return TRUE;
    case D3DFMT_R3G3B2:
    case D3DFMT_A8:
    case D3DFMT_P8:
    case D3DFMT_L8:
    case D3DFMT_A4L4:
        *BlockBytes = 1;
        return TRUE;
    default:
        *BlockBytes = 0;
        return FALSE;
    }
}

UINT
D8SurfaceSize(
    _In_ D3DFORMAT Format,
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ UINT Depth)
{
    UINT BlockWidth;
    UINT BlockHeight;
    UINT BlockBytes;

    if (!D8FormatBlock(Format, &BlockWidth, &BlockHeight, &BlockBytes))
        return 0;
    return ((((Width + BlockWidth - 1) / BlockWidth) * BlockBytes + 3) & ~3U) *
           ((Height + BlockHeight - 1) / BlockHeight) * Depth;
}

DWORD
D8SamplerStateOf(
    _In_ DWORD Type)
{
    switch (Type)
    {
    case D3DTSS_ADDRESSU:
        return d3d9::D3DSAMP_ADDRESSU;
    case D3DTSS_ADDRESSV:
        return d3d9::D3DSAMP_ADDRESSV;
    case D3DTSS_ADDRESSW:
        return d3d9::D3DSAMP_ADDRESSW;
    case D3DTSS_BORDERCOLOR:
        return d3d9::D3DSAMP_BORDERCOLOR;
    case D3DTSS_MAGFILTER:
        return d3d9::D3DSAMP_MAGFILTER;
    case D3DTSS_MINFILTER:
        return d3d9::D3DSAMP_MINFILTER;
    case D3DTSS_MIPFILTER:
        return d3d9::D3DSAMP_MIPFILTER;
    case D3DTSS_MIPMAPLODBIAS:
        return d3d9::D3DSAMP_MIPMAPLODBIAS;
    case D3DTSS_MAXMIPLEVEL:
        return d3d9::D3DSAMP_MAXMIPLEVEL;
    case D3DTSS_MAXANISOTROPY:
        return d3d9::D3DSAMP_MAXANISOTROPY;
    default:
        return 0;
    }
}

BOOLEAN
D8UsageOfRegister(
    _In_ DWORD Register,
    _Out_ BYTE* Usage,
    _Out_ BYTE* UsageIndex)
{
    *UsageIndex = 0;
    switch (Register)
    {
    case D3DVSDE_POSITION:
        *Usage = d3d9::D3DDECLUSAGE_POSITION;
        return TRUE;
    case D3DVSDE_BLENDWEIGHT:
        *Usage = d3d9::D3DDECLUSAGE_BLENDWEIGHT;
        return TRUE;
    case D3DVSDE_BLENDINDICES:
        *Usage = d3d9::D3DDECLUSAGE_BLENDINDICES;
        return TRUE;
    case D3DVSDE_NORMAL:
        *Usage = d3d9::D3DDECLUSAGE_NORMAL;
        return TRUE;
    case D3DVSDE_PSIZE:
        *Usage = d3d9::D3DDECLUSAGE_PSIZE;
        return TRUE;
    case D3DVSDE_DIFFUSE:
        *Usage = d3d9::D3DDECLUSAGE_COLOR;
        return TRUE;
    case D3DVSDE_SPECULAR:
        *Usage = d3d9::D3DDECLUSAGE_COLOR;
        *UsageIndex = 1;
        return TRUE;
    case D3DVSDE_POSITION2:
        *Usage = d3d9::D3DDECLUSAGE_POSITION;
        *UsageIndex = 1;
        return TRUE;
    case D3DVSDE_NORMAL2:
        *Usage = d3d9::D3DDECLUSAGE_NORMAL;
        *UsageIndex = 1;
        return TRUE;
    default:
        if (Register >= D3DVSDE_TEXCOORD0 && Register <= D3DVSDE_TEXCOORD7)
        {
            *Usage = d3d9::D3DDECLUSAGE_TEXCOORD;
            *UsageIndex = static_cast<BYTE>(Register - D3DVSDE_TEXCOORD0);
            return TRUE;
        }
        return FALSE;
    }
}

static
UINT
D8DataTypeSize(
    _In_ DWORD Type)
{
    switch (Type)
    {
    case D3DVSDT_FLOAT1:
        return 4;
    case D3DVSDT_FLOAT2:
        return 8;
    case D3DVSDT_FLOAT3:
        return 12;
    case D3DVSDT_FLOAT4:
        return 16;
    case D3DVSDT_D3DCOLOR:
    case D3DVSDT_UBYTE4:
    case D3DVSDT_SHORT2:
        return 4;
    case D3DVSDT_SHORT4:
        return 8;
    default:
        return 0;
    }
}

HRESULT
D8ParseDeclaration(
    _In_ const DWORD* Tokens,
    _Out_ D8Declaration* Declaration)
{
    static const d3d9::D3DVERTEXELEMENT9 End = { 0xFF, 0, d3d9::D3DDECLTYPE_UNUSED, 0, 0, 0 };
    WORD Stream = 0;
    WORD Offset = 0;
    UINT Index = 0;
    UINT ConstantStart = 0;
    UINT ConstantEnd = 0;

    ZeroMemory(Declaration, sizeof(*Declaration));
    for (;;)
    {
        DWORD Token = Tokens[Index];
        DWORD Type = (Token & D3DVSD_TOKENTYPEMASK) >> D3DVSD_TOKENTYPESHIFT;

        if (Token == D3DVSD_END())
            break;
        Index += 1;
        if (Index > 4096)
            return D3DERR_INVALIDCALL;

        switch (Type)
        {
        case D3DVSD_TOKEN_NOP:
            break;

        case D3DVSD_TOKEN_STREAM:
            if ((Token & D3DVSD_STREAMTESSMASK) != 0)
                return D3DERR_INVALIDCALL;
            Stream = static_cast<WORD>(Token & D3DVSD_STREAMNUMBERMASK);
            Offset = 0;
            break;

        case D3DVSD_TOKEN_STREAMDATA:
            if ((Token & D3DVSD_DATALOADTYPEMASK) != 0)
            {
                Offset = static_cast<WORD>(Offset + 4 * ((Token & D3DVSD_SKIPCOUNTMASK) >> D3DVSD_SKIPCOUNTSHIFT));
            }
            else
            {
                DWORD Register = Token & D3DVSD_VERTEXREGMASK;
                DWORD DataType = (Token & D3DVSD_DATATYPEMASK) >> D3DVSD_DATATYPESHIFT;
                d3d9::D3DVERTEXELEMENT9* Element;
                BYTE Usage;
                BYTE UsageIndex;

                if (Declaration->ElementCount >= D8MaxVertexRegisters || D8DataTypeSize(DataType) == 0 ||
                    !D8UsageOfRegister(Register, &Usage, &UsageIndex) ||
                    (Declaration->Registers & (1UL << Register)) != 0)
                {
                    return D3DERR_INVALIDCALL;
                }
                Element = &Declaration->Elements[Declaration->ElementCount++];
                Element->Stream = Stream;
                Element->Offset = Offset;
                Element->Type = static_cast<BYTE>(DataType);
                Element->Method = d3d9::D3DDECLMETHOD_DEFAULT;
                Element->Usage = Usage;
                Element->UsageIndex = UsageIndex;
                Declaration->Registers |= 1UL << Register;
                Offset = static_cast<WORD>(Offset + D8DataTypeSize(DataType));
            }
            break;

        case D3DVSD_TOKEN_CONSTMEM:
        {
            UINT Count = (Token & D3DVSD_CONSTCOUNTMASK) >> D3DVSD_CONSTCOUNTSHIFT;

            if (ConstantStart == 0)
                ConstantStart = Index - 1;
            Index += Count * 4;
            ConstantEnd = Index;
            break;
        }

        case D3DVSD_TOKEN_EXT:
            Index += (Token & D3DVSD_EXTCOUNTMASK) >> D3DVSD_EXTCOUNTSHIFT;
            break;

        /* FIXME: tessellator tokens make normals and texture coordinates the device does not generate */
        case D3DVSD_TOKEN_TESSELLATOR:
            break;

        default:
            return D3DERR_INVALIDCALL;
        }
    }

    Declaration->Elements[Declaration->ElementCount] = End;
    Declaration->TokenCount = Index + 1;
    if (ConstantEnd != 0)
    {
        Declaration->ConstantTokens = ConstantEnd - ConstantStart;
        Declaration->Constants = new (std::nothrow) DWORD[Declaration->ConstantTokens];
        if (Declaration->Constants == nullptr)
            return E_OUTOFMEMORY;
        CopyMemory(Declaration->Constants, &Tokens[ConstantStart], Declaration->ConstantTokens * sizeof(DWORD));
    }
    return D3D_OK;
}

static
UINT
D8ParameterCount(
    _In_ DWORD Opcode,
    _In_ DWORD Version)
{
    BOOLEAN Pixel = (Version & 0xFFFF0000) == 0xFFFF0000;

    switch (Opcode)
    {
    case d3d9::D3DSIO_DCL:
        return Pixel ? ~0U : 2;
    case D3DSIO_NOP:
        return 0;
    case D3DSIO_MOV:
    case D3DSIO_RCP:
    case D3DSIO_RSQ:
    case D3DSIO_EXP:
    case D3DSIO_LOG:
    case D3DSIO_LIT:
    case D3DSIO_FRC:
    case D3DSIO_EXPP:
    case D3DSIO_LOGP:
    case D3DSIO_TEXBEM:
    case D3DSIO_TEXBEML:
    case D3DSIO_TEXREG2AR:
    case D3DSIO_TEXREG2GB:
    case D3DSIO_TEXM3x2PAD:
    case D3DSIO_TEXM3x2TEX:
    case D3DSIO_TEXM3x3PAD:
    case D3DSIO_TEXM3x3TEX:
    case D3DSIO_TEXM3x3VSPEC:
    case D3DSIO_TEXREG2RGB:
    case D3DSIO_TEXDP3TEX:
    case D3DSIO_TEXM3x2DEPTH:
    case D3DSIO_TEXDP3:
    case D3DSIO_TEXM3x3:
        return 2;
    case D3DSIO_TEXKILL:
    case D3DSIO_TEXDEPTH:
        return 1;
    case D3DSIO_TEXCOORD:
    case D3DSIO_TEX:
        return Pixel && Version < D3DPS_VERSION(1, 4) ? 1 : 2;
    case D3DSIO_TEXM3x3SPEC:
    case D3DSIO_ADD:
    case D3DSIO_SUB:
    case D3DSIO_MUL:
    case D3DSIO_DP3:
    case D3DSIO_DP4:
    case D3DSIO_MIN:
    case D3DSIO_MAX:
    case D3DSIO_SLT:
    case D3DSIO_SGE:
    case D3DSIO_DST:
    case D3DSIO_M4x4:
    case D3DSIO_M4x3:
    case D3DSIO_M3x4:
    case D3DSIO_M3x3:
    case D3DSIO_M3x2:
    case D3DSIO_BEM:
        return 3;
    case D3DSIO_MAD:
    case D3DSIO_LRP:
    case D3DSIO_CND:
    case D3DSIO_CMP:
        return 4;
    case D3DSIO_DEF:
        return 5;
    case D3DSIO_PHASE:
        return 0;
    default:
        return ~0U;
    }
}

UINT
D8ShaderLength(
    _In_ const DWORD* Function)
{
    UINT Index = 1;

    for (;;)
    {
        DWORD Token = Function[Index];
        DWORD Opcode = Token & D3DSI_OPCODE_MASK;
        UINT Count;

        if (Token == D3DSIO_END)
            return Index + 1;
        if (Opcode == D3DSIO_COMMENT)
        {
            Index += 1 + ((Token & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT);
        }
        else
        {
            Count = D8ParameterCount(Opcode, Function[0]);
            if (Count == ~0U)
                return 0;
            Index += 1 + Count;
        }
        if (Index > 65536)
            return 0;
    }
}

BOOLEAN
D8ShaderRegistersRead(
    _In_ const DWORD* Function,
    _Out_ DWORD* Inputs,
    _Out_ UINT* ConstantEnd)
{
    UINT Index = 1;

    *Inputs = 0;
    *ConstantEnd = 0;
    for (;;)
    {
        DWORD Token = Function[Index];
        DWORD Opcode = Token & D3DSI_OPCODE_MASK;
        UINT Count;

        if (Token == D3DSIO_END)
            return TRUE;
        if (Opcode == D3DSIO_COMMENT)
        {
            Index += 1 + ((Token & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT);
            continue;
        }
        Count = D8ParameterCount(Opcode, Function[0]);
        if (Count == ~0U)
            return FALSE;

        /* The parameters of def are a register and four literals, never registers read */
        for (UINT Parameter = 1; Opcode != D3DSIO_DEF && Opcode != d3d9::D3DSIO_DCL &&
             Parameter < Count; Parameter++)
        {
            DWORD Source = Function[Index + 1 + Parameter];
            DWORD Type = ((Source & D3DSP_REGTYPE_MASK) >> D3DSP_REGTYPE_SHIFT) |
                         ((Source & D3DSP_REGTYPE_MASK2) >> D3DSP_REGTYPE_SHIFT2);
            DWORD Number = Source & D3DSP_REGNUM_MASK;

            if (Type == d3d9::D3DSPR_INPUT)
                *Inputs |= 1UL << (Number & 31);
            else if (Type == d3d9::D3DSPR_CONST && (Source & D3DVS_ADDRESSMODE_MASK) == 0 && Number + 1 > *ConstantEnd)
                *ConstantEnd = Number + 1;
        }
        Index += 1 + Count;
        if (Index > 65536)
            return FALSE;
    }
}

static
DWORD
D8MatrixRows(
    _In_ DWORD Opcode)
{
    switch (Opcode)
    {
    case D3DSIO_M4x4:
    case D3DSIO_M3x4:
        return D3DSP_WRITEMASK_ALL;
    case D3DSIO_M4x3:
    case D3DSIO_M3x3:
        return D3DSP_WRITEMASK_0 | D3DSP_WRITEMASK_1 | D3DSP_WRITEMASK_2;
    case D3DSIO_M3x2:
        return D3DSP_WRITEMASK_0 | D3DSP_WRITEMASK_1;
    default:
        return 0;
    }
}

static
UINT
D8TranslateVertexInstruction(
    _In_reads_(Length) const DWORD* Instruction,
    _In_ UINT Length,
    _In_ DWORD FreeRegister,
    _Out_writes_(16) DWORD* Out)
{
    const DWORD ScalarOutputs = 0x80000000 | (static_cast<DWORD>(d3d9::D3DSPR_RASTOUT) << D3DSP_REGTYPE_SHIFT);
    DWORD Opcode = Instruction[0] & D3DSI_OPCODE_MASK;
    DWORD Rows = D8MatrixRows(Opcode);
    DWORD Destination;
    DWORD Mask;
    UINT Written = 0;

    CopyMemory(Out, Instruction, Length * sizeof(DWORD));
    if (Length < 3 || Opcode == D3DSIO_DEF || Opcode == d3d9::D3DSIO_DCL)
        return Length;
    Destination = Instruction[1];
    Mask = Destination & D3DSP_WRITEMASK_ALL;

    /* A scalar instruction's source without a replicate swizzle reads w in version 1 vertex shaders */
    if (Opcode == D3DSIO_RCP || Opcode == D3DSIO_RSQ || Opcode == D3DSIO_EXP || Opcode == D3DSIO_LOG ||
        Opcode == D3DSIO_EXPP || Opcode == D3DSIO_LOGP)
    {
        DWORD Swizzle = (Out[2] & D3DVS_SWIZZLE_MASK) >> D3DVS_SWIZZLE_SHIFT;

        if (Swizzle != (Swizzle & 3) * 0x55)
            Out[2] = (Out[2] & ~D3DVS_SWIZZLE_MASK) | D3DVS_W_W | D3DVS_Y_W | D3DVS_Z_W | D3DVS_X_W;
    }

    /* Fog and the point size take the x result, whatever else the mask names */
    if ((Destination & ~D3DSP_WRITEMASK_ALL) == (ScalarOutputs | D3DSRO_FOG) ||
        (Destination & ~D3DSP_WRITEMASK_ALL) == (ScalarOutputs | D3DSRO_POINT_SIZE))
    {
        if (Opcode == D3DSIO_FRC || Mask == 0)
            return Length;
        if ((Mask & D3DSP_WRITEMASK_0) == 0)
            return 0;
        Out[1] = Destination | D3DSP_WRITEMASK_ALL;
        if (Opcode == D3DSIO_LIT || Opcode == D3DSIO_DST)
        {
            Out[0] = D3DSIO_SGE;
            Out[2] = Instruction[2] & ~D3DVS_SWIZZLE_MASK;
            Out[3] = Out[2];
            return 4;
        }
        if (Rows != 0)
        {
            Out[0] = Opcode == D3DSIO_M4x4 || Opcode == D3DSIO_M4x3 ? D3DSIO_DP4 : D3DSIO_DP3;
            return Length;
        }
        if (Opcode == D3DSIO_DP3 || Opcode == D3DSIO_DP4)
            return Length;
        for (UINT Source = 2; Source < Length; Source++)
        {
            DWORD Lead = (Out[Source] >> D3DVS_SWIZZLE_SHIFT) & 3;

            Out[Source] = (Out[Source] & ~D3DVS_SWIZZLE_MASK) | ((Lead * 0x55) << D3DVS_SWIZZLE_SHIFT);
        }
        return Length;
    }

    if (Rows == 0 || (Mask & Rows) == 0)
        return Length;
    Mask &= Rows;
    Destination = (Destination & ~D3DSP_WRITEMASK_ALL) | Mask;
    Out[1] = Destination;
    if (((Destination ^ Instruction[2]) & (D3DSP_REGTYPE_MASK | D3DSP_REGNUM_MASK)) == 0)
    {
        if (FreeRegister == ~0U)
            return Length;
        Out[1] = 0x80000000 | (static_cast<DWORD>(d3d9::D3DSPR_TEMP) << D3DSP_REGTYPE_SHIFT) | Mask | FreeRegister;
    }
    if (Mask == Rows)
    {
        Written = Length;
    }
    else
    {
        DWORD Target = Out[1] & ~D3DSP_WRITEMASK_ALL;

        for (DWORD Row = 0; Row < 4; Row++)
        {
            if ((Mask & (D3DSP_WRITEMASK_0 << Row)) == 0)
                continue;
            Out[Written++] = Opcode == D3DSIO_M4x4 || Opcode == D3DSIO_M4x3 ? D3DSIO_DP4 : D3DSIO_DP3;
            Out[Written++] = Target | (D3DSP_WRITEMASK_0 << Row);
            Out[Written++] = Instruction[2];
            Out[Written++] = Instruction[3] + Row;
        }
    }
    if (((Destination ^ Instruction[2]) & (D3DSP_REGTYPE_MASK | D3DSP_REGNUM_MASK)) == 0)
    {
        Out[Written++] = D3DSIO_MOV;
        Out[Written++] = Destination;
        Out[Written++] = 0x80000000 | (static_cast<DWORD>(d3d9::D3DSPR_TEMP) << D3DSP_REGTYPE_SHIFT) | D3DVS_NOSWIZZLE |
                         FreeRegister;
    }
    return Written;
}

HRESULT
D8TranslateVertexShader(
    _In_ const DWORD* Function,
    _In_ DWORD Registers,
    _Outptr_ DWORD** Translated,
    _Out_ UINT* TokenCount)
{
    UINT Length;
    UINT Declarations = 0;
    UINT First = 1;
    UINT Out;
    const DWORD Position = 0x80000000 | (static_cast<DWORD>(d3d9::D3DSPR_RASTOUT) << D3DSP_REGTYPE_SHIFT) | D3DSRO_POSITION;
    DWORD PositionMask = 0;
    DWORD Temporaries = 0;
    DWORD FreeRegister = ~0U;
    DWORD* Copy;

    *Translated = nullptr;
    *TokenCount = 0;
    if (Function[0] != D3DVS_VERSION(1, 0) && Function[0] != D3DVS_VERSION(1, 1))
        return D3DERR_INVALIDCALL;
    Length = D8ShaderLength(Function);
    if (Length == 0)
        return D3DERR_INVALIDCALL;

    for (DWORD Register = 0; Register < 16; Register++)
    {
        if ((Registers & (1UL << Register)) != 0)
            Declarations += 1;
    }

    Copy = new (std::nothrow) DWORD[Length * 4 + Declarations * 3 + 16];
    if (Copy == nullptr)
        return E_OUTOFMEMORY;

    Copy[0] = D3DVS_VERSION(1, 1);
    Out = 1;
    for (DWORD Register = 0; Register < 16; Register++)
    {
        BYTE Usage;
        BYTE UsageIndex;

        if ((Registers & (1UL << Register)) == 0 || !D8UsageOfRegister(Register, &Usage, &UsageIndex))
            continue;
        Copy[Out++] = d3d9::D3DSIO_DCL;
        Copy[Out++] = 0x80000000 | Usage | (static_cast<DWORD>(UsageIndex) << D3DSP_DCL_USAGEINDEX_SHIFT);
        Copy[Out++] = 0x80000000 | (static_cast<DWORD>(d3d9::D3DSPR_INPUT) << D3DSP_REGTYPE_SHIFT) |
                      D3DSP_WRITEMASK_ALL | Register;
        if (Function[First] == d3d9::D3DSIO_DCL && Function[First + 1] == Copy[Out - 2] &&
            Function[First + 2] == Copy[Out - 1])
            First += 3;
    }
    for (UINT Index = First; Function[Index] != D3DSIO_END;)
    {
        DWORD Opcode = Function[Index] & D3DSI_OPCODE_MASK;
        UINT Size = 1 + D8ParameterCount(Opcode, Function[0]);

        if (Opcode == D3DSIO_COMMENT)
        {
            Index += 1 + ((Function[Index] & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT);
            continue;
        }
        for (UINT Parameter = 1; Parameter < Size && Opcode != D3DSIO_DEF; Parameter++)
        {
            DWORD Token = Function[Index + Parameter];

            if ((Token & D3DSP_REGTYPE_MASK) == (static_cast<DWORD>(d3d9::D3DSPR_TEMP) << D3DSP_REGTYPE_SHIFT))
                Temporaries |= 1UL << (Token & 31);
        }
        if (Size > 2 && Opcode != D3DSIO_DEF &&
            (Function[Index + 1] & ~D3DSP_WRITEMASK_ALL) == (Position & ~D3DSP_WRITEMASK_ALL))
            PositionMask |= Function[Index + 1] & (D8MatrixRows(Opcode) != 0 ? D8MatrixRows(Opcode) : D3DSP_WRITEMASK_ALL);
        Index += Size;
    }
    for (DWORD Register = 0; Register < 12; Register++)
    {
        if ((Temporaries & (1UL << Register)) == 0)
            FreeRegister = Register;
    }

    for (UINT Index = First; Function[Index] != D3DSIO_END;)
    {
        DWORD Opcode = Function[Index] & D3DSI_OPCODE_MASK;
        UINT Size = 1 + D8ParameterCount(Opcode, Function[0]);

        if (Opcode == D3DSIO_COMMENT)
        {
            Size = 1 + ((Function[Index] & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT);
            CopyMemory(&Copy[Out], &Function[Index], Size * sizeof(DWORD));
            Out += Size;
        }
        else
        {
            Out += D8TranslateVertexInstruction(&Function[Index], Size, FreeRegister, &Copy[Out]);
        }
        Index += Size;
    }

    /* Direct3D 8 asks for x and y of the position only */
    if ((PositionMask & (D3DSP_WRITEMASK_0 | D3DSP_WRITEMASK_1)) == (D3DSP_WRITEMASK_0 | D3DSP_WRITEMASK_1))
    {
        const DWORD Constant = 0x80000000 | (static_cast<DWORD>(d3d9::D3DSPR_CONST) << D3DSP_REGTYPE_SHIFT);

        if ((PositionMask & D3DSP_WRITEMASK_2) == 0)
        {
            Copy[Out++] = D3DSIO_SLT;
            Copy[Out++] = Position | D3DSP_WRITEMASK_2;
            Copy[Out++] = Constant;
            Copy[Out++] = Constant;
        }
        if ((PositionMask & D3DSP_WRITEMASK_3) == 0)
        {
            Copy[Out++] = D3DSIO_SGE;
            Copy[Out++] = Position | D3DSP_WRITEMASK_3;
            Copy[Out++] = Constant;
            Copy[Out++] = Constant;
        }
    }
    Copy[Out++] = D3DSIO_END;
    *Translated = Copy;
    *TokenCount = Out;
    return D3D_OK;
}

HRESULT
D8TranslatePixelShader(
    _In_ const DWORD* Function,
    _Outptr_ DWORD** Translated,
    _Out_ UINT* TokenCount)
{
    UINT Length;
    DWORD* Copy;

    *Translated = nullptr;
    *TokenCount = 0;
    if (Function[0] < D3DPS_VERSION(1, 0) || Function[0] > D3DPS_VERSION(1, 4))
        return D3DERR_INVALIDCALL;
    Length = D8ShaderLength(Function);
    if (Length == 0)
        return D3DERR_INVALIDCALL;

    Copy = new (std::nothrow) DWORD[Length];
    if (Copy == nullptr)
        return E_OUTOFMEMORY;
    CopyMemory(Copy, Function, Length * sizeof(DWORD));
    if (Copy[0] == D3DPS_VERSION(1, 0))
        Copy[0] = D3DPS_VERSION(1, 1);
    *Translated = Copy;
    *TokenCount = Length;
    return D3D_OK;
}
