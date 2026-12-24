/*
 * PROJECT:     LiberNT WDDM Null/Software GPU Miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Software-emulated WDDM color-pointer plane
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif.ing@outlook.com>
 */

/* INCLUDES ******************************************************************/

#include "softgpu.h"

/* PRIVATE FUNCTIONS *********************************************************/

static ULONG
SoftGpuPointerBlendPixel(
    _In_ ULONG Destination,
    _In_ ULONG Source)
{
    ULONG Alpha = Source >> 24;
    ULONG InverseAlpha;
    ULONG Red;
    ULONG Green;
    ULONG Blue;

    if (Alpha == 0)
        return Destination;
    if (Alpha == 0xFF)
        return 0xFF000000 | (Source & 0x00FFFFFF);

    InverseAlpha = 0xFF - Alpha;
    Red = ((((Source >> 16) & 0xFF) * Alpha) +
           (((Destination >> 16) & 0xFF) * InverseAlpha) + 0x7F) / 0xFF;
    Green = ((((Source >> 8) & 0xFF) * Alpha) +
             (((Destination >> 8) & 0xFF) * InverseAlpha) + 0x7F) / 0xFF;
    Blue = (((Source & 0xFF) * Alpha) +
            ((Destination & 0xFF) * InverseAlpha) + 0x7F) / 0xFF;
    return 0xFF000000 | (Red << 16) | (Green << 8) | Blue;
}

static ULONG
SoftGpuPointerSprite(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ ULONG X,
    _In_ ULONG Y)
{
    ASSERT(X < Device->PointerWidth);
    ASSERT(Y < Device->PointerHeight);
    if (Device->PointerRotation == D3DKMDT_VPPR_ROTATE180)
    {
        X = Device->PointerWidth - 1 - X;
        Y = Device->PointerHeight - 1 - Y;
    }
    return Device->PointerPixels[Y * SOFTGPU_POINTER_MAX_WIDTH + X];
}

static BOOLEAN
SoftGpuPointerClip(
    _In_ PSOFTGPU_DEVICE Device,
    _Out_ PRECT Clipped,
    _Out_ PULONG SourceX,
    _Out_ PULONG SourceY)
{
    LONGLONG Left = (LONGLONG)Device->PointerX - Device->PointerHotX;
    LONGLONG Top = (LONGLONG)Device->PointerY - Device->PointerHotY;
    LONGLONG Right;
    LONGLONG Bottom;
    LONGLONG OriginX;
    LONGLONG OriginY;

    if (Device->PointerRotation == D3DKMDT_VPPR_ROTATE180)
    {
        Left = (LONGLONG)Device->SourceLeft + Device->SourceWidth - Device->PointerSourceX +
               Device->PointerHotX - Device->PointerWidth;
        Top = (LONGLONG)Device->SourceTop + Device->SourceHeight - Device->PointerSourceY +
              Device->PointerHotY - Device->PointerHeight;
    }
    OriginX = Left;
    OriginY = Top;
    Right = Left + Device->PointerWidth;
    Bottom = Top + Device->PointerHeight;

    *SourceX = 0;
    *SourceY = 0;
    Left = max(Left, Device->SourceLeft);
    Top = max(Top, Device->SourceTop);
    Right = min(Right, (LONGLONG)Device->SourceLeft + Device->SourceWidth);
    Bottom = min(Bottom, (LONGLONG)Device->SourceTop + Device->SourceHeight);
    if (Left >= Right || Top >= Bottom)
        return FALSE;

    Clipped->left = (LONG)Left;
    Clipped->top = (LONG)Top;
    Clipped->right = (LONG)Right;
    Clipped->bottom = (LONG)Bottom;
    *SourceX = (ULONG)(Left - OriginX);
    *SourceY = (ULONG)(Top - OriginY);
    return TRUE;
}

/* PUBLIC FUNCTIONS **********************************************************/

VOID
SoftGpuPointerRestoreLocked(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    ULONG Width;
    ULONG Height;
    ULONG X;
    ULONG Y;

    if (!Device->PointerBackingValid)
        return;

    Width = (ULONG)(Device->PointerSavedRect.right - Device->PointerSavedRect.left);
    Height = (ULONG)(Device->PointerSavedRect.bottom - Device->PointerSavedRect.top);
    if (Device->Scanout != NULL && Width <= SOFTGPU_POINTER_MAX_WIDTH &&
        Height <= SOFTGPU_POINTER_MAX_HEIGHT)
    {
        for (Y = 0; Y < Height; ++Y)
        {
            PULONG Destination = (PULONG)((PUCHAR)Device->Scanout +
                ((SIZE_T)(Device->PointerSavedRect.top + (LONG)Y) * Device->ScanoutPitch) +
                ((SIZE_T)Device->PointerSavedRect.left * sizeof(ULONG)));

            for (X = 0; X < Width; ++X)
                Destination[X] = Device->PointerBacking[Y * SOFTGPU_POINTER_MAX_WIDTH + X];
        }
        SoftGpuPlatformScanoutWritten(Device, &Device->PointerSavedRect);
    }
    Device->PointerBackingValid = FALSE;
}

VOID
SoftGpuPointerDrawLocked(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    RECT Clipped;
    ULONG SourceX;
    ULONG SourceY;
    ULONG Width;
    ULONG Height;
    ULONG X;
    ULONG Y;

    if (Device->Scanout == NULL || !Device->ScanoutVisible ||
        Device->PlatformHardwarePointer ||
        !Device->TimingActive || !Device->PointerShapeValid ||
        !Device->PointerVisible ||
        Device->ScanoutPitch == 0 ||
        Device->ScanoutPitch < Device->Width * sizeof(ULONG) ||
        Device->Height > Device->ScanoutSize / Device->ScanoutPitch ||
        !SoftGpuPointerClip(Device, &Clipped, &SourceX, &SourceY))
    {
        return;
    }

    Width = (ULONG)(Clipped.right - Clipped.left);
    Height = (ULONG)(Clipped.bottom - Clipped.top);
    Device->PointerSavedRect = Clipped;
    Device->PointerOriginX = Clipped.left - (LONG)SourceX;
    Device->PointerOriginY = Clipped.top - (LONG)SourceY;
    for (Y = 0; Y < Height; ++Y)
    {
        PULONG Destination = (PULONG)((PUCHAR)Device->Scanout +
            ((SIZE_T)(Clipped.top + (LONG)Y) * Device->ScanoutPitch) +
            ((SIZE_T)Clipped.left * sizeof(ULONG)));

        for (X = 0; X < Width; ++X)
        {
            Device->PointerBacking[Y * SOFTGPU_POINTER_MAX_WIDTH + X] = Destination[X];
            Destination[X] = SoftGpuPointerBlendPixel(Destination[X],
                                                      SoftGpuPointerSprite(Device, SourceX + X, SourceY + Y));
        }
    }
    SoftGpuPlatformScanoutWritten(Device, &Clipped);
    Device->PointerBackingValid = TRUE;
}

VOID
SoftGpuPointerCompositeStage(
    _Inout_ PSOFTGPU_DEVICE Device,
    _Inout_ PULONG Stage,
    _In_ ULONG StageWidth,
    _In_ const RECT *Chunk)
{
    RECT Inter;
    LONG X;
    LONG Y;

    if (!Device->PointerBackingValid)
        return;
    Inter.left = max(Chunk->left, Device->PointerSavedRect.left);
    Inter.top = max(Chunk->top, Device->PointerSavedRect.top);
    Inter.right = min(Chunk->right, Device->PointerSavedRect.right);
    Inter.bottom = min(Chunk->bottom, Device->PointerSavedRect.bottom);
    if (Inter.left >= Inter.right || Inter.top >= Inter.bottom)
        return;
    for (Y = Inter.top; Y < Inter.bottom; ++Y)
    {
        PULONG Row = Stage + (SIZE_T)(Y - Chunk->top) * StageWidth;
        PULONG Backing = &Device->PointerBacking[(Y - Device->PointerSavedRect.top) * SOFTGPU_POINTER_MAX_WIDTH];

        for (X = Inter.left; X < Inter.right; ++X)
        {
            ULONG Pixel = Row[X - Chunk->left];

            Backing[X - Device->PointerSavedRect.left] = Pixel;
            Row[X - Chunk->left] = SoftGpuPointerBlendPixel(
                Pixel,
                SoftGpuPointerSprite(Device,
                                     (ULONG)(X - Device->PointerOriginX),
                                     (ULONG)(Y - Device->PointerOriginY)));
        }
    }
}

static
VOID
SoftGpuPointerStoreShape(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const DXGKARG_SETPOINTERSHAPE *SetPointerShape)
{
    const UCHAR *Pixels = (const UCHAR *)SetPointerShape->pPixels;
    ULONG Y;

    RtlZeroMemory(Device->PointerPixels, sizeof(Device->PointerPixels));
    for (Y = 0; Y < SetPointerShape->Height; ++Y)
    {
        RtlCopyMemory(&Device->PointerPixels[Y * SOFTGPU_POINTER_MAX_WIDTH],
                      Pixels + ((SIZE_T)Y * SetPointerShape->Pitch),
                      SetPointerShape->Width * sizeof(ULONG));
    }
    Device->PointerWidth = SetPointerShape->Width;
    Device->PointerHeight = SetPointerShape->Height;
    Device->PointerHotX = SetPointerShape->XHot;
    Device->PointerHotY = SetPointerShape->YHot;
    Device->PointerShapeValid = TRUE;
    if (++Device->PointerShapeGeneration == 0)
        ++Device->PointerShapeGeneration;
}

VOID
SoftGpuPointerPositionLocked(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ LONG X,
    _In_ LONG Y)
{
    Device->PointerSourceX = X;
    Device->PointerSourceY = Y;
    Device->PointerX = (LONG)min((LONGLONG)X + Device->SourceLeft, MAXLONG);
    Device->PointerY = (LONG)min((LONGLONG)Y + Device->SourceTop, MAXLONG);
}

NTSTATUS
APIENTRY
SoftGpuDdiSetPointerPosition(
    _In_ PVOID MiniportDeviceContext,
    _In_ const DXGKARG_SETPOINTERPOSITION *SetPointerPosition)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        SetPointerPosition == NULL || SetPointerPosition->VidPnSourceId != 0)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (SetPointerPosition->Flags.Procedural || SetPointerPosition->Flags.Reserved)
        return STATUS_INVALID_PARAMETER;

    if (!ExAcquireRundownProtection(&Device->ScanoutRundown))
        return STATUS_DELETE_PENDING;

    Status = KeWaitForSingleObject(&Device->PointerMutex, Executive, KernelMode, FALSE, NULL);
    if (!NT_SUCCESS(Status))
        goto CleanupRundown;

    if (InterlockedCompareExchange(&Device->Stopped, 0, 0) != 0)
    {
        Status = STATUS_DELETE_PENDING;
        goto CleanupMutex;
    }

    if (!Device->PlatformHardwarePointer)
    {
        BOOLEAN Activate = !Device->PointerVisible && SetPointerPosition->Flags.Visible && Device->PointerShapeValid;

        KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
        SoftGpuPointerRestoreLocked(Device);
        SoftGpuPointerPositionLocked(Device, SetPointerPosition->X, SetPointerPosition->Y);
        Device->PointerVisible = SetPointerPosition->Flags.Visible ? TRUE : FALSE;
        SoftGpuPointerDrawLocked(Device);
        KeMemoryBarrier();
        KeReleaseSpinLock(&Device->PointerLock, OldIrql);
        if (Activate && Device->PlatformAcquirePointer)
            Device->PlatformAcquirePointer(Device);
        Status = STATUS_SUCCESS;
        goto CleanupMutex;
    }

    SoftGpuPointerPositionLocked(Device, SetPointerPosition->X, SetPointerPosition->Y);
    Device->PointerVisible = SetPointerPosition->Flags.Visible ? TRUE : FALSE;
    Status = SoftGpuPlatformUpdatePointer(Device);
    if (!NT_SUCCESS(Status))
        goto CleanupMutex;
    KeMemoryBarrier();
    Status = STATUS_SUCCESS;

CleanupMutex:
    KeReleaseMutex(&Device->PointerMutex, FALSE);
CleanupRundown:
    ExReleaseRundownProtection(&Device->ScanoutRundown);
    return Status;
}

NTSTATUS
APIENTRY
SoftGpuDdiSetPointerShape(
    _In_ PVOID MiniportDeviceContext,
    _In_ const DXGKARG_SETPOINTERSHAPE *SetPointerShape)
{
    PSOFTGPU_DEVICE Device = (PSOFTGPU_DEVICE)MiniportDeviceContext;
    KIRQL OldIrql;
    NTSTATUS Status;

    if (Device == NULL || Device->Magic != SOFTGPU_DEVICE_MAGIC ||
        SetPointerShape == NULL || SetPointerShape->VidPnSourceId != 0 ||
        SetPointerShape->Flags.Value != 2 || SetPointerShape->pPixels == NULL ||
        SetPointerShape->Width == 0 || SetPointerShape->Height == 0 ||
        SetPointerShape->Width > SOFTGPU_POINTER_MAX_WIDTH ||
        SetPointerShape->Height > SOFTGPU_POINTER_MAX_HEIGHT ||
        SetPointerShape->Pitch < SetPointerShape->Width * sizeof(ULONG) ||
        SetPointerShape->XHot >= SetPointerShape->Width ||
        SetPointerShape->YHot >= SetPointerShape->Height)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (!ExAcquireRundownProtection(&Device->ScanoutRundown))
        return STATUS_DELETE_PENDING;

    Status = KeWaitForSingleObject(&Device->PointerMutex, Executive, KernelMode, FALSE, NULL);
    if (!NT_SUCCESS(Status))
        goto CleanupRundown;

    if (InterlockedCompareExchange(&Device->Stopped, 0, 0) != 0)
    {
        Status = STATUS_DELETE_PENDING;
        goto CleanupMutex;
    }

    if (!Device->PlatformHardwarePointer)
    {
        KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
        SoftGpuPointerRestoreLocked(Device);
        SoftGpuPointerStoreShape(Device, SetPointerShape);
        SoftGpuPointerDrawLocked(Device);
        KeMemoryBarrier();
        KeReleaseSpinLock(&Device->PointerLock, OldIrql);
        if (Device->PlatformAcquirePointer)
            Device->PlatformAcquirePointer(Device);
        Status = STATUS_SUCCESS;
        goto CleanupMutex;
    }

    SoftGpuPointerStoreShape(Device, SetPointerShape);
    Status = SoftGpuPlatformUpdatePointer(Device);
    if (!NT_SUCCESS(Status))
        goto CleanupMutex;
    KeMemoryBarrier();
    Status = STATUS_SUCCESS;

CleanupMutex:
    KeReleaseMutex(&Device->PointerMutex, FALSE);
CleanupRundown:
    ExReleaseRundownProtection(&Device->ScanoutRundown);
    return Status;
}

NTSTATUS
SoftGpuPointerSetPlatformHardware(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ BOOLEAN Hardware)
{
    KIRQL OldIrql;
    NTSTATUS Status;

    if (Device == NULL || !Device->PlatformSwitchablePointer)
        return STATUS_INVALID_PARAMETER;

    if (!ExAcquireRundownProtection(&Device->ScanoutRundown))
        return STATUS_DELETE_PENDING;

    Status = KeWaitForSingleObject(&Device->PointerMutex, Executive, KernelMode, FALSE, NULL);
    if (!NT_SUCCESS(Status))
        goto CleanupRundown;

    if (InterlockedCompareExchange(&Device->Stopped, 0, 0) != 0)
    {
        Device->PlatformHardwarePointer = Hardware;
        Status = STATUS_SUCCESS;
        goto CleanupMutex;
    }

    KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
    if (Hardware)
    {
        SoftGpuPointerRestoreLocked(Device);
        Device->PlatformHardwarePointer = TRUE;
    }
    else if (Device->PlatformHardwarePointer)
    {
        Device->PlatformHardwarePointer = FALSE;
        SoftGpuPointerDrawLocked(Device);
    }
    KeMemoryBarrier();
    KeReleaseSpinLock(&Device->PointerLock, OldIrql);

    Status = Hardware ? SoftGpuPlatformUpdatePointer(Device) : STATUS_SUCCESS;

CleanupMutex:
    KeReleaseMutex(&Device->PointerMutex, FALSE);
CleanupRundown:
    ExReleaseRundownProtection(&Device->ScanoutRundown);
    return Status;
}
