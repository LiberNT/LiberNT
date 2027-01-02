/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Monitors: layout of the displays, MonitorFromRect selection, work areas and EnumDisplayMonitors
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "subsystems/win/win32k/win32kbase/monitor.c"
#include <hostrt.h>
#include "session.h"

static const PCW32K_SESSION_PART HostBaseParts[] = { &W32kMonitorSessionPart, &W32kPhysicalMonitorSessionPart };
#include <stdlib.h>
#include <string.h>

#define MAX_CALLS 8

W32K_FULL_CALLBACKS W32kFullCallbacks;

BOOLEAN NTAPI W32kSessionOwnsConsole(VOID) { return TRUE; }
NTSTATUS W32kDisplayName(PW32K_PDEV Pdev, PWCHAR Name)
{
    HOST_CHECK(Pdev->DeviceNumber < 9);
    wcscpy(Name, L"\\\\.\\DISPLAY1");
    Name[11] += (WCHAR)Pdev->DeviceNumber;
    return STATUS_SUCCESS;
}

DWORD APIENTRY EngDeviceIoControl(HANDLE Device, DWORD Code, LPVOID In, DWORD InSize, LPVOID Out, DWORD OutSize, LPDWORD Returned)
{
    (VOID)Device; (VOID)Code; (VOID)In; (VOID)InSize; (VOID)Out; (VOID)OutSize; (VOID)Returned;
    return ERROR_INVALID_FUNCTION;
}

static LONG LockDepth;
static BOOLEAN SystemThread;
static W32K_PDEV Pdevs[3];
static LONG FileReferences;

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { (VOID)Object; return ++FileReferences; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { (VOID)Object; return --FileReferences; }
static ULONG CreatedObjects;
static HANDLE CreatedHandles[W32K_MAX_MONITORS];
static W32K_ENUM_MONITOR_PARAMS Calls[MAX_CALLS];
static ULONG CallCount;
static BOOL CallbackResult;
static ULONG FailCallAt = MAXULONG;
static NTSTATUS LastNtError;
static W32K_USER_SYSTEM_INFO Shared;
static POINT DcOrigin;
static RECT DcClip;
static BOOLEAN DcValid;
static LONG TopologyDepth;
static LONG PdevReferences;
static ULONG DestroyedObjects;
static PW32K_PDEV Primary = &Pdevs[0];
static FILE_OBJECT DeviceFile;

VOID NTAPI W32kEnterUserExclusive(VOID) { LockDepth++; }
VOID NTAPI W32kEnterUserShared(VOID) { LockDepth++; }
VOID NTAPI W32kLeaveUser(VOID)
{
    HOST_CHECK_MSG(LockDepth > 0, "the user lock is released while not held");
    LockDepth--;
}
BOOLEAN NTAPI W32kIsUserLockedExclusive(VOID) { return LockDepth > 0; }
BOOLEAN NTAPI W32kIsUserLocked(VOID) { return LockDepth > 0; }
VOID NTAPI W32kSetLastNtError(NTSTATUS Status) { LastNtError = Status; }
VOID W32kLockTopology(VOID)
{
    HOST_CHECK_MSG(LockDepth == 0 && TopologyDepth == 0, "the topology lock is taken out of order");
    TopologyDepth++;
}
VOID W32kUnlockTopology(VOID)
{
    HOST_CHECK(TopologyDepth == 1);
    TopologyDepth--;
}
BOOLEAN W32kIsTopologyLocked(VOID) { return TopologyDepth > 0; }
VOID NTAPI W32kReferencePdev(PW32K_PDEV Pdev)
{
    (VOID)Pdev;
    PdevReferences++;
}
VOID NTAPI W32kDereferencePdev(PW32K_PDEV Pdev)
{
    (VOID)Pdev;
    HOST_CHECK(PdevReferences > 0);
    PdevReferences--;
}
PW32K_PDEV NTAPI W32kGetPrimaryPdev(VOID)
{
    HOST_CHECK(LockDepth > 0);
    return Primary;
}
VOID W32kSetPrimaryPdevLocked(PW32K_PDEV Pdev)
{
    HOST_CHECK(LockDepth > 0);
    Primary = Pdev;
}
VOID NTAPI W32kDestroyUserObject(PVOID Object)
{
    HOST_CHECK(LockDepth > 0);
    DestroyedObjects++;
    free(Object);
}
BOOLEAN PsIsSystemThread(PETHREAD Thread)
{
    (VOID)Thread;
    return SystemThread;
}
KPROCESSOR_MODE NTAPI ExGetPreviousMode(VOID) { return KernelMode; }
ULONG W32kGetSystemDpi(VOID) { return USER_DEFAULT_SCREEN_DPI; }
VOID W32kPublishSystemInfo(VOID) { }
NTSTATUS NTAPI IoGetDeviceInterfaces(CONST GUID *Class, PDEVICE_OBJECT Device, ULONG Flags, PWSTR *List)
{
    (VOID)Class;
    (VOID)Device;
    (VOID)Flags;
    *List = NULL;
    return STATUS_NOT_FOUND;
}
NTSTATUS WddmBridgeQueryDisplayTarget(PCWSTR Device, LUID *Adapter, ULONG *Source, RXGK_TARGET_INFO_PACKET *Target)
{
    (VOID)Device;
    (VOID)Adapter;
    (VOID)Source;
    (VOID)Target;
    return STATUS_NOT_FOUND;
}
LONG W32kLoadMonitorScale(BOOLEAN DefaultUser, PCWSTR Monitor)
{
    (VOID)DefaultUser;
    HOST_CHECK(Monitor[0] != UNICODE_NULL);
    return 0;
}

ULONG W32kQueryDisplayPdevs(PW32K_PDEV *Out, ULONG Count)
{
    ULONG Index;

    HOST_CHECK(Count >= RTL_NUMBER_OF(Pdevs));
    for (Index = 0; Index < RTL_NUMBER_OF(Pdevs); Index++)
        Out[Index] = &Pdevs[Index];
    return RTL_NUMBER_OF(Pdevs);
}

PVOID NTAPI W32kCreateUserObject(W32K_USER_TYPE Type, SIZE_T Size, PVOID Owner, PHANDLE Handle)
{
    PW32K_USER_OBJECT Object = calloc(1, Size);

    HOST_CHECK(LockDepth > 0);
    HOST_CHECK(Type == W32kUserMonitor);
    HOST_CHECK_MSG(Owner == NULL, "a monitor is owned by a thread or a process");
    HOST_CHECK(CreatedObjects < W32K_MAX_MONITORS);
    Object->Handle = (HANDLE)(ULONG_PTR)(0x00010000 + (CreatedObjects + 1) * 0x10);
    Object->References = 1;
    CreatedHandles[CreatedObjects++] = Object->Handle;
    *Handle = Object->Handle;
    return Object;
}

NTSTATUS NTAPI KeUserModeCallback(ULONG Routine, PVOID Arguments, ULONG Length, PVOID *Result, PULONG ResultLength)
{
    static BOOL Answer;

    HOST_CHECK_MSG(LockDepth == 0, "EnumDisplayMonitors calls the client with the user lock held");
    HOST_CHECK(Routine == W32kCallbackEnumDisplayMonitor);
    HOST_CHECK(Length == sizeof(W32K_ENUM_MONITOR_PARAMS));
    if (CallCount < MAX_CALLS)
        memcpy(&Calls[CallCount], Arguments, sizeof(Calls[0]));
    if (CallCount++ == FailCallAt)
        return STATUS_ACCESS_VIOLATION;
    Answer = CallbackResult;
    *Result = &Answer;
    *ResultLength = sizeof(Answer);
    return STATUS_SUCCESS;
}

static BOOLEAN NTAPI GetDcEnumClip(HDC Dc, PPOINT Origin, PRECT Clip)
{
    HOST_CHECK(Dc == (HDC)(ULONG_PTR)0x1234);
    if (!DcValid)
        return FALSE;
    *Origin = DcOrigin;
    *Clip = DcClip;
    return TRUE;
}

static BOOLEAN RectIs(const RECT *Rect, LONG Left, LONG Top, LONG Right, LONG Bottom)
{
    return Rect->left == Left && Rect->top == Top && Rect->right == Right && Rect->bottom == Bottom;
}

static VOID SetupPdevs(VOID)
{
    Pdevs[0].Device = Pdevs[1].Device = Pdevs[2].Device = (PVOID)&DeviceFile;
    Pdevs[0].DeviceFile = Pdevs[1].DeviceFile = Pdevs[2].DeviceFile = &DeviceFile;
    Pdevs[0].DeviceNumber = 0;
    Pdevs[0].GdiInfo.ulHorzRes = 1440;
    Pdevs[0].GdiInfo.ulVertRes = 900;
    Pdevs[1].DeviceNumber = 1;
    Pdevs[1].DevMode.dmPelsWidth = 1024;
    Pdevs[1].DevMode.dmPelsHeight = 768;
    Pdevs[1].DevMode.dmFields = DM_POSITION;
    Pdevs[1].DevMode.dmPosition.x = -1024;
    Pdevs[1].DevMode.dmPosition.y = 0;
    Pdevs[2].DeviceNumber = 2;
    Pdevs[2].GdiInfo.ulHorzRes = 800;
    Pdevs[2].GdiInfo.ulVertRes = 600;
}

static VOID TestLayout(VOID)
{
    RECT Rect, Work;

    HOST_CHECK(NT_SUCCESS(W32kCreateMonitors()));
    HOST_CHECK(LockDepth == 0);
    HOST_CHECK(W32kMonitorCount == 3 && CreatedObjects == 3);
    HOST_CHECK(W32kMonitorViews[0].Flags == W32K_MONITOR_PRIMARY);
    HOST_CHECK(W32kMonitorViews[1].Flags == 0 && W32kMonitorViews[2].Flags == 0);
    HOST_CHECK_MSG(RectIs(&W32kMonitorViews[0].Monitor, 0, 0, 1440, 900), "the primary monitor is not at the origin");
    HOST_CHECK_MSG(RectIs(&W32kMonitorViews[1].Monitor, -1024, 0, 0, 768), "a configured position is not used");
    HOST_CHECK(RectIs(&W32kMonitorViews[2].Monitor, 1440, 0, 2240, 600));
    HOST_CHECK(RectIs(&W32kMonitorViews[0].Work, 0, 0, 1440, 900));
    HOST_CHECK(wcscmp(W32kMonitorViews[0].Device, L"\\\\.\\DISPLAY1") == 0);
    HOST_CHECK(wcscmp(W32kMonitorViews[2].Device, L"\\\\.\\DISPLAY3") == 0);
    HOST_CHECK(W32kMonitorViews[0].Handle == HandleToULong(CreatedHandles[0]));
    HOST_CHECK(W32kMonitorViews[0].Dpi == 96);

    W32kEnterUserShared();
    HOST_CHECK(W32kGetMonitorCountLocked() == 3);
    W32kGetVirtualScreenLocked(&Rect);
    HOST_CHECK_MSG(RectIs(&Rect, -1024, 0, 2240, 900), "virtual screen %ld,%ld-%ld,%ld", (long)Rect.left,
                   (long)Rect.top, (long)Rect.right, (long)Rect.bottom);
    HOST_CHECK(W32kGetPrimaryMonitorLocked(&Rect, &Work));
    HOST_CHECK(RectIs(&Rect, 0, 0, 1440, 900) && RectIs(&Work, 0, 0, 1440, 900));
    W32kLeaveUser();
}

static ULONG Pick(LONG Left, LONG Top, LONG Right, LONG Bottom, ULONG Flags)
{
    RECT Rect = { Left, Top, Right, Bottom };

    return W32kPickMonitor(W32kMonitorViews, W32kMonitorCount, &Rect, Flags);
}

static VOID TestPick(VOID)
{
    HOST_CHECK(Pick(0, 0, 1, 1, MONITOR_DEFAULTTONULL) == 0);
    HOST_CHECK(Pick(0, 0, 1, 1, MONITOR_DEFAULTTOPRIMARY) == 0);
    HOST_CHECK(Pick(0, 0, 1, 1, MONITOR_DEFAULTTONEAREST) == 0);
    HOST_CHECK_MSG(Pick(0, 0, -1, -1, MONITOR_DEFAULTTONULL) == 0, "an empty rectangle at 0,0 is not on the primary");
    HOST_CHECK_MSG(Pick(-1, 0, 2, 1, MONITOR_DEFAULTTONULL) == 0, "the largest intersection does not win");
    HOST_CHECK_MSG(Pick(-1, 0, 2, -1, MONITOR_DEFAULTTONULL) == 1, "the width of an empty rectangle counts");
    HOST_CHECK(Pick(-500, 100, -400, 200, MONITOR_DEFAULTTOPRIMARY) == 1);
    HOST_CHECK(Pick(5000, 5000, 5001, 5001, MONITOR_DEFAULTTONULL) == W32K_NO_MONITOR);
    HOST_CHECK(Pick(5000, 5000, 5001, 5001, MONITOR_DEFAULTTOPRIMARY) == 0);
    HOST_CHECK_MSG(Pick(5000, 5000, 5001, 5001, MONITOR_DEFAULTTONEAREST) == 2, "the nearest monitor is not chosen");
    HOST_CHECK(Pick(-3000, 10, -2999, 11, MONITOR_DEFAULTTONEAREST) == 1);
    HOST_CHECK(Pick(1300, 0, 1600, 10, MONITOR_DEFAULTTONULL) == 2);
    HOST_CHECK(Pick(1400, 0, 1460, 10, MONITOR_DEFAULTTONULL) == 0);
    HOST_CHECK(W32kPickMonitor(W32kMonitorViews, 0, &W32kMonitorViews[0].Monitor, MONITOR_DEFAULTTONEAREST) ==
               W32K_NO_MONITOR);
}

static VOID TestWorkArea(VOID)
{
    RECT PrimaryWork = { 0, 0, 1440, 860 };
    RECT LeftWork = { -1024, 0, 0, 700 };
    ULONG Index;

    W32kEnterUserExclusive();
    HOST_CHECK(W32kSetMonitorWorkAreaLocked(&PrimaryWork));
    HOST_CHECK(W32kSetMonitorWorkAreaLocked(&LeftWork));
    W32kPublishMonitorsLocked(&Shared);
    W32kLeaveUser();

    HOST_CHECK(RectIs(&W32kMonitorViews[0].Work, 0, 0, 1440, 860));
    HOST_CHECK_MSG(RectIs(&W32kMonitorViews[1].Work, -1024, 0, 0, 700), "a work area does not go to its monitor");
    HOST_CHECK(RectIs(&W32kMonitorViews[2].Work, 1440, 0, 2240, 600));
    HOST_CHECK(Shared.MonitorCount == 3);
    HOST_CHECK(RectIs(&Shared.PrimaryMonitor, 0, 0, 1440, 900));
    HOST_CHECK(RectIs(&Shared.WorkArea, 0, 0, 1440, 860));
    HOST_CHECK(RectIs(&Shared.VirtualScreen, -1024, 0, 2240, 900));
    for (Index = 0; Index < 3; Index++)
        HOST_CHECK(memcmp(&Shared.Monitors[Index], &W32kMonitorViews[Index], sizeof(W32K_MONITOR_VIEW)) == 0);
    for (; Index < W32K_MAX_MONITORS; Index++)
        HOST_CHECK(Shared.Monitors[Index].Handle == 0 && Shared.Monitors[Index].Flags == 0);
}

/* The caller of a change learns what the monitors were, and only when they changed */
static VOID TestReplace(VOID)
{
    static const RECTL Same[] = { { 0, 0, 1440, 900 }, { -1024, 0, 0, 768 }, { 1440, 0, 2240, 600 } };
    static const RECTL Left[] = { { 0, 0, 1024, 768 }, { 1024, 0, 1824, 600 } };
    PW32K_PDEV All[] = { &Pdevs[0], &Pdevs[1], &Pdevs[2] };
    PW32K_PDEV Others[] = { &Pdevs[1], &Pdevs[2] };
    W32K_MONITOR_VIEW Views[3];
    PW32K_OLD_MONITORS Old = (PW32K_OLD_MONITORS)&Views;
    ULONG Handle;
    RECT Rect;

    memcpy(Views, W32kMonitorViews, sizeof(Views));
    Handle = W32kMonitorViews[1].Handle;
    W32kLockTopology();
    HOST_CHECK(NT_SUCCESS(W32kReplaceMonitors(All, Same, 3, &Old)));
    HOST_CHECK_MSG(Old == NULL, "the same monitors are reported as a change");
    HOST_CHECK(DestroyedObjects == 0 && Primary == &Pdevs[0]);

    HOST_CHECK(NT_SUCCESS(W32kReplaceMonitors(Others, Left, 2, &Old)));
    HOST_CHECK_MSG(Old != NULL, "a display that left is not reported");
    if (Old != NULL)
    {
        HOST_CHECK(Old->Count == 3 && Old->Unplugged == 0);
        HOST_CHECK_MSG(memcmp(Old->Views, Views, sizeof(Views)) == 0, "the old monitors are not the ones before the change");
        ExFreePoolWithTag(Old, W32K_TAG_DISPLAY_CHANGE);
    }
    HOST_CHECK(W32kMonitorCount == 2 && DestroyedObjects == 1 && Primary == &Pdevs[1]);
    HOST_CHECK_MSG(W32kMonitorViews[0].Handle == Handle, "a display that stays gets another monitor");
    HOST_CHECK(W32kMonitorViews[0].Flags == W32K_MONITOR_PRIMARY && W32kMonitorViews[1].Flags == 0);
    HOST_CHECK_MSG(RectIs(&W32kMonitorViews[0].Work, 0, 0, 1024, 700), "the work area does not move with its monitor");
    W32kUnlockTopology();

    W32kEnterUserShared();
    HOST_CHECK(W32kFindDisplayRectLocked(L"\\\\.\\DISPLAY2", &Rect) && RectIs(&Rect, 0, 0, 1024, 768));
    HOST_CHECK(W32kFindDisplayRectLocked(L"\\\\.\\DISPLAY3", &Rect) && RectIs(&Rect, 1024, 0, 1824, 600));
    HOST_CHECK_MSG(!W32kFindDisplayRectLocked(L"\\\\.\\DISPLAY1", &Rect), "a display that left still has a rectangle");
    W32kLeaveUser();
}

static W32K_DRIVER Driver;

/* A display of 640x480, 800x600 and their turned sizes, and one that has 1024x768 only turned */
static ULONG Listed;
static const struct { ULONG Width, Height, Turn; } TurnedModes[] =
{
    { 640, 480, DMDO_DEFAULT }, { 800, 600, DMDO_DEFAULT }, { 480, 640, DMDO_90 }, { 600, 800, DMDO_90 },
    { 640, 480, DMDO_180 }, { 800, 600, DMDO_180 }, { 480, 640, DMDO_270 }, { 600, 800, DMDO_270 }, { 768, 1024, DMDO_90 },
};

static DWORD APIENTRY GetTurnedModes(HANDLE Driver, DWORD Size, DEVMODEW *Modes)
{
    ULONG Index;

    if (Modes == NULL)
        return sizeof(TurnedModes) / sizeof(TurnedModes[0]) * sizeof(*Modes);
    HOST_CHECK(Size == RTL_NUMBER_OF(TurnedModes) * sizeof(*Modes));
    memset(Modes, 0, Size);
    for (Index = 0; Index < RTL_NUMBER_OF(TurnedModes); Index++)
    {
        Modes[Index].dmSize = sizeof(*Modes);
        Modes[Index].dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY | DM_DISPLAYORIENTATION | DM_DISPLAYFLAGS;
        Modes[Index].dmPelsWidth = TurnedModes[Index].Width;
        Modes[Index].dmPelsHeight = TurnedModes[Index].Height;
        Modes[Index].dmBitsPerPel = 32;
        Modes[Index].dmDisplayFrequency = 60;
        Modes[Index].dmDisplayOrientation = TurnedModes[Index].Turn;
    }
    Listed++;
    return Size;
}

static BOOLEAN AskMode(ULONG Turn, ULONG Width, ULONG Height, DWORD Fields, ULONG AskedTurn, PDEVMODEW Full)
{
    BOOLEAN Result;
    W32K_DISPLAY_SNAPSHOT Snapshot;
    DEVMODEW Asked;

    memset(&Snapshot, 0, sizeof(Snapshot));
    memset(&Asked, 0, sizeof(Asked));
    Snapshot.Pdev = &Pdevs[1];
    Snapshot.Monitor.right = Turn % 2 ? 480 : 640;
    Snapshot.Monitor.bottom = Turn % 2 ? 640 : 480;
    Pdevs[1].DevMode.dmFields |= DM_DISPLAYORIENTATION;
    Pdevs[1].DevMode.dmDisplayOrientation = Turn;
    Asked.dmSize = sizeof(Asked);
    Asked.dmFields = Fields;
    Asked.dmPelsWidth = Width;
    Asked.dmPelsHeight = Height;
    Asked.dmDisplayFrequency = 60;
    Asked.dmDisplayOrientation = AskedTurn;
    W32kLockTopology();
    Result = W32kFullDisplayMode(&Snapshot, &Asked, Full);
    W32kUnlockTopology();
    return Result;
}

/* A size without an orientation stays in the current one when it has the size, and takes another one otherwise */
static VOID TestTurnedMode(VOID)
{
    const DWORD Size = DM_PELSWIDTH | DM_PELSHEIGHT;
    DEVMODEW Full;
    ULONG Turn, Turns, Expected;

    Pdevs[1].GdiInfo.cBitsPixel = 32;
    Pdevs[1].GdiInfo.cPlanes = 1;
    Pdevs[1].GdiInfo.ulVRefresh = 60;
    Driver.Functions[INDEX_DrvGetModes] = (PFN)GetTurnedModes;
    Pdevs[1].Driver = &Driver;
    for (Turn = DMDO_DEFAULT; Turn <= DMDO_270; Turn++)
    {
        HOST_CHECK(AskMode(Turn, Turn % 2 ? 600 : 800, Turn % 2 ? 800 : 600, Size, 0, &Full));
        HOST_CHECK_MSG(Full.dmDisplayOrientation == Turn, "a size of orientation %u gives %u", (unsigned)Turn,
                       (unsigned)Full.dmDisplayOrientation);
        Expected = Turn % 2 ? DMDO_DEFAULT : DMDO_90;
        HOST_CHECK_MSG(AskMode(Turn, Turn % 2 ? 800 : 600, Turn % 2 ? 600 : 800, Size, 0, &Full) && Full.dmDisplayOrientation == Expected,
                       "a turned size at orientation %u gives %u", (unsigned)Turn, (unsigned)Full.dmDisplayOrientation);
        HOST_CHECK(AskMode(Turn, 768, 1024, Size, 0, &Full) && Full.dmDisplayOrientation == DMDO_90);
        HOST_CHECK_MSG(!AskMode(Turn, 768, 1024, Size | DM_DISPLAYORIENTATION, DMDO_270, &Full), "a named orientation is not kept");
        HOST_CHECK(!AskMode(Turn, 1024, 768, Size, 0, &Full));
        HOST_CHECK(AskMode(Turn, 0, 0, DM_DISPLAYFREQUENCY, 0, &Full));
        HOST_CHECK_MSG(Full.dmDisplayOrientation == Turn && Full.dmPelsWidth == (Turn % 2 ? 480u : 640u),
                       "a refresh rate at orientation %u gives %u", (unsigned)Turn, (unsigned)Full.dmDisplayOrientation);

        W32kEnterUserShared();
        HOST_CHECK(W32kGetDisplayTurnsLocked(&Turns) == 3 && Turns == Turn << 2);
        HOST_CHECK(W32kGetDisplayTurnLocked(L"\\\\.\\DISPLAY2") == Turn);
        HOST_CHECK(W32kGetDisplayTurnLocked(L"\\\\.\\DISPLAY1") == DMDO_DEFAULT);
        HOST_CHECK(W32kGetDisplayTurnLocked(L"\\\\.\\DISPLAY9") == DMDO_DEFAULT);
        W32kLeaveUser();
    }
    HOST_CHECK(Listed != 0);
}

static ULONG StoredWidth, StoredHeight;
static BOOLEAN SizeStored;
static ULONG StoredAttach, StoredFrequency;
static ULONG AttachReads, AttachReadLimit, OtherAttach;
static BOOLEAN AttachStored, AttachChanges, OtherDisplay;

NTSTATUS NTAPI ZwOpenKey(PHANDLE Key, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes)
{
    (VOID)Access;
    (VOID)Attributes;
    *Key = (HANDLE)(ULONG_PTR)0x44;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Key)
{
    HOST_CHECK(Key == (HANDLE)(ULONG_PTR)0x44);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryValueKey(HANDLE Key, PUNICODE_STRING Name, KEY_VALUE_INFORMATION_CLASS Class, PVOID Buffer, ULONG Length,
                               PULONG Returned)
{
    static const WCHAR Service[] = L"\\Registry\\Machine\\System\\Video1";
    PKEY_VALUE_PARTIAL_INFORMATION Info = Buffer;
    const VOID *Data;
    ULONG Size = sizeof(ULONG);

    HOST_CHECK(Key == (HANDLE)(ULONG_PTR)0x44 && Class == KeyValuePartialInformation);
    Info->Type = REG_DWORD;
    if (wcscmp(Name->Buffer, L"\\Device\\Video1") == 0 || (AttachStored && wcsncmp(Name->Buffer, L"\\Device\\Video", 13) == 0))
    {
        OtherDisplay = Name->Buffer[13] != L'1';
        Info->Type = REG_SZ;
        Data = Service;
        Size = sizeof(Service);
    }
    else if (OtherDisplay)
    {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    else if (SizeStored && wcscmp(Name->Buffer, L"DefaultSettings.XResolution") == 0)
    {
        Data = &StoredWidth;
    }
    else if (SizeStored && wcscmp(Name->Buffer, L"DefaultSettings.YResolution") == 0)
    {
        Data = &StoredHeight;
    }
    else if (AttachStored && wcscmp(Name->Buffer, L"DefaultSettings.VRefresh") == 0)
    {
        Data = &StoredFrequency;
    }
    else if (AttachStored && wcscmp(Name->Buffer, L"Attach.ToDesktop") == 0)
    {
        OtherAttach = !StoredAttach;
        Data = &StoredAttach;
        if (AttachReads++ >= AttachReadLimit)
        {
            if (!AttachChanges)
                return STATUS_OBJECT_NAME_NOT_FOUND;
            Data = &OtherAttach;
        }
    }
    else
    {
        return STATUS_OBJECT_NAME_NOT_FOUND;
    }
    Info->DataLength = Size;
    *Returned = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + Size;
    HOST_CHECK(*Returned <= Length);
    memcpy(Info->Data, Data, Size);
    return STATUS_SUCCESS;
}

/* A display without a stored size is not a detached one: the mode of the registry takes its size from the current mode */
static VOID TestStoredMode(VOID)
{
    W32K_DISPLAY_SNAPSHOT Snapshot;
    DEVMODEW Requested;
    DEVMODEW Full;

    W32kLockTopology();
    memset(&Snapshot, 0, sizeof(Snapshot));
    Snapshot.Pdev = &Pdevs[1];
    Snapshot.Monitor.left = 1440;
    Snapshot.Monitor.right = 2080;
    Snapshot.Monitor.bottom = 480;
    Pdevs[1].DevMode.dmDisplayOrientation = DMDO_DEFAULT;

    SizeStored = FALSE;
    W32kDisplayMemory[Pdevs[1].DeviceNumber].StartWidth = 0;
    HOST_CHECK_MSG(W32kFullDisplayMode(&Snapshot, NULL, &Full), "a display without a stored size has no mode");
    HOST_CHECK_MSG(Full.dmPelsWidth == 640 && Full.dmPelsHeight == 480, "a display without a stored size gets %ux%u",
                   (unsigned)Full.dmPelsWidth, (unsigned)Full.dmPelsHeight);

    SizeStored = TRUE;
    HOST_CHECK(W32kFullDisplayMode(&Snapshot, NULL, &Full) && Full.dmPelsWidth == 640 && Full.dmPelsHeight == 480);
    StoredWidth = 800;
    StoredHeight = 600;
    HOST_CHECK(W32kFullDisplayMode(&Snapshot, NULL, &Full) && Full.dmPelsWidth == 800 && Full.dmPelsHeight == 600);
    StoredWidth = 1024;
    StoredHeight = 768;
    HOST_CHECK_MSG(!W32kFullDisplayMode(&Snapshot, NULL, &Full), "a stored size the display does not have is taken");

    SizeStored = FALSE;
    memset(&Requested, 0, sizeof(Requested));
    Requested.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT;
    Requested.dmPelsWidth = 800;
    Requested.dmPelsHeight = 600;
    HOST_CHECK(W32kFullDisplayMode(&Snapshot, &Requested, &Full) && Full.dmPelsWidth == 800 && Full.dmPelsHeight == 600);
    Snapshot.Monitor.right = 1440 + 800;
    Snapshot.Monitor.bottom = 600;
    HOST_CHECK_MSG(W32kFullDisplayMode(&Snapshot, NULL, &Full) && Full.dmPelsWidth == 640 && Full.dmPelsHeight == 480,
                   "a changed display without a stored size goes back to %ux%u, not to the size it started with",
                   (unsigned)Full.dmPelsWidth, (unsigned)Full.dmPelsHeight);
    HOST_CHECK_MSG(Full.dmPosition.x == 1440 && Full.dmPosition.y == 0, "a display that was never placed goes to (%ld,%ld)",
                   (long)Full.dmPosition.x, (long)Full.dmPosition.y);
    W32kDisplayMemory[Pdevs[1].DeviceNumber].StartWidth = 1024;
    W32kDisplayMemory[Pdevs[1].DeviceNumber].StartHeight = 768;
    HOST_CHECK_MSG(W32kFullDisplayMode(&Snapshot, NULL, &Full) && Full.dmPelsWidth == 800 && Full.dmPelsHeight == 600,
                   "a display that lost the size it started with does not keep the current one");
    W32kUnlockTopology();
}

ULONG W32kQueryConnectedDisplays(const W32K_DISPLAY_LAYOUT *Layout, PULONG Numbers, ULONG Count)
{
    ULONG Index;

    HOST_CHECK(Layout->Count <= Count);
    for (Index = 0; Index < Layout->Count; Index++)
        Numbers[Index] = Layout->Displays[Index].Number;
    if (AttachStored && W32kFindLayoutDisplay(Layout, 1) == Layout->Count)
        Numbers[Index++] = 1;
    return Index;
}

ULONG W32kFindLayoutDisplay(const W32K_DISPLAY_LAYOUT *Layout, ULONG Number)
{
    ULONG Index;

    for (Index = 0; Index < Layout->Count && Layout->Displays[Index].Number != Number; Index++);
    return Index;
}

VOID W32kRemoveLayoutDisplay(PW32K_DISPLAY_LAYOUT Layout, ULONG Index)
{
    HOST_CHECK(Index < Layout->Count);
    Layout->Count--;
    memmove(&Layout->Displays[Index], &Layout->Displays[Index + 1], (Layout->Count - Index) * sizeof(Layout->Displays[0]));
}

static const SIZEL DesktopModes[] = { { 1440, 900 }, { 1024, 768 }, { 800, 600 } };

static DWORD APIENTRY GetDesktopModes(HANDLE Device, DWORD Size, DEVMODEW *Modes)
{
    ULONG Index;

    (VOID)Device;
    if (Modes == NULL)
        return sizeof(DesktopModes) / sizeof(DesktopModes[0]) * sizeof(*Modes);
    HOST_CHECK(Size == RTL_NUMBER_OF(DesktopModes) * sizeof(*Modes));
    memset(Modes, 0, Size);
    for (Index = 0; Index < RTL_NUMBER_OF(DesktopModes); Index++)
    {
        Modes[Index].dmSize = sizeof(*Modes);
        Modes[Index].dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFREQUENCY | DM_DISPLAYORIENTATION | DM_DISPLAYFLAGS;
        Modes[Index].dmPelsWidth = DesktopModes[Index].cx;
        Modes[Index].dmPelsHeight = DesktopModes[Index].cy;
        Modes[Index].dmBitsPerPel = 32;
        Modes[Index].dmDisplayFrequency = 60;
    }
    return Size;
}

typedef enum { LaterSame, LaterMissing, LaterOther, LaterCount } LATER_READ;

/* The stored settings say whether the display is on the desktop, not where it was. They are read once: a second read could differ. */
static VOID TestStoredDetach(VOID)
{
    static const ULONG Frequencies[] = { 0, 60, 74 };
    static const char *const Laters[] = { "the same", "missing", "the other value" };
    static W32K_DISPLAY_LAYOUT Layout;
    ULONG Index, Case, Later, Desktop;
    LONG Result;

    for (Index = 0; Index < RTL_NUMBER_OF(Pdevs); Index++)
    {
        Pdevs[Index].GdiInfo.cBitsPixel = 32;
        Pdevs[Index].GdiInfo.cPlanes = 1;
        Pdevs[Index].GdiInfo.ulVRefresh = 60;
        Pdevs[Index].Driver = &Driver;
        W32kDisplayMemory[Index].StartWidth = 0;
    }
    Driver.Functions[INDEX_DrvGetModes] = (PFN)GetDesktopModes;
    AttachStored = SizeStored = TRUE;
    StoredWidth = 1024;
    StoredHeight = 768;
    W32kLockTopology();
    for (Case = 0; Case < 4 * LaterCount * RTL_NUMBER_OF(Frequencies); Case++)
    {
        StoredAttach = Case % 2;
        Desktop = Case / 2 % 2;
        Later = Case / 4 % LaterCount;
        StoredFrequency = Frequencies[Case / (4 * LaterCount)];
        if (StoredAttach != 0 && Desktop != 0 && StoredFrequency == 74)
            continue;
        memset(&Layout, 0, sizeof(Layout));
        Layout.Count = Desktop ? 3 : 1;
        for (Index = 0; Index < Layout.Count; Index++)
        {
            Layout.Displays[Index].Number = Index;
            Layout.Displays[Index].Place = TRUE;
        }
        AttachReads = 0;
        AttachReadLimit = Later == LaterSame ? MAXULONG : 1;
        AttachChanges = Later == LaterOther;
        Result = W32kLoadStoredLayout(&Layout, 0);
        HOST_CHECK_MSG(Result == DISP_CHANGE_SUCCESSFUL, "%lu Hz, stored %lu, was %lu, then %s: the stored settings give %ld",
                       (unsigned long)StoredFrequency, (unsigned long)StoredAttach, (unsigned long)Desktop, Laters[Later], (long)Result);
        HOST_CHECK_MSG((W32kFindLayoutDisplay(&Layout, 1) < Layout.Count) == (StoredAttach != 0) && Layout.Count == 1 + Desktop + StoredAttach,
                       "%lu Hz, stored %lu, was %lu, then %s: %lu displays", (unsigned long)StoredFrequency,
                       (unsigned long)StoredAttach, (unsigned long)Desktop, Laters[Later], (unsigned long)Layout.Count);
        HOST_CHECK_MSG(AttachReads == 1, "%lu Hz, stored %lu, was %lu, then %s: read %lu times", (unsigned long)StoredFrequency,
                       (unsigned long)StoredAttach, (unsigned long)Desktop, Laters[Later], (unsigned long)AttachReads);
    }
    W32kUnlockTopology();
    AttachStored = SizeStored = FALSE;
}

static BOOL Enumerate(HDC Dc, const RECT *Rect)
{
    BOOL Result;

    CallCount = 0;
    memset(Calls, 0, sizeof(Calls));
    Result = NtUserEnumDisplayMonitors(Dc, Rect, (MONITORENUMPROC)(ULONG_PTR)0x7000, 0x55);
    HOST_CHECK(LockDepth == 0);
    return Result;
}

static VOID TestEnumerate(VOID)
{
    RECT Clip = { 0, 0, 100, 100 };
    RECT Outside = { 5000, 5000, 5001, 5001 };
    RECT Empty = { 10, 10, 10, 10 };
    ULONG Index;

    CallbackResult = TRUE;
    HOST_CHECK(Enumerate(NULL, NULL));
    HOST_CHECK_MSG(CallCount == 3, "%lu callbacks for three monitors", (unsigned long)CallCount);
    for (Index = 0; Index < 3; Index++)
    {
        HOST_CHECK(Calls[Index].Proc == 0x7000 && Calls[Index].LParam == 0x55 && Calls[Index].Dc == NULL);
        HOST_CHECK(Calls[Index].Monitor == CreatedHandles[Index]);
        HOST_CHECK(memcmp(&Calls[Index].Rect, &W32kMonitorViews[Index].Monitor, sizeof(RECT)) == 0);
    }

    HOST_CHECK(Enumerate(NULL, &Clip));
    HOST_CHECK(CallCount == 1 && Calls[0].Monitor == CreatedHandles[0] && RectIs(&Calls[0].Rect, 0, 0, 100, 100));
    HOST_CHECK_MSG(Enumerate(NULL, &Outside) && CallCount == 0, "a rectangle outside every monitor fails");
    HOST_CHECK(Enumerate(NULL, &Empty) && CallCount == 0);

    CallbackResult = FALSE;
    HOST_CHECK_MSG(!Enumerate(NULL, NULL), "a callback returning FALSE does not fail the enumeration");
    HOST_CHECK_MSG(CallCount == 1, "the enumeration goes on after a callback returned FALSE");
    CallbackResult = TRUE;
    FailCallAt = 1;
    HOST_CHECK(!Enumerate(NULL, NULL) && CallCount == 2);
    FailCallAt = MAXULONG;

    W32kFullCallbacks.GetDcEnumClip = GetDcEnumClip;
    DcValid = TRUE;
    DcOrigin.x = 100;
    DcOrigin.y = 50;
    DcClip.left = 0;
    DcClip.top = 0;
    DcClip.right = 200;
    DcClip.bottom = 200;
    HOST_CHECK(Enumerate((HDC)(ULONG_PTR)0x1234, NULL));
    HOST_CHECK_MSG(CallCount == 1 && RectIs(&Calls[0].Rect, 0, 0, 200, 200),
                   "a DC enumeration gives %lu callbacks, first %ld,%ld-%ld,%ld", (unsigned long)CallCount,
                   (long)Calls[0].Rect.left, (long)Calls[0].Rect.top, (long)Calls[0].Rect.right, (long)Calls[0].Rect.bottom);
    HOST_CHECK(Calls[0].Dc == (HDC)(ULONG_PTR)0x1234);
    DcValid = FALSE;
    HOST_CHECK_MSG(!Enumerate((HDC)(ULONG_PTR)0x1234, NULL) && CallCount == 0, "an invalid DC enumerates");

    SystemThread = TRUE;
    HOST_CHECK(!Enumerate(NULL, NULL) && CallCount == 0);
    SystemThread = FALSE;
}

static VOID TestMovePoint(VOID)
{
    static const RECT Bounds[] = { { 0, 0, 800, 600 }, { 800, 200, 1800, 900 }, { -500, -400, 0, -100 } };
    static const POINT Points[][2] =
    {
        { { 5, 5 }, { 5, 5 } }, { { 1799, 899 }, { 1799, 899 } }, { { 900, 100 }, { 900, 200 } }, { { 810, 20 }, { 799, 20 } },
        { { 700, 800 }, { 800, 800 } }, { { -10, 50 }, { 0, 50 } }, { { -300, -50 }, { -300, -101 } }, { { 5000, 5000 }, { 1799, 899 } },
        { { -32768, -32768 }, { -500, -400 } },
    };
    W32K_MONITOR_VIEW Saved[RTL_NUMBER_OF(Bounds)];
    ULONG SavedCount = W32kMonitorCount, Index;
    POINT Point;

    RtlCopyMemory(Saved, W32kMonitorViews, sizeof(Saved));
    for (Index = 0; Index < RTL_NUMBER_OF(Bounds); Index++)
        W32kMonitorViews[Index].Monitor = W32kMonitorViews[Index].Work = Bounds[Index];
    W32kMonitorCount = RTL_NUMBER_OF(Bounds);
    LockDepth++;
    for (Index = 0; Index < RTL_NUMBER_OF(Points); Index++)
    {
        Point = Points[Index][0];
        W32kMovePointToMonitorLocked(&Point);
        HOST_CHECK_MSG(Point.x == Points[Index][1].x && Point.y == Points[Index][1].y, "point %u goes to %ld,%ld",
                       (unsigned)Index, (long)Point.x, (long)Point.y);
    }
    W32kMonitorCount = 0;
    Point.x = Point.y = 7;
    W32kMovePointToMonitorLocked(&Point);
    HOST_CHECK(Point.x == 7 && Point.y == 7);
    LockDepth--;
    W32kMonitorCount = SavedCount;
    RtlCopyMemory(W32kMonitorViews, Saved, sizeof(Saved));
}

static VOID TestNoMonitors(VOID)
{
    W32kMonitorCount = 0;
    HOST_CHECK_MSG(!Enumerate(NULL, NULL) && CallCount == 0, "an enumeration with no monitor succeeds");
}

VOID NTAPI W32kAcquireDynamicModeChangeLockShared(VOID) { }
VOID NTAPI W32kReleaseDynamicModeChangeLockShared(VOID) { }

int main(void)
{
    HostSessionState.UserState = HOST_SESSION_AREA(HostBaseParts);
    SetupPdevs();
    TestLayout();
    TestPick();
    TestWorkArea();
    TestEnumerate();
    TestTurnedMode();
    TestStoredMode();
    TestStoredDetach();
    TestReplace();
    TestMovePoint();
    TestNoMonitors();
    HOST_CHECK_MSG(PdevReferences == 0, "%ld references to a display are left", (long)PdevReferences);
    HOST_CHECK(FileReferences == 0);
    return HOST_CHECK_DONE();
}
