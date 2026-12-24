/*
 * PROJECT:     LiberNT software Direct3D 9 user-mode driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The device: state, targets, clears and presentation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sgd9.hpp"

/* TODO: the driver calls that are accepted without doing anything */
template <typename Function>
struct SgStub;

template <typename... Arguments>
struct SgStub<HRESULT (APIENTRY*)(HANDLE, Arguments...)>
{
    static HRESULT APIENTRY Accept(HANDLE, Arguments...)
    {
        return S_OK;
    }

    static HRESULT APIENTRY Refuse(HANDLE, Arguments...)
    {
        return E_NOTIMPL;
    }
};

#define SG_ACCEPT(Name, Type) Functions->Name = SgStub<Type>::Accept
#define SG_REFUSE(Name, Type) Functions->Name = SgStub<Type>::Refuse

static
SgDevice*
SgDeviceOf(
    _In_ HANDLE Handle)
{
    return static_cast<SgDevice*>(Handle);
}

static
HRESULT APIENTRY
SgSetRenderState(
    HANDLE DeviceHandle,
    const D3DDDIARG_RENDERSTATE* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    /* The end of a scene changes nothing a queued draw reads */
    if (Args->State != D3DDDIRS_SCENECAPTURE)
        SgFlushPending(Device);
    if (Args->State < SgRenderStateCount)
        Device->RenderStates[Args->State] = Args->Value;
    return S_OK;
}

static
HRESULT APIENTRY
SgSetTextureStageState(
    HANDLE DeviceHandle,
    const D3DDDIARG_TEXTURESTAGESTATE* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    if (Args->Stage < SgMaxTextureStages && Args->State < SgStageStateCount)
        Device->StageStates[Args->Stage][Args->State] = Args->Value;
    return S_OK;
}

static
HRESULT APIENTRY
SgSetRenderTarget(
    HANDLE DeviceHandle,
    const D3DDDIARG_SETRENDERTARGET* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Args == nullptr || Args->RenderTargetIndex >= SgMaxRenderTargets)
        return E_INVALIDARG;
    EnterCriticalSection(&Device->Lock);
    Device->RenderTargets[Args->RenderTargetIndex] = static_cast<SgResource*>(Args->hRenderTarget);
    Device->RenderTargetSubresource[Args->RenderTargetIndex] = Args->SubResourceIndex;
    LeaveCriticalSection(&Device->Lock);
    return S_OK;
}

static
HRESULT APIENTRY
SgSetDepthStencil(
    HANDLE DeviceHandle,
    const D3DDDIARG_SETDEPTHSTENCIL* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    EnterCriticalSection(&Device->Lock);
    Device->DepthStencil = static_cast<SgResource*>(Args->hZBuffer);
    LeaveCriticalSection(&Device->Lock);
    return S_OK;
}

static
HRESULT APIENTRY
SgSetViewport(
    HANDLE DeviceHandle,
    const D3DDDIARG_VIEWPORTINFO* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    Device->Viewport = *Args;
    return S_OK;
}

static
HRESULT APIENTRY
SgSetZRange(
    HANDLE DeviceHandle,
    const D3DDDIARG_ZRANGE* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    Device->ZRange = *Args;
    return S_OK;
}

static
HRESULT APIENTRY
SgUpdateWInfo(
    HANDLE DeviceHandle,
    const D3DDDIARG_WINFO* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    Device->WNear = Args->WNear;
    Device->WFar = Args->WFar;
    return S_OK;
}

static
HRESULT APIENTRY
SgSetClipPlane(
    HANDLE DeviceHandle,
    const D3DDDIARG_SETCLIPPLANE* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Args == nullptr || Args->Index >= SgMaxClipPlanes)
        return E_INVALIDARG;
    CopyMemory(Device->ClipPlanes[Args->Index], Args->Plane, sizeof(Device->ClipPlanes[Args->Index]));
    return S_OK;
}

static
HRESULT APIENTRY
SgSetScissorRect(
    HANDLE DeviceHandle,
    const RECT* Rect)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);

    if (Device == nullptr || Rect == nullptr)
        return E_INVALIDARG;
    Device->Scissor = *Rect;
    return S_OK;
}

static
HRESULT APIENTRY
SgClear(
    HANDLE DeviceHandle,
    const D3DDDIARG_CLEAR* Args,
    UINT RectCount,
    const RECT* Rects)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);
    BOOLEAN Scissor;

    if (Device == nullptr || Args == nullptr || (RectCount != 0 && Rects == nullptr))
        return E_INVALIDARG;

    EnterCriticalSection(&Device->Lock);
    Scissor = Device->RenderStates[D3DRS_SCISSORTESTENABLE] != 0;
    for (UINT Index = 0; Index < RectCount; Index++)
    {
        RECT Area = Rects[Index];

        if (Scissor && !IntersectRect(&Area, &Area, &Device->Scissor))
            continue;

        if ((Args->Flags & D3DCLEAR_TARGET) != 0)
        {
            for (UINT Target = 0; Target < SgMaxRenderTargets; Target++)
            {
                const SgResource* Resource = Device->RenderTargets[Target];
                UINT Sub = Device->RenderTargetSubresource[Target];
                BYTE Packed[16];
                UINT BlockWidth;
                UINT BlockHeight;
                UINT BlockBytes;
                RECT Bounds;
                RECT Clipped;

                D3DCOLOR Fill = Args->FillColor;

                if (Resource != nullptr && Device->RenderStates[D3DRS_SRGBWRITEENABLE] != 0 &&
                    SgSrgbTarget(Resource->Format))
                {
                    Fill &= 0xFF000000;
                    for (UINT Shift = 0; Shift < 24; Shift += 8)
                    {
                        FLOAT Channel = SgLinearToSrgb(((Args->FillColor >> Shift) & 0xFF) / 255.0f);
                        Fill |= static_cast<D3DCOLOR>(floorf(Channel * 255.0f + 0.5f)) << Shift;
                    }
                }
                if (Resource == nullptr || Sub >= Resource->Count || !SgPackColor(Resource->Format, Fill, Packed))
                {
                    continue;
                }
                SetRect(&Bounds, 0, 0, Resource->Subresources[Sub].Width, Resource->Subresources[Sub].Height);
                if (!IntersectRect(&Clipped, &Area, &Bounds))
                    continue;
                SgFormatLayout(Resource->Format, &BlockWidth, &BlockHeight, &BlockBytes);
                for (LONG Y = Clipped.top; Y < Clipped.bottom; Y++)
                {
                    for (LONG X = Clipped.left; X < Clipped.right; X++)
                        CopyMemory(SgPixel(Resource, Sub, X, Y), Packed, BlockBytes);
                }
            }
        }

        if ((Args->Flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) != 0 && Device->DepthStencil != nullptr)
        {
            const SgResource* Depth = Device->DepthStencil;
            RECT Bounds;
            RECT Clipped;

            SetRect(&Bounds, 0, 0, Depth->Subresources[0].Width, Depth->Subresources[0].Height);
            if (IntersectRect(&Clipped, &Area, &Bounds))
            {
                for (LONG Y = Clipped.top; Y < Clipped.bottom; Y++)
                {
                    for (LONG X = Clipped.left; X < Clipped.right; X++)
                    {
                        SgPackDepth(Depth->Format, (Args->Flags & D3DCLEAR_ZBUFFER) != 0, Args->FillDepth,
                                    (Args->Flags & D3DCLEAR_STENCIL) != 0, Args->FillStencil,
                                    SgPixel(Depth, 0, X, Y));
                    }
                }
            }
        }
    }
    LeaveCriticalSection(&Device->Lock);
    return S_OK;
}

static
HRESULT APIENTRY
SgPresent(
    HANDLE DeviceHandle,
    const D3DDDIARG_PRESENT* Args)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);
    const SgResource* Source;
    const SgResource* Dest;
    D3DDDICB_PRESENT Present = {};

    if (Device == nullptr || Args == nullptr)
        return E_INVALIDARG;
    Source = static_cast<const SgResource*>(Args->hSrcResource);
    Dest = static_cast<const SgResource*>(Args->hDstResource);
    if (Source == nullptr || Args->SrcSubResourceIndex >= Source->Count || !Source->KernelBacked)
        return E_INVALIDARG;

    Present.hSrcAllocation = Source->Subresources[Args->SrcSubResourceIndex].Allocation;
    if (Dest != nullptr)
    {
        if (Args->DstSubResourceIndex >= Dest->Count || !Dest->KernelBacked)
            return E_INVALIDARG;
        Present.hDstAllocation = Dest->Subresources[Args->DstSubResourceIndex].Allocation;
    }
    Present.hContext = Device->Context;
    return Device->Callbacks.pfnPresentCb(Device->Runtime, &Present);
}

static
HRESULT APIENTRY
SgFlush(
    HANDLE DeviceHandle)
{
    return DeviceHandle != nullptr ? S_OK : E_INVALIDARG;
}

/* Every command has finished when the call making it returns, so an event is signalled once issued */
static
HRESULT APIENTRY
SgCreateQuery(
    HANDLE DeviceHandle,
    D3DDDIARG_CREATEQUERY* Args)
{
    SgQuery* Query;

    if (DeviceHandle == nullptr || Args == nullptr)
        return E_INVALIDARG;
    if (Args->QueryType != D3DDDIQUERYTYPE_EVENT)
        return E_NOTIMPL;
    Query = new (std::nothrow) SgQuery{};
    if (Query == nullptr)
        return E_OUTOFMEMORY;
    Query->Type = Args->QueryType;
    Args->hQuery = Query;
    return S_OK;
}

static
HRESULT APIENTRY
SgDestroyQuery(
    HANDLE DeviceHandle,
    const HANDLE QueryHandle)
{
    UNREFERENCED_PARAMETER(DeviceHandle);
    delete static_cast<SgQuery*>(QueryHandle);
    return S_OK;
}

static
HRESULT APIENTRY
SgIssueQuery(
    HANDLE DeviceHandle,
    const D3DDDIARG_ISSUEQUERY* Args)
{
    SgQuery* Query;

    UNREFERENCED_PARAMETER(DeviceHandle);
    if (Args == nullptr || Args->hQuery == nullptr)
        return E_INVALIDARG;
    Query = static_cast<SgQuery*>(Args->hQuery);
    Query->Issued = TRUE;
    return S_OK;
}

static
HRESULT APIENTRY
SgGetQueryData(
    HANDLE DeviceHandle,
    const D3DDDIARG_GETQUERYDATA* Args)
{
    UNREFERENCED_PARAMETER(DeviceHandle);
    if (Args == nullptr || Args->hQuery == nullptr)
        return E_INVALIDARG;
    if (Args->pData != nullptr)
        *static_cast<BOOL*>(Args->pData) = TRUE;
    return S_OK;
}

static
HRESULT APIENTRY
SgCreateVertexShaderDecl(
    HANDLE DeviceHandle,
    D3DDDIARG_CREATEVERTEXSHADERDECL* Args,
    const D3DDDIVERTEXELEMENT* Elements)
{
    SgDeclaration* Declaration;
    SIZE_T Bytes;

    if (DeviceHandle == nullptr || Args == nullptr || (Args->NumVertexElements != 0 && Elements == nullptr))
        return E_INVALIDARG;
    Bytes = FIELD_OFFSET(SgDeclaration, Elements) + (Args->NumVertexElements + 1) * sizeof(D3DDDIVERTEXELEMENT);
    Declaration = reinterpret_cast<SgDeclaration*>(new (std::nothrow) BYTE[Bytes]());
    if (Declaration == nullptr)
        return E_OUTOFMEMORY;
    Declaration->Count = Args->NumVertexElements;
    if (Args->NumVertexElements != 0)
        CopyMemory(Declaration->Elements, Elements, Args->NumVertexElements * sizeof(D3DDDIVERTEXELEMENT));
    Args->ShaderHandle = Declaration;
    return S_OK;
}

static
HRESULT APIENTRY
SgDeleteVertexShaderDecl(
    HANDLE DeviceHandle,
    HANDLE Declaration)
{
    UNREFERENCED_PARAMETER(DeviceHandle);
    delete[] reinterpret_cast<BYTE*>(Declaration);
    return S_OK;
}

static
HRESULT APIENTRY
SgValidateDevice(
    HANDLE DeviceHandle,
    D3DDDIARG_VALIDATETEXTURESTAGESTATE* Args)
{
    if (DeviceHandle == nullptr || Args == nullptr)
        return E_INVALIDARG;
    Args->NumPasses = 1;
    return S_OK;
}

static
HRESULT APIENTRY
SgGetInfo(
    HANDLE DeviceHandle,
    UINT Id,
    VOID* Info,
    UINT Size)
{
    UNREFERENCED_PARAMETER(DeviceHandle);
    UNREFERENCED_PARAMETER(Id);
    UNREFERENCED_PARAMETER(Info);
    UNREFERENCED_PARAMETER(Size);
    return E_FAIL;
}

static
HRESULT APIENTRY
SgDestroyDevice(
    HANDLE DeviceHandle)
{
    SgDevice* Device = SgDeviceOf(DeviceHandle);
    D3DDDICB_DESTROYCONTEXT Destroy = {};

    if (Device == nullptr)
        return E_INVALIDARG;
    Destroy.hContext = Device->Context;
    if (Device->Callbacks.pfnDestroyContextCb != nullptr)
        Device->Callbacks.pfnDestroyContextCb(Device->Runtime, &Destroy);
    DeleteCriticalSection(&Device->Lock);
    delete Device;
    return S_OK;
}

HRESULT
SgFillDeviceFunctions(
    _Out_ D3DDDI_DEVICEFUNCS* Functions)
{
    ZeroMemory(Functions, sizeof(*Functions));

    Functions->pfnSetRenderState = SgSetRenderState;
    SG_FLUSHING(pfnSetTextureStageState, SgSetTextureStageState);
    SG_FLUSHING(pfnSetRenderTarget, SgSetRenderTarget);
    SG_FLUSHING(pfnSetDepthStencil, SgSetDepthStencil);
    SG_FLUSHING(pfnSetViewport, SgSetViewport);
    SG_FLUSHING(pfnSetZRange, SgSetZRange);
    SG_FLUSHING(pfnSetScissorRect, SgSetScissorRect);
    SG_FLUSHING(pfnClear, SgClear);
    SG_FLUSHING(pfnPresent, SgPresent);
    Functions->pfnFlush = SgFlush;
    SG_FLUSHING(pfnCreateQuery, SgCreateQuery);
    SG_FLUSHING(pfnDestroyQuery, SgDestroyQuery);
    SG_FLUSHING(pfnIssueQuery, SgIssueQuery);
    SG_FLUSHING(pfnGetQueryData, SgGetQueryData);
    SG_FLUSHING(pfnCreateVertexShaderDecl, SgCreateVertexShaderDecl);
    SG_FLUSHING(pfnDeleteVertexShaderDecl, SgDeleteVertexShaderDecl);
    SG_FLUSHING(pfnValidateDevice, SgValidateDevice);
    SG_FLUSHING(pfnGetInfo, SgGetInfo);
    SG_FLUSHING(pfnDestroyDevice, SgDestroyDevice);

    SG_FLUSHING(pfnCreateResource, SgCreateResource);
    SG_FLUSHING(pfnDestroyResource, SgDestroyResource);
    SG_FLUSHING(pfnOpenResource, SgOpenResource);
    Functions->pfnLock = SgLock;
    Functions->pfnUnlock = SgUnlock;
    SG_FLUSHING(pfnBlt, SgBlt);
    SG_FLUSHING(pfnColorFill, SgColorFill);
    SG_FLUSHING(pfnDepthFill, SgDepthFill);
    SG_FLUSHING(pfnTexBlt, SgTexBlt);
    SG_FLUSHING(pfnBufBlt, SgBufBlt);
    SG_FLUSHING(pfnVolBlt, SgVolBlt);

    Functions->pfnDrawPrimitive = SgDrawPrimitive;
    SG_FLUSHING(pfnDrawPrimitive2, SgDrawPrimitive2);
    SG_FLUSHING(pfnDrawIndexedPrimitive, SgDrawIndexedPrimitive);
    SG_FLUSHING(pfnDrawIndexedPrimitive2, SgDrawIndexedPrimitive2);
    SG_FLUSHING(pfnSetStreamSource, SgSetStreamSource);
    SG_FLUSHING(pfnSetStreamSourceUm, SgSetStreamSourceUm);
    SG_FLUSHING(pfnSetIndices, SgSetIndices);
    SG_FLUSHING(pfnSetIndicesUm, SgSetIndicesUm);
    SG_FLUSHING(pfnSetVertexShaderDecl, SgSetVertexShaderDecl);
    SG_FLUSHING(pfnSetTexture, SgSetTexture);
    SG_FLUSHING(pfnSetPalette, SgSetPalette);
    SG_FLUSHING(pfnUpdatePalette, SgUpdatePalette);

    SgShaderFunctions(Functions);
    SG_REFUSE(pfnDrawRectPatch, PFND3DDDI_DRAWRECTPATCH);
    SG_REFUSE(pfnDrawTriPatch, PFND3DDDI_DRAWTRIPATCH);

    SG_ACCEPT(pfnSetStreamSourceFreq, PFND3DDDI_SETSTREAMSOURCEFREQ);
    SG_FLUSHING(pfnSetClipPlane, SgSetClipPlane);
    SG_FLUSHING(pfnUpdateWInfo, SgUpdateWInfo);
    SG_ACCEPT(pfnSetTransform, PFND3DDDI_SETTRANSFORM);
    SG_ACCEPT(pfnMultiplyTransform, PFND3DDDI_MULTIPLYTRANSFORM);
    SG_ACCEPT(pfnSetMaterial, PFND3DDDI_SETMATERIAL);
    SG_ACCEPT(pfnSetLight, PFND3DDDI_SETLIGHT);
    SG_ACCEPT(pfnCreateLight, PFND3DDDI_CREATELIGHT);
    SG_ACCEPT(pfnDestroyLight, PFND3DDDI_DESTROYLIGHT);
    SG_ACCEPT(pfnStateSet, PFND3DDDI_STATESET);
    SG_ACCEPT(pfnSetPriority, PFND3DDDI_SETPRIORITY);
    SG_ACCEPT(pfnSetDisplayMode, PFND3DDDI_SETDISPLAYMODE);
    return S_OK;
}
