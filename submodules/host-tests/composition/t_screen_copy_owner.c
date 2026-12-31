/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     After the compositor ends, a program that reads the screen gets what GDI drew, not the compositor's last copy
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "display_change.h"
#include "subsystems/win/win32k/gdi/ntgdi/print.c"
#include "subsystems/win/win32k/drivers/displays/cdd/cdd.h"

#define DWM_PICTURE 0x112233
#define DWM_NEXT 0x445566
#define GDI_PICTURE 0xAABBCC
#define DROP_COPY 0x44574D0B

static RCDD_PDEV Cdd;
static SURFACE Primary;
static ULONG ScreenPixels[PIXELS], ReadPixels[PIXELS];
static SURFOBJ Capture, Reader;
static ULONG CapturePixels[PIXELS];
static LONG MutexHeld;
static ULONG DriverCalls;

VOID NTAPI EngSetLastError(ULONG Error) { }
VOID NTAPI GDIOBJ_vReferenceObjectByPointer(POBJ pobj) { }
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return NULL; }
BOOL FASTCALL UserPostMessage(HWND Wnd, UINT Msg, WPARAM wParam, LPARAM lParam) { return TRUE; }
VOID IntDCompositionDisconnectProcess(PEPROCESS Process) { }
VOID FASTCALL DceUnredirectAllDCs(VOID) { }
VOID UserDpiUpdateVirtualization(VOID) { }
VOID FASTCALL IntLayeredKeepPicture(PWND Wnd, PSURFACE Surface) { }
HDC FASTCALL IntGetScreenDC(VOID) { return NULL; }
PSYSTEM_CURSORINFO IntGetSysCursorInfo(VOID) { return NULL; }
VOID RcddSetCursorSuppressed(PRCDD_PDEV ppdev, SURFOBJ *pso, BOOL Suppressed) { }

PPDEVOBJ NTAPI EngpGetPDEV(PUNICODE_STRING Name)
{
    Display.cPdevRefs++;
    return &Display;
}

HBITMAP APIENTRY EngCreateBitmap(SIZEL Size, LONG Width, ULONG Format, FLONG Flags, PVOID Bits) { return (HBITMAP)&Capture; }

SURFOBJ *APIENTRY EngLockSurface(HSURF Surface)
{
    Capture.pvScan0 = CapturePixels;
    Capture.lDelta = CX * sizeof(ULONG);
    Capture.cjBits = sizeof(CapturePixels);
    return &Capture;
}

NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON WaitReason, KPROCESSOR_MODE WaitMode, BOOLEAN Alertable,
                                     PLARGE_INTEGER Timeout)
{
    HOST_CHECK(Object == &Cdd.CaptureMutex && MutexHeld == 0);
    MutexHeld++;
    Cdd.CaptureMutex.OwnerThread = KeGetCurrentThread();
    return STATUS_SUCCESS;
}

LONG NTAPI KeReleaseMutex(PRKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &Cdd.CaptureMutex && MutexHeld == 1);
    MutexHeld--;
    Cdd.CaptureMutex.OwnerThread = NULL;
    return 0;
}

DWORD APIENTRY
EngDeviceIoControl(HANDLE Driver, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    *Returned = 0;
    return Code == IOCTL_VIDEO_DXGK_CAPTURE_DESKTOP ? (DWORD)STATUS_NOT_SUPPORTED : ERROR_SUCCESS;
}

BOOL APIENTRY EngCopyBits(SURFOBJ *Target, SURFOBJ *Source, CLIPOBJ *Clip, XLATEOBJ *Colors, RECTL *Rect, POINTL *Point)
{
    HOST_CHECK(Rect->right == CX && Rect->bottom == CY && Point->x == 0 && Point->y == 0);
    RtlCopyMemory(Target->pvScan0, Source->pvScan0, PIXELS * sizeof(ULONG));
    return TRUE;
}

static VOID Read(const char *When, ULONG Color)
{
    RECTL Rect = {0, 0, CX, CY};
    POINTL Point = {0, 0};
    ULONG Index, Wrong = 0;

    RtlZeroMemory(ReadPixels, sizeof(ReadPixels));
    HOST_CHECK(RcddCopyBits(&Reader, &Primary.SurfObj, NULL, NULL, &Rect, &Point));
    for (Index = 0; Index < PIXELS; Index++)
        Wrong += ReadPixels[Index] != Color;
    HOST_CHECK_MSG(Wrong == 0, "%s: %u of %u pixels are %#x, not %#x", When, Wrong, PIXELS, ReadPixels[0], Color);
    HOST_CHECK(MutexHeld == 0);
}

static VOID DrawScreen(ULONG Color)
{
    ULONG Index;

    for (Index = 0; Index < PIXELS; Index++)
        ScreenPixels[Index] = Color;
}

static ULONG APIENTRY Driver(SURFOBJ *Surface, ULONG Escape, ULONG InSize, PVOID In, ULONG OutSize, PVOID Out)
{
    DriverCalls++;
    return RcddEscape(Surface, Escape, InSize, In, OutSize, Out);
}

static INT SendCopy(ULONG Color)
{
    struct { DWM_MIRROR_FRAME Frame; ULONG Pixels[PIXELS]; } Copy = {{CX, CY, CX * sizeof(ULONG), 0}};
    ULONG Index;

    for (Index = 0; Index < PIXELS; Index++)
        Copy.Pixels[Index] = Color;
    return NtGdiExtEscape(ScreenDeviceContext, NULL, 0, DWM_ESCAPE_MIRROR_FRAME, sizeof(Copy), (LPSTR)&Copy, 0, NULL);
}

static VOID StartDwm(VOID)
{
    Open(FALSE);
    Display.dhpdev = (DHPDEV)&Cdd;
    Display.pSurface = &Primary;
    Display.DriverFunctions.Escape = Driver;
    Screen.dctype = DCTYPE_DIRECT;
    g_DwmProcess = PsGetCurrentProcess();
    g_DwmScreenMirror = TRUE;
}

static VOID EndDwm(VOID)
{
    IntCompositionCleanupProcess(PsGetCurrentProcess());
    HOST_CHECK(!g_DwmAttached && g_DwmProcess == NULL);
}

static VOID UserCannotDropTheCopy(HDC Dc, const char *When)
{
    ULONG Before = DriverCalls;

    HOST_CHECK_MSG(NtGdiExtEscape(Dc, NULL, 0, DROP_COPY, 0, NULL, 0, NULL) == 0, "%s: the call works", When);
    HOST_CHECK_MSG(DriverCalls == Before, "%s: the call reaches the driver", When);
    Read(When, DWM_PICTURE);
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

    StartDwm();
    DrawScreen(GDI_PICTURE);
    Read("dwm has sent no copy", GDI_PICTURE);
    HOST_CHECK(SendCopy(DWM_PICTURE) == 1);
    Read("dwm runs", DWM_PICTURE);
    UserCannotDropTheCopy(ScreenDeviceContext, "a program drops the copy");
    UserCannotDropTheCopy(NULL, "a program drops the copy without a DC");

    EndDwm();
    Read("dwm ended", GDI_PICTURE);
    DrawScreen(GDI_PICTURE + 1);
    Read("GDI drew after dwm ended", GDI_PICTURE + 1);

    StartDwm();
    Read("the next dwm has sent no copy", GDI_PICTURE + 1);
    HOST_CHECK(SendCopy(DWM_NEXT) == 1);
    Read("the next dwm runs", DWM_NEXT);

    BeforeLock = EndDwm;
    HOST_CHECK(SendCopy(DWM_PICTURE) == 0);
    Read("dwm ended while it sent a copy", GDI_PICTURE + 1);
    return HOST_CHECK_DONE();
}
