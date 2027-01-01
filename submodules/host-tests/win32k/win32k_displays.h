/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Graphics devices, their monitors and a desktop of several displays for the tests of display.c
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#pragma once

#ifndef DISPLAY_COUNT
#define DISPLAY_COUNT 3
#endif
#define DISPLAY_MODES 8

static GRAPHICS_DEVICE Devices[DISPLAY_COUNT], *PrimaryDevice;
static DEVMODEW Modes[DISPLAY_COUNT][DISPLAY_MODES];
static DEVMODEENTRY Entries[DISPLAY_COUNT][DISPLAY_MODES];
static ULONG ModeCounts[DISPLAY_COUNT];
static VIDEO_MODE_INFORMATION DriverModes[DISPLAY_COUNT];
static BOOL Lost[DISPLAY_COUNT], Removed[DISPLAY_COUNT], SourceOn[DISPLAY_COUNT], ListsWhileOff, FailSwitch, FailAttach, FailDetach;
/* One bit for each display that cannot attach */
static ULONG FailAttachOf;
/* Displays without saved settings, which join the desktop when they have a monitor */
static BOOL Unarranged[DISPLAY_COUNT];
/* A driver without the query for monitors */
static BOOL NoMonitorAnswer[DISPLAY_COUNT];
static ULONG SourceChanges[DISPLAY_COUNT], SourceSwitches[DISPLAY_COUNT];
/* The driver announces a display change when a source starts or stops driving an output */
static BOOL AnnounceSwitches;
static ULONG AnnouncedDevice;
static BOOL CancelRemovalAfterRead;
static PDEVOBJ Pdevs[DISPLAY_COUNT], GlobalPdev;
static union { MDEVOBJ Mdev; UCHAR Space[sizeof(MDEVOBJ) + DISPLAY_COUNT * sizeof(MDEVDISPLAY)]; } Desktop;
static SERVERINFO ServerInfo;
static DESKTOP InputDesktop;
static USER_SESSION DisplaySession;
static PVOID Cursor = &Cursor;
static ULONG ModeSets, FailedModeSets, Broadcasts, BroadcastDepth, Redraws, RemovedReleases, Messages;
static BOOL PicturesKept;
static ULONG PictureRedraws;
static VOID (*Unlocked)(VOID);

PMDEVOBJ gpmdev;
PSERVERINFO gpsi = &ServerInfo;
PUSER_SESSION gpDisplaySession = &DisplaySession;
PDESKTOP gpdeskInputDesktop = &InputDesktop;
HDC hSystemBM;

/* The caller is winlogon */
static BOOL LogonProcess;
BOOLEAN FASTCALL UserIsLogonProcess(HANDLE ProcessId) { return (BOOLEAN)LogonProcess; }

static ULONG IndexOfDevice(PGRAPHICS_DEVICE pGraphicsDevice)
{
    HOST_CHECK(pGraphicsDevice >= Devices && pGraphicsDevice < Devices + DISPLAY_COUNT);
    return (ULONG)(pGraphicsDevice - Devices);
}

static PPDEVOBJ DesktopDisplay(ULONG Index)
{
    ULONG i;

    for (i = 0; gpmdev != NULL && i < gpmdev->cDev; i++)
    {
        if (gpmdev->dev[i].ppdev->pGraphicsDevice == &Devices[Index])
            return gpmdev->dev[i].ppdev;
    }
    return NULL;
}

static PDEVMODEW CopyMode(const DEVMODEW *Mode)
{
    PDEVMODEW Copy = ExAllocatePoolWithTag(PagedPool, sizeof(DEVMODEW), GDITAG_DEVMODE);

    *Copy = *Mode;
    return Copy;
}

static VOID SetMode(PPDEVOBJ ppdev, const DEVMODEW *Mode)
{
    if (ppdev->pdmwDev != NULL)
        ExFreePoolWithTag(ppdev->pdmwDev, GDITAG_DEVMODE);
    ppdev->pdmwDev = CopyMode(Mode);
}

static VOID AddMode(ULONG Index, ULONG Width, ULONG Height)
{
    DEVMODEW *Mode = &Modes[Index][ModeCounts[Index]];

    HOST_CHECK(ModeCounts[Index] < DISPLAY_MODES);
    Mode->dmSize = sizeof(*Mode);
    Mode->dmFields = DM_BITSPERPEL | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;
    Mode->dmBitsPerPel = 32;
    Mode->dmPelsWidth = Width;
    Mode->dmPelsHeight = Height;
    Mode->dmDisplayFrequency = 60;
    Entries[Index][ModeCounts[Index]++].pdm = Mode;
}

/* The first Displays devices are side by side on the desktop in their first mode */
static VOID StartDesktop(ULONG Displays)
{
    DEVMODEW Mode;
    LONG x = 0;
    ULONG i;

    gpmdev = &Desktop.Mdev;
    GlobalPdev.cPdevRefs = 1;
    GlobalPdev.gdiinfo.cPlanes = 1;
    GlobalPdev.gdiinfo.cBitsPixel = 32;
    ServerInfo.BitCount = 32;
    PrimaryDevice = &Devices[0];
    gpmdev->ppdevGlobal = &GlobalPdev;
    gpmdev->cDev = Displays;
    ModeSets = FailedModeSets = Broadcasts = RemovedReleases = 0;
    FailAttachOf = 0;
    FailSwitch = FailAttach = FailDetach = AnnounceSwitches = FALSE;
    for (i = 0; i < DISPLAY_COUNT; i++)
    {
        _swprintf(Devices[i].szWinDeviceName, L"\\\\.\\DISPLAY%u", i + 1);
        _swprintf(Devices[i].szNtDeviceName, L"\\Device\\Video%u", i);
        Devices[i].DeviceObject = (PDEVICE_OBJECT)&Devices[i];
        Devices[i].pDevModeList = Entries[i];
        Devices[i].cDevModes = i < Displays ? ModeCounts[i] : 0;
        Devices[i].StateFlags = (i < Displays ? DISPLAY_DEVICE_ATTACHED_TO_DESKTOP : 0) | (i == 0 ? DISPLAY_DEVICE_PRIMARY_DEVICE : 0);
        Devices[i].lMonitorEvent = 0;
        Devices[i].bLeftThisSession = FALSE;
        SourceOn[i] = TRUE;
        Lost[i] = FALSE;
        NoMonitorAnswer[i] = FALSE;
        Devices[i].dwMonCnt = 0;
        Removed[i] = FALSE;
        SourceChanges[i] = SourceSwitches[i] = 0;
        Devices[i].bSourceOff = Devices[i].bSourceOnToJoin = Devices[i].bSourceLeftOn = Devices[i].bMonitorSeen = FALSE;
        Devices[i].sizlStart.cx = Devices[i].sizlStart.cy = 0;
        Devices[i].ulStartFrequency = 0;
        Pdevs[i].cPdevRefs = 1;
        Pdevs[i].pGraphicsDevice = &Devices[i];
        if (i >= Displays)
            continue;
        Mode = Modes[i][0];
        Mode.dmFields |= DM_POSITION;
        Mode.dmPosition.x = x;
        x += (LONG)Mode.dmPelsWidth;
        SetMode(&Pdevs[i], &Mode);
        EngpRememberStartMode(&Devices[i], &Mode);
        gpmdev->dev[i].ppdev = &Pdevs[i];
        DriverModes[i].VisScreenWidth = Mode.dmPelsWidth;
        DriverModes[i].VisScreenHeight = Mode.dmPelsHeight;
        DriverModes[i].Frequency = 60;
    }
    if (Displays == 1)
    {
        GlobalPdev.pGraphicsDevice = &Devices[0];
        SetMode(&GlobalPdev, Pdevs[0].pdmwDev);
        gpmdev->dev[0].ppdev = &GlobalPdev;
    }
}

static VOID CheckNothingHeld(VOID)
{
    ULONG i;

    HOST_CHECK(GlobalPdev.cPdevRefs == 1);
    for (i = 0; i < DISPLAY_COUNT; i++)
        HOST_CHECK(Pdevs[i].cPdevRefs == 1);
    HOST_CHECK(Cursor == &Cursor);
    HOST_CHECK(gDisplayBatch == DisplayBatchNone);
}

PGRAPHICS_DEVICE NTAPI EngpFindGraphicsDevice(PUNICODE_STRING Name, ULONG Index)
{
    ULONG i;

    if (Name == NULL)
        return Index < DISPLAY_COUNT && Devices[Index].szWinDeviceName[0] ? &Devices[Index] : NULL;
    for (i = 0; i < DISPLAY_COUNT && wcscmp(Devices[i].szWinDeviceName, Name->Buffer) != 0; i++);
    return i < DISPLAY_COUNT ? &Devices[i] : NULL;
}

PPDEVOBJ NTAPI EngpGetPDEV(PUNICODE_STRING Name)
{
    PPDEVOBJ ppdev = gpmdev == NULL ? NULL : Name == NULL ? gpmdev->ppdevGlobal : DesktopDisplay(IndexOfDevice(EngpFindGraphicsDevice(Name, 0)));

    if (ppdev != NULL)
        ppdev->cPdevRefs++;
    return ppdev;
}

VOID NTAPI PDEVOBJ_vRelease(PPDEVOBJ ppdev)
{
    HOST_CHECK(ppdev->cPdevRefs > 1);
    ppdev->cPdevRefs--;
}

static ULONG ListRefreshes[DISPLAY_COUNT];

/* A device lists the modes of its monitor only while its source is on the desktop, unless its driver answers for one that is off */
BOOL NTAPI EngpBuildDetachedModeList(PGRAPHICS_DEVICE pGraphicsDevice, BOOL bRefresh)
{
    ULONG Index = IndexOfDevice(pGraphicsDevice);

    if (!bRefresh && pGraphicsDevice->cDevModes != 0)
        return TRUE;
    ListRefreshes[Index] += bRefresh;
    pGraphicsDevice->cDevModes = (SourceOn[Index] || ListsWhileOff) && !Lost[Index] ? ModeCounts[Index] : 0;
    return pGraphicsDevice->cDevModes != 0;
}

DWORD APIENTRY EngDeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    ULONG Index = IndexOfDevice((PGRAPHICS_DEVICE)Device);

    *Returned = 0;
    if (Code == IOCTL_VIDEO_DXGK_SET_SOURCE_ON_DESKTOP)
    {
        HOST_CHECK(InSize == sizeof(ULONG));
        SourceChanges[Index]++;
        SourceSwitches[Index] += SourceOn[Index] != (*(PULONG)In != 0);
        if (AnnounceSwitches && SourceOn[Index] != (*(PULONG)In != 0))
        {
            InterlockedExchange(&Devices[AnnouncedDevice].lMonitorEvent, 1);
            UserQueueDisplayConfigurationUpdate();
        }
        SourceOn[Index] = *(PULONG)In != 0;
        return ERROR_SUCCESS;
    }
#ifdef IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP
    if (Code == IOCTL_VIDEO_DXGK_QUERY_SOURCE_ON_DESKTOP)
    {
        HOST_CHECK(OutSize == sizeof(ULONG));
        *(PULONG)Out = SourceOn[Index];
        *Returned = sizeof(ULONG);
        return ERROR_SUCCESS;
    }
#endif
    HOST_CHECK(Code == IOCTL_VIDEO_QUERY_CURRENT_MODE && OutSize == sizeof(DriverModes[Index]));
    *(PVIDEO_MODE_INFORMATION)Out = DriverModes[Index];
    *Returned = sizeof(DriverModes[Index]);
    return ERROR_SUCCESS;
}

BOOL EngpGraphicsDeviceRemoved(PGRAPHICS_DEVICE pGraphicsDevice) { return Removed[IndexOfDevice(pGraphicsDevice)]; }
BOOL EngpDisplayLostMonitor(PGRAPHICS_DEVICE pGraphicsDevice, PBOOL WasRemoved)
{
    ULONG Index = IndexOfDevice(pGraphicsDevice);
    BOOL Gone = Removed[Index];

    if (CancelRemovalAfterRead)
        Removed[Index] = FALSE;
    if (WasRemoved)
        *WasRemoved = Gone;
    return Gone || Lost[Index];
}

BOOL EngpAnswersMonitorQuery(PGRAPHICS_DEVICE pGraphicsDevice) { return !NoMonitorAnswer[IndexOfDevice(pGraphicsDevice)]; }

BOOL EngpIsNewDisplay(PGRAPHICS_DEVICE pGraphicsDevice)
{
    ULONG Index = IndexOfDevice(pGraphicsDevice);

    return Unarranged[Index] && !Lost[Index] && !(pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);
}
BOOL EngpIsDisplayAttached(PGRAPHICS_DEVICE pGraphicsDevice) { return EngpIsNewDisplay(pGraphicsDevice); }
BOOL EngpIsKeptOffForSession(PGRAPHICS_DEVICE pGraphicsDevice) { return pGraphicsDevice->bLeftThisSession; }
/* Displays whose place on the desktop nobody chose: the driver stored a mode and the origin for them */
static BOOL Seeded[DISPLAY_COUNT];
/* The same registry values, but chosen by the user */
static BOOL Chosen[DISPLAY_COUNT];

BOOL EngpHasSavedDisplayAttach(PGRAPHICS_DEVICE pGraphicsDevice) { return !Seeded[pGraphicsDevice - Devices] || Chosen[pGraphicsDevice - Devices]; }
/* The user took the display off the desktop */
static BOOL TakenOff[DISPLAY_COUNT];
BOOL EngpIsSavedOffDesktop(PGRAPHICS_DEVICE pGraphicsDevice) { return TakenOff[pGraphicsDevice - Devices]; }
/* A device that is freed leaves no primary one, and the next update of the list chooses another */
static VOID ForgetPrimary(ULONG Index)
{
    if (PrimaryDevice == &Devices[Index])
        PrimaryDevice = NULL;
}

/* As in device.c, only the device that was the primary one loses the flag */
VOID EngpSetPrimaryGraphicsDevice(PGRAPHICS_DEVICE pGraphicsDevice)
{
    if (PrimaryDevice != pGraphicsDevice)
    {
        if (PrimaryDevice != NULL)
            PrimaryDevice->StateFlags &= ~DISPLAY_DEVICE_PRIMARY_DEVICE;
        pGraphicsDevice->StateFlags |= DISPLAY_DEVICE_PRIMARY_DEVICE;
        PrimaryDevice = pGraphicsDevice;
    }
    ASSERT(pGraphicsDevice->StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE);
}
NTSTATUS EngpUpdateGraphicsDeviceList(VOID)
{
    PGRAPHICS_DEVICE pGraphicsDevice;
    ULONG i;

    for (i = 0; PrimaryDevice == NULL && (pGraphicsDevice = EngpFindGraphicsDevice(NULL, i)) != NULL; i++)
    {
        if (EngpIsDisplayAttached(pGraphicsDevice))
            PrimaryDevice = pGraphicsDevice;
    }
    if (PrimaryDevice == NULL)
        PrimaryDevice = EngpFindGraphicsDevice(NULL, 0);
    if (PrimaryDevice != NULL)
        PrimaryDevice->StateFlags |= DISPLAY_DEVICE_PRIMARY_DEVICE;
    return STATUS_SUCCESS;
}
/* Without a timer thread the wait for a monitor is over at once */
UINT_PTR FASTCALL IntSetTimer(PWND Window, UINT_PTR Id, UINT Elapse, TIMERPROC Procedure, INT Type) { return 0; }
VOID FASTCALL UserWakeDesktopThread(PUSER_SESSION Session) { }
VOID NTAPI EngpReleaseRemovedGraphicsDevices(VOID) { RemovedReleases++; }
VOID NTAPI EngpAnswerRemovalQueries(VOID) { }
VOID NTAPI PDEVOBJ_vRefreshModeList(PPDEVOBJ ppdev) { }

static ULONG ModeDifference(ULONG Wanted, ULONG Listed) { return Wanted == 0 ? 0 : Wanted > Listed ? Wanted - Listed : Listed - Wanted; }

/* As LDEVOBJ_bGetClosestMode: the size counts first, then the depth, then the refresh rate, the higher of two as close */
static const DEVMODEW *ClosestMode(PGRAPHICS_DEVICE pGraphicsDevice, const DEVMODEW *Wanted)
{
    const DEVMODEW *Best = NULL, *Mode;
    ULONG64 Difference, BestDifference = 0;
    ULONG i;

    for (i = 0; i < pGraphicsDevice->cDevModes; i++)
    {
        Mode = pGraphicsDevice->pDevModeList[i].pdm;
        Difference = ((ULONG64)(ModeDifference(Wanted->dmPelsWidth, Mode->dmPelsWidth) + ModeDifference(Wanted->dmPelsHeight, Mode->dmPelsHeight)) << 32) +
                     (ModeDifference(Wanted->dmBitsPerPel, Mode->dmBitsPerPel) << 16) + ModeDifference(Wanted->dmDisplayFrequency, Mode->dmDisplayFrequency);
        if (Best == NULL || Difference < BestDifference ||
            (Difference == BestDifference && (Wanted->dmDisplayFrequency == 0 || Mode->dmDisplayFrequency >= Best->dmDisplayFrequency)))
        {
            Best = Mode;
            BestDifference = Difference;
        }
    }
    return Best;
}

BOOL LDEVOBJ_bProbeAndCaptureDevmode(PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW Requested, PDEVMODEW *Selected, BOOL Closest)
{
    PPDEVOBJ ppdev = DesktopDisplay(IndexOfDevice(pGraphicsDevice));
    DEVMODEW Mode, Wanted = *Requested;
    ULONG i;

    HOST_CHECK(!Closest || Unarranged[IndexOfDevice(pGraphicsDevice)] || Requested->dmPelsWidth != 0);
    /* As the driver names the mode it shows, which is taken when neither the caller nor the settings have a size */
    if (!(Requested->dmFields & DM_PELSWIDTH) || !(Requested->dmFields & DM_PELSHEIGHT))
        Wanted.dmPelsWidth = 0;
    if (Closest && Wanted.dmPelsWidth == 0 && ppdev != NULL)
        Wanted = *ppdev->pdmwDev;
    if (Closest)
    {
        if (pGraphicsDevice->cDevModes == 0)
            return FALSE;
        *Selected = CopyMode(Wanted.dmPelsWidth == 0 ? pGraphicsDevice->pDevModeList[0].pdm : ClosestMode(pGraphicsDevice, &Wanted));
        return TRUE;
    }
    for (i = 0; i < pGraphicsDevice->cDevModes; i++)
    {
        Mode = *pGraphicsDevice->pDevModeList[i].pdm;
        if (Mode.dmPelsWidth != Requested->dmPelsWidth || Mode.dmPelsHeight != Requested->dmPelsHeight ||
            ((Requested->dmFields & DM_DISPLAYFREQUENCY) && Mode.dmDisplayFrequency != Requested->dmDisplayFrequency) ||
            ((Requested->dmFields & DM_BITSPERPEL) && Mode.dmBitsPerPel != Requested->dmBitsPerPel))
        {
            continue;
        }
        if (Requested->dmFields & DM_POSITION)
            Mode.dmPosition = Requested->dmPosition;
        Mode.dmFields |= DM_POSITION;
        *Selected = CopyMode(&Mode);
        return TRUE;
    }
    return FALSE;
}

BOOL NTAPI PDEVOBJ_bIsScaled(PPDEVOBJ ppdev) { return FALSE; }
VOID MultiDisplayRect(PPDEVOBJ ppdev, PRECTL Rect)
{
    Rect->left = ppdev->pdmwDev->dmPosition.x;
    Rect->top = ppdev->pdmwDev->dmPosition.y;
    Rect->right = Rect->left + (LONG)ppdev->pdmwDev->dmPelsWidth;
    Rect->bottom = Rect->top + (LONG)ppdev->pdmwDev->dmPelsHeight;
}
PPDEVOBJ MultiPrimaryDisplay(PMDEVOBJ pmdev)
{
    ULONG i;

    for (i = 0; i < pmdev->cDev; i++)
    {
        if (pmdev->dev[i].ppdev->pdmwDev->dmPosition.x == 0 && pmdev->dev[i].ppdev->pdmwDev->dmPosition.y == 0)
            return pmdev->dev[i].ppdev;
    }
    return pmdev->dev[0].ppdev;
}

/* Every display of the desktop is enabled again, and a source without an output cannot be */
static BOOL DisplaysEnabled(VOID)
{
    ULONG i;
    BOOL Enabled = !FailSwitch;

    for (i = 0; i < gpmdev->cDev; i++)
        Enabled &= !Lost[IndexOfDevice(gpmdev->dev[i].ppdev->pGraphicsDevice)];
    ModeSets++;
    FailedModeSets += !Enabled;
    return Enabled;
}

BOOL NTAPI PDEVOBJ_bSwitchMode(PPDEVOBJ ppdev, PDEVMODEW pdm) { return DisplaysEnabled(); }

BOOL NTAPI PDEVOBJ_bSwitchMultiDisplayMode(PMDEVOBJ pmdev, ULONG cDisplays, PPDEVOBJ *appdev, PDEVMODEW *apdm)
{
    ULONG i;

    if (!DisplaysEnabled())
        return FALSE;
    for (i = 0; i < cDisplays; i++)
        SetMode(appdev[i], apdm[i]);
    return TRUE;
}

BOOL NTAPI PDEVOBJ_bAttachDisplay(PMDEVOBJ *ppmdev, PGRAPHICS_DEVICE pGraphicsDevice, PDEVMODEW pdm, PPDEVOBJ *pppdevDisplay)
{
    PPDEVOBJ ppdev = &Pdevs[IndexOfDevice(pGraphicsDevice)];
    ULONG Index;

    HOST_CHECK(SourceOn[IndexOfDevice(pGraphicsDevice)]);
    if (FailAttach || (FailAttachOf & (1u << IndexOfDevice(pGraphicsDevice))))
        return FALSE;
    if ((*ppmdev)->cDev == 1)
    {
        Index = IndexOfDevice(GlobalPdev.pGraphicsDevice);
        SetMode(&Pdevs[Index], GlobalPdev.pdmwDev);
        (*ppmdev)->dev[0].ppdev = &Pdevs[Index];
    }
    SetMode(ppdev, pdm);
    (*ppmdev)->dev[(*ppmdev)->cDev++].ppdev = ppdev;
    pGraphicsDevice->StateFlags |= DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    *pppdevDisplay = ppdev;
    return TRUE;
}

BOOL NTAPI PDEVOBJ_bDetachDisplay(PMDEVOBJ *ppmdev, PPDEVOBJ ppdevDisplay, PPDEVOBJ *pppdevRemaining)
{
    PMDEVOBJ pmdev = *ppmdev;
    ULONG i;

    if (FailDetach)
        return FALSE;
    for (i = 0; pmdev->dev[i].ppdev != ppdevDisplay; i++);
    for (pmdev->cDev--; i < pmdev->cDev; i++)
        pmdev->dev[i] = pmdev->dev[i + 1];
    ppdevDisplay->pGraphicsDevice->StateFlags &= ~DISPLAY_DEVICE_ATTACHED_TO_DESKTOP;
    *pppdevRemaining = pmdev->dev[0].ppdev;
    if (pmdev->cDev == 1)
    {
        GlobalPdev.pGraphicsDevice = pmdev->dev[0].ppdev->pGraphicsDevice;
        SetMode(&GlobalPdev, pmdev->dev[0].ppdev->pdmwDev);
        pmdev->dev[0].ppdev = &GlobalPdev;
    }
    return TRUE;
}

/* Messages to the desktop window go to another thread, which is when the user lock is free */
static VOID ReleaseLock(VOID)
{
    if (Unlocked != NULL)
        Unlocked();
}

BOOL FASTCALL co_IntShowDesktop(PDESKTOP Desktop, ULONG Width, ULONG Height, BOOL bRedraw) { ReleaseLock(); return TRUE; }
VOID FASTCALL UserForEachSessionDesktop(PUSER_SESSION Session, VOID (FASTCALL *Callback)(PDESKTOP)) { ReleaseLock(); }
BOOL FASTCALL UserSendNotifyMessage(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam)
{
    Broadcasts += Msg == WM_DISPLAYCHANGE;
    if (Msg == WM_DISPLAYCHANGE)
        BroadcastDepth = (ULONG)wParam;
    Messages++;
    return TRUE;
}
PCURICON_OBJECT FASTCALL UserSetCursor(PCURICON_OBJECT New, BOOL ForceChange)
{
    PVOID Old = Cursor;

    Cursor = New;
    return Old;
}
VOID IntRestorePointerShape(VOID) { }
VOID IntCompositionOnDisplayChangeBegin(VOID) { }
VOID IntCompositionOnDisplayChangeEnd(BOOL Changed) { }
PDESKTOP FASTCALL IntGetActiveDesktop(VOID) { return &InputDesktop; }
PWND FASTCALL UserGetInputDesktopWindow(VOID) { return NULL; }
BOOL FASTCALL UserIsEnteredExclusive(VOID) { return TRUE; }
BOOL NTAPI InitMetrics(VOID) { return TRUE; }
BOOL FASTCALL UserClipCursor(RECTL *Clip) { return TRUE; }
VOID FASTCALL DceResetActiveDCEs(PWND Window) { }
PMONITOR NTAPI UserMonitorFromPoint(POINTL Point, DWORD Flags) { return (PMONITOR)&InputDesktop; }
VOID FASTCALL IntUpdateMaximizedWindows(PWND Window) { }
VOID UserDpiDisplaysChanged(PWND Window) { }
VOID FASTCALL UserRedrawDesktop(VOID) { Redraws++; }
BOOL IntCompositionRedrawLostPictures(VOID) { PictureRedraws++; return PicturesKept; }
PMONITOR NTAPI UserGetMonitorFromHDev(HDEV hDev) { return (PMONITOR)&InputDesktop; }
NTSTATUS NTAPI UserUpdateMonitorSize(HDEV hDev) { return STATUS_SUCCESS; }
NTSTATUS NTAPI UserAttachMonitor(HDEV hDev) { return STATUS_SUCCESS; }
NTSTATUS NTAPI UserDetachMonitor(HDEV hDev) { return STATUS_SUCCESS; }
VOID NTAPI UserSetPrimaryMonitor(HDEV hDev) { }
NTSTATUS NTAPI UserSetMonitorDevice(HDEV hDevOld, HDEV hDevNew) { return STATUS_SUCCESS; }
DWORD FASTCALL IntGetCharDimensions(HDC hdc, PTEXTMETRICW Metrics, PDWORD Height) { return 8; }
PVOID NTAPI PsGetCurrentProcessWin32Process(VOID) { return NULL; }
