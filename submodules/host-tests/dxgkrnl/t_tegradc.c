/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Tegra 3 display provider: firmware window cross-check, backlight levels and display power
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/tegradc/tegradc.c"
#include <hostrt.h>

#define SCAN_WIDTH 1366
#define SCAN_HEIGHT 768
#define SCAN_PITCH (SCAN_WIDTH * 4)
#define SCAN_BASE 0xFC400000u
#define PWM_FIRMWARE_CSR 0x8100C0C8u
#define BCL_ENTRIES 103
#define PANEL_UID 0x110

static ULONG DcRegisters[TEGRA_DC_SIZE / sizeof(ULONG)];
static ULONG PwmRegisters[TEGRADC_PWM_SIZE / sizeof(ULONG)];
static ULONG DcMaps, PwmMaps, DcUnmaps, PwmUnmaps;
static BOOLEAN HavePwmResource, HaveDcResource, HavePost;
static DXGK_DISPLAY_INFORMATION Post;
static UCHAR CmStorage[sizeof(CM_RESOURCE_LIST) + 2 * sizeof(CM_PARTIAL_RESOURCE_DESCRIPTOR)];
static SOFTGPU_DEVICE Device;
static SOFTGPU_PLATFORM_CONFIG Config;
static DXGK_INTERFACE Dxgk;
static ULONG BclLevelMin;

ULONG
SoftGpuWorkingSurfaceCount(ULONG Width, ULONG Height)
{
    return 4;
}

NTSTATUS
SoftGpuAcquirePostDisplay(PDXGK_INTERFACE DxgkInterface, PDXGK_DISPLAY_INFORMATION DisplayInfo, PULONGLONG VisibleLength)
{
    RtlZeroMemory(DisplayInfo, sizeof(*DisplayInfo));
    if (HavePost)
    {
        *DisplayInfo = Post;
        *VisibleLength = (ULONGLONG)Post.Pitch * Post.Height;
    }
    else
    {
        *VisibleLength = 0;
    }
    return STATUS_SUCCESS;
}

PVOID NTAPI
MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Size, MEMORY_CACHING_TYPE Cache)
{
    HOST_CHECK(Cache == MmNonCached);
    if (Address.QuadPart == TEGRA_DC_A_BASE && Size == TEGRA_DC_SIZE)
    {
        DcMaps++;
        return DcRegisters;
    }
    if (Address.QuadPart == TEGRADC_PWM_BASE && Size == TEGRADC_PWM_SIZE)
    {
        PwmMaps++;
        return PwmRegisters;
    }
    HOST_CHECK_MSG(FALSE, "unexpected mapping of 0x%llx", (unsigned long long)Address.QuadPart);
    return NULL;
}

VOID NTAPI
MmUnmapIoSpace(PVOID Mapping, SIZE_T Size)
{
    if (Mapping == DcRegisters)
    {
        HOST_CHECK(Size == TEGRA_DC_SIZE);
        DcUnmaps++;
    }
    else if (Mapping == PwmRegisters)
    {
        HOST_CHECK(Size == TEGRADC_PWM_SIZE);
        PwmUnmaps++;
    }
    else
    {
        HOST_CHECK_MSG(FALSE, "unmapping something that was not mapped");
    }
}

static NTSTATUS
APIENTRY
GetDeviceInformation(HANDLE DeviceHandle, PDXGK_DEVICE_INFO Information)
{
    PCM_RESOURCE_LIST List = (PCM_RESOURCE_LIST)CmStorage;
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;

    RtlZeroMemory(CmStorage, sizeof(CmStorage));
    RtlZeroMemory(Information, sizeof(*Information));
    List->Count = 1;
    List->List[0].PartialResourceList.Count = 0;
    Descriptor = List->List[0].PartialResourceList.PartialDescriptors;
    if (HaveDcResource)
    {
        Descriptor->Type = CmResourceTypeMemory;
        Descriptor->u.Memory.Start.QuadPart = 0x50000000;
        Descriptor->u.Memory.Length = 0x04440000;
        Descriptor++;
        List->List[0].PartialResourceList.Count++;
    }
    if (HavePwmResource)
    {
        Descriptor->Type = CmResourceTypeMemory;
        Descriptor->u.Memory.Start.QuadPart = TEGRADC_PWM_BASE;
        Descriptor->u.Memory.Length = TEGRADC_PWM_SIZE;
        List->List[0].PartialResourceList.Count++;
    }
    Information->TranslatedResourceList = List;
    return STATUS_SUCCESS;
}

static NTSTATUS
APIENTRY
EvalAcpiMethod(
    HANDLE DeviceHandle,
    ULONG DeviceUid,
    PACPI_EVAL_INPUT_BUFFER_COMPLEX Input,
    ULONG InputSize,
    PACPI_EVAL_OUTPUT_BUFFER Output,
    ULONG OutputSize)
{
    PACPI_METHOD_ARGUMENT Argument = Output->Argument;
    ULONG Index;

    HOST_CHECK(Input->MethodNameAsUlong == ACPI_METHOD_OUTPUT_BCL);
    HOST_CHECK(Input->Signature == DXGK_ACPI_USE_ACPI_UID);
    if (DeviceUid != PANEL_UID)
        return STATUS_OBJECT_NAME_NOT_FOUND;

    RtlZeroMemory(Output, OutputSize);
    for (Index = 0; Index < BCL_ENTRIES; Index++)
    {
        if ((PUCHAR)ACPI_METHOD_NEXT_ARGUMENT(Argument) > (PUCHAR)Output + OutputSize)
            return STATUS_BUFFER_OVERFLOW;
        ACPI_METHOD_SET_ARGUMENT_INTEGER(Argument, Index < 2 ? 100 : max(Index - 2, BclLevelMin));
        Argument = ACPI_METHOD_NEXT_ARGUMENT(Argument);
    }
    Output->Signature = ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE;
    Output->Length = (ULONG)((PUCHAR)Argument - (PUCHAR)Output);
    Output->Count = BCL_ENTRIES;
    return STATUS_SUCCESS;
}

static VOID
SetFirmwareWindow(VOID)
{
    RtlZeroMemory(DcRegisters, sizeof(DcRegisters));
    DcRegisters[TEGRA_DC_WINDOW_HEADER] = 0x00000001;
    DcRegisters[TEGRA_DC_DISP_ACTIVE] = 0x03000556;
    DcRegisters[TEGRA_DC_WIN_OPTIONS] = TEGRA_DC_WIN_ENABLE;
    DcRegisters[TEGRA_DC_WIN_COLOR_DEPTH] = TEGRA_DC_COLOR_DEPTH_B8G8R8A8;
    DcRegisters[TEGRA_DC_WIN_SIZE] = 0x03000556;
    DcRegisters[TEGRA_DC_WIN_PRESCALED_SIZE] = 0x03001558;
    DcRegisters[TEGRA_DC_WIN_DDA_INCREMENT] = 0x10001000;
    DcRegisters[TEGRA_DC_WIN_LINE_STRIDE] = SCAN_PITCH;
    DcRegisters[TEGRA_DC_WINBUF_START_ADDR] = SCAN_BASE;
}

static VOID
Reset(VOID)
{
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Config, sizeof(Config));
    RtlZeroMemory(&Dxgk, sizeof(Dxgk));
    Dxgk.Size = sizeof(Dxgk);
    Dxgk.DeviceHandle = (HANDLE)1;
    Dxgk.DxgkCbGetDeviceInformation = GetDeviceInformation;
    Dxgk.DxgkCbEvalAcpiMethod = EvalAcpiMethod;
    Device.Magic = SOFTGPU_DEVICE_MAGIC;
    Device.ChildAcpiUid = PANEL_UID;
    Device.ChildOutputTechnology = D3DKMDT_VOT_INTERNAL;

    RtlZeroMemory(&Post, sizeof(Post));
    Post.Width = SCAN_WIDTH;
    Post.Height = SCAN_HEIGHT;
    Post.Pitch = SCAN_PITCH;
    Post.ColorFormat = D3DDDIFMT_X8R8G8B8;
    Post.PhysicAddress.QuadPart = SCAN_BASE;
    HavePost = TRUE;
    HavePwmResource = TRUE;
    HaveDcResource = TRUE;

    SetFirmwareWindow();
    RtlZeroMemory(PwmRegisters, sizeof(PwmRegisters));
    PwmRegisters[0] = PWM_FIRMWARE_CSR;
    DcMaps = PwmMaps = DcUnmaps = PwmUnmaps = 0;
    HostIrql = PASSIVE_LEVEL;
}

static PTEGRADC_CONTEXT
Start(VOID)
{
    Reset();
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    SoftGpuPlatformAdapterStarted(&Device);
    return Device.PlatformContext;
}

static VOID
Stop(VOID)
{
    HOST_CHECK(SoftGpuPlatformStopScanout(&Device) == STATUS_SUCCESS);
    SoftGpuPlatformAdapterRemoved(&Device);
}

static NTSTATUS
QueryBrightness(PQUERY_INTERFACE Query, const GUID *Guid, USHORT Version, PVOID Interface, USHORT Size)
{
    RtlZeroMemory(Query, sizeof(*Query));
    Query->InterfaceType = Guid;
    Query->Version = Version;
    Query->Size = Size;
    Query->Interface = Interface;
    Query->DeviceUid = DISPLAY_ADAPTER_HW_ID;
    return SoftGpuPlatformQueryInterface(&Device, Query);
}

static ULONG
DutyField(VOID)
{
    return (PwmRegisters[0] & TEGRADC_PWM_DUTY_MASK) >> TEGRADC_PWM_DUTY_SHIFT;
}

static VOID
CheckOtherBitsKept(VOID)
{
    HOST_CHECK_MSG((PwmRegisters[0] & ~TEGRADC_PWM_DUTY_MASK) == (PWM_FIRMWARE_CSR & ~TEGRADC_PWM_DUTY_MASK),
                   "the enable bit and the divider stay as the firmware left them: %08lX", PwmRegisters[0]);
}

static VOID
TestStartAdoptsWindow(VOID)
{
    PTEGRADC_CONTEXT Context = Start();

    HOST_CHECK(Context != NULL);
    HOST_CHECK_MSG(Config.Width == SCAN_WIDTH && Config.Height == SCAN_HEIGHT, "the firmware scanout size is the mode");
    HOST_CHECK_MSG(Config.ScanoutPhysicalAddress.QuadPart == SCAN_BASE && Config.ScanoutPitch == SCAN_PITCH, "the firmware scanout is kept");
    HOST_CHECK_MSG(Config.ScanoutSize == (ULONGLONG)SCAN_PITCH * SCAN_HEIGHT, "the scanout covers the visible rows");
    HOST_CHECK_MSG(Config.SystemDisplayDirect && Config.ScanoutShadow == NULL, "the firmware scanout is drawn on directly");
    HOST_CHECK_MSG(Config.MinimumAllocationSlabSize != 0, "a slab size is asked for");
    HOST_CHECK_MSG(Context->WindowChecked && Context->WindowOurs, "window A of the firmware is the scanout");
    HOST_CHECK_MSG(DcRegisters[TEGRA_DC_WINDOW_HEADER] == 0x00000001, "the window select is put back");
    HOST_CHECK_MSG(SoftGpuPlatformStartScanout(&Device) == STATUS_NOT_SUPPORTED, "no scanout is programmed");
    Stop();
    HOST_CHECK_MSG(DcMaps == 1 && DcUnmaps == 1 && PwmMaps == 1 && PwmUnmaps == 1, "every mapping is undone");
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "nothing is left over");
}

static VOID
TestWindowMismatch(VOID)
{
    PTEGRADC_CONTEXT Context;

    Reset();
    DcRegisters[TEGRA_DC_WINBUF_START_ADDR] = SCAN_BASE + 0x1000;
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    Context = Device.PlatformContext;
    HOST_CHECK_MSG(Context->WindowChecked && !Context->WindowOurs, "another base is not ours");
    HOST_CHECK_MSG(Config.ScanoutPhysicalAddress.QuadPart == SCAN_BASE, "the start still uses the firmware handoff");
    Stop();

    Reset();
    DcRegisters[TEGRA_DC_WIN_LINE_STRIDE] = SCAN_PITCH + 64;
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    Context = Device.PlatformContext;
    HOST_CHECK_MSG(!Context->WindowOurs, "another stride is not ours");
    Stop();

    Reset();
    DcRegisters[TEGRA_DC_WIN_OPTIONS] = 0;
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    Context = Device.PlatformContext;
    HOST_CHECK_MSG(!Context->WindowOurs, "a disabled window is not ours");
    Stop();
}

static VOID
TestNoPostDisplay(VOID)
{
    Reset();
    HavePost = FALSE;
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Config.ScanoutPhysicalAddress.QuadPart == 0 && !Config.SystemDisplayDirect, "no firmware scanout starts headless");
    HOST_CHECK_MSG(DcMaps == 0, "the display controller is not touched without a scanout");
    SoftGpuPlatformAdapterStarted(&Device);
    Stop();
}

static VOID
TestLevels(VOID)
{
    PTEGRADC_CONTEXT Context = Start();
    DXGK_BRIGHTNESS_INTERFACE_2 Interface;
    QUERY_INTERFACE Query;
    UCHAR Levels[TEGRADC_BRIGHTNESS_LEVELS + 4], Count = 0xFF, Level;
    ULONG Index;

    HOST_CHECK(Context && Context->BrightnessReady);
    HOST_CHECK_MSG(QueryBrightness(&Query, &TegradcGuidBrightness2, DXGK_BRIGHTNESS_INTERFACE_VERSION_2, &Interface, sizeof(Interface)) == STATUS_SUCCESS,
                   "version 2 is offered");
    HOST_CHECK_MSG(Interface.Size == sizeof(Interface) && Interface.Version == 2 && Interface.Context == Context, "version 2 describes itself");
    HOST_CHECK_MSG(Interface.GetBrightnessCaps && Interface.SetBrightnessState && Interface.SetBacklightOptimization && Interface.GetBacklightReduction,
                   "version 2 has every callback");
    HOST_CHECK_MSG(Interface.GetPossibleBrightness(Interface.Context, 100, &Count, Levels) == STATUS_BUFFER_TOO_SMALL && Count == 0,
                   "a buffer for fewer levels than there are is refused");
    HOST_CHECK(Interface.GetPossibleBrightness(Interface.Context, sizeof(Levels), &Count, Levels) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Count == 101, "levels 0 to 100 come from _BCL");
    for (Index = 0; Index < Count; Index++)
        HOST_CHECK(Levels[Index] == Index);
    HOST_CHECK_MSG(Interface.GetBrightness(Interface.Context, &Level) == STATUS_SUCCESS && Level == 100, "the firmware duty is full");
    HOST_CHECK(Interface.SetBrightness(Interface.Context, 101) == STATUS_INVALID_PARAMETER);
    Interface.InterfaceDereference(Interface.Context);
    Stop();

    BclLevelMin = 10;
    Context = Start();
    HOST_CHECK(QueryBrightness(&Query, &TegradcGuidBrightness2, DXGK_BRIGHTNESS_INTERFACE_VERSION_2, &Interface, sizeof(Interface)) == STATUS_SUCCESS);
    HOST_CHECK(Interface.GetPossibleBrightness(Interface.Context, sizeof(Levels), &Count, Levels) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Count == 91 && Levels[0] == 10 && Levels[90] == 100, "a panel with a floor lists only its own levels");
    HOST_CHECK_MSG(Interface.SetBrightness(Interface.Context, 5) == STATUS_INVALID_PARAMETER, "a level _BCL does not list is refused");
    Interface.InterfaceDereference(Interface.Context);
    Stop();
    BclLevelMin = 0;
}

static VOID
TestDuty(VOID)
{
    static const struct { UCHAR Level; ULONG Duty; } Cases[] = { { 0, 0 }, { 1, 3 }, { 50, 128 }, { 99, 253 }, { 100, 256 } };
    PTEGRADC_CONTEXT Context = Start();
    DXGK_BRIGHTNESS_INTERFACE Interface;
    QUERY_INTERFACE Query;
    UCHAR Level;
    ULONG Index;

    HOST_CHECK(Context && Context->BrightnessReady);
    HOST_CHECK_MSG(QueryBrightness(&Query, &TegradcGuidBrightness, DXGK_BRIGHTNESS_INTERFACE_VERSION_1, &Interface, sizeof(Interface)) == STATUS_SUCCESS,
                   "version 1 is offered");
    HOST_CHECK(Interface.Size == sizeof(Interface) && Interface.Version == 1);
    for (Index = 0; Index < RTL_NUMBER_OF(Cases); Index++)
    {
        HOST_CHECK(Interface.SetBrightness(Interface.Context, Cases[Index].Level) == STATUS_SUCCESS);
        HOST_CHECK_MSG(DutyField() == Cases[Index].Duty, "level %u writes duty %lu, not %lu", Cases[Index].Level, Cases[Index].Duty, DutyField());
        CheckOtherBitsKept();
        HOST_CHECK(Interface.GetBrightness(Interface.Context, &Level) == STATUS_SUCCESS && Level == Cases[Index].Level);
    }
    Interface.InterfaceDereference(Interface.Context);
    Stop();
}

static VOID
TestInitialLevel(VOID)
{
    PTEGRADC_CONTEXT Context;

    Reset();
    PwmRegisters[0] = (PWM_FIRMWARE_CSR & ~TEGRADC_PWM_DUTY_MASK) | (128u << TEGRADC_PWM_DUTY_SHIFT);
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    SoftGpuPlatformAdapterStarted(&Device);
    Context = Device.PlatformContext;
    HOST_CHECK_MSG(Context->BrightnessReady && Context->Level == 50, "half duty is level 50");
    HOST_CHECK_MSG(DutyField() == 128, "starting writes nothing");
    Stop();
}

static VOID
TestDisplayPower(VOID)
{
    PTEGRADC_CONTEXT Context = Start();
    DXGK_BRIGHTNESS_INTERFACE_2 Interface;
    QUERY_INTERFACE Query;
    UCHAR Level;

    HOST_CHECK(QueryBrightness(&Query, &TegradcGuidBrightness2, 2, &Interface, sizeof(Interface)) == STATUS_SUCCESS);
    HOST_CHECK(Interface.SetBrightness(Interface.Context, 37) == STATUS_SUCCESS);
    HOST_CHECK(DutyField() == 95);

    HOST_CHECK_MSG(SoftGpuPlatformSetDisplayPower(&Device, FALSE) == STATUS_SUCCESS, "the display goes off");
    HOST_CHECK_MSG(DutyField() == 0, "off writes duty 0");
    CheckOtherBitsKept();
    HOST_CHECK_MSG(SoftGpuPlatformSetDisplayPower(&Device, FALSE) == STATUS_SUCCESS && DutyField() == 0, "off twice is still off");

    HOST_CHECK(Interface.SetBrightness(Interface.Context, 80) == STATUS_SUCCESS);
    HOST_CHECK_MSG(DutyField() == 0, "a level set while off is only stored");
    HOST_CHECK(Interface.GetBrightness(Interface.Context, &Level) == STATUS_SUCCESS && Level == 80);

    HOST_CHECK_MSG(SoftGpuPlatformSetDisplayPower(&Device, TRUE) == STATUS_SUCCESS, "the display goes on");
    HOST_CHECK_MSG(DutyField() == 205, "on restores the stored level");
    CheckOtherBitsKept();
    HOST_CHECK(SoftGpuPlatformSetDisplayPower(&Device, TRUE) == STATUS_SUCCESS && DutyField() == 205);

    HOST_CHECK(SoftGpuPlatformSetDisplayPower(&Device, FALSE) == STATUS_SUCCESS);
    Interface.InterfaceDereference(Interface.Context);
    Stop();
    HOST_CHECK_MSG(DutyField() == 205, "stopping while off leaves the panel lit");
    CheckOtherBitsKept();
}

static VOID
TestNotOffered(VOID)
{
    DXGK_BRIGHTNESS_INTERFACE_2 Interface;
    QUERY_INTERFACE Query;
    ULONG Before;

    Reset();
    PwmRegisters[0] = PWM_FIRMWARE_CSR & ~TEGRADC_PWM_ENB;
    Before = PwmRegisters[0];
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    SoftGpuPlatformAdapterStarted(&Device);
    HOST_CHECK_MSG(QueryBrightness(&Query, &TegradcGuidBrightness2, 2, &Interface, sizeof(Interface)) == STATUS_NOT_SUPPORTED, "a stopped PWM offers no interface");
    HOST_CHECK_MSG(SoftGpuPlatformSetDisplayPower(&Device, FALSE) == STATUS_NOT_SUPPORTED, "the engine blanks in software instead");
    HOST_CHECK_MSG(PwmRegisters[0] == Before, "nothing is written to the PWM");
    Stop();

    Reset();
    PwmRegisters[0] = PWM_FIRMWARE_CSR & ~TEGRADC_PWM_DIVIDER_MASK;
    Before = PwmRegisters[0];
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    SoftGpuPlatformAdapterStarted(&Device);
    HOST_CHECK_MSG(QueryBrightness(&Query, &TegradcGuidBrightness, 1, &Interface, sizeof(Interface)) == STATUS_NOT_SUPPORTED, "a PWM without divider offers no interface");
    HOST_CHECK(PwmRegisters[0] == Before);
    Stop();

    Reset();
    HavePwmResource = FALSE;
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    SoftGpuPlatformAdapterStarted(&Device);
    HOST_CHECK_MSG(PwmMaps == 0, "a PWM the device does not list is not mapped");
    HOST_CHECK(QueryBrightness(&Query, &TegradcGuidBrightness2, 2, &Interface, sizeof(Interface)) == STATUS_NOT_SUPPORTED);
    HOST_CHECK_MSG(Config.ScanoutPhysicalAddress.QuadPart == SCAN_BASE, "the display still starts");
    Stop();

    Reset();
    Device.ChildOutputTechnology = D3DKMDT_VOT_OTHER;
    Device.ChildAcpiUid = 0;
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    SoftGpuPlatformAdapterStarted(&Device);
    HOST_CHECK_MSG(QueryBrightness(&Query, &TegradcGuidBrightness2, 2, &Interface, sizeof(Interface)) == STATUS_NOT_SUPPORTED, "no panel, no interface");
    Stop();

    Reset();
    Device.ChildAcpiUid = 0x100;
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Dxgk, &Config) == STATUS_SUCCESS);
    SoftGpuPlatformAdapterStarted(&Device);
    HOST_CHECK_MSG(QueryBrightness(&Query, &TegradcGuidBrightness2, 2, &Interface, sizeof(Interface)) == STATUS_NOT_SUPPORTED, "an output without _BCL has no levels");
    Stop();
}

static VOID
TestQueryContract(VOID)
{
    static const GUID Other = { 0x11111111, 0x2222, 0x3333, { 4, 5, 6, 7, 8, 9, 10, 11 } };
    PTEGRADC_CONTEXT Context = Start();
    DXGK_BRIGHTNESS_INTERFACE_2 Interface;
    QUERY_INTERFACE Query;

    HOST_CHECK(QueryBrightness(&Query, &Other, 2, &Interface, sizeof(Interface)) == STATUS_NOT_SUPPORTED);
    HOST_CHECK_MSG(QueryBrightness(&Query, &TegradcGuidBrightness2, 1, &Interface, sizeof(Interface)) == STATUS_NOT_SUPPORTED, "version 2 is not served as version 1");
    HOST_CHECK_MSG(QueryBrightness(&Query, &TegradcGuidBrightness, 2, &Interface, sizeof(Interface)) == STATUS_NOT_SUPPORTED, "version 1 is not served as version 2");
    HOST_CHECK_MSG(QueryBrightness(&Query, &TegradcGuidBrightness2, 2, &Interface, sizeof(Interface) - 1) == STATUS_BUFFER_TOO_SMALL, "a short buffer is refused");
    HOST_CHECK_MSG(Context->References == 1, "a refused query keeps no reference");
    Stop();
}

static VOID
TestReferences(VOID)
{
    PTEGRADC_CONTEXT Context = Start();
    DXGK_BRIGHTNESS_INTERFACE_2 First, Second;
    QUERY_INTERFACE Query;
    UCHAR Level, Count;
    UCHAR Levels[TEGRADC_BRIGHTNESS_LEVELS];
    ULONG Before;

    HOST_CHECK(Context->References == 1);
    HOST_CHECK(QueryBrightness(&Query, &TegradcGuidBrightness2, 2, &First, sizeof(First)) == STATUS_SUCCESS);
    HOST_CHECK(Context->References == 2);
    HOST_CHECK(QueryBrightness(&Query, &TegradcGuidBrightness, 1, &Second, sizeof(DXGK_BRIGHTNESS_INTERFACE)) == STATUS_SUCCESS);
    HOST_CHECK(Context->References == 3);
    First.InterfaceReference(First.Context);
    HOST_CHECK(Context->References == 4);
    First.InterfaceDereference(First.Context);
    First.InterfaceDereference(First.Context);
    HOST_CHECK(Context->References == 2);

    Stop();
    HOST_CHECK_MSG(Context->References == 1 && Context->Stopped, "the driver's own reference is gone, the interface's is not");
    Before = PwmRegisters[0];
    HOST_CHECK_MSG(Second.SetBrightness(Second.Context, 20) == STATUS_DEVICE_NOT_READY, "a stopped driver refuses a level");
    HOST_CHECK_MSG(Second.GetBrightness(Second.Context, &Level) == STATUS_DEVICE_NOT_READY, "a stopped driver refuses a read");
    HOST_CHECK_MSG(Second.GetPossibleBrightness(Second.Context, sizeof(Levels), &Count, Levels) == STATUS_DEVICE_NOT_READY, "a stopped driver lists no levels");
    HOST_CHECK_MSG(PwmRegisters[0] == Before, "a stopped driver writes nothing");
    HOST_CHECK_MSG(HostPoolAllocations != HostPoolFrees, "the context lives while an interface is out");
    Second.InterfaceDereference(Second.Context);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "the last dereference frees the context");
}

int
main(void)
{
    TestStartAdoptsWindow();
    TestWindowMismatch();
    TestNoPostDisplay();
    TestLevels();
    TestDuty();
    TestInitialLevel();
    TestDisplayPower();
    TestNotOffered();
    TestQueryContract();
    TestReferences();
    return HOST_CHECK_DONE();
}
