/*
 * PROJECT:     ReactOS Desktop Window Manager
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Direct3D 11 shared-surface compositor
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif193@gmail.com>
 * COPYRIGHT:   Copyright 2026 Earzu Chan
 */

#include <ntstatus.h>
#define WIN32_NO_STATUS
#define PSAPI_VERSION 2
#include <windows.h>
#include <d3d11.h>
#include <d3d11_4.h>
#include <dxgi1_4.h>
#include <d3dkmthk.h>
#include <d3dcompiler.h>
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

#include "gpud3d.h"
#include "gpud3d_internal.h"
#include "gpuprepare.h"
#include <libernt/displayscale.h>
#include "gpulayout.h"
#include "compinfo.h"
#include "gpud3dshader.h"
#include "animation.h"
#include "gpugeometry.h"
#include "backdrop.h"
#include "chrome.h"
#include "windowshape.h"
#include "kawase.h"
#include "gpublurdamage.h"
#include "outputchain.h"
#include "gpuscenecache.h"
#include "gpuquery.h"
#include "visualtree.h"

extern "C" {
#include "presenttrace.h"
#include "dxsurface.h"
#include "framebuttons.h"
#include "shadowtables.h"
#include "windowthread.h"
}
#include <dwmoverlay.h>


/* Shared surfaces stay on the adapter that owns the output. GDI sections
 * supply newly painted pixels when the driver has no shareable GDI surface;
 * all composition, filtering and presentation still execute on that adapter. */
static void StartPipelineHelpers(IDXGIAdapter *Adapter);
static void StopPipelineHelpers(void);

namespace
{
template<class T> void Release(T *&Object)
{
    if (Object != NULL)
    {
        Object->Release();
        Object = NULL;
    }
}

typedef DwmGpuTexture Texture;
typedef DwmGpuConstants Constants;
typedef DwmGpuShader Shader;

const Shader Solid = DwmShaderSolid;
const Shader Copy = DwmShaderCopy;
const Shader Filter = DwmShaderFilter;
const Shader Shadow = DwmShaderShadow;
const Shader BlurCopy = DwmShaderBlurCopy;
const Shader PointerSprite = DwmShaderPointerSprite;
const Shader Visual = DwmShaderVisual;
const ULONG ShaderCount = DwmShaderCount;

enum BlendMode
{
    BlendNone,
    BlendAlpha,
    BlendPremultiplied,
    BlendInvert,
    BlendModeCount
};

struct Surface
{
    Texture Image;
    ID3D11Texture2D *SharedSource;
    ULONG SurfaceId, Share, Generation, LastFrame;
    ULONGLONG UpdateId;
    BOOL Client;

    void Reset()
    {
        Image.Reset();
        Release(SharedSource);
    }
};

struct StableWindow
{
    ULONG SurfaceId;
    ULONG LastFrame;
    DWM_WIN Window;
    BOOL Valid;
};

struct AnimSnapshot
{
    ULONG SurfaceId;
    ULONG AnimFlags;
    ULONG LastFrame;
    DWM_WIN StartWindow;
    Texture Start;
    BOOL StartValid;
    DWM_WIN EndWindow;
    Texture End;
    ULONG EndGeneration;
    ULONGLONG EndBaseUpdateId;
    ULONGLONG EndDxUpdateId;
    BOOL EndValid, EndMissed;
    BOOL Used;

    void Reset()
    {
        Start.Reset();
        End.Reset();
        StartValid = EndValid = Used = FALSE;
        SurfaceId = AnimFlags = LastFrame = EndGeneration = 0;
        EndBaseUpdateId = EndDxUpdateId = 0;
    }
};

struct ClientSource
{
    ID3D11Texture2D *Resource;
    Texture Sampled; /* views Resource for a retained frame; owns no resource */
    ULONG SurfaceId, Share, LastFrame;

    void Reset()
    {
        Release(Sampled.View);
        Release(Resource);
        ZeroMemory(this, sizeof(*this));
    }
};

struct ShownParts
{
    RECT Parts[4];
    ULONG Count;
};

struct BlurTarget
{
    Texture Horizontal, Result;
    DWM_WIN Owner;
    RECT Bounds;
    ShownParts Shown;
    ULONG Stale; /* parts of Shown to filter again */
    LONG Width, Height; /* filtered texels in Result */
    ULONG Radius, Call, Frame;
    ULONG ValidFrame; /* last frame whose lower scene the result matches */
    ULONGLONG OwnerBase, OwnerClient; /* owner publications a later capture saw */
    ULONGLONG LastUse;
    BOOL Valid, Pinned;

    void Reset()
    {
        Horizontal.Reset();
        Result.Reset();
        Valid = FALSE;
    }
};

struct ConstantBuffer
{
    ID3D11Buffer *Resource;
    ConstantBuffer *Next;
};

struct DCompGpuSurface
{
    ULONGLONG Token;
    ULONGLONG UpdateId;
    ULONG Share, Generation, LastFrame;
    ID3D11Texture2D *Resource;
    ID3D11ShaderResourceView *View;
    LONG Width, Height;
    DXGI_FORMAT Format;
    BOOL Foreign;
    BOOL Retained;
    BOOL Used;

    void Reset()
    {
        Release(View);
        Release(Resource);
        Token = 0;
        UpdateId = 0;
        Share = Generation = LastFrame = 0;
        Width = Height = 0;
        Format = DXGI_FORMAT_UNKNOWN;
        Foreign = FALSE;
        Retained = FALSE;
        Used = FALSE;
    }
};

struct LayerFrame
{
    Texture Scratch;
    RECT Bounds;
};

/* A monitor other than the primary one, composed from its part of the canvas. */
struct ExtraOutput
{
    HWND Window;
    /* A monitor of another adapter: a device of that adapter presents it, from a copy in system memory */
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    ID3D11Texture2D *Staging;
    IDXGISwapChain1 *SwapChain;
    ID3D11Texture2D *BackBuffer;
    RECT Rect;
    /* A monitor scans out Width by Height; one that is rotated shows its part of the canvas turned, and a duplicated
     * one that lacks the size of that part shows it scaled into Picture */
    LONG Width, Height;
    ULONG Turn; /* DMDO_ value */
    RECTL Picture;
    Texture Part, Scaled;
    WCHAR DisplayName[CCHDEVICENAME];
    ULONG PresentedBuffers;
    DWM_OUTPUT_HISTORY History;
    BOOL Registered;
};

struct MissedPublication
{
    ULONG Generation, Frame;
};

/* What a pipeline is made of on one device */
struct PipelineObjects
{
    ID3D11VertexShader *VertexShader, *VisualVertexShader, *LayerVertexShader;
    ID3D11PixelShader *PixelShaders[ShaderCount];
    ID3D11SamplerState *Sampler, *PointSampler;
    ID3D11BlendState *Blend, *PremultipliedBlend, *InvertBlend;
    ID3D11RasterizerState *Rasterizer;
};

const LONG PipelineCount = 38;

struct Compositor : PipelineObjects
{
    HMODULE Runtime, Dxgi, Compiler, TraceProvider;
    HWND Window;
    IDXGIAdapter1 *PreparedAdapter;
    DWM_GPU_PREPARE Prepare;
    /* The primary monitor's part of the canvas, which Window, SwapChain and BackBuffer show. */
    RECT OutputRect;
    ULONG OutputTurn; /* DMDO_ value: BackBuffer shows the part turned, by way of OutputPart and OutputTurned */
    Texture OutputPart, OutputTurned;
    WCHAR OutputDevice[CCHDEVICENAME];
    ExtraOutput Extras[DWM_MAX_GPU_OUTPUTS - 1];
    ULONG ExtraCount;
    BOOL Registered, Active, FrameValid, WorkPending, Software;
    LONG Width, Height;
    char Renderer[160];
    LUID AdapterLuid;
    LUID OutputAdapterLuid;
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    IDXGISwapChain1 *SwapChain;
    /* The main display's adapter presents the canvas that Device composes, from a copy in system memory */
    IDXGIAdapter1 *ScanoutAdapter;
    ID3D11Device *ScanoutDevice;
    ID3D11DeviceContext *ScanoutContext;
    ID3D11Texture2D *ScanoutStaging;
    /* Opaque, unobstructed clients the display scans out above the output
     * instead of DWM drawing them. */
    IDwmOverlaySwapChain *OverlayChain;
    struct OverlayPlane
    {
        const DWM_WIN *Window;
        ULONG SurfaceId;
        RECT Client;
        ID3D11Texture2D *Resource;
        Texture *Image;
    } Overlays[DWM_MAX_OVERLAY_PLANES];
    ULONG OverlayCount;
    RECT PreviousOverlays[DWM_MAX_OVERLAY_PLANES];
    ULONG PreviousOverlayCount;
    ULONG OverlayFailures;
    ConstantBuffer *ConstantsHead, *ConstantsTail, *NextConstants;
    BYTE Drawn[ShaderCount][BlendModeCount][2]; /* pipelines that drew on this device */
    ULONG LatePipelines;
    LONG PipelinesDrawn;
    ID3D11Query *Completion, *ClientCopies;
    ID3D11Fence *CompletionFence;
    ID3D11DeviceContext4 *FenceContext;
    HANDLE FenceEvent;
    UINT64 FenceValue;
    /* ClientCopies fences the copies Begin makes of new client publications.
     * A copy made after that fence cannot be released early. */
    BOOL CopyingClients, ClientCopiesFenced, ClientCopiesUnfenced;
    BOOL PixelsPending;
    MissedPublication Missed[DWM_MAX_SURFACES][2];
    Texture Canvas, Backdrop, PointerImage, PointerInvert, EmptyTexture, ShadowImages[DWM_SHADOW_TABLES];
    DWM_SHADOW_USE ShadowUses[DWM_SHADOW_TABLES];
    ID3D11Texture2D *BackBuffer, *Mirror;
    Surface Surfaces[DWM_MAX_WINDOWS * 2];
    ClientSource ClientSources[DWM_MAX_WINDOWS * 2];
    DCompGpuSurface DCompSurfaces[256];
    StableWindow StableWindows[DWM_MAX_WINDOWS];
    AnimSnapshot AnimSnapshots[16];
    BOOL CapturingSnapshot;
    RECT ReadScene;
    DWM_SURFACE_VIEW SurfaceView;
    LayerFrame Layers[4];
    ULONG LayerDepth;
    FLOAT VisualHostBounds[4];
    FLOAT VisualHostCornerRadius;
    BlurTarget Blurs[8];
    Texture FilterLevels[4];
    DWM_GPU_SCENE_CACHE Scene;
    ULONG LowerChanges[DWM_MAX_WINDOWS];
    /* The window redraws its material from last frame's filtered capture. */
    BOOL CachedCapture[DWM_MAX_WINDOWS];
    BOOL StaleCapture[DWM_MAX_WINDOWS];
    DWM_WIN BlurOwner;
    ULONGLONG BlurOwnerBase, BlurOwnerClient;
    BOOL BlurOwnerValid;
    ULONG BlurCall, Frame, PresentedBuffers;
    /* Clip is the canvas region this frame draws, its Repair grown over the
     * captures it touches; Draw bounds it. The back buffer also lacks the
     * repairs in History. */
    RECT Draw;
    DWM_REPAIR_SET Clip, Repair, CaptureRepair;
    DWM_OUTPUT_HISTORY History;
    ULONGLONG BlurUse, Filtered, Reused;
    /* An opaque client layer hides everything the frame draws beneath it.
     * Until that layer is drawn, canvas draws skip its rectangle. */
    RECT Occluder;
    ULONG OccluderIndex, WindowIndex;
    BOOL OccluderActive, OccluderBase, SceneCurrent;
};

Compositor State;

BOOL Result(HRESULT Status, const char *Operation)
{
    if (SUCCEEDED(Status))
        return TRUE;
    char Message[192];
    _snprintf(Message, sizeof(Message), "DWM: Direct3D %s failed 0x%08lx\n", Operation, (ULONG)Status);
    Message[sizeof(Message) - 1] = 0;
    DwmGpuLog(Message);
    return FALSE;
}

void UnbindTextures()
{
    ID3D11ShaderResourceView *Empty[3] = {NULL, NULL, NULL};
    State.Context->PSSetShaderResources(0, ARRAYSIZE(Empty), Empty);
    State.Context->OMSetRenderTargets(0, NULL, NULL);
}

BOOL CreateDeviceTexture(ID3D11Device *Device, Texture &Image, LONG Width, LONG Height, BOOL RenderTarget,
                         const BYTE *Pixels, ULONG Pitch, DXGI_FORMAT Format)
{
    Image.Reset();
    D3D11_TEXTURE2D_DESC Desc = {};
    Desc.Width = Width;
    Desc.Height = Height;
    Desc.MipLevels = Desc.ArraySize = Desc.SampleDesc.Count = 1;
    Desc.Format = Format;
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (RenderTarget ? D3D11_BIND_RENDER_TARGET : 0);
    D3D11_SUBRESOURCE_DATA Initial = {Pixels, Pitch, 0};
    if (!Result(Device->CreateTexture2D(&Desc, Pixels ? &Initial : NULL, &Image.Resource), "CreateTexture2D") ||
        !Result(Device->CreateShaderResourceView(Image.Resource, NULL, &Image.View), "CreateShaderResourceView") ||
        (RenderTarget && !Result(Device->CreateRenderTargetView(Image.Resource, NULL, &Image.Target), "CreateRenderTargetView")))
    {
        Image.Reset();
        return FALSE;
    }
    Image.Width = Width;
    Image.Height = Height;
    Image.Format = Format;
    return TRUE;
}

BOOL CreateTexture(Texture &Image, LONG Width, LONG Height, BOOL RenderTarget,
                   const BYTE *Pixels = NULL, ULONG Pitch = 0, DXGI_FORMAT Format = DXGI_FORMAT_B8G8R8A8_UNORM)
{
    return CreateDeviceTexture(State.Device, Image, Width, Height, RenderTarget, Pixels, Pitch, Format);
}

BOOL EnsureTexture(Texture &Image, LONG Width, LONG Height, BOOL RenderTarget,
                     DXGI_FORMAT Format = DXGI_FORMAT_B8G8R8A8_UNORM)
{
    if (Image.Resource != NULL && Image.Width == Width && Image.Height == Height && Image.Format == Format)
        return TRUE;
    DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_BO_CREATE);
    BOOL Created = CreateTexture(Image, Width, Height, RenderTarget, NULL, 0, Format);
    DptEnd(&g_DwmPresentTrace, Trace, Created, Created ? (ULONGLONG)Width * Height * 4 : 0);
    return Created;
}

/* Blur scratch textures grow in 64-pixel steps and are reused while large
 * enough, so a capture whose size changes as a window moves or is clipped
 * by the screen edge does not allocate each frame. */
BOOL EnsureScratch(Texture &Image, LONG Width, LONG Height, BOOL RenderTarget)
{
    LONG AlignedWidth = (Width + 63) & ~63, AlignedHeight = (Height + 63) & ~63;
    if (Image.Resource != NULL && Image.Width >= Width && Image.Height >= Height &&
        (ULONGLONG)Image.Width * Image.Height <= 2ull * AlignedWidth * AlignedHeight)
        return TRUE;
    return EnsureTexture(Image, AlignedWidth, AlignedHeight, RenderTarget);
}

/* Maps the quad to Region of Image and samples no texel outside it. */
void SetSampleRegion(Constants &Data, const Texture &Image, const RECT &Region)
{
    Data.SampleOrigin[0] = (FLOAT)Region.left / Image.Width;
    Data.SampleOrigin[1] = (FLOAT)Region.top / Image.Height;
    Data.SampleOrigin[2] = (Region.left + 0.5f) / Image.Width;
    Data.SampleOrigin[3] = (Region.top + 0.5f) / Image.Height;
    Data.SampleExtent[0] = (FLOAT)(Region.right - Region.left) / Image.Width;
    Data.SampleExtent[1] = (FLOAT)(Region.bottom - Region.top) / Image.Height;
    Data.SampleExtent[2] = (Region.right - 0.5f) / Image.Width;
    Data.SampleExtent[3] = (Region.bottom - 0.5f) / Image.Height;
}

/* Samples only the Width x Height texels at the origin of Image. */
void SetSampleExtent(Constants &Data, const Texture &Image, LONG Width, LONG Height)
{
    RECT Region = {0, 0, Width, Height};
    SetSampleRegion(Data, Image, Region);
}

/* Returns the parts of Clip outside the active occluder, at most four. */
ULONG SplitAroundOccluder(const Texture &Target, const RECT &Clip, RECT Parts[4])
{
    RECT Hidden;
    ULONG Count = 0;

    if (!State.OccluderActive || &Target != &State.Canvas ||
        !IntersectRect(&Hidden, &Clip, &State.Occluder))
    {
        Parts[0] = Clip;
        return 1;
    }
    if (Hidden.top > Clip.top)
        SetRect(&Parts[Count++], Clip.left, Clip.top, Clip.right, Hidden.top);
    if (Hidden.bottom < Clip.bottom)
        SetRect(&Parts[Count++], Clip.left, Hidden.bottom, Clip.right, Clip.bottom);
    if (Hidden.left > Clip.left)
        SetRect(&Parts[Count++], Clip.left, Hidden.top, Hidden.left, Hidden.bottom);
    if (Hidden.right < Clip.right)
        SetRect(&Parts[Count++], Hidden.right, Hidden.top, Clip.right, Hidden.bottom);
    return Count;
}

/* The general layer shaders evaluate every option per pixel, which a
 * software rasterizer pays for in full; a layer that uses none of them
 * draws with the variant that leaves them out. */
/* How the client shows its frame: turned, in its own size, or from another color space. */
static void SetPresentation(Constants &Data, const DWM_WIN *Window)
{
    ULONG Turns = Window->DxRotation > DWM_DX_ROTATION_IDENTITY ? Window->DxRotation - DWM_DX_ROTATION_IDENTITY : 0;
    ULONG Width = Turns & 1 ? Window->DxSourceHeight : Window->DxSourceWidth;
    ULONG Height = Turns & 1 ? Window->DxSourceWidth : Window->DxSourceHeight;

    assert(Window->DxRotation <= DWM_DX_ROTATION_270);
    Data.Presentation[0] = (FLOAT)Turns;
    if ((Window->LayerFlags & DWM_WINDOW_DX_UNSCALED) && Width != 0 && Height != 0)
    {
        Data.Presentation[1] = 1.0f;
        Data.Presentation[2] = (FLOAT)Window->DxDrawWidth / Width;
        Data.Presentation[3] = (FLOAT)Window->DxDrawHeight / Height;
    }
    if (Window->DxFormat == DWM_DX_FORMAT_R16G16B16A16_FLOAT)
        return;
    switch (Window->DxColorSpace)
    {
        case DXGI_COLOR_SPACE_RGB_STUDIO_G22_NONE_P2020:
        case DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P2020:
            Data.ColorSpace[2] = 1.0f;
            break;
        case DXGI_COLOR_SPACE_RGB_STUDIO_G24_NONE_P709:
        case DXGI_COLOR_SPACE_RGB_STUDIO_G24_NONE_P2020:
            Data.ColorSpace[2] = 2.0f;
            break;
        case DXGI_COLOR_SPACE_RGB_STUDIO_G2084_NONE_P2020:
        case DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020:
            Data.ColorSpace[2] = 3.0f;
            break;
    }
    if (Data.ColorSpace[2] != 0 && Window->DxColorSpace != DXGI_COLOR_SPACE_RGB_STUDIO_G24_NONE_P709)
        Data.ColorSpace[3] = 1.0f;
    if (Window->DxColorSpace != DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709 &&
        Window->DxColorSpace != DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P2020 &&
        Window->DxColorSpace != DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020)
    {
        BOOL Deep = Window->DxFormat == DWM_DX_FORMAT_R10G10B10A2_UNORM;
        Data.ColorSpace[0] = Deep ? 64.0f / 1023.0f : 16.0f / 255.0f;
        Data.ColorSpace[1] = Deep ? 1023.0f / 876.0f : 255.0f / 219.0f;
    }
}

static Shader PlainVariant(Shader Program, const Constants &Data)
{
    if (Data.SourceScale[0] != 0 || Data.SourceScale[1] != 0 ||
        Data.SourceScale[2] != 0 || Data.SourceScale[3] != 0 ||
        Data.Presentation[0] != 0 || Data.Presentation[1] != 0 || Data.ColorSpace[1] != 0 || Data.ColorSpace[2] != 0)
        return Program;
    if (Program == DwmShaderCopy)
        return DwmShaderCopyPlain;
    if (Program == DwmShaderFilter && Data.Flags[0] == 0)
        return DwmShaderFilterInner;
    if (Program == DwmShaderWindow && Data.Flags[0] == 0 && Data.Flags[2] == 0 && Data.Flags[3] == 0 &&
        Data.Extra[2] == 0 && Data.Extra[3] == 0)
        return DwmShaderWindowPlain;
    if (Program == DwmShaderWindow && Data.Extra[3] != 0 && Data.Flags[3] == 0 && Data.SourceSize[3] == 0)
        return DwmShaderPictureLayer;
    /* Only the blurred picture itself, inside a shape without round corners */
    if (Program == DwmShaderBackdrop && Data.Extra[0] == 0 && Data.Extra[1] == 1 && Data.Extra[2] == 0 &&
        Data.Extra[3] == 1 && Data.Brush[3] == 0 && Data.SourceSize[3] == 0 &&
        Data.Rectangle[0] >= Data.ClientRect[0] - Data.ClientRect[2] &&
        Data.Rectangle[1] >= Data.ClientRect[1] - Data.ClientRect[3] &&
        Data.Rectangle[2] <= Data.ClientRect[0] + Data.ClientRect[2] &&
        Data.Rectangle[3] <= Data.ClientRect[1] + Data.ClientRect[3])
        return DwmShaderBackdropPlain;
    return Program;
}

static void
BindPipeline(ID3D11DeviceContext *Context, const PipelineObjects &Objects, Shader Vertex, Shader Program, BlendMode Blend,
             BOOL Exact, ID3D11RenderTargetView *Target, LONG Width, LONG Height, ID3D11Buffer *Values,
             ID3D11ShaderResourceView *const *Views)
{
    D3D11_VIEWPORT Viewport = {0, 0, (FLOAT)Width, (FLOAT)Height, 0, 1};
    ID3D11BlendState *const Blends[] = {NULL, Objects.Blend, Objects.PremultipliedBlend, Objects.InvertBlend};
    static_assert(BlendNone == 0 && BlendAlpha == 1 && BlendPremultiplied == 2 && BlendInvert == 3 && BlendModeCount == 4,
                  "one blend state per mode");
    ID3D11SamplerState *Samplers[2] = {Exact ? Objects.PointSampler : Objects.Sampler, Objects.PointSampler};

    Context->RSSetViewports(1, &Viewport);
    Context->RSSetState(Objects.Rasterizer);
    Context->OMSetRenderTargets(1, &Target, NULL);
    Context->OMSetBlendState(Blends[Blend], NULL, ~0u);
    Context->IASetInputLayout(NULL);
    Context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    Context->VSSetShader(Vertex == Visual ? Objects.VisualVertexShader :
                         Vertex == DwmShaderWindowOpaque ? Objects.LayerVertexShader : Objects.VertexShader, NULL, 0);
    Context->PSSetShader(Objects.PixelShaders[Program], NULL, 0);
    Context->VSSetConstantBuffers(0, 1, &Values);
    Context->PSSetConstantBuffers(0, 1, &Values);
    Context->PSSetSamplers(0, ARRAYSIZE(Samplers), Samplers);
    Context->PSSetShaderResources(0, 3, Views);
}

BOOL Draw(Texture &Target,
          Shader Program,
          const RECT &Clip,
          Constants &Data,
          ID3D11ShaderResourceView *Source = NULL,
          ID3D11ShaderResourceView *Backdrop = NULL,
          BOOL Blend = FALSE,
          BOOL Premultiplied = FALSE,
          ID3D11ShaderResourceView *Buttons = NULL,
          ID3D11BlendState *BlendOverride = NULL,
          BOOL Exact = FALSE)
{
    if (Clip.left >= Clip.right || Clip.top >= Clip.bottom)
        return TRUE;
    RECT Parts[4], Scissors[4 * ARRAYSIZE(State.Clip.Parts)];
    ULONG PartCount = SplitAroundOccluder(Target, Clip, Parts), ScissorCount = 0;
    for (ULONG Index = 0; Index < PartCount; ++Index)
    {
        if (&Target != &State.Canvas)
            Scissors[ScissorCount++] = Parts[Index];
        else
            for (ULONG Part = 0; Part < State.Clip.Count; ++Part)
                ScissorCount += IntersectRect(&Scissors[ScissorCount], &Parts[Index], &State.Clip.Parts[Part]) != FALSE;
    }
    if (ScissorCount == 0)
        return TRUE;
    Data.TargetSize[0] = (FLOAT)Target.Width;
    Data.TargetSize[1] = (FLOAT)Target.Height;
    ConstantBuffer *Upload = State.NextConstants;
    if (Upload != NULL)
    {
        State.NextConstants = Upload->Next;
        DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_CPU_UPLOAD);
        State.Context->UpdateSubresource(Upload->Resource, 0, NULL, &Data, 0, 0);
        DptEnd(&g_DwmPresentTrace, Trace, TRUE, sizeof(Data));
    }
    else
    {
        Upload = (ConstantBuffer *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*Upload));
        if (Upload == NULL)
        {
            return FALSE;
        }
        D3D11_BUFFER_DESC Desc = {};
        Desc.ByteWidth = sizeof(Data);
        Desc.Usage = D3D11_USAGE_DEFAULT;
        Desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_SUBRESOURCE_DATA Initial = {&Data, 0, 0};
        if (!Result(State.Device->CreateBuffer(&Desc, &Initial, &Upload->Resource), "CreateBuffer"))
        {
            HeapFree(GetProcessHeap(), 0, Upload);
            return FALSE;
        }
        if (State.ConstantsTail != NULL)
            State.ConstantsTail->Next = Upload;
        else
            State.ConstantsHead = Upload;
        State.ConstantsTail = Upload;
    }
    DPT_SCOPE DrawTrace = DptBegin(&g_DwmPresentTrace, DPT_SHARED_COMPOSE);
    BlendMode Mode = BlendOverride ? BlendInvert : Premultiplied ? BlendPremultiplied : Blend ? BlendAlpha : BlendNone;
    assert(BlendOverride == NULL || BlendOverride == State.InvertBlend);
    ID3D11ShaderResourceView *Fallback = State.EmptyTexture.View;
    ID3D11ShaderResourceView *Views[3] = {
        Source ? Source : Fallback,
        Backdrop ? Backdrop : Fallback,
        Buttons ? Buttons : Fallback,
    };
    const Shader Vertex = Program;
    Program = PlainVariant(Program, Data);
    BindPipeline(State.Context, State, Vertex, Program, Mode, Exact, Target.Target, Target.Width, Target.Height,
                 Upload->Resource, Views);
    ULONGLONG Shaded = 0;
    for (ULONG Index = 0; Index < ScissorCount; ++Index)
    {
        State.Context->RSSetScissorRects(1, &Scissors[Index]);
        State.Context->Draw(4, 0);
        Shaded += (ULONGLONG)(Scissors[Index].right - Scissors[Index].left) *
                  (Scissors[Index].bottom - Scissors[Index].top);
    }
    if (!State.Drawn[Program][Mode][Exact != FALSE])
    {
        State.Drawn[Program][Mode][Exact != FALSE] = TRUE;
        if (State.Active && State.PipelinesDrawn == PipelineCount)
            DwmPublishLatePipelines(HKEY_CURRENT_USER, ++State.LatePipelines);
    }
    State.WorkPending = TRUE;
    UnbindTextures();
    DptEnd(&g_DwmPresentTrace, DrawTrace, TRUE, Shaded * sizeof(ULONG));
    return TRUE;
}

/* The completion interrupt sets the event: a frame waits for its GPU work, not for the next clock tick. */
static BOOL
WaitCompletionFence(DWM_GPU_WAIT_TIMING *Timing, BOOL *Complete)
{
    UINT64 Value = State.FenceValue + 1;
    if (FAILED(State.FenceContext->Signal(State.CompletionFence, Value)))
        return FALSE;
    State.FenceValue = Value;
    if (State.CompletionFence->GetCompletedValue() < Value &&
        FAILED(State.CompletionFence->SetEventOnCompletion(Value, State.FenceEvent)))
    {
        return FALSE;
    }
    BOOL Reported = FALSE;
    DWORD Start = GetTickCount();
    while (State.CompletionFence->GetCompletedValue() < Value)
    {
        ULONGLONG Tick = Timing ? DptNow() : 0;
        DWORD Wait = WaitForSingleObject(State.FenceEvent, 1000);
        if (Timing)
        {
            ULONGLONG Elapsed = DptNow() - Tick;
            Timing->Ticks[DWM_WAIT_SLEEP] += Elapsed;
            Timing->MaxSleep = max(Timing->MaxSleep, Elapsed);
            ++Timing->Sleeps;
        }
        HRESULT Removed = State.Device->GetDeviceRemovedReason();
        if (FAILED(Removed))
        {
            State.WorkPending = FALSE;
            *Complete = Result(Removed, "GPU read retirement");
            return TRUE;
        }
        if (Wait != WAIT_OBJECT_0 && Wait != WAIT_TIMEOUT)
            return FALSE;
        if (!Reported && GetTickCount() - Start >= 5000)
        {
            OutputDebugStringA("DWM: retaining window publications until Direct3D GPU reads complete\n");
            Reported = TRUE;
        }
    }
    State.WorkPending = FALSE;
    *Complete = TRUE;
    return TRUE;
}

static void
ReleaseCompletionFence(void)
{
    Release(State.FenceContext);
    Release(State.CompletionFence);
    if (State.FenceEvent != NULL)
        CloseHandle(State.FenceEvent);
    State.FenceEvent = NULL;
    State.FenceValue = 0;
}

static void
CreateCompletionFence(void)
{
    ID3D11Device5 *Device5 = NULL;
    if (FAILED(State.Device->QueryInterface(IID_ID3D11Device5, (void **)&Device5)))
        return;
    HRESULT Status = Device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_ID3D11Fence, (void **)&State.CompletionFence);
    Device5->Release();
    if (SUCCEEDED(Status))
        Status = State.Context->QueryInterface(IID_ID3D11DeviceContext4, (void **)&State.FenceContext);
    if (SUCCEEDED(Status) && (State.FenceEvent = CreateEventW(NULL, FALSE, FALSE, NULL)) == NULL)
        Status = HRESULT_FROM_WIN32(GetLastError());
    if (FAILED(Status))
        ReleaseCompletionFence();
}

BOOL FinishGpuReadsImpl(DWM_GPU_WAIT_TIMING *Timing)
{
    if (!State.WorkPending)
        return TRUE;

    BOOL FenceComplete;
    if (State.CompletionFence != NULL && WaitCompletionFence(Timing, &FenceComplete))
        return FenceComplete;
    ULONGLONG Tick = Timing ? DptNow() : 0;
    State.Context->End(State.Completion);
    if (Timing)
    {
        Timing->Ticks[DWM_WAIT_END] += DptNow() - Tick;
        Tick = DptNow();
    }
    State.Context->Flush();
    if (Timing)
        Timing->Ticks[DWM_WAIT_FLUSH] += DptNow() - Tick;
    DWORD Start = GetTickCount();
    BOOL Reported = FALSE;
    LARGE_INTEGER Frequency, YieldStart, YieldNow;
    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&YieldStart);
    for (;;)
    {
        BOOL Complete = FALSE;
        if (Timing) Tick = DptNow();
        HRESULT Status = State.Context->GetData(State.Completion, &Complete, sizeof(Complete),
                                                D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (Timing)
        {
            Timing->Ticks[DWM_WAIT_QUERY] += DptNow() - Tick;
            ++Timing->Polls;
            Tick = DptNow();
        }
        HRESULT Removed = State.Device->GetDeviceRemovedReason();
        if (Timing)
            Timing->Ticks[DWM_WAIT_REMOVED] += DptNow() - Tick;
        if (FAILED(Removed))
        {
            State.WorkPending = FALSE;
            return Result(Removed, "GPU read retirement");
        }
        if (FAILED(Status))
        {
            State.WorkPending = FALSE;
            return Result(Status, "GPU completion query");
        }
        DWM_GPU_EVENT_POLL Poll = DwmGpuEventPoll(Status, Complete);
        if (Poll == DWM_GPU_EVENT_COMPLETE)
        {
            State.WorkPending = FALSE;
            return TRUE;
        }
        if (Poll == DWM_GPU_EVENT_REISSUE)
        {
            State.Context->End(State.Completion);
            State.Context->Flush();
        }
        if (!Reported && GetTickCount() - Start >= 5000)
        {
            OutputDebugStringA("DWM: retaining window publications until Direct3D GPU reads complete\n");
            Reported = TRUE;
        }
        /* A healthy device must complete the EVENT before its producers can
         * reuse published surfaces. A removed device has stopped executing
         * this command stream, so its resources are released and recreated. */
        if (Timing) Tick = DptNow();
        /* A timer-granular Sleep would cost most of a frame, so yield first. */
        QueryPerformanceCounter(&YieldNow);
        if ((YieldNow.QuadPart - YieldStart.QuadPart) * 250 < Frequency.QuadPart)
            SwitchToThread();
        else
            Sleep(1);
        if (Timing)
        {
            ULONGLONG Elapsed = DptNow() - Tick;
            Timing->Ticks[DWM_WAIT_SLEEP] += Elapsed;
            Timing->MaxSleep = max(Timing->MaxSleep, Elapsed);
            ++Timing->Sleeps;
        }
    }
}

BOOL FinishGpuReads()
{
    if (!State.WorkPending)
        return TRUE;
    DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_FENCE_WAIT);
    DWM_GPU_WAIT_TIMING Timing = {};
    BOOL Complete = FinishGpuReadsImpl(Trace.Epoch ? &Timing : NULL);
    DwmPresentTraceGpuWait(Trace, &Timing, Complete);
    DptEnd(&g_DwmPresentTrace, Trace, Complete, 0);
    return Complete;
}

/* A software rasterizer shades every pixel of a layer it could copy: an
 * opaque layer drawn texel for pixel goes to the canvas as copies of the
 * same clipped parts a draw would cover. Source is at (Left + OffsetX,
 * Top + OffsetY) for canvas pixel (Left, Top). */
static BOOL
CopyLayer(const Texture &Source, LONGLONG OffsetX, LONGLONG OffsetY, const RECT &Clip)
{
    if (Clip.left >= Clip.right || Clip.top >= Clip.bottom)
        return TRUE;
    RECT Parts[4];
    ULONG PartCount = SplitAroundOccluder(State.Canvas, Clip, Parts);
    for (ULONG Index = 0; Index < PartCount; ++Index)
    {
        for (ULONG Part = 0; Part < State.Clip.Count; ++Part)
        {
            RECT Copy;
            if (!IntersectRect(&Copy, &Parts[Index], &State.Clip.Parts[Part]))
                continue;
            LONGLONG SourceLeft = Copy.left + OffsetX, SourceTop = Copy.top + OffsetY;
            LONGLONG SourceRight = Copy.right + OffsetX, SourceBottom = Copy.bottom + OffsetY;
            if (SourceLeft < 0 || SourceTop < 0 || SourceRight > Source.Width || SourceBottom > Source.Height)
                return FALSE;
            D3D11_BOX Box = {(UINT)SourceLeft, (UINT)SourceTop, 0, (UINT)SourceRight, (UINT)SourceBottom, 1};
            State.Context->CopySubresourceRegion(State.Canvas.Resource, 0, (UINT)Copy.left, (UINT)Copy.top, 0,
                                                 Source.Resource, 0, &Box);
        }
    }
    State.WorkPending = TRUE;
    return TRUE;
}

void SetRectangle(Constants &Data, LONGLONG Left, LONGLONG Top, LONGLONG Right, LONGLONG Bottom)
{
    Data.Rectangle[0] = (FLOAT)Left;
    Data.Rectangle[1] = (FLOAT)Top;
    Data.Rectangle[2] = (FLOAT)Right;
    Data.Rectangle[3] = (FLOAT)Bottom;
}

void SetColor(FLOAT *Value, COLORREF Color, FLOAT Alpha = 1.0f)
{
    Value[0] = GetRValue(Color) / 255.0f;
    Value[1] = GetGValue(Color) / 255.0f;
    Value[2] = GetBValue(Color) / 255.0f;
    Value[3] = Alpha;
}

RECT ClipDraw(const RECT &Bounds)
{
    RECT Clip = {max(Bounds.left, State.Draw.left), max(Bounds.top, State.Draw.top),
                 min(Bounds.right, State.Draw.right), min(Bounds.bottom, State.Draw.bottom)};
    return Clip;
}

BOOL DrawIntersects(const RECT &Bounds)
{
    for (ULONG Index = 0; Index < State.Clip.Count; ++Index)
        if (DwmGpuDamageIntersects(&Bounds, &State.Clip.Parts[Index]))
            return TRUE;
    return FALSE;
}

/* Whether this frame draws canvas pixels of Bounds that the occluder leaves. */
BOOL DrawVisible(const RECT &Bounds)
{
    RECT Parts[4];
    ULONG Count = SplitAroundOccluder(State.Canvas, Bounds, Parts);

    for (ULONG Index = 0; Index < Count; ++Index)
        if (DrawIntersects(Parts[Index]))
            return TRUE;
    return FALSE;
}

const char *const ShaderEntries[] = {
    "QuadVS", "VisualVS", "LayerVS",
    "SolidPS", "CopyPS", "WindowPS", "FilterPS", "ShadowPS", "BlurCopyPS", "PointerPS", "VisualPS",
    "BackdropPS", "ChromePS", "BorderPS", "CopyPlainPS", "WindowPlainPS", "WindowOpaquePS",
    "KawasePS", "ProgressivePS", "FilterInnerPS", "PictureLayerPS", "BackdropPlainPS"
};
const ULONG VertexEntryCount = 3;
static_assert(ARRAYSIZE(ShaderEntries) == VertexEntryCount + ShaderCount, "one entry point per shader");

struct ShaderCode
{
    ID3DBlob *Entries[ARRAYSIZE(ShaderEntries)];

    void Reset()
    {
        for (ULONG Index = 0; Index < ARRAYSIZE(Entries); ++Index)
            Release(Entries[Index]);
    }
};

BOOL CompileShaders(ShaderCode &Code)
{
    typedef HRESULT (WINAPI *CompileProc)(const void *, SIZE_T, const char *, const D3D_SHADER_MACRO *,
        ID3DInclude *, const char *, const char *, UINT, UINT, ID3DBlob **, ID3DBlob **);
    CompileProc Compile = (CompileProc)GetProcAddress(State.Compiler, "D3DCompile");
    if (Compile == NULL)
        return FALSE;
    for (ULONG Index = 0; Index < ARRAYSIZE(ShaderEntries); ++Index)
    {
        ID3DBlob *Errors = NULL;
        HRESULT Status = Compile(DwmD3dShaderSource, sizeof(DwmD3dShaderSource) - 1,
            "DwmCompositor", NULL, NULL, ShaderEntries[Index], Index < VertexEntryCount ? "vs_4_0" : "ps_4_0",
            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &Code.Entries[Index], &Errors);
        if (FAILED(Status) && Errors != NULL)
            DwmGpuLog((const char *)Errors->GetBufferPointer());
        Release(Errors);
        if (!Result(Status, ShaderEntries[Index]))
            return FALSE;
    }
    return TRUE;
}

void ReleasePipelineObjects(PipelineObjects &Objects)
{
    Release(Objects.Rasterizer);
    Release(Objects.PremultipliedBlend);
    Release(Objects.InvertBlend);
    Release(Objects.Blend);
    Release(Objects.PointSampler);
    Release(Objects.Sampler);
    for (ULONG Index = 0; Index < ARRAYSIZE(Objects.PixelShaders); ++Index)
        Release(Objects.PixelShaders[Index]);
    Release(Objects.VisualVertexShader);
    Release(Objects.LayerVertexShader);
    Release(Objects.VertexShader);
}

BOOL CreatePipelineShader(ID3D11Device *Device, const ShaderCode &Code, ULONG Index, PipelineObjects &Objects)
{
    ID3D11VertexShader **Vertex[VertexEntryCount] = {&Objects.VertexShader, &Objects.VisualVertexShader,
                                                     &Objects.LayerVertexShader};
    ID3DBlob *Bytecode = Code.Entries[Index];
    HRESULT Status = Index < VertexEntryCount ?
        Device->CreateVertexShader(Bytecode->GetBufferPointer(), Bytecode->GetBufferSize(), NULL, Vertex[Index]) :
        Device->CreatePixelShader(Bytecode->GetBufferPointer(), Bytecode->GetBufferSize(), NULL,
                                  &Objects.PixelShaders[Index - VertexEntryCount]);

    return Result(Status, ShaderEntries[Index]);
}

/* The states and the vertex shaders, and the pixel shaders when asked for */
BOOL CreatePipelineObjects(ID3D11Device *Device, const ShaderCode &Code, BOOL PixelShaders, PipelineObjects &Objects)
{
    for (ULONG Index = 0; Index < (PixelShaders ? ARRAYSIZE(ShaderEntries) : VertexEntryCount); ++Index)
    {
        if (!CreatePipelineShader(Device, Code, Index, Objects))
            return FALSE;
    }
    D3D11_SAMPLER_DESC Sampler = {};
    Sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    Sampler.AddressU = Sampler.AddressV = Sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    Sampler.MaxLOD = D3D11_FLOAT32_MAX;
    Sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    if (!Result(Device->CreateSamplerState(&Sampler, &Objects.Sampler), "CreateSamplerState"))
        return FALSE;
    Sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    if (!Result(Device->CreateSamplerState(&Sampler, &Objects.PointSampler), "CreateSamplerState(point)"))
        return FALSE;
    D3D11_BLEND_DESC Blend = {};
    Blend.RenderTarget[0].BlendEnable = TRUE;
    Blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    Blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    Blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    Blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    Blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    Blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    Blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if (!Result(Device->CreateBlendState(&Blend, &Objects.Blend), "CreateBlendState"))
        return FALSE;
    Blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    if (!Result(Device->CreateBlendState(&Blend, &Objects.PremultipliedBlend), "CreateBlendState(premultiplied)"))
        return FALSE;
    Blend.RenderTarget[0].SrcBlend = D3D11_BLEND_INV_DEST_COLOR;
    Blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_COLOR;
    Blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    Blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    if (!Result(Device->CreateBlendState(&Blend, &Objects.InvertBlend), "CreateBlendState(invert)"))
        return FALSE;
    D3D11_RASTERIZER_DESC Rasterizer = {};
    Rasterizer.FillMode = D3D11_FILL_SOLID;
    Rasterizer.CullMode = D3D11_CULL_NONE;
    Rasterizer.DepthClipEnable = TRUE;
    Rasterizer.ScissorEnable = TRUE;
    if (!Result(Device->CreateRasterizerState(&Rasterizer, &Objects.Rasterizer), "CreateRasterizerState"))
        return FALSE;
    return TRUE;
}

BOOL CreateShaders(const ShaderCode &Code)
{
    if (!CreatePipelineObjects(State.Device, Code, TRUE, State))
        return FALSE;
    D3D11_QUERY_DESC Query = {D3D11_QUERY_EVENT, 0};
    if (!Result(State.Device->CreateQuery(&Query, &State.Completion), "CreateQuery") ||
        !Result(State.Device->CreateQuery(&Query, &State.ClientCopies), "CreateQuery client copies"))
    {
        return FALSE;
    }
    CreateCompletionFence();
    return TRUE;
}

BOOL HasNativeDriver(const LUID &Luid)
{
    D3DKMT_OPENADAPTERFROMLUID Open = {};
    Open.AdapterLuid = Luid;
    if (D3DKMTOpenAdapterFromLuid(&Open) < 0)
        return FALSE;
    D3DKMT_UMDFILENAMEINFO Name = {};
    Name.Version = KMTUMDVERSION_DX11;
    D3DKMT_QUERYADAPTERINFO Query = {};
    Query.hAdapter = Open.hAdapter;
    Query.Type = KMTQAITYPE_UMDRIVERNAME;
    Query.pPrivateDriverData = &Name;
    Query.PrivateDriverDataSize = sizeof(Name);
    NTSTATUS Status = D3DKMTQueryAdapterInfo(&Query);
    BOOL Native = Status >= 0 && Name.UmdFileName[0] != 0;
    if (Native)
    {
        /* A display-only adapter can name its partner's UMD without owning any render allocations. */
        D3DKMT_ADAPTERTYPE Type = {};
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &Type;
        Query.PrivateDriverDataSize = sizeof(Type);
        if (D3DKMTQueryAdapterInfo(&Query) >= 0 && Type.DisplaySupported && !Type.RenderSupported)
            Native = FALSE;
    }
    D3DKMT_CLOSEADAPTER Close = {};
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    return Native;
}

BOOL IsSoftwareAdapter(const LUID &Luid, const DXGI_ADAPTER_DESC1 &Desc, BOOL *RenderSupported = NULL)
{
    if (RenderSupported)
        *RenderSupported = FALSE;
    D3DKMT_OPENADAPTERFROMLUID Open = {};
    Open.AdapterLuid = Luid;
    if (D3DKMTOpenAdapterFromLuid(&Open) >= 0)
    {
        D3DKMT_ADAPTERTYPE Type = {};
        D3DKMT_QUERYADAPTERINFO Query = {};
        Query.hAdapter = Open.hAdapter;
        Query.Type = KMTQAITYPE_ADAPTERTYPE;
        Query.pPrivateDriverData = &Type;
        Query.PrivateDriverDataSize = sizeof(Type);
        NTSTATUS Status = D3DKMTQueryAdapterInfo(&Query);
        D3DKMT_CLOSEADAPTER Close = {};
        Close.hAdapter = Open.hAdapter;
        D3DKMTCloseAdapter(&Close);
        if (Status >= 0)
        {
            if (RenderSupported)
                *RenderSupported = Type.RenderSupported != 0;
            return Type.SoftwareDevice != 0;
        }
    }
    return (Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0 ||
           (Desc.VendorId == 0x1414 && Desc.DeviceId == 0x008c);
}

BOOL ScansOutOutput(const WCHAR *DeviceName, const LUID &Luid)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {};
    lstrcpynW(Open.DeviceName, DeviceName, ARRAYSIZE(Open.DeviceName));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&Open) < 0)
        return FALSE;
    D3DKMT_CLOSEADAPTER Close = {};
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    return Open.AdapterLuid.LowPart == Luid.LowPart && Open.AdapterLuid.HighPart == Luid.HighPart;
}

static BOOL ScansOutWithoutRenderer(const WCHAR *DeviceName)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {};
    lstrcpynW(Open.DeviceName, DeviceName, ARRAYSIZE(Open.DeviceName));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&Open) < 0)
        return FALSE;
    D3DKMT_ADAPTERTYPE Type = {};
    D3DKMT_QUERYADAPTERINFO Query = {};
    Query.hAdapter = Open.hAdapter;
    Query.Type = KMTQAITYPE_ADAPTERTYPE;
    Query.pPrivateDriverData = &Type;
    Query.PrivateDriverDataSize = sizeof(Type);
    NTSTATUS Status = D3DKMTQueryAdapterInfo(&Query);
    D3DKMT_CLOSEADAPTER Close = {};
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    return DwmGpuOutputNeedsSoftwareRenderer(Status >= 0, Type.RenderSupported, HasNativeDriver(Open.AdapterLuid));
}

/* The monitor of duplicated displays carries one display's name, so the main display is asked for by its flag */
static BOOL QueryMainDisplay(WCHAR (&DeviceName)[CCHDEVICENAME])
{
    DISPLAY_DEVICEW Device = {};
    Device.cb = sizeof(Device);
    for (DWORD Index = 0; EnumDisplayDevicesW(NULL, Index, &Device, 0); ++Index)
    {
        if ((Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && (Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE))
        {
            lstrcpynW(DeviceName, Device.DeviceName, ARRAYSIZE(DeviceName));
            return TRUE;
        }
    }
    return FALSE;
}

BOOL QueryPrimaryOutputAdapter(LUID *Luid)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {};
    if (!QueryMainDisplay(Open.DeviceName))
        return FALSE;
    if (D3DKMTOpenAdapterFromGdiDisplayName(&Open) < 0)
        return FALSE;
    D3DKMT_CLOSEADAPTER Close = {};
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    *Luid = Open.AdapterLuid;
    return TRUE;
}

BOOL ScansOutPrimaryOutput(const LUID &Luid)
{
    LUID Primary;
    return QueryPrimaryOutputAdapter(&Primary) && Primary.LowPart == Luid.LowPart && Primary.HighPart == Luid.HighPart;
}

void SetNativeTraceProvider(IDXGIAdapter1 *Adapter)
{
    DXGI_ADAPTER_DESC1 Desc = {};
    if (FAILED(Adapter->GetDesc1(&Desc)))
        return;
    D3DKMT_OPENADAPTERFROMLUID Open = {};
    Open.AdapterLuid = Desc.AdapterLuid;
    if (D3DKMTOpenAdapterFromLuid(&Open) < 0)
        return;
    D3DKMT_UMDFILENAMEINFO Name = {};
    Name.Version = KMTUMDVERSION_DX11;
    D3DKMT_QUERYADAPTERINFO Query = {};
    Query.hAdapter = Open.hAdapter;
    Query.Type = KMTQAITYPE_UMDRIVERNAME;
    Query.pPrivateDriverData = &Name;
    Query.PrivateDriverDataSize = sizeof(Name);
    NTSTATUS Status = D3DKMTQueryAdapterInfo(&Query);
    D3DKMT_CLOSEADAPTER Close = {};
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
    if (Status < 0 || Name.UmdFileName[0] == 0 || Name.UmdFileName[ARRAYSIZE(Name.UmdFileName) - 1] != 0)
        return;
    HMODULE Provider = NULL;
    if (!GetModuleHandleExW(0, Name.UmdFileName, &Provider))
        return;
    PFNWGLCONTROLPRESENTATIONTRACEROS Control = (PFNWGLCONTROLPRESENTATIONTRACEROS)
        GetProcAddress(Provider, "MesaControlPresentationTraceROS");
    if (Control == NULL)
    {
        FreeLibrary(Provider);
        return;
    }
    State.TraceProvider = Provider;
    DwmPresentTraceSetIcd(Control);
}

BOOL CheckSharedSurfaceSupport()
{
    /* An adapter can have a native UMD registered even when D3D11CreateDevice
     * falls back to a runtime that cannot import window publications. Check
     * the complete legacy shared-handle path before enabling composition;
     * otherwise every frame fails and recreates the same unusable device. */
    D3D11_TEXTURE2D_DESC Desc = {};
    Desc.Width = Desc.Height = 1;
    Desc.MipLevels = Desc.ArraySize = Desc.SampleDesc.Count = 1;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    Desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED;

    ID3D11Texture2D *Texture = NULL, *Opened = NULL;
    IDXGIResource *Resource = NULL;
    HANDLE Share = NULL;
    HRESULT Status = State.Device->CreateTexture2D(&Desc, NULL, &Texture);
    if (SUCCEEDED(Status))
        Status = Texture->QueryInterface(IID_IDXGIResource, (void **)&Resource);
    if (SUCCEEDED(Status))
        Status = Resource->GetSharedHandle(&Share);
    if (SUCCEEDED(Status))
        Status = Share ? State.Device->OpenSharedResource(Share, IID_ID3D11Texture2D,
            (void **)&Opened) : E_FAIL;
    if (SUCCEEDED(Status))
    {
        D3D11_TEXTURE2D_DESC Actual = {};
        Opened->GetDesc(&Actual);
        if (Actual.Width != Desc.Width || Actual.Height != Desc.Height ||
            Actual.MipLevels != 1 || Actual.ArraySize != 1 ||
            Actual.SampleDesc.Count != 1 || Actual.Format != Desc.Format ||
            !(Actual.BindFlags & D3D11_BIND_SHADER_RESOURCE))
            Status = DXGI_ERROR_UNSUPPORTED;
    }
    /* A legacy DXGI shared handle belongs to the resource, not CloseHandle. */
    Release(Opened);
    Release(Resource);
    Release(Texture);
    return Result(Status, "shared-surface capability check");
}

static IDXGIAdapter1 *CreateScanoutDevice(const WCHAR *DeviceName, ID3D11Device **Device, ID3D11DeviceContext **Context);

static void LimitQueuedFrames(ID3D11Device *Device)
{
    IDXGIDevice1 *DxgiDevice = NULL;
    if (FAILED(Device->QueryInterface(IID_IDXGIDevice1, (void **)&DxgiDevice)))
        return;
    Result(DxgiDevice->SetMaximumFrameLatency(DWM_OUTPUT_LATENCY), "SetMaximumFrameLatency");
    Release(DxgiDevice);
}


const D3D_FEATURE_LEVEL DeviceLevels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};

BOOL CreateDevice(IDXGIAdapter1 **Selected)
{
    typedef HRESULT (WINAPI *CreateFactoryProc)(REFIID, void **);
    typedef HRESULT (WINAPI *CreateDeviceProc)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
        const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
    CreateFactoryProc CreateFactory = (CreateFactoryProc)GetProcAddress(State.Dxgi, "CreateDXGIFactory1");
    CreateDeviceProc Create = (CreateDeviceProc)GetProcAddress(State.Runtime, "D3D11CreateDevice");
    if (CreateFactory == NULL || Create == NULL)
        return FALSE;
    IDXGIFactory1 *Factory = NULL;
    if (!Result(CreateFactory(IID_IDXGIFactory1, (void **)&Factory), "CreateDXGIFactory1"))
        return FALSE;
    const HMONITOR Monitor = MonitorFromWindow(State.Window, MONITOR_DEFAULTTOPRIMARY);
    BOOL Success = FALSE;
    WCHAR MainDevice[CCHDEVICENAME] = L"";
    QueryMainDisplay(MainDevice);
    LUID Owner;
    BOOL SkippedOwner = QueryPrimaryOutputAdapter(&Owner) && !HasNativeDriver(Owner);
    for (ULONG Pass = 0; Pass < 4 && !Success; ++Pass)
    {
        for (ULONG Index = 0; !Success; ++Index)
        {
            IDXGIAdapter1 *Adapter = NULL;
            HRESULT Status = Factory->EnumAdapters1(Index, &Adapter);
            if (Status == DXGI_ERROR_NOT_FOUND)
                break;
            if (!Result(Status, "EnumAdapters1"))
                break;
            DXGI_ADAPTER_DESC1 Desc = {};
            Status = Adapter->GetDesc1(&Desc);
            BOOL RenderSupported;
            BOOL IsSoftware = IsSoftwareAdapter(Desc.AdapterLuid, Desc, &RenderSupported);
            BOOL OwnsOutput = FALSE;
            BOOL ScansOut = TRUE;
            if (SUCCEEDED(Status) && Desc.VendorId != 0 &&
                (Pass < 2 ? !IsSoftware : IsSoftware) &&
                (Pass != 3 || SkippedOwner) &&
                HasNativeDriver(Desc.AdapterLuid))
            {
                /* A software adapter composes for an output listed under a skipped adapter. */
                if (Pass == 3)
                    OwnsOutput = TRUE;
                for (ULONG OutputIndex = 0; !OwnsOutput; ++OutputIndex)
                {
                    IDXGIOutput *Output = NULL;
                    if (Adapter->EnumOutputs(OutputIndex, &Output) != S_OK)
                        break;
                    DXGI_OUTPUT_DESC OutputDesc = {};
                    if (SUCCEEDED(Output->GetDesc(&OutputDesc)) && OutputDesc.AttachedToDesktop && OutputDesc.Monitor == Monitor)
                    {
                        ScansOut = DwmGpuScansOutMainDisplay(ScansOutOutput(OutputDesc.DeviceName, Desc.AdapterLuid),
                                                             OutputDesc.DeviceName, MainDevice);
                        OwnsOutput = Pass != 0 || ScansOut;
                    }
                    Release(Output);
                    if (OwnsOutput)
                        break;
                }
            }
            BOOL ScanoutCopy = OwnsOutput && DwmGpuComposesForScanoutDevice(ScansOut, Desc.DedicatedVideoMemory);
            if (OwnsOutput)
            {
                D3D_FEATURE_LEVEL Obtained;
                if (IsSoftware)
                    StartPipelineHelpers(Adapter);
                Status = Create(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                    DeviceLevels, ARRAYSIZE(DeviceLevels), D3D11_SDK_VERSION, &State.Device, &Obtained, &State.Context);
                Success = Result(Status, "D3D11CreateDevice");
                if (Success)
                {
                    IDXGIDevice *DxgiDevice = NULL;
                    IDXGIAdapter *ActualAdapter = NULL;
                    DXGI_ADAPTER_DESC Actual = {};
                    Success = Result(State.Device->QueryInterface(IID_IDXGIDevice, (void **)&DxgiDevice), "Get DXGI device") &&
                        Result(DxgiDevice->GetAdapter(&ActualAdapter), "Get device adapter") &&
                        Result(ActualAdapter->GetDesc(&Actual), "Get device adapter description") &&
                        Actual.VendorId == Desc.VendorId && Actual.DeviceId == Desc.DeviceId &&
                        Actual.AdapterLuid.HighPart == Desc.AdapterLuid.HighPart &&
                        Actual.AdapterLuid.LowPart == Desc.AdapterLuid.LowPart;
                    Release(ActualAdapter);
                    Release(DxgiDevice);
                    if (Success)
                        Success = CheckSharedSurfaceSupport();
                    if (Success && ScanoutCopy)
                    {
                        assert(State.ScanoutAdapter == NULL && State.ScanoutDevice == NULL);
                        State.ScanoutAdapter = CreateScanoutDevice(MainDevice, &State.ScanoutDevice, &State.ScanoutContext);
                        Success = State.ScanoutAdapter != NULL;
                    }
                    if (!Success)
                    {
                        Release(State.ScanoutContext);
                        Release(State.ScanoutDevice);
                        Release(State.Context);
                        Release(State.Device);
                    }
                }
                if (Success)
                {
                    char Message[192];
                    _snprintf(Message, sizeof(Message),
                              "DWM: Direct3D adapter selected: backend=%s id=%04x:%04x luid=%08lx:%08lx level=0x%04x\n",
                              DwmGpuBackendName(IsSoftware, RenderSupported), Desc.VendorId, Desc.DeviceId,
                              (ULONG)Desc.AdapterLuid.HighPart, Desc.AdapterLuid.LowPart, (UINT)Obtained);
                    Message[sizeof(Message) - 1] = 0;
                    DwmGpuLog(Message);
                    *Selected = Adapter;
                    State.Software = IsSoftware;
                    WideCharToMultiByte(CP_UTF8, 0, Desc.Description, -1, State.Renderer, sizeof(State.Renderer), NULL, NULL);
                    State.Renderer[sizeof(State.Renderer) - 1] = 0;
                    State.AdapterLuid = Desc.AdapterLuid;
                    if (!QueryPrimaryOutputAdapter(&State.OutputAdapterLuid))
                        State.OutputAdapterLuid = Desc.AdapterLuid;
                    LimitQueuedFrames(State.Device);
                }
            }
            if (ScanoutCopy && !Success)
                SkippedOwner = TRUE;
            if (!Success)
            {
                StopPipelineHelpers();
                Release(Adapter);
            }
        }
    }
    Release(Factory);
    return Success;
}

static SIZEL OutputScanout()
{
    const SIZEL Desktop = {State.OutputRect.right - State.OutputRect.left, State.OutputRect.bottom - State.OutputRect.top};
    SIZEL Scanout;
    DisplayTurnSize(State.OutputTurn, &Desktop, &Scanout);
    return Scanout;
}

/* Frames compose into a canvas that always holds the complete frame, and
 * the repaired parts are copied into the swapchain's back buffer. Presenting
 * rotates the buffer identities under back buffer 0, which then holds the
 * oldest frame of the chain. */
BOOL BindOutput()
{
    Release(State.BackBuffer);
    Release(State.Mirror);
    Release(State.ScanoutStaging);
    State.Canvas.Reset();
    if (!Result(State.SwapChain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&State.BackBuffer), "GetBuffer"))
        return FALSE;
    if (State.ScanoutDevice != NULL)
    {
        D3D11_TEXTURE2D_DESC Desc = {};
        State.BackBuffer->GetDesc(&Desc);
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.BindFlags = 0;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Desc.MiscFlags = 0;
        if (!Result(State.Device->CreateTexture2D(&Desc, NULL, &State.ScanoutStaging), "CreateTexture2D(main output copy)"))
            return FALSE;
    }
    State.OutputPart.Reset();
    State.OutputTurned.Reset();
    const SIZEL Scanout = OutputScanout();
    if (State.OutputTurn != 0 &&
        (!CreateTexture(State.OutputPart, State.OutputRect.right - State.OutputRect.left, State.OutputRect.bottom - State.OutputRect.top, TRUE) ||
         !CreateTexture(State.OutputTurned, Scanout.cx, Scanout.cy, TRUE)))
        return FALSE;
    return CreateTexture(State.Canvas, State.Width, State.Height, TRUE);
}

BOOL CreateOutputSwapChain(IDXGIAdapter1 *Adapter, ID3D11Device *Device, HWND Window, LONG Width, LONG Height,
                           IDXGISwapChain1 **SwapChain)
{
    IDXGIFactory2 *Factory = NULL;
    if (!Result(Adapter->GetParent(IID_IDXGIFactory2, (void **)&Factory), "GetFactory2"))
        return FALSE;
    DXGI_SWAP_CHAIN_DESC1 Desc = {};
    Desc.Width = Width;
    Desc.Height = Height;
    Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    Desc.SampleDesc.Count = 1;
    Desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    Desc.BufferCount = DWM_OUTPUT_BUFFERS;
    Desc.Scaling = DXGI_SCALING_STRETCH;
    Desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    HRESULT Status = Factory->CreateSwapChainForHwnd(Device, Window, &Desc, NULL, NULL, SwapChain);
    if (SUCCEEDED(Status))
        Factory->MakeWindowAssociation(Window, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    Release(Factory);
    return Result(Status, "CreateSwapChainForHwnd");
}

BOOL CreateSwapChain(IDXGIAdapter1 *Adapter)
{
    const SIZEL Scanout = OutputScanout();
    if (State.ScanoutDevice == NULL)
        return CreateOutputSwapChain(Adapter, State.Device, State.Window, Scanout.cx, Scanout.cy, &State.SwapChain);
    assert(State.ScanoutAdapter != NULL);
    BOOL Success = CreateOutputSwapChain(State.ScanoutAdapter, State.ScanoutDevice, State.Window, Scanout.cx, Scanout.cy,
                                         &State.SwapChain);
    Release(State.ScanoutAdapter);
    return Success;
}

/* The monitors in screen and canvas coordinates, the primary one first. */
struct MonitorLayout
{
    RECT Screen[DWM_MAX_GPU_OUTPUTS];
    RECT Canvas[DWM_MAX_GPU_OUTPUTS];
    ULONG Turn[DWM_MAX_GPU_OUTPUTS];
    WCHAR Device[DWM_MAX_GPU_OUTPUTS][CCHDEVICENAME];
    ULONG Count;
};

/* The size of the desktop the monitor's own mode has, which differs from its part of the canvas when it shows that part scaled */
static void ReadModeSize(const WCHAR *DeviceName, LONG *Width, LONG *Height)
{
    D3DKMT_OPENADAPTERFROMGDIDISPLAYNAME Open = {};
    lstrcpynW(Open.DeviceName, DeviceName, ARRAYSIZE(Open.DeviceName));
    if (D3DKMTOpenAdapterFromGdiDisplayName(&Open) < 0)
        return;
    D3DKMT_CURRENTDISPLAYMODE Mode = {};
    Mode.VidPnSourceId = Open.VidPnSourceId;
    D3DKMT_QUERYADAPTERINFO Query = {};
    Query.hAdapter = Open.hAdapter;
    Query.Type = KMTQAITYPE_CURRENTDISPLAYMODE;
    Query.pPrivateDriverData = &Mode;
    Query.PrivateDriverDataSize = sizeof(Mode);
    if (D3DKMTQueryAdapterInfo(&Query) >= 0 && Mode.DisplayMode.Width != 0 && Mode.DisplayMode.Height != 0)
    {
        *Width = (LONG)Mode.DisplayMode.Width;
        *Height = (LONG)Mode.DisplayMode.Height;
    }
    D3DKMT_CLOSEADAPTER Close = {};
    Close.hAdapter = Open.hAdapter;
    D3DKMTCloseAdapter(&Close);
}

static BOOL IsDuplicated(const MonitorLayout &Layout, ULONG Monitor)
{
    for (ULONG Index = 0; Index < Layout.Count; ++Index)
        if (Index != Monitor && EqualRect(&Layout.Canvas[Index], &Layout.Canvas[Monitor]))
            return TRUE;
    return FALSE;
}

struct MonitorScan
{
    MONITORINFOEXW Found[8];
    ULONG Turn[8];
    ULONG Count;
};

/* Displays duplicated over each other are one monitor and an output each */
static void AddDisplays(MonitorScan &Scan)
{
    DISPLAY_DEVICEW Device = {};
    Device.cb = sizeof(Device);
    for (DWORD Index = 0; Scan.Count < ARRAYSIZE(Scan.Found) && EnumDisplayDevicesW(NULL, Index, &Device, 0); ++Index)
    {
        DEVMODEW Mode = {};
        Mode.dmSize = sizeof(Mode);
        if (!(Device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ||
            !EnumDisplaySettingsExW(Device.DeviceName, ENUM_CURRENT_SETTINGS, &Mode, 0))
            continue;
        Scan.Turn[Scan.Count] = Mode.dmFields & DM_DISPLAYORIENTATION ? Mode.dmDisplayOrientation & DISPLAY_TURN_MASK : DMDO_DEFAULT;
        MONITORINFOEXW &Info = Scan.Found[Scan.Count++];
        ZeroMemory(&Info, sizeof(Info));
        Info.cbSize = sizeof(Info);
        SetRect(&Info.rcMonitor, Mode.dmPosition.x, Mode.dmPosition.y, Mode.dmPosition.x + (LONG)Mode.dmPelsWidth,
                Mode.dmPosition.y + (LONG)Mode.dmPelsHeight);
        Info.dwFlags = Device.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE ? MONITORINFOF_PRIMARY : 0;
        lstrcpynW(Info.szDevice, Device.DeviceName, ARRAYSIZE(Info.szDevice));
    }
}

static void AddLayoutMonitor(MonitorLayout &Layout, const MONITORINFOEXW &Info, ULONG Turn, LONG OriginX, LONG OriginY)
{
    RECT Canvas = Info.rcMonitor, Bounds = {0, 0, State.Width, State.Height};
    OffsetRect(&Canvas, -OriginX, -OriginY);
    if (Layout.Count == ARRAYSIZE(Layout.Screen) || !IntersectRect(&Canvas, &Canvas, &Bounds))
        return;
    Layout.Screen[Layout.Count] = Info.rcMonitor;
    Layout.Screen[Layout.Count].right = Layout.Screen[Layout.Count].left + (Canvas.right - Canvas.left);
    Layout.Screen[Layout.Count].bottom = Layout.Screen[Layout.Count].top + (Canvas.bottom - Canvas.top);
    Layout.Canvas[Layout.Count] = Canvas;
    Layout.Turn[Layout.Count] = Turn;
    lstrcpynW(Layout.Device[Layout.Count], Info.szDevice, CCHDEVICENAME);
    ++Layout.Count;
}

static void ReadMonitorLayout(MonitorLayout &Layout)
{
    MonitorScan Scan = {};
    LONG OriginX = 0, OriginY = 0;
    ZeroMemory(&Layout, sizeof(Layout));
    if (GetSystemMetrics(SM_CXVIRTUALSCREEN) == State.Width && GetSystemMetrics(SM_CYVIRTUALSCREEN) == State.Height)
    {
        OriginX = GetSystemMetrics(SM_XVIRTUALSCREEN);
        OriginY = GetSystemMetrics(SM_YVIRTUALSCREEN);
        AddDisplays(Scan);
    }
    for (ULONG Index = 0; Index < Scan.Count; ++Index)
        if (Scan.Found[Index].dwFlags & MONITORINFOF_PRIMARY)
            AddLayoutMonitor(Layout, Scan.Found[Index], Scan.Turn[Index], OriginX, OriginY);
    if (Layout.Count == 0)
    {
        /* Without the virtual screen's monitors the canvas is the primary monitor's. */
        SetRect(&Layout.Screen[0], 0, 0, State.Width, State.Height);
        SetRect(&Layout.Canvas[0], 0, 0, State.Width, State.Height);
        Layout.Count = 1;
        return;
    }
    for (ULONG Index = 0; Index < Scan.Count; ++Index)
        if (!(Scan.Found[Index].dwFlags & MONITORINFOF_PRIMARY))
            AddLayoutMonitor(Layout, Scan.Found[Index], Scan.Turn[Index], OriginX, OriginY);
}

static void DestroyExtraOutput(ULONG Index)
{
    ExtraOutput &Output = State.Extras[Index];
    if (Output.Registered)
    {
        DWM_GPU_OUTPUT Request = {};
        Request.StructSize = sizeof(Request);
        Request.Output = Index + 1;
        DwmKmSetGpuOutput((DWORD_PTR)&Request);
    }
    Output.Part.Reset();
    Output.Scaled.Reset();
    Release(Output.BackBuffer);
    Release(Output.SwapChain);
    Release(Output.Staging);
    Release(Output.Context);
    Release(Output.Device);
    if (Output.Window != NULL)
    {
        RemovePropW(Output.Window, DWM_PROP_GPU_OUTPUT);
        DwmWindowThreadDestroy(Output.Window);
    }
    ZeroMemory(&Output, sizeof(Output));
}

static void DestroyExtraOutputs()
{
    for (ULONG Index = 0; Index < State.ExtraCount; ++Index)
        DestroyExtraOutput(Index);
    State.ExtraCount = 0;
}

struct OutputWindow
{
    const WCHAR *Title;
    RECT Screen;
};

static HWND CreateOutputWindow(void *Context)
{
    const OutputWindow *Output = static_cast<const OutputWindow *>(Context);
    const RECT &Screen = Output->Screen;
    return CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT, L"DwmD3dCompositor", Output->Title,
                           WS_POPUP, Screen.left, Screen.top, Screen.right - Screen.left, Screen.bottom - Screen.top,
                           NULL, NULL, GetModuleHandleW(NULL), NULL);
}

static IDXGIAdapter1 *CreateScanoutDevice(const WCHAR *DeviceName, ID3D11Device **Device, ID3D11DeviceContext **Context)
{
    typedef HRESULT (WINAPI *CreateFactoryProc)(REFIID, void **);
    typedef HRESULT (WINAPI *CreateDeviceProc)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
        const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
    CreateFactoryProc CreateFactory = (CreateFactoryProc)GetProcAddress(State.Dxgi, "CreateDXGIFactory1");
    CreateDeviceProc Create = (CreateDeviceProc)GetProcAddress(State.Runtime, "D3D11CreateDevice");
    IDXGIFactory1 *Factory = NULL;
    IDXGIAdapter1 *Found = NULL;
    if (CreateFactory == NULL || Create == NULL ||
        !Result(CreateFactory(IID_IDXGIFactory1, (void **)&Factory), "CreateDXGIFactory1"))
        return NULL;
    const BOOL Driverless = ScansOutWithoutRenderer(DeviceName);
    for (ULONG Index = 0; Found == NULL; ++Index)
    {
        IDXGIAdapter1 *Adapter = NULL;
        if (Factory->EnumAdapters1(Index, &Adapter) != S_OK)
            break;
        DXGI_ADAPTER_DESC1 Desc = {};
        const D3D_FEATURE_LEVEL Levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
        D3D_FEATURE_LEVEL Obtained;
        if (SUCCEEDED(Adapter->GetDesc1(&Desc)) &&
            (Driverless ? IsSoftwareAdapter(Desc.AdapterLuid, Desc) : ScansOutOutput(DeviceName, Desc.AdapterLuid)) &&
            Result(Create(Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, Levels,
                          ARRAYSIZE(Levels), D3D11_SDK_VERSION, Device, &Obtained, Context), "D3D11CreateDevice(output)"))
        {
            LimitQueuedFrames(*Device);
            Found = Adapter;
        }
        else
            Release(Adapter);
    }
    Release(Factory);
    return Found;
}

static BOOL IsScaled(const ExtraOutput &Output)
{
    const SIZEL Desktop = {Output.Rect.right - Output.Rect.left, Output.Rect.bottom - Output.Rect.top};
    SIZEL Turned;
    DisplayTurnSize(Output.Turn, &Desktop, &Turned);
    return Output.Width != Turned.cx || Output.Height != Turned.cy;
}

static BOOL ShowsPicture(const ExtraOutput &Output)
{
    return Output.Turn != 0 || IsScaled(Output);
}

static BOOL CreatePicture(ExtraOutput &Output, SIZEL Desktop)
{
    const FLOAT Black[4] = {0, 0, 0, 1};
    if (!CreateTexture(Output.Part, Desktop.cx, Desktop.cy, TRUE) || !CreateTexture(Output.Scaled, Output.Width, Output.Height, TRUE))
        return FALSE;
    State.Context->ClearRenderTargetView(Output.Scaled.Target, Black);
    return TRUE;
}

/* Every further monitor gets its own output, on the adapter that scans it out. */
static void CreateExtraOutputs(IDXGIAdapter1 *Adapter, const MonitorLayout &Layout)
{
    for (ULONG Monitor = 1; Monitor < Layout.Count && State.ExtraCount < ARRAYSIZE(State.Extras); ++Monitor)
    {
        ULONG Index = State.ExtraCount;
        ExtraOutput &Output = State.Extras[Index];
        const RECT &Screen = Layout.Screen[Monitor];
        LONG Width = Screen.right - Screen.left, Height = Screen.bottom - Screen.top;
        IDXGIAdapter1 *OutputAdapter = Adapter;
        if (!ScansOutOutput(Layout.Device[Monitor], State.AdapterLuid) &&
            !ScansOutOutput(Layout.Device[Monitor], State.OutputAdapterLuid) &&
            !(State.Software && ScansOutWithoutRenderer(Layout.Device[Monitor])))
        {
            OutputAdapter = CreateScanoutDevice(Layout.Device[Monitor], &Output.Device, &Output.Context);
            if (OutputAdapter == NULL)
            {
                char Message[160];
                _snprintf(Message, sizeof(Message), "DWM: no device of the adapter that scans out %ls\n",
                          Layout.Device[Monitor]);
                Message[sizeof(Message) - 1] = 0;
                DwmGpuLog(Message);
                DestroyExtraOutput(Index);
                continue;
            }
        }
        Output.Rect = Layout.Canvas[Monitor];
        Output.Turn = Layout.Turn[Monitor];
        const SIZEL Desktop = {Width, Height};
        if (IsDuplicated(Layout, Monitor))
            ReadModeSize(Layout.Device[Monitor], &Width, &Height);
        SIZEL Turned, Scanout = {Width, Height};
        DisplayTurnSize(Output.Turn, &Desktop, &Turned);
        DisplayTurnSize(Output.Turn, &Scanout, &Scanout);
        Output.Width = Width = Scanout.cx;
        Output.Height = Height = Scanout.cy;
        MultiScalePicture(&Turned, &Scanout, &Output.Picture);
        lstrcpynW(Output.DisplayName, Layout.Device[Monitor], ARRAYSIZE(Output.DisplayName));
        OutputWindow Placement = {Layout.Device[Monitor], {Screen.left, Screen.top, Screen.left + Width, Screen.top + Height}};
        Output.Window = DwmWindowThreadCreate(CreateOutputWindow, &Placement);
        DWM_GPU_OUTPUT Request = {};
        Request.StructSize = sizeof(Request);
        Request.Output = Index + 1;
        Request.Window = (ULONGLONG)(ULONG_PTR)Output.Window;
        Request.Width = Width;
        Request.Height = Height;
        lstrcpynW(Request.Device, Layout.Device[Monitor], ARRAYSIZE(Request.Device));
        const char *Failed = NULL;
        LONG Claim = 0;
        if (Output.Window == NULL || !SetPropW(Output.Window, DWM_PROP_GPU_OUTPUT, (HANDLE)1))
            Failed = "window";
        else if ((Claim = (LONG)DwmKmSetGpuOutput((DWORD_PTR)&Request)) < 0)
            Failed = "claim";
        if (Failed == NULL)
        {
            Output.Registered = TRUE;
            if (!SetWindowPos(Output.Window, HWND_TOPMOST, Screen.left, Screen.top, Width, Height,
                              SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW))
                Failed = "position";
            else if (!CreateOutputSwapChain(OutputAdapter, Output.Device != NULL ? Output.Device : State.Device,
                                            Output.Window, Width, Height, &Output.SwapChain) ||
                     !Result(Output.SwapChain->GetBuffer(0, IID_ID3D11Texture2D, (void **)&Output.BackBuffer),
                             "GetBuffer"))
                Failed = "swapchain";
            else if (ShowsPicture(Output) && !CreatePicture(Output, Desktop))
                Failed = "scaled picture";
            else if (Output.Device != NULL)
            {
                D3D11_TEXTURE2D_DESC Desc = {};
                Desc.Width = Width;
                Desc.Height = Height;
                Desc.MipLevels = 1;
                Desc.ArraySize = 1;
                Desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
                Desc.SampleDesc.Count = 1;
                Desc.Usage = D3D11_USAGE_STAGING;
                Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                if (!Result(State.Device->CreateTexture2D(&Desc, NULL, &Output.Staging), "CreateTexture2D(output copy)"))
                    Failed = "copy";
            }
        }
        if (OutputAdapter != Adapter)
            Release(OutputAdapter);
        if (Failed != NULL)
        {
            char Message[160];
            _snprintf(Message, sizeof(Message), "DWM: no output for %ls: %s failed, status 0x%08lx\n",
                      Layout.Device[Monitor], Failed, (ULONG)Claim);
            Message[sizeof(Message) - 1] = 0;
            DwmGpuLog(Message);
            DestroyExtraOutput(Index);
            continue;
        }
        ++State.ExtraCount;
        char Message[160];
        _snprintf(Message, sizeof(Message), "DWM: output %lu composes %ls, %ldx%ld at %ld,%ld, canvas %ld,%ld\n", Index + 1,
                  Layout.Device[Monitor], Width, Height, Screen.left, Screen.top, Output.Rect.left, Output.Rect.top);
        Message[sizeof(Message) - 1] = 0;
        DwmGpuLog(Message);
    }
}

static IDXGIAdapter1 *DeviceAdapter()
{
    IDXGIDevice *DxgiDevice = NULL;
    IDXGIAdapter *Adapter = NULL;
    IDXGIAdapter1 *Adapter1 = NULL;
    if (SUCCEEDED(State.Device->QueryInterface(IID_IDXGIDevice, (void **)&DxgiDevice)) &&
        SUCCEEDED(DxgiDevice->GetAdapter(&Adapter)))
        Adapter->QueryInterface(IID_IDXGIAdapter1, (void **)&Adapter1);
    Release(Adapter);
    Release(DxgiDevice);
    return Adapter1;
}

Surface *FindSurface(const DWM_WIN *Window, BOOL Client)
{
    Surface *Available = NULL, *Oldest = &State.Surfaces[0];
    for (ULONG Index = 0; Index < ARRAYSIZE(State.Surfaces); ++Index)
    {
        Surface *Slot = &State.Surfaces[Index];
        if (Slot->Image.Resource != NULL && Slot->SurfaceId == Window->SurfaceId && Slot->Client == Client)
            return Slot;
        if (Slot->Image.Resource == NULL && Available == NULL)
            Available = Slot;
        if (Slot->LastFrame < Oldest->LastFrame)
            Oldest = Slot;
    }
    if (Available != NULL)
        return Available;
    Oldest->Reset();
    ZeroMemory(Oldest, sizeof(*Oldest));
    return Oldest;
}

BOOL SurfaceCurrent(const Surface *Slot, const DWM_WIN *Window)
{
    return Slot->Image.Resource != NULL && Slot->SharedSource == NULL && Slot->Share == Window->BaseGlobalShare &&
           Slot->Generation == Window->Generation &&
           Slot->Image.Width == (LONG)Window->BaseWidth && Slot->Image.Height == (LONG)Window->BaseHeight;
}

Texture *UploadGdi(const DWM_WIN *Window, const BYTE *Pixels)
{
    if (Window->Generation == 0 || Window->BaseUpdateId == 0 ||
        Window->cx <= 0 || Window->cy <= 0 || Window->SourceX < 0 || Window->SourceY < 0 ||
        Window->BaseWidth > MAXLONG || Window->BaseHeight > MAXLONG ||
        (LONGLONG)Window->BaseWidth < (LONGLONG)Window->SourceX + Window->cx ||
        (LONGLONG)Window->BaseHeight < (LONGLONG)Window->SourceY + Window->cy ||
        Window->BaseFormat != DWM_DX_FORMAT_B8G8R8A8_UNORM ||
        Window->Stride != Window->BasePitch || Window->Stride > MAXLONG ||
        (ULONGLONG)Window->BaseWidth * sizeof(ULONG) > Window->Stride ||
        (ULONGLONG)Window->Stride * Window->BaseHeight > MAXULONG_PTR)
        return NULL;

    Surface *Slot = FindSurface(Window, FALSE);
    BOOL Current = SurfaceCurrent(Slot, Window);
    if (Current && Slot->UpdateId == Window->BaseUpdateId)
    {
        Slot->LastFrame = State.Frame;
        return &Slot->Image;
    }
    if (Pixels == NULL)
        return NULL;
    if (!Current)
        Release(Slot->SharedSource);

    RECT Dirty = {0, 0, (LONG)Window->BaseWidth, (LONG)Window->BaseHeight};
    if (Current && Slot->UpdateId == Window->BasePreviousUpdateId)
    {
        const RECTL *Bounds = &Window->BaseDirtyRect;
        if (Bounds->left < 0 || Bounds->top < 0 || Bounds->right > (LONG)Window->BaseWidth ||
            Bounds->bottom > (LONG)Window->BaseHeight || Bounds->left >= Bounds->right || Bounds->top >= Bounds->bottom)
            return NULL;
        SetRect(&Dirty, Bounds->left, Bounds->top, Bounds->right, Bounds->bottom);
    }
    DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_CPU_UPLOAD);
    BOOL Success;
    if (!Current)
    {
        Success = CreateTexture(Slot->Image, (LONG)Window->BaseWidth, (LONG)Window->BaseHeight, FALSE, Pixels,
                                Window->Stride);
    }
    else
    {
        D3D11_BOX Box = {(UINT)Dirty.left, (UINT)Dirty.top, 0, (UINT)Dirty.right, (UINT)Dirty.bottom, 1};
        const BYTE *Source = Pixels + (SIZE_T)Dirty.top * Window->Stride + (SIZE_T)Dirty.left * sizeof(ULONG);
        State.Context->UpdateSubresource(Slot->Image.Resource, 0, &Box, Source, Window->Stride, 0);
        Success = Result(State.Device->GetDeviceRemovedReason(), "GDI texture update");
    }
    DptEnd(&g_DwmPresentTrace, Trace, Success,
        Success ? (ULONGLONG)(Dirty.right - Dirty.left) * (Dirty.bottom - Dirty.top) * sizeof(ULONG) : 0);
    if (!Success)
        return NULL;
    Slot->SurfaceId = Window->SurfaceId;
    Slot->Client = FALSE;
    Slot->Share = Window->BaseGlobalShare;
    Slot->Generation = Window->Generation;
    Slot->UpdateId = Window->BaseUpdateId;
    Slot->LastFrame = State.Frame;
    return &Slot->Image;
}

ClientSource *ImportClientSource(const DWM_WIN *Window)
{
    if (Window->DxGeneration == 0)
        return NULL;
    ClientSource *Found = NULL, *Available = NULL, *Oldest = NULL, *OwnerOldest = NULL;
    ULONG OwnerCount = 0;
    for (ULONG Index = 0; Index < ARRAYSIZE(State.ClientSources); ++Index)
    {
        ClientSource *Source = &State.ClientSources[Index];
        if (Source->Resource == NULL)
        {
            if (Available == NULL)
                Available = Source;
        }
        else
        {
            if (Source->SurfaceId == Window->SurfaceId)
            {
                ++OwnerCount;
                if (Source->Share == Window->DxGlobalShare)
                {
                    Found = Source;
                    break;
                }
                if (Source->LastFrame != State.Frame &&
                    (OwnerOldest == NULL || State.Frame - Source->LastFrame > State.Frame - OwnerOldest->LastFrame))
                    OwnerOldest = Source;
            }
            if (Source->LastFrame != State.Frame &&
                (Oldest == NULL || State.Frame - Source->LastFrame > State.Frame - Oldest->LastFrame))
                Oldest = Source;
        }
    }
    /* DXGI has at most 16 swapchain buffers. Also bound same-size replacement
     * history when ResizeBuffers leaves the window's GDI generation intact. */
    ClientSource *Destination = Found ? Found : OwnerCount >= 16 ? OwnerOldest : Available ? Available : Oldest;
    if (Destination == NULL)
        return NULL;

    ID3D11Texture2D *Resource = Found ? Found->Resource : NULL;
    if (Resource == NULL && !Result(State.Device->OpenSharedResource((HANDLE)(ULONG_PTR)Window->DxGlobalShare,
        IID_ID3D11Texture2D, (void **)&Resource), "OpenSharedResource client"))
        return NULL;
    D3D11_TEXTURE2D_DESC Desc;
    Resource->GetDesc(&Desc);
    if (Desc.Width != Window->DxWidth || Desc.Height != Window->DxHeight ||
        Desc.MipLevels != 1 || Desc.ArraySize != 1 || Desc.SampleDesc.Count != 1 ||
        !(Desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) || Desc.Format != (DXGI_FORMAT)Window->DxFormat)
    {
        if (Found == NULL)
            Release(Resource);
        return NULL;
    }
    if (Found == NULL)
    {
        /* Holding an opened resource retains its shared handle and backing
         * allocation. DxGeneration identifies a publication registration and
         * changes when a swapchain selects another buffer; it is checked by
         * Import before copying, rather than reopening this same allocation.
         * Never evict an import read by the current frame before its EVENT. */
        Destination->Reset();
        Destination->Resource = Resource;
        Destination->SurfaceId = Window->SurfaceId;
        Destination->Share = Window->DxGlobalShare;
    }
    Destination->LastFrame = State.Frame;
    return Destination;
}

void PruneClientSources(const DWM_WIN *Windows, ULONG Count)
{
    if (State.WorkPending)
        return;
    for (ULONG Index = 0; Index < ARRAYSIZE(State.ClientSources); ++Index)
    {
        ClientSource *Source = &State.ClientSources[Index];
        if (Source->Resource == NULL)
            continue;
        D3D11_TEXTURE2D_DESC Desc;
        Source->Resource->GetDesc(&Desc);
        BOOL Present = FALSE;
        for (ULONG WindowIndex = 0; WindowIndex < Count; ++WindowIndex)
        {
            const DWM_WIN *Window = &Windows[WindowIndex];
            /* A GDI backing resize does not retire the client publication. */
            if (Window->SurfaceId == Source->SurfaceId &&
                Window->DxGlobalShare != 0 && Window->DxGeneration != 0 && Window->DxUpdateId != 0 &&
                Desc.Width == Window->DxWidth && Desc.Height == Window->DxHeight &&
                Desc.Format == (DXGI_FORMAT)Window->DxFormat)
            {
                Present = TRUE;
                break;
            }
        }
        if (!Present)
            Source->Reset();
    }
}

BOOL ForeignAdapter(const DWM_WIN *Window)
{
    return (Window->DxAdapterLuid.LowPart != 0 || Window->DxAdapterLuid.HighPart != 0) &&
           (Window->DxAdapterLuid.LowPart != State.AdapterLuid.LowPart ||
            Window->DxAdapterLuid.HighPart != State.AdapterLuid.HighPart);
}

void ReadPublication(const DWM_WIN *Window, BOOL Client, BOOL Success)
{
    MissedPublication *Missed = &State.Missed[Window->SurfaceId % DWM_MAX_SURFACES][Client != FALSE];
    if (Success)
    {
        Missed->Frame = 0;
        return;
    }
    if (Missed->Frame == 0 || Missed->Generation != Window->Generation)
    {
        Missed->Generation = Window->Generation;
        Missed->Frame = State.Frame;
    }
    State.PixelsPending |= Missed->Frame == State.Frame;
}

BOOL BaseUnreadable(const DWM_WIN *Window)
{
    const MissedPublication *Missed = &State.Missed[Window->SurfaceId % DWM_MAX_SURFACES][0];
    return Missed->Frame != 0 && Missed->Frame != State.Frame && Missed->Generation == Window->Generation;
}

BOOL PictureMissed(const DWM_WIN *Window)
{
    const MissedPublication *Missed = State.Missed[Window->SurfaceId % DWM_MAX_SURFACES];
    return (Missed[0].Frame != 0 && Missed[0].Generation == Window->Generation) ||
           (Missed[1].Frame != 0 && Missed[1].Generation == Window->Generation);
}

Texture *ImportForeign(const DWM_WIN *Window, DXGI_FORMAT Format)
{
    if (Window->DxUpdateId == 0)
        return NULL;
    Surface *Slot = FindSurface(Window, TRUE);
    if (Slot->Image.Resource == NULL || Slot->Share != Window->DxGlobalShare ||
        Slot->Generation != Window->DxGeneration || Slot->UpdateId != Window->DxUpdateId)
    {
        ULONG Pitch;
        const BYTE *Pixels = DwmDxGetSurfacePixels(Window, &Pitch);
        ReadPublication(Window, TRUE, Pixels != NULL);
        if (Pixels == NULL || Pitch < Window->DxWidth * sizeof(ULONG) ||
            !EnsureTexture(Slot->Image, (LONG)Window->DxWidth, (LONG)Window->DxHeight, FALSE,
                           Window->DxPitch == 0 ? DXGI_FORMAT_B8G8R8A8_UNORM : Format))
            return NULL;
        UnbindTextures();
        State.Context->UpdateSubresource(Slot->Image.Resource, 0, NULL, Pixels, Pitch, 0);
        State.WorkPending = TRUE;
        Slot->Share = Window->DxGlobalShare;
        Slot->Generation = Window->DxGeneration;
        Slot->SurfaceId = Window->SurfaceId;
        Slot->Client = TRUE;
        Slot->UpdateId = Window->DxUpdateId;
    }
    Slot->LastFrame = State.Frame;
    return &Slot->Image;
}

/* A retained publication is sampled where its producer left it, with no
 * copy. DWM holds it until a later frame reports a newer one. */
Texture *ImportRetained(const DWM_WIN *Window)
{
    if (Window->DxUpdateId == 0)
        return NULL;
    ClientSource *Source = ImportClientSource(Window);
    if (Source == NULL)
        return NULL;
    if (Source->Sampled.View == NULL &&
        !Result(State.Device->CreateShaderResourceView(Source->Resource, NULL, &Source->Sampled.View),
                "CreateShaderResourceView client"))
        return NULL;
    Source->Sampled.Resource = Source->Resource;
    Source->Sampled.Width = (LONG)Window->DxWidth;
    Source->Sampled.Height = (LONG)Window->DxHeight;
    Source->Sampled.Format = (DXGI_FORMAT)Window->DxFormat;
    return &Source->Sampled;
}

/* The picture the last frame drew for a window, while it is still the one the window reports. */
Surface *DrawnSurface(const DWM_WIN *Window, BOOL Client)
{
    Surface *Slot = FindSurface(Window, Client);
    if (Slot->Image.Resource == NULL || Slot->UpdateId != (Client ? Window->DxUpdateId : Window->BaseUpdateId))
        return NULL;
    if (!Client && Window->BaseGlobalShare == 0)
        return SurfaceCurrent(Slot, Window) ? Slot : NULL;
    return Slot->Share == (Client ? Window->DxGlobalShare : Window->BaseGlobalShare) &&
           Slot->Generation == (Client ? Window->DxGeneration : Window->BaseGeneration) ? Slot : NULL;
}

/* The adapter of the main display can refuse shared surfaces, and then that of another display creates them. */
BOOL ForeignShare(const Surface *Slot, const DWM_WIN *Window)
{
    LUID Luid;

    if (Slot->Image.Resource != NULL && Slot->Share == Window->BaseGlobalShare && Slot->Generation == Window->BaseGeneration)
        return Slot->SharedSource == NULL;
    return DwmDxGetShareAdapter(Window->BaseGlobalShare, &Luid) &&
           (Luid.LowPart != State.AdapterLuid.LowPart || Luid.HighPart != State.AdapterLuid.HighPart);
}

/* A retained frame belongs to its producer, so a window that closes leaves a copy of it. */
Surface *CopyRetained(const DWM_WIN *Window, ULONG KeptId)
{
    ClientSource *Source = NULL;
    for (ULONG Index = 0; Source == NULL && Index < ARRAYSIZE(State.ClientSources); ++Index)
        if (State.ClientSources[Index].Resource != NULL && State.ClientSources[Index].SurfaceId == Window->SurfaceId &&
            State.ClientSources[Index].Share == Window->DxGlobalShare)
            Source = &State.ClientSources[Index];
    DWM_WIN Kept = *Window;
    Kept.SurfaceId = KeptId;
    Surface *Slot = Source != NULL ? FindSurface(&Kept, TRUE) : NULL;
    D3D11_TEXTURE2D_DESC Desc;
    if (Slot == NULL)
        return NULL;
    Source->Resource->GetDesc(&Desc);
    if (Desc.Width != Window->DxWidth || Desc.Height != Window->DxHeight || Desc.Format != (DXGI_FORMAT)Window->DxFormat ||
        !EnsureTexture(Slot->Image, (LONG)Desc.Width, (LONG)Desc.Height, FALSE, Desc.Format))
        return NULL;
    UnbindTextures();
    State.Context->CopyResource(Slot->Image.Resource, Source->Resource);
    State.WorkPending = TRUE;
    Slot->Share = Window->DxGlobalShare;
    Slot->Generation = Window->DxGeneration;
    Slot->UpdateId = Window->DxUpdateId;
    Slot->Client = TRUE;
    Slot->LastFrame = State.Frame;
    return Slot;
}

Texture *Import(const DWM_WIN *Window, BOOL Client)
{
    if (Window->SurfaceId >= DWM_MAX_SURFACES && Window->SurfaceId < DWM_MAX_SURFACES + DWM_MAX_CLOSED_WINDOWS)
    {
        Surface *Kept = DrawnSurface(Window, Client);
        if (Kept == NULL)
            return NULL;
        Kept->LastFrame = State.Frame;
        return &Kept->Image;
    }
    ULONG Share = Client ? Window->DxGlobalShare : Window->BaseGlobalShare;
    ULONG Generation = Client ? Window->DxGeneration : Window->BaseGeneration;
    ULONG Width = Client ? Window->DxWidth : Window->BaseWidth;
    ULONG Height = Client ? Window->DxHeight : Window->BaseHeight;
    ULONG Format = Client ? Window->DxFormat : Window->BaseFormat;
    if (Share == 0 || Generation == 0 || Width == 0 || Height == 0 ||
        Width > MAXLONG || Height > MAXLONG ||
        (Format != DWM_DX_FORMAT_B8G8R8A8_UNORM &&
         (!Client || (Format != DWM_DX_FORMAT_R8G8B8A8_UNORM && Format != DWM_DX_FORMAT_R10G10B10A2_UNORM &&
                      Format != DWM_DX_FORMAT_R16G16B16A16_FLOAT))))
        return NULL;
    if (!Client && ((LONGLONG)Width < (LONGLONG)Window->SourceX + Window->cx ||
                    (LONGLONG)Height < (LONGLONG)Window->SourceY + Window->cy))
        return NULL;
    if (Client && ForeignAdapter(Window))
        return ImportForeign(Window, (DXGI_FORMAT)Format);
    if (Client && (Window->LayerFlags & DWM_WINDOW_DX_RETAINED))
        return ImportRetained(Window);
    Surface *Slot = FindSurface(Window, Client);
    if (Client)
    {
        if (Window->DxUpdateId == 0)
            return NULL;
        ClientSource *Source = ImportClientSource(Window);
        if (Source == NULL)
            return NULL;
        if (Slot->Share != Share || Slot->Generation != Generation || Slot->UpdateId != Window->DxUpdateId)
        {
            if (!EnsureTexture(Slot->Image, Width, Height, FALSE, (DXGI_FORMAT)Format))
                return NULL;
            /* A consumed producer may immediately render into this buffer
             * again. Retain a GPU-owned snapshot so unrelated desktop damage
             * keeps drawing the last published pixels until its next update.
             * GDI front/back generation changes do not publish client pixels. */
            UnbindTextures();
            State.Context->CopyResource(Slot->Image.Resource, Source->Resource);
            State.WorkPending = TRUE;
            State.ClientCopiesUnfenced |= !State.CopyingClients;
            if (!Result(State.Device->GetDeviceRemovedReason(), "Client texture snapshot"))
                return NULL;
            Slot->Share = Share;
            Slot->Generation = Generation;
            Slot->SurfaceId = Window->SurfaceId;
            Slot->Client = TRUE;
            Slot->UpdateId = Window->DxUpdateId;
        }
        Slot->LastFrame = State.Frame;
        return &Slot->Image;
    }
    if (Window->BaseUpdateId == 0)
        return NULL;
    if (ForeignShare(Slot, Window))
    {
        const BYTE *Pixels = NULL;
        if (!SurfaceCurrent(Slot, Window) || Slot->UpdateId != Window->BaseUpdateId)
        {
            Pixels = DwmDxGetRedirectionSnapshot(Window);
            ReadPublication(Window, FALSE, Pixels != NULL);
        }
        return UploadGdi(Window, Pixels);
    }
    if (Slot->SharedSource == NULL || Slot->Share != Share || Slot->Generation != Generation ||
        Slot->Image.Width != (LONG)Width || Slot->Image.Height != (LONG)Height)
    {
        Slot->Reset();
        if (!Result(State.Device->OpenSharedResource((HANDLE)(ULONG_PTR)Share,
            IID_ID3D11Texture2D, (void **)&Slot->SharedSource), "OpenSharedResource"))
            return NULL;
        D3D11_TEXTURE2D_DESC Desc;
        Slot->SharedSource->GetDesc(&Desc);
        if (Desc.Width != Width || Desc.Height != Height || Desc.MipLevels != 1 || Desc.ArraySize != 1 ||
            Desc.SampleDesc.Count != 1 || !(Desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) ||
            (Desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM && Desc.Format != DXGI_FORMAT_B8G8R8X8_UNORM))
        {
            Slot->Reset();
            return NULL;
        }
        if (!CreateTexture(Slot->Image, Width, Height, FALSE, NULL, 0, Desc.Format))
        {
            Slot->Reset();
            return NULL;
        }
        Slot->SurfaceId = Window->SurfaceId;
        Slot->Client = Client;
        Slot->Share = Share;
        Slot->Generation = Generation;
        Slot->UpdateId = 0;
    }
    if (Slot->UpdateId != Window->BaseUpdateId)
    {
        /* Keep unchanged GDI publications in a GPU-owned texture. */
        UnbindTextures();
        State.Context->CopyResource(Slot->Image.Resource, Slot->SharedSource);
        State.WorkPending = TRUE;
        if (!Result(State.Device->GetDeviceRemovedReason(), "GDI texture snapshot"))
            return NULL;
        Slot->UpdateId = Window->BaseUpdateId;
    }
    Slot->LastFrame = State.Frame;
    return &Slot->Image;
}

void BuildWeights(ULONG Radius, Constants &Data)
{
    FLOAT Weights[65];
    Radius = min(Radius, 64u);
    const double Sigma = max(Radius / 3.0, 0.5);
    double Sum = 0;
    for (ULONG Index = 0; Index <= Radius; ++Index)
    {
        Weights[Index] = (FLOAT)exp(-(double)Index * Index / (2 * Sigma * Sigma));
        Sum += Weights[Index] * (Index ? 2 : 1);
    }
    Data.Taps[0][0] = (FLOAT)(Weights[0] / Sum);
    ULONG Count = 1;
    for (ULONG Index = 1; Index <= Radius; Index += 2)
    {
        FLOAT Weight = Weights[Index] + (Index < Radius ? Weights[Index + 1] : 0);
        Data.Taps[Count][0] = (FLOAT)(Weight / Sum);
        Data.Taps[Count][1] = Index + (Index < Radius ? Weights[Index + 1] / Weight : 0);
        ++Count;
    }
    Data.Filter[2] = (FLOAT)Count;
}

/* An earlier result of this capture that still matches this frame's lower
 * scene. */
BlurTarget *CachedBlur(const RECT &Bounds, ULONG Radius, ULONG Call, const ShownParts &Shown)
{
    if (!State.BlurOwnerValid)
        return NULL;
    for (ULONG Index = 0; Index < ARRAYSIZE(State.Blurs); ++Index)
    {
        BlurTarget *Target = &State.Blurs[Index];
        /* A later capture also samples the layers its owner drew first. */
        if (Target->Valid && Target->ValidFrame == State.Frame && Target->Call == Call &&
            Target->Radius == Radius && EqualRect(&Target->Bounds, &Bounds) && Target->Shown.Count == Shown.Count &&
            memcmp(Target->Shown.Parts, Shown.Parts, Shown.Count * sizeof(RECT)) == 0 &&
            memcmp(&Target->Owner, &State.BlurOwner, sizeof(Target->Owner)) == 0 &&
            (Call == 0 || (Target->OwnerBase == State.BlurOwnerBase &&
                           Target->OwnerClient == State.BlurOwnerClient)))
        {
            Target->Frame = State.Frame;
            Target->LastUse = ++State.BlurUse;
            ++(Target->Stale != 0 ? State.Filtered : State.Reused);
            return Target;
        }
    }
    return NULL;
}

BOOL KawasePass(Texture &Target, LONG Width, LONG Height, const Texture &Source, const RECT &Region,
                ULONG Offset, BOOL Down, const RECT *Final = NULL)
{
    Constants Data = {};
    RECT Clip = {0, 0, Width, Height};

    SetRectangle(Data, 0, 0, Width, Height);
    SetSampleRegion(Data, Source, Region);
    Data.Filter[0] = 0.5f * Offset / Source.Width;
    Data.Filter[1] = 0.5f * Offset / Source.Height;
    Data.Filter[2] = (FLOAT)DwmKawaseTaps(Down, Data.Taps);
    if (Final != NULL)
    {
        Data.Flags[2] = 1.0f;
        Data.CaptureRect[0] = (FLOAT)Final->left;
        Data.CaptureRect[1] = (FLOAT)Final->top;
        Data.Extra[0] = (FLOAT)DWM_KAWASE_NOISE;
        Data.Extra[1] = DWM_KAWASE_SATURATION / 100.0f;
        Data.Extra[2] = (FLOAT)max(1u, State.Scene.Space.BlurRadius / DWM_BLUR_RADIUS_96);
    }
    return Draw(Target, DwmShaderKawase, Clip, Data, Source.View);
}

BOOL FilterKawase(BlurTarget *Target, const RECT &Bounds)
{
    DWM_KAWASE_STEP Step = DwmKawaseStep(DWM_KAWASE_STRENGTH);
    LONG Width = Bounds.right - Bounds.left, Height = Bounds.bottom - Bounds.top;
    const Texture *Source = &State.Canvas;
    RECT Region = Bounds;
    ULONG Level;

    static_assert(ARRAYSIZE(State.FilterLevels) >= DWM_KAWASE_MAX_LEVELS, "one texture per level");
    for (Level = 1; Level <= Step.Iterations; ++Level)
    {
        Texture &Next = State.FilterLevels[Level - 1];
        LONG W = DwmKawaseLevelSize(Width, Level), H = DwmKawaseLevelSize(Height, Level);

        if (!EnsureScratch(Next, W, H, TRUE) || !KawasePass(Next, W, H, *Source, Region, Step.Offset, TRUE))
            return FALSE;
        Source = &Next;
        SetRect(&Region, 0, 0, W, H);
    }
    for (Level = Step.Iterations; Level >= 2; --Level)
    {
        Texture &Next = State.FilterLevels[Level - 2];
        LONG W = DwmKawaseLevelSize(Width, Level - 1), H = DwmKawaseLevelSize(Height, Level - 1);

        if (!KawasePass(Next, W, H, *Source, Region, Step.Offset, FALSE))
            return FALSE;
        Source = &Next;
        SetRect(&Region, 0, 0, W, H);
    }
    Target->Width = Width;
    Target->Height = Height;
    return EnsureScratch(Target->Result, Width, Height, TRUE) &&
           KawasePass(Target->Result, Width, Height, *Source, Region, Step.Offset, FALSE, &Bounds);
}

void BuildGaussian(FLOAT Sigma, Constants &Data)
{
    LONG Radius = min((LONG)ceilf(3.0f * Sigma), 2 * ((LONG)ARRAYSIZE(Data.Taps) - 1));
    FLOAT Total = 1.0f;
    ULONG Count = 1;

    ZeroMemory(Data.Taps, sizeof(Data.Taps));
    for (LONG Tap = 1; Tap <= Radius; ++Tap)
        Total += 2.0f * expf(-0.5f * (Tap / Sigma) * (Tap / Sigma));
    Data.Taps[0][0] = 1.0f / Total;
    for (LONG Tap = 1; Tap <= Radius; Tap += 2)
    {
        FLOAT First = expf(-0.5f * (Tap / Sigma) * (Tap / Sigma));
        FLOAT Second = Tap < Radius ? expf(-0.5f * ((Tap + 1) / Sigma) * ((Tap + 1) / Sigma)) : 0.0f;

        Data.Taps[Count][0] = (First + Second) / Total;
        Data.Taps[Count][1] = Tap + Second / (First + Second);
        ++Count;
    }
    Data.Filter[2] = (FLOAT)Count;
}

/* The texels of a Width x Height picture of Bounds that show Part, with Margin more on each side */
RECT FilterPart(const RECT &Part, const RECT &Bounds, LONG Width, LONG Height, LONG Margin)
{
    LONG FromWidth = Bounds.right - Bounds.left, FromHeight = Bounds.bottom - Bounds.top;
    RECT Texels = {max(MulDiv(Part.left - Bounds.left, Width, FromWidth) - Margin, 0),
                   max(MulDiv(Part.top - Bounds.top, Height, FromHeight) - Margin, 0),
                   min(MulDiv(Part.right - Bounds.left, Width, FromWidth) + Margin, Width),
                   min(MulDiv(Part.bottom - Bounds.top, Height, FromHeight) + Margin, Height)};

    return Texels;
}

BOOL FilterCopy(Texture &Target, LONG Width, LONG Height, const Texture &Source, const RECT &Region,
                const RECT *Part = NULL)
{
    Constants Data = {};
    RECT Clip = {0, 0, Width, Height};

    if (Part != NULL)
        Clip = *Part;

    if (!EnsureScratch(Target, Width, Height, TRUE))
        return FALSE;
    SetRectangle(Data, 0, 0, Width, Height);
    SetSampleRegion(Data, Source, Region);
    Data.Taps[0][0] = 1.0f;
    Data.Filter[2] = 1.0f;
    return Draw(Target, Filter, Clip, Data, Source.View);
}

/* Averages Step x Step texels of Region into each texel of a picture of 1/Step the size, two texels a read */
BOOL FilterReduce(Texture &Target, LONG Width, LONG Height, const Texture &Source, const RECT &Region, ULONG Step)
{
    const RECT Clip = {0, 0, Width, Height};
    const ULONG Reads = Step / 2;
    Constants Data = {};

    if (!EnsureScratch(Target, Width, Height, TRUE))
        return FALSE;
    SetRectangle(Data, 0, 0, Width, Height);
    SetSampleRegion(Data, Source, Region);
    Data.Filter[0] = 1.0f / Source.Width;
    Data.Filter[1] = 1.0f / Source.Height;
    Data.Filter[2] = (FLOAT)(Reads * Reads);
    for (ULONG Tap = 0; Tap < Reads * Reads; ++Tap)
    {
        Data.Taps[Tap][0] = 2.0f * (Tap % Reads) + 1.0f - Reads;
        Data.Taps[Tap][1] = 2.0f * (Tap / Reads) + 1.0f - Reads;
        Data.Taps[Tap][2] = 1.0f / (Reads * Reads);
    }
    return Draw(Target, DwmShaderKawase, Clip, Data, Source.View);
}

/* Only the taps that can leave the filtered region pay for the mirror at its edges. */
BOOL DrawMirrored(Texture &Target, const RECT &Clip, LONG Extent, LONG Reach, BOOL Vertical, Constants &Data,
                  const Texture &Source)
{
    LONG Start = Vertical ? Clip.top : Clip.left, Stop = Vertical ? Clip.bottom : Clip.right;
    LONG First = min(max(Start, Reach), Stop), Last = max(min(Stop, Extent - Reach), First);
    LONG Edges[] = {Start, First, Last, Stop};

    for (ULONG Index = 0; Index < 3; ++Index)
    {
        RECT Part = Clip;

        (Vertical ? Part.top : Part.left) = Edges[Index];
        (Vertical ? Part.bottom : Part.right) = Edges[Index + 1];
        Data.Flags[0] = Index != 1;
        if (!Draw(Target, Filter, Part, Data, Source.View))
            return FALSE;
    }
    return TRUE;
}

/* Each layer blurs what the layers before it left and shows under its own
 * gradient, mirrored at the edges of the captured region. */
BOOL FilterProgressive(BlurTarget *Target, const RECT &Bounds)
{
    const DWM_WIN *Window = &State.BlurOwner;
    LONG Width = Bounds.right - Bounds.left, Height = Bounds.bottom - Bounds.top;
    ULONG Strength = DWM_PROGRESSIVE_STRENGTH(Window->ProgressiveBlur);

    Target->Width = Width;
    Target->Height = Height;
    if (!EnsureScratch(Target->Result, Width, Height, TRUE))
        return FALSE;
    D3D11_BOX Box = {(UINT)Bounds.left, (UINT)Bounds.top, 0, (UINT)Bounds.right, (UINT)Bounds.bottom, 1};
    State.Context->CopySubresourceRegion(Target->Result.Resource, 0, 0, 0, 0, State.Canvas.Resource, 0, &Box);
    LONG Offset = Bounds.top - (Window->y - State.Scene.Space.OriginY);
    BOOL Bottom = DWM_PROGRESSIVE_SIDE(Window->ProgressiveBlur) == DWM_PROGRESSIVE_BOTTOM;
    for (ULONG Layer = 0; Strength != 0 && Layer < 5; ++Layer)
    {
        double Sigma = (double)Strength / (double)(1u << (4 - Layer));
        const Texture *Source = &Target->Result;
        LONG W = Width, H = Height, First, End;
        RECT Region = {0, 0, W, H};
        Constants Data = {};

        DwmProgressiveLayerRows(Layer, Window->cy, Bottom, &First, &End);
        First = max(First - Offset, 0L);
        End = min(End - Offset, Height);
        if (First >= End)
            continue;

        static_assert((1u << (2 * DWM_PROGRESSIVE_HALVINGS - 2)) <= ARRAYSIZE(Data.Taps), "one tap per read of a reduced texel");
        ULONG Halvings = DwmGaussianHalvings(Sigma, DWM_PROGRESSIVE_HALVINGS);

        if (Halvings != 0)
        {
            ULONG Step = 1u << Halvings;

            W = (W + Step - 1) / Step;
            H = (H + Step - 1) / Step;
            if (!FilterReduce(State.FilterLevels[0], W, H, *Source, Region, Step))
                return FALSE;
            Source = &State.FilterLevels[0];
            SetRect(&Region, 0, 0, W, H);
        }
        Sigma = sqrt(Sigma * Sigma - DwmGaussianHalvedVariance(Halvings)) / (double)(1u << Halvings);
        Texture &Horizontal = Target->Horizontal, &Vertical = State.FilterLevels[ARRAYSIZE(State.FilterLevels) - 1];
        if (!EnsureScratch(Horizontal, W, H, TRUE) || !EnsureScratch(Vertical, W, H, TRUE))
            return FALSE;

        LONG Reach = (LONG)ceil(3.0 * Sigma) + 2;
        RECT Shown = {0, max(MulDiv(First, H, Height) - 2, 0), W, min(MulDiv(End, H, Height) + 2, H)};
        RECT Read = {0, max(Shown.top - Reach, 0L), W, min(Shown.bottom + Reach, H)};
        SetRectangle(Data, 0, 0, W, H);
        BuildGaussian((FLOAT)Sigma, Data);
        SetSampleRegion(Data, *Source, Region);
        Data.Filter[0] = 1.0f / Source->Width;
        if (!DrawMirrored(Horizontal, Read, W, Reach, FALSE, Data, *Source))
            return FALSE;
        SetSampleRegion(Data, Horizontal, Region);
        Data.Filter[0] = 0;
        Data.Filter[1] = 1.0f / Horizontal.Height;
        if (!DrawMirrored(Vertical, Shown, H, Reach, TRUE, Data, Horizontal))
            return FALSE;

        RECT Rows = {0, First, Width, End};
        ZeroMemory(&Data, sizeof(Data));
        SetRectangle(Data, 0, 0, Width, Height);
        SetSampleRegion(Data, Vertical, Region);
        Data.CaptureRect[1] = (FLOAT)Offset;
        Data.Extra[0] = (FLOAT)Window->cy;
        Data.Extra[1] = (FLOAT)Bottom;
        Data.Extra[2] = (FLOAT)Layer;
        if (!Draw(Target->Result, DwmShaderProgressive, Rows, Data, Vertical.View, NULL, TRUE, TRUE))
            return FALSE;
    }
    return TRUE;
}

BOOL FilterGaussian(BlurTarget *Target, const RECT &Bounds, ULONG Radius, BOOL Mirror, const ShownParts &Shown)
{
    LONG Width = Bounds.right - Bounds.left, Height = Bounds.bottom - Bounds.top;
    ULONG Scale = DwmGaussianScale(Radius);
    LONG FilterWidth = (Width + Scale - 1) / Scale, FilterHeight = (Height + Scale - 1) / Scale;
    const Texture *Source = &State.Canvas;
    RECT Region = Bounds;
    LONG Reach = (LONG)((Radius + Scale - 1) / Scale) + 2;
    RECT Clips[ARRAYSIZE(Shown.Parts)], Rows[ARRAYSIZE(Shown.Parts)];
    ULONG Part;

    assert(Shown.Count != 0);
    assert(Shown.Count <= ARRAYSIZE(Shown.Parts));
    for (Part = 0; Part < Shown.Count; ++Part)
    {
        Clips[Part] = FilterPart(Shown.Parts[Part], Bounds, FilterWidth, FilterHeight, 2);
        SetRect(&Rows[Part], Clips[Part].left, max(Clips[Part].top - Reach, 0L), Clips[Part].right,
                min(Clips[Part].bottom + Reach, FilterHeight));
    }

    /* The first pass already halves its source: a smaller target needs the canvas halved before it */
    if (Scale > 2)
    {
        LONG HalfWidth = (Width + 1) / 2, HalfHeight = (Height + 1) / 2;
        const RECT Whole = {0, 0, FilterWidth, FilterHeight};
        RECT Read[ARRAYSIZE(Shown.Parts)];

        for (Part = 0; Part < Shown.Count; ++Part)
        {
            SetRect(&Read[Part], max(Clips[Part].left - Reach - 2, 0L), max(Rows[Part].top - 2, 0L),
                    min(Clips[Part].right + Reach + 2, FilterWidth), min(Rows[Part].bottom + 2, FilterHeight));
            const RECT HalfRead = FilterPart(Read[Part], Whole, HalfWidth, HalfHeight, 2);

            if (!FilterCopy(State.FilterLevels[0], HalfWidth, HalfHeight, *Source, Region, &HalfRead))
                return FALSE;
        }
        Source = &State.FilterLevels[0];
        SetRect(&Region, 0, 0, HalfWidth, HalfHeight);
        for (Part = 0; Part < Shown.Count; ++Part)
        {
            if (!FilterCopy(State.FilterLevels[1], FilterWidth, FilterHeight, *Source, Region, &Read[Part]))
                return FALSE;
        }
        Source = &State.FilterLevels[1];
        SetRect(&Region, 0, 0, FilterWidth, FilterHeight);
    }
    if (!EnsureScratch(Target->Horizontal, FilterWidth, FilterHeight, TRUE) ||
        !EnsureScratch(Target->Result, FilterWidth, FilterHeight, TRUE))
        return FALSE;
    /* The source is the composed lower scene in the canvas, or its reduced
     * copy; nothing draws over it before this capture is filtered. */
    Constants Data = {};
    SetRectangle(Data, 0, 0, FilterWidth, FilterHeight);
    BuildWeights((Radius + Scale - 1) / Scale, Data);
    SetSampleRegion(Data, *Source, Region);
    Data.Filter[0] = Data.SampleExtent[0] / FilterWidth;
    for (Part = 0; Part < Shown.Count; ++Part)
    {
        Constants Pass = Data;

        if (Mirror ? !DrawMirrored(Target->Horizontal, Rows[Part], FilterWidth, Reach, FALSE, Pass, *Source) :
                     !Draw(Target->Horizontal, Filter, Rows[Part], Pass, Source->View))
            return FALSE;
    }
    SetSampleExtent(Data, Target->Horizontal, FilterWidth, FilterHeight);
    Data.Filter[0] = 0;
    Data.Filter[1] = Data.SampleExtent[1] / FilterHeight;
    for (Part = 0; Part < Shown.Count; ++Part)
    {
        Constants Pass = Data;

        if (Mirror ? !DrawMirrored(Target->Result, Clips[Part], FilterHeight, Reach, TRUE, Pass, Target->Horizontal) :
                     !Draw(Target->Result, Filter, Clips[Part], Pass, Target->Horizontal.View))
            return FALSE;
    }
    Target->Width = FilterWidth;
    Target->Height = FilterHeight;
    return TRUE;
}

BlurTarget *FilterCaptureImpl(const RECT &Bounds, ULONG Radius, ULONG Call, const ShownParts &Shown)
{
    BlurTarget *Oldest = NULL, *Reusable = NULL;
    for (ULONG Index = 0; Index < ARRAYSIZE(State.Blurs); ++Index)
    {
        BlurTarget *Target = &State.Blurs[Index];
        /* A pinned result is still owed to a window that skipped its capture. */
        if (Target->Pinned)
            continue;
        if (Target->Frame != State.Frame && Target->Call == Call &&
            Target->Owner.SurfaceId == State.BlurOwner.SurfaceId &&
            (Reusable == NULL || Target->LastUse > Reusable->LastUse))
            Reusable = Target;
        if (Oldest == NULL || Target->LastUse < Oldest->LastUse)
            Oldest = Target;
    }
    /* Invalid pixels can still use the owner's previous texture storage. */
    BlurTarget *Target = Reusable ? Reusable : Oldest;
    Target->Valid = FALSE;
    Target->Owner = State.BlurOwner;
    BOOL Filtered = (Radius & DWM_BACKDROP_FILTER_KAWASE) ? FilterKawase(Target, Bounds) :
                    (Radius & DWM_BACKDROP_FILTER_PROGRESSIVE) ? FilterProgressive(Target, Bounds) :
                    FilterGaussian(Target, Bounds, Radius & DWM_BACKDROP_FILTER_RADIUS,
                                   (Radius & DWM_BACKDROP_FILTER_MIRROR) != 0, Shown);
    if (!Filtered)
        return NULL;
    Target->Bounds = Bounds;
    Target->Shown = Shown;
    Target->Stale = 0;
    Target->Radius = Radius;
    Target->Call = Call;
    Target->Frame = State.Frame;
    Target->ValidFrame = State.Frame;
    Target->OwnerBase = State.BlurOwnerBase;
    Target->OwnerClient = State.BlurOwnerClient;
    Target->LastUse = ++State.BlurUse;
    Target->Valid = State.BlurOwnerValid;
    ++State.Filtered;
    return Target;
}

/* The canvas holds this frame's lower scene only around the stale parts. */
BlurTarget *RefreshBlur(BlurTarget *Target, const ShownParts &Stale)
{
    assert((Target->Radius & ~DWM_BACKDROP_FILTER_RADIUS) == 0);
    assert(Target->Call == 0);
    Target->Valid = FilterGaussian(Target, Target->Bounds, Target->Radius, FALSE, Stale);
    Target->Stale = 0;
    return Target->Valid ? Target : NULL;
}

BlurTarget *FilterCapture(const RECT &Bounds, ULONG Radius, const RECT *Parts = NULL, ULONG PartCount = 0)
{
    ULONG Call = State.BlurCall++;
    ULONGLONG Pixels = 0;
    ShownParts Shown = {}, Stale = {};

    assert(PartCount <= ARRAYSIZE(Shown.Parts));
    for (ULONG Part = 0; Part < PartCount; ++Part)
        Shown.Count += IntersectRect(&Shown.Parts[Shown.Count], &Bounds, &Parts[Part]) != FALSE;
    if (Shown.Count == 0)
        Shown.Parts[Shown.Count++] = Bounds;
    BlurTarget *Target = CachedBlur(Bounds, Radius, Call, Shown);
    if (Target != NULL && Target->Stale == 0)
    {
        DptCount(&g_DwmPresentTrace, DPT_BLUR_HIT,
                 (ULONGLONG)(Bounds.right - Bounds.left) * (Bounds.bottom - Bounds.top) * 4);
        return Target;
    }
    assert(Target == NULL || Target->Stale >> Shown.Count == 0);
    for (ULONG Part = 0; Part < Shown.Count; ++Part)
    {
        const RECT &Strip = Shown.Parts[Part];

        if (Target != NULL && !(Target->Stale & (1u << Part)))
            continue;
        Stale.Parts[Stale.Count++] = Strip;
        Pixels += (ULONGLONG)(Strip.right - Strip.left) * (Strip.bottom - Strip.top);
    }
    DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_BLUR_FILTER);
    Target = Target != NULL ? RefreshBlur(Target, Stale) : FilterCaptureImpl(Bounds, Radius, Call, Shown);
    DptEnd(&g_DwmPresentTrace, Trace, Target != NULL, Target != NULL ? Pixels * 4 : 0);
    return Target;
}

void ComposedFrameBorders(const DWM_WIN *Window, RECT *Borders)
{
    LONG RightMargin = max(0L, Window->cx - Window->ClientX - Window->ClientWidth);
    LONG BottomMargin = max(0L, Window->cy - Window->ClientY - Window->ClientHeight);

    Borders->top = (Window->ChromeFlags & (DWM_CHROME_DWM_CAPTION | DWM_CHROME_HAS_CAPTION)) ==
                       (DWM_CHROME_DWM_CAPTION | DWM_CHROME_HAS_CAPTION)
                       ? (Window->CaptionHeight > 0 ? Window->CaptionHeight : Window->ClientY)
                       : 0;
    Borders->left = Window->FrameBorderX > 0
                        ? min(Window->FrameBorderX, max(0L, Window->ClientX))
                        : max(0L, Window->ClientX);
    Borders->right = min(Window->FrameBorderX > 0 ? Window->FrameBorderX : Borders->left, RightMargin);
    Borders->bottom = min(Window->FrameBorderY > 0 ? Window->FrameBorderY : Borders->left, BottomMargin);
}

BOOL DrawLayer(const DWM_WIN *Window, const BYTE *Pixels, BOOL Client, LONG OriginX, LONG OriginY,
                 Texture *Prepared = NULL, const RECT *Limit = NULL)
{
    DWM_GPU_WINDOW_GEOMETRY Geometry, Owner;
    if (!DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry))
        return TRUE;
    Owner = Geometry;
    if (Client && !DwmGpuClientGeometry(Window, &Owner, &Geometry))
        return TRUE;
    RECT Bounds;
    if (!DwmGpuDamageBounds(&Bounds, State.Width, State.Height, Geometry.Left, Geometry.Top,
        Geometry.Left + Geometry.Width, Geometry.Top + Geometry.Height) ||
        (Client && !DwmGpuClipClient(Window, &Owner, &Bounds)) ||
        (Limit != NULL && !IntersectRect(&Bounds, &Bounds, Limit)) ||
        !DrawIntersects(Bounds))
        return TRUE;
    /* Unified DWM GPU frame: unconditionally clip outer non-client borders out of
     * the GDI redirection bitmap for ALL DWM-framed top-level windows via one
     * theme-agnostic ownership flag (DWM_CHROME_DWM_FRAME).
     * Menu bars [CaptionHeight..ClientY) and scrollbars inside the frame are preserved. */
    if (!Client && (Window->ChromeFlags & DWM_CHROME_DWM_FRAME) != 0)
    {
        RECT Borders;

        ComposedFrameBorders(Window, &Borders);
        if (Borders.top > 0)
            Bounds.top = max(Bounds.top, (LONG)(Geometry.Top + Borders.top));
        if (Borders.left > 0)
            Bounds.left = max(Bounds.left, (LONG)(Geometry.Left + Borders.left));
        if (Borders.right > 0)
            Bounds.right = min(Bounds.right, (LONG)(Geometry.Left + Geometry.Width - Borders.right));
        if (Borders.bottom > 0)
            Bounds.bottom = min(Bounds.bottom, (LONG)(Geometry.Top + Geometry.Height - Borders.bottom));
        if (Bounds.left >= Bounds.right || Bounds.top >= Bounds.bottom || !DrawIntersects(Bounds))
            return TRUE;
    }
    FLOAT Alpha = (Window->LayerFlags & DWM_LWA_ALPHA) ? min(Window->Alpha, 255u) / 255.0f : 1.0f;
    if (Alpha == 0)
        return TRUE;
    Texture *Image = Prepared;
    if (Image == NULL)
    {
        DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_TEXTURE);
        Image = !Client && Window->BaseGlobalShare == 0 ? UploadGdi(Window, Pixels) : Import(Window, Client);
        DptEnd(&g_DwmPresentTrace, Trace, Image != NULL, 0);
    }
    if (Image == NULL)
        return !Client && Window->BaseGlobalShare != 0 && BaseUnreadable(Window);
    Constants Data = {};
    LONG Width = Geometry.Width, Height = Geometry.Height;
    SetRectangle(Data, Geometry.Left, Geometry.Top, Geometry.Left + Width, Geometry.Top + Height);
    LONG OwnerW = Owner.Width;
    LONG OwnerH = Owner.Height;
    ULONG OwnerRadius = min(Window->CornerRadius, (ULONG)min(max(OwnerW, 0L) / 2, max(OwnerH, 0L) / 2));
    Data.CaptureRect[0] = (FLOAT)Owner.Left;
    Data.CaptureRect[1] = (FLOAT)Owner.Top;
    Data.CaptureRect[2] = (FLOAT)OwnerW;
    Data.CaptureRect[3] = (FLOAT)OwnerH;
    Data.SourceSize[0] = Client ? Window->DxWidth : Window->cx;
    Data.SourceSize[1] = Client ? Window->DxHeight : Window->cy;
    Data.SourceSize[2] = Alpha;
    Data.SourceSize[3] = (FLOAT)OwnerRadius;
    /* A foreign client arrives already converted to sRGB BGRA8 by its readback. */
    Data.SourceScale[2] = Client && Window->DxFormat == DWM_DX_FORMAT_R16G16B16A16_FLOAT && !ForeignAdapter(Window);
    if (Client && Window->DxWidth != 0 && Window->DxHeight != 0 &&
        Window->DxSourceWidth != 0 && Window->DxSourceHeight != 0 &&
        (Window->DxSourceX != 0 || Window->DxSourceY != 0 ||
         Window->DxSourceWidth < Window->DxWidth || Window->DxSourceHeight < Window->DxHeight))
    {
        Data.SampleOrigin[0] = (FLOAT)Window->DxSourceX / Window->DxWidth;
        Data.SampleOrigin[1] = (FLOAT)Window->DxSourceY / Window->DxHeight;
        Data.SampleOrigin[2] = (Window->DxSourceX + 0.5f) / Window->DxWidth;
        Data.SampleOrigin[3] = (Window->DxSourceY + 0.5f) / Window->DxHeight;
        Data.SampleExtent[2] = (Window->DxSourceX + Window->DxSourceWidth - 0.5f) / Window->DxWidth;
        Data.SampleExtent[3] = (Window->DxSourceY + Window->DxSourceHeight - 0.5f) / Window->DxHeight;
        Data.SourceScale[0] = (FLOAT)Window->DxSourceWidth / Window->DxWidth;
        Data.SourceScale[1] = (FLOAT)Window->DxSourceHeight / Window->DxHeight;
        Data.SourceScale[3] = 1.0f;
    }
    if (Client)
        SetPresentation(Data, Window);
    if (!Client)
    {
        Data.SourceOrigin[0] = (FLOAT)Window->SourceX;
        Data.SourceOrigin[1] = (FLOAT)Window->SourceY;
        Data.SourceOrigin[2] = (FLOAT)Window->BaseWidth;
        Data.SourceOrigin[3] = (FLOAT)Window->BaseHeight;
    }
    BOOL Frame = !Client && (Window->LayerFlags & DWM_WINDOW_FRAME_ALPHA) != 0;
    BOOL ShellGlass = !Client && DwmBackdropIsShellWindowGlass(Window);
    BOOL Material = !Client && !State.CapturingSnapshot && DwmBackdropIsKeyMaterial(Window);
    DwmGpuBlurResult Blur = {};
    assert(!Material || (!ShellGlass && !Frame));
    if (Frame)
    {
        RECTL Interior;
        DwmFrameInterior(Window, &Interior);
        Data.FrameClient[0] = (FLOAT)Window->ClientX;
        Data.FrameClient[1] = (FLOAT)Window->ClientY;
        Data.FrameClient[2] = (FLOAT)(Window->ClientX + Window->ClientWidth);
        Data.FrameClient[3] = (FLOAT)(Window->ClientY + Window->ClientHeight);
        Data.ClientRect[0] = (FLOAT)Interior.left;
        Data.ClientRect[1] = (FLOAT)Interior.top;
        Data.ClientRect[2] = (FLOAT)Interior.right;
        Data.ClientRect[3] = (FLOAT)Interior.bottom;
    }
    SetColor(Data.ColorKey, RGB(Window->ColorKey >> 16 & 0xFF, Window->ColorKey >> 8 & 0xFF, Window->ColorKey & 0xFF));
    BOOL Premultiplied = !!(Window->LayerFlags & DWM_WINDOW_PREMULTIPLIED_ALPHA) ||
        (Client && !!(Window->LayerFlags & DWM_WINDOW_DX_PREMULTIPLIED_ALPHA));
    Data.Flags[2] = !Client && (Window->BlurFlags & DWM_BLUR_ENABLE) != 0 ? 1.0f : 0.0f;
    Data.Flags[3] = !!(Window->LayerFlags & DWM_LWA_COLORKEY);
    Data.Extra[2] = !Frame ? 0.0f : (Window->ChromeFlags & DWM_CHROME_OPAQUE_PAINT) != 0 ? 2.0f : 1.0f;
    Data.Extra[3] = (FLOAT)Premultiplied;
    BOOL HasLayer1NcBackdrop = Window->BackdropType >= DWM_BACKDROP_MAIN &&
                               Window->BackdropType <= DWM_BACKDROP_TABBED &&
                               Window->BackdropRegion != 0;
    COLORREF FrameFill;
    if (Frame && (Window->ChromeFlags & DWM_CHROME_CLASSIC))
    {
        BOOL Gradient = FALSE;
        BOOL Active = (Window->LayerFlags & DWM_WINDOW_ACTIVE) != 0;

        SystemParametersInfoW(SPI_GETGRADIENTCAPTIONS, 0, &Gradient, 0);
        SetColor(Data.Brush, GetSysColor(Active ? COLOR_ACTIVECAPTION : COLOR_INACTIVECAPTION));
        if (Gradient)
            SetColor(Data.Colorization, GetSysColor(Active ? COLOR_GRADIENTACTIVECAPTION : COLOR_GRADIENTINACTIVECAPTION));
        Data.Extra[2] = 2.0f;
    }
    else if (Frame && !HasLayer1NcBackdrop && DwmFrameFillColor(Window, &FrameFill))
    {
        SetColor(Data.Brush, FrameFill);
        Data.Brush[3] = 1.0f;
    }
    ID3D11ShaderResourceView *Backdrop = NULL;
    if (ShellGlass)
    {
        SetColor(Data.Brush, Window->BackdropColor);
        SetColor(Data.Colorization, Window->BackdropColorization);
        Data.Flags[0] = 1.0f;
        Data.Flags[1] = 1.0f;
        Data.Extra[0] = min(Window->BackdropOpacity, 255u) / 255.0f;
        if (const DwmGpuBlurResult *Blur = DwmBackdropPanelCapture(Window))
        {
            Data.FrameKey[0] = (FLOAT)Blur->Bounds.left;
            Data.FrameKey[1] = (FLOAT)Blur->Bounds.top;
            Data.FrameKey[2] = 1.0f / max(1L, Blur->Bounds.right - Blur->Bounds.left);
            Data.FrameKey[3] = 1.0f / max(1L, Blur->Bounds.bottom - Blur->Bounds.top);
            Data.Extra[1] = DWM_BACKDROP_GLASS_SATURATION(Window->BackdropGlass) / 100.0f;
            SetSampleExtent(Data, *Blur->Texture, Blur->Width, Blur->Height);
            Backdrop = Blur->Texture->View;
        }
    }
    if (Material)
    {
        if (!DwmBackdropKeyMaterial(Window, OriginX, OriginY, Data, &Blur))
            return FALSE;
        Material = Blur.Texture != NULL;
    }
    BOOL Glass = ShellGlass || Material;
    BOOL Blend = Alpha < 1.0f || Data.SourceSize[3] != 0 || Data.Flags[2] != 0 || Frame || Premultiplied || Glass;
    BOOL HasSourceCrop = !Client && (Window->SourceX != 0 || Window->SourceY != 0 ||
                                     (Window->BaseWidth != 0 && (LONG)Window->BaseWidth != Window->cx) ||
                                     (Window->BaseHeight != 0 && (LONG)Window->BaseHeight != Window->cy));
    Shader Program = !Blend && !HasSourceCrop && Data.Flags[3] == 0 ? DwmShaderCopy : DwmShaderWindow;
    ULONGLONG TexelsX = Client ? (Data.SourceScale[0] != 0 ? Window->DxSourceWidth : Window->DxWidth) :
                        Program == DwmShaderCopy ? Window->BaseWidth : (ULONGLONG)Window->cx;
    ULONGLONG TexelsY = Client ? (Data.SourceScale[0] != 0 ? Window->DxSourceHeight : Window->DxHeight) :
                        Program == DwmShaderCopy ? Window->BaseHeight : (ULONGLONG)Window->cy;
    if (Client && Window->DxRotation > DWM_DX_ROTATION_IDENTITY && !(Window->DxRotation & 1))
    {
        ULONGLONG Turned = TexelsX;
        TexelsX = TexelsY;
        TexelsY = Turned;
    }
    if (Data.Presentation[1] != 0)
    {
        TexelsX = Window->DxDrawWidth;
        TexelsY = Window->DxDrawHeight;
    }
    BOOL Exact = Data.Flags[2] == 0 && Width > 0 && Height > 0 && !Material &&
                 TexelsX == (ULONGLONG)Width && TexelsY == (ULONGLONG)Height;
    if (Backdrop)
        Exact = FALSE;
    if (Material)
        Backdrop = Blur.Texture->View;
    BOOL Opaque = Alpha == 1.0f && Window->AnimFlags == 0 && Data.Flags[2] == 0 && Data.Flags[3] == 0 && !Frame &&
                  !Premultiplied && !Glass && PlainVariant(DwmShaderWindow, Data) == DwmShaderWindowPlain;
    /* The content of a frame window is opaque: only its frame blends. */
    Constants Inner = Data;
    Inner.Flags[0] = Inner.Extra[2] = 0;
    BOOL Content = (Frame || Glass) && Data.Flags[1] == 0 && Alpha == 1.0f && Window->AnimFlags == 0 &&
                   Data.Flags[2] == 0 && Data.Flags[3] == 0 && !Premultiplied &&
                   Width == Geometry.Width && Height == Geometry.Height && Width == (LONG)Window->cx &&
                   Height == (LONG)Window->cy && PlainVariant(DwmShaderWindow, Inner) == DwmShaderWindowPlain;
    /* The texel offsets of the two opaque mappings, where they are one to one. */
    BOOL WindowCopy = FALSE, PlainCopy = FALSE;
    LONGLONG WindowX = 0, WindowY = 0;
    if (!State.CapturingSnapshot && (Opaque || Content) && State.Software &&
        Image->Format == State.Canvas.Format &&
        Width == Geometry.Width && Height == Geometry.Height)
    {
        if (Data.SourceOrigin[2] > 0)
        {
            WindowCopy = Geometry.Width == (LONG)Data.SourceSize[0] && Geometry.Height == (LONG)Data.SourceSize[1] &&
                         Window->SourceX >= 0 && Window->SourceY >= 0 &&
                         (LONGLONG)Window->SourceX + Geometry.Width <= Image->Width &&
                         (LONGLONG)Window->SourceY + Geometry.Height <= Image->Height;
            WindowX = Window->SourceX - Geometry.Left;
            WindowY = Window->SourceY - Geometry.Top;
        }
        else
        {
            WindowCopy = Geometry.Width == Image->Width && Geometry.Height == Image->Height;
            WindowX = -Geometry.Left;
            WindowY = -Geometry.Top;
        }
        PlainCopy = Geometry.Width == Image->Width && Geometry.Height == Image->Height;
    }
    auto DrawUnscaledRegion = [&](const RECT &Region) -> BOOL {
        if (Region.left >= Region.right || Region.top >= Region.bottom)
            return TRUE;
        if (Opaque && OwnerRadius == 0)
        {
            if (Program == DwmShaderCopy && PlainCopy)
                return CopyLayer(*Image, -Geometry.Left, -Geometry.Top, ClipDraw(Region));
            if (WindowCopy)
                return CopyLayer(*Image, WindowX, WindowY, ClipDraw(Region));
        }
        if (Opaque && OwnerRadius != 0)
        {
            /* Only the corner squares of a rounded opaque layer are partly
             * covered: everything else overwrites the canvas. */
            LONG Radius = (LONG)OwnerRadius;
            LONG L = Owner.Left, T = Owner.Top, R = Owner.Left + OwnerW, B = Owner.Top + OwnerH;
            RECT InnerRects[3] = {{L + Radius, T, R - Radius, T + Radius}, {L, T + Radius, R, B - Radius},
                                  {L + Radius, B - Radius, R - Radius, B}};
            RECT Corners[4] = {{L, T, L + Radius, T + Radius}, {R - Radius, T, R, T + Radius},
                               {L, B - Radius, L + Radius, B}, {R - Radius, B - Radius, R, B}};
            for (ULONG Index = 0; Index < ARRAYSIZE(InnerRects); ++Index)
            {
                RECT Part;
                if (!IntersectRect(&Part, &InnerRects[Index], &Region))
                    continue;
                if (WindowCopy ? !CopyLayer(*Image, WindowX, WindowY, ClipDraw(Part)) :
                             !Draw(State.Canvas, DwmShaderWindowOpaque, ClipDraw(Part), Data, Image->View,
                                   NULL, FALSE, FALSE, NULL, NULL, Exact))
                    return FALSE;
            }
            for (ULONG Index = 0; Index < ARRAYSIZE(Corners); ++Index)
            {
                RECT Part;
                if (IntersectRect(&Part, &Corners[Index], &Region) &&
                    !Draw(State.Canvas, DwmShaderWindow, ClipDraw(Part), Data, Image->View,
                          NULL, TRUE, TRUE, NULL, NULL, Exact))
                    return FALSE;
            }
            return TRUE;
        }
        RECT Plain = {(LONG)(Geometry.Left + Data.ClientRect[0]),
                      (LONG)(Geometry.Top + max(Data.ClientRect[1], Data.SourceSize[3])),
                      (LONG)(Geometry.Left + Data.ClientRect[2]),
                      (LONG)(Geometry.Top + min(Data.ClientRect[3], Height - Data.SourceSize[3]))};
        if (Content && IntersectRect(&Plain, &Plain, &Region))
        {
            const RECT Around[4] = {{Region.left, Region.top, Region.right, Plain.top},
                                    {Region.left, Plain.bottom, Region.right, Region.bottom},
                                    {Region.left, Plain.top, Plain.left, Plain.bottom},
                                    {Plain.right, Plain.top, Region.right, Plain.bottom}};
            if (WindowCopy ? !CopyLayer(*Image, WindowX, WindowY, ClipDraw(Plain)) :
                             !Draw(State.Canvas, DwmShaderWindowOpaque, ClipDraw(Plain), Inner, Image->View,
                                   NULL, FALSE, FALSE, NULL, NULL, Exact))
                return FALSE;
            for (ULONG Index = 0; Index < ARRAYSIZE(Around); ++Index)
                if (Around[Index].left < Around[Index].right && Around[Index].top < Around[Index].bottom &&
                    !Draw(State.Canvas, Program, ClipDraw(Around[Index]), Data, Image->View, Backdrop, Blend, Blend, NULL,
                          NULL, Exact))
                    return FALSE;
            return TRUE;
        }
        return Draw(State.Canvas,
                    Program,
                    ClipDraw(Region),
                    Data,
                    Image->View,
                    Backdrop,
                    Blend,
                    Blend,
                    NULL,
                    NULL,
                    Exact);
    };

    if (!Client && Window->BaseClientWidth > 0 && Window->BaseClientHeight > 0 &&
        Window->ClientWidth > 0 && Window->ClientHeight > 0 &&
        Window->BaseWidth > 0 && Window->BaseHeight > 0 &&
        Window->cx > 0 && Window->cy > 0 &&
        !(Material && (LONG)Window->BaseClientWidth == Window->ClientWidth &&
          (LONG)Window->BaseClientHeight == Window->ClientHeight))
    {
        auto ClientEdge = [](LONGLONG Origin, LONG Edge, LONG Size, LONG ScaledSize) -> LONG
        {
            return (LONG)(Origin + (ScaledSize == Size ? Edge : MulDiv(Edge, ScaledSize, Size)));
        };
        RECT ClientScreen = {
            ClientEdge(Geometry.Left, Window->ClientX, Window->cx, Width),
            ClientEdge(Geometry.Top, Window->ClientY, Window->cy, Height),
            ClientEdge(Geometry.Left, Window->ClientX + Window->ClientWidth, Window->cx, Width),
            ClientEdge(Geometry.Top, Window->ClientY + Window->ClientHeight, Window->cy, Height)
        };
        const RECT NcAround[4] = {
            {Bounds.left, Bounds.top, Bounds.right, min(Bounds.bottom, ClientScreen.top)},
            {Bounds.left, max(Bounds.top, ClientScreen.bottom), Bounds.right, Bounds.bottom},
            {Bounds.left, max(Bounds.top, ClientScreen.top), min(Bounds.right, ClientScreen.left), min(Bounds.bottom, ClientScreen.bottom)},
            {max(Bounds.left, ClientScreen.right), max(Bounds.top, ClientScreen.top), Bounds.right, min(Bounds.bottom, ClientScreen.bottom)}
        };
        for (ULONG Index = 0; Index < ARRAYSIZE(NcAround); ++Index)
        {
            if (!DrawUnscaledRegion(NcAround[Index]))
                return FALSE;
        }
        RECT ClientPart;
        if (IntersectRect(&ClientPart, &ClientScreen, &Bounds))
        {
            LONG Cw = ClientScreen.right - ClientScreen.left;
            LONG Ch = ClientScreen.bottom - ClientScreen.top;
            Constants ClientData = Data;
            SetRectangle(ClientData, ClientScreen.left, ClientScreen.top, ClientScreen.right, ClientScreen.bottom);
            ClientData.SourceSize[0] = (FLOAT)Cw;
            ClientData.SourceSize[1] = (FLOAT)Ch;
            ClientData.SourceOrigin[0] = ClientData.SourceOrigin[1] = ClientData.SourceOrigin[2] = ClientData.SourceOrigin[3] = 0.0f;
            FLOAT SrcCliX = (FLOAT)(Window->SourceX + Window->ClientX);
            FLOAT SrcCliY = (FLOAT)(Window->SourceY + Window->ClientY);
            ClientData.SampleOrigin[0] = SrcCliX / (FLOAT)Window->BaseWidth;
            ClientData.SampleOrigin[1] = SrcCliY / (FLOAT)Window->BaseHeight;
            ClientData.SampleOrigin[2] = (SrcCliX + 0.5f) / (FLOAT)Window->BaseWidth;
            ClientData.SampleOrigin[3] = (SrcCliY + 0.5f) / (FLOAT)Window->BaseHeight;
            ClientData.SampleExtent[2] = (SrcCliX + (FLOAT)Window->BaseClientWidth - 0.5f) / (FLOAT)Window->BaseWidth;
            ClientData.SampleExtent[3] = (SrcCliY + (FLOAT)Window->BaseClientHeight - 0.5f) / (FLOAT)Window->BaseHeight;
            ClientData.SourceScale[0] = (FLOAT)Window->BaseClientWidth / (FLOAT)Window->BaseWidth;
            ClientData.SourceScale[1] = (FLOAT)Window->BaseClientHeight / (FLOAT)Window->BaseHeight;
            ClientData.SourceScale[3] = 1.0f;
            ClientData.ClientRect[0] = 0.0f;
            ClientData.ClientRect[1] = 0.0f;
            ClientData.ClientRect[2] = (FLOAT)Cw;
            ClientData.ClientRect[3] = (FLOAT)Ch;
            ClientData.FrameClient[0] = 0.0f;
            ClientData.FrameClient[1] = 0.0f;
            ClientData.FrameClient[2] = (FLOAT)Cw;
            ClientData.FrameClient[3] = (FLOAT)Ch;
            if (!Glass || Window->BackdropRegion != DWM_BACKDROP_REGION_WINDOW)
            {
                ClientData.Flags[0] = 0.0f;
                ClientData.Extra[2] = 0.0f;
            }
            BOOL CornersTouchClient = OwnerRadius != 0 &&
                (ClientPart.top < Owner.Top + (LONG)OwnerRadius ||
                 ClientPart.bottom > Owner.Top + OwnerH - (LONG)OwnerRadius);
            BOOL ClientBlend = (Blend && (Alpha < 1.0f || Premultiplied ||
                                          ClientData.Flags[0] != 0 || ClientData.Flags[2] != 0 ||
                                          ClientData.Flags[3] != 0)) ||
                               CornersTouchClient;
            BOOL ClientExact = Data.Flags[2] == 0 && !Material &&
                               (ULONGLONG)Window->BaseClientWidth == (ULONGLONG)Cw &&
                               (ULONGLONG)Window->BaseClientHeight == (ULONGLONG)Ch;
            Shader ClientProgram = ClientBlend ? DwmShaderWindow : DwmShaderCopy;
            if (!Draw(State.Canvas, ClientProgram, ClipDraw(ClientPart), ClientData,
                      Image->View, Backdrop, ClientBlend, ClientBlend, NULL, NULL, ClientExact))
                return FALSE;
        }
        return TRUE;
    }

    return DrawUnscaledRegion(Bounds);
}

static StableWindow *FindStableWindow(ULONG SurfaceId)
{
    for (ULONG Index = 0; Index < ARRAYSIZE(State.StableWindows); ++Index)
    {
        if (State.StableWindows[Index].Valid && State.StableWindows[Index].SurfaceId == SurfaceId)
            return &State.StableWindows[Index];
    }
    return NULL;
}

static AnimSnapshot *FindAnimSnapshot(ULONG SurfaceId)
{
    for (ULONG Index = 0; Index < ARRAYSIZE(State.AnimSnapshots); ++Index)
    {
        if (State.AnimSnapshots[Index].Used && State.AnimSnapshots[Index].SurfaceId == SurfaceId)
            return &State.AnimSnapshots[Index];
    }
    return NULL;
}

static AnimSnapshot *AllocAnimSnapshot(ULONG SurfaceId)
{
    AnimSnapshot *Available = NULL, *Oldest = &State.AnimSnapshots[0];
    for (ULONG Index = 0; Index < ARRAYSIZE(State.AnimSnapshots); ++Index)
    {
        AnimSnapshot *Slot = &State.AnimSnapshots[Index];
        if (Slot->Used && Slot->SurfaceId == SurfaceId)
            return Slot;
        if (!Slot->Used && Available == NULL)
            Available = Slot;
        if (Slot->LastFrame < Oldest->LastFrame)
            Oldest = Slot;
    }
    if (Available != NULL)
        return Available;
    Oldest->Reset();
    return Oldest;
}
} // namespace

static void PrepareAnimationSnapshots(void);

static void PublishCompositionInfo(void)
{
    WCHAR Renderer[ARRAYSIZE(State.Renderer)];
    if (!MultiByteToWideChar(CP_UTF8, 0, State.Renderer, -1, Renderer, ARRAYSIZE(Renderer)))
        Renderer[0] = 0;
    Renderer[ARRAYSIZE(Renderer) - 1] = 0;
    DwmPublishCompositionInfo(HKEY_CURRENT_USER, Renderer, (DWORD)State.Device->GetFeatureLevel(), State.Software,
                              State.AdapterLuid);
}

static BOOL FinishPrepare(void);
static BOOL PrepareDevice(void *Context);

BOOL
DwmD3dPrepare(void)
{
    if (DwmGpuPrepareStarted(&State.Prepare))
        return TRUE;
    if (State.Device != NULL)
        return TRUE;
    LUID PrimaryAdapter;
    if (!QueryPrimaryOutputAdapter(&PrimaryAdapter))
        return FALSE;
    MonitorLayout Layout;
    ReadMonitorLayout(Layout);
    const RECT &Primary = Layout.Screen[0];
    if (State.Window == NULL)
    {
        WNDCLASSEXW Class = {};
        Class.cbSize = sizeof(Class);
        Class.lpfnWndProc = DefWindowProcW;
        Class.hInstance = GetModuleHandleW(NULL);
        Class.lpszClassName = L"DwmD3dCompositor";
        if (!RegisterClassExW(&Class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
            return FALSE;
        OutputWindow Placement = {L"", Primary};
        State.Window = DwmWindowThreadCreate(CreateOutputWindow, &Placement);
        if (State.Window == NULL)
            return FALSE;
    }
    DwmGpuLog("DWM: preparing the Direct3D device\n");
    DwmGpuPrepareStart(&State.Prepare, PrepareDevice, NULL);
    if (DwmGpuPrepareRunning(&State.Prepare))
        return TRUE;
    return FinishPrepare();
}

BOOL
DwmD3dPreparing(void)
{
    return DwmGpuPrepareRunning(&State.Prepare);
}

BOOL
DwmD3dWaitPrepared(HANDLE Stop)
{
    return DwmGpuPrepareWait(&State.Prepare, Stop);
}

static BOOL
FinishPrepare(void)
{
    if (DwmGpuPrepareFinish(&State.Prepare))
    {
        assert(State.Device != NULL && State.PreparedAdapter != NULL);
        DwmGpuLog("DWM: Direct3D device prepared\n");
        return TRUE;
    }
    DwmD3dShutdown();
    return FALSE;
}

/* The pipelines a frame can draw with. The first ones draw a desktop with its taskbar, windows and pointer. */
static const struct FramePipeline
{
    Shader Program;
    BlendMode Blend;
    BOOL Exact;
    BOOL Source, Backdrop;
} FramePipelines[PipelineCount] =
{
    {DwmShaderFilterInner, BlendNone, FALSE, TRUE, FALSE},
    {DwmShaderShadow, BlendAlpha, FALSE, TRUE, FALSE},
    {DwmShaderBackdrop, BlendPremultiplied, FALSE, TRUE, TRUE},
    {DwmShaderChrome, BlendPremultiplied, FALSE, TRUE, FALSE},
    {DwmShaderBorder, BlendPremultiplied, FALSE, FALSE, FALSE},
    {DwmShaderWindow, BlendPremultiplied, FALSE, TRUE, FALSE},
    {DwmShaderPointerSprite, BlendPremultiplied, FALSE, TRUE, FALSE},
    {DwmShaderSolid, BlendNone, FALSE, FALSE, FALSE},
    {DwmShaderSolid, BlendAlpha, FALSE, FALSE, FALSE},
    {DwmShaderCopy, BlendNone, FALSE, TRUE, FALSE},
    {DwmShaderCopy, BlendNone, TRUE, TRUE, FALSE},
    {DwmShaderCopyPlain, BlendNone, FALSE, TRUE, FALSE},
    {DwmShaderCopyPlain, BlendNone, TRUE, TRUE, FALSE},
    {DwmShaderWindow, BlendNone, FALSE, TRUE, FALSE},
    {DwmShaderWindow, BlendNone, TRUE, TRUE, FALSE},
    {DwmShaderWindow, BlendAlpha, FALSE, TRUE, FALSE},
    {DwmShaderWindow, BlendAlpha, TRUE, TRUE, FALSE},
    {DwmShaderWindow, BlendPremultiplied, TRUE, TRUE, FALSE},
    {DwmShaderWindowPlain, BlendNone, FALSE, TRUE, FALSE},
    {DwmShaderWindowPlain, BlendNone, TRUE, TRUE, FALSE},
    {DwmShaderWindowPlain, BlendAlpha, FALSE, TRUE, FALSE},
    {DwmShaderWindowPlain, BlendAlpha, TRUE, TRUE, FALSE},
    {DwmShaderWindowPlain, BlendPremultiplied, FALSE, TRUE, FALSE},
    {DwmShaderWindowPlain, BlendPremultiplied, TRUE, TRUE, FALSE},
    {DwmShaderWindowOpaque, BlendNone, FALSE, TRUE, FALSE},
    {DwmShaderWindowOpaque, BlendNone, TRUE, TRUE, FALSE},
    {DwmShaderFilter, BlendNone, FALSE, TRUE, FALSE},
    {DwmShaderKawase, BlendNone, FALSE, TRUE, FALSE},
    {DwmShaderProgressive, BlendPremultiplied, FALSE, TRUE, FALSE},
    {DwmShaderBlurCopy, BlendNone, FALSE, TRUE, FALSE},
    {DwmShaderPointerSprite, BlendInvert, FALSE, TRUE, FALSE},
    {DwmShaderVisual, BlendPremultiplied, FALSE, TRUE, FALSE},
    {DwmShaderVisual, BlendPremultiplied, FALSE, FALSE, FALSE},
    {DwmShaderVisual, BlendPremultiplied, FALSE, FALSE, TRUE},
    {DwmShaderBackdrop, BlendPremultiplied, FALSE, FALSE, FALSE},
    {DwmShaderBackdropPlain, BlendPremultiplied, FALSE, TRUE, TRUE},
    {DwmShaderPictureLayer, BlendPremultiplied, FALSE, TRUE, FALSE},
    {DwmShaderPictureLayer, BlendPremultiplied, TRUE, TRUE, FALSE},
};

static void SetFramePipelineConstants(Constants &Data, const FramePipeline &Pipeline, const Texture &Image)
{
    const FLOAT Width = (FLOAT)Image.Width, Height = (FLOAT)Image.Height;
    SetRectangle(Data, 0, 0, Image.Width, Image.Height);
    Data.SourceSize[0] = Width;
    Data.SourceSize[1] = Height;
    Data.SourceSize[2] = 1.0f;
    if ((Pipeline.Source || Pipeline.Backdrop) && Pipeline.Program != DwmShaderShadow)
        SetSampleExtent(Data, Image, Image.Width, Image.Height);

    switch (Pipeline.Program)
    {
        case DwmShaderSolid:
            Data.Brush[3] = 1.0f;
            break;
        case DwmShaderCopy:
        case DwmShaderWindow:
            Data.SourceScale[0] = Data.SourceScale[1] = 1.0f;
            Data.Extra[3] = Pipeline.Blend == BlendPremultiplied;
            break;
        case DwmShaderFilter:
        case DwmShaderFilterInner:
            BuildWeights(1, Data);
            Data.Filter[0] = 1.0f / Width;
            Data.Flags[0] = Pipeline.Program == DwmShaderFilter;
            break;
        case DwmShaderKawase:
            Data.Filter[0] = 0.5f / Width;
            Data.Filter[1] = 0.5f / Height;
            Data.Filter[2] = (FLOAT)DwmKawaseTaps(TRUE, Data.Taps);
            break;
        case DwmShaderProgressive:
            Data.Extra[0] = Height;
            Data.Extra[1] = 1.0f;
            break;
        case DwmShaderVisual:
            Data.WorldMatrix[0] = Data.WorldMatrix[5] = Data.WorldMatrix[10] = Data.WorldMatrix[15] = 1.0f;
            if (Pipeline.Source)
            {
                Data.SourceScale[0] = Data.SourceScale[1] = 1.0f;
                Data.Extra[3] = 1.0f;
            }
            else
            {
                Data.Flags[0] = 2.0f;
                Data.Flags[2] = (FLOAT)Pipeline.Backdrop;
                Data.Extra[1] = 1.0f;
                if (Pipeline.Backdrop)
                {
                    Data.ClientRect[2] = Width;
                    Data.ClientRect[3] = Height;
                }
                else
                    Data.Brush[3] = 1.0f;
            }
            break;
        case DwmShaderBackdrop:
        case DwmShaderBackdropPlain:
            Data.ClientRect[0] = Data.ClientRect[2] = Width * 0.5f;
            Data.ClientRect[1] = Data.ClientRect[3] = Height * 0.5f;
            Data.Extra[1] = Data.Extra[3] = 1.0f;
            if (Pipeline.Source)
            {
                Data.CaptureRect[2] = 1.0f / Width;
                Data.CaptureRect[3] = 1.0f / Height;
                Data.Brush[3] = Pipeline.Program == DwmShaderBackdrop ? 0.5f : 0.0f;
            }
            else
                Data.Brush[3] = 1.0f;
            break;
        case DwmShaderBorder:
        case DwmShaderChrome:
            Data.ClientRect[2] = Width;
            Data.ClientRect[3] = Height;
            Data.Brush[3] = 1.0f;
            break;
        default:
            break;
    }
}

const LONG FirstPipelineCount = 7;
const LONG ShadowTablePadding = 8;
/* A software renderer builds other code for a width or a height that is a power of two. No shadow table has such a
 * width, and the images of the pipelines have the shape of the blurred part below the taskbar. */
const LONG PipelineImageWidth = 96, PipelineImageHeight = 64;
const BYTE EmptyPixel[4] = {};

/* A software renderer builds the code of a pipeline when the pipeline first draws and keeps it for every device of the
 * computer, so helper devices on the other processors build most of it. The start waits for the first pipelines of the
 * list, and the helpers build the others while the compositor draws. */
struct PipelineBuild
{
    IDXGIAdapter *Adapter;
    ShaderCode Code;
    DWORD Owner;
    HANDLE Compile, Threads[3];
    ULONG ThreadCount;
    HANDLE Ready, Started;
    ULONG Renewed; /* a bit for each pixel shader of the compositor made again after the start */
    volatile LONG Users, NextFirst, NextOther, FirstLeft, Stop;
};
static PipelineBuild Build;
static BOOL PipelinesBuilt;

static LONG TakePipeline(volatile LONG *Next, LONG End)
{
    LONG Index = InterlockedIncrement(Next) - 1;

    return Index < End && !ReadAcquire(&Build.Stop) ? Index : -1;
}

static void FirstPipelineBuilt(void)
{
    LONG Left = InterlockedDecrement(&Build.FirstLeft);

    assert(Left >= 0);
    if (Left == 0)
        SetEvent(Build.Ready);
}

static BOOL BuildPipelineList(ID3D11Device *Device, ID3D11DeviceContext *Context, BOOL FirstOnly, PipelineObjects &Objects,
                              Texture *Images, ID3D11Buffer **Values, ID3D11Query **Done)
{
    enum { Target, Image, Table, Empty };
    const LONG Width = PipelineImageWidth, Height = PipelineImageHeight;
    D3D11_BUFFER_DESC Desc = {};
    Desc.ByteWidth = sizeof(Constants);
    Desc.Usage = D3D11_USAGE_DEFAULT;
    Desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_QUERY_DESC Query = {D3D11_QUERY_EVENT, 0};
    if (!CreatePipelineObjects(Device, Build.Code, FALSE, Objects) ||
        !CreateDeviceTexture(Device, Images[Target], Width, Height, TRUE, NULL, 0, DXGI_FORMAT_B8G8R8A8_UNORM) ||
        !CreateDeviceTexture(Device, Images[Image], Width, Height, TRUE, NULL, 0, DXGI_FORMAT_B8G8R8A8_UNORM) ||
        !CreateDeviceTexture(Device, Images[Table], 256 + ShadowTablePadding, 2, FALSE, NULL, 0, DXGI_FORMAT_R32G32_FLOAT) ||
        !CreateDeviceTexture(Device, Images[Empty], 1, 1, FALSE, EmptyPixel, sizeof(EmptyPixel), DXGI_FORMAT_B8G8R8A8_UNORM) ||
        !Result(Device->CreateBuffer(&Desc, NULL, Values), "CreateBuffer(pipelines)") ||
        !Result(Device->CreateQuery(&Query, Done), "CreateQuery(pipelines)"))
    {
        return FALSE;
    }
    for (;;)
    {
        LONG Index = TakePipeline(&Build.NextFirst, FirstPipelineCount);
        const BOOL First = Index != -1;
        if (!First)
        {
            if (FirstOnly)
                return TRUE;
            WaitForSingleObject(Build.Started, INFINITE);
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            Index = TakePipeline(&Build.NextOther, PipelineCount);
            if (Index == -1)
                return TRUE;
        }
        const FramePipeline &Pipeline = FramePipelines[Index];
        const D3D11_RECT Scissor = {0, 0, 1, 1};
        Constants Data = {};
        SetFramePipelineConstants(Data, Pipeline, Images[Image]);
        Data.TargetSize[0] = (FLOAT)Width;
        Data.TargetSize[1] = (FLOAT)Height;
        ID3D11ShaderResourceView *Views[3] = {
            !Pipeline.Source ? Images[Empty].View : Pipeline.Program == DwmShaderShadow ? Images[Table].View : Images[Image].View,
            Pipeline.Backdrop ? Images[Image].View : Images[Empty].View,
            Images[Empty].View,
        };
        /* A renderer may change its copy of a shader with the first code it builds, and then another device finds no
         * code for its own copy, so each pipeline gets a new shader. */
        const Shader Program = PlainVariant(Pipeline.Program, Data);
        const BOOL Created = CreatePipelineShader(Device, Build.Code, VertexEntryCount + Program, Objects);
        Context->UpdateSubresource(*Values, 0, NULL, &Data, 0, 0);
        BindPipeline(Context, Objects, Pipeline.Program, Program, Pipeline.Blend,
                     Pipeline.Exact, Images[Target].Target, Width, Height, *Values, Views);
        Context->RSSetScissorRects(1, &Scissor);
        Context->Draw(4, 0);
        Context->End(*Done);
        Context->Flush();
        HRESULT Status;
        while ((Status = Context->GetData(*Done, NULL, 0, 0)) == S_FALSE)
            SwitchToThread();
        if (First)
            FirstPipelineBuilt();
        Context->PSSetShader(NULL, NULL, 0);
        Release(Objects.PixelShaders[Program]);
        if (!Created)
            return FALSE;
        if (!Result(Status, "GetData(pipelines)"))
            return FALSE;
    }
}

static BOOL BuildPipelines(ID3D11Device *Device, ID3D11DeviceContext *Context, BOOL FirstOnly)
{
    PipelineObjects Objects = {};
    Texture Images[4] = {};
    ID3D11Buffer *Values = NULL;
    ID3D11Query *Done = NULL;
    BOOL Success = BuildPipelineList(Device, Context, FirstOnly, Objects, Images, &Values, &Done);

    Context->ClearState();
    Release(Done);
    Release(Values);
    for (ULONG Index = 0; Index < ARRAYSIZE(Images); ++Index)
        Images[Index].Reset();
    ReleasePipelineObjects(Objects);
    return Success;
}

static BOOL ShadersCompiled(void)
{
    DWORD Compiled = FALSE;

    return WaitForSingleObject(Build.Compile, INFINITE) == WAIT_OBJECT_0 && GetExitCodeThread(Build.Compile, &Compiled) &&
           Compiled;
}

static DWORD WINAPI PipelineHelperThread(LPVOID Parameter)
{
    typedef HRESULT (WINAPI *CreateDeviceProc)(IDXGIAdapter *, D3D_DRIVER_TYPE, HMODULE, UINT,
        const D3D_FEATURE_LEVEL *, UINT, UINT, ID3D11Device **, D3D_FEATURE_LEVEL *, ID3D11DeviceContext **);
    UNREFERENCED_PARAMETER(Parameter);
    CreateDeviceProc Create = (CreateDeviceProc)GetProcAddress(State.Runtime, "D3D11CreateDevice");
    ID3D11Device *Device = NULL;
    ID3D11DeviceContext *Context = NULL;
    BOOL Success = Result(Create(Build.Adapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, DeviceLevels,
                                 ARRAYSIZE(DeviceLevels), D3D11_SDK_VERSION, &Device, NULL, &Context), "D3D11CreateDevice(pipelines)") &&
                   ShadersCompiled() && BuildPipelines(Device, Context, FALSE);
    Release(Context);
    Release(Device);
    InterlockedDecrement(&Build.Users);
    PostThreadMessageW(Build.Owner, WM_NULL, 0, 0);
    return Success;
}

static BOOL DrawFramePipeline(Texture *Images, LONG Index)
{
    const FramePipeline &Pipeline = FramePipelines[Index];
    const Texture &Image = Images[1], &Table = Images[2];
    const RECT Clip = {0, 0, 1, 1};
    Constants Data = {};
    ID3D11ShaderResourceView *Source = Pipeline.Program == DwmShaderShadow ? Table.View : Image.View;

    SetFramePipelineConstants(Data, Pipeline, Image);
    return Draw(Images[0], Pipeline.Program, Clip, Data, Pipeline.Source ? Source : NULL,
                Pipeline.Backdrop ? Image.View : NULL, Pipeline.Blend == BlendAlpha, Pipeline.Blend == BlendPremultiplied,
                NULL, Pipeline.Blend == BlendInvert ? State.InvertBlend : NULL, Pipeline.Exact);
}

static void StopPipelineHelpers(void)
{
    WriteRelease(&Build.Stop, TRUE);
    if (Build.Started != NULL)
        SetEvent(Build.Started);
    for (ULONG Index = 0; Index < Build.ThreadCount; ++Index)
    {
        WaitForSingleObject(Build.Threads[Index], INFINITE);
        CloseHandle(Build.Threads[Index]);
    }
    Build.ThreadCount = 0;
    if (Build.Ready != NULL)
        CloseHandle(Build.Ready);
    if (Build.Started != NULL)
        CloseHandle(Build.Started);
    Build.Ready = Build.Started = NULL;
    Release(Build.Adapter);
}

/* The helpers create their devices while the compositor creates its own */
static void StartPipelineHelpers(IDXGIAdapter *Adapter)
{
    SYSTEM_INFO System;

    assert(Build.ThreadCount == 0 && Build.Adapter == NULL && Build.Ready == NULL && Build.Started == NULL);
    if (PipelinesBuilt)
        return;
    Build.Ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    Build.Started = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (Build.Ready == NULL || Build.Started == NULL)
        return;
    Build.Adapter = Adapter;
    Adapter->AddRef();
    Build.Owner = State.Prepare.Owner;
    Build.Renewed = 0;
    Build.NextFirst = 0;
    Build.NextOther = FirstPipelineCount;
    Build.FirstLeft = FirstPipelineCount;
    Build.Stop = FALSE;
    GetSystemInfo(&System);
    for (ULONG Index = 0; Index < min(System.dwNumberOfProcessors - 1, (DWORD)ARRAYSIZE(Build.Threads)); ++Index)
    {
        InterlockedIncrement(&Build.Users);
        Build.Threads[Build.ThreadCount] = CreateThread(NULL, 0, PipelineHelperThread, NULL, 0, NULL);
        if (Build.Threads[Build.ThreadCount] == NULL)
            InterlockedDecrement(&Build.Users);
        else
            ++Build.ThreadCount;
    }
}

static BOOL CreatePipelineImages(Texture *Images)
{
    return CreateTexture(Images[0], PipelineImageWidth, PipelineImageHeight, TRUE) &&
           CreateTexture(Images[1], PipelineImageWidth, PipelineImageHeight, TRUE) &&
           CreateTexture(Images[2], 256 + ShadowTablePadding, 2, FALSE, NULL, 0, DXGI_FORMAT_R32G32_FLOAT);
}

/* Without helpers the compositor builds every pipeline itself before it starts */
static BOOL DrawFramePipelines(void)
{
    Texture Images[3] = {};
    const LONG Count = Build.ThreadCount != 0 ? FirstPipelineCount : PipelineCount;
    BOOL Success = CreatePipelineImages(Images);
    LONG Index;

    if (Success && Build.ThreadCount != 0)
    {
        /* After a success every first pipeline is built or taken by a helper, which always reports it */
        Success = BuildPipelines(State.Device, State.Context, TRUE) &&
                  WaitForSingleObject(Build.Ready, INFINITE) == WAIT_OBJECT_0;
    }
    for (Index = 0; Success && Index < Count; ++Index)
    {
        Success = DrawFramePipeline(Images, Index);
    }
    Success = Success && FinishGpuReads();
    State.PipelinesDrawn = Success ? Count : 0;
    PipelinesBuilt = PipelinesBuilt || (Success && Count == PipelineCount);
    for (Texture &Image : Images)
        Image.Reset();
    return Success;
}

static DWORD WINAPI CompileThread(LPVOID Parameter)
{
    UNREFERENCED_PARAMETER(Parameter);
    return CompileShaders(Build.Code);
}

static void EndPipelineBuild(void)
{
    StopPipelineHelpers();
    if (Build.Compile != NULL)
    {
        WaitForSingleObject(Build.Compile, INFINITE);
        CloseHandle(Build.Compile);
        Build.Compile = NULL;
    }
    Build.Code.Reset();
}

/* A frame may have changed the renderer's copy of this shader, see BuildPipelineList */
static BOOL RenewPixelShader(Shader Program)
{
    static_assert(ShaderCount <= 32, "one bit per shader");
    ID3D11PixelShader *Old = State.PixelShaders[Program];

    if (Build.Renewed & (1u << Program))
        return TRUE;
    State.PixelShaders[Program] = NULL;
    if (!CreatePipelineShader(State.Device, Build.Code, VertexEntryCount + Program, State))
    {
        State.PixelShaders[Program] = Old;
        return FALSE;
    }
    Release(Old);
    Build.Renewed |= 1u << Program;
    return TRUE;
}

/* The compositor's own device draws with the pipelines its helpers built after the start */
void
DwmD3dFinishPipelines(void)
{
    Texture Images[3] = {};
    BOOL Success;

    if (!State.Active || State.PipelinesDrawn >= PipelineCount || ReadAcquire(&Build.Users) != 0)
        return;
    StopPipelineHelpers();
    Success = RenewPixelShader(FramePipelines[State.PipelinesDrawn].Program) && CreatePipelineImages(Images) &&
              DrawFramePipeline(Images, State.PipelinesDrawn) && FinishGpuReads();
    State.PipelinesDrawn = Success ? State.PipelinesDrawn + 1 : PipelineCount;
    PipelinesBuilt = PipelinesBuilt || (Success && State.PipelinesDrawn == PipelineCount);
    if (State.PipelinesDrawn == PipelineCount)
        EndPipelineBuild();
    else
        PostThreadMessageW(GetCurrentThreadId(), WM_NULL, 0, 0);
    for (Texture &Image : Images)
        Image.Reset();
}

static BOOL
PrepareDevice(void *Context)
{
    UNREFERENCED_PARAMETER(Context);
    assert(State.Device == NULL && State.PreparedAdapter == NULL);
    if (!State.Runtime) State.Runtime = LoadLibraryW(L"d3d11.dll");
    if (!State.Dxgi) State.Dxgi = LoadLibraryW(L"dxgi.dll");
    if (!State.Compiler) State.Compiler = LoadLibraryW(L"d3dcompiler_47.dll");
    IDXGIAdapter1 *Adapter = NULL;
    EndPipelineBuild();
    BOOL Success = State.Runtime && State.Dxgi && State.Compiler;
    if (Success)
        Build.Compile = CreateThread(NULL, 0, CompileThread, NULL, 0, NULL);
    Success = Build.Compile != NULL && CreateDevice(&Adapter) && ShadersCompiled() &&
              CreateShaders(Build.Code) &&
              CreateTexture(State.EmptyTexture, 1, 1, FALSE, EmptyPixel, sizeof(EmptyPixel)) &&
              DrawFramePipelines();
    if (!Success || Build.ThreadCount == 0)
        EndPipelineBuild();
    else
        SetEvent(Build.Started);
    if (Success)
    {
        State.PreparedAdapter = Adapter;
        return TRUE;
    }
    Release(Adapter);
    return FALSE;
}

DWM_GPU_INITIALIZE_RESULT
DwmD3dInitialize(LONG Width, LONG Height)
{
    ULONG PrimaryMoves = 0;

    for (;;)
    {
        if (State.Active)
            return DWM_GPU_INITIALIZE_READY;
        if (Width <= 0 || Height <= 0)
            return DWM_GPU_INITIALIZE_FAILED;
        if (!DwmD3dPrepare())
            return DWM_GPU_INITIALIZE_FAILED;
        if (DwmD3dPreparing())
            return DWM_GPU_INITIALIZE_PENDING;
        if (DwmGpuPrepareStarted(&State.Prepare) && !FinishPrepare())
            return DWM_GPU_INITIALIZE_FAILED;
        assert(State.Device != NULL && State.PreparedAdapter != NULL && State.Window != NULL);
        LUID PrimaryAdapter;
        BOOL PrimaryKnown = QueryPrimaryOutputAdapter(&PrimaryAdapter);
        if (!DwmGpuPreparedForPrimary(PrimaryKnown, PrimaryAdapter, State.OutputAdapterLuid))
        {
            DwmGpuLog("DWM: the primary output moved while the Direct3D device was prepared\n");
            DwmD3dShutdown();
            if (++PrimaryMoves >= 2)
                return DWM_GPU_INITIALIZE_OUTPUT_FAILED;
            continue;
        }
        break;
    }

    State.Width = Width;
    State.Height = Height;
    MonitorLayout Layout;
    ReadMonitorLayout(Layout);
    const RECT &Primary = Layout.Screen[0];
    State.OutputRect = Layout.Canvas[0];
    State.OutputTurn = Layout.Turn[0];
    const LONG OutputWidth = OutputScanout().cx, OutputHeight = OutputScanout().cy;
    lstrcpynW(State.OutputDevice, Layout.Device[0], ARRAYSIZE(State.OutputDevice));
    DWM_GPU_OUTPUT Output = {};
    Output.StructSize = sizeof(Output);
    Output.Window = (ULONGLONG)(ULONG_PTR)State.Window;
    Output.Width = OutputWidth;
    Output.Height = OutputHeight;
    lstrcpynW(Output.Device, Layout.Device[0], ARRAYSIZE(Output.Device));
    if (!SetWindowTextW(State.Window, Output.Device) || !SetPropW(State.Window, DWM_PROP_GPU_OUTPUT, (HANDLE)1) ||
        (LONG)DwmKmSetGpuOutput((DWORD_PTR)&Output) < 0)
    {
        DwmD3dShutdown();
        return DWM_GPU_INITIALIZE_OUTPUT_FAILED;
    }
    State.Registered = TRUE;
    if (!SetWindowPos(State.Window, HWND_TOPMOST, Primary.left, Primary.top, OutputWidth, OutputHeight,
        SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW))
    {
        DwmD3dShutdown();
        return DWM_GPU_INITIALIZE_OUTPUT_FAILED;
    }
    IDXGIAdapter1 *Adapter = State.PreparedAdapter;
    State.PreparedAdapter = NULL;
    BOOL Success = CreateSwapChain(Adapter);
    if (Success)
    {
        SetNativeTraceProvider(Adapter);
        /* Without the interface every client is composed. */
        if (State.Software ||
            State.AdapterLuid.LowPart != State.OutputAdapterLuid.LowPart ||
            State.AdapterLuid.HighPart != State.OutputAdapterLuid.HighPart ||
            FAILED(State.SwapChain->QueryInterface(IID_IDwmOverlaySwapChain, (void **)&State.OverlayChain)))
            State.OverlayChain = NULL;
        CreateExtraOutputs(Adapter, Layout);
        Success = BindOutput();
    }
    Release(Adapter);
    if (!Success)
    {
        DwmD3dShutdown();
        return DWM_GPU_INITIALIZE_OUTPUT_FAILED;
    }
    State.Active = TRUE;
    PublishCompositionInfo();
    DwmPublishLatePipelines(HKEY_CURRENT_USER, State.LatePipelines);
    char Message[224];
    _snprintf(Message, sizeof(Message), "DWM: Direct3D compositor initialized on %s, %ldx%ld, primary canvas %ld,%ld\n", State.Renderer,
              Width, Height, State.OutputRect.left, State.OutputRect.top);
    Message[sizeof(Message) - 1] = 0;
    DwmGpuLog(Message);
    return DWM_GPU_INITIALIZE_READY;
}

BOOL DwmD3dIsActive(void) { return State.Active; }
const char *DwmD3dRendererName(void) { return State.Active ? State.Renderer : NULL; }

static void ReleaseSessionResources(void)
{
    for (ULONG Index = 0; Index < ARRAYSIZE(State.AnimSnapshots); ++Index)
        State.AnimSnapshots[Index].Reset();
    ZeroMemory(State.StableWindows, sizeof(State.StableWindows));
    State.CapturingSnapshot = FALSE;
    for (ULONG Index = 0; Index < ARRAYSIZE(State.Surfaces); ++Index)
        State.Surfaces[Index].Reset();
    for (ULONG Index = 0; Index < ARRAYSIZE(State.ClientSources); ++Index)
        State.ClientSources[Index].Reset();
    for (ULONG Index = 0; Index < ARRAYSIZE(State.DCompSurfaces); ++Index)
        State.DCompSurfaces[Index].Reset();
    for (ULONG Index = 0; Index < ARRAYSIZE(State.Layers); ++Index)
        State.Layers[Index].Scratch.Reset();
    State.LayerDepth = 0;
    for (ULONG Index = 0; Index < ARRAYSIZE(State.Blurs); ++Index)
        State.Blurs[Index].Reset();
    for (ULONG Index = 0; Index < ARRAYSIZE(State.FilterLevels); ++Index)
        State.FilterLevels[Index].Reset();
    DwmBackdropResetResources();
    DwmChromeResetResources();
    State.Backdrop.Reset();
    for (ULONG Index = 0; Index < ARRAYSIZE(State.ShadowImages); ++Index)
        State.ShadowImages[Index].Reset();
    ZeroMemory(State.ShadowUses, sizeof(State.ShadowUses));
    State.Canvas.Reset();
    State.OutputPart.Reset();
    State.OutputTurned.Reset();
    State.PointerImage.Reset();
    State.PointerInvert.Reset();
    Release(State.Mirror);
    Release(State.ScanoutStaging);
    Release(State.BackBuffer);
}

struct PersistentDeviceState
{
    HMODULE Runtime, Dxgi, Compiler, TraceProvider;
    HWND Window;
    char Renderer[sizeof(State.Renderer)];
    LUID AdapterLuid;
    LUID OutputAdapterLuid;
    ID3D11Device *Device;
    ID3D11DeviceContext *Context;
    IDXGISwapChain1 *SwapChain;
    ID3D11Device *ScanoutDevice;
    ID3D11DeviceContext *ScanoutContext;
    IDwmOverlaySwapChain *OverlayChain;
    PipelineObjects Objects;
    ConstantBuffer *ConstantsHead, *ConstantsTail;
    BYTE Drawn[ShaderCount][BlendModeCount][2];
    ULONG LatePipelines;
    LONG PipelinesDrawn;
    ID3D11Query *Completion, *ClientCopies;
    ID3D11Fence *CompletionFence;
    ID3D11DeviceContext4 *FenceContext;
    HANDLE FenceEvent;
    UINT64 FenceValue;
    Texture EmptyTexture;
    BOOL Software;
};

static void SavePersistentDevice(PersistentDeviceState &Out)
{
    Out.Runtime = State.Runtime;
    Out.Dxgi = State.Dxgi;
    Out.Compiler = State.Compiler;
    Out.TraceProvider = State.TraceProvider;
    Out.Window = State.Window;
    CopyMemory(Out.Renderer, State.Renderer, sizeof(Out.Renderer));
    Out.AdapterLuid = State.AdapterLuid;
    Out.OutputAdapterLuid = State.OutputAdapterLuid;
    Out.Device = State.Device;
    Out.Context = State.Context;
    Out.SwapChain = State.SwapChain;
    Out.ScanoutDevice = State.ScanoutDevice;
    Out.ScanoutContext = State.ScanoutContext;
    Out.OverlayChain = State.OverlayChain;
    Out.Objects = State;
    CopyMemory(Out.Drawn, State.Drawn, sizeof(Out.Drawn));
    Out.LatePipelines = State.LatePipelines;
    Out.PipelinesDrawn = State.PipelinesDrawn;
    Out.ConstantsHead = State.ConstantsHead;
    Out.ConstantsTail = State.ConstantsTail;
    Out.Completion = State.Completion;
    Out.ClientCopies = State.ClientCopies;
    Out.CompletionFence = State.CompletionFence;
    Out.FenceContext = State.FenceContext;
    Out.FenceEvent = State.FenceEvent;
    Out.FenceValue = State.FenceValue;
    Out.EmptyTexture = State.EmptyTexture;
    Out.Software = State.Software;
}

static void RestorePersistentDevice(const PersistentDeviceState &In)
{
    State.Runtime = In.Runtime;
    State.Dxgi = In.Dxgi;
    State.Compiler = In.Compiler;
    State.TraceProvider = In.TraceProvider;
    State.Window = In.Window;
    CopyMemory(State.Renderer, In.Renderer, sizeof(State.Renderer));
    State.AdapterLuid = In.AdapterLuid;
    State.OutputAdapterLuid = In.OutputAdapterLuid;
    State.Device = In.Device;
    State.Context = In.Context;
    State.SwapChain = In.SwapChain;
    State.ScanoutDevice = In.ScanoutDevice;
    State.ScanoutContext = In.ScanoutContext;
    State.OverlayChain = In.OverlayChain;
    static_cast<PipelineObjects &>(State) = In.Objects;
    CopyMemory(State.Drawn, In.Drawn, sizeof(State.Drawn));
    State.LatePipelines = In.LatePipelines;
    State.PipelinesDrawn = In.PipelinesDrawn;
    State.ConstantsHead = In.ConstantsHead;
    State.ConstantsTail = In.ConstantsTail;
    State.NextConstants = In.ConstantsHead;
    State.Completion = In.Completion;
    State.ClientCopies = In.ClientCopies;
    State.CompletionFence = In.CompletionFence;
    State.FenceContext = In.FenceContext;
    State.FenceEvent = In.FenceEvent;
    State.FenceValue = In.FenceValue;
    State.EmptyTexture = In.EmptyTexture;
    State.Software = In.Software;
}

void
DwmD3dShutdown(void)
{
    (void)DwmGpuPrepareFinish(&State.Prepare);
    EndPipelineBuild();
    if (State.Active)
        DwmRemoveCompositionInfo(HKEY_CURRENT_USER);
    if (State.TraceProvider)
        DwmPresentTraceSetIcd(NULL);
    if (State.Context != NULL)
    {
        FinishGpuReads();
        State.Context->ClearState();
        State.Context->Flush();
    }
    DestroyExtraOutputs();
    if (State.Registered)
    {
        DWM_GPU_OUTPUT Output = {};
        Output.StructSize = sizeof(Output);
        DwmKmSetGpuOutput((DWORD_PTR)&Output);
    }
    ReleaseSessionResources();
    State.EmptyTexture.Reset();
    ReleaseCompletionFence();
    Release(State.ClientCopies);
    Release(State.Completion);
    while (State.ConstantsHead != NULL)
    {
        ConstantBuffer *Upload = State.ConstantsHead;
        State.ConstantsHead = Upload->Next;
        Release(Upload->Resource);
        HeapFree(GetProcessHeap(), 0, Upload);
    }
    ReleasePipelineObjects(State);
    Release(State.OverlayChain);
    Release(State.SwapChain);
    Release(State.ScanoutContext);
    Release(State.ScanoutDevice);
    Release(State.ScanoutAdapter);
    Release(State.Context);
    Release(State.Device);
    Release(State.PreparedAdapter);
    if (State.Window != NULL)
    {
        RemovePropW(State.Window, DWM_PROP_GPU_OUTPUT);
        DwmWindowThreadDestroy(State.Window);
    }
    if (State.TraceProvider) FreeLibrary(State.TraceProvider);
    HMODULE Runtime = State.Runtime, Dxgi = State.Dxgi, Compiler = State.Compiler;
    ZeroMemory(&State, sizeof(State));
    State.Runtime = Runtime;
    State.Dxgi = Dxgi;
    State.Compiler = Compiler;
}

static BOOL LayoutKept(LONG Width, LONG Height)
{
    MonitorLayout Current;
    RECT Extras[ARRAYSIZE(State.Extras)];
    WCHAR ExtraDevices[ARRAYSIZE(State.Extras)][CCHDEVICENAME];
    ULONG ExtraTurns[ARRAYSIZE(State.Extras)];
    ReadMonitorLayout(Current);
    for (ULONG Index = 0; Index < State.ExtraCount; ++Index)
    {
        Extras[Index] = State.Extras[Index].Rect;
        ExtraTurns[Index] = State.Extras[Index].Turn;
        const SIZEL Scanout = {State.Extras[Index].Width, State.Extras[Index].Height};
        SIZEL Kept, Mode;
        DisplayTurnSize(ExtraTurns[Index], &Scanout, &Kept);
        Mode = Kept;
        if (IsScaled(State.Extras[Index]))
            ReadModeSize(State.Extras[Index].DisplayName, &Mode.cx, &Mode.cy);
        if (Mode.cx != Kept.cx || Mode.cy != Kept.cy)
            return FALSE;
        lstrcpynW(ExtraDevices[Index], State.Extras[Index].DisplayName, CCHDEVICENAME);
    }
    return DwmGpuLayoutKept(State.Width, State.Height, Width, Height, &State.OutputRect, State.OutputDevice, State.OutputTurn, Extras,
                            ExtraDevices, ExtraTurns, State.ExtraCount, Current.Canvas, Current.Device, Current.Turn, Current.Count);
}

/* A mode change resizes the output; the device, its shaders and its states do not depend on the mode. */
BOOL
DwmD3dResize(LONG Width, LONG Height)
{
    if (!State.Active || Width <= 0 || Height <= 0 || !ScansOutPrimaryOutput(State.OutputAdapterLuid))
        return FALSE;
    if (LayoutKept(Width, Height))
        return TRUE;

    FinishGpuReads();
    DestroyExtraOutputs();
    State.Context->ClearState();
    State.Context->Flush();
    ReleaseSessionResources();

    PersistentDeviceState Kept = {};
    SavePersistentDevice(Kept);
    ZeroMemory(&State, sizeof(State));
    RestorePersistentDevice(Kept);
    State.Width = Width;
    State.Height = Height;
    MonitorLayout Layout;
    ReadMonitorLayout(Layout);
    const RECT &Primary = Layout.Screen[0];
    State.OutputRect = Layout.Canvas[0];
    State.OutputTurn = Layout.Turn[0];
    const LONG OutputWidth = OutputScanout().cx, OutputHeight = OutputScanout().cy;
    lstrcpynW(State.OutputDevice, Layout.Device[0], ARRAYSIZE(State.OutputDevice));

    /* The output is claimed for one size: give the claim up and take it again for the new one. */
    DWM_GPU_OUTPUT Output = {};
    Output.StructSize = sizeof(Output);
    BOOL Success = (LONG)DwmKmSetGpuOutput((DWORD_PTR)&Output) >= 0 &&
        SetWindowPos(State.Window, HWND_TOPMOST, Primary.left, Primary.top, OutputWidth, OutputHeight,
                     SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
    if (Success)
    {
        Output.Window = (ULONGLONG)(ULONG_PTR)State.Window;
        Output.Width = OutputWidth;
        Output.Height = OutputHeight;
        lstrcpynW(Output.Device, Layout.Device[0], ARRAYSIZE(Output.Device));
        State.Registered = SetWindowTextW(State.Window, Output.Device) &&
                           (LONG)DwmKmSetGpuOutput((DWORD_PTR)&Output) >= 0;
        Success = State.Registered &&
            Result(State.SwapChain->ResizeBuffers(0, OutputWidth, OutputHeight, DXGI_FORMAT_UNKNOWN, 0), "ResizeBuffers");
    }
    if (Success)
    {
        IDXGIAdapter1 *Adapter = DeviceAdapter();
        if (Adapter != NULL)
            CreateExtraOutputs(Adapter, Layout);
        Release(Adapter);
        Success = BindOutput();
    }
    if (!Success)
    {
        DwmD3dShutdown();
        return FALSE;
    }
    State.Active = TRUE;
    return TRUE;
}

void
DwmD3dScene(const DWM_WIN *Windows, ULONG Count, const RECTL *BlurRects,
             ULONG BlurRectCount, LONG OriginX, LONG OriginY,
             BOOL RefreshBackdrop, ULONG BlurRadius, const RECT *ShadowMargins)
{
    State.SceneCurrent = FALSE;
    if (Count > DWM_MAX_WINDOWS || BlurRectCount > DWM_MAX_BLUR_RECTS)
    {
        State.Scene.Valid = FALSE;
        return;
    }
    DWM_GPU_SCENE_SPACE Space = {OriginX, OriginY, State.Width, State.Height, BlurRadius, *ShadowMargins};
    DwmGpuCacheScene(&State.Scene, Windows, Count, BlurRects, BlurRectCount, &Space, RefreshBackdrop, State.LowerChanges);
    State.SceneCurrent = TRUE;
    PruneClientSources(Windows, Count);
    for (ULONG Index = 0; Index < ARRAYSIZE(State.Surfaces); ++Index)
    {
        Surface *Slot = &State.Surfaces[Index];
        if ((Slot->Image.Resource != NULL || Slot->SharedSource != NULL) &&
            !DwmGpuSceneHasSurface(Windows, Count, Slot->SurfaceId, Slot->Client))
        {
            Slot->Reset();
            ZeroMemory(Slot, sizeof(*Slot));
        }
    }
    for (ULONG Index = 0; Index < ARRAYSIZE(State.Blurs); ++Index)
    {
        BlurTarget *Target = &State.Blurs[Index];
        ULONG Changes = DWM_GPU_LOWER_UNKNOWN;
        if (!DwmGpuSceneHasSurface(Windows, Count, Target->Owner.SurfaceId, FALSE))
        {
            Target->Reset();
            ZeroMemory(Target, sizeof(*Target));
            continue;
        }
        /* A result stays exact while nothing below its owner changes, also
         * across frames that do not draw the owner. Begin numbers this
         * frame next. */
        for (ULONG Owner = 0; Target->Valid && Target->ValidFrame == State.Frame && Owner < Count; ++Owner)
        {
            if (Windows[Owner].SurfaceId == Target->Owner.SurfaceId &&
                Windows[Owner].Generation == Target->Owner.Generation)
            {
                if (Windows[Owner].AnimFlags == 0)
                    Changes = State.LowerChanges[Owner];
                break;
            }
        }
        if (Changes == 0 || (Changes != DWM_GPU_LOWER_UNKNOWN && Target->Call == 0))
        {
            Target->Stale |= Changes;
            Target->ValidFrame = State.Frame + 1;
        }
        else
            Target->ValidFrame = 0;
    }
}

void
DwmD3dPrepareWindow(const DWM_WIN *Window, ULONG Index)
{
    State.WindowIndex = Index;
    if (Index > State.OccluderIndex)
        State.OccluderActive = FALSE;
    State.BlurOwner = DwmGpuCacheBlurOwner(Window);
    State.BlurOwnerBase = Window->BaseUpdateId;
    State.BlurOwnerClient = Window->DxUpdateId;
    State.BlurOwnerValid = Window->AnimFlags == 0;
    State.BlurCall = 0;
}

BOOL
DwmD3dNeedsSurfacePixels(const DWM_WIN *Window)
{
    if (!State.Active || Window == NULL || Window->BaseGlobalShare != 0 || Window->BaseUpdateId == 0)
        return FALSE;
    if (Window->AnimFlags == DWM_ANIM_MINIMIZE)
    {
        AnimSnapshot *Snap = FindAnimSnapshot(Window->SurfaceId);
        if (Snap != NULL && Snap->StartValid)
            return FALSE;
    }
    Surface *Slot = FindSurface(Window, FALSE);
    return !SurfaceCurrent(Slot, Window) || Slot->UpdateId != Window->BaseUpdateId;
}

BOOL
DwmD3dHasClosedWindow(const DWM_WIN *Window)
{
    return State.Active && (Window->BaseUpdateId == 0 || DrawnSurface(Window, FALSE) != NULL) &&
           (Window->DxGlobalShare == 0 || Window->DxUpdateId == 0 || DrawnSurface(Window, TRUE) != NULL);
}

BOOL
DwmD3dKeepClosedWindow(DWM_WIN *Window, ULONG KeptId)
{
    Surface *Base = NULL, *Client = NULL;

    if (!State.Active || KeptId < DWM_MAX_SURFACES || !FinishGpuReads())
        return FALSE;
    if (Window->BaseUpdateId != 0 && (Base = DrawnSurface(Window, FALSE)) == NULL)
        return FALSE;
    if (Window->DxGlobalShare != 0 && Window->DxUpdateId != 0)
    {
        Client = (Window->LayerFlags & DWM_WINDOW_DX_RETAINED) && !ForeignAdapter(Window) ?
            CopyRetained(Window, KeptId) : DrawnSurface(Window, TRUE);
        if (Client == NULL)
            return FALSE;
        Client->SurfaceId = KeptId;
    }
    ULONG OldSurfaceId = Window->SurfaceId;
    if (Base != NULL)
        Base->SurfaceId = KeptId;
    Window->SurfaceId = KeptId;
    Window->LayerFlags &= ~DWM_WINDOW_DX_RETAINED;
    StableWindow *Stable = FindStableWindow(OldSurfaceId);
    if (Stable != NULL)
    {
        Stable->SurfaceId = KeptId;
        Stable->Window.SurfaceId = KeptId;
        Stable->Window.LayerFlags &= ~DWM_WINDOW_DX_RETAINED;
        Stable->LastFrame = State.Frame;
    }
    return Base != NULL || Client != NULL;
}

/* A published client drawn without blending, glass, colour key or animation
 * overwrites its whole client rectangle. */
static BOOL
OpaqueClientRect(const DWM_WIN *Window, RECT *Rect)
{
    DWM_GPU_WINDOW_GEOMETRY Owner, Client;

    if (Window->Generation == 0 || Window->BaseUpdateId == 0 ||
        Window->DxGlobalShare == 0 || Window->DxUpdateId == 0 || Window->AnimFlags != 0 ||
        ((Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha < 255) ||
        (Window->LayerFlags & (DWM_LWA_COLORKEY | DWM_WINDOW_PREMULTIPLIED_ALPHA |
                               DWM_WINDOW_DX_PREMULTIPLIED_ALPHA | DWM_WINDOW_SHAPED | DWM_WINDOW_DX_CLIPPED)) ||
        (Window->BlurFlags & DWM_BLUR_ENABLE) ||
        (Window->BackdropType == DWM_BACKDROP_TRANSIENT && Window->BackdropOpacity < 255 &&
         Window->BackdropRegion == DWM_BACKDROP_REGION_WINDOW) ||
        !DwmGpuWindowGeometry(Window, State.Scene.Space.OriginX, State.Scene.Space.OriginY, &Owner) ||
        !DwmGpuClientGeometry(Window, &Owner, &Client))
    {
        return FALSE;
    }
    if (!DwmGpuDamageBounds(Rect, State.Width, State.Height, Client.Left, Client.Top,
                            Client.Left + Client.Width, Client.Top + Client.Height) ||
        !DwmGpuClipClient(Window, &Owner, Rect))
    {
        return FALSE;
    }
    if (Window->CornerRadius != 0)
    {
        LONG Inset = (LONG)min(Window->CornerRadius,
                               (ULONG)min(max(Owner.Width, 0L) / 2, max(Owner.Height, 0L) / 2));
        if (Inset > 0)
        {
            InflateRect(Rect, -Inset, -Inset);
            if (Rect->right <= Rect->left || Rect->bottom <= Rect->top)
                return FALSE;
        }
    }
    return TRUE;
}

/* A base layer drawn without blending, colour key or animation overwrites its
 * window outside the rounded corners, or the interior of a frame that blends. */
static BOOL
OpaqueBaseRect(const DWM_WIN *Window, RECT *Rect)
{
    DWM_GPU_WINDOW_GEOMETRY Owner;

    if (Window->Generation == 0 || Window->BaseUpdateId == 0 || Window->AnimFlags != 0 ||
        ((Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha < 255) ||
        (Window->LayerFlags & (DWM_LWA_COLORKEY | DWM_WINDOW_PREMULTIPLIED_ALPHA | DWM_WINDOW_SHAPED)) ||
        (Window->BlurFlags & DWM_BLUR_ENABLE) ||
        ((Window->ChromeFlags & DWM_CHROME_NO_REDIRECTION) != 0) ||
        DwmBackdropIsShellWindowGlass(Window) || DwmBackdropIsKeyMaterial(Window) ||
        !DwmGpuWindowGeometry(Window, State.Scene.Space.OriginX, State.Scene.Space.OriginY, &Owner) ||
        !DwmGpuDamageBounds(Rect, State.Width, State.Height, Owner.Left, Owner.Top,
                            Owner.Left + Owner.Width, Owner.Top + Owner.Height))
    {
        return FALSE;
    }
    LONG Inset = (LONG)min(Window->CornerRadius, (ULONG)min(max(Owner.Width, 0L) / 2, max(Owner.Height, 0L) / 2));
    InflateRect(Rect, -Inset, -Inset);
    if ((Window->LayerFlags & DWM_WINDOW_FRAME_ALPHA) ||
        (Window->ChromeFlags & DWM_CHROME_DWM_FRAME) != 0)
    {
        RECTL Interior;
        RECT Content;

        if (Owner.Width != (LONG)Window->cx || Owner.Height != (LONG)Window->cy)
            return FALSE;
        DwmFrameInterior(Window, &Interior);
        SetRect(&Content, Interior.left, Interior.top, Interior.right, Interior.bottom);
        OffsetRect(&Content, Owner.Left, Owner.Top);
        return IntersectRect(Rect, Rect, &Content);
    }
    return Rect->right > Rect->left && Rect->bottom > Rect->top;
}

/* A client the display can show as an overlay plane: an opaque retained
 * frame in scanout memory, unscaled, wholly on screen, and not covered by
 * any window, shadow or material above it. */
static BOOL
OverlayClient(ULONG Index, RECT *Rect)
{
    const DWM_WIN *Window = &State.Scene.Windows[Index];
    DWM_GPU_WINDOW_GEOMETRY Owner, Client;

    if (Window->DCompTargetFlags != 0 ||
        ForeignAdapter(Window) ||
        (Window->LayerFlags & (DWM_WINDOW_DX_RETAINED | DWM_WINDOW_DX_SCANOUT)) !=
            (DWM_WINDOW_DX_RETAINED | DWM_WINDOW_DX_SCANOUT) ||
        !OpaqueClientRect(Window, Rect) ||
        !DwmGpuWindowGeometry(Window, State.Scene.Space.OriginX, State.Scene.Space.OriginY, &Owner) ||
        !DwmGpuClientGeometry(Window, &Owner, &Client) ||
        Client.Width != (LONG)Window->DxWidth || Client.Height != (LONG)Window->DxHeight ||
        Window->DxSourceX != 0 || Window->DxSourceY != 0 ||
        Window->DxSourceWidth != Window->DxWidth || Window->DxSourceHeight != Window->DxHeight ||
        Window->DxRotation > DWM_DX_ROTATION_IDENTITY || Window->DxColorSpace != 0 ||
        (Window->LayerFlags & DWM_WINDOW_DX_UNSCALED) != 0 ||
        Rect->left != Client.Left || Rect->top != Client.Top ||
        Rect->right != Client.Left + Client.Width || Rect->bottom != Client.Top + Client.Height)
    {
        return FALSE;
    }
    for (ULONG Above = Index + 1; Above < State.Scene.Count; ++Above)
    {
        RECT Bounds;
        if (DwmGpuSceneWindowBounds(&State.Scene.Windows[Above], &State.Scene.Space, FALSE, &Bounds) &&
            DwmGpuDamageIntersects(&Bounds, Rect))
            return FALSE;
        if (DwmGpuSceneWindowBounds(&State.Scene.Windows[Above], &State.Scene.Space, TRUE, &Bounds) &&
            DwmGpuDamageIntersects(&Bounds, Rect))
            return FALSE;
    }
    return TRUE;
}

/* Chooses this frame's overlay planes, largest first. */
static void
SelectOverlays(void)
{
    State.OverlayCount = 0;
    if (State.OverlayChain == NULL || !State.SceneCurrent || State.OverlayFailures >= 3 || State.OutputTurn != 0)
        return;
    for (ULONG Index = 0; Index < State.Scene.Count; ++Index)
    {
        const DWM_WIN *Window = &State.Scene.Windows[Index];
        RECT Rect, Inside;
        if (!OverlayClient(Index, &Rect) || !IntersectRect(&Inside, &Rect, &State.OutputRect) || !EqualRect(&Inside, &Rect))
            continue;
        ClientSource *Source = ImportClientSource(Window);
        Texture *Image = Import(Window, TRUE);
        if (Source == NULL || Image == NULL)
            continue;
        ULONG Slot = State.OverlayCount;
        LONGLONG Area = (LONGLONG)(Rect.right - Rect.left) * (Rect.bottom - Rect.top);
        if (Slot == ARRAYSIZE(State.Overlays))
        {
            /* Replace the smallest if this one is larger. */
            Slot = 0;
            for (ULONG Other = 1; Other < ARRAYSIZE(State.Overlays); ++Other)
            {
                const RECT &A = State.Overlays[Other].Client, &B = State.Overlays[Slot].Client;
                if ((LONGLONG)(A.right - A.left) * (A.bottom - A.top) < (LONGLONG)(B.right - B.left) * (B.bottom - B.top))
                    Slot = Other;
            }
            const RECT &Smallest = State.Overlays[Slot].Client;
            if ((LONGLONG)(Smallest.right - Smallest.left) * (Smallest.bottom - Smallest.top) >= Area)
                continue;
        }
        else
            ++State.OverlayCount;
        State.Overlays[Slot].Window = Window;
        State.Overlays[Slot].SurfaceId = Window->SurfaceId;
        State.Overlays[Slot].Client = Rect;
        State.Overlays[Slot].Resource = Source->Resource;
        State.Overlays[Slot].Image = Image;
    }
}

static void
RepairStaleStrips(const BlurTarget *Target)
{
    const DWM_GPU_SCENE_SPACE *Space = &State.Scene.Space;
    RECT Interests[4];
    ULONG Count;

    if (Target->Stale == 0)
        return;
    Count = DwmGpuFrameBlurInterests(&Target->Owner, Space->BlurRadius, Space->OriginX, Space->OriginY,
                                     State.Width, State.Height, Interests);
    assert(Count == Target->Shown.Count);
    assert(Target->Stale >> Count == 0);
    for (ULONG Index = 0; Index < Count; ++Index)
        if (Target->Stale & (1u << Index))
            DwmRepairAdd(&State.Repair, Interests[Index]);
}

/* A material window whose lower scene is unchanged redraws from last frame's
 * filtered capture. That capture adds damage and reads canvas pixels only
 * around the strips to filter again, so pin it where this frame's other
 * captures cannot evict it. Keep one target free for captures that are
 * taken. */
static void
PinCachedCaptures(void)
{
    ULONG Pinned = 0;

    ZeroMemory(State.CachedCapture, sizeof(State.CachedCapture));
    ZeroMemory(State.StaleCapture, sizeof(State.StaleCapture));
    for (ULONG Slot = 0; Slot < ARRAYSIZE(State.Blurs); ++Slot)
        State.Blurs[Slot].Pinned = FALSE;
    for (ULONG Index = 0; State.SceneCurrent && Index < State.Scene.Count &&
         Pinned + 1 < ARRAYSIZE(State.Blurs); ++Index)
    {
        const DWM_WIN *Window = &State.Scene.Windows[Index];
        const RECTL *Rectangles = NULL;
        ULONG Filter;
        RECT Bounds;

        Rectangles = DwmGpuWindowBlurRects(Window, State.Scene.BlurRects, State.Scene.BlurRectCount);
        if (State.LowerChanges[Index] == DWM_GPU_LOWER_UNKNOWN ||
            !DwmGpuServableCapture(Window, Rectangles, State.Scene.Space.BlurRadius, State.Scene.Space.OriginX,
                                   State.Scene.Space.OriginY, State.Width, State.Height, &Filter, &Bounds))
            continue;
        DWM_WIN Owner = DwmGpuCacheBlurOwner(Window);
        for (ULONG Slot = 0; Slot < ARRAYSIZE(State.Blurs); ++Slot)
        {
            BlurTarget *Target = &State.Blurs[Slot];
            if (!Target->Pinned && Target->Valid && Target->ValidFrame == State.Frame &&
                Target->Call == 0 && Target->Radius == Filter && EqualRect(&Target->Bounds, &Bounds) &&
                memcmp(&Target->Owner, &Owner, sizeof(Owner)) == 0)
            {
                Target->Pinned = TRUE;
                State.CachedCapture[Index] = TRUE;
                State.StaleCapture[Index] = Target->Stale != 0;
                RepairStaleStrips(Target);
                ++Pinned;
                break;
            }
        }
    }
}

/* Pick the opaque client inside this frame's damage that hides the most
 * lower-layer drawing; the bottom window hides none. Layers drawn
 * beneath it within its rectangle would be overwritten, so they are skipped.
 * Those pixels stay stale on the canvas, so no capture drawn before the
 * client may read them: a lower window's capture must miss the rectangle,
 * and the window's own material blur stays outside it by its radius. */
static void
SelectOccluder(void)
{
    LONGLONG Best = 0;

    State.OccluderActive = FALSE;
    State.OccluderBase = FALSE;
    State.OccluderIndex = ~0ul;
    if (!State.SceneCurrent)
        return;
    for (ULONG Index = 0; Index < State.Scene.Count; ++Index)
    {
        const DWM_WIN *Window = &State.Scene.Windows[Index];
        RECT Rect, Visible, Capture;
        BOOL Clear = TRUE, Base = FALSE;

        if (Window->DCompTargetFlags != 0)
            continue;
        if (!OpaqueClientRect(Window, &Rect))
        {
            if (!OpaqueBaseRect(Window, &Rect))
                continue;
            Base = TRUE;
        }
        /* A capture served from cache reads no canvas pixels. */
        if ((!State.CachedCapture[Index] || State.StaleCapture[Index]) &&
            DwmGpuSceneWindowBounds(Window, &State.Scene.Space, TRUE, &Capture))
        {
            ULONG CaptureRadius = 0;

            DwmBackdropPlanNeedsLowerSceneCapture(Window, State.Scene.Space.BlurRadius, &CaptureRadius);
            LONG Radius = (LONG)CaptureRadius + 2;
            InflateRect(&Rect, -Radius, -Radius);
        }
        if (!IntersectRect(&Visible, &Rect, &State.Draw))
            continue;
        for (ULONG Lower = 0; Clear && Lower < Index; ++Lower)
        {
            if ((!State.CachedCapture[Lower] || State.StaleCapture[Lower]) &&
                DwmGpuSceneWindowBounds(&State.Scene.Windows[Lower], &State.Scene.Space, TRUE, &Capture) &&
                DwmGpuDamageIntersects(&Capture, &Visible))
                Clear = FALSE;
        }
        LONGLONG Area = DwmGpuOccluderHiddenArea(State.Scene.Windows, Index, &State.Scene.Space, &Visible);
        if (Clear && Area > Best)
        {
            Best = Area;
            State.Occluder = Visible;
            State.OccluderIndex = Index;
            State.OccluderBase = Base;
        }
    }
    State.OccluderActive = Best != 0;
}

BOOL
DwmD3dBegin(ULONG BackdropColor, const BYTE *BackdropPixels, BOOL RefreshBackdrop,
            const RECT *Damage, ULONG DamageCount, BOOL Capture)
{
    if (!State.Active || !FinishGpuReads())
        return FALSE;
    /* Each draw retains its constants until the frame's GPU reads retire. */
    State.NextConstants = State.ConstantsHead;
    ++State.Frame;
    State.BlurOwnerValid = FALSE;
    /* Flatten pre-animation window snapshots while State.Surfaces still holds
     * the previous frame's intact Base and DX textures. */
    PrepareAnimationSnapshots();
    /* Copy new client publications before the canvas has pending draws, so
     * the fence ending here flushes only these copies. Their producers can
     * then reuse the shared buffers while the frame renders and waits for
     * scanout. A failed copy is retried, unfenced, when its window draws. */
    State.ClientCopiesFenced = State.ClientCopiesUnfenced = FALSE;
    State.CopyingClients = TRUE;
    for (ULONG Index = 0; State.SceneCurrent && Index < State.Scene.Count; ++Index)
    {
        const DWM_WIN *Window = &State.Scene.Windows[Index];
        if (Window->DxGlobalShare != 0 && Window->DxUpdateId != 0)
        {
            DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_TEXTURE);
            Texture *Client = Import(Window, TRUE);
            DptEnd(&g_DwmPresentTrace, Trace, Client != NULL, 0);
        }
    }
    State.CopyingClients = FALSE;
    if (State.WorkPending)
    {
        State.Context->End(State.ClientCopies);
        State.Context->Flush();
        State.ClientCopiesFenced = TRUE;
    }
    /* A copy for screen reads has no overlay planes: draw their clients */
    if (Capture)
        State.OverlayCount = 0;
    else
        SelectOverlays();
    State.PixelsPending = FALSE;
    RECT Full = {0, 0, State.Width, State.Height}, Part;
    BOOL Incremental = State.FrameValid && !RefreshBackdrop && Damage != NULL;
    State.Repair.Count = 0;
    if (Incremental)
    {
        for (ULONG Index = 0; Index < DamageCount; ++Index)
        {
            if (!DwmGpuDamageBounds(&Part, State.Width, State.Height, Damage[Index].left, Damage[Index].top,
                                    Damage[Index].right, Damage[Index].bottom))
                continue;
            /* The display shows an overlay client over whatever lies below. */
            BOOL Covered = FALSE;
            for (ULONG Overlay = 0; !Covered && Overlay < State.OverlayCount; ++Overlay)
            {
                RECT Union;
                UnionRect(&Union, &Part, &State.Overlays[Overlay].Client);
                Covered = EqualRect(&Union, &State.Overlays[Overlay].Client);
            }
            if (!Covered)
                DwmRepairAdd(&State.Repair, Part);
        }
        if (DwmGpuDamageBounds(&Part, State.Width, State.Height, State.Scene.AnimationDamage.left,
                               State.Scene.AnimationDamage.top, State.Scene.AnimationDamage.right,
                               State.Scene.AnimationDamage.bottom))
            DwmRepairAdd(&State.Repair, Part);
        /* A client that stops being an overlay was never drawn below it. */
        for (ULONG Previous = 0; Previous < State.PreviousOverlayCount; ++Previous)
        {
            BOOL Still = FALSE;
            for (ULONG Overlay = 0; !Still && Overlay < State.OverlayCount; ++Overlay)
                Still = EqualRect(&State.PreviousOverlays[Previous], &State.Overlays[Overlay].Client);
            if (!Still)
                DwmRepairAdd(&State.Repair, State.PreviousOverlays[Previous]);
        }
    }
    /* Only overlay content changed: the frame flips with nothing to draw. */
    if (State.Repair.Count == 0 && !(Incremental && (State.OverlayCount != 0 || State.CaptureRepair.Count != 0)))
        DwmRepairAdd(&State.Repair, Full);
    PinCachedCaptures();
    DwmRepairExpandBlur(&State.Repair, State.Width, State.Height, State.Scene.Windows, State.Scene.Count,
                        State.Scene.Space.OriginX, State.Scene.Space.OriginY, State.Scene.Space.BlurRadius,
                        State.Scene.BlurRects, State.Scene.BlurRectCount, State.CachedCapture);
    State.Clip = State.Repair;
    SetRectEmpty(&State.Draw);
    for (ULONG Index = 0; Index < State.Clip.Count; ++Index)
        DwmGpuDamageUnion(&State.Draw, &State.Clip.Parts[Index]);
    /* What the copy for screen reads drew in this frame is presented too. */
    if (Capture)
    {
        State.CaptureRepair = State.Repair;
    }
    else
    {
        for (ULONG Index = 0; Index < State.CaptureRepair.Count; ++Index)
            DwmRepairAdd(&State.Repair, State.CaptureRepair.Parts[Index]);
        State.CaptureRepair.Count = 0;
    }
    SelectOccluder();
    Constants Data = {};
    SetRectangle(Data, 0, 0, State.Width, State.Height);
    SetColor(Data.Brush, BackdropColor);
    if (BackdropPixels == NULL)
    {
        if (!Draw(State.Canvas, Solid, State.Draw, Data))
            return FALSE;
        if (RefreshBackdrop)
            DwmBackdropNotifyWallpaperUpdated(BackdropColor);
        return TRUE;
    }
    if (State.Backdrop.Resource == NULL)
    {
        DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_CPU_UPLOAD);
        BOOL Success = CreateTexture(State.Backdrop, State.Width, State.Height, FALSE, BackdropPixels, State.Width * 4);
        DptEnd(&g_DwmPresentTrace, Trace, Success, Success ? (ULONGLONG)State.Width * State.Height * sizeof(ULONG) : 0);
        if (!Success)
            return FALSE;
        DwmBackdropNotifyWallpaperUpdated(BackdropColor);
    }
    else if (RefreshBackdrop)
    {
        DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_CPU_UPLOAD);
        State.Context->UpdateSubresource(State.Backdrop.Resource, 0, NULL, BackdropPixels, State.Width * 4, 0);
        BOOL Success = Result(State.Device->GetDeviceRemovedReason(), "Wallpaper update");
        DptEnd(&g_DwmPresentTrace, Trace, Success, Success ? (ULONGLONG)State.Width * State.Height * sizeof(ULONG) : 0);
        if (!Success)
            return FALSE;
        DwmBackdropNotifyWallpaperUpdated(BackdropColor);
    }
    if (State.Software && State.Backdrop.Format == State.Canvas.Format &&
        State.Backdrop.Width == State.Width && State.Backdrop.Height == State.Height)
        return CopyLayer(State.Backdrop, 0, 0, State.Draw);
    return Draw(State.Canvas, Copy, State.Draw, Data, State.Backdrop.View, NULL, FALSE, FALSE, NULL, NULL, TRUE);
}

/* The part of the canvas this frame draws, after DwmD3dBegin. */
ULONGLONG
DwmD3dRedrawnPixels(void)
{
    ULONGLONG Pixels = 0;

    for (ULONG Index = 0; Index < State.Clip.Count; ++Index)
    {
        const RECT *Part = &State.Clip.Parts[Index];
        Pixels += (ULONGLONG)(Part->right - Part->left) * (Part->bottom - Part->top);
    }
    return Pixels;
}

/* The canvas an opaque client covers, where the base below it must not show through a fading window. */
static BOOL
FadingClientRect(const DWM_WIN *Window, LONG OriginX, LONG OriginY, RECT *Rect)
{
    DWM_GPU_WINDOW_GEOMETRY Owner, Client;

    return (Window->LayerFlags & DWM_LWA_ALPHA) && Window->Alpha < 255 &&
           !(Window->LayerFlags & (DWM_LWA_COLORKEY | DWM_WINDOW_PREMULTIPLIED_ALPHA | DWM_WINDOW_DX_PREMULTIPLIED_ALPHA)) &&
           DwmGpuWindowGeometry(Window, OriginX, OriginY, &Owner) && DwmGpuClientGeometry(Window, &Owner, &Client) &&
           DwmGpuDamageBounds(Rect, State.Width, State.Height, Client.Left, Client.Top, Client.Left + Client.Width,
                              Client.Top + Client.Height) &&
           DwmGpuClipClient(Window, &Owner, Rect);
}

static BOOL
DrawBaseLayer(const DWM_WIN *Window, const BYTE *Pixels, LONG OriginX, LONG OriginY, const Texture *Client)
{
    RECT Covered, Hidden;

    if (Client == NULL || !FadingClientRect(Window, OriginX, OriginY, &Covered))
        return DrawLayer(Window, Pixels, FALSE, OriginX, OriginY);
    const RECT Around[] = {{0, 0, State.Width, Covered.top},
                           {0, Covered.top, Covered.left, Covered.bottom},
                           {Covered.right, Covered.top, State.Width, Covered.bottom},
                           {0, Covered.bottom, State.Width, State.Height}};
    for (ULONG Index = 0; Index < ARRAYSIZE(Around); ++Index)
        if (!IsRectEmpty(&Around[Index]) &&
            !DrawLayer(Window, Pixels, FALSE, OriginX, OriginY, NULL, &Around[Index]))
            return FALSE;
    for (ULONG Index = 0; DwmFrameHiddenRect(Window, Index, OriginX, OriginY, &Covered, &Hidden); ++Index)
        if (!IsRectEmpty(&Hidden) && !DrawLayer(Window, Pixels, FALSE, OriginX, OriginY, NULL, &Hidden))
            return FALSE;
    return TRUE;
}

/* Draws the frame of a window where the windows above it leave it visible. */
static BOOL
DrawClientLayer(const DWM_WIN *Window, LONG OriginX, LONG OriginY, Texture *Client)
{
    RECT Shown;

    if (!(Window->LayerFlags & DWM_WINDOW_DX_CLIPPED))
        return DrawLayer(Window, NULL, TRUE, OriginX, OriginY, Client);
    for (ULONG Index = 0; DwmFrameShownRect(Window, Index, OriginX, OriginY, &Shown); ++Index)
        if (!DrawLayer(Window, NULL, TRUE, OriginX, OriginY, Client, &Shown))
            return FALSE;
    return TRUE;
}

static BOOL
DrawWindowLayers(const DWM_WIN *Window, const BYTE *Pixels, LONG OriginX, LONG OriginY, Texture *Client)
{
    /* An occluding base layer draws whole. */
    if (State.OccluderBase && State.WindowIndex >= State.OccluderIndex)
        State.OccluderActive = FALSE;
    if (Window->BaseUpdateId != 0 && !DrawBaseLayer(Window, Pixels, OriginX, OriginY, Client))
        return FALSE;
    /* A client capture also sees its owner's newly drawn base pixels. */
    State.BlurOwnerValid = FALSE;
    /* The occluding client itself, and everything above it, draws whole. */
    if (State.WindowIndex >= State.OccluderIndex)
        State.OccluderActive = FALSE;
    for (ULONG Index = 0; Client != NULL && Index < State.OverlayCount; ++Index)
        if (State.Overlays[Index].SurfaceId == Window->SurfaceId)
            return TRUE;
    if (Client != NULL && !DrawClientLayer(Window, OriginX, OriginY, Client))
        return FALSE;
    return TRUE;
}

BOOL
DwmD3dWindow(const DWM_WIN *Window, const BYTE *Pixels, LONG OriginX, LONG OriginY)
{
    if (!State.Active || Window == NULL || Window->cx <= 0 || Window->cy <= 0)
        return FALSE;
    Texture *Client = NULL;
    if (Window->DxGlobalShare != 0 && Window->DxUpdateId != 0)
    {
        /* Even a clipped client needs its new publication copied before the
         * frame acknowledgement lets the producer reuse the shared buffer. */
        DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_TEXTURE);
        Client = Import(Window, TRUE);
        DptEnd(&g_DwmPresentTrace, Trace, Client != NULL, 0);
        if (State.PixelsPending)
            return FALSE;
    }
    if (!(Window->LayerFlags & DWM_WINDOW_SHAPED))
        return DrawWindowLayers(Window, Pixels, OriginX, OriginY, Client);
    DWM_REPAIR_SET Clip = State.Clip;
    RECT Draw = State.Draw, Part;
    BOOL Drawn = TRUE;
    for (ULONG Index = 0; Drawn && DwmWindowShapeClip(Window, Index, &Draw, OriginX, OriginY, &Part); ++Index)
    {
        State.Clip.Count = 0;
        for (ULONG Repair = 0; Repair < Clip.Count; ++Repair)
            State.Clip.Count += IntersectRect(&State.Clip.Parts[State.Clip.Count], &Clip.Parts[Repair], &Part) != FALSE;
        if (State.Clip.Count == 0)
            continue;
        State.Draw = Part;
        Drawn = DrawWindowLayers(Window, Pixels, OriginX, OriginY, Client);
    }
    State.Clip = Clip;
    State.Draw = Draw;
    return Drawn;
}

static BOOL
DrawExistingWindowLayers(const DWM_WIN *Window, LONG OriginX, LONG OriginY,
                         Texture *Base, Texture *Client)
{
    if (Base != NULL && !DrawLayer(Window, NULL, FALSE, OriginX, OriginY, Base))
        return FALSE;
    if (Client != NULL && !DrawClientLayer(Window, OriginX, OriginY, Client))
        return FALSE;
    return TRUE;
}

/* A layered child in the picture of its top-level window, which leaves the opacity of that window out */
static BOOL
DrawLayeredChild(const DWM_WIN *Owner, DWM_WIN *Child, LONG OriginX, LONG OriginY)
{
    const BYTE *Pixels = NULL;

    if (DwmD3dNeedsSurfacePixels(Child) && (State.SurfaceView == NULL || (Pixels = State.SurfaceView(Child)) == NULL))
        return FALSE;
    Child->AnimFlags = 0;
    if ((Owner->LayerFlags & DWM_LWA_ALPHA) && Owner->Alpha != 0)
        Child->Alpha = min((Child->Alpha * 255 + Owner->Alpha / 2) / Owner->Alpha, 255u);
    return DwmD3dWindow(Child, Pixels, OriginX, OriginY);
}

static BOOL
FlattenWindowToTexture(const DWM_WIN *Window, const BYTE *Pixels,
                       Texture &Out, BOOL UseExistingSurfacesOnly, BOOL ChromeOnly = FALSE,
                       Texture *ReadClient = NULL, LONG SceneX = 0, LONG SceneY = 0, BOOL ReadVisuals = FALSE,
                       ULONG Children = 0)
{
    if (!State.Active || Window == NULL || Window->cx <= 0 || Window->cy <= 0)
        return FALSE;
    if (Out.Resource == NULL || Out.Width != Window->cx || Out.Height != Window->cy || Out.Target == NULL)
    {
        if (!CreateTexture(Out, Window->cx, Window->cy, TRUE))
            return FALSE;
    }

    Texture *ExistingBase = NULL, *ExistingClient = NULL;
    if (UseExistingSurfacesOnly)
    {
        if (Window->BaseUpdateId != 0)
        {
            Surface *S = DrawnSurface(Window, FALSE);
            if (S != NULL)
                ExistingBase = &S->Image;
        }
        if (Window->DxGlobalShare != 0 && Window->DxUpdateId != 0)
        {
            Surface *S = DrawnSurface(Window, TRUE);
            if (S != NULL)
                ExistingClient = &S->Image;
        }
    }

    FLOAT ClearColor[4] = {0.0f, 0.0f, 0.0f, ReadVisuals && (Window->ChromeFlags & DWM_CHROME_NO_REDIRECTION) ? 1.0f : 0.0f};
    UnbindTextures();
    State.Context->ClearRenderTargetView(Out.Target, ClearColor);

    Texture SavedCanvas = State.Canvas;
    LONG SavedWidth = State.Width, SavedHeight = State.Height;
    RECT SavedDraw = State.Draw;
    DWM_REPAIR_SET SavedClip = State.Clip;
    BOOL SavedOccluder = State.OccluderActive;
    BOOL SavedBlurOwner = State.BlurOwnerValid;
    BOOL SavedCapturing = State.CapturingSnapshot;

    State.Canvas = Out;
    State.Width = Window->cx;
    State.Height = Window->cy;
    SetRect(&State.Draw, 0, 0, Window->cx, Window->cy);
    State.Clip.Count = 1;
    State.Clip.Parts[0] = State.Draw;
    State.OccluderActive = FALSE;
    State.BlurOwnerValid = FALSE;
    State.CapturingSnapshot = TRUE;

    DWM_WIN Flat = *Window;
    Flat.AnimFlags = 0;
    Flat.Alpha = 255;
    Flat.LayerFlags &= ~DWM_LWA_ALPHA;
    LONG OrgX = Flat.x;
    LONG OrgY = Flat.y;
    DWM_WIN Whole = Flat;
    if (ReadVisuals)
        Whole.LayerFlags &= ~DWM_WINDOW_HAS_CHILD_LAYERS;

    if (ChromeOnly)
    {
        if (Flat.ChromeFlags & DWM_CHROME_DWM_CAPTION)
        {
            RECT Borders;

            ComposedFrameBorders(Window, &Borders);
            Flat.ChromeFlags |= DWM_CHROME_NO_REDIRECTION;
            Flat.ClientX = Borders.left;
            Flat.ClientY = Borders.top;
            Flat.ClientWidth = max(0L, Window->cx - Borders.left - Borders.right);
            Flat.ClientHeight = max(0L, Window->cy - Borders.top - Borders.bottom);
            if (Flat.BackdropRegion != 0)
                Flat.BackdropRegion = DWM_BACKDROP_REGION_NONCLIENT;
        }
        else
        {
            Flat.BackdropRegion = 0;
        }
        SetRect(&State.ReadScene, SceneX - OrgX, SceneY - OrgY, SceneX - OrgX + SavedWidth, SceneY - OrgY + SavedHeight);
    }
    BOOL Ok = ChromeOnly ? ReadClient == NULL || DrawClientLayer(Window, OrgX, OrgY, ReadClient) : TRUE;
    if (Ok)
        Ok = DwmBackdropRenderWindow(&Flat, NULL, OrgX, OrgY, 0);
    if (Ok && !ChromeOnly)
    {
        if (UseExistingSurfacesOnly)
        {
            if (!(Flat.LayerFlags & DWM_WINDOW_SHAPED))
            {
                Ok = DrawExistingWindowLayers(&Flat, OrgX, OrgY, ExistingBase, ExistingClient);
            }
            else
            {
                RECT FullDraw = State.Draw, Part;
                for (ULONG Index = 0; Ok && DwmWindowShapeClip(&Flat, Index, &FullDraw, OrgX, OrgY, &Part); ++Index)
                {
                    State.Clip.Count = 1;
                    State.Clip.Parts[0] = Part;
                    State.Draw = Part;
                    Ok = DrawExistingWindowLayers(&Flat, OrgX, OrgY, ExistingBase, ExistingClient);
                }
                State.Draw = FullDraw;
                State.Clip.Count = 1;
                State.Clip.Parts[0] = FullDraw;
            }
        }
        else
        {
            Ok = DwmD3dWindow(&Flat, Pixels, OrgX, OrgY);
        }
    }
    if (Ok)
        Ok = DwmChromeRenderExtendedButtons(&Flat, OrgX, OrgY);
    if (Ok && (!ChromeOnly || ReadVisuals))
        Ok = DwmD3dVisualTree(&Whole, FALSE, OrgX, OrgY);
    for (ULONG Index = 1; Ok && Index <= Children; ++Index)
    {
        DWM_WIN Child = Window[Index];

        if (!(Child.ChromeFlags & DWM_CHROME_NO_REDIRECTION))
        {
            if (ReadVisuals)
                Ok = DrawLayeredChild(Window, &Child, OrgX, OrgY);
            continue;
        }
        /* The backing already holds a frame without an update */
        if (Child.DxUpdateId == 0 || (!ReadVisuals && (Child.LayerFlags & DWM_WINDOW_DX_FLIP)))
            continue;
        Child.AnimFlags = 0;
        Child.LayerFlags &= ~DWM_LWA_ALPHA;
        Ok = DrawClientLayer(&Child, OrgX, OrgY, NULL);
    }
    if (Ok && (!ChromeOnly || ReadVisuals))
        Ok = DwmD3dVisualTree(&Whole, TRUE, OrgX, OrgY);
    if (Ok)
        Ok = DwmChromeRenderWindow(&Flat, OrgX, OrgY);

    UnbindTextures();
    State.Canvas = SavedCanvas;
    State.Width = SavedWidth;
    State.Height = SavedHeight;
    State.Draw = SavedDraw;
    State.Clip = SavedClip;
    State.OccluderActive = SavedOccluder;
    State.BlurOwnerValid = SavedBlurOwner;
    State.CapturingSnapshot = SavedCapturing;
    SetRectEmpty(&State.ReadScene);
    return Ok;
}

/* FALSE when the frame is not ready yet; a frame that cannot be imported is NULL */
static BOOL
ImportForRead(const DWM_WIN *Window, Texture **Client)
{
    MissedPublication *Missed = &State.Missed[Window->SurfaceId % DWM_MAX_SURFACES][TRUE], KeptMissed = *Missed;
    BOOL KeptPending = State.PixelsPending, Late;

    State.PixelsPending = FALSE;
    *Client = Import(Window, TRUE);
    Late = State.PixelsPending;
    State.PixelsPending = KeptPending;
    if (*Client == NULL)
        *Missed = KeptMissed;
    return !Late;
}

/* A new window has no material to read before its opening animation has ended and one more frame is drawn. A window
 * that is covered or whose animation is held gets none: its read goes on without. */
static BOOL
ReadWaitsForMaterial(const DWM_WIN *Window, ULONGLONG Request)
{
    static ULONGLONG Waited;
    static LONG Place[5];
    const LONG Now[5] = {Window->AnimX, Window->AnimY, Window->AnimCx, Window->AnimCy, (LONG)Window->Alpha};
    DWM_BACKDROP_PLAN Plan;
    DwmGpuBlurResult Shown;

    DwmBackdropEvaluatePlan(Window, 0, &Plan);
    if (Plan.Policy == DwmBackdropPolicyDisabled || Plan.Effect != DwmBackdropEffectGaussianAcrylic ||
        DwmGpuInternalShownBackdrop(Window->SurfaceId, &Shown) ||
        (Waited == Request && memcmp(Place, Now, sizeof(Place)) == 0))
        return FALSE;
    Waited = Request;
    memcpy(Place, Now, sizeof(Place));
    return TRUE;
}

BOOL
DwmGpuComposeReadChrome(const DWM_WIN *Window, ULONGLONG Request, ULONG Content, LONG OriginX, LONG OriginY,
                        DWM_SURFACE_VIEW SurfaceView)
{
    const BOOL ReadClient = (Content & DWM_READ_CLIENT) != 0, ReadVisuals = (Content & DWM_READ_VISUALS) != 0;
    DWM_CHROME_COPY Copy = {};
    D3D11_TEXTURE2D_DESC Desc;
    D3D11_MAPPED_SUBRESOURCE Mapped = {};
    ID3D11Texture2D *Staging = NULL;
    Texture Image = {};

    Copy.Request = Request;
    if (Window && State.Active && (Window->ChromeFlags & DWM_CHROME_DWM_CAPTION) &&
        ReadWaitsForMaterial(Window, Request))
        return FALSE;
    if (Window && (Content != 0 || (Window->ChromeFlags & DWM_CHROME_DWM_CAPTION)) && State.Active && FinishGpuReads())
    {
        Texture *Client = NULL, *Child;
        ULONG Children = 0;

        if (ReadClient && !ImportForRead(Window, &Client))
            return FALSE;
        if ((ReadVisuals || (Content & DWM_READ_CHILDREN)) && (Window->LayerFlags & DWM_WINDOW_HAS_CHILD_LAYERS))
        {
            do
            {
                ++Children;
                if (ReadVisuals && !(Window[Children].ChromeFlags & DWM_CHROME_NO_REDIRECTION) &&
                    DwmD3dNeedsSurfacePixels(&Window[Children]) && SurfaceView(&Window[Children]) == NULL)
                {
                    return FALSE;
                }
                if ((ReadVisuals || !(Window[Children].LayerFlags & DWM_WINDOW_DX_FLIP)) &&
                    !ImportForRead(&Window[Children], &Child))
                {
                    return FALSE;
                }
            } while (!(Window[Children].LayerFlags & DWM_WINDOW_LAST_CHILD_LAYER));
        }
        State.NextConstants = State.ConstantsHead;
        State.SurfaceView = SurfaceView;
        if ((!ReadClient || Client != NULL) &&
            FlattenWindowToTexture(Window, NULL, Image, FALSE, TRUE, Client, OriginX, OriginY, ReadVisuals,
                                   Children))
        {
            Image.Resource->GetDesc(&Desc);
            Desc.Usage = D3D11_USAGE_STAGING;
            Desc.BindFlags = 0;
            Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            Desc.MiscFlags = 0;
            if (SUCCEEDED(State.Device->CreateTexture2D(&Desc, NULL, &Staging)))
            {
                State.Context->CopyResource(Staging, Image.Resource);
                if (SUCCEEDED(State.Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Mapped)))
                {
                    Copy.Pixels = (ULONGLONG)(ULONG_PTR)Mapped.pData;
                    Copy.Pitch = Mapped.RowPitch;
                    Copy.Width = Desc.Width;
                    Copy.Height = Desc.Height;
                }
            }
        }
    }
    DwmKmChrome((DWORD_PTR)&Copy);
    if (Copy.Pixels)
        State.Context->Unmap(Staging, 0);
    Release(Staging);
    Image.Reset();
    return TRUE;
}

static void
PrepareAnimationSnapshots(void)
{
    if (!State.SceneCurrent)
        return;

    for (ULONG Index = 0; Index < State.Scene.Count; ++Index)
    {
        const DWM_WIN *Window = &State.Scene.Windows[Index];
        if (Window->AnimFlags == 0)
        {
            AnimSnapshot *Snap = FindAnimSnapshot(Window->SurfaceId);
            if (Snap != NULL)
                Snap->Reset();
            continue;
        }

        AnimSnapshot *Snap = AllocAnimSnapshot(Window->SurfaceId);
        if (!Snap->Used || Snap->AnimFlags != Window->AnimFlags)
        {
            Snap->Reset();
            Snap->Used = TRUE;
            Snap->SurfaceId = Window->SurfaceId;
            Snap->AnimFlags = Window->AnimFlags;

            StableWindow *Stable = FindStableWindow(Window->SurfaceId);
            if (Stable != NULL && Stable->Valid && Stable->Window.cx > 0 && Stable->Window.cy > 0)
            {
                if (FlattenWindowToTexture(&Stable->Window, NULL, Snap->Start, TRUE))
                {
                    Snap->StartWindow = Stable->Window;
                    Snap->StartValid = TRUE;
                }
            }
        }
        Snap->LastFrame = State.Frame;
    }

    for (ULONG Index = 0; Index < ARRAYSIZE(State.AnimSnapshots); ++Index)
    {
        if (State.AnimSnapshots[Index].Used && State.AnimSnapshots[Index].LastFrame != State.Frame)
            State.AnimSnapshots[Index].Reset();
    }
    for (ULONG Index = 0; Index < ARRAYSIZE(State.StableWindows); ++Index)
    {
        StableWindow *Stable = &State.StableWindows[Index];
        if (Stable->Valid && State.Frame > Stable->LastFrame + 2 &&
            FindAnimSnapshot(Stable->SurfaceId) == NULL)
        {
            Stable->Valid = FALSE;
        }
    }
}

static BOOL
DrawSnapshotQuad(const Texture &Image, const DWM_GPU_WINDOW_GEOMETRY &Geometry, FLOAT Alpha)
{
    if (Image.View == NULL || Alpha <= 0.0f)
        return TRUE;
    RECT Bounds;
    if (!DwmGpuDamageBounds(&Bounds, State.Width, State.Height, Geometry.Left, Geometry.Top,
                            Geometry.Left + Geometry.Width, Geometry.Top + Geometry.Height) ||
        !DrawIntersects(Bounds))
        return TRUE;

    Constants Data = {};
    SetRectangle(Data, Geometry.Left, Geometry.Top, Geometry.Left + Geometry.Width, Geometry.Top + Geometry.Height);
    Data.SourceSize[0] = (FLOAT)Image.Width;
    Data.SourceSize[1] = (FLOAT)Image.Height;
    Data.SourceSize[2] = Alpha;
    return Draw(State.Canvas, DwmShaderPictureLayer, ClipDraw(Bounds), Data,
                Image.View, NULL, TRUE, TRUE);
}

BOOL
DwmD3dAnimatedWindow(const DWM_WIN *Window, const BYTE *Pixels, LONG OriginX, LONG OriginY)
{
    if (!State.Active || Window == NULL || Window->cx <= 0 || Window->cy <= 0)
        return FALSE;

    DWM_GPU_WINDOW_GEOMETRY Geometry;
    if (!DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry))
        return TRUE;

    FLOAT WinAlpha = (Window->LayerFlags & DWM_LWA_ALPHA) ? min(Window->Alpha, 255u) / 255.0f : 1.0f;
    if (WinAlpha <= 0.0f)
        return TRUE;

    AnimSnapshot *Snap = AllocAnimSnapshot(Window->SurfaceId);
    if (!Snap->Used)
    {
        Snap->Used = TRUE;
        Snap->SurfaceId = Window->SurfaceId;
        Snap->AnimFlags = Window->AnimFlags;
    }
    Snap->LastFrame = State.Frame;

    if (Window->AnimFlags == DWM_ANIM_MINIMIZE)
    {
        if (!Snap->StartValid && FlattenWindowToTexture(Window, Pixels, Snap->Start, FALSE))
        {
            Snap->StartWindow = *Window;
            Snap->StartValid = TRUE;
        }
    }
    else
    {
        BOOL NeedTarget = (Window->AnimFlags == DWM_ANIM_RESTORE) || !Snap->StartValid ||
                          Window->cx != Snap->StartWindow.cx || Window->cy != Snap->StartWindow.cy ||
                          Window->Generation != Snap->StartWindow.Generation;
        if (NeedTarget &&
            (!Snap->EndValid || Snap->EndGeneration != Window->Generation ||
             Snap->EndBaseUpdateId != Window->BaseUpdateId ||
             Snap->EndDxUpdateId != Window->DxUpdateId || Snap->EndMissed))
        {
            if (FlattenWindowToTexture(Window, Pixels, Snap->End, FALSE))
            {
                Snap->EndWindow = *Window;
                Snap->EndGeneration = Window->Generation;
                Snap->EndBaseUpdateId = Window->BaseUpdateId;
                Snap->EndDxUpdateId = Window->DxUpdateId;
                Snap->EndMissed = PictureMissed(Window);
                Snap->EndValid = TRUE;
            }
        }
    }
    if (State.PixelsPending)
        return FALSE;

    if (State.WindowIndex >= State.OccluderIndex)
        State.OccluderActive = FALSE;

    if (Snap->StartValid && Snap->EndValid)
    {
        ULONG Fade = DwmAnimationSourceAlpha(&Snap->StartWindow, Window);
        if (!DrawSnapshotQuad(Snap->End, Geometry, WinAlpha))
            return FALSE;
        if (Fade > 0 && !DrawSnapshotQuad(Snap->Start, Geometry, WinAlpha * (Fade / 255.0f)))
            return FALSE;
        return TRUE;
    }
    if (Snap->StartValid)
        return DrawSnapshotQuad(Snap->Start, Geometry, WinAlpha);
    if (Snap->EndValid)
        return DrawSnapshotQuad(Snap->End, Geometry, WinAlpha);
    return TRUE;
}

void
DwmD3dCommitStableWindow(const DWM_WIN *Window)
{
    if (!State.Active || Window == NULL || Window->AnimFlags != 0 ||
        Window->cx <= 0 || Window->cy <= 0)
        return;

    StableWindow *Slot = NULL, *Oldest = &State.StableWindows[0];
    for (ULONG Index = 0; Index < ARRAYSIZE(State.StableWindows); ++Index)
    {
        StableWindow *Cur = &State.StableWindows[Index];
        if (Cur->Valid && Cur->SurfaceId == Window->SurfaceId)
        {
            Slot = Cur;
            break;
        }
        if (!Cur->Valid && Slot == NULL)
            Slot = Cur;
        if (Cur->LastFrame < Oldest->LastFrame)
            Oldest = Cur;
    }
    if (Slot == NULL)
        Slot = Oldest;
    Slot->SurfaceId = Window->SurfaceId;
    Slot->LastFrame = State.Frame;
    Slot->Window = *Window;
    Slot->Valid = TRUE;
}

static DCompGpuSurface *
OpenDCompSurface(const DWM_VISUAL_SURFACE_DESC *Desc)
{
    DCompGpuSurface *Slot = NULL;
    DCompGpuSurface *Oldest = NULL;

    for (ULONG i = 0; i < ARRAYSIZE(State.DCompSurfaces); ++i)
    {
        DCompGpuSurface *Cur = &State.DCompSurfaces[i];
        if (Cur->Used && Cur->Token == Desc->SurfaceToken)
        {
            Slot = Cur;
            break;
        }
        if (!Cur->Used && Slot == NULL)
            Slot = Cur;
        else if (Cur->Used && (Oldest == NULL || Cur->LastFrame < Oldest->LastFrame))
            Oldest = Cur;
    }
    if (Slot == NULL)
        Slot = Oldest;
    if (Slot == NULL)
        return NULL;

    if (Desc->GlobalShare == 0)
    {
        if (Slot->Used && Slot->Token == Desc->SurfaceToken && Slot->Retained && Slot->View != NULL)
        {
            Slot->LastFrame = State.Frame;
            return Slot;
        }
        return NULL;
    }

    BOOL IsForeign = (Desc->AdapterLuid.LowPart != 0 || Desc->AdapterLuid.HighPart != 0) &&
                     (Desc->AdapterLuid.LowPart != State.AdapterLuid.LowPart ||
                      Desc->AdapterLuid.HighPart != State.AdapterLuid.HighPart);

    if (IsForeign)
    {
        if (Desc->Width == 0 || Desc->Height == 0 || Desc->UpdateId == 0)
            return NULL;
        if (Slot->Used && Slot->Foreign && !Slot->Retained && Slot->Token == Desc->SurfaceToken &&
            Slot->Share == Desc->GlobalShare && Slot->Generation == Desc->Generation &&
            Slot->UpdateId == Desc->UpdateId && Slot->View != NULL)
        {
            Slot->LastFrame = State.Frame;
            return Slot;
        }
        DWM_WIN Synthetic = {};
        ULONG Pitch = 0;
        Synthetic.SurfaceId = (ULONG)(Desc->SurfaceToken & 0xFFFFu);
        Synthetic.DxGlobalShare = Desc->GlobalShare;
        Synthetic.DxGeneration = Desc->Generation;
        Synthetic.DxUpdateId = Desc->UpdateId;
        Synthetic.DxAdapterLuid = Desc->AdapterLuid;
        Synthetic.DxWidth = Desc->Width;
        Synthetic.DxHeight = Desc->Height;
        Synthetic.DxFormat = Desc->Format;
        const BYTE *Pixels = DwmDxGetSurfacePixels(&Synthetic, &Pitch);
        if (Pixels == NULL || Pitch < Desc->Width * sizeof(ULONG))
            return NULL;
        /* The readback converts every client format to BGRA8. */
        DXGI_FORMAT TargetFmt = DXGI_FORMAT_B8G8R8A8_UNORM;
        if (!Slot->Used || !Slot->Foreign || Slot->Retained || Slot->Resource == NULL || Slot->View == NULL ||
            Slot->Width != (LONG)Desc->Width || Slot->Height != (LONG)Desc->Height ||
            Slot->Format != TargetFmt)
        {
            Slot->Reset();
            D3D11_TEXTURE2D_DESC NewDesc = {};
            NewDesc.Width = Desc->Width;
            NewDesc.Height = Desc->Height;
            NewDesc.MipLevels = NewDesc.ArraySize = NewDesc.SampleDesc.Count = 1;
            NewDesc.Format = TargetFmt;
            NewDesc.Usage = D3D11_USAGE_DEFAULT;
            NewDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            if (!Result(State.Device->CreateTexture2D(&NewDesc, NULL, &Slot->Resource),
                        "CreateTexture2D dcomp foreign") ||
                !Result(State.Device->CreateShaderResourceView(Slot->Resource, NULL, &Slot->View),
                        "CreateShaderResourceView dcomp foreign"))
            {
                Slot->Reset();
                return NULL;
            }
        }
        UnbindTextures();
        State.Context->UpdateSubresource(Slot->Resource, 0, NULL, Pixels, Pitch, 0);
        State.WorkPending = TRUE;
        Slot->Token = Desc->SurfaceToken;
        Slot->Share = Desc->GlobalShare;
        Slot->Generation = Desc->Generation;
        Slot->UpdateId = Desc->UpdateId;
        Slot->Width = (LONG)Desc->Width;
        Slot->Height = (LONG)Desc->Height;
        Slot->Format = TargetFmt;
        Slot->LastFrame = State.Frame;
        Slot->Foreign = TRUE;
        Slot->Retained = FALSE;
        Slot->Used = TRUE;
        return Slot;
    }

    if (Slot->Used && !Slot->Foreign && !Slot->Retained && Slot->Token == Desc->SurfaceToken &&
        Slot->Share == Desc->GlobalShare && Slot->Generation == Desc->Generation &&
        Slot->View != NULL)
    {
        Slot->LastFrame = State.Frame;
        return Slot;
    }

    Slot->Reset();
    if (!Result(State.Device->OpenSharedResource((HANDLE)(ULONG_PTR)Desc->GlobalShare,
                                                 IID_ID3D11Texture2D, (void **)&Slot->Resource),
                "OpenSharedResource dcomp"))
    {
        Slot->Reset();
        return NULL;
    }
    D3D11_TEXTURE2D_DESC TexDesc;
    Slot->Resource->GetDesc(&TexDesc);
    if (TexDesc.Width == 0 || TexDesc.Height == 0 || !(TexDesc.BindFlags & D3D11_BIND_SHADER_RESOURCE))
    {
        Slot->Reset();
        return NULL;
    }
    if (!Result(State.Device->CreateShaderResourceView(Slot->Resource, NULL, &Slot->View),
                "CreateShaderResourceView dcomp"))
    {
        Slot->Reset();
        return NULL;
    }
    Slot->Token = Desc->SurfaceToken;
    Slot->Share = Desc->GlobalShare;
    Slot->Generation = Desc->Generation;
    Slot->UpdateId = Desc->UpdateId;
    Slot->Width = (LONG)TexDesc.Width;
    Slot->Height = (LONG)TexDesc.Height;
    Slot->Format = TexDesc.Format;
    Slot->LastFrame = State.Frame;
    Slot->Foreign = FALSE;
    Slot->Retained = FALSE;
    Slot->Used = TRUE;
    return Slot;
}

C_ASSERT(sizeof(Constants) == 72 * 16);

static void
FillVisualClipConstants(Constants &Data, const DWM_VISUAL_CLIP_STACK *Clips)
{
    if (State.LayerDepth == 0 && State.VisualHostCornerRadius > 0.0f)
    {
        Data.Extra[0] = State.VisualHostCornerRadius;
        memcpy(Data.SourceOrigin, State.VisualHostBounds, sizeof(Data.SourceOrigin));
    }
    if (Clips == NULL || Clips->Count == 0)
        return;
    ULONG Count = min(Clips->Count, (ULONG)DWM_VISUAL_MAX_SHADER_CLIPS);
    Data.Flags[1] = (FLOAT)Count;
    const DWM_VISUAL_CLIP_PLANE &P0 = Clips->Planes[0];
    memcpy(Data.ClipMatrix, P0.InvMatrix, sizeof(Data.ClipMatrix));
    Data.ClipRect[0] = P0.Left;
    Data.ClipRect[1] = P0.Top;
    Data.ClipRect[2] = P0.Right;
    Data.ClipRect[3] = P0.Bottom;
    memcpy(Data.ClipRadiiX, P0.RadiiX, sizeof(Data.ClipRadiiX));
    memcpy(Data.ClipRadiiY, P0.RadiiY, sizeof(Data.ClipRadiiY));
    if (Count > 1)
    {
        const DWM_VISUAL_CLIP_PLANE &P1 = Clips->Planes[1];
        memcpy(Data.ClipMatrix2, P1.InvMatrix, sizeof(Data.ClipMatrix2));
        Data.ClipRect2[0] = P1.Left;
        Data.ClipRect2[1] = P1.Top;
        Data.ClipRect2[2] = P1.Right;
        Data.ClipRect2[3] = P1.Bottom;
        memcpy(Data.ClipRadiiX2, P1.RadiiX, sizeof(Data.ClipRadiiX2));
        memcpy(Data.ClipRadiiY2, P1.RadiiY, sizeof(Data.ClipRadiiY2));
    }
}

static void
OffsetVisualWorldMatrix(FLOAT WorldMatrix[16], LONG OffX, LONG OffY)
{
    for (int r = 0; r < 4; ++r)
    {
        WorldMatrix[r * 4 + 0] -= (FLOAT)OffX * WorldMatrix[r * 4 + 3];
        WorldMatrix[r * 4 + 1] -= (FLOAT)OffY * WorldMatrix[r * 4 + 3];
    }
}

static Texture &
ActiveVisualTarget(LONG *OutOffX, LONG *OutOffY)
{
    if (State.LayerDepth != 0)
    {
        LayerFrame &Layer = State.Layers[State.LayerDepth - 1];
        *OutOffX = Layer.Bounds.left;
        *OutOffY = Layer.Bounds.top;
        return Layer.Scratch;
    }
    *OutOffX = 0;
    *OutOffY = 0;
    return State.Canvas;
}

extern "C" void
DwmD3dVisualDropSurface(ULONGLONG SurfaceToken)
{
    for (ULONG i = 0; i < ARRAYSIZE(State.DCompSurfaces); ++i)
    {
        if (State.DCompSurfaces[i].Used && State.DCompSurfaces[i].Token == SurfaceToken)
            State.DCompSurfaces[i].Reset();
    }
}

extern "C" BOOL
DwmD3dVisualRetainSurface(ULONGLONG FromToken, ULONGLONG ToToken)
{
    if (!State.Active || State.Device == NULL || State.Context == NULL ||
        FromToken == 0 || ToToken == 0)
    {
        return FALSE;
    }

    DCompGpuSurface *FromSlot = NULL;
    for (ULONG i = 0; i < ARRAYSIZE(State.DCompSurfaces); ++i)
    {
        DCompGpuSurface *Cur = &State.DCompSurfaces[i];
        if (Cur->Used && Cur->Token == FromToken && Cur->Resource != NULL && Cur->View != NULL)
        {
            FromSlot = Cur;
            break;
        }
    }
    if (FromSlot == NULL)
        return FALSE;

    if (FromToken == ToToken && FromSlot->Foreign)
    {
        FromSlot->Share = 0;
        FromSlot->Generation = 0;
        FromSlot->UpdateId = 0;
        FromSlot->Retained = TRUE;
        FromSlot->LastFrame = State.Frame;
        return TRUE;
    }

    D3D11_TEXTURE2D_DESC SrcDesc = {};
    FromSlot->Resource->GetDesc(&SrcDesc);
    if (SrcDesc.Width == 0 || SrcDesc.Height == 0)
        return FALSE;

    D3D11_TEXTURE2D_DESC PrivDesc = {};
    PrivDesc.Width = SrcDesc.Width;
    PrivDesc.Height = SrcDesc.Height;
    PrivDesc.MipLevels = 1;
    PrivDesc.ArraySize = 1;
    PrivDesc.Format = SrcDesc.Format;
    PrivDesc.SampleDesc.Count = 1;
    PrivDesc.Usage = D3D11_USAGE_DEFAULT;
    PrivDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;

    ID3D11Texture2D *PrivTex = NULL;
    ID3D11ShaderResourceView *PrivView = NULL;
    if (FAILED(State.Device->CreateTexture2D(&PrivDesc, NULL, &PrivTex)) || PrivTex == NULL)
        return FALSE;
    if (FAILED(State.Device->CreateShaderResourceView(PrivTex, NULL, &PrivView)) || PrivView == NULL)
    {
        Release(PrivTex);
        return FALSE;
    }

    UnbindTextures();
    State.Context->CopyResource(PrivTex, FromSlot->Resource);
    State.WorkPending = TRUE;

    DCompGpuSurface *ToSlot = (FromToken == ToToken) ? FromSlot : NULL;
    if (ToSlot == NULL)
    {
        DCompGpuSurface *Oldest = NULL;
        for (ULONG i = 0; i < ARRAYSIZE(State.DCompSurfaces); ++i)
        {
            DCompGpuSurface *Cur = &State.DCompSurfaces[i];
            if (Cur->Used && Cur->Token == ToToken)
            {
                ToSlot = Cur;
                break;
            }
            if (!Cur->Used && ToSlot == NULL)
                ToSlot = Cur;
            else if (Cur->Used && Cur != FromSlot &&
                     (Oldest == NULL || Cur->LastFrame < Oldest->LastFrame))
                Oldest = Cur;
        }
        if (ToSlot == NULL)
            ToSlot = Oldest;
    }
    if (ToSlot == NULL)
    {
        Release(PrivView);
        Release(PrivTex);
        return FALSE;
    }

    ToSlot->Reset();
    ToSlot->Resource = PrivTex;
    ToSlot->View = PrivView;
    ToSlot->Token = ToToken;
    ToSlot->Share = 0;
    ToSlot->Generation = 0;
    ToSlot->UpdateId = 0;
    ToSlot->Width = (LONG)SrcDesc.Width;
    ToSlot->Height = (LONG)SrcDesc.Height;
    ToSlot->Format = SrcDesc.Format;
    ToSlot->LastFrame = State.Frame;
    ToSlot->Foreign = TRUE;
    ToSlot->Retained = TRUE;
    ToSlot->Used = TRUE;
    return TRUE;
}

extern "C" BOOL
DwmD3dVisualDrawSurface(const DWM_VISUAL_SURFACE_DESC *SurfaceDesc,
                        const FLOAT WorldMatrix[16],
                        const DWM_VISUAL_CLIP_STACK *Clips,
                        const RECT *ScissorClip,
                        FLOAT Opacity,
                        BOOL NearestFilter,
                        BOOL Premultiplied,
                        ULONG CompositeMode)
{
    if (!State.Active || SurfaceDesc == NULL || WorldMatrix == NULL || ScissorClip == NULL)
        return FALSE;
    if (Opacity <= 0.0f)
        return TRUE;

    LONG OffX = 0, OffY = 0;
    Texture &Target = ActiveVisualTarget(&OffX, &OffY);
    RECT LocalScissor = {
        ScissorClip->left - OffX, ScissorClip->top - OffY,
        ScissorClip->right - OffX, ScissorClip->bottom - OffY
    };
    RECT TargetBounds = {0, 0, Target.Width, Target.Height};
    if (!IntersectRect(&LocalScissor, &LocalScissor, &TargetBounds))
        return TRUE;
    if (State.LayerDepth == 0 && !DrawIntersects(LocalScissor))
        return TRUE;

    DCompGpuSurface *GpuSurf = OpenDCompSurface(SurfaceDesc);
    if (GpuSurf == NULL)
        return TRUE;

    Constants Data = {};
    memcpy(Data.WorldMatrix, WorldMatrix, sizeof(Data.WorldMatrix));
    OffsetVisualWorldMatrix(Data.WorldMatrix, OffX, OffY);
    Data.CaptureRect[0] = (FLOAT)OffX;
    Data.CaptureRect[1] = (FLOAT)OffY;
    Data.SourceSize[0] = (FLOAT)SurfaceDesc->SourceWidth;
    Data.SourceSize[1] = (FLOAT)SurfaceDesc->SourceHeight;
    Data.SourceScale[0] = (FLOAT)SurfaceDesc->SourceWidth / SurfaceDesc->Width;
    Data.SourceScale[1] = (FLOAT)SurfaceDesc->SourceHeight / SurfaceDesc->Height;
    Data.SourceSize[2] = Opacity;
    Data.SourceScale[2] = SurfaceDesc->Format == DWM_DX_FORMAT_R16G16B16A16_FLOAT && !GpuSurf->Foreign ? 1.0f : 0.0f;
    Data.Flags[0] = 0.0f;
    Data.Flags[3] = NearestFilter ? 1.0f : 0.0f;
    if (Premultiplied)
        Data.Extra[3] = 1.0f;
    else if (SurfaceDesc->Flags & DWM_DCOMP_SURFACE_STRAIGHT_ALPHA)
        Data.Extra[3] = 2.0f;
    else
        Data.Extra[3] = 0.0f;
    FillVisualClipConstants(Data, Clips);

    ID3D11BlendState *BlendOverride = CompositeMode == 1 ? State.InvertBlend : NULL;
    return Draw(Target, Visual, State.LayerDepth == 0 ? ClipDraw(LocalScissor) : LocalScissor,
                Data, GpuSurf->View, NULL, TRUE, TRUE, NULL, BlendOverride);
}

extern "C" BOOL
DwmD3dVisualDrawBackdrop(const FLOAT WorldMatrix[16],
                         FLOAT Width, FLOAT Height,
                         const DWM_VISUAL_CLIP_STACK *Clips,
                         const RECT *ScissorClip,
                         FLOAT BlurRadius,
                         const FLOAT TintRGBA[4],
                         FLOAT Saturation,
                         FLOAT Opacity)
{
    if (!State.Active || WorldMatrix == NULL || ScissorClip == NULL || Width <= 0.0f || Height <= 0.0f)
        return FALSE;
    if (Opacity <= 0.0f)
        return TRUE;

    LONG OffX = 0, OffY = 0;
    Texture &Target = ActiveVisualTarget(&OffX, &OffY);
    RECT LocalScissor = {
        ScissorClip->left - OffX, ScissorClip->top - OffY,
        ScissorClip->right - OffX, ScissorClip->bottom - OffY
    };
    RECT TargetBounds = {0, 0, Target.Width, Target.Height};
    if (!IntersectRect(&LocalScissor, &LocalScissor, &TargetBounds))
        return TRUE;
    if (State.LayerDepth == 0 && !DrawIntersects(LocalScissor))
        return TRUE;

    BlurTarget *Blur = NULL;
    RECT Capture = {};
    ULONG Radius = BlurRadius > 0.0f ? min((ULONG)ceilf(BlurRadius), 64u) : 0u;
    if (State.LayerDepth == 0 && Radius > 0)
    {
        if (DwmGpuDamageBounds(&Capture, State.Width, State.Height,
                               (LONGLONG)ScissorClip->left - Radius,
                               (LONGLONG)ScissorClip->top - Radius,
                               (LONGLONG)ScissorClip->right + Radius,
                               (LONGLONG)ScissorClip->bottom + Radius))
        {
            Blur = FilterCapture(Capture, Radius);
        }
    }

    Constants Data = {};
    memcpy(Data.WorldMatrix, WorldMatrix, sizeof(Data.WorldMatrix));
    OffsetVisualWorldMatrix(Data.WorldMatrix, OffX, OffY);
    Data.CaptureRect[0] = (FLOAT)OffX;
    Data.CaptureRect[1] = (FLOAT)OffY;
    Data.SourceSize[0] = Width;
    Data.SourceSize[1] = Height;
    Data.SourceSize[2] = Opacity;
    Data.Flags[0] = 2.0f;
    Data.Flags[2] = Blur != NULL ? 1.0f : 0.0f;
    Data.Extra[1] = Saturation > 0.0f ? Saturation : 1.0f;
    if (TintRGBA != NULL)
        memcpy(Data.Brush, TintRGBA, sizeof(Data.Brush));
    if (Blur != NULL)
    {
        Data.ClientRect[0] = (FLOAT)Capture.left;
        Data.ClientRect[1] = (FLOAT)Capture.top;
        Data.ClientRect[2] = (FLOAT)(Capture.right - Capture.left);
        Data.ClientRect[3] = (FLOAT)(Capture.bottom - Capture.top);
        SetSampleExtent(Data, Blur->Result, Blur->Width, Blur->Height);
    }
    FillVisualClipConstants(Data, Clips);

    return Draw(Target, Visual, State.LayerDepth == 0 ? ClipDraw(LocalScissor) : LocalScissor,
                Data, NULL, Blur ? Blur->Result.View : NULL, TRUE, TRUE);
}

extern "C" BOOL
DwmD3dVisualBeginLayer(const RECT *Bounds)
{
    if (!State.Active || Bounds == NULL || State.LayerDepth >= ARRAYSIZE(State.Layers))
        return FALSE;
    LONG Width = Bounds->right - Bounds->left;
    LONG Height = Bounds->bottom - Bounds->top;
    if (Width <= 0 || Height <= 0)
        return FALSE;

    LayerFrame &Layer = State.Layers[State.LayerDepth];
    if (!EnsureScratch(Layer.Scratch, Width, Height, TRUE))
        return FALSE;
    Layer.Bounds = *Bounds;
    FLOAT ClearColor[4] = {0, 0, 0, 0};
    State.Context->ClearRenderTargetView(Layer.Scratch.Target, ClearColor);
    ++State.LayerDepth;
    return TRUE;
}

extern "C" BOOL
DwmD3dVisualEndLayer(const RECT *Bounds,
                     const DWM_VISUAL_CLIP_STACK *Clips,
                     const RECT *ScissorClip,
                     FLOAT Opacity,
                     FLOAT BlurRadius)
{
    if (!State.Active || State.LayerDepth == 0 || Bounds == NULL || ScissorClip == NULL)
        return FALSE;

    --State.LayerDepth;
    LayerFrame &Layer = State.Layers[State.LayerDepth];
    LONG Width = Bounds->right - Bounds->left;
    LONG Height = Bounds->bottom - Bounds->top;
    if (Width <= 0 || Height <= 0 || Opacity <= 0.0f)
        return TRUE;

    ID3D11ShaderResourceView *SourceView = Layer.Scratch.View;
    FLOAT SourceScaleX = (FLOAT)Width / Layer.Scratch.Width;
    FLOAT SourceScaleY = (FLOAT)Height / Layer.Scratch.Height;

    ULONG Radius = BlurRadius > 0.0f ? min((ULONG)ceilf(BlurRadius), 64u) : 0u;
    if (Radius > 0)
    {
        BlurTarget *ScratchBlur = &State.Blurs[ARRAYSIZE(State.Blurs) - 1];
        if (EnsureScratch(ScratchBlur->Horizontal, Width, Height, TRUE) &&
            EnsureScratch(ScratchBlur->Result, Width, Height, TRUE))
        {
            Constants BlurData = {};
            RECT BlurClip = {0, 0, Width, Height};
            RECT LayerRect = {0, 0, Width, Height};
            SetRectangle(BlurData, 0, 0, Width, Height);
            BuildWeights(Radius, BlurData);
            SetSampleRegion(BlurData, Layer.Scratch, LayerRect);
            BlurData.Filter[0] = BlurData.SampleExtent[0] / Width;
            if (Draw(ScratchBlur->Horizontal, Filter, BlurClip, BlurData, Layer.Scratch.View))
            {
                SetSampleExtent(BlurData, ScratchBlur->Horizontal, Width, Height);
                BlurData.Filter[0] = 0;
                BlurData.Filter[1] = BlurData.SampleExtent[1] / Height;
                if (Draw(ScratchBlur->Result, Filter, BlurClip, BlurData, ScratchBlur->Horizontal.View))
                {
                    SourceView = ScratchBlur->Result.View;
                    SourceScaleX = (FLOAT)Width / ScratchBlur->Result.Width;
                    SourceScaleY = (FLOAT)Height / ScratchBlur->Result.Height;
                }
            }
        }
    }

    LONG OffX = 0, OffY = 0;
    Texture &Target = ActiveVisualTarget(&OffX, &OffY);
    RECT LocalScissor = {
        ScissorClip->left - OffX, ScissorClip->top - OffY,
        ScissorClip->right - OffX, ScissorClip->bottom - OffY
    };
    RECT TargetBounds = {0, 0, Target.Width, Target.Height};
    if (!IntersectRect(&LocalScissor, &LocalScissor, &TargetBounds))
        return TRUE;

    Constants Data = {};
    Data.WorldMatrix[0] = 1.0f;
    Data.WorldMatrix[5] = 1.0f;
    Data.WorldMatrix[10] = 1.0f;
    Data.WorldMatrix[15] = 1.0f;
    Data.WorldMatrix[12] = (FLOAT)(Bounds->left - OffX);
    Data.WorldMatrix[13] = (FLOAT)(Bounds->top - OffY);
    Data.CaptureRect[0] = (FLOAT)OffX;
    Data.CaptureRect[1] = (FLOAT)OffY;
    Data.SourceSize[0] = (FLOAT)Width;
    Data.SourceSize[1] = (FLOAT)Height;
    Data.SourceSize[2] = Opacity;
    Data.SourceScale[0] = SourceScaleX;
    Data.SourceScale[1] = SourceScaleY;
    Data.Extra[3] = 1.0f;
    FillVisualClipConstants(Data, Clips);

    return Draw(Target, Visual, State.LayerDepth == 0 ? ClipDraw(LocalScissor) : LocalScissor,
                Data, SourceView, NULL, TRUE, TRUE);
}

BOOL
DwmD3dVisualTree(const DWM_WIN *Window, BOOL Topmost, LONG OriginX, LONG OriginY)
{
    if (!State.Active || Window == NULL || Window->WindowHandle == 0)
        return TRUE;
    if (Window->LayerFlags & (Topmost ? DWM_WINDOW_HAS_CHILD_LAYERS : DWM_WINDOW_LAST_CHILD_LAYER))
        return TRUE;
    if (!DwmVisualTreeHasTarget(Window->WindowHandle, Topmost))
        return TRUE;

    DWM_GPU_WINDOW_GEOMETRY Geometry;
    if (!DwmGpuWindowGeometry(Window, OriginX, OriginY, &Geometry))
        return TRUE;
    FLOAT WindowAlpha = (Window->LayerFlags & DWM_LWA_ALPHA) ? min(Window->Alpha, 255u) / 255.0f : 1.0f;
    if (WindowAlpha <= 0.0f)
        return TRUE;

    LONG ClientX = (LONG)Geometry.Left + Window->ClientX;
    LONG ClientY = (LONG)Geometry.Top + Window->ClientY;
    LONG ClientW = Window->ClientWidth > 0 ? Window->ClientWidth : Geometry.Width;
    LONG ClientH = Window->ClientHeight > 0 ? Window->ClientHeight : Geometry.Height;
    RECT Clip;
    if (!DwmGpuDamageBounds(&Clip, State.Width, State.Height,
                            ClientX, ClientY,
                            (LONGLONG)ClientX + ClientW,
                            (LONGLONG)ClientY + ClientH))
    {
        return TRUE;
    }

    BOOL PrevOccluder = State.OccluderActive;
    State.OccluderActive = FALSE;
    State.VisualHostBounds[0] = (FLOAT)Geometry.Left;
    State.VisualHostBounds[1] = (FLOAT)Geometry.Top;
    State.VisualHostBounds[2] = (FLOAT)Geometry.Width;
    State.VisualHostBounds[3] = (FLOAT)Geometry.Height;
    State.VisualHostCornerRadius = (FLOAT)min(Window->CornerRadius,
                                              (ULONG)min(Geometry.Width / 2, Geometry.Height / 2));
    BOOL Ok = TRUE;
    RECT Shown;
    if (Topmost || !(Window->LayerFlags & DWM_WINDOW_DX_CLIPPED))
        Ok = DwmVisualTreeRenderWindow(Window->WindowHandle, Topmost, ClientX, ClientY, &Clip, WindowAlpha);
    else
        for (ULONG Index = 0; Ok && DwmFrameShownRect(Window, Index, OriginX, OriginY, &Shown); ++Index)
            if (IntersectRect(&Shown, &Shown, &Clip))
                Ok = DwmVisualTreeRenderWindow(Window->WindowHandle, FALSE, ClientX, ClientY, &Shown, WindowAlpha);
    State.VisualHostCornerRadius = 0.0f;
    State.OccluderActive = PrevOccluder;
    return Ok;
}

BOOL
DwmGpuInternalIsActive(void)
{
    return State.Active;
}

BOOL
DwmGpuInternalCapturingSnapshot(void)
{
    return State.CapturingSnapshot;
}

BOOL
DwmGpuInternalReadScene(RECT *Scene)
{
    *Scene = State.ReadScene;
    return !IsRectEmpty(Scene);
}

BOOL
DwmGpuInternalShownBackdrop(ULONG SurfaceId, DwmGpuBlurResult *Out)
{
    const BlurTarget *Shown = NULL;

    for (ULONG Index = 0; Index < ARRAYSIZE(State.Blurs); ++Index)
    {
        const BlurTarget *Target = &State.Blurs[Index];

        if (Target->Valid && Target->Owner.SurfaceId == SurfaceId && Target->Result.View != NULL &&
            (Shown == NULL || Target->LastUse > Shown->LastUse))
            Shown = Target;
    }
    if (Shown == NULL)
        return FALSE;
    Out->Texture = &Shown->Result;
    Out->Bounds = Shown->Bounds;
    Out->Width = Shown->Width;
    Out->Height = Shown->Height;
    return TRUE;
}

LONG
DwmGpuInternalCanvasWidth(void)
{
    return State.Width;
}

LONG
DwmGpuInternalCanvasHeight(void)
{
    return State.Height;
}

DwmGpuTexture *
DwmGpuInternalCanvas(void)
{
    return &State.Canvas;
}

const DwmGpuTexture *
DwmGpuInternalWallpaper(void)
{
    return State.Backdrop.View != NULL ? &State.Backdrop : NULL;
}

BOOL
DwmGpuInternalCreateTexture(DwmGpuTexture &Image, LONG Width, LONG Height,
                            BOOL RenderTarget, const BYTE *Pixels, ULONG Pitch,
                            DXGI_FORMAT Format)
{
    return CreateTexture(Image, Width, Height, RenderTarget, Pixels, Pitch, Format);
}

BOOL
DwmGpuInternalEnsureTexture(DwmGpuTexture &Image, LONG Width, LONG Height,
                            BOOL RenderTarget, DXGI_FORMAT Format)
{
    return EnsureTexture(Image, Width, Height, RenderTarget, Format);
}

void
DwmGpuInternalBuildWeights(ULONG Radius, DwmGpuConstants &Data)
{
    BuildWeights(Radius, Data);
}

void
DwmGpuInternalSetSampleRegion(DwmGpuConstants &Data, const DwmGpuTexture &Image,
                              const RECT &Region)
{
    SetSampleRegion(Data, Image, Region);
}

void
DwmGpuInternalSetSampleExtent(DwmGpuConstants &Data, const DwmGpuTexture &Image,
                              LONG Width, LONG Height)
{
    SetSampleExtent(Data, Image, Width, Height);
}

RECT
DwmGpuInternalClipDraw(const RECT &Bounds)
{
    return ClipDraw(Bounds);
}

BOOL
DwmGpuInternalDrawIntersects(const RECT &Bounds)
{
    return DrawIntersects(Bounds);
}

BOOL
DwmGpuInternalDraw(DwmGpuTexture &Target, DwmGpuShader Program, const RECT &Clip,
                   DwmGpuConstants &Data,
                   ID3D11ShaderResourceView *Source,
                   ID3D11ShaderResourceView *Backdrop,
                   BOOL Blend, BOOL Premultiplied,
                   ID3D11ShaderResourceView *Aux,
                   ID3D11BlendState *BlendOverride)
{
    return Draw(Target, Program, Clip, Data, Source, Backdrop,
                Blend, Premultiplied, Aux, BlendOverride);
}

BOOL
DwmGpuInternalFilterCapture(const RECT &Bounds, ULONG Radius, const RECT *Shown, ULONG ShownCount,
                            DwmGpuBlurResult *Out)
{
    if (State.Canvas.View == NULL)
        return FALSE;
    BlurTarget *Blur = FilterCapture(Bounds, Radius, Shown, ShownCount);
    if (Blur == NULL)
        return FALSE;
    Out->Texture = &Blur->Result;
    Out->Bounds = Blur->Bounds;
    Out->Width = Blur->Width;
    Out->Height = Blur->Height;
    return TRUE;
}

BOOL
DwmD3dBlurRect(const RECT *Rect, ULONG Radius)
{
    if (!State.Active || Rect == NULL || Radius > 64)
        return FALSE;
    if (State.Canvas.View == NULL)
        return TRUE;
    RECT Capture;
    if (!DwmGpuDamageBounds(&Capture, State.Width, State.Height, Rect->left, Rect->top, Rect->right, Rect->bottom) ||
        !DrawIntersects(Capture))
        return TRUE;
    BlurTarget *Blur = FilterCapture(Capture, Radius);
    if (Blur == NULL)
        return FALSE;
    Constants Data = {};
    SetRectangle(Data, Capture.left, Capture.top, Capture.right, Capture.bottom);
    Data.SourceSize[2] = 1;
    SetSampleExtent(Data, Blur->Result, Blur->Width, Blur->Height);
    return Draw(State.Canvas, BlurCopy, ClipDraw(Capture), Data, Blur->Result.View);
}

BOOL
DwmD3dCaptureBackdrop(const DWM_WIN *Window, const RECTL *Rectangles,
                      LONG OriginX, LONG OriginY, ULONG Radius)
{
    return DwmBackdropCaptureWindow(Window, Rectangles, OriginX, OriginY, Radius);
}

BOOL
DwmD3dBlurWindow(const DWM_WIN *Window, const RECTL *Rectangles,
                 LONG OriginX, LONG OriginY, ULONG Radius)
{
    return DwmBackdropRenderWindow(Window, Rectangles, OriginX, OriginY, Radius);
}

BOOL
DwmD3dWindowExtendedButtons(const DWM_WIN *Window, LONG OriginX, LONG OriginY)
{
    return DwmChromeRenderExtendedButtons(Window, OriginX, OriginY);
}

BOOL
DwmD3dWindowChrome(const DWM_WIN *Window, LONG OriginX, LONG OriginY)
{
    return DwmChromeRenderWindow(Window, OriginX, OriginY);
}

static FLOAT
NormalCdf(FLOAT X)
{
    FLOAT Z = fabsf(X), T = 1 / (1 + 0.2316419f * Z);
    FLOAT P = 0.39894228f * expf(-0.5f * Z * Z) * T *
              (0.319381530f + T * (-0.356563782f + T * (1.781477937f + T * (-1.821255978f + T * 1.330274429f))));

    return X < 0 ? P : 1 - P;
}

static FLOAT
ShadowCoverage(FLOAT Position, FLOAT Extent, FLOAT Sigma)
{
    return min(max(NormalCdf((Position + 0.5f) / Sigma) - NormalCdf((Position - Extent + 0.5f) / Sigma), 0.0f), 1.0f);
}

/* A shadow is the product of a profile across and one down: the first row holds both layers' columns, the second
 * their rows. */
static ID3D11ShaderResourceView *
ShadowTable(const RECT *Range, LONG Width, LONG Height, const FLOAT Sigma[2], const LONG Offset[2],
            const ULONG Opacity[2], ULONG WindowAlpha)
{
    LONG Columns = Range->right - Range->left, Rows = Range->bottom - Range->top, Length = max(Columns, Rows);
    DWM_SHADOW_KEY Key = {Range->left, Range->top, Columns, Rows, Width, Height, {Sigma[0], Sigma[1]},
                          {Offset[0], Offset[1]}, {Opacity[0], Opacity[1]}, WindowAlpha, 0};
    BOOL Current;
    const ULONG Slot = DwmChooseShadowTable(State.ShadowUses, ARRAYSIZE(State.ShadowUses), &Key, State.Frame, &Current);
    DWM_SHADOW_USE &Use = State.ShadowUses[Slot];
    Texture &Table = State.ShadowImages[Slot];
    FLOAT(*Data)[2];

    Use.LastFrame = State.Frame;
    if (Current)
    {
        assert(Table.View != NULL && Table.Width >= Length);
        return Table.View;
    }
    Use.Valid = FALSE;
    if ((Table.Resource == NULL || Table.Width < Length) &&
        !CreateTexture(Table, ((Length + 255) & ~255) + ShadowTablePadding, 2, FALSE, NULL, 0, DXGI_FORMAT_R32G32_FLOAT))
        return NULL;
    Data = (FLOAT(*)[2])HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Table.Width * 2 * sizeof(*Data));
    if (Data == NULL)
        return NULL;
    for (ULONG Layer = 0; Layer < 2; ++Layer)
    {
        for (LONG Index = 0; Index < Columns; ++Index)
            Data[Index][Layer] = floorf(ShadowCoverage((FLOAT)(Range->left + Index), (FLOAT)Width, Sigma[Layer]) *
                                        256 + 0.5f);
        for (LONG Index = 0; Index < Rows; ++Index)
            Data[Table.Width + Index][Layer] =
                floorf(ShadowCoverage((FLOAT)(Range->top + Index - Offset[Layer]), (FLOAT)Height, Sigma[Layer]) *
                       (FLOAT)Opacity[Layer] * (FLOAT)WindowAlpha / 1000);
    }
    DPT_SCOPE Trace = DptBegin(&g_DwmPresentTrace, DPT_CPU_UPLOAD);
    State.Context->UpdateSubresource(Table.Resource, 0, NULL, Data, (UINT)(Table.Width * sizeof(*Data)), 0);
    DptEnd(&g_DwmPresentTrace, Trace, TRUE, (ULONGLONG)Table.Width * 2 * sizeof(*Data));
    HeapFree(GetProcessHeap(), 0, Data);
    Use.Key = Key;
    Use.Valid = TRUE;
    return Table.View;
}

BOOL
DwmD3dShadow(const RECT *Bounds, const RECT *Extent, LONGLONG X, LONGLONG Y, LONG Width, LONG Height,
              FLOAT WideSigma, FLOAT TightSigma, LONG WideOffset, LONG TightOffset, LONG Radius, ULONG WideOpacity,
              ULONG TightOpacity, ULONG WindowAlpha)
{
    if (!State.Active || Bounds == NULL || Extent == NULL || Width <= 0 || Height <= 0 || WideSigma <= 0.0f || TightSigma <= 0.0f)
        return FALSE;
    if (WindowAlpha == 0 || !DrawIntersects(*Bounds))
        return TRUE;
    Constants Data = {};
    SetRectangle(Data, Bounds->left, Bounds->top, Bounds->right, Bounds->bottom);
    Data.SourceSize[0] = (FLOAT)Width;
    Data.SourceSize[1] = (FLOAT)Height;
    Data.CaptureRect[0] = (FLOAT)X;
    Data.CaptureRect[1] = (FLOAT)Y;
    RECT Range;
    DwmShadowTableRange(Bounds, Extent, X, Y, &Range);
    assert(X + Range.left <= Bounds->left && Y + Range.top <= Bounds->top);
    assert(X + Range.right >= Bounds->right && Y + Range.bottom >= Bounds->bottom);
    Data.ClientRect[0] = (FLOAT)(X + Range.left);
    Data.ClientRect[1] = (FLOAT)(Y + Range.top);
    LONG L = (LONG)max(Bounds->left, min(Bounds->right, X));
    LONG T = (LONG)max(Bounds->top, min(Bounds->bottom, Y));
    LONG R = (LONG)max(Bounds->left, min(Bounds->right, X + Width));
    LONG B = (LONG)max(Bounds->top, min(Bounds->bottom, Y + Height));
    RECT Parts[] = {{Bounds->left, Bounds->top, Bounds->right, T},
        {Bounds->left, B, Bounds->right, Bounds->bottom}, {Bounds->left, T, L, B}, {R, T, Bounds->right, B}};
    RECT Corners[4];
    ULONG CornerCount = 0;
    for (ULONG Index = 0; Radius > 0 && Index < 4; ++Index)
    {
        LONGLONG Left = (Index & 1) ? X + Width - Radius : X;
        LONGLONG Top = (Index & 2) ? Y + Height - Radius : Y;
        RECT Corner = {(LONG)max((LONGLONG)Bounds->left, Left), (LONG)max((LONGLONG)Bounds->top, Top),
            (LONG)min((LONGLONG)Bounds->right, Left + Radius), (LONG)min((LONGLONG)Bounds->bottom, Top + Radius)};
        if (Corner.left < Corner.right && Corner.top < Corner.bottom)
            Corners[CornerCount++] = Corner;
    }
    BOOL Visible = FALSE;
    for (ULONG Index = 0; !Visible && Index < ARRAYSIZE(Parts); ++Index)
        Visible = Parts[Index].left < Parts[Index].right && Parts[Index].top < Parts[Index].bottom &&
                  DrawVisible(Parts[Index]);
    for (ULONG Index = 0; !Visible && Index < CornerCount; ++Index)
        Visible = DrawVisible(Corners[Index]);
    if (!Visible)
        return TRUE;
    const FLOAT Sigma[2] = {WideSigma, TightSigma};
    const LONG Offset[2] = {WideOffset, TightOffset};
    const ULONG Opacity[2] = {WideOpacity, TightOpacity};
    ID3D11ShaderResourceView *Table = ShadowTable(&Range, Width, Height, Sigma, Offset, Opacity, WindowAlpha);
    if (Table == NULL)
        return FALSE;
    for (ULONG Index = 0; Index < ARRAYSIZE(Parts); ++Index)
        if (!Draw(State.Canvas, Shadow, ClipDraw(Parts[Index]), Data, Table, NULL, TRUE))
            return FALSE;
    Data.Extra[0] = (FLOAT)Radius;
    for (ULONG Index = 0; Index < CornerCount; ++Index)
        if (!Draw(State.Canvas, Shadow, ClipDraw(Corners[Index]), Data, Table, NULL, TRUE))
            return FALSE;
    return TRUE;
}

struct OutlineDraw
{
    COLORREF Color;
    BOOL Success;
};

static VOID
DrawOutlineSpan(LONG Left, LONG Top, LONG Right, LONG Bottom, ULONG Cover, PVOID Context)
{
    OutlineDraw *Outline = (OutlineDraw *)Context;
    Constants Data = {};
    RECT Span = {Left, Top, Right, Bottom};

    SetRectangle(Data, Left, Top, Right, Bottom);
    SetColor(Data.Brush, Outline->Color, Cover / 255.0f);
    if (!Draw(State.Canvas, Solid, ClipDraw(Span), Data, NULL, NULL, TRUE))
        Outline->Success = FALSE;
}

BOOL
DwmD3dOutline(const DWM_WIN *Window, LONG OriginX, LONG OriginY, ULONG Rgb)
{
    OutlineDraw Outline = {RGB((Rgb >> 16) & 0xFF, (Rgb >> 8) & 0xFF, Rgb & 0xFF), TRUE};

    if (!State.Active || Window == NULL)
        return FALSE;
    DwmFrameOutlineSpans(Window, OriginX, OriginY, DrawOutlineSpan, &Outline);
    return Outline.Success;
}

void
DwmD3dBlurStats(ULONGLONG *Filtered, ULONGLONG *Reused)
{
    *Filtered = State.Filtered;
    *Reused = State.Reused;
    State.Filtered = State.Reused = 0;
}

BOOL
DwmD3dClientCopiesRetired(void)
{
    if (!State.Active || State.ClientCopiesUnfenced)
        return FALSE;
    if (!State.ClientCopiesFenced)
        return TRUE;
    /* The copies were submitted at Begin and are usually done by now. Do not
     * delay the present for a slow one; it is acknowledged after the present. */
    LARGE_INTEGER Frequency, Start, Now;
    QueryPerformanceFrequency(&Frequency);
    QueryPerformanceCounter(&Start);
    for (;;)
    {
        BOOL Complete = FALSE;
        HRESULT Status = State.Context->GetData(State.ClientCopies, &Complete, sizeof(Complete),
                                                D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (FAILED(Status))
            return FALSE;
        DWM_GPU_EVENT_POLL Poll = DwmGpuEventPoll(Status, Complete);
        if (Poll == DWM_GPU_EVENT_COMPLETE)
        {
            State.ClientCopiesFenced = FALSE;
            return TRUE;
        }
        if (Poll == DWM_GPU_EVENT_REISSUE)
        {
            State.Context->End(State.ClientCopies);
            State.Context->Flush();
        }
        QueryPerformanceCounter(&Now);
        if ((Now.QuadPart - Start.QuadPart) * 250 >= Frequency.QuadPart)
            return FALSE;
        SwitchToThread();
    }
}

BOOL
DwmD3dHasPointerImage(void)
{
    return State.Active && State.PointerImage.Resource != NULL;
}

/* An animated cursor replaces its image many times a second: reuse the texture. */
static BOOL
FillPointerTexture(Texture &Image, LONG Width, LONG Height, const ULONG *Pixels)
{
    if (Image.Resource == NULL || Image.Width != Width || Image.Height != Height)
        return CreateTexture(Image, Width, Height, FALSE, (const BYTE *)Pixels, Width * sizeof(ULONG));
    State.Context->UpdateSubresource(Image.Resource, 0, NULL, Pixels, Width * sizeof(ULONG), 0);
    return TRUE;
}

BOOL
DwmD3dSetPointerImage(LONG Width, LONG Height, const ULONG *Image, const ULONG *Invert)
{
    if (!State.Active)
        return FALSE;
    if (Invert == NULL)
        State.PointerInvert.Reset();
    return FillPointerTexture(State.PointerImage, Width, Height, Image) &&
           (Invert == NULL || FillPointerTexture(State.PointerInvert, Width, Height, Invert));
}

/* FIXME: the copy has no overlay plane, and it assumes the canvas origin is the device's. */
BOOL
DwmD3dMirrorCanvas(HDC Screen, ULONG ReadRequest, ULONG CaptureStamp)
{
    if (!State.Active || State.Canvas.Resource == NULL)
        return FALSE;
    /* The canvas holds this scene whole: the presented one draws only what differs. */
    if (CaptureStamp != 0)
        State.FrameValid = State.Scene.Valid = TRUE;
    if (State.Mirror == NULL)
    {
        D3D11_TEXTURE2D_DESC Desc;
        State.Canvas.Resource->GetDesc(&Desc);
        Desc.Usage = D3D11_USAGE_STAGING;
        Desc.BindFlags = 0;
        Desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        Desc.MiscFlags = 0;
        if (!Result(State.Device->CreateTexture2D(&Desc, NULL, &State.Mirror), "CreateTexture2D(mirror)"))
            return FALSE;
    }
    UnbindTextures();
    State.Context->CopyResource(State.Mirror, State.Canvas.Resource);
    D3D11_MAPPED_SUBRESOURCE Mapped;
    if (!Result(State.Context->Map(State.Mirror, 0, D3D11_MAP_READ, 0, &Mapped), "Map(mirror)"))
        return FALSE;
    ULONG RowBytes = (ULONG)State.Width * sizeof(ULONG), Bytes = RowBytes * (ULONG)State.Height + sizeof(DWM_MIRROR_FRAME);
    DWM_MIRROR_FRAME *Frame = (DWM_MIRROR_FRAME *)HeapAlloc(GetProcessHeap(), 0, Bytes);
    BOOL Done = FALSE;
    if (Frame != NULL)
    {
        Frame->Width = (ULONG)State.Width;
        Frame->Height = (ULONG)State.Height;
        Frame->Pitch = RowBytes;
        Frame->ReadRequest = ReadRequest;
        Frame->CaptureStamp = CaptureStamp;
        for (LONG Row = 0; Row < State.Height; ++Row)
            memcpy((BYTE *)(Frame + 1) + (ULONG)Row * RowBytes, (const BYTE *)Mapped.pData + (SIZE_T)Row * Mapped.RowPitch, RowBytes);
        Done = ExtEscape(Screen, DWM_ESCAPE_MIRROR_FRAME, (int)Bytes, (LPCSTR)Frame, 0, NULL) > 0;
        HeapFree(GetProcessHeap(), 0, Frame);
    }
    State.Context->Unmap(State.Mirror, 0);
    return Done;
}

/* TODO: a client on an overlay plane hides the pointer drawn here. */
BOOL
DwmD3dDrawPointer(const RECT *Rect)
{
    if (!State.Active || State.PointerImage.View == NULL)
        return FALSE;
    Constants Data = {};
    RECT Clip = ClipDraw(*Rect);
    SetRectangle(Data, Rect->left, Rect->top, Rect->right, Rect->bottom);
    /* The pointer lies above every window, so also above the occluder. */
    State.OccluderActive = FALSE;
    return Draw(State.Canvas, PointerSprite, Clip, Data, State.PointerImage.View, NULL, FALSE, TRUE) &&
           (State.PointerInvert.View == NULL ||
            Draw(State.Canvas, PointerSprite, Clip, Data, State.PointerInvert.View, NULL, FALSE, FALSE, NULL,
                 State.InvertBlend));
}

/* A canvas part in an output's coordinates, grown to whole 64-pixel blocks. */
static BOOL OutputBlock(const RECT &Output, RECT Part, RECT *Block)
{
    if (!IntersectRect(&Part, &Part, &Output))
        return FALSE;
    OffsetRect(&Part, -Output.left, -Output.top);
    SetRect(Block, Part.left & ~63, Part.top & ~63, min((Part.right + 63) & ~63, Output.right - Output.left),
            min((Part.bottom + 63) & ~63, Output.bottom - Output.top));
    return TRUE;
}

static void CopyBlock(ID3D11Texture2D *Target, const RECT &Output, const RECT &Block,
                      ID3D11Texture2D *Source = State.Canvas.Resource)
{
    D3D11_BOX Box = {(UINT)(Block.left + Output.left), (UINT)(Block.top + Output.top), 0,
                     (UINT)(Block.right + Output.left), (UINT)(Block.bottom + Output.top), 1};
    State.Context->CopySubresourceRegion(Target, 0, Block.left, Block.top, 0, Source, 0, &Box);
}

/* The back buffer holds the oldest frame of the chain: it needs the repair of
 * this frame and of every frame since, and each buffer is filled whole once.
 * The canvas holds the complete frame, so copying whole 64-pixel blocks is
 * exact and lets tiled GPUs store whole tiles without shading or loading the
 * destination. */
static void OutputBlocks(const RECT &Output, ULONG PresentedBuffers, DWM_REPAIR_SET &Copy,
                         const DWM_OUTPUT_HISTORY &History)
{
    RECT Block;
    Copy.Count = 0;
    if (PresentedBuffers < DWM_OUTPUT_BUFFERS)
    {
        SetRect(&Block, 0, 0, Output.right - Output.left, Output.bottom - Output.top);
        DwmRepairAdd(&Copy, Block);
    }
    for (ULONG Frame = 0; Frame < DWM_OUTPUT_BUFFERS; ++Frame)
    {
        const DWM_REPAIR_SET &Repair = Frame == 0 ? State.Repair : History.Repairs[Frame - 1];
        for (ULONG Index = 0; Index < Repair.Count; ++Index)
        {
            if (OutputBlock(Output, Repair.Parts[Index], &Block))
                DwmRepairAdd(&Copy, Block);
        }
    }
}

static void CopyOutput(ID3D11Texture2D *Target, const RECT &Output, ULONG PresentedBuffers,
                       const DWM_OUTPUT_HISTORY &History = State.History)
{
    DWM_REPAIR_SET Copy;
    OutputBlocks(Output, PresentedBuffers, Copy, History);
    for (ULONG Index = 0; Index < Copy.Count; ++Index)
        CopyBlock(Target, Output, Copy.Parts[Index]);
}

static BOOL CopyBlocksThroughStaging(ID3D11Texture2D *Staging, ID3D11DeviceContext *Context, ID3D11Texture2D *Target,
                                     const RECT &Output, const DWM_REPAIR_SET &Copy, ID3D11Texture2D *Source)
{
    if (Copy.Count == 0)
        return TRUE;
    for (ULONG Index = 0; Index < Copy.Count; ++Index)
        CopyBlock(Staging, Output, Copy.Parts[Index], Source);
    D3D11_MAPPED_SUBRESOURCE Mapped;
    if (!Result(State.Context->Map(Staging, 0, D3D11_MAP_READ, 0, &Mapped), "Map(output copy)"))
        return FALSE;
    for (ULONG Index = 0; Index < Copy.Count; ++Index)
    {
        const RECT &Block = Copy.Parts[Index];
        D3D11_BOX Box = {(UINT)Block.left, (UINT)Block.top, 0, (UINT)Block.right, (UINT)Block.bottom, 1};
        Context->UpdateSubresource(Target, 0, &Box,
                                   (const BYTE *)Mapped.pData + (SIZE_T)Block.top * Mapped.RowPitch + (SIZE_T)Block.left * 4,
                                   Mapped.RowPitch, 0);
    }
    State.Context->Unmap(Staging, 0);
    return TRUE;
}

static BOOL CopyThroughStaging(ID3D11Texture2D *Staging, ID3D11DeviceContext *Context, ID3D11Texture2D *Target,
                               const RECT &Output, ULONG PresentedBuffers,
                               const DWM_OUTPUT_HISTORY &History = State.History)
{
    DWM_REPAIR_SET Copy;
    OutputBlocks(Output, PresentedBuffers, Copy, History);
    return CopyBlocksThroughStaging(Staging, Context, Target, Output, Copy, State.Canvas.Resource);
}

/* What an output that shows its part of the canvas turned or scaled draws that part with */
struct OutputPicture
{
    RECT Rect;
    SIZEL Desktop, Scanout;
    RECTL Picture;
    ULONG Turn;
    Texture *Part, *Shown;
};

static OutputPicture PictureOf(ExtraOutput &Output)
{
    OutputPicture Drawn = {Output.Rect, {Output.Rect.right - Output.Rect.left, Output.Rect.bottom - Output.Rect.top},
                           {Output.Width, Output.Height}, Output.Picture, Output.Turn, &Output.Part, &Output.Scaled};
    return Drawn;
}

static OutputPicture PictureOfMainOutput()
{
    const SIZEL Scanout = OutputScanout();
    OutputPicture Drawn = {State.OutputRect,
                           {State.OutputRect.right - State.OutputRect.left, State.OutputRect.bottom - State.OutputRect.top},
                           Scanout, {0, 0, Scanout.cx, Scanout.cy}, State.OutputTurn, &State.OutputPart, &State.OutputTurned};
    return Drawn;
}

static BOOL DrawPicture(const OutputPicture &Output, ULONG PresentedBuffers, const DWM_OUTPUT_HISTORY &History,
                        DWM_REPAIR_SET &Copy)
{
    DWM_REPAIR_SET Changed;
    OutputBlocks(Output.Rect, PresentedBuffers, Changed, History);
    Copy.Count = 0;
    if (PresentedBuffers < DWM_OUTPUT_BUFFERS)
    {
        RECT Whole;
        SetRect(&Whole, 0, 0, Output.Scanout.cx, Output.Scanout.cy);
        DwmRepairAdd(&Copy, Whole);
    }
    for (ULONG Index = 0; Index < Changed.Count; ++Index)
        CopyBlock(Output.Part->Resource, Output.Rect, Changed.Parts[Index]);
    for (ULONG Index = 0; Index < Changed.Count; ++Index)
    {
        RECT Part;
        DwmGpuPicturePart(&Output.Desktop, Output.Turn, &Output.Picture, &Changed.Parts[Index], &Part);
        Constants Data = {};
        SetRectangle(Data, Output.Picture.left, Output.Picture.top, Output.Picture.right, Output.Picture.bottom);
        Data.SourceSize[2] = 1;
        Data.Presentation[0] = (FLOAT)Output.Turn;
        SetSampleExtent(Data, *Output.Part, Output.Part->Width, Output.Part->Height);
        if (!Draw(*Output.Shown, BlurCopy, Part, Data, Output.Part->View))
            return FALSE;
        DwmRepairAdd(&Copy, Part);
    }
    UnbindTextures();
    return TRUE;
}

/* The context of another adapter presents such an output from a copy in Staging */
static BOOL CopyPicture(const OutputPicture &Output, ULONG PresentedBuffers, const DWM_OUTPUT_HISTORY &History,
                        ID3D11DeviceContext *Context, ID3D11Texture2D *Staging, ID3D11Texture2D *Target)
{
    DWM_REPAIR_SET Copy;
    RECT Whole;
    if (!DrawPicture(Output, PresentedBuffers, History, Copy))
        return FALSE;
    SetRect(&Whole, 0, 0, Output.Scanout.cx, Output.Scanout.cy);
    if (Staging != NULL)
        return CopyBlocksThroughStaging(Staging, Context, Target, Whole, Copy, Output.Shown->Resource);
    for (ULONG Index = 0; Index < Copy.Count; ++Index)
        CopyBlock(Target, Whole, Copy.Parts[Index], Output.Shown->Resource);
    return TRUE;
}

static BOOL CopyMainOutput()
{
    if (State.OutputTurn != 0)
        return CopyPicture(PictureOfMainOutput(), State.PresentedBuffers, State.History, State.ScanoutContext,
                           State.ScanoutStaging, State.BackBuffer);
    if (State.ScanoutDevice != NULL)
        return CopyThroughStaging(State.ScanoutStaging, State.ScanoutContext, State.BackBuffer, State.OutputRect,
                                  State.PresentedBuffers);
    CopyOutput(State.BackBuffer, State.OutputRect, State.PresentedBuffers);
    return TRUE;
}

static BOOL CopyExtraOutput(ExtraOutput &Output)
{
    if (ShowsPicture(Output))
        return CopyPicture(PictureOf(Output), Output.PresentedBuffers, Output.History, Output.Context, Output.Staging,
                           Output.BackBuffer);
    if (Output.Device != NULL)
        return CopyThroughStaging(Output.Staging, Output.Context, Output.BackBuffer, Output.Rect, Output.PresentedBuffers,
                                  Output.History);
    CopyOutput(Output.BackBuffer, Output.Rect, Output.PresentedBuffers, Output.History);
    return TRUE;
}

/* This frame's repair in an output's coordinates. */
static void OutputDamage(const RECT &Output, DWM_REPAIR_SET &Damage)
{
    Damage.Count = 0;
    for (ULONG Index = 0; Index < State.Repair.Count; ++Index)
    {
        RECT Part;
        if (!IntersectRect(&Part, &State.Repair.Parts[Index], &Output))
            continue;
        OffsetRect(&Part, -Output.left, -Output.top);
        DwmRepairAdd(&Damage, Part);
    }
}

static void PictureDamage(const OutputPicture &Output, DWM_REPAIR_SET &Damage)
{
    for (ULONG Index = 0; Index < Damage.Count; ++Index)
    {
        const RECT Part = Damage.Parts[Index];
        DwmGpuPicturePart(&Output.Desktop, Output.Turn, &Output.Picture, &Part, &Damage.Parts[Index]);
    }
}

/* The monitor a window is shown on without the canvas; whatever comes back to it is copied whole. */
static RECT DirectOutput;

void
DwmD3dDirectOutput(const RECT *Output)
{
    if (Output)
        DirectOutput = *Output;
    else
        SetRectEmpty(&DirectOutput);
}

/* What the next frame shows at another place than the frame before, in canvas coordinates */
static RECT MovedRect;
static POINT MovedOffset;

void
DwmD3dMoved(const RECT *Moved, POINT Offset)
{
    if (Moved)
        MovedRect = *Moved;
    else
        SetRectEmpty(&MovedRect);
    MovedOffset = Offset;
}

/* The part of the move inside one output, for a monitor that is not next to its picture memory, as a remote one */
static void OutputMove(const RECT &Output, ULONG PresentedBuffers, DXGI_PRESENT_PARAMETERS &Present, RECT &Scroll)
{
    RECT Source = Output;

    OffsetRect(&Source, MovedOffset.x, MovedOffset.y);
    if (PresentedBuffers == 0 || Present.DirtyRectsCount == 0 || !IntersectRect(&Scroll, &MovedRect, &Output) ||
        !IntersectRect(&Scroll, &Scroll, &Source))
        return;
    OffsetRect(&Scroll, -Output.left, -Output.top);
    Present.pScrollRect = &Scroll;
    Present.pScrollOffset = &MovedOffset;
}

/* An output that does not take the hint shows the frame without it */
static HRESULT PresentMoved(IDXGISwapChain1 *SwapChain, DXGI_PRESENT_PARAMETERS &Present)
{
    HRESULT Status = SwapChain->Present1(1, 0, &Present);

    if (Status != E_NOTIMPL || !Present.pScrollRect)
        return Status;
    Present.pScrollRect = NULL;
    Present.pScrollOffset = NULL;
    return SwapChain->Present1(1, 0, &Present);
}

static BOOL ShownDirectly(const RECT &Output)
{
    return !IsRectEmpty(&DirectOutput) && EqualRect(&Output, &DirectOutput);
}

/* The monitor shows the canvas already and accepted what it shows. */
static BOOL OutputUnchanged(const ExtraOutput &Output, DWM_REPAIR_SET &Damage)
{
    OutputDamage(Output.Rect, Damage);
    return Output.PresentedBuffers != 0 && Damage.Count == 0;
}

/* Further monitors show the same frame; one that refused it is repainted whole when it next accepts one. */
static BOOL PresentExtraOutputs()
{
    for (ULONG Index = 0; Index < State.ExtraCount; ++Index)
    {
        ExtraOutput &Output = State.Extras[Index];
        DWM_REPAIR_SET Damage;
        if (ShownDirectly(Output.Rect))
        {
            Output.PresentedBuffers = 0;
            continue;
        }
        if (OutputUnchanged(Output, Damage))
            continue;
        /* Nothing of the output is on the monitor yet, and no damage stands for all of it */
        if (Output.PresentedBuffers == 0)
            Damage.Count = 0;
        if (ShowsPicture(Output))
            PictureDamage(PictureOf(Output), Damage);
        DXGI_PRESENT_PARAMETERS Present = {};
        Present.DirtyRectsCount = Damage.Count;
        Present.pDirtyRects = Damage.Parts;
        RECT Scroll;
        if (!IsScaled(Output))
            OutputMove(Output.Rect, Output.PresentedBuffers, Present, Scroll);
        HRESULT Status = PresentMoved(Output.SwapChain, Present);
        if (Status == DXGI_ERROR_DEVICE_REMOVED || Status == DXGI_ERROR_DEVICE_RESET)
            return Result(Status, "Present1(output)");
        Output.PresentedBuffers = Status == S_OK ? DwmOutputCount(Output.PresentedBuffers) : 0;
        DwmOutputPresented(&Output.History, &State.Repair);
    }
    return TRUE;
}

DWM_GPU_RESULT
DwmD3dEnd(void)
{
    if (!State.Active)
        return DWM_GPU_FAILED;
    UnbindTextures();
    const BOOL Direct = ShownDirectly(State.OutputRect);
    if (Direct)
    {
        State.PresentedBuffers = 0;
        State.OverlayCount = 0;
    }
    else if (!CopyMainOutput())
        return DWM_GPU_FAILED;
    for (ULONG Index = 0; Index < State.ExtraCount; ++Index)
    {
        ExtraOutput &Output = State.Extras[Index];
        DWM_REPAIR_SET Damage;
        if (!ShownDirectly(Output.Rect) && !OutputUnchanged(Output, Damage) && !CopyExtraOutput(Output))
            return DWM_GPU_FAILED;
    }
    State.WorkPending = TRUE;
    DWM_REPAIR_SET Damage;
    OutputDamage(State.OutputRect, Damage);
    if (State.OutputTurn != 0)
        PictureDamage(PictureOfMainOutput(), Damage);
    assert(State.OutputTurn == 0 || State.OverlayCount == 0);
    DXGI_PRESENT_PARAMETERS Present = {};
    Present.DirtyRectsCount = Damage.Count;
    Present.pDirtyRects = Damage.Parts;
    DPT_SCOPE PresentTrace = DptBegin(&g_DwmPresentTrace, DPT_KMT_PRESENT);
    HRESULT Status = E_FAIL;
    ULONG Scanout[DWM_MAX_OVERLAY_PLANES], ScanoutCount = 0;
    for (ULONG Index = 0; Index < State.OverlayCount; ++Index)
        Scanout[Index] = State.Overlays[Index].SurfaceId;
    /* The flip waits for the rendering anyway, and the display for the flip: let the clients go on before it. */
    if (FinishGpuReads())
        DwmDxIdleFrames(Scanout, State.OverlayCount);
    if (Direct)
        Status = S_OK;
    else if (State.OverlayCount != 0)
    {
        DWM_OVERLAY_PLANE Planes[DWM_MAX_OVERLAY_PLANES];
        for (ULONG Index = 0; Index < State.OverlayCount; ++Index)
        {
            const RECT &Client = State.Overlays[Index].Client;
            Planes[Index].Texture = State.Overlays[Index].Resource;
            SetRect(&Planes[Index].Source, 0, 0, Client.right - Client.left, Client.bottom - Client.top);
            Planes[Index].Destination = Client;
            OffsetRect(&Planes[Index].Destination, -State.OutputRect.left, -State.OutputRect.top);
        }
        Status = State.OverlayChain->PresentWithOverlays(1, 0, &Present, State.OverlayCount, Planes);
        if (SUCCEEDED(Status))
            ScanoutCount = State.OverlayCount;
        else if (Status != DXGI_ERROR_DEVICE_REMOVED && Status != DXGI_ERROR_DEVICE_RESET)
        {
            /* The display refused this configuration and showed nothing:
             * draw the clients after all and present the frame normally. */
            ++State.OverlayFailures;
            State.WorkPending = TRUE;
            DWM_REPAIR_SET Clip = State.Clip;
            RECT Draw = State.Draw;
            for (ULONG Index = 0; Index < State.OverlayCount; ++Index)
            {
                const RECT &Client = State.Overlays[Index].Client;
                State.Clip.Count = 0;
                DwmRepairAdd(&State.Clip, Client);
                State.Draw = Client;
                State.OccluderActive = FALSE;
                DrawLayer(State.Overlays[Index].Window, NULL, TRUE, State.Scene.Space.OriginX,
                          State.Scene.Space.OriginY, State.Overlays[Index].Image);
                DwmRepairAdd(&State.Repair, Client);
                RECT Block;
                UnbindTextures();
                if (OutputBlock(State.OutputRect, Client, &Block))
                    CopyBlock(State.BackBuffer, State.OutputRect, Block);
            }
            State.Clip = Clip;
            State.Draw = Draw;
            State.OverlayCount = 0;
            OutputDamage(State.OutputRect, Damage);
            Present.DirtyRectsCount = Damage.Count;
            Present.pDirtyRects = Damage.Parts;
            Status = State.SwapChain->Present1(1, 0, &Present);
        }
    }
    else
    {
        RECT Scroll;
        OutputMove(State.OutputRect, State.PresentedBuffers, Present, Scroll);
        Status = PresentMoved(State.SwapChain, Present);
    }
    DptEnd(&g_DwmPresentTrace, PresentTrace, SUCCEEDED(Status), 0);
    if (!PresentExtraOutputs())
        return DWM_GPU_FAILED;
    if (Status == S_OK)
    {
        /* Frames on overlay planes stay in use until the next flip. */
        DwmDxReleaseRetiredFrames();
        DwmDxSetScanoutSurfaces(Scanout, ScanoutCount);
        State.PreviousOverlayCount = State.OverlayCount;
        for (ULONG Index = 0; Index < State.OverlayCount; ++Index)
            State.PreviousOverlays[Index] = State.Overlays[Index].Client;
    }
    BOOL Finished = FinishGpuReads();
    if (!Finished || !Result(Status, "Present1"))
        return DWM_GPU_FAILED;
    if (Status == DXGI_STATUS_OCCLUDED)
    {
        /* The private compositor output can yield to an exclusive owner.
         * Keep the device and imported copies, but repair every flip buffer
         * before trusting incremental damage after output becomes available. */
        State.FrameValid = FALSE;
        State.Scene.Valid = FALSE;
        State.PresentedBuffers = 0;
        return DWM_GPU_DEFERRED;
    }
    DwmOutputPresented(&State.History, &State.Repair);
    State.PresentedBuffers = Direct ? 0 : DwmOutputCount(State.PresentedBuffers);
    State.FrameValid = TRUE;
    State.Scene.Valid = TRUE;
    return DWM_GPU_COMPLETE;
}

BOOL
DwmD3dPixelsPending(void)
{
    return State.Active && State.PixelsPending;
}

BOOL
DwmD3dDeviceLost(void)
{
    return !State.Active || FAILED(State.Device->GetDeviceRemovedReason());
}

DWM_GPU_RESULT
DwmD3dRetry(void)
{
    if (!State.Active)
        return DWM_GPU_FAILED;
    State.FrameValid = FALSE;
    State.Scene.Valid = FALSE;
    return DWM_GPU_RETRY;
}

BOOL
DwmD3dOutputMoved(void)
{
    if (!State.Active)
        return FALSE;
    if (!ScansOutPrimaryOutput(State.OutputAdapterLuid) || !LayoutKept(State.Width, State.Height))
        return TRUE;
    return State.Software && HasNativeDriver(State.OutputAdapterLuid);
}

DWM_GPU_RESULT
DwmD3dCheckOutput(void)
{
    if (!State.Active)
        return DWM_GPU_FAILED;
    HRESULT Status = State.SwapChain->Present1(0, DXGI_PRESENT_TEST, NULL);
    if (Status == DXGI_STATUS_OCCLUDED)
        return DWM_GPU_DEFERRED;
    return Result(Status, "Present1(TEST)") ? DWM_GPU_COMPLETE : DWM_GPU_FAILED;
}
