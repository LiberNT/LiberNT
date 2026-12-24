/*
 * PROJECT:     LiberNT software Direct3D 9 user-mode driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Objects shared by every part of the software Direct3D 9 driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <math.h>
#include <ntstatus.h>
#define WIN32_NO_STATUS
#include <windows.h>
#include <d3d9.h>
#include <d3dkmthk.h>
#include <d3dumddi.h>
#include <libernt/drivers/directx/softgpu_2d_shared.h>

#include <new>
#include "../reactx/d3d9/vertexvm.hpp"

static constexpr UINT SgMaxRenderTargets = 4;
static constexpr UINT SgMaxTextureStages = 8;
static constexpr UINT SgMaxStreams = 16;
static constexpr UINT SgRenderStateCount = 256;
static constexpr UINT SgStageStateCount = 35;

struct SgSubresource
{
    BYTE* Data;
    UINT Width;
    UINT Height;
    UINT Depth;
    UINT Pitch;
    UINT SlicePitch;
    D3DKMT_HANDLE Allocation;
};

struct SgResource
{
    HANDLE Runtime;
    D3DDDIFORMAT Format;
    D3DDDI_POOL Pool;
    D3DDDI_RESOURCEFLAGS Flags;
    UINT MipLevels;
    UINT Count;
    SgSubresource* Subresources;
    BYTE* HeapMemory;
    BOOLEAN KernelBacked;
    BOOLEAN Opened;
    UINT Palette;
    BOOLEAN NoOverwriteLocked;
};

struct SgQuery
{
    D3DDDIQUERYTYPE Type;
    BOOLEAN Issued;
};

struct SgDeclaration
{
    UINT Count;
    D3DDDIVERTEXELEMENT Elements[1];
};

struct SgStream
{
    const SgResource* Buffer;
    const BYTE* User;
    UINT Offset;
    UINT Stride;
};

static constexpr UINT SgMaxTexCoords = 8;
static constexpr UINT SgPaletteCount = 256;
static constexpr UINT SgMaxClipPlanes = 8;

struct SgVertex
{
    FLOAT X;
    FLOAT Y;
    FLOAT Z;
    FLOAT Rhw;
    FLOAT Diffuse[4];
    FLOAT Specular[4];
    FLOAT Tex[SgMaxTexCoords][4];
    FLOAT NdcZ;
    BOOLEAN ClipZ;
    DWORD ClipMask;
    FLOAT ClipDistance[SgMaxClipPlanes];
};

struct SgFragment
{
    FLOAT Diffuse[4];
    FLOAT Specular[4];
    FLOAT Tex[SgMaxTexCoords][4];
    FLOAT TexDx[SgMaxTexCoords][4];
    FLOAT TexDy[SgMaxTexCoords][4];
    FLOAT Z;
    FLOAT W;
    FLOAT NdcZ;
    BOOLEAN ClipZ;
    BOOLEAN Front;
    DWORD ClipMask;
    FLOAT ClipDistance[SgMaxClipPlanes];
};
struct SgPixelProgram;

struct SgPixelShader
{
    SgPixelProgram* Narrow;
    D9VmProgram* Wide;
};

struct SgDevice
{
    D9VertexMachine Machine;
    D9VmProgram* VertexProgram;
    SgPixelShader* PixelProgram;
    D9VmVector VertexFloats[256];
    D9VmVector VertexInts[16];
    D9VmValue VertexBools[16];
    FLOAT WNear;
    FLOAT WFar;
    FLOAT PixelConstants[32][4];
    INT PixelInts[16][4];
    BOOL PixelBools[16];
    mutable D9VertexMachine PixelMachine;
    HANDLE Runtime;
    D3DDDI_DEVICECALLBACKS Callbacks;
    HANDLE Context;
    CRITICAL_SECTION Lock;
    BOOLEAN DrawPending;
    D3DDDIARG_DRAWPRIMITIVE PendingDraw;

    const BYTE* SampledTarget;
    SgResource* RenderTargets[SgMaxRenderTargets];
    UINT RenderTargetSubresource[SgMaxRenderTargets];
    SgResource* DepthStencil;

    D3DDDIARG_VIEWPORTINFO Viewport;
    D3DDDIARG_ZRANGE ZRange;
    RECT Scissor;

    DWORD RenderStates[SgRenderStateCount];
    FLOAT ClipPlanes[SgMaxClipPlanes][4];
    DWORD StageStates[SgMaxTextureStages][SgStageStateCount];

    const SgResource* Textures[SgMaxTextureStages];
    SgStream Streams[SgMaxStreams];
    const SgDeclaration* Declaration;
    const SgResource* IndexBuffer;
    UINT IndexStride;
    const BYTE* UserIndices;
    UINT UserIndexSize;
    PALETTEENTRY* Palettes[SgPaletteCount];
    UINT TexturePalette[SgMaxTextureStages];
};

BOOLEAN
SgFormatLayout(
    _In_ D3DDDIFORMAT Format,
    _Out_ UINT* BlockWidth,
    _Out_ UINT* BlockHeight,
    _Out_ UINT* BlockBytes);

BOOLEAN
SgIsDepthFormat(
    _In_ D3DDDIFORMAT Format);

BOOLEAN
SgPackColor(
    _In_ D3DDDIFORMAT Format,
    _In_ D3DCOLOR Color,
    _Out_writes_bytes_(16) BYTE* Pixel);

/* A depth in [0, 1] as the nearest step of Max, whatever precision the calling program gave the x87 unit */
UINT
SgDepthToInteger(
    _In_ FLOAT Depth,
    _In_ UINT Max);

BOOLEAN
SgPackDepth(
    _In_ D3DDDIFORMAT Format,
    _In_ BOOLEAN WriteDepth,
    _In_ FLOAT Depth,
    _In_ BOOLEAN WriteStencil,
    _In_ UINT Stencil,
    _Inout_updates_bytes_(4) BYTE* Pixel);

HRESULT APIENTRY
SgGetCaps(
    _In_ HANDLE Adapter,
    _In_ const D3DDDIARG_GETCAPS* Args);

HRESULT
SgFillDeviceFunctions(
    _Out_ D3DDDI_DEVICEFUNCS* Functions);

HRESULT APIENTRY SgCreateResource(HANDLE Device, D3DDDIARG_CREATERESOURCE* Args);
HRESULT APIENTRY SgDestroyResource(HANDLE Device, HANDLE Resource);
HRESULT APIENTRY SgOpenResource(HANDLE Device, D3DDDIARG_OPENRESOURCE* Args);
HRESULT APIENTRY SgLock(HANDLE Device, D3DDDIARG_LOCK* Args);
HRESULT APIENTRY SgUnlock(HANDLE Device, const D3DDDIARG_UNLOCK* Args);
HRESULT APIENTRY SgBlt(HANDLE Device, const D3DDDIARG_BLT* Args);
HRESULT APIENTRY SgColorFill(HANDLE Device, const D3DDDIARG_COLORFILL* Args);
HRESULT APIENTRY SgDepthFill(HANDLE Device, const D3DDDIARG_DEPTHFILL* Args);
HRESULT APIENTRY SgTexBlt(HANDLE Device, const D3DDDIARG_TEXBLT* Args);
HRESULT APIENTRY SgBufBlt(HANDLE Device, const D3DDDIARG_BUFFERBLT* Args);
HRESULT APIENTRY SgVolBlt(HANDLE Device, const D3DDDIARG_VOLUMEBLT* Args);

BYTE*
SgPixel(
    _In_ const SgResource* Resource,
    _In_ UINT Subresource,
    _In_ UINT X,
    _In_ UINT Y);

VOID
SgDrawTriangle(
    _In_ SgDevice* Device,
    _In_ const SgVertex* A,
    _In_ const SgVertex* B,
    _In_ const SgVertex* C);

VOID
SgDrawLine(
    _In_ SgDevice* Device,
    _In_ const SgVertex* A,
    _In_ const SgVertex* B);

VOID
SgDrawPoint(
    _In_ SgDevice* Device,
    _In_ const SgVertex* A);

VOID
SgSampleTexture(
    _In_ const SgDevice* Device,
    _In_ UINT Stage,
    _In_ const FLOAT* Coords,
    _In_ FLOAT Lod,
    _Out_writes_(4) FLOAT* Color);

BOOLEAN
SgReadTexel(
    _In_ const SgDevice* Device,
    _In_ UINT Stage,
    _In_ const SgResource* Resource,
    _In_ UINT Subresource,
    _In_ UINT X,
    _In_ UINT Y,
    _In_ UINT Z,
    _Out_writes_(4) FLOAT* Color);

BOOLEAN
SgUnpackTarget(
    _In_ D3DDDIFORMAT Format,
    _In_ const BYTE* Pixel,
    _Out_writes_(4) FLOAT* Color);

BOOLEAN
SgPackTarget(
    _In_ D3DDDIFORMAT Format,
    _In_reads_(4) const FLOAT* Color,
    _Out_writes_bytes_(16) BYTE* Pixel);

HRESULT APIENTRY SgDrawPrimitive(HANDLE Device, const D3DDDIARG_DRAWPRIMITIVE* Args, const UINT* Flags);
VOID SgFlushPending(SgDevice* Device);

template <auto Function>
struct SgFlushFirst;

template <typename... Arguments, HRESULT (APIENTRY* Function)(HANDLE, Arguments...)>
struct SgFlushFirst<Function>
{
    static HRESULT APIENTRY Call(HANDLE Device, Arguments... Rest)
    {
        if (Device != nullptr)
            SgFlushPending(static_cast<SgDevice*>(Device));
        return Function(Device, Rest...);
    }
};

#define SG_FLUSHING(Name, Routine) Functions->Name = SgFlushFirst<Routine>::Call
HRESULT APIENTRY SgDrawPrimitive2(HANDLE Device, const D3DDDIARG_DRAWPRIMITIVE2* Args);
HRESULT APIENTRY SgDrawIndexedPrimitive(HANDLE Device, const D3DDDIARG_DRAWINDEXEDPRIMITIVE* Args);
HRESULT APIENTRY SgDrawIndexedPrimitive2(HANDLE Device, const D3DDDIARG_DRAWINDEXEDPRIMITIVE2* Args, UINT IndexSize,
                                         const VOID* Indices, const UINT* Flags);
HRESULT APIENTRY SgSetStreamSource(HANDLE Device, const D3DDDIARG_SETSTREAMSOURCE* Args);
HRESULT APIENTRY SgSetStreamSourceUm(HANDLE Device, const D3DDDIARG_SETSTREAMSOURCEUM* Args, const VOID* Data);
HRESULT APIENTRY SgSetIndices(HANDLE Device, const D3DDDIARG_SETINDICES* Args);
HRESULT APIENTRY SgSetIndicesUm(HANDLE Device, UINT IndexSize, const VOID* Data);
HRESULT APIENTRY SgSetVertexShaderDecl(HANDLE Device, HANDLE Declaration);
HRESULT APIENTRY SgSetTexture(HANDLE Device, UINT Stage, HANDLE Texture);
HRESULT APIENTRY SgSetPalette(HANDLE Device, const D3DDDIARG_SETPALETTE* Args);
HRESULT APIENTRY SgUpdatePalette(HANDLE Device, const D3DDDIARG_UPDATEPALETTE* Args, const PALETTEENTRY* Entries);

VOID SgShaderFunctions(D3DDDI_DEVICEFUNCS* Functions);
inline BOOLEAN SgSrgbTarget(D3DDDIFORMAT Format)
{
    return Format == D3DDDIFMT_A8R8G8B8 || Format == D3DDDIFMT_X8R8G8B8;
}

inline FLOAT SgLinearToSrgb(FLOAT Value)
{
    Value = Value < 0.0f ? 0.0f : Value > 1.0f ? 1.0f : Value;
    return Value <= 0.0031308f ? 12.92f * Value : 1.055f * powf(Value, 1.0f / 2.4f) - 0.055f;
}

BOOLEAN SgRunPixelShader(const SgDevice* Device, const SgFragment* Fragment, FLOAT* Color, FLOAT* Depth);

VOID SgSampleStage(const SgDevice* Device, const SgFragment* Fragment, UINT Stage, const FLOAT* Coords, FLOAT* Color);
