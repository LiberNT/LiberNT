/*
 * PROJECT:     LiberNT Direct3D 9
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     IDirect3D9 / IDirect3D9Ex adapter enumeration, capabilities, and device creation
 * COPYRIGHT:   Copyright 2026 Earzu Chan <contact@earzuchan.me>
 */

#include "d3d9_private.h"

D3D9Instance::D3D9Instance(BOOL is_ex)
    : m_ref(1), m_is_ex(is_ex), m_factory(NULL)
{
}

D3D9Instance::~D3D9Instance()
{
    for (size_t i = 0; i < m_mode_caches.count; ++i)
        delete m_mode_caches[i];
    for (size_t i = 0; i < m_adapters.count; ++i)
        SafeRelease(m_adapters[i]);
    SafeRelease(m_factory);
}

HRESULT D3D9Instance::Initialize()
{
    HRESULT hr = CreateDXGIFactory1(IID_IDXGIFactory1, (void **)&m_factory);
    if (FAILED(hr) || !m_factory)
        return D3DERR_NOTAVAILABLE;

    for (UINT i = 0; ; ++i)
    {
        IDXGIAdapter1 *adapter = NULL;
        if (m_factory->EnumAdapters1(i, &adapter) == DXGI_ERROR_NOT_FOUND)
            break;
        if (adapter)
            m_adapters.Push(adapter);
    }

    if (m_adapters.count == 0)
        return D3DERR_NOTAVAILABLE;
    return D3D_OK;
}

void D3D9Instance::PopulateModesForAdapter(UINT adapter_idx, D3DFORMAT fmt, SimpleVec<D3DDISPLAYMODEEX> &out)
{
    out.Clear();
    if (adapter_idx >= m_adapters.count)
        return;
    DXGI_FORMAT dxgi_fmt = D3D9FormatToDXGI(fmt);
    if (dxgi_fmt == DXGI_FORMAT_UNKNOWN)
        return;

    IDXGIOutput *output = NULL;
    if (SUCCEEDED(m_adapters[adapter_idx]->EnumOutputs(0, &output)) && output)
    {
        UINT num = 0;
        if (SUCCEEDED(output->GetDisplayModeList(dxgi_fmt, 0, &num, NULL)) && num > 0)
        {
            SimpleVec<DXGI_MODE_DESC> list;
            if (list.Resize(num) && SUCCEEDED(output->GetDisplayModeList(dxgi_fmt, 0, &num, list.data)))
            {
                for (UINT i = 0; i < num; ++i)
                {
                    D3DDISPLAYMODEEX m = {};
                    m.Size = sizeof(m);
                    m.Width = list[i].Width;
                    m.Height = list[i].Height;
                    m.RefreshRate = list[i].RefreshRate.Denominator ? (list[i].RefreshRate.Numerator / list[i].RefreshRate.Denominator) : 60;
                    if (m.RefreshRate == 0) m.RefreshRate = 60;
                    m.Format = fmt;
                    m.ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE;
                    bool dup = false;
                    for (size_t j = 0; j < out.count; ++j)
                    {
                        if (out[j].Width == m.Width && out[j].Height == m.Height && out[j].RefreshRate == m.RefreshRate)
                        {
                            dup = true;
                            break;
                        }
                    }
                    if (!dup)
                        out.Push(m);
                }
            }
        }
        output->Release();
    }

    if (out.count == 0 && (fmt == D3DFMT_X8R8G8B8 || fmt == D3DFMT_A8R8G8B8 || fmt == D3DFMT_R5G6B5))
    {
        DEVMODEW dm = {};
        dm.dmSize = sizeof(dm);
        if (EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &dm) && dm.dmPelsWidth > 0 && dm.dmPelsHeight > 0)
        {
            D3DDISPLAYMODEEX m = {};
            m.Size = sizeof(m);
            m.Width = dm.dmPelsWidth;
            m.Height = dm.dmPelsHeight;
            m.RefreshRate = dm.dmDisplayFrequency ? dm.dmDisplayFrequency : 60;
            m.Format = fmt;
            m.ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE;
            out.Push(m);
        }
        else
        {
            D3DDISPLAYMODEEX m = {};
            m.Size = sizeof(m);
            m.Width = 1024;
            m.Height = 768;
            m.RefreshRate = 60;
            m.Format = fmt;
            m.ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE;
            out.Push(m);
        }
    }
}

HRESULT STDMETHODCALLTYPE D3D9Instance::QueryInterface(REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualGUID(riid, IID_IUnknown) || IsEqualGUID(riid, IID_IDirect3D9))
    {
        *ppv = (IDirect3D9 *)this;
        AddRef();
        return S_OK;
    }
    if (m_is_ex && IsEqualGUID(riid, IID_IDirect3D9Ex))
    {
        *ppv = (IDirect3D9Ex *)this;
        AddRef();
        return S_OK;
    }
    *ppv = NULL;
    return E_NOINTERFACE;
}

ULONG STDMETHODCALLTYPE D3D9Instance::AddRef()
{
    return InterlockedIncrement(&m_ref);
}

ULONG STDMETHODCALLTYPE D3D9Instance::Release()
{
    ULONG r = InterlockedDecrement(&m_ref);
    if (r == 0) delete this;
    return r;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::RegisterSoftwareDevice(void *pInitializeFunction)
{
    (void)pInitializeFunction;
    return D3D_OK;
}

UINT STDMETHODCALLTYPE D3D9Instance::GetAdapterCount()
{
    return (UINT)m_adapters.count;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::GetAdapterIdentifier(UINT Adapter, DWORD Flags, D3DADAPTER_IDENTIFIER9 *pIdentifier)
{
    (void)Flags;
    if (!pIdentifier || Adapter >= m_adapters.count)
        return D3DERR_INVALIDCALL;

    DXGI_ADAPTER_DESC1 desc = {};
    HRESULT hr = m_adapters[Adapter]->GetDesc1(&desc);
    if (FAILED(hr))
        return D3DERR_INVALIDCALL;

    memset(pIdentifier, 0, sizeof(*pIdentifier));
    lstrcpynA(pIdentifier->Driver, "d3d9.dll", sizeof(pIdentifier->Driver));
    WideCharToMultiByte(CP_ACP, 0, desc.Description, -1, pIdentifier->Description, sizeof(pIdentifier->Description), NULL, NULL);
    _snprintf(pIdentifier->DeviceName, sizeof(pIdentifier->DeviceName) - 1, "\\\\.\\DISPLAY%u", Adapter + 1);
    pIdentifier->DriverVersion.HighPart = (10 << 16) | 0;
    pIdentifier->DriverVersion.LowPart = (26100 << 16) | 1;
    pIdentifier->VendorId = desc.VendorId;
    pIdentifier->DeviceId = desc.DeviceId;
    pIdentifier->SubSysId = desc.SubSysId;
    pIdentifier->Revision = desc.Revision;
    pIdentifier->DeviceIdentifier.Data1 = desc.VendorId;
    pIdentifier->DeviceIdentifier.Data2 = (WORD)desc.DeviceId;
    pIdentifier->DeviceIdentifier.Data3 = (WORD)desc.Revision;
    memcpy(pIdentifier->DeviceIdentifier.Data4, &desc.AdapterLuid, sizeof(desc.AdapterLuid));
    pIdentifier->WHQLLevel = 0;
    return D3D_OK;
}

UINT STDMETHODCALLTYPE D3D9Instance::GetAdapterModeCount(UINT Adapter, D3DFORMAT Format)
{
    if (Adapter >= m_adapters.count)
        return 0;
    if (Format != D3DFMT_X8R8G8B8 && Format != D3DFMT_R5G6B5 && Format != D3DFMT_A2R10G10B10 && Format != D3DFMT_X1R5G5B5)
        return 0;
    SimpleVec<D3DDISPLAYMODEEX> modes;
    PopulateModesForAdapter(Adapter, Format, modes);
    return (UINT)modes.count;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::EnumAdapterModes(UINT Adapter, D3DFORMAT Format, UINT Mode, D3DDISPLAYMODE *pMode)
{
    if (!pMode || Adapter >= m_adapters.count)
        return D3DERR_INVALIDCALL;
    SimpleVec<D3DDISPLAYMODEEX> modes;
    PopulateModesForAdapter(Adapter, Format, modes);
    if (Mode >= modes.count)
        return D3DERR_INVALIDCALL;
    pMode->Width = modes[Mode].Width;
    pMode->Height = modes[Mode].Height;
    pMode->RefreshRate = modes[Mode].RefreshRate;
    pMode->Format = modes[Mode].Format;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::GetAdapterDisplayMode(UINT Adapter, D3DDISPLAYMODE *pMode)
{
    if (!pMode || Adapter >= m_adapters.count)
        return D3DERR_INVALIDCALL;
    DEVMODEW dm = {};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &dm) && dm.dmPelsWidth > 0 && dm.dmPelsHeight > 0)
    {
        pMode->Width = dm.dmPelsWidth;
        pMode->Height = dm.dmPelsHeight;
        pMode->RefreshRate = dm.dmDisplayFrequency ? dm.dmDisplayFrequency : 60;
        pMode->Format = (dm.dmBitsPerPel == 16) ? D3DFMT_R5G6B5 : D3DFMT_X8R8G8B8;
        return D3D_OK;
    }
    pMode->Width = 1024;
    pMode->Height = 768;
    pMode->RefreshRate = 60;
    pMode->Format = D3DFMT_X8R8G8B8;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::CheckDeviceType(UINT Adapter, D3DDEVTYPE DevType, D3DFORMAT AdapterFormat, D3DFORMAT BackBufferFormat, BOOL bWindowed)
{
    (void)bWindowed;
    if (Adapter >= m_adapters.count)
        return D3DERR_INVALIDCALL;
    if (DevType != D3DDEVTYPE_HAL && DevType != D3DDEVTYPE_REF && DevType != D3DDEVTYPE_NULLREF)
        return D3DERR_NOTAVAILABLE;
    if (AdapterFormat != D3DFMT_X8R8G8B8 && AdapterFormat != D3DFMT_R5G6B5 && AdapterFormat != D3DFMT_A2R10G10B10)
        return D3DERR_NOTAVAILABLE;
    if (BackBufferFormat != D3DFMT_A8R8G8B8 && BackBufferFormat != D3DFMT_X8R8G8B8 &&
        BackBufferFormat != D3DFMT_A8B8G8R8 && BackBufferFormat != D3DFMT_X8B8G8R8 &&
        BackBufferFormat != D3DFMT_R5G6B5 && BackBufferFormat != D3DFMT_A2R10G10B10)
        return D3DERR_NOTAVAILABLE;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::CheckDeviceFormat(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, DWORD Usage, D3DRESOURCETYPE RType, D3DFORMAT CheckFormat)
{
    (void)AdapterFormat;
    (void)RType;
    if (Adapter >= m_adapters.count)
        return D3DERR_INVALIDCALL;
    if (DeviceType != D3DDEVTYPE_HAL && DeviceType != D3DDEVTYPE_REF && DeviceType != D3DDEVTYPE_NULLREF)
        return D3DERR_NOTAVAILABLE;
    if (CheckFormat == D3DFMT_NULL)
        return (Usage & D3DUSAGE_RENDERTARGET) ? D3D_OK : D3DERR_NOTAVAILABLE;
    if (CheckFormat == D3DFMT_INTZ)
        return (Usage & D3DUSAGE_DEPTHSTENCIL) ? D3D_OK : D3DERR_NOTAVAILABLE;
    if (D3D9FormatToDXGI(CheckFormat, D3D9FormatIsDepthStencil(CheckFormat)) == DXGI_FORMAT_UNKNOWN)
        return D3DERR_NOTAVAILABLE;
    if (Usage & D3DUSAGE_DEPTHSTENCIL)
        return D3D9FormatIsDepthStencil(CheckFormat) ? D3D_OK : D3DERR_NOTAVAILABLE;
    if (Usage & D3DUSAGE_RENDERTARGET)
    {
        if (D3D9FormatIsBlockCompressed(CheckFormat) || D3D9FormatIsDepthStencil(CheckFormat) || D3D9FormatNeedsCPUConvert(CheckFormat))
            return D3DERR_NOTAVAILABLE;
    }
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::CheckDeviceMultiSampleType(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SurfaceFormat, BOOL Windowed, D3DMULTISAMPLE_TYPE MultiSampleType, DWORD *pQualityLevels)
{
    (void)Windowed;
    if (Adapter >= m_adapters.count)
        return D3DERR_INVALIDCALL;
    if (DeviceType != D3DDEVTYPE_HAL && DeviceType != D3DDEVTYPE_REF && DeviceType != D3DDEVTYPE_NULLREF)
        return D3DERR_NOTAVAILABLE;
    if (D3D9FormatToDXGI(SurfaceFormat, D3D9FormatIsDepthStencil(SurfaceFormat)) == DXGI_FORMAT_UNKNOWN)
        return D3DERR_NOTAVAILABLE;
    if (MultiSampleType == D3DMULTISAMPLE_NONE || MultiSampleType == D3DMULTISAMPLE_NONMASKABLE)
    {
        if (pQualityLevels) *pQualityLevels = 1;
        return D3D_OK;
    }
    if (MultiSampleType == D3DMULTISAMPLE_2_SAMPLES || MultiSampleType == D3DMULTISAMPLE_4_SAMPLES)
    {
        if (pQualityLevels) *pQualityLevels = 1;
        return D3D_OK;
    }
    return D3DERR_NOTAVAILABLE;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::CheckDepthStencilMatch(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT AdapterFormat, D3DFORMAT RenderTargetFormat, D3DFORMAT DepthStencilFormat)
{
    (void)AdapterFormat;
    if (Adapter >= m_adapters.count)
        return D3DERR_INVALIDCALL;
    if (DeviceType != D3DDEVTYPE_HAL && DeviceType != D3DDEVTYPE_REF && DeviceType != D3DDEVTYPE_NULLREF)
        return D3DERR_NOTAVAILABLE;
    if (!D3D9FormatIsDepthStencil(DepthStencilFormat))
        return D3DERR_NOTAVAILABLE;
    if (RenderTargetFormat != D3DFMT_NULL && D3D9FormatToDXGI(RenderTargetFormat) == DXGI_FORMAT_UNKNOWN)
        return D3DERR_NOTAVAILABLE;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::CheckDeviceFormatConversion(UINT Adapter, D3DDEVTYPE DeviceType, D3DFORMAT SourceFormat, D3DFORMAT TargetFormat)
{
    if (Adapter >= m_adapters.count)
        return D3DERR_INVALIDCALL;
    if (DeviceType != D3DDEVTYPE_HAL && DeviceType != D3DDEVTYPE_REF && DeviceType != D3DDEVTYPE_NULLREF)
        return D3DERR_NOTAVAILABLE;
    if (D3D9FormatToDXGI(SourceFormat) == DXGI_FORMAT_UNKNOWN || D3D9FormatToDXGI(TargetFormat) == DXGI_FORMAT_UNKNOWN)
        return D3DERR_NOTAVAILABLE;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::GetDeviceCaps(UINT Adapter, D3DDEVTYPE DeviceType, D3DCAPS9 *pCaps)
{
    if (!pCaps || Adapter >= m_adapters.count)
        return D3DERR_INVALIDCALL;
    if (DeviceType != D3DDEVTYPE_HAL && DeviceType != D3DDEVTYPE_REF && DeviceType != D3DDEVTYPE_NULLREF)
        return D3DERR_INVALIDCALL;

    memset(pCaps, 0, sizeof(*pCaps));
    pCaps->DeviceType = DeviceType;
    pCaps->AdapterOrdinal = Adapter;
    pCaps->Caps = D3DCAPS_READ_SCANLINE;
    pCaps->Caps2 = D3DCAPS2_CANAUTOGENMIPMAP | D3DCAPS2_DYNAMICTEXTURES | D3DCAPS2_FULLSCREENGAMMA;
    pCaps->Caps3 = D3DCAPS3_ALPHA_FULLSCREEN_FLIP_OR_DISCARD | D3DCAPS3_COPY_TO_VIDMEM | D3DCAPS3_COPY_TO_SYSTEMMEM | D3DCAPS3_LINEAR_TO_SRGB_PRESENTATION;
    pCaps->PresentationIntervals = D3DPRESENT_INTERVAL_DEFAULT | D3DPRESENT_INTERVAL_ONE | D3DPRESENT_INTERVAL_IMMEDIATE;
    pCaps->CursorCaps = D3DCURSORCAPS_COLOR;
    pCaps->DevCaps = D3DDEVCAPS_CANBLTSYSTONONLOCAL | D3DDEVCAPS_CANRENDERAFTERFLIP | D3DDEVCAPS_DRAWPRIMTLVERTEX |
                     D3DDEVCAPS_EXECUTESYSTEMMEMORY | D3DDEVCAPS_EXECUTEVIDEOMEMORY | D3DDEVCAPS_HWRASTERIZATION |
                     D3DDEVCAPS_HWTRANSFORMANDLIGHT | D3DDEVCAPS_PUREDEVICE | D3DDEVCAPS_TEXTURENONLOCALVIDMEM |
                     D3DDEVCAPS_TEXTURESYSTEMMEMORY | D3DDEVCAPS_TEXTUREVIDEOMEMORY | D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
                     D3DDEVCAPS_TLVERTEXVIDEOMEMORY;
    pCaps->PrimitiveMiscCaps = D3DPMISCCAPS_MASKZ | D3DPMISCCAPS_CULLNONE | D3DPMISCCAPS_CULLCW | D3DPMISCCAPS_CULLCCW |
                               D3DPMISCCAPS_COLORWRITEENABLE | D3DPMISCCAPS_CLIPPLANESCALEDPOINTS | D3DPMISCCAPS_CLIPTLVERTS |
                               D3DPMISCCAPS_TSSARGTEMP | D3DPMISCCAPS_BLENDOP | D3DPMISCCAPS_INDEPENDENTWRITEMASKS |
                               D3DPMISCCAPS_PERSTAGECONSTANT | D3DPMISCCAPS_MRTPOSTPIXELSHADERBLENDING |
                               D3DPMISCCAPS_SEPARATEALPHABLEND | D3DPMISCCAPS_MRTINDEPENDENTBITDEPTHS;
    pCaps->RasterCaps = D3DPRASTERCAPS_DITHER | D3DPRASTERCAPS_ZTEST | D3DPRASTERCAPS_FOGVERTEX | D3DPRASTERCAPS_FOGTABLE |
                        D3DPRASTERCAPS_MIPMAPLODBIAS | D3DPRASTERCAPS_ANISOTROPY | D3DPRASTERCAPS_WFOG | D3DPRASTERCAPS_ZFOG |
                        D3DPRASTERCAPS_COLORPERSPECTIVE | D3DPRASTERCAPS_SCISSORTEST | D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS |
                        D3DPRASTERCAPS_DEPTHBIAS;
    pCaps->ZCmpCaps = D3DPCMPCAPS_NEVER | D3DPCMPCAPS_LESS | D3DPCMPCAPS_EQUAL | D3DPCMPCAPS_LESSEQUAL |
                      D3DPCMPCAPS_GREATER | D3DPCMPCAPS_NOTEQUAL | D3DPCMPCAPS_GREATEREQUAL | D3DPCMPCAPS_ALWAYS;
    pCaps->SrcBlendCaps = D3DPBLENDCAPS_ZERO | D3DPBLENDCAPS_ONE | D3DPBLENDCAPS_SRCCOLOR | D3DPBLENDCAPS_INVSRCCOLOR |
                          D3DPBLENDCAPS_SRCALPHA | D3DPBLENDCAPS_INVSRCALPHA | D3DPBLENDCAPS_DESTALPHA | D3DPBLENDCAPS_INVDESTALPHA |
                          D3DPBLENDCAPS_DESTCOLOR | D3DPBLENDCAPS_INVDESTCOLOR | D3DPBLENDCAPS_SRCALPHASAT |
                          D3DPBLENDCAPS_BOTHSRCALPHA | D3DPBLENDCAPS_BOTHINVSRCALPHA | D3DPBLENDCAPS_BLENDFACTOR;
    pCaps->DestBlendCaps = pCaps->SrcBlendCaps;
    pCaps->AlphaCmpCaps = pCaps->ZCmpCaps;
    pCaps->ShadeCaps = D3DPSHADECAPS_COLORGOURAUDRGB | D3DPSHADECAPS_SPECULARGOURAUDRGB | D3DPSHADECAPS_ALPHAGOURAUDBLEND | D3DPSHADECAPS_FOGGOURAUD;
    pCaps->TextureCaps = D3DPTEXTURECAPS_PERSPECTIVE | D3DPTEXTURECAPS_ALPHA | D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE |
                         D3DPTEXTURECAPS_ALPHAPALETTE | D3DPTEXTURECAPS_PROJECTED | D3DPTEXTURECAPS_CUBEMAP |
                         D3DPTEXTURECAPS_VOLUMEMAP | D3DPTEXTURECAPS_MIPMAP | D3DPTEXTURECAPS_MIPVOLUMEMAP |
                         D3DPTEXTURECAPS_MIPCUBEMAP;
    pCaps->TextureFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR | D3DPTFILTERCAPS_MINFANISOTROPIC |
                               D3DPTFILTERCAPS_MIPFPOINT | D3DPTFILTERCAPS_MIPFLINEAR | D3DPTFILTERCAPS_MAGFPOINT |
                               D3DPTFILTERCAPS_MAGFLINEAR | D3DPTFILTERCAPS_MAGFANISOTROPIC;
    pCaps->CubeTextureFilterCaps = pCaps->TextureFilterCaps;
    pCaps->VolumeTextureFilterCaps = pCaps->TextureFilterCaps;
    pCaps->TextureAddressCaps = D3DPTADDRESSCAPS_WRAP | D3DPTADDRESSCAPS_MIRROR | D3DPTADDRESSCAPS_CLAMP |
                                D3DPTADDRESSCAPS_BORDER | D3DPTADDRESSCAPS_INDEPENDENTUV | D3DPTADDRESSCAPS_MIRRORONCE;
    pCaps->VolumeTextureAddressCaps = pCaps->TextureAddressCaps;
    pCaps->LineCaps = D3DLINECAPS_TEXTURE | D3DLINECAPS_ZTEST | D3DLINECAPS_BLEND | D3DLINECAPS_ALPHACMP | D3DLINECAPS_FOG;
    pCaps->MaxTextureWidth = 8192;
    pCaps->MaxTextureHeight = 8192;
    pCaps->MaxVolumeExtent = 2048;
    pCaps->MaxTextureRepeat = 8192;
    pCaps->MaxTextureAspectRatio = 8192;
    pCaps->MaxAnisotropy = 16;
    pCaps->MaxVertexW = 1e10f;
    pCaps->GuardBandLeft = -32768.0f;
    pCaps->GuardBandTop = -32768.0f;
    pCaps->GuardBandRight = 32768.0f;
    pCaps->GuardBandBottom = 32768.0f;
    pCaps->ExtentsAdjust = 0.0f;
    pCaps->StencilCaps = D3DSTENCILCAPS_KEEP | D3DSTENCILCAPS_ZERO | D3DSTENCILCAPS_REPLACE | D3DSTENCILCAPS_INCRSAT |
                         D3DSTENCILCAPS_DECRSAT | D3DSTENCILCAPS_INVERT | D3DSTENCILCAPS_INCR | D3DSTENCILCAPS_DECR |
                         D3DSTENCILCAPS_TWOSIDED;
    pCaps->FVFCaps = 8 | D3DFVFCAPS_PSIZE;
    pCaps->TextureOpCaps = D3DTEXOPCAPS_DISABLE | D3DTEXOPCAPS_SELECTARG1 | D3DTEXOPCAPS_SELECTARG2 |
                           D3DTEXOPCAPS_MODULATE | D3DTEXOPCAPS_MODULATE2X | D3DTEXOPCAPS_MODULATE4X |
                           D3DTEXOPCAPS_ADD | D3DTEXOPCAPS_ADDSIGNED | D3DTEXOPCAPS_ADDSIGNED2X |
                           D3DTEXOPCAPS_SUBTRACT | D3DTEXOPCAPS_ADDSMOOTH | D3DTEXOPCAPS_BLENDDIFFUSEALPHA |
                           D3DTEXOPCAPS_BLENDTEXTUREALPHA | D3DTEXOPCAPS_BLENDFACTORALPHA |
                           D3DTEXOPCAPS_BLENDCURRENTALPHA | D3DTEXOPCAPS_DOTPRODUCT3 | D3DTEXOPCAPS_MULTIPLYADD |
                           D3DTEXOPCAPS_LERP;
    pCaps->MaxTextureBlendStages = D3D9_MAX_TSS;
    pCaps->MaxSimultaneousTextures = D3D9_MAX_TSS;
    pCaps->VertexProcessingCaps = D3DVTXPCAPS_TEXGEN | D3DVTXPCAPS_MATERIALSOURCE7 | D3DVTXPCAPS_DIRECTIONALLIGHTS |
                                  D3DVTXPCAPS_POSITIONALLIGHTS | D3DVTXPCAPS_LOCALVIEWER;
    pCaps->MaxActiveLights = D3D9_MAX_LIGHTS;
    pCaps->MaxUserClipPlanes = D3D9_MAX_CLIP_PLANES;
    pCaps->MaxVertexBlendMatrices = 4;
    pCaps->MaxVertexBlendMatrixIndex = 0;
    pCaps->MaxPointSize = 64.0f;
    pCaps->MaxPrimitiveCount = 0x00555555;
    pCaps->MaxVertexIndex = 0x00FFFFFF;
    pCaps->MaxStreams = D3D9_MAX_STREAMS;
    pCaps->MaxStreamStride = 508;
    pCaps->VertexShaderVersion = D3DVS_VERSION(3, 0);
    pCaps->MaxVertexShaderConst = D3D9_MAX_VS_CONSTF;
    pCaps->PixelShaderVersion = D3DPS_VERSION(3, 0);
    pCaps->PixelShader1xMaxValue = 65504.0f;
    pCaps->DevCaps2 = D3DDEVCAPS2_STREAMOFFSET | D3DDEVCAPS2_CAN_STRETCHRECT_FROM_TEXTURES | D3DDEVCAPS2_VERTEXELEMENTSCANSHARESTREAMOFFSET;
    pCaps->MaxNpatchTessellationLevel = 0.0f;
    pCaps->MasterAdapterOrdinal = Adapter;
    pCaps->AdapterOrdinalInGroup = 0;
    pCaps->NumberOfAdaptersInGroup = 1;
    pCaps->DeclTypes = D3DDTCAPS_UBYTE4 | D3DDTCAPS_UBYTE4N | D3DDTCAPS_SHORT2N | D3DDTCAPS_SHORT4N |
                       D3DDTCAPS_USHORT2N | D3DDTCAPS_USHORT4N | D3DDTCAPS_FLOAT16_2 | D3DDTCAPS_FLOAT16_4;
    pCaps->NumSimultaneousRTs = D3D9_MAX_RT;
    pCaps->StretchRectFilterCaps = D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MINFLINEAR |
                                   D3DPTFILTERCAPS_MAGFPOINT | D3DPTFILTERCAPS_MAGFLINEAR;
    pCaps->VS20Caps.Caps = D3DVS20CAPS_PREDICATION;
    pCaps->VS20Caps.DynamicFlowControlDepth = 24;
    pCaps->VS20Caps.NumTemps = 32;
    pCaps->VS20Caps.StaticFlowControlDepth = 4;
    pCaps->PS20Caps.Caps = D3DPS20CAPS_ARBITRARYSWIZZLE | D3DPS20CAPS_GRADIENTINSTRUCTIONS |
                           D3DPS20CAPS_PREDICATION | D3DPS20CAPS_NODEPENDENTREADLIMIT | D3DPS20CAPS_NOTEXINSTRUCTIONLIMIT;
    pCaps->PS20Caps.DynamicFlowControlDepth = 24;
    pCaps->PS20Caps.NumTemps = 32;
    pCaps->PS20Caps.StaticFlowControlDepth = 4;
    pCaps->PS20Caps.NumInstructionSlots = 512;
    pCaps->VertexTextureFilterCaps = pCaps->TextureFilterCaps;
    pCaps->MaxVShaderInstructionsExecuted = 65535;
    pCaps->MaxPShaderInstructionsExecuted = 65535;
    pCaps->MaxVertexShader30InstructionSlots = 512;
    pCaps->MaxPixelShader30InstructionSlots = 512;
    return D3D_OK;
}

HMONITOR STDMETHODCALLTYPE D3D9Instance::GetAdapterMonitor(UINT Adapter)
{
    if (Adapter >= m_adapters.count)
        return NULL;
    IDXGIOutput *output = NULL;
    if (SUCCEEDED(m_adapters[Adapter]->EnumOutputs(0, &output)) && output)
    {
        DXGI_OUTPUT_DESC desc = {};
        HMONITOR mon = SUCCEEDED(output->GetDesc(&desc)) ? desc.Monitor : NULL;
        output->Release();
        if (mon)
            return mon;
    }
    POINT pt = {0, 0};
    return MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
}

static bool ValidateCreateDeviceParams(D3DDEVTYPE DeviceType, DWORD BehaviorFlags, const D3DPRESENT_PARAMETERS *pp)
{
    if (DeviceType != D3DDEVTYPE_HAL && DeviceType != D3DDEVTYPE_REF && DeviceType != D3DDEVTYPE_NULLREF)
        return false;
    DWORD vp = BehaviorFlags & (D3DCREATE_HARDWARE_VERTEXPROCESSING |
                                D3DCREATE_SOFTWARE_VERTEXPROCESSING |
                                D3DCREATE_MIXED_VERTEXPROCESSING);
    /* Exactly one vertex processing mode bit must be set. */
    if (vp == 0 || (vp & (vp - 1)) != 0)
        return false;
    /* PUREDEVICE is only valid with HARDWARE_VERTEXPROCESSING. */
    if ((BehaviorFlags & D3DCREATE_PUREDEVICE) && !(BehaviorFlags & D3DCREATE_HARDWARE_VERTEXPROCESSING))
        return false;
    if (!pp)
        return false;
    return true;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::CreateDevice(UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow,
                                                     DWORD BehaviorFlags, D3DPRESENT_PARAMETERS *pPresentationParameters,
                                                     IDirect3DDevice9 **ppReturnedDeviceInterface)
{
    if (!ppReturnedDeviceInterface)
        return D3DERR_INVALIDCALL;
    *ppReturnedDeviceInterface = NULL;
    if (Adapter >= m_adapters.count || !ValidateCreateDeviceParams(DeviceType, BehaviorFlags, pPresentationParameters))
        return D3DERR_INVALIDCALL;

    D3D9Device *dev = new (std::nothrow) D3D9Device(this, Adapter, DeviceType, hFocusWindow, BehaviorFlags, FALSE);
    if (!dev)
        return E_OUTOFMEMORY;
    HRESULT hr = dev->Initialize(pPresentationParameters);
    if (FAILED(hr))
    {
        dev->Release();
        return hr;
    }
    *ppReturnedDeviceInterface = (IDirect3DDevice9 *)dev;
    return D3D_OK;
}

UINT STDMETHODCALLTYPE D3D9Instance::GetAdapterModeCountEx(UINT Adapter, const D3DDISPLAYMODEFILTER *pFilter)
{
    if (Adapter >= m_adapters.count || !pFilter || pFilter->Size != sizeof(D3DDISPLAYMODEFILTER))
        return 0;
    SimpleVec<D3DDISPLAYMODEEX> modes;
    PopulateModesForAdapter(Adapter, pFilter->Format, modes);
    return (UINT)modes.count;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::EnumAdapterModesEx(UINT Adapter, const D3DDISPLAYMODEFILTER *pFilter, UINT Mode, D3DDISPLAYMODEEX *pMode)
{
    if (Adapter >= m_adapters.count || !pFilter || pFilter->Size != sizeof(D3DDISPLAYMODEFILTER) ||
        !pMode || pMode->Size != sizeof(D3DDISPLAYMODEEX))
        return D3DERR_INVALIDCALL;
    SimpleVec<D3DDISPLAYMODEEX> modes;
    PopulateModesForAdapter(Adapter, pFilter->Format, modes);
    if (Mode >= modes.count)
        return D3DERR_INVALIDCALL;
    *pMode = modes[Mode];
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::GetAdapterDisplayModeEx(UINT Adapter, D3DDISPLAYMODEEX *pMode, D3DDISPLAYROTATION *pRotation)
{
    if (Adapter >= m_adapters.count || !pMode || pMode->Size != sizeof(D3DDISPLAYMODEEX))
        return D3DERR_INVALIDCALL;
    D3DDISPLAYMODE m = {};
    HRESULT hr = GetAdapterDisplayMode(Adapter, &m);
    if (FAILED(hr))
        return hr;
    pMode->Width = m.Width;
    pMode->Height = m.Height;
    pMode->RefreshRate = m.RefreshRate;
    pMode->Format = m.Format;
    pMode->ScanLineOrdering = D3DSCANLINEORDERING_PROGRESSIVE;
    if (pRotation)
        *pRotation = D3DDISPLAYROTATION_IDENTITY;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::CreateDeviceEx(UINT Adapter, D3DDEVTYPE DeviceType, HWND hFocusWindow,
                                                       DWORD BehaviorFlags, D3DPRESENT_PARAMETERS *pPresentationParameters,
                                                       D3DDISPLAYMODEEX *pFullscreenDisplayMode,
                                                       IDirect3DDevice9Ex **ppReturnedDeviceInterface)
{
    (void)pFullscreenDisplayMode;
    if (!ppReturnedDeviceInterface)
        return D3DERR_INVALIDCALL;
    *ppReturnedDeviceInterface = NULL;
    if (Adapter >= m_adapters.count || !ValidateCreateDeviceParams(DeviceType, BehaviorFlags, pPresentationParameters))
        return D3DERR_INVALIDCALL;

    D3D9Device *dev = new (std::nothrow) D3D9Device(this, Adapter, DeviceType, hFocusWindow, BehaviorFlags, TRUE);
    if (!dev)
        return E_OUTOFMEMORY;
    HRESULT hr = dev->Initialize(pPresentationParameters);
    if (FAILED(hr))
    {
        dev->Release();
        return hr;
    }
    *ppReturnedDeviceInterface = dev;
    return D3D_OK;
}

HRESULT STDMETHODCALLTYPE D3D9Instance::GetAdapterLUID(UINT Adapter, LUID *pLUID)
{
    if (!pLUID || Adapter >= m_adapters.count)
        return D3DERR_INVALIDCALL;
    DXGI_ADAPTER_DESC1 desc = {};
    HRESULT hr = m_adapters[Adapter]->GetDesc1(&desc);
    if (FAILED(hr))
        return D3DERR_INVALIDCALL;
    *pLUID = desc.AdapterLuid;
    return D3D_OK;
}
