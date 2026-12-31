/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A program that reads the screen gets the compositor's copy only while the compositor that sent it runs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kfull/gdi/capture.c"
#include "subsystems/win/win32k/cdd/cdd.h"
#include <hostcheck.h>
#include <hostrt.h>

#define CX 4
#define CY 2
#define PIXELS (CX * CY)
#define DWM_PICTURE 0x112233
#define DWM_NEXT 0x445566
#define GDI_PICTURE 0xAABBCC

static W32K_COMPOSE_SESSION Compose;
static W32K_DRIVER Functions;
static W32K_SURFACE Primary;
static W32K_PDEV Display;
static RCDD_PDEV Cdd;
static ULONG ScreenPixels[PIXELS], CapturePixels[PIXELS], ReadPixels[PIXELS];
static SURFOBJ Capture, Reader;
static LONG DeviceHeld, CaptureHeld, DisplayReferences;
static ULONG DriverCalls, LastError;
static VOID (*BeforeDeviceLock)(VOID);

PW32K_COMPOSE_SESSION W32kComposeState(VOID) { return &Compose; }
PW32K_PDEV NTAPI W32kGetPrimaryPdev(VOID) { return &Display; }

PW32K_PDEV NTAPI W32kReferenceDisplayPdev(PCUNICODE_STRING Name, PBOOLEAN FollowsPrimary)
{
    HOST_CHECK(Name == NULL && FollowsPrimary == NULL);
    DisplayReferences++;
    return &Display;
}

VOID NTAPI W32kDereferencePdev(PW32K_PDEV Pdev)
{
    HOST_CHECK(Pdev == &Display && DisplayReferences > 0);
    DisplayReferences--;
}
VOID NTAPI W32kSetLastError(ULONG Error) { LastError = Error; }
VOID NTAPI W32kEnterUserShared(VOID) { }
VOID NTAPI W32kLeaveUser(VOID) { }
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return TRUE; }
VOID NTAPI W32kAcquireDynamicModeChangeLockShared(VOID) { }
VOID NTAPI W32kReleaseDynamicModeChangeLockShared(VOID) { }
BOOLEAN W32kIsCompositorCaller(VOID) { return Compose.Compositor == PsGetCurrentProcess(); }
VOID W32kScreenCopyStored(ULONG ReadRequest, ULONG CaptureStamp) { }

VOID APIENTRY EngAcquireSemaphore(HSEMAPHORE Semaphore)
{
    VOID (*Run)(VOID) = BeforeDeviceLock;

    BeforeDeviceLock = NULL;
    if (Run != NULL)
        Run();
    HOST_CHECK(DeviceHeld++ == 0);
}

VOID APIENTRY EngReleaseSemaphore(HSEMAPHORE Semaphore) { HOST_CHECK(--DeviceHeld == 0); }

HBITMAP APIENTRY EngCreateBitmap(SIZEL Size, LONG Width, ULONG Format, FLONG Flags, PVOID Bits) { return (HBITMAP)&Capture; }

SURFOBJ *APIENTRY EngLockSurface(HSURF Surface)
{
    Capture.pvScan0 = CapturePixels;
    Capture.lDelta = CX * sizeof(ULONG);
    Capture.cjBits = sizeof(CapturePixels);
    return &Capture;
}

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &Cdd.CaptureMutex && CaptureHeld == 0);
    CaptureHeld++;
    Cdd.CaptureMutex.OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &Cdd.CaptureMutex && CaptureHeld == 1);
    CaptureHeld--;
    Cdd.CaptureMutex.OwnerThread = NULL;
    return 0;
}

DWORD APIENTRY
EngDeviceIoControl(HANDLE Driver, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    *Returned = 0;
    return Code == IOCTL_VIDEO_DXGK_CAPTURE_DESKTOP ? (DWORD)STATUS_NOT_SUPPORTED : 0;
}

BOOL APIENTRY EngCopyBits(SURFOBJ *Target, SURFOBJ *Source, CLIPOBJ *Clip, XLATEOBJ *Colors, RECTL *Rect, POINTL *Point)
{
    HOST_CHECK(Rect->right == CX && Rect->bottom == CY && Point->x == 0 && Point->y == 0);
    RtlCopyMemory(Target->pvScan0, Source->pvScan0, PIXELS * sizeof(ULONG));
    return TRUE;
}

static ULONG APIENTRY Driver(SURFOBJ *Surface, ULONG Escape, ULONG InSize, PVOID In, ULONG OutSize, PVOID Out)
{
    HOST_CHECK(Surface == &Primary.SurfObj && DeviceHeld == 1);
    HOST_CHECK(Escape == DWM_ESCAPE_MIRROR_FRAME);
    DriverCalls++;
    return RcddStoreScreenMirror(&Cdd, In, InSize);
}

static VOID DrawScreen(ULONG Color)
{
    ULONG Index;

    for (Index = 0; Index < PIXELS; Index++)
        ScreenPixels[Index] = Color;
}

static VOID Read(const char *When, ULONG Color)
{
    RECTL Rect = { 0, 0, CX, CY };
    POINTL Point = { 0, 0 };
    ULONG Index, Wrong = 0;

    RtlZeroMemory(ReadPixels, sizeof(ReadPixels));
    HOST_CHECK(RcddCopyBits(&Reader, &Primary.SurfObj, NULL, NULL, &Rect, &Point));
    for (Index = 0; Index < PIXELS; Index++)
        Wrong += ReadPixels[Index] != Color;
    HOST_CHECK_MSG(Wrong == 0, "%s: %u of %u pixels are %#x, not %#x", When, Wrong, PIXELS, ReadPixels[0], Color);
    HOST_CHECK(CaptureHeld == 0);
}

static INT SendCopy(ULONG Color)
{
    struct { DWM_MIRROR_FRAME Frame; ULONG Pixels[PIXELS]; } Copy;
    ULONG Index;

    RtlZeroMemory(&Copy, sizeof(Copy));
    Copy.Frame.Width = CX;
    Copy.Frame.Height = CY;
    Copy.Frame.Pitch = CX * sizeof(ULONG);
    for (Index = 0; Index < PIXELS; Index++)
        Copy.Pixels[Index] = Color;
    return W32kDisplayEscape(NULL, DWM_ESCAPE_MIRROR_FRAME, sizeof(Copy), (const char *)&Copy, 0, NULL);
}

static VOID EndDwm(VOID)
{
    Compose.Compositor = NULL;
    W32kDropScreenCopy();
}

int main(void)
{
    Cdd.ScreenPtr = ScreenPixels;
    Cdd.ScreenWidth = CX;
    Cdd.ScreenHeight = CY;
    Cdd.ScreenDelta = CX * sizeof(ULONG);
    Cdd.BitsPerPixel = 32;
    Primary.SurfObj.dhpdev = (DHPDEV)&Cdd;
    Primary.SurfObj.pvScan0 = ScreenPixels;
    Primary.SurfObj.lDelta = CX * sizeof(ULONG);
    Reader.pvScan0 = ReadPixels;
    Reader.lDelta = CX * sizeof(ULONG);
    Functions.Functions[INDEX_DrvEscape] = (PFN)Driver;
    Display.Driver = &Functions;
    Display.PrimarySurface = &Primary;

    Compose.Compositor = PsGetCurrentProcess();
    DrawScreen(GDI_PICTURE);
    Read("the compositor has sent no copy", GDI_PICTURE);
    HOST_CHECK(SendCopy(DWM_PICTURE) == 1);
    Read("the compositor runs", DWM_PICTURE);

    EndDwm();
    Read("the compositor ended", GDI_PICTURE);
    DrawScreen(GDI_PICTURE + 1);
    Read("GDI drew after the compositor ended", GDI_PICTURE + 1);
    DriverCalls = 0;
    HOST_CHECK(SendCopy(DWM_PICTURE) == 0);
    HOST_CHECK(DriverCalls == 0 && LastError == ERROR_ACCESS_DENIED);

    Compose.Compositor = PsGetCurrentProcess();
    Read("the next compositor has sent no copy", GDI_PICTURE + 1);
    HOST_CHECK(SendCopy(DWM_NEXT) == 1);
    Read("the next compositor runs", DWM_NEXT);

    BeforeDeviceLock = EndDwm;
    HOST_CHECK(SendCopy(DWM_PICTURE) == 0);
    Read("the compositor ended while it sent a copy", GDI_PICTURE + 1);
    HOST_CHECK(DisplayReferences == 0);
    return HOST_CHECK_DONE();
}
