/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Intel driver takes a flip at the interrupt's IRQL, also while it sets a mode and while it stops
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/hdgfx/hdgfx_platform.c"
#define HdgfxScanoutOf DisplayScanoutOf
#include "drivers/directx/hdgfx/hdgfx_display.c"
#include <hostrt.h>

#define DEVICE_IRQL 11
#define WIDTH 1280
#define HEIGHT 800
#define SMALL_WIDTH 1024
#define SMALL_HEIGHT 768
#define PITCH (WIDTH * HDGFX_BYTES_PER_PIXEL)
#define WIDE_PITCH (PITCH + 1024)
#define SMALL_PITCH (SMALL_WIDTH * HDGFX_BYTES_PER_PIXEL)
#define SLAB 0xC80E000ULL
#define SLAB_SIZE 0x2EE0000ULL
#define SLAB_GTT 0xC8FA000UL
#define FRAME 0x400000ULL
#define UNTOUCHED 0xDEAD0000UL

static UCHAR Registers[HDGFX_MMIO_SIZE];
static ULONG Gtt[HDGFX_CURSOR_PAGES];
static HDGFX_ADAPTER Adapter;
static PHDGFX_SCANOUT Scanout;
static HDGFX_ALLOCATION Frame, WideFrame, SmallFrame;
static VOID (*AtCompute)(VOID), (*AtCommit)(VOID), (*AtDisable)(VOID), (*AtDelay)(VOID);
static NTSTATUS HookStatus;
static ULONG CommittedSurface, CommittedStride, HooksRun;

static PULONG Register(ULONG Offset)
{
    return (PULONG)(Registers + Offset);
}

#define SURFACE (*Register(HDGFX_REG(DSP_SURF, 0)))
#define STRIDE (*Register(HDGFX_REG(DSP_STRIDE, 0)))

static VOID RunHook(VOID (**Hook)(VOID))
{
    VOID (*Routine)(VOID) = *Hook;

    *Hook = NULL;
    if (Routine == NULL)
        return;
    HooksRun++;
    Routine();
}

static VOID ReadState(const HDGFX_MMIO *Mmio, HDGFX_DISPLAY_STATE *State)
{
    RtlZeroMemory(State, sizeof(*State));
}

static HDGFX_MODESET_STATUS Compute(const HDGFX_DISPLAY_STATE *Current, const HDGFX_LVDS_MODE *Mode, HDGFX_DISPLAY_STATE *Next)
{
    RtlZeroMemory(Next, sizeof(*Next));
    CommittedSurface = Mode->Surface;
    CommittedStride = Mode->Stride;
    RunHook(&AtCompute);
    return HdgfxModesetSuccess;
}

static HDGFX_MODESET_STATUS Commit(const HDGFX_MMIO *Mmio, const HDGFX_DISPLAY_STATE *Current, const HDGFX_DISPLAY_STATE *Next)
{
    RunHook(&AtCommit);
    HOST_CHECK_MSG(SURFACE == UNTOUCHED && STRIDE == UNTOUCHED, "a flip reached the plane inside a mode set");
    SURFACE = CommittedSurface;
    STRIDE = CommittedStride;
    return HdgfxModesetSuccess;
}

static HDGFX_MODESET_STATUS Disable(const HDGFX_MMIO *Mmio, const HDGFX_DISPLAY_STATE *Current)
{
    RunHook(&AtDisable);
    return HdgfxModesetSuccess;
}

const char *HdgfxModesetStatusName(HDGFX_MODESET_STATUS Status) { return "status"; }
const char *HdgfxCompareLvdsState(const HDGFX_DISPLAY_STATE *Expected, const HDGFX_DISPLAY_STATE *Actual) { return NULL; }
uint32_t HdgfxRefreshMilliHz(const HDGFX_TIMINGS *Timings, uint32_t DotKHz) { return 60000; }
uint32_t HdgfxIlkCursorControl(bool Enable) { return Enable; }

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    PDISPATCHER_HEADER Header = Object;

    if (KeGetCurrentIrql() > APC_LEVEL)
        HostFail("a wait at IRQL %u", KeGetCurrentIrql());
    if (Header->SignalState <= 0)
        HostFail("a wait that never ends");
    Header->SignalState--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI KeDelayExecutionThread(KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Interval)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    RunHook(&AtDelay);
    return STATUS_SUCCESS;
}

VOID NTAPI MmUnmapIoSpace(PVOID Mapping, SIZE_T Length)
{
    HOST_CHECK(Mapping == Gtt || Mapping == Registers);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
}

static const HDGFX_GENERATION Generation =
{
    .ReadDisplayState = ReadState,
    .ComputeLvds = Compute,
    .CommitLvds = Commit,
    .DisableLvds = Disable,
};

static VOID Describe(PHDGFX_ALLOCATION Allocation, ULONG Width, ULONG Height, ULONG Pitch)
{
    Allocation->Magic = HDGFX_ALLOCATION_MAGIC;
    Allocation->Width = Width;
    Allocation->Height = Height;
    Allocation->Pitch = Pitch;
    Allocation->Size = (SIZE_T)Pitch * Height;
}

static VOID Start(VOID)
{
    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(Registers, sizeof(Registers));
    Adapter.Magic = HDGFX_ADAPTER_MAGIC;
    ExInitializeRundownProtection(&Adapter.Rundown);
    Adapter.SlabPhysical.QuadPart = SLAB;
    Scanout = ExAllocatePoolZero(NonPagedPoolNx, sizeof(*Scanout), HDGFX_TAG);
    KeInitializeMutex(&Scanout->OutputLock, 0);
    KeInitializeMutex(&Scanout->Lock, 0);
    Scanout->PlaneLock = &Adapter.PlaneLock;
    Scanout->Registers = Registers;
    Scanout->Generation = &Generation;
    Scanout->PanelPresent = TRUE;
    Scanout->PanelModeCount = 1;
    Scanout->LvdsActive = TRUE;
    Scanout->Width = WIDTH;
    Scanout->Height = HEIGHT;
    Scanout->Pitch = PITCH;
    Scanout->SlabGtt = Gtt;
    Scanout->SlabPhysical = SLAB;
    Scanout->SlabSize = SLAB_SIZE;
    Scanout->SlabAddress = SLAB_GTT;
    Adapter.Scanout = Scanout;
    SURFACE = STRIDE = UNTOUCHED;
    HooksRun = 0;
    HookStatus = STATUS_PENDING;
}

static VOID CheckIdle(VOID)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    HOST_CHECK(KeReadStateMutex(&Scanout->Lock) == 1);
    HOST_CHECK(Adapter.PlaneLock == 0);
    HOST_CHECK(Adapter.Rundown.Count == 0);
}

static NTSTATUS Flip(KIRQL Irql, PHDGFX_ALLOCATION Allocation, ULONGLONG Offset)
{
    DXGKARG_SETVIDPNSOURCEADDRESS Args;
    KIRQL Old = KeGetCurrentIrql();
    NTSTATUS Status;

    RtlZeroMemory(&Args, sizeof(Args));
    Args.PrimarySegment = HDGFX_SLAB_SEGMENT_ID;
    Args.PrimaryAddress.QuadPart = SLAB + Offset;
    Args.hAllocation = Allocation;
    Args.Flags.FlipImmediate = 1;
    HostIrql = Irql;
    Status = HdgfxDdiSetVidPnSourceAddress(&Adapter, &Args);
    HOST_CHECK_MSG(KeGetCurrentIrql() == Irql, "the flip leaves IRQL %u", KeGetCurrentIrql());
    HostIrql = Old;
    return Status;
}

static VOID FlipFrame(VOID) { HookStatus = Flip(DEVICE_IRQL, &Frame, FRAME); }
static VOID FlipWideFrame(VOID) { HookStatus = Flip(DEVICE_IRQL, &WideFrame, FRAME); }
static VOID FlipSmallFrame(VOID) { HookStatus = Flip(DEVICE_IRQL, &SmallFrame, FRAME); }

static NTSTATUS SetMode(ULONG Width, ULONG Height)
{
    HDGFX_MODE Mode = { 0 };

    Mode.Width = Width;
    Mode.Height = Height;
    Mode.Pitch = Width * HDGFX_BYTES_PER_PIXEL;
    return HdgfxSetOutputs(Scanout, &Mode, TRUE, FALSE);
}

static VOID TestFlip(KIRQL Irql)
{
    Start();
    HOST_CHECK_MSG(Flip(Irql, &Frame, FRAME) == STATUS_SUCCESS, "no flip at IRQL %u", Irql);
    HOST_CHECK(SURFACE == SLAB_GTT + FRAME && STRIDE == PITCH);
    HOST_CHECK(Adapter.PrimaryAddress == SLAB + FRAME);
    CheckIdle();
    HOST_CHECK(Flip(Irql, &SmallFrame, 2 * FRAME) == STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE);
    HOST_CHECK(Flip(Irql, &Frame, SLAB_SIZE) == STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE);
    HOST_CHECK(Flip(Irql, &Frame, FRAME + 64) == STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE);
    HOST_CHECK(SURFACE == SLAB_GTT + FRAME && Adapter.PrimaryAddress == SLAB + FRAME);
    CheckIdle();
}

static VOID TestFlipInModeSet(VOID)
{
    Start();
    AtCommit = FlipWideFrame;
    HOST_CHECK(SetMode(WIDTH, HEIGHT) == STATUS_SUCCESS);
    HOST_CHECK(HooksRun == 1 && HookStatus == STATUS_SUCCESS);
    HOST_CHECK_MSG(SURFACE == SLAB_GTT + FRAME && STRIDE == WIDE_PITCH, "the flip is lost after the mode set");
    HOST_CHECK(Scanout->Surface == SLAB_GTT + FRAME && Scanout->Pitch == WIDE_PITCH);
    CheckIdle();
}

static VOID TestFlipBeforeNewSize(VOID)
{
    Start();
    AtCompute = FlipFrame;
    AtCommit = FlipFrame;
    HOST_CHECK(SetMode(SMALL_WIDTH, SMALL_HEIGHT) == STATUS_SUCCESS);
    HOST_CHECK(HooksRun == 2 && HookStatus == STATUS_GRAPHICS_INVALID_ALLOCATION_USAGE);
    HOST_CHECK_MSG(SURFACE == 0 && STRIDE == SMALL_PITCH, "a frame of the old size shows in the new mode");
    CheckIdle();

    Start();
    AtCompute = FlipFrame;
    AtCommit = FlipSmallFrame;
    HOST_CHECK(SetMode(SMALL_WIDTH, SMALL_HEIGHT) == STATUS_SUCCESS);
    HOST_CHECK(HooksRun == 2 && HookStatus == STATUS_SUCCESS);
    HOST_CHECK(SURFACE == SLAB_GTT + FRAME && STRIDE == SMALL_PITCH);
    CheckIdle();
}

static VOID TestFlipInPowerChange(VOID)
{
    Start();
    AtDisable = FlipWideFrame;
    HOST_CHECK(HdgfxSetMonitorPower(Scanout, HDGFX_PANEL_CHILD_UID, TRUE) == STATUS_SUCCESS);
    HOST_CHECK(HooksRun == 1 && HookStatus == STATUS_SUCCESS);
    HOST_CHECK_MSG(SURFACE == UNTOUCHED && STRIDE == UNTOUCHED, "a flip reached a plane that is off");
    HOST_CHECK(Scanout->Surface == SLAB_GTT + FRAME && Scanout->Pitch == WIDE_PITCH);
    CheckIdle();

    AtCommit = FlipFrame;
    HOST_CHECK(HdgfxSetMonitorPower(Scanout, HDGFX_PANEL_CHILD_UID, FALSE) == STATUS_SUCCESS);
    HOST_CHECK(CommittedSurface == SLAB_GTT + FRAME && CommittedStride == WIDE_PITCH);
    HOST_CHECK(HooksRun == 2 && HookStatus == STATUS_SUCCESS);
    HOST_CHECK(SURFACE == SLAB_GTT + FRAME && STRIDE == PITCH && Scanout->Pitch == PITCH);
    CheckIdle();
}

static VOID TestFlipInStop(VOID)
{
    Start();
    HOST_CHECK(Flip(DEVICE_IRQL, &Frame, FRAME) == STATUS_SUCCESS);
    AtDelay = FlipFrame;
    HdgfxScanoutStop(&Adapter);
    HOST_CHECK(HooksRun == 1 && HookStatus == STATUS_DEVICE_NOT_READY);
    HOST_CHECK_MSG(SURFACE == 0, "a flip shows memory that the stop takes away");
    HOST_CHECK(Adapter.Scanout == NULL && Adapter.PlaneLock == 0);
    HOST_CHECK(Flip(DEVICE_IRQL, &Frame, FRAME) == STATUS_DEVICE_NOT_READY);

    Start();
    Adapter.Stopped = 1;
    HOST_CHECK(Flip(DEVICE_IRQL, &Frame, FRAME) == STATUS_DEVICE_NOT_READY && SURFACE == UNTOUCHED);
    CheckIdle();
}

int main(void)
{
    Describe(&Frame, WIDTH, HEIGHT, PITCH);
    Describe(&WideFrame, WIDTH, HEIGHT, WIDE_PITCH);
    Describe(&SmallFrame, SMALL_WIDTH, SMALL_HEIGHT, SMALL_PITCH);
    TestFlip(PASSIVE_LEVEL);
    TestFlip(DEVICE_IRQL);
    TestFlipInModeSet();
    TestFlipBeforeNewSize();
    TestFlipInPowerChange();
    TestFlipInStop();
    return HOST_CHECK_DONE();
}
