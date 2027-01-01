/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display says that it has a hardware pointer exactly when it shows the pointer that way
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/drivers/displays/cdd/pointer.c"
#include "subsystems/win/win32k/drivers/displays/cdd/screen.c"
#include "subsystems/win/win32k/drivers/displays/cdd/escape.c"
#include <winerror.h>
#include <hostrt.h>

enum { WIDTH = 64, HEIGHT = 32, POINTER = 8 };

static VIDEO_MODE_INFORMATION Modes[4];
static ULONG Turn;
static BOOL CardPointer, CardShows, SoftwareShows;

PVOID APIENTRY EngAllocMem(ULONG Flags, ULONG Size, ULONG Tag) { return ExAllocatePoolZero(PagedPool, Size, Tag); }
VOID APIENTRY EngFreeMem(PVOID Memory) { ExFreePool(Memory); }
struct _RCDD_DXGK_ADAPTER *RcddDxgkGetAdapter(HANDLE Driver) { return NULL; }
const VOID *NTAPI RosWddmHandOverEngineInterface(VOID) { return NULL; }

ULONG APIENTRY
EngSetPointerShape(SURFOBJ *pso, SURFOBJ *psoMask, SURFOBJ *psoColor, XLATEOBJ *pxlo, LONG xHot, LONG yHot, LONG x, LONG y,
                   RECTL *prcl, FLONG fl)
{
    SoftwareShows = x != -1;
    return SPS_ACCEPT_NOEXCLUDE;
}

VOID APIENTRY EngMovePointer(SURFOBJ *pso, LONG x, LONG y, RECTL *prcl) { SoftwareShows = x != -1; }

/* The display device of a card with a pointer of its own. The capabilities are those of the card in every mode, and a turned
 * display takes no shape, as dxgkrnl.turned_desktop shows. */
DWORD APIENTRY
EngDeviceIoControl(HANDLE Driver, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    *Returned = OutSize;
    switch (Code)
    {
        case IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES:
            ((VIDEO_NUM_MODES *)Out)->NumModes = RTL_NUMBER_OF(Modes);
            ((VIDEO_NUM_MODES *)Out)->ModeInformationLength = sizeof(Modes[0]);
            return ERROR_SUCCESS;
        case IOCTL_VIDEO_QUERY_AVAIL_MODES:
            HOST_CHECK(OutSize == sizeof(Modes));
            memcpy(Out, Modes, sizeof(Modes));
            return ERROR_SUCCESS;
        case IOCTL_VIDEO_QUERY_POINTER_CAPABILITIES:
            if (!CardPointer)
                return ERROR_NOT_SUPPORTED;
            memset(Out, 0, OutSize);
            ((VIDEO_POINTER_CAPABILITIES *)Out)->Flags = VIDEO_MODE_ASYNC_POINTER | VIDEO_MODE_COLOR_POINTER;
            ((VIDEO_POINTER_CAPABILITIES *)Out)->MaxWidth = ((VIDEO_POINTER_CAPABILITIES *)Out)->MaxHeight = POINTER;
            return ERROR_SUCCESS;
        case IOCTL_VIDEO_SET_POINTER_ATTR:
            HOST_CHECK(CardPointer);
            CardShows = Turn == 0 && ((VIDEO_POINTER_ATTRIBUTES *)In)->Enable;
            return Turn == 0 ? ERROR_SUCCESS : ERROR_NOT_SUPPORTED;
        case IOCTL_VIDEO_DISABLE_POINTER:
            CardShows = FALSE;
            return ERROR_SUCCESS;
    }
    return ERROR_INVALID_FUNCTION;
}

static VOID
Check(VOID)
{
    static ULONG Pixels[POINTER * POINTER];
    SURFOBJ Screen = { 0 }, Color = { 0 };
    DEVMODEW Mode = { 0 };
    GDIINFO GdiInfo = { 0 };
    DEVINFO DevInfo = { 0 };
    RCDD_PDEV Pdev = { 0 };
    RECTL Exclude;
    LONG Hardware = -1;
    LONG Suppress = 1;
    ULONG Result;

    Mode.dmFields = DM_DISPLAYORIENTATION;
    Mode.dmDisplayOrientation = Turn;
    Mode.dmPelsWidth = Turn % 2 ? HEIGHT : WIDTH;
    Mode.dmPelsHeight = Turn % 2 ? WIDTH : HEIGHT;
    KeInitializeMutex(&Pdev.PointerMutex, 0);
    CardShows = SoftwareShows = FALSE;
    HOST_CHECK(RcddInitScreenInfo(&Pdev, &Mode, &GdiInfo, &DevInfo));
    HOST_CHECK(Pdev.Orientation == Turn);
    Screen.dhpdev = (DHPDEV)&Pdev;
    Color.iBitmapFormat = BMF_32BPP;
    Color.sizlBitmap.cx = Color.sizlBitmap.cy = POINTER;
    Color.pvBits = Color.pvScan0 = Pixels;
    Color.lDelta = POINTER * sizeof(ULONG);

    HOST_CHECK(RcddEscape(&Screen, CDD_ESCAPE_HW_POINTER, 0, NULL, sizeof(Hardware), &Hardware) == 1);
    Result = RcddSetPointerShape(&Screen, NULL, &Color, NULL, 0, 0, 5, 5, &Exclude, SPS_CHANGE | SPS_ALPHA);
    HOST_CHECK_MSG(Hardware == (Result == SPS_ACCEPT_NOEXCLUDE) && Hardware == CardShows,
                   "card %d, turn %u: the compositor hears %d for a hardware pointer, and the card %s it", CardPointer, Turn,
                   (int)Hardware, CardShows ? "shows" : "refuses");
    HOST_CHECK_MSG(Hardware == (CardPointer && Turn == 0), "card %d, turn %u: hardware pointer %d", CardPointer, Turn, (int)Hardware);
    HOST_CHECK_MSG(!!(DevInfo.flGraphicsCaps & GCAPS_ASYNCMOVE) == Hardware, "turn %u: moves without the display lock", Turn);

    /* The compositor draws the pointer, and neither the card nor GDI shows a second one */
    HOST_CHECK(RcddEscape(&Screen, CDD_ESCAPE_SUPPRESS_CURSOR, sizeof(Suppress), &Suppress, 0, NULL) == 1);
    RcddSetPointerShape(&Screen, NULL, &Color, NULL, 0, 0, 5, 5, &Exclude, SPS_CHANGE | SPS_ALPHA);
    HOST_CHECK(!CardShows && !SoftwareShows);
    RcddDisableHardwarePointer(&Pdev);
}

int
main(void)
{
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Modes); i++)
    {
        Modes[i].Length = sizeof(Modes[i]);
        Modes[i].ModeIndex = i;
        Modes[i].VisScreenWidth = i % 2 ? HEIGHT : WIDTH;
        Modes[i].VisScreenHeight = i % 2 ? WIDTH : HEIGHT;
        Modes[i].ScreenStride = Modes[i].VisScreenWidth * sizeof(ULONG);
        Modes[i].NumberOfPlanes = 1;
        Modes[i].BitsPerPlane = 32;
        Modes[i].Frequency = 60;
        Modes[i].AttributeFlags = VIDEO_MODE_GRAPHICS | VIDEO_MODE_COLOR;
    }
    Modes[0].DriverSpecificAttributeFlags = DXGK_DISP_DRIVERSPEC_SYSMEM_FB;
    Modes[1].DriverSpecificAttributeFlags = DXGK_DISP_DRIVERSPEC_SYSMEM_FB | DXGK_DISP_DRIVERSPEC_ORIENTATION_90;
    Modes[2].DriverSpecificAttributeFlags = DXGK_DISP_DRIVERSPEC_SYSMEM_FB | DXGK_DISP_DRIVERSPEC_ORIENTATION_180;
    Modes[3].DriverSpecificAttributeFlags = DXGK_DISP_DRIVERSPEC_SYSMEM_FB | DXGK_DISP_DRIVERSPEC_ORIENTATION_270;

    for (CardPointer = FALSE; CardPointer <= TRUE; CardPointer++)
        for (Turn = 0; Turn < 4; Turn++)
            Check();
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
