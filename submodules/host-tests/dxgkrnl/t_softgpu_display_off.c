/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display whose platform cannot switch it off shows black while it is off and its picture again afterwards
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "sdk/lib/drivers/softgpu/vidpn.c"
#include "sdk/lib/drivers/softgpu/softgpu.c"
#include <hostrt.h>

#define WIDTH 4
#define HEIGHT 3
#define PITCH (WIDTH * SOFTGPU_DISPLAY_BYTES_PER_PIXEL + 8)

static UCHAR Screen[PITCH * HEIGHT + 16];
static SOFTGPU_DEVICE Device;
static NTSTATUS PlatformStatus;
static PVOID Unmapped;
static ULONG Written;
static const SOFTGPU_DISPLAY_MODE *ModeSet;
static ULONG ModeSets;
static NTSTATUS ModeStatus;

NTSTATUS
SoftGpuPlatformSetDisplayPower(PSOFTGPU_DEVICE Display, BOOLEAN On)
{
    return PlatformStatus;
}

VOID
SoftGpuPlatformScanoutWritten(PSOFTGPU_DEVICE Display, const RECT *Rect)
{
    HOST_CHECK_MSG(Rect->left == 0 && Rect->top == 0 && Rect->right == WIDTH && Rect->bottom == HEIGHT, "the whole screen is passed on");
    Written++;
}

VOID NTAPI
MmUnmapIoSpace(PVOID Mapping, SIZE_T Size)
{
    Unmapped = Mapping;
}

VOID
SoftGpuPointerRestoreLocked(PSOFTGPU_DEVICE Display)
{
    HOST_CHECK(HostIrql == DISPATCH_LEVEL);
}

static BOOLEAN
All(const UCHAR *Bytes, SIZE_T Count, UCHAR Value)
{
    while (Count--)
    {
        if (Bytes[Count] != Value)
            return FALSE;
    }
    return TRUE;
}

static VOID
Start(VOID)
{
    RtlZeroMemory(&Device, sizeof(Device));
    RtlFillMemory(Screen, sizeof(Screen), 0x5A);
    Device.Magic = SOFTGPU_DEVICE_MAGIC;
    Device.Width = WIDTH;
    Device.Height = HEIGHT;
    Device.ScanoutPitch = PITCH;
    Device.ScanoutSize = sizeof(Screen);
    Device.Scanout = Screen;
    Device.PlatformSystemDisplay = TRUE;
    ExReInitializeRundownProtection(&Device.ScanoutRundown);
    KeInitializeMutex(&Device.ScanoutMutex, 0);
    KeInitializeMutex(&Device.PointerMutex, 0);
    KeInitializeSpinLock(&Device.ScanoutLock);
    KeInitializeSpinLock(&Device.PointerLock);
    PlatformStatus = STATUS_NOT_SUPPORTED;
    Unmapped = NULL;
    Written = 0;
}

static NTSTATUS
Power(DEVICE_POWER_STATE State)
{
    NTSTATUS Status = SoftGpuDdiSetPowerState(&Device, SOFTGPU_CHILD_UID, State, PowerActionNone);

    HOST_CHECK(KeReadStateMutex(&Device.ScanoutMutex) == 1 && KeReadStateMutex(&Device.PointerMutex) == 1);
    HOST_CHECK(HostIrql == PASSIVE_LEVEL);
    return Status;
}

static VOID
TestOffAndOn(VOID)
{
    Start();
    HOST_CHECK_MSG(Power(PowerDeviceD3) == STATUS_SUCCESS && Device.DisplayPowerOff, "the display goes off");
    HOST_CHECK_MSG(All(Screen, PITCH * HEIGHT, 0), "the screen is black while the display is off");
    HOST_CHECK_MSG(Written == 1, "the black screen is passed on");
    if (Device.Scanout == Screen)
        return;
    RtlFillMemory(Device.Scanout, PITCH, 0x77);
    HOST_CHECK_MSG(All(Screen, PITCH * HEIGHT, 0), "drawing while the display is off does not show");
    HOST_CHECK_MSG(Power(PowerDeviceD3) == STATUS_SUCCESS && Written == 1, "going off twice does nothing");
    HOST_CHECK_MSG(Power(PowerDeviceD0) == STATUS_SUCCESS && !Device.DisplayPowerOff, "the display goes on");
    HOST_CHECK_MSG(Device.Scanout == Screen && Written == 2, "drawing goes to the screen again");
    HOST_CHECK_MSG(All(Screen, PITCH, 0x77), "what was drawn while the display was off shows");
    HOST_CHECK_MSG(All(Screen + PITCH, PITCH * (HEIGHT - 1), 0x5A), "the rest of the picture is back");
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "nothing is left over once the display is on");
}

static VOID
TestNoMemory(VOID)
{
    Start();
    HostPoolFailAfter = 0;
    HOST_CHECK_MSG(Power(PowerDeviceD3) == STATUS_SUCCESS, "the display goes off without memory for the picture");
    HostPoolFailAfter = -1;
    HOST_CHECK_MSG(Device.DisplayPowerOff, "the display is recorded as off without memory for the picture");
    HOST_CHECK_MSG(All(Screen, PITCH * HEIGHT, 0x5A) && Device.Scanout == Screen, "without memory the picture stays");
    HOST_CHECK_MSG(Power(PowerDeviceD0) == STATUS_SUCCESS && !Device.DisplayPowerOff, "the display goes on after that");
    HOST_CHECK_MSG(All(Screen, PITCH * HEIGHT, 0x5A) && Device.Scanout == Screen, "the picture is still there after that");
    HOST_CHECK_MSG(Power(PowerDeviceD3) == STATUS_SUCCESS && All(Screen, PITCH * HEIGHT, 0), "the next time the screen is black");
    HOST_CHECK_MSG(Power(PowerDeviceD0) == STATUS_SUCCESS && All(Screen, PITCH * HEIGHT, 0x5A), "the next time the picture comes back");
    HOST_CHECK(Device.Scanout == Screen && HostPoolAllocations == HostPoolFrees);
}

static VOID
TestOtherPlatforms(VOID)
{
    Start();
    PlatformStatus = STATUS_SUCCESS;
    HOST_CHECK_MSG(Power(PowerDeviceD3) == STATUS_SUCCESS && Device.DisplayPowerOff, "a platform switches its display off");
    HOST_CHECK_MSG(All(Screen, PITCH * HEIGHT, 0x5A) && Device.Scanout == Screen, "a platform that switches its display keeps the picture");

    Start();
    Device.PlatformDirectScanout = TRUE;
    HOST_CHECK_MSG(Power(PowerDeviceD3) == STATUS_SUCCESS, "a direct scanout accepts the request");
    HOST_CHECK_MSG(All(Screen, PITCH * HEIGHT, 0x5A) && Device.Scanout == Screen, "a direct scanout is left alone");
}

static VOID
TestBugcheck(VOID)
{
    DXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS Flags = { 0 };
    D3DDDIFORMAT Format;
    UINT Width, Height;
    ULONG Row;

    Start();
    HOST_CHECK_MSG(Power(PowerDeviceD3) == STATUS_SUCCESS, "the display goes off before a bugcheck");
    RtlFillMemory(Screen, sizeof(Screen), 0x33);
    HOST_CHECK_MSG(SoftGpuDdiSystemDisplayEnable(&Device, SOFTGPU_CHILD_UID, &Flags, &Width, &Height, &Format) == STATUS_SUCCESS, "a display that is off enables the system display");
    HOST_CHECK(Width == WIDTH && Height == HEIGHT && Format == D3DDDIFMT_X8R8G8B8);
    for (Row = 0; Row < HEIGHT; Row++)
        HOST_CHECK_MSG(All(Screen + Row * PITCH, WIDTH * 4, 0), "the system display of a display that is off is on the screen");
    HOST_CHECK_MSG(All(Device.Scanout, PITCH * HEIGHT, 0x5A), "the kept picture of a display that is off stays");
    HOST_CHECK(Power(PowerDeviceD0) == STATUS_SUCCESS);
}

static VOID
TestStop(VOID)
{
    Start();
    HOST_CHECK_MSG(Power(PowerDeviceD3) == STATUS_SUCCESS, "the display goes off before its driver stops");
    SoftGpuScanoutStop(&Device);
    HOST_CHECK_MSG(Unmapped == Screen, "stopping while the display is off unmaps the real screen");
    HOST_CHECK_MSG(Device.Scanout == NULL && HostPoolAllocations == HostPoolFrees, "stopping while the display is off leaves nothing over");
    HOST_CHECK_MSG(Power(PowerDeviceD0) == STATUS_DELETE_PENDING, "a stopped driver refuses the request");
}

static NTSTATUS
SetMode(PSOFTGPU_DEVICE Display, const SOFTGPU_DISPLAY_MODE *Mode)
{
    HOST_CHECK(Display == &Device && KeReadStateMutex(&Device.ScanoutMutex) != 1);
    ModeSet = Mode;
    ModeSets++;
    return ModeStatus;
}

static VOID
StartModes(VOID)
{
    Start();
    Device.ModeCount = 2;
    Device.CurrentMode = 1;
    Device.PlatformSetMode = SetMode;
    ModeSet = NULL;
    ModeSets = 0;
    ModeStatus = STATUS_SUCCESS;
}

static NTSTATUS
AdapterPower(DEVICE_POWER_STATE State)
{
    NTSTATUS Status = SoftGpuDdiSetPowerState(&Device, DISPLAY_ADAPTER_HW_ID, State, PowerActionSleep);

    HOST_CHECK(KeReadStateMutex(&Device.ScanoutMutex) == 1 && HostIrql == PASSIVE_LEVEL);
    return Status;
}

static VOID
TestSleep(VOID)
{
    StartModes();
    HOST_CHECK_MSG(AdapterPower(PowerDeviceD0) == STATUS_SUCCESS && ModeSets == 0, "an adapter that never slept keeps its mode");
    HOST_CHECK_MSG(AdapterPower(PowerDeviceD3) == STATUS_SUCCESS && ModeSets == 0, "going to sleep sets no mode");
    HOST_CHECK_MSG(AdapterPower(PowerDeviceD0) == STATUS_SUCCESS && ModeSets == 1, "waking sets the mode again");
    HOST_CHECK_MSG(ModeSet == &Device.Modes[1] && Device.CurrentMode == 1, "the mode after waking is the one from before");
    HOST_CHECK_MSG(AdapterPower(PowerDeviceD0) == STATUS_SUCCESS && ModeSets == 1, "the mode is set once for each time asleep");
    HOST_CHECK_MSG(AdapterPower(PowerDeviceD3) == STATUS_SUCCESS && AdapterPower(PowerDeviceD0) == STATUS_SUCCESS && ModeSets == 2, "waking again sets the mode again");

    StartModes();
    ModeStatus = STATUS_UNSUCCESSFUL;
    HOST_CHECK_MSG(AdapterPower(PowerDeviceD3) == STATUS_SUCCESS && AdapterPower(PowerDeviceD0) == STATUS_SUCCESS, "a refused mode does not fail the power request");
    HOST_CHECK_MSG(ModeSets == 1, "a refused mode was tried");

    StartModes();
    Device.ScanoutGivenUp = TRUE;
    HOST_CHECK_MSG(AdapterPower(PowerDeviceD3) == STATUS_SUCCESS && AdapterPower(PowerDeviceD0) == STATUS_SUCCESS && ModeSets == 0, "a screen given to another driver is left alone");

    Start();
    HOST_CHECK_MSG(AdapterPower(PowerDeviceD3) == STATUS_SUCCESS && AdapterPower(PowerDeviceD0) == STATUS_SUCCESS, "an adapter without modes wakes");
}

int
main(void)
{
    TestOffAndOn();
    TestNoMemory();
    TestOtherPlatforms();
    TestBugcheck();
    TestStop();
    TestSleep();
    return HOST_CHECK_DONE();
}
