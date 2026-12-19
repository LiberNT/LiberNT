/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ChangeDisplaySettingsEx accepts partial DEVMODEW requests (such as refresh rate alone) matching Windows 11
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/user/ntuser/display.c"
#include <hostrt.h>

static SERVERINFO MockServerInfo;
PSERVERINFO gpsi = &MockServerInfo;

static GRAPHICS_DEVICE PrimaryDevice;
static GRAPHICS_DEVICE SecondaryDevice;
static DEVMODEW CurrentPrimaryMode;
static DEVMODEW CurrentSecondaryMode;
static PDEVOBJ PrimaryPdev;
static PDEVOBJ SecondaryPdev;
static struct
{
    MDEVOBJ Base;
    MDEVDISPLAY Dev[2];
} MockMdev;
PMDEVOBJ gpmdev = &MockMdev.Base;

static DEVMODEW LastProbedMode;
static int ProbeCount;

static const struct
{
    DWORD Width;
    DWORD Height;
    DWORD Bits;
    DWORD Freq;
} SupportedModes[] =
{
    { 1920, 1080, 32, 55 },
    { 1920, 1080, 32, 60 },
    { 1920, 1080, 32, 120 },
    { 2560, 1440, 32, 60 },
    { 2560, 1440, 32, 144 },
};

PPDEVOBJ
NTAPI
EngpGetPDEV(
    _In_opt_ PUNICODE_STRING pustrDevice)
{
    PPDEVOBJ Device = &PrimaryPdev;

    if (pustrDevice != NULL && pustrDevice->Buffer != NULL &&
        wcscmp(pustrDevice->Buffer, SecondaryDevice.szWinDeviceName) == 0)
    {
        Device = &SecondaryPdev;
    }
    PDEVOBJ_vReference(Device);
    return Device;
}

PGRAPHICS_DEVICE
NTAPI
EngpFindGraphicsDevice(
    _In_opt_ PUNICODE_STRING pustrDevice,
    _In_ ULONG iDevNum)
{
    UNREFERENCED_PARAMETER(iDevNum);
    if (pustrDevice != NULL && pustrDevice->Buffer != NULL &&
        wcscmp(pustrDevice->Buffer, SecondaryDevice.szWinDeviceName) == 0)
    {
        return &SecondaryDevice;
    }
    return &PrimaryDevice;
}

VOID
NTAPI
PDEVOBJ_vRelease(
    _Inout_ PPDEVOBJ ppdev)
{
    ASSERT(ppdev->cPdevRefs > 1);
    --ppdev->cPdevRefs;
}

PPDEVOBJ
MultiPrimaryDisplay(
    _In_ PMDEVOBJ pmdev)
{
    HOST_CHECK(pmdev == gpmdev && pmdev->cDev == 2);
    return &PrimaryPdev;
}

BOOL
NTAPI
PDEVOBJ_bIsScaled(
    _In_ PPDEVOBJ ppdev)
{
    HOST_CHECK(ppdev == &PrimaryPdev || ppdev == &SecondaryPdev);
    return FALSE;
}

VOID
NTAPI
PDEVOBJ_vRefreshModeList(
    PPDEVOBJ ppdev)
{
    UNREFERENCED_PARAMETER(ppdev);
}

BOOL
LDEVOBJ_bProbeAndCaptureDevmode(
    _Inout_ PGRAPHICS_DEVICE pGraphicsDevice,
    _In_ PDEVMODEW RequestedMode,
    _Out_ PDEVMODEW *pSelectedMode,
    _In_ BOOL bSearchClosestMode)
{
    ULONG i;

    const DEVMODEW *Current = (pGraphicsDevice == &SecondaryDevice) ? &CurrentSecondaryMode : &CurrentPrimaryMode;

    UNREFERENCED_PARAMETER(bSearchClosestMode);
    LastProbedMode = *RequestedMode;
    ProbeCount++;

    for (i = 0; i < RTL_NUMBER_OF(SupportedModes); i++)
    {
        DWORD Width = (RequestedMode->dmFields & DM_PELSWIDTH) ? RequestedMode->dmPelsWidth : Current->dmPelsWidth;
        DWORD Height = (RequestedMode->dmFields & DM_PELSHEIGHT) ? RequestedMode->dmPelsHeight : Current->dmPelsHeight;
        DWORD Bits = (RequestedMode->dmFields & DM_BITSPERPEL) ? RequestedMode->dmBitsPerPel : Current->dmBitsPerPel;
        DWORD Freq = (RequestedMode->dmFields & DM_DISPLAYFREQUENCY) ? RequestedMode->dmDisplayFrequency : Current->dmDisplayFrequency;

        if (SupportedModes[i].Width == Width &&
            SupportedModes[i].Height == Height &&
            SupportedModes[i].Bits == Bits &&
            SupportedModes[i].Freq == Freq)
        {
            PDEVMODEW Copy = ExAllocatePoolWithTag(PagedPool, sizeof(*Copy), GDITAG_DEVMODE);

            if (Copy == NULL)
            {
                *pSelectedMode = NULL;
                return FALSE;
            }
            *Copy = *Current;
            Copy->dmPelsWidth = SupportedModes[i].Width;
            Copy->dmPelsHeight = SupportedModes[i].Height;
            Copy->dmBitsPerPel = SupportedModes[i].Bits;
            Copy->dmDisplayFrequency = SupportedModes[i].Freq;
            *pSelectedMode = Copy;
            return TRUE;
        }
    }

    *pSelectedMode = NULL;
    return FALSE;
}

static VOID
InitMockState(
    _In_ ULONG DisplayCount)
{
    RtlZeroMemory(&MockServerInfo, sizeof(MockServerInfo));
    MockServerInfo.BitCount = 32;

    RtlZeroMemory(&PrimaryDevice, sizeof(PrimaryDevice));
    wcscpy(PrimaryDevice.szWinDeviceName, L"\\\\.\\DISPLAY1");
    PrimaryDevice.StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP | DISPLAY_DEVICE_PRIMARY_DEVICE;

    RtlZeroMemory(&SecondaryDevice, sizeof(SecondaryDevice));
    wcscpy(SecondaryDevice.szWinDeviceName, L"\\\\.\\DISPLAY2");
    SecondaryDevice.StateFlags = DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;

    RtlZeroMemory(&CurrentPrimaryMode, sizeof(CurrentPrimaryMode));
    CurrentPrimaryMode.dmSize = sizeof(DEVMODEW);
    CurrentPrimaryMode.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
    CurrentPrimaryMode.dmPelsWidth = 1920;
    CurrentPrimaryMode.dmPelsHeight = 1080;
    CurrentPrimaryMode.dmBitsPerPel = 32;
    CurrentPrimaryMode.dmDisplayFrequency = 55;

    CurrentSecondaryMode = CurrentPrimaryMode;
    CurrentSecondaryMode.dmPelsWidth = 2560;
    CurrentSecondaryMode.dmPelsHeight = 1440;
    CurrentSecondaryMode.dmDisplayFrequency = 60;

    RtlZeroMemory(&PrimaryPdev, sizeof(PrimaryPdev));
    PrimaryPdev.cPdevRefs = 1;
    PrimaryPdev.pGraphicsDevice = &PrimaryDevice;
    PrimaryPdev.pdmwDev = &CurrentPrimaryMode;

    RtlZeroMemory(&SecondaryPdev, sizeof(SecondaryPdev));
    SecondaryPdev.cPdevRefs = 1;
    SecondaryPdev.pGraphicsDevice = &SecondaryDevice;
    SecondaryPdev.pdmwDev = &CurrentSecondaryMode;

    RtlZeroMemory(&MockMdev, sizeof(MockMdev));
    MockMdev.Base.cDev = DisplayCount;
    MockMdev.Dev[0].ppdev = &PrimaryPdev;
    MockMdev.Dev[1].ppdev = &SecondaryPdev;

    ProbeCount = 0;
    RtlZeroMemory(&LastProbedMode, sizeof(LastProbedMode));
}

int main(void)
{
    DEVMODEW dm;
    UNICODE_STRING SecondaryName;
    LONG Result;

    InitMockState(1);

    /* Refresh rate only (Settings > Display > Refresh rate, LNT-26) */
    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_DISPLAYFREQUENCY;
    dm.dmDisplayFrequency = 120;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL,
                   "DM_DISPLAYFREQUENCY=120 alone returned %d, expected DISP_CHANGE_SUCCESSFUL", (int)Result);
    HOST_CHECK_MSG(LastProbedMode.dmPelsWidth == 1920 && LastProbedMode.dmPelsHeight == 1080 &&
                   LastProbedMode.dmBitsPerPel == 32 && LastProbedMode.dmDisplayFrequency == 120,
                   "DM_DISPLAYFREQUENCY=120 probed %ux%u %ubpp %uHz",
                   (unsigned int)LastProbedMode.dmPelsWidth, (unsigned int)LastProbedMode.dmPelsHeight,
                   (unsigned int)LastProbedMode.dmBitsPerPel, (unsigned int)LastProbedMode.dmDisplayFrequency);

    /* Unflagged bogus width/height must be ignored when only DM_DISPLAYFREQUENCY is set */
    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_DISPLAYFREQUENCY;
    dm.dmPelsWidth = 1;
    dm.dmPelsHeight = 1;
    dm.dmDisplayFrequency = 60;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL,
                   "DM_DISPLAYFREQUENCY=60 with unflagged 1x1 returned %d", (int)Result);

    /* Individual valid fields and dmFields == 0 all succeed on Windows 11 */
    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_BITSPERPEL;
    dm.dmBitsPerPel = 32;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "DM_BITSPERPEL=32 alone returned %d", (int)Result);

    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_PELSWIDTH;
    dm.dmPelsWidth = 1920;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "DM_PELSWIDTH=1920 alone returned %d", (int)Result);

    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_PELSHEIGHT;
    dm.dmPelsHeight = 1080;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "DM_PELSHEIGHT=1080 alone returned %d", (int)Result);

    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = 0;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "dmFields=0 returned %d", (int)Result);

    /* Explicitly flagged zero values return DISP_CHANGE_BADMODE on Windows 11 */
    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_DISPLAYFREQUENCY;
    dm.dmDisplayFrequency = 0;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_BADMODE, "DM_DISPLAYFREQUENCY=0 returned %d", (int)Result);

    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_PELSWIDTH;
    dm.dmPelsWidth = 0;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_BADMODE, "DM_PELSWIDTH=0 returned %d", (int)Result);

    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_PELSHEIGHT;
    dm.dmPelsHeight = 0;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_BADMODE, "DM_PELSHEIGHT=0 returned %d", (int)Result);

    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_BITSPERPEL;
    dm.dmBitsPerPel = 0;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_BADMODE, "DM_BITSPERPEL=0 returned %d", (int)Result);

    /* Multi-monitor: zeroed width/height with only DM_DISPLAYFREQUENCY must probe the secondary display's own size */
    InitMockState(2);
    RtlInitUnicodeString(&SecondaryName, SecondaryDevice.szWinDeviceName);
    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_DISPLAYFREQUENCY;
    dm.dmDisplayFrequency = 144;
    Result = UserChangeDisplaySettings(&SecondaryName, &dm, CDS_TEST, NULL);
    HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL,
                   "Secondary display DM_DISPLAYFREQUENCY=144 returned %d", (int)Result);
    HOST_CHECK_MSG(ProbeCount == 1 && LastProbedMode.dmPelsWidth == 2560 &&
                   LastProbedMode.dmPelsHeight == 1440 && LastProbedMode.dmDisplayFrequency == 144,
                   "Secondary display DM_DISPLAYFREQUENCY=144 was not probed as 2560x1440@144Hz (probes=%u, %ux%u@%uHz)",
                   (unsigned int)ProbeCount, (unsigned int)LastProbedMode.dmPelsWidth,
                   (unsigned int)LastProbedMode.dmPelsHeight, (unsigned int)LastProbedMode.dmDisplayFrequency);

    InitMockState(2);
    RtlZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    dm.dmFields = DM_DISPLAYFREQUENCY;
    dm.dmDisplayFrequency = 120;
    Result = UserChangeDisplaySettings(NULL, &dm, CDS_TEST, NULL);
    HOST_CHECK(Result == DISP_CHANGE_SUCCESSFUL);
    HOST_CHECK(ProbeCount == 1 && LastProbedMode.dmPelsWidth == 1920 &&
               LastProbedMode.dmPelsHeight == 1080 && LastProbedMode.dmDisplayFrequency == 120);
    HOST_CHECK(PrimaryPdev.cPdevRefs == 1 && SecondaryPdev.cPdevRefs == 1);

    return HOST_CHECK_DONE();
}
