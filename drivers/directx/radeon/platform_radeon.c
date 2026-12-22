/*
 * PROJECT:     LiberNT Radeon WDDM miniport
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     UEFI GOP softgpu_engine platform provider hosting imported Linux radeon core
 * COPYRIGHT:   Copyright 2026 LiberNT Contributors
 */

#include "softgpu.h"
#include "softgpu_2d_core.h"
#include "radeon_wddm.h"

typedef BOOLEAN (NTAPI *PRADEON_GET_GOP_FRAMEBUFFER_INFO)(PSOFTGPU_LOADER_FRAMEBUFFER);
typedef BOOLEAN (NTAPI *PRADEON_HAS_VALID_GOP_FRAMEBUFFER)(VOID);

static PVOID
RadeonGetSystemRoutine(
    _In_ PCWSTR Name)
{
    UNICODE_STRING RoutineName;

    RtlInitUnicodeString(&RoutineName, Name);
    return MmGetSystemRoutineAddress(&RoutineName);
}

static BOOLEAN
RadeonMaskField(
    _In_ ULONG Mask,
    _Out_ PUCHAR Size,
    _Out_ PUCHAR Position)
{
    UCHAR Shift = 0;
    UCHAR Bits = 0;

    *Size = 0;
    *Position = 0;
    if (Mask == 0)
        return FALSE;

    while (!(Mask & 1))
    {
        Mask >>= 1;
        Shift++;
    }
    while (Mask & 1)
    {
        Mask >>= 1;
        Bits++;
    }

    *Size = Bits;
    *Position = Shift;
    return Mask == 0 && Bits <= 16;
}

static VOID
RadeonBuildChannelLut(
    _Inout_ PRADEON_CONTEXT Context,
    _In_ UCHAR RedSize, _In_ UCHAR RedPos,
    _In_ UCHAR GreenSize, _In_ UCHAR GreenPos,
    _In_ UCHAR BlueSize, _In_ UCHAR BluePos)
{
    UCHAR S[3] = { RedSize, GreenSize, BlueSize };
    UCHAR P[3] = { RedPos, GreenPos, BluePos };
    ULONG C, V;

    for (C = 0; C < 3; ++C)
    {
        ULONG MaxVal = (S[C] >= 32) ? MAXULONG : ((1UL << S[C]) - 1UL);
        for (V = 0; V < 256; ++V)
        {
            ULONG Scaled = (S[C] == 0) ? 0 : ((V * MaxVal + 127UL) / 255UL);
            Context->GopChannel[C][V] = Scaled << P[C];
        }
    }
}

static BOOLEAN
RadeonAddScaledMode(
    _Inout_ PSOFTGPU_PLATFORM_CONFIG Config,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _Out_opt_ PULONG OutIndex)
{
    ULONG Index;
    ULONG Pitch;
    SIZE_T SlabSize = 0;

    if (OutIndex)
        *OutIndex = 0;
    if (Width < 640 || Height < 480 ||
        Width > SOFTGPU_MAX_DISPLAY_WIDTH || Height > SOFTGPU_MAX_DISPLAY_HEIGHT ||
        Width > MAXULONG / SOFTGPU_DISPLAY_BYTES_PER_PIXEL)
    {
        return FALSE;
    }

    for (Index = 0; Index < Config->ModeCount; ++Index)
    {
        if (Config->Modes[Index].Width == Width && Config->Modes[Index].Height == Height)
        {
            if (OutIndex)
                *OutIndex = Index;
            return TRUE;
        }
    }
    if (Config->ModeCount >= SOFTGPU_MAX_DISPLAY_MODES)
        return FALSE;

    Pitch = Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
    if (Pitch > SOFTGPU_MAX_DISPLAY_PITCH)
        return FALSE;
    if (!NT_SUCCESS(SoftGpu2dComputeAllocationSlabSize(Width, Height,
                                                       SOFTGPU_2D_WORKING_SURFACE_COUNT,
                                                       SOFTGPU_MAX_ALLOCATION_SLAB_SIZE,
                                                       &SlabSize)))
    {
        return FALSE;
    }

    Index = Config->ModeCount++;
    Config->Modes[Index].Width = Width;
    Config->Modes[Index].Height = Height;
    Config->Modes[Index].Pitch = Pitch;
    Config->Modes[Index].PlatformMode = Index;
    Config->Modes[Index].AllocationSlabSize = SlabSize;
    if (OutIndex)
        *OutIndex = Index;
    return TRUE;
}

static NTSTATUS
RadeonSetShadowMode(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const SOFTGPU_DISPLAY_MODE *Mode)
{
    PRADEON_CONTEXT Context;
    KIRQL OldIrql;
    BOOLEAN HwSwitched = FALSE;
    ULONG NewHwPitch = 0;
    ULONGLONG ClearBytes = 0;

    if (!Device || !Mode || !Device->PlatformContext)
        return STATUS_NOT_SUPPORTED;

    Context = Device->PlatformContext;
    if (!Context->ScanoutShadow || Mode->Width == 0 || Mode->Height == 0 ||
        Mode->Width > SOFTGPU_MAX_DISPLAY_WIDTH || Mode->Height > SOFTGPU_MAX_DISPLAY_HEIGHT ||
        Mode->Width > (MAXULONG / 4UL) - 63UL ||
        Mode->Pitch != Mode->Width * SOFTGPU_DISPLAY_BYTES_PER_PIXEL ||
        (ULONGLONG)Mode->Pitch * Mode->Height > Context->ScanoutShadowSize)
    {
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_SOURCE_MODE;
    }

    if (Context->HwModesetActive && Context->GpuCore && Context->GopVa)
    {
        ULONG HwPitch = RadeonAlignedScanoutPitch(Mode->Width);
        ULONGLONG VisibleBytes = (ULONGLONG)HwPitch * Mode->Height;
        ULONG NewModeGen;

        /* Quiesce direct-VRAM async flips before touching DCE5 CRTC0 mode registers. */
        KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
        Context->DirectScanoutActive = FALSE;
        Context->DirectScanoutOwnerFile = NULL;
        NewModeGen = ++Context->DirectScanoutModeGen;
        KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);
        radeon_glue_cancel_flips(Context->GpuCore, NewModeGen, 0, 0, 0);

        if (VisibleBytes > 0 && VisibleBytes <= Context->GopSize)
        {
            int ModeErr;

            ExAcquireFastMutex(&Context->GpuMutex);
            ModeErr = radeon_glue_set_mode(Context->GpuCore, Mode->Width, Mode->Height, HwPitch, 0);
            ExReleaseFastMutex(&Context->GpuMutex);

            if (ModeErr == 0)
            {
                HwSwitched = TRUE;
                NewHwPitch = HwPitch;
                ClearBytes = VisibleBytes;
            }
            else
            {
                DPRINT1("RADEON: DCE5 mode switch to %lux%lu failed (%d); scaling on %lux%lu scanout\n",
                        Mode->Width, Mode->Height, ModeErr, Context->GopWidth, Context->GopHeight);
            }
        }
    }

    {
        PUCHAR ClearVa = NULL;
        ULONGLONG ClearLimit = 0;

        if (!ExAcquireRundownProtection(&Context->ScanoutRundown))
            return STATUS_DEVICE_NOT_READY;

        KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
        KeAcquireSpinLockAtDpcLevel(&Context->ScanoutStateLock);
        Device->PointerBackingValid = FALSE;
        Context->DirectScanoutActive = FALSE;
        Context->DirectScanoutOwnerFile = NULL;
        Context->ScanoutCommittedValid = FALSE;
        Context->ScanoutCommittedGen++;
        Context->ModeWidth = Mode->Width;
        Context->ModeHeight = Mode->Height;
        if (HwSwitched)
        {
            ULONGLONG CursorOff = 0, SlotStride = 0;
            ULONG SlotCount = 0;

            Context->GopWidth = Mode->Width;
            Context->GopHeight = Mode->Height;
            Context->GopPitch = NewHwPitch;
            Context->GopBytesPerPixel = SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
            Context->GopDirect32 = TRUE;
            RadeonComputeDirectScanoutLayout(Context->GopSize,
                                             NewHwPitch,
                                             Mode->Height,
                                             &CursorOff,
                                             &SlotStride,
                                             &SlotCount);
            Context->DirectScanoutSlotCount = SlotCount;
            Context->DirectScanoutNextSlot = 0;
            Context->DirectScanoutSlotStride = SlotStride;
            Context->CursorVramOffset = CursorOff;
            Context->CursorUploadedGen = 0;
        }
        else
        {
            ULONGLONG Vis = (ULONGLONG)Context->GopPitch * Context->GopHeight;
            ClearBytes = (Vis > 0 && Vis < Context->GopSize) ? Vis : Context->GopSize;
        }
        ClearVa = Context->GopVa;
        ClearLimit = Context->GopSize;
        KeReleaseSpinLockFromDpcLevel(&Context->ScanoutStateLock);
        KeReleaseSpinLock(&Device->PointerLock, OldIrql);

        if (ClearVa && ClearBytes > 0 && ClearBytes <= ClearLimit)
            RtlZeroMemory(ClearVa, (SIZE_T)ClearBytes);

        KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
        Context->ScanoutCommittedValid = FALSE;
        Context->ScanoutCommittedGen++;
        KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);

        ExReleaseRundownProtection(&Context->ScanoutRundown);
    }

    if (HwSwitched && Device->PlatformHardwarePointer)
    {
        if (NT_SUCCESS(KeWaitForSingleObject(&Device->PointerMutex, Executive, KernelMode, FALSE, NULL)))
        {
            (VOID)SoftGpuPlatformUpdatePointer(Device);
            KeReleaseMutex(&Device->PointerMutex, FALSE);
        }
    }

    return STATUS_SUCCESS;
}

static BOOLEAN
RadeonAttachLoaderGopShadow(
    _Inout_ PRADEON_CONTEXT Context,
    _Inout_ PSOFTGPU_PLATFORM_CONFIG Config)
{
    static const struct { ULONG W; ULONG H; } kModes[] = {
        { 800, 600 }, { 1024, 768 }, { 1280, 720 },
        { 1280, 1024 }, { 1366, 768 }, { 1600, 900 }, { 1920, 1080 }
    };
    PRADEON_GET_GOP_FRAMEBUFFER_INFO GetInfo;
    PRADEON_HAS_VALID_GOP_FRAMEBUFFER HasValid;
    SOFTGPU_LOADER_FRAMEBUFFER Fb;
    UCHAR Fields[6];
    ULONG BppBytes, MaskLimit, FbW, FbH, FbPitch, i, NativeIdx = 0, DefaultIdx = 0, DefW, DefH;
    ULONGLONG FbBytes;
    SIZE_T MaxShadow = 0;

    GetInfo = (PRADEON_GET_GOP_FRAMEBUFFER_INFO)RadeonGetSystemRoutine(L"InbvGetGopFrameBufferInfo");
    HasValid = (PRADEON_HAS_VALID_GOP_FRAMEBUFFER)RadeonGetSystemRoutine(L"InbvHasValidGopFrameBuffer");
    RtlZeroMemory(&Fb, sizeof(Fb));
    if (!GetInfo || !HasValid || !HasValid() || !GetInfo(&Fb))
        return FALSE;

    if (Fb.PixelFormat != 16 && Fb.PixelFormat != 24 && Fb.PixelFormat != 32)
        return FALSE;
    BppBytes = Fb.PixelFormat / 8;
    MaskLimit = (BppBytes == 4) ? MAXULONG : ((1UL << Fb.PixelFormat) - 1UL);
    if (!RadeonMaskField(Fb.RedMask, &Fields[0], &Fields[1]) ||
        !RadeonMaskField(Fb.GreenMask, &Fields[2], &Fields[3]) ||
        !RadeonMaskField(Fb.BlueMask, &Fields[4], &Fields[5]) ||
        (Fb.RedMask & (Fb.GreenMask | Fb.BlueMask)) != 0 ||
        (Fb.GreenMask & Fb.BlueMask) != 0 ||
        (Fb.RedMask | Fb.GreenMask | Fb.BlueMask) > MaskLimit ||
        Fb.FrameBufferBase.QuadPart <= 0 ||
        Fb.HorizontalResolution < 640 || Fb.VerticalResolution < 480 ||
        Fb.HorizontalResolution > SOFTGPU_MAX_DISPLAY_WIDTH ||
        Fb.VerticalResolution > SOFTGPU_MAX_DISPLAY_HEIGHT ||
        Fb.PixelsPerScanLine < Fb.HorizontalResolution ||
        Fb.PixelsPerScanLine > SOFTGPU_MAX_DISPLAY_WIDTH ||
        Fb.PixelsPerScanLine > MAXULONG / BppBytes)
    {
        return FALSE;
    }

    FbW = Fb.HorizontalResolution;
    FbH = Fb.VerticalResolution;
    FbPitch = Fb.PixelsPerScanLine * BppBytes;
    FbBytes = (ULONGLONG)FbPitch * FbH;
    if (FbBytes == 0 || FbBytes > Fb.FrameBufferSize || FbBytes > MAXULONG_PTR)
        return FALSE;

    if (Context->ScanoutCommitted)
    {
        ExFreePoolWithTag(Context->ScanoutCommitted, RADEON_TAG);
        Context->ScanoutCommitted = NULL;
    }
    Context->ScanoutCommittedValid = FALSE;
    if (Context->ScanoutShadow)
    {
        ExFreePoolWithTag(Context->ScanoutShadow, RADEON_TAG);
        Context->ScanoutShadow = NULL;
        Context->ScanoutShadowSize = 0;
    }
    if (Context->GopVa && Context->GopSize)
    {
        MmUnmapIoSpace(Context->GopVa, (SIZE_T)Context->GopSize);
        Context->GopVa = NULL;
        Context->GopSize = 0;
    }
    Context->HwModesetActive = FALSE;

    Context->GopVa = MmMapIoSpace(Fb.FrameBufferBase, (SIZE_T)FbBytes, MmWriteCombined);
    if (!Context->GopVa)
        Context->GopVa = MmMapIoSpace(Fb.FrameBufferBase, (SIZE_T)FbBytes, MmNonCached);
    if (!Context->GopVa)
        return FALSE;

    /* Register native GOP mode first, then common scaled modes for user convenience. */
    Config->ModeCount = 0;
    if (!RadeonAddScaledMode(Config, FbW, FbH, &NativeIdx))
    {
        MmUnmapIoSpace(Context->GopVa, (SIZE_T)FbBytes);
        Context->GopVa = NULL;
        Config->ModeCount = 0;
        return FALSE;
    }
    for (i = 0; i < RTL_NUMBER_OF(kModes); ++i)
        (VOID)RadeonAddScaledMode(Config, kModes[i].W, kModes[i].H, NULL);

    /* Prefer 1920x1080 as the default desktop mode (upgraded to native DCE5 32-bpp in RadeonStart). */
    DefaultIdx = NativeIdx;
    for (i = 0; i < Config->ModeCount; ++i)
    {
        if (Config->Modes[i].Width == 1920 && Config->Modes[i].Height == 1080)
        {
            DefaultIdx = i;
            break;
        }
    }
    DefW = Config->Modes[DefaultIdx].Width;
    DefH = Config->Modes[DefaultIdx].Height;

    for (i = 0; i < Config->ModeCount; ++i)
    {
        ULONGLONG Bytes = (ULONGLONG)Config->Modes[i].Pitch * Config->Modes[i].Height;
        if (Bytes <= SOFTGPU_MAX_SURFACE_SIZE && Bytes <= MAXULONG_PTR && (SIZE_T)Bytes > MaxShadow)
            MaxShadow = (SIZE_T)Bytes;
    }
    if (MaxShadow == 0 ||
        (ULONGLONG)DefW * SOFTGPU_DISPLAY_BYTES_PER_PIXEL * DefH > MaxShadow)
    {
        MmUnmapIoSpace(Context->GopVa, (SIZE_T)FbBytes);
        Context->GopVa = NULL;
        Config->ModeCount = 0;
        return FALSE;
    }

    Context->ScanoutShadow = ExAllocatePoolZero(NonPagedPool, MaxShadow, RADEON_TAG);
    if (!Context->ScanoutShadow)
    {
        MmUnmapIoSpace(Context->GopVa, (SIZE_T)FbBytes);
        Context->GopVa = NULL;
        Config->ModeCount = 0;
        return FALSE;
    }
    Context->ScanoutCommitted = ExAllocatePoolZero(NonPagedPool, MaxShadow, RADEON_TAG);
    Context->ScanoutCommittedValid = FALSE;

    Context->GopPhysical = Fb.FrameBufferBase;
    Context->GopWidth = FbW;
    Context->GopHeight = FbH;
    Context->GopPitch = FbPitch;
    Context->GopSize = FbBytes;
    Context->GopBytesPerPixel = BppBytes;
    Context->GopDirect32 = (BppBytes == 4 &&
                            Fb.RedMask == 0x00FF0000 &&
                            Fb.GreenMask == 0x0000FF00 &&
                            Fb.BlueMask == 0x000000FF);
    RadeonBuildChannelLut(Context, Fields[0], Fields[1], Fields[2], Fields[3], Fields[4], Fields[5]);
    Context->ScanoutShadowSize = MaxShadow;
    Context->ModeWidth = DefW;
    Context->ModeHeight = DefH;

    Config->Width = DefW;
    Config->Height = DefH;
    Config->Format = D3DDDIFMT_X8R8G8B8;
    Config->ScanoutPhysicalAddress = Fb.FrameBufferBase;
    Config->ScanoutPitch = DefW * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
    Config->ScanoutSize = Context->ScanoutShadowSize;
    Config->ScanoutShadow = Context->ScanoutShadow;
    Config->CurrentMode = DefaultIdx;
    Config->SetMode = RadeonSetShadowMode;

    DPRINT1("RADEON: attached %lux%lu %lu-bpp loader GOP at 0x%I64x (%08lX/%08lX/%08lX) with %lu modes (preferred %lux%lu)\n",
            FbW, FbH, Fb.PixelFormat, Fb.FrameBufferBase.QuadPart,
            Fb.RedMask, Fb.GreenMask, Fb.BlueMask, Config->ModeCount, DefW, DefH);
    return TRUE;
}

NTSTATUS
SoftGpuPlatformValidatePdo(
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    return PhysicalDeviceObject != NULL ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER;
}

NTSTATUS
SoftGpuPlatformQueryStart(
    _In_ PSOFTGPU_DEVICE Device,
    _In_ PDXGK_INTERFACE DxgkInterface,
    _Out_ PSOFTGPU_PLATFORM_CONFIG Config)
{
    DXGK_DISPLAY_INFORMATION PostDisplayInfo;
    ULONGLONG PostVisibleLength = 0;
    PRADEON_CONTEXT Context;
    SIZE_T WorkingSetSize;
    NTSTATUS Status;

    if (Device == NULL || DxgkInterface == NULL || Config == NULL)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Config, sizeof(*Config));
    Config->Width = SOFTGPU_DEFAULT_WIDTH;
    Config->Height = SOFTGPU_DEFAULT_HEIGHT;
    Config->Format = SOFTGPU_DEFAULT_FORMAT;

    if (!Device->PlatformContext)
    {
        Context = ExAllocatePoolZero(NonPagedPool, sizeof(*Context), RADEON_TAG);
        if (!Context)
            return STATUS_INSUFFICIENT_RESOURCES;
        Context->Device = Device;
        ExInitializeFastMutex(&Context->GpuMutex);
        KeInitializeSpinLock(&Context->ScanoutStateLock);
        KeInitializeSpinLock(&Context->SharedBoLock);
        ExInitializeRundownProtection(&Context->ScanoutRundown);
        ExInitializeRundownProtection(&Context->EscapeRundown);
        RtlCopyMemory(&Context->Dxgk, DxgkInterface, min((SIZE_T)DxgkInterface->Size, sizeof(Context->Dxgk)));
        Device->PlatformContext = Context;
    }
    else
    {
        Context = Device->PlatformContext;
    }

    Status = SoftGpuAcquirePostDisplay(DxgkInterface, &PostDisplayInfo, &PostVisibleLength);
    if (NT_SUCCESS(Status) && PostDisplayInfo.Width != 0)
    {
        Config->Width = PostDisplayInfo.Width;
        Config->Height = PostDisplayInfo.Height;
        Config->Format = PostDisplayInfo.ColorFormat;
        Config->ScanoutPhysicalAddress = PostDisplayInfo.PhysicAddress;
        Config->ScanoutPitch = PostDisplayInfo.Pitch;
        Config->ScanoutSize = PostVisibleLength;

        Context->GopPhysical = Config->ScanoutPhysicalAddress;
        Context->GopPitch = Config->ScanoutPitch;
        Context->GopWidth = Config->Width;
        Context->GopHeight = Config->Height;
        Context->GopSize = Config->ScanoutSize;
        Context->GopBytesPerPixel = 4;
        Context->GopDirect32 = TRUE;
        Context->ModeWidth = Config->Width;
        Context->ModeHeight = Config->Height;
        if (!Context->GopVa && Context->GopPhysical.QuadPart && Context->GopSize)
        {
            Context->GopVa = MmMapIoSpace(Context->GopPhysical, (SIZE_T)Context->GopSize, MmWriteCombined);
            if (!Context->GopVa)
                Context->GopVa = MmMapIoSpace(Context->GopPhysical, (SIZE_T)Context->GopSize, MmNonCached);
        }
    }
    else if (!RadeonAttachLoaderGopShadow(Context, Config))
    {
        DPRINT1("RADEON: no UEFI POST or loader GOP framebuffer; running headless fallback\n");
    }

    Status = SoftGpu2dComputeAllocationSlabSize(Config->Width,
                                                Config->Height,
                                                SOFTGPU_2D_WORKING_SURFACE_COUNT,
                                                MAXULONG_PTR,
                                                &WorkingSetSize);
    if (!NT_SUCCESS(Status))
    {
        RtlZeroMemory(Config, sizeof(*Config));
        return Status;
    }
    Config->MinimumAllocationSlabSize = min(WorkingSetSize, SOFTGPU_MAX_ALLOCATION_SLAB_SIZE);

    if (NT_SUCCESS(SoftGpu2dComputeAllocationSlabSize(max(Config->Width, 1920UL),
                                                      max(Config->Height, 1080UL),
                                                      RADEON_WORKING_SURFACE_CNT,
                                                      MAXULONG_PTR,
                                                      &WorkingSetSize)))
    {
        Config->PreferredAllocationSlabSize = min(WorkingSetSize, SOFTGPU_MAX_ALLOCATION_SLAB_SIZE);
    }

    return STATUS_SUCCESS;
}

ULONG
SoftGpuPlatformDmaBufferPrivateDataSize(VOID)
{
    return 0;
}

ULONG
SoftGpuPlatformDmaBufferSegmentSet(VOID)
{
    return 0;
}

NTSTATUS
SoftGpuPlatformStartScanout(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    PRADEON_CONTEXT Context;
    DXGK_DEVICE_INFO Information;

    if (Device == NULL || Device->PlatformContext == NULL)
        return STATUS_NOT_SUPPORTED;
    Context = Device->PlatformContext;

    if (Context->Dxgk.DxgkCbGetDeviceInformation &&
        NT_SUCCESS(Context->Dxgk.DxgkCbGetDeviceInformation(Context->Dxgk.DeviceHandle, &Information)) &&
        Information.PhysicalDeviceObject)
    {
        NTSTATUS Status = RadeonStart(Context, &Information);
        if (!NT_SUCCESS(Status))
        {
            DPRINT1("RADEON: core bringup returned 0x%08lx; keeping UEFI GOP display active\n", Status);
        }
    }

    /* Always keep softgpu_engine driving UEFI GOP scanout in Phase 1 (never black-screen). */
    return STATUS_NOT_SUPPORTED;
}

static BOOLEAN NTAPI
RadeonStopIrqBarrier(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    return TRUE;
}

NTSTATUS
SoftGpuPlatformStopScanout(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    PRADEON_CONTEXT Context;
    PULONG OldCommitted;
    PULONG OldShadow;
    PUCHAR OldGopVa;
    ULONGLONG OldGopSize;
    KIRQL OldIrql;

    if (Device == NULL || Device->PlatformContext == NULL)
        return STATUS_SUCCESS;
    Context = Device->PlatformContext;
    InterlockedExchange(&Device->ScanoutVBlankAvailable, 0);

    /* Wait for all in-flight escapes, scanout writers, mode clears, and
     * RadeonPresentBlit callers to finish and reject new ones before tearing
     * down GPU core, mappings, and buffers. */
    ExWaitForRundownProtectionRelease(&Context->EscapeRundown);
    ExWaitForRundownProtectionRelease(&Context->ScanoutRundown);

    KeAcquireSpinLock(&Device->PointerLock, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&Context->ScanoutStateLock);
    OldCommitted = Context->ScanoutCommitted;
    Context->ScanoutCommitted = NULL;
    Context->ScanoutCommittedValid = FALSE;
    Context->ScanoutCommittedGen++;
    OldShadow = Context->ScanoutShadow;
    Context->ScanoutShadow = NULL;
    Context->ScanoutShadowSize = 0;
    OldGopVa = Context->GopVa;
    OldGopSize = Context->GopSize;
    Context->GopVa = NULL;
    Context->GopSize = 0;
    Context->HwModesetActive = FALSE;
    Context->DirectScanoutActive = FALSE;
    Context->DirectScanoutOwnerFile = NULL;
    Context->DirectScanoutSlotCount = 0;
    Context->CursorVramOffset = 0;
    Device->PlatformHardwarePointer = FALSE;
    Device->PlatformContext = NULL;
    KeReleaseSpinLockFromDpcLevel(&Context->ScanoutStateLock);
    KeReleaseSpinLock(&Device->PointerLock, OldIrql);

    /* Synchronize with DIRQL ISR and queued DPCs after clearing
     * Device->PlatformContext so no interrupt/DPC handler can still hold
     * Context or Context->GpuCore during RadeonStop() and pool free. */
    if (Context->Dxgk.DxgkCbSynchronizeExecution)
    {
        BOOLEAN SyncRet = FALSE;
        (VOID)Context->Dxgk.DxgkCbSynchronizeExecution(Context->Dxgk.DeviceHandle,
                                                       RadeonStopIrqBarrier,
                                                       NULL,
                                                       0,
                                                       &SyncRet);
    }
    KeFlushQueuedDpcs();

    RadeonStop(Context);
    if (OldCommitted)
        ExFreePoolWithTag(OldCommitted, RADEON_TAG);
    if (OldShadow)
        ExFreePoolWithTag(OldShadow, RADEON_TAG);
    if (OldGopVa && OldGopSize)
        MmUnmapIoSpace(OldGopVa, (SIZE_T)OldGopSize);
    ExFreePoolWithTag(Context, RADEON_TAG);
    return STATUS_SUCCESS;
}

NTSTATUS
SoftGpuPlatformSetPrimary(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ PHYSICAL_ADDRESS PrimaryAddress,
    _In_ ULONG Pitch,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _In_ BOOLEAN Visible)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(PrimaryAddress);
    UNREFERENCED_PARAMETER(Pitch);
    UNREFERENCED_PARAMETER(Width);
    UNREFERENCED_PARAMETER(Height);
    UNREFERENCED_PARAMETER(Visible);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformPresentDisplayOnly(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const DXGKARG_PRESENT_DISPLAYONLY *PresentDisplayOnly)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(PresentDisplayOnly);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformUpdatePointer(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    PRADEON_CONTEXT Context;
    PVOID GpuCore;
    PUCHAR GopVa;
    ULONGLONG GopSize, CursorBase, SlotOff;
    ULONG GopWidth, GopHeight, CursorSlot, UploadedGen, ShapeGen;
    BOOLEAN HwModeset, Visible;
    int FlushHdp = 0;
    KIRQL OldIrql;

    if (Device == NULL || Device->PlatformContext == NULL)
        return STATUS_DEVICE_NOT_READY;
    Context = Device->PlatformContext;

    if (!ExAcquireRundownProtection(&Context->ScanoutRundown))
        return STATUS_DEVICE_NOT_READY;

    KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
    GpuCore = Context->GpuCore;
    GopVa = Context->GopVa;
    GopSize = Context->GopSize;
    GopWidth = Context->GopWidth;
    GopHeight = Context->GopHeight;
    HwModeset = Context->HwModesetActive;
    CursorBase = Context->CursorVramOffset;
    CursorSlot = Context->CursorSlot;
    UploadedGen = Context->CursorUploadedGen;
    KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);

    if (!HwModeset || !GpuCore || !GopVa || CursorBase == 0 ||
        CursorBase > GopSize ||
        (RADEON_CURSOR_SLOT_BYTES * 2ULL) > GopSize - CursorBase)
    {
        ExReleaseRundownProtection(&Context->ScanoutRundown);
        return STATUS_SUCCESS;
    }

    ShapeGen = Device->PointerShapeGeneration;
    Visible = Device->PointerVisible && Device->PointerShapeValid;

    if (Device->PointerShapeValid && ShapeGen != UploadedGen)
    {
        ULONG NewSlot = CursorSlot ^ 1UL;
        SlotOff = CursorBase + (ULONGLONG)NewSlot * RADEON_CURSOR_SLOT_BYTES;
        if (Device->PointerRotation == D3DKMDT_VPPR_ROTATE180)
        {
            ULONG Y, X;
            PULONG Dst = (PULONG)(GopVa + SlotOff);
            for (Y = 0; Y < SOFTGPU_POINTER_MAX_HEIGHT; ++Y)
            {
                for (X = 0; X < SOFTGPU_POINTER_MAX_WIDTH; ++X)
                {
                    if (X < Device->PointerWidth && Y < Device->PointerHeight)
                    {
                        ULONG SrcX = Device->PointerWidth - 1UL - X;
                        ULONG SrcY = Device->PointerHeight - 1UL - Y;
                        Dst[Y * SOFTGPU_POINTER_MAX_WIDTH + X] =
                            Device->PointerPixels[SrcY * SOFTGPU_POINTER_MAX_WIDTH + SrcX];
                    }
                    else
                    {
                        Dst[Y * SOFTGPU_POINTER_MAX_WIDTH + X] = 0;
                    }
                }
            }
        }
        else
        {
            RadeonFastCopy64(GopVa + SlotOff,
                             Device->PointerPixels,
                             RADEON_CURSOR_SLOT_BYTES);
        }
        KeMemoryBarrier();
        {
            volatile ULONG Dummy = *(volatile ULONG *)(GopVa + SlotOff);
            (void)Dummy;
        }
        CursorSlot = NewSlot;
        FlushHdp = 1;

        KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
        Context->CursorSlot = CursorSlot;
        Context->CursorUploadedGen = ShapeGen;
        KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);
    }

    SlotOff = CursorBase + (ULONGLONG)CursorSlot * RADEON_CURSOR_SLOT_BYTES;
    {
        LONG PosX = Device->PointerX;
        LONG PosY = Device->PointerY;
        ULONG HotX = Device->PointerHotX;
        ULONG HotY = Device->PointerHotY;

        if (Device->PointerRotation == D3DKMDT_VPPR_ROTATE180)
        {
            PosX = (LONG)GopWidth - 1L - PosX;
            PosY = (LONG)GopHeight - 1L - PosY;
            if (Device->PointerWidth > 0 && HotX < Device->PointerWidth)
                HotX = Device->PointerWidth - 1UL - HotX;
            if (Device->PointerHeight > 0 && HotY < Device->PointerHeight)
                HotY = Device->PointerHeight - 1UL - HotY;
        }

        radeon_glue_set_cursor(GpuCore,
                               Visible ? 1 : 0,
                               SlotOff,
                               PosX,
                               PosY,
                               HotX,
                               HotY,
                               GopWidth,
                               GopHeight,
                               FlushHdp);
    }

    ExReleaseRundownProtection(&Context->ScanoutRundown);
    return STATUS_SUCCESS;
}

VOID
SoftGpuPlatformScanoutWritten(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const RECT *Rect)
{
    PRADEON_CONTEXT Context;
    const ULONG *Shadow;
    PULONG Committed;
    PUCHAR GopVa;
    ULONGLONG GopSize;
    SIZE_T ShadowSize;
    ULONG SrcW, SrcH, FbW, FbH, GopPitch, GopBpp, Byte;
    BOOLEAN GopDirect32, UseDiff, DirectActive;
    ULONG StartGen;
    LONG Left, Top, Right, Bottom, X, Y;
    KIRQL OldIrql;

    if (!Device || !Rect || !Device->PlatformContext)
        return;

    Context = Device->PlatformContext;
    if (!ExAcquireRundownProtection(&Context->ScanoutRundown))
        return;

    KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
    DirectActive = Context->DirectScanoutActive;
    Shadow = Context->ScanoutShadow;
    Committed = Context->ScanoutCommitted;
    GopVa = Context->GopVa;
    GopSize = Context->GopSize;
    ShadowSize = Context->ScanoutShadowSize;
    SrcW = Context->ModeWidth;
    SrcH = Context->ModeHeight;
    FbW = Context->GopWidth;
    FbH = Context->GopHeight;
    GopPitch = Context->GopPitch;
    GopBpp = Context->GopBytesPerPixel;
    GopDirect32 = Context->GopDirect32;
    UseDiff = (Committed != NULL && Context->ScanoutCommittedValid);
    StartGen = Context->ScanoutCommittedGen;
    KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);

    /* When DWM direct-VRAM DMA scanout owns DCE5 CRTC0, skip CPU PCIe blits from
     * ScanoutShadow so we never stall or overwrite live GPU scanout buffers. */
    if (DirectActive)
        goto Release;

    if (!Shadow || !GopVa ||
        !SrcW || !SrcH || !FbW || !FbH || !GopBpp ||
        (ULONGLONG)GopPitch * FbH > GopSize ||
        (ULONGLONG)SrcW * sizeof(ULONG) * SrcH > ShadowSize)
    {
        goto Release;
    }

    Left = max(Rect->left, 0);
    Top = max(Rect->top, 0);
    Right = min(Rect->right, (LONG)SrcW);
    Bottom = min(Rect->bottom, (LONG)SrcH);
    if (Left >= Right || Top >= Bottom)
        goto Release;

    if (SrcW == FbW && SrcH == FbH)
    {
        if (GopDirect32)
        {
            BOOLEAN FullFrame = (Left == 0 && Top == 0 && Right == (LONG)SrcW && Bottom == (LONG)SrcH);

            for (Y = Top; Y < Bottom; ++Y)
            {
                const ULONG *Src = &Shadow[(SIZE_T)Y * SrcW + (SIZE_T)Left];
                ULONG Count = (ULONG)(Right - Left);
                ULONG Start = 0;
                ULONG End = Count;

                if (UseDiff)
                {
                    PULONG Comm = &Committed[(SIZE_T)Y * SrcW + (SIZE_T)Left];

                    if ((((ULONG_PTR)Src | (ULONG_PTR)Comm) & 7U) == 0)
                    {
                        while (Start + 2 <= Count &&
                               *(const ULONGLONG *)&Src[Start] == *(const ULONGLONG *)&Comm[Start])
                        {
                            Start += 2;
                        }
                    }
                    while (Start < Count && Src[Start] == Comm[Start])
                        ++Start;
                    if (Start >= Count)
                        continue;

                    if ((((ULONG_PTR)Src | (ULONG_PTR)Comm) & 7U) == 0)
                    {
                        if ((End & 1U) != 0 && End > Start && Src[End - 1] == Comm[End - 1])
                            --End;
                        if ((End & 1U) == 0)
                        {
                            while (End >= Start + 2 &&
                                   *(const ULONGLONG *)&Src[End - 2] == *(const ULONGLONG *)&Comm[End - 2])
                            {
                                End -= 2;
                            }
                        }
                    }
                    while (End > Start && Src[End - 1] == Comm[End - 1])
                        --End;

                    {
                        PUCHAR Dst = GopVa + (SIZE_T)Y * GopPitch +
                                     ((SIZE_T)Left + Start) * sizeof(ULONG);
                        SIZE_T SpanBytes = (SIZE_T)(End - Start) * sizeof(ULONG);
                        RadeonFastCopy64(Dst, &Src[Start], SpanBytes);
                        RadeonFastCopy64(&Comm[Start], &Src[Start], SpanBytes);
                    }
                }
                else
                {
                    PUCHAR Dst = GopVa + (SIZE_T)Y * GopPitch +
                                 (SIZE_T)Left * sizeof(ULONG);
                    SIZE_T RowBytes = (SIZE_T)Count * sizeof(ULONG);
                    RadeonFastCopy64(Dst, Src, RowBytes);
                    if (Committed)
                    {
                        PULONG Comm = &Committed[(SIZE_T)Y * SrcW + (SIZE_T)Left];
                        RadeonFastCopy64(Comm, Src, RowBytes);
                    }
                }
            }
            if (!UseDiff && FullFrame && Committed)
            {
                KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
                if (Context->ScanoutCommittedGen == StartGen &&
                    Context->ScanoutCommitted == Committed)
                {
                    Context->ScanoutCommittedValid = TRUE;
                }
                KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);
            }
            goto Release;
        }

        for (Y = Top; Y < Bottom; ++Y)
        {
            const ULONG *Src = &Shadow[(SIZE_T)Y * SrcW + (SIZE_T)Left];
            PUCHAR Dst = GopVa + (SIZE_T)Y * GopPitch +
                         (SIZE_T)Left * GopBpp;
            LONG Count = Right - Left;

            if (GopBpp == sizeof(USHORT))
            {
                PUSHORT Dst16 = (PUSHORT)Dst;
                for (X = 0; X < Count; ++X)
                {
                    ULONG P = Src[X];
                    Dst16[X] = (USHORT)(Context->GopChannel[0][(P >> 16) & 0xFF] |
                                        Context->GopChannel[1][(P >> 8) & 0xFF] |
                                        Context->GopChannel[2][P & 0xFF]);
                }
            }
            else if (GopBpp == sizeof(ULONG))
            {
                PULONG Dst32 = (PULONG)Dst;
                for (X = 0; X < Count; ++X)
                {
                    ULONG P = Src[X];
                    Dst32[X] = Context->GopChannel[0][(P >> 16) & 0xFF] |
                               Context->GopChannel[1][(P >> 8) & 0xFF] |
                               Context->GopChannel[2][P & 0xFF];
                }
            }
            else
            {
                for (X = 0; X < Count; ++X)
                {
                    ULONG P = Src[X];
                    ULONG V = Context->GopChannel[0][(P >> 16) & 0xFF] |
                              Context->GopChannel[1][(P >> 8) & 0xFF] |
                              Context->GopChannel[2][P & 0xFF];
                    for (Byte = 0; Byte < GopBpp; ++Byte)
                        Dst[Byte] = (UCHAR)(V >> (Byte * 8));
                    Dst += GopBpp;
                }
            }
        }
        goto Release;
    }

    {
        LONG DstLeft = (LONG)(((ULONGLONG)Left * FbW) / SrcW);
        LONG DstTop = (LONG)(((ULONGLONG)Top * FbH) / SrcH);
        LONG DstRight = (LONG)((((ULONGLONG)Right * FbW) + SrcW - 1) / SrcW);
        LONG DstBottom = (LONG)((((ULONGLONG)Bottom * FbH) + SrcH - 1) / SrcH);
        BOOLEAN Downscale = (SrcW > FbW || SrcH > FbH);

        if (DstRight > (LONG)FbW) DstRight = (LONG)FbW;
        if (DstBottom > (LONG)FbH) DstBottom = (LONG)FbH;

        for (Y = DstTop; Y < DstBottom; ++Y)
        {
            ULONG SrcY0 = (ULONG)(((ULONGLONG)Y * SrcH) / FbH);
            ULONG SrcY1 = Downscale ? (ULONG)((((ULONGLONG)(Y + 1) * SrcH) - 1) / FbH) : SrcY0;
            const ULONG *Row0, *Row1;
            PUCHAR Dst = GopVa + (SIZE_T)Y * GopPitch +
                         (SIZE_T)DstLeft * GopBpp;

            if (SrcY0 >= SrcH) SrcY0 = SrcH - 1;
            if (SrcY1 >= SrcH) SrcY1 = SrcH - 1;
            Row0 = &Shadow[(SIZE_T)SrcY0 * SrcW];
            Row1 = &Shadow[(SIZE_T)SrcY1 * SrcW];

            for (X = DstLeft; X < DstRight; ++X)
            {
                ULONG SrcX0 = (ULONG)(((ULONGLONG)X * SrcW) / FbW);
                ULONG P;
                if (SrcX0 >= SrcW) SrcX0 = SrcW - 1;
                if (Downscale)
                {
                    ULONG SrcX1 = (ULONG)((((ULONGLONG)(X + 1) * SrcW) - 1) / FbW);
                    ULONG P00, P01, P10, P11, R, G, B;
                    if (SrcX1 >= SrcW) SrcX1 = SrcW - 1;
                    P00 = Row0[SrcX0]; P01 = Row0[SrcX1];
                    P10 = Row1[SrcX0]; P11 = Row1[SrcX1];
                    R = (((P00 >> 16) & 0xFF) + ((P01 >> 16) & 0xFF) +
                         ((P10 >> 16) & 0xFF) + ((P11 >> 16) & 0xFF)) >> 2;
                    G = (((P00 >> 8) & 0xFF) + ((P01 >> 8) & 0xFF) +
                         ((P10 >> 8) & 0xFF) + ((P11 >> 8) & 0xFF)) >> 2;
                    B = ((P00 & 0xFF) + (P01 & 0xFF) +
                         (P10 & 0xFF) + (P11 & 0xFF)) >> 2;
                    P = (R << 16) | (G << 8) | B;
                }
                else
                {
                    P = Row0[SrcX0];
                }

                if (GopDirect32)
                {
                    *(PULONG)Dst = P & 0x00FFFFFFUL;
                    Dst += sizeof(ULONG);
                }
                else if (GopBpp == sizeof(USHORT))
                {
                    *(PUSHORT)Dst = (USHORT)(Context->GopChannel[0][(P >> 16) & 0xFF] |
                                             Context->GopChannel[1][(P >> 8) & 0xFF] |
                                             Context->GopChannel[2][P & 0xFF]);
                    Dst += sizeof(USHORT);
                }
                else if (GopBpp == sizeof(ULONG))
                {
                    *(PULONG)Dst = Context->GopChannel[0][(P >> 16) & 0xFF] |
                                   Context->GopChannel[1][(P >> 8) & 0xFF] |
                                   Context->GopChannel[2][P & 0xFF];
                    Dst += sizeof(ULONG);
                }
                else
                {
                    ULONG V = Context->GopChannel[0][(P >> 16) & 0xFF] |
                              Context->GopChannel[1][(P >> 8) & 0xFF] |
                              Context->GopChannel[2][P & 0xFF];
                    for (Byte = 0; Byte < GopBpp; ++Byte)
                        Dst[Byte] = (UCHAR)(V >> (Byte * 8));
                    Dst += GopBpp;
                }
            }
        }
    }

Release:
    ExReleaseRundownProtection(&Context->ScanoutRundown);
}

VOID
SoftGpuPlatformFillNodeMetadata(
    _In_ ULONG NodeOrdinal,
    _Out_ DXGKARG_GETNODEMETADATA *GetNodeMetadata)
{
    static const WCHAR FriendlyName[] = L"3D";

    UNREFERENCED_PARAMETER(NodeOrdinal);
    GetNodeMetadata->EngineType = DXGK_ENGINE_TYPE_3D;
    RtlCopyMemory(GetNodeMetadata->FriendlyName, FriendlyName, sizeof(FriendlyName));
}

VOID
SoftGpuPlatformInitializeTiming(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    if (Device != NULL)
        InterlockedExchange(&Device->ScanoutVBlankAvailable, 0);
}

BOOLEAN
SoftGpuPlatformWaitForVerticalBlank(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    UNREFERENCED_PARAMETER(Device);
    return FALSE;
}

NTSTATUS
SoftGpuPlatformQueryScanLine(
    _In_ PSOFTGPU_DEVICE Device,
    _Inout_ PDXGKARG_GETSCANLINE GetScanLine)
{
    if (Device == NULL || GetScanLine == NULL || GetScanLine->VidPnTargetId != 0)
        return STATUS_INVALID_PARAMETER;
    return STATUS_NOT_SUPPORTED;
}

MEMORY_CACHING_TYPE
SoftGpuPlatformSegmentCacheType(VOID)
{
    return MmCached;
}

NTSTATUS
SoftGpuPlatformSetDisplayPower(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ BOOLEAN On)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(On);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformQueryDescriptor(
    _In_ PSOFTGPU_DEVICE Device,
    _Inout_ PDXGK_DEVICE_DESCRIPTOR DeviceDescriptor)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(DeviceDescriptor);
    return STATUS_MONITOR_NO_DESCRIPTOR;
}

NTSTATUS
SoftGpuPlatformEscape(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ CONST DXGKARG_ESCAPE *Escape)
{
    PRADEON_CONTEXT Context;

    if (Device == NULL || Escape == NULL)
        return STATUS_NOT_SUPPORTED;
    if (InterlockedCompareExchange(&Device->Stopped, 0, 0) != 0)
        return STATUS_DEVICE_NOT_READY;
    Context = Device->PlatformContext;
    if (Context == NULL)
        return STATUS_NOT_SUPPORTED;
    return RadeonHandleEscape(Context, Escape);
}

VOID
SoftGpuPlatformDestroyDevice(
    _Inout_ PSOFTGPU_KMD_DEVICE KmdDevice)
{
    PRADEON_CONTEXT Context;
    PRADEON_KMD_FILE Client = NULL;

    if (!KmdDevice)
        return;

    Context = (KmdDevice->Adapter != NULL) ? KmdDevice->Adapter->PlatformContext : NULL;
    if (Context && ExAcquireRundownProtection(&Context->EscapeRundown))
    {
        ExAcquireFastMutex(&Context->GpuMutex);
        Client = (PRADEON_KMD_FILE)InterlockedExchangePointer(&KmdDevice->PlatformDevice, NULL);
        ExReleaseFastMutex(&Context->GpuMutex);
        ExReleaseRundownProtection(&Context->EscapeRundown);
    }
    else
    {
        Client = (PRADEON_KMD_FILE)InterlockedExchangePointer(&KmdDevice->PlatformDevice, NULL);
    }

    if (!Client)
        return;

    /* Wait for any in-flight RadeonHandleEscape using this DRM file to finish. */
    ExWaitForRundownProtectionRelease(&Client->Rundown);

    /* Release any out-of-band shared BO consumer attachments owned by this client. */
    if (Context)
        RadeonSharedBoCleanupClient(Context, Client->File);

    /* If the exiting client (e.g. DWM) owned direct VRAM scanout, cleanly restore
     * CRTC0 to base slot 0 and refresh from ScanoutShadow so fallback GDI is visible. */
    if (Context && ExAcquireRundownProtection(&Context->ScanoutRundown))
    {
        BOOLEAN RestoreFallback = FALSE;
        PVOID GpuCore = NULL;
        ULONG NewModeGen = 0, BasePitch = 0, ModeW = 0, ModeH = 0;
        KIRQL OldIrql;

        KeAcquireSpinLock(&Context->ScanoutStateLock, &OldIrql);
        if (Context->DirectScanoutActive && Context->DirectScanoutOwnerFile == Client->File)
        {
            Context->DirectScanoutActive = FALSE;
            Context->DirectScanoutOwnerFile = NULL;
            NewModeGen = ++Context->DirectScanoutModeGen;
            Context->ScanoutCommittedValid = FALSE;
            Context->ScanoutCommittedGen++;
            GpuCore = Context->GpuCore;
            BasePitch = Context->GopPitch;
            ModeW = Context->ModeWidth;
            ModeH = Context->ModeHeight;
            RestoreFallback = TRUE;
        }
        KeReleaseSpinLock(&Context->ScanoutStateLock, OldIrql);

        if (RestoreFallback)
        {
            if (GpuCore)
                radeon_glue_cancel_flips(GpuCore, NewModeGen, 0, 1, BasePitch);
            if (Context->Device && ModeW > 0 && ModeH > 0)
            {
                RECT FullRect = { 0, 0, (LONG)ModeW, (LONG)ModeH };
                SoftGpuPlatformScanoutWritten(Context->Device, &FullRect);
            }
        }
        ExReleaseRundownProtection(&Context->ScanoutRundown);
    }

    radeon_glue_close(Client->File);
    Client->Magic = 0;
    ExFreePoolWithTag(Client, RADEON_TAG);
}

NTSTATUS
SoftGpuPlatformOpenAllocation(
    _Inout_ PSOFTGPU_OPENALLOC OpenAllocation)
{
    UNREFERENCED_PARAMETER(OpenAllocation);
    return STATUS_SUCCESS;
}

VOID
SoftGpuPlatformCloseAllocation(
    _Inout_ PSOFTGPU_OPENALLOC OpenAllocation)
{
    UNREFERENCED_PARAMETER(OpenAllocation);
}

NTSTATUS
SoftGpuPlatformRender(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ PSOFTGPU_KMD_DEVICE KmdDevice,
    _Inout_ PDXGKARG_RENDER Render)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(KmdDevice);
    UNREFERENCED_PARAMETER(Render);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformSubmitCommand(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const DXGKARG_SUBMITCOMMAND *SubmitCommand)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(SubmitCommand);
    return STATUS_NOT_SUPPORTED;
}

BOOLEAN
SoftGpuPlatformInterruptRoutine(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    PRADEON_CONTEXT Context = Device ? Device->PlatformContext : NULL;
    int QueueDpc = 0;
    BOOLEAN Handled;

    if (!Context || !Context->GpuCore)
        return FALSE;
    Handled = radeon_glue_isr(Context->GpuCore, &QueueDpc) != 0;
    if (QueueDpc && Context->Dxgk.DxgkCbQueueDpc)
        Context->Dxgk.DxgkCbQueueDpc(Context->Dxgk.DeviceHandle);
    return Handled;
}

VOID
SoftGpuPlatformDpcRoutine(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    PRADEON_CONTEXT Context = Device ? Device->PlatformContext : NULL;

    if (Context && Context->GpuCore)
        radeon_glue_dpc(Context->GpuCore);
}
