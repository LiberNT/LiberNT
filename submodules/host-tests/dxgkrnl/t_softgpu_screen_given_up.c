/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The desktop goes on in memory, and the screen is left alone, once its memory has another owner
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/directx/softgpu/platform_root.c"
#include "sdk/lib/drivers/softgpu/vidpn.c"
#include "sdk/lib/drivers/softgpu/pointer.c"
#include <hostrt.h>
#include <drivers/bootvid/screenowner.h>

#define WIDTH 64
#define HEIGHT 48
#define PITCH (WIDTH * SOFTGPU_DISPLAY_BYTES_PER_PIXEL + 16)
#define SCREEN 0xE0000000ULL
#define SCREEN_SIZE (PITCH * HEIGHT)

static ULONG Screen[SCREEN_SIZE / sizeof(ULONG)];
static ULONG Primary[WIDTH * HEIGHT];
static SOFTGPU_DEVICE Device;
static SOFTGPU_PLATFORM_CONFIG Config;
static PCALLBACK_FUNCTION Listener;
static PVOID ListenerContext;
static BOOLEAN FirmwareScreen, GivenUpWhileStarting;
static ULONG Mapped, Unmapped, OpenObjects, BiosLookups, ModeSets, PortReads;
static int CallbackObject, Registration;

static BOOLEAN NTAPI HasScreen(VOID)
{
    return FirmwareScreen;
}

PVOID NTAPI MmGetSystemRoutineAddress(PUNICODE_STRING Name)
{
    UNICODE_STRING HasValid = RTL_CONSTANT_STRING(L"InbvHasValidGopFrameBuffer");
    UNICODE_STRING BiosCall = RTL_CONSTANT_STRING(L"x86BiosCall");

    if (RtlEqualUnicodeString(Name, &BiosCall, FALSE))
        BiosLookups++;
    return RtlEqualUnicodeString(Name, &HasValid, FALSE) ? (PVOID)HasScreen : NULL;
}

/* The firmware's screen, while it is this system's */
NTSTATUS SoftGpuAcquirePostDisplay(PDXGK_INTERFACE Interface, PDXGK_DISPLAY_INFORMATION Information, PULONGLONG VisibleLength)
{
    RtlZeroMemory(Information, sizeof(*Information));
    *VisibleLength = 0;
    if (FirmwareScreen)
    {
        Information->Width = WIDTH;
        Information->Height = HEIGHT;
        Information->Pitch = PITCH;
        Information->ColorFormat = D3DDDIFMT_X8R8G8B8;
        Information->PhysicAddress.QuadPart = SCREEN;
        *VisibleLength = SCREEN_SIZE;
    }
    return STATUS_SUCCESS;
}

ULONG SoftGpuWorkingSurfaceCount(ULONG Width, ULONG Height)
{
    return SOFTGPU_2D_WORKING_SURFACE_COUNT;
}

/* The status of a display adapter in and out of its vertical retrace in turn */
UCHAR __inbyte(USHORT Port)
{
    HOST_CHECK(Port == 0x3DA);
    return (PortReads++ & 1) ? 0x08 : 0;
}

PVOID NTAPI MmMapIoSpace(PHYSICAL_ADDRESS Address, SIZE_T Length, MEMORY_CACHING_TYPE Type)
{
    HOST_CHECK(Address.QuadPart == SCREEN && Length == SCREEN_SIZE);
    Mapped++;
    return Screen;
}

VOID NTAPI MmUnmapIoSpace(PVOID Mapping, SIZE_T Length)
{
    HOST_CHECK_MSG(Mapping == Screen && Length == SCREEN_SIZE, "something else than the screen is unmapped");
    HOST_CHECK_MSG(KeReadStateMutex(&Device.ScanoutMutex) == 1 && HostIrql == PASSIVE_LEVEL, "unmapped with a lock held");
    Unmapped++;
}

NTSTATUS NTAPI ExCreateCallback(PCALLBACK_OBJECT *Callback, POBJECT_ATTRIBUTES Attributes, BOOLEAN Create, BOOLEAN AllowMultiple)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(INBV_SCREEN_GIVEN_UP_CALLBACK);

    HOST_CHECK(RtlEqualUnicodeString(Attributes->ObjectName, &Name, TRUE) && AllowMultiple);
    HOST_CHECK_MSG(!Create, "an object the driver makes loses its name at once, and the kernel never finds it");
    OpenObjects++;
    *Callback = (PCALLBACK_OBJECT)&CallbackObject;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    HOST_CHECK(Object == &CallbackObject);
    return --OpenObjects;
}

PVOID NTAPI ExRegisterCallback(PCALLBACK_OBJECT Callback, PCALLBACK_FUNCTION Function, PVOID Context)
{
    Listener = Function;
    ListenerContext = Context;
    if (GivenUpWhileStarting)
        FirmwareScreen = FALSE;
    return &Registration;
}

VOID NTAPI ExUnregisterCallback(PVOID Handle)
{
    HOST_CHECK(Handle == &Registration && Listener != NULL);
    Listener = NULL;
}

static NTSTATUS SetMode(PSOFTGPU_DEVICE Display, const SOFTGPU_DISPLAY_MODE *Mode)
{
    ModeSets++;
    return STATUS_SUCCESS;
}

static BOOLEAN All(const VOID *Memory, SIZE_T Size, ULONG Value)
{
    const ULONG *Words = Memory;

    for (Size /= sizeof(ULONG); Size--;)
    {
        if (Words[Size] != Value)
            return FALSE;
    }
    return TRUE;
}

static VOID Paint(ULONG Value)
{
    RECT Frame = { 0, 0, WIDTH, HEIGHT };
    SIZE_T Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Primary); Index++)
        Primary[Index] = Value;
    HOST_CHECK(SoftGpuCopyCurrentPrimaryToScanout(&Device) == STATUS_SUCCESS);
    HOST_CHECK(KeReadStateMutex(&Device.ScanoutMutex) == 1 && HostIrql == PASSIVE_LEVEL);
}

static NTSTATUS Start(BOOLEAN Converted)
{
    DXGK_INTERFACE Interface = { 0 };
    PSOFTGPU_ROOT_SHADOW Shadow;
    NTSTATUS Status;

    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Config, sizeof(Config));
    Device.Magic = SOFTGPU_DEVICE_MAGIC;
    ExReInitializeRundownProtection(&Device.ScanoutRundown);
    KeInitializeMutex(&Device.ScanoutMutex, 0);
    KeInitializeMutex(&Device.PointerMutex, 0);
    KeInitializeSpinLock(&Device.ScanoutLock);
    KeInitializeSpinLock(&Device.PointerLock);
    Mapped = Unmapped = ModeSets = 0;
    FirmwareScreen = TRUE;
    RtlFillMemory(Screen, sizeof(Screen), 0x5A);

    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Interface, &Config) == STATUS_SUCCESS);
    HOST_CHECK(Config.Width == WIDTH && Config.Height == HEIGHT && Config.ScanoutPhysicalAddress.QuadPart == SCREEN);
    Device.Width = WIDTH;
    Device.Height = HEIGHT;
    if (Converted)
    {
        Shadow = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Shadow), SOFTGPU_POOL_TAG);
        RtlZeroMemory(Shadow, sizeof(*Shadow));
        Shadow->Width = WIDTH;
        Shadow->Height = HEIGHT;
        Shadow->Pitch = PITCH;
        Shadow->BytesPerPixel = SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
        Shadow->RedSize = Shadow->GreenSize = Shadow->BlueSize = 8;
        Shadow->RedPosition = 16;
        Shadow->GreenPosition = 8;
        Shadow->ShadowSize = WIDTH * HEIGHT * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
        Shadow->Shadow = ExAllocatePoolWithTag(NonPagedPool, Shadow->ShadowSize, SOFTGPU_POOL_TAG);
        Shadow->FrameBuffer = (PUCHAR)Screen;
        Shadow->FrameBufferSize = SCREEN_SIZE;
        Device.PlatformContext = Shadow;
        Config.ScanoutPitch = WIDTH * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
        Config.ScanoutSize = Shadow->ShadowSize;
        Config.ScanoutShadow = Shadow->Shadow;
    }
    Device.PlatformSystemDisplay = !Converted;
    Device.PlatformSetMode = SetMode;
    Device.ModeCount = 2;
    Device.Modes[0].Width = Device.Modes[1].Width = WIDTH;
    Device.Modes[0].Height = HEIGHT;
    Device.Modes[1].Height = HEIGHT / 2;
    Device.Modes[0].Pitch = Device.Modes[1].Pitch = Config.ScanoutPitch;
    HOST_CHECK(SoftGpuScanoutStart(&Device, &Config) == STATUS_SUCCESS);

    Device.FrameBuffer = Primary;
    Device.FrameBufferSize = sizeof(Primary);
    Device.CurrentPrimaryPitch = WIDTH * SOFTGPU_DISPLAY_BYTES_PER_PIXEL;
    Device.CurrentPrimaryWidth = WIDTH;
    Device.CurrentPrimaryHeight = HEIGHT;
    Device.CurrentPrimaryValid = TRUE;
    Status = SoftGpuPlatformStartScanout(&Device);
    HOST_CHECK(OpenObjects == 0);
    return Status == STATUS_NOT_SUPPORTED ? STATUS_SUCCESS : Status;
}

static VOID Stop(VOID)
{
    SoftGpuScanoutStop(&Device);
    HOST_CHECK(SoftGpuPlatformStopScanout(&Device) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Listener == NULL, "a stopped display is still told");
    HOST_CHECK_MSG(Unmapped == 1, "the screen is unmapped once, not %u times", Unmapped);
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "a stopped display leaves memory behind");
}

static NTSTATUS GiveUp(ULONG64 Address, ULONG64 Length)
{
    INBV_SCREEN_GIVEN_UP GivenUp = { Address, Length, STATUS_SUCCESS };

    if (Listener != NULL)
        Listener(ListenerContext, &GivenUp, NULL);
    HOST_CHECK(KeReadStateMutex(&Device.ScanoutMutex) == 1 && KeReadStateMutex(&Device.PointerMutex) == 1);
    HOST_CHECK(HostIrql == PASSIVE_LEVEL);
    /* The next owner fills its memory */
    if (NT_SUCCESS(GivenUp.Status))
        RtlFillMemory(Screen, sizeof(Screen), 0xC3);
    return GivenUp.Status;
}

static VOID LeftAlone(PCSTR What)
{
    HOST_CHECK_MSG(All(Screen, sizeof(Screen), 0xC3C3C3C3), "%s wrote to the memory of the next owner", What);
    RtlFillMemory(Screen, sizeof(Screen), 0xC3);
}

static VOID TestDesktopGoesOn(BOOLEAN Converted, BOOLEAN Off)
{
    DXGKARG_SYSTEM_DISPLAY_ENABLE_FLAGS Flags = { 0 };
    D3DDDIFORMAT Format;
    UINT Width, Height;
    ULONG Pixel = 0x00ABCDEF;

    HOST_CHECK(Start(Converted) == STATUS_SUCCESS);
    Paint(0x00112233);
    HOST_CHECK_MSG(Screen[0] == 0x00112233, "the desktop is on the screen before");
    if (Off)
        HOST_CHECK(SoftGpuScanoutSetBlank(&Device, TRUE) == STATUS_SUCCESS);

    HOST_CHECK(GiveUp(SCREEN & ~0xFFFFFFFULL, 0x10000000) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Unmapped == 1, "the screen stays mapped");

    PortReads = 0;
    Paint(0x00445566);
    LeftAlone("the desktop");
    HOST_CHECK_MSG(*(PULONG)Device.Scanout == 0x00445566, "the desktop does not go on");
    HOST_CHECK_MSG(PortReads == 0, "the desktop waits for the display adapter of the next owner");

    Device.PointerPixels[0] = 0xFFFFFFFF;
    Device.PointerWidth = Device.PointerHeight = 1;
    Device.PointerShapeValid = Device.PointerVisible = TRUE;
    Paint(0x00778899);
    LeftAlone("the pointer");

    HOST_CHECK(SoftGpuScanoutSetBlank(&Device, !Off) == STATUS_SUCCESS);
    LeftAlone(Off ? "switching the display on" : "switching the display off");
    HOST_CHECK(SoftGpuScanoutSetBlank(&Device, Off) == STATUS_SUCCESS);
    LeftAlone(Off ? "switching the display off" : "switching the display on");
    HOST_CHECK(SoftGpuScanoutSetBlank(&Device, FALSE) == STATUS_SUCCESS);

    HOST_CHECK_MSG(SoftGpuSetDisplayMode(&Device, 1) == STATUS_SUCCESS && Device.Height == HEIGHT / 2, "a mode change still works");
    HOST_CHECK_MSG(ModeSets == 0, "a mode change reaches the display adapter of the next owner");
    LeftAlone("a mode change");

    HOST_CHECK_MSG(SoftGpuDdiSystemDisplayEnable(&Device, SOFTGPU_CHILD_UID, &Flags, &Width, &Height, &Format) == STATUS_NOT_SUPPORTED,
                   "a stop screen is offered that nobody sees");
    SoftGpuDdiSystemDisplayWrite(&Device, &Pixel, 1, 1, sizeof(Pixel), 0, 0);
    LeftAlone("a stop screen");

    HOST_CHECK_MSG(GiveUp(SCREEN, SCREEN_SIZE) == STATUS_SUCCESS && Unmapped == 1, "giving it up again changes something");
    Stop();
    LeftAlone("stopping the display");
}

static VOID TestOtherMemory(VOID)
{
    HOST_CHECK(Start(FALSE) == STATUS_SUCCESS);
    HOST_CHECK(GiveUp(SCREEN - 0x1000, 0x1000) == STATUS_SUCCESS && GiveUp(SCREEN + SCREEN_SIZE, 0x1000) == STATUS_SUCCESS);
    Paint(0x00112233);
    HOST_CHECK_MSG(Unmapped == 0 && Screen[0] == 0x00112233, "the memory of another device took the screen");
    Stop();
}

static VOID TestNoMemory(VOID)
{
    HOST_CHECK(Start(FALSE) == STATUS_SUCCESS);
    HostPoolFailAfter = 0;
    HOST_CHECK_MSG(GiveUp(SCREEN, SCREEN_SIZE) == STATUS_INSUFFICIENT_RESOURCES, "without memory the display cannot leave, and says so");
    HostPoolFailAfter = -1;
    Paint(0x00112233);
    HOST_CHECK_MSG(Unmapped == 0 && Screen[0] == 0x00112233, "without memory the desktop stays on the screen");
    Stop();
}

static VOID TestGivenUpWhileStarting(VOID)
{
    GivenUpWhileStarting = TRUE;
    HOST_CHECK(Start(FALSE) == STATUS_SUCCESS);
    GivenUpWhileStarting = FALSE;
    RtlFillMemory(Screen, sizeof(Screen), 0xC3);
    Paint(0x00112233);
    LeftAlone("a display that was just starting");
    Stop();
}

static VOID TestNextStart(VOID)
{
    DXGK_INTERFACE Interface = { 0 };

    BiosLookups = 0;
    FirmwareScreen = FALSE;
    HOST_CHECK(SoftGpuPlatformQueryStart(&Device, &Interface, &Config) == STATUS_SUCCESS);
    HOST_CHECK(Config.ScanoutPhysicalAddress.QuadPart == 0 && Config.Width != 0);
    HOST_CHECK_MSG(BiosLookups == 0, "the next start sets a mode on the display adapter of the next owner");
}

int main(void)
{
    TestOtherMemory();
    TestNoMemory();
    TestDesktopGoesOn(FALSE, FALSE);
    TestDesktopGoesOn(FALSE, TRUE);
    TestDesktopGoesOn(TRUE, FALSE);
    TestDesktopGoesOn(TRUE, TRUE);
    TestGivenUpWhileStarting();
    TestNextStart();
    return HOST_CHECK_DONE();
}
