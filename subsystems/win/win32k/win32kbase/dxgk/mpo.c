/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The multiplane overlay capability and support queries, captured and asked of dxgkrnl
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <windef.h>
#include <pseh/pseh2.h>
#include <d3dkmthk.h>
#include <libernt/rddm/rxgkinterface.h>
#include "wddm_bridge.h"

#define W32K_TAG_MPO 'oMmD'

static
NTSTATUS
W32kMpoCapture(
    _In_reads_bytes_(Size) const VOID *Source,
    _In_ SIZE_T Size,
    _Out_writes_bytes_(Size) VOID *Captured)
{
    NTSTATUS Status = STATUS_SUCCESS;

    if (Source == NULL)
        return STATUS_INVALID_PARAMETER;
    _SEH2_TRY
    {
        if (ExGetPreviousMode() != KernelMode)
            ProbeForRead(Source, Size, 1);
        RtlCopyMemory(Captured, Source, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static
NTSTATUS
W32kMpoWrite(
    _Out_writes_bytes_(Size) VOID *Destination,
    _In_reads_bytes_(Size) const VOID *Source,
    _In_ SIZE_T Size)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        if (ExGetPreviousMode() != KernelMode)
            ProbeForWrite(Destination, Size, 1);
        RtlCopyMemory(Destination, Source, Size);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

/* The pointer at Index of a caller's array of plane pointers */
static
NTSTATUS
W32kMpoCapturePointer(
    _In_ VOID *const *Array,
    _In_ UINT Index,
    _Out_ VOID **Pointer)
{
    NTSTATUS Status;

    Status = W32kMpoCapture(&Array[Index], sizeof(*Pointer), Pointer);
    if (NT_SUCCESS(Status) && *Pointer == NULL)
        Status = STATUS_INVALID_PARAMETER;
    return Status;
}

/* FALSE for what the overlay path does not do: interlaced or stereo video, YCbCr flags, unknown flags; a static check is answered as an ordinary one */
static
BOOLEAN
W32kMpoFromAttributes(
    _In_ const D3DKMT_MULTIPLANE_OVERLAY_ATTRIBUTES *Attributes,
    _Out_ RXGK_PRESENT_OVERLAY *Overlay)
{
    UINT Flags = Attributes->Flags & ~D3DKMT_MULTIPLANE_OVERLAY_FLAG_STATIC_CHECK;

    RtlZeroMemory(Overlay, sizeof(*Overlay));
    if ((Flags & ~RXGK_PRESENT_OVERLAY_VALID_FLAGS) != 0 ||
        Attributes->Blend > D3DKMT_MULTIPLANE_OVERLAY_BLEND_ALPHABLEND ||
        Attributes->VideoFrameFormat != D3DKMT_MULIIPLANE_OVERLAY_VIDEO_FRAME_FORMAT_PROGRESSIVE ||
        Attributes->YCbCrFlags != 0 ||
        Attributes->StereoFormat != DXGKMT_MULTIPLANE_OVERLAY_STEREO_FORMAT_MONO ||
        Attributes->StereoFlipMode != DXGKMT_MULTIPLANE_OVERLAY_STEREO_FLIP_NONE)
    {
        return FALSE;
    }
    Overlay->SrcRect = Attributes->SrcRect;
    Overlay->DstRect = Attributes->DstRect;
    Overlay->ClipRect = Attributes->ClipRect;
    Overlay->Flags = Flags;
    Overlay->Rotation = Attributes->Rotation;
    Overlay->AlphaBlend = Attributes->Blend == D3DKMT_MULTIPLANE_OVERLAY_BLEND_ALPHABLEND;
    Overlay->ColorSpace = D3DDDI_COLOR_SPACE_RGB_FULL_G22_NONE_P709;
    Overlay->StretchQuality = Attributes->StretchQuality;
    return TRUE;
}

static
BOOLEAN
W32kMpoFromAttributes2(
    _In_ const D3DKMT_MULTIPLANE_OVERLAY_ATTRIBUTES2 *Attributes,
    _Out_ RXGK_PRESENT_OVERLAY *Overlay)
{
    UINT Flags = Attributes->Flags & ~D3DKMT_MULTIPLANE_OVERLAY_FLAG_STATIC_CHECK;

    RtlZeroMemory(Overlay, sizeof(*Overlay));
    if ((Flags & ~RXGK_PRESENT_OVERLAY_VALID_FLAGS) != 0 ||
        Attributes->Blend > D3DKMT_MULTIPLANE_OVERLAY_BLEND_ALPHABLEND ||
        Attributes->VideoFrameFormat != D3DKMT_MULIIPLANE_OVERLAY_VIDEO_FRAME_FORMAT_PROGRESSIVE ||
        Attributes->StereoFormat != DXGKMT_MULTIPLANE_OVERLAY_STEREO_FORMAT_MONO ||
        Attributes->StereoFlipMode != DXGKMT_MULTIPLANE_OVERLAY_STEREO_FLIP_NONE ||
        Attributes->ColorSpace == D3DDDI_COLOR_SPACE_CUSTOM)
    {
        return FALSE;
    }
    Overlay->SrcRect = Attributes->SrcRect;
    Overlay->DstRect = Attributes->DstRect;
    Overlay->ClipRect = Attributes->ClipRect;
    Overlay->Flags = Flags;
    Overlay->Rotation = Attributes->Rotation;
    Overlay->AlphaBlend = Attributes->Blend == D3DKMT_MULTIPLANE_OVERLAY_BLEND_ALPHABLEND;
    Overlay->ColorSpace = Attributes->ColorSpace;
    Overlay->StretchQuality = Attributes->StretchQuality;
    return TRUE;
}

/* Dirty rectangles are a hint the overlay path does not need */
static
BOOLEAN
W32kMpoFromAttributes3(
    _In_ const D3DKMT_MULTIPLANE_OVERLAY_ATTRIBUTES3 *Attributes,
    _Out_ RXGK_PRESENT_OVERLAY *Overlay)
{
    UINT Flags = Attributes->Flags & ~D3DKMT_MULTIPLANE_OVERLAY_FLAG_STATIC_CHECK;

    RtlZeroMemory(Overlay, sizeof(*Overlay));
    if ((Flags & ~RXGK_PRESENT_OVERLAY_VALID_FLAGS) != 0 ||
        Attributes->Blend > D3DKMT_MULTIPLANE_OVERLAY_BLEND_ALPHABLEND ||
        Attributes->ColorSpace == D3DDDI_COLOR_SPACE_CUSTOM)
    {
        return FALSE;
    }
    Overlay->SrcRect = Attributes->SrcRect;
    Overlay->DstRect = Attributes->DstRect;
    Overlay->ClipRect = Attributes->ClipRect;
    Overlay->Flags = Flags;
    Overlay->Rotation = Attributes->Rotation;
    Overlay->AlphaBlend = Attributes->Blend == D3DKMT_MULTIPLANE_OVERLAY_BLEND_ALPHABLEND;
    Overlay->ColorSpace = Attributes->ColorSpace;
    Overlay->StretchQuality = Attributes->StretchQuality;
    Overlay->SdrWhiteLevel = Attributes->SDRWhiteLevel;
    return TRUE;
}

static
RXGK_CHECKMPO_PACKET *
W32kMpoAllocateCheck(
    _In_ D3DKMT_HANDLE Adapter,
    _In_ D3DKMT_HANDLE Device,
    _In_ UINT PlaneCount,
    _In_ UINT PostCompositionCount)
{
    RXGK_CHECKMPO_PACKET *Packet;
    ULONG Size;

    ASSERT(PlaneCount != 0 && PlaneCount <= RXGK_MPO_MAX_PLANES);
    ASSERT(PostCompositionCount <= RXGK_MPO_MAX_POST_COMPOSITION);

    Size = sizeof(*Packet) + PlaneCount * sizeof(RXGK_CHECKMPO_PLANE) + PostCompositionCount * sizeof(RXGK_CHECKMPO_POST_COMPOSITION);
    Packet = ExAllocatePoolZero(PagedPool, Size, W32K_TAG_MPO);
    if (Packet == NULL)
        return NULL;
    Packet->Size = Size;
    Packet->Version = RXGK_MPO_PACKET_VERSION_1;
    Packet->hAdapter = Adapter;
    Packet->hDevice = Device;
    Packet->PlaneCount = PlaneCount;
    Packet->PostCompositionCount = PostCompositionCount;
    return Packet;
}

/* Every check structure keeps Supported and ReturnInfo adjacent; the answer goes into both */
static
NTSTATUS
W32kMpoSendCheck(
    _Inout_ RXGK_CHECKMPO_PACKET *Packet,
    _Out_ BOOL *UserSupported,
    _Out_ UINT *UserReturnInfo)
{
    ULONG_PTR Information = 0;
    BOOL Supported;
    NTSTATUS Status;

    Status = WddmBridgeSendIoctlWithInformation(IOCTL_RXGK_CHECKMULTIPLANEOVERLAYSUPPORT, Packet, Packet->Size, Packet, Packet->Size, &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(*Packet))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (!NT_SUCCESS(Status))
        return Status;
    Supported = Packet->Supported != 0;
    Status = W32kMpoWrite(UserSupported, &Supported, sizeof(Supported));
    if (NT_SUCCESS(Status))
        Status = W32kMpoWrite(UserReturnInfo, &Packet->ReturnInfo, sizeof(Packet->ReturnInfo));
    return Status;
}

static
NTSTATUS
W32kMpoCapturePlanes(
    _In_ const D3DKMT_CHECK_MULTIPLANE_OVERLAY_PLANE *UserPlanes,
    _In_ UINT PlaneCount,
    _Out_writes_(PlaneCount) RXGK_CHECKMPO_PLANE *Planes)
{
    D3DKMT_CHECK_MULTIPLANE_OVERLAY_PLANE Plane;
    NTSTATUS Status;
    UINT Index;

    for (Index = 0; Index < PlaneCount; Index++)
    {
        Status = W32kMpoCapture(&UserPlanes[Index], sizeof(Plane), &Plane);
        if (!NT_SUCCESS(Status))
            return Status;
        if (W32kMpoFromAttributes(&Plane.PlaneAttributes, &Planes[Index].Plane))
            Planes[Index].hResource = Plane.hResource;
        Planes[Index].VidPnSourceId = Plane.VidPnSourceId;
        Planes[Index].Plane.LayerIndex = Index;
    }
    return STATUS_SUCCESS;
}

/* The planes come bottom-up without a layer index; a plane the overlay path cannot describe goes without a resource, so dxgkrnl reports it as the failing one */
NTSTATUS
APIENTRY
D3DKMTCheckMultiPlaneOverlaySupport(
    _Inout_ D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT *pData)
{
    D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT Captured;
    RXGK_CHECKMPO_PACKET *Packet;
    NTSTATUS Status;

    Status = W32kMpoCapture(pData, sizeof(Captured), &Captured);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.PlaneCount == 0 || Captured.PlaneCount > RXGK_MPO_MAX_PLANES || Captured.pOverlayPlanes == NULL)
        return STATUS_INVALID_PARAMETER;
    Packet = W32kMpoAllocateCheck(0, Captured.hDevice, Captured.PlaneCount, 0);
    if (Packet == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = W32kMpoCapturePlanes(Captured.pOverlayPlanes, Captured.PlaneCount, (RXGK_CHECKMPO_PLANE *)(Packet + 1));
    if (NT_SUCCESS(Status))
        Status = W32kMpoSendCheck(Packet, &pData->Supported, &pData->ReturnInfo.Value);
    ExFreePoolWithTag(Packet, W32K_TAG_MPO);
    return Status;
}

static
NTSTATUS
W32kMpoCapturePlanes2(
    _In_ const D3DKMT_CHECK_MULTIPLANE_OVERLAY_PLANE2 *UserPlanes,
    _In_ UINT PlaneCount,
    _Out_writes_(PlaneCount) RXGK_CHECKMPO_PLANE *Planes)
{
    D3DKMT_CHECK_MULTIPLANE_OVERLAY_PLANE2 Plane;
    NTSTATUS Status;
    UINT Index;

    for (Index = 0; Index < PlaneCount; Index++)
    {
        Status = W32kMpoCapture(&UserPlanes[Index], sizeof(Plane), &Plane);
        if (!NT_SUCCESS(Status))
            return Status;
        if (W32kMpoFromAttributes2(&Plane.PlaneAttributes, &Planes[Index].Plane))
            Planes[Index].hResource = Plane.hResource;
        Planes[Index].VidPnSourceId = Plane.VidPnSourceId;
        Planes[Index].Plane.LayerIndex = Plane.LayerIndex;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
D3DKMTCheckMultiPlaneOverlaySupport2(
    _Inout_ D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT2 *pData)
{
    D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT2 Captured;
    RXGK_CHECKMPO_PACKET *Packet;
    NTSTATUS Status;

    Status = W32kMpoCapture(pData, sizeof(Captured), &Captured);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.PlaneCount == 0 || Captured.PlaneCount > RXGK_MPO_MAX_PLANES ||
        Captured.pOverlayPlanes == NULL || Captured.hAdapter == 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Packet = W32kMpoAllocateCheck(Captured.hAdapter, Captured.hDevice, Captured.PlaneCount, 0);
    if (Packet == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = W32kMpoCapturePlanes2(Captured.pOverlayPlanes, Captured.PlaneCount, (RXGK_CHECKMPO_PLANE *)(Packet + 1));
    if (NT_SUCCESS(Status))
        Status = W32kMpoSendCheck(Packet, &pData->Supported, &pData->ReturnInfo.Value);
    ExFreePoolWithTag(Packet, W32K_TAG_MPO);
    return Status;
}

static
NTSTATUS
W32kMpoCapturePlanes3(
    _In_ D3DKMT_CHECK_MULTIPLANE_OVERLAY_PLANE3 *const *UserPlanes,
    _In_ UINT PlaneCount,
    _Out_writes_(PlaneCount) RXGK_CHECKMPO_PLANE *Planes)
{
    D3DKMT_CHECK_MULTIPLANE_OVERLAY_PLANE3 Plane;
    D3DKMT_MULTIPLANE_OVERLAY_ATTRIBUTES3 Attributes;
    PVOID Pointer;
    NTSTATUS Status;
    UINT Index;

    for (Index = 0; Index < PlaneCount; Index++)
    {
        Status = W32kMpoCapturePointer((VOID *const *)UserPlanes, Index, &Pointer);
        if (NT_SUCCESS(Status))
            Status = W32kMpoCapture(Pointer, sizeof(Plane), &Plane);
        if (NT_SUCCESS(Status) && Plane.pPlaneAttributes == NULL)
            Status = STATUS_INVALID_PARAMETER;
        if (NT_SUCCESS(Status))
            Status = W32kMpoCapture(Plane.pPlaneAttributes, sizeof(Attributes), &Attributes);
        if (!NT_SUCCESS(Status))
            return Status;
        if (W32kMpoFromAttributes3(&Attributes, &Planes[Index].Plane))
            Planes[Index].hResource = Plane.hResource;
        Planes[Index].VidPnSourceId = Plane.VidPnSourceId;
        Planes[Index].Plane.LayerIndex = Plane.LayerIndex;
    }
    return STATUS_SUCCESS;
}

static
NTSTATUS
W32kMpoCapturePostComposition(
    _In_ D3DKMT_MULTIPLANE_OVERLAY_POST_COMPOSITION_WITH_SOURCE *const *UserPost,
    _In_ UINT Count,
    _Out_writes_(Count) RXGK_CHECKMPO_POST_COMPOSITION *Post)
{
    D3DKMT_MULTIPLANE_OVERLAY_POST_COMPOSITION_WITH_SOURCE PostComposition;
    PVOID Pointer;
    NTSTATUS Status;
    UINT Index;

    for (Index = 0; Index < Count; Index++)
    {
        Status = W32kMpoCapturePointer((VOID *const *)UserPost, Index, &Pointer);
        if (NT_SUCCESS(Status))
            Status = W32kMpoCapture(Pointer, sizeof(PostComposition), &PostComposition);
        if (!NT_SUCCESS(Status))
            return Status;
        Post[Index].VidPnSourceId = PostComposition.VidPnSourceId;
        Post[Index].Flags = PostComposition.PostComposition.Flags.Value;
        Post[Index].SrcRect = PostComposition.PostComposition.SrcRect;
        Post[Index].DstRect = PostComposition.PostComposition.DstRect;
        Post[Index].Rotation = PostComposition.PostComposition.Rotation;
    }
    return STATUS_SUCCESS;
}

NTSTATUS
APIENTRY
D3DKMTCheckMultiPlaneOverlaySupport3(
    _Inout_ D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT3 *pData)
{
    D3DKMT_CHECKMULTIPLANEOVERLAYSUPPORT3 Captured;
    RXGK_CHECKMPO_PACKET *Packet;
    RXGK_CHECKMPO_PLANE *Planes;
    NTSTATUS Status;

    Status = W32kMpoCapture(pData, sizeof(Captured), &Captured);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.PlaneCount == 0 || Captured.PlaneCount > RXGK_MPO_MAX_PLANES ||
        Captured.ppOverlayPlanes == NULL || Captured.hAdapter == 0 ||
        Captured.PostCompositionCount > RXGK_MPO_MAX_POST_COMPOSITION ||
        (Captured.PostCompositionCount != 0 && Captured.ppPostComposition == NULL))
    {
        return STATUS_INVALID_PARAMETER;
    }
    Packet = W32kMpoAllocateCheck(Captured.hAdapter, Captured.hDevice, Captured.PlaneCount, Captured.PostCompositionCount);
    if (Packet == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Planes = (RXGK_CHECKMPO_PLANE *)(Packet + 1);
    Status = W32kMpoCapturePlanes3(Captured.ppOverlayPlanes, Captured.PlaneCount, Planes);
    if (NT_SUCCESS(Status))
        Status = W32kMpoCapturePostComposition(Captured.ppPostComposition, Captured.PostCompositionCount, (RXGK_CHECKMPO_POST_COMPOSITION *)(Planes + Captured.PlaneCount));
    if (NT_SUCCESS(Status))
        Status = W32kMpoSendCheck(Packet, &pData->Supported, &pData->ReturnInfo.Value);
    ExFreePoolWithTag(Packet, W32K_TAG_MPO);
    return Status;
}

NTSTATUS
APIENTRY
D3DKMTGetMultiPlaneOverlayCaps(
    _Inout_ D3DKMT_GET_MULTIPLANE_OVERLAY_CAPS *pData)
{
    D3DKMT_GET_MULTIPLANE_OVERLAY_CAPS Captured;
    RXGK_GETMULTIPLANEOVERLAYCAPS_PACKET Packet;
    ULONG_PTR Information = 0;
    NTSTATUS Status;

    Status = W32kMpoCapture(pData, sizeof(Captured), &Captured);
    if (!NT_SUCCESS(Status))
        return Status;
    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Size = sizeof(Packet);
    Packet.Version = RXGK_MPO_PACKET_VERSION_1;
    Packet.hAdapter = Captured.hAdapter;
    Packet.VidPnSourceId = Captured.VidPnSourceId;
    Status = WddmBridgeSendIoctlWithInformation(IOCTL_RXGK_GETMULTIPLANEOVERLAYCAPS, &Packet, sizeof(Packet), &Packet, sizeof(Packet), &Information);
    if (NT_SUCCESS(Status) && Information != sizeof(Packet))
        Status = STATUS_INFO_LENGTH_MISMATCH;
    if (!NT_SUCCESS(Status))
        return Status;
    Captured.MaxPlanes = Packet.MaxPlanes;
    Captured.MaxRGBPlanes = Packet.MaxRGBPlanes;
    Captured.MaxYUVPlanes = Packet.MaxYUVPlanes;
    Captured.OverlayCaps.Value = Packet.OverlayCaps;
    Captured.MaxStretchFactor = Packet.MaxStretchFactor;
    Captured.MaxShrinkFactor = Packet.MaxShrinkFactor;
    return W32kMpoWrite(pData, &Captured, sizeof(Captured));
}

typedef struct _W32K_MPO_PRESENT
{
    D3DKMT_HANDLE hContext;
    ULONG BroadcastContextCount;
    D3DKMT_HANDLE BroadcastContext[D3DDDI_MAX_BROADCAST_CONTEXT];
    D3DDDI_VIDEO_PRESENT_SOURCE_ID VidPnSourceId;
    UINT PresentCount;
    BOOLEAN PresentCountValid;
    BOOLEAN FlipDoNotWait;
    BOOLEAN FlipRestart;
    D3DDDI_FLIPINTERVAL_TYPE FlipInterval;
    BOOLEAN HaveBase;
    D3DKMT_HANDLE hBase;
    RECT BaseSrcRect;
    RECT BaseDstRect;
    RXGK_PRESENT_OVERLAYS Overlays;
} W32K_MPO_PRESENT;

static
NTSTATUS
W32kMpoAddPlane(
    _Inout_ W32K_MPO_PRESENT *Request, _In_ UINT LayerIndex, _In_ D3DKMT_HANDLE hAllocation,
    _In_ const RXGK_PRESENT_OVERLAY *Attributes)
{
    RXGK_PRESENT_OVERLAY *Overlay;

    if (LayerIndex == 0)
    {
        if (Request->HaveBase)
            return STATUS_INVALID_PARAMETER;
        Request->HaveBase = TRUE;
        Request->hBase = hAllocation;
        Request->BaseSrcRect = Attributes->SrcRect;
        Request->BaseDstRect = Attributes->DstRect;
        return STATUS_SUCCESS;
    }
    if (Request->Overlays.OverlayCount == RXGK_PRESENT_MAX_OVERLAYS)
        return STATUS_INVALID_PARAMETER;
    Overlay = &Request->Overlays.Overlays[Request->Overlays.OverlayCount++];
    *Overlay = *Attributes;
    Overlay->hAllocation = hAllocation;
    Overlay->LayerIndex = LayerIndex;
    return STATUS_SUCCESS;
}

/* The compositor presents its whole output with overlay planes above it: the layer 0 plane is that output, and dxgkrnl asks the miniport whether it can show the others before the flip is queued */
static
NTSTATUS
W32kMpoPresent(
    _In_ const W32K_MPO_PRESENT *Request)
{
    D3DKMT_PRESENT Present;
    HWND Window = NULL;
    ULONG Source;

    if (!Request->HaveBase || Request->Overlays.OverlayCount == 0 ||
        Request->VidPnSourceId != 0 ||
        Request->BroadcastContextCount > D3DDDI_MAX_BROADCAST_CONTEXT ||
        !W32kIsCompositorOutputPresent(&Window, &Request->BaseSrcRect, &Request->BaseDstRect, &Source))
    {
        return STATUS_INVALID_PARAMETER;
    }

    RtlZeroMemory(&Present, sizeof(Present));
    Present.hContext = Request->hContext;
    Present.BroadcastContextCount = Request->BroadcastContextCount;
    RtlCopyMemory(Present.BroadcastContext, Request->BroadcastContext,
                  Request->BroadcastContextCount * sizeof(Present.BroadcastContext[0]));
    Present.hWindow = Window;
    Present.hSource = Request->hBase;
    Present.SrcRect = Request->BaseSrcRect;
    Present.DstRect = Request->BaseDstRect;
    Present.FlipInterval = Request->FlipInterval;
    Present.PresentCount = Request->PresentCount;
    Present.Flags.Flip = 1;
    Present.Flags.RestrictVidPnSource = 1;
    Present.Flags.SrcRectValid = 1;
    Present.Flags.DstRectValid = 1;
    Present.Flags.PresentCountValid = Request->PresentCountValid;
    Present.Flags.FlipDoNotWait = Request->FlipDoNotWait;
    Present.Flags.FlipRestart = Request->FlipRestart;
    Present.VidPnSourceId = 0;
    return D3DKMTPresentWithOverlays(&Request->Overlays, &Present);
}

NTSTATUS
APIENTRY
D3DKMTPresentMultiPlaneOverlay(
    _In_ CONST D3DKMT_PRESENT_MULTIPLANE_OVERLAY *pData)
{
    D3DKMT_PRESENT_MULTIPLANE_OVERLAY Captured;
    D3DKMT_MULTIPLANE_OVERLAY Planes[1 + RXGK_PRESENT_MAX_OVERLAYS];
    W32K_MPO_PRESENT Request;
    RXGK_PRESENT_OVERLAY Attributes;
    NTSTATUS Status;
    UINT Index;

    Status = W32kMpoCapture(pData, sizeof(Captured), &Captured);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.PresentPlaneCount < 2 || Captured.PresentPlaneCount > RTL_NUMBER_OF(Planes) ||
        Captured.pPresentPlanes == NULL || Captured.BroadcastContextCount > D3DDDI_MAX_BROADCAST_CONTEXT)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = W32kMpoCapture(Captured.pPresentPlanes, Captured.PresentPlaneCount * sizeof(Planes[0]), Planes);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Request, sizeof(Request));
    for (Index = 0; Index < Captured.PresentPlaneCount; Index++)
    {
        if (!Planes[Index].Enabled)
            continue;
        if (!W32kMpoFromAttributes(&Planes[Index].PlaneAttributes, &Attributes))
            return STATUS_NOT_SUPPORTED;
        Status = W32kMpoAddPlane(&Request, Planes[Index].LayerIndex, Planes[Index].hAllocation, &Attributes);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Request.hContext = Captured.hContext;
    Request.BroadcastContextCount = Captured.BroadcastContextCount;
    RtlCopyMemory(Request.BroadcastContext, Captured.BroadcastContext,
                  Captured.BroadcastContextCount * sizeof(Request.BroadcastContext[0]));
    Request.VidPnSourceId = Captured.VidPnSourceId;
    Request.PresentCount = Captured.PresentCount;
    Request.PresentCountValid = Captured.Flags.PresentCountValid;
    Request.FlipDoNotWait = Captured.Flags.FlipDoNotWait;
    Request.FlipRestart = Captured.Flags.FlipRestart;
    Request.FlipInterval = Captured.FlipInterval;
    return W32kMpoPresent(&Request);
}

NTSTATUS
APIENTRY
D3DKMTPresentMultiPlaneOverlay2(
    _In_ CONST D3DKMT_PRESENT_MULTIPLANE_OVERLAY2 *pData)
{
    D3DKMT_PRESENT_MULTIPLANE_OVERLAY2 Captured;
    D3DKMT_MULTIPLANE_OVERLAY2 Planes[1 + RXGK_PRESENT_MAX_OVERLAYS];
    W32K_MPO_PRESENT Request;
    RXGK_PRESENT_OVERLAY Attributes;
    NTSTATUS Status;
    UINT Index;

    Status = W32kMpoCapture(pData, sizeof(Captured), &Captured);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.PresentPlaneCount < 2 || Captured.PresentPlaneCount > RTL_NUMBER_OF(Planes) ||
        Captured.pPresentPlanes == NULL ||
        Captured.BroadcastContextCount > D3DDDI_MAX_BROADCAST_CONTEXT)
    {
        return STATUS_INVALID_PARAMETER;
    }
    Status = W32kMpoCapture(Captured.pPresentPlanes, Captured.PresentPlaneCount * sizeof(Planes[0]), Planes);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Request, sizeof(Request));
    for (Index = 0; Index < Captured.PresentPlaneCount; Index++)
    {
        if (!Planes[Index].Enabled)
            continue;
        if (!W32kMpoFromAttributes2(&Planes[Index].PlaneAttributes, &Attributes))
            return STATUS_NOT_SUPPORTED;
        Status = W32kMpoAddPlane(&Request, Planes[Index].LayerIndex, Planes[Index].hAllocation, &Attributes);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Request.hContext = Captured.hContext;
    Request.BroadcastContextCount = Captured.BroadcastContextCount;
    RtlCopyMemory(Request.BroadcastContext, Captured.BroadcastContext,
                  Captured.BroadcastContextCount * sizeof(Request.BroadcastContext[0]));
    Request.VidPnSourceId = Captured.VidPnSourceId;
    Request.PresentCount = Captured.PresentCount;
    Request.PresentCountValid = Captured.Flags.PresentCountValid;
    Request.FlipDoNotWait = Captured.Flags.FlipDoNotWait;
    Request.FlipRestart = Captured.Flags.FlipRestart;
    Request.FlipInterval = Captured.FlipInterval;
    return W32kMpoPresent(&Request);
}

/* One allocation per plane and one interval for all planes; a present that asks for flip fences, driver data or a post-composition transform is refused, so the compositor composes instead */
NTSTATUS
APIENTRY
D3DKMTPresentMultiPlaneOverlay3(
    _In_ CONST D3DKMT_PRESENT_MULTIPLANE_OVERLAY3 *pData)
{
    D3DKMT_PRESENT_MULTIPLANE_OVERLAY3 Captured;
    D3DKMT_MULTIPLANE_OVERLAY3 Planes[1 + RXGK_PRESENT_MAX_OVERLAYS];
    D3DKMT_MULTIPLANE_OVERLAY_ATTRIBUTES3 PlaneAttributes;
    D3DKMT_HANDLE Contexts[1 + D3DDDI_MAX_BROADCAST_CONTEXT];
    W32K_MPO_PRESENT Request;
    RXGK_PRESENT_OVERLAY Attributes;
    D3DKMT_HANDLE Allocation;
    PVOID Pointer;
    NTSTATUS Status;
    UINT Index;
    BOOLEAN HaveInterval = FALSE;

    Status = W32kMpoCapture(pData, sizeof(Captured), &Captured);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Captured.PresentPlaneCount < 2 || Captured.PresentPlaneCount > RTL_NUMBER_OF(Planes) ||
        Captured.ppPresentPlanes == NULL ||
        Captured.ContextCount == 0 || Captured.ContextCount > RTL_NUMBER_OF(Contexts) ||
        Captured.pContextList == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (Captured.Flags.FlipStereo || Captured.Flags.FlipStereoTemporaryMono ||
        Captured.Flags.FlipStereoPreferRight || Captured.Flags.FlipDoNotFlip ||
        Captured.Flags.HMD || Captured.Flags.TrueImmediate ||
        Captured.Flags.FromDDisplay || Captured.Flags.IndirectDisplay ||
        Captured.pPostComposition != NULL ||
        (Captured.Flags.HDRMetaDataValid &&
         Captured.HDRMetaDataType != D3DDDI_HDR_METADATA_TYPE_NONE &&
         Captured.HDRMetaDataType != D3DDDI_HDR_METADATA_TYPE_HDR10))
    {
        return STATUS_NOT_SUPPORTED;
    }
    Status = W32kMpoCapture(Captured.pContextList, Captured.ContextCount * sizeof(Contexts[0]), Contexts);
    if (!NT_SUCCESS(Status))
        return Status;

    RtlZeroMemory(&Request, sizeof(Request));
    /* Without the flag the output keeps the HDR metadata it had */
    if (Captured.Flags.HDRMetaDataValid)
    {
        if (Captured.HDRMetaDataType == D3DDDI_HDR_METADATA_TYPE_HDR10)
        {
            if (Captured.HDRMetaDataSize != sizeof(D3DDDI_HDR_METADATA_HDR10) ||
                Captured.pHDRMetaData == NULL)
            {
                return STATUS_INVALID_PARAMETER;
            }
            Status = W32kMpoCapture((PVOID)Captured.pHDRMetaData, sizeof(Request.Overlays.Hdr10), &Request.Overlays.Hdr10);
            if (!NT_SUCCESS(Status))
                return Status;
            Request.Overlays.HdrMetadata = RXGK_PRESENT_HDR_METADATA_HDR10;
        }
        else
        {
            Request.Overlays.HdrMetadata = RXGK_PRESENT_HDR_METADATA_NONE;
        }
    }
    for (Index = 0; Index < Captured.PresentPlaneCount; Index++)
    {
        Status = W32kMpoCapturePointer((VOID *const *)Captured.ppPresentPlanes, Index, &Pointer);
        if (NT_SUCCESS(Status))
            Status = W32kMpoCapture(Pointer, sizeof(Planes[Index]), &Planes[Index]);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    for (Index = 0; Index < Captured.PresentPlaneCount; Index++)
    {
        const D3DKMT_MULTIPLANE_OVERLAY3 *Plane = &Planes[Index];

        if (!Plane->InputFlags.Enabled)
            continue;
        if (Plane->AllocationCount != 1 || Plane->pAllocationList == NULL ||
            Plane->pPlaneAttributes == NULL)
        {
            return STATUS_INVALID_PARAMETER;
        }
        if (Plane->DriverPrivateDataSize != 0 ||
            Plane->hFlipToFence != 0 || Plane->hFlipAwayFence != 0 ||
            (HaveInterval && Plane->FlipInterval != Request.FlipInterval))
        {
            return STATUS_NOT_SUPPORTED;
        }
        Request.FlipInterval = Plane->FlipInterval;
        HaveInterval = TRUE;
        Status = W32kMpoCapture(Plane->pAllocationList, sizeof(Allocation), &Allocation);
        if (NT_SUCCESS(Status))
            Status = W32kMpoCapture(Plane->pPlaneAttributes, sizeof(PlaneAttributes), &PlaneAttributes);
        if (!NT_SUCCESS(Status))
            return Status;
        if (!W32kMpoFromAttributes3(&PlaneAttributes, &Attributes))
            return STATUS_NOT_SUPPORTED;
        Status = W32kMpoAddPlane(&Request, Plane->LayerIndex, Allocation, &Attributes);
        if (!NT_SUCCESS(Status))
            return Status;
    }
    Request.hContext = Contexts[0];
    Request.BroadcastContextCount = Captured.ContextCount - 1;
    RtlCopyMemory(Request.BroadcastContext, &Contexts[1],
                  Request.BroadcastContextCount * sizeof(Request.BroadcastContext[0]));
    Request.VidPnSourceId = Captured.VidPnSourceId;
    Request.PresentCount = Captured.PresentCount;
    Request.PresentCountValid = Captured.PresentCount != 0;
    Request.FlipDoNotWait = Captured.Flags.FlipDoNotWait;
    Request.FlipRestart = Captured.Flags.FlipRestart;
    return W32kMpoPresent(&Request);
}
