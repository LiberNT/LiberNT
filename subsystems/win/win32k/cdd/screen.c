/*
 * PROJECT:     LiberNT Canonical Display Driver (cdd.dll)
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Display modes, device capabilities and mode assertion
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "cdd.h"
#include <libernt/drivers/directx/dxgkdispbridge.h>

#define RCDD_LOGICAL_DPI 96
#define RCDD_PIXEL_ASPECT 36
#define RCDD_PIXEL_ASPECT_DIAGONAL 51
#define RCDD_NTSC_GAMMA 22000
#define RCDD_WHITE_LUMINANCE 100

C_ASSERT(DXGK_DISP_DRIVERSPEC_ORIENTATION(DXGK_DISP_DRIVERSPEC_ORIENTATION_90) == DMDO_90);
C_ASSERT(DXGK_DISP_DRIVERSPEC_ORIENTATION(DXGK_DISP_DRIVERSPEC_ORIENTATION_180) == DMDO_180);
C_ASSERT(DXGK_DISP_DRIVERSPEC_ORIENTATION(DXGK_DISP_DRIVERSPEC_ORIENTATION_270) == DMDO_270);
C_ASSERT(RCDD_PIXEL_ASPECT_DIAGONAL * RCDD_PIXEL_ASPECT_DIAGONAL >= 2 * RCDD_PIXEL_ASPECT * RCDD_PIXEL_ASPECT);
C_ASSERT((RCDD_PIXEL_ASPECT_DIAGONAL - 1) * (RCDD_PIXEL_ASPECT_DIAGONAL - 1) < 2 * RCDD_PIXEL_ASPECT * RCDD_PIXEL_ASPECT);

typedef struct _RCDD_MODE_LIST
{
   PVIDEO_MODE_INFORMATION Modes;
   ULONG Count;
   ULONG Stride;
} RCDD_MODE_LIST;

typedef enum _RCDD_MODE_LOOKUP
{
   RcddModeListed,
   RcddModeUnlisted,
   RcddModeListUnread
} RCDD_MODE_LOOKUP;

static const VIDEO_MODE_INFORMATION *
RcddModeAt(
   const RCDD_MODE_LIST *List,
   ULONG Index)
{
   ASSERT(List->Modes != NULL);
   ASSERT(Index < List->Count);
   ASSERT(List->Stride >= sizeof(VIDEO_MODE_INFORMATION));
   return (const VIDEO_MODE_INFORMATION *)((const UCHAR *)List->Modes + (SIZE_T)Index * List->Stride);
}

static VOID
RcddFreeModeList(
   RCDD_MODE_LIST *List)
{
   if (List->Modes != NULL)
      EngFreeMem(List->Modes);
   List->Modes = NULL;
   List->Count = 0;
}

/* FALSE when the device does not give its list; a device without modes gives an empty one */
static BOOL
RcddReadModeList(
   HANDLE Driver,
   RCDD_MODE_LIST *List)
{
   VIDEO_NUM_MODES Number;
   DWORD Returned;
   ULONG Bytes;

   List->Modes = NULL;
   List->Count = 0;
   List->Stride = sizeof(VIDEO_MODE_INFORMATION);

   if (W32kWddmHandOverEngineInterface() != NULL)
   {
      struct _RCDD_DXGK_ADAPTER *Adapter = RcddDxgkGetAdapter(Driver);
      DWORD Stride;

      if (Adapter == NULL)
         return FALSE;
      List->Count = RcddDxgkGetModes(Adapter, &List->Modes, &Stride);
      List->Stride = Stride;
      ASSERT(List->Modes == NULL || List->Count != 0);
      return List->Modes != NULL;
   }

   RtlZeroMemory(&Number, sizeof(Number));
   if (EngDeviceIoControl(Driver, IOCTL_VIDEO_QUERY_NUM_AVAIL_MODES, NULL, 0, &Number, sizeof(Number), &Returned) != 0 ||
       Returned < sizeof(Number))
   {
      return FALSE;
   }
   if (Number.NumModes == 0)
      return TRUE;
   if (Number.ModeInformationLength < sizeof(VIDEO_MODE_INFORMATION) ||
       Number.NumModes > MAXULONG / Number.ModeInformationLength)
   {
      return FALSE;
   }

   Bytes = Number.NumModes * Number.ModeInformationLength;
   List->Modes = EngAllocMem(0, Bytes, ALLOC_TAG);
   if (List->Modes == NULL)
      return FALSE;
   if (EngDeviceIoControl(Driver, IOCTL_VIDEO_QUERY_AVAIL_MODES, NULL, 0, List->Modes, Bytes, &Returned) != 0 ||
       Returned < Bytes)
   {
      RcddFreeModeList(List);
      return FALSE;
   }
   List->Count = Number.NumModes;
   List->Stride = Number.ModeInformationLength;
   return TRUE;
}

/* GDI draws the primary itself: a graphics mode of one plane of 32 bits per pixel */
static BOOL
RcddModeIsUsable(
   const VIDEO_MODE_INFORMATION *Mode)
{
   return Mode->Length >= sizeof(VIDEO_MODE_INFORMATION) &&
          (Mode->AttributeFlags & VIDEO_MODE_GRAPHICS) &&
          Mode->NumberOfPlanes == 1 &&
          Mode->BitsPerPlane == 32 &&
          Mode->VisScreenWidth != 0 && Mode->VisScreenWidth <= MAXLONG &&
          Mode->VisScreenHeight != 0 && Mode->VisScreenHeight <= MAXLONG &&
          Mode->ScreenStride >= (ULONGLONG)Mode->VisScreenWidth * 4;
}

static ULONG
RcddModeOrientation(
   const VIDEO_MODE_INFORMATION *Mode)
{
   if (!(Mode->DriverSpecificAttributeFlags & DXGK_DISP_DRIVERSPEC_SYSMEM_FB))
      return DMDO_DEFAULT;
   return DXGK_DISP_DRIVERSPEC_ORIENTATION(Mode->DriverSpecificAttributeFlags);
}

/* A display frequency of 0 or 1 asks for the default of the hardware */
static BOOL
RcddModeMatches(
   const DEVMODEW *DevMode,
   const VIDEO_MODE_INFORMATION *Mode)
{
   ULONG Orientation = (DevMode->dmFields & DM_DISPLAYORIENTATION) ? DevMode->dmDisplayOrientation : DMDO_DEFAULT;

   return DevMode->dmPelsWidth == Mode->VisScreenWidth &&
          DevMode->dmPelsHeight == Mode->VisScreenHeight &&
          (DevMode->dmBitsPerPel == 0 || DevMode->dmBitsPerPel == Mode->BitsPerPlane * Mode->NumberOfPlanes) &&
          (DevMode->dmDisplayFrequency <= 1 || DevMode->dmDisplayFrequency == Mode->Frequency) &&
          Orientation == RcddModeOrientation(Mode);
}

/* The first usable mode when nothing is asked for; otherwise the first match of the scan asked for, else the first match */
static const VIDEO_MODE_INFORMATION *
RcddSelectMode(
   const RCDD_MODE_LIST *List,
   const DEVMODEW *DevMode)
{
   BOOL Unspecified = DevMode->dmPelsWidth == 0 && DevMode->dmPelsHeight == 0 &&
                      DevMode->dmBitsPerPel == 0 && DevMode->dmDisplayFrequency == 0;
   BOOL Interlaced = (DevMode->dmFields & DM_DISPLAYFLAGS) && (DevMode->dmDisplayFlags & DM_INTERLACED);
   const VIDEO_MODE_INFORMATION *Candidate = NULL;
   ULONG Index;

   for (Index = 0; Index < List->Count; Index++)
   {
      const VIDEO_MODE_INFORMATION *Mode = RcddModeAt(List, Index);

      if (!RcddModeIsUsable(Mode))
         continue;
      if (Unspecified)
         return Mode;
      if (!RcddModeMatches(DevMode, Mode))
         continue;
      if (!Interlaced == !(Mode->AttributeFlags & VIDEO_MODE_INTERLACED))
         return Mode;
      if (Candidate == NULL)
         Candidate = Mode;
   }
   return Candidate;
}

/* Millimetres of a number of pixels at a logical resolution, to the nearest */
static ULONG
RcddMicrometres(
   ULONG Pixels,
   ULONG Dpi)
{
   ULONGLONG Micrometres;

   ASSERT(Dpi != 0);
   Micrometres = ((ULONGLONG)Pixels * 25400 + Dpi / 2) / Dpi;
   ASSERT(Micrometres <= MAXLONG);
   return (ULONG)-(LONG)Micrometres;
}

static VOID
RcddSetChroma(
   CIECHROMA *Chroma,
   LONG X,
   LONG Y,
   LONG Luminance)
{
   Chroma->x = X;
   Chroma->y = Y;
   Chroma->Y = Luminance;
}

/*
 * The monitor's colors as the device reports them, else the NTSC primaries and
 * white; the device gives every value times 10000, GDI a luminance of 0 to 100.
 */
static VOID
RcddDescribeColors(
   PRCDD_PDEV Pdev,
   COLORINFO *Colors)
{
   VIDEO_COLOR_CAPABILITIES Capabilities;
   DWORD Returned = 0;
   LONG Gamma;

   RtlZeroMemory(&Capabilities, sizeof(Capabilities));
   /* TODO: the colors of the monitor are not taken from the display driver interface of a handed-over graphics kernel */
   if (Pdev->DxgkAdapter == NULL &&
       EngDeviceIoControl(Pdev->hDriver, IOCTL_VIDEO_QUERY_COLOR_CAPABILITIES, NULL, 0, &Capabilities,
                          sizeof(Capabilities), &Returned) == 0 &&
       Returned >= sizeof(Capabilities) && Capabilities.Length >= sizeof(Capabilities))
   {
      RcddSetChroma(&Colors->Red, Capabilities.RedChromaticity_x, Capabilities.RedChromaticity_y, 0);
      RcddSetChroma(&Colors->Green, Capabilities.GreenChromaticity_x, Capabilities.GreenChromaticity_y, 0);
      RcddSetChroma(&Colors->Blue, Capabilities.BlueChromaticity_x, Capabilities.BlueChromaticity_y, 0);
      RcddSetChroma(&Colors->AlignmentWhite, Capabilities.WhiteChromaticity_x, Capabilities.WhiteChromaticity_y,
                    (Capabilities.WhiteChromaticity_Y + 50) / 100);
      Gamma = Capabilities.WhiteGamma != 0 ? Capabilities.WhiteGamma : RCDD_NTSC_GAMMA;
      if ((Capabilities.AttributeFlags & VIDEO_DEVICE_COLOR) && Capabilities.RedGamma != 0 &&
          Capabilities.GreenGamma != 0 && Capabilities.BlueGamma != 0)
      {
         Colors->RedGamma = Capabilities.RedGamma;
         Colors->GreenGamma = Capabilities.GreenGamma;
         Colors->BlueGamma = Capabilities.BlueGamma;
      }
      else
      {
         Colors->RedGamma = Gamma;
         Colors->GreenGamma = Gamma;
         Colors->BlueGamma = Gamma;
      }
      return;
   }

   RcddSetChroma(&Colors->Red, 6700, 3300, 0);
   RcddSetChroma(&Colors->Green, 2100, 7100, 0);
   RcddSetChroma(&Colors->Blue, 1400, 800, 0);
   RcddSetChroma(&Colors->AlignmentWhite, 3101, 3162, RCDD_WHITE_LUMINANCE);
   Colors->RedGamma = RCDD_NTSC_GAMMA;
   Colors->GreenGamma = RCDD_NTSC_GAMMA;
   Colors->BlueGamma = RCDD_NTSC_GAMMA;
}

/* GDI zeroes both structures before it enables the device; only the members a display uses are set */
static VOID
RcddDescribeDevice(
   PRCDD_PDEV Pdev,
   const VIDEO_MODE_INFORMATION *Mode,
   ULONG Dpi,
   PGDIINFO GdiInfo,
   PDEVINFO DevInfo)
{
   GdiInfo->ulVersion = GDI_DRIVER_VERSION;
   GdiInfo->ulTechnology = DT_RASDISPLAY;
   GdiInfo->ulHorzSize = RcddMicrometres(Mode->VisScreenWidth, Dpi);
   GdiInfo->ulVertSize = RcddMicrometres(Mode->VisScreenHeight, Dpi);
   GdiInfo->ulHorzRes = Mode->VisScreenWidth;
   GdiInfo->ulVertRes = Mode->VisScreenHeight;
   GdiInfo->cBitsPixel = Mode->BitsPerPlane;
   GdiInfo->cPlanes = Mode->NumberOfPlanes;
   GdiInfo->ulNumColors = (ULONG)-1;
   GdiInfo->ulLogPixelsX = Dpi;
   GdiInfo->ulLogPixelsY = Dpi;
   GdiInfo->flTextCaps = TC_RA_ABLE;
   GdiInfo->ulDACRed = Mode->NumberRedBits;
   GdiInfo->ulDACGreen = Mode->NumberGreenBits;
   GdiInfo->ulDACBlue = Mode->NumberBlueBits;
   GdiInfo->ulAspectX = RCDD_PIXEL_ASPECT;
   GdiInfo->ulAspectY = RCDD_PIXEL_ASPECT;
   GdiInfo->ulAspectXY = RCDD_PIXEL_ASPECT_DIAGONAL;
   GdiInfo->xStyleStep = 1;
   GdiInfo->yStyleStep = 1;
   GdiInfo->denStyleStep = 3;
   RcddDescribeColors(Pdev, &GdiInfo->ciDevice);
   GdiInfo->ulPrimaryOrder = PRIMARY_ORDER_CBA;
   GdiInfo->ulHTPatternSize = HT_PATSIZE_4x4_M;
   GdiInfo->ulHTOutputFormat = HT_FORMAT_32BPP;
   GdiInfo->flHTFlags = HT_FLAG_ADDITIVE_PRIMS;
   GdiInfo->ulVRefresh = Mode->Frequency;
   GdiInfo->ulBltAlignment = 1;

   DevInfo->flGraphicsCaps2 = GCAPS2_SYNCFLUSH | GCAPS2_SYNCTIMER;
   DevInfo->iDitherFormat = BMF_32BPP;
}

BOOL
RcddInitScreenInfo(
   PRCDD_PDEV ppdev,
   LPDEVMODEW pDevMode,
   PGDIINFO pGdiInfo,
   PDEVINFO pDevInfo)
{
   const VIDEO_MODE_INFORMATION *Mode;
   RCDD_MODE_LIST List;
   ULONG Dpi;

   ASSERT(ppdev != NULL);
   ASSERT(pDevMode != NULL);

   if (!RcddReadModeList(ppdev->hDriver, &List))
      return FALSE;
   Mode = RcddSelectMode(&List, pDevMode);
   if (Mode == NULL)
   {
      RcddFreeModeList(&List);
      return FALSE;
   }
   ASSERT(RcddModeIsUsable(Mode));

   ppdev->ModeIndex = Mode->ModeIndex;
   ppdev->Orientation = RcddModeOrientation(Mode);
   ppdev->Frequency = Mode->Frequency;
   ppdev->Interlaced = (Mode->AttributeFlags & VIDEO_MODE_INTERLACED) != 0;
   ppdev->ScreenWidth = Mode->VisScreenWidth;
   ppdev->ScreenHeight = Mode->VisScreenHeight;
   ppdev->ScreenDelta = Mode->ScreenStride;
   ppdev->BitsPerPixel = (BYTE)(Mode->BitsPerPlane * Mode->NumberOfPlanes);
   ppdev->RedMask = Mode->RedMask;
   ppdev->GreenMask = Mode->GreenMask;
   ppdev->BlueMask = Mode->BlueMask;

   Dpi = ((pDevMode->dmFields & DM_LOGPIXELS) && pDevMode->dmLogPixels != 0) ? pDevMode->dmLogPixels : RCDD_LOGICAL_DPI;
   RcddDescribeDevice(ppdev, Mode, Dpi, pGdiInfo, pDevInfo);
   RcddFreeModeList(&List);

   /* A turned display refuses the shape for the hardware pointer, so the compositor or GDI has to draw it */
   if (ppdev->Orientation == DMDO_DEFAULT)
      RcddInitHardwarePointer(ppdev);
   if (ppdev->HwPointerSupported)
      pDevInfo->flGraphicsCaps |= GCAPS_ASYNCMOVE;
   return TRUE;
}

BOOL
RcddInitDefaultPalette(
   PRCDD_PDEV ppdev,
   PDEVINFO pDevInfo)
{
   ASSERT(ppdev->BitsPerPixel == 32);
   ppdev->DefaultPalette = EngCreatePalette(PAL_BITFIELDS, 0, NULL, ppdev->RedMask, ppdev->GreenMask, ppdev->BlueMask);
   pDevInfo->hpalDefault = ppdev->DefaultPalette;
   return ppdev->DefaultPalette != NULL;
}

static VOID
RcddDescribeMode(
   const VIDEO_MODE_INFORMATION *Mode,
   DEVMODEW *DevMode)
{
   RtlZeroMemory(DevMode, sizeof(*DevMode));
   RtlCopyMemory(DevMode->dmDeviceName, DEVICE_NAME, sizeof(DEVICE_NAME));
   DevMode->dmSpecVersion = DM_SPECVERSION;
   DevMode->dmDriverVersion = DM_SPECVERSION;
   DevMode->dmSize = sizeof(*DevMode);
   DevMode->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_DISPLAYFLAGS;
   DevMode->dmBitsPerPel = Mode->BitsPerPlane * Mode->NumberOfPlanes;
   DevMode->dmPelsWidth = Mode->VisScreenWidth;
   DevMode->dmPelsHeight = Mode->VisScreenHeight;
   DevMode->dmDisplayFrequency = Mode->Frequency;
   DevMode->dmDisplayFlags = (Mode->AttributeFlags & VIDEO_MODE_INTERLACED) ? DM_INTERLACED : 0;
   if (Mode->DriverSpecificAttributeFlags & DXGK_DISP_DRIVERSPEC_SYSMEM_FB)
   {
      DevMode->dmFields |= DM_DISPLAYORIENTATION;
      DevMode->dmDisplayOrientation = RcddModeOrientation(Mode);
   }
}

/* The bytes all the modes take when there is no buffer, else the bytes of the whole modes written; 0 on an error */
ULONG APIENTRY
RcddGetModes(
   IN HANDLE hDriver,
   IN ULONG cjSize,
   OUT DEVMODEW *pdm)
{
   RCDD_MODE_LIST List;
   DEVMODEW *Next = pdm;
   ULONG Usable = 0;
   ULONG Written = 0;
   ULONG Index;

   if (!RcddReadModeList(hDriver, &List))
      return 0;

   for (Index = 0; Index < List.Count; Index++)
   {
      const VIDEO_MODE_INFORMATION *Mode = RcddModeAt(&List, Index);

      if (!RcddModeIsUsable(Mode))
         continue;
      Usable++;
      if (pdm == NULL)
         continue;
      if (cjSize - Written < sizeof(DEVMODEW))
         break;
      RcddDescribeMode(Mode, Next);
      Next++;
      Written += sizeof(DEVMODEW);
   }
   RcddFreeModeList(&List);

   if (pdm != NULL)
      return Written;
   return Usable <= MAXULONG / sizeof(DEVMODEW) ? Usable * sizeof(DEVMODEW) : 0;
}

/* The index the mode of the PDEV, size, depth, rate, scan and orientation, has in the list the device gives now */
static RCDD_MODE_LOOKUP
RcddLookUpPdevMode(
   PRCDD_PDEV Pdev)
{
   RCDD_MODE_LOOKUP Result = RcddModeUnlisted;
   RCDD_MODE_LIST List;
   ULONG Index;

   if (!RcddReadModeList(Pdev->hDriver, &List))
      return RcddModeListUnread;

   for (Index = 0; Index < List.Count; Index++)
   {
      const VIDEO_MODE_INFORMATION *Mode = RcddModeAt(&List, Index);

      if (RcddModeIsUsable(Mode) &&
          Mode->VisScreenWidth == Pdev->ScreenWidth &&
          Mode->VisScreenHeight == Pdev->ScreenHeight &&
          Mode->BitsPerPlane * Mode->NumberOfPlanes == Pdev->BitsPerPixel &&
          Mode->Frequency == Pdev->Frequency &&
          !(Mode->AttributeFlags & VIDEO_MODE_INTERLACED) == !Pdev->Interlaced &&
          RcddModeOrientation(Mode) == Pdev->Orientation)
      {
         Pdev->ModeIndex = Mode->ModeIndex;
         Result = RcddModeListed;
         break;
      }
   }
   RcddFreeModeList(&List);
   return Result;
}

BOOL
RcddSetMode(
   PRCDD_PDEV Pdev)
{
   DWORD Returned;

   return EngDeviceIoControl(Pdev->hDriver, IOCTL_VIDEO_SET_CURRENT_MODE, &Pdev->ModeIndex, sizeof(Pdev->ModeIndex),
                             NULL, 0, &Returned) == 0;
}

/*
 * Enabling sets the mode of the PDEV again and shows the whole primary, whose
 * scan-out is unknown; disabling hands the device back in its default state.
 */
BOOL APIENTRY
RcddAssertMode(
   IN DHPDEV dhpdev,
   IN BOOL bEnable)
{
   PRCDD_PDEV Pdev = (PRCDD_PDEV)dhpdev;
   DWORD Returned;

   ASSERT(Pdev != NULL);

   if (Pdev->DxgkAdapter != NULL)
   {
      /* TODO: the source is neither disabled nor re-enabled in the graphics kernel on a mode switch */
      if (bEnable)
         RcddPresent(Pdev, NULL);
      return TRUE;
   }

   if (!bEnable)
      return EngDeviceIoControl(Pdev->hDriver, IOCTL_VIDEO_RESET_DEVICE, NULL, 0, NULL, 0, &Returned) == 0;

   if (!RcddSetMode(Pdev))
   {
      switch (RcddLookUpPdevMode(Pdev))
      {
         case RcddModeUnlisted:
            /* The display change that took the mode off the list sets another one */
            return TRUE;

         case RcddModeListUnread:
            /* FIXME: the contract does not let an enable fail; the caller tries again */
            return FALSE;

         case RcddModeListed:
            if (!RcddSetMode(Pdev))
               return FALSE;
            break;
      }
   }

   RcddRemapSurface(Pdev);
   RcddPresent(Pdev, NULL);
   return TRUE;
}
