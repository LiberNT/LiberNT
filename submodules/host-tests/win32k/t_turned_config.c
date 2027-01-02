/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The display configuration of turned displays: unturned source and signal sizes, and the way back to a mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/dispconfig.c"
#include <hostrt.h>
#include <string.h>

#define LONG_SIDE 1280
#define SHORT_SIDE 720
#define REFRESH 60

static W32K_PDEV Pdevs[2];
static DEVMODEW Current[2], Asked[2];
static ULONG Changes, LastFlags;
static LONG LockDepth;

VOID NTAPI W32kEnterUserShared(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID) { HOST_CHECK(LockDepth == 1); LockDepth--; }
BOOLEAN NTAPI W32kIsOnInputDesktop(VOID) { HOST_CHECK(LockDepth == 1); return TRUE; }
ULONG NTAPI PsGetCurrentProcessSessionId(VOID) { return 1; }
ULONG NTAPI RtlGetActiveConsoleId(VOID) { return 1; }
VOID W32kReleaseDisplayPaths(PW32K_DISPLAY_PATH Paths, ULONG Count) { HOST_CHECK(Count == RTL_NUMBER_OF(Pdevs)); }

ULONG W32kQueryDisplayPaths(BOOLEAN All, PW32K_DISPLAY_PATH Paths, ULONG Count)
{
    ULONG Index;

    HOST_CHECK(LockDepth == 0 && Count >= RTL_NUMBER_OF(Pdevs));
    RtlZeroMemory(Paths, RTL_NUMBER_OF(Pdevs) * sizeof(*Paths));
    for (Index = 0; Index < RTL_NUMBER_OF(Pdevs); Index++)
    {
        Paths[Index].Pdev = &Pdevs[Index];
        Paths[Index].Mode = Current[Index];
        Paths[Index].Device[0] = (WCHAR)(L'1' + Index);
    }
    return RTL_NUMBER_OF(Pdevs);
}

NTSTATUS WddmBridgeQueryDisplayTarget(PCWSTR Device, LUID *Adapter, ULONG *Source, RXGK_TARGET_INFO_PACKET *Target)
{
    Adapter->LowPart = 0x21;
    Adapter->HighPart = 0;
    *Source = Device[0] - L'1';
    RtlZeroMemory(Target, sizeof(*Target));
    Target->Size = sizeof(*Target);
    Target->VidPnTargetId = 0x100 + *Source;
    return STATUS_SUCCESS;
}

BOOLEAN W32kPreferredDisplayMode(PW32K_PDEV Pdev, PDEVMODEW Mode)
{
    *Mode = Current[Pdev - Pdevs];
    return TRUE;
}

LONG W32kChangeDisplaySet(const W32K_DISPLAY_CHOICE *Choices, ULONG Count, DWORD Flags)
{
    ULONG Index;

    HOST_CHECK(Count == RTL_NUMBER_OF(Asked));
    for (Index = 0; Index < Count; Index++)
    {
        HOST_CHECK(Choices[Index].Mode != NULL);
        Asked[Choices[Index].Device[0] - L'1'] = *Choices[Index].Mode;
    }
    Changes++;
    LastFlags = Flags;
    return DISP_CHANGE_SUCCESSFUL;
}

LONG W32kChangeDisplayMode(PCUNICODE_STRING Name, const DEVMODEW *Requested, DWORD Flags)
{
    HostFail("a supplied configuration is taken from the registry");
    return DISP_CHANGE_FAILED;
}

LONG W32kSetDisplayTopology(UINT32 Topology, BOOLEAN Apply, BOOLEAN Reset)
{
    HostFail("a supplied configuration is taken for a topology");
    return ERROR_GEN_FAILURE;
}

BOOLEAN W32kMonitorInterfaceName(PW32K_PDEV Pdev, ULONG Index, PWCHAR Name, ULONG Count) { return FALSE; }
BOOLEAN W32kGetDisplayScale(PW32K_PDEV Pdev, PLONG Smallest, PLONG Step, PLONG Largest) { return FALSE; }
NTSTATUS W32kSetDisplayScale(PW32K_PDEV Pdev, PCWSTR Device, LONG Step) { return STATUS_NOT_SUPPORTED; }
PDEVICE_OBJECT NTAPI IoGetDeviceAttachmentBaseRef(PDEVICE_OBJECT Device) { return NULL; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { return 0; }

NTSTATUS NTAPI IoGetDeviceInterfaces(CONST GUID *Class, PDEVICE_OBJECT Device, ULONG Flags, PWSTR *List)
{
    *List = NULL;
    return STATUS_NOT_FOUND;
}

static VOID Place(ULONG Display, ULONG Turn, LONG X)
{
    PDEVMODEW Mode = &Current[Display];

    RtlZeroMemory(Mode, sizeof(*Mode));
    Mode->dmSize = sizeof(*Mode);
    Mode->dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY | DM_POSITION | DM_DISPLAYORIENTATION;
    Mode->dmPelsWidth = Turn % 2 ? SHORT_SIDE : LONG_SIDE;
    Mode->dmPelsHeight = Turn % 2 ? LONG_SIDE : SHORT_SIDE;
    Mode->dmBitsPerPel = 32;
    Mode->dmDisplayFrequency = REFRESH;
    Mode->dmDisplayOrientation = Turn;
    Mode->dmPosition.x = X;
}

static VOID CheckSignal(PCSTR What, ULONG Turn, const DISPLAYCONFIG_VIDEO_SIGNAL_INFO *Signal)
{
    HOST_CHECK_MSG(Signal->activeSize.cx == LONG_SIDE && Signal->activeSize.cy == SHORT_SIDE, "%s, turn %u: active size %ux%u",
                   What, (unsigned)Turn, (unsigned)Signal->activeSize.cx, (unsigned)Signal->activeSize.cy);
    HOST_CHECK_MSG(Signal->totalSize.cx == LONG_SIDE && Signal->totalSize.cy == SHORT_SIDE, "%s, turn %u: total size %ux%u",
                   What, (unsigned)Turn, (unsigned)Signal->totalSize.cx, (unsigned)Signal->totalSize.cy);
    HOST_CHECK(Signal->vSyncFreq.Numerator == REFRESH && Signal->vSyncFreq.Denominator == 1);
    HOST_CHECK_MSG(Signal->hSyncFreq.Numerator == REFRESH * SHORT_SIDE && Signal->hSyncFreq.Denominator == 1,
                   "%s, turn %u: %u lines a second", What, (unsigned)Turn, (unsigned)Signal->hSyncFreq.Numerator);
    HOST_CHECK(Signal->pixelRate == (UINT64)REFRESH * LONG_SIDE * SHORT_SIDE);
}

static VOID CheckPreferred(ULONG Display, ULONG Turn)
{
    DISPLAYCONFIG_TARGET_PREFERRED_MODE Preferred;

    RtlZeroMemory(&Preferred, sizeof(Preferred));
    Preferred.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_PREFERRED_MODE;
    Preferred.header.size = sizeof(Preferred);
    Preferred.header.adapterId.LowPart = 0x21;
    Preferred.header.id = 0x100 + Display;
    HOST_CHECK(NtUserDisplayConfigGetDeviceInfo(&Preferred.header) == STATUS_SUCCESS);
    HOST_CHECK_MSG(Preferred.width == LONG_SIDE && Preferred.height == SHORT_SIDE, "turn %u: preferred size %ux%u",
                   (unsigned)Turn, (unsigned)Preferred.width, (unsigned)Preferred.height);
    CheckSignal("preferred mode", Turn, &Preferred.targetMode.targetVideoSignalInfo);
}

static VOID CheckTurns(ULONG First, ULONG Second, BOOLEAN Virtual)
{
    const ULONG Turns[] = { First, Second };
    const UINT32 Aware = Virtual ? QDC_VIRTUAL_MODE_AWARE : 0;
    DISPLAYCONFIG_PATH_INFO Paths[RTL_NUMBER_OF(Pdevs)];
    DISPLAYCONFIG_MODE_INFO Modes[RTL_NUMBER_OF(Pdevs) * W32K_MODES_PER_PATH];
    UINT32 PathCount = RTL_NUMBER_OF(Paths), ModeCount = RTL_NUMBER_OF(Modes);
    ULONG Index;

    Place(0, First, 0);
    Place(1, Second, First % 2 ? SHORT_SIDE : LONG_SIDE);
    HOST_CHECK(NtUserQueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS | Aware, &PathCount, Paths, &ModeCount, Modes, NULL) == ERROR_SUCCESS);
    HOST_CHECK(PathCount == RTL_NUMBER_OF(Pdevs) && ModeCount == PathCount * (Virtual ? 3u : 2u));
    for (Index = 0; Index < PathCount; Index++)
        HOST_CHECK(Paths[Index].targetInfo.rotation == (DISPLAYCONFIG_ROTATION)(DISPLAYCONFIG_ROTATION_IDENTITY + Turns[Index]));
    for (Index = 0; Index < ModeCount; Index++)
    {
        const DISPLAYCONFIG_MODE_INFO *Mode = &Modes[Index];
        const DISPLAYCONFIG_DESKTOP_IMAGE_INFO *Image = &Mode->desktopImageInfo;

        switch (Mode->infoType)
        {
            case DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE:
                HOST_CHECK_MSG(Mode->sourceMode.width == LONG_SIDE && Mode->sourceMode.height == SHORT_SIDE, "turn %u: source %ux%u",
                               (unsigned)Turns[Mode->id], (unsigned)Mode->sourceMode.width, (unsigned)Mode->sourceMode.height);
                HOST_CHECK(Mode->sourceMode.position.x == Current[Mode->id].dmPosition.x);
                break;
            case DISPLAYCONFIG_MODE_INFO_TYPE_TARGET:
                CheckSignal("target mode", Turns[Mode->id - 0x100], &Mode->targetMode.targetVideoSignalInfo);
                break;
            default:
                HOST_CHECK(Virtual && Mode->infoType == DISPLAYCONFIG_MODE_INFO_TYPE_DESKTOP_IMAGE);
                HOST_CHECK(Image->PathSourceSize.x == LONG_SIDE && Image->PathSourceSize.y == SHORT_SIDE);
                HOST_CHECK(Image->DesktopImageRegion.right == LONG_SIDE && Image->DesktopImageRegion.bottom == SHORT_SIDE);
                HOST_CHECK(RtlEqualMemory(&Image->DesktopImageClip, &Image->DesktopImageRegion, sizeof(RECTL)));
                break;
        }
    }
    CheckPreferred(0, First);
    CheckPreferred(1, Second);

    /* What was read asks for the modes the displays have */
    Changes = 0;
    RtlZeroMemory(Asked, sizeof(Asked));
    HOST_CHECK(NtUserSetDisplayConfig(PathCount, Paths, ModeCount, Modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG |
                                      (Virtual ? SDC_VIRTUAL_MODE_AWARE : 0)) == ERROR_SUCCESS);
    HOST_CHECK(Changes == 2 && LastFlags == 0);
    for (Index = 0; Index < PathCount; Index++)
    {
        HOST_CHECK_MSG(Asked[Index].dmPelsWidth == Current[Index].dmPelsWidth && Asked[Index].dmPelsHeight == Current[Index].dmPelsHeight,
                       "turn %u: %ux%u is asked for", (unsigned)Turns[Index], (unsigned)Asked[Index].dmPelsWidth,
                       (unsigned)Asked[Index].dmPelsHeight);
        HOST_CHECK((Asked[Index].dmFields & DM_DISPLAYORIENTATION) && Asked[Index].dmDisplayOrientation == Turns[Index]);
        HOST_CHECK(Asked[Index].dmPosition.x == Current[Index].dmPosition.x && Asked[Index].dmDisplayFrequency == REFRESH);
    }
    HOST_CHECK(LockDepth == 0);
}

int main(void)
{
    ULONG First, Second;

    for (First = DMDO_DEFAULT; First <= DMDO_270; First++)
    {
        for (Second = DMDO_DEFAULT; Second <= DMDO_270; Second++)
        {
            CheckTurns(First, Second, FALSE);
            CheckTurns(First, Second, TRUE);
        }
    }
    HOST_CHECK(HostPoolAllocations == HostPoolFrees);
    return HOST_CHECK_DONE();
}
