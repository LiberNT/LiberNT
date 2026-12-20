/*
 * PROJECT:     LiberNT Tegra display miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tegra 3 display platform provider: firmware scanout, panel backlight and display power
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "softgpu.h"
#include "softgpu_2d_core.h"
#include "tegradc.h"

static const GUID TegradcGuidBrightness =
    { 0xFDE5BBA4, 0xB3F9, 0x46FB, { 0xBD, 0xAA, 0x07, 0x28, 0xCE, 0x31, 0x00, 0xB4 } };
static const GUID TegradcGuidBrightness2 =
    { 0x148A3C98, 0x0ECD, 0x465A, { 0xB6, 0x34, 0xB0, 0x5F, 0x19, 0x5F, 0x77, 0x39 } };

static
VOID
TegradcLock(
    _Inout_ PTEGRADC_CONTEXT Context)
{
    ASSERT(Context->Magic == TEGRADC_MAGIC);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ExAcquireFastMutex(&Context->Lock);
    ASSERT(Context->LockOwner == NULL);
    Context->LockOwner = KeGetCurrentThread();
}

static
VOID
TegradcUnlock(
    _Inout_ PTEGRADC_CONTEXT Context)
{
    ASSERT(Context->LockOwner == KeGetCurrentThread());
    Context->LockOwner = NULL;
    ExReleaseFastMutex(&Context->Lock);
}

static
VOID
TegradcRelease(
    _In_ PTEGRADC_CONTEXT Context)
{
    LONG References = InterlockedDecrement(&Context->References);

    ASSERT(References >= 0);
    if (References == 0)
    {
        ASSERT(Context->Stopped);
        ASSERT(Context->Dc == NULL && Context->Pwm == NULL);
        Context->Magic = 0;
        ExFreePoolWithTag(Context, TEGRADC_TAG);
    }
}

static
VOID
TegradcAcquire(
    _Inout_ PTEGRADC_CONTEXT Context)
{
    LONG References = InterlockedIncrement(&Context->References);

    ASSERT(References > 1);
    UNREFERENCED_PARAMETER(References);
}

static
ULONG
TegradcDutyForLevel(
    _In_ UCHAR Level)
{
    ASSERT(Level <= TEGRADC_BRIGHTNESS_MAX);
    return ((ULONG)Level * TEGRADC_PWM_DUTY_FULL + TEGRADC_BRIGHTNESS_MAX / 2) / TEGRADC_BRIGHTNESS_MAX;
}

static
UCHAR
TegradcLevelForDuty(
    _In_ ULONG Duty)
{
    ULONG Level = (Duty * TEGRADC_BRIGHTNESS_MAX + TEGRADC_PWM_DUTY_FULL / 2) / TEGRADC_PWM_DUTY_FULL;

    return (UCHAR)min(Level, (ULONG)TEGRADC_BRIGHTNESS_MAX);
}

static
BOOLEAN
TegradcHasLevel(
    _In_ PTEGRADC_CONTEXT Context,
    _In_ UCHAR Level)
{
    ULONG Index;

    for (Index = 0; Index < Context->LevelCount; Index++)
    {
        if (Context->Levels[Index] == Level)
            return TRUE;
    }
    return FALSE;
}

static
UCHAR
TegradcNearestLevel(
    _In_ PTEGRADC_CONTEXT Context,
    _In_ UCHAR Wanted)
{
    UCHAR Best = Context->Levels[0];
    ULONG Index, Distance, BestDistance = MAXULONG;

    for (Index = 0; Index < Context->LevelCount; Index++)
    {
        Distance = Context->Levels[Index] > Wanted ? Context->Levels[Index] - Wanted : Wanted - Context->Levels[Index];
        if (Distance < BestDistance)
        {
            Best = Context->Levels[Index];
            BestDistance = Distance;
        }
    }
    return Best;
}

static
VOID
TegradcWriteDutyLocked(
    _Inout_ PTEGRADC_CONTEXT Context,
    _In_ ULONG Duty)
{
    ULONG Csr;

    ASSERT(Context->LockOwner == KeGetCurrentThread());
    ASSERT(Context->BrightnessReady);
    ASSERT(Context->Pwm != NULL);
    ASSERT(Duty <= TEGRADC_PWM_DUTY_FULL);

    Csr = READ_REGISTER_ULONG((PULONG)&Context->Pwm[TEGRADC_PWM_CSR_0]);
    Csr = (Csr & ~TEGRADC_PWM_DUTY_MASK) | (Duty << TEGRADC_PWM_DUTY_SHIFT);
    WRITE_REGISTER_ULONG((PULONG)&Context->Pwm[TEGRADC_PWM_CSR_0], Csr);
    Context->DutyWritten = Duty;
}

static
VOID
TegradcAssertBrightnessLocked(
    _In_ PTEGRADC_CONTEXT Context)
{
    ASSERT(Context->LockOwner == KeGetCurrentThread());
    ASSERT(Context->Level <= TEGRADC_BRIGHTNESS_MAX);
    ASSERT(Context->LevelCount >= 2 && Context->LevelCount <= TEGRADC_BRIGHTNESS_LEVELS);
    ASSERT(TegradcHasLevel(Context, Context->Level));
    ASSERT(!Context->DisplayOff || Context->DutyWritten == 0);
    ASSERT(Context->DisplayOff || Context->DutyWritten == TegradcDutyForLevel(Context->Level));
}

static
NTSTATUS
TegradcBrightnessGetPossible(
    _In_ PVOID Interface,
    _In_ ULONG BufferSize,
    _Out_ PUCHAR LevelCount,
    _Out_writes_bytes_to_(BufferSize, *LevelCount) PUCHAR BrightnessLevels)
{
    PTEGRADC_CONTEXT Context = Interface;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Context->Magic == TEGRADC_MAGIC);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    *LevelCount = 0;
    TegradcLock(Context);
    if (Context->Stopped)
    {
        Status = STATUS_DEVICE_NOT_READY;
    }
    else if (BufferSize < Context->LevelCount)
    {
        Status = STATUS_BUFFER_TOO_SMALL;
    }
    else
    {
        RtlCopyMemory(BrightnessLevels, Context->Levels, Context->LevelCount);
        *LevelCount = Context->LevelCount;
    }
    TegradcUnlock(Context);
    return Status;
}

static
NTSTATUS
TegradcBrightnessSet(
    _In_ PVOID Interface,
    _In_ UCHAR Brightness)
{
    PTEGRADC_CONTEXT Context = Interface;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Context->Magic == TEGRADC_MAGIC);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    TegradcLock(Context);
    if (Context->Stopped)
    {
        Status = STATUS_DEVICE_NOT_READY;
    }
    else if (!TegradcHasLevel(Context, Brightness))
    {
        Status = STATUS_INVALID_PARAMETER;
    }
    else
    {
        Context->Level = Brightness;
        if (!Context->DisplayOff)
            TegradcWriteDutyLocked(Context, TegradcDutyForLevel(Brightness));
        TegradcAssertBrightnessLocked(Context);
    }
    TegradcUnlock(Context);
    return Status;
}

static
NTSTATUS
TegradcBrightnessGet(
    _In_ PVOID Interface,
    _Out_ PUCHAR Brightness)
{
    PTEGRADC_CONTEXT Context = Interface;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(Context->Magic == TEGRADC_MAGIC);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    *Brightness = 0;
    TegradcLock(Context);
    if (Context->Stopped)
        Status = STATUS_DEVICE_NOT_READY;
    else
        *Brightness = Context->Level;
    TegradcUnlock(Context);
    return Status;
}

static
NTSTATUS
TegradcBrightnessGetCaps(
    _In_ PVOID Interface,
    _Out_ DXGK_BRIGHTNESS_CAPS* BrightnessCaps)
{
    UNREFERENCED_PARAMETER(Interface);

    BrightnessCaps->Value = 0;
    return STATUS_SUCCESS;
}

static
NTSTATUS
TegradcBrightnessSetState(
    _In_ PVOID Interface,
    _In_ DXGK_BRIGHTNESS_STATE* BrightnessState)
{
    UNREFERENCED_PARAMETER(Interface);

    return BrightnessState->SmoothBrightness ? STATUS_NOT_SUPPORTED : STATUS_SUCCESS;
}

static
NTSTATUS
TegradcBrightnessSetOptimization(
    _In_ PVOID Interface,
    _In_ DXGK_BACKLIGHT_OPTIMIZATION_LEVEL OptimizationLevel)
{
    UNREFERENCED_PARAMETER(Interface);

    return OptimizationLevel == DxgkBacklightOptimizationDisable ? STATUS_SUCCESS : STATUS_NOT_SUPPORTED;
}

static
NTSTATUS
TegradcBrightnessGetReduction(
    _In_ PVOID Interface,
    _Out_ DXGK_BACKLIGHT_INFO* BacklightInfo)
{
    UNREFERENCED_PARAMETER(Interface);
    UNREFERENCED_PARAMETER(BacklightInfo);

    return STATUS_NOT_SUPPORTED;
}

static
VOID
NTAPI
TegradcInterfaceReference(
    _In_ PVOID Interface)
{
    PTEGRADC_CONTEXT Context = Interface;

    ASSERT(Context->Magic == TEGRADC_MAGIC);
    TegradcAcquire(Context);
}

static
VOID
NTAPI
TegradcInterfaceDereference(
    _In_ PVOID Interface)
{
    PTEGRADC_CONTEXT Context = Interface;

    ASSERT(Context->Magic == TEGRADC_MAGIC);
    TegradcRelease(Context);
}

static
BOOLEAN
TegradcFindMemory(
    _In_ const DXGK_DEVICE_INFO* Information,
    _In_ ULONG Address,
    _In_ ULONG Length)
{
    PCM_PARTIAL_RESOURCE_LIST List;
    ULONG Index;

    if (!Information->TranslatedResourceList || !Information->TranslatedResourceList->Count)
        return FALSE;

    List = &Information->TranslatedResourceList->List[0].PartialResourceList;
    for (Index = 0; Index < List->Count; Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = &List->PartialDescriptors[Index];
        ULONGLONG Start = (ULONGLONG)Descriptor->u.Memory.Start.QuadPart;

        if (Descriptor->Type == CmResourceTypeMemory &&
            Start <= Address &&
            (ULONGLONG)Address + Length <= Start + Descriptor->u.Memory.Length)
        {
            return TRUE;
        }
    }
    return FALSE;
}

static
volatile ULONG*
TegradcMap(
    _In_ const DXGK_DEVICE_INFO* Information,
    _In_ ULONG Address,
    _In_ ULONG Length)
{
    PHYSICAL_ADDRESS Physical;

    if (!TegradcFindMemory(Information, Address, Length))
        return NULL;

    Physical.QuadPart = Address;
    return MmMapIoSpace(Physical, Length, MmNonCached);
}

static
VOID
TegradcCheckWindow(
    _Inout_ PTEGRADC_CONTEXT Context,
    _In_ const DXGK_DISPLAY_INFORMATION* PostDisplayInfo)
{
    TEGRA_DC_WINDOW Window;
    TEGRA_DC_SCANOUT Scanout;

    ASSERT(Context->Dc != NULL);

    TegradcLock(Context);
    TegraDcReadWindowA(Context->Dc, &Window);
    TegradcUnlock(Context);

    Context->WindowChecked = TRUE;
    Context->WindowOurs = TegraDcDecodeWindow(&Window, &Scanout) &&
                          (ULONGLONG)Scanout.Base == (ULONGLONG)PostDisplayInfo->PhysicAddress.QuadPart &&
                          Scanout.Stride == PostDisplayInfo->Pitch &&
                          Scanout.Width == PostDisplayInfo->Width &&
                          Scanout.Height == PostDisplayInfo->Height;
    if (!Context->WindowOurs)
    {
        DPRINT1("TEGRADC: DC A window A is not the firmware scanout %lux%lu pitch %lu at 0x%I64X\n",
                PostDisplayInfo->Width, PostDisplayInfo->Height, PostDisplayInfo->Pitch,
                (ULONGLONG)PostDisplayInfo->PhysicAddress.QuadPart);
    }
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
    DXGK_DEVICE_INFO Information;
    ULONGLONG PostVisibleLength;
    PTEGRADC_CONTEXT Context;
    SIZE_T WorkingSetSize;
    NTSTATUS Status;

    if (Device == NULL || DxgkInterface == NULL || Config == NULL)
        return STATUS_INVALID_PARAMETER;

    RtlZeroMemory(Config, sizeof(*Config));
    Config->Width = SOFTGPU_DEFAULT_WIDTH;
    Config->Height = SOFTGPU_DEFAULT_HEIGHT;
    Config->Format = SOFTGPU_DEFAULT_FORMAT;

    Status = SoftGpuAcquirePostDisplay(DxgkInterface, &PostDisplayInfo, &PostVisibleLength);
    if (!NT_SUCCESS(Status))
        return Status;
    if (PostDisplayInfo.Width != 0)
    {
        Config->Width = PostDisplayInfo.Width;
        Config->Height = PostDisplayInfo.Height;
        Config->Format = PostDisplayInfo.ColorFormat;
        Config->ScanoutPhysicalAddress = PostDisplayInfo.PhysicAddress;
        Config->ScanoutPitch = PostDisplayInfo.Pitch;
        Config->ScanoutSize = PostVisibleLength;
        Config->SystemDisplayDirect = TRUE;
    }

    Status = SoftGpu2dComputeAllocationSlabSize(Config->Width,
                                                Config->Height,
                                                SoftGpuWorkingSurfaceCount(Config->Width, Config->Height),
                                                MAXULONG_PTR,
                                                &WorkingSetSize);
    if (!NT_SUCCESS(Status))
        return Status;
    Config->MinimumAllocationSlabSize = min(WorkingSetSize, SOFTGPU_MAX_ALLOCATION_SLAB_SIZE);

    if (Device->PlatformContext)
        return STATUS_SUCCESS;

    Context = ExAllocatePoolZero(NonPagedPool, sizeof(*Context), TEGRADC_TAG);
    if (!Context)
        return STATUS_SUCCESS;

    Context->Magic = TEGRADC_MAGIC;
    Context->References = 1;
    ExInitializeFastMutex(&Context->Lock);
    RtlCopyMemory(&Context->Dxgk, DxgkInterface, min((SIZE_T)DxgkInterface->Size, sizeof(Context->Dxgk)));

    if (DxgkInterface->DxgkCbGetDeviceInformation &&
        NT_SUCCESS(DxgkInterface->DxgkCbGetDeviceInformation(DxgkInterface->DeviceHandle, &Information)))
    {
        Context->Pwm = TegradcMap(&Information, TEGRADC_PWM_BASE, TEGRADC_PWM_SIZE);
        if (PostDisplayInfo.Width != 0)
            Context->Dc = TegradcMap(&Information, TEGRA_DC_A_BASE, TEGRA_DC_SIZE);
    }
    if (Context->Dc)
        TegradcCheckWindow(Context, &PostDisplayInfo);

    Device->PlatformContext = Context;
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
    UNREFERENCED_PARAMETER(Device);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformStopScanout(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    PTEGRADC_CONTEXT Context;

    if (Device == NULL || Device->PlatformContext == NULL)
        return STATUS_SUCCESS;

    Context = Device->PlatformContext;
    ASSERT(Context->Magic == TEGRADC_MAGIC);

    TegradcLock(Context);
    ASSERT(!Context->Stopped);
    if (Context->BrightnessReady && Context->DisplayOff)
    {
        Context->DisplayOff = FALSE;
        TegradcWriteDutyLocked(Context, TegradcDutyForLevel(Context->Level));
    }
    Context->Stopped = TRUE;
    Context->BrightnessReady = FALSE;
    if (Context->Dc)
    {
        MmUnmapIoSpace((PVOID)Context->Dc, TEGRA_DC_SIZE);
        Context->Dc = NULL;
    }
    if (Context->Pwm)
    {
        MmUnmapIoSpace((PVOID)Context->Pwm, TEGRADC_PWM_SIZE);
        Context->Pwm = NULL;
    }
    Device->PlatformContext = NULL;
    TegradcUnlock(Context);

    TegradcRelease(Context);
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
    _In_ const DXGKARG_PRESENT_DISPLAYONLY* PresentDisplayOnly)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(PresentDisplayOnly);
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
SoftGpuPlatformUpdatePointer(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    UNREFERENCED_PARAMETER(Device);
    return STATUS_NOT_SUPPORTED;
}

VOID
SoftGpuPlatformScanoutWritten(
    _Inout_ PSOFTGPU_DEVICE Device,
    _In_ const RECT* Rect)
{
    UNREFERENCED_PARAMETER(Device);
    UNREFERENCED_PARAMETER(Rect);
}

VOID
SoftGpuPlatformFillNodeMetadata(
    _In_ ULONG NodeOrdinal,
    _Out_ DXGKARG_GETNODEMETADATA* GetNodeMetadata)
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
    if (Device == NULL)
        return;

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
    PTEGRADC_CONTEXT Context;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    if (Device == NULL || Device->PlatformContext == NULL)
        return STATUS_NOT_SUPPORTED;

    Context = Device->PlatformContext;
    ASSERT(Context->Magic == TEGRADC_MAGIC);

    TegradcLock(Context);
    if (Context->Stopped || !Context->BrightnessReady)
    {
        Status = STATUS_NOT_SUPPORTED;
    }
    else if (Context->DisplayOff == On)
    {
        Context->DisplayOff = !On;
        TegradcWriteDutyLocked(Context, On ? TegradcDutyForLevel(Context->Level) : 0);
        TegradcAssertBrightnessLocked(Context);
    }
    TegradcUnlock(Context);
    return Status;
}

NTSTATUS
SoftGpuPlatformQueryDescriptor(
    _In_ PSOFTGPU_DEVICE Device,
    _Inout_ PDXGK_DEVICE_DESCRIPTOR DeviceDescriptor)
{
    ULONG Length;

    if (Device->EdidLength == 0)
        return STATUS_MONITOR_NO_DESCRIPTOR;
    if (DeviceDescriptor->DescriptorOffset >= Device->EdidLength)
        return STATUS_MONITOR_NO_MORE_DESCRIPTOR_DATA;
    if (DeviceDescriptor->DescriptorBuffer == NULL)
        return STATUS_INVALID_PARAMETER;

    Length = min(DeviceDescriptor->DescriptorLength, Device->EdidLength - DeviceDescriptor->DescriptorOffset);
    RtlCopyMemory(DeviceDescriptor->DescriptorBuffer, Device->Edid + DeviceDescriptor->DescriptorOffset, Length);
    DeviceDescriptor->DescriptorLength = Length;
    return STATUS_SUCCESS;
}

static
BOOLEAN
TegradcReadLevels(
    _Inout_ PTEGRADC_CONTEXT Context,
    _In_ ULONG ChildAcpiUid)
{
    ACPI_EVAL_INPUT_BUFFER_COMPLEX Input;
    PACPI_EVAL_OUTPUT_BUFFER Output;
    PACPI_METHOD_ARGUMENT Argument;
    BOOLEAN Present[TEGRADC_BRIGHTNESS_LEVELS] = { FALSE };
    ULONG Index, Count = 0;
    NTSTATUS Status;
    PUCHAR End;

    if (!Context->Dxgk.DxgkCbEvalAcpiMethod)
        return FALSE;

    Output = ExAllocatePoolZero(NonPagedPool, TEGRADC_BCL_OUTPUT_SIZE, TEGRADC_TAG);
    if (!Output)
        return FALSE;

    RtlZeroMemory(&Input, sizeof(Input));
    Input.Signature = DXGK_ACPI_USE_ACPI_UID;
    Input.MethodNameAsUlong = ACPI_METHOD_OUTPUT_BCL;
    Status = Context->Dxgk.DxgkCbEvalAcpiMethod(Context->Dxgk.DeviceHandle,
                                                ChildAcpiUid,
                                                &Input,
                                                sizeof(Input),
                                                Output,
                                                TEGRADC_BCL_OUTPUT_SIZE);
    if (NT_SUCCESS(Status) && Output->Signature == ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE &&
        Output->Length >= FIELD_OFFSET(ACPI_EVAL_OUTPUT_BUFFER, Argument) &&
        Output->Length <= TEGRADC_BCL_OUTPUT_SIZE)
    {
        End = (PUCHAR)Output + Output->Length;
        Argument = Output->Argument;
        for (Index = 0; Index < Output->Count; Index++)
        {
            if ((PUCHAR)Argument + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) > End ||
                (PUCHAR)ACPI_METHOD_NEXT_ARGUMENT(Argument) > End)
            {
                break;
            }
            if (Index >= TEGRADC_BCL_DEFAULTS &&
                Argument->Type == ACPI_METHOD_ARGUMENT_INTEGER &&
                Argument->DataLength >= sizeof(ULONG) &&
                Argument->Argument <= TEGRADC_BRIGHTNESS_MAX)
            {
                Present[Argument->Argument] = TRUE;
            }
            Argument = ACPI_METHOD_NEXT_ARGUMENT(Argument);
        }
    }
    ExFreePoolWithTag(Output, TEGRADC_TAG);

    for (Index = 0; Index < TEGRADC_BRIGHTNESS_LEVELS; Index++)
    {
        if (Present[Index])
            Context->Levels[Count++] = (UCHAR)Index;
    }
    Context->LevelCount = (UCHAR)Count;
    return Count >= 2 && Context->Levels[Count - 1] == TEGRADC_BRIGHTNESS_MAX;
}

VOID
SoftGpuPlatformAdapterStarted(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    PTEGRADC_CONTEXT Context = Device->PlatformContext;
    ULONG Csr, Duty;

    if (!Context)
        return;

    ASSERT(Context->Magic == TEGRADC_MAGIC);

    if (!Context->Pwm)
    {
        DPRINT1("TEGRADC: no PWM resource, no brightness interface\n");
        return;
    }

    TegradcLock(Context);
    Csr = READ_REGISTER_ULONG((PULONG)&Context->Pwm[TEGRADC_PWM_CSR_0]);
    TegradcUnlock(Context);
    DPRINT1("TEGRADC: PWM_CSR_0=%08lX\n", Csr);

    if (Device->ChildOutputTechnology != D3DKMDT_VOT_INTERNAL ||
        !(Csr & TEGRADC_PWM_ENB) ||
        !(Csr & TEGRADC_PWM_DIVIDER_MASK))
    {
        DPRINT1("TEGRADC: no integrated panel with a running PWM, no brightness interface\n");
        return;
    }

    if (!TegradcReadLevels(Context, Device->ChildAcpiUid))
    {
        DPRINT1("TEGRADC: _BCL gives no usable levels, no brightness interface\n");
        return;
    }

    Duty = (Csr & TEGRADC_PWM_DUTY_MASK) >> TEGRADC_PWM_DUTY_SHIFT;

    TegradcLock(Context);
    Context->Level = TegradcNearestLevel(Context, TegradcLevelForDuty(Duty));
    Context->DutyWritten = TegradcDutyForLevel(Context->Level);
    Context->BrightnessReady = TRUE;
    TegradcAssertBrightnessLocked(Context);
    TegradcUnlock(Context);
    DPRINT1("TEGRADC: %u brightness levels, current %u\n", Context->LevelCount, Context->Level);
}

VOID
SoftGpuPlatformAdapterStopping(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    PTEGRADC_CONTEXT Context = Device->PlatformContext;

    if (Context)
        ASSERT(Context->Magic == TEGRADC_MAGIC);
}

VOID
SoftGpuPlatformAdapterRemoved(
    _Inout_ PSOFTGPU_DEVICE Device)
{
    ASSERT(Device->PlatformContext == NULL);
    UNREFERENCED_PARAMETER(Device);
}

NTSTATUS
SoftGpuPlatformQueryInterface(
    _Inout_ PSOFTGPU_DEVICE Device,
    _Inout_ PQUERY_INTERFACE QueryInterface)
{
    PTEGRADC_CONTEXT Context = Device->PlatformContext;
    DXGK_BRIGHTNESS_INTERFACE_2 Interface;
    BOOLEAN Version2;
    SIZE_T Size;

    ASSERT(QueryInterface->DeviceUid == DISPLAY_ADAPTER_HW_ID);

    if (IsEqualGUID(QueryInterface->InterfaceType, &TegradcGuidBrightness2) &&
        QueryInterface->Version == DXGK_BRIGHTNESS_INTERFACE_VERSION_2)
    {
        Version2 = TRUE;
        Size = sizeof(DXGK_BRIGHTNESS_INTERFACE_2);
    }
    else if (IsEqualGUID(QueryInterface->InterfaceType, &TegradcGuidBrightness) &&
             QueryInterface->Version == DXGK_BRIGHTNESS_INTERFACE_VERSION_1)
    {
        Version2 = FALSE;
        Size = sizeof(DXGK_BRIGHTNESS_INTERFACE);
    }
    else
    {
        return STATUS_NOT_SUPPORTED;
    }

    if (!Context)
        return STATUS_NOT_SUPPORTED;
    ASSERT(Context->Magic == TEGRADC_MAGIC);
    if (QueryInterface->Size < Size)
        return STATUS_BUFFER_TOO_SMALL;

    TegradcLock(Context);
    if (Context->Stopped || !Context->BrightnessReady)
    {
        TegradcUnlock(Context);
        return STATUS_NOT_SUPPORTED;
    }
    TegradcAcquire(Context);
    TegradcUnlock(Context);

    RtlZeroMemory(&Interface, sizeof(Interface));
    Interface.Size = (USHORT)Size;
    Interface.Version = Version2 ? DXGK_BRIGHTNESS_INTERFACE_VERSION_2 : DXGK_BRIGHTNESS_INTERFACE_VERSION_1;
    Interface.Context = Context;
    Interface.InterfaceReference = TegradcInterfaceReference;
    Interface.InterfaceDereference = TegradcInterfaceDereference;
    Interface.GetPossibleBrightness = TegradcBrightnessGetPossible;
    Interface.SetBrightness = TegradcBrightnessSet;
    Interface.GetBrightness = TegradcBrightnessGet;
    if (Version2)
    {
        Interface.GetBrightnessCaps = TegradcBrightnessGetCaps;
        Interface.SetBrightnessState = TegradcBrightnessSetState;
        Interface.SetBacklightOptimization = TegradcBrightnessSetOptimization;
        Interface.GetBacklightReduction = TegradcBrightnessGetReduction;
    }
    RtlCopyMemory(QueryInterface->Interface, &Interface, Size);
    return STATUS_SUCCESS;
}
