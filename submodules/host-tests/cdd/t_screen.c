/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The modes, device capabilities and mode assertion of the canonical display driver
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/cdd/screen.c"
#include <winerror.h>
#include <hostrt.h>

#define MODE_COUNT 6

static VIDEO_MODE_INFORMATION List[MODE_COUNT];
static ULONG ListCount;
static ULONG FailedCode, FailedCalls;
static ULONG Refusals, ValidMode, Committed, Resets, Presents, Remaps;
static BOOL NoMemory, ResetFails, HasCapabilities, HardwarePointer;
static VIDEO_COLOR_CAPABILITIES Capabilities;
static ULONG PaletteMode, PaletteRed, PaletteGreen, PaletteBlue;
static struct _RCDD_DXGK_ADAPTER *HandOverAdapter;

VOID APIENTRY EngFreeMem(PVOID Memory) { ExFreePool(Memory); }
VOID RcddPresent(PRCDD_PDEV ppdev, const RECTL *Rect) { HOST_CHECK(Rect == NULL); Presents++; }
VOID RcddRemapSurface(PRCDD_PDEV ppdev) { Remaps++; }
const VOID *NTAPI W32kWddmHandOverEngineInterface(VOID) { return NULL; }
struct _RCDD_DXGK_ADAPTER *RcddDxgkGetAdapter(HANDLE Driver) { return HandOverAdapter; }

DWORD
RcddDxgkGetModes(struct _RCDD_DXGK_ADAPTER *Adapter, PVIDEO_MODE_INFORMATION *Modes, DWORD *Stride)
{
    HostFail("the mode list of a display device is read from the graphics kernel");
    return 0;
}

BOOL
RcddInitHardwarePointer(PRCDD_PDEV ppdev)
{
    ppdev->HwPointerSupported = HardwarePointer;
    return HardwarePointer;
}

HPALETTE APIENTRY
EngCreatePalette(ULONG Mode, ULONG Count, ULONG *Colors, FLONG Red, FLONG Green, FLONG Blue)
{
    HOST_CHECK(Count == 0 && Colors == NULL);
    PaletteMode = Mode;
    PaletteRed = Red;
    PaletteGreen = Green;
    PaletteBlue = Blue;
    return (HPALETTE)(ULONG_PTR)0x1234;
}

PVOID APIENTRY
EngAllocMem(ULONG Flags, ULONG Size, ULONG Tag)
{
    if (NoMemory)
    {
        NoMemory = FALSE;
        return NULL;
    }
    return ExAllocatePoolZero(PagedPool, Size, Tag);
}

DWORD APIENTRY
EngDeviceIoControl(HANDLE Driver, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    *Returned = 0;
    if (Code == FailedCode && FailedCalls != 0)
    {
        FailedCalls--;
        return ERROR_INVALID_PARAMETER;
    }
    switch (Code)
    {
        case IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES:
            HOST_CHECK(OutSize >= sizeof(VIDEO_NUM_MODES));
            ((PVIDEO_NUM_MODES)Out)->NumModes = ListCount;
            ((PVIDEO_NUM_MODES)Out)->ModeInformationLength = sizeof(List[0]);
            *Returned = sizeof(VIDEO_NUM_MODES);
            return ERROR_SUCCESS;

        case IOCTL_VIDEO_QUERY_AVAIL_MODES:
            HOST_CHECK(OutSize == ListCount * sizeof(List[0]));
            RtlCopyMemory(Out, List, OutSize);
            *Returned = OutSize;
            return ERROR_SUCCESS;

        case IOCTL_VIDEO_QUERY_COLOR_CAPABILITIES:
            HOST_CHECK(OutSize == sizeof(VIDEO_COLOR_CAPABILITIES));
            if (!HasCapabilities)
                return ERROR_NOT_SUPPORTED;
            RtlCopyMemory(Out, &Capabilities, sizeof(Capabilities));
            *Returned = sizeof(Capabilities);
            return ERROR_SUCCESS;

        case IOCTL_VIDEO_RESET_DEVICE:
            Resets++;
            return ResetFails ? ERROR_INVALID_PARAMETER : ERROR_SUCCESS;

        case IOCTL_VIDEO_SET_CURRENT_MODE:
            HOST_CHECK(InSize == sizeof(ULONG));
            if (*(PULONG)In != ValidMode)
                return ERROR_INVALID_PARAMETER;
            if (Refusals != 0)
            {
                Refusals--;
                return ERROR_INVALID_PARAMETER;
            }
            Committed = *(PULONG)In;
            return ERROR_SUCCESS;
    }
    HostFail("unexpected request %#x", Code);
    return ERROR_INVALID_FUNCTION;
}

static VOID
SetMode(ULONG Index, ULONG ModeIndex, ULONG Width, ULONG Height, ULONG Bits, ULONG Frequency, ULONG Attributes)
{
    PVIDEO_MODE_INFORMATION Mode = &List[Index];

    RtlZeroMemory(Mode, sizeof(*Mode));
    Mode->Length = sizeof(*Mode);
    Mode->ModeIndex = ModeIndex;
    Mode->VisScreenWidth = Width;
    Mode->VisScreenHeight = Height;
    Mode->ScreenStride = Width * ((Bits + 7) / 8) + 64;
    Mode->NumberOfPlanes = 1;
    Mode->BitsPerPlane = Bits;
    Mode->Frequency = Frequency;
    Mode->NumberRedBits = 8;
    Mode->NumberGreenBits = 8;
    Mode->NumberBlueBits = 8;
    Mode->RedMask = 0xFF0000;
    Mode->GreenMask = 0x00FF00;
    Mode->BlueMask = 0x0000FF;
    Mode->AttributeFlags = Attributes;
}

/* A text mode, a 16 bpp mode, two 1024x768 scans and two more 32 bpp modes */
static VOID
SetList(VOID)
{
    SetMode(0, 10, 640, 480, 32, 60, 0);
    SetMode(1, 11, 800, 600, 16, 60, VIDEO_MODE_GRAPHICS);
    SetMode(2, 12, 1024, 768, 32, 60, VIDEO_MODE_GRAPHICS | VIDEO_MODE_INTERLACED);
    SetMode(3, 13, 1024, 768, 32, 60, VIDEO_MODE_GRAPHICS);
    SetMode(4, 14, 1920, 1080, 32, 60, VIDEO_MODE_GRAPHICS);
    SetMode(5, 15, 1920, 1080, 32, 75, VIDEO_MODE_GRAPHICS);
    ListCount = MODE_COUNT;
}

static VOID
CheckPool(const char *Case)
{
    HOST_CHECK_MSG(HostPoolAllocations == HostPoolFrees, "%s: %u allocations, %u frees", Case,
                   (ULONG)HostPoolAllocations, (ULONG)HostPoolFrees);
}

static VOID
CheckGetModes(VOID)
{
    DEVMODEW Modes[5];
    ULONG Bytes;

    SetList();
    Bytes = RcddGetModes(NULL, 0, NULL);
    HOST_CHECK_MSG(Bytes == 4 * sizeof(DEVMODEW), "the modes take %u bytes, expected %u", Bytes, (ULONG)(4 * sizeof(DEVMODEW)));

    RtlFillMemory(Modes, sizeof(Modes), 0xCC);
    Bytes = RcddGetModes(NULL, sizeof(Modes), Modes);
    HOST_CHECK_MSG(Bytes == 4 * sizeof(DEVMODEW), "%u bytes of modes are written", Bytes);
    HOST_CHECK(Modes[0].dmSize == sizeof(DEVMODEW));
    HOST_CHECK(Modes[0].dmSpecVersion == DM_SPECVERSION);
    HOST_CHECK(Modes[0].dmFields == (DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_DISPLAYFLAGS));
    HOST_CHECK(Modes[0].dmPelsWidth == 1024 && Modes[0].dmPelsHeight == 768 && Modes[0].dmBitsPerPel == 32);
    HOST_CHECK(Modes[0].dmDisplayFrequency == 60 && Modes[0].dmDisplayFlags == DM_INTERLACED);
    HOST_CHECK(Modes[1].dmPelsWidth == 1024 && Modes[1].dmDisplayFlags == 0);
    HOST_CHECK(Modes[2].dmPelsWidth == 1920 && Modes[2].dmDisplayFrequency == 60);
    HOST_CHECK(Modes[3].dmPelsWidth == 1920 && Modes[3].dmDisplayFrequency == 75);
    HOST_CHECK_MSG(Modes[4].dmSize == 0xCCCC, "nothing is written past the modes");

    RtlFillMemory(Modes, sizeof(Modes), 0xCC);
    Bytes = RcddGetModes(NULL, sizeof(DEVMODEW) * 2 + sizeof(DEVMODEW) / 2, Modes);
    HOST_CHECK_MSG(Bytes == 2 * sizeof(DEVMODEW), "a buffer of two and a half modes takes %u bytes", Bytes);
    HOST_CHECK_MSG(Modes[2].dmSize == 0xCCCC, "a mode that does not fit is not written");

    FailedCode = IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES;
    FailedCalls = 1;
    HOST_CHECK_MSG(RcddGetModes(NULL, 0, NULL) == 0, "the modes of a device that does not give their number");
    FailedCode = IOCTL_VIDEO_QUERY_AVAIL_MODES;
    FailedCalls = 1;
    HOST_CHECK_MSG(RcddGetModes(NULL, sizeof(Modes), Modes) == 0, "the modes of a device that does not give them");
    NoMemory = TRUE;
    HOST_CHECK_MSG(RcddGetModes(NULL, 0, NULL) == 0, "the modes without the memory to read them");
    ListCount = 0;
    HOST_CHECK_MSG(RcddGetModes(NULL, 0, NULL) == 0, "a device without modes");
    CheckPool("the modes");
}

static BOOL
Enable(const DEVMODEW *DevMode, RCDD_PDEV *Pdev, GDIINFO *GdiInfo, DEVINFO *DevInfo)
{
    DEVMODEW Request = *DevMode;

    RtlZeroMemory(Pdev, sizeof(*Pdev));
    RtlZeroMemory(GdiInfo, sizeof(*GdiInfo));
    RtlZeroMemory(DevInfo, sizeof(*DevInfo));
    return RcddInitScreenInfo(Pdev, &Request, GdiInfo, DevInfo);
}

static DEVMODEW
DesktopMode(ULONG Width, ULONG Height, ULONG Bits, ULONG Frequency)
{
    DEVMODEW DevMode;

    RtlZeroMemory(&DevMode, sizeof(DevMode));
    DevMode.dmSize = sizeof(DevMode);
    DevMode.dmPelsWidth = Width;
    DevMode.dmPelsHeight = Height;
    DevMode.dmBitsPerPel = Bits;
    DevMode.dmDisplayFrequency = Frequency;
    DevMode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
    return DevMode;
}

static VOID
CheckSelected(const char *Case, const DEVMODEW *DevMode, ULONG ModeIndex)
{
    RCDD_PDEV Pdev;
    GDIINFO GdiInfo;
    DEVINFO DevInfo;
    BOOL Enabled = Enable(DevMode, &Pdev, &GdiInfo, &DevInfo);

    HOST_CHECK_MSG(Enabled == (ModeIndex != 0), "%s: enabled %d", Case, Enabled);
    if (Enabled && ModeIndex != 0)
        HOST_CHECK_MSG(Pdev.ModeIndex == ModeIndex, "%s: mode %u, expected %u", Case, Pdev.ModeIndex, ModeIndex);
    CheckPool(Case);
}

static VOID
CheckSelection(VOID)
{
    DEVMODEW DevMode;

    SetList();
    RtlZeroMemory(&DevMode, sizeof(DevMode));
    DevMode.dmSize = sizeof(DevMode);
    DevMode.dmFields = DM_LOGPIXELS;
    DevMode.dmLogPixels = 96;
    CheckSelected("no mode asked for", &DevMode, 12);

    DevMode = DesktopMode(1920, 1080, 32, 75);
    CheckSelected("1920x1080 at 75 Hz", &DevMode, 15);
    DevMode = DesktopMode(1920, 1080, 0, 1);
    CheckSelected("1920x1080 at any depth and rate", &DevMode, 14);
    DevMode = DesktopMode(1024, 768, 32, 60);
    CheckSelected("1024x768, progressive", &DevMode, 13);
    DevMode.dmFields |= DM_DISPLAYFLAGS;
    DevMode.dmDisplayFlags = DM_INTERLACED;
    CheckSelected("1024x768, interlaced", &DevMode, 12);
    DevMode = DesktopMode(800, 600, 16, 60);
    CheckSelected("a 16 bpp mode", &DevMode, 0);
    DevMode = DesktopMode(640, 480, 32, 60);
    CheckSelected("a text mode", &DevMode, 0);
    DevMode = DesktopMode(1920, 1080, 32, 60);
    DevMode.dmFields |= DM_DISPLAYORIENTATION;
    DevMode.dmDisplayOrientation = DMDO_180;
    CheckSelected("an orientation the device does not have", &DevMode, 0);

    List[4].DriverSpecificAttributeFlags = DXGK_DISP_DRIVERSPEC_SYSMEM_FB | DXGK_DISP_DRIVERSPEC_ORIENTATION_180;
    CheckSelected("a turned mode", &DevMode, 14);

    ListCount = 0;
    DevMode = DesktopMode(1024, 768, 32, 60);
    CheckSelected("a device without modes", &DevMode, 0);
}

static VOID
CheckChroma(const char *Case, const CIECHROMA *Chroma, LONG X, LONG Y, LONG Luminance)
{
    HOST_CHECK_MSG(Chroma->x == X && Chroma->y == Y && Chroma->Y == Luminance, "%s: %d %d %d, expected %d %d %d", Case,
                   Chroma->x, Chroma->y, Chroma->Y, X, Y, Luminance);
}

static VOID
CheckCapabilities(VOID)
{
    DEVMODEW DevMode = DesktopMode(1920, 1080, 32, 60);
    RCDD_PDEV Pdev;
    GDIINFO GdiInfo;
    DEVINFO DevInfo;
    ULONG HorzSize, VertSize;

    SetList();
    HasCapabilities = FALSE;
    HardwarePointer = FALSE;
    HOST_CHECK(Enable(&DevMode, &Pdev, &GdiInfo, &DevInfo));
    HOST_CHECK(GdiInfo.ulVersion == GDI_DRIVER_VERSION);
    HOST_CHECK(GdiInfo.ulTechnology == DT_RASDISPLAY);
    HOST_CHECK(GdiInfo.ulHorzRes == 1920 && GdiInfo.ulVertRes == 1080);
    HOST_CHECK(GdiInfo.cBitsPixel == 32 && GdiInfo.cPlanes == 1);
    HOST_CHECK(GdiInfo.ulNumColors == (ULONG)-1);
    HOST_CHECK_MSG(GdiInfo.ulLogPixelsX == 96 && GdiInfo.ulLogPixelsY == 96, "a display has %u x %u logical pixels per inch",
                   GdiInfo.ulLogPixelsX, GdiInfo.ulLogPixelsY);
    HorzSize = (ULONG)-(LONG)((1920 * 25400 + 96 / 2) / 96);
    VertSize = (ULONG)-(LONG)((1080 * 25400 + 96 / 2) / 96);
    HOST_CHECK_MSG(GdiInfo.ulHorzSize == HorzSize && GdiInfo.ulVertSize == VertSize, "a size of %d x %d um, expected %d x %d",
                   -(LONG)GdiInfo.ulHorzSize, -(LONG)GdiInfo.ulVertSize, -(LONG)HorzSize, -(LONG)VertSize);
    HOST_CHECK_MSG(GdiInfo.ulPanningHorzRes == 0 && GdiInfo.ulPanningVertRes == 0, "the panning resolution %u x %u is set",
                   GdiInfo.ulPanningHorzRes, GdiInfo.ulPanningVertRes);
    HOST_CHECK(GdiInfo.xPanningAlignment == 0 && GdiInfo.yPanningAlignment == 0);
    HOST_CHECK(GdiInfo.flRaster == 0 && GdiInfo.flShadeBlend == 0 && GdiInfo.ulDevicePelsDPI == 0);
    HOST_CHECK(GdiInfo.ulAspectX == 36 && GdiInfo.ulAspectY == 36 && GdiInfo.ulAspectXY == 51);
    HOST_CHECK(GdiInfo.xStyleStep == 1 && GdiInfo.yStyleStep == 1 && GdiInfo.denStyleStep == 3);
    HOST_CHECK(GdiInfo.ulDACRed == 8 && GdiInfo.ulDACGreen == 8 && GdiInfo.ulDACBlue == 8);
    HOST_CHECK(GdiInfo.ulVRefresh == 60);
    HOST_CHECK(GdiInfo.ulBltAlignment == 1);
    HOST_CHECK(GdiInfo.ulHTOutputFormat == HT_FORMAT_32BPP);
    HOST_CHECK(GdiInfo.ulPhysicalPixelCharacteristics == PPC_DEFAULT && GdiInfo.ulPhysicalPixelGamma == PPG_DEFAULT);
    CheckChroma("NTSC red", &GdiInfo.ciDevice.Red, 6700, 3300, 0);
    CheckChroma("NTSC green", &GdiInfo.ciDevice.Green, 2100, 7100, 0);
    CheckChroma("NTSC blue", &GdiInfo.ciDevice.Blue, 1400, 800, 0);
    CheckChroma("NTSC white", &GdiInfo.ciDevice.AlignmentWhite, 3101, 3162, 100);
    HOST_CHECK_MSG(GdiInfo.ciDevice.RedGamma == 22000 && GdiInfo.ciDevice.GreenGamma == 22000 && GdiInfo.ciDevice.BlueGamma == 22000,
                   "NTSC gamma %u", GdiInfo.ciDevice.RedGamma);
    HOST_CHECK(DevInfo.flGraphicsCaps2 == (GCAPS2_SYNCFLUSH | GCAPS2_SYNCTIMER));
    HOST_CHECK(DevInfo.flGraphicsCaps == 0);
    HOST_CHECK(DevInfo.iDitherFormat == BMF_32BPP);
    HOST_CHECK(Pdev.ScreenWidth == 1920 && Pdev.ScreenHeight == 1080 && Pdev.ScreenDelta == List[4].ScreenStride);
    HOST_CHECK(Pdev.BitsPerPixel == 32 && Pdev.RedMask == 0xFF0000 && Pdev.GreenMask == 0xFF00 && Pdev.BlueMask == 0xFF);

    HOST_CHECK(RcddInitDefaultPalette(&Pdev, &DevInfo));
    HOST_CHECK(PaletteMode == PAL_BITFIELDS && PaletteRed == 0xFF0000 && PaletteGreen == 0xFF00 && PaletteBlue == 0xFF);
    HOST_CHECK(DevInfo.hpalDefault == Pdev.DefaultPalette && Pdev.DefaultPalette != NULL);

    DevMode.dmFields |= DM_LOGPIXELS;
    DevMode.dmLogPixels = 144;
    HardwarePointer = TRUE;
    HOST_CHECK(Enable(&DevMode, &Pdev, &GdiInfo, &DevInfo));
    HOST_CHECK_MSG(GdiInfo.ulLogPixelsX == 144 && GdiInfo.ulLogPixelsY == 144, "the system resolution gives %u logical pixels",
                   GdiInfo.ulLogPixelsX);
    HOST_CHECK(GdiInfo.ulHorzSize == (ULONG)-(LONG)((1920 * 25400 + 144 / 2) / 144));
    HOST_CHECK(DevInfo.flGraphicsCaps == GCAPS_ASYNCMOVE);

    RtlZeroMemory(&Capabilities, sizeof(Capabilities));
    Capabilities.Length = sizeof(Capabilities);
    Capabilities.AttributeFlags = VIDEO_DEVICE_COLOR;
    Capabilities.RedChromaticity_x = 6797;
    Capabilities.RedChromaticity_y = 3203;
    Capabilities.GreenChromaticity_x = 2646;
    Capabilities.GreenChromaticity_y = 6904;
    Capabilities.BlueChromaticity_x = 1504;
    Capabilities.BlueChromaticity_y = 596;
    Capabilities.WhiteChromaticity_x = 3125;
    Capabilities.WhiteChromaticity_y = 3291;
    Capabilities.WhiteChromaticity_Y = 10000;
    Capabilities.WhiteGamma = 22000;
    Capabilities.RedGamma = 24000;
    Capabilities.GreenGamma = 23000;
    Capabilities.BlueGamma = 21000;
    HasCapabilities = TRUE;
    HOST_CHECK(Enable(&DevMode, &Pdev, &GdiInfo, &DevInfo));
    CheckChroma("monitor red", &GdiInfo.ciDevice.Red, 6797, 3203, 0);
    CheckChroma("monitor green", &GdiInfo.ciDevice.Green, 2646, 6904, 0);
    CheckChroma("monitor blue", &GdiInfo.ciDevice.Blue, 1504, 596, 0);
    CheckChroma("monitor white", &GdiInfo.ciDevice.AlignmentWhite, 3125, 3291, 100);
    HOST_CHECK(GdiInfo.ciDevice.RedGamma == 24000 && GdiInfo.ciDevice.GreenGamma == 23000 && GdiInfo.ciDevice.BlueGamma == 21000);

    Capabilities.AttributeFlags = 0;
    HOST_CHECK(Enable(&DevMode, &Pdev, &GdiInfo, &DevInfo));
    HOST_CHECK_MSG(GdiInfo.ciDevice.RedGamma == 22000 && GdiInfo.ciDevice.GreenGamma == 22000 && GdiInfo.ciDevice.BlueGamma == 22000,
                   "a monochrome monitor takes its white gamma for every color");

    Capabilities.WhiteGamma = 0;
    Capabilities.RedGamma = Capabilities.GreenGamma = Capabilities.BlueGamma = 0;
    HOST_CHECK(Enable(&DevMode, &Pdev, &GdiInfo, &DevInfo));
    HOST_CHECK_MSG(GdiInfo.ciDevice.RedGamma == 22000, "a monitor without a gamma takes the NTSC one, not %u", GdiInfo.ciDevice.RedGamma);

    Capabilities.Length = sizeof(Capabilities) - 4;
    HOST_CHECK(Enable(&DevMode, &Pdev, &GdiInfo, &DevInfo));
    CheckChroma("an older structure", &GdiInfo.ciDevice.Red, 6700, 3300, 0);

    HasCapabilities = FALSE;
    HardwarePointer = FALSE;
    CheckPool("the capabilities");
}

static VOID
StartPdev(RCDD_PDEV *Pdev)
{
    RtlZeroMemory(Pdev, sizeof(*Pdev));
    Pdev->ModeIndex = 13;
    Pdev->ScreenWidth = 1024;
    Pdev->ScreenHeight = 768;
    Pdev->BitsPerPixel = 32;
    Pdev->Frequency = 60;
    Committed = Resets = Presents = Remaps = 0;
}

static VOID
CheckAssert(const char *Case, ULONG Refused, ULONG Failed, ULONG Listed, BOOL Result, ULONG Mode)
{
    RCDD_PDEV Pdev;
    BOOL Enabled;

    SetList();
    StartPdev(&Pdev);
    List[3].ModeIndex = Listed;
    ValidMode = Listed;
    Refusals = Refused;
    FailedCode = IOCTL_VIDEO_QUERY_AVAIL_MODES;
    FailedCalls = Failed;
    if (Listed == 0)
        ListCount = 2;

    Enabled = RcddAssertMode((DHPDEV)&Pdev, TRUE);
    HOST_CHECK_MSG(Enabled == Result, "%s: enabling returns %d", Case, Enabled);
    HOST_CHECK_MSG(Committed == Mode, "%s: mode %u is set, expected %u", Case, Committed, Mode);
    HOST_CHECK_MSG(Presents == (Mode != 0) && Remaps == (Mode != 0), "%s: %u frames and %u remaps", Case, Presents, Remaps);
    HOST_CHECK_MSG(Resets == 0, "%s: the device is reset", Case);
    if (Mode != 0)
        HOST_CHECK_MSG(Pdev.ModeIndex == Mode, "%s: the PDEV keeps mode %u", Case, Pdev.ModeIndex);
    FailedCalls = 0;
    CheckPool(Case);
}

static VOID
CheckAssertMode(VOID)
{
    RCDD_PDEV Pdev;

    CheckAssert("the same list", 0, 0, 13, TRUE, 13);
    CheckAssert("a new index for the mode", 0, 0, 23, TRUE, 23);
    CheckAssert("refused once", 1, 0, 13, TRUE, 13);
    CheckAssert("refused twice", 2, 0, 13, FALSE, 0);
    CheckAssert("refused, the list not read", 1, 1, 13, FALSE, 0);
    CheckAssert("the mode left the list", 0, 0, 0, TRUE, 0);

    StartPdev(&Pdev);
    ResetFails = FALSE;
    HOST_CHECK_MSG(RcddAssertMode((DHPDEV)&Pdev, FALSE) && Resets == 1, "disabling resets the device");
    ResetFails = TRUE;
    HOST_CHECK_MSG(!RcddAssertMode((DHPDEV)&Pdev, FALSE) && Resets == 2, "a reset that fails is reported");
    ResetFails = FALSE;

    StartPdev(&Pdev);
    Pdev.DxgkAdapter = (struct _RCDD_DXGK_ADAPTER *)&Pdev;
    HOST_CHECK(RcddAssertMode((DHPDEV)&Pdev, TRUE) && Presents == 1 && Committed == 0);
    HOST_CHECK(RcddAssertMode((DHPDEV)&Pdev, FALSE) && Resets == 0 && Presents == 1);
}

int
main(void)
{
    CheckGetModes();
    CheckSelection();
    CheckCapabilities();
    CheckAssertMode();
    return HOST_CHECK_DONE();
}
