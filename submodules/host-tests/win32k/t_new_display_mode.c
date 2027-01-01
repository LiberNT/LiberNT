/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A display without a saved size starts in the mode its driver laid out for the monitor
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <ntifs.h>
#include "subsystems/win/win32k/gdi/eng/ldevobj.c"
#include <hostrt.h>

static const ULONG Sizes[][2] = { { 640, 480 }, { 1024, 600 }, { 1280, 720 }, { 3840, 2160 }, { 4096, 2160 }, { 1360, 765 } };
#define SIZE_COUNT RTL_NUMBER_OF(Sizes)

static DEVMODEW Saved;
static VIDEO_MODE_INFORMATION Driver;

NTSTATUS EngpGetDisplayDriverParameters(PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm)
{
    *pdm = Saved;
    return STATUS_SUCCESS;
}

DWORD APIENTRY EngDeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    HOST_CHECK(Code == IOCTL_VIDEO_QUERY_CURRENT_MODE && OutSize == sizeof(Driver));
    *Returned = 0;
    if (Driver.VisScreenWidth == 0)
        return ERROR_NOT_READY;
    *(PVIDEO_MODE_INFORMATION)Out = Driver;
    *Returned = sizeof(Driver);
    return ERROR_SUCCESS;
}

PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }

static VOID Run(const char *Case, ULONG SavedWidth, ULONG SavedHeight, ULONG DriverIndex, ULONG DriverRate,
                ULONG AskedWidth, ULONG AskedHeight, ULONG Width, ULONG Height, ULONG Rate)
{
    DEVMODEW Modes[SIZE_COUNT * 2], Asked, *Selected = NULL;
    DEVMODEENTRY Entries[SIZE_COUNT * 2] = { 0 };
    DEVMODEINFO Listed = { 0 };
    GRAPHICS_DEVICE Device = { 0 };
    ULONG i;

    RtlZeroMemory(Modes, sizeof(Modes));
    for (i = 0; i < SIZE_COUNT * 2; i++)
    {
        Modes[i].dmSize = sizeof(DEVMODEW);
        Modes[i].dmBitsPerPel = 32;
        Modes[i].dmPelsWidth = Sizes[i / 2][0];
        Modes[i].dmPelsHeight = Sizes[i / 2][1];
        Modes[i].dmDisplayFrequency = i & 1 ? 120 : 60;
        Entries[i].pdm = &Modes[i];
    }
    Device.pdevmodeInfo = &Listed;
    Device.pDevModeList = Entries;
    Device.cDevModes = SIZE_COUNT * 2;
    RtlZeroMemory(&Saved, sizeof(Saved));
    Saved.dmBitsPerPel = 32;
    Saved.dmDisplayFrequency = 60;
    Saved.dmPelsWidth = SavedWidth;
    Saved.dmPelsHeight = SavedHeight;
    RtlZeroMemory(&Driver, sizeof(Driver));
    if (DriverIndex < SIZE_COUNT)
    {
        Driver.VisScreenWidth = Sizes[DriverIndex][0];
        Driver.VisScreenHeight = Sizes[DriverIndex][1];
        Driver.Frequency = DriverRate;
    }
    RtlZeroMemory(&Asked, sizeof(Asked));
    Asked.dmSize = sizeof(Asked);
    if (AskedWidth != 0)
    {
        Asked.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
        Asked.dmPelsWidth = AskedWidth;
        Asked.dmPelsHeight = AskedHeight;
    }
    HOST_CHECK_MSG(LDEVOBJ_bProbeAndCaptureDevmode(&Device, &Asked, &Selected, AskedWidth == 0), "%s", Case);
    if (Selected == NULL)
        return;
    HOST_CHECK_MSG(Selected->dmPelsWidth == Width && Selected->dmPelsHeight == Height && Selected->dmDisplayFrequency == Rate,
                   "%s: %ux%u at %u Hz, not %ux%u at %u Hz", Case, (ULONG)Selected->dmPelsWidth, (ULONG)Selected->dmPelsHeight,
                   (ULONG)Selected->dmDisplayFrequency, Width, Height, Rate);
    ExFreePoolWithTag(Selected, GDITAG_DEVMODE);
}

/* The size counts first, then the depth, then the refresh rate, in whichever order the driver lists the modes */
static VOID RunClosest(ULONG AskedWidth, ULONG AskedHeight, ULONG AskedRate, ULONG Width, ULONG Height, ULONG Depth, ULONG Rate)
{
    static const ULONG Listed[][4] = { { 2560, 1440, 32, 60 }, { 1280, 1024, 32, 75 }, { 1920, 1080, 16, 144 }, { 1920, 1080, 32, 60 },
                                        { 1920, 1080, 32, 120 } };
    static const UCHAR Orders[][5] = { { 0, 1, 2, 3, 4 }, { 4, 3, 2, 1, 0 }, { 1, 3, 0, 2, 4 }, { 2, 4, 0, 3, 1 } };
    DEVMODEW Modes[5], Asked, *Selected;
    DEVMODEENTRY Entries[5] = { 0 };
    DEVMODEINFO Info = { 0 };
    GRAPHICS_DEVICE Device = { 0 };
    ULONG i, Order;

    for (Order = 0; Order < RTL_NUMBER_OF(Orders); Order++)
    {
        RtlZeroMemory(Modes, sizeof(Modes));
        for (i = 0; i < 5; i++)
        {
            Modes[i].dmSize = sizeof(DEVMODEW);
            Modes[i].dmPelsWidth = Listed[Orders[Order][i]][0];
            Modes[i].dmPelsHeight = Listed[Orders[Order][i]][1];
            Modes[i].dmBitsPerPel = Listed[Orders[Order][i]][2];
            Modes[i].dmDisplayFrequency = Listed[Orders[Order][i]][3];
            Entries[i].pdm = &Modes[i];
        }
        Device.pdevmodeInfo = &Info;
        Device.pDevModeList = Entries;
        Device.cDevModes = 5;
        RtlZeroMemory(&Asked, sizeof(Asked));
        Asked.dmSize = sizeof(Asked);
        Asked.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY;
        Asked.dmPelsWidth = AskedWidth;
        Asked.dmPelsHeight = AskedHeight;
        Asked.dmBitsPerPel = 32;
        Asked.dmDisplayFrequency = AskedRate;
        Selected = NULL;
        HOST_CHECK(LDEVOBJ_bProbeAndCaptureDevmode(&Device, &Asked, &Selected, TRUE));
        if (Selected == NULL)
            continue;
        HOST_CHECK_MSG(Selected->dmPelsWidth == Width && Selected->dmPelsHeight == Height && Selected->dmBitsPerPel == Depth &&
                       Selected->dmDisplayFrequency == Rate, "order %u: %ux%ux%u at %u Hz for %ux%u at %u Hz", Order,
                       (ULONG)Selected->dmPelsWidth, (ULONG)Selected->dmPelsHeight, (ULONG)Selected->dmBitsPerPel,
                       (ULONG)Selected->dmDisplayFrequency, AskedWidth, AskedHeight, AskedRate);
        ExFreePoolWithTag(Selected, GDITAG_DEVMODE);
    }
}

int main(void)
{
    RunClosest(1920, 1080, 144, 1920, 1080, 32, 120);
    RunClosest(1920, 1080, 60, 1920, 1080, 32, 60);
    RunClosest(1920, 1080, 89, 1920, 1080, 32, 60);
    RunClosest(1920, 1080, 90, 1920, 1080, 32, 120);
    RunClosest(1920, 1080, 91, 1920, 1080, 32, 120);
    RunClosest(2560, 1440, 144, 2560, 1440, 32, 60);
    RunClosest(1280, 960, 60, 1280, 1024, 32, 75);
    Run("a small new monitor", 0, 0, 1, 60, 0, 0, 1024, 600, 60);
    Run("a new 4K monitor", 0, 0, 3, 60, 0, 0, 3840, 2160, 60);
    Run("a new monitor at 120 Hz", 0, 0, 3, 120, 0, 0, 3840, 2160, 120);
    Run("a new monitor, the driver names no rate", 0, 0, 1, 0, 0, 0, 1024, 600, 60);
    Run("a saved size", 1280, 720, 1, 60, 0, 0, 1280, 720, 60);
    Run("a size asked for on a new monitor", 0, 0, 1, 60, 4096, 2160, 4096, 2160, 60);
    Run("a size asked for over a saved one", 1280, 720, 1, 120, 640, 480, 640, 480, 60);
    Run("a saved size, the driver has no mode", 1280, 720, SIZE_COUNT, 0, 0, 0, 1280, 720, 60);
    return HOST_CHECK_DONE();
}
