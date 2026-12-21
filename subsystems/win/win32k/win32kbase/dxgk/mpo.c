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
