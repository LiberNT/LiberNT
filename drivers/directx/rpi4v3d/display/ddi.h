/*
 * PROJECT:     LiberNT BCM2711 display
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Firmware-scanout display DDIs shared by the display-only and full miniports
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */
#pragma once

static VOID Pi4PublishSystem(PI4_DISPLAY *D, PUCHAR Pixels)
{
    KIRQL Old;
    KeAcquireSpinLock(&D->SystemLock, &Old);
    D->SystemPixels = Pixels;
    KeReleaseSpinLock(&D->SystemLock, Old);
}

static BOOLEAN Pi4TrySystem(PI4_DISPLAY *D, KIRQL *Old)
{
    *Old = KeGetCurrentIrql();
    if (*Old < DISPATCH_LEVEL) KeRaiseIrqlToDpcLevel();
    if (KeTryToAcquireSpinLockAtDpcLevel(&D->SystemLock)) return TRUE;
    if (*Old < DISPATCH_LEVEL) KeLowerIrql(*Old);
    return FALSE;
}

static VOID Pi4LeaveSystem(PI4_DISPLAY *D, KIRQL Old)
{
    KeReleaseSpinLockFromDpcLevel(&D->SystemLock);
    if (Old < DISPATCH_LEVEL) KeLowerIrql(Old);
}

static NTSTATUS APIENTRY Pi4SystemEnable(PVOID Context, UINT Target, PDXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS Flags,
                                        PUINT Width, PUINT Height, D3DDDIFORMAT *Format)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    KIRQL Old;
    NTSTATUS Status = STATUS_DEVICE_NOT_READY;
    if (!D || !Width || !Height || !Format || (Target && Target != D3DDDI_ID_UNINITIALIZED))
        return STATUS_INVALID_PARAMETER;
    if (!Pi4TrySystem(D, &Old)) return Status;
    if (D->SystemPixels)
    {
        *Width = D->Scanout.Mode.Width;
        *Height = D->Scanout.Mode.Height;
        *Format = D->Scanout.Mode.ColorFormat;
        Status = STATUS_SUCCESS;
    }
    Pi4LeaveSystem(D, Old);
    return Status;
}

static VOID APIENTRY Pi4SystemWrite(PVOID Context, PVOID Src, UINT W, UINT H, UINT Stride, UINT X, UINT Y)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    KIRQL Old;
    if (!D || !Src || !W || W > Stride / 4 || !Pi4TrySystem(D, &Old)) return;
    if (D->SystemPixels && X < D->Scanout.Mode.Width && Y < D->Scanout.Mode.Height)
    {
        W = min(W, D->Scanout.Mode.Width - X);
        H = min(H, D->Scanout.Mode.Height - Y);
        for (UINT I = 0; I < H; ++I)
            RtlCopyMemory(D->SystemPixels + (SIZE_T)(Y + I) * D->Scanout.Mode.Pitch + X * 4,
                          (PUCHAR)Src + (SIZE_T)I * Stride, W * 4);
        KeMemoryBarrier();
    }
    Pi4LeaveSystem(D, Old);
}

static NTSTATUS APIENTRY Pi4Present(PVOID Context, const DXGKARG_PRESENT_DISPLAYONLY *P)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    NTSTATUS Status;
    if (!D || !P) return STATUS_INVALID_PARAMETER;
    if ((P->NumDirtyRects || P->NumMoves) && (ULONG_PTR)P->pSource < (ULONG_PTR)MmSystemRangeStart)
        return STATUS_INVALID_PARAMETER;
    Pi4Lock(D);
    Status = D->Committed ? Pi4CopyDirty(&D->Scanout, P) : STATUS_DEVICE_NOT_READY;
    KeReleaseMutex(&D->Mutex, FALSE);
    return Status;
}

static NTSTATUS APIENTRY Pi4Visibility(PVOID Context, const DXGKARG_SETVIDPNSOURCEVISIBILITY *V)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    NTSTATUS Status;
    if (!D || !V) return STATUS_INVALID_PARAMETER;
    if (V->VidPnSourceId && V->VidPnSourceId != D3DDDI_ID_ALL)
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE;
    Pi4Lock(D);
    Status = V->Visible && !D->Committed ? STATUS_DEVICE_NOT_READY : Pi4SetVisible(&D->Scanout, V->Visible);
    KeReleaseMutex(&D->Mutex, FALSE);
    return Status;
}

static NTSTATUS APIENTRY Pi4Relations(PVOID Context, PDXGK_CHILD_DESCRIPTOR Child, ULONG Size)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    NTSTATUS Status = STATUS_DEVICE_NOT_READY;
    if (!D || !Child) return STATUS_INVALID_PARAMETER;
    if (Size < sizeof(*Child)) return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(Child, Size);
    Pi4Lock(D);
    if (D->Scanout.Pixels)
    {
        Child->ChildDeviceType = TypeVideoOutput;
        Child->ChildCapabilities.HpdAwareness = HpdAwarenessAlwaysConnected;
        Child->ChildCapabilities.Type.VideoOutput.InterfaceTechnology = D3DKMDT_VOT_OTHER;
        Child->ChildCapabilities.Type.VideoOutput.MonitorOrientationAwareness = D3DKMDT_MOA_NONE;
        Child->AcpiUid = D->Scanout.Mode.AcpiId;
        Child->ChildUid = 0;
        Status = STATUS_SUCCESS;
    }
    KeReleaseMutex(&D->Mutex, FALSE);
    return Status;
}

static NTSTATUS APIENTRY Pi4Child(PVOID Context, PDXGK_CHILD_STATUS Child, BOOLEAN NonDestructive)
{
    PI4_DISPLAY *D = PI4_DISPLAY_OF(Context);
    if (!D || !Child || Child->ChildUid) return STATUS_INVALID_PARAMETER;
    if (Child->Type != StatusConnection) return STATUS_NOT_SUPPORTED;
    Pi4Lock(D);
    Child->HotPlug.Connected = D->Scanout.Pixels != NULL;
    KeReleaseMutex(&D->Mutex, FALSE);
    return STATUS_SUCCESS;
}
