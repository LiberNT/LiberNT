/*
 * PROJECT:     LiberNT software Direct3D 9 user-mode driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The adapter: what the driver reports and the devices it creates
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sgd9.hpp"

static constexpr DWORD SgColorTarget = FORMATOP_TEXTURE | FORMATOP_VOLUMETEXTURE | FORMATOP_CUBETEXTURE |
                                       FORMATOP_OFFSCREEN_RENDERTARGET | FORMATOP_OFFSCREENPLAIN |
                                       FORMATOP_CONVERT_TO_ARGB | FORMATOP_MEMBEROFGROUP_ARGB;
static constexpr DWORD SgDisplayable = FORMATOP_DISPLAYMODE | FORMATOP_3DACCELERATION |
                                       FORMATOP_SAME_FORMAT_RENDERTARGET;
static constexpr DWORD SgTextureOnly = FORMATOP_TEXTURE | FORMATOP_VOLUMETEXTURE | FORMATOP_CUBETEXTURE |
                                       FORMATOP_OFFSCREENPLAIN;
static constexpr DWORD SgDepthStencil = FORMATOP_ZSTENCIL | FORMATOP_ZSTENCIL_WITH_ARBITRARY_COLOR_DEPTH;

static const FORMATOP SgFormats[] =
{
    { D3DDDIFMT_X8R8G8B8, SgColorTarget | SgDisplayable | FORMATOP_SRGBWRITE, 0, 0, 0 },
    { D3DDDIFMT_A8R8G8B8, SgColorTarget | FORMATOP_SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET | FORMATOP_SRGBWRITE, 0, 0, 0 },
    { D3DDDIFMT_R5G6B5, SgColorTarget | SgDisplayable, 0, 0, 0 },
    { D3DDDIFMT_X1R5G5B5, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_A1R5G5B5, SgColorTarget | FORMATOP_SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET, 0, 0, 0 },
    { D3DDDIFMT_A4R4G4B4, SgColorTarget | FORMATOP_SAME_FORMAT_UP_TO_ALPHA_RENDERTARGET, 0, 0, 0 },
    { D3DDDIFMT_X4R4G4B4, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_A8B8G8R8, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_X8B8G8R8, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_A2R10G10B10, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_A2B10G10R10, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_G16R16, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_A16B16G16R16, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_R16F, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_G16R16F, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_A16B16G16R16F, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_R32F, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_G32R32F, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_A32B32G32R32F, SgColorTarget, 0, 0, 0 },
    { D3DDDIFMT_A8, SgTextureOnly, 0, 0, 0 },
    { D3DDDIFMT_L8, SgTextureOnly, 0, 0, 0 },
    { D3DDDIFMT_A8L8, SgTextureOnly, 0, 0, 0 },
    { D3DDDIFMT_V8U8, FORMATOP_TEXTURE | FORMATOP_BUMPMAP, 0, 0, 0 },
    { D3DDDIFMT_X8L8V8U8, FORMATOP_TEXTURE | FORMATOP_BUMPMAP, 0, 0, 0 },
    { D3DDDIFMT_L6V5U5, FORMATOP_TEXTURE | FORMATOP_BUMPMAP, 0, 0, 0 },
    { D3DDDIFMT_P8, SgTextureOnly, 0, 0, 0 },
    { D3DDDIFMT_YUY2, FORMATOP_OFFSCREENPLAIN | FORMATOP_CONVERT_TO_ARGB, 0, 0, 0 },
    { D3DDDIFMT_UYVY, FORMATOP_OFFSCREENPLAIN | FORMATOP_CONVERT_TO_ARGB, 0, 0, 0 },
    { D3DDDIFMT_DXT1, SgTextureOnly, 0, 0, 0 },
    { D3DDDIFMT_DXT2, SgTextureOnly, 0, 0, 0 },
    { D3DDDIFMT_DXT3, SgTextureOnly, 0, 0, 0 },
    { D3DDDIFMT_DXT4, SgTextureOnly, 0, 0, 0 },
    { D3DDDIFMT_DXT5, SgTextureOnly, 0, 0, 0 },
    { D3DDDIFMT_D16, SgDepthStencil, 0, 0, 0 },
    { D3DDDIFMT_D16_LOCKABLE, SgDepthStencil, 0, 0, 0 },
    { D3DDDIFMT_D24S8, SgDepthStencil, 0, 0, 0 },
    { D3DDDIFMT_D24X8, SgDepthStencil, 0, 0, 0 },
};

static constexpr D3DDDIQUERYTYPE SgQueries[] = { D3DDDIQUERYTYPE_EVENT };

static
VOID
SgFillCaps(
    _Out_ D3DCAPS9* Caps)
{
    ZeroMemory(Caps, sizeof(*Caps));
    Caps->DeviceType = D3DDEVTYPE_HAL;
    Caps->Caps2 = D3DCAPS2_DYNAMICTEXTURES;
    Caps->Caps3 = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD | D3DCAPS3_COPY_TO_VIDMEM | D3DCAPS3_COPY_TO_SYSTEMMEM;
    Caps->PresentationIntervals = D3DPRESENT_INTERVAL_IMMEDIATE | D3DPRESENT_INTERVAL_ONE;
    Caps->DevCaps = D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY |
                    D3DDEVCAPS_TLVERTEXSYSTEMMEMORY | D3DDEVCAPS_TLVERTEXVIDEOMEMORY |
                    D3DDEVCAPS_TEXTURESYSTEMMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY | D3DDEVCAPS_DRAWPRIMTLVERTEX |
                    D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_DRAWPRIMITIVES2 | D3DDEVCAPS_DRAWPRIMITIVES2EX |
                    D3DDEVCAPS_HWRASTERIZATION | D3DDEVCAPS_CANBLTSYSTONONLOCAL;
    Caps->PrimitiveMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW |
                              D3DPMISCCAPS_CULLCCW | D3DPMISCCAPS_COLORWRITEENABLE | D3DPMISCCAPS_BLENDOP |
                              D3DPMISCCAPS_TSSARGTEMP;
    Caps->RasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX |
                       D3DPRASTERCAPS_FOGTABLE | D3DPRASTERCAPS_WFOG | D3DPRASTERCAPS_ZFOG |
                       D3DPRASTERCAPS_SCISSORTEST | D3DPRASTERCAPS_DEPTHBIAS;
    Caps->ZCmpCaps = 0xFF;
    Caps->SrcBlendCaps = 0x1FFF;
    Caps->DestBlendCaps = 0x1FFF;
    Caps->AlphaCmpCaps = 0xFF;
    Caps->ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB |
                      D3DPSHADECAPS_ALPHAGOURAUDBLEND | D3DPSHADECAPS_FOGGOURAUD;
    Caps->TextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_CUBEMAP |
                        D3DPTEXTURECAPS_MIPMAP | D3DPTEXTURECAPS_MIPCUBEMAP | D3DPTEXTURECAPS_VOLUMEMAP |
                        D3DPTEXTURECAPS_MIPVOLUMEMAP | D3DPTEXTURECAPS_PROJECTED |
                        D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE;
    Caps->TextureFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MIPFPOINT |
                              D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
    Caps->CubeTextureFilterCaps = Caps->TextureFilterCaps;
    Caps->VolumeTextureFilterCaps = Caps->TextureFilterCaps;
    Caps->TextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP |
                               D3DPTADDRESSCAPS_BORDER | D3DPTADDRESSCAPS_INDEPENDENTUV |
                               D3DPTADDRESSCAPS_MIRRORONCE;
    Caps->VolumeTextureAddressCaps = Caps->TextureAddressCaps;
    Caps->LineCaps = D3DLINECAPS_TEXTURE | D3DLINECAPS_ZTEST | D3DLINECAPS_BLEND | D3DLINECAPS_ALPHACMP |
                     D3DLINECAPS_FOG;
    Caps->MaxTextureWidth = 4096;
    Caps->MaxTextureHeight = 4096;
    Caps->MaxVolumeExtent = 256;
    Caps->MaxTextureRepeat = 8192;
    Caps->MaxTextureAspectRatio = 4096;
    Caps->MaxAnisotropy = 1;
    Caps->DevCaps |= D3DDEVCAPS_HWTRANSFORMANDLIGHT;
    Caps->DeclTypes = D3DDTCAPS_UBYTE4 | D3DDTCAPS_UBYTE4N | D3DDTCAPS_SHORT2N | D3DDTCAPS_SHORT4N |
                      D3DDTCAPS_USHORT2N | D3DDTCAPS_USHORT4N | D3DDTCAPS_UDEC3 | D3DDTCAPS_DEC3N |
                      D3DDTCAPS_FLOAT16_2 | D3DDTCAPS_FLOAT16_4;
    Caps->VertexShaderVersion = D3DVS_VERSION(2, 0);
    Caps->MaxVertexShaderConst = 256;
    Caps->VS20Caps.NumTemps = D3DVS20_MIN_NUMTEMPS;
    Caps->VS20Caps.StaticFlowControlDepth = D3DVS20_MIN_STATICFLOWCONTROLDEPTH;
    Caps->PixelShaderVersion = D3DPS_VERSION(2, 0);
    Caps->PS20Caps.NumTemps = D3DPS20_MIN_NUMTEMPS;
    Caps->PS20Caps.NumInstructionSlots = D3DPS20_MIN_NUMINSTRUCTIONSLOTS;
    Caps->PS20Caps.StaticFlowControlDepth = D3DPS20_MAX_STATICFLOWCONTROLDEPTH;
    Caps->PixelShader1xMaxValue = 8.0f;
    Caps->MaxVertexW = 1e10f;
    Caps->MaxUserClipPlanes = SgMaxClipPlanes;
    Caps->GuardBandLeft = -8192.0f;
    Caps->GuardBandTop = -8192.0f;
    Caps->GuardBandRight = 8192.0f;
    Caps->GuardBandBottom = 8192.0f;
    Caps->StencilCaps = 0x1FF;
    Caps->FVFCaps = 8;
    Caps->TextureOpCaps = 0x03FFFFFF;
    Caps->MaxTextureBlendStages = SgMaxTextureStages;
    Caps->MaxSimultaneousTextures = SgMaxTextureStages;
    Caps->MaxPointSize = 1.0f;
    Caps->MaxPrimitiveCount = 0x000FFFFF;
    Caps->MaxVertexIndex = 0x00FFFFFF;
    Caps->MaxStreams = SgMaxStreams;
    Caps->MaxStreamStride = 255;
    Caps->DevCaps2 = D3DDEVCAPS2_STREAMOFFSET | D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES;
    Caps->NumSimultaneousRTs = 1;
    Caps->StretchRectFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MAGFPOINT |
                                  D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MAGFLINEAR;
    Caps->NumberOfAdaptersInGroup = 1;
}

HRESULT APIENTRY
SgGetCaps(
    _In_ HANDLE Adapter,
    _In_ const D3DDDIARG_GETCAPS* Args)
{
    UNREFERENCED_PARAMETER(Adapter);

    if (Args == nullptr || Args->pData == nullptr)
        return E_INVALIDARG;

    switch (Args->Type)
    {
    case D3DDDICAPS_GETD3D9CAPS:
        if (Args->DataSize < sizeof(D3DCAPS9))
            return E_INVALIDARG;
        SgFillCaps(static_cast<D3DCAPS9*>(Args->pData));
        return S_OK;

    case D3DDDICAPS_GETFORMATCOUNT:
        if (Args->DataSize < sizeof(UINT))
            return E_INVALIDARG;
        *static_cast<UINT*>(Args->pData) = ARRAYSIZE(SgFormats);
        return S_OK;

    case D3DDDICAPS_GETFORMATDATA:
        if (Args->DataSize < sizeof(SgFormats))
            return E_INVALIDARG;
        CopyMemory(Args->pData, SgFormats, sizeof(SgFormats));
        return S_OK;

    case D3DDDICAPS_GETD3DQUERYCOUNT:
        if (Args->DataSize < sizeof(UINT))
            return E_INVALIDARG;
        *static_cast<UINT*>(Args->pData) = ARRAYSIZE(SgQueries);
        return S_OK;

    case D3DDDICAPS_GETD3DQUERYDATA:
        if (Args->DataSize < sizeof(SgQueries))
            return E_INVALIDARG;
        CopyMemory(Args->pData, SgQueries, sizeof(SgQueries));
        return S_OK;

    case D3DDDICAPS_GETMULTISAMPLEQUALITYLEVELS:
    {
        DDIMULTISAMPLEQUALITYLEVELSDATA* Quality = static_cast<DDIMULTISAMPLEQUALITYLEVELSDATA*>(Args->pData);

        if (Args->DataSize < sizeof(*Quality))
            return E_INVALIDARG;
        Quality->QualityLevels = Quality->MsType == D3DDDIMULTISAMPLE_NONE ? 1 : 0;
        return S_OK;
    }

    case D3DDDICAPS_DDRAW:
    case D3DDDICAPS_DDRAW_MODE_SPECIFIC:
    case D3DDDICAPS_GETD3D3CAPS:
    case D3DDDICAPS_GETD3D5CAPS:
    case D3DDDICAPS_GETD3D6CAPS:
    case D3DDDICAPS_GETD3D7CAPS:
    case D3DDDICAPS_GETD3D8CAPS:
    case D3DDDICAPS_GETGAMMARAMPCAPS:
        ZeroMemory(Args->pData, Args->DataSize);
        return S_OK;

    default:
        return E_NOTIMPL;
    }
}

static
HRESULT APIENTRY
SgCreateDevice(
    _In_ HANDLE Adapter,
    _Inout_ D3DDDIARG_CREATEDEVICE* Args)
{
    D3DDDICB_CREATECONTEXT Context = {};
    SgDevice* Device;
    HRESULT hr;

    UNREFERENCED_PARAMETER(Adapter);
    if (Args == nullptr || Args->pCallbacks == nullptr || Args->pDeviceFuncs == nullptr)
        return E_INVALIDARG;
    if (Args->pCallbacks->pfnCreateContextCb == nullptr || Args->pCallbacks->pfnAllocateCb == nullptr ||
        Args->pCallbacks->pfnLockCb == nullptr || Args->pCallbacks->pfnPresentCb == nullptr)
    {
        return E_INVALIDARG;
    }

    Device = new (std::nothrow) SgDevice{};
    if (Device == nullptr)
        return E_OUTOFMEMORY;
    hr = Device->Machine.Initialize(256, 16, 16);
    if (SUCCEEDED(hr))
        hr = Device->PixelMachine.Initialize(32, 16, 16);
    if (FAILED(hr))
    {
        delete Device;
        return hr;
    }
    Device->Runtime = Args->hDevice;
    Device->WNear = 1.0f;
    Device->WFar = 1.0f;
    Device->Callbacks = *Args->pCallbacks;
    for (UINT Stage = 0; Stage < SgMaxTextureStages; Stage++)
    {
        DWORD* State = Device->StageStates[Stage];

        State[D3DDDITSS_COLOROP] = Stage == 0 ? D3DTOP_MODULATE : D3DTOP_DISABLE;
        State[D3DDDITSS_COLORARG1] = D3DTA_TEXTURE;
        State[D3DDDITSS_COLORARG2] = D3DTA_CURRENT;
        State[D3DDDITSS_ALPHAOP] = Stage == 0 ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
        State[D3DDDITSS_ALPHAARG1] = D3DTA_TEXTURE;
        State[D3DDDITSS_ALPHAARG2] = D3DTA_CURRENT;
        State[D3DDDITSS_COLORARG0] = D3DTA_CURRENT;
        State[D3DDDITSS_ALPHAARG0] = D3DTA_CURRENT;
        State[D3DDDITSS_RESULTARG] = D3DTA_CURRENT;
        State[D3DDDITSS_TEXCOORDINDEX] = Stage;
        State[D3DDDITSS_ADDRESSU] = D3DTADDRESS_WRAP;
        State[D3DDDITSS_ADDRESSV] = D3DTADDRESS_WRAP;
        State[D3DDDITSS_ADDRESSW] = D3DTADDRESS_WRAP;
        State[D3DDDITSS_MAGFILTER] = D3DTEXF_POINT;
        State[D3DDDITSS_MINFILTER] = D3DTEXF_POINT;
        State[D3DDDITSS_MIPFILTER] = D3DTEXF_NONE;
        State[D3DDDITSS_MAXANISOTROPY] = 1;
    }
    InitializeCriticalSection(&Device->Lock);

    hr = Device->Callbacks.pfnCreateContextCb(Device->Runtime, &Context);
    if (FAILED(hr) || Context.hContext == NULL)
    {
        DeleteCriticalSection(&Device->Lock);
        delete Device;
        return FAILED(hr) ? hr : E_FAIL;
    }
    Device->Context = Context.hContext;

    hr = SgFillDeviceFunctions(Args->pDeviceFuncs);
    if (FAILED(hr))
    {
        D3DDDICB_DESTROYCONTEXT Destroy = {};

        Destroy.hContext = Device->Context;
        if (Device->Callbacks.pfnDestroyContextCb != nullptr)
            Device->Callbacks.pfnDestroyContextCb(Device->Runtime, &Destroy);
        DeleteCriticalSection(&Device->Lock);
        delete Device;
        return hr;
    }
    Args->hDevice = Device;
    return S_OK;
}

static
HRESULT APIENTRY
SgCloseAdapter(
    _In_ HANDLE Adapter)
{
    UNREFERENCED_PARAMETER(Adapter);
    return S_OK;
}

static UINT SgAdapterToken;

extern "C"
HRESULT APIENTRY
OpenAdapter(
    _Inout_ D3DDDIARG_OPENADAPTER* Args)
{
    if (Args == nullptr || Args->pAdapterFuncs == nullptr)
        return E_INVALIDARG;
    if (Args->Interface != 9 || Args->Version < D3D_UMD_INTERFACE_VERSION_VISTA)
        return E_INVALIDARG;

    Args->pAdapterFuncs->pfnGetCaps = SgGetCaps;
    Args->pAdapterFuncs->pfnCreateDevice = SgCreateDevice;
    Args->pAdapterFuncs->pfnCloseAdapter = SgCloseAdapter;
    Args->hAdapter = &SgAdapterToken;
    Args->DriverVersion = D3D_UMD_INTERFACE_VERSION;
    return S_OK;
}
