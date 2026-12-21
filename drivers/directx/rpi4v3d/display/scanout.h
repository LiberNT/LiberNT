/*
 * PROJECT:     LiberNT BCM2711 display
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Manage one fixed, firmware-owned raster under the adapter mutex
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

typedef struct
{
    DXGK_DISPLAY_INFORMATION Mode;
    PUCHAR Pixels;
    SIZE_T Bytes;
    PUCHAR Hidden;
} PI4_SCANOUT;

static NTSTATUS
Pi4CheckDisplay(PDEVICE_OBJECT Pdo, PDXGKRNL_INTERFACE Iface)
{
    DXGK_DEVICE_INFO Info = {0};
    PCM_PARTIAL_RESOURCE_LIST List;
    BOOLEAN Hvs = FALSE, Pv2 = FALSE;
    ULONG I;
    NTSTATUS Status = Iface->DxgkCbGetDeviceInformation(Iface->DeviceHandle, &Info);
    if (!NT_SUCCESS(Status)) return Status;
    if (Info.PhysicalDeviceObject != Pdo || !Info.TranslatedResourceList ||
        Info.TranslatedResourceList->Count != 1) return STATUS_DEVICE_CONFIGURATION_ERROR;
    List = &Info.TranslatedResourceList->List[0].PartialResourceList;
    for (I = 0; I < List->Count; ++I)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR R = &List->PartialDescriptors[I];
        if (R->Type != CmResourceTypeMemory) continue;
        if (R->u.Memory.Start.QuadPart == 0xfe400000 && R->u.Memory.Length == 0x6000) Hvs = TRUE;
        if (R->u.Memory.Start.QuadPart == 0xfe807000 && R->u.Memory.Length == 0x100) Pv2 = TRUE;
    }
    return Hvs && Pv2 ? STATUS_SUCCESS : STATUS_DEVICE_CONFIGURATION_ERROR;
}

static NTSTATUS
Pi4Acquire(PI4_SCANOUT *S, PDEVICE_OBJECT Pdo, PDXGKRNL_INTERFACE Interface, BOOLEAN CheckGpu0)
{
    DXGK_DISPLAY_INFORMATION Mode = {0};
    ULONGLONG Bytes;
    NTSTATUS Status;

    if (S->Pixels) return STATUS_INVALID_DEVICE_STATE;
    Status = CheckGpu0 ? Pi4CheckDisplay(Pdo, Interface) : STATUS_SUCCESS;
    if (!NT_SUCCESS(Status)) return Status;
    Status = Interface->DxgkCbAcquirePostDisplayOwnership(Interface->DeviceHandle, &Mode);
    if (!NT_SUCCESS(Status)) return Status;
    if (!Mode.Width) return STATUS_DEVICE_NOT_READY;
    if (Mode.TargetId != 0 && Mode.TargetId != D3DDDI_ID_UNINITIALIZED) return STATUS_NOT_SUPPORTED;
    if (Mode.ColorFormat != D3DDDIFMT_X8R8G8B8 && Mode.ColorFormat != D3DDDIFMT_A8R8G8B8)
        return STATUS_NOT_SUPPORTED;

    Bytes = (ULONGLONG)Mode.Height * Mode.Pitch;
    if (Mode.Width > Mode.Pitch / 4 || (Mode.Pitch & 3) || !Bytes ||
        Bytes > 64ULL * 1024 * 1024 || Mode.PhysicAddress.QuadPart <= 0 ||
        (Mode.PhysicAddress.QuadPart & 3) ||
        (ULONGLONG)Mode.PhysicAddress.QuadPart > (ULONGLONG)MAXLONGLONG - (Bytes - 1))
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    S->Pixels = MmMapIoSpace(Mode.PhysicAddress, (SIZE_T)Bytes, MmWriteCombined);
    if (!S->Pixels) return STATUS_INSUFFICIENT_RESOURCES;
    Mode.TargetId = 0;
    S->Mode = Mode;
    S->Bytes = (SIZE_T)Bytes;
    return STATUS_SUCCESS;
}

static VOID
Pi4Blank(PI4_SCANOUT *S)
{
    UINT Y;
    NT_ASSERT(S->Pixels && S->Bytes == (SIZE_T)S->Mode.Pitch * S->Mode.Height);
    for (Y = 0; Y < S->Mode.Height; ++Y)
        RtlZeroMemory(S->Pixels + (SIZE_T)Y * S->Mode.Pitch, S->Mode.Width * 4);
    KeMemoryBarrier();
}

static VOID
Pi4Drop(PI4_SCANOUT *S)
{
    if (S->Hidden) ExFreePoolWithTag(S->Hidden, 'bh4P');
    if (S->Pixels)
    {
        KeMemoryBarrier();
        MmUnmapIoSpace(S->Pixels, S->Bytes);
    }
    RtlZeroMemory(S, sizeof(*S));
}

static NTSTATUS
Pi4SetVisible(PI4_SCANOUT *S, BOOLEAN Visible)
{
    UINT Y;
    if (!S->Pixels) return STATUS_DEVICE_NOT_READY;
    if (!!Visible == !S->Hidden) return STATUS_SUCCESS;
    if (!Visible)
    {
        S->Hidden = ExAllocatePoolWithTag(PagedPool, S->Bytes, 'bh4P');
        if (!S->Hidden) return STATUS_INSUFFICIENT_RESOURCES;
    }
    for (Y = 0; Y < S->Mode.Height; ++Y)
    {
        PUCHAR Fb = S->Pixels + (SIZE_T)Y * S->Mode.Pitch;
        PUCHAR Saved = S->Hidden + (SIZE_T)Y * S->Mode.Pitch;
        if (Visible) RtlCopyMemory(Fb, Saved, S->Mode.Width * 4);
        else RtlCopyMemory(Saved, Fb, S->Mode.Width * 4);
    }
    if (Visible)
    {
        KeMemoryBarrier();
        ExFreePoolWithTag(S->Hidden, 'bh4P');
        S->Hidden = NULL;
    }
    else Pi4Blank(S);
    return STATUS_SUCCESS;
}

static NTSTATUS
Pi4Release(PI4_SCANOUT *S, UINT Target, PDXGK_DISPLAY_INFORMATION Info)
{
    RtlZeroMemory(Info, sizeof(*Info));
    if (!S->Pixels) return STATUS_DEVICE_NOT_READY;
    if (Target != 0 && Target != D3DDDI_ID_UNINITIALIZED) return STATUS_NOT_SUPPORTED;
    Pi4Blank(S);
    *Info = S->Mode;
    Pi4Drop(S);
    return STATUS_SUCCESS;
}

static NTSTATUS
Pi4CopyDirty(PI4_SCANOUT *S, const DXGKARG_PRESENT_DISPLAYONLY *P)
{
    UINT I;
    if (!S->Pixels) return STATUS_DEVICE_NOT_READY;
    if (P->VidPnSourceId) return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;
    if (P->Flags.Value || P->BytesPerPixel != 4) return STATUS_NOT_SUPPORTED;
    if (!P->NumDirtyRects && !P->NumMoves) return STATUS_SUCCESS;
    if ((P->NumMoves && !P->pMoves) || (P->NumDirtyRects && !P->pDirtyRect) ||
        !P->pSource || P->Pitch <= 0 ||
        (UINT)P->Pitch / 4 < S->Mode.Width || S->Mode.Height > MAXULONG_PTR / (UINT)P->Pitch ||
        (ULONG_PTR)P->pSource > MAXULONG_PTR - (SIZE_T)P->Pitch * S->Mode.Height)
        return STATUS_INVALID_PARAMETER;

    if (P->NumMoves > ((UINT)-1) - P->NumDirtyRects) return STATUS_INVALID_PARAMETER;
    UINT Count = P->NumMoves + P->NumDirtyRects;
    for (I = 0; I < Count; ++I)
    {
        const RECT *R = I < P->NumMoves ? &P->pMoves[I].DestRect : &P->pDirtyRect[I - P->NumMoves];
        if (R->left < 0 || R->top < 0 || R->right <= R->left || R->bottom <= R->top ||
            (UINT)R->right > S->Mode.Width || (UINT)R->bottom > S->Mode.Height)
            return STATUS_INVALID_PARAMETER;
    }
    for (I = 0; I < Count; ++I)
    {
        const RECT *R = I < P->NumMoves ? &P->pMoves[I].DestRect : &P->pDirtyRect[I - P->NumMoves];
        SIZE_T Left = (SIZE_T)R->left * 4, Width = (SIZE_T)(R->right - R->left) * 4;
        LONG Y;
        for (Y = R->top; Y < R->bottom; ++Y)
            RtlCopyMemory((S->Hidden ? S->Hidden : S->Pixels) + (SIZE_T)Y * S->Mode.Pitch + Left,
                          (PUCHAR)P->pSource + (SIZE_T)Y * P->Pitch + Left, Width);
    }
    KeMemoryBarrier();
    return STATUS_SUCCESS;
}
