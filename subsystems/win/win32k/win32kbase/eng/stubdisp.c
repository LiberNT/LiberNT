/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The display in memory of a session that does not own the console
 * COPYRIGHT:   Copyright 2026 Ahmed Arif <arif193@gmail.com>
 */

#include "engp.h"

#define STUB_TAG 'tS3W'
#define STUB_WIDTH 1024
#define STUB_HEIGHT 768
#define STUB_BITS_PER_PEL 32
#define STUB_REFRESH_HZ 60
#define STUB_DEFAULT_DPI 96

typedef struct _STUB_PDEV
{
    HDEV Hdev;
    HPALETTE Palette;
    HSURF Surface;
    ULONG Width;
    ULONG Height;
} STUB_PDEV, *PSTUB_PDEV;

C_ASSERT(STUB_BITS_PER_PEL == 32);
C_ASSERT(((ULONGLONG)STUB_WIDTH * (STUB_BITS_PER_PEL / 8)) <= MAXLONG);

/* The sizes in the order Windows 11 lists them; the display runs in the first one */
static const SIZE StubSizes[] =
{
    { STUB_WIDTH, STUB_HEIGHT }, { 640, 480 }, { 800, 600 }, { 1152, 864 }, { 1280, 768 }, { 1280, 800 }, { 1280, 1024 },
    { 1440, 900 }, { 1600, 1200 }, { 1680, 1050 }, { 1856, 1392 }, { 1920, 1200 }, { 2560, 1600 }, { 1600, 768 },
    { 1600, 900 }, { 1920, 1080 }, { 1024, 600 }, { 1366, 768 }
};

static
VOID
StubFillMode(
    _Out_ PDEVMODEW Mode,
    _In_ const SIZE *Size)
{
    RtlZeroMemory(Mode, sizeof(*Mode));
    Mode->dmSpecVersion = DM_SPECVERSION;
    Mode->dmDriverVersion = DM_SPECVERSION;
    Mode->dmSize = sizeof(*Mode);
    Mode->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_DISPLAYFLAGS |
                     DM_DISPLAYORIENTATION;
    Mode->dmBitsPerPel = STUB_BITS_PER_PEL;
    Mode->dmPelsWidth = Size->cx;
    Mode->dmPelsHeight = Size->cy;
    Mode->dmDisplayFrequency = STUB_REFRESH_HZ;
}

static
BOOLEAN
StubIsListedMode(
    _In_ const DEVMODEW *Mode)
{
    if ((Mode->dmFields & DM_PELSWIDTH) && (Mode->dmPelsWidth != 0) && (Mode->dmPelsWidth != STUB_WIDTH))
        return FALSE;
    if ((Mode->dmFields & DM_PELSHEIGHT) && (Mode->dmPelsHeight != 0) && (Mode->dmPelsHeight != STUB_HEIGHT))
        return FALSE;
    if ((Mode->dmFields & DM_BITSPERPEL) && (Mode->dmBitsPerPel != 0) && (Mode->dmBitsPerPel != STUB_BITS_PER_PEL))
        return FALSE;
    return TRUE;
}

static
ULONG
APIENTRY
StubGetModes(
    _In_ HANDLE hDriver,
    _In_ ULONG cjSize,
    _Out_writes_bytes_opt_(cjSize) DEVMODEW *pdm)
{
    ULONG Count = cjSize / sizeof(DEVMODEW);
    ULONG Index;

    UNREFERENCED_PARAMETER(hDriver);

    if (pdm == NULL)
        return ARRAYSIZE(StubSizes) * sizeof(DEVMODEW);

    Count = min(Count, ARRAYSIZE(StubSizes));
    for (Index = 0; Index < Count; Index++)
        StubFillMode(&pdm[Index], &StubSizes[Index]);
    return Count * sizeof(DEVMODEW);
}

static
VOID
StubFillGdiInfo(
    _In_ const DEVMODEW *Mode,
    _In_ ULONG Width,
    _In_ ULONG Height,
    _Out_ GDIINFO *GdiInfo)
{
    ULONG Dpi = ((Mode->dmFields & DM_LOGPIXELS) && (Mode->dmLogPixels != 0)) ? Mode->dmLogPixels : STUB_DEFAULT_DPI;

    RtlZeroMemory(GdiInfo, sizeof(*GdiInfo));
    GdiInfo->ulVersion = GDI_DRIVER_VERSION;
    GdiInfo->ulTechnology = DT_RASDISPLAY;
    GdiInfo->ulHorzSize = (Width * 254 + Dpi * 5) / (Dpi * 10);
    GdiInfo->ulVertSize = (Height * 254 + Dpi * 5) / (Dpi * 10);
    GdiInfo->ulHorzRes = Width;
    GdiInfo->ulVertRes = Height;
    GdiInfo->cBitsPixel = STUB_BITS_PER_PEL;
    GdiInfo->cPlanes = 1;
    GdiInfo->ulNumColors = (ULONG)-1;
    GdiInfo->ulLogPixelsX = Dpi;
    GdiInfo->ulLogPixelsY = Dpi;
    GdiInfo->flTextCaps = TC_RA_ABLE;
    GdiInfo->ulDACRed = 8;
    GdiInfo->ulDACGreen = 8;
    GdiInfo->ulDACBlue = 8;
    GdiInfo->ulAspectX = 0x24;
    GdiInfo->ulAspectY = 0x24;
    GdiInfo->ulAspectXY = 0x33;
    GdiInfo->xStyleStep = 1;
    GdiInfo->yStyleStep = 1;
    GdiInfo->denStyleStep = 3;
    GdiInfo->szlPhysSize.cx = (LONG)Width;
    GdiInfo->szlPhysSize.cy = (LONG)Height;
    /* sRGB primaries and D65 white (IEC 61966-2-1), in units of 1/10000 */
    GdiInfo->ciDevice.Red.x = 6400;
    GdiInfo->ciDevice.Red.y = 3300;
    GdiInfo->ciDevice.Green.x = 3000;
    GdiInfo->ciDevice.Green.y = 6000;
    GdiInfo->ciDevice.Blue.x = 1500;
    GdiInfo->ciDevice.Blue.y = 600;
    GdiInfo->ciDevice.AlignmentWhite.x = 3127;
    GdiInfo->ciDevice.AlignmentWhite.y = 3290;
    GdiInfo->ciDevice.AlignmentWhite.Y = 10000;
    GdiInfo->ciDevice.RedGamma = 22000;
    GdiInfo->ciDevice.GreenGamma = 22000;
    GdiInfo->ciDevice.BlueGamma = 22000;
    GdiInfo->ulPrimaryOrder = PRIMARY_ORDER_CBA;
    GdiInfo->ulHTPatternSize = HT_PATSIZE_4x4_M;
    GdiInfo->ulHTOutputFormat = HT_FORMAT_32BPP;
    GdiInfo->flHTFlags = HT_FLAG_ADDITIVE_PRIMS;
    GdiInfo->ulVRefresh = STUB_REFRESH_HZ;
    GdiInfo->ulPanningHorzRes = Width;
    GdiInfo->ulPanningVertRes = Height;
    GdiInfo->ulPhysicalPixelCharacteristics = PPC_DEFAULT;
    GdiInfo->ulPhysicalPixelGamma = PPG_DEFAULT;
}

static
DHPDEV
APIENTRY
StubEnablePDEV(
    _In_ DEVMODEW *pdm,
    _In_ LPWSTR pwszLogAddress,
    _In_ ULONG cPat,
    _Out_opt_ HSURF *phsurfPatterns,
    _In_ ULONG cjCaps,
    _Out_writes_bytes_(cjCaps) ULONG *pdevcaps,
    _In_ ULONG cjDevInfo,
    _Out_writes_bytes_(cjDevInfo) DEVINFO *pdi,
    _In_ HDEV hdev,
    _In_ LPWSTR pwszDeviceName,
    _In_ HANDLE hDriver)
{
    PSTUB_PDEV Pdev;

    UNREFERENCED_PARAMETER(pwszLogAddress);
    UNREFERENCED_PARAMETER(cPat);
    UNREFERENCED_PARAMETER(phsurfPatterns);
    UNREFERENCED_PARAMETER(hdev);
    UNREFERENCED_PARAMETER(pwszDeviceName);
    UNREFERENCED_PARAMETER(hDriver);

    if ((pdm == NULL) || (pdevcaps == NULL) || (pdi == NULL) ||
        (cjCaps < sizeof(GDIINFO)) || (cjDevInfo < sizeof(DEVINFO)) || !StubIsListedMode(pdm))
    {
        return NULL;
    }

    Pdev = EngAllocMem(FL_ZERO_MEMORY, sizeof(*Pdev), STUB_TAG);
    if (Pdev == NULL)
        return NULL;

    Pdev->Width = STUB_WIDTH;
    Pdev->Height = STUB_HEIGHT;
    Pdev->Palette = EngCreatePalette(PAL_BITFIELDS, 0, NULL, 0x00FF0000, 0x0000FF00, 0x000000FF);
    if (Pdev->Palette == NULL)
    {
        EngFreeMem(Pdev);
        return NULL;
    }

    StubFillGdiInfo(pdm, Pdev->Width, Pdev->Height, (GDIINFO *)pdevcaps);

    RtlZeroMemory(pdi, sizeof(*pdi));
    pdi->iDitherFormat = BMF_32BPP;
    pdi->hpalDefault = Pdev->Palette;

    ASSERT(Pdev->Surface == NULL);
    return (DHPDEV)Pdev;
}

static
VOID
APIENTRY
StubCompletePDEV(
    _In_ DHPDEV dhpdev,
    _In_ HDEV hdev)
{
    PSTUB_PDEV Pdev = (PSTUB_PDEV)dhpdev;

    ASSERT(Pdev != NULL);
    ASSERT(hdev != NULL);
    /* A display exchange completes the PDEV again with the handle it moves to */
    Pdev->Hdev = hdev;
}

static
HSURF
APIENTRY
StubEnableSurface(
    _In_ DHPDEV dhpdev)
{
    PSTUB_PDEV Pdev = (PSTUB_PDEV)dhpdev;
    SIZEL Size;
    HBITMAP Bitmap;

    ASSERT(Pdev != NULL);
    ASSERT(Pdev->Hdev != NULL);
    ASSERT(Pdev->Surface == NULL);

    Size.cx = (LONG)Pdev->Width;
    Size.cy = (LONG)Pdev->Height;
    Bitmap = EngCreateBitmap(Size, (LONG)(Pdev->Width * (STUB_BITS_PER_PEL / 8)), BMF_32BPP, BMF_TOPDOWN, NULL);
    if (Bitmap == NULL)
        return NULL;

    if (!EngAssociateSurface((HSURF)Bitmap, Pdev->Hdev, 0))
    {
        EngDeleteSurface((HSURF)Bitmap);
        return NULL;
    }

    Pdev->Surface = (HSURF)Bitmap;
    return Pdev->Surface;
}

static
VOID
APIENTRY
StubDisableSurface(
    _In_ DHPDEV dhpdev)
{
    PSTUB_PDEV Pdev = (PSTUB_PDEV)dhpdev;

    ASSERT(Pdev != NULL);
    if (Pdev->Surface == NULL)
        return;

    EngDeleteSurface(Pdev->Surface);
    Pdev->Surface = NULL;
}

static
VOID
APIENTRY
StubDisablePDEV(
    _In_ DHPDEV dhpdev)
{
    PSTUB_PDEV Pdev = (PSTUB_PDEV)dhpdev;

    ASSERT(Pdev != NULL);
    ASSERT(Pdev->Surface == NULL);
    ASSERT(Pdev->Palette != NULL);

    EngDeletePalette(Pdev->Palette);
    EngFreeMem(Pdev);
}

static DRVFN StubFunctions[] =
{
    { INDEX_DrvEnablePDEV, (PFN)StubEnablePDEV },
    { INDEX_DrvCompletePDEV, (PFN)StubCompletePDEV },
    { INDEX_DrvDisablePDEV, (PFN)StubDisablePDEV },
    { INDEX_DrvEnableSurface, (PFN)StubEnableSurface },
    { INDEX_DrvDisableSurface, (PFN)StubDisableSurface },
    { INDEX_DrvGetModes, (PFN)StubGetModes },
};

BOOL
APIENTRY
W32kStubEnableDriver(
    _In_ ULONG iEngineVersion,
    _In_ ULONG cj,
    _Inout_updates_bytes_(cj) DRVENABLEDATA *pded)
{
    PAGED_CODE();
    ASSERT(iEngineVersion >= DDI_DRIVER_VERSION_NT5_01);
    ASSERT(cj >= sizeof(DRVENABLEDATA));

    pded->iDriverVersion = DDI_DRIVER_VERSION_NT5_01;
    pded->c = ARRAYSIZE(StubFunctions);
    pded->pdrvfn = StubFunctions;
    return TRUE;
}
