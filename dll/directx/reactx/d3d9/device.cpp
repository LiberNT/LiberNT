/*
 * PROJECT:     ReactX Direct3D 9
 * LICENSE:     MIT (https://spdx.org/licenses/MIT)
 * PURPOSE:     The device object: creation, its swap chain and surfaces, state, clears and presents
 * COPYRIGHT:   Copyright 2026 Justin Miller <justinmiller100@gmail.com>
 */

#include <assert.h>
#include "device.hpp"
#include <d3d12.h>
#include <commctrl.h>

static const BYTE D9RetiredStates[] =
{
    1, 2, 3, 4, 5, 6, 10, 11, 12, 13, 17, 18, 21, 30, 31, 32, 33, 39, 41, 43, 44, 45, 46, 49, 51,
    64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 89,
    90, 91, 92, 93, 94, 95, 144, 153, 164, 196, 197,
};

static const struct
{
    D3DRENDERSTATETYPE State;
    DWORD Value;
} D9DefaultStates[] =
{
    { D3DRS_ZENABLE, D3DZB_FALSE }, { D3DRS_FILLMODE, D3DFILL_SOLID }, { D3DRS_SHADEMODE, D3DSHADE_GOURAUD },
    { D3DRS_ZWRITEENABLE, TRUE }, { D3DRS_ALPHATESTENABLE, FALSE }, { D3DRS_LASTPIXEL, TRUE },
    { D3DRS_SRCBLEND, D3DBLEND_ONE }, { D3DRS_DESTBLEND, D3DBLEND_ZERO }, { D3DRS_CULLMODE, D3DCULL_CCW },
    { D3DRS_ZFUNC, D3DCMP_LESSEQUAL }, { D3DRS_ALPHAREF, 0 }, { D3DRS_ALPHAFUNC, D3DCMP_ALWAYS },
    { D3DRS_DITHERENABLE, FALSE }, { D3DRS_ALPHABLENDENABLE, FALSE }, { D3DRS_FOGENABLE, FALSE },
    { D3DRS_SPECULARENABLE, FALSE }, { D3DRS_FOGCOLOR, 0 }, { D3DRS_FOGTABLEMODE, D3DFOG_NONE },
    { D3DRS_FOGSTART, 0 }, { D3DRS_FOGEND, 0x3F800000 }, { D3DRS_FOGDENSITY, 0x3F800000 },
    { static_cast<D3DRENDERSTATETYPE>(40), 0 },
    { D3DRS_RANGEFOGENABLE, FALSE }, { D3DRS_STENCILENABLE, FALSE }, { D3DRS_STENCILFAIL, D3DSTENCILOP_KEEP },
    { D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP }, { D3DRS_STENCILPASS, D3DSTENCILOP_KEEP },
    { D3DRS_STENCILFUNC, D3DCMP_ALWAYS }, { D3DRS_STENCILREF, 0 }, { D3DRS_STENCILMASK, 0xFFFFFFFF },
    { D3DRS_STENCILWRITEMASK, 0xFFFFFFFF }, { D3DRS_TEXTUREFACTOR, 0xFFFFFFFF }, { D3DRS_WRAP0, 0 },
    { D3DRS_WRAP1, 0 }, { D3DRS_WRAP2, 0 }, { D3DRS_WRAP3, 0 }, { D3DRS_WRAP4, 0 }, { D3DRS_WRAP5, 0 },
    { D3DRS_WRAP6, 0 }, { D3DRS_WRAP7, 0 }, { D3DRS_CLIPPING, TRUE }, { D3DRS_LIGHTING, TRUE },
    { D3DRS_AMBIENT, 0 }, { D3DRS_FOGVERTEXMODE, D3DFOG_NONE }, { D3DRS_COLORVERTEX, TRUE },
    { D3DRS_LOCALVIEWER, TRUE }, { D3DRS_NORMALIZENORMALS, FALSE }, { D3DRS_DIFFUSEMATERIALSOURCE, D3DMCS_COLOR1 },
    { D3DRS_SPECULARMATERIALSOURCE, D3DMCS_COLOR2 }, { D3DRS_AMBIENTMATERIALSOURCE, D3DMCS_MATERIAL },
    { D3DRS_EMISSIVEMATERIALSOURCE, D3DMCS_MATERIAL }, { D3DRS_VERTEXBLEND, D3DVBF_DISABLE },
    { D3DRS_CLIPPLANEENABLE, 0 }, { D3DRS_POINTSIZE, 0x3F800000 }, { D3DRS_POINTSIZE_MIN, 0x3F800000 },
    { D3DRS_POINTSPRITEENABLE, FALSE }, { D3DRS_POINTSCALEENABLE, FALSE }, { D3DRS_POINTSCALE_A, 0x3F800000 },
    { D3DRS_POINTSCALE_B, 0 }, { D3DRS_POINTSCALE_C, 0 }, { D3DRS_MULTISAMPLEANTIALIAS, TRUE },
    { D3DRS_MULTISAMPLEMASK, 0xFFFFFFFF }, { D3DRS_PATCHEDGESTYLE, D3DPATCHEDGE_DISCRETE },
    { D3DRS_POINTSIZE_MAX, 0 }, { D3DRS_INDEXEDVERTEXBLENDENABLE, FALSE }, { D3DRS_COLORWRITEENABLE, 0x0000000F },
    { D3DRS_TWEENFACTOR, 0 }, { D3DRS_BLENDOP, D3DBLENDOP_ADD }, { D3DRS_POSITIONDEGREE, D3DDEGREE_CUBIC },
    { D3DRS_NORMALDEGREE, D3DDEGREE_LINEAR }, { D3DRS_SCISSORTESTENABLE, FALSE }, { D3DRS_SLOPESCALEDEPTHBIAS, 0 },
    { D3DRS_ANTIALIASEDLINEENABLE, FALSE }, { D3DRS_MINTESSELLATIONLEVEL, 0x3F800000 },
    { D3DRS_MAXTESSELLATIONLEVEL, 0x3F800000 }, { D3DRS_ADAPTIVETESS_X, 0 }, { D3DRS_ADAPTIVETESS_Y, 0 },
    { D3DRS_ADAPTIVETESS_Z, 0x3F800000 }, { D3DRS_ADAPTIVETESS_W, 0 }, { D3DRS_ENABLEADAPTIVETESSELLATION, FALSE },
    { D3DRS_TWOSIDEDSTENCILMODE, FALSE }, { D3DRS_CCW_STENCILFAIL, D3DSTENCILOP_KEEP },
    { D3DRS_CCW_STENCILZFAIL, D3DSTENCILOP_KEEP }, { D3DRS_CCW_STENCILPASS, D3DSTENCILOP_KEEP },
    { D3DRS_CCW_STENCILFUNC, D3DCMP_ALWAYS }, { D3DRS_COLORWRITEENABLE1, 0x0000000F },
    { D3DRS_COLORWRITEENABLE2, 0x0000000F }, { D3DRS_COLORWRITEENABLE3, 0x0000000F }, { D3DRS_BLENDFACTOR, 0xFFFFFFFF },
    { D3DRS_SRGBWRITEENABLE, 0 }, { D3DRS_DEPTHBIAS, 0 }, { D3DRS_WRAP8, 0 }, { D3DRS_WRAP9, 0 },
    { D3DRS_WRAP10, 0 }, { D3DRS_WRAP11, 0 }, { D3DRS_WRAP12, 0 }, { D3DRS_WRAP13, 0 }, { D3DRS_WRAP14, 0 },
    { D3DRS_WRAP15, 0 }, { D3DRS_SEPARATEALPHABLENDENABLE, FALSE }, { D3DRS_SRCBLENDALPHA, D3DBLEND_ONE },
    { D3DRS_DESTBLENDALPHA, D3DBLEND_ZERO }, { D3DRS_BLENDOPALPHA, D3DBLENDOP_ADD },
};

static const struct
{
    BYTE State;
    DWORD Value;
    BOOLEAN Kept;
} D9RetiredInitialValues[] =
{
    { 10, 0, TRUE }, { 30, 0, TRUE }, { 164, 0, FALSE }, { 196, 0xFFFFFFFF, TRUE }, { 197, 0xFFFFFFFF, TRUE },
};

/* The order a new device first hands its render states to the driver */
static const BYTE D9InitialPixelStates[] =
{
    7, 8, 9, 10, 14, 15, 16, 19, 20, 22, 23, 24, 25, 26, 27, 28, 30, 34, 35, 36, 37, 38, 40, 48, 52, 53, 54, 55,
    56, 57, 58, 59, 185, 186, 187, 188, 189, 193, 194, 206, 207, 208, 209, 128, 129, 130, 131, 132, 133, 134,
    135, 198, 199, 200, 201, 202, 203, 204, 205,
};

static const BYTE D9InitialLaterStates[] =
{
    166, 154, 155, 156, 162, 161, 163, 164, 168, 171, 172, 173, 174, 195, 175, 176, 196, 197, 178, 179, 180,
    181, 182, 183, 184, 190, 191, 192,
};

static const BYTE D9InitialVertexStates[] =
{
    137, 139, 140, 141, 142, 143, 145, 146, 147, 148, 151,
};

static const BYTE D9InitialSoftwareLaterStates[] =
{
    166, 154, 155, 156, 157, 158, 159, 160, 162, 161, 163, 164, 167, 168, 170, 171, 172, 173, 174, 195, 175,
    176, 196, 197, 178, 179, 180, 181, 182, 183, 184, 190, 191, 192,
};

static const struct
{
    BYTE State;
    BYTE Value;
} D9InitialSamplerStates[] =
{
    { D3DDDITSS_ADDRESSU, D3DTADDRESS_WRAP }, { D3DDDITSS_ADDRESSV, D3DTADDRESS_WRAP },
    { D3DDDITSS_ADDRESSW, D3DTADDRESS_WRAP }, { D3DDDITSS_BORDERCOLOR, 0 }, { D3DDDITSS_MAGFILTER, D3DTEXF_POINT },
    { D3DDDITSS_MINFILTER, D3DTEXF_POINT }, { D3DDDITSS_MIPFILTER, D3DTEXF_NONE },
    { D3DDDITSS_MIPMAPLODBIAS, 0 }, { D3DDDITSS_MAXMIPLEVEL, 0 }, { D3DDDITSS_MAXANISOTROPY, 1 },
    { D3DDDITSS_SRGBTEXTURE, 0 }, { D3DDDITSS_DMAPOFFSET, 0 }, { D3DDDITSS_ELEMENTINDEX, 0 },
};

static const struct
{
    BYTE Type;
    BYTE Value;
} D9DefaultSamplerStates[] =
{
    { D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP }, { D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP },
    { D3DSAMP_ADDRESSW, D3DTADDRESS_WRAP }, { D3DSAMP_BORDERCOLOR, 0 }, { D3DSAMP_MAGFILTER, D3DTEXF_POINT },
    { D3DSAMP_MINFILTER, D3DTEXF_POINT }, { D3DSAMP_MIPFILTER, D3DTEXF_NONE }, { D3DSAMP_MIPMAPLODBIAS, 0 },
    { D3DSAMP_MAXMIPLEVEL, 0 }, { D3DSAMP_MAXANISOTROPY, 1 }, { D3DSAMP_SRGBTEXTURE, 0 },
    { D3DSAMP_ELEMENTINDEX, 0 }, { D3DSAMP_DMAPOFFSET, 0 },
};

static constexpr UINT D9PixelStages = 8;

/* Where the runtime keeps fixed function pixel values in pixel shader constants */
static constexpr UINT D9ConstTextureFactor = 2;
static constexpr UINT D9ConstStageConstant = 3;
static constexpr UINT D9ConstLuminance = 11;
static constexpr UINT D9ConstBumpMatrix = 15;

static constexpr UINT D9PixelSamplers = 16;
static constexpr UINT D9VertexSamplers = 4;

static constexpr DWORD D9PipelineVertexCaps = 0x0000017B;
static constexpr DWORD D9ShaderPipelineLights = 10;
static constexpr DWORD D9ShaderPipelineBlendIndex = 8;
static constexpr DWORD D9SoftwarePipelineLights = 0xFF;
static constexpr DWORD D9SoftwarePipelineBlendIndex = 0xFF;

/* Fog coordinates in the vertex format, a driver cap the runtime never shows */
static constexpr DWORD D9MiscCapsFogInFvf = 0x00002000;

static constexpr DWORD D9SoftwareDevCapsCleared = 0x07400000;

static
BOOLEAN
D9IsLockableDepth(
    _In_ D3DFORMAT Format)
{
    return Format == D3DFMT_D16_LOCKABLE || Format == D3DFMT_D32F_LOCKABLE || Format == D3DFMT_D32_LOCKABLE;
}

BOOLEAN
D9HasStencil(
    _In_ D3DFORMAT Format)
{
    return Format == D3DFMT_D15S1 || Format == D3DFMT_D24S8 || Format == D3DFMT_D24X4S4 ||
           Format == D3DFMT_D24FS8 || Format == D3DFMT_S8_LOCKABLE;
}

BOOLEAN
D9IsRetiredState(
    _In_ DWORD State)
{
    for (BYTE Retired : D9RetiredStates)
    {
        if (Retired == State)
            return TRUE;
    }
    return FALSE;
}

D9Device::D9Device(
    _In_ D9Enum* Enum,
    _In_ const D9Adapter* Adapter,
    _In_ D3DDEVTYPE DeviceType,
    _In_opt_ HWND FocusWindow,
    _In_ DWORD BehaviorFlags,
    _In_ BOOLEAN IsEx,
    _In_ BOOLEAN SwapEffectUpgrade)
    : Enum(Enum),
      Adapter(Adapter),
      DeviceType(DeviceType),
      FocusWindow(FocusWindow),
      BehaviorFlags(BehaviorFlags),
      IsEx(IsEx),
      SwapEffectUpgrade(SwapEffectUpgrade),
      SoftwareVertices((BehaviorFlags & D3DCREATE_SOFTWARE_VERTEXPROCESSING) != 0),
      SceneStreams(SoftwareVertices ? 1 : D9StreamCount)
{
    InitializeCriticalSection(&Lock);
    for (DWORD& Value : RenderStates)
        Value = D9UnsetState;
    Enum->AddRef();
}

D9Device::~D9Device()
{
    ChangingMode = TRUE;
    StopWatchingFocus();
    SetDisplayMode(nullptr);
    if (IsMultithreaded())
        EnterCriticalSection(&Lock);
    delete Recording;
    FreePalettes();
    if (VertexShader != nullptr)
        VertexShader->Unbind();
    if (PixelShader != nullptr)
        PixelShader->Unbind();
    ReleaseFvfDeclarations();
    UnbindTextures();
    UnbindStreams();
    UnpinTargets();
    delete[] Lights;
    delete Machine;
    delete FixedMachine;
    delete[] VertexFloats;
    delete[] VertexInts;
    delete[] VertexBools;
    delete[] PixelFloats;
    delete[] PixelInts;
    delete[] PixelBools;
    StopBatch();
    delete PausedBatch;
    delete AutoDepthStencil;
    for (UINT Chain = 0; Chain < ExtraChainCount; Chain++)
        delete ExtraChains[Chain];
    delete ImplicitChain;
    if (DriverDevice != NULL)
    {
        ReleaseVertexShaders();
        ReleasePixelShaders();
        DestroyStagingBuffers();
    }
    DestroyHardware();
    delete[] SyncPackets;
    delete[] SyncFreeSlots;
    if (IsMultithreaded())
        LeaveCriticalSection(&Lock);
    DeleteCriticalSection(&Lock);
    Enum->Release();
}

VOID
D9Device::StartPixelConverter(VOID)
{
    if (!Switch.HasPixelConverter)
        return;
    PixelShaders.Start(&StageStates[0][0], RenderStates[D3DRS_TEXTUREFACTOR]);
    PixelShaders.SetSpecular(RenderStates[D3DRS_SPECULARENABLE] != 0);
}

static
VOID
D9ApplySoftwareCaps(
    _Inout_ D3DCAPS9* Caps);

VOID
D9Device::ComputeCaps(VOID)
{
    Enum->GetDeviceCaps(Adapter->Ordinal, DeviceType, &Caps);
    SoftwareCaps = Caps;
    D9ApplySoftwareCaps(&SoftwareCaps);
    if ((BehaviorFlags & D3DCREATE_SOFTWARE_VERTEXPROCESSING) != 0)
    {
        Caps = SoftwareCaps;
        return;
    }

    Caps.VertexProcessingCaps = D9PipelineVertexCaps;
    Caps.MaxActiveLights = D9ShaderPipelineLights;
    Caps.MaxVertexBlendMatrices = 4;
    Caps.MaxVertexBlendMatrixIndex = D9ShaderPipelineBlendIndex;
}

static
VOID
D9ApplySoftwareCaps(
    _Inout_ D3DCAPS9* Caps)
{
    Caps->DevCaps &= ~D9SoftwareDevCapsCleared;
    Caps->DevCaps2 |= D3DDEVCAPS2_STREAMOFFSET | D3DDEVCAPS2_VERTEXELEMENTSCANSHARESTREAMOFFSET;
    Caps->PrimitiveMiscCaps = (Caps->PrimitiveMiscCaps & ~(D9MiscCapsFogInFvf | D3DPMISCCAPS_CLIPPLANESCALEDPOINTS)) |
                              D3DPMISCCAPS_CLIPTLVERTS;
    Caps->RasterCaps |= D3DPRASTERCAPS_FOGVERTEX | D3DPRASTERCAPS_FOGRANGE;
    Caps->FVFCaps |= D3DFVFCAPS_PSIZE;
    if (Caps->MaxPointSize == 0.0f)
        Caps->MaxPointSize = 64.0f;
    Caps->VertexProcessingCaps = D9PipelineVertexCaps;
    Caps->MaxActiveLights = D9SoftwarePipelineLights;
    Caps->MaxUserClipPlanes = 6;
    Caps->MaxVertexBlendMatrices = 4;
    Caps->MaxVertexBlendMatrixIndex = D9SoftwarePipelineBlendIndex;
    Caps->MaxStreams = 16;
    Caps->VertexShaderVersion = D3DVS_VERSION(3, 0);
    Caps->MaxVertexShaderConst = 8192;
    Caps->DeclTypes |= 0x000003FF;
    Caps->VS20Caps.Caps = D3DVS20CAPS_PREDICATION;
    Caps->VS20Caps.DynamicFlowControlDepth = D3DVS20_MAX_DYNAMICFLOWCONTROLDEPTH;
    Caps->VS20Caps.NumTemps = D3DVS20_MAX_NUMTEMPS;
    Caps->VS20Caps.StaticFlowControlDepth = D3DVS20_MAX_STATICFLOWCONTROLDEPTH;
    Caps->VertexTextureFilterCaps = 0x1B031B00;
    Caps->MaxVShaderInstructionsExecuted = 0xFFFFFFFF;
    Caps->MaxVertexShader30InstructionSlots = D3DMAX30SHADERINSTRUCTIONS;
}

HRESULT
D9Device::CreateAutoDepthStencil(
    _In_ const D3DPRESENT_PARAMETERS* Parameters)
{
    D3DSURFACE_DESC Desc = {};
    HRESULT hr;

    if (AutoDepthStencil != nullptr)
        AutoDepthStencil->Abandon();
    AutoDepthStencil = nullptr;
    if (!Parameters->EnableAutoDepthStencil)
        return S_OK;

    Desc.Format = Parameters->AutoDepthStencilFormat;
    Desc.Type = D3DRTYPE_SURFACE;
    Desc.Usage = D3DUSAGE_DEPTHSTENCIL;
    Desc.Pool = D3DPOOL_DEFAULT;
    Desc.MultiSampleType = Parameters->MultiSampleType;
    Desc.MultiSampleQuality = Parameters->MultiSampleQuality;
    Desc.Width = Parameters->BackBufferWidth;
    Desc.Height = Parameters->BackBufferHeight;

    AutoDepthStencil = new (std::nothrow) D9Surface(this, nullptr, &Desc, D9IsLockableDepth(Desc.Format));
    if (AutoDepthStencil == nullptr)
        return E_OUTOFMEMORY;

    hr = AutoDepthStencil->Create();
    if (FAILED(hr))
        D9Trace(L"CreateDevice: the automatic depth buffer could not be made (0x%08lX)", hr);
    return hr;
}

VOID
D9Device::BindRenderTargets(VOID)
{
    if (IsEx)
        UnpinTargets();
    for (D9Surface*& Bound : RenderTargets)
        Bound = nullptr;
    RenderTargets[0] = ImplicitChain->BackBuffer(0);
    AcquireWriteAccess(RenderTargets[0]);
    DepthStencil = AutoDepthStencil;
    TargetsDirty |= 1;
    DepthDirty = TRUE;
}

VOID
D9Device::SendTargets(VOID)
{
    D3DDDIARG_SETRENDERTARGET Target = {};
    D3DDDIARG_SETDEPTHSTENCIL Depth = {};

    if (TargetsDirty == 0 && !DepthDirty)
        return;

    for (UINT Index = 0; Index < D9MaxRenderTargets; Index++)
    {
        D9Resource* Backing = nullptr;
        UINT Subresource = 0;

        if ((TargetsDirty & (1UL << Index)) == 0)
            continue;
        AcquireWriteAccess(RenderTargets[Index]);
        if (RenderTargets[Index] != nullptr)
            Backing = RenderTargets[Index]->CopyResource(&Subresource);
        if (Backing != nullptr)
            NoteTopLevelChange(Backing);
        Target.RenderTargetIndex = Index;
        Target.hRenderTarget = Backing != nullptr ? Backing->DriverResource : NULL;
        Target.SubResourceIndex = Subresource;
        DdiRenderTarget(&Target);
    }
    TargetsDirty = 0;
    if (DepthDirty)
    {
        D9Resource* Backing = nullptr;
        UINT Subresource = 0;

        if (DepthStencil != nullptr)
            Backing = DepthStencil->CopyResource(&Subresource);
        Depth.hZBuffer = Backing != nullptr ? Backing->DriverResource : NULL;
        DdiDepthStencil(&Depth);
        DepthDirty = FALSE;
    }
    if (ViewportPending)
    {
        D3DDDIARG_VIEWPORTINFO Area = {};
        D3DDDIARG_ZRANGE Range = {};

        ViewportPending = FALSE;
        Area.X = CurrentViewport.X;
        Area.Y = CurrentViewport.Y;
        Area.Width = CurrentViewport.Width;
        Area.Height = CurrentViewport.Height;
        Range.MinZ = CurrentViewport.MinZ;
        Range.MaxZ = CurrentViewport.MaxZ;
        DdiViewport(&Area);
        DdiZRange(&Range);
        DdiScissorRect(&ScissorRect);
    }
}

VOID
D9Device::UnpinTargets(VOID)
{
    for (UINT Index = 0; Index < D9MaxRenderTargets; Index++)
    {
        D9Surface* Bound = RenderTargets[Index];

        if (!TargetPinned[Index])
            continue;
        TargetPinned[Index] = FALSE;
        RenderTargets[Index] = nullptr;
        Bound->Unpin();
    }
    if (DepthPinned)
    {
        D9Surface* Bound = DepthStencil;

        DepthPinned = FALSE;
        DepthStencil = nullptr;
        Bound->Unpin();
    }
}

VOID
D9Device::SendViewport(VOID)
{
    const D3DPRESENT_PARAMETERS& Parameters = ImplicitChain->PresentParameters();

    SendViewportRange();
    SetRect(&ScissorRect, 0, 0, Parameters.BackBufferWidth, Parameters.BackBufferHeight);
    DdiScissorRect(&ScissorRect);
}

VOID
D9Device::SendViewportRange(VOID)
{
    const D3DPRESENT_PARAMETERS& Parameters = ImplicitChain->PresentParameters();
    D3DDDIARG_VIEWPORTINFO Viewport = {};
    D3DDDIARG_ZRANGE Range = {};

    Viewport.Width = Parameters.BackBufferWidth;
    Viewport.Height = Parameters.BackBufferHeight;
    Range.MinZ = 0.0f;
    Range.MaxZ = 1.0f;
    DdiViewport(&Viewport);
    DdiZRange(&Range);

    CurrentViewport.X = 0;
    CurrentViewport.Y = 0;
    CurrentViewport.Width = Viewport.Width;
    CurrentViewport.Height = Viewport.Height;
    if (Switch.HasVertexConverter)
        VertexShaders.SetViewportSize(CurrentViewport.Width, CurrentViewport.Height);
    CurrentViewport.MinZ = Range.MinZ;
    CurrentViewport.MaxZ = Range.MaxZ;
}

VOID
D9Device::SendResetViewport(VOID)
{
    const D3DPRESENT_PARAMETERS& Parameters = ImplicitChain->PresentParameters();
    D3DDDIARG_VIEWPORTINFO Viewport = {};
    D3DDDIARG_ZRANGE Range = {};

    CurrentViewport.X = 0;
    CurrentViewport.Y = 0;
    CurrentViewport.Width = Parameters.BackBufferWidth;
    CurrentViewport.Height = Parameters.BackBufferHeight;
    if (Switch.HasVertexConverter)
        VertexShaders.SetViewportSize(CurrentViewport.Width, CurrentViewport.Height);
    Viewport.Width = CurrentViewport.Width;
    Viewport.Height = CurrentViewport.Height;
    Range.MinZ = CurrentViewport.MinZ;
    Range.MaxZ = CurrentViewport.MaxZ;
    DdiViewport(&Viewport);
    DdiZRange(&Range);
    SetRect(&ScissorRect, 0, 0, Parameters.BackBufferWidth, Parameters.BackBufferHeight);
    DdiScissorRect(&ScissorRect);
}

VOID
D9Device::SetDefaultState(
    _In_ const D3DPRESENT_PARAMETERS* Parameters)
{
    FLOAT PointSizeMax = Caps.MaxPointSize;

    for (DWORD& Value : RenderStates)
        Value = D9UnsetState;

    for (const auto& Default : D9DefaultStates)
    {
        DWORD Value = Default.Value;

        if (Default.State == D3DRS_ZENABLE)
            Value = Parameters->EnableAutoDepthStencil ? D3DZB_TRUE : D3DZB_FALSE;
        else if (Default.State == D3DRS_POINTSIZE_MAX)
            CopyMemory(&Value, &PointSizeMax, sizeof(Value));
        RenderStates[Default.State] = Value;
    }
    for (const auto& Retired : D9RetiredInitialValues)
    {
        if (Retired.Kept)
            RenderStates[Retired.State] = Retired.Value;
    }

    for (UINT Stage = 0; Stage < D9StageCount; Stage++)
    {
        DWORD* Types = StageStates[Stage];

        for (UINT Type = 0; Type < D9StageStateCount; Type++)
            Types[Type] = D9UnsetState;
        Types[D3DTSS_COLOROP] = Stage == 0 ? D3DTOP_MODULATE : D3DTOP_DISABLE;
        Types[D3DTSS_COLORARG1] = D3DTA_TEXTURE;
        Types[D3DTSS_COLORARG2] = D3DTA_CURRENT;
        Types[D3DTSS_ALPHAOP] = Stage == 0 ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
        Types[D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
        Types[D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
        Types[D3DTSS_BUMPENVMAT00] = 0;
        Types[D3DTSS_BUMPENVMAT01] = 0;
        Types[D3DTSS_BUMPENVMAT10] = 0;
        Types[D3DTSS_BUMPENVMAT11] = 0;
        Types[D3DTSS_TEXCOORDINDEX] = Stage;
        Types[D3DTSS_BUMPENVLSCALE] = 0;
        Types[D3DTSS_BUMPENVLOFFSET] = 0;
        Types[D3DTSS_TEXTURETRANSFORMFLAGS] = D3DTTFF_DISABLE;
        Types[D3DTSS_COLORARG0] = D3DTA_CURRENT;
        Types[D3DTSS_ALPHAARG0] = D3DTA_CURRENT;
        Types[D3DTSS_RESULTARG] = D3DTA_CURRENT;
        Types[D3DTSS_CONSTANT] = 0;
    }

    for (D3DMATRIX& Matrix : Transforms)
    {
        ZeroMemory(&Matrix, sizeof(Matrix));
        Matrix._11 = 1.0f;
        Matrix._22 = 1.0f;
        Matrix._33 = 1.0f;
        Matrix._44 = 1.0f;
    }
    for (D9Stream& Stream : Streams)
        Stream.Frequency = 1;
    FrequenciesPending = FALSE;
    ZeroMemory(&CurrentMaterial, sizeof(CurrentMaterial));
    ZeroMemory(ClipPlanes, sizeof(ClipPlanes));
    CurrentClipStatus.ClipUnion = 0;
    CurrentClipStatus.ClipIntersection = 0xFFFFFFFF;
    CurrentFvf = 0;
    PatchSegments = 0.0f;
    delete[] Lights;
    Lights = nullptr;
    LightCapacity = 0;

    for (UINT Slot = 0; Slot < D9TextureSlotCount; Slot++)
    {
        BOOLEAN Displacement = Slot == D9PixelSamplers;

        for (UINT Type = 0; Type < D9SamplerStateCount; Type++)
            SamplerStates[Slot][Type] = D9UnsetState;
        if (Displacement && (Caps.DevCaps2 & (D3DDEVCAPS2_DMAPNPATCH | D3DDEVCAPS2_PRESAMPLEDDMAPNPATCH)) == 0)
            continue;
        for (const auto& Default : D9DefaultSamplerStates)
            SamplerStates[Slot][Default.Type] = Default.Value;
    }
}

DWORD
D9Device::InitialStateValue(
    _In_ UINT State) const
{
    for (const auto& Retired : D9RetiredInitialValues)
    {
        if (Retired.State == State)
            return Retired.Value;
    }
    return RenderStates[State];
}

VOID
D9Device::SendRenderState(
    _In_ UINT State)
{
    D3DDDIARG_RENDERSTATE Args = {};

    Args.State = static_cast<D3DDDIRENDERSTATETYPE>(State);
    Args.Value = InitialStateValue(State);
    DdiRenderState(&Args);
}

VOID
D9Device::SendTextureStageState(
    _In_ UINT Stage,
    _In_ UINT State,
    _In_ UINT Value)
{
    D3DDDIARG_TEXTURESTAGESTATE Args = {};

    Args.Stage = Stage;
    Args.State = static_cast<D3DDDITEXTURESTAGESTATETYPE>(State);
    Args.Value = D9DriverStageValue(State, Value);
    DdiTextureStageState(&Args);
}

VOID
D9Device::SendPixelConstant(
    _In_ UINT Register,
    _In_ FLOAT X,
    _In_ FLOAT Y,
    _In_ FLOAT Z,
    _In_ FLOAT W)
{
    D3DDDIARG_SETPIXELSHADERCONST Args = {};
    const FLOAT Values[4] = { X, Y, Z, W };

    /* The application's pixel shader owns the registers while it is bound */
    if (Switch.HasPixelConverter && Switch.PixelMode == 0)
        return;
    Args.Register = Register;
    Args.Count = 1;
    DdiPixelShaderConst(&Args, Values);
}

/* Every user clip plane cleared; hardware vertex processing sends each twice */
VOID
D9Device::SendClipPlanes(
    _In_ BOOLEAN Twice)
{
    for (UINT Plane = 0; Plane < Caps.MaxUserClipPlanes; Plane++)
    {
        D3DDDIARG_SETCLIPPLANE Args = {};

        Args.Index = Plane;
        DdiClipPlane(&Args);
        if (Twice)
            DdiClipPlane(&Args);
    }
}

VOID
D9Device::SendInitialState(VOID)
{
    static const FLOAT Scales[8] = { 0.5f, 2.0f, 4.0f, 1.0f / 255.0f, 0.0f, 0.0f, 0.0f, 1.0f };
    D3DDDIARG_SETPIXELSHADERCONST Scale = {};
    D3DDDIARG_WINFO WInfo = {};
    DWORD Factor = RenderStates[D3DRS_TEXTUREFACTOR];
    UINT Samplers[D9PixelSamplers + 1 + D9VertexSamplers];
    UINT SamplerCount = 0;

    Scale.Register = 0;
    Scale.Count = 2;
    DdiPixelShaderConst(&Scale, Scales);

    /* Drivers that leave threading to the runtime get their batch once the first viewport is in place */
    SendViewport();
    StartBatch();
    SendViewportRange();

    for (BYTE State : D9InitialPixelStates)
        SendRenderState(State);
    if (!Switch.HasPixelConverter)
    {
        SendRenderState(D3DRS_SPECULARENABLE);
        SendRenderState(D3DRS_TEXTUREFACTOR);
    }

    SendPixelConstant(D9ConstTextureFactor, ((Factor >> 16) & 0xFF) / 255.0f, ((Factor >> 8) & 0xFF) / 255.0f,
                      (Factor & 0xFF) / 255.0f, (Factor >> 24) / 255.0f);
    for (UINT Stage = 0; Stage < D9PixelStages; Stage++)
    {
        UINT Matrix = D9ConstBumpMatrix + Stage * 2;
        UINT Luminance = D9ConstLuminance + Stage / 2;

        SendPixelConstant(Matrix, 0.0f, 0.0f, 0.0f, 0.0f);
        SendTextureStageState(Stage, D3DDDITSS_BUMPENVMAT00, 0);
        SendPixelConstant(Matrix + 1, 0.0f, 0.0f, 0.0f, 0.0f);
        SendTextureStageState(Stage, D3DDDITSS_BUMPENVMAT01, 0);
        SendPixelConstant(Matrix, 0.0f, 0.0f, 0.0f, 0.0f);
        SendTextureStageState(Stage, D3DDDITSS_BUMPENVMAT10, 0);
        SendPixelConstant(Matrix + 1, 0.0f, 0.0f, 0.0f, 0.0f);
        SendTextureStageState(Stage, D3DDDITSS_BUMPENVMAT11, 0);
        SendTextureStageState(Stage, D3DDDITSS_TEXCOORDINDEX, Stage);
        SendPixelConstant(Luminance, 0.0f, 0.0f, 0.0f, 0.0f);
        SendTextureStageState(Stage, D3DDDITSS_BUMPENVLSCALE, 0);
        SendPixelConstant(Luminance, 0.0f, 0.0f, 0.0f, 0.0f);
        SendTextureStageState(Stage, D3DDDITSS_BUMPENVLOFFSET, 0);
        SendTextureStageState(Stage, D3DDDITSS_TEXTURETRANSFORMFLAGS, D3DTTFF_DISABLE);
        SendPixelConstant(D9ConstStageConstant + Stage, 0.0f, 0.0f, 0.0f, 0.0f);
    }

    for (UINT Sampler = 0; Sampler < D9PixelSamplers; Sampler++)
    {
        Samplers[SamplerCount] = Sampler;
        SamplerCount += 1;
    }
    if ((Caps.DevCaps2 & (D3DDEVCAPS2_DMAPNPATCH | D3DDEVCAPS2_PRESAMPLEDDMAPNPATCH)) != 0)
    {
        Samplers[SamplerCount] = D3DDMAPSAMPLER;
        SamplerCount += 1;
    }
    for (UINT Sampler = 0; Sampler < D9VertexSamplers; Sampler++)
    {
        Samplers[SamplerCount] = D3DVERTEXTEXTURESAMPLER0 + Sampler;
        SamplerCount += 1;
    }
    for (UINT Index = 0; Index < SamplerCount; Index++)
    {
        for (const auto& State : D9InitialSamplerStates)
            SendTextureStageState(Samplers[Index], State.State, State.Value);
    }

    WInfo.WNear = 1.0f;
    WInfo.WFar = 1.0f;
    SendRenderState(D3DRS_CLIPPING);
    if ((BehaviorFlags & D3DCREATE_SOFTWARE_VERTEXPROCESSING) != 0)
    {
        for (BYTE State : D9InitialVertexStates)
            SendRenderState(State);
        SendRenderState(D3DRS_CLIPPLANEENABLE);
        SendClipPlanes(FALSE);
        for (BYTE State : D9InitialSoftwareLaterStates)
            SendRenderState(State);
        DdiWInfo(&WInfo);
        return;
    }

    SendRenderState(D3DRS_CLIPPLANEENABLE);
    SendClipPlanes(TRUE);
    for (BYTE State : D9InitialLaterStates)
        SendRenderState(State);
    DdiWInfo(&WInfo);
    SendRenderState(D3DRS_RANGEFOGENABLE);
    SendRenderState(D3DRS_CLIPPLANEENABLE);
    SendClipPlanes(TRUE);
}

HRESULT
D9Device::CreateStagingBuffers(VOID)
{
    static const struct
    {
        D3DDDIFORMAT Format;
        UINT Size;
        UINT Flags;
    } Buffers[D9StagingBufferCount] =
    {
        { D3DDDIFMT_VERTEXDATA, 0x10000, 0x02080004 },
        { D3DDDIFMT_VERTEXDATA, 0x10000, 0x02080044 },
        { D3DDDIFMT_VERTEXDATA, 0x10000, 0x02080044 },
        { D3DDDIFMT_INDEX16, 0x1000, 0x02100044 },
    };
    HRESULT hr;

    TransformedUsed[0] = 0;
    TransformedUsed[1] = 0;
    for (UINT Index = 0; Index < D9StagingBufferCount; Index++)
    {
        hr = CreateDriverBuffer(Buffers[Index].Format, Buffers[Index].Size, Buffers[Index].Flags,
                                &StagingBuffers[Index]);
        if (FAILED(hr))
            return hr;
    }
    return S_OK;
}

/* The system frees these in this order */
VOID
D9Device::DestroyStagingBuffers(VOID)
{
    static const BYTE Order[D9StagingBufferCount] = { 1, 0, 3, 2 };

    for (BYTE Index : Order)
        DestroyDriverSurface(&StagingBuffers[Index]);
}

/* Unless the application keeps its own, the x87 unit runs in single precision with every exception masked */
static
VOID
D9SetupFpu(
    _In_ DWORD BehaviorFlags)
{
#if defined(_M_IX86)
    WORD Control = 0x007F;

    if ((BehaviorFlags & D3DCREATE_FPU_PRESERVE) == 0)
        __asm__ __volatile__("fldcw %0" : : "m"(Control));
#else
    UNREFERENCED_PARAMETER(BehaviorFlags);
#endif
}

static constexpr LONG D9FrameStyles = WS_POPUP | WS_OVERLAPPEDWINDOW;
static constexpr LONG D9FrameExStyles = WS_EX_OVERLAPPEDWINDOW;

VOID
D9WindowFrame::Remove(
    _In_ HWND Target)
{
    LONG Current = GetWindowLongW(Target, GWL_STYLE);
    LONG CurrentEx = GetWindowLongW(Target, GWL_EXSTYLE);

    if (Window != Target)
    {
        Style = Current & D9FrameStyles;
        ExStyle = CurrentEx & D9FrameExStyles;
        Window = Target;
    }
    if ((Current & D9FrameStyles) != 0)
        SetWindowLongW(Target, GWL_STYLE, Current & ~D9FrameStyles);
    if ((CurrentEx & D9FrameExStyles) != 0)
        SetWindowLongW(Target, GWL_EXSTYLE, CurrentEx & ~D9FrameExStyles);
}

VOID
D9WindowFrame::Restore() const
{
    LONG Current;
    LONG CurrentEx;

    if (Window == NULL || !IsWindow(Window))
        return;
    Current = GetWindowLongW(Window, GWL_STYLE);
    CurrentEx = GetWindowLongW(Window, GWL_EXSTYLE);
    if (((Current & D9FrameStyles) | (CurrentEx & D9FrameExStyles)) != 0)
        return;
    if (Style != 0)
        SetWindowLongW(Window, GWL_STYLE, Current | Style);
    if (ExStyle != 0)
        SetWindowLongW(Window, GWL_EXSTYLE, CurrentEx | ExStyle);
    SetWindowPos(Window, NULL, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

static LRESULT CALLBACK
D9QuietProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR Id, DWORD_PTR Data)
{
    UNREFERENCED_PARAMETER(Id);
    UNREFERENCED_PARAMETER(Data);

    switch (Message)
    {
    case WM_STYLECHANGING:
    case WM_STYLECHANGED:
    case WM_WINDOWPOSCHANGING:
    case WM_WINDOWPOSCHANGED:
    case WM_NCCALCSIZE:
        return IsWindowUnicode(Window) ? DefWindowProcW(Window, Message, WParam, LParam)
                                       : DefWindowProcA(Window, Message, WParam, LParam);
    case WM_SIZE:
    case WM_MOVE:
        return 0;
    default:
        return DefSubclassProc(Window, Message, WParam, LParam);
    }
}

static
BOOL
D9CoversDisplay(
    _In_ HWND Window,
    _In_ const DEVMODEA* Mode,
    _In_ UINT Width,
    _In_ UINT Height)
{
    RECT Bounds = {};

    return GetWindowRect(Window, &Bounds) && Bounds.left == Mode->dmPosition.x && Bounds.top == Mode->dmPosition.y &&
           Bounds.right - Bounds.left == static_cast<LONG>(Width) &&
           Bounds.bottom - Bounds.top == static_cast<LONG>(Height);
}

static
BOOL
D9CoverDisplay(
    _In_ HWND Window,
    _In_ HWND FocusWindow,
    _In_ const DEVMODEA* Mode,
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ BOOL Raise,
    _Inout_ D9WindowFrame* Frame)
{
    BOOL Quiet = Window == FocusWindow && SetWindowSubclass(Window, D9QuietProc, 0, 0);
    BOOL Placed;

    Frame->Remove(Window);
    Placed = SetWindowPos(Window, Raise ? HWND_TOPMOST : NULL, Mode->dmPosition.x, Mode->dmPosition.y, Width, Height,
                          SWP_NOACTIVATE | SWP_FRAMECHANGED | (Raise ? SWP_SHOWWINDOW : SWP_NOZORDER));
    if (Quiet)
        RemoveWindowSubclass(Window, D9QuietProc, 0);
    return Placed;
}

/* The desktop never shows through while one mode replaces the other: the window covers both sizes before that */
static
VOID
D9CoverBothModes(
    _In_ HWND Window,
    _In_ HWND FocusWindow,
    _In_ const CHAR* DeviceName,
    _In_ const DEVMODEA* Next,
    _In_ BOOL Raise,
    _Inout_ D9WindowFrame* Frame)
{
    DEVMODEA Current = {};
    DEVMODEA Tested = *Next;

    Tested.dmFields &= ~DM_DISPLAYFREQUENCY;
    Current.dmSize = sizeof(Current);
    if (Window != FocusWindow || !EnumDisplaySettingsA(DeviceName, ENUM_CURRENT_SETTINGS, &Current) ||
        (Current.dmPelsWidth == Next->dmPelsWidth && Current.dmPelsHeight == Next->dmPelsHeight) ||
        ChangeDisplaySettingsExA(DeviceName, &Tested, NULL, CDS_TEST | CDS_FULLSCREEN, nullptr) != DISP_CHANGE_SUCCESSFUL)
    {
        return;
    }
    D9CoverDisplay(Window, FocusWindow, &Current,
                   Current.dmPelsWidth > Next->dmPelsWidth ? Current.dmPelsWidth : Next->dmPelsWidth,
                   Current.dmPelsHeight > Next->dmPelsHeight ? Current.dmPelsHeight : Next->dmPelsHeight, Raise, Frame);
}

/* The subclass holds its own reference so a reentrant device release cannot invalidate callback data. */
struct D9FocusWatch
{
    LONG References = 2;
    LONG Status = D3D_OK;
    LONG Detached = FALSE;
    BOOLEAN IsEx = FALSE;
    BOOLEAN Settled = FALSE;
    HWND Target = NULL;
    D9WindowFrame Frame;
    CHAR DeviceName[CCHDEVICENAME] = {};
    DEVMODEA Mode = {};

    VOID Release(LONG Count = 1)
    {
        if (InterlockedExchangeAdd(&References, -Count) == Count)
            delete this;
    }
};

static
UINT
D9CoverMessage(VOID)
{
    static const UINT Message = RegisterWindowMessageW(L"ReactX.D3D9.CoverDisplay");

    return Message;
}

/* The first time the application resizes its fullscreen window, the window covers the display again after that */
static
VOID
D9CoverAgain(
    _In_ HWND Window,
    _Inout_ D9FocusWatch* Watch)
{
    DEVMODEA Current = {};

    Current.dmSize = sizeof(Current);
    if (Watch->Settled || Watch->Target != Window || IsIconic(Window) ||
        InterlockedCompareExchange(&Watch->Status, 0, 0) != D3D_OK ||
        !EnumDisplaySettingsA(Watch->DeviceName, ENUM_CURRENT_SETTINGS, &Current) ||
        D9CoversDisplay(Window, &Current, Watch->Mode.dmPelsWidth, Watch->Mode.dmPelsHeight))
    {
        return;
    }
    Watch->Settled = TRUE;
    PostMessageW(Window, D9CoverMessage(), 0, 0);
}

static LRESULT CALLBACK
D9FocusProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR Id, DWORD_PTR Data)
{
    auto* Watch = reinterpret_cast<D9FocusWatch*>(Data);

    if (Message == WM_NCDESTROY || InterlockedCompareExchange(&Watch->Detached, 0, 0))
    {
        if (RemoveWindowSubclass(Window, D9FocusProc, Id))
            Watch->Release();
    }
    else if (Message == WM_SIZE)
    {
        D9CoverAgain(Window, Watch);
    }
    else if (Message == D9CoverMessage())
    {
        DEVMODEA Current = {};

        Current.dmSize = sizeof(Current);
        if (Watch->Target == Window && !IsIconic(Window) &&
            EnumDisplaySettingsA(Watch->DeviceName, ENUM_CURRENT_SETTINGS, &Current))
        {
            SetWindowPos(Window, NULL, Current.dmPosition.x, Current.dmPosition.y, Watch->Mode.dmPelsWidth,
                         Watch->Mode.dmPelsHeight, SWP_NOACTIVATE | SWP_NOZORDER);
        }
        return 0;
    }
    else if (Message == WM_ACTIVATEAPP)
    {
        if (WParam)
        {
            /* An Ex device is not reset: its mode comes back with the focus. */
            if (InterlockedCompareExchange(&Watch->Status, D3DERR_DEVICENOTRESET, D3DERR_DEVICELOST) == D3DERR_DEVICELOST &&
                Watch->IsEx)
            {
                ChangeDisplaySettingsExA(Watch->DeviceName, &Watch->Mode, NULL, CDS_FULLSCREEN, nullptr);
            }
            /* The focus window comes back by itself, a device window apart from it does not */
            if (Watch->Target != NULL && Watch->Target != Window && IsIconic(Watch->Target))
            {
                DEVMODEA Current = {};

                Current.dmSize = sizeof(Current);
                ShowWindow(Watch->Target, SW_SHOWNOACTIVATE);
                if (EnumDisplaySettingsA(Watch->DeviceName, ENUM_CURRENT_SETTINGS, &Current))
                {
                    D9CoverDisplay(Watch->Target, Window, &Current, Watch->Mode.dmPelsWidth, Watch->Mode.dmPelsHeight,
                                   TRUE, &Watch->Frame);
                }
            }
        }
        else
        {
            HWND Target = Watch->Target;

            if (InterlockedExchange(&Watch->Status, D3DERR_DEVICELOST) != D3DERR_DEVICELOST)
                ChangeDisplaySettingsExA(Watch->DeviceName, nullptr, NULL, 0, nullptr);
            if (Target != NULL && IsWindowVisible(Target) && !IsIconic(Target))
            {
                if (!Watch->IsEx)
                    SetWindowPos(Target, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE);
                Watch->Frame.Restore();
                ShowWindow(Target, SW_MINIMIZE);
            }
            else if (Target != NULL && Watch->IsEx)
            {
                Watch->Frame.Restore();
            }
        }
    }
    return DefSubclassProc(Window, Message, WParam, LParam);
}

VOID
D9Device::StopWatchingFocus(VOID)
{
    D9FocusWatch* Watch = FocusWatch;
    if (Watch == nullptr)
        return;

    FocusWatch = nullptr;
    InterlockedExchange(&Watch->Detached, TRUE);
    BOOL Removed = GetWindowThreadProcessId(FocusWindow, nullptr) == GetCurrentThreadId() &&
                   RemoveWindowSubclass(FocusWindow, D9FocusProc, reinterpret_cast<UINT_PTR>(Watch));
    Watch->Release(Removed ? 2 : 1);
}

VOID
D9Device::WatchFocus(HWND Target, const DEVMODEA& Mode)
{
    StopWatchingFocus();
    if (FocusWindow == NULL || GetWindowThreadProcessId(FocusWindow, nullptr) != GetCurrentThreadId())
        return;

    auto* Watch = new (std::nothrow) D9FocusWatch();
    if (Watch == nullptr)
        return;
    if (!(BehaviorFlags & D3DCREATE_NOWINDOWCHANGES))
        Watch->Target = Target;
    Watch->IsEx = IsEx;
    Watch->Mode = Mode;
    lstrcpynA(Watch->DeviceName, Adapter->DeviceName, ARRAYSIZE(Watch->DeviceName));
    if (!SetWindowSubclass(FocusWindow, D9FocusProc, reinterpret_cast<UINT_PTR>(Watch),
                           reinterpret_cast<DWORD_PTR>(Watch)))
    {
        delete Watch;
        return;
    }
    FocusWatch = Watch;
}

HRESULT
D9Device::FocusStatus() const
{
    if (IsEx || FocusWatch == nullptr)
        return D3D_OK;
    return InterlockedCompareExchange(&FocusWatch->Status, 0, 0);
}

HRESULT
D9Device::SetDisplayMode(
    _In_opt_ const D3DPRESENT_PARAMETERS* Parameters)
{
    DEVMODEA Mode = {};
    HWND Window;

    if (Parameters == nullptr || Parameters->Windowed)
    {
        if (Fullscreen &&
            ChangeDisplaySettingsExA(Adapter->DeviceName, nullptr, NULL, 0, nullptr) != DISP_CHANGE_SUCCESSFUL)
            return D3DERR_NOTAVAILABLE;
        StopWatchingFocus();
        Fullscreen = FALSE;
        Frame.Restore();
        Frame = {};
        return S_OK;
    }

    Window = Parameters->hDeviceWindow != NULL ? Parameters->hDeviceWindow : FocusWindow;
    if (!IsWindow(Window) || !Parameters->BackBufferWidth || !Parameters->BackBufferHeight)
        return D3DERR_INVALIDCALL;

    Mode.dmSize = sizeof(Mode);
    Mode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL;
    Mode.dmPelsWidth = Parameters->BackBufferWidth;
    Mode.dmPelsHeight = Parameters->BackBufferHeight;
    /* The compositor converts 16 bit back buffers: the desktop itself stays 32 bit. */
    Mode.dmBitsPerPel = 32;
    if (Parameters->FullScreen_RefreshRateInHz)
    {
        Mode.dmFields |= DM_DISPLAYFREQUENCY;
        Mode.dmDisplayFrequency = Parameters->FullScreen_RefreshRateInHz;
    }
    /* Another window of the program only passes the foreground on, and Ex takes it from other programs quietly */
    HWND Leader = GetForegroundWindow();
    DWORD LeaderProcess = 0;
    GetWindowThreadProcessId(Leader, &LeaderProcess);
    BOOL Raise = Leader == FocusWindow || (!IsEx && LeaderProcess != GetCurrentProcessId());
    if (!(BehaviorFlags & D3DCREATE_NOWINDOWCHANGES))
    {
        if (Frame.Window != Window)
            Frame.Restore();
        D9CoverBothModes(Window, FocusWindow, Adapter->DeviceName, &Mode, Raise, &Frame);
    }
    LONG Changed = ChangeDisplaySettingsExA(Adapter->DeviceName, &Mode, NULL, CDS_FULLSCREEN, nullptr);
    if (Changed != DISP_CHANGE_SUCCESSFUL && (Mode.dmFields & DM_DISPLAYFREQUENCY) != 0)
    {
        /* A rate the display does not list is no reason to refuse the size */
        Mode.dmFields &= ~DM_DISPLAYFREQUENCY;
        Mode.dmDisplayFrequency = 0;
        Changed = ChangeDisplaySettingsExA(Adapter->DeviceName, &Mode, NULL, CDS_FULLSCREEN, nullptr);
    }
    if (Changed != DISP_CHANGE_SUCCESSFUL)
    {
        if (!Fullscreen)
        {
            Frame.Restore();
            Frame = {};
        }
        return D3DERR_INVALIDCALL;
    }
    Fullscreen = TRUE;
    WatchFocus(Window, Mode);

    if (!(BehaviorFlags & D3DCREATE_NOWINDOWCHANGES))
    {
        DEVMODEA Current = {};
        Current.dmSize = sizeof(Current);
        BOOL HaveMode = EnumDisplaySettingsA(Adapter->DeviceName, ENUM_CURRENT_SETTINGS, &Current);
        if (!HaveMode || !D9CoverDisplay(Window, FocusWindow, &Current, Parameters->BackBufferWidth,
                                         Parameters->BackBufferHeight, Raise, &Frame))
        {
            SetDisplayMode(nullptr);
            return D3DERR_NOTAVAILABLE;
        }
        if (FocusWatch != nullptr)
            FocusWatch->Frame = Frame;
    }
    if (FocusWindow != NULL && GetForegroundWindow() != FocusWindow)
        SetForegroundWindow(FocusWindow);
    if (!Parameters->FullScreen_RefreshRateInHz)
    {
        D3DDISPLAYMODE Shown = {};

        if (SUCCEEDED(Enum->GetAdapterDisplayMode(Adapter->Ordinal, &Shown)))
            ImplicitChain->KeepRate(Shown.RefreshRate);
    }
    return S_OK;
}

HRESULT
D9Device::Initialize(
    _Inout_ D3DPRESENT_PARAMETERS* Parameters)
{
    D9_DEVICE_LOCK();
    HRESULT hr;

    if (D9DriverUpdating(Adapter->KernelAdapter))
    {
        D9Trace(L"the driver of %S is being updated", Adapter->DeviceName);
        return D3DERR_NOTAVAILABLE;
    }
    hr = D9CheckFlipExFlags(Parameters);
    if (FAILED(hr))
        return hr;
    hr = CreateKernelDevice();
    if (FAILED(hr))
        return hr;
    hr = OpenDriverAdapter();
    if (FAILED(hr))
        return hr;
    hr = CreateDriverDevice(Parameters->Windowed != FALSE);
    if (FAILED(hr))
        return hr;
    hr = ReadDriverAnswers();
    if (FAILED(hr))
        return hr;
    ComputeCaps();
    StartShaderSwitch();
    MarkSceneState();
    hr = CreateConstants();
    if (FAILED(hr))
        return hr;

    ImplicitChain = new (std::nothrow) D9SwapChain(this, 0);
    if (ImplicitChain == nullptr)
        return E_OUTOFMEMORY;
    hr = ImplicitChain->Reset(Parameters);
    if (FAILED(hr))
        return hr;
    hr = CreateAutoDepthStencil(Parameters);
    if (FAILED(hr))
        return hr;
    hr = CreateStagingBuffers();
    if (FAILED(hr))
        return hr;

    hr = SetDisplayMode(Parameters);
    if (FAILED(hr))
        return hr;
    DisplayUniqueness = D9QueryDisplayUniqueness();
    BindRenderTargets();
    SetDefaultState(Parameters);
    SendInitialState();
    SendInitialKernel();
    StartPixelConverter();
    StartVertexConverter();
    D9SetupFpu(BehaviorFlags);
    return S_OK;
}

STDMETHODIMP
D9Device::QueryInterface(
    _In_ REFIID Iid,
    _COM_Outptr_ VOID** Object)
{
    if (Object == nullptr)
        return E_POINTER;

    *Object = nullptr;
    if (IsEqualGUID(Iid, __uuidof(IUnknown)) || IsEqualGUID(Iid, __uuidof(IDirect3DDevice9)) ||
        (IsEx && IsEqualGUID(Iid, __uuidof(IDirect3DDevice9Ex))))
    {
        *Object = static_cast<IDirect3DDevice9Ex*>(this);
        AddRef();
        return S_OK;
    }
    if (Adapter->Mapping && !Adapter->MappingImplied && IsEqualGUID(Iid, __uuidof(IDirect3DDevice9On12)))
    {
        *Object = &On12;
        On12.AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP
D9Device::On12Interface::QueryInterface(REFIID Iid, VOID** Object)
{
    return Device->QueryInterface(Iid, Object);
}

STDMETHODIMP_(ULONG)
D9Device::On12Interface::AddRef()
{
    Device->AddRef();
    return static_cast<ULONG>(InterlockedIncrement(&References));
}

STDMETHODIMP_(ULONG)
D9Device::On12Interface::Release()
{
    LONG Count = InterlockedDecrement(&References);
    Device->Release();
    return static_cast<ULONG>(Count);
}

STDMETHODIMP
D9Device::On12Interface::GetD3D12Device(REFIID Iid, VOID** Object)
{
    if (Object == nullptr)
        return E_INVALIDARG;
    return Device->Adapter->Device12->QueryInterface(Iid, Object);
}

STDMETHODIMP
D9Device::On12Interface::UnwrapUnderlyingResource(IDirect3DResource9*, ID3D12CommandQueue*, REFIID, VOID** Object)
{
    if (Object == nullptr)
        return E_INVALIDARG;
    *Object = nullptr;
    /* TODO: Export D3D9 driver allocations to the D3D12 device and synchronize queue ownership. */
    return E_NOTIMPL;
}

STDMETHODIMP
D9Device::On12Interface::ReturnUnderlyingResource(IDirect3DResource9*, UINT, UINT64*, ID3D12Fence**)
{
    return E_NOTIMPL;
}

STDMETHODIMP_(ULONG)
D9Device::AddRef()
{
    return static_cast<ULONG>(InterlockedIncrement(&RefCount));
}

STDMETHODIMP_(ULONG)
D9Device::Release()
{
    LONG Count = InterlockedDecrement(&RefCount);

    if (Count == 0)
        delete this;
    return static_cast<ULONG>(Count);
}

STDMETHODIMP
D9Device::TestCooperativeLevel()
{
    D9_DEVICE_LOCK();

    if (Lost && !IsEx)
        return D3DERR_DEVICELOST;
    HRESULT Status = FocusStatus();
    if (FAILED(Status))
        return Status;
    assert(!NotReset || NeedsReset);
    if (NeedsReset)
        return D3DERR_DEVICENOTRESET;
    return S_OK;
}

STDMETHODIMP
D9Device::GetDirect3D(
    _Out_ IDirect3D9** Result)
{
    if (Result == nullptr)
        return D3DERR_INVALIDCALL;

    *Result = Enum;
    Enum->AddRef();
    return S_OK;
}

STDMETHODIMP
D9Device::GetDeviceCaps(
    _Out_ D3DCAPS9* Result)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (Result == nullptr)
        return D3DERR_INVALIDCALL;

    *Result = *CurrentCaps();
    return S_OK;
}

STDMETHODIMP
D9Device::GetDisplayMode(
    _In_ UINT Chain,
    _Out_ D3DDISPLAYMODE* Mode)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (Chain != 0 || Mode == nullptr)
        return D3DERR_INVALIDCALL;
    return ImplicitChain->GetDisplayMode(Mode);
}

STDMETHODIMP
D9Device::GetDisplayModeEx(
    _In_ UINT Chain,
    _Out_ D3DDISPLAYMODEEX* Mode,
    _Out_ D3DDISPLAYROTATION* Rotation)
{
    D9_DEVICE_LOCK();

    if (Chain != 0 || Mode == nullptr)
        return D3DERR_INVALIDCALL;
    return ImplicitChain->GetDisplayModeEx(Mode, Rotation);
}

STDMETHODIMP
D9Device::GetCreationParameters(
    _Out_ D3DDEVICE_CREATION_PARAMETERS* Parameters)
{
    D9_DEVICE_LOCK();

    if (Parameters == nullptr)
        return D3DERR_INVALIDCALL;

    Parameters->AdapterOrdinal = Adapter->Ordinal;
    Parameters->DeviceType = DeviceType;
    Parameters->hFocusWindow = FocusWindow;
    Parameters->BehaviorFlags = BehaviorFlags;
    return S_OK;
}

STDMETHODIMP
D9Device::GetSwapChain(
    _In_ UINT Chain,
    _Out_ IDirect3DSwapChain9** Result)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (Result == nullptr)
        return D3DERR_INVALIDCALL;

    *Result = nullptr;
    if (Chain != 0)
    {
        D9_TRACE_ONCE(L"GetSwapChain: swap chain %u does not exist", Chain);
        return D3DERR_INVALIDCALL;
    }

    *Result = ImplicitChain;
    ImplicitChain->AddRef();
    return S_OK;
}

STDMETHODIMP_(UINT)
D9Device::GetNumberOfSwapChains()
{
    return 1;
}

STDMETHODIMP
D9Device::GetBackBuffer(
    _In_ UINT Chain,
    _In_ UINT BackBuffer,
    _In_ D3DBACKBUFFER_TYPE Type,
    _Out_ IDirect3DSurface9** Result)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (Result == nullptr)
        return D3DERR_INVALIDCALL;

    *Result = nullptr;
    if (Chain != 0)
        return D3DERR_INVALIDCALL;
    return ImplicitChain->GetBackBuffer(BackBuffer, Type, Result);
}

STDMETHODIMP
D9Device::GetRasterStatus(
    _In_ UINT Chain,
    _Out_ D3DRASTER_STATUS* RasterStatus)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (Chain != 0)
        return D3DERR_INVALIDCALL;
    return ImplicitChain->GetRasterStatus(RasterStatus);
}

STDMETHODIMP
D9Device::GetRenderTarget(
    _In_ DWORD Index,
    _Out_ IDirect3DSurface9** Result)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (Result == nullptr || Index >= Caps.NumSimultaneousRTs)
        return D3DERR_INVALIDCALL;

    *Result = RenderTargets[Index];
    if (RenderTargets[Index] == nullptr)
        return D3DERR_NOTFOUND;

    RenderTargets[Index]->AddRef();
    return S_OK;
}

STDMETHODIMP
D9Device::GetDepthStencilSurface(
    _Out_ IDirect3DSurface9** Result)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (Result == nullptr)
        return D3DERR_INVALIDCALL;

    *Result = DepthStencil;
    if (DepthStencil == nullptr)
        return D3DERR_NOTFOUND;

    DepthStencil->AddRef();
    return S_OK;
}

STDMETHODIMP
D9Device::Clear(
    _In_ DWORD Count,
    _In_opt_ const D3DRECT* Rects,
    _In_ DWORD Flags,
    _In_ D3DCOLOR Color,
    _In_ FLOAT Z,
    _In_ DWORD Stencil)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    D3DDDIARG_CLEAR Args = {};
    RECT Viewport;
    RECT* Clipped = nullptr;
    UINT Kept = 0;
    HRESULT hr;

    if (Flags == 0 || (Flags & ~(D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) != 0)
    {
        D9_TRACE_ONCE(L"Clear: flags 0x%08lX are not valid", Flags);
        return D3DERR_INVALIDCALL;
    }
    if ((Flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) != 0 && DepthStencil == nullptr)
    {
        D9_TRACE_ONCE(L"Clear: there is no depth buffer to clear");
        return D3DERR_INVALIDCALL;
    }
    if ((Flags & D3DCLEAR_STENCIL) != 0 && !D9HasStencil(DepthStencil->Describe().Format))
    {
        D9_TRACE_ONCE(L"Clear: the depth buffer has no stencil bits");
        return D3DERR_INVALIDCALL;
    }

    SetRect(&Viewport, CurrentViewport.X, CurrentViewport.Y, CurrentViewport.X + CurrentViewport.Width,
            CurrentViewport.Y + CurrentViewport.Height);
    if (Count == 0 && Rects != nullptr)
        return D3D_OK;
    if (RenderStates[D3DRS_SCISSORTESTENABLE] != 0 && !IntersectRect(&Viewport, &Viewport, &ScissorRect))
        return D3D_OK;
    if (Count == 0 || Rects == nullptr)
    {
        Count = 1;
        Rects = nullptr;
    }
    Clipped = new (std::nothrow) RECT[Count];
    if (Clipped == nullptr)
        return E_OUTOFMEMORY;
    if (Rects == nullptr)
    {
        Clipped[0] = Viewport;
        Kept = 1;
    }
    else
    {
        for (DWORD Index = 0; Index < Count; Index++)
        {
            RECT Area = { Rects[Index].x1, Rects[Index].y1, Rects[Index].x2, Rects[Index].y2 };

            if (IntersectRect(&Clipped[Kept], &Area, &Viewport))
                Kept += 1;
        }
        if (Kept == 0)
        {
            delete[] Clipped;
            return S_OK;
        }
    }

    Args.Flags = Flags;
    Args.FillColor = Color;
    Args.FillDepth = Z;
    Args.FillStencil = Stencil;
    SendTargets();
    hr = DdiClear(&Args, Kept, Clipped);
    delete[] Clipped;
    if (FAILED(hr))
        D9Trace(L"UMD Clear failed 0x%08lX", hr);
    return hr;
}

STDMETHODIMP
D9Device::Present(
    _In_opt_ const RECT* SourceRect,
    _In_opt_ const RECT* DestRect,
    _In_opt_ HWND DestWindowOverride,
    _In_opt_ const RGNDATA* DirtyRegion)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    return ImplicitChain->PresentWindowed(SourceRect, DestRect, DestWindowOverride, DirtyRegion, 0);
}

STDMETHODIMP
D9Device::PresentEx(
    _In_opt_ const RECT* SourceRect,
    _In_opt_ const RECT* DestRect,
    _In_opt_ HWND DestWindowOverride,
    _In_opt_ const RGNDATA* DirtyRegion,
    _In_ DWORD Flags)
{
    D9_DEVICE_LOCK();

    return ImplicitChain->PresentWindowed(SourceRect, DestRect, DestWindowOverride, DirtyRegion, Flags);
}

HRESULT
D9Device::ResetCommon(
    _Inout_ D3DPRESENT_PARAMETERS* Parameters,
    _In_opt_ const D3DDISPLAYMODEEX* FullscreenMode)
{
    HRESULT hr;

    if (ChangingMode || Parameters == nullptr)
        return D3DERR_INVALIDCALL;

    if (FocusStatus() == D3DERR_DEVICELOST)
        return D3DERR_DEVICELOST;

    /* The extended device looks at its state first: a removed device stays removed, a failing one rereads its caps */
    if (IsEx)
    {
        hr = QueryDeviceState(NULL);
        if (hr == D3DERR_DEVICEREMOVED)
            return hr;
        if (FAILED(hr))
        {
            D9Adapter* Answers = D9CopyAdapter(Adapter);

            if (Answers != nullptr)
            {
                Answers->Functions = AdapterFunctions;
                Answers->DriverAdapter = DriverAdapter;
                D9RereadDriverCaps(Answers, IsEx);
                D9FreeDriverAnswers(Answers);
                delete Answers;
            }
        }
    }

    hr = Enum->ValidateReset(Adapter->Ordinal, DeviceType, BehaviorFlags, Parameters, FullscreenMode);
    if (FAILED(hr))
        return hr;
    /* Windows refuses to reset while the application holds default pool resources */
    DropReleasedChains();
    if (!IsEx)
    {
        if (InScene)
            EndScene();
        DrainBatch();
        UnbindStreams();
        UnbindTextures();
        UnpinTargets();
    }
    if (!IsEx && (DefaultResources > 0 || ImplicitChain->BuffersHeld() || ExtraChainCount != 0 ||
                  (AutoDepthStencil != nullptr && AutoDepthStencil->IsHeld())))
    {
        D9Trace(L"Reset: default pool resources are still alive");
        NeedsReset = TRUE;
        NotReset = !D9State.WorksUntilReset;
        return D3DERR_INVALIDCALL;
    }

    /* The depth buffer goes before the back buffers, as on Windows */
    if (!IsEx)
    {
        for (D9ManagedResource* Resource = ManagedResources; Resource != nullptr; Resource = Resource->NextManaged)
            Resource->Evict();
        DrainBatch();
        ForgetDriverDeclarations();
        PauseBatch();
    }
    if (IsEx)
        UnpinTargets();
    for (D9Surface*& Bound : RenderTargets)
        Bound = nullptr;
    DepthStencil = nullptr;
    if (AutoDepthStencil != nullptr)
        AutoDepthStencil->Abandon();
    AutoDepthStencil = nullptr;

    if (!IsEx)
    {
        ReleaseFvfDeclarations();
        ApiFvf = 0;
        LastFvf = 0;
        DrawDirty |= D9DrawVertexInput | D9DrawTransformedInput;
    }
    ImplicitChain->ReleaseBuffers();
    if (!IsEx)
    {
        ReleaseVertexShaders();
        ReleasePixelShaders();
        DestroyStagingBuffers();
    }
    ReleaseVidPnOwnership();

    hr = ImplicitChain->Reset(Parameters);
    if (SUCCEEDED(hr))
        hr = CreateAutoDepthStencil(Parameters);
    if (SUCCEEDED(hr) && !IsEx)
        hr = CreateStagingBuffers();
    if (SUCCEEDED(hr))
    {
        ChangingMode = TRUE;
        hr = SetDisplayMode(Parameters);
        ChangingMode = FALSE;
        if (FAILED(hr))
        {
            NeedsReset = TRUE;
            NotReset = !D9State.WorksUntilReset;
            return hr;
        }
    }
    if (FAILED(hr))
    {
        Lost = TRUE;
        return hr;
    }

    DisplayUniqueness = D9QueryDisplayUniqueness();
    Lost = FALSE;
    NeedsReset = FALSE;
    NotReset = FALSE;

    if (!IsEx)
    {
        TargetsDirty = 0;
        DepthDirty = FALSE;
        ViewportPending = FALSE;
    }
    BindRenderTargets();
    /* An extended device keeps its state; only the viewport and scissor rectangle cover the new back buffer */
    if (IsEx)
    {
        SendResetViewport();
        return S_OK;
    }

    ClearConstants();
    StartShaderSwitch();
    SetDefaultState(Parameters);
    SendInitialState();
    SendInitialKernel();
    StartPixelConverter();
    StartVertexConverter();
    return S_OK;
}

STDMETHODIMP
D9Device::Reset(
    _In_opt_ D3DPRESENT_PARAMETERS* PresentationParameters)
{
    D9_DEVICE_LOCK();

    if (IsEx && PresentationParameters != nullptr && !PresentationParameters->Windowed)
    {
        D3DDISPLAYMODEEX Mode = {};

        Mode.Size = sizeof(Mode);
        Mode.Width = PresentationParameters->BackBufferWidth;
        Mode.Height = PresentationParameters->BackBufferHeight;
        Mode.Format = PresentationParameters->BackBufferFormat;
        Mode.RefreshRate = PresentationParameters->FullScreen_RefreshRateInHz;
        return ResetCommon(PresentationParameters, &Mode);
    }
    return ResetCommon(PresentationParameters, nullptr);
}

STDMETHODIMP
D9Device::ResetEx(
    _In_opt_ D3DPRESENT_PARAMETERS* PresentationParameters,
    _In_opt_ D3DDISPLAYMODEEX* FullscreenDisplayMode)
{
    D9_DEVICE_LOCK();

    return ResetCommon(PresentationParameters, FullscreenDisplayMode);
}

HRESULT
D9Device::ExecutionStatus(VOID)
{
    typedef NTSTATUS (APIENTRY* PD9_GET_DEVICE_STATE)(D3DKMT_GETDEVICESTATE*);
    static PD9_GET_DEVICE_STATE GetState = reinterpret_cast<PD9_GET_DEVICE_STATE>(
        GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTGetDeviceState"));
    D3DKMT_GETDEVICESTATE State = {};

    State.hDevice = DeviceHandle;
    State.StateType = D3DKMT_DEVICESTATE_EXECUTION;
    if (GetState != nullptr && NT_SUCCESS(GetState(&State)))
        ExecutionState = State.ExecutionState;

    switch (ExecutionState)
    {
    case D3DKMT_DEVICEEXECUTION_STOPPED:
        return D3DERR_DEVICEREMOVED;
    case D3DKMT_DEVICEEXECUTION_HUNG:
    case D3DKMT_DEVICEEXECUTION_ERROR_OUTOFMEMORY:
    case D3DKMT_DEVICEEXECUTION_ERROR_DMAFAULT:
    case D3DKMT_DEVICEEXECUTION_ERROR_DMAPAGEFAULT:
        return D3DERR_DEVICEHUNG;
    default:
        return S_OK;
    }
}

HRESULT
D9Device::QueryDeviceState(
    _In_opt_ HWND DestinationWindow)
{
    typedef BOOLEAN (APIENTRY* PD9_CHECK_EXCLUSIVE)(VOID);
    typedef NTSTATUS (APIENTRY* PD9_CHECK_POWER)(const D3DKMT_CHECKMONITORPOWERSTATE*);
    static PD9_CHECK_EXCLUSIVE CheckExclusive = reinterpret_cast<PD9_CHECK_EXCLUSIVE>(
        GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTCheckExclusiveOwnership"));
    static PD9_CHECK_POWER CheckPower = reinterpret_cast<PD9_CHECK_POWER>(
        GetProcAddress(GetModuleHandleW(L"gdi32.dll"), "D3DKMTCheckMonitorPowerState"));
    D3DKMT_CHECKMONITORPOWERSTATE Power = {};
    BOOLEAN Occluded = FALSE;
    BOOLEAN Showing = FALSE;
    RECT Client = {};
    NTSTATUS Status;
    HRESULT hr;

    if (Lost)
        return D3DERR_DEVICELOST;

    hr = ExecutionStatus();
    if (FAILED(hr))
    {
        Lost = TRUE;
        return hr;
    }

    /* A windowed device has no exclusive display, so only the window decides */
    if (DestinationWindow != NULL)
    {
        if (GetClientRect(DestinationWindow, &Client) && (Client.left >= Client.right || Client.top >= Client.bottom))
            return S_PRESENT_OCCLUDED;
        hr = D9CheckOcclusion(DestinationWindow);
        if (FAILED(hr) || hr == S_PRESENT_OCCLUDED)
            return hr;
        return ModeChanged ? S_PRESENT_MODE_CHANGED : S_OK;
    }

    if (CheckExclusive != nullptr && CheckExclusive())
        return S_PRESENT_OCCLUDED;

    Power.hAdapter = Adapter->KernelAdapter;
    Power.VidPnSourceId = Adapter->SourceId;
    Status = CheckPower != nullptr ? CheckPower(&Power) : STATUS_NOT_SUPPORTED;
    if (Status == STATUS_GRAPHICS_PRESENT_MODE_CHANGED)
        ModeChanged = TRUE;
    else if (Status == STATUS_GRAPHICS_PRESENT_OCCLUDED || Status == STATUS_GRAPHICS_LINK_CONFIGURATION_IN_PROGRESS)
        Occluded = TRUE;
    else if (Status == STATUS_NOT_SUPPORTED)
        Showing = TRUE;
    else
    {
        hr = D9HresultFromStatus(Status);
        if (FAILED(hr))
            return hr;
        Showing = TRUE;
    }

    if (Occluded && !Showing)
        return S_PRESENT_OCCLUDED;
    return ModeChanged ? S_PRESENT_MODE_CHANGED : S_OK;
}

STDMETHODIMP
D9Device::CheckDeviceState(
    _In_opt_ HWND DestinationWindow)
{
    D9_DEVICE_LOCK();

    if (!IsEx)
        return D3DERR_INVALIDCALL;
    return QueryDeviceState(DestinationWindow);
}

VOID
D9Device::ReleaseVidPnOwnership(VOID)
{
    const KmtThunks* Kmt = RxGetKmtThunks();
    D3DKMT_SETVIDPNSOURCEOWNER1 Owner = {};
    NTSTATUS Status;

    if (Kmt == nullptr || Kmt->SetVidPnSourceOwner1 == nullptr)
        return;

    Owner.Version0.hDevice = DeviceHandle;
    Status = Kmt->SetVidPnSourceOwner1(&Owner);
    if (!NT_SUCCESS(Status))
        D9Trace(L"releasing the display sources failed 0x%08lX", Status);
}

STDMETHODIMP
D9Device::GetGPUThreadPriority(
    _Out_ INT* Priority)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (!IsEx)
        return D3DERR_INVALIDCALL;

    if (Lost)
    {
        *Priority = GpuPriority;
        return S_OK;
    }

    /* Queued work goes to the driver first; the kernel holds the value once the driver has a context */
    FlushDriver();
    if (KernelContextCount != 0)
    {
        D3DKMT_GETCONTEXTSCHEDULINGPRIORITY Query = {};
        NTSTATUS Status;

        Query.hContext = KernelContexts[KernelContextCount - 1];
        Status = RxGetKmtThunks()->GetContextSchedulingPriority(&Query);
        if (!NT_SUCCESS(Status))
        {
            D9Trace(L"D3DKMTGetContextSchedulingPriority failed 0x%08lX", Status);
            return D9HresultFromStatus(Status);
        }
        *Priority = Query.Priority;
        return S_OK;
    }

    *Priority = GpuPriority;
    return S_OK;
}

STDMETHODIMP
D9Device::SetGPUThreadPriority(
    _In_ INT Priority)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (!IsEx)
        return D3DERR_INVALIDCALL;
    if (Priority < -7 || Priority > 7)
        return E_INVALIDARG;

    for (UINT Remaining = Lost ? 0 : KernelContextCount; Remaining > 0; Remaining -= 1)
    {
        D3DKMT_SETCONTEXTSCHEDULINGPRIORITY Set = {};
        NTSTATUS Status;

        Set.hContext = KernelContexts[Remaining - 1];
        Set.Priority = Priority;
        Status = RxGetKmtThunks()->SetContextSchedulingPriority(&Set);
        if (!NT_SUCCESS(Status))
        {
            D9Trace(L"D3DKMTSetContextSchedulingPriority(%d) failed 0x%08lX", Priority, Status);
            return D9HresultFromStatus(Status);
        }
    }

    GpuPriority = Priority;
    return S_OK;
}

STDMETHODIMP
D9Device::SetMaximumFrameLatency(
    _In_ UINT MaxLatency)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (!IsEx)
        return D3DERR_INVALIDCALL;
    if (MaxLatency > D3DPRESENT_BACK_BUFFERS_MAX_EX)
    {
        D9_TRACE_ONCE(L"SetMaximumFrameLatency: %u is more than the back buffer limit", MaxLatency);
        return D3DERR_INVALIDCALL;
    }

    /* Zero restores the kernel's default queue of three presents */
    if (!Lost)
    {
        D3DKMT_SETQUEUEDLIMIT Limit = {};
        NTSTATUS Status;

        Limit.hDevice = DeviceHandle;
        Limit.Type = D3DKMT_SET_QUEUEDLIMIT_PRESENT;
        Limit.QueuedPresentLimit = MaxLatency != 0 ? MaxLatency : 3;
        Status = RxGetKmtThunks()->SetQueuedLimit(&Limit);
        if (!NT_SUCCESS(Status))
        {
            D9Trace(L"D3DKMTSetQueuedLimit(%u) failed 0x%08lX", Limit.QueuedPresentLimit, Status);
            return D9HresultFromStatus(Status);
        }

        /* The flip model semaphore catches up on the next present */
        PresentLimitChange += static_cast<INT>(Limit.QueuedPresentLimit) - static_cast<INT>(PresentLimit);
        PresentLimit = Limit.QueuedPresentLimit;
    }

    FrameLatency = MaxLatency;
    return S_OK;
}

STDMETHODIMP
D9Device::GetMaximumFrameLatency(
    _Out_ UINT* MaxLatency)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (!IsEx)
        return D3DERR_INVALIDCALL;

    *MaxLatency = FrameLatency;
    return S_OK;
}

STDMETHODIMP_(UINT)
D9Device::GetAvailableTextureMem()
{
    static constexpr UINT RoundedCeiling = 0xFFF80000;
    UINT64 Available = Adapter->VideoMemory;

    D9_DEVICE_LOCK();

    if (Available > MAXUINT)
        Available = MAXUINT;
    /* D3D9Ex reports the WDDM budget independently of this device's allocations. */
    if (!IsEx)
    {
        const UINT64 Used = InterlockedCompareExchange64(&VideoTextureBytes, 0, 0);
        Available = Used < Available ? Available - Used : 0;
    }
    if (Available >= RoundedCeiling)
        return 0xFFF00000;
    return (static_cast<UINT>(Available) + 0x80000) & 0xFFF00000;
}

STDMETHODIMP
D9Device::SetCursorProperties(
    _In_ UINT XHotSpot,
    _In_ UINT YHotSpot,
    _In_opt_ IDirect3DSurface9* CursorBitmap)
{
    D9Surface* Bitmap = static_cast<D9Surface*>(CursorBitmap);
    D3DDISPLAYMODE Mode = {};
    D3DSURFACE_DESC Desc = {};

    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (Bitmap == nullptr || Bitmap->Owner() != this)
    {
        D9_TRACE_ONCE(L"SetCursorProperties: the bitmap is missing or belongs to another device");
        return D3DERR_INVALIDCALL;
    }
    if (Bitmap->OwnerTexture() != nullptr && !Bitmap->CanLock())
    {
        D9_TRACE_ONCE(L"SetCursorProperties: the cursor bitmap must be lockable");
        return D3DERR_INVALIDCALL;
    }
    Bitmap->GetDesc(&Desc);
    if (Desc.Format != D3DFMT_A8R8G8B8)
        return D3DERR_INVALIDCALL;
    if ((Desc.Width & (Desc.Width - 1)) != 0 || (Desc.Height & (Desc.Height - 1)) != 0)
        return D3DERR_INVALIDCALL;
    if (XHotSpot >= Desc.Width || YHotSpot >= Desc.Height)
        return D3DERR_INVALIDCALL;
    Enum->GetAdapterDisplayMode(Adapter->Ordinal, &Mode);
    if (Desc.Width > Mode.Width || Desc.Height > Mode.Height)
        return D3DERR_INVALIDCALL;
    return ImplicitChain->CursorState().SetProperties(XHotSpot, YHotSpot, Bitmap);
}

STDMETHODIMP_(VOID)
D9Device::SetCursorPosition(
    _In_ INT X,
    _In_ INT Y,
    _In_ DWORD Flags)
{
    D9_DEVICE_LOCK();

    UNREFERENCED_PARAMETER(Flags);
    if (!NotReset)
        ImplicitChain->CursorState().SetPosition(X, Y);
}

STDMETHODIMP_(BOOL)
D9Device::ShowCursor(
    _In_ BOOL Show)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return FALSE;
    return ImplicitChain->CursorState().SetVisibility(Show);
}

STDMETHODIMP
D9Device::CreateAdditionalSwapChain(
    _In_opt_ D3DPRESENT_PARAMETERS* PresentationParameters,
    _Out_ IDirect3DSwapChain9** Result)
{
    D9_DEVICE_LOCK();
    D9SwapChain* Chain;
    HRESULT hr;

    if (Result == nullptr || PresentationParameters == nullptr)
        return D3DERR_INVALIDCALL;
    *Result = nullptr;
    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (!PresentationParameters->Windowed || !ImplicitChain->PresentParameters().Windowed)
    {
        D9_TRACE_ONCE(L"CreateAdditionalSwapChain: additional swap chains exist only beside a windowed device");
        return D3DERR_INVALIDCALL;
    }

    if (PresentationParameters->MultiSampleType != D3DMULTISAMPLE_NONE &&
        (PresentationParameters->SwapEffect != D3DSWAPEFFECT_DISCARD ||
         (PresentationParameters->Flags & D3DPRESENTFLAG_LOCKABLE_BACKBUFFER) != 0))
        return D3DERR_INVALIDCALL;

    DropReleasedChains();
    if (ExtraChainCount == D9MaxExtraChains)
        return D3DERR_OUTOFVIDEOMEMORY;
    if (PresentationParameters->BackBufferFormat == D3DFMT_UNKNOWN)
    {
        D3DDISPLAYMODE Desktop = {};

        hr = Enum->GetAdapterDisplayMode(Adapter->Ordinal, &Desktop);
        if (FAILED(hr))
            return hr;
        PresentationParameters->BackBufferFormat = Desktop.Format;
    }

    Chain = new (std::nothrow) D9SwapChain(this, ExtraChainCount + 1);
    if (Chain == nullptr)
        return E_OUTOFMEMORY;
    hr = Chain->Reset(PresentationParameters);
    if (FAILED(hr))
    {
        delete Chain;
        return hr;
    }
    ExtraChains[ExtraChainCount++] = Chain;
    Chain->AddRef();
    *Result = Chain;
    return D3D_OK;
}

VOID
D9Device::DropReleasedChains(VOID)
{
    UINT Kept = 0;

    for (UINT Chain = 0; Chain < ExtraChainCount; Chain++)
    {
        D9SwapChain* Item = ExtraChains[Chain];

        if (!Item->ChildHeld() && !Item->BuffersHeld())
            delete Item;
        else
            ExtraChains[Kept++] = Item;
    }
    for (UINT Chain = Kept; Chain < ExtraChainCount; Chain++)
        ExtraChains[Chain] = nullptr;
    ExtraChainCount = Kept;
}

STDMETHODIMP_(VOID)
D9Device::SetGammaRamp(
    _In_ UINT SwapChain,
    _In_ DWORD Flags,
    _In_opt_ const D3DGAMMARAMP* Ramp)
{
    D9_DEVICE_LOCK();

    UNREFERENCED_PARAMETER(Flags);
    if (NotReset || Ramp == nullptr || SwapChain != 0)
    {
        D9_TRACE_ONCE(L"SetGammaRamp: no ramp or no swap chain %u; the call is ignored", SwapChain);
        return;
    }

    /* TODO: apply a fullscreen ramp to the display */
    if (!ImplicitChain->PresentParameters().Windowed)
        D9_TRACE_ONCE(L"SetGammaRamp: a fullscreen ramp is kept but not applied to the display");
    ImplicitChain->GammaRamp() = *Ramp;
}

STDMETHODIMP_(VOID)
D9Device::GetGammaRamp(
    _In_ UINT SwapChain,
    _Out_ D3DGAMMARAMP* Ramp)
{
    D9_DEVICE_LOCK();

    if (NotReset || Ramp == nullptr || SwapChain != 0)
    {
        D9_TRACE_ONCE(L"GetGammaRamp: no ramp or no swap chain %u; the call is ignored", SwapChain);
        return;
    }
    *Ramp = ImplicitChain->GammaRamp();
}

static constexpr DWORD D9SurfaceUsageAllowed = D3DUSAGE_RESTRICTED_CONTENT | D3DUSAGE_RESTRICT_SHARED_RESOURCE |
                                               D3DUSAGE_RESTRICT_SHARED_RESOURCE_DRIVER | D3DUSAGE_NONSECURE;

static constexpr DWORD D9SurfaceUsageShared = D3DUSAGE_RESTRICT_SHARED_RESOURCE |
                                              D3DUSAGE_RESTRICT_SHARED_RESOURCE_DRIVER | D3DUSAGE_NONSECURE;

static constexpr UINT64 D9SurfaceMemoryLimit = 0x80000000ULL;

BOOLEAN
D9IsHiddenDepth(
    _In_ D3DFORMAT Format)
{
    switch (Format)
    {
    case D3DFMT_D32:
    case D3DFMT_D15S1:
    case D3DFMT_D24S8:
    case D3DFMT_D24X8:
    case D3DFMT_D24X4S4:
    case D3DFMT_D16:
    case D3DFMT_D24FS8:
        return TRUE;
    default:
        return FALSE;
    }
}

BOOLEAN
D9IsDxtFormat(
    _In_ D3DFORMAT Format)
{
    return Format == D3DFMT_DXT1 || Format == D3DFMT_DXT2 || Format == D3DFMT_DXT3 || Format == D3DFMT_DXT4 ||
           Format == D3DFMT_DXT5;
}

HRESULT
D9Device::CheckSurfaceFormat(
    _In_ DWORD Usage,
    _In_ D3DFORMAT Format)
{
    D3DDISPLAYMODE Mode = {};

    Enum->GetAdapterDisplayMode(Adapter->Ordinal, &Mode);
    return Enum->CheckDeviceFormat(Adapter->Ordinal, DeviceType, Mode.Format, Usage, D3DRTYPE_SURFACE, Format);
}

VOID
D9Device::QueryProtection(VOID)
{
    DDICONTENTPROTECTIONCAPS Info = {};
    D3DCONTENTPROTECTIONCAPS Protection = {};
    D3DDDIARG_GETCAPS Args = {};

    if (ProtectionQueried)
        return;
    ProtectionQueried = TRUE;
    Args.Type = D3DDDICAPS_GETCONTENTPROTECTIONCAPS;
    Args.pInfo = &Info;
    Args.pData = &Protection;
    Args.DataSize = sizeof(Protection);
    if (FAILED(AdapterFunctions.pfnGetCaps(DriverAdapter, &Args)))
        return;
    ProtectionSupported = (Protection.Caps & (D3DCPCAPS_SOFTWARE | D3DCPCAPS_HARDWARE)) != 0;
    ProtectionSoftware = (Protection.Caps & D3DCPCAPS_SOFTWARE) != 0;
}

HRESULT
D9Device::CheckProtectedContent(VOID)
{
    QueryProtection();
    if (!ProtectionSupported)
    {
        D9_TRACE_ONCE(L"the driver cannot protect restricted content");
        return D3DERR_INVALIDCALL;
    }
    return S_OK;
}

HRESULT
D9Device::CheckDriverRestriction(VOID)
{
    QueryProtection();
    if (!ProtectionSoftware)
    {
        D9_TRACE_ONCE(L"the driver cannot restrict access to shared resources");
        return D3DERR_INVALIDCALL;
    }
    return S_OK;
}

BOOLEAN
D9Device::CanShare(VOID) const
{
    return DeviceType == D3DDEVTYPE_NULLREF ||
           ((Caps.Caps2 & D3DCAPS2_CANSHARERESOURCE) != 0 && Enum->IsExtended());
}

VOID
D9StartShare(
    _In_opt_ const HANDLE* SharedHandle,
    _In_ DWORD Usage,
    _Out_ D9ShareRequest* Share)
{
    Share->Usage = Usage;
    Share->UserMemory = nullptr;
    Share->Handle = 0;
    if (SharedHandle == nullptr)
    {
        Share->Mode = D9ShareMode::None;
        return;
    }
    Share->Handle = static_cast<D3DKMT_HANDLE>(reinterpret_cast<ULONG_PTR>(*SharedHandle));
    Share->Mode = *SharedHandle == NULL ? D9ShareMode::Create : D9ShareMode::Open;
}

HRESULT
D9Device::AddSurface(
    _In_ const D3DSURFACE_DESC* Desc,
    _In_ BOOLEAN Lockable,
    _In_ BOOLEAN Discard,
    _In_ const D9ShareRequest* Share,
    _Inout_opt_ HANDLE* SharedHandle,
    _Out_ IDirect3DSurface9** Surface)
{
    D9Surface* Made = new (std::nothrow) D9Surface(this, nullptr, Desc, Lockable, Discard, TRUE);
    HRESULT hr;

    if (Made == nullptr)
        return E_OUTOFMEMORY;

    if (Share->Mode != D9ShareMode::None && (Share->Usage & D3DUSAGE_RESTRICT_SHARED_RESOURCE_DRIVER) != 0)
    {
        hr = CheckDriverRestriction();
        if (FAILED(hr))
        {
            delete Made;
            return hr;
        }
    }
    Made->Share(Share);
    hr = Made->Create();
    if (FAILED(hr))
    {
        D9Trace(L"a surface of format %u could not be made (0x%08lX)", Desc->Format, hr);
        delete Made;
        return hr;
    }
    if (Desc->Pool == D3DPOOL_DEFAULT)
        Made->CountAsDefault();
    if (Share->Mode == D9ShareMode::Create)
        *SharedHandle = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(Made->ShareHandle()));
    Made->AddRef();
    *Surface = Made;
    return S_OK;
}

HRESULT
D9Device::CreateTargetSurface(
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ D3DFORMAT Format,
    _In_ DWORD Usage,
    _In_ D3DMULTISAMPLE_TYPE MultiSample,
    _In_ DWORD MultisampleQuality,
    _In_ BOOLEAN Lockable,
    _In_ BOOLEAN Discard,
    _Out_ IDirect3DSurface9** Surface,
    _Inout_opt_ HANDLE* SharedHandle)
{
    D3DSURFACE_DESC Desc = {};
    D9ShareRequest Share;
    DWORD Levels = 0;
    HRESULT hr;

    if (SharedHandle != nullptr && DeviceType != D3DDEVTYPE_NULLREF)
    {
        if (!CanShare())
        {
            D9_TRACE_ONCE(L"this device cannot share surfaces");
            return D3DERR_INVALIDCALL;
        }
        if (MultiSample != D3DMULTISAMPLE_NONE)
        {
            D9_TRACE_ONCE(L"multisampled surfaces cannot be shared");
            return D3DERR_INVALIDCALL;
        }
    }
    if (D9IsDxtFormat(Format) && ((Width % 4) != 0 || (Height % 4) != 0))
        return D3DERR_INVALIDCALL;
    if (Width == 0 || Height == 0)
        return D3DERR_INVALIDCALL;
    if (FAILED(CheckSurfaceFormat(Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL), Format)))
    {
        D9_TRACE_ONCE(L"format %u cannot make this kind of surface", Format);
        return D3DERR_INVALIDCALL;
    }
    if ((Usage & D9SurfaceUsageShared) != 0 && (SharedHandle == nullptr || *SharedHandle != NULL))
        return D3DERR_INVALIDCALL;

    if ((Usage & D3DUSAGE_DEPTHSTENCIL) != 0)
        Lockable = !D9IsHiddenDepth(Format);
    if (MultiSample != D3DMULTISAMPLE_NONE && Lockable)
    {
        D9_TRACE_ONCE(L"multisampled surfaces cannot be lockable");
        return D3DERR_INVALIDCALL;
    }

    if (MultiSample != D3DMULTISAMPLE_NONE)
    {
        hr = Enum->CheckDeviceMultiSampleType(Adapter->Ordinal, DeviceType, Format,
                                              ImplicitChain->PresentParameters().Windowed, MultiSample, &Levels);
        if (FAILED(hr) || MultisampleQuality >= Levels)
        {
            D9_TRACE_ONCE(L"multisample type %u quality %lu is not supported", MultiSample, MultisampleQuality);
            return D3DERR_INVALIDCALL;
        }
    }
    if ((Usage & D3DUSAGE_RESTRICTED_CONTENT) != 0)
    {
        hr = CheckProtectedContent();
        if (FAILED(hr))
            return hr;
    }

    Desc.Format = Format;
    Desc.Type = D3DRTYPE_SURFACE;
    Desc.Usage = Usage & (D3DUSAGE_RENDERTARGET | D3DUSAGE_DEPTHSTENCIL | D9SurfaceUsageShared);
    Desc.Pool = D3DPOOL_DEFAULT;
    Desc.MultiSampleType = MultiSample;
    Desc.MultiSampleQuality = MultisampleQuality;
    Desc.Width = Width;
    Desc.Height = Height;
    D9StartShare(SharedHandle, Desc.Usage | D9ShareUsageModern | (Lockable ? D9ShareUsageLockable : 0), &Share);
    return AddSurface(&Desc, Lockable, Discard, &Share, SharedHandle, Surface);
}

HRESULT
D9Device::CreatePlainSurface(
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ D3DFORMAT Format,
    _In_ D3DPOOL Pool,
    _In_ DWORD Usage,
    _Out_ IDirect3DSurface9** Surface,
    _Inout_opt_ HANDLE* SharedHandle)
{
    D3DSURFACE_DESC Desc = {};
    D9ShareRequest Share;
    UINT64 Pitch;

    if (SharedHandle != nullptr)
    {
        if (!CanShare())
        {
            D9_TRACE_ONCE(L"this device cannot share surfaces");
            return D3DERR_INVALIDCALL;
        }
        if (Pool != D3DPOOL_DEFAULT && (Pool != D3DPOOL_SYSTEMMEM || *SharedHandle == NULL))
        {
            D9_TRACE_ONCE(L"CreateOffscreenPlainSurface: pool %u cannot share", Pool);
            return D3DERR_INVALIDCALL;
        }
    }
    if (Format == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;
    if (Pool != D3DPOOL_DEFAULT && Pool != D3DPOOL_SYSTEMMEM && Pool != D3DPOOL_SCRATCH)
    {
        D9_TRACE_ONCE(L"CreateOffscreenPlainSurface: pool %u is not allowed", Pool);
        return D3DERR_INVALIDCALL;
    }
    if (Pool == D3DPOOL_SCRATCH ? D9PixelStride(Format) == 0 : FAILED(CheckSurfaceFormat(0, Format)))
    {
        D9_TRACE_ONCE(L"CreateOffscreenPlainSurface: format %u is not supported", Format);
        return D3DERR_INVALIDCALL;
    }
    if (Format == D3DFMT_BINARYBUFFER && Height > 1)
        return D3DERR_INVALIDCALL;
    if (D9IsHiddenDepth(Format))
        return D3DERR_INVALIDCALL;
    if (D9IsDxtFormat(Format) && ((Width % 4) != 0 || (Height % 4) != 0))
        return D3DERR_INVALIDCALL;
    if (Width == 0 || Height == 0)
        return D3DERR_INVALIDCALL;
    if ((Usage & ~D9SurfaceUsageAllowed) != 0)
        return D3DERR_INVALIDCALL;
    if ((Usage & D9SurfaceUsageShared) != 0 && (SharedHandle == nullptr || *SharedHandle != NULL))
        return D3DERR_INVALIDCALL;

    if (Pool == D3DPOOL_SYSTEMMEM)
    {
        Pitch = D9MemoryPitch(Format, Width, SharedHandle != nullptr);
        if (Pitch > D9SurfaceMemoryLimit || Pitch * D9MemoryRows(Format, Height) > D9SurfaceMemoryLimit)
            return D3DERR_INVALIDCALL;
    }
    if (Pool != D3DPOOL_SCRATCH && (Usage & D3DUSAGE_RESTRICTED_CONTENT) != 0)
    {
        HRESULT hr = CheckProtectedContent();

        if (FAILED(hr))
            return hr;
    }

    Desc.Format = Format;
    Desc.Type = D3DRTYPE_SURFACE;
    Desc.Usage = Usage & D9SurfaceUsageShared;
    Desc.Pool = Pool;
    Desc.Width = Width;
    Desc.Height = Height;
    D9StartShare(Pool == D3DPOOL_SYSTEMMEM ? nullptr : SharedHandle,
                 Desc.Usage | D9ShareUsageLockable | D9ShareUsagePlain, &Share);
    if (Pool == D3DPOOL_SYSTEMMEM && SharedHandle != nullptr)
        Share.UserMemory = *SharedHandle;
    return AddSurface(&Desc, TRUE, FALSE, &Share, SharedHandle, Surface);
}

STDMETHODIMP
D9Device::CreateRenderTarget(
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ D3DFORMAT Format,
    _In_ D3DMULTISAMPLE_TYPE MultiSample,
    _In_ DWORD MultisampleQuality,
    _In_ BOOL Lockable,
    _Out_ IDirect3DSurface9** Surface,
    _Inout_opt_ HANDLE* SharedHandle)
{
    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    *Surface = nullptr;
    if (Format == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;
    return CreateTargetSurface(Width, Height, Format, D3DUSAGE_RENDERTARGET, MultiSample, MultisampleQuality,
                               Lockable != FALSE, FALSE, Surface, SharedHandle);
}

STDMETHODIMP
D9Device::CreateRenderTargetEx(
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ D3DFORMAT Format,
    _In_ D3DMULTISAMPLE_TYPE MultiSample,
    _In_ DWORD MultisampleQuality,
    _In_ BOOL Lockable,
    _Out_ IDirect3DSurface9** Surface,
    _Inout_opt_ HANDLE* SharedHandle,
    _In_ DWORD Usage)
{
    D9_DEVICE_LOCK();

    if ((Usage & ~D9SurfaceUsageAllowed) != 0)
    {
        D9_TRACE_ONCE(L"CreateRenderTargetEx: invalid usage 0x%08lX", Usage);
        return D3DERR_INVALIDCALL;
    }
    *Surface = nullptr;
    if (Format == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;
    return CreateTargetSurface(Width, Height, Format, Usage | D3DUSAGE_RENDERTARGET, MultiSample,
                               MultisampleQuality, Lockable != FALSE, FALSE, Surface, SharedHandle);
}

STDMETHODIMP
D9Device::CreateDepthStencilSurface(
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ D3DFORMAT Format,
    _In_ D3DMULTISAMPLE_TYPE MultiSample,
    _In_ DWORD MultisampleQuality,
    _In_ BOOL Discard,
    _Out_ IDirect3DSurface9** Surface,
    _Inout_opt_ HANDLE* SharedHandle)
{
    if (NotReset)
        return D3DERR_INVALIDCALL;
    return CreateDepthStencilSurfaceEx(Width, Height, Format, MultiSample, MultisampleQuality, Discard, Surface,
                                       SharedHandle, 0);
}

STDMETHODIMP
D9Device::CreateDepthStencilSurfaceEx(
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ D3DFORMAT Format,
    _In_ D3DMULTISAMPLE_TYPE MultiSample,
    _In_ DWORD MultisampleQuality,
    _In_ BOOL Discard,
    _Out_ IDirect3DSurface9** Surface,
    _Inout_opt_ HANDLE* SharedHandle,
    _In_ DWORD Usage)
{
    D9_DEVICE_LOCK();

    if ((Usage & ~D9SurfaceUsageAllowed) != 0)
    {
        D9_TRACE_ONCE(L"CreateDepthStencilSurfaceEx: invalid usage 0x%08lX", Usage);
        return D3DERR_INVALIDCALL;
    }
    *Surface = nullptr;
    if (Format == D3DFMT_UNKNOWN)
        return D3DERR_INVALIDCALL;

    /* Discarded depth contents can never be read back */
    if (Discard && !D9IsHiddenDepth(Format))
    {
        D9_TRACE_ONCE(L"a discardable depth stencil surface cannot be lockable");
        return D3DERR_INVALIDCALL;
    }
    return CreateTargetSurface(Width, Height, Format, Usage | D3DUSAGE_DEPTHSTENCIL, MultiSample,
                               MultisampleQuality, FALSE, Discard != FALSE, Surface, SharedHandle);
}

STDMETHODIMP
D9Device::CreateOffscreenPlainSurface(
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ D3DFORMAT Format,
    _In_ D3DPOOL Pool,
    _Out_ IDirect3DSurface9** Surface,
    _Inout_opt_ HANDLE* SharedHandle)
{
    if (NotReset)
        return D3DERR_INVALIDCALL;
    return CreateOffscreenPlainSurfaceEx(Width, Height, Format, Pool, Surface, SharedHandle, 0);
}

STDMETHODIMP
D9Device::CreateOffscreenPlainSurfaceEx(
    _In_ UINT Width,
    _In_ UINT Height,
    _In_ D3DFORMAT Format,
    _In_ D3DPOOL Pool,
    _Out_ IDirect3DSurface9** Surface,
    _Inout_opt_ HANDLE* SharedHandle,
    _In_ DWORD Usage)
{
    HRESULT hr;

    D9_DEVICE_LOCK();

    hr = CreatePlainSurface(Width, Height, Format, Pool, Usage, Surface, SharedHandle);
    if (FAILED(hr))
        *Surface = nullptr;
    return hr;
}

static constexpr DWORD D9BufferUsageAllowed = D3DUSAGE_WRITEONLY | D3DUSAGE_SOFTWAREPROCESSING | D3DUSAGE_DONOTCLIP |
                                              D3DUSAGE_POINTS | D3DUSAGE_RTPATCHES | D3DUSAGE_NPATCHES |
                                              D3DUSAGE_DYNAMIC | D3DUSAGE_RESTRICTED_CONTENT |
                                              D3DUSAGE_RESTRICT_SHARED_RESOURCE |
                                              D3DUSAGE_RESTRICT_SHARED_RESOURCE_DRIVER | D3DUSAGE_NONSECURE |
                                              D3DUSAGE_TEXTAPI;

static constexpr DWORD D9DevCapsVideoVertexBuffers = 0x02000000;
static constexpr DWORD D9DevCapsVideoIndexBuffers = 0x04000000;

/* Another spelling of the managed pool; the extended object accepts it and reports it back as given */
static constexpr D3DPOOL D9PoolManagedAlias = static_cast<D3DPOOL>(6);

static
UINT
D9VertexSize(
    _In_ DWORD Fvf)
{
    static const BYTE PositionBytes[] = { 0, 12, 16, 16, 20, 24, 28, 32 };
    UINT Size = PositionBytes[(Fvf & D3DFVF_XYZB5) >> 1];
    UINT Textures = (Fvf & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;

    if ((Fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZW)
        Size = 16;
    if ((Fvf & D3DFVF_NORMAL) != 0)
        Size += 12;
    if ((Fvf & D3DFVF_PSIZE) != 0)
        Size += 4;
    if ((Fvf & D3DFVF_DIFFUSE) != 0)
        Size += 4;
    if ((Fvf & D3DFVF_SPECULAR) != 0)
        Size += 4;

    /* Each set's coordinate count sits in two bits from bit 16; zero stands for two */
    for (UINT Set = 0; Set < Textures; Set++)
    {
        static const BYTE CoordBytes[] = { 8, 12, 16, 4 };

        Size += CoordBytes[(Fvf >> (16 + Set * 2)) & 3];
    }
    return Size;
}

D3DDDI_POOL
D9Device::BufferPlacement(
    _In_ BOOLEAN IsVertex,
    _In_ DWORD Usage,
    _In_ DWORD Fvf,
    _In_ D3DPOOL Pool) const
{
    DWORD DevCaps = Adapter->DriverCaps.DevCaps;
    BOOLEAN Software = (BehaviorFlags & D3DCREATE_SOFTWARE_VERTEXPROCESSING) != 0;
    BOOLEAN Transformed = IsVertex && (Fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW;

    if (Pool != D3DPOOL_DEFAULT)
        return D3DDDIPOOL_SYSTEMMEM;
    if ((DevCaps & (IsVertex ? D9DevCapsVideoVertexBuffers : D9DevCapsVideoIndexBuffers)) == 0)
        return D3DDDIPOOL_SYSTEMMEM;

    /* Clipped vertices go through the runtime's pipeline, which reads them from system memory */
    if (Software || (Usage & D3DUSAGE_SOFTWAREPROCESSING) != 0)
    {
        if (IsVertex ? !(Transformed && (Usage & D3DUSAGE_DONOTCLIP) != 0) : (Usage & D3DUSAGE_DONOTCLIP) == 0)
            return D3DDDIPOOL_SYSTEMMEM;
    }
    if ((Usage & D3DUSAGE_NPATCHES) != 0 && (DevCaps & D3DDEVCAPS_NPATCHES) == 0)
        return D3DDDIPOOL_SYSTEMMEM;
    return D3DDDIPOOL_VIDEOMEMORY;
}

template <class Buffer>
HRESULT
D9Device::AddBuffer(
    _In_ UINT Length,
    _In_ DWORD Usage,
    _In_ D3DFORMAT Format,
    _In_ DWORD Fvf,
    _In_ D3DPOOL Pool,
    _In_ D3DPOOL Placed,
    _Inout_opt_ HANDLE* SharedHandle,
    _Outptr_ Buffer** Made)
{
    D3DDDI_POOL Placement = BufferPlacement(Format == D3DFMT_VERTEXDATA, Usage, Fvf, Placed);
    D9ShareRequest Share;
    Buffer* Object;
    HRESULT hr;

    if (SharedHandle != nullptr)
    {
        if (Pool == D3DPOOL_DEFAULT && !CanShare())
            return D3DERR_INVALIDCALL;
        if (Placement != D3DDDIPOOL_VIDEOMEMORY)
        {
            D9_TRACE_ONCE(L"the driver cannot share a buffer it keeps in system memory");
            return D3DERR_NOTAVAILABLE;
        }
        if (Pool != D3DPOOL_DEFAULT)
            return D3DERR_INVALIDCALL;
    }
    D9StartShare(SharedHandle, Usage | D9ShareUsageLockable, &Share);
    if ((Usage & D3DUSAGE_RESTRICTED_CONTENT) != 0)
    {
        hr = CheckProtectedContent();
        if (FAILED(hr))
            return hr;
    }
    if (Share.Mode != D9ShareMode::None && (Usage & D3DUSAGE_RESTRICT_SHARED_RESOURCE_DRIVER) != 0)
    {
        hr = CheckDriverRestriction();
        if (FAILED(hr))
            return hr;
    }

    Object = new (std::nothrow) Buffer(this, Length, Usage, Format, Fvf, Pool);
    if (Object == nullptr)
        return E_OUTOFMEMORY;

    hr = Object->Create(Placement, &Share);
    if (FAILED(hr) && Placement != D3DDDIPOOL_SYSTEMMEM && hr != D3DERR_OUTOFVIDEOMEMORY &&
        Share.Mode == D9ShareMode::None)
    {
        delete Object;
        Object = new (std::nothrow) Buffer(this, Length, Usage, Format, Fvf, Pool);
        if (Object == nullptr)
            return E_OUTOFMEMORY;
        hr = Object->Create(D3DDDIPOOL_SYSTEMMEM);
    }
    if (FAILED(hr))
    {
        D9Trace(L"a buffer of %u bytes could not be made (0x%08lX)", Length, hr);
        delete Object;
        return hr;
    }
    if (Share.Mode == D9ShareMode::Create)
        *SharedHandle = reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(Object->ShareHandle()));
    Object->AddRef();
    *Made = Object;
    return S_OK;
}

STDMETHODIMP
D9Device::CreateVertexBuffer(
    _In_ UINT Length,
    _In_ DWORD Usage,
    _In_ DWORD FVF,
    _In_ D3DPOOL Pool,
    _Out_ IDirect3DVertexBuffer9** VertexBuffer,
    _Inout_opt_ HANDLE* SharedHandle)
{
    D9VertexBuffer* Made = nullptr;
    HRESULT hr;

    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    D3DPOOL Placed = Pool == D9PoolManagedAlias ? D3DPOOL_MANAGED : Pool;

    if (Pool == D3DPOOL_MANAGED && Enum->IsExtended())
    {
        D9_TRACE_ONCE(L"CreateVertexBuffer: the extended object has no managed pool");
        return D3DERR_INVALIDCALL;
    }
    if (SharedHandle == nullptr)
        *VertexBuffer = nullptr;
    if ((Usage & ~D9BufferUsageAllowed) != 0)
    {
        D9_TRACE_ONCE(L"CreateVertexBuffer: invalid usage 0x%08lX", Usage);
        return D3DERR_INVALIDCALL;
    }

    *VertexBuffer = nullptr;
    if (Length == 0 || Placed > D3DPOOL_SYSTEMMEM)
        return D3DERR_INVALIDCALL;
    if ((Usage & D3DUSAGE_SOFTWAREPROCESSING) != 0 &&
        (BehaviorFlags & (D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MIXED_VERTEXPROCESSING)) == 0)
    {
        D9_TRACE_ONCE(L"CreateVertexBuffer: software processing needs a mixed or software device");
        return D3DERR_INVALIDCALL;
    }
    if ((Usage & D3DUSAGE_DYNAMIC) != 0 && Placed == D3DPOOL_MANAGED)
        return D3DERR_INVALIDCALL;
    if ((Usage & D9SurfaceUsageShared) != 0 && (SharedHandle == nullptr || *SharedHandle != NULL))
        return D3DERR_INVALIDCALL;
    if (FVF != 0 && Length < D9VertexSize(FVF))
    {
        D9_TRACE_ONCE(L"CreateVertexBuffer: %u bytes do not hold one vertex", Length);
        return D3DERR_INVALIDCALL;
    }

    hr = AddBuffer(Length, Usage, D3DFMT_VERTEXDATA, FVF, Enum->IsExtended() ? Pool : Placed, Placed, SharedHandle,
                   &Made);
    if (SUCCEEDED(hr))
        *VertexBuffer = Made;
    return hr;
}

STDMETHODIMP
D9Device::CreateIndexBuffer(
    _In_ UINT Length,
    _In_ DWORD Usage,
    _In_ D3DFORMAT Format,
    _In_ D3DPOOL Pool,
    _Out_ IDirect3DIndexBuffer9** IndexBuffer,
    _Inout_opt_ HANDLE* SharedHandle)
{
    D3DPOOL Placed = Pool == D9PoolManagedAlias ? D3DPOOL_MANAGED : Pool;
    D9IndexBuffer* Made = nullptr;
    HRESULT hr;

    D9_DEVICE_LOCK();

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (SharedHandle == nullptr)
        *IndexBuffer = nullptr;
    if ((Usage & ~D9BufferUsageAllowed) != 0)
    {
        D9_TRACE_ONCE(L"CreateIndexBuffer: invalid usage 0x%08lX", Usage);
        return D3DERR_INVALIDCALL;
    }
    if (Pool == D3DPOOL_MANAGED && Enum->IsExtended())
    {
        D9_TRACE_ONCE(L"CreateIndexBuffer: the extended object has no managed pool");
        return D3DERR_INVALIDCALL;
    }

    *IndexBuffer = nullptr;
    if ((Format != D3DFMT_INDEX16 && Format != D3DFMT_INDEX32) || Length < (Format == D3DFMT_INDEX16 ? 2U : 4U))
        return D3DERR_INVALIDCALL;
    if (Placed > D3DPOOL_SYSTEMMEM)
        return D3DERR_INVALIDCALL;
    if ((Usage & D3DUSAGE_SOFTWAREPROCESSING) != 0 &&
        (BehaviorFlags & (D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_MIXED_VERTEXPROCESSING)) == 0)
    {
        D9_TRACE_ONCE(L"CreateIndexBuffer: software processing needs a mixed or software device");
        return D3DERR_INVALIDCALL;
    }
    if ((Usage & D3DUSAGE_DYNAMIC) != 0 && Placed == D3DPOOL_MANAGED)
        return D3DERR_INVALIDCALL;
    if ((Usage & D9SurfaceUsageShared) != 0 && (SharedHandle == nullptr || *SharedHandle != NULL))
        return D3DERR_INVALIDCALL;

    hr = AddBuffer(Length, Usage, Format, 0, Enum->IsExtended() ? Pool : Placed, Placed, SharedHandle, &Made);
    if (SUCCEEDED(hr))
        *IndexBuffer = Made;
    return hr;
}

STDMETHODIMP
D9Device::GetFrontBufferData(
    _In_ UINT SwapChain,
    _Out_ IDirect3DSurface9* DestSurface)
{
    D9_DEVICE_LOCK();

    if (NotReset || SwapChain != 0)
        return D3DERR_INVALIDCALL;
    return ImplicitChain->GetFrontBufferData(DestSurface);
}

STDMETHODIMP
D9Device::SetRenderTarget(
    _In_ DWORD RenderTargetIndex,
    _In_opt_ IDirect3DSurface9* RenderTarget)
{
    D9_DEVICE_LOCK();
    D9Surface* Next = static_cast<D9Surface*>(RenderTarget);
    D9Surface* Previous;

    if (NotReset || (RenderTargetIndex == 0 && Next == nullptr) || RenderTargetIndex >= Caps.NumSimultaneousRTs)
        return D3DERR_INVALIDCALL;
    if (Next != nullptr)
    {
        if (Next->Owner() != this || (Next->Describe().Usage & D3DUSAGE_RENDERTARGET) == 0)
            return D3DERR_INVALIDCALL;
        for (UINT Index = 0; Index < Caps.NumSimultaneousRTs; Index++)
        {
            if (Index != RenderTargetIndex && RenderTargets[Index] == Next)
                return D3DERR_INVALIDCALL;
        }
    }

    AcquireWriteAccess(Next);
    Previous = RenderTargets[RenderTargetIndex];
    if (Next != Previous)
    {
        BOOLEAN WasPinned = TargetPinned[RenderTargetIndex];

        if (Next != nullptr)
            Next->Pin();
        RenderTargets[RenderTargetIndex] = Next;
        TargetPinned[RenderTargetIndex] = Next != nullptr;
        if (WasPinned)
            Previous->Unpin();
    }
    TargetsDirty |= 1UL << RenderTargetIndex;
    if (RenderTargetIndex == 0)
    {
        const D3DSURFACE_DESC& Desc = Next->Describe();

        CurrentViewport.X = 0;
        CurrentViewport.Y = 0;
        CurrentViewport.Width = Desc.Width;
        CurrentViewport.Height = Desc.Height;
        if (Switch.HasVertexConverter)
            VertexShaders.SetViewportSize(CurrentViewport.Width, CurrentViewport.Height);
        CurrentViewport.MinZ = 0.0f;
        CurrentViewport.MaxZ = 1.0f;
        SetRect(&ScissorRect, 0, 0, Desc.Width, Desc.Height);
        ViewportPending = TRUE;
    }
    return S_OK;
}

STDMETHODIMP
D9Device::SetDepthStencilSurface(
    _In_opt_ IDirect3DSurface9* NewZStencil)
{
    D9_DEVICE_LOCK();
    D9Surface* Next = static_cast<D9Surface*>(NewZStencil);
    D9Surface* Previous = DepthStencil;
    BOOLEAN WasPinned = DepthPinned;

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (Next != nullptr && (Next->Owner() != this || (Next->Describe().Usage & D3DUSAGE_DEPTHSTENCIL) == 0))
        return D3DERR_INVALIDCALL;
    if (Next != Previous)
    {
        if (Next != nullptr)
            Next->Pin();
        DepthStencil = Next;
        DepthPinned = Next != nullptr;
        if (WasPinned)
            Previous->Unpin();
    }
    DepthDirty = TRUE;
    return S_OK;
}

STDMETHODIMP
D9Device::BeginScene()
{
    D9_DEVICE_LOCK();
    D3DDDIARG_RENDERSTATE Capture = {};

    if (NotReset || InScene)
        return D3DERR_INVALIDCALL;

    /* The driver hears of a scene through the scene capture state */
    Capture.State = D3DDDIRS_SCENECAPTURE;
    Capture.Value = TRUE;
    DdiRenderState(&Capture);
    InScene = TRUE;
    MarkSceneState();
    return S_OK;
}

STDMETHODIMP
D9Device::EndScene()
{
    D9_DEVICE_LOCK();
    D3DDDIARG_RENDERSTATE Capture = {};

    if (NotReset || !InScene)
        return D3DERR_INVALIDCALL;

    InScene = FALSE;
    Capture.State = D3DDDIRS_SCENECAPTURE;
    Capture.Value = FALSE;
    DdiRenderState(&Capture);
    return S_OK;
}

STDMETHODIMP
D9Device::ValidateDevice(
    _In_opt_ DWORD* NumPasses)
{
    D9_DEVICE_LOCK();
    D3DDDIARG_VALIDATETEXTURESTAGESTATE Args = {};
    HRESULT hr;

    if (NotReset)
        return D3DERR_INVALIDCALL;
    if (NumPasses == nullptr)
        return D3DERR_INVALIDCALL;

    if ((DrawDirty & D9DrawTextures) != 0)
        FlushTextures();
    SendTargets();
    DrainBatch();
    if (DeviceFunctions.pfnValidateDevice == nullptr)
    {
        *NumPasses = 1;
        return D3D_OK;
    }
    hr = DeviceFunctions.pfnValidateDevice(DriverDevice, &Args);
    if (FAILED(hr))
        return hr;
    *NumPasses = Args.NumPasses;
    return D3D_OK;
}

STDMETHODIMP
D9Device::DrawRectPatch(
    _In_ UINT Handle,
    _In_opt_ const float* NumSegs,
    _In_opt_ const D3DRECTPATCH_INFO* RectPatchInfo)
{
    RX_UNIMPLEMENTED();
    return D3DERR_INVALIDCALL;
}

STDMETHODIMP
D9Device::DrawTriPatch(
    _In_ UINT Handle,
    _In_opt_ const float* NumSegs,
    _In_opt_ const D3DTRIPATCH_INFO* TriPatchInfo)
{
    RX_UNIMPLEMENTED();
    return D3DERR_INVALIDCALL;
}

STDMETHODIMP
D9Device::DeletePatch(
    _In_ UINT Handle)
{
    RX_UNIMPLEMENTED();
    return D3DERR_INVALIDCALL;
}

STDMETHODIMP
D9Device::ComposeRects(
    _In_opt_ IDirect3DSurface9* Src,
    _In_opt_ IDirect3DSurface9* Dst,
    _In_opt_ IDirect3DVertexBuffer9* SrcRectDescs,
    _In_ UINT NumRects,
    _In_opt_ IDirect3DVertexBuffer9* DstRectDescs,
    _In_ D3DCOMPOSERECTSOP Operation,
    _In_ INT OffsetX,
    _In_ INT OffsetY)
{
    RX_UNIMPLEMENTED();
    return D3DERR_INVALIDCALL;
}

